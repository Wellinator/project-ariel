// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_commerce.c (libSceNpCommerce, offline) against
 * research/clean-room/np-auth.md 2 and 3.2, written from that specification alone: Open's answers
 * and their precedence, every row of the mode table accepted and refused, the SDK gates on both
 * sides of each boundary (the test gives itself a PT_SCE_PROCPARAM of its own), what Open never
 * reads, the result GetResult writes, the kept status calls and the PS Store icon. Run by
 * `make -C system check`, which also runs it against the NP_COMMERCE_MUTATION builds (the library's
 * header) and requires each to fail. Exit 0 = every expectation held.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"
#include "np_commerce.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceUserServiceInitialize(const void *param);
int sceNpCommerceDialogInitialize(void);
int sceNpCommerceDialogOpen(const void *param);
int sceNpCommerceDialogUpdateStatus(void);
int sceNpCommerceDialogGetStatus(void);
int sceNpCommerceDialogGetResult(void *result);
int sceNpCommerceDialogClose(void);
int sceNpCommerceDialogTerminate(void);
int sceNpCommerceHidePsStoreIcon(void);
int sceNpCommerceShowPsStoreIcon(int32_t pos);

#define NONE 0
#define INITIALIZED 1
#define FINISHED 3
#define NOT_INITIALIZED     ((int)0x80B80003u)
#define ALREADY_INITIALIZED ((int)0x80B80004u)
#define NOT_FINISHED        ((int)0x80B80005u)
#define INVALID_ARGUMENT    ((int)0x80B8000Au)
#define NOT_RUNNING         ((int)0x80B8000Bu)
#define ARG_NULL            ((int)0x80B8000Du)
#define USER 0x10000000
#define BIAS 1060003575u

struct base { uint64_t size; uint8_t reserved[36]; uint32_t magic; };
struct param {
	struct base base;
	uint32_t size;
	int32_t user_id;
	uint32_t mode, option;
	const char *const *products;
	uint32_t product_count, padding;
	uint64_t argument, user_data;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct param) == 128, "SceNpCommerceDialogParam");
_Static_assert(offsetof(struct param, products) == 64, "products at 64");
_Static_assert(offsetof(struct param, argument) == 80, "argument at 80");
struct result { int32_t result; uint8_t authorized, pad[3]; uint64_t user_data; uint8_t reserved[32]; };
_Static_assert(sizeof(struct result) == 48, "SceNpCommerceDialogResult");

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the executable's procparam: the PS5 SDK version at +0x14 */
static uint8_t g_procparam[0x40];
static void sdk(uint32_t v) { memcpy(g_procparam + 0x14, &v, 4); }

/* the products are never read: an unmapped address faults if they were */
static const char *const *const LIST = (const char *const *)(uintptr_t)0x18;

/* a param that passes every rule at any SDK (mode 1, one product) */
static void fill(struct param *p)
{
	memset(p, 0, sizeof *p);
	p->base.size = sizeof p->base;
	p->base.magic = (uint32_t)(uintptr_t)p - BIAS;
	p->size = sizeof *p;
	p->user_id = USER;
	p->mode = 1;
	p->product_count = 1;
	p->products = LIST;
	p->user_data = 0x1122334455667788ull;
}

static int open_mode(uint32_t mode, uint32_t n, bool list, uint64_t argument)
{
	struct param p;
	fill(&p);
	p.mode = mode;
	p.product_count = n;
	p.products = list ? LIST : NULL;
	p.argument = argument;
	return sceNpCommerceDialogOpen(&p);
}

static void check_before_initialize(void)
{
	struct param p;
	fill(&p);
	expect("status before Initialize: NONE", sceNpCommerceDialogGetStatus(), NONE);
	expect("Open(null) before Initialize: ARG_NULL first", sceNpCommerceDialogOpen(NULL), ARG_NULL);
	p.base.magic++;
	expect("a bad magic before Initialize: INVALID_ARGUMENT before NOT_INITIALIZED", sceNpCommerceDialogOpen(&p),
	       INVALID_ARGUMENT);
	fill(&p);
	p.base.size = 40;
	expect("a bad base size before Initialize", sceNpCommerceDialogOpen(&p), INVALID_ARGUMENT);
	fill(&p);
	p.mode = 9;
	expect("a good base and a bad rule before Initialize: NOT_INITIALIZED", sceNpCommerceDialogOpen(&p), NOT_INITIALIZED);
	fill(&p);
	expect("a good param before Initialize: NOT_INITIALIZED", sceNpCommerceDialogOpen(&p), NOT_INITIALIZED);
	struct result r;
	expect("GetResult before Initialize", sceNpCommerceDialogGetResult(&r), NOT_INITIALIZED);
	expect("Close before Initialize", sceNpCommerceDialogClose(), NOT_INITIALIZED);
	expect("Terminate before Initialize", sceNpCommerceDialogTerminate(), NOT_INITIALIZED);
}

static void check_base(void)
{
	struct param p;
	fill(&p);
	p.base.size = 49;
	expect("base size 49", sceNpCommerceDialogOpen(&p), INVALID_ARGUMENT);
	fill(&p);
	p.base.reserved[35] = 1;
	expect("a base reserved byte", sceNpCommerceDialogOpen(&p), INVALID_ARGUMENT);
	fill(&p);
	p.base.magic = 0;
	expect("magic 0", sceNpCommerceDialogOpen(&p), INVALID_ARGUMENT);
	expect("... still INITIALIZED", sceNpCommerceDialogGetStatus(), INITIALIZED);
}

/* size, reserved, user and option: checked from SDK 0x01700000 only */
static void check_gated_fields(uint32_t v, bool checked)
{
	char what[96];
	int refused = checked ? INVALID_ARGUMENT : 0;
	sdk(v);
	struct param p;
#define CASE(name, change, want) do { fill(&p); change; snprintf(what, sizeof what, "SDK %#x: %s", v, name); \
	expect(what, sceNpCommerceDialogOpen(&p), want); } while (0)
	CASE("size 127", p.size = 127, refused);
	CASE("size 0", p.size = 0, refused);
	CASE("a reserved byte", p.reserved[31] = 0x80, refused);
	CASE("user -1", p.user_id = -1, refused);
	CASE("a user not logged in", p.user_id = USER + 1, refused);
	CASE("option 8", p.option = 8, refused);
	CASE("option 7", p.option = 7, 0);
	CASE("padding is not read", p.padding = 0xffffffffu, 0);
#undef CASE
}

static void check_modes(void)
{
	static const uint32_t both[] = { 0x016FFFFFu, 0x01700000u };
	for (int k = 0; k < 2; k++) {
		uint32_t v = both[k];
		bool old = v < 0x01700000u;
		char w[96];
		sdk(v);
#define M(name, mode, n, list, arg, want) do { snprintf(w, sizeof w, "SDK %#x mode %s", v, name); \
	expect(w, open_mode(mode, n, list, arg), want); } while (0)
		M("0: none", 0, 0, false, 0, 0);
		M("0: one with a list", 0, 1, true, 0, 0);
		M("0: none with a list", 0, 0, true, 0, INVALID_ARGUMENT);
		M("0: one without a list", 0, 1, false, 0, INVALID_ARGUMENT);
		M("0: two", 0, 2, true, 0, INVALID_ARGUMENT);
		M("1: one with a list", 1, 1, true, 0, 0);
		M("1: none", 1, 0, false, 0, INVALID_ARGUMENT);
		M("1: one without a list", 1, 1, false, 0, INVALID_ARGUMENT);
		M("1: two", 1, 2, true, 0, INVALID_ARGUMENT);
		M("2: none", 2, 0, false, 0, 0);
		M("2: one with a list", 2, 1, true, 0, 0);
		M("2: one without a list", 2, 1, false, 0, INVALID_ARGUMENT);
		M("2: two", 2, 2, true, 0, INVALID_ARGUMENT);
		M("2: none with a list (old SDKs only)", 2, 0, true, 0, old ? 0 : INVALID_ARGUMENT);
		M("3: one", 3, 1, true, 0, 0);
		M("3: ten", 3, 10, true, 0, 0);
		M("3: eleven", 3, 11, true, 0, INVALID_ARGUMENT);
		M("3: none", 3, 0, true, 0, INVALID_ARGUMENT);
		M("3: one without a list", 3, 1, false, 0, INVALID_ARGUMENT);
		M("4: none", 4, 0, false, 0, 0);
		M("4: ten", 4, 10, true, 0, 0);
		M("4: eleven", 4, 11, true, 0, INVALID_ARGUMENT);
		M("4: one without a list", 4, 1, false, 0, INVALID_ARGUMENT);
		M("4: none with a list (old SDKs only)", 4, 0, true, 0, old ? 0 : INVALID_ARGUMENT);
		M("5: one product", 5, 1, true, 1, INVALID_ARGUMENT);
		M("5: argument 1", 5, 0, false, 1, 0);
		M("5: argument 2", 5, 0, false, 2, 0);
		M("5: argument 3", 5, 0, false, 3, 0);
		M("5: argument 0 (no bit 0 or 1)", 5, 0, false, 0, INVALID_ARGUMENT);
		M("5: argument 4 (no bit 0 or 1)", 5, 0, false, 4, INVALID_ARGUMENT);
		M("5: argument 5 (< 4 from 0x01700000)", 5, 0, false, 5, old ? 0 : INVALID_ARGUMENT);
		M("6", 6, 0, false, 0, INVALID_ARGUMENT);
		M("0x80000000", 0x80000000u, 0, false, 0, INVALID_ARGUMENT);
#undef M
	}
	/* mode 5 from SDK 0x03500000: the argument must be exactly 1 */
	sdk(0x034FFFFFu);
	expect("SDK 0x34fffff mode 5: argument 2", open_mode(5, 0, false, 2), 0);
	expect("SDK 0x34fffff mode 5: argument 3", open_mode(5, 0, false, 3), 0);
	expect("SDK 0x34fffff mode 5: argument 1", open_mode(5, 0, false, 1), 0);
	expect("SDK 0x34fffff mode 5: argument 5", open_mode(5, 0, false, 5), INVALID_ARGUMENT);
	sdk(0x03500000u);
	expect("SDK 0x3500000 mode 5: argument 1", open_mode(5, 0, false, 1), 0);
	expect("SDK 0x3500000 mode 5: argument 2", open_mode(5, 0, false, 2), INVALID_ARGUMENT);
	expect("SDK 0x3500000 mode 5: argument 3", open_mode(5, 0, false, 3), INVALID_ARGUMENT);
	expect("SDK 0x3500000 mode 5: argument 0", open_mode(5, 0, false, 0), INVALID_ARGUMENT);
	/* no PT_SCE_PROCPARAM: SDK 0, so none of the gated checks */
	g_ariel.procparam = NULL;
	expect("no procparam: mode 2, none with a list", open_mode(2, 0, true, 0), 0);
	struct param p;
	fill(&p);
	p.option = 99;
	expect("no procparam: option 99", sceNpCommerceDialogOpen(&p), 0);
	g_ariel.procparam = g_procparam;
}

static void check_result(void)
{
	struct result r;
	struct param p;
	sdk(0x08000041u);       /* title E's PS5 SDK version */
	fill(&p);
	p.user_data = 0xA1B2C3D4E5F60718ull;
	expect("Open: 0", sceNpCommerceDialogOpen(&p), 0);
	expect("... FINISHED at once", sceNpCommerceDialogGetStatus(), FINISHED);
	expect("... UpdateStatus FINISHED", sceNpCommerceDialogUpdateStatus(), FINISHED);
	memset(&r, 0xee, sizeof r);
	expect("GetResult(null)", sceNpCommerceDialogGetResult(NULL), ARG_NULL);
	expect("GetResult: USER_CANCELED", sceNpCommerceDialogGetResult(&r), 1);
	expect("... result USER_CANCELED", r.result, 1);
	expect("... not authorized", r.authorized, 0);
	expect("... userData from Open", (long long)r.user_data, (long long)0xA1B2C3D4E5F60718ull);
	expect("... padding left", r.pad[0] == 0xee && r.pad[2] == 0xee, 1);
	expect("... reserved zeroed (SDK >= 0x01700000)", r.reserved[0] == 0 && r.reserved[31] == 0, 1);
	expect("Close when FINISHED", sceNpCommerceDialogClose(), NOT_RUNNING);
	fill(&p);
	p.user_data = 42;
	expect("Open again from FINISHED: 0 (no BUSY)", sceNpCommerceDialogOpen(&p), 0);
	sdk(0x016FFFFFu);
	memset(&r, 0xee, sizeof r);
	sceNpCommerceDialogGetResult(&r);
	expect("... the new userData", (long long)r.user_data, 42);
	expect("... reserved left (SDK < 0x01700000)", r.reserved[0], 0xee);
	fill(&p);
	p.mode = 9;
	p.user_data = 7;
	expect("a refused Open from FINISHED", sceNpCommerceDialogOpen(&p), INVALID_ARGUMENT);
	sceNpCommerceDialogGetResult(&r);
	expect("... userData kept from the accepted one", (long long)r.user_data, 42);
}

static void check_icon(void)
{
	int32_t pos = -1;
	expect("icon before Show: hidden", ariel_np_commerce_ps_store_icon(&pos), 0);
	expect("... position 0", pos, 0);
	expect("Show(2)", sceNpCommerceShowPsStoreIcon(2), 0);
	expect("icon shown", ariel_np_commerce_ps_store_icon(&pos), 1);
	expect("... at 2", pos, 2);
	expect("Hide", sceNpCommerceHidePsStoreIcon(), 0);
	expect("icon hidden", ariel_np_commerce_ps_store_icon(&pos), 0);
	expect("... position kept", pos, 2);
}

int main(void)
{
	g_ariel.procparam = g_procparam;
	sdk(0x08000041u);
	check_before_initialize();
	expect("user service", sceUserServiceInitialize(NULL), 0);
	expect("Initialize", sceNpCommerceDialogInitialize(), 0);
	expect("Initialize again", sceNpCommerceDialogInitialize(), ALREADY_INITIALIZED);
	expect("... INITIALIZED", sceNpCommerceDialogGetStatus(), INITIALIZED);
	struct result r;
	expect("GetResult before Open", sceNpCommerceDialogGetResult(&r), NOT_FINISHED);
	expect("Close before Open", sceNpCommerceDialogClose(), NOT_RUNNING);
	check_base();
	check_gated_fields(0x016FFFFFu, false);
	check_gated_fields(0x01700000u, true);
	check_modes();
	check_result();
	check_icon();
	expect("Terminate", sceNpCommerceDialogTerminate(), 0);
	expect("... NONE", sceNpCommerceDialogGetStatus(), NONE);
	expect("Terminate again", sceNpCommerceDialogTerminate(), NOT_INITIALIZED);
	printf("[np_commerce] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
