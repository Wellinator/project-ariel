// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 4b: a texture sampled in the pixel shader, on the board.
 *
 *   tex_test [--size WxH] [--iters N] [--control other-table|linear|bgra|sw0|last-below|lod0-ps|mimg-dmask1]
 *            [--vs tri_tex_vs.asb] [--ps tri_tex_fs.asb]
 *            [--atx FILE.atx [--level L [--via lod|range] | --implicit]] [--mimg-patch a0] [--samp-w3-or HEX]
 *
 * The pair tri_tex.vert / tri_tex.frag (code = RADV's, make radv-cmp): the VS writes the smooth
 * uv = p * 0.5 + 0.5, the PS returns textureLod(sampler2D(tex, smp), uv, 0) through its resource
 * table (TABLE32 user SGPR, set 0: binding 0 the texture, binding 1 the sampler). Render node, no
 * screen, no sudo (gfx-ok).
 *
 * Per iteration k one frame: CP DMA fills the region with CLEAR_k, then default state, color
 * target, VS, PS, the (VS, PS) input table, viewport = target, scissor = an inner rectangle, one
 * triangle (-1, -1) (3, -1) (-1, 3) that covers the whole viewport (the scissor clips it); fence.
 * Read back directly and through a GPU copy (must be equal).
 *
 * Texture: (W/2)x(H/2) R8G8B8A8_UNORM, linear (desc.h), texel (u, v) = a hash of (u, v, k), row
 * padding = PAD. Nearest, clamp to edge. With the viewport = the target, pixel (x, y) gets
 * uv = ((x + 0.5) / W, (y + 0.5) / H), i.e. texel coordinate (x + 0.5) / 2: always 1/4 or 3/4
 * into texel (x / 2, y / 2), never near an edge, so the interpolation's rounding cannot change
 * the texel. RGBA8 -> float -> FP16 (round toward zero, the PS export) -> UNORM8 (round to
 * nearest, observed in step 4a) gives the byte back (error < 1/4 step), so the expected color is
 * the texel itself: **bit-exact per pixel**. Outside the scissor: CLEAR_k exactly.
 *
 * --atx FILE (sdk/PROPOSAL-mips-tiling.md step 2; texture.h): the texture is a .atx blob written by
 * tools/texc with the known pattern (tools/texc/tex_pattern.h), loaded by ariel_texture_blob_parse()
 * and copied as is to an address aligned for its swizzle mode; the descriptor is the whole chain,
 * the sampler's max LOD 0, so level 0 is read. Its size must be (W/2)x(H/2). The expected pixel is
 * level 0's pattern texel as the format returns it: RGBA8 (b0, b1, b2, b3), BGRA8 (b2, b1, b0, b3),
 * R8 (b0, 0, 0, 255), R8G8 (b0, b1, 0, 255); bit-exact by the same argument (sRGB is refused: the
 * decode is not exact in an UNORM8 target). This is the board's word on the layout addrlib gives
 * (texc) and on the bytes RADV's host image copy gives, where the two differ.
 *
 * --level L (with --atx; sdk/PROPOSAL-mips-tiling.md step 4, board test 1, "explicit level"): level L
 * is read instead of level 0, and its logical size max(1, dim >> L) (rounded down) must be
 * (W/2)x(H/2). Two independent ways (--via): "lod" (default), the sampler's MIN_LOD = MAX_LOD = L on
 * the whole chain (the shader's LOD 0 is clamped up to L); "range", the descriptor's level range
 * L..last (ariel_desc_image_set_level_range(), GNM setMipLevelRange) and LOD 0. Expected: level L's
 * pattern texels, bit-exact. A level of an odd chain checks that the texture unit addresses the
 * rounded-down size (the rounded-up one would move the texel centers).
 *
 * --implicit (with --atx; step 4, board test 2, "implicit LOD, exact where it is derivable"): the
 * pixel shader is tri_tex_mip_fs.asb (texture(), the level chosen by the texture unit) unless --ps
 * names another, the sampler allows every level (MIN_LOD 0, MAX_LOD 15, mip NEAREST), and level 0 is
 * 2^k times the target in both dimensions (k >= 0). Then uv = (x + 0.5) / W moves exactly 2^k level-0
 * texels per pixel in x and in y, the LOD is exactly k, and level k is read at its texel centers:
 * pixel (x, y) = level k's texel (x, y), bit-exact. last-below: the descriptor's levels 0..k-1, so the
 * sampler clamps to level k - 1 (read at every other texel): pixels differ. lod0-ps (k >= 1): the
 * pixel shader with textureLod(uv, 0) instead: level 0 is read, so pixels differ (the right image
 * comes from the implicit LOD, not from the sampler's settings).
 *
 * --blend (with --atx, an R8 texture; step 4, board test 3, "the font atlas shape"): the pixel shader
 * is tri_tex_alpha_fs.asb (the argument block's color, --color R,G,B, alpha = the texture's red
 * channel), the target is filled with one of tri_blend_test's two backgrounds per iteration, and
 * straight alpha blending is bound through the SDK (ariel_blend_control_*(): color SRC_ALPHA, ADD,
 * ONE_MINUS_SRC_ALPHA; alpha ONE, ADD, ONE_MINUS_SRC_ALPHA, separate: tri_blend_test's "alpha",
 * text over the screen). The same level and texel as without --blend; the texel's byte b is the
 * coverage. The model per pixel is blend_ref.h with the source (color, a(b)), where a(b) is what the
 * shader exports: b / 255 in FP32 (the texture unit's UNORM8 conversion) converted to FP16 rounding
 * toward zero (v_cvt_pkrtz_f16_f32, tests/graphics/aco/tri_tex_alpha_fs). Tolerance: blend_ref.h's, 0 on
 * channels whose result is exact in UNORM8 (b = 0: the background; b = 255: the color where it is
 * exact) and --tol (default 1 LSB) on rounded ones. Reported, not judged: the histogram of got -
 * expected per channel, the distinct coverage values judged, and how many pixels equal the FP16 model
 * and the model with the exact alpha b / 255 where the two differ (which one the CB sees).
 * Outside the scissor: the background exactly. Controls (every inside pixel must be the PLANTED
 * state's model, and some pixels must be predicted to differ from the intended one by more than the
 * tolerances): other-table (the complement texture: coverage 255 - b), blend-off (no blend control
 * bound: the source overwrites). --ref-only: no device and no .atx needed: the model's table, hand
 * arithmetic for three coverage values, and each control's visibility (make check runs it).
 *
 * Controls (exit 0 only if the checks see the defect):
 *   other-table  the PS gets a second table whose texture is the complement: every inside pixel wrong
 *   linear       the sampler filters LINEAR: at 1/4 / 3/4 it blends neighbors, so pixels differ
 *   bgra         the texture descriptor says B8G8R8A8: R and B swap (pixels with R != B differ)
 *   sw0          (--atx, a tiled chain) the descriptor's SW_MODE [24:20] forced to 0: the tiled bytes
 *                are read as linear rows, so pixels differ
 *   last-below   (--level L >= 1, --via lod) the descriptor's level range 0..L-1: the sampler clamps
 *                to level L-1, whose texels differ from level L's
 *   blend-off    (--blend) no blend control bound: the pixels are the shader's output, not blended
 *
 *   mimg-dmask1  the PS's image_sample words patched in the heap to DMASK 0x1 (a legal encoding): only
 *                R is written, so the exported RGBA differs; proves a heap patch reaches the GPU
 *
 * --mimg-patch a0 (tests/plans/graphics-mimga0.tests, attended: may freeze the board): after the
 * pixel shader is loaded, every MIMG image_sample (op 0x20) in the heap's copy of its code gets op
 * bit 7 (word 0 bit 0) set: opcode 0xa0, which a PS5 title's pixel shaders use and LLVM does not
 * define. Third-party, level 3, unverified: Kyty (MIT, ShaderParse.cpp) names 0xa0 image_sample_a;
 * AnyPS5 decodes it as image_sample with an "adjust" flag on S# dword 3's reserved bits and reports
 * a gfx1036 measurement with the texels of 0x20; gfx1013 is unmeasured. The checks stay those of the
 * same command without the option (the control). Exit 1 if the shader has no image_sample
 * (tri_tex_mip_fs.asb, --atx --implicit, has one) or the length walk meets an encoding it does not
 * know.
 *
 * --samp-w3-or HEX: ORs HEX into word 3 of the sampler descriptor (S#). gfx10 defines there only
 * BORDER_COLOR_PTR [11:0] and BORDER_COLOR_TYPE [31:30] (Mesa src/amd/registers/gfx10-rsrc.json:499-504,
 * the file gfx10.3 uses too; ac_descriptors.c:131-157 writes nothing else below GFX11), so HEX may
 * touch only bits 12-29 (refused otherwise). The title's pixel shaders put a per-quad mask
 * (s_quadmask_b64 << 12) there before their 0xa0 sample. The descriptor word is printed before and
 * after, and read back from each table in the heap after the write (exit 1 if the bits are not there).
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels wrong (or a
 * control not detected), 5 a guard or row padding corrupted.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/texture.h"
#include "../../tools/texc/tex_pattern.h"
#include "blend_ref.h"
#include "texel.h"

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       100u
#define PAD             0xDEADBEEFu

static const float k_big[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };

enum control { CTL_NONE, CTL_OTHER_TABLE, CTL_LINEAR, CTL_BGRA, CTL_SW0, CTL_LAST_BELOW, CTL_LOD0_PS, CTL_BLEND_OFF,
	       CTL_MIMG_DMASK1 };

/* --blend: tri_blend_test's backgrounds, bytes R, G, B, A (every channel different) */
static const uint8_t k_bg[2][4] = { { 0x40, 0x80, 0xC0, 0x20 }, { 0xF0, 0x10, 0x66, 0xA0 } };

/* --blend: what the pixel shader exports as alpha for coverage byte b: b / 255 in FP32, then FP16
 * rounded toward zero (v_cvt_pkrtz_f16_f32). b >= 1 gives a normal FP16 in [2^-8, 1]: 11 significant
 * bits, so the value is truncated to a multiple of 2^(e - 10) for b / 255 in [2^e, 2^(e+1)). */
static double alpha_fp16(unsigned b)
{
	const float f = (float)b / 255.0f;
	if (f <= 0.0f || f >= 1.0f)
		return f;
	int e;
	frexpf(f, &e);                  /* f = m * 2^e, m in [0.5, 1) */
	const double q = ldexp(1.0, e - 11);
	return floor((double)f / q) * q;
}

/* --blend: the model for each coverage byte over background bg (the control blend-off: word 0) */
struct atlas_model {
	struct blend_out want[2][256];          /* the intended state, per background */
	struct blend_out exact_a[2][256];       /* the same with the exact alpha b / 255 (reported) */
	struct blend_out off[2][256];           /* no blend control bound */
};

static int atlas_model_init(struct atlas_model *m, uint32_t word, const float color[3])
{
	for (unsigned k = 0; k < 2; k++)
		for (unsigned b = 0; b < 256; b++) {
			struct blend_in in = { .word = word, .mask = 0xF };
			for (unsigned c = 0; c < 3; c++)
				in.src[c] = color[c];
			in.src[3] = alpha_fp16(b);
			struct blend_in ex = in, off = in;
			ex.src[3] = b / 255.0;
			off.word = 0;
			if (blend_ref(&in, k_bg[k], &m->want[k][b]) || blend_ref(&ex, k_bg[k], &m->exact_a[k][b]) ||
			    blend_ref(&off, k_bg[k], &m->off[k][b]))
				return -1;
		}
	return 0;
}

static bool within(const uint8_t got[4], const struct blend_out *o, unsigned tol)
{
	for (unsigned ch = 0; ch < 4; ch++)
		if ((unsigned)abs((int)got[ch] - (int)o->byte[ch]) > (o->exact[ch] ? 0u : tol))
			return false;
	return true;
}

/* two models more than both tolerances apart in some channel: a pixel cannot match both */
static bool apart(const struct blend_out *a, const struct blend_out *b, unsigned tol)
{
	for (unsigned ch = 0; ch < 4; ch++)
		if ((unsigned)abs((int)a->byte[ch] - (int)b->byte[ch]) > (a->exact[ch] ? 0u : tol) + (b->exact[ch] ? 0u : tol))
			return true;
	return false;
}

static uint32_t pack_rgba(const uint8_t c[4])
{
	return (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
}

/* --blend --ref-only: the model's table, hand arithmetic, each control's visibility */
static int atlas_ref_only(const struct atlas_model *m, unsigned tol)
{
	unsigned fail = 0;
	for (unsigned k = 0; k < 2; k++) {
		unsigned exact = 0, ties = 0, alt = 0, vis_off = 0, vis_other = 0;
		for (unsigned b = 0; b < 256; b++) {
			const struct blend_out *o = &m->want[k][b];
			exact += o->exact[0] && o->exact[1] && o->exact[2] && o->exact[3];
			ties += o->tie;
			alt += memcmp(o->byte, m->exact_a[k][b].byte, 4) != 0;
			vis_off += apart(o, &m->off[k][b], tol);
			vis_other += apart(o, &m->want[k][255 - b], tol);
		}
		printf("[ref] background %u (%02x %02x %02x %02x): 256 coverage values, %u exact in every channel, %u with a "
		       "channel on a rounding tie (tolerance %u covers both sides), %u where the exact alpha b / 255 rounds "
		       "differently; visible against blend-off %u / 256, against other-table %u / 256\n", k, k_bg[k][0],
		       k_bg[k][1], k_bg[k][2], k_bg[k][3], exact, ties, tol, alt, vis_off, vis_other);
		if (!vis_off || !vis_other) {
			printf("[error] a control cannot be seen on background %u\n", k);
			fail++;
		}
	}
	/* by hand, background 0 = 64 128 192 32, color 1 0 0.75, the alpha preset (color SRC_ALPHA,
	 * ONE_MINUS_SRC_ALPHA; alpha ONE, ONE_MINUS_SRC_ALPHA):
	 *   b = 0:   a = 0: the background 64 128 192, A = 0 + 32 * 1 = 32; all exact
	 *   b = 255: a = 1: R 255, G 0 (exact), B 191.25 -> 191 (rounded), A 255 (exact)
	 *   b = 128: 128 / 255 = 0.5019608 in FP32; FP16 RTZ (ulp 2^-11 in [0.5, 1)): 1028 / 2048 =
	 *            0.501953125. R = 64 + 191 a = 159.873 -> 160; G = 128 (1 - a) = 63.75 -> 64;
	 *            B = 192 - 0.75 a = 191.624 -> 192; A = 32 + 223 a = 143.936 -> 144 */
	static const struct {
		unsigned b;
		uint8_t want[4];
		bool exact[4];
	} hand[] = {
		{ 0, { 64, 128, 192, 32 }, { true, true, true, true } },
		{ 255, { 255, 0, 191, 255 }, { true, true, false, true } },
		{ 128, { 160, 64, 192, 144 }, { false, false, false, false } },
	};
	const bool default_color = m->want[0][255].byte[0] == 255 && m->want[0][255].byte[1] == 0 &&
				   m->want[0][255].byte[2] == 191;
	for (unsigned i = 0; default_color && i < sizeof hand / sizeof hand[0]; i++) {
		const struct blend_out *o = &m->want[0][hand[i].b];
		const bool ok = !memcmp(o->byte, hand[i].want, 4) && !memcmp(o->exact, hand[i].exact, sizeof o->exact);
		printf("%s model = arithmetic by hand: coverage %u over background 0: %u %u %u %u, exact %d %d %d %d\n",
		       ok ? "[ok]  " : "[FAIL]", hand[i].b, o->byte[0], o->byte[1], o->byte[2], o->byte[3], o->exact[0],
		       o->exact[1], o->exact[2], o->exact[3]);
		fail += !ok;
	}
	/* a(1): 1 / 255 = 0.0039216 in [2^-8, 2^-7): ulp 2^-18, floor(0.0039216 * 2^18) = 1028 */
	const bool fp16_ok = alpha_fp16(128) == 1028.0 / 2048.0 && alpha_fp16(255) == 1.0 && alpha_fp16(0) == 0.0 &&
			     alpha_fp16(1) == 1028.0 / 262144.0;
	printf("%s a(b): a(0) = 0, a(1) = 1028 / 2^18, a(128) = 1028 / 2^11, a(255) = 1 (FP16 rounded toward zero)\n",
	       fp16_ok ? "[ok]  " : "[FAIL]");
	fail += !fp16_ok;
	printf("%s reference only, %u failure(s)\n[end] exit code %d\n", fail ? "[ERROR]" : "[ok]", fail, fail ? 3 : 0);
	return fail ? 3 : 0;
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

/* the pattern of iteration k (texel.h) */
static uint32_t texel(uint32_t u, uint32_t v, uint32_t k)
{
	return texel_pattern(u, v, k);
}

/* --atx: level L texel (u, v) of the pattern as the texture returns it, in the RGBA8 target */
static uint32_t atx_texel(uint32_t format, unsigned level, uint32_t u, uint32_t v)
{
	uint32_t b[4];
	for (unsigned c = 0; c < 4; c++)
		b[c] = ariel_tex_pattern_byte(level, u, v, c);
	switch (format) {
	case ARIEL_TEX_R8G8B8A8_UNORM: return b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24;
	case ARIEL_TEX_B8G8R8A8_UNORM: return b[2] | b[1] << 8 | b[0] << 16 | b[3] << 24;
	case ARIEL_TEX_R8G8_UNORM: return b[0] | b[1] << 8 | 0xFFu << 24;
	default: return b[0] | 0xFFu << 24;    /* R8 */
	}
}

static uint64_t count_not(const uint32_t *p, uint64_t ndw, uint32_t want)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i++)
		bad += p[i] != want;
	return bad;
}

/*
 * --mimg-patch, --control mimg-dmask1: the gfx10 instruction lengths, the rules of
 * ariel_gfx10_insn_dwords()
 * (system/libs/agc_flat_slot.c:120-196: LLVM SIInstrFormats.td and the *Instructions.td encodings,
 * each form checked with llvm-mc -mcpu=gfx1013), copied here so this test links the SDK only.
 * The dwords of the instruction at w (w[1] read only for a 2-dword base), 0 for an encoding the
 * rules do not know.
 */
static unsigned a0_src0_extra(uint32_t src0)
{
	return src0 == 0xffu || src0 == 0xf9u || src0 == 0xfau || src0 == 0xe9u || src0 == 0xeau;
}

static unsigned a0_insn_dwords(const uint32_t *w, uint32_t left)
{
	const uint32_t w0 = w[0];
	if (w0 >> 23 == 0x17du)                         /* SOP1: SSRC0 [7:0] */
		return 1 + ((w0 & 0xffu) == 0xffu);
	if (w0 >> 23 == 0x17eu)                         /* SOPC: SSRC0 [7:0], SSRC1 [15:8] */
		return 1 + ((w0 & 0xffu) == 0xffu || (w0 >> 8 & 0xffu) == 0xffu);
	if (w0 >> 23 == 0x17fu)                         /* SOPP */
		return 1;
	if (w0 >> 28 == 0xbu)                           /* SOPK: s_setreg_imm32_b32 (op 0x15) has a literal */
		return 1 + ((w0 >> 23 & 0x1fu) == 0x15u);
	if (w0 >> 30 == 2u)                             /* SOP2: SSRC0 [7:0], SSRC1 [15:8] */
		return 1 + ((w0 & 0xffu) == 0xffu || (w0 >> 8 & 0xffu) == 0xffu);
	if (w0 >> 25 == 0x3fu || w0 >> 25 == 0x3eu)     /* VOP1, VOPC: SRC0 [8:0] */
		return 1 + a0_src0_extra(w0 & 0x1ffu);
	if (!(w0 >> 31)) {                              /* VOP2: the madmk / madak / fmamk / fmaak forms carry K */
		unsigned op = w0 >> 25 & 0x3fu;
		bool k = op == 0x20u || op == 0x21u || op == 0x2cu || op == 0x2du || op == 0x37u || op == 0x38u;
		uint32_t src0 = w0 & 0x1ffu;
		return 1 + (k || src0 == 0xffu) + (src0 == 0xf9u || src0 == 0xfau || src0 == 0xe9u || src0 == 0xeau);
	}
	switch (w0 >> 26) {
	case 0x32u:                                     /* VINTRP */
		return 1;
	case 0x33u: case 0x35u:                         /* VOP3P, VOP3: SRC0..2 in w1 [8:0] [17:9] [26:18] */
		if (left < 2)
			return 0;
		return 2 + ((w[1] & 0x1ffu) == 0xffu || (w[1] >> 9 & 0x1ffu) == 0xffu || (w[1] >> 18 & 0x1ffu) == 0xffu);
	case 0x3cu:                                     /* MIMG: NSA [2:1], address dwords past the 2 */
		return 2 + (w0 >> 1 & 3u);
	case 0x36u: case 0x37u: case 0x38u: case 0x3au: case 0x3du: case 0x3eu:
		return 2;                               /* DS, FLAT, MUBUF, MTBUF, SMEM, EXP */
	}
	return 0;
}

/*
 * The patch of every MIMG image_sample (gfx10 MIMG word 0 [31:26] = 0x3c, op{6-0} [24:18] = 0x20,
 * op{7} in bit 0, DMASK [11:8]: LLVM SIInstrFormats.td MIMGe_gfx10 / MIMGe):
 *   MIMG_PATCH_A0      op{7} set: opcode 0xa0, which LLVM / ACO / AMD's RDNA ISA XML do not define
 *   MIMG_PATCH_DMASK1  DMASK 0x1 (a legal image_sample: llvm-mc -mcpu=gfx1013 decodes 0xf0800108 as
 *                      image_sample v0, ... dmask:0x1): only R is written, so the RGBA the shader
 *                      exports is wrong; the control that proves a heap patch reaches the GPU
 * Walked instruction by instruction (a literal or a MIMG's second dword is never read as an
 * instruction). Returns how many words were patched (0 = none: the caller refuses), or -1 for an
 * encoding the walk does not know or an instruction past the end. One line: the count, then each
 * dword offset with its old and new word.
 */
/* --samp-w3-or: the bits gfx10 leaves undefined in S# word 3 (see the header) */
#define SAMP_W3_DEFINED 0xC0000FFFu

/* the table's sampler word 3 as the heap holds it, against what was put: 0 equal, -1 not (printed) */
static int samp_w3_check(const void *table, unsigned off_smp, uint32_t want, unsigned t)
{
	const uint32_t got = ((const volatile uint32_t *)table)[off_smp / 4 + 3];
	if (got == want)
		return 0;
	fprintf(stderr, "[error] --samp-w3-or: table %u's sampler word 3 reads 0x%08x in the heap, 0x%08x was put\n",
		t, got, want);
	return -1;
}

enum mimg_patch { MIMG_PATCH_NONE, MIMG_PATCH_A0, MIMG_PATCH_DMASK1 };

static int mimg_patch(uint32_t *code, uint32_t ndw, enum mimg_patch kind)
{
	const char *what = kind == MIMG_PATCH_A0 ? "--mimg-patch a0" : "--control mimg-dmask1";
	char line[1024];
	int n = 0, len = 0;
	for (uint32_t i = 0; i < ndw;) {
		const unsigned d = a0_insn_dwords(&code[i], ndw - i);
		if (!d || d > ndw - i) {
			fprintf(stderr, "[error] %s: dword %u (0x%08x): %s; nothing judged\n", what, i, code[i],
				d ? "the instruction runs past the code's end" : "an encoding the length walk does not know");
			return -1;
		}
		const uint32_t w0 = code[i];
		if (w0 >> 26 == 0x3cu && (w0 >> 18 & 0x7fu) == 0x20u && !(w0 & 1u)) {
			const uint32_t nw = kind == MIMG_PATCH_A0 ? w0 | 1u : (w0 & ~0xf00u) | 0x100u;
			if (nw != w0) {
				code[i] = nw;
				n++;
				if (len < (int)sizeof line - 48)
					len += snprintf(line + len, sizeof line - (size_t)len, " dw %u 0x%08x -> 0x%08x;", i, w0, nw);
			}
		}
		i += d;
	}
	printf("[cfg] %s: %d MIMG image_sample (op 0x20) word(s) set to %s:%s\n", what, n,
	       kind == MIMG_PATCH_A0 ? "op 0xa0 (word 0 bit 0 = op{7})" : "DMASK 0x1 (word 0 [11:8])", n ? line : " none");
	return n;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2;
	enum control ctl = CTL_NONE;
	const char *vs_path = "tests/graphics/tri_tex_vs.asb", *ps_path = "tests/graphics/tri_tex_fs.asb", *atx_path = NULL;
	unsigned level = 0;
	bool via_range = false, level_given = false, implicit = false, ps_given = false;
	bool blend = false, refonly = false, mimg_a0 = false;
	uint32_t samp_w3_or = 0;
	unsigned tol = 1;
	float color[3] = { 1.0f, 0.0f, 0.75f };
	bool bad = false;
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' },
		{ "iters", required_argument, 0, 'i' },
		{ "control", required_argument, 0, 'c' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ "atx", required_argument, 0, 'a' },
		{ "level", required_argument, 0, 'l' },
		{ "via", required_argument, 0, 'w' },
		{ "implicit", no_argument, 0, 'm' },
		{ "blend", no_argument, 0, 'b' },
		{ "color", required_argument, 0, 'k' },
		{ "tol", required_argument, 0, 't' },
		{ "ref-only", no_argument, 0, 'R' },
		{ "mimg-patch", required_argument, 0, 'A' },
		{ "samp-w3-or", required_argument, 0, 'S' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'c':
			ctl = !strcmp(optarg, "other-table") ? CTL_OTHER_TABLE : !strcmp(optarg, "linear") ? CTL_LINEAR :
			      !strcmp(optarg, "bgra") ? CTL_BGRA : !strcmp(optarg, "sw0") ? CTL_SW0 :
			      !strcmp(optarg, "last-below") ? CTL_LAST_BELOW : !strcmp(optarg, "lod0-ps") ? CTL_LOD0_PS :
			      !strcmp(optarg, "blend-off") ? CTL_BLEND_OFF : !strcmp(optarg, "mimg-dmask1") ? CTL_MIMG_DMASK1 :
			      (enum control)-1;
			break;
		case 'b': blend = true; break;
		case 'k': bad |= sscanf(optarg, "%f,%f,%f", &color[0], &color[1], &color[2]) != 3; break;
		case 't': tol = (unsigned)strtoul(optarg, NULL, 0); bad |= tol > 1; break;
		case 'R': refonly = true; break;
		case 'S': {
			char *end;
			unsigned long v = strtoul(optarg, &end, 16);
			samp_w3_or = (uint32_t)v;
			bad |= *end || !v || v > 0xFFFFFFFFul || (samp_w3_or & SAMP_W3_DEFINED);
			break;
		}
		case 'A': mimg_a0 = !strcmp(optarg, "a0"), bad |= !mimg_a0; break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg, ps_given = true; break;
		case 'm': implicit = true; break;
		case 'a': atx_path = optarg; break;
		case 'l': level = (unsigned)strtoul(optarg, NULL, 0), level_given = true; break;
		case 'w':
			via_range = !strcmp(optarg, "range");
			bad |= !via_range && strcmp(optarg, "lod");
			break;
		default: bad = true; break;
		}
	}
	if (bad || (int)ctl < 0 || (mimg_a0 && ctl != CTL_NONE) || w < 8 || h < 8 || w > 8192 || h > 8192 || (w | h) & 1 ||
	    !iters || iters > MAX_ITERS) {
		printf("usage: %s [--size WxH (even, 8..8192)] [--iters 1..%u] [--control other-table|linear|bgra|sw0|last-below|lod0-ps|"
		       "blend-off|mimg-dmask1] [--vs FILE] [--ps FILE] [--atx FILE [--level L [--via lod|range] | --implicit] [--blend "
		       "[--color R,G,B (multiples of 1/2048 in 0..1)] [--tol 0|1] [--ref-only]]] [--mimg-patch a0] "
		       "[--samp-w3-or HEX (bits 12-29 only)]\n", argv[0], MAX_ITERS);
		return 1;
	}
	/* --blend: the color exact in FP16 (a multiple of 2^-11 is, in [0, 1]); the controls it has */
	for (unsigned i = 0; i < 3; i++)
		bad |= !(color[i] >= 0.0f && color[i] <= 1.0f) || color[i] * 2048.0f != floorf(color[i] * 2048.0f);
	if (bad || (refonly && !blend) || (blend && (implicit || (ctl != CTL_NONE && ctl != CTL_OTHER_TABLE &&
							      ctl != CTL_BLEND_OFF))) || (ctl == CTL_BLEND_OFF && !blend)) {
		fprintf(stderr, "[error] --color must be 3 multiples of 1/2048 in 0..1; --ref-only needs --blend; --blend takes "
			"no --implicit and only the controls other-table and blend-off; blend-off needs --blend\n");
		return 1;
	}
	struct ariel_blend_control bc;
	struct atlas_model *am = NULL;
	if (blend) {
		/* straight alpha, as tri_blend_test's preset "alpha" (text over the screen) */
		ariel_blend_control_init(&bc);
		bool ok = !ariel_blend_control_set_color(&bc, ARIEL_BLEND_SRC_ALPHA, ARIEL_BLEND_FUNC_ADD,
							 ARIEL_BLEND_ONE_MINUS_SRC_ALPHA) &&
			  !ariel_blend_control_set_alpha(&bc, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_ADD,
							 ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
		ariel_blend_control_set_separate_alpha(&bc, true);
		ariel_blend_control_set_enable(&bc, true);
		am = malloc(sizeof *am);
		if (!ok || !am || atlas_model_init(am, bc.cb_blend_control, color)) {
			fprintf(stderr, "[error] the blend equation was refused, or the model does not have it\n");
			return 1;
		}
		printf("[cfg] blend: CB_BLEND0_CONTROL 0x%08x (straight alpha), color %.6g %.6g %.6g, alpha = the texture's R "
		       "(FP16, rounded toward zero); tolerance %u LSB on rounded channels, 0 on exact ones%s\n",
		       bc.cb_blend_control, color[0], color[1], color[2], tol,
		       ctl == CTL_BLEND_OFF ? "  CONTROL: no blend control bound" :
		       ctl == CTL_OTHER_TABLE ? "  CONTROL: the complement texture" : "");
		if (refonly) {
			const int r = atlas_ref_only(am, tol);
			free(am);
			return r;
		}
		if (!atx_path) {
			fprintf(stderr, "[error] --blend draws an R8 .atx: --atx FILE\n");
			return 1;
		}
	}
	const unsigned tw = w / 2, th = h / 2;
	/* --atx: the blob, checked by the SDK's loader */
	uint8_t *atx = NULL;
	const void *atx_data = NULL;
	struct ariel_image_info atx_ii;
	if (atx_path) {
		char aerr[256];
		FILE *f = fopen(atx_path, "rb");
		long n = -1;
		if (f && !fseek(f, 0, SEEK_END))
			n = ftell(f);
		if (n <= 0 || n > (64l << 20) || fseek(f, 0, SEEK_SET) || !(atx = malloc((size_t)n)) ||
		    fread(atx, 1, (size_t)n, f) != (size_t)n) {
			fprintf(stderr, "[error] cannot read %s\n", atx_path);
			if (f)
				fclose(f);
			return 1;
		}
		fclose(f);
		if (ariel_texture_blob_parse(atx, (size_t)n, &atx_ii, &atx_data, aerr, sizeof aerr)) {
			fprintf(stderr, "[error] %s refused: %s\n", atx_path, aerr);
			return 1;
		}
		if (level >= atx_ii.levels) {
			fprintf(stderr, "[error] --level %u: %s has %u level(s)\n", level, atx_path, atx_ii.levels);
			return 1;
		}
		if (implicit) {
			/* level 0 = 2^k x the target in both dimensions: k is the level read */
			if (level_given || via_range) {
				fprintf(stderr, "[error] --implicit chooses the level itself: no --level / --via\n");
				return 1;
			}
			for (level = 0; level < 15 && (w << level) < atx_ii.width; level++)
				;
			if ((w << level) != atx_ii.width || (h << level) != atx_ii.height || level >= atx_ii.levels) {
				fprintf(stderr, "[error] --implicit: %s is %ux%u, %u level(s); level 0 must be 2^k x the target "
					"%ux%u in both dimensions, k < levels\n", atx_path, atx_ii.width, atx_ii.height, atx_ii.levels,
					w, h);
				return 1;
			}
			if (!ps_given)
				ps_path = ctl == CTL_LOD0_PS ? "tests/graphics/tri_tex_fs.asb" : "tests/graphics/tri_tex_mip_fs.asb";
		}
		const unsigned lw = ariel_tex_level_dim(atx_ii.width, level), lh = ariel_tex_level_dim(atx_ii.height, level);
		if (implicit ? (lw != w || lh != h) : (lw != tw || lh != th)) {
			fprintf(stderr, "[error] %s: level %u is %ux%u; --size %ux%u reads a %ux%u level\n", atx_path, level, lw,
				lh, w, h, implicit ? w : tw, implicit ? h : th);
			return 1;
		}
		if (atx_ii.format == ARIEL_TEX_R8G8B8A8_SRGB) {
			fprintf(stderr, "[error] %s: level %u is %ux%u, format %u; --size %ux%u needs a %ux%u level, not sRGB\n",
				atx_path, level, lw, lh, atx_ii.format, w, h, tw, th);
			return 1;
		}
		if (ctl == CTL_LOD0_PS && (!implicit || !level || ps_given)) {
			fprintf(stderr, "[error] --control lod0-ps needs --implicit with k >= 1 and no --ps\n");
			return 1;
		}
		if (ctl == CTL_LAST_BELOW && (!level || via_range)) {
			fprintf(stderr, "[error] --control last-below needs --level 1 or more, through the sampler (--via lod)\n");
			return 1;
		}
		if (blend && atx_ii.format != ARIEL_TEX_R8_UNORM) {
			fprintf(stderr, "[error] --blend: %s is format %u, not R8 (the font atlas)\n", atx_path, atx_ii.format);
			return 1;
		}
		if (blend && !ps_given)
			ps_path = "tests/graphics/tri_tex_alpha_fs.asb";
		if ((ctl == CTL_SW0 && atx_ii.sw_mode == ARIEL_SW_LINEAR) || ctl == CTL_BGRA) {
			fprintf(stderr, "[error] --control %s does not apply to %s\n", ctl == CTL_BGRA ? "bgra" : "sw0", atx_path);
			return 1;
		}
	} else if (ctl == CTL_SW0 || ctl == CTL_LAST_BELOW || level_given || via_range || implicit) {
		fprintf(stderr, "[error] --control sw0 / last-below, --level, --via and --implicit need --atx\n");
		return 1;
	}
	/* scissor: an inner rectangle, odd offsets on purpose */
	const unsigned sx = w / 8 + 1, sy = h / 8 + 1, sw = w - 2 * (w / 8) - 3, sh = h - 2 * (h / 8) - 3;

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	char err[256] = "";
	struct ariel_color_target rt;
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	struct ariel_image_desc tex_d[2];
	struct ariel_image_info ii = { .va = 1u << 16, .width = tw, .height = th, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (atx_path) {
		ii = atx_ii;
		ii.va = 1u << 16;
	}
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_desc_image(&tex_d[0], &ii, err, sizeof err)) {
		fprintf(stderr, "[error] targets: %s\n", err);
		goto out;
	}
	const uint64_t region = GUARD_BYTES + rt.size_bytes + GUARD_BYTES, tex_bytes = tex_d[0].size_bytes;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + 2 * tex_bytes + (4 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 2u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;
	static uint32_t blob[2][4096];
	size_t sz[2] = { read_file(vs_path, blob[0], sizeof blob[0]), read_file(ps_path, blob[1], sizeof blob[1]) };
	if (!sz[0] || !sz[1])
		goto out;
	struct ariel_vs vs;
	struct ariel_ps ps;
	if (ariel_vs_load_blob(&vs, &d, &vram, blob[0], sz[0], err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &d, &vram, blob[1], sz[1], err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	const struct ariel_resources *r = &ps.abi.res;
	/* --blend: tri_tex_alpha_fs, the table at argument 0 then the color's 4 dwords (5 user SGPRs) */
	if (vs.abi.arg_bytes != 24 || ps.abi.arg_bytes != (blend ? 24u : 8u) || ps.abi.num_user != (blend ? 5u : 1u) ||
	    ps.abi.user[0].kind != ARIEL_CS_USER_TABLE32 || r->num != 2 || vs.param_mask != 1 || ps.input_mask != 1) {
		fprintf(stderr, "[error] blobs: expected tri_tex_vs (24-byte args, 1 parameter) and %s\n",
			blend ? "tri_tex_alpha_fs (a TABLE32 then 16 bytes of color, 2 bindings, 1 input)"
			      : "tri_tex_fs (one TABLE32, 2 bindings, 1 input)");
		goto out;
	}
	/* --mimg-patch a0, --control mimg-dmask1: the loaded copy in the heap is patched (the blob's code
	 * CRC-32 was checked by the loader on the file's bytes), before any command buffer points at it */
	const enum mimg_patch mp = ctl == CTL_MIMG_DMASK1 ? MIMG_PATCH_DMASK1 : mimg_a0 ? MIMG_PATCH_A0 : MIMG_PATCH_NONE;
	if (mp != MIMG_PATCH_NONE) {
		uint32_t *code = (uint32_t *)(vram.cpu + (ps.va - vram.va));
		const int n = mimg_patch(code, ps.code_bytes / 4, mp);
		__builtin_ia32_sfence();                /* write-combined heap, as the SDK's load_code() */
		if (n <= 0) {
			if (!n)
				fprintf(stderr, "[error] %s has no MIMG image_sample (op 0x20) to patch: nothing to test\n",
					ps_path);
			goto out;
		}
	}
	struct ariel_ps_inputs in;
	ariel_ps_inputs_init(&in, &vs, &ps);
	struct ariel_alloc area, copy, tex[2], tab[2];
	if (!ariel_heap_alloc(&vram, region, 1 << 16, &area) || !ariel_heap_alloc(&readback, region, 1 << 16, &copy))
		goto out;
	for (unsigned t = 0; t < 2; t++)
		if (!ariel_heap_alloc(&vram, tex_bytes, 1u << 16, &tex[t]) ||
		    !ariel_heap_alloc(&tables, r->table_bytes, 256, &tab[t]))
			goto out;
	rd.va = area.va + GUARD_BYTES;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	struct ariel_sampler_desc smp;
	const uint32_t filt = ctl == CTL_LINEAR ? ARIEL_FILTER_LINEAR : ARIEL_FILTER_NEAREST;
	/* --level L --via lod: the LOD the shader asks for (0) clamped to L by the sampler */
	/* --implicit: every level allowed, the texture unit chooses */
	const float lod = atx_path && !via_range ? (float)level : 0.0f;
	struct ariel_sampler_info si = { .mag = filt, .min = filt, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE, .min_lod = implicit ? 0.0f : lod,
					 .max_lod = implicit ? 15.0f : lod };
	if (ariel_desc_sampler(&smp, &si, err, sizeof err)) {
		fprintf(stderr, "[error] sampler: %s\n", err);
		goto out;
	}
	if (samp_w3_or) {
		const uint32_t w3 = smp.dw[3];
		smp.dw[3] |= samp_w3_or;
		printf("[cfg] --samp-w3-or 0x%08x: sampler word 3 0x%08x -> 0x%08x (bits 12-29, undefined on gfx10); read back "
		       "from the heap after each table write\n", samp_w3_or, w3, smp.dw[3]);
	}
	unsigned off_img = 0, off_smp = 0;
	for (unsigned i = 0; i < r->num; i++)
		if (r->b[i].binding == 0)
			off_img = r->b[i].offset;
		else if (r->b[i].binding == 1)
			off_smp = r->b[i].offset;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	if (!img)
		goto out;
	static const char *k_ctl[] = { "", "  CONTROL: other table (complement texture)", "  CONTROL: LINEAR sampler",
				       "  CONTROL: B8G8R8A8 descriptor on RGBA data", "  CONTROL: SW_MODE 0 on tiled data",
				       "  CONTROL: LAST_LEVEL = L - 1", "  CONTROL: textureLod(uv, 0) pixel shader",
				       "  CONTROL: no blend control bound", "  CONTROL: image_sample DMASK 0x1 (patched in the heap)" };
	if (atx_path)
		printf("[cfg] texture from %s: format %u, %ux%u, %u level(s), SW_MODE %u, %" PRIu64 " bytes; level %u read "
		       "(%ux%u) through %s; PS %s\n", atx_path, ii.format, ii.width, ii.height, ii.levels, ii.sw_mode,
		       ii.size_bytes, level, implicit ? w : tw, implicit ? h : th,
		       implicit ? "the implicit LOD (2^k texels per pixel)" :
		       via_range ? "the descriptor's level range" : "the sampler's LOD clamp", ps_path);
	printf("[cfg] color %ux%u R8G8B8A8 linear at 0x%" PRIx64 " (pitch %u); texture %ux%u RGBA8 linear, pitch %u B, "
	       "%s; table %u B (image @%u, sampler @%u) at 0x%016" PRIx64 "; scissor (%u, %u) %ux%u; SPI_PS_INPUT_CNTL_0 "
	       "0x%08x; %u iteration(s)%s\n", w, h, rd.va, rt.pitch_bytes, tw, th, tex_d[0].pitch_bytes,
	       filt == ARIEL_FILTER_LINEAR ? "LINEAR" : "nearest", r->table_bytes, off_img, off_smp, tab[0].va, sx, sy, sw, sh,
	       in.cntl[0], iters, k_ctl[ctl]);

	const uint64_t g_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	for (unsigned k = 0; k < iters; k++) {
		/* --blend: the background is the destination of the blend */
		const uint32_t clear = blend ? pack_rgba(k_bg[k & 1]) : 0x3C5A0000u ^ (k * 0x9E37u);
		/* textures: [0] the pattern of this iteration, [1] its complement; tables point at them */
		for (unsigned t = 0; t < 2; t++) {
			struct ariel_image_info ti = ii;
			ti.va = tex[t].va;
			if (ctl == CTL_BGRA && t == 0)
				ti.format = ARIEL_TEX_B8G8R8A8_UNORM;
			if (ariel_desc_image(&tex_d[t], &ti, err, sizeof err)) {
				fprintf(stderr, "[error] image descriptor: %s\n", err);
				goto out;
			}
			if (atx_path) {
				/* the .atx bytes as they are ([1]: their complement); SW_MODE word 3 [24:20] (desc.h [M-MIP]) */
				volatile uint8_t *p8 = tex[t].cpu;
				const uint8_t *s8 = atx_data;
				for (uint64_t i = 0; i < ii.size_bytes; i++)
					p8[i] = t ? (uint8_t)~s8[i] : s8[i];
				if (ctl == CTL_SW0 && t == 0)
					tex_d[t].dw[3] &= ~(31u << 20);
				/* --via range: the view L..last; last-below: the view 0..L-1 (the control) */
				if ((via_range && ariel_desc_image_set_level_range(&tex_d[t], level, ii.levels - 1)) ||
				    (ctl == CTL_LAST_BELOW && t == 0 && ariel_desc_image_set_level_range(&tex_d[t], 0, level - 1))) {
					fprintf(stderr, "[error] level range refused\n");
					goto out;
				}
				if (ariel_table_put_image(tab[t].cpu, r, 0, 0, &tex_d[t]) ||
				    ariel_table_put_sampler(tab[t].cpu, r, 1, 0, &smp) ||
				    (samp_w3_or && samp_w3_check(tab[t].cpu, off_smp, smp.dw[3], t))) {
					fprintf(stderr, "[error] table writes refused\n");
					goto out;
				}
				continue;
			}
			volatile uint32_t *p = tex[t].cpu;
			const uint32_t row = tex_d[t].pitch_bytes / 4;
			for (uint32_t v = 0; v < th; v++)
				for (uint32_t u = 0; u < row; u++)
					p[(uint64_t)v * row + u] = u < tw ? (t ? ~texel(u, v, k) : texel(u, v, k)) : PAD;
			if (ariel_table_put_image(tab[t].cpu, r, 0, 0, &tex_d[t]) || ariel_table_put_sampler(tab[t].cpu, r, 1, 0, &smp) ||
			    (samp_w3_or && samp_w3_check(tab[t].cpu, off_smp, smp.dw[3], t))) {
				fprintf(stderr, "[error] table writes refused\n");
				goto out;
			}
		}
		__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before the submit */
		const uint64_t table = ctl == CTL_OTHER_TABLE ? tab[1].va : tab[0].va;

		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, clear, true);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_vs(&fr.cb, &vs);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_ps_inputs(&fr.cb, &in);
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, sx, sy, sw, sh);
		ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, k_big, 24);
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, 0);  /* the base vertex (step 5) */
		if (blend) {
			/* the argument block: the table at 0, the color at 8 (its alpha unused by the shader) */
			struct { uint64_t table; float color[4]; } args = { table, { color[0], color[1], color[2], 0.0f } };
			ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, &args, sizeof args);
			if (ctl != CTL_BLEND_OFF)
				ok &= ariel_cmd_set_blend_control(&fr.cb, 0, &bc);
		} else {
			ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, &table, 8);
		}
		ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		unsigned ib_dw = fr.cb.cdw;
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
		uint64_t cdiff = 0;
		const uint32_t *cp = copy.cpu;
		for (uint64_t i = 0; i < region / 4; i++)
			cdiff += cp[i] != img[i];
		if (cdiff && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ in %" PRIu64 " dwords\n", k, cdiff);

		uint64_t inside = 0, outside = 0, wrong_in = 0, wrong_out = 0, pad_bad = 0;
		unsigned shown = 0;
		const uint32_t *ci = img + GUARD_BYTES / 4;
		const unsigned row_dw = rt.pitch_bytes / 4;
		/* --blend: per channel got - expected [<=-2 -1 0 +1 >=+2]; coverage values judged; the pixels
		 * whose FP16 and exact-alpha models differ, and which of the two each equals; for a control,
		 * the pixels predicted to differ from the intended blend (visible) */
		uint64_t bh[4][5] = { { 0 } }, alt_px = 0, alt_fp16 = 0, alt_exact = 0, visible = 0;
		bool seen_cov[256] = { false };
		const unsigned bk = k & 1;
		for (unsigned y = 0; blend && y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				const bool in_sc = x >= sx && x < sx + sw && y >= sy && y < sy + sh;
				if (!in_sc) {
					outside++;
					if (row[x] != clear) {
						wrong_out++;
						if (shown++ < 8)
							printf("[px]  (%u, %u) outside: 0x%08x, expected 0x%08x\n", x, y, row[x], clear);
					}
					continue;
				}
				inside++;
				const unsigned b = ariel_tex_pattern_byte(level, x / 2, y / 2, 0);
				const unsigned bp = ctl == CTL_OTHER_TABLE ? 255u - b : b;     /* the complement's coverage */
				const struct blend_out *want = &am->want[bk][b];
				const struct blend_out *exp = ctl == CTL_BLEND_OFF ? &am->off[bk][b] : &am->want[bk][bp];
				const uint8_t got[4] = { (uint8_t)row[x], (uint8_t)(row[x] >> 8), (uint8_t)(row[x] >> 16),
							 (uint8_t)(row[x] >> 24) };
				seen_cov[b] = true;
				for (unsigned ch = 0; ch < 4; ch++) {
					const int diff = (int)got[ch] - (int)exp->byte[ch];
					bh[ch][diff <= -2 ? 0 : diff >= 2 ? 4 : diff + 2]++;
				}
				if (!ctl && memcmp(want->byte, am->exact_a[bk][b].byte, 4)) {
					alt_px++;
					alt_fp16 += !memcmp(got, want->byte, 4);
					alt_exact += !memcmp(got, am->exact_a[bk][b].byte, 4);
				}
				visible += ctl && apart(want, exp, tol);
				if (!within(got, exp, tol)) {
					wrong_in++;
					if (shown++ < 8)
						printf("[px]  (%u, %u) inside, coverage %u: %02x %02x %02x %02x, expected %02x %02x %02x "
						       "%02x\n", x, y, bp, got[0], got[1], got[2], got[3], exp->byte[0], exp->byte[1],
						       exp->byte[2], exp->byte[3]);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != clear;
		}
		if (blend) {
			unsigned ncov = 0;
			for (unsigned b = 0; b < 256; b++)
				ncov += seen_cov[b];
			printf("[atlas] iteration %u, background %u: %" PRIu64 " inside px, %" PRIu64 " beyond tolerance of %s, "
			       "%u coverage values; got - expected per channel (R G B A) [<=-2 -1 0 +1 >=+2]:", k, bk, inside,
			       wrong_in, ctl ? "the planted state's model" : "the model", ncov);
			for (unsigned ch = 0; ch < 4; ch++)
				printf(" [%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "]", bh[ch][0], bh[ch][1],
				       bh[ch][2], bh[ch][3], bh[ch][4]);
			printf("\n");
			if (ctl)
				printf("[ctl] iteration %u: %" PRIu64 " of %" PRIu64 " inside px predicted to differ from the intended "
				       "blend by more than the tolerances\n", k, visible, inside);
			else
				printf("[atlas] iteration %u: %" PRIu64 " px where the FP16 alpha and the exact alpha b / 255 round "
				       "differently: %" PRIu64 " equal the FP16 model, %" PRIu64 " the exact-alpha one\n", k, alt_px,
				       alt_fp16, alt_exact);
		}
		for (unsigned y = 0; !blend && y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				bool in_sc = x >= sx && x < sx + sw && y >= sy && y < sy + sh;
				uint32_t want = !in_sc ? clear : atx_path ? (implicit ? atx_texel(ii.format, level, x, y) : atx_texel(ii.format, level, x / 2, y / 2)) : texel(x / 2, y / 2, k);
				if (in_sc)
					inside++;
				else
					outside++;
				if (row[x] != want) {
					in_sc ? wrong_in++ : wrong_out++;
					if (shown++ < 8)
						printf("[px]  (%u, %u) %s: 0x%08x, expected 0x%08x\n", x, y, in_sc ? "inside" : "outside",
						       row[x], want);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != clear;
		}
		uint64_t g1 = count_not(img, g_dw, clear), g2 = count_not(img + (GUARD_BYTES + rt.size_bytes) / 4, g_dw, clear);
		printf("[tex] iteration %u: IB %u dwords; %" PRIu64 " px inside the scissor, %" PRIu64 " wrong; %" PRIu64
		       " outside, %" PRIu64 " wrong; row padding %" PRIu64 " changed; guards %" PRIu64 " + %" PRIu64 " changed\n",
		       k, ib_dw, inside, wrong_in, outside, wrong_out, pad_bad, g1, g2);
		bool pixels_ok = inside && !wrong_in && !wrong_out;
		bool bounds_ok = !pad_bad && !g1 && !g2 && !wrong_out;
		if (ctl == CTL_NONE) {
			bad_iters += !pixels_ok;
			guard_iters += !bounds_ok;
		} else {
			/* other-table must break every inside pixel; the others some. --blend: every inside pixel is
			 * the planted state's model, and some of them cannot be the intended blend */
			bool seen = blend ? inside && !wrong_in && visible > 0 :
				    ctl == CTL_OTHER_TABLE ? wrong_in == inside : wrong_in > 0;
			ctl_seen += bounds_ok && seen;
		}
	}
	if (ctl != CTL_NONE) {
		bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control: the checks saw the planted defect in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	if (!bad_iters && !guard_iters && !copy_iters && blend)
		printf("[ok] atlas blended as the model in all %u iterations: every pixel inside the scissor within the "
		       "tolerance (0 where exact), outside = the background, padding and guards intact, direct read = GPU "
		       "copy\n", iters);
	else if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] texture correct in all %u iterations: every pixel inside the scissor = its texel (bit-exact), "
		       "outside = clear, padding and guards intact, direct read = GPU copy\n", iters);
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;

out:
	free(img);
	free(atx);
	free(am);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
