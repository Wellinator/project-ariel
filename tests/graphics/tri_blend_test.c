// SPDX-License-Identifier: MIT
/*
 * Project Ariel - blending on the board through the SDK's calls (sdk/PROPOSAL-blend.md, option A).
 *
 *   tri_blend_test --preset NAME [--src R,G,B,A] [--blend-color R,G,B,A] [--mask HEX] [--bgra]
 *                  [--tol 0|1] [--control off|swap|sx-disabled|no-color|mask-all] [--size WxH]
 *                  [--iters N] [--vs FILE] [--ps FILE] [--kill [--db-shader-control HEX]] [--ref-only]
 *   tri_blend_test --self-test
 *
 * tri_test's triangle (tri_vs.asb, tri_fs.asb: a constant color, --src, default 1, 0, 0.75, 0.25: no
 * component of it or of its blends lands on a rounding tie) over a known background,
 * with a blend control built by ariel_blend_control_*() and bound with
 * ariel_cmd_set_blend_control(0), the blend color (ariel_cmd_set_blend_color(), the presets that
 * use it) and the write mask (--mask: ariel_cmd_set_render_target_mask()). Render node, no screen,
 * no sudo (gfx-ok). The raw-register probe that came first is blend_probe.c; this test is the same
 * draw through the API, on the default state that holds SX_MRT0..7_BLEND_OPT = 0.
 *
 * Presets (color equation; alpha equation if separate):
 *   none         no blend control bound (the default state: blending off)
 *   alpha        SRC_ALPHA, ADD, ONE_MINUS_SRC_ALPHA; alpha ONE, ADD, ONE_MINUS_SRC_ALPHA (text, UI)
 *   premul       ONE, ADD, ONE_MINUS_SRC_ALPHA
 *   add          ONE, ADD, ONE (saturates: BLEND_CLAMP)
 *   const        CONSTANT_COLOR, ADD, ONE_MINUS_CONSTANT_ALPHA; alpha CONSTANT_ALPHA, ADD,
 *                ONE_MINUS_CONSTANT_COLOR (the blend color, default 0.25, 0.5, 0.75, 0.5)
 *   max          MAX, ONE, ONE; alpha MIN, ONE, ONE (the usual MIN / MAX)
 *   max-src      MAX, ONE, ZERO: max(src * 1, dst * 0) = the source on this hardware (the factors
 *                apply); an implementation ignoring the factors would give max(src, dst)
 *   ps5-default  ONE, ADD, ZERO; alpha ONE, ADD, ZERO; separate alpha; NOT enabled: the word
 *                0x20010001, the PS5's default (Kyty, level 3). Must draw as blending off
 *
 * Per iteration: a CP DMA fill sets the target to one of two backgrounds (every channel different),
 * the draw, then the image is read back (direct VRAM read and a GPU copy, compared). Reference per
 * pixel: blend_ref.h (the CB_BLEND0_CONTROL word of the SDK's object, the FP16 source, the UNORM8
 * background, the blend color, the mask; MIN / MAX of the weighted terms; clamp; round to nearest).
 * Inside the triangle (more than 1/32 px from every edge, tri_ref.h): the blend; outside: the
 * background exactly; the edge band is not judged.
 * Tolerance, per channel: 0 where the expected value is exact in UNORM8 (255 * result an integer,
 * or the channel is masked), --tol (default 1 LSB) where it was rounded: the CB's internal blend
 * precision is not documented; the probe's one rounded case matched round-to-nearest exactly. The
 * histogram of got - expected is printed per channel.
 *
 * Controls: the GPU gets a planted state, the reference keeps the intended one. Before drawing, the
 * model must predict images that differ by more than twice the tolerance in some channel (else the
 * control could not be seen: exit 1). Seen (exit 0) only if every judged inside pixel matches the
 * model of the PLANTED state: the image is wrong the way the model says, not just wrong.
 *   off          no blend control bound: the source overwrites
 *   swap         the source and destination factors swapped in the GPU's object
 *   sx-disabled  after the SDK's calls, SX_MRT0_BLEND_OPT = 0x06000600 written raw (RADV's "blending
 *                off" word, the SDK's default state before the proposal): the blend does not happen,
 *                the image is the source's (the probe's finding as a standing check)
 *   no-color     the blend color not written: the constant factors read 0 (the clear state)
 *   mask-all     --mask not applied on the GPU (all four channels written)
 *
 * --kill (title H's missing interface, BOARD-FACTS/community-and-milestones): the vertex shader is tri_uv_vs.asb (unless
 * --vs), which hands the pixel shader the barycentric weight a of vertex 0; the pixel shader is one
 * of tests/graphics/kill/'s, which kill every pixel with a > 0.5 and export the color for the others, and
 * DB_SHADER_CONTROL is written raw after the SDK's calls (test code, not an SDK call) with
 * KILL_ENABLE set: the SDK's word | 0x40, or --db-shader-control's (title H writes 0x50). Inside
 * the triangle, a > 0.5 must stay the background exactly and a < 0.5 must be the blend; pixels
 * with |a - 0.5| < KILL_BAND are not judged (a's gradient is 1 / the distance from vertex 0 to
 * the opposite edge, about 1/540 px at 2560 x 1080: the band is about 1 px on each side, against
 * FP32 interpolation errors far below that).
 * tri_kill_null_fs.asb makes the null export LLVM and ACO make when no lane is left (the control
 * of the method: it must pass); tri_kill_skip_fs.asb skips every export then, as H's shader does
 * (the question). tri_fs.asb under --kill draws the killed half: the check must fail (exit 3).
 * On the board (20261115-135855-phase3) the null export passed and the skip froze the board.
 * --ps-wave32 (with --kill): SPI_PS_IN_CONTROL also written raw, the SDK's word | PS_W32_EN, so the
 * same pixel shader runs as wave32, as title H's does (the SDK loads graphics shaders as wave64
 * only). The kill shaders' code means the same in both sizes (v_cmpx writes exec_lo in wave32, no
 * vcc, no 64-bit mask); RSRC1.VGPRS 0 is 8 VGPRs in wave32 against the 4 they use.
 *
 * --ref-only: no device: the expectations for both backgrounds, the tie check and the control's
 * visibility (make check runs every tri_blend_test line of the plan this way).
 * --self-test: the model against the values the board produced in the probe (run
 * 20261105-150727-phase3-blendprobe) and against arithmetic written out by hand, with a control.
 *
 * Exit codes: 0 ok (or control seen), 1 setup / bad arguments / a rounding tie / a control that
 * cannot be seen, 2 fence timeout (hang), 3 pixels wrong (or a control not seen), 5 a guard or the
 * row padding changed.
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
#include "blend_ref.h"
#include "tri_ref.h"

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       16u
#define SX_BLEND_DISABLED 0x06000600u   /* [M-G10] SX_MRT0_BLEND_OPT: COLOR / ALPHA_COMB_FCN 6 = OPT_COMB_BLEND_DISABLED */
#define KILL_BAND       0.002           /* --kill: |a - 0.5| not judged (comment above) */
#define DB_KILL_ENABLE  (1u << 6)       /* [M-G10] DB_SHADER_CONTROL.KILL_ENABLE */
#define PS_W32_EN       (1u << 15)      /* [M-G10] SPI_PS_IN_CONTROL.PS_W32_EN */

static const float k_tri[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
/* backgrounds, bytes R, G, B, A (blend_probe.c's) */
static const uint8_t k_bg[2][4] = { { 0x40, 0x80, 0xC0, 0x20 }, { 0xF0, 0x10, 0x66, 0xA0 } };

enum control { CTL_NONE, CTL_OFF, CTL_SWAP, CTL_SX_DISABLED, CTL_NO_COLOR, CTL_MASK_ALL };
static const char *const k_ctl_name[] = { "", "off", "swap", "sx-disabled", "no-color", "mask-all" };

struct preset {
	const char *name;
	bool bind, enable, sep, color;
	uint32_t cs, cf, cd, as, af, ad;
};
#define ADD ARIEL_BLEND_FUNC_ADD
static const struct preset k_preset[] = {
	{ "none", false, false, false, false, 0, 0, 0, 0, 0, 0 },
	{ "alpha", true, true, true, false, ARIEL_BLEND_SRC_ALPHA, ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA, ARIEL_BLEND_ONE, ADD,
	  ARIEL_BLEND_ONE_MINUS_SRC_ALPHA },
	{ "premul", true, true, false, false, ARIEL_BLEND_ONE, ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA, 0, 0, 0 },
	{ "add", true, true, false, false, ARIEL_BLEND_ONE, ADD, ARIEL_BLEND_ONE, 0, 0, 0 },
	{ "const", true, true, true, true, ARIEL_BLEND_CONSTANT_COLOR, ADD, ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA,
	  ARIEL_BLEND_CONSTANT_ALPHA, ADD, ARIEL_BLEND_ONE_MINUS_CONSTANT_COLOR },
	{ "max", true, true, true, false, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MAX, ARIEL_BLEND_ONE, ARIEL_BLEND_ONE,
	  ARIEL_BLEND_FUNC_MIN, ARIEL_BLEND_ONE },
	{ "max-src", true, true, false, false, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MAX, ARIEL_BLEND_ZERO, 0, 0, 0 },
	{ "ps5-default", true, false, true, false, ARIEL_BLEND_ONE, ADD, ARIEL_BLEND_ZERO, ARIEL_BLEND_ONE, ADD,
	  ARIEL_BLEND_ZERO },
};

/* the SDK's object for a preset; swap: source and destination factors exchanged (the control) */
static bool build(struct ariel_blend_control *b, const struct preset *p, bool swap)
{
	ariel_blend_control_init(b);
	bool ok = !ariel_blend_control_set_color(b, swap ? p->cd : p->cs, p->cf, swap ? p->cs : p->cd);
	if (p->sep) {
		ok &= !ariel_blend_control_set_alpha(b, swap ? p->ad : p->as, p->af, swap ? p->as : p->ad);
		ariel_blend_control_set_separate_alpha(b, true);
	}
	ariel_blend_control_set_enable(b, p->enable);
	return ok;
}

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

/* the model against the board's probe values and against arithmetic by hand */
static int self_test(void)
{
	unsigned fail = 0;
	static const struct {
		const char *what;
		uint32_t word;
		double s[4];
		unsigned mask;
		uint8_t want[2][4];     /* per background: what the board drew (run 20261105-150727-phase3-blendprobe) */
	} board[] = {
		{ "straight alpha, source 1 0 0.5 0.25 (bp-alpha-radv / -sx0)", 0x65010504u, { 1, 0, 0.5, 0.25 }, 0xF,
		  { { 0x70, 0x60, 0xB0, 0x58 }, { 0xF4, 0x0C, 0x6C, 0xB8 } } },
		{ "ONE, ONE, ADD, source 1 0 1 0 (bp-add-radv / -sx0)", 0x40000101u, { 1, 0, 1, 0 }, 0xF,
		  { { 0xFF, 0x80, 0xFF, 0x20 }, { 0xFF, 0x10, 0xFF, 0xA0 } } },
		{ "MAX with ZERO, ZERO, source 1 0 1 0 (bp-minmax: the factors apply)", 0x40000060u, { 1, 0, 1, 0 }, 0xF,
		  { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } } },
		{ "blending off, source 1 0 1 0 (bp-ctl-off, bp-add-sxdefault)", 0x00000000u, { 1, 0, 1, 0 }, 0xF,
		  { { 0xFF, 0, 0xFF, 0 }, { 0xFF, 0, 0xFF, 0 } } },
	};
	for (unsigned i = 0; i < sizeof board / sizeof board[0]; i++)
		for (unsigned k = 0; k < 2; k++) {
			struct blend_in in = { .word = board[i].word, .mask = board[i].mask };
			memcpy(in.src, board[i].s, sizeof in.src);
			struct blend_out o;
			bool ok = !blend_ref(&in, k_bg[k], &o) && !memcmp(o.byte, board[i].want[k], 4);
			printf("%s model = the board: %s, background %u: %02x %02x %02x %02x\n", ok ? "[ok]  " : "[FAIL]",
			       board[i].what, k, o.byte[0], o.byte[1], o.byte[2], o.byte[3]);
			fail += !ok;
		}
	/* by hand, in 255ths, background 0 = 40 80 c0 20 (64 128 192 32), source 1 0 0.5 0.25:
	 *   the const preset (0x6E13140D), constant 0.25 0.5 0.75 0.5:
	 *     R = 255 * 1 * 0.25 + 64 * (1 - 0.5)   = 63.75 + 32   = 95.75  -> 96
	 *     G = 255 * 0 * 0.5  + 128 * 0.5        = 64                    -> 64 (exact)
	 *     B = 255 * 0.5 * 0.75 + 192 * 0.5      = 95.625 + 96  = 191.625 -> 192
	 *     A = 255 * 0.25 * 0.5 + 32 * (1 - 0.5) = 31.875 + 16  = 47.875 -> 48    (alpha: CONSTANT_ALPHA,
	 *         ONE_MINUS_CONSTANT_COLOR's alpha component = 1 - 0.5)
	 *   straight alpha with mask 0x7: R G B as the board's 70 60 b0 (111.75, 96 exact, 175.875), A = the
	 *     background's 0x20 (not written: exact)
	 *   premultiplied (0x40000501): R = 255 + 64 * 0.75 -> clamp 255; G = 128 * 0.75 = 96 (exact);
	 *     B = 127.5 + 144 = 271.5 -> clamp 255; A = 63.75 + 32 * 0.75 = 87.75 -> 88 */
	static const struct {
		const char *what;
		struct blend_in in;
		uint8_t want[4];
		bool exact[4];
	} hand[] = {
		{ "const", { 0x6E13140Du, { 1, 0, 0.5, 0.25 }, { 0.25, 0.5, 0.75, 0.5 }, 0xF }, { 96, 64, 192, 48 },
		  { false, true, false, false } },
		{ "alpha, mask 0x7", { 0x65010504u, { 1, 0, 0.5, 0.25 }, { 0 }, 0x7 }, { 0x70, 0x60, 0xB0, 0x20 },
		  { false, true, false, true } },
		{ "premul", { 0x40000501u, { 1, 0, 0.5, 0.25 }, { 0 }, 0xF }, { 255, 96, 255, 88 }, { true, true, true, false } },
	};
	for (unsigned i = 0; i < sizeof hand / sizeof hand[0]; i++) {
		struct blend_out o;
		bool ok = !blend_ref(&hand[i].in, k_bg[0], &o) && !memcmp(o.byte, hand[i].want, 4) &&
			  !memcmp(o.exact, hand[i].exact, sizeof o.exact) && !o.tie;
		printf("%s model = arithmetic by hand: %s: %u %u %u %u, exact %d %d %d %d\n", ok ? "[ok]  " : "[FAIL]",
		       hand[i].what, o.byte[0], o.byte[1], o.byte[2], o.byte[3], o.exact[0], o.exact[1], o.exact[2], o.exact[3]);
		fail += !ok;
	}
	/* controls: a swapped factor gives another pixel; a tie is flagged; an unknown factor refused */
	{
		struct blend_in in = { .word = 0x65010405u, .src = { 1, 0, 0.5, 0.25 }, .mask = 0xF };
		struct blend_out o;
		bool differs = !blend_ref(&in, k_bg[0], &o) && memcmp(o.byte, board[0].want[0], 4);
		/* alpha 0.5 over 0 and 255: 127.5, a tie */
		struct blend_in t = { .word = 0x65010504u, .src = { 1, 0, 0.5, 0.5 }, .mask = 0xF };
		const uint8_t z[4] = { 0, 0, 0, 0 };
		bool tie = !blend_ref(&t, z, &o) && o.tie;
		struct blend_in bad = { .word = 0x4000010Fu, .src = { 1, 0, 0.5, 0.25 }, .mask = 0xF };
		bool refused = blend_ref(&bad, k_bg[0], &o) == -1;
		printf("%s controls: factors swapped -> another pixel; alpha 0.5 over 0 flagged as a tie; factor 15 refused\n",
		       differs && tie && refused ? "[ok]  " : "[FAIL]");
		fail += !(differs && tie && refused);
	}
	/* the SDK's objects for the presets: the words by hand */
	static const uint32_t words[] = { 0, 0x65010504u, 0x40000501u, 0x40000101u, 0x6E13140Du, 0x61410161u, 0x40000061u,
					  0x20010001u };
	for (unsigned i = 0; i < sizeof k_preset / sizeof k_preset[0]; i++) {
		struct ariel_blend_control b;
		bool ok = build(&b, &k_preset[i], false) && (k_preset[i].bind ? b.cb_blend_control : 0u) == words[i];
		printf("%s preset %s: CB_BLEND0_CONTROL 0x%08x\n", ok ? "[ok]  " : "[FAIL]", k_preset[i].name,
		       k_preset[i].bind ? b.cb_blend_control : 0u);
		fail += !ok;
	}
	printf("%s self-test, %u failure(s)\n[end] exit code %d\n", fail ? "[ERROR]" : "[ok]", fail, fail ? 3 : 0);
	return fail ? 3 : 0;
}

static bool parse4(const char *s, float v[4])
{
	return sscanf(s, "%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3]) == 4;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2, tol = 1, mask = 0xF;
	bool have_mask = false, refonly = false, selftest = false, bad = false, kill = false, have_db = false;
	bool have_vs = false, ps_w32 = false;
	uint32_t db_word = 0;
	float src[4] = { 1.0f, 0.0f, 0.75f, 0.25f }, kc[4] = { 0.25f, 0.5f, 0.75f, 0.5f };
	const struct preset *pr = NULL;
	enum control ctl = CTL_NONE;
	const char *vs_path = "tests/graphics/tri_vs.asb", *ps_path = "tests/graphics/tri_fs.asb";
	static const struct option lo[] = {
		{ "preset", required_argument, 0, 'p' }, { "src", required_argument, 0, 's' },
		{ "blend-color", required_argument, 0, 'k' }, { "mask", required_argument, 0, 'm' },
		{ "tol", required_argument, 0, 't' }, { "control", required_argument, 0, 'C' },
		{ "size", required_argument, 0, 'S' }, { "iters", required_argument, 0, 'i' }, { "bgra", no_argument, 0, 'B' },
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'f' }, { "ref-only", no_argument, 0, 'R' },
		{ "self-test", no_argument, 0, 'T' }, { "kill", no_argument, 0, 'K' },
		{ "db-shader-control", required_argument, 0, 'D' }, { "ps-wave32", no_argument, 0, 'W' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'p':
			for (unsigned i = 0; i < sizeof k_preset / sizeof k_preset[0]; i++)
				if (!strcmp(optarg, k_preset[i].name))
					pr = &k_preset[i];
			break;
		case 's': bad |= !parse4(optarg, src); break;
		case 'k': bad |= !parse4(optarg, kc); break;
		case 'm': mask = (unsigned)strtoul(optarg, NULL, 16); have_mask = true; bad |= mask > 0xF; break;
		case 't': tol = (unsigned)strtoul(optarg, NULL, 0); bad |= tol > 1; break;
		case 'C': {
			int k = -1;
			for (unsigned i = 1; i < sizeof k_ctl_name / sizeof k_ctl_name[0]; i++)
				if (!strcmp(optarg, k_ctl_name[i]))
					k = (int)i;
			bad |= k < 0;
			ctl = k < 0 ? CTL_NONE : (enum control)k;
			break;
		}
		case 'S': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'B': g_bgra = true; break;
		case 'v': vs_path = optarg; have_vs = true; break;
		case 'f': ps_path = optarg; break;
		case 'R': refonly = true; break;
		case 'T': selftest = true; break;
		case 'K': kill = true; break;
		case 'D': db_word = (uint32_t)strtoul(optarg, NULL, 16); have_db = true; break;
		case 'W': ps_w32 = true; break;
		default: bad = true; break;
		}
	}
	if (selftest && !bad)
		return self_test();
	/* each source component in [0, 1] and exact in FP16 (a multiple of 2^-11 is, below 1) */
	for (unsigned i = 0; i < 4; i++) {
		bad |= !(src[i] >= 0.0f && src[i] <= 1.0f) || src[i] * 2048.0f != floorf(src[i] * 2048.0f);
		bad |= !(kc[i] >= 0.0f && kc[i] <= 1.0f);
	}
	/* a control needs the thing it plants */
	bad |= pr && (ctl == CTL_OFF || ctl == CTL_SWAP || ctl == CTL_SX_DISABLED) && !(pr->bind && pr->enable);
	bad |= pr && ctl == CTL_NO_COLOR && !pr->color;
	bad |= ctl == CTL_MASK_ALL && !have_mask;
	/* --kill: no control on top; the word must kill */
	bad |= kill && ctl;
	bad |= have_db && (!kill || !(db_word & DB_KILL_ENABLE));
	bad |= ps_w32 && !kill;
	if (bad || !pr || w < 64 || h < 64 || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS) {
		printf("usage: %s --preset none|alpha|premul|add|const|max|max-src|ps5-default [--src R,G,B,A (multiples of "
		       "1/2048 in 0..1)] [--blend-color R,G,B,A] [--mask 0..f] [--bgra] [--tol 0|1] "
		       "[--control off|swap|sx-disabled|no-color|mask-all] [--size WxH] [--iters 1..%u] [--vs FILE] [--ps FILE] "
		       "[--kill [--db-shader-control HEX with 0x40] [--ps-wave32]] [--ref-only]\n       %s --self-test\n",
		       argv[0],
		       MAX_ITERS, argv[0]);
		return 1;
	}

	/* ---- the intended state (the reference) and what the GPU gets (a control changes it) ---- */
	struct ariel_blend_control bc_ref, bc_gpu;
	if (!build(&bc_ref, pr, false) || !build(&bc_gpu, pr, ctl == CTL_SWAP)) {
		printf("[error] the preset's equation was refused by the SDK\n");
		return 1;
	}
	const bool gpu_bind = pr->bind && ctl != CTL_OFF, gpu_color = pr->color && ctl != CTL_NO_COLOR;
	const bool gpu_mask = have_mask && ctl != CTL_MASK_ALL;
	struct blend_in ref_in = { .word = pr->bind ? bc_ref.cb_blend_control : 0u, .mask = mask };
	struct blend_in gpu_in = { .word = gpu_bind ? bc_gpu.cb_blend_control : 0u, .mask = gpu_mask ? mask : 0xFu };
	for (unsigned i = 0; i < 4; i++) {
		ref_in.src[i] = gpu_in.src[i] = src[i];
		ref_in.konst[i] = pr->color ? kc[i] : 0.0;
		gpu_in.konst[i] = gpu_color ? kc[i] : 0.0;
	}
	if (ctl == CTL_SX_DISABLED)
		gpu_in.word &= ~(1u << 30);     /* the board: with SX at BLEND_DISABLED the blend does not happen */
	struct blend_out want[2], plant[2];
	printf("[cfg] preset %s: CB_BLEND0_CONTROL 0x%08x%s; source %.6g %.6g %.6g %.6g; blend color %s%.6g %.6g %.6g %.6g; "
	       "mask 0x%x%s; target %ux%u %s; tolerance %u LSB on rounded channels, 0 on exact ones%s%s\n", pr->name,
	       ref_in.word, pr->bind ? "" : " (no blend control bound)", src[0], src[1], src[2], src[3],
	       pr->color ? "" : "(not written) ", kc[0], kc[1], kc[2], kc[3], mask, have_mask ? "" : " (the default state's)",
	       w, h, g_bgra ? "B8G8R8A8" : "R8G8B8A8", tol, ctl ? "  CONTROL: " : "", k_ctl_name[ctl]);
	for (unsigned k = 0; k < 2; k++) {
		if (blend_ref(&ref_in, k_bg[k], &want[k]) || blend_ref(&gpu_in, k_bg[k], &plant[k])) {
			printf("[error] a factor or function the reference does not model\n");
			return 1;
		}
		printf("[ref] background %u: %02x %02x %02x %02x -> expected inside %02x %02x %02x %02x (exact: %d %d %d %d)", k,
		       k_bg[k][0], k_bg[k][1], k_bg[k][2], k_bg[k][3], want[k].byte[0], want[k].byte[1], want[k].byte[2],
		       want[k].byte[3], want[k].exact[0], want[k].exact[1], want[k].exact[2], want[k].exact[3]);
		if (ctl)
			printf("; the planted state: %02x %02x %02x %02x", plant[k].byte[0], plant[k].byte[1], plant[k].byte[2],
			       plant[k].byte[3]);
		printf("\n");
		if (want[k].tie || plant[k].tie) {
			printf("[error] a result on a rounding tie: choose other inputs\n");
			return 1;
		}
		if (ctl) {
			/* visible: some channel differs by more than both tolerances together */
			bool visible = false;
			for (unsigned ch = 0; ch < 4; ch++) {
				const unsigned t2 = (want[k].exact[ch] ? 0 : tol) + (plant[k].exact[ch] ? 0 : tol);
				visible |= (unsigned)abs((int)want[k].byte[ch] - (int)plant[k].byte[ch]) > t2;
			}
			if (!visible) {
				printf("[error] control %s cannot be seen with these inputs on background %u\n", k_ctl_name[ctl], k);
				return 1;
			}
		}
	}
	if (kill && !have_vs)
		vs_path = "tests/graphics/tri_uv_vs.asb";
	if (kill)
		printf("[cfg] kill: vertex shader %s; inside a > 0.5 = the background exactly, a < 0.5 = the blend, "
		       "|a - 0.5| < %g not judged; DB_SHADER_CONTROL %s\n", vs_path, KILL_BAND,
		       have_db ? "from --db-shader-control" : "= the SDK's | KILL_ENABLE");
	if (ps_w32)
		printf("[cfg] kill: the pixel shader runs as wave32 (SPI_PS_IN_CONTROL | PS_W32_EN, raw)\n");
	if (refonly) {
		printf("[ok] reference only\n[end] exit code 0\n");
		return 0;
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
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) ||
	    ariel_ring_init(&ring, &dev, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	struct tri_ref ref;
	if (!img || tri_ref_init(&ref, k_tri, w, h))
		goto out;

	const uint64_t guard_dw = GUARD_BYTES / 4;
	if (kill && !have_db)
		db_word = ps.db_shader_control | DB_KILL_ENABLE;
	const uint32_t in_ctl = ps.spi_ps_in_control | PS_W32_EN;
	if (ps_w32)
		printf("[cfg] kill: SPI_PS_IN_CONTROL written 0x%08x (the SDK's 0x%08x)\n", in_ctl, ps.spi_ps_in_control);
	if (kill)
		printf("[cfg] kill: DB_SHADER_CONTROL written 0x%08x (the SDK's 0x%08x)\n", db_word, ps.db_shader_control);
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	uint64_t hist[4][5] = { { 0 } };        /* per channel: <= -2, -1, 0, +1, >= +2 */
	for (unsigned k = 0; k < iters; k++) {
		const uint8_t *bg = k_bg[k & 1];
		const uint32_t bgv = pack(bg);
		/* the pixels are judged against the state the GPU really got: the planted one for a control */
		const struct blend_out *exp = ctl ? &plant[k & 1] : &want[k & 1];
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
		if (gpu_bind)
			ok &= ariel_cmd_set_blend_control(&fr.cb, 0, &bc_gpu);
		if (gpu_color)
			ok &= ariel_cmd_set_blend_color(&fr.cb, kc[0], kc[1], kc[2], kc[3]);
		if (gpu_mask)
			ok &= ariel_cmd_set_render_target_mask(&fr.cb, mask);
		if (ctl == CTL_SX_DISABLED) {   /* the control's own raw write (test code, not an SDK call) */
			const uint32_t sx = SX_BLEND_DISABLED;
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_SX_MRT0_BLEND_OPT, &sx, 1);
		}
		if (kill)                       /* --kill's own raw write (test code, not an SDK call) */
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_DB_SHADER_CONTROL, &db_word, 1);
		if (ps_w32)                     /* --ps-wave32's own raw write (test code) */
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_SPI_PS_IN_CONTROL, &in_ctl, 1);
		ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		const unsigned ib_dw = fr.cb.cdw;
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

		uint64_t in = 0, in_bad = 0, in_off_want = 0, out = 0, out_bad = 0, edge = 0, pad_bad = 0;
		uint64_t killed = 0, killed_bad = 0;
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
				/* a = vertex 0's barycentric weight at the pixel's center (signed areas, tri_ref's pixels) */
				const double px = x + 0.5, py = y + 0.5;
				const double a = kill ? ((ref.x[1] - px) * (ref.y[2] - py) - (ref.x[2] - px) * (ref.y[1] - py)) /
							((ref.x[1] - ref.x[0]) * (ref.y[2] - ref.y[0]) -
							 (ref.x[2] - ref.x[0]) * (ref.y[1] - ref.y[0])) : 0.0;
				if (kill && fabs(a - 0.5) < KILL_BAND) {
					edge++;
					continue;
				}
				if (kill && a > 0.5) {          /* killed: the background, exactly */
					killed++;
					if (row[x] != bgv && shown++ < 6)
						printf("[px]  (%u, %u) killed: 0x%08x, expected the background 0x%08x\n", x, y,
						       row[x], bgv);
					killed_bad += row[x] != bgv;
					continue;
				}
				in++;
				uint8_t got[4];
				unpack(row[x], got);
				bool good = true, as_want = true;
				for (unsigned ch = 0; ch < 4; ch++) {
					const int diff = (int)got[ch] - (int)exp->byte[ch];
					ih[ch][diff <= -2 ? 0 : diff >= 2 ? 4 : diff + 2]++;
					good &= (unsigned)abs(diff) <= (exp->exact[ch] ? 0u : tol);
					as_want &= (unsigned)abs((int)got[ch] - (int)want[k & 1].byte[ch]) <=
						   (want[k & 1].exact[ch] ? 0u : tol);
				}
				in_off_want += !as_want;
				if (!good) {
					in_bad++;
					if (shown++ < 6)
						printf("[px]  (%u, %u) inside: %02x %02x %02x %02x, expected %02x %02x %02x %02x\n", x,
						       y, got[0], got[1], got[2], got[3], exp->byte[0], exp->byte[1], exp->byte[2],
						       exp->byte[3]);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != bgv;
		}
		const uint64_t g1 = count_not(img, guard_dw, bgv), g2 = count_not(img + guard_dw + rt.size_bytes / 4, guard_dw, bgv);
		printf("[blend] iteration %u: IB %u dwords; inside %" PRIu64 " px, %" PRIu64 " beyond tolerance of %s; outside %"
		       PRIu64 " px, %" PRIu64 " changed; edge band %" PRIu64 " not judged; padding %" PRIu64 ", guards %" PRIu64
		       " + %" PRIu64 " changed; got - expected per channel (R G B A) [<=-2 -1 0 +1 >=+2]:", k, ib_dw, in, in_bad,
		       ctl ? "the planted state's model" : "the reference", out, out_bad, edge, pad_bad, g1, g2);
		for (unsigned ch = 0; ch < 4; ch++) {
			printf(" [%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "]", ih[ch][0], ih[ch][1], ih[ch][2],
			       ih[ch][3], ih[ch][4]);
			for (unsigned b = 0; b < 5; b++)
				hist[ch][b] += ih[ch][b];
		}
		printf("\n");
		if (kill)
			printf("[kill] iteration %u: killed (inside, a > 0.5) %" PRIu64 " px, %" PRIu64 " changed; kept %" PRIu64
			       " px, %" PRIu64 " not the blend\n", k, killed, killed_bad, in, in_bad);
		bad_iters += kill && (!killed || killed_bad);
		const bool bounds_ok = !pad_bad && !g1 && !g2 && !out_bad;
		if (ctl) {
			printf("[ctl] iteration %u: %" PRIu64 " of %" PRIu64 " inside pixels are not the intended blend\n", k,
			       in_off_want, in);
			ctl_seen += bounds_ok && in && !in_bad && in_off_want == in;
		} else {
			bad_iters += !in || in_bad;
			guard_iters += !bounds_ok;
		}
	}
	if (ctl) {
		const bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control %s: every inside pixel is the planted state's model and not the intended blend in %u of %u "
		       "iterations\n", seen ? "[ok]" : "[ERROR]", k_ctl_name[ctl], ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	printf("[blend] total got - expected per channel (R G B A) [<=-2 -1 0 +1 >=+2]:");
	for (unsigned ch = 0; ch < 4; ch++)
		printf(" [%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "]", hist[ch][0], hist[ch][1], hist[ch][2],
		       hist[ch][3], hist[ch][4]);
	printf("\n");
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] preset %s as the reference in all %u iterations, outside = background, padding and guards intact, "
		       "direct read = GPU copy\n", pr->name, iters);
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
