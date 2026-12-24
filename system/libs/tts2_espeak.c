// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceTextToSpeech2's production speech engine: espeak-ng as a separate process,
 * its WAV read from a pipe, resampled to 48 kHz stereo and written into the system's audio source
 * (system_audio.h), which the audio library holding the SDK port mixes into what the title hears
 * (sdk/PROPOSAL-text-to-speech.md 1A, amendment 1 (a), approved 2026-12-01;
 * research/libSceTextToSpeech2-spec.md, "Ariel's implementation (step 2)").
 *
 * espeak-ng is GPL-3.0, Ariel is MIT: nothing of espeak-ng is linked, copied or read into this file;
 * the runtime only starts the program with posix_spawn and exchanges text and PCM through pipes (1A).
 * Its interface, read 2026-11-25 at github.com/espeak-ng/espeak-ng ee9fa7cc (facts only): --stdout
 * writes a WAV stream (src/espeak-ng.1.ronn:100-101) whose 44-byte header holds PCM format 1, one
 * channel, 16 bits and the voice's rate (src/espeak-ng.c:209-243), its data size a placeholder
 * 0x7ffff000 (:214) since stdout cannot be rewound (:250); the rate is 22050 Hz but for MBROLA
 * voices (src/libespeak-ng/speech.c:382, voices.c:690-705), and Ariel ships none. --stdin reads the
 * text to the end of the stream (espeak-ng.1.ronn:23-24), -b 1 takes it as UTF-8 (:71-72), -a 100
 * is the default amplitude (:37-38), -v the voice (:60).
 *
 * One utterance: start (under the TTS library's lock, never waiting) checks that a consumer holds the
 * output (ariel_sysaudio_begin), converts the text to UTF-8, starts `espeak-ng --stdout --stdin -b 1
 * -a 100 -v <voice>` found on PATH with posix_spawnp (no fork: the title's process is large; the pipes
 * are O_CLOEXEC and the child closes every descriptor above 2), and starts the utterance's reader
 * thread. The reader writes the text to the child's stdin and closes it, reads the WAV from its
 * stdout (both through poll, so a long text cannot deadlock the two pipes), checks the header (mono
 * S16 at 22050 Hz, else a named stop), resamples, copies mono to both channels with the linear gain
 * volume / 100 and writes the ring, which blocks it while full (backpressure: espeak-ng then blocks
 * on its own write). At the end of the stream it reaps the child, marks the end, waits until the
 * audio thread drained the ring and only then calls ariel_tts2_speech_done(token): the audio thread
 * never takes the TTS library's lock.
 *
 * cancel (under the TTS library's lock, never waiting on the reader): marks the utterance
 * cancelled, SIGKILLs the child and flushes the ring; the reader then sees the end of the pipe (or a
 * refused ring write), reaps the child, closes its descriptors and exits without a done. The child is
 * reaped in two steps (waitid with WNOWAIT, then the pid cleared under the engine's lock, then
 * waitpid), so a cancel can never signal a pid that was reaped and reused.
 *
 * SIGPIPE: the runtime leaves the host's SIGPIPE at its default (kernel_socket.c uses MSG_NOSIGNAL,
 * nothing sets SIG_IGN), so a write to a killed child's stdin would end the title. The reader
 * blocks SIGPIPE in its own thread's mask before its first write; a write to a closed pipe then
 * answers EPIPE, and the pending thread-directed SIGPIPE is taken with sigtimedwait before the
 * thread ends. The child starts with an empty mask and SIGPIPE at its default.
 *
 * Locks, in order: the TTS library's (start, cancel) -> the engine's g_lock (the current utterance,
 * its pid) -> the ring's (system_audio.c, always last). The reader takes the engine's lock and the
 * ring's on their own, never the TTS library's but through ariel_tts2_speech_done with nothing held.
 *
 * SPEECH_MUTATION (test builds only, system/Makefile): 0 in every real build. 3 the done before the
 * ring drained, 4 a too-short resampling filter (4 taps), 9 cancel does not kill the child, 10 the
 * gain not applied, 11 an unpaired surrogate passed through as CESU-8, 12 the WAV header's channels
 * and rate not checked, 13 en_GB on the US voice, 15 SIGPIPE not blocked in the reader.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "system_audio.h"
#include "tts2_espeak.h"

#ifndef SPEECH_MUTATION
#define SPEECH_MUTATION 0
#endif

extern char **environ;

/* ------------------------------------- the voices ------------------------------------- */

/* the amendment's table: title E's 17 codes (research/libSceTextToSpeech2-spec.md, "How title E
 * calls it") against espeak-ng's docs/languages.md and espeak-ng-data/lang/ at ee9fa7cc */
static const struct { uint8_t code; const char *voice; } k_voices[] = {
	{ 0, "ja" },  { 1, "en-us" }, { 2, "fr" },     { 3, "es" },  { 4, "de" },  { 5, "it" },
	{ 6, "nl" },  { 7, "pt" },    { 8, "ru" },     { 9, "ko" },  { 13, "sv" }, { 16, "pl" },
	{ 17, "pt-br" }, { 18, SPEECH_MUTATION == 13 ? "en-us" : "en" }, { 19, "tr" }, { 20, "es-419" },
	{ 22, "fr" },   /* fr_CA: no Canadian French voice; France's French, the named fallback */
};
#define TTS2_FR_CA 22u

const char *ariel_tts2_voice(uint32_t language)
{
	for (unsigned i = 0; i < sizeof k_voices / sizeof *k_voices; i++)
		if (k_voices[i].code == language)
			return k_voices[i].voice;
	return NULL;
}

/* ------------------------------------- UTF-16 -> UTF-8 ------------------------------------- */

static char *put_utf8(char *o, uint32_t c)
{
	if (c < 0x80) {
		*o++ = (char)c;
	} else if (c < 0x800) {
		*o++ = (char)(0xc0 | c >> 6);
		*o++ = (char)(0x80 | (c & 0x3f));
	} else if (c < 0x10000) {
		*o++ = (char)(0xe0 | c >> 12);
		*o++ = (char)(0x80 | (c >> 6 & 0x3f));
		*o++ = (char)(0x80 | (c & 0x3f));
	} else {
		*o++ = (char)(0xf0 | c >> 18);
		*o++ = (char)(0x80 | (c >> 12 & 0x3f));
		*o++ = (char)(0x80 | (c >> 6 & 0x3f));
		*o++ = (char)(0x80 | (c & 0x3f));
	}
	return o;
}

size_t ariel_tts2_utf8(const uint16_t *text, uint32_t len, char *out)
{
	char *o = out;
	for (uint32_t i = 0; i < len; i++) {
		uint32_t c = text[i];
		if (c >= 0xd800 && c <= 0xdbff && i + 1 < len && text[i + 1] >= 0xdc00 && text[i + 1] <= 0xdfff) {
			c = 0x10000 + ((c - 0xd800) << 10) + (text[i + 1] - 0xdc00u);
			i++;
		} else if (c >= 0xd800 && c <= 0xdfff && SPEECH_MUTATION != 11) {
			c = 0xfffd;     /* an unpaired surrogate (Ariel's own) */
		}
		o = put_utf8(o, c);
	}
	*o = 0;
	return (size_t)(o - out);
}

/* ------------------------------------- the resampler ------------------------------------- */

/* The filter (Ariel's own; the amendment asks for a polyphase windowed sinc whose length a test
 * sets). The prototype runs at 320 * 22050 Hz with its cutoff at 11025 Hz; a Kaiser window of beta
 * 10 aims at about 100 dB of stopband (Kaiser's beta = 0.1102 (A - 8.7) for A = 100 dB); with 24
 * taps per phase Kaiser's length estimate N - 1 = (A - 8) / (2.285 * 2 pi * df) gives a transition
 * of df = 0.279 of 22050 Hz, about 7950 Hz to 14100 Hz: speech below 7.9 kHz passes flat, and the
 * images of every tone up to 7.9 kHz (at 22050 - f and above) fall in the stopband.
 * system/test_tts2_engine.c measures it. */
#define TTS2_RS_TAPS (SPEECH_MUTATION == 4 ? 4u : 24u)
#define TTS2_RS_BETA 10.0

static float g_coef[TTS2_RS_UP][24];
static pthread_once_t g_coef_once = PTHREAD_ONCE_INIT;

static double bessel_i0(double x)
{
	double sum = 1, term = 1, q = x * x / 4;
	for (int k = 1; k < 200; k++) {
		term *= q / ((double)k * k);
		sum += term;
		if (term < sum * 1e-17)
			break;
	}
	return sum;
}

static void coef_init(void)
{
	const int taps = (int)TTS2_RS_TAPS, half = taps / 2;
	const double i0b = bessel_i0(TTS2_RS_BETA);
	for (unsigned p = 0; p < TTS2_RS_UP; p++) {
		double h[24], sum = 0;
		for (int k = 0; k < taps; k++) {
			/* the output at input time i + p / 320 takes input i - half + 1 + k */
			double tau = (double)p / TTS2_RS_UP + (half - 1) - k;
			double x = tau / half;
			double w = fabs(x) < 1 ? bessel_i0(TTS2_RS_BETA * sqrt(1 - x * x)) / i0b : 0;
			double s = tau == 0 ? 1 : sin(M_PI * tau) / (M_PI * tau);
			h[k] = s * w;
			sum += h[k];
		}
		for (int k = 0; k < taps; k++)
			g_coef[p][k] = (float)(h[k] / sum);
	}
}

unsigned tts2_resampler_taps(void) { return TTS2_RS_TAPS; }

void tts2_resampler_init(struct tts2_resampler *r)
{
	pthread_once(&g_coef_once, coef_init);
	memset(r, 0, sizeof *r);
}

/* every output whose filter has its last input; returns the count */
static size_t produce(struct tts2_resampler *r, float *out)
{
	const int64_t half = TTS2_RS_TAPS / 2;
	size_t n = 0;
	for (;;) {
		uint64_t pos = r->out * TTS2_RS_DOWN;
		int64_t i = (int64_t)(pos / TTS2_RS_UP);
		unsigned p = (unsigned)(pos % TTS2_RS_UP);
		if (i + half >= (int64_t)r->in)
			return n;
		float acc = 0;
		int64_t j = i - half + 1;
		for (unsigned k = 0; k < TTS2_RS_TAPS; k++)
			acc += r->hist[(uint64_t)(j + k) & (TTS2_RS_HIST - 1)] * g_coef[p][k];
		out[n++] = acc;
		r->out++;
	}
}

size_t tts2_resample(struct tts2_resampler *r, const float *in, size_t n, float *out)
{
	size_t w = 0;
	for (size_t k = 0; k < n; k++) {
		r->hist[r->in & (TTS2_RS_HIST - 1)] = in[k];
		r->in++;
		w += produce(r, out + w);
	}
	return w;
}

size_t tts2_resample_flush(struct tts2_resampler *r, float *out)
{
	const uint64_t real = r->in;
	size_t w = 0;
	while (r->out * TTS2_RS_DOWN < real * TTS2_RS_UP) {
		size_t k = produce(r, out + w);
		w += k;
		if (r->out * TTS2_RS_DOWN >= real * TTS2_RS_UP)
			break;
		if (!k) {
			r->hist[r->in & (TTS2_RS_HIST - 1)] = 0;
			r->in++;
		}
	}
	/* outputs past the real input (made while the zeros filled the filter) are not owed */
	uint64_t owed = (real * TTS2_RS_UP + TTS2_RS_DOWN - 1) / TTS2_RS_DOWN;
	if (r->out > owed) {
		w -= (size_t)(r->out - owed);
		r->out = owed;
	}
	return w;
}

/* ------------------------------------- one utterance ------------------------------------- */

#define WAV_HEADER   44
#define READ_CHUNK   4096           /* bytes read from the pipe at a time */

struct utterance {
	uint32_t token, utt, volume, units;
	const char *voice;
	pid_t pid;                      /* the child until reaped (0 then); under g_lock */
	int cancelled;                  /* under g_lock */
	int in_fd, out_fd;              /* the child's stdin (write end), stdout (read end) */
	char *text;                     /* UTF-8 */
	size_t text_len, text_sent;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct utterance *g_cur;     /* the utterance cancel would stop */
static int g_fr_ca_said;

static uint32_t le32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }
static uint16_t le16(const uint8_t *b) { return (uint16_t)(b[0] | b[1] << 8); }

/* the 44-byte header espeak-ng writes (src/espeak-ng.c:209-243): RIFF, WAVE, "fmt " of 16 bytes,
 * PCM 1, the channels, the rate, the byte rate, the block align, 16 bits, "data", a placeholder
 * size. Anything but mono S16 at 22050 Hz is a named stop: the reader resamples only that. */
static void check_header(const uint8_t *h)
{
	unsigned format = le16(h + 20), channels = le16(h + 22), bits = le16(h + 34);
	uint32_t rate = le32(h + 24);
	int chunks = !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4) && !memcmp(h + 12, "fmt ", 4) &&
		     le32(h + 16) == 16 && !memcmp(h + 36, "data", 4);
	if (SPEECH_MUTATION == 12)
		channels = 1, rate = TTS2_RS_IN_RATE;
	if (!chunks || format != 1 || channels != 1 || bits != 16 || rate != TTS2_RS_IN_RATE) {
		char why[300];
		snprintf(why, sizeof why, "sceTextToSpeech2Speak: espeak-ng wrote a WAV stream of format %u, %u "
			 "channel(s), %u Hz, %u bits%s: the engine takes only mono 16-bit PCM at 22050 Hz "
			 "(sdk/PROPOSAL-text-to-speech.md, amendment 1)\n", format, channels, rate, bits,
			 chunks ? "" : " with an unexpected RIFF layout");
		ariel_stop(why);
	}
}

static int is_cancelled(struct utterance *u)
{
	pthread_mutex_lock(&g_lock);
	int c = u->cancelled;
	pthread_mutex_unlock(&g_lock);
	return c;
}

/* waits for the child's end without reaping it, clears its pid under g_lock (a cancel can no longer
 * signal it), then reaps it; returns the wait status */
static int reap(struct utterance *u)
{
	pthread_mutex_lock(&g_lock);
	pid_t pid = u->pid;
	pthread_mutex_unlock(&g_lock);
	siginfo_t si;
	memset(&si, 0, sizeof si);
	while (waitid(P_PID, (id_t)pid, &si, WEXITED | WNOWAIT) < 0 && errno == EINTR)
		;
	pthread_mutex_lock(&g_lock);
	u->pid = 0;
	pthread_mutex_unlock(&g_lock);
	int st = 0;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	return st;
}

/* frames out of n mono samples at 48 kHz: both channels, the gain */
static void to_ring(struct utterance *u, int *alive, const float *mono, size_t n, float *stereo, float gain,
		    uint64_t *frames)
{
	for (size_t k = 0; k < n; k++)
		stereo[2 * k] = stereo[2 * k + 1] = mono[k] * gain;
	if (*alive && n && ariel_sysaudio_write(u->utt, stereo, (uint32_t)n) < 0)
		*alive = 0;             /* flushed: cancelled or replaced */
	*frames += n;
}

static void *reader(void *arg)
{
	struct utterance *u = arg;
	sigset_t pipe_set;
	sigemptyset(&pipe_set);
	sigaddset(&pipe_set, SIGPIPE);
	if (SPEECH_MUTATION != 15)
		pthread_sigmask(SIG_BLOCK, &pipe_set, NULL);

	const float gain = SPEECH_MUTATION == 10 ? 1.0f : (float)u->volume / 100.0f;
	uint8_t *buf = malloc(READ_CHUNK + 1);
	float *in = malloc(sizeof(float) * (READ_CHUNK / 2));
	float *mono = malloc(sizeof(float) * (3 * (READ_CHUNK / 2) + 3 * TTS2_RS_HIST));
	float *stereo = malloc(sizeof(float) * 2 * (3 * (READ_CHUNK / 2) + 3 * TTS2_RS_HIST));
	if (!buf || !in || !mono || !stereo)
		ariel_stop("sceTextToSpeech2Speak: out of memory for the speech reader\n");
	struct tts2_resampler rs;
	tts2_resampler_init(&rs);
	uint8_t header[WAV_HEADER];
	size_t have_header = 0, carry = 0;
	int alive = 1, eof = 0;
	uint64_t frames = 0;

	while (!eof) {
		struct pollfd pf[2] = { { u->out_fd, POLLIN, 0 }, { u->in_fd, POLLOUT, 0 } };
		int nfds = u->in_fd >= 0 ? 2 : 1;
		if (poll(pf, (nfds_t)nfds, -1) < 0) {
			if (errno == EINTR)
				continue;
			ariel_stop("sceTextToSpeech2Speak: poll on the speech engine's pipes failed\n");
		}
		if (nfds == 2 && pf[1].revents) {
			/* POLLOUT, or POLLERR when the child closed its stdin (with or without room in the
			 * pipe): the write tells which, EPIPE once no reader is left */
			ssize_t w = write(u->in_fd, u->text + u->text_sent, u->text_len - u->text_sent);
			if (w > 0)
				u->text_sent += (size_t)w;
			else if (w < 0 && errno != EAGAIN && errno != EINTR)
				u->text_sent = u->text_len;     /* EPIPE: the child is gone */
			if (u->text_sent == u->text_len) {
				close(u->in_fd);
				u->in_fd = -1;
			}
		}
		if (!pf[0].revents)
			continue;
		ssize_t r = read(u->out_fd, buf + carry, READ_CHUNK - carry);
		if (r < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			r = 0;
		}
		if (r == 0) {
			eof = 1;
			break;
		}
		size_t avail = carry + (size_t)r, at = 0;
		if (have_header < WAV_HEADER) {
			size_t k = WAV_HEADER - have_header < avail ? WAV_HEADER - have_header : avail;
			memcpy(header + have_header, buf, k);
			have_header += k;
			at = k;
			if (have_header == WAV_HEADER && !is_cancelled(u))
				check_header(header);
		}
		size_t samples = (avail - at) / 2;
		for (size_t k = 0; k < samples; k++)
			in[k] = (int16_t)le16(buf + at + 2 * k) / 32768.0f;
		size_t n = tts2_resample(&rs, in, samples, mono);
		to_ring(u, &alive, mono, n, stereo, gain, &frames);
		carry = (avail - at) & 1;
		if (carry)
			buf[0] = buf[avail - 1];
	}
	if (u->in_fd >= 0)
		close(u->in_fd);
	close(u->out_fd);
	u->in_fd = u->out_fd = -1;
	int st = reap(u);
	struct timespec zero = { 0, 0 };
	while (sigtimedwait(&pipe_set, NULL, &zero) > 0)    /* a SIGPIPE our write raised */
		;

	if (!is_cancelled(u) && alive) {
		if (have_header < WAV_HEADER || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
			char why[300];
			snprintf(why, sizeof why, "sceTextToSpeech2Speak: espeak-ng (voice %s) ended %s with %s %d: the "
				 "speech engine failed\n", u->voice, have_header < WAV_HEADER ? "before its WAV header" :
				 "its stream", WIFEXITED(st) ? "exit status" : "signal",
				 WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
			ariel_stop(why);
		}
		size_t n = tts2_resample_flush(&rs, mono);
		to_ring(u, &alive, mono, n, stereo, gain, &frames);
	}
	if (alive && !is_cancelled(u)) {
		ariel_sysaudio_end(u->utt);
		uint64_t underruns = 0;
		int drained = SPEECH_MUTATION == 3 ? 1 : ariel_sysaudio_wait_drained(u->utt, &underruns);
		if (drained) {
			printf("[tts2] utterance %u: %.2f s of speech (%llu frames at 48 kHz), %llu frames short "
			       "(ring underruns)\n", u->token, (double)frames / SYSAUDIO_RATE,
			       (unsigned long long)frames, (unsigned long long)underruns);
			ariel_tts2_speech_done(u->token);
		}
	}
	pthread_mutex_lock(&g_lock);
	if (g_cur == u)
		g_cur = NULL;
	pthread_mutex_unlock(&g_lock);
	free(u->text);
	free(u);
	free(buf);
	free(in);
	free(mono);
	free(stereo);
	return NULL;
}

/* ------------------------------------- the engine ------------------------------------- */

static void espeak_start(uint32_t token, uint32_t language, const uint16_t *text, uint32_t len, uint32_t volume,
			 int32_t rate)
{
	(void)rate;             /* 1 only (Speak's check): espeak-ng's default speed */
	const char *voice = ariel_tts2_voice(language);
	if (!voice)
		ariel_stop("sceTextToSpeech2Speak: a language code with no espeak-ng voice\n");
	uint32_t utt;
	if (!ariel_sysaudio_begin(&utt))
		ariel_stop("sceTextToSpeech2Speak: no audio port open: the system has no output for the speech\n");
	if (language == TTS2_FR_CA && !g_fr_ca_said) {
		g_fr_ca_said = 1;
		printf("[tts2] fr_CA (22): espeak-ng has no Canadian French voice: France's French (fr), the named "
		       "fallback\n");
	}
	struct utterance *u = calloc(1, sizeof *u);
	char *utf8 = malloc((size_t)len * 3 + 2);
	if (!u || !utf8)
		ariel_stop("sceTextToSpeech2Speak: out of memory for the text\n");
	u->text_len = ariel_tts2_utf8(text, len, utf8);
	/* espeak-ng 1.52.0's --stdin drops the last byte it reads (src/espeak-ng.c:765; main checked it
	 * on the image, 2026-12-01): the text always ends with a newline, so its last character is
	 * spoken */
	utf8[u->text_len++] = '\n';
	utf8[u->text_len] = 0;
	u->text = utf8;
	u->token = token;
	u->utt = utt;
	u->volume = volume;
	u->units = len;
	u->voice = voice;

	int in[2], out[2];
	if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC))
		ariel_stop("sceTextToSpeech2Speak: no pipe for the speech engine\n");
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t at;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, in[0], 0);
	posix_spawn_file_actions_adddup2(&fa, out[1], 1);
	posix_spawn_file_actions_addclosefrom_np(&fa, 3);
	posix_spawnattr_init(&at);
	sigset_t none, dflt;
	sigemptyset(&none);
	sigemptyset(&dflt);
	sigaddset(&dflt, SIGPIPE);
	posix_spawnattr_setsigmask(&at, &none);
	posix_spawnattr_setsigdefault(&at, &dflt);
	posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
	char *argv[] = { "espeak-ng", "--stdout", "--stdin", "-b", "1", "-a", "100", "-v", (char *)voice, NULL };
	pid_t pid;
	int err = posix_spawnp(&pid, "espeak-ng", &fa, &at, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	posix_spawnattr_destroy(&at);
	close(in[0]);
	close(out[1]);
	if (err) {
		char why[300];
		snprintf(why, sizeof why, "sceTextToSpeech2Speak: the speech engine espeak-ng could not be started "
			 "(%s): the system image must ship the espeak-ng program and its voices on PATH "
			 "(sdk/PROPOSAL-text-to-speech.md 1A)\n", strerror(err));
		ariel_stop(why);
	}
	fcntl(in[1], F_SETFL, fcntl(in[1], F_GETFL) | O_NONBLOCK);
	u->pid = pid;
	u->in_fd = in[1];
	u->out_fd = out[0];
	printf("[tts2] utterance %u: espeak-ng voice %s, %u UTF-16 units (%zu UTF-8 bytes), volume %u, pid %d\n",
	       token, voice, len, u->text_len, volume, (int)pid);

	pthread_mutex_lock(&g_lock);
	g_cur = u;
	pthread_mutex_unlock(&g_lock);
	pthread_t th;
	pthread_attr_t ta;
	pthread_attr_init(&ta);
	pthread_attr_setdetachstate(&ta, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&th, &ta, reader, u))
		ariel_stop("sceTextToSpeech2Speak: no host thread for the speech reader\n");
	pthread_attr_destroy(&ta);
}

static void espeak_cancel(void)
{
	pthread_mutex_lock(&g_lock);
	struct utterance *u = g_cur;
	if (u) {
		u->cancelled = 1;
		if (u->pid > 0 && SPEECH_MUTATION != 9)
			kill(u->pid, SIGKILL);
		g_cur = NULL;
		printf("[tts2] utterance %u cancelled\n", u->token);
	}
	pthread_mutex_unlock(&g_lock);
	ariel_sysaudio_flush();
}

const struct ariel_tts2_engine ariel_tts2_espeak = { "espeak-ng", espeak_start, espeak_cancel };
