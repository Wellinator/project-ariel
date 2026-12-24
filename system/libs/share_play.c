// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSharePlay, the title's side of Share Play (a friend watches or plays the
 * game remotely through PSN, the console streaming it to them), as specified in
 * research/libSceSharePlay-spec.md. Class B of the coverage table (docs/DECISIONS.md 2026-12-03):
 * Share Play needs PSN, refused by decision (2026-11-10), so there is never a session.
 *
 * Title F's three rows: Initialize, Terminate and GetCurrentConnectionInfoA. Their answers are
 * the module's, as AnyPS5 1891347 docs/dev/debt/libSceSharePlay.md reads it (rank 4 of
 * docs/PS5-ALIGNMENT.md, "When the sources disagree"): a null heap ignores the size, a heap
 * needs at least 0x1800 bytes (0x810E0001), a repeated Initialize 0x810E0003, Terminate or the
 * connection info before Initialize 0x810E0004 (checked before the pointer), the connection info
 * 72 bytes, all zero with both user ids -1 while no one is connected. The answer before
 * Initialize, for a valid buffer, a null pointer and an unmapped address alike, was also measured
 * by AnyPS5's authors, with a payload on a PS5 of firmware 11.60: 0x810E0004, nothing written
 * (docs/dev/debt/changes/docs-shareplay-connectioninfo-noinit.md). A null pointer after Initialize
 * has no PS5 answer (AnyPS5's 0x810E0001 there is its own host-safety fallback): it stops.
 * The user ids' offsets (0x40, 0x44) are AnyPS5's layout (core/libs/SceTypes.hpp), and the title's own code reads
 * exactly those two against -1 (eboot.bin+0x65ae2e4, rank 2); shadPS4's PS4 layout puts them
 * elsewhere and is not used.
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define SP_HEAP_MIN                  0x1800u
#define SP_ERROR_INVALID_ARGS        ((int)0x810E0001u)
#define SP_ERROR_ALREADY_INITIALIZED ((int)0x810E0003u)
#define SP_ERROR_NOT_INITIALIZED     ((int)0x810E0004u)

#define SP_INFO_SIZE        72      /* SceSharePlayConnectionInfoA */
#define SP_HOST_USER_ID     0x40    /* int32, -1 with no session */
#define SP_VISITOR_USER_ID  0x44

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized;

int ariel_share_play_initialized(void)
{
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	pthread_mutex_unlock(&g_lock);
	return on;
}

int sceSharePlayInitialize(void *heap, size_t heap_size)
{
	ARIEL_CALL("%p, %#zx", heap, heap_size);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (g_initialized)
		r = SP_ERROR_ALREADY_INITIALIZED;
	else if (heap && heap_size < SP_HEAP_MIN)
		r = SP_ERROR_INVALID_ARGS;
	else
		g_initialized = 1;
	pthread_mutex_unlock(&g_lock);
	if (!r)
		printf("[shareplay] initialised (heap %p, %#zx); Ariel has no Share Play, no one ever "
		       "connects\n", heap, heap_size);
	return r;
}

int sceSharePlayTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	g_initialized = 0;
	pthread_mutex_unlock(&g_lock);
	return on ? 0 : SP_ERROR_NOT_INITIALIZED;
}

/* no session: status 0, mode 0, no online ids or account ids, both user ids invalid */
int sceSharePlayGetCurrentConnectionInfoA(void *info)
{
	ARIEL_CALL_HOT("%p", info);     /* title F polls it every frame */
	if (!ariel_share_play_initialized())
		return SP_ERROR_NOT_INITIALIZED;
	if (!info)
		ariel_stop("sceSharePlayGetCurrentConnectionInfoA: a null pointer after Initialize (no "
			   "source gives the PS5's answer; research/libSceSharePlay-spec.md)\n");
	uint8_t out[SP_INFO_SIZE];
	memset(out, 0, sizeof out);
	int32_t none = -1;
	memcpy(out + SP_HOST_USER_ID, &none, sizeof none);
	memcpy(out + SP_VISITOR_USER_ID, &none, sizeof none);
	memcpy(info, out, sizeof out);
	return 0;
}
