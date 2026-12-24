// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceTextToSpeech2's one internal call: the speech engine behind the library
 * (sdk/PROPOSAL-text-to-speech.md, approved: 1A, the engine behind one internal call; step 1, the
 * state machine, in text_to_speech2.c). The seam is Ariel's own (research/libSceTextToSpeech2-spec.md,
 * "Ariel's implementation (step 1)").
 *
 * The contract:
 * - start: speak len UTF-16 units of text, in the title's language code (one of the 17 Open accepts),
 *   at volume 1..100 and rate 1 (the only values Speak passes on). It copies the text before it
 *   returns (the title may reuse its buffer at once) and returns before the speech ends. token names
 *   this utterance; the engine passes it back to ariel_tts2_speech_done when the speech ends.
 * - cancel: stop the utterance started last, at once. No done is needed for it (a late one is
 *   ignored by its token).
 * - start and cancel are called with the library's lock held, so they never run at once; they MUST
 *   NOT call ariel_tts2_speech_done themselves (it takes that lock), and MUST NOT wait on the
 *   thread that calls it (a join or an acknowledgement from a thread blocked in
 *   ariel_tts2_speech_done deadlocks). The done comes from the engine's own thread, any time after
 *   start returned.
 * - An engine that cannot speak stops the run naming why (ariel_stop); it never fakes a done.
 */
#ifndef ARIEL_TEXT_TO_SPEECH2_H
#define ARIEL_TEXT_TO_SPEECH2_H

#include <stdint.h>

struct ariel_tts2_engine {
	const char *name;
	void (*start)(uint32_t token, uint32_t language, const uint16_t *text, uint32_t len, uint32_t volume,
		      int32_t rate);
	void (*cancel)(void);
};

/* the engine Speak uses; NULL puts back the production one (step 2: espeak-ng as a separate process,
 * tts2_espeak.c). Called before the title starts, or by a test. */
void ariel_tts2_set_engine(const struct ariel_tts2_engine *e);
/* the speech of utterance token has ended: from any thread; a token that is not the current
 * utterance (cancelled, replaced) is ignored */
void ariel_tts2_speech_done(uint32_t token);

#endif
