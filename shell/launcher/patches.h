/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title's Patches, the screen's state, rules and content (THE UI TRACK'S FILE;
 * DESIGN/screens.md "Patches"). One screen in two places: the title page's Options (launcher/patches_draw.h draws it
 * with GPU quads) and the Home menu over a title (launcher/home_menu_draw.h, on the CPU canvas). No drawing here and
 * no device, so shell/patches_test runs it on the CPU.
 *
 * The rows come from a source (struct patch_src): the title track's functions over the title's option file. No title
 * and no patch is known here by name, and no number of rows or categories is a limit: the lists are allocated for the
 * title's count. A title with no rows, or whose rows are not known yet, has no entry in either menu.
 *
 *   patches_sync()   every turn: the rows of title id read again when the title, their count or the source's gen changed
 *                    (cheap otherwise). Two screens over one source (the page's, the Home menu's) agree by it: a step in
 *                    one is the other's next turn. The focus stays on its row, by the row's id, or on its category, by
 *                    name; neither there any more: lost, and no input acts until the next turn, the new focus drawn.
 *                    patches_nav and patches_stick call it first: an input never acts on rows that changed
 *   patches_turn()   a turn of the loop begins, before its inputs and its sync, where the loop draws: what the last one
 *                    drew is on the screen
 *   patches_handed(), patches_drawn()   the same where another thread draws (the HUD's, over a title): a state handed to
 *                    it with this number; the last number it drew. The focus is lost until a state handed since is drawn
 *   patches_open()   the screen opened: the categories focused when there are two or more, else the first row (the Home
 *                    menu then puts it on a category's first patch: home_menu.h)
 *   patches_nav()    one input: PTN_LEAVE is the caller's cue to close the screen
 *   patches_stick()  one turn of the right stick, every turn: a long note moves by whole lines
 *   patches_view()   what the screen shows now (p->v): only what is in view, already cut and wrapped, so both
 *                    drawings place the same strings. The Home menu copies it (struct home_menu ptv): the HUD's thread
 *                    never reads the source nor struct patches. v->g: the categories again, as the rows of the Home
 *                    menu's Patches group (its column and row height, so its own scroll; pt_grow_y), with how many of
 *                    each one's patches are not at their default; their names whole, the drawing cuts them
 *
 * The rules: a patch's category is its file's text, else Speed or Picture by its kind; the categories stand in the
 * order they first appear, each one's patches in the file's order. In the categories: up / down, right or confirm into
 * the rows, back leaves. In the rows: up / down in the category, left / right one value, stopping at the ends, confirm
 * the next value, wrapping; back to the categories (leaves with one category). Each step is the source's: stored at once.
 * The right stick, up / down, reads a note longer than its room (the author, 2026-12-27; the shoulders do nothing): one
 * line as it leaves its still zone (launcher/osk_move.h's), then PTG_READ_LPS lines a second at full tilt, less with
 * less tilt, stopping at the ends; the focus moved: back at the note's top.
 *
 * Controls of patches_test only: PTC_WRAP (left / right wrap past the ends), PTC_STOP (confirm stops at the last),
 * PTC_BACK_LEAVES (back in the rows leaves though there are categories), PTC_NO_SCROLL (the lists never scroll),
 * PTC_NO_MARK (a value not running yet is not marked), PTC_CUT_NOTE (a long note's first lines only),
 * PTC_NO_DEAD (the stick has no still zone), PTC_NO_GEN (the source's gen is not looked at),
 * PTC_LATE (an input acts before the rows are read again), PTC_LIVE (the page says "at once"),
 * PTC_GONE (an input acts though the focus was lost), PTC_UNSEEN (a turn is taken as a drawing over a title),
 * PTC_NEIGH (launcher/home.h ui_neighbours: its copies of the state keep the page's patches).
 */
#ifndef ARIEL_LAUNCHER_PATCHES_H
#define ARIEL_LAUNCHER_PATCHES_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"
#include "osk_move.h"
#include "ui.h"

#define PATCH_LABEL     "Patches"       /* the author's word, 2026-12-27 */
#define PATCH_OFF       "Patches are off: this version was not tested"  /* the notification; the author, 2026-12-27 */
#define PATCH_NOTE      "Optional changes tested for this title: more speed, or another picture."

/* What became of the stored value at the title's last start */
enum patch_why { PATCH_APPLIED, PATCH_NOT_KNOWN, /* nothing is said for these two */
                 PATCH_WHY_FILES,       /* it does not fit the title's files */
                 PATCH_WHY_BOTH,        /* another patch changes the same bytes */
                 PATCH_WHY_OTHER };     /* left out, no reason a player could use */

/* A row as the source gives it. The strings are the source's, valid until its rows change. */
struct patch_row {
	const char *id;                 /* the file's own word for it, the title's only one */
	const char *name, *about, *cat; /* cat NULL or "": none in the file */
	bool picture;                   /* the kind: picture, else speed */
	bool range;                     /* the values are a range's numbers, else named choices */
	unsigned n, def, v;             /* how many values, the default, the stored one */
	int run;                        /* the value the open title runs with; -1: the title is not open */
	bool live;                      /* a change counts at once, else at the next start */
	enum patch_why why;             /* of the value v (PATCH_NOT_KNOWN when v is not the one that start tried) */
	bool unsaved;                   /* the last save of the changes failed: they are held until the console restarts */
};

struct patch_src {
	void *ctx;
	unsigned (*count)(void *ctx, const char *id);   /* 0: no patches, or not known yet; asked every frame */
	unsigned (*gen)(void *ctx);     /* another number after any change of any row: a value, what runs, a save that failed */
	bool (*row)(void *ctx, const char *id, unsigned i, struct patch_row *o);
	void (*value)(void *ctx, const char *id, unsigned i, unsigned k, char *out, size_t n);  /* value k's words */
	/* one value down or up (dir -1, 1; wrap: past the last to the first), stored: 0; -1 and why in note: nothing changed.
	 * A save that fails is said by the row's unsaved, now or later */
	int (*step)(void *ctx, const char *id, unsigned i, int dir, bool wrap, char *note, size_t n);
};

/* ---- the screen's places (the design grid; Settings' columns, layout.h) ---- */
#define PTG_BOX_Y       166     /* both lists' box: 788 tall, padding 10, as a storage's titles (home.h SET_BOX_*) */
#define PTG_BOX_H       788
#define PTG_BOX_PAD     10
#define PTG_HEAD_H      60      /* "Patches" over the rows (Title; .sq: padding 6px 28px 14px) */
#define PTG_HEAD_PAD    6
#define PTG_PEEK        80      /* scrolled, the row after the focused one shows */
#define PTG_VAL_W       380     /* a row's value at most; the name has the rest */
#define PTG_NOTE_BAR_W  4       /* the long note's position bar, at the text's right */
#define PTG_NOTE_BAR_GAP 20
#define PTG_BAR_MIN     32
#define PTG_RULE_GAP    16      /* above and under the 1 px rule over the facts */
#define PTG_FACT_GAP    4
#define PTG_FACT_COL    24
#define PTG_SAY_GAP     12
#define PTG_FADE_TOP_PC 6       /* the lists' fades past their ends, as Storage's */
#define PTG_FADE_BOT_PC 12
#define PTG_READ_LPS    14      /* the note's lines a second at full tilt (Ariel's own) */
#define PTG_STICK_ARROW 4       /* the right stick's prompt: "R" in the 48 px circle, an arrow this tall over and under */
#define PTG_STICK_EDGE  5       /* from the circle's box to each arrow's tip */
#define PATCH_MORE      "More text"

enum { PTV_ROWS = 12, PTV_NOTE = 16, PTV_HEAD = 3, PTV_FACTS = 3, PTV_SAY = 4 };
struct patch_view {
	bool rail, many;                /* the focus in the categories; two categories or more */
	bool headed;                    /* "Patches" over the rows: the screen has it, the Home menu's group with one category not */
	struct { char name[128], num[16]; bool cur; } c[PTV_ROWS];      /* the categories in view */
	unsigned nc, c0;                /* how many, the first one's place */
	struct { char name[128]; unsigned n, changed; bool cur; } g[PTV_ROWS];  /* the categories as the Home menu's rows, in view */
	unsigned ng, g0;
	int gscroll;
	bool gless, gmore;
	int cscroll, scroll;            /* each list moved up by (grid px) */
	bool cless, cmore, less, more;  /* rows hidden past the top, past the foot */
	struct { char name[128], val[192]; bool on; } r[PTV_ROWS];      /* the category's rows in view */
	unsigned nr, r0;
	char head[PTV_HEAD][200], note[PTV_NOTE][200], say[PTV_SAY][200];       /* the panel */
	unsigned nhead, nnote, nsay, nfact, line, last;        /* line: the note's first one shown, last: its largest (0: all shown) */
	struct { const char *key; char val[128]; } fact[PTV_FACTS];
	int note_y, rule_y, fact_y, say_y;      /* line boxes' tops; rule_y 0: no facts */
	int bar_y, bar_h, bar_at, bar_len;      /* the note's bar (last > 0): its track, its part */
};

enum { PTC_WRAP = 1u << 0, PTC_STOP = 1u << 1, PTC_BACK_LEAVES = 1u << 2, PTC_NO_SCROLL = 1u << 3,
       PTC_NO_MARK = 1u << 4, PTC_CUT_NOTE = 1u << 5, PTC_NO_DEAD = 1u << 6, PTC_NO_GEN = 1u << 7, PTC_LATE = 1u << 8,
       PTC_LIVE = 1u << 9, PTC_GONE = 1u << 10, PTC_UNSEEN = 1u << 11, PTC_NEIGH = 1u << 12 };

struct patches {
	const struct ui_font *f;        /* the launcher's atlas and the grid's lines it was made for: set once */
	unsigned h;
	const struct patch_src *src;
	bool from_page;                 /* the title page's: every change there counts from the next start (the contract), and its
	                                 * sentences say "title"; the Home menu's say "game" (the author, 2026-12-29) */
	char id[64], at_id[64], at_cat[64];     /* the title; the focused row's id and category (the source's strings do not last) */
	unsigned src_gen;               /* the source's, as last read */
	unsigned n, ncat;
	unsigned *ord, *cat0;           /* the rows by category; where each begins in ord (ncat + 1) */
	unsigned cat, at;               /* the focused category; the focused row's place in ord */
	bool rail;
	bool lost;                      /* the focused row or category went: the focus is where nobody saw it yet */
	bool lost_new;                  /* and no state was handed to the drawing since, else */
	unsigned lost_gen;              /* the number of the first one that was */
	bool refused;                   /* the last input was a step that could not be made: said until the next one */
	unsigned line;                  /* the note's first line shown */
	int read_dir;                   /* the right stick: where it was tilted last turn (-1 up, 1 down, 0 at rest), */
	double read_part;               /* the part of a line it moved since, */
	uint64_t read_ns;               /* and that turn's time */
	unsigned gen;                   /* bumped when v changes */
	unsigned ctl;
	char log[384];                  /* the last step's line for the launcher's log ("": none) */
	struct patch_view v;
};

/* Px on the screen of v grid px. */
static inline int pt_s(const struct patches *p, int v) { return (int)((long)v * (long)p->h / 1080); }
static inline int pt_row_h(void) { return 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line; }
static inline int pt_cat_h(void) { return 2 * SET_CAT_PAD_Y + (int)ui_styles[UI_BODY].line; }
static inline int pt_head_h(const struct patch_view *v) { return v->headed ? PTG_HEAD_H + SET_GAP : 0; }      /* the heading's room */
static inline int pt_row_y(const struct patch_view *v, unsigned k)      /* the k-th row in view's top (grid) */
{
	return SET_ROWS_Y + pt_head_h(v) + (int)(v->r0 + k) * (pt_row_h() + SET_GAP) - v->scroll;
}
static inline int pt_cat_y(const struct patch_view *v, unsigned k)
{
	return SET_RAIL_Y + (int)(v->c0 + k) * (pt_cat_h() + SET_GAP) - v->cscroll;
}
static inline int pt_grow_y(const struct patch_view *v, unsigned k)     /* the k-th category as a row (v->g) */
{
	return SET_ROWS_Y + (int)(v->g0 + k) * (pt_row_h() + SET_GAP) - v->gscroll;
}
static inline int pt_text_x(void) { return SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD; }
static inline int pt_text_w(void) { return SET_PREV_W - 2 * (SET_PREV_BORDER + SET_PREV_PAD); }

static inline const char *patch_cat(const struct patch_row *r)
{
	return r->cat && r->cat[0] ? r->cat : r->picture ? "Picture" : "Speed";
}
static inline bool patch_failed(const struct patch_row *r) { return r->why >= PATCH_WHY_FILES; }

/* s cut to max_w px with "..." when it is wider, never inside a UTF-8 character. */
static inline void pt_fit(const struct ui_font *f, unsigned st, const char *s, int max_w, char *out, size_t n)
{
	size_t k = strlen(s);
	if (k < n && ui_text_width(f, st, s) <= max_w) {
		snprintf(out, n, "%s", s);
		return;
	}
	if (k > n - 4)
		k = n - 4;
	for (;;) {
		while (k && ((unsigned char)s[k] & 0xc0) == 0x80)
			k--;
		snprintf(out, n, "%.*s...", (int)k, s);
		if (!k || ui_text_width(f, st, out) <= max_w)
			return;
		k--;
	}
}

/* s wrapped at spaces to max_w px, a word wider than a line broken where it fills it; lines from .. from + max - 1
 * into out (NULL: none). Returns every line's count. */
static inline unsigned pt_wrap(const struct ui_font *f, unsigned st, const char *s, int max_w, unsigned from, unsigned max,
                               char out[][200])
{
	unsigned n = 0;
	while (*s == ' ')
		s++;
	while (*s) {
		size_t k = 0, space = 0;        /* the line's bytes so far; up to its last space */
		char t[200];
		while (s[k]) {
			size_t e = k + 1;
			while (((unsigned char)s[e] & 0xc0) == 0x80)
				e++;
			if (e > sizeof t - 1)
				break;
			if (s[k] == ' ')
				space = k;
			else {
				snprintf(t, sizeof t, "%.*s", (int)e, s);
				if (k && ui_text_width(f, st, t) > max_w)
					break;
			}
			k = e;
		}
		const size_t len = s[k] && s[k] != ' ' && space ? space : k;
		if (out && n >= from && n < from + max)
			snprintf(out[n - from], 200, "%.*s", (int)len, s);
		n++;
		s += len;
		while (*s == ' ')
			s++;
	}
	return n;
}

static inline void patches_free(struct patches *p)
{
	free(p->ord);
	free(p->cat0);
	p->ord = p->cat0 = NULL;
	p->n = p->ncat = 0;
}

/* The rows of p->id put in their categories: the lists as long as the title needs. No memory: no rows. */
static inline void pt_group(struct patches *p, unsigned n)
{
	patches_free(p);
	unsigned *of = calloc(n ? n : 1, sizeof *of), *first = calloc(n ? n : 1, sizeof *first);
	unsigned *ord = calloc(n ? n : 1, sizeof *ord), *cat0 = calloc((size_t)n + 1, sizeof *cat0);
	struct patch_row r, q;
	unsigned nc = 0;
	bool ok = of && first && ord && cat0;
	for (unsigned i = 0; ok && i < n; i++) {
		ok = p->src->row(p->src->ctx, p->id, i, &r) && r.n;
		unsigned c = 0;
		while (ok && c < nc && p->src->row(p->src->ctx, p->id, first[c], &q) && strcmp(patch_cat(&q), patch_cat(&r)))
			c++;
		if (ok && c == nc)
			first[nc++] = i;
		of[i] = c;
	}
	if (ok) {
		unsigned k = 0;
		for (unsigned c = 0; c < nc; c++) {
			cat0[c] = k;
			for (unsigned i = 0; i < n; i++)
				if (of[i] == c)
					ord[k++] = i;
		}
		cat0[nc] = k;
		p->ord = ord;
		p->cat0 = cat0;
		p->n = n;
		p->ncat = nc;
	} else {
		free(ord);
		free(cat0);
	}
	free(of);
	free(first);
}

/* Where a list of n rows (each step px after the last, the first at top px in the box's content) is scrolled so row at
 * is in view with the next one showing, and which rows are then in view. */
static inline void pt_window(unsigned n, unsigned at, int top, int row_h, unsigned ctl, int *scroll, unsigned *first,
                             unsigned *count, bool *less, bool *more)
{
	const int step = row_h + SET_GAP, foot = PTG_BOX_PAD + top + (int)at * step + row_h;
	const int s = foot + PTG_BOX_PAD + (at + 1 < n ? PTG_PEEK : 0) - PTG_BOX_H;
	*scroll = s > 0 && !(ctl & PTC_NO_SCROLL) ? s : 0;
	unsigned a = 0;
	while (a < n && PTG_BOX_PAD + top + (int)a * step + row_h <= *scroll)
		a++;
	unsigned k = a;
	while (k < n && k - a < PTV_ROWS && PTG_BOX_PAD + top + (int)k * step < *scroll + PTG_BOX_H)
		k++;
	*first = a;
	*count = k - a;
	*less = *scroll > 0;
	*more = PTG_BOX_PAD + top + (int)n * step - SET_GAP + PTG_BOX_PAD > *scroll + PTG_BOX_H;
}

/* How many of category c's patches are not at their default; *bad (NULL: not asked): not applied at the last start. */
static inline unsigned pt_changed(const struct patches *p, unsigned c, unsigned *bad)
{
	unsigned ch = 0;
	for (unsigned k = p->cat0[c]; k < p->cat0[c + 1]; k++) {
		struct patch_row q;
		if (p->src->row(p->src->ctx, p->id, p->ord[k], &q)) {
			ch += q.v != q.def;
			if (bad)
				*bad += patch_failed(&q);
		}
	}
	return ch;
}

static inline void pt_panel(struct patches *p, const struct patch_row *r, unsigned i)
{
	struct patch_view *v = &p->v;
	const int w = pt_s(p, pt_text_w()), line = (int)ui_styles[UI_LABEL].line;
	const int top = SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD;
	int foot = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_PREV_PAD;
	const char *note = r->about ? r->about : "";
	char sum[160];
	if (p->rail) {                  /* a category: what it holds */
		const unsigned a = p->cat0[p->cat], b = p->cat0[p->cat + 1];
		unsigned bad = 0;
		const unsigned ch = pt_changed(p, p->cat, &bad);
		int k = snprintf(sum, sizeof sum, "%u %s, ", b - a, b - a == 1 ? "patch" : "patches");
		k += ch ? snprintf(sum + k, sizeof sum - (size_t)k, "%u changed.", ch)
		        : snprintf(sum + k, sizeof sum - (size_t)k, "%s", b - a == 1 ? "at its default." : "all at their default.");
		if (bad)
			snprintf(sum + k, sizeof sum - (size_t)k, " %u not applied at the last start.", bad);
		note = sum;
	}
	v->nhead = pt_wrap(p->f, UI_TITLE, p->rail ? patch_cat(r) : r->name, w, 0, PTV_HEAD, v->head);
	v->nhead = v->nhead < PTV_HEAD ? v->nhead : PTV_HEAD;
	v->note_y = top + (int)(v->nhead ? v->nhead : 1) * (int)ui_styles[UI_TITLE].line + SET_NOTE_GAP;
	v->rule_y = 0;
	v->nfact = v->nsay = 0;
	if (!p->rail) {
		char a[64], b[64], say[200];
		const char *const it = p->from_page ? "title" : "game";
		v->fact[v->nfact].key = r->range ? "Range" : "Choice";
		if (r->range) {
			p->src->value(p->src->ctx, p->id, i, 0, a, sizeof a);
			p->src->value(p->src->ctx, p->id, i, r->n - 1, b, sizeof b);
			snprintf(v->fact[v->nfact++].val, sizeof v->fact[0].val, "%.60s to %.60s", a, b);
		} else
			snprintf(v->fact[v->nfact++].val, sizeof v->fact[0].val, "%u of %u", r->v + 1, r->n);
		v->fact[v->nfact].key = "Default";
		p->src->value(p->src->ctx, p->id, i, r->def, v->fact[v->nfact++].val, sizeof v->fact[0].val);
		if (r->run >= 0) {
			v->fact[v->nfact].key = "Running now";
			p->src->value(p->src->ctx, p->id, i, (unsigned)r->run, v->fact[v->nfact++].val, sizeof v->fact[0].val);
		}
		for (unsigned k = 0; k < v->nfact; k++) {
			pt_fit(p->f, UI_LABEL, v->fact[k].val,
			       w - pt_s(p, PTG_FACT_COL) - ui_text_width(p->f, UI_LABEL, v->fact[k].key), say, sizeof v->fact[k].val);
			snprintf(v->fact[k].val, sizeof v->fact[k].val, "%.127s", say);
		}
		if (p->refused)
			snprintf(say, sizeof say, "The change could not be made: there is no room for it.");
		else if (r->unsaved)
			snprintf(say, sizeof say, "The last changes could not be saved. They are kept until the console restarts.");
		else if (patch_failed(r))
			snprintf(say, sizeof say, "Not applied at the last start%s%s%s. The %s ran without it.",
			         r->why == PATCH_WHY_FILES ? ": it does not fit this " : r->why == PATCH_WHY_BOTH ? ": another patch changes the same thing" : "",
			         r->why == PATCH_WHY_FILES ? it : "", r->why == PATCH_WHY_FILES ? "'s files" : "", it);
		else if (r->live && r->run >= 0 && (!p->from_page || (p->ctl & PTC_LIVE)))
			snprintf(say, sizeof say, "A change counts at once.");
		else
			snprintf(say, sizeof say, "A change counts from the %s's next start.", it);
		v->nsay = pt_wrap(p->f, UI_LABEL, say, w, 0, PTV_SAY, v->say);
		v->nsay = v->nsay < PTV_SAY ? v->nsay : PTV_SAY;
		v->say_y = foot - (int)v->nsay * line;
		v->fact_y = v->say_y - PTG_SAY_GAP - (int)v->nfact * (line + PTG_FACT_GAP) + PTG_FACT_GAP;
		v->rule_y = v->fact_y - PTG_RULE_GAP - 1;
		foot = v->rule_y - PTG_RULE_GAP;
	}
	/* the note, whole lines from p->line on */
	const int nw = pt_s(p, pt_text_w() - PTG_NOTE_BAR_GAP - PTG_NOTE_BAR_W);
	unsigned fit = foot > v->note_y + line ? (unsigned)((foot - v->note_y) / line) : 1u;
	fit = fit < PTV_NOTE ? fit : PTV_NOTE;
	const unsigned lines = pt_wrap(p->f, UI_LABEL, note, nw, 0, 0, NULL);
	v->last = lines > fit && !(p->ctl & PTC_CUT_NOTE) ? lines - fit : 0;
	p->line = p->line < v->last ? p->line : v->last;
	const unsigned from = v->line = p->line;
	pt_wrap(p->f, UI_LABEL, note, nw, from, fit, v->note);
	v->nnote = lines - from < fit ? lines - from : fit;
	v->bar_y = v->note_y;
	v->bar_h = (int)fit * line;
	v->bar_len = lines > fit ? v->bar_h * (int)fit / (int)lines : v->bar_h;
	v->bar_len = v->bar_len > PTG_BAR_MIN ? v->bar_len : PTG_BAR_MIN;
	v->bar_at = lines > fit ? (v->bar_h - v->bar_len) * (int)from / (int)(lines - fit) : 0;
}

/* p->v made again from the source and the focus. */
static inline void patches_view(struct patches *p)
{
	struct patch_view *v = &p->v;
	p->gen++;
	memset(v, 0, sizeof *v);
	struct patch_row r;
	if (!p->n)
		return;
	v->many = p->ncat > 1;
	v->headed = v->many || p->from_page;
	v->rail = p->rail;
	bool m, l;
	pt_window(p->ncat, p->cat, 0, pt_cat_h(), p->ctl, &v->cscroll, &v->c0, &v->nc, &l, &m);
	v->cless = l;
	v->cmore = m;
	for (unsigned k = 0; k < v->nc; k++) {
		const unsigned c = v->c0 + k;
		snprintf(v->c[k].num, sizeof v->c[k].num, "%u", p->cat0[c + 1] - p->cat0[c]);
		v->c[k].cur = c == p->cat;
		if (p->src->row(p->src->ctx, p->id, p->ord[p->cat0[c]], &r))
			pt_fit(p->f, UI_BODY, patch_cat(&r), pt_s(p, SET_RAIL_W - 2 * SET_CAT_PAD_X - SET_ROW_VGAP) -
			       ui_text_width(p->f, UI_BODY, v->c[k].num), v->c[k].name, sizeof v->c[k].name);
	}
	pt_window(p->ncat, p->cat, 0, pt_row_h(), p->ctl, &v->gscroll, &v->g0, &v->ng, &l, &m);
	v->gless = l;
	v->gmore = m;
	for (unsigned k = 0; k < v->ng; k++) {
		const unsigned c = v->g0 + k;
		v->g[k].n = p->cat0[c + 1] - p->cat0[c];
		v->g[k].changed = pt_changed(p, c, NULL);
		v->g[k].cur = c == p->cat;
		if (p->src->row(p->src->ctx, p->id, p->ord[p->cat0[c]], &r))
			snprintf(v->g[k].name, sizeof v->g[k].name, "%.127s", patch_cat(&r));
	}
	const unsigned a = p->cat0[p->cat], n = p->cat0[p->cat + 1] - a;
	pt_window(n, p->at - a, pt_head_h(v), pt_row_h(), p->ctl, &v->scroll, &v->r0, &v->nr, &l, &m);
	v->less = l;
	v->more = m;
	for (unsigned k = 0; k < v->nr; k++) {
		const unsigned at = a + v->r0 + k, i = p->ord[at];
		if (!p->src->row(p->src->ctx, p->id, i, &r))
			continue;
		char val[64], cut[128];
		p->src->value(p->src->ctx, p->id, i, r.v, val, sizeof val);
		const char *mark = patch_failed(&r) ? " \xc2\xb7 not applied"
		                   : r.run >= 0 && (unsigned)r.run != r.v && !(p->ctl & PTC_NO_MARK) ? " \xc2\xb7 next start" : "";
		pt_fit(p->f, UI_BODY, val, pt_s(p, PTG_VAL_W) - ui_text_width(p->f, UI_BODY, mark), cut, sizeof cut);
		snprintf(v->r[k].val, sizeof v->r[k].val, "%s%s", cut, mark);
		pt_fit(p->f, UI_BODY, r.name, pt_s(p, SET_ROW_W - 2 * SET_ROW_PAD_X - SET_ROW_VGAP) -
		       ui_text_width(p->f, UI_BODY, v->r[k].val), v->r[k].name, sizeof v->r[k].name);
		v->r[k].on = !p->rail && at == p->at;
	}
	if (p->src->row(p->src->ctx, p->id, p->ord[p->at], &r)) {
		snprintf(p->at_id, sizeof p->at_id, "%.63s", r.id ? r.id : "");
		snprintf(p->at_cat, sizeof p->at_cat, "%.63s", patch_cat(&r));
		pt_panel(p, &r, p->ord[p->at]);
	}
}

/* The focus put on category c, or on the row at place at of the categories' order (the image dumps' and the tests'). */
static inline void patches_focus(struct patches *p, bool rail, unsigned at)
{
	if (!p->n)
		return;
	p->rail = rail && p->ncat > 1;
	if (p->rail) {
		p->cat = at < p->ncat ? at : p->ncat - 1;
		p->at = p->cat0[p->cat];
	} else {
		p->at = at < p->n ? at : p->n - 1;
		p->cat = 0;
		while (p->cat0[p->cat + 1] <= p->at)
			p->cat++;
	}
	patches_view(p);
}

/* The rows of title id (NULL or "": none) from src (NULL: none), read again when the title, their count or the source's gen
 * changed. True when it read them: the entry in the menus may have come or gone, a value changed. */
static inline bool patches_sync(struct patches *p, const struct patch_src *src, const char *id)
{
	char want[sizeof p->id], was[sizeof p->at_id], cat[sizeof p->at_cat];
	snprintf(want, sizeof want, "%.63s", src && id ? id : "");
	const unsigned n = want[0] ? src->count(src->ctx, want) : 0, gen = n ? src->gen(src->ctx) : 0;
	const bool same = src == p->src && !strcmp(want, p->id);
	if (same && n == p->n && (gen == p->src_gen || (p->ctl & PTC_NO_GEN)))
		return false;
	const unsigned had = p->n;
	const bool rail = p->rail;
	p->src = src;
	p->src_gen = gen;
	memcpy(p->id, want, sizeof want);
	memcpy(was, p->at_id, sizeof was);
	memcpy(cat, p->at_cat, sizeof cat);
	if (n)
		pt_group(p, n);
	else
		patches_free(p);
	if (!p->n && !had && same)      /* rows that cannot be read: still none, nothing changed */
		return false;
	for (unsigned k = 0; same && had && k < p->n; k++) {    /* the same title: the focus where it was */
		struct patch_row r;
		if (!p->src->row(p->src->ctx, p->id, p->ord[k], &r) || (rail ? strncmp(patch_cat(&r), cat, sizeof cat - 1)
		                                                               : !r.id || strcmp(r.id, was)))
			continue;
		unsigned c = 0;
		while (p->cat0[c + 1] <= k)
			c++;
		patches_focus(p, rail, rail && p->ncat > 1 ? c : k);
		if (rail && !p->rail)           /* one category left: the focus went to a row */
			p->lost = p->lost_new = true;
		return true;
	}
	if (had)
		p->lost = p->lost_new = true;
	p->refused = false;             /* it was said of a row that is gone */
	p->at = p->cat = p->line = 0;
	p->rail = p->ncat > 1;
	patches_view(p);
	return true;
}

static inline void patches_turn(struct patches *p) { p->lost = p->lost_new = false; }
static inline void patches_handed(struct patches *p, unsigned gen)
{
	if (p->lost_new)
		p->lost_gen = gen;
	p->lost_new = false;
}
static inline void patches_drawn(struct patches *p, unsigned gen)
{
	if ((!p->lost_new && (int)(gen - p->lost_gen) >= 0) || (p->ctl & PTC_UNSEEN))
		patches_turn(p);
}

static inline void patches_open(struct patches *p)
{
	p->refused = false;
	p->at = p->cat = p->line = 0;
	p->rail = p->ncat > 1;
	patches_view(p);
}

static inline bool pt_step(struct patches *p, int dir, bool wrap)
{
	struct patch_row r;
	const unsigned i = p->ord[p->at];
	if (!p->src->row(p->src->ctx, p->id, i, &r))
		return false;
	const bool end = dir < 0 ? r.v == 0 : r.v + 1 >= r.n;
	if (end && !wrap)
		return false;
	char note[256] = "", val[64];
	const int rc = p->src->step(p->src->ctx, p->id, i, dir, wrap, note, sizeof note);
	p->refused = rc != 0;
	p->src_gen = p->src->gen(p->src->ctx);  /* its own change: the view is made again below */
	if (p->src->row(p->src->ctx, p->id, i, &r)) {
		p->src->value(p->src->ctx, p->id, i, r.v, val, sizeof val);
		snprintf(p->log, sizeof p->log, "[patches] %s: %s = %s, %s%s", p->id, r.name, val,
		         rc ? "NOT changed: " : r.live && r.run >= 0 && !p->from_page ? "at once" : "from its next start",
		         rc ? note : "");
	}
	return true;
}

/* Before an input: the rows read again if they changed. 0 they did not; 1 they did, the focus where it was; 2 the focus is
 * lost this turn, here or in an earlier sync: the input does nothing. */
static inline int pt_fresh(struct patches *p)
{
	const bool changed = !(p->ctl & PTC_LATE) && patches_sync(p, p->src, p->id);
	return p->lost && !(p->ctl & PTC_GONE) ? 2 : changed;
}

enum patches_ev { PTN_NONE, PTN_MOVED, PTN_LEAVE };

/* One turn at now (ns), a new state or not: the right stick's last y (ARIEL_PAD_STICK_REST at rest) and the pad's dead zone.
 * True when the note moved. A turn counts OSKM_STEP_MS at most, as the keyboard's (launcher/osk_move.h). */
static inline bool patches_stick(struct patches *p, uint8_t y, uint8_t dead, uint64_t now)
{
	const int fresh = pt_fresh(p);
	const struct osk_move s = { .sx = ARIEL_PAD_STICK_REST, .sy = y, .dead = dead,
	                            .ctl = p->ctl & PTC_NO_DEAD ? OSKM_CTL_NO_DEAD : 0 };
	double ux, uy, dt = now > p->read_ns ? (double)(now - p->read_ns) / 1e9 : 0;
	const double t = osk_move_tilt(&s, &ux, &uy);
	const int dir = t <= 0 ? 0 : uy < 0 ? -1 : 1;
	dt = dt > OSKM_STEP_MS / 1e3 ? OSKM_STEP_MS / 1e3 : dt;
	p->read_part = dir && dir == p->read_dir ? p->read_part + t * PTG_READ_LPS * dt : dir ? 1 : 0;
	p->read_dir = dir;
	p->read_ns = now;
	const unsigned n = (unsigned)p->read_part;
	p->read_part -= n;
	const unsigned room = dir < 0 ? p->line : p->v.last - p->line, step = n < room ? n : room;
	if (!p->n || !step || fresh == 2)
		return fresh != 0;
	p->line = dir < 0 ? p->line - step : p->line + step;
	patches_view(p);
	return true;
}

/* One input: a direction, back or ok. */
static inline enum patches_ev patches_nav(struct patches *p, int dx, int dy, bool back, bool ok)
{
	const int fresh = pt_fresh(p);
	const enum patches_ev none = fresh || p->refused ? PTN_MOVED : PTN_NONE; /* nothing done, but what is shown is new */
	if (!p->n)
		return PTN_LEAVE;
	if (p->refused) {               /* said until this input */
		p->refused = false;
		patches_view(p);
	}
	if (fresh == 2)
		return PTN_MOVED;
	if (back) {
		if (p->rail || p->ncat < 2 || (p->ctl & PTC_BACK_LEAVES))
			return PTN_LEAVE;
		p->rail = true;
		p->line = 0;
	} else if (p->rail) {
		if (dy < 0 ? !p->cat : dy > 0 && p->cat + 1 >= p->ncat)
			return none;
		if (dy) {
			p->cat += dy < 0 ? -1u : 1u;
			p->at = p->cat0[p->cat];
		} else if (ok || dx > 0)
			p->rail = false;
		else
			return none;
		p->line = 0;
	} else if (dy) {
		if (dy < 0 ? p->at == p->cat0[p->cat] : p->at + 1 >= p->cat0[p->cat + 1])
			return none;
		p->at += dy < 0 ? -1u : 1u;
		p->line = 0;
	} else if (dx || ok) {
		if (!pt_step(p, dx < 0 ? -1 : 1, dx ? (p->ctl & PTC_WRAP) != 0 : !(p->ctl & PTC_STOP)))
			return none;
	} else
		return none;
	patches_view(p);
	return PTN_MOVED;
}

/* The confirm button's word */
static inline const char *patches_verb(const struct patch_view *v) { return v->rail ? "Select" : "Change"; }

/* The right stick's prompt and its words left of the hint row whose first prompt is at right (screen px): the circle's box
 * (x; 48 px at the hint row's y), its "R", the words' x. */
static inline void patches_more_lay(const struct ui_font *f, unsigned h, int right, int gap, int verb_gap, int *x, int *r_x,
                                    int *text_x)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	*text_x = right - S(gap) - ui_text_width(f, UI_LABEL, PATCH_MORE);
	*x = *text_x - S(verb_gap) - S(UI_PAD_PROMPT);
	*r_x = *x + (S(UI_PAD_PROMPT) - ui_text_width(f, UI_LABEL, "R")) / 2;
#undef S
}

/* Row k of the prompt's two arrows (up over the R, down under it), in the box: its y, x and width; false past the last. */
static inline bool patches_more_arrow(unsigned h, unsigned k, int *x, int *y, int *w)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int n = S(PTG_STICK_ARROW) ? S(PTG_STICK_ARROW) : 1, j = (int)k % n;
	if ((int)k >= 2 * n)
		return false;
	*w = 2 * (j + 1);
	*x = S(UI_PAD_PROMPT) / 2 - (j + 1);
	*y = (int)k < n ? S(PTG_STICK_EDGE) + j : S(UI_PAD_PROMPT) - S(PTG_STICK_EDGE) - 1 - j;
	return true;
#undef S
}

#endif /* ARIEL_LAUNCHER_PATCHES_H */
