/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's Patches on the CPU (launcher/patches.h, the rules and what the screen shows;
 * launcher/patches_draw.h and home_menu_draw.h, its two drawings), with made-up rows (launcher/patches_sample.h).
 *
 * 1. Every row of 1, 12, 13, 200 and 3000 is reached with the directions alone, each focused row and category inside its
 *    list's box; the categories in the file's order.
 * 2. The steps: left / right stop at the ends, confirm wraps; back goes to the categories, then leaves (one category:
 *    leaves).
 * 3. What is said: a value stored but not running, one not applied, one not saved, one that counts at once, a state not
 *    known (nothing).
 * 4. A name of 63 bytes and a note of 1023: every string inside its place, every word of the note reached with the right
 *    stick; its speed by the tilt, its still zone, its ends; over a title only on the screen; the shoulders nothing.
 * 5. The entry: none in either menu for a title without patches; in both with some; gone when the rows go. The Home
 *    menu's screen opens and closes back on its category's row, a direction held there repeats, over Home too.
 * 5b. The Home menu's Patches group (the author, 2026-12-28): the categories as rows, each opening the screen on its first
 *    patch (2026-12-29), back to the categories, then to its row;
 *    one category's patches in the group with no screen; one category become several, and back, under the focus.
 * 5c. The group's approved look (the author, 2026-12-29), one check and one control each: the categories' rows (name cut
 *    before the count, chevron) and their panel; one category's rows from the column's top with no heading, scrolled right;
 *    the panel with the focus on the bell or in the rail; the resting rows' edge and the focus ring whole in the three
 *    lists; "game", never "title", in what the menu says of a patch.
 * 6. The two drawings show the same strings at the same places, and the Home menu's list leaves the rest untouched
 *    outside its box.
 * 7. Two screens over one source, the page's and the Home menu's: a step in one shows in the other at its next turn, with
 *    no input; a save that fails later is said; the focus stays on its row when the rows' order changes.
 * 8. The page at rest: the backdrop's plan (home.h ui_neighbours) tries the directions each turn and changes no choice.
 * Controls (each must fail its check): PTC_* of launcher/patches.h, and the ones named below.
 *
 * --png DIR writes the Home menu's previews. Exit: 0 all as expected. Run from shell/ (the font).
 */
#include <ctype.h>
#include <math.h>
#include <zlib.h>

/* Every string drawn on the CPU canvas is kept: cv_text goes through a recorder (words()), then draws as ever. */
#include "launcher/canvas.h"
static char rec[256][200];
static unsigned nrec;
static inline int rec_text(struct canvas *c, unsigned st, int x, int base, const char *s, const struct cv_rgba *col)
{
	if (nrec < 256)
		snprintf(rec[nrec++], sizeof rec[0], "%s", s);
	return cv_text(c, st, x, base, s, col);
}
#define cv_text rec_text

#include "launcher/home.h"
#include "launcher/home_menu_draw.h"
#include "launcher/home_open.h"
#include "launcher/patches_sample.h"

#define MS 1000000ull
static int fails;
static struct ui_font font;

static void expect(bool ok, const char *what)
{
	printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
	fails += !ok;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	void *b = NULL;
	if (f && !fseek(f, 0, SEEK_END)) {
		const long n = ftell(f);
		rewind(f);
		b = malloc((size_t)n + 1);
		if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
			free(b);
			b = NULL;
		}
		*len = (size_t)n;
	}
	if (f)
		fclose(f);
	return b;
}

struct kit { struct psm s; struct patch_src src; struct patches p; };
static void kit_free(struct kit *k)
{
	patches_free(&k->p);
	free(k->s.r);
}
static bool kit_make(struct kit *k, unsigned n, bool open, unsigned ctl)
{
	memset(k, 0, sizeof *k);
	if (!psm_make(&k->s, n, open))
		return false;
	k->src = psm_src(&k->s);
	k->p.f = &font;
	k->p.h = 1080;
	k->p.ctl = ctl;
	patches_sync(&k->p, &k->src, "SAMPLE");
	patches_open(&k->p);
	return k->p.n == n;
}

/* the focused row and the current category are in view, whole */
static bool in_view(const struct patch_view *v)
{
	bool row = v->rail, cat = false;
	for (unsigned i = 0; i < v->nr; i++)
		if (v->r[i].on)
			row = pt_row_y(v, i) >= PTG_BOX_Y && pt_row_y(v, i) + pt_row_h() <= PTG_BOX_Y + PTG_BOX_H;
	for (unsigned i = 0; i < v->nc; i++)
		if (v->c[i].cur)
			cat = pt_cat_y(v, i) >= PTG_BOX_Y && pt_cat_y(v, i) + pt_cat_h() <= PTG_BOX_Y + PTG_BOX_H;
	return row && cat;
}

static bool reach(unsigned n, unsigned ctl)
{
	struct kit k;
	bool ok = kit_make(&k, n, false, ctl);
	unsigned *seen = calloc(n + 1, sizeof *seen), got = 0;
	const unsigned nc = (n + 11) / 12;
	ok &= k.p.ncat == nc && k.p.rail == (nc > 1);
	for (unsigned c = 0; ok && c < nc; c++) {
		if (nc > 1)
			ok &= in_view(&k.p.v) && patches_nav(&k.p, 1, 0, false, false) == PTN_MOVED;
		do {
			const unsigned i = k.p.ord[k.p.at];
			ok &= in_view(&k.p.v) && i / 12 == c;
			got += !seen[i]++;
		} while (patches_nav(&k.p, 0, 1, false, false) == PTN_MOVED);
		if (nc > 1)
			ok &= patches_nav(&k.p, 0, 0, true, false) == PTN_MOVED &&
			      (patches_nav(&k.p, 0, 1, false, false) == PTN_MOVED) == (c + 1 < nc);
	}
	free(seen);
	kit_free(&k);
	return ok && got == n;
}

static bool steps(unsigned ctl)
{
	struct kit k;
	bool ok = kit_make(&k, 1, false, ctl);
	const struct psm_row *r = &k.s.r[0];
	ok &= patches_nav(&k.p, -1, 0, false, false) == PTN_NONE && r->v == 0;
	ok &= patches_nav(&k.p, 1, 0, false, false) == PTN_MOVED && patches_nav(&k.p, 1, 0, false, false) == PTN_MOVED;
	ok &= patches_nav(&k.p, 1, 0, false, false) == PTN_NONE && r->v == 2 && !strcmp(k.p.v.r[0].val, "1080p");
	ok &= patches_nav(&k.p, 0, 0, false, true) == PTN_MOVED && r->v == 0 && !strcmp(k.p.v.r[0].val, "Original");
	ok &= patches_nav(&k.p, 0, 0, true, false) == PTN_LEAVE;
	kit_free(&k);
	ok &= kit_make(&k, 40, false, ctl);
	patches_focus(&k.p, false, 14);
	ok &= patches_nav(&k.p, 0, 0, true, false) == PTN_MOVED && k.p.rail && k.p.cat == 1;
	ok &= patches_nav(&k.p, 0, 0, true, false) == PTN_LEAVE;
	kit_free(&k);
	return ok;
}

static bool says(struct patches *p, unsigned at, const char *mark, const char *words)
{
	char all[PTV_SAY * 201] = "", *val = "";
	patches_focus(p, false, at);
	for (unsigned i = 0; i < p->v.nsay; i++)
		snprintf(all + strlen(all), sizeof all - strlen(all), "%s%s", i ? " " : "", p->v.say[i]);
	for (unsigned i = 0; i < p->v.nr; i++)
		if (p->v.r[i].on)
			val = p->v.r[i].val;
	return (mark ? strstr(val, mark) != NULL : !strstr(val, "\xc2\xb7")) && !strcmp(all, words);
}

static bool said(unsigned ctl)
{
	static const char next[] = "A change counts from the game's next start.";     /* the Home menu's; the page says "title" */
	struct kit k;
	bool ok = kit_make(&k, 24, true, ctl);
	ok &= says(&k.p, 0, "next start", next) && says(&k.p, 1, NULL, next);
	ok &= says(&k.p, 3, "not applied", "Not applied at the last start: it does not fit this game's files. The game ran "
	           "without it.");
	ok &= says(&k.p, 4, NULL, "The last changes could not be saved. They are kept until the console restarts.");
	ok &= says(&k.p, 5, NULL, "A change counts at once.") && says(&k.p, 10, NULL, next);
	k.s.r[3].why = PATCH_WHY_BOTH;
	ok &= says(&k.p, 3, "not applied", "Not applied at the last start: another patch changes the same thing. The game ran "
	           "without it.");
	k.s.r[3].why = PATCH_WHY_OTHER;
	ok &= says(&k.p, 3, "not applied", "Not applied at the last start. The game ran without it.");
	k.p.from_page = true;
	ok &= says(&k.p, 3, "not applied", "Not applied at the last start. The title ran without it.");
	ok &= says(&k.p, 5, NULL, "A change counts from the title's next start.");      /* on the page always the next start */
	k.p.from_page = false;
	/* a step that cannot be saved is said at once; one that cannot be made changes nothing, and the log says so */
	k.s.no_save = true;
	patches_focus(&k.p, false, 1);
	patches_nav(&k.p, -1, 0, false, false);
	ok &= !strncmp(k.p.v.say[0], "The last changes", 16) && !strstr(k.p.log, "NOT");
	const unsigned v = k.s.r[1].v;
	k.s.no_mem = true;
	patches_nav(&k.p, -1, 0, false, false);
	ok &= k.s.r[1].v == v && strstr(k.p.log, "NOT changed: no memory") &&
	      !strncmp(k.p.v.say[0], "The change could not", 20);
	patches_nav(&k.p, 0, 1, false, false);          /* the next input: no longer said */
	ok &= !k.p.refused && strncmp(k.p.v.say[0], "The change could not", 20);
	kit_free(&k);
	return ok;
}

static bool longest(unsigned ctl)
{
	struct kit k;
	bool ok = kit_make(&k, 24, true, ctl);
	patches_focus(&k.p, false, 2);
	const struct patch_view *v = &k.p.v;
	ok &= strlen(PSM_LONG) == 63 && strlen(k.s.about) == 1023;
	for (unsigned i = 0; i < v->nr; i++)
		ok &= ui_text_width(&font, UI_BODY, v->r[i].name) + ui_text_width(&font, UI_BODY, v->r[i].val) + SET_ROW_VGAP <=
		      SET_ROW_W - 2 * SET_ROW_PAD_X;
	unsigned words = 0, want = 0, lines = 0;
	for (const char *c = k.s.about; *c; c++)
		want += *c == ' ' && c[1] && c[1] != ' ';
	uint64_t t = MS;
	const unsigned last = v->last;
	for (unsigned l = 0; l <= last; l++) {  /* a flick a line: every line of the first view, then each one that comes */
		ok &= v->line == l && v->note_y + (int)v->nnote * (int)ui_styles[UI_LABEL].line <= v->rule_y;
		ok &= v->bar_at >= 0 && v->bar_at + v->bar_len <= v->bar_h && (l || !v->bar_at);
		for (unsigned i = l ? v->nnote - 1 : 0; i < v->nnote; i++, lines++) {
			ok &= ui_text_width(&font, UI_LABEL, v->note[i]) <= pt_text_w();
			for (const char *c = v->note[i]; *c; c++)
				words += *c == ' ';
		}
		ok &= patches_stick(&k.p, 255, 0, t += 10 * MS) == (l < last);
		ok &= !patches_stick(&k.p, ARIEL_PAD_STICK_REST, 0, t += 10 * MS);
	}
	ok &= last && v->bar_at + v->bar_len == v->bar_h && words + lines - 1 == want;
	kit_free(&k);
	return ok;
}

/* The lines the note moves in a second of turns ms apart with the stick at y, from line from. */
static int read_1s(struct patches *p, unsigned from, uint8_t y, unsigned ms, uint64_t *t)
{
	patches_stick(p, ARIEL_PAD_STICK_REST, 0, *t += MS);
	p->line = from;
	patches_view(p);
	for (unsigned a = 0; a <= 1000; a += ms)
		patches_stick(p, y, 0, *t += ms * MS);
	return (int)p->line - (int)from;
}

static bool reading(unsigned ctl)
{
	struct kit k;
	uint64_t t = MS;
	bool ok = kit_make(&k, 24, true, ctl);
	patches_focus(&k.p, false, 2);
	const unsigned last = k.p.v.last;
	const int full = read_1s(&k.p, 0, 255, 10, &t), half = read_1s(&k.p, 0, 128 + 80, 10, &t);
	ok &= last > 1 + PTG_READ_LPS && full >= PTG_READ_LPS && full <= PTG_READ_LPS + 1 && half > 1 && half < full * 2 / 3;
	ok &= read_1s(&k.p, last, 0, 10, &t) == -full;
	ok &= !read_1s(&k.p, 3, 128 + OSKM_DEAD, 10, &t) && !read_1s(&k.p, 3, 128 - OSKM_DEAD, 10, &t);
	ok &= !read_1s(&k.p, last, 255, 10, &t) && !read_1s(&k.p, 0, 0, 10, &t);        /* the ends */
	ok &= read_1s(&k.p, 0, 255, 1000, &t) == 1;     /* two late turns: a line, then 50 ms' part of one */
	ok &= patches_nav(&k.p, 0, 1, false, false) == PTN_MOVED && !k.p.v.line;        /* another patch: its top */
	ok &= !k.p.v.last && !patches_stick(&k.p, 255, 0, t += 10 * MS);                /* a short note stays */
	/* over a title: only on the screen, the shoulders nothing */
	struct home_menu m;
	hm_init(&m, "Sample", 0);
	hm_home(&m, false, t);
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	patches_focus(&k.p, false, 2);
	ok &= !hm_stick(&m, 255, 0, t += 10 * MS);
	m.view = HM_PATCHES;
	ok &= hm_buttons(&m, ARIEL_PAD_BUTTON_R1, t += 10 * MS) == HM_EV_NONE && !k.p.v.line;
	hm_buttons(&m, 0, t += 10 * MS);
	ok &= hm_stick(&m, 255, 0, t += 10 * MS) && m.ptv.line == 1;
	kit_free(&k);
	return ok;
}

static bool two_screens(unsigned ctl)
{
	struct kit k;
	bool ok = kit_make(&k, 24, true, ctl);
	struct patches menu = { .f = &font, .h = 1080, .ctl = ctl };
	patches_focus(&k.p, false, 0);
	ok &= patches_sync(&menu, &k.src, "SAMPLE");
	patches_focus(&menu, false, 0);
	ok &= !patches_sync(&k.p, &k.src, "SAMPLE");
	ok &= patches_nav(&menu, -1, 0, false, false) == PTN_MOVED && !patches_sync(&menu, &k.src, "SAMPLE");
	ok &= !strncmp(k.p.v.r[0].val, "1080p", 5) && patches_sync(&k.p, &k.src, "SAMPLE") && !strncmp(k.p.v.r[0].val, "1440p", 5);
	ok &= k.p.v.r[0].on && !patches_sync(&k.p, &k.src, "SAMPLE");
	k.s.r[0].unsaved = true;        /* the disk's answer, a second later */
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && !strncmp(k.p.v.say[0], "The last changes", 16);
	/* the rows in another order: the first one last, so row 14 is at 13; and a category's focus stays one */
	patches_focus(&k.p, false, 14);
	const struct psm_row first = k.s.r[0];
	memmove(k.s.r, k.s.r + 1, 23 * sizeof first);
	k.s.r[23] = first;
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && !strcmp(k.p.at_id, "p14") && !k.p.rail && in_view(&k.p.v);
	patches_focus(&k.p, true, 1);
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && k.p.rail && k.p.cat == 1 && k.p.at == k.p.cat0[1];
	/* a category whose first patches are gone, and fewer rows: the focus stays on it */
	k.s.n = 20;
	memmove(k.s.r + 11, k.s.r + 13, 7 * sizeof first);
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && k.p.rail && k.p.cat == 1 && !strcmp(k.p.at_cat, "Shadows");
	patches_focus(&k.p, false, 19);
	k.s.n = 3;
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && k.p.n == 3 && k.p.at < 3 && k.p.cat < k.p.ncat;
	patches_free(&menu);
	kit_free(&k);
	return ok;
}

/* The rows change after the last turn and before an input: it acts on the row that was focused, or on none. */
static bool late_rows(unsigned ctl)
{
	struct kit k;
	bool ok = kit_make(&k, 24, true, ctl);
	patches_focus(&k.p, false, 14);
	const struct psm_row first = k.s.r[0];
	memmove(k.s.r, k.s.r + 1, 23 * sizeof first);
	k.s.r[23] = first;
	k.s.gen++;
	const unsigned a = k.s.r[13].v, b = k.s.r[14].v;        /* p14, p15 */
	ok &= patches_nav(&k.p, 0, 0, false, true) == PTN_MOVED && k.s.r[13].v != a && k.s.r[14].v == b;
	ok &= !strcmp(k.p.at_id, "p14") && !patches_sync(&k.p, &k.src, "SAMPLE");
	unsigned sum = 0, now = 0;
	snprintf(k.s.r[13].id, sizeof k.s.r[13].id, "new");     /* p14 is gone: the press is for no row */
	k.s.gen++;
	for (unsigned i = 0; i < 24; i++)
		sum += k.s.r[i].v;
	ok &= patches_nav(&k.p, 0, 0, false, true) == PTN_MOVED;
	for (unsigned i = 0; i < 24; i++)
		now += k.s.r[i].v;
	ok &= now == sum;
	patches_turn(&k.p);
	k.s.gen++;                      /* the stick at rest: the change still shows */
	ok &= patches_stick(&k.p, ARIEL_PAD_STICK_REST, 0, MS) && !patches_stick(&k.p, ARIEL_PAD_STICK_REST, 0, 2 * MS);
	kit_free(&k);
	return ok;
}

static enum hm_event press(struct home_menu *m, uint32_t b, uint64_t *t)
{
	const enum hm_event e = hm_buttons(m, b, *t += 10 * MS);
	hm_buttons(m, 0, *t += 10 * MS);
	return e;
}

/* The menu open on Resume: the focus into the Patches group's rows, by the rail (the last group). */
static bool goto_patches(struct home_menu *m, uint64_t *t)
{
	press(m, ARIEL_PAD_BUTTON_LEFT, t);
	while (press(m, ARIEL_PAD_BUTTON_DOWN, t) == HM_EV_FOCUS)
		;
	press(m, ARIEL_PAD_BUTTON_RIGHT, t);
	return m->view == HM_MENU && m->group == HM_GROUP_PATCHES && !m->rail && m->focus == HM_ROW_PATCHES;
}

static bool entry_menu(bool forced)
{
	struct kit k, none;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 200, true, 0);
	kit_make(&none, 0, true, 0);
	hm_init(&m, "Sample", 0);
	hm_home(&m, false, t);
	hm_patches_load(&m, &none.p, &none.src, "SAMPLE");
	ok &= hm_row_on(&m, HM_ROW_PATCHES) == forced;
	ok &= hm_patches_load(&m, &k.p, &k.src, "SAMPLE") && hm_row_on(&m, HM_ROW_PATCHES);
	ok &= goto_patches(&m, &t);
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_FOCUS && m.view == HM_PATCHES && !m.ptv.rail && m.ptv.r[0].on;
	/* down held 1 s: the press, one after 400 ms, then every 120 ms (400, 520 .. 1000): 7 rows */
	const uint64_t t0 = t += 10 * MS;
	for (; t <= t0 + 1000 * MS; t += 10 * MS)
		hm_buttons(&m, ARIEL_PAD_BUTTON_DOWN, t);
	ok &= k.p.at == 7 && m.ptv.r[7 - m.ptv.r0].on;
	hm_buttons(&m, 0, t);
	/* the same over Home, where a frame may bring no new state */
	struct ho_title open = { true, true, true, true, 0 };
	const uint32_t dn = ARIEL_PAD_BUTTON_UP;
	m.where = HM_OVER_HOME;
	struct ho_in in = { .states = &dn, .n = 1 };
	ho_step(&m, &open, &in, t += 10 * MS);
	in.n = 0;
	const struct ho_out o = ho_step(&m, &open, &in, t += 450 * MS);
	ok &= o.ev == HM_EV_FOCUS && o.busy && k.p.at == 5;
	hm_buttons(&m, 0, t += MS);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	ok &= m.view == HM_PATCHES && m.ptv.rail && press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS &&
	      m.view == HM_MENU && m.focus == HM_ROW_PATCHES;
	/* the rows go while the screen is open: back to the menu, no row */
	press(&m, ARIEL_PAD_BUTTON_CROSS, &t);
	k.s.n = 0;
	ok &= hm_patches_load(&m, &k.p, &k.src, "SAMPLE") && m.view == HM_MENU && !hm_row_on(&m, HM_ROW_PATCHES) &&
	      m.focus == HM_ROW_RESUME;
	kit_free(&k);
	kit_free(&none);
	return ok;
}

static void group_open(struct home_menu *m, struct kit *k, unsigned ctl, uint64_t *t)
{
	static struct notif_store store;
	hm_init(m, "Sample", 0);
	m->ctl = ctl;
	m->nstore = &store;
	hm_home(m, false, *t += MS);
	hm_patches_load(m, &k->p, &k->src, "SAMPLE");
}

/* Several categories: their rows in the menu's own copy (name, count, changed), in patches.h's order; Left the rail;
 * Cross the screen on that category; back to the categories, then the row of the category it was left on; Up on the first the bell
 * (HM_CTL_CAT_FIRST). */
static bool group_cats(unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 40, false, 0);
	group_open(&m, &k, ctl, &t);
	ok &= goto_patches(&m, &t) && m.ptv.many && m.ptv.ng == 4 && m.ptv.g[0].cur;
	for (unsigned c = 0; c < m.ptv.ng; c++) {
		unsigned ch = 0;
		for (unsigned i = 12 * c; i < 12 * c + 12 && i < 40; i++)
			ch += k.s.r[i].v != k.s.r[i].def;
		ok &= !strcmp(m.ptv.g[c].name, psm_cats[c]) && m.ptv.g[c].n == (c < 3 ? 12u : 4u) && m.ptv.g[c].changed == ch;
	}
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_FOCUS && m.rail && m.group == HM_GROUP_PATCHES;
	press(&m, ARIEL_PAD_BUTTON_RIGHT, &t);
	ok &= press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_FOCUS && m.bell && press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && !m.bell;
	ok &= press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.ptv.g[1].cur && press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_NONE;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_FOCUS && m.view == HM_PATCHES && m.ptv.c[1].cur;
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_MENU && m.group == HM_GROUP_PATCHES;
	ok &= !m.rail && m.ptv.g[2].cur && !m.ptv.g[0].cur;
	kit_free(&k);
	return ok;
}

/* A category opened from the menu: the focus on its first patch, seen in the copy the drawing reads, no value stepped; Circle
 * the categories, on it; Circle again the menu, on its row. The page's own way in stays on the categories
 * (HM_CTL_CAT_NAME). */
static bool open_first(unsigned ctl)
{
	bool ok = true;
	for (unsigned c = 0; c < 4; c++) {
		struct kit k;
		struct home_menu m;
		uint64_t t = 0;
		unsigned v[40], moved = 0;
		ok &= kit_make(&k, 40, false, 0);
		group_open(&m, &k, ctl, &t);
		ok &= goto_patches(&m, &t);
		for (unsigned i = 0; i < c; i++)
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		for (unsigned i = 0; i < 40; i++)
			v[i] = k.s.r[i].v;
		ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_FOCUS && m.view == HM_PATCHES;
		ok &= !m.ptv.rail && m.ptv.c[c].cur && m.ptv.r[0].on && !m.ptv.r0 && k.p.at == 12 * c;
		ok &= !strcmp(m.ptv.head[0], k.s.r[12 * c].name);
		ok &= press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_PATCHES && m.ptv.rail && m.ptv.c[c].cur;
		ok &= press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_MENU && !m.rail && m.ptv.g[c].cur;
		for (unsigned i = 0; i < 40; i++)
			moved += v[i] != k.s.r[i].v;
		ok &= !moved;
		patches_open(&k.p);             /* the page's */
		ok &= k.p.rail;
		kit_free(&k);
	}
	return ok;
}

/* One category: its patches in HM_MENU; Cross and Left / Right the values, stopping at the first; a direction held repeats
 * and stops at the top, a press there is the bell; the right stick the note; Circle the rail (HM_CTL_ONE_SCREEN). */
static bool group_one(unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 12, false, 0);
	group_open(&m, &k, ctl, &t);
	ok &= goto_patches(&m, &t) && !m.ptv.many && m.ptv.r[0].on && k.s.r[0].v == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_FOCUS && m.view == HM_MENU && k.s.r[0].v == 1;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_FOCUS && k.s.r[0].v == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_NONE && !m.rail;
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= k.p.at == 2 && hm_stick(&m, 255, 0, t += 10 * MS) && m.ptv.line == 1;
	for (const uint64_t t0 = t += 10 * MS; t <= t0 + 1000 * MS; t += 10 * MS)
		hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t);
	ok &= k.p.at == 0 && !m.bell;
	hm_buttons(&m, 0, t);
	ok &= press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_FOCUS && m.bell;
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_MENU && m.rail && m.group == HM_GROUP_PATCHES;
	ok &= !hm_stick(&m, 255, 0, t += 10 * MS);
	kit_free(&k);
	return ok;
}

/* Where the launcher saves the choices: hm_patches_up holds on one category's rows and ends with each way out of them
 * (Circle, the bell, L1, Home); with several, it holds on their screen alone, L1 / R1 doing nothing there
 * (HM_CTL_SAVE_SCREEN). */
static bool save_edge(unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 12, false, 0);
	group_open(&m, &k, ctl, &t);
	ok &= !hm_patches_up(&m) && goto_patches(&m, &t) && hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	ok &= m.rail && !hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_RIGHT, &t);
	ok &= hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_UP, &t);
	ok &= m.bell && !hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= press(&m, ARIEL_PAD_BUTTON_R1, &t) == HM_EV_NONE && k.p.at == 1 && hm_patches_up(&m);     /* the last group */
	ok &= press(&m, ARIEL_PAD_BUTTON_L1, &t) == HM_EV_FOCUS && m.group == HM_GROUP_HUD && !m.rail && !hm_patches_up(&m);
	ok &= press(&m, ARIEL_PAD_BUTTON_R1, &t) == HM_EV_FOCUS && m.group == HM_GROUP_PATCHES && m.ptv.r[0].on && hm_patches_up(&m);
	hm_home(&m, false, t += MS);
	ok &= m.view == HM_CLOSED && !hm_patches_up(&m);
	kit_free(&k);
	ok &= kit_make(&k, 40, false, 0);
	group_open(&m, &k, ctl, &t);
	ok &= goto_patches(&m, &t) && !hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_CROSS, &t);
	ok &= m.view == HM_PATCHES && hm_patches_up(&m);
	ok &= press(&m, ARIEL_PAD_BUTTON_L1, &t) == HM_EV_NONE && press(&m, ARIEL_PAD_BUTTON_R1, &t) == HM_EV_NONE;
	ok &= m.view == HM_PATCHES && hm_patches_up(&m);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);         /* the categories, still the screen */
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	ok &= m.view == HM_MENU && !hm_patches_up(&m);
	kit_free(&k);
	return ok;
}

/* The focus on the third patch of one category, and the patches become two categories, seen by the press meant for it: no
 * value steps, no screen opens; the focus is on that patch's category. One again under the screen: the group's rows. All
 * gone with the focus in the rail: Resume, and that press does nothing (HM_CTL_NOT_LOST). */
static bool group_changes(unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	unsigned v[12], moved = 0;
	bool ok = kit_make(&k, 12, false, 0);
	group_open(&m, &k, ctl, &t);
	ok &= goto_patches(&m, &t);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	for (unsigned i = 2; i < 12; i++)
		snprintf(k.s.r[i].cat, sizeof k.s.r[i].cat, "Shadows");
	k.s.gen++;
	for (unsigned i = 0; i < 12; i++)
		v[i] = k.s.r[i].v;
	press(&m, ARIEL_PAD_BUTTON_CROSS, &t);
	for (unsigned i = 0; i < 12; i++)
		moved += v[i] != k.s.r[i].v;
	ok &= !moved && m.view == HM_MENU && m.group == HM_GROUP_PATCHES && !m.rail && m.ptv.many && m.ptv.g[1].cur;
	patches_turn(&k.p);
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_FOCUS && m.view == HM_PATCHES;    /* drawn: it acts again */
	ok &= !m.ptv.rail && k.p.at == 2;
	for (unsigned i = 0; i < 2; i++)
		snprintf(k.s.r[i].cat, sizeof k.s.r[i].cat, "Shadows");
	k.s.gen++;
	ok &= hm_patches_load(&m, &k.p, &k.src, "SAMPLE") && m.view == HM_MENU && m.group == HM_GROUP_PATCHES;
	ok &= !m.rail && !m.ptv.many && m.ptv.r[2].on;
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	k.s.n = 0;
	k.s.gen++;
	ok &= m.rail && hm_patches_load(&m, &k.p, &k.src, "SAMPLE") && m.group == HM_GROUP_GAME && !m.rail && m.focus == HM_ROW_RESUME;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_NONE && m.view == HM_MENU;
	kit_free(&k);
	return ok;
}

/* ---- the Patches group's look (the author, 2026-12-29) ---- */

enum { LW = 1920, LH = 1080 };
static uint32_t look_a[LW * LH], look_b[LW * LH];        /* the drawing judged, what is expected over the veil */
static struct canvas look_canvas(uint32_t *px) { return (struct canvas){ .px8 = px, .pitch8 = LW, .w = LW, .h = LH, .font = &font }; }
static const struct hmd_grid look_g = { 0, LH };
static struct cv_rgba look_tok(struct ui_tok t) { return hmd_tok(t, 1.0f); }
static void look_draw(const struct home_menu *m)
{
	struct canvas c = look_canvas(look_a);
	memset(look_a, 0, sizeof look_a);
	cv_text_reset(&c);
	home_menu_draw(&c, m, &ui_themes[UI_AURORA], 0);
}
static struct canvas look_veil(void)
{
	struct canvas c = look_canvas(look_b);
	const struct cv_rgba veil = hmd_tok(ui_themes[UI_AURORA].deep, 0.80f);
	memset(look_b, 0, sizeof look_b);
	cv_text_reset(&c);
	cv_fill(&c, 0, 0, LW, LH, &veil);
	return c;
}
static bool look_same(int x0, int y0, int x1, int y1)
{
	for (int y = y0; y < y1; y++)
		if (memcmp(&look_a[y * LW + x0], &look_b[y * LW + x0], (size_t)(x1 - x0) * 4))
			return false;
	return true;
}
static bool look_panel(const char *head, const char *note)
{
	struct canvas c = look_veil();
	hmd_panel(&c, &look_g, head, note, &ui_themes[UI_AURORA]);
	return look_same(SET_PREV_X - 10, SET_PREV_Y - 10, LW, SET_PREV_Y + SET_PREV_H + 10);
}
static bool look_hints(const char *back, const char *ok)
{
	struct canvas c = look_veil();
	const struct hmd_hint hs[2] = { { PROMPT_BACK, back }, { PROMPT_OK, ok } };
	hmd_hints(&c, &look_g, hs, 2, &ui_themes[UI_AURORA]);
	return look_same(900, UI_HINT_Y - 10, LW, LH);
}

/* Three categories of 10, 1 and 1: each row's name (the second's cut before its count), count and chevron; the panel's
 * sentence. ctl: the count expected where a chevron 12 px further would put it. */
static bool look_cats(unsigned ctl)
{
	static const char wide[] = "Shadows of small plants, rocks and everything far away";
	static const char *const note[3] = { "10 patches, 2 changed.", "1 patch, at its default.", "1 patch, 1 changed." };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct cv_rgba glass = look_tok(th->glass), line = look_tok(th->line), focus = look_tok(th->focus), ink = look_tok(th->ink),
	                     dim = look_tok(th->dim), ground = look_tok(th->ground);
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 12, false, 0);
	for (unsigned i = 0; i < 12; i++) {
		k.s.r[i].v = k.s.r[i].def + (i == 0 || i == 4 || i == 11 ? 1 : 0);
		k.s.r[i].why = PATCH_APPLIED;
		snprintf(k.s.r[i].cat, sizeof k.s.r[i].cat, "%s", i < 10 ? "Speed" : i == 10 ? wide : "Picture");
	}
	k.s.r[4].def = 0;
	k.s.r[4].v = 1;
	k.s.gen++;
	group_open(&m, &k, 0, &t);
	patches_turn(&k.p);
	ok &= goto_patches(&m, &t) && m.ptv.ng == 3;
	for (unsigned c = 0; c < 3; c++) {
		look_draw(&m);
		struct canvas e = look_veil();
		for (unsigned j = 0; j < 3; j++) {
			const unsigned r = (c + 1 + j) % 3;     /* the focused one last */
			const char *const num = r ? "1" : "10";
			const int y = SET_ROWS_Y + (int)r * 80, right = SET_ROWS_X + SET_ROW_W - 28, nx = right - 22 - (ctl ? 24 : 12) - cv_tw(&font, UI_BODY, num);
			char name[128];
			size_t n = strlen(wide);
			snprintf(name, sizeof name, "%s", r == 0 ? "Speed" : r == 1 ? wide : "Picture");
			while (r == 1 && SET_ROWS_X + 28 + cv_tw(&font, UI_BODY, name) > nx - 24)
				snprintf(name, sizeof name, "%.*s...", (int)--n, wide);
			ok &= r != 1 || n < strlen(wide);
			hmd_row(&e, &look_g, y, name, NULL, r == c, &glass, &line, &focus, &ink, &dim, &ground);
			cv_text(&e, UI_BODY, nx, ui_baseline(&font, UI_BODY, y + 16), num, r == c ? &ground : &dim);
			hmd_ps(&e, &look_g, PS_CHEV_R, right - 22, y + 25, r == c ? &ground : &dim);
		}
		ok &= look_same(SET_ROWS_X - 10, PTG_BOX_Y, SET_ROWS_X + SET_ROW_W + 10, 900) && look_hints("Back", "Select");
		struct canvas p = look_veil();          /* the long name wraps in the panel, whole */
		if (c == 1) {
			hmd_pt_panel(&p, &look_g, &m.ptv, th);
			char whole[256] = "";
			for (unsigned h = 0; h < m.ptv.nhead; h++)
				snprintf(whole + strlen(whole), sizeof whole - strlen(whole), "%s%s", h ? " " : "", m.ptv.head[h]);
			ok &= m.ptv.nhead > 1 && !strcmp(whole, wide) && m.ptv.nnote == 1 && !strcmp(m.ptv.note[0], note[1]) &&
			      look_same(SET_PREV_X - 10, SET_PREV_Y - 10, LW, SET_PREV_Y + SET_PREV_H + 10);
		} else
			ok &= look_panel(c ? "Picture" : "Speed", note[c]);
		press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	}
	kit_free(&k);
	return ok;
}

/* One category of 40: the first patch at the column's top, no heading; every row reached in its list's box with the next
 * one showing, no more scrolled than that needs; the page's screen and one of several categories keep the heading.
 * ctl: the heading's room kept in the menu. */
static bool look_one(unsigned ctl)
{
	const struct cv_rgba focus = look_tok(ui_themes[UI_AURORA].focus);
	struct kit k;
	struct home_menu m;
	uint64_t t = 0;
	bool ok = kit_make(&k, 40, false, 0);
	for (unsigned i = 0; i < 40; i++)
		snprintf(k.s.r[i].cat, sizeof k.s.r[i].cat, "Speed");
	k.s.gen++;
	k.p.from_page = ctl;
	group_open(&m, &k, 0, &t);
	patches_turn(&k.p);
	ok &= goto_patches(&m, &t) && !m.ptv.many && pt_row_y(&m.ptv, 0) == SET_ROWS_Y;
	look_draw(&m);
	struct canvas e = look_veil();
	hmd_row(&e, &look_g, SET_ROWS_Y, k.s.r[0].name, m.ptv.r[0].val, true, &focus, &focus, &focus, &focus, &focus, &(struct cv_rgba){ 7 / 255.0f, 20 / 255.0f, 28 / 255.0f, 1 });
	ok &= look_same(SET_ROWS_X - 10, PTG_BOX_Y, SET_ROWS_X + SET_ROW_W + 10, SET_ROWS_Y + 72) && look_hints("Back", "Change");
	for (unsigned i = 0; i < 40; i++) {
		const struct patch_view *v = &m.ptv;
		const int y = pt_row_y(v, i - v->r0), foot = 10 + (int)i * 80 + 72 + 10 + (i < 39 ? PTG_PEEK : 0);
		ok &= k.p.at == i && v->r[i - v->r0].on && y >= PTG_BOX_Y && y + 72 + (i < 39 ? PTG_PEEK : 0) <= PTG_BOX_Y + PTG_BOX_H;
		ok &= v->scroll == (foot > PTG_BOX_H ? foot - PTG_BOX_H : 0) && v->less == (v->scroll > 0) && v->more == (i < 38);
		press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	}
	k.p.from_page = true;
	patches_open(&k.p);
	ok &= pt_row_y(&k.p.v, 0) == SET_ROWS_Y + PTG_HEAD_H + SET_GAP;
	kit_free(&k);
	return ok;
}

/* The bell focused: its text in every group, the Patches' too, with one category and with several. The rail focused: the
 * group's first row's, for Patches what they are. ctl: the bell's focus not known to the drawing. */
static bool look_panels(unsigned ctl)
{
	bool ok = true;
	for (unsigned many = 0; many < 2; many++)
		for (unsigned g = 0; g < HM_GROUPS; g++) {
			static const unsigned first[HM_GROUPS] = { HM_ROW_RESUME, HM_ROW_RATE_CAP, HM_ROW_HUD, HM_ROW_PATCHES };
			struct kit k;
			struct home_menu m;
			uint64_t t = 0;
			ok &= kit_make(&k, many ? 40 : 12, false, 0);
			for (unsigned i = 0; i < k.s.n; i++) {   /* one short sentence for a category */
				k.s.r[i].v = k.s.r[i].def;
				k.s.r[i].why = PATCH_APPLIED;
			}
			k.s.gen++;
			group_open(&m, &k, 0, &t);
			m.cap_row = true;
			press(&m, ARIEL_PAD_BUTTON_LEFT, &t);
			for (unsigned i = 0; i < g; i++)
				press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
			ok &= m.rail && m.group == g;
			look_draw(&m);
			if (g != HM_GROUP_PATCHES)
				ok &= look_panel(hmd_row_names[first[g]], hmd_notes[first[g]]);
			else
				ok &= look_panel("Patches", "Optional changes tested for this game: more speed, or another picture.");
			ok &= look_hints("Back to game", "Select");
			press(&m, ARIEL_PAD_BUTTON_RIGHT, &t);
			press(&m, ARIEL_PAD_BUTTON_UP, &t);
			ok &= m.bell && m.group == g;
			m.bell = !ctl;
			look_draw(&m);
			ok &= look_panel(NLP_BELL_NAME, HMD_BELL_NOTE) && look_hints("Back to game", "Select");
			kit_free(&k);
		}
	return ok;
}

/* The three lists of patches: 0 the categories in the menu, 1 one category's patches in it, 2 the Patches screen. */
static bool list_open(unsigned list, struct kit *k, struct home_menu *m, uint64_t *t)
{
	bool ok = kit_make(k, list == 1 ? 12 : 40, false, 0);
	group_open(m, k, 0, t);
	ok &= goto_patches(m, t);
	if (list == 2)
		press(m, ARIEL_PAD_BUTTON_CROSS, t);
	return ok && m->view == (list == 2 ? HM_PATCHES : HM_MENU) && m->ptv.many == (list != 1);
}
static int list_y(const struct home_menu *m, unsigned list, unsigned r) { return list ? pt_row_y(&m->ptv, r) : pt_grow_y(&m->ptv, r); }

/* The focus on the first, then the second row of each list: the other rows have the panel's 1 px edge and the focused one
 * not; its ring's straight foot and head, 4 px each, are whole. ctl 1: a resting row without its edge; 2: the next row
 * painted after the focused one. */
static bool look_lists(unsigned ctl)
{
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct cv_rgba glass = look_tok(th->glass), line = look_tok(th->line), focus = look_tok(th->focus), ink = look_tok(th->ink),
	                     dim = look_tok(th->dim), ground = look_tok(th->ground);
	bool ok = true;
	for (unsigned n = 0; n < 6; n++) {
		const unsigned list = n / 2, at = n % 2, x = SET_ROWS_X;
		struct kit k;
		struct home_menu m;
		uint64_t t = 0;
		ok &= list_open(list, &k, &m, &t);
		if (at)
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		look_draw(&m);
		struct canvas e = look_veil(), a = look_canvas(look_a);
		uint32_t *const want = look_b;
		cv_fill(&e, 0, 0, 3, 1, &glass);        /* pixel 0 the edge, 1 the glass, 2 the focus */
		cv_fill(&e, 0, 0, 1, 1, &line);
		cv_fill(&e, 2, 0, 1, 1, &focus);
		for (unsigned r = 0; r < 3; r++) {
			const unsigned y = (unsigned)list_y(&m, list, r) + 36;
			if (ctl == 1 && r != at)
				look_a[y * LW + x] = look_a[y * LW + x + 1];
			ok &= look_a[y * LW + x] == want[r == at ? 2 : 0] && look_a[y * LW + x + 1] == want[r == at ? 2 : 1];
			ok &= look_a[y * LW + x + SET_ROW_W - 1] == want[r == at ? 2 : 0];
		}
		const int y = list_y(&m, list, at);
		if (ctl == 2)
			hmd_row(&a, &look_g, y + 80, "", NULL, false, &glass, &line, &focus, &ink, &dim, &ground);
		for (int d = 6; d < 10; d++)
			for (int i = SET_ROWS_X + 18; i < SET_ROWS_X + SET_ROW_W - 18; i++) {
				ok &= look_a[(y + 72 + d) * LW + i] == want[2];
				ok &= look_a[(y - 1 - d) * LW + i] == want[2];
			}
		kit_free(&k);
	}
	return ok;
}

/* No "title" in any string drawn of the patches in the menu: each list, the rail and the bell, each sentence at the panel's
 * foot (next start, at once, not applied for each reason, not saved, no room). The rows' own names and notes are the
 * source's: made-up ones, without the word. ctl: the page's sentences. */
static bool look_words(unsigned ctl)
{
	bool ok = true;
	unsigned foot = 0;
	for (unsigned n = 0; n < 2 * 3 + 6; n++) {
		const unsigned list = n < 6 ? n % 3 : 1, say = n < 6 ? 0 : n - 6;
		struct kit k;
		struct home_menu m;
		uint64_t t = 0;
		ok &= list_open(list, &k, &m, &t);
		k.p.from_page = ctl;
		struct psm_row *const r = &k.s.r[0];
		r->live = say == 5;
		k.s.open = say == 5;
		r->unsaved = say == 4;
		r->why = say == 1 ? PATCH_WHY_FILES : say == 2 ? PATCH_WHY_BOTH : say == 3 ? PATCH_WHY_OTHER : PATCH_APPLIED;
		k.s.gen++;
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		if (n >= 3 && n < 6 && list < 2)
			press(&m, list ? ARIEL_PAD_BUTTON_CIRCLE : ARIEL_PAD_BUTTON_LEFT, &t);
		nrec = 0;
		look_draw(&m);
		for (unsigned i = 0; i < nrec; i++)
			for (const char *s = rec[i]; *s; s++) {
				unsigned j = 0;
				while (j < 5 && tolower((unsigned char)s[j]) == "title"[j])
					j++;
				ok &= j < 5;
				foot += !strncmp(s, "game", 4);
			}
		kit_free(&k);
	}
	return ok && foot >= 6;
}

static bool entry_page(void)
{
	static struct settings set;
	static const unsigned char caps[1] = { 0 };
	struct kit k;
	bool ok = kit_make(&k, 13, false, 0);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .pact = PACT_OPT,
	                   .set = &set, .rate_cap = caps, .rate_n = 1 };
	struct set_opt o[PAGE_OPTS];
	ok &= page_opts(&s, 1, o) == 1;
	s.pt = &k.p;
	ok &= page_opts(&s, 1, o) == 2 && o[1].k == SET_ACT_PATCHES && !o[1].value[0];
	s.pt_title = 5;                 /* another title's rows are never this one's */
	ok &= page_opts(&s, 1, o) == 1;
	s.pt_title = 0;
	ui_nav(&s, 1, 0, 0, 0, false, true);
	ui_nav(&s, 1, 0, 1, 0, false, false);
	ok &= s.pmenu && s.pmsel == 1 && ui_nav(&s, 1, 0, 0, 0, false, true) == NAV_MOVED && s.ptop && k.p.rail;
	ok &= ui_nav(&s, 1, 1, 0, 0, false, false) == NAV_MOVED && !k.p.rail;
	ok &= ui_nav(&s, 1, 1, 0, 0, false, false) == NAV_MOVED && k.s.r[0].v == 1;
	ui_nav(&s, 1, 0, 0, 0, true, false);
	ok &= s.ptop && ui_nav(&s, 1, 0, 0, 0, true, false) == NAV_MOVED && !s.ptop && s.pmenu && s.pmsel == 1 && s.page;
	kit_free(&k);
	return ok;
}

/* The page's quads hold text s in style st with its pen at (x, baseline): its first drawn glyph's quad is there. */
static bool quad_text(const struct ui_list *l, unsigned st, int x, int base, const char *s)
{
	while (*s) {
		const struct afn_glyph *g = ui_glyph(&font, st, ui_utf8_next(&s));
		if (g && g->w) {
			for (unsigned i = 0; i < l->n; i++)
				if (!l->q[i].solid && l->q[i].x == x + g->xoff && l->q[i].w == g->w)
					if (l->q[i].y >= base + g->yoff && l->q[i].y <= base + g->yoff + g->h)
						return true;
			return false;
		}
		x += g ? g->advance : 0;
	}
	return true;
}

/* The canvas holds text s with its pen at (x, baseline): ink from its first glyph's left column to its last one's right,
 * the ground alone 3 px before and after. */
static bool canvas_text(const uint32_t *a, unsigned W, unsigned st, int x, int base, const char *s)
{
	const char *const s0 = s;
	int l = -1, r = -1, pen = x;
	while (*s) {
		const struct afn_glyph *g = ui_glyph(&font, st, ui_utf8_next(&s));
		if (g && g->w) {
			l = l < 0 ? pen + g->xoff : l;
			r = pen + g->xoff + (int)g->w;
		}
		pen += g ? g->advance : 0;
	}
	unsigned first = 0, last = 0, out = 0;
	for (int y = base - 24; y < base + 6; y++) {     /* an ascender's top to a descender's foot */
		const uint32_t *p = &a[(size_t)y * W], bg = p[l - 6];
		for (int k = 0; k < 4; k++) {
			first += p[l + k] != bg;
			last += p[r - 1 - k] != bg;
		}
		for (int k = 1; k < 4; k++)
			out += (p[l - k] != bg) + (p[r + k - 1] != bg);
	}
	if (!first || !last || out)
		printf("        \"%s\" at %d, %d: first %u, last %u, outside %u\n", s0, x, base, first, last, out);
	return first && last && !out;
}

/* What an input was for is gone when it comes: nothing is stepped, no other note moves. what 0: a category focused, and one
 * category left, over a title (24 rows to 12, then the same 24 in one); 1: the stick tilted, its row gone (12 rows,
 * one category: the focus goes to the first row). */
static bool late_gone(unsigned what, unsigned ctl)
{
	bool ok = true;
	for (unsigned way = 0; way < (what ? 1u : 2u); way++) {
		struct kit k;
		struct home_menu m;
		uint64_t t = MS;
		const unsigned n = what ? 12 : 24;
		unsigned v[24], moved = 0;
		ok &= kit_make(&k, n, true, ctl);
		hm_init(&m, "Sample", 0);
		hm_home(&m, false, t);
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		m.view = HM_PATCHES;
		patches_focus(&k.p, !what, what ? 5 : 1);
		if (what) {
			snprintf(k.s.r[5].id, sizeof k.s.r[5].id, "new");
			k.s.r[0].lng = true;            /* where the focus goes: a note with room to move */
		} else if (way)
			for (unsigned i = 0; i < 24; i++)
				snprintf(k.s.r[i].cat, sizeof k.s.r[i].cat, "Shadows");
		else {
			memmove(k.s.r, k.s.r + 12, 12 * sizeof k.s.r[0]);
			k.s.n = 12;
		}
		k.s.gen++;
		for (unsigned i = 0; i < n; i++)
			v[i] = k.s.r[i].v;
		if (what)
			ok &= hm_stick(&m, 255, 0, t += 10 * MS) && !k.p.line;
		else
			ok &= hm_buttons(&m, ARIEL_PAD_BUTTON_CROSS, t += 10 * MS) == HM_EV_FOCUS && !m.ptv.rail && !m.ptv.many;
		for (unsigned i = 0; i < n; i++)
			moved += v[i] != k.s.r[i].v;
		ok &= !moved;
		kit_free(&k);
	}
	return ok;
}

/* The focused row goes, and the same turn has a press for it after the screen's own sync (the page's order), or two presses
 * in one read (over Home): nothing is stepped until a turn has drawn the new focus. what 0 the page, 1 the page when every
 * row goes (Options, under the screen, gets nothing either), 2 over Home. */
static bool same_turn(unsigned what, unsigned ctl)
{
	static struct settings set;
	static const unsigned char caps[1] = { 0 };
	struct kit k;
	bool ok = kit_make(&k, 24, true, ctl);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .pact = PACT_OPT,
	                   .set = &set, .rate_cap = caps, .rate_n = 1, .pmenu = true, .pmsel = 1, .ptop = true };
	struct home_menu m;
	uint64_t t = MS;
	unsigned v[24], moved = 0;
	page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 0);
	patches_focus(&k.p, false, 14);
	s.pt_up = true;
	snprintf(k.s.r[14].id, sizeof k.s.r[14].id, "new");
	k.s.gen++;
	if (what == 1)
		k.s.n = 0;
	for (unsigned i = 0; i < 24; i++)
		v[i] = k.s.r[i].v;
	if (what < 2) {
		page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 0);
		ok &= s.ptop == !what;
		for (unsigned i = 0; i < 2; i++)
			ok &= ui_nav(&s, 1, 0, 0, 0, i, !i) == NAV_NONE;
		ok &= s.pmenu && s.page && s.ptop == !what;
	} else {
		static const uint32_t two[4] = { ARIEL_PAD_BUTTON_RIGHT, 0, ARIEL_PAD_BUTTON_CROSS, 0 };
		struct ho_title open = { true, true, true, true, 0 };
		struct ho_in in = { .states = two, .n = 4 };
		hm_init(&m, "Sample", 0);
		hm_home(&m, false, t);
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");    /* the loss seen here, as a sync before the presses */
		m.view = HM_PATCHES;
		m.where = HM_OVER_HOME;
		m.focus = HM_ROW_PATCHES;
		ho_step(&m, &open, &in, t += 10 * MS);
	}
	for (unsigned i = 0; i < 24; i++)
		moved += v[i] != k.s.r[i].v;
	ok &= !moved;
	if (what != 1) {                /* the next turn: an input acts again */
		if (what)
			patches_turn(&k.p);
		else
			page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 0);
		ok &= !k.p.lost && patches_nav(&k.p, 0, 1, false, false) == PTN_MOVED;
	}
	kit_free(&k);
	return ok;
}

/* The page as the launcher's loop runs it: after each turn the backdrop's plan tries every direction on copies of the state
 * (home.h ui_neighbours). A choice at rest stays, each value of each row, the last one too, and so does the focus; a press
 * right moves one value, up to the last, and it is still there turns later. */
static bool page_rests(unsigned ctl)
{
	static struct settings set;
	static const unsigned char caps[5] = { 0 };
	struct kit k;
	bool ok = kit_make(&k, 24, false, ctl);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .pact = PACT_OPT,
	                   .set = &set, .rate_cap = caps, .rate_n = 5, .pmenu = true, .pmsel = 1, .ptop = true, .lsel = 2 };
	unsigned nb[8];         /* five titles, the page's the third: the plan is that one alone */
	page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 2);
	ok &= k.p.ncat > 1 && k.p.rail;
	for (unsigned i = 0; i < 3; i++) {      /* the categories focused: not left for the rows */
		ok &= ui_neighbours(&s, 5, nb, 8) == 1 && nb[0] == 2;
		page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 2);
	}
	ok &= k.p.rail && k.p.cat == 0;
	for (unsigned at = 0; at < k.p.n; at++) {
		struct psm_row *const r = &k.s.r[k.p.ord[at]];
		patches_focus(&k.p, false, at);
		r->v = 0;
		for (unsigned v = 0; v < r->n; v++) {
			for (unsigned i = 0; i < 3; i++) {
				page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 2);
				const unsigned gen = k.p.gen;   /* a step there and back is one too many */
				ok &= ui_neighbours(&s, 5, nb, 8) == 1 && nb[0] == 2 && k.p.gen == gen;
			}
			ok &= r->v == v && k.p.at == at && !k.p.rail && s.ptop;
			if (v + 1 < r->n)
				ok &= ui_nav(&s, 5, 1, 0, 0, false, false) == NAV_MOVED;
		}
	}
	kit_free(&k);
	return ok;
}

/* The page's screen closed by the turn's own work before its input (the library read again): Back leaves nothing. */
static bool reread(unsigned ctl)
{
	static struct settings set;
	static const unsigned char caps[1] = { 0 };
	struct kit k;
	bool ok = kit_make(&k, 24, false, ctl);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .pact = PACT_OPT,
	                   .set = &set, .rate_cap = caps, .rate_n = 1, .pmenu = true, .pmsel = 1, .ptop = true, .pt_up = true };
	s.pmenu = s.ptop = false;
	page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 0);
	ok &= ui_nav(&s, 1, 0, 0, 0, true, false) == NAV_NONE && s.page;
	s.pt_up = s.ptop;               /* the next turn */
	page_patches_turn(&s, &k.p, &k.src, "SAMPLE", 0);
	ok &= ui_nav(&s, 1, 0, 0, 0, true, false) == NAV_MOVED && !s.page;
	kit_free(&k);
	return ok;
}

/* Over a title another thread draws: turns go by, the focus unseen, and a press does nothing until the state is drawn. */
static bool unseen(unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = MS;
	bool ok = kit_make(&k, 24, true, ctl);
	hm_init(&m, "Sample", 0);
	hm_home(&m, false, t);
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	m.view = HM_PATCHES;
	patches_focus(&k.p, false, 14);
	snprintf(k.s.r[14].id, sizeof k.s.r[14].id, "new");
	k.s.gen++;
	ok &= hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	patches_handed(&k.p, 7);
	const unsigned at = k.p.at;
	const bool rail = k.p.rail;
	const unsigned cat = k.p.cat;
	for (unsigned i = 0; i < 6; i++) {      /* three presses; a state handed for each, none drawn */
		patches_drawn(&k.p, 6);
		hm_buttons(&m, i & 1 ? 0 : ARIEL_PAD_BUTTON_DOWN, t += 10 * MS);
		patches_handed(&k.p, 8 + i);
	}
	ok &= k.p.at == at && k.p.cat == cat && k.p.rail == rail;
	patches_drawn(&k.p, 7);
	hm_buttons(&m, ARIEL_PAD_BUTTON_DOWN, t += 10 * MS);
	ok &= k.p.at != at;
	kit_free(&k);
	return ok;
}

/* The Home menu when every row goes: it falls back to its own rows, and the presses read with it, or before that is drawn, do
 * nothing there (Resume and Close game are among them). over_home: the menu over Home. A refusal said of a row that went
 * is not said of the next one. */
static bool all_gone(bool over_home, unsigned ctl)
{
	static const uint32_t in_one[6] = { ARIEL_PAD_BUTTON_DOWN, 0, ARIEL_PAD_BUTTON_DOWN, 0, ARIEL_PAD_BUTTON_CROSS, 0 };
	static const uint32_t back2[4] = { ARIEL_PAD_BUTTON_CIRCLE, 0, ARIEL_PAD_BUTTON_CIRCLE, 0 };
	bool ok = true;
	for (unsigned before = 0; before < 2; before++) {       /* 1: the loop saw them go in an earlier turn */
		struct kit k;
		struct home_menu m;
		uint64_t t = MS;
		ok &= kit_make(&k, 24, true, ctl);
		hm_init(&m, "Sample", 0);
		hm_home(&m, false, t);
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		m.view = HM_PATCHES;
		m.where = over_home ? HM_OVER_HOME : HM_OVER_TITLE;
		m.focus = HM_ROW_PATCHES;
		k.s.n = 0;
		k.s.gen++;
		if (before)
			hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		if (over_home) {
			struct ho_title open = { true, true, true, true, 0 };
			struct ho_in in = { .states = back2, .n = 4 };
			ho_step(&m, &open, &in, t += 10 * MS);
		} else
			for (unsigned i = 0; i < 6; i++)
				hm_buttons(&m, in_one[i], t += MS);
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		ok &= m.view == HM_MENU && m.focus == HM_ROW_RESUME;
		patches_turn(&k.p);
		hm_buttons(&m, ARIEL_PAD_BUTTON_DOWN, t += 10 * MS);
		ok &= m.focus != HM_ROW_RESUME;         /* drawn: it acts again */
		kit_free(&k);
	}
	return ok;
}
/* A direction held since before the focus went, the new one drawn at once (the launcher's order over Home: the loss found by
 * way 0 the load, 1 the held direction's own repeat, 2 the stick, 3 a new press, meant for the old focus; then the next turn): it does not go on. Pressed anew after
 * the loss, drawn or not, it repeats as ever. */
static bool held_gone(unsigned way, unsigned ctl)
{
	struct kit k;
	struct home_menu m;
	uint64_t t = MS;
	bool ok = kit_make(&k, 24, true, ctl);
	hm_init(&m, "Sample", 0);
	hm_home(&m, false, t);
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	m.view = HM_PATCHES;
	patches_focus(&k.p, false, 14);
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 10 * MS);
	ok &= k.p.at == 13;
	snprintf(k.s.r[13].id, sizeof k.s.r[13].id, "new");
	k.s.gen++;
	if (way == 1)
		hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 450 * MS);
	else if (way == 3) {
		hm_buttons(&m, 0, t += 10 * MS);
		hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 10 * MS);
	} else if (way == 2)
		hm_stick(&m, ARIEL_PAD_STICK_REST, 0, t += 10 * MS);
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	patches_turn(&k.p);
	patches_focus(&k.p, false, 8);          /* somewhere with room */
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 600 * MS);
	ok &= k.p.at == 8;
	hm_buttons(&m, 0, t += 10 * MS);
	/* lost again, over a title: pressed before the drawing, held on after it */
	snprintf(k.s.r[8].id, sizeof k.s.r[8].id, "new8");
	k.s.gen++;
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	patches_handed(&k.p, 5);
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 10 * MS);
	hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
	patches_drawn(&k.p, 5);
	patches_focus(&k.p, false, 8);
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 390 * MS);
	ok &= k.p.at == 8;
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 10 * MS);
	ok &= k.p.at == 7;
	hm_buttons(&m, ARIEL_PAD_BUTTON_UP, t += 120 * MS);
	ok &= k.p.at == 6;
	kit_free(&k);
	return ok;
}
static bool refused_gone(void)
{
	struct kit k;
	bool ok = kit_make(&k, 12, true, 0);
	patches_focus(&k.p, false, 1);
	k.s.no_mem = true;
	patches_nav(&k.p, -1, 0, false, false);
	ok &= k.p.refused;
	snprintf(k.s.r[1].id, sizeof k.s.r[1].id, "new");
	k.s.gen++;
	ok &= patches_sync(&k.p, &k.src, "SAMPLE") && strncmp(k.p.v.say[0], "The change could not", 20);
	kit_free(&k);
	return ok;
}

/* moved: the control, the strings looked for 3 px right */
static bool same_places(int moved)
{
	static struct ui_quad q[4][8192];
	struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { 0 } };
	const struct lib_geom g = lib_geom_for(1080);
	const struct title t = { .tile = -1 };
	struct kit k;
	bool ok = kit_make(&k, 200, true, 0);
	patches_focus(&k.p, false, 2);
	const struct patch_view *v = &k.p.v;
	patches_scene(&L, &font, &g, 1080, 0, &t, v, true, &ui_themes[UI_AURORA]);
	ok &= !L.over.overflow && !L.under.overflow && !L.img.overflow;
	for (unsigned i = 0; i + 1 < v->nr; i++)
		ok &= quad_text(&L.over, UI_BODY, SET_ROWS_X + SET_ROW_PAD_X + moved,
		                ui_baseline(&font, UI_BODY, pt_row_y(v, i) + SET_ROW_PAD_Y), v->r[i].name);
	for (unsigned i = 0; i < v->nnote; i++)
		ok &= quad_text(&L.over, UI_LABEL, pt_text_x() + moved,
		                ui_baseline(&font, UI_LABEL, v->note_y + (int)i * (int)ui_styles[UI_LABEL].line), v->note[i]);
	/* the Home menu's drawing: glyph pixels of the same strings where the page has them (a row's name in ink) */
	const unsigned W = 1920, H = 1080;
	uint32_t *a = calloc((size_t)W * H, sizeof *a);
	struct canvas c = { .px8 = a, .pitch8 = W, .w = W, .h = H, .font = &font };
	struct home_menu m;
	hm_init(&m, "Sample", 0);
	m.view = HM_PATCHES;
	m.ptv = *v;
	home_menu_draw(&c, &m, &ui_themes[UI_AURORA], 0);
	for (unsigned i = 0; i + 1 < v->nr; i++)
		ok &= canvas_text(a, W, UI_BODY, SET_ROWS_X + SET_ROW_PAD_X + moved,
		                  ui_baseline(&font, UI_BODY, pt_row_y(v, i) + SET_ROW_PAD_Y), v->r[i].name);
	for (unsigned i = 0; i < v->nnote; i++)
		ok &= canvas_text(a, W, UI_LABEL, pt_text_x() + moved,
		                  ui_baseline(&font, UI_LABEL, v->note_y + (int)i * (int)ui_styles[UI_LABEL].line), v->note[i]);
	/* past the list's box only the veil, whatever is scrolled */
	const uint32_t veil = a[(size_t)1040 * W + 700];
	for (int y = PTG_BOX_Y + PTG_BOX_H; y < UI_HINT_Y; y++)
		for (int x = SET_ROWS_X - 10; x < SET_ROWS_X + SET_ROW_W + 10; x++)
			ok &= a[(size_t)y * W + (unsigned)x] == veil;
	free(a);
	kit_free(&k);
	return ok;
}

static void png(const char *dir, const char *name, const uint32_t *px, unsigned W, unsigned H)
{
	/* over a plain stand-in picture (a grey-blue slope) */
	const size_t raw = ((size_t)W * 3 + 1) * H;
	uint8_t *r = malloc(raw), *z = NULL;
	uLongf zn = compressBound(raw);
	z = malloc(zn);
	for (unsigned y = 0; y < H; y++) {
		uint8_t *o = r + (size_t)y * (W * 3 + 1);
		*o++ = 0;
		for (unsigned x = 0; x < W; x++) {
			const uint32_t p = px[(size_t)y * W + x];
			const unsigned ia = 255 - (p >> 24), bg[3] = { 70 + 60 * y / H, 90 + 50 * x / W, 120 + 40 * y / H };
			for (unsigned k = 0; k < 3; k++)
				*o++ = (uint8_t)((p >> (16 - 8 * k) & 0xff) + bg[k] * ia / 255);
		}
	}
	compress2(z, &zn, r, raw, 6);
	char path[600];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
	FILE *f = fopen(path, "wb");
	if (f) {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
		fwrite(sig, 1, 8, f);
		const uint8_t hd[13] = { W >> 24, W >> 16 & 255, W >> 8 & 255, W & 255, H >> 24, H >> 16 & 255, H >> 8 & 255, H & 255, 8, 2, 0, 0, 0 };
		const struct { const char *t; const uint8_t *d; uint32_t n; } ch[3] = { { "IHDR", hd, 13 }, { "IDAT", z, (uint32_t)zn }, { "IEND", NULL, 0 } };
		for (unsigned k = 0; k < 3; k++) {
			uLong crc = crc32(0, (const Bytef *)ch[k].t, 4);
			if (ch[k].n)
				crc = crc32(crc, ch[k].d, ch[k].n);
			const uint8_t l[4] = { ch[k].n >> 24, ch[k].n >> 16 & 255, ch[k].n >> 8 & 255, ch[k].n & 255 },
			              e[4] = { crc >> 24 & 255, crc >> 16 & 255, crc >> 8 & 255, crc & 255 };
			fwrite(l, 1, 4, f);
			fwrite(ch[k].t, 1, 4, f);
			if (ch[k].n)
				fwrite(ch[k].d, 1, ch[k].n, f);
			fwrite(e, 1, 4, f);
		}
		fclose(f);
		printf("        %s\n", path);
	}
	free(r);
	free(z);
}

static void previews(const char *dir)
{
	static const struct { const char *name; unsigned n; int at; bool rail; unsigned w, h; } pv[] = {
		{ "menu-row", 1, -1, false, 1920, 1080 }, { "menu-one", 1, 0, false, 1920, 1080 },
		{ "menu-categories", 200, 1, true, 1920, 1080 }, { "menu-rows-long", 200, 2, false, 1920, 1080 },
		{ "menu-not-applied", 200, 3, false, 2560, 1080 }, { "menu-last-category", 200, 16, true, 2560, 1080 },
		{ "menu-scrolled", 200, 11, false, 1920, 1080 },
	};
	for (size_t i = 0; i < sizeof pv / sizeof pv[0]; i++) {
		struct kit k;
		struct home_menu m;
		uint64_t t = 0;
		kit_make(&k, pv[i].n, true, 0);
		hm_init(&m, "A sample title", 1);
		hm_home(&m, false, t);
		m.cap_row = true;
		hm_patches_load(&m, &k.p, &k.src, "SAMPLE");
		goto_patches(&m, &t);
		if (pv[i].at >= 0) {
			if (k.p.ncat > 1)
				press(&m, ARIEL_PAD_BUTTON_CROSS, &t);
			patches_focus(&k.p, pv[i].rail, (unsigned)pv[i].at);
			m.ptv = k.p.v;
		}
		uint32_t *px = calloc((size_t)pv[i].w * pv[i].h, sizeof *px);
		struct canvas c = { .px8 = px, .pitch8 = pv[i].w, .w = pv[i].w, .h = pv[i].h, .font = &font };
		home_menu_draw(&c, &m, &ui_themes[UI_AURORA], 0);
		png(dir, pv[i].name, px, pv[i].w, pv[i].h);
		free(px);
		kit_free(&k);
	}
}

int main(int argc, char **argv)
{
	size_t alen = 0, rlen = 0;
	char err[128] = "";
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err)) {
		printf("[FAIL] the font: font/ui.afn and font/ui.r8 (run from shell/ after make) %s\n", err);
		return 1;
	}
	font.atlas = raw;
	expect(reach(1, 0) && reach(12, 0) && reach(13, 0) && reach(200, 0) && reach(3000, 0),
	       "1, 12, 13, 200 and 3000 patches: each reached, in view, its category in the file's order");
	expect(steps(0), "left / right stop at the ends, confirm wraps; back to the categories, then out");
	expect(said(0), "next start, not applied, not saved, at once; nothing said when it is not known");
	expect(longest(0), "a 63-byte name and a 1023-byte note: in their places, every word reached");
	expect(reading(0), "the right stick: a line at once, then by the tilt; still at rest and at the ends");
	expect(entry_menu(false), "the Home menu: the row only with patches, its screen, a held direction, the rows gone");
	expect(group_cats(0), "the Patches group, several categories: a row for each with its counts, Cross the screen on it, back on the one left");
	expect(open_first(0), "a category opened from the menu: on its first patch; Circle the categories, then its row; the page's way in unchanged");
	expect(group_one(0), "one category: its patches are the group's rows, values, repeat and the note as on the screen; Circle the rail");
	expect(save_edge(0), "the choices are saved on leaving: one category's rows by Circle, the bell, L1 and Home; several, their screen");
	expect(group_changes(0), "one category become several, and back, and all gone: the focus lands, the press meant for what went does nothing");
	expect(look_cats(0), "the categories' rows: the name cut before the count, the chevron; the panel's name and sentence, one patch in the singular");
	expect(look_one(0), "one category's patches from the column's top with no heading, each reached in view; the page keeps its heading");
	expect(look_panels(0), "the panel: the bell's text in every group with the bell focused, the first row's with the rail focused, for Patches what they are");
	expect(look_lists(0), "the three lists of patches: a resting row's 1 px edge, the focused one's ring whole");
	expect(look_words(0), "no \"title\" in what the menu says of the patches");
	expect(entry_page(), "the title page: the item only for that title's patches, its screen, back on the item");
	expect(page_rests(0), "the page at rest, the backdrop's plan made each turn: every value of every row stays, the last one too");
	expect(two_screens(0), "two screens over one source: a step, a late failed save, another order");
	expect(late_rows(0), "rows changed just before an input: it acts on its own row, or on none");
	expect(late_gone(0, 0), "a category focused and only one left: the press steps nothing");
	expect(late_gone(1, 0), "the stick tilted and its row gone: no other note moves");
	expect(same_turn(0, 0) && same_turn(1, 0), "the page: a press in the turn the focused row, or every row, goes does nothing");
	expect(same_turn(2, 0), "over Home: two presses read at once, the row gone: nothing is stepped");
	expect(reread(0), "the library read again under the page's screen: that turn's Back does nothing, the next one's leaves");
	expect(unseen(0), "over a title: no press acts until the HUD's thread drew the new focus");
	expect(all_gone(false, 0) && all_gone(true, 0), "every row gone: the Home menu it falls back to takes no press until drawn");
	expect(held_gone(0, 0) && held_gone(1, 0) && held_gone(2, 0) && held_gone(3, 0), "a direction held since before the focus went does not go on; pressed anew it repeats");
	expect(refused_gone(), "a refused change is not said of another row");
	expect(same_places(0), "both drawings: the strings at the same places, nothing past the list's box");
	printf("== controls (each check must fail)\n");
	expect(!reach(200, PTC_NO_SCROLL), "control: a list that never scrolls is seen");
	expect(!steps(PTC_WRAP), "control: left / right wrapping is seen");
	expect(!steps(PTC_STOP), "control: confirm stopping at the last value is seen");
	expect(!steps(PTC_BACK_LEAVES), "control: back leaving from the rows is seen");
	expect(!said(PTC_NO_MARK), "control: a value not running yet with no mark is seen");
	expect(!longest(PTC_CUT_NOTE), "control: a note cut at its room is seen");
	expect(!reading(PTC_NO_DEAD), "control: a stick with no still zone is seen");
	expect(!two_screens(PTC_NO_GEN), "control: a screen that does not follow the source is seen");
	expect(!late_rows(PTC_LATE), "control: an input acting on the old rows is seen");
	expect(!late_gone(0, PTC_GONE), "control: a press for a category that steps a patch is seen");
	expect(!late_gone(1, PTC_GONE), "control: a tilt that moves another row's note is seen");
	expect(!same_turn(0, PTC_GONE) && !same_turn(1, PTC_GONE), "control: a page that acts on a row not yet drawn is seen");
	expect(!same_turn(2, PTC_GONE), "control: a second press on a row not yet drawn is seen");
	expect(!reread(PTC_GONE) && !unseen(PTC_UNSEEN), "control: a press before the new screen is drawn is seen");
	expect(!all_gone(false, PTC_GONE) && !all_gone(true, PTC_GONE), "control: a press on the menu fallen back to is seen");
	expect(!held_gone(0, PTC_GONE) && !held_gone(1, PTC_GONE) && !held_gone(2, PTC_GONE) && !held_gone(3, PTC_GONE), "control: a held direction that goes on is seen");
	expect(!page_rests(PTC_NEIGH), "control: the backdrop's plan stepping the real choice is seen");
	expect(!said(PTC_LIVE), "control: the page saying a change counts at once is seen");
	expect(!entry_menu(true), "control: the row wanted for a title without patches fails");
	expect(!group_cats(HM_CTL_CAT_FIRST), "control: back from the screen on the first category is seen");
	expect(!open_first(HM_CTL_CAT_NAME), "control: a category opened on its name is seen");
	expect(!group_one(HM_CTL_ONE_SCREEN), "control: a screen opened for one category is seen");
	expect(!save_edge(HM_CTL_SAVE_SCREEN), "control: one category's choices not saved on leaving is seen");
	expect(!group_changes(HM_CTL_NOT_LOST), "control: a press meant for a patch opening its new category is seen");
	expect(!look_cats(1), "control: the counts 12 px off are seen");
	expect(!look_one(1), "control: the heading's room kept over the menu's rows is seen");
	expect(!look_panels(1), "control: a row's text in the panel with the bell focused is seen");
	expect(!look_lists(1), "control: a resting row without its edge is seen");
	expect(!look_lists(2), "control: the next row painted over the ring's last 2 px is seen");
	expect(!look_words(1), "control: the page's sentences in the menu are seen");
	expect(!same_places(3), "control: the strings 3 px off are seen");
	if (argc == 3 && !strcmp(argv[1], "--png"))
		previews(argv[2]);
	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
