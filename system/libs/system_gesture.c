// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSystemGesture, the touch-gesture recognizer title F drives every frame
 * (research/clean-room/misc.md 3.1; ranks there).
 *
 * Ariel's pad has no touch pad (research/libScePad-spec.md: touch_num is always 0), so no touch
 * ever reaches this library: the calls keep their argument and handle rules and every query
 * answers "no event". What a touch would do has no adopted source, so a reported touch is a named
 * stop rather than a guess.
 *
 * Handles: the console keeps a table of 8 (rank 4); the values are Ariel's own (misc.md 7, G1):
 * a run-wide counter from 1, so every handle is positive, open handles are distinct and a closed
 * handle is never accepted again in the same run.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pad_ps5.h"
#include "process.h"

#define GESTURE_ERROR_INVALID_ARGUMENT  ((int)0x80890001u)
#define GESTURE_ERROR_NOT_INITIALIZED   ((int)0x80890003u)
#define GESTURE_ERROR_INVALID_HANDLE    ((int)0x80890006u)
#define GESTURE_ERROR_TABLE_FULL        ((int)0x8089000Au)   /* rank 6, misc.md 7 G2 */

#define GESTURE_HANDLES         8
#define GESTURE_RECOGNIZER_SIZE 2888    /* the title's buffer (rank 5) */
#define GESTURE_KNOWN_TYPES     0x3Fu   /* the single bits title F passes: 0x1 .. 0x20 */

/* SceSystemGestureTouchPadData, 24 bytes */
struct gesture_touch_pad {
	int32_t pad_handle;
	int32_t report_number;
	const struct ps5_pad_data *pad_data;
	uint8_t reserved[8];
};
_Static_assert(sizeof(struct gesture_touch_pad) == 24, "SceSystemGestureTouchPadData");

/* Ariel's own record at the head of a recognizer buffer; the rest of the 2888 bytes is zero */
struct gesture_rec_head {
	uint32_t tag;                   /* 'ASGR' */
	int32_t handle;
	int32_t type;
};
_Static_assert(sizeof(struct gesture_rec_head) <= 12, "at most 12 bytes of Ariel's state");
#define GESTURE_REC_TAG 0x52475341u

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static bool g_ready;
static int32_t g_open[GESTURE_HANDLES];   /* 0: a free entry */
static int32_t g_last_handle;

/* the entry holding h, or -1; under g_mx */
static int find_open(int32_t h)
{
	if (h <= 0)
		return -1;
	for (int i = 0; i < GESTURE_HANDLES; i++)
		if (g_open[i] == h)
			return i;
	return -1;
}

/* the common gate: NOT_INITIALIZED, then the handle; 0 when both pass */
static int gate(int32_t h, bool check_handle)
{
	pthread_mutex_lock(&g_mx);
	int r = !g_ready ? GESTURE_ERROR_NOT_INITIALIZED
		: check_handle && find_open(h) < 0 ? GESTURE_ERROR_INVALID_HANDLE : 0;
	pthread_mutex_unlock(&g_mx);
	return r;
}

static bool ready(void)
{
	pthread_mutex_lock(&g_mx);
	bool r = g_ready;
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceSystemGestureInitializePrimitiveTouchRecognizer(const void *param)
{
	ARIEL_CALL("%p", param);
	if (param)
		ariel_stop("sceSystemGestureInitializePrimitiveTouchRecognizer: a parameter was given "
			   "(no source gives its type)\n");
	pthread_mutex_lock(&g_mx);
	g_ready = true;
	pthread_mutex_unlock(&g_mx);
	return 0;
}

/* the open handles survive and work again after the next Initialize */
int sceSystemGestureFinalizePrimitiveTouchRecognizer(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	g_ready = false;
	pthread_mutex_unlock(&g_mx);
	return 0;
}

int sceSystemGestureOpen(int32_t input_type, const void *param)
{
	ARIEL_CALL("%d, %p", input_type, param);
	pthread_mutex_lock(&g_mx);
	int r;
	if (!g_ready) {
		r = GESTURE_ERROR_NOT_INITIALIZED;
	} else if (input_type != 0 || param) {
		r = GESTURE_ERROR_INVALID_ARGUMENT;
	} else {
		r = GESTURE_ERROR_TABLE_FULL;
		for (int i = 0; i < GESTURE_HANDLES; i++)
			if (!g_open[i]) {
				/* past INT32_MAX opens the counter would wrap; not reachable in a run */
				g_open[i] = ++g_last_handle;
				r = g_open[i];
				break;
			}
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceSystemGestureClose(int32_t handle)
{
	ARIEL_CALL("%d", handle);
	pthread_mutex_lock(&g_mx);
	int r, i;
	if (!g_ready)
		r = GESTURE_ERROR_NOT_INITIALIZED;
	else if ((i = find_open(handle)) < 0)
		r = GESTURE_ERROR_INVALID_HANDLE;
	else {
		g_open[i] = 0;
		r = 0;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceSystemGestureCreateTouchRecognizer(int32_t handle, void *rec, int32_t type, const void *rect,
					  const void *param)
{
	ARIEL_CALL("%d, %p, %#x, %p, %p", handle, rec, (unsigned)type, rect, param);
	int r = gate(handle, true);
	if (r)
		return r;
	if (!rec)
		return GESTURE_ERROR_INVALID_ARGUMENT;
	uint32_t t = (uint32_t)type;
	if (!t || (t & (t - 1)) || (t & ~GESTURE_KNOWN_TYPES)) {
		char msg[160];
		snprintf(msg, sizeof msg, "sceSystemGestureCreateTouchRecognizer: recognizer type %#x is not "
			 "one of the single bits 0x1..0x20 (no source names the types)\n", t);
		ariel_stop(msg);
		return GESTURE_ERROR_INVALID_ARGUMENT;  /* not reached */
	}
	struct gesture_rec_head head = { GESTURE_REC_TAG, handle, type };
	memset(rec, 0, GESTURE_RECOGNIZER_SIZE);
	memcpy(rec, &head, sizeof head);
	return 0;
}

/* the input before the handle; report 0 reads nothing; a touch in report 1 has no model */
int sceSystemGestureUpdatePrimitiveTouchRecognizer(int32_t handle, const struct gesture_touch_pad *in)
{
	ARIEL_CALL_HOT("%d, %p", handle, (const void *)in);
	if (!ready())
		return GESTURE_ERROR_NOT_INITIALIZED;
	if (!in || !in->pad_data)
		return GESTURE_ERROR_INVALID_ARGUMENT;
	int r = gate(handle, true);
	if (r)
		return r;
	if (in->report_number < 0 || in->report_number > 1)
		return GESTURE_ERROR_INVALID_ARGUMENT;
	if (in->report_number == 1 && in->pad_data->touch_num > 0)
		ariel_stop("sceSystemGestureUpdatePrimitiveTouchRecognizer: the pad data reports a touch "
			   "(Ariel's pad has no touch pad; touch tracking has no adopted source)\n");
	return 0;
}

int sceSystemGestureGetPrimitiveTouchEvents(int32_t handle, void *buf, uint32_t capacity, uint32_t *count)
{
	ARIEL_CALL_HOT("%d, %p, %u, %p", handle, buf, capacity, (void *)count);
	if (!ready())
		return GESTURE_ERROR_NOT_INITIALIZED;
	if (!buf || !capacity || !count)
		return GESTURE_ERROR_INVALID_ARGUMENT;
	int r = gate(handle, true);
	if (r)
		return r;
	*count = 0;
	return 0;
}

int sceSystemGestureUpdateTouchRecognizer(int32_t handle, void *rec)
{
	ARIEL_CALL_HOT("%d, %p", handle, rec);
	int r = gate(handle, true);
	if (r)
		return r;
	return rec ? 0 : GESTURE_ERROR_INVALID_ARGUMENT;
}

int sceSystemGestureGetTouchEvents(int32_t handle, const void *rec, void *buf, uint32_t capacity, uint32_t *count)
{
	ARIEL_CALL_HOT("%d, %p, %p, %u, %p", handle, rec, buf, capacity, (void *)count);
	int r = gate(handle, true);
	if (r)
		return r;
	if (!count)
		return GESTURE_ERROR_INVALID_ARGUMENT;
	if (!rec || !buf || !capacity)
		ariel_stop("sceSystemGestureGetTouchEvents: a null recognizer or buffer, or a capacity of 0 "
			   "(no source gives the console's answer)\n");
	*count = 0;
	return 0;
}
