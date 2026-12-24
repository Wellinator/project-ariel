/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's sound (sdk/PROPOSAL-audio.md, step 3): one audio out port fed
 * by its own thread, as a PS5 title feeds sceAudioOutOutput from an audio thread. The thread
 * hands the port one block after another (the blocking output is its clock): silence, or the
 * next block of a beep when one was asked for. The render loop only asks (sound_beep), so the
 * flips and the audio never wait on each other.
 *
 *   sound_start()  opens the port (S16 stereo, 256 frames, 48000 Hz) and starts the thread;
 *                  without a device it returns the SDK's error and the launcher runs silent
 *   sound_beep()   one beep: 880 Hz, 80 ms, 5 ms raised-cosine ramps at both ends (no click),
 *                  amplitude 0.2 of full scale; a beep asked while one plays restarts it
 *   sound_stop()   ends the thread, reads the port state, closes the port (DRAIN): the device
 *                  is free for a title (decision 3A: one port per process, the launcher's port
 *                  closed around a title)
 *
 * The device is the system's choice (decision 5A): the launcher sets ARIEL_AUDIO_DEVICE from
 * titles.conf's "audio = C,D" line before the first open, and a title inherits it (execv keeps
 * the environment).
 */
#ifndef ARIEL_LAUNCHER_SOUND_H
#define ARIEL_LAUNCHER_SOUND_H

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ariel/audio.h"

#define SOUND_LEN        256u
#define SOUND_BEEP_HZ    880.0
#define SOUND_BEEP_MS    80u
#define SOUND_RAMP_MS    5u
#define SOUND_AMPLITUDE  0.2

struct sound {
	int32_t     handle;            /* > 0 while the port is open */
	bool        running;
	pthread_t   th;
	atomic_bool stop;
	atomic_uint asked;             /* beeps asked (render thread) */
	unsigned    started;           /* beeps begun by the audio thread */
	uint32_t    beep_pos;          /* frame inside the current beep; >= beep frames: none */
	int32_t     volume;
	/* totals over every open, for the launcher's report */
	unsigned    opens, open_fail, beeps_done;
	unsigned    asked_open;        /* beeps asked while the port was open (render thread) */
	unsigned    begun;             /* beeps the audio thread started (a restart counts) */
	uint32_t    underruns;
	uint64_t    frames, blocks;
	int32_t     last_error;        /* the last failed output or open, 0 if none */
};

#define SOUND_BEEP_FRAMES (ARIEL_AUDIO_RATE * SOUND_BEEP_MS / 1000u)
#define SOUND_RAMP_FRAMES (ARIEL_AUDIO_RATE * SOUND_RAMP_MS / 1000u)

/* Sample i of the beep, already in S16. */
static inline int16_t sound_beep_sample(uint32_t i)
{
	double env = 1.0;
	if (i < SOUND_RAMP_FRAMES)
		env = 0.5 - 0.5 * cos(M_PI * i / SOUND_RAMP_FRAMES);
	else if (i >= SOUND_BEEP_FRAMES - SOUND_RAMP_FRAMES)
		env = 0.5 - 0.5 * cos(M_PI * (SOUND_BEEP_FRAMES - 1 - i) / SOUND_RAMP_FRAMES);
	const double s = SOUND_AMPLITUDE * env * sin(2.0 * M_PI * SOUND_BEEP_HZ * i / ARIEL_AUDIO_RATE);
	return (int16_t)lrint(s * 32767.0);
}

static void *sound_thread(void *arg)
{
	struct sound *s = arg;
	int16_t blk[SOUND_LEN * 2];
	while (!atomic_load(&s->stop)) {
		const unsigned asked = atomic_load(&s->asked);
		if (asked != s->started) {          /* a new beep: from its start */
			s->begun += asked - s->started;
			s->started = asked;
			s->beep_pos = 0;
		}
		for (uint32_t i = 0; i < SOUND_LEN; i++) {
			int16_t v = 0;
			if (s->beep_pos < SOUND_BEEP_FRAMES) {
				v = sound_beep_sample(s->beep_pos++);
				if (s->beep_pos == SOUND_BEEP_FRAMES)
					s->beeps_done++;
			}
			blk[2 * i] = blk[2 * i + 1] = v;
		}
		const int32_t r = ariel_audio_out_output(s->handle, blk);
		if (r != (int32_t)SOUND_LEN) {
			s->last_error = r;
			fprintf(stderr, "[audio] output failed: 0x%08x; the launcher goes on silent\n", (unsigned)r);
			break;
		}
		s->blocks++;
	}
	return NULL;
}

static inline void sound_init(struct sound *s, int32_t volume)
{
	memset(s, 0, sizeof(*s));
	atomic_init(&s->stop, false);
	atomic_init(&s->asked, 0);
	s->beep_pos = SOUND_BEEP_FRAMES;
	s->volume = volume;
	ariel_audio_out_init();
}

/* 0, or the SDK's error (the launcher then runs without sound). */
static inline int32_t sound_start(struct sound *s)
{
	if (s->running)
		return 0;
	const int32_t h = ariel_audio_out_open(ARIEL_AUDIO_OUT_TYPE_MAIN, 0, SOUND_LEN, ARIEL_AUDIO_RATE,
	                                       ARIEL_AUDIO_OUT_FORMAT_S16_STEREO);
	if (h < 0) {
		s->open_fail++;
		s->last_error = h;
		printf("[audio] the port did not open: 0x%08x%s; the launcher runs silent\n", (unsigned)h,
		       h == ARIEL_AUDIO_OUT_ERROR_BUSY ? " (busy: another process holds the device)" : "");
		return h;
	}
	const int32_t vol[2] = { s->volume, s->volume };
	ariel_audio_out_set_volume(h, 3u, vol);
	s->handle = h;
	s->opens++;
	s->started = atomic_load(&s->asked);   /* beeps asked while closed are dropped */
	s->beep_pos = SOUND_BEEP_FRAMES;
	atomic_store(&s->stop, false);
	if (pthread_create(&s->th, NULL, sound_thread, s)) {
		ariel_audio_out_close(h);
		s->handle = 0;
		s->open_fail++;
		return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	}
	s->running = true;
	printf("[audio] port open (open %u), volume %d\n", s->opens, s->volume);
	return 0;
}

static inline void sound_beep(struct sound *s)
{
	if (s->running) {
		s->asked_open++;
		atomic_fetch_add(&s->asked, 1u);
	}
}

static inline void sound_stop(struct sound *s, const char *why)
{
	if (!s->running)
		return;
	atomic_store(&s->stop, true);
	pthread_join(s->th, NULL);
	struct ariel_audio_out_port_state st;
	if (ariel_audio_out_get_port_state(s->handle, &st) == 0) {
		s->underruns += st.underruns;
		s->frames += st.frames;
		printf("[audio] port closed (%s): %llu frames, %u underruns, %u periods\n", why,
		       (unsigned long long)st.frames, st.underruns, st.periods);
	}
	ariel_audio_out_close(s->handle);
	s->handle = 0;
	s->running = false;
}

#endif /* ARIEL_LAUNCHER_SOUND_H */
