/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Debug Settings > Game > Package Installer, and Settings > Storage > Installation Location: the drawing (the words
 * and the rules: launcher/pkg_screen.h; the look the author approved on 2026-12-29). Included by launcher/home.h before settings_scene: it
 * draws with home.h's rows, bars, wraps and hints. Checked by shell/pkg_draw_test.
 *
 *   view      pkd_view_make: what is on the screen, from the state alone. The drawing, the pictures and pkd_sig all start from it
 *   sig       pkd_sig: a number that changes when what is drawn does, whatever else changed in the list or the queue. Of the moving
 *             segment only that there is one: its time is the state's pkg_ms, which stands while there is none
 *   pictures  pkd_pics_turn puts the pictures of the rows in view and of the panel into the atlas's cells (launcher/pkg_shapes.h), from the
 *             list's memory: it reads no file and waits for nothing. A turn scales the panel's picture alone, or PKD_PICS_TURN rows' at most;
 *             a row's comes once and stays while it is in view. Until its own is there a row has the empty tile
 *   layers    the page's fills, pictures and texts are Settings' quads. Whole rows only, so the ring is never cut, the focused one drawn
 *             last; the one row that fades is clipped and masked alone, and so is a row that the options cover in part
 */
#ifndef ARIEL_LAUNCHER_PKG_DRAW_H
#define ARIEL_LAUNCHER_PKG_DRAW_H

#include "pkg_screen.h"

#define PKD_LABEL_Y     185     /* the left list's label: its line's top (design px) */
#define PKD_LIST_Y      244     /* the first entry, the first row */
#define PKD_APART       24      /* the Queue's entry, further from the sources */
#define PKD_ENTRIES     9u      /* entries above the hints; the others scroll */
#define PKD_HEAD_Y      182     /* the heading's line, and its status's */
#define PKD_NOTE_Y      184
#define PKD_WARN_Y      190
#define PKD_WARN_GAP    10
#define PKD_HEAD_GAP    24
#define PKD_ROW_H       96
#define PKD_PITCH       104
#define PKD_PIC_IN      12      /* a row's picture, from its left and top edges */
#define PKD_NAME_X      624
#define PKD_NAME_GAP    20      /* a cut name to the value */
#define PKD_BAR_Y       81      /* a row's bar, from its top */
#define PKD_LOCK_OUT    6       /* the padlock's disc past the picture's corner */
#define PKD_LOCK_OUT_B  12
#define PKD_POS_X       1258    /* the position bar */
#define PKD_POS_W       4
#define PKD_POS_H       616
#define PKD_LPOS_X      494     /* the left list's: between it and the rows, as far from it as the rows' is from them */
#define PKD_LPOS_H      700     /* nine entries and the Queue's distance */
#define PKD_PART_MIN    8       /* a row that the options leave less of than this is not drawn */
#define PKD_END         12u     /* characters of a file name's end that a cut leaves */
#define PKD_POS_MIN     32
#define PKD_MENU_GAP    12
#define PKD_MENU_IT_H   56
#define PKD_MENU_IT_X   20
#define PKD_MENU_IT_Y   8
#define PKD_LOC_H       104     /* Storage's row "Installation Location" and the gap under it */
#define PKD_EMPTY_GAP   12
#define PKD_DOT_GAP     12
#define PKD_PIC_GAP     20      /* the panel: under the picture; over and under the bar; between its paragraphs; over the foot's facts */
#define PKD_PBAR_OVER   24
#define PKD_PBAR_UNDER  12
#define PKD_PAR_GAP     16
#define PKD_RULE_GAP    17
#define PKD_FOOT        783     /* the panel's last line ends here */
#define PKD_FACT_H      40
#define PKD_HEADS       10
#define PKD_LINES       16

#define PKD_ROWS        (PKS_VIEW + 1)
#define PKD_PICS_TURN   2u      /* rows' pictures scaled in a turn */

/* The tests' controls (shell/pkg_draw_test), 0 in the launcher: each a rule left out */
enum {
	PKD_CTL_WIDE     = 1u << 0,     /* a name not cut */
	PKD_CTL_Q        = 1u << 1,     /* a cut question without its mark */
	PKD_CTL_FADE     = 1u << 2,     /* the seventh row whole */
	PKD_CTL_TALL     = 1u << 3,     /* the panel's text past its foot */
	PKD_CTL_UNDER    = 1u << 4,     /* the rows under the options drawn */
	PKD_CTL_RING     = 1u << 5,     /* the focused row drawn in its order: the next one over its ring */
	PKD_CTL_ALL_PICS = 1u << 6,     /* every picture scaled at once */
	PKD_CTL_SIG      = 1u << 7,     /* the signature of the whole list's state, drawn or not */
	PKD_CTL_LIST     = 1u << 8,     /* every entry, over the hints */
	PKD_CTL_LOW      = 1u << 9,     /* the options always under their row */
	PKD_CTL_STILL    = 1u << 10,    /* the segment's time goes on with none */
	PKD_CTL_NARROW   = 1u << 11,    /* the panel's text wrapped wider than its column */
	PKD_CTL_SMALL    = 1u << 12,    /* a row's value smaller than its name */
	PKD_CTL_SHIFT    = 1u << 13,    /* the rows 4 px lower */
	PKD_CTL_HOLE     = 1u << 14,    /* a row that the options cover in part not drawn */
	PKD_CTL_LPOS     = 1u << 15,    /* no position bar beside the left list and the choices */
	PKD_CTL_HALF     = 1u << 16,    /* the choices from their first, whatever the focus */
	PKD_CTL_END      = 1u << 17,    /* a file's name cut at its end */
	PKD_CTL_EMPTIED  = 1u << 18,    /* an empty library takes the focus out of Settings too */
};
static unsigned pkd_ctl;

/* ---- what is on the screen ---- */

struct pkd_view {
	bool own, loc, game, stor;      /* the installer; the location's page (own: opened from it); Game's page; Storage's row in view */
	bool rows, menu, ask, small;    /* the focus is in the rows; Options; a question; one with the panel's smaller picture */
	bool file;                      /* the question names a file: where it is cut, its end stays */
	unsigned ne, e0, at;
	struct pks_entry e[PKG_SOURCES + 1];
	struct pks_head head;
	unsigned n, top, nv, sel;       /* its rows, the first in view, how many are drawn, the focused one (all of them numbers in the list) */
	struct pks_row r[PKD_ROWS];
	struct pks_option o[PKS_OPTIONS];
	const char *answer[2];
	unsigned asel;
	bool empty;
	char ink[96], dim[96];
	unsigned nl, lsel, ltop;        /* the location's choices, the focused one, the first in view */
	struct pkl_row l[PKL_ROWS];
	char value[32];                 /* Storage's row */
	bool can;                       /* and whether confirm opens it */
	struct pks_panel p;
	const char *ok;
	bool opts;                      /* the hints */
	bool moves;                     /* a segment moves */
	uint64_t all;                   /* 0 (PKD_CTL_SIG) */
};

static inline void pkd_view_loc(const struct pkl_ui *u, const struct pks_in *in, struct pkd_view *v)
{
	const struct pkg_loc_view *const l = in->loc;
	v->loc = v->rows = true;
	v->nl = pkl_rows(l, v->l);
	v->lsel = u->sel < v->nl ? u->sel : 0;
	v->ltop = pkd_ctl & PKD_CTL_HALF ? 0 : pkl_top(v->lsel, v->nl);
	pkl_panel(u, l, in->q->n, &v->p);
	v->ok = pkl_hint(u, l);
}
/* false: none of these pages, and not Storage's row, is on the screen */
static inline bool pkd_view_make(const struct state *s, struct pkd_view *v)
{
	const struct pks_in *const in = s->pkg;
	memset(v, 0, sizeof *v);
	v->ok = "";
	if (!s->set || s->sec != SEC_SETTINGS || s->page)
		return false;
	if (s->pkg_game && s->zone == ZONE_CONTENT && s->srows && s->scat == s->set->dbg_cat && !s->pks.open) {
		v->game = v->rows = true;
		pks_put(v->head.text, sizeof v->head.text, PKS_GAME);
		pks_panel_new(&v->p);
		pks_put(v->p.head, sizeof v->p.head, PKS_LABEL);
		pks_par(&v->p, false, PKS_NOTE);
		v->ok = in ? "Open" : "";
		return true;
	}
	if (!in)
		return false;
	if (pkl_on(s)) {
		pks_put(v->head.text, sizeof v->head.text, PKS_LOCATION);
		pkd_view_loc(&s->pkl, in, v);
		return true;
	}
	if (!pkg_on(s)) {
		if (s->scat != s->set->store_cat || !s->set->loc_row || (s->slist && s->srows))
			return false;
		v->stor = true;
		v->can = pkl_storage(in->loc, v->value, sizeof v->value, &v->p);
		return true;
	}
	const struct pks_ui *const u = &s->pks;
	v->own = true;
	v->ne = pks_entries(in, v->e);
	while (v->at < v->ne && v->e[v->at].key != u->key)
		v->at++;
	v->e0 = v->ne > PKD_ENTRIES && v->at >= PKD_ENTRIES && v->at < v->ne ? v->at - PKD_ENTRIES + 1 : 0;
	pks_head(u, in, &v->head);
	if (u->place.open) {
		pkd_view_loc(&u->place, in, v);
		return true;
	}
	v->rows = u->rows;
	v->ok = pks_hint(u, in);
	v->opts = pks_hint_options(u);
	pks_panel(u, in, &v->p);
	v->moves = v->p.bar == PKS_BAR_MOVES;
	if (u->ask) {
		v->ask = true;
		v->file = u->ask == PKS_ASK_DELETE || pks_ask_deletion(u);
		v->small = u->ask == PKS_ASK_INSTALL;
		v->asel = u->ask_sel ? 1 : 0;
		v->answer[0] = pks_ask_row(u, 0);
		v->answer[1] = pks_ask_row(u, 1);
		return true;
	}
	v->n = pks_nrow(u, in);
	v->empty = pks_empty(u, in, v->ink, v->dim);
	v->sel = v->n && pks_sel(u) >= v->n ? v->n - 1 : pks_sel(u);
	v->top = pks_top(v->sel, v->n);
	for (unsigned i = v->top; i < v->n && v->nv < PKD_ROWS; i++) {
		struct pks_seen e;
		pks_see(u, in, i, &e);
		pks_row(in, &e, &v->r[v->nv]);
		v->moves |= v->r[v->nv++].bar == PKS_BAR_MOVES;
	}
	for (unsigned i = 0; pkd_ctl & PKD_CTL_SIG && i < in->v->nrow; i++)
		v->all = pks_mix_n(v->all, (uint64_t)in->v->row[i].icon << 8 | in->v->row[i].state);
	v->menu = u->menu && v->n && pks_options(u, in, v->o);
	if (v->menu)
		v->asel = u->menu_sel ? 1 : 0;
	return true;
}

/* ---- the pictures ---- */

struct pkd_pics { int row[PKX_ROWS], big, mid; };       /* each cell's picture (pkg_list_icon's number); -1: none */
static inline void pkd_pics_drop(struct pkd_pics *c)
{
	for (unsigned i = 0; i < PKX_ROWS; i++)
		c->row[i] = -1;
	c->big = c->mid = -1;
}
/* a picture's cell, a region of launcher/pkg_shapes.h; -1: it is not there */
static inline int pkd_cell(const struct pkd_pics *c, int icon, int size)
{
	if (!c || icon < 0)
		return -1;
	if (size)
		return size == PKX_BIG ? (c->big == icon ? PKX_CELL_BIG : -1) : c->mid == icon ? PKX_CELL_MID : -1;
	for (unsigned i = 0; i < PKX_ROWS; i++)
		if (c->row[i] == icon)
			return (int)(PKX_CELL + i);
	return -1;
}

struct pkd_lay {
	int pic, pic_y;                 /* the picture's side, 0: none (design px, as every place here) */
	unsigned nh, nl;
	int head_y, facts_y, bar_y, by_y;
	char head[PKD_HEADS + 1][200];
	char line[PKD_LINES + 1][200];
	int line_y[PKD_LINES];
	bool ink[PKD_LINES];
	int rule_y, fact_y[3];
};

/* s in max px, cut with "..." and then tail; one pass: a file's name has up to 765 bytes */
static inline void pkd_fit(const struct ui_font *f, unsigned sz, const char *s, int max, const char *tail, char *out, size_t n)
{
	const size_t len = strlen(s), tl = strlen(tail);
	if (ui_text_width(f, sz, s) <= max || pkd_ctl & PKD_CTL_WIDE) {
		pks_put(out, n, "%s", s);
		return;
	}
	const int room = max - ui_text_width(f, sz, "...") - ui_text_width(f, sz, tail);
	int w = 0;
	size_t k = 0;
	while (k < len - (tl < len ? tl : 0)) {
		const char *c = s + k;
		char one[8] = "";
		ui_utf8_next(&c);
		const size_t b = (size_t)(c - (s + k));
		memcpy(one, s + k, b < 7 ? b : 7);
		w += ui_text_width(f, sz, one);
		if (w > room || k + b + 4 + tl > n)
			break;
		k += b;
	}
	while (k && s[k - 1] == ' ')
		k--;
	snprintf(out, n, "%.*s...%s", (int)k, s, pkd_ctl & PKD_CTL_Q ? "" : tail);
}

/* a file name's last characters, for pkd_fit's tail: its extension is seen */
static inline const char *pkd_end(const char *s)
{
	const char *e = s + strlen(s);
	if (pkd_ctl & PKD_CTL_END)
		return "";
	for (unsigned i = 0; i < PKD_END && e > s; i++)
		do
			e--;
		while (e > s && ((unsigned char)*e & 0xc0) == 0x80);
	while (*e == ' ')
		e++;
	return e;
}

/* The panel's places for a picture of side pic and nh lines of heading; the end of what is over the foot */
static inline int pkd_lay_at(const struct ui_font *f, unsigned h, const struct pks_panel *p, int pic, unsigned nh, struct pkd_lay *o)
{
	const struct set_pos sp = set_pos();
	const int lh = (int)ui_styles[UI_LABEL].line, w = (int)((long)(sp.note_w + (pkd_ctl & PKD_CTL_NARROW ? 40 : 0)) * h / 1080);
	int y = sp.title_top;
	o->pic = pic;
	o->pic_y = y;
	y += pic ? pic + PKD_PIC_GAP : 0;
	o->head_y = y;
	o->nh = nh;
	y += (int)nh * (int)ui_styles[UI_TITLE].line;
	int gap = SET_NOTE_GAP;
	if (p->facts[0]) {
		o->facts_y = y + gap;
		y = o->facts_y + lh;
		gap = PKD_PAR_GAP;
	}
	if (p->bar != PKS_BAR_NONE) {
		o->bar_y = y + PKD_PBAR_OVER;
		o->by_y = o->bar_y + PS_BAR_D + PKD_PBAR_UNDER;
		y = o->by_y + lh;
		gap = PKD_PAR_GAP;
	}
	o->nl = 0;
	for (unsigned i = 0; i < p->npar && o->nl < PKD_LINES; i++) {
		y += gap;
		gap = PKD_PAR_GAP;
		const unsigned n = note_wrap(f, UI_LABEL, p->par[i].text, w, o->line + o->nl, PKD_LINES - o->nl);
		for (unsigned k = 0; k < n; k++, y += lh) {
			o->line_y[o->nl] = y;
			o->ink[o->nl++] = p->par[i].ink;
		}
	}
	return y;
}
/* The foot's facts hold their place. When the rest is too tall: the smaller picture, then a heading of three lines, then no picture,
 * then the text ends in "..." */
static inline void pkd_panel_lay(const struct ui_font *f, unsigned h, const struct pks_panel *p, bool small, struct pkd_lay *o)
{
	const struct set_pos sp = set_pos();
	const int lh = (int)ui_styles[UI_LABEL].line, w = (int)((long)sp.note_w * h / 1080);
	memset(o, 0, sizeof *o);
	for (unsigned i = 0; i < p->nfact; i++)
		o->fact_y[i] = PKD_FOOT - lh - (int)(p->nfact - 1 - i) * PKD_FACT_H;
	o->rule_y = p->nfact ? o->fact_y[0] - PKD_RULE_GAP : 0;
	const int foot = p->nfact ? o->rule_y - PKD_PAR_GAP : PKD_FOOT;
	const unsigned all = note_wrap(f, UI_TITLE, p->head, w, o->head, PKD_HEADS + 1);
	unsigned nh = all < PKD_HEADS ? all : PKD_HEADS;
	int pic = !p->pic ? 0 : small || p->bar != PKS_BAR_NONE || all > 2 ? PKX_MID : PKX_BIG;
	while (pkd_lay_at(f, h, p, pic, nh, o) > foot && !(pkd_ctl & PKD_CTL_TALL)) {
		if (pic == PKX_BIG)
			pic = PKX_MID;
		else if (nh > 3)
			nh--;
		else if (pic)
			pic = 0;
		else {
			while (o->nl > 1 && o->line_y[o->nl - 1] + lh > foot)
				o->nl--;
			char t[400];
			snprintf(t, sizeof t, "%s....", o->line[o->nl - 1]);     /* longer than the line by its own mark: always cut */
			t[strlen(t) - 1] = 0;
			if (ui_text_width(f, UI_LABEL, t) > w)
				pkd_fit(f, UI_LABEL, t, w, "", o->line[o->nl - 1], sizeof o->line[0]);
			else
				snprintf(o->line[o->nl - 1], sizeof o->line[0], "%.199s", t);
			break;
		}
	}
	if (nh < all) {
		char t[408];
		snprintf(t, sizeof t, "%s %s", o->head[nh - 1], o->head[nh]);
		pkd_fit(f, UI_TITLE, t, w, p->file ? pkd_end(p->head) : "", o->head[nh - 1], sizeof o->head[0]);
	}
}

/* One picture into its cell of the atlas's CPU copy: src is side^2 pixels, RGBA8 */
static inline void pkd_pic_put(uint8_t *atlas, unsigned aw, const struct lib_geom *g, unsigned cell, const uint8_t *src, unsigned side)
{
	static uint8_t t[4 * 400 * 400];        /* PKX_BIG on a screen of 2160 lines */
	const unsigned px = pkx_px(cell, g->lines), r = (cell >= PKX_CELL ? PKX_PIC_R : PKX_BIG_R) * g->lines / 1080;
	unsigned x, y, cx, cy;
	if (px > 400)
		return;
	lib_pkg_xy(g, &x, &y);
	pkx_xy(cell, g->lines, &cx, &cy);
	png_cover(src, side, side, t, px, px, 50, 50);
	lib_cut(t, px, px, r);
	for (unsigned l = 0; l < px; l++)
		memcpy(atlas + ((size_t)(y + cy + l) * aw + x + cx) * 4, t + (size_t)l * px * 4, (size_t)px * 4);
}
/* A turn of the pictures. cell[]: the cells written, for the owner to hand to the GPU; their number is the answer. more: some are still to
 * come. icon: pkg_list_icon's answer for a number, from memory, or NULL */
static inline unsigned pkd_pics_turn(struct pkd_pics *c, const struct pkd_view *v, const struct ui_font *f, const struct lib_geom *g,
                                     uint8_t *atlas, unsigned aw, const uint8_t *(*icon)(const void *, int), const void *ctx, unsigned side,
                                     unsigned cell[PKX_ROWS + 1], bool *more)
{
	unsigned n = 0, rows = 0;
	*more = false;
	if (v->own && v->p.pic && v->p.icon >= 0) {
		static struct pkd_lay o;
		pkd_panel_lay(f, g->lines, &v->p, v->small, &o);
		const uint8_t *const px = o.pic && pkd_cell(c, v->p.icon, o.pic) < 0 ? icon(ctx, v->p.icon) : NULL;
		if (px) {
			*(o.pic == PKX_BIG ? &c->big : &c->mid) = v->p.icon;
			cell[n++] = o.pic == PKX_BIG ? PKX_CELL_BIG : PKX_CELL_MID;
			pkd_pic_put(atlas, aw, g, cell[0], px, side);
		}
	}
	for (unsigned i = 0; i < v->nv; i++) {
		const uint8_t *const px = v->r[i].icon >= 0 && !v->r[i].faint && pkd_cell(c, v->r[i].icon, 0) < 0 ? icon(ctx, v->r[i].icon) : NULL;
		unsigned k = 0;
		if (!px)
			continue;
		if ((rows == PKD_PICS_TURN || n > rows) && !(pkd_ctl & PKD_CTL_ALL_PICS)) {     /* n > rows: the panel's was this turn's */
			*more = true;
			break;
		}
		for (; k < PKX_ROWS; k++) {     /* a cell whose picture is not in view: there is one more than rows */
			bool used = false;
			for (unsigned j = 0; j < v->nv; j++)
				used |= c->row[k] >= 0 && v->r[j].icon == c->row[k];
			if (!used)
				break;
		}
		if (k == PKX_ROWS)
			break;
		c->row[k] = v->r[i].icon;
		pkd_pic_put(atlas, aw, g, PKX_CELL + k, px, side);
		cell[n++] = PKX_CELL + k;
		rows++;
	}
	return n;
}

/* ---- the signature ---- */

static inline uint64_t pkd_mix_s(uint64_t h, const char *s) { return pks_mix(h, s, strlen(s) + 1); }
static inline uint64_t pkd_mix_panel(uint64_t h, const struct pks_panel *p, const struct pkd_pics *c)
{
	h = pks_mix_n(h, (uint64_t)(p->icon + 1) << 2 | (p->pic ? 2u : 0) | (p->locked ? 1u : 0));
	h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, p->head), p->facts), (uint64_t)(p->bar + 2));
	h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, p->by), p->pc), p->npar | p->nfact << 8);
	for (unsigned i = 0; i < p->npar; i++)
		h = pks_mix_n(pkd_mix_s(h, p->par[i].text), p->par[i].ink);
	for (unsigned i = 0; i < p->nfact; i++)
		h = pkd_mix_s(pkd_mix_s(h, p->fact[i][0]), p->fact[i][1]);
	return pks_mix_n(h, (pkd_cell(c, p->icon, PKX_BIG) >= 0 ? 1u : 0) | (pkd_cell(c, p->icon, PKX_MID) >= 0 ? 2u : 0));
}
static inline uint64_t pkd_sig(const struct pkd_view *v, const struct pkd_pics *c)
{
	uint64_t h = pks_mix_n(PKS_FNV, (v->own ? 1u : 0) | (v->loc ? 2u : 0) | (v->game ? 4u : 0) | (v->stor ? 8u : 0) | (v->rows ? 16u : 0) |
	                       (v->menu ? 32u : 0) | (v->ask ? 64u : 0) | (v->small ? 128u : 0) | (v->empty ? 256u : 0) | (v->can ? 512u : 0) |
	                       (v->opts ? 1024u : 0));
	for (unsigned i = 0; i < v->ne; i++)
		h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, v->e[i].name), v->e[i].count), v->e[i].apart);
	h = pks_mix_n(h, (uint64_t)v->at << 32 | v->e0);
	h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, v->head.text), v->head.note), v->head.warn);
	h = pks_mix_n(pks_mix_n(h, (uint64_t)v->n << 32 | v->top), (uint64_t)(v->rows ? v->sel + 1 : 0) << 32 | v->asel);
	for (unsigned i = 0; i < v->nv; i++) {
		const struct pks_row *const r = &v->r[i];
		h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, r->name), r->value), (r->dim ? 1u : 0) | (r->faint ? 2u : 0) | (r->locked ? 4u : 0));
		h = pks_mix_n(pks_mix_n(h, (uint64_t)(r->bar + 2)), (uint64_t)(r->icon + 1) << 32 | (uint64_t)(pkd_cell(c, r->icon, 0) + 1));
	}
	for (unsigned i = 0; v->menu && i < PKS_OPTIONS; i++)
		h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, v->o[i].label), v->o[i].value), v->o[i].off);
	for (unsigned i = 0; v->ask && i < 2; i++)
		h = pkd_mix_s(h, v->answer[i]);
	for (unsigned i = 0; i < v->nl; i++)
		h = pks_mix_n(pkd_mix_s(pkd_mix_s(h, v->l[i].name), v->l[i].value), (v->l[i].off ? 1u : 0) | (v->l[i].now ? 2u : 0));
	h = pks_mix_n(h, (uint64_t)v->ltop << 32 | v->lsel);
	h = pkd_mix_s(pkd_mix_s(pkd_mix_s(pkd_mix_s(h, v->ink), v->dim), v->value), v->ok);
	return pkd_mix_panel(v->all ? pks_mix_n(h, v->all) : h, &v->p, c);
}

/* The segment's time: it goes on only while there is one */
static inline unsigned pkd_ms(struct copy_sweep *c, bool moves, uint64_t now)
{
	if (moves || pkd_ctl & PKD_CTL_STILL)
		c->run += c->last ? now - c->last : 0;
	else
		c->run = 0;
	c->last = now;
	return (unsigned)(c->run / 1000000ull % LAUNCH_SWEEP_MS);
}

/* ---- the drawing ---- */

static inline void toast_fill(const struct ui_theme *th, float o[4]);    /* home.h */

struct pkd_ink { float glass[4], line[4], ink[4], dim[4], focus[4], ground[4], empty[4], menu[4], rest[4], off[4]; };
static inline void pkd_part(float out[4], const float c[4], unsigned pc)        /* as settings_scene's 70 and 55 % */
{
	memcpy(out, c, 4 * sizeof *out);
	out[3] = (float)(((unsigned)(c[3] * 2048.0f + 0.5f) * pc + 50u) / 100u) / 2048.0f;
}
/* unfocused: the left list has the focus */
static inline void pkd_inks(struct pkd_ink *k, const struct ui_theme *th, bool unfocused)
{
	ui_tok_rgba(th->glass, k->glass);
	ui_tok_rgba(th->line, k->line);
	ui_tok_rgba(th->ink, k->ink);
	ui_tok_rgba(th->dim, k->dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, k->focus);
	ui_tok_rgba(th->ground, k->ground);
	ui_tok_rgba(th->empty, k->empty);
	toast_fill(th, k->menu);         /* opaque: glass-strong over the ground */
	pkd_part(k->rest, k->glass, unfocused ? SET_UNFOCUSED : 100);
	pkd_part(k->off, k->glass, unfocused ? SET_UNFOCUSED : 55);
}
static inline void pkd_shape(struct layers *L, const struct lib_geom *g, unsigned k, int x, int y, const float c[4])
{
	unsigned tx, ty, kx, ky;
	const int px = (int)pkx_px(k, g->lines);
	lib_pkg_xy(g, &tx, &ty);
	pkx_xy(k, g->lines, &kx, &ky);
	ui_image_quad(&L->img, x, y, px, px, tx + kx, ty + ky, c);
}
/* A package's picture: size 0 a row's, else the panel's. alpha: a dim row's */
static inline void pkd_pic_draw(struct layers *L, const struct lib_geom *g, const struct pkd_pics *c, unsigned h, int x, int y, int size, int icon,
                                bool box, bool locked, float alpha, const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int cell = pkd_cell(c, icon, size), side = size ? size : PKX_PIC, bd = size ? 96 : 44;
	const float white[4] = { 1, 1, 1, alpha };
	const float dim[4] = { k->dim[0], k->dim[1], k->dim[2], k->dim[3] * alpha };
	if (cell < 0 || alpha < 1)
		pkd_shape(L, g, !size ? PKX_TILE : size == PKX_BIG ? PKX_TILE_BIG : PKX_TILE_MID, x, y, k->empty);
	if (cell >= 0)
		pkd_shape(L, g, (unsigned)cell, x, y, white);
	else if (box)
		pkd_shape(L, g, size ? PKX_BOX_BIG : PKX_BOX, x + S((side - bd) / 2), y + S((side - bd) / 2), dim);
	if (locked) {
		const int out = size ? PKD_LOCK_OUT_B : PKD_LOCK_OUT, d = size ? 56 : 32, ld = size ? 34 : 20;
		const int lx = x + S(side + out - d), ly = y + S(side + out - d);
		pkd_shape(L, g, size ? PKX_DISC_BIG : PKX_DISC, lx, ly, k->ground);
		pkd_shape(L, g, size ? PKX_LOCK_BIG : PKX_LOCK, lx + S((d - ld) / 2), ly + S((d - ld) / 2), k->ink);
	}
#undef S
}

/* A bar's part a to b px of [l, r), its own ends round; one too short for them takes the bar's shape */
static inline void pkd_fill(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned kl, int l, int r, int y0, int hh, int a, int b,
                            const float c[4])
{
	if (b - a >= 2 * (int)ps_w_px(kl, g->lines))
		ps_pill(L, f, g, kl, l + a, l + b, y0, y0 + hh, 0, c);
	else if (b > a)
		set_bar_part_k(L, f, g, kl, l, r, y0, hh, l + a, l + b, c);
}

/* Package row r at design y. on: the focus; held: its options are open */
static inline void pkd_row_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_pics *c,
                                const struct pks_row *r, int y, bool on, bool held, unsigned ms, const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int x0 = ox + S(SET_ROWS_X), y0 = S(y), w = S(SET_ROWS_X + SET_ROW_W) - S(SET_ROWS_X), hh = S(y + PKD_ROW_H) - y0;
	const float *const fill = on ? k->focus : held ? k->line : r->dim ? k->off : k->rest;
	const float *const nc = on ? k->ground : r->dim || r->faint ? k->dim : k->ink, *const vc = on ? k->ground : held ? k->ink : k->dim;
	ps_nine(L, f, g, PS_SROW, 0, x0, y0, w, hh, fill);
	if (on) {
		const int o = SET_RING_OFF + PS_SROW_RING_W, rx = ox + S(SET_ROWS_X - o), ry = S(y - o);
		ps_nine(L, f, g, PS_SROW_RING, S(y - o + PS_SROW_RING_W) - ry, rx, ry, ox + S(SET_ROWS_X + SET_ROW_W + o) - rx, S(y + PKD_ROW_H + o) - ry,
		        k->focus);
	}
	pkd_pic_draw(L, g, c, h, ox + S(SET_ROWS_X + PKD_PIC_IN), S(y + PKD_PIC_IN), 0, r->icon, !r->faint && r->icon < 0, r->locked,
	             r->dim && !on ? 0.5f : 1.0f, k);
	const int base = S(ui_baseline(f, UI_BODY, y + (PKD_ROW_H - (int)ui_styles[UI_BODY].line) / 2));
	const int right = ox + S(SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X), left = ox + S(PKD_NAME_X), vw = ui_text_width(f, UI_BODY, r->value);
	char name[PKG_FILE + 4];
	pkd_fit(f, UI_BODY, r->name, right - left - (vw ? vw + S(PKD_NAME_GAP) : 0), "", name, sizeof name);
	ui_text(&L->over, f, UI_BODY, left, base, name, nc);
	ui_text(&L->over, f, pkd_ctl & PKD_CTL_SMALL ? UI_LABEL : UI_BODY, right - vw, base, r->value, vc);
	if (r->bar == PKS_BAR_NONE)
		return;
	const int by = S(y + PKD_BAR_Y), bh = S(y + PKD_BAR_Y + PS_FBAR_D) - by;
	int a = 0, b = r->bar < 0 ? 0 : (int)((long)(right - left) * r->bar / 1000);
	float track[4];
	pkd_part(track, k->ground, 25);
	if (r->bar == PKS_BAR_MOVES)
		copy_sweep_seg(right - left, ms, &a, &b);
	set_bar_part_k(L, f, g, PS_FBAR_L, left, right, by, bh, left, right, on ? track : k->line);
	pkd_fill(L, f, g, PS_FBAR_L, left, right, by, bh, a, b, on ? k->ground : k->ink);
#undef S
}

/* Options, under its row, or over it when the menu would reach the hints */
static inline int pkd_menu_h(void) { return 2 * (PS_EDGE_W + POPT_MENU_PAD) + PKS_OPTIONS * PKD_MENU_IT_H; }
static inline bool pkd_menu_up(const struct pkd_view *v)
{
	return PKD_LIST_Y + (int)(v->sel - v->top) * PKD_PITCH + PKD_ROW_H + PKD_MENU_GAP + pkd_menu_h() > SET_BOX_Y + SET_BOX_H && !(pkd_ctl & PKD_CTL_LOW);
}
static inline int pkd_menu_y(const struct pkd_view *v)
{
	const int ry = PKD_LIST_Y + (int)(v->sel - v->top) * PKD_PITCH;
	return pkd_menu_up(v) ? ry - PKD_MENU_GAP - pkd_menu_h() : ry + PKD_ROW_H + PKD_MENU_GAP;
}
static inline void pkd_menu_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                                 const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int y = pkd_menu_y(v);
	const int x0 = ox + S(SET_ROWS_X), y0 = S(y), w = S(SET_ROWS_X + SET_ROW_W) - S(SET_ROWS_X), hh = S(y + pkd_menu_h()) - y0;
	const int in = PS_EDGE_W + POPT_MENU_PAD;
	ps_nine(L, f, g, PS_MENU, 0, x0, y0, w, hh, k->menu);
	ps_nine(L, f, g, PS_MENU_EDGE, S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, x0, y0, w, hh, k->line);
	for (unsigned i = 0; i < PKS_OPTIONS; i++) {
		const struct pks_option *const o = &v->o[i];
		const int iy = y + in + (int)i * PKD_MENU_IT_H, ix = ox + S(SET_ROWS_X + in);
		const bool on = i == v->asel;
		if (on)
			ps_nine(L, f, g, PS_MENU_IT, 0, ix, S(iy), ox + S(SET_ROWS_X + SET_ROW_W - in) - ix, S(iy + PKD_MENU_IT_H) - S(iy), k->focus);
		const float *const tc = on ? k->ground : o->off ? k->dim : k->ink, *const vc = on ? k->ground : k->dim;
		const int base = S(ui_baseline(f, UI_BODY, iy + PKD_MENU_IT_Y)), right = SET_ROWS_X + SET_ROW_W - in - PKD_MENU_IT_X;
		ui_text(&L->over, f, UI_BODY, ox + S(SET_ROWS_X + in + PKD_MENU_IT_X), base, o->label, tc);
		if (i)
			ui_text(&L->over, f, UI_BODY, ox + S(right) - ui_text_width(f, UI_BODY, o->value), base, o->value, vc);
		else
			ps_draw(L, g, PS_CHEV_R, ox + S(right - PS_CHEV_R_PX), S(iy + (PKD_MENU_IT_H - PS_CHEV_R_PX) / 2), vc);
	}
#undef S
}

static inline void pkd_panel_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_pics *c,
                                  const struct pks_panel *p, bool small, unsigned ms, const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	static struct pkd_lay o;
	const struct set_pos sp = set_pos();
	const int x = ox + S(SET_PREV_X), y = S(SET_PREV_Y), w = S(SET_PREV_X + SET_PREV_W) - S(SET_PREV_X), hh = S(SET_PREV_Y + SET_PREV_H) - y;
	const int l = ox + S(sp.text_x), r = ox + S(sp.text_x + sp.note_w);
	ps_nine(L, f, g, PS_SHEET, 0, x, y, w, hh, k->glass);
	ps_nine(L, f, g, PS_SHEET_EDGE, S(SET_PREV_BORDER) ? S(SET_PREV_BORDER) : 1, x, y, w, hh, k->line);
	pkd_panel_lay(f, h, p, small, &o);
	if (o.pic)
		pkd_pic_draw(L, g, c, h, l, S(o.pic_y), o.pic, p->icon, p->icon < 0, p->locked, 1.0f, k);
	for (unsigned i = 0; i < o.nh; i++)
		ui_text(&L->over, f, UI_TITLE, l, S(ui_baseline(f, UI_TITLE, o.head_y + (int)i * (int)ui_styles[UI_TITLE].line)), o.head[i], k->ink);
	if (p->facts[0]) {
		char t[200];
		pkd_fit(f, UI_LABEL, p->facts, r - l, "", t, sizeof t);
		ui_text(&L->over, f, UI_LABEL, l, S(ui_baseline(f, UI_LABEL, o.facts_y)), t, k->dim);
	}
	if (p->bar != PKS_BAR_NONE) {
		const int y0 = S(o.bar_y), bh = S(o.bar_y + PS_BAR_D) - y0, base = S(ui_baseline(f, UI_LABEL, o.by_y));
		int a = 0, b = p->bar < 0 ? 0 : (int)((long)(r - l) * p->bar / 1000);
		if (p->bar == PKS_BAR_MOVES)
			copy_sweep_seg(r - l, ms, &a, &b);
		ps_pill(L, f, g, PS_BAR_L, l, r, y0, y0 + bh, 0, k->line);
		pkd_fill(L, f, g, PS_BAR_L, l, r, y0, bh, a, b, k->ink);
		ui_text(&L->over, f, UI_LABEL, l, base, p->by, k->ink);
		ui_text(&L->over, f, UI_LABEL, r - ui_text_width(f, UI_LABEL, p->pc), base, p->pc, k->dim);
	}
	for (unsigned i = 0; i < o.nl; i++)
		ui_text(&L->over, f, UI_LABEL, l, S(ui_baseline(f, UI_LABEL, o.line_y[i])), o.line[i], o.ink[i] ? k->ink : k->dim);
	if (p->nfact)
		ui_rect(&L->under, f, l, S(o.rule_y), r - l, S(o.rule_y + 1) - S(o.rule_y) ? S(o.rule_y + 1) - S(o.rule_y) : 1, k->line);
	for (unsigned i = 0; i < p->nfact; i++) {
		const int base = S(ui_baseline(f, UI_LABEL, o.fact_y[i]));
		ui_text(&L->over, f, UI_LABEL, l, base, p->fact[i][0], k->dim);
		ui_text(&L->over, f, UI_LABEL, r - ui_text_width(f, UI_LABEL, p->fact[i][1]), base, p->fact[i][1], k->ink);
	}
#undef S
}

/* The position bar at design (x0, y), `tall` high: the track, then where the `view` of n are that begin at `top`; round ends */
static inline void pkd_pos_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, int x0, int y, int tall,
                                unsigned top, unsigned view, unsigned n, const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int t = tall * (int)view / (int)n > PKD_POS_MIN ? tall * (int)view / (int)n : PKD_POS_MIN;
	const int ty = y + (int)((long)(tall - t) * top / (n - view));
	const int d = (int)pkx_px(PKX_POS, h), x = ox + S(x0), part[2][2] = { { y, y + tall }, { ty, ty + t } };
	unsigned tx, tz, kx, ky;
	lib_pkg_xy(g, &tx, &tz);
	pkx_xy(PKX_POS, h, &kx, &ky);
	for (unsigned i = 0; i < 2; i++) {
		const float *const col = i ? k->dim : k->line;
		const int y0 = S(part[i][0]), y1 = S(part[i][1]), e = d / 2;
		ui_image_quad(&L->img, x, y0, d, e, tx + kx, tz + ky, col);
		ui_image_quad(&L->img, x, y1 - e, d, e, tx + kx, tz + ky + (unsigned)(d - e), col);
		ui_rect(&L->under, f, x, y0 + e, d, y1 - y0 - 2 * e, col);
	}
#undef S
}
/* What was drawn since `from` kept to the design lines y0 to y1, fading in over the first `in` of them and out over the last `out`; 0: no fade */
static inline void pkd_window(struct layers *L, const unsigned from[3], unsigned h, int y0, int in, int y1, int out)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	struct ui_list *const q[3] = { &L->under, &L->img, &L->over };
	for (unsigned i = 0; i < 3; i++) {
		ui_clip(q[i], from[i], S(y0), S(y1));
		ui_mask(q[i], from[i], in ? S(y0) : S(y0) - (int)h, in ? S(in) : 1, out ? S(y1) : S(y1) + (int)h, out ? S(out) : 1);
	}
#undef S
}

/* The installer's own left list, in Settings' rail's place. The entries that do not fit: a bar says so, as beside the rows */
static inline void pkd_list_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                                 const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int x = SET_RAIL_X, cat_h = set_pos().cat_h, right = ox + S(x + SET_RAIL_W - SET_CAT_PAD_X);
	ui_text(&L->over, f, UI_LABEL, ox + S(x + SET_CAT_PAD_X), S(ui_baseline(f, UI_LABEL, PKD_LABEL_Y)), PKS_LABEL, k->dim);
	const unsigned e0 = pkd_ctl & PKD_CTL_LIST ? 0 : v->e0, max = pkd_ctl & PKD_CTL_LIST ? v->ne : PKD_ENTRIES;
	for (unsigned i = e0; i < v->ne && i < e0 + max; i++) {
		const int y = PKD_LIST_Y + (int)(i - e0) * (cat_h + SET_GAP) + (v->e[i].apart && i ? PKD_APART : 0);
		const bool cur = i == v->at, on = cur && !v->rows;
		const float *const c = !cur ? k->dim : on ? k->ground : k->ink;
		if (cur)
			ps_nine(L, f, g, PS_SROW, 0, ox + S(x), S(y), S(x + SET_RAIL_W) - S(x), S(y + cat_h) - S(y), on ? k->focus : k->line);
		const int base = S(ui_baseline(f, UI_BODY, y + SET_CAT_PAD_Y));
		ui_text(&L->over, f, UI_BODY, ox + S(x + SET_CAT_PAD_X), base, v->e[i].name, c);
		ui_text(&L->over, f, UI_BODY, right - ui_text_width(f, UI_BODY, v->e[i].count), base, v->e[i].count, c);
	}
	if (v->ne > PKD_ENTRIES && !(pkd_ctl & PKD_CTL_LPOS))
		pkd_pos_draw(L, f, g, h, ox, PKD_LPOS_X, PKD_LIST_Y, PKD_LPOS_H, e0, PKD_ENTRIES, v->ne, k);
#undef S
}

static inline void pkd_head_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                                 const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int l = ox + S(SET_ROWS_X + SET_ROW_PAD_X), r = ox + S(SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X), nw = ui_text_width(f, UI_LABEL, v->head.note);
	const int wx = r - nw - S(PKD_WARN_GAP) - (int)icon_px(g->lines), end = !nw ? r : (v->head.warn ? wx : r - nw) - S(PKD_HEAD_GAP);
	char t[PKG_FILE + 40];
	pkd_fit(f, UI_TITLE, v->head.text, end - l, v->file ? pkd_end(v->head.text) : v->ask ? "?" : "", t, sizeof t);
	ui_text(&L->over, f, UI_TITLE, l, S(ui_baseline(f, UI_TITLE, PKD_HEAD_Y)), t, k->ink);
	if (!nw)
		return;
	ui_text(&L->over, f, UI_LABEL, r - nw, S(ui_baseline(f, UI_LABEL, PKD_NOTE_Y)), v->head.note, k->ink);
	if (v->head.warn) {
		unsigned tx, ty;
		lib_icon_xy(g, &tx, &ty);
		ui_image_quad(&L->img, wx, S(PKD_WARN_Y), (int)icon_px(g->lines), (int)icon_px(g->lines), tx + icon_x(ICON_WARNING, g->lines), ty, k->ink);
	}
#undef S
}

/* The location's choices under their heading, which stays: whole rows, the next one faded and a bar when they do not fit, as the packages */
static inline void pkd_places_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                                   const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int right = ox + S(SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X), foot = SET_BOX_Y + SET_BOX_H, pitch = set_pos().row_h + SET_GAP;
	const unsigned nv = v->nl - v->ltop < PKL_VIEW + 1 ? v->nl - v->ltop : PKL_VIEW + 1;
	pkd_head_draw(L, f, g, h, ox, v, k);
	for (unsigned j = 0; j < nv; j++) {
		const unsigned i = v->ltop + set_row_last(j, nv, v->lsel - v->ltop);
		const unsigned from[3] = { L->under.n, L->img.n, L->over.n };
		const struct pkl_row *const r = &v->l[i];
		const bool on = i == v->lsel;
		const int y = PKD_LIST_Y + (int)(i - v->ltop) * pitch;
		const float *const lc = on ? k->ground : r->off ? k->dim : k->ink, *const vc = on ? k->ground : k->dim;
		set_row_draw(L, f, g, h, ox, y, on, on ? k->focus : r->off ? k->off : k->rest, k->focus, r->name, "", lc, vc, false);
		int x = right;
		if (r->now) {
			x -= S(PS_DOT_D);
			ps_draw(L, g, PS_DOT, x, S(y + (set_pos().row_h - PS_DOT_D) / 2), on ? k->ground : k->ink);
			x -= S(PKD_DOT_GAP);
		}
		ui_text(&L->over, f, UI_BODY, x - ui_text_width(f, UI_BODY, r->value), S(ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y)), r->value, vc);
		if (y + set_pos().row_h > foot)
			pkd_window(L, from, h, SET_BOX_Y, 0, foot, SET_BOX_H * SET_FADE_BOT_PC / 100);
	}
	if (v->nl > PKL_VIEW && !(pkd_ctl & PKD_CTL_LPOS))
		pkd_pos_draw(L, f, g, h, ox, PKD_POS_X, PKD_LIST_Y, (int)PKL_VIEW * pitch - SET_GAP, v->ltop, PKL_VIEW, v->nl, k);
#undef S
}

static inline void pkd_rows_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                                 const struct pkd_pics *c, unsigned ms, const struct pkd_ink *k)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int foot = SET_BOX_Y + SET_BOX_H;
	if (v->empty) {
		const int lb = (int)ui_styles[UI_BODY].line, l = ox + S(SET_ROWS_X + SET_ROW_PAD_X), w = S(SET_ROW_W - 2 * SET_ROW_PAD_X);
		char t[4][200];
		int y = PKD_LIST_Y;
		for (unsigned p = 0; p < 2; p++, y += PKD_EMPTY_GAP) {
			const unsigned n = note_wrap(f, UI_BODY, p ? v->dim : v->ink, w, t, 4);
			for (unsigned i = 0; i < n; i++, y += lb)
				ui_text(&L->over, f, UI_BODY, l, S(ui_baseline(f, UI_BODY, y)), t[i], p ? k->dim : k->ink);
		}
		return;
	}
	const unsigned at = v->sel - v->top;
	const int m0 = v->menu ? pkd_menu_y(v) : 0, m1 = v->menu ? m0 + pkd_menu_h() : 0;       /* the options' box */
	for (unsigned j = 0; j < v->nv; j++) {
		const unsigned i = set_row_last(j, v->nv, v->rows ? at : v->nv);
		const int y = PKD_LIST_Y + (int)i * PKD_PITCH + (pkd_ctl & PKD_CTL_SHIFT ? 4 : 0);
		int y0 = SET_BOX_Y, y1 = y + PKD_ROW_H, in = 0, out = 0;        /* the part of it that is drawn, its fades */
		if (y < m1 && y1 > m0 && !(pkd_ctl & PKD_CTL_UNDER)) {
			if (i > at)
				y0 = m1, in = y1 - m1;
			else
				y1 = m0, out = m0 - y;
			if (y1 - (y0 > y ? y0 : y) < PKD_PART_MIN || pkd_ctl & PKD_CTL_HOLE)
				continue;
		}
		const unsigned from[3] = { L->under.n, L->img.n, L->over.n };
		pkd_row_draw(L, f, g, h, ox, c, &v->r[i], y, v->rows && i == at && !v->menu, v->menu && i == at, ms, k);
		if (y1 > foot && !(pkd_ctl & PKD_CTL_FADE))
			y1 = foot, out = SET_BOX_H * SET_FADE_BOT_PC / 100;
		if (y0 != SET_BOX_Y || y1 != y + PKD_ROW_H)
			pkd_window(L, from, h, y0, in, y1, out);
	}
	if (v->n > PKS_VIEW)
		pkd_pos_draw(L, f, g, h, ox, PKD_POS_X, PKD_LIST_Y, PKD_POS_H, v->top, PKS_VIEW, v->n, k);
	if (v->menu)
		pkd_menu_draw(L, f, g, h, ox, v, k);
#undef S
}

static inline void pkd_hints(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct pkd_view *v,
                             const struct ui_theme *th)
{
	struct hint hs[3];
	unsigned n = 0;
	if (v->opts)
		hs[n++] = (struct hint){ PROMPT_OPTIONS, "Options" };
	hs[n++] = (struct hint){ PROMPT_BACK, "Back" };
	if (v->ok[0])
		hs[n++] = (struct hint){ PROMPT_OK, v->ok };
	hint_draw(L, f, g, ox, h, hs, n, th);
}

/* A page in the rows' place, its panel and its hints: the installer (with its own left list), the location's choices, Game's one row */
static inline void pkd_page(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox, const struct state *s,
                            const struct pkd_view *v, const struct ui_theme *th)
{
	struct pkd_ink k;
	pkd_inks(&k, th, !v->rows);
	if (v->own)
		pkd_list_draw(L, f, g, h, ox, v, &k);
	if (v->loc) {
		pkd_places_draw(L, f, g, h, ox, v, &k);
	} else {
		pkd_head_draw(L, f, g, h, ox, v, &k);
		if (v->game)
			set_row_draw(L, f, g, h, ox, set_list_row_y(0, 0), true, k.focus, k.focus, PKS_LABEL, s->pkg ? "" : "Not available", k.ground, k.ground,
			             s->pkg != NULL);
		else if (v->ask)
			for (unsigned j = 0, i = set_row_last(0, 2, v->asel); j < 2; j++, i ^= 1)
				set_row_draw(L, f, g, h, ox, set_list_row_y(i, 0), i == v->asel, i == v->asel ? k.focus : k.rest, k.focus, v->answer[i], "",
				             i == v->asel ? k.ground : k.ink, k.dim, false);
		else
			pkd_rows_draw(L, f, g, h, ox, v, s->pkg_pics, s->pkg_ms, &k);
	}
	pkd_panel_draw(L, f, g, h, ox, s->pkg_pics, &v->p, v->small, s->pkg_ms, &k);
	if (!s->note && s->pwr.at == POWER_CLOSED)
		pkd_hints(L, f, g, h, ox, v, th);
}

/* The library became empty: no title to focus or show, the focus on the bar. Settings has its own content, and keeps it: the installer's page
 * stays, its job goes on */
static inline void library_emptied(struct state *s)
{
	s->sel = s->lsel = 0;
	s->marked = -1;
	s->page = s->info = s->pmenu = s->ptop = false;
	if (s->sec != SEC_SETTINGS || pkd_ctl & PKD_CTL_EMPTIED)
		s->zone = ZONE_BAR;
}

#endif /* ARIEL_LAUNCHER_PKG_DRAW_H */
