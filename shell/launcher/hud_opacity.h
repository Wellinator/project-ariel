/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the performance HUD's three user settings, its opacity, its size and its position (the
 * author, 2026-12-18 and 2026-12-19). Each is one choice for the whole HUD from a short list:
 *   opacity   100 / 80 / 60 / 40 / 20 %, 100 by default (the HUD as drawn); its plate and its text together. The
 *             author accepted that the low steps are hard to read over a bright picture
 *   size      Large / Medium / Small = 100 / 80 / 60 % of the three-column HUD, Medium by default; each size has its
 *             own type in the HUD's table (launcher/hud_draw.h hud_styles: text is never resampled) and its own
 *             geometry, scaled from Large's and rounded to whole pixels
 *   position  Top left / Top right / Bottom left / Bottom right, the screen's corners, Top left by default (the place
 *             the HUD always had); 96 px from the side edge and 64 px from the top or bottom edge at every size
 *             (launcher/hud_draw.h hud_box)
 *
 * Where they are chosen: the Home menu over a title (launcher/home_menu.h, the rows under the HUD's level: left / right
 * a step, confirm the next one, wrapping; seen on the HUD at once) and Settings > Performance (launcher/home.h; confirm
 * adjusts, left / right a step, confirm or back keeps the value shown, as the opacity's slider did from the start).
 * Each is the same value in both places, kept for the next titles and across a restart. Left / right: opacity and
 * size, right is the larger (as the level's row: right is more), stopping at the ends; position, right is the next
 * corner in the list's order, stopping at the ends. Confirm on the menu's row: the next in the list's order (100 ->
 * 80 .. 20 -> 100; Large -> Medium -> Small -> Large; Top left -> Top right -> Bottom left -> Bottom right -> Top left).
 *
 * Where they are kept: <root>/system_data/priv/arielos/, one file each, one line: "hud-opacity" "opacity <N>" (N one of
 * the five steps), "hud-size" "size large|medium|small", "hud-position" "position
 * top-left|top-right|bottom-left|bottom-right". The folder is the one the user's GPU clock and temperature limit live
 * in (system/libs/gpu_clock.h GCLK_DIR_REL, the launcher's g_gclk.data_dir: <root> is the saves' root, launcher.c
 * ariel_root_rule), so the user's system settings stay together; the files are this header's, not the power track's
 * contract (gpu_clock.h is not changed). Written as the limit is (system/libs/wgp_file.h wgpf_write_durable: a power
 * cut leaves the old line or the new one). A missing file reads as the default; a refused one (not "<word> <one of
 * the list>") as the default too, and says so.
 *
 * How they reach the HUD: the launcher writes them into the title's status page (system/libs/frame_ring.h
 * hud_opacity, hud_size and hud_corner, one writer, beside the level); the HUD's thread reads them there at every turn
 * (launcher/hud_live.h): the drawing scales every HUD pixel by the opacity (launcher/hud_draw.h hud_fade), draws the
 * size's geometry and type, and places the plate at the corner. Nothing here draws or writes on its own: the
 * navigation only asks (NAV_HUD_OPACITY, NAV_HUD_SIZE, NAV_HUD_POSITION), launcher.c writes.
 *
 * Header-only, no device; host tests: shell/menu_test (the menu's rows), shell/gclk_row_test (Settings' rows),
 * shell/hud_test (the drawing and the files).
 */
#ifndef ARIEL_LAUNCHER_HUD_OPACITY_H
#define ARIEL_LAUNCHER_HUD_OPACITY_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../../system/libs/wgp_file.h"

enum hudset_kind { HUDSET_OPACITY, HUDSET_SIZE, HUDSET_POSITION, HUDSET_N };
enum hud_corner { HUD_TOP_LEFT, HUD_TOP_RIGHT, HUD_BOTTOM_LEFT, HUD_BOTTOM_RIGHT, HUD_NCORNERS };   /* bit 0 right, bit 1 bottom */

#define HUDO_NAME       "hud-opacity"
#define HUDO_DEFAULT    100u
#define HUDO_STEP       20u
#define HUDO_MIN        20u
#define HUDO_MAX        100u
#define HUDO_LABEL      "HUD opacity"
#define HUDO_NOTE       "How solid the performance HUD is over the title: 100 % is solid; lower steps let the " \
	"picture show through and are hard to read over a bright scene. The Home menu over a title changes it too; " \
	"every title starts with it."
#define HUDS_NAME       "hud-size"
#define HUDS_DEFAULT    80u             /* Medium (the author, 2026-12-19) */
#define HUDS_LABEL      "HUD size"
#define HUDS_NOTE       "How large the performance HUD is over the title: Large, Medium or Small. Each size has its " \
	"own type, so the text stays sharp. The Home menu over a title changes it too; every title starts with it."
#define HUDP_NAME       "hud-position"
#define HUDP_DEFAULT    HUD_TOP_LEFT
#define HUDP_LABEL      "HUD position"
#define HUDP_NOTE       "Which corner of the screen the performance HUD sits in, with the same margins at every " \
	"size. The Home menu over a title changes it too; every title starts with it."

#define HUDSET_MAXV 5
struct hudset_def {
	const char *file, *word, *label;
	unsigned n, dflt;
	unsigned val[HUDSET_MAXV];      /* in the list's order (the confirm's) */
	const char *tok[HUDSET_MAXV];   /* the file's word for each */
	const char *text[HUDSET_MAXV];  /* what the rows show */
	int right;                      /* how a right press moves in the list: -1 toward its start (the larger), +1 on */
};
static const struct hudset_def hudset_defs[HUDSET_N] = {
	[HUDSET_OPACITY]  = { HUDO_NAME, "opacity", HUDO_LABEL, 5, HUDO_DEFAULT, { 100, 80, 60, 40, 20 },
	                      { "100", "80", "60", "40", "20" }, { "100 %", "80 %", "60 %", "40 %", "20 %" }, -1 },
	[HUDSET_SIZE]     = { HUDS_NAME, "size", HUDS_LABEL, 3, HUDS_DEFAULT, { 100, 80, 60 },
	                      { "large", "medium", "small" }, { "Large", "Medium", "Small" }, -1 },
	[HUDSET_POSITION] = { HUDP_NAME, "position", HUDP_LABEL, 4, HUDP_DEFAULT,
	                      { HUD_TOP_LEFT, HUD_TOP_RIGHT, HUD_BOTTOM_LEFT, HUD_BOTTOM_RIGHT },
	                      { "top-left", "top-right", "bottom-left", "bottom-right" },
	                      { "Top left", "Top right", "Bottom left", "Bottom right" }, 1 },
};

/* The tests' controls (0 in the launcher): a code defect each */
enum { HUDO_CTL_ANY = 1u << 0 };        /* the file's value accepted whatever it is (not one of the list) */

/* The rules on one setting's list (d): its place, its use, a step, the next, the text, the file's line, the load and
 * the save. Settings > Notifications' rows (launcher/notif_set.h) are lists of the same kind and use these too. */

/* v's place in d's list, or -1 */
static inline int uset_index(const struct hudset_def *d, unsigned v)
{
	for (unsigned i = 0; i < d->n; i++)
		if (d->val[i] == v)
			return (int)i;
	return -1;
}

static inline bool uset_valid(const struct hudset_def *d, unsigned v) { return uset_index(d, v) >= 0; }

/* The value the drawing uses: one of the list as it is, anything else the default. */
static inline unsigned uset_use(const struct hudset_def *d, unsigned v) { return uset_valid(d, v) ? v : d->dflt; }

/* Left (dir < 0) or right (dir > 0) a step, stopping at the list's ends. */
static inline unsigned uset_step(const struct hudset_def *d, unsigned v, int dir)
{
	const int i = uset_index(d, uset_use(d, v)), j = i + (dir > 0 ? d->right : dir < 0 ? -d->right : 0);
	return d->val[j < 0 ? 0 : j >= (int)d->n ? (int)d->n - 1 : j];
}

/* The next in the list, the last wrapping to the first (confirm on the menu's row, as the level's row wraps). */
static inline unsigned uset_next(const struct hudset_def *d, unsigned v)
{
	return d->val[((unsigned)uset_index(d, uset_use(d, v)) + 1u) % d->n];
}

static inline void uset_text(const struct hudset_def *d, unsigned v, char *out, size_t n)
{
	snprintf(out, n, "%s", d->text[uset_index(d, uset_use(d, v))]);
}

/* The file's line: 0 and *v one of the list, or -1 (refused). */
static inline int uset_parse(const struct hudset_def *d, const char *line, unsigned *v, unsigned ctl)
{
	char word[16], tok[24], tail[8];
	if (sscanf(line, "%15s %23s %7s", word, tok, tail) != 2 || strcmp(word, d->word))
		return -1;
	for (unsigned i = 0; i < d->n; i++)
		if (!strcmp(tok, d->tok[i])) {
			*v = d->val[i];
			return 0;
		}
	if (!(ctl & HUDO_CTL_ANY))
		return -1;
	*v = (unsigned)strtoul(tok, NULL, 10);  /* control: whatever it says */
	return 0;
}

/* The user's choice in data_dir: 0 read, 1 missing (the default), -1 refused (the default, why says). */
static inline int uset_load(const struct hudset_def *d, const char *data_dir, unsigned *v, unsigned ctl, char *why,
                            size_t wn)
{
	char path[PATH_MAX], line[64];
	struct stat st;
	wgpf_path(path, sizeof path, data_dir, d->file);
	*v = d->dflt;
	if (stat(path, &st)) {
		snprintf(why, wn, "no %s: %s %s", path, d->word, d->tok[uset_index(d, *v)]);
		return 1;
	}
	wgpf_read_line(path, line, sizeof line);
	if (uset_parse(d, line, v, ctl)) {
		*v = d->dflt;
		snprintf(why, wn, "%s refused ('%.40s'): %s %s", path, line, d->word, d->tok[uset_index(d, *v)]);
		return -1;
	}
	snprintf(why, wn, "%s: %s %s", path, d->word, uset_valid(d, *v) ? d->tok[uset_index(d, *v)] : "?");
	return 0;
}

/* The launcher's write: the folder made if missing, the line written durably. 0 ok, -1. */
static inline int uset_save(const struct hudset_def *d, const char *data_dir, unsigned v, char *why, size_t wn)
{
	char text[48], part[PATH_MAX];
	if (!uset_valid(d, v)) {
		snprintf(why, wn, "%u is not one of the %s's values", v, d->word);
		return -1;
	}
	snprintf(part, sizeof part, "%s", data_dir);
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	mkdir(part, 0755);
	const int n = snprintf(text, sizeof text, "%s %s\n", d->word, d->tok[uset_index(d, v)]);
	return wgpf_write_durable(data_dir, d->file, (const wgpv_u8 *)text, (size_t)n, NULL, why, wn);
}

/* The HUD's three, by kind */
#define HUDSET_DEF(kind) (&hudset_defs[(kind) < HUDSET_N ? (kind) : 0])
static inline int hudset_index(unsigned kind, unsigned v) { return uset_index(HUDSET_DEF(kind), v); }
static inline bool hudset_valid(unsigned kind, unsigned v) { return uset_valid(HUDSET_DEF(kind), v); }
static inline unsigned hudset_use(unsigned kind, unsigned v) { return uset_use(HUDSET_DEF(kind), v); }
static inline unsigned hudset_step(unsigned kind, unsigned v, int dir) { return uset_step(HUDSET_DEF(kind), v, dir); }
static inline unsigned hudset_next(unsigned kind, unsigned v) { return uset_next(HUDSET_DEF(kind), v); }
static inline void hudset_text(unsigned kind, unsigned v, char *out, size_t n) { uset_text(HUDSET_DEF(kind), v, out, n); }
static inline int hudset_parse(unsigned kind, const char *line, unsigned *v, unsigned ctl)
{
	return uset_parse(HUDSET_DEF(kind), line, v, ctl);
}
static inline int hudset_load(unsigned kind, const char *data_dir, unsigned *v, unsigned ctl, char *why, size_t wn)
{
	return uset_load(HUDSET_DEF(kind), data_dir, v, ctl, why, wn);
}
static inline int hudset_save(unsigned kind, const char *data_dir, unsigned v, char *why, size_t wn)
{
	return uset_save(HUDSET_DEF(kind), data_dir, v, why, wn);
}

/* The opacity's names (percent), as they were before the size and the position */
static inline bool hudo_valid(unsigned pct) { return hudset_valid(HUDSET_OPACITY, pct); }
static inline unsigned hudo_use(unsigned pct) { return hudset_use(HUDSET_OPACITY, pct); }
static inline unsigned hudo_step(unsigned pct, int dir) { return hudset_step(HUDSET_OPACITY, pct, dir); }
static inline unsigned hudo_next(unsigned pct) { return hudset_next(HUDSET_OPACITY, pct); }
static inline void hudo_text(unsigned pct, char *out, size_t n) { hudset_text(HUDSET_OPACITY, pct, out, n); }
static inline int hudo_load(const char *data_dir, unsigned *pct, unsigned ctl, char *why, size_t wn)
{
	return hudset_load(HUDSET_OPACITY, data_dir, pct, ctl, why, wn);
}
static inline int hudo_save(const char *data_dir, unsigned pct, char *why, size_t wn)
{
	return hudset_save(HUDSET_OPACITY, data_dir, pct, why, wn);
}

/* Settings' adjustment of one of the three rows (launcher/home.h): adjusting (adj, kind the row's setting, val the
 * value shown) and a pick to write (save, taken by the launcher). Values, never a pointer: copied with the state
 * (home.h ui_neighbours). One at a time: the adjustment holds the focus on its row. */
struct hudo_ui {
	bool adj;
	unsigned kind;          /* enum hudset_kind */
	unsigned val;
	bool save;
	unsigned ctl;           /* HUDO_UI_CTL_* (0; set by a test) */
};
enum { HUDO_UI_CTL_SAVE_IN_NAV = 1u << 0 };     /* control: the pick asks nothing */

/* The pad on kind's row of the table tab (ntab lists; row: the row is focused) or inside the adjustment; true when it
 * took the input (*moved: something changed). saved: kind's value in its file now (the adjustment's own kind while
 * adjusting). The HUD's rows pass hudset_defs (hudo_nav), Settings > Notifications' rows nset_defs (notif_set.h). */
static inline bool uset_nav(struct hudo_ui *u, const struct hudset_def *tab, unsigned ntab, unsigned kind, unsigned saved,
                            bool row, int dx, bool back, bool ok, bool *moved)
{
	*moved = false;
	if (u->adj) {
		const struct hudset_def *d = &tab[u->kind < ntab ? u->kind : 0];
		if (back || ok) {
			u->adj = false;
			if (!(u->ctl & HUDO_UI_CTL_SAVE_IN_NAV) && u->val != uset_use(d, saved))
				u->save = true;
			*moved = true;
		} else if (dx) {
			const unsigned to = uset_step(d, u->val, dx);
			*moved = to != u->val;
			u->val = to;
		}
		return true;
	}
	if (ok && row) {
		u->adj = true;
		u->kind = kind < ntab ? kind : 0;
		u->val = uset_use(&tab[u->kind], saved);
		*moved = true;
		return true;
	}
	return false;
}
static inline bool hudo_nav(struct hudo_ui *u, unsigned kind, unsigned saved, bool row, int dx, bool back, bool ok,
                            bool *moved)
{
	return uset_nav(u, hudset_defs, HUDSET_N, kind, saved, row, dx, back, ok, moved);
}

#endif
