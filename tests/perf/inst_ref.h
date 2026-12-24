/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4: the CPU reference for instanced cubes (inst_test, sdk/PROPOSAL-instancing.md
 * step 4).
 *
 * tests/graphics/cube_ref.h's cube (24 vertices, 36 indices, the 24x4 checker texture, Vulkan's facing,
 * perspective-correct uv, nearest texel, the 1/32 px bands) drawn N times by one instanced draw
 * through tests/perf/cube_inst.vert: instance i's vertices are fl(pos + off[i]) (the VS adds in FP32,
 * v_add_f32, round to nearest: the same IEEE single addition as here), then the one matrix. The
 * offsets are in object space, so all instances turn with the model about its origin; a grid
 * spacing above the cube's 0.98 keeps the cubes disjoint (no interpenetration lines).
 *
 * What changes against cube_ref.h, and why:
 *   - the camera is INST_D away (not 2.15): with the group's radius the nearest corner then has
 *     w >= INST_D - (group radius + 0.49 sqrt 3) > Z_NEAR, so no triangle is clipped (the
 *     reference does not model clipping; inst_ref_tris() refuses a vertex with w <= Z_NEAR);
 *   - a face looks at the camera iff dot(R n, center + R off) < 0 with its own instance's
 *     center (cube_ref.h's face_toward_camera() assumes the cube at the origin);
 *   - a pixel two instances cover with window depths closer than the sum of their depth bounds
 *     (|grad z| / 32 + 2^-20 each: cube_ref.h's depth tolerance) is not judged: the depth test
 *     could keep either. Counted as "tie".
 * The pixel's instance is its triangle / 12 (pxref.tri: 8 bits, so at most 21 instances).
 */
#ifndef ARIEL_PHASE4_INST_REF_H
#define ARIEL_PHASE4_INST_REF_H

#include "../graphics/cube_ref.h"

#define INST_MAX        16u
#define INST_NV         (INST_MAX * NV)
#define INST_NT         (INST_MAX * NI / 3)
#define INST_SPACING    1.1                     /* object space, > 0.98: disjoint cubes */
#define INST_D          7.0                     /* camera distance (see above) */
_Static_assert(INST_NT <= 256, "struct pxref's tri is 8 bits");

/* instance i of n on a grid of ceil(sqrt n) columns, centered; z 0 */
static inline void inst_grid_offset(unsigned i, unsigned n, float off[3])
{
	unsigned cols = 1;
	while (cols * cols < n)
		cols++;
	const unsigned rows = (n + cols - 1) / cols;
	off[0] = (float)(((double)(i % cols) - (cols - 1) / 2.0) * INST_SPACING);
	off[1] = (float)(((double)(i / cols) - (rows - 1) / 2.0) * INST_SPACING);
	off[2] = 0.0f;
}

/* build_mvp() (cube_ref.h) with the camera at distance dist */
static inline void inst_build_mvp(double mvp[16], double mv[16], double aspect, double yaw_deg, double pitch_deg,
				  double dist)
{
	const double f = 1.0 / tan(FOV_Y_DEG * M_PI / 360.0);
	const double A = Z_FAR / (Z_NEAR - Z_FAR), B = Z_NEAR * Z_FAR / (Z_NEAR - Z_FAR);
	const double P[16] = { f / aspect, 0, 0, 0, 0, -f, 0, 0, 0, 0, A, B, 0, 0, -1, 0 };
	const double cy = cos(yaw_deg * M_PI / 180), sy = sin(yaw_deg * M_PI / 180);
	const double cp = cos(pitch_deg * M_PI / 180), sp = sin(pitch_deg * M_PI / 180);
	const double Ry[16] = { cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0, 0, 0, 0, 1 };
	const double Rx[16] = { 1, 0, 0, 0, 0, cp, -sp, 0, 0, sp, cp, 0, 0, 0, 0, 1 };
	const double T[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -dist, 0, 0, 0, 1 };
	mat_mul(mv, Rx, Ry);
	mat_mul(mv, T, mv);
	mat_mul(mvp, P, mv);
}

/* face f of the cube moved by off looks at the camera (origin of view space) */
static inline bool inst_face_toward_camera(const double mv[16], unsigned f, const float off[3])
{
	double n[3], c[3];
	for (unsigned r = 0; r < 3; r++) {
		n[r] = c[r] = 0;
		for (unsigned i = 0; i < 3; i++) {
			n[r] += mv[4 * r + i] * k_face[f][0][i];
			c[r] += mv[4 * r + i] * (CUBE_S * k_face[f][0][i] + off[i]);
		}
		c[r] += mv[4 * r + 3];
	}
	return n[0] * c[0] + n[1] * c[1] + n[2] * c[2] < 0;
}

/* The n instances' triangles: instance i's triangle t (draw order: instance-major, as the GPU's
 * instance loop) is tris[12 i + t]. v / idx: the cube (build_cube()). Returns -1 if a vertex is at
 * or behind the near plane, a triangle is degenerate, or a screen facing disagrees with the
 * geometry. */
static inline int inst_ref_tris(unsigned w, unsigned h, const float mvpf[16], const double mv[16], const struct vtx *v,
				const uint32_t *idx, const float (*off)[3], unsigned n, struct refstats *st, struct rtri *tris)
{
	memset(st, 0, sizeof *st);
	st->grad_min = INFINITY;
	st->wmin = INFINITY;
	if (n > INST_MAX)
		return -1;
	for (unsigned i = 0; i < n; i++) {
		double clip[NV][4];
		for (unsigned j = 0; j < NV; j++) {
			float p[3];
			for (unsigned k = 0; k < 3; k++)
				p[k] = v[j].pos[k] + off[i][k];         /* FP32, as the VS */
			for (unsigned r = 0; r < 4; r++)
				clip[j][r] = (double)mvpf[4 * 0 + r] * p[0] + (double)mvpf[4 * 1 + r] * p[1] +
					     (double)mvpf[4 * 2 + r] * p[2] + (double)mvpf[4 * 3 + r];
			if (clip[j][3] <= Z_NEAR)
				return -1;
		}
		for (unsigned t = 0; t < NI / 3; t++) {
			double c3[3][4];
			float uv[3][2];
			for (unsigned k = 0; k < 3; k++) {
				memcpy(c3[k], clip[idx[3 * t + k]], sizeof c3[k]);
				memcpy(uv[k], v[idx[3 * t + k]].uv, sizeof uv[k]);
			}
			struct rtri *rt = &tris[12 * i + t];
			if (!rtri_init(rt, c3, uv, w, h))
				return -1;
			rt->face = k_face12[t];
			if (rt->front != inst_face_toward_camera(mv, rt->face, off[i]))
				return -1;
			st->front_tris += rt->front;
			if (rt->front) {
				st->wmin = fmin(st->wmin, rt->wmin);
				st->wmax = fmax(st->wmax, rt->wmax);
			}
		}
	}
	return 0;
}

/* the window z at a pixel center and its bound (cube_ref.h's depth tolerance) */
static inline void inst_z(const struct rtri *t, double px, double py, double *z, double *bound)
{
	double U, V, zx, zy;
	const double e = 1e-3;
	rtri_eval(t, px, py, &U, &V, z);
	rtri_eval(t, px + e, py, &U, &V, &zx);
	rtri_eval(t, px, py + e, &U, &V, &zy);
	*bound = hypot((zx - *z) / e, (zy - *z) / e) * TRI_EDGE_EPS + Z_ULPS;
}

/* The expectation for pixel (x, y), back faces culled: cube_ref.h's ref_pixel_n() over the front
 * triangles, plus the depth-tie band between triangles of different instances. *tie counts the
 * pixels it leaves unjudged. 0, or -2 if a uv lies outside its face's region. */
static inline int inst_ref_pixel(const struct rtri *tris, unsigned nt, unsigned x, unsigned y, struct pxref *p,
				 struct refstats *st, uint64_t *tie)
{
	const double cx = x + 0.5, cy = y + 0.5;
	int best = -1, second = -1;
	double z1 = INFINITY, b1 = 0, z2 = INFINITY, b2 = 0;
	for (unsigned t = 0; t < nt; t++) {
		if (!tris[t].front)
			continue;
		const double d = rtri_dist(&tris[t], cx, cy);
		if (fabs(d) < TRI_EDGE_EPS || d < 0)
			continue;               /* edges: ref_pixel_n() below skips the pixel */
		double z, b;
		inst_z(&tris[t], cx, cy, &z, &b);
		if (z < z1) {
			z2 = z1, b2 = b1, second = best;
			z1 = z, b1 = b, best = (int)t;
		} else if (z < z2) {
			z2 = z, b2 = b, second = (int)t;
		}
	}
	int e = ref_pixel_n(tris, nt, true, x, y, p, st);
	if (e || p->cls == PX_SKIP || best < 0)
		return e;
	if (second >= 0 && best / 12 != second / 12 && z2 - z1 < b1 + b2) {
		if (p->cls == PX_FACE)
			st->judged_face[p->face]--;
		p->cls = p->zcls = PX_SKIP;
		(*tie)++;
	}
	return 0;
}

static inline int inst_build_ref(struct pxref *px, unsigned w, unsigned h, const float mvpf[16], const double mv[16],
				 const struct vtx *v, const uint32_t *idx, const float (*off)[3], unsigned n,
				 struct refstats *st, struct rtri *tris, uint64_t *tie)
{
	*tie = 0;
	int e = inst_ref_tris(w, h, mvpf, mv, v, idx, off, n, st, tris);
	for (unsigned y = 0; y < h && !e; y++)
		for (unsigned x = 0; x < w && !e; x++)
			e = inst_ref_pixel(tris, 12 * n, x, y, &px[(size_t)y * w + x], st, tie);
	return e;
}

#endif /* ARIEL_PHASE4_INST_REF_H */
