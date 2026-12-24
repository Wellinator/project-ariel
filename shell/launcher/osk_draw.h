/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the on-screen keyboard's drawing on the CPU canvas. THE UI TRACK'S
 * FILE (DESIGN.md "On-screen keyboard" and "Text field"; the web prototype shell/design/home.html,
 * the CSS of .kbd / .kpan / .kk / .kstrip, kGeo() and renderKbd()). The rules and the state are
 * launcher/osk.h's.
 *
 *   osk_draw(c, k, v, th, now)
 *     c     launcher/canvas.h (either mode) over a full-screen layer at the mode's size, cleared to
 *           transparent by the caller; the design grid is UI_GRID_W x UI_GRID_H scaled by
 *           the grid's height on the screen (layout.h ui_grid_h), centred (as launcher/home_menu_draw.h)
 *     k     the keyboard's state (launcher/osk.h); never written here. !k->on draws nothing
 *     v     the caller's view: form (below), label (NULL: "Text" for a field, "Your name" for a
 *           name), enter (the Done key's label; NULL: "Done"), help (the name's help line, may be
 *           NULL), corner (the font of the buttons on the keys, the HUD's font/hud.afn, which has the
 *           18/600 style; NULL or without it: no buttons drawn), since_ns (the caret blink's phase
 *           origin), reduced (reduced motion: the caret stands)
 *     th    the user's theme (launcher/layout.h ui_themes)
 *     now   the clock of since_ns (CLOCK_MONOTONIC ns)
 *   returns the ns until the drawing changes by itself (the caret's next blink), 0 when it stands.
 *
 * The forms (enum oskd_form), two sizes of one grid (oskd_geo, home.html kGeo):
 *   OSKD_NAME   the launcher's own name entry: the full-width panel, with the name's head over it;
 *   OSKD_FIELD  a title's text field (libSceImeDialog): the compact panel with a head of its own;
 *   OSKD_PANEL  a title's libSceIme panel: the compact panel's keys alone (the title draws the text,
 *               so no caret: the return is 0).
 * Over a title nothing is drawn outside the panel: no veil, no scrim, no hint row. The panel is laid out at
 * its default place and drawn moved by whole screen px (oskd_rect: v->dx, v->dy grid px scaled, cut towards
 * the default place), so on a scaled grid too every place has the same pixels, and a drawn panel can be copied
 * to a new one (launcher/hud_live.h); launcher/osk_move.h gives the place; a name's never moves.
 *
 * The drawing, in grid px (home.html):
 *   - a name: the scrim from y 430 to the bottom, transparent -> deep 78 % at 38 % -> deep 88 %
 *     (.kbd .kscrim); the wordmark (.brand); the avatar's circle, 192 px at (96, 196) (.kav; no avatars
 *     exist in C yet, users come in K4: a neutral stand-in disc, glass with a 1 px line edge); the
 *     label in Label dim at (336, 220) (.klabel); the text in Headline at top 264, 56 tall (.kname),
 *     the caret 3 x 52; the rule, 2 px line at y 340 (.kline); the foot at 352 in Label (.kfoot): the
 *     message in ink (.warn) or the help in dim, "len / max" right-aligned in dim;
 *   - a field's head (.khead): 24 px in, from 12 px down: the label or the message in its place, and
 *     "len / max" right-aligned, in Label; under them the text in Title, 44 tall, the caret 3 x 36;
 *   - the caret in ink with 1 px each side, blinking 1.06 s, visible the first half (kblink), standing
 *     with reduced motion; an empty text: the caret then " Type here" / " Type a name" in dim (.ph);
 *     text wider than the line: Ariel's rule, no source: the window starts at the smallest index that
 *     keeps the caret on the line, and no glyph is drawn past the line's end; the text is osk.h's
 *     UTF-16 units (sdk/PROPOSAL-ime-dialog-channel.md, 2A), walked by character (a surrogate pair one
 *     step, osk.h "characters"); a character beyond Latin-1 (the atlas) is drawn and measured as '?'
 *     (as ui_utf8_next gives), so the window and the cut match what is drawn;
 *   - the plate (.kplate), radius 22 with a 1 px line edge: glass-strong; over a title deep at 90 %;
 *   - the keys (.kk), radius 10: line at 37.5 % with the 1 px top inner edge at 58 %; the focused key
 *     in the focus colour with the ground's text and no edge; with the strip open its source at focus
 *     22 %, no edge (.kk.src). Characters in ink, Body (over a title Label); the function keys in
 *     Label dim, Done in Label ink (.kk.done asks weight 600: the atlas has no Label SemiBold, so it
 *     is Label 400); Shift in the focus colour when lit, its arrow filled when locked; the layer in
 *     use in ink, underlined (.kk.inuse: 3 px of the focus colour, 12 px in, 5 px up); the icons of
 *     KICON (36 px, over a title 30);
 *   - the button on a key (.kcut): a shape 18 x 18 (its stroke 2.25) or text in 18/600, dim (the
 *     ground's colour on the focused key), its line 18 tall 6 px down, right-aligned 8 px in. The accent key over a title is one narrow column: its
 *     letter stands 10 px left of the centre, clear of the corner;
 *   - the variant strip (.kstrip) over the row above, 8 px left of its key, its right end
 *     at most 8 px from the panel's: 8 px padding, items 64 x 64 (over a title 48: both
 *     fit over the digits' row) radius 14, 8 (6) apart, radius 22, the
 *     ground at 97 % (keys lie under it), 1 px line; the chosen item in the focus colour with the
 *     ground's text. Its box-shadow (0 24px 56px) is not drawn.
 * Not drawn: the prototype's "Illustrative" note; the 260 ms opacity transition (.kbd.on).
 * Ariel's own (no source):
 *   - on a wider mode the scrim spans the whole canvas width (the prototype's .kscrim sits inside
 *     the 1920 .stage; full width avoids a hard edge at the band; the author approved the 2560
 *     previews);
 *   - the name's help line is cut to 3/4 of the line (1116 px) with "...", a field's label or message
 *     to the room the count leaves;
 *   - the Done key's label is cut to the key's width minus 16 px with "...";
 *   - a clock before since_ns counts as the blink's phase 0 (the caret shown until since + 530 ms).
 *
 * Controls of shell/osk_draw_test only (v->ctl): OSKD_CTL_NO_WINDOW (the text drawn from index 0
 * with no window and no cut), OSKD_CTL_BLINK (reduced motion ignored: the caret blinks anyway),
 * OSKD_CTL_PAIR_TWO (the text walked by unit: a surrogate pair drawn as two '?'), OSKD_CTL_SCRIM (the
 * name's scrim drawn over a title too), OSKD_CTL_CENTRED (the accent key's letter in its centre),
 * OSKD_CTL_STRIP_STAYS (the strip of a moved panel drawn at the default place), OSKD_CTL_GRID (a moved panel laid
 * out at its new grid place: its keys' edges round by the place).
 */
#ifndef ARIEL_LAUNCHER_OSK_DRAW_H
#define ARIEL_LAUNCHER_OSK_DRAW_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "home_menu_draw.h"
#include "osk.h"

enum { OSKD_CTL_NO_WINDOW = 1u << 0, OSKD_CTL_BLINK = 1u << 1, OSKD_CTL_PAIR_TWO = 1u << 2, OSKD_CTL_SCRIM = 1u << 3,
       OSKD_CTL_CENTRED = 1u << 4, OSKD_CTL_STRIP_STAYS = 1u << 5, OSKD_CTL_GRID = 1u << 6 };

enum oskd_form { OSKD_NAME, OSKD_FIELD, OSKD_PANEL };

struct osk_view {
	enum oskd_form form;
	const char *label;      /* NULL: "Text" (a field) / "Your name" (a name) */
	const char *enter;      /* the Done key's label; NULL: "Done" */
	const char *help;       /* the name's help line (dim, when no message); NULL: none */
	const struct ui_font *corner;   /* the buttons' font (font/hud.afn); NULL: no buttons */
	uint64_t since_ns;      /* the caret blink's phase origin */
	bool reduced;           /* reduced motion */
	int dx, dy;             /* a title's panel, grid px from its default place (0, 0: there); a name: not used */
	unsigned ctl;           /* OSKD_CTL_*: osk_draw_test's controls only */
};

#define OSKD_AV_X       96      /* .kbd .kav: left 96px, top 196px, 192 x 192, border-radius 50% */
#define OSKD_AV_Y       196
#define OSKD_AV_D       192
#define OSKD_LABEL_X    336     /* .kbd .klabel: left 336px, top 220px */
#define OSKD_LABEL_Y    220
#define OSKD_NAME_Y     264     /* .kbd .kname: top 264px, height 56px, align-items center */
#define OSKD_NAME_H     56
#define OSKD_CARET_W    3       /* .kbd .kcaret: width 3px, height 52px, margin 0 1px */
#define OSKD_CARET_H    52
#define OSKD_CARET_M    1
#define OSKD_BLINK_NS   1060000000ull   /* .kcaret: animation kblink 1.06s steps(1); 50% opacity 0 */
#define OSKD_LINE_X     336     /* .kbd .kline: left 336px, top 340px, width 1488px, height 2px */
#define OSKD_LINE_Y     340
#define OSKD_LINE_W     1488
#define OSKD_LINE_H     2
#define OSKD_FOOT_Y     352     /* .kbd .kfoot: top 352px, width 1488px, space-between */
#define OSKD_SCRIM_Y    430     /* .kbd .kscrim: top 430px; deep 78% at 38%, 88% at 100% */
#define OSKD_HEAD       96      /* kGeo: a field's head over the keys */
#define OSKD_HEAD_X     24      /* .khead: left / right 24px, top 12px; .kh1 one Label line (36), .kh2 height 44px */
#define OSKD_HEAD_Y     12
#define OSKD_HEAD_TEXT  48
#define OSKD_HEAD_H     44
#define OSKD_HEAD_CARET 36      /* .khead .kh2 .kcaret: height 36px */
#define OSKD_PLATE_R    22.0f
#define OSKD_KEY_R      10.0f
#define OSKD_COR_PX     18      /* .kcut: font 18px / 600, line 18px, right 8px, top 6px */
#define OSKD_COR_WEIGHT 600
#define OSKD_COR_X      8
#define OSKD_COR_Y      6
#define OSKD_USE_X      12      /* .kk.inuse::after: left / right 12px, bottom 5px, height 3px */
#define OSKD_USE_Y      5
#define OSKD_USE_H      3
#define OSKD_STRIP_PAD  8       /* .kstrip: padding 8px, radius 22px, border 1px; its right end 8px inside the panel */
#define OSKD_STRIP_R    22.0f
#define OSKD_STRIP_IT_R 14.0f

/* The panel in the grid (home.html kGeo): its origin and size; the keys' offset in it, size and gap;
 * the strip's item and gap; the icons' size. */
struct oskd_geo { int x, y, w, h, kx, ky, kw, kh, gap, item, igap, icon; };

static inline struct oskd_geo oskd_geo(enum oskd_form form)
{
	if (form == OSKD_NAME)
		return (struct oskd_geo){ 80, 504, 1760, 514, 16, 16, 148, 72, 10, 64, 8, 36 };
	/* 793 x 408: libSceIme's panel (research/libSceIme-spec.md, GetPanelSize, level 3) */
	const int head = form == OSKD_FIELD ? OSKD_HEAD : 0, w = 793, h = 408 + head;
	return (struct oskd_geo){ (UI_GRID_W - w) / 2, UI_GRID_H - 48 - h, w, h, 9, 9 + head, 65, 60, 6, 48, 6, 30 };
}

/* The design grid on a w x h screen: fitted to it and centred (layout.h ui_grid_h; its top at ui_grid_oy). */
static inline struct hmd_grid oskd_grid(unsigned w, unsigned h)
{
	return hmd_grid_of(w, h);
}

/* A title's panel on a w x h screen at (dx, dy) grid px from its default place, in screen px: every pixel
 * osk_draw draws of it. The plate is the whole of it: its line is inside its edge (cv_panel), it has no shadow,
 * the focus is a key's fill, and the strip stays inside (oskd_strip_box: a letter's row is 1 or lower, so its
 * top is at least ky - gap = 3 px down; kx - 8 = 1 px from the left at least, 8 px from the right). hud_test judges it. */
struct oskd_rect { int x, y, w, h; };
static inline struct oskd_rect oskd_rect(enum oskd_form form, unsigned w, unsigned h, int dx, int dy)
{
	const struct oskd_geo o = oskd_geo(form);
	const struct hmd_grid g = oskd_grid(w, h);
	const int x = hmd_x(&g, o.x), y = hmd_s(&g, o.y);
	return (struct oskd_rect){ x + hmd_s(&g, dx), ui_grid_oy(w, h) + y + hmd_s(&g, dy), hmd_x(&g, o.x + o.w) - x,
	                           hmd_s(&g, o.y + o.h) - y };
}

/* A key's grid box (renderKbd). */
static inline void oskd_key_box(const struct oskd_geo *o, unsigned row, const struct osk_key *key, int *x, int *y, int *w,
                                int *h)
{
	*x = o->x + o->kx + key->x0 * (o->kw + o->gap);
	*y = o->y + o->ky + (int)row * (o->kh + o->gap);
	*w = key->w * o->kw + (key->w - 1) * o->gap;
	*h = o->kh;
}

/* The strip's grid box for the focused key and n variants (renderKbd, .kstrip). No letter is on the
 * top row, so the strip always has a row to lie over. */
static inline void oskd_strip_box(const struct oskd_geo *o, const struct osk *k, unsigned n, int *x, int *y, int *w, int *h)
{
	int kx, ky, kw, kh;
	oskd_key_box(o, k->r, osk_focused(k), &kx, &ky, &kw, &kh);
	*w = (int)n * o->item + ((int)n - 1) * o->igap + 2 * OSKD_STRIP_PAD + 2;
	*h = o->item + 2 * OSKD_STRIP_PAD + 2;
	const int end = o->x + o->w - OSKD_STRIP_PAD - *w;
	*x = kx - OSKD_STRIP_PAD < end ? kx - OSKD_STRIP_PAD : end;
	*y = ky - o->gap - *h;
}

/* One Latin-1 character as UTF-8 (the atlas reads UTF-8). */
static inline void oskd_utf8(uint8_t ch, char out[3])
{
	if (ch < 0x80) {
		out[0] = (char)ch;
		out[1] = 0;
	} else {
		out[0] = (char)(0xC0 | ch >> 6);
		out[1] = (char)(0x80 | (ch & 0x3F));
		out[2] = 0;
	}
}

static inline const struct afn_glyph *oskd_glyph(const struct ui_font *f, unsigned st, uint8_t ch)
{
	const struct afn_glyph *g = ui_glyph(f, st, ch);
	return g ? g : ui_glyph(f, st, '?');
}

/* A character's advance, and how far right of the pen its ink reaches (the larger of the two). */
static inline int oskd_adv(const struct ui_font *f, unsigned st, uint8_t ch)
{
	const struct afn_glyph *g = oskd_glyph(f, st, ch);
	return g ? g->advance : 0;
}
static inline int oskd_reach(const struct ui_font *f, unsigned st, uint8_t ch)
{
	const struct afn_glyph *g = oskd_glyph(f, st, ch);
	if (!g)
		return 0;
	const int ink = g->xoff + (int)g->w;
	return ink > g->advance ? ink : g->advance;
}

/* A key's cap: fill, and the 1 px top inner edge (box-shadow inset 0 1px 0) when edge is set. */
static inline void oskd_cap(struct canvas *c, const struct hmd_grid *g, int x, int y, int w, int h, float r,
                            const struct cv_rgba *fill, const struct cv_rgba *edge)
{
	const int x0 = hmd_x(g, x), y0 = hmd_s(g, y);
	const int W = hmd_x(g, x + w) - x0, H = hmd_s(g, y + h) - y0;
	const float k = (float)g->h / 1080.0f, R = r * k, d = k < 1.0f ? 1.0f : k;
	for (int j = 0; j < H; j++)
		for (int i = 0; i < W; i++) {
			const float px = (float)i + 0.5f, py = (float)j + 0.5f;
			const float out = cv_rrect_cov(px, py, 0, 0, (float)W, (float)H, R);
			cv_blend(c, x0 + i, y0 + j, fill, out);
			if (edge) {
				const float sh = cv_rrect_cov(px, py, 0, d, (float)W, (float)H, R);
				cv_blend(c, x0 + i, y0 + j, edge, out - sh);
			}
		}
}

/* ---- the icons (home.html KICON, viewBox 0 0 36 36, stroke 3, round joins / caps) ---- */

struct oskd_pt { float x, y; };

static inline float oskd_seg_d(float px, float py, struct oskd_pt a, struct oskd_pt b)
{
	const float vx = b.x - a.x, vy = b.y - a.y, wx = px - a.x, wy = py - a.y;
	const float l2 = vx * vx + vy * vy;
	float t = l2 > 0 ? (wx * vx + wy * vy) / l2 : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const float dx = wx - t * vx, dy = wy - t * vy;
	return sqrtf(dx * dx + dy * dy);
}

static inline bool oskd_inside(float px, float py, const struct oskd_pt *p, unsigned n)
{
	bool in = false;
	for (unsigned i = 0, j = n - 1; i < n; j = i++)
		if ((p[i].y > py) != (p[j].y > py) && px < (p[j].x - p[i].x) * (py - p[i].y) / (p[j].y - p[i].y) + p[i].x)
			in = !in;
	return in;
}

/* Polylines in the icon's viewBox: each of the n lines has its points, closed when set; filled
 * (the first line) when fill. Drawn into the size px box at grid (bx, by), the viewBox scaled to it, stroke 3 (1.5 each side),
 * the coverage analytic (distance to the nearest segment, a 1 px ramp). */
struct oskd_line { const struct oskd_pt *p; unsigned n; bool closed; };

static inline void oskd_icon(struct canvas *c, const struct hmd_grid *g, int bx, int by, int size,
                             const struct oskd_line *ls, unsigned nl, bool fill, const struct cv_rgba *col)
{
	const float k = (float)g->h / 1080.0f * (float)size / 36.0f;
	const int x0 = hmd_x(g, bx), y0 = hmd_s(g, by), S = hmd_s(g, size) + 2;
	for (int j = -2; j < S; j++)
		for (int i = -2; i < S; i++) {
			const float vx = ((float)i + 0.5f) / k, vy = ((float)j + 0.5f) / k;     /* the viewBox's units */
			float d = 1e9f;
			for (unsigned l = 0; l < nl; l++) {
				const unsigned segs = ls[l].closed ? ls[l].n : ls[l].n - 1;
				for (unsigned s = 0; s < segs; s++) {
					const float e = oskd_seg_d(vx, vy, ls[l].p[s], ls[l].p[(s + 1) % ls[l].n]);
					d = e < d ? e : d;
				}
			}
			float cov = 1.5f * k + 0.5f - d * k;
			if (fill && oskd_inside(vx, vy, ls[0].p, ls[0].n))
				cov = 1.0f;
			cv_blend(c, x0 + i, y0 + j, col, cov < 0 ? 0 : cov > 1 ? 1 : cov);
		}
}

/* KICON.del: M12 8h18v20H12L4 18z, M17 14l8 8, M25 14l-8 8. */
static const struct oskd_pt oskd_del_p[] = { {12, 8}, {30, 8}, {30, 28}, {12, 28}, {4, 18} };
static const struct oskd_pt oskd_del_a[] = { {17, 14}, {25, 22} };
static const struct oskd_pt oskd_del_b[] = { {25, 14}, {17, 22} };
/* KICON.shift: M18 5L5 19h7v11h12V19h7z (filled when locked, .kk.lock). */
static const struct oskd_pt oskd_shift_p[] = { {18, 5}, {5, 19}, {12, 19}, {12, 30}, {24, 30}, {24, 19}, {31, 19} };
/* KICON.space: M5 15v8h26v-8. */
static const struct oskd_pt oskd_space_p[] = { {5, 15}, {5, 23}, {31, 23}, {31, 15} };
/* KICON.cl: M23 9v18L10 18z; KICON.cr: M13 9v18l13-9z (both filled). */
static const struct oskd_pt oskd_left_p[] = { {23, 9}, {23, 27}, {10, 18} };
static const struct oskd_pt oskd_right_p[] = { {13, 9}, {13, 27}, {26, 18} };

/* ---- the button on a key ---- */

/* The button that does what a key does (DESIGN.md "Buttons by position"), PlayStation's label for every pad
 * (launcher/prompt.h): a face button's action, drawn as its shape, or a shoulder's, trigger's or stick's text
 * (home.html PADSET). */
struct oskd_btn { const char *text; enum prompt_act act; };     /* text NULL: the shape of act */

/* A key's button in b; false: a key with none. */
static inline bool oskd_button(unsigned id, struct oskd_btn *b)
{
	switch (id) {
	case OSK_KEY_SHIFT: *b = (struct oskd_btn){ .text = "L2" }; return true;
	case OSK_KEY_ACC:   *b = (struct oskd_btn){ .text = "R3" }; return true;
	case OSK_KEY_SPACE: *b = (struct oskd_btn){ .act = PROMPT_SPACE }; return true;
	case OSK_KEY_DEL:   *b = (struct oskd_btn){ .act = PROMPT_DEL }; return true;
	case OSK_KEY_LEFT:  *b = (struct oskd_btn){ .text = "L1" }; return true;
	case OSK_KEY_RIGHT: *b = (struct oskd_btn){ .text = "R1" }; return true;
	case OSK_KEY_CLOSE: *b = (struct oskd_btn){ .act = PROMPT_BACK }; return true;
	case OSK_KEY_DONE:  *b = (struct oskd_btn){ .text = "R2" }; return true;
	default:            return false;
	}
}

/* The corner font's 18/600 style, -1 when it has none. */
static inline int oskd_corner_style(const struct ui_font *f)
{
	for (unsigned i = 0; f && i < f->nsizes; i++)
		if (f->size[i]->px == OSKD_COR_PX && f->size[i]->weight == OSKD_COR_WEIGHT)
			return (int)i;
	return -1;
}

/* The button at the top right of the key's grid box: its shape, 18 px (.kcut svg), or its text. */
static inline void oskd_corner(struct canvas *c, const struct hmd_grid *g, const struct ui_font *f, const struct oskd_btn *b,
                               int kx, int ky, int kw, const struct cv_rgba *col)
{
	const int st = oskd_corner_style(f);
	if (st < 0)
		return;
	if (!b->text) {
		hmd_shape(c, g, prompt_shapes[b->act], kx + kw - OSKD_COR_X - OSKD_COR_PX, ky + OSKD_COR_Y, OSKD_COR_PX, col);
		return;
	}
	const struct ui_font *own = c->font;
	c->font = f;
	cv_text(c, (unsigned)st, hmd_x(g, kx + kw - OSKD_COR_X) - cv_tw(f, (unsigned)st, b->text),
	        cv_baseline(f, (unsigned)st, hmd_s(g, ky + OSKD_COR_Y), OSKD_COR_PX), b->text, col);
	c->font = own;
}

/* ---- the text line ---- */

/* What a character of the text is drawn as: its unit when Latin-1, '?' beyond (a pair too). */
static inline uint8_t oskd_shown(uint16_t u)
{
	return u <= 0xFF ? (uint8_t)u : (uint8_t)'?';
}

/* The units of the character starting at i / ending at i (osk.h's; one each with OSKD_CTL_PAIR_TWO). */
static inline unsigned oskd_units_at(const struct osk *k, unsigned i, bool by_unit)
{
	return by_unit ? 1 : osk_units_at(k, i);
}
static inline unsigned oskd_units_before(const struct osk *k, unsigned i, bool by_unit)
{
	return by_unit ? 1 : osk_units_before(k, i);
}

/* The first unit drawn: the smallest character start whose run to the caret, with the caret's
 * advance, fits the line (Ariel's rule; the prototype has no long text). */
static inline unsigned oskd_window(const struct ui_font *f, unsigned st, const struct osk *k, int line_w, int caret_adv, bool by_unit)
{
	int w = caret_adv;
	unsigned s = k->caret;
	while (s > 0) {
		const unsigned n = oskd_units_before(k, s, by_unit);
		const int a = oskd_adv(f, st, oskd_shown(k->text[s - 1]));
		if (w + a > line_w)
			break;
		w += a;
		s -= n;
	}
	return s;
}

/* Units [a, b) at pen x, by character; stops before one whose ink would cross x_end (unless nocut). */
static inline int oskd_run(struct canvas *c, unsigned st, const struct osk *k, unsigned a, unsigned b, int x, int base, int x_end,
                           bool nocut, bool by_unit, const struct cv_rgba *col, bool *cut)
{
	const struct ui_font *f = c->font;
	for (unsigned i = a, n; i < b; i += n) {
		n = oskd_units_at(k, i, by_unit);
		n = i + n > b ? b - i : n;      /* never past b (osk.h keeps the caret out of a pair) */
		const uint8_t ch = oskd_shown(k->text[i]);
		if (!nocut && x + oskd_reach(f, st, ch) > x_end) {
			*cut = true;
			return x;
		}
		char u[3];
		oskd_utf8(ch, u);
		x = cv_text(c, st, x, base, u, col);
	}
	return x;
}

/* The text on its line, from grid (x, y), w x h, in a style, with the caret ch tall and an empty text's
 * placeholder; the ns until the caret's next blink, 0 when it stands. */
static inline uint64_t oskd_text(struct canvas *c, const struct hmd_grid *g, const struct osk *k, const struct osk_view *v,
                                 unsigned st, unsigned ph_st, const char *holder, int gx, int gy, int gw, int gh, int ch,
                                 const struct cv_rgba *ink, const struct cv_rgba *dim, uint64_t now_ns)
{
	const struct ui_font *f = c->font;
	const int lx0 = hmd_x(g, gx), lx1 = hmd_x(g, gx + gw);
	const int base = hmd_s(g, ui_baseline(f, st, ui_centre_top(st, gy, gh)));
	const int cm = hmd_s(g, OSKD_CARET_M) > 0 ? hmd_s(g, OSKD_CARET_M) : 1;
	const int cw = hmd_s(g, OSKD_CARET_W) > 0 ? hmd_s(g, OSKD_CARET_W) : 1;
	const bool nowin = v->ctl & OSKD_CTL_NO_WINDOW, by_unit = v->ctl & OSKD_CTL_PAIR_TWO;
	const unsigned start = nowin ? 0 : oskd_window(f, st, k, lx1 - lx0, 2 * cm + cw, by_unit);
	bool cut = false;
	int x = oskd_run(c, st, k, start, k->caret, lx0, base, lx1, nowin, by_unit, ink, &cut);
	const bool still = v->reduced && !(v->ctl & OSKD_CTL_BLINK);
	const uint64_t ph = now_ns > v->since_ns ? (now_ns - v->since_ns) % OSKD_BLINK_NS : 0;
	if ((still || ph < OSKD_BLINK_NS / 2) && !cut) {
		const int cy = hmd_s(g, gy + (gh - ch) / 2);
		cv_fill(c, x + cm, cy, cw, hmd_s(g, gy + (gh + ch) / 2) - cy, ink);
	}
	x += 2 * cm + cw;
	if (k->len == 0) {
		if (nowin || x + cv_tw(f, ph_st, holder) <= lx1)
			cv_text(c, ph_st, x, base, holder, dim);
	} else if (!cut) {
		oskd_run(c, st, k, k->caret, k->len, x, base, lx1, nowin, by_unit, ink, &cut);
	}
	if (still)
		return 0;
	if (now_ns < v->since_ns)
		return v->since_ns + OSKD_BLINK_NS / 2 - now_ns;
	return ph < OSKD_BLINK_NS / 2 ? OSKD_BLINK_NS / 2 - ph : OSKD_BLINK_NS - ph;
}

/* The refusal's words, false when there is none. */
static inline bool oskd_message(const struct osk *k, char *s, size_t n)
{
	if (k->msg == OSK_MSG_LIMIT)
		snprintf(s, n, "%u characters at most", k->max);
	else if (k->msg == OSK_MSG_NO_LETTER)
		snprintf(s, n, "A name needs one letter");
	return k->msg != OSK_MSG_NONE;
}

static inline uint64_t osk_draw(struct canvas *c, const struct osk *k, const struct osk_view *v, const struct ui_theme *th,
                                uint64_t now_ns)
{
	if (!k->on)
		return 0;
	const struct ui_font *f = c->font;
	const struct hmd_grid g = oskd_grid(c->w, c->h);
	const int gy = ui_grid_oy(c->w, c->h);
	struct oskd_geo o = oskd_geo(v->form);
	const bool name = v->form == OSKD_NAME;
	const struct cv_rgba ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f), glass = hmd_tok(th->glass, 1.0f),
	                     plate = name ? hmd_tok(th->glass_strong, 1.0f) : hmd_tok(th->deep, 0.90f),
	                     line = hmd_tok(th->line, 1.0f), ground = hmd_tok(th->ground, 1.0f),
	                     focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f),
	                     src = hmd_tok(th->has_focus ? th->focus : th->ink, 0.22f),
	                     cap = hmd_tok(th->line, 0.375f), cap_edge = hmd_tok(th->line, 0.58f);
	char s[256], num[32];
	uint64_t again = 0;
	snprintf(num, sizeof num, "%u / %u", k->len, k->max);

	/* a name's scrim */
	if (name || (v->ctl & OSKD_CTL_SCRIM)) {
		const int sy0 = gy + hmd_s(&g, OSKD_SCRIM_Y), sh = (int)c->h - sy0;     /* on to the screen's foot */
		for (int y = sy0; y < (int)c->h; y++) {
			const float t = ((float)(y - sy0) + 0.5f) / (float)sh;
			const float a = t < 0.38f ? 0.78f * t / 0.38f : 0.78f + (0.88f - 0.78f) * (t - 0.38f) / (1.0f - 0.38f);
			const struct cv_rgba q = hmd_tok(th->deep, a);
			cv_fill(c, 0, y, (int)c->w, 1, &q);
		}
	}

	c->oy = gy;             /* the rest in the grid, at its place on the screen */

	/* a name's head: the wordmark, the avatar's stand-in, the label, the text, the rule, the foot */
	if (name) {
		hmd_brand(c, &g, &ink, &focus);
		hmd_box(c, &g, OSKD_AV_X, OSKD_AV_Y, OSKD_AV_D, OSKD_AV_D, OSKD_AV_D / 2.0f, &glass, &line);
		cv_text(c, UI_LABEL, hmd_x(&g, OSKD_LABEL_X), hmd_s(&g, ui_baseline(f, UI_LABEL, OSKD_LABEL_Y)),
		        v->label ? v->label : "Your name", &dim);
		again = oskd_text(c, &g, k, v, UI_HEADLINE, UI_HEADLINE, " Type a name", OSKD_LINE_X, OSKD_NAME_Y, OSKD_LINE_W,
		                  OSKD_NAME_H, OSKD_CARET_H, &ink, &dim, now_ns);
		const int lx0 = hmd_x(&g, OSKD_LINE_X), lx1 = hmd_x(&g, OSKD_LINE_X + OSKD_LINE_W);
		cv_fill(c, lx0, hmd_s(&g, OSKD_LINE_Y), lx1 - lx0,
		        hmd_s(&g, OSKD_LINE_Y + OSKD_LINE_H) - hmd_s(&g, OSKD_LINE_Y), &line);
		const int fbase = hmd_s(&g, ui_baseline(f, UI_LABEL, OSKD_FOOT_Y));
		if (oskd_message(k, s, sizeof s)) {
			cv_text(c, UI_LABEL, lx0, fbase, s, &ink);
		} else if (v->help) {
			hmd_fit(f, UI_LABEL, v->help, (lx1 - lx0) * 3 / 4, s, sizeof s);
			cv_text(c, UI_LABEL, lx0, fbase, s, &dim);
		}
		cv_text(c, UI_LABEL, lx1 - cv_tw(f, UI_LABEL, num), fbase, num, &dim);
	}

	/* a title's panel at its place: all that follows moved by whole px (oskd_rect) */
	if (!name && (v->ctl & OSKD_CTL_GRID)) {        /* control: the layout itself moved */
		o.x += v->dx;
		o.y += v->dy;
	} else if (!name) {
		c->ox = hmd_s(&g, v->dx);
		c->oy = gy + hmd_s(&g, v->dy);
	}

	/* the plate, and a field's head on it */
	hmd_box(c, &g, o.x, o.y, o.w, o.h, OSKD_PLATE_R, &plate, &line);
	if (v->form == OSKD_FIELD) {
		const int hx = o.x + OSKD_HEAD_X, hw = o.w - 2 * OSKD_HEAD_X, x0 = hmd_x(&g, hx), x1 = hmd_x(&g, hx + hw);
		const int hbase = hmd_s(&g, ui_baseline(f, UI_LABEL, o.y + OSKD_HEAD_Y)), nw = cv_tw(f, UI_LABEL, num);
		char m[64];
		const bool warn = oskd_message(k, m, sizeof m);
		hmd_fit(f, UI_LABEL, warn ? m : v->label ? v->label : "Text", x1 - x0 - nw - hmd_s(&g, OSKD_HEAD_X), s, sizeof s);
		cv_text(c, UI_LABEL, x0, hbase, s, warn ? &ink : &dim);
		cv_text(c, UI_LABEL, x1 - nw, hbase, num, &dim);
		again = oskd_text(c, &g, k, v, UI_TITLE, UI_BODY, " Type here", hx, o.y + OSKD_HEAD_TEXT, hw, OSKD_HEAD_H,
		                  OSKD_HEAD_CARET, &ink, &dim, now_ns);
	}

	/* the keys */
	const bool caps = osk_caps(k);
	const unsigned lst = name ? UI_BODY : UI_LABEL;         /* the characters' style */
	for (unsigned r = 0; r < OSK_ROWS; r++)
		for (unsigned i = 0; i < osk_row_len[r]; i++) {
			const struct osk_key *key = &osk_rows[r][i];
			int kx, ky, kw, kh;
			oskd_key_box(&o, r, key, &kx, &ky, &kw, &kh);
			const bool on = r == k->r && i == k->c;
			const bool foc = on && !k->strip, is_src = on && k->strip;
			oskd_cap(c, &g, kx, ky, kw, kh, OSKD_KEY_R, foc ? &focus : is_src ? &src : &cap, on ? NULL : &cap_edge);
			const uint8_t ch = osk_key_char(k, key);
			const bool letter = key->id < OSK_LETTERS;
			const bool in_use = (key->id == OSK_KEY_ABC && k->layer == OSK_LAYER_ABC) ||
			                    (key->id == OSK_KEY_SYM && k->layer == OSK_LAYER_SYM) ||
			                    (key->id == OSK_KEY_ACC && k->layer == OSK_LAYER_ACC);
			const struct cv_rgba *col = foc ? &ground : key->id == OSK_KEY_SHIFT && k->shift > 0 ? &focus
			                          : letter || in_use || key->id == OSK_KEY_DONE ? &ink : &dim;
			const char *label = NULL;
			const struct oskd_line *ls = NULL;
			unsigned nl = 1;
			bool fill = false;
			char u[3];
			static const struct oskd_line del[] = { { oskd_del_p, 5, true }, { oskd_del_a, 2, false }, { oskd_del_b, 2, false } },
			                              shift[] = { { oskd_shift_p, 7, true } }, space[] = { { oskd_space_p, 4, false } },
			                              left[] = { { oskd_left_p, 3, true } }, right[] = { { oskd_right_p, 3, true } };
			switch (key->id) {
			case OSK_KEY_ABC:   label = "ABC"; break;
			case OSK_KEY_SYM:   label = "@#:"; break;
			case OSK_KEY_ACC:   label = "\xc3\xa0"; break;
			case OSK_KEY_CLOSE: label = "Close"; break;
			case OSK_KEY_DONE:  label = v->enter ? v->enter : "Done"; break;
			case OSK_KEY_DEL:   ls = del; nl = 3; break;
			case OSK_KEY_SHIFT: ls = shift; fill = k->shift == 2; break;
			case OSK_KEY_SPACE: ls = space; break;
			case OSK_KEY_LEFT:  ls = left; fill = true; break;
			case OSK_KEY_RIGHT: ls = right; fill = true; break;
			default:
				if (ch) {
					oskd_utf8(caps ? osk_upper(ch) : ch, u);
					label = u;
				}
			}
			if (ls) {
				oskd_icon(c, &g, kx + (kw - o.icon) / 2, ky + (kh - o.icon) / 2, o.icon, ls, nl, fill, col);
			} else if (label) {
				const unsigned st = letter ? lst : UI_LABEL;
				/* .kbd.ime .kk[data-k=acc]: padding-right 20px */
				const int lw = key->id == OSK_KEY_ACC && !name && !(v->ctl & OSKD_CTL_CENTRED) ? kw - 20 : kw;
				const int X = hmd_x(&g, kx), W = hmd_x(&g, kx + lw) - X;
				hmd_fit(f, st, label, letter ? W : W - hmd_s(&g, 16), s, sizeof s);
				cv_text(c, st, X + (W - cv_tw(f, st, s)) / 2, hmd_s(&g, ui_baseline(f, st, ui_centre_top(st, ky, kh))), s, col);
			}
			if (in_use) {
				const int X = hmd_x(&g, kx + OSKD_USE_X), Y = hmd_s(&g, ky + kh - OSKD_USE_Y - OSKD_USE_H);
				cv_fill(c, X, Y, hmd_x(&g, kx + kw - OSKD_USE_X) - X, hmd_s(&g, ky + kh - OSKD_USE_Y) - Y, foc ? &ground : &focus);
			}
			struct oskd_btn b;
			if (oskd_button(key->id, &b))
				oskd_corner(c, &g, v->corner, &b, kx, ky, kw, foc ? &ground : &dim);
		}

	/* the variant strip over the focused key */
	if (k->strip) {
		unsigned n = 0;
		const uint8_t *vs = osk_variants(k->strip_of, &n);
		if (vs && n) {
			const struct cv_rgba under = hmd_tok(th->ground, 0.97f);
			int bx, by, bw, bh;
			if (v->ctl & OSKD_CTL_STRIP_STAYS)
				c->ox = 0, c->oy = gy;
			oskd_strip_box(&o, k, n, &bx, &by, &bw, &bh);
			hmd_box(c, &g, bx, by, bw, bh, OSKD_STRIP_R, &under, &line);
			for (unsigned i = 0; i < n; i++) {
				const int ix = bx + 1 + OSKD_STRIP_PAD + (int)i * (o.item + o.igap), iy = by + 1 + OSKD_STRIP_PAD;
				const bool chosen = i == k->strip_i;
				if (chosen)
					hmd_box(c, &g, ix, iy, o.item, o.item, OSKD_STRIP_IT_R, &focus, NULL);
				char u[3];
				oskd_utf8(caps ? osk_upper(vs[i]) : vs[i], u);
				const int X = hmd_x(&g, ix), W = hmd_x(&g, ix + o.item) - X;
				cv_text(c, lst, X + (W - cv_tw(f, lst, u)) / 2, hmd_s(&g, ui_baseline(f, lst, ui_centre_top(lst, iy, o.item))),
				        u, chosen ? &ground : &ink);
			}
		}
	}
	c->ox = c->oy = 0;
	return again;
}

#endif
