// SPDX-License-Identifier: MIT
/*
 * Project Ariel - blending probe (sdk/PROPOSAL-blend.md, before the decision): what the CB does on
 * this board with raw blend registers, before the SDK has a blend API.
 *
 *   blend_probe --cb HEX [--sx HEX|default] [--src R,G,B,A] [--tol 0|1] [--control off]
 *               [--size WxH] [--iters N] [--bgra] [--vs FILE] [--ps FILE]
 *
 * Two questions the sources leave open on gfx1013 (RB+ present, not allowed; RADV writes
 * SX_MRT0_BLEND_OPT anyway, radeonsi never does, PS5 command buffers were never seen writing it):
 *   1. Is SX_MRT0_BLEND_OPT read at all? The same blend with several SX words, among them two that
 *      lie about the equation (they tell the SX that the destination, or the source, does not
 *      matter): if every image is the same bit for bit ([hash] lines, compared by the plan), the
 *      SX word is not read on this board.
 *   2. Does the CB apply the blend factors under MIN / MAX? With COMB_MIN / COMB_MAX and factors
 *      other than ONE, the image is judged against both models ("factors ignored", Vulkan's and
 *      D3D's definition, and "factors applied") and the log says which one it matches.
 *
 * The draw is tri_test's triangle (tri_vs.asb, NGG default, run on this board in
 * 20261105-133051-phase3) with tri_fs.asb's constant color --src. Test code only: after the SDK's
 * calls, the probe writes CB_BLEND0_CONTROL (0x28780) and, unless --sx default, SX_MRT0_BLEND_OPT
 * (0x28760) with ariel_cmd_set_context_regs(), one register each ([M-G10] gfx10.json; the SDK's
 * default state has written both to "blending off" before: 0 and 0x06000600).
 *
 * Per iteration: a CP DMA fill sets the whole target to a background (two backgrounds, one per
 * iteration parity, every channel different), then the draw, then the image is read back
 * (direct VRAM read and a GPU copy, compared). Reference per pixel, from the CB_BLEND0_CONTROL
 * fields (gfx10.json BlendOp / CombFunc; the factors this probe supports: ZERO .. SRC_ALPHA_SATURATE):
 *   source s = --src (each component must be exact in FP16: the PS exports FP16_ABGR), destination
 *   d = background byte / 255; color channels by the color equation, alpha by the alpha equation if
 *   SEPARATE_ALPHA_BLEND else by the color one; the result clamped to [0, 1] (CB_COLOR0_INFO
 *   BLEND_CLAMP, UNORM) and rounded to nearest: byte = round(255 * r). A result within 1e-6 of a
 *   rounding tie is reported (the probe's inputs avoid ties).
 *   Inside the triangle (more than 1/32 px from every edge, tri_ref.h): the blend; outside: the
 *   background exactly; the edge band is not judged.
 * Tolerance: --tol 1 (default) accepts a channel 1 LSB off, --tol 0 none; the histogram of
 * (got - expected) per channel is printed either way, so the CB's rounding is recorded, not
 * assumed. Inputs whose results are exact in UNORM8 (0 and 1 components) are run with --tol 0.
 *
 * Control (exit 0 only if seen): --control off draws with CB_BLEND0_CONTROL 0 (blending off: the
 * source overwrites) and judges against --cb: the inside pixels must be wrong where the source and
 * the blend differ. Shows that the destination enters the result the reference computes.
 *
 * Exit codes: 0 ok (or control seen), 1 setup / bad arguments, 2 fence timeout (hang), 3 pixels
 * wrong (or the control not seen, or MIN / MAX matching neither model), 5 a guard or the row
 * padding changed.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"       /* ariel_crc32() */
#include "tri_ref.h"

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       16u

#define R_CB_BLEND0_CONTROL_PROBE       0x28780u        /* [M-G10] gfx10.json */
#define R_SX_MRT0_BLEND_OPT_PROBE       0x28760u

static const float k_tri[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
/* backgrounds, bytes R, G, B, A: every channel different from 0, 255 and from each other */
static const uint8_t k_bg[2][4] = { { 0x40, 0x80, 0xC0, 0x20 }, { 0xF0, 0x10, 0x66, 0xA0 } };

static bool g_bgra;

static uint32_t pack(const uint8_t c[4])
{
	return g_bgra ? (uint32_t)c[2] | (uint32_t)c[1] << 8 | (uint32_t)c[0] << 16 | (uint32_t)c[3] << 24
		      : (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
}

static void unpack(uint32_t v, uint8_t c[4])
{
	uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
	c[0] = g_bgra ? b[2] : b[0];
	c[1] = b[1];
	c[2] = g_bgra ? b[0] : b[2];
	c[3] = b[3];
}

/* blend factor (gfx10.json BlendOp) for channel ch (3 = alpha) */
static int factor(unsigned f, unsigned ch, const double s[4], const double d[4], double *out)
{
	switch (f) {
	case 0: *out = 0; return 0;                             /* BLEND_ZERO */
	case 1: *out = 1; return 0;                             /* BLEND_ONE */
	case 2: *out = s[ch]; return 0;                         /* SRC_COLOR */
	case 3: *out = 1 - s[ch]; return 0;                     /* ONE_MINUS_SRC_COLOR */
	case 4: *out = s[3]; return 0;                          /* SRC_ALPHA */
	case 5: *out = 1 - s[3]; return 0;                      /* ONE_MINUS_SRC_ALPHA */
	case 6: *out = d[3]; return 0;                          /* DST_ALPHA */
	case 7: *out = 1 - d[3]; return 0;                      /* ONE_MINUS_DST_ALPHA */
	case 8: *out = d[ch]; return 0;                         /* DST_COLOR */
	case 9: *out = 1 - d[ch]; return 0;                     /* ONE_MINUS_DST_COLOR */
	case 10: *out = ch == 3 ? 1 : fmin(s[3], 1 - d[3]); return 0;   /* SRC_ALPHA_SATURATE */
	default: return -1;
	}
}

/* the expected byte of channel ch; minmax_applied: MIN / MAX of the weighted terms instead of the
 * plain ones. *tie: the result is within 1e-6 of a rounding tie. */
static int blend_channel(uint32_t cb, unsigned ch, const double s[4], const double d[4], bool minmax_applied,
			 uint8_t *out, bool *tie)
{
	const bool sep = cb >> 29 & 1, alpha = ch == 3 && sep;
	const unsigned sf = alpha ? cb >> 16 & 31 : cb & 31, fn = alpha ? cb >> 21 & 7 : cb >> 5 & 7;
	const unsigned df = alpha ? cb >> 24 & 31 : cb >> 8 & 31;
	double r;
	if (!(cb >> 30 & 1)) {
		r = s[ch];                                      /* ENABLE 0: the source */
	} else {
		double S, D;
		if (factor(sf, ch, s, d, &S) || factor(df, ch, s, d, &D))
			return -1;
		const double a = s[ch] * S, b = d[ch] * D;
		switch (fn) {
		case 0: r = a + b; break;                       /* COMB_DST_PLUS_SRC */
		case 1: r = a - b; break;                       /* COMB_SRC_MINUS_DST */
		case 2: r = minmax_applied ? fmin(a, b) : fmin(s[ch], d[ch]); break;     /* COMB_MIN_DST_SRC */
		case 3: r = minmax_applied ? fmax(a, b) : fmax(s[ch], d[ch]); break;     /* COMB_MAX_DST_SRC */
		case 4: r = b - a; break;                       /* COMB_DST_MINUS_SRC */
		default: return -1;
		}
	}
	r = fmin(1.0, fmax(0.0, r)) * 255.0;
	*tie = fabs(r - floor(r) - 0.5) < 1e-6;
	*out = (uint8_t)floor(r + 0.5);
	return 0;
}

static bool is_minmax(uint32_t cb)
{
	unsigned c = cb >> 5 & 7, a = cb >> 21 & 7;
	return (cb >> 30 & 1) && (c == 2 || c == 3 || ((cb >> 29 & 1) && (a == 2 || a == 3)));
}

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 0;
	}
	size_t n = fread(buf, 1, max, f);
	fclose(f);
	return n;
}

static uint64_t count_not(const uint32_t *p, uint64_t ndw, uint32_t want)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i++)
		bad += p[i] != want;
	return bad;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2, tol = 1;
	uint32_t cb_val = 0, sx_val = 0;
	bool have_cb = false, sx_default = false, ctl_off = false, bad = false;
	float src[4] = { 1.0f, 0.0f, 0.5f, 0.25f };
	const char *vs_path = "tests/graphics/tri_vs.asb", *ps_path = "tests/graphics/tri_fs.asb";
	static const struct option lo[] = {
		{ "cb", required_argument, 0, 'c' }, { "sx", required_argument, 0, 'x' },
		{ "src", required_argument, 0, 's' }, { "tol", required_argument, 0, 't' },
		{ "control", required_argument, 0, 'C' }, { "size", required_argument, 0, 'S' },
		{ "iters", required_argument, 0, 'i' }, { "bgra", no_argument, 0, 'B' },
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'f' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'c': cb_val = (uint32_t)strtoul(optarg, NULL, 16); have_cb = true; break;
		case 'x':
			if (!strcmp(optarg, "default"))
				sx_default = true;
			else
				sx_val = (uint32_t)strtoul(optarg, NULL, 16);
			break;
		case 's': bad |= sscanf(optarg, "%f,%f,%f,%f", &src[0], &src[1], &src[2], &src[3]) != 4; break;
		case 't': tol = (unsigned)strtoul(optarg, NULL, 0); bad |= tol > 1; break;
		case 'C': ctl_off = !strcmp(optarg, "off"); bad |= !ctl_off; break;
		case 'S': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'B': g_bgra = true; break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		default: bad = true; break;
		}
	}
	/* each source component in [0, 1] and exact in FP16 (a multiple of 2^-11 is, below 1) */
	for (unsigned i = 0; i < 4; i++)
		bad |= !(src[i] >= 0.0f && src[i] <= 1.0f) || src[i] * 2048.0f != floorf(src[i] * 2048.0f);
	if (bad || !have_cb || w < 64 || h < 64 || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS) {
		printf("usage: %s --cb HEX [--sx HEX|default] [--src R,G,B,A (each a multiple of 1/2048 in 0..1)] "
		       "[--tol 0|1] [--control off] [--size WxH] [--iters 1..%u] [--bgra] [--vs FILE] [--ps FILE]\n",
		       argv[0], MAX_ITERS);
		return 1;
	}
	/* the reference must be computable for every background */
	const double s[4] = { src[0], src[1], src[2], src[3] };
	for (unsigned k = 0; k < 2; k++)
		for (unsigned ch = 0; ch < 4; ch++) {
			double d[4];
			for (unsigned i = 0; i < 4; i++)
				d[i] = k_bg[k][i] / 255.0;
			uint8_t o;
			bool tie;
			if (blend_channel(cb_val, ch, s, d, false, &o, &tie) || blend_channel(cb_val, ch, s, d, true, &o, &tie)) {
				printf("[error] CB_BLEND0_CONTROL 0x%08x: a factor or function this probe does not model\n", cb_val);
				return 1;
			}
		}

	int rc = 1;
	struct ariel_device dev;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	if (ariel_device_open(&dev, NULL, true))
		return 1;
	ariel_device_print(&dev);
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &dev)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	struct ariel_color_target rt;
	char err[256] = "";
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = g_bgra ? ARIEL_COLOR_B8G8R8A8_UNORM : ARIEL_COLOR_R8G8B8A8_UNORM };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	const uint64_t region = GUARD_BYTES + rt.size_bytes + GUARD_BYTES;
	if (ariel_heap_create(&dev, &vram, "vram", ARIEL_HEAP_VRAM, region + (2 << 20), true) ||
	    ariel_heap_create(&dev, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&dev, &readback, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size)
		goto out;
	struct ariel_vs vs;
	struct ariel_ps ps;
	if (ariel_vs_load_blob(&vs, &dev, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &dev, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	if (vs.abi.arg_bytes != 24 || ps.abi.arg_bytes != 16) {
		fprintf(stderr, "[error] expected tri_vs (24-byte args) and tri_fs (16-byte args)\n");
		goto out;
	}
	struct ariel_alloc area, copy;
	if (!ariel_heap_alloc(&vram, region, 1 << 16, &area) || !ariel_heap_alloc(&readback, region, 1 << 16, &copy))
		goto out;
	rd.va = area.va + GUARD_BYTES;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_ring_init(&ring, &dev, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	if (!img)
		goto out;
	struct tri_ref ref;
	if (tri_ref_init(&ref, k_tri, w, h))
		goto out;
	const uint32_t gpu_cb = ctl_off ? 0u : cb_val;
	printf("[cfg] target %ux%u %s; CB_BLEND0_CONTROL 0x%08x (GPU) / 0x%08x (reference); SX_MRT0_BLEND_OPT %s 0x%08x; "
	       "source %.6g %.6g %.6g %.6g; tolerance %u LSB; %u iteration(s)%s\n", w, h, g_bgra ? "B8G8R8A8" : "R8G8B8A8",
	       gpu_cb, cb_val, sx_default ? "left at the default state's" : "written", sx_default ? 0x06000600u : sx_val,
	       s[0], s[1], s[2], s[3], tol, iters, ctl_off ? "  CONTROL: blending off on the GPU" : "");

	const uint64_t guard_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0, mm_ign = 0, mm_app = 0;
	uint64_t hist[4][5] = { { 0 } };        /* per channel: <= -2, -1, 0, +1, >= +2 */
	for (unsigned k = 0; k < iters; k++) {
		const uint8_t *bg = k_bg[k & 1];
		const uint32_t bgv = pack(bg);
		double d[4];
		uint8_t want[4], want_app[4];
		bool tie = false;
		for (unsigned i = 0; i < 4; i++)
			d[i] = bg[i] / 255.0;
		for (unsigned ch = 0; ch < 4; ch++) {
			bool t1, t2;
			blend_channel(cb_val, ch, s, d, false, &want[ch], &t1);
			blend_channel(cb_val, ch, s, d, true, &want_app[ch], &t2);
			tie |= t1 || t2;
		}
		printf("[ref] iteration %u: background %02x %02x %02x %02x (0x%08x) -> expected inside %02x %02x %02x %02x",
		       k, bg[0], bg[1], bg[2], bg[3], bgv, want[0], want[1], want[2], want[3]);
		if (is_minmax(cb_val))
			printf(" (factors ignored), %02x %02x %02x %02x (factors applied)", want_app[0], want_app[1], want_app[2],
			       want_app[3]);
		printf("%s\n", tie ? "  WARNING: a result on a rounding tie" : "");

		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, bgv, true);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_vs(&fr.cb, &vs);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, k_tri, 24);
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, 0);
		ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, src, 16);
		/* the probe's own register writes (test code, not an SDK call) */
		ok &= ariel_cmd_set_context_regs(&fr.cb, R_CB_BLEND0_CONTROL_PROBE, &gpu_cb, 1);
		if (!sx_default)
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_SX_MRT0_BLEND_OPT_PROBE, &sx_val, 1);
		ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: draw frame fence did not signal (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}
		memcpy(img, area.cpu, region);
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		if (!ariel_cmd_copy(&fr.cb, copy.va, area.va, region, true) || ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: copy frame fence did not signal\n", k);
			rc = 2;
			goto out;
		}
		printf("[hash] iteration %u: color 0x%08x\n", k, ariel_crc32(img + guard_dw, rt.size_bytes));
		if (memcmp(img, copy.cpu, region) && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ\n", k);

		/* per pixel */
		uint64_t in = 0, in_bad = 0, in_ign = 0, in_app = 0, out = 0, out_bad = 0, edge = 0, pad_bad = 0;
		uint64_t ih[4][5] = { { 0 } };
		unsigned shown = 0;
		const uint32_t *ci = img + guard_dw;
		const unsigned row_dw = rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				const int cls = tri_ref_classify(&ref, x + 0.5, y + 0.5);
				if (cls == TRI_OUT) {
					out++;
					if (row[x] != bgv && shown++ < 6)
						printf("[px]  (%u, %u) outside: 0x%08x, expected 0x%08x\n", x, y, row[x], bgv);
					out_bad += row[x] != bgv;
					continue;
				}
				if (cls != TRI_IN) {
					edge++;
					continue;
				}
				in++;
				uint8_t got[4];
				unpack(row[x], got);
				bool good = true, eq_ign = true, eq_app = true;
				for (unsigned ch = 0; ch < 4; ch++) {
					const int diff = (int)got[ch] - (int)want[ch];
					ih[ch][diff <= -2 ? 0 : diff >= 2 ? 4 : diff + 2]++;
					good &= (unsigned)abs(diff) <= tol;
					eq_ign &= got[ch] == want[ch];
					eq_app &= got[ch] == want_app[ch];
				}
				in_ign += eq_ign;
				in_app += eq_app;
				if (!good) {
					in_bad++;
					if (shown++ < 6)
						printf("[px]  (%u, %u) inside: %02x %02x %02x %02x, expected %02x %02x %02x %02x\n", x,
						       y, got[0], got[1], got[2], got[3], want[0], want[1], want[2], want[3]);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != bgv;
		}
		const uint64_t g1 = count_not(img, guard_dw, bgv), g2 = count_not(img + guard_dw + rt.size_bytes / 4, guard_dw, bgv);
		printf("[blend] iteration %u: inside %" PRIu64 " px, %" PRIu64 " beyond tolerance; outside %" PRIu64 " px, %" PRIu64
		       " changed; edge band %" PRIu64 " not judged; padding %" PRIu64 ", guards %" PRIu64 " + %" PRIu64 " changed; "
		       "got - expected per channel (R G B A) [<=-2 -1 0 +1 >=+2]:", k, in, in_bad, out, out_bad, edge, pad_bad, g1, g2);
		for (unsigned ch = 0; ch < 4; ch++) {
			printf(" [%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "]", ih[ch][0], ih[ch][1], ih[ch][2],
			       ih[ch][3], ih[ch][4]);
			for (unsigned b = 0; b < 5; b++)
				hist[ch][b] += ih[ch][b];
		}
		printf("\n");
		if (is_minmax(cb_val)) {
			printf("[minmax] iteration %u: inside pixels equal to the 'factors ignored' model %" PRIu64 " / %" PRIu64
			       ", to the 'factors applied' model %" PRIu64 " / %" PRIu64 "\n", k, in_ign, in, in_app, in);
			mm_ign += in && in_ign == in;
			mm_app += in && in_app == in;
		}
		const bool bounds_ok = !pad_bad && !g1 && !g2 && !out_bad;
		if (ctl_off) {
			ctl_seen += bounds_ok && in && in_bad > 0;
		} else {
			bad_iters += !in || in_bad;
			guard_iters += !bounds_ok;
		}
	}
	if (ctl_off) {
		const bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control off: blending off on the GPU seen as wrong inside pixels in %u of %u iterations\n",
		       seen ? "[ok]" : "[ERROR]", ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	if (is_minmax(cb_val)) {
		const bool same = mm_ign == iters && mm_app == iters;
		printf("[minmax] the image matches %s\n", same ? "both models (the inputs do not tell them apart)" :
		       mm_ign == iters ? "the 'factors ignored' model in every iteration" :
		       mm_app == iters ? "the 'factors applied' model in every iteration" : "neither model");
		if (mm_ign != iters && mm_app != iters)
			bad_iters += 1;
		else if (mm_app == iters && !same)
			bad_iters = 0;          /* a finding, not a failure: the reference was the ignored model */
	}
	printf("[blend] total got - expected per channel (R G B A) [<=-2 -1 0 +1 >=+2]:");
	for (unsigned ch = 0; ch < 4; ch++)
		printf(" [%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "]", hist[ch][0], hist[ch][1], hist[ch][2],
		       hist[ch][3], hist[ch][4]);
	printf("\n");
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] blend as the reference in all %u iterations (tolerance %u LSB), outside = background, padding and "
		       "guards intact, direct read = GPU copy\n", iters, tol);
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;
out:
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&dev);
	printf("[end] exit code %d\n", rc);
	return rc;
}
