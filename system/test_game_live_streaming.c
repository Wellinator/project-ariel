// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/game_live_streaming.c against
 * research/libSceGameLiveStreaming-spec.md. Run by `make -C system check`. Exit 0 = every
 * expectation held and the controls failed as they must.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceGameLiveStreamingInitialize(size_t heap_size);
int sceGameLiveStreamingTerminate(void);
int ariel_gls_initialized(void);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

#define INVALID_ARGUMENT    ((int)0x80A00002u)
#define ALREADY_INITIALIZED ((int)0x80A00003u)
#define NOT_INITIALIZED     ((int)0x80A00004u)

int main(void)
{
	/* before Initialize */
	expect("Terminate before Initialize", sceGameLiveStreamingTerminate(), NOT_INITIALIZED);
	expect("  not set up", ariel_gls_initialized(), 0);

	/* the heap size is checked first, and only 0x4000 is taken */
	expect("Initialize 0", sceGameLiveStreamingInitialize(0), INVALID_ARGUMENT);
	expect("Initialize 0x3fff", sceGameLiveStreamingInitialize(0x3fff), INVALID_ARGUMENT);
	expect("Initialize 0x8000", sceGameLiveStreamingInitialize(0x8000), INVALID_ARGUMENT);
	expect("  still not set up", ariel_gls_initialized(), 0);

	/* title F's life: Initialize(0x4000) in its share object's init, Terminate in its teardown */
	expect("Initialize 0x4000 (title F)", sceGameLiveStreamingInitialize(0x4000), 0);
	expect("  set up", ariel_gls_initialized(), 1);
	expect("a second Initialize", sceGameLiveStreamingInitialize(0x4000), ALREADY_INITIALIZED);
	expect("  a wrong size while set up is still the size's error",
	       sceGameLiveStreamingInitialize(0x100), INVALID_ARGUMENT);
	expect("  still set up", ariel_gls_initialized(), 1);
	expect("Terminate (title F)", sceGameLiveStreamingTerminate(), 0);
	expect("  down", ariel_gls_initialized(), 0);
	expect("a second Terminate", sceGameLiveStreamingTerminate(), NOT_INITIALIZED);
	expect("Initialize after Terminate", sceGameLiveStreamingInitialize(0x4000), 0);
	expect("Terminate again", sceGameLiveStreamingTerminate(), 0);

	/* controls: the checks tell the three answers apart (a library that answered 0 to everything
	 * or one error for all would fail them) */
	int control1 = INVALID_ARGUMENT != ALREADY_INITIALIZED && ALREADY_INITIALIZED != NOT_INITIALIZED &&
		       sceGameLiveStreamingInitialize(0x4000) == 0 &&
		       sceGameLiveStreamingInitialize(0x4000) != 0 &&
		       sceGameLiveStreamingInitialize(1) != sceGameLiveStreamingInitialize(0x4000);
	int control2 = sceGameLiveStreamingTerminate() == 0 && sceGameLiveStreamingTerminate() != 0;
	printf("controls: answers %s, Terminate %s\n", control1 ? "told apart" : "NOT TOLD APART",
	       control2 ? "ends the set-up state" : "DOES NOT END IT");
	if (!control1 || !control2)
		g_bad++;
	printf("test_game_live_streaming: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
