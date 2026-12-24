// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_auth_authorized_app_dialog.c
 * (libSceNpAuthAuthorizedAppDialog, offline) against research/clean-room/np-auth.md 2 and 3.4,
 * written from that specification alone: each numbered answer of Open and their precedence (a bad
 * argument before an uninitialised status), every argument rule accepted and refused, how much of
 * the application name and the text Open reads, a user service not initialised, and the kept
 * status calls. Run by `make -C system check`. Exit 0 = every expectation held.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceUserServiceInitialize(const void *param);
int sceNpAuthAuthorizedAppDialogInitialize(void);
int sceNpAuthAuthorizedAppDialogOpen(const void *param);
int sceNpAuthAuthorizedAppDialogUpdateStatus(void);
int sceNpAuthAuthorizedAppDialogGetStatus(void);
int sceNpAuthAuthorizedAppDialogGetResult(int32_t *result);
int sceNpAuthAuthorizedAppDialogClose(void);
int sceNpAuthAuthorizedAppDialogTerminate(void);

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
	uint64_t size;
	int32_t user_id;
	uint32_t pad60;
	const char *application;
	const char *text;
	uint32_t mode, pad84;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct param) == 120, "SceNpAuthAuthorizedAppDialogParam");
_Static_assert(offsetof(struct param, mode) == 80, "mode at 80");

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* a text of len characters ending exactly at a page with no access: reading past its NUL (or past
 * 1025 bytes) faults */
static char *g_guard;          /* two pages, the second PROT_NONE */
static long g_page;
static const char *edge_text(size_t len, bool nul)
{
	size_t n = len + (nul ? 1 : 0);
	char *t = g_guard + g_page - n;
	memset(t, 'x', len);
	if (nul)
		t[len] = 0;
	return t;
}

static void fill(struct param *p)
{
	memset(p, 0, sizeof *p);
	p->base.size = sizeof p->base;
	p->base.magic = (uint32_t)(uintptr_t)p - BIAS;
	p->size = sizeof *p;
	p->user_id = USER;
	p->application = "Ariel test";
	p->text = "an application asks to use your account";
	p->mode = 0;
}

#define CASE(name, change, want) do { struct param p_; fill(&p_); { struct param *p = &p_; change; } \
	expect(name, sceNpAuthAuthorizedAppDialogOpen(&p_), want); } while (0)

static void check_arguments(int good)
{
	CASE("base size 47", p->base.size = 47, INVALID_ARGUMENT);
	CASE("a base reserved byte", p->base.reserved[0] = 1, INVALID_ARGUMENT);
	CASE("a base magic off by one", p->base.magic += 1, INVALID_ARGUMENT);
	CASE("size 119", p->size = 119, INVALID_ARGUMENT);
	CASE("size 128", p->size = 128, INVALID_ARGUMENT);
	CASE("user -1", p->user_id = -1, INVALID_ARGUMENT);
	CASE("a user not logged in", p->user_id = USER + 1, INVALID_ARGUMENT);
	CASE("application null", p->application = NULL, INVALID_ARGUMENT);
	CASE("application empty", p->application = "", INVALID_ARGUMENT);
	CASE("application: only its first byte read", p->application = edge_text(1, false), good);
	CASE("text null", p->text = NULL, INVALID_ARGUMENT);
	CASE("text empty", p->text = "", INVALID_ARGUMENT);
	CASE("text of 1 character", p->text = "a", good);
	CASE("text of 1024 characters, its NUL the last byte read", p->text = edge_text(1024, true), good);
	CASE("text of 1025 characters", p->text = edge_text(1025, true), INVALID_ARGUMENT);
	CASE("text: no NUL in 1025 bytes, nothing past them read", p->text = edge_text(1025, false), INVALID_ARGUMENT);
	CASE("mode 1", p->mode = 1, good);
	CASE("mode 2", p->mode = 2, INVALID_ARGUMENT);
	CASE("mode 0xffffffff", p->mode = 0xffffffffu, INVALID_ARGUMENT);
	CASE("a reserved byte", p->reserved[31] = 4, INVALID_ARGUMENT);
	CASE("padding is not checked", (p->pad60 = 0xffffffffu, p->pad84 = 0xffffffffu), good);
	CASE("a good param", (void)p, good);
}

int main(void)
{
	g_page = sysconf(_SC_PAGESIZE);
	g_guard = mmap(NULL, 2 * g_page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (g_guard == MAP_FAILED || mprotect(g_guard + g_page, g_page, PROT_NONE)) {
		printf("[bad] the guard page\n");
		return 1;
	}

	/* the user service not initialised: nobody is logged in */
	expect("Initialize", sceNpAuthAuthorizedAppDialogInitialize(), 0);
	CASE("user service not initialised: INVALID_ARGUMENT for the user", (void)p, INVALID_ARGUMENT);
	expect("Terminate", sceNpAuthAuthorizedAppDialogTerminate(), 0);
	expect("user service", sceUserServiceInitialize(NULL), 0);

	/* before Initialize: null first, then the arguments, then the status */
	expect("status before Initialize", sceNpAuthAuthorizedAppDialogGetStatus(), NONE);
	expect("Open(null) before Initialize: ARG_NULL", sceNpAuthAuthorizedAppDialogOpen(NULL), ARG_NULL);
	check_arguments(NOT_INITIALIZED);
	int32_t res = 0x55;
	expect("GetResult(null) before Initialize", sceNpAuthAuthorizedAppDialogGetResult(NULL), ARG_NULL);
	expect("GetResult before Initialize", sceNpAuthAuthorizedAppDialogGetResult(&res), NOT_INITIALIZED);
	expect("Close before Initialize", sceNpAuthAuthorizedAppDialogClose(), NOT_INITIALIZED);
	expect("Terminate before Initialize", sceNpAuthAuthorizedAppDialogTerminate(), NOT_INITIALIZED);

	expect("Initialize", sceNpAuthAuthorizedAppDialogInitialize(), 0);
	expect("Initialize again", sceNpAuthAuthorizedAppDialogInitialize(), ALREADY_INITIALIZED);
	expect("... INITIALIZED", sceNpAuthAuthorizedAppDialogGetStatus(), INITIALIZED);
	expect("GetResult before Open", sceNpAuthAuthorizedAppDialogGetResult(&res), NOT_FINISHED);
	expect("... nothing written", res, 0x55);
	CASE("a refused Open leaves the status", p->mode = 3, INVALID_ARGUMENT);
	expect("... INITIALIZED", sceNpAuthAuthorizedAppDialogGetStatus(), INITIALIZED);
	CASE("Open: 0", (void)p, 0);
	expect("... FINISHED at once", sceNpAuthAuthorizedAppDialogGetStatus(), FINISHED);
	expect("... UpdateStatus FINISHED", sceNpAuthAuthorizedAppDialogUpdateStatus(), FINISHED);
	int32_t two[2] = { 0x55, 0x66 };
	expect("GetResult: USER_CANCELED", sceNpAuthAuthorizedAppDialogGetResult(two), 1);
	expect("... written USER_CANCELED", two[0], 1);
	expect("... nothing past it", two[1], 0x66);
	expect("Close when FINISHED", sceNpAuthAuthorizedAppDialogClose(), NOT_RUNNING);
	check_arguments(0);     /* from FINISHED: every good one answers 0 again */
	expect("Terminate", sceNpAuthAuthorizedAppDialogTerminate(), 0);
	expect("... NONE", sceNpAuthAuthorizedAppDialogGetStatus(), NONE);
	printf("[np_auth_authorized_app_dialog] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
