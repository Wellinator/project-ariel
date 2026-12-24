/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the pill shape of the top bar (shell/README.md, "Step (b)"; DESIGN.md, "Navigation").
 * Header-only: used by launcher/library.h (the atlas), launcher/home.h (the bar) and shell/ui_layout_test.
 *
 * A pill is the prototype's box with `border-radius: var(--r-pill)` (999 px, shell/design/home.html): a
 * rectangle d tall whose two ends are half discs of radius d / 2. The bar has three of them, by height:
 *
 *   bar     the tabs' glass (.tabs: a 40 px line + 6 + 6 padding of the tab + 6 + 6 of the bar)    64
 *   tab     the current tab's fill (.tab: the 40 px line + 6 + 6)                                     52
 *   status  the status pill (.status: the 36 px line + 6 + 6)                                         48
 *
 * (the heights are measured, shell/design/measure/home-1920.txt "box"; ui_layout_test checks them). A pill
 * is drawn as three pieces of one colour: its left end and its right end, image quads of the two ends baked
 * here, and the straight part between them, a solid rectangle (ui_rect). No piece overlaps another, so a
 * translucent colour is laid once on every pixel.
 *
 * The ends are baked on the CPU at the screen's scale s = h / 1080 like the prompt (launcher/prompt.h): 4 x 4
 * samples per pixel at the sub-pixel centres, white with alpha = coverage. An end is cap_px = ceil(s d / 2)
 * wide and h_px = ceil(s d) tall; the left end's disc centre is at s d / 2 from its left edge, the right
 * end's at s d / 2 from its right edge, and past the centre (only when s d / 2 is not whole) the end is the
 * straight part. At 1080 and 2160 lines every end is exactly a half disc.
 */
#ifndef ARIEL_LAUNCHER_PILL_H
#define ARIEL_LAUNCHER_PILL_H

#include <math.h>
#include <stdint.h>

enum pill_kind { PILL_BAR, PILL_TAB, PILL_STATUS, PILL_NKINDS };
enum pill_side { PILL_LEFT, PILL_RIGHT };

static const unsigned pill_d[PILL_NKINDS] = { 64, 52, 48 };
static const char *const pill_names[PILL_NKINDS] = { "bar", "tab", "status" };

static inline unsigned pill_h_px(unsigned kind, unsigned h) { return (unsigned)ceil(pill_d[kind] * h / 1080.0); }
static inline unsigned pill_cap_px(unsigned kind, unsigned h) { return (unsigned)ceil(pill_d[kind] * h / 2160.0); }

/* Is the point (x, y), in design units from the end's top-left corner, inside the end? cap: the end's width
 * in units (cap_px / s). */
static inline int pill_inside(unsigned kind, unsigned side, double cap, double x, double y)
{
	const double r = pill_d[kind] / 2.0, cx = side == PILL_LEFT ? r : cap - r;
	if (y < 0 || y > pill_d[kind])
		return 0;
	if (side == PILL_LEFT ? x >= cx : x <= cx)
		return 1;                       /* the straight part */
	return (x - cx) * (x - cx) + (y - r) * (y - r) <= r * r;
}

/* The two ends of the kinds in a row, each region one pixel apart: kind k's left end, then its right end. The
 * x of an end from the row's start, for a screen h lines tall. */
static inline unsigned pill_end_x(unsigned kind, unsigned side, unsigned h)
{
	unsigned x = 0;
	for (unsigned k = 0; k < kind; k++)
		x += 2 * (pill_cap_px(k, h) + 1);
	return x + side * (pill_cap_px(kind, h) + 1);
}

/* The row's width and height in px. */
static inline unsigned pill_row_w(unsigned h) { return pill_end_x(PILL_NKINDS, PILL_LEFT, h); }
static inline unsigned pill_row_h(unsigned h) { return pill_h_px(PILL_BAR, h); }

/* Bakes the ends for a screen h lines tall into rgba (pitch in px) at (x0, y0), n x n samples a pixel (n 1 to
 * 16; the atlas uses 4). shift: units added to every shape's position (0 for the design; ui_layout_test's
 * control passes another). */
static inline void pill_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double shift,
                               unsigned n)
{
	const double s = h / 1080.0;            /* px per unit */
	const unsigned nn = n * n;
	for (unsigned k = 0; k < PILL_NKINDS; k++)
		for (unsigned side = 0; side < 2; side++) {
			const unsigned cw = pill_cap_px(k, h), ch = pill_h_px(k, h), ex = x0 + pill_end_x(k, side, h);
			for (unsigned y = 0; y < ch; y++)
				for (unsigned x = 0; x < cw; x++) {
					unsigned c = 0;
					for (unsigned j = 0; j < n; j++)
						for (unsigned i = 0; i < n; i++)
							c += (unsigned)pill_inside(k, side, cw / s, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
							                           (y + (2 * j + 1) / (2.0 * n)) / s - shift);
					uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + ex + x) * 4;
					p[0] = p[1] = p[2] = 255;
					p[3] = (uint8_t)((255 * c + nn / 2) / nn);
				}
		}
}

static inline void pill_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	pill_bake_n(rgba, pitch, x0, y0, h, 0, 4);
}

#endif /* ARIEL_LAUNCHER_PILL_H */
