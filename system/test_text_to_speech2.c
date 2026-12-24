// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/text_to_speech2.c against research/libSceTextToSpeech2-spec.md
 * ("How title E calls it", "Ariel's implementation (step 1)"). CPU only: a fake engine behind the
 * one internal call (libs/text_to_speech2.h) records what Speak passes (token, language, text, length,
 * volume, rate) and the cancels; the test ends the "speech" with ariel_tts2_speech_done, once from
 * another thread while the title's side polls the status, as title E does.
 *
 * Covered: title E's sequence (Initialize, Open, Speak, status polled to 0, a language change as
 * Cancel, Close, Open, Terminate from an open session), Speak returning before the speech ends, a
 * Speak while speaking replacing the utterance, a late done of a cancelled or replaced utterance
 * ignored, Cancel when idle, Initialize again after Terminate; and every named stop, each in a forked
 * child: the stand-in ariel_stop exits 7 only once the child reached the call under test (armed),
 * so a stop that comes earlier does not count. An unarmed stop in the parent is a [bad] line. Run by
 * `make -C system check`, also against text_to_speech2.c built with TTS2_MUTATION 1..22, each of
 * which must fail here. Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "text_to_speech2.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

static int g_bad, g_checks;
static volatile int g_armed;                    /* a child reached the call under test */
static int g_child;
void ariel_stop(const char *why)
{
	if (g_child) {
		printf("[stop] %s", why);
		fflush(stdout);
		_exit(g_armed ? 7 : 8);
	}
	printf("[bad] an unexpected stop: %s", why);
	printf("[tts2] %d checks, %d bad\n", g_checks, g_bad + 1);
	fflush(stdout);
	_exit(1);
}

int32_t sceTextToSpeech2Initialize(const void *param);
int sceTextToSpeech2Open(const void *parameter);
int sceTextToSpeech2Speak(const void *parameter);
int sceTextToSpeech2Cancel(void);
int sceTextToSpeech2GetSpeechStatus(int32_t *status);
int sceTextToSpeech2Close(void);
int sceTextToSpeech2Terminate(void);

/* AnyPS5 5e58891 core/libs/prx/libSceTextToSpeech2/include/Api.hpp:5-25 */
struct init_param {
	uint32_t version;
	int32_t thread_priority;
	uint64_t cpu_affinity;
	uint8_t reserved[48];
};
struct open_param {
	uint32_t language;
	uint32_t voice_type;
	uint8_t reserved[56];
};
struct speak_param {
	const uint16_t *text;
	uint32_t length;
	uint32_t mode;
	uint32_t volume;
	int32_t speed;
	uint8_t reserved[40];
};
_Static_assert(sizeof(struct init_param) == 64 && sizeof(struct open_param) == 64 && sizeof(struct speak_param) == 64,
	       "64-byte parameters");

static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* ------------------------------------- the fake engine ------------------------------------- */

static struct {
	int starts, cancels;
	uint32_t token, language, len, volume;
	int32_t rate;
	uint16_t text[64];
} g_fe;

static void fake_start(uint32_t token, uint32_t language, const uint16_t *text, uint32_t len, uint32_t volume,
		       int32_t rate)
{
	g_fe.starts++;
	g_fe.token = token;
	g_fe.language = language;
	g_fe.len = len;
	g_fe.volume = volume;
	g_fe.rate = rate;
	memset(g_fe.text, 0, sizeof g_fe.text);
	for (uint32_t i = 0; i < len && i < 64; i++)    /* the engine copies (the header's contract) */
		g_fe.text[i] = text[i];
}
static void fake_cancel(void) { g_fe.cancels++; }
static const struct ariel_tts2_engine g_fake = { "fake", fake_start, fake_cancel };

/* ------------------------------------- the title's side ------------------------------------- */

/* title E's Initialize: @0 0x02000000, @4 0x26c, @8 0xc00 (the spec) */
static int t_init(uint32_t version)
{
	struct init_param p;
	memset(&p, 0, sizeof p);
	p.version = version;
	p.thread_priority = 0x26c;
	p.cpu_affinity = 0xc00;
	return sceTextToSpeech2Initialize(&p);
}
static int t_open(uint32_t language, uint32_t voice)
{
	struct open_param p;
	memset(&p, 0, sizeof p);
	p.language = language;
	p.voice_type = voice;
	return sceTextToSpeech2Open(&p);
}
static uint16_t g_text[64];
static uint32_t u16(const char *s)
{
	uint32_t i = 0;
	for (; s[i]; i++)
		g_text[i] = (uint8_t)s[i];
	g_text[i] = 0;
	return i;
}
/* title E's Speak: @0 text, @8 its length without the NUL, @12 0, @16 1..100, @20 1 */
static int t_speak_full(const char *s, uint32_t len, uint32_t mode, uint32_t volume, int32_t rate)
{
	struct speak_param p;
	memset(&p, 0, sizeof p);
	u16(s);
	p.text = g_text;
	p.length = len;
	p.mode = mode;
	p.volume = volume;
	p.speed = rate;
	return sceTextToSpeech2Speak(&p);
}
static int t_speak(const char *s, uint32_t volume) { return t_speak_full(s, (uint32_t)strlen(s), 0, volume, 1); }
static int32_t status(void)
{
	int32_t s = 0x55;
	expect("GetSpeechStatus answers 0", sceTextToSpeech2GetSpeechStatus(&s), 0);
	return s;
}
static int fe_text_is(const char *s)
{
	size_t n = strlen(s);
	if (g_fe.len != n)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (g_fe.text[i] != (uint8_t)s[i])
			return 0;
	return 1;
}

/* the engine's thread ends the utterance after a while */
static void *done_later(void *arg)
{
	struct timespec ts = { 0, 20 * 1000 * 1000 };
	nanosleep(&ts, NULL);
	ariel_tts2_speech_done((uint32_t)(uintptr_t)arg);
	return NULL;
}

/* -------------------------------------- the named stops -------------------------------------- */

static void expect_stop(const char *what, void (*body)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_child = 1;
		g_armed = 0;
		body();
		printf("[child] %s: returned with no stop\n", what);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	expect(what, WIFEXITED(st) ? WEXITSTATUS(st) : -1, 7);
}

#define ARM() (g_armed = 1)
static void ready(void) { t_init(0x02000000u); }
static void open_en(void) { ready(); t_open(1, 1); }

static void s_production(void) { ariel_tts2_set_engine(NULL); open_en(); ARM(); t_speak("hi", 50); }
static void s_open_first(void) { ARM(); t_open(1, 1); }
static void s_init_twice(void) { ready(); ARM(); t_init(0x02000000u); }
static void s_init_null(void) { ARM(); sceTextToSpeech2Initialize(NULL); }
static void s_init_version(void) { ARM(); t_init(0); }
static void s_open_twice(void) { open_en(); ARM(); t_open(1, 1); }
static void s_open_null(void) { ready(); ARM(); sceTextToSpeech2Open(NULL); }
static void s_lang_10(void) { ready(); ARM(); t_open(10, 1); }
static void s_lang_23(void) { ready(); ARM(); t_open(23, 1); }
static void s_lang_max(void) { ready(); ARM(); t_open(0xffffffffu, 1); }
static void s_voice_0(void) { ready(); ARM(); t_open(1, 0); }
static void s_speak_none(void) { ARM(); t_speak("hi", 50); }
static void s_speak_ready(void) { ready(); ARM(); t_speak("hi", 50); }
static void s_speak_null(void) { open_en(); ARM(); sceTextToSpeech2Speak(NULL); }
static void s_text_null(void)
{
	open_en();
	struct speak_param p;
	memset(&p, 0, sizeof p);
	p.length = 2;
	p.volume = 50;
	p.speed = 1;
	ARM();
	sceTextToSpeech2Speak(&p);
}
static void s_mode_1(void) { open_en(); ARM(); t_speak_full("hi", 2, 1, 50, 1); }
static void s_vol_0(void) { open_en(); ARM(); t_speak_full("hi", 2, 0, 0, 1); }
static void s_vol_101(void) { open_en(); ARM(); t_speak_full("hi", 2, 0, 101, 1); }
static void s_rate_0(void) { open_en(); ARM(); t_speak_full("hi", 2, 0, 50, 0); }
static void s_rate_2(void) { open_en(); ARM(); t_speak_full("hi", 2, 0, 50, 2); }
static void s_status_null(void) { open_en(); ARM(); sceTextToSpeech2GetSpeechStatus(NULL); }
static void s_status_ready(void) { int32_t s; ready(); ARM(); sceTextToSpeech2GetSpeechStatus(&s); }
static void s_cancel_ready(void) { ready(); ARM(); sceTextToSpeech2Cancel(); }
static void s_close_ready(void) { ready(); ARM(); sceTextToSpeech2Close(); }
static void s_close_twice(void) { open_en(); sceTextToSpeech2Close(); ARM(); sceTextToSpeech2Close(); }
static void s_close_none(void) { ARM(); sceTextToSpeech2Close(); }
static void s_close_speaking(void) { open_en(); t_speak("hi", 50); ARM(); sceTextToSpeech2Close(); }
static void s_term_none(void) { ARM(); sceTextToSpeech2Terminate(); }
static void s_term_twice(void) { ready(); sceTextToSpeech2Terminate(); ARM(); sceTextToSpeech2Terminate(); }
static void s_after_term(void) { open_en(); sceTextToSpeech2Terminate(); ARM(); t_speak("hi", 50); }

int main(void)
{
	/* the production engine first (espeak-ng, step 2): with no audio port open Speak stops before it
	 * starts the engine (test_tts2_engine.c covers the engine) */
	expect_stop("the production engine with no audio port: Speak stops", s_production);
	ariel_tts2_set_engine(&g_fake);

	/* out of order */
	expect_stop("Open before Initialize", s_open_first);
	expect_stop("a second Initialize", s_init_twice);
	expect_stop("Open twice", s_open_twice);
	expect_stop("Speak before Initialize", s_speak_none);
	expect_stop("Speak before Open", s_speak_ready);
	expect_stop("GetSpeechStatus before Open", s_status_ready);
	expect_stop("Cancel before Open", s_cancel_ready);
	expect_stop("Close before Open", s_close_ready);
	expect_stop("Close twice", s_close_twice);
	expect_stop("Close before Initialize", s_close_none);
	expect_stop("Close while speaking", s_close_speaking);
	expect_stop("Terminate before Initialize", s_term_none);
	expect_stop("Terminate twice", s_term_twice);
	expect_stop("Speak after Terminate", s_after_term);
	/* values title E never passes */
	expect_stop("Initialize, NULL", s_init_null);
	expect_stop("Initialize, version 0", s_init_version);
	expect_stop("Open, NULL", s_open_null);
	expect_stop("Open, language 10 (not one of the 17)", s_lang_10);
	expect_stop("Open, language 23", s_lang_23);
	expect_stop("Open, language 0xffffffff", s_lang_max);
	expect_stop("Open, voice type 0", s_voice_0);
	expect_stop("Speak, NULL", s_speak_null);
	expect_stop("Speak, NULL text", s_text_null);
	expect_stop("Speak, mode 1", s_mode_1);
	expect_stop("Speak, volume 0", s_vol_0);
	expect_stop("Speak, volume 101", s_vol_101);
	expect_stop("Speak, rate 0", s_rate_0);
	expect_stop("Speak, rate 2", s_rate_2);
	expect_stop("GetSpeechStatus, NULL", s_status_null);

	/* title E's sequence: Initialize at the platform object's construction, Open */
	expect("Initialize", t_init(0x02000000u), 0);
	expect("Open en_US (1)", t_open(1, 1), 0);
	expect("status, idle", status(), 0);
	expect("Cancel, idle", sceTextToSpeech2Cancel(), 0);
	expect("... no engine cancel", g_fe.cancels, 0);

	/* Speak returns before the speech ends; the engine has what @0, @8, @16, @20 said */
	expect("Speak", t_speak("Hello", 70), 0);
	expect("... one start", g_fe.starts, 1);
	expect("... the text", fe_text_is("Hello"), 1);
	expect("... the length", g_fe.len, 5);
	expect("... the language", g_fe.language, 1);
	expect("... the volume (@16)", g_fe.volume, 70);
	expect("... the rate (@20)", g_fe.rate, 1);
	expect("status, speaking", status(), 1);
	expect("status, still speaking", status(), 1);
	ariel_tts2_speech_done(g_fe.token);
	expect("status, done", status(), 0);
	expect("... no cancel", g_fe.cancels, 0);

	/* the end from the engine's thread while the title polls (the mutex) */
	expect("Speak, the edges of the volume (1)", t_speak("a", 1), 0);
	expect("... volume 1", g_fe.volume, 1);
	expect("... speaking before the engine's thread starts", status(), 1);
	pthread_t th;
	pthread_create(&th, NULL, done_later, (void *)(uintptr_t)g_fe.token);
	int polls = 0;
	while (status() != 0 && polls < 2000) {
		struct timespec ts = { 0, 1000 * 1000 };
		nanosleep(&ts, NULL);
		polls++;
	}
	pthread_join(th, NULL);
	expect("polled to 0 from another thread's done", polls < 2000, 1);

	/* an empty text speaks nothing: the running utterance is cancelled, status 0, the engine not
	 * started (Ariel's own) */
	expect("Speak one more", t_speak("one", 100), 0);
	{
		const int c = g_fe.cancels, st = g_fe.starts;
		expect("Speak, length 0, while speaking", t_speak_full("hi", 0, 0, 50, 1), 0);
		expect("... the running one cancelled", g_fe.cancels, c + 1);
		expect("... the engine not started", g_fe.starts, st);
		expect("... status 0", status(), 0);
		expect("Speak, length 0, idle", t_speak_full("hi", 0, 0, 50, 1), 0);
		expect("... still not started", g_fe.starts, st);
	}

	/* a Speak while speaking replaces the utterance (Ariel's own); the old one's done is ignored */
	expect("Speak one", t_speak("one", 100), 0);
	expect("... volume 100", g_fe.volume, 100);
	const uint32_t first = g_fe.token;
	const int c0 = g_fe.cancels;
	expect("Speak two while speaking", t_speak("two", 50), 0);
	expect("... the first cancelled", g_fe.cancels, c0 + 1);
	expect("... the engine speaks two", fe_text_is("two"), 1);
	expect("... a new token", g_fe.token != first, 1);
	expect("status, speaking two", status(), 1);
	ariel_tts2_speech_done(first);
	expect("status, one's late done ignored", status(), 1);
	ariel_tts2_speech_done(g_fe.token);
	expect("status, two done", status(), 0);

	/* Cancel while speaking; a late done changes nothing */
	expect("Speak", t_speak("cancel me", 50), 0);
	const int c1 = g_fe.cancels;
	expect("Cancel", sceTextToSpeech2Cancel(), 0);
	expect("... the engine cancelled", g_fe.cancels, c1 + 1);
	expect("status, cancelled", status(), 0);
	ariel_tts2_speech_done(g_fe.token);
	expect("status, a late done", status(), 0);
	expect("Cancel again, idle", sceTextToSpeech2Cancel(), 0);
	expect("... no second cancel", g_fe.cancels, c1 + 1);

	/* a language change, as title E does it: status != 0 -> Cancel, Close, Open */
	expect("Speak", t_speak("english", 50), 0);
	if (status() != 0)
		expect("Cancel", sceTextToSpeech2Cancel(), 0);
	expect("Close", sceTextToSpeech2Close(), 0);
	expect("Open ja_JP (0) after Close", t_open(0, 1), 0);
	expect("Speak", t_speak("nihongo", 50), 0);
	expect("... the language", g_fe.language, 0);
	ariel_tts2_speech_done(g_fe.token);
	expect("Close, idle", sceTextToSpeech2Close(), 0);
	expect("Open fr_CA (22)", t_open(22, 1), 0);

	/* Terminate at the destruction, from an open session, while speaking */
	expect("Speak", t_speak("bye", 50), 0);
	const int c2 = g_fe.cancels;
	expect("Terminate, open and speaking", sceTextToSpeech2Terminate(), 0);
	expect("... the utterance cancelled", g_fe.cancels, c2 + 1);

	/* again after Terminate; Terminate from initialized-not-open */
	expect("Initialize after Terminate", t_init(0x02000000u), 0);
	expect("Terminate, not open", sceTextToSpeech2Terminate(), 0);
	expect("Initialize", t_init(0x02000000u), 0);
	expect("Open pt_BR (17)", t_open(17, 1), 0);
	expect("status, idle after a new Open", status(), 0);
	expect("Terminate, open and idle", sceTextToSpeech2Terminate(), 0);
	expect("... no cancel", g_fe.cancels, c2 + 1);

	/* every one of the 17 codes opens */
	static const uint32_t codes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 13, 16, 17, 18, 19, 20, 22 };
	expect("Initialize", t_init(0x02000000u), 0);
	for (unsigned i = 0; i < sizeof codes / sizeof *codes; i++) {
		char w[48];
		snprintf(w, sizeof w, "Open language %u", codes[i]);
		expect(w, t_open(codes[i], 1), 0);
		expect("Close", sceTextToSpeech2Close(), 0);
	}
	expect("Terminate", sceTextToSpeech2Terminate(), 0);

	printf("[tts2] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
