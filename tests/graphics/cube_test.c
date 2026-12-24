// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 5c: the textured cube with depth, offscreen on the board.
 *
 *   cube_test [--size WxH] [--iters N] [--cull back|none] [--index 16|32] [--vertex-offset 0|24]
 *             [--bgra] [--poses K,K,... | --spread N] [--ref-only] [--index-packet] [--grid 1..4]
 *             [--control cull-front|nocull-nodepth|index|no-vertex-offset|stride|records12|rgba-ref|
 *                        index-nopacket|index-packet16|index-last-subgroup|grid-uv]
 *             [--vs cube_vs.asb] [--ps tri_tex_fs.asb] [--read-cs depth_read.asb] [--ppm FILE]
 *             [--htile none|texture]
 *
 * The SDK draws a cube as a game would (sdk/PROPOSAL-cube.md): 24 vertices (position vec3 + uv
 * vec2, stride 20) in one vertex buffer whose V# (ariel_desc_vertex_buffer) sits in the VS's
 * vertex buffer table (VB_TABLE32), 36 indices (ariel_cmd_set_index_size + ariel_cmd_draw_index),
 * the 4x4 matrix in a uniform buffer bound in the VS's own resource table (binding 2), back faces
 * culled (ariel_primitive_setup), D32 depth LESS with writes, the step 4b pixel shader
 * (tri_tex.frag: texture + sampler through its table). Render node, no screen, no sudo (gfx-ok).
 *
 * Scene: a cube of half-size 0.49 at distance 2.15 under a perspective projection (vertical field
 * of view 70 degrees, near 0.5, far 10): its vertices have w from 1.30 to 3.00, so PERSP_CENTER
 * really corrects. A convex cube seen from outside shows at most three faces: even iterations show
 * three, odd iterations the other three (the model turned by 180 degrees), so two iterations sample
 * all six. Each face samples its own 4x4 region of a 24x4 texture (nearest, clamp): a checker of
 * two colors unique to the face.
 *
 * Reference per pixel (double precision, from the same float matrix and vertices the GPU gets):
 * the viewport transform of ariel_cmd_set_viewport(), each triangle's edges as unit-normal lines
 * (tri_ref.h), Vulkan's facing rule (the signed area in framebuffer coordinates, positive =
 * counterclockwise = front), the depth test LESS between the triangles that cover a pixel,
 * perspective-correct uv (screen-space barycentrics weighted by 1/w), the texel, its face color.
 * Tolerance, derived and the same for every boundary on the screen: a pixel is judged only if its
 * center is at least TRI_EDGE_EPS (1/32 px) from every projected triangle edge AND from every
 * projected checker line. A checker line (u * 24 or v * 4 an integer) of a planar face under a
 * perspective map is a straight line on the screen, so its distance is |U - round(U)| / |grad U|
 * (first order; the map is smooth inside a face). The 1/32 px band is the steps 1-4 edge band: it
 * covers the hardware's vertex snapping (at most 1/512 px at 1/256 px precision) 16 times over. The
 * FP32 interpolation error of u / w and 1 / w (a few ulps of terms below 1, a few 1e-7 texels) is far
 * below that band; the test prints both. Every judged pixel must be exactly its texel's color (the
 * RGBA8 -> FP16 -> UNORM8 round trip is exact, step 4b). Outside the cube: the clear color exactly.
 *
 * Depth, per pixel, through step 4c (depth_read.asb reads the D32 target as a texture): a pixel at
 * least 1/32 px from every edge of the triangles that can cover it must hold the reference's z / w
 * (screen-linear plane of the window z) within |grad z| / 32 + 2^-20 (the same 1/32 px of vertex
 * snapping, plus 16 ulps of a z below 1 for the hardware's FP32 plane interpolation); the largest
 * error seen and the bound are printed. Outside the cube: the clear value 1.0 exactly.
 *
 * Variants (same expected image): --cull none (the depth test hides the back faces),
 * --index 32 (32-bit indices), --vertex-offset 24 (the vertices copied 24 slots later in a buffer
 * of 48 whose first 24 are zero, ariel_cmd_set_vertex_offset(24)).
 *
 * The screen's configuration (step 5d, offscreen): --bgra draws into a B8G8R8A8_UNORM target, the
 * scanout's byte order (as tri_test --bgra, cube_kms): every judged cube pixel must then hold its
 * texel with bytes B, G, R, A (cube_bgra()); the clear is a CP DMA fill of raw dwords in both
 * formats. --poses K,K,... draws the poses of cube_kms's rotation (frame K of cube_frame_matrix(),
 * cube_ref.h; K below CUBE_POSES = 1440) instead of the two fixed ones, iteration i the pose
 * K[i % n]; --spread N takes N poses evenly spaced over the 1440. With either, --iters defaults to
 * the number of poses, and "all six faces judged" is not required (a pose list may show fewer).
 * --ref-only: no device; the reference of every iteration (setup and per pixel) and its statistics,
 * for make check.
 *
 * The PS5's index-size packet against RADV's register write (docs/PS5-ALIGNMENT.md, "Indexed
 * draws"; the board's proof that the two leave the same state, run 20261105-123435-phase3-idxtype,
 * on which sdk/PROPOSAL-index-type.md stands): --index-packet draws 32-bit indices whose size is
 * set ONLY by the INDEX_TYPE packet: VGT_INDEX_TYPE written as 16-bit the way RADV writes it
 * (SET_UCONFIG_REG_INDEX, index 2), then a raw INDEX_TYPE packet with 32 bits, then the draw. The
 * image is right only if the packet sets the index size on this firmware. Its plan is
 * tests/plans/graphics-idxtype.tests. Packet: header PKT3(INDEX_TYPE 0x2A, count 0), body VGT_INDEX_16 0
 * / VGT_INDEX_32 1 ([M-SID] sid.h PKT3_INDEX_TYPE "GFX6-8", [K-NVD] nvd.h, RADV radv_cmd_buffer.c
 * below GFX9: radeon_emit(PKT3(PKT3_INDEX_TYPE, 0, 0)), radeon_emit(index_type); Kyty: the PS5's
 * DcbSetIndexSize writes the same two dwords, level 3).
 * Since sdk/PROPOSAL-index-type.md (option A) ariel_cmd_set_index_size() emits that packet itself
 * (every other case of this test draws through it), so in these three cases the test writes both
 * forms with its own dwords, after the SDK call (still needed: the recorder refuses a draw_index
 * without it): the register write the SDK emitted when the proof ran (emit_index_type_register(),
 * the dwords of RADV's IB), then the packet (emit_index_type_packet()). The state the draw sees
 * is the one of that run: the register, then the packet or none.
 * More than one NGG subgroup (--grid N): the same cube with each face cut into N x N quads
 * (build_cube_mesh(), cube_ref.h): with N = 4, 150 vertices, 192 triangles, 576 indices. The NGG
 * default puts at most 64 primitives in a subgroup (GE_CNTL PRIM_GRP_SIZE 64), RADV's configuration
 * 128, so the draw needs three subgroups on the default and two on RADV's; the triangle list is
 * rotated by half a face so that both boundaries (draw triangles 64 and 128) fall inside a face and
 * the next subgroup uses vertices the previous one used too. The surface and the uv are the cube's,
 * so the expected colors and depths are the same; the reference is built from the mesh actually
 * drawn (its 192 triangles, each one's edges 1/32 px wide as above, so pixels along the quads'
 * diagonals are not judged either). The log adds the judged pixels per range of 64 draw
 * triangles; over the two default iterations all six faces, and so all three ranges, are judged.
 * --ref-only --grid N also compares the mesh's reference with the plain cube's at every pixel
 * both judge: same class, same face, same color, depths within the sum of the two bounds; a
 * disagreement is a mesh-construction error (exit 3).
 * Controls (exit 0 only if the checks see the defect):
 *   cull-front        the inner faces are drawn: every judged pixel of the cube has another face's color
 *   nocull-nodepth    no culling and no depth test: back faces drawn later overwrite front ones
 *   index             one index of the most covered triangle points at another face's vertex
 *   no-vertex-offset  the vertices 24 slots later, ariel_cmd_set_vertex_offset() not called (s1 = 0)
 *   stride            the V#'s stride 24 instead of 20 (written past ariel_vertex_table_put(), which
 *                     refuses it): wrong geometry
 *   records12         NUM_RECORDS 12: vertices 12..23 are out of bounds (OOB_SELECT structured reads
 *                     0): the faces they belong to collapse; observed and recorded
 *   rgba-ref          (implies --bgra) the target B8G8R8A8, the cube judged in R8G8B8A8 byte order: a
 *                     B8G8R8A8 target that stored R first would pass it. Not every texel color tells
 *                     the two apart: 3 of the 12 have R == B (-Y's 0x602060, both of -Z: 0xA0A0A0,
 *                     0x305030). Seen only if the wrong cube pixels are exactly the judged ones whose
 *                     color has R != B (at least one), and nothing outside the cube is wrong
 *   index-nopacket    32-bit indices, the register written as 16-bit, no packet after it: the
 *                     indices read as 16-bit (triangles of vertices 0, 0, 1, ...: collapsed). Shows
 *                     that a right image under --index-packet comes from the packet
 *   index-packet16    32-bit indices, the register written as 32-bit, then the packet with 16 bits:
 *                     wrong only if the packet overrides the register (the other direction)
 *   index-last-subgroup  (--grid 4) as index, but on the most covered triangle among draw triangles
 *                     128 and later: the last subgroup on both NGG configurations. Shows the
 *                     checks see a defect that only a later subgroup draws
 *   grid-uv           (--ref-only --grid N) one mesh vertex's uv moved by half a cell before the
 *                     comparison with the plain cube's reference: the comparison must disagree
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels or depth wrong
 * (or a control not detected), 5 a guard or row padding corrupted.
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
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "cube_ref.h"           /* the scene and the per-pixel reference (shared with cube_kms) */

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       100u
#define ALIGN_UP(x, a)  (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))
#define RB_WG           64u                     /* depth_read.comp local_size_x */
#define RB_MARK         0x7FC0DEADu             /* the readback buffer before the dispatch (a NaN) */

struct read_args {                              /* depth_read.json: table32 @0, width @8, height @12 */
	uint64_t table;
	uint32_t width, height;
};

enum control { CTL_NONE, CTL_CULL_FRONT, CTL_NOCULL_NODEPTH, CTL_INDEX, CTL_NO_VERTEX_OFFSET, CTL_STRIDE, CTL_RECORDS12,
	       CTL_RGBA_REF, CTL_INDEX_NOPACKET, CTL_INDEX_PACKET16, CTL_INDEX_LAST, CTL_GRID_UV };
static const char *const k_ctl_name[] = { "", "cull-front", "nocull-nodepth", "index", "no-vertex-offset", "stride",
					  "records12", "rgba-ref", "index-nopacket", "index-packet16",
					  "index-last-subgroup", "grid-uv" };

#define SUBGROUP_SPAN   64u     /* the NGG default's PRIM_GRP_SIZE: the log's ranges of draw triangles */
#define LAST_SUBGROUP   128u    /* draw triangles from here: the last subgroup at 64 and at 128 (--grid 4) */
#define NSPAN           (NT_MAX / SUBGROUP_SPAN + 1)

static struct cube_mesh g_mesh, g_plain;
static struct rtri g_tris[NT_MAX], g_ptris[NT_MAX];

/* judged color pixels per range of SUBGROUP_SPAN draw triangles; returns the number of ranges */
static unsigned judged_per_span(const struct pxref *px, size_t n, unsigned nt, uint64_t out[NSPAN])
{
	memset(out, 0, sizeof(uint64_t) * NSPAN);
	for (size_t i = 0; i < n; i++)
		if (px[i].cls == PX_FACE)
			out[px[i].tri / SUBGROUP_SPAN]++;
	return (nt + SUBGROUP_SPAN - 1) / SUBGROUP_SPAN;
}

static void print_spans(const uint64_t sp[NSPAN], unsigned nt)
{
	const unsigned ns = (nt + SUBGROUP_SPAN - 1) / SUBGROUP_SPAN;
	printf("judged px per %u draw triangles:", SUBGROUP_SPAN);
	for (unsigned i = 0; i < ns; i++)
		printf(" [%u, %u) %" PRIu64, i * SUBGROUP_SPAN, (i + 1) * SUBGROUP_SPAN < nt ? (i + 1) * SUBGROUP_SPAN : nt,
		       sp[i]);
}

/* The INDEX_TYPE packet (see the header comment for the sources). Test code only: its own
 * constants and dwords, not the SDK's (pm4.h PM4_OP_INDEX_TYPE, ariel_cmd_set_index_size()). */
#define PM4_OP_INDEX_TYPE_PS5   0x2Au
#define INDEX_TYPE_16           0u      /* V_03090C_VGT_INDEX_16 */
#define INDEX_TYPE_32           1u      /* V_03090C_VGT_INDEX_32 */
_Static_assert(PM4_PKT3(PM4_OP_INDEX_TYPE_PS5, 0) == 0xC0002A00u, "INDEX_TYPE header");

/* RADV's form of the index size on GFX10, what ariel_cmd_set_index_size() emitted until
 * sdk/PROPOSAL-index-type.md: SET_UCONFIG_REG_INDEX, VGT_INDEX_TYPE, index 2 (radv_cmd_buffer.c
 * radv_emit_draw_registers(): radeon_set_uconfig_reg_idx(R_03090C_VGT_INDEX_TYPE, 2, index_type);
 * radv_ref/cube_main.hex: c0017a00 20000243 00000000). Test code only. */
_Static_assert(PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX, 1) == 0xC0017A00u &&
	       (((R_VGT_INDEX_TYPE - ARIEL_UCONFIG_REG_BASE) >> 2) | 2u << 28) == 0x20000243u,
	       "RADV's VGT_INDEX_TYPE write");

static bool emit_index_type_register(struct ariel_cmdbuf *cb, unsigned bits)
{
	if (cb->overflow || cb->cdw + 3 > cb->max_dw) {
		cb->overflow = true;
		return false;
	}
	cb->buf[cb->cdw++] = PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX, 1);
	cb->buf[cb->cdw++] = ((R_VGT_INDEX_TYPE - ARIEL_UCONFIG_REG_BASE) >> 2) | 2u << 28;
	cb->buf[cb->cdw++] = bits == 32 ? INDEX_TYPE_32 : INDEX_TYPE_16;
	return true;
}

static bool emit_index_type_packet(struct ariel_cmdbuf *cb, unsigned bits)
{
	if (cb->overflow || cb->cdw + 2 > cb->max_dw) {
		cb->overflow = true;
		return false;
	}
	cb->buf[cb->cdw++] = PM4_PKT3(PM4_OP_INDEX_TYPE_PS5, 0);
	cb->buf[cb->cdw++] = bits == 32 ? INDEX_TYPE_32 : INDEX_TYPE_16;
	return true;
}

#define MAX_POSES       MAX_ITERS

/* iteration k's matrix: a pose of the rotation, or the two fixed sides of step 5c */
static void iter_matrix(unsigned k, const unsigned *poses, unsigned npose, unsigned w, unsigned h, float mvpf[16],
			double mv[16], unsigned *pose)
{
	if (npose) {
		*pose = poses[k % npose];
		cube_frame_matrix(*pose, w, h, mvpf, mv);
		return;
	}
	double mvp[16];
	build_mvp(mvp, mv, (double)w / h, (k & 1) ? 215.0 : 35.0, (k & 1) ? -28.0 : 28.0);
	cube_mvp_floats(mvp, mvpf);
	*pose = ~0u;
}

/* the judged cube pixels whose color has R != B (the ones a byte-order error changes) */
static uint64_t count_rb_differ(const struct pxref *px, size_t n)
{
	uint64_t c = 0;
	for (size_t i = 0; i < n; i++)
		c += px[i].cls == PX_FACE && (px[i].color & 0xFFu) != (px[i].color >> 16 & 0xFFu);
	return c;
}

/* " (pose K: yaw .., pitch ..)" for the log; nothing for the fixed sides */
static void print_pose(unsigned pose)
{
	if (pose == ~0u)
		return;
	double yaw, pitch;
	cube_angles(pose, &yaw, &pitch);
	printf(" (pose %u: yaw %.2f, pitch %.2f)", pose, fmod(yaw, 360.0), pitch);
}

/* --ref-only: the reference of every iteration, no device */
static int ref_only(unsigned w, unsigned h, unsigned iters, const unsigned *poses, unsigned npose, bool cull_back,
		    unsigned grid, enum control ctl)
{
	struct pxref *px = malloc((size_t)w * h * sizeof *px), *pp = grid > 1 ? malloc((size_t)w * h * sizeof *pp) : NULL;
	if (!px || (grid > 1 && !pp)) {
		free(px);
		return 1;
	}
	struct cube_mesh *m = &g_mesh;
	build_cube_mesh(m, grid);
	build_cube_mesh(&g_plain, 1);
	if (ctl == CTL_GRID_UV) {
		/* the vertex in the middle of face 0 (+X): u moved by half a checker cell (1/48) */
		const unsigned s = grid + 1, vi = (grid / 2) * s + grid / 2;
		const float u0 = m->v[vi].uv[0];
		m->v[vi].uv[0] += (float)(0.5 / TEX_W);
		printf("[ctl] grid-uv: vertex %u (face +X) u %.6f -> %.6f\n", vi, u0, m->v[vi].uv[0]);
	}
	printf("[cfg] mesh: %u x %u quads per face, %u vertices, %u triangles, %u indices, triangle list rotated by %u\n",
	       grid, grid, m->nv, m->nt, m->ni, m->rot);
	int rc = 0;
	unsigned cmp_bad_iters = 0;
	uint64_t span_total[NSPAN] = { 0 };
	for (unsigned k = 0; k < iters && !rc; k++) {
		float mvpf[16];
		double mv[16];
		unsigned pose;
		iter_matrix(k, poses, npose, w, h, mvpf, mv, &pose);
		struct refstats st;
		int e = build_ref_mesh(px, w, h, mvpf, mv, m, cull_back, &st, g_tris);
		printf("[ref] iteration %u", k);
		print_pose(pose);
		if (e) {
			printf(": reference error %d\n", e);
			rc = 3;
			break;
		}
		uint64_t cube_px = 0;
		for (unsigned f = 0; f < 6; f++)
			cube_px += st.judged_face[f];
		printf(": %u front triangles, judged px per face", st.front_tris);
		for (unsigned f = 0; f < 6; f++)
			printf(" %s %" PRIu64, k_face_name[f], st.judged_face[f]);
		printf("; R != B on %" PRIu64 " of them; clear %" PRIu64 "; not judged %" PRIu64 " edge, %" PRIu64 " checker; "
		       "|grad uv| up to %.2f texel/px; depth bound max %.3e\n", count_rb_differ(px, (size_t)w * h), st.clear,
		       st.skip_edge, st.skip_checker, st.grad_max, st.zbound_max);
		if (m->nt > SUBGROUP_SPAN) {
			uint64_t sp[NSPAN];
			unsigned ns = judged_per_span(px, (size_t)w * h, m->nt, sp);
			for (unsigned i = 0; i < ns; i++)
				span_total[i] += sp[i];
			printf("[ref] iteration %u: ", k);
			print_spans(sp, m->nt);
			printf("\n");
		}
		rc = cube_px && st.clear ? 0 : 3;
		if (grid > 1 && !rc) {
			/* the mesh's reference against the plain cube's, at every pixel both judge */
			struct refstats sp;
			if (build_ref_mesh(pp, w, h, mvpf, mv, &g_plain, cull_back, &sp, g_ptris)) {
				rc = 3;
				break;
			}
			uint64_t both = 0, zboth = 0, diff = 0, zdiff = 0;
			double zmax = 0;
			for (size_t i = 0; i < (size_t)w * h; i++) {
				const struct pxref *a = &px[i], *b = &pp[i];
				if (a->cls != PX_SKIP && b->cls != PX_SKIP) {
					both++;
					diff += a->cls != b->cls || (a->cls == PX_FACE && (a->face != b->face || a->color != b->color));
				}
				if (a->zcls != PX_SKIP && b->zcls != PX_SKIP) {
					zboth++;
					if (a->zcls != b->zcls) {
						zdiff++;
					} else if (a->zcls == PX_FACE) {
						double dz = fabs((double)a->z - (double)b->z);
						zmax = fmax(zmax, dz);
						zdiff += dz > (double)a->zbound + (double)b->zbound;
					}
				}
			}
			printf("[cmp] iteration %u: mesh vs plain cube: %" PRIu64 " px judged by both, %" PRIu64 " differ in class, "
			       "face or color; depth: %" PRIu64 " judged by both, %" PRIu64 " beyond the two bounds (largest "
			       "difference %.3e)\n", k, both, diff, zboth, zdiff, zmax);
			cmp_bad_iters += diff || zdiff || !both;
		}
	}
	free(pp);
	free(px);
	if (!rc && m->nt > SUBGROUP_SPAN && iters >= 2 && !npose) {
		/* the two fixed sides: every range of draw triangles judged */
		for (unsigned i = 0; i < (m->nt + SUBGROUP_SPAN - 1) / SUBGROUP_SPAN; i++)
			if (!span_total[i]) {
				printf("[ERROR] no judged pixel from draw triangles [%u, %u)\n", i * SUBGROUP_SPAN,
				       (i + 1) * SUBGROUP_SPAN);
				rc = 3;
			}
	}
	if (!rc && ctl == CTL_GRID_UV) {
		bool seen = cmp_bad_iters > 0;
		printf("%s control grid-uv: the comparison disagreed in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       cmp_bad_iters, iters);
		rc = seen ? 0 : 3;
	} else if (!rc && cmp_bad_iters) {
		printf("[ERROR] the mesh's reference disagrees with the plain cube's in %u iteration(s)\n", cmp_bad_iters);
		rc = 3;
	}
	printf("%s reference only, %ux%u, grid %u, %u iteration(s)\n[end] exit code %d\n", rc ? "[ERROR]" : "[ok]", w, h,
	       grid, iters, rc);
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

static uint64_t count_not(const uint32_t *p, uint64_t ndw, uint32_t want)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i++)
		bad += p[i] != want;
	return bad;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 0, index_bits = 16, vo = 0, npose = 0, spread = 0, grid = 1;
	unsigned poses[MAX_POSES];
	bool cull_back = true, bgra = false, refonly = false, index_packet = false, htile = false;
	enum control ctl = CTL_NONE;
	const char *vs_path = "tests/graphics/cube_vs.asb", *ps_path = "tests/graphics/tri_tex_fs.asb", *cs_path = "tests/graphics/depth_read.asb";
	const char *ppm = NULL;
	bool bad = false;
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' }, { "iters", required_argument, 0, 'i' },
		{ "cull", required_argument, 0, 'u' }, { "index", required_argument, 0, 'x' },
		{ "vertex-offset", required_argument, 0, 'o' }, { "control", required_argument, 0, 'c' },
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'f' },
		{ "read-cs", required_argument, 0, 'r' }, { "ppm", required_argument, 0, 'p' },
		{ "bgra", no_argument, 0, 'B' }, { "poses", required_argument, 0, 'P' },
		{ "spread", required_argument, 0, 'S' }, { "ref-only", no_argument, 0, 'R' },
		{ "index-packet", no_argument, 0, 'I' }, { "grid", required_argument, 0, 'G' },
		{ "htile", required_argument, 0, 'H' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'u': cull_back = !strcmp(optarg, "back"); bad |= !cull_back && strcmp(optarg, "none"); break;
		case 'x': index_bits = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': vo = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'c': {
			int k = -1;
			for (unsigned i = 1; i < sizeof k_ctl_name / sizeof k_ctl_name[0]; i++)
				if (!strcmp(optarg, k_ctl_name[i]))
					k = (int)i;
			ctl = (enum control)k;
			break;
		}
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		case 'r': cs_path = optarg; break;
		case 'p': ppm = optarg; break;
		case 'B': bgra = true; break;
		case 'P': {
			char *s = optarg, *end;
			for (;;) {
				unsigned long v = strtoul(s, &end, 10);
				if (end == s || v >= CUBE_POSES || npose >= MAX_POSES) {
					bad = true;
					break;
				}
				poses[npose++] = (unsigned)v;
				if (*end != ',') {
					bad |= *end != 0;
					break;
				}
				s = end + 1;
			}
			break;
		}
		case 'S': spread = (unsigned)strtoul(optarg, NULL, 0); bad |= !spread || spread > MAX_POSES; break;
		case 'R': refonly = true; break;
		case 'I': index_packet = true; break;
		case 'G': grid = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'H': htile = !strcmp(optarg, "texture"); bad |= !htile && strcmp(optarg, "none"); break;
		default: bad = true; break;
		}
	}
	if (ctl == CTL_NO_VERTEX_OFFSET)
		vo = 24;                /* the data 24 slots later, the offset not written */
	if (ctl == CTL_RGBA_REF)
		bgra = true;            /* the target B8G8R8A8, judged in R8G8B8A8 order */
	/* the index size: the data's (index_bits); the SDK call's (set_bits: its INDEX_TYPE packet and, in
	 * the three index cases, the test's own register write after it); the test's INDEX_TYPE packet's
	 * (packet_bits, 0 = none) */
	const bool idx_case = index_packet || ctl == CTL_INDEX_NOPACKET || ctl == CTL_INDEX_PACKET16;
	bad |= index_packet && ctl != CTL_NONE;         /* the two index controls stand alone */
	if (idx_case)
		index_bits = 32;                        /* the data are always 32-bit here */
	const unsigned set_bits = (index_packet || ctl == CTL_INDEX_NOPACKET) ? 16 : index_bits;
	const unsigned packet_bits = index_packet ? 32 : ctl == CTL_INDEX_PACKET16 ? 16 : 0;
	bad |= npose && spread;
	bad |= !grid || grid > GRID_MAX;
	bad |= ctl == CTL_INDEX_LAST && 12u * grid * grid <= LAST_SUBGROUP;   /* needs a draw triangle 128 */
	bad |= ctl == CTL_GRID_UV && (!refonly || grid < 2);
	for (unsigned i = 0; i < spread; i++)
		poses[npose++] = (unsigned)((uint64_t)i * CUBE_POSES / spread);
	if (!iters)
		iters = npose ? npose : 2;
	if (bad || (int)ctl < 0 || w < 64 || h < 64 || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS ||
	    (index_bits != 16 && index_bits != 32) || (vo != 0 && vo != 24)) {
		printf("usage: %s [--size WxH (64..8192)] [--iters 1..%u] [--cull back|none] [--index 16|32] "
		       "[--vertex-offset 0|24] [--bgra] [--poses K,K,... (K < %u) | --spread 1..%u] [--ref-only] [--index-packet] "
		       "[--grid 1..4] [--control cull-front|nocull-nodepth|index|no-vertex-offset|stride|records12|rgba-ref|"
		       "index-nopacket|index-packet16|index-last-subgroup (--grid 4)|grid-uv (--ref-only --grid 2..4)] "
		       "[--vs FILE] [--ps FILE] [--read-cs FILE] [--ppm FILE]\n", argv[0], MAX_ITERS, CUBE_POSES, MAX_POSES);
		return 1;
	}
	if (refonly)
		return ref_only(w, h, iters, poses, npose, cull_back, grid, ctl);
	struct cube_mesh *m = &g_mesh;
	build_cube_mesh(m, grid);

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback_heap = { 0 }, tables = { 0 }, vram2 = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	struct pxref *px = NULL;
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
					      .format = bgra ? ARIEL_COLOR_B8G8R8A8_UNORM : ARIEL_COLOR_R8G8B8A8_UNORM };
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) ||
	    ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, w, h, &zsize, &zalign)) {
		fprintf(stderr, "[error] targets: %s\n", err[0] ? err : "depth layout refused");
		goto out;
	}
	/* --htile texture (sdk/PROPOSAL-htile.md step 2): a TC-compatible HTILE right after the depth
	 * surface, fast-cleared to 1.0 every frame; the depth is still judged per pixel through the
	 * texture read (which decompresses), the raw surface CRC is then not comparable */
	uint64_t hsize = 0;
	uint32_t halign = 1;
	if (htile && ariel_depth_target_htile_layout(w, h, &hsize, &halign, NULL)) {
		fprintf(stderr, "[error] HTILE layout refused\n");
		goto out;
	}
	/* region: [guard | color | guard ... up to 64 KiB | depth | HTILE | guard] */
	const uint64_t color_off = GUARD_BYTES, zoff = ALIGN_UP(GUARD_BYTES + rt.size_bytes + GUARD_BYTES, zalign);
	const uint64_t hoff = ALIGN_UP(zoff + zsize, halign), zend = htile ? hoff + hsize : zoff + zsize;
	const uint64_t region = zend + GUARD_BYTES;
	const uint64_t rb_bytes = (uint64_t)w * h * 4;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (4 << 20), true) ||
	    ariel_heap_create(&d, &vram2, "vram-data", ARIEL_HEAP_VRAM, rb_bytes + GUARD_BYTES + (4 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback_heap, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096], cs_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	size_t cs_size = read_file(cs_path, cs_blob, sizeof cs_blob);
	if (!vs_size || !ps_size || !cs_size)
		goto out;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_cs cs;
	if (ariel_vs_load_blob(&vs, &d, &vram2, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &d, &vram2, ps_blob, ps_size, err, sizeof err) ||
	    ariel_cs_load_blob(&cs, &d, &vram2, cs_blob, cs_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	const struct ariel_resources *vr = &vs.abi.res, *pr = &ps.abi.res, *cr = &cs.abi.res;
	if (vs.vi.num_bindings != 1 || vs.vi.stride[0] != sizeof(struct vtx) || vs.abi.arg_bytes != 16 || vr->num != 1 ||
	    vr->b[0].binding != 2 || vs.vertex_offset_sgpr < 0 || ps.abi.arg_bytes != 8 || pr->num != 2 ||
	    cs.abi.arg_bytes != sizeof(struct read_args) || cr->num != 3) {
		fprintf(stderr, "[error] blobs: expected cube_vs (binding 0 stride 20, 16-byte args, UBO binding 2, a vertex "
			"offset), tri_tex_fs (8-byte args, 2 bindings) and depth_read (3 bindings)\n");
		goto out;
	}
	struct ariel_ps_inputs in;
	ariel_ps_inputs_init(&in, &vs, &ps);

	/* ---- memory: targets, vertex / index / uniform buffers, texture, tables ---- */
	struct ariel_alloc area, copy, vbuf, ibuf, ubuf, texm, rbuf, vbt, vst, pst, cst;
	const unsigned nv_alloc = vo + m->nv;
	struct ariel_image_desc tex_d;
	struct ariel_image_info ti = { .va = 1u << 16, .width = TEX_W, .height = TEX_H, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] texture: %s\n", err);
		goto out;
	}
	if (!ariel_heap_alloc(&vram, region, zalign, &area) || !ariel_heap_alloc(&readback_heap, region, 1 << 16, &copy) ||
	    !ariel_heap_alloc(&vram2, nv_alloc * sizeof(struct vtx), 256, &vbuf) ||
	    !ariel_heap_alloc(&vram2, m->ni * 4, 256, &ibuf) || !ariel_heap_alloc(&vram2, 256, 256, &ubuf) ||
	    !ariel_heap_alloc(&vram2, tex_d.size_bytes, 1u << 16, &texm) ||
	    !ariel_heap_alloc(&vram2, rb_bytes + GUARD_BYTES, 1u << 16, &rbuf) ||
	    !ariel_heap_alloc(&tables, 16u * vs.vi.num_bindings, 256, &vbt) ||
	    !ariel_heap_alloc(&tables, vr->table_bytes, 256, &vst) || !ariel_heap_alloc(&tables, pr->table_bytes, 256, &pst) ||
	    !ariel_heap_alloc(&tables, cr->table_bytes, 256, &cst))
		goto out;
	rd.va = area.va + color_off;
	struct ariel_depth_target dt;
	struct ariel_depth_target_desc zd = { .va = area.va + zoff, .width = w, .height = h, .format = ARIEL_DEPTH_D32_FLOAT,
					      .htile = htile ? ARIEL_HTILE_TEXTURE : ARIEL_HTILE_NONE,
					      .htile_va = htile ? area.va + hoff : 0, .clear_depth = 1.0f };
	ti.va = texm.va;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_depth_target_init(&dt, &zd, err, sizeof err) ||
	    ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] targets: %s\n", err);
		goto out;
	}
	/* the cube: vertices (after vo zero slots), indices, texture */
	memset(vbuf.cpu, 0, nv_alloc * sizeof(struct vtx));
	memcpy((struct vtx *)vbuf.cpu + vo, m->v, m->nv * sizeof(struct vtx));
	volatile uint32_t *tp = texm.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < tex_d.pitch_bytes / 4; x++)
			tp[y * (tex_d.pitch_bytes / 4) + x] = x < TEX_W ? k_col[x / 4][((x % 4) + y) & 1] : 0xDEADBEEFu;
	/* descriptors and tables */
	struct ariel_buffer_desc vbd, ubd, rbd;
	struct ariel_sampler_desc smp;
	struct ariel_image_desc zimg;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE };
	unsigned records = ctl == CTL_RECORDS12 ? 12u : nv_alloc;
	if (ariel_desc_vertex_buffer(&vbd, vbuf.va, sizeof(struct vtx), records) || ariel_desc_buffer(&ubd, ubuf.va, 64) ||
	    ariel_desc_buffer(&rbd, rbuf.va, rb_bytes) || ariel_desc_sampler(&smp, &si, err, sizeof err) ||
	    ariel_desc_image_from_depth(&zimg, &dt, err, sizeof err)) {
		fprintf(stderr, "[error] descriptors: %s\n", err);
		goto out;
	}
	if (ariel_vertex_table_put(vbt.cpu, &vs, 0, &vbd) || ariel_table_put_buffer(vst.cpu, vr, 2, 0, &ubd) ||
	    ariel_table_put_image(pst.cpu, pr, 0, 0, &tex_d) || ariel_table_put_sampler(pst.cpu, pr, 1, 0, &smp) ||
	    ariel_table_put_buffer(cst.cpu, cr, 0, 0, &rbd) || ariel_table_put_image(cst.cpu, cr, 1, 0, &zimg) ||
	    ariel_table_put_sampler(cst.cpu, cr, 2, 0, &smp)) {
		fprintf(stderr, "[error] table writes refused\n");
		goto out;
	}
	if (ctl == CTL_STRIDE) {
		/* stride 24 over data laid out with 20: ariel_vertex_table_put() refuses it, so the
		 * control writes the V# itself */
		struct ariel_buffer_desc b24;
		ariel_desc_vertex_buffer(&b24, vbuf.va, 24, records);
		if (!ariel_vertex_table_put(vbt.cpu, &vs, 0, &b24)) {
			fprintf(stderr, "[error] ariel_vertex_table_put accepted stride 24 for a VS laid out for 20\n");
			goto out;
		}
		memcpy(vbt.cpu, b24.dw, 16);
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback_heap, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	px = malloc((size_t)w * h * sizeof *px);
	if (!img || !px)
		goto out;
	printf("[cfg] color %ux%u %s at 0x%" PRIx64 ", depth D32 64KB_Z_X at 0x%" PRIx64 "; vertex V# %08x %08x %08x %08x "
	       "in the table at 0x%016" PRIx64 "; VS table (UBO) 0x%016" PRIx64 ", PS table 0x%016" PRIx64 "; %u-bit indices; "
	       "cull %s; vertex offset %u; %u iteration(s)%s%s%s\n", w, h, bgra ? "B8G8R8A8" : "R8G8B8A8", rd.va, zd.va, vbd.dw[0], vbd.dw[1], vbd.dw[2], vbd.dw[3],
	       vbt.va, vst.va, pst.va, index_bits, ctl == CTL_CULL_FRONT ? "front" : (ctl == CTL_NOCULL_NODEPTH || !cull_back)
	       ? "none" : "back", vo, iters, npose ? ", poses of the rotation" : ", the two fixed sides",
	       ctl ? "  CONTROL: " : "", ctl ? k_ctl_name[ctl] : "");

	printf("[cfg] mesh: %u x %u quads per face, %u vertices, %u triangles (%u indices), triangle list rotated by %u\n",
	       grid, grid, m->nv, m->nt, m->ni, m->rot);
	if (idx_case)
		printf("[cfg] index size: the data %u-bit, ariel_cmd_set_index_size(%u), then VGT_INDEX_TYPE written %u-bit "
		       "(0xC0017A00 0x20000243 0x%08x), %s\n", index_bits, set_bits, set_bits,
		       set_bits == 32 ? INDEX_TYPE_32 : INDEX_TYPE_16,
		       packet_bits == 32 ? "then INDEX_TYPE packet 0xC0002A00 0x00000001 (32-bit)" :
		       packet_bits == 16 ? "then INDEX_TYPE packet 0xC0002A00 0x00000000 (16-bit)" : "no INDEX_TYPE packet after it");
	const uint64_t g_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	uint64_t face_total[6] = { 0 }, span_total[NSPAN] = { 0 };
	double zerr_max = 0;
	for (unsigned k = 0; k < iters; k++) {
		const uint32_t clear = 0x3C5A0000u ^ (k * 0x9E37u);
		/* the matrix: a pose of the rotation, or (default) even iterations one side of the cube,
		 * odd ones the other */
		double mv[16];
		float mvpf[16];                         /* std140 mat4: column-major */
		unsigned pose;
		iter_matrix(k, poses, npose, w, h, mvpf, mv, &pose);
		memcpy(ubuf.cpu, mvpf, sizeof mvpf);
		/* the reference (always the correct draw: controls are judged against it) */
		struct refstats st;
		int e = build_ref_mesh(px, w, h, mvpf, mv, m, cull_back, &st, g_tris);
		if (e) {
			fprintf(stderr, "[error] reference: %s\n", e == -1 ? "a triangle whose screen facing disagrees with its "
				"face's normal, or a degenerate triangle" : "a uv outside its face's region");
			goto out;
		}
		/* indices for the GPU (the control changes one of the most covered triangle) */
		static uint32_t gidx[NI_MAX];
		memcpy(gidx, m->idx, m->ni * sizeof gidx[0]);
		if (ctl == CTL_INDEX || ctl == CTL_INDEX_LAST) {
			uint64_t cnt[NT_MAX] = { 0 };
			for (size_t i = 0; i < (size_t)w * h; i++)
				if (px[i].cls == PX_FACE)
					cnt[px[i].tri]++;
			const unsigned t0 = ctl == CTL_INDEX_LAST ? LAST_SUBGROUP : 0;
			unsigned tmax = t0;
			for (unsigned t = t0 + 1; t < m->nt; t++)
				if (cnt[t] > cnt[tmax])
					tmax = t;
			const unsigned fv = m->nv / 6;                  /* a vertex of the next face */
			gidx[3 * tmax + 1] = (gidx[3 * tmax + 1] + fv) % m->nv;
			if (!k || ctl == CTL_INDEX_LAST)
				printf("[ctl] iteration %u: index %u of draw triangle %u (face %s, %" PRIu64 " judged px): %u -> %u\n",
				       k, 3 * tmax + 1, tmax, k_face_name[m->face[tmax]], cnt[tmax], m->idx[3 * tmax + 1],
				       gidx[3 * tmax + 1]);
		}
		if (index_bits == 16) {
			uint16_t *ip = ibuf.cpu;
			for (unsigned i = 0; i < m->ni; i++)
				ip[i] = (uint16_t)gidx[i];
		} else {
			memcpy(ibuf.cpu, gidx, m->ni * sizeof gidx[0]);
		}
		__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before the submit */
		const uint64_t rb_differ = count_rb_differ(px, (size_t)w * h);
		printf("[ref] iteration %u", k);
		print_pose(pose);
		printf(": %u front triangles, w of their vertices %.3f .. %.3f; judged px per face",
		       st.front_tris, st.wmin, st.wmax);
		for (unsigned f = 0; f < 6; f++)
			printf(" %s %" PRIu64, k_face_name[f], st.judged_face[f]);
		printf(" (R != B on %" PRIu64 ")", rb_differ);
		printf("; clear %" PRIu64 "; not judged: %" PRIu64 " edge, %" PRIu64 " checker (1/32 px; |grad uv| %.4f .. %.4f "
		       "texel/px, so 1/32 px = %.2e .. %.2e texel, FP32 uv error ~%.1e texel); depth bound max %.3e\n", st.clear,
		       st.skip_edge, st.skip_checker, st.grad_min, st.grad_max, st.grad_min * TRI_EDGE_EPS,
		       st.grad_max * TRI_EDGE_EPS, 8.0 * TEX_W * 5.96e-8, st.zbound_max);
		if (m->nt > SUBGROUP_SPAN) {
			uint64_t sp[NSPAN];
			unsigned ns = judged_per_span(px, (size_t)w * h, m->nt, sp);
			for (unsigned i = 0; i < ns; i++)
				span_total[i] += sp[i];
			printf("[ref] iteration %u: ", k);
			print_spans(sp, m->nt);
			printf("\n");
		}

		/* ---- draw ---- */
		struct ariel_depth_control dc;
		ariel_depth_control_init(&dc, ctl != CTL_NOCULL_NODEPTH, true, ARIEL_COMPARE_LESS);
		struct ariel_primitive_setup prim;
		ariel_primitive_setup_init(&prim, ctl == CTL_CULL_FRONT ? ARIEL_CULL_FRONT :
					   (ctl == CTL_NOCULL_NODEPTH || !cull_back) ? ARIEL_CULL_NONE : ARIEL_CULL_BACK,
					   ARIEL_FRONT_CCW);
		const uint64_t vsa[2] = { vbt.va, vst.va };
		const uint64_t psa = pst.va;
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, clear, true);
		ok &= ariel_cmd_clear_depth_target(&fr.cb, &dt, 1.0f);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_depth_target(&fr.cb, &dt);
		ok &= ariel_cmd_set_depth_control(&fr.cb, &dc);
		ok &= ariel_cmd_set_primitive_setup(&fr.cb, &prim);
		ok &= ariel_cmd_set_vs(&fr.cb, &vs);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_ps_inputs(&fr.cb, &in);
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, vsa, sizeof vsa);
		/* no-vertex-offset: s1 = 0 written, the data 24 slots later (an unwritten SGPR would hold
		 * whatever the previous user left: not a reproducible control) */
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, ctl == CTL_NO_VERTEX_OFFSET ? 0u : vo);
		ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, &psa, sizeof psa);
		ok &= ariel_cmd_set_index_size(&fr.cb, set_bits);      /* the SDK's INDEX_TYPE packet */
		if (idx_case)                                           /* the register, as RADV writes it */
			ok &= emit_index_type_register(&fr.cb, set_bits);
		if (packet_bits)                                        /* the packet that must override it */
			ok &= emit_index_type_packet(&fr.cb, packet_bits);
		ok &= ariel_cmd_draw_index(&fr.cb, m->ni, ibuf.va);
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
		/* the GPU copy of the region, and the depth read as a texture (step 4c) */
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		struct read_args a = { .table = cst.va, .width = w, .height = h };
		ok = ariel_cmd_copy(&fr.cb, copy.va, area.va, region, true) &&
		     ariel_cmd_fill(&fr.cb, rbuf.va, rb_bytes + GUARD_BYTES, RB_MARK, true) &&
		     ariel_frame_dispatch(&fr, &cs, &a, sizeof a, (unsigned)(((uint64_t)w * h + RB_WG - 1) / RB_WG), 1, 1);
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (!ok || ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: copy / readback frame fence did not signal\n", k);
			rc = 2;
			goto out;
		}
		/* every byte of the color image and of the depth surface (raw, tiled), for A/B comparisons
		 * between vertex shader variants (tests/plans/graphics.tests, ngg-ab-*): equal lines = the same
		 * bytes */
		printf("[hash] iteration %u: color 0x%08x, depth 0x%08x\n", k, ariel_crc32(img + color_off / 4, rt.size_bytes),
		       ariel_crc32(img + zoff / 4, zsize));
		uint64_t cdiff = 0;
		const uint32_t *cp = copy.cpu;
		for (uint64_t i = 0; i < (zoff) / 4; i++)       /* color part: the depth surface is tiled */
			cdiff += cp[i] != img[i];
		if (cdiff && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ in %" PRIu64 " dwords\n", k, cdiff);

		/* ---- color per pixel ---- */
		uint64_t judged = 0, wrong = 0, cube_judged = 0, cube_wrong = 0, out_wrong = 0, pad_bad = 0, rb_same_wrong = 0;
		uint64_t face_wrong[6] = { 0 };
		unsigned shown = 0;
		const uint32_t *ci = img + color_off / 4;
		const unsigned row_dw = rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				const struct pxref *p = &px[(size_t)y * w + x];
				if (p->cls == PX_SKIP)
					continue;
				/* B8G8R8A8: the texel's bytes B, G, R, A (rgba-ref: judged as R8G8B8A8) */
				uint32_t want = p->cls != PX_FACE ? clear :
						bgra && ctl != CTL_RGBA_REF ? cube_bgra(p->color) : p->color;
				judged++;
				cube_judged += p->cls == PX_FACE;
				if (row[x] != want) {
					wrong++;
					if (p->cls == PX_FACE) {
						cube_wrong++;
						face_wrong[p->face]++;
						rb_same_wrong += (p->color & 0xFFu) == (p->color >> 16 & 0xFFu);
					} else {
						out_wrong++;
					}
					if (shown++ < 6)
						printf("[px]  (%u, %u) %s: 0x%08x, expected 0x%08x\n", x, y,
						       p->cls == PX_FACE ? k_face_name[p->face] : "outside", row[x], want);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != clear;
		}
		uint64_t g1 = count_not(img, g_dw, clear);
		uint64_t g2 = count_not(img + (color_off + rt.size_bytes) / 4, (zoff - color_off - rt.size_bytes) / 4, clear);
		uint64_t g3 = count_not(img + zend / 4, g_dw, clear);
		/* ---- depth per pixel (read as a texture) ---- */
		uint64_t zj = 0, zwrong = 0, zout = 0;
		double zerr = 0;
		const volatile uint32_t *ro = rbuf.cpu;
		const uint32_t one = 0x3F800000u;
		unsigned zshown = 0;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const struct pxref *p = &px[(size_t)y * w + x];
				if (p->zcls == PX_SKIP)
					continue;
				uint32_t v = ro[(uint64_t)y * w + x];
				float f;
				memcpy(&f, &v, 4);
				bool good;
				zj++;
				if (p->zcls == PX_CLEAR) {
					good = v == one;
					zout += !good;
				} else {
					double dz = fabs((double)f - (double)p->z);
					good = dz <= p->zbound;
					if (good || ctl == CTL_NONE)
						zerr = fmax(zerr, dz);
				}
				if (!good) {
					zwrong++;
					if (zshown++ < 4)
						printf("[z]   (%u, %u): %.9g, expected %.9g +- %.2e\n", x, y, (double)f,
						       p->zcls == PX_CLEAR ? 1.0 : (double)p->z, p->zcls == PX_CLEAR ? 0.0 : (double)p->zbound);
				}
			}
		uint64_t rg = count_not((const uint32_t *)rbuf.cpu + rb_bytes / 4, GUARD_BYTES / 4, RB_MARK);
		printf("[cube] iteration %u: IB %u dwords; color: %" PRIu64 " judged px (%" PRIu64 " on the cube), %" PRIu64
		       " wrong (%" PRIu64 " on the cube, %" PRIu64 " outside)", k, ib_dw, judged, cube_judged, wrong, cube_wrong,
		       out_wrong);
		if (cube_wrong) {
			printf(" [wrong per face:");
			for (unsigned f = 0; f < 6; f++)
				if (face_wrong[f])
					printf(" %s %" PRIu64 "/%" PRIu64, k_face_name[f], face_wrong[f], st.judged_face[f]);
			printf("]");
		}
		printf("; depth: %" PRIu64 " judged, %" PRIu64 " wrong (%" PRIu64 " outside), largest error %.3e (bound <= %.3e); "
		       "padding %" PRIu64 ", guards %" PRIu64 " + %" PRIu64 " + %" PRIu64 ", readback guard %" PRIu64 " changed\n",
		       zj, zwrong, zout, zerr, st.zbound_max, pad_bad, g1, g2, g3, rg);
		if (ppm && k == 0) {
			FILE *f = fopen(ppm, "wb");
			if (f) {
				fprintf(f, "P6\n%u %u\n255\n", w, h);
				for (unsigned y = 0; y < h; y++)
					for (unsigned x = 0; x < w; x++) {
						uint32_t v = ci[(uint64_t)y * row_dw + x];
						uint8_t rgb[3] = { (uint8_t)(v >> (bgra ? 16 : 0)), (uint8_t)(v >> 8),
								   (uint8_t)(v >> (bgra ? 0 : 16)) };
						fwrite(rgb, 1, 3, f);
					}
				fclose(f);
				printf("[ppm] wrote %s\n", ppm);
			}
		}
		bool pixels_ok = judged && !wrong && cube_judged && zj && !zwrong;
		bool bounds_ok = !pad_bad && !g1 && !g2 && !g3 && !rg;
		if (ctl == CTL_NONE) {
			bad_iters += !pixels_ok;
			guard_iters += !bounds_ok;
			for (unsigned f = 0; f < 6; f++)
				face_total[f] += st.judged_face[f];
			zerr_max = fmax(zerr_max, zerr);
		} else {
			/* cull-front: every judged pixel of the cube shows another face; rgba-ref: exactly
			 * the judged cube pixels with R != B wrong, nothing outside; the others: some pixel
			 * of the cube wrong */
			bool seen = ctl == CTL_CULL_FRONT ? cube_wrong == cube_judged && cube_judged :
				    ctl == CTL_RGBA_REF ? cube_wrong == rb_differ && rb_differ && !rb_same_wrong && !out_wrong :
				    cube_wrong > 0;
			ctl_seen += bounds_ok && seen;
		}
	}
	if (ctl != CTL_NONE) {
		bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control %s: the checks saw the planted defect in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       k_ctl_name[ctl], ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	bool all_faces = true;
	for (unsigned f = 0; f < 6; f++)
		all_faces &= face_total[f] > 0;
	if (iters >= 2 && !npose && !all_faces) {
		printf("[ERROR] not every face was judged over the iterations\n");
		bad_iters++;
	}
	if (iters >= 2 && !npose && m->nt > SUBGROUP_SPAN)
		for (unsigned i = 0; i < (m->nt + SUBGROUP_SPAN - 1) / SUBGROUP_SPAN; i++)
			if (!span_total[i]) {
				printf("[ERROR] no judged pixel from draw triangles [%u, %u)\n", i * SUBGROUP_SPAN,
				       (i + 1) * SUBGROUP_SPAN);
				bad_iters++;
			}
	char faces[64] = "";
	if (npose) {
		unsigned nf = 0;
		for (unsigned f = 0; f < 6; f++)
			if (face_total[f])
				nf += (unsigned)snprintf(faces + nf, sizeof faces - nf, "%s%s", nf ? " " : "faces judged: ",
							 k_face_name[f]);
	}
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] cube%s correct in all %u iterations%s: every judged pixel = its face's texel (bit-exact), outside = "
		       "clear; depth within its bound (largest error %.3e), outside = 1.0; %s; padding and guards intact, direct "
		       "read = GPU copy\n", grid > 1 ? " mesh" : "", iters, bgra ? " (B8G8R8A8 target)" : "", zerr_max,
		       npose ? faces : iters >= 2 ? "all six faces judged" : "one side of the cube");
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;

out:
	free(px);
	free(img);
	ariel_heap_destroy(&readback_heap);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram2);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
