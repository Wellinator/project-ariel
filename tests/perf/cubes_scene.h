/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the instanced-cubes scene and its CPU checks, shared by tests/perf/cubes.c (the SDK)
 * and tools/radv-compare/vkwork.c (Vulkan on RADV, sdk/PROPOSAL-radv-compare.md), so both sides draw and judge
 * the same thing. Moved here unchanged from cubes.c; the checks are described there:
 *   1. the small grid (SMALL_N cubes, SMALL_POSES poses) per pixel against inst_ref.h
 *      (small_ref() builds the reference, per_instance() the least visible cube);
 *   2. the large grid's geometry: every vertex inside the view volume (check_fit());
 *   3. (on the GPU side) one draw of N and N draws of one give equal images.
 * The large grid: N cubes on a ceil(sqrt N) grid (fill_grid()), one fixed pose (big_mvp()), the
 * camera far enough that the rotated grid fits with a margin (big_camera(); g_cam_scale is
 * check 2's control).
 */
#ifndef ARIEL_PHASE4_CUBES_SCENE_H
#define ARIEL_PHASE4_CUBES_SCENE_H

#include <inttypes.h>
#include <math.h>
#include <stdio.h>

#include "inst_ref.h"

#define SMALL_N         16u
#define SMALL_POSES     2u
#define MIN_PX          100u
#define BIG_YAW         35.0
#define BIG_PITCH       24.0

struct inst4 {
	float x, y, z, w;
};

/* the large grid's camera: far enough that the rotated grid fits the screen with a margin */
struct big_cam {
	double dist, radius, znear, zfar;
};

static double g_cam_scale = 1.0;      /* --camera-scale: the control of check 2 only */

static struct big_cam big_camera(unsigned n, double aspect)
{
	unsigned cols = 1;
	while (cols * cols < n)
		cols++;
	struct big_cam c;
	/* every corner lies within the grid's half diagonal plus a cube's half diagonal of the origin */
	c.radius = sqrt(2.0) * cols * INST_SPACING / 2 + CUBE_S * sqrt(3.0);
	const double t = tan(FOV_Y_DEG * M_PI / 360.0) * fmin(1.0, aspect);
	c.dist = fmax(INST_D, c.radius / (0.85 * t)) * g_cam_scale;
	c.znear = fmax(0.1, (c.dist - c.radius) * 0.5);
	c.zfar = c.dist + c.radius * 2;
	return c;
}

/* inst_build_mvp() with the large grid's near and far planes, the grid turned by yaw_deg (the
 * camera's radius holds for any yaw: it bounds every corner's distance from the origin) */
static void big_mvp_yaw(double mvp[16], double aspect, const struct big_cam *c, double yaw_deg)
{
	const double f = 1.0 / tan(FOV_Y_DEG * M_PI / 360.0);
	const double A = c->zfar / (c->znear - c->zfar), B = c->znear * c->zfar / (c->znear - c->zfar);
	const double P[16] = { f / aspect, 0, 0, 0, 0, -f, 0, 0, 0, 0, A, B, 0, 0, -1, 0 };
	const double cy = cos(yaw_deg * M_PI / 180), sy = sin(yaw_deg * M_PI / 180);
	const double cp = cos(BIG_PITCH * M_PI / 180), sp = sin(BIG_PITCH * M_PI / 180);
	const double Ry[16] = { cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0, 0, 0, 0, 1 };
	const double Rx[16] = { 1, 0, 0, 0, 0, cp, -sp, 0, 0, sp, cp, 0, 0, 0, 0, 1 };
	const double T[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -c->dist, 0, 0, 0, 1 };
	double mv[16];
	mat_mul(mv, Rx, Ry);
	mat_mul(mv, T, mv);
	mat_mul(mvp, P, mv);
}

/* the fixed pose of cubes and vkwork */
static void big_mvp(double mvp[16], double aspect, const struct big_cam *c)
{
	big_mvp_yaw(mvp, aspect, c, BIG_YAW);
}

static void fill_grid(struct inst4 *e, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		float o[3];
		inst_grid_offset(i, n, o);
		e[i] = (struct inst4){ o[0], o[1], o[2], 1.0f };
	}
}

/* Check 2: every vertex of every cube inside the view volume. The smallest margin, as a fraction
 * of w, over |x| <= w, |y| <= w, 0 <= z <= w; < 0 means a vertex outside. */
static double big_fit(const float mvpf[16], const struct vtx *v, const struct inst4 *e, unsigned n, double *wmin,
		      double *wmax)
{
	double m = INFINITY;
	*wmin = INFINITY, *wmax = -INFINITY;
	for (unsigned i = 0; i < n; i++)
		for (unsigned j = 0; j < NV; j++) {
			const float p[3] = { v[j].pos[0] + e[i].x, v[j].pos[1] + e[i].y, v[j].pos[2] + e[i].z };
			double c[4];
			for (unsigned r = 0; r < 4; r++)
				c[r] = (double)mvpf[r] * p[0] + (double)mvpf[4 + r] * p[1] + (double)mvpf[8 + r] * p[2] +
				       (double)mvpf[12 + r];
			*wmin = fmin(*wmin, c[3]), *wmax = fmax(*wmax, c[3]);
			if (c[3] <= 0)
				return -1;
			m = fmin(m, (c[3] - fabs(c[0])) / c[3]);
			m = fmin(m, (c[3] - fabs(c[1])) / c[3]);
			m = fmin(m, c[2] / c[3]);
			m = fmin(m, (c[3] - c[2]) / c[3]);
		}
	return m;
}

__attribute__((unused)) static int check_fit(unsigned n, unsigned w, unsigned h, const struct vtx *v, const struct inst4 *e, float mvpf[16])
{
	const struct big_cam cam = big_camera(n, (double)w / h);
	double mvp[16], wmin, wmax;
	big_mvp(mvp, (double)w / h, &cam);
	cube_mvp_floats(mvp, mvpf);
	const double m = big_fit(mvpf, v, e, n, &wmin, &wmax);
	printf("[%s] large grid: %u cubes, camera at %.2f (grid radius %.2f, near %.2f, far %.2f), w %.2f .. %.2f, "
	       "smallest view-volume margin %.4f of w%s\n", m > 0 ? "ok" : "ERROR", n, cam.dist, cam.radius, cam.znear,
	       cam.zfar, wmin, wmax, m, m > 0 ? "" : ": a cube is clipped or off screen");
	return m > 0 ? 0 : 3;
}

/* judged pixels per instance; returns the smallest count */
static uint64_t per_instance(const struct pxref *px, size_t npx, unsigned n)
{
	uint64_t cnt[INST_MAX] = { 0 }, mn = UINT64_MAX;
	for (size_t i = 0; i < npx; i++)
		if (px[i].cls == PX_FACE)
			cnt[px[i].tri / 12]++;
	for (unsigned i = 0; i < n; i++)
		mn = cnt[i] < mn ? cnt[i] : mn;
	return mn;
}

static void small_matrix(unsigned k, unsigned w, unsigned h, float mvpf[16], double mv[16])
{
	double mvp[16];
	inst_build_mvp(mvp, mv, (double)w / h, 35.0 + 47.0 * k, (k & 1) ? -24.0 : 24.0, INST_D);
	cube_mvp_floats(mvp, mvpf);
}

static struct rtri g_tris[INST_NT];

/* the small grid's reference for pose k; 0, or 3 */
__attribute__((unused)) static int small_ref(struct pxref *px, unsigned k, unsigned w, unsigned h, const struct vtx *v, const uint32_t *idx,
		     float mvpf[16])
{
	double mv[16];
	small_matrix(k, w, h, mvpf, mv);
	float off[SMALL_N][3];
	for (unsigned i = 0; i < SMALL_N; i++)
		inst_grid_offset(i, SMALL_N, off[i]);
	struct refstats st;
	uint64_t tie;
	if (inst_build_ref(px, w, h, mvpf, mv, v, idx, (const float (*)[3])off, SMALL_N, &st, g_tris, &tie)) {
		fprintf(stderr, "[ERROR] small grid pose %u: the reference failed\n", k);
		return 3;
	}
	const uint64_t mn = per_instance(px, (size_t)w * h, SMALL_N);
	printf("[%s] small grid pose %u: reference with %u front triangles, the least visible cube %" PRIu64
	       " judged px (>= %u), %" PRIu64 " depth-tie px not judged\n", mn >= MIN_PX ? "ok" : "ERROR", k,
	       st.front_tris, mn, MIN_PX, tie);
	return mn >= MIN_PX ? 0 : 3;
}

#endif /* ARIEL_PHASE4_CUBES_SCENE_H */
