/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-audio.md step 1 (CPU, no device): the audio out port against a fake
 * PCM device that records every call and plays the kernel's state rules
 * (sound/core/pcm_native.c, pcm_lib.c): the O_NONBLOCK flag of the substream is taken at open
 * and refreshed from the file at PREPARE; a stream in XRUN refuses writes with -EPIPE until
 * PREPARE; it starts when start_threshold frames are queued.
 *
 * Expected values are written by hand from the rules in ariel/audio.h, not computed by the
 * code under test. Each control plants a defect the checks must see:
 *   lr-swap          left and right swapped in the device frames
 *   no-clamp         float 1.5 converted without clamping (wraps to a negative sample)
 *   open-interval    a HW_PARAMS request with the period size left open
 *   xrun-no-prepare  an underrun followed by a write without PREPARE
 *   nonblocking      the library with O_NONBLOCK never cleared: the writes do not block
 *   kernel-chose     the device replying with another rate: the open must fail
 * Exit 0 = all checks right and every control seen; 3 = a check or a control failed.
 */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ariel/audio.h"
#include "launcher/sound.h"

static int fails;

#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* ---- The fake device ---- */

#define FAKE_FD     7
#define LOG_MAX     256
#define FRAMES_MAX  (1u << 16)

enum fake_state { F_CLOSED, F_OPEN, F_SETUP, F_PREPARED, F_RUNNING, F_XRUN };

static struct fake {
	enum fake_state state;
	bool     busy;
	bool     file_nonblock, sub_nonblock;
	char     path[64];
	unsigned long log[LOG_MAX];
	unsigned nlog;
	struct snd_pcm_hw_params hw_req;
	struct snd_pcm_sw_params sw;
	int16_t  frames[2 * FRAMES_MAX];
	uint32_t nframes;
	uint32_t queued;              /* since the last PREPARE */
	unsigned writes;
	unsigned xrun_at_write;       /* 1-based write index that hits an underrun; 0 = never */
	unsigned partial_at_write;    /* that write takes half the frames */
	unsigned nonblock_writes;     /* writes on a non-blocking substream */
	unsigned bad_state_writes;    /* writes accepted outside PREPARED / RUNNING */
	bool     reply_rate_44100;    /* the "kernel-chose" control */
	unsigned drains, closes;
} f;

#define LOG_BLOCKING 0xb10cu      /* pseudo request: set_blocking */
#define LOG_CLOSE    0xc105eu

static void fake_reset(void)
{
	memset(&f, 0, sizeof(f));
}

static void logit(unsigned long r)
{
	if (f.nlog < LOG_MAX)
		f.log[f.nlog++] = r;
}

static int fake_open(void *ctx, const char *path, int flags)
{
	if (f.busy)
		return -EBUSY;
	snprintf(f.path, sizeof(f.path), "%s", path);
	f.state = F_OPEN;
	f.file_nonblock = f.sub_nonblock = (flags & O_NONBLOCK) != 0;
	return FAKE_FD;
}

static int fake_ioctl(void *ctx, int fd, unsigned long req, void *arg)
{
	logit(req);
	if (fd != FAKE_FD || f.state == F_CLOSED)
		return -EBADF;
	if (req == SNDRV_PCM_IOCTL_HW_PARAMS) {
		struct snd_pcm_hw_params *p = arg;
		f.hw_req = *p;
		if (f.reply_rate_44100) {
			struct snd_interval *r = &p->intervals[SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
			r->min = r->max = 44100;
		}
		f.state = F_SETUP;
		return 0;
	}
	if (req == SNDRV_PCM_IOCTL_SW_PARAMS) {
		struct snd_pcm_sw_params *s = arg;
		if (f.state == F_OPEN)
			return -EBADFD;
		if (s->avail_min == 0)
			return -EINVAL;
		f.sw = *s;
		return 0;
	}
	if (req == SNDRV_PCM_IOCTL_PREPARE) {
		if (f.state == F_OPEN)
			return -EBADFD;
		f.sub_nonblock = f.file_nonblock;      /* snd_pcm_prepare(substream, file) */
		f.state = F_PREPARED;
		f.queued = 0;
		return 0;
	}
	if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
		struct snd_xferi *x = arg;
		f.writes++;
		if (f.sub_nonblock)
			f.nonblock_writes++;
		if (f.state == F_XRUN)
			return -EPIPE;
		if (f.state != F_PREPARED && f.state != F_RUNNING) {
			f.bad_state_writes++;
			return -EBADFD;
		}
		if (f.writes == f.xrun_at_write) {
			f.state = F_XRUN;
			return -EPIPE;
		}
		uint32_t n = (uint32_t)x->frames;
		if (f.writes == f.partial_at_write)
			n /= 2;
		if (f.nframes + n > FRAMES_MAX)
			return -ENOSPC;
		memcpy(&f.frames[2 * f.nframes], x->buf, (size_t)n * 4);
		f.nframes += n;
		f.queued += n;
		if (f.state == F_PREPARED && f.queued >= f.sw.start_threshold)
			f.state = F_RUNNING;
		x->result = n;
		return 0;
	}
	if (req == SNDRV_PCM_IOCTL_DRAIN) {
		f.drains++;
		f.state = F_SETUP;
		return 0;
	}
	return -ENOTTY;
}

static int fake_set_blocking(void *ctx, int fd)
{
	logit(LOG_BLOCKING);
	f.file_nonblock = false;
	return 0;
}

static int fake_set_blocking_broken(void *ctx, int fd)
{
	logit(LOG_BLOCKING);       /* the "nonblocking" control: the flag is never cleared */
	return 0;
}

static int fake_close(void *ctx, int fd)
{
	logit(LOG_CLOSE);
	f.closes++;
	f.state = F_CLOSED;
	return 0;
}

static const struct ariel_audio_sys fake_sys = {
	fake_open, fake_ioctl, fake_set_blocking, fake_close, NULL,
};

/* ---- Checks, written so the controls can feed them a defect ---- */

/* Device frames equal to the expected ones, frame by frame. */
static bool frames_equal(const int16_t *got, const int16_t *want, unsigned n, const char *what)
{
	for (unsigned i = 0; i < 2 * n; i++)
		if (got[i] != want[i]) {
			printf("  %s: sample %u (%s) = %d, expected %d\n", what, i / 2,
			       (i & 1) ? "R" : "L", got[i], want[i]);
			return false;
		}
	return true;
}

/* After the write that hit -EPIPE, the next call must be PREPARE, then the writes resume. */
static bool xrun_recovered(const unsigned long *log, unsigned n)
{
	unsigned writes = 0;
	for (unsigned i = 0; i < n; i++) {
		if (log[i] != SNDRV_PCM_IOCTL_WRITEI_FRAMES)
			continue;
		if (++writes == f.xrun_at_write)
			return i + 1 < n && log[i + 1] == SNDRV_PCM_IOCTL_PREPARE;
	}
	return false;
}

static unsigned count_log(unsigned long r)
{
	unsigned c = 0;
	for (unsigned i = 0; i < f.nlog; i++)
		c += f.log[i] == r;
	return c;
}

/* ---- The test ---- */

static const struct snd_interval *iv(const struct snd_pcm_hw_params *p, int k)
{
	return &p->intervals[k - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void test_errors(void)
{
	printf("== errors before and at open\n");
	CHECK(ariel_audio_out_open(0, 0, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_NOT_OPENED,
	      "open before init must be NOT_OPENED");
	CHECK(ariel_audio_out_init() == 0, "init");
	CHECK(ariel_audio_out_open(1, 0, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_PORT_TYPE, "type 1");
	CHECK(ariel_audio_out_open(0, 1, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_PORT, "index 1");
	CHECK(ariel_audio_out_open(0, 0, 100, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_SIZE, "len 100");
	CHECK(ariel_audio_out_open(0, 0, 8, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_SIZE, "len 8");
	CHECK(ariel_audio_out_open(0, 0, 524304, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_SIZE, "len 524304");
	CHECK(ariel_audio_out_open(0, 0, 256, 44100, 1) == ARIEL_AUDIO_OUT_ERROR_INVALID_SAMPLE_FREQ, "44100 Hz");
	for (uint32_t fmt = 2; fmt <= 8; fmt++)
		if (fmt != 3 && fmt != 4)
			CHECK(ariel_audio_out_open(0, 0, 256, 48000, fmt) == ARIEL_AUDIO_OUT_ERROR_INVALID_FORMAT,
			      "format %u must be refused", fmt);
	CHECK(f.nlog == 0 && f.state == F_CLOSED, "a refused open must not touch the device");
	CHECK(ariel_audio_out_output(1, NULL) == ARIEL_AUDIO_OUT_ERROR_INVALID_PORT, "output, no port");
}

static void test_open(void)
{
	printf("== open: device path, HW_PARAMS, SW_PARAMS, blocking, PREPARE\n");
	fake_reset();
	setenv("ARIEL_AUDIO_DEVICE", "0,3", 1);
	unsetenv("ARIEL_AUDIO_PERIODS");
	int32_t h = ariel_audio_out_open(0, 0, 256, 48000, ARIEL_AUDIO_OUT_FORMAT_S16_STEREO);
	CHECK(h == 1, "open returns handle 1 (got %d)", h);
	CHECK(strcmp(f.path, "/dev/snd/pcmC0D3p") == 0, "path %s", f.path);

	/* The request, against the uapi constants by hand: RW_INTERLEAVED = 3, S16_LE = 2. */
	const struct snd_pcm_hw_params *q = &f.hw_req;
	CHECK(q->masks[SNDRV_PCM_HW_PARAM_ACCESS].bits[0] == (1u << 3), "access mask %#x", q->masks[0].bits[0]);
	CHECK(q->masks[SNDRV_PCM_HW_PARAM_FORMAT].bits[0] == (1u << 2), "format mask %#x", q->masks[1].bits[0]);
	for (unsigned w = 1; w < 8; w++)
		CHECK(q->masks[0].bits[w] == 0 && q->masks[1].bits[w] == 0, "mask word %u", w);
	CHECK(q->masks[SNDRV_PCM_HW_PARAM_SUBFORMAT].bits[0] == 0xffffffffu, "subformat left free");
	struct { int k; unsigned v; const char *n; } pin[] = {
		{ SNDRV_PCM_HW_PARAM_CHANNELS, 2, "channels" }, { SNDRV_PCM_HW_PARAM_RATE, 48000, "rate" },
		{ SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 256, "period_size" }, { SNDRV_PCM_HW_PARAM_PERIODS, 4, "periods" },
	};
	for (unsigned i = 0; i < 4; i++) {
		const struct snd_interval *x = iv(q, pin[i].k);
		CHECK(x->min == pin[i].v && x->max == pin[i].v && x->integer && !x->openmin && !x->openmax && !x->empty,
		      "%s [%u, %u]", pin[i].n, x->min, x->max);
	}
	const struct snd_interval *bs = iv(q, SNDRV_PCM_HW_PARAM_BUFFER_SIZE);
	CHECK(bs->min == 0 && bs->max == UINT_MAX, "buffer size left for the kernel to derive");
	CHECK(ariel_audio_hw_params_pinned(q, 256, 4, NULL), "pinned check on the request");

	CHECK(f.sw.avail_min == 256 && f.sw.start_threshold == 1024 && f.sw.stop_threshold == 1024 &&
	      f.sw.silence_size == 0 && f.sw.silence_threshold == 0 && f.sw.proto == SNDRV_PCM_VERSION,
	      "sw_params avail %lu start %lu stop %lu", (unsigned long)f.sw.avail_min,
	      (unsigned long)f.sw.start_threshold, (unsigned long)f.sw.stop_threshold);

	unsigned long order[] = { SNDRV_PCM_IOCTL_HW_PARAMS, SNDRV_PCM_IOCTL_SW_PARAMS, LOG_BLOCKING,
	                          SNDRV_PCM_IOCTL_PREPARE };
	CHECK(f.nlog == 4 && memcmp(f.log, order, sizeof(order)) == 0, "open order (%u calls)", f.nlog);
	CHECK(f.state == F_PREPARED && !f.sub_nonblock, "prepared and blocking after open");

	CHECK(ariel_audio_out_open(0, 0, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_PORT_FULL, "second port");

	struct ariel_audio_out_port_state st;
	CHECK(ariel_audio_out_get_port_state(h, &st) == 0 && st.output == 1 && st.channel == 2 &&
	      st.volume == 127 && st.periods == 4 && st.underruns == 0 && st.frames == 0, "port state at open");
	CHECK(ariel_audio_out_close(h) == 0, "close");
	CHECK(f.drains == 1 && f.closes == 1 && f.log[f.nlog - 2] == SNDRV_PCM_IOCTL_DRAIN &&
	      f.log[f.nlog - 1] == LOG_CLOSE, "close = DRAIN then close");
	CHECK(ariel_audio_out_output(h, NULL) == ARIEL_AUDIO_OUT_ERROR_INVALID_PORT, "closed port");
}

static void test_layout(void)
{
	printf("== port state layout (the PS5's offsets, Kyty AudioOutPortState)\n");
	CHECK(offsetof(struct ariel_audio_out_port_state, output) == 0 &&
	      offsetof(struct ariel_audio_out_port_state, channel) == 2 &&
	      offsetof(struct ariel_audio_out_port_state, volume) == 4 &&
	      offsetof(struct ariel_audio_out_port_state, reroute_counter) == 6 &&
	      offsetof(struct ariel_audio_out_port_state, flag) == 8 &&
	      offsetof(struct ariel_audio_out_port_state, reserved2) == 16 &&
	      offsetof(struct ariel_audio_out_port_state, underruns) == 32, "offsets");
}

/* Expected device frames by hand. */
static void test_convert(void)
{
	printf("== conversion and volume\n");
	const int32_t unity[2] = { 32768, 32768 }, half[2] = { 16384, 16384 }, lr[2] = { 32768, 0 };
	int16_t out[16];

	const int16_t st[8] = { 1000, -1000, 32767, -32768, 1, -1, 1001, -1001 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_S16_STEREO, st, 4, unity, out);
	CHECK(frames_equal(out, st, 4, "s16 stereo unity"), "s16 stereo at unity is exact");
	const int16_t st_half[8] = { 500, -500, 16384, -16384, 1, 0, 501, -500 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_S16_STEREO, st, 4, half, out);
	CHECK(frames_equal(out, st_half, 4, "s16 stereo half"), "s16 at 16384 halves, half up");
	const int16_t st_lr[8] = { 1000, 0, 32767, 0, 1, 0, 1001, 0 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_S16_STEREO, st, 4, lr, out);
	CHECK(frames_equal(out, st_lr, 4, "s16 right muted"), "per-channel volume");

	const int16_t mono[3] = { 1234, -32768, 7 };
	const int16_t mono_dev[6] = { 1234, 1234, -32768, -32768, 7, 7 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_S16_MONO, mono, 3, unity, out);
	CHECK(frames_equal(out, mono_dev, 3, "s16 mono"), "mono feeds both channels");

	const float fs[8] = { 1.0f, -1.0f, 1.5f, -1.5f, 0.5f, -0.5f, 0.0f, 0.25f };
	const int16_t fs_dev[8] = { 32767, -32767, 32767, -32767, 16384, -16383, 0, 8192 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO, fs, 4, unity, out);
	CHECK(frames_equal(out, fs_dev, 4, "float stereo"), "float: clamp, * 32767, nearest");
	const float fm[2] = { 1.0f, -0.25f };
	const int16_t fm_dev[4] = { 16384, 16384, -4096, -4096 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO, fm, 2, half, out);
	CHECK(frames_equal(out, fm_dev, 2, "float mono half"), "float mono at half volume");
}

static void test_output(void)
{
	printf("== output: blocks, volume, underrun, partial write\n");
	fake_reset();
	setenv("ARIEL_AUDIO_PERIODS", "2", 1);
	int32_t h = ariel_audio_out_open(0, 0, 16, 48000, ARIEL_AUDIO_OUT_FORMAT_S16_STEREO);
	CHECK(h == 1, "open len 16");
	CHECK(iv(&f.hw_req, SNDRV_PCM_HW_PARAM_PERIODS)->min == 2 && f.sw.start_threshold == 32,
	      "ARIEL_AUDIO_PERIODS=2 reaches the device");
	int16_t blk[6][32];
	for (int b = 0; b < 6; b++)
		for (int i = 0; i < 16; i++) {
			blk[b][2 * i] = (int16_t)(b * 1000 + i * 2);          /* L even */
			blk[b][2 * i + 1] = (int16_t)(-(b * 1000 + i * 2 + 1)); /* R odd, negative */
		}
	f.xrun_at_write = 4;        /* the 4th write is an underrun */
	f.partial_at_write = 6;     /* the retry of block 5 is written in two pieces */
	int32_t ret[6];
	for (int b = 0; b < 3; b++)
		ret[b] = ariel_audio_out_output(h, blk[b]);
	CHECK(f.state == F_RUNNING, "running once 2 blocks are queued");
	ret[3] = ariel_audio_out_output(h, blk[3]);
	ret[4] = ariel_audio_out_output(h, blk[4]);
	const int32_t mute_r[2] = { 32768, 0 };
	CHECK(ariel_audio_out_set_volume(h, 2u, (const int32_t[2]){ 0, 40000 }) == ARIEL_AUDIO_OUT_ERROR_INVALID_VOLUME,
	      "volume 40000 refused");
	CHECK(ariel_audio_out_set_volume(h, 2u, mute_r) == 0, "right volume 0 through flag bit 1");
	ret[5] = ariel_audio_out_output(h, blk[5]);
	for (int b = 0; b < 6; b++)
		CHECK(ret[b] == 16, "output %d returned %d", b, ret[b]);
	/* 6 blocks: + 1 write for the underrun's retry, + 1 for the partial write = 8. */
	CHECK(f.writes == 8, "writes %u, expected 8", f.writes);
	CHECK(ariel_audio_out_output(h, NULL) == 16 && f.writes == 8, "null block: len, no write");

	int16_t want[6][32];
	memcpy(want, blk, sizeof(want));
	for (int i = 0; i < 16; i++)
		want[5][2 * i + 1] = 0;  /* right muted by flag bit 1 */
	CHECK(f.nframes == 96, "frames taken %u, expected 96", f.nframes);
	CHECK(frames_equal(f.frames, &want[0][0], 96, "device frames"), "every frame in order");
	CHECK(xrun_recovered(f.log, f.nlog), "PREPARE right after the underrun");
	CHECK(count_log(SNDRV_PCM_IOCTL_PREPARE) == 2, "one PREPARE at open, one after the underrun");
	CHECK(f.nonblock_writes == 0 && f.bad_state_writes == 0, "every write blocking, in a writable state");
	struct ariel_audio_out_port_state st;
	ariel_audio_out_get_port_state(h, &st);
	CHECK(st.underruns == 1 && st.frames == 96, "underruns %u frames %llu", st.underruns,
	      (unsigned long long)st.frames);
	ariel_audio_out_close(h);
	unsetenv("ARIEL_AUDIO_PERIODS");
}

static void test_busy_and_paths(void)
{
	printf("== busy device, device names\n");
	fake_reset();
	f.busy = true;
	CHECK(ariel_audio_out_open(0, 0, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_BUSY, "busy device");
	f.busy = false;
	int32_t h = ariel_audio_out_open(0, 0, 256, 48000, 1);
	CHECK(h == 1, "open after the device is free");
	ariel_audio_out_close(h);

	setenv("ARIEL_AUDIO_DEVICE", "1,7", 1);
	fake_reset();
	h = ariel_audio_out_open(0, 0, 256, 48000, 1);
	CHECK(h == 1 && strcmp(f.path, "/dev/snd/pcmC1D7p") == 0, "ARIEL_AUDIO_DEVICE=1,7 -> %s", f.path);
	ariel_audio_out_close(h);
	setenv("ARIEL_AUDIO_DEVICE", "hw:0,3", 1);
	fake_reset();
	CHECK(ariel_audio_out_open(0, 0, 256, 48000, 1) == ARIEL_AUDIO_OUT_ERROR_NOT_OPENED && f.nlog == 0,
	      "a malformed device name is refused before any open");
	unsetenv("ARIEL_AUDIO_DEVICE");
	fake_reset();
	h = ariel_audio_out_open(0, 0, 256, 48000, 1);
	CHECK(h == 1 && strcmp(f.path, "/dev/snd/pcmC0D3p") == 0, "default device 0,3");
	ariel_audio_out_close(h);
}

/* The launcher's beep (launcher/sound.h): starts and ends at 0 (the ramps), peak at most
 * 0.2 of full scale (6553), 80 ms = 3840 frames. 'last' is the beep's final sample. */
static bool beep_ok(int16_t first, int16_t last, int peak, unsigned frames)
{
	return first == 0 && last >= -2 && last <= 2 && peak <= 6554 && peak >= 6400 && frames == 3840;
}

static void test_beep(void)
{
	printf("== the launcher's beep\n");
	int peak = 0;
	for (uint32_t i = 0; i < SOUND_BEEP_FRAMES; i++) {
		const int v = sound_beep_sample(i);
		if (abs(v) > peak)
			peak = abs(v);
	}
	CHECK(beep_ok(sound_beep_sample(0), sound_beep_sample(SOUND_BEEP_FRAMES - 1), peak, SOUND_BEEP_FRAMES),
	      "beep: first %d, last %d, peak %d, %u frames", sound_beep_sample(0),
	      sound_beep_sample(SOUND_BEEP_FRAMES - 1), peak, SOUND_BEEP_FRAMES);
}

/* ---- Controls ---- */

static int controls_seen, controls;

static void control(const char *name, bool seen)
{
	controls++;
	if (seen)
		controls_seen++;
	printf("control %-16s %s\n", name, seen ? "seen" : "NOT SEEN");
}

static void run_controls(void)
{
	printf("== controls (each must be seen)\n");
	const int32_t unity[2] = { 32768, 32768 };

	const int16_t st[4] = { 100, -200, 300, -400 };
	int16_t out[4], swapped[4] = { -200, 100, -400, 300 };
	ariel_audio_out_convert(ARIEL_AUDIO_OUT_FORMAT_S16_STEREO, st, 2, unity, out);
	control("lr-swap", frames_equal(out, st, 2, "ok") && !frames_equal(swapped, st, 2, "lr-swap"));

	const float big[2] = { 1.5f, 0.0f };
	const int16_t want_big[2] = { 32767, 0 };
	int16_t naive[2] = { (int16_t)(int32_t)(1.5f * 32767.0f), 0 };
	control("no-clamp", naive[0] < 0 && !frames_equal(naive, want_big, 1, "no-clamp"));
	(void)big;

	struct snd_pcm_hw_params p;
	ariel_audio_hw_params_request(&p, 256, 4);
	p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 0;
	p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = UINT_MAX;
	const char *what = NULL;
	control("open-interval", !ariel_audio_hw_params_pinned(&p, 256, 4, &what) && what &&
	        strcmp(what, "period_size") == 0);

	unsigned long bad_log[] = { SNDRV_PCM_IOCTL_WRITEI_FRAMES, SNDRV_PCM_IOCTL_WRITEI_FRAMES,
	                            SNDRV_PCM_IOCTL_WRITEI_FRAMES };
	f.xrun_at_write = 2;
	control("xrun-no-prepare", !xrun_recovered(bad_log, 3));

	/* The real library flow with O_NONBLOCK never cleared. */
	fake_reset();
	struct ariel_audio_sys broken = fake_sys;
	broken.set_blocking = fake_set_blocking_broken;
	ariel_audio_set_sys(&broken);
	int32_t h = ariel_audio_out_open(0, 0, 16, 48000, 1);
	int16_t blk[32] = { 0 };
	ariel_audio_out_output(h, blk);
	control("nonblocking", f.nonblock_writes > 0);
	ariel_audio_out_close(h);
	ariel_audio_set_sys(&fake_sys);

	fake_reset();
	f.reply_rate_44100 = true;
	h = ariel_audio_out_open(0, 0, 256, 48000, 1);
	control("kernel-chose", h == ARIEL_AUDIO_OUT_ERROR_NOT_OPENED && f.closes == 1);

	/* the beep without its ramps: a raw sine's last sample is not near 0 */
	const uint32_t n = SOUND_BEEP_FRAMES;
	const int16_t raw_last = (int16_t)lrint(SOUND_AMPLITUDE * 32767.0 *
	                                        sin(2.0 * M_PI * SOUND_BEEP_HZ * (n - 1) / ARIEL_AUDIO_RATE));
	control("beep-no-ramp", !beep_ok(0, raw_last, 6553, n));
}

int main(void)
{
	ariel_audio_set_sys(&fake_sys);
	test_errors();
	test_layout();
	test_open();
	test_convert();
	test_output();
	test_busy_and_paths();
	test_beep();
	run_controls();
	printf("audio_test: %d check failures, %d/%d controls seen\n", fails, controls_seen, controls);
	return (fails == 0 && controls_seen == controls) ? 0 : 3;
}
