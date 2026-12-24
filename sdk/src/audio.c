/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - audio out (ariel/audio.h, sdk/PROPOSAL-audio.md).
 *
 * Every ioctl, constant and structure is the kernel's uapi (include/uapi/sound/asound.h,
 * protocol 2.0.18 in kernel-headers 7.2.4); the state rules are those of sound/core/
 * pcm_native.c and pcm_lib.c (cited at each use).
 */
#include "ariel/audio.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* ---- The real system calls ---- */

static int sys_open(void *ctx, const char *path, int flags)
{
	int fd = open(path, flags);
	return fd < 0 ? -errno : fd;
}

static int sys_ioctl(void *ctx, int fd, unsigned long request, void *arg)
{
	return ioctl(fd, request, arg) < 0 ? -errno : 0;
}

static int sys_set_blocking(void *ctx, int fd)
{
	int fl = fcntl(fd, F_GETFL);
	if (fl < 0)
		return -errno;
	return fcntl(fd, F_SETFL, fl & ~O_NONBLOCK) < 0 ? -errno : 0;
}

static int sys_close(void *ctx, int fd)
{
	return close(fd) < 0 ? -errno : 0;
}

static const struct ariel_audio_sys real_sys = {
	sys_open, sys_ioctl, sys_set_blocking, sys_close, NULL,
};
static struct ariel_audio_sys g_sys = {
	sys_open, sys_ioctl, sys_set_blocking, sys_close, NULL,
};

/* ---- The one port (decision 3A) ---- */

#define PORT_HANDLE 1   /* Kyty's handle = slot + 1 */

static struct {
	bool     inited;
	bool     used;
	int      fd;
	uint32_t len, format, periods;
	int32_t  vol[2];
	int16_t *dev;        /* one device block, len * 2 samples */
	uint32_t underruns;
	uint64_t frames;
} g;

void ariel_audio_set_sys(const struct ariel_audio_sys *sys)
{
	if (g.used)
		return;
	g_sys = sys ? *sys : real_sys;
}

/* ---- Formats and conversion ---- */

unsigned ariel_audio_out_format_channels(uint32_t format)
{
	switch (format) {
	case ARIEL_AUDIO_OUT_FORMAT_S16_MONO:
	case ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO:   return 1;
	case ARIEL_AUDIO_OUT_FORMAT_S16_STEREO:
	case ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO: return 2;
	default:                                  return 0;
	}
}

unsigned ariel_audio_out_format_bytes(uint32_t format)
{
	switch (format) {
	case ARIEL_AUDIO_OUT_FORMAT_S16_MONO:     return 2;
	case ARIEL_AUDIO_OUT_FORMAT_S16_STEREO:   return 4;
	case ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO:   return 4;
	case ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO: return 8;
	default:                                  return 0;
	}
}

/* s * v / 32768 rounded to nearest, half up: floor((s * v + 16384) / 32768). */
static int16_t scale_s16(int32_t s, int32_t v)
{
	int64_t x = (int64_t)s * v + 16384;
	x = x >= 0 ? x / 32768 : -((-x + 32767) / 32768);   /* floor */
	return (int16_t)x;
}

static int16_t scale_float(float f, int32_t v)
{
	if (!(f >= -1.0f))      /* also NaN */
		f = (f != f) ? 0.0f : -1.0f;
	if (f > 1.0f)
		f = 1.0f;
	double x = (double)f * 32767.0 * (double)v / 32768.0;
	return (int16_t)floor(x + 0.5);
}

void ariel_audio_out_convert(uint32_t format, const void *src, uint32_t len,
                             const int32_t vol[2], int16_t *dst)
{
	const int16_t *s16 = src;
	const float *f32 = src;

	for (uint32_t i = 0; i < len; i++) {
		switch (format) {
		case ARIEL_AUDIO_OUT_FORMAT_S16_MONO:
			dst[2 * i] = dst[2 * i + 1] = scale_s16(s16[i], vol[0]);
			break;
		case ARIEL_AUDIO_OUT_FORMAT_S16_STEREO:
			dst[2 * i] = scale_s16(s16[2 * i], vol[0]);
			dst[2 * i + 1] = scale_s16(s16[2 * i + 1], vol[1]);
			break;
		case ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO:
			dst[2 * i] = dst[2 * i + 1] = scale_float(f32[i], vol[0]);
			break;
		case ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO:
			dst[2 * i] = scale_float(f32[2 * i], vol[0]);
			dst[2 * i + 1] = scale_float(f32[2 * i + 1], vol[1]);
			break;
		default:
			dst[2 * i] = dst[2 * i + 1] = 0;
		}
	}
}

/* ---- HW_PARAMS ---- */

static struct snd_mask *hw_mask(struct snd_pcm_hw_params *p, int param)
{
	return &p->masks[param - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *hw_interval(struct snd_pcm_hw_params *p, int param)
{
	return &p->intervals[param - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void mask_only(struct snd_mask *m, unsigned bit)
{
	memset(m, 0, sizeof(*m));
	m->bits[bit >> 5] = 1u << (bit & 31);
}

static bool mask_is_only(const struct snd_mask *m, unsigned bit)
{
	for (unsigned i = 0; i < sizeof(m->bits) / sizeof(m->bits[0]); i++) {
		uint32_t want = (i == bit >> 5) ? 1u << (bit & 31) : 0;
		if (m->bits[i] != want)
			return false;
	}
	return true;
}

static void interval_only(struct snd_interval *i, unsigned v)
{
	memset(i, 0, sizeof(*i));
	i->min = i->max = v;
	i->integer = 1;
}

static bool interval_is_only(const struct snd_interval *i, unsigned v)
{
	return !i->empty && !i->openmin && !i->openmax && i->min == v && i->max == v;
}

void ariel_audio_hw_params_request(struct snd_pcm_hw_params *p, uint32_t len, uint32_t periods)
{
	/* "any": every mask full, every interval [0, UINT_MAX] (what alsa-lib's
	 * snd_pcm_hw_params_any() sends before refining; the kernel refines from there). */
	memset(p, 0, sizeof(*p));
	for (int k = SNDRV_PCM_HW_PARAM_FIRST_MASK; k <= SNDRV_PCM_HW_PARAM_LAST_MASK; k++)
		memset(hw_mask(p, k), 0xff, sizeof(struct snd_mask));
	for (int k = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; k <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; k++) {
		struct snd_interval *i = hw_interval(p, k);
		i->min = 0;
		i->max = UINT_MAX;
	}
	p->rmask = ~0u;
	p->info = ~0u;

	mask_only(hw_mask(p, SNDRV_PCM_HW_PARAM_ACCESS), SNDRV_PCM_ACCESS_RW_INTERLEAVED);
	mask_only(hw_mask(p, SNDRV_PCM_HW_PARAM_FORMAT), SNDRV_PCM_FORMAT_S16_LE);
	interval_only(hw_interval(p, SNDRV_PCM_HW_PARAM_CHANNELS), ARIEL_AUDIO_DEVICE_CHANNELS);
	interval_only(hw_interval(p, SNDRV_PCM_HW_PARAM_RATE), ARIEL_AUDIO_RATE);
	interval_only(hw_interval(p, SNDRV_PCM_HW_PARAM_PERIOD_SIZE), len);
	interval_only(hw_interval(p, SNDRV_PCM_HW_PARAM_PERIODS), periods);
}

bool ariel_audio_hw_params_pinned(const struct snd_pcm_hw_params *p, uint32_t len,
                                  uint32_t periods, const char **what)
{
	struct snd_pcm_hw_params *q = (struct snd_pcm_hw_params *)p;
	const char *w = NULL;

	if (!mask_is_only(hw_mask(q, SNDRV_PCM_HW_PARAM_ACCESS), SNDRV_PCM_ACCESS_RW_INTERLEAVED))
		w = "access";
	else if (!mask_is_only(hw_mask(q, SNDRV_PCM_HW_PARAM_FORMAT), SNDRV_PCM_FORMAT_S16_LE))
		w = "format";
	else if (!interval_is_only(hw_interval(q, SNDRV_PCM_HW_PARAM_CHANNELS), ARIEL_AUDIO_DEVICE_CHANNELS))
		w = "channels";
	else if (!interval_is_only(hw_interval(q, SNDRV_PCM_HW_PARAM_RATE), ARIEL_AUDIO_RATE))
		w = "rate";
	else if (!interval_is_only(hw_interval(q, SNDRV_PCM_HW_PARAM_PERIOD_SIZE), len))
		w = "period_size";
	else if (!interval_is_only(hw_interval(q, SNDRV_PCM_HW_PARAM_PERIODS), periods))
		w = "periods";
	if (what)
		*what = w;
	return w == NULL;
}

/* ---- The device ---- */

bool ariel_audio_device_path(const char *spec, char *path, unsigned size)
{
	unsigned c, d;
	int n = 0;
	if (!spec || sscanf(spec, "%u,%u%n", &c, &d, &n) != 2 || spec[n] != '\0' || c > 31 || d > 31)
		return false;
	return snprintf(path, size, "/dev/snd/pcmC%uD%up", c, d) < (int)size;
}

static uint32_t periods_setting(void)
{
	const char *e = getenv("ARIEL_AUDIO_PERIODS");
	if (!e || !*e)
		return ARIEL_AUDIO_PERIODS_DEFAULT;
	char *end;
	unsigned long v = strtoul(e, &end, 10);
	if (*end || v < ARIEL_AUDIO_PERIODS_MIN || v > ARIEL_AUDIO_PERIODS_MAX) {
		fprintf(stderr, "audio: ARIEL_AUDIO_PERIODS=%s outside %u..%u, using %u\n", e,
		        ARIEL_AUDIO_PERIODS_MIN, ARIEL_AUDIO_PERIODS_MAX, ARIEL_AUDIO_PERIODS_DEFAULT);
		return ARIEL_AUDIO_PERIODS_DEFAULT;
	}
	return (uint32_t)v;
}

static int32_t device_open(uint32_t len, uint32_t periods)
{
	const char *spec = getenv("ARIEL_AUDIO_DEVICE");
	char path[64];

	if (!spec || !*spec) {
		spec = ARIEL_AUDIO_DEVICE_DEFAULT;
		fprintf(stderr, "audio: ARIEL_AUDIO_DEVICE not set, using %s\n", spec);
	}
	if (!ariel_audio_device_path(spec, path, sizeof(path))) {
		fprintf(stderr, "audio: ARIEL_AUDIO_DEVICE=\"%s\" is not \"card,device\"\n", spec);
		return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	}

	/* O_NONBLOCK: a substream in use gives -EBUSY instead of a wait (snd_pcm_open()). */
	int fd = g_sys.open(g_sys.ctx, path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "audio: open %s: %s\n", path, strerror(-fd));
		return fd == -EBUSY ? ARIEL_AUDIO_OUT_ERROR_BUSY : ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	}

	const char *step = NULL, *what = NULL;
	int err = 0;
	struct snd_pcm_hw_params hw;
	ariel_audio_hw_params_request(&hw, len, periods);
	if ((err = g_sys.ioctl(g_sys.ctx, fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw)) < 0) {
		step = "HW_PARAMS";
		goto fail;
	}
	if (!ariel_audio_hw_params_pinned(&hw, len, periods, &what)) {
		fprintf(stderr, "audio: the device changed %s in HW_PARAMS\n", what);
		g_sys.close(g_sys.ctx, fd);
		return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	}

	/* Start when the buffer is full, stop (underrun) when it is empty; wake at one block
	 * of room (pcm_native.c snd_pcm_sw_params(): avail_min > 0, silence 0). */
	struct snd_pcm_sw_params sw;
	memset(&sw, 0, sizeof(sw));
	sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
	sw.period_step = 1;
	sw.avail_min = len;
	sw.start_threshold = (snd_pcm_uframes_t)len * periods;
	sw.stop_threshold = (snd_pcm_uframes_t)len * periods;
	sw.proto = SNDRV_PCM_VERSION;
	if ((err = g_sys.ioctl(g_sys.ctx, fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw)) < 0) {
		step = "SW_PARAMS";
		goto fail;
	}

	/* Blocking writes from here: clear O_NONBLOCK, then PREPARE copies the file's flags
	 * into the substream (snd_pcm_prepare() -> snd_pcm_pre_prepare()). */
	if ((err = g_sys.set_blocking(g_sys.ctx, fd)) < 0) {
		step = "F_SETFL";
		goto fail;
	}
	if ((err = g_sys.ioctl(g_sys.ctx, fd, SNDRV_PCM_IOCTL_PREPARE, NULL)) < 0) {
		step = "PREPARE";
		goto fail;
	}
	return fd;

fail:
	fprintf(stderr, "audio: %s on %s: %s\n", step, path, strerror(-err));
	g_sys.close(g_sys.ctx, fd);
	return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
}

/* Writes 'len' device frames; an underrun (-EPIPE: SNDRV_PCM_STATE_XRUN,
 * pcm_lib.c pcm_accessible_state()) or a suspend (-ESTRPIPE) is cleared with PREPARE and
 * counted, and the rest of the block is written. */
static int32_t device_write(const int16_t *frames, uint32_t len)
{
	uint32_t done = 0;
	unsigned retries = 0;

	while (done < len) {
		struct snd_xferi x;
		memset(&x, 0, sizeof(x));
		x.buf = (void *)(frames + 2 * done);
		x.frames = len - done;
		int err = g_sys.ioctl(g_sys.ctx, g.fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x);
		if (err == 0 && x.result > 0) {
			done += (uint32_t)x.result;
			g.frames += (uint64_t)x.result;
			retries = 0;
			continue;
		}
		if (err == -EINTR || err == -EAGAIN || err == 0)
			err = 0;
		else if (err == -EPIPE || err == -ESTRPIPE) {
			g.underruns++;
			err = g_sys.ioctl(g_sys.ctx, g.fd, SNDRV_PCM_IOCTL_PREPARE, NULL);
		}
		if (err < 0 || ++retries > 16) {
			fprintf(stderr, "audio: write: %s\n", err < 0 ? strerror(-err) : "no progress");
			return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
		}
	}
	return (int32_t)len;
}

/* ---- The calls ---- */

int32_t ariel_audio_out_init(void)
{
	g.inited = true;
	return 0;
}

int32_t ariel_audio_out_open(int32_t type, int32_t index, uint32_t len, uint32_t freq,
                             uint32_t format)
{
	if (!g.inited)
		return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	if (type != ARIEL_AUDIO_OUT_TYPE_MAIN)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT_TYPE;
	if (index != 0)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT;
	if (len < ARIEL_AUDIO_LEN_MIN || len > ARIEL_AUDIO_LEN_MAX || len % ARIEL_AUDIO_LEN_STEP)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_SIZE;
	if (freq != ARIEL_AUDIO_RATE)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_SAMPLE_FREQ;
	if (!ariel_audio_out_format_channels(format))
		return ARIEL_AUDIO_OUT_ERROR_INVALID_FORMAT;
	if (g.used)
		return ARIEL_AUDIO_OUT_ERROR_PORT_FULL;

	uint32_t periods = periods_setting();
	int16_t *dev = malloc((size_t)len * ARIEL_AUDIO_DEVICE_CHANNELS * sizeof(int16_t));
	if (!dev)
		return ARIEL_AUDIO_OUT_ERROR_NOT_OPENED;
	int32_t fd = device_open(len, periods);
	if (fd < 0) {
		free(dev);
		return fd;
	}

	g.used = true;
	g.fd = fd;
	g.len = len;
	g.format = format;
	g.periods = periods;
	g.vol[0] = g.vol[1] = ARIEL_AUDIO_OUT_VOLUME_UNITY;
	g.dev = dev;
	g.underruns = 0;
	g.frames = 0;
	return PORT_HANDLE;
}

static bool valid(int32_t handle)
{
	return g.used && handle == PORT_HANDLE;
}

int32_t ariel_audio_out_output(int32_t handle, const void *ptr)
{
	if (!valid(handle))
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT;
	if (!ptr)
		return (int32_t)g.len;
	ariel_audio_out_convert(g.format, ptr, g.len, g.vol, g.dev);
	return device_write(g.dev, g.len);
}

int32_t ariel_audio_out_set_volume(int32_t handle, uint32_t flag, const int32_t *vol)
{
	if (!valid(handle))
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT;
	if (!vol)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_POINTER;
	unsigned ch = ariel_audio_out_format_channels(g.format);
	for (unsigned i = 0; i < ch; i++)
		if ((flag >> i) & 1u && (vol[i] < 0 || vol[i] > ARIEL_AUDIO_OUT_VOLUME_UNITY))
			return ARIEL_AUDIO_OUT_ERROR_INVALID_VOLUME;
	for (unsigned i = 0; i < ch; i++)
		if ((flag >> i) & 1u)
			g.vol[i] = vol[i];
	return 0;
}

int32_t ariel_audio_out_get_port_state(int32_t handle, struct ariel_audio_out_port_state *state)
{
	if (!valid(handle))
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT;
	if (!state)
		return ARIEL_AUDIO_OUT_ERROR_INVALID_POINTER;
	memset(state, 0, sizeof(*state));
	state->output = 1;
	state->channel = (uint8_t)ariel_audio_out_format_channels(g.format);
	state->volume = 127;
	state->underruns = g.underruns;
	state->periods = g.periods;
	state->frames = g.frames;
	return 0;
}

int32_t ariel_audio_out_close(int32_t handle)
{
	if (!valid(handle))
		return ARIEL_AUDIO_OUT_ERROR_INVALID_PORT;
	/* DRAIN on a blocking file waits for the queued frames (snd_pcm_drain()); a stream
	 * that never started (less than a full buffer written) is started by it
	 * (snd_pcm_do_drain_init(): PREPARED and not empty -> start). */
	g_sys.ioctl(g_sys.ctx, g.fd, SNDRV_PCM_IOCTL_DRAIN, NULL);
	g_sys.close(g_sys.ctx, g.fd);
	free(g.dev);
	g.dev = NULL;
	g.used = false;
	return 0;
}
