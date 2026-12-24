// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/json2.c against research/clean-room/json2.md (the
 * clean-room specification; "spec N" below is its section N). Run by `make -C system check`.
 * Exit 0 = every expectation held and the controls failed as they must.
 *
 * The title's side is played by a MemAllocator built here the way a C++ compiler lays one out: an
 * object whose first word is a vtable, slots 2/3/4 allocate / free / notifyError. It records every
 * live block, so a leak, a double free or a free of a block it never gave out is seen.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

/* the library, as the title sees it */
struct json_string { void *text; };
struct json_object { void *items; };
struct json_iterator { void *state; };
struct json_value { void *parent, *auxiliary; uint64_t payload; uint32_t reserved; int32_t type; };
struct json_pair { struct json_string key; uint64_t reserved; struct json_value value; };

void _ZN3sce4Json11InitializerC1Ev(uint8_t *self);
void _ZN3sce4Json11InitializerD1Ev(uint8_t *self);
int _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(uint8_t *self, const void *p);
void _ZN3sce4Json14InitParameter2C1Ev(void *self);
void _ZN3sce4Json14InitParameter212setAllocatorEPNS0_12MemAllocatorEPv(void *self, void *allocator, void *user);
void _ZN3sce4Json14InitParameter217setFileBufferSizeEm(void *self, uint64_t size);
void _ZN3sce4Json12MemAllocatorC2Ev(void *self);
void _ZN3sce4Json12MemAllocatorD2Ev(void *self);
void _ZN3sce4Json6StringC1EPKc(struct json_string *self, const char *text);
void _ZN3sce4Json6StringC1ERKS1_(struct json_string *self, const struct json_string *other);
void _ZN3sce4Json6StringD1Ev(struct json_string *self);
const char *_ZNK3sce4Json6String5c_strEv(const struct json_string *self);
void _ZN3sce4Json5ValueC1ERKNS0_6StringE(struct json_value *self, const struct json_string *text);
void _ZN3sce4Json5ValueD1Ev(struct json_value *self);
struct json_value *_ZN3sce4Json5ValueaSERKS1_(struct json_value *self, const struct json_value *other);
const struct json_string *_ZNK3sce4Json5Value9getStringEv(const struct json_value *self);
void _ZN3sce4Json6ObjectC1Ev(struct json_object *self);
void _ZN3sce4Json6ObjectC1ERKS1_(struct json_object *self, const struct json_object *other);
void _ZN3sce4Json6ObjectD1Ev(struct json_object *self);
struct json_value *_ZN3sce4Json6ObjectixERKNS0_6StringE(struct json_object *self, const struct json_string *key);
uint64_t _ZNK3sce4Json6Object4sizeEv(const struct json_object *self);
struct json_iterator *_ZNK3sce4Json6Object5beginEv(struct json_iterator *result, const struct json_object *self);
struct json_iterator *_ZNK3sce4Json6Object3endEv(struct json_iterator *result, const struct json_object *self);
void _ZN3sce4Json6Object8iteratorD1Ev(struct json_iterator *self);
struct json_iterator *_ZN3sce4Json6Object8iteratorppEv(struct json_iterator *self);
struct json_pair *_ZNK3sce4Json6Object8iteratordeEv(const struct json_iterator *self);
bool _ZNK3sce4Json6Object8iteratorneERKS2_(const struct json_iterator *self, const struct json_iterator *other);
/* lot 7: titles A and C's libSceNpCppWebApi.prx and title C's eboot */
struct json_array { void *items; };
int _ZN3sce4Json11Initializer9terminateEv(uint8_t *self);
void _ZN3sce4Json5Array9push_backERKNS0_5ValueE(struct json_array *self, const struct json_value *v);
struct json_array *_ZN3sce4Json5Value10referArrayEv(struct json_value *self);
struct json_object *_ZN3sce4Json5Value11referObjectEv(struct json_value *self);
void _ZN3sce4Json5Value3setENS0_9ValueTypeE(struct json_value *self, int type);
int _ZN3sce4Json5Value9serializeERNS0_6StringE(struct json_value *self, struct json_string *out);
void _ZN3sce4Json5ValueC1EPKc(struct json_value *self, const char *text);
void _ZN3sce4Json5ValueC1ERKNS0_6ObjectE(struct json_value *self, const struct json_object *o);
void _ZN3sce4Json5ValueC1Eb(struct json_value *self, bool b);
void _ZN3sce4Json5ValueC1Ed(struct json_value *self, double x);
void _ZN3sce4Json5ValueC1El(struct json_value *self, int64_t i);
void _ZN3sce4Json5ValueC1Ev(struct json_value *self);
void _ZN3sce4Json6Object5clearEv(struct json_object *self);
struct json_object *_ZN3sce4Json6ObjectaSERKS1_(struct json_object *self, const struct json_object *other);
int _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(struct json_value *out, const char *text, uint64_t size);
void _ZN3sce4Json6StringC1Ev(struct json_string *self);
struct json_string *_ZN3sce4Json6StringaSERKS1_(struct json_string *self, const struct json_string *other);
const struct json_value *_ZNK3sce4Json5Array4backEv(const struct json_array *self);
uint64_t _ZNK3sce4Json5Array4sizeEv(const struct json_array *self);
const bool *_ZNK3sce4Json5Value10getBooleanEv(const struct json_value *self);
const int64_t *_ZNK3sce4Json5Value10getIntegerEv(const struct json_value *self);
const double *_ZNK3sce4Json5Value7getRealEv(const struct json_value *self);
int _ZNK3sce4Json5Value7getTypeEv(const struct json_value *self);
const struct json_array *_ZNK3sce4Json5Value8getArrayEv(const struct json_value *self);
const struct json_object *_ZNK3sce4Json5Value9getObjectEv(const struct json_value *self);
const struct json_value *_ZNK3sce4Json5ValueixEPKc(const struct json_value *self, const char *key);
const struct json_value *_ZNK3sce4Json5ValueixEm(const struct json_value *self, uint64_t index);
uint64_t _ZNK3sce4Json6String6lengthEv(const struct json_string *self);
/* title F's rows */
void _ZN3sce4Json14InitParameter225setSpecialFloatFormatTypeENS0_22SpecialFloatFormatTypeE(void *self, int32_t type);
void _ZN3sce4Json5ArrayC1Ev(struct json_array *self);
void _ZN3sce4Json5ArrayD1Ev(struct json_array *self);
struct json_value *_ZN3sce4Json5Value10referValueEm(struct json_value *self, uint64_t index);
typedef const struct json_value *(*null_access_fn)(int, const struct json_value *, void *);
typedef const struct json_value *(*mismatch_fn)(int, const struct json_value *, const struct json_value *, void *);
typedef struct json_value *(*special_fn)(struct json_value *, int, double, const struct json_value *, void *, bool *);
typedef void (*element_fn)(int, const struct json_string *, const uint64_t *, const struct json_value *,
			   const struct json_value *, void *);
int _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(struct json_value *self, null_access_fn f, void *c);
int _ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_(struct json_value *self, special_fn f, void *c);
int _ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(struct json_value *self, mismatch_fn f, void *c);
int _ZN3sce4Json5Value30setElementAccessFailureHandlerEPFviPKNS0_6StringEPKmPKS1_S8_PvES9_(struct json_value *self, element_fn f, void *c);
void _ZN3sce4Json5Value3setERKNS0_5ArrayE(struct json_value *self, const struct json_array *a);
void _ZN3sce4Json5Value3setERKNS0_6ObjectE(struct json_value *self, const struct json_object *o);
void _ZN3sce4Json5Value3setERKNS0_6StringE(struct json_value *self, const struct json_string *s);
void _ZN3sce4Json5Value3setEb(struct json_value *self, bool b);
void _ZN3sce4Json5Value3setEl(struct json_value *self, int64_t i);
void _ZN3sce4Json5Value3setEm(struct json_value *self, uint64_t u);
void _ZN3sce4Json5ValueC1ENS0_9ValueTypeE(struct json_value *self, int type);
void _ZN3sce4Json5ValueC1ERKNS0_5ArrayE(struct json_value *self, const struct json_array *a);
void _ZN3sce4Json5ValueC1Em(struct json_value *self, uint64_t u);
const uint64_t *_ZNK3sce4Json5Value11getUIntegerEv(const struct json_value *self);
uint64_t _ZNK3sce4Json5Value5countEv(const struct json_value *self);
const struct json_value *_ZNK3sce4Json5Value8getValueERKNS0_6StringE(const struct json_value *self, const struct json_string *key);
const struct json_value *_ZNK3sce4Json5Value8getValueEm(const struct json_value *self, uint64_t index);
bool _ZNK3sce4Json5ValuecvbEv(const struct json_value *self);
bool _ZNK3sce4Json6StringeqEPKc(const struct json_string *self, const char *text);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}
static void expect_str(const char *what, const char *got, const char *want)
{
	g_checks++;
	if (strcmp(got, want)) {
		printf("[bad] %s: got \"%s\", want \"%s\"\n", what, got, want);
		g_bad++;
	}
}

/* ---- the title's allocator ---- */
#define MAX_LIVE 4096
static void *g_live[MAX_LIVE];
static int g_nlive, g_allocs, g_frees, g_foreign, g_notified, g_fail_next;
static void *g_seen_user;

static void *t_allocate(void *self, uint64_t size, void *user)
{
	(void)self;
	g_seen_user = user;
	if (g_fail_next) {
		g_fail_next = 0;
		return NULL;
	}
	void *m = malloc(size);
	memset(m, 0xcd, size);   /* the library must not rely on zeroed memory */
	g_live[g_nlive++] = m;
	g_allocs++;
	return m;
}
static void t_free(void *self, void *m, void *user)
{
	(void)self; (void)user;
	for (int i = 0; i < g_nlive; i++)
		if (g_live[i] == m) {
			g_live[i] = g_live[--g_nlive];
			g_frees++;
			free(m);
			return;
		}
	g_foreign++;
}
static void t_notify(void *self, int error, uint64_t size, void *user)
{
	(void)self; (void)size; (void)user;
	if (error == (int)0x80848102)
		g_notified++;
}
static void t_dtor(void *self) { (void)self; }
static void *const t_vtable[] = { (void *)t_dtor, (void *)t_dtor, (void *)t_allocate, (void *)t_free, (void *)t_notify };
struct title_allocator { void *const *vtable; uint64_t pad; };

static const char *val_str(const struct json_value *v) { return _ZNK3sce4Json6String5c_strEv(_ZNK3sce4Json5Value9getStringEv(v)); }

/* v serialized into a fresh String, copied out; the String destroyed */
static char g_text[4096];
static const char *ser(struct json_value *v)
{
	struct json_string out;
	_ZN3sce4Json6StringC1Ev(&out);
	int r = _ZN3sce4Json5Value9serializeERNS0_6StringE(v, &out);
	snprintf(g_text, sizeof g_text, "%s", r ? "(error)" : _ZNK3sce4Json6String5c_strEv(&out));
	_ZN3sce4Json6StringD1Ev(&out);
	return g_text;
}

static int parse(struct json_value *v, const char *text)
{
	return _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(v, text, strlen(text));
}

/* ---- the title's handlers (title F's rows): each records how it was called ---- */
static int g_m_calls, g_m_type, g_n_calls, g_n_type, g_e_calls, g_e_error, g_f_calls, g_f_function, g_f_set_error;
static const void *g_m_value, *g_m_parent, *g_m_ctx, *g_n_parent, *g_e_parent, *g_e_value, *g_f_parent;
static const struct json_value *g_m_answer, *g_n_answer, *g_reenter;
static int g_reenter_bool = -1;
static long long g_e_index;
static char g_e_key[32];
static double g_f_x;
static bool g_f_error_given;

static const struct json_value *t_mismatch(int type, const struct json_value *value, const struct json_value *parent, void *ctx)
{
	g_m_calls++;
	g_m_type = type;
	g_m_value = value;
	g_m_parent = parent;
	g_m_ctx = ctx;
	if (g_reenter)   /* a getter called from inside the handler: no handler, the default */
		g_reenter_bool = *_ZNK3sce4Json5Value10getBooleanEv(g_reenter);
	return g_m_answer;
}
static const struct json_value *t_null_access(int type, const struct json_value *parent, void *ctx)
{
	(void)ctx;
	g_n_calls++;
	g_n_type = type;
	g_n_parent = parent;
	return g_n_answer;
}
static void t_element(int error, const struct json_string *key, const uint64_t *index, const struct json_value *parent,
		      const struct json_value *value, void *ctx)
{
	(void)ctx;
	g_e_calls++;
	g_e_error = error;
	snprintf(g_e_key, sizeof g_e_key, "%s", key ? _ZNK3sce4Json6String5c_strEv(key) : "(none)");
	g_e_index = index ? (long long)*index : -1;
	g_e_parent = parent;
	g_e_value = value;
}
static struct json_value *t_special(struct json_value *result, int function, double x, const struct json_value *parent,
				    void *ctx, bool *error)
{
	(void)ctx;
	g_f_calls++;
	g_f_function = function;
	g_f_x = x;
	g_f_parent = parent;
	g_f_error_given = error != NULL;
	if (error && g_f_set_error)
		*error = true;
	_ZN3sce4Json5ValueC1EPKc(result, "big");
	return result;
}

int main(void)
{
	/* the layout of InitParameter2 as PSN.prx fills it (PSN.prx+0x2ecdc..0x2ed95) */
	uint8_t param[0x30];
	memset(param, 0xee, sizeof(param));
	_ZN3sce4Json14InitParameter2C1Ev(param);
	expect("InitParameter2: allocator zero", *(uint64_t *)(param + 0), 0);
	expect("InitParameter2: file buffer zero", *(uint64_t *)(param + 0x10), 0);
	expect("InitParameter2: special-float format 2 at +0x18", *(int32_t *)(param + 0x18), 2);
	expect("InitParameter2: reserved zero", *(uint32_t *)(param + 0x24), 0);
	expect("InitParameter2: byte 0x28 untouched (size 0x28)", param[0x28], 0xee);

	struct title_allocator alloc;
	_ZN3sce4Json12MemAllocatorC2Ev(&alloc);
	expect("MemAllocator: vtable set", alloc.vtable != NULL, 1);
	alloc.vtable = t_vtable;   /* the derived class's constructor, as PSN.prx+0x2ee78 */
	int user;
	_ZN3sce4Json14InitParameter212setAllocatorEPNS0_12MemAllocatorEPv(param, &alloc, &user);
	_ZN3sce4Json14InitParameter217setFileBufferSizeEm(param, 0x200);
	expect("setAllocator at +0", *(uint64_t *)param, (uintptr_t)&alloc);
	expect("user data at +8", *(uint64_t *)(param + 8), (uintptr_t)&user);
	expect("file buffer at +0x10", *(uint64_t *)(param + 0x10), 0x200);

	/* before initialize (spec 9 D8): getters answer the static defaults; an allocation fails
	 * silently (spec 2.2), so Value("x") stays null and nothing is notified */
	{
		struct json_value pre, pstr;
		_ZN3sce4Json5ValueC1El(&pre, 5);
		expect("before initialize: getInteger on Value(5)", *_ZNK3sce4Json5Value10getIntegerEv(&pre), 5);
		expect_str("before initialize: getString on an integer, the empty default", val_str(&pre), "");
		expect("before initialize: getArray on an integer, size 0",
		       _ZNK3sce4Json5Array4sizeEv(_ZNK3sce4Json5Value8getArrayEv(&pre)), 0);
		expect("before initialize: getReal on an integer, 0", *_ZNK3sce4Json5Value7getRealEv(&pre) == 0.0, 1);
		_ZN3sce4Json5ValueC1EPKc(&pstr, "x");
		expect("before initialize: Value(\"x\") stays null, nothing allocated or notified",
		       pstr.type == 0 && g_allocs == 0 && g_notified == 0, 1);
		_ZN3sce4Json5ValueD1Ev(&pstr);
		_ZN3sce4Json5ValueD1Ev(&pre);
	}

	uint8_t init[8] = { 0xaa }, other[8] = { 0 };
	_ZN3sce4Json11InitializerC1Ev(init);
	expect("Initializer ctor: byte 0", init[0], 0);
	expect("initialize(NULL)", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, NULL), (int)0x80848120);
	*(int32_t *)(param + 0x18) = 3;
	expect("initialize: format 3", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), (int)0x80848120);
	*(int32_t *)(param + 0x18) = 2;
	g_fail_next = 1;
	expect("initialize: allocator out of memory", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), (int)0x80848102);
	expect("initialize", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), 0);
	expect("initialize: byte 1", init[0], 1);
	expect("initialize: one block from the title (the context)", g_nlive, 1);
	expect("initialize: user data passed", (uintptr_t)g_seen_user, (uintptr_t)&user);
	expect("initialize again", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), (int)0x80848111);
	expect("initialize from a second Initializer", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(other, param), (int)0x80848111);
	int base = g_nlive;

	/* strings */
	struct json_string s, t;
	_ZN3sce4Json6StringC1EPKc(&s, "hello");
	_ZN3sce4Json6StringC1ERKS1_(&t, &s);
	expect_str("String(const char *)", _ZNK3sce4Json6String5c_strEv(&s), "hello");
	expect_str("String(const String &)", _ZNK3sce4Json6String5c_strEv(&t), "hello");
	expect("copy owns its text", _ZNK3sce4Json6String5c_strEv(&s) != _ZNK3sce4Json6String5c_strEv(&t), 1);
	_ZN3sce4Json6StringD1Ev(&t);
	struct json_string e;
	_ZN3sce4Json6StringC1EPKc(&e, NULL);
	expect_str("String(NULL) is empty", _ZNK3sce4Json6String5c_strEv(&e), "");
	_ZN3sce4Json6StringD1Ev(&e);

	/* values */
	struct json_value v, w;
	_ZN3sce4Json5ValueC1ERKNS0_6StringE(&v, &s);
	expect("Value(String): type 5 at +28", v.type, 5);
	expect("Value(String): no parent", (uintptr_t)v.parent, 0);
	expect_str("getString", val_str(&v), "hello");

	/* objects: keys come back in strcmp order, not insertion order */
	struct json_object o;
	_ZN3sce4Json6ObjectC1Ev(&o);
	const char *keys[] = { "region", "env", "title", "env" };
	for (int i = 0; i < 4; i++) {
		struct json_string k;
		_ZN3sce4Json6StringC1EPKc(&k, keys[i]);
		struct json_value *slot = _ZN3sce4Json6ObjectixERKNS0_6StringE(&o, &k);
		expect("operator[]: a new key starts null, a known one keeps its value", slot->type, i < 3 ? 0 : 5);
		struct json_string vs;
		char text[32];
		snprintf(text, sizeof(text), "%s-%d", keys[i], i);
		_ZN3sce4Json6StringC1EPKc(&vs, text);
		struct json_value tmp;
		_ZN3sce4Json5ValueC1ERKNS0_6StringE(&tmp, &vs);
		_ZN3sce4Json5ValueaSERKS1_(slot, &tmp);
		_ZN3sce4Json5ValueD1Ev(&tmp);
		_ZN3sce4Json6StringD1Ev(&vs);
		_ZN3sce4Json6StringD1Ev(&k);
	}
	expect("size: a repeated key is one entry", _ZNK3sce4Json6Object4sizeEv(&o), 3);

	char order[64] = "";
	struct json_iterator it, end;
	_ZNK3sce4Json6Object5beginEv(&it, &o);
	_ZNK3sce4Json6Object3endEv(&end, &o);
	int n = 0;
	for (; _ZNK3sce4Json6Object8iteratorneERKS2_(&it, &end) && n < 8; _ZN3sce4Json6Object8iteratorppEv(&it), n++) {
		struct json_pair *p = _ZNK3sce4Json6Object8iteratordeEv(&it);
		strcat(order, _ZNK3sce4Json6String5c_strEv(&p->key));
		strcat(order, "=");
		strcat(order, val_str(&p->value));   /* the value read at Pair+0x10 */
		strcat(order, ";");
	}
	_ZN3sce4Json6Object8iteratorD1Ev(&it);
	_ZN3sce4Json6Object8iteratorD1Ev(&end);
	expect_str("iteration order and values", order, "env=env-3;region=region-0;title=title-2;");

	/* copies are deep */
	struct json_object o2;
	_ZN3sce4Json6ObjectC1ERKS1_(&o2, &o);
	expect("Object copy: size", _ZNK3sce4Json6Object4sizeEv(&o2), 3);
	_ZN3sce4Json6ObjectD1Ev(&o);
	struct json_string k;
	_ZN3sce4Json6StringC1EPKc(&k, "title");
	expect_str("Object copy survives the original", val_str(_ZN3sce4Json6ObjectixERKNS0_6StringE(&o2, &k)), "title-2");
	_ZN3sce4Json6StringD1Ev(&k);
	_ZN3sce4Json6ObjectD1Ev(&o2);

	/* getString on a null value: the shared empty string, no allocation */
	memset(&w, 0, sizeof(w));
	int before = g_allocs;
	expect_str("getString on null", val_str(&w), "");
	expect("getString on null allocates nothing", g_allocs - before, 0);
	_ZN3sce4Json5ValueaSERKS1_(&w, &v);
	_ZN3sce4Json5ValueaSERKS1_(&v, &v);
	expect_str("operator= copies", val_str(&w), "hello");
	expect_str("self-assignment keeps the value", val_str(&v), "hello");
	_ZN3sce4Json5ValueD1Ev(&w);
	_ZN3sce4Json5ValueD1Ev(&v);
	_ZN3sce4Json6StringD1Ev(&s);

	expect("every block back (only the context left)", g_nlive, base);
	expect("no foreign or double free", g_foreign, 0);
	expect("initialize's failed allocation is not notified (spec 2.2)", g_notified, 0);

	/* lot 7: parse, the typed getters, serialize (research/libSceJson2-spec.md, "Lot 7") */
	{
		struct json_value d;
		_ZN3sce4Json5ValueC1Ev(&d);
		expect("Value(): null", _ZNK3sce4Json5Value7getTypeEv(&d), 0);
		const char *doc = " {\"s\":\"a\\u00e9\\/\\n\", \"i\":-5, \"u\":18446744073709551615, \"r\":1.5,"
				  "\"b\":true, \"a\":[1,\"x\",null,[2]], \"o\":{\"k\":\"v\"},"
				  "\"big\":-9223372036854775809, \"z\":\"\\u0000q\", \"min\":-9223372036854775808} trailing";
		expect("parse (what follows the value is not read)", parse(&d, doc), 0);
		expect("parse: an object", _ZNK3sce4Json5Value7getTypeEv(&d), 7);
		expect("getObject: 10 members", _ZNK3sce4Json6Object4sizeEv(_ZNK3sce4Json5Value9getObjectEv(&d)), 10);
		const struct json_value *a = _ZNK3sce4Json5ValueixEPKc(&d, "a");
		expect("[\"a\"]: an array of 4, its parent the root", a->type == 6 && a->parent == &d &&
		       _ZNK3sce4Json5Array4sizeEv(_ZNK3sce4Json5Value8getArrayEv(a)) == 4, 1);
		expect("[\"a\"][0]: unsigned 1", _ZNK3sce4Json5ValueixEm(a, 0)->type == 3 &&
		       *_ZNK3sce4Json5Value10getIntegerEv(_ZNK3sce4Json5ValueixEm(a, 0)) == 1, 1);
		expect("[\"a\"] back: an array whose parent is [\"a\"]",
		       _ZNK3sce4Json5Array4backEv(_ZNK3sce4Json5Value8getArrayEv(a))->type == 6 &&
		       _ZNK3sce4Json5Array4backEv(_ZNK3sce4Json5Value8getArrayEv(a))->parent == a, 1);
		expect("[\"i\"]: integer -5", _ZNK3sce4Json5ValueixEPKc(&d, "i")->type == 2 &&
		       *_ZNK3sce4Json5Value10getIntegerEv(_ZNK3sce4Json5ValueixEPKc(&d, "i")) == -5, 1);
		expect("[\"min\"]: integer INT64_MIN", _ZNK3sce4Json5ValueixEPKc(&d, "min")->type == 2 &&
		       *_ZNK3sce4Json5Value10getIntegerEv(_ZNK3sce4Json5ValueixEPKc(&d, "min")) == INT64_MIN, 1);
		expect("[\"u\"]: unsigned 2^64-1", _ZNK3sce4Json5ValueixEPKc(&d, "u")->type == 3 &&
		       _ZNK3sce4Json5ValueixEPKc(&d, "u")->payload == UINT64_MAX, 1);
		expect("[\"big\"]: below INT64_MIN, a real", _ZNK3sce4Json5ValueixEPKc(&d, "big")->type, 4);
		expect("[\"r\"]: real 1.5", *_ZNK3sce4Json5Value7getRealEv(_ZNK3sce4Json5ValueixEPKc(&d, "r")) == 1.5, 1);
		expect("[\"b\"]: true", *_ZNK3sce4Json5Value10getBooleanEv(_ZNK3sce4Json5ValueixEPKc(&d, "b")), 1);
		expect_str("[\"z\"]: U+0000 dropped", val_str(_ZNK3sce4Json5ValueixEPKc(&d, "z")), "q");
		expect("[\"o\"][0]: the member by index", _ZNK3sce4Json5ValueixEm(_ZNK3sce4Json5ValueixEPKc(&d, "o"), 0)->type, 5);
		const struct json_value *none = _ZNK3sce4Json5ValueixEPKc(&d, "none");
		expect("a missing key: the shared null", none->type == 0 && none == _ZNK3sce4Json5ValueixEm(&d, 99), 1);
		expect("getReal on an integer: the default 0", *_ZNK3sce4Json5Value7getRealEv(_ZNK3sce4Json5ValueixEPKc(&d, "i")) == 0, 1);
		expect("getBoolean on a string: false", *_ZNK3sce4Json5Value10getBooleanEv(_ZNK3sce4Json5ValueixEPKc(&d, "s")), 0);
		expect("getArray on an object: an empty array", _ZNK3sce4Json5Array4sizeEv(_ZNK3sce4Json5Value8getArrayEv(&d)), 0);
		expect("getObject on an array: an empty object", _ZNK3sce4Json6Object4sizeEv(_ZNK3sce4Json5Value9getObjectEv(a)), 0);
		/* big: 19 digits by multiply-add round at each step: -9.2233720368547779e+18, not the
		 * correctly rounded -9.2233720368547758e+18 */
		expect_str("serialize: keys in strcmp order, / escaped, U+00E9 as UTF-8, big as %.17g", ser(&d),
			   "{\"a\":[1,\"x\",null,[2]],\"b\":true,\"big\":-9.2233720368547779e+18,\"i\":-5,"
			   "\"min\":-9223372036854775808,\"o\":{\"k\":\"v\"},\"r\":1.5,\"s\":\"a\xc3\xa9\\/\\n\","
			   "\"u\":18446744073709551615,\"z\":\"q\"}");

		/* a parse into an object adds to it; a repeated key reuses its entry */
		expect("parse into the same object", parse(&d, "{\"i\":7,\"i\":8}"), 0);
		expect("its members kept, the repeated key once", _ZNK3sce4Json6Object4sizeEv(_ZNK3sce4Json5Value9getObjectEv(&d)) == 10 &&
		       *_ZNK3sce4Json5Value10getIntegerEv(_ZNK3sce4Json5ValueixEPKc(&d, "i")) == 8, 1);
		expect("parse: size 0", _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(&d, "1", 0), (int)0x80848101);
		static const char *const bad[] = { "[1,]", "{\"a\" 1}", "\"\\ud800\"", "\"\\udc00x\"", "tru", "-", "1.",
						   "\"a\nb\"", "{1:2}", "\"\\q\"" };
		for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
			struct json_value e;
			_ZN3sce4Json5ValueC1Ev(&e);
			char what[64];
			snprintf(what, sizeof what, "parse error: %s", bad[k]);
			expect(what, parse(&e, bad[k]), (int)0x80848101);
			_ZN3sce4Json5ValueD1Ev(&e);
		}
		char deep[1026];
		memset(deep, '[', 513);             /* a complete text 513 levels deep: refused at the 513th opening */
		memset(deep + 513, ']', 513);
		struct json_value e;
		_ZN3sce4Json5ValueC1Ev(&e);
		expect("parse: depth 513 refused", _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(&e, deep, 1026), (int)0x80848101);
		_ZN3sce4Json5ValueD1Ev(&e);
		char ok[1100];
		memset(ok, '[', 512);
		memset(ok + 512, ']', 512);
		_ZN3sce4Json5ValueC1Ev(&e);
		expect("parse: depth 512 taken", _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(&e, ok, 1024), 0);
		_ZN3sce4Json5ValueD1Ev(&e);

		/* the module's decimal conversion (not correctly rounded) and %.17g */
		_ZN3sce4Json5ValueC1Ev(&e);
		expect("parse 0.102", parse(&e, "0.102"), 0);
		const char *r102 = ser(&e);
		expect_str("0.102 as the module converts it", r102, "0.10200000000000001");
		int dec_control_ok = strcmp(r102, "0.10199999999999999") != 0;
		printf("[json2] control (must fail): the correctly rounded 0.102 \"0.10199999999999999\": %s\n",
		       dec_control_ok ? "seen as different" : "NOT seen");
		g_checks++;
		g_bad += !dec_control_ok;
		_ZN3sce4Json5ValueD1Ev(&e);

		/* spec 9 D3: leading zeros taken, the exponent counted in 32 bits */
		_ZN3sce4Json5ValueC1Ev(&e);
		expect("parse 007: unsigned 7 (D3)", parse(&e, "007") == 0 && e.type == 3 && e.payload == 7, 1);
		expect("parse 1e4294967296: the 32-bit exponent wraps to 0, real 1.0 (D3)",
		       parse(&e, "1e4294967296") == 0 && e.type == 4 && *_ZNK3sce4Json5Value7getRealEv(&e) == 1.0, 1);
		_ZN3sce4Json5ValueD1Ev(&e);

		/* spec 9 D5: a copy of a String with no storage has none either */
		struct json_string no_storage = { NULL }, no_copy;
		_ZN3sce4Json6StringC1ERKS1_(&no_copy, &no_storage);
		expect("String(a String without storage): no storage (D5)", (uintptr_t)no_copy.text, 0);
		expect_str("its c_str", _ZNK3sce4Json6String5c_strEv(&no_copy), "");
		_ZN3sce4Json6StringD1Ev(&no_copy);

		/* spec 9 D6: push_back on an Array with no storage does nothing */
		struct json_array no_array = { NULL };
		struct json_value one;
		_ZN3sce4Json5ValueC1El(&one, 1);
		int allocs6 = g_allocs;
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(&no_array, &one);
		expect("push_back on an Array without storage: nothing (D6)", no_array.items == NULL && g_allocs == allocs6, 1);
		_ZN3sce4Json5ValueD1Ev(&one);

		/* spec 8 and 9 D7: a string parsed into a string is appended; a broken one appends its prefix */
		struct json_value s7;
		_ZN3sce4Json5ValueC1EPKc(&s7, "x");
		expect("parse \"cd\" into the string \"x\"", parse(&s7, "\"cd\""), 0);
		expect_str("appended", val_str(&s7), "xcd");
		expect("parse \"ab\\q\" into it", parse(&s7, "\"ab\\q\""), (int)0x80848101);
		expect_str("the decoded prefix appended (D7)", val_str(&s7), "xcdab");
		_ZN3sce4Json5ValueD1Ev(&s7);

		/* spec 2.2: a member's Value stays put across 100 later insertions; an iterator taken
		 * before them walks on in key order */
		struct json_value st;
		_ZN3sce4Json5ValueC1Ev(&st);
		struct json_object *sto = _ZN3sce4Json5Value11referObjectEv(&st);
		struct json_string sk;
		_ZN3sce4Json6StringC1EPKc(&sk, "k50");
		struct json_value *kept_ref = _ZN3sce4Json6ObjectixERKNS0_6StringE(sto, &sk);
		_ZN3sce4Json6StringD1Ev(&sk);
		struct json_value v42;
		_ZN3sce4Json5ValueC1El(&v42, 42);
		_ZN3sce4Json5ValueaSERKS1_(kept_ref, &v42);
		struct json_iterator early, stop;
		_ZNK3sce4Json6Object5beginEv(&early, sto);
		for (int i = 0; i < 100; i++) {
			char name[8];
			snprintf(name, sizeof name, "%c%02d", i < 50 ? 'j' : 'l', i % 50);
			_ZN3sce4Json6StringC1EPKc(&sk, name);
			_ZN3sce4Json6ObjectixERKNS0_6StringE(sto, &sk);
			_ZN3sce4Json6StringD1Ev(&sk);
		}
		expect("101 members", _ZNK3sce4Json6Object4sizeEv(sto), 101);
		expect("the Value& taken first is still the member k50, 42",
		       kept_ref == _ZNK3sce4Json5ValueixEPKc(&st, "k50") && *_ZNK3sce4Json5Value10getIntegerEv(kept_ref) == 42, 1);
		_ZNK3sce4Json6Object3endEv(&stop, sto);
		char prev[8] = "";
		int walked = 0, ordered = 1;
		for (; _ZNK3sce4Json6Object8iteratorneERKS2_(&early, &stop) && walked < 200; _ZN3sce4Json6Object8iteratorppEv(&early)) {
			const char *name = _ZNK3sce4Json6String5c_strEv(&_ZNK3sce4Json6Object8iteratordeEv(&early)->key);
			ordered &= walked == 0 ? !strcmp(name, "k50") : strcmp(prev, name) < 0;
			snprintf(prev, sizeof prev, "%s", name);
			walked++;
		}
		expect("the early iterator walks k50 then l00..l49 in order", walked == 51 && ordered, 1);
		_ZN3sce4Json5ValueD1Ev(&v42);
		_ZN3sce4Json5ValueD1Ev(&st);

		/* building: constructors, set, refer*, push_back, Object copy / clear, String */
		struct json_value vb, vi, vr, vs, vinf, vnan, root;
		_ZN3sce4Json5ValueC1Eb(&vb, true);
		_ZN3sce4Json5ValueC1El(&vi, -3);
		_ZN3sce4Json5ValueC1Ed(&vr, 0.1);
		_ZN3sce4Json5ValueC1EPKc(&vs, "q\"\\\x01\x7f");
		_ZN3sce4Json5ValueC1Ed(&vinf, -INFINITY);
		_ZN3sce4Json5ValueC1Ed(&vnan, NAN);
		expect("Value(bool, long, double, const char *): types 1 2 4 5",
		       vb.type == 1 && vi.type == 2 && vr.type == 4 && vs.type == 5, 1);
		_ZN3sce4Json5ValueC1Ev(&root);
		struct json_array *arr = _ZN3sce4Json5Value10referArrayEv(&root);
		expect("referArray on null: an empty array", root.type == 6 && _ZNK3sce4Json5Array4sizeEv(arr) == 0, 1);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vb);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vi);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vr);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vs);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vinf);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(arr, &vnan);
		expect("push_back: copies whose parent is the root", _ZNK3sce4Json5Array4sizeEv(arr) == 6 &&
		       _ZNK3sce4Json5Array4backEv(arr)->parent == &root && _ZNK3sce4Json5Array4backEv(arr) != &vnan, 1);
		expect_str("serialize: escapes, 0.1 in 17 digits, format 2 keeps -inf and nan", ser(&root),
			   "[true,-3,0.10000000000000001,\"q\\\"\\\\\\u0001\\u007f\",-inf,nan]");
		struct json_string out;
		_ZN3sce4Json6StringC1EPKc(&out, "X");
		expect("serialize appends", _ZN3sce4Json5Value9serializeERNS0_6StringE(&vi, &out), 0);
		expect_str("serialize appends: text", _ZNK3sce4Json6String5c_strEv(&out), "X-3");
		expect("String::length", _ZNK3sce4Json6String6lengthEv(&out), 3);
		struct json_string empty, copy;
		_ZN3sce4Json6StringC1Ev(&empty);
		_ZN3sce4Json6StringC1Ev(&copy);
		expect("String(): empty", _ZNK3sce4Json6String6lengthEv(&empty), 0);
		_ZN3sce4Json6StringaSERKS1_(&copy, &out);
		_ZN3sce4Json6StringaSERKS1_(&copy, &copy);
		expect_str("String::operator= (and onto itself)", _ZNK3sce4Json6String5c_strEv(&copy), "X-3");
		_ZN3sce4Json5Value3setENS0_9ValueTypeE(&root, 7);
		expect("set(object): the array gone, an empty object", root.type == 7 &&
		       _ZNK3sce4Json6Object4sizeEv(_ZNK3sce4Json5Value9getObjectEv(&root)) == 0, 1);
		struct json_object *ro = _ZN3sce4Json5Value11referObjectEv(&root);
		_ZN3sce4Json5ValueaSERKS1_(_ZN3sce4Json6ObjectixERKNS0_6StringE(ro, &copy), &vs);
		struct json_object o3;
		_ZN3sce4Json6ObjectC1Ev(&o3);
		_ZN3sce4Json6ObjectaSERKS1_(&o3, ro);
		struct json_value vo;
		_ZN3sce4Json5ValueC1ERKNS0_6ObjectE(&vo, &o3);
		expect("Value(Object): a deep copy, its member's parent the new value", vo.type == 7 &&
		       _ZNK3sce4Json5ValueixEPKc(&vo, "X-3")->parent == &vo &&
		       _ZNK3sce4Json5ValueixEPKc(&vo, "X-3") != _ZNK3sce4Json5ValueixEPKc(&root, "X-3"), 1);
		_ZN3sce4Json6Object5clearEv(&o3);
		expect("Object::clear", _ZNK3sce4Json6Object4sizeEv(&o3), 0);
		expect_str("the copy is untouched by clear", val_str(_ZNK3sce4Json5ValueixEPKc(&vo, "X-3")), "q\"\\\x01\x7f");
		_ZN3sce4Json6ObjectD1Ev(&o3);
		struct json_value *all[] = { &vb, &vi, &vr, &vs, &vinf, &vnan, &root, &vo, &d };
		for (unsigned k = 0; k < sizeof all / sizeof *all; k++)
			_ZN3sce4Json5ValueD1Ev(all[k]);
		_ZN3sce4Json6StringD1Ev(&out);
		_ZN3sce4Json6StringD1Ev(&empty);
		_ZN3sce4Json6StringD1Ev(&copy);
		expect("lot 7: every block back", g_nlive, base);
		expect("lot 7: no foreign or double free", g_foreign, 0);
		expect("terminate from a non-owner: 0x80848110", _ZN3sce4Json11Initializer9terminateEv(other), (int)0x80848110);
	}

	/* title F's rows (research/libSceJson2-spec.md): an executable with a compiled SDK of 9.59 at
	 * PT_SCE_PROCPARAM +0x10 (the value title F carries), so the module's model from 6.00 on */
	static uint8_t procparam[0x40];
	uint32_t compiled_sdk = 0x09590001;
	memcpy(procparam + 0x10, &compiled_sdk, 4);
	g_ariel.procparam = procparam;
	int f_mismatch_order_ok = 0, f_fallback_ok = 0;
	{
		uint8_t p2[0x28];
		_ZN3sce4Json14InitParameter2C1Ev(p2);
		_ZN3sce4Json14InitParameter225setSpecialFloatFormatTypeENS0_22SpecialFloatFormatTypeE(p2, 0);
		expect("setSpecialFloatFormatType(0) at +0x18", *(int32_t *)(p2 + 0x18), 0);
		_ZN3sce4Json14InitParameter225setSpecialFloatFormatTypeENS0_22SpecialFloatFormatTypeE(p2, 7);
		expect("setSpecialFloatFormatType(7): stored as given", *(int32_t *)(p2 + 0x18), 7);

		/* String == const char * */
		struct json_string hs;
		_ZN3sce4Json6StringC1EPKc(&hs, "hello");
		expect("String == \"hello\"", _ZNK3sce4Json6StringeqEPKc(&hs, "hello"), 1);
		expect("String == \"hell\"", _ZNK3sce4Json6StringeqEPKc(&hs, "hell"), 0);
		expect("String == NULL: false", _ZNK3sce4Json6StringeqEPKc(&hs, NULL), 0);

		/* Array(), Value(const Array &), count, referValue, getValue */
		struct json_array ar;
		_ZN3sce4Json5ArrayC1Ev(&ar);
		expect("Array(): storage, size 0", ar.items != NULL && _ZNK3sce4Json5Array4sizeEv(&ar) == 0, 1);
		struct json_value e1, e2, va, vt, vu;
		_ZN3sce4Json5ValueC1El(&e1, -1);
		_ZN3sce4Json5ValueC1Em(&e2, 0x8000000000000001ull);
		expect("Value(unsigned long): type 3, the 64 bits", e2.type == 3 && e2.payload == 0x8000000000000001ull, 1);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(&ar, &e1);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(&ar, &e2);
		_ZN3sce4Json5ValueC1ERKNS0_5ArrayE(&va, &ar);
		expect("Value(const Array &): an array of 2, elements' parent the value", va.type == 6 &&
		       _ZNK3sce4Json5Value5countEv(&va) == 2 && _ZNK3sce4Json5ValueixEm(&va, 1)->parent == &va, 1);
		expect("getUInteger on the integer -1: the same 64 bits", *_ZNK3sce4Json5Value11getUIntegerEv(_ZNK3sce4Json5ValueixEm(&va, 0)), -1);
		expect("getInteger on the unsigned: the same 64 bits", *_ZNK3sce4Json5Value10getIntegerEv(&e2), (long long)0x8000000000000001ull);
		expect("referValue(1): the element operator[] answers", _ZN3sce4Json5Value10referValueEm(&va, 1) == _ZNK3sce4Json5ValueixEm(&va, 1), 1);
		expect("referValue(2): NULL", (uintptr_t)_ZN3sce4Json5Value10referValueEm(&va, 2), 0);
		expect("referValue on an integer: NULL", (uintptr_t)_ZN3sce4Json5Value10referValueEm(&e1, 0), 0);
		expect("getValue(0) is operator[](0)", _ZNK3sce4Json5Value8getValueEm(&va, 0) == _ZNK3sce4Json5ValueixEm(&va, 0), 1);
		expect("count on an integer: 0", _ZNK3sce4Json5Value5countEv(&e1), 0);
		struct json_array empty_ar = { NULL };
		_ZN3sce4Json5ValueC1ERKNS0_5ArrayE(&vu, &empty_ar);
		expect("Value(an Array without storage): null", vu.type, 0);
		_ZN3sce4Json5ArrayD1Ev(&ar);
		expect("~Array: the handle cleared", (uintptr_t)ar.items, 0);

		/* Value(ValueType) */
		int types_ok = 1;
		for (int t = 0; t <= 7; t++) {
			struct json_value x;
			_ZN3sce4Json5ValueC1ENS0_9ValueTypeE(&x, t);
			types_ok &= x.type == t && (t < 5 ? x.payload == 0 : x.payload != 0) && _ZNK3sce4Json5Value5countEv(&x) == 0;
			_ZN3sce4Json5ValueD1Ev(&x);
		}
		expect("Value(ValueType) 0-7: the type, empty", types_ok, 1);

		/* set(bool / long / unsigned long), operator bool */
		_ZN3sce4Json5ValueC1EPKc(&vt, "s");
		_ZN3sce4Json5Value3setEb(&vt, true);
		expect("set(bool) on a string: a boolean true", vt.type == 1 && _ZNK3sce4Json5ValuecvbEv(&vt), 1);
		_ZN3sce4Json5Value3setEl(&vt, 0);
		expect("set(long 0): integer, operator bool false", vt.type == 2 && !_ZNK3sce4Json5ValuecvbEv(&vt), 1);
		_ZN3sce4Json5Value3setEm(&vt, 5);
		expect("set(unsigned long 5): unsigned, operator bool true", vt.type == 3 && vt.payload == 5 && _ZNK3sce4Json5ValuecvbEv(&vt), 1);
		struct json_value bn, bnan, bz, bs0, bs1;
		_ZN3sce4Json5ValueC1Ev(&bn);
		_ZN3sce4Json5ValueC1Ed(&bnan, NAN);
		_ZN3sce4Json5ValueC1Ed(&bz, 0.0);
		_ZN3sce4Json5ValueC1EPKc(&bs0, "");
		_ZN3sce4Json5ValueC1EPKc(&bs1, "a");
		expect("operator bool: null false, NaN true, 0.0 false, \"\" false, \"a\" true, array true",
		       !_ZNK3sce4Json5ValuecvbEv(&bn) && _ZNK3sce4Json5ValuecvbEv(&bnan) && !_ZNK3sce4Json5ValuecvbEv(&bz) &&
		       !_ZNK3sce4Json5ValuecvbEv(&bs0) && _ZNK3sce4Json5ValuecvbEv(&bs1) && _ZNK3sce4Json5ValuecvbEv(&va), 1);

		/* set(const String &): the same type keeps its handle; a source the value holds is copied first */
		struct json_value sv;
		_ZN3sce4Json5ValueC1EPKc(&sv, "one");
		uint64_t handle = sv.payload;
		void *header = *(void **)(uintptr_t)sv.payload;
		_ZN3sce4Json5Value3setERKNS0_6StringE(&sv, &hs);
		expect("set(String) on a string: its handle kept, the text copied", sv.payload == handle &&
		       !strcmp(val_str(&sv), "hello"), 1);
		expect("set(String) on a string: its 24-byte header kept, the characters copied into it (spec 4.5)",
		       *(void **)(uintptr_t)sv.payload == header, 1);
		struct json_string no_text = { NULL };
		_ZN3sce4Json5Value3setERKNS0_6StringE(&sv, &no_text);
		expect_str("set(a String without storage): unchanged", val_str(&sv), "hello");
		struct json_value ov;
		_ZN3sce4Json5ValueC1Ev(&ov);
		expect("parse an object", parse(&ov, "{\"k\":\"inner\",\"n\":[1,2]}"), 0);
		_ZN3sce4Json5Value3setERKNS0_6StringE(&ov, _ZNK3sce4Json5Value9getStringEv(_ZNK3sce4Json5ValueixEPKc(&ov, "k")));
		expect_str("set(its own member's String): a string", ov.type == 5 ? val_str(&ov) : "(not a string)", "inner");
		/* set(const Array &), set(const Object &) */
		struct json_value av;
		_ZN3sce4Json5ValueC1ENS0_9ValueTypeE(&av, 6);
		uint64_t ahandle = av.payload;
		_ZN3sce4Json5Value3setERKNS0_5ArrayE(&av, _ZNK3sce4Json5Value8getArrayEv(&va));
		expect("set(Array) on an array: handle kept, 2 elements, parent the value", av.payload == ahandle &&
		       _ZNK3sce4Json5Value5countEv(&av) == 2 && _ZNK3sce4Json5ValueixEm(&av, 0)->parent == &av, 1);
		struct json_object obj;
		_ZN3sce4Json6ObjectC1Ev(&obj);
		struct json_string ka;
		_ZN3sce4Json6StringC1EPKc(&ka, "a");
		_ZN3sce4Json5ValueaSERKS1_(_ZN3sce4Json6ObjectixERKNS0_6StringE(&obj, &ka), &e1);
		_ZN3sce4Json5Value3setERKNS0_6ObjectE(&av, &obj);
		expect("set(Object) on an array: an object of 1, its member's parent the value", av.type == 7 &&
		       _ZNK3sce4Json5Value5countEv(&av) == 1 && _ZNK3sce4Json5ValueixEPKc(&av, "a")->parent == &av, 1);
		struct json_object no_obj = { NULL };
		_ZN3sce4Json5Value3setERKNS0_6ObjectE(&av, &no_obj);
		expect("set(an Object without storage): unchanged", av.type == 7 && _ZNK3sce4Json5Value5countEv(&av) == 1, 1);
		_ZN3sce4Json6ObjectD1Ev(&obj);

		/* the handlers: a root Value, then lookups and getters on it and its children */
		struct json_value root, ans_s, ans_i, ans_d, ans_b;
		_ZN3sce4Json5ValueC1EPKc(&ans_s, "from-handler");
		_ZN3sce4Json5ValueC1El(&ans_i, 42);
		_ZN3sce4Json5ValueC1Ed(&ans_d, 2.5);
		_ZN3sce4Json5ValueC1Eb(&ans_b, true);
		int pre_root = g_nlive;
		_ZN3sce4Json5ValueC1Ev(&root);
		expect("parse the root", parse(&root, "{\"i\":3,\"s\":\"x\",\"z\":null,\"o\":{}}"), 0);
		const struct json_value *ci = _ZNK3sce4Json5ValueixEPKc(&root, "i");
		const struct json_value *cs = _ZNK3sce4Json5ValueixEPKc(&root, "s");
		const struct json_value *cz = _ZNK3sce4Json5ValueixEPKc(&root, "z");
		const struct json_value *none0 = _ZNK3sce4Json5ValueixEPKc(&root, "none");
		expect("setTypeMismatchHandler on a child: 0x80848104",
		       _ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_((struct json_value *)ci, t_mismatch, NULL),
		       (int)0x80848104);
		int blocks = g_nlive;
		int ctx;
		expect("setTypeMismatchHandler on the root: 0",
		       _ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(&root, t_mismatch, &ctx), 0);
		expect("its first handler: auxiliary 72 + fallback 32 + record 16, three blocks", g_nlive - blocks, 3);
		const uint64_t *aux = root.auxiliary;
		const struct json_value *fallback = (const struct json_value *)(uintptr_t)aux[2];
		const uint64_t *rec = (const uint64_t *)(uintptr_t)aux[3];
		expect("auxiliary: null access 0, fallback's parent the root, record at +24 (callback, context), +32..+71 zero",
		       aux[0] == 0 && aux[1] == 0 && fallback->parent == &root && fallback->type == 0 &&
		       rec[0] == (uintptr_t)t_mismatch && rec[1] == (uintptr_t)&ctx && !aux[4] && !aux[5] && !aux[6] && !aux[7] && !aux[8], 1);
		_ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(&root, t_mismatch, &ctx);
		expect("set again: the record reused, no new block", g_nlive - blocks, 3);

		g_m_answer = &ans_i;
		expect("getInteger on the child string: the handler's 42", *_ZNK3sce4Json5Value10getIntegerEv(cs), 42);
		expect("type mismatch called (type 2, value, parent the root, context)", g_m_calls == 1 && g_m_type == 2 &&
		       g_m_value == cs && g_m_parent == &root && g_m_ctx == &ctx, 1);
		/* the control's swapped order: (parent, value) where the module passes (value, parent) */
		f_mismatch_order_ok = !(g_m_value == &root && g_m_parent == cs);
		g_m_answer = &ans_s;
		expect("getString on the root object: the handler's string's handle",
		       _ZNK3sce4Json5Value9getStringEv(&root) == (const struct json_string *)(uintptr_t)ans_s.payload &&
		       g_m_type == 5 && g_m_parent == NULL, 1);
		expect("getInteger on the child integer: no handler", *_ZNK3sce4Json5Value10getIntegerEv(ci) == 3 && g_m_calls == 2, 1);
		g_m_answer = &ans_d;
		expect("getUInteger: the handler answers a real, the default 0", *_ZNK3sce4Json5Value11getUIntegerEv(cs) == 0 &&
		       g_m_calls == 3 && g_m_type == 3, 1);
		g_m_answer = &ans_b;
		g_reenter = ci;
		expect("getBoolean on the string: true from the handler", *_ZNK3sce4Json5Value10getBooleanEv(cs), 1);
		expect("inside the handler a getter calls no handler: the default false, one call", g_reenter_bool == 0 && g_m_calls == 4, 1);
		g_reenter = NULL;
		expect("operator bool on the integer 3: the handler's true, type 1", _ZNK3sce4Json5ValuecvbEv(ci) && g_m_type == 1 &&
		       g_m_calls == 5, 1);
		g_m_answer = &ans_i;
		expect("operator bool: the handler answers an integer, false", _ZNK3sce4Json5ValuecvbEv(ci) == 0 && g_m_calls == 6, 1);
		expect("getReal on the null child: the type mismatch handler (no null access set), default 0",
		       *_ZNK3sce4Json5Value7getRealEv(cz) == 0 && g_m_calls == 7 && g_m_type == 4, 1);
		expect("setNullAccessCallBack: 0, no new block",
		       _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(&root, t_null_access, NULL) == 0 &&
		       g_nlive - blocks == 3 && aux[0] == (uintptr_t)t_null_access, 1);
		g_n_answer = &ans_d;
		expect("getReal on the null child: the null access callback's 2.5 (type 4, parent the root)",
		       *_ZNK3sce4Json5Value7getRealEv(cz) == 2.5 && g_n_calls == 1 && g_n_type == 4 && g_n_parent == &root &&
		       g_m_calls == 7, 1);

		/* failed lookups: no element handler yet, the root's fallback */
		expect("a missing key, before: the shared null; with an auxiliary: the root's fallback",
		       none0 != fallback && _ZNK3sce4Json5ValueixEPKc(&root, "none") == fallback, 1);
		f_fallback_ok = _ZNK3sce4Json5ValueixEPKc(&root, "none") != none0;
		expect("setElementAccessFailureHandler: 0, one more block (its record)",
		       _ZN3sce4Json5Value30setElementAccessFailureHandlerEPFviPKNS0_6StringEPKmPKS1_S8_PvES9_(&root, t_element, NULL) == 0 &&
		       g_nlive - blocks == 4, 1);
		expect("operator[](\"nope\"): the fallback", _ZNK3sce4Json5ValueixEPKc(&root, "nope") == fallback, 1);
		expect("element handler: 0x80848115, key \"nope\", no index, parent NULL, the root", g_e_calls == 1 &&
		       g_e_error == (int)0x80848115 && !strcmp(g_e_key, "nope") && g_e_index == -1 && g_e_parent == NULL && g_e_value == &root, 1);
		expect("operator[](99) on the object: the fallback", _ZNK3sce4Json5ValueixEm(&root, 99) == fallback, 1);
		expect("element handler: 0x80848116, index 99", g_e_calls == 2 && g_e_error == (int)0x80848116 && g_e_index == 99 &&
		       !strcmp(g_e_key, "(none)"), 1);
		_ZNK3sce4Json5ValueixEPKc(ci, "k");
		expect("a key in an integer child: 0x80848117, parent the root", g_e_calls == 3 && g_e_error == (int)0x80848117 &&
		       g_e_parent == &root && g_e_value == ci, 1);
		expect("getValue(0) on an integer: the fallback, 0x80848118", _ZNK3sce4Json5Value8getValueEm(ci, 0) == fallback &&
		       g_e_calls == 4 && g_e_error == (int)0x80848118 && g_e_index == 0, 1);
		struct json_string kz;
		_ZN3sce4Json6StringC1EPKc(&kz, "s");
		expect("getValue(String \"s\"): the member, no handler", _ZNK3sce4Json5Value8getValueERKNS0_6StringE(&root, &kz) == cs &&
		       g_e_calls == 4, 1);
		_ZN3sce4Json6StringD1Ev(&kz);
		_ZNK3sce4Json5ValueixEPKc(fallback, "x");
		expect("a lookup on the fallback itself: no handler", g_e_calls, 4);
		expect("getValue(a String without storage): the module's null, no handler",
		       _ZNK3sce4Json5Value8getValueERKNS0_6StringE(&root, &no_text)->type == 0 &&
		       _ZNK3sce4Json5Value8getValueERKNS0_6StringE(&root, &no_text) != fallback && g_e_calls == 4, 1);

		/* special floats */
		expect("setSpecialFloatHandler: 0, one more block",
		       _ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_(&root, t_special, NULL) == 0 &&
		       g_nlive - blocks == 5, 1);
		struct json_value *co = (struct json_value *)_ZNK3sce4Json5ValueixEPKc(&root, "o");
		struct json_string kb;
		_ZN3sce4Json6StringC1EPKc(&kb, "b");
		struct json_value *cb = _ZN3sce4Json6ObjectixERKNS0_6StringE(_ZN3sce4Json5Value11referObjectEv(co), &kb);
		_ZN3sce4Json6StringD1Ev(&kb);
		expect("parse 1e999 into a grandchild", parse(cb, "1e999"), 0);
		expect_str("the special-float handler's answer replaces it (function 1, no error flag, parent o)",
			   cb->type == 5 && g_f_calls == 1 && g_f_function == 1 && g_f_x == INFINITY && !g_f_error_given &&
			   g_f_parent == co ? val_str(cb) : "(not called right)", "big");
		struct json_value inf;
		_ZN3sce4Json5ValueC1Ed(&inf, -INFINITY);    /* no handler on this root: format 2 keeps it */
		expect("Value(-inf) on its own root: a real (format 2)", inf.type, 4);
		_ZN3sce4Json5ValueaSERKS1_(cb, &inf);
		expect_str("a copied -inf goes to the root's handler (spec 9 D4): function 1, no error flag, parent o",
			   cb->type == 5 && g_f_calls == 2 && g_f_function == 1 && g_f_x == -INFINITY && !g_f_error_given &&
			   g_f_parent == co ? val_str(cb) : "(not called right)", "big");
		/* a null handler is stored and never called: the copy keeps the real by the format */
		_ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_(&root, NULL, NULL);
		_ZN3sce4Json5ValueaSERKS1_(cb, &inf);
		expect("a null special-float handler: the copied -inf kept as a real, no call", cb->type == 4 && g_f_calls == 2, 1);
		_ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_(&root, t_special, NULL);
		expect_str("serialize: function 0 with an error flag, the answer serialised",
			   ser(&root), "{\"i\":3,\"o\":{\"b\":\"big\"},\"s\":\"x\",\"z\":null}");
		expect("special-float handler: function 0, -inf, an error flag", g_f_calls == 3 && g_f_function == 0 &&
		       g_f_x == -INFINITY && g_f_error_given, 1);
		g_f_set_error = 1;
		struct json_string sout;
		_ZN3sce4Json6StringC1Ev(&sout);
		expect("serialize: the handler sets the error flag, 0x80848114",
		       _ZN3sce4Json5Value9serializeERNS0_6StringE(&root, &sout), (int)0x80848114);
		_ZN3sce4Json6StringD1Ev(&sout);
		g_f_set_error = 0;
		_ZN3sce4Json5ValueD1Ev(&inf);

		_ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(&root, NULL, NULL);
		expect("a null type mismatch handler: not called, the default", *_ZNK3sce4Json5Value10getIntegerEv(cs) == 0 &&
		       g_m_calls == 7 && rec == (const uint64_t *)(uintptr_t)aux[3] && rec[0] == 0, 1);
		_ZN3sce4Json5ValueD1Ev(&root);
		expect("~Value: the tree, auxiliary, fallback and records back", g_nlive, pre_root);

		struct json_value *fv[] = { &e1, &e2, &va, &vt, &vu, &bn, &bnan, &bz, &bs0, &bs1, &sv, &ov, &av,
					    &ans_s, &ans_i, &ans_d, &ans_b };
		for (unsigned k = 0; k < sizeof fv / sizeof *fv; k++)
			_ZN3sce4Json5ValueD1Ev(fv[k]);
		_ZN3sce4Json6StringD1Ev(&hs);
		_ZN3sce4Json6StringD1Ev(&ka);

		/* spec 2.5 and 9 D1: the handler model from compiled SDK 6.00 or inside 0x05508700..0x0550ffff;
		 * below it a setter stops the run (seen in a child process) */
		static const struct { uint32_t sdk; int stops; } models[] = {
			{ 0x05508700, 0 }, { 0x0550ffff, 0 }, { 0x06000000, 0 }, { 0x054fffff, 1 }, { 0x05510000, 1 },
		};
		printf("[json2] the two [stop] lines next are the D1 children's, expected\n");
		for (unsigned k = 0; k < sizeof models / sizeof *models; k++) {
			char what[96];
			memcpy(procparam + 0x10, &models[k].sdk, 4);
			fflush(stdout);
			pid_t child = fork();
			if (child == 0) {
				struct json_value m;
				_ZN3sce4Json5ValueC1Ev(&m);
				int r = _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(&m, t_null_access, NULL);
				_ZN3sce4Json5ValueD1Ev(&m);
				fflush(stdout);
				_exit(r == 0 ? 0 : 1);
			}
			int status = 0;
			waitpid(child, &status, 0);
			snprintf(what, sizeof what, "compiled SDK %#010x: %s (D1)", models[k].sdk, models[k].stops ? "the setter stops" : "the setter answers 0");
			expect(what, WIFEXITED(status) ? WEXITSTATUS(status) : -1, models[k].stops ? 7 : 0);
		}
		memcpy(procparam + 0x10, &compiled_sdk, 4);

		/* the shared null Value, reached through Object::operator[] on an Object with no storage,
		 * takes no handler (0x80848120, Ariel's choice) and so never calls one */
		struct json_object no_store = { NULL };
		struct json_string kn;
		_ZN3sce4Json6StringC1EPKc(&kn, "k");
		struct json_value *shared = _ZN3sce4Json6ObjectixERKNS0_6StringE(&no_store, &kn);
		_ZN3sce4Json6StringD1Ev(&kn);
		int e_before = g_e_calls, live_before = g_nlive;
		expect("setElementAccessFailureHandler on the shared null: 0x80848120",
		       _ZN3sce4Json5Value30setElementAccessFailureHandlerEPFviPKNS0_6StringEPKmPKS1_S8_PvES9_(shared, t_element, NULL),
		       (int)0x80848120);
		_ZNK3sce4Json5ValueixEPKc(shared, "x");
		expect("the shared null: no auxiliary, no block, no handler call on a lookup",
		       shared->auxiliary == NULL && g_nlive == live_before && g_e_calls == e_before, 1);
		expect("title F's rows: every block back", g_nlive, base);
		expect("title F's rows: no foreign or double free", g_foreign, 0);
	}

	/* control: the handler-argument check must see value and parent swapped */
	g_checks++;
	if (!f_mismatch_order_ok) {
		printf("[bad] control: value and parent swapped are not seen\n");
		g_bad++;
	} else {
		printf("[json2] control (must fail): the type mismatch handler's (parent, value) order: seen as different\n");
	}
	/* control: the lookup check must tell the root's fallback from the shared null */
	g_checks++;
	if (!f_fallback_ok) {
		printf("[bad] control: the root's fallback is not told from the shared null\n");
		g_bad++;
	} else {
		printf("[json2] control (must fail): the shared null where the fallback is due: seen as different\n");
	}

	/* control: a String left undestroyed must show up as a live block */
	struct json_string leak;
	_ZN3sce4Json6StringC1EPKc(&leak, "leak");
	g_checks++;
	if (g_nlive == base) {
		printf("[bad] control: a leaked String is not seen\n");
		g_bad++;
	} else {
		printf("[json2] control (must fail): a leaked String leaves %d live blocks: seen\n", g_nlive - base);
	}
	_ZN3sce4Json6StringD1Ev(&leak);

	/* control: the iteration check sees insertion order */
	g_checks++;
	if (!strcmp("region=region-0;env=env-3;title=title-2;", order)) {
		printf("[bad] control: insertion order came back\n");
		g_bad++;
	} else {
		printf("[json2] control (must fail): insertion order differs from the walk: seen\n");
	}

	_ZN3sce4Json11InitializerD1Ev(other);
	expect("terminate from a non-owner keeps the library", g_nlive, base);
	_ZN3sce4Json11InitializerD1Ev(init);
	expect("terminate: byte 0", init[0], 0);
	expect("terminate: the context is freed", g_nlive, 0);
	{
		struct json_value nv;
		_ZN3sce4Json5ValueC1Ev(&nv);
		expect("terminated: setTypeMismatchHandler 0x80848110",
		       _ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(&nv, t_mismatch, NULL), (int)0x80848110);
		expect("terminated: setNullAccessCallBack 0x80848110",
		       _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(&nv, t_null_access, NULL), (int)0x80848110);
		expect("terminated: a missing key answers no Value", (uintptr_t)_ZNK3sce4Json5ValueixEPKc(&nv, "k"), 0);
		expect("terminated: a missing index the shared null", _ZNK3sce4Json5ValueixEm(&nv, 0) != NULL &&
		       _ZNK3sce4Json5ValueixEm(&nv, 0)->type == 0, 1);
		_ZN3sce4Json5ValueD1Ev(&nv);
	}
	{
		/* spec 6 and 9 D4 under the other formats: a -inf kept while not initialised, copied after */
		struct json_value kept, c1, arr1, n0;
		_ZN3sce4Json5ValueC1Ed(&kept, -INFINITY);
		expect("terminated: Value(-inf) kept as a real", kept.type, 4);
		*(int32_t *)(param + 0x18) = 1;
		expect("initialize, format 1", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), 0);
		_ZN3sce4Json5ValueC1Ev(&c1);
		_ZN3sce4Json5ValueaSERKS1_(&c1, &kept);
		expect("format 1: a copied -inf becomes null (D4)", c1.type, 0);
		_ZN3sce4Json5ValueC1Ev(&arr1);
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(_ZN3sce4Json5Value10referArrayEv(&arr1), &kept);
		expect("format 1: push_back of -inf gives a null element (D4)", _ZNK3sce4Json5ValueixEm(&arr1, 0)->type, 0);
		_ZN3sce4Json5ValueD1Ev(&c1);
		_ZN3sce4Json5ValueD1Ev(&arr1);
		_ZN3sce4Json11InitializerD1Ev(init);
		*(int32_t *)(param + 0x18) = 0;
		expect("initialize, format 0", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), 0);
		_ZN3sce4Json5ValueC1Ev(&c1);
		_ZN3sce4Json5ValueaSERKS1_(&c1, &kept);
		expect_str("format 0: a copied -inf becomes the string \"-inf\" (D4)", c1.type == 5 ? val_str(&c1) : "(not a string)", "-inf");
		_ZN3sce4Json5ValueC1Ed(&n0, NAN);
		expect_str("format 0: Value(NaN) is the string \"nan\" (spec 6)", n0.type == 5 ? val_str(&n0) : "(not a string)", "nan");
		_ZN3sce4Json5ValueD1Ev(&c1);
		_ZN3sce4Json5ValueD1Ev(&n0);
		_ZN3sce4Json5ValueD1Ev(&kept);
		_ZN3sce4Json11InitializerD1Ev(init);
		expect("formats 0 and 1: every block back", g_nlive, 0);
		*(int32_t *)(param + 0x18) = 2;
	}
	expect("initialize after terminate", _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(init, param), 0);
	_ZN3sce4Json11InitializerD1Ev(init);
	_ZN3sce4Json12MemAllocatorD2Ev(&alloc);
	expect("all blocks freed", g_nlive, 0);

	printf("[json2] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
