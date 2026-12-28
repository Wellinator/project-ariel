// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/ajm.c's implicit MP3 path (codec 0, a title's stream
 * codec). The stream is the embedded synthetic vector in test_ajm_mp3_frames.h (8 MPEG-1
 * Layer III frames, 32 kHz mono, LAME VBR q2, varying frame sizes). Four frames (1080 bytes,
 * 4608 samples) are a codec-0 job's shape: 9216 bytes of S16 mono output. The test
 * decodes the same frames with FFmpeg's mp3float decoder as the reference and compares every
 * S16 sample exactly with the library's output.
 *
 * Cases:
 *  - a first job of four frames (1080 bytes input, 9216 bytes output) on an uninitialized
 *    instance: implicit decoder setup from the stream header, 4608 samples, exact PCM;
 *  - a second four-frame job on the same instance: decoder state continues (bit reservoir);
 *  - a job whose input ends 100 bytes into a frame: RES_PARTIAL, only whole frames consumed;
 *    the next job starting at the consumed offset decodes the rest;
 *  - a four-byte (header-only) first job: initializes, RES_PARTIAL, consumes nothing;
 *  - an ID3v2 header before four frames: skipped and counted in consumed;
 *  - no output room: RES_ROOM, nothing consumed; the next job with room decodes normally;
 *  - room for one frame out of four: only the first frame consumed/written (RES_ROOM), the next
 *    job from the consumed offset decodes the remaining three; the PCM is the reference's;
 *  - after ClearContext a pooled instance detects the next stream's format: mono, stereo, mono
 *    again (the stereo vector is the synthetic 4-frame MPEG-1 Layer III 32 kHz stereo header in
 *    test_ajm_mp3_stereo.h), each compared exactly with FFmpeg's decode;
 *  - a later job on the same instance without ClearContext changes mono to stereo and back;
 *  - an ID3v2 tag of 300 bytes cut across three jobs is consumed across them, then the frames
 *    decode;
 *  - a false sync header (a valid header whose next header is garbage) is skipped, and the real
 *    frames after it decode.
 * Controls (test_ajm_mp3_m1..m3): 1 forgets the rest of an ID3 tag between jobs, 2 keeps the
 * first format across ClearContext, 3 keeps the first format when a later stream changes it.
 * Exit 0 = every expectation held.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>

#include "process.h"

#include "test_ajm_mp3_frames.h"
#include "test_ajm_mp3_stereo.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

/* the title-visible AJM structures and calls (as in test_ajm.c) */
struct binfo { void *buffer; uint64_t offset, size; };
struct bbuf { void *ptr; uint64_t size; };
struct berr { int32_t code; const void *job; uint32_t cmd_offset; const void *job_ra; };
struct res8 { int32_t result, internal; };
struct dres { int32_t result, internal, consumed, produced; uint64_t total; uint8_t guard[8]; };

int sceAjmInitialize(int64_t reserved, uint32_t *context);
int sceAjmFinalize(uint32_t context);
int sceAjmModuleRegister(uint32_t context, uint32_t codec, int64_t reserved);
int sceAjmInstanceCreate(uint32_t context, uint32_t codec, uint64_t flags, uint32_t *instance);
int sceAjmBatchInitialize(void *buffer, uint64_t size, struct binfo *info);
int sceAjmBatchJobClearContext(struct binfo *info, uint32_t instance, void *result);
int sceAjmBatchJobDecode(struct binfo *info, uint32_t instance, const void *input, uint64_t input_size,
			 void *output, uint64_t output_size, void *result);
int sceAjmBatchStart(uint32_t context, const struct binfo *info, int priority, struct berr *error, uint32_t *batch);
int sceAjmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout, struct berr *error);

#define RES_NOT_INIT 0x1u
#define RES_DATA     0x2u
#define RES_PARAM    0x4u
#define RES_PARTIAL  0x8u
#define RES_ROOM     0x10u

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

/* ---- the test vector's frame boundaries ---- */

static unsigned mp3_frame_len(const uint8_t *p)
{
	uint32_t h = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
	if ((h & 0xffe00000u) != 0xffe00000u)
		return 0;
	unsigned ver = h >> 19 & 3u, layer = h >> 17 & 3u, bri = h >> 12 & 0xfu, sri = h >> 10 & 3u, pad = h >> 9 & 1u;
	if (ver != 3 || layer != 1 || sri >= 3)
		return 0;
	static const int br[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const int sr[3] = { 44100, 48000, 32000 };
	if (!br[bri] || !sr[sri])
		return 0;
	return (unsigned)(144 * br[bri] * 1000 / sr[sri] + pad);
}

static size_t g_off[9];         /* frame offsets, eight mono frames */
static size_t g_soff[5];        /* frame offsets, four stereo frames */
static int16_t g_ref[8 * 1152];
static int16_t g_sref[4 * 1152 * 2];

/* the test's own FFmpeg mp3float decode of frames, S16 interleaved, through the library's scale */
static int ref_decode_frames(const uint8_t *data, const size_t *off, int frames, int want_ch, int16_t *out, size_t cap)
{
	const AVCodec *d = avcodec_find_decoder(AV_CODEC_ID_MP3);
	AVCodecContext *c = d ? avcodec_alloc_context3(d) : NULL;
	if (!c || avcodec_open2(c, d, NULL) < 0)
		return -1;
	static uint8_t padded[4096 + AV_INPUT_BUFFER_PADDING_SIZE];
	AVPacket *p = av_packet_alloc();
	AVFrame *f = av_frame_alloc();
	size_t at = 0;
	int err = 0;
	for (int k = 0; k < frames && !err; k++) {
		size_t n = off[k + 1] - off[k];
		if (n > sizeof padded - AV_INPUT_BUFFER_PADDING_SIZE) {
			err = 1;
			break;
		}
		memset(padded, 0, sizeof padded);
		memcpy(padded, data + off[k], n);
		p->data = padded;
		p->size = (int)n;
		if (avcodec_send_packet(c, p) < 0) {
			err = 1;
			break;
		}
		int r;
		while ((r = avcodec_receive_frame(c, f)) == 0) {
			if (f->format != AV_SAMPLE_FMT_FLTP || f->ch_layout.nb_channels != want_ch) {
				err = 1;
				break;
			}
			for (int i = 0; i < f->nb_samples; i++)
				for (int ch = 0; ch < want_ch; ch++) {
					if (at >= cap) {
						err = 1;
						break;
					}
					double v = ((const float *)(const void *)f->extended_data[ch])[i] * 32768.0;
					double q = nearbyint(v);
					out[at++] = (int16_t)(q < -32768.0 ? -32768.0 : q > 32767.0 ? 32767.0 : q);
				}
			av_frame_unref(f);
		}
		if (r != AVERROR(EAGAIN) && r != AVERROR_EOF)
			err = 1;
	}
	av_frame_free(&f);
	av_packet_free(&p);
	avcodec_free_context(&c);
	return err ? -1 : (int)at;
}

static int ref_decode(void)
{
	printf("[mp3] reference decoder: FFmpeg AV_CODEC_ID_MP3\n");
	return ref_decode_frames(g_mp3_test, g_off, 8, 1, g_ref, sizeof g_ref / sizeof g_ref[0]);
}

/* ---- the library under test ---- */

static uint8_t g_bb[4096] __attribute__((aligned(64)));
static struct binfo g_bi;
static uint32_t g_c;

static void begin(void) { sceAjmBatchInitialize(g_bb, sizeof g_bb, &g_bi); }
static int run(void)
{
	uint32_t b = 0;
	struct berr e;
	int r = sceAjmBatchStart(g_c, &g_bi, 0x28, &e, &b);
	return r ? r : sceAjmBatchWait(g_c, b, 0xffffffff, &e);
}
static struct dres decode(uint32_t inst, const void *in, uint64_t n, void *out, uint64_t room)
{
	struct dres r;
	memset(&r, 0xaa, sizeof r);
	begin();
	if (sceAjmBatchJobDecode(&g_bi, inst, in, n, out, room, &r) || run())
		r.result = -2;
	return r;
}

static int clear_ctx(uint32_t inst)
{
	struct res8 r = { -1, -1 };
	begin();
	sceAjmBatchJobClearContext(&g_bi, inst, &r);
	return run() ? -2 : r.result;
}

static long pcm_bad(const void *out, const int16_t *ref, size_t n, int *maxd)
{
	const int16_t *got = out;
	long bad = 0;
	int mx = 0;
	for (size_t i = 0; i < n; i++) {
		int d = abs((int)got[i] - (int)ref[i]);
		if (d) {
			bad++;
			if (d > mx)
				mx = d;
		}
	}
	if (maxd)
		*maxd = mx;
	return bad;
}

static int guard_unchanged(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i] != 0xaa)
			return 0;
	return 1;
}

static void report_pcm(const char *what, const void *out, const int16_t *ref, size_t n)
{
	int mx = 0;
	long bad = pcm_bad(out, ref, n, &mx);
	printf("[mp3] %s: %ld of %zu samples differ, max %d S16 steps\n", what, bad, n, mx);
	expect(what, bad, 0);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* the vector's frame boundaries */
	size_t at = 0;
	for (int k = 0; k < 8; k++) {
		g_off[k] = at;
		unsigned l = at + 4 <= sizeof g_mp3_test ? mp3_frame_len(g_mp3_test + at) : 0;
		if (!l) {
			printf("[bad] test vector: no MP3 frame at offset %zu\n", at);
			return 1;
		}
		at += l;
	}
	g_off[8] = at;
	expect("test vector: 8 frames parsed to the vector's end", (long long)g_off[8], (long long)sizeof g_mp3_test);
	size_t sat = 0;
	for (int k = 0; k < 4; k++) {
		g_soff[k] = sat;
		unsigned l = sat + 4 <= sizeof g_mp3_stereo ? mp3_frame_len(g_mp3_stereo + sat) : 0;
		if (!l) {
			printf("[bad] stereo test vector: no MP3 frame at offset %zu\n", sat);
			return 1;
		}
		sat += l;
	}
	g_soff[4] = sat;
	expect("stereo test vector: 4 frames parsed to the vector's end", (long long)g_soff[4],
	       (long long)sizeof g_mp3_stereo);
	int ref_n = ref_decode();
	expect("FFmpeg mp3float reference: 8 * 1152 samples", ref_n, 8 * 1152);
	int sref_n = ref_decode_frames(g_mp3_stereo, g_soff, 4, 2, g_sref, sizeof g_sref / sizeof g_sref[0]);
	expect("FFmpeg mp3float reference: 4 * 1152 stereo samples", sref_n, 4 * 1152 * 2);
	if (g_bad)
		return 1;
	printf("[mp3] vector: %zu bytes, frames %zu %zu %zu %zu %zu %zu %zu %zu\n", sizeof g_mp3_test,
	       g_off[1] - g_off[0], g_off[2] - g_off[1], g_off[3] - g_off[2], g_off[4] - g_off[3],
	       g_off[5] - g_off[4], g_off[6] - g_off[5], g_off[7] - g_off[6], g_off[8] - g_off[7]);

	uint32_t ctx = 0;
	expect("sceAjmInitialize", sceAjmInitialize(0, &ctx), 0);
	expect("register codec 0", sceAjmModuleRegister(ctx, 0, 0), 0);
	g_c = ctx;

	/* 1. A four-frame job on a fresh instance, then a second four-frame job (state carries). */
	uint32_t in1 = 0, in2 = 0;
	expect("instance 1 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in1), 0);
	uint8_t out1[9216 + 64] __attribute__((aligned(64)));
	memset(out1, 0xaa, sizeof out1);
	struct dres d = decode(in1, g_mp3_test, g_off[4], out1, 9216);
	printf("[mp3] job1: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed, d.produced,
	       (unsigned long long)d.total);
	expect("job1 result", d.result, 0);
	expect("job1 consumed four frames", d.consumed, (long long)g_off[4]);
	expect("job1 produced 9216 bytes", d.produced, 9216);
	expect("job1 samples decoded", (long long)d.total, 4 * 1152);
	expect("job1 guard after the output untouched", guard_unchanged(out1 + 9216, 64), 1);
	report_pcm("job1 PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	memset(out1, 0xaa, sizeof out1);
	d = decode(in1, g_mp3_test + g_off[4], g_off[8] - g_off[4], out1, 9216);
	printf("[mp3] job2: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed, d.produced,
	       (unsigned long long)d.total);
	expect("job2 result", d.result, 0);
	expect("job2 consumed four frames", d.consumed, (long long)(g_off[8] - g_off[4]));
	expect("job2 produced 9216 bytes", d.produced, 9216);
	expect("job2 running sample count", (long long)d.total, 8 * 1152);
	expect("job2 guard after the output untouched", guard_unchanged(out1 + 9216, 64), 1);
	report_pcm("job2 PCM equals FFmpeg's (decoder state carried)", out1, g_ref + 4 * 1152, 4 * 1152);

	/* 2. A job cut 100 bytes into a frame: RES_PARTIAL, only whole frames consumed. */
	expect("instance 2 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in2), 0);
	uint8_t partial[4096] __attribute__((aligned(64)));
	size_t pn = g_off[2] + 100;
	memcpy(partial, g_mp3_test, pn);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in2, partial, pn, out1, 9216);
	printf("[mp3] partial job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed, d.produced,
	       (unsigned long long)d.total);
	expect("partial job result is RES_PARTIAL", d.result, RES_PARTIAL);
	expect("partial job consumed two frames", d.consumed, (long long)g_off[2]);
	expect("partial job produced two frames", d.produced, 2 * 2304);
	expect("partial job samples decoded", (long long)d.total, 2 * 1152);
	report_pcm("partial job PCM equals FFmpeg's", out1, g_ref, 2 * 1152);

	uint8_t out2[4608 + 64] __attribute__((aligned(64)));
	memset(out2, 0xaa, sizeof out2);
	d = decode(in2, g_mp3_test + g_off[2], g_off[4] - g_off[2], out2, 4608);
	printf("[mp3] rest job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed, d.produced,
	       (unsigned long long)d.total);
	expect("rest job result", d.result, 0);
	expect("rest job consumed two frames", d.consumed, (long long)(g_off[4] - g_off[2]));
	expect("rest job produced two frames", d.produced, 2 * 2304);
	expect("rest job samples decoded", (long long)d.total, 4 * 1152);
	report_pcm("rest job PCM equals FFmpeg's", out2, g_ref + 2 * 1152, 2 * 1152);

	/* 3. A header-only first job initializes the decoder and consumes nothing. */
	uint32_t in3 = 0;
	expect("instance 3 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in3), 0);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in3, g_mp3_test, 4, out1, 9216);
	printf("[mp3] header-only job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("header-only job result is RES_PARTIAL", d.result, RES_PARTIAL);
	expect("header-only job consumed nothing", d.consumed, 0);
	expect("header-only job produced nothing", d.produced, 0);
	expect("header-only job decoded no samples", (long long)d.total, 0);
	expect("header-only job output untouched", guard_unchanged(out1, 9216), 1);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in3, g_mp3_test, g_off[4], out1, 9216);
	expect("after header-only job the four frames decode", d.result, 0);
	expect("... consumed all four frames", d.consumed, (long long)g_off[4]);
	expect("... produced 9216 bytes", d.produced, 9216);
	report_pcm("PCM after header-only job equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 4. An ID3v2 tag before the frames is skipped and counted in consumed. */
	uint32_t in4 = 0;
	expect("instance 4 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in4), 0);
	uint8_t with_id3[16 + sizeof g_mp3_test];
	size_t id3_n = 10;
	memcpy(with_id3, "ID3\x04\x00\x00\x00\x00\x00\x00", 10);
	memcpy(with_id3 + id3_n, g_mp3_test, g_off[4]);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in4, with_id3, id3_n + g_off[4], out1, 9216);
	printf("[mp3] id3 job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed, d.produced,
	       (unsigned long long)d.total);
	expect("ID3 job result", d.result, 0);
	expect("ID3 job consumed tag + four frames", d.consumed, (long long)(id3_n + g_off[4]));
	expect("ID3 job produced 9216 bytes", d.produced, 9216);
	expect("ID3 job decoded 4608 samples", (long long)d.total, 4 * 1152);
	report_pcm("ID3 job PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 5. No room: RES_ROOM and nothing consumed; the next job with room decodes normally. */
	uint32_t in5 = 0;
	expect("instance 5 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in5), 0);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in5, g_mp3_test, g_off[4], out1, 0);
	printf("[mp3] no-room job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("no-room job asks for room", d.result, RES_ROOM);
	expect("no-room job consumed nothing", d.consumed, 0);
	expect("no-room job produced nothing", d.produced, 0);
	expect("no-room job decoded no samples", (long long)d.total, 0);
	expect("no-room job output untouched", guard_unchanged(out1, 9216), 1);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in5, g_mp3_test, g_off[4], out1, 9216);
	expect("job with room after no-room job result", d.result, 0);
	expect("... consumed four frames", d.consumed, (long long)g_off[4]);
	expect("... produced 9216 bytes", d.produced, 9216);
	report_pcm("PCM after no-room job equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 6. Room for one frame of four: RES_ROOM after one frame; the rest from consumed. */
	uint32_t in6 = 0;
	expect("instance 6 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in6), 0);
	uint8_t small[2304 + 64] __attribute__((aligned(64)));
	memset(small, 0xaa, sizeof small);
	d = decode(in6, g_mp3_test, g_off[4], small, 2304);
	printf("[mp3] one-frame-room job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("one-frame-room job asks for room", d.result & RES_ROOM, RES_ROOM);
	expect("one-frame-room job consumed one frame", d.consumed, (long long)g_off[1]);
	expect("one-frame-room job produced one frame", d.produced, 2304);
	expect("one-frame-room job samples decoded", (long long)d.total, 1152);
	expect("one-frame-room guard untouched", guard_unchanged(small + 2304, 64), 1);
	report_pcm("one-frame-room PCM equals FFmpeg's", small, g_ref, 1152);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in6, g_mp3_test + g_off[1], g_off[4] - g_off[1], out1, 3 * 2304);
	printf("[mp3] remaining-three job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("remaining-three job result", d.result, 0);
	expect("remaining-three job consumed three frames", d.consumed, (long long)(g_off[4] - g_off[1]));
	expect("remaining-three job produced three frames", d.produced, 3 * 2304);
	expect("remaining-three job running samples", (long long)d.total, 4 * 1152);
	report_pcm("remaining-three PCM equals FFmpeg's", out1, g_ref + 1152, 3 * 1152);

	/* 7. After ClearContext a pooled instance detects the next stream's format:
	 * mono -> stereo -> mono, each exact against FFmpeg's decode. */
	uint32_t in7 = 0;
	expect("instance 7 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in7), 0);
	uint8_t outS[18432 + 64] __attribute__((aligned(64)));
	memset(out1, 0xaa, sizeof out1);
	d = decode(in7, g_mp3_test, g_off[4], out1, 9216);
	expect("pooled: first mono job result", d.result, 0);
	expect("pooled: first mono job produced", d.produced, 9216);
	report_pcm("pooled: first mono PCM equals FFmpeg's", out1, g_ref, 4 * 1152);
	expect("pooled: ClearContext after mono", clear_ctx(in7), 0);
	memset(outS, 0xaa, sizeof outS);
	d = decode(in7, g_mp3_stereo, g_soff[4], outS, 18432);
	printf("[mp3] pooled stereo: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("pooled: stereo after ClearContext result", d.result, 0);
	expect("pooled: stereo after ClearContext consumed four frames", d.consumed, (long long)g_soff[4]);
	expect("pooled: stereo after ClearContext produced 18432 bytes", d.produced, 18432);
	report_pcm("pooled: stereo PCM equals FFmpeg's", outS, g_sref, 4 * 1152 * 2);
	expect("pooled: ClearContext after stereo", clear_ctx(in7), 0);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in7, g_mp3_test, g_off[4], out1, 9216);
	expect("pooled: mono after stereo result", d.result, 0);
	expect("pooled: mono after stereo produced 9216", d.produced, 9216);
	report_pcm("pooled: mono after stereo PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 8. A later job on the same instance without ClearContext changes the format:
	 * mono -> stereo -> mono, each exact against FFmpeg's decode. */
	uint32_t in8 = 0;
	expect("instance 8 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in8), 0);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in8, g_mp3_test, g_off[4], out1, 9216);
	expect("changed stream: first mono result", d.result, 0);
	report_pcm("changed stream: first mono PCM equals FFmpeg's", out1, g_ref, 4 * 1152);
	memset(outS, 0xaa, sizeof outS);
	d = decode(in8, g_mp3_stereo, g_soff[4], outS, 18432);
	printf("[mp3] changed stream stereo: result %#x consumed %d produced %d samples %llu\n", d.result,
	       d.consumed, d.produced, (unsigned long long)d.total);
	expect("changed stream: stereo result", d.result, 0);
	expect("changed stream: stereo consumed four frames", d.consumed, (long long)g_soff[4]);
	expect("changed stream: stereo produced 18432 bytes", d.produced, 18432);
	report_pcm("changed stream: stereo PCM equals FFmpeg's", outS, g_sref, 4 * 1152 * 2);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in8, g_mp3_test, g_off[4], out1, 9216);
	expect("changed stream: mono again result", d.result, 0);
	expect("changed stream: mono again produced 9216", d.produced, 9216);
	report_pcm("changed stream: mono again PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 9. A 300-byte ID3v2 tag cut across three jobs: the tag's bytes are consumed across jobs,
	 * then the four frames after it decode exactly. */
	uint32_t in9 = 0;
	expect("instance 9 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in9), 0);
	static uint8_t tagged[310 + 1080];
	memset(tagged, 'A', 310);
	static const uint8_t id3hdr[10] = { 'I', 'D', '3', 4, 0, 0, 0, 0, 2, 0x2c };      /* size 300 */
	memcpy(tagged, id3hdr, 10);
	memcpy(tagged + 310, g_mp3_test, g_off[4]);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in9, tagged, 100, out1, 9216);
	expect("id3-span job1 result is RES_PARTIAL", d.result, RES_PARTIAL);
	expect("id3-span job1 consumed 100 tag bytes", d.consumed, 100);
	expect("id3-span job1 wrote nothing", d.produced, 0);
	d = decode(in9, tagged + 100, 100, out1, 9216);
	expect("id3-span job2 result is RES_PARTIAL", d.result, RES_PARTIAL);
	expect("id3-span job2 consumed 100 tag bytes", d.consumed, 100);
	expect("id3-span job2 wrote nothing", d.produced, 0);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in9, tagged + 200, 110 + g_off[4], out1, 9216);
	printf("[mp3] id3-span job3: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("id3-span job3 result", d.result, 0);
	expect("id3-span job3 consumed the tag rest and four frames", d.consumed, 110 + (long long)g_off[4]);
	expect("id3-span job3 produced 9216 bytes", d.produced, 9216);
	report_pcm("id3-span PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	/* 10. A false sync header (a valid header whose next header is garbage) is skipped; the real
	 * frames after it decode. */
	uint32_t in10 = 0;
	expect("instance 10 (codec 0, S16)", sceAjmInstanceCreate(ctx, 0, 0x1, &in10), 0);
	static uint8_t false_in[4 + 900 + 1080];
	memset(false_in, 0, sizeof false_in);
	memcpy(false_in, g_mp3_stereo, 4);      /* stereo header, its frame length is 864 */
	memcpy(false_in + 4 + 900, g_mp3_test, g_off[4]);
	memset(out1, 0xaa, sizeof out1);
	d = decode(in10, false_in, sizeof false_in, out1, 9216);
	printf("[mp3] false-sync job: result %#x consumed %d produced %d samples %llu\n", d.result, d.consumed,
	       d.produced, (unsigned long long)d.total);
	expect("false-sync job result is RES_DATA", d.result, RES_DATA);
	expect("false-sync job consumed the junk and four frames", d.consumed, (long long)(4 + 900 + g_off[4]));
	expect("false-sync job produced 9216 bytes", d.produced, 9216);
	report_pcm("false-sync PCM equals FFmpeg's", out1, g_ref, 4 * 1152);

	expect("sceAjmFinalize", sceAjmFinalize(ctx), 0);
	printf("[test_ajm_mp3] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
