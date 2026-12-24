// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceTextToSpeech2's step 2 (research/libSceTextToSpeech2-spec.md,
 * "Ariel's implementation (step 2)"): the system audio source (libs/system_audio.c), the resampler and
 * the espeak-ng engine (libs/tts2_espeak.c), and the hooks that mix the speech into what the title
 * hears (libs/audio_out2.c Push, libs/audio_out.c Output), through the real libraries and the SDK's
 * audio port on a fake ALSA device (ariel_audio_set_sys, as test_audio_out2.c). CPU only.
 *
 * No real espeak-ng is needed: this test is its own fake. It links itself into a temporary folder as
 * `espeak-ng`, first on PATH; run under that name it records its arguments, its pid and its stdin into
 * the folder and writes a WAV stream to stdout as FAKE_ESPEAK_MODE says (a 1 kHz sine, a slow stream
 * for the cancel, a stereo or 44100 Hz header, a header alone).
 *
 * Covered: the ring (the 50 ms start threshold, the underrun count, backpressure: the producer blocks
 * when full and resumes, the flush, the end of stream and the drain, a detach while speaking stops);
 * the resampler (a sine's level and every other component of the output, the images and aliases, at
 * 1 kHz and 7 kHz; the output count); the engine end to end: the arguments (each of the 17 voices,
 * -a 100, -b 1, --stdin, --stdout), the UTF-8 text (a surrogate pair, unpaired surrogates), start
 * returning before any WAV exists, the frames reaching the device through AudioOut2's Push and
 * libSceAudioOut's Output bit for bit against this test's own resampling with the gain, the done once
 * and only after the ring drained, the clock path without a device (AudioOut2's and a libSceAudioOut
 * main port's; the pad speaker, vibration, 44100 Hz and refused-size ports never take the speech), a
 * cancel killing and reaping the child with no done and no leaked descriptor or thread, a replace, a
 * child that closes its stdin early (EPIPE, no SIGPIPE; in a forked child), and the named stops (no
 * audio port, the port gone while speaking, a port that takes the SDK port while a clock port holds
 * the speech, a WAV other than mono S16 at 22050 Hz, a stream with no header, espeak-ng exiting
 * non-zero, espeak-ng missing from PATH), each in a forked child.
 *
 * Run by `make -C system check`, also against the libraries built with SPEECH_MUTATION 1..17, each of
 * which must fail here. Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ariel/audio.h>

#include "process.h"
#include "system_audio.h"
#include "text_to_speech2.h"
#include "tts2_espeak.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
uint64_t ariel_process_start_us(void) { return 0; }

static int g_bad, g_checks;
static volatile int g_armed, g_child;
static const char *g_want;                      /* the words the armed stop must name */
void ariel_stop(const char *why)
{
	if (g_child) {
		printf("[stop] %s", why);
		fflush(stdout);
		_exit(g_armed && (!g_want || strstr(why, g_want)) ? 7 : 8);
	}
	printf("[bad] an unexpected stop: %s", why);
	printf("[tts2e] %d checks, %d bad\n", g_checks, g_bad + 1);
	fflush(stdout);
	_exit(1);
}

/* every done the engine reports (-Wl,--wrap=ariel_tts2_speech_done) */
static volatile int g_dones;
void __real_ariel_tts2_speech_done(uint32_t token);
void __wrap_ariel_tts2_speech_done(uint32_t token)
{
	__atomic_add_fetch(&g_dones, 1, __ATOMIC_SEQ_CST);
	__real_ariel_tts2_speech_done(token);
}

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %lld (%#llx), want %lld\n", what, got, (unsigned long long)got, want);
	g_bad++;
	return 0;
}

static void sleep_ms(int ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
	while (nanosleep(&t, &t))
		;
}

/* ------------------------------------- the fake espeak-ng ------------------------------------- */

#define SINE_SAMPLES 11025u             /* 0.5 s at 22050 Hz -> exactly 24000 frames at 48 kHz */
static int16_t sine_sample(uint32_t n)
{
	return (int16_t)lrint(0.5 * 32767.0 * sin(2 * M_PI * 1000.0 * n / 22050.0));
}

static void put_all(int fd, const void *p, size_t n)
{
	const uint8_t *b = p;
	while (n) {
		ssize_t w = write(fd, b, n);
		if (w <= 0)
			_exit(5);
		b += w;
		n -= (size_t)w;
	}
}
static void wav_header(int fd, unsigned channels, uint32_t rate)
{
	uint8_t h[44];
	uint32_t v;
	memcpy(h, "RIFF", 4);
	v = 0x7ffff000u + 36;
	memcpy(h + 4, &v, 4);
	memcpy(h + 8, "WAVEfmt ", 8);
	v = 16;
	memcpy(h + 16, &v, 4);
	uint16_t s = 1;
	memcpy(h + 20, &s, 2);
	s = (uint16_t)channels;
	memcpy(h + 22, &s, 2);
	memcpy(h + 24, &rate, 4);
	v = rate * 2 * channels;
	memcpy(h + 28, &v, 4);
	s = (uint16_t)(2 * channels);
	memcpy(h + 32, &s, 2);
	s = 16;
	memcpy(h + 34, &s, 2);
	memcpy(h + 36, "data", 4);
	v = 0x7ffff000u;                /* espeak-ng's placeholder (src/espeak-ng.c:214) */
	memcpy(h + 40, &v, 4);
	put_all(fd, h, sizeof h);
}

static int fake_espeak(int argc, char **argv)
{
	const char *dir = getenv("FAKE_ESPEAK_DIR"), *mode = getenv("FAKE_ESPEAK_MODE");
	char path[PATH_MAX];
	if (!dir || !mode)
		return 2;
	snprintf(path, sizeof path, "%s/argv.txt", dir);
	FILE *f = fopen(path, "w");
	for (int i = 1; f && i < argc; i++)
		fprintf(f, "%s\n", argv[i]);
	if (f)
		fclose(f);
	snprintf(path, sizeof path, "%s/pid", dir);
	f = fopen(path, "w");
	if (f) {
		fprintf(f, "%d\n", (int)getpid());
		fclose(f);
	}
	if (!strcmp(mode, "closein")) {
		/* a few KB read, then stdin closed: room in the pipe and no reader, so the reader's next
		 * write (it has 200000 bytes to give) meets EPIPE and raises SIGPIPE */
		uint8_t b[4096];
		size_t got = 0;
		ssize_t r;
		while (got < sizeof b && (r = read(0, b + got, sizeof b - got)) > 0)
			got += (size_t)r;
		close(0);
	} else {
		snprintf(path, sizeof path, "%s/stdin.bin", dir);
		int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		uint8_t b[4096];
		ssize_t r;
		while ((r = read(0, b, sizeof b)) > 0)
			if (fd >= 0)
				put_all(fd, b, (size_t)r);
		if (fd >= 0)
			close(fd);
	}
	if (!strcmp(mode, "sine") || !strcmp(mode, "closein")) {
		snprintf(path, sizeof path, "%s/go", dir);
		for (int k = 0; k < 10000 && access(path, F_OK); k++)
			sleep_ms(1);
		wav_header(1, 1, 22050);
		static int16_t s[SINE_SAMPLES];
		for (uint32_t n = 0; n < SINE_SAMPLES; n++)
			s[n] = sine_sample(n);
		put_all(1, s, sizeof s);
	} else if (!strcmp(mode, "slow")) {     /* until killed: 441 samples every 10 ms, at most 20 s */
		wav_header(1, 1, 22050);
		int16_t s[441] = { 0 };
		for (int k = 0; k < 2000; k++) {
			put_all(1, s, sizeof s);
			sleep_ms(10);
		}
	} else if (!strcmp(mode, "stereo")) {
		wav_header(1, 2, 22050);
		int16_t s[200] = { 0 };
		put_all(1, s, sizeof s);
	} else if (!strcmp(mode, "rate44")) {
		wav_header(1, 1, 44100);
		int16_t s[200] = { 0 };
		put_all(1, s, sizeof s);
	} else if (!strcmp(mode, "header")) {
		wav_header(1, 1, 22050);
	} else if (!strcmp(mode, "exit3")) {    /* a header, some samples, a failure */
		wav_header(1, 1, 22050);
		int16_t s[200] = { 0 };
		put_all(1, s, sizeof s);
		return 3;
	}                                       /* "noheader": nothing written, exit 0 */
	return 0;
}

static char g_dir[256];
static void set_mode(const char *m) { setenv("FAKE_ESPEAK_MODE", m, 1); }
static char *slurp(const char *name, size_t *len)
{
	char path[PATH_MAX];
	snprintf(path, sizeof path, "%s/%s", g_dir, name);
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	char *b = calloc(1, 1 << 20);
	size_t n = fread(b, 1, (1 << 20) - 1, f);
	fclose(f);
	if (len)
		*len = n;
	return b;
}
static void unlink_in_dir(const char *name)
{
	char path[PATH_MAX];
	snprintf(path, sizeof path, "%s/%s", g_dir, name);
	unlink(path);
}
static void touch_go(void)
{
	char path[PATH_MAX];
	snprintf(path, sizeof path, "%s/go", g_dir);
	int fd = open(path, O_WRONLY | O_CREAT, 0644);
	if (fd >= 0)
		close(fd);
}
static int fake_pid(void)
{
	for (int k = 0; k < 2000; k++) {
		char *b = slurp("pid", NULL);
		int pid = b ? atoi(b) : 0;
		free(b);
		if (pid > 0)
			return pid;
		sleep_ms(1);
	}
	return 0;
}

/* ------------------------------------- the process's own counts ------------------------------------- */

static int count_dir(const char *path)
{
	DIR *d = opendir(path);
	int n = 0;
	if (!d)
		return -1;
	for (struct dirent *e; (e = readdir(d));)
		if (e->d_name[0] != '.')
			n++;
	closedir(d);
	return n;
}
static int fds(void) { return count_dir("/proc/self/fd"); }
static int threads(void) { return count_dir("/proc/self/task"); }
/* waits until both counts are back to what they were (the reader exited); 1 when they are */
static int settled(int fd0, int th0)
{
	for (int k = 0; k < 2000; k++) {
		if (fds() == fd0 && threads() == th0)
			return 1;
		sleep_ms(1);
	}
	printf("[info] fds %d (was %d), threads %d (was %d)\n", fds(), fd0, threads(), th0);
	return 0;
}
static int reaped(int pid)
{
	for (int k = 0; k < 2000; k++) {
		if (kill(pid, 0) < 0 && errno == ESRCH)
			return 1;
		sleep_ms(1);
	}
	return 0;
}

/* ------------------------------------- the fake device ------------------------------------- */

#define FAKE_FD 9
#define GRAIN 256u
#define CAP_FRAMES 40000u
static int16_t g_frames[CAP_FRAMES * 2];
static uint32_t g_nframes;
static int g_device_missing;
static int fake_open(void *ctx, const char *path, int flags) { return g_device_missing ? -ENOENT : FAKE_FD; }
static int fake_ioctl(void *ctx, int fd, unsigned long req, void *arg)
{
	if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
		struct snd_xferi *x = arg;
		uint32_t n = (uint32_t)x->frames;
		if (g_nframes + n <= CAP_FRAMES) {
			memcpy(&g_frames[2 * g_nframes], x->buf, (size_t)n * 4);
			g_nframes += n;
		}
		x->result = n;
	}
	return 0;
}
static int fake_blocking(void *ctx, int fd) { return 0; }
static int fake_close(void *ctx, int fd) { return 0; }
static const struct ariel_audio_sys fake_sys = { fake_open, fake_ioctl, fake_blocking, fake_close, NULL };

/* the SDK's float -> S16: clamp, * 32767, nearest (half up) (sdk/include/ariel/audio.h:40-44) */
static int16_t s16(float v)
{
	if (v > 1) v = 1;
	if (v < -1) v = -1;
	return (int16_t)floorf(v * 32767.0f + 0.5f);
}

/* ------------------------------------- the libraries ------------------------------------- */

struct ctx_param { uint32_t max_ports, max_object_ports, guarantee_object_ports, queue_depth, num_grains, flags, reserved[10]; };
int sceAudioOut2ContextResetParam(struct ctx_param *p);
int sceAudioOut2ContextCreate(const struct ctx_param *p, void *buffer, uint64_t size, uint64_t *handle);
int sceAudioOut2ContextDestroy(uint64_t handle);
int sceAudioOut2ContextPush(uint64_t handle, uint32_t blocking);
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, uint32_t len, uint32_t freq, uint32_t param);
int sceAudioOutOutput(int handle, const void *ptr);
int sceAudioOutClose(int handle);

int32_t sceTextToSpeech2Initialize(const void *param);
int sceTextToSpeech2Open(const void *parameter);
int sceTextToSpeech2Speak(const void *parameter);
int sceTextToSpeech2Cancel(void);
int sceTextToSpeech2GetSpeechStatus(int32_t *status);
int sceTextToSpeech2Close(void);
int sceTextToSpeech2Terminate(void);

/* AnyPS5 5e58891 core/libs/prx/libSceTextToSpeech2/include/Api.hpp:5-25 */
struct init_param { uint32_t version; int32_t thread_priority; uint64_t cpu_affinity; uint8_t reserved[48]; };
struct open_param { uint32_t language, voice_type; uint8_t reserved[56]; };
struct speak_param { const uint16_t *text; uint32_t length, mode, volume; int32_t speed; uint8_t reserved[40]; };

static uint64_t g_ctx;
static uint64_t ctx_create(void)
{
	struct ctx_param p;
	sceAudioOut2ContextResetParam(&p);
	uint64_t h = 0;
	sceAudioOut2ContextCreate(&p, NULL, 0, &h);
	return h;
}
static void tts_open(uint32_t language)
{
	struct init_param ip = { 0x02000000u, 0x26c, 0xc00, { 0 } };
	struct open_param op = { language, 1, { 0 } };
	sceTextToSpeech2Initialize(&ip);
	sceTextToSpeech2Open(&op);
}
static void tts_reopen(uint32_t language)
{
	struct open_param op = { language, 1, { 0 } };
	sceTextToSpeech2Close();
	sceTextToSpeech2Open(&op);
}
static uint16_t g_text[200000];
static int speak_units(const uint16_t *t, uint32_t n, uint32_t volume)
{
	struct speak_param p;
	memset(&p, 0, sizeof p);
	memcpy(g_text, t, n * 2);
	p.text = g_text;
	p.length = n;
	p.volume = volume;
	p.speed = 1;
	return sceTextToSpeech2Speak(&p);
}
static int speak(const char *s, uint32_t volume)
{
	uint16_t t[256];
	uint32_t n = 0;
	for (; s[n] && n < 256; n++)
		t[n] = (uint8_t)s[n];
	return speak_units(t, n, volume);
}
static int32_t status(void)
{
	int32_t s = 0x55;
	sceTextToSpeech2GetSpeechStatus(&s);
	return s;
}
static void stats(struct ariel_sysaudio_stats *s) { ariel_sysaudio_stats(s); }
static int wait_status0(int ms)
{
	for (int k = 0; k < ms; k++) {
		if (status() == 0)
			return 1;
		sleep_ms(1);
	}
	return 0;
}
/* the reader has written the whole utterance and marked its end */
static int wait_ended(void)
{
	struct ariel_sysaudio_stats s;
	for (int k = 0; k < 5000; k++) {
		stats(&s);
		if (s.ended || !s.active)
			return s.ended;
		sleep_ms(1);
	}
	return 0;
}

/* what the engine must hand the device for the 1 kHz sine at volume v: this test's own resampling of
 * the fake's samples, times v / 100, through the SDK's conversion */
static float g_ref[CAP_FRAMES];
static uint32_t g_nref;
static void reference(void)
{
	static float in[SINE_SAMPLES];
	for (uint32_t n = 0; n < SINE_SAMPLES; n++)
		in[n] = sine_sample(n) / 32768.0f;
	struct tts2_resampler r;
	tts2_resampler_init(&r);
	g_nref = (uint32_t)tts2_resample(&r, in, SINE_SAMPLES, g_ref);
	g_nref += (uint32_t)tts2_resample_flush(&r, g_ref + g_nref);
}
/* the device's frames from 'from' against the reference at volume v: the count of frames that differ
 * by more than one step, on either side */
static uint32_t mismatches(uint32_t from, uint32_t volume)
{
	const float gain = (float)volume / 100.0f;
	uint32_t bad = 0;
	for (uint32_t k = 0; k < g_nref; k++) {
		int16_t want = s16(0.0f + g_ref[k] * gain);
		int16_t l = g_frames[2 * (from + k)], r = g_frames[2 * (from + k) + 1];
		if (from + k >= g_nframes || abs(l - want) > 1 || abs(r - want) > 1)
			bad++;
	}
	return bad;
}

/* -------------------------------------- the named stops -------------------------------------- */

static void expect_stop(const char *what, const char *want, void (*body)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_child = 1;
		g_armed = 0;
		g_want = want;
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

static void s_ring_detach(void)
{
	uint32_t u;
	ariel_sysaudio_attach();
	ariel_sysaudio_begin(&u);
	ARM();
	ariel_sysaudio_detach("the test's consumer");
}
static void s_no_port(void) { tts_open(1); set_mode("header"); ARM(); speak("hello", 50); }
static void s_port_gone(void)
{
	uint64_t c = ctx_create();
	tts_open(1);
	set_mode("slow");
	speak("hello", 50);
	struct ariel_sysaudio_stats s;
	for (int k = 0; k < 2000; k++) {
		stats(&s);
		if (s.frames)
			break;
		sleep_ms(1);
	}
	ARM();
	sceAudioOut2ContextDestroy(c);
}
static void s_port_gone_ao(void)
{
	sceAudioOutInit();
	int h = sceAudioOutOpen(0, 0, 0, GRAIN, 48000, 4);
	tts_open(1);
	set_mode("slow");
	speak("hello", 50);
	sleep_ms(50);
	ARM();
	sceAudioOutClose(h);
}
static void s_bad_wav(const char *mode)
{
	ctx_create();
	tts_open(1);
	set_mode(mode);
	ARM();
	speak("hello", 50);
	sleep_ms(3000);         /* the reader's stop */
}
static void s_stereo(void) { s_bad_wav("stereo"); }
static void s_rate44(void) { s_bad_wav("rate44"); }
static void s_noheader(void) { s_bad_wav("noheader"); }
static void s_exit3(void) { s_bad_wav("exit3"); }
/* no device: a clock port holds the speech; the device back, a port takes the SDK port */
static void s_lost(void)
{
	sceAudioOutInit();
	g_device_missing = 1;
	sceAudioOutOpen(0, 0, 0, GRAIN, 48000, 4);
	g_device_missing = 0;
	ARM();
	sceAudioOutOpen(0, 0, 0, GRAIN, 48000, 4);
}
static void s_missing(void)
{
	ctx_create();
	tts_open(1);
	char empty[PATH_MAX];
	snprintf(empty, sizeof empty, "%s/empty", g_dir);
	mkdir(empty, 0755);
	setenv("PATH", empty, 1);
	set_mode("header");
	ARM();
	speak("hello", 50);
}

/* ------------------------------------- the ring ------------------------------------- */

static volatile int g_writer_done, g_writer_ret;
static uint32_t g_writer_utt, g_writer_n;
static float g_wbuf[(SYSAUDIO_RING_FRAMES + 2000) * 2];
static void *writer(void *a)
{
	g_writer_ret = ariel_sysaudio_write(g_writer_utt, g_wbuf, g_writer_n);
	__atomic_store_n(&g_writer_done, 1, __ATOMIC_SEQ_CST);
	return a;
}
static volatile int g_drained_done, g_drained_ret;
static uint32_t g_drain_utt;
static void *drain_waiter(void *a)
{
	g_drained_ret = ariel_sysaudio_wait_drained(g_drain_utt, NULL);
	__atomic_store_n(&g_drained_done, 1, __ATOMIC_SEQ_CST);
	return a;
}
static int wait_flag(volatile int *f, int ms)
{
	for (int k = 0; k < ms; k++) {
		if (__atomic_load_n(f, __ATOMIC_SEQ_CST))
			return 1;
		sleep_ms(1);
	}
	return 0;
}

static void test_ring(void)
{
	struct ariel_sysaudio_stats s;
	float block[2 * GRAIN];
	for (uint32_t k = 0; k < SYSAUDIO_RING_FRAMES + 2000; k++) {
		g_wbuf[2 * k] = (float)(k % 1000) / 1000.0f;
		g_wbuf[2 * k + 1] = -(float)(k % 1000) / 1000.0f;
	}
	uint32_t u0;
	expect("ring: begin with no consumer refuses", ariel_sysaudio_begin(&u0), 0);
	expect("ring: attach", ariel_sysaudio_attach(), 1);
	expect("ring: a second consumer is refused", ariel_sysaudio_attach(), 0);

	/* the start threshold: 2399 frames are not taken, 2400 are */
	uint32_t u;
	expect("ring: begin", ariel_sysaudio_begin(&u), 1);
	expect("ring: write 2399", ariel_sysaudio_write(u, g_wbuf, 2399), 2399);
	memset(block, 0, sizeof block);
	ariel_sysaudio_mix(block, GRAIN);
	stats(&s);
	expect("ring: below 50 ms nothing is taken", s.frames, 2399);
	expect("ring: ... the block untouched", block[0] == 0 && block[2 * GRAIN - 1] == 0, 1);
	expect("ring: ... no underrun before the start", s.underruns, 0);
	expect("ring: write 1", ariel_sysaudio_write(u, g_wbuf + 2 * 2399, 1), 1);
	block[0] = 0.5f;
	ariel_sysaudio_mix(block, GRAIN);
	stats(&s);
	expect("ring: 50 ms held, a grain taken", s.frames, 2400 - GRAIN);
	expect("ring: ... added into the block", block[0] == 0.5f + g_wbuf[0] && block[1] == g_wbuf[1] &&
	       block[2 * 255] == g_wbuf[2 * 255] && block[2 * 255 + 1] == g_wbuf[2 * 255 + 1], 1);

	/* underruns: frames short while playing, before the end */
	ariel_sysaudio_drop(2400 - GRAIN - 100);
	memset(block, 0, sizeof block);
	ariel_sysaudio_mix(block, GRAIN);
	stats(&s);
	expect("ring: a short block takes what there is", s.frames, 0);
	expect("ring: ... the frames short counted", s.underruns, GRAIN - 100);
	expect("ring: ... the 100 frames added", block[2 * 99] != 0 && block[2 * 100] == 0, 1);
	ariel_sysaudio_drop(GRAIN);
	stats(&s);
	expect("ring: an empty ring while playing: all short", s.underruns, 2 * GRAIN - 100);

	/* backpressure: the producer blocks on a full ring and resumes when the consumer takes */
	g_writer_utt = u;
	g_writer_n = SYSAUDIO_RING_FRAMES + 1000;
	g_writer_done = 0;
	pthread_t th;
	pthread_create(&th, NULL, writer, NULL);
	sleep_ms(50);
	stats(&s);
	expect("ring: full at 1 s", s.frames, SYSAUDIO_RING_FRAMES);
	expect("ring: ... the producer blocked", g_writer_done, 0);
	ariel_sysaudio_drop(2000);
	expect("ring: ... resumes once the consumer took", wait_flag(&g_writer_done, 1000), 1);
	pthread_join(th, NULL);
	expect("ring: ... wrote everything", g_writer_ret, (int)(SYSAUDIO_RING_FRAMES + 1000));
	stats(&s);
	expect("ring: ... held", s.frames, SYSAUDIO_RING_FRAMES - 1000);

	/* the flush releases a blocked producer, which learns it was cancelled */
	g_writer_n = 2000;
	g_writer_done = 0;
	pthread_create(&th, NULL, writer, NULL);
	sleep_ms(30);
	expect("ring: a second producer blocks", g_writer_done, 0);
	ariel_sysaudio_flush();
	expect("ring: flush releases it", wait_flag(&g_writer_done, 1000), 1);
	pthread_join(th, NULL);
	expect("ring: ... with -1", g_writer_ret, -1);
	stats(&s);
	expect("ring: ... empty", s.frames, 0);
	expect("ring: ... no utterance", s.active, 0);
	expect("ring: a write of the flushed utterance is refused", ariel_sysaudio_write(u, g_wbuf, 1), -1);

	/* the end of the stream and the drain: the waiter returns only when the ring is empty */
	expect("ring: begin", ariel_sysaudio_begin(&g_drain_utt), 1);
	ariel_sysaudio_write(g_drain_utt, g_wbuf, 3000);
	ariel_sysaudio_end(g_drain_utt);
	g_drained_done = 0;
	pthread_create(&th, NULL, drain_waiter, NULL);
	sleep_ms(30);
	expect("ring: the end with frames held: not drained", g_drained_done, 0);
	ariel_sysaudio_drop(2000);
	sleep_ms(20);
	expect("ring: ... 1000 frames left: not drained", g_drained_done, 0);
	ariel_sysaudio_drop(1000);
	expect("ring: ... drained", wait_flag(&g_drained_done, 1000), 1);
	pthread_join(th, NULL);
	expect("ring: ... the waiter learns it drained", g_drained_ret, 1);
	stats(&s);
	expect("ring: ... the utterance finished", s.active, 0);
	expect("ring: ... the end is no underrun", s.underruns, 0);
	expect("ring: a drained utterance's wait returns at once",
	       ariel_sysaudio_wait_drained(g_drain_utt, NULL), 1);

	/* an utterance shorter than 50 ms plays once it ended */
	expect("ring: begin", ariel_sysaudio_begin(&u), 1);
	ariel_sysaudio_write(u, g_wbuf, 100);
	memset(block, 0, sizeof block);
	ariel_sysaudio_mix(block, GRAIN);
	stats(&s);
	expect("ring: 100 frames, not ended: held", s.frames, 100);
	ariel_sysaudio_end(u);
	ariel_sysaudio_mix(block, GRAIN);
	stats(&s);
	expect("ring: ... ended: taken", s.frames, 0);
	expect("ring: ... finished", s.active, 0);
	expect("ring: ... no underrun", s.underruns, 0);
	expect("ring: ... added", block[2 * 99 + 1] == g_wbuf[2 * 99 + 1], 1);

	/* a flush while waiting for the drain: the waiter learns it was cancelled */
	expect("ring: begin", ariel_sysaudio_begin(&g_drain_utt), 1);
	ariel_sysaudio_write(g_drain_utt, g_wbuf, 3000);
	ariel_sysaudio_end(g_drain_utt);
	g_drained_done = 0;
	pthread_create(&th, NULL, drain_waiter, NULL);
	sleep_ms(20);
	ariel_sysaudio_flush();
	expect("ring: a flush ends the wait", wait_flag(&g_drained_done, 1000), 1);
	pthread_join(th, NULL);
	expect("ring: ... not drained", g_drained_ret, 0);

	/* the consumer goes away: idle is fine, speaking is a named stop */
	ariel_sysaudio_detach("the test's consumer");
	stats(&s);
	expect("ring: detached", s.attached, 0);
	expect("ring: begin with no consumer refuses", ariel_sysaudio_begin(&u), 0);
	expect_stop("ring: a detach while speaking stops", "went away while the system was speaking", s_ring_detach);
}

/* ------------------------------------- the resampler ------------------------------------- */

/* a 0.5 sine at f Hz through the resampler; over one second of output (48000 samples, an integer
 * number of periods of every integer frequency, so no window is needed), the sine's own level (dB
 * against 0.5) and the level of everything else in the output (images, aliases, rounding) against
 * the sine */
static void measure(double f, double *level_db, double *rest_db)
{
	const size_t nin = 3 * 22050;
	float *in = malloc(nin * sizeof(float)), *out = malloc((3 * nin + 300) * sizeof(float));
	for (size_t n = 0; n < nin; n++)
		in[n] = (float)(0.5 * sin(2 * M_PI * f * (double)n / 22050.0));
	struct tts2_resampler r;
	tts2_resampler_init(&r);
	size_t nout = tts2_resample(&r, in, nin, out);
	(void)nout;
	const size_t a = 48000, N = 48000;
	double c = 0, s = 0;
	for (size_t k = a; k < a + N; k++) {
		double w = 2 * M_PI * f * (double)k / 48000.0;
		c += out[k] * cos(w);
		s += out[k] * sin(w);
	}
	c *= 2.0 / N;
	s *= 2.0 / N;
	double amp = sqrt(c * c + s * s), e = 0;
	for (size_t k = a; k < a + N; k++) {
		double w = 2 * M_PI * f * (double)k / 48000.0;
		double d = out[k] - (c * cos(w) + s * sin(w));
		e += d * d;
	}
	*level_db = 20 * log10(amp / 0.5);
	*rest_db = 20 * log10(sqrt(e / N) / (amp / sqrt(2.0)));
	free(in);
	free(out);
}

static void test_resampler(void)
{
	double lv, rest;
	printf("[tts2e] resampler: %u taps per phase, 320 phases\n", tts2_resampler_taps());
	/* 1 kHz and 7 kHz are in the passband: their level within 0.01 dB (the Kaiser design's ripple is
	 * about 1e-5, 0.0001 dB), everything else at least 90 dB under them (the design aims at about
	 * 100 dB; the 10 dB of margin cover the float arithmetic, about -130 dB) */
	measure(1000, &lv, &rest);
	printf("[tts2e] resampler: 1 kHz: level %+.5f dB, everything else %.1f dB\n", lv, rest);
	expect("resampler: 1 kHz level within 0.01 dB", fabs(lv) <= 0.01, 1);
	expect("resampler: 1 kHz images and aliases 90 dB under", rest <= -90, 1);
	measure(7000, &lv, &rest);
	printf("[tts2e] resampler: 7 kHz: level %+.5f dB, everything else %.1f dB\n", lv, rest);
	expect("resampler: 7 kHz level within 0.01 dB", fabs(lv) <= 0.01, 1);
	expect("resampler: 7 kHz images (15050 Hz) 90 dB under", rest <= -90, 1);
	/* 10 kHz is in the transition band (about 7950-14100 Hz), by design: a windowed sinc's response is
	 * antisymmetric about its cutoff (11025 Hz), H(fc + d) = 1 - H(fc - d), so the tone at 10 kHz and
	 * its image at 12050 Hz split the gain: 0.867 (-1.24 dB) and 0.133, the image 16.3 dB under the
	 * tone. Judged at 15 dB under (1.3 dB of margin) and the tone within 0.2 dB of -1.24 dB */
	measure(10000, &lv, &rest);
	printf("[tts2e] resampler: 10 kHz (transition band): level %+.2f dB, everything else %.1f dB\n", lv, rest);
	expect("resampler: 10 kHz level -1.24 dB within 0.2 dB", fabs(lv + 1.24) <= 0.2, 1);
	expect("resampler: 10 kHz image (12050 Hz) 15 dB under", rest <= -15, 1);

	/* the count: every input sample's time span, ceil(n * 320 / 147) outputs */
	static float in[SINE_SAMPLES], out[CAP_FRAMES];
	struct tts2_resampler r;
	tts2_resampler_init(&r);
	size_t n = tts2_resample(&r, in, SINE_SAMPLES, out);
	n += tts2_resample_flush(&r, out + n);
	expect("resampler: 11025 samples -> 24000", (long long)n, 24000);
	tts2_resampler_init(&r);
	n = tts2_resample(&r, in, 1, out);
	n += tts2_resample_flush(&r, out + n);
	expect("resampler: 1 sample -> 3", (long long)n, 3);
	/* phase 0 of the filter passes the input sample unchanged: a unit impulse at sample 0 */
	in[0] = 1.0f;
	tts2_resampler_init(&r);
	n = tts2_resample(&r, in, 100, out);
	n += tts2_resample_flush(&r, out + n);
	expect("resampler: an impulse comes out at output 0, unchanged", out[0] == 1.0f, 1);
	in[0] = 0;
}

/* ------------------------------------- the engine ------------------------------------- */

static int push_until_done(uint64_t ctx, int max, int *status_bad)
{
	struct ariel_sysaudio_stats s;
	int pushes = 0;
	*status_bad = 0;
	while (pushes < max) {
		stats(&s);
		if (!s.active)
			break;
		if (status() != 1)
			(*status_bad)++;
		sceAudioOut2ContextPush(ctx, 1);
		pushes++;
	}
	return pushes;
}

static void test_engine(void)
{
	struct ariel_sysaudio_stats s;
	char *b;
	size_t len;
	reference();
	expect("reference: 24000 frames", g_nref, 24000);

	/* the voices of the amendment's table */
	expect("voice ja_JP", !strcmp(ariel_tts2_voice(0), "ja"), 1);
	expect("voice en_GB", !strcmp(ariel_tts2_voice(18), "en"), 1);
	expect("voice es_MX", !strcmp(ariel_tts2_voice(20), "es-419"), 1);
	expect("voice fr_CA: France's French", !strcmp(ariel_tts2_voice(22), "fr"), 1);
	expect("no voice for 10", ariel_tts2_voice(10) == NULL, 1);

	/* UTF-16 -> UTF-8: a pair, an unpaired high, an unpaired low, a high at the end */
	static const uint16_t t16[] = { 'H', 0xe9, 0x20ac, 0xd83d, 0xde00, 0xd800, 'z', 0xdc00, 0xd83d };
	static const char t8[] = "H\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\xef\xbf\xbdz\xef\xbf\xbd\xef\xbf\xbd";
	char u8[64];
	size_t n8 = ariel_tts2_utf8(t16, 9, u8);
	expect("UTF-8: the bytes", n8 == sizeof t8 - 1 && !memcmp(u8, t8, n8), 1);

	/* the device on, a context: the consumer */
	g_ctx = ctx_create();
	stats(&s);
	expect("AudioOut2 context attached", s.attached, 1);
	tts_open(1);
	int fd0 = fds(), th0 = threads();

	/* Speak returns before any WAV exists: the fake waits for "go" */
	set_mode("sine");
	unlink_in_dir("go");
	unlink_in_dir("pid");           /* the stops' children ran fakes too */
	int d0 = g_dones;
	expect("Speak", speak_units(t16, 9, 70), 0);
	expect("... speaking", status(), 1);
	sleep_ms(50);
	stats(&s);
	expect("... returned with no WAV read (the fake waits)", s.frames == 0 && !s.ended && s.active, 1);
	expect("... no done", g_dones, d0);
	touch_go();
	expect("... the stream ended", wait_ended(), 1);
	stats(&s);
	expect("... the whole utterance in the ring", s.frames, 24000);
	sleep_ms(20);
	expect("... ended but not drained: still speaking", status(), 1);
	expect("... ended but not drained: no done", g_dones, d0);
	b = slurp("argv.txt", NULL);
	expect("argv: --stdout --stdin -b 1 -a 100 -v en-us",
	       b && !strcmp(b, "--stdout\n--stdin\n-b\n1\n-a\n100\n-v\nen-us\n"), 1);
	free(b);
	b = slurp("stdin.bin", &len);
	expect("stdin: the text as UTF-8 (a pair, unpaired surrogates as U+FFFD), then a newline (1.52.0 drops the last byte)",
	       b && len == sizeof t8 && !memcmp(b, t8, len - 1) && b[len - 1] == '\n', 1);
	free(b);
	int pid = fake_pid();

	g_nframes = 0;
	int sbad;
	int pushes = push_until_done(g_ctx, 200, &sbad);
	expect("AudioOut2: 94 pushes play 24000 frames", pushes, 94);
	expect("AudioOut2: speaking while the ring held frames", sbad, 0);
	expect("AudioOut2: the frames on the device are the resampled sine at 70 / 100", mismatches(0, 70), 0);
	expect("AudioOut2: ... silence after them", g_frames[2 * 24000] == 0 && g_frames[2 * (94 * GRAIN) - 1] == 0, 1);
	expect("... done after the drain", wait_status0(2000), 1);
	expect("... exactly one done", g_dones, d0 + 1);
	stats(&s);
	expect("... no underrun", s.underruns, 0);
	expect("... the child reaped", reaped(pid), 1);
	expect("... no descriptor or thread left", settled(fd0, th0), 1);
	sleep_ms(30);
	expect("... still one done", g_dones, d0 + 1);

	/* the 17 voices: each language's -v (the fake writes a header alone) */
	static const uint32_t codes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 13, 16, 17, 18, 19, 20, 22 };
	static const char *voices[] = { "ja", "en-us", "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "sv",
					"pl", "pt-br", "en", "tr", "es-419", "fr" };
	set_mode("header");
	for (unsigned i = 0; i < 17; i++) {
		char w[96], want[128];
		tts_reopen(codes[i]);
		unlink_in_dir("argv.txt");
		d0 = g_dones;
		speak("x", 50);
		snprintf(w, sizeof w, "language %u: an empty stream ends with one done", codes[i]);
		expect(w, wait_status0(3000) && g_dones == d0 + 1, 1);
		b = slurp("argv.txt", NULL);
		snprintf(want, sizeof want, "--stdout\n--stdin\n-b\n1\n-a\n100\n-v\n%s\n", voices[i]);
		snprintf(w, sizeof w, "language %u: -v %s", codes[i], voices[i]);
		expect(w, b && !strcmp(b, want), 1);
		free(b);
	}
	tts_reopen(1);

	/* a cancel mid-utterance: the child killed and reaped, no done, nothing left */
	expect("idle before the cancel", settled(fd0, th0), 1);
	set_mode("slow");
	unlink_in_dir("pid");
	d0 = g_dones;
	speak("a long text", 50);
	pid = fake_pid();
	for (int k = 0; k < 2000; k++) {
		stats(&s);
		if (s.frames)
			break;
		sleep_ms(1);
	}
	expect("cancel: the speech is in the ring", s.frames > 0, 1);
	expect("Cancel", sceTextToSpeech2Cancel(), 0);
	expect("... status 0", status(), 0);
	stats(&s);
	expect("... the ring flushed", s.frames == 0 && !s.active, 1);
	expect("... the child killed and reaped (no zombie)", reaped(pid), 1);
	expect("... no descriptor or thread left", settled(fd0, th0), 1);
	sleep_ms(30);
	expect("... no done", g_dones, d0);

	/* a Speak while speaking replaces the utterance: the first child killed, one done for the second */
	unlink_in_dir("pid");
	speak("first", 50);
	pid = fake_pid();
	set_mode("sine");
	touch_go();
	d0 = g_dones;
	speak("second", 100);
	expect("replace: the first child killed and reaped", reaped(pid), 1);
	expect("replace: the second's stream ended", wait_ended(), 1);
	g_nframes = 0;
	pushes = push_until_done(g_ctx, 200, &sbad);
	expect("replace: the second plays, at 100 / 100", mismatches(0, 100), 0);
	expect("replace: one done", wait_status0(2000) && g_dones == d0 + 1, 1);
	expect("replace: nothing left", settled(fd0, th0), 1);

	/* an espeak-ng that reads 4 KB and closes its stdin while the reader still has 200000 bytes to
	 * write: EPIPE, not a SIGPIPE that would end the title; the speech still plays. In a forked
	 * child, so a SIGPIPE that kills the process is judged here, as a [bad] line */
	set_mode("closein");
	static uint16_t big[200000];
	for (unsigned k = 0; k < 200000; k++)
		big[k] = 'a';
	fflush(stdout);
	pid_t cp = fork();
	if (cp == 0) {
		int dc = g_dones;
		speak_units(big, 200000, 100);
		if (!wait_ended())
			_exit(3);
		push_until_done(g_ctx, 200, &sbad);
		_exit(wait_status0(2000) && g_dones == dc + 1 ? 0 : 4);
	}
	int cst = 0;
	waitpid(cp, &cst, 0);
	if (WIFSIGNALED(cst))
		printf("[info] closed stdin: the child was killed by signal %d\n", WTERMSIG(cst));
	expect("closed stdin: the child ends normally, the speech done (no SIGPIPE)",
	       WIFEXITED(cst) ? WEXITSTATUS(cst) : 128 + WTERMSIG(cst), 0);

	/* no device: the clock path takes and drops the frames, the speech ends on the title's clock */
	expect("ContextDestroy, idle", sceAudioOut2ContextDestroy(g_ctx), 0);
	g_device_missing = 1;
	g_ctx = ctx_create();
	g_device_missing = 0;
	stats(&s);
	expect("clock: the context with no device attached", s.attached, 1);
	set_mode("sine");
	d0 = g_dones;
	speak("clock", 50);
	expect("clock: the stream ended", wait_ended(), 1);
	pushes = push_until_done(g_ctx, 200, &sbad);
	expect("clock: 94 grains of the clock take it", pushes, 94);
	expect("clock: one done", wait_status0(2000) && g_dones == d0 + 1, 1);
	expect("ContextDestroy", sceAudioOut2ContextDestroy(g_ctx), 0);
	expect("clock: nothing left", settled(fd0, th0), 1);

	/* libSceAudioOut with no device: the pad speaker, the vibration and a 44100 Hz main port never
	 * take the speech; the first 48 kHz main-mix port, paced on the clock, takes it and drops it on
	 * the clock, and the done arrives */
	expect("AudioOut Init", sceAudioOutInit(), 0);
	g_device_missing = 1;
	int pad = sceAudioOutOpen(0, 4, 0, GRAIN, 48000, 0);
	int vib = sceAudioOutOpen(0, 10, 0, GRAIN, 48000, 1);
	int k44 = sceAudioOutOpen(0, 0, 0, GRAIN, 44100, 4);
	stats(&s);
	expect("AudioOut clock: pad speaker, vibration, 44100 Hz ports: none attached",
	       pad > 0 && vib > 0 && k44 > 0 && !s.attached, 1);
	int hc = sceAudioOutOpen(0, 0, 0, GRAIN, 48000, 4);
	g_device_missing = 0;
	stats(&s);
	expect("AudioOut clock: the 48 kHz main port attached", hc > 0 && s.attached, 1);
	set_mode("sine");
	d0 = g_dones;
	speak("audio out clock", 50);
	expect("AudioOut clock: the stream ended", wait_ended(), 1);
	static float zero[2 * GRAIN];
	int outs = 0;
	for (; outs < 200; outs++) {
		stats(&s);
		if (!s.active)
			break;
		sceAudioOutOutput(hc, zero);
	}
	expect("AudioOut clock: 94 blocks of the clock take it", outs, 94);
	expect("AudioOut clock: one done", wait_status0(2000) && g_dones == d0 + 1, 1);
	sceAudioOutClose(hc);
	sceAudioOutClose(k44);
	sceAudioOutClose(vib);
	sceAudioOutClose(pad);
	/* with a device, a main port the SDK refuses for its size (100 frames, not a multiple of 16) is
	 * paced on the clock but does not take the speech: a device exists */
	int odd = sceAudioOutOpen(0, 0, 0, 100, 48000, 4);
	stats(&s);
	expect("AudioOut: a refused size with a device: not attached", odd > 0 && !s.attached, 1);
	sceAudioOutClose(odd);
	expect("AudioOut clock: nothing left", settled(fd0, th0), 1);

	/* libSceAudioOut: the main port that takes the SDK port is the consumer; a null block carries
	 * no speech */
	int h = sceAudioOutOpen(0, 0, 0, GRAIN, 48000, 4);
	expect("AudioOut Open, the SDK port", h > 0, 1);
	stats(&s);
	expect("AudioOut: attached", s.attached, 1);
	set_mode("sine");
	d0 = g_dones;
	speak("audio out", 100);
	expect("AudioOut: the stream ended", wait_ended(), 1);
	sceAudioOutOutput(h, NULL);
	stats(&s);
	expect("AudioOut: a null block takes nothing", s.frames, 24000);
	g_nframes = 0;
	outs = 0;
	for (; outs < 200; outs++) {
		stats(&s);
		if (!s.active)
			break;
		sceAudioOutOutput(h, zero);
	}
	expect("AudioOut: 94 blocks play it", outs, 94);
	expect("AudioOut: the frames on the device are the resampled sine at 100 / 100", mismatches(0, 100), 0);
	expect("AudioOut: one done", wait_status0(2000) && g_dones == d0 + 1, 1);
	expect("AudioOut Close, idle", sceAudioOutClose(h), 0);
	stats(&s);
	expect("AudioOut: detached", s.attached, 0);
	expect("AudioOut: nothing left", settled(fd0, th0), 1);
	sceTextToSpeech2Terminate();
}

int main(int argc, char **argv)
{
	const char *base = strrchr(argv[0], '/');
	if (!strcmp(base ? base + 1 : argv[0], "espeak-ng"))
		return fake_espeak(argc, argv);
	/* SIGPIPE at its default, whatever the caller left: an ignore inherited through exec would let
	 * mutant 15 (SIGPIPE not blocked in the reader) pass */
	signal(SIGPIPE, SIG_DFL);

	ariel_audio_set_sys(&fake_sys);
	setenv("ARIEL_AUDIO_DEVICE", "0,3", 1);
	snprintf(g_dir, sizeof g_dir, "%s", "/tmp/ariel_tts2e.XXXXXX");
	if (!mkdtemp(g_dir)) {
		printf("[bad] no temporary folder\n");
		return 1;
	}
	char self[PATH_MAX], link[PATH_MAX + 16], path[2 * PATH_MAX];
	ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
	self[sl > 0 ? sl : 0] = 0;
	snprintf(link, sizeof link, "%s/espeak-ng", g_dir);
	if (symlink(self, link)) {
		printf("[bad] no fake espeak-ng\n");
		return 1;
	}
	const char *old = getenv("PATH");
	snprintf(path, sizeof path, "%s:%s", g_dir, old ? old : "/usr/bin:/bin");
	setenv("PATH", path, 1);
	setenv("FAKE_ESPEAK_DIR", g_dir, 1);
	ariel_tts2_set_engine(NULL);

	test_ring();
	test_resampler();

	/* the named stops, while nothing runs (each child starts from this state) */
	expect_stop("Speak with no audio port open", "no audio port open", s_no_port);
	expect_stop("the AudioOut2 context destroyed while speaking", "went away while the system was speaking",
		    s_port_gone);
	expect_stop("the libSceAudioOut port closed while speaking", "went away while the system was speaking",
		    s_port_gone_ao);
	expect_stop("a stereo WAV", "takes only mono 16-bit PCM at 22050 Hz", s_stereo);
	expect_stop("a 44100 Hz WAV", "takes only mono 16-bit PCM at 22050 Hz", s_rate44);
	expect_stop("espeak-ng missing from PATH", "espeak-ng could not be started", s_missing);
	expect_stop("a stream with no WAV header", "ended before its WAV header", s_noheader);
	expect_stop("espeak-ng exiting with status 3", "with exit status 3", s_exit3);
	expect_stop("a port takes the SDK port while a clock port holds the speech", "would never be heard",
		    s_lost);

	test_engine();

	static const char *files[] = { "argv.txt", "stdin.bin", "pid", "go", "espeak-ng" };
	for (unsigned i = 0; i < sizeof files / sizeof *files; i++)
		unlink_in_dir(files[i]);
	snprintf(path, sizeof path, "%s/empty", g_dir);
	rmdir(path);
	rmdir(g_dir);
	printf("[tts2e] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
