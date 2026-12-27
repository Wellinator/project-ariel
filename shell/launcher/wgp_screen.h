/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Advanced, the WGP map (version 1): the screen's state, its words and its rules on the pad
 * (DESIGN.md "Settings, Advanced (the WGP map)"; shell/design/home.html wgRowsHtml, wgActs, wgApplyWhy, wgKey,
 * wgPreview, wgOpen, wgMove, wgConfirm, wgBack, wgDo; the contract: research/bc250-cu-count-control.md, "Version 1:
 * what the UI track builds now"). Header-only: launcher/settings.h (the row's value and note), launcher/home.h (the
 * navigation; the drawing is launcher/wgp_draw.h), the launcher and shell/wgp_screen_test.
 *
 * Every read and every write is system/libs/wgp_map.h's (the power track's; nothing here reads or writes a file):
 * wgpm_load when the map opens and after every action; the edit is a draft in struct wgp_view (wgpm_toggle,
 * wgpm_needs_confirm on it) and nothing is written until Apply (wgpm_apply); Cancel the new map is
 * wgpm_cancel_pending, Restore factory wgpm_restore_factory. Restart now is Settings > Power's own question
 * (launcher/power.h), opened by launcher/home.h on WGS_RESTART_ASK.
 *
 * Decisions this file makes where the design says nothing (each listed for the author, 2026-12-15):
 *  - the header's status is wgpm_status_name with its first letter in capitals ("WGP map · Pending validation"), as
 *    the prototype writes it;
 *  - a start with no wgp-source at all (WGPM_BOOT_UNKNOWN: not ArielOS, or wgp-boot did not run) reads as a start
 *    that could not use the map, as a not-applied one (wgpm_can_apply refuses both with WGPM_E_BOOT);
 *  - Apply's reason with no board id (WGPM_E_NO_BOARD): "Board not known";
 *  - a failed write: the toast "The map was not saved (<wgpm_err_name>)" (Apply), "The new map was not cancelled
 *    (...)", "The factory map was not restored (...)"; wgpm_restore_factory's WGPM_E_HEALTH_WRITE restores the map
 *    but leaves wgp-health's "rejected" outcome (wgp_map.h; the header may still say "Restored after a failure"),
 *    so it toasts WGS_T_FACTORY_REC ("The factory map is restored; its check record was not updated") and logs
 *    the reason;
 *  - Restart now where PID 1 is not ArielOS's init (launcher/power.h power_guard): off, "Not on this system";
 *  - the panels name "the factory map" where the prototype's illustrative board says "positions 0 to 2 of every row".
 * Two of the prototype's behaviours DESIGN.md does not state, kept as home.html wgActs has them:
 *  - Restart now is shown whenever the next start's map differs from this start's (wgs_differs) and the draft has
 *    no changes, so also after Restore factory and after Cancel the new map, not only after Apply;
 *  - Apply is hidden, not dimmed, while the draft has no changes (but it stays, dimmed with its reason, when a
 *    start could not use the map or the factory map is not known).
 */
#ifndef ARIEL_LAUNCHER_WGP_SCREEN_H
#define ARIEL_LAUNCHER_WGP_SCREEN_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "../../system/libs/wgp_map.h"

#define WGS_SEP         " \xc2\xb7 "    /* home.html: space, U+00B7, space */
#define WGS_SAS         WGPV_NUM_SA     /* the four SAs in mask order: SE0 SA0, SE0 SA1, SE1 SA0, SE1 SA1 */
static const char *const wgs_sa_name[WGS_SAS] = { "SE0" WGS_SEP "SA0", "SE0" WGS_SEP "SA1", "SE1" WGS_SEP "SA0",
	                                          "SE1" WGS_SEP "SA1" };

/* The words (home.html, the WGP map's own; the contract's three sentences are wgp_map.h's WGPM_TEXT_*). */
#define WGS_ROW_LABEL   "WGP map"
#define WGS_ABOUT       "The chip has two shader engines (SE), each with two shader arrays (SA) of five WGPs. The " \
	                "positions are the hardware's switches, not places on the chip."
#define WGS_EMPTY_SA    "Each row keeps one WGP at least"
#define WGS_DRAFT       "Switching only changes this draft; Apply saves it."
#define WGS_T_SAVED     "Saved: the new map applies at the next start"
#define WGS_T_CANCELLED "The new map is cancelled"
#define WGS_T_FACTORY   "The factory map applies at the next start"
#define WGS_T_FACTORY_REC "The factory map is restored; its check record was not updated"
#define WGS_NOT_HERE    "Not on this system"    /* launcher/power.h POWER_NOT_HERE */
#define WGS_HELD        "Installing an update"  /* launcher/power.h POWER_HELD */

/* The tests' controls (shell/wgp_screen_test), 0 in the launcher: a code defect each, which its check must see. */
enum {
	WGS_CTL_NO_CONFIRM = 1u << 0,   /* a WGP that failed is switched on without the question */
	WGS_CTL_NO_TOAST = 1u << 1,     /* a refused toggle (an SA emptied) says nothing */
	WGS_CTL_NO_DISCARD = 1u << 2,   /* back with changes closes the map without asking */
	WGS_CTL_NO_PREVIEW = 1u << 3,   /* Restore factory focused leaves the draft in the lanes */
	WGS_CTL_ZERO_CUS = 1u << 4,     /* totals not known written as "0 compute units" */
	WGS_CTL_WRITE_EARLY = 1u << 5,  /* a switch writes the map at once (wgpm_apply), not at Apply */
	WGS_CTL_NO_RELOAD = 1u << 6,    /* no wgpm_load after an action */
	WGS_CTL_NO_SE_GAP = 1u << 7,    /* launcher/wgp_draw.h: the lanes evenly spaced, no gap between the SEs */
	WGS_CTL_NO_OVERRIDE = 1u << 8,  /* the override not said (the status line instead) */
	WGS_CTL_NO_CHG_BAR = 1u << 9,   /* launcher/wgp_draw.h: a changed slot without its bar */
	WGS_CTL_FOCUS_INK = 1u << 10,   /* launcher/wgp_draw.h: the focused slot filled in ink, not the focus colour */
	WGS_CTL_NO_STRIKE = 1u << 11,   /* launcher/wgp_draw.h: a WGP that failed drawn without its strike */
	WGS_CTL_NO_ROW_GAP = 1u << 12,  /* launcher/wgp_draw.h: the rows 8 px under the key, not 24 more */
	WGS_CTL_GLASS_TOAST = 1u << 13, /* shell/wgp_screen_test: the toast drawn in the old translucent glass-strong */
	WGS_CTL_APPLIED = 1u << 14,     /* every start read as one that applied the map (no not-applied branch) */
	WGS_CTL_NO_SAY = 1u << 15,      /* the panels without the contract's sentences (WGPM_TEXT_PAIRS, _POWER) */
	WGS_CTL_OV_FILE = 1u << 16,     /* every override said as the boot drive's file, never the command line */
	WGS_CTL_REC_OK = 1u << 17,      /* Restore factory's WGPM_E_HEALTH_WRITE toasted as a plain success */
	WGS_CTL_NEIGH_SHARED = 1u << 18, /* launcher/home.h ui_neighbours: its copies of the state keep the map */
};

enum wgs_zone { WGS_GRID, WGS_ROWS };
enum wgs_ask { WGS_ASK_NONE, WGS_ASK_FAIL, WGS_ASK_DISCARD, WGS_ASK_RESTORE };
enum wgs_act { WGS_APPLY, WGS_RESTART, WGS_CANCEL, WGS_RESTORE };
enum wgs_res { WGS_NONE, WGS_MOVED, WGS_CLOSED, WGS_RESTART_ASK };
#define WGS_NROWS       4

/* The screen: the files' place (cfg), the last load (s), the map open in the rows' place (open) with its draft
 * (edit), the focus (z: the lanes, slot sa / w; or the rows under the key, row r of wgs_rows), the question in the
 * rows' place (ask, about ask_sa / ask_w, its answer ask_sel focused: 0 the safe one), the toast an action leaves for
 * the launcher to post (toast; "" none) and its log line (log). */
struct wgp_view {
	struct wgpm_cfg cfg;
	struct wgpm_state s;
	bool loaded;
	bool held;                      /* no restart now because the system is being installed (the launcher's; the words) */
	bool open;
	wgpv_u8 edit[WGPV_NUM_SA];
	enum wgs_zone z;
	unsigned sa, w, r;
	enum wgs_ask ask;
	unsigned ask_sa, ask_w, ask_sel;
	char toast[96];
	char log[320];
	unsigned ctl;
};

/* A row under the key: what it does, its label, its value and whether it is off (dim, no focus). */
struct wgs_row { enum wgs_act k; const char *label; char value[48]; bool off; };

static inline void wgs_load(struct wgp_view *v)
{
	wgpm_load(&v->cfg, &v->s);
	v->loaded = true;
}

static inline bool wgs_bit(const wgpv_u8 *m, unsigned sa, unsigned w)
{
	return (m[sa] >> w) & 1u;
}

/* Compute units of a map (two a WGP, wgp_map.h WGPM_CU_PER_WGP), of SAs [from, to). */
static inline unsigned wgs_cus_of(const wgpv_u8 *m, unsigned from, unsigned to)
{
	unsigned n = 0;
	for (unsigned sa = from; sa < to; sa++)
		for (unsigned w = 0; w < WGPM_WGPS; w++)
			n += wgs_bit(m, sa, w);
	return n * WGPM_CU_PER_WGP;
}
static inline unsigned wgs_cus(const wgpv_u8 *m) { return wgs_cus_of(m, 0, WGS_SAS); }

static inline bool wgs_known(const struct wgp_view *v) { return v->loaded && v->s.shown_known; }
static inline bool wgs_applied(const struct wgp_view *v)
{
	return v->s.boot == WGPM_BOOT_APPLIED || (v->ctl & WGS_CTL_APPLIED);
}
/* what runs now is not what the next start applies, both known (home.html wgDiffers) */
static inline bool wgs_differs(const struct wgp_view *v)
{
	return v->s.next_differs && v->s.now_known && v->s.next_known;
}
/* WGPs of the draft that differ from the map shown (home.html wgChanges) */
static inline unsigned wgs_changes(const struct wgp_view *v)
{
	unsigned n = 0;
	if (!wgs_known(v))
		return 0;
	for (unsigned sa = 0; sa < WGS_SAS; sa++)
		for (unsigned w = 0; w < WGPM_WGPS; w++)
			n += wgs_bit(v->edit, sa, w) != wgs_bit(v->s.shown, sa, w);
	return n;
}
/* a health run happened (wgp-health's run_mhz): an on WGP not tested is "Unchecked" */
static inline bool wgs_run(const struct wgp_view *v)
{
	return v->s.health.run_mhz[0] || v->s.health.run_mhz[1];
}

/* The shown map's compute units as the Advanced row writes them ("36 compute units"; "Not known yet" while the
 * factory map is not recorded: never "0 compute units", wgp_map.h totals_known). */
static inline void wgs_cus_text(const struct wgp_view *v, char *out, size_t n)
{
	if (v && v->loaded && (v->s.totals_known || (v->ctl & WGS_CTL_ZERO_CUS)))
		snprintf(out, n, "%u compute units", v->s.totals_known ? v->s.cu_total : 0u);
	else
		snprintf(out, n, "Not known yet");
}

/* The status's sentence (home.html wgStatusLine). */
static inline const char *wgs_status_line(const struct wgpm_state *s)
{
	switch (s->status) {
	case WGPM_ST_NOT_APPLIED: return "This start could not use the map: restore the factory map to go back.";
	case WGPM_ST_PENDING: return "A changed map waits for the next start, where it is checked.";
	case WGPM_ST_RESTORED: return "A changed map failed its check, so the last good map came back.";
	case WGPM_ST_VALIDATED: return "Your map passed its check.";
	default: return "The map the chip was made with.";
	}
}
/* Why this start ignored the map (home.html wgOvWhy): the command line's mask, or the ESP switch ARIEL/wgp-fused
 * (wgp_map.h overridden). "" when not overridden. */
static inline const char *wgs_override_why(const struct wgp_view *v)
{
	if (!v->s.overridden || (v->ctl & WGS_CTL_NO_OVERRIDE))
		return "";
	return v->s.boot == WGPM_BOOT_APPLIED && v->s.boot_source == WGPV_SRC_CMDLINE && !(v->ctl & WGS_CTL_OV_FILE)
	               ? "This start ignored the map: the command line sets its own."
	               : "This start ignored the map: a file on the boot drive asks for the factory map.";
}

/* The Advanced row's note (home.html CATS Advanced): what an SE and an SA are, then the override or the status. */
static inline void wgs_row_note(const struct wgp_view *v, char *out, size_t n)
{
	if (!v || !v->loaded) {
		snprintf(out, n, "%s", WGS_ABOUT);
		return;
	}
	const char *ov = wgs_override_why(v);
	snprintf(out, n, "%s %s", WGS_ABOUT, ov[0] ? ov : wgs_status_line(&v->s));
}

/* The map's header: "WGP map · <status>" (wgpm_status_name, its first letter in capitals). */
static inline void wgs_header(const struct wgp_view *v, char *out, size_t n)
{
	char st[48];
	snprintf(st, sizeof st, "%s", wgpm_status_name(v->s.status));
	if (st[0] >= 'a' && st[0] <= 'z')
		st[0] = (char)(st[0] - 'a' + 'A');
	snprintf(out, n, WGS_ROW_LABEL WGS_SEP "%s", st);
}

/* The line under the header (home.html wgRowsHtml l1): the draft's compute units, then what is next. */
static inline void wgs_line(const struct wgp_view *v, char *out, size_t n)
{
	if (!wgs_known(v)) {
		snprintf(out, n, "Not known yet: read at the next start");
		return;
	}
	const unsigned ch = wgs_changes(v);
	char now[64];
	if (!wgs_applied(v))
		snprintf(now, sizeof now, "this start could not use the map");
	else if (wgs_override_why(v)[0])
		snprintf(now, sizeof now, "this start ignored the map");
	else if (ch)
		snprintf(now, sizeof now, ch == 1 ? "1 change, not applied" : "%u changes, not applied", ch);
	else if (wgs_differs(v))
		snprintf(now, sizeof now, "at the next start, %u now", wgs_cus(v->s.now));
	else
		snprintf(now, sizeof now, "switch WGPs, then Apply");
	snprintf(out, n, "%u compute units" WGS_SEP "%s", wgs_cus(v->edit), now);
}

/* Why Apply cannot run on the draft ("" when it can; home.html wgApplyWhy, from wgpm_can_apply). */
static inline const char *wgs_apply_why(const struct wgp_view *v)
{
	if (!wgs_known(v))
		return "Not known yet";
	const enum wgpm_err e = wgpm_can_apply(&v->s, v->edit);
	if (e == WGPM_E_BOOT)
		return "Not on this start";
	if (!wgs_changes(v))
		return "No changes";
	if (e == WGPM_E_INVALID || e == WGPM_E_EMPTY_SA)
		return "One column on in every row";
	if (e == WGPM_E_NO_BOARD)
		return "Board not known";
	return e == WGPM_OK ? "" : wgpm_err_name(e);
}

/* The rows under the key, in order (home.html wgActs): Apply (with changes, or off with why), Restart now (the
 * next start differs and no changes; off where PID 1 cannot be signalled), Cancel the new map (pending), Restore
 * factory (off and "In use" / "At the next start" on the factory map already). can_power: launcher/power.h
 * power_guard. Returns how many. */
static inline unsigned wgs_rows(const struct wgp_view *v, bool can_power, struct wgs_row o[WGS_NROWS])
{
	unsigned k = 0;
	const char *why = wgs_apply_why(v);
	const unsigned ch = wgs_changes(v);
	memset(o, 0, sizeof o[0] * WGS_NROWS);
	if (ch || strcmp(why, "No changes")) {
		o[k].k = WGS_APPLY;
		o[k].label = "Apply";
		o[k].off = why[0] != 0;
		if (why[0])
			snprintf(o[k].value, sizeof o[k].value, "%s", why);
		else
			snprintf(o[k].value, sizeof o[k].value, ch == 1 ? "1 change" : "%u changes", ch);
		k++;
	}
	if (wgs_differs(v) && !ch) {
		o[k].k = WGS_RESTART;
		o[k].label = "Restart now";
		o[k].off = !can_power;
		snprintf(o[k].value, sizeof o[k].value, "%s", can_power ? "" : v->held ? WGS_HELD : WGS_NOT_HERE);
		k++;
	}
	if (v->s.pending) {
		o[k].k = WGS_CANCEL;
		o[k].label = "Cancel the new map";
		k++;
	}
	const bool at_fac = v->s.status == WGPM_ST_FACTORY && !v->s.pending && wgs_applied(v);
	o[k].k = WGS_RESTORE;
	o[k].label = "Restore factory";
	o[k].off = at_fac;
	if (at_fac)
		snprintf(o[k].value, sizeof o[k].value, "%s", wgs_differs(v) ? "At the next start" : "In use");
	else if (v->s.factory_known)
		snprintf(o[k].value, sizeof o[k].value, "%u compute units", wgs_cus(v->s.factory));
	k++;
	return k;
}

/* Restore factory focused shows the factory map in the lanes (home.html wgRowsHtml prev), when it is known. */
static inline bool wgs_preview(const struct wgp_view *v, bool can_power, bool focus)
{
	if (v->ask || !focus || v->z != WGS_ROWS || !v->s.factory_known || (v->ctl & WGS_CTL_NO_PREVIEW))
		return false;
	struct wgs_row o[WGS_NROWS];
	const unsigned n = wgs_rows(v, can_power, o);
	return v->r < n && o[v->r].k == WGS_RESTORE;
}

/* One slot as drawn (home.html .wsl classes): known (else "not known": empty, faint chips), on, unchecked (on, not
 * tested, a run happened), failed (the strike), changed (the bar under it), focused (the focus fill), about (the
 * failed WGP the question asks about). focus: the rows' zone has the focus. */
struct wgs_slot { bool known, on, unchk, fail, chg, focus, about; };
static inline struct wgs_slot wgs_slot(const struct wgp_view *v, bool can_power, bool focus, unsigned sa, unsigned w)
{
	struct wgs_slot o;
	memset(&o, 0, sizeof o);
	const bool prev = wgs_preview(v, can_power, focus);
	o.focus = focus && v->z == WGS_GRID && !v->ask && v->sa == sa && v->w == w;
	o.about = v->ask == WGS_ASK_FAIL && v->ask_sa == sa && v->ask_w == w;
	o.known = wgs_known(v);
	if (!o.known)
		return o;
	const wgpv_u8 *m = prev ? v->s.factory : v->edit;
	o.on = wgs_bit(m, sa, w);
	o.unchk = o.on && v->s.health.result[sa][w] == WGPM_UNTESTED && wgs_run(v);
	o.fail = v->s.health.result[sa][w] == WGPM_FAILED;
	o.chg = !prev && o.on != wgs_bit(v->s.shown, sa, w);
	return o;
}
/* The map the lanes show (the draft, or the factory map while Restore factory is focused). */
static inline const wgpv_u8 *wgs_lanes_map(const struct wgp_view *v, bool can_power, bool focus)
{
	return wgs_preview(v, can_power, focus) ? v->s.factory : v->edit;
}

/* The key's marks (home.html wgKey): On and Off always, then only the marks on screen: Failed, Unchecked (a run
 * happened and an on WGP of m is not tested), Changed (changes; one line holds four, so with five it goes). */
enum wgs_mark { WGS_MK_ON, WGS_MK_OFF, WGS_MK_FAIL, WGS_MK_UNCHK, WGS_MK_CHG };
static const char *const wgs_mark_word[5] = { "On, 2 CUs", "Off", "Failed", "Unchecked", "Changed" };
static inline unsigned wgs_key(const struct wgp_view *v, const wgpv_u8 *m, bool changes, enum wgs_mark out[4])
{
	unsigned k = 0;
	bool fail = false, unchk = false;
	out[k++] = WGS_MK_ON;
	out[k++] = WGS_MK_OFF;
	for (unsigned sa = 0; sa < WGS_SAS; sa++)
		for (unsigned w = 0; w < WGPM_WGPS; w++) {
			fail |= v->s.health.result[sa][w] == WGPM_FAILED;
			unchk |= wgs_bit(m, sa, w) && v->s.health.result[sa][w] == WGPM_UNTESTED;
		}
	if (fail)
		out[k++] = WGS_MK_FAIL;
	if (wgs_run(v) && unchk)
		out[k++] = WGS_MK_UNCHK;
	if (changes && k < 4)
		out[k++] = WGS_MK_CHG;
	return k;
}

/* The question in the rows' place (home.html wgRowsHtml Q): its line and its two answers, the safe one first. */
static inline void wgs_question(const struct wgp_view *v, char *q, size_t n, const char *ans[2])
{
	const unsigned ch = wgs_changes(v);
	if (v->ask == WGS_ASK_FAIL) {
		snprintf(q, n, "Switch on WGP %u of %s?", v->ask_w, wgs_sa_name[v->ask_sa < WGS_SAS ? v->ask_sa : 0]);
		ans[0] = "Keep it off";
		ans[1] = "Switch on";
	} else if (v->ask == WGS_ASK_DISCARD) {
		snprintf(q, n, ch == 1 ? "Discard 1 change?" : "Discard %u changes?", ch);
		ans[0] = "Keep editing";
		ans[1] = "Discard";
	} else {
		snprintf(q, n, "Restore the factory map?");
		ans[0] = "Keep this map";
		ans[1] = "Restore factory";
	}
}

/* The ok hint's verb (home.html layoutSet set-hint): the question's focused answer ("Keep" for Keep this map), on a
 * slot "Switch off" / "Switch on" (none while the map is not known: NULL), on a row its label. */
static inline const char *wgs_ok_verb(const struct wgp_view *v, bool can_power)
{
	if (v->ask) {
		static const char *const yes[4] = { "", "Switch on", "Discard", "Restore" }, *const no[4] = { "", "Keep it off",
			                                                                                   "Keep editing", "Keep" };
		return v->ask_sel ? yes[v->ask] : no[v->ask];
	}
	if (v->z == WGS_GRID)
		return !wgs_known(v) ? NULL : wgs_bit(v->edit, v->sa, v->w) ? "Switch off" : "Switch on";
	struct wgs_row o[WGS_NROWS];
	const unsigned n = wgs_rows(v, can_power, o);
	return v->r < n && !o[v->r].off ? o[v->r].label : NULL;
}

/* ---- the panel (home.html wgPreview; the Advanced row's: CATS Advanced with vis "wgpse") ---- */

/* What the panel shows: its heading and note, then (bal) each SE's CUs of bal_map on its bar (the other SE as a tick;
 * bal_hi the SE marked, -1 none) with "Uneven: SEx is the slow half" when they differ (bal_warn), the contract's and
 * the screen's sentences (say), and the key (key: the Advanced row's panel). */
struct wgs_panel {
	char head[96], note[420];
	bool bal, bal_warn;
	wgpv_u8 bal_map[WGPV_NUM_SA];
	int bal_hi;
	unsigned nsay;
	const char *say[3];
	bool key;
};

static inline void wgs_runs(const struct wgp_view *v, char *out, size_t n)
{
	snprintf(out, n, "%u and %u MHz", v->s.health.run_mhz[0], v->s.health.run_mhz[1]);
}

/* The Advanced row's panel (the map closed): the row's note, the shown map's bars and the key. */
static inline void wgs_row_panel(const struct wgp_view *v, struct wgs_panel *p)
{
	memset(p, 0, sizeof *p);
	snprintf(p->head, sizeof p->head, WGS_ROW_LABEL);
	wgs_row_note(v, p->note, sizeof p->note);
	p->bal_hi = -1;
	if (v && wgs_known(v)) {
		p->bal = p->bal_warn = true;
		memcpy(p->bal_map, v->s.shown, WGPV_NUM_SA);
		p->key = true;
	}
}

/* The map's panel: the question's focused answer, the focused slot, or the focused row. */
static inline void wgs_map_panel(const struct wgp_view *v, bool can_power, bool focus, struct wgs_panel *p)
{
	char runs[48], t[200];
	memset(p, 0, sizeof *p);
	p->bal_hi = -1;
	wgs_runs(v, runs, sizeof runs);
	const unsigned fcu = wgs_cus(v->s.factory);
	if (v->ask) {
		const bool yes = v->ask_sel == 1;
		if (v->ask == WGS_ASK_FAIL) {
			snprintf(p->head, sizeof p->head, "%s", yes ? "Switch on" : "Keep it off");
			if (yes)
				snprintf(p->note, sizeof p->note, "It failed the check on the last run (%s). Applied, the map is "
				         "checked again at the next start and dropped if it fails.", runs);
			else
				snprintf(p->note, sizeof p->note, "Back to the map, nothing switched.");
			p->bal = p->bal_warn = true;
			memcpy(p->bal_map, v->edit, WGPV_NUM_SA);
			p->bal_hi = v->ask_sa < 2 ? 0 : 1;
		} else if (v->ask == WGS_ASK_DISCARD) {
			snprintf(p->head, sizeof p->head, "%s", yes ? "Discard" : "Keep editing");
			snprintf(p->note, sizeof p->note, "%s", yes ? "Back to Advanced; the map stays as it is."
			                                            : "Back to the map, the changes kept.");
		} else {
			snprintf(p->head, sizeof p->head, "%s", yes ? "Restore factory" : "Keep this map");
			if (yes)
				snprintf(p->note, sizeof p->note, "The factory map, %u compute units, from the next start. Your map "
				         "is dropped.", fcu);
			else
				snprintf(p->note, sizeof p->note, "Back to the map, nothing changed.");
			if (yes && v->s.factory_known) {
				p->bal = true;
				memcpy(p->bal_map, v->s.factory, WGPV_NUM_SA);
			}
		}
		return;
	}
	const char *ov = wgs_override_why(v);
	if (v->z == WGS_GRID) {
		const unsigned sa = v->sa < WGS_SAS ? v->sa : 0, w = v->w < WGPM_WGPS ? v->w : 0;
		snprintf(p->head, sizeof p->head, "%s" WGS_SEP "WGP %u" WGS_SEP "2 CUs", wgs_sa_name[sa], w);
		if (!wgs_known(v)) {
			snprintf(p->note, sizeof p->note, "Not known yet: the factory map is read at the next start.");
			if (!(v->ctl & WGS_CTL_NO_SAY))
				p->say[p->nsay++] = WGPM_TEXT_PAIRS;
			return;
		}
		const bool on = wgs_bit(v->edit, sa, w), fac = v->s.factory_known && wgs_bit(v->s.factory, sa, w);
		const unsigned hl = v->s.health.result[sa][w];
		snprintf(t, sizeof t, "%s%s%s", on ? "On" : "Off", wgs_bit(v->s.shown, sa, w) != on ? " after Apply" : "",
		         !v->s.factory_known ? "" : fac ? (on ? WGS_SEP "factory" : WGS_SEP "removed from the factory map")
		                                        : on ? WGS_SEP "added to the factory map" : "");
		if (hl == WGPM_PASSED)
			snprintf(p->note, sizeof p->note, "%s. Passed the check at %s.", t, runs);
		else if (hl == WGPM_FAILED)
			snprintf(p->note, sizeof p->note, "%s. Failed the check at %s.", t, runs);
		else
			snprintf(p->note, sizeof p->note, "%s. Not checked yet.", t);
		p->bal = p->bal_warn = true;
		memcpy(p->bal_map, v->edit, WGPV_NUM_SA);
		p->bal_hi = sa < 2 ? 0 : 1;
		if (!(v->ctl & WGS_CTL_NO_SAY))
			p->say[p->nsay++] = WGPM_TEXT_PAIRS;
		p->say[p->nsay++] = WGS_DRAFT;
		if (ov[0])
			p->say[p->nsay++] = ov;
		return;
	}
	struct wgs_row o[WGS_NROWS];
	const unsigned n = wgs_rows(v, can_power, o);
	if (v->r >= n) {
		snprintf(p->head, sizeof p->head, WGS_ROW_LABEL);
		return;
	}
	const struct wgs_row *a = &o[v->r];
	snprintf(p->head, sizeof p->head, "%s", a->label);
	switch (a->k) {
	case WGS_APPLY:
		if (a->off) {
			const char *w = a->value;
			snprintf(p->note, sizeof p->note, "%s",
			         !strcmp(w, "No changes") ? "Switch WGPs in the grid first."
			         : !strcmp(w, "Not on this start") ? "This start could not use the map, so nothing new is tried. "
			                                            "Restore factory is the way back."
			         : !strcmp(w, "One column on in every row") ? "The driver needs one position on in all four rows. "
			                                                     "Switch one column on in every row."
			         : "");
		} else
			snprintf(p->note, sizeof p->note, "%s Kept if it passes, dropped with one restart if not. Nothing restarts "
			         "now.%s", WGPM_TEXT_CHECKED, ov[0] ? " Saved for when the override is gone." : "");
		p->bal = p->bal_warn = wgs_known(v);
		memcpy(p->bal_map, v->edit, WGPV_NUM_SA);
		if (!a->off && !(v->ctl & WGS_CTL_NO_SAY))
			p->say[p->nsay++] = WGPM_TEXT_POWER;
		return;
	case WGS_RESTART:
		snprintf(p->note, sizeof p->note, "%s", a->off && v->held ? "Not available while an update is installed. Do not turn the console off."
		                                               : a->off ? "This system is not ArielOS: the launcher does not restart it."
		                                               : "Restarts the console, after a question. The new map applies "
		                                                 "during the start.");
		p->say[p->nsay++] = WGPM_TEXT_CHECKED;
		return;
	case WGS_CANCEL: {
		const bool val = !wgpv_is_zero4(v->s.var.validated);
		snprintf(p->note, sizeof p->note, "The new map is dropped; the next start uses %s.",
		         val ? "your validated map" : "the factory map");
		p->bal = p->bal_warn = v->s.validated_known;
		memcpy(p->bal_map, v->s.validated_map, WGPV_NUM_SA);
		return;
	}
	case WGS_RESTORE:
		if (a->off)
			snprintf(p->note, sizeof p->note, "The factory map is the one in use.");
		else if (v->s.factory_known)
			snprintf(p->note, sizeof p->note, "Back to the factory map, %u compute units, from the next start. Asks "
			         "first.", fcu);
		else
			snprintf(p->note, sizeof p->note, "Back to the factory map from the next start. Asks first.");
		p->bal = v->s.factory_known;
		memcpy(p->bal_map, v->s.factory, WGPV_NUM_SA);
		return;
	}
}

/* ---- the rules on the pad (home.html wgOpen, wgMove, wgConfirm, wgBack, wgDo) ---- */

/* Confirm on the Advanced row: the map read again (wgpm_load), the draft from the map shown, the first slot focused. */
static inline void wgs_open(struct wgp_view *v)
{
	wgs_load(v);
	if (v->s.shown_known)
		memcpy(v->edit, v->s.shown, WGPV_NUM_SA);
	else
		memset(v->edit, 0, WGPV_NUM_SA);
	v->open = true;
	v->z = WGS_GRID;
	v->sa = v->w = v->r = 0;
	v->ask = WGS_ASK_NONE;
	v->ask_sel = 0;
}

static inline void wgs_close(struct wgp_view *v)
{
	v->open = false;
	v->ask = WGS_ASK_NONE;
	v->ask_sel = 0;
}

/* The first row that is not off (n when none). */
static inline unsigned wgs_first_on(const struct wgs_row *o, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		if (!o[i].off)
			return i;
	return n;
}

/* An action of the rows, through wgp_map.h, then the map read again and the draft taken from it. */
static inline void wgs_do(struct wgp_view *v, enum wgs_act k, bool can_power)
{
	char why[200];
	enum wgpm_err e = WGPM_OK;
	why[0] = 0;
	if (k == WGS_APPLY) {
		/* apply of the map the board already runs as validated cancels the pending one (wgp_map.h wgpm_apply) */
		const bool back = v->s.validated_known && !memcmp(v->edit, v->s.validated_map, WGPV_NUM_SA);
		e = wgpm_apply(&v->cfg, v->edit, why, sizeof why);
		if (e == WGPM_OK)
			snprintf(v->toast, sizeof v->toast, "%s", back ? WGS_T_CANCELLED : WGS_T_SAVED);
		else
			snprintf(v->toast, sizeof v->toast, "The map was not saved (%s)", wgpm_err_name(e));
		snprintf(v->log, sizeof v->log, "[wgp] apply %02x %02x %02x %02x: %s: %s", v->edit[0], v->edit[1], v->edit[2],
		         v->edit[3], wgpm_err_name(e), why);
	} else if (k == WGS_CANCEL) {
		e = wgpm_cancel_pending(&v->cfg, why, sizeof why);
		if (e == WGPM_OK)
			snprintf(v->toast, sizeof v->toast, "%s", WGS_T_CANCELLED);
		else
			snprintf(v->toast, sizeof v->toast, "The new map was not cancelled (%s)", wgpm_err_name(e));
		snprintf(v->log, sizeof v->log, "[wgp] cancel the new map: %s: %s", wgpm_err_name(e), why);
	} else if (k == WGS_RESTORE) {
		e = wgpm_restore_factory(&v->cfg, why, sizeof why);
		if (e == WGPM_OK || (e == WGPM_E_HEALTH_WRITE && (v->ctl & WGS_CTL_REC_OK)))
			snprintf(v->toast, sizeof v->toast, "%s", WGS_T_FACTORY);
		else if (e == WGPM_E_HEALTH_WRITE)
			snprintf(v->toast, sizeof v->toast, "%s", WGS_T_FACTORY_REC);
		else
			snprintf(v->toast, sizeof v->toast, "The factory map was not restored (%s)", wgpm_err_name(e));
		snprintf(v->log, sizeof v->log, "[wgp] restore factory: %s: %s", wgpm_err_name(e), why);
	}
	if (!(v->ctl & WGS_CTL_NO_RELOAD))
		wgs_load(v);
	if (v->s.shown_known)
		memcpy(v->edit, v->s.shown, WGPV_NUM_SA);
	else
		memset(v->edit, 0, WGPV_NUM_SA);
	struct wgs_row o[WGS_NROWS];
	const unsigned n = wgs_rows(v, can_power, o), f = wgs_first_on(o, n);
	if (f < n)
		v->r = f;
	else {
		v->z = WGS_GRID;
		v->sa = v->w = v->r = 0;
	}
}

/* Back (home.html wgBack): a question closes; with changes, "Discard <n> changes?" (Keep editing focused); else the
 * map closes (the Advanced row focused again). */
static inline enum wgs_res wgs_back(struct wgp_view *v)
{
	if (v->ask) {
		v->ask = WGS_ASK_NONE;
		v->ask_sel = 0;
		return WGS_MOVED;
	}
	if (wgs_changes(v) && !(v->ctl & WGS_CTL_NO_DISCARD)) {
		v->ask = WGS_ASK_DISCARD;
		v->ask_sel = 0;
		return WGS_MOVED;
	}
	wgs_close(v);
	return WGS_CLOSED;
}

/* One input on the open map: dx / dy, back or ok, one at a time (the launcher's order). WGS_MOVED: the screen
 * changed; WGS_CLOSED: the map closed; WGS_RESTART_ASK: Restart now chosen, the caller opens Settings > Power's
 * question; a refused toggle leaves v->toast. */
static inline enum wgs_res wgs_nav(struct wgp_view *v, bool can_power, int dx, int dy, bool back, bool ok)
{
	if (back)
		return wgs_back(v);
	if (v->ask) {
		if (ok) {
			const bool yes = v->ask_sel == 1;
			const enum wgs_ask k = v->ask;
			v->ask = WGS_ASK_NONE;
			v->ask_sel = 0;
			if (yes && k == WGS_ASK_FAIL)
				wgpm_toggle(v->edit, (int)v->ask_sa, (int)v->ask_w, v->edit);  /* switching on never empties */
			if (yes && k == WGS_ASK_DISCARD) {
				wgs_close(v);
				return WGS_CLOSED;
			}
			if (yes && k == WGS_ASK_RESTORE)
				wgs_do(v, WGS_RESTORE, can_power);
			return WGS_MOVED;
		}
		const unsigned n = dy < 0 ? 0 : dy > 0 ? 1 : v->ask_sel;
		if (n == v->ask_sel)
			return WGS_NONE;
		v->ask_sel = n;
		return WGS_MOVED;
	}
	struct wgs_row o[WGS_NROWS];
	const unsigned nr = wgs_rows(v, can_power, o);
	if (v->z == WGS_GRID) {
		if (ok) {
			if (!wgs_known(v))
				return WGS_NONE;
			const int sa = (int)v->sa, w = (int)v->w;
			if (wgpm_needs_confirm(&v->s, v->edit, sa, w) && !(v->ctl & WGS_CTL_NO_CONFIRM)) {
				v->ask = WGS_ASK_FAIL;  /* the safe answer focused */
				v->ask_sa = v->sa;
				v->ask_w = v->w;
				v->ask_sel = 0;
				return WGS_MOVED;
			}
			if (wgpm_toggle(v->edit, sa, w, v->edit) == WGPM_E_EMPTY_SA) {
				if (!(v->ctl & WGS_CTL_NO_TOAST))
					snprintf(v->toast, sizeof v->toast, "%s", WGS_EMPTY_SA);
				return WGS_NONE;
			}
			if (v->ctl & WGS_CTL_WRITE_EARLY) {
				char why[200];
				wgpm_apply(&v->cfg, v->edit, why, sizeof why);
			}
			return WGS_MOVED;
		}
		if (dx < 0 && v->w == 0)
			return wgs_back(v);     /* left of the first column leaves, as a storage's titles do */
		if (dx) {
			const int n = (int)v->w + dx;
			if (n < 0 || n >= WGPM_WGPS)
				return WGS_NONE;
			v->w = (unsigned)n;
			return WGS_MOVED;
		}
		if (dy < 0 && v->sa == 0)
			return WGS_NONE;
		if (dy > 0 && v->sa == WGS_SAS - 1) {
			const unsigned f = wgs_first_on(o, nr);
			if (f >= nr)
				return WGS_NONE;
			v->z = WGS_ROWS;
			v->r = f;
			return WGS_MOVED;
		}
		if (dy) {
			v->sa = (unsigned)((int)v->sa + (dy < 0 ? -1 : 1));
			return WGS_MOVED;
		}
		return WGS_NONE;
	}
	if (ok) {
		if (v->r >= nr || o[v->r].off)
			return WGS_NONE;
		if (o[v->r].k == WGS_RESTART)
			return WGS_RESTART_ASK;
		if (o[v->r].k == WGS_RESTORE) {
			v->ask = WGS_ASK_RESTORE;       /* "Keep this map" focused */
			v->ask_sel = 0;
			return WGS_MOVED;
		}
		wgs_do(v, o[v->r].k, can_power);
		return WGS_MOVED;
	}
	if (dx < 0)
		return wgs_back(v);
	if (!dy)
		return WGS_NONE;
	/* up and down over the rows that are not off; up from the first goes back to the last lane */
	int k = -1;
	for (unsigned i = 0, j = 0; i < nr; i++)
		if (!o[i].off) {
			if (i == v->r)
				k = (int)j;
			j++;
		}
	const int to = k + (dy < 0 ? -1 : 1);
	if (to < 0) {
		v->z = WGS_GRID;
		v->sa = WGS_SAS - 1;
		return WGS_MOVED;
	}
	for (unsigned i = 0, j = 0; i < nr; i++)
		if (!o[i].off) {
			if ((int)j == to) {
				v->r = i;
				return WGS_MOVED;
			}
			j++;
		}
	return WGS_NONE;
}

#endif /* ARIEL_LAUNCHER_WGP_SCREEN_H */
