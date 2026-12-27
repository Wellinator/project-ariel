/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System's About: the contributors' list, the open-source projects' list and the licence
 * reader, in the rows' place (DESIGN/screens.md "Settings, System (About)"; the grammar of Advanced's WGP map, which opens there too). The
 * state, the words and the rules; the drawing is launcher/about_draw.h (included by home.h), the rows are
 * launcher/settings.h's, the data main's launcher/about.h. Checked by shell/about_test.
 *
 *   ABOUT_ROWS   System's rows; confirm on "Contributors" opens their list (list ABOUT_PEOPLE), on "Open-source
 *                software" the projects' (list ABOUT_OSS), the first entry focused
 *   ABOUT_LIST   the entries as Settings rows: a contributor's name and role (the author, 2026-12-22: the creator
 *                marked "Creator"), or a project's name and licence; up / down move; confirm opens a project's text
 *                (a contributor has none: nothing); back or left return to the rows (the row that opened it focused)
 *   ABOUT_TEXT   its licence text, wrapped to the column once when it opens (about_draw.h about_text_sync); up / down
 *                scroll one line (a held direction repeats, as every move), the shoulders one page (ABOUT_VIS lines),
 *                clamped at the top and at the end; back or left return to the list (the same project focused)
 *
 * Navigation only changes these values (a copy of the state, home.h ui_neighbours, is safe); the text and its lines
 * are the reader's cache (about_txt), filled by the drawing's sync, never by the navigation.
 */
#ifndef ARIEL_LAUNCHER_ABOUT_SCREEN_H
#define ARIEL_LAUNCHER_ABOUT_SCREEN_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "about.h"              /* main's data (sdk/PROPOSAL-about-data.md step 2) */
#include "layout.h"

enum about_at { ABOUT_ROWS, ABOUT_LIST, ABOUT_TEXT };
enum about_list { ABOUT_OSS, ABOUT_PEOPLE };
struct about_ui {
	unsigned at;                    /* enum about_at */
	unsigned list;                  /* enum about_list: the list open (ABOUT_LIST, ABOUT_TEXT) */
	unsigned sel;                   /* the list's focused entry */
	unsigned top;                   /* the reader's first line shown */
};

/* The rows' words (launcher/settings.h settings_build) */
#define ABOUT_SW_LABEL   "System Software"      /* confirm opens the update's page: launcher/update_screen.h */
#define ABOUT_SW_NAME    "ArielOS"
#define ABOUT_SW_NOTE    "The console's system software, and the build this image was made from."
#define ABOUT_BY_LABEL   "Contributors"
#define ABOUT_BY_NOTE    "The people who make Project Ariel, its creator first. Select to see them."
#define ABOUT_BY_MORE    "%.*s and %u more"     /* the row's value with several: the first's name (at most
                                                 * ABOUT_BY_NAME_MAX bytes, cut at a character's start) and the others' count */
#define ABOUT_BY_NAME_MAX 60u
#define ABOUT_BY_NONE    "A contributor to Project Ariel."      /* a contributor's panel with no role */
#define ABOUT_REPO_LABEL "Source code"
#define ABOUT_REPO_NOTE  "The official repository, %s: the system's source code, its history and its licence."

#define ABOUT_OSS_LABEL  "Open-source software"
#define ABOUT_OSS_NOTE   "The open-source projects ArielOS is built on, each under its own licence. Select to read them."
#define ABOUT_LIST_HINT  "Select"
#define ABOUT_TEXT_FAIL  "The licence text could not be read."

/* The reader's place (design px; DESIGN/screens.md): the header as a storage's titles' (home.h SET_SQ_H: Title,
 * padding 6 / 14, 60 tall), the text SET_GAP under it from the rows' x + 28 (the rows' text), 664 wide (the rows'
 * text width), Body lines down to the rows' box's foot less its padding (home.h SET_BOX_Y + SET_BOX_H - SET_BOX_PAD:
 * 944); the bar at the rows' right edge, 4 wide, the text's lines tall. */
#define ABOUT_HEAD_H     60
#define ABOUT_TEXT_X     (SET_ROWS_X + SET_ROW_PAD_X)
#define ABOUT_TEXT_W     (SET_ROW_W - 2 * SET_ROW_PAD_X)
#define ABOUT_TEXT_Y     (SET_ROWS_Y + ABOUT_HEAD_H + SET_GAP)
#define ABOUT_FOOT       944
#define ABOUT_LINE_H     40              /* Body's line (launcher/ui.h ui_styles[UI_BODY].line) */
#define ABOUT_VIS        ((ABOUT_FOOT - ABOUT_TEXT_Y) / ABOUT_LINE_H)    /* 17 lines: a page */
#define ABOUT_BAR_W      4
#define ABOUT_BAR_X      (SET_ROWS_X + SET_ROW_W - ABOUT_BAR_W)
#define ABOUT_BAR_MIN    32              /* the thumb's least height */
#define ABOUT_LINE_MAX   200             /* a wrapped line's bytes (home.h note_wrap's lines) */

/* The tests' controls (shell/about_test), 0 in the launcher: a code defect each */
enum {
	ABOUT_CTL_BACK_RESETS = 1u << 0,        /* back loses the focus: the list's first project, System's first row */
	ABOUT_CTL_NO_CLAMP    = 1u << 1,        /* the end not clamped: the text scrolls until its last line is the top */
	ABOUT_CTL_PAGE_PLUS   = 1u << 2,        /* a page is ABOUT_VIS + 1 lines */
	ABOUT_CTL_BAR_STILL   = 1u << 3,        /* the bar's thumb stays at the top */
	ABOUT_CTL_WRAP_WIDE   = 1u << 4,        /* the text wrapped 120 px wider than its column */
	ABOUT_CTL_SAMPLE_AS_BOARD = 1u << 5,    /* the stand-in's samples claim the board's source */
	ABOUT_CTL_PEOPLE_AS_OSS = 1u << 6,      /* "Contributors" opens the projects' list */
	ABOUT_CTL_PEOPLE_OPEN = 1u << 7,        /* confirm on a contributor opens a text (the project's at its index) */
	ABOUT_CTL_BY_COUNT_ALL = 1u << 8,       /* "Contributors"' value counts the first among the others */
	ABOUT_CTL_LIST_STILL  = 1u << 9,        /* a list not scrolled: its focused entry past the box's foot */
	ABOUT_CTL_BY_NO_UNKNOWN = 1u << 10,     /* "Contributors"' value never "Not known" (no names, an empty first name) */
	ABOUT_CTL_BY_CUT_BYTE = 1u << 11,       /* "Contributors"' value cuts the first name at a byte, not a character */
	ABOUT_CTL_NONE_NOTE   = 1u << 12,       /* a contributor with no role: the panel "Role: ." for ABOUT_BY_NONE */
	ABOUT_CTL_NONE_VALUE  = 1u << 13,       /* a contributor with no role: its row draws "None" as the value */
};
static unsigned about_ctl;

/* The reader's cache: the open text, read and wrapped once (about_draw.h about_text_sync), keyed by its path, the
 * screen's height (the atlas's widths are the screen's) and the controls. ok false: the file could not be read. */
struct about_text {
	bool valid, ok;
	char path[ABOUT_PATH_MAX];
	unsigned h, ctl;
	unsigned n, cap;
	char (*line)[ABOUT_LINE_MAX];
};
static struct about_text about_txt;

/* The lines of path's text as last wrapped (0: not wrapped yet, or not read). */
static inline unsigned about_text_lines(const char *path)
{
	return about_txt.valid && about_txt.ok && path && !strcmp(about_txt.path, path) ? about_txt.n : 0;
}

/* The last first line of a text of n lines (its end at the reader's foot). */
static inline unsigned about_max_top(unsigned n)
{
	if (about_ctl & ABOUT_CTL_NO_CLAMP)
		return n ? n - 1 : 0;
	return n > ABOUT_VIS ? n - ABOUT_VIS : 0;
}
static inline unsigned about_page(void)
{
	return ABOUT_VIS + ((about_ctl & ABOUT_CTL_PAGE_PLUS) ? 1 : 0);
}

/* The entries of the list a->list in d (each capped at its array). */
static inline unsigned about_list_n(const struct about_data *d, unsigned list)
{
	if (!d)
		return 0;
	if (list == ABOUT_PEOPLE)
		return d->ncontrib < ABOUT_CONTRIB_MAX ? d->ncontrib : ABOUT_CONTRIB_MAX;
	return d->nproj < ABOUT_PROJECTS_MAX ? d->nproj : ABOUT_PROJECTS_MAX;
}

/* One input on the list or the reader (n: the open list's entries; nlines: the open text's lines). true: something
 * moved. */
static inline bool about_nav(struct about_ui *a, unsigned n, unsigned nlines, int dx, int dy, int sh, bool back,
                             bool ok)
{
	if (a->at == ABOUT_TEXT) {
		if (back || dx < 0) {
			a->at = ABOUT_LIST;
			a->top = 0;
			if (about_ctl & ABOUT_CTL_BACK_RESETS)
				a->sel = 0;
			return true;
		}
		const long step = sh ? (long)sh * (long)about_page() : dy;
		if (!step)
			return false;
		long t = (long)a->top + step;
		const long mx = (long)about_max_top(nlines);
		t = t < 0 ? 0 : t > mx ? mx : t;
		if ((unsigned)t == a->top)
			return false;
		a->top = (unsigned)t;
		return true;
	}
	if (a->at == ABOUT_LIST) {
		if (back || dx < 0) {
			a->at = ABOUT_ROWS;
			return true;
		}
		if (ok) {
			if (a->sel >= n || (a->list == ABOUT_PEOPLE && !(about_ctl & ABOUT_CTL_PEOPLE_OPEN)))
				return false;
			a->at = ABOUT_TEXT;
			a->top = 0;
			return true;
		}
		const int to = (int)a->sel + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
		if (!dy || to < 0 || to >= (int)n)
			return false;
		a->sel = (unsigned)to;
		return true;
	}
	return false;
}

/* The position bar of a text of n lines from line top (design px): the track [ABOUT_TEXT_Y, + ABOUT_VIS lines), the
 * thumb's top y and height hh, its height the shown share of the text (at least ABOUT_BAR_MIN), its travel the scroll's
 * share of the last first line. on false: the text fits, no bar. */
struct about_bar { bool on; int track_y, track_h, y, hh; };
static inline struct about_bar about_bar_at(unsigned n, unsigned top)
{
	struct about_bar b = { false, ABOUT_TEXT_Y, ABOUT_VIS * ABOUT_LINE_H, ABOUT_TEXT_Y, 0 };
	if (n <= ABOUT_VIS)
		return b;
	b.on = true;
	const int th = (int)((long)b.track_h * ABOUT_VIS / (long)n);
	b.hh = th > ABOUT_BAR_MIN ? th : ABOUT_BAR_MIN;
	const unsigned mx = n - ABOUT_VIS, t = top < mx ? top : mx;
	if (!(about_ctl & ABOUT_CTL_BAR_STILL))
		b.y = b.track_y + (int)(((long)(b.track_h - b.hh) * t + mx / 2) / mx);
	return b;
}

#endif /* ARIEL_LAUNCHER_ABOUT_SCREEN_H */
