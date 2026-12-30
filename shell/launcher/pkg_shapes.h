/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer's part of the image atlas (launcher/library.h, lib_pkg_xy: right of the banner's shadow, in the
 * first row's height): its shapes, and the cells its packages' pictures are put in while its page is open (launcher/pkg_draw.h
 * pkd_pics_turn). Header-only. Checked by shell/pkg_draw_test.
 *
 *   shapes  white with alpha = coverage, 4 x 4 samples a pixel, coloured by the quad (as launcher/page_shapes.h): the empty tiles of a row's
 *           and of the panel's picture, the padlock and its disc in both sizes, the package's box in both sizes, the position bar's ends,
 *           and the Options button's three lines (stroke 3, butt caps, as launcher/prompt.h's shapes: drawn in its circle)
 *   cells   PKX_ROWS pictures of a row's size and one of each of the panel's two sizes, transparent until a picture is put there. The
 *           strip is as large with the page closed: 656 x 362 px at 1080 lines, in a place of the atlas nothing else uses
 *
 * The paths, viewBox 0 0 24 24, drawn for Ariel (the approved previews, 2026-12-29):
 *   lock     rect (5.5, 11) 13 x 9 rx 2, filled and stroked; M8.5 11V8a3.5 3.5 0 0 1 7 0v3; stroke 2.5
 *   box      M4 8l8-4 8 4v8.5l-8 4-8-4z M4 8l8 4 8-4 M12 12v8.5; stroke 1.5
 *   options  M6 7.5h12 M6 12h12 M6 16.5h12; stroke 3, butt caps
 */
#ifndef ARIEL_LAUNCHER_PKG_SHAPES_H
#define ARIEL_LAUNCHER_PKG_SHAPES_H

#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include "icons.h"
#include "page_shapes.h"

#define PKX_ROWS        8u      /* the rows in view are seven at most (pkg_screen.h PKS_VIEW and the one that fades) */
#define PKX_PIC         72      /* a row's picture, its corners */
#define PKX_PIC_R       12
#define PKX_BIG         192     /* the panel's two sizes, their corners */
#define PKX_MID         128
#define PKX_BIG_R       20

enum pkx_kind { PKX_TILE, PKX_TILE_BIG, PKX_TILE_MID, PKX_DISC, PKX_DISC_BIG, PKX_LOCK, PKX_LOCK_BIG, PKX_BOX, PKX_BOX_BIG, PKX_POS, PKX_OPTIONS,
	        PKX_NSHAPES, PKX_CELL_BIG = PKX_NSHAPES, PKX_CELL_MID, PKX_CELL, PKX_NKINDS = PKX_CELL + PKX_ROWS };

static inline unsigned pkx_d(unsigned k)
{
	static const unsigned char d[PKX_NSHAPES] = { PKX_PIC, PKX_BIG, PKX_MID, 32, 56, 20, 34, 44, 96, 4, 24 };
	return k < PKX_NSHAPES ? d[k] : k == PKX_CELL_BIG ? PKX_BIG : k == PKX_CELL_MID ? PKX_MID : PKX_PIC;
}
static inline unsigned pkx_px(unsigned k, unsigned h) { return (unsigned)ceil(pkx_d(k) * h / 1080.0); }

/* A region's place from the strip's corner. Three rows, a pixel between any two regions: the row's tile and the cells; the panel's cells
 * and tiles; the rest */
static inline void pkx_xy(unsigned k, unsigned h, unsigned *x, unsigned *y)
{
	static const unsigned char row1[] = { PKX_CELL_BIG, PKX_CELL_MID, PKX_TILE_BIG, PKX_TILE_MID },
	                           row2[] = { PKX_DISC, PKX_DISC_BIG, PKX_LOCK, PKX_LOCK_BIG, PKX_BOX, PKX_BOX_BIG, PKX_POS, PKX_OPTIONS };
	*x = *y = 0;
	if (k == PKX_TILE)
		return;
	if (k >= PKX_CELL) {
		*x = (k - PKX_CELL + 1) * (pkx_px(PKX_TILE, h) + 1);
		return;
	}
	*y = pkx_px(PKX_TILE, h) + 1;
	for (unsigned i = 0; i < sizeof row1; *x += pkx_px(row1[i], h) + 1, i++)
		if (row1[i] == k)
			return;
	*x = 0;
	*y += pkx_px(PKX_TILE_BIG, h) + 1;
	for (unsigned i = 0; i < sizeof row2 && row2[i] != k; i++)
		*x += pkx_px(row2[i], h) + 1;
}
static inline unsigned pkx_w(unsigned h)
{
	unsigned w = 0;
	for (unsigned k = 0, x, y; k < PKX_NKINDS; k++) {
		pkx_xy(k, h, &x, &y);
		w = x + pkx_px(k, h) > w ? x + pkx_px(k, h) : w;
	}
	return w;
}
static inline unsigned pkx_h(unsigned h)
{
	unsigned x, y;
	pkx_xy(PKX_BOX_BIG, h, &x, &y);
	return y + pkx_px(PKX_BOX_BIG, h);
}

static inline double pkx_round(double x, double y, double x0, double y0, double w, double h, double r)  /* the distance to a rounded box, signed */
{
	const double qx = fabs(x - x0 - w / 2) - w / 2 + r, qy = fabs(y - y0 - h / 2) - h / 2 + r;
	return hypot(qx > 0 ? qx : 0, qy > 0 ? qy : 0) + fmin(fmax(qx, qy), 0) - r;
}
/* (x, y), design units from the shape's corner, is inside it */
static inline int pkx_inside(unsigned k, double x, double y)
{
	const double d = pkx_d(k), u = x * 24 / d, v = y * 24 / d;
	switch (k) {
	case PKX_TILE:     return pkx_round(x, y, 0, 0, d, d, PKX_PIC_R) <= 0;
	case PKX_TILE_BIG:
	case PKX_TILE_MID: return pkx_round(x, y, 0, 0, d, d, PKX_BIG_R) <= 0;
	case PKX_DISC:
	case PKX_DISC_BIG:
	case PKX_POS:      return hypot(x - d / 2, y - d / 2) <= d / 2;
	case PKX_LOCK:
	case PKX_LOCK_BIG:
		return pkx_round(u, v, 5.5, 11, 13, 9, 2) <= 1.25 || icon_seg(u, v, 8.5, 11, 8.5, 8) <= 1.25 || icon_seg(u, v, 15.5, 8, 15.5, 11) <= 1.25 ||
		       icon_arc(u, v, 12, 8, 3.5, 180, 360) <= 1.25;
	case PKX_BOX:
	case PKX_BOX_BIG: {
		static const double p[6][2] = { { 4, 8 }, { 12, 4 }, { 20, 8 }, { 20, 16.5 }, { 12, 20.5 }, { 4, 16.5 } };
		return icon_poly(u, v, p, 6, 1, NULL) <= 0.75 || icon_seg(u, v, 4, 8, 12, 12) <= 0.75 || icon_seg(u, v, 12, 12, 20, 8) <= 0.75 ||
		       icon_seg(u, v, 12, 12, 12, 20.5) <= 0.75;
	}
	case PKX_OPTIONS:  return u >= 6 && u <= 18 && (fabs(v - 7.5) <= 1.5 || fabs(v - 12) <= 1.5 || fabs(v - 16.5) <= 1.5);
	}
	return 0;
}

static inline void pkx_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	for (unsigned k = 0; k < PKX_NSHAPES; k++) {
		const unsigned px = pkx_px(k, h);
		const double s = (double)px / pkx_d(k);
		unsigned kx, ky;
		pkx_xy(k, h, &kx, &ky);
		for (unsigned y = 0; y < px; y++)
			for (unsigned x = 0; x < px; x++) {
				unsigned m = 0;
				for (unsigned i = 0; i < 16; i++)
					m += (unsigned)pkx_inside(k, (x + (2 * (i % 4) + 1) / 8.0) / s, (y + (2 * (i / 4) + 1) / 8.0) / s);
				uint8_t *const p = rgba + ((size_t)(y0 + ky + y) * pitch + x0 + kx + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * m + 8) / 16);
			}
	}
}

#endif /* ARIEL_LAUNCHER_PKG_SHAPES_H */
