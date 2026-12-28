// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAudioIn (titles H, E and I), research/clean-room/misc.md 3.4; HqOpen:
 * research/libSceAudioIn-spec.md.
 *
 * The board has no microphone (a known deviation, docs/PS5-ALIGNMENT.md). A port opens as on a
 * console with none plugged in: its silent state reads 1 (no device), and each input waits for
 * one block of time and hands back silence. Class B.
 *
 * The argument rules, the port handles 0x30000000 + index and the handle rule follow the firmware
 * 4.03 module as a third party read it (rank 4, misc.md 7 AI1, decided 2026-12-21). The pace (a
 * block of len / freq seconds, each starting when the previous one ended or now if that is past)
 * is rank 6. A new port takes the lowest free index (Ariel's choice: no source gives the console's).
 */
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "process.h"

#define AIN_ERROR_INVALID_HANDLE        ((int)0x80260101u)
#define AIN_ERROR_INVALID_SIZE          ((int)0x80260102u)
#define AIN_ERROR_INVALID_FREQ          ((int)0x80260103u)
#define AIN_ERROR_INVALID_TYPE          ((int)0x80260104u)
#define AIN_ERROR_INVALID_PARAM         ((int)0x80260106u)
#define AIN_ERROR_PORT_FULL             ((int)0x80260107u)
#define AIN_ERROR_NOT_OPENED            ((int)0x80260109u)
#define AIN_ERROR_BUSY                  ((int)0x8026010Au)

/* test_audio_in's controls: 1 HqOpen takes any argument Open takes; 2 a ninth handle once the ports
 * are full; 3 HqOpen's port with twice the block; 4 IsPadEmbeddedMic takes any handle; 5 it answers 1 */
#ifndef AUDIO_IN_MUTATION
#define AUDIO_IN_MUTATION 0
#endif

#define AIN_SILENT_DEVICE_NONE  1
#define AIN_PORTS               8
#define AIN_HANDLE_BASE         0x30000000
#define AIN_TYPE_MAX            5

struct ain_port {
	bool open, inside;              /* inside: a thread is in sceAudioInInput on it */
	uint32_t len, freq, frame_bytes;
	uint64_t next_ns;               /* when the next block may start (CLOCK_MONOTONIC); 0: now */
};

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static struct ain_port g_port[AIN_PORTS];

static uint64_t now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

/* bytes per frame of a format, or 0 when it is refused: the low 4 bits the channels (0, 1 mono,
 * 2 stereo), bits 4..7 the encoding (0 signed 16-bit, 1 float); higher bits not looked at */
static uint32_t format_frame_bytes(uint32_t param)
{
	uint32_t channels_code = param & 0xF, encoding = (param >> 4) & 0xF;
	if (channels_code > 2 || encoding > 1)
		return 0;
	uint32_t channels = channels_code == 2 ? 2 : 1;
	uint32_t sample = encoding ? 4 : 2;
	return channels * sample;
}

/* the port index of a handle, or an error (the handle rule); under g_mx */
static int port_of(int handle, int *index)
{
	uint32_t h = (uint32_t)handle;
	if (((h >> 24) & 0x7F) != (AIN_HANDLE_BASE >> 24) || (h & 0xFF) >= AIN_PORTS)
		return AIN_ERROR_INVALID_HANDLE;
	if (!g_port[h & 0xFF].open)
		return AIN_ERROR_NOT_OPENED;
	*index = (int)(h & 0xFF);
	return 0;
}

static int open_port(uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)
{
	if (len != 128 && len != 256)
		return AIN_ERROR_INVALID_SIZE;
	if (freq != 48000 && freq != 16000)
		return AIN_ERROR_INVALID_FREQ;
	if (type > AIN_TYPE_MAX)
		return AIN_ERROR_INVALID_TYPE;
	if (index != 0)
		return AIN_ERROR_INVALID_PARAM;
	uint32_t fb = format_frame_bytes(param);
	if (!fb)
		return AIN_ERROR_INVALID_PARAM;
	int r = AIN_ERROR_PORT_FULL;
	pthread_mutex_lock(&g_mx);
	for (int i = 0; i < AIN_PORTS; i++)
		if (!g_port[i].open) {
			g_port[i] = (struct ain_port){ .open = true, .len = len, .freq = freq, .frame_bytes = fb };
			r = AIN_HANDLE_BASE + i;
			break;
		}
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* the user is not checked */
int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)
{
	ARIEL_CALL("%#x, %u, %u, %u, %u, %#x", (unsigned)user, type, index, len, freq, param);
	return open_port(type, index, len, freq, param);
}

/* the PS5 wrapper's own two checks, then Open's rules and one of the same ports; nothing
 * asynchronous is modelled (there is nothing to capture) */
int sceAudioInAsyncOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)
{
	ARIEL_CALL("%#x, %u, %u, %u, %u, %#x", (unsigned)user, type, index, len, freq, param);
	if (freq != 48000)
		return AIN_ERROR_INVALID_FREQ;
	if (len != 128)
		return AIN_ERROR_INVALID_SIZE;
	return open_port(type, index, len, freq, param);
}

/* One of Open's ports. Title I opens its microphone with this or, in its other mode, with Open, and
 * from there on treats the two handles alike. Only its own arguments are known to be good: what the
 * console answers to others is in no source read, so they stop the run by name. */
int sceAudioInHqOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)
{
	ARIEL_CALL("%#x, %u, %u, %u, %u, %#x", (unsigned)user, type, index, len, freq, param);
#if AUDIO_IN_MUTATION != 1
	if (type != 1 || index != 0 || len != 128 || freq != 48000 || param != 2) {
		char why[192];
		snprintf(why, sizeof why, "libSceAudioIn: HqOpen with type %u, index %u, %u frames, %u Hz, format %#x (only "
			 "1, 0, 128, 48000, 0x2 is known; no source for the others)\n", type, index, len, freq, param);
		ariel_stop(why);
		return AIN_ERROR_INVALID_PARAM;
	}
#endif
#if AUDIO_IN_MUTATION == 3
	len *= 2;
#endif
	int r = open_port(type, index, len, freq, param);
#if AUDIO_IN_MUTATION == 2
	if (r == AIN_ERROR_PORT_FULL)
		r = AIN_HANDLE_BASE + AIN_PORTS;
#endif
	return r;
}

/* one block of silence, returned when its time has passed; a null dest starts the pace over */
int sceAudioInInput(int handle, void *dest)
{
	ARIEL_CALL_HOT("%#x, %p", (unsigned)handle, dest);
	pthread_mutex_lock(&g_mx);
	int i = -1;
	int r = port_of(handle, &i);
	if (!r && g_port[i].inside)
		r = AIN_ERROR_BUSY;
	if (r) {
		pthread_mutex_unlock(&g_mx);
		return r;
	}
	struct ain_port *p = &g_port[i];
	if (!dest) {
		p->next_ns = 0;
		pthread_mutex_unlock(&g_mx);
		return 0;
	}
	uint64_t now = now_ns();
	uint64_t start = p->next_ns > now ? p->next_ns : now;
	uint64_t end = start + (uint64_t)p->len * 1000000000u / p->freq;
	p->next_ns = end;
	p->inside = true;
	uint32_t len = p->len, bytes = p->len * p->frame_bytes;
	pthread_mutex_unlock(&g_mx);

	struct timespec until = { (time_t)(end / 1000000000u), (long)(end % 1000000000u) };
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, NULL) == EINTR)
		;
	memset(dest, 0, bytes);

	pthread_mutex_lock(&g_mx);
	p->inside = false;
	pthread_mutex_unlock(&g_mx);
	return (int)len;
}

int sceAudioInGetSilentState(int handle)
{
	ARIEL_CALL_HOT("%#x", (unsigned)handle);
	pthread_mutex_lock(&g_mx);
	int i;
	int r = port_of(handle, &i);
	pthread_mutex_unlock(&g_mx);
	return r ? r : AIN_SILENT_DEVICE_NONE;
}

/* 0 for an open port: its microphone is not the pad's own. The 0 is the author's decision (2026-12-27:
 * the pad's embedded microphone is reported as off / not available) and inferred from the name, not
 * observed on a console; the handle rule is the other functions'. */
int sceAudioInIsPadEmbeddedMic(int handle)
{
	ARIEL_CALL_HOT("%#x", (unsigned)handle);
#if AUDIO_IN_MUTATION == 4
	return 0;
#endif
	pthread_mutex_lock(&g_mx);
	int i;
	int r = port_of(handle, &i);
	pthread_mutex_unlock(&g_mx);
#if AUDIO_IN_MUTATION == 5
	if (!r)
		return 1;
#endif
	return r;
}

int sceAudioInClose(int handle)
{
	ARIEL_CALL("%#x", (unsigned)handle);
	pthread_mutex_lock(&g_mx);
	int i = -1;
	int r = port_of(handle, &i);
	if (!r && g_port[i].inside)
		r = AIN_ERROR_BUSY;
	if (!r)
		memset(&g_port[i], 0, sizeof g_port[i]);
	pthread_mutex_unlock(&g_mx);
	return r;
}
