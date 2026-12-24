// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the system's own audio source, a bounded ring of 48 kHz float stereo frames that
 * the speech engine fills and the audio library holding the SDK port drains (system_audio.h;
 * sdk/PROPOSAL-text-to-speech.md, amendment 1 (a), approved 2026-12-01). Every value is Ariel's own
 * (the amendment's "buffering"): the 1 s ring, the 50 ms start threshold, the underrun count.
 *
 * SPEECH_MUTATION (test builds only, system/Makefile): 0 in every real build. 5..8 break one rule
 * of this file each (5 the start threshold ignored, 6 underruns not counted, 7 no backpressure: a
 * full ring drops the frames, 8 a detach while speaking does not stop), so
 * system/test_tts2_engine.c can show that it sees a broken ring.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"
#include "system_audio.h"

#ifndef SPEECH_MUTATION
#define SPEECH_MUTATION 0
#endif

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond = PTHREAD_COND_INITIALIZER;   /* the producer's waits: space, the drain */
static float g_ring[SYSAUDIO_RING_FRAMES * 2];
static uint32_t g_head, g_count;                            /* in frames */
static int g_attached;
static uint32_t g_utt;                  /* the current utterance; a flush or a begin moves it on */
static int g_active;                    /* an utterance is current and not finished */
static int g_playing;                   /* the start threshold was met */
static int g_ended;                     /* the producer has written all of it */
static uint64_t g_underruns, g_taken;

/* empties the ring and ends the current utterance; under g_lock */
static void flush_locked(void)
{
	g_head = g_count = 0;
	g_active = g_playing = g_ended = 0;
	g_utt++;
	pthread_cond_broadcast(&g_cond);
}

int ariel_sysaudio_begin(uint32_t *utt)
{
	pthread_mutex_lock(&g_lock);
	if (!g_attached) {
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	flush_locked();
	g_active = 1;
	g_underruns = g_taken = 0;
	*utt = g_utt;
	pthread_mutex_unlock(&g_lock);
	return 1;
}

int ariel_sysaudio_write(uint32_t utt, const float *frames, uint32_t n)
{
	uint32_t done = 0;
	pthread_mutex_lock(&g_lock);
	while (done < n) {
		if (g_utt != utt || !g_active) {
			pthread_mutex_unlock(&g_lock);
			return -1;
		}
		uint32_t room = SYSAUDIO_RING_FRAMES - g_count;
		if (!room) {
			if (SPEECH_MUTATION == 7) {
				done = n;           /* the control: a full ring drops the rest */
				break;
			}
			pthread_cond_wait(&g_cond, &g_lock);
			continue;
		}
		uint32_t k = n - done < room ? n - done : room;
		for (uint32_t i = 0; i < k; i++) {
			uint32_t at = (g_head + g_count + i) % SYSAUDIO_RING_FRAMES;
			g_ring[2 * at] = frames[2 * (done + i)];
			g_ring[2 * at + 1] = frames[2 * (done + i) + 1];
		}
		g_count += k;
		done += k;
	}
	pthread_mutex_unlock(&g_lock);
	return (int)n;
}

/* the utterance has played out: under g_lock */
static void finish_if_drained(void)
{
	if (g_active && g_ended && g_count == 0) {
		g_active = 0;
		pthread_cond_broadcast(&g_cond);
	}
}

void ariel_sysaudio_end(uint32_t utt)
{
	pthread_mutex_lock(&g_lock);
	if (g_utt == utt && g_active) {
		g_ended = 1;
		finish_if_drained();
	}
	pthread_mutex_unlock(&g_lock);
}

int ariel_sysaudio_wait_drained(uint32_t utt, uint64_t *underruns)
{
	pthread_mutex_lock(&g_lock);
	while (g_utt == utt && g_active)
		pthread_cond_wait(&g_cond, &g_lock);
	int drained = g_utt == utt;
	if (underruns)
		*underruns = g_underruns;
	pthread_mutex_unlock(&g_lock);
	return drained;
}

void ariel_sysaudio_flush(void)
{
	pthread_mutex_lock(&g_lock);
	flush_locked();
	pthread_mutex_unlock(&g_lock);
}

int ariel_sysaudio_attach(void)
{
	pthread_mutex_lock(&g_lock);
	int got = !g_attached;
	g_attached = 1;
	pthread_mutex_unlock(&g_lock);
	return got;
}

void ariel_sysaudio_detach(const char *who)
{
	pthread_mutex_lock(&g_lock);
	int speaking = g_active;
	g_attached = 0;
	pthread_mutex_unlock(&g_lock);
	if (speaking && SPEECH_MUTATION != 8) {
		char why[200];
		snprintf(why, sizeof why, "%s: the audio port went away while the system was speaking: the speech "
			 "has no output left (sdk/PROPOSAL-text-to-speech.md, amendment 1)\n", who);
		ariel_stop(why);
	}
}

/* takes up to 'frames' frames, adding them into block when there is one */
static void take(float *block, uint32_t frames)
{
	pthread_mutex_lock(&g_lock);
	if (!g_active) {
		pthread_mutex_unlock(&g_lock);
		return;
	}
	if (!g_playing && (g_count >= SYSAUDIO_START_FRAMES || g_ended || SPEECH_MUTATION == 5))
		g_playing = 1;
	if (!g_playing) {
		pthread_mutex_unlock(&g_lock);
		return;
	}
	uint32_t k = g_count < frames ? g_count : frames;
	if (block)
		for (uint32_t i = 0; i < k; i++) {
			uint32_t at = (g_head + i) % SYSAUDIO_RING_FRAMES;
			block[2 * i] += g_ring[2 * at];
			block[2 * i + 1] += g_ring[2 * at + 1];
		}
	g_head = (g_head + k) % SYSAUDIO_RING_FRAMES;
	g_count -= k;
	g_taken += k;
	if (k < frames && !g_ended && SPEECH_MUTATION != 6)
		g_underruns += frames - k;
	if (k)
		pthread_cond_broadcast(&g_cond);    /* room for the writer */
	finish_if_drained();
	pthread_mutex_unlock(&g_lock);
}

void ariel_sysaudio_mix(float *block, uint32_t frames) { take(block, frames); }
void ariel_sysaudio_drop(uint32_t frames) { take(NULL, frames); }

void ariel_sysaudio_stats(struct ariel_sysaudio_stats *s)
{
	pthread_mutex_lock(&g_lock);
	s->frames = g_count;
	s->attached = g_attached;
	s->active = g_active;
	s->playing = g_playing;
	s->ended = g_ended;
	s->underruns = g_underruns;
	s->taken = g_taken;
	pthread_mutex_unlock(&g_lock);
}
