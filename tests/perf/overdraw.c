// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4, the second workload: full-screen overdraw, the fill rate
 * (docs/ROADMAP.md section 3).
 *
 *   overdraw --mode opaque|max [--layers K] [--frames F] [--size WxH] [--in-flight K]
 *            [--csv PATH] [--tele-csv PATH] [--clock TEXT] [--cutoff C] [--control skip-last]
 *            [--ref-only] [--vs FILE] [--ps FILE]
 *            [--layer-sep none|break|ctx|ctx2|prim|nobin|newsc|newsc-ctx|cbflush|cbwb|gl2wb|gl2inv]
 *            [--sep-every N] [--layer-ts] [--throttle K] [--pending-ib]
 *            [--fill dma|none|dma-wb|dma-stream|draw]
 *
 * --layer-sep (a measuring instrument, tools/radv-compare/README/max-layer-roll.md "The MAX layer and the context roll"; the SDK is
 * unchanged): before every layer after the first, one of
 *   none   nothing (the SDK's draws since sdk/PROPOSAL-prim-state.md: the default)
 *   break  EVENT_WRITE BREAK_BATCH (VGT_EVENT_TYPE 14, Mesa gfx10.json; RADV and radeonsi emit it
 *          to close the primitive binner's batch on a PS or CB_TARGET_MASK change)
 *   ctx    VGT_GS_OUT_PRIM_TYPE written again (a context register, its unchanged value: what every
 *          draw wrote before the primitive state)
 *   ctx2   another context register written again: PA_SC_CLIPRECT_RULE 0x0000FFFF (the default
 *          state's value, nothing else writes it): does any context write do what ctx does?
 *   prim   VGT_PRIMITIVE_TYPE written again (uconfig, SET_UCONFIG_REG_INDEX index 1, unchanged)
 *   nobin  nothing between layers, but the primitive binner off for the frame: PA_SC_BINNER_CNTL_0
 *          = 0x10040123 after the default state, RADV's disabled value on GFX10
 *          (radv_get_disabled_binning_state(): BINNING_MODE 3 = V_028C44_BINNING_DISABLED,
 *          BIN_SIZE_X/Y_EXTEND 2 for a 4-byte target, DISABLE_START_OF_PRIM, FLUSH_ON_BINNING_TRANSITION)
 *   newsc  nothing between layers, PA_SC_BINNER_CNTL_0 = 0x00000002 for the frame: the PS5's default
 *          (level 3, Kyty Graphics.cpp g_cx_reg_info1 entry 57; BINNING_MODE 2 =
 *          DISABLE_BINNING_USE_NEW_SC, Mesa gfx10.json BinningMode, every other field 0)
 *   newsc-ctx  newsc, and ctx's write before every layer after the first
 *   cbflush  RELEASE_MEM CACHE_FLUSH_AND_INV_TS (the frame fence's event: the CB and DB caches
 *            flushed and invalidated at the end of the pipe; no GCR), a dword written to a scratch word
 *   cbwb     the frame fence's RELEASE_MEM: CACHE_FLUSH_AND_INV_TS with the GL2 write-back GCR
 *   gl2wb    ACQUIRE_MEM with GCR GL2_WB (the CP writes the GL2 back, then goes on)
 *   gl2inv   ACQUIRE_MEM with the ring's full GCR (GL2 write-back and invalidate, GL1 / GLV / GLK / GLM)
 * None of them changes a pixel (the judged frame is recorded the same way).
 * --sep-every N: the separator before layer i only when i is a multiple of N (default 1: before
 * every layer after the first). --layer-ts: a bottom-of-pipe timestamp (RELEASE_MEM, the SDK's
 * frame timestamp) after every layer of the measured frames; the summary prints, per layer index,
 * the p50 over the frames of the time from the previous layer's completion (the first: from the
 * fill's top timestamp), and --csv also writes <csv>.layers.csv with the absolute values in ns.
 * The frames overlap (2 in flight), so the first layers of a frame may wait for the previous frame.
 * --throttle K: a CP throttle without a context roll. After every layer i of the measured frames a
 * RELEASE_MEM (BOTTOM_OF_PIPE_TS, a 32-bit 1) signals fence i; before layer i >= K a WAIT_REG_MEM
 * (ME, memory, EQUAL 1; Mesa sid.h, radv_cp_wait_mem()) on fence i - K holds the CP until layer
 * i - K has completed, so at most K layers are in flight, as K+1 hardware contexts would allow.
 * Does the context roll help because it holds the CP, or by itself?
 * --pending-ib (with --in-flight 2): after every measured frame an empty IB (the ring's ACQUIRE_MEM
 * and fence only) is submitted in the other slot, so the frames do not overlap (the next frame's
 * slot waits for the previous frame) but the ring always holds one more IB behind the frame the
 * CP is in. Is "fast" a matter of the ring having work queued behind the CP, whatever it is?
 * --fill: how the measured frames clear the target before their layers (the judged frame always
 * clears, so every mode's pixels are checked):
 *   dma         the SDK's ariel_cmd_fill(): DMA_DATA, DST_ADDR using L2, cache policy LRU (default)
 *   none        no clear in the measured frames (the layers blend over the previous frame)
 *   dma-wb      dma, then ACQUIRE_MEM with GCR GL2_WB: the CP writes the GL2 back before going on
 *   dma-stream  dma with DST_CACHE_POLICY 1 = Stream (kernel nvd.h PACKET3_DMA_DATA_DST_CACHE_POLICY)
 *   draw        an opaque full-screen triangle of the background color through the CB (blending
 *               off: before the blend control), no DMA
 *   dma-cbflush dma, then RELEASE_MEM CACHE_FLUSH_AND_INV_TS (as cbflush)
 *   dma-cbwb    dma, then the fence's RELEASE_MEM (CACHE_FLUSH_AND_INV_TS + GL2 write-back)
 *   draw-cb     draw, then RELEASE_MEM CACHE_FLUSH_AND_INV_TS
 *   draw-cbwb   draw, then the fence's RELEASE_MEM (CACHE_FLUSH_AND_INV_TS + GL2 write-back)
 *   draw-gl2wb  draw, then ACQUIRE_MEM GL2_WB
 * The CP executes a DMA_DATA when it reaches it, ahead of the pipeline; the CP DMA of frame f+1
 * therefore runs while frame f's layers are still drawing (2 in flight).
 *
 * What these instruments found (tools/radv-compare/README/max-layer-roll.md, "What the context roll really does"): the MAX
 * layer's rate depends on when the CP executes the next frame's IB start (two GL2 invalidates: the
 * kernel's per-job ACQUIRE_MEM and the ring's): layers drawn after it are slower for the rest of
 * the frame; holding the CP (a roll, --throttle, ACQUIRE_MEM) delays it. With --in-flight 1 every
 * layer runs at one rate whatever is done, so that is the structure-independent measurement
 * (read the --layer-ts profile, not the slope).
 *
 * Each frame: a CP DMA fill sets the target to a background, then K triangles that each cover the
 * whole target (clip (-1,-1), (3,-1), (-1,3): tests/graphics' tri_vs / tri_fs, the color from the
 * argument block), layer i in its own color. Two modes:
 *   opaque  no blend control bound (blending off): every layer overwrites
 *   max     ariel_blend_control MAX, ONE, ONE in color and alpha (separate alpha): the CB reads the
 *           destination and writes max(src, dst), the read-modify-write cost of any blend. The
 *           last layer is above every other in every channel, so the result is the last layer
 *           in both modes, and no rounding accumulates over the layers.
 * Layer colors are multiples of 2^-11 (exact in FP16: tests/graphics/tri_blend_test.c's rule); layer i < K-1
 * has channel c = (100 + 8 i + 20 c) / 2048, the last (1900, 1700, 1500, 1300) / 2048.
 *
 * Judged before anything is timed (exit 3 if not), one frame per mode: every pixel against
 * tests/graphics/blend_ref.h chained over the K layers from the background (the CB_BLEND0_CONTROL word of
 * the SDK's object); tolerance per channel 0 where the expected value is exact in UNORM8, 1 LSB
 * where it was rounded (tri_blend_test's rule and its reason). The triangle's edges lie outside
 * the target (the guard band clips nothing on screen), so every pixel is judged. Control
 * skip-last: the GPU draws K-1 layers; the model must predict a difference above the tolerance,
 * and the check must see it (exit 0 then; nothing timed).
 *
 * Then F frames, --in-flight (default 2) in flight. In the IB: TOP timestamp, the fill (CP_SYNC),
 * TOP again (written when the fill has finished: sdk/include/ariel/pm4.h DMA_DATA_CP_SYNC), the
 * state and the K layers, BOTTOM. The CSV (tests/perf/frame_csv.h) holds top and bottom; the
 * [layers] line gives "after the fill to bottom" (the K layers) p50 / p99, and the rate in
 * pixels per second. [gpu period] and [spikes] as in tests/perf/cubes.c.
 * Telemetry at 10 Hz beside it, the cutoff at --cutoff C (default 85, tests/perf/telemetry.h):
 * exit 7 when the edge reaches it (a C below the current temperature is the cutoff's control
 * under load).
 *
 * Exit codes: 0 ok (or the control seen), 1 setup, 2 fence timeout (hang), 3 pixels wrong (or the
 * control missed, or the model refused), 4 timestamps not written or out of order, 7 cutoff.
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
#include "ariel/shader.h"
#include "overdraw_scene.h"
#include "frame_csv.h"
#include "telemetry.h"

#define TIMEOUT_NS      3000000000ull
#define MAX_LAYERS      128u
#define MAX_FRAMES      100000u
#define SLOT_BYTES      (128u << 10)

/* the scene, the model and the blend object: overdraw_scene.h (shared with tools/radv-compare/vkwork.c) */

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

struct gpu {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt;
	struct ariel_alloc area;
	struct ariel_blend_control bc;
	unsigned w, h;
};

/* the frame's IB; ts_va = 0: no timestamps, else 24 bytes: top, after the fill, bottom */
enum layer_sep { SEP_NONE, SEP_BREAK, SEP_CTX, SEP_CTX2, SEP_PRIM, SEP_NOBIN, SEP_NEWSC, SEP_NEWSC_CTX,
		 SEP_CBFLUSH, SEP_CBWB, SEP_GL2WB, SEP_GL2INV };
static uint64_t g_scratch_va = 0;       /* a word the flush events write (never read) */

static bool cb_flush(struct ariel_cmdbuf *cb)
{
	return ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, 0, RELEASE_MEM_DATA_32, g_scratch_va, 1);
}
static bool cb_flush_gl2wb(struct ariel_cmdbuf *cb)      /* the frame fence's event and GCR (ariel_cmd_signal()) */
{
	return ariel_cmd_signal(cb, g_scratch_va, 1);
}
#define R_PA_SC_CLIPRECT_RULE   0x2820Cu        /* Mesa gfx10.json; the default state writes 0x0000FFFF */
#define BINNER_CNTL_0_DISABLED  0x10040123u     /* radv_get_disabled_binning_state(), GFX10, 4-byte target */
#define BINNER_CNTL_0_PS5       0x00000002u     /* Kyty's AGC context default: DISABLE_BINNING_USE_NEW_SC (the SDK's since sdk/PROPOSAL-binner.md) */
#define BINNER_CNTL_0_RADV      0x19FC01B0u     /* radv_emit_binning_state(): BINNING_ALLOWED, the SDK's until then */
static enum layer_sep g_sep = SEP_NONE;
static unsigned g_sep_every = 1;
static bool g_layer_ts = false;
static unsigned g_throttle = 0;
static bool g_pending_ib = false;
enum fill_mode { FILL_DMA, FILL_NONE, FILL_DMA_WB, FILL_DMA_STREAM, FILL_DRAW, FILL_DMA_CBFLUSH, FILL_DMA_CBWB,
		 FILL_DRAW_CB, FILL_DRAW_CBWB, FILL_DRAW_GL2WB };
static bool fill_is_draw(enum fill_mode f) { return f == FILL_DRAW || f == FILL_DRAW_CB || f == FILL_DRAW_CBWB || f == FILL_DRAW_GL2WB; }
static enum fill_mode g_fill = FILL_DMA;
#define DMA_DATA_DST_CACHE_POLICY_STREAM (1u << 25)     /* linux nvd.h PACKET3_DMA_DATA_DST_CACHE_POLICY(1) */

/* ariel_pm4_fill() with DST_CACHE_POLICY Stream */
static bool fill_stream(struct ariel_cmdbuf *cb, uint64_t va, uint64_t bytes, uint32_t value)
{
	unsigned need = ariel_pm4_fill_dw(bytes);
	uint32_t *p = ariel_cmd_reserve(cb, need);
	if (!p || ariel_pm4_fill(p, need, va, bytes, value, true) != (int)need)
		return false;
	for (unsigned i = 0; i < need; i += 1 + DMA_DATA_BODY_DW)
		p[i + 1] |= DMA_DATA_DST_CACHE_POLICY_STREAM;
	return true;
}
/* a frame's readback: top, after the fill, bottom; (--layer-ts) one timestamp per layer;
 * (--throttle) one 8-byte fence per layer */
static unsigned ts_stride(unsigned k) { return 24u + (g_layer_ts ? 8u * k : 0u) + (g_throttle ? 8u * k : 0u); }
static unsigned fence_off(unsigned k) { return 24u + (g_layer_ts ? 8u * k : 0u); }

static bool wait_fence(struct ariel_cmdbuf *cb, uint64_t va)
{
	uint32_t *p = ariel_cmd_reserve(cb, 7);
	if (!p)
		return false;
	/* ariel_cmd_wait_eop()'s WAIT_REG_MEM: function EQUAL, memory space, engine ME, poll interval 4 */
	p[0] = PM4_PKT3(PM4_OP_WAIT_REG_MEM, 5);
	p[1] = WAIT_REG_MEM_FUNC_EQUAL | WAIT_REG_MEM_SPACE_MEM;
	p[2] = (uint32_t)va;
	p[3] = (uint32_t)(va >> 32);
	p[4] = 1;
	p[5] = 0xFFFFFFFFu;
	p[6] = 4;
	return true;
}
#define EVENT_BREAK_BATCH       14u     /* Mesa src/amd/registers/gfx10.json VGT_EVENT_TYPE BREAK_BATCH */

static bool layer_sep(struct ariel_cmdbuf *cb)
{
	switch (g_sep) {
	case SEP_BREAK:
		return ariel_cmd_event(cb, EVENT_BREAK_BATCH);
	case SEP_CTX:
	case SEP_NEWSC_CTX: {
		const uint32_t v = VGT_GS_OUTPRIM_TRISTRIP;
		return ariel_cmd_set_context_regs(cb, R_VGT_GS_OUT_PRIM_TYPE, &v, 1);
	}
	case SEP_CTX2: {
		const uint32_t v = 0x0000FFFFu;
		return ariel_cmd_set_context_regs(cb, R_PA_SC_CLIPRECT_RULE, &v, 1);
	}
	case SEP_CBFLUSH:
		return cb_flush(cb);
	case SEP_CBWB:
		return cb_flush_gl2wb(cb);
	case SEP_GL2WB:
		return ariel_cmd_acquire_mem_all(cb, ACQUIRE_GCR_GL2_WB(1));
	case SEP_GL2INV:
		return ariel_cmd_acquire_mem_all(cb, ARIEL_GCR_ACQUIRE_ALL);
	case SEP_PRIM: {
		uint32_t *p = ariel_cmd_reserve(cb, 3);
		if (!p)
			return false;
		p[0] = PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX, 1);
		p[1] = ((R_VGT_PRIMITIVE_TYPE - ARIEL_UCONFIG_REG_BASE) >> 2) | (1u << 28);   /* draw.c, index 1 */
		p[2] = ARIEL_PRIM_TRILIST;
		return true;
	}
	default:
		return true;
	}
}

static bool record(struct ariel_cmdbuf *cb, const struct gpu *G, enum mode m, unsigned layers, unsigned k,
		   uint64_t ts_va)
{
	bool ok = true;
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va, ARIEL_TS_TOP_OF_PIPE);
	const enum fill_mode fm = ts_va ? g_fill : (g_fill == FILL_NONE ? FILL_DMA : g_fill);   /* the judged frame clears */
	if (fm == FILL_DMA || fm == FILL_DMA_WB || fm == FILL_DMA_CBFLUSH || fm == FILL_DMA_CBWB)
		ok &= ariel_cmd_fill(cb, G->area.va, G->rt.size_bytes, pack(k_bg), true);
	if (fm == FILL_DMA_WB)
		ok &= ariel_cmd_acquire_mem_all(cb, ACQUIRE_GCR_GL2_WB(1));
	if (fm == FILL_DMA_CBFLUSH)
		ok &= cb_flush(cb);
	if (fm == FILL_DMA_CBWB)
		ok &= cb_flush_gl2wb(cb);
	if (fm == FILL_DMA_STREAM)
		ok &= fill_stream(cb, G->area.va, G->rt.size_bytes, pack(k_bg));
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 8, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_gfx_default_state(cb, &G->g);
	ok &= ariel_cmd_set_color_target(cb, 0, &G->rt);
	ok &= ariel_cmd_set_vs(cb, &G->vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, &G->vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, &G->ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)G->w, (float)G->h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, G->w, G->h);
	ok &= ariel_cmd_set_vs_args(cb, &G->vs, k_full, sizeof k_full);
	ok &= ariel_cmd_set_vertex_offset(cb, &G->vs, 0);
	if (fill_is_draw(fm)) {  /* the clear through the CB, blending off (the default state's word) */
		float bg[4];
		for (unsigned i = 0; i < 4; i++)
			bg[i] = k_bg[i] / 255.0f;       /* the PS exports floats; the CB converts to UNORM8 */
		ok &= ariel_cmd_set_ps_args(cb, &G->ps, bg, sizeof bg);
		ok &= ariel_cmd_draw_auto(cb, 3);
		if (fm == FILL_DRAW_CB)
			ok &= cb_flush(cb);
		if (fm == FILL_DRAW_CBWB)
			ok &= cb_flush_gl2wb(cb);
		if (fm == FILL_DRAW_GL2WB)
			ok &= ariel_cmd_acquire_mem_all(cb, ACQUIRE_GCR_GL2_WB(1));
	}
	if (m == MODE_MAX)
		ok &= ariel_cmd_set_blend_control(cb, 0, &G->bc);
	if (g_sep == SEP_NOBIN || g_sep == SEP_NEWSC || g_sep == SEP_NEWSC_CTX) {
		const uint32_t v = g_sep == SEP_NOBIN ? BINNER_CNTL_0_DISABLED : BINNER_CNTL_0_PS5;
		ok &= ariel_cmd_set_context_regs(cb, R_PA_SC_BINNER_CNTL_0, &v, 1);
	}
	for (unsigned i = 0; i < layers && ok; i++) {
		float c[4];
		layer_color(i, k, c);
		if (i && i % g_sep_every == 0)
			ok &= layer_sep(cb);
		if (ts_va && g_throttle && i >= g_throttle)
			ok &= wait_fence(cb, ts_va + fence_off(k) + 8ull * (i - g_throttle));
		ok &= ariel_cmd_set_ps_args(cb, &G->ps, c, sizeof c);
		ok &= ariel_cmd_draw_auto(cb, 3);
		if (ts_va && g_layer_ts)
			ok &= ariel_cmd_write_timestamp(cb, ts_va + 24 + 8ull * i, ARIEL_TS_BOTTOM_OF_PIPE);
		if (ts_va && g_throttle)
			ok &= ariel_cmd_release_mem(cb, ARIEL_EVENT_BOTTOM_OF_PIPE_TS, 0, RELEASE_MEM_DATA_32,
						    ts_va + fence_off(k) + 8ull * i, 1);
	}
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 16, ARIEL_TS_BOTTOM_OF_PIPE);
	return ok && !cb->overflow;
}

int main(int argc, char **argv)
{
	unsigned w = 1920, h = 1080, k = 16, frames = 300, inflight = 2;
	int cutoff_c = TELE_CUTOFF_C;
	bool refonly = false, bad = false, skip_last = false;
	enum mode mode = MODE_OPAQUE;
	const char *mode_s = NULL, *csv = NULL, *tele_csv = NULL, *clock_s = "auto (not locked: not judged)";
	const char *vs_path = "tests/perf/tri_vs.asb", *ps_path = "tests/perf/tri_fs.asb";     /* tests/perf/Makefile */
	static const struct option lo[] = {
		{ "mode", required_argument, 0, 'm' }, { "layers", required_argument, 0, 'k' },
		{ "frames", required_argument, 0, 'f' }, { "size", required_argument, 0, 's' },
		{ "in-flight", required_argument, 0, 'K' }, { "csv", required_argument, 0, 'o' },
		{ "tele-csv", required_argument, 0, 't' }, { "clock", required_argument, 0, 'c' },
		{ "cutoff", required_argument, 0, 'X' }, { "control", required_argument, 0, 'C' },
		{ "ref-only", no_argument, 0, 'R' }, { "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' },
		{ "layer-sep", required_argument, 0, 'L' }, { "sep-every", required_argument, 0, 'E' },
		{ "layer-ts", no_argument, 0, 'T' }, { "throttle", required_argument, 0, 'H' },
		{ "pending-ib", no_argument, 0, 'P' }, { "fill", required_argument, 0, 'F' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'm':
			mode_s = optarg;
			mode = !strcmp(optarg, "max") ? MODE_MAX : MODE_OPAQUE;
			bad |= strcmp(optarg, "max") && strcmp(optarg, "opaque");
			break;
		case 'k': k = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'f': frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'K': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': csv = optarg; break;
		case 't': tele_csv = optarg; break;
		case 'c': clock_s = optarg; break;
		case 'X': cutoff_c = atoi(optarg); break;
		case 'C': skip_last = !strcmp(optarg, "skip-last"); bad |= !skip_last; break;
		case 'R': refonly = true; break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		case 'L':
			g_sep = !strcmp(optarg, "break") ? SEP_BREAK : !strcmp(optarg, "ctx") ? SEP_CTX :
				!strcmp(optarg, "ctx2") ? SEP_CTX2 : !strcmp(optarg, "prim") ? SEP_PRIM :
				!strcmp(optarg, "nobin") ? SEP_NOBIN : !strcmp(optarg, "newsc") ? SEP_NEWSC :
				!strcmp(optarg, "newsc-ctx") ? SEP_NEWSC_CTX : !strcmp(optarg, "cbflush") ? SEP_CBFLUSH :
				!strcmp(optarg, "cbwb") ? SEP_CBWB :
				!strcmp(optarg, "gl2wb") ? SEP_GL2WB : !strcmp(optarg, "gl2inv") ? SEP_GL2INV : SEP_NONE;
			bad |= strcmp(optarg, "none") && strcmp(optarg, "break") && strcmp(optarg, "ctx") && strcmp(optarg, "ctx2") &&
			       strcmp(optarg, "prim") && strcmp(optarg, "nobin") && strcmp(optarg, "newsc") &&
			       strcmp(optarg, "newsc-ctx") && strcmp(optarg, "cbflush") && strcmp(optarg, "gl2wb") &&
			       strcmp(optarg, "gl2inv") && strcmp(optarg, "cbwb");
			break;
		case 'E': g_sep_every = (unsigned)strtoul(optarg, NULL, 0); bad |= !g_sep_every; break;
		case 'T': g_layer_ts = true; break;
		case 'H': g_throttle = (unsigned)strtoul(optarg, NULL, 0); bad |= !g_throttle; break;
		case 'P': g_pending_ib = true; break;
		case 'F':
			g_fill = !strcmp(optarg, "none") ? FILL_NONE : !strcmp(optarg, "dma-wb") ? FILL_DMA_WB :
				 !strcmp(optarg, "dma-stream") ? FILL_DMA_STREAM : !strcmp(optarg, "draw") ? FILL_DRAW :
				 !strcmp(optarg, "dma-cbflush") ? FILL_DMA_CBFLUSH : !strcmp(optarg, "dma-cbwb") ? FILL_DMA_CBWB :
				 !strcmp(optarg, "draw-cb") ? FILL_DRAW_CB : !strcmp(optarg, "draw-cbwb") ? FILL_DRAW_CBWB :
				 !strcmp(optarg, "draw-gl2wb") ? FILL_DRAW_GL2WB : FILL_DMA;
			bad |= strcmp(optarg, "dma") && strcmp(optarg, "none") && strcmp(optarg, "dma-wb") &&
			       strcmp(optarg, "dma-stream") && strcmp(optarg, "draw") && strcmp(optarg, "dma-cbflush") &&
			       strcmp(optarg, "dma-cbwb") && strcmp(optarg, "draw-cb") && strcmp(optarg, "draw-cbwb") &&
			       strcmp(optarg, "draw-gl2wb");
			break;
		default: bad = true; break;
		}
	}
	bad |= !w || !h || w > 4096 || h > 4096 || !k || k > MAX_LAYERS || !frames || frames > MAX_FRAMES;
	bad |= !inflight || inflight > ARIEL_RING_MAX || cutoff_c < 1 || !mode_s || (skip_last && k < 2);
	bad |= g_pending_ib && inflight != 2;
	if (bad) {
		printf("usage: %s --mode opaque|max [--layers 1..%u] [--frames 1..%u] [--size WxH] [--in-flight 1..4] "
		       "[--csv PATH] [--tele-csv PATH] [--clock TEXT] [--cutoff C] [--control skip-last (K > 1)] "
		       "[--ref-only] [--vs FILE] [--ps FILE] [--layer-sep none|break|ctx|ctx2|prim|nobin|newsc|newsc-ctx|cbflush|cbwb|gl2wb|gl2inv]\n"
		       "            [--sep-every N] [--layer-ts] [--throttle K] [--pending-ib (--in-flight 2)]\n"
		       "            [--fill dma|none|dma-wb|dma-stream|draw|dma-cbflush|dma-cbwb|draw-cb|draw-cbwb|draw-gl2wb]\n",
		       argv[0], MAX_LAYERS, MAX_FRAMES);
		return 1;
	}

	/* ---- the model ---- */
	static struct gpu G;
	G.w = w, G.h = h;
	if (!blend_object(&G.bc)) {
		fprintf(stderr, "[error] the blend object refused MAX / ONE / ONE\n");
		return 1;
	}
	const uint32_t word = mode == MODE_MAX ? G.bc.cb_blend_control : 0;
	uint8_t want[4], ctl[4];
	bool exact[4], cexact[4];
	if (model(word, k, k, want, exact) || (skip_last && model(word, k - 1, k, ctl, cexact))) {
		printf("[ERROR] the model refused the blend word 0x%08x or hit a rounding tie\n[end] exit code 3\n", word);
		return 3;
	}
	unsigned tol[4], ctl_gap = 0;
	for (unsigned ch = 0; ch < 4; ch++) {
		tol[ch] = exact[ch] ? 0 : 1;
		if (skip_last) {
			const unsigned dlt = (unsigned)abs((int)want[ch] - (int)ctl[ch]);
			ctl_gap = dlt > ctl_gap + tol[ch] ? dlt - tol[ch] : ctl_gap;
		}
	}
	printf("[ref] %s, %u layers over 0x%08x (word 0x%08x): every pixel 0x%08x, tolerance R %u G %u B %u A %u LSB\n",
	       mode == MODE_MAX ? "max" : "opaque", k, pack(k_bg), word, pack(want), tol[0], tol[1], tol[2], tol[3]);
	if (skip_last) {
		printf("[%s] control skip-last: %u layers give 0x%08x, beyond the tolerance by %u LSB\n", ctl_gap ? "ok" : "ERROR",
		       k - 1, pack(ctl), ctl_gap);
		if (!ctl_gap)
			return 3;
	}
	if (refonly) {
		printf("[ok] reference only\n[end] exit code 0\n");
		return 0;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	struct tele tl = { 0 };
	struct frame_row *rows = calloc(frames, sizeof *rows);
	char err[256] = "";
	if (!rows || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (ariel_gfx_device_init(&G.g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	if (ariel_color_target_init(&G.rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, G.rt.size_bytes + (4 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, inflight * SLOT_BYTES + (1 << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, (uint64_t)frames * ts_stride(k) + (2 << 20), true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size || ariel_vs_load_blob(&G.vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&G.ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	if (G.vs.abi.arg_bytes != 24 || G.ps.abi.arg_bytes != 16) {
		fprintf(stderr, "[error] expected tri_vs (24-byte args) and tri_fs (16-byte args)\n");
		goto out;
	}
	struct ariel_alloc ts, scratch;
	if (!ariel_heap_alloc(&vram, G.rt.size_bytes, 1 << 16, &G.area) ||
	    !ariel_heap_alloc(&readback, (uint64_t)frames * ts_stride(k), 256, &ts) ||
	    !ariel_heap_alloc(&readback, 64, 64, &scratch))
		goto out;
	g_scratch_va = scratch.va;
	rd.va = G.area.va;
	if (ariel_color_target_init(&G.rt, &rd, err, sizeof err) ||
	    ariel_ring_init(&ring, &d, &upload, &readback, inflight, SLOT_BYTES, NULL))
		goto out;
	memset(ts.cpu, 0, ts.size);
	printf("[cfg] %ux%u R8G8B8A8 (%" PRIu64 " bytes), %u full-screen layers, mode %s, %u frames, %u in flight; clock "
	       "%s%s\n", w, h, G.rt.size_bytes, k, mode == MODE_MAX ? "max (blend MAX ONE ONE)" : "opaque (blending off)",
	       frames, inflight, clock_s, skip_last ? "  CONTROL: skip-last" : "");
	if (g_sep != SEP_NONE)
		printf("[cfg] --layer-sep: %s\n", g_sep == SEP_BREAK ? "EVENT_WRITE BREAK_BATCH before layers 2..K" :
		       g_sep == SEP_CTX ? "VGT_GS_OUT_PRIM_TYPE again (context) before layers 2..K" :
		       g_sep == SEP_CTX2 ? "PA_SC_CLIPRECT_RULE again (context) before layers 2..K" :
		       g_sep == SEP_PRIM ? "VGT_PRIMITIVE_TYPE again (uconfig) before layers 2..K" :
		       g_sep == SEP_NOBIN ? "the binner off for the frame (PA_SC_BINNER_CNTL_0 0x10040123)" :
		       g_sep == SEP_NEWSC ? "the binner off for the frame, the PS5's default (PA_SC_BINNER_CNTL_0 0x00000002)" :
		       g_sep == SEP_CBFLUSH ? "RELEASE_MEM CACHE_FLUSH_AND_INV_TS before layers 2..K" :
		       g_sep == SEP_CBWB ? "the fence's RELEASE_MEM (CACHE_FLUSH_AND_INV_TS + GL2 write-back) before layers 2..K" :
		       g_sep == SEP_GL2WB ? "ACQUIRE_MEM GL2_WB before layers 2..K" :
		       g_sep == SEP_GL2INV ? "ACQUIRE_MEM GL2 write-back + invalidate (the ring's GCR) before layers 2..K" :
		       "PA_SC_BINNER_CNTL_0 0x00000002 for the frame, and VGT_GS_OUT_PRIM_TYPE again before layers 2..K");
	if (g_sep_every != 1)
		printf("[cfg] --sep-every %u: the separator only before layers whose index is a multiple of %u\n", g_sep_every,
		       g_sep_every);
	if (g_layer_ts)
		printf("[cfg] --layer-ts: a bottom-of-pipe timestamp after every layer (%u RELEASE_MEM per frame)\n", k);
	if (g_throttle)
		printf("[cfg] --throttle %u: before layer i >= %u the CP waits (WAIT_REG_MEM) for layer i - %u's fence; "
		       "at most %u layers in flight, no context roll\n", g_throttle, g_throttle, g_throttle, g_throttle);
	if (g_pending_ib)
		printf("[cfg] --pending-ib: an empty IB submitted after every frame in the other slot (frames do not overlap; "
		       "the ring always holds one IB behind the CP's)\n");
	if (g_fill != FILL_DMA)
		printf("[cfg] --fill: the measured frames clear the target by %s\n",
		       g_fill == FILL_NONE ? "nothing (no clear)" :
		       g_fill == FILL_DMA_WB ? "CP DMA, then ACQUIRE_MEM GL2_WB" :
		       g_fill == FILL_DMA_STREAM ? "CP DMA with DST_CACHE_POLICY Stream" :
		       g_fill == FILL_DMA_CBFLUSH ? "CP DMA, then RELEASE_MEM CACHE_FLUSH_AND_INV_TS" :
		       g_fill == FILL_DMA_CBWB ? "CP DMA, then the fence's RELEASE_MEM (CB flush + GL2 write-back)" :
		       g_fill == FILL_DRAW_CB ? "an opaque draw, then RELEASE_MEM CACHE_FLUSH_AND_INV_TS" :
		       g_fill == FILL_DRAW_CBWB ? "an opaque draw, then the fence's RELEASE_MEM (CB flush + GL2 write-back)" :
		       g_fill == FILL_DRAW_GL2WB ? "an opaque draw, then ACQUIRE_MEM GL2_WB" :
		       "an opaque full-screen draw (no CP DMA)");

	/* ---- the judged frame ---- */
	rc = 3;
	{
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		if (!record(&fr.cb, &G, mode, skip_last ? k - 1 : k, k, 0) || ariel_ring_submit(&ring, &fr)) {
			fprintf(stderr, "[error] recording or submit failed\n");
			rc = 1;
			goto out;
		}
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] the judged frame's fence did not signal (GPU hang?)\n");
			rc = 2;
			goto out;
		}
		const volatile uint32_t *ci = G.area.cpu;
		const unsigned row_dw = G.rt.pitch_bytes / 4;
		uint64_t wrong = 0, hist[4][3] = { { 0 } };     /* per channel: below, equal, above (within tol) */
		unsigned shown = 0;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const uint32_t got = ci[(uint64_t)y * row_dw + x];
				bool ok = true;
				for (unsigned ch = 0; ch < 4; ch++) {
					const int dv = (int)(got >> (8 * ch) & 0xFF) - (int)want[ch];
					ok &= (unsigned)abs(dv) <= tol[ch];
					hist[ch][dv < 0 ? 0 : dv > 0 ? 2 : 1]++;
				}
				if (!ok && shown++ < 4 && !skip_last)
					printf("[px]  (%u, %u) 0x%08x, expected 0x%08x\n", x, y, got, pack(want));
				wrong += !ok;
			}
		if (skip_last) {
			rc = wrong ? 0 : 3;
			printf("%s control skip-last: %" PRIu64 " of %u px outside the tolerance%s\n", rc ? "[ERROR]" : "[ok]", wrong,
			       w * h, rc ? ": the check MISSED it" : "");
			goto out;
		}
		printf("[%s] judged frame: %u px, %" PRIu64 " outside the tolerance; per channel below / equal / above: R %" PRIu64
		       "/%" PRIu64 "/%" PRIu64 " G %" PRIu64 "/%" PRIu64 "/%" PRIu64 " B %" PRIu64 "/%" PRIu64 "/%" PRIu64 " A %" PRIu64
		       "/%" PRIu64 "/%" PRIu64 "\n", wrong ? "ERROR" : "ok", w * h, wrong, hist[0][0], hist[0][1], hist[0][2],
		       hist[1][0], hist[1][1], hist[1][2], hist[2][0], hist[2][1], hist[2][2], hist[3][0], hist[3][1], hist[3][2]);
		if (wrong)
			goto out;
	}

	/* ---- the measurement ---- */
	char dev[512];
	const bool have_tele = !tele_find_device(dev, sizeof dev) && tele_open(&tl, dev) > 0;
	if (!have_tele || tele_start(&tl, 100, cutoff_c, 36000)) {
		fprintf(stderr, "[error] the %d C cutoff needs the telemetry\n", cutoff_c);
		rc = 1;
		goto out;
	}
	rc = 0;
	unsigned done = 0, dw = 0;
	const uint64_t t_start = tele_now_ns();
	for (unsigned f = 0; f < frames; f++) {
		if (tele_tripped(&tl)) {
			/* signed: the first sample is taken at tele_start(), before frame 0 */
			const int64_t at = (int64_t)atomic_load(&tl.trip_ns) - (int64_t)t_start;
			printf("[tele] THERMAL CUTOFF: the edge reached %d C at frame %u; trip %+.1f ms from the loop's start, seen "
			       "%.1f ms after it\n", cutoff_c, f, at / 1e6, (double)(tele_now_ns() - t_start) / 1e6);
			rc = TELE_EXIT_THERMAL;
			break;
		}
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] frame %u: the slot's previous frame did not finish (GPU hang?)\n", f);
			rc = 2;
			break;
		}
		rows[f].frame = f;
		rows[f].cpu_begin_ns = tele_now_ns();
		if (!record(&fr.cb, &G, mode, k, k, ts.va + (uint64_t)ts_stride(k) * f) || ariel_ring_submit(&ring, &fr)) {
			fprintf(stderr, "[error] frame %u: recording or submit failed\n", f);
			rc = 1;
			break;
		}
		rows[f].cpu_submit_ns = tele_now_ns();
		dw = fr.cb.cdw;
		done = f + 1;
		if (g_pending_ib) {
			struct ariel_frame e;
			if (ariel_ring_begin(&ring, &e, TIMEOUT_NS) || ariel_ring_submit(&ring, &e)) {
				fprintf(stderr, "[ERROR] frame %u: the pending empty IB could not be submitted\n", f);
				rc = 1;
				break;
			}
		}
	}
	if (ariel_ring_drain(&ring, TIMEOUT_NS) && rc != 1) {
		fprintf(stderr, "[ERROR] the last frames did not finish (GPU hang?)\n");
		rc = 2;
	}
	tele_stop(&tl);
	const volatile uint64_t *tv = ts.cpu;
	const unsigned tsw = ts_stride(k) / 8;   /* qwords per frame */
	uint64_t *lay = calloc(done ? done : 1, sizeof *lay), *per = calloc(done ? done : 1, sizeof *per);
	unsigned ts_bad = 0, nl = 0, np = 0, sp_idle = 0, sp_long = 0;
	for (unsigned f = 0; lay && f < done; f++) {
		const uint64_t t0 = tv[tsw * f], t1 = tv[tsw * f + 1], t2 = tv[tsw * f + 2];
		if (!t0 || !t1 || !t2 || t0 > t1 || t1 >= t2) {
			if (ts_bad++ < 4)
				printf("[ERROR] frame %u: timestamps %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", f, t0, t1, t2);
			continue;
		}
		rows[f].gpu_begin_ns = ariel_gpu_ticks_to_ns(&d, t0);
		rows[f].gpu_end_ns = ariel_gpu_ticks_to_ns(&d, t2);
		lay[nl++] = ariel_gpu_ticks_to_ns(&d, t2 - t1);
	}
	unsigned overlap = 0;   /* frame k+1's top before frame k's bottom (the measured frames reuse one target) */
	for (unsigned f = 1; per && f < done; f++)
		if (rows[f].gpu_end_ns && rows[f - 1].gpu_end_ns && rows[f].gpu_end_ns >= rows[f - 1].gpu_end_ns) {
			per[np++] = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
			overlap += rows[f].gpu_begin_ns < rows[f - 1].gpu_end_ns;
		}
	const struct frame_stat ps = frame_stat_of(per, np);
	for (unsigned f = 1; f < done; f++) {      /* the spikes, tests/perf/cubes.c's rule */
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		const uint64_t p = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		const uint64_t idle = rows[f].gpu_begin_ns > rows[f - 1].gpu_end_ns ? rows[f].gpu_begin_ns - rows[f - 1].gpu_end_ns : 0;
		if (2 * p < 3 * ps.p50)
			continue;
		if (2 * idle > p - ps.p50)
			sp_idle++;
		else
			sp_long++;
	}
	const struct frame_stat ls = frame_stat_of(lay, nl);
	free(lay);
	free(per);
	if (g_layer_ts && done) {
		/* per layer index: p50 over the frames of its completion minus the previous one's */
		uint64_t *dl = calloc(done, sizeof *dl);
		FILE *lf = NULL;
		if (csv) {
			char path[1024];
			snprintf(path, sizeof path, "%s.layers.csv", csv);
			lf = fopen(path, "w");
			if (lf) {
				fprintf(lf, "frame,gpu_fill_ns");
				for (unsigned i = 0; i < k; i++)
					fprintf(lf, ",l%u_ns", i);
				fprintf(lf, "\n");
				for (unsigned f = 0; f < done; f++) {
					fprintf(lf, "%u,%llu", f, (unsigned long long)ariel_gpu_ticks_to_ns(&d, tv[tsw * f + 1]));
					for (unsigned i = 0; i < k; i++)
						fprintf(lf, ",%llu", (unsigned long long)ariel_gpu_ticks_to_ns(&d, tv[tsw * f + 3 + i]));
					fprintf(lf, "\n");
				}
				fclose(lf);
			}
		}
		printf("[layer ts] p50 us from the previous layer's completion (layer 0: from the fill's top), layers 0..%u:",
		       k - 1);
		unsigned lbad = 0;
		for (unsigned i = 0; dl && i < k; i++) {
			unsigned n = 0;
			for (unsigned f = 0; f < done; f++) {
				const uint64_t prev = tv[tsw * f + (i ? 2 + i : 1)], cur = tv[tsw * f + 3 + i];
				if (!prev || !cur || cur < prev) {
					lbad++;
					continue;
				}
				dl[n++] = ariel_gpu_ticks_to_ns(&d, cur - prev);
			}
			printf(" %.0f", frame_stat_of(dl, n).p50 / 1e3);
		}
		printf("\n[layer ts] %u layer timestamps missing or out of order%s\n", lbad,
		       lf ? "; absolute values in <csv>.layers.csv" : "");
		free(dl);
	}
	if (ts_bad && !rc)
		rc = 4;
	struct frame_summary sum;
	if (frame_summarize(rows, done, &sum)) {
		rc = rc ? rc : 1;
		goto out;
	}
	if (csv && frame_csv_write(csv, rows, done))
		printf("[warn] could not write %s\n", csv);
	if (tele_csv && tl.rows && tele_write_csv(&tl, tele_csv))
		printf("[warn] could not write %s\n", tele_csv);
	char name[64];
	snprintf(name, sizeof name, "overdraw %s %u", mode == MODE_MAX ? "max" : "opaque", k);
	frame_print_summary(name, &sum, clock_s, tl.rows ? tele_max_edge_mC(&tl) : -1);
	printf("[gpu period] bottom to bottom p50 %.1f p99 %.1f max %.1f us over %u frame pairs; [spikes] %u idle, %u longer; "
	       "top before the previous bottom in %u\n", ps.p50 / 1e3, ps.p99 / 1e3, ps.max / 1e3, np, sp_idle, sp_long, overlap);
	const double px = (double)k * w * h;
	/* After the fill to bottom is the K layers alone only when no frame overlaps the one before it:
	 * with an overlap, frame k's layers are still running when frame k+1's fill ends, and the
	 * interval also holds them (20261106-124222-phase4-final: 4735 us against a 3583 us period).
	 * Then the per-layer cost is the period's slope over K (tests/perf/README/workloads.md). */
	printf("[layers] after the fill to bottom p50 %.1f p99 %.1f us for %u layers of %u px: %.2f Gpx/s, %.2f us per layer%s; "
	       "IB %u dwords; %u frames with bad timestamps\n", ls.p50 / 1e3, ls.p99 / 1e3, k, w * h,
	       ls.p50 ? px / ls.p50 : 0.0, ls.p50 / 1e3 / k, overlap ? " (OVERLAPPED frames: read the period's slope)" : "",
	       dw, ts_bad);
	printf("%s overdraw: %u layers, %s, %u of %u frames\n", rc ? (rc == TELE_EXIT_THERMAL ? "[stop]" : "[ERROR]") : "[ok]",
	       k, mode == MODE_MAX ? "max" : "opaque", done, frames);
out:
	tele_free(&tl);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(rows);
	printf("[end] exit code %d\n", rc);
	return rc;
}
