/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's 2D drawing (sdk/PROPOSAL-launcher.md, points 2 and 4): quads in
 * pixels, text laid out from the .afn glyph table, the 32-byte vertices of shell/ui.vert, and the
 * CPU reference of what the GPU draws. Header-only: used by the launcher, ui_test and ui_cpu_test.
 *
 * The quad list is the one source of truth: the vertices and the reference both come from it.
 * Every quad sits on whole pixels and maps the atlas 1:1 (a glyph) or samples one texel of the
 * white block (a solid rectangle), so with a nearest sampler every pixel samples one known texel.
 *
 * The reference per pixel, in quad order (straight alpha, the font atlas test's model,
 * tests/graphics/README/blend-mips.md "Step 4, test 3"):
 *   coverage b = the atlas byte the pixel maps to
 *   source     = (color.rgb, color.a * (b / 255)), FP32 as the PS computes it (v_mul_f32), then
 *                each channel to FP16 rounded toward zero (the export, v_cvt_pkrtz_f16_f32)
 *   result     = blend_ref.h over the destination, CB_BLEND0_CONTROL of ui_blend_init()
 * Colors are multiples of 1/2048, so they are exact in FP16.
 */
#ifndef ARIEL_LAUNCHER_UI_H
#define ARIEL_LAUNCHER_UI_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "afn.h"
#include "../../tests/graphics/blend_ref.h"

#define UI_MAX_SIZES  12      /* the launcher's table has 4; the HUD's 11 (hud_draw.h HUD_NTABLE) */

struct ui_font {
	const struct afn_header *h;
	unsigned nsizes;
	const struct afn_size *size[UI_MAX_SIZES];
	const struct afn_glyph *glyph[UI_MAX_SIZES];
	const uint8_t *atlas;          /* linear, h->atlas_w x h->atlas_h (for the reference); may be NULL */
};

/* Checks a .afn in memory. 0, or -1 with a reason in err. */
static inline int ui_font_parse(struct ui_font *f, const void *afn, size_t len, char *err, size_t errsz)
{
	const uint8_t *p = afn;
	memset(f, 0, sizeof(*f));
	f->h = afn;
	if (len < sizeof(struct afn_header) || memcmp(f->h->magic, AFN_MAGIC, 4) || f->h->version != AFN_VERSION) {
		snprintf(err, errsz, "not an AFN%u table", AFN_VERSION);
		return -1;
	}
	if (!f->h->nsizes || f->h->nsizes > UI_MAX_SIZES) {
		snprintf(err, errsz, "%u sizes (1..%u)", f->h->nsizes, UI_MAX_SIZES);
		return -1;
	}
	size_t off = sizeof(struct afn_header);
	for (unsigned s = 0; s < f->h->nsizes; s++) {
		if (off + sizeof(struct afn_size) > len)
			goto trunc;
		f->size[s] = (const struct afn_size *)(p + off);
		off += sizeof(struct afn_size);
		f->glyph[s] = (const struct afn_glyph *)(p + off);
		off += (size_t)f->size[s]->nglyphs * sizeof(struct afn_glyph);
		if (off > len)
			goto trunc;
		for (unsigned i = 0; i < f->size[s]->nglyphs; i++) {
			const struct afn_glyph *g = &f->glyph[s][i];
			if ((unsigned)g->x + g->w > f->h->atlas_w || (unsigned)g->y + g->h > f->h->atlas_h ||
			    (i && g->cp <= f->glyph[s][i - 1].cp)) {
				snprintf(err, errsz, "size %u glyph %u outside the atlas or out of order", s, i);
				return -1;
			}
		}
	}
	if (off != len) {
		snprintf(err, errsz, "%zu bytes after the last glyph", len - off);
		return -1;
	}
	f->nsizes = f->h->nsizes;
	return 0;
trunc:
	snprintf(err, errsz, "truncated");
	return -1;
}

/* DESIGN.md's four text styles (Typography), in the table's order (tools/fontc/Makefile, STYLES):
 * the index ui_text() and ui_text_width() take. line: the line height, the next baseline. */
enum ui_style { UI_HEADLINE, UI_TITLE, UI_BODY, UI_LABEL, UI_NSTYLES };
static const struct { unsigned px, weight, line; const char *name; } ui_styles[UI_NSTYLES] = {
	[UI_HEADLINE] = { 48, 600, 56, "Headline" },
	[UI_TITLE]    = { 32, 600, 40, "Title" },
	[UI_BODY]     = { 32, 400, 40, "Body" },
	[UI_LABEL]    = { 28, 400, 36, "Label" },
};

/* The table holds DESIGN.md's four styles in order. 0, or -1 with a reason in err. */
static inline int ui_font_styles_ok(const struct ui_font *f, char *err, size_t errsz)
{
	if (f->nsizes != UI_NSTYLES) {
		snprintf(err, errsz, "%u styles, DESIGN.md has %u", f->nsizes, (unsigned)UI_NSTYLES);
		return -1;
	}
	for (unsigned s = 0; s < UI_NSTYLES; s++)
		if (f->size[s]->px != ui_styles[s].px || f->size[s]->weight != ui_styles[s].weight) {
			snprintf(err, errsz, "style %u (%s) is %u px / %u, DESIGN.md says %u px / %u", s, ui_styles[s].name,
			         f->size[s]->px, f->size[s]->weight, ui_styles[s].px, ui_styles[s].weight);
			return -1;
		}
	return 0;
}

static inline const struct afn_glyph *ui_glyph(const struct ui_font *f, unsigned size, uint32_t cp)
{
	unsigned lo = 0, hi = f->size[size]->nglyphs;
	while (lo < hi) {
		unsigned mid = (lo + hi) / 2;
		if (f->glyph[size][mid].cp < cp)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < f->size[size]->nglyphs && f->glyph[size][lo].cp == cp ? &f->glyph[size][lo] : NULL;
}

/* One UTF-8 code point; *s advanced. Malformed or beyond U+00FF: '?' (the atlas is Latin-1). */
static inline uint32_t ui_utf8_next(const char **s)
{
	const uint8_t *p = (const uint8_t *)*s;
	uint32_t cp = '?';
	if (p[0] < 0x80) {
		cp = p[0];
		*s += 1;
	} else if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) {
		cp = (uint32_t)(p[0] & 0x1f) << 6 | (p[1] & 0x3f);
		*s += 2;
	} else {
		*s += 1;
		while ((**s & 0xc0) == 0x80)
			*s += 1;
	}
	return cp <= 0xff ? cp : '?';
}

struct ui_quad {
	int x, y, w, h;                /* pixels, top-left origin */
	unsigned u, v;                 /* the atlas texel the top-left pixel samples */
	bool solid;                    /* every pixel samples (u, v) */
	float rgba[4];                 /* multiples of 1/2048 */
	/* the eased move (ui_move_quads): edge k (x0, x1, y0, y1) at the list's e is ui_move_snap(fa[k], ta[k], e) plus
	 * its offset from ta[k] at rest (x, x + w, y, y + h less ta); x, y, w, h stay the place at rest */
	bool mv;
	float fa[4];                   /* the anchors where the move began (px, any value) */
	int ta[4];                     /* the same at rest (whole px) */
	unsigned tw, th;               /* the texels the quad spans (0: w and h, 1:1); otherwise scaled, nearest */
	/* the colour eased with the move (ui_move_colour): mc set, rgba at factor e is frgba + (rgba - frgba) e, rgba
	 * the colour at rest (any float: the export's rounding is modelled, ui_fp16_rtz) */
	bool mc;
	float frgba[4];                /* the colour where the move began */
	/* the clip (ui_clip): set, only screen lines cy0 .. cy1 - 1 are drawn (the GPU's scissor; a window with overflow
	 * hidden, as the Library's .gridwrap) */
	bool clip;
	int cy0, cy1;
	/* the mask (ui_mask): set, the alpha times the window's linear fades (the Library's .gridwrap mask-image), at a
	 * pixel's centre y + 1/2: min((y + 1/2 - mt0) mti, (mb1 - y - 1/2) mbi) clamped to 0..1, rounded to 8 bits
	 * (ui_mask_at; shell/ui_move.frag) */
	bool mk;
	float mt0, mti, mb1, mbi;      /* the window's top, 1 / the top fade, its foot, 1 / the foot fade (px) */
	/* the change of screens (ui_view): set, a quad of the view shown, its alpha times the list's view factor v */
	bool vw;
};

struct ui_list {
	struct ui_quad *q;
	unsigned n, max;
	bool overflow;
	float e;                       /* the eased move's factor, 0..1 (ui_move_quads; 0 with no moving quad) */
	float vh;                      /* 1 - the view's factor v, for the quads marked by ui_view (0: at rest, so a list
	                                * made without it draws them as they are); ui_list_v */
};

/* The view's factor of l (ui_view; shell/ui_move.vert's v): what the GPU takes and what ui_quad_rgba_at multiplies. */
static inline float ui_list_v(const struct ui_list *l)
{
	return 1.0f - l->vh;
}

static inline void ui_push(struct ui_list *l, struct ui_quad q)
{
	if (q.w <= 0 || q.h <= 0)
		return;
	if (l->n == l->max) {
		l->overflow = true;
		return;
	}
	l->q[l->n++] = q;
}

static inline void ui_rect(struct ui_list *l, const struct ui_font *f, int x, int y, int w, int h, const float rgba[4])
{
	struct ui_quad q = { .x = x, .y = y, .w = w, .h = h, .u = f->h->white_x + f->h->white_w / 2u,
	                     .v = f->h->white_y + f->h->white_h / 2u, .solid = true };
	memcpy(q.rgba, rgba, sizeof(q.rgba));
	ui_push(l, q);
}

/* ---- the eased move (DESIGN.md "Focus": the ring slides between targets with the move, 260 ms ease-out) ----
 * A shape that moves is a box going from where it was shown when the move began (a float rect) to its place at rest
 * (whole pixels). Each edge of each of its quads follows one side of that box (an anchor) at a whole-pixel offset:
 * the anchor is snapped to the nearest whole pixel (floor(a + 0.5); Chromium paints the prototype's left / width
 * boxes pixel-snapped), so the shape's parts stay joined and every quad sits on whole pixels, as at rest. The GPU
 * computes the corners (shell/ui_move.vert) from the factor e alone; this is its float copy, in its order. */
static inline int ui_move_snap(float from, float to, float e)
{
	const float d = to - from;
	const float m = d * e;
	const float a = from + m;
	return (int)floorf(a + 0.5f);
}

struct ui_mbox { float fx, fy, fw, fh; int x, y, w, h; };      /* from (where it began), to (at rest) */
enum ui_anchor { UI_ANCHOR_NEAR, UI_ANCHOR_LOW, UI_ANCHOR_HIGH };      /* the nearer side; left / top; right / bottom */

/* The quads of l from index first on follow box b: in x each edge to the side ax names (NEAR: the nearer side of the
 * box at rest, left on a tie), in y likewise. NEAR stretches a nine-part shape (its corners keep their size); LOW or
 * HIGH on both edges of an axis only carries the quad along (text). */
static inline void ui_move_quads(struct ui_list *l, unsigned first, const struct ui_mbox *b, enum ui_anchor ax,
                                 enum ui_anchor ay)
{
	const float fa[4] = { b->fx, b->fx + b->fw, b->fy, b->fy + b->fh };
	const int ta[4] = { b->x, b->x + b->w, b->y, b->y + b->h };
	for (unsigned i = first; i < l->n; i++) {
		struct ui_quad *q = &l->q[i];
		const int edge[4] = { q->x, q->x + q->w, q->y, q->y + q->h };
		for (unsigned k = 0; k < 4; k++) {
			const enum ui_anchor an = k < 2 ? ax : ay;
			const unsigned lo = k < 2 ? 0 : 2;
			const bool high = an == UI_ANCHOR_HIGH ||
			                  (an == UI_ANCHOR_NEAR && edge[k] - ta[lo] > ta[lo + 1] - edge[k]);
			q->fa[k] = fa[lo + high];
			q->ta[k] = ta[lo + high];
		}
		q->mv = true;
	}
}

/* The quads of l from index first on moved down by dy whole px, every y they carry with them: the place, the eased
 * move's anchors (where it began and at rest), the clip's lines and the mask's top and foot (layout.h ui_grid_oy:
 * the design grid laid out from y 0, then put on a screen taller than it). */
static inline void ui_list_shift(struct ui_list *l, unsigned first, int dy)
{
	if (!dy)
		return;
	for (unsigned i = first; i < l->n; i++) {
		struct ui_quad *q = &l->q[i];
		q->y += dy;
		if (q->mv) {
			q->fa[2] += (float)dy;
			q->fa[3] += (float)dy;
			q->ta[2] += dy;
			q->ta[3] += dy;
		}
		if (q->clip) {
			q->cy0 += dy;
			q->cy1 += dy;
		}
		if (q->mk) {
			q->mt0 += (float)dy;
			q->mb1 += (float)dy;
		}
	}
}

/* The quads of l from index first on go from colour from (where the move began) to their colour at rest. */
static inline void ui_move_colour(struct ui_list *l, unsigned first, const float from[4])
{
	for (unsigned i = first; i < l->n; i++) {
		l->q[i].mc = true;
		memcpy(l->q[i].frgba, from, sizeof l->q[i].frgba);
	}
}

/* The quads of l from index first on are the view shown (the prototype's .view): their alpha times the list's factor
 * v (ui_list_v: the view fading in; shell/ui_move.vert, ui_quad_rgba_at). */
static inline void ui_view(struct ui_list *l, unsigned first)
{
	for (unsigned i = first; i < l->n; i++)
		l->q[i].vw = true;
}

/* The quads of l from index first on are drawn only on screen lines y0 .. y1 - 1 (a window with overflow hidden). */
static inline void ui_clip(struct ui_list *l, unsigned first, int y0, int y1)
{
	for (unsigned i = first; i < l->n; i++) {
		l->q[i].clip = true;
		l->q[i].cy0 = y0;
		l->q[i].cy1 = y1;
	}
}

/* Nothing of l's quads is drawn inside the box (x0, y0)-(x1, y1) px: a quad the box crosses becomes the up to four
 * parts of it outside the box, each sampling the texels it did; one the box covers goes. For a menu's glass laid over a
 * view: what is under the glass is cut, not seen through it (flat glass has no blur to soften it). Cut: a still quad
 * whose every axis is unscaled (tw / th 0), sampled 1:1 (tw == w, th == h: its parts keep their texels, unscaled) or
 * one texel stretched across (tw / th 1, the banner's shadow, notif_draw.h nb_sh_quads: its parts keep that texel).
 * Dropped whole when the box touches it: a moving quad (q.mv: no view moves while a menu is open; the title page's
 * rise is stopped by ui_still first) and any other scaled quad. ui_cut_from: only the quads from index first on
 * (those before stay whole under the glass: the page's scrim). */
static inline void ui_cut_from(struct ui_list *l, unsigned first, int x0, int y0, int x1, int y1)
{
	for (unsigned i = l->n; i-- > first;) {
		const struct ui_quad q = l->q[i];
		const int qx1 = q.x + q.w, qy1 = q.y + q.h;
		if (q.x >= x1 || qx1 <= x0 || q.y >= y1 || qy1 <= y0)
			continue;
		struct ui_quad part[4];
		unsigned n = 0;
		/* a scaled quad is cut only when each axis is 1:1 or one texel stretched across (its parts sample the same
		 * texel on that axis); any other scaled quad meeting the box goes whole */
		const bool su = q.tw == 1u && q.w > 1, sv = q.th == 1u && q.h > 1;
		if (!q.mv && (!q.tw || q.tw == (unsigned)q.w || su) && (!q.th || q.th == (unsigned)q.h || sv)) {
			const int my0 = q.y > y0 ? q.y : y0, my1 = qy1 < y1 ? qy1 : y1;     /* the lines the box shares */
			const int r[4][4] = { { q.x, q.y, qx1, y0 }, { q.x, y1, qx1, qy1 }, { q.x, my0, x0, my1 },
			                      { x1, my0, qx1, my1 } };  /* above, below, left, right */
			for (unsigned k = 0; k < 4; k++) {
				const int ax = r[k][0] > q.x ? r[k][0] : q.x, ay = r[k][1] > q.y ? r[k][1] : q.y;
				const int bx = r[k][2] < qx1 ? r[k][2] : qx1, by = r[k][3] < qy1 ? r[k][3] : qy1;
				if (bx <= ax || by <= ay)
					continue;
				part[n] = q;
				part[n].x = ax;
				part[n].y = ay;
				part[n].w = bx - ax;
				part[n].h = by - ay;
				if (!q.solid) {
					part[n].u = su ? q.u : q.u + (unsigned)(ax - q.x);
					part[n].v = sv ? q.v : q.v + (unsigned)(ay - q.y);
				}
				part[n].tw = su ? 1u : 0u;
				part[n].th = sv ? 1u : 0u;
				n++;
			}
		}
		if (l->n - 1 + n > l->max) {
			l->overflow = true;
			n = 0;
		}
		memmove(&l->q[i + n], &l->q[i + 1], (size_t)(l->n - i - 1) * sizeof l->q[0]);
		memcpy(&l->q[i], part, (size_t)n * sizeof part[0]);
		l->n = l->n - 1 + n;
	}
}
static inline void ui_cut(struct ui_list *l, int x0, int y0, int x1, int y1) { ui_cut_from(l, 0, x0, y0, x1, y1); }

/* The quads of l from index first on, flat and unscaled (a text's glyphs), kept to the columns x0 .. x1 - 1 and faded
 * over fl columns from x0 and fr columns before x1 (a value wider than its box: a Settings row's, home.h set_row_at).
 * The part of a quad outside the columns goes (its texels with it: u moves with x); the part inside a fade is cut into
 * one-column quads, each its alpha times the fade at the column's centre (linear, 0 at the edge, 1 fl or fr columns in),
 * to the nearest k / 2048 as every colour. The GPU draws them as any quad: no scissor or mask of its own (the scissor
 * and the move's mask are lines only). */
static inline void ui_hclip(struct ui_list *l, unsigned first, int x0, int x1, int fl, int fr)
{
	const unsigned end = l->n;
	struct ui_quad *tmp = NULL;
	const unsigned nq = end > first ? end - first : 0;
	if (!nq)
		return;
	tmp = malloc((size_t)nq * sizeof *tmp);
	if (!tmp) {
		l->overflow = true;
		return;
	}
	memcpy(tmp, &l->q[first], (size_t)nq * sizeof *tmp);
	l->n = first;
	for (unsigned i = 0; i < nq; i++) {
		const struct ui_quad q = tmp[i];
		const int a = q.x > x0 ? q.x : x0, b = q.x + q.w < x1 ? q.x + q.w : x1;
		for (int c = a; c < b;) {
			const bool in_l = fl > 0 && c < x0 + fl, in_r = fr > 0 && c >= x1 - fr;
			int e = b;              /* a run of whole columns: up to the next fade's edge, or one column in a fade */
			if (in_l || in_r)
				e = c + 1;
			else if (fr > 0 && x1 - fr < e)
				e = x1 - fr;
			struct ui_quad part = q;
			part.x = c;
			part.w = e - c;
			if (!q.solid)
				part.u = q.u + (unsigned)(c - q.x);
			if (in_l || in_r) {
				const float ml = in_l ? ((float)(c - x0) + 0.5f) / (float)fl : 1.0f,
				            mr = in_r ? ((float)(x1 - c) - 0.5f) / (float)fr : 1.0f;
				const float m = ml < mr ? ml : mr;
				part.rgba[3] = floorf(q.rgba[3] * m * 2048.0f + 0.5f) / 2048.0f;
			}
			ui_push(l, part);
			c = e;
		}
	}
	free(tmp);
}

/* The quads of l from index first on are masked by a window from line y0 to line y1 that fades in over its top top
 * lines and out over its foot foot lines (CSS mask-image: linear-gradient(180deg, transparent 0, #000 top,
 * #000 calc(100% - foot), transparent 100%)). Drawn by the move's PSs only (ui_gpu_record_move). */
static inline void ui_mask(struct ui_list *l, unsigned first, int y0, int top, int y1, int foot)
{
	for (unsigned i = first; i < l->n; i++) {
		struct ui_quad *q = &l->q[i];
		q->mk = true;
		q->mt0 = (float)y0;
		q->mti = 1.0f / (float)top;
		q->mb1 = (float)y1;
		q->mbi = 1.0f / (float)foot;
	}
}

/* Quad q's mask on screen line y, as shell/ui_move.frag computes it: the two fades at the line's centre (the VS's
 * ramps interpolated there; here exact), the smaller clamped to 0..1, then k = floor(m 255 + 1/2) and k (1 / 255)
 * in float. 1 without a mask. *near (optional): m 255 lies within 1/64 of a rounding tie, where the interpolated
 * ramp's last bits may pick the other k (at 1080 lines no line of the grid's fades comes nearer than 1/16). */
static inline float ui_mask_at(const struct ui_quad *q, int y, bool *near)
{
	if (near)
		*near = false;
	if (!q->mk)
		return 1.0f;
	const double c = (double)y + 0.5;
	const double rt = (c - (double)q->mt0) * (double)q->mti, rb = ((double)q->mb1 - c) * (double)q->mbi;
	double m = rt < rb ? rt : rb;
	m = m < 0.0 ? 0.0 : m > 1.0 ? 1.0 : m;
	const double v = m * 255.0, fr = v - floor(v);
	if (near)
		*near = fabs(fr - 0.5) * 64.0 < 1.0;
	const float k = (float)floor(v + 0.5);
	return k * (1.0f / 255.0f);
}

/* A run of consecutive quads with the same clip: one draw with one scissor (ui_gpu_record_move). */
struct ui_run { unsigned first, n; bool clip; int y0, y1; };

/* Splits l into runs (in its order, at most max); returns how many, or 0 if more than max would be needed. */
static inline unsigned ui_runs(const struct ui_list *l, struct ui_run *r, unsigned max)
{
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		if (n && r[n - 1].clip == q->clip && (!q->clip || (r[n - 1].y0 == q->cy0 && r[n - 1].y1 == q->cy1))) {
			r[n - 1].n++;
			continue;
		}
		if (n == max)
			return 0;
		r[n++] = (struct ui_run){ i, 1, q->clip, q->clip ? q->cy0 : 0, q->clip ? q->cy1 : 0 };
	}
	return n;
}

/* Quad q's colour at the move's factor e and the view's factor v, as shell/ui_move.vert computes it (precise: no fused
 * multiply-add; a quad of the view has its alpha times v in FP32, any other times 1). */
static inline void ui_quad_rgba_at(const struct ui_quad *q, float e, float v, float out[4])
{
	for (unsigned c = 0; c < 4; c++) {
		if (!q->mc) {
			out[c] = q->rgba[c];
			continue;
		}
		const float d = q->rgba[c] - q->frgba[c];
		const float m = d * e;
		out[c] = q->frgba[c] + m;
	}
	const volatile float k = q->vw ? v : 1.0f;      /* volatile: one rounded product, never contracted */
	out[3] = out[3] * k;
}

/* Quad q's rect at factor e (its place at rest unless it moves). */
static inline void ui_quad_at(const struct ui_quad *q, float e, int r[4])
{
	const int edge[4] = { q->x, q->x + q->w, q->y, q->y + q->h };
	for (unsigned k = 0; k < 4; k++)
		r[k] = q->mv ? ui_move_snap(q->fa[k], (float)q->ta[k], e) + edge[k] - q->ta[k] : edge[k];
}

/* The moving quads of l from index first on, carried without a change of size, put where they are at the list's factor
 * e and moving no more: the same pixels this frame, and quads ui_cut can cut (the page's rise under Options' menu). */
static inline void ui_still(struct ui_list *l, unsigned first)
{
	for (unsigned i = first; i < l->n; i++) {
		int r[4];
		ui_quad_at(&l->q[i], l->e, r);
		l->q[i].x = r[0];
		l->q[i].y = r[2];
		l->q[i].mv = false;
	}
}

/* The pen advance of a string, in pixels. */
static inline int ui_text_width(const struct ui_font *f, unsigned size, const char *s)
{
	int w = 0;
	while (*s) {
		const struct afn_glyph *g = ui_glyph(f, size, ui_utf8_next(&s));
		if (!g)
			g = ui_glyph(f, size, '?');
		w += g ? g->advance : 0;
	}
	return w;
}

/* Text with the pen at (x, baseline). Returns the pen's x after the last glyph. */
static inline int ui_text(struct ui_list *l, const struct ui_font *f, unsigned size, int x, int baseline,
                          const char *s, const float rgba[4])
{
	while (*s) {
		const struct afn_glyph *g = ui_glyph(f, size, ui_utf8_next(&s));
		if (!g)
			g = ui_glyph(f, size, '?');
		if (!g)
			continue;
		if (g->w && g->h) {
			struct ui_quad q = { .x = x + g->xoff, .y = baseline + g->yoff, .w = g->w, .h = g->h,
			                     .u = g->x, .v = g->y };
			memcpy(q.rgba, rgba, sizeof(q.rgba));
			ui_push(l, q);
		}
		x += g->advance;
	}
	return x;
}

/* ---- the GPU side ---- */

struct ui_vtx {
	float x, y;                    /* clip space */
	float u, v;                    /* normalized atlas coordinates */
	float rgba[4];
};
_Static_assert(sizeof(struct ui_vtx) == 32, "ui.vert's stride");

/* 6 vertices (two triangles) per quad. Clip space from pixels as the SDK's viewport (0, 0, w, h)
 * inverts it (y down, as Vulkan: tests/graphics/tri_ref.h). A solid quad's four corners all carry the
 * white texel's center, so every pixel samples it. du / dv: added to every glyph's texel
 * coordinates (0 normally; the uv-off control moves them by one texel). */
static inline unsigned ui_vertices_tex(const struct ui_list *l, unsigned tex_w, unsigned tex_h, unsigned w,
                                       unsigned h, struct ui_vtx *out, int du, int dv)
{
	const float aw = (float)tex_w, ah = (float)tex_h;
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		const float x0 = 2.0f * (float)q->x / (float)w - 1.0f, x1 = 2.0f * (float)(q->x + q->w) / (float)w - 1.0f;
		const float y0 = 2.0f * (float)q->y / (float)h - 1.0f, y1 = 2.0f * (float)(q->y + q->h) / (float)h - 1.0f;
		float u0, v0, u1, v1;
		if (q->solid) {
			u0 = u1 = ((float)q->u + 0.5f) / aw;
			v0 = v1 = ((float)q->v + 0.5f) / ah;
		} else {
			u0 = (float)((int)q->u + du) / aw;
			v0 = (float)((int)q->v + dv) / ah;
			u1 = (float)((int)q->u + du + q->w) / aw;
			v1 = (float)((int)q->v + dv + q->h) / ah;
		}
		const struct ui_vtx c[4] = {
			{ x0, y0, u0, v0, { q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3] } },
			{ x1, y0, u1, v0, { q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3] } },
			{ x0, y1, u0, v1, { q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3] } },
			{ x1, y1, u1, v1, { q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3] } },
		};
		out[n++] = c[0]; out[n++] = c[1]; out[n++] = c[2];
		out[n++] = c[2]; out[n++] = c[1]; out[n++] = c[3];
	}
	return n;
}

/* The font atlas's quads (the text and the solid rectangles). */
static inline unsigned ui_vertices(const struct ui_list *l, const struct ui_font *f, unsigned w, unsigned h,
                                   struct ui_vtx *out, int du, int dv)
{
	return ui_vertices_tex(l, f->h->atlas_w, f->h->atlas_h, w, h, out, du, dv);
}

/* shell/ui_move.vert's vertex: the corner's anchor at rest and where the move began, its offset (pixels), the uv, the
 * colour as ui_vtx and the colour where the move began. A quad at rest: from = to = its corner, offset 0, the two
 * colours equal. The factors e and v are in the uniform buffer (struct ui_move_ubo), not in the vertices. */
struct ui_mvtx {
	float tx, ty;                  /* to (px) */
	float fx, fy;                  /* from (px) */
	float ox, oy;                  /* offset (px) */
	float u, v;
	float rgba[4];
	float frgba[4];
	float mask[4];                 /* the quad's mask (mt0, mti, mb1, mbi); without one a window far off the screen */
	float view;                    /* 1: a quad of the view (ui_view), its alpha times the factor v; 0: not */
};
_Static_assert(sizeof(struct ui_mvtx) == 84, "ui_move.vert's stride");

struct ui_move_ubo { float res[4]; };   /* 2 / width, 2 / height, e, v */
_Static_assert(sizeof(struct ui_move_ubo) == 16, "ui_move.vert's uniform block");

static inline void ui_move_ubo_make(struct ui_move_ubo *u, unsigned w, unsigned h, float e, float v)
{
	u->res[0] = 2.0f / (float)w;
	u->res[1] = 2.0f / (float)h;
	u->res[2] = e;
	u->res[3] = v;
}

/* The launcher's frame slot (sdk ring.h ariel_ring_init: the commands in its first half, the frame's data in the
 * second, ariel_frame_alloc). The data of a frame (launcher/ui_gpu.h): the three layers' move vertices, the backdrop's
 * vertices, a uniform buffer per draw, the shafts' 12 corners, each allocation 256-aligned. The largest is the title
 * page: its .pscrim drawn as one rectangle per change of alpha (home.h page_scrim: 1828 at 1920 x 1080, 2056 at
 * 2560 x 1080, 2925 at 3840 x 2160), 6 vertices of 84 bytes each: 1.47 MB at 3840 x 2160 alone. 8 MiB: 4 MiB of data,
 * every layer full (3 x 4096 quads x 504 bytes = 6.2 MB) aside, over twice the page at 3840 x 2160. The 1 MiB before it
 * (512 KiB of data) failed the page's first frame at every size once the layers went through ui_move.vert (the board,
 * 2026-11-18, 20261118-213139-shell-kms: "recording or submit failed"). */
#define UI_SLOT_BYTES   (8u << 20)

/* The frame data the GPU's recording takes for layers of n_move[0..3] quads through ui_move.vert (under, img, over and
 * the boot's top) and n_back backdrop quads (ui_gpu.h: ui_gpu_record_move, ui_gpu_record_draw, ui_gpu_record_shafts,
 * ui_gpu_record_dust), bytes. */
static inline unsigned long ui_frame_bytes(const unsigned n_move[4], unsigned n_back)
{
#define UI_A256(x) ((((unsigned long)(x)) + 255ul) & ~255ul)
	unsigned long b = UI_A256(6ul * n_back * sizeof(struct ui_vtx));
	for (unsigned k = 0; k < 4; k++)
		b += UI_A256(6ul * n_move[k] * sizeof(struct ui_mvtx)) + UI_A256(sizeof(struct ui_move_ubo));
	b += 2 * UI_A256(64) + UI_A256(12ul * sizeof(struct ui_vtx));  /* the shafts' and the dust's 64-byte buffers, the
	                                                                * shafts' corners */
#undef UI_A256
	return b;
}

/* 6 vertices per quad, as ui_vertices_tex(), for ui_move.vert. A scaled quad (tw, th) spans tw x th texels. */
static inline unsigned ui_vertices_move(const struct ui_list *l, unsigned tex_w, unsigned tex_h, struct ui_mvtx *out,
                                        int du, int dv)
{
	const float aw = (float)tex_w, ah = (float)tex_h;
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		const int edge[4] = { q->x, q->x + q->w, q->y, q->y + q->h };
		float to[4], fr[4], off[4];
		for (unsigned k = 0; k < 4; k++) {
			to[k] = (float)(q->mv ? q->ta[k] : edge[k]);
			fr[k] = q->mv ? q->fa[k] : to[k];
			off[k] = (float)(q->mv ? edge[k] - q->ta[k] : 0);
		}
		float u0, v0, u1, v1;
		if (q->solid) {
			u0 = u1 = ((float)q->u + 0.5f) / aw;
			v0 = v1 = ((float)q->v + 0.5f) / ah;
		} else {
			const int tw = q->tw ? (int)q->tw : q->w, th = q->th ? (int)q->th : q->h;
			u0 = (float)((int)q->u + du) / aw;
			v0 = (float)((int)q->v + dv) / ah;
			u1 = (float)((int)q->u + du + tw) / aw;
			v1 = (float)((int)q->v + dv + th) / ah;
		}
		const float *fc = q->mc ? q->frgba : q->rgba;
		/* no mask: both ramps at least 16384 - 4096 lines on any line a quad reaches (the PS clamps them to 1) */
		const float mk[4] = { q->mk ? q->mt0 : -16384.0f, q->mk ? q->mti : 1.0f, q->mk ? q->mb1 : 16384.0f,
		                      q->mk ? q->mbi : 1.0f };
		struct ui_mvtx c[4];
		for (unsigned j = 0; j < 4; j++) {
			const unsigned sx = j & 1, sy = 2 + (j >> 1);
			c[j] = (struct ui_mvtx){ to[sx], to[sy], fr[sx], fr[sy], off[sx], off[sy], sx ? u1 : u0, sy == 3 ? v1 : v0,
			                         { q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3] },
			                         { fc[0], fc[1], fc[2], fc[3] }, { mk[0], mk[1], mk[2], mk[3] },
			                         q->vw ? 1.0f : 0.0f };
		}
		out[n++] = c[0]; out[n++] = c[1]; out[n++] = c[2];
		out[n++] = c[2]; out[n++] = c[1]; out[n++] = c[3];
	}
	return n;
}

/* ---- images (sdk/PROPOSAL-game-library.md, decision 4A) ----
 * One RGBA8 image atlas (launcher/library.h: the covers, the focus ring, the empty card's shape)
 * drawn by shell/ui_img.frag: source = color * texel, every channel. Its quads are ordinary
 * ui_quads in their own list (u, v: the image texel of the top-left pixel; 1:1, never solid),
 * turned into vertices by ui_vertices_tex() with the image's size. */
struct ui_image {
	const uint8_t *rgba;            /* w * h * 4, rows packed (the CPU copy) */
	unsigned w, h;
};

static inline void ui_image_quad(struct ui_list *l, int x, int y, int w, int h, unsigned u, unsigned v,
                                 const float rgba[4])
{
	struct ui_quad q = { .x = x, .y = y, .w = w, .h = h, .u = u, .v = v };
	memcpy(q.rgba, rgba, sizeof(q.rgba));
	ui_push(l, q);
}

/* ---- the CPU reference ---- */

/* x in [0, 1] to FP16 rounded toward zero (the PS export), as a double. */
static inline double ui_fp16_rtz(float x)
{
	if (x <= 0.0f || x >= 1.0f)
		return x <= 0.0f ? 0.0 : 1.0;
	int e;
	frexpf(x, &e);
	const double q = ldexp(1.0, e - 11);
	return floor((double)x / q) * q;
}

/* The source the PS exports for coverage b, its alpha times mask m8 (shell/ui_move.frag: two FP32 multiplies, then
 * FP16 rounded toward zero; ui.frag has no mask: m8 = 1 leaves the product as it was). */
static inline void ui_source_mask(const float rgba[4], unsigned b, float m8, double src[4])
{
	for (unsigned c = 0; c < 3; c++)
		src[c] = ui_fp16_rtz(rgba[c]);
	const float cov = (float)b / 255.0f;
	const float a = rgba[3] * cov;
	src[3] = ui_fp16_rtz(a * m8);
}

/* The source the PS exports for coverage b. */
static inline void ui_source(const float rgba[4], unsigned b, double src[4])
{
	ui_source_mask(rgba, b, 1.0f, src);
}

/* Bytes of a B8G8R8A8 pixel <-> R, G, B, A. */
static inline void ui_unpack_bgra(uint32_t px, uint8_t rgba[4])
{
	rgba[0] = (uint8_t)(px >> 16); rgba[1] = (uint8_t)(px >> 8); rgba[2] = (uint8_t)px; rgba[3] = (uint8_t)(px >> 24);
}
static inline uint32_t ui_pack_bgra(const uint8_t rgba[4])
{
	return (uint32_t)rgba[2] | (uint32_t)rgba[1] << 8 | (uint32_t)rgba[0] << 16 | (uint32_t)rgba[3] << 24;
}

/* Draws the list over img (B8G8R8A8, w x h, pitch in pixels) with blend word cb. exact (optional,
 * w x h, all true on entry): false where the byte depends on a rounding (the tolerance applies
 * there). A rounded destination under a non-opaque source stays inexact: the tolerance of 1 still
 * holds, since the result moves by at most (1 - a) < 1 of the destination's error before rounding.
 * Returns -1 if the model lacks the blend word. */
static inline int ui_reference_ties(const struct ui_list *l, const struct ui_font *f, uint32_t cb, uint32_t *img,
                                    unsigned w, unsigned h, unsigned pitch, bool *exact, bool *tie);
static inline int ui_reference(const struct ui_list *l, const struct ui_font *f, uint32_t cb, uint32_t *img,
                               unsigned w, unsigned h, unsigned pitch, bool *exact)
{
	return ui_reference_ties(l, f, cb, img, w, h, pitch, exact, NULL);
}

/* The source the image PS exports for texel t: color * (t / 255) per channel in FP32, then FP16
 * rounded toward zero. */
static inline void ui_source_img(const float rgba[4], const uint8_t t[4], double src[4])
{
	for (unsigned c = 0; c < 4; c++)
		src[c] = ui_fp16_rtz(rgba[c] * ((float)t[c] / 255.0f));
}

/* The same with the alpha times mask m8 (shell/ui_move_img.frag: the alpha's FP32 product, then times m8 into FP16,
 * modelled as for the colour: an FP32 product rounded toward zero). */
static inline void ui_source_img_mask(const float rgba[4], const uint8_t t[4], float m8, double src[4])
{
	for (unsigned c = 0; c < 3; c++)
		src[c] = ui_fp16_rtz(rgba[c] * ((float)t[c] / 255.0f));
	const float a = rgba[3] * ((float)t[3] / 255.0f);
	src[3] = ui_fp16_rtz(a * m8);
}

static inline int ui_reference_any(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                   uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                   bool *tie);

/* The same, and tie (optional, w x h, all false on entry): true where the last quad's result sat
 * on a rounding tie (255 x result within 1e-6 of k + 0.5) in some channel. */
static inline int ui_reference_ties(const struct ui_list *l, const struct ui_font *f, uint32_t cb, uint32_t *img,
                                    unsigned w, unsigned h, unsigned pitch, bool *exact, bool *tie)
{
	return ui_reference_any(l, f, NULL, cb, img, w, h, pitch, exact, tie);
}

/* An image list (ui_image_quad) over img, as ui_reference() for the atlas's quads. */
static inline int ui_reference_img(const struct ui_list *l, const struct ui_image *im, uint32_t cb, uint32_t *img,
                                   unsigned w, unsigned h, unsigned pitch, bool *exact, bool *tie)
{
	return ui_reference_any(l, NULL, im, cb, img, w, h, pitch, exact, tie);
}

/* The first coordinate at or after v (and >= 0) on the sampling grid of step (k step + step / 2; step 1: v). */
static inline int ui_grid_first(int v, unsigned step)
{
	const int s = (int)step, ph = s / 2;
	if (v < 0)
		v = 0;
	const int r = ((v - ph) % s + s) % s;
	return r ? v + s - r : v;
}

static inline int ui_reference_grid(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                    uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                    bool *tie, unsigned step);

/* Either source: the font atlas (im NULL) or the image atlas (f NULL). */
static inline int ui_reference_any(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                   uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                   bool *tie)
{
	return ui_reference_grid(l, f, im, cb, img, w, h, pitch, exact, tie, 1);
}

/* The same on the pixels (x, y) with x and y both = step / 2 mod step only, the ones the launcher's frame check
 * samples (step 1: every pixel); the others are left as they are. Each of those pixels gets the same quads in the
 * same order as in the full drawing, so it is the full drawing's value there (ui_layout_test checks it). */
static inline int ui_reference_move(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                    uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                    bool *tie, unsigned step, bool *skip);

static inline int ui_reference_grid(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                    uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                    bool *tie, unsigned step)
{
	return ui_reference_move(l, f, im, cb, img, w, h, pitch, exact, tie, step, NULL);
}

/* The texel a pixel samples along one axis of a quad n pixels long spanning t texels from t0: pixel i's centre maps
 * to t0 + (i + 1/2) t / n (the uv the GPU interpolates). 1:1 (t = n): t0 + i. *near: the centre lies within 1/64 of a
 * texel of a texel's edge, where the interpolated uv's last bits may pick the other one. */
static inline unsigned ui_texel(unsigned t0, int i, int n, unsigned t, bool *near)
{
	if ((int)t == n) {
		*near = false;
		return t0 + (unsigned)i;
	}
	const long long num = (2LL * i + 1) * (long long)t, den = 2LL * n, rem = num % den;
	*near = rem * 64 < den || (den - rem) * 64 < den;
	return t0 + (unsigned)(num / den);
}

/* ui_reference_grid() with the list's moving quads at its factor e (ui_quad_at) and its scaled ones sampled as the
 * GPU's nearest sampler does (ui_texel). skip (optional, w x h, all false on entry): true where a scaled quad's pixel
 * sits within 1/64 texel of a texel's edge (the frame check does not judge it); without skip such a pixel takes the
 * texel the exact centre falls in. */
static inline int ui_reference_move(const struct ui_list *l, const struct ui_font *f, const struct ui_image *im,
                                    uint32_t cb, uint32_t *img, unsigned w, unsigned h, unsigned pitch, bool *exact,
                                    bool *tie, unsigned step, bool *skip)
{
	if (!step)
		return -1;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		int r[4];
		ui_quad_at(q, l->e, r);
		const int qx = r[0], qy = r[2], qw = r[1] - r[0], qh = r[3] - r[2];
		if (qw <= 0 || qh <= 0)
			continue;
		const unsigned tw = q->tw ? q->tw : (unsigned)qw, th = q->th ? q->th : (unsigned)qh;
		float rgba[4];
		ui_quad_rgba_at(q, l->e, ui_list_v(l), rgba);
		const int ylo = q->clip && q->cy0 > qy ? q->cy0 : qy;   /* the scissor's lines */
		const int yhi = q->clip && q->cy1 < qy + qh ? q->cy1 : qy + qh;
		for (int y = ui_grid_first(ylo, step); y < yhi && y < (int)h; y += (int)step)
			for (int x = ui_grid_first(qx, step); x < qx + qw && x < (int)w; x += (int)step) {
				bool nu = false, nv = false;
				const unsigned tu = q->solid ? q->u : ui_texel(q->u, x - qx, qw, tw, &nu);
				const unsigned tv = q->solid ? q->v : ui_texel(q->v, y - qy, qh, th, &nv);
				if (skip && (nu || nv))
					skip[(size_t)y * w + (unsigned)x] = true;
				struct blend_in in = { .word = cb, .mask = 0xF };
				bool nm = false;
				const float m8 = ui_mask_at(q, y, &nm);
				if (skip && nm)
					skip[(size_t)y * w + (unsigned)x] = true;
				if (im) {
					if (tu >= im->w || tv >= im->h)
						return -1;
					ui_source_img_mask(rgba, im->rgba + ((size_t)tv * im->w + tu) * 4, m8, in.src);
				} else {
					ui_source_mask(rgba, f->atlas[(size_t)tv * f->h->atlas_w + tu], m8, in.src);
				}
				uint8_t dst[4];
				struct blend_out o;
				uint32_t *p = &img[(size_t)y * pitch + (unsigned)x];
				ui_unpack_bgra(*p, dst);
				if (blend_ref(&in, dst, &o))
					return -1;
				*p = ui_pack_bgra(o.byte);
				/* exact only if this result is exact and it does not carry an earlier rounded
				 * destination (it does unless the source is opaque) */
				if (exact) {
					bool *e = &exact[(size_t)y * w + (unsigned)x];
					*e = o.exact[0] && o.exact[1] && o.exact[2] && o.exact[3] && (*e || in.src[3] >= 1.0);
				}
				if (tie)
					tie[(size_t)y * w + (unsigned)x] = o.tie;
			}
	}
	return 0;
}

#endif /* ARIEL_LAUNCHER_UI_H */
