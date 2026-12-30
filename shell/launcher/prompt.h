/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the pad's button prompt (DESIGN.md, "Hints and Button Prompts"). Header-only: used by
 * launcher/library.h (the atlas), launcher/home.h (the hint row), the overlay's drawings on the CPU canvas
 * (launcher/home_menu_draw.h, msg_draw.h, save_draw.h, osk_draw.h) and shell/ui_layout_test.
 *
 * The labels are PlayStation's for every pad (the author, 2026-12-22): the board works as a PlayStation, so
 * its layout is the standard, whatever a pad's own buttons say. By position: cross south, circle east, square
 * west, triangle north; L1 R1 L2 R2 R3 are text.
 *
 * A prompt is the prototype's `.gb` (shell/design/home.html; ui_layout_test checks the rule is there): a
 * 48 x 48 border box (`* { box-sizing: border-box }`), radius 50%, a 1 px border, the button's shape, an svg of
 * 24 x 24, centred in it (flex, both axes). In CSS's paint order, each a white-with-coverage region coloured by
 * its quad:
 *
 *   disc    the box's background: the circle r 24 at (24, 24)                      glass-strong
 *   border  the 1 px border: the ring 23 < r <= 24                                  line
 *   one of the four shapes (prompt_shape_inside)                                    ink
 *
 * Like the wordmark (launcher/brand.h), the regions are baked on the CPU at the screen's scale (h / 1080 px
 * per unit): 4 x 4 samples per pixel at the sub-pixel centres, coverage k of 16; white with alpha =
 * coverage. The six regions sit in a row, one pixel apart; each is drawn at the prompt's position. The CPU
 * canvas draws a shape from the same geometry and samples (prompt_shape_cover), with no atlas.
 */
#ifndef ARIEL_LAUNCHER_PROMPT_H
#define ARIEL_LAUNCHER_PROMPT_H

#include <math.h>
#include <stdint.h>

#define PROMPT_SIZE     48              /* DESIGN.md components.pad-prompt, home.html .gb */
#define PROMPT_GAP      14              /* home.html .hint: the gap between the prompt and its verb */
#define PROMPT_HINT_GAP 40              /* home.html .hints: the gap between two hints (DESIGN.md hint-gap) */

enum prompt_layer { PROMPT_DISC, PROMPT_BORDER, PROMPT_NLAYERS };
enum prompt_shape { PROMPT_CROSS, PROMPT_CIRCLE, PROMPT_SQUARE, PROMPT_TRIANGLE, PROMPT_NSHAPES };

/* The atlas's regions, in their row's order: the two layers, then the four shapes. */
enum { PROMPT_NREGIONS = PROMPT_NLAYERS + PROMPT_NSHAPES };
static const char *const prompt_region_names[PROMPT_NREGIONS] = { "disc", "border", "cross", "circle", "square", "triangle" };

/* The actions a hint names (home.html ACTS) that a circle shows: the face buttons. The shoulders and the
 * triggers (a tab, `.gs`) and Home (a drawn house) are not in the launcher yet. */
enum prompt_act { PROMPT_OK, PROMPT_BACK, PROMPT_FAV, PROMPT_SPACE, PROMPT_DEL, PROMPT_NACTS,
                  PROMPT_OPTIONS = PROMPT_NACTS };     /* the Options button: its mark is launcher/pkg_shapes.h PKX_OPTIONS, no shape of this row */

/* The shape of an action's button (home.html ACTS and PADSET): ok south, back east, fav and space north,
 * del west. */
static const enum prompt_shape prompt_shapes[PROMPT_NACTS] = {
	[PROMPT_OK] = PROMPT_CROSS, [PROMPT_BACK] = PROMPT_CIRCLE, [PROMPT_FAV] = PROMPT_TRIANGLE,
	[PROMPT_SPACE] = PROMPT_TRIANGLE, [PROMPT_DEL] = PROMPT_SQUARE,
};

/* ---- the shapes (home.html PADSET, in the svg's viewBox 0 0 24 24; `.gb svg`: stroke-width 3,
 * stroke-linejoin round, no fill, the default butt caps) ---- */

#define PROMPT_VIEW     24              /* the viewBox's side; .gb svg draws it 24 px wide, .kcut svg 18 */
#define PROMPT_STROKE   3
#define PROMPT_SHAPE_AT ((PROMPT_SIZE - PROMPT_VIEW) / 2)       /* the svg's corner in the circle's box */

/* Is (x, y) within the stroke's half width of the segment a-b? butt: only beside it (a butt cap), else around
 * its ends too (a round join). */
static inline int prompt_on_seg(double x, double y, double ax, double ay, double bx, double by, int butt)
{
	const double vx = bx - ax, vy = by - ay, r = PROMPT_STROKE / 2.0;
	double t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy);
	if (butt && (t < 0 || t > 1))
		return 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const double dx = x - ax - t * vx, dy = y - ay - t * vy;
	return dx * dx + dy * dy <= r * r;
}

/* Is (x, y), in the viewBox's units, on the shape's stroke? The one geometry of the atlas's regions and of the
 * CPU canvas. */
static inline int prompt_shape_inside(unsigned shape, double x, double y)
{
	const double r = PROMPT_STROKE / 2.0;
	switch (shape) {
	case PROMPT_CROSS:              /* M5 5 19 19M19 5 5 19 */
		return prompt_on_seg(x, y, 5, 5, 19, 19, 1) || prompt_on_seg(x, y, 19, 5, 5, 19, 1);
	case PROMPT_CIRCLE: {           /* cx 12 cy 12 r 7.5 */
		const double d = sqrt((x - 12) * (x - 12) + (y - 12) * (y - 12));
		return fabs(d - 7.5) <= r;
	}
	case PROMPT_SQUARE: {           /* x 5 y 5 width 14 height 14 rx 1: the outer corners' radius is 1 + r, the inner ones
		                         * are square (the half stroke is wider than the corner's radius) */
		const double ax = fabs(x - 12), ay = fabs(y - 12), dx = ax - 6, dy = ay - 6;
		if (ax < 7 - r && ay < 7 - r)
			return 0;
		return dx > 0 && dy > 0 ? dx * dx + dy * dy <= (1 + r) * (1 + r) : ax <= 7 + r && ay <= 7 + r;
	}
	case PROMPT_TRIANGLE:           /* M12 4.5 20 18.5H4z */
		return prompt_on_seg(x, y, 12, 4.5, 20, 18.5, 0) || prompt_on_seg(x, y, 20, 18.5, 4, 18.5, 0) ||
		       prompt_on_seg(x, y, 4, 18.5, 12, 4.5, 0);
	}
	return 0;
}

/* The coverage, 0 to 16 of 16, of the pixel (px, py) from the svg's corner by the shape drawn at k px per
 * viewBox unit: 4 x 4 samples, as the atlas's bake. */
static inline unsigned prompt_shape_cover(unsigned shape, int px, int py, double k)
{
	unsigned n = 0;
	for (unsigned j = 0; j < 4; j++)
		for (unsigned i = 0; i < 4; i++)
			n += (unsigned)prompt_shape_inside(shape, (px + (2 * i + 1) / 8.0) / k, (py + (2 * j + 1) / 8.0) / k);
	return n;
}

/* A region's side in px for a screen h lines tall (the box scaled, rounded up). */
static inline unsigned prompt_px(unsigned h) { return (unsigned)ceil(PROMPT_SIZE * h / 1080.0); }

/* Is the point (x, y), in units of the border box, inside the region's shape? */
static inline int prompt_inside(unsigned region, double x, double y)
{
	const double dx = x - 24, dy = y - 24, d2 = dx * dx + dy * dy;
	switch (region) {
	case PROMPT_DISC:   return d2 <= 24.0 * 24.0;
	case PROMPT_BORDER: return d2 <= 24.0 * 24.0 && d2 > 23.0 * 23.0;
	}
	return prompt_shape_inside(region - PROMPT_NLAYERS, x - PROMPT_SHAPE_AT, y - PROMPT_SHAPE_AT);
}

/* Bakes the six regions for a screen h lines tall into rgba (pitch in px), region L at
 * (x0 + L * (prompt_px(h) + 1), y0), with n x n samples a pixel (n 1 to 16; the atlas uses 4). shift: units
 * added to every shape's position (0 for the design; ui_layout_test's control passes another). */
static inline void prompt_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double shift,
                                 unsigned n)
{
	const unsigned px = prompt_px(h), nn = n * n;
	const double s = h / 1080.0;            /* px per unit */
	for (unsigned l = 0; l < PROMPT_NREGIONS; l++)
		for (unsigned y = 0; y < px; y++)
			for (unsigned x = 0; x < px; x++) {
				unsigned k = 0;
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++)
						k += (unsigned)prompt_inside(l, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
						                             (y + (2 * j + 1) / (2.0 * n)) / s - shift);
				uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + x0 + l * (px + 1) + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * k + nn / 2) / nn);
			}
}

/* The row's width: every region and the pixel after it. */
static inline unsigned prompt_row_w(unsigned h) { return PROMPT_NREGIONS * (prompt_px(h) + 1); }

/* The atlas's bake: 4 x 4 samples, as the focus ring and the wordmark. */
static inline void prompt_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	prompt_bake_n(rgba, pitch, x0, y0, h, 0, 4);
}

#endif /* ARIEL_LAUNCHER_PROMPT_H */
