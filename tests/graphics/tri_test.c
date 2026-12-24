// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 1, part 3: the triangle on the board, offscreen.
 *
 *   tri_test [--size WxH] [--iters N] [--dx PX] [--dy PY] [--control no-draw|moved|color]
 *            [--ppm FILE] [--vs tri_vs.asb] [--ps tri_fs.asb]
 *
 * Proves that the hardware draws what the command buffer checked in part 2b (draw_ib_test,
 * register by register against RADV) tells it to, and that the frame fence's flush
 * (ariel_ring_submit(): RELEASE_MEM CACHE_FLUSH_AND_INV_TS + GL2 write-back, RADV's GFX10 CB/DB
 * flush) is enough for the CPU to read the result. Render node, no screen, no sudo: the desktop
 * keeps running and shares the GFX ring, which is the case ariel_cmd_gfx_default_state() covers.
 *
 * Per iteration k:
 *   frame 1: CP DMA fills [pre-guard | target | post-guard] with CLEAR_k (CP_SYNC), then the
 *            triangle exactly as draw_ib_test's record() (default state, color target, VS, PS,
 *            viewport and scissor = target, VS / PS arguments, DRAW_INDEX_AUTO 3), fence;
 *   CPU:     reads the whole region straight from VRAM (CPU-visible heap; write-combined, slow
 *            but uncached, so it sees memory, not a CPU cache);
 *   frame 2: CP DMA copies the region to the cached GTT readback heap, fence; the CPU compares
 *            the copy with its direct read (two independent paths to the same bytes).
 * The color alternates between two (k even / odd) and CLEAR_k changes every iteration, so a
 * result left over from an earlier iteration is caught.
 *
 * Reference on the CPU: the vertices go through the viewport transform the SDK programs
 * (x = cx * w/2 + w/2, y = cy * h/2 + h/2, y down as Vulkan; ariel_cmd_set_viewport()) with the
 * same float operations; each pixel center (x + 0.5, y + 0.5) is classified by its signed
 * distance to the three edges:
 *   inside  (> EDGE_EPS from every edge)  -> must be COLOR
 *   outside (< -EDGE_EPS from some edge)  -> must be CLEAR
 *   edge band (within EDGE_EPS of an edge) -> COLOR or CLEAR both accepted, counted and reported:
 *     the hardware's coverage rule for centers exactly on an edge and its vertex snapping are not
 *     verified from a source, so this test does not claim them.
 * Row padding (pitch_bytes - 4 * width per row) must stay CLEAR, and so must 64 KiB guards
 * before and after the target (an out-of-bounds CB write; exit 5).
 * --bgra: B8G8R8A8_UNORM target (byte 0 = B, the scanout's order; CB_COLOR0_INFO.COMP_SWAP =
 * SWAP_ALT). Both colors have R != B, so a swap the hardware ignored would show as wrong pixels.
 * Pixels are R8G8B8A8_UNORM by default, byte 0 = R. The PS exports FP16_ABGR (tri_fs.asb) and the CB
 * converts to 8-bit UNORM; only 0.0 and 1.0 components are used, whose conversion is exact
 * (0 and 255) under any rounding rule.
 *
 * Controls (each passes, exit 0, only if the checks see the defect it plants):
 *   --control no-draw   everything but DRAW_INDEX_AUTO: the target must stay CLEAR;
 *   --control moved     the GPU triangle moved 16 px right, the reference not: pixels wrong
 *                       on both sides of the triangle;
 *   --control color     the GPU draws the other color than the reference expects.
 * Not a control here: dropping the default state. The ring is shared with the desktop, so the
 * registers would hold the desktop's last state (NGG on, its own targets): that can hang the
 * GPU or write to the desktop's memory. draw_ib_test covers that defect on the CPU.
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels wrong (or a
 * control not detected), 5 guard or row padding corrupted (write outside the target).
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
#define MAX_ITERS       100u
#define MOVE_PX         16.0f

/* The triangle of draw_ib_test / tools/radv_draw_ref, in clip space. */
static const float k_tri[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
/* Two colors, components 0 or 1 only (exact in UNORM8). */
static const float k_color[2][4] = { { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 1.0f, 0.0f } };

enum control { CTL_NONE, CTL_NO_DRAW, CTL_MOVED, CTL_COLOR };

static bool g_bgra;     /* --bgra: B8G8R8A8_UNORM target, byte 0 = B */

/* The pixel's dword as the target's format lays out the PS color (R, G, B, A). */
static uint32_t pack_rgba8(const float c[4])
{
	static const unsigned rgba_byte[4] = { 0, 1, 2, 3 }, bgra_byte[4] = { 2, 1, 0, 3 };
	uint32_t v = 0;
	for (unsigned i = 0; i < 4; i++)
		v |= (c[i] != 0.0f ? 0xFFu : 0u) << (8 * (g_bgra ? bgra_byte : rgba_byte)[i]);
	return v;
}

struct stats {
	uint64_t in, in_ok, in_clear, in_other;
	uint64_t out, out_ok, out_color, out_other;
	uint64_t edge, edge_color, edge_clear, edge_other;
	uint64_t pad_bad, guard_bad;
	unsigned bx0, by0, bx1, by1;    /* bounding box of COLOR pixels (bx0 = UINT32_MAX: none) */
	unsigned shown;
};

static void show(struct stats *s, const char *what, unsigned x, unsigned y, uint32_t got, uint32_t want)
{
	if (s->shown++ < 8)
		printf("[px]  %s at (%u, %u): 0x%08x, expected 0x%08x\n", what, x, y, got, want);
}

static void check_image(struct stats *s, const uint32_t *img, const struct ariel_color_target *rt,
			const struct tri_ref *t, uint32_t color, uint32_t clear)
{
	memset(s, 0, sizeof *s);
	s->bx0 = s->by0 = UINT32_MAX;
	unsigned row_dw = rt->pitch_bytes / 4;
	for (unsigned y = 0; y < rt->height; y++) {
		const uint32_t *row = img + (uint64_t)y * row_dw;
		for (unsigned x = 0; x < rt->width; x++) {
			uint32_t v = row[x];
			if (v == color) {
				s->bx0 = x < s->bx0 ? x : s->bx0;
				s->by0 = y < s->by0 ? y : s->by0;
				s->bx1 = x > s->bx1 ? x : s->bx1;
				s->by1 = y > s->by1 ? y : s->by1;
			}
			switch (tri_ref_classify(t, x + 0.5, y + 0.5)) {
			case TRI_IN:
				s->in++;
				if (v == color)
					s->in_ok++;
				else if (v == clear)
					s->in_clear++, show(s, "inside, not drawn", x, y, v, color);
				else
					s->in_other++, show(s, "inside, other value", x, y, v, color);
				break;
			case TRI_OUT:
				s->out++;
				if (v == clear)
					s->out_ok++;
				else if (v == color)
					s->out_color++, show(s, "outside, drawn", x, y, v, clear);
				else
					s->out_other++, show(s, "outside, other value", x, y, v, clear);
				break;
			default:
				s->edge++;
				if (v == color)
					s->edge_color++;
				else if (v == clear)
					s->edge_clear++;
				else
					s->edge_other++, show(s, "edge, neither color nor clear", x, y, v, color);
				break;
			}
		}
		for (unsigned x = rt->width; x < row_dw; x++)
			if (row[x] != clear) {
				s->pad_bad++;
				show(s, "row padding changed", x, y, row[x], clear);
			}
	}
}

static uint64_t count_not(const uint32_t *p, uint64_t ndw, uint32_t want, uint64_t *first)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i++)
		if (p[i] != want && !bad++)
			*first = i;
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

static void write_ppm(const char *path, const uint32_t *img, const struct ariel_color_target *rt)
{
	FILE *f = fopen(path, "wb");
	if (!f) {
		perror(path);
		return;
	}
	fprintf(f, "P6\n%u %u\n255\n", rt->width, rt->height);
	for (unsigned y = 0; y < rt->height; y++)
		for (unsigned x = 0; x < rt->width; x++) {
			uint32_t v = img[(uint64_t)y * (rt->pitch_bytes / 4) + x];
			uint8_t rgb[3] = { (uint8_t)(v >> (g_bgra ? 16 : 0)), (uint8_t)(v >> 8),
					   (uint8_t)(v >> (g_bgra ? 0 : 16)) };
			fwrite(rgb, 1, 3, f);
		}
	fclose(f);
	printf("[ppm] wrote %s\n", path);
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2;
	float dx = 0.0f, dy = 0.0f;
	enum control ctl = CTL_NONE;
	const char *ppm = NULL, *vs_path = "tests/graphics/tri_vs.asb", *ps_path = "tests/graphics/tri_fs.asb";
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' },
		{ "iters", required_argument, 0, 'i' },
		{ "dx", required_argument, 0, 'x' },
		{ "dy", required_argument, 0, 'y' },
		{ "control", required_argument, 0, 'c' },
		{ "ppm", required_argument, 0, 'p' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ "bgra", no_argument, 0, 'B' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's':
			if (sscanf(optarg, "%ux%u", &w, &h) != 2)
				w = 0;
			break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'x': dx = strtof(optarg, NULL); break;
		case 'y': dy = strtof(optarg, NULL); break;
		case 'c':
			ctl = !strcmp(optarg, "no-draw") ? CTL_NO_DRAW : !strcmp(optarg, "moved") ? CTL_MOVED :
			      !strcmp(optarg, "color") ? CTL_COLOR : (enum control)-1;
			break;
		case 'p': ppm = optarg; break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		case 'B': g_bgra = true; break;
		default:
			ctl = (enum control)-1;
			break;
		}
	}
	if ((int)ctl < 0 || !w || !h || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS) {
		printf("usage: %s [--size WxH (<= 8192)] [--iters 1..%u] [--dx PX] [--dy PY] "
		       "[--control no-draw|moved|color] [--bgra] [--ppm FILE] [--vs FILE] [--ps FILE]\n", argv[0],
		       MAX_ITERS);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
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
	/* the target's size is known before the heaps: pitch is a function of the width only */
	struct ariel_color_target rt;
	char err[256] = "";
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = g_bgra ? ARIEL_COLOR_B8G8R8A8_UNORM : ARIEL_COLOR_R8G8B8A8_UNORM };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	uint64_t region = GUARD_BYTES + rt.size_bytes + GUARD_BYTES;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;

	/* shaders: code in VRAM */
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob);
	size_t ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size)
		goto out;
	struct ariel_vs vs;
	struct ariel_ps ps;
	if (ariel_vs_load_blob(&vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	if (vs.abi.arg_bytes != 24 || ps.abi.arg_bytes != 16) {
		fprintf(stderr, "[error] argument blocks are %u / %u bytes, expected 24 (VS) / 16 (PS)\n",
			vs.abi.arg_bytes, ps.abi.arg_bytes);
		goto out;
	}

	/* target with a guard on each side, in VRAM; its readback copy in GTT */
	struct ariel_alloc area, copy;
	if (!ariel_heap_alloc(&vram, region, 1 << 16, &area) || !ariel_heap_alloc(&readback, region, 1 << 16, &copy))
		goto out;
	rd.va = area.va + GUARD_BYTES;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	if (!img)
		goto out;
	printf("[cfg] target %ux%u %s linear at VA 0x%" PRIx64 ", pitch %u B (width aligned to 64 px), "
	       "%" PRIu64 " B, guards %u KiB before and after; VS %u B at 0x%" PRIx64 ", PS %u B at 0x%" PRIx64
	       "; %u iteration(s)%s\n", rt.width, rt.height, g_bgra ? "B8G8R8A8_UNORM" : "R8G8B8A8_UNORM", rd.va, rt.pitch_bytes, rt.size_bytes, GUARD_BYTES >> 10,
	       vs.code_bytes, vs.va, ps.code_bytes, ps.va, iters,
	       ctl == CTL_NO_DRAW ? "  CONTROL: no draw" : ctl == CTL_MOVED ? "  CONTROL: GPU triangle moved 16 px" :
	       ctl == CTL_COLOR ? "  CONTROL: GPU draws the other color" : "");

	/* triangle: reference (CPU) and what the GPU gets (moved only for the control) */
	float clip[6], gpu_clip[6];
	for (unsigned i = 0; i < 3; i++) {
		clip[2 * i] = k_tri[2 * i] + dx / (0.5f * (float)w);
		clip[2 * i + 1] = k_tri[2 * i + 1] + dy / (0.5f * (float)h);
		gpu_clip[2 * i] = clip[2 * i] + (ctl == CTL_MOVED ? MOVE_PX / (0.5f * (float)w) : 0.0f);
		gpu_clip[2 * i + 1] = clip[2 * i + 1];
	}
	struct tri_ref ref;
	if (tri_ref_init(&ref, clip, w, h)) {
		fprintf(stderr, "[error] degenerate triangle\n");
		goto out;
	}
	printf("[ref] vertices in pixels (%.3f, %.3f) (%.3f, %.3f) (%.3f, %.3f), area %.1f px^2; "
	       "edge band +-1/32 px not checked\n", ref.x[0], ref.y[0], ref.x[1], ref.y[1], ref.x[2], ref.y[2],
	       0.5 * fabs((ref.x[1] - ref.x[0]) * (ref.y[2] - ref.y[0]) - (ref.x[2] - ref.x[0]) * (ref.y[1] - ref.y[0])));

	uint64_t region_dw = region / 4, guard_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	for (unsigned k = 0; k < iters; k++) {
		uint32_t clear = 0x3C5A0000u ^ (k * 0x9E37u);
		const float *col = k_color[k & 1];
		uint32_t color = pack_rgba8(col);
		const float *gpu_col = ctl == CTL_COLOR ? k_color[(k + 1) & 1] : col;

		/* ---- frame 1: clear, draw, fence ---- */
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
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, gpu_clip, 24);
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, 0);  /* the base vertex (step 5) */
		ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, gpu_col, 16);
		if (ctl != CTL_NO_DRAW)
			ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		unsigned draw_dw = fr.cb.cdw;
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: draw frame fence did not signal (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}
		/* direct read from VRAM (write-combined mapping: uncached) */
		memcpy(img, area.cpu, region);

		/* ---- frame 2: GPU copy to the cached readback heap ---- */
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
		/* every byte of the color image, for A/B comparisons between vertex shader variants
		 * (tests/plans/graphics.tests, ngg-ab-*): equal lines = the same image, bit for bit */
		printf("[hash] iteration %u: color 0x%08x\n", k, ariel_crc32(img + guard_dw, rt.size_bytes));
		uint64_t first = 0, cdiff = 0;
		const uint32_t *cp = copy.cpu;
		for (uint64_t i = 0; i < region_dw; i++)
			if (cp[i] != img[i] && !cdiff++)
				first = i;
		if (cdiff && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ in %" PRIu64 " dwords; first at "
			       "byte %" PRIu64 ": 0x%08x direct, 0x%08x copy\n", k, cdiff, first * 4, img[first], cp[first]);

		/* ---- checks ---- */
		uint64_t gfirst = 0, gb = count_not(img, guard_dw, clear, &gfirst);
		uint64_t ga = count_not(img + guard_dw + rt.size_bytes / 4, guard_dw, clear, &gfirst);
		struct stats s;
		check_image(&s, img + guard_dw, &rt, &ref, color, clear);
		s.guard_bad = gb + ga;
		printf("[tri] iteration %u: color 0x%08x clear 0x%08x, IB %u dwords; inside %" PRIu64 " px: %" PRIu64
		       " color, %" PRIu64 " clear, %" PRIu64 " other; outside %" PRIu64 " px: %" PRIu64 " clear, %" PRIu64
		       " color, %" PRIu64 " other; edge band %" PRIu64 " px: %" PRIu64 " color, %" PRIu64 " clear, %"
		       PRIu64 " other; row padding %" PRIu64 " changed; guards %" PRIu64 " + %" PRIu64 " changed\n",
		       k, color, clear, draw_dw, s.in, s.in_ok, s.in_clear, s.in_other, s.out, s.out_ok, s.out_color,
		       s.out_other, s.edge, s.edge_color, s.edge_clear, s.edge_other, s.pad_bad, gb, ga);
		if (s.bx0 != UINT32_MAX)
			printf("[tri] iteration %u: color pixels' bounding box x %u..%u, y %u..%u (reference x %.1f..%.1f, "
			       "y %.1f..%.1f)\n", k, s.bx0, s.bx1, s.by0, s.by1,
			       fmin(fmin(ref.x[0], ref.x[1]), ref.x[2]), fmax(fmax(ref.x[0], ref.x[1]), ref.x[2]),
			       fmin(fmin(ref.y[0], ref.y[1]), ref.y[2]), fmax(fmax(ref.y[0], ref.y[1]), ref.y[2]));
		else
			printf("[tri] iteration %u: no pixel has the color\n", k);
		if (ppm && k == iters - 1)
			write_ppm(ppm, img + guard_dw, &rt);

		bool pixels_ok = s.in && s.in_ok == s.in && s.out_ok == s.out && !s.edge_other;
		bool bounds_ok = !s.pad_bad && !s.guard_bad;
		switch (ctl) {
		case CTL_NONE:
			bad_iters += !pixels_ok;
			guard_iters += !bounds_ok;
			break;
		case CTL_NO_DRAW:
			ctl_seen += bounds_ok && s.in && s.in_clear == s.in && s.out_ok == s.out && !s.edge_color;
			break;
		case CTL_MOVED:
			ctl_seen += bounds_ok && s.in_clear > 0 && s.out_color > 0 && !s.in_other && !s.out_other;
			break;
		case CTL_COLOR:
			ctl_seen += bounds_ok && s.in && s.in_other == s.in && s.out_ok == s.out;
			break;
		}
	}

	if (ctl != CTL_NONE) {
		bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control: the checks saw the planted defect in %u of %u iterations\n",
		       seen ? "[ok]" : "[ERROR]", ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] triangle correct in all %u iterations: every inside pixel has the color, every outside "
		       "pixel, the row padding and both guards keep the clear value; direct VRAM read = GPU copy\n", iters);
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;

out:
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
