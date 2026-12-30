/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System's About, the drawing (DESIGN/screens.md "Settings, System (About)"): the
 * contributors' list, the open-source projects' list and the licence reader in the rows' place. The state and the rules are
 * launcher/about_screen.h's. Included by launcher/home.h before settings_scene: it draws with home.h's set_row_draw,
 * the storage list's scroll and fades (set_list_row_y, set_list_scroll, set_list_more, ui_clip, ui_mask) and wraps
 * with note_wrap, as every wrapped text of the launcher. Checked by shell/about_test.
 *
 *   the list    the header "Open-source software" (Title, as a storage's titles' header), then one Settings row per
 *               project, the name as the label and the licence's short name as the value; scrolled, clipped and faded
 *               as a storage's titles. The contributors' list the same: the header "Contributors", one row each, the
 *               name as the label and the role as the value (none: no value)
 *   the reader  the project's name as the header (Title, the same place), the text in Body ink from ABOUT_TEXT_Y, one
 *               ABOUT_LINE_H line each, ABOUT_VIS of them from the first line shown; the position bar at the rows'
 *               right edge: the track in the line token, the thumb in dim (about_bar_at)
 *
 * The text is read and wrapped once when it opens (about_text_sync, from the scene: a later frame of the same text
 * finds its lines cached), never per frame: its paragraphs (lines separated by an empty line) are joined into one
 * line each, then wrapped to the column's width at the screen's scale; an empty line stays between paragraphs.
 *
 * Declared deviation: the bar's track and thumb are square-ended 4 px rectangles (the renderer's pills are baked
 * horizontal shapes; a 4 px round end is under 2 px of difference).
 */
#ifndef ARIEL_LAUNCHER_ABOUT_DRAW_H
#define ARIEL_LAUNCHER_ABOUT_DRAW_H

#include "about_screen.h"

#define ABOUT_FILE_MAX  (1u << 20)      /* the largest text read (1 MiB; the GPL-2.0 is 18 KB) */

/* Append paragraph par (one line, its words separated by spaces) wrapped at max_w px. */
static inline bool about_text_put(const struct ui_font *f, struct about_text *t, const char *par, int max_w)
{
	unsigned want = (unsigned)strlen(par) / 8u + 8u;
	for (;;) {
		if (t->cap < t->n + want) {
			const unsigned cap = t->n + want;
			char (*l)[ABOUT_LINE_MAX] = realloc(t->line, (size_t)cap * ABOUT_LINE_MAX);
			if (!l)
				return false;
			t->line = l;
			t->cap = cap;
		}
		const unsigned room = t->cap - t->n, k = note_wrap(f, UI_BODY, par, max_w, t->line + t->n, room);
		if (k < room) {
			t->n += k;
			return true;
		}
		want *= 2;              /* it filled the room: maybe cut, wrap it again with more */
	}
}

/* The text of path read and wrapped for a screen h lines tall (the cache about_txt; again only when the path, the
 * height or the controls change). true: its lines are there; false: the file could not be read (the reader says so). */
static inline bool about_text_sync(const struct ui_font *f, unsigned h, const char *path)
{
	struct about_text *t = &about_txt;
	if (t->valid && t->h == h && t->ctl == about_ctl && !strcmp(t->path, path))
		return t->ok;
	t->valid = true;
	t->ok = false;
	t->h = h;
	t->ctl = about_ctl;
	t->n = 0;
	snprintf(t->path, sizeof t->path, "%s", path);
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return false;
	char *raw = malloc(ABOUT_FILE_MAX + 1), *par = malloc(ABOUT_FILE_MAX + 1);
	size_t len = 0;
	if (raw)
		len = fread(raw, 1, ABOUT_FILE_MAX, fp);
	const bool err = ferror(fp) != 0;
	fclose(fp);
	if (!raw || !par || err) {
		free(raw);
		free(par);
		return false;
	}
	raw[len] = 0;
	const int max_w = (int)((long)(ABOUT_TEXT_W + ((about_ctl & ABOUT_CTL_WRAP_WIDE) ? 120 : 0)) * (long)h / 1080);
	size_t pn = 0;
	bool ok = true;
	for (const char *l = raw; ok;) {
		const char *e = strchr(l, '\n');
		const size_t k = e ? (size_t)(e - l) : strlen(l);
		bool blank = true;
		for (size_t i = 0; i < k; i++)
			blank &= l[i] == ' ' || l[i] == '\t' || l[i] == '\r' || l[i] == '\f';
		if (!blank) {                   /* a line of the paragraph: joined to it with a space, tabs as spaces */
			if (pn)
				par[pn++] = ' ';
			for (size_t i = 0; i < k; i++)
				par[pn++] = l[i] == '\t' || l[i] == '\r' || l[i] == '\f' ? ' ' : l[i];
		}
		if ((blank || !e) && pn) {      /* the paragraph's end: wrapped, then an empty line before the next */
			par[pn] = 0;
			pn = 0;
			if (t->n) {
				ok = about_text_put(f, t, "", max_w);
				if (ok && t->n < t->cap)
					t->line[t->n++][0] = 0;
			}
			ok = ok && about_text_put(f, t, par, max_w);
		}
		if (!e)
			break;
		l = e + 1;
	}
	free(raw);
	free(par);
	t->ok = ok;
	return ok;
}

/* The list (enum about_list) in the rows' place: its header, the entries as rows (the focused one in the focus colour
 * with the ring), scrolled, clipped to the rows' box and faded past its ends, as a storage's titles. */
static inline void about_list_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h,
                                   int ox, const struct about_data *d, unsigned list, unsigned sel, const float rest[4],
                                   const float focus[4], const float ink[4], const float dim[4], const float ground[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const bool people = list == ABOUT_PEOPLE;
	const unsigned n = about_list_n(d, list);
	const int scroll = (about_ctl & ABOUT_CTL_LIST_STILL) ? 0 : set_list_scroll(sel);
	const unsigned c_under = L->under.n, c_img = L->img.n, c_over = L->over.n;
	ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
	        S(ui_baseline(f, UI_TITLE, SET_ROWS_Y + SET_SQ_PAD_TOP - scroll)), people ? ABOUT_BY_LABEL : ABOUT_OSS_LABEL,
	        ink);
	for (unsigned j = 0; j < n; j++) {
		const unsigned i = set_row_last(j, n, sel);
		const bool on = i == sel;
		set_row_draw(L, f, g, h, ox, set_list_row_y(i, scroll), on, on ? focus : rest, focus,
		             people ? d->contrib[i].name : d->proj[i].name,
		             !people ? d->proj[i].licence
		             : !d->contrib[i].role[0] && (about_ctl & ABOUT_CTL_NONE_VALUE) ? "None" : d->contrib[i].role,
		             on ? ground : ink, on ? ground : dim, false);
	}
	const int b0 = S(SET_BOX_Y), b1 = S(SET_BOX_Y + SET_BOX_H);
	ui_clip(&L->under, c_under, b0, b1);
	ui_clip(&L->img, c_img, b0, b1);
	ui_clip(&L->over, c_over, b0, b1);
	const bool more = set_list_more(n ? n : 1, scroll), less = scroll > 0;
	if (more || less) {
		const int ft = S(SET_BOX_H * SET_FADE_TOP_PC / 100), fb = S(SET_BOX_H * SET_FADE_BOT_PC / 100);
		const int m0 = less ? b0 : b0 - (int)h, m1 = more ? b1 : b1 + (int)h;
		ui_mask(&L->under, c_under, m0, ft, m1, fb);
		ui_mask(&L->img, c_img, m0, ft, m1, fb);
		ui_mask(&L->over, c_over, m0, ft, m1, fb);
	}
#undef S
}

/* The reader in the rows' place: the project's name, its text's lines from top (the cache, synced by the caller), the
 * position bar; a text that could not be read: one dim line saying so. */
static inline void about_text_draw(struct layers *L, const struct ui_font *f, unsigned h, int ox,
                                   const struct about_project *p, bool ok, unsigned top, const float ink[4],
                                   const float dim[4], const float line[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
	        S(ui_baseline(f, UI_TITLE, SET_ROWS_Y + SET_SQ_PAD_TOP)), p->name, ink);
	const unsigned n = ok ? about_txt.n : 0;
	if (!ok)
		ui_text(&L->over, f, UI_BODY, ox + S(ABOUT_TEXT_X), S(ui_baseline(f, UI_BODY, ABOUT_TEXT_Y)), ABOUT_TEXT_FAIL,
		        dim);
	for (unsigned k = 0; k < ABOUT_VIS && top + k < n; k++)
		if (about_txt.line[top + k][0])
			ui_text(&L->over, f, UI_BODY, ox + S(ABOUT_TEXT_X),
			        S(ui_baseline(f, UI_BODY, ABOUT_TEXT_Y + (int)k * ABOUT_LINE_H)), about_txt.line[top + k], ink);
	const struct about_bar b = about_bar_at(n, top);
	if (b.on) {
		const int x = ox + S(ABOUT_BAR_X), w = S(ABOUT_BAR_X + ABOUT_BAR_W) - S(ABOUT_BAR_X);
		ui_rect(&L->under, f, x, S(b.track_y), w, S(b.track_y + b.track_h) - S(b.track_y), line);
		ui_rect(&L->under, f, x, S(b.y), w, S(b.y + b.hh) - S(b.y), dim);
	}
#undef S
}

#endif /* ARIEL_LAUNCHER_ABOUT_DRAW_H */
