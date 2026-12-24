/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the system's own icon set (DESIGN/icons.md). Header-only: used by launcher/library.h (the atlas),
 * launcher/notif_draw.h (the banner) and shell/icons_test (its checks and its gallery).
 *
 * Every icon here is drawn for Ariel from simple geometry (segments, circular arcs, one filled polygon), no file
 * copied and none traced: the author's decision of 2026-12-22 (no Lucide, Material, Phosphor or any other set, no Sony
 * asset; the console's own icon style has no public source, docs/PS5-ALIGNMENT.md "The system's icons"). The rules
 * are the ones shell/design/home.html's icons already follow: a 24 x 24 grid (viewBox 0 0 24 24), a stroke of 2 units
 * (2.5 for the chevrons and the check, as home.html draws them), round caps and round joins, no fill except where an
 * icon is the filled form, drawn in one colour by the quad (ink; DESIGN.md's One Mint Rule keeps mint for focus).
 * shell/design/icons.html draws the same paths in SVG (shell/icons_test checks that every icon's name has its entry
 * there; the paths themselves are not compared).
 *
 *   name          paths (SVG, viewBox 0 0 24 24)                                              stroke
 *   download      M12 4v11  M7 10l5 5 5-5  M5 20h14                                           2
 *   gear          the ring of 8 teeth (32 points: per tooth i at 45i degrees, radius 7 at
 *                 +-14 degrees, 9.5 at +-9), closed; the circle r 3 about (12, 12)             2
 *   trophy        M7 4h10  M7 4v5a5 5 0 0 0 10 0V4  M7 5a2.5 2.5 0 0 0 0 5
 *                 M17 5a2.5 2.5 0 0 1 0 5  M12 14v6  M8 20h8                                  2
 *   document      M6 3h8l4 4v14H6z  M14 3v4h4  M9 12h6  M9 16h6                               2
 *   bell          M6 17V10a6 6 0 0 1 12 0v7  M4 17h16  M10.5 20.5h3  M12 3v1                 2
 *   star          home.html STAR_LINE: M12 2.8l2.8 5.9 6.4.8-4.7 4.4 1.2 6.4L12 17.2l-5.7 3.1
 *                 1.2-6.4-4.7-4.4 6.4-.8z                                                      2
 *   star-filled   home.html STAR, the same path filled (.tp-round svg.filled)                 2 (its edge)
 *   warning       home.html WG_WARN: M12 3.5L21.5 20h-19z  M12 10v4.5  M12 17.4v.1           2 (home.html 2.2)
 *   check         home.html CHECK: M5 12.5l4.5 4.5L19 7.5                                      2.5
 *   home          home.html HOMEG (the Home button's house): M4.5 11.5 12 5l7.5 6.5
 *                 M7 10v8.5h10V10                                                              2 (the .gb prompt 3)
 *   chevron-down  home.html's tab chevron: M6 9l6 6 6-6                                        2.5
 *
 * Baked on the CPU once per atlas as launcher/page_shapes.h does: each icon ICON_PX (24) px square at the screen's
 * scale s = h / 1080, n x n samples a pixel at the sub-pixel centres (the atlas uses 4), white with alpha = coverage,
 * in one row of their own, one pixel apart (library.h lib_icon_xy); the GPU draws each as one image quad coloured by
 * the quad (shell/ui_img.frag). A sample is inside when its distance to a segment or an arc is at most the stroke's
 * half width (that is round caps and round joins), or when it is inside the filled polygon.
 *
 *   icon_inside(k, u, v)                    the point (u, v), in viewBox units, inside icon k?
 *   icon_bake_one(rgba, pitch, x0, y0, k, px, n, shift)    icon k px square at (x0, y0)
 *   icon_px(h), icon_x(k, h), icon_row_w(h), icon_row_h(h)  the atlas row for a screen h lines tall
 *   icon_bake(rgba, pitch, x0, y0, h)       the row
 *
 * Controls of shell/icons_test only (icon_ctl): ICON_CTL_EMPTY (the bell draws nothing), ICON_CTL_SHIFT (every icon
 * moved 3 units right and down, out of its box), ICON_CTL_SAME (the trophy drawn as the download), ICON_CTL_HEAVY (the
 * gear's stroke 3 units, past the set's rule), ICON_CTL_NUDGE (every icon moved 1 unit right and down: still inside its
 * box, into the 1.5-unit clear band).
 */
#ifndef ARIEL_LAUNCHER_ICONS_H
#define ARIEL_LAUNCHER_ICONS_H

#include <math.h>
#include <stdint.h>

#define ICON_PX         24      /* the grid: viewBox 0 0 24 24, baked 24 px at 1080 lines (the bar's power icon's size) */
#define ICON_VIEW       24.0

enum icon_kind { ICON_DOWNLOAD, ICON_GEAR, ICON_TROPHY, ICON_DOCUMENT, ICON_BELL, ICON_STAR, ICON_STAR_FILLED,
	         ICON_WARNING, ICON_CHECK, ICON_HOME, ICON_CHEVRON_DOWN, ICON_NKINDS };
static const char *const icon_names[ICON_NKINDS] = { "download", "gear", "trophy", "document", "bell", "star",
	                                             "star-filled", "warning", "check", "home", "chevron-down" };
/* each icon's stroke width, units (the set's rule: 2, or 2.5 for the chevrons and the check) */
static const double icon_stroke[ICON_NKINDS] = { 2, 2, 2, 2, 2, 2, 2, 2, 2.5, 2, 2.5 };
/* filled icons (a filled polygon: no stroke weight to measure inside it) */
static inline int icon_is_filled(unsigned k) { return k == ICON_STAR_FILLED; }

enum { ICON_CTL_EMPTY = 1u << 0, ICON_CTL_SHIFT = 1u << 1, ICON_CTL_SAME = 1u << 2, ICON_CTL_HEAVY = 1u << 3,
       ICON_CTL_NUDGE = 1u << 4 };
static unsigned icon_ctl;

/* ---- the geometry ---- */

/* The distance from (x, y) to the segment (ax, ay)-(bx, by) (a zero-length one: to the point). */
static inline double icon_seg(double x, double y, double ax, double ay, double bx, double by)
{
	const double vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
	double t = l2 > 0 ? ((x - ax) * vx + (y - ay) * vy) / l2 : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const double dx = x - ax - t * vx, dy = y - ay - t * vy;
	return sqrt(dx * dx + dy * dy);
}

/* The distance from (x, y) to the arc of radius r about (cx, cy) from angle a0 to a1 (degrees, SVG's: 0 along +x, 90
 * along +y, the screen's clockwise; a0 < a1, the arc sweeping from a0 to a1). */
static inline double icon_arc(double x, double y, double cx, double cy, double r, double a0, double a1)
{
	const double pi = 3.14159265358979323846;
	double a = atan2(y - cy, x - cx) * 180.0 / pi;
	while (a < a0)
		a += 360.0;
	if (a <= a1)
		return fabs(sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r);
	const double e0x = cx + r * cos(a0 * pi / 180.0), e0y = cy + r * sin(a0 * pi / 180.0);
	const double e1x = cx + r * cos(a1 * pi / 180.0), e1y = cy + r * sin(a1 * pi / 180.0);
	const double d0 = hypot(x - e0x, y - e0y), d1 = hypot(x - e1x, y - e1y);
	return d0 < d1 ? d0 : d1;
}

/* The distance from (x, y) to the polyline p (n points), closed when set; *in: inside it (even-odd) when closed. */
static inline double icon_poly(double x, double y, const double (*p)[2], unsigned n, int closed, int *in)
{
	double d = 1e9;
	const unsigned segs = closed ? n : n - 1;
	for (unsigned i = 0; i < segs; i++) {
		const double e = icon_seg(x, y, p[i][0], p[i][1], p[(i + 1) % n][0], p[(i + 1) % n][1]);
		d = e < d ? e : d;
	}
	if (in) {
		int c = 0;
		for (unsigned i = 0, j = n - 1; i < n; j = i++)
			if ((p[i][1] > y) != (p[j][1] > y) &&
			    x < (p[j][0] - p[i][0]) * (y - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0])
				c = !c;
		*in = c;
	}
	return d;
}

/* The gear's ring: 8 teeth, tooth i at 45 i degrees: radius 7 at -14 and +14 degrees, 9.5 at -9 and +9. */
#define ICON_GEAR_N     32
static inline void icon_gear_pts(double (*p)[2])
{
	const double pi = 3.14159265358979323846;
	static const double da[4] = { -14, -9, 9, 14 }, rr[4] = { 7, 9.5, 9.5, 7 };
	for (unsigned i = 0; i < 8; i++)
		for (unsigned j = 0; j < 4; j++) {
			const double a = (45.0 * i + da[j]) * pi / 180.0;
			p[4 * i + j][0] = 12 + rr[j] * cos(a);
			p[4 * i + j][1] = 12 + rr[j] * sin(a);
		}
}

/* home.html STAR / STAR_LINE's ten points */
static const double icon_star_pts[10][2] = { { 12, 2.8 }, { 14.8, 8.7 }, { 21.2, 9.5 }, { 16.5, 13.9 }, { 17.7, 20.3 },
	                                     { 12, 17.2 }, { 6.3, 20.3 }, { 7.5, 13.9 }, { 2.8, 9.5 }, { 9.2, 8.7 } };

/* The distance from (u, v) to icon k's strokes; *fill: inside its filled polygon. */
static inline double icon_dist(unsigned k, double u, double v, int *fill)
{
	*fill = 0;
#define SEG(ax, ay, bx, by) d = fmin(d, icon_seg(u, v, ax, ay, bx, by))
	double d = 1e9;
	switch (k) {
	case ICON_DOWNLOAD:
		SEG(12, 4, 12, 15);
		SEG(7, 10, 12, 15);
		SEG(12, 15, 17, 10);
		SEG(5, 20, 19, 20);
		break;
	case ICON_GEAR: {
		static double p[ICON_GEAR_N][2];
		static int made;
		if (!made) {
			icon_gear_pts(p);
			made = 1;
		}
		d = fmin(icon_poly(u, v, (const double (*)[2])p, ICON_GEAR_N, 1, NULL),
		         fabs(hypot(u - 12, v - 12) - 3));
		break;
	}
	case ICON_TROPHY:
		SEG(7, 4, 17, 4);                                       /* the rim */
		SEG(7, 4, 7, 9);
		SEG(17, 4, 17, 9);
		d = fmin(d, icon_arc(u, v, 12, 9, 5, 0, 180));          /* the cup's foot, through the bottom */
		d = fmin(d, icon_arc(u, v, 7, 7.5, 2.5, 90, 270));      /* the left handle, through the left */
		d = fmin(d, icon_arc(u, v, 17, 7.5, 2.5, -90, 90));     /* the right handle, through the right */
		SEG(12, 14, 12, 20);
		SEG(8, 20, 16, 20);
		break;
	case ICON_DOCUMENT: {
		static const double p[5][2] = { { 6, 3 }, { 14, 3 }, { 18, 7 }, { 18, 21 }, { 6, 21 } };
		d = icon_poly(u, v, p, 5, 1, NULL);
		SEG(14, 3, 14, 7);
		SEG(14, 7, 18, 7);
		SEG(9, 12, 15, 12);
		SEG(9, 16, 15, 16);
		break;
	}
	case ICON_BELL:
		if (icon_ctl & ICON_CTL_EMPTY)
			return 1e9;
		SEG(6, 17, 6, 10);
		d = fmin(d, icon_arc(u, v, 12, 10, 6, 180, 360));       /* the dome, through the top */
		SEG(18, 10, 18, 17);
		SEG(4, 17, 20, 17);
		SEG(10.5, 20.5, 13.5, 20.5);
		SEG(12, 3, 12, 4);
		break;
	case ICON_STAR:
	case ICON_STAR_FILLED:
		d = icon_poly(u, v, icon_star_pts, 10, 1, k == ICON_STAR_FILLED ? fill : NULL);
		break;
	case ICON_WARNING: {
		static const double p[3][2] = { { 12, 3.5 }, { 21.5, 20 }, { 2.5, 20 } };
		d = icon_poly(u, v, p, 3, 1, NULL);
		SEG(12, 10, 12, 14.5);
		SEG(12, 17.4, 12, 17.5);
		break;
	}
	case ICON_CHECK:
		SEG(5, 12.5, 9.5, 17);
		SEG(9.5, 17, 19, 7.5);
		break;
	case ICON_HOME:
		SEG(4.5, 11.5, 12, 5);
		SEG(12, 5, 19.5, 11.5);
		SEG(7, 10, 7, 18.5);
		SEG(7, 18.5, 17, 18.5);
		SEG(17, 18.5, 17, 10);
		break;
	case ICON_CHEVRON_DOWN:
		SEG(6, 9, 12, 15);
		SEG(12, 15, 18, 9);
		break;
	}
#undef SEG
	return d;
}

/* Is (u, v), in viewBox units, inside icon k? */
static inline int icon_inside(unsigned k, double u, double v)
{
	if ((icon_ctl & ICON_CTL_SAME) && k == ICON_TROPHY)
		k = ICON_DOWNLOAD;
	if (icon_ctl & ICON_CTL_SHIFT) {
		u -= 3;
		v -= 3;
	}
	if (icon_ctl & ICON_CTL_NUDGE) {
		u -= 1;
		v -= 1;
	}
	double hw = icon_stroke[k] / 2.0;
	if ((icon_ctl & ICON_CTL_HEAVY) && k == ICON_GEAR)
		hw = 1.5;
	int fill = 0;
	const double d = icon_dist(k, u, v, &fill);
	return fill || d <= hw;
}

/* Bakes icon k, px square, at (x0, y0) into rgba (pitch in px), n x n samples a pixel (1 to 16); shift: units added
 * to the icon's position (0 for the design). */
static inline void icon_bake_one(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned k, unsigned px,
                                 unsigned n, double shift)
{
	const double s = px / ICON_VIEW;
	const unsigned nn = n * n;
	for (unsigned y = 0; y < px; y++)
		for (unsigned x = 0; x < px; x++) {
			unsigned c = 0;
			for (unsigned j = 0; j < n; j++)
				for (unsigned i = 0; i < n; i++)
					c += (unsigned)icon_inside(k, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
					                           (y + (2 * j + 1) / (2.0 * n)) / s - shift);
			uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + x0 + x) * 4;
			p[0] = p[1] = p[2] = 255;
			p[3] = (uint8_t)((255 * c + nn / 2) / nn);
		}
}

/* The atlas row for a screen h lines tall: every icon ICON_PX at the scale, one pixel apart. */
static inline unsigned icon_px(unsigned h) { return (unsigned)ceil(ICON_PX * h / 1080.0); }
static inline unsigned icon_x(unsigned k, unsigned h) { return k * (icon_px(h) + 1); }
static inline unsigned icon_row_w(unsigned h) { return icon_x(ICON_NKINDS, h); }
static inline unsigned icon_row_h(unsigned h) { return icon_px(h); }

static inline void icon_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	for (unsigned k = 0; k < ICON_NKINDS; k++)
		icon_bake_one(rgba, pitch, x0 + icon_x(k, h), y0, k, icon_px(h), 4, 0);
}

#endif /* ARIEL_LAUNCHER_ICONS_H */
