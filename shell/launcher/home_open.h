/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: Home with a title kept open behind it, the launcher's side of each
 * frame (sdk/PROPOSAL-home-with-title-open.md 3A, step 2b). No device and no drawing: what the
 * launcher's loop does with the pad and the open title while Home is on the screen, so
 * shell/home_open_test runs it on the CPU. The loop (launcher.c) gathers the inputs, calls these,
 * and acts on the answer (the drawing, the status page, the screen given back, the close).
 *
 *   ho_home_edge()  Home pressed: the system button's edge against the last state seen
 *   ho_home_arm()   after a hold went to Home: the button counted as down, so the hold that is
 *                   still held on arrival is no press there (else the menu would open by itself)
 *   ho_step()       one frame on Home with the title open: every pad state of the frame through
 *                   the menu's rules (launcher/home_menu.h, where = HM_OVER_HOME), then Home
 *                   pressed (the menu over Home; with the banner's Home cue drawn, in->notif, the
 *                   menu opens on the bell's panel with that notification opened, hm_home_notif,
 *                   as over the title), then Options (the Close title question) only
 *                   when the focus is on the open title, in the content, and the title still
 *                   runs. A scripted press (--auto-home-open) is one more state, down then up.
 *                   Nothing while the launcher's own notice is up (it holds the pad). The answer:
 *                   the menu's event, busy (the menu or the question holds the pad this frame:
 *                   the launcher's navigation waits) and the action (HO_RESUME: give the screen
 *                   back; HO_CLOSE: close the title, with no wait, Home staying)
 *   ho_mark()       the open title for the UI track's drawing (struct state open, open_resumable)
 *   ho_play_waits() Cross on the open title while it is closing: no resume, its end is awaited
 *   ho_cue()        the launcher's screens: the pop-up whose banner draws its Home cue, the one Home opens (0:
 *                   none); one rule for both, so the cue is drawn only where Home opens it: none while a title
 *                   launches (its fade, Home does nothing then) nor while the launcher's notice is up (it holds
 *                   the pad). Over a title the HUD thread's drawing decides (launcher.c, TITLE_EV_HOME_PRESS)
 *
 * Controls of home_open_test only: HO_CTL_NO_ARM (the hold counted as a press on arrival),
 * HO_CTL_OPT_ANY (Options asks on any tile), HO_CTL_NOT_BUSY (the pad not held while the menu is
 * up: the launcher's navigation moves under it), HO_CTL_NO_WAIT (Cross on a closing title
 * resumes it), HO_CTL_NO_CUE (Home on the banner opens the menu on Resume: as before the fix of
 * notifications step 5's review), HO_CTL_CUE_ALWAYS (ho_cue: the cue whenever the banner is up, as before the
 * review of the 2026-12-23 commit).
 */
#ifndef ARIEL_LAUNCHER_HOME_OPEN_H
#define ARIEL_LAUNCHER_HOME_OPEN_H

#include <stdbool.h>
#include <stdint.h>

#include "ariel/pad.h"
#include "home_menu.h"

enum { HO_CTL_NO_ARM = 1u << 0, HO_CTL_OPT_ANY = 1u << 1, HO_CTL_NOT_BUSY = 1u << 2, HO_CTL_NO_WAIT = 1u << 3,
       HO_CTL_NO_CUE = 1u << 4, HO_CTL_CUE_ALWAYS = 1u << 5 };

/* The open title as Home sees it. */
struct ho_title {
	bool active;                    /* a title is open */
	bool on_home;                   /* the launcher holds the screen, the title behind it */
	bool resumable;                 /* its lease kept (no revoke) */
	bool running;                   /* not closing nor ended */
	unsigned idx;                   /* its index in the titles */
};

/* One frame's inputs on Home. */
struct ho_in {
	const uint32_t *states;         /* the pad's button words read this frame, in order */
	int n;
	bool home;                      /* Home pressed this frame (ho_home_edge) */
	bool options;                   /* Options pressed this frame */
	bool focus_on_open;             /* the content's focus is on the open title (not the bar) */
	bool note;                      /* the launcher's notice is up */
	uint32_t script;                /* a scripted press of these buttons (0: none) */
	unsigned ctl;
	uint32_t notif;                 /* the pop-up whose banner (with its Home cue) was drawn this frame (0: none) */
};

enum ho_action { HO_NONE, HO_RESUME, HO_CLOSE };

struct ho_out {
	enum hm_event ev;               /* the menu's event (the last one of the frame) */
	bool busy;                      /* the menu or the question holds the pad this frame */
	enum ho_action act;
	bool rate_cap;                  /* an HM_EV_RATE_CAP among the frame's events (the launcher stores and publishes) */
	bool cue;                       /* Home opened the banner's notification in the bell's panel */
};

static inline bool ho_home_edge(uint32_t *prev_sys, uint32_t sys)
{
	const bool e = (sys & ARIEL_PAD_SYSTEM_HOME) && !(*prev_sys & ARIEL_PAD_SYSTEM_HOME);
	*prev_sys = sys;
	return e;
}

static inline void ho_home_arm(uint32_t *prev_sys, unsigned ctl)
{
	if (!(ctl & HO_CTL_NO_ARM))
		*prev_sys |= ARIEL_PAD_SYSTEM_HOME;
}

static inline struct ho_out ho_step(struct home_menu *m, const struct ho_title *t, const struct ho_in *in,
                                    uint64_t now)
{
	struct ho_out o = { HM_EV_NONE, false, HO_NONE, false, false };
	if (!t->active || !t->on_home || in->note)
		return o;
	const bool was_up = m->view != HM_CLOSED;
	for (int i = 0; i < in->n && o.ev != HM_EV_RESUME && o.ev != HM_EV_CLOSE_TITLE; i++) {
		const enum hm_event e = hm_buttons(m, in->states[i], now);
		if (e != HM_EV_NONE)
			o.ev = e;
		o.rate_cap |= e == HM_EV_RATE_CAP;
	}
	if (!in->n && m->view == HM_PATCHES && o.ev == HM_EV_NONE)     /* nothing new: a direction held there repeats */
		o.ev = hm_buttons(m, m->prev_buttons, now);
	if (in->script && o.ev == HM_EV_NONE) {
		const enum hm_event e = hm_buttons(m, in->script, now);
		hm_buttons(m, 0, now);
		if (e != HM_EV_NONE)
			o.ev = e;
		o.rate_cap |= e == HM_EV_RATE_CAP;
	}
	if (in->home && o.ev == HM_EV_NONE && in->notif && !(in->ctl & HO_CTL_NO_CUE)) {
		o.ev = hm_home_notif(m, in->notif, now);        /* the banner's Home cue, as over the title */
		o.cue = o.ev != HM_EV_NONE;
	}
	if (in->home && o.ev == HM_EV_NONE)
		o.ev = hm_home(m, false, now);
	const bool opt_here = in->focus_on_open || (in->ctl & HO_CTL_OPT_ANY);
	if (in->options && opt_here && t->running && o.ev == HM_EV_NONE)
		o.ev = hm_ask(m, now);
	o.busy = !(in->ctl & HO_CTL_NOT_BUSY) && (was_up || m->view != HM_CLOSED || o.ev != HM_EV_NONE);
	if (o.ev == HM_EV_RESUME)
		o.act = HO_RESUME;
	else if (o.ev == HM_EV_CLOSE_TITLE && t->running)
		o.act = HO_CLOSE;
	return o;
}

/* The library was read again: at, the open title's index now (-1: it is not there any more). No title of the library is
 * then taken for it: ho_mark says none, Cross on any title is another title. */
#define HO_NOT_LISTED 0x7fffffffu
static inline unsigned ho_index(int at)
{
	return at >= 0 ? (unsigned)at : HO_NOT_LISTED;
}
static inline void ho_mark(const struct ho_title *t, int *open, bool *resumable)
{
	*open = t->active && t->idx != HO_NOT_LISTED ? (int)t->idx : -1;
	*resumable = t->active && t->resumable && t->running;
}

static inline bool ho_play_waits(const struct ho_title *t, unsigned focused, unsigned ctl)
{
	return !(ctl & HO_CTL_NO_WAIT) && t->active && !t->running && focused == t->idx;
}

static inline uint32_t ho_cue(bool banner_up, uint32_t cur, bool note, bool launching, unsigned ctl)
{
	if (!banner_up)
		return 0u;
	return (ctl & HO_CTL_CUE_ALWAYS) || (!note && !launching) ? cur : 0u;
}

#endif
