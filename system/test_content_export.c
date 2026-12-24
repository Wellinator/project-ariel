// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/content_export.c against
 * research/libSceContentExport-spec.md. Run by `make -C system check`. Exit 0 = every expectation
 * held and the controls failed as they must.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceContentExportInit2(const void *init_param);
int sceContentExportTerm(void);
int ariel_content_export_initialized(void);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

#define NOT_INITIALIZED ((int)0x809D3004u)

static void fake_malloc(void) {}
static void fake_free(void) {}

/* title F's block (eboot.bin+0x65adf30, read statically): two function pointers, the rest 0 */
static uint64_t g_p[6];
static void title_f_block(void)
{
	memset(g_p, 0, sizeof g_p);
	g_p[0] = (uint64_t)(uintptr_t)fake_malloc;
	g_p[1] = (uint64_t)(uintptr_t)fake_free;
}

static void init_null(void) { sceContentExportInit2(NULL); }
static void init_no_malloc(void) { title_f_block(); g_p[0] = 0; sceContentExportInit2(g_p); }
static void init_no_free(void) { title_f_block(); g_p[1] = 0; sceContentExportInit2(g_p); }
static void init_reserved0(void) { title_f_block(); g_p[4] = 1; sceContentExportInit2(g_p); }
static void init_reserved1(void) { title_f_block(); g_p[5] = 1; sceContentExportInit2(g_p); }
static void init_small_buffer(void) { title_f_block(); g_p[3] = 0xff; sceContentExportInit2(g_p); }
static void init_twice(void) { title_f_block(); sceContentExportInit2(g_p); sceContentExportInit2(g_p); }
static void init_buffer_0x100(void) { title_f_block(); g_p[3] = 0x100; if (sceContentExportInit2(g_p)) _exit(1); }
static void init_user_data(void) { title_f_block(); g_p[2] = 0x1234; if (sceContentExportInit2(g_p)) _exit(1); }
static void title_f_life(void)
{
	title_f_block();
	if (sceContentExportInit2(g_p) || sceContentExportTerm())
		_exit(1);
}

int main(void)
{
	/* the paths no PS5 source answers stop */
	expect("Init2(NULL) stops", in_child(init_null), 7);
	expect("Init2 without malloc stops", in_child(init_no_malloc), 7);
	expect("Init2 without free stops", in_child(init_no_free), 7);
	expect("Init2 with reserved0 set stops", in_child(init_reserved0), 7);
	expect("Init2 with reserved1 set stops", in_child(init_reserved1), 7);
	expect("Init2 with a buffer of 0xff stops", in_child(init_small_buffer), 7);
	expect("a second Init2 stops", in_child(init_twice), 7);
	expect("Init2 with a buffer of 0x100", in_child(init_buffer_0x100), 0);
	expect("Init2 with user data", in_child(init_user_data), 0);
	expect("title F's life runs to the end", in_child(title_f_life), 0);

	/* the state */
	expect("Term before Init2", sceContentExportTerm(), NOT_INITIALIZED);
	title_f_block();
	expect("Init2 (title F)", sceContentExportInit2(g_p), 0);
	expect("  set up", ariel_content_export_initialized(), 1);
	expect("Term (title F)", sceContentExportTerm(), 0);
	expect("  down", ariel_content_export_initialized(), 0);
	expect("a second Term", sceContentExportTerm(), NOT_INITIALIZED);
	expect("Init2 after Term", sceContentExportInit2(g_p), 0);
	expect("Term again", sceContentExportTerm(), 0);

	/* controls: a child that does not stop is told apart from one that does; Term ends the state */
	int control1 = in_child(title_f_life) != 7 && in_child(init_twice) == 7;
	int control2 = sceContentExportInit2(g_p) == 0 && sceContentExportTerm() == 0 &&
		       sceContentExportTerm() == NOT_INITIALIZED;
	printf("controls: a run without a stop %s, Term %s\n", control1 ? "told apart" : "TAKEN FOR A STOP",
	       control2 ? "ends the set-up state" : "DOES NOT END IT");
	if (!control1 || !control2)
		g_bad++;
	printf("test_content_export: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
