/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System's About: its rows, the contributors' list, the open-source projects' list and the
 * licence reader
 * (launcher/settings.h rows; launcher/about_screen.h state and rules; launcher/about_draw.h drawing; the data from the
 * samples of shell/about_samples.h in launcher/about.h's struct; DESIGN/screens.md "Settings, System (About)"), CPU only, run from the repository
 * root (the font and the sample texts LICENSE and shell/font/OFL.txt).
 *
 *   ./shell/about_test [--png DIR]      (make -C shell check)
 *
 * The scene is built as the launcher builds it (scene_boot) at 1920 x 1080 and 2560 x 1080; each input is followed by
 * the launcher loop's frame (home.h ui_neighbours: ui_nav on copies of the state). Checks (the places are the
 * prototype's CSS in design px, written here, not taken from the headers):
 *   1. the rows: System is Software "ArielOS · 0.4 (3a4b5c6d)", Contributors "Wellinator" (one contributor: the
 *      name; a chevron), Source code
 *      "github.com/Wellinator/project-ariel" (the full address; it does not fit the row, so it fades unfocused
 *      and slides focused: check 7; the note gives it whole), Graphics,
 *      Processor, Memory, Base system, Open-source software "5 projects"; the three drawn at their rows (x 548, the
 *      value right-aligned at 1212), Contributors and the last with the chevron. Control: the facts without the About data (the rows
 *      must then differ: the check reads the data). With the stand-in's samples (sample true) the panel's source
 *      line of Software and Open-source software reads "Sample data: the image does not carry it yet", never "Read
 *      from the board"; with sample false (main's data) it reads the board's. Control ABOUT_CTL_SAMPLE_AS_BOARD
 *   2. the navigation: X on Open-source software opens the list (Linux kernel focused, the header, every project's
 *      name and licence on its row, the hints Back and Select); down twice and X opens Mesa's text (its name as the
 *      header); back returns to the list on Mesa, back again to System's rows on Open-source software; Linux kernel and
 *      BusyBox (both GPL-2.0) each open their own text under their own name. Control ABOUT_CTL_BACK_RESETS
 *   3. the wrap: every line of both texts at most 664 px wide at 1080 lines (the column), no word lost or changed
 *      (the source's words in order). Controls: ABOUT_CTL_WRAP_WIDE (wrapped 120 px wider), and the checker fed the
 *      lines with one too-wide line
 *   4. the scroll: up at the top does nothing, down one line, R1 one page (17 lines, the reader's height), held down
 *      stops with the last line at the foot, L1 back one page; the lines drawn are the 17 from the top at 40 px steps
 *      from y 244 and no other. Controls ABOUT_CTL_NO_CLAMP, ABOUT_CTL_PAGE_PLUS
 *   5. the position bar: a 4 px track at x 1236 from 244, 680 tall; the thumb max(32, 680 x 17 / n) tall, at the top
 *      for line 0, its foot at the track's foot at the end, in between at the scroll's share (within 1 px). Control
 *      ABOUT_CTL_BAR_STILL
 *   6. the layout at 1920 and 2560: the reader's text inside its column (x 548..1212), the bar at 1236..1240, the
 *      list's rows and rings inside the rows' box (x 510..1250, y 166..954), nothing past the panel's left (1288) or
 *      the screen; the places' constants match home.h's. Control ABOUT_CTL_WRAP_WIDE
 *   8. the contributors (the author, 2026-12-22): X on Contributors opens their list in the rows' place: the header
 *      "Contributors" (Title, x 548, 6 px under the rows' top), "Wellinator" at the first row's label (x 548) and its
 *      role "Creator" right-aligned at 1212, the panel's head "Wellinator" and note "Role: Creator.", the hint Back
 *      alone (no Select: a contributor opens nothing); X on it does nothing; back returns to System's rows on
 *      Contributors. Controls ABOUT_CTL_PEOPLE_AS_OSS (the projects' list opened), ABOUT_CTL_PEOPLE_OPEN (X opens a
 *      text), ABOUT_CTL_BACK_RESETS
 *   9. many contributors (12 made-up names, "Wellinator" then "Contributor 1" .. "Contributor 11", odd ones with the
 *      role "Sample role"), at 1920 and 2560: the row's value "Wellinator and 11 more"; the list opened and moved
 *      down to the last, "Contributor 11" drawn and every quad of the list inside the rows' box (x 510..1250, y
 *      166..954). Controls ABOUT_CTL_BY_COUNT_ALL (the value says 12 more), ABOUT_CTL_LIST_STILL (the list not
 *      scrolled: the last row clipped away). Then, at 1920: "Contributor 2" (no role) focused through the scene
 *      (settings_scene): its name on its row and no value drawn after it on that row (x up to 1214), the panel's head
 *      its name and its note ABOUT_BY_NONE "A contributor to Project Ariel." (controls ABOUT_CTL_NONE_NOTE, the panel
 *      "Role: ."; ABOUT_CTL_NONE_VALUE, the row drawing "None"); two names: "Wellinator and 1 more" (control
 *      ABOUT_CTL_BY_COUNT_ALL); no names, and an empty first name: "Not known" both (control ABOUT_CTL_BY_NO_UNKNOWN);
 *      a first name of 61 and of 63 bytes ("x" and 30 or 31 two-byte "\xc3\xa9"), alone and with one more: cut at
 *      60 bytes at a character's start, "x" and 29 of them (59 bytes) (control ABOUT_CTL_BY_CUT_BYTE, cut at a byte)
 * --png DIR: previews (System with Software, Contributors, Open-source software focused; the list; a text at its top,
 * in its middle, at its end; c1..c6: the contributors' row unfocused and focused, their list with one name, the 12
 * names' row, their list at the top and at the end), at both widths.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include "launcher/home.h"
#include "about_samples.h"     /* the stand-in's samples in main's struct (launcher/about.h) */

#define H 1080
#define WMAX 2560
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */
#define NT 1
#define NQ 16384

static int fails, seen, controls, checks;     /* checks: the expect lines, "every control seen" among them */
static void expect(bool ok, const char *what)
{
	checks++;
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}
static void control(bool failed, const char *name, const char *why)
{
	printf("        control %s: %s (%s)\n", name, failed ? "seen" : "NOT SEEN", why);
	controls++;
	seen += failed;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *p = malloc(n > 0 ? (size_t)n + 1 : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (p)
		p[n > 0 ? n : 0] = 0;
	if (len)
		*len = (size_t)n;
	return p;
}

static struct ui_font font;
static struct lib_geom geom;
static struct ui_image img;
static struct title t[NT];
static struct sys_facts F;
static struct settings S;
static struct about_data AD;
static const struct ui_theme *TH = &ui_themes[UI_AURORA];

struct scr { struct layers L; struct ui_list top; struct ui_quad *q; unsigned w; };
static struct scr A;

static void build(const struct state *s, unsigned w, struct scr *o)
{
	if (!o->q && !(o->q = calloc(5 * NQ, sizeof *o->q))) {
		expect(false, "memory");
		exit(1);
	}
	struct ui_quad *q = o->q;
	o->L = (struct layers){ { q, 0, NQ, false, 0, 0 }, { q + NQ, 0, NQ, false, 0, 0 }, { q + 2 * NQ, 0, NQ, false, 0, 0 },
	                        { q + 3 * NQ, 0, NQ, false, 0, 0 } };
	o->top = (struct ui_list){ q + 4 * NQ, 0, NQ, false, 0, 0 };
	o->w = w;
	scene_boot(&o->L, &o->top, &font, &geom, w, H, t, NT, s, TH);
	if (o->L.under.overflow || o->L.img.overflow || o->L.over.overflow || o->top.overflow)
		expect(false, "the lists overflow");
}
static void raster(const struct scr *o, uint32_t *px)
{
	const unsigned W = o->w;
	const uint32_t clear = 0xFF000000u | TH->ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (ui_reference_any(&o->L.under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* System's rows, row r focused (rows: the rows have the focus, else the rail) */
static struct state sys_state(unsigned r)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &S, .move_e = 1.0f, .scat = S.sys_cat, .srows = true,
	                   .srow = r, .pwr_can = true };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}
/* the launcher loop's frame after an input: the backdrop cache's plan runs ui_nav on copies (home.h ui_neighbours) */
static void frame(struct state *s)
{
	unsigned nb[BACK_SLOTS_MAX];
	(void)ui_neighbours(s, NT, nb, BACK_SLOTS_MAX);
}
static enum ui_nav_res nav(struct state *s, int dx, int dy, int sh, bool back, bool ok)
{
	const enum ui_nav_res r = ui_nav(s, NT, dx, dy, sh, back, ok);
	frame(s);
	build(s, 1920, &A);     /* the frame drawn: the reader's text synced (wrapped once) */
	return r;
}

/* s's quads at (x, base) in style, in order */
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s)
{
	struct ui_quad w[512];
	struct ui_list want = { w, 0, 512, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
/* s drawn in style anywhere */
static bool find_text(const struct ui_list *l, unsigned style, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	for (unsigned i = 0; want.n && i + want.n <= l->n; i++) {
		const int dx = l->q[i].x - w[0].x, dy = l->q[i].y - w[0].y;
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x + dx && l->q[i + k].y == w[k].y + dy && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
static bool has_shape(const struct ui_list *l, unsigned k, int x, int y)
{
	unsigned tx, ty;
	lib_ps_xy(&geom, &tx, &ty);
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].x == x && l->q[i].y == y && l->q[i].u == tx + ps_x(k, H) && l->q[i].v == ty + ps_y(k, H))
			return true;
	return false;
}
static int bw(const char *s) { return ui_text_width(&font, UI_BODY, s); }
static int body_base(int top) { return ui_baseline(&font, UI_BODY, top); }

/* The prototype's places (home.html CSS): rows at x 520 from y 176, 72 tall, 8 apart, text 28 px in; the header of a
 * list in the rows' place (.sq) 6 px under the rows' top, its rows 60 + 8 under it */
#define ROW_Y(i)   (176 + (i) * 80)
#define LROW_Y(i)  (176 + 60 + 8 + (i) * 80)
#define TXT_X      548
#define TXT_R      1212
#define TXT_Y      244
#define VIS        17

/* ---- 1. the rows ---- */
/* want: the stand-in's values in the rows Software, Contributors, Source code, Open-source software (NULL: the stand-in's
 * own); each drawn whole (not cut) at its place at 1920 and 2560 */
#define REPO "github.com/Wellinator/project-ariel"
static bool rows_ok(const struct sys_facts *f, char *why, size_t n)
{
	settings_build(f, &S);
	const struct set_cat *c = &S.cat[S.sys_cat];
	static const char *const lab[] = { "System Software", "Contributors", "Source code", "Graphics", "Processor", "Memory",
	                                   "Base system", "Open-source software" };
	if (strcmp(c->name, "System") || c->n != 8 || S.oss_row != 7) {
		snprintf(why, n, "System: \"%s\", %u rows, the open-source row %u (want 8, 7)", c->name, c->n, S.oss_row);
		return false;
	}
	for (unsigned i = 0; i < 8; i++)
		if (strcmp(c->row[i].label, lab[i])) {
			snprintf(why, n, "row %u \"%s\" (want %s)", i, c->row[i].label, lab[i]);
			return false;
		}
	const char *want[4] = { "ArielOS \xc2\xb7 0.4 (3a4b5c6d)", "Wellinator", REPO, "5 projects" };
	const unsigned at[4] = { 0, 1, 2, 7 };
	static const unsigned widths[2] = { 1920, 2560 };
	char fulln[400];
	snprintf(fulln, sizeof fulln, ABOUT_REPO_NOTE, REPO);
	if (strcmp(c->row[2].note, fulln)) {
		snprintf(why, n, "Source code's note \"%.200s\" (want the full address)", c->row[2].note);
		return false;
	}
	for (unsigned k = 0; k < 4; k++) {
		if (strcmp(c->row[at[k]].value, want[k])) {
			snprintf(why, n, "%s = \"%s\" (want \"%s\")", lab[at[k]], c->row[at[k]].value, want[k]);
			return false;
		}
		for (unsigned wi = 0; wi < 2 && at[k] != 2; wi++) {      /* Source code's value slides: check 7 */
			const int ox = ((int)widths[wi] - 1920) / 2;
			struct state s = sys_state(at[k]);
			build(&s, widths[wi], &A);
			const int base = body_base(ROW_Y(at[k]) + 16), chev = at[k] == 7 || at[k] == 1 ? 22 + 12 : 0;
			const bool drawn = has_text(&A.L.over, UI_BODY, ox + TXT_X, base, lab[at[k]]) &&
			                   has_text(&A.L.over, UI_BODY, ox + TXT_R - chev - bw(want[k]), base, want[k]);
			const bool chevron = has_shape(&A.L.img, PS_CHEV_R, ox + 520 + 720 - 28 - 22, ROW_Y(7) + (72 - 22) / 2) &&
			                     has_shape(&A.L.img, PS_CHEV_R, ox + 520 + 720 - 28 - 22, ROW_Y(1) + (72 - 22) / 2);
			if (!drawn || !chevron) {
				snprintf(why, n, "%s focused at %u: the row drawn whole %d, the chevron %d", lab[at[k]], widths[wi],
				         drawn, chevron);
				return false;
			}
		}
	}
	snprintf(why, n, "8 rows; Software, Contributors (Wellinator, chevron), Open-source software (chevron) drawn with the data's "
	         "values at 1920 and 2560; Source code's value the full %s, its note the same", REPO);
	return true;
}

/* the panel's source line of System's row r: the sample's or the board's text drawn at its place (x 1288 + 33 + 12 +
 * 12, the line box 176 + 640 - 1 - 28 - 36) */
static int src_drawn(unsigned r)
{
	struct state s = sys_state(r);
	build(&s, 1920, &A);
	const int base = ui_baseline(&font, UI_LABEL, 176 + 640 - 1 - 28 - 36), x = 1288 + 1 + 32 + 12 + 12;
	return has_text(&A.L.over, UI_LABEL, x, base, "Sample data: the image does not carry it yet") ? 1
	     : has_text(&A.L.over, UI_LABEL, x, base, "Read from the board") ? 2 : 0;
}
static bool source_ok(char *why, size_t n)
{
	struct sys_facts f = F;
	settings_build(&f, &S);
	const int a0 = src_drawn(0), a2 = src_drawn(2), a6 = src_drawn(7);
	struct about_data real = AD;
	real.sample = false;
	f.about = &real;
	settings_build(&f, &S);
	const int b0 = src_drawn(0), b2 = src_drawn(2), b6 = src_drawn(7);
	settings_build(&F, &S);
	snprintf(why, n, "Software, Source code, Open-source software: %d, %d, %d with the samples (want 1: the sample's line), "
	         "%d, %d, %d with main's data (want 2: the board's)", a0, a2, a6, b0, b2, b6);
	return a0 == 1 && a2 == 1 && a6 == 1 && b0 == 2 && b2 == 2 && b6 == 2;
}

/* ---- 2. the navigation ---- */
static bool nav_ok(char *why, size_t n)
{
	settings_build(&F, &S);
	struct state s = sys_state(S.oss_row);
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || s.about.at != ABOUT_LIST || s.about.sel != 0) {
		snprintf(why, n, "X on Open-source software: at %u sel %u", s.about.at, s.about.sel);
		return false;
	}
	bool rows = has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), "Open-source software");
	for (unsigned i = 0; i < AD.nproj; i++) {
		const int base = body_base(LROW_Y(i) + 16);
		rows = rows && has_text(&A.L.over, UI_BODY, TXT_X, base, AD.proj[i].name) &&
		       has_text(&A.L.over, UI_BODY, TXT_R - bw(AD.proj[i].licence), base, AD.proj[i].licence);
	}
	const bool select = find_text(&A.L.over, UI_LABEL, "Select");
	if (!rows) {
		snprintf(why, n, "the list's header or a project's row not at its place");
		return false;
	}
	nav(&s, 0, 1, 0, false, false);
	nav(&s, 0, 1, 0, false, false);
	if (s.about.sel != 2 || nav(&s, 0, 0, 0, false, true) != NAV_MOVED || s.about.at != ABOUT_TEXT ||
	    !has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), "Mesa")) {
		snprintf(why, n, "down twice and X: sel %u at %u, Mesa's header drawn %d", s.about.sel, s.about.at,
		         has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), "Mesa"));
		return false;
	}
	nav(&s, 0, 0, 0, true, false);
	if (s.about.at != ABOUT_LIST || s.about.sel != 2) {
		snprintf(why, n, "back from the text: at %u, sel %u (want the list on Mesa, 2)", s.about.at, s.about.sel);
		return false;
	}
	nav(&s, 0, 0, 0, true, false);
	if (s.about.at != ABOUT_ROWS || !s.srows || s.srow != S.oss_row || s.scat != S.sys_cat) {
		snprintf(why, n, "back from the list: at %u, rows %d, row %u (want %u)", s.about.at, s.srows, s.srow, S.oss_row);
		return false;
	}
	/* a licence shared by two projects: each its own entry, its own text under its own name */
	for (unsigned k = 0; k < 2; k++) {
		struct state s2 = sys_state(S.oss_row);
		nav(&s2, 0, 0, 0, false, true);
		if (k)
			nav(&s2, 0, 1, 0, false, false);
		nav(&s2, 0, 0, 0, false, true);
		const char *nm = k ? "BusyBox" : "Linux kernel";
		if (s2.about.at != ABOUT_TEXT || strcmp(AD.proj[s2.about.sel].licence, "GPL-2.0") ||
		    !has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), nm) || !about_txt.ok) {
			snprintf(why, n, "%s's text: at %u, licence %s, its header drawn %d", nm, s2.about.at,
			         AD.proj[s2.about.sel].licence,
			         has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), nm));
			return false;
		}
	}
	snprintf(why, n, "the list (5 rows, Select), Mesa's text, back to the list on Mesa, back to the row; Linux kernel and "
	         "BusyBox each their own GPL-2.0 text; the hint Select %d", select);
	return select;
}

/* ---- 3. the wrap ---- */
/* the lines of the cache: each at most max_w px, and their words the source's, in order */
static bool lines_ok(char (*line)[ABOUT_LINE_MAX], unsigned nl, const char *src, int max_w, char *why, size_t n)
{
	for (unsigned i = 0; i < nl; i++)
		if (bw(line[i]) > max_w) {
			snprintf(why, n, "line %u is %d px (max %d): \"%.60s\"", i, bw(line[i]), max_w, line[i]);
			return false;
		}
	const char *p = src;
	unsigned words = 0;
	for (unsigned i = 0; i < nl; i++) {
		const char *q = line[i];
		for (;;) {
			while (*q == ' ')
				q++;
			if (!*q)
				break;
			const char *qe = q;
			while (*qe && *qe != ' ')
				qe++;
			while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '\f')
				p++;
			/* a word broken across lines (wider than a line) continues on the next line */
			if (strncmp(p, q, (size_t)(qe - q))) {
				snprintf(why, n, "line %u: \"%.*s\" where the source has \"%.20s\"", i, (int)(qe - q), q, p);
				return false;
			}
			p += qe - q;
			q = qe;
			words++;
		}
	}
	while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t' || *p == '\f')
		p++;
	if (*p) {
		snprintf(why, n, "the source goes on after the last line: \"%.20s\"", p);
		return false;
	}
	snprintf(why, n, "%u lines, %u words", nl, words);
	return true;
}
static bool wrap_ok(char *why, size_t n)
{
	static const char *const paths[2] = { "shell/font/OFL.txt", "LICENSE" };
	char w2[2][200];
	for (unsigned k = 0; k < 2; k++) {
		char *src = read_all(paths[k], NULL);
		if (!src || !about_text_sync(&font, H, paths[k])) {
			snprintf(why, n, "%s not read", paths[k]);
			free(src);
			return false;
		}
		const bool ok = lines_ok(about_txt.line, about_txt.n, src, 664, w2[k], sizeof w2[k]);
		free(src);
		if (!ok) {
			snprintf(why, n, "%s: %s", paths[k], w2[k]);
			return false;
		}
	}
	snprintf(why, n, "OFL.txt %s; LICENSE %s; at most 664 px", w2[0], w2[1]);
	return true;
}

/* ---- 4. the scroll ---- */
/* the text open on Linux kernel (OFL.txt) */
static struct state text_state(void)
{
	struct state s = sys_state(S.oss_row);
	nav(&s, 0, 0, 0, false, true);
	nav(&s, 0, 0, 0, false, true);
	return s;
}
/* the lines drawn are the cache's top .. top + 16 at their places, and no line past them */
static bool shown_ok(unsigned top, char *why, size_t n)
{
	const unsigned nl = about_txt.n;
	for (unsigned k = 0; k < VIS && top + k < nl; k++)
		if (about_txt.line[top + k][0] && !has_text(&A.L.over, UI_BODY, TXT_X, body_base(TXT_Y + 40 * (int)k), about_txt.line[top + k])) {
			snprintf(why, n, "line %u not at y %d", top + k, TXT_Y + 40 * k);
			return false;
		}
	if (top + VIS < nl && about_txt.line[top + VIS][0] &&
	    has_text(&A.L.over, UI_BODY, TXT_X, body_base(TXT_Y + 40 * VIS), about_txt.line[top + VIS])) {
		snprintf(why, n, "line %u drawn under the reader's foot", top + VIS);
		return false;
	}
	if (top && about_txt.line[top - 1][0] && has_text(&A.L.over, UI_BODY, TXT_X, body_base(TXT_Y - 40), about_txt.line[top - 1])) {
		snprintf(why, n, "line %u drawn above the reader", top - 1);
		return false;
	}
	return true;
}
static bool scroll_ok(char *why, size_t n)
{
	settings_build(&F, &S);
	struct state s = text_state();
	const unsigned nl = about_txt.n;
	if (nl < 3 * VIS) {
		snprintf(why, n, "Linux kernel's text: %u lines (want 51 or more for the test)", nl);
		return false;
	}
	char w[200];
	if (!shown_ok(0, w, sizeof w)) {
		snprintf(why, n, "at the top: %s", w);
		return false;
	}
	const enum ui_nav_res up = nav(&s, 0, -1, 0, false, false);
	const enum ui_nav_res dn = nav(&s, 0, 1, 0, false, false);
	if (up != NAV_NONE || dn != NAV_MOVED || s.about.top != 1 || !shown_ok(1, w, sizeof w)) {
		snprintf(why, n, "up at the top %d, down %d: top %u (want 1)", up, dn, s.about.top);
		return false;
	}
	nav(&s, 0, 0, 1, false, false);
	if (s.about.top != 1 + VIS || s.sec != SEC_SETTINGS || !shown_ok(1 + VIS, w, sizeof w)) {
		snprintf(why, n, "R1: top %u (want %u), section %u; %s", s.about.top, 1 + VIS, s.sec, w);
		return false;
	}
	unsigned guard = 0;
	s.nav_repeat = true;
	while (nav(&s, 0, 1, 0, false, false) == NAV_MOVED && guard++ < 2000)
		;
	s.nav_repeat = false;
	if (s.about.top != nl - VIS || !shown_ok(nl - VIS, w, sizeof w)) {
		snprintf(why, n, "held down: stops at %u (want %u: the last line at the foot); %s", s.about.top, nl - VIS, w);
		return false;
	}
	const enum ui_nav_res r1 = nav(&s, 0, 0, 1, false, false);
	nav(&s, 0, 0, -1, false, false);
	if (r1 != NAV_NONE || s.about.top != nl - 2 * VIS) {
		snprintf(why, n, "R1 at the end %d, then L1: top %u (want %u)", r1, s.about.top, nl - 2 * VIS);
		return false;
	}
	unsigned pages = 0;
	while (nav(&s, 0, 0, -1, false, false) == NAV_MOVED && pages < 1000)
		pages++;
	const unsigned want_pages = (nl - 2 * VIS + VIS - 1) / VIS;
	if (s.about.top != 0 || pages != want_pages || !shown_ok(0, w, sizeof w)) {
		snprintf(why, n, "L1 to the top: %u after %u pages (want 0 after %u)", s.about.top, pages, want_pages);
		return false;
	}
	snprintf(why, n, "%u lines: up none, down 1, R1 %u, held down stops at %u, L1 %u, back to 0", nl, 1 + VIS, nl - VIS,
	         nl - 2 * VIS);
	return true;
}

/* ---- 5. the bar ---- */
/* the bar's two rects at x 1236, 4 wide: the track (y 244, 680 tall) and the thumb */
static bool bar_drawn(int *ty, int *th)
{
	bool track = false;
	*ty = *th = -1;
	for (unsigned i = 0; i < A.L.under.n; i++) {
		const struct ui_quad *q = &A.L.under.q[i];
		if (q->x != 1236 || q->w != 4)
			continue;
		if (q->y == TXT_Y && q->h == 680 && !track)
			track = true;
		else {
			*ty = q->y;
			*th = q->h;
		}
	}
	return track && *ty >= 0;
}
static bool bar_ok(char *why, size_t n)
{
	settings_build(&F, &S);
	struct state s = text_state();
	const unsigned nl = about_txt.n, mx = nl - VIS;
	const int want_h = 680 * VIS / (int)nl > 32 ? 680 * VIS / (int)nl : 32;
	int y0, h0, y1, h1, y2, h2;
	const bool d0 = bar_drawn(&y0, &h0);
	s.about.top = mx / 2;
	build(&s, 1920, &A);
	const bool d1 = bar_drawn(&y1, &h1);
	s.about.top = mx;
	build(&s, 1920, &A);
	const bool d2 = bar_drawn(&y2, &h2);
	const double mid = TXT_Y + (680.0 - want_h) * (double)(mx / 2) / mx;
	snprintf(why, n, "%u lines: the thumb %d tall (want %d) at %d, %d, %d for lines 0, %u, %u (want 244, %.1f, foot %d)",
	         nl, h0, want_h, y0, y1, y2, mx / 2, mx, mid, y2 + h2);
	return d0 && d1 && d2 && h0 == want_h && h1 == want_h && h2 == want_h && y0 == TXT_Y && fabs(y1 - mid) <= 1.0 &&
	       y2 + h2 == TXT_Y + 680;
}

/* ---- 6. the layout ---- */
static bool inside(const struct ui_list *l, unsigned from, int x0, int x1, int y0, int y1, unsigned w, char *why,
                   size_t n, const char *what)
{
	for (unsigned i = from; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		if (q->w <= 0 || q->h <= 0)
			continue;
		if (q->x < x0 || q->x + q->w > x1 || q->y < y0 || q->y + q->h > y1 || q->x + q->w > (int)w) {
			snprintf(why, n, "%s: a quad at (%d, %d) %d x %d outside x %d..%d, y %d..%d", what, q->x, q->y, q->w, q->h,
			         x0, x1, y0, y1);
			return false;
		}
	}
	return true;
}
static bool layout_ok(unsigned w, char *why, size_t n)
{
	if (ABOUT_LINE_H != ui_styles[UI_BODY].line || ABOUT_FOOT != SET_BOX_Y + SET_BOX_H - SET_BOX_PAD ||
	    ABOUT_HEAD_H != SET_SQ_H || ABOUT_VIS != VIS || ABOUT_TEXT_X != TXT_X || ABOUT_TEXT_X + ABOUT_TEXT_W != TXT_R ||
	    ABOUT_TEXT_Y != TXT_Y) {
		snprintf(why, n, "the reader's constants differ from home.h's (line %d, foot %d, head %d, vis %d)", ABOUT_LINE_H,
		         ABOUT_FOOT, ABOUT_HEAD_H, ABOUT_VIS);
		return false;
	}
	const int ox = ((int)w - 1920) / 2;
	settings_build(&F, &S);
	const struct lib_geom g = lib_geom_for(H);
	static struct ui_quad q[4][NQ];
	float ink[4], dim[4], line[4], glass[4], focus[4], ground[4];
	ui_tok_rgba(TH->ink, ink);
	ui_tok_rgba(TH->dim, dim);
	ui_tok_rgba(TH->line, line);
	ui_tok_rgba(TH->glass, glass);
	ui_tok_rgba(TH->has_focus ? TH->focus : TH->ink, focus);
	ui_tok_rgba(TH->ground, ground);
	/* the reader at its top, middle and end, for both texts */
	for (unsigned p = 0; p < 2; p++) {
		const struct about_project *ap = &AD.proj[p ? 2 : 0];
		if (!about_text_sync(&font, H, ap->path)) {
			snprintf(why, n, "%s not read", ap->path);
			return false;
		}
		const unsigned mx = about_max_top(about_txt.n), tops[3] = { 0, mx / 2, mx };
		for (unsigned k = 0; k < 3; k++) {
			struct layers L = { { q[0], 0, NQ, false, 0, 0 }, { q[1], 0, NQ, false, 0, 0 }, { q[2], 0, NQ, false, 0, 0 },
			                    { q[3], 0, NQ, false, 0, 0 } };
			about_text_draw(&L, &font, H, ox, ap, true, tops[k], ink, dim, line);
			char what[96];
			snprintf(what, sizeof what, "%u x %u, %s's text from line %u", w, H, ap->name, tops[k]);
			/* the header (Title) and the lines: x 548..1212; the bar at 1236..1240; all of it y 166..954 */
			if (!inside(&L.over, 0, ox + TXT_X, ox + TXT_R, 166, 954, w, why, n, what) ||
			    !inside(&L.under, 0, ox + 1236, ox + 1240, 166, 954, w, why, n, what))
				return false;
		}
	}
	/* the list: its rows and the focused ring inside the rows' box (510..1250: the ring 10 px outside), clipped */
	for (unsigned sel = 0; sel < AD.nproj; sel++) {
		struct layers L = { { q[0], 0, NQ, false, 0, 0 }, { q[1], 0, NQ, false, 0, 0 }, { q[2], 0, NQ, false, 0, 0 },
		                    { q[3], 0, NQ, false, 0, 0 } };
		about_list_draw(&L, &font, &g, H, ox, &AD, ABOUT_OSS, sel, glass, focus, ink, dim, ground);
		char what[96];
		snprintf(what, sizeof what, "%u x %u, the list on %s", w, H, AD.proj[sel].name);
		if (!inside(&L.under, 0, ox + 510, ox + 1250, 166, 954, w, why, n, what) ||
		    !inside(&L.img, 0, ox + 510, ox + 1250, 166, 954, w, why, n, what) ||
		    !inside(&L.over, 0, ox + 510, ox + 1250, 166, 954, w, why, n, what))
			return false;
	}
	if (ox + 1250 > ox + 1288 || (int)w < ox + 1920) {
		snprintf(why, n, "the column past the panel or the screen");
		return false;
	}
	snprintf(why, n, "%u x %u: the reader's text in x %d..%d, its bar at %d, the list in x %d..%d, all in y 166..954", w,
	         H, ox + TXT_X, ox + TXT_R, ox + 1236, ox + 510, ox + 1250);
	return true;
}

/* ---- 8. the contributors ---- */
static bool contrib_ok(char *why, size_t n)
{
	settings_build(&F, &S);
	if (S.by_row != 1 || strcmp(S.cat[S.sys_cat].row[1].label, "Contributors")) {
		snprintf(why, n, "the contributors' row %u (want 1)", S.by_row);
		return false;
	}
	struct state s = sys_state(S.by_row);
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || s.about.at != ABOUT_LIST || s.about.sel != 0) {
		snprintf(why, n, "X on Contributors: at %u sel %u", s.about.at, s.about.sel);
		return false;
	}
	const int base = body_base(LROW_Y(0) + 16);
	const bool head = has_text(&A.L.over, UI_TITLE, TXT_X, ui_baseline(&font, UI_TITLE, 176 + 6), "Contributors");
	const bool row = has_text(&A.L.over, UI_BODY, TXT_X, base, "Wellinator") &&
	                 has_text(&A.L.over, UI_BODY, TXT_R - bw("Creator"), base, "Creator");
	const bool panel = find_text(&A.L.over, UI_TITLE, "Wellinator") && find_text(&A.L.over, UI_LABEL, "Role: Creator.");
	const bool select = find_text(&A.L.over, UI_LABEL, "Select"), back = find_text(&A.L.over, UI_LABEL, "Back");
	if (!head || !row || !panel || select || !back) {
		snprintf(why, n, "the list: header %d, Wellinator \xc2\xb7 Creator on the first row %d, the panel %d, hints Back %d "
		         "Select %d (want 1, 1, 1, 1, 0)", head, row, panel, back, select);
		return false;
	}
	const enum ui_nav_res x = nav(&s, 0, 0, 0, false, true);
	if (x != NAV_NONE || s.about.at != ABOUT_LIST) {
		snprintf(why, n, "X on Wellinator: %d, at %u (want nothing, the list)", x, s.about.at);
		return false;
	}
	nav(&s, 0, 0, 0, true, false);
	if (s.about.at != ABOUT_ROWS || !s.srows || s.srow != S.by_row || s.scat != S.sys_cat) {
		snprintf(why, n, "back from the list: at %u, rows %d, row %u (want %u)", s.about.at, s.srows, s.srow, S.by_row);
		return false;
	}
	snprintf(why, n, "the list: the header Contributors, Wellinator with Creator on its row, the panel Role: Creator., "
	         "Back alone; X does nothing; back to the row");
	return true;
}

/* ---- 9. many contributors ---- */
static struct about_data AD12;
static void people12(void)
{
	AD12 = AD;
	AD12.ncontrib = 12;
	for (unsigned k = 1; k < 12; k++) {
		snprintf(AD12.contrib[k].name, sizeof AD12.contrib[k].name, "Contributor %u", k);
		snprintf(AD12.contrib[k].role, sizeof AD12.contrib[k].role, "%s", k % 2 ? "Sample role" : "");
	}
}
/* s drawn in style anywhere and seen: each of its quads inside its clip (a clipped quad outside it is not drawn) */
static bool find_seen(const struct ui_list *l, unsigned style, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	for (unsigned i = 0; want.n && i + want.n <= l->n; i++) {
		const int dx = l->q[i].x - w[0].x, dy = l->q[i].y - w[0].y;
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x + dx && l->q[i + k].y == w[k].y + dy && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v &&
		       (!l->q[i + k].clip || (l->q[i + k].y >= l->q[i + k].cy0 && l->q[i + k].y + l->q[i + k].h <= l->q[i + k].cy1)))
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
/* l's quads that can be seen (their part inside their clip) outside x x0..x1, y y0..y1 */
static unsigned seen_outside(const struct ui_list *l, int x0, int x1, int y0, int y1)
{
	unsigned out = 0;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		int a = q->y, b = q->y + q->h;
		if (q->clip) {
			a = a > q->cy0 ? a : q->cy0;
			b = b < q->cy1 ? b : q->cy1;
		}
		if (q->w <= 0 || b <= a)
			continue;
		out += q->x < x0 || q->x + q->w > x1 || a < y0 || b > y1;
	}
	return out;
}
static bool many_ok(unsigned w, char *why, size_t n)
{
	struct sys_facts f = F;
	f.about = &AD12;
	settings_build(&f, &S);
	char v[sizeof S.cat[0].row[0].value];
	snprintf(v, sizeof v, "%s", S.cat[S.sys_cat].row[S.by_row].value);
	const bool val = !strcmp(v, "Wellinator and 11 more");
	struct state s = sys_state(S.by_row);
	nav(&s, 0, 0, 0, false, true);
	for (unsigned k = 0; k < 11; k++)
		nav(&s, 0, 1, 0, false, false);
	const unsigned sel = s.about.sel, at = s.about.at;
	settings_build(&F, &S);
	/* the list on its last entry, drawn alone (as check 6 draws it) */
	const int ox = ((int)w - 1920) / 2;
	const struct lib_geom g = lib_geom_for(H);
	static struct ui_quad q[4][NQ];
	float ink[4], dim[4], glass[4], focus[4], ground[4];
	ui_tok_rgba(TH->ink, ink);
	ui_tok_rgba(TH->dim, dim);
	ui_tok_rgba(TH->glass, glass);
	ui_tok_rgba(TH->has_focus ? TH->focus : TH->ink, focus);
	ui_tok_rgba(TH->ground, ground);
	struct layers L = { { q[0], 0, NQ, false, 0, 0 }, { q[1], 0, NQ, false, 0, 0 }, { q[2], 0, NQ, false, 0, 0 },
	                    { q[3], 0, NQ, false, 0, 0 } };
	about_list_draw(&L, &font, &g, H, ox, &AD12, ABOUT_PEOPLE, 11, glass, focus, ink, dim, ground);
	const bool last = find_seen(&L.over, UI_BODY, "Contributor 11") && find_seen(&L.over, UI_BODY, "Sample role");
	const unsigned out = seen_outside(&L.under, ox + 510, ox + 1250, 166, 954) +
	                     seen_outside(&L.img, ox + 510, ox + 1250, 166, 954) +
	                     seen_outside(&L.over, ox + 510, ox + 1250, 166, 954);
	snprintf(why, n, "%u: the row's value \"%s\" (want \"Wellinator and 11 more\"); down 11 times: at %u sel %u (want "
	         "%u, 11); on the last, Contributor 11 and its role seen %d, %u seen quads outside the rows' box", w, v, at,
	         sel, ABOUT_LIST, last, out);
	return val && at == ABOUT_LIST && sel == 11 && last && !out;
}

/* "Contributor 2" (no role, people12) focused in the list through the scene (nav builds it, settings_scene) */
static bool none_ok(char *why, size_t n)
{
	struct sys_facts f = F;
	f.about = &AD12;
	settings_build(&f, &S);
	struct state s = sys_state(S.by_row);
	nav(&s, 0, 0, 0, false, true);
	nav(&s, 0, 1, 0, false, false);
	nav(&s, 0, 1, 0, false, false);
	const unsigned sel = s.about.sel;
	const int top = LROW_Y(2), from = TXT_X + bw("Contributor 2") + 2;
	const bool name = has_text(&A.L.over, UI_BODY, TXT_X, body_base(top + 16), "Contributor 2");
	const bool head = find_text(&A.L.over, UI_TITLE, "Contributor 2");
	const bool note = find_text(&A.L.over, UI_LABEL, ABOUT_BY_NONE);
	unsigned value = 0;     /* quads on the row's band after the name, up to the value's right edge */
	for (unsigned i = 0; i < A.L.over.n; i++) {
		const struct ui_quad *q = &A.L.over.q[i];
		value += q->w > 0 && q->y < top + 72 && q->y + q->h > top && q->x >= from && q->x + q->w <= TXT_R + 2;
	}
	settings_build(&F, &S);
	snprintf(why, n, "Contributor 2 (no role) focused: sel %u (want 2), its name on its row %d, the panel's head %d, "
	         "the note \"%s\" %d, %u quads after the name on its row (want 0)", sel, name, head, ABOUT_BY_NONE, note,
	         value);
	return sel == 2 && name && head && note && !value;
}
/* the Contributors row's value for d */
static bool value_is(const struct about_data *d, const char *want, char *got, size_t n)
{
	struct sys_facts f = F;
	f.about = d;
	settings_build(&f, &S);
	snprintf(got, n, "%s", S.cat[S.sys_cat].row[S.by_row].value);
	settings_build(&F, &S);
	return !strcmp(got, want);
}
static struct about_data ADV;
static bool two_ok(char *why, size_t n)
{
	char v[sizeof S.cat[0].row[0].value];
	ADV = AD12;
	ADV.ncontrib = 2;
	const bool ok = value_is(&ADV, "Wellinator and 1 more", v, sizeof v);
	snprintf(why, n, "two names: \"%s\" (want \"Wellinator and 1 more\")", v);
	return ok;
}
static bool unknown_ok(char *why, size_t n)
{
	char v0[sizeof S.cat[0].row[0].value], v1[sizeof v0];
	ADV = AD12;
	ADV.ncontrib = 0;
	const bool none = value_is(&ADV, "Not known", v0, sizeof v0);
	ADV = AD12;
	ADV.contrib[0].name[0] = 0;
	const bool empty = value_is(&ADV, "Not known", v1, sizeof v1);
	snprintf(why, n, "no names: \"%s\", an empty first name of 12: \"%s\" (want \"Not known\" both)", v0, v1);
	return none && empty;
}
static bool long_ok(char *why, size_t n)
{
	char want[80] = "x", want2[96], v[sizeof S.cat[0].row[0].value];
	for (unsigned k = 0; k < 29; k++)
		strcat(want, "\xc3\xa9");
	snprintf(want2, sizeof want2, "%s and 1 more", want);
	bool ok = true;
	size_t got[4] = { 0 };
	for (unsigned k = 0; k < 4; k++) {
		const unsigned twos = k & 1 ? 31 : 30;     /* 61 or 63 bytes */
		ADV = AD12;
		ADV.ncontrib = k < 2 ? 1 : 2;
		snprintf(ADV.contrib[0].name, sizeof ADV.contrib[0].name, "x");
		for (unsigned j = 0; j < twos; j++)
			strcat(ADV.contrib[0].name, "\xc3\xa9");
		ok = value_is(&ADV, k < 2 ? want : want2, v, sizeof v) && ok;
		got[k] = strlen(v);
	}
	snprintf(why, n, "a first name of 61 and 63 bytes, alone and with one more: %zu, %zu, %zu, %zu bytes (want 59, 59, "
	         "70, 70: cut at a character's start)", got[0], got[1], got[2], got[3]);
	return ok;
}

/* ---- 7. the slide (launcher/slide.h; home.h set_row_at) ---- */
static int repo_span(void)
{
	return set_row_span(&font, H, 720, "Source code", REPO, false);
}
/* the offset at sample times; while still (the holds) it does not change; never past the span */
static bool offset_ok(char *why, size_t n)
{
	const int span = repo_span();
	const double v = 60.0 / 1000.0, d = slide_move_ms(span, v);
	const uint64_t ms = 1000000ull;
	struct { double t; int want; } at[] = {
		{ 0, 0 }, { 500, 0 }, { 999, 0 }, { 1000 + d / 2, span / 2 }, { 1000 + d, span }, { 1000 + d + 700, span },
		{ 1000 + d + 1500 + d / 2, span / 2 }, { 1000 + d + 1500 + d + 500, 0 }, { 2 * (1000 + d + 1500 + d) + 10, 0 } };
	for (unsigned k = 0; k < sizeof at / sizeof at[0]; k++) {
		const int o = slide_offset((uint64_t)(at[k].t * 1e6), span, H, false);
		if (abs(o - at[k].want) > 1) {
			snprintf(why, n, "span %d: at %.0f ms the offset %d (want %d)", span, at[k].t, o, at[k].want);
			return false;
		}
	}
	int last = 0, changes_still = 0, past = 0;
	for (uint64_t t = 0; t < (uint64_t)(2 * (1000 + d + 1500 + d)) * ms; t += 4 * ms) {
		const int o = slide_offset(t, span, H, false);
		const double tm = fmod((double)t / 1e6, 1000 + d + 1500 + d);
		const bool still = tm < 1000 || (tm > 1000 + d && tm < 1000 + d + 1500);
		changes_still += still && tm > 4 && o != last && !(tm < 1004 + d && tm > 1000 + d);
		past += o > span || o < 0;
		last = o;
	}
	snprintf(why, n, "span %d px, a move %.0f ms: 0 at 0 / 500 / 999 ms, %d mid-way, %d at the end and in its hold, %d "
	         "coming back, 0 after; %d changes while still, %d samples past the ends", span, d, span / 2, span, span / 2,
	         changes_still, past);
	return !changes_still && !past;
}
/* the focused row drawn at offset o: every quad of its band past the label's end lies in the value's box */
static bool box_ok(unsigned w, char *why, size_t n)
{
	const int ox = ((int)w - 1920) / 2, span = repo_span();
	const int right = ox + 1212, left = right - (720 - 56 - 24 - bw("Source code")), lend = ox + 548 + bw("Source code");
	const int offs[3] = { 0, span / 2, span };
	for (unsigned k = 0; k < 3; k++) {
		struct state s = sys_state(2);
		s.slide = offs[k];
		build(&s, w, &A);
		if (!has_text(&A.L.over, UI_BODY, ox + 548, body_base(ROW_Y(2) + 16), "Source code")) {
			snprintf(why, n, "%u: the label not drawn at offset %d", w, offs[k]);
			return false;
		}
		for (unsigned i = 0; i < A.L.over.n; i++) {
			const struct ui_quad *q = &A.L.over.q[i];
			if (q->y < ROW_Y(2) || q->y >= ROW_Y(2) + 72 || q->x < ox + 1288 - 800 || q->x >= ox + 1288)
				continue;
			if (q->x + q->w > lend && (q->x < left || q->x + q->w > right)) {
				snprintf(why, n, "%u, offset %d: a quad at x %d..%d outside the value's box %d..%d (the label ends %d)",
				         w, offs[k], q->x, q->x + q->w, left, right, lend);
				return false;
			}
		}
	}
	snprintf(why, n, "%u: at offsets 0, %d, %d every value quad in x %d..%d, the label (to %d) left whole", w, span / 2,
	         span, left, right, lend);
	return true;
}
/* unfocused: the value from the box's left, its last 32 px faded (alpha falling to the right), no "..." */
static bool fade_ok(unsigned w, char *why, size_t n)
{
	const int ox = ((int)w - 1920) / 2, right = ox + 1212, left = right - (720 - 56 - 24 - bw("Source code"));
	struct state s = sys_state(0);
	build(&s, w, &A);
	const int base = body_base(ROW_Y(2) + 16);
	float a_full = -1, a_prev = 2;
	int faded = 0, rising = 0, maxr = 0;
	for (unsigned i = 0; i < A.L.over.n; i++) {
		const struct ui_quad *q = &A.L.over.q[i];
		if (q->y < ROW_Y(2) || q->y >= ROW_Y(2) + 72 || q->x < left || q->x >= ox + 1288)
			continue;
		maxr = q->x + q->w > maxr ? q->x + q->w : maxr;
		if (q->x < right - 32)
			a_full = q->rgba[3];
		else {
			faded += q->rgba[3] < a_full;
			rising += q->rgba[3] > a_prev;
			a_prev = q->rgba[3];
		}
	}
	const bool first = has_text(&A.L.over, UI_BODY, left, base, "github.com");
	const bool dots = find_text(&A.L.over, UI_BODY, "...");
	snprintf(why, n, "%u: the value from x %d (\"github.com\" there %d), to %d (the box's right %d), %d faded columns, %d "
	         "rising, \"...\" drawn %d", w, left, first, maxr, right, faded, rising, dots);
	return first && maxr <= right && faded >= 20 && !rising && !dots && a_full > 0;
}
/* reduced motion: 0 at every time (reduced: what is asked of slide_offset) */
static bool still_ok(bool reduced, char *why, size_t n)
{
	const int span = repo_span();
	int moved = 0;
	for (uint64_t t = 0; t < 20000000000ull; t += 10000000ull)
		moved += slide_offset(t, span, H, reduced) != 0;
	snprintf(why, n, "%d of 2000 samples over 20 s not at 0", moved);
	return !moved;
}

/* ---- PNG previews ---- */
static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}
static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	put_be32(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n)
		fwrite(d, 1, n, f);
	uLong crc = crc32(crc32(0L, Z_NULL, 0), (const Bytef *)type, 4);
	if (n)
		crc = crc32(crc, d, n);
	put_be32(h, (uint32_t)crc);
	fwrite(h, 1, 4, f);
}
static void preview(const char *dir, const char *name, unsigned W, const uint32_t *px)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const uint32_t p = px[(size_t)y * W + x];
			r[1 + x * 3] = (uint8_t)(p >> 16);
			r[2 + x * 3] = (uint8_t)(p >> 8);
			r[3 + x * 3] = (uint8_t)p;
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s-%u.png", dir, name, W);
	FILE *f = fopen(path, "wb");
	if (f) {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		fwrite(sig, 1, 8, f);
		uint8_t ihdr[13] = { 0 };
		put_be32(ihdr, W);
		put_be32(ihdr + 4, H);
		ihdr[8] = 8;
		ihdr[9] = 2;
		png_chunk(f, "IHDR", ihdr, 13);
		uLongf zn = compressBound((uLong)H * (W * 3 + 1));
		uint8_t *z = malloc(zn);
		compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
		png_chunk(f, "IDAT", z, (uint32_t)zn);
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}
static void previews(const char *dir, uint32_t *px)
{
	printf("== the previews\n");
	static const unsigned widths[2] = { 1920, 2560 };
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		settings_build(&F, &S);
		static const struct { const char *name; unsigned row; } rows[] = {
			{ "1-system-software", 0 }, { "2-system-contributors", 1 },
			{ "3-system-open-source", 7 } };
		struct state s;
		for (unsigned i = 0; i < sizeof rows / sizeof rows[0]; i++) {
			s = sys_state(rows[i].row);
			build(&s, W, &A);
			raster(&A, px);
			preview(dir, rows[i].name, W, px);
		}
		/* Source code focused: its value at the start's hold, mid-slide, at the end (s.slide: the launcher's) */
		static const char *const sn[3] = { "2b-a-system-source-hold", "2b-b-system-source-mid", "2b-c-system-source-end" };
		for (unsigned i = 0; i < 3; i++) {
			s = sys_state(2);
			s.slide = repo_span() * (int)i / 2;
			build(&s, W, &A);
			raster(&A, px);
			preview(dir, sn[i], W, px);
		}
		s = sys_state(S.oss_row);
		nav(&s, 0, 0, 0, false, true);
		nav(&s, 0, 1, 0, false, false);
		build(&s, W, &A);
		raster(&A, px);
		preview(dir, "4-list", W, px);
		nav(&s, 0, -1, 0, false, false);
		nav(&s, 0, 0, 0, false, true);          /* Linux kernel: the long sample text */
		const unsigned mx = about_max_top(about_txt.n), tops[3] = { 0, mx / 2, mx };
		static const char *const tn[3] = { "5-text-top", "6-text-middle", "7-text-end" };
		for (unsigned i = 0; i < 3; i++) {
			s.about.top = tops[i];
			build(&s, W, &A);
			raster(&A, px);
			preview(dir, tn[i], W, px);
		}
		/* the contributors: the row unfocused (Software focused) and focused, their list with one name */
		static const char *const cn[2] = { "c1-system-contributors-unfocused", "c2-system-contributors-focused" };
		for (unsigned i = 0; i < 2; i++) {
			s = sys_state(i ? S.by_row : 0);
			build(&s, W, &A);
			raster(&A, px);
			preview(dir, cn[i], W, px);
		}
		s = sys_state(S.by_row);
		nav(&s, 0, 0, 0, false, true);
		build(&s, W, &A);
		raster(&A, px);
		preview(dir, "c3-contributors-list", W, px);
		/* twelve made-up names: the row, the list at its top and at its end */
		struct sys_facts f12 = F;
		f12.about = &AD12;
		settings_build(&f12, &S);
		s = sys_state(S.by_row);
		build(&s, W, &A);
		raster(&A, px);
		preview(dir, "c4-system-contributors-12", W, px);
		nav(&s, 0, 0, 0, false, true);
		build(&s, W, &A);
		raster(&A, px);
		preview(dir, "c5-contributors-12-top", W, px);
		for (unsigned k = 0; k < 11; k++)
			nav(&s, 0, 1, 0, false, false);
		build(&s, W, &A);
		raster(&A, px);
		preview(dir, "c6-contributors-12-end", W, px);
		settings_build(&F, &S);
	}
}

int main(int argc, char **argv)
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
	struct lib_atlas at;
	if (lib_atlas_build(&at, &geom, NULL, 0))
		return 1;
	img = (struct ui_image){ at.rgba, at.w, at.h };
	memset(t, 0, sizeof t);
	snprintf(t[0].name, sizeof t[0].name, "Sample");
	t[0].tile = -1;
	about_data_samples(&AD);
	memset(&F, 0, sizeof F);
	F.about = &AD;
	settings_build(&F, &S);
	uint32_t *px = malloc((size_t)WMAX * H * 4);
	if (!px)
		return 1;
	char what[700], why[600];

	/* 1 */
	{
		const bool ok = rows_ok(&F, why, sizeof why);
		snprintf(what, sizeof what, "1. the rows: %s", why);
		expect(ok, what);
		struct sys_facts nf = F;
		nf.about = NULL;
		control(!rows_ok(&nf, why, sizeof why), "no-data (1 with the facts' About data left out)", why);
		settings_build(&F, &S);
		const bool sok = source_ok(why, sizeof why);
		snprintf(what, sizeof what, "1. the rows' source: %s", why);
		expect(sok, what);
		about_ctl = ABOUT_CTL_SAMPLE_AS_BOARD;
		control(!source_ok(why, sizeof why), "sample-as-board (1 with the samples claiming the board, ABOUT_CTL_SAMPLE_AS_BOARD)",
		        why);
		about_ctl = 0;
		settings_build(&F, &S);
	}
	/* 2 */
	{
		const bool ok = nav_ok(why, sizeof why);
		snprintf(what, sizeof what, "2. the navigation: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_BACK_RESETS;
		control(!nav_ok(why, sizeof why), "back-resets (2 with back losing the focus, ABOUT_CTL_BACK_RESETS)", why);
		about_ctl = 0;
	}
	/* 3 */
	{
		const bool ok = wrap_ok(why, sizeof why);
		snprintf(what, sizeof what, "3. the wrap: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_WRAP_WIDE;
		control(!wrap_ok(why, sizeof why), "wrap-wide (3 wrapped 120 px wider, ABOUT_CTL_WRAP_WIDE)", why);
		about_ctl = 0;
		/* the checker itself fed one too-wide line (the cache's lines, one of them replaced by a longer one) */
		char *src = read_all("LICENSE", NULL);
		about_text_sync(&font, H, "LICENSE");
		static char cp[512][ABOUT_LINE_MAX];
		const unsigned nl = about_txt.n < 512 ? about_txt.n : 512;
		memcpy(cp, about_txt.line, (size_t)nl * ABOUT_LINE_MAX);
		snprintf(cp[2], sizeof cp[2], "%s %s", about_txt.line[2], about_txt.line[3]);
		control(!lines_ok(cp, nl, src ? src : "", 664, why, sizeof why), "too-wide-line (3's checker fed a too-wide line)",
		        why);
		free(src);
	}
	/* 4 */
	{
		const bool ok = scroll_ok(why, sizeof why);
		snprintf(what, sizeof what, "4. the scroll: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_NO_CLAMP;
		control(!scroll_ok(why, sizeof why), "no-clamp (4 with the end not clamped, ABOUT_CTL_NO_CLAMP)", why);
		about_ctl = ABOUT_CTL_PAGE_PLUS;
		control(!scroll_ok(why, sizeof why), "page-plus (4 with a page one line more, ABOUT_CTL_PAGE_PLUS)", why);
		about_ctl = 0;
	}
	/* 5 */
	{
		const bool ok = bar_ok(why, sizeof why);
		snprintf(what, sizeof what, "5. the position bar: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_BAR_STILL;
		control(!bar_ok(why, sizeof why), "bar-still (5 with the thumb kept at the top, ABOUT_CTL_BAR_STILL)", why);
		about_ctl = 0;
	}
	/* 6 */
	static const unsigned widths[2] = { 1920, 2560 };
	for (unsigned k = 0; k < 2; k++) {
		const bool ok = layout_ok(widths[k], why, sizeof why);
		snprintf(what, sizeof what, "6. the layout: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_WRAP_WIDE;
		control(!layout_ok(widths[k], why, sizeof why), "wrap-wide (6 wrapped 120 px wider, ABOUT_CTL_WRAP_WIDE)", why);
		about_ctl = 0;
	}

	/* 7 */
	{
		bool ok = offset_ok(why, sizeof why);
		snprintf(what, sizeof what, "7. the slide's offset: %s", why);
		expect(ok, what);
		slide_ctl = SLIDE_CTL_OVERSHOOT;
		control(!offset_ok(why, sizeof why), "overshoot (7 with the slide 24 px past the end, SLIDE_CTL_OVERSHOOT)", why);
		slide_ctl = 0;
		for (unsigned k = 0; k < 2; k++) {
			ok = box_ok(widths[k], why, sizeof why);
			snprintf(what, sizeof what, "7. the value's box: %s", why);
			expect(ok, what);
			slide_ctl = SLIDE_CTL_BOX_ON_LABEL;
			control(!box_ok(widths[k], why, sizeof why), "box-on-label (7 with the box from the label, SLIDE_CTL_BOX_ON_LABEL)",
			        why);
			slide_ctl = 0;
			ok = fade_ok(widths[k], why, sizeof why);
			snprintf(what, sizeof what, "7. the unfocused value: %s", why);
			expect(ok, what);
			slide_ctl = SLIDE_CTL_ELLIPSIS;
			control(!fade_ok(widths[k], why, sizeof why), "ellipsis (7 with the old cut, SLIDE_CTL_ELLIPSIS)", why);
			slide_ctl = 0;
		}
		ok = still_ok(true, why, sizeof why);
		snprintf(what, sizeof what, "7. reduced motion: %s", why);
		expect(ok, what);
		control(!still_ok(false, why, sizeof why), "motion (7 asking the offset with motion)", why);
	}
	/* 8 */
	{
		const bool ok = contrib_ok(why, sizeof why);
		snprintf(what, sizeof what, "8. the contributors: %s", why);
		expect(ok, what);
		static const struct { unsigned ctl; const char *name; } cc[] = {
			{ ABOUT_CTL_PEOPLE_AS_OSS, "people-as-oss (8 with Contributors opening the projects, ABOUT_CTL_PEOPLE_AS_OSS)" },
			{ ABOUT_CTL_PEOPLE_OPEN, "people-open (8 with X on a contributor opening a text, ABOUT_CTL_PEOPLE_OPEN)" },
			{ ABOUT_CTL_BACK_RESETS, "back-resets (8 with back losing the focus, ABOUT_CTL_BACK_RESETS)" },
		};
		for (unsigned k = 0; k < sizeof cc / sizeof cc[0]; k++) {
			about_ctl = cc[k].ctl;
			control(!contrib_ok(why, sizeof why), cc[k].name, why);
			about_ctl = 0;
		}
		settings_build(&F, &S);
	}
	/* 9 */
	people12();
	for (unsigned k = 0; k < 2; k++) {
		static const unsigned ww[2] = { 1920, 2560 };
		const bool ok = many_ok(ww[k], why, sizeof why);
		snprintf(what, sizeof what, "9. many contributors: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_LIST_STILL;
		control(!many_ok(ww[k], why, sizeof why), "list-still (9 with the list not scrolled, ABOUT_CTL_LIST_STILL)", why);
		about_ctl = 0;
		if (!k) {
			about_ctl = ABOUT_CTL_BY_COUNT_ALL;
			control(!many_ok(ww[k], why, sizeof why), "by-count-all (9 with the first counted among the others, "
			        "ABOUT_CTL_BY_COUNT_ALL)", why);
			about_ctl = 0;
		}
	}
	{
		bool ok = none_ok(why, sizeof why);
		snprintf(what, sizeof what, "9. a contributor with no role: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_NONE_NOTE;
		control(!none_ok(why, sizeof why), "none-note (9 with the panel \"Role: .\", ABOUT_CTL_NONE_NOTE)", why);
		about_ctl = ABOUT_CTL_NONE_VALUE;
		control(!none_ok(why, sizeof why), "none-value (9 with the row drawing \"None\", ABOUT_CTL_NONE_VALUE)", why);
		about_ctl = 0;
		ok = two_ok(why, sizeof why);
		snprintf(what, sizeof what, "9. the row's value: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_BY_COUNT_ALL;
		control(!two_ok(why, sizeof why), "by-count-all (9 two names, ABOUT_CTL_BY_COUNT_ALL)", why);
		about_ctl = 0;
		ok = unknown_ok(why, sizeof why);
		snprintf(what, sizeof what, "9. the row's value: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_BY_NO_UNKNOWN;
		control(!unknown_ok(why, sizeof why), "by-no-unknown (9 never \"Not known\", ABOUT_CTL_BY_NO_UNKNOWN)", why);
		about_ctl = 0;
		ok = long_ok(why, sizeof why);
		snprintf(what, sizeof what, "9. the row's value: %s", why);
		expect(ok, what);
		about_ctl = ABOUT_CTL_BY_CUT_BYTE;
		control(!long_ok(why, sizeof why), "by-cut-byte (9 the name cut at a byte, ABOUT_CTL_BY_CUT_BYTE)", why);
		about_ctl = 0;
	}
	expect(seen == controls, "every control seen");
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		mkdir(argv[2], 0755);
		previews(argv[2], px);
	}
	printf("about_test: %d checks, %d failed, %d of %d controls seen\n", checks - 1, fails, seen, controls);
	return fails != 0;
}
