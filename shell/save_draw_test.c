/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's save data dialog's drawing on the CPU (launcher/save_draw.h, the UI
 * track's) and the saves' details it shows (launcher/save_list.h); the rules are
 * launcher/dialog_host.h's (shell/dialog_test case 19). Over a 1920 x 1080 layer in the canvas' 8-bit
 * mode, the host's states set as dialog_host_poll leaves them (the request's fields, then
 * dlg_host_save_rows_, the host's own rule). TZ is set to UTC (the dates are local time).
 * Checks:
 *   1. no save dialog up (nothing up, a message dialog up) draws nothing (every pixel 0);
 *   2. the heading: the band y 176..216 left of the panel is the heading alone ("Choose saved
 *      data.", "There is no saved data.", "Saving. Do not turn off the console.") drawn at x 124
 *      over the veil, pixel for pixel;
 *   3. the rows: a request of four names, one empty, draws three rows of 740 at y 258 + i * 80
 *      (glass, the focused in the focus colour), nothing at the fourth's place, the gaps the veil,
 *      x 840 the veil (the ring's sides clipped), the date drawn at each row's right;
 *   4. the focused row's colour follows the focus (0, 1, 2);
 *   5. the panel shows the focused save: the panel's box is, pixel for pixel, the focused save's
 *      panel drawn alone, and differs from the first save's when the focus is not on it;
 *   6. the scroll: twenty rows, the focus moved one by one to the 12th: the scroll 412 (its
 *      bottom plus its 10 px scroll-margin at the box's), the focused row at y 726..798, inside
 *      248..808, the band between the
 *      heading and the box and the one under the box the veil (the rows clipped); back up to the
 *      7th the scroll stays, to the 5th it follows; save_draw_scroll's rule on its own;
 *   7. the empty list: one OK row, focused, at y 248 with its ring, nothing under it, no panel;
 *   8. mode 5: the bar at 0, 40 and 100 % (the fill's edge at rate / 100 of the track, the rate's
 *      text right-aligned at 836), no rows, the panel the first non-empty name's save;
 *   9. the hints: a list Cancel and Choose, the empty list Cancel and OK, mode 5 none (the band
 *      the veil);
 *  10. the host byte-identical after the drawing;
 *  11. 2560 x 1080: the grid centred (x 320..2240 byte-identical to the 1920 drawing, the bands
 *      outside the veil only), a list and mode 5;
 *  12. the date: SDDATE's writing ("17 Nov 2026 \xc2\xb7 19:40" for 1794944400 in UTC), none for 0;
 *      a save with no record titled by its directory name;
 *  14. the focus ring whole: on the first row its left and right sides (x 88, 844) and its top
 *      above the row (y 250, the box's 10 px padding); on the 12th of 20 scrolled to the box's foot
 *      its foot (y 806, the scroll-margin);
 *  13. save_list on a made-up tree under /tmp, each save's sce_sys/param.txt written by
 *      savedata_param.h sd_meta_format: a whole file read (has, its title and mtime); no file (zero,
 *      the folder's mtime); a first line other than "ariel-savedata 1" (zero; its pair, the same bytes
 *      with the right first line, whole); the detail parameter missing (zero, no partial title, the
 *      folder's mtime); a file of SD_META_MAX + 1 bytes (zero; its pair, the same file at SD_META_MAX
 *      bytes, whole); one with mtime 0 (the folder's); "../SAVE0001" and "..\SAVE0001" not read (nor
 *      their folders' mtimes), each with a whole save where it would lead (savedata_prospero/SAVE0001,
 *      a folder named "..\SAVE0001" in the title folder); mode 5's first non-empty name.
 *  15. amendments 4 and 5's words (the host as dialog_host_save_rows_ leaves it, the caller's record
 *      test: a name starting "NO" has none): the list's heading for disp_type 1, 2, 3, the bar's, mode
 *      3's eleven messages (types 1, 2 x 3, 3, 4, 8, 6, 7 x 3), each pixel for pixel; disp_type 0
 *      keeps "Choose saved data.";
 *  16. title F's save list (disp_type 1, the new item, item_style 1, "NOSAVE_X" first): the new item
 *      row first, NOSAVE_X not a row; focused, the panel "New saved data" alone; hints Cancel, Choose;
 *  17. the rows' lines: style 1 rows 108 tall, each row pixel for pixel as drawn alone (title,
 *      sub-title, "date · size" at the second line's right, "17 Nov 2026 · 19:40 · 1.2 MB"); a load
 *      list in style 0 (two lines, the value on the first) and 2 (one line, 72 tall);
 *  18. mode 3: OVERWRITE's Yes and No rows at 248 and 328, the focus and the OK hint following it
 *      ("Yes", "No"), no Back hint, the panel the first save with a record; NODATA with no name: one
 *      OK row, no panel, hint "OK";
 *  19. mode 5 of a save not yet written (no name, the new item, disp_type 1): the panel "New saved
 *      data"; a load bar with the new item: no panel;
 *  20. save_list: a save folder's size (a 100-byte file, a 250-byte one a level down, a 64-byte
 *      sce_sys/icon0.png, a symbolic link to 5000 bytes outside not counted, sce_sys/param.txt not
 *      counted: 414), a folder with only its metadata file 0, no folder no size; the record test
 *      save_list_has (whole; no file; the first line wrong; a parameter missing; over SD_META_MAX; a
 *      '/' in the name or the id; a title id starting with '.', a whole SAVE0001 in a title folder
 *      ".PPSA01234" beside PPSA01234; another user).
 * Controls, each must be seen failing its check: SAVED_CTL_ALL_NAMES fails 3 (the empty name
 * drawn as a row); SAVED_CTL_PAD4 fails 14 (the old box clips the ring); SAVED_CTL_PANEL_FIRST fails 5; SAVED_CTL_NO_SCROLL fails 6; SAVEL_CTL_ANY_META
 * fails 13 and 20 (the file with a parameter missing taken whole); SAVEL_CTL_NO_MTIME fails 13 (no
 * folder mtime); SAVEL_CTL_META_SIZE fails 20 (param.txt counted);
 * SAVED_CTL_HEAD_FIXED fails 15 (a load list's heading); SAVED_CTL_ONE_LINE fails 17 (a style 1 row);
 * SAVED_CTL_VALUE_DATE fails the value's size; SAVEL_CTL_TOP_ONLY and SAVEL_CTL_FOLLOW fail 20;
 * the hints' shapes (9, 16, 18: hint_judge.h, the whole 24 x 24) in each other's place and looked for one pixel left.
 * The three refusals (13's "../SAVE0001" and "..\SAVE0001", 20's ".PPSA01234"): each control builds the
 * path as sd_save_dir does but without its refusal and must read the save there whole (sd_meta_read),
 * so the check would see the name or id taken. 16 controls besides the hints'.
 * --png DIR writes previews over a stand-in picture (msg_draw_test's).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise. Run from shell/ (the font).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <math.h>
#include <zlib.h>

#include "hint_judge.h"
#include "launcher/save_draw.h"

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	*len = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n : 1u);
	if (p && fread(p, 1, (size_t)n, f) == (size_t)n)
		*len = (size_t)n;
	fclose(f);
	return p;
}

/* ---- the states ---- */

static const char FROM[] = "A stand-in title \xc2\xb7 saved data";

/* home.html SDSAMPLE */
static const struct { const char *dir, *title, *sub, *detail; int64_t mtime; } SAMPLE[3] = {
	{ "SAVE0003", "The harbour at night", "Chapter 4", "Level 12 \xc2\xb7 9 h 41 min played", 1794944400 },
	{ "SAVE0002", "The north road", "Chapter 3", "Level 9 \xc2\xb7 6 h 05 min played", 1794600000 },
	{ "SAVE0001", "The first village", "Chapter 1", "Level 2 \xc2\xb7 0 h 48 min played", 1794340800 },
};

#define NLONG 20u

static char names[ARIEL_DIALOG_SAVES_MAX][ARIEL_DIALOG_SAVE_NAME];
static struct save_info infos[ARIEL_DIALOG_SAVES_MAX];

static void info_set(struct save_info *s, const char *title, const char *sub, const char *detail, int64_t mtime)
{
	memset(s, 0, sizeof *s);
	s->has = true;
	snprintf(s->p.title, sizeof s->p.title, "%s", title);
	snprintf(s->p.sub_title, sizeof s->p.sub_title, "%s", sub);
	snprintf(s->p.detail, sizeof s->p.detail, "%s", detail);
	s->p.mtime = mtime;
}

/* The host as dialog_host_poll leaves it after a whole kind 5 request. */
static void state(struct dlg_host *h, uint32_t mode, unsigned count, unsigned focus, uint32_t rate)
{
	dlg_host_init(h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);
	h->seen = h->cur = 2;
	h->up = true;
	h->kind = ARIEL_DLG_KIND_SAVE;
	h->mode = mode;
	h->user = 0x10000003;
	h->save_count = count;
	memcpy(h->save_names, names, sizeof h->save_names);
	dlg_host_save_rows_(h);
	h->save_focus = focus;
	if (mode == ARIEL_SAVE_MODE_PROGRESS) {
		h->bar_taken = true;
		h->bar_rate = rate;
	}
}

/* case 15 on: a name starting "NO" has no record (dialog_host.h's caller test, 23A) */
static bool test_has(void *ctx, int32_t user, const char *name, uint32_t len)
{
	return !(len >= 2 && name[0] == 'N' && name[1] == 'O');
}

/* The host after a whole kind 5 request with amendments 4 and 5's fields (the rows and the save
 * shown by dlg_host_save_rows_, the caller's record test test_has). */
static void state_f(struct dlg_host *h, uint32_t mode, unsigned count, unsigned focus, uint32_t rate, uint32_t disp,
                    uint32_t new_item, uint32_t style, uint32_t sys, uint32_t bt)
{
	dlg_host_init(h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);
	dlg_host_save_has(h, test_has, NULL);
	h->seen = h->cur = 2;
	h->up = true;
	h->kind = ARIEL_DLG_KIND_SAVE;
	h->mode = mode;
	h->user = 0x10000003;
	h->save_count = count;
	h->disp_type = disp;
	h->new_item = new_item;
	h->item_style = style;
	h->sys_type = sys;
	h->button_type = bt;
	memcpy(h->save_names, names, sizeof h->save_names);
	dlg_host_save_rows_(h);
	h->save_focus = focus;
	h->focus = mode == ARIEL_SAVE_MODE_SYSMSG ? focus : 0;
	if (mode == ARIEL_SAVE_MODE_PROGRESS) {
		h->bar_taken = true;
		h->bar_rate = rate;
	}
}

/* names and infos: the three samples (one empty name after the first when gap) */
static unsigned set_sample(bool gap)
{
	memset(names, 0, sizeof names);
	unsigned n = 0, r = 0;
	for (unsigned i = 0; i < 3; i++) {
		snprintf(names[n++], ARIEL_DIALOG_SAVE_NAME, "%s", SAMPLE[i].dir);
		info_set(&infos[r++], SAMPLE[i].title, SAMPLE[i].sub, SAMPLE[i].detail, SAMPLE[i].mtime);
		if (gap && i == 0)
			n++;
	}
	return n;
}

static unsigned set_long(void)
{
	memset(names, 0, sizeof names);
	for (unsigned i = 0; i < NLONG; i++) {
		snprintf(names[i], ARIEL_DIALOG_SAVE_NAME, "SAVE%04u", NLONG - i);
		char t[64], s[32], d[96];
		snprintf(t, sizeof t, "Save point %u", NLONG - i);
		snprintf(s, sizeof s, "Chapter %u", (NLONG - i + 1) / 2);
		snprintf(d, sizeof d, "Level %u \xc2\xb7 %u h %02u min played", NLONG - i, (NLONG - i) / 2, (7 * i) % 60);
		info_set(&infos[i], t, s, d, 1794944400 - (int64_t)i * 86400);
	}
	return NLONG;
}

static void draw(struct canvas *c, const struct dlg_host *h, struct save_view *v)
{
	memset(c->px8, 0, (size_t)c->pitch8 * c->h * sizeof *c->px8);
	cv_text_reset(c);
	save_draw(c, h, v, infos, &ui_themes[UI_AURORA], 0);
}

static uint32_t px_of(const struct cv_rgba *a, const struct cv_rgba *b)
{
	uint32_t p = 0;
	struct canvas c = { .px8 = &p, .pitch8 = 1, .w = 1, .h = 1 };
	cv_fill(&c, 0, 0, 1, 1, a);
	if (b)
		cv_fill(&c, 0, 0, 1, 1, b);
	return p;
}

static bool all_eq(const struct canvas *c, int x0, int x1, int y0, int y1, uint32_t v)
{
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			if (c->px8[(size_t)y * c->pitch8 + (unsigned)x] != v)
				return false;
	return true;
}

static bool same_box(const struct canvas *a, const struct canvas *b, int x0, int x1, int y0, int y1)
{
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			if (a->px8[(size_t)y * a->pitch8 + (unsigned)x] != b->px8[(size_t)y * b->pitch8 + (unsigned)x])
				return false;
	return true;
}

static uint32_t at(const struct canvas *c, int x, int y) { return c->px8[(size_t)y * c->pitch8 + (unsigned)x]; }

static struct hmd_grid grid1080(void) { return (struct hmd_grid){ 0, 1080 }; }

static void veil_only(struct canvas *c)
{
	const struct cv_rgba veil = hmd_tok(ui_themes[UI_AURORA].deep, 0.72f);
	memset(c->px8, 0, (size_t)c->pitch8 * c->h * sizeof *c->px8);
	cv_fill(c, 0, 0, (int)c->w, (int)c->h, &veil);
}

/* 2: the heading band is the heading alone over the veil */
static bool heading_is(struct canvas *c, struct canvas *ref, const char *want, char *why, size_t n)
{
	const struct hmd_grid g = grid1080();
	veil_only(ref);
	const struct cv_rgba ink = hmd_tok(ui_themes[UI_AURORA].ink, 1.0f);
	cv_text(ref, UI_BODY, hmd_x(&g, MSGD_COL_X + MSGD_TEXT_PAD), hmd_s(&g, ui_baseline(c->font, UI_BODY, MSGD_COL_Y)), want,
	        &ink);
	const bool same = same_box(c, ref, 0, SET_PREV_X, MSGD_COL_Y, MSGD_COL_Y + 40);
	snprintf(why, n, "\"%s\" %s", want, same ? "drawn as alone" : "not as drawn alone");
	return same;
}

/* 3, 4: rows of the list drawn: their count and places, the focused one's colour */
static bool rows_are(struct canvas *c, unsigned want, unsigned focus, uint32_t veil, uint32_t glass, uint32_t fcol,
                     char *why, size_t n)
{
	bool ok = true;
	unsigned seen = 0;
	for (unsigned i = 0; i < want + 1; i++) {
		const int top = 248 + SAVED_LIST_PAD + (int)i * 80, mid = top + 36;
		if (mid >= 248 + SAVED_LIST_MAX_H)
			break;
		const uint32_t p = at(c, 104, mid);
		if (i < want) {
			ok &= p == (i == focus ? fcol : glass);
			ok &= at(c, 840, mid) == veil;
			ok &= !all_eq(c, 560, 808, top + 16, top + 56, i == focus ? fcol : glass);   /* the date */
			if (i + 1 < want)       /* the gap, clear of the focus ring (6..10 px out) */
				ok &= at(c, 300, top + 72 + 4) == veil;
		} else {
			ok &= p == veil;
		}
		seen += p != veil;
	}
	snprintf(why, n, "%u row(s) seen (of %u), the focus on %u", seen, want, focus);
	return ok && seen == want;
}

/* 5: the panel is the focused save's drawn alone */
static bool panel_is(struct canvas *c, struct canvas *ref, const struct dlg_host *h, unsigned i, char *why, size_t n)
{
	const struct hmd_grid g = grid1080();
	uint32_t len = 0;
	const char *name = save_list_name(h, i, &len);
	veil_only(ref);
	saved_panel(ref, &g, &infos[i], name, len, NULL, &ui_themes[UI_AURORA]);
	const bool same = same_box(c, ref, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H);
	bool differs = true;
	if (i) {
		const char *n0 = save_list_name(h, 0, &len);
		veil_only(ref);
		saved_panel(ref, &g, &infos[0], n0, len, NULL, &ui_themes[UI_AURORA]);
		differs = !same_box(c, ref, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H);
	}
	snprintf(why, n, "the panel %s save %u's%s", same ? "is" : "is not", i,
	         i ? differs ? ", not the first's" : ", but the first's too" : "");
	return same && differs;
}

/* 6: twenty rows, the focus moved to the 12th, the view's scroll kept */
static bool scrolls(struct canvas *c, unsigned ctl, uint32_t veil, uint32_t fcol, char *why, size_t n)
{
	static struct dlg_host h;
	set_long();
	state(&h, ARIEL_SAVE_MODE_LIST, NLONG, 0, 0);
	struct save_view v = { FROM, false, 0, ctl };
	for (unsigned f = 0; f <= 11; f++) {
		h.save_focus = f;
		draw(c, &h, &v);
	}
	const int top = v.top, fy = 248 + SAVED_LIST_PAD + 11 * 80 - top;
	const bool in = fy >= 248 && fy + 72 <= 248 + SAVED_LIST_MAX_H && at(c, 104, fy + 36) == fcol;
	const bool clip = all_eq(c, 96, 836, 216, 248, veil) && all_eq(c, 96, 836, 248 + SAVED_LIST_MAX_H, UI_HINT_Y, veil);
	snprintf(why, n, "the scroll %d, the 12th row at y %d..%d %s, outside the box %s", top, fy, fy + 72,
	         in ? "in view, focused" : "not seen", clip ? "the veil" : "drawn");
	return top == 412 && fy == 726 && in && clip;
}

/* 14: the ring's left and right sides and its top on the first row, its foot on a row scrolled to the foot */
static bool ring_whole(struct canvas *c, unsigned ctl, uint32_t veil, char *why, size_t n)
{
	static struct dlg_host h;
	set_sample(false);
	state(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0);
	struct save_view v = { FROM, false, 0, ctl };
	draw(c, &h, &v);
	const int mid = 248 + SAVED_LIST_PAD + 36;
	const bool left = at(c, 88, mid) != veil, right = at(c, 844, mid) != veil, top = at(c, 300, 250) != veil;
	set_long();
	state(&h, ARIEL_SAVE_MODE_LIST, NLONG, 0, 0);
	v = (struct save_view){ FROM, false, 0, ctl };
	for (unsigned f = 0; f <= 11; f++) {
		h.save_focus = f;
		draw(c, &h, &v);
	}
	const bool foot = at(c, 300, 806) != veil;
	snprintf(why, n, "left side %s, right side %s, top above the first row %s, foot under the 12th of 20 %s",
	         left ? "seen" : "clipped", right ? "seen" : "clipped", top ? "seen" : "clipped", foot ? "seen" : "clipped");
	return left && right && top && foot;
}

/* 8: mode 5's bar at a rate */
static bool bar_at(struct canvas *c, uint32_t rate, uint32_t veil, uint32_t track, uint32_t fill, char *why, size_t n)
{
	static struct dlg_host h;
	state(&h, ARIEL_SAVE_MODE_PROGRESS, 2, 0, rate);
	struct save_view v = { FROM, false, 0, 0 };
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	struct saved_layout L;
	saved_layout(c->font, &g, &h, 0, 0, &L);
	const int y = L.bar_top + 20, x0 = L.track_x;
	const float want = (float)L.track_w * (float)(rate > 100 ? 100 : rate) / 100.0f;
	bool edge = true;
	if (want >= 4)
		edge &= at(c, x0 + (int)want - 3, y) == fill;
	if (want <= (float)L.track_w - 4)
		edge &= at(c, x0 + (int)want + 3, y) == track;
	char pct[8];
	snprintf(pct, sizeof pct, "%u%%", rate > 100 ? 100 : rate);
	const int right = MSGD_COL_X + MSGD_ROWS_W;
	const bool text = !strcmp(L.pct, pct) && !all_eq(c, right - MSGD_PCT_MIN_W, right, L.bar_top, L.bar_top + 40, veil) &&
	                  all_eq(c, right, SET_PREV_X, L.bar_top, L.bar_top + 40, veil);
	const bool norows = all_eq(c, 96, 836, L.bar_top + 40, UI_HINT_Y, veil);
	snprintf(why, n, "bar at y %d, fill to %.1f of %d: %s; \"%s\" %s; under it %s", L.bar_top, want, L.track_w,
	         edge ? "edge in place" : "edge wrong", L.pct, text ? "right-aligned at 836" : "misplaced",
	         norows ? "the veil" : "drawn");
	return edge && text && norows && L.bar_top == 248 && x0 == MSGD_COL_X &&
	       L.track_w == MSGD_ROWS_W - MSGD_BAR_GAP - MSGD_PCT_MIN_W;
}

/* 9: the hints' verbs */
static bool hints_are(const struct dlg_host *h, const char *back, const char *ok, char *why, size_t n)
{
	struct hmd_hint hs[HMD_NHINTS] = { { 0 } };
	const unsigned k = saved_hint_verbs(h, hs);
	const unsigned want = (back ? 1u : 0u) + (ok ? 1u : 0u);
	bool same = k == want;
	if (same && back)
		same = hs[0].act == PROMPT_BACK && !strcmp(hs[0].verb, back);
	if (same && ok)
		same = hs[1].act == PROMPT_OK && !strcmp(hs[1].verb, ok);
	snprintf(why, n, "%u hint(s):%s%s%s%s", k, k > 0 ? " " : "", k > 0 ? hs[0].verb : "", k > 1 ? ", " : "",
	         k > 1 ? hs[1].verb : "");
	return same;
}

/* ---- save_list on a made-up tree ---- */

static char tree[256], tdir[512];

/* the refused names and id (13, 20) and where each would lead, relative to the title folder */
static const struct { const char *id, *name, *at; } REFUSED[3] = {
	{ "PPSA01234", "../SAVE0001", "../SAVE0001" },
	{ "PPSA01234", "..\\SAVE0001", "..\\SAVE0001" },
	{ ".PPSA01234", "SAVE0001", "../.PPSA01234/SAVE0001" } };

/* what put writes into <name>/sce_sys/param.txt */
enum { PUT_WHOLE, PUT_MAGIC, PUT_NO_DETAIL, PUT_PAD };

/* A save's metadata file, from sd_meta_format: PUT_WHOLE as made; PUT_MAGIC the first line's version
 * '1' made '2'; PUT_NO_DETAIL the detail line taken out; PUT_PAD empty lines added up to pad bytes
 * (sd_meta_parse skips an empty line, so only the size differs). The folder must exist. */
static bool put(const char *name, int how, const char *title, int64_t mtime, size_t pad)
{
	char p[700];
	static struct sd_meta m;
	memset(&m, 0, sizeof m);
	m.has_param = true;
	snprintf(m.p.title, sizeof m.p.title, "%s", title);
	snprintf(m.p.sub_title, sizeof m.p.sub_title, "Chapter 2");
	snprintf(m.p.detail, sizeof m.p.detail, "Detail of %s", name);
	m.p.user_param = 7;
	m.p.mtime = mtime;
	static char buf[SD_META_MAX + 64];
	size_t n = sd_meta_format(buf, sizeof buf, &m);
	if (!n)
		return false;
	if (how == PUT_MAGIC)
		buf[sizeof SD_META_MAGIC - 2] = '2';
	if (how == PUT_NO_DETAIL) {
		char *d = strstr(buf, "\ndetail ");
		char *e = d ? memchr(d + 1, '\n', n - (size_t)(d + 1 - buf)) : NULL;
		if (!e)
			return false;
		memmove(d, e, n - (size_t)(e - buf));
		n -= (size_t)(e - d);
	}
	if (how == PUT_PAD) {
		if (pad < n || pad > sizeof buf)
			return false;
		memset(buf + n, '\n', pad - n);
		n = pad;
	}
	snprintf(p, sizeof p, "%s/%s/" SD_META_DIR, tdir, name);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/%s/" SD_META_FILE, tdir, name);
	FILE *f = fopen(p, "wb");
	if (!f)
		return false;
	const bool ok = fwrite(buf, 1, n, f) == n;
	return !fclose(f) && ok;
}

static void folder(const char *name, time_t mtime)
{
	char p[700];
	snprintf(p, sizeof p, "%s/%s", tdir, name);
	mkdir(p, 0755);
	const struct timeval tv[2] = { { mtime, 0 }, { mtime, 0 } };
	utimes(p, tv);
}

static bool make_tree(void)
{
	snprintf(tree, sizeof tree, "/tmp/save_draw_test.XXXXXX");
	if (!mkdtemp(tree))
		return false;
	const char *parts[] = { "user", "home", "10000003", "savedata_prospero", "PPSA01234" };
	snprintf(tdir, sizeof tdir, "%s", tree);
	for (unsigned i = 0; i < 5; i++) {
		snprintf(tdir + strlen(tdir), sizeof tdir - strlen(tdir), "/%s", parts[i]);
		if (mkdir(tdir, 0755))
			return false;
	}
	bool ok = true;
	folder("SAVE0001", 1794000000);
	ok &= put("SAVE0001", PUT_WHOLE, "The harbour at night", 1794944400, 0);
	folder("SAVE0002", 1794600000);                                  /* no metadata file */
	folder("SAVE0003", 1794340800);
	ok &= put("SAVE0003", PUT_MAGIC, "Wrong first line", 1794944400, 0);
	folder("SAVE0004", 1794000000);
	ok &= put("SAVE0004", PUT_WHOLE, "Mtime zero", 0, 0);
	folder("SAVE0005", 1794340800);                                  /* SAVE0003's pair */
	ok &= put("SAVE0005", PUT_WHOLE, "Wrong first line", 1794944400, 0);
	folder("SAVE0006", 1794500000);
	ok &= put("SAVE0006", PUT_NO_DETAIL, "No detail", 1794944400, 0);
	folder("SAVE0007", 1794400000);
	ok &= put("SAVE0007", PUT_PAD, "Too large", 1794944400, SD_META_MAX + 1u);
	folder("SAVE0008", 1794400000);                                  /* SAVE0007's pair */
	ok &= put("SAVE0008", PUT_PAD, "Largest", 1794944400, SD_META_MAX);
	static const struct { const char *n; time_t t; } again[] = {
		{ "SAVE0001", 1794000000 }, { "SAVE0003", 1794340800 }, { "SAVE0004", 1794000000 },
		{ "SAVE0005", 1794340800 }, { "SAVE0006", 1794500000 }, { "SAVE0007", 1794400000 },
		{ "SAVE0008", 1794400000 } };
	for (unsigned i = 0; i < sizeof again / sizeof again[0]; i++)
		folder(again[i].n, again[i].t);             /* the mtime again: put's mkdir changed it */
	/* a whole save where each refused name or id of 13 and 20 would lead if it were taken: "../SAVE0001"
	 * from the title folder (savedata_prospero/SAVE0001), "..\SAVE0001" (a folder of that name in the title
	 * folder; '\' is a legal Linux name byte), the title id ".PPSA01234" (a title folder beside PPSA01234) */
	folder("../.PPSA01234", 1794000000);
	for (unsigned i = 0; i < sizeof REFUSED / sizeof REFUSED[0]; i++) {
		folder(REFUSED[i].at, 1794700000);
		ok &= put(REFUSED[i].at, PUT_WHOLE, "Refused", 1794944400, 0);
		folder(REFUSED[i].at, 1794700000);
	}
	return ok;
}

/* the controls of 13 and 20's refusals: the path sd_save_dir builds (its format) without its refusal,
 * read by sd_meta_read; true when the save there is read whole, so the check would see it taken */
static bool unrefused_whole(const char *title_id, const char *name)
{
	char p[800];
	snprintf(p, sizeof p, "%s/user/home/%08x/savedata_prospero/%s/%s", tree, 0x10000003u, title_id, name);
	static struct sd_meta m;
	return !sd_meta_read(p, &m) && m.has_param && !strcmp(m.p.title, "Refused");
}

/* 13: the list's reading; returns whether every point holds */
static bool list_reads(unsigned ctl, char *why, size_t n)
{
	static struct dlg_host h;
	memset(names, 0, sizeof names);
	static const char *const nm[] = { "SAVE0001", "SAVE0002", "SAVE0003", "SAVE0004", "../SAVE0001",
	                                  "SAVE0005", "SAVE0006", "SAVE0007", "SAVE0008", "..\\SAVE0001" };
	enum { NM = sizeof nm / sizeof nm[0] };
	for (unsigned i = 0; i < NM; i++)
		snprintf(names[i], ARIEL_DIALOG_SAVE_NAME, "%s", nm[i]);
	state(&h, ARIEL_SAVE_MODE_LIST, NM, 0, 0);
	static struct save_info s[ARIEL_DIALOG_SAVES_MAX];
	memset(s, 0xa5, sizeof s);
	const unsigned k = save_list_load(s, &h, tree, h.user, "PPSA01234", ctl);
	const bool whole = s[0].has && !strcmp(s[0].p.title, "The harbour at night") &&
	                   !strcmp(s[0].p.sub_title, "Chapter 2") && !strcmp(s[0].p.detail, "Detail of SAVE0001") &&
	                   s[0].p.user_param == 7 && s[0].p.mtime == 1794944400;
	const bool missing = !s[1].has && !s[1].p.title[0] && s[1].p.mtime == 1794600000;
	const bool magic = !s[2].has && !s[2].p.title[0] && s[2].p.mtime == 1794340800;
	const bool zero = s[3].has && !strcmp(s[3].p.title, "Mtime zero") && s[3].p.mtime == 1794000000;
	const bool slash = !s[4].has && !s[4].p.title[0] && s[4].p.mtime == 0;
	const bool magic_pair = s[5].has && !strcmp(s[5].p.title, "Wrong first line");
	const bool nodetail = !s[6].has && !s[6].p.title[0] && s[6].p.mtime == 1794500000;
	const bool big = !s[7].has && !s[7].p.title[0] && s[7].p.mtime == 1794400000;
	const bool big_pair = s[8].has && !strcmp(s[8].p.title, "Largest");
	const bool bslash = !s[9].has && !s[9].p.title[0] && s[9].p.mtime == 0;
	memset(names, 0, sizeof names);
	snprintf(names[1], ARIEL_DIALOG_SAVE_NAME, "SAVE0001");
	state(&h, ARIEL_SAVE_MODE_PROGRESS, 2, 0, 0);
	const unsigned k5 = save_list_load(s, &h, tree, h.user, "PPSA01234", ctl);
	const bool bar = k5 == 1 && s[0].has && !strcmp(s[0].p.title, "The harbour at night");
	snprintf(why, n, "%u read: whole %s, no file %s, first line wrong %s (its pair %s), mtime 0 %s, '/' %s, a "
	         "parameter missing %s (has %d, title \"%.12s\"), %u bytes %s (%u bytes %s), '\\' %s; mode 5 %u, the "
	         "first named %s",
	         k, whole ? "ok" : "wrong", missing ? "ok" : "wrong", magic ? "ok" : "wrong", magic_pair ? "ok" : "wrong",
	         zero ? "ok" : "wrong", slash ? "ok" : "wrong", nodetail ? "ok" : "wrong", (int)s[6].has, s[6].p.title,
	         SD_META_MAX + 1u, big ? "ok" : "wrong", SD_META_MAX, big_pair ? "ok" : "wrong", bslash ? "ok" : "wrong",
	         k5, bar ? "ok" : "wrong");
	return k == NM && whole && missing && magic && zero && slash && magic_pair && nodetail && big && big_pair &&
	       bslash && bar;
}

/* the points the controls change, alone: which 0 the save with a parameter missing not taken, 1 the
 * folder-mtime fallback */
static bool list_point(unsigned ctl, int which)
{
	static struct dlg_host h;
	memset(names, 0, sizeof names);
	snprintf(names[0], ARIEL_DIALOG_SAVE_NAME, which ? "SAVE0002" : "SAVE0006");
	state(&h, ARIEL_SAVE_MODE_LIST, 1, 0, 0);
	static struct save_info s[1];
	save_list_load(s, &h, tree, h.user, "PPSA01234", ctl);
	return which ? s[0].p.mtime == 1794600000 : !s[0].has && !s[0].p.title[0];
}

/* 20: the folders' sizes and the record test (the tree: make_tree, then size_tree) */
static bool size_tree(void)
{
	char p[800];
	snprintf(p, sizeof p, "%s/SAVE0001/a.bin", tdir);
	FILE *f = fopen(p, "wb");
	if (!f)
		return false;
	for (int i = 0; i < 100; i++)
		fputc(i, f);
	fclose(f);
	snprintf(p, sizeof p, "%s/SAVE0001/sub", tdir);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/SAVE0001/sub/b.bin", tdir);
	if (!(f = fopen(p, "wb")))
		return false;
	for (int i = 0; i < 250; i++)
		fputc(i, f);
	fclose(f);
	char big[800];
	snprintf(big, sizeof big, "%s/big.bin", tree);                   /* outside the saves: 5000 bytes */
	if (!(f = fopen(big, "wb")))
		return false;
	for (int i = 0; i < 5000; i++)
		fputc(i, f);
	fclose(f);
	snprintf(p, sizeof p, "%s/SAVE0001/" SD_ICON_FILE, tdir);       /* the icon: the title's bytes, counted */
	if (!(f = fopen(p, "wb")))
		return false;
	for (int i = 0; i < 64; i++)
		fputc(i, f);
	fclose(f);
	folder("SAVE0009", 1794000000);                                  /* a metadata file only: size 0 */
	snprintf(p, sizeof p, "%s/SAVE0009/" SD_META_DIR, tdir);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/SAVE0009/" SD_META_FILE, tdir);
	if (!(f = fopen(p, "wb")))
		return false;
	fputs(SD_META_MAGIC "\n", f);
	fclose(f);
	snprintf(p, sizeof p, "%s/SAVE0001/link", tdir);
	return !symlink(big, p);
}

static bool list_sizes(unsigned ctl, char *why, size_t n)
{
	static bool made;
	if (!made)
		made = size_tree();
	static struct dlg_host h;
	memset(names, 0, sizeof names);
	static const char *const nm[] = { "SAVE0001", "SAVE0009", "SAVE0099" };
	for (unsigned i = 0; i < 3; i++)
		snprintf(names[i], ARIEL_DIALOG_SAVE_NAME, "%s", nm[i]);
	state(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0);
	static struct save_info s[3];
	save_list_load(s, &h, tree, h.user, "PPSA01234", ctl);
	const bool size = s[0].has_size && s[0].size == 414u;
	const bool empty = s[1].has_size && s[1].size == 0u;           /* SAVE0009: only its metadata file */
	const bool none = !s[2].has_size;                              /* SAVE0099: no folder */
	const bool has = save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0001", 8) &&
	                 !save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0002", 8) &&
	                 !save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0003", 8) &&
	                 save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0005", 8) &&
	                 !save_list_has_ctl_(tree, 0x10000003, "PPSA01234", "SAVE0006", 8, ctl) &&
	                 !save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0007", 8) &&
	                 save_list_has(tree, 0x10000003, "PPSA01234", "SAVE0008", 8) &&
	                 !save_list_has(tree, 0x10000003, "PPSA01234", "../PPSA01234/SAVE0001", 21) &&
	                 !save_list_has(tree, 0x10000003, "PPSA0/1234", "SAVE0001", 8) &&
	                 !save_list_has(tree, 0x10000003, ".PPSA01234", "SAVE0001", 8) &&
	                 !save_list_has(tree, 0x10000004, "PPSA01234", "SAVE0001", 8);
	snprintf(why, n, "SAVE0001 %llu bytes (a 100-byte file, a 250-byte one a level down, a 64-byte icon, a link to "
	         "5000 bytes outside and param.txt not counted: 414 %s), only a metadata file %s, no folder %s; the record "
	         "test (whole, none, first line and its pair, a parameter missing, the size and its pair, '/', another "
	         "id, an id starting '.', another user) %s", (unsigned long long)s[0].size, size ? "ok" : "wrong",
	         empty ? "0" : "wrong", none ? "no size" : "wrong", has ? "ok" : "wrong");
	return made && size && empty && none && has;
}

/* ---- previews over a stand-in picture (msg_draw_test's: sand to sea) ---- */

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

static void preview(const char *dir, const char *name, const uint32_t *img, unsigned W, unsigned H)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const double t = x / (double)(W - 1), u = y / (double)(H - 1);
			const double bg[3] = { 216 + (27 - 216) * t, 201 + (38 - 201) * t - 20 * u, 163 + (48 - 163) * t };
			const uint32_t p = img[(size_t)y * W + x];
			const double a = (p >> 24) / 255.0;
			const double o[3] = { (p >> 16 & 0xff) + bg[0] * (1 - a), (p >> 8 & 0xff) + bg[1] * (1 - a), (p & 0xff) + bg[2] * (1 - a) };
			for (int k = 0; k < 3; k++)
				r[1 + x * 3 + k] = (uint8_t)lround(o[k] < 0 ? 0 : o[k] > 255 ? 255 : o[k]);
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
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
	} else {
		printf("[warn] %s: cannot write\n", path);
	}
	free(raw);
}

/* the previews of title F's requests: "NOSAVE_X" (no record: not a row) then the three samples with
 * sizes; infos as the rows (with_new: the new item row's zero info first) */
static void preview_f_names(bool with_new)
{
	memset(names, 0, sizeof names);
	snprintf(names[0], ARIEL_DIALOG_SAVE_NAME, "NOSAVE_X");
	static const uint64_t sizes[3] = { 2411520u, 1873408u, 655360u };
	for (unsigned i = 0; i < 3; i++)
		snprintf(names[1 + i], ARIEL_DIALOG_SAVE_NAME, "%s", SAMPLE[i].dir);
	const unsigned o = with_new ? 1u : 0u;
	memset(infos, 0, sizeof infos);
	for (unsigned i = 0; i < 3; i++) {
		info_set(&infos[o + i], SAMPLE[i].title, SAMPLE[i].sub, SAMPLE[i].detail, SAMPLE[i].mtime);
		infos[o + i].has_size = true;
		infos[o + i].size = sizes[i];
	}
}

static void previews(const char *dir, const struct ui_font *font)
{
	printf("== the previews (over a stand-in picture)\n");
	enum { P_LIST, P_LONG, P_EMPTY, P_BAR, P_F_SAVE, P_F_SAVE_ON2, P_F_LOAD, P_F_DELETE2, P_F_BAR_NEW, P_F_BAR_LOAD,
	       P_F_BAR_DEL, P_SYS };
	static const struct { unsigned W, what; const char *name; uint32_t sys, disp, bt, style; } pv[] = {
		{ 1920, P_LIST, "save-list", 0, 0, 0, 0 },
		{ 1920, P_LONG, "save-list-long-12-of-20", 0, 0, 0, 0 },
		{ 1920, P_EMPTY, "save-list-empty", 0, 0, 0, 0 },
		{ 1920, P_BAR, "save-progress-40", 0, 0, 0, 0 },
		{ 2560, P_LIST, "save-list-2560", 0, 0, 0, 0 },
		/* amendments 4 and 5 (title F's requests) */
		{ 1920, P_F_SAVE, "a5-save-list-new-item-style1", 0, 1, 0, 1 },
		{ 1920, P_F_SAVE_ON2, "a5-save-list-style1-focus-2nd-save", 0, 1, 0, 1 },
		{ 1920, P_F_LOAD, "a5-load-list-style0", 0, 2, 0, 0 },
		{ 1920, P_F_DELETE2, "a5-delete-list-style2", 0, 3, 0, 2 },
		{ 1920, P_F_BAR_NEW, "a5-progress-save-new-item-50", 0, 1, 0, 1 },
		{ 1920, P_F_BAR_LOAD, "a5-progress-load-75", 0, 2, 0, 1 },
		{ 1920, P_F_BAR_DEL, "a5-progress-delete-0", 0, 3, 0, 1 },
		{ 1920, P_SYS, "a4-sys-1-nodata-load", 1, 2, 0, 1 },
		{ 1920, P_SYS, "a4-sys-2-confirm-save", 2, 1, 1, 1 },
		{ 1920, P_SYS, "a4-sys-2-confirm-delete", 2, 3, 1, 1 },
		{ 1920, P_SYS, "a5-sys-3-overwrite", 3, 1, 1, 1 },
		{ 1920, P_SYS, "a4-sys-4-nospace", 4, 1, 0, 1 },
		{ 1920, P_SYS, "a4-sys-6-corrupted", 6, 1, 0, 1 },
		{ 1920, P_SYS, "a4-sys-7-finished-saved", 7, 1, 0, 1 },
		{ 1920, P_SYS, "a4-sys-7-finished-loaded", 7, 2, 0, 1 },
	};
	static struct dlg_host h;
	for (size_t i = 0; i < sizeof pv / sizeof pv[0]; i++) {
		uint32_t *img = malloc((size_t)pv[i].W * UI_GRID_H * sizeof *img);
		struct canvas c = { .px8 = img, .pitch8 = pv[i].W, .w = pv[i].W, .h = UI_GRID_H, .font = font };
		struct save_view v = { FROM, false, 0, 0 };
		switch (pv[i].what) {
		case P_LIST: state(&h, ARIEL_SAVE_MODE_LIST, set_sample(false), 0, 0); break;
		case P_EMPTY: state(&h, ARIEL_SAVE_MODE_LIST, 0, 0, 0); break;
		case P_BAR: state(&h, ARIEL_SAVE_MODE_PROGRESS, set_sample(false), 0, 40); break;
		case P_F_SAVE:
		case P_F_SAVE_ON2:
			preview_f_names(true);
			state_f(&h, ARIEL_SAVE_MODE_LIST, 4, pv[i].what == P_F_SAVE ? 0 : 2, 0, 1, 1, pv[i].style, 0, 0);
			break;
		case P_F_LOAD:
		case P_F_DELETE2:
			preview_f_names(false);
			state_f(&h, ARIEL_SAVE_MODE_LIST, 4, 1, 0, pv[i].disp, 0, pv[i].style, 0, 0);
			break;
		case P_F_BAR_NEW:
			memset(names, 0, sizeof names);
			state_f(&h, ARIEL_SAVE_MODE_PROGRESS, 0, 0, 50, 1, 1, 1, 0, 0);
			break;
		case P_F_BAR_LOAD:
		case P_F_BAR_DEL:
			preview_f_names(false);
			state_f(&h, ARIEL_SAVE_MODE_PROGRESS, 4, 0, pv[i].what == P_F_BAR_LOAD ? 75 : 0, pv[i].disp, 1, 1, 0, 0);
			break;
		case P_SYS:
			if (pv[i].sys == ARIEL_SAVE_SYS_NODATA)
				memset(names, 0, sizeof names);
			else
				preview_f_names(false);         /* the one info: the first save shown */
			state_f(&h, ARIEL_SAVE_MODE_SYSMSG, pv[i].sys == ARIEL_SAVE_SYS_NODATA ? 0 : 4, 0, 0, pv[i].disp, 0, 1,
			        pv[i].sys, pv[i].bt);
			break;
		case P_LONG:
			state(&h, ARIEL_SAVE_MODE_LIST, set_long(), 0, 0);
			for (unsigned f = 0; f < 11; f++) {     /* the focus moved down one row at a time */
				h.save_focus = f;
				draw(&c, &h, &v);
			}
			h.save_focus = 11;
			break;
		}
		draw(&c, &h, &v);
		preview(dir, pv[i].name, img, pv[i].W, UI_GRID_H);
		free(img);
	}
}

int main(int argc, char **argv)
{
	setenv("TZ", "UTC", 1);
	tzset();
	size_t alen = 0, rlen = 0;
	void *afn = read_file("font/ui.afn", &alen), *raw = read_file("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err) || ui_font_styles_ok(&font, err, sizeof err) ||
	    rlen != (size_t)font.h->atlas_w * font.h->atlas_h) {
		printf("[FAIL] the font: font/ui.afn and font/ui.r8 (run from shell/ after make) %s\n", err);
		return 1;
	}
	font.atlas = raw;
	const unsigned W = UI_GRID_W, H = UI_GRID_H;
	const size_t N = (size_t)W * H;
	uint32_t *img = malloc(N * sizeof *img), *rimg = malloc(N * sizeof *rimg);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = &font };
	struct canvas ref = { .px8 = rimg, .pitch8 = W, .w = W, .h = H, .font = &font };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct cv_rgba veil_c = hmd_tok(th->deep, 0.72f), glass_c = hmd_tok(th->glass, 1.0f),
	                     focus_c = hmd_tok(th->focus, 1.0f), line_c = hmd_tok(th->line, 1.0f), ink_c = hmd_tok(th->ink, 1.0f);
	const uint32_t veil = px_of(&veil_c, NULL), glass = px_of(&veil_c, &glass_c), focus = px_of(&veil_c, &focus_c),
	               track = px_of(&veil_c, &line_c);
	uint32_t fill;
	{
		uint32_t p = 0;
		struct canvas o = { .px8 = &p, .pitch8 = 1, .w = 1, .h = 1 };
		cv_fill(&o, 0, 0, 1, 1, &veil_c);
		cv_fill(&o, 0, 0, 1, 1, &line_c);
		cv_fill(&o, 0, 0, 1, 1, &ink_c);
		fill = p;
	}
	static struct dlg_host h, before;
	char why[512], what[1200];
	bool ok;

	/* 1. nothing up, a message up */
	{
		struct save_view v = { FROM, false, 0, 0 };
		dlg_host_init(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);
		draw(&c, &h, &v);
		ok = all_eq(&c, 0, (int)W, 0, (int)H, 0);
		h.up = true;
		h.kind = ARIEL_DLG_KIND_MESSAGE;
		draw(&c, &h, &v);
		ok &= all_eq(&c, 0, (int)W, 0, (int)H, 0);
		expect(ok, "1. no save dialog up (nothing, a message dialog) draws nothing");
	}

	/* 2..5, 9, 10: the list of three samples with an empty name among them */
	{
		const unsigned n = set_sample(true);
		for (unsigned f = 0; f < 3; f++) {
			state(&h, ARIEL_SAVE_MODE_LIST, n, f, 0);
			before = h;
			struct save_view v = { FROM, false, 0, 0 };
			draw(&c, &h, &v);
			if (f == 0) {
				ok = heading_is(&c, &ref, SAVED_TEXT, why, sizeof why);
				snprintf(what, sizeof what, "2. a list's heading: %s", why);
				expect(ok, what);
			}
			ok = rows_are(&c, 3, f, veil, glass, focus, why, sizeof why);
			snprintf(what, sizeof what, "%s four names, one empty: %s; at y 258 + i * 80, x 840 the veil",
			         f == 0 ? "3." : "4.", why);
			expect(ok && h.save_rows == 3, what);
			ok = panel_is(&c, &ref, &h, f, why, sizeof why);
			snprintf(what, sizeof what, "5. focus %u: %s", f, why);
			expect(ok, what);
			if (f == 1) {
				const bool hv = hints_are(&h, "Cancel", "Choose", why, sizeof why);
				const bool band = !all_eq(&c, 1000, UI_GRID_W - UI_EDGE, UI_HINT_Y, UI_HINT_Y + UI_PAD_PROMPT, veil);
				const unsigned hb = hint_shapes_bad(&c, th, "Cancel", "Choose", 0);
				snprintf(what, sizeof what, "9. a list: %s, the hint band %s, %u without their role's shape", why,
				         band ? "drawn" : "the veil only", hb);
				expect(hv && band && !hb, what);
			}
			expect(!memcmp(&before, &h, sizeof h), "10. the host byte-identical after the drawing");
		}
	}

	/* 6. the scroll */
	ok = scrolls(&c, 0, veil, focus, why, sizeof why);
	snprintf(what, sizeof what, "6. twenty rows, the focus to the 12th: %s", why);
	expect(ok, what);
	{
		static struct dlg_host hl;
		set_long();
		state(&hl, ARIEL_SAVE_MODE_LIST, NLONG, 11, 0);
		struct save_view v = { FROM, false, 412, 0 };
		hl.save_focus = 6;
		draw(&c, &hl, &v);
		const int t6 = v.top;
		hl.save_focus = 4;
		draw(&c, &hl, &v);
		const int t5 = v.top;
		const bool at5 = at(&c, 104, 248 + SAVED_LIST_PAD + 4 * 80 - t5 + 36) == focus;
		snprintf(what, sizeof what, "6. back up: the 7th keeps the scroll (%d), the 5th brings it to %d, its row %s",
		         t6, t5, at5 ? "focused at the box's top" : "not seen");
		expect(t6 == 412 && t5 == 320 && at5, what);
		const bool pure = save_draw_scroll(0, 0, 3) == 0 && save_draw_scroll(50, 2, 3) == 0 &&
		                  save_draw_scroll(0, 11, 20) == 412 && save_draw_scroll(412, 6, 20) == 412 &&
		                  save_draw_scroll(412, 4, 20) == 320 && save_draw_scroll(0, 19, 20) == 1052 &&
		                  save_draw_scroll(5000, 19, 20) == 1052 && save_draw_scroll(1052, 0, 20) == 0 &&
		                  save_draw_scroll(-7, 6, 7) == 12 && save_draw_scroll(0, 0, 0) == 0;
		expect(pure, "6. save_draw_scroll: nearest with the 10 px scroll-margin (none for 3 rows, 412 for the 12th of 20, "
		             "kept inside, the last 1052 = 1612 - 560 the end, past it clamped, back to the first 0, "
		             "7 rows (572 px) 12)");
	}

	/* 7. the empty list */
	{
		struct save_view v = { FROM, false, 0, 0 };
		memset(names, 0, sizeof names);
		state(&h, ARIEL_SAVE_MODE_LIST, 0, 0, 0);
		draw(&c, &h, &v);
		const bool head = heading_is(&c, &ref, SAVED_NONE, why, sizeof why);
		const bool row = at(&c, 104, 284) == focus && at(&c, 104, 248 + 80 + 36) == veil && at(&c, 88, 284) != veil &&
		                 all_eq(&c, 0, (int)W, 248 + 72 + 12, UI_HINT_Y - 4, veil);
		const bool nopanel = all_eq(&c, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H, veil);
		snprintf(what, sizeof what, "7. the empty list: %s; one OK row at 248 %s; the panel %s", why,
		         row ? "focused, its ring, nothing under it" : "wrong", nopanel ? "absent" : "drawn");
		expect(head && row && nopanel, what);
		const bool hv = hints_are(&h, "Cancel", "OK", why, sizeof why);
		const unsigned hb = hint_shapes_bad(&c, th, "Cancel", "OK", 0);
		snprintf(what, sizeof what, "9. the empty list: %s, %u without their role's shape", why, hb);
		expect(hv && !hb, what);
	}

	/* 8. mode 5 */
	{
		static const uint32_t rates[] = { 0, 40, 100 };
		for (unsigned i = 0; i < 3; i++) {
			memset(names, 0, sizeof names);
			snprintf(names[1], ARIEL_DIALOG_SAVE_NAME, "%s", SAMPLE[1].dir);   /* the first non-empty name */
			info_set(&infos[0], SAMPLE[1].title, SAMPLE[1].sub, SAMPLE[1].detail, SAMPLE[1].mtime);
			ok = bar_at(&c, rates[i], veil, track, fill, why, sizeof why);
			snprintf(what, sizeof what, "8. mode 5 at %u %%: %s", rates[i], why);
			expect(ok, what);
		}
		state(&h, ARIEL_SAVE_MODE_PROGRESS, 2, 0, 40);
		struct save_view v = { FROM, false, 0, 0 };
		draw(&c, &h, &v);
		const bool head = heading_is(&c, &ref, SAVED_SAVING, why, sizeof why);
		snprintf(what, sizeof what, "2. mode 5's heading: %s", why);
		expect(head, what);
		ok = panel_is(&c, &ref, &h, 0, why, sizeof why);
		uint32_t len = 0;
		const char *nm = save_list_name(&h, 0, &len);
		snprintf(what, sizeof what, "8. mode 5's panel: %s, named %.*s", why, (int)len, nm ? nm : "");
		expect(ok && nm && !strncmp(nm, "SAVE0002", len), what);
		const bool hv = hints_are(&h, NULL, NULL, why, sizeof why);
		const bool band = all_eq(&c, 0, (int)W, UI_HINT_Y, UI_HINT_Y + UI_PAD_PROMPT, veil);
		snprintf(what, sizeof what, "9. mode 5: %s, the hint band %s", why, band ? "the veil only" : "drawn");
		expect(hv && band, what);
	}

	/* 11. 2560 x 1080 */
	{
		const unsigned W2 = 2560;
		const int ox = (int)(W2 - W) / 2;
		uint32_t *i2 = malloc((size_t)W2 * H * sizeof *i2);
		struct canvas c2 = { .px8 = i2, .pitch8 = W2, .w = W2, .h = H, .font = &font };
		bool same = true;
		for (unsigned t = 0; t < 2; t++) {
			state(&h, t ? ARIEL_SAVE_MODE_PROGRESS : ARIEL_SAVE_MODE_LIST, set_sample(false), 1, 40);
			struct save_view v1 = { FROM, false, 0, 0 }, v2 = v1;
			draw(&c, &h, &v1);
			draw(&c2, &h, &v2);
			for (unsigned y = 0; y < H; y++)
				for (unsigned x = 0; x < W2; x++) {
					const uint32_t p = i2[(size_t)y * W2 + x];
					const bool in = (int)x >= ox && (int)x < ox + (int)W;
					same &= in ? p == img[(size_t)y * W + (x - (unsigned)ox)] : p == veil;
				}
		}
		snprintf(what, sizeof what, "11. 2560 x 1080 (the list, mode 5 at 40 %%): x %d..%d as the 1920 drawing, the rest the veil",
		         ox, ox + (int)W - 1);
		expect(same, what);
		free(i2);
	}

	/* 12. the date, the title's fallback */
	{
		char d[48], z[48] = "x", t[64];
		saved_date(1794944400, d, sizeof d);
		saved_date(0, z, sizeof z);
		static struct save_info none;
		saved_title(&none, "SAVE0009", 8, t, sizeof t);
		char t2[64];
		saved_title(&infos[0], "SAVE0003", 8, t2, sizeof t2);
		snprintf(what, sizeof what, "12. the date \"%s\", for 0 \"%s\"; a save with no record titled \"%s\", one with \"%s\"",
		         d, z, t, t2);
		expect(!strcmp(d, "17 Nov 2026 \xc2\xb7 19:40") && !z[0] && !strcmp(t, "SAVE0009") && !strcmp(t2, SAMPLE[0].title),
		       what);
	}

	/* 14. the ring whole */
	ok = ring_whole(&c, 0, veil, why, sizeof why);
	snprintf(what, sizeof what, "14. the focus ring whole: %s", why);
	expect(ok, what);


	/* 15. the words by disp_type and sys_type (the approved stand-ins of amendments 4 and 5) */
	{
		bool all = true;
		char bad[700] = "";
		struct save_view v = { FROM, false, 0, 0 };
		set_sample(false);
		for (uint32_t d = 1; d <= 3; d++) {
			state_f(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0, d, 0, 2, 0, 0);
			draw(&c, &h, &v);
			if (!heading_is(&c, &ref, SAVED_HEAD[d], why, sizeof why) && !bad[0])
				snprintf(bad, sizeof bad, "list %u: %s", d, why);
			all &= heading_is(&c, &ref, SAVED_HEAD[d], why, sizeof why);
			state_f(&h, ARIEL_SAVE_MODE_PROGRESS, 3, 0, 40, d, 0, 1, 0, 0);
			draw(&c, &h, &v);
			const bool b = heading_is(&c, &ref, SAVED_BAR[d], why, sizeof why);
			if (!b && !bad[0])
				snprintf(bad, sizeof bad, "bar %u: %s", d, why);
			all &= b;
		}
		static const struct { uint32_t sys, disp, bt; const char *want; } sw[] = {
			{ 1, 2, 0, "There is no saved data." },
			{ 2, 1, 1, "Save this data?" }, { 2, 2, 1, "Load this data?" }, { 2, 3, 1, "Delete this data?" },
			{ 3, 1, 1, "Overwrite this saved data?" },
			{ 4, 1, 0, "Not enough free space to save." }, { 8, 1, 0, "Not enough free space to save." },
			{ 6, 1, 0, "The saved data is corrupted." },
			{ 7, 1, 0, "Saved." }, { 7, 2, 0, "Loaded." }, { 7, 3, 0, "Deleted." },
		};
		for (size_t i = 0; i < sizeof sw / sizeof sw[0]; i++) {
			state_f(&h, ARIEL_SAVE_MODE_SYSMSG, 3, 0, 0, sw[i].disp, 0, 1, sw[i].sys, sw[i].bt);
			draw(&c, &h, &v);
			const bool b = heading_is(&c, &ref, sw[i].want, why, sizeof why);
			if (!b && !bad[0])
				snprintf(bad, sizeof bad, "type %u disp %u: %s", sw[i].sys, sw[i].disp, why);
			all &= b;
		}
		state_f(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0, 0, 0, 0, 0, 0);
		draw(&c, &h, &v);
		const bool legacy = heading_is(&c, &ref, SAVED_TEXT, why, sizeof why);
		snprintf(what, sizeof what, "15. the headings: lists and bars by disp_type 1..3, mode 3's eleven messages, a "
		         "request before the amendments \"%s\"%s%s", SAVED_TEXT, bad[0] ? "; first wrong: " : "", bad);
		expect(all && legacy, what);
	}

	/* 16, 17. title F's save list: the new item row first, the rows' lines by item_style */
	{
		memset(names, 0, sizeof names);
		snprintf(names[0], ARIEL_DIALOG_SAVE_NAME, "NOSAVE_X");
		for (unsigned i = 0; i < 3; i++) {
			snprintf(names[1 + i], ARIEL_DIALOG_SAVE_NAME, "%s", SAMPLE[i].dir);
			info_set(&infos[1 + i], SAMPLE[i].title, SAMPLE[i].sub, SAMPLE[i].detail, SAMPLE[i].mtime);
			infos[1 + i].has_size = true;
			infos[1 + i].size = 1234567u * (i + 1);
		}
		memset(&infos[0], 0, sizeof infos[0]);          /* the new item row's info (save_list_load: zero) */
		struct save_view v = { FROM, false, 0, 0 };
		state_f(&h, ARIEL_SAVE_MODE_LIST, 4, 1, 0, 1, 1, 1, 0, 0);
		uint32_t nl = 0;
		const bool rows = h.save_rows == 4 && dlg_host_save_is_new(&h, 0) && save_list_name(&h, 1, &nl) &&
		                  !strncmp(save_list_name(&h, 1, &nl), "SAVE0003", nl);
		draw(&c, &h, &v);
		const struct hmd_grid g = grid1080();
		struct saved_layout L;
		saved_layout(c.font, &g, &h, 0, 0, &L);
		const struct cv_rgba glass_t = hmd_tok(th->glass, 1.0f), focus_t = hmd_tok(th->focus, 1.0f),
		                     ink_t = hmd_tok(th->ink, 1.0f), dim_t = hmd_tok(th->dim, 1.0f),
		                     ground_t = hmd_tok(th->ground, 1.0f);
		/* each row against itself drawn alone (inset 4 px: the focus ring of a neighbour) */
		bool same = L.row_h == 2 * SET_ROW_PAD_Y + 40 + 36 && L.row_lines == 2;
		char val[SAVED_VALUE_MAX], firstbad[160] = "";
		for (unsigned i = 0; i < 4; i++) {
			const int y = L.rows_top + saved_row_y(&L, i);
			veil_only(&ref);
			if (i == 0)
				saved_row(&ref, &g, y, L.row_h, 2, SAVED_NEW, NULL, NULL, false, i == h.save_focus, &glass_t, &focus_t,
				          &ink_t, &dim_t, &ground_t);
			else {
				saved_value(&h, &infos[i], 0, val, sizeof val);
				saved_row(&ref, &g, y, L.row_h, 2, SAMPLE[i - 1].title, SAMPLE[i - 1].sub, val, true,
				          i == h.save_focus, &glass_t, &focus_t, &ink_t, &dim_t, &ground_t);
			}
			const bool r = y + L.row_h <= 248 + SAVED_LIST_MAX_H
			                       ? same_box(&c, &ref, MSGD_COL_X, MSGD_COL_X + MSGD_ROWS_W, y + 4, y + L.row_h - 4) : true;
			if (!r && !firstbad[0])
				snprintf(firstbad, sizeof firstbad, "row %u not as drawn alone", i);
			same &= r;
		}
		saved_value(&h, &infos[1], 0, val, sizeof val);
		const bool value = !strcmp(val, "17 Nov 2026 \xc2\xb7 19:40 \xc2\xb7 1.2 MB");
		snprintf(what, sizeof what, "16. F's save list: the new item row first, NOSAVE_X not a row (%s); 17. style 1: "
		         "rows %d tall, title / sub-title and \"%s\" at the second line's right%s%s",
		         rows ? "ok" : "wrong", L.row_h, val, firstbad[0] ? ": " : "", firstbad);
		expect(rows && same && value, what);
		/* the panel: the new item when focused, a save otherwise */
		h.save_focus = 0;
		draw(&c, &h, &v);
		veil_only(&ref);
		saved_panel(&ref, &g, NULL, NULL, 0, SAVED_NEW, th);
		const bool pnew = same_box(&c, &ref, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H);
		const bool hv = hints_are(&h, "Cancel", "Choose", why, sizeof why);
		const unsigned hb = hint_shapes_bad(&c, th, "Cancel", "Choose", 0);
		snprintf(what, sizeof what, "16. the new item focused: the panel \"%s\" alone %s; %s, %u without their role's shape",
		         SAVED_NEW, pnew ? "as drawn alone" : "wrong", why, hb);
		expect(pnew && hv && !hb, what);
		/* styles 0 and 2 */
		static const struct { uint32_t style; unsigned lines; bool low; } sty[] = { { 0, 2, false }, { 2, 1, false } };
		for (unsigned k = 0; k < 2; k++) {
			state_f(&h, ARIEL_SAVE_MODE_LIST, 4, 2, 0, 2, 0, sty[k].style, 0, 0);
			v = (struct save_view){ FROM, false, 0, 0 };
			draw(&c, &h, &v);
			saved_layout(c.font, &g, &h, 0, 0, &L);
			const int y = L.rows_top + saved_row_y(&L, 0);
			saved_value(&h, &infos[0 + 0], 0, val, sizeof val);
			veil_only(&ref);
			char v0[SAVED_VALUE_MAX];
			/* the load list's rows are the three saves (no new item): row 0 is SAMPLE[0], its info infos[0] */
			memcpy(&infos[0], &infos[1], sizeof infos[0]);
			saved_value(&h, &infos[0], 0, v0, sizeof v0);
			draw(&c, &h, &v);
			saved_row(&ref, &g, y, L.row_h, sty[k].lines, SAMPLE[0].title, SAMPLE[0].sub, v0, sty[k].low, false, &glass_t,
			          &focus_t, &ink_t, &dim_t, &ground_t);
			const bool r = L.row_lines == sty[k].lines && L.row_h == saved_row_h_n(sty[k].lines) &&
			               same_box(&c, &ref, MSGD_COL_X, MSGD_COL_X + MSGD_ROWS_W, y + 4, y + L.row_h - 4);
			snprintf(what, sizeof what, "17. a load list in style %u: %u line(s), rows %d tall, the row as drawn alone "
			         "(title%s, \"%s\" at the first line's right)%s", sty[k].style, L.row_lines, L.row_h,
			         sty[k].lines > 1 ? ", the sub-title under it" : "", v0, r ? "" : ": NOT");
			expect(r, what);
			memset(&infos[0], 0, sizeof infos[0]);
		}
	}

	/* 18. mode 3: the buttons, the hints, the panel */
	{
		set_sample(false);
		for (unsigned i = 0; i < 3; i++) {
			infos[i].has_size = false;
		}
		struct save_view v = { FROM, false, 0, 0 };
		state_f(&h, ARIEL_SAVE_MODE_SYSMSG, 3, 0, 0, 1, 0, 1, ARIEL_SAVE_SYS_OVERWRITE, ARIEL_MSG_BUTTONS_YES_NO);
		draw(&c, &h, &v);
		const bool two = h.buttons == 2 && at(&c, 104, 284) == focus && at(&c, 104, 248 + 80 + 36) == glass &&
		                 at(&c, 104, 248 + 160 + 36) == veil;
		const bool hy = hints_are(&h, NULL, NULL, why, sizeof why);
		struct hmd_hint hs[HMD_NHINTS];
		const unsigned nh = saved_hint_verbs(&h, hs);
		const bool hint_yes = nh == 1 && hs[0].act == PROMPT_OK && !strcmp(hs[0].verb, "Yes");
		const bool pv = panel_is(&c, &ref, &h, 0, why, sizeof why);
		unsigned hb = hint_shapes_bad(&c, th, NULL, "Yes", 0);
		h.focus = 1;
		draw(&c, &h, &v);
		hb += hint_shapes_bad(&c, th, NULL, "No", 0);
		const unsigned nh2 = saved_hint_verbs(&h, hs);
		const bool no = at(&c, 104, 284) == glass && at(&c, 104, 248 + 80 + 36) == focus && nh2 == 1 &&
		                !strcmp(hs[0].verb, "No");
		snprintf(what, sizeof what, "18. mode 3 OVERWRITE: Yes and No rows at 248 and 328 (%s), the hint OK \"Yes\" "
		         "then \"No\" (%s), no Back hint, %u without the cross; the panel %s",
		         two && no ? "the focus follows" : "wrong", hint_yes && no ? "ok" : "wrong", hb, why);
		expect(two && no && hint_yes && pv && !hy && !hb, what);
		memset(names, 0, sizeof names);
		state_f(&h, ARIEL_SAVE_MODE_SYSMSG, 0, 0, 0, 2, 0, 1, ARIEL_SAVE_SYS_NODATA, ARIEL_MSG_BUTTONS_OK);
		draw(&c, &h, &v);
		const bool one = h.buttons == 1 && at(&c, 104, 284) == focus && at(&c, 104, 248 + 80 + 36) == veil;
		const bool nopanel = all_eq(&c, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H, veil);
		const unsigned nh3 = saved_hint_verbs(&h, hs);
		hb = hint_shapes_bad(&c, th, NULL, "OK", 0);
		snprintf(what, sizeof what, "18. mode 3 NODATA with no name: one OK row %s, no panel %s, hint \"%s\"%s",
		         one ? "focused" : "wrong", nopanel ? "ok" : "drawn", nh3 ? hs[0].verb : "", hb ? " without the cross" : "");
		expect(one && nopanel && nh3 == 1 && !strcmp(hs[0].verb, "OK") && !hb, what);
	}

	/* 19. mode 5: the new item in the panel for a save not yet written */
	{
		memset(names, 0, sizeof names);
		struct save_view v = { FROM, false, 0, 0 };
		state_f(&h, ARIEL_SAVE_MODE_PROGRESS, 0, 0, 40, 1, 1, 1, 0, 0);
		draw(&c, &h, &v);
		const struct hmd_grid g = grid1080();
		veil_only(&ref);
		saved_panel(&ref, &g, NULL, NULL, 0, SAVED_NEW, th);
		const bool pnew = same_box(&c, &ref, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H);
		state_f(&h, ARIEL_SAVE_MODE_PROGRESS, 0, 0, 40, 2, 1, 1, 0, 0);
		draw(&c, &h, &v);
		const bool none = all_eq(&c, SET_PREV_X, SET_PREV_X + SET_PREV_W, SET_PREV_Y, SET_PREV_Y + SET_PREV_H, veil);
		snprintf(what, sizeof what, "19. F's bar of a save not yet written: the panel \"%s\" %s; a load bar: no panel %s",
		         SAVED_NEW, pnew ? "as drawn alone" : "wrong", none ? "ok" : "drawn");
		expect(pnew && none, what);
	}

	/* 13. save_list */
	const bool tree_ok = make_tree();
	expect(tree_ok, "13. the made-up tree under /tmp");
	if (tree_ok) {
		ok = list_reads(0, why, sizeof why);
		snprintf(what, sizeof what, "13. save_list: %s", why);
		expect(ok, what);
		ok = list_sizes(0, why, sizeof why);
		snprintf(what, sizeof what, "20. save_list: %s", why);
		expect(ok, what);
	}

	if (argc == 3 && !strcmp(argv[1], "--png"))
		previews(argv[2], &font);

	printf("== controls (each check must fail)\n");
	{
		const unsigned n = set_sample(true);
		state(&h, ARIEL_SAVE_MODE_LIST, n, 0, 0);
		struct save_view v = { FROM, false, 0, SAVED_CTL_ALL_NAMES };
		draw(&c, &h, &v);
		const bool f3 = !rows_are(&c, 3, 0, veil, glass, focus, why, sizeof why);
		printf("        with SAVED_CTL_ALL_NAMES: %s\n", why);
		if (f3)
			printf("        control seen failing: 3 (SAVED_CTL_ALL_NAMES)\n");
		expect(f3, "control: the rows check sees the empty name drawn as a row");

		state(&h, ARIEL_SAVE_MODE_LIST, n, 0, 0);
		v = (struct save_view){ FROM, false, 0, 0 };
		draw(&c, &h, &v);
		expect(!hint_shapes_bad(&c, th, "Cancel", "Choose", 0) && hint_shapes_bad(&c, th, "Cancel", "Choose", HINT_J_SWAP) == 2,
		       "control: the hints' shapes, the circle and the cross in each other's place are seen on both");
		expect(hint_shapes_bad(&c, th, "Cancel", "Choose", HINT_J_MOVED) == 2,
		       "control: the hints' shapes looked for one pixel left are seen on both");

		state(&h, ARIEL_SAVE_MODE_LIST, n, 2, 0);
		v = (struct save_view){ FROM, false, 0, SAVED_CTL_PANEL_FIRST };
		draw(&c, &h, &v);
		const bool f5 = !panel_is(&c, &ref, &h, 2, why, sizeof why);
		printf("        focus 2 with SAVED_CTL_PANEL_FIRST: %s\n", why);
		if (f5)
			printf("        control seen failing: 5 (SAVED_CTL_PANEL_FIRST)\n");
		expect(f5, "control: the panel check sees the first save, not the focused");

		const bool f14 = !ring_whole(&c, SAVED_CTL_PAD4, veil, why, sizeof why);
		printf("        with SAVED_CTL_PAD4: %s\n", why);
		if (f14)
			printf("        control seen failing: 14 (SAVED_CTL_PAD4)\n");
		expect(f14, "control: the ring check sees the old 4 px box clip the ring");

		{
			set_sample(false);
			struct save_view vh = { FROM, false, 0, SAVED_CTL_HEAD_FIXED };
			state_f(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0, 2, 0, 1, 0, 0);
			draw(&c, &h, &vh);
			const bool f15 = !heading_is(&c, &ref, SAVED_HEAD[2], why, sizeof why);
			printf("        a load list with SAVED_CTL_HEAD_FIXED: %s\n", why);
			expect(f15, "control: the heading check sees the words not following disp_type");
			struct save_view vl = { FROM, false, 0, SAVED_CTL_ONE_LINE };
			state_f(&h, ARIEL_SAVE_MODE_LIST, 3, 0, 0, 2, 0, 1, 0, 0);
			draw(&c, &h, &vl);
			const struct hmd_grid g = grid1080();
			const struct cv_rgba gl = hmd_tok(th->glass, 1.0f), fo = hmd_tok(th->focus, 1.0f), ik = hmd_tok(th->ink, 1.0f),
			                     dm = hmd_tok(th->dim, 1.0f), gr = hmd_tok(th->ground, 1.0f);
			char v1[SAVED_VALUE_MAX];
			saved_value(&h, &infos[1], 0, v1, sizeof v1);
			veil_only(&ref);
			const int y1 = 248 + SAVED_LIST_PAD + saved_row_h_n(2) + SET_GAP;
			saved_row(&ref, &g, y1, saved_row_h_n(2), 2, SAMPLE[1].title, SAMPLE[1].sub, v1, true, false, &gl, &fo, &ik,
			          &dm, &gr);
			const bool f17 = !same_box(&c, &ref, MSGD_COL_X, MSGD_COL_X + MSGD_ROWS_W, y1 + 4, y1 + saved_row_h_n(2) - 4);
			expect(f17, "control: the rows' check sees item_style ignored (one line)");
			infos[1].has_size = true;
			infos[1].size = 2048;
			char vd[SAVED_VALUE_MAX], vs[SAVED_VALUE_MAX];
			saved_value(&h, &infos[1], SAVED_CTL_VALUE_DATE, vd, sizeof vd);
			saved_value(&h, &infos[1], 0, vs, sizeof vs);
			printf("        the value with SAVED_CTL_VALUE_DATE \"%s\", without \"%s\"\n", vd, vs);
			expect(strcmp(vd, vs) != 0 && strstr(vs, "2.0 KB"), "control: the value check sees the size left out");
		}
		const bool f6 = !scrolls(&c, SAVED_CTL_NO_SCROLL, veil, focus, why, sizeof why);
		printf("        with SAVED_CTL_NO_SCROLL: %s\n", why);
		if (f6)
			printf("        control seen failing: 6 (SAVED_CTL_NO_SCROLL)\n");
		expect(f6, "control: the scroll check sees the focus out of view");

		if (tree_ok) {
			const bool f13a = !list_reads(SAVEL_CTL_ANY_META, why, sizeof why) && !list_point(SAVEL_CTL_ANY_META, 0) &&
			                  list_point(0, 0);
			printf("        with SAVEL_CTL_ANY_META: %s\n", why);
			if (f13a)
				printf("        control seen failing: 13 (SAVEL_CTL_ANY_META, a parameter missing taken whole)\n");
			expect(f13a, "control: the save_list check sees a metadata file without its five parameters taken");
			const bool f20c = !list_sizes(SAVEL_CTL_ANY_META, why, sizeof why);
			printf("        with SAVEL_CTL_ANY_META: %s\n", why);
			expect(f20c, "control: the record test sees a metadata file without its five parameters taken");
			const bool f20d = !list_sizes(SAVEL_CTL_META_SIZE, why, sizeof why);
			printf("        with SAVEL_CTL_META_SIZE: %s\n", why);
			expect(f20d, "control: the size check sees sce_sys/param.txt counted");
			const bool f13b = !list_reads(SAVEL_CTL_NO_MTIME, why, sizeof why) && !list_point(SAVEL_CTL_NO_MTIME, 1) &&
			                  list_point(0, 1);
			printf("        with SAVEL_CTL_NO_MTIME: %s\n", why);
			if (f13b)
				printf("        control seen failing: 13 (SAVEL_CTL_NO_MTIME, no folder mtime)\n");
			expect(f13b, "control: the save_list check sees no fallback to the folder's mtime");
			const bool f20a = !list_sizes(SAVEL_CTL_TOP_ONLY, why, sizeof why);
			printf("        with SAVEL_CTL_TOP_ONLY: %s\n", why);
			expect(f20a, "control: the size check sees the folder's first level only");
			const bool f20b = !list_sizes(SAVEL_CTL_FOLLOW, why, sizeof why);
			printf("        with SAVEL_CTL_FOLLOW: %s\n", why);
			expect(f20b, "control: the size check sees a link followed and counted");
			char cmd[300];
			snprintf(cmd, sizeof cmd, "rm -rf '%s'", tree);
			for (unsigned i = 0; i < sizeof REFUSED / sizeof REFUSED[0]; i++) {
				const bool seen = unrefused_whole(REFUSED[i].id, REFUSED[i].name);
				printf("        %s/%s without sd_save_dir's refusal: %s\n", REFUSED[i].id, REFUSED[i].name,
				       seen ? "read whole" : "not read");
				if (seen)
					printf("        control seen failing: %s (%s/%s read whole without the refusal)\n",
					       i < 2 ? "13" : "20", REFUSED[i].id, REFUSED[i].name);
				snprintf(what, sizeof what, "control: the refusal check of %s/%s sees a whole save there", REFUSED[i].id,
				         REFUSED[i].name);
				expect(seen, what);
			}
			if (system(cmd))
				printf("[warn] %s not removed\n", tree);
		}
	}

	free(img);
	free(rimg);
	free(afn);
	free(raw);
	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
