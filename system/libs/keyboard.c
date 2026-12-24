// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceKeyboard (title H): "no keyboard connected" (research/clean-room/misc.md
 * 3.6). Ariel has no keyboard for a title yet (a USB keyboard through evdev is later work). One
 * keyboard, handle 1; opening it queues one record that says it is not connected, and a read hands
 * that record over once.
 *
 * Codes rank 5; the user codes rank 4 (a PS5 on 12.40, misc.md 7 K2); handle 1, the 16-record
 * limit and the record's layout rank 6.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define KB_ERROR_INVALID_ARG            ((int)0x80DA0001u)
#define KB_ERROR_INVALID_HANDLE         ((int)0x80DA0003u)
#define KB_ERROR_ALREADY_OPENED         ((int)0x80DA0004u)
#define KB_ERROR_NOT_INITIALIZED        ((int)0x80DA0005u)
#define KB_ERROR_USER_INVALID           ((int)0x809B0001u)      /* user -1 (measured) */
#define KB_ERROR_USER_NOT_LOGGED_IN     ((int)0x809B0081u)      /* not a logged-in user (measured) */

#define KB_HANDLE       1
#define KB_READ_MAX     16

struct kb_record {
	uint64_t timestamp;             /* process time, microseconds */
	uint8_t unknown8;
	uint8_t pad9[7];
	uint8_t connected;
	uint8_t pad17[3];
	int32_t length;
	uint32_t led;
	uint32_t modifier_key;
	uint16_t key_code[16];
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct kb_record) == 96, "SceKeyboardData");
_Static_assert(offsetof(struct kb_record, connected) == 16, "connected");
_Static_assert(offsetof(struct kb_record, key_code) == 32, "key_code");

uint64_t sceKernelGetProcessTime(void);

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static bool g_init, g_open, g_queued;
static struct kb_record g_record;

int sceKeyboardInit(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	g_init = true;
	pthread_mutex_unlock(&g_mx);
	printf("[keyboard] libSceKeyboard is a stub: no keyboard is connected\n");
	return 0;
}

int sceKeyboardOpen(int user, int32_t type, int32_t index, const void *param)
{
	ARIEL_CALL("%#x, %d, %d, %p", (unsigned)user, type, index, param);
	pthread_mutex_lock(&g_mx);
	int r;
	if (!g_init)
		r = KB_ERROR_NOT_INITIALIZED;
	else if (user == -1)
		r = KB_ERROR_USER_INVALID;
	else if (user != ARIEL_INITIAL_USER)
		r = KB_ERROR_USER_NOT_LOGGED_IN;
	else if (type != 0 || index != 0)
		r = KB_ERROR_INVALID_ARG;
	else if (g_open)
		r = KB_ERROR_ALREADY_OPENED;
	else {
		memset(&g_record, 0, sizeof g_record);
		g_record.timestamp = sceKernelGetProcessTime();
		g_open = g_queued = true;
		r = KB_HANDLE;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* NOT_INITIALIZED first, then the handle; under g_mx */
static int handle_check(int32_t h)
{
	if (!g_init)
		return KB_ERROR_NOT_INITIALIZED;
	return h == KB_HANDLE && g_open ? 0 : KB_ERROR_INVALID_HANDLE;
}

int sceKeyboardClose(int32_t h)
{
	ARIEL_CALL("%d", h);
	pthread_mutex_lock(&g_mx);
	int r = handle_check(h);
	if (!r)
		g_open = g_queued = false;
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceKeyboardRead(int32_t h, void *data, int32_t num)
{
	ARIEL_CALL_HOT("%d, %p, %d", h, data, num);
	pthread_mutex_lock(&g_mx);
	int r = handle_check(h);
	if (!r && (!data || num < 1 || num > KB_READ_MAX))
		r = KB_ERROR_INVALID_ARG;
	if (!r && g_queued) {
		memcpy(data, &g_record, sizeof g_record);
		g_queued = false;
		r = 1;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}
