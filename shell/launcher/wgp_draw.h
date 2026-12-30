/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Advanced, the WGP map's drawing (DESIGN.md "Settings, Advanced (the WGP map)";
 * shell/design/home.html .wgh, .wlanes, .wlane, .wsl, .wkey, .dg, .wbal, .wgsay, wgRowsHtml, wgSeSvg, wgKey). The
 * state, the words and the rules are launcher/wgp_screen.h's. Included by launcher/home.h before settings_scene (it
 * draws with home.h's set_row_draw, ps_nine and notice_wrap); checked by shell/wgp_screen_test.
 *
 * In the rows' place (design px, the prototype's CSS): the header (Title, "WGP map · <status>") at the rows' top
 * + 6, the line under it (Label, dim); the lanes 8 + 14 px under it, one per SA, 72 tall, 8 apart, 24 between the two
 * SEs (.wlanes gap 8px and the 8 px .gap between them); in a lane the SA's name (Body, dim; ink on the focused lane,
 * whose fill is the line token), the five slots from 28 + 128 + 16 px (72 x 36, 8 apart, centred), the SA's CUs as the
 * value (Body, dim, right-aligned); the key 8 + 12 px under the lanes (Label, dim: a 32 x 18 mark, 10 px, the word,
 * 22 px between items; none while the map is not known); the rows under it 4 + 24 + 8 px down (Settings' rows, 8 apart), or
 * the question (.sq: Title, padding 6 / 14) and its two answers.
 *
 * Declared deviations (the renderer has no shape for them; the closest with the shapes it has):
 *  - a slot's corners are radius 14 (the menu item's baked disc, PS_MENU_IT), not 10; its 2 px outline is the focused
 *    row's ring (PS_SROW_RING, radius 28, 4 thick) scaled by half: radius 14, 2 thick. The key's marks use the dot's
 *    disc (PS_DOT, radius 6, as the design's 6) and the same ring scaled to radius 6 (under 1 px at the corners);
 *    the SEs' boxes radius 14 for 12;
 *  - the two chip glyphs are whole-pixel rectangles from the prototype's 24-unit icon (the body 12 x 12, its outline
 *    1.5 units, three pins a side), square corners where the icon rounds them (2.5 and 0.75);
 *  - the failed WGP's diagonal strike (74 x 3 at -26 degrees, round ends) is a staircase of 2 px columns, each the
 *    line's height (3 / cos 26) at its centre, square ends;
 *  - the changed bar (24 x 4, radius 2) is a rectangle;
 *  - the SEs' "Uneven" line has no warning triangle (its text stays where the 24 px icon and its 10 px gap leave it),
 *    and the focused SE's name is Label (400), not 28 px semibold (the font has no such style).
 * The 45 % fill (unchecked), the 22 % focus tint (the question's WGP), the 70 % / 40 % lanes and the chips' 70 % are
 * the token's alpha times the share, exact.
 */
#ifndef ARIEL_LAUNCHER_WGP_DRAW_H
#define ARIEL_LAUNCHER_WGP_DRAW_H

#include <math.h>

#include "wgp_screen.h"

#define WGD_HEAD_PAD    6       /* .wgh: padding 6px 28px 0 */
#define WGD_LANES_PAD   14      /* .wlanes: padding 14px 0 0 */
#define WGD_LANE_H      72      /* .wlane: height 72px, padding 0 28px, border-radius 18px, gap 16px */
#define WGD_LANE_GAP    8       /* .wlanes: gap 8px */
#define WGD_SE_GAP      16      /* .wlanes .gap: height 8px, with its gap: 16 more between SE0's and SE1's lanes */
#define WGD_SA_W        128     /* .wlane .sa: width 128px */
#define WGD_ITEM_GAP    16      /* .wlane: gap 16px */
#define WGD_SLOT_W      72      /* .wsl: 72 x 36, border-radius 10px, inset 2px ring */
#define WGD_SLOT_H      36
#define WGD_SLOT_GAP    8       /* .wslots: gap 8px */
#define WGD_RING        2
#define WGD_CHIP        24      /* .wsl .chip: 24 x 24, left 50% - 26px and 50% + 2px, top 50% - 12px */
#define WGD_CHG_W       24      /* .wsl.chg::after: 24 x 4, bottom -10px, centred */
#define WGD_CHG_H       4
#define WGD_CHG_DY      10
#define WGD_STRIKE_L    74      /* .wsl.fail::before: 74 x 3, rotate(-26deg) */
#define WGD_STRIKE_T    3
#define WGD_STRIKE_DEG  26.0
#define WGD_KEY_PAD_TOP 12      /* .wkey: padding 12px 28px 4px, gap 22px; span gap 10px */
#define WGD_KEY_PAD_BOT 4
#define WGD_KEY_ROWS    24      /* .srows .wkey: margin-bottom 24px (DESIGN.md's gutter, the author 2026-12-15): the
                                 * focused row's ring 26 px under the key's line, 29 under its drawn marks
                                 * (wgp_screen_test check 13); the tallest state still ends at 942, above the hints */
#define WGD_KEY_GAP     22
#define WGD_KEY_MGAP    10
#define WGD_KEY_W       32      /* .wkey .wsl: 32 x 18, border-radius 6px; chips 13 px at 50% - 14 / 50% + 1 */
#define WGD_KEY_H       18
#define WGD_KEY_CHIP    13
#define WGD_KEY_STRIKE  34      /* .wkey .wsl.fail::before: 34 x 2 */
#define WGD_KEY_CHG_B   7       /* .wkey .wsl.chg::after: bottom 7px */
#define WGD_BAL_W       472     /* .dg: 472 wide, viewBox 0 0 472 88: per SE a box 470 x 40 at y 48 k + 1 (stroke 2) */
#define WGD_BAL_H       88
#define WGD_BAL_STEP    48
#define WGD_BAL_TEXT    31      /* the texts' baseline in the box (y + 31): "SE<k>" at x 20, the CUs right at 452 */
#define WGD_BAL_TRACK_X 84      /* the track: x 84, y + 15, 300 x 12, rx 6; a CU is 15 px (0..20 on 300) */
#define WGD_BAL_TRACK_W 300
#define WGD_BAL_TRACK_Y 15
#define WGD_BAL_TRACK_H 12
#define WGD_BAL_TICK_Y  9       /* the other SE's tick: 2 x 24 at its value - 1, y + 9 */
#define WGD_BAL_TICK_H  24
#define WGD_WBAL_GAP    12      /* .wbal: margin-top 12px; its icon 24 px and gap 10px before the text */
#define WGD_WBAL_TEXT_X 34
#define WGD_SAY_GAP     16      /* .wgsay: margin-top 16px, a column, gap 8px */
#define WGD_SAY_ROW_GAP 8
#define WGD_PKEY_GAP    20      /* the Advanced row's panel: the key margin-top 20px, wrapping, gap 14px 28px */
#define WGD_PKEY_RGAP   14
#define WGD_PKEY_CGAP   28
#define WGD_Q_LINES     3

/* The map's places in the rows' column (design px). */
struct wgd_lay {
	int head_top, line_top, lane_y[WGS_SAS], key_top, next_y;
	unsigned nrow, nq;
	struct wgs_row row[WGS_NROWS];
	int row_y[WGS_NROWS];
	char ql[WGD_Q_LINES][200];
	const char *ans[2];
	int q_top, ans_y[2];
};
static inline int wgd_slot_x(unsigned w)
{
	return SET_ROWS_X + SET_ROW_PAD_X + WGD_SA_W + WGD_ITEM_GAP + (int)w * (WGD_SLOT_W + WGD_SLOT_GAP);
}
static inline void wgd_layout(const struct ui_font *f, unsigned h, const struct wgp_view *v, bool can_power,
                              struct wgd_lay *o)
{
	const int row_h = set_pos().row_h;
	memset(o, 0, sizeof *o);
	o->head_top = SET_ROWS_Y + WGD_HEAD_PAD;
	o->line_top = o->head_top + (int)ui_styles[UI_TITLE].line;
	int y = o->line_top + (int)ui_styles[UI_LABEL].line + SET_GAP + WGD_LANES_PAD;
	for (unsigned sa = 0; sa < WGS_SAS; sa++) {
		if (sa == 2 && !(v->ctl & WGS_CTL_NO_SE_GAP))
			y += WGD_SE_GAP;
		o->lane_y[sa] = y;
		y += WGD_LANE_H + WGD_LANE_GAP;
	}
	y -= WGD_LANE_GAP;
	if (wgs_known(v)) {
		o->key_top = y + SET_GAP + WGD_KEY_PAD_TOP;
		y = o->key_top + (int)ui_styles[UI_LABEL].line + WGD_KEY_PAD_BOT +
		    ((v->ctl & WGS_CTL_NO_ROW_GAP) ? 0 : WGD_KEY_ROWS);
	}
	o->next_y = y + SET_GAP;
	o->nrow = wgs_rows(v, can_power, o->row);
	for (unsigned i = 0; i < o->nrow; i++)
		o->row_y[i] = o->next_y + (int)i * (row_h + SET_GAP);
	if (v->ask) {
		char q[200];
		wgs_question(v, q, sizeof q, o->ans);
		o->nq = notice_wrap(f, UI_TITLE, q, (int)((long)(SET_ROW_W - 2 * SET_ROW_PAD_X) * (long)h / 1080), o->ql,
		                    WGD_Q_LINES);
		o->q_top = o->next_y + SET_SQ_PAD_TOP;
		for (unsigned k = 0; k < 2; k++)
			o->ans_y[k] = o->q_top + (int)o->nq * (int)ui_styles[UI_TITLE].line + SET_SQ_PAD_BOT + SET_GAP +
			              (int)k * (row_h + SET_GAP);
	}
}

/* c's alpha times pct % (the prototype's color-mix(in srgb, c pct%, transparent)), to the nearest k / 2048. */
static inline void wgd_mix(const float c[4], unsigned pct, float o[4])
{
	memcpy(o, c, sizeof(float) * 4);
	o[3] = (float)(((unsigned)(c[3] * 2048.0f + 0.5f) * pct + 50u) / 100u) / 2048.0f;
}

/* An image quad sampling tw x th texels (scaled, nearest; launcher/ui.h). */
static inline void wgd_img(struct ui_list *l, int x, int y, int w, int h, unsigned u, unsigned v, unsigned tw,
                           unsigned th, const float c[4])
{
	const unsigned n = l->n;
	ui_image_quad(l, x, y, w, h, u, v, c);
	if (l->n > n) {
		l->q[n].tw = tw;
		l->q[n].th = th;
	}
}

/* A rounded box's outline sw px thick, corners r px: the focused row's ring's quarters (PS_SROW_RING) scaled to r. */
static inline void wgd_ring(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int x, int y, int w,
                            int hh, int r, int sw, const float c[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	tx += ps_x(PS_SROW_RING, g->lines);
	ty += ps_y(PS_SROW_RING, g->lines);
	const unsigned side = ps_h_px(PS_SROW_RING, g->lines), rs = side / 2, e = side - rs;
	wgd_img(&L->img, x, y, r, r, tx, ty, rs, rs, c);
	wgd_img(&L->img, x + w - r, y, r, r, tx + e, ty, rs, rs, c);
	wgd_img(&L->img, x, y + hh - r, r, r, tx, ty + e, rs, rs, c);
	wgd_img(&L->img, x + w - r, y + hh - r, r, r, tx + e, ty + e, rs, rs, c);
	ui_rect(&L->under, f, x + r, y, w - 2 * r, sw, c);
	ui_rect(&L->under, f, x + r, y + hh - sw, w - 2 * r, sw, c);
	ui_rect(&L->under, f, x, y + r, sw, hh - 2 * r, c);
	ui_rect(&L->under, f, x + w - sw, y + r, sw, hh - 2 * r, c);
}

/* A rectangle of the chip's 24-unit grid [u0, u1) x [v0, v1) for a chip size px wide at (x, y) px. */
static inline void wgd_chip_rect(struct ui_list *l, const struct ui_font *f, int x, int y, int size, double u0,
                                 double v0, double u1, double v1, const float c[4])
{
	const int x0 = x + (int)lround(u0 * size / 24.0), x1 = x + (int)lround(u1 * size / 24.0),
	          y0 = y + (int)lround(v0 * size / 24.0), y1 = y + (int)lround(v1 * size / 24.0);
	ui_rect(l, f, x0, y0, x1 > x0 ? x1 - x0 : 1, y1 > y0 ? y1 - y0 : 1, c);
}
/* The chip glyph (home.html .wsl .chip's two masks, viewBox 0 0 24 24): solid, the body (6, 6)-(18, 18); else its
 * outline, 1.5 units; three pins a side, 1.5 x 3.5. Drawn in the over list (above the slot's corners). */
static inline void wgd_chip(struct layers *L, const struct ui_font *f, int x, int y, int size, bool solid,
                            const float c[4])
{
	struct ui_list *l = &L->over;
	if (solid)
		wgd_chip_rect(l, f, x, y, size, 6, 6, 18, 18, c);
	else {
		wgd_chip_rect(l, f, x, y, size, 6, 6, 18, 7.5, c);
		wgd_chip_rect(l, f, x, y, size, 6, 16.5, 18, 18, c);
		wgd_chip_rect(l, f, x, y, size, 6, 7.5, 7.5, 16.5, c);
		wgd_chip_rect(l, f, x, y, size, 16.5, 7.5, 18, 16.5, c);
	}
	static const double pin[3] = { 8.25, 11.25, 14.25 };
	for (unsigned k = 0; k < 3; k++) {
		wgd_chip_rect(l, f, x, y, size, pin[k], 1.5, pin[k] + 1.5, 5, c);
		wgd_chip_rect(l, f, x, y, size, pin[k], 19, pin[k] + 1.5, 22.5, c);
		wgd_chip_rect(l, f, x, y, size, 1.5, pin[k], 5, pin[k] + 1.5, c);
		wgd_chip_rect(l, f, x, y, size, 19, pin[k], 22.5, pin[k] + 1.5, c);
	}
}

/* The strike: a line len px long, t px thick, through (cx, cy) px rising at WGD_STRIKE_DEG to the right, as 2 px
 * columns (the over list). */
static inline void wgd_strike(struct layers *L, const struct ui_font *f, double cx, double cy, double len, double t,
                              const float c[4])
{
	const double a = WGD_STRIKE_DEG * 3.14159265358979323846 / 180.0, half = len / 2.0 * cos(a), k = tan(a),
	             th = t / cos(a);
	const int x0 = (int)lround(cx - half), x1 = (int)lround(cx + half);
	for (int x = x0; x < x1; x += 2) {
		const int cw = x + 2 <= x1 ? 2 : x1 - x;
		const double yc = cy - (x + cw / 2.0 - cx) * k;
		const int y0 = (int)lround(yc - th / 2.0), y1 = (int)lround(yc + th / 2.0);
		ui_rect(&L->over, f, x, y0, cw, y1 > y0 ? y1 - y0 : 1, c);
	}
}

/* The theme's colours for the map. */
struct wgd_col { float glass[4], line[4], ink[4], dim[4], focus[4], ground[4], empty[4]; };
static inline void wgd_colours(const struct ui_theme *th, struct wgd_col *c)
{
	ui_tok_rgba(th->glass, c->glass);
	ui_tok_rgba(th->line, c->line);
	ui_tok_rgba(th->ink, c->ink);
	ui_tok_rgba(th->dim, c->dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, c->focus);
	ui_tok_rgba(th->ground, c->ground);
	ui_tok_rgba(th->empty, c->empty);
}

/* One slot at design (x, y) (home.html .wsl and its classes). */
static inline void wgd_slot(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                            int x, int y, const struct wgs_slot *sl, const struct wgd_col *c, unsigned ctl)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int px = ox + S(x), py = S(y), pw = S(x + WGD_SLOT_W) - S(x), ph = S(y + WGD_SLOT_H) - py;
	const int r = S(PS_MENU_IT_D / 2), sw = S(WGD_RING) ? S(WGD_RING) : 1;
	float a[4], chip[4];
	const float *fill = NULL, *ring = NULL;
	if (sl->focus)
		fill = (ctl & WGS_CTL_FOCUS_INK) ? c->ink : c->focus;
	else if (sl->about) {
		wgd_mix(c->focus, 22, a);
		fill = a;
		ring = c->focus;
	} else if (!sl->known)
		fill = c->empty;
	else if (sl->on && sl->unchk) {
		wgd_mix(c->ink, 45, a);
		fill = a;
		ring = c->ink;
	} else if (sl->on)
		fill = c->ink;
	else
		ring = c->dim;
	if (fill)
		ps_nine(L, f, g, PS_MENU_IT, 0, px, py, pw, ph, fill);
	if (ring)
		wgd_ring(L, f, g, px, py, pw, ph, r, sw, ring);
	/* the chips: on a lit or focused slot in the ground's colour at 70 %, solid when on; an unchecked one ink; off
	 * the dim outline; not known faint (35 %) */
	if (sl->focus || (sl->known && sl->on && !sl->unchk && !sl->about))
		wgd_mix(c->ground, sl->known ? 70 : 35, chip);
	else if (sl->known && sl->on && sl->unchk && !sl->about)
		memcpy(chip, c->ink, sizeof chip);
	else if (sl->about && sl->on)
		wgd_mix(c->ground, 70, chip);
	else
		wgd_mix(c->dim, sl->known ? 100 : 35, chip);
	const bool solid = sl->known && sl->on;
	for (unsigned k = 0; k < 2; k++)
		wgd_chip(L, f, ox + S(x + WGD_SLOT_W / 2 - 26 + (int)k * 28), S(y + WGD_SLOT_H / 2 - 12), S(WGD_CHIP), solid,
		         chip);
	if (sl->fail && !(ctl & WGS_CTL_NO_STRIKE))
		wgd_strike(L, f, ox + S(x) + pw / 2.0, py + ph / 2.0, WGD_STRIKE_L * (double)h / 1080,
		           WGD_STRIKE_T * (double)h / 1080, sl->on || sl->focus ? c->ground : c->ink);
	if (sl->chg && !(ctl & WGS_CTL_NO_CHG_BAR)) {
		const int bx = x + (WGD_SLOT_W - WGD_CHG_W) / 2, by = y + WGD_SLOT_H + WGD_CHG_DY - WGD_CHG_H;
		ui_rect(&L->over, f, ox + S(bx), S(by), S(bx + WGD_CHG_W) - S(bx), S(by + WGD_CHG_H) - S(by),
		        sl->focus ? c->focus : c->ink);
	}
#undef S
}

/* A key mark at design (x, y) (home.html .wkey .wsl: 32 x 18, radius 6, 13 px chips). */
static inline void wgd_mark(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                            int x, int y, enum wgs_mark m, const struct wgd_col *c)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int px = ox + S(x), py = S(y), pw = S(x + WGD_KEY_W) - S(x), ph = S(y + WGD_KEY_H) - py;
	const int r = S(PS_DOT_D / 2), sw = S(WGD_RING) ? S(WGD_RING) : 1;
	float a[4], chip[4];
	if (m == WGS_MK_CHG) {
		const int bx = x + (WGD_KEY_W - WGD_CHG_W) / 2, by = y + WGD_KEY_H - WGD_KEY_CHG_B - WGD_CHG_H;
		ui_rect(&L->over, f, ox + S(bx), S(by), S(bx + WGD_CHG_W) - S(bx), S(by + WGD_CHG_H) - S(by), c->ink);
		return;
	}
	if (m == WGS_MK_ON) {
		ps_nine(L, f, g, PS_DOT, 0, px, py, pw, ph, c->ink);
		wgd_mix(c->ground, 70, chip);
	} else if (m == WGS_MK_UNCHK) {
		wgd_mix(c->ink, 45, a);
		ps_nine(L, f, g, PS_DOT, 0, px, py, pw, ph, a);
		wgd_ring(L, f, g, px, py, pw, ph, r, sw, c->ink);
		memcpy(chip, c->ink, sizeof chip);
	} else {
		wgd_ring(L, f, g, px, py, pw, ph, r, sw, c->dim);
		memcpy(chip, c->dim, sizeof chip);
	}
	const bool solid = m == WGS_MK_ON || m == WGS_MK_UNCHK;
	for (unsigned k = 0; k < 2; k++)
		wgd_chip(L, f, ox + S(x + WGD_KEY_W / 2 - 14 + (int)k * 15), (int)lround((y + WGD_KEY_H / 2.0 - 6.5) * h / 1080),
		         S(WGD_KEY_CHIP), solid, chip);
	if (m == WGS_MK_FAIL)
		wgd_strike(L, f, px + pw / 2.0, py + ph / 2.0, WGD_KEY_STRIKE * (double)h / 1080, 2.0 * h / 1080, c->ink);
#undef S
}

/* The key's items' width (mark, gap, word). */
static inline int wgd_key_item_w(const struct ui_font *f, enum wgs_mark m)
{
	return WGD_KEY_W + WGD_KEY_MGAP + ui_text_width(f, UI_LABEL, wgs_mark_word[m]);
}

/* The map in the rows' place: the header and its line, the lanes, the key, the rows or the question. focus: the
 * rows' zone has the focus. */
static inline void wgd_map(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                           const struct wgp_view *v, bool can_power, bool focus, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	struct wgd_col c;
	wgd_colours(th, &c);
	static struct wgd_lay l;
	wgd_layout(f, h, v, can_power, &l);
	const int lx = SET_ROWS_X + SET_ROW_PAD_X;
	char t[200];
	wgs_header(v, t, sizeof t);
	ui_text(&L->over, f, UI_TITLE, ox + S(lx), S(ui_baseline(f, UI_TITLE, l.head_top)), t, c.ink);
	wgs_line(v, t, sizeof t);
	char fit[200];
	fit_text(f, UI_LABEL, t, S(SET_ROW_W - 2 * SET_ROW_PAD_X), fit, sizeof fit);
	ui_text(&L->over, f, UI_LABEL, ox + S(lx), S(ui_baseline(f, UI_LABEL, l.line_top)), fit, c.dim);
	const bool prev = wgs_preview(v, can_power, focus);
	const wgpv_u8 *m = wgs_lanes_map(v, can_power, focus);
	float lane[4];
	wgd_mix(c.glass, prev ? 40 : SET_UNFOCUSED, lane);
	for (unsigned sa = 0; sa < WGS_SAS; sa++) {
		const int y = l.lane_y[sa];
		const bool cur = focus && v->z == WGS_GRID && !v->ask && v->sa == sa;
		ps_nine(L, f, g, PS_SROW, 0, ox + S(SET_ROWS_X), S(y), S(SET_ROWS_X + SET_ROW_W) - S(SET_ROWS_X),
		        S(y + WGD_LANE_H) - S(y), cur ? c.line : lane);
		const int base = S(ui_baseline(f, UI_BODY, ui_centre_top(UI_BODY, y, WGD_LANE_H)));
		ui_text(&L->over, f, UI_BODY, ox + S(lx), base, wgs_sa_name[sa], cur ? c.ink : c.dim);
		if (wgs_known(v)) {
			char cu[16];
			snprintf(cu, sizeof cu, "%u CUs", wgs_cus_of(m, sa, sa + 1));
			ui_text(&L->over, f, UI_BODY, ox + S(SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X) - ui_text_width(f, UI_BODY, cu),
			        base, cu, c.dim);
		}
		for (unsigned w = 0; w < WGPM_WGPS; w++) {
			const struct wgs_slot sl = wgs_slot(v, can_power, focus, sa, w);
			wgd_slot(L, f, g, h, ox, wgd_slot_x(w), y + (WGD_LANE_H - WGD_SLOT_H) / 2, &sl, &c, v->ctl);
		}
	}
	if (wgs_known(v)) {
		enum wgs_mark mk[4];
		const unsigned n = wgs_key(v, v->edit, wgs_changes(v) != 0, mk);
		int x = lx;
		const int base = S(ui_baseline(f, UI_LABEL, l.key_top));
		for (unsigned k = 0; k < n; k++) {
			wgd_mark(L, f, g, h, ox, x, ui_centre_top(UI_LABEL, l.key_top, (int)ui_styles[UI_LABEL].line) +
			         ((int)ui_styles[UI_LABEL].line - WGD_KEY_H) / 2, mk[k], &c);
			ui_text(&L->over, f, UI_LABEL, ox + S(x + WGD_KEY_W + WGD_KEY_MGAP), base, wgs_mark_word[mk[k]], c.dim);
			x += wgd_key_item_w(f, mk[k]) + WGD_KEY_GAP;
		}
	}
	if (v->ask) {
		for (unsigned k = 0; k < l.nq; k++)
			ui_text(&L->over, f, UI_TITLE, ox + S(lx),
			        S(ui_baseline(f, UI_TITLE, l.q_top + (int)k * (int)ui_styles[UI_TITLE].line)), l.ql[k], c.ink);
		for (unsigned j = 0; j < 2; j++) {
			const unsigned k = set_row_last(j, 2, v->ask_sel);
			const bool on = k == v->ask_sel;
			set_row_draw(L, f, g, h, ox, l.ans_y[k], on, on ? c.focus : c.glass, c.focus, l.ans[k], "",
			             on ? c.ground : c.ink, on ? c.ground : c.dim, false);
		}
		return;
	}
	float off[4];
	wgd_mix(c.glass, 55, off);      /* .srow.off: color-mix(glass 55%, transparent) */
	for (unsigned j = 0; j < l.nrow; j++) {
		const unsigned i = set_row_last(j, l.nrow, focus && v->z == WGS_ROWS ? v->r : l.nrow);
		const struct wgs_row *r = &l.row[i];
		const bool on = focus && v->z == WGS_ROWS && v->r == i && !r->off;
		set_row_draw(L, f, g, h, ox, l.row_y[i], on, on ? c.focus : r->off ? off : c.glass, c.focus, r->label, r->value,
		             on ? c.ground : r->off ? c.dim : c.ink, on ? c.ground : c.dim, false);
	}
#undef S
}

/* The panel's drawing from design y0 at the preview's text x (home.html .sprev .vis): the SEs' bars, the Uneven line,
 * the sentences, the key. */
static inline void wgd_panel_vis(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct wgp_view *v, const struct wgs_panel *p, int y0, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	struct wgd_col c;
	wgd_colours(th, &c);
	const int x0 = set_pos().text_x;
	int y = y0;
	bool drawn = false;
	if (p->bal) {
		const unsigned se[2] = { wgs_cus_of(p->bal_map, 0, 2), wgs_cus_of(p->bal_map, 2, 4) };
		const int per = WGD_BAL_TRACK_W / 20;  /* 0..20 CUs on the 300 px track */
		for (unsigned k = 0; k < 2; k++) {
			const int by = y + (int)k * WGD_BAL_STEP;
			const bool hi = p->bal_hi == (int)k;
			if (hi) {
				float a[4];
				wgd_mix(c.focus, 22, a);
				ps_nine(L, f, g, PS_MENU_IT, 0, ox + S(x0 + 1), S(by + 1), S(x0 + WGD_BAL_W - 1) - S(x0 + 1),
				        S(by + 41) - S(by + 1), a);
			}
			wgd_ring(L, f, g, ox + S(x0), S(by), S(x0 + WGD_BAL_W) - S(x0), S(by + 42) - S(by), S(PS_MENU_IT_D / 2),
			         S(WGD_RING) ? S(WGD_RING) : 1, hi ? c.focus : c.line);
			char t[16];
			snprintf(t, sizeof t, "SE%u", k);
			ui_text(&L->over, f, UI_LABEL, ox + S(x0 + 20), S(by + WGD_BAL_TEXT), t, hi ? c.ink : c.dim);
			const int tx = x0 + WGD_BAL_TRACK_X, ty = by + WGD_BAL_TRACK_Y;
			ps_nine(L, f, g, PS_DOT, 0, ox + S(tx), S(ty), S(tx + WGD_BAL_TRACK_W) - S(tx), S(ty + WGD_BAL_TRACK_H) - S(ty),
			        c.line);
			if (se[k])
				ps_nine(L, f, g, PS_DOT, 0, ox + S(tx), S(ty), S(tx + (int)se[k] * per) - S(tx),
				        S(ty + WGD_BAL_TRACK_H) - S(ty), c.ink);
			if (se[1 - k] != se[k])
				ui_rect(&L->under, f, ox + S(tx + (int)se[1 - k] * per - 1), S(by + WGD_BAL_TICK_Y), S(2) ? S(2) : 1,
				        S(WGD_BAL_TICK_H), c.dim);
			snprintf(t, sizeof t, "%u", se[k]);
			ui_text(&L->over, f, UI_LABEL, ox + S(x0 + 452) - ui_text_width(f, UI_LABEL, t), S(by + WGD_BAL_TEXT), t,
			        c.ink);
		}
		y += WGD_BAL_H;
		if (p->bal_warn && se[0] != se[1]) {
			char t[64];
			snprintf(t, sizeof t, "Uneven: SE%u is the slow half", se[0] < se[1] ? 0u : 1u);
			y += WGD_WBAL_GAP;
			ui_text(&L->over, f, UI_LABEL, ox + S(x0 + WGD_WBAL_TEXT_X), S(ui_baseline(f, UI_LABEL, y)), t, c.dim);
			y += (int)ui_styles[UI_LABEL].line;
		}
		drawn = true;
	}
	if (p->nsay) {
		/* .wgsay's 16 px collapse into .vis's 28 when it comes first */
		if (drawn)
			y += WGD_SAY_GAP;
		for (unsigned i = 0; i < p->nsay; i++) {
			char lines[SET_NOTE_LINES][200];
			const unsigned n = notice_wrap(f, UI_LABEL, p->say[i], S(WGD_BAL_W), lines, SET_NOTE_LINES);
			for (unsigned k = 0; k < n; k++)
				ui_text(&L->over, f, UI_LABEL, ox + S(x0),
				        S(ui_baseline(f, UI_LABEL, y + (int)k * (int)ui_styles[UI_LABEL].line)), lines[k], c.dim);
			y += (int)n * (int)ui_styles[UI_LABEL].line + (i + 1 < p->nsay ? WGD_SAY_ROW_GAP : 0);
		}
		drawn = true;
	}
	if (p->key) {
		enum wgs_mark mk[4];
		const unsigned n = wgs_key(v, v->s.shown, false, mk);
		y += drawn ? WGD_PKEY_GAP : 0;
		int x = x0;
		for (unsigned k = 0; k < n; k++) {
			const int iw = wgd_key_item_w(f, mk[k]);
			if (x > x0 && x + iw > x0 + WGD_BAL_W) {
				x = x0;
				y += (int)ui_styles[UI_LABEL].line + WGD_PKEY_RGAP;
			}
			wgd_mark(L, f, g, h, ox, x, y + ((int)ui_styles[UI_LABEL].line - WGD_KEY_H) / 2, mk[k], &c);
			ui_text(&L->over, f, UI_LABEL, ox + S(x + WGD_KEY_W + WGD_KEY_MGAP), S(ui_baseline(f, UI_LABEL, y)),
			        wgs_mark_word[mk[k]], c.dim);
			x += iw + WGD_PKEY_CGAP;
		}
	}
#undef S
}

#endif /* ARIEL_LAUNCHER_WGP_DRAW_H */
