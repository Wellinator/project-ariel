/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the wordmark "ariel" baked into the image atlas (shell/README.md, "The system UI in
 * the launcher", step 3; DESIGN.md, "Brand"). Header-only: used by launcher/library.h (the atlas),
 * launcher/home.h (the top bar) and shell/ui_layout_test.
 *
 * The geometry is the prototype's markup, character for character (shell/design/home.html, the
 * top bar's <svg viewBox="-2 -2 126 46">, drawn in a 126 x 46 px box at x 96, y 52 of the 1080-line
 * grid; ui_layout_test checks the strings are there): five stroked paths, 5.5 units wide with round
 * caps and joins, in the ink colour, and one filled circle, the i's dot, in the focus colour.
 * A stroke with round caps and joins covers exactly the points within half its width of the
 * centre line, so a sample is inside when its distance to the flattened centre line is at most
 * 2.75 units (lines exact; arcs and cubics cut into BRAND_STEPS pieces, chord error below 0.0002
 * units at radius 12).
 *
 * Like the focus ring (launcher/library.h), the shape is baked on the CPU at the screen's scale
 * (h / 1080 px per unit) when the atlas is built: 4 x 4 samples per pixel at the sub-pixel
 * centres, coverage k of 16, white with alpha = coverage, coloured by the quad. Two regions in one
 * tile: the strokes at the tile's corner, the dot one row below them; both are drawn at the same
 * screen position.
 */
#ifndef ARIEL_LAUNCHER_BRAND_H
#define ARIEL_LAUNCHER_BRAND_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define BRAND_VB_X      (-2.0)
#define BRAND_VB_Y      (-2.0)
#define BRAND_VB_W      126.0
#define BRAND_VB_H      46.0
#define BRAND_BOX_X     96              /* the box's corner in the 1080-line grid */
#define BRAND_BOX_Y     52
#define BRAND_STROKE    5.5
#define BRAND_STEPS     64              /* pieces per arc or cubic */

static const char *const brand_strokes[] = {
	"M26 16V40M26 28A12 12 0 1 1 2 28A12 12 0 1 1 26 28",
	"M40 40V16M40 28C40 20 45 16 52 16",
	"M64 16V40",
	"M76 28H100A12 12 0 1 0 96.5 36.5",
	"M112 2V33C112 38 115 40 119 40",
};
#define BRAND_NSTROKES  (sizeof brand_strokes / sizeof brand_strokes[0])
static const double brand_dot[3] = { 64, 5, 4.25 };    /* cx, cy, r: <circle class="mote"> */

/* The region's size in px for a screen h lines tall (the box scaled, rounded up). */
static inline unsigned brand_w(unsigned h) { return (unsigned)ceil(BRAND_VB_W * h / 1080.0); }
static inline unsigned brand_h(unsigned h) { return (unsigned)ceil(BRAND_VB_H * h / 1080.0); }

struct brand_seg { double x0, y0, x1, y1; };

/* The centre line of the np paths' strokes as segments; returns the count (or -1: a command it does
 * not read, or more than max). Absolute M, H, V, C and A only, as the markup uses (launcher/boot.h's
 * lockup too). */
static inline int brand_flatten_of(const char *const *paths, unsigned np, struct brand_seg *s, int max)
{
	int n = 0;
#define SEG(a, b, c, d) do { if (n == max) return -1; s[n++] = (struct brand_seg){ a, b, c, d }; } while (0)
	for (unsigned k = 0; k < np; k++) {
		const char *p = paths[k];
		double cx = 0, cy = 0;
		while (*p) {
			const char c = *p++;
			double v[7];
			const int need = c == 'M' ? 2 : c == 'H' || c == 'V' ? 1 : c == 'C' ? 6 : c == 'A' ? 7 : -1;
			if (need < 0)
				return -1;
			for (int i = 0; i < need; i++) {
				char *e;
				v[i] = strtod(p, &e);
				if (e == p)
					return -1;
				p = e;
				while (*p == ' ' || *p == ',')
					p++;
			}
			if (c == 'M') {
				cx = v[0];
				cy = v[1];
			} else if (c == 'H' || c == 'V') {
				const double nx = c == 'H' ? v[0] : cx, ny = c == 'V' ? v[0] : cy;
				SEG(cx, cy, nx, ny);
				cx = nx;
				cy = ny;
			} else if (c == 'C') {
				double px = cx, py = cy;
				for (int i = 1; i <= BRAND_STEPS; i++) {
					const double t = (double)i / BRAND_STEPS, u = 1 - t;
					const double x = u * u * u * cx + 3 * u * u * t * v[0] + 3 * u * t * t * v[2] + t * t * t * v[4];
					const double y = u * u * u * cy + 3 * u * u * t * v[1] + 3 * u * t * t * v[3] + t * t * t * v[5];
					SEG(px, py, x, y);
					px = x;
					py = y;
				}
				cx = v[4];
				cy = v[5];
			} else {
				/* SVG 1.1, appendix F.6.5: endpoint to centre form (no x-axis rotation here: v[2] is 0) */
				if (v[2] != 0)
					return -1;
				double rx = fabs(v[0]), ry = fabs(v[1]);
				const double x2 = v[5], y2 = v[6], dx = (cx - x2) / 2, dy = (cy - y2) / 2;
				const double lam = dx * dx / (rx * rx) + dy * dy / (ry * ry);
				if (lam > 1) {          /* F.6.6: radii too small are scaled up */
					rx *= sqrt(lam);
					ry *= sqrt(lam);
				}
				double num = rx * rx * ry * ry - rx * rx * dy * dy - ry * ry * dx * dx;
				const double den = rx * rx * dy * dy + ry * ry * dx * dx;
				double co = sqrt(num > 0 ? num / den : 0);
				if ((v[3] != 0) == (v[4] != 0))
					co = -co;
				const double ccx = co * rx * dy / ry + (cx + x2) / 2, ccy = -co * ry * dx / rx + (cy + y2) / 2;
				const double t1 = atan2((cy - ccy) / ry, (cx - ccx) / rx);
				double dt = atan2((y2 - ccy) / ry, (x2 - ccx) / rx) - t1;
				if (v[4] == 0 && dt > 0)
					dt -= 2 * M_PI;
				else if (v[4] != 0 && dt < 0)
					dt += 2 * M_PI;
				double px = cx, py = cy;
				for (int i = 1; i <= BRAND_STEPS; i++) {
					const double t = t1 + dt * i / BRAND_STEPS;
					const double x = i == BRAND_STEPS ? x2 : ccx + rx * cos(t);
					const double y = i == BRAND_STEPS ? y2 : ccy + ry * sin(t);
					SEG(px, py, x, y);
					px = x;
					py = y;
				}
				cx = x2;
				cy = y2;
			}
		}
	}
#undef SEG
	return n;
}

/* The wordmark's strokes as segments (brand_flatten_of over brand_strokes). */
static inline int brand_flatten(struct brand_seg *s, int max)
{
	return brand_flatten_of(brand_strokes, (unsigned)BRAND_NSTROKES, s, max);
}

static inline double brand_dist2(const struct brand_seg *s, double x, double y)
{
	const double ex = s->x1 - s->x0, ey = s->y1 - s->y0, l2 = ex * ex + ey * ey;
	double t = l2 > 0 ? ((x - s->x0) * ex + (y - s->y0) * ey) / l2 : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const double qx = s->x0 + t * ex - x, qy = s->y0 + t * ey - y;
	return qx * qx + qy * qy;
}

/* Bakes the two regions for a screen h lines tall into rgba (pitch in px): the strokes' coverage at
 * (x0, y0), the dot's at (x0, y0 + brand_h(h) + 1), with n x n samples a pixel (n 1 to 16; the atlas
 * uses 4) at the sub-pixel centres. half: the stroke's half width in units (the design's is
 * BRAND_STROKE / 2; ui_layout_test's control passes another). 0, or -1. */
static inline int brand_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double half,
                               unsigned n)
{
	static struct brand_seg seg[BRAND_NSTROKES * 4 * BRAND_STEPS];
	const int ns = brand_flatten(seg, (int)(sizeof seg / sizeof seg[0]));
	const unsigned bw = brand_w(h), bh = brand_h(h);
	/* one row of sample bits per pixel and sample row: mask[((r * bh + y) * bw + x) * n + j], bit i */
	uint16_t *mask = n >= 1 && n <= 16 ? calloc((size_t)bw * bh * 2 * n, sizeof(uint16_t)) : NULL;
	if (ns < 0 || !mask) {
		free(mask);
		return -1;
	}
	const double s = h / 1080.0;            /* px per unit */
	/* the strokes: each segment marks the samples within half of it, over its bounding box only */
	for (int k = 0; k < ns; k++) {
		const struct brand_seg *g = &seg[k];
		const double lo_x = (fmin(g->x0, g->x1) - half - BRAND_VB_X) * s, hi_x = (fmax(g->x0, g->x1) + half - BRAND_VB_X) * s;
		const double lo_y = (fmin(g->y0, g->y1) - half - BRAND_VB_Y) * s, hi_y = (fmax(g->y0, g->y1) + half - BRAND_VB_Y) * s;
		const int ax = lo_x < 0 ? 0 : (int)lo_x, bx = hi_x >= bw ? (int)bw - 1 : (int)hi_x;
		const int ay = lo_y < 0 ? 0 : (int)lo_y, by = hi_y >= bh ? (int)bh - 1 : (int)hi_y;
		for (int y = ay; y <= by; y++)
			for (int x = ax; x <= bx; x++)
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++) {
						const double ux = (x + (2 * i + 1) / (2.0 * n)) / s + BRAND_VB_X;
						const double uy = (y + (2 * j + 1) / (2.0 * n)) / s + BRAND_VB_Y;
						if (brand_dist2(g, ux, uy) <= half * half)
							mask[((size_t)y * bw + x) * n + j] |= (uint16_t)(1u << i);
					}
	}
	/* the dot */
	uint16_t *dm = mask + (size_t)bw * bh * n;
	for (unsigned y = 0; y < bh; y++)
		for (unsigned x = 0; x < bw; x++)
			for (unsigned j = 0; j < n; j++)
				for (unsigned i = 0; i < n; i++) {
					const double dx = (x + (2 * i + 1) / (2.0 * n)) / s + BRAND_VB_X - brand_dot[0];
					const double dy = (y + (2 * j + 1) / (2.0 * n)) / s + BRAND_VB_Y - brand_dot[1];
					if (dx * dx + dy * dy <= brand_dot[2] * brand_dot[2])
						dm[((size_t)y * bw + x) * n + j] |= (uint16_t)(1u << i);
				}
	const unsigned nn = n * n;
	for (unsigned r = 0; r < 2; r++)
		for (unsigned y = 0; y < bh; y++)
			for (unsigned x = 0; x < bw; x++) {
				unsigned k = 0;
				for (unsigned j = 0; j < n; j++)
					k += (unsigned)__builtin_popcount(mask[(((size_t)r * bh + y) * bw + x) * n + j]);
				uint8_t *p = rgba + ((size_t)(y0 + r * (bh + 1) + y) * pitch + x0 + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * k + nn / 2) / nn);
			}
	free(mask);
	return 0;
}

/* The atlas's bake: 4 x 4 samples, coverage k of 16, as the focus ring. */
static inline int brand_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double half)
{
	return brand_bake_n(rgba, pitch, x0, y0, h, half, 4);
}

#endif /* ARIEL_LAUNCHER_BRAND_H */
