/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Advanced's GPU clock and temperature limit rows (S13; the contract:
 * sdk/PROPOSAL-manual-gpu-clock.md, "The contract for the UI track" and "Amendment 1"; TODO/power.md, "For the UI
 * track: the GPU clock row"; DESIGN.md "Settings, Advanced (the GPU clock)"). The rules are the power track's
 * (system/libs/gpu_clock.h, not changed here); this file holds only what the UI shows and how the pad moves:
 *   - the words of the two rows and their panels, from the files' values and the launcher's running state (struct
 *     gclk, copied under g_gclk_mu: launcher.c);
 *   - the limit's risk colour (the power track's rule: neutral 65..85, 85 the tested cutoff and the default, then
 *     rising step by step from 86 to its strongest at 100; the colours are the UI's: hud-held-2 amber at 86 to
 *     hud-held-3 coral at 100, the author 2026-12-18);
 *   - the pad (home.html's grammar, the author's choice 2026-12-18): the clock row is a "choice" (confirm opens the
 *     list of the five points under the row, the saved one marked, up / down move, confirm picks, back keeps the
 *     saved value); the limit row is a "slider" (confirm adjusts, left / right one degree, confirm or back ends and
 *     keeps the value shown).
 * Nothing here writes a file: the navigation runs on copies of the launcher's state every frame (home.h
 * ui_neighbours), so a pick only asks (GCR_SAVE_*); launcher.c writes through gclk_choice_save / gclk_limit_save.
 * Header-only; host test: shell/gclk_row_test.
 */
#ifndef ARIEL_LAUNCHER_GCLK_ROW_H
#define ARIEL_LAUNCHER_GCLK_ROW_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../../system/libs/gpu_clock.h"

#define GCR_CLOCK_LABEL "GPU clock"
#define GCR_LIMIT_LABEL "Temperature limit"
#define GCR_DEG         "\xc2\xb0" "C"   /* U+00B0, then C */
#define GCR_TESTED_C    (GCLK_HOT_MC / 1000)    /* 85: the tested cutoff and the default (gpu_clock.h) */
#define GCR_HINT_C      70              /* gpu_clock.h: below about 70 the recovery point can sit under a title's own
                                         * reading at 1000 MHz, so the clock may stay at 1000 until the title ends */
#define GCR_RISK_A      0xF2B84Bu       /* DESIGN.md hud-held-2, at 86 */
#define GCR_RISK_B      0xF2726Bu       /* DESIGN.md hud-held-3, at 100 */

/* The tests' controls (shell/gclk_row_test), 0 in the launcher: a code defect each */
enum {
	GCR_CTL_NO_RISK = 1u << 0,      /* the limit's value never coloured */
	GCR_CTL_RISK_AT_85 = 1u << 1,   /* the risk starts at 85 (the tested value coloured) */
	GCR_CTL_SAVE_IN_NAV = 1u << 2,  /* the pick asks nothing: the value only moves the draft */
	GCR_CTL_BACK_SAVES = 1u << 3,   /* back on the clock's list saves the focused point */
	GCR_CTL_NO_LATCH = 1u << 4,     /* the panel never says the clock is limited by temperature */
	GCR_CTL_HINT_AT_85 = 1u << 5,   /* the low-limit hint shown at every value */
	GCR_CTL_ROWS_UNDER = 1u << 6,   /* the rows under the clock's list drawn (shell/ui_layout_test 35b) */
	GCR_CTL_NO_CUT = 1u << 7,       /* what lies under the list's box not cut (the same) */
};

/* The launcher's running state as the rows show it (a copy of struct gclk's fields, taken under g_gclk_mu). */
struct gcr_run {
	bool known;             /* the launcher has a state (false: a test's or a dump's facts without it) */
	bool managed, latched, title_on;
	int chosen, applied, last_rc;
	char last[192];
	bool no_watch;          /* the watcher thread did not start: limited for good (gpu_clock.h: never ends) */
};

/* The rows' facts: the files' values (gclk_choice_load / gclk_limit_load: rc 0 read, 1 missing, -1 refused) and the
 * running state. */
struct gcr_facts {
	int mhz, mhz_rc;
	int limit, limit_rc;
	struct gcr_run run;
};

/* The pad's place in the two rows: the clock's list open (list, sel its focused point) or the limit adjusted (adj,
 * lim the value shown), and a pick to write (save: GCR_SAVE_*, val). Values, never a pointer: copied with the state. */
enum gcr_save { GCR_SAVE_NONE, GCR_SAVE_CLOCK, GCR_SAVE_LIMIT };
struct gcr_ui {
	bool list, adj;
	unsigned sel;
	int lim;
	unsigned save;          /* enum gcr_save: set by gcr_nav, taken by the launcher (launcher.c) */
	int val;
	unsigned ctl;           /* GCR_CTL_* (0; set by a test) */
};

static inline unsigned gcr_point_index(int mhz)
{
	for (unsigned i = 0; i < GCLK_NPOINTS; i++)
		if (GCLK_POINTS[i] == mhz)
			return i;
	return 0;
}

/* The limit's risk colour (sRGB 0..1, alpha 1), or false: neutral (65..85). 86 is hud-held-2, 100 hud-held-3, the
 * values between at their share of the way in sRGB, one step a degree. */
static inline bool gcr_risk_rgba(int c, unsigned ctl, float out[4])
{
	const int from = (ctl & GCR_CTL_RISK_AT_85) ? GCR_TESTED_C : GCR_TESTED_C + 1;
	if ((ctl & GCR_CTL_NO_RISK) || c < from)
		return false;
	const float t = c >= GCLK_LIMIT_MAX ? 1.0f : (float)(c - (GCR_TESTED_C + 1)) / (float)(GCLK_LIMIT_MAX - GCR_TESTED_C - 1);
	const float u = t < 0 ? 0 : t;
	for (unsigned k = 0; k < 3; k++) {
		const float a = (float)((GCR_RISK_A >> (16 - 8 * k)) & 0xff), b = (float)((GCR_RISK_B >> (16 - 8 * k)) & 0xff);
		out[k] = (a + (b - a) * u) / 255.0f;
	}
	out[3] = 1.0f;
	return true;
}

static inline void gcr_mhz_text(int mhz, char *out, size_t n) { snprintf(out, n, "%d MHz", mhz); }
static inline void gcr_limit_text(int c, char *out, size_t n) { snprintf(out, n, "%d " GCR_DEG, c); }

/* The clock row's note: what it does and what it costs (the contract's note in the UI's words). */
#define GCR_CLOCK_NOTE "Every title starts at this clock, from the next title's start. Higher clocks use more power and " \
	"heat the board more; above the temperature limit it runs at 1000 MHz until it cools 10 " GCR_DEG " below it."

/* The clock's status under its note (ink): the running state (the contract's: limited by temperature now; the
 * setter's answer as it came when a write failed; else the clock now), then a refused file. "" when nothing is known. */
static inline void gcr_clock_status(const struct gcr_facts *f, unsigned ctl, char *out, size_t n)
{
	char st[256] = "";
	const struct gcr_run *r = &f->run;
	if (r->known && !r->managed)
		snprintf(st, sizeof st, "This system does not set the clock: the choice is kept, nothing is applied.");
	else if (r->known && r->latched && r->no_watch && !(ctl & GCR_CTL_NO_LATCH))
		snprintf(st, sizeof st, "Limited to 1000 MHz: the temperature guard did not start, so titles stay there "
		         "until the launcher starts again.");
	else if (r->known && r->latched && !(ctl & GCR_CTL_NO_LATCH))
		snprintf(st, sizeof st, "Limited by temperature now: 1000 MHz until the board cools to %d " GCR_DEG ".",
		         (gclk_limit_valid(f->limit) ? f->limit : GCR_TESTED_C) - GCLK_COOL_DROP / 1000);
	else if (r->known && r->last_rc > 0)
		snprintf(st, sizeof st, "The last change failed: %.180s", r->last[0] ? r->last : "no answer");
	else if (r->known && r->applied > 0)
		snprintf(st, sizeof st, "Now %d MHz%s.", r->applied, r->title_on ? "" : ", the launcher's");
	snprintf(out, n, "%s%s%s", st, st[0] && f->mhz_rc < 0 ? " " : "",
	         f->mhz_rc < 0 ? "The saved choice could not be read, so 1000 MHz is used." : "");
}

/* The limit row's panel note for the value c shown (the saved one, or the one being adjusted). */
static inline void gcr_limit_note(const struct gcr_facts *f, int c, unsigned ctl, char *out, size_t n)
{
	const char *risk = c > GCR_TESTED_C ? " Past every tested value: nothing says the board is safe above 85 " GCR_DEG "."
	                 : c == GCR_TESTED_C ? " The tested limit, and the default." : " Under the tested 85 " GCR_DEG ".";
	const bool low = (ctl & GCR_CTL_HINT_AT_85) || c < GCR_HINT_C;
	snprintf(out, n, "Above it, titles run at 1000 MHz until the board cools 10 " GCR_DEG " below it. A change holds "
	         "within a second.%s%s%s", risk,
	         low ? " Below 70 " GCR_DEG " the clock may stay at 1000 MHz until the title ends." : "",
	         f->limit_rc < 0 ? " The saved limit could not be read, so 85 " GCR_DEG " is used." : "");
}

/* The pad on the clock row (row) or the limit row: true when it took the input (*moved: something changed). Opens
 * on ok; inside, the list or the adjustment takes every input. A pick sets u->save. */
static inline bool gcr_nav(struct gcr_ui *u, const struct gcr_facts *f, bool clock_row, bool limit_row, int dx, int dy,
                           bool back, bool ok, bool *moved)
{
	*moved = false;
	if (u->list) {
		if (back) {
			u->list = false;
			if (u->ctl & GCR_CTL_BACK_SAVES) {
				u->save = GCR_SAVE_CLOCK;
				u->val = GCLK_POINTS[u->sel];
			}
			*moved = true;
		} else if (ok) {
			u->list = false;
			if (!(u->ctl & GCR_CTL_SAVE_IN_NAV) && GCLK_POINTS[u->sel] != f->mhz) {
				u->save = GCR_SAVE_CLOCK;
				u->val = GCLK_POINTS[u->sel];
			}
			*moved = true;
		} else if (dy) {
			const int to = (int)u->sel + (dy < 0 ? -1 : 1);
			if (to >= 0 && to < GCLK_NPOINTS) {
				u->sel = (unsigned)to;
				*moved = true;
			}
		}
		return true;
	}
	if (u->adj) {
		if (back || ok) {
			u->adj = false;
			if (!(u->ctl & GCR_CTL_SAVE_IN_NAV) && u->lim != f->limit) {
				u->save = GCR_SAVE_LIMIT;
				u->val = u->lim;
			}
			*moved = true;
		} else if (dx) {
			const int to = gclk_limit_step(u->lim, dx);
			*moved = to != u->lim;
			u->lim = to;
		}
		return true;
	}
	if (ok && (clock_row || limit_row) && !(clock_row ? gclk_valid(f->mhz) : gclk_limit_valid(f->limit)))
		return true;            /* the facts not read: nothing to choose from */
	if (ok && clock_row) {
		u->list = true;
		u->sel = gcr_point_index(f->mhz);
		*moved = true;
		return true;
	}
	if (ok && limit_row) {
		u->adj = true;
		u->lim = f->limit;
		*moved = true;
		return true;
	}
	return false;
}

#endif
