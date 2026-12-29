/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings' Package Installer and Installation Location: their drawing (launcher/pkg_draw.h), their place in Settings
 * (launcher/home.h's navigation and scene, launcher/settings.h's rows) and their pictures' cells (launcher/pkg_shapes.h), CPU only, on the
 * sample states (launcher/pkg_sample.h). The words and the rules are shell/pkg_screen_test's. Run from the repository root:
 *
 *   ./shell/pkg_draw_test      (make -C shell check)
 *
 * Every sample is drawn at 1920 and 2560. Each check has a control that must make it fail. The last line has the pictures' cost on this
 * machine: a figure, not a check. Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "launcher/home.h"
#include "launcher/pkg_sample.h"

#define H 1080
#define NQ 4096                         /* the launcher's (launcher.c MAX_QUADS) */
#define FOOT 954                        /* the rows' box ends; the hints begin at UI_HINT_Y */

static int fails, checks, controls, seen;
static bool bad;                        /* a control that is the test's own: the check's condition taken away */
static struct ui_font font;
static struct lib_geom geom;
static struct lib_atlas atlas;
static struct title t[1];
static struct sys_facts F;
static struct settings SET;
static struct pkg_sample M;
static struct pkd_pics P;
static struct pkd_view V;
static struct layers L;
static struct ui_list top;
static struct ui_quad *Q;

static void check(bool (*fn)(char *, size_t), const char *what, unsigned ctl, const char *name)
{
	char why[400] = "";
	pkd_ctl = 0;
	bad = false;
	const bool ok = fn(why, sizeof why);
	checks++;
	fails += !ok;
	printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", what, ok ? "" : ": ", ok ? "" : why);
	pkd_ctl = ctl;
	set_row_ctl = ctl == PKD_CTL_RING;
	bad = !ctl;
	why[0] = 0;
	const bool c = !fn(why, sizeof why);
	pkd_ctl = set_row_ctl = 0;
	bad = false;
	controls++;
	seen += c;
	printf("        control %s: %s (%s)\n", name, c ? "seen" : "NOT SEEN", why);
}
#define WANT(c, ...) do { if (!(c)) { snprintf(why, n, __VA_ARGS__); return false; } } while (0)

static void facts(bool loc)
{
	memset(&F, 0, sizeof F);
	F.loc_row = loc;
	F.power_can = true;
	F.disk_free = 303000000000ull;
	F.disk_total = 480000000000ull;
	snprintf(F.disk_fs, sizeof F.disk_fs, "ext4");
	F.ndrives = SET_DRIVES;
	for (unsigned i = 0; i < SET_DRIVES; i++)
		F.drive[i] = (struct set_drive){ .slot = i, .fs = "exFAT", .free = 612000000000ull, .total = 1000000000000ull };
	F.ssd = true;
	F.ssd_at = (struct set_drive){ .fs = "ext4", .free = 180400000000ull, .total = 500000000000ull };
	settings_build(&F, &SET);
}
static struct state base(void)
{
	return (struct state){ .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true, .set = &SET, .move_e = 1.0f, .pwr_can = true,
	                       .pkg_pics = &P };
}
static unsigned pics(struct state *s, unsigned *turns)
{
	unsigned cell[PKX_ROWS + 1], all = 0;
	bool more = true;
	for (*turns = 0; more && *turns < 20; ++*turns) {
		pkd_view_make(s, &V);
		all += pkd_pics_turn(&P, &V, &font, &geom, atlas.rgba, atlas.w, psm_icon, s->pkg == &M.in ? (const void *)&M : NULL, PSM_SIDE, cell, &more);
	}
	return all;
}
static struct state sample(const char *name)
{
	struct state s = base();
	unsigned turns;
	facts(true);
	if (!pkg_sample_set(&M, name, &s)) {
		printf("[FAIL] no sample %s\n", name);
		exit(1);
	}
	pkd_pics_drop(&P);
	pics(&s, &turns);
	s.pkg_ms = 700;
	return s;
}
static void lists(void)
{
	L = (struct layers){ { Q, 0, NQ, false, 0, 0 }, { Q + NQ, 0, NQ, false, 0, 0 }, { Q + 2 * NQ, 0, NQ, false, 0, 0 }, { Q + 3 * NQ, 0, NQ, false, 0, 0 } };
	top = (struct ui_list){ Q + 4 * NQ, 0, NQ, false, 0, 0 };
}
static void draw(const struct state *s, unsigned w)
{
	lists();
	scene_boot(&L, &top, &font, &geom, w, H, t, 0, s, &ui_themes[UI_AURORA]);
}
/* the page alone, for its quads; V is its view */
static bool page(const struct state *s, unsigned w)
{
	lists();
	if (!pkd_view_make(s, &V) || V.stor)
		return false;
	pkd_page(&L, &font, &geom, H, grid_ox(w, H), s, &V, &ui_themes[UI_AURORA]);
	return true;
}

/* the text s drawn whole: where its pen began (x, baseline), after `from` of L.over; -1: not there */
static int find(unsigned style, const char *s, int from, int *x, int *y, float ink[4])
{
	static struct ui_quad w[1024];
	struct ui_list want = { w, 0, 1024, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	for (unsigned i = (unsigned)(from < 0 ? 0 : from); want.n && i + want.n <= L.over.n; i++) {
		const struct ui_quad *const q = L.over.q + i;
		const int dx = q->x - w[0].x, dy = q->y - w[0].y;
		unsigned k = 0;
		while (k < want.n && q[k].x == w[k].x + dx && q[k].y == w[k].y + dy && q[k].u == w[k].u && q[k].v == w[k].v)
			k++;
		if (k == want.n) {
			*x = dx;
			*y = 100 + dy;
			if (ink)
				memcpy(ink, q->rgba, sizeof q->rgba);
			return (int)i;
		}
	}
	return -1;
}
static bool has(unsigned style, const char *s)
{
	int x, y;
	return !s[0] || find(style, s, 0, &x, &y, NULL) >= 0;
}
/* and with its line's top there; right: x is its end */
static bool at(unsigned style, const char *s, int x, int line, bool right)
{
	int px, py;
	for (int i = 0; (i = find(style, s, i, &px, &py, NULL)) >= 0; i++)
		if (px + (right ? ui_text_width(&font, style, s) : 0) == x && py == ui_baseline(&font, style, line))
			return true;
	return false;
}

/* ---- Settings ---- */

static bool words(char *why, size_t n)
{
	facts(!bad);
	const struct set_cat *const d = &SET.cat[SET.dbg_cat], *const st = &SET.cat[SET.store_cat];
	WANT(!strcmp(d->name, PKS_DEBUG) && d->n == 1 && !strcmp(d->row[SET.dbg_game_row].label, PKS_GAME) && !strcmp(d->row[0].note, PKS_GAME_NOTE),
	     "the category's words are not launcher/pkg_screen.h's");
	WANT(SET.ncat == 10 && SET.dbg_cat == SET.adv_cat + 1 && SET.power_cat == SET.dbg_cat + 1, "Debug Settings is not between Advanced and Power");
	WANT(set_cat_y(SET.ncat - 1) + set_pos().cat_h <= FOOT, "the tenth category ends at %d", set_cat_y(SET.ncat - 1) + set_pos().cat_h);
	WANT(set_row_y(st->n - 1) + PKD_LOC_H + set_pos().row_h + 10 <= FOOT, "Storage's last of %u rows ends at %d", st->n,
	     set_row_y(st->n - 1) + PKD_LOC_H + set_pos().row_h);
	return true;
}
static enum ui_nav_res key(struct state *s, int dx, int dy, int sh, bool back, bool ok, bool opt)
{
	s->pkg_opt = opt;
	const enum ui_nav_res r = ui_nav(s, 0, dx, dy, sh, back, ok);
	s->pkg_opt = false;
	return r;
}
#define OK(s)   key(s, 0, 0, 0, false, true, false)
#define BACK(s) key(s, 0, 0, 0, true, false, false)
static bool ways(char *why, size_t n)
{
	struct state s = sample("p03");
	s.srows = s.pkg_game = s.pks.open = false;
	if (bad)
		s.pkg = NULL;
	WANT(OK(&s) == NAV_MOVED && s.srows && OK(&s) == NAV_MOVED && s.pkg_game && !s.pks.open, "Debug Settings > Game does not open");
	WANT(OK(&s) == NAV_MOVED && s.pks.open && !s.pks.rows, "the installer does not open");
	WANT(key(&s, 0, 0, 1, false, false, false) == NAV_NONE || !s.pks.open, "a shoulder changes the section and leaves the page open");
	s = sample("p03");
	WANT(BACK(&s) == NAV_MOVED && !s.pks.rows && s.pks.open && BACK(&s) == NAV_MOVED && !s.pks.open && s.pkg_game && BACK(&s) == NAV_MOVED && !s.pkg_game &&
	     s.srows && BACK(&s) == NAV_MOVED && !s.srows, "back does not go up one page at a time");
	s = sample("p03");
	WANT(OK(&s) == NAV_MOVED && s.pks.ask == PKS_ASK_INSTALL, "confirm on a PS4 game does not ask");
	WANT(key(&s, 0, 0, 1, false, false, false) == NAV_NONE && s.pks.open && s.pks.ask && s.sec == SEC_SETTINGS, "a shoulder leaves an open question");
	WANT(key(&s, 0, 1, 0, false, false, false) == NAV_MOVED && OK(&s) == NAV_PKG && s.pks.act == PKS_ADD && !strcmp(s.pks.act_row.file, "cinder.pkg"),
	     "the question's Install is not handed over");
	s = sample("p03");
	WANT(key(&s, 0, 0, 0, false, false, true) == NAV_MOVED && s.pks.menu && key(&s, 0, 0, -1, false, false, false) == NAV_NONE && s.pks.menu,
	     "Options does not open, or a shoulder leaves it");
	s = sample("p03");
	WANT(key(&s, 0, 0, -1, false, false, false) == NAV_MOVED && s.sec != SEC_SETTINGS && !s.pks.open && !s.pkg_game, "a shoulder leaves the page open");
	return true;
}
static bool storage_ways(char *why, size_t n)
{
	struct state s = sample("p17");
	s.srows = false;
	SET.loc_row = !bad;
	WANT(OK(&s) == NAV_MOVED && pkg_loc_sel(&s), "Storage's rows do not begin on Installation Location");
	WANT(key(&s, 0, 1, 0, false, false, false) == NAV_MOVED && !s.sloc && !s.srow, "down does not go to the console's row");
	WANT(key(&s, 0, 1, 0, false, false, false) == NAV_MOVED && s.srow == 1 && key(&s, 0, -1, 0, false, false, false) == NAV_MOVED && !s.srow && !s.sloc,
	     "the storages' rows do not move as before");
	WANT(OK(&s) == NAV_MOVED && s.slist && !s.pkl.open && BACK(&s) == NAV_MOVED && !s.slist && !s.sloc, "confirm on the console's row does not open its titles");
	WANT(key(&s, 0, -1, 0, false, false, false) == NAV_MOVED && s.sloc && s.srows, "up does not go back to Installation Location");
	WANT(OK(&s) == NAV_MOVED && pkl_on(&s) && !s.slist, "confirm does not open the location's page");
	WANT(key(&s, 0, 1, 0, false, false, false) == NAV_MOVED && OK(&s) == NAV_PKG && !strcmp(s.pkl.pick.target, "usb0"), "a choice is not handed over");
	pkl_answer(&s.pkl, PKG_R_NONE);
	WANT(!pkl_on(&s) && pkg_loc_sel(&s), "the choice taken, the page does not go back to Storage's row");
	WANT(key(&s, 0, -1, 0, false, false, false) == NAV_MOVED && s.zone == ZONE_BAR, "up on the first row does not go to the bar");
	s = sample("z5");
	pkd_view_make(&s, &V);
	WANT(V.loc && !V.own && V.nl == 10 && V.lsel == 9 && V.ltop == 2, "the choices that do not fit are not scrolled");
	s = sample("p17b");
	WANT(OK(&s) == NAV_NONE && !s.pkl.open, "the page opens while the drives are looked at");
	return true;
}
/* no package track (--games): Settings as before, but for the category */
static bool without(char *why, size_t n)
{
	struct state s = sample("p02");
	facts(bad);
	if (!bad)
		s.pkg = NULL;
	draw(&s, 1920);
	WANT(has(UI_BODY, "Not available") && OK(&s) == NAV_NONE && !s.pks.open, "the installer's row opens something, or does not say why not");
	s = base();
	s.scat = SET.store_cat;
	s.srows = true;
	s.sloc = true;
	draw(&s, 1920);
	WANT(!has(UI_BODY, PKS_LOCATION) && at(UI_BODY, "Console storage", 548, 192, false), "Storage's rows moved");
	WANT(OK(&s) == NAV_MOVED && s.slist, "Storage's first row does not open its titles");
	return true;
}

/* ---- the drawing ---- */

static bool inside(char *why, size_t n)
{
	for (unsigned w = 1920; w <= 2560; w += 640)
		for (unsigned k = 0; k < PKS_NSAMPLES; k++) {
			struct state s = sample(pks_samples[k]);
			draw(&s, w);
			WANT(!L.over.overflow && !L.under.overflow && !L.img.overflow, "%s: a list full", pks_samples[k]);
			for (unsigned i = 0; i < L.over.n; i++) {
				const struct ui_quad *const q = &L.over.q[i];
				const int x = q->x - grid_ox(w, H), x1 = x + q->w, y1 = q->clip && q->cy1 < q->y + q->h ? q->cy1 : q->y + q->h;
				if (q->y < 170 || (x > 500 && q->y >= UI_HINT_Y))
					continue;
				WANT(y1 <= FOOT, "%s at %u: a letter at %d..%d, over the hints", pks_samples[k], w, q->y, y1);
				WANT(x < 500 ? x >= 123 && x1 <= 449 : x < 1264 ? x >= 547 && x1 <= 1213 : x >= 1318 && x1 <= 1793 && y1 <= 790,
				     "%s at %u: a letter at %d..%d, %d..%d", pks_samples[k], w, x, x1, q->y, y1);
			}
		}
	return true;
}
/* nothing of a page ends under the box's foot, but the hints */
static bool boxes(char *why, size_t n)
{
	for (unsigned k = 0; k < PKS_NSAMPLES; k++) {
		struct state s = sample(pks_samples[k]);
		if (!page(&s, 1920))
			continue;
		const struct ui_list *const l[2] = { &L.under, &L.img };
		for (unsigned j = 0; j < 2; j++)
			for (unsigned i = 0; i < l[j]->n; i++) {
				const struct ui_quad *const q = &l[j]->q[i];
				const int y1 = q->clip && q->cy1 < q->y + q->h ? q->cy1 : q->y + q->h;
				WANT(y1 <= FOOT || q->y >= UI_HINT_Y, "%s: a fill at %d..%d, x %d", pks_samples[k], q->y, y1, q->x);
			}
	}
	return true;
}
/* every text of the view is there whole; a name alone may be cut, only when it does not fit, and never into its value */
static bool whole(char *why, size_t n)
{
	for (unsigned k = 0; k < PKS_NSAMPLES; k++) {
		const char *const nm = pks_samples[k];
		struct state s = sample(nm);
		if (!page(&s, 1920))
			continue;
		for (unsigned i = V.e0; i < V.ne && i < V.e0 + PKD_ENTRIES; i++)
			WANT(has(UI_BODY, V.e[i].name) && has(UI_BODY, V.e[i].count), "%s: the entry %s %s", nm, V.e[i].name, V.e[i].count);
		WANT(has(UI_LABEL, V.head.note), "%s: the note \"%s\"", nm, V.head.note);
		WANT(has(UI_TITLE, V.head.text) || ui_text_width(&font, UI_TITLE, V.head.text) > 664 - (V.head.note[0] ? 60 : 0), "%s: the heading \"%s\"", nm, V.head.text);
		const unsigned from = V.sel - V.top;
		for (unsigned i = 0; i < V.nv; i++) {
			const struct pks_row *const r = &V.r[i];
			int x, y, x1 = 0;
			if (V.menu && (pkd_menu_up(&V) ? i + 1 == from : i == from + 1))        /* under the options; the one after it is there in part */
				continue;
			const int vw = ui_text_width(&font, UI_BODY, r->value), room = 1212 - 624 - (vw ? vw + PKD_NAME_GAP : 0);
			WANT(!vw || at(UI_BODY, r->value, 1212, PKD_LIST_Y + (int)i * PKD_PITCH + 28, true), "%s: row %u's value \"%s\"", nm, i, r->value);
			WANT(find(UI_BODY, r->name, 0, &x, &y, NULL) >= 0 || ui_text_width(&font, UI_BODY, r->name) > room, "%s: \"%.40s\" cut with room", nm, r->name);
			for (unsigned j = 0; j < L.over.n; j++) {
				const struct ui_quad *const q = &L.over.q[j];
				if (q->x >= 624 && q->x < 1212 - vw && q->y > PKD_LIST_Y + (int)i * PKD_PITCH && q->y < PKD_LIST_Y + (int)i * PKD_PITCH + 70 && q->x + q->w > x1)
					x1 = q->x + q->w;
			}
			WANT(!vw || x1 <= 1212 - vw - PKD_NAME_GAP + 2, "%s: row %u's name ends at %d, its value begins at %d", nm, i, x1, 1212 - vw);
		}
		for (unsigned i = 0; V.menu && i < PKS_OPTIONS; i++)
			WANT(has(UI_BODY, V.o[i].label) && has(UI_BODY, V.o[i].value), "%s: the option %s %s", nm, V.o[i].label, V.o[i].value);
		for (unsigned i = 0; V.ask && i < 2; i++)
			WANT(has(UI_BODY, V.answer[i]), "%s: the answer %s", nm, V.answer[i]);
		for (unsigned i = V.ltop; i < V.nl && i < V.ltop + PKL_VIEW + 1; i++)
			WANT(has(UI_BODY, V.l[i].name) && has(UI_BODY, V.l[i].value), "%s: the choice %s %s", nm, V.l[i].name, V.l[i].value);
		WANT(has(UI_LABEL, V.p.facts) && has(UI_LABEL, V.p.by) && has(UI_LABEL, V.p.pc), "%s: the panel's %s, %s, %s", nm, V.p.facts, V.p.by, V.p.pc);
		for (unsigned i = 0; i < V.p.nfact; i++)
			WANT(has(UI_LABEL, V.p.fact[i][0]) && at(UI_LABEL, V.p.fact[i][1], 1791, PKD_FOOT - 36 - (int)(V.p.nfact - 1 - i) * PKD_FACT_H, true),
			     "%s: the fact %s %s", nm, V.p.fact[i][0], V.p.fact[i][1]);
		static struct pkd_lay o;
		pkd_panel_lay(&font, H, &V.p, V.small, &o);
		for (unsigned i = 0; i < o.nl; i++)
			WANT(!strstr(o.line[i], "..."), "%s: the panel's text cut, \"%s\"", nm, o.line[i]);
		WANT(at(UI_LABEL, V.ok, 1824, UI_HINT_Y + 6, true) || !V.ok[0], "%s: the hint %s", nm, V.ok);
		WANT(!V.opts || has(UI_LABEL, "Options"), "%s: no Options hint", nm);
	}
	return true;
}
static bool questions(char *why, size_t n)
{
	struct state s = sample("p26");
	char cut[900];
	WANT(OK(&s) == NAV_MOVED && page(&s, 1920) && V.ask && !V.file && strlen(V.head.text) > 100, "no question about the long name");
	pkd_fit(&font, UI_TITLE, V.head.text, 664, "?", cut, sizeof cut);
	WANT(has(UI_TITLE, cut) && !strcmp(cut + strlen(cut) - 4, "...?"), "the long question ends in \"%s\"", cut + strlen(cut) - 4);
	return true;
}
/* the approved screens' places (captures/pkg: p03, p05, p11), measured there */
static bool places(char *why, size_t n)
{
	struct state s = sample("p05");
	draw(&s, 1920);
	WANT(at(UI_LABEL, PKS_LABEL, 124, 185, false) && at(UI_BODY, "USB drive 1", 124, 258, false) && at(UI_BODY, "11", 448, 258, true) &&
	     at(UI_BODY, "Console storage", 124, 334, false) && at(UI_BODY, "Queue", 124, 434, false) && at(UI_BODY, "2", 448, 434, true), "the left list");
	WANT(at(UI_TITLE, "USB drive 1", 548, 182, false), "the heading");
	WANT(at(UI_BODY, "Amber Coast", 624, 272, false) && at(UI_BODY, "Installing 33%", 1212, 272, true) && at(UI_BODY, "Cinder", 624, 584, false) &&
	     at(UI_BODY, "Fern", 624, 896, false), "the rows");
	WANT(at(UI_TITLE, "Amber Coast", 1321, 357, false) && at(UI_LABEL, "PS5 game \xc2\xb7 Version 1.00 \xc2\xb7 6.9 GB", 1321, 405, false) &&
	     at(UI_LABEL, "2.3 of 6.9 GB", 1321, 493, false) && at(UI_LABEL, "33%", 1791, 493, true) && at(UI_LABEL, "It goes on if you leave this page,", 1321, 545, false) &&
	     at(UI_LABEL, "USB drive 1", 1791, 707, true) && at(UI_LABEL, "Internal SSD", 1791, 747, true), "the panel");
	s = sample("p17");
	draw(&s, 1920);
	WANT(at(UI_BODY, PKS_LOCATION, 548, 192, false) && at(UI_BODY, "Console storage", 548, 296, false), "Storage's rows");
	return true;
}
static bool sizes(char *why, size_t n)
{
	for (unsigned i = 0; i < UI_NSTYLES; i++)
		WANT(ui_styles[i].px >= 28, "%s is %u px", ui_styles[i].name, ui_styles[i].px);
	struct state s = sample("p03");
	draw(&s, 1920);
	WANT(has(UI_BODY, "PS4 \xc2\xb7 21.6 GB") && has(UI_BODY, "Store package"), "a row's value is not in Body");
	return true;
}
/* the ring is drawn over the rows beside it, whole: of a package, a choice, an answer */
static bool ring(char *why, size_t n)
{
	float focus[4];
	ui_tok_rgba(ui_themes[UI_AURORA].focus, focus);
	for (unsigned k = 0; k < PKS_NSAMPLES; k++) {
		struct state s = sample(pks_samples[k]);
		if (!page(&s, 1920) || !(V.nv || V.nl || V.ask) || !V.rows || V.menu)
			continue;
		const int low = V.nv ? PKD_ROW_H : set_pos().row_h;
		const int y = PKD_LIST_Y + (int)(V.nv ? V.sel - V.top : V.nl ? V.lsel - V.ltop : V.asel) * (V.nv ? PKD_PITCH : low + SET_GAP);
		int first[2] = { -1, -1 };
		const struct ui_list *const l[2] = { &L.under, &L.img };
		for (unsigned j = 0; j < 2; j++)
			for (unsigned i = 0; i < l[j]->n; i++) {
				const struct ui_quad *const q = &l[j]->q[i];
				if (q->x + q->w <= 510 || q->x >= 1250 || q->y + q->h <= y - 10 || q->y >= y + low + 10)
					continue;
				const bool of = !memcmp(q->rgba, focus, sizeof focus);
				if (of && first[j] < 0)
					first[j] = (int)i;
				WANT(!of || (!q->clip && !q->mk), "%s: the ring is clipped", pks_samples[k]);
				WANT(of || first[j] < 0 || (q->y >= y && q->y + q->h <= y + low + 2), "%s: a fill at %d..%d is over the ring of the row at %d", pks_samples[k],
				     q->y, q->y + q->h, y);
			}
		WANT(first[0] >= 0 && first[1] >= 0, "%s: no ring", pks_samples[k]);
	}
	return true;
}
/* the same on Settings' other rows: each category's, and Power's question */
static bool ring_rest(char *why, size_t n)
{
	float focus[4];
	ui_tok_rgba(ui_themes[UI_AURORA].focus, focus);
	facts(true);
	for (unsigned c = 0; c <= SET.ncat; c++) {
		struct state s = base();
		s.scat = c < SET.ncat ? c : SET.power_cat;
		s.srows = true;
		if (c == SET.ncat)
			OK(&s);
		draw(&s, 1920);
		int first = -1;
		for (unsigned i = 0; i < L.under.n; i++) {
			const struct ui_quad *const q = &L.under.q[i];
			if (!memcmp(q->rgba, focus, sizeof focus) && q->w > 600 && q->h == PS_SROW_RING_W)
				first = q->y;                                   /* the ring's lines: the last is its foot */
			else
				WANT(first < 0 || q->w < 600 || q->y >= first + PS_SROW_RING_W || q->y + q->h <= first, "category %u: a fill at %d is over the ring's foot at %d", c,
				     q->y, first);
		}
		WANT(first > 0, "category %u: no ring", c);
	}
	return true;
}
/* the rows the options take the place of are not drawn, and the options stay over the hints */
static bool options(char *why, size_t n)
{
	struct state s = sample("p15b");
	WANT(page(&s, 1920) && V.menu && !has(UI_BODY, "Amber Night Pack") && has(UI_BODY, "Cinder"), "the rows under the options");
	WANT(at(UI_BODY, PKS_LOCATION, 549, 369, false) && at(UI_BODY, "Installing", 1211, 425, true), "the options' places");
	s = sample("z1");
	WANT(page(&s, 1920) && V.menu && pkd_menu_up(&V) != !!(pkd_ctl & PKD_CTL_LOW), "the last row's options do not open upwards");
	s = sample("p15");
	s.pks.menu = false;
	while (s.pks.list.row < 9)
		WANT(key(&s, 0, 1, 0, false, false, false) == NAV_MOVED, "the focus stops");
	key(&s, 0, 0, 0, false, false, true);
	WANT(page(&s, 1920) && V.menu && V.sel - V.top == 4 && pkd_menu_h() == 130, "row 9 is not the fifth in view");
	key(&s, 0, 0, 0, false, false, true);
	key(&s, 0, 1, 0, false, false, false);
	key(&s, 0, 0, 0, false, false, true);
	WANT(page(&s, 1920) && V.menu && V.sel == 10 && V.sel - V.top == 5, "the last row is not the sixth in view");
	for (unsigned i = 0; i < L.over.n; i++)
		WANT(L.over.q[i].y >= UI_HINT_Y || L.over.q[i].y + L.over.q[i].h <= FOOT, "the options' text at %d", L.over.q[i].y);
	for (unsigned i = 0; i < L.img.n; i++)
		WANT(L.img.q[i].y >= UI_HINT_Y || L.img.q[i].y + L.img.q[i].h <= FOOT, "the options' box ends at %d", L.img.q[i].y + L.img.q[i].h);
	return true;
}

/* what a list has at y0..y1 between the rows' edges, clipped there: whether something is seen in [a, b) */
static bool seen_in(int x0, int x1, int a, int b)
{
	const struct ui_list *const l[2] = { &L.under, &L.img };
	for (unsigned j = 0; j < 2; j++)
		for (unsigned i = 0; i < l[j]->n; i++) {
			const struct ui_quad *const q = &l[j]->q[i];
			const int y0 = q->clip && q->cy0 > q->y ? q->cy0 : q->y, y1 = q->clip && q->cy1 < q->y + q->h ? q->cy1 : q->y + q->h;
			if (q->x < x1 && q->x + q->w > x0 && y0 < b && y1 > a)
				return true;
		}
	return false;
}
/* a row that the options cover in part: the rest of it is there, and nothing of it under them */
static bool parts(char *why, size_t n)
{
	static const struct { const char *s, *name; int y0, y1; } of[] = { { "p15b", "Blue Harbor", 482, 548 }, { "p15c", "Drift Lines", 690, 756 },
		{ "z1", "harvest.exfat", 556, 622 }, { "p28", "harvest.exfat", 586, 652 } };
	for (unsigned k = 0; k < 4; k++) {
		struct state s = sample(of[k].s);
		int x, y, i;
		WANT(page(&s, 1920) && V.menu, "%s: no options", of[k].s);
		WANT((i = find(UI_BODY, of[k].name, 0, &x, &y, NULL)) >= 0 && L.over.q[i].clip && L.over.q[i].mk && L.over.q[i].cy0 <= of[k].y0 && L.over.q[i].cy1 >= of[k].y1 &&
		     (L.over.q[i].cy0 == of[k].y0 || L.over.q[i].cy1 == of[k].y1), "%s: %s is not drawn, or not cut at the options", of[k].s, of[k].name);
		WANT(seen_in(SET_ROWS_X, SET_ROWS_X + SET_ROW_W, of[k].y0 + 10, of[k].y1 - 10), "%s: a hole at %d..%d", of[k].s, of[k].y0, of[k].y1);
	}
	return true;
}
/* more entries, or more choices, than fit: a bar beside them, over the hints, and none when they fit */
static bool bars(char *why, size_t n)
{
	struct state s = sample("z2");
	WANT(page(&s, 1920) && V.ne == 10 && V.e0 == 1 && seen_in(PKD_LPOS_X, PKD_LPOS_X + PKD_POS_W, 300, 900) &&
	     !seen_in(PKD_LPOS_X, PKD_LPOS_X + PKD_POS_W, PKD_LIST_Y + PKD_LPOS_H, 1000), "no bar beside the left list with a drive over it");
	s = sample("p05");
	WANT(page(&s, 1920) && !seen_in(PKD_LPOS_X, PKD_LPOS_X + PKD_POS_W, 170, 1000), "a bar beside three entries");
	s = sample("z5");
	WANT(page(&s, 1920) && seen_in(PKD_POS_X, PKD_POS_X + PKD_POS_W, 300, 800), "no bar beside ten choices");
	s = sample("p18");
	WANT(page(&s, 1920) && !seen_in(PKD_POS_X, PKD_POS_X + PKD_POS_W, 170, 1000), "a bar beside six choices");
	return true;
}
/* the choices that do not fit: the heading in its place, whole rows, the focused one in view */
static bool choices(char *why, size_t n)
{
	struct state s = sample("z5");
	int x, y;
	WANT(page(&s, 1920) && at(UI_TITLE, PKS_LOCATION, 548, PKD_HEAD_Y, false), "the heading moved");
	WANT(at(UI_BODY, "USB drive 1 \xc2\xb7 exFAT", 548, PKD_LIST_Y + SET_ROW_PAD_Y, false) && !has(UI_BODY, "Internal SSD"), "the first row is not whole at its place");
	WANT(at(UI_BODY, PKS_GONE, 548, PKD_LIST_Y + 7 * 80 + SET_ROW_PAD_Y, false), "the last one is not the eighth");
	while (key(&s, 0, -1, 0, false, false, false) == NAV_MOVED && s.zone == ZONE_CONTENT && s.pkl.sel)
		;
	WANT(page(&s, 1920) && V.ltop == 0 && at(UI_BODY, "Console storage", 548, PKD_LIST_Y + SET_ROW_PAD_Y, false), "back at the first");
	const int i = find(UI_BODY, "USB drive 8 \xc2\xb7 exFAT", 0, &x, &y, NULL);
	WANT(i >= 0 && L.over.q[i].clip && L.over.q[i].mk, "the ninth does not fade");
	return true;
}
/* a file's name that does not fit in a question, nor in its panel: its extension is seen */
static bool file_end(char *why, size_t n)
{
	struct state s = sample("z4");
	WANT(page(&s, 1920) && V.file && V.p.file, "no question about a file");
	static struct pkd_lay o;
	char cut[900];
	pkd_panel_lay(&font, H, &V.p, V.small, &o);
	pkd_fit(&font, UI_TITLE, V.head.text, 664, pkd_end(V.head.text), cut, sizeof cut);
	WANT(has(UI_TITLE, cut) && strlen(cut) > 12 && !strcmp(cut + strlen(cut) - 5, ".pkg?") && strstr(cut, "w...w"), "the question: %s", cut);
	const char *const last = o.head[o.nh - 1];
	WANT(strlen(last) > 8 && !strcmp(last + strlen(last) - 4, ".pkg") && strstr(last, "w...w") && has(UI_TITLE, last), "the panel: %s", last);
	WANT(ui_text_width(&font, UI_TITLE, last) <= 470 && ui_text_width(&font, UI_TITLE, cut) <= 664, "wider than its column");
	WANT(!strcmp(pkd_end("a\xc3\xa9" "b"), "a\xc3\xa9" "b") && !strcmp(pkd_end("Long \xc3\xa9" "0123456789."), "\xc3\xa9" "0123456789."), "cut in a character: %s",
	     pkd_end("Long \xc3\xa9" "0123456789."));
	return true;
}
/* confirm on a row that opens a page: Open; the rail and the storages' rows as they were */
static bool opens(char *why, size_t n)
{
	static const struct { const char *s, *w; } of[] = { { "p02", "Open" }, { "p17", "Open" }, { "z12", "Open" }, { "p01", "Select" }, { "p17b", "" } };
	for (unsigned i = 0; i < 5; i++) {
		struct state s = sample(of[i].s);
		if (bad)
			s.srows = !s.srows;
		draw(&s, 1920);
		WANT(of[i].w[0] ? at(UI_LABEL, of[i].w, 1824, UI_HINT_Y + 6, true) : !has(UI_LABEL, "Open") && !has(UI_LABEL, "Select"), "%s: not \"%s\"", of[i].s, of[i].w);
	}
	struct state s = sample("p17");
	s.sloc = false;
	draw(&s, 1920);
	WANT(at(UI_LABEL, "Select", 1824, UI_HINT_Y + 6, true), "a storage's row changed");
	return true;
}
/* the library read again with no title left, under each section */
static bool emptied(char *why, size_t n)
{
	struct state s = sample("p05");
	s.sel = s.lsel = 3;
	s.marked = 2;
	library_emptied(&s);
	WANT(!s.sel && !s.lsel && s.marked == -1, "a title still has the focus");
	WANT(s.zone == ZONE_CONTENT && pkg_on(&s) && s.pks.rows, "the installer's page lost the focus");
	WANT(OK(&s) == NAV_MOVED && s.pks.ask == PKS_ASK_CANCEL, "its job cannot be cancelled");
	s = base();
	s.sec = SEC_LIBRARY;
	s.page = true;
	library_emptied(&s);
	WANT(s.zone == ZONE_BAR && !s.page, "the Library keeps a focus on nothing");
	return true;
}

/* ---- the pictures, and the still page ---- */

static unsigned asked;
static const uint8_t *count_icon(const void *ctx, int icon) { asked++; return psm_icon(ctx, icon); }
static bool budget(char *why, size_t n)
{
	struct state s = sample("p11");
	unsigned cell[PKX_ROWS + 1], turns = 0, m;
	bool more = true;
	pkd_pics_drop(&P);
	for (; more && turns < 20; turns++) {
		pkd_view_make(&s, &V);
		m = pkd_pics_turn(&P, &V, &font, &geom, atlas.rgba, atlas.w, count_icon, &M, PSM_SIDE, cell, &more);
		WANT(m <= PKD_PICS_TURN, "%u pictures in a turn", m);
	}
	WANT(turns == 4, "%u turns for the six pictures in view", turns);
	for (unsigned i = 0; i < V.nv; i++)
		WANT(V.r[i].icon < 0 || pkd_cell(&P, V.r[i].icon, 0) >= 0, "row %u has no picture", i);
	WANT(pkd_cell(&P, V.p.icon, PKX_BIG) == PKX_CELL_BIG, "the panel has no picture");
	asked = 0;
	WANT(!pkd_pics_turn(&P, &V, &font, &geom, atlas.rgba, atlas.w, count_icon, &M, PSM_SIDE, cell, &more) && !asked, "a still page asks for %u pictures", asked);
	const struct pkd_pics was = P;
	for (unsigned i = 0; i < 12; i++) {     /* the list goes down a row at a time */
		key(&s, 0, 1, 0, false, false, false);
		pkd_view_make(&s, &V);
		m = pics(&s, &turns);
		WANT(m <= 2 && turns <= 2, "%u pictures for one step, in %u turns", m, turns);
	}
	WANT(memcmp(&was, &P, sizeof P), "no picture changed");
	return true;
}
static bool cells(char *why, size_t n)
{
	const unsigned hs[] = { 720, 1080, 1440, 2160 };
	for (unsigned i = 0; i < 4; i++) {
		for (unsigned a = 0; a < PKX_NKINDS; a++)
			for (unsigned b = 0; b < a; b++) {
				unsigned ax, ay, bx, by;
				pkx_xy(a, hs[i], &ax, &ay);
				pkx_xy(b, hs[i], &bx, &by);
				const unsigned as = pkx_px(a, hs[i]) + (bad ? 40 : 0), bs = pkx_px(b, hs[i]);
				WANT(ax >= bx + bs + 1 || bx >= ax + as + 1 || ay >= by + bs + 1 || by >= ay + as + 1, "%u lines: regions %u and %u touch", hs[i], a, b);
			}
		const struct lib_geom g = lib_geom_for(hs[i]);
		WANT(pkx_h(hs[i]) <= g.tile, "%u lines: %u px in a row of %u", hs[i], pkx_h(hs[i]), g.tile);
	}
	return true;
}
static uint64_t sig(struct state *s) { pkd_view_make(s, &V); return pkd_sig(&V, &P); }
static bool still(char *why, size_t n)
{
	struct state s = sample("p11");
	struct copy_sweep c = { 0 };
	uint64_t a = sig(&s);
	M.r[2].state = PKG_ST_REFUSED;          /* a row that is not in view, and the list's place in memory */
	M.r[50].icon = 999;
	WANT(sig(&s) == a, "the page is drawn again for what is not on the screen");
	M.r[34].size *= 2;
	WANT(sig(&s) != a, "a new size is not seen");
	for (unsigned k = 0; k < PKS_NSAMPLES; k++) {
		s = sample(pks_samples[k]);
		a = sig(&s);
		WANT(sig(&s) == a, "%s: not the same twice", pks_samples[k]);
		key(&s, 0, 1, 0, false, false, false);
		const uint64_t b = sig(&s);
		key(&s, 0, -1, 0, false, false, false);
		WANT(b == a || !V.rows || sig(&s) != b, "%s: a move is not seen", pks_samples[k]);
	}
	s = sample("p05");
	a = sig(&s);
	M.q.job[0].done += 100000000;
	WANT(sig(&s) != a, "the bar's progress is not seen");
	a = sig(&s);
	pkd_pics_drop(&P);
	WANT(sig(&s) != a, "a picture that goes is not seen");
	s = sample("p03");
	pkd_view_make(&s, &V);
	WANT(!V.moves && !pkd_ms(&c, V.moves, 1000000000) && !pkd_ms(&c, V.moves, 1500000000), "the segment's time goes on with none");
	return true;
}
static bool moves(char *why, size_t n)
{
	struct state s = sample(bad ? "p12b" : "p13b");
	struct copy_sweep c = { 0 };
	pkd_view_make(&s, &V);
	pkd_ms(&c, V.moves, 1000000000);
	WANT(V.moves && pkd_ms(&c, V.moves, 1500000000) == 500, "the segment does not move");
	page(&s, 1920);
	const struct ui_quad *const q = L.under.q;
	const unsigned nq = L.under.n;
	int x0 = 0, w0 = 0;
	for (unsigned i = 0; i < nq; i++)
		if (q[i].y == PKD_LIST_Y + PKD_BAR_Y && q[i].h == PS_FBAR_D && q[i].w < 300)
			x0 = q[i].x, w0 = q[i].w;
	WANT(w0 > 100 && x0 >= 624 && x0 + w0 <= 1212, "the segment at %d, %d px", x0, w0);
	return true;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	char *p = NULL;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	rewind(f);
	if (n > 0 && (p = malloc((size_t)n)) && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	*len = p ? (size_t)n : 0;
	return p;
}
static double ms_now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}
static void cost(void)
{
	static uint8_t src[256 * 256 * 4];
	struct state s = sample("p11");
	memset(src, 128, sizeof src);
	double at = ms_now();
	for (unsigned i = 0; i < 50; i++)
		pkd_pic_put(atlas.rgba, atlas.w, &geom, PKX_CELL_BIG, src, 256);
	const double big = (ms_now() - at) / 50;
	at = ms_now();
	for (unsigned i = 0; i < 50; i++)
		pkd_pic_put(atlas.rgba, atlas.w, &geom, PKX_CELL, src, 256);
	const double row = (ms_now() - at) / 50;
	at = ms_now();
	for (unsigned i = 0; i < 200; i++)
		sig(&s);
	printf("the pictures from 256 px, on this machine: the panel's %.2f ms, a row's %.2f ms, a turn at most %.2f ms; the signature %.3f ms\n", big, row,
	       big > PKD_PICS_TURN * row ? big : PKD_PICS_TURN * row, (ms_now() - at) / 200);
}

int main(void)
{
	size_t al = 0, rl = 0;
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	char err[256];
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	geom = lib_geom_for(H);
	if (lib_atlas_build(&atlas, &geom, NULL, 0) || !(Q = calloc(5 * NQ, sizeof *Q)))
		return 1;

	check(words, "the category's words and place; ten categories and nine storages' rows fit over the hints", 0, "no-location");
	check(ways, "in and out of the pages; no shoulder under a question or Options; Install handed over", 0, "no-installer");
	check(storage_ways, "Storage: Installation Location over the storages' rows, which move and open as before", 0, "no-location");
	check(without, "with no installer: its row says so, Storage is as before", 0, "installer");
	check(inside, "every sample at 1920 and 2560: no letter outside its column", PKD_CTL_NARROW, "narrow");
	check(inside, "a name cut before its value's end", PKD_CTL_WIDE, "wide");
	check(inside, "the panel's text over its foot", PKD_CTL_TALL, "tall");
	check(boxes, "no fill under the rows' box; the seventh row fades there", PKD_CTL_FADE, "fade");
	check(inside, "the left list with every drive stays over the hints", PKD_CTL_LIST, "list");
	check(whole, "every text whole; a name cut only with no room, 20 px before its value", PKD_CTL_WIDE, "wide");
	check(questions, "a long name's question keeps its mark", PKD_CTL_Q, "q");
	check(places, "the approved places", PKD_CTL_SHIFT, "shift");
	check(sizes, "no style under 28 px; the rows' values in Body", PKD_CTL_SMALL, "small");
	check(ring, "the focused row's ring whole, over the rows beside it", PKD_CTL_RING, "ring");
	check(ring_rest, "the same on Settings' other rows and Power's question", PKD_CTL_RING, "ring");
	check(options, "the rows under Options not drawn; at the last row it opens upwards", PKD_CTL_UNDER, "under");
	check(parts, "a row that Options covers in part is seen beside it", PKD_CTL_HOLE, "hole");
	check(bars, "a bar beside the entries and the choices that do not fit", PKD_CTL_LPOS, "lpos");
	check(choices, "the choices that do not fit: the heading stays, whole rows, the last fades", PKD_CTL_HALF, "half");
	check(file_end, "a long file name's question and panel show its extension", PKD_CTL_END, "end");
	check(opens, "Open on the rows that open these pages", 0, "other-focus");
	check(emptied, "the library emptied: Settings keeps its page and its focus, the others go to the bar", PKD_CTL_EMPTIED, "emptied");
	check(options, "Options stays over the hints", PKD_CTL_LOW, "low");
	check(budget, "two rows' pictures or the panel's in a turn at most; none on a still page", PKD_CTL_ALL_PICS, "all-pics");
	check(cells, "the pictures' cells do not touch, 720 to 2160 lines", 0, "large");
	check(still, "drawn again for what is on the screen alone", PKD_CTL_SIG, "sig");
	check(still, "the segment's time stands while there is none", PKD_CTL_STILL, "still");
	check(moves, "Checking: the segment moves inside its bar", 0, "paused");
	cost();
	printf("pkg_draw_test: %d checks, %d failures, %d/%d controls seen\n", checks, fails, seen, controls);
	return fails || seen != controls;
}
