/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 3 step 5: the CPU reference for the cube (cube_test, cube_kms).
 *
 * The scene, the geometry the SDK draws (24 vertices, 36 indices, one 24x4 texture: a 4x4
 * two-color checker per face), the matrix (Vulkan clip space), and the per-pixel expectation:
 * Vulkan's facing rule, the depth test LESS, perspective-correct uv, the nearest texel. A pixel is
 * judged only if its center is at least TRI_EDGE_EPS (1/32 px) from every projected triangle edge
 * and every projected checker line (cube_test.c explains the tolerance).
 */
#ifndef ARIEL_PHASE3_CUBE_REF_H
#define ARIEL_PHASE3_CUBE_REF_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "tri_ref.h"            /* TRI_EDGE_EPS */

#define TEX_W           24u                     /* 6 faces x 4 cells */
#define TEX_H           4u
#define NV              24u
#define NI              36u
#define CUBE_S          0.49                    /* half-size */
#define CUBE_D          2.15                    /* distance: w = 2.15 -+ 0.49 * sqrt(3) = 1.30 .. 3.00 */
#define FOV_Y_DEG       70.0
#define Z_NEAR          0.5
#define Z_FAR           10.0
#define Z_ULPS          (1.0 / 1048576.0)       /* 2^-20: 16 ulps of a z below 1 */

struct vtx {                                    /* the cube's vertex: binding 0, stride 20 */
	float pos[3], uv[2];
};
_Static_assert(sizeof(struct vtx) == 20, "vertex stride 20");

/* face f: outward normal n, right t, up b with t x b = n; corners BL, BR, TR, TL are then
 * counterclockwise seen from outside */
static const double k_face[6][3][3] = {
	{ { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },     /* +X */
	{ { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },     /* -X */
	{ { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },     /* +Y */
	{ { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },     /* -Y */
	{ { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },      /* +Z */
	{ { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } },    /* -Z */
};
static const char *const k_face_name[6] = { "+X", "-X", "+Y", "-Y", "+Z", "-Z" };
/* two colors per face, all twelve different (RGBA8, alpha 0xFF; bytes R, G, B, A in memory) */
static const uint32_t k_col[6][2] = {
	{ 0xFF2010E0u, 0xFFF0C040u }, { 0xFF30D020u, 0xFF8020A0u }, { 0xFFC03010u, 0xFF10A0F0u },
	{ 0xFF40F0F0u, 0xFF602060u }, { 0xFF0060C0u, 0xFFE0E020u }, { 0xFFA0A0A0u, 0xFF305030u },
};

static inline void build_cube(struct vtx v[NV], uint32_t idx[NI])
{
	static const int corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	for (unsigned f = 0; f < 6; f++) {
		for (unsigned c = 0; c < 4; c++) {
			struct vtx *p = &v[4 * f + c];
			for (unsigned i = 0; i < 3; i++)
				p->pos[i] = (float)(CUBE_S * (k_face[f][0][i] + corner[c][0] * k_face[f][1][i] +
							      corner[c][1] * k_face[f][2][i]));
			p->uv[0] = (float)((f + (corner[c][0] + 1) / 2.0) / 6.0);    /* the face's region, u */
			p->uv[1] = (float)((1 - corner[c][1]) / 2.0);              /* top row v = 0 */
		}
		static const unsigned tri[6] = { 0, 1, 2, 0, 2, 3 };
		for (unsigned i = 0; i < 6; i++)
			idx[6 * f + i] = 4 * f + tri[i];
	}
}

/* The cube with each face cut into n x n quads (cube_test --grid n; n = 1 is build_cube()): the same
 * surface, the same uv, more primitives. Face f's (n+1)^2 vertices are vertex f (n+1)^2 + j (n+1) + i
 * at (a, b) = (-1 + 2i/n, -1 + 2j/n) of the face's t, b axes (exact in binary for n = 1, 2, 4), uv as
 * build_cube(); quad (i, j) is the two triangles {BL, BR, TR}, {BL, TR, TL} of build_cube(), faces in
 * order, quads row-major. Then the triangle list is rotated by half a face (rot = n * n for n > 1):
 * draw triangle t is the mesh's triangle (t + rot) mod nt, so a boundary every 64 primitives falls
 * inside a face (vertices shared across it) instead of between two faces (none shared). Why: the NGG
 * subgroups (64 or 128 primitives, sdk/PROPOSAL-ngg.md); with n = 4, 192 triangles, rot 16, the draw's
 * triangles 64 and 128 are triangle 16 of faces 2 and 4. */
#define GRID_MAX        4u
#define NV_MAX          (6u * (GRID_MAX + 1) * (GRID_MAX + 1))
#define NT_MAX          (12u * GRID_MAX * GRID_MAX)
#define NI_MAX          (3u * NT_MAX)
_Static_assert(NT_MAX <= 256, "struct pxref's tri is 8 bits");

struct cube_mesh {
	unsigned n, nv, ni, nt, rot;
	struct vtx v[NV_MAX];
	uint32_t idx[NI_MAX];
	uint8_t face[NT_MAX];                   /* draw triangle -> face */
};

static inline void build_cube_mesh(struct cube_mesh *m, unsigned n)
{
	memset(m, 0, sizeof *m);
	m->n = n;
	if (n == 1) {                           /* exactly build_cube() */
		build_cube(m->v, m->idx);
		m->nv = NV;
		m->ni = NI;
		m->nt = NI / 3;
		for (unsigned t = 0; t < m->nt; t++)
			m->face[t] = (uint8_t)(t / 2);
		return;
	}
	const unsigned s = n + 1, fv = s * s, ft = 2 * n * n;
	m->nv = 6 * fv;
	m->nt = 6 * ft;
	m->ni = 3 * m->nt;
	m->rot = n * n;
	uint32_t tri[NT_MAX][3];
	for (unsigned f = 0; f < 6; f++) {
		for (unsigned j = 0; j <= n; j++)
			for (unsigned i = 0; i <= n; i++) {
				struct vtx *p = &m->v[f * fv + j * s + i];
				const double a = -1.0 + 2.0 * i / n, b = -1.0 + 2.0 * j / n;
				for (unsigned k = 0; k < 3; k++)
					p->pos[k] = (float)(CUBE_S * (k_face[f][0][k] + a * k_face[f][1][k] + b * k_face[f][2][k]));
				p->uv[0] = (float)((f + (double)i / n) / 6.0);
				p->uv[1] = (float)((double)(n - j) / n);       /* top row v = 0 */
			}
		for (unsigned j = 0; j < n; j++)
			for (unsigned i = 0; i < n; i++) {
				const uint32_t bl = f * fv + j * s + i, br = bl + 1, tl = bl + s, tr = tl + 1;
				uint32_t *t0 = tri[f * ft + 2 * (j * n + i)], *t1 = t0 + 3;
				t0[0] = bl, t0[1] = br, t0[2] = tr;
				t1[0] = bl, t1[1] = tr, t1[2] = tl;
			}
	}
	for (unsigned t = 0; t < m->nt; t++) {
		const unsigned src = (t + m->rot) % m->nt;
		memcpy(&m->idx[3 * t], tri[src], sizeof tri[src]);
		m->face[t] = (uint8_t)(src / ft);
	}
}

/* 4x4 row-major doubles */
static inline void mat_mul(double r[16], const double a[16], const double b[16])
{
	double t[16];
	for (unsigned i = 0; i < 4; i++)
		for (unsigned j = 0; j < 4; j++) {
			t[4 * i + j] = 0;
			for (unsigned k = 0; k < 4; k++)
				t[4 * i + j] += a[4 * i + k] * b[4 * k + j];
		}
	memcpy(r, t, sizeof t);
}

/* MVP = P * T(0, 0, -D) * Rx(pitch) * Ry(yaw); P: Vulkan clip space (y down, depth 0..1), view
 * along -z: x_c = f / aspect * x, y_c = -f * y, z_c = A z + B, w_c = -z */
static inline void build_mvp(double mvp[16], double mv[16], double aspect, double yaw_deg, double pitch_deg)
{
	const double f = 1.0 / tan(FOV_Y_DEG * M_PI / 360.0);
	const double A = Z_FAR / (Z_NEAR - Z_FAR), B = Z_NEAR * Z_FAR / (Z_NEAR - Z_FAR);
	const double P[16] = { f / aspect, 0, 0, 0, 0, -f, 0, 0, 0, 0, A, B, 0, 0, -1, 0 };
	const double cy = cos(yaw_deg * M_PI / 180), sy = sin(yaw_deg * M_PI / 180);
	const double cp = cos(pitch_deg * M_PI / 180), sp = sin(pitch_deg * M_PI / 180);
	const double Ry[16] = { cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0, 0, 0, 0, 1 };
	const double Rx[16] = { 1, 0, 0, 0, 0, cp, -sp, 0, 0, sp, cp, 0, 0, 0, 0, 1 };
	const double T[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -CUBE_D, 0, 0, 0, 1 };
	mat_mul(mv, Rx, Ry);
	mat_mul(mv, T, mv);
	mat_mul(mvp, P, mv);
}

/* The rotation cube_kms shows: frame k turns the model 0.75 degree in yaw, the pitch swings between
 * +28 and -28 degrees (yaw repeats every 480 frames, pitch every 720: 1440 distinct poses). Frame 0
 * is cube_test's default even pose (yaw 35, pitch 28). */
#define CUBE_POSES      1440u

static inline void cube_angles(unsigned k, double *yaw, double *pitch)
{
	*yaw = 35.0 + 0.75 * k;
	*pitch = 28.0 * cos(k * 0.5 * M_PI / 180.0);
}

/* the matrix as the VS's UBO holds it (std140 mat4: column-major floats) and the model-view */
static inline void cube_mvp_floats(const double mvp[16], float mvpf[16])
{
	for (unsigned col = 0; col < 4; col++)
		for (unsigned row = 0; row < 4; row++)
			mvpf[4 * col + row] = (float)mvp[4 * row + col];
}

static inline void cube_frame_matrix(unsigned k, unsigned w, unsigned h, float mvpf[16], double mv[16])
{
	double mvp[16], yaw, pitch;
	cube_angles(k, &yaw, &pitch);
	build_mvp(mvp, mv, (double)w / h, yaw, pitch);
	cube_mvp_floats(mvp, mvpf);
}

/* the RGBA8 texel as a B8G8R8A8 target stores it (bytes B, G, R, A) */
static inline uint32_t cube_bgra(uint32_t rgba)
{
	return (rgba & 0xFF00FF00u) | (rgba & 0xFFu) << 16 | (rgba >> 16 & 0xFFu);
}

/* Face f looks at the camera (at the origin of view space) iff its outward normal points toward
 * it: dot(R n, center) < 0, computed from the model-view matrix alone (not from the projection). */
static inline bool face_toward_camera(const double mv[16], unsigned f)
{
	double n[3], c[3];
	for (unsigned r = 0; r < 3; r++) {
		n[r] = c[r] = 0;
		for (unsigned i = 0; i < 3; i++) {
			n[r] += mv[4 * r + i] * k_face[f][0][i];
			c[r] += mv[4 * r + i] * CUBE_S * k_face[f][0][i];
		}
		c[r] += mv[4 * r + 3];
	}
	return n[0] * c[0] + n[1] * c[1] + n[2] * c[2] < 0;
}

/* one projected triangle of the reference */
struct rtri {
	double x[3], y[3], z[3], iw[3], uw[3], vw[3];   /* pixels, window z, 1/w, u/w, v/w */
	double nx[3], ny[3], c[3];                      /* edges: inside when nx*px + ny*py + c > 0 */
	double area2;                                   /* twice the screen area, signed as below */
	bool front;                                     /* Vulkan: counterclockwise in framebuffer space */
	unsigned face;
	double wmin, wmax;
};

static inline bool rtri_init(struct rtri *t, const double clip[3][4], const float uv[3][2], unsigned w, unsigned h)
{
	for (unsigned i = 0; i < 3; i++) {
		double iw = 1.0 / clip[i][3];
		t->x[i] = clip[i][0] * iw * (w / 2.0) + w / 2.0;        /* ariel_cmd_set_viewport(0, 0, w, h) */
		t->y[i] = clip[i][1] * iw * (h / 2.0) + h / 2.0;
		t->z[i] = clip[i][2] * iw;                              /* zmin 0, zmax 1 */
		t->iw[i] = iw;
		t->uw[i] = uv[i][0] * iw;
		t->vw[i] = uv[i][1] * iw;
	}
	t->wmin = fmin(clip[0][3], fmin(clip[1][3], clip[2][3]));
	t->wmax = fmax(clip[0][3], fmax(clip[1][3], clip[2][3]));
	/* Vulkan 28.7.1: a = -1/2 sum(x_i y_{i+1} - x_{i+1} y_i) in framebuffer coordinates (y down);
	 * a > 0 with VK_FRONT_FACE_COUNTER_CLOCKWISE is front facing */
	double s = 0;
	for (unsigned i = 0; i < 3; i++) {
		unsigned j = (i + 1) % 3;
		s += t->x[i] * t->y[j] - t->x[j] * t->y[i];
	}
	t->area2 = -s;
	t->front = t->area2 > 0;
	if (fabs(t->area2) < 1e-9)
		return false;
	/* inside of edge i -> j for either orientation: the sign of (e x (p - v_i)) equals that of the
	 * sum above */
	double sg = s > 0 ? 1.0 : -1.0;
	for (unsigned i = 0; i < 3; i++) {
		unsigned j = (i + 1) % 3;
		double ex = t->x[j] - t->x[i], ey = t->y[j] - t->y[i], len = sqrt(ex * ex + ey * ey);
		t->nx[i] = -ey * sg / len;
		t->ny[i] = ex * sg / len;
		t->c[i] = -(t->nx[i] * t->x[i] + t->ny[i] * t->y[i]);
	}
	return true;
}

/* smallest signed distance of (px, py) to the triangle's edges (positive inside) */
static inline double rtri_dist(const struct rtri *t, double px, double py)
{
	double m = INFINITY;
	for (unsigned i = 0; i < 3; i++)
		m = fmin(m, t->nx[i] * px + t->ny[i] * py + t->c[i]);
	return m;
}

/* screen-space barycentrics */
static inline void rtri_bary(const struct rtri *t, double px, double py, double l[3])
{
	double d = (t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (t->x[2] - t->x[0]) * (t->y[1] - t->y[0]);
	l[1] = ((px - t->x[0]) * (t->y[2] - t->y[0]) - (t->x[2] - t->x[0]) * (py - t->y[0])) / d;
	l[2] = ((t->x[1] - t->x[0]) * (py - t->y[0]) - (px - t->x[0]) * (t->y[1] - t->y[0])) / d;
	l[0] = 1.0 - l[1] - l[2];
}

/* perspective-correct (U, V) in texels and window z at (px, py) */
static inline void rtri_eval(const struct rtri *t, double px, double py, double *U, double *V, double *z)
{
	double l[3];
	rtri_bary(t, px, py, l);
	double iw = 0, uw = 0, vw = 0;
	for (unsigned i = 0; i < 3; i++) {
		iw += l[i] * t->iw[i];
		uw += l[i] * t->uw[i];
		vw += l[i] * t->vw[i];
	}
	*U = uw / iw * TEX_W;
	*V = vw / iw * TEX_H;
	*z = l[0] * t->z[0] + l[1] * t->z[1] + l[2] * t->z[2];
}

/* per-pixel expectations */
enum { PX_CLEAR = 0, PX_FACE = 1, PX_SKIP = 2 };
struct pxref {
	uint32_t color;
	float z, zbound;
	uint8_t cls, zcls, face, tri;
};

struct refstats {
	uint64_t judged_face[6], clear, skip_edge, skip_checker, zjudged, zclear, zskip;
	double grad_min, grad_max, wmin, wmax, zbound_max;
	unsigned front_tris;
};

/* The reference for one frame of nt triangles (draw triangle t: indices idx[3t..3t+2], on face
 * face[t]). cull_back: only front triangles are drawn; otherwise all, the depth test LESS keeping
 * the nearest. Returns -1 if the setup's facing does not match the geometry (the index winding
 * would be wrong). */
static inline int ref_tris_n(unsigned w, unsigned h, const float mvpf[16], const double mv[16], const struct vtx *v,
			     unsigned nv, const uint32_t *idx, const uint8_t *face, unsigned nt, struct refstats *st,
			     struct rtri *tris)
{
	memset(st, 0, sizeof *st);
	st->grad_min = INFINITY;
	st->wmin = INFINITY;
	/* clip positions from the float matrix and float vertices (the VS's inputs), in double */
	double clip[NV_MAX][4];
	if (nv > NV_MAX)
		return -1;
	for (unsigned i = 0; i < nv; i++)
		for (unsigned r = 0; r < 4; r++)
			clip[i][r] = (double)mvpf[4 * 0 + r] * v[i].pos[0] + (double)mvpf[4 * 1 + r] * v[i].pos[1] +
				     (double)mvpf[4 * 2 + r] * v[i].pos[2] + (double)mvpf[4 * 3 + r];
	for (unsigned t = 0; t < nt; t++) {
		double c3[3][4];
		float uv[3][2];
		for (unsigned k = 0; k < 3; k++) {
			if (idx[3 * t + k] >= nv)
				return -1;
			memcpy(c3[k], clip[idx[3 * t + k]], sizeof c3[k]);
			memcpy(uv[k], v[idx[3 * t + k]].uv, sizeof uv[k]);
		}
		if (!rtri_init(&tris[t], c3, uv, w, h))
			return -1;
		tris[t].face = face[t];
		/* Vulkan's facing (the screen area) must agree with the geometry: the index winding is
		 * counterclockwise seen from outside, so front = toward the camera */
		if (tris[t].front != face_toward_camera(mv, face[t]))
			return -1;
		st->front_tris += tris[t].front;
		if (tris[t].front) {
			st->wmin = fmin(st->wmin, tris[t].wmin);
			st->wmax = fmax(st->wmax, tris[t].wmax);
		}
	}
	/* faces: all triangles of a face must agree (implied by the check above; kept as a check of the
	 * face map itself) */
	for (unsigned t = 1; t < nt; t++)
		for (unsigned u = 0; u < t; u++)
			if (tris[t].face == tris[u].face && tris[t].front != tris[u].front)
				return -1;
	return 0;
}

static const uint8_t k_face12[12] = { 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5 };

/* the 12 triangles of build_cube() (cube_kms) */
static inline int ref_tris(unsigned w, unsigned h, const float mvpf[16], const double mv[16], const struct vtx *v,
			   const uint32_t *idx, struct refstats *st, struct rtri tris[12])
{
	return ref_tris_n(w, h, mvpf, mv, v, NV, idx, k_face12, 12, st, tris);
}

/* The expectation for pixel (x, y) (center x + 0.5, y + 0.5). 0, or -2 if a uv lies outside its
 * face's region (setup error). */
static inline int ref_pixel_n(const struct rtri *tris, unsigned nt, bool cull_back, unsigned x, unsigned y,
			      struct pxref *p, struct refstats *st)
{
	const double cxp = x + 0.5, cyp = y + 0.5;
	int best = -1, edge = 0;
	double bz = INFINITY;
	for (unsigned t = 0; t < nt; t++) {
		if (cull_back && !tris[t].front)
			continue;
		double d = rtri_dist(&tris[t], cxp, cyp);
		if (fabs(d) < TRI_EDGE_EPS) {
			edge = 1;
			continue;
		}
		if (d < 0)
			continue;
		double U, V, z;
		rtri_eval(&tris[t], cxp, cyp, &U, &V, &z);
		if (z < bz) {
			bz = z;
			best = (int)t;
		}
	}
	memset(p, 0, sizeof *p);
	if (edge) {
		p->cls = p->zcls = PX_SKIP;
		st->skip_edge++;
		st->zskip++;
		return 0;
	}
	if (best < 0) {
		p->cls = p->zcls = PX_CLEAR;
		st->clear++;
		st->zclear++;
		return 0;
	}
	const struct rtri *t = &tris[best];
	double U, V, z, Ux, Uy, Vx, Vy, zx, zy, d0, d1;
	const double e = 1e-3;
	rtri_eval(t, cxp, cyp, &U, &V, &z);
	rtri_eval(t, cxp + e, cyp, &Ux, &Vx, &zx);
	rtri_eval(t, cxp, cyp + e, &Uy, &Vy, &zy);
	double gU = hypot((Ux - U) / e, (Uy - U) / e), gV = hypot((Vx - V) / e, (Vy - V) / e);
	double gz = hypot((zx - z) / e, (zy - z) / e);
	/* depth: judged away from the edges */
	p->zcls = PX_FACE;
	p->z = (float)z;
	p->zbound = (float)(gz * TRI_EDGE_EPS + Z_ULPS);
	st->zjudged++;
	st->zbound_max = fmax(st->zbound_max, p->zbound);
	/* color: away from the checker lines too */
	d0 = fabs(U - nearbyint(U)) / gU;
	d1 = fabs(V - nearbyint(V)) / gV;
	st->grad_min = fmin(st->grad_min, fmin(gU, gV));
	st->grad_max = fmax(st->grad_max, fmax(gU, gV));
	if (d0 < TRI_EDGE_EPS || d1 < TRI_EDGE_EPS) {
		p->cls = PX_SKIP;
		st->skip_checker++;
		return 0;
	}
	int iu = (int)floor(U), iv = (int)floor(V);
	if (iu < 4 * (int)t->face || iu >= 4 * (int)t->face + 4 || iv < 0 || iv >= (int)TEX_H)
		return -2;      /* the uv of a face outside its region: setup error */
	p->cls = PX_FACE;
	p->face = (uint8_t)t->face;
	p->tri = (uint8_t)best;
	p->color = k_col[t->face][((iu - 4 * t->face) + iv) & 1];
	st->judged_face[t->face]++;
	return 0;
}

static inline int ref_pixel(const struct rtri tris[12], bool cull_back, unsigned x, unsigned y, struct pxref *p,
			    struct refstats *st)
{
	return ref_pixel_n(tris, 12, cull_back, x, y, p, st);
}

/* The reference for every pixel of one frame of a mesh (tris: m->nt entries). */
static inline int build_ref_mesh(struct pxref *px, unsigned w, unsigned h, const float mvpf[16], const double mv[16],
				 const struct cube_mesh *m, bool cull_back, struct refstats *st, struct rtri *tris)
{
	int e = ref_tris_n(w, h, mvpf, mv, m->v, m->nv, m->idx, m->face, m->nt, st, tris);
	for (unsigned y = 0; y < h && !e; y++)
		for (unsigned x = 0; x < w && !e; x++)
			e = ref_pixel_n(tris, m->nt, cull_back, x, y, &px[(size_t)y * w + x], st);
	return e;
}

#endif /* ARIEL_PHASE3_CUBE_REF_H */
