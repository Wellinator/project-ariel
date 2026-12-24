/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: drawing on the CPU into the overlay plane's buffer
 * (sdk/PROPOSAL-overlay-plane.md: ARGB8888, premultiplied, alpha 0 = transparent). The system's
 * drawings over a running title use it: the performance HUD (launcher/hud_draw.h) and the Home
 * menu (launcher/home_menu_draw.h, the UI track's). Header-only with no device, so the tests draw
 * on the CPU.
 *
 * Why the CPU (sdk/PROPOSAL-home-menu-over-title.md, "To decide", settled for the HUD 2026-11-17):
 * no GPU work beside the title's, and the system's drawing still works when the title has hung the
 * GPU. The text is the launcher's own font atlas (launcher/ui.h, font/ui.afn + font/ui.r8), so the
 * styles and metrics are the ones the launcher draws with on the GPU.
 *
 * Composition: straight colours over the canvas in premultiplied form, per pixel
 * dst = src.rgb * a + dst * (1 - a), in floats, rounded to 8 bits once at cv_store().
 * The 8-bit mode (px8 set, 2026-11-17, for the HUD drawn on every title picture): the same
 * arithmetic straight on an ARGB8888 buffer, each touched pixel read, blended in floats and rounded
 * at once; for drawing a few thousand pixels over a picture already stored (a cached panel), with
 * no float buffer to clear and convert. A pixel blended twice is rounded twice (within 1 / 255 of
 * the float canvas per blend).
 *
 *   cv_clear()       every pixel transparent; the text extent reset
 *   cv_blend()       one pixel, with a coverage, moved by the canvas's origin (ox, oy) and clipped to it
 *   cv_fill()        a rectangle
 *   cv_rrect_cov()   a pixel centre's coverage by a rounded rectangle (a 1 px ramp)
 *   cv_panel()       a rounded rectangle filled, with a 1 px edge inside it
 *   cv_text()        text in a font style, the pen on a baseline; tracks the drawn glyphs' extent
 *   cv_baseline()    the baseline of a line box in a style
 *   cv_store()       the canvas into an ARGB8888 buffer
 */
#ifndef ARIEL_LAUNCHER_CANVAS_H
#define ARIEL_LAUNCHER_CANVAS_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "ui.h"

struct cv_rgba { float r, g, b, a; };   /* straight colour, alpha */
#define CV_HEX(v, al) { ((v) >> 16 & 0xff) / 255.0f, ((v) >> 8 & 0xff) / 255.0f, ((v) & 0xff) / 255.0f, (al) }

struct canvas {
	float (*px)[4];                 /* w * h pixels, row by row, premultiplied RGBA; the caller's */
	uint32_t *px8;                  /* the 8-bit mode when set: ARGB8888 premultiplied, pitch8 pixels a row */
	unsigned pitch8;
	unsigned w, h;
	const struct ui_font *font;
	int ox, oy;                     /* added to every pixel drawn (0: none); the text's extent is without it */
	int text_x0, text_x1;           /* the drawn glyphs' extent since cv_clear (for layout checks) */
	int text_y0, text_y1;
};

static inline void cv_text_reset(struct canvas *c)
{
	c->text_x0 = c->text_y0 = 1 << 30;
	c->text_x1 = c->text_y1 = -1;
}

static inline void cv_clear(struct canvas *c)
{
	memset(c->px, 0, sizeof *c->px * (size_t)c->w * c->h);
	cv_text_reset(c);
}

static inline uint8_t cv_u8_(float v)
{
	const float s = v * 255.0f + 0.5f;
	return s <= 0.0f ? 0 : s >= 255.0f ? 255 : (uint8_t)s;
}

static inline int cv_tw(const struct ui_font *f, unsigned style, const char *s) { return ui_text_width(f, style, s); }

static inline void cv_blend(struct canvas *c, int x, int y, const struct cv_rgba *s, float cov)
{
	x += c->ox;
	y += c->oy;
	if (x < 0 || y < 0 || x >= (int)c->w || y >= (int)c->h || cov <= 0.0f)
		return;
	const float a = s->a * (cov > 1.0f ? 1.0f : cov);
	if (c->px8) {
		uint32_t *q = &c->px8[(size_t)y * c->pitch8 + (unsigned)x];
		const float k = 1.0f / 255.0f, ia = 1.0f - a;
		const float r = s->r * a + (*q >> 16 & 0xff) * k * ia, g = s->g * a + (*q >> 8 & 0xff) * k * ia;
		const float b = s->b * a + (*q & 0xff) * k * ia, al = a + (*q >> 24) * k * ia;
		*q = (uint32_t)cv_u8_(al) << 24 | (uint32_t)cv_u8_(r) << 16 | (uint32_t)cv_u8_(g) << 8 | cv_u8_(b);
		return;
	}
	float *d = c->px[(size_t)y * c->w + (unsigned)x];
	d[0] = s->r * a + d[0] * (1.0f - a);
	d[1] = s->g * a + d[1] * (1.0f - a);
	d[2] = s->b * a + d[2] * (1.0f - a);
	d[3] = a + d[3] * (1.0f - a);
}

static inline void cv_fill(struct canvas *c, int x, int y, int w, int h, const struct cv_rgba *s)
{
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			cv_blend(c, i, j, s, 1.0f);
}

/* The coverage of a pixel's centre by a rounded rectangle (x, y, w, h, radius r), a 1 px ramp. */
static inline float cv_rrect_cov(float px, float py, float x, float y, float w, float h, float r)
{
	const float cx = px < x + r ? x + r : px > x + w - r ? x + w - r : px;
	const float cy = py < y + r ? y + r : py > y + h - r ? y + h - r : py;
	const float dx = px - cx, dy = py - cy;
	float cov = r + 0.5f - sqrtf(dx * dx + dy * dy);
	if (dx == 0.0f && dy == 0.0f) {         /* inside the straight parts: the edge distance */
		const float e = fminf(fminf(px - x, x + w - px), fminf(py - y, y + h - py));
		cov = e + 0.5f;
	}
	return cov < 0.0f ? 0.0f : cov > 1.0f ? 1.0f : cov;
}

/* A rounded rectangle at (x, y), w x h, radius r: 'fill' inside, 'edge' (NULL: none) a 1 px line
 * along its inside border. */
static inline void cv_panel(struct canvas *c, int x, int y, unsigned w, unsigned h, float r, const struct cv_rgba *fill,
                            const struct cv_rgba *edge)
{
	for (unsigned j = 0; j < h; j++)
		for (unsigned i = 0; i < w; i++) {
			const float px = i + 0.5f, py = j + 0.5f;
			const float out = cv_rrect_cov(px, py, 0, 0, (float)w, (float)h, r);
			cv_blend(c, x + (int)i, y + (int)j, fill, out);
			if (edge) {
				const float in = cv_rrect_cov(px, py, 1, 1, (float)w - 2, (float)h - 2, r - 1);
				cv_blend(c, x + (int)i, y + (int)j, edge, out - in);
			}
		}
}

/* Text in a style with the pen at (x, baseline). Returns the pen's x after it. */
static inline int cv_text(struct canvas *c, unsigned style, int x, int baseline, const char *s, const struct cv_rgba *col)
{
	const struct ui_font *f = c->font;
	while (*s) {
		const struct afn_glyph *g = ui_glyph(f, style, ui_utf8_next(&s));
		if (!g)
			g = ui_glyph(f, style, '?');
		if (!g)
			continue;
		for (unsigned j = 0; j < g->h; j++)
			for (unsigned i = 0; i < g->w; i++) {
				const uint8_t b = f->atlas[(size_t)(g->y + j) * f->h->atlas_w + g->x + i];
				if (!b)
					continue;
				const int px = x + g->xoff + (int)i, py = baseline + g->yoff + (int)j;
				cv_blend(c, px, py, col, b / 255.0f);
				if (px < c->text_x0) c->text_x0 = px;
				if (px > c->text_x1) c->text_x1 = px;
				if (py < c->text_y0) c->text_y0 = py;
				if (py > c->text_y1) c->text_y1 = py;
			}
		x += g->advance;
	}
	return x;
}

/* The baseline of a line box of height 'line' whose top is y, in a style. */
static inline int cv_baseline(const struct ui_font *f, unsigned style, int y, int line)
{
	const int asc = f->size[style]->ascent, desc = -f->size[style]->descent;
	return y + (line - (asc + desc)) / 2 + asc;
}

static inline uint8_t cv_u8(float v) { return cv_u8_(v); }

/* The canvas into an ARGB8888 buffer (premultiplied, the plane's), pitch in pixels. */
static inline void cv_store(const struct canvas *c, uint32_t *dst, unsigned pitch)
{
	for (unsigned y = 0; y < c->h; y++)
		for (unsigned x = 0; x < c->w; x++) {
			const float *p = c->px[(size_t)y * c->w + x];
			dst[(size_t)y * pitch + x] = (uint32_t)cv_u8(p[3]) << 24 | (uint32_t)cv_u8(p[0]) << 16 |
			                             (uint32_t)cv_u8(p[1]) << 8 | cv_u8(p[2]);
		}
}

#endif
