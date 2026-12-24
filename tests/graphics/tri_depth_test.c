// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 3: depth on the board, offscreen.
 *
 *   tri_depth_test [--format d32|d16] [--size WxH] [--iters N] [--func less|greater|always]
 *                  [--no-write] [--zclear Z] [--control test-off|greater|no-write|zclear|no-depth-clear]
 *                  [--ppm FILE] [--vs tri_z_vs.asb] [--ps tri_fs.asb]
 *                  [--readback [--read-cs depth_read.asb]] [--control linear-desc]
 *                  [--htile none|texture|depth-only [--control full-clear | --observe hiz-lie|zrange-wrong]]
 *
 * Proves that the depth state checked in draw_ib_test (register by register against RADV, no
 * HTILE) does what a game expects: a triangle drawn LATER but FARTHER loses where it overlaps a
 * nearer one. Render node, no screen, no sudo (gfx-ok), the desktop sharing the GFX ring.
 *
 * Per iteration k, one frame: CP DMA fills the whole region with CLEAR_k (color guards and the
 * color target), ariel_cmd_clear_depth_target() sets the depth target to ZCLEAR, then default
 * state, color target, depth target, depth control, VS (tri_z_vs.asb), PS, viewport (depth 0..1)
 * and scissor = target, and two draws: A (near, z 0.25, color A) then B (far, z 0.75, color B)
 * overlapping A; fence. The CPU reads the region straight from VRAM; a second frame copies it to
 * the cached GTT readback heap, which must be equal (two paths to the same bytes). Colors and
 * CLEAR_k change with k.
 *
 * Reference on the CPU: each pixel center is classified against both triangles (tri_ref.h); a
 * pixel within the 1/32 px edge band of either is not judged. For the others the depth test is
 * simulated: depth = ZCLEAR; for A then B, if the center is inside, the triangle passes when the
 * test is off or compare(z, depth) holds, then the color is the triangle's and, with the test on
 * and writes on, depth = z (the DB writes depth only with the test enabled).
 *   color target: every judged pixel = the simulated color; row padding and guards = CLEAR_k;
 *   depth target: 64KB_Z_X, so pixel (x, y) cannot be located (sdk/PROPOSAL-depth.md); checked by
 *     a value HISTOGRAM over the whole surface, which does not depend on the layout: the count of
 *     ZCLEAR, z_A and z_B must each lie in [judged pixels with that value (+ the block padding for
 *     ZCLEAR), that + the unjudged pixels], every element must be one of the three, and the guard
 *     after the depth target keeps CLEAR_k. D32 stores the float z (exact for flat triangles with
 *     scale 1, offset 0: an observation this test records); D16 stores round(z * 65535).
 *
 * Variants (GPU = reference): --func, --no-write, --zclear, --format, --size.
 * Controls (exit 0 only if the checks see the defect; the GPU differs, the reference does not):
 *   test-off        GPU test off: B wins the overlap
 *   greater         GPU compares GREATER: nothing passes against the 1.0 clear
 *   no-write        GPU writes off: A does not protect the overlap, B wins it
 *   zclear          GPU clears the depth to 0.5: B (0.75) fails everywhere
 *   no-depth-clear  the depth fill is left out of the IB (the surface keeps CLEAR_k bits, not
 *                   a valid depth for this test): the histogram must see foreign values
 * Not run: a depth test with no depth target bound (Z_INVALID with Z_ENABLE): RADV never emits it.
 *
 * --readback (Phase 3 step 4c, sdk/PROPOSAL-texture.md): after the draw frame, a third frame runs
 * depth_read.asb (a compute shader: the depth target as a texture, ariel_desc_image_from_depth(),
 * sampled nearest at each texel center through a resource table in a va32 heap; it stores the
 * float's bits into a linear buffer). The frame fence (CACHE_FLUSH_AND_INV_TS + L2 write-back) and
 * the next frame's ACQUIRE_MEM order the DB writes before the texture reads. Expected per judged
 * pixel, from the same simulation: D32 the stored float itself (0.25 / 0.75 / the clear value, bit
 * for bit); D16 a float whose round(f * 65535) is the stored word (whether f is exactly
 * word / 65535 is observed and printed). Unjudged pixels: one of the three values. The buffer's
 * guard keeps its marker. Control linear-desc: the same surface read through the LINEAR R32_FLOAT
 * descriptor (SW_MODE 0): the per-pixel check must fail (the histogram above does not change).
 *
 * --htile texture|depth-only (sdk/PROPOSAL-htile.md step 2): the depth target gets an HTILE right
 * after its surface in the region (so the frame's fill reaches it too, and the clear makes it valid).
 * The target's fast-clear value is the run's clear when the mode allows it (TEXTURE: 0.0 / 1.0), so
 * the clear is the fast one (only the HTILE), else a full clear. The raw surface then holds
 * compressed planes and old bytes: the histogram is printed, not judged, and the depth is judged
 * through the texture (--readback, TEXTURE only). The fast clear is proven by the frame's fill
 * (CLEAR_k) left in the raw surface: at least every element of the 8x8 tiles no triangle reaches,
 * plus the block padding; after a full clear none. Control full-clear: the target's fast-clear
 * value is another one, so the clear is full: image and texture read right, the marker gone.
 * --observe (recorded, not judged; exit 0 unless a guard changed):
 *   hiz-lie       after the clear the HTILE is rewritten to "cleared to 0.0" while DB_DEPTH_CLEAR
 *                 stays 1.0: prints how many judged pixels A and B still drew (Hi-Z rejecting
 *                 every tile against Z range [0, 0] would draw none)
 *   zrange-wrong  TEXTURE: DB_Z_INFO re-written with ZRANGE_PRECISION inverted after the bind (the
 *                 gfx1013 TC Z clear bug, ac_gpu_info.c): prints how many judged pixels the texture
 *                 read gives as the model (run with --zclear 0, where no fragment passes LESS)
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels / depth values
 * wrong (or a control not detected), 5 a guard or row padding corrupted.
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
#include "tri_ref.h"

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       100u
#define ALIGN_UP(x, a)  (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

/* A = the triangle of tri_test; B = A moved right and down, so they overlap. */
static const float k_tri_a[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
static const float k_tri_b[6] = { -0.15f, -0.3f, 0.85f, -0.3f, 0.35f, 0.7f };
static const float k_z[2] = { 0.25f, 0.75f };           /* A near, B far */
static const float k_color[2][2][4] = {                  /* [k & 1][triangle], components 0 / 1 */
	{ { 1, 0, 0, 1 }, { 0, 0, 1, 1 } },
	{ { 0, 1, 1, 0 }, { 1, 1, 0, 1 } },
};

enum control { CTL_NONE, CTL_TEST_OFF, CTL_GREATER, CTL_NO_WRITE, CTL_ZCLEAR, CTL_NO_DEPTH_CLEAR, CTL_LINEAR_DESC,
	       CTL_FULL_CLEAR };
/* --observe (sdk/PROPOSAL-htile.md step 2): runs whose outcome is recorded, not judged */
enum observe { OBS_NONE, OBS_HIZ_LIE, OBS_ZRANGE_WRONG };
#define RB_WG           64u                     /* depth_read.comp local_size_x */
#define RB_MARK         0x7FC0DEADu             /* the readback buffer before the dispatch (a NaN) */

struct read_args {                              /* depth_read.json: table32 @0, width @8, height @12 */
	uint64_t table;
	uint32_t width, height;
};

static uint32_t pack_rgba8(const float c[4])
{
	uint32_t v = 0;
	for (unsigned i = 0; i < 4; i++)
		v |= (c[i] != 0.0f ? 0xFFu : 0u) << (8 * i);
	return v;
}

static bool compare_z(uint32_t func, float a, float b)
{
	switch (func) {
	case ARIEL_COMPARE_NEVER: return false;
	case ARIEL_COMPARE_LESS: return a < b;
	case ARIEL_COMPARE_EQUAL: return a == b;
	case ARIEL_COMPARE_LEQUAL: return a <= b;
	case ARIEL_COMPARE_GREATER: return a > b;
	case ARIEL_COMPARE_NOTEQUAL: return a != b;
	case ARIEL_COMPARE_GEQUAL: return a >= b;
	default: return true;
	}
}

/* The depth state a run uses (the reference's, or the GPU's for a control). */
struct zstate {
	bool test, write;
	uint32_t func;
	float clear;
};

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

struct result {
	uint64_t judged, ok, wrong, unjudged, pad_bad, guard_bad;
	uint64_t want_min[3], want_max[3];      /* depth histogram bounds: ZCLEAR, z_A, z_B */
	uint64_t got[3], foreign;               /* histogram */
	uint64_t col_count[3];                  /* judged pixels expected clear / A / B */
	uint64_t marker;                        /* HTILE: raw depth elements still holding the frame's fill */
	unsigned shown;
};

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2;
	uint32_t format = ARIEL_DEPTH_D32_FLOAT;
	struct zstate ref = { .test = true, .write = true, .func = ARIEL_COMPARE_LESS, .clear = 1.0f };
	enum control ctl = CTL_NONE;
	const char *ppm = NULL, *vs_path = "tests/graphics/tri_z_vs.asb", *ps_path = "tests/graphics/tri_fs.asb";
	const char *cs_path = "tests/graphics/depth_read.asb";
	bool bad = false, readback = false;
	uint32_t htile = ARIEL_HTILE_NONE;
	enum observe obs = OBS_NONE;
	/* --diag (bisecting a hang, not a check): sync = RADV's DB wait (ariel_cmd_wait_eop on a dword of
	 * its own) before a no-HTILE frame; nosync = the HTILE fast clear written by hand (the fill and
	 * FLUSH_AND_INV_DB_META) without that wait */
	int diag = 0;
	static const struct option lo[] = {
		{ "format", required_argument, 0, 'F' },
		{ "size", required_argument, 0, 's' },
		{ "iters", required_argument, 0, 'i' },
		{ "func", required_argument, 0, 'u' },
		{ "no-write", no_argument, 0, 'W' },
		{ "zclear", required_argument, 0, 'z' },
		{ "control", required_argument, 0, 'c' },
		{ "ppm", required_argument, 0, 'p' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ "readback", no_argument, 0, 'R' },
		{ "read-cs", required_argument, 0, 'C' },
		{ "htile", required_argument, 0, 'H' },
		{ "observe", required_argument, 0, 'O' },
		{ "diag", required_argument, 0, 'D' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'F':
			format = !strcmp(optarg, "d32") ? ARIEL_DEPTH_D32_FLOAT : !strcmp(optarg, "d16") ? ARIEL_DEPTH_D16_UNORM : 0;
			bad |= !format;
			break;
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'u':
			if (!strcmp(optarg, "less"))
				ref.func = ARIEL_COMPARE_LESS;
			else if (!strcmp(optarg, "greater"))
				ref.func = ARIEL_COMPARE_GREATER;
			else if (!strcmp(optarg, "always"))
				ref.test = false;
			else
				bad = true;
			break;
		case 'W': ref.write = false; break;
		case 'z': ref.clear = strtof(optarg, NULL); bad |= !(ref.clear >= 0.0f && ref.clear <= 1.0f); break;
		case 'c':
			ctl = !strcmp(optarg, "test-off") ? CTL_TEST_OFF : !strcmp(optarg, "greater") ? CTL_GREATER :
			      !strcmp(optarg, "no-write") ? CTL_NO_WRITE : !strcmp(optarg, "zclear") ? CTL_ZCLEAR :
			      !strcmp(optarg, "no-depth-clear") ? CTL_NO_DEPTH_CLEAR :
			      !strcmp(optarg, "linear-desc") ? CTL_LINEAR_DESC :
			      !strcmp(optarg, "full-clear") ? CTL_FULL_CLEAR : (enum control)-1;
			break;
		case 'H':
			htile = !strcmp(optarg, "texture") ? ARIEL_HTILE_TEXTURE : !strcmp(optarg, "depth-only") ?
				ARIEL_HTILE_DEPTH_ONLY : !strcmp(optarg, "none") ? ARIEL_HTILE_NONE : 99u;
			bad |= htile == 99u;
			break;
		case 'D':
			diag = !strcmp(optarg, "sync") ? 1 : !strcmp(optarg, "nosync") ? 2 : !strcmp(optarg, "sync-int3") ? 3 :
			       !strcmp(optarg, "sync-bop") ? 4 : !strcmp(optarg, "sync-late") ? 5 : -1;
			bad |= diag < 0;
			break;
		case 'O':
			obs = !strcmp(optarg, "hiz-lie") ? OBS_HIZ_LIE : !strcmp(optarg, "zrange-wrong") ? OBS_ZRANGE_WRONG :
			      (enum observe)-1;
			bad |= (int)obs < 0;
			break;
		case 'p': ppm = optarg; break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		case 'R': readback = true; break;
		case 'C': cs_path = optarg; break;
		default: bad = true; break;
		}
	}
	if (ctl == CTL_LINEAR_DESC)
		readback = true;
	/* HTILE: without a clear the HTILE would hold the frame's fill (not a valid word); the full-clear
	 * control and the observations need HTILE; a depth-only HTILE cannot be read as a texture */
	bool bad_htile = (htile && ctl == CTL_NO_DEPTH_CLEAR) || (!htile && (ctl == CTL_FULL_CLEAR || obs)) ||
			 (htile == ARIEL_HTILE_DEPTH_ONLY && (readback || obs == OBS_ZRANGE_WRONG)) ||
			 (obs == OBS_ZRANGE_WRONG && htile != ARIEL_HTILE_TEXTURE) || (obs && ctl);
	if (bad || bad_htile || (int)ctl < 0 || !w || !h || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS) {
		printf("usage: %s [--format d32|d16] [--size WxH (<= 8192)] [--iters 1..%u] [--func less|greater|always]"
		       " [--no-write] [--zclear Z] [--control test-off|greater|no-write|zclear|no-depth-clear] [--ppm FILE]"
		       " [--vs FILE] [--ps FILE] [--readback [--read-cs FILE]] [--control linear-desc]"
		       " [--htile none|texture|depth-only [--control full-clear | --observe hiz-lie|zrange-wrong]]\n",
		       argv[0], MAX_ITERS);
		return 1;
	}
	if (obs == OBS_ZRANGE_WRONG)
		readback = true;
	struct zstate gpu = ref;
	if (ctl == CTL_TEST_OFF)
		gpu.test = false;
	else if (ctl == CTL_GREATER)
		gpu.func = ARIEL_COMPARE_GREATER;
	else if (ctl == CTL_NO_WRITE)
		gpu.write = false;
	else if (ctl == CTL_ZCLEAR)
		gpu.clear = 0.5f;
	const bool d16 = format == ARIEL_DEPTH_D16_UNORM;

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback_heap = { 0 }, tables = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	uint8_t *cls = NULL, *zcls = NULL;
	struct ariel_heap vram2 = { 0 };
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	char err[256] = "";
	/* sizes first: color pitch depends on the width only, the depth layout on format and size */
	struct ariel_color_target rt;
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_depth_target_layout(format, w, h, &zsize, &zalign)) {
		fprintf(stderr, "[error] targets: %s\n", err[0] ? err : "depth layout refused");
		goto out;
	}
	uint64_t hsize = 0;
	uint32_t halign = 1;
	if (htile && ariel_depth_target_htile_layout(w, h, &hsize, &halign, NULL)) {
		fprintf(stderr, "[error] HTILE layout refused\n");
		goto out;
	}
	/* region: [guard | color | guard ... up to 64 KiB | depth | HTILE (+ the SDK's wait dword) | guard] */
	const uint64_t color_off = GUARD_BYTES, zoff = ALIGN_UP(GUARD_BYTES + rt.size_bytes + GUARD_BYTES, zalign);
	const uint64_t hoff = ALIGN_UP(zoff + zsize, halign);
	const uint64_t zend = htile ? hoff + hsize : zoff + zsize;
	const uint64_t region = zend + GUARD_BYTES;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback_heap, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;
	const uint64_t rb_bytes = (uint64_t)w * h * 4;
	if (readback && (ariel_heap_create(&d, &vram2, "vram-readback", ARIEL_HEAP_VRAM, rb_bytes + GUARD_BYTES + (2 << 20),
					   true) ||
			 ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true)))
		goto out;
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
	if (vs.abi.arg_bytes != 28 || ps.abi.arg_bytes != 16) {
		fprintf(stderr, "[error] argument blocks are %u / %u bytes, expected 28 (tri_z_vs) / 16 (PS)\n",
			vs.abi.arg_bytes, ps.abi.arg_bytes);
		goto out;
	}
	struct ariel_alloc area, copy, syncw;
	if (!ariel_heap_alloc(&vram, region, zalign, &area) || !ariel_heap_alloc(&readback_heap, region, 1 << 16, &copy) ||
	    !ariel_heap_alloc(&vram, 256, 256, &syncw))
		goto out;
	rd.va = area.va + color_off;
	struct ariel_depth_target dt;
	/* the target's fast-clear value (PROPOSAL 4A): the run's clear when the mode can fast-clear to it;
	 * a TEXTURE target asked for another value keeps 1.0, so its clears are full clears; the
	 * full-clear control picks another value on purpose */
	float fast = gpu.clear;
	if (htile == ARIEL_HTILE_TEXTURE && fast != 0.0f && fast != 1.0f)
		fast = 1.0f;
	if (ctl == CTL_FULL_CLEAR)
		fast = htile == ARIEL_HTILE_TEXTURE ? (gpu.clear == 1.0f ? 0.0f : 1.0f) : (gpu.clear == 0.5f ? 0.25f : 0.5f);
	const bool fast_clear = htile && fast == gpu.clear;
	struct ariel_depth_target_desc zd = { .va = area.va + zoff, .width = w, .height = h, .format = format,
					      .htile = htile, .htile_va = htile ? area.va + hoff : 0, .clear_depth = fast };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_depth_target_init(&dt, &zd, err, sizeof err)) {
		fprintf(stderr, "[error] targets: %s\n", err);
		goto out;
	}
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, gpu.test, gpu.write, gpu.func);
	if (ariel_ring_init(&ring, &d, &upload, &readback_heap, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	cls = malloc((size_t)w * h);
	zcls = malloc((size_t)w * h);
	if (!img || !cls || !zcls)
		goto out;
	/* --readback: the compute shader, its table (b0 the output buffer, b1 the depth texture, b2 a
	 * nearest sampler) in a va32 heap, the output buffer + guard in VRAM */
	struct ariel_cs cs;
	struct ariel_alloc tab = { 0 }, rbuf = { 0 };
	struct ariel_image_desc zimg;
	if (readback) {
		static uint32_t cs_blob[4096];
		size_t cs_size = read_file(cs_path, cs_blob, sizeof cs_blob);
		if (!cs_size || ariel_cs_load_blob(&cs, &d, &vram2, cs_blob, cs_size, err, sizeof err)) {
			fprintf(stderr, "[error] readback shader %s: %s\n", cs_path, err);
			goto out;
		}
		const struct ariel_resources *r = &cs.abi.res;
		if (cs.abi.arg_bytes != sizeof(struct read_args) || r->num != 3) {
			fprintf(stderr, "[error] %s: not the depth_read interface\n", cs_path);
			goto out;
		}
		if (!ariel_heap_alloc(&tables, r->table_bytes, 256, &tab) ||
		    !ariel_heap_alloc(&vram2, rb_bytes + GUARD_BYTES, 1u << 16, &rbuf))
			goto out;
		int e;
		if (ctl == CTL_LINEAR_DESC) {
			struct ariel_image_info li = { .va = dt.va, .width = w, .height = h, .format = ARIEL_TEX_R32_FLOAT };
			e = ariel_desc_image(&zimg, &li, err, sizeof err);
		} else {
			e = ariel_desc_image_from_depth(&zimg, &dt, err, sizeof err);
		}
		struct ariel_sampler_desc smp;
		struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST,
						 .mip = ARIEL_FILTER_NEAREST, .u = ARIEL_ADDRESS_CLAMP_EDGE,
						 .v = ARIEL_ADDRESS_CLAMP_EDGE, .w = ARIEL_ADDRESS_CLAMP_EDGE };
		struct ariel_buffer_desc bd;
		memset(tab.cpu, 0, r->table_bytes);
		if (e || ariel_desc_sampler(&smp, &si, err, sizeof err) || ariel_desc_buffer(&bd, rbuf.va, rb_bytes) ||
		    ariel_table_put_buffer(tab.cpu, r, 0, 0, &bd) || ariel_table_put_image(tab.cpu, r, 1, 0, &zimg) ||
		    ariel_table_put_sampler(tab.cpu, r, 2, 0, &smp)) {
			fprintf(stderr, "[error] readback descriptors: %s\n", err[0] ? err : "table write refused");
			goto out;
		}
		__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before any submit */
		printf("[rb]  depth read as a texture by %s: T# %08x %08x %08x %08x (SW_MODE %u), table at 0x%016" PRIx64
		       ", output %" PRIu64 " B at 0x%" PRIx64 "\n", cs_path, zimg.dw[0], zimg.dw[1], zimg.dw[2], zimg.dw[3],
		       (zimg.dw[3] >> 20) & 0x1F, tab.va, rb_bytes, rbuf.va);
	}

	static const char *k_ctl[] = { "", "  CONTROL: GPU test off", "  CONTROL: GPU compares GREATER",
				       "  CONTROL: GPU writes off", "  CONTROL: GPU clears depth to 0.5",
				       "  CONTROL: no depth clear in the IB",
				       "  CONTROL: depth read through a LINEAR descriptor",
				       "  CONTROL: a full clear (the target's fast-clear value is another one)" };
	static const char *k_obs[] = { "", "  OBSERVE: the HTILE says \"cleared to 0.0\", DB_DEPTH_CLEAR 1.0 (Hi-Z)",
				       "  OBSERVE: ZRANGE_PRECISION inverted after the bind (the gfx1013 TC Z clear bug)" };
	if (htile)
		printf("[cfg] HTILE %s at 0x%" PRIx64 ", %" PRIu64 " B (+%u wait), DB_Z_INFO 0x%08x DB_STENCIL_INFO 0x%08x "
		       "DB_DEPTH_CLEAR 0x%08x, words init 0x%08x clear 0x%08x; the clear is %s%s\n",
		       htile == ARIEL_HTILE_TEXTURE ? "TEXTURE" : "DEPTH_ONLY", dt.htile_va, dt.htile_bytes,
		       ARIEL_HTILE_SYNC_BYTES, dt.db_z_info, dt.db_stencil_info, dt.db_depth_clear, dt.htile_init_word,
		       dt.htile_clear_word, fast_clear ? "the FAST clear (only the HTILE)" : "a FULL clear (surface + HTILE)",
		       k_obs[obs]);
	printf("[cfg] color %ux%u R8G8B8A8 linear at 0x%" PRIx64 " (pitch %u); depth %s 64KB_Z_X at 0x%" PRIx64 ", %"
	       PRIu64 " B (blocks %ux%u px); DB_DEPTH_CONTROL 0x%08x (test %s, writes %s, func %u), clear %.6g; %u "
	       "iteration(s)%s\n", w, h, rd.va, rt.pitch_bytes, d16 ? "D16_UNORM" : "D32_FLOAT", zd.va, dt.size_bytes,
	       dt.block_w, dt.block_h, dc.db_depth_control, gpu.test ? "on" : "off", gpu.write ? "on" : "off", gpu.func,
	       gpu.clear, iters, k_ctl[ctl]);

	/* ---- reference: classes per pixel (0 = clear, 1 = A, 2 = B, 3 = not judged) and depth bounds ---- */
	struct tri_ref ta, tb;
	if (tri_ref_init(&ta, k_tri_a, w, h) || tri_ref_init(&tb, k_tri_b, w, h)) {
		fprintf(stderr, "[error] degenerate triangle\n");
		goto out;
	}
	/* the values the DB stores, as the elements the histogram reads */
	uint32_t zword[3];
	const float zval[3] = { ref.clear, k_z[0], k_z[1] };
	for (unsigned i = 0; i < 3; i++)
		zword[i] = ariel_depth_clear_word(format, zval[i]) & (d16 ? 0xFFFFu : 0xFFFFFFFFu);
	struct result res0;
	memset(&res0, 0, sizeof res0);
	uint64_t nelem = dt.size_bytes / (d16 ? 2 : 4);
	res0.want_min[0] = nelem - (uint64_t)w * h;     /* block padding keeps the clear value */
	/* HTILE fast clear: the 8x8 tiles no triangle reaches (no pixel center inside or in the edge band
	 * of A or B) are never written by the DB, so their elements, and the block padding, keep the
	 * frame's fill: at least this many raw elements hold the marker */
	const unsigned tw = (w + 7) / 8, th = (h + 7) / 8;
	uint8_t *touched = calloc((size_t)tw * th, 1);
	if (!touched)
		goto out;
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			int ca = tri_ref_classify(&ta, x + 0.5, y + 0.5), cb = tri_ref_classify(&tb, x + 0.5, y + 0.5);
			if (ca != TRI_OUT || cb != TRI_OUT)
				touched[(size_t)(y / 8) * tw + x / 8] = 1;
			uint8_t k;
			unsigned zk;
			if (ca == TRI_EDGE || cb == TRI_EDGE) {
				k = 3;
				zk = 3;
			} else {
				float depth = ref.clear;
				k = 0;
				zk = 0;
				const int in[2] = { ca == TRI_IN, cb == TRI_IN };
				for (unsigned t = 0; t < 2; t++)
					if (in[t] && (!ref.test || compare_z(ref.func, k_z[t], depth))) {
						k = (uint8_t)(t + 1);
						if (ref.test && ref.write) {
							depth = k_z[t];
							zk = t + 1;
						}
					}
			}
			cls[(size_t)y * w + x] = k;
			zcls[(size_t)y * w + x] = (uint8_t)zk;
			if (zk < 3) {
				res0.want_min[zk]++;
				res0.col_count[k]++;
			} else {
				res0.unjudged++;
			}
		}
	for (unsigned i = 0; i < 3; i++) {
		/* an unjudged pixel may hold any value its triangles or the clear could leave */
		res0.want_max[i] = res0.want_min[i] + (ref.test && ref.write ? res0.unjudged : (i == 0 ? res0.unjudged : 0));
	}
	uint64_t marker_min = nelem - (uint64_t)w * h;
	for (unsigned ty = 0; ty < th; ty++)
		for (unsigned tx = 0; tx < tw; tx++)
			if (!touched[(size_t)ty * tw + tx]) {
				const unsigned x1 = tx * 8 + 8 < w ? tx * 8 + 8 : w, y1 = ty * 8 + 8 < h ? ty * 8 + 8 : h;
				marker_min += (uint64_t)(x1 - tx * 8) * (y1 - ty * 8);
			}
	free(touched);
	if (htile)
		printf("[ref] HTILE: %" PRIu64 " raw depth elements in untouched 8x8 tiles and block padding: with the fast "
		       "clear they keep the frame's fill (the marker), with a full clear none does\n", marker_min);
	printf("[ref] A at z %.2f, B at z %.2f (drawn after A); judged pixels: %" PRIu64 " clear, %" PRIu64 " A, %" PRIu64
	       " B; %" PRIu64 " in an edge band (not judged); depth elements %" PRIu64 " (padding %" PRIu64 "), "
	       "expected words 0x%x / 0x%x / 0x%x\n", k_z[0], k_z[1], res0.col_count[0], res0.col_count[1],
	       res0.col_count[2], res0.unjudged, nelem, nelem - (uint64_t)w * h, zword[0], zword[1], zword[2]);

	const uint64_t region_dw = region / 4, g_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	for (unsigned k = 0; k < iters; k++) {
		uint32_t clear = 0x3C5A0000u ^ (k * 0x9E37u);
		const float *ca = k_color[k & 1][0], *cb = k_color[k & 1][1];
		const uint32_t col[3] = { clear, pack_rgba8(ca), pack_rgba8(cb) };

		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, clear, true);
		if (diag >= 1)
			*(volatile uint32_t *)syncw.cpu = 0xD1A60000u;  /* known before the frame */
		if (diag == 3 || diag == 4) {
			/* the same sequence written by hand: WRITE_DATA 0; RELEASE_MEM (3: RADV's dword 2,
			 * INT_SEL 3 = send data and write confirm; 4: BOTTOM_OF_PIPE_TS, INT_SEL 0); WAIT_REG_MEM
			 * == 1; PFP_SYNC_ME */
			uint32_t *p = ariel_cmd_reserve(&fr.cb, 5 + 8 + 9);
			if (!p)
				goto out;
			const uint64_t a = syncw.va;
			p[0] = PM4_PKT3(PM4_OP_WRITE_DATA, 3);
			p[1] = WRITE_DATA_DST_SEL_MEM | WRITE_DATA_WR_CONFIRM;
			p[2] = (uint32_t)a, p[3] = (uint32_t)(a >> 32), p[4] = 0;
			p[5] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
			p[6] = (diag == 3 ? ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS | RELEASE_MEM_GCR_SEQ | RELEASE_MEM_GCR_GL1_INV |
				RELEASE_MEM_GCR_GLV_INV | RELEASE_MEM_GCR_GLM_INV | RELEASE_MEM_GCR_GLM_WB
					     : ARIEL_EVENT_BOTTOM_OF_PIPE_TS) | RELEASE_MEM_EVENT_INDEX(ARIEL_EVENT_INDEX_TS);
			p[7] = RELEASE_MEM_DATA_SEL(RELEASE_MEM_DATA_32) | RELEASE_MEM_INT_SEL(diag == 3 ? 3u : 0u);
			p[8] = (uint32_t)a, p[9] = (uint32_t)(a >> 32), p[10] = 1, p[11] = 0, p[12] = 0;
			p[13] = PM4_PKT3(PM4_OP_WAIT_REG_MEM, 5);
			p[14] = WAIT_REG_MEM_FUNC_EQUAL | WAIT_REG_MEM_SPACE_MEM;
			p[15] = (uint32_t)a, p[16] = (uint32_t)(a >> 32), p[17] = 1, p[18] = 0xFFFFFFFFu, p[19] = 4;
			p[20] = PM4_PKT3(PM4_OP_PFP_SYNC_ME, 0), p[21] = 0;
		}
		if (diag == 1) {
			ok &= ariel_cmd_event_write(&fr.cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
			ok &= ariel_cmd_wait_eop(&fr.cb, ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS,
						 RELEASE_MEM_GCR_SEQ | RELEASE_MEM_GCR_GL1_INV | RELEASE_MEM_GCR_GLV_INV |
						 RELEASE_MEM_GCR_GLM_INV | RELEASE_MEM_GCR_GLM_WB, syncw.va);
		}
		if (diag == 2 && htile) {
			ok &= ariel_cmd_fill(&fr.cb, dt.htile_va, dt.htile_bytes, dt.htile_clear_word, true);
			ok &= ariel_cmd_event_write(&fr.cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
		} else if (ctl != CTL_NO_DEPTH_CLEAR)
			ok &= ariel_cmd_clear_depth_target(&fr.cb, &dt, gpu.clear);
		if (obs == OBS_HIZ_LIE) {
			/* the HTILE rewritten to "cleared to 0.0" (Z range [0, 0]) while DB_DEPTH_CLEAR stays 1.0 */
			const uint32_t lie = htile == ARIEL_HTILE_TEXTURE ? 3u << 4 | 3u << 6 : 0u;
			ok &= ariel_cmd_fill(&fr.cb, dt.htile_va, dt.htile_bytes, lie, true);
			ok &= ariel_cmd_event_write(&fr.cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
		}
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		if (diag == 5)  /* the same wait after the default state (CONTEXT_CONTROL, CLEAR_STATE) */
			ok &= ariel_cmd_wait_eop(&fr.cb, ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS,
						 RELEASE_MEM_GCR_SEQ | RELEASE_MEM_GCR_GL1_INV | RELEASE_MEM_GCR_GLV_INV |
						 RELEASE_MEM_GCR_GLM_INV | RELEASE_MEM_GCR_GLM_WB, syncw.va);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_depth_target(&fr.cb, &dt);
		if (obs == OBS_ZRANGE_WRONG) {
			const uint32_t zi = dt.db_z_info ^ DB_Z_INFO_ZRANGE_PRECISION;
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_DB_Z_INFO, &zi, 1);
		}
		ok &= ariel_cmd_set_depth_control(&fr.cb, &dc);
		ok &= ariel_cmd_set_vs(&fr.cb, &vs);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		for (unsigned t = 0; t < 2; t++) {
			float args[7];
			memcpy(args, t ? k_tri_b : k_tri_a, 24);
			args[6] = k_z[t];
			ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, args, 28);
			ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, 0);  /* the base vertex (step 5) */
			ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, t ? cb : ca, 16);
			ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		}
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		unsigned ib_dw = fr.cb.cdw;
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: draw frame fence did not signal (GPU hang?)\n", k);
			if (diag >= 1)
				fprintf(stderr, "[diag] the wait dword after the timeout: 0x%08x (0xd1a60000 = never written, "
					"0 = WRITE_DATA only, 1 = RELEASE_MEM wrote)\n", *(volatile uint32_t *)syncw.cpu);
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
		for (uint64_t i = 0; i < region_dw; i++)
			cdiff += cp[i] != img[i];
		if (cdiff && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ in %" PRIu64 " dwords\n", k, cdiff);

		/* ---- color ---- */
		struct result r = res0;
		const uint32_t *ci = img + color_off / 4;
		unsigned row_dw = rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				uint8_t cl = cls[(size_t)y * w + x];
				if (cl == 3)
					continue;
				r.judged++;
				if (row[x] == col[cl]) {
					r.ok++;
				} else {
					r.wrong++;
					if (r.shown++ < 8)
						printf("[px]  (%u, %u): 0x%08x, expected 0x%08x (%s)\n", x, y, row[x], col[cl],
						       cl == 0 ? "clear" : cl == 1 ? "A" : "B");
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				r.pad_bad += row[x] != clear;
		}
		/* ---- guards: before color, between color and depth, after depth ---- */
		uint64_t g1 = count_not(img, g_dw, clear);
		uint64_t g2 = count_not(img + (color_off + rt.size_bytes) / 4, (zoff - color_off - rt.size_bytes) / 4, clear);
		uint64_t g3 = count_not(img + zend / 4, g_dw, clear);
		r.guard_bad = g1 + g2 + g3;
		/* ---- depth histogram (layout independent) ---- */
		const uint32_t *zi = img + zoff / 4;
		uint64_t foreign_first = UINT64_MAX;
		uint32_t foreign_val = 0;
		for (uint64_t i = 0; i < dt.size_bytes / 4; i++) {
			uint32_t v = zi[i];
			for (unsigned half = 0; half < (d16 ? 2u : 1u); half++) {
				uint32_t e = d16 ? (v >> (16 * half)) & 0xFFFFu : v;
				const uint32_t mk = d16 ? (clear >> (16 * half)) & 0xFFFFu : clear;
				r.marker += e == mk;
				unsigned m = e == zword[0] ? 0 : e == zword[1] ? 1 : e == zword[2] ? 2 : 3;
				if (m < 3) {
					r.got[m]++;
				} else {
					if (!r.foreign++)
						foreign_first = i, foreign_val = e;
				}
			}
		}
		bool hist_ok = !r.foreign;
		for (unsigned i = 0; i < 3; i++)
			hist_ok &= r.got[i] >= r.want_min[i] && r.got[i] <= r.want_max[i];
		/* HTILE: the raw surface holds compressed planes and, after a fast clear, the old bytes: the
		 * histogram is printed, not judged; the depth is judged through the texture (--readback). The
		 * fast clear must leave the marker in at least marker_min elements; a full clear in none. */
		bool marker_ok = true;
		if (htile) {
			hist_ok = true;
			marker_ok = fast_clear ? r.marker >= marker_min && marker_min > 0 : r.marker == 0;
			printf("[ht]  iteration %u: raw depth elements holding the frame's fill 0x%08x: %" PRIu64 " (%s %" PRIu64
			       ")%s\n", k, clear, r.marker, fast_clear ? "at least" : "a full clear leaves none of the",
			       fast_clear ? marker_min : nelem, marker_ok ? "  (ok)" : "  (WRONG)");
		}
		printf("[tri] iteration %u: IB %u dwords; color: %" PRIu64 " judged px, %" PRIu64 " right, %" PRIu64
		       " wrong; row padding %" PRIu64 " changed; guards %" PRIu64 " + %" PRIu64 " + %" PRIu64 " changed\n",
		       k, ib_dw, r.judged, r.ok, r.wrong, r.pad_bad, g1, g2, g3);
		printf("[z]   iteration %u: depth histogram clear %" PRIu64 " [%" PRIu64 "..%" PRIu64 "], z_A %" PRIu64
		       " [%" PRIu64 "..%" PRIu64 "], z_B %" PRIu64 " [%" PRIu64 "..%" PRIu64 "], other %" PRIu64 "%s\n", k,
		       r.got[0], r.want_min[0], r.want_max[0], r.got[1], r.want_min[1], r.want_max[1], r.got[2],
		       r.want_min[2], r.want_max[2], r.foreign, hist_ok ? "  (ok)" : "  (WRONG)");
		if (r.foreign)
			printf("[z]   first other value 0x%x at dword %" PRIu64 " of the depth surface\n", foreign_val,
			       foreign_first);
		if (ppm && k == iters - 1) {
			FILE *f = fopen(ppm, "wb");
			if (f) {
				fprintf(f, "P6\n%u %u\n255\n", w, h);
				for (unsigned y = 0; y < h; y++)
					for (unsigned x = 0; x < w; x++) {
						uint32_t v = ci[(uint64_t)y * row_dw + x];
						uint8_t rgb[3] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16) };
						fwrite(rgb, 1, 3, f);
					}
				fclose(f);
				printf("[ppm] wrote %s\n", ppm);
			}
		}
		/* ---- --readback: the depth surface read as a texture, per pixel ---- */
		uint64_t rb_wrong = 0, rb_judged = 0, rb_guard = 0, rb_exact16 = 0;
		if (readback) {
			if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
				rc = 2;
				goto out;
			}
			struct read_args a = { .table = tab.va, .width = w, .height = h };
			bool rok = ariel_cmd_fill(&fr.cb, rbuf.va, rb_bytes + GUARD_BYTES, RB_MARK, true) &&
				   ariel_frame_dispatch(&fr, &cs, &a, sizeof a, (unsigned)(((uint64_t)w * h + RB_WG - 1) / RB_WG), 1, 1);
			ariel_cmd_cs_partial_flush(&fr.cb);
			if (!rok || ariel_ring_submit(&ring, &fr))
				goto out;
			if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
				fprintf(stderr, "[ERROR] iteration %u: readback frame fence did not signal\n", k);
				rc = 2;
				goto out;
			}
			const volatile uint32_t *ro = rbuf.cpu;
			unsigned rshown = 0;
			for (unsigned y = 0; y < h; y++)
				for (unsigned x = 0; x < w; x++) {
					uint32_t v = ro[(uint64_t)y * w + x];
					unsigned zk = zcls[(size_t)y * w + x];
					float f;
					memcpy(&f, &v, 4);
					bool good;
					if (zk < 3) {
						rb_judged++;
						if (d16) {
							good = f >= 0.0f && f <= 1.0f && (uint32_t)lrintf(f * 65535.0f) == zword[zk];
							rb_exact16 += f == (float)zword[zk] / 65535.0f;
						} else {
							good = v == zword[zk];
						}
					} else {        /* unjudged: one of the three values */
						good = false;
						for (unsigned i = 0; i < 3; i++)
							good |= d16 ? (f >= 0.0f && (uint32_t)lrintf(f * 65535.0f) == zword[i]) : v == zword[i];
					}
					if (!good) {
						rb_wrong++;
						if (rshown++ < 6)
							printf("[rb]  (%u, %u): 0x%08x (%g), expected %s 0x%x\n", x, y, v, (double)f,
							       zk < 3 ? (zk == 0 ? "clear" : zk == 1 ? "z_A" : "z_B") : "one of", zk < 3 ? zword[zk] : 0);
					}
				}
			rb_guard = count_not((const uint32_t *)rbuf.cpu + rb_bytes / 4, GUARD_BYTES / 4, RB_MARK);
			printf("[rb]  iteration %u: depth read as a texture: %" PRIu64 " judged px, %" PRIu64 " wrong (of %u x %u)"
			       "%s; output guard %" PRIu64 " changed", k, rb_judged, rb_wrong, w, h, d16 ? " (D16: round(f * 65535) = word)" : " (bit-exact)", rb_guard);
			if (d16)
				printf("; f == word / 65535.0f exactly in %" PRIu64 " of %" PRIu64, rb_exact16, rb_judged);
			printf("\n");
		}
		bool rb_ok = !readback || (!rb_wrong && !rb_guard && rb_judged);

		bool pixels_ok = r.judged && r.ok == r.judged;
		bool bounds_ok = !r.pad_bad && !r.guard_bad && !rb_guard;
		if (obs) {
			/* recorded, not judged: how many judged pixels the draws changed, and what the texture
			 * read gives for the judged pixels */
			uint64_t drawn = 0;
			for (unsigned y = 0; y < h; y++)
				for (unsigned x = 0; x < w; x++)
					drawn += cls[(size_t)y * w + x] != 3 && ci[(uint64_t)y * row_dw + x] != clear;
			printf("[obs] iteration %u:%s: %" PRIu64 " of %" PRIu64 " judged pixels drawn by A or B (the model with "
			       "the run's state: %" PRIu64 "); texture read: %" PRIu64 " of %" PRIu64 " judged pixels as the model\n",
			       k, k_obs[obs], drawn, r.judged, r.col_count[1] + r.col_count[2], readback ? rb_judged - rb_wrong : 0,
			       readback ? rb_judged : 0);
			guard_iters += !bounds_ok;
		} else if (ctl == CTL_NONE) {
			bad_iters += !(pixels_ok && hist_ok && rb_ok && marker_ok);
			guard_iters += !bounds_ok;
		} else {
			/* the depth fill left out: guards stay, colors may even look right; the histogram must not.
			 * linear-desc: the draw is right (color, histogram), only the per-pixel readback fails.
			 * full-clear: the image and the texture read are right, only the marker is gone */
			bool seen = ctl == CTL_NO_DEPTH_CLEAR ? !hist_ok :
				    ctl == CTL_LINEAR_DESC ? (pixels_ok && hist_ok && rb_wrong > 0) :
				    ctl == CTL_FULL_CLEAR ? (pixels_ok && rb_ok && r.marker < marker_min) :
				    (!pixels_ok || !hist_ok);
			ctl_seen += bounds_ok && seen;
		}
	}
	if (obs) {
		printf("[obs] recorded%s, guards %s\n", k_obs[obs], guard_iters ? "CHANGED" : "intact");
		rc = guard_iters ? 5 : 0;
		goto out;
	}
	if (ctl != CTL_NONE) {
		bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control: the checks saw the planted defect in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] depth correct in all %u iterations: every judged pixel has the simulated color, the depth "
		       "histogram is within its bounds with no other value, padding and guards intact, direct read = "
		       "GPU copy\n", iters);
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;

out:
	free(zcls);
	free(cls);
	free(img);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram2);
	ariel_heap_destroy(&readback_heap);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
