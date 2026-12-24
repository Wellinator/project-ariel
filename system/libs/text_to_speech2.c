// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceTextToSpeech2: the system reads a title's text aloud
 * (research/libSceTextToSpeech2-spec.md; sdk/PROPOSAL-text-to-speech.md, approved 2026-11-25: 1A,
 * 2A, 3A). Step 1 of the proposal: the 7 functions title E imports (Initialize, Open, Speak, Cancel,
 * GetSpeechStatus, Close, Terminate) as a state machine, with the engine behind one internal call
 * (text_to_speech2.h). Step 2: the production engine is espeak-ng, a separate process, its speech
 * mixed at the runtime's output stage (tts2_espeak.c, system_audio.c; the proposal's amendment 1).
 *
 * Sources, evidence level 3 (read, not copied): AnyPS5 5e58891
 * core/libs/prx/libSceTextToSpeech2/include/Api.hpp:5-25 (the three 64-byte parameters, their
 * field names), :29-36 (the signatures), Export.cpp:13-16 (the sizes asserted). AnyPS5 answers every
 * call 0x8002002D (Export.cpp:20-51), its own note calls that a silent stub
 * (docs/dev/debt/libSceTextToSpeech2.md:3-5): no behaviour is taken from it. Title E's calls, read
 * from its eboot.bin: the spec, "How title E calls it".
 *
 * Every value no source gives is Ariel's own, 3A, listed in the spec ("Ariel's implementation
 * (step 1)"): each call answers 0 when it did its work; GetSpeechStatus writes 0 when not speaking,
 * 1 while speaking; a call out of order, a NULL parameter, a value outside what title E passes is a
 * named stop (ariel_stop), never a made-up error code.
 *
 * The states (Ariel's own; one implicit session per process, the spec "No handle"):
 *   NONE -Initialize-> READY -Open-> OPEN -Close-> READY -Terminate-> NONE; Terminate from OPEN
 *   too (title E closes only on a language change, so it terminates an open session). Speaking is
 *   OPEN with an utterance running: Speak starts it and returns at once, Cancel or the engine's done
 *   ends it, a Speak while speaking replaces it (Ariel's own: the old utterance is cancelled).
 *
 * Threads: Speak, Cancel and the status may come from the title's threads, the done from the
 * engine's; one mutex guards the state. Each utterance has a token, so a done that arrives after
 * a Cancel or a replacing Speak does not end the new utterance.
 *
 * Guest pointers, Ariel's convention (ime_dialog.c): an unmapped pointer is not detected and the
 * title faults; a NULL one is a named stop here (no source answer).
 *
 * TTS2_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..22 each break one
 * rule, so system/test_text_to_speech2.c can show that it sees a broken library.
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"
#include "text_to_speech2.h"
#include "tts2_espeak.h"

#ifndef TTS2_MUTATION
#define TTS2_MUTATION 0
#endif

/* TextToSpeechInitParameter, Api.hpp:5-10 */
struct tts2_init_param {
	uint32_t version;
	int32_t thread_priority;
	uint64_t cpu_affinity;
	uint8_t reserved[48];
};
/* TextToSpeechOpenParameter, Api.hpp:12-16 */
struct tts2_open_param {
	uint32_t language;
	uint32_t voice_type;
	uint8_t reserved[56];
};
/* TextToSpeechSpeakParameter, Api.hpp:18-25 */
struct tts2_speak_param {
	const uint16_t *text;
	uint32_t length;
	uint32_t mode;
	uint32_t volume;
	int32_t speed;
	uint8_t reserved[40];
};
_Static_assert(sizeof(struct tts2_init_param) == 64, "Export.cpp:13");
_Static_assert(sizeof(struct tts2_open_param) == 64, "Export.cpp:14");
_Static_assert(sizeof(struct tts2_speak_param) == 64, "Export.cpp:15");
_Static_assert(offsetof(struct tts2_speak_param, reserved) == 24, "Export.cpp:16");
_Static_assert(offsetof(struct tts2_speak_param, length) == 8 && offsetof(struct tts2_speak_param, volume) == 16 &&
	       offsetof(struct tts2_speak_param, speed) == 20, "title E's @8, @16, @20");

/* the only values title E passes (the spec, "How title E calls it"); any other is a named stop */
#define TTS2_INIT_VERSION 0x02000000u           /* Initialize @0 */
#define TTS2_VOICE_TYPE   1u                    /* Open @4 */
#define TTS2_SPEAK_MODE   0u                    /* Speak @12 */
#define TTS2_VOLUME_MIN   1u                    /* Speak @16: the title's 1..100 setting */
#define TTS2_VOLUME_MAX   100u
#define TTS2_RATE_NORMAL  1                     /* Speak @20 */

/* the status GetSpeechStatus writes (3A, Ariel's own: title E tests only == 0) */
#define TTS2_STATUS_IDLE     0
#define TTS2_STATUS_SPEAKING 1

enum tts2_state { TTS2_NONE, TTS2_READY, TTS2_OPEN };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static enum tts2_state g_state = TTS2_NONE;
static uint32_t g_language;                     /* the open session's language code */
static int g_speaking;
static uint32_t g_token;                        /* the utterance started last */

/* ------------------------------ the production engine (step 2) ------------------------------ */

/* espeak-ng as a separate process, its speech mixed at the output stage (tts2_espeak.c) */
static const struct ariel_tts2_engine *g_engine = &ariel_tts2_espeak;

void ariel_tts2_set_engine(const struct ariel_tts2_engine *e)
{
	pthread_mutex_lock(&g_lock);
	g_engine = e ? e : &ariel_tts2_espeak;
	pthread_mutex_unlock(&g_lock);
}

void ariel_tts2_speech_done(uint32_t token)
{
	pthread_mutex_lock(&g_lock);
	if (g_speaking && (token == g_token || TTS2_MUTATION == 7))
		g_speaking = 0;
	pthread_mutex_unlock(&g_lock);
}

/* ------------------------------------ the library ------------------------------------ */

static const char *state_name(enum tts2_state s)
{
	return s == TTS2_NONE ? "not initialized" : s == TTS2_READY ? "initialized, not open" : "open";
}

/* a call in a state no source gives an answer for: a named stop (3A). Called with g_lock held. */
static void out_of_order(const char *fn, const char *needs)
{
	char why[200];
	snprintf(why, sizeof why, "%s: called while the library is %s (it needs %s): no source gives the "
		 "answer to a call out of order\n", fn, state_name(g_state), needs);
	ariel_stop(why);
}

static void bad_value(const char *fn, const char *what, long long v)
{
	char why[200];
	snprintf(why, sizeof why, "%s: %s %lld is not a value title E passes: no source gives its meaning\n", fn,
		 what, v);
	ariel_stop(why);
}

/* the cancel of a running utterance, with g_lock held */
static void cancel_running(void)
{
	if (!g_speaking)
		return;
	g_engine->cancel();
	g_speaking = 0;
}

/* title E's 17 language codes (the spec, "The language codes"): ja_JP 0 .. fr_CA 22 */
static int language_known(uint32_t l)
{
	static const uint8_t codes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 13, 16, 17, 18, 19, 20, 22 };
	if (TTS2_MUTATION == 4 && l == 10)
		return 1;
	for (unsigned i = 0; i < sizeof codes; i++)
		if (codes[i] == l)
			return 1;
	return 0;
}

/* int32_t sceTextToSpeech2Initialize(const TextToSpeechInitParameter *param) (Api.hpp:30): NONE ->
 * READY, 0. The priority and affinity (@4, @8) are read by nothing: the engine is a separate process
 * on the host's scheduler, its reader a host thread. */
int32_t sceTextToSpeech2Initialize(const void *param)
{
	ARIEL_CALL("%p", param);
	const struct tts2_init_param *p = param;
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_NONE && TTS2_MUTATION != 2)
		out_of_order("sceTextToSpeech2Initialize", "not initialized (a second Initialize)");
	if (!p)
		ariel_stop("sceTextToSpeech2Initialize: a NULL parameter: no source answer\n");
	if (p->version != TTS2_INIT_VERSION && TTS2_MUTATION != 17)
		bad_value("sceTextToSpeech2Initialize", "version", p->version);
	g_state = TTS2_READY;
	g_speaking = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2Open(const TextToSpeechOpenParameter *parameter) (Api.hpp:34): READY -> OPEN
 * with the language, 0. The language one of title E's 17, the voice type 1. */
int sceTextToSpeech2Open(const void *parameter)
{
	ARIEL_CALL("%p", parameter);
	const struct tts2_open_param *p = parameter;
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_READY && !(TTS2_MUTATION == 1 && g_state == TTS2_NONE))
		out_of_order("sceTextToSpeech2Open", "initialized and not open");
	if (!p)
		ariel_stop("sceTextToSpeech2Open: a NULL parameter: no source answer\n");
	if (!language_known(p->language))
		bad_value("sceTextToSpeech2Open", "language code", p->language);
	if (p->voice_type != TTS2_VOICE_TYPE && TTS2_MUTATION != 18)
		bad_value("sceTextToSpeech2Open", "voice type", p->voice_type);
	g_language = p->language;
	g_speaking = 0;
	g_state = TTS2_OPEN;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2Speak(const TextToSpeechSpeakParameter *parameter) (Api.hpp:35): OPEN; the
 * text (@0, @8 UTF-16 units) goes to the engine with the volume (@16) and rate (@20), 0, before the
 * speech ends. A Speak while speaking cancels the running utterance first (Ariel's own). */
int sceTextToSpeech2Speak(const void *parameter)
{
	ARIEL_CALL("%p", parameter);
	const struct tts2_speak_param *p = parameter;
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_OPEN && !(TTS2_MUTATION == 3 && g_state == TTS2_READY))
		out_of_order("sceTextToSpeech2Speak", "an open session");
	if (!p)
		ariel_stop("sceTextToSpeech2Speak: a NULL parameter: no source answer\n");
	if (!p->text)
		ariel_stop("sceTextToSpeech2Speak: a NULL text: no source answer\n");
	if (p->mode != TTS2_SPEAK_MODE && TTS2_MUTATION != 20)
		bad_value("sceTextToSpeech2Speak", "mode (@12)", p->mode);
	const uint32_t vmin = TTS2_MUTATION == 13 ? 0 : TTS2_VOLUME_MIN;
	if (p->volume < vmin || p->volume > TTS2_VOLUME_MAX)
		bad_value("sceTextToSpeech2Speak", "volume (@16)", p->volume);
	if (p->speed != TTS2_RATE_NORMAL && !(TTS2_MUTATION == 19 && p->speed == 2))
		bad_value("sceTextToSpeech2Speak", "rate (@20)", p->speed);
	if (TTS2_MUTATION != 8)
		cancel_running();
	/* an empty text (title E's wrapper passes its converted size with no empty check, the review of
	 * 2026-11-25): nothing to speak, the running utterance replaced by silence, status 0 (Ariel's
	 * own) */
	if (p->length == 0 && TTS2_MUTATION != 12) {
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	g_token++;
	const uint32_t len = TTS2_MUTATION == 15 ? p->length - 1 : p->length;
	if (TTS2_MUTATION == 6)
		g_engine->start(g_token, g_language, p->text, len, (uint32_t)p->speed, (int32_t)p->volume);
	else
		g_engine->start(g_token, g_language, p->text, len, p->volume, p->speed);
	g_speaking = 1;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2Cancel(void) (Api.hpp:31): OPEN; the running utterance ends at once, 0; idle,
 * nothing to do, 0 */
int sceTextToSpeech2Cancel(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_OPEN)
		out_of_order("sceTextToSpeech2Cancel", "an open session");
	if (TTS2_MUTATION == 21 && !g_speaking)
		out_of_order("sceTextToSpeech2Cancel", "an utterance");
	if (TTS2_MUTATION != 9)
		cancel_running();
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2GetSpeechStatus(int32_t *status) (Api.hpp:33): OPEN; 0 or 1 into *status, 0 */
int sceTextToSpeech2GetSpeechStatus(int32_t *status)
{
	ARIEL_CALL_HOT("%p", (void *)status);
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_OPEN)
		out_of_order("sceTextToSpeech2GetSpeechStatus", "an open session");
	if (!status) {
		if (TTS2_MUTATION == 14) {
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		ariel_stop("sceTextToSpeech2GetSpeechStatus: a NULL status pointer: no source answer\n");
	}
	*status = g_speaking && TTS2_MUTATION != 5 ? TTS2_STATUS_SPEAKING : TTS2_STATUS_IDLE;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2Close(void) (Api.hpp:32): OPEN and not speaking -> READY, 0. Title E cancels
 * first when the status is not 0 (the spec); Close while speaking has no source answer: a stop. */
int sceTextToSpeech2Close(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	if (g_state != TTS2_OPEN)
		out_of_order("sceTextToSpeech2Close", "an open session");
	if (g_speaking && TTS2_MUTATION != 10)
		out_of_order("sceTextToSpeech2Close", "no utterance running (title E cancels first)");
	if (TTS2_MUTATION != 16)
		g_state = TTS2_READY;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceTextToSpeech2Terminate(void) (Api.hpp:36): READY or OPEN -> NONE, 0; an open session is
 * closed and its running utterance cancelled (title E terminates without a Close, the spec) */
int sceTextToSpeech2Terminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	if (g_state == TTS2_NONE)
		out_of_order("sceTextToSpeech2Terminate", "an initialized library");
	if (TTS2_MUTATION == 22 && g_state == TTS2_OPEN)
		out_of_order("sceTextToSpeech2Terminate", "a closed session");
	if (TTS2_MUTATION != 11)
		cancel_running();
	g_state = TTS2_NONE;
	pthread_mutex_unlock(&g_lock);
	return 0;
}
