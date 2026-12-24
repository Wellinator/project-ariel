// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4, the first workload: thousands of instanced cubes, the cost of a draw
 * call (docs/ROADMAP.md section 3).
 *
 *   cubes --mode inst|draws [--instances N] [--frames F] [--size WxH] [--csv PATH]
 *         [--tele-csv PATH] [--clock TEXT] [--no-cutoff] [--in-flight K] [--phase-ts]
 *         [--control skip1] [--ref-only [--camera-scale S]]
 *         [--vs FILE] [--ps FILE] [--draw-regs both|prim|gsout|none]
 *
 * The scene: N copies of tests/graphics' cube (tests/perf/cube_inst.vert, location 2 per instance from
 * binding 1, the same blobs as inst_test) on a ceil(sqrt N) grid, one fixed pose, the whole grid
 * on screen. Two ways to draw the same N cubes in the same order:
 *   inst   ONE draw: ariel_cmd_set_num_instances(N), start instance 0, one DRAW_INDEX_2
 *   draws  N draws of one instance: ariel_cmd_set_num_instances(1) once, then per cube
 *          ariel_cmd_set_start_instance(i) and ariel_cmd_draw_index() (the fetch reads entry i)
 * The draw-call cost is the difference between the two, per cube. What one draw of the SDK
 * emits (draw.c, since sdk/PROPOSAL-prim-state.md): SET_SH_REG of the start instance (3 dwords)
 * and DRAW_INDEX_2 (6): 9 dwords; the primitive state (VGT_PRIMITIVE_TYPE, VGT_GS_OUT_PRIM_TYPE
 * and three more) is set once after the VS. Until then every draw also rewrote VGT_PRIMITIVE_TYPE
 * and VGT_GS_OUT_PRIM_TYPE (15 dwords), ~15.7 + ~5.9 ns a draw (20261106-161649-phase5-drawregs-1000).
 *
 * --draw-regs (a measuring instrument, tools/radv-compare/README/draw-cost.md "Where the draw cost goes"): in --mode
 * draws, the FIRST draw is ariel_cmd_draw_index() as always, and every later draw writes the named
 * registers again before its DRAW_INDEX_2, in the SDK's encoding (ariel_cmd_set_prim_state():
 * VGT_PRIMITIVE_TYPE through SET_UCONFIG_REG_INDEX with index 1, VGT_GS_OUT_PRIM_TYPE through
 * SET_CONTEXT_REG), with their unchanged values:
 *   both   both registers per draw: the SDK's draw before sdk/PROPOSAL-prim-state.md (the old cost)
 *   prim   VGT_PRIMITIVE_TYPE only        gsout  VGT_GS_OUT_PRIM_TYPE only
 *   none   no register: the bytes the SDK's draw emits now (the control: equal to the default)
 * The values never change between draws, so every mode draws the same image (checks 1-3 judge it).
 *
 * Before anything is timed (exit 3 if not):
 *   1. per pixel, the small grid: 16 cubes at inst_test's camera, two poses, in BOTH modes, each
 *      judged against tests/perf/inst_ref.h (every judged pixel exactly its texel, the clear color
 *      outside, each instance >= MIN_PX judged pixels). inst_ref.h cannot judge thousands of cubes
 *      (struct pxref's 8-bit triangle id: 21 instances at most; and its per-pixel loop over every
 *      triangle is O(pixels x triangles)), so the large grid is judged by 2 and 3;
 *   2. the large grid's geometry on the CPU: every vertex of every cube inside the view volume
 *      (|x|, |y| <= w, 0 <= z <= w) with its margin printed: no cube is clipped or off screen;
 *   3. the large grid on the GPU: one frame in each mode, the two images equal bit for bit (the
 *      same triangles in the same order, so the same depth test results), and both show cubes and
 *      the clear color. Control skip1: the "draws" frame leaves out cube N/2; the images must then
 *      differ (exit 0 only if the comparison sees it; nothing is timed).
 *
 * Then F frames of --mode, two frames in flight (ariel_ring), the pose fixed (one UBO written
 * once). Per frame: cpu_begin after ariel_ring_begin() returns (the slot is free), the IB
 * recorded, cpu_submit after ariel_ring_submit(); in the IB ariel_cmd_write_timestamp(TOP) first
 * and (BOTTOM) last, RADV's form (tests/perf/ts_pair.h). The per-frame CSV (tests/perf/frame_csv.h) and
 * the telemetry CSV beside it (tests/perf/telemetry.h, 10 Hz); the cutoff at 85 C stops the run with
 * exit 7. Frame time is cpu_begin to cpu_begin. The GPU number to read is the period, bottom to
 * bottom of consecutive frames ([gpu period]): the CP can reach frame k+1's top before frame k's
 * bottom, and top to bottom (frame_csv.h's "gpu") then includes the end of frame k. The overlap
 * count is printed. The draw-call cost is (period of draws - period of inst) / N.
 *
 * --in-flight K (1..4, default 2): frames in flight in the measured loop (ariel_ring slots).
 * --phase-ts: two more TOP timestamps in the measured IB, after the color fill and after the
 * depth clear. Both are CP DMA fills with CP_SYNC on the last packet ("CP waits for the DMA",
 * sdk/include/ariel/pm4.h, from the kernel's nvd.h), so a COPY_DATA after one is written when
 * that fill has finished; the frame splits into fill, clear and the rest. Off by default: the
 * plans measured before it keep their IB.
 * --ref-only: no device; check 2 for N, the small grid's references (check 1's expectations).
 * --camera-scale S (with --ref-only only): the camera's distance times S, check 2's control: at
 * 0.5 cubes leave the view volume and check 2 must fail (make check).
 *
 * Exit codes: 0 ok (or the control seen), 1 setup, 2 fence timeout (hang), 3 pixels or images
 * wrong (or the control missed, or a CPU check failed), 4 a frame's timestamps not written or
 * out of order, 7 thermal cutoff.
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
#include "ariel/shader.h"
#include "frame_csv.h"
#include "cubes_scene.h"
#include "telemetry.h"

#define TIMEOUT_NS      3000000000ull
#define MAX_N           32768u
#define MAX_FRAMES      100000u
#define DRAW_DW         15u                     /* one draw in "draws" mode (see above) */
#define FRAME_FIXED     (64u << 10)             /* the rest of a frame's IB, with room to spare */
#define ALIGN_UP(x, a)  (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

enum mode { MODE_INST, MODE_DRAWS };

/* --draw-regs: which primitive registers the draws after the first one write (bit 0 prim, 1 gsout);
 * -1 = the SDK's ariel_cmd_draw_index() for every draw (the default) */
#define DRAW_REG_PRIM   1
#define DRAW_REG_GSOUT  2
static int g_draw_regs = -1;

/* a later draw of --draw-regs: the named registers again (unchanged values), then the SDK's draw packet */
static bool draw_index_regs(struct ariel_cmdbuf *cb, unsigned regs, unsigned index_count, uint64_t index_va)
{
	bool ok = true;
	if (regs & DRAW_REG_PRIM) {
		uint32_t *p = ariel_cmd_reserve(cb, 3);
		if (!p)
			return false;
		p[0] = PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX, 1);
		p[1] = ((R_VGT_PRIMITIVE_TYPE - ARIEL_UCONFIG_REG_BASE) >> 2) | (1u << 28);   /* draw.c set_regs(), index 1 */
		p[2] = ARIEL_PRIM_TRILIST;
	}
	if (regs & DRAW_REG_GSOUT) {
		const uint32_t v = VGT_GS_OUTPRIM_TRISTRIP;
		ok &= ariel_cmd_set_context_regs(cb, R_VGT_GS_OUT_PRIM_TYPE, &v, 1);
	}
	uint32_t *p = ariel_cmd_reserve(cb, 6);
	if (!ok || !p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_DRAW_INDEX_2, 4);            /* draw.c ariel_cmd_draw_index() */
	p[1] = index_count;
	p[2] = (uint32_t)index_va;
	p[3] = (uint32_t)(index_va >> 32);
	p[4] = index_count;
	p[5] = DI_SRC_SEL_DMA;
	return true;
}

/* the scene and its CPU checks: cubes_scene.h (shared with tools/radv-compare/vkwork.c) */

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

/* ------------------------------------------------------------------ the GPU side */

/* one set of cubes: its per-instance buffer, matrix UBO and the VS's two tables */
struct scene {
	unsigned n;
	struct ariel_alloc inst, ubo, vbt, vst;
};

struct gpu {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_ps_inputs in;
	struct ariel_color_target rt;
	struct ariel_depth_target dt;
	struct ariel_alloc area, ibuf, pst;
	unsigned w, h;
};

/* The frame's IB. ts_va = 0: no timestamps, else 32 bytes: top, after the color fill and after the
 * depth clear (phase only, else left 0), bottom; skip < n: that cube is left out (control). */
static bool record(struct ariel_cmdbuf *cb, const struct gpu *G, const struct scene *s, enum mode m, uint32_t clear,
		   unsigned skip, uint64_t ts_va, bool phase)
{
	bool ok = true;
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_fill(cb, G->area.va, G->rt.size_bytes, clear, true);
	if (ts_va && phase)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 8, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_clear_depth_target(cb, &G->dt, 1.0f);
	if (ts_va && phase)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 16, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_gfx_default_state(cb, &G->g);
	ok &= ariel_cmd_set_color_target(cb, 0, &G->rt);
	ok &= ariel_cmd_set_depth_target(cb, &G->dt);
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	struct ariel_primitive_setup prim;
	ariel_primitive_setup_init(&prim, ARIEL_CULL_BACK, ARIEL_FRONT_CCW);
	ok &= ariel_cmd_set_depth_control(cb, &dc);
	ok &= ariel_cmd_set_primitive_setup(cb, &prim);
	ok &= ariel_cmd_set_vs(cb, &G->vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, &G->vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, &G->ps);
	ok &= ariel_cmd_set_ps_inputs(cb, &G->in);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)G->w, (float)G->h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, G->w, G->h);
	const uint64_t vsa[2] = { s->vbt.va, s->vst.va }, psa = G->pst.va;
	ok &= ariel_cmd_set_vs_args(cb, &G->vs, vsa, sizeof vsa);
	ok &= ariel_cmd_set_vertex_offset(cb, &G->vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, &G->ps, &psa, sizeof psa);
	ok &= ariel_cmd_set_index_size(cb, 16);
	if (m == MODE_INST) {
		ok &= ariel_cmd_set_start_instance(cb, &G->vs, 0);
		ok &= ariel_cmd_set_num_instances(cb, s->n);
		ok &= ariel_cmd_draw_index(cb, NI, G->ibuf.va);
	} else {
		ok &= ariel_cmd_set_num_instances(cb, 1);
		bool first = true;
		for (unsigned i = 0; i < s->n && ok; i++) {
			if (i == skip)
				continue;
			ok &= ariel_cmd_set_start_instance(cb, &G->vs, i);
			if (first || g_draw_regs < 0)
				ok &= ariel_cmd_draw_index(cb, NI, G->ibuf.va);
			else
				ok &= draw_index_regs(cb, (unsigned)g_draw_regs, NI, G->ibuf.va);
			first = false;
		}
	}
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 24, ARIEL_TS_BOTTOM_OF_PIPE);
	return ok && !cb->overflow;
}

/* one frame, recorded, submitted and waited for; 0, 1 (recording) or 2 (hang) */
static int run_once(struct ariel_ring *ring, const struct gpu *G, const struct scene *s, enum mode m, uint32_t clear,
		    unsigned skip)
{
	__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before the submit */
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	if (!record(&fr.cb, G, s, m, clear, skip, 0, false)) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] a frame's fence did not signal (GPU hang?)\n");
		return 2;
	}
	return 0;
}

/* check 1's comparison: wrong pixels against the small grid's reference */
static uint64_t judge_small(const struct gpu *G, const struct pxref *px, uint32_t clear, uint64_t *judged)
{
	const volatile uint32_t *ci = G->area.cpu;
	const unsigned row_dw = G->rt.pitch_bytes / 4;
	uint64_t wrong = 0;
	unsigned shown = 0;
	*judged = 0;
	for (unsigned y = 0; y < G->h; y++)
		for (unsigned x = 0; x < G->w; x++) {
			const struct pxref *p = &px[(size_t)y * G->w + x];
			if (p->cls == PX_SKIP)
				continue;
			const uint32_t want = p->cls == PX_FACE ? p->color : clear, got = ci[(uint64_t)y * row_dw + x];
			(*judged)++;
			if (got != want && shown++ < 6)
				printf("[px]  (%u, %u) %s %u: 0x%08x, expected 0x%08x\n", x, y,
				       p->cls == PX_FACE ? "instance" : "outside", p->cls == PX_FACE ? p->tri / 12u : 0u, got, want);
			wrong += got != want;
		}
	return wrong;
}

static void copy_image(const struct gpu *G, uint32_t *dst)
{
	const volatile uint32_t *ci = G->area.cpu;
	const unsigned row_dw = G->rt.pitch_bytes / 4;
	for (unsigned y = 0; y < G->h; y++)
		for (unsigned x = 0; x < G->w; x++)
			dst[(size_t)y * G->w + x] = ci[(uint64_t)y * row_dw + x];
}

static bool scene_init(struct scene *s, struct ariel_heap *vram, struct ariel_heap *tables, const struct gpu *G,
		       const struct ariel_alloc *vbuf, unsigned n)
{
	s->n = n;
	if (!ariel_heap_alloc(vram, (uint64_t)n * sizeof(struct inst4), 256, &s->inst) ||
	    !ariel_heap_alloc(vram, 256, 256, &s->ubo) || !ariel_heap_alloc(tables, 16u * G->vs.vi.num_bindings, 256, &s->vbt) ||
	    !ariel_heap_alloc(tables, G->vs.abi.res.table_bytes, 256, &s->vst))
		return false;
	fill_grid(s->inst.cpu, n);
	struct ariel_buffer_desc vbd, nbd, ubd;
	return !ariel_desc_vertex_buffer(&vbd, vbuf->va, sizeof(struct vtx), NV) &&
	       !ariel_desc_vertex_buffer(&nbd, s->inst.va, sizeof(struct inst4), n) && !ariel_desc_buffer(&ubd, s->ubo.va, 64) &&
	       !ariel_vertex_table_put(s->vbt.cpu, &G->vs, 0, &vbd) && !ariel_vertex_table_put(s->vbt.cpu, &G->vs, 1, &nbd) &&
	       !ariel_table_put_buffer(s->vst.cpu, &G->vs.abi.res, 2, 0, &ubd);
}

int main(int argc, char **argv)
{
	unsigned w = 1000, h = 600, n = 4096, frames = 300;
	bool refonly = false, bad = false, skip1 = false, cutoff = true, phase = false;
	unsigned inflight = 2;
	enum mode mode = MODE_INST;
	const char *mode_s = NULL, *csv = NULL, *tele_csv = NULL, *clock_s = "auto (not locked: not judged)";
	const char *vs_path = "tests/perf/cube_inst_vs.asb", *ps_path = "tests/perf/tri_tex_fs.asb";   /* tests/perf/Makefile INSTB */
	static const struct option lo[] = {
		{ "mode", required_argument, 0, 'm' }, { "instances", required_argument, 0, 'n' },
		{ "frames", required_argument, 0, 'f' }, { "size", required_argument, 0, 's' },
		{ "csv", required_argument, 0, 'o' }, { "tele-csv", required_argument, 0, 't' },
		{ "clock", required_argument, 0, 'k' }, { "no-cutoff", no_argument, 0, 'N' },
		{ "in-flight", required_argument, 0, 'K' }, { "phase-ts", no_argument, 0, 'P' },
		{ "control", required_argument, 0, 'C' }, { "ref-only", no_argument, 0, 'R' },
		{ "camera-scale", required_argument, 0, 'c' }, { "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' },
		{ "draw-regs", required_argument, 0, 'D' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'm':
			mode_s = optarg;
			mode = !strcmp(optarg, "draws") ? MODE_DRAWS : MODE_INST;
			bad |= strcmp(optarg, "draws") && strcmp(optarg, "inst");
			break;
		case 'n': n = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'f': frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'o': csv = optarg; break;
		case 't': tele_csv = optarg; break;
		case 'k': clock_s = optarg; break;
		case 'N': cutoff = false; break;
		case 'K': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'P': phase = true; break;
		case 'C': skip1 = !strcmp(optarg, "skip1"); bad |= !skip1; break;
		case 'R': refonly = true; break;
		case 'c': g_cam_scale = strtod(optarg, NULL); break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		case 'D':
			g_draw_regs = !strcmp(optarg, "both") ? DRAW_REG_PRIM | DRAW_REG_GSOUT : !strcmp(optarg, "prim") ? DRAW_REG_PRIM
				    : !strcmp(optarg, "gsout") ? DRAW_REG_GSOUT : !strcmp(optarg, "none") ? 0 : -2;
			bad |= g_draw_regs == -2;
			break;
		default: bad = true; break;
		}
	}
	bad |= !inflight || inflight > ARIEL_RING_MAX;
	bad |= !w || !h || w > 4096 || h > 4096 || n < 2 || n > MAX_N || !frames || frames > MAX_FRAMES;
	bad |= g_draw_regs >= 0 && mode != MODE_DRAWS;     /* --draw-regs is about the N draws */
	bad |= (!refonly && !mode_s) || (refonly && skip1) || !(g_cam_scale > 0) || (g_cam_scale != 1.0 && !refonly);
	if (bad) {
		printf("usage: %s --mode inst|draws [--instances 2..%u] [--frames 1..%u] [--size WxH] [--csv PATH] "
		       "[--tele-csv PATH] [--clock TEXT] [--no-cutoff] [--in-flight 1..4] [--phase-ts] [--control skip1] [--ref-only] [--vs FILE] "
		       "[--ps FILE] [--draw-regs both|prim|gsout|none (--mode draws)]\n", argv[0], MAX_N, MAX_FRAMES);
		return 1;
	}
	struct vtx cv[NV];
	uint32_t cidx[NI];
	build_cube(cv, cidx);
	struct inst4 *grid = malloc((size_t)n * sizeof *grid);
	struct pxref *px = malloc((size_t)w * h * SMALL_POSES * sizeof *px);
	uint32_t *img = malloc((size_t)w * h * sizeof *img);
	if (!grid || !px || !img)
		return 1;
	fill_grid(grid, n);
	float big_mvpf[16], small_mvpf[SMALL_POSES][16];
	int rc = check_fit(n, w, h, cv, grid, big_mvpf);
	for (unsigned k = 0; k < SMALL_POSES && !rc; k++)
		rc = small_ref(px + (size_t)k * w * h, k, w, h, cv, cidx, small_mvpf[k]);
	if (refonly || rc) {
		printf("%s reference only, %ux%u, large grid %u cubes, small grid %u cubes x %u poses\n[end] exit code %d\n",
		       rc ? "[ERROR]" : "[ok]", w, h, n, SMALL_N, SMALL_POSES, rc);
		return rc;
	}

	rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 }, tables = { 0 };
	struct ariel_ring ring;
	struct tele tl = { 0 };
	struct frame_row *rows = calloc(frames, sizeof *rows);
	static struct gpu G;
	char err[256] = "";
	if (!rows || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	G.w = w, G.h = h;
	if (ariel_gfx_device_init(&G.g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_color_target_init(&G.rt, &rd, err, sizeof err) ||
	    ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, w, h, &zsize, &zalign)) {
		fprintf(stderr, "[error] targets: %s\n", err[0] ? err : "depth layout refused");
		goto out;
	}
	const uint64_t zoff = ALIGN_UP(G.rt.size_bytes, zalign), region = zoff + zsize;
	/* the IB: half of a ring slot; two slots (two frames in flight) */
	const uint64_t slot = 2 * ALIGN_UP((uint64_t)DRAW_DW * 4 * n + FRAME_FIXED, 1u << 16);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + 2ull * n * sizeof(struct inst4) + (8 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, inflight * slot + (1 << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, (uint64_t)frames * 32 + (2 << 20), true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size || ariel_vs_load_blob(&G.vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&G.ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	const struct ariel_resources *vr = &G.vs.abi.res, *pr = &G.ps.abi.res;
	if (G.vs.vi.num_bindings != 2 || G.vs.vi.stride[0] != sizeof(struct vtx) || G.vs.vi.stride[1] != sizeof(struct inst4) ||
	    !(G.vs.vi.attrib[2] & ARIEL_VS_ATTRIB_INSTANCE) || G.vs.start_instance_sgpr < 0 || G.vs.abi.arg_bytes != 16 ||
	    vr->num != 1 || vr->b[0].binding != 2 || G.ps.abi.arg_bytes != 8 || pr->num != 2) {
		fprintf(stderr, "[error] blobs: expected cube_inst_vs (bindings 0 / 20 and 1 / 16, location 2 per instance, "
			"a START_INSTANCE SGPR, UBO binding 2) and tri_tex_fs\n");
		goto out;
	}
	ariel_ps_inputs_init(&G.in, &G.vs, &G.ps);

	/* ---- memory ---- */
	struct ariel_alloc vbuf, texm, ts;
	struct ariel_image_desc tex_d;
	struct ariel_image_info ti = { .va = 1u << 16, .width = TEX_W, .height = TEX_H, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] texture: %s\n", err);
		goto out;
	}
	if (!ariel_heap_alloc(&vram, region, zalign, &G.area) || !ariel_heap_alloc(&vram, NV * sizeof(struct vtx), 256, &vbuf) ||
	    !ariel_heap_alloc(&vram, NI * 2, 256, &G.ibuf) || !ariel_heap_alloc(&vram, tex_d.size_bytes, 1u << 16, &texm) ||
	    !ariel_heap_alloc(&tables, pr->table_bytes, 256, &G.pst) ||
	    !ariel_heap_alloc(&readback, (uint64_t)frames * 32, 256, &ts))
		goto out;
	rd.va = G.area.va;
	struct ariel_depth_target_desc zd = { .va = G.area.va + zoff, .width = w, .height = h, .format = ARIEL_DEPTH_D32_FLOAT,
					      .clear_depth = 1.0f };
	ti.va = texm.va;
	if (ariel_color_target_init(&G.rt, &rd, err, sizeof err) || ariel_depth_target_init(&G.dt, &zd, err, sizeof err) ||
	    ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] targets: %s\n", err);
		goto out;
	}
	memcpy(vbuf.cpu, cv, sizeof cv);
	uint16_t *ip = G.ibuf.cpu;
	for (unsigned i = 0; i < NI; i++)
		ip[i] = (uint16_t)cidx[i];
	volatile uint32_t *tp = texm.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < tex_d.pitch_bytes / 4; x++)
			tp[y * (tex_d.pitch_bytes / 4) + x] = x < TEX_W ? k_col[x / 4][((x % 4) + y) & 1] : 0xDEADBEEFu;
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE };
	struct scene small, big;
	if (ariel_desc_sampler(&smp, &si, err, sizeof err) || ariel_table_put_image(G.pst.cpu, pr, 0, 0, &tex_d) ||
	    ariel_table_put_sampler(G.pst.cpu, pr, 1, 0, &smp) || !scene_init(&small, &vram, &tables, &G, &vbuf, SMALL_N) ||
	    !scene_init(&big, &vram, &tables, &G, &vbuf, n)) {
		fprintf(stderr, "[error] descriptors or tables refused: %s\n", err);
		goto out;
	}
	memcpy(big.ubo.cpu, big_mvpf, sizeof big_mvpf);
	memset(ts.cpu, 0, ts.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, inflight, slot, NULL))
		goto out;
	printf("[cfg] %ux%u R8G8B8A8 + D32; large grid %u cubes (%u triangles), mode %s, %u frames, %u in flight%s, "
	       "IB slot %" PRIu64 " KiB; clock %s%s\n", w, h, n, n * NI / 3, mode == MODE_INST ? "inst (one draw)" :
	       "draws (one draw per cube)", frames, inflight, phase ? ", phase timestamps" : "", slot / 2 >> 10, clock_s, skip1 ? "  CONTROL: skip1" : "");
	if (g_draw_regs >= 0)
		printf("[cfg] --draw-regs: draws 2..N write %s before DRAW_INDEX_2 (the first draw: the SDK's)\n",
		       g_draw_regs == 3 ? "VGT_PRIMITIVE_TYPE and VGT_GS_OUT_PRIM_TYPE" : g_draw_regs == 1 ? "VGT_PRIMITIVE_TYPE only" :
		       g_draw_regs == 2 ? "VGT_GS_OUT_PRIM_TYPE only" : "no primitive register");

	/* ---- check 1: the small grid per pixel, both modes ---- */
	rc = 3;
	for (unsigned k = 0; k < SMALL_POSES && !skip1; k++)
		for (unsigned m = 0; m < 2; m++) {
			const uint32_t clear = 0x3C5A0000u ^ ((2 * k + m) * 0x9E37u);
			memcpy(small.ubo.cpu, small_mvpf[k], sizeof small_mvpf[k]);
			int r = run_once(&ring, &G, &small, (enum mode)m, clear, UINT32_MAX);
			if (r) {
				rc = r;
				goto out;
			}
			uint64_t judged, wrong = judge_small(&G, px + (size_t)k * w * h, clear, &judged);
			printf("[%s] small grid pose %u, %s: %" PRIu64 " judged px, %" PRIu64 " wrong\n", wrong ? "ERROR" : "ok", k,
			       m == MODE_INST ? "one draw of 16" : "16 draws of one", judged, wrong);
			if (wrong)
				goto out;
		}

	/* ---- check 3: the large grid, the two modes equal ---- */
	const uint32_t bclear = 0x203040FFu;
	int r = run_once(&ring, &G, &big, MODE_INST, bclear, UINT32_MAX);
	if (r) {
		rc = r;
		goto out;
	}
	copy_image(&G, img);
	if ((r = run_once(&ring, &G, &big, MODE_DRAWS, bclear, skip1 ? n / 2 : UINT32_MAX))) {
		rc = r;
		goto out;
	}
	uint64_t differ = 0, cubes_px = 0;
	{
		const volatile uint32_t *ci = G.area.cpu;
		const unsigned row_dw = G.rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const uint32_t a = img[(size_t)y * w + x];
				differ += ci[(uint64_t)y * row_dw + x] != a;
				cubes_px += a != bclear;
			}
	}
	const uint64_t clear_px = (uint64_t)w * h - cubes_px;
	if (skip1) {
		rc = differ ? 0 : 3;
		printf("%s control skip1 (cube %u left out of the %u draws): the images differ in %" PRIu64 " px%s\n",
		       rc ? "[ERROR]" : "[ok]", n / 2, n, differ, rc ? ": the comparison MISSED it" : "");
		goto out;
	}
	printf("[%s] large grid: one draw of %u and %u draws of one give %s images (%" PRIu64 " px differ); %" PRIu64
	       " px show cubes, %" PRIu64 " the clear color\n", differ || !cubes_px || !clear_px ? "ERROR" : "ok", n, n,
	       differ ? "DIFFERENT" : "equal", differ, cubes_px, clear_px);
	if (differ || !cubes_px || !clear_px)
		goto out;

	/* ---- the measurement ---- */
	char dev[512];
	const bool have_tele = !tele_find_device(dev, sizeof dev) && tele_open(&tl, dev) > 0;
	if (cutoff && (!have_tele || tele_start(&tl, 100, TELE_CUTOFF_C, 36000))) {
		fprintf(stderr, "[error] the %d C cutoff needs the telemetry (or pass --no-cutoff)\n", TELE_CUTOFF_C);
		rc = 1;
		goto out;
	}
	if (!cutoff && have_tele && tele_start(&tl, 100, 0, 36000)) {
		rc = 1;
		goto out;
	}
	rc = 0;
	unsigned done = 0, dw = 0;
	for (unsigned f = 0; f < frames; f++) {
		if (cutoff && tele_tripped(&tl)) {
			printf("[tele] THERMAL CUTOFF: the edge reached %d C at frame %u\n", TELE_CUTOFF_C, f);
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
		if (!record(&fr.cb, &G, &big, mode, bclear, UINT32_MAX, ts.va + 32ull * f, phase) || ariel_ring_submit(&ring, &fr)) {
			fprintf(stderr, "[error] frame %u: recording or submit failed\n", f);
			rc = 1;
			break;
		}
		rows[f].cpu_submit_ns = tele_now_ns();
		dw = fr.cb.cdw;
		done = f + 1;
	}
	if (ariel_ring_drain(&ring, TIMEOUT_NS) && rc != 1) {
		fprintf(stderr, "[ERROR] the last frames did not finish (GPU hang?)\n");
		rc = 2;
	}
	tele_stop(&tl);
	const volatile uint64_t *tv = ts.cpu;
	unsigned ts_bad = 0;
	for (unsigned f = 0; f < done; f++) {
		const uint64_t t0 = tv[4 * f], t1 = tv[4 * f + 3];
		if (!t0 || !t1 || t0 >= t1) {
			if (ts_bad++ < 4)
				printf("[ERROR] frame %u: timestamps top %" PRIu64 " bottom %" PRIu64 "\n", f, t0, t1);
			continue;
		}
		rows[f].gpu_begin_ns = ariel_gpu_ticks_to_ns(&d, t0);
		rows[f].gpu_end_ns = ariel_gpu_ticks_to_ns(&d, t1);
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
	snprintf(name, sizeof name, "cubes %s %u", mode == MODE_INST ? "inst" : "draws", n);
	frame_print_summary(name, &sum, clock_s, tl.rows ? tele_max_edge_mC(&tl) : -1);
	/* The GPU period: bottom to bottom of consecutive frames. Top to bottom alone overstates a frame
	 * when the CP reaches frame k+1's top before frame k's bottom (the fence's RELEASE_MEM does not
	 * stall the CP): observed in run 20261106-113452-phase4-cubes, inst mode, ~290 of 299 frames. */
	uint64_t *per = calloc(done ? done : 1, sizeof *per);
	unsigned np = 0, overlap = 0;
	for (unsigned f = 1; per && f < done; f++) {
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		per[np++] = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		overlap += rows[f].gpu_begin_ns < rows[f - 1].gpu_end_ns;
	}
	const struct frame_stat ps = frame_stat_of(per, np);
	/* Spikes: a period >= 1.5 x the p50 counted as "idle" when the GPU sat idle before that frame's
	 * top for more than half the excess (top - previous bottom), else as "longer" (the frame itself);
	 * the classification run 20261106-114625-phase4-cubes-1000 was read with (93 of 94 idle). */
	unsigned sp_idle = 0, sp_long = 0;
	uint64_t idle_max = 0;
	for (unsigned f = 1; f < done; f++) {
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		const uint64_t p = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		const uint64_t idle = rows[f].gpu_begin_ns > rows[f - 1].gpu_end_ns ? rows[f].gpu_begin_ns - rows[f - 1].gpu_end_ns : 0;
		idle_max = idle > idle_max ? idle : idle_max;
		if (2 * p < 3 * ps.p50)
			continue;
		if (2 * idle > p - ps.p50)
			sp_idle++;
		else
			sp_long++;
	}
	free(per);
	printf("[gpu period] bottom to bottom p50 %.1f p99 %.1f max %.1f us over %u frame pairs; top before the previous "
	       "bottom in %u (top to bottom then overstates the frame)\n", ps.p50 / 1e3, ps.p99 / 1e3, ps.max / 1e3, np,
	       overlap);
	printf("[spikes] %u periods >= 1.5 x p50: %u with the GPU idle before the frame's top, %u a longer frame; idle "
	       "before a top at most %.1f us (%u in flight)\n", sp_idle + sp_long, sp_idle, sp_long, idle_max / 1e3, inflight);
	if (phase) {
		/* the phases, each p50 over the frames with all four timestamps in order */
		uint64_t *v[3];
		unsigned k = 0;
		for (unsigned j = 0; j < 3; j++)
			v[j] = calloc(done ? done : 1, sizeof *v[j]);
		for (unsigned f = 0; v[0] && v[1] && v[2] && f < done; f++) {
			const uint64_t a = tv[4 * f], b = tv[4 * f + 1], c2 = tv[4 * f + 2], e = tv[4 * f + 3];
			if (!a || !b || !c2 || !e || a > b || b > c2 || c2 > e)
				continue;
			v[0][k] = ariel_gpu_ticks_to_ns(&d, b - a);
			v[1][k] = ariel_gpu_ticks_to_ns(&d, c2 - b);
			v[2][k] = ariel_gpu_ticks_to_ns(&d, e - c2);
			k++;
		}
		const struct frame_stat f0 = frame_stat_of(v[0], k), f1 = frame_stat_of(v[1], k), f2 = frame_stat_of(v[2], k);
		printf("[phase] %u of %u frames in order: color fill (%" PRIu64 " bytes) p50 %.1f us = %.2f GB/s; depth clear "
		       "(%" PRIu64 " bytes) p50 %.1f us = %.2f GB/s; the rest (state, draws, to the bottom) p50 %.1f p99 %.1f us\n",
		       k, done, G.rt.size_bytes, f0.p50 / 1e3, f0.p50 ? (double)G.rt.size_bytes / f0.p50 : 0.0,
		       G.dt.size_bytes, f1.p50 / 1e3, f1.p50 ? (double)G.dt.size_bytes / f1.p50 : 0.0, f2.p50 / 1e3, f2.p99 / 1e3);
		for (unsigned j = 0; j < 3; j++)
			free(v[j]);
	}
	printf("[per cube] %u frames, IB %u dwords per frame; gpu period p50 %.1f ns per cube, cpu p50 %.1f ns per cube; "
	       "%u frames with bad timestamps\n", done, dw, (double)ps.p50 / n, (double)sum.cpu.p50 / n, ts_bad);
	printf("%s cubes: %u cubes, %s, %u of %u frames\n", rc ? "[ERROR]" : "[ok]", n,
	       mode == MODE_INST ? "one instanced draw" : "one draw per cube", done, frames);
out:
	tele_free(&tl);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(rows);
	free(px);
	free(img);
	free(grid);
	printf("[end] exit code %d\n", rc);
	return rc;
}
