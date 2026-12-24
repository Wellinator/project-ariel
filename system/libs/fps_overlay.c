// SPDX-License-Identifier: MIT
/* Project Ariel - the frame-rate counter's picture (sdk/PROPOSAL-overlay-plane.md, ariel-run --fps).
 *
 * "<n> fps" in 5 x 7 cells scaled ARIEL_FPS_SCALE times, light on a dark translucent box, into a
 * premultiplied ARGB8888 buffer of the overlay plane (the plane's default blend). The shapes are those
 * of a seven-segment display, stored as rows the compiler computes from each glyph's segments; no font
 * was used. n above 999 is drawn as 999. */
#include <stdio.h>
#include "fps_overlay.h"

/* The segments, by their usual letters:   aaaaa   a is row 0, g row 3, d row 6, all five columns;
 *                                         f   b   f and b are the left and right columns of rows 0-3,
 *                                         f   b   e and c those of rows 3-6. Neighbours share a corner.
 *                                         ggggg
 *                                         e   c
 *                                         e   c
 *                                         ddddd */
enum { SA = 1, SB = 2, SC = 4, SD = 8, SE = 16, SF = 32, SG = 64 };

/* a row: bit 4 is the leftmost column. bar: the row's horizontal segment; left, right: the verticals crossing it */
#define ROW(m, bar, left, right) \
	(uint8_t)(((m) & (bar) ? 0x1f : 0) | ((m) & (left) ? 0x10 : 0) | ((m) & (right) ? 0x01 : 0))
#if FPS_MUTATION == 2           /* test_fps_m2: f and b swapped */
#define UL SB
#define UR SF
#else
#define UL SF
#define UR SB
#endif
#define GLYPH(m) { \
	ROW(m, SA, UL, UR), ROW(m, 0, UL, UR), ROW(m, 0, UL, UR), ROW(m, SG, UL | SE, UR | SC), \
	ROW(m, 0, SE, SC), ROW(m, 0, SE, SC), ROW(m, SD, SE, SC) }

static const uint8_t g_glyph[13][7] = {
	GLYPH(SA | SB | SC | SD | SE | SF),             /* 0 */
	GLYPH(SB | SC),                                 /* 1 */
	GLYPH(SA | SB | SD | SE | SG),                  /* 2 */
	GLYPH(SA | SB | SC | SD | SG),                  /* 3 */
	GLYPH(SB | SC | SF | SG),                       /* 4 */
	GLYPH(SA | SC | SD | SF | SG),                  /* 5 */
	GLYPH(SA | SC | SD | SE | SF | SG),             /* 6 */
	GLYPH(SA | SB | SC),                            /* 7 */
#if FPS_MUTATION == 1           /* test_fps_m1: the 8 without its middle bar */
	GLYPH(SA | SB | SC | SD | SE | SF),
#else
	GLYPH(SA | SB | SC | SD | SE | SF | SG),        /* 8 */
#endif
	GLYPH(SA | SB | SC | SD | SF | SG),             /* 9 */
	GLYPH(SA | SE | SF | SG),                       /* f */
	GLYPH(SA | SB | SE | SF | SG),                  /* p */
	GLYPH(SA | SC | SD | SF | SG),                  /* s, the 5's shape */
};

static int glyph_index(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	return c == 'f' ? 10 : c == 'p' ? 11 : c == 's' ? 12 : -1;
}

void ariel_fps_draw(uint32_t *px, unsigned pitch_px, unsigned w, unsigned h, unsigned fps)
{
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++)
			px[(size_t)y * pitch_px + x] = ARIEL_FPS_BOX;
	char text[16];
	snprintf(text, sizeof text, "%u fps", fps > 999 ? 999u : fps);
	const unsigned s = ARIEL_FPS_SCALE, y0 = (h > 7 * s) ? (h - 7 * s) / 2 : 0;
	unsigned x0 = ARIEL_FPS_MARGIN;
	for (const char *c = text; *c; c++, x0 += 6 * s) {
		int g = glyph_index(*c);
		for (unsigned r = 0; g >= 0 && r < 7; r++)
			for (unsigned col = 0; col < 5; col++) {
				if (!(g_glyph[g][r] & (0x10u >> col)))
					continue;
				for (unsigned dy = 0; dy < s; dy++)
					for (unsigned dx = 0; dx < s; dx++) {
						unsigned x = x0 + col * s + dx, y = y0 + r * s + dy;
						if (x < w && y < h)
							px[(size_t)y * pitch_px + x] = ARIEL_FPS_TEXT;
					}
			}
	}
}
