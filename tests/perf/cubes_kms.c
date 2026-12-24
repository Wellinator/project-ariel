// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4's instanced cubes on screen: a load demonstration with honest numbers.
 *
 *   sudo cubes_kms [--instances N] [--mode inst|draws] [--seconds S] [--csv PATH]
 *                  [--control no-draw|skip1] [--vs FILE] [--ps FILE]
 *   cubes_kms --dry-run [--size WxH] [--instances N]     (CPU only: make check)
 *
 * The scene of tests/perf/cubes (cubes_scene.h, shared with tools/radv-compare/vkwork.c): N copies of tests/graphics'
 * textured cube on a ceil(sqrt N) grid, drawn into the scanout buffers themselves (two linear
 * XRGB8888 framebuffers as B8G8R8A8_UNORM color targets, as tests/graphics/cube_kms) with one D32 depth
 * target, the grid swinging SWING_DEG degrees either side of face-on around its vertical axis
 * (never edge-on: see SWING_DEG), flipped on vblank.
 *   inst   ONE draw of N instances (the default)
 *   draws  N draws of one instance (the draw-call cost made visible)
 *
 * What is judged (the scene is too large for a per-pixel reference: cubes.c, check 1):
 *   - before anything is drawn, on the CPU: every vertex of every cube inside the view volume at
 *     every POSE_CHECK_EVERY-th pose of the swing (cubes_scene.h big_fit(); the camera's radius
 *     bounds the grid at any yaw), and the grid at least MIN_EXTENT pixels wide and high on screen
 *     so the sample grid lands on it; the run refuses to start if a pose fails either;
 *   - frame 0 and the last frame: the pose drawn again in the OTHER mode into the other scanout
 *     buffer, and the two images equal bit for bit (cubes.c's check 3), each showing cubes and the
 *     clear color. Control skip1: the comparison's "draws" frame leaves out cube N/2, and both
 *     comparisons must see the difference;
 *   - every frame before its flip: a grid of samples (every SAMPLE_STEP-th pixel both ways) shows
 *     cubes and the clear color (a blank frame, or one the clear never reached, fails). Control
 *     no-draw: everything but the draws; every frame's samples must see no cube.
 * Plus, as tests/graphics/cube_kms: flips delivered, drmModeGetCrtc after the modeset, every 10 s and at
 * the end.
 *
 * The numbers: per frame, a TOP timestamp first in the IB and a BOTTOM one last (RADV's form,
 * cmdbuf.h), the CPU's begin and submit, and the flip's vblank time (the flip event); the summary
 * as tests/perf/frame_csv.h (frame flip to flip, GPU top to bottom, CPU record + submit, p50 / p99 /
 * max) and the per-frame CSV (--csv). One frame in flight, as cube_kms: the CPU waits for the
 * fence, samples the frame, then flips, so the frame time is the larger of the vblank period and
 * GPU + CPU. The clock is the board's automatic one: the numbers are seen, not judged. The 85 C
 * cutoff of tests/perf/telemetry.h stops the run (exit 7). Frames written by ARIEL_FRAME_DUMP
 * (tests/graphics/frame_dump.h) flip late and are named in the output.
 *
 * --dry-run: no device, no screen. The pose checks at every pose of the swing for N at the size
 * given (default 2560x1080, the board's mode), their control (the edge-on pose a whole turn
 * reaches must be refused as too thin), and the sample check against a clear-only
 * frame (must see no cube: the no-draw control's condition) and a frame with no clear pixel (must
 * be refused).
 *
 * Exit codes: 0 ok (or the control seen), 1 setup, 2 GPU fence timeout (hang), 3 pixels or images
 * wrong (or the control missed, or a CPU check failed), 4 scanout check failed or a frame's
 * timestamps wrong, 7 thermal cutoff, 9 a flip event never arrived.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "cubes_scene.h"
#include "frame_csv.h"
#include "../graphics/frame_dump.h"
#include "telemetry.h"

#define TIMEOUT_NS        3000000000ull
#define FLIP_TIMEOUT_MS   1000
#define NBUF              2u
#define MAX_N             32768u
#define MAX_FRAMES        100000u
#define DRAW_DW           15u                   /* room per draw in "draws" mode (cubes.c) */
#define FRAME_FIXED       (64u << 10)
#define ALIGN_UP(x, a)    (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))
/* The grid is a flat sheet (inst_grid_offset(): z = 0), so a whole turn shows it edge-on at yaw 90
 * and 270, a strip a few pixels wide that the sample grid misses (run 20261116-115324-phase4-kms:
 * 14 of 1201 frames, at poses 216..222 and 936..942). It swings instead: yaw = SWING_DEG sin(2 pi
 * k / POSES), face-on at frame 0, never edge-on. */
#define SWING_DEG         40.0
#define POSES             1440u                 /* the swing's period in frames (24 s at 60 Hz) */
#define POSE_CHECK_EVERY  4u
#define MIN_EXTENT        (3u * SAMPLE_STEP)    /* the grid's smallest width / height on screen, px */
#define SAMPLE_STEP       40u
#define CLEAR             0xFF07141Cu           /* B8G8R8A8: Ariel's abyss ground (DESIGN.md), alpha 1 */

enum mode { MODE_INST, MODE_DRAWS };

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static double pose_yaw(unsigned k) { return SWING_DEG * sin(2.0 * M_PI * (k % POSES) / POSES); }

static void yaw_mvp(double yaw, unsigned w, unsigned h, unsigned n, float mvpf[16])
{
	const struct big_cam cam = big_camera(n, (double)w / h);
	double mvp[16];
	big_mvp_yaw(mvp, (double)w / h, &cam, yaw);
	cube_mvp_floats(mvp, mvpf);
}

static void pose_mvp(unsigned k, unsigned w, unsigned h, unsigned n, float mvpf[16])
{
	yaw_mvp(pose_yaw(k), w, h, n, mvpf);
}

/* The grid's box (every cube's corners inside it) projected: its width and height on screen in
 * pixels, the smaller one returned. Every corner is in front of the camera (big_fit()). */
static double grid_extent(const float mvpf[16], unsigned n, unsigned w, unsigned h)
{
	unsigned cols = 1;
	while (cols * cols < n)
		cols++;
	const unsigned rows = (n + cols - 1) / cols;
	const double hx = (cols - 1) / 2.0 * INST_SPACING + CUBE_S, hy = (rows - 1) / 2.0 * INST_SPACING + CUBE_S, hz = CUBE_S;
	double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
	for (unsigned c = 0; c < 8; c++) {
		const double p[3] = { c & 1 ? hx : -hx, c & 2 ? hy : -hy, c & 4 ? hz : -hz };
		double q[4];
		for (unsigned r = 0; r < 4; r++)
			q[r] = mvpf[r] * p[0] + mvpf[4 + r] * p[1] + mvpf[8 + r] * p[2] + mvpf[12 + r];
		const double sx = q[0] / q[3] * (w / 2.0), sy = q[1] / q[3] * (h / 2.0);
		x0 = fmin(x0, sx), x1 = fmax(x1, sx), y0 = fmin(y0, sy), y1 = fmax(y1, sy);
	}
	return fmin(x1 - x0, y1 - y0);
}

/* At every POSE_CHECK_EVERY-th pose: every vertex inside the view volume, and the grid at least
 * MIN_EXTENT pixels wide and high on screen, so the sample grid lands on it; 0 or 3 */
static int check_turn(unsigned n, unsigned w, unsigned h, const struct vtx *v, const struct inst4 *e)
{
	double worst = INFINITY, small = INFINITY, wmin, wmax;
	unsigned at = 0, at_small = 0;
	for (unsigned k = 0; k < POSES; k += POSE_CHECK_EVERY) {
		float mvpf[16];
		pose_mvp(k, w, h, n, mvpf);
		const double m = big_fit(mvpf, v, e, n, &wmin, &wmax), x = grid_extent(mvpf, n, w, h);
		if (m < worst)
			worst = m, at = k;
		if (x < small)
			small = x, at_small = k;
	}
	const bool ok = worst > 0 && small >= MIN_EXTENT;
	printf("[%s] the swing (yaw +-%.0f degrees): %u cubes at %ux%u, %u poses checked (every %u-th of %u), smallest "
	       "view-volume margin %.4f of w at pose %u, the grid at least %.0f px on screen at pose %u (>= %u)%s\n",
	       ok ? "ok" : "ERROR", SWING_DEG, n, w, h, POSES / POSE_CHECK_EVERY, POSE_CHECK_EVERY, POSES, worst, at, small,
	       at_small, MIN_EXTENT, worst <= 0 ? ": a cube is clipped or off screen" : small < MIN_EXTENT ?
	       ": the grid too thin for the sample check" : "");
	return ok ? 0 : 3;
}

/* the sample grid: how many samples show a cube (not the clear color) and how many the clear */
static void sample(const volatile uint8_t *px, unsigned w, unsigned h, unsigned pitch, unsigned *cube, unsigned *clear)
{
	*cube = *clear = 0;
	for (unsigned y = SAMPLE_STEP / 2; y < h; y += SAMPLE_STEP)
		for (unsigned x = SAMPLE_STEP / 2; x < w; x += SAMPLE_STEP) {
			const uint32_t v = *(const volatile uint32_t *)(px + (uint64_t)y * pitch + (uint64_t)x * 4u);
			if (v == CLEAR)
				(*clear)++;
			else
				(*cube)++;
		}
}

static int dry_run(unsigned w, unsigned h, unsigned n)
{
	struct vtx cv[NV];
	uint32_t cidx[NI];
	build_cube(cv, cidx);
	struct inst4 *grid = malloc((size_t)n * sizeof *grid);
	uint32_t *fb = malloc((size_t)w * h * 4);
	if (!grid || !fb) {
		free(grid);
		free(fb);
		return 1;
	}
	fill_grid(grid, n);
	int rc = check_turn(n, w, h, cv, grid);
	{       /* control: the edge-on pose a whole turn reaches (yaw 90) is refused by the extent check */
		float mvpf[16];
		yaw_mvp(90.0, w, h, n, mvpf);
		const double x = grid_extent(mvpf, n, w, h);
		printf("[%s] control: the grid edge-on (yaw 90) is %.0f px on screen, %s\n", x < MIN_EXTENT ? "ok" : "ERROR", x,
		       x < MIN_EXTENT ? "refused" : "NOT refused");
		rc = rc ? rc : x < MIN_EXTENT ? 0 : 3;
	}
	unsigned cube, clear;
	for (size_t i = 0; i < (size_t)w * h; i++)
		fb[i] = CLEAR;
	sample((const volatile uint8_t *)fb, w, h, w * 4, &cube, &clear);
	const bool blank_seen = !cube && clear;         /* what no-draw must give, and what a draw must not */
	for (size_t i = 0; i < (size_t)w * h; i++)
		fb[i] = 0xFF808080u;
	sample((const volatile uint8_t *)fb, w, h, w * 4, &cube, &clear);
	const bool full_seen = cube && !clear;          /* refused as "the clear never reached" */
	printf("[%s] sample check (%u x %u samples): a clear-only frame reads as no cube: %s; a frame with no clear "
	       "pixel reads as no clear: %s\n", blank_seen && full_seen ? "ok" : "ERROR", (w + SAMPLE_STEP / 2) / SAMPLE_STEP,
	       (h + SAMPLE_STEP / 2) / SAMPLE_STEP, blank_seen ? "yes" : "NO", full_seen ? "yes" : "NO");
	rc = rc ? rc : blank_seen && full_seen ? 0 : 3;
	free(grid);
	free(fb);
	printf("%s dry run %ux%u, %u cubes\n[end] exit code %d\n", rc ? "[ERROR]" : "[ok]", w, h, n, rc);
	return rc;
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

struct gpu {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_ps_inputs in;
	struct ariel_color_target rt[NBUF];
	struct ariel_depth_target dt;
	struct ariel_alloc ibuf, inst, ubo, vbt, vst, pst;
	unsigned w, h, n;
};

/* The frame's IB into scanout buffer b: the clear, the depth clear, the state, the cubes (mode m;
 * skip < n leaves that cube out of "draws", the control), between a TOP and a BOTTOM timestamp
 * (ts_va 0: none). */
static bool record(struct ariel_cmdbuf *cb, const struct gpu *G, const struct ariel_scanout *fb, unsigned b,
		   enum mode m, bool draw, unsigned skip, uint64_t ts_va)
{
	bool ok = true;
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_fill(cb, fb->mem.va, G->rt[b].size_bytes, CLEAR, true);
	ok &= ariel_cmd_clear_depth_target(cb, &G->dt, 1.0f);
	ok &= ariel_cmd_gfx_default_state(cb, &G->g);
	ok &= ariel_cmd_set_color_target(cb, 0, &G->rt[b]);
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
	const uint64_t vsa[2] = { G->vbt.va, G->vst.va }, psa = G->pst.va;
	ok &= ariel_cmd_set_vs_args(cb, &G->vs, vsa, sizeof vsa);
	ok &= ariel_cmd_set_vertex_offset(cb, &G->vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, &G->ps, &psa, sizeof psa);
	ok &= ariel_cmd_set_index_size(cb, 16);
	if (draw && m == MODE_INST) {
		ok &= ariel_cmd_set_start_instance(cb, &G->vs, 0);
		ok &= ariel_cmd_set_num_instances(cb, G->n);
		ok &= ariel_cmd_draw_index(cb, NI, G->ibuf.va);
	} else if (draw) {
		ok &= ariel_cmd_set_num_instances(cb, 1);
		for (unsigned i = 0; i < G->n && ok; i++) {
			if (i == skip)
				continue;
			ok &= ariel_cmd_set_start_instance(cb, &G->vs, i);
			ok &= ariel_cmd_draw_index(cb, NI, G->ibuf.va);
		}
	}
	if (ts_va)
		ok &= ariel_cmd_write_timestamp(cb, ts_va + 8, ARIEL_TS_BOTTOM_OF_PIPE);
	return ok && !cb->overflow;
}

/* one frame recorded, submitted and waited for; 0, 1 (recording) or 2 (hang) */
static int render(struct ariel_ring *ring, const struct gpu *G, const struct ariel_scanout *fb, unsigned b,
		  const float mvpf[16], enum mode m, bool draw, unsigned skip, uint64_t ts_va, struct frame_row *row)
{
	memcpy(G->ubo.cpu, mvpf, 64);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM write before the submit */
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	if (row)
		row->cpu_begin_ns = tele_now_ns();
	if (!record(&fr.cb, G, fb, b, m, draw, skip, ts_va)) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (row)
		row->cpu_submit_ns = tele_now_ns();
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] frame fence did not signal (GPU hang?)\n");
		return 2;
	}
	return 0;
}

/* The comparison of frame 0 and of the last frame: the pose in the other mode into buffer 'other',
 * against buffer 'shown'. Returns 0 and the counts, or the render's error. */
static int compare_modes(struct ariel_ring *ring, const struct gpu *G, const struct ariel_display *ds, unsigned shown,
			 unsigned other, const float mvpf[16], enum mode m, unsigned skip, uint32_t *a, uint32_t *bimg,
			 uint64_t *differ, uint64_t *cube_px, uint64_t *clear_px)
{
	const enum mode om = m == MODE_INST ? MODE_DRAWS : MODE_INST;
	int r = render(ring, G, &ds->fb[other], other, mvpf, om, true, om == MODE_DRAWS ? skip : UINT32_MAX, 0, NULL);
	if (r)
		return r;
	const unsigned row_dw = G->rt[0].pitch_bytes / 4;
	memcpy(a, ds->fb[shown].mem.cpu, G->rt[shown].size_bytes);
	memcpy(bimg, ds->fb[other].mem.cpu, G->rt[other].size_bytes);
	*differ = *cube_px = *clear_px = 0;
	for (unsigned y = 0; y < G->h; y++)
		for (unsigned x = 0; x < G->w; x++) {
			const uint32_t v = a[(uint64_t)y * row_dw + x];
			*differ += v != bimg[(uint64_t)y * row_dw + x];
			*cube_px += v != CLEAR;
		}
	*clear_px = (uint64_t)G->w * G->h - *cube_px;
	return 0;
}

static void on_flip(void *arg, const struct ariel_flip_event *ev)
{
	struct frame_row *rows = arg;
	if (ev->user < MAX_FRAMES)
		rows[ev->user].flip_ns = ev->vblank_ns;
}

int main(int argc, char **argv)
{
	double seconds = 30;
	unsigned n = 16384, dry_w = 2560, dry_h = 1080;
	bool bad = false, dry = false, no_draw = false, skip1 = false;
	enum mode mode = MODE_INST;
	const char *csv = NULL;
	const char *vs_path = "tests/perf/cube_inst_vs.asb", *ps_path = "tests/perf/tri_tex_fs.asb";   /* tests/perf/Makefile INSTB */
	static const struct option lo[] = {
		{ "instances", required_argument, 0, 'n' }, { "mode", required_argument, 0, 'm' },
		{ "seconds", required_argument, 0, 's' }, { "csv", required_argument, 0, 'o' },
		{ "control", required_argument, 0, 'C' }, { "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'p' }, { "dry-run", no_argument, 0, 'd' },
		{ "size", required_argument, 0, 'z' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'n': n = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'm':
			mode = !strcmp(optarg, "draws") ? MODE_DRAWS : MODE_INST;
			bad |= strcmp(optarg, "draws") && strcmp(optarg, "inst");
			break;
		case 's': seconds = atof(optarg); break;
		case 'o': csv = optarg; break;
		case 'C':
			no_draw = !strcmp(optarg, "no-draw");
			skip1 = !strcmp(optarg, "skip1");
			bad |= !no_draw && !skip1;
			break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		case 'd': dry = true; break;
		case 'z': bad |= sscanf(optarg, "%ux%u", &dry_w, &dry_h) != 2; break;
		default: bad = true; break;
		}
	}
	bad |= n < 2 || n > MAX_N || !(seconds > 0) || seconds > 600 || dry_w < 64 || dry_h < 64 || dry_w > 8192 ||
	       dry_h > 8192;
	if (bad) {
		printf("usage: %s [--instances 2..%u] [--mode inst|draws] [--seconds (0, 600]] [--csv PATH] "
		       "[--control no-draw|skip1] [--vs FILE] [--ps FILE]\n"
		       "       %s --dry-run [--size WxH (64..8192)] [--instances 2..%u]\n", argv[0], MAX_N, argv[0], MAX_N);
		return 1;
	}
	if (dry)
		return dry_run(dry_w, dry_h, n);
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	struct tele tl = { 0 };
	amdgpu_bo_list_handle list = NULL;
	static struct gpu G;
	struct frame_row *rows = calloc(MAX_FRAMES, sizeof *rows);
	struct inst4 *grid = malloc((size_t)n * sizeof *grid);
	uint32_t *ia = NULL, *ib = NULL;
	char err[256] = "";
	struct vtx cv[NV];
	uint32_t cidx[NI];
	if (!rows || !grid)
		return 1;
	build_cube(cv, cidx);
	fill_grid(grid, n);

	if (ariel_device_open(&d, NULL, false))         /* primary node: KMS needs DRM master */
		return 1;
	ariel_device_print(&d);
	if (ariel_display_open(&ds, &d))
		goto out;
	const unsigned w = ds.width, h = ds.height;
	G.w = w, G.h = h, G.n = n;
	if (check_turn(n, w, h, cv, grid)) {
		rc = 3;
		goto out;
	}
	if (ariel_gfx_device_init(&G.g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	uint64_t zsize;
	uint32_t zalign;
	const unsigned max_frames = (unsigned)fmin(MAX_FRAMES, seconds * 240.0 + 16);
	const uint64_t slot = 2 * ALIGN_UP((uint64_t)DRAW_DW * 4 * n + FRAME_FIXED, 1u << 16);
	if (ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, w, h, &zsize, &zalign) ||
	    ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, zsize + (uint64_t)n * sizeof(struct inst4) + (8 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, slot + (1 << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, (uint64_t)max_frames * 16 + (2 << 20), true))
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
		fprintf(stderr, "[error] blobs: expected cube_inst_vs and tri_tex_fs (as tests/perf/cubes)\n");
		goto out;
	}
	ariel_ps_inputs_init(&G.in, &G.vs, &G.ps);

	/* ---- memory ---- */
	struct ariel_alloc zm, vbuf, texm, ts;
	struct ariel_image_desc tex_d;
	struct ariel_image_info ti = { .va = 1u << 16, .width = TEX_W, .height = TEX_H, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ti, err, sizeof err) || !ariel_heap_alloc(&vram, zsize, zalign, &zm) ||
	    !ariel_heap_alloc(&vram, NV * sizeof(struct vtx), 256, &vbuf) || !ariel_heap_alloc(&vram, NI * 2, 256, &G.ibuf) ||
	    !ariel_heap_alloc(&vram, (uint64_t)n * sizeof(struct inst4), 256, &G.inst) ||
	    !ariel_heap_alloc(&vram, 256, 256, &G.ubo) || !ariel_heap_alloc(&vram, tex_d.size_bytes, 1u << 16, &texm) ||
	    !ariel_heap_alloc(&tables, 16u * G.vs.vi.num_bindings, 256, &G.vbt) ||
	    !ariel_heap_alloc(&tables, vr->table_bytes, 256, &G.vst) || !ariel_heap_alloc(&tables, pr->table_bytes, 256, &G.pst) ||
	    !ariel_heap_alloc(&readback, (uint64_t)max_frames * 16, 256, &ts))
		goto out;
	struct ariel_depth_target_desc zd = { .va = zm.va, .width = w, .height = h, .format = ARIEL_DEPTH_D32_FLOAT,
					      .clear_depth = 1.0f };
	ti.va = texm.va;
	if (ariel_depth_target_init(&G.dt, &zd, err, sizeof err) || ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] depth target / texture: %s\n", err);
		goto out;
	}
	memcpy(vbuf.cpu, cv, sizeof cv);
	memcpy(G.inst.cpu, grid, (size_t)n * sizeof *grid);
	uint16_t *ip = G.ibuf.cpu;
	for (unsigned i = 0; i < NI; i++)
		ip[i] = (uint16_t)cidx[i];
	volatile uint32_t *tp = texm.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < tex_d.pitch_bytes / 4; x++)
			tp[y * (tex_d.pitch_bytes / 4) + x] = x < TEX_W ? k_col[x / 4][((x % 4) + y) & 1] : 0;
	struct ariel_buffer_desc vbd, nbd, ubd;
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE };
	if (ariel_desc_vertex_buffer(&vbd, vbuf.va, sizeof(struct vtx), NV) ||
	    ariel_desc_vertex_buffer(&nbd, G.inst.va, sizeof(struct inst4), n) || ariel_desc_buffer(&ubd, G.ubo.va, 64) ||
	    ariel_desc_sampler(&smp, &si, err, sizeof err) || ariel_vertex_table_put(G.vbt.cpu, &G.vs, 0, &vbd) ||
	    ariel_vertex_table_put(G.vbt.cpu, &G.vs, 1, &nbd) || ariel_table_put_buffer(G.vst.cpu, vr, 2, 0, &ubd) ||
	    ariel_table_put_image(G.pst.cpu, pr, 0, 0, &tex_d) || ariel_table_put_sampler(G.pst.cpu, pr, 1, 0, &smp)) {
		fprintf(stderr, "[error] descriptors / tables: %s\n", err[0] ? err : "a table write refused");
		goto out;
	}
	if (ariel_display_buffers(&ds, NBUF, NULL) || ariel_display_bo_list(&ds, NULL, 0, &list))
		goto out;
	for (unsigned b = 0; b < NBUF; b++) {
		struct ariel_color_target_desc rd = { .va = ds.fb[b].mem.va, .width = w, .height = h,
						      .format = ARIEL_COLOR_B8G8R8A8_UNORM };
		if (ariel_color_target_init(&G.rt[b], &rd, err, sizeof err) || G.rt[b].pitch_bytes != ds.fb[b].pitch ||
		    G.rt[b].size_bytes > ds.fb[b].mem.size) {
			fprintf(stderr, "[error] scanout buffer %u as a color target: %s\n", b, err[0] ? err : "pitch / size");
			goto out;
		}
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, slot, list))
		goto out;
	ia = malloc(G.rt[0].size_bytes);
	ib = malloc(G.rt[0].size_bytes);
	if (!ia || !ib)
		goto out;
	ds.on_flip = on_flip;
	ds.on_flip_arg = rows;
	struct frame_dump fdump;        /* ARIEL_FRAME_DUMP: frames written for a picture of the run */
	if (frame_dump_setup(&fdump, "cubes"))
		goto out;
	printf("[cfg] %ux%u @ %.3f Hz, %u scanout buffers B8G8R8A8 + D32; %u cubes (%u triangles), %s, swinging +-%.0f "
	       "degrees every %u frames, %.0f s, one frame in flight; clock auto (not locked: the numbers are seen, not "
	       "judged)%s\n", w, h, ds.refresh_hz, NBUF, n, n * NI / 3, mode == MODE_INST ? "one instanced draw" :
	       "one draw per cube", SWING_DEG, POSES, seconds, no_draw ? "  CONTROL: no draw" : skip1 ? "  CONTROL: skip1" : "");

	/* the 85 C cutoff (tests/perf/telemetry.h, as cubes): no telemetry, no run */
	char tdev[512];
	if (tele_find_device(tdev, sizeof tdev) || tele_open(&tl, tdev) <= 0 || tele_start(&tl, 100, TELE_CUTOFF_C, 36000)) {
		fprintf(stderr, "[error] the %d C cutoff needs the telemetry\n", TELE_CUTOFF_C);
		goto out;
	}

	/* ---- frame 0: drawn, compared with the other mode, shown with a modeset ---- */
	const unsigned skip = skip1 ? n / 2 : UINT32_MAX;
	float mvpf[16];
	pose_mvp(0, w, h, n, mvpf);
	int r = render(&ring, &G, &ds.fb[0], 0, mvpf, mode, !no_draw, UINT32_MAX, 0, NULL);
	uint64_t d0 = 0, c0 = 0, k0 = 0, d1 = 0, c1 = 0, k1 = 0;
	if (!r && !no_draw)
		r = compare_modes(&ring, &G, &ds, 0, 1, mvpf, mode, skip, ia, ib, &d0, &c0, &k0);
	if (r) {
		rc = r;
		goto out;
	}
	if (!no_draw)
		printf("[cubes] frame 0: %s against %s, %" PRIu64 " px differ; %" PRIu64 " px show cubes, %" PRIu64
		       " the clear color\n", mode == MODE_INST ? "one draw" : "N draws", mode == MODE_INST ? "N draws" : "one draw",
		       d0, c0, k0);
	if (ariel_display_modeset(&ds, 0))
		goto out;
	if (!ariel_display_check_scanout(&ds, "after modeset")) {
		rc = 4;
		goto out;
	}
	fflush(stdout);

	/* ---- the swing ---- */
	unsigned frames = 1, bad_frames = 0, scan_fail = 0, last_b = 0, dumped = 0;
	uint64_t t_start = ariel_now_ns(), next_check = t_start + 10000000000ull;
	const uint64_t t_end = t_start + (uint64_t)(seconds * 1e9), flips0 = ds.flips_completed;
	while (!g_stop && ariel_now_ns() < t_end && frames < max_frames) {
		if (tele_tripped(&tl)) {
			printf("[tele] THERMAL CUTOFF: the edge reached %d C at frame %u\n", TELE_CUTOFF_C, frames);
			rc = TELE_EXIT_THERMAL;
			goto out;
		}
		int b = ariel_display_acquire(&ds, FLIP_TIMEOUT_MS);
		if (b < 0) {
			rc = 9;
			goto out;
		}
		pose_mvp(frames, w, h, n, mvpf);
		rows[frames].frame = frames;
		r = render(&ring, &G, &ds.fb[b], (unsigned)b, mvpf, mode, !no_draw, UINT32_MAX, ts.va + 16ull * frames,
			   &rows[frames]);
		if (r) {
			rc = r;
			goto out;
		}
		unsigned scube, sclear;
		sample(ds.fb[b].mem.cpu, w, h, G.rt[b].pitch_bytes, &scube, &sclear);
		const bool wrong = no_draw ? scube != 0 : !scube || !sclear;
		if (wrong && !bad_frames++)
			printf("[ERROR] frame %u: %u samples show a cube, %u the clear color\n", frames, scube, sclear);
		const uint64_t ms = (ariel_now_ns() - t_start) / 1000000u;
		if (frame_dump_due(&fdump, ms)) {     /* the frame just checked, before its flip (it flips late) */
			frame_dump_write(&fdump, ds.fb[b].mem.cpu, w, h, G.rt[b].pitch_bytes, ms);
			printf("[dump] frame %u written: its flip is late, its frame time not a measurement\n", frames);
			dumped++;
		}
		if (ariel_display_flip(&ds, (unsigned)b, frames, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
		last_b = (unsigned)b;
		frames++;
		if (ariel_now_ns() >= next_check) {
			next_check += 10000000000ull;
			scan_fail += !ariel_display_check_scanout(&ds, "periodic");
		}
	}
	while (ds.queued >= 0)
		if (ariel_display_dispatch(&ds, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
	scan_fail += !ariel_display_check_scanout(&ds, "end");
	tele_stop(&tl);
	const double wall = (ariel_now_ns() - t_start) / 1e9;
	const uint64_t flips = ds.flips_completed - flips0;

	/* ---- the last frame (on screen): compared with the other mode in the other buffer ---- */
	if (!no_draw) {
		pose_mvp(frames - 1, w, h, n, mvpf);
		r = compare_modes(&ring, &G, &ds, last_b, 1 - last_b, mvpf, mode, skip, ia, ib, &d1, &c1, &k1);
		if (r) {
			rc = r;
			goto out;
		}
		printf("[cubes] last frame (%u): %" PRIu64 " px differ from the other mode; %" PRIu64 " px show cubes, %" PRIu64
		       " the clear color\n", frames - 1, d1, c1, k1);
	}

	/* ---- the numbers ---- */
	const volatile uint64_t *tv = ts.cpu;
	unsigned ts_bad = 0;
	for (unsigned f = 1; f < frames; f++) {
		const uint64_t t0 = tv[2 * f], t1 = tv[2 * f + 1];
		if (!t0 || !t1 || t0 >= t1) {
			if (ts_bad++ < 4)
				printf("[ERROR] frame %u: timestamps top %" PRIu64 " bottom %" PRIu64 "\n", f, t0, t1);
			continue;
		}
		rows[f].gpu_begin_ns = ariel_gpu_ticks_to_ns(&d, t0);
		rows[f].gpu_end_ns = ariel_gpu_ticks_to_ns(&d, t1);
	}
	struct frame_summary sum;
	if (frame_summarize(rows + 1, frames - 1, &sum)) {
		rc = 1;
		goto out;
	}
	if (csv && frame_csv_write(csv, rows + 1, frames - 1))
		printf("[warn] could not write %s\n", csv);
	char name[96];
	snprintf(name, sizeof name, "cubes_kms %s %u", mode == MODE_INST ? "inst" : "draws", n);
	frame_print_summary(name, &sum, "auto (not locked: not judged)", tl.rows ? tele_max_edge_mC(&tl) : -1);
	printf("[flip] %u frames drawn, %" PRIu64 " flips delivered in %.2f s (%.1f per second; the mode allows %.1f); "
	       "%u frames dumped (late by design); sample check wrong on %u of %u frames; scanout check failures: %u\n",
	       frames, flips, wall, wall > 0 ? flips / wall : 0.0, ds.refresh_hz, dumped, bad_frames, frames - 1, scan_fail);

	/* ---- the verdict ---- */
	if (no_draw) {
		const bool seen = bad_frames == 0 && frames > 1;
		printf("%s control (no draw): no cube in any frame's samples: %s\n", seen ? "[ok]" : "[ERROR]", seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (skip1) {
		const bool seen = d0 && d1;
		printf("%s control skip1 (cube %u left out of the comparison's draws): frame 0 differs in %" PRIu64
		       " px, the last frame in %" PRIu64 " px%s\n", seen ? "[ok]" : "[ERROR]", n / 2, d0, d1,
		       seen ? "" : ": the comparison MISSED it");
		rc = seen ? 0 : 3;
	} else if (d0 || d1 || !c0 || !k0 || !c1 || !k1 || bad_frames) {
		fprintf(stderr, "[ERROR] images wrong (frame 0: %" PRIu64 " px differ, last: %" PRIu64 "; %u frames with a "
			"wrong sample check)\n", d0, d1, bad_frames);
		rc = 3;
	} else {
		printf("[ok] %u cubes on screen: frame 0 and the last frame equal to the other mode bit for bit, the sample "
		       "check right on all %u frames before their flip\n", n, frames - 1);
		rc = 0;
	}
	if (!rc && (scan_fail || ts_bad))
		rc = 4;

out:
	tele_free(&tl);
	if (ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	free(ia);
	free(ib);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(rows);
	free(grid);
	printf("[end] exit code %d\n", rc);
	return rc;
}
