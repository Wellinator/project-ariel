/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the pills the title copy shows outside its page (shell/README.md, "The title copy in the launcher",
 * (2); DESIGN.md "Storage", "Progress elsewhere" and "The end"). Header-only: used by launcher/library.h (the atlas),
 * launcher/home.h (Home's card chip) and shell/copy_show_test. The toast's shapes (CS_TOAST_*, CS_TEDGE_*) are unused
 * since the 2026-12-22 commit (the toast's drawing gone, the notification banner in its place, launcher/notif_draw.h) but kept in
 * the atlas: cs_row_h reads CS_TOAST_L and launcher/library.h sizes the atlas's first row with it, so removing them
 * must change that too.
 *
 * The prototype (shell/design/home.html) draws them as boxes with `border-radius: var(--r-pill)` (999 px):
 *
 *   chip       Home's card chip (.card .chip: padding 2px 16px, t28: the 36 px line + 2 + 2)                  d 40
 *   toast      the toast (.toast: padding 10px 32px, t28, border 1px: the 36 px line + 10 + 10 + 1 + 1)       d 58
 *   toast-edge its 1px border (border 1px solid var(--line)): the end less the end 1 unit inside, the same
 *              centre                                                                                      d 58, 1 thick
 *
 * (read from the rules, not measured in Edge). Each is a pair of pill ends, the left one's disc centre at s d / 2
 * from its left edge, the right one's at s d / 2 from its right edge (launcher/page_shapes.h ps_in_end, ps_in_outline:
 * the same tests); the straight part between them is a solid rectangle (home.h cs_pill). Kept out of page_shapes.h:
 * its two rows fill the atlas's tile 2 (404 x 373 of 404 x 404 at 1080 lines, ui_layout_test), so these live in a row
 * of their own right of the boot's lockup (launcher/library.h lib_cs_xy).
 *
 * Baked on the CPU at the screen's scale s = h / 1080, n x n samples per pixel at the sub-pixel centres (the atlas uses
 * 4), white with alpha = coverage, in one row, each region one pixel apart.
 */
#ifndef ARIEL_LAUNCHER_COPY_SHAPES_H
#define ARIEL_LAUNCHER_COPY_SHAPES_H

#include <math.h>
#include <stdint.h>
#include "page_shapes.h"

enum cs_kind { CS_CHIP_L, CS_CHIP_R, CS_TOAST_L, CS_TOAST_R, CS_TEDGE_L, CS_TEDGE_R, CS_NKINDS };
static const char *const cs_names[CS_NKINDS] = { "chip-left", "chip-right", "toast-left", "toast-right",
	                                         "toast-edge-left", "toast-edge-right" };

#define CS_CHIP_D       40      /* .card .chip: padding 2px 16px, t28 (line-height 36px): 2 + 36 + 2 */
#define CS_TOAST_D      58      /* .toast: padding 10px 32px, t28, border 1px: 1 + 10 + 36 + 10 + 1 */
#define CS_EDGE_W       1       /* .toast: border 1px solid var(--line) */

static inline unsigned cs_d(unsigned k) { return k <= CS_CHIP_R ? CS_CHIP_D : CS_TOAST_D; }
static inline unsigned cs_h_px(unsigned k, unsigned h) { return (unsigned)ceil(cs_d(k) * h / 1080.0); }
static inline unsigned cs_w_px(unsigned k, unsigned h) { return (unsigned)ceil(cs_d(k) * h / 2160.0); }

/* A shape's x from the row's start; the row's size, for a screen h lines tall. */
static inline unsigned cs_x(unsigned k, unsigned h)
{
	unsigned x = 0;
	for (unsigned i = 0; i < k; i++)
		x += cs_w_px(i, h) + 1;
	return x;
}
static inline unsigned cs_row_w(unsigned h) { return cs_x(CS_NKINDS, h); }
/* the row's height: the toast's shape, the tallest (unused since the 2026-12-22 commit, still baked; launcher/library.h) */
static inline unsigned cs_row_h(unsigned h) { return cs_h_px(CS_TOAST_L, h); }

/* Is the point (x, y), in design units from the shape's top-left corner, inside shape k? cap: its width in units. */
static inline int cs_inside(unsigned k, double cap, double x, double y)
{
	const int right = k & 1;
	if (k >= CS_TEDGE_L)
		return ps_in_outline(CS_TOAST_D, CS_EDGE_W, right, cap, x, y);
	return ps_in_end(cs_d(k), right, cap, x, y);
}

/* Bakes the row for a screen h lines tall into rgba (pitch in px) at (x0, y0), n x n samples a pixel (n 1 to 16).
 * shift: units added to every shape's position (0 for the design; copy_show_test's control passes another). */
static inline void cs_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double shift,
                             unsigned n)
{
	const double s = h / 1080.0;
	const unsigned nn = n * n;
	for (unsigned k = 0; k < CS_NKINDS; k++) {
		const unsigned cw = cs_w_px(k, h), ch = cs_h_px(k, h), ex = x0 + cs_x(k, h);
		for (unsigned y = 0; y < ch; y++)
			for (unsigned x = 0; x < cw; x++) {
				unsigned c = 0;
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++)
						c += (unsigned)cs_inside(k, cw / s, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
						                         (y + (2 * j + 1) / (2.0 * n)) / s - shift);
				uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + ex + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * c + nn / 2) / nn);
			}
	}
}

static inline void cs_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	cs_bake_n(rgba, pitch, x0, y0, h, 0, 4);
}

#endif /* ARIEL_LAUNCHER_COPY_SHAPES_H */
