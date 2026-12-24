// SPDX-License-Identifier: MIT
/*
 * Project Ariel - ARIEL_AUDIO_TRACE=<seconds>, a diagnosis meter for the audio path (not the
 * console's way; nothing the title sees changes). Every libSceAudioOut port and every libSceNgs2
 * render buffer counts, per window of <seconds> on the run clock (ariel_process_start_us), the
 * blocks given, the blocks that are not silent and the peak sample, and the run prints one
 * "[audiotrace]" line per window. It answers "which port carries which sound" with numbers, where
 * nobody listens (headless runs).
 *
 * "Not silent": a peak of at least one 16-bit step (1/32768 of full scale). A choice, not a
 * derivation: a title's digital silence is exact zeros, and anything a 16-bit device would play
 * as non-zero counts.
 *
 * Header only, static: audio_out.c and ngs2.c each include it; test_audio_out checks it.
 */
#ifndef ARIEL_AUDIO_TRACE_H
#define ARIEL_AUDIO_TRACE_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#define AUDIO_TRACE_FLOOR   (1.0f / 32768.0f)
#define AUDIO_TRACE_MAX_S   3600u

/* CLOCK_MONOTONIC in microseconds, the clock of ariel_process_start_us (kernel_time.c) */
static inline uint64_t audio_trace_now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

struct audio_trace {
	uint64_t window;      /* the window's index on the run clock; valid when blocks > 0 */
	uint64_t blocks, loud;
	float peak;
};

/* the period in seconds from the variable's text; 0 = off (unset, empty, 0, not a number, or
 * above an hour) */
static inline unsigned audio_trace_period(const char *env)
{
	if (!env || !*env)
		return 0;
	char *end;
	unsigned long v = strtoul(env, &end, 10);
	if (*end || v > AUDIO_TRACE_MAX_S)
		return 0;
	return (unsigned)v;
}

/* the peak magnitude of n samples, float or signed 16-bit (full scale 1.0); a NaN counts as 0 */
static inline float audio_trace_peak(const void *src, size_t n, int is_float)
{
	float p = 0.0f;
	for (size_t i = 0; i < n; i++) {
		float a = is_float ? fabsf(((const float *)src)[i])
		                   : fabsf((float)((const int16_t *)src)[i]) / 32768.0f;
		if (a > p)
			p = a;
	}
	return p;
}

/* adds one block with that peak at time now (microseconds on the run clock, from t0). When the
 * block falls in a later window than the blocks counted so far, the counted window is copied to
 * *closed, the count restarts with this block, and 1 is returned (the caller prints *closed). */
static inline int audio_trace_add(struct audio_trace *w, uint64_t t0, uint64_t now, unsigned period,
                                  float peak, struct audio_trace *closed)
{
	uint64_t idx = (now > t0 ? now - t0 : 0) / ((uint64_t)period * 1000000u);
	int done = 0;
	if (w->blocks && idx != w->window) {
		*closed = *w;
		done = 1;
	}
	if (!w->blocks || done) {
		w->window = idx;
		w->blocks = w->loud = 0;
		w->peak = 0.0f;
	}
	w->blocks++;
	if (peak >= AUDIO_TRACE_FLOOR)
		w->loud++;
	if (peak > w->peak)
		w->peak = peak;
	return done;
}

#endif
