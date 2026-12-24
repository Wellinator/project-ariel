// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/ajm.c against research/libSceAjm-spec.md: contexts,
 * codec modules and instances, then the batches (the builders, start / wait / cancel, the jobs and
 * the Opus decode). Run by `make -C system check`. Exit 0 = every expectation held and the controls
 * failed as they must.
 *
 * The Opus stream is made here, by FFmpeg's libopus encoder (two sines, 20 ms packets): no title
 * data. What the library decodes is compared with two decodes made by the test itself:
 *   - FFmpeg's own Opus decoder (the one the library uses) on the same packets, rounded to S16 the
 *     same way: tolerance 0, it is the same arithmetic; this judges the library's work around the
 *     decoder (packet framing, split buffers, held samples, gapless counts), not the decoder;
 *   - libopus' decoder (another implementation): OPUS_TOL S16 steps. Opus decoders are not
 *     bit-exact with each other (RFC 6716 section 6 judges a decoder by a quality measure); the
 *     largest difference this stream gave was measured, printed by the test, and the bound is
 *     that with room (see OPUS_TOL). This judges that what comes out is the decoded sound.
 * The resampler (its design is the library's choice, research/libSceAjm-spec/behaviour.md): its
 * output is judged as behaviour, against the test's own decode: the number of output frames is the
 * decoded frames / ratio within RS_TOL frames, a frame that falls on a decoded frame equals it, and
 * every frame is the linear interpolation of its two neighbours within 0.5 S16 step (the library's
 * design: output frame k at decoded position k * ratio, the position and the interpolation exact
 * in double at ratio 1.5; what is left is the rounding of the interpolated value to S16, at most
 * half a step).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

int sceAjmInitialize(int64_t reserved, uint32_t *context);
int sceAjmFinalize(uint32_t context);
int sceAjmModuleRegister(uint32_t context, uint32_t codec, int64_t reserved);
int sceAjmModuleUnregister(uint32_t context, uint32_t codec);
int sceAjmInstanceCreate(uint32_t context, uint32_t codec, uint64_t flags, uint32_t *instance);
int sceAjmInstanceDestroy(uint32_t context, uint32_t instance);
int ariel_ajm_instance(uint32_t context, uint32_t instance, uint64_t *flags);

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

/* the exit status of f(a, b) run in a child (7 = the run stopped) */
static int stops(int (*f)(uint32_t, uint32_t), uint32_t a, uint32_t b)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(f(a, b) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int reg3(uint32_t c, uint32_t codec) { return sceAjmModuleRegister(c, codec, 0); }
static int create2(uint32_t c, uint32_t codec) { uint32_t i; return sceAjmInstanceCreate(c, codec, 0, &i); }
static int fin(uint32_t c, uint32_t unused) { return sceAjmFinalize(c); }

/* ---- batches ---- */

struct binfo { void *buffer; uint64_t offset, size; };
struct bbuf { void *ptr; uint64_t size; };
struct berr { int32_t code; const void *job; uint32_t cmd_offset; const void *job_ra; };
struct res8 { int32_t result, internal; };
struct dres { int32_t result, internal, consumed, produced; uint64_t total; uint8_t guard[8]; };
struct rres { int32_t result, internal; float ratio; int32_t samples; uint32_t reserved[8]; };
struct gapless { uint32_t total; uint16_t skip, skipped; };

int sceAjmBatchInitialize(void *buffer, uint64_t size, struct binfo *info);
int sceAjmBatchJobInitialize(struct binfo *info, uint32_t instance, const void *param, uint64_t size, void *result);
int sceAjmBatchJobClearContext(struct binfo *info, uint32_t instance, void *result);
int sceAjmBatchJobSetGaplessDecode(struct binfo *info, uint32_t instance, const void *gapless, int reset, void *result);
int sceAjmBatchJobSetResampleParametersEx(struct binfo *info, uint32_t instance, float ratio, float change, uint32_t flags,
					  void *result);
int sceAjmBatchJobGetResampleInfo(struct binfo *info, uint32_t instance, void *result);
int sceAjmBatchJobSetResampleParameters(struct binfo *info, uint32_t instance, uint32_t flags, float ratio,
					void *result);
int sceAjmBatchErrorDump(const struct binfo *info, const struct berr *error);
int sceAjmBatchJobDecodeSplit(struct binfo *info, uint32_t instance, const struct bbuf *in, uint64_t nin,
			      const struct bbuf *out, uint64_t nout, void *result);
int sceAjmBatchJobDecode(struct binfo *info, uint32_t instance, const void *input, uint64_t input_size, void *output,
			 uint64_t output_size, void *result);
int sceAjmBatchJobGetStatistics(struct binfo *info, float interval, void *result);
int sceAjmBatchStart(uint32_t context, const struct binfo *info, int priority, struct berr *error, uint32_t *batch);
int sceAjmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout, struct berr *error);
int sceAjmBatchCancel(uint32_t context, uint32_t batch);

/* the largest difference between FFmpeg's and libopus' decode of the test's stream was 1 S16 step
 * (printed below at each run); the bound leaves room for another libopus version's rounding */
#define OPUS_TOL 4
/* the resampler's frame counts: it holds back at most one decoded frame of look-ahead and its last
 * output position is within one ratio of the decode's end, so the output frames differ from
 * decoded / ratio, and the held frames from 0, by at most 2 */
#define RS_TOL 2

#define NPK 12                  /* packets of the stereo stream */
#define SPP 960                 /* samples per packet: 20 ms at 48000 Hz */
#define NPK6 3                  /* packets of the 5.1 stream */
static uint8_t g_pk[NPK][4000], g_pk6[NPK6][4000], g_extra6[64];
static int g_len[NPK], g_len6[NPK6], g_extra6_n;
static float g_ref_f[NPK * SPP * 2];                    /* FFmpeg's decode, as it left the decoder */
static int16_t g_ref[NPK * SPP * 2], g_lib[NPK * SPP * 2], g_ref6[NPK6 * SPP * 6];

static int16_t to_s16(double x)
{
	long r = lrint(x * 32768.0);
	return (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
}

/* n packets of ch channels: sines of 440 Hz * (channel + 1), each a little quieter */
static int encode(int ch, int n, uint8_t pk[][4000], int *len, uint8_t *extra, int *extra_n)
{
	const AVCodec *e = avcodec_find_encoder_by_name("libopus");
	AVCodecContext *c = e ? avcodec_alloc_context3(e) : NULL;
	if (!c)
		return -1;
	c->sample_rate = 48000;
	c->sample_fmt = AV_SAMPLE_FMT_S16;
	c->bit_rate = 64000 * ch;
	av_channel_layout_default(&c->ch_layout, ch);
	if (ch > 2)
		av_opt_set_int(c->priv_data, "mapping_family", 1, 0);
	if (avcodec_open2(c, e, NULL) < 0 || c->frame_size != SPP)
		return -1;
	if (extra) {
		memcpy(extra, c->extradata, (size_t)c->extradata_size);
		*extra_n = c->extradata_size;
		extra[10] = extra[11] = 0;      /* no pre-skip: the library gives the decoder none (the gapless counts do that) */
	}
	AVFrame *f = av_frame_alloc();
	AVPacket *p = av_packet_alloc();
	f->nb_samples = SPP;
	f->format = AV_SAMPLE_FMT_S16;
	av_channel_layout_copy(&f->ch_layout, &c->ch_layout);
	f->sample_rate = 48000;
	if (av_frame_get_buffer(f, 0) < 0)
		return -1;
	int got = 0;
	for (int k = 0; got < n; k++) {
		av_frame_make_writable(f);
		int16_t *s = (int16_t *)(void *)f->data[0];
		for (int i = 0; i < SPP; i++)
			for (int q = 0; q < ch; q++)
				s[i * ch + q] = to_s16((0.5 - 0.05 * q) * sin(2 * M_PI * 440.0 * (q + 1) * (k * SPP + i) / 48000.0));
		f->pts = (int64_t)k * SPP;
		if (avcodec_send_frame(c, f) < 0)
			return -1;
		while (got < n && avcodec_receive_packet(c, p) == 0) {
			if (p->size > 4000)
				return -1;
			memcpy(pk[got], p->data, (size_t)p->size);
			len[got++] = p->size;
			av_packet_unref(p);
		}
	}
	av_frame_free(&f);
	av_packet_free(&p);
	avcodec_free_context(&c);
	return 0;
}

/* the test's own decode of n packets with the named FFmpeg decoder: S16 out, and the float
 * samples when the decoder gives floats */
static int decode_ref(const char *name, int ch, const uint8_t *extra, int extra_n, int n, uint8_t pk[][4000],
		      const int *len, int16_t *out, float *out_f)
{
	const AVCodec *d = avcodec_find_decoder_by_name(name);
	AVCodecContext *c = d ? avcodec_alloc_context3(d) : NULL;
	if (!c)
		return -1;
	c->sample_rate = 48000;
	c->request_sample_fmt = AV_SAMPLE_FMT_S16;
	av_channel_layout_default(&c->ch_layout, ch);
	if (extra_n) {
		c->extradata = av_mallocz((size_t)extra_n + AV_INPUT_BUFFER_PADDING_SIZE);
		memcpy(c->extradata, extra, (size_t)extra_n);
		c->extradata_size = extra_n;
	}
	if (avcodec_open2(c, d, NULL) < 0)
		return -1;
	AVFrame *f = av_frame_alloc();
	AVPacket *p = av_packet_alloc();
	static uint8_t padded[4000 + AV_INPUT_BUFFER_PADDING_SIZE];
	size_t at = 0;
	for (int k = 0; k < n; k++) {
		memset(padded, 0, sizeof padded);
		memcpy(padded, pk[k], (size_t)len[k]);
		p->data = padded;
		p->size = len[k];
		if (avcodec_send_packet(c, p) < 0)
			return -1;
		while (avcodec_receive_frame(c, f) == 0) {
			if (f->nb_samples != SPP || f->ch_layout.nb_channels != ch)
				return -1;
			for (int i = 0; i < SPP; i++)
				for (int q = 0; q < ch; q++, at++) {
					if (f->format == AV_SAMPLE_FMT_FLTP) {
						float x = ((const float *)(const void *)f->extended_data[q])[i];
						out[at] = to_s16(x);
						if (out_f)
							out_f[at] = x;
					} else if (f->format == AV_SAMPLE_FMT_S16) {
						out[at] = ((const int16_t *)(const void *)f->data[0])[i * ch + q];
					} else {
						return -1;
					}
				}
			av_frame_unref(f);
		}
	}
	av_frame_free(&f);
	av_packet_free(&p);
	avcodec_free_context(&c);
	return at == (size_t)n * SPP * (size_t)ch ? 0 : -1;
}

/* values of a and b more than tol apart; *max = the largest difference */
static long differ(const int16_t *a, const int16_t *b, size_t n, int tol, int *max)
{
	long bad = 0;
	int m = 0;
	for (size_t k = 0; k < n; k++) {
		int d = abs(a[k] - b[k]);
		bad += d > tol;
		if (d > m)
			m = d;
	}
	if (max)
		*max = m;
	return bad;
}

/* a wrong expectation must be seen */
static void control(const char *what, long long got, long long want)
{
	int before = g_bad;
	printf("[ajm] control (must fail):\n");
	expect(what, got, want);
	g_checks--;
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ajm] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad++;
	}
}

static uint8_t g_bb[2048] __attribute__((aligned(64)));
static struct binfo g_bi;
static uint32_t g_c;            /* the batch tests' context */

static void begin(void) { sceAjmBatchInitialize(g_bb, sizeof g_bb, &g_bi); }
static int run(void)
{
	uint32_t b = 0;
	struct berr e;
	int r = sceAjmBatchStart(g_c, &g_bi, 0x28, &e, &b);
	return r ? r : sceAjmBatchWait(g_c, b, 0xffffffff, &e);
}
static int32_t init_opus(uint32_t inst, uint32_t ch, uint32_t rate, uint32_t family, uint64_t size)
{
	uint32_t p[3] = { ch, rate, family };
	struct res8 r = { -1, -1 };
	begin();
	sceAjmBatchJobInitialize(&g_bi, inst, p, size, &r);
	return run() ? -2 : r.result;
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
static struct rres resample_info(uint32_t inst)
{
	struct rres r;
	memset(&r, 0xaa, sizeof r);
	begin();
	if (sceAjmBatchJobGetResampleInfo(&g_bi, inst, &r) || run())
		r.result = -2;
	return r;
}
/* packets first..first+count-1 as the library takes them: a little-endian u16 count before each */
static size_t framed(uint8_t *dst, int first, int count)
{
	size_t at = 0;
	for (int k = first; k < first + count; k++) {
		dst[at++] = (uint8_t)g_len[k];
		dst[at++] = (uint8_t)(g_len[k] >> 8);
		memcpy(dst + at, g_pk[k], (size_t)g_len[k]);
		at += (size_t)g_len[k];
	}
	return at;
}

static int stop_statistics(uint32_t a, uint32_t b)
{
	struct res8 r;
	begin();
	return sceAjmBatchJobGetStatistics(&g_bi, 1.0f, &r);
}
static int stop_null_list(uint32_t inst, uint32_t b)
{
	struct dres r;
	begin();
	return sceAjmBatchJobDecodeSplit(&g_bi, inst, NULL, 1, NULL, 0, &r);
}
static int stop_init(uint32_t inst, uint32_t which)
{
	static const uint32_t p[4][3] = { { 2, 44100, 0 }, { 2, 48000, 2 }, { 2, 48000, 255 }, { 2, 48000, 0 } };
	return init_opus(inst, p[which][0], p[which][1], p[which][2], 12) == -2;
}
/* a batch whose offset does not end on a record: a 48-byte initialize record given as 40 bytes
 * (its head whole, its parameters cut), or a clear-context record and 8 bytes more */
static int stop_malformed(uint32_t inst, uint32_t which)
{
	uint32_t par[3] = { 2, 48000, 0 };
	struct res8 r;
	uint32_t id;
	begin();
	if (which == 0) {
		sceAjmBatchJobInitialize(&g_bi, inst, par, 12, &r);
		g_bi.offset = 40;
	} else {
		sceAjmBatchJobClearContext(&g_bi, inst, &r);
		g_bi.offset += 8;
	}
	return sceAjmBatchStart(g_c, &g_bi, 0x28, NULL, &id);
}
static int stop_many(uint32_t inst, uint32_t b)
{
	struct res8 r;
	begin();
	sceAjmBatchJobClearContext(&g_bi, inst, &r);
	for (int k = 0; k < 65; k++) {
		uint32_t id;
		if (sceAjmBatchStart(g_c, &g_bi, 0x28, NULL, &id))
			return 1;
	}
	return 0;
}

/* ---- ATRAC9 (sdk/PROPOSAL-ajm-atrac9.md) ----
 *
 * No ATRAC9 encoder exists in the open (FFmpeg, LibAtrac9 and vgmstream only decode) and the
 * author keeps title audio out of the tests: the streams are written here bit by bit from the
 * format as LibAtrac9 reads it (decinit.c ReadConfigData, unpack.c, scale_factors.c ReadClcOffset,
 * bit_allocation.c; the same fields as FFmpeg n8.1.3 atrac9dec.c). Each frame takes the shortest
 * path through the format that needs no Huffman table: band parameters sent, gradient mode 0 with a
 * flat gradient of 0, no boundary, no extension data, scale factors as 5-bit constants (mode 1), so
 * every precision is the scale factor; at 29 the coarse values are 16-bit and the fine 15-bit raw
 * signed numbers. Frames of 3, 4 and 5 bands have their own sizes, so a superframe holds frames of
 * different sizes and padding, as a title's do. The quantization-unit tables are the library's own
 * (BandToQuantUnitCount, QuantUnitToCoeffIndex).
 *
 * The library's output is compared with the test's own frame-by-frame decode through the same
 * library (tolerance 0, the same arithmetic): this judges the job plumbing (frame walk, superframe
 * padding, partial superframes, buffers, held samples, gapless, results, sideband), not the
 * decoder. The decoder's PCM is not judged against anything independent (decision 3 of the
 * proposal: synthetic streams only); its byte count per frame is, against the bits the test wrote.
 */
#include "libatrac9/libatrac9.h"
extern const unsigned char BandToQuantUnitCount[19];
extern const int QuantUnitToCoeffIndex[31];
unsigned int BitReverse32(unsigned int value, int bitCount);
int SignExtend32(int value, int bits);

#define AT9_SF   6               /* superframes of the mono stream */
#define AT9_FPS  4               /* frames per superframe: index 2 */
#define AT9_FB   175             /* frame bytes in the config: superframes of 700 bytes */
#define AT9_SFB  (AT9_FB << 2)
#define AT9_NF   (AT9_SF * AT9_FPS)
#define AT9_FS   256             /* samples per frame at 48000 Hz (rate index 7) */
#define AT9D_SF  3               /* superframes of the dual mono stream: 2 frames of 400 bytes */
#define AT9D_SFB 800
static uint8_t g_a9[AT9_SF * AT9_SFB], g_a9d[AT9D_SF * AT9D_SFB], g_a9bad[AT9_SFB];
static int g_a9_size[AT9_NF], g_a9d_size[AT9D_SF * 2];
static int16_t g_a9_ref[AT9_NF * AT9_FS], g_a9d_ref[AT9D_SF * 2 * AT9_FS * 2];
static const uint8_t g_a9_cfg[4] = { 0xFE, 7 << 4 | 0 << 1, (AT9_FB - 1) >> 3, ((AT9_FB - 1) & 7) << 5 | 2 << 3 };
static const uint8_t g_a9d_cfg[4] = { 0xFE, 7 << 4 | 1 << 1, (400 - 1) >> 3, ((400 - 1) & 7) << 5 | 1 << 3 };

struct bw { uint8_t *p; size_t bit; };
static void put(struct bw *w, uint32_t v, int n)
{
	for (int k = n - 1; k >= 0; k--, w->bit++)
		if (v >> k & 1)
			w->p[w->bit >> 3] |= (uint8_t)(0x80 >> (w->bit & 7));
}

struct at9blk {
	int first;              /* the first frame of its superframe */
	int bands;              /* 3.. (the band count at rate index 7 is 4 bits + 3) */
	int sf;                 /* every scale factor; 7..31 keeps the coefficients raw */
	int grad_end;           /* the gradient's end unit - 1 (6 bits); 0 = a flat gradient */
	int bex_band;           /* band extension to this band, 0 = none */
	int seed;
};
/* one mono block (unpack.c UnpackBlock / UnpackStandardBlock), byte aligned */
static void at9_block(struct bw *w, const struct at9blk *b)
{
	int units = BandToQuantUnitCount[b->bands];
	put(w, b->first ? 0 : 1, 1);            /* FirstInSuperframe = !bit */
	put(w, 0, 1);                           /* band parameters sent */
	put(w, (uint32_t)(b->bands - 3), 4);
	put(w, b->bex_band ? 1 : 0, 1);         /* band extension */
	if (b->bex_band)
		put(w, (uint32_t)(b->bex_band - 3), 4);
	put(w, 0, 2);                           /* gradient mode 0 */
	put(w, 0, 6);                           /* start unit */
	put(w, (uint32_t)b->grad_end, 6);       /* end unit - 1 */
	put(w, 0, 5);                           /* start value */
	put(w, 0, 5);                           /* end value */
	put(w, 0, 4);                           /* boundary */
	if (b->bex_band)
		put(w, 0, 1);                   /* a mono block's skipped bit (unpack.c ReadExtensionParams) */
	put(w, 0, 1);                           /* no extension data */
	int sf_units = b->bex_band ? BandToQuantUnitCount[b->bex_band] : units;
	put(w, 1, 2);                           /* scale factor mode 1: constant length */
	put(w, 3, 2);                           /* 5 bits each, no base value */
	for (int i = 0; i < sf_units; i++)
		put(w, (uint32_t)b->sf, 5);
	int coarse = b->sf > 15 ? 15 : b->sf, fine = b->sf > 15 ? (b->sf > 30 ? 30 : b->sf) - 15 : 0;
	int coefs = QuantUnitToCoeffIndex[units];
	uint32_t r = (uint32_t)b->seed * 2654435761u + 1;
	for (int c = 0; c < coefs; c++) {
		int v = c == b->seed % coefs ? 12000 : c == (b->seed * 7 + 3) % coefs ? -9000 : 0;
		r = r * 1103515245u + 12345u;
		v += (int)(r >> 16 & 0x3ff) - 512;
		put(w, (uint32_t)v & ((1u << (coarse + 1)) - 1), coarse + 1);
	}
	if (fine)
		for (int c = 0; c < coefs; c++) {
			r = r * 1103515245u + 12345u;
			put(w, (r >> 8) & ((1u << (fine + 1)) - 1), fine + 1);
		}
	w->bit = (w->bit + 7) & ~(size_t)7;
}

/* the mono stream (and a copy of its first superframe whose second frame says it is a first one),
 * then the dual mono one; the frames' sizes as written */
static void at9_streams(void)
{
	for (int s = 0; s < AT9_SF; s++)
		for (int bad = 0; bad < (s ? 1 : 2); bad++) {
			struct bw w = { bad ? g_a9bad : g_a9 + s * AT9_SFB, 0 };
			for (int f = 0; f < AT9_FPS; f++) {
				int n = s * AT9_FPS + f;
				struct at9blk b = { f == 0 || (bad && f == 1), 3 + (n * 5 + 1) % 3, 29, 0, 0, n + 1 };
				size_t at = w.bit;
				at9_block(&w, &b);
				if (!bad)
					g_a9_size[n] = (int)((w.bit - at) / 8);
			}
		}
	for (int s = 0; s < AT9D_SF; s++) {
		struct bw w = { g_a9d + s * AT9D_SFB, 0 };
		for (int f = 0; f < 2; f++) {
			size_t at = w.bit;
			for (int blk = 0; blk < 2; blk++) {
				struct at9blk b = { f == 0, 3 + (s + f + blk) % 3, 29, 0, 0, 100 + s * 4 + f * 2 + blk };
				at9_block(&w, &b);
			}
			g_a9d_size[s * 2 + f] = (int)((w.bit - at) / 8);
		}
	}
}

/* the test's own decode of superframes [first, first + n) of a stream with a fresh decoder, in
 * encoding enc; *wrong = frames whose byte count is not the size the test wrote (or that failed) */
static void at9_ref(const uint8_t *cfg, const uint8_t *stream, int sfb, int fps, const int *size, int first, int n,
		    int enc, void *out, int ch, int *wrong)
{
	void *h = Atrac9GetHandle();
	uint8_t c[4];
	memcpy(c, cfg, 4);
	*wrong = Atrac9InitDecoder(h, c) ? 1000 : 0;
	uint8_t *o = out;
	size_t frame = (size_t)AT9_FS * (size_t)ch * (enc ? 4u : 2u);
	for (int s = first; s < first + n; s++) {
		int at = 0;
		for (int f = 0; f < fps; f++, o += frame) {
			int used = 0, st;
			const uint8_t *p = stream + (size_t)s * (size_t)sfb + (size_t)at;
			if (enc == 0)
				st = Atrac9Decode(h, p, sfb - at, (short *)(void *)o, &used, 0);
			else if (enc == 1)
				st = Atrac9DecodeS32(h, p, sfb - at, (int *)(void *)o, &used, 0);
			else
				st = Atrac9DecodeF32(h, p, sfb - at, (float *)(void *)o, &used, 0);
			*wrong += st != 0 || used != size[s * fps + f];
			at += used;
		}
	}
	Atrac9ReleaseHandle(h);
}

static int32_t init_at9(uint32_t inst, const uint8_t *cfg, uint64_t size)
{
	uint8_t p[8] = { 0 };
	memcpy(p, cfg, 4);
	struct res8 r = { -1, -1 };
	begin();
	sceAjmBatchJobInitialize(&g_bi, inst, p, size, &r);
	return run() ? -2 : r.result;
}
static int32_t gapless_set(uint32_t inst, uint32_t total, uint16_t skip, int reset)
{
	struct gapless g = { total, skip, 0 };
	struct res8 r = { -1, -1 };
	begin();
	sceAjmBatchJobSetGaplessDecode(&g_bi, inst, &g, reset, &r);
	return run() ? -2 : r.result;
}
static int32_t job1(uint32_t inst, int kind, float ratio)
{
	struct res8 r = { -1, -1 };
	begin();
	if (kind == 0)
		sceAjmBatchJobClearContext(&g_bi, inst, &r);
	else
		sceAjmBatchJobSetResampleParametersEx(&g_bi, inst, ratio, 0.0f, 0, &r);
	return run() ? -2 : r.result;
}
static uint32_t g_a9i;          /* the instance of the stop tests below */
static int stop_at9_cfg(uint32_t which, uint32_t b)
{
	static const uint8_t cfg[4] = { 0x30, 0x12, 0x34, 0x56 };
	return init_at9(g_a9i, cfg, 8) == -2;
}
static int stop_at9_riff(uint32_t a, uint32_t b)
{
	static uint8_t riff[AT9_SFB] = "RIFF\x10\x00\x00\x00WAVEfmt ";
	static int16_t pcm[AT9_FS * 4];
	init_at9(g_a9i, g_a9_cfg, 8);
	return decode(g_a9i, riff, sizeof riff, pcm, sizeof pcm).result;
}
/* block configurations 6 and 7 (vibration, ATRAC9 v3.03) go to vgmstream's decoder
 * (libs/vgm_atrac9/, vgmstream cd98dc3). No vibration stream is at hand and none is made up: the
 * streams below are zeros (and one padding byte), and what they must give is read from vgmstream's
 * code (file:line in libs/vgm_atrac9/, unchanged from cd98dc3 but for two include lines):
 *   - block configuration 6 is one vibration block of one channel, 7 two of one channel each
 *     (atrac9_dec.c:86-87); a frame has 64 / 128 / 256 samples at rate index 1 / 4 / 7
 *     (atrac9_dec.c:91-94); only rate indexes 1, 4 and 7 are taken (atrac9_dec.c:365-367); the
 *     config's 3 reserved bits must be 0 (atrac9_dec.c:308-310); a superframe holds 1 << index
 *     frames of the config's frame bytes (atrac9_dec.c:398-399);
 *   - an all-zero vibration block reads: frame id 0 (1 bit, atrac9_internal.c:1362), which a
 *     superframe's first frame must carry and any later frame must not (atrac9_internal.c:1238-1244);
 *     reuse flag, word-length mode 0, unit count 0 + 1 (1 + 1 + 4 bits, atrac9_internal.c:1324-1326);
 *     one 5-bit scale factor (:1331); one 3-bit word length, 0 + 1 (:1337-1339); then, word length 1
 *     at rate index 7 not being a high rate, one Huffman symbol of the vibration codebook for word
 *     length 1 (atrac9_internal.c:641-649; atrac9_internal_data.h:1711: 2 coefficients a symbol,
 *     codes up to 4 bits) whose all-zero code is symbol 4, 2 bits long (atrac9_internal_data.h:1627).
 *     15 + 2 = 17 bits, aligned to a byte (atrac9_internal.c:1348-1355): **3 bytes a block**;
 *   - after a superframe's last frame every byte left must be 0x01 (atrac9_internal.c:1382-1395).
 * So zeros of exactly 3 bytes a block decode; a zero padding byte, or a second frame of zeros in a
 * superframe, is refused, which the library answers by the refused-frame rule. The PCM is judged
 * against vgmstream's own decode of the same bytes (tolerance 0: the same arithmetic): this judges
 * the routing and the job plumbing, not the decoder. */
#include "vgm_atrac9/atrac9_dec.h"
#define VCFG(blk, rate, fb, idx) { 0xFE, (rate) << 4 | (blk) << 1, ((fb) - 1) >> 3, (((fb) - 1) & 7) << 5 | (idx) << 3 }

/* vgmstream's decode of one frame with a fresh decoder, in encoding enc (0 S16 as
 * atrac9_decode_pcm16; 1 S32 and 2 float made from atrac9_decode's samples as the library makes
 * them); the bytes it took, or -1 */
static int vib_ref(const uint8_t *config, const uint8_t *src, int n, int enc, void *out)
{
	static float f[256 * 2];
	uint8_t c[4];
	memcpy(c, config, 4);
	atrac9_handle_t *h = atrac9_init(c);
	atrac9_info_t vi;
	int used = 0, r = -1;
	if (h && atrac9_get_info(h, &vi) == 0) {
		if (enc == 0) {
			r = atrac9_decode_pcm16(h, src, n, out, &used);
		} else if ((r = atrac9_decode(h, src, n, f, &used)) >= 0) {
			for (int i = 0; i < vi.frame_samples * vi.channels; i++) {
				if (enc == 1)
					((int32_t *)out)[i] = (int32_t)floor((double)f[i] + 0.5);
				else
					((float *)out)[i] = (float)((double)f[i] / 32767.0);
			}
		}
	}
	atrac9_free(h);
	return r < 0 ? -1 : used;
}

static void vib_tests(void)
{
	static const uint8_t c7[4] = VCFG(7, 7, 6, 0), c6[4] = VCFG(6, 7, 3, 0), c6r4[4] = VCFG(6, 4, 3, 0),
			     c6p[4] = VCFG(6, 7, 4, 0), c6two[4] = VCFG(6, 7, 3, 1), c7r0[4] = VCFG(7, 0, 6, 0);
	static const uint8_t z[8], zp[4] = { 0, 0, 0, 0x01 };
	static uint8_t got[2048], want[2048];
	uint32_t v7 = 0, v6 = 0, v32 = 0, vf = 0;
	struct dres d;
	expect("vibration: instances (S16, S32, float)", sceAjmInstanceCreate(g_c, 1, 0x1008, &v7) |
	       sceAjmInstanceCreate(g_c, 1, 0x1008, &v6) | sceAjmInstanceCreate(g_c, 1, 0x1088, &v32) |
	       sceAjmInstanceCreate(g_c, 1, 0x1108, &vf), 0);

	/* (a) initialize, and the geometry seen through a decode */
	expect("vibration: block configuration 7, rate index 7 (48000 Hz), 6-byte superframes: result 0",
	       init_at9(v7, c7, 8), 0);
	d = decode(v7, z, 6, got, 1024);
	expect("vibration: block configuration 7, an all-zero superframe: result 0x18, 6 bytes consumed (two 3-byte "
	       "blocks), 2 channels of 256 samples (1024 bytes), vgmstream's decode exactly",
	       d.result == 0x18 && d.consumed == 6 && d.produced == 1024 && d.total == 256 &&
	       vib_ref(c7, z, 6, 0, want) == 6 && !memcmp(got, want, 1024), 1);
	expect("vibration: block configuration 6, rate index 7, 3-byte superframes: result 0", init_at9(v6, c6, 8), 0);
	d = decode(v6, z, 3, got, 512);
	expect("vibration: block configuration 6, an all-zero superframe: result 0x18, 3 bytes consumed, 1 channel of "
	       "256 samples (512 bytes), vgmstream's decode exactly", d.result == 0x18 && d.consumed == 3 &&
	       d.produced == 512 && d.total == 256 && vib_ref(c6, z, 3, 0, want) == 3 && !memcmp(got, want, 512), 1);
	d = decode(v6, z, 3, got, 512);
	expect("vibration: ... the next superframe, the same decoder: result 0x18, 3 consumed, 512 out, total 512",
	       d.result == 0x18 && d.consumed == 3 && d.produced == 512 && d.total == 512, 1);
	expect("vibration: block configuration 6 at rate index 4 (24000 Hz): result 0", init_at9(v6, c6r4, 8), 0);
	d = decode(v6, z, 3, got, 512);
	expect("vibration: ... frames of 128 samples: result 0x8, 3 consumed, 256 bytes out (room left for one more)",
	       d.result == 0x8 && d.consumed == 3 && d.produced == 256 && d.total == 128, 1);

	/* (b) a config vgmstream's decoder refuses: 0x4, the instance not initialized */
	expect("vibration: block configuration 7 at rate index 0 (11025 Hz, not taken): result 4", init_at9(vf, c7r0, 8), 4);
	expect("vibration: ... the instance not initialized: a run answers 1", decode(vf, z, 6, got, 1024).result, 1);
	uint8_t res[4];
	memcpy(res, c7, 4);
	res[3] |= 1;
	expect("vibration: block configuration 7 with a reserved bit set: result 4", init_at9(vf, res, 8), 4);

	/* (c) the refused-frame rule on vgmstream's decoder */
	expect("vibration: 4-byte superframes (one 3-byte block, one padding byte): result 0", init_at9(v6, c6p, 8), 0);
	d = decode(v6, z, 4, got, 512);
	expect("vibration: an all-zero 4-byte superframe (padding 0, not 0x01): result 2, the superframe consumed, "
	       "nothing out", d.result == 2 && d.consumed == 4 && d.produced == 0 && d.total == 0, 1);
	d = decode(v6, zp, 4, got, 512);
	expect("vibration: ... then the block and a padding byte 0x01, on the new decoder: result 0x18, 4 consumed, "
	       "512 out, vgmstream's decode exactly", d.result == 0x18 && d.consumed == 4 && d.produced == 512 &&
	       vib_ref(c6p, zp, 4, 0, want) == 4 && !memcmp(got, want, 512), 1);
	expect("vibration: 2-frame superframes of 3-byte frames: result 0", init_at9(v6, c6two, 8), 0);
	d = decode(v6, z, 6, got, 1024);
	expect("vibration: an all-zero 2-frame superframe (the second frame's id 0): result 2 after one frame, the "
	       "whole superframe consumed (6), the first frame's 512 bytes out, vgmstream's decode of it exactly",
	       d.result == 2 && d.consumed == 6 && d.produced == 512 && vib_ref(c6two, z, 6, 0, want) == 3 &&
	       !memcmp(got, want, 512), 1);

	/* S32 and float: from vgmstream's unclamped samples by LibAtrac9's rules (the library's choice) */
	expect("vibration: initialize the S32 and the float instances", init_at9(v32, c6, 8) | init_at9(vf, c6, 8), 0);
	d = decode(v32, z, 3, got, 1024);
	expect("vibration: S32: 1024 bytes, vgmstream's samples rounded half up",
	       d.result == 0x18 && d.produced == 1024 && vib_ref(c6, z, 3, 1, want) == 3 && !memcmp(got, want, 1024), 1);
	d = decode(vf, z, 3, got, 1024);
	expect("vibration: float: 1024 bytes, vgmstream's samples / 32767",
	       d.result == 0x18 && d.produced == 1024 && vib_ref(c6, z, 3, 2, want) == 3 && !memcmp(got, want, 1024), 1);
	/* ClearContext: a new vgmstream decoder (the float output shows the state a decoder carries) */
	d = decode(vf, z, 3, got, 1024);
	expect("vibration: a second all-zero superframe on the float instance: 1024 bytes, not a fresh decoder's "
	       "(the decoder carries state from frame to frame)", d.result == 0x18 && d.produced == 1024 &&
	       vib_ref(c6, z, 3, 2, want) == 3 && memcmp(got, want, 1024) != 0, 1);
	expect("vibration: ClearContext: result 0", job1(vf, 0, 0), 0);
	d = decode(vf, z, 3, got, 1024);
	expect("vibration: ... then the same superframe: a fresh decoder's decode exactly",
	       d.result == 0x18 && d.produced == 1024 && !memcmp(got, want, 1024), 1);

	/* (d) a 2-frame superframe that decodes, whole in one job and split across two. Block
	 * configuration 6 at rate index 7, frame bytes 4 and superframe index 1: 2 frames in 8 bytes
	 * (atrac9_dec.c:398-399). Frame 0: the all-zero 3-byte block above (frame id 0, 17 bits
	 * aligned to 3 bytes, atrac9_internal.c:1348-1355, :1362-1366). Frame 1: the same block with
	 * its frame id 1, which a later frame must carry (atrac9_internal.c:1238-1244), the first bit
	 * read (MSB first, bitstream_msb.h:7-9), so 0x80 0x00 0x00; as the superframe's last frame it
	 * also reads the padding, every byte left of the 8 being 0x01 (atrac9_dec.c:224-229,
	 * atrac9_internal.c:1382-1395): 8 - 3 - 3 = 2 bytes. The bytes it took count from the bit
	 * position after the padding (atrac9_dec.c:232-234). So the decoder takes 3, then 5: frames of
	 * different sizes, which the superframe's average (8 / 2 = 4, mutant m1) does not give. */
	static const uint8_t c6sf[4] = VCFG(6, 7, 4, 1), sf2[8] = { 0, 0, 0, 0x80, 0, 0, 0x01, 0x01 };
	{
		uint8_t c[4];
		memcpy(c, c6sf, 4);
		atrac9_handle_t *h = atrac9_init(c);
		expect("vibration: vgmstream's own decode of the 2-frame superframe: 512 samples",
		       h ? atrac9_decode_superframe_pcm16(h, sf2, 8, (int16_t *)(void *)want) : -1, 512);
		atrac9_free(h);
	}
	expect("vibration: 2-frame superframes of 4 frame bytes: result 0", init_at9(v6, c6sf, 8), 0);
	d = decode(v6, sf2, 8, got, 1024);
	expect("vibration: a 2-frame superframe whole in one job: result 0x18, 8 consumed (3 + 5, the decoder's counts), "
	       "2 frames of 256 samples (1024 bytes), total 512, vgmstream's decode exactly",
	       d.result == 0x18 && d.consumed == 8 && d.produced == 1024 && d.total == 512 && !memcmp(got, want, 1024), 1);
	expect("vibration: ... again on a fresh instance state: result 0", init_at9(v6, c6sf, 8), 0);
	d = decode(v6, sf2, 8, got, 512);
	expect("vibration: ... split, room for one frame: result 0x10, 3 consumed (the first frame), 512 out, total 256, "
	       "the first frame of vgmstream's decode",
	       d.result == 0x10 && d.consumed == 3 && d.produced == 512 && d.total == 256 && !memcmp(got, want, 512), 1);
	d = decode(v6, sf2 + 3, 5, got + 512, 512);
	expect("vibration: ... the 5 bytes left in a second job: result 0x18, 5 consumed (the second frame and its "
	       "padding), 512 out, total 512, the whole superframe's decode exactly",
	       d.result == 0x18 && d.consumed == 5 && d.produced == 512 && d.total == 512 && !memcmp(got, want, 1024), 1);

	/* (e) the S32 and float conversions against the S16 of the same stream, each from a fresh
	 * decoder: on a sample within S16's range, S32 (floor(x + 0.5)) is S16 (floor(x + 0.5),
	 * clamped; atrac9_dec.c:148-160), and float * 32767 is x within the float's rounding: a
	 * float's relative error is at most 2^-24, times |x| <= 32768 that is under 0.002, so
	 * |float * 32767 - S16| <= 0.5 + 0.002. A fresh decoder's all-zero superframe gives zeros (a
	 * check on zeros judges nothing), so the stream is two superframes of the zero block with its
	 * 5-bit scale factor at 31 (bits 7-11, atrac9_internal.c:1324-1331): 0x01 0xF0 0x00, the same
	 * 17 bits and 3 bytes; the check asks that some samples are not zero */
	{
		static const uint8_t loud[6] = { 0x01, 0xF0, 0x00, 0x01, 0xF0, 0x00 };
		static int16_t s16[512];
		static int32_t s32[512];
		static float fl[512];
		expect("vibration: S16, S32 and float instances on block configuration 6: result 0",
		       init_at9(v6, c6, 8) | init_at9(v32, c6, 8) | init_at9(vf, c6, 8), 0);
		struct dres a = decode(v6, loud, 6, s16, 1024), b = decode(v32, loud, 6, s32, 2048),
			    e = decode(vf, loud, 6, fl, 2048);
		long in = 0, nz = 0, bad32 = 0, badf = 0, shift = 0;
		for (int i = 0; i < 512; i++) {
			if (s32[i] < -32768 || s32[i] > 32767)
				continue;
			in++;
			nz += s16[i] != 0;
			bad32 += s32[i] != s16[i];
			badf += fabs((double)fl[i] * 32767.0 - s16[i]) > 0.502;
			shift += i < 511 && s32[i] != s16[i + 1];
		}
		printf("[ajm] vibration conversions: %ld samples in range, %ld not zero, S32 != S16 %ld, float off %ld\n", in, nz,
		       bad32, badf);
		expect("vibration: S32 and float against S16 of the same two superframes: each 0x18, 6 consumed, the in-range "
		       "samples (some not zero) S32 equal to S16 and float * 32767 within 0.502 of it",
		       a.result == 0x18 && b.result == 0x18 && e.result == 0x18 && a.consumed == 6 && b.consumed == 6 &&
		       e.consumed == 6 && in > 0 && nz > 0 && bad32 == 0 && badf == 0, 1);
		control("control: S32 against S16 one sample later", shift, 0);
	}
	control("control: the configuration 7 PCM read as one channel", vib_ref(c7, z, 6, 0, want) == 6 &&
		decode((init_at9(v7, c7, 8), v7), z, 6, got, 1024).produced == 512, 1);
}

/* the resampler's output frames (n of them, ch channels) against the decode ref: frame k falls on
 * decoded position k * ratio (the library's design); one that falls on a decoded frame must equal
 * it (*on = the samples that do not), the others must be the linear interpolation of their two
 * neighbours within tol steps; a position past the decode counts as wrong. *max = the largest
 * difference */
static long rs_check(const int16_t *got, const int16_t *ref, size_t ch, size_t n, double ratio, size_t avail, double tol,
		     double *max, long *on)
{
	long bad = 0;
	double m = 0;
	*on = 0;
	for (size_t k = 0; k < n; k++) {
		double pos = (double)k * ratio, f = floor(pos), t = pos - f;
		size_t i = (size_t)f;
		if (i >= avail || (t > 0 && i + 1 >= avail)) {
			bad++;
			continue;
		}
		for (size_t q = 0; q < ch; q++) {
			double a = ref[i * ch + q], want = t > 0 ? a + (ref[(i + 1) * ch + q] - a) * t : a;
			double d = fabs(got[k * ch + q] - want);
			if (t == 0)
				*on += d != 0;
			bad += d > tol;
			if (d > m)
				m = d;
		}
	}
	*max = m;
	return bad;
}

static void at9_tests(void)
{
	static int16_t got[AT9_NF * AT9_FS * 2], want[AT9_NF * AT9_FS * 2];
	static uint8_t raw[AT9_FS * 4 * 4], ref32[AT9_FS * 4 * 4];
	const size_t FR = AT9_FS * 2;   /* bytes of a mono S16 frame */
	uint32_t a = 0, a2 = 0, a32 = 0, af = 0, ad = 0;
	struct dres d;
	int wrong = 0;

	/* the streams, and the library on them frame by frame */
	at9_streams();
	at9_ref(g_a9_cfg, g_a9, AT9_SFB, AT9_FPS, g_a9_size, 0, AT9_SF, 0, g_a9_ref, 1, &wrong);
	expect("ATRAC9 mono stream: LibAtrac9 decodes its 24 frames, each in the bytes the test wrote", wrong, 0);
	at9_ref(g_a9d_cfg, g_a9d, AT9D_SFB, 2, g_a9d_size, 0, AT9D_SF, 0, g_a9d_ref, 2, &wrong);
	expect("ATRAC9 dual mono stream (2-frame superframes): its 6 frames, the same", wrong, 0);
	long loud = 0, sizes = 0;
	for (size_t k = 0; k < AT9_NF * AT9_FS; k++)
		loud += abs(g_a9_ref[k]) > 200;
	for (int k = 1; k < AT9_NF; k++)
		sizes += g_a9_size[k] != g_a9_size[0];
	expect("... the decoded stream is not silence", loud > AT9_NF * AT9_FS / 4, 1);
	expect("... its frames are not all of one size (each superframe has padding)", sizes > 0 &&
	       g_a9_size[0] + g_a9_size[1] + g_a9_size[2] + g_a9_size[3] < AT9_SFB, 1);
	printf("[ajm] ATRAC9 mono frames of %d, %d, %d bytes ...; %ld of %d samples above 200\n", g_a9_size[0], g_a9_size[1],
	       g_a9_size[2], loud, AT9_NF * AT9_FS);

	/* Ariel's guards in libs/libatrac9 (THIRD-PARTY.md), each against a stream that reaches it */
	{
		void *h = Atrac9GetHandle();
		uint8_t c6[4] = { 0xFE, 7 << 4 | 6 << 1, 0x15, 0xD0 }, c[4];
		expect("guard 1: block configuration 6 refused by the library", Atrac9InitDecoder(h, c6) != 0, 1);
		memcpy(c, g_a9_cfg, 4);
		Atrac9InitDecoder(h, c);
		static uint8_t f[AT9_SFB];
		int used = 0;
		memset(f, 0, sizeof f);
		struct bw w = { f, 0 };
		struct at9blk b = { 1, 3, 29, 39, 0, 5 };       /* gradient end unit 40 */
		at9_block(&w, &b);
		expect("guard 2: a gradient end unit of 40 refused", Atrac9Decode(h, f, AT9_SFB, (short *)(void *)raw, &used, 0) != 0, 1);
		Atrac9ReleaseHandle(h);
		h = Atrac9GetHandle();
		Atrac9InitDecoder(h, c);
		memset(f, 0, sizeof f);
		w.bit = 0;
		struct at9blk bx = { 1, 3, 29, 0, 3, 5 };       /* band extension over 10 quantization units */
		at9_block(&w, &bx);
		expect("guard 3: band extension over 10 quantization units refused",
		       Atrac9Decode(h, f, AT9_SFB, (short *)(void *)raw, &used, 0) != 0, 1);
		Atrac9ReleaseHandle(h);
		h = Atrac9GetHandle();
		Atrac9InitDecoder(h, c);
		memset(f, 0, sizeof f);
		w.bit = 0;
		struct at9blk b31 = { 1, 3, 31, 0, 0, 5 };      /* precision 31: the fine precision capped at 15 */
		at9_block(&w, &b31);
		used = 0;
		int st = Atrac9Decode(h, f, AT9_SFB, (short *)(void *)raw, &used, 0);
		expect("guard 4: scale factors of 31 decode with the fine precision capped (16-bit fine values)",
		       st == 0 && used == (int)(w.bit / 8), 1);
		Atrac9ReleaseHandle(h);
		volatile int zero = 0, five = 5;
		expect("guard 5: 0 bits reversed are 0", BitReverse32(1, zero), 0);
		expect("... 5 bits reversed", BitReverse32(1, five), 16);
		expect("guard 6: SignExtend32(0x1f, 5) = -1, (0x0f, 5) = 15, (0x7f, 7) = -1",
		       SignExtend32(0x1f, 5) == -1 && SignExtend32(0x0f, 5) == 15 && SignExtend32(0x7f, five + 2) == -1, 1);
		/* by hand: a field of n bits is value mod 2^n, less 2^n when its top bit is set; bits above are ignored */
		static const struct { int value, bits, want; } se[] = {
			{ 0, 1, 0 }, { 1, 1, -1 }, { 2, 1, 0 }, { 3, 1, -1 },
			{ 0, 4, 0 }, { 7, 4, 7 }, { 8, 4, -8 }, { 15, 4, -1 }, { 0x17, 4, 7 }, { 0x18, 4, -8 },
			{ 0, 16, 0 }, { 0x7fff, 16, 32767 }, { 0x8000, 16, -32768 }, { 0xffff, 16, -1 }, { 0x12345, 16, 0x2345 },
			{ 0, 31, 0 }, { 0x3fffffff, 31, 1073741823 }, { 0x40000000, 31, -1073741824 }, { 0x7fffffff, 31, -1 },
		};
		int off = 0;
		for (unsigned i = 0; i < sizeof se / sizeof se[0]; i++)
			off += SignExtend32(se[i].value, se[i].bits) != se[i].want;
		expect("guard 6: 19 values of widths 1, 4, 16 and 31, by hand", off, 0);
	}

	/* initialize */
	expect("ATRAC9 instances (title F's flags 0x1008: S16; 0x1088 S32, 0x1108 float)",
	       sceAjmInstanceCreate(g_c, 1, 0x1008, &a) | sceAjmInstanceCreate(g_c, 1, 0x1008, &a2) |
	       sceAjmInstanceCreate(g_c, 1, 0x1088, &a32) | sceAjmInstanceCreate(g_c, 1, 0x1108, &af) |
	       sceAjmInstanceCreate(g_c, 1, 0x1010, &ad) | sceAjmInstanceCreate(g_c, 1, 0x1008, &g_a9i), 0);
	d = decode(a, g_a9, AT9_SFB, got, 4 * FR);
	expect("ATRAC9: a run before the initialize job: result 1", d.result, 1);
	expect("3 parameter bytes: result 4", init_at9(a, g_a9_cfg, 3), 4);
	uint8_t bad_cfg[4];
	memcpy(bad_cfg, g_a9_cfg, 4);
	bad_cfg[0] = 0xFF;
	expect("config byte 0 not 0xFE: result 4", init_at9(a, bad_cfg, 8), 4);
	memcpy(bad_cfg, g_a9_cfg, 4);
	bad_cfg[1] |= 1;
	expect("the config's verification bit set: result 4", init_at9(a, bad_cfg, 8), 4);
	expect("... the instance not initialized: a run answers 1", decode(a, g_a9, AT9_SFB, got, 4 * FR).result, 1);
	expect("the discrete multichannel header 0x30 stops the run", stops(stop_at9_cfg, 0, 0), 7);
	expect("a RIFF/WAVE header at a superframe's start stops the run", stops(stop_at9_riff, 0, 0), 7);
	vib_tests();
	expect("initialize: {config, 0}, 8 bytes: result 0", init_at9(a, g_a9_cfg, 8), 0);
	control("control: a config with byte 0 0xFF taken", (bad_cfg[0] = 0xFF, init_at9(a2, bad_cfg, 8)), 0);

	/* a superframe per job, room for its four frames: the input and the room run out together */
	expect("initialize", init_at9(a, g_a9_cfg, 8), 0);
	wrong = 0;
	for (int s = 0; s < AT9_SF; s++) {
		d = decode(a, g_a9 + s * AT9_SFB, AT9_SFB, got + s * AT9_FPS * AT9_FS, 4 * FR);
		wrong += d.result != 0x18 || d.internal != 0 || d.consumed != AT9_SFB || d.produced != (int32_t)(4 * FR) ||
			 d.total != (uint64_t)(s + 1) * AT9_FPS * AT9_FS || d.guard[0] != 0xaa;
	}
	expect("6 superframes, a job each: result 0x18, 700 bytes consumed (the padding too), 2048 out, the running total",
	       wrong, 0);
	expect("... the PCM is the frame-by-frame decode, exactly", differ(got, g_a9_ref, AT9_NF * AT9_FS, 0, NULL), 0);
	control("control: the PCM against the decode one frame later",
		differ(got, g_a9_ref + AT9_FS, (AT9_NF - 1) * AT9_FS, 0, NULL), 0);
	expect("GetResampleInfo: nothing held", resample_info(a).samples, 0);

	/* room for two frames: the job stops inside the superframe, at the decoder's byte count */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	int s01 = g_a9_size[0] + g_a9_size[1];
	d = decode(a, g_a9, AT9_SFB, got, 2 * FR);
	expect("room for 2 frames: result 0x10, the two frames' bytes consumed, 1024 out",
	       d.result == 0x10 && d.consumed == s01 && d.produced == (int32_t)(2 * FR) && d.total == 512, 1);
	control("control: the bytes consumed read as half the superframe", d.consumed, AT9_SFB / 2);
	d = decode(a, g_a9 + s01, (uint64_t)(AT9_SFB - s01), got + 2 * AT9_FS, 4 * FR);
	expect("the rest of the superframe: result 0x8 (room left), the rest and the padding consumed, 1024 out",
	       d.result == 0x8 && d.consumed == AT9_SFB - s01 && d.produced == (int32_t)(2 * FR) && d.total == 1024, 1);
	expect("... the two jobs' PCM is the superframe's decode", differ(got, g_a9_ref, 4 * AT9_FS, 0, NULL), 0);

	/* the answers by which side ran out */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	d = decode(a, g_a9, AT9_SFB - 1, got, 4 * FR);
	expect("a superframe cut short: result 0x8, nothing consumed or written",
	       d.result == 0x8 && d.consumed == 0 && d.produced == 0 && d.total == 0, 1);
	d = decode(a, g_a9, AT9_SFB - 1, got, 0);
	expect("... and no room: 0x18", d.result == 0x18 && d.consumed == 0, 1);
	d = decode(a, g_a9, AT9_SFB, got, FR - 1);
	expect("a whole superframe, room for less than a frame: 0x10, nothing consumed",
	       d.result == 0x10 && d.consumed == 0 && d.produced == 0, 1);
	d = decode(a, g_a9, 0, got, 4 * FR);
	expect("no input: result 0, nothing", d.result == 0 && d.consumed == 0 && d.produced == 0, 1);

	/* several superframes in one job (decision 2: as many whole frames as input and room allow) */
	d = decode(a, g_a9, 3 * AT9_SFB, got, 12 * FR);
	expect("3 superframes, room for 12 frames: result 0x18, all consumed, 12 frames out",
	       d.result == 0x18 && d.consumed == 3 * AT9_SFB && d.produced == (int32_t)(12 * FR) && d.total == 12 * AT9_FS, 1);
	expect("... their decode", differ(got, g_a9_ref, 12 * AT9_FS, 0, NULL), 0);
	d = decode(a, g_a9 + 3 * AT9_SFB, 3 * AT9_SFB, got, 13 * FR);
	expect("the next 3, room for 13: result 0x8", d.result == 0x8 && d.produced == (int32_t)(12 * FR), 1);

	/* DecodeSplit: three input buffers, the first cut inside a frame; two outputs cut inside a frame */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	{
		struct bbuf si[3] = { { g_a9, 50 }, { g_a9 + 50, AT9_SFB - 50 }, { g_a9 + AT9_SFB, AT9_SFB } };
		struct bbuf so[2] = { { got, 1001 }, { (uint8_t *)got + 1001, 8 * FR - 1001 } };
		memset(&d, 0xaa, sizeof d);
		begin();
		expect("DecodeSplit", sceAjmBatchJobDecodeSplit(&g_bi, a, si, 3, so, 2, &d) | run(), 0);
		expect("... result 0x18, two superframes consumed, 8 frames out",
		       d.result == 0x18 && d.consumed == 2 * AT9_SFB && d.produced == (int32_t)(8 * FR), 1);
		expect("... their decode across both output buffers", differ(got, g_a9_ref, 8 * AT9_FS, 0, NULL), 0);
	}

	/* a frame the decoder refuses: 0x2, and a new decoder from the next superframe */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	{
		static uint8_t two[2 * AT9_SFB];
		memcpy(two, g_a9bad, AT9_SFB);
		memcpy(two + AT9_SFB, g_a9 + AT9_SFB, AT9_SFB);
		d = decode(a, two, 2 * AT9_SFB, got, 8 * FR);
		expect("a superframe whose second frame says it is the first: result 2 after one frame, the whole superframe "
		       "consumed (700), the job ended", d.result == 2 && d.consumed == AT9_SFB && d.produced == (int32_t)FR, 1);
		expect("... the first frame's PCM written", differ(got, g_a9_ref, AT9_FS, 0, NULL), 0);
		control("control: the consumed bytes read as the first frame's", d.consumed, g_a9_size[0]);
		/* the title resubmits from the consumed offset */
		int32_t c0 = d.consumed;
		d = decode(a, two + c0, 2 * AT9_SFB - (uint64_t)c0, got, 4 * FR);
		at9_ref(g_a9_cfg, g_a9, AT9_SFB, AT9_FPS, g_a9_size, 1, 1, 0, want, 1, &wrong);
		expect("... resubmitted from the consumed offset: the next superframe, result 0x18, a new decoder's decode of "
		       "it alone", d.result == 0x18 && d.consumed == AT9_SFB && differ(got, want, 4 * AT9_FS, 0, NULL) == 0, 1);
	}

	/* gapless: 100 samples dropped, 700 in all; after the total the runs consume and write nothing */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	expect("SetGaplessDecode (total 700, skip 100, reset): result 0", gapless_set(a, 700, 100, 1), 0);
	d = decode(a, g_a9, AT9_SFB, got, 4 * FR);
	expect("the first superframe: result 0x8, all consumed, 700 samples out, total 700",
	       d.result == 0x8 && d.consumed == AT9_SFB && d.produced == 1400 && d.total == 700, 1);
	expect("... the decode's samples 100..799", differ(got, g_a9_ref + 100, 700, 0, NULL), 0);
	control("control: the gapless PCM against the decode from sample 0", differ(got, g_a9_ref, 700, 0, NULL), 0);
	d = decode(a, g_a9 + AT9_SFB, AT9_SFB, got, 4 * FR);
	expect("the next superframe after the total: consumed, nothing out, the total stays 700 (a PS5's measurement)",
	       d.result == 0x8 && d.consumed == AT9_SFB && d.produced == 0 && d.total == 700, 1);
	expect("SetGaplessDecode (0, 0, reset)", gapless_set(a, 0, 0, 1), 0);
	d = decode(a, g_a9 + 2 * AT9_SFB, AT9_SFB, got, 4 * FR);
	expect("a new segment: the third superframe's 1024 samples, total 1024 (the same decoder)",
	       d.result == 0x18 && d.produced == (int32_t)(4 * FR) && d.total == 1024 &&
	       differ(got, g_a9_ref + 8 * AT9_FS, 4 * AT9_FS, 0, NULL) == 0, 1);

	/* ClearContext: a new decoder, the counts from 0 */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	decode(a, g_a9, AT9_SFB, got, 4 * FR);
	expect("ClearContext: result 0", job1(a, 0, 0), 0);
	d = decode(a, g_a9 + 2 * AT9_SFB, AT9_SFB, got, 4 * FR);
	at9_ref(g_a9_cfg, g_a9, AT9_SFB, AT9_FPS, g_a9_size, 2, 1, 0, want, 1, &wrong);
	expect("after it the third superframe: total 1024, a new decoder's decode of it alone",
	       d.result == 0x18 && d.total == 1024 && differ(got, want, 4 * AT9_FS, 0, NULL) == 0, 1);
	control("control: that PCM against the stream's decode (the old decoder's state)",
		differ(got, g_a9_ref + 8 * AT9_FS, 4 * AT9_FS, 0, NULL), 0);

	/* S32 and float: LibAtrac9's own Atrac9DecodeS32 / Atrac9DecodeF32 */
	expect("initialize the S32 and the float instances", init_at9(a32, g_a9_cfg, 8) | init_at9(af, g_a9_cfg, 8), 0);
	d = decode(a32, g_a9, AT9_SFB, raw, 4 * AT9_FS * 4);
	at9_ref(g_a9_cfg, g_a9, AT9_SFB, AT9_FPS, g_a9_size, 0, 1, 1, ref32, 1, &wrong);
	expect("S32: 4096 bytes, Atrac9DecodeS32's samples", d.result == 0x18 && d.produced == 4 * AT9_FS * 4 &&
	       !memcmp(raw, ref32, 4 * AT9_FS * 4), 1);
	d = decode(af, g_a9, AT9_SFB, raw, 4 * AT9_FS * 4);
	at9_ref(g_a9_cfg, g_a9, AT9_SFB, AT9_FPS, g_a9_size, 0, 1, 2, ref32, 1, &wrong);
	expect("float: 4096 bytes, Atrac9DecodeF32's samples", d.result == 0x18 && d.produced == 4 * AT9_FS * 4 &&
	       !memcmp(raw, ref32, 4 * AT9_FS * 4), 1);

	/* two channels in 2-frame superframes (FFmpeg's decoder refuses an odd superframe index) */
	expect("initialize: dual mono, 2-frame superframes of 800 bytes", init_at9(ad, g_a9d_cfg, 8), 0);
	d = decode(ad, g_a9d, AT9D_SF * AT9D_SFB, got, AT9D_SF * 2 * AT9_FS * 4);
	expect("its 3 superframes in one job: result 0x18, 6 stereo frames out",
	       d.result == 0x18 && d.consumed == AT9D_SF * AT9D_SFB && d.produced == AT9D_SF * 2 * AT9_FS * 4 &&
	       d.total == AT9D_SF * 2 * AT9_FS, 1);
	expect("... the frame-by-frame decode, interleaved", differ(got, g_a9d_ref, AT9D_SF * 2 * AT9_FS * 2, 0, NULL), 0);
	control("control: the channels swapped", differ(got, g_a9d_ref + 1, AT9D_SF * 2 * AT9_FS * 2 - 1, 0, NULL), 0);

	/* the resampler at 1.5 on ATRAC9 */
	expect("initialize again", init_at9(a, g_a9_cfg, 8), 0);
	expect("SetResampleParametersEx(1.5, 0)", job1(a, 1, 1.5f), 0);
	size_t made = 0;
	wrong = 0;
	for (int s = 0; s < 2; s++) {
		d = decode(a, g_a9 + s * AT9_SFB, AT9_SFB, (uint8_t *)got + made, 4 * FR);
		wrong += d.result != 0 || d.consumed != AT9_SFB;
		made += (size_t)d.produced;
	}
	size_t nw = made / 2;
	long on = 0;
	double rmax = 0;
	expect("two superframes at ratio 1.5: result 0, all consumed, 2048 / 1.5 frames within RS_TOL",
	       wrong == 0 && labs((long)nw - 2048 * 2 / 3) <= RS_TOL, 1);
	expect("... each the decode linearly interpolated at k * 1.5, within 0.5 step",
	       rs_check(got, g_a9_ref, 1, nw, 1.5, 8 * AT9_FS, 0.5, &rmax, &on), 0);
	expect("... a frame on a decoded frame (k even) equals it", on, 0);
	printf("[ajm] ATRAC9: %zu frames at ratio 1.5; largest difference from the interpolation %.2f S16 steps (bound 0.5)\n",
	       nw, rmax);
	control("control: the resampled PCM against the decode itself", differ(got, g_a9_ref, nw, 1, NULL), 0);
}

static void batch_tests(void)
{
	static uint8_t in[NPK * 4002], out[NPK * SPP * 4 + 64];
	static int16_t got[NPK * SPP * 2];
	struct res8 r8 = { -1, -1 }, r8b = { -1, -1 };
	struct dres d;
	struct rres rr;
	uint32_t v14 = 0, op = 0, op2 = 0, op6 = 0, b1 = 0, b2 = 0;
	struct berr err;
	int max = 0;

	av_log_set_level(AV_LOG_ERROR);        /* the encoder warns about the frame it holds at the end */
	expect("the test's Opus streams (libopus encoder)",
	       encode(2, NPK, g_pk, g_len, NULL, NULL) | encode(6, NPK6, g_pk6, g_len6, g_extra6, &g_extra6_n), 0);
	expect("the test's decode with FFmpeg's decoder", decode_ref("opus", 2, NULL, 0, NPK, g_pk, g_len, g_ref, g_ref_f), 0);
	expect("the test's decode with libopus", decode_ref("libopus", 2, NULL, 0, NPK, g_pk, g_len, g_lib, NULL), 0);
	expect("the test's 5.1 decode with FFmpeg's decoder",
	       decode_ref("opus", 6, g_extra6, g_extra6_n, NPK6, g_pk6, g_len6, g_ref6, NULL), 0);
	long loud = 0;
	for (size_t k = 0; k < NPK * SPP * 2; k++)
		loud += abs(g_ref[k]) > 8000;
	expect("the decoded stream is the sines, not silence", loud > NPK * SPP / 2, 1);

	uint32_t oc = 0;
	expect("a context for the batches, and another", sceAjmInitialize(0x300000000ll, &g_c) | sceAjmInitialize(0, &oc), 0);
	expect("its modules: ATRAC9, Opus, 14 (title D's three)",
	       sceAjmModuleRegister(g_c, 1, 0) | sceAjmModuleRegister(g_c, 24, 0) | sceAjmModuleRegister(g_c, 14, 0), 0);
	expect("instances", sceAjmInstanceCreate(g_c, 14, 0x1002, &v14) | sceAjmInstanceCreate(g_c, 24, 0x1002, &op) |
	       sceAjmInstanceCreate(g_c, 24, 0x1002, &op2) | sceAjmInstanceCreate(g_c, 24, 0x1006, &op6), 0);

	/* the builders: the info, the record sizes, the refusals */
	struct binfo bi = { (void *)1, 2, 3 };
	expect("BatchInitialize: no buffer 0x80930005", sceAjmBatchInitialize(NULL, 64, &bi), (int)0x80930005);
	expect("BatchInitialize: no info 0x80930005", sceAjmBatchInitialize(g_bb, 64, NULL), (int)0x80930005);
	expect("... the info untouched", bi.buffer == (void *)1 && bi.offset == 2 && bi.size == 3, 1);
	expect("BatchInitialize", sceAjmBatchInitialize(g_bb, 256, &bi), 0);
	expect("the info: buffer, offset 0, size", bi.buffer == g_bb && bi.offset == 0 && bi.size == 256, 1);
	uint32_t par[3] = { 2, 48000, 0 };
	struct gapless gl = { 1500, 100, 0 };
	struct bbuf ib[2] = { { in, 10 }, { in + 10, 20 } }, ob[2] = { { out, 100 }, { out + 100, 200 } };
	expect("JobInitialize, 12 bytes of parameters", sceAjmBatchJobInitialize(&bi, op, par, 12, &r8), 0);
	expect("... a 48-byte record", bi.offset, 48);
	expect("JobClearContext: 32 bytes", sceAjmBatchJobClearContext(&bi, op, &r8) == 0 && bi.offset == 80, 1);
	expect("JobSetGaplessDecode: 40 bytes", sceAjmBatchJobSetGaplessDecode(&bi, op, &gl, 1, &r8) == 0 && bi.offset == 120, 1);
	expect("JobSetResampleParametersEx: 40 bytes",
	       sceAjmBatchJobSetResampleParametersEx(&bi, op, 1.5f, 0.0f, 0, &r8) == 0 && bi.offset == 160, 1);
	expect("JobGetResampleInfo: 32 bytes", sceAjmBatchJobGetResampleInfo(&bi, op, &rr) == 0 && bi.offset == 192, 1);
	expect("JobDecode: 64 bytes", sceAjmBatchJobDecode(&bi, op, in, 10, out, 100, &d) == 0 && bi.offset == 256, 1);
	expect("a full buffer: 0x80930007", sceAjmBatchJobClearContext(&bi, op, &r8), (int)0x80930007);
	expect("... the offset unchanged", bi.offset, 256);
	bi.offset = 0;
	expect("JobDecodeSplit, 2 + 2 buffers: (2 + 2) * 16 + 0x20 bytes",
	       sceAjmBatchJobDecodeSplit(&bi, op, ib, 2, ob, 2, &d) == 0 && bi.offset == 96, 1);
	expect("256 buffers on a side: 0x80930005", sceAjmBatchJobDecodeSplit(&bi, op, ib, 256, ob, 1, &d), (int)0x80930005);
	expect("a builder without info: 0x80930005", sceAjmBatchJobClearContext(NULL, op, &r8), (int)0x80930005);
	expect("resample ratio 0: 0x80930005", sceAjmBatchJobSetResampleParametersEx(&bi, op, 0.0f, 0.0f, 0, &r8), (int)0x80930005);
	expect("resample ratio NaN: 0x80930005", sceAjmBatchJobSetResampleParametersEx(&bi, op, NAN, 0.0f, 0, &r8), (int)0x80930005);
	expect("resample change infinite: 0x80930005",
	       sceAjmBatchJobSetResampleParametersEx(&bi, op, 1.0f, INFINITY, 0, &r8), (int)0x80930005);
	expect("... none of them wrote a record", bi.offset, 96);

	/* SetResampleParameters (title E's FMOD): the Ex form's record with no change; the flags change nothing */
	{
		static uint8_t ba[64], bx[64], bc[64];
		struct binfo ia, ix, ic;
		sceAjmBatchInitialize(ba, 64, &ia), sceAjmBatchInitialize(bx, 64, &ix), sceAjmBatchInitialize(bc, 64, &ic);
		expect("JobSetResampleParameters(flags 2, 1.5): 40 bytes",
		       sceAjmBatchJobSetResampleParameters(&ia, op, 2, 1.5f, &r8) == 0 && ia.offset == 40, 1);
		sceAjmBatchJobSetResampleParametersEx(&ix, op, 1.5f, 0.0f, 0, &r8);
		expect("... the Ex form's record with change 0, byte for byte", memcmp(ba, bx, 40), 0);
		sceAjmBatchJobSetResampleParametersEx(&ic, op, 1.5f, 0.001f, 0, &r8);
		control("control: the Ex form's record with change 0.001 compared as equal", memcmp(ba, bc, 40) == 0, 1);
		ia.offset = 0;
		expect("... flags 0 gives the same record",
		       sceAjmBatchJobSetResampleParameters(&ia, op, 0, 1.5f, &r8) == 0 && !memcmp(ba, bx, 40), 1);
		ia.offset = 0;
		expect("resample (non-Ex) ratio 0: 0x80930005", sceAjmBatchJobSetResampleParameters(&ia, op, 0, 0.0f, &r8),
		       (int)0x80930005);
		expect("resample (non-Ex) ratio -1: 0x80930005", sceAjmBatchJobSetResampleParameters(&ia, op, 0, -1.0f, &r8),
		       (int)0x80930005);
		expect("resample (non-Ex) ratio NaN: 0x80930005", sceAjmBatchJobSetResampleParameters(&ia, op, 0, NAN, &r8),
		       (int)0x80930005);
		expect("resample (non-Ex) ratio infinite: 0x80930005",
		       sceAjmBatchJobSetResampleParameters(&ia, op, 0, INFINITY, &r8), (int)0x80930005);
		expect("... none of them wrote a record", ia.offset, 0);
		expect("resample (non-Ex) without info: 0x80930005", sceAjmBatchJobSetResampleParameters(NULL, op, 0, 1.0f, &r8),
		       (int)0x80930005);

		/* ErrorDump: reads the record Start filled, leaves it as given, answers 0 */
		struct berr e = { (int32_t)0x80930011, ba, 0x28, (const void *)0x1234 }, keep = e;
		expect("BatchErrorDump: answers 0", sceAjmBatchErrorDump(&ia, &e), 0);
		expect("... the record left as given (an input)", memcmp(&e, &keep, sizeof e), 0);
		struct berr z = { 0, NULL, 0, NULL };
		control("control: the record zeroed (AnyPS5's answer) compared as left", memcmp(&z, &keep, sizeof z), 0);
		expect("BatchErrorDump with no record: answers 0", sceAjmBatchErrorDump(&ia, NULL), 0);
	}
	expect("JobGetStatistics stops", stops(stop_statistics, 0, 0), 7);
	expect("JobDecodeSplit with a null list and a count stops", stops(stop_null_list, op, 0), 7);
	control("control: the initialize record read as 32 bytes", (sceAjmBatchInitialize(g_bb, 256, &bi),
		sceAjmBatchJobInitialize(&bi, op, par, 12, &r8), bi.offset), 32);

	/* start, wait, cancel */
	begin();
	memset(&err, 0xff, sizeof err);
	expect("BatchStart on an unknown context: 0x80930002", sceAjmBatchStart(99, &g_bi, 0, &err, &b1), (int)0x80930002);
	expect("BatchStart without info: 0x80930005", sceAjmBatchStart(g_c, NULL, 0, &err, &b1), (int)0x80930005);
	expect("BatchStart without the batch pointer: 0x80930005", sceAjmBatchStart(g_c, &g_bi, 0, &err, NULL), (int)0x80930005);
	bi = g_bi;
	bi.offset = bi.size + 1;
	expect("BatchStart with an offset past the size: 0x80930005", sceAjmBatchStart(g_c, &bi, 0, &err, &b1), (int)0x80930005);
	expect("... the error record untouched", err.code == -1 && err.cmd_offset == 0xffffffffu, 1);
	/* any priority is accepted (shipped titles pass 10, 0x28, 0x32, 0x5a) and an empty batch too */
	expect("BatchStart of an empty batch (priority 0x28): accepted", sceAjmBatchStart(g_c, &g_bi, 0x28, &err, &b1), 0);
	expect("... the first batch is 1, the error record zeroed (32 bytes)",
	       b1 == 1 && err.code == 0 && !err.job && !err.cmd_offset && !err.job_ra, 1);
	r8.result = r8.internal = -1;
	sceAjmBatchJobClearContext(&g_bi, op, &r8);
	expect("a batch of one job at priority 10 (seen in shipped FMOD code): a second batch, 2",
	       sceAjmBatchStart(g_c, &g_bi, 10, NULL, &b2) == 0 && b2 == 2, 1);
	expect("... the job ran: result 0", r8.result == 0 && r8.internal == 0, 1);
	{
		uint32_t b3 = 0;
		r8.result = r8.internal = -1;
		expect("... and at priority 0: accepted, the job ran",
		       sceAjmBatchStart(g_c, &g_bi, 0, NULL, &b3) == 0 && b3 == 3 && r8.result == 0, 1);
		expect("... its wait", sceAjmBatchWait(g_c, b3, 0, NULL), 0);
	}
	expect("BatchCancel", sceAjmBatchCancel(g_c, b1), 0);
	expect("BatchCancel of an unknown batch: 0x80930004", sceAjmBatchCancel(g_c, 77), (int)0x80930004);
	expect("BatchCancel on an unknown context: 0x80930002", sceAjmBatchCancel(99, b1), (int)0x80930002);
	expect("BatchWait through another context: 0x80930004", sceAjmBatchWait(oc, b1, 0, &err), (int)0x80930004);
	expect("BatchWait on an unknown context: 0x80930002", sceAjmBatchWait(99, b1, 0, &err), (int)0x80930002);
	memset(&err, 0xff, sizeof err);
	expect("BatchWait after the cancel", sceAjmBatchWait(g_c, b1, 0xffffffff, &err), 0);
	expect("... the error record zeroed", err.code == 0 && !err.job_ra, 1);
	expect("BatchWait twice: 0x80930004", sceAjmBatchWait(g_c, b1, 0xffffffff, &err), (int)0x80930004);
	expect("BatchWait of the second", sceAjmBatchWait(g_c, b2, 0, NULL), 0);
	expect("65 batches started and never waited for stop the run", stops(stop_many, op, 0), 7);
	expect("a batch whose offset cuts a record (its head whole) stops the run", stops(stop_malformed, op, 0), 7);
	expect("a batch with 8 bytes after its last record stops the run", stops(stop_malformed, op, 1), 7);
	control("control: a batch waited for twice", sceAjmBatchWait(g_c, b2, 0, NULL), 0);

	/* the jobs' answers before any decode */
	begin();
	sceAjmBatchJobClearContext(&g_bi, 0x12345, &r8);
	sceAjmBatchJobClearContext(&g_bi, op, &r8b);
	expect("a batch of two jobs", run(), 0);
	expect("a job on an instance that does not exist: result 4", r8.result == 4 && r8.internal == 0, 1);
	expect("... and the next job ran: result 0", r8b.result == 0 && r8b.internal == 0, 1);
	d = decode(op, in, 0, out, 0);
	expect("a decode before the initialize job: result 1", d.result, 1);
	expect("... only the 8-byte result written", (uint32_t)d.consumed == 0xaaaaaaaau && d.guard[0] == 0xaa, 1);
	expect("Opus parameters of 4 bytes: result 4", init_opus(op, 2, 48000, 0, 4), 4);
	expect("0 channels: result 4", init_opus(op, 0, 48000, 0, 12), 4);
	expect("9 channels: result 4", init_opus(op, 9, 48000, 0, 12), 4);
	expect("rate 0: result 4", init_opus(op, 2, 0, 0, 12), 4);
	expect("3 channels in mapping family 0: result 4", init_opus(op, 3, 48000, 0, 12), 4);
	expect("... the instance still not initialized", decode(op, in, 0, out, 0).result, 1);
	expect("44100 Hz stops", stops(stop_init, op, 0), 7);
	expect("mapping family 2 stops", stops(stop_init, op, 1), 7);
	expect("mapping family 255 with 2 channels stops", stops(stop_init, op, 2), 7);
	expect("an initialize job on a codec 14 instance stops (only ATRAC9 and Opus are decoded)", stops(stop_init, v14, 3), 7);
	expect("8 bytes of parameters (no family): result 0", init_opus(op2, 1, 48000, 77, 8), 0);
	expect("mono in family 255: result 0", init_opus(op2, 1, 48000, 255, 12), 0);
	control("control: 3 channels in family 0 taken", init_opus(op2, 3, 48000, 0, 12), 0);

	/* the decode: one packet per job, as title D's builders ask */
	expect("initialize: stereo, 48000 Hz, family 0", init_opus(op, 2, 48000, 0, 12), 0);
	long wrong = 0;
	uint64_t total = 0;
	for (int k = 0; k < NPK; k++) {
		size_t n = framed(in, k, 1);
		d = decode(op, in, n, got + k * SPP * 2, SPP * 4);
		total += SPP;
		wrong += d.result != 0 || d.internal != 0 || d.consumed != (int32_t)n || d.produced != SPP * 4 ||
			 d.total != total || d.guard[0] != 0xaa || d.guard[7] != 0xaa;
	}
	expect("12 packets, a job each: result 0, the packet consumed, 3840 bytes, the running total, 24 bytes written", wrong, 0);
	expect("the PCM is FFmpeg's decode of the packets, exactly", differ(got, g_ref, NPK * SPP * 2, 0, NULL), 0);
	expect("... and libopus' decode within OPUS_TOL", differ(got, g_lib, NPK * SPP * 2, OPUS_TOL, &max), 0);
	printf("[ajm] largest difference from libopus' decode: %d S16 steps (bound %d)\n", max, OPUS_TOL);
	control("control: the PCM against the decode one packet later", differ(got, g_ref + SPP * 2, (NPK - 1) * SPP * 2, 0, NULL), 0);
	control("control: the PCM against libopus' decode with the channels swapped",
		differ(got, g_lib + 1, NPK * SPP * 2 - 1, OPUS_TOL, NULL), 0);

	/* three packets in two input buffers cut inside the first, two output buffers: one packet goes */
	expect("initialize again (a new decoder)", init_opus(op, 2, 48000, 0, 12), 0);
	size_t n3 = framed(in, 0, 3), one = 2 + (size_t)g_len[0];
	struct bbuf si[2] = { { in, 7 }, { in + 7, n3 - 7 } }, so[2] = { { out, 1002 }, { out + 1002, SPP * 4 - 1002 + 400 } };
	memset(&d, 0xaa, sizeof d);
	memset(out, 0x55, sizeof out);
	begin();
	int built = sceAjmBatchJobDecodeSplit(&g_bi, op, si, 2, so, 2, &d);
	memset(si, 0, sizeof si);       /* the title may reuse its lists once the builder returned */
	memset(so, 0, sizeof so);
	expect("DecodeSplit (its lists cleared after the builder: captured by it)", built | run(), 0);
	expect("... result 0, the first packet consumed, one packet of PCM",
	       d.result == 0 && d.consumed == (int32_t)one && d.produced == SPP * 4 && d.total == SPP, 1);
	expect("... the PCM across both output buffers", !memcmp(out, g_ref, SPP * 4), 1);
	expect("... and nothing behind it", out[SPP * 4] == 0x55, 1);
	/* the answers by which side ran out */
	d = decode(op, in + one, 2 + (size_t)g_len[1] - 1, out, SPP * 4);
	expect("a packet cut short: result 8 (partial input), nothing consumed or written",
	       d.result == 8 && d.consumed == 0 && d.produced == 0 && d.total == SPP, 1);
	d = decode(op, in + one, 1, out, SPP * 4);
	expect("one byte of input: result 8", d.result == 8 && d.consumed == 0, 1);
	d = decode(op, in, 0, out, SPP * 4);
	expect("no input: result 8", d.result == 8 && d.produced == 0, 1);
	d = decode(op, in + one, 2 + (size_t)g_len[1], out, 0);
	expect("no room: result 0x10 (not enough room), nothing consumed", d.result == 0x10 && d.consumed == 0, 1);
	uint8_t zero[4] = { 0, 0, 1, 2 };
	d = decode(op, zero, 4, out, SPP * 4);
	expect("a packet count of 0: result 2 (invalid data)", d.result == 2 && d.consumed == 0, 1);
	d = decode(op, in + one, 2 + (size_t)g_len[1], out, SPP * 4);
	expect("the second packet after all that: its PCM",
	       d.result == 0 && d.produced == SPP * 4 && !memcmp(out, g_ref + SPP * 2, SPP * 4), 1);

	/* room for 500 frames: the rest of the packet waits and leaves first in the next job */
	expect("initialize again", init_opus(op, 2, 48000, 0, 12), 0);
	d = decode(op, in, one, got, 500 * 4 + 3);
	expect("room for 500 frames and 3 bytes: 2000 bytes, the packet consumed", d.result == 0 && d.consumed == (int32_t)one &&
	       d.produced == 2000 && d.total == SPP, 1);
	rr = resample_info(op);
	expect("GetResampleInfo: result 0, ratio 1, 460 samples held, the reserved words 0",
	       rr.result == 0 && rr.ratio == 1.0f && rr.samples == 460 && rr.reserved[0] == 0 && rr.reserved[7] == 0, 1);
	d = decode(op, in + one, 2 + (size_t)g_len[1], got + 1000, SPP * 4);
	expect("the next job: the 460 held frames, then 500 of the next packet (460 held again)",
	       d.result == 0 && d.consumed == 2 + g_len[1] && d.produced == SPP * 4 && d.total == 2 * SPP, 1);
	expect("... 460 held now", resample_info(op).samples, 460);
	d = decode(op, in, 0, got + 1000 + SPP * 2, SPP * 4);
	expect("a job without input: the 460 held frames, result 0", d.result == 0 && d.produced == 460 * 4, 1);
	expect("the three jobs' PCM is the two packets' decode", differ(got, g_ref, 2 * SPP * 2, 0, NULL), 0);
	control("control: 460 held frames read as 420", rr.samples, 420);

	/* gapless: 100 samples dropped at the start, 1500 in all */
	expect("initialize again", init_opus(op, 2, 48000, 0, 12), 0);
	begin();
	r8.result = -1;
	sceAjmBatchJobSetGaplessDecode(&g_bi, op, &gl, 1, &r8);
	expect("SetGaplessDecode (total 1500, skip 100, reset): result 0", run() == 0 && r8.result == 0, 1);
	framed(in, 0, 3);
	size_t o0 = 0, o1 = one, o2 = one + 2 + (size_t)g_len[1];
	d = decode(op, in + o0, one, got, SPP * 4);
	expect("the first packet: 860 samples", d.result == 0 && d.produced == 860 * 4 && d.total == 860, 1);
	d = decode(op, in + o1, 2 + (size_t)g_len[1], got + 860 * 2, SPP * 4);
	expect("the second: 640, the total reached", d.result == 0 && d.produced == 640 * 4 && d.total == 1500, 1);
	d = decode(op, in + o2, 2 + (size_t)g_len[2], out, SPP * 4);
	expect("the third: consumed, nothing out", d.result == 0 && d.consumed == 2 + g_len[2] && d.produced == 0 && d.total == 1500, 1);
	expect("the PCM is the decode's samples 100..1599", differ(got, g_ref + 200, 1500 * 2, 0, NULL), 0);
	control("control: the PCM against the decode from sample 0", differ(got, g_ref, 1500 * 2, 0, NULL), 0);
	begin();
	sceAjmBatchJobClearContext(&g_bi, op, &r8);
	expect("ClearContext: result 0", run() == 0 && r8.result == 0, 1);
	d = decode(op, in + o0, one, got, SPP * 4);
	expect("after it the counts start again: 860 samples, total 860", d.produced == 860 * 4 && d.total == 860, 1);
	gl.total = 0;
	gl.skip = 0;
	begin();
	sceAjmBatchJobSetGaplessDecode(&g_bi, op, &gl, 0, &r8);
	run();
	d = decode(op, in + o1, 2 + (size_t)g_len[1], got, SPP * 4);
	expect("SetGaplessDecode without reset keeps the total: 860 + 960", d.produced == SPP * 4 && d.total == 1820, 1);
	begin();
	sceAjmBatchJobSetGaplessDecode(&g_bi, op, &gl, 1, &r8);
	run();
	d = decode(op, in + o2, 2 + (size_t)g_len[2], got, SPP * 4);
	expect("... with reset it starts at 0: 960", d.total, 960);

	/* the resampler: 1.5 decoded frames per output frame */
	expect("initialize again", init_opus(op, 2, 48000, 0, 12), 0);
	begin();
	sceAjmBatchJobSetResampleParametersEx(&g_bi, op, 1.5f, 0.0f, 0, &r8);
	expect("SetResampleParametersEx(1.5, 0): result 0", run() == 0 && r8.result == 0, 1);
	size_t made = 0;
	for (int k = 0; k < 4; k++) {
		size_t n = framed(in, k, 1);
		d = decode(op, in, n, (uint8_t *)got + made, SPP * 4);
		made += (size_t)d.produced;
	}
	size_t nw = made / 4;
	long on = 0;
	double rmax = 0;
	expect("four packets at ratio 1.5: 3840 / 1.5 output frames within RS_TOL", labs((long)nw - 2560) <= RS_TOL, 1);
	expect("... each the decode linearly interpolated at k * 1.5, within 0.5 step",
	       rs_check(got, g_ref, 2, nw, 1.5, 4 * SPP, 0.5, &rmax, &on), 0);
	expect("... a frame on a decoded frame (k even) equals it", on, 0);
	printf("[ajm] %zu frames at ratio 1.5; largest difference from the interpolation: %.2f S16 steps (bound 0.5)\n", nw, rmax);
	rr = resample_info(op);
	expect("GetResampleInfo: ratio 1.5, at most RS_TOL frames held",
	       rr.ratio == 1.5f && rr.samples >= 0 && rr.samples <= RS_TOL, 1);
	expect("... decoded frames = output frames * 1.5 + held, within RS_TOL",
	       fabs((double)nw * 1.5 + rr.samples - 4 * SPP) <= RS_TOL, 1);
	expect("... the decoder's count is in decoded samples", d.total, 4 * SPP);
	control("control: the resampled PCM against the decode itself", differ(got, g_ref, nw * 2, 1, NULL), 0);
	/* the ratio's change: added after each output frame (the library's unit) */
	expect("initialize again", init_opus(op, 2, 48000, 0, 12), 0);
	begin();
	sceAjmBatchJobSetResampleParametersEx(&g_bi, op, 1.0f, 0.001f, 0, &r8);
	run();
	d = decode(op, in, framed(in, 0, 1), got, SPP * 4);
	rr = resample_info(op);
	double ramp = 1.0 + 0.001 * (d.produced / 4);
	printf("[ajm] ratio 1 changing by 0.001: %d frames, the ratio %.6f after them\n", d.produced / 4, rr.ratio);
	expect("ratio 1 changing by 0.001: fewer than 960 frames out", d.produced > 0 && d.produced < SPP * 4, 1);
	expect("... the ratio after them: 1 + frames * 0.001 within 1e-4, above 1.5",
	       fabs(rr.ratio - ramp) < 1e-4 && rr.ratio > 1.5f, 1);

	/* 5.1 in mapping family 1 */
	static uint8_t in6[4002];
	static int16_t got6[NPK6 * SPP * 6];
	expect("initialize: 6 channels, family 1", init_opus(op6, 6, 48000, 1, 12), 0);
	wrong = 0;
	for (int k = 0; k < NPK6; k++) {
		in6[0] = (uint8_t)g_len6[k];
		in6[1] = (uint8_t)(g_len6[k] >> 8);
		memcpy(in6 + 2, g_pk6[k], (size_t)g_len6[k]);
		d = decode(op6, in6, 2 + (size_t)g_len6[k], got6 + k * SPP * 6, SPP * 12);
		wrong += d.result != 0 || d.produced != SPP * 12;
	}
	expect("three 5.1 packets: 11520 bytes each", wrong, 0);
	expect("... FFmpeg's decode with the encoder's own header, exactly", differ(got6, g_ref6, NPK6 * SPP * 6, 0, NULL), 0);

	at9_tests();

	/* the context's batches and decoders go with it */
	begin();
	sceAjmBatchJobClearContext(&g_bi, op, &r8);
	expect("a batch left started", sceAjmBatchStart(g_c, &g_bi, 0x28, NULL, &b1), 0);
	expect("finalize", sceAjmFinalize(g_c), 0);
	expect("BatchWait after it: 0x80930002", sceAjmBatchWait(g_c, b1, 0, NULL), (int)0x80930002);
	expect("BatchStart after it: 0x80930002", sceAjmBatchStart(g_c, &g_bi, 0x28, NULL, &b1), (int)0x80930002);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint32_t c1 = 0, c2 = 0;
	expect("initialize", sceAjmInitialize(0, &c1), 0);
	expect("first context is 1", c1, 1);
	expect("second context", sceAjmInitialize(0, &c2) == 0 && c2 == 2, 1);
	expect("null context pointer: 0x80930005", sceAjmInitialize(0, NULL), (int)0x80930005);
	/* the reserved word is not checked: title D's 0x300000000 and 0x20 give contexts like 0 does */
	uint32_t rs3 = 0, rs4 = 0;
	expect("reserved 0x300000000: a context", sceAjmInitialize(0x300000000ll, &rs3) == 0 && rs3 == 3, 1);
	expect("reserved 0x20: a context", sceAjmInitialize(0x20, &rs4) == 0 && rs4 == 4, 1);
	expect("... both finalized", sceAjmFinalize(rs3) | sceAjmFinalize(rs4), 0);

	expect("register ATRAC9 (1)", sceAjmModuleRegister(c1, 1, 0), 0);
	expect("non-zero reserved: 0x80930005", sceAjmModuleRegister(c1, 1, 1), (int)0x80930005);
	expect("register on an unknown context stops", stops(reg3, 99, 1), 7);

	uint32_t i1 = 0, i2 = 0;
	uint64_t fl = 0;
	expect("create an ATRAC9 instance", sceAjmInstanceCreate(c1, 1, 0x1234, &i1), 0);
	expect("instance = codec << 14 | slot", i1 >> 14, 1);
	expect("slot not 0", (i1 & 0x3fff) != 0, 1);
	expect("flags kept", ariel_ajm_instance(c1, i1, &fl) == 0 && fl == 0x1234, 1);
	expect("a second instance differs", sceAjmInstanceCreate(c1, 1, 0, &i2) == 0 && i2 != i1, 1);
	expect("instance on an unknown context: 0x80930002", sceAjmInstanceCreate(77, 1, 0, &i2), (int)0x80930002);
	expect("instance of a codec not registered stops", stops(create2, c1, 2), 7);
	expect("instance on the other context is not this one's", ariel_ajm_instance(c2, i1, NULL), -1);
	expect("destroy on the wrong context: 0x80930003", sceAjmInstanceDestroy(c2, i1), (int)0x80930003);
	expect("destroy on an unknown context: 0x80930002", sceAjmInstanceDestroy(77, i1), (int)0x80930002);
	expect("destroy", sceAjmInstanceDestroy(c1, i1), 0);
	expect("destroyed twice: 0x80930003", sceAjmInstanceDestroy(c1, i1), (int)0x80930003);

	expect("unregister", sceAjmModuleUnregister(c1, 1), 0);
	expect("unregister twice stops", stops(sceAjmModuleUnregister, c1, 1), 7);
	expect("finalize", sceAjmFinalize(c1), 0);
	expect("its instances went with it", ariel_ajm_instance(c1, i2, NULL), -1);
	expect("finalize twice stops", stops(fin, c1, 0), 7);
	uint32_t c3 = 0;
	expect("a new context gets a new number", sceAjmInitialize(0, &c3) == 0 && c3 == 5, 1);

	/* C5: once the slot counter wraps (0x4000 slots), a live instance's id is not handed out again */
	uint32_t kept = 0, again = 0;
	int same = 0, fails = 0;
	expect("register ATRAC9 on context 3", sceAjmModuleRegister(c3, 1, 0), 0);
	expect("a long-lived instance", sceAjmInstanceCreate(c3, 1, 0, &kept), 0);
	for (int n = 0; n < 0x4000 + 16; n++) {
		if (sceAjmInstanceCreate(c3, 1, 0, &again)) {
			fails++;
			break;
		}
		same += again == kept;
		sceAjmInstanceDestroy(c3, again);
	}
	expect("0x4010 creates past the wrap all answered", fails, 0);
	expect("none of them got the live instance's id", same, 0);
	expect("the live instance is still there", ariel_ajm_instance(c3, kept, NULL), 0);
	expect("destroy it", sceAjmInstanceDestroy(c3, kept), 0);

	/* control: an instance expected on the other context must be seen as wrong */
	int before = g_bad;
	printf("[ajm] control (must fail):\n");
	expect("control: ATRAC9 instance of context 2 found on context 1", ariel_ajm_instance(c3, i2, NULL), 0);
	g_checks--;
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ajm] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
	}

	batch_tests();

	printf("[ajm] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
