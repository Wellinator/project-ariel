/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 3: the CPU reference for the triangle (tri_test, tri_kms).
 *
 * The vertices go through the viewport transform the SDK programs for a viewport (0, 0, w, h)
 * (ariel_cmd_set_viewport(): scale = w/2, offset = w/2, y down as Vulkan), with the same float
 * operations; each pixel center (x + 0.5, y + 0.5) is then classified by its signed distance to
 * the three edges:
 *   TRI_IN   more than TRI_EDGE_EPS inside every edge
 *   TRI_OUT  more than TRI_EDGE_EPS outside some edge
 *   TRI_EDGE within TRI_EDGE_EPS of an edge: not judged. The hardware's coverage rule for centers
 *            exactly on an edge and its vertex snapping are not verified from a source.
 */
#ifndef ARIEL_PHASE3_TRI_REF_H
#define ARIEL_PHASE3_TRI_REF_H

#include <math.h>

#define TRI_EDGE_EPS    (1.0 / 32.0)    /* pixels; vertex snapping is at most 1/512 px at 1/256 */

struct tri_ref {
	double x[3], y[3];              /* pixels */
	double nx[3], ny[3], c[3];      /* edge i: inside when nx*px + ny*py + c > 0, unit normal */
};

enum { TRI_OUT, TRI_IN, TRI_EDGE };

/* clip = v0, v1, v2 in clip space (x, y). 0 ok, -1 degenerate (area < 1 px^2 * 2). */
static inline int tri_ref_init(struct tri_ref *t, const float clip[6], unsigned w, unsigned h)
{
	float sx = 0.5f * (float)w, sy = 0.5f * (float)h;
	for (unsigned i = 0; i < 3; i++) {
		t->x[i] = (double)(clip[2 * i] * sx + sx);
		t->y[i] = (double)(clip[2 * i + 1] * sy + sy);
	}
	double area = (t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (t->x[2] - t->x[0]) * (t->y[1] - t->y[0]);
	if (fabs(area) < 1.0)
		return -1;
	double s = area > 0 ? 1.0 : -1.0;
	for (unsigned i = 0; i < 3; i++) {
		unsigned j = (i + 1) % 3;
		double ex = t->x[j] - t->x[i], ey = t->y[j] - t->y[i];
		double len = sqrt(ex * ex + ey * ey);
		/* inside of edge i->j: cross(e, p - v_i) has the sign of the area */
		t->nx[i] = -ey * s / len;
		t->ny[i] = ex * s / len;
		t->c[i] = -(t->nx[i] * t->x[i] + t->ny[i] * t->y[i]);
	}
	return 0;
}

static inline double tri_ref_area(const struct tri_ref *t)
{
	return 0.5 * fabs((t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (t->x[2] - t->x[0]) * (t->y[1] - t->y[0]));
}

static inline int tri_ref_classify(const struct tri_ref *t, double px, double py)
{
	double m = INFINITY;
	for (unsigned i = 0; i < 3; i++) {
		double d = t->nx[i] * px + t->ny[i] * py + t->c[i];
		if (d < m)
			m = d;
	}
	return m > TRI_EDGE_EPS ? TRI_IN : m < -TRI_EDGE_EPS ? TRI_OUT : TRI_EDGE;
}

#endif /* ARIEL_PHASE3_TRI_REF_H */
