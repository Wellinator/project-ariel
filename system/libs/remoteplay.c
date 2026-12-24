// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceRemoteplay. The board has no Remote Play: a title may initialize the
 * library and ask whether a user is connected, and the answer is always "disconnected".
 *
 * AnyPS5 6c1efc7 core/libs/prx/libSceRemoteplay/Export.cpp:11-67 (level 3; rank 6, one emulator
 * alone, for every answer here; no research spec, this comment is the record, C5):
 * - sceRemoteplayInitialize(heap, heap_size): a second call 0x80FC0003; a heap given with fewer
 *   than 0x1800 bytes 0x80FC0001; 0.
 * - sceRemoteplayGetConnectionStatus(user, *status): before Initialize 0x80FC0004, a null status
 *   0x80FC0001; status 0 (disconnected); the user is not checked.
 */
#include <pthread.h>
#include <stddef.h>

#include "process.h"

#define RP_ERROR_INVALID_ARG          ((int)0x80FC0001u)
#define RP_ERROR_ALREADY_INITIALIZED  ((int)0x80FC0003u)
#define RP_ERROR_NOT_INITIALIZED      ((int)0x80FC0004u)
#define RP_MIN_HEAP                   0x1800u
#define RP_STATUS_DISCONNECT          0

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_inited;

int sceRemoteplayInitialize(void *heap, size_t heap_size)
{
	ARIEL_CALL("%p, %#zx", heap, heap_size);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (g_inited)
		r = RP_ERROR_ALREADY_INITIALIZED;
	else if (heap && heap_size < RP_MIN_HEAP)
		r = RP_ERROR_INVALID_ARG;
	else
		g_inited = 1;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceRemoteplayGetConnectionStatus(int user, int *status)
{
	ARIEL_CALL_HOT("%#x, %p", (unsigned)user, (void *)status);
	pthread_mutex_lock(&g_lock);
	int inited = g_inited;
	pthread_mutex_unlock(&g_lock);
	if (!inited)
		return RP_ERROR_NOT_INITIALIZED;
	if (!status)
		return RP_ERROR_INVALID_ARG;
	*status = RP_STATUS_DISCONNECT;
	return 0;
}
