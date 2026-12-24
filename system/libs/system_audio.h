// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the system's own audio source: the speech libSceTextToSpeech2 reads aloud, mixed
 * at the runtime's output stage into what the title hears (sdk/PROPOSAL-text-to-speech.md, amendment
 * 1, option (a), approved 2026-12-01). Ariel's own internal interface, not the SDK's.
 *
 * The model: on a PS5 the system mixes its own sounds with the title's output. Here the one consumer
 * that holds the process's SDK audio port (libSceAudioOut2's context, or libSceAudioOut's main-mix
 * port that took the SDK port) adds the ring's next frames into its block just before the device
 * write, outside its own library's lock. Without a device (the same consumer paced on the clock) it
 * takes the frames and drops them, so the speech still ends on the title's clock.
 *
 * The ring (Ariel's own values, the amendment's "buffering"): 48000 Hz float stereo frames, 1 s
 * (SYSAUDIO_RING_FRAMES); the consumer starts taking an utterance once the ring holds 50 ms
 * (SYSAUDIO_START_FRAMES) or the utterance's stream has ended; after that every frame it asks for
 * and the ring does not have is counted as an underrun until the stream ends.
 *
 * Threads and locks: the ring has one mutex, always taken last (a caller may hold its own library's
 * lock, the ring never calls out while holding it). The producer is the speech engine's reader
 * thread (write, end, wait_drained) and the engine's start / cancel (begin, flush, under the TTS
 * library's lock). The consumer is the title's audio thread (mix, drop) and its open / close
 * (attach, detach). The audio thread never takes the TTS library's lock: the end of an utterance is
 * seen by the reader thread, which waits on the ring's condition variable until the ring drained
 * and then reports the done itself.
 *
 * SPEECH_MUTATION (test builds only, system/Makefile): 0 in every real build; see system_audio.c.
 */
#ifndef ARIEL_SYSTEM_AUDIO_H
#define ARIEL_SYSTEM_AUDIO_H

#include <stdint.h>

#define SYSAUDIO_RATE         48000u
#define SYSAUDIO_RING_FRAMES  48000u   /* 1 s of float stereo: 384000 bytes */
#define SYSAUDIO_START_FRAMES 2400u    /* 50 ms: the start threshold, to be set on the board */

/* ---- the producer: the speech engine ---- */

/* Flushes the ring and starts a new utterance; *utt names it for the calls below. Returns 0 (and
 * starts nothing) when no consumer is attached: the system has no output for the speech. */
int ariel_sysaudio_begin(uint32_t *utt);
/* Writes n frames (2n floats, already 48 kHz stereo at their gain). Blocks while the ring is full
 * (backpressure: the reader stops reading the engine's pipe). Returns n, or -1 when utt is no
 * longer the current utterance (flushed by a cancel or replaced). */
int ariel_sysaudio_write(uint32_t utt, const float *frames, uint32_t n);
/* The utterance's stream has ended: what the ring holds is all there is. */
void ariel_sysaudio_end(uint32_t utt);
/* Waits until the consumer has taken every frame of an ended utterance. Returns 1 then (with the
 * utterance's underruns in *underruns), 0 when utt was flushed or replaced meanwhile. */
int ariel_sysaudio_wait_drained(uint32_t utt, uint64_t *underruns);
/* Drops what the ring holds and ends the current utterance at once (a cancel): a writer blocked on
 * it, or waiting for the drain, returns. */
void ariel_sysaudio_flush(void);

/* ---- the consumer: the audio library holding the SDK port (or paced on the clock as the main mix) ---- */

/* Becomes the consumer: 1, or 0 when another one is attached (it keeps the speech). */
int ariel_sysaudio_attach(void);
/* The consumer goes away (who names the call). While the system is speaking this is a named stop:
 * the speech has no output left. */
void ariel_sysaudio_detach(const char *who);
/* Adds the ring's next frames into a float stereo block of 'frames' frames (once the start
 * threshold is met); a block the ring cannot fill is counted as underrun frames. */
void ariel_sysaudio_mix(float *block, uint32_t frames);
/* As mix, with no block: the frames are taken and dropped (the consumer has no device). */
void ariel_sysaudio_drop(uint32_t frames);

/* ---- for the tests and the run's report ---- */
struct ariel_sysaudio_stats {
	uint32_t frames;            /* held by the ring */
	int attached, active, playing, ended;
	uint64_t underruns;         /* the current (or last) utterance's */
	uint64_t taken;             /* frames the consumer took from the current (or last) utterance */
};
void ariel_sysaudio_stats(struct ariel_sysaudio_stats *s);

#endif
