// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 1, part 4: the triangle on screen.
 *
 *   sudo tri_kms [--seconds S] [--control no-draw] [--vs tri_vs.asb] [--ps tri_fs.asb]
 *
 * The draw of part 3 (tri_test), now into the scanout buffers themselves: two linear XRGB8888
 * framebuffers (display.h, own BOs + a persistent BO list, the path tests/core/flip_test proved),
 * each one an ariel_color_target in B8G8R8A8_UNORM (the same bytes: B, G, R, X/A; the target's
 * pitch rule and the scanout's give the same pitch, checked). The PS5 model: the game renders
 * into a registered display buffer and asks for a flip at the next vblank (VideoOut).
 *
 * Every frame (for --seconds):
 *   1. a buffer that is neither on screen nor queued (ariel_display_acquire());
 *   2. GPU: CP DMA clears it to dark gray, then the triangle exactly as tri_test draws it, with
 *      the triangle moved horizontally (a slow back-and-forth slide, 4 px per frame), yellow;
 *   3. CPU: waits for the frame's fence, spot-checks 26 pixels (a 5x5 grid and the triangle's
 *      centroid) against the CPU reference (tri_ref.h; samples in the edge band are skipped);
 *   4. flip at the next vblank.
 * Frame 0 is drawn the same way, fully checked (every pixel, as tri_test) and shown with a
 * modeset; the last frame is fully checked again after its flip.
 *
 * Objective results (nobody has to watch): the full checks, the per-frame spot checks, flips
 * delivered, drmModeGetCrtc (one of our framebuffers on the CRTC: after the modeset, every 10 s,
 * at the end). Missed vblanks are reported, not judged: this test is about what is drawn.
 *
 * --control no-draw: everything but DRAW_INDEX_AUTO; passes (exit 0) only if every frame's spot
 * check and the full check of frame 0 see the missing triangle.
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 GPU fence timeout (hang), 3 pixels wrong (or
 * the control not detected), 4 scanout check failed, 9 a flip event never arrived.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "frame_dump.h"
#include "tri_ref.h"

#define TIMEOUT_NS      3000000000ull
#define FLIP_TIMEOUT_MS 1000
#define NBUF            2u
#define SLOT_BYTES      (64u << 10)
#define SLIDE_STEP      4               /* px per frame */
#define SLIDE_RANGE     600             /* the triangle moves within +-SLIDE_RANGE px */
#define CLEAR           0xFF202020u     /* B8G8R8A8: dark gray, alpha 1 */

/* The triangle of tri_test, in clip space; yellow (components 0 / 1: exact in UNORM8). */
static const float k_tri[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
static const float k_yellow[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
#define YELLOW          0xFFFFFF00u     /* B8G8R8A8 dword of k_yellow: B 0x00, G 0xFF, R 0xFF, A 0xFF */

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static int slide(unsigned k)
{
	int p = (int)((k * SLIDE_STEP) % (4 * SLIDE_RANGE));
	return p < 2 * SLIDE_RANGE ? p - SLIDE_RANGE : 3 * SLIDE_RANGE - p;
}

static void clip_at(float clip[6], int dx, unsigned w)
{
	for (unsigned i = 0; i < 3; i++) {
		clip[2 * i] = k_tri[2 * i] + (float)dx / (0.5f * (float)w);
		clip[2 * i + 1] = k_tri[2 * i + 1];
	}
}

struct full {
	uint64_t in, in_bad, out, out_bad, edge, edge_other;
};

/* Every pixel against the reference; the buffer is copied out of VRAM first (WC reads). */
static void full_check(struct full *s, const uint32_t *img, unsigned w, unsigned h, unsigned pitch,
		       const struct tri_ref *t)
{
	memset(s, 0, sizeof *s);
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			uint32_t v = img[(uint64_t)y * (pitch / 4) + x];
			switch (tri_ref_classify(t, x + 0.5, y + 0.5)) {
			case TRI_IN: s->in++; s->in_bad += v != YELLOW; break;
			case TRI_OUT: s->out++; s->out_bad += v != CLEAR; break;
			default: s->edge++; s->edge_other += v != YELLOW && v != CLEAR; break;
			}
		}
}

/* 26 samples; returns the number wrong (samples in the edge band are skipped). */
static unsigned spot_check(const volatile uint8_t *px, unsigned w, unsigned h, unsigned pitch,
			   const struct tri_ref *t, unsigned *first_x, unsigned *first_y, uint32_t *got)
{
	unsigned bad = 0;
	for (unsigned s = 0; s < 26; s++) {
		unsigned x, y;
		if (s < 25) {
			x = (w - 1) * (s % 5) / 4;
			y = (h - 1) * (s / 5) / 4;
		} else {
			x = (unsigned)((t->x[0] + t->x[1] + t->x[2]) / 3);
			y = (unsigned)((t->y[0] + t->y[1] + t->y[2]) / 3);
		}
		int cls = tri_ref_classify(t, x + 0.5, y + 0.5);
		if (cls == TRI_EDGE)
			continue;
		uint32_t v = *(const volatile uint32_t *)(px + (uint64_t)y * pitch + x * 4u);
		if (v != (cls == TRI_IN ? YELLOW : CLEAR) && !bad++) {
			*first_x = x;
			*first_y = y;
			*got = v;
		}
	}
	return bad;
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

struct gfx {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt[NBUF];
};

/* One frame into buffer b: clear, triangle at dx, fence. 0 ok, 1 setup, 2 hang. */
static int render(struct ariel_ring *ring, const struct gfx *gx, const struct ariel_scanout *fb, unsigned b,
		  int dx, bool draw, unsigned w, unsigned h)
{
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	float clip[6];
	clip_at(clip, dx, w);
	const struct ariel_color_target *rt = &gx->rt[b];
	bool ok = ariel_cmd_fill(&fr.cb, fb->mem.va, rt->size_bytes, CLEAR, true);
	ok &= ariel_cmd_gfx_default_state(&fr.cb, &gx->g);
	ok &= ariel_cmd_set_color_target(&fr.cb, 0, rt);
	ok &= ariel_cmd_set_vs(&fr.cb, &gx->vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, &gx->vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
	}
	ok &= ariel_cmd_set_ps(&fr.cb, &gx->ps);
	ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
	ok &= ariel_cmd_set_vs_args(&fr.cb, &gx->vs, clip, 24);
	ok &= ariel_cmd_set_vertex_offset(&fr.cb, &gx->vs, 0);  /* the base vertex (step 5) */
	ok &= ariel_cmd_set_ps_args(&fr.cb, &gx->ps, k_yellow, 16);
	if (draw)
		ok &= ariel_cmd_draw_auto(&fr.cb, 3);
	if (!ok) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] frame fence did not signal (GPU hang?)\n");
		return 2;
	}
	return 0;
}

int main(int argc, char **argv)
{
	double seconds = 20;
	bool no_draw = false, bad_args = false;
	const char *vs_path = "tests/graphics/tri_vs.asb", *ps_path = "tests/graphics/tri_fs.asb";
	static const struct option lo[] = {
		{ "seconds", required_argument, 0, 's' },
		{ "control", required_argument, 0, 'c' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': seconds = atof(optarg); break;
		case 'c':
			no_draw = !strcmp(optarg, "no-draw");
			bad_args |= !no_draw;
			break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		default: bad_args = true; break;
		}
	}
	if (bad_args || seconds <= 0 || seconds > 600) {
		printf("usage: %s [--seconds (0, 600]] [--control no-draw] [--vs FILE] [--ps FILE]\n", argv[0]);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	amdgpu_bo_list_handle list = NULL;
	static struct gfx gx;
	uint32_t *img = NULL;
	char err[256] = "";

	/* Primary node: KMS needs DRM master (the runner stops the graphical session). */
	if (ariel_device_open(&d, NULL, false))
		return 1;
	ariel_device_print(&d);
	if (ariel_display_open(&ds, &d))
		goto out;
	unsigned w = ds.width, h = ds.height;
	if (ariel_gfx_device_init(&gx.g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob);
	size_t ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size)
		goto out;
	if (ariel_vs_load_blob(&gx.vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&gx.ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	if (ariel_display_buffers(&ds, NBUF, NULL) || ariel_display_bo_list(&ds, NULL, 0, &list))
		goto out;
	/* each scanout buffer is a color target: same bytes, same pitch rule */
	for (unsigned b = 0; b < NBUF; b++) {
		struct ariel_color_target_desc rd = { .va = ds.fb[b].mem.va, .width = w, .height = h,
						      .format = ARIEL_COLOR_B8G8R8A8_UNORM };
		if (ariel_color_target_init(&gx.rt[b], &rd, err, sizeof err)) {
			fprintf(stderr, "[error] scanout buffer %u as a color target: %s\n", b, err);
			goto out;
		}
		if (gx.rt[b].pitch_bytes != ds.fb[b].pitch || gx.rt[b].size_bytes > ds.fb[b].mem.size) {
			fprintf(stderr, "[error] scanout buffer %u: pitch %u / %" PRIu64 " B, color target pitch %u / %"
				PRIu64 " B\n", b, ds.fb[b].pitch, ds.fb[b].mem.size, gx.rt[b].pitch_bytes,
				gx.rt[b].size_bytes);
			goto out;
		}
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, list))
		goto out;
	img = malloc(gx.rt[0].size_bytes);
	if (!img)
		goto out;
	printf("[cfg] %ux%u @ %.3f Hz, %u scanout buffers XRGB8888 = B8G8R8A8_UNORM color targets, pitch %u B; "
	       "triangle sliding +-%d px, %d px per frame, %.0f s%s\n", w, h, ds.refresh_hz, NBUF,
	       gx.rt[0].pitch_bytes, SLIDE_RANGE, SLIDE_STEP, seconds, no_draw ? "  CONTROL: no draw" : "");

	struct frame_dump fdump;        /* ARIEL_FRAME_DUMP: frames written for a picture of the run (frame_dump.h) */
	if (frame_dump_setup(&fdump, "tri"))
		goto out;

	/* ---- frame 0: draw, check every pixel, show with a modeset ---- */
	struct tri_ref ref;
	float clip[6];
	clip_at(clip, slide(0), w);
	if (tri_ref_init(&ref, clip, w, h))
		goto out;
	int r = render(&ring, &gx, &ds.fb[0], 0, slide(0), !no_draw, w, h);
	if (r) {
		rc = r;
		goto out;
	}
	memcpy(img, ds.fb[0].mem.cpu, gx.rt[0].size_bytes);
	struct full f0, f1;
	full_check(&f0, img, w, h, gx.rt[0].pitch_bytes, &ref);
	printf("[tri] frame 0, every pixel: inside %" PRIu64 " (%" PRIu64 " wrong), outside %" PRIu64 " (%" PRIu64
	       " wrong), edge band %" PRIu64 " (%" PRIu64 " neither color)\n", f0.in, f0.in_bad, f0.out, f0.out_bad,
	       f0.edge, f0.edge_other);
	if (ariel_display_modeset(&ds, 0))
		goto out;
	if (!ariel_display_check_scanout(&ds, "after modeset")) {
		rc = 4;
		goto out;
	}
	fflush(stdout);

	/* ---- the slide ---- */
	unsigned frames = 1, bad_frames = 0, scan_fail = 0, last_b = 0;
	int last_dx = slide(0);
	uint64_t t_start = ariel_now_ns(), next_check = t_start + 10000000000ull;
	uint64_t t_end = t_start + (uint64_t)(seconds * 1e9);
	uint64_t flips0 = ds.flips_completed;
	while (!g_stop && ariel_now_ns() < t_end) {
		int b = ariel_display_acquire(&ds, FLIP_TIMEOUT_MS);
		if (b < 0) {
			rc = 9;
			goto out;
		}
		int dx = slide(frames);
		r = render(&ring, &gx, &ds.fb[b], (unsigned)b, dx, !no_draw, w, h);
		if (r) {
			rc = r;
			goto out;
		}
		struct tri_ref fr_ref;
		clip_at(clip, dx, w);
		tri_ref_init(&fr_ref, clip, w, h);
		unsigned fx = 0, fy = 0;
		uint32_t got = 0;
		if (spot_check(ds.fb[b].mem.cpu, w, h, gx.rt[b].pitch_bytes, &fr_ref, &fx, &fy, &got) && !bad_frames++)
			printf("%s frame %u: first wrong sample at (%u, %u) = 0x%08x\n", no_draw ? "[info]" : "[ERROR]",
			       frames, fx, fy, got);
		const uint64_t ms = (ariel_now_ns() - t_start) / 1000000u;
		if (frame_dump_due(&fdump, ms))         /* the frame just checked, before its flip */
			frame_dump_write(&fdump, ds.fb[b].mem.cpu, w, h, gx.rt[b].pitch_bytes, ms);
		if (ariel_display_flip(&ds, (unsigned)b, frames, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
		last_b = (unsigned)b;
		last_dx = dx;
		ref = fr_ref;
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
	double wall = (ariel_now_ns() - t_start) / 1e9;

	/* ---- the last frame, on screen now: every pixel ---- */
	memcpy(img, ds.fb[last_b].mem.cpu, gx.rt[last_b].size_bytes);
	full_check(&f1, img, w, h, gx.rt[last_b].pitch_bytes, &ref);
	printf("[tri] last frame (%u, buffer %u, dx %d), every pixel: inside %" PRIu64 " (%" PRIu64 " wrong), outside %"
	       PRIu64 " (%" PRIu64 " wrong), edge band %" PRIu64 " (%" PRIu64 " neither color)\n", frames - 1, last_b,
	       last_dx, f1.in, f1.in_bad, f1.out, f1.out_bad, f1.edge, f1.edge_other);
	uint64_t flips = ds.flips_completed - flips0;
	printf("[flip] %u frames drawn, %" PRIu64 " flips delivered in %.2f s (%.1f per second; the mode allows %.1f); "
	       "spot check wrong on %u of %u frames; scanout check failures: %u\n", frames, flips, wall,
	       wall > 0 ? flips / wall : 0.0, ds.refresh_hz, bad_frames, frames - 1, scan_fail);

	bool full_ok = !f0.in_bad && !f0.out_bad && !f0.edge_other && !f1.in_bad && !f1.out_bad && !f1.edge_other &&
		       f0.in && f1.in;
	if (no_draw) {
		/* every frame's spot check and both full checks must see the missing triangle */
		bool seen = bad_frames == frames - 1 && f0.in_bad == f0.in && f1.in_bad == f1.in && !f0.out_bad;
		printf("%s control (no draw): missing triangle seen on %u of %u frames and in both full checks: %s\n",
		       seen ? "[ok]" : "[ERROR]", bad_frames, frames - 1, seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (!full_ok || bad_frames) {
		fprintf(stderr, "[ERROR] pixels wrong (full checks %s, %u frames with a wrong spot sample)\n",
			full_ok ? "ok" : "FAILED", bad_frames);
		rc = 3;
	} else {
		printf("[ok] the triangle was on screen: frame 0 and the last frame correct in every pixel, the spot "
		       "check correct on all %u frames before their flip\n", frames - 1);
		rc = 0;
	}
	if (scan_fail && !rc)
		rc = 4;

out:
	if (ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
