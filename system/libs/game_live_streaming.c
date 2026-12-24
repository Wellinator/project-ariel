// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceGameLiveStreaming, the title's side of the console's live broadcast
 * (the player streams the game to an online service from the system's own menu), as specified in
 * research/libSceGameLiveStreaming-spec.md. Class B of the coverage table (docs/DECISIONS.md
 * 2026-11-09): broadcasting is a system service that needs PSN, refused by decision
 * (2026-11-10), so nothing is ever on air.
 *
 * Title F's two rows: Initialize and Terminate. Their answers are the module's, as AnyPS5 1891347
 * docs/dev/debt/libSceGameLiveStreaming.md reads the firmware module (rank 4 of
 * docs/PS5-ALIGNMENT.md, "When the sources disagree"): Initialize takes exactly a 0x4000-byte
 * heap (another size 0x80A00002) and checks a repeated call after that (0x80A00003); Terminate
 * before Initialize answers 0x80A00004. The console's Initialize also registers with the system's
 * broadcast service and makes the library's heap; Ariel has neither (a deviation,
 * docs/PS5-ALIGNMENT.md).
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"

#define GLS_HEAP_SIZE                0x4000u                 /* the only heap size taken */
#define GLS_ERROR_INVALID_ARGUMENT   ((int)0x80A00002u)
#define GLS_ERROR_ALREADY_INITIALIZED ((int)0x80A00003u)
#define GLS_ERROR_NOT_INITIALIZED    ((int)0x80A00004u)

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized;

/* 1 while the library is set up: what a broadcast feature of Ariel's would check */
int ariel_gls_initialized(void)
{
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	pthread_mutex_unlock(&g_lock);
	return on;
}

int sceGameLiveStreamingInitialize(size_t heap_size)
{
	ARIEL_CALL("%#zx", heap_size);
	if (heap_size != GLS_HEAP_SIZE)
		return GLS_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int again = g_initialized;
	g_initialized = 1;
	pthread_mutex_unlock(&g_lock);
	if (again)
		return GLS_ERROR_ALREADY_INITIALIZED;
	printf("[gls] initialised (heap %#zx); Ariel has no broadcast, nothing is ever on air\n",
	       heap_size);
	return 0;
}

int sceGameLiveStreamingTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	g_initialized = 0;
	pthread_mutex_unlock(&g_lock);
	return on ? 0 : GLS_ERROR_NOT_INITIALIZED;
}
