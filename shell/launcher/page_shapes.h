/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title page's shapes (shell/README.md, "Step (e1)" and "Step (e2)"; DESIGN.md, "Layout", Title
 * page). Header-only: used by launcher/library.h (the atlas), launcher/home.h (the page) and shell/ui_layout_test.
 *
 * The prototype's title page (shell/design/home.html, #v-title) draws, in its action row, its crumb and its
 * Information sheet:
 *
 *   play     the Play pill's ends (.tp-play: height 72px, border-radius var(--r-pill)); two side by side are
 *            the round button's disc (.tp-round: 72 x 72, border-radius 50%)                              d 72
 *   ring     the ring's ends around it (.tp-ring: the box + 10 px a side, a 4px border, r-pill)           d 92, 4 thick
 *   chevron  the crumb's arrow (.crumb svg: 24 x 24, viewBox 0 0 24 24, path M15 6l-6 6 6 6,
 *            stroke-width 2.5, round caps and joins)                                                      24
 *   tri      the Play icon (.tp-play svg: 26 x 26, viewBox 0 0 24 24, path M7 4.5v15l12.5-7.5z, filled)   26
 *   dots     the Options icon (.tp-round svg.filled: 30 x 30, viewBox 0 0 24 24, circles cx 5, 12 and 19, cy 12,
 *            r 2, filled)                                                                                 30
 *   menu     Options' menu's corners (.tp-menu: border-radius 22px), nine parts as the sheet                  44
 *   menu-edge  its 1px border (border 1px solid var(--line))                                                44, 1 thick
 *   menu-it  a menu item's fill (.tp-menu .it.hl: border-radius 14px), nine parts                             28
 *   edge     the 1px border of the Play pill and of the round button, unfocused (.tp-play, .tp-round:
 *            border 1px solid var(--line)): the end less the end 1 unit inside, the same centre           d 72, 1 thick
 *   info     the Information icon (.tp-round svg: 30 x 30, viewBox 0 0 24 24, circle cx 12 cy 12 r 9 and
 *            path M12 11v6M12 7.5v.01, stroke-width 2, round caps; fill none)                              30
 *   sheet    the Information sheet's corners (.tp-sheet: border-radius var(--r-ring), 28px): a disc of
 *            diameter 56, drawn in nine parts (its quarters the corners)                                  56
 *   sheet-edge  the sheet's 1px border (border 1px solid var(--line)): the disc less the one 1 unit inside 56, 1 thick
 *   srow     Settings' rows and categories (.srow, .scat: border-radius 18px): a disc of diameter 36, drawn in
 *            nine parts as the sheet (step (f))                                                             36
 *   srow-ring  the focused row's outline (.srow.focused: outline 4px, outline-offset 6px; Chromium draws the
 *            outline of a rounded box with the radius grown by the offset and the width, 18 + 6 + 4): a disc
 *            of diameter 56 less the one 4 units inside                                                     56, 4 thick
 *   dot      the preview's source mark (.sprev .src i: 12 x 12, border-radius 50%, filled)                 12
 *   chev-r   Settings' row chevron (.srow .v svg: 22 x 22, viewBox 0 0 24 24, path M9 6l6 6-6 6,
 *            stroke-width 2.5, round caps and joins; home.html CHEV)                                    22
 *   power    the bar's power button's icon (.pwr svg: 24 x 24, viewBox 0 0 24 24, path M12 3v9 and the arc
 *            M17.142 6.872a8 8 0 1 1-10.284 0: the circle of radius 8 about (12, 13) open 40 degrees each side of
 *            its top; stroke-width 2, round caps; fill none). The standby symbol's shape (a line in a broken
 *            circle), drawn here, no file copied                                                           24
 *   bar      Storage's used-space bar's ends (.stbar: height 16px, border-radius var(--r-pill)); its parts are
 *            the ends cut to the part (home.h set_bar_part)                                               d 16
 *   chev-l   (the first row's last) a slider's left chevron while it adjusts (home.html CHEV_L: CHEV's path mirrored, M15 6l-6 6 6 6;
 *            Settings > Advanced's temperature limit, launcher/gclk_row.h)                                  22
 *   fbar     the copy's progress bar's ends (.fbar: height 6px, border-radius var(--r-pill); home.html .tp-store
 *            .pl .fbar, the message dialog's line, D2); its fill is the ends cut to it (home.h set_bar_part)       d 6
 *
 * (the boxes measured in Edge: shell/design/measure/home-1920.txt "box tpplay", "tpring", "crumbicon",
 * "tpplayicon", "tpinfo", "tpinfoicon", "tpinforing", "tpsheet"). The ends are pill ends as launcher/pill.h bakes
 * them (the left one's disc centre at s d / 2 from its left edge, the right one's at s d / 2 from its right edge);
 * the ring's is the outer end less the inner one, the same centre, a radius 4 smaller (the edge's: 1). The pill's
 * straight part is a solid rectangle, the ring's and the edge's two strips (home.h page_scene). Kept apart from
 * pill.h, whose kinds are checked against Edge's own rendering of measure/pill.html one for one.
 *
 * Baked on the CPU at the screen's scale s = h / 1080, n x n samples per pixel at the sub-pixel centres (the
 * atlas uses 4), white with alpha = coverage, in two rows (the first up to chev-l, the rest below it: one row is
 * wider than the atlas's tile), each region one pixel apart.
 */
#ifndef ARIEL_LAUNCHER_PAGE_SHAPES_H
#define ARIEL_LAUNCHER_PAGE_SHAPES_H

#include <math.h>
#include <stdint.h>

enum ps_kind { PS_PLAY_L, PS_PLAY_R, PS_RING_L, PS_RING_R, PS_CHEVRON, PS_TRI, PS_DOTS, PS_MENU, PS_MENU_EDGE, PS_MENU_IT,
	       PS_CHEV_L, PS_EDGE_L, PS_EDGE_R, PS_INFO, PS_SHEET, PS_SHEET_EDGE, PS_SROW, PS_SROW_RING, PS_DOT, PS_BAR_L, PS_BAR_R, PS_CHEV_R, PS_POWER,
	       PS_FBAR_L, PS_FBAR_R, PS_NKINDS };
static const char *const ps_names[PS_NKINDS] = { "play-left", "play-right", "ring-left", "ring-right", "chevron",
	                                         "tri", "dots", "menu", "menu-edge", "menu-it", "chev-left", "edge-left", "edge-right", "info", "sheet", "sheet-edge",
	                                         "srow", "srow-ring", "dot", "bar-left",
	                                         "bar-right", "chev-right", "power", "fbar-left", "fbar-right" };
#define PS_ROW2         PS_EDGE_L       /* the first kind of the second row */

#define PS_PLAY_D       72      /* .tp-play: height 72px; .tp-round: 72 x 72 */
#define PS_RING_D       92      /* .tp-ring: 72 + 2 x 10 */
#define PS_RING_W       4       /* .tp-ring: border 4px */
#define PS_EDGE_W       1       /* .tp-play, .tp-round, .tp-sheet: border 1px */
#define PS_CHEVRON_PX   24      /* .crumb svg: width and height 24px */
#define PS_TRI_PX       26      /* .tp-play svg: width and height 26px */
#define PS_INFO_PX      30      /* .tp-round svg: width and height 30px */
#define PS_SHEET_D      56      /* .tp-sheet: border-radius 28px (--r-ring), two of it */
#define PS_SROW_D       36      /* .srow, .scat: border-radius 18px, two of it */
#define PS_SROW_RING_D  56      /* .srow.focused: the outline's outer radius 18 + 6 + 4 = 28, two of it */
#define PS_SROW_RING_W  4       /* .srow.focused: outline 4px */
#define PS_DOT_D        12      /* .sprev .src i: width and height 12px, border-radius 50% */
#define PS_CHEV_R_PX    22      /* .srow .v svg: width and height 22px */
#define PS_MENU_D       44      /* .tp-menu: border-radius 22px, two of it */
#define PS_MENU_IT_D    28      /* .tp-menu .it: border-radius 14px, two of it */
#define PS_BAR_D        16      /* .stbar: height 16px, border-radius var(--r-pill) */
#define PS_POWER_PX     24      /* .pwr svg: width and height 24px */
#define PS_FBAR_D       6       /* .fbar: height 6px, border-radius var(--r-pill) (the copy's progress, home.html .tp-store .pl) */
#define PS_POWER_R      8.0     /* its arc: radius 8 about (12, 13), open PS_POWER_GAP degrees each side of the top */
#define PS_POWER_GAP    40.0
#define PS_VIEW       24.0    /* the icons' viewBox 0 0 24 24 */
#define PS_CHEVRON_HW   1.25    /* stroke-width 2.5, half of it */
#define PS_INFO_HW      1.0     /* stroke-width 2, half of it */

static inline int ps_is_end(unsigned k)
{
	return k <= PS_RING_R || k == PS_EDGE_L || k == PS_EDGE_R || k == PS_BAR_L || k == PS_BAR_R || k == PS_FBAR_L ||
	       k == PS_FBAR_R;
}

/* A shape's size in design units (an end: d / 2 wide, d tall) and in px for a screen h lines tall. */
static inline unsigned ps_d(unsigned k)
{
	switch (k) {
	case PS_PLAY_L: case PS_PLAY_R: case PS_EDGE_L: case PS_EDGE_R: return PS_PLAY_D;
	case PS_RING_L: case PS_RING_R: return PS_RING_D;
	case PS_CHEVRON: return PS_CHEVRON_PX;
	case PS_TRI: return PS_TRI_PX;
	case PS_INFO: case PS_DOTS: return PS_INFO_PX;
	case PS_MENU: case PS_MENU_EDGE: return PS_MENU_D;
	case PS_MENU_IT: return PS_MENU_IT_D;
	case PS_SROW: return PS_SROW_D;
	case PS_SROW_RING: return PS_SROW_RING_D;
	case PS_DOT: return PS_DOT_D;
	case PS_BAR_L: case PS_BAR_R: return PS_BAR_D;
	case PS_FBAR_L: case PS_FBAR_R: return PS_FBAR_D;
	case PS_CHEV_R: case PS_CHEV_L: return PS_CHEV_R_PX;
	case PS_POWER: return PS_POWER_PX;
	default: return PS_SHEET_D;
	}
}
static inline unsigned ps_h_px(unsigned k, unsigned h) { return (unsigned)ceil(ps_d(k) * h / 1080.0); }
static inline unsigned ps_w_px(unsigned k, unsigned h)
{
	return ps_is_end(k) ? (unsigned)ceil(ps_d(k) * h / 2160.0) : ps_h_px(k, h);
}

/* The x of a shape from its row's start, its row's y from the first row's top, and the size of the two rows, for a
 * screen h lines tall. */
static inline unsigned ps_x(unsigned k, unsigned h)
{
	unsigned x = 0;
	for (unsigned i = k >= PS_ROW2 ? PS_ROW2 : 0; i < k; i++)
		x += ps_w_px(i, h) + 1;
	return x;
}
static inline unsigned ps_row_h(unsigned h) { return ps_h_px(PS_RING_L, h); }
static inline unsigned ps_y(unsigned k, unsigned h) { return k >= PS_ROW2 ? ps_row_h(h) + 1 : 0; }
static inline unsigned ps_row_w(unsigned h)
{
	const unsigned a = ps_x(PS_ROW2 - 1, h) + ps_w_px(PS_ROW2 - 1, h) + 1, b = ps_x(PS_NKINDS, h);
	return a > b ? a : b;
}
static inline unsigned ps_rows_h(unsigned h) { return ps_y(PS_ROW2, h) + ps_h_px(PS_EDGE_L, h); }

/* The distance from (x, y) to the segment (ax, ay)-(bx, by). */
static inline double ps_seg(double x, double y, double ax, double ay, double bx, double by)
{
	const double vx = bx - ax, vy = by - ay;
	double t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy);
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const double dx = x - ax - t * vx, dy = y - ay - t * vy;
	return sqrt(dx * dx + dy * dy);
}

/* Inside a pill end of diameter d: the side's half disc and, past its centre, the straight part. cap: the end's
 * width in units. */
static inline int ps_in_end(double d, int right, double cap, double x, double y)
{
	const double r = d / 2.0, cx = right ? cap - r : r;
	if (y < 0 || y > d)
		return 0;
	if (right ? x <= cx : x >= cx)
		return 1;
	return (x - cx) * (x - cx) + (y - r) * (y - r) <= r * r;
}

/* Inside the outline w units thick of a pill end of diameter d: the end less the end w inside it, on the same
 * centre (its cap w units narrower). */
static inline int ps_in_outline(double d, double w, int right, double cap, double x, double y)
{
	return ps_in_end(d, right, cap, x, y) && !ps_in_end(d - 2 * w, right, cap - w, right ? x : x - w, y - w);
}

/* Inside a disc of diameter d whose box starts at (0, 0). */
static inline int ps_in_disc(double d, double x, double y)
{
	const double r = d / 2.0;
	return (x - r) * (x - r) + (y - r) * (y - r) <= r * r;
}

/* Is the point (x, y), in design units from the shape's top-left corner, inside shape k? cap: an end's width in
 * units (its px / s). */
static inline int ps_inside(unsigned k, double cap, double x, double y)
{
	switch (k) {
	case PS_PLAY_L:
	case PS_PLAY_R:
		return ps_in_end(PS_PLAY_D, k == PS_PLAY_R, cap, x, y);
	case PS_RING_L:
	case PS_RING_R:
		return ps_in_outline(PS_RING_D, PS_RING_W, k == PS_RING_R, cap, x, y);
	case PS_EDGE_L:
	case PS_EDGE_R:
		return ps_in_outline(PS_PLAY_D, PS_EDGE_W, k == PS_EDGE_R, cap, x, y);
	case PS_CHEVRON: {
		const double u = x * PS_VIEW / PS_CHEVRON_PX, v = y * PS_VIEW / PS_CHEVRON_PX;
		return ps_seg(u, v, 15, 6, 9, 12) <= PS_CHEVRON_HW || ps_seg(u, v, 9, 12, 15, 18) <= PS_CHEVRON_HW;
	}
	case PS_TRI: {
		/* the triangle (7, 4.5) (7, 19.5) (19.5, 12): right of its left edge, inside its two slanted ones */
		const double u = x * PS_VIEW / PS_TRI_PX, v = y * PS_VIEW / PS_TRI_PX;
		if (u < 7)
			return 0;
		const double top = 4.5 + (u - 7) * 7.5 / 12.5, bot = 19.5 - (u - 7) * 7.5 / 12.5;
		return v >= top && v <= bot;
	}
	case PS_INFO: {
		/* the circle's stroke (radius 9 about (12, 12), 2 wide), the stem (12, 11)-(12, 17) and the dot, the
		 * segment (12, 7.5)-(12, 7.51) with its round caps */
		const double u = x * PS_VIEW / PS_INFO_PX, v = y * PS_VIEW / PS_INFO_PX;
		return fabs(sqrt((u - 12) * (u - 12) + (v - 12) * (v - 12)) - 9) <= PS_INFO_HW ||
		       ps_seg(u, v, 12, 11, 12, 17) <= PS_INFO_HW || ps_seg(u, v, 12, 7.5, 12, 7.51) <= PS_INFO_HW;
	}
	case PS_DOTS: {
		const double u = x * PS_VIEW / PS_INFO_PX, v = y * PS_VIEW / PS_INFO_PX;
		return (u - 5) * (u - 5) + (v - 12) * (v - 12) <= 4 || (u - 12) * (u - 12) + (v - 12) * (v - 12) <= 4 ||
		       (u - 19) * (u - 19) + (v - 12) * (v - 12) <= 4;
	}
	case PS_MENU:
		return ps_in_disc(PS_MENU_D, x, y);
	case PS_MENU_EDGE:
		return ps_in_disc(PS_MENU_D, x, y) && !ps_in_disc(PS_MENU_D - 2 * PS_EDGE_W, x - PS_EDGE_W, y - PS_EDGE_W);
	case PS_MENU_IT:
		return ps_in_disc(PS_MENU_IT_D, x, y);
	case PS_SHEET:
		return ps_in_disc(PS_SHEET_D, x, y);
	case PS_SHEET_EDGE:
		return ps_in_disc(PS_SHEET_D, x, y) && !ps_in_disc(PS_SHEET_D - 2 * PS_EDGE_W, x - PS_EDGE_W, y - PS_EDGE_W);
	case PS_SROW:
		return ps_in_disc(PS_SROW_D, x, y);
	case PS_SROW_RING:
		return ps_in_disc(PS_SROW_RING_D, x, y) &&
		       !ps_in_disc(PS_SROW_RING_D - 2 * PS_SROW_RING_W, x - PS_SROW_RING_W, y - PS_SROW_RING_W);
	case PS_DOT:
		return ps_in_disc(PS_DOT_D, x, y);
	case PS_BAR_L:
	case PS_BAR_R:
		return ps_in_end(PS_BAR_D, k == PS_BAR_R, cap, x, y);
	case PS_FBAR_L:
	case PS_FBAR_R:
		return ps_in_end(PS_FBAR_D, k == PS_FBAR_R, cap, x, y);
	case PS_CHEV_R: {
		const double u = x * PS_VIEW / PS_CHEV_R_PX, v = y * PS_VIEW / PS_CHEV_R_PX;
		return ps_seg(u, v, 9, 6, 15, 12) <= PS_CHEVRON_HW || ps_seg(u, v, 15, 12, 9, 18) <= PS_CHEVRON_HW;
	}
	case PS_CHEV_L: {
		const double u = x * PS_VIEW / PS_CHEV_R_PX, v = y * PS_VIEW / PS_CHEV_R_PX;
		return ps_seg(u, v, 15, 6, 9, 12) <= PS_CHEVRON_HW || ps_seg(u, v, 9, 12, 15, 18) <= PS_CHEVRON_HW;
	}
	case PS_POWER: {
		const double u = x * PS_VIEW / PS_POWER_PX, v = y * PS_VIEW / PS_POWER_PX;
		const double g = PS_POWER_GAP * 3.14159265358979323846 / 180.0, ex = PS_POWER_R * sin(g),
		             ey = 13 - PS_POWER_R * cos(g);
		const double dx = u - 12, dy = v - 13, r = sqrt(dx * dx + dy * dy);
		/* the arc outside the gap (the angle from straight up at least the gap's), its two round caps, the line */
		return (fabs(r - PS_POWER_R) <= PS_INFO_HW && atan2(fabs(dx), -dy) >= g) ||
		       ps_seg(u, v, 12 + ex, ey, 12 + ex, ey + 0.001) <= PS_INFO_HW ||
		       ps_seg(u, v, 12 - ex, ey, 12 - ex, ey + 0.001) <= PS_INFO_HW || ps_seg(u, v, 12, 3, 12, 12) <= PS_INFO_HW;
	}
	}
	return 0;
}

/* Bakes the rows for a screen h lines tall into rgba (pitch in px) at (x0, y0), n x n samples a pixel (n 1 to 16).
 * shift: units added to every shape's position (0 for the design; ui_layout_test's control passes another). */
static inline void ps_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double shift,
                             unsigned n)
{
	const double s = h / 1080.0;
	const unsigned nn = n * n;
	for (unsigned k = 0; k < PS_NKINDS; k++) {
		const unsigned cw = ps_w_px(k, h), ch = ps_h_px(k, h), ex = x0 + ps_x(k, h), ey = y0 + ps_y(k, h);
		for (unsigned y = 0; y < ch; y++)
			for (unsigned x = 0; x < cw; x++) {
				unsigned c = 0;
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++)
						c += (unsigned)ps_inside(k, cw / s, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
						                         (y + (2 * j + 1) / (2.0 * n)) / s - shift);
				uint8_t *p = rgba + ((size_t)(ey + y) * pitch + ex + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * c + nn / 2) / nn);
			}
	}
}

static inline void ps_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	ps_bake_n(rgba, pitch, x0, y0, h, 0, 4);
}

#endif /* ARIEL_LAUNCHER_PAGE_SHAPES_H */
