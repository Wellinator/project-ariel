// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/web_browser_dialog.c against
 * research/clean-room/misc.md 3.2: the class C model (every dialog finishes at once, cancelled by
 * the user), the status paths, the argument rules and what the result writes. Run by
 * `make -C system check`. Exit 0 = every expectation held. Controls: each check was seen failing
 * against a mutant of the library on a copy (listed in the commit that wrote this test).
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceWebBrowserDialogInitialize(void);
int sceWebBrowserDialogTerminate(void);
int sceWebBrowserDialogOpen(const void *param);
int sceWebBrowserDialogOpenForPredeterminedContent(const void *param, const void *allow);
int sceWebBrowserDialogClose(void);
int sceWebBrowserDialogGetStatus(void);
int sceWebBrowserDialogUpdateStatus(void);
int sceWebBrowserDialogGetResult(void *result);

enum { NONE = 0, INITIALIZED = 1, RUNNING = 2, FINISHED = 3 };
#define NOT_INIT        ((int)0x80B80003u)
#define ALREADY         ((int)0x80B80004u)
#define NOT_FINISHED    ((int)0x80B80005u)
#define PARAMETER       ((int)0x80B8000Au)
#define NOT_RUNNING     ((int)0x80B8000Bu)
#define ARG_NULL        ((int)0x80B8000Du)

/* the records as a title lays them out (misc.md 3.2) */
struct result { int32_t result; uint8_t pad[4]; void *extended; uint8_t reserved[240]; };
struct extended { uint64_t size; uint32_t type; char content[2048]; uint8_t reserved0[4];
		  char *extended_content; uint32_t extended_capacity; uint8_t reserved1[20]; };
struct allow { uint64_t size; const char *address[20]; uint8_t reserved[256]; };
_Static_assert(sizeof(struct result) == 256, "result");
_Static_assert(sizeof(struct extended) == 2096, "extended result");
_Static_assert(sizeof(struct allow) == 424, "allow list");

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static void expect_status(const char *what, int want)
{
	char line[160];
	snprintf(line, sizeof line, "%s: GetStatus", what);
	expect(line, sceWebBrowserDialogGetStatus(), want);
	snprintf(line, sizeof line, "%s: UpdateStatus", what);
	expect(line, sceWebBrowserDialogUpdateStatus(), want);
}

static uint8_t g_param[64];                     /* the open parameter: no public layout, never read past byte 0 */
static char g_url_ok[] = "https://example.invalid/store";
static char g_url_255[256], g_url_256[257], g_url_long[400];

static void allow_good(struct allow *a)
{
	memset(a, 0, sizeof *a);
	a->size = sizeof *a;
	a->address[3] = g_url_ok;
}

/* a result filled with a pattern: the reserved bytes 0, everything else marked */
static void result_marked(struct result *r, struct extended *e)
{
	memset(r, 0x6c, sizeof *r);
	memset(r->reserved, 0, sizeof r->reserved);
	r->extended = e;
	if (e) {
		memset(e, 0x39, sizeof *e);
		e->size = sizeof *e;
		memset(e->reserved0, 0, sizeof e->reserved0);
		memset(e->reserved1, 0, sizeof e->reserved1);
	}
}

/* GetResult's argument rules, the same whatever the status (they come first) */
static void result_arguments(const char *when)
{
	char line[160];
	struct result r;
	struct extended e;
	snprintf(line, sizeof line, "%s: GetResult(NULL)", when);
	expect(line, sceWebBrowserDialogGetResult(NULL), ARG_NULL);

	result_marked(&r, NULL);
	r.reserved[239] = 1;
	snprintf(line, sizeof line, "%s: a reserved byte set", when);
	expect(line, sceWebBrowserDialogGetResult(&r), PARAMETER);

	result_marked(&r, &e);
	e.size = 2095;
	snprintf(line, sizeof line, "%s: extended size 2095", when);
	expect(line, sceWebBrowserDialogGetResult(&r), PARAMETER);

	result_marked(&r, &e);
	e.reserved0[2] = 9;
	snprintf(line, sizeof line, "%s: extended reserved0 set", when);
	expect(line, sceWebBrowserDialogGetResult(&r), PARAMETER);

	result_marked(&r, &e);
	e.reserved1[19] = 9;
	snprintf(line, sizeof line, "%s: extended reserved1 set", when);
	expect(line, sceWebBrowserDialogGetResult(&r), PARAMETER);
}

int main(void)
{
	memset(g_url_255, 'a', 255);
	memset(g_url_256, 'b', 256);
	memset(g_url_long, 'c', sizeof g_url_long - 1);
	g_param[0] = 0x41;
	struct allow a;
	struct result r;
	struct extended e;

	/* 1. before Initialize */
	allow_good(&a);
	expect_status("start", NONE);
	expect("Terminate before Initialize", sceWebBrowserDialogTerminate(), NOT_INIT);
	expect("Close before Initialize", sceWebBrowserDialogClose(), NOT_INIT);
	expect("Open before Initialize", sceWebBrowserDialogOpen(g_param), NOT_INIT);
	expect("Open(NULL) before Initialize", sceWebBrowserDialogOpen(NULL), NOT_INIT);
	expect("predetermined before Initialize", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), NOT_INIT);
	expect("predetermined, no list, before Initialize", sceWebBrowserDialogOpenForPredeterminedContent(g_param, NULL), NOT_INIT);
	result_arguments("before Initialize");
	result_marked(&r, NULL);
	expect("GetResult before Initialize", sceWebBrowserDialogGetResult(&r), NOT_INIT);
	expect_status("still none", NONE);

	/* 2. Initialize, twice */
	expect("Initialize", sceWebBrowserDialogInitialize(), 0);
	expect_status("initialized", INITIALIZED);
	expect("Initialize again", sceWebBrowserDialogInitialize(), ALREADY);
	expect_status("initialize again leaves it", INITIALIZED);

	/* 3. while INITIALIZED: Close is not running, GetResult not finished, arguments first */
	expect("Close while initialized", sceWebBrowserDialogClose(), NOT_RUNNING);
	result_arguments("initialized");
	result_marked(&r, NULL);
	expect("GetResult while initialized", sceWebBrowserDialogGetResult(&r), NOT_FINISHED);
	expect_status("refusals leave it", INITIALIZED);

	/* 4. the allow list, in its order; each refusal leaves the status */
	expect("predetermined, null list", sceWebBrowserDialogOpenForPredeterminedContent(g_param, NULL), ARG_NULL);
	allow_good(&a);
	a.size = 423;
	expect("predetermined, size 423", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.address[0] = "";
	expect("predetermined, an empty address", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.address[5] = g_url_256;
	expect("predetermined, a 256-character address after a good one", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.address[19] = g_url_long;
	expect("predetermined, a 399-character address", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.address[3] = NULL;
	expect("predetermined, no address", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.reserved[255] = 1;
	expect("predetermined, a reserved byte", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), PARAMETER);
	allow_good(&a);
	a.size = 0;
	expect("predetermined, a bad list before a null param", sceWebBrowserDialogOpenForPredeterminedContent(NULL, &a), PARAMETER);
	allow_good(&a);
	expect("predetermined, a good list, null param", sceWebBrowserDialogOpenForPredeterminedContent(NULL, &a), ARG_NULL);
	expect("Open(NULL)", sceWebBrowserDialogOpen(NULL), ARG_NULL);
	expect_status("list refusals leave it", INITIALIZED);

	/* 5. a 255-character address is taken; the dialog finishes at once */
	allow_good(&a);
	a.address[0] = g_url_255;
	expect("predetermined, a 255-character address", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), 0);
	expect_status("finished at once", FINISHED);
	expect("Close when finished", sceWebBrowserDialogClose(), NOT_RUNNING);

	/* 6. GetResult when finished: only the result word written */
	result_arguments("finished");
	struct result want_r;
	struct extended want_e;
	result_marked(&r, &e);
	memcpy(&want_r, &r, sizeof r);
	memcpy(&want_e, &e, sizeof e);
	expect("GetResult when finished", sceWebBrowserDialogGetResult(&r), 0);
	expect("  result USER_CANCELED", r.result, 1);
	want_r.result = 1;
	expect("  every other byte of the result as it was", memcmp(&r, &want_r, sizeof r), 0);
	expect("  the extended result as it was", memcmp(&e, &want_e, sizeof e), 0);
	result_marked(&r, NULL);
	expect("GetResult, no extended result", sceWebBrowserDialogGetResult(&r), 0);
	expect("  result USER_CANCELED", r.result, 1);
	expect("  the padding untouched", r.pad[0] == 0x6c && r.pad[3] == 0x6c, 1);
	expect("  the extended pointer untouched", r.extended == NULL, 1);
	expect_status("GetResult leaves it", FINISHED);

	/* 7. both opens again on a finished dialog */
	expect("Open on a finished dialog", sceWebBrowserDialogOpen(g_param), 0);
	expect_status("still finished", FINISHED);
	allow_good(&a);
	expect("predetermined on a finished dialog", sceWebBrowserDialogOpenForPredeterminedContent(g_param, &a), 0);
	expect_status("still finished", FINISHED);
	expect("Initialize when finished", sceWebBrowserDialogInitialize(), ALREADY);

	/* 8. Terminate from FINISHED, then from INITIALIZED */
	expect("Terminate when finished", sceWebBrowserDialogTerminate(), 0);
	expect_status("terminated", NONE);
	expect("Terminate again", sceWebBrowserDialogTerminate(), NOT_INIT);
	result_marked(&r, NULL);
	expect("GetResult after Terminate", sceWebBrowserDialogGetResult(&r), NOT_INIT);
	expect("Initialize after Terminate", sceWebBrowserDialogInitialize(), 0);
	expect("Open after the new Initialize", sceWebBrowserDialogOpen(g_param), 0);
	expect_status("plain Open finishes at once", FINISHED);
	result_marked(&r, NULL);
	expect("GetResult after a plain Open", sceWebBrowserDialogGetResult(&r), 0);
	expect("  result USER_CANCELED", r.result, 1);
	expect("Terminate", sceWebBrowserDialogTerminate(), 0);
	expect("Initialize", sceWebBrowserDialogInitialize(), 0);
	expect("Terminate when initialized", sceWebBrowserDialogTerminate(), 0);
	expect_status("end", NONE);

	printf("[web_browser_dialog] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
