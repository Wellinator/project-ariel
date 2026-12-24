// SPDX-License-Identifier: MIT
/*
 * Project Ariel - does the BC-250's gfx1013 execute image_bvh_intersect_ray (32-bit node pointer,
 * non-a16) as Mesa and LLVM define it? One compute dispatch, a tiny BVH, rays with known answers,
 * the result dwords compared with a CPU reference. Plan: tests/plans/graphics-bvh.tests.
 *
 *   bvh_test [--blob FILE] [--control copy | moved]
 *   bvh_test --ref-only            (CPU only: the reference against the hand-derived answers)
 *
 * Why: Mesa 26.2.6 src/amd/common/ac_gpu_info.c:340-341 ("GFX1013 is GFX10 plus ray tracing
 * instructions") sets has_image_bvh_intersect_ray on CHIP_GFX1013; never measured on this board.
 *
 * The instruction (tests/graphics/bvh/bvh_ray.s): MIMG opcode 0xe6 on GFX10 (LLVM llvmorg-22.1.8
 * MIMGInstructions.td:1806 mimgopc<0x19, 0x19, 0xe6>; Mesa aco_opcodes.py:1912 gfx10=0xe6), op{7}
 * in word 0 bit 0 and op{6-0} in [24:18] (SIInstrFormats.td MIMGe_gfx10). llvm-mc -mcpu=gfx1013:
 * image_bvh_intersect_ray v[16:19], v[4:14], s[4:7] = 0xf1989f01 0x00011004 (gfx1012 refuses it).
 * Address operand, 11 dwords: node_ptr, ray_extent, ray_origin xyz, ray_dir xyz, ray_inv_dir xyz
 * (LLVM SIISelLowering.cpp, the amdgcn_image_bvh_intersect_ray lowering). Result: 4 dwords.
 *
 * The BVH, all values from RADV's gfx10.3 format (Mesa 26.2.6 src/amd/vulkan/bvh/):
 *   node id = (byte address >> 3) | type, type in bits [2:0]: bvh_helpers.h:27-30 pack_node_id,
 *     :15-18 id_to_offset; types triangle 0, box32 5: bvh_defines.h:12,14. The 32-bit form takes
 *     the node pointer as one dword; with the descriptor's base 0 (RADV's) it reaches byte
 *     addresses below 2^35, so the BVH must sit below 32 GiB (the board's ordinary heaps are at
 *     0x1_xxxxxxxx, heap.h): the program refuses (exit 1) any other address. RADV itself only uses
 *     the 64-bit form (radv_nir_rt_common.c:1012); how the hardware adds a non-zero descriptor base
 *     to a 32-bit pointer is not documented in Mesa and is not exercised here.
 *   box32 node, 128 bytes: children[4] (u32 ids), coords[4] {min xyz, max xyz} (f32), flags,
 *     reserved[3]: bvh_defines.h:142-148. An unused child: id 0xffffffff (RADV_BVH_INVALID_NODE,
 *     bvh_defines.h:151; encode.comp:129-130) with every coordinate NaN (encode.comp:261-265).
 *     flags 0 (gfx10.3 RADV writes per-child opacity bits there, encode.comp:279; the GFX10
 *     traversal never reads them back for this test's purpose).
 *   triangle node, 64 bytes: coords[3][3] (f32), reserved[3], triangle_id, geometry_id_and_flags,
 *     reserved2, id: bvh_defines.h:93-101; id = 9, RADV's barycentrics_control for a non-opaque
 *     triangle (encode.h:51-60).
 *   Descriptor: RADV's for GFX10 without bvh8 (radv_nir_rt_common.c:573-620 create_bvh_descriptor):
 *     dword0 0, dword1 bit 31 (box_sort_enable, bit 63), dword2 0xffffffff and dword3 0x3ff (size
 *     2^42 - 1), dword3 bit 24 (triangle_return_mode, bit 120: "Return IJ for triangles") and bit 31
 *     (unnamed in Mesa). = { 0x00000000, 0x80000000, 0xffffffff, 0x810003ff }.
 *
 * Result semantics (the reference), as RADV reads them:
 *   box node: the 4 child ids of the children the ray's slab interval hits, nearest first, then
 *     0xffffffff: RADV's software fallback intersect_ray_amd_software_box
 *     (radv_nir_rt_common.c:81-188: hit if tmax >= max(0, tmin) and tmin < ray_extent, NaN min.x =
 *     inactive, a sorting network on tmin) is what the traversal uses instead of the instruction
 *     when the chip has none, so the two must agree. Judged bit for bit.
 *   triangle node: dwords {t_num, t_denom, i_num, j_num} (floats); the hit distance is
 *     t_num / t_denom and the barycentrics i_num / t_denom, j_num / t_denom
 *     (radv_nir_rt_common.c:628-631 and :662, insert_traversal_triangle_case); a hit is
 *     t < ray_extent (:635; RADV also checks tmin < t itself in the triangle case). The raw dwords of a hit or a miss
 *     are not documented, so they are reported and judged only through these ratios.
 *     Tolerance 1e-4 on t and on each barycentric: the reference is computed in double; the
 *     hardware works in f32 (unit roundoff 6e-8) on coordinates up to 6 with ~10 dependent
 *     operations, so a correct result is within ~6 * 10 * 6e-8 = 4e-6 of it; 1e-4 is 25 times
 *     that; the planted defect turns hits into misses.
 *
 * Rays (lane i = ray i; lanes 6..63 repeat ray 0; dir (0.01, 0.02, 1) for every ray, inv_dir
 * its f32 reciprocal, so no component is 0 or infinite):
 *   0 box   origin (-0.5, 0, 0), extent 100: hits child 0 only              -> { tri, ~0, ~0, ~0 }
 *   1 box   origin (0.75, 0, 0), extent 100: child 1 at t 2, child 0 at 4    -> { box2, tri, ~0, ~0 }
 *   2 box   origin (5, 5, 0), extent 100: misses every child                -> { ~0, ~0, ~0, ~0 }
 *   3 tri   origin (-0.5, -0.5, 0), extent 100: hits at t 5, I 0.275, J 0.3
 *   4 tri   origin (0.9, 0.9, 0), extent 100: misses (I + J = 1.975)
 *   5 box   as ray 1 with extent 3: child 0 (tmin 4) is past the extent      -> { box2, ~0, ~0, ~0 }
 *
 * Cases:
 *   --control copy   the shader skips the instruction and stores each record's first 4 dwords:
 *                    the dispatch, loads, stores and readback work without the instruction. Must
 *                    pass (exit 0) before anything else is judged.
 *   (none)           the instruction runs: exit 0 = every lane matches the reference.
 *   --control moved  the GPU's copy of the BVH has the triangle and child 0's box moved +3 in x
 *                    (the reference is not): rays 0, 1 and 3 must differ. Exit 0 = seen.
 *
 * Exit codes: 0 matches (a control: its defect seen), 1 setup error / nothing ran, 2 fence did
 * not signal (the wave did not finish: a GPU hang; an SSH drop is the same answer), 3 executes
 * but differs (a control: its defect not seen), 5 guard corrupted (a write outside the output).
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"

#define BLOB_DEFAULT    "tests/graphics/bvh_ray.asb"
#define MARK            0x6A6A6A6Au
#define GUARD_BYTES     4096u
#define TIMEOUT_NS      3000000000ull
#define LANES           64u
#define NRAYS           6u
#define INVALID         0xffffffffu     /* RADV_BVH_INVALID_NODE, bvh_defines.h:151 */
#define TYPE_TRIANGLE   0u              /* bvh_defines.h:12 */
#define TYPE_BOX32      5u              /* bvh_defines.h:14 */
#define TOL             1e-4

/* bvh_defines.h:142-148 (Mesa, Copyright © 2021 Bas Nieuwenhuizen, MIT: THIRD-PARTY.md) */
struct box32_node {
	uint32_t children[4];
	float coords[4][6];             /* min xyz, max xyz */
	uint32_t flags;
	uint32_t reserved[3];
};
_Static_assert(sizeof(struct box32_node) == 128, "radv_bvh_box32_node");

/* bvh_defines.h:93-101 (the same) */
struct triangle_node {
	float coords[3][3];
	uint32_t reserved[3];
	uint32_t triangle_id;
	uint32_t geometry_id_and_flags;
	uint32_t reserved2;
	uint32_t id;
};
_Static_assert(sizeof(struct triangle_node) == 64, "radv_bvh_triangle_node");

/* The BVH's bytes (offsets 64-byte aligned, so bits [2:0] of an id are free for the type). */
#define OFF_ROOT        0u
#define OFF_BOX2        128u
#define OFF_TRI         256u
#define BVH_BYTES       320u

struct ray_rec {                        /* bvh_ray.s: 64 bytes a lane, v[4:14] */
	uint32_t node;
	float extent;
	float origin[3], dir[3], inv_dir[3];
	uint32_t pad[5];
};
_Static_assert(sizeof(struct ray_rec) == 64, "ray record");

struct bvh_args {                       /* bvh_ray.json */
	uint64_t rays;
	uint64_t out;
	uint32_t desc[4];
	uint32_t mode;
	uint32_t pad;
} __attribute__((packed));
_Static_assert(sizeof(struct bvh_args) == 40, "bvh_ray.json args");

/* RADV's descriptor for GFX10, no bvh8 (radv_nir_rt_common.c:573-620) */
static const uint32_t RADV_DESC[4] = {
	0u,
	1u << (63 - 32),                                /* box_sort_enable */
	(uint32_t)(((1ull << 42) - 1) & 0xffffffffu),   /* size (2^42 - 1), low */
	(uint32_t)(((1ull << 42) - 1) >> 32) | (1u << (120 - 96)) | (1u << 31),
};

static const float TRI[3][3] = { { -1, -1, 5 }, { 1, -1, 5 }, { -1, 1, 5 } };
static const float BOX_TRI[6] = { -1, -1, 4, 1, 1, 6 };        /* child 0: around the triangle */
static const float BOX_2[6] = { 0.5f, -1, 2, 3, 1, 3 };         /* child 1: nearer, x >= 0.5 */
static const float DIR[3] = { 0.01f, 0.02f, 1.0f };

struct ray_def { bool tri; float ox, oy, extent; };
static const struct ray_def RAYS[NRAYS] = {
	{ false, -0.5f, 0, 100 }, { false, 0.75f, 0, 100 }, { false, 5, 5, 100 },
	{ true, -0.5f, -0.5f, 100 }, { true, 0.9f, 0.9f, 100 }, { false, 0.75f, 0, 3 },
};

/* Builds the BVH at byte address va (moved: the triangle and child 0's box +3 in x). */
static void build_bvh(uint8_t *p, uint64_t va, bool moved)
{
	memset(p, 0, BVH_BYTES);
	const uint32_t tri_id = (uint32_t)((va + OFF_TRI) >> 3) | TYPE_TRIANGLE;
	const uint32_t box2_id = (uint32_t)((va + OFF_BOX2) >> 3) | TYPE_BOX32;
	const float dx = moved ? 3.0f : 0.0f;
	struct box32_node root = { .children = { tri_id, box2_id, INVALID, INVALID } };
	memcpy(root.coords[0], BOX_TRI, sizeof BOX_TRI);
	root.coords[0][0] += dx;
	root.coords[0][3] += dx;
	memcpy(root.coords[1], BOX_2, sizeof BOX_2);
	for (unsigned i = 2; i < 4; i++)
		for (unsigned c = 0; c < 6; c++)
			root.coords[i][c] = NAN;
	memcpy(p + OFF_ROOT, &root, sizeof root);
	/* box 2: a valid node with no children (never visited: only its id is a result) */
	struct box32_node b2 = { .children = { INVALID, INVALID, INVALID, INVALID } };
	for (unsigned i = 0; i < 4; i++)
		for (unsigned c = 0; c < 6; c++)
			b2.coords[i][c] = NAN;
	memcpy(p + OFF_BOX2, &b2, sizeof b2);
	struct triangle_node t = { .triangle_id = 0, .geometry_id_and_flags = 0, .id = 9 };
	memcpy(t.coords, TRI, sizeof TRI);
	for (unsigned v = 0; v < 3; v++)
		t.coords[v][0] += dx;
	memcpy(p + OFF_TRI, &t, sizeof t);
}

static void make_rays(struct ray_rec *r, uint64_t va)
{
	const uint32_t root_id = (uint32_t)((va + OFF_ROOT) >> 3) | TYPE_BOX32;
	const uint32_t tri_id = (uint32_t)((va + OFF_TRI) >> 3) | TYPE_TRIANGLE;
	for (unsigned i = 0; i < LANES; i++) {
		const struct ray_def *d = &RAYS[i < NRAYS ? i : 0];
		memset(&r[i], 0, sizeof r[i]);
		r[i].node = d->tri ? tri_id : root_id;
		r[i].extent = d->extent;
		r[i].origin[0] = d->ox;
		r[i].origin[1] = d->oy;
		r[i].origin[2] = 0;
		for (unsigned c = 0; c < 3; c++) {
			r[i].dir[c] = DIR[c];
			r[i].inv_dir[c] = 1.0f / DIR[c];
		}
	}
}

/* --- the reference --- */
struct ref {
	bool tri;
	uint32_t ids[4];                /* box */
	bool hit;                       /* triangle */
	double t, i, j;
};

static struct ref ref_box(const struct ray_rec *r, const struct box32_node *n)
{
	struct ref out = { .tri = false, .ids = { INVALID, INVALID, INVALID, INVALID } };
	double dist[4] = { INFINITY, INFINITY, INFINITY, INFINITY };
	for (unsigned k = 0; k < 4; k++) {
		if (isnan(n->coords[k][0]))
			continue;
		double tmin = -INFINITY, tmax = INFINITY;
		for (unsigned c = 0; c < 3; c++) {
			double b0 = ((double)n->coords[k][c] - r->origin[c]) * r->inv_dir[c];
			double b1 = ((double)n->coords[k][3 + c] - r->origin[c]) * r->inv_dir[c];
			tmin = fmax(tmin, fmin(b0, b1));
			tmax = fmin(tmax, fmax(b0, b1));
		}
		if (tmax >= fmax(0.0, tmin) && tmin < r->extent) {
			out.ids[k] = n->children[k];
			dist[k] = tmin;
		}
	}
	for (unsigned a = 0; a < 4; a++)        /* stable selection sort on the distance */
		for (unsigned b = a + 1; b < 4; b++)
			if (dist[b] < dist[a]) {
				double td = dist[a]; dist[a] = dist[b]; dist[b] = td;
				uint32_t ti = out.ids[a]; out.ids[a] = out.ids[b]; out.ids[b] = ti;
			}
	return out;
}

/* Moller-Trumbore in double: hit point = (1 - i - j) A + i B + j C, the barycentric convention
 * RADV hands on (radv_nir_rt_common.c:675: barycentrics = result.zw / result.y). */
static struct ref ref_tri(const struct ray_rec *r, const struct triangle_node *n)
{
	struct ref out = { .tri = true };
	double e1[3], e2[3], s[3], p[3], q[3];
	for (unsigned c = 0; c < 3; c++) {
		e1[c] = (double)n->coords[1][c] - n->coords[0][c];
		e2[c] = (double)n->coords[2][c] - n->coords[0][c];
		s[c] = (double)r->origin[c] - n->coords[0][c];
	}
	const double d[3] = { r->dir[0], r->dir[1], r->dir[2] };
	p[0] = d[1] * e2[2] - d[2] * e2[1];
	p[1] = d[2] * e2[0] - d[0] * e2[2];
	p[2] = d[0] * e2[1] - d[1] * e2[0];
	const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
	if (det == 0)
		return out;
	out.i = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) / det;
	q[0] = s[1] * e1[2] - s[2] * e1[1];
	q[1] = s[2] * e1[0] - s[0] * e1[2];
	q[2] = s[0] * e1[1] - s[1] * e1[0];
	out.j = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
	out.t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
	out.hit = out.i >= 0 && out.j >= 0 && out.i + out.j <= 1 && out.t >= 0 && out.t < r->extent;
	return out;
}

static struct ref reference(const struct ray_rec *r, const uint8_t *bvh, uint64_t va)
{
	const uint64_t at = ((uint64_t)(r->node & ~7u) << 3) - va;
	if ((r->node & 7u) == TYPE_TRIANGLE)
		return ref_tri(r, (const struct triangle_node *)(bvh + at));
	return ref_box(r, (const struct box32_node *)(bvh + at));
}

static float f32(uint32_t u)
{
	float f;
	memcpy(&f, &u, 4);
	return f;
}

/* One lane against its reference; prints a line when verbose or wrong. Returns true if it matches. */
static bool judge(unsigned lane, const struct ref *ref, const uint32_t *o, bool verbose)
{
	bool ok;
	char got[160];
	snprintf(got, sizeof got, "0x%08x 0x%08x 0x%08x 0x%08x", o[0], o[1], o[2], o[3]);
	if (!ref->tri) {
		ok = !memcmp(o, ref->ids, 16);
		if (verbose || !ok)
			printf("[%s] lane %2u box : got %s  ref 0x%08x 0x%08x 0x%08x 0x%08x\n", ok ? "ok" : "DIFF", lane, got,
			       ref->ids[0], ref->ids[1], ref->ids[2], ref->ids[3]);
		return ok;
	}
	const double t = (double)f32(o[0]) / f32(o[1]), i = (double)f32(o[2]) / f32(o[1]),
		     j = (double)f32(o[3]) / f32(o[1]);
	const bool hit = t < RAYS[lane < NRAYS ? lane : 0].extent;     /* RADV: t < tmax (the caller adds tmin) */
	if (ref->hit)
		ok = hit && fabs(t - ref->t) <= TOL && fabs(i - ref->i) <= TOL && fabs(j - ref->j) <= TOL;
	else
		ok = !hit;
	if (verbose || !ok)
		printf("[%s] lane %2u tri : got %s = t %.7g I %.7g J %.7g (%s, denominator %s)  ref %s t %.7g I %.7g J %.7g\n",
		       ok ? "ok" : "DIFF", lane, got, t, i, j, hit ? "hit" : "no hit", f32(o[1]) > 0 ? "> 0" : "<= 0",
		       ref->hit ? "hit" : "no hit", ref->t, ref->i, ref->j);
	return ok;
}

/* --ref-only: the reference against the answers derived by hand in the header. */
static int ref_only(void)
{
	static uint8_t bvh[BVH_BYTES];
	static struct ray_rec rays[LANES];
	const uint64_t va = 0x100000000ull;     /* any 64-byte aligned address below 2^35 */
	build_bvh(bvh, va, false);
	make_rays(rays, va);
	const uint32_t tri = (uint32_t)((va + OFF_TRI) >> 3), box2 = (uint32_t)((va + OFF_BOX2) >> 3) | TYPE_BOX32;
	const uint32_t want[NRAYS][4] = {
		{ tri, INVALID, INVALID, INVALID }, { box2, tri, INVALID, INVALID },
		{ INVALID, INVALID, INVALID, INVALID }, { 0 }, { 0 }, { box2, INVALID, INVALID, INVALID },
	};
	unsigned bad = 0;
	for (unsigned k = 0; k < NRAYS; k++) {
		struct ref r = reference(&rays[k], bvh, va);
		if (!r.tri) {
			bad += !!memcmp(r.ids, want[k], 16);
		} else if (k == 3) {
			/* the f32 inputs: origin -0.5, dir 0.01f / 0.02f; t = 5 exactly (z), I, J by hand */
			bad += !(r.hit && fabs(r.t - 5) < 1e-6 && fabs(r.i - 0.275) < 1e-6 && fabs(r.j - 0.3) < 1e-6);
		} else {
			bad += r.hit;
		}
		printf("[ref] ray %u: %s\n", k, r.tri ? (r.hit ? "triangle hit" : "triangle miss") : "box");
	}
	/* control: the moved BVH must change rays 0, 1 and 3 against this reference (ray 5 already
	 * culls child 0 by its extent) */
	static uint8_t moved[BVH_BYTES];
	build_bvh(moved, va, true);
	unsigned seen = 0;
	for (unsigned k = 0; k < NRAYS; k++) {
		struct ref a = reference(&rays[k], bvh, va), b = reference(&rays[k], moved, va);
		bool differ = a.tri ? a.hit != b.hit : !!memcmp(a.ids, b.ids, 16);
		seen += differ && (k == 0 || k == 1 || k == 3);
	}
	printf("[ref] %u of %u rays as derived by hand; the moved BVH changes %u of the 3 rays it must\n",
	       NRAYS - bad, NRAYS, seen);
	return bad || seen != 3 ? 3 : 0;
}

int main(int argc, char **argv)
{
	const char *blob_path = BLOB_DEFAULT;
	enum { CTL_NONE, CTL_COPY, CTL_MOVED } ctl = CTL_NONE;
	bool refonly = false, bad = false;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "control", required_argument, 0, 'c' },
		{ "ref-only", no_argument, 0, 'r' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'c':
			if (!strcmp(optarg, "copy"))
				ctl = CTL_COPY;
			else if (!strcmp(optarg, "moved"))
				ctl = CTL_MOVED;
			else
				bad = true;
			break;
		case 'r': refonly = true; break;
		default: bad = true;
		}
	}
	if (bad || optind != argc) {
		printf("usage: %s [--blob FILE] [--control copy|moved] | --ref-only\n", argv[0]);
		return 1;
	}
	if (refonly)
		return ref_only();

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;

	static uint32_t blob[16384];
	FILE *bf = fopen(blob_path, "rb");
	if (!bf) {
		perror(blob_path);
		goto out;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_cs cs;
	char err[256] = "";
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
		goto out;
	}
	if (cs.wave32 || cs.abi.num_user != 7 || cs.abi.arg_bytes != sizeof(struct bvh_args) || cs.block[0] != LANES ||
	    cs.block[1] != 1 || cs.block[2] != 1) {
		fprintf(stderr, "[error] %s is not a bvh_ray.s blob (wave64, 64x1x1, 7 user entries, 40-byte args)\n",
			blob_path);
		goto out;
	}

	struct ariel_alloc bvh_mem, ray_mem, out_mem;
	if (!ariel_heap_alloc(&upload, BVH_BYTES, 256, &bvh_mem) ||
	    !ariel_heap_alloc(&upload, LANES * sizeof(struct ray_rec), 256, &ray_mem) ||
	    !ariel_heap_alloc(&readback, LANES * 16 + GUARD_BYTES, 1 << 16, &out_mem))
		goto out;
	if (bvh_mem.va + BVH_BYTES > (1ull << 35) || bvh_mem.va & 63) {
		fprintf(stderr, "[error] BVH at 0x%" PRIx64 ": the 32-bit node form with base 0 needs a 64-byte "
			"aligned address below 2^35: nothing ran\n", bvh_mem.va);
		goto out;
	}
	/* the reference's copy (never moved) and the GPU's copy */
	static uint8_t ref_bvh[BVH_BYTES];
	build_bvh(ref_bvh, bvh_mem.va, false);
	build_bvh(bvh_mem.cpu, bvh_mem.va, ctl == CTL_MOVED);
	struct ray_rec *rays = ray_mem.cpu;
	make_rays(rays, bvh_mem.va);
	printf("[cfg] BVH at 0x%" PRIx64 ": root box32 id 0x%08x, box 2 id 0x%08x, triangle id 0x%08x%s\n",
	       bvh_mem.va, rays[0].node, (uint32_t)((bvh_mem.va + OFF_BOX2) >> 3) | TYPE_BOX32, rays[3].node,
	       ctl == CTL_MOVED ? "  (control moved: GPU copy has the triangle and child 0 +3 in x)" : "");
	printf("[cfg] descriptor 0x%08x 0x%08x 0x%08x 0x%08x (RADV's, GFX10); mode %s\n", RADV_DESC[0], RADV_DESC[1],
	       RADV_DESC[2], RADV_DESC[3], ctl == CTL_COPY ? "copy (instruction skipped)" : "image_bvh_intersect_ray");

	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	struct ariel_frame fr;
	if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	ariel_cmd_fill(&fr.cb, out_mem.va, LANES * 16 + GUARD_BYTES, MARK, true);
	struct bvh_args a = { .rays = ray_mem.va, .out = out_mem.va, .mode = ctl == CTL_COPY };
	memcpy(a.desc, RADV_DESC, sizeof a.desc);
	if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, 1, 1, 1))
		goto out;
	ariel_cmd_cs_partial_flush(&fr.cb);
	if (ariel_ring_submit(&ring, &fr))
		goto out;
	if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[error] the fence did not signal in %llu ms: the wave did not finish\n",
			TIMEOUT_NS / 1000000ull);
		rc = 2;
		goto out;
	}

	const uint32_t *o = out_mem.cpu;
	unsigned guard_bad = 0;
	for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
		guard_bad += o[LANES * 4 + i] != MARK;
	if (guard_bad)
		fprintf(stderr, "[ERROR] %u guard dwords changed: a write outside the output\n", guard_bad);

	unsigned wrong = 0, unwritten = 0;
	for (unsigned l = 0; l < LANES; l++) {
		const uint32_t *ol = o + 4 * l;
		unwritten += ol[0] == MARK && ol[1] == MARK && ol[2] == MARK && ol[3] == MARK;
		if (ctl == CTL_COPY) {
			bool ok = !memcmp(ol, &rays[l], 16);
			wrong += !ok;
			if (!ok || l < NRAYS)
				printf("[%s] lane %2u copy: got 0x%08x 0x%08x 0x%08x 0x%08x\n", ok ? "ok" : "DIFF", l, ol[0],
				       ol[1], ol[2], ol[3]);
			continue;
		}
		struct ref r = reference(&rays[l], ref_bvh, bvh_mem.va);
		wrong += !judge(l, &r, ol, l < NRAYS);
	}
	printf("[result] %u of %u lanes differ from the reference, %u lanes unwritten\n", wrong, LANES, unwritten);
	if (guard_bad)
		rc = 5;
	else if (ctl == CTL_MOVED)
		rc = wrong ? 0 : 3;
	else
		rc = wrong ? 3 : 0;
	if (ctl == CTL_MOVED)
		printf("[control] moved: %s\n", wrong ? "the checks saw the planted defect" : "NOT SEEN");
	else if (!rc)
		printf("[ok] %s\n", ctl == CTL_COPY ? "dispatch, loads, stores and readback work without the instruction"
						    : "image_bvh_intersect_ray matches the reference on every lane");

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
