// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAjm: the PS5's audio codec engine (contexts, codec modules, decoder
 * instances, batches of jobs). Titles D and F decode their Wwise / FMOD sound through it: Opus
 * (codec 24) with FFmpeg's decoder, ATRAC9 (codec 1) with LibAtrac9 (libs/libatrac9/, MIT), and its
 * block configurations 6 and 7 (vibration) with vgmstream's decoder (libs/vgm_atrac9/, ISC).
 *
 * Clean-room code, written on 2026-12-08 from the behaviour specification alone
 * (research/libSceAjm-spec/behaviour.md and behaviour-codecs.md: the title-visible interface, the
 * console's measured behaviour, the author's decisions), by an implementer who did not see AnyPS5
 * or the file this one replaces. Where the specification leaves a point to the implementer, the
 * choice is said where it is made ("choice:").
 *
 * The model. On the console a batch goes to the audio processor; the BC-250 has none, so the jobs
 * of a batch run on the CPU inside sceAjmBatchStart, on the caller's thread, in the order the
 * builders wrote them (docs/PS5-ALIGNMENT.md records the deviation). Wait only releases the
 * number. One lock covers every function: LibAtrac9 and vgmstream's decoder rebuild tables their
 * decoders share whenever a decoder is made, so no two of their calls may overlap.
 *
 * A run job's way through: the input buffers read as one byte stream, the codec decodes frames
 * (an Opus packet, an ATRAC9 frame) into PCM in the instance's encoding, the gapless record drops
 * the skipped samples and stops keeping at the total, then the PCM goes out as whole PCM frames
 * (the rest held for the next job) or, while resampling, into the resampler, whose output goes
 * out. The output buffers are filled as one byte stream; a sample may straddle two of them.
 *
 * The resampler (choice: the specification leaves its design open): linear interpolation between
 * the two decoded frames around each output position, positions from the first decoded frame
 * (output frame k of a run of constant ratio r falls on decoded position k * r), the ratio's
 * change added after each output frame, one frame of look-ahead only when the position falls
 * between two frames. It interpolates the samples as the encoding holds them (S16 and S32 as
 * integers, float as is) and rounds and clamps integer output to the encoding's range, as the
 * decoder's PCM is.
 */
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>

#include "process.h"
#include "libatrac9/libatrac9.h"
#include "vgm_atrac9/atrac9_dec.h"

#ifndef AJM_MUTATION
#define AJM_MUTATION 0          /* the controls of make check (system/Makefile, AJM_MUTANTS) */
#endif

/* the function's answers (behaviour.md, "Error codes") */
#define AJM_E_CONTEXT  ((int)0x80930002)
#define AJM_E_INSTANCE ((int)0x80930003)
#define AJM_E_BATCH    ((int)0x80930004)
#define AJM_E_PARAM    ((int)0x80930005)
#define AJM_E_RESOURCE ((int)0x80930007)

/* a job's result bits (behaviour.md, "Result bits") */
#define RES_NOT_INIT 0x1u
#define RES_DATA     0x2u
#define RES_PARAM    0x4u
#define RES_PARTIAL  0x8u
#define RES_ROOM     0x10u

#define JOB_SIDEBAND_STREAM (1ull << 47)   /* the only run-job flag Ariel's builders set */

#define CODEC_MP3    0u
#define CODEC_ATRAC9 1u
#define CODEC_OPUS   24u

#define MAX_CONTEXTS    64              /* BC-250: raised from 8 (more answer AJM_E_RESOURCE) */
#define MAX_INSTANCES   256             /* live on one context; more answer 0x80930007 */
#define MAX_BATCHES     256             /* BC-250: raised from 64; the oldest slot is reused when full */
#define MAX_BUFFERS     255             /* on one side of a run job */
#define SLOT_MAX        0x3fffu
#define LOG_JOBS_INST   16
#define LOG_JOBS_ALL    512

/* ---- the title-visible structures (behaviour.md, "The batch structures") ---- */

struct ajm_info { void *buffer; uint64_t offset, size; };
struct ajm_buffer { void *ptr; uint64_t size; };
struct ajm_batch_error { int32_t code; int32_t pad0; const void *job; uint32_t offset; uint32_t pad1; const void *ra; };
struct ajm_gapless { uint32_t total; uint16_t skip, skipped; };
_Static_assert(sizeof(struct ajm_info) == 24, "batch info");
_Static_assert(sizeof(struct ajm_buffer) == 16, "buffer");
_Static_assert(sizeof(struct ajm_batch_error) == 32, "batch error");
_Static_assert(sizeof(struct ajm_gapless) == 8, "gapless record");

/* ---- the job records in the title's batch buffer (choice: their layout is Ariel's) ----
 *
 * A 32-byte head, the parameters rounded up to 8 bytes, then 16 bytes per buffer (inputs, then
 * outputs) as the title gave them: a run job is (inputs + outputs) * 16 + 0x20 bytes, the console's
 * size; the other kinds follow the same rule (behaviour.md, "Record sizes"). */
#define REC_TAG 0xA9u
enum { K_INIT = 1, K_CLEAR, K_GAPLESS, K_RESAMPLE, K_GET_RESAMPLE, K_RUN };
#define AUX_RESET  1u                   /* SetGaplessDecode: reset non-zero */
#define AUX_RECORD 2u                   /* SetGaplessDecode: a record was given */
struct rec_head {
	uint8_t tag, kind, param_bytes, aux;
	uint32_t instance;
	uint32_t size;
	uint16_t nin, nout;
	uint64_t job_flags;
	uint64_t sideband;
};
_Static_assert(sizeof(struct rec_head) == 32, "record head");
#define INIT_KEPT 16                    /* Initialize keeps at most 16 parameter bytes */

static uint32_t sideband_bytes(int kind)
{
	return kind == K_GET_RESAMPLE ? 48 : kind == K_RUN ? 24 : 8;
}
static uint64_t rec_size(unsigned param_bytes, unsigned nin, unsigned nout)
{
	return 32 + (((uint64_t)param_bytes + 7) & ~7ull) + 16ull * (nin + nout);
}

/* ---- the library's tables ---- */

struct ajm_context { uint32_t id; uint32_t modules; unsigned instances; };

struct ajm_instance {
	uint32_t id, context, codec;
	uint64_t flags;
	int initialized;
	unsigned logged;                /* jobs logged */
	int channels;
	unsigned rate;
	/* Opus / MP3 (FFmpeg) */
	AVCodecContext *opus;
	AVCodecContext *mp3;
	AVPacket *pkt;
	AVFrame *frame;
	uint8_t *pkt_buf;               /* a packet, contiguous, padded as FFmpeg asks */
	unsigned opus_family;
	/* ATRAC9 */
	void *at9;                      /* LibAtrac9's handle, or vgmstream's when at9_vib */
	int at9_vib;                    /* block configuration 6 or 7: vgmstream's decoder */
	uint8_t at9_cfg[4];
	int at9_frame_samples, at9_sf_bytes, at9_sf_frames;
	int at9_pos, at9_frame;         /* bytes and frames of the current superframe taken */
	uint8_t *at9_in;                /* the rest of a superframe, contiguous */
	/* gapless (behaviour.md, "The jobs: common rules") */
	uint32_t total, skip, skipped;
	uint64_t segment, decoded;
	/* PCM decoded and not yet written, whole frames in the instance's encoding */
	uint8_t *held;
	size_t held_bytes, held_cap;
	/* the resampler: decoded frames as numbers, the position among them */
	float ratio, change;
	double pos;
	double *q;
	size_t q_frames, q_cap;
	/* one decoded frame's PCM */
	uint8_t *pcm;
	size_t pcm_cap;
};

struct ajm_batch { uint32_t id, context; };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct ajm_context g_ctx[MAX_CONTEXTS];
static uint32_t g_next_context = 1;
static struct ajm_instance *g_inst[MAX_CONTEXTS * MAX_INSTANCES];
static uint32_t g_next_slot = 1;
static struct ajm_batch g_batch[MAX_BATCHES];
static uint32_t g_next_batch = 1;
static unsigned g_logged;               /* jobs logged in the process */
/* BC-250 diagnostics: per-codec job/byte counts, printed every 1024 batches */
static uint64_t ajm_stat_batches, ajm_stat_created[32], ajm_stat_runs[32], ajm_stat_frames[32];
static uint64_t ajm_stat_in[32], ajm_stat_out[32], ajm_stat_rb[8], ajm_stat_resample, ajm_stat_gapless;
static uint64_t ajm_stat_ns_last, ajm_stat_r0_last, ajm_stat_f0_last, ajm_stat_r24_last, ajm_stat_f24_last;
static uint64_t ajm_stat_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void ajm_stats_line(void)
{
	if (ajm_stat_batches % 1024 != 0)
		return;
	uint64_t now = ajm_stat_ns();
	double dt = ajm_stat_ns_last ? (double)(now - ajm_stat_ns_last) / 1e9 : 0.0;
	double r0 = dt > 0 ? (double)(ajm_stat_runs[0] - ajm_stat_r0_last) / dt : 0;
	double f0 = dt > 0 ? (double)(ajm_stat_frames[0] - ajm_stat_f0_last) / dt : 0;
	double r24 = dt > 0 ? (double)(ajm_stat_runs[24] - ajm_stat_r24_last) / dt : 0;
	double f24 = dt > 0 ? (double)(ajm_stat_frames[24] - ajm_stat_f24_last) / dt : 0;
	printf("[ajm] stats batches=%llu runs[0]=%llu/%llu fr[0]=%llu runs[24]=%llu/%llu fr[24]=%llu "
	       "notinit=%llu data=%llu param=%llu partial=%llu room=%llu resample=%llu gapless=%llu "
	       "dt=%.2fs rate: runs0=%.1f/s fr0=%.1f/s runs24=%.1f/s fr24=%.1f/s\n",
	       (unsigned long long)ajm_stat_batches, (unsigned long long)ajm_stat_runs[0],
	       (unsigned long long)ajm_stat_created[0], (unsigned long long)ajm_stat_frames[0],
	       (unsigned long long)ajm_stat_runs[24], (unsigned long long)ajm_stat_created[24],
	       (unsigned long long)ajm_stat_frames[24], (unsigned long long)ajm_stat_rb[0],
	       (unsigned long long)ajm_stat_rb[1], (unsigned long long)ajm_stat_rb[2],
	       (unsigned long long)ajm_stat_rb[3], (unsigned long long)ajm_stat_rb[4],
	       (unsigned long long)ajm_stat_resample, (unsigned long long)ajm_stat_gapless,
	       dt, r0, f0, r24, f24);
	ajm_stat_ns_last = now;
	ajm_stat_r0_last = ajm_stat_runs[0];
	ajm_stat_f0_last = ajm_stat_frames[0];
	ajm_stat_r24_last = ajm_stat_runs[24];
	ajm_stat_f24_last = ajm_stat_frames[24];
}

__attribute__((noreturn, format(printf, 1, 2))) static void ajm_stop(const char *fmt, ...)
{
	static char why[768];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	ariel_stop(why);
	abort();
}

/* BC-250: logs a permissive note (at most `limit` times per site where the caller passes one). */
__attribute__((format(printf, 3, 4))) static void ajm_note(unsigned *seen, unsigned limit, const char *fmt, ...)
{
	char msg[640];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	if (!seen || *seen < limit) {
		printf("[ajm] %s\n", msg);
		if (seen)
			(*seen)++;
	}
}

static void *grow(void *p, size_t *cap, size_t need, size_t unit)
{
	if (need <= *cap)
		return p;
	size_t n = *cap ? *cap : 64;
	while (n < need)
		n *= 2;
	void *q = realloc(p, n * unit);
	if (!q)
		ajm_stop("libSceAjm: out of memory (%zu bytes)\n", n * unit);
	*cap = n;
	return q;
}

static struct ajm_context *context_of(uint32_t id)
{
	for (int k = 0; k < MAX_CONTEXTS; k++)
		if (g_ctx[k].id && g_ctx[k].id == id)
			return &g_ctx[k];
	return NULL;
}
static struct ajm_instance **instance_slot(uint32_t id)
{
	for (size_t k = 0; k < sizeof g_inst / sizeof g_inst[0]; k++)
		if (g_inst[k] && g_inst[k]->id == id)
			return &g_inst[k];
	return NULL;
}
static struct ajm_instance *instance_of(uint32_t id)
{
	struct ajm_instance **s = instance_slot(id);
	return s ? *s : NULL;
}

/* ---- decoders ---- */

static void opus_close(struct ajm_instance *in)
{
	avcodec_free_context(&in->opus);
	avcodec_free_context(&in->mp3);
	av_packet_free(&in->pkt);
	av_frame_free(&in->frame);
}
static void at9_close(struct ajm_instance *in)
{
	if (in->at9 && in->at9_vib)
		atrac9_free(in->at9);
	else if (in->at9)
		Atrac9ReleaseHandle(in->at9);
	in->at9 = NULL;
}
static void instance_free(struct ajm_instance *in)
{
	opus_close(in);
	at9_close(in);
	free(in->pkt_buf);
	free(in->at9_in);
	free(in->held);
	free(in->q);
	free(in->pcm);
	free(in);
}

/* block configurations 6 and 7 (mono and dual mono vibration, ATRAC9 v3.03) go to vgmstream's
 * decoder, every other config to LibAtrac9 (behaviour-codecs.md, "ATRAC9", Initialize) */
static int at9_is_vib(const uint8_t *cfg)
{
#if AJM_MUTATION == 9
	return 0;                       /* control: the vibration configs back to LibAtrac9 */
#endif
	unsigned block = cfg[1] >> 1 & 7;
	return cfg[0] == 0xFE && (block == 6 || block == 7);
}

/* the decoder for a config, with its geometry; NULL when the decoder refuses the config; a failed
 * allocation stops the run (out of memory) on either decoder */
struct at9_info { int channels, rate, frame_samples, sf_bytes, sf_frames; };
static void *at9_open(const uint8_t *config, int vib, struct at9_info *ci)
{
	uint8_t cfg[4];
	memcpy(cfg, config, 4);
	if (vib) {
		/* atrac9_init answers NULL both for a refused config and for a failed allocation, so
		 * its refusals are checked first: atrac9_get_config_info runs the same parse_config_data
		 * (atrac9_dec.c:527-534, :361-363), then the rate-index rule (:365-367). Its channel
		 * check (:380-384) cannot refuse configurations 6 / 7 (1 and 2 channels,
		 * atrac9_dec.c:86-87). A NULL after that is a failed allocation (:369-370, :387-390) */
		atrac9_info_t vi;
		unsigned rate = cfg[1] >> 4;
		if (atrac9_get_config_info(cfg, &vi) != 0 || (rate != 1 && rate != 4 && rate != 7))
			return NULL;
		atrac9_handle_t *h = atrac9_init(cfg);
		if (!h || atrac9_get_info(h, &vi) != 0)
			ajm_stop("libSceAjm: out of memory\n");
		*ci = (struct at9_info){ vi.channels, vi.sample_rate, vi.frame_samples, vi.superframe_size,
					 vi.frames_per_superframe };
		return h;
	}
	void *h = Atrac9GetHandle();
	if (!h)
		ajm_stop("libSceAjm: out of memory\n");
	Atrac9CodecInfo li;
	if (Atrac9InitDecoder(h, cfg) != 0 || Atrac9GetCodecInfo(h, &li) != 0) {
		Atrac9ReleaseHandle(h);
		return NULL;
	}
	*ci = (struct at9_info){ li.channels, li.samplingRate, li.frameSamples, li.superframeSize, li.framesInSuperframe };
	return h;
}

/* a new decoder from the instance's config, at a superframe's start; a config the decoder
 * accepted before and refuses now stops the run (behaviour-codecs.md, "ClearContext"); out of
 * memory has already stopped it in at9_open, with that message */
static void at9_renew(struct ajm_instance *in, const char *why)
{
	struct at9_info ci;
	void *h = at9_open(in->at9_cfg, in->at9_vib, &ci);
	if (!h) {
		static unsigned noted;
		ajm_note(&noted, 4, "%s: %s refused the config %02x %02x %02x %02x it accepted at the initialize "
			 "(instance %#x); instance left uninitialized", why,
			 in->at9_vib ? "vgmstream's ATRAC9 decoder" : "LibAtrac9", in->at9_cfg[0], in->at9_cfg[1],
			 in->at9_cfg[2], in->at9_cfg[3], in->id);
		at9_close(in);
		in->at9_pos = in->at9_frame = 0;
		in->initialized = 0;
		return;
	}
	at9_close(in);
	in->at9 = h;
	in->at9_pos = in->at9_frame = 0;
}

/* one frame into in->pcm in the encoding enc (0 S16, 1 S32, 2 float), interleaved; 0 = decoded,
 * *used = the bytes it took. vgmstream's decoder gives S16 itself (atrac9_decode_pcm16: rounded to
 * nearest, clamped); choice: its S32 and float are made from its unclamped S16-scale samples
 * (atrac9_decode) by LibAtrac9's own rules (decoder.c PcmFloatToS32 / PcmFloatToF32: rounded half
 * up, unclamped; divided by 32767), so that an encoding has one scale whatever the config */
static int at9_decode(struct ajm_instance *in, int enc, const uint8_t *src, int size, int *used)
{
	if (!in->at9_vib) {
		if (enc == 0)
			return Atrac9Decode(in->at9, src, size, (short *)(void *)in->pcm, used, 0);
		if (enc == 1)
			return Atrac9DecodeS32(in->at9, src, size, (int *)(void *)in->pcm, used, 0);
		return Atrac9DecodeF32(in->at9, src, size, (float *)(void *)in->pcm, used, 0);
	}
	if (enc == 0)
		return atrac9_decode_pcm16(in->at9, src, size, (int16_t *)(void *)in->pcm, used) < 0;
	static float f[256 * 8];        /* a frame at most (at9_initialize), under the lock */
	if (atrac9_decode(in->at9, src, size, f, used) < 0)
		return 1;
	size_t n = (size_t)in->at9_frame_samples * (size_t)in->channels;
	for (size_t i = 0; i < n; i++) {
		if (enc == 1)
			((int32_t *)(void *)in->pcm)[i] = (int32_t)floor((double)f[i] + 0.5);
		else
			((float *)(void *)in->pcm)[i] = (float)((double)f[i] / 32767.0);
	}
	return 0;
}

/* ---- PCM in the instance's encoding (behaviour.md, "Instance flags": bits 7-9) ---- */

static int encoding_of(const struct ajm_instance *in) { return (int)(in->flags >> 7 & 7); }
static int sample_bytes(int enc) { return enc == 0 ? 2 : 4; }

static void put_sample(uint8_t *dst, int enc, double v)
{
	if (enc == 0) {
		double r = nearbyint(v);
		int16_t s = (int16_t)(r < -32768.0 ? -32768.0 : r > 32767.0 ? 32767.0 : r);
		memcpy(dst, &s, 2);
	} else if (enc == 1) {
		double r = nearbyint(v);
		int32_t s = (int32_t)(r < -2147483648.0 ? -2147483648.0 : r > 2147483647.0 ? 2147483647.0 : r);
		memcpy(dst, &s, 4);
	} else {
		float f = (float)v;
		memcpy(dst, &f, 4);
	}
}
static double get_sample(const uint8_t *src, int enc)
{
	if (enc == 0) {
		int16_t s;
		memcpy(&s, src, 2);
		return s;
	}
	if (enc == 1) {
		int32_t s;
		memcpy(&s, src, 4);
		return s;
	}
	float f;
	memcpy(&f, src, 4);
	return f;
}

/* ---- a run job's buffers, each side one byte stream ---- */

struct stream {
	const struct ajm_buffer *b;
	unsigned n, i;
	uint64_t at;            /* inside b[i] */
	uint64_t left;          /* bytes left in all */
};
static void stream_init(struct stream *s, const struct ajm_buffer *b, unsigned n)
{
	*s = (struct stream){ b, n, 0, 0, 0 };
	for (unsigned k = 0; k < n; k++)
		s->left += b[k].size;
}
/* copy n bytes from the stream's position to dst, or (dst NULL) only move past them */
static void stream_read(struct stream *s, uint8_t *dst, uint64_t n, int advance)
{
	struct stream t = *s;
	while (n) {
		while (t.i < t.n && t.at == t.b[t.i].size)
			t.i++, t.at = 0;
		uint64_t c = t.b[t.i].size - t.at;
		if (c > n)
			c = n;
		if (dst) {
			memcpy(dst, (const uint8_t *)t.b[t.i].ptr + t.at, c);
			dst += c;
		}
		t.at += c;
		t.left -= c;
		n -= c;
	}
	if (advance)
		*s = t;
}
static void stream_write(struct stream *s, const uint8_t *src, uint64_t n)
{
	while (n) {
		while (s->i < s->n && s->at == s->b[s->i].size)
			s->i++, s->at = 0;
		uint64_t c = s->b[s->i].size - s->at;
		if (c > n)
			c = n;
		memcpy((uint8_t *)s->b[s->i].ptr + s->at, src, c);
		src += c;
		s->at += c;
		s->left -= c;
		n -= c;
	}
}

struct run {
	struct ajm_instance *in;
	struct stream rd, wr;
	int enc, ss, fb;                /* encoding, sample bytes, PCM frame bytes */
	int resampling;                 /* the resampler was active when the job began */
	uint64_t consumed, written;
	unsigned frames;                /* codec frames decoded (an Opus packet, an ATRAC9 frame) */
	uint32_t result;
};

static void out_bytes(struct run *rc, const uint8_t *src, size_t n)
{
	stream_write(&rc->wr, src, n);
	rc->written += n;
}

/* ---- held PCM and the resampler ---- */

static int rs_active(const struct ajm_instance *in)
{
	return in->ratio != 1.0f || in->change != 0.0f || in->q_frames != 0;
}
static void rs_push(struct run *rc, const uint8_t *pcm, size_t frames)
{
	struct ajm_instance *in = rc->in;
	size_t ch = (size_t)in->channels;
	in->q = grow(in->q, &in->q_cap, (in->q_frames + frames) * ch, sizeof(double));
	for (size_t k = 0; k < frames * ch; k++)
		in->q[in->q_frames * ch + k] = get_sample(pcm + k * (size_t)rc->ss, rc->enc);
	in->q_frames += frames;
}
/* the next output frame's decoded frames are there: the one at the position, and the next one
 * when the position falls between two */
static int rs_ready(const struct ajm_instance *in)
{
	double f = floor(in->pos);
	size_t i = (size_t)f;
	return i < in->q_frames && (in->pos == f || i + 1 < in->q_frames);
}
static void rs_produce(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	size_t ch = (size_t)in->channels;
	uint8_t frame[8 * 4];
	while (rc->wr.left >= (uint64_t)rc->fb && rs_ready(in)) {
		double f = floor(in->pos), t = in->pos - f;
		size_t i = (size_t)f;
		for (size_t c = 0; c < ch; c++) {
			double a = in->q[i * ch + c];
			double v = t > 0 ? a + (in->q[(i + 1) * ch + c] - a) * t : a;
			put_sample(frame + c * (size_t)rc->ss, rc->enc, v);
		}
		out_bytes(rc, frame, (size_t)rc->fb);
		in->pos += in->ratio;
		in->ratio += in->change;        /* choice: the change is per output frame */
		if (!(in->ratio >= 0.0f))
			in->ratio = 0.0f;       /* never below 0 (behaviour.md) */
	}
	/* the frames the position has passed leave */
	double f = floor(in->pos);
	size_t drop = f > (double)in->q_frames ? in->q_frames : (size_t)f;
	if (drop) {
		memmove(in->q, in->q + drop * ch, (in->q_frames - drop) * ch * sizeof(double));
		in->q_frames -= drop;
		in->pos -= (double)drop;
	}
	if (!rs_active(in))
		in->pos = 0;
}
static void rs_drop(struct ajm_instance *in)
{
	in->q_frames = 0;
	in->pos = 0;
}

/* held PCM out first, as many whole frames as fit (choice: when the room ends in the middle of a
 * frame, the frames before that one still go out) */
static void held_out(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	size_t fb = (size_t)rc->fb;
	size_t n = (size_t)(rc->wr.left / fb);
	if (n > in->held_bytes / fb)
		n = in->held_bytes / fb;
	if (!n)
		return;
	out_bytes(rc, in->held, n * fb);
	memmove(in->held, in->held + n * fb, in->held_bytes - n * fb);
	in->held_bytes -= n * fb;
}
/* at a job's start: held PCM goes into the resampler when it is active, then out */
static void pending_out(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	if (rc->resampling) {
		if (in->held_bytes) {
			rs_push(rc, in->held, in->held_bytes / (size_t)rc->fb);
			in->held_bytes = 0;
		}
		rs_produce(rc);
	} else {
		held_out(rc);
	}
}
/* PCM is still waiting for room */
static int pending(const struct run *rc)
{
	return rc->in->held_bytes != 0 || (rc->resampling && rs_ready(rc->in));
}

/* n decoded frames of PCM: the gapless record, then out (whole frames, the rest held) or into
 * the resampler */
static void emit(struct run *rc, const uint8_t *pcm, size_t n, int apply_total)
{
	struct ajm_instance *in = rc->in;
	size_t d = 0;
	if (in->skipped < in->skip) {
		d = in->skip - in->skipped;
		if (d > n)
			d = n;
		in->skipped += (uint32_t)d;
	}
	size_t k = n - d;
	if (apply_total && in->total) {
		uint64_t room = in->segment >= in->total ? 0 : in->total - in->segment;
		if (k > room)
			k = (size_t)room;
	}
	in->segment += k;
	in->decoded += k;
#if AJM_MUTATION == 6
	in->decoded += d;               /* control: the skipped samples counted */
#endif
	if (!k)
		return;
	const uint8_t *p = pcm + d * (size_t)rc->fb;
	if (rs_active(in)) {
		rs_push(rc, p, k);
		return;
	}
	size_t fb = (size_t)rc->fb;
	size_t w = in->held_bytes ? 0 : (size_t)(rc->wr.left / fb);
	if (w > k)
		w = k;
	out_bytes(rc, p, w * fb);
	if (k > w) {
		in->held = grow(in->held, &in->held_cap, in->held_bytes + (k - w) * fb, 1);
		memcpy(in->held + in->held_bytes, p + w * fb, (k - w) * fb);
		in->held_bytes += (k - w) * fb;
	}
}

/* ---- Opus (behaviour-codecs.md, "Opus") ---- */

/* the stream count, coupled count and channel map libopus' surround encoder picks for family 1:
 * the data of libopus' vorbis_mappings table (libopus 1.5.2, src/opus_multistream_encoder.c:47-55;
 * read back on 2026-12-08 through libopus 1.6's opus_multistream_surround_encoder_create in
 * ariel-dev:f44, the same 8 rows). Third-party data under libopus' BSD-3-Clause licence
 * (THIRD-PARTY.md), whose notice follows:
 *
 * Copyright 2001-2023 Xiph.Org, Skype Limited, Octasic, Jean-Marc Valin, Timothy B. Terriberry,
 * CSIRO, Gregory Maxwell, Mark Borgerding, Erik de Castro Lopo, Mozilla, Amazon
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted
 * provided that the following conditions are met:
 * - Redistributions of source code must retain the above copyright notice, this list of conditions
 *   and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice, this list of
 *   conditions and the following disclaimer in the documentation and/or other materials provided
 *   with the distribution.
 * - Neither the name of Internet Society, IETF or IETF Trust, nor the names of specific
 *   contributors, may be used to endorse or promote products derived from this software without
 *   specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
 * FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY
 * WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. */
static const struct { uint8_t streams, coupled, map[8]; } k_family1[8] = {
	{ 1, 0, { 0 } },
	{ 1, 1, { 0, 1 } },
	{ 2, 1, { 0, 2, 1 } },
	{ 2, 2, { 0, 1, 2, 3 } },
	{ 3, 2, { 0, 4, 1, 2, 3 } },
	{ 4, 2, { 0, 4, 1, 2, 3, 5 } },
	{ 4, 3, { 0, 4, 1, 2, 3, 5, 6 } },
	{ 5, 3, { 0, 6, 1, 2, 3, 4, 5, 7 } },
};

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint32_t opus_initialize(struct ajm_instance *in, const uint8_t *p, unsigned n)
{
	if (n < 8)
		return RES_PARAM;
	uint32_t ch = rd32(p), rate = rd32(p + 4), family = n >= 12 ? rd32(p + 8) : 0;
	static unsigned noted;
	if (ch == 0 || ch > 8 || rate == 0)
		return RES_PARAM;
	/* BC-250: unknown rates / mapping families fall back to 48 kHz and the plain layout; the
	 * decoder still runs where it can, extra channels stay silent */
	if (rate != 48000)
		ajm_note(&noted, 4, "sceAjmBatchStart: Opus initialize at %u Hz; decoding as 48000 Hz (instance %#x)",
			 rate, in->id);
	if (family != 0 && family != 1 && family != 255) {
		ajm_note(&noted, 4, "sceAjmBatchStart: Opus initialize with mapping family %u; using family 0 "
			 "(instance %#x)", family, in->id);
		family = 0;
	}
	if (family == 255 && ch > 1) {
		ajm_note(&noted, 4, "sceAjmBatchStart: Opus initialize with mapping family 255 and %u channels; "
			 "using family 0 (instance %#x)", ch, in->id);
		family = 0;
	}

	const AVCodec *d = avcodec_find_decoder_by_name("opus");
	AVCodecContext *c = d ? avcodec_alloc_context3(d) : NULL;
	if (!c) {
		ajm_note(&noted, 4, "FFmpeg has no opus decoder for instance %#x", in->id);
		return RES_PARAM;
	}
	c->sample_rate = 48000;
	av_channel_layout_default(&c->ch_layout, family == 0 && ch > 2 ? 2 : (int)ch);
	if (family == 1) {
		/* an RFC 7845 section 5.1 identification header: no pre-skip, no gain */
		uint8_t h[21 + 8];
		memcpy(h, "OpusHead", 8);
		h[8] = 1;
		h[9] = (uint8_t)ch;
		h[10] = h[11] = 0;
		h[12] = 48000 & 0xff, h[13] = 48000 >> 8 & 0xff, h[14] = 0, h[15] = 0;
		h[16] = h[17] = 0;
		h[18] = 1;
		h[19] = k_family1[ch - 1].streams;
		h[20] = k_family1[ch - 1].coupled;
		memcpy(h + 21, k_family1[ch - 1].map, ch);
		c->extradata = av_mallocz(21 + ch + AV_INPUT_BUFFER_PADDING_SIZE);
		if (!c->extradata) {
			avcodec_free_context(&c);
			ajm_note(&noted, 4, "out of memory for the Opus header (instance %#x)", in->id);
			return RES_PARAM;
		}
		memcpy(c->extradata, h, 21 + ch);
		c->extradata_size = (int)(21 + ch);
	}
	if (avcodec_open2(c, d, NULL) < 0) {
		avcodec_free_context(&c);
		ajm_note(&noted, 4, "FFmpeg's opus decoder refused %u channels in family %u (instance %#x)", ch,
			 family, in->id);
		return RES_PARAM;
	}
	if (!in->pkt_buf && !(in->pkt_buf = malloc(65535 + AV_INPUT_BUFFER_PADDING_SIZE))) {
		avcodec_free_context(&c);
		ajm_note(&noted, 4, "out of memory for the Opus packet buffer (instance %#x)", in->id);
		return RES_PARAM;
	}
	opus_close(in);
	in->opus = c;
	in->pkt = av_packet_alloc();
	in->frame = av_frame_alloc();
	if (!in->pkt || !in->frame) {
		ajm_note(&noted, 4, "out of memory for the Opus decoder state (instance %#x)", in->id);
		opus_close(in);
		return RES_PARAM;
	}
	in->channels = (int)ch;
	in->rate = 48000;
	in->opus_family = family;
	printf("[ajm] instance %#x: Opus, %u channels, 48000 Hz, mapping family %u", in->id, ch, family);
	if (family == 1)
		printf(" (%u streams, %u coupled)", k_family1[ch - 1].streams, k_family1[ch - 1].coupled);
	printf(", flags %#llx\n", (unsigned long long)in->flags);
	return 0;
}

/* RFC 6716 section 3.1: a packet whose TOC gives no samples */
static int opus_no_samples(const uint8_t *p, unsigned n)
{
	if ((p[0] & 3) != 3)
		return 0;
	return n < 2 || (p[1] & 0x3f) == 0;
}

/* a decoded AVFrame as interleaved PCM in the encoding, then on its way */
static int ff_take(struct run *rc, const AVFrame *f)
{
	struct ajm_instance *in = rc->in;
	int have = f->ch_layout.nb_channels, ch = in->channels;
	size_t n = (size_t)f->nb_samples;
	int fmt = f->format;
	if (fmt != AV_SAMPLE_FMT_FLTP && fmt != AV_SAMPLE_FMT_FLT && fmt != AV_SAMPLE_FMT_S16P &&
	    fmt != AV_SAMPLE_FMT_S16 && fmt != AV_SAMPLE_FMT_S32P && fmt != AV_SAMPLE_FMT_S32)
		return -1;
	in->pcm = grow(in->pcm, &in->pcm_cap, n * (size_t)rc->fb, 1);
	double scale = rc->enc == 0 ? 32768.0 : rc->enc == 1 ? 2147483648.0 : 1.0;  /* choice: S32 and float scale */
	for (size_t i = 0; i < n; i++)
		for (int c = 0; c < ch; c++) {
			double x = 0;   /* choice: a channel the decoder did not give is silence */
			if (c < have) {
				int p = fmt == AV_SAMPLE_FMT_FLTP || fmt == AV_SAMPLE_FMT_S16P || fmt == AV_SAMPLE_FMT_S32P;
				const uint8_t *base = (const uint8_t *)(p ? f->extended_data[c] : f->data[0]);
				size_t idx = p ? i : i * (size_t)have + (size_t)c;
				if (fmt == AV_SAMPLE_FMT_FLTP || fmt == AV_SAMPLE_FMT_FLT)
					x = ((const float *)(const void *)base)[idx];
				else if (fmt == AV_SAMPLE_FMT_S16P || fmt == AV_SAMPLE_FMT_S16)
					x = ((const int16_t *)(const void *)base)[idx] / 32768.0;
				else
					x = ((const int32_t *)(const void *)base)[idx] / 2147483648.0;
			}
			put_sample(in->pcm + (i * (size_t)ch + (size_t)c) * (size_t)rc->ss, rc->enc, x * scale);
		}
	emit(rc, in->pcm, n, 1);
	return 0;
}

static void opus_run(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	int packet = 0;
	pending_out(rc);
	if (pending(rc)) {
		if (!rc->written)
			rc->result |= RES_ROOM;         /* choice: held PCM and no room for a frame of it */
		return;
	}
	if (rc->rd.left) {
		uint8_t len[2];
		unsigned count = 0;
		if (rc->rd.left >= 2) {
			stream_read(&rc->rd, len, 2, 0);
			count = (unsigned)len[0] | (unsigned)len[1] << 8;
		}
		if (rc->rd.left < 2 || count > rc->rd.left - 2) {
			rc->result |= RES_PARTIAL;
			return;
		}
		if (count) {
			struct stream t = rc->rd;
			stream_read(&t, NULL, 2, 1);
			stream_read(&t, in->pkt_buf, count, 0);
		}
		if (count == 0 || opus_no_samples(in->pkt_buf, count)) {
			rc->result |= RES_DATA;
			return;
		}
		if (rc->wr.left < (uint64_t)rc->fb) {
			if (!rc->written)
				rc->result |= RES_ROOM;
			return;
		}
		memset(in->pkt_buf + count, 0, AV_INPUT_BUFFER_PADDING_SIZE);
		in->pkt->data = in->pkt_buf;
		in->pkt->size = (int)count;
		if (avcodec_send_packet(in->opus, in->pkt) < 0) {
			rc->result |= RES_DATA;
			return;
		}
		stream_read(&rc->rd, NULL, 2 + (uint64_t)count, 1);
		rc->consumed += 2 + (uint64_t)count;
		packet = 1;
		rc->frames++;
		int r;
		while ((r = avcodec_receive_frame(in->opus, in->frame)) == 0) {
			if (ff_take(rc, in->frame))
				rc->result |= RES_DATA;
			av_frame_unref(in->frame);
		}
		if (r != AVERROR(EAGAIN) && r != AVERROR_EOF)
			rc->result |= RES_DATA;
		if (rc->resampling || rs_active(in))
			rs_produce(rc);
	}
	if (!packet && !rc->written && !rc->result && !rc->rd.left)
		rc->result = RES_PARTIAL;
}

/* ---- MP3 (codec 0, title F's stream codec) ---- */

/* RFC/ISO 11172-3 Layer III frame header: frame length, channels, sample rate. */
static int mp3_header_info(const uint8_t *p, unsigned n, unsigned *flen, unsigned *ch, unsigned *rate,
			   unsigned *samples)
{
	if (n < 4)
		return 0;
	uint32_t h = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
	if ((h & 0xffe00000u) != 0xffe00000u)
		return 0;
	unsigned ver = h >> 19 & 3u, layer = h >> 17 & 3u, br_i = h >> 12 & 0xfu, sr_i = h >> 10 & 3u;
	unsigned pad = h >> 9 & 1u, mode = h >> 6 & 3u;
	if (ver == 1 || layer != 1 || sr_i == 3)
		return 0;
	static const int br1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const int br2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static const int sr[3][3] = { { 11025, 12000, 8000 }, { 0, 0, 0 }, { 22050, 24000, 16000 } };
	int br = (ver == 3 ? br1 : br2)[br_i], r = ver == 3 ? (const int[3]){ 44100, 48000, 32000 }[sr_i] : sr[ver][sr_i];
	if (!br || !r)
		return 0;
	unsigned len = (unsigned)((ver == 3 ? 144 : 72) * br * 1000 / r + pad);
	if (len < 21 || len > 65535)
		return 0;
	*flen = len;
	*ch = mode == 3 ? 1 : 2;
	*rate = (unsigned)r;
	*samples = ver == 3 ? 1152 : 576;   /* MPEG-1 Layer III 1152, MPEG-2/2.5 576 */
	return 1;
}

static int mp3_open(struct ajm_instance *in)
{
	if (in->mp3)
		return 0;
	const AVCodec *d = avcodec_find_decoder(AV_CODEC_ID_MP3);
	AVCodecContext *c = d ? avcodec_alloc_context3(d) : NULL;
	if (!c || avcodec_open2(c, d, NULL) < 0) {
		if (c)
			avcodec_free_context(&c);
		return -1;
	}
	if (!in->pkt && !(in->pkt = av_packet_alloc())) {
		avcodec_free_context(&c);
		return -1;
	}
	if (!in->frame && !(in->frame = av_frame_alloc())) {
		avcodec_free_context(&c);
		return -1;
	}
	if (!in->pkt_buf && !(in->pkt_buf = malloc(65535 + AV_INPUT_BUFFER_PADDING_SIZE))) {
		avcodec_free_context(&c);
		return -1;
	}
	in->mp3 = c;
	return 0;
}

static uint32_t mp3_id3_size(const uint8_t *h)
{
	return (uint32_t)(h[6] & 0x7f) << 21 | (uint32_t)(h[7] & 0x7f) << 14 | (uint32_t)(h[8] & 0x7f) << 7 |
	       (uint32_t)(h[9] & 0x7f);
}

static int mp3_probe(const struct ajm_buffer *bin, unsigned nin, unsigned *ch, unsigned *rate)
{
	struct stream s;
	stream_init(&s, bin, nin);
	uint8_t h[10];
	if (s.left >= 10) {
		stream_read(&s, h, 10, 0);
		if (!memcmp(h, "ID3", 3)) {
			uint64_t total = 10 + mp3_id3_size(h);
			if (s.left < total)
				return 0;
			stream_read(&s, NULL, total, 1);
		}
	}
	for (int k = 0; k < 8192 && s.left >= 4; k++) {
		uint8_t b[4];
		unsigned fl, c, r, smp;
		stream_read(&s, b, 4, 0);
		if (mp3_header_info(b, 4, &fl, &c, &r, &smp)) {
			*ch = c;
			*rate = r;
			return 1;
		}
		stream_read(&s, NULL, 1, 1);
	}
	return 0;
}

/* title F runs codec 0 without an Initialize job: the bitstream carries the format. Open the FFmpeg
 * MP3 decoder and probe the first frame header for channels and rate. */
static int mp3_prepare(struct ajm_instance *in, const struct ajm_buffer *bin, unsigned nin)
{
	static unsigned noted, failed;
	if (mp3_open(in)) {
		if (failed++ < 4)
			printf("[ajm] MP3 decoder open failed for instance %#x\n", in->id);
		return 0;
	}
	if (!in->channels && bin && nin) {
		unsigned ch, rate;
		if (!mp3_probe(bin, nin, &ch, &rate)) {
			if (failed++ < 8) {
				uint8_t b[32] = { 0 };
				uint64_t n = bin[0].size < sizeof b ? bin[0].size : sizeof b;
				if (bin[0].ptr && n)
					memcpy(b, bin[0].ptr, (size_t)n);
				printf("[ajm] MP3 probe failed instance %#x: nin=%u size=%llu bytes:", in->id, nin,
				       (unsigned long long)bin[0].size);
				for (uint64_t k = 0; k < n && k < 24; k++)
					printf(" %02x", b[k]);
				printf("\n");
			}
			return 0;
		}
		in->channels = (int)ch;
		in->rate = rate;
	}
	if (!in->channels || !in->rate)
		return 0;
	in->initialized = 1;
	if (noted++ < 8)
		printf("[ajm] instance %#x: implicit MP3 decoder (%d channels, %u Hz, flags %#llx)\n", in->id,
		       in->channels, in->rate, (unsigned long long)in->flags);
	return 1;
}

static void mp3_run(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	int progress = 0;
	pending_out(rc);
	if (pending(rc)) {
		if (!rc->written)
			rc->result |= RES_ROOM;
		return;
	}
	while (rc->rd.left) {
		uint8_t h[10];
		if (rc->rd.left >= 10) {
			stream_read(&rc->rd, h, 10, 0);
			if (!memcmp(h, "ID3", 3)) {
				uint64_t total = 10 + mp3_id3_size(h);
				if (rc->rd.left < total) {
					rc->result |= RES_PARTIAL;
					break;
				}
				stream_read(&rc->rd, NULL, total, 1);
				rc->consumed += total;
				continue;
			}
		}
		if (rc->rd.left < 4) {
			rc->result |= RES_PARTIAL;
			break;
		}
		uint8_t hdr[4];
		unsigned flen, ch, rate, fsamples;
		stream_read(&rc->rd, hdr, 4, 0);
		if (!mp3_header_info(hdr, 4, &flen, &ch, &rate, &fsamples)) {
			stream_read(&rc->rd, NULL, 1, 1);       /* resync */
			rc->consumed += 1;
			rc->result |= RES_DATA;
			continue;
		}
		if (rc->rd.left < flen) {
			rc->result |= RES_PARTIAL;
			break;
		}
		uint64_t pcm_bytes = (uint64_t)fsamples * (size_t)in->channels * (size_t)rc->ss;
		if (rc->resampling || rs_active(in)) {
			if (rc->wr.left < (uint64_t)rc->fb) {
				rc->result |= RES_ROOM;
				break;
			}
		} else if (rc->wr.left < pcm_bytes) {
			rc->result |= RES_ROOM;
			break;
		}
		stream_read(&rc->rd, in->pkt_buf, flen, 0);
		memset(in->pkt_buf + flen, 0, AV_INPUT_BUFFER_PADDING_SIZE);
		in->pkt->data = in->pkt_buf;
		in->pkt->size = (int)flen;
		int sent = avcodec_send_packet(in->mp3, in->pkt);
		stream_read(&rc->rd, NULL, flen, 1);
		rc->consumed += flen;
		if (sent < 0) {
			rc->result |= RES_DATA;
			continue;
		}
		progress = 1;
		rc->frames++;
		int r;
		while ((r = avcodec_receive_frame(in->mp3, in->frame)) == 0) {
			if (ff_take(rc, in->frame))
				rc->result |= RES_DATA;
			av_frame_unref(in->frame);
		}
		if (r != AVERROR(EAGAIN) && r != AVERROR_EOF)
			rc->result |= RES_DATA;
		if (rc->resampling || rs_active(in))
			rs_produce(rc);
	}
	if (!progress && !rc->written && !rc->result && !rc->rd.left)
		rc->result = RES_PARTIAL;
}

/* ---- ATRAC9 (behaviour-codecs.md, "ATRAC9") ---- */

static uint32_t at9_initialize(struct ajm_instance *in, const uint8_t *p, unsigned n)
{
	if (n < 4)
		return RES_PARAM;
	if (p[0] == 0x30) {
		static unsigned noted;
		ajm_note(&noted, 4, "ATRAC9 initialize with the discrete multichannel header 0x30 is not decoded "
			 "(instance %#x); instance stays uninitialized", in->id);
		return RES_PARAM;
	}
	int vib = at9_is_vib(p);
	struct at9_info ci;
	void *h = at9_open(p, vib, &ci);
	if (!h)
		return RES_PARAM;
	if (ci.channels < 1 || ci.channels > 8 || ci.frame_samples < 1 || ci.frame_samples > 256 || ci.sf_frames < 1 ||
	    ci.sf_bytes < 1) {
		if (vib)
			atrac9_free(h);
		else
			Atrac9ReleaseHandle(h);
		return RES_PARAM;
	}
	at9_close(in);
	in->at9 = h;
	in->at9_vib = vib;
	memcpy(in->at9_cfg, p, 4);
	in->channels = ci.channels;
	in->rate = (unsigned)ci.rate;
	in->at9_frame_samples = ci.frame_samples;
	in->at9_sf_bytes = ci.sf_bytes;
	in->at9_sf_frames = ci.sf_frames;
	in->at9_pos = in->at9_frame = 0;
	free(in->at9_in);
	if (!(in->at9_in = malloc((size_t)ci.sf_bytes)))
		ajm_stop("libSceAjm: out of memory\n");
	printf("[ajm] instance %#x: ATRAC9%s, config %02x %02x %02x %02x, %d channels (block configuration %d), %d Hz, "
	       "superframes of %d bytes holding %d frames of %d samples, flags %#llx\n", in->id,
	       vib ? " (vibration, vgmstream's decoder)" : "", p[0], p[1], p[2], p[3], ci.channels, p[1] >> 1 & 7, ci.rate,
	       ci.sf_bytes, ci.sf_frames, ci.frame_samples, (unsigned long long)in->flags);
	return 0;
}

static void at9_run(struct run *rc)
{
	struct ajm_instance *in = rc->in;
	int given = rc->rd.left != 0;
	size_t frame_pcm = (size_t)in->at9_frame_samples * (size_t)rc->fb;
	int apply_total = AJM_MUTATION != 4;    /* control 4: the total not applied */
	enum { END_INPUT, END_ROOM, END_REFUSED } why = END_INPUT;
	in->pcm = grow(in->pcm, &in->pcm_cap, frame_pcm, 1);
	for (;;) {
		pending_out(rc);
		int reached = apply_total && in->total && in->segment >= in->total;
		if (in->at9_pos == 0 && rc->rd.left >= 12) {
			uint8_t h[12];
			stream_read(&rc->rd, h, 12, 0);
			if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
				static unsigned noted;
				ajm_note(&noted, 4, "ATRAC9 run input starts with a RIFF/WAVE header (instance %#x); "
					 "continuing", in->id);
			}
		}
		uint64_t need = (uint64_t)(in->at9_sf_bytes - in->at9_pos);
		if (rc->rd.left < need) {
			why = END_INPUT;
			break;
		}
		if (!reached && (rc->resampling ? rc->wr.left < (uint64_t)rc->fb : (pending(rc) || rc->wr.left < frame_pcm))) {
			why = END_ROOM;
			break;
		}
		stream_read(&rc->rd, in->at9_in, need, 0);
		int used = 0, st = at9_decode(in, rc->enc, in->at9_in, (int)need, &used);
		if (st != 0 || used <= 0 || (uint64_t)used > need) {
			/* a refused frame: the rest of its superframe is consumed, a new decoder, the job ends
			 * (behaviour-codecs.md, "Decisions") */
			stream_read(&rc->rd, NULL, need, 1);
			rc->consumed += need;
			at9_renew(in, "an ATRAC9 frame refused");
			why = END_REFUSED;
			break;
		}
#if AJM_MUTATION == 1
		used = in->at9_sf_bytes / in->at9_sf_frames;    /* control: the average, not the decoder's count */
#endif
		stream_read(&rc->rd, NULL, (uint64_t)used, 1);
		rc->consumed += (uint64_t)used;
		in->at9_pos += used;
		rc->frames++;
		if (++in->at9_frame == in->at9_sf_frames) {
			int pad = in->at9_sf_bytes - in->at9_pos;     /* the padding after the last frame */
			if (pad > 0) {
				stream_read(&rc->rd, NULL, (uint64_t)pad, 1);
				rc->consumed += (uint64_t)pad;
			}
			in->at9_pos = in->at9_frame = 0;
		}
		emit(rc, in->pcm, (size_t)in->at9_frame_samples, apply_total);
#if AJM_MUTATION == 3
		why = END_ROOM;                 /* control: one frame per job */
		break;
#endif
	}
	if (rc->resampling)
		rs_produce(rc);
	if (why == END_REFUSED) {
		rc->result = RES_DATA;
	} else if (!rc->resampling) {
		/* the PS4 probe: the result names the side that ran out */
		if (why == END_ROOM) {
			rc->result |= RES_ROOM;
		} else if (given) {
			rc->result |= RES_PARTIAL;
#if AJM_MUTATION != 2
			int reached = apply_total && in->total && in->segment >= in->total;
			if (!reached && (pending(rc) || rc->wr.left < frame_pcm))
				rc->result |= RES_ROOM;
#endif
		}
	} else {
		/* resampling (not probed; Ariel's rule) */
		if (why == END_INPUT && rc->rd.left)
			rc->result |= RES_PARTIAL;
		if (why == END_ROOM && !rc->frames && !rc->written)
			rc->result |= RES_ROOM;
	}
}

/* ---- the jobs ---- */

static void sb_result(void *sb, uint32_t result)
{
	if (!sb)
		return;         /* choice: a null sideband gets nothing */
	int32_t r[2] = { (int32_t)result, 0 };
	memcpy(sb, r, 8);
}
static void sb_stream(void *sb, uint32_t result, uint64_t consumed, uint64_t written, uint64_t decoded)
{
	if (!sb)
		return;
	int32_t r[4] = { (int32_t)result, 0, (int32_t)consumed, (int32_t)written };
	memcpy(sb, r, 16);
	memcpy((uint8_t *)sb + 16, &decoded, 8);
}

static void common_reset(struct ajm_instance *in)
{
	in->held_bytes = 0;
	rs_drop(in);
	in->decoded = in->segment = 0;
	in->skipped = 0;
}

static void log_sizes(const struct ajm_buffer *b, unsigned n)
{
	for (unsigned k = 0; k < n && k < 8; k++)
		printf("%s%llu", k ? ", " : "", (unsigned long long)b[k].size);
	if (n > 8)
		printf(" ...");
}
static uint64_t sum_sizes(const struct ajm_buffer *b, unsigned n)
{
	uint64_t s = 0;
	for (unsigned k = 0; k < n; k++)
		s += b[k].size;
	return s;
}

static void job_log(const struct ajm_instance *in, const struct rec_head *h, const uint8_t *par,
		    const struct ajm_buffer *bin, const struct ajm_buffer *bout)
{
	printf("[ajm] job: instance %#x (codec %u, flags %#llx) ", in->id, in->id >> 14, (unsigned long long)in->flags);
	switch (h->kind) {
	case K_INIT:
		printf("initialize, %u parameter bytes:", h->param_bytes);
		for (unsigned k = 0; k < h->param_bytes; k++)
			printf(" %02x", par[k]);
		break;
	case K_CLEAR:
		printf("clear context");
		break;
	case K_GAPLESS: {
		struct ajm_gapless g;
		memcpy(&g, par, 8);
		printf("set gapless decode: %s total %u, skip %u, skipped %u, reset %d", h->aux & AUX_RECORD ? "record" : "no record,",
		       g.total, g.skip, g.skipped, h->aux & AUX_RESET ? 1 : 0);
		break;
	}
	case K_RESAMPLE: {
		float r[2];
		memcpy(r, par, 8);
		printf("set resample parameters: ratio %g, change %g", r[0], r[1]);
		break;
	}
	case K_GET_RESAMPLE:
		printf("get resample info");
		break;
	default:
		printf("run, job flags %#llx, %u inputs of %llu bytes (", (unsigned long long)h->job_flags, h->nin,
		       (unsigned long long)sum_sizes(bin, h->nin));
		log_sizes(bin, h->nin);
		printf("), %u outputs of %llu bytes (", h->nout, (unsigned long long)sum_sizes(bout, h->nout));
		log_sizes(bout, h->nout);
		printf(")");
	}
	printf(", sideband %u bytes\n", sideband_bytes(h->kind));
}

static void job_initialize(struct ajm_instance *in, const uint8_t *par, unsigned n, void *sb)
{
	uint32_t r;
	rs_drop(in);    /* accepted or refused, the resampler's frames go */
	if (in->codec == CODEC_ATRAC9)
		r = at9_initialize(in, par, n);
	else if (in->codec == CODEC_OPUS)
		r = opus_initialize(in, par, n);
	else {
		static unsigned noted;
		ajm_note(&noted, 4, "initialize job for codec %u is not decoded (only ATRAC9 1 and Opus 24); "
			 "instance %#x stays uninitialized", in->codec, in->id);
		r = RES_PARAM;
	}
	if (r) {
		/* Ariel's rule for both codecs: a refused initialize leaves the instance not initialized */
		in->initialized = 0;
		in->held_bytes = 0;
		opus_close(in);
		at9_close(in);
	} else {
		/* choice: the resample ratio and change are kept */
		common_reset(in);
		in->total = in->skip = 0;
		in->initialized = 1;
	}
	sb_result(sb, r);
}

static void job_clear(struct ajm_instance *in, void *sb)
{
	common_reset(in);       /* the gapless total and skip are kept */
	if (in->initialized) {
		if (in->codec == CODEC_ATRAC9) {
#if AJM_MUTATION != 5
			at9_renew(in, "ClearContext");
#endif
		} else if (in->codec == CODEC_OPUS && in->opus) {
			avcodec_flush_buffers(in->opus);        /* choice: Opus flushes its decoder */
		} else if (in->codec == CODEC_MP3 && in->mp3) {
			avcodec_flush_buffers(in->mp3);
		}
	}
	sb_result(sb, 0);
}

static void job_run(struct ajm_instance *in, const struct ajm_buffer *bin, unsigned nin, const struct ajm_buffer *bout,
		    unsigned nout, void *sb, int log)
{
	if (!in->initialized) {
		if (in->codec == CODEC_MP3 && mp3_prepare(in, bin, nin)) {
			/* initialized from the stream itself */
		} else {
			ajm_stat_rb[0]++;
			sb_result(sb, RES_NOT_INIT);
			return;
		}
	}
	struct run rc = { .in = in, .enc = encoding_of(in) };
	static unsigned noted;
	if (rc.enc > 2) {
		/* permissive: an unknown PCM encoding flag falls back to S16 (0) */
		ajm_note(&noted, 4, "run job on instance %#x with flags %#llx asks for PCM encoding %d; using S16",
			 in->id, (unsigned long long)in->flags, rc.enc);
		rc.enc = 0;
	}
	int bad_buffer = 0;
	for (unsigned k = 0; k < nin; k++)
		if (!bin[k].ptr && bin[k].size) {
			ajm_note(&noted, 4, "run job input buffer %u has no address and %llu bytes (instance %#x); "
				 "answering RES_PARAM", k, (unsigned long long)bin[k].size, in->id);
			bad_buffer = 1;
		}
	for (unsigned k = 0; k < nout; k++)
		if (!bout[k].ptr && bout[k].size) {
			ajm_note(&noted, 4, "run job output buffer %u has no address and %llu bytes (instance %#x); "
				 "answering RES_PARAM", k, (unsigned long long)bout[k].size, in->id);
			bad_buffer = 1;
		}
	if (bad_buffer) {
		sb_stream(sb, RES_PARAM, 0, 0, in->decoded);
		if (log)
			printf("[ajm] job: instance %#x run: refused null buffer(s), result %#x\n", in->id, RES_PARAM);
		return;
	}
	rc.ss = sample_bytes(rc.enc);
	rc.fb = rc.ss * in->channels;
	stream_init(&rc.rd, bin, nin);
	stream_init(&rc.wr, bout, nout);
	uint64_t given = rc.rd.left, room = rc.wr.left;
	rc.resampling = rs_active(in);
	if (nin || nout) {
		if (in->codec == CODEC_ATRAC9)
			at9_run(&rc);
		else if (in->codec == CODEC_MP3)
			mp3_run(&rc);
		else
			opus_run(&rc);
	}
	sb_stream(sb, rc.result, rc.consumed, rc.written, in->decoded);
	if (in->codec == CODEC_MP3) {
		const char *e = getenv("ARIEL_AJM_DEBUG");
		if (e && *e && strcmp(e, "0")) {
			static unsigned dbg_jobs;
			if (__atomic_fetch_add(&dbg_jobs, 1u, __ATOMIC_RELAXED) < 160u) {
				struct timespec ts;
				clock_gettime(CLOCK_MONOTONIC, &ts);
				printf("[ajm] mp3 job %u inst=%#x t=%.4f in=%llu room=%llu consumed=%llu written=%llu "
				       "frames=%u result=%#x %dch %uHz\n", dbg_jobs, in->id,
				       (double)ts.tv_sec + (double)ts.tv_nsec / 1e9, (unsigned long long)given,
				       (unsigned long long)room, (unsigned long long)rc.consumed,
				       (unsigned long long)rc.written, rc.frames, rc.result, in->channels, in->rate);
			}
		}
	}
	if (in->codec < 32) {
		ajm_stat_runs[in->codec]++;
		ajm_stat_frames[in->codec] += rc.frames;
		ajm_stat_in[in->codec] += given;
		ajm_stat_out[in->codec] += rc.written;
	}
	for (int b = 0; b < 5; b++)
		if (rc.result & (1u << b))
			ajm_stat_rb[b]++;
	if (log)
		printf("[ajm] job: instance %#x run: %llu input bytes, %llu bytes of room -> result %#x, %u frames, consumed "
		       "%llu, produced %llu, %llu samples since the reset\n", in->id, (unsigned long long)given,
		       (unsigned long long)room, rc.result, rc.frames, (unsigned long long)rc.consumed,
		       (unsigned long long)rc.written, (unsigned long long)in->decoded);
}

/* ---- contexts, modules, instances ---- */

int sceAjmInitialize(int64_t reserved, uint32_t *context)
{
	ARIEL_CALL("%#llx, %p", (unsigned long long)reserved, (void *)context);
	if (!context)
		return AJM_E_PARAM;
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = NULL;
	for (int k = 0; k < MAX_CONTEXTS && !c; k++)
		if (!g_ctx[k].id)
			c = &g_ctx[k];
	if (!c) {
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmInitialize: %d contexts are live, Ariel's table is full", MAX_CONTEXTS);
		pthread_mutex_unlock(&g_lock);
		return AJM_E_RESOURCE;
	}
	*c = (struct ajm_context){ g_next_context++, 0, 0 };
	*context = c->id;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAjmFinalize(uint32_t context)
{
	ARIEL_CALL("%u", context);
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = context_of(context);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmFinalize: context %u is not live", context);
		return AJM_E_CONTEXT;
	}
	for (size_t k = 0; k < sizeof g_inst / sizeof g_inst[0]; k++)
		if (g_inst[k] && g_inst[k]->context == context) {
			instance_free(g_inst[k]);
			g_inst[k] = NULL;
		}
	for (int k = 0; k < MAX_BATCHES; k++)
		if (g_batch[k].id && g_batch[k].context == context)
			g_batch[k].id = 0;
	c->id = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAjmModuleRegister(uint32_t context, uint32_t codec, int64_t reserved)
{
	ARIEL_CALL("%u, %u, %#llx", context, codec, (unsigned long long)reserved);
	if (reserved)
		return AJM_E_PARAM;
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = context_of(context);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_CONTEXT;
	}
	if (codec >= 32) {
		pthread_mutex_unlock(&g_lock);
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmModuleRegister: codec %u on context %u; not registered", codec, context);
		return AJM_E_PARAM;
	}
	c->modules |= 1u << codec;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAjmModuleUnregister(uint32_t context, uint32_t codec)
{
	ARIEL_CALL("%u, %u", context, codec);
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = context_of(context);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_CONTEXT;
	}
	if (codec >= 32) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_PARAM;
	}
	if (!(c->modules >> codec & 1)) {
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmModuleUnregister: codec %u was not registered on context %u", codec,
			 context);
	}
	c->modules &= ~(1u << codec);
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAjmInstanceCreate(uint32_t context, uint32_t codec, uint64_t flags, uint32_t *instance)
{
	ARIEL_CALL("%u, %u, %#llx, %p", context, codec, (unsigned long long)flags, (void *)instance);
	if (!instance)
		return AJM_E_PARAM;
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = context_of(context);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_CONTEXT;
	}
	if (codec >= 32) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_PARAM;
	}
	if (!(c->modules >> codec & 1)) {
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmInstanceCreate: codec %u is not registered on context %u; created anyway",
			 codec, context);
	}
	if (c->instances >= MAX_INSTANCES) {
		pthread_mutex_unlock(&g_lock);
		return AJM_E_RESOURCE;
	}
	/* the next slot whose number no live instance has (behaviour.md: increasing, wrapping, never 0) */
	uint32_t id;
	for (;;) {
		uint32_t slot = g_next_slot;
		g_next_slot = slot == SLOT_MAX ? 1 : slot + 1;
		id = codec << 14 | slot;
		if (!instance_of(id))
			break;
	}
	struct ajm_instance **free_slot = NULL;
	for (size_t k = 0; k < sizeof g_inst / sizeof g_inst[0] && !free_slot; k++)
		if (!g_inst[k])
			free_slot = &g_inst[k];
	struct ajm_instance *in = calloc(1, sizeof *in);
	if (!in || !free_slot) {
		free(in);
		pthread_mutex_unlock(&g_lock);
		return AJM_E_RESOURCE;
	}
	in->id = id;
	in->context = context;
	in->codec = codec;
	in->flags = flags;
	in->ratio = 1.0f;
	*free_slot = in;
	c->instances++;
	if (codec < 32)
		ajm_stat_created[codec]++;
	*instance = id;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAjmInstanceDestroy(uint32_t context, uint32_t instance)
{
	ARIEL_CALL("%u, %#x", context, instance);
	pthread_mutex_lock(&g_lock);
	struct ajm_context *c = context_of(context);
	int r = 0;
	struct ajm_instance **s = c ? instance_slot(instance) : NULL;
	if (!c) {
		r = AJM_E_CONTEXT;
	} else if (!s || (*s)->context != context) {
		r = AJM_E_INSTANCE;
	} else {
		instance_free(*s);
		*s = NULL;
		c->instances--;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* the test's hook: 0 and the flags if the instance lives on that context, else -1 */
int ariel_ajm_instance(uint32_t context, uint32_t instance, uint64_t *flags)
{
	pthread_mutex_lock(&g_lock);
	struct ajm_instance *in = instance_of(instance);
	int r = in && in->context == context && context_of(context) ? 0 : -1;
	if (!r && flags)
		*flags = in->flags;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* ---- the builders ---- */

/* room for a record of `bytes` at the info's offset, or the refusal (nothing written) */
static int rec_room(struct ajm_info *info, uint64_t bytes, uint8_t **at)
{
	if (!info || !info->buffer)
		return AJM_E_PARAM;
	if (info->offset > info->size || info->size - info->offset < bytes)
		return AJM_E_RESOURCE;
	*at = (uint8_t *)info->buffer + info->offset;
	return 0;
}
static int rec_put(struct ajm_info *info, int kind, uint32_t instance, const void *par, unsigned par_bytes, unsigned aux,
		   const struct ajm_buffer *in, unsigned nin, const struct ajm_buffer *out, unsigned nout, void *sideband)
{
	uint64_t size = rec_size(par_bytes, nin, nout);
	uint8_t *at;
	int r = rec_room(info, size, &at);
	if (r)
		return r;
	struct rec_head h = { REC_TAG, (uint8_t)kind, (uint8_t)par_bytes, (uint8_t)aux, instance, (uint32_t)size,
			      (uint16_t)nin, (uint16_t)nout, kind == K_RUN ? JOB_SIDEBAND_STREAM : 0,
			      (uint64_t)(uintptr_t)sideband };
	memset(at, 0, (size_t)size);
	memcpy(at, &h, sizeof h);
	if (par_bytes)
		memcpy(at + 32, par, par_bytes);
	uint8_t *b = at + 32 + ((par_bytes + 7) & ~7u);
	if (nin)
		memcpy(b, in, 16 * (size_t)nin);
	if (nout)
		memcpy(b + 16 * (size_t)nin, out, 16 * (size_t)nout);
	info->offset += size;
	return 0;
}

int sceAjmBatchInitialize(void *buffer, uint64_t size, struct ajm_info *info)
{
	ARIEL_CALL_HOT("%p, %#llx, %p", buffer, (unsigned long long)size, (void *)info);
	if (!buffer || !info)
		return AJM_E_PARAM;
	*info = (struct ajm_info){ buffer, 0, size };
	return 0;
}

int sceAjmBatchJobInitialize(struct ajm_info *info, uint32_t instance, const void *params, uint64_t size, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %llu, %p", (void *)info, instance, params, (unsigned long long)size, result);
	unsigned n = params ? (unsigned)(size < INIT_KEPT ? size : INIT_KEPT) : 0;
	return rec_put(info, K_INIT, instance, params, n, 0, NULL, 0, NULL, 0, result);
}

int sceAjmBatchJobClearContext(struct ajm_info *info, uint32_t instance, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p", (void *)info, instance, result);
	return rec_put(info, K_CLEAR, instance, NULL, 0, 0, NULL, 0, NULL, 0, result);
}

int sceAjmBatchJobSetGaplessDecode(struct ajm_info *info, uint32_t instance, const struct ajm_gapless *gapless, int reset,
				   void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %d, %p", (void *)info, instance, (const void *)gapless, reset, result);
	struct ajm_gapless g = { 0, 0, 0 };
	if (gapless)
		memcpy(&g, gapless, sizeof g);
	ajm_stat_gapless++;
	static unsigned noted;
	if (__atomic_fetch_add(&noted, 1u, __ATOMIC_RELAXED) < 8)
		printf("[ajm] set gapless decode instance %#x: total %u, skip %u, reset %d\n", instance, g.total,
		       g.skip, reset);
	return rec_put(info, K_GAPLESS, instance, &g, 8, (reset ? AUX_RESET : 0) | (gapless ? AUX_RECORD : 0), NULL, 0, NULL,
		       0, result);
}

static int resample_put(struct ajm_info *info, uint32_t instance, float ratio, float change, void *result)
{
	if (!info || !info->buffer || !isfinite(ratio) || !(ratio > 0.0f) || !isfinite(change))
		return AJM_E_PARAM;
	static unsigned noted;
	if (__atomic_fetch_add(&noted, 1u, __ATOMIC_RELAXED) < 8)
		printf("[ajm] set resample parameters instance %#x: ratio %g, change %g\n", instance, (double)ratio,
		       (double)change);
	float p[2] = { ratio, change };
	return rec_put(info, K_RESAMPLE, instance, p, 8, 0, NULL, 0, NULL, 0, result);
}

int sceAjmBatchJobSetResampleParametersEx(struct ajm_info *info, uint32_t instance, float ratio, float change,
					  uint32_t flags, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %g, %g, %#x, %p", (void *)info, instance, ratio, change, flags, result);
	return resample_put(info, instance, ratio, change, result);
}

int sceAjmBatchJobSetResampleParameters(struct ajm_info *info, uint32_t instance, uint32_t flags, float ratio,
					void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %#x, %g, %p", (void *)info, instance, flags, ratio, result);
	static int said;
	if (flags && !__atomic_exchange_n(&said, 1, __ATOMIC_RELAXED))
		printf("[ajm] sceAjmBatchJobSetResampleParameters: flags %#x not used (no source knows them)\n", flags);
	return resample_put(info, instance, ratio, 0.0f, result);
}

int sceAjmBatchJobGetResampleInfo(struct ajm_info *info, uint32_t instance, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p", (void *)info, instance, result);
	return rec_put(info, K_GET_RESAMPLE, instance, NULL, 0, 0, NULL, 0, NULL, 0, result);
}

int sceAjmBatchJobDecode(struct ajm_info *info, uint32_t instance, const void *input, uint64_t input_size, void *output,
			 uint64_t output_size, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %llu, %p, %llu, %p", (void *)info, instance, input, (unsigned long long)input_size,
		       output, (unsigned long long)output_size, result);
	struct ajm_buffer i = { (void *)(uintptr_t)input, input_size }, o = { output, output_size };
	return rec_put(info, K_RUN, instance, NULL, 0, 0, &i, 1, &o, 1, result);
}

int sceAjmBatchJobDecodeSplit(struct ajm_info *info, uint32_t instance, const struct ajm_buffer *in, uint64_t nin,
			      const struct ajm_buffer *out, uint64_t nout, void *result)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %llu, %p, %llu, %p", (void *)info, instance, (const void *)in, (unsigned long long)nin,
		       (const void *)out, (unsigned long long)nout, result);
	if (!info || !info->buffer || nin > MAX_BUFFERS || nout > MAX_BUFFERS)
		return AJM_E_PARAM;
	if ((!in && nin) || (!out && nout)) {
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmBatchJobDecodeSplit: a null %s list with %llu buffers; not added",
			 !in && nin ? "input" : "output", (unsigned long long)(!in && nin ? nin : nout));
		return AJM_E_PARAM;
	}
	return rec_put(info, K_RUN, instance, NULL, 0, 0, in, (unsigned)nin, out, (unsigned)nout, result);
}

int sceAjmBatchJobGetStatistics(struct ajm_info *info, float interval, void *result)
{
	ARIEL_CALL("%p, %g, %p", (void *)info, interval, result);
	/* no source has the statistics record: permissive, add nothing and answer 0 */
	static unsigned noted;
	ajm_note(&noted, 4, "sceAjmBatchJobGetStatistics: no statistics record is known; answered 0");
	return 0;
}

/* ---- start, wait, cancel ---- */

/* the record at `off` as the builders wrote it; 0 when malformed (noted, skipped permissively) */
static int rec_check(const uint8_t *base, uint64_t off, uint64_t end, struct rec_head *h)
{
	const char *bad = NULL;
	if (end - off < sizeof *h) {
		bad = "cut short";
	} else {
		memcpy(h, base + off, sizeof *h);
		int k = h->kind;
		if (h->tag != REC_TAG || k < K_INIT || k > K_RUN)
			bad = "not a record of Ariel's builders";
#if AJM_MUTATION != 7
		else if (h->size != rec_size(h->param_bytes, h->nin, h->nout) || h->size > end - off)
			bad = "its size does not match";
#endif
		else if ((k == K_INIT && (h->param_bytes > INIT_KEPT || h->nin || h->nout)) ||
			 ((k == K_CLEAR || k == K_GET_RESAMPLE) && (h->param_bytes || h->nin || h->nout)) ||
			 ((k == K_GAPLESS || k == K_RESAMPLE) && (h->param_bytes != 8 || h->nin || h->nout)) ||
			 (k == K_RUN && (h->param_bytes || h->nin > MAX_BUFFERS || h->nout > MAX_BUFFERS)))
			bad = "its fields do not fit its kind";
		else if ((k == K_RUN) != (h->job_flags == JOB_SIDEBAND_STREAM))
			bad = "job flags Ariel's builders do not set";
	}
	if (bad) {
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmBatchStart: the record at offset %#llx of the batch is malformed (%s); "
			 "stopped reading the batch there (permissive)", (unsigned long long)off, bad);
		return 0;
	}
	return 1;
}

static void batch_run(const uint8_t *base, uint64_t end)
{
	struct rec_head h;
	uint64_t valid_end = 0;
	while (valid_end < end) {
		if (!rec_check(base, valid_end, end, &h) || !h.size)
			break;
		valid_end += h.size;
	}
	for (uint64_t off = 0; off < valid_end; off += h.size) {
		rec_check(base, off, valid_end, &h);
		const uint8_t *par = base + off + 32;
		struct ajm_buffer bin[MAX_BUFFERS], bout[MAX_BUFFERS];
		const uint8_t *b = par + ((h.param_bytes + 7u) & ~7u);
		memcpy(bin, b, 16 * (size_t)h.nin);
		memcpy(bout, b + 16 * (size_t)h.nin, 16 * (size_t)h.nout);
		void *sb = (void *)(uintptr_t)h.sideband;
		/* choice: a job's instance is looked up by its number alone */
		struct ajm_instance *in = instance_of(h.instance);
		if (!in) {
			sb_result(sb, RES_PARAM);
			continue;
		}
		int log = in->logged < LOG_JOBS_INST && g_logged < LOG_JOBS_ALL;
		if (log) {
			in->logged++;
			g_logged++;
			job_log(in, &h, par, bin, bout);
		}
		switch (h.kind) {
		case K_INIT:
			job_initialize(in, par, h.param_bytes, sb);
			break;
		case K_CLEAR:
			job_clear(in, sb);
			break;
		case K_GAPLESS: {
			struct ajm_gapless g;
			memcpy(&g, par, 8);
			in->total = g.total;    /* choice: the record's skipped field is not read */
			in->skip = g.skip;
			if (h.aux & AUX_RESET)
				in->skipped = 0, in->segment = 0, in->decoded = 0;
			sb_result(sb, 0);
			break;
		}
		case K_RESAMPLE: {
			float r[2];
			memcpy(r, par, 8);
			in->ratio = r[0];
			in->change = r[1];
			ajm_stat_resample++;
			sb_result(sb, 0);
			break;
		}
		case K_GET_RESAMPLE:
			if (sb) {
				struct { int32_t result, internal; float ratio; int32_t samples; uint32_t reserved[8]; } ri;
				memset(&ri, 0, sizeof ri);
				ri.ratio = in->ratio;
				size_t held = in->channels ? in->held_bytes / ((size_t)sample_bytes(encoding_of(in)) *
									      (size_t)in->channels) : 0;
				ri.samples = (int32_t)(held + in->q_frames);
				memcpy(sb, &ri, sizeof ri);
			}
			break;
		default:
			job_run(in, bin, h.nin, bout, h.nout, sb, log);
		}
	}
}

int sceAjmBatchStart(uint32_t context, const struct ajm_info *info, int priority, struct ajm_batch_error *error,
		     uint32_t *batch)
{
	ARIEL_CALL_HOT("%u, %p, %d, %p, %p", context, (const void *)info, priority, (void *)error, (void *)batch);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!context_of(context))
		r = AJM_E_CONTEXT;
	else if (!info || !batch || !info->buffer || info->offset > info->size)
		r = AJM_E_PARAM;
#if AJM_MUTATION == 8
	else if (priority < 20)
		r = (int)0x8093000E;    /* control: the third-party range claim (behaviour.md, "Console facts") */
#endif
	if (r) {
		pthread_mutex_unlock(&g_lock);
		return r;
	}
	struct ajm_batch *bt = NULL;
	for (int k = 0; k < MAX_BATCHES && !bt; k++)
		if (!g_batch[k].id)
			bt = &g_batch[k];
	if (!bt) {
		/* permissive: reuse the oldest batch slot instead of stopping the run */
		bt = &g_batch[0];
		static unsigned noted;
		ajm_note(&noted, 4, "sceAjmBatchStart: %d batches live; reusing the oldest slot", MAX_BATCHES);
	}
	/* any priority is accepted and not used: shipped titles pass 10 to 0x5a; an empty batch runs
	 * nothing and is numbered like any other (behaviour.md, Start) */
	batch_run((const uint8_t *)info->buffer, info->offset);
	ajm_stat_batches++;
	ajm_stats_line();
	if (error)
		memset(error, 0, sizeof *error);
	bt->id = g_next_batch++;
	if (!g_next_batch)
		g_next_batch = 1;
	bt->context = context;
	*batch = bt->id;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

static struct ajm_batch *batch_of(uint32_t context, uint32_t id)
{
	for (int k = 0; k < MAX_BATCHES; k++)
		if (id && g_batch[k].id == id && g_batch[k].context == context)
			return &g_batch[k];
	return NULL;
}

int sceAjmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout, struct ajm_batch_error *error)
{
	ARIEL_CALL_HOT("%u, %u, %#x, %p", context, batch, timeout, (void *)error);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	struct ajm_batch *b = NULL;
	if (!context_of(context))
		r = AJM_E_CONTEXT;
	else if (!(b = batch_of(context, batch)))
		r = AJM_E_BATCH;
	else {
		b->id = 0;
		if (error)
			memset(error, 0, sizeof *error);
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceAjmBatchCancel(uint32_t context, uint32_t batch)
{
	ARIEL_CALL("%u, %u", context, batch);
	pthread_mutex_lock(&g_lock);
	int r = !context_of(context) ? AJM_E_CONTEXT : batch_of(context, batch) ? 0 : AJM_E_BATCH;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceAjmBatchErrorDump(const struct ajm_info *info, const struct ajm_batch_error *error)
{
	ARIEL_CALL("%p, %p", (const void *)info, (const void *)error);
	if (!error)
		printf("[ajm] batch error dump: no record\n");
	else
		printf("[ajm] batch error dump: code %#x, job %p, offset %#x, return address %p\n", (unsigned)error->code,
		       error->job, error->offset, error->ra);
	return 0;
}
