// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceMouse (title A): "no mouse connected" (the author, 2026-11-07;
 * research/clean-room/misc.md 3.7). The board has no mouse for a title (its "Mouse" event node
 * belongs to the gamepad dongle, docs/BOARD-FACTS/input-and-display.md). One mouse, handle 1;
 * opening it queues one record that says it is not connected, and a read hands that record over
 * once.
 *
 * Codes, the 40-byte record, the 64-record limit and the behaviour flag 0x1 rank 5; refusing the
 * flag's other bits and handle 1 rank 6.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define MOUSE_ERROR_INVALID_ARG         ((int)0x80DF0001u)
#define MOUSE_ERROR_INVALID_HANDLE      ((int)0x80DF0003u)
#define MOUSE_ERROR_ALREADY_OPENED      ((int)0x80DF0004u)
#define MOUSE_ERROR_NOT_INITIALIZED     ((int)0x80DF0005u)

#define MOUSE_HANDLE            1
#define MOUSE_READ_MAX          64
#define MOUSE_FLAG_MERGED       0x1u

struct mouse_record {
	uint64_t timestamp;             /* process time, microseconds */
	uint8_t connected;
	uint8_t pad9[3];
	uint32_t buttons;
	int32_t x, y, wheel, tilt;
	uint8_t reserved[8];
};
_Static_assert(sizeof(struct mouse_record) == 40, "SceMouseData");
_Static_assert(offsetof(struct mouse_record, buttons) == 12, "buttons");

/* the open parameter, 8 bytes: the behaviour flag first */
struct mouse_open_param {
	uint8_t behavior_flag;
	uint8_t reserved[7];
};

uint64_t sceKernelGetProcessTime(void);

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static bool g_init, g_open, g_queued;
static uint8_t g_flag;                  /* kept; nothing moves, so it changes nothing */
static struct mouse_record g_record;

int sceMouseInit(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	g_init = true;
	pthread_mutex_unlock(&g_mx);
	printf("[mouse] libSceMouse is a stub: no mouse is connected\n");
	return 0;
}

int sceMouseOpen(int user, int32_t type, int32_t index, const struct mouse_open_param *param)
{
	ARIEL_CALL("%#x, %d, %d, %p", (unsigned)user, type, index, (const void *)param);
	pthread_mutex_lock(&g_mx);
	int r;
	if (!g_init)
		r = MOUSE_ERROR_NOT_INITIALIZED;
	else if (user < 0 || type != 0 || index != 0 || (param && (param->behavior_flag & ~MOUSE_FLAG_MERGED)))
		r = MOUSE_ERROR_INVALID_ARG;
	else if (g_open)
		r = MOUSE_ERROR_ALREADY_OPENED;
	else {
		g_flag = param ? param->behavior_flag : 0;
		memset(&g_record, 0, sizeof g_record);
		g_record.timestamp = sceKernelGetProcessTime();
		g_open = g_queued = true;
		r = MOUSE_HANDLE;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* NOT_INITIALIZED first, then the handle; under g_mx */
static int handle_check(int32_t h)
{
	if (!g_init)
		return MOUSE_ERROR_NOT_INITIALIZED;
	return h == MOUSE_HANDLE && g_open ? 0 : MOUSE_ERROR_INVALID_HANDLE;
}

int sceMouseClose(int32_t h)
{
	ARIEL_CALL("%d", h);
	pthread_mutex_lock(&g_mx);
	int r = handle_check(h);
	if (!r)
		g_open = g_queued = false;
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceMouseRead(int32_t h, void *data, int32_t num)
{
	ARIEL_CALL_HOT("%d, %p, %d", h, data, num);
	pthread_mutex_lock(&g_mx);
	int r = handle_check(h);
	if (!r && (!data || num < 1 || num > MOUSE_READ_MAX))
		r = MOUSE_ERROR_INVALID_ARG;
	if (!r && g_queued) {
		memcpy(data, &g_record, sizeof g_record);
		g_queued = false;
		r = 1;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}
