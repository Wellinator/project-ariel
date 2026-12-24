// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceTextToSpeech2's production speech engine: the espeak-ng program run as a
 * separate process, one per utterance (sdk/PROPOSAL-text-to-speech.md 1A and amendment 1, approved
 * 2026-12-01). espeak-ng is GPL-3.0 and Ariel is MIT: nothing of it is linked or copied, the runtime
 * only starts the program and reads its standard output. The pieces below are public for the test
 * (system/test_tts2_engine.c).
 */
#ifndef ARIEL_TTS2_ESPEAK_H
#define ARIEL_TTS2_ESPEAK_H

#include <stddef.h>
#include <stdint.h>

#include "text_to_speech2.h"

/* the engine text_to_speech2.c uses unless a test sets another (ariel_tts2_set_engine) */
extern const struct ariel_tts2_engine ariel_tts2_espeak;

/* the espeak-ng voice (-v) for one of title E's 17 language codes (the amendment's table), NULL
 * for any other code */
const char *ariel_tts2_voice(uint32_t language);

/* UTF-16 -> UTF-8: a surrogate pair is one code point; an unpaired surrogate becomes U+FFFD
 * (Ariel's own). out holds at least 3 * len + 1 bytes; returns the bytes written, NUL-terminated. */
size_t ariel_tts2_utf8(const uint16_t *text, uint32_t len, char *out);

/* The resampler: mono 22050 Hz -> 48000 Hz, a polyphase windowed-sinc filter, the ratio 320 / 147.
 * TTS2_RS_TAPS input samples per output (each phase), a Kaiser window (beta TTS2_RS_BETA), the cutoff
 * at the input's Nyquist frequency (11025 Hz); each phase normalized to a DC gain of 1. */
#define TTS2_RS_IN_RATE   22050u
#define TTS2_RS_UP        320u
#define TTS2_RS_DOWN      147u
#define TTS2_RS_HIST      64u           /* input samples kept: >= TTS2_RS_TAPS, a power of two */
struct tts2_resampler {
	float hist[TTS2_RS_HIST];       /* the last input samples, by their index mod TTS2_RS_HIST */
	uint64_t in;                    /* input samples given so far */
	uint64_t out;                   /* output samples produced so far */
};
void tts2_resampler_init(struct tts2_resampler *r);
/* n input samples in; returns the outputs written to out, at most 3 * n + 3 */
size_t tts2_resample(struct tts2_resampler *r, const float *in, size_t n, float *out);
/* the end of the input: the outputs still owed for the samples given (zeros after them); at most
 * TTS2_RS_HIST * 3 */
size_t tts2_resample_flush(struct tts2_resampler *r, float *out);
/* the taps per phase this build uses */
unsigned tts2_resampler_taps(void);

#endif
