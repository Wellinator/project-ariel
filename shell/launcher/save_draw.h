/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title's save data dialog's drawing on the CPU canvas (dialog page
 * kind 5). THE UI TRACK'S FILE (DESIGN.md "Save data list", "Save progress"; the web prototype
 * shell/design/home.html, the CSS of .mdlg / .md-rows.list / .srow / .sprev / .md-pv / .pv-* and
 * mdLayout(), sdOpen(), sdBarOpen()). The rules and the state are launcher/dialog_host.h's (kind 5,
 * sdk/PROPOSAL-ime-dialog-channel.md Amendment 2, 6A, 7A); the saves' details are read by
 * launcher/save_list.h. Built on launcher/msg_draw.h (the message dialog's veil, from line, column,
 * rows and bar, its helpers reused).
 *
 *   save_draw(c, h, v, infos, th, now)
 *     c     launcher/canvas.h (either mode) over a full-screen layer at the mode's size, cleared to
 *           transparent by the caller; the grid as msg_draw.h's
 *     h     the dialog host; never written here. !dlg_host_save(h) draws nothing
 *     v     the caller's view: from (UTF-8 "<title> · saved data", built by the caller; NULL: "Saved
 *           data", mdLayout's words with no title), reduced (kept for the contract: nothing moves),
 *           top (the list's scroll, grid px: the caller keeps it between drawings and sets it to 0
 *           when a request opens; each drawing moves it by save_draw_scroll so the focus is in view,
 *           and writes it back), ctl (save_draw_test's controls)
 *     infos launcher/save_list.h's, save_list_count(h) of them (the rows', or mode 5's one)
 *     th    the user's theme (launcher/layout.h ui_themes)
 *     now   unused: nothing moves by itself
 *   returns 0 (the drawing changes only when the host's state or the infos do).
 *
 *   save_draw_scroll(prev_top, focus, rows): the list's scroll (grid px) with row `focus` of `rows`
 *     in view, scrollIntoView({ block: "nearest" })'s rule (mdLayout) with the row's scroll-margin
 *     of 10 px (its ring): a row above the view brings its top less 10 to the view's top, one below
 *     brings its bottom plus 10 to the view's bottom, one inside keeps the scroll; clamped to 0 ..
 *     the content's height less the view's.
 *
 * The drawing, in grid px (home.html):
 *   - the veil and the from line as msg_draw.h (.mdlg .veil, .md-from), from cut to 1154 px;
 *   - the heading in the text's place (.md-text, Body ink at x 124 from y 176, msg_draw.h's line
 *     breaking): "Choose saved data." on a list (SDTEXT), "There is no saved data." on the empty
 *     list (SDNONE), "Saving. Do not turn off the console." in mode 5 (SDSAVING);
 *   - mode 1 with rows (.md-rows.list: 760 wide from x 86 (margin 0 -10px), max-height 560px
 *     border-box, overflow hidden, padding 10px; .srow: 740 wide at x 96, 72 tall, 8 apart, radius
 *     18, glass, scroll-margin 10px 0; .srow.focused: the focus colour, the ground's ink, the ring):
 *     the box 32 px under the heading (.md-col gap 32px), the first row 10 px into it, the box as
 *     tall as its rows plus the padding, up to 560; each row the save's title in Body at the row's
 *     x + 28 and its date as the value (.srow .v: Body, dim, the ground's ink when focused)
 *     right-aligned at x + 740 - 28; everything clipped to the box (overflow hidden), the ring
 *     painted after the rows, as an outline: whole on a row in view (the box's 10 px around the
 *     rows and the scroll-margin hold it), cut only on a row scrolled partly out;
 *   - the empty list (mode 1, no rows; .md-rows not .list): one OK row, focused, as the message
 *     dialog's (msgd_row, the ring whole);
 *   - mode 5: msg_draw.h's bar in the rows' place (track, fill at the rate, "40%" at the right;
 *     the host clamps the rate to 100, drawn as at most 100), no rows;
 *   - the preview panel (.sprev.md-pv: (1288, 176), 536 x 640, radius 28, glass, 1 px line edge,
 *     padding 32) on a list with rows (the focused save) and in mode 5 (the first save named, the
 *     one being written): the save's title in Title ink (.sprev h2), broken at spaces to 470 px;
 *     its sub-title in Label dim 8 px under it (.sprev .note: margin-top 8px; empty: no line, the
 *     gap kept); its detail, a blank line and the date in Label ink 28 px under that (.md-pv .pv-d:
 *     margin-top 28px, pre-wrap, overflow-wrap anywhere: msg_draw.h's breaking; max-height 360px:
 *     at most 10 lines, the rest cut); the directory name in Label dim at the panel's foot
 *     (.sprev .src: bottom 28px; no dot: #pv-src has no <i>);
 *   - the hints at y 964 (hmd_hints): a list with rows Back "Cancel", OK "Choose"; the empty list
 *     Back "Cancel", OK "OK"; mode 5 none.
 *   The date is the save's mtime in local time, "14 Nov 2026 · 21:40" (home.html SDDATE: the day
 *   unpadded, the month's three letters, the hours and minutes two digits). Characters beyond
 *   Latin-1 are drawn and measured as '?' (ui_utf8_next, as msg_draw.h). A save's texts stop at
 *   their first NUL or at the field's size (128, 128, 1024 bytes: struct sd_param).
 * Amendments 4 and 5 (sdk/PROPOSAL-ime-dialog-channel-amendment4.md, -amendment5.md; the words
 * the approved stand-ins of options 18 and 26, Ariel's own, the console's unknown):
 *   - the heading by disp_type: a list "Choose where to save." (1), "Choose saved data to load." (2),
 *     "Choose saved data to delete." (3); a bar "Saving. Do not turn off the console." (1),
 *     "Loading." (2), "Deleting." (3); disp_type 0 (the host refuses it since libSceSaveDataDialog's
 *     step of amendment 5; only this header's tests and the host's controls still draw it) keeps
 *     the words above;
 *   - mode 3 (a system message): its words in the heading's place by sys_type and disp_type
 *     (saved_sys_text: NODATA "There is no saved data.", CONFIRM "Save / Load / Delete this data?",
 *     OVERWRITE "Overwrite this saved data?", NOSPACE and NOSPACE_CONTINUABLE "Not enough free
 *     space to save.", FILE_CORRUPTED "The saved data is corrupted.", FINISHED "Saved." / "Loaded."
 *     / "Deleted."), then the message dialog's buttons as its rows (msgd_row, msgd_label: "OK", or
 *     "Yes" and "No"; 72 tall, 8 apart, the focused one filled with its ring); the hint OK with the
 *     focused button's label, no Back hint (Back does nothing there, 15A); sys_value not drawn;
 *   - the "new saved data" row (20A): the list's first row, "New saved data" as its title, no value,
 *     no sub-title; focused, the panel shows "New saved data" alone (no record, no directory name).
 *     The panel of a bar or a message with no save shown shows it the same way when the host says
 *     so (dlg_host_save_pv_new: new_item with disp_type 1);
 *   - the rows' lines by item_style (22A; S's reading of H's names, the console's layout unknown):
 *     style 2 one line (the title, its value at the right: today's row); styles 0 and 1 two lines,
 *     the sub-title (Label, dim; tabs and breaks as spaces, cut with "...") under the title, the row
 *     2 x 16 + 40 + 36 = 108 tall; style 0 the value at the first line's right (title, date and
 *     size, sub-title), style 1 at the second line's right in Label (title, sub-title, date and
 *     size). The value is the date, " · ", the folder's size (save_list.h) written as Settings' sheet
 *     writes sizes ("1.2 MB": home.h size_text's rule); a request before them: the date alone, one
 *     line. The scroll follows the rows' height (save_draw_scroll_n).
 *   - modes 3 and 5's panel: the save the host shows (dlg_host_save_pv: the first name with a whole
 *     record), else the new item, else none.
 * Not drawn: the Home ("Menu") and Move hints (no glyphs yet, as msg_draw.h); the glass's blur; the
 * list's fade (none in the prototype's .md-rows.list); the rows' 160 ms colour transition.
 * Differs from the prototype: cut texts end in "..." (hmd_fit, Latin-1 atlas), not U+2026; at a
 * height other than 1080 the list's rows are placed from the box's top in the grid (one rounding,
 * so within 1 px of the unclipped place). The list's box with 10 px of padding on every side and
 * the rows' 10 px scroll-margin were added to the prototype for this drawing (it had padding 4px 0,
 * which clipped the ring): the ring (outline 4px, offset 6px) needs 10 px outside the row to be
 * seen whole (the author, 2026-11-29; home.html changed to match).
 * Ariel's own (no source; the author approved them, 2026-11-29):
 *   - a save with no record, or a record with an empty title, shows its directory name as its
 *     title (the row and the panel's heading);
 *   - a save whose mtime is 0 (no record, no folder) shows no date: no row value, and the panel's
 *     detail without the blank line and the date;
 *   - a row's title is cut with "..." to the row's width less its date (the CSS would wrap it and
 *     grow the row); the directory name at the panel's foot is cut to the panel's width;
 *   - the panel's title and sub-title have their tabs and line breaks drawn as spaces (CSS's
 *     white-space normal), and break only at spaces (hmd_wrap), at most 8 lines each;
 *   - mode 5's panel shows the first non-empty name's save (the prototype's list drops empty names;
 *     since amendment 5 the first with a whole record, S);
 *   - the view is not const: each drawing writes the list's scroll back to v->top (the caller
 *     sets it to 0 when a request opens);
 *   - the rows' placement at heights other than 1080 (above, within 1 px).
 *
 * Controls of shell/save_draw_test only (v->ctl): SAVED_CTL_NO_SCROLL (the scroll kept at 0),
 * SAVED_CTL_ALL_NAMES (every name of the request drawn as a row, the empty ones too),
 * SAVED_CTL_PANEL_FIRST (the panel shows the first row's save, not the focused one), SAVED_CTL_PAD4
 * (the prototype's old box: padding 4px 0, no side room, no scroll-margin: the ring clipped),
 * SAVED_CTL_ONE_LINE (item_style ignored: every row one line), SAVED_CTL_HEAD_FIXED (the words of
 * before the amendments whatever disp_type and sys_type), SAVED_CTL_VALUE_DATE (the value without
 * the size).
 */
#ifndef ARIEL_LAUNCHER_SAVE_DRAW_H
#define ARIEL_LAUNCHER_SAVE_DRAW_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "msg_draw.h"
#include "save_list.h"

enum { SAVED_CTL_NO_SCROLL = 1u << 0, SAVED_CTL_ALL_NAMES = 1u << 1, SAVED_CTL_PANEL_FIRST = 1u << 2,
       SAVED_CTL_PAD4 = 1u << 3, SAVED_CTL_ONE_LINE = 1u << 4, SAVED_CTL_HEAD_FIXED = 1u << 5,
       SAVED_CTL_VALUE_DATE = 1u << 6 };

struct save_view {
	const char *from;       /* UTF-8 "<title> · saved data"; NULL: "Saved data" */
	bool reduced;           /* reduced motion */
	int top;                /* the list's scroll, grid px: the caller's, 0 at each opening */
	unsigned ctl;           /* SAVED_CTL_*: save_draw_test's controls only */
};

#define SAVED_LIST_MAX_H 560    /* .mdlg .md-rows.list: max-height 560px (border-box); overflow hidden */
#define SAVED_LIST_PAD   10     /* .mdlg .md-rows.list: padding 10px, margin 0 -10px (the ring whole; the author, 2026-11-29) */
#define SAVED_ROW_MARGIN 10     /* .mdlg .md-rows.list .srow: scroll-margin 10px 0 */
#define SAVED_PAD4       4      /* SAVED_CTL_PAD4: the prototype's old padding 4px 0 */
#define SAVED_PV_D_GAP   28     /* .mdlg .md-pv .pv-d: margin-top 28px, Label (t28) */
#define SAVED_PV_D_MAX_H 360    /* .mdlg .md-pv .pv-d: max-height 360px; overflow hidden */
#define SAVED_WRAP_LINES 8      /* the panel's title and sub-title: lines at most (Ariel's) */

static const char SAVED_TEXT[] = "Choose saved data.";                      /* home.html SDTEXT */
static const char SAVED_NONE[] = "There is no saved data.";                 /* home.html SDNONE */
static const char SAVED_SAVING[] = "Saving. Do not turn off the console.";  /* home.html SDSAVING */
/* the words of amendments 4 (option 18) and 5 (option 26): the approved stand-ins, Ariel's own */
static const char *const SAVED_HEAD[4] = { SAVED_TEXT, "Choose where to save.", "Choose saved data to load.",
                                           "Choose saved data to delete." };       /* by disp_type (0: before them) */
static const char *const SAVED_BAR[4] = { SAVED_SAVING, SAVED_SAVING, "Loading.", "Deleting." };
static const char SAVED_NEW[] = "New saved data";
#define SAVED_VALUE_MAX 96      /* a row's value: "14 Nov 2026 · 21:40 · 1023.9 KB" and its NUL */

/* Mode 3's message by sys_type and disp_type (1..3); "" for a type the host does not show. */
static inline const char *saved_sys_text(uint32_t sys_type, uint32_t disp)
{
	const unsigned d = disp >= 1 && disp <= 3 ? disp - 1u : 0u;
	static const char *const confirm[3] = { "Save this data?", "Load this data?", "Delete this data?" };
	static const char *const finished[3] = { "Saved.", "Loaded.", "Deleted." };
	switch (sys_type) {
	case ARIEL_SAVE_SYS_NODATA: return "There is no saved data.";
	case ARIEL_SAVE_SYS_CONFIRM: return confirm[d];
	case ARIEL_SAVE_SYS_OVERWRITE: return "Overwrite this saved data?";
	case ARIEL_SAVE_SYS_NOSPACE:
	case ARIEL_SAVE_SYS_NOSPACE_CONTINUABLE: return "Not enough free space to save.";
	case ARIEL_SAVE_SYS_FILE_CORRUPTED: return "The saved data is corrupted.";
	case ARIEL_SAVE_SYS_FINISHED: return finished[d];
	default: return "";
	}
}

/* A list row's lines: 1 (the title, the value at its right) for item_style 2 and for disp_type 0
 * (not opened by the host, above); 2 for styles 0 and 1 (the sub-title under the title). */
static inline unsigned saved_lines(const struct dlg_host *h)
{
	return !h->disp_type || h->item_style == 2u ? 1u : 2u;
}
static inline int saved_row_h_n(unsigned lines)
{
	return 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line + (lines > 1 ? (int)ui_styles[UI_LABEL].line : 0);
}
static inline int saved_row_h(void) { return saved_row_h_n(1); }
static inline int saved_pitch(void) { return saved_row_h() + SET_GAP; }

/* A size as Settings' sheet writes it (launcher/home.h size_text: decimal units, one decimal from KB). */
static inline void saved_size(uint64_t b, char *out, size_t n)
{
	if (b < 1000ull)
		snprintf(out, n, "%llu bytes", (unsigned long long)b);
	else if (b < 1000000ull)
		snprintf(out, n, "%.1f KB", (double)b / 1e3);
	else if (b < 1000000000ull)
		snprintf(out, n, "%.1f MB", (double)b / 1e6);
	else
		snprintf(out, n, "%.1f GB", (double)b / 1e9);
}

/* The box's padding, the rows' scroll-margin, the box's room beside the rows (SAVED_CTL_PAD4: the old). */
static inline int saved_pad(unsigned ctl) { return (ctl & SAVED_CTL_PAD4) ? SAVED_PAD4 : SAVED_LIST_PAD; }
static inline int saved_margin(unsigned ctl) { return (ctl & SAVED_CTL_PAD4) ? 0 : SAVED_ROW_MARGIN; }
static inline int saved_side(unsigned ctl) { return (ctl & SAVED_CTL_PAD4) ? 0 : SAVED_LIST_PAD; }

/* The list's content height (its padding included) and its box's (at most 560), rows row_h tall. */
static inline int saved_content_h_(unsigned rows, int pad, int row_h)
{
	return rows ? 2 * pad + (int)rows * row_h + ((int)rows - 1) * SET_GAP : 0;
}
static inline int saved_box_h_(unsigned rows, int pad, int row_h)
{
	const int c = saved_content_h_(rows, pad, row_h);
	return c < SAVED_LIST_MAX_H ? c : SAVED_LIST_MAX_H;
}

static inline int save_draw_scroll_(int prev_top, unsigned focus, unsigned rows, int pad, int margin, int row_h)
{
	if (!rows)
		return 0;
	const int view = saved_box_h_(rows, pad, row_h), max = saved_content_h_(rows, pad, row_h) - view;
	int top = prev_top < 0 ? 0 : prev_top > max ? max : prev_top;
	const int a = pad + (int)(focus < rows ? focus : rows - 1) * (row_h + SET_GAP) - margin,
	          b = a + row_h + 2 * margin;
	if (a < top)
		top = a;
	else if (b > top + view)
		top = b - view;
	return top < 0 ? 0 : top > max ? max : top;
}

/* rows of one line (a request before amendment 5, item_style 2) */
static inline int save_draw_scroll(int prev_top, unsigned focus, unsigned rows)
{
	return save_draw_scroll_(prev_top, focus, rows, SAVED_LIST_PAD, SAVED_ROW_MARGIN, saved_row_h());
}
/* rows of `lines` lines (saved_lines) */
static inline int save_draw_scroll_n(int prev_top, unsigned focus, unsigned rows, unsigned lines)
{
	return save_draw_scroll_(prev_top, focus, rows, SAVED_LIST_PAD, SAVED_ROW_MARGIN, saved_row_h_n(lines));
}

/* The date of a save, home.html SDDATE ("14 Nov 2026 · 21:40", local time); "" for 0. */
static inline void saved_date(int64_t mtime, char *out, size_t n)
{
	static const char mon[12][4] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun",
	                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	struct tm tm;
	const time_t t = (time_t)mtime;
	if (!mtime || !localtime_r(&t, &tm)) {
		if (n)
			out[0] = 0;
		return;
	}
	snprintf(out, n, "%d %s %d \xc2\xb7 %02d:%02d", tm.tm_mday, mon[tm.tm_mon % 12], tm.tm_year + 1900, tm.tm_hour,
	         tm.tm_min);
}

/* A row's value: the date (a request before amendment 5: the date alone), then " · " and the size
 * when counted (amendment 5, 22A: "date and size"); "" when neither is known. */
static inline void saved_value(const struct dlg_host *h, const struct save_info *s, unsigned ctl, char *out, size_t n)
{
	char date[48] = "", size[32] = "";
	saved_date(s ? s->p.mtime : 0, date, sizeof date);
	if (h->disp_type && s && s->has_size && !(ctl & SAVED_CTL_VALUE_DATE))
		saved_size(s->size, size, sizeof size);
	snprintf(out, n, "%s%s%s", date, date[0] && size[0] ? " \xc2\xb7 " : "", size);
}

/* The rows the list draws: the host's (dialog_host.h "rows"); SAVED_CTL_ALL_NAMES every name. */
static inline unsigned saved_rows(const struct dlg_host *h, unsigned ctl)
{
	if (!dlg_host_save(h) || h->mode != ARIEL_SAVE_MODE_LIST)
		return 0;
	if (ctl & SAVED_CTL_ALL_NAMES)
		return h->save_count < ARIEL_DIALOG_SAVES_MAX ? h->save_count : ARIEL_DIALOG_SAVES_MAX;
	return h->save_rows;
}

static inline const char *saved_name(const struct dlg_host *h, unsigned i, unsigned ctl, uint32_t *len)
{
	if (ctl & SAVED_CTL_ALL_NAMES) {
		const char *s = h->save_names[i];
		const void *nul = memchr(s, 0, ARIEL_DIALOG_SAVE_NAME);
		*len = nul ? (uint32_t)((const char *)nul - s) : ARIEL_DIALOG_SAVE_NAME;
		return s;
	}
	return save_list_name(h, i, len);
}

/* A save's title as shown: its record's, else its directory name (Ariel's). */
static inline void saved_title(const struct save_info *s, const char *name, uint32_t len, char *out, size_t n)
{
	if (s && s->has && s->p.title[0])
		snprintf(out, n, "%.*s", (int)strnlen(s->p.title, sizeof s->p.title), s->p.title);
	else
		snprintf(out, n, "%.*s", (int)len, name ? name : "");
}

/* Where everything sits, in grid px (the bar's track in screen px, msg_draw.h's). */
struct saved_layout {
	const char *text;
	size_t len;
	int wrap_w;                     /* screen px */
	unsigned lines, shown;
	int text_top, text_h;
	bool list;                      /* mode 1 with rows: .md-rows.list */
	bool ok_row;                    /* mode 1, no rows: the OK row */
	unsigned rows;                  /* the list's rows */
	int rows_top;                   /* the rows' box (list) or the OK row (grid) */
	int box_h;                      /* the list's box */
	int top;                        /* the list's scroll */
	int pad, side;                  /* the box's padding, its room left and right of the rows */
	bool bar;
	int bar_top;
	unsigned rate;
	int track_x, track_w;           /* screen px */
	float fill_w;                   /* screen px */
	int pct_x;                      /* screen px */
	char pct[8];
	bool panel;
	unsigned pv;                    /* the panel's save: its place in the infos */
	bool pv_new;                    /* the panel shows the new item (no save) */
	int row_h;                      /* the list's rows (saved_lines) */
	unsigned row_lines;
	bool sys;                       /* mode 3: the message and its buttons */
	unsigned buttons;
};

static inline void saved_layout(const struct ui_font *f, const struct hmd_grid *g, const struct dlg_host *h, int top,
                                unsigned ctl, struct saved_layout *L)
{
	memset(L, 0, sizeof *L);
	const bool list = h->mode == ARIEL_SAVE_MODE_LIST, sys = h->mode == ARIEL_SAVE_MODE_SYSMSG;
	const unsigned rows = saved_rows(h, ctl);
	const unsigned d = h->disp_type <= 3u ? h->disp_type : 0u;
	L->text = sys ? saved_sys_text(h->sys_type, h->disp_type) : !list ? SAVED_BAR[d] : rows ? SAVED_HEAD[d] : SAVED_NONE;
	if (ctl & SAVED_CTL_HEAD_FIXED)
		L->text = !list && !sys ? SAVED_SAVING : rows || sys ? SAVED_TEXT : SAVED_NONE;
	L->len = strlen(L->text);
	L->wrap_w = hmd_s(g, MSGD_COL_W - 2 * MSGD_TEXT_PAD);
	for (size_t p = 0, a, b; p < L->len; L->lines++)
		p = msgd_line(f, L->text, L->len, p, L->wrap_w, 0, &a, &b);
	const unsigned line = ui_styles[UI_BODY].line, most = MSGD_TEXT_MAX_H / line;
	L->shown = L->lines < most ? L->lines : most;
	L->text_top = MSGD_COL_Y;
	L->text_h = (int)(L->shown * line);
	L->rows_top = L->text_top + L->text_h + MSGD_COL_GAP;
	L->row_lines = (ctl & SAVED_CTL_ONE_LINE) ? 1u : saved_lines(h);
	L->row_h = saved_row_h_n(L->row_lines);
	if (list && rows) {
		L->list = true;
		L->rows = rows;
		L->pad = saved_pad(ctl);
		L->side = saved_side(ctl);
		L->box_h = saved_box_h_(rows, L->pad, L->row_h);
		L->top = (ctl & SAVED_CTL_NO_SCROLL) ? 0
		                                     : save_draw_scroll_(top, h->save_focus, rows, L->pad, saved_margin(ctl),
		                                                         L->row_h);
		L->pv = (ctl & SAVED_CTL_PANEL_FIRST) ? 0 : h->save_focus;
		L->pv_new = dlg_host_save_is_new(h, L->pv);
		L->panel = save_list_count(h) > 0;
	} else if (list) {
		L->ok_row = true;
	} else {
		L->panel = save_list_count(h) > 0 || h->save_pv_new;
		L->pv_new = !save_list_count(h) && h->save_pv_new;
		L->pv = 0;
	}
	if (sys) {
		L->sys = true;
		L->row_h = saved_row_h();
		L->buttons = msgd_buttons(h);
	} else if (h->mode == ARIEL_SAVE_MODE_PROGRESS) {
		L->bar = true;
		L->bar_top = L->rows_top;
		L->rate = h->bar_rate > 100u ? 100u : h->bar_rate;
		snprintf(L->pct, sizeof L->pct, "%u%%", L->rate);
		const int tw = cv_tw(f, UI_BODY, L->pct), pmin = hmd_s(g, MSGD_PCT_MIN_W);
		L->track_x = hmd_x(g, MSGD_COL_X);
		L->track_w = hmd_s(g, MSGD_ROWS_W) - hmd_s(g, MSGD_BAR_GAP) - (tw > pmin ? tw : pmin);
		L->fill_w = (float)L->track_w * (float)L->rate / 100.0f;
		L->pct_x = hmd_x(g, MSGD_COL_X + MSGD_ROWS_W) - tw;
	}
}

/* Row i's top in the list's box (grid px from the box's top; negative or past box_h: not seen). */
static inline int saved_row_y(const struct saved_layout *L, unsigned i)
{
	return L->pad + (int)i * (L->row_h + SET_GAP) - L->top;
}

/* The hints: Back "Cancel" on a list (the empty one too), then OK "Choose" or "OK"; mode 3 OK with
 * the focused button's label (Back does nothing there: no Back hint); mode 5 none. */
static inline unsigned saved_hint_verbs(const struct dlg_host *h, struct hmd_hint hs[HMD_NHINTS])
{
	if (dlg_host_save(h) && h->mode == ARIEL_SAVE_MODE_SYSMSG && msgd_buttons(h)) {
		hs[0] = (struct hmd_hint){ PROMPT_OK, msgd_label(h, h->focus < msgd_buttons(h) ? h->focus : 0) };
		return 1;
	}
	if (!dlg_host_save(h) || h->mode != ARIEL_SAVE_MODE_LIST)
		return 0;
	hs[0] = (struct hmd_hint){ PROMPT_BACK, "Cancel" };
	hs[1] = (struct hmd_hint){ PROMPT_OK, h->save_rows ? "Choose" : "OK" };
	return 2;
}

/* A list row at grid y (in c's rows), row_h tall: the title left with the value at its right on
 * the first line; with lines 2 the sub-title under the title (Label, dim), the value moved to that
 * line's right when value_low (item_style 1: title, sub-title, date and size); the focus fill when on. */
static inline void saved_row(struct canvas *c, const struct hmd_grid *g, int y, int row_h, unsigned lines,
                             const char *label, const char *sub, const char *value, bool value_low, bool on,
                             const struct cv_rgba *glass, const struct cv_rgba *focus, const struct cv_rgba *ink,
                             const struct cv_rgba *dim, const struct cv_rgba *ground)
{
	const struct ui_font *f = c->font;
	hmd_box(c, g, MSGD_COL_X, y, MSGD_ROWS_W, row_h, HMD_ROW_R, on ? focus : glass, NULL);
	const int base = hmd_s(g, ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y));
	const int base2 = hmd_s(g, ui_baseline(f, UI_LABEL, y + SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line));
	const bool low = lines > 1 && value_low;
	const unsigned vst = low ? UI_LABEL : UI_BODY;
	const int vw = value && *value ? cv_tw(f, vst, value) : 0;
	const int full = hmd_s(g, MSGD_ROWS_W - 2 * SET_ROW_PAD_X);
	const int room = vw ? hmd_s(g, MSGD_ROWS_W - 2 * SET_ROW_PAD_X - SET_ROW_VGAP) - vw : full;
	char s[256];
	hmd_fit(f, UI_BODY, label, low ? full : room, s, sizeof s);
	cv_text(c, UI_BODY, hmd_x(g, MSGD_COL_X + SET_ROW_PAD_X), base, s, on ? ground : ink);
	if (lines > 1 && sub && *sub) {
		hmd_fit(f, UI_LABEL, sub, low ? room : full, s, sizeof s);
		cv_text(c, UI_LABEL, hmd_x(g, MSGD_COL_X + SET_ROW_PAD_X), base2, s, on ? ground : dim);
	}
	if (vw)
		cv_text(c, vst, hmd_x(g, MSGD_COL_X + MSGD_ROWS_W - SET_ROW_PAD_X) - vw, low ? base2 : base, value,
		        on ? ground : dim);
}

/* hmd_ring with its pixels kept within screen x [cx0, cx1) (the list's box, overflow hidden). */
static inline void saved_ring(struct canvas *c, const struct hmd_grid *g, int x, int y, int w, int h,
                              const struct cv_rgba *col, int cx0, int cx1)
{
	const int o = SET_RING_OFF + PS_SROW_RING_W;
	const int x0 = hmd_x(g, x - o), y0 = hmd_s(g, y - o), x1 = hmd_x(g, x + w + o), y1 = hmd_s(g, y + h + o);
	const float k = (float)g->h / 1080.0f, rw = PS_SROW_RING_W * k;
	const float ro = HMD_RING_OUT_R * k, W = (float)(x1 - x0), H = (float)(y1 - y0);
	for (int j = y0; j < y1; j++)
		for (int i = x0 > cx0 ? x0 : cx0; i < (x1 < cx1 ? x1 : cx1); i++) {
			const float px = (float)(i - x0) + 0.5f, py = (float)(j - y0) + 0.5f;
			const float cov = cv_rrect_cov(px, py, 0, 0, W, H, ro) -
			                  cv_rrect_cov(px, py, rw, rw, W - 2 * rw, H - 2 * rw, ro - rw);
			cv_blend(c, i, j, col, cov);
		}
}

/* A text broken at spaces in a style, its tabs and breaks as spaces; returns the lines drawn. */
static inline unsigned saved_words(struct canvas *c, const struct hmd_grid *g, unsigned st, const char *src, size_t n,
                                   int x, int top, int max_w, const struct cv_rgba *col)
{
	char t[256];
	snprintf(t, sizeof t, "%.*s", (int)strnlen(src, n), src);
	for (char *p = t; *p; p++)
		if (*p == '\n' || *p == '\t' || *p == '\r')
			*p = ' ';
	char lines[SAVED_WRAP_LINES][200];
	const unsigned k = hmd_wrap(c->font, st, t, max_w, lines, SAVED_WRAP_LINES);
	for (unsigned i = 0; i < k; i++)
		cv_text(c, st, hmd_x(g, x), hmd_s(g, ui_baseline(c->font, st, top + (int)i * (int)ui_styles[st].line)), lines[i],
		        col);
	return k;
}

/* The preview panel: a save's title, sub-title, detail and date, its directory name at the foot. */
static inline void saved_panel(struct canvas *c, const struct hmd_grid *g, const struct save_info *s, const char *name,
                               uint32_t len, const char *title, const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f);
	hmd_box(c, g, SET_PREV_X, SET_PREV_Y, SET_PREV_W, SET_PREV_H, HMD_PREV_R, &glass, &line);
	const int x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD, inner = SET_PREV_W - 2 * (SET_PREV_BORDER + SET_PREV_PAD);
	const int max_w = hmd_s(g, inner);
	int y = SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD;
	char t[256];
	if (title)
		snprintf(t, sizeof t, "%s", title);
	else
		saved_title(s, name, len, t, sizeof t);
	y += (int)saved_words(c, g, UI_TITLE, t, sizeof t, x, y, max_w, &ink) * (int)ui_styles[UI_TITLE].line;
	y += SET_NOTE_GAP;
	if (s)
		y += (int)saved_words(c, g, UI_LABEL, s->p.sub_title, sizeof s->p.sub_title, x, y, max_w, &dim) *
		     (int)ui_styles[UI_LABEL].line;
	y += SAVED_PV_D_GAP;
	/* the detail, a blank line, the date (pre-wrap, overflow-wrap anywhere, at most 360 px) */
	char d[sizeof s->p.detail + 64];   /* per drawing: no state kept (as msg_draw.h) */
	char date[48];
	saved_date(s ? s->p.mtime : 0, date, sizeof date);
	snprintf(d, sizeof d, "%.*s%s%s", s ? (int)strnlen(s->p.detail, sizeof s->p.detail) : 0, s ? s->p.detail : "",
	         date[0] ? "\n\n" : "", date);
	const size_t dl = strlen(d);
	const unsigned lh = ui_styles[UI_LABEL].line, most = SAVED_PV_D_MAX_H / lh;
	size_t p = 0;
	for (unsigned k = 0; k < most && p < dl; k++) {
		size_t a, b;
		p = msgd_line_st(f, UI_LABEL, d, dl, p, max_w, 0, &a, &b);
		char ln[sizeof d];
		memcpy(ln, d + a, b - a);
		ln[b - a] = 0;
		cv_text(c, UI_LABEL, hmd_x(g, x), hmd_s(g, ui_baseline(f, UI_LABEL, y + (int)(k * lh))), ln, &ink);
	}
	/* the directory name (.sprev .src: bottom 28px, no dot) */
	char dir[ARIEL_DIALOG_SAVE_NAME + 1], cut[64];
	snprintf(dir, sizeof dir, "%.*s", (int)len, name ? name : "");
	hmd_fit(f, UI_LABEL, dir, max_w, cut, sizeof cut);
	const int src_top = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_SRC_BOT - (int)lh;
	cv_text(c, UI_LABEL, hmd_x(g, x), hmd_s(g, ui_baseline(f, UI_LABEL, src_top)), cut, &dim);
}

static inline uint64_t save_draw(struct canvas *c, const struct dlg_host *h, struct save_view *v,
                                 const struct save_info *infos, const struct ui_theme *th, uint64_t now)
{
	(void)now;
	if (!dlg_host_save(h))
		return 0;
	const struct ui_font *f = c->font;
	const struct hmd_grid g = hmd_grid_of(c->w, c->h);
	const struct cv_rgba veil = hmd_tok(th->deep, 0.72f), ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f),
	                     glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ground = hmd_tok(th->ground, 1.0f), focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	const unsigned ninfo = save_list_count(h);
	cv_fill(c, 0, 0, (int)c->w, (int)c->h, &veil);
	const int oy0 = c->oy;
	c->oy = oy0 + ui_grid_oy(c->w, c->h);   /* the rest in the grid, at its place on the screen (layout.h) */

	/* who asks */
	char s[256];
	hmd_fit(f, UI_LABEL, v->from ? v->from : "Saved data", hmd_s(&g, MSGD_COL_W), s, sizeof s);
	cv_text(c, UI_LABEL, hmd_x(&g, MSGD_FROM_X), hmd_s(&g, ui_baseline(f, UI_LABEL, MSGD_FROM_Y)), s, &dim);

	/* the heading */
	struct saved_layout L;
	saved_layout(f, &g, h, v->top, v->ctl, &L);
	v->top = L.top;
	const int tx = hmd_x(&g, MSGD_COL_X + MSGD_TEXT_PAD);
	size_t p = 0;
	for (unsigned k = 0; k < L.shown && p < L.len; k++) {
		size_t a, b;
		p = msgd_line(f, L.text, L.len, p, L.wrap_w, 0, &a, &b);
		char ln[64];
		snprintf(ln, sizeof ln, "%.*s", (int)(b - a), L.text + a);
		cv_text(c, UI_BODY, tx, hmd_s(&g, ui_baseline(f, UI_BODY, L.text_top + (int)k * (int)ui_styles[UI_BODY].line)),
		        ln, &ink);
	}

	/* the list, clipped to its box: a canvas over the box's screen rows */
	if (L.list) {
		const int gy = c->oy - oy0;     /* the grid's top on the screen: the sub-canvas starts at the box's row */
		const int y0 = gy + hmd_s(&g, L.rows_top), y1 = gy + hmd_s(&g, L.rows_top + L.box_h);
		struct canvas sub = *c;
		sub.oy = oy0;
		const int top = y0 < (int)c->h ? y0 : (int)c->h, bot = y1 < (int)c->h ? y1 : (int)c->h;
		sub.h = (unsigned)(bot - top);
		if (c->px8)
			sub.px8 = c->px8 + (size_t)top * c->pitch8;
		else
			sub.px = c->px + (size_t)top * c->w;
		const int rh = L.row_h;
		for (unsigned i = 0; i < L.rows; i++) {
			const int y = saved_row_y(&L, i);
			if (y + rh <= 0 || y >= L.box_h)
				continue;
			const bool on = i == h->save_focus;
			if (dlg_host_save_is_new(h, i) && !(v->ctl & SAVED_CTL_ALL_NAMES)) {
				saved_row(&sub, &g, y, rh, L.row_lines, SAVED_NEW, NULL, NULL, false, on, &glass, &focus, &ink, &dim,
				          &ground);
				continue;
			}
			uint32_t len = 0;
			const char *name = saved_name(h, i, v->ctl, &len);
			const struct save_info *si = i < ninfo ? &infos[i] : NULL;
			char t[256], st[sizeof si->p.sub_title + 1], val[SAVED_VALUE_MAX];
			saved_title(si, name, len, t, sizeof t);
			snprintf(st, sizeof st, "%.*s", si ? (int)strnlen(si->p.sub_title, sizeof si->p.sub_title) : 0,
			         si ? si->p.sub_title : "");
			for (char *q = st; *q; q++)
				if (*q == '\n' || *q == '\t' || *q == '\r')
					*q = ' ';
			saved_value(h, si, v->ctl, val, sizeof val);
			saved_row(&sub, &g, y, rh, L.row_lines, t, st, val, h->item_style == 1u, on, &glass, &focus, &ink, &dim,
			          &ground);
		}
		if (h->save_focus < L.rows)
			saved_ring(&sub, &g, MSGD_COL_X, saved_row_y(&L, h->save_focus), MSGD_ROWS_W, rh, &focus,
			           hmd_x(&g, MSGD_COL_X - L.side), hmd_x(&g, MSGD_COL_X + MSGD_ROWS_W + L.side));
	}
	if (L.ok_row)
		msgd_row(c, &g, L.rows_top, saved_row_h(), "OK", true, &glass, &focus, &ink, &ground);
	for (unsigned i = 0; L.sys && i < L.buttons; i++)       /* mode 3: the message dialog's buttons */
		msgd_row(c, &g, L.rows_top + (int)i * (L.row_h + SET_GAP), L.row_h, msgd_label(h, i), i == h->focus, &glass,
		         &focus, &ink, &ground);
	if (L.bar) {
		struct msgd_layout B;   /* msgd_bar's fields only */
		memset(&B, 0, sizeof B);
		B.bar_top = L.bar_top;
		B.track_x = L.track_x;
		B.track_w = L.track_w;
		B.fill_w = L.fill_w;
		msgd_bar(c, &g, &B, &line, &ink);
		cv_text(c, UI_BODY, L.pct_x, hmd_s(&g, ui_baseline(f, UI_BODY, L.bar_top)), L.pct, &ink);
	}

	/* the panel */
	if (L.panel && L.pv_new)
		saved_panel(c, &g, NULL, NULL, 0, SAVED_NEW, th);
	else if (L.panel) {
		uint32_t len = 0;
		const char *name = save_list_name(h, L.pv, &len);
		saved_panel(c, &g, L.pv < ninfo ? &infos[L.pv] : NULL, name, len, NULL, th);
	}

	/* the hints */
	struct hmd_hint hs[HMD_NHINTS];
	const unsigned nh = saved_hint_verbs(h, hs);
	if (nh)
		hmd_hints(c, &g, hs, nh, th);
	c->oy = oy0;
	return 0;
}

#endif
