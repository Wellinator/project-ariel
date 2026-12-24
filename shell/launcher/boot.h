/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the boot screen (DESIGN.md "Boot"; shell/README.md "The boot screen"): the lockup centred on
 * deep-trench, then the screen fades to Home. Header-only: used by launcher/library.h (the atlas), launcher/home.h
 * (the scene), the launcher and shell/ui_layout_test.
 *
 * Step (g1): the mark at rest (the orbit's last picture: the stem in place, the moon as the i's dot) for the boot's
 * whole time; the orbit itself is step (g2), on the GPU.
 *
 * The geometry is the prototype's markup, character for character (shell/design/home.html, `.boot .lockup`: the
 * <svg viewBox="-38.75 -24.75 161.5 105.5"> 360 px tall, centred at (960, 520) of the 1080-line grid by
 * translate(-50%, -50%); ui_layout_test checks the strings are there): the orbit stroked 3.5 units wide (.bo), the
 * i's stem and the four letters 5.5 (.bw), round caps and joins, in ink; the moon a filled circle (.bm) in the focus
 * colour. A unit is 360 / 105.5 px at 1080 lines (Edge, measure/boot-1920.txt: the box 551.0781 x 360 at x 684.4609;
 * the width snapped to 1/64 px and the scale then the width's, 0.00007 px a unit less: 0.006 px over the box, not
 * modelled).
 *
 * The bake, as the wordmark's (launcher/brand.h): 4 x 4 samples a pixel at the sub-pixel centres, a sample inside a
 * stroke when within half its width of the flattened centre line, inside the moon when within its radius; each
 * shape's coverage k of 16 to 8 bits. Unlike the wordmark the lockup is baked composed: deep-trench, the ink at its
 * coverage over it, the moon at its coverage over that (the prototype's paint order), opaque. The layer over Home is
 * then one opaque picture faded as a whole: the box and four deep rectangles around it, none overlapping, each with
 * the layer's alpha, are exactly the prototype's .boot opacity over the composed Home (a quad per part over the
 * others would show them through each other). The rectangles sample the box's corner texel, deep-trench (checked
 * when baked).
 *
 * The time (measure/boot-1920.txt, startBoot / endBoot): the orbit waits 250 ms, runs 1.3 s, then 450 ms, so the
 * layer goes off by itself 2.0 s after it came on; then its opacity goes 1 -> 0 over 400 ms with --ease. Any button
 * ends it sooner: the fade starts at the press (Edge: 0.7 ms after the key). The prototype also fades the layer in
 * (300 ms) over a Home already there; the console has no picture before its first one, so the launcher's first frame
 * is the boot, opaque.
 */
#ifndef ARIEL_LAUNCHER_BOOT_H
#define ARIEL_LAUNCHER_BOOT_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include "brand.h"
#include "layout.h"
#include "move.h"

#define BOOT_VB_X       (-38.75)
#define BOOT_VB_Y       (-24.75)
#define BOOT_VB_W       161.5
#define BOOT_VB_H       105.5
#define BOOT_CX         960             /* .boot .lockup: left 960px, top 520px, translate(-50%, -50%) */
#define BOOT_CY         520
#define BOOT_BOX_H      360             /* height: 360px */
#define BOOT_WIDE       5.5             /* .bw */
#define BOOT_THIN       3.5             /* .bo */

#define BOOT_ORBIT_DELAY_MS 250         /* startBoot: orbit(..., 250, ...) */
#define BOOT_ORBIT_MS   1300            /* ORB.dur */
#define BOOT_HOLD_MS    450             /* then setTimeout(endBoot, 450) */
#define BOOT_END_MS     (BOOT_ORBIT_DELAY_MS + BOOT_ORBIT_MS + BOOT_HOLD_MS)
#define BOOT_FADE_MS    400             /* .boot: transition opacity 400ms var(--ease) */

/* The markup's paths: the stem and the letters (.bw), the orbit (.bo); the moon (.bm: cx, cy, r). */
static const char *const boot_wide[] = {
	"M62.54 16.00A50 50 0 0 1 62.54 40.00",
	"M26 16V40M26 28A12 12 0 1 1 2 28A12 12 0 1 1 26 28",
	"M40 40V16M40 28C40 20 45 16 52 16",
	"M76 28H100A12 12 0 1 0 96.5 36.5",
	"M112 2V33C112 38 115 40 119 40",
};
#define BOOT_NWIDE      (sizeof boot_wide / sizeof boot_wide[0])
static const char *const boot_thin[] = { "M53.43 -2.75A50 50 0 1 0 59.81 48.04" };
static const double boot_moon[3] = { 58.75, 5.70, 4.25 };

/* The lockup's place for a screen h lines tall, without the grid's x offset: its box's left and top (px, not
 * whole), px a unit, and the whole pixels the bake covers (x, y, w, h). */
struct boot_box { double l, t, s; int x, y; unsigned w, h; };
static inline struct boot_box boot_box_for(unsigned h)
{
	struct boot_box b;
	const double k = h / 1080.0;
	b.s = BOOT_BOX_H / BOOT_VB_H * k;
	b.l = BOOT_CX * k - BOOT_VB_W * b.s / 2;
	b.t = BOOT_CY * k - BOOT_BOX_H * k / 2;
	b.x = (int)floor(b.l);
	b.y = (int)floor(b.t);
	b.w = (unsigned)((int)ceil(b.l + BOOT_VB_W * b.s) - b.x);
	b.h = (unsigned)((int)ceil(b.t + BOOT_VB_H * b.s) - b.y);
	return b;
}

/* Marks in mask (one row of sample bits a pixel and sample row: mask[(y * bw + x) * n + j], bit i) the samples
 * within half units of the segments. */
static inline void boot_mark(uint16_t *mask, const struct boot_box *b, unsigned n, const struct brand_seg *seg, int ns,
                             double half)
{
	for (int k = 0; k < ns; k++) {
		const struct brand_seg *g = &seg[k];
		const double lo_x = (fmin(g->x0, g->x1) - half - BOOT_VB_X) * b->s + b->l - b->x;
		const double hi_x = (fmax(g->x0, g->x1) + half - BOOT_VB_X) * b->s + b->l - b->x;
		const double lo_y = (fmin(g->y0, g->y1) - half - BOOT_VB_Y) * b->s + b->t - b->y;
		const double hi_y = (fmax(g->y0, g->y1) + half - BOOT_VB_Y) * b->s + b->t - b->y;
		const int ax = lo_x < 0 ? 0 : (int)lo_x, bx = hi_x >= b->w ? (int)b->w - 1 : (int)hi_x;
		const int ay = lo_y < 0 ? 0 : (int)lo_y, by = hi_y >= b->h ? (int)b->h - 1 : (int)hi_y;
		for (int y = ay; y <= by; y++)
			for (int x = ax; x <= bx; x++)
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++) {
						const double ux = (b->x + x + (2 * i + 1) / (2.0 * n) - b->l) / b->s + BOOT_VB_X;
						const double uy = (b->y + y + (2 * j + 1) / (2.0 * n) - b->t) / b->s + BOOT_VB_Y;
						if (brand_dist2(g, ux, uy) <= half * half)
							mask[((size_t)y * b->w + x) * n + j] |= (uint16_t)(1u << i);
					}
	}
}

/* The two coverages for a screen h lines tall, b->w x b->h bytes each (pitch b->w): the ink's (the stem and the
 * letters at half_wide units, the orbit at half_thin) and the moon's, n x n samples a pixel (n 1 to 16), 8 bits
 * (255 k / n^2, rounded). half_*: the design's are BOOT_WIDE / 2 and BOOT_THIN / 2 (ui_layout_test's control passes
 * others). 0, or -1. */
static inline int boot_cover_n(uint8_t *ink, uint8_t *moon, unsigned h, unsigned n, double half_wide, double half_thin)
{
	static struct brand_seg seg[(BOOT_NWIDE + 1) * 4 * BRAND_STEPS];
	const struct boot_box b = boot_box_for(h);
	uint16_t *mask = n >= 1 && n <= 16 ? calloc((size_t)b.w * b.h * 2 * n, sizeof(uint16_t)) : NULL;
	if (!mask)
		return -1;
	int ns = brand_flatten_of(boot_wide, (unsigned)BOOT_NWIDE, seg, (int)(sizeof seg / sizeof seg[0]));
	if (ns >= 0)
		boot_mark(mask, &b, n, seg, ns, half_wide);
	const int nt = ns < 0 ? -1 : brand_flatten_of(boot_thin, 1, seg, (int)(sizeof seg / sizeof seg[0]));
	if (ns < 0 || nt < 0) {
		free(mask);
		return -1;
	}
	boot_mark(mask, &b, n, seg, nt, half_thin);
	uint16_t *mm = mask + (size_t)b.w * b.h * n;
	for (unsigned y = 0; y < b.h; y++)
		for (unsigned x = 0; x < b.w; x++)
			for (unsigned j = 0; j < n; j++)
				for (unsigned i = 0; i < n; i++) {
					const double dx = (b.x + x + (2 * i + 1) / (2.0 * n) - b.l) / b.s + BOOT_VB_X - boot_moon[0];
					const double dy = (b.y + y + (2 * j + 1) / (2.0 * n) - b.t) / b.s + BOOT_VB_Y - boot_moon[1];
					if (dx * dx + dy * dy <= boot_moon[2] * boot_moon[2])
						mm[((size_t)y * b.w + x) * n + j] |= (uint16_t)(1u << i);
				}
	const unsigned nn = n * n;
	for (unsigned r = 0; r < 2; r++)
		for (unsigned y = 0; y < b.h; y++)
			for (unsigned x = 0; x < b.w; x++) {
				unsigned k = 0;
				for (unsigned j = 0; j < n; j++)
					k += (unsigned)__builtin_popcount(mask[(((size_t)r * b.h + y) * b.w + x) * n + j]);
				(r ? moon : ink)[(size_t)y * b.w + x] = (uint8_t)((255 * k + nn / 2) / nn);
			}
	free(mask);
	return 0;
}

/* c over d at coverage a (8 bits), to the nearest 8-bit value. */
static inline uint8_t boot_over(unsigned d, unsigned c, unsigned a)
{
	return (uint8_t)((d * (255 - a) + c * a + 127) / 255);
}

/* Bakes the lockup composed in theme th (deep, ink, focus) for a screen h lines tall into rgba (pitch in px) at
 * (x0, y0), boot_box_for(h).w x .h, opaque. 0, or -1 (also when its corner texel, the rectangles' colour, is not
 * deep alone). */
static inline int boot_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, const struct ui_theme *th)
{
	const struct boot_box b = boot_box_for(h);
	uint8_t *ink = malloc((size_t)b.w * b.h), *moon = malloc((size_t)b.w * b.h);
	if (!ink || !moon || boot_cover_n(ink, moon, h, 4, BOOT_WIDE / 2, BOOT_THIN / 2) || ink[0] || moon[0]) {
		free(ink);
		free(moon);
		return -1;
	}
	for (unsigned y = 0; y < b.h; y++)
		for (unsigned x = 0; x < b.w; x++) {
			uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + x0 + x) * 4;
			const unsigned ai = ink[(size_t)y * b.w + x], am = moon[(size_t)y * b.w + x];
			for (unsigned c = 0; c < 3; c++) {
				const unsigned sh = 16 - 8 * c;
				const unsigned d = th->deep.rgb >> sh & 0xff, i = th->ink.rgb >> sh & 0xff, m = th->focus.rgb >> sh & 0xff;
				p[c] = boot_over(boot_over(d, i, ai), m, am);
			}
			p[3] = 255;
		}
	free(ink);
	free(moon);
	return 0;
}

/* The boot layer's opacity, k / 2048, ms after it came on, its fade begun at end_ms (BOOT_END_MS by itself, or the
 * press; negative: not yet): 2048 until then, 2048 (1 - ease) over BOOT_FADE_MS after, 0 once gone. */
static inline unsigned boot_alpha(double ms, double end_ms)
{
	if (end_ms < 0 || ms < end_ms)
		return 2048u;
	const double p = (ms - end_ms) / BOOT_FADE_MS;
	if (p >= 1.0)
		return 0;
	return (unsigned)lround(2048.0 * (1.0 - move_ease(p)));
}

#endif /* ARIEL_LAUNCHER_BOOT_H */
