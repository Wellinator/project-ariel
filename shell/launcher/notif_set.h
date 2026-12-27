/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: Settings > Notifications, the user's notification settings (sdk/PROPOSAL-notifications.md
 * points 4A and 5A; the rows the author agreed on 2026-12-22, after the console's own Settings > Notifications).
 *
 * The console's (Sony support, "How to check or delete notifications on PS5 consoles", read 2026-12-22, level 4):
 * Allow Pop-Up Notifications ("see pop-ups for notifications on screen"), Show Preview, Display Time ("how long you see
 * a pop-up before it disappears"), and per type a switch to "turn off automatically while you're playing games" (the
 * video and broadcast cases have no counterpart in Ariel). Play Sound and Haptic Feedback are not here: the launcher
 * has no notification sound and no pad vibration yet, and a row that changes nothing is not offered.
 * Ariel's (no source): the Display Time choices 2.4, 4, 8 and 12 s and its default 4 s (the author, 2026-12-22;
 * launcher/notify.h NOTIF_DISPLAY_MS, the one number for the default); every default (all on, every type always);
 * the types, launcher/notify.h's for the system's own events (Downloads and Copies the console's name; Storage,
 * Reports, Settings and System Ariel's). Title and Trophies have no row yet: a title's notification is step 3 (main),
 * trophies the next version.
 *
 * The rows: one list each, the HUD's settings' kind (launcher/hud_opacity.h struct hudset_def and its uset_* rules):
 *   Allow Pop-Up Notifications  On / Off, On by default        "notif-popups"   "popups on|off"
 *   Show Preview                On / Off, On by default        "notif-preview"  "preview on|off"
 *   Display Time                2.4 s / 4 s / 8 s / 12 s, 4 s  "notif-time"     "time 2.4|4|8|12"
 *   Downloads and Copies, Storage, Reports, Settings, System: Always / Not during games, Always by default
 *                               "notif-games-<type>"           "<type> always|not-in-games"
 * A two-valued row (On / Off, Always / Not during games) flips on one press of confirm and is saved at once, as the
 * console's Settings toggles (the author, 2026-12-22; nset_nav). Display Time is a slider, as the HUD's rows (confirm
 * adjusts, left / right a step, confirm or back keeps the value shown; right is the longer time). No source line (the
 * user's own settings, as the HUD's and the GPU clock's).
 *
 * Where they are kept: one file each, one line, in the folder the HUD's files live in (<root>/system_data/priv/arielos,
 * the launcher's g_gclk.data_dir), written durably as those are (uset_save: system/libs/wgp_file.h wgpf_write_durable).
 * A missing file reads as the default; a refused one as the default too, and says so. The files are this header's.
 *
 * Where they act: Allow Pop-Up, Show Preview and Display Time everywhere (launcher.c nset_apply into the store:
 * notify.h notif_settings; the banner reads Show Preview, notif_draw.h nb_layout_system on the launcher's screens and
 * nb_layout over a title). The per-type switches over a running title (the proposal's step 4, 5A): while a title is on
 * the screen the launcher sets the store's quiet types to nset_title_quiet (notify.h notif_quiet), so a type set Not
 * during games is kept, unseen, and does not pop up; the one up when the title starts ends then, unseen, if its type is
 * one of them, and goes on over the title otherwise (the HUD thread draws it, launcher/hud_live.h). Back on the
 * system's screens none is quiet. Do Not Disturb (the list's, step 5) is the store's own flag (notify.h notif_dnd):
 * it mutes every pop-up on every screen, so it is not in nset_title_quiet's mask.
 *
 * Header-only, no device; host test: shell/notif_set_test (the rows, the files, the store and the banner).
 */
#ifndef ARIEL_LAUNCHER_NOTIF_SET_H
#define ARIEL_LAUNCHER_NOTIF_SET_H

#include <stdbool.h>

#include "hud_opacity.h"
#include "notify.h"

enum nset_kind { NSET_POPUPS, NSET_PREVIEW, NSET_TIME, NSET_GAMES_COPIES, NSET_GAMES_STORAGE, NSET_GAMES_REPORTS,
                 NSET_GAMES_SETTINGS, NSET_GAMES_SYSTEM, NSET_N };
#define NSET_GAMES_FIRST NSET_GAMES_COPIES
#define NSET_NGAMES      (NSET_N - NSET_GAMES_FIRST)

/* The values (0 is none: a zeroed fact reads as the default) */
#define NSET_ON          1u
#define NSET_OFF         2u
#define NSET_ALWAYS      1u
#define NSET_NOT_IN_GAMES 2u

#define NSET_POPUPS_LABEL  "Allow Pop-Up Notifications"
#define NSET_POPUPS_NOTE   "Whether notifications pop up on the screen, over a game too. Off, none pops up; each one " \
	"is still kept in the notification list (the bell beside the power button)."
#define NSET_PREVIEW_LABEL "Show Preview"
#define NSET_PREVIEW_NOTE  "Whether a pop-up shows its message. Off, it shows only the notification's type and where " \
	"it comes from."
#define NSET_TIME_LABEL    "Display Time"
#define NSET_TIME_NOTE     "How long a pop-up stays on the screen before it disappears: 2.4, 4, 8 or 12 seconds. A " \
	"change holds from the next pop-up."
#define NSET_GAMES_TAIL    " Not during games: none of these pops up while a title is on the screen; each one is " \
	"still kept, unseen, for the notification list."

static const struct hudset_def nset_defs[NSET_N] = {
	[NSET_POPUPS]  = { "notif-popups", "popups", NSET_POPUPS_LABEL, 2, NSET_ON, { NSET_ON, NSET_OFF },
	                   { "on", "off" }, { "On", "Off" }, -1 },
	[NSET_PREVIEW] = { "notif-preview", "preview", NSET_PREVIEW_LABEL, 2, NSET_ON, { NSET_ON, NSET_OFF },
	                   { "on", "off" }, { "On", "Off" }, -1 },
	[NSET_TIME]    = { "notif-time", "time", NSET_TIME_LABEL, 4, NOTIF_DISPLAY_MS, { 2400u, NOTIF_DISPLAY_MS, 8000u, 12000u },
	                   { "2.4", "4", "8", "12" }, { "2.4 s", "4 s", "8 s", "12 s" }, 1 },
#define NSET_GAMES_DEF(file, word, label) { file, word, label, 2, NSET_ALWAYS, { NSET_ALWAYS, NSET_NOT_IN_GAMES }, \
	                                    { "always", "not-in-games" }, { "Always", "Not during games" }, -1 }
	[NSET_GAMES_COPIES]   = NSET_GAMES_DEF("notif-games-copies", "copies", "Downloads and Copies"),
	[NSET_GAMES_STORAGE]  = NSET_GAMES_DEF("notif-games-storage", "storage", "Storage"),
	[NSET_GAMES_REPORTS]  = NSET_GAMES_DEF("notif-games-reports", "reports", "Reports"),
	[NSET_GAMES_SETTINGS] = NSET_GAMES_DEF("notif-games-settings", "settings", "Settings"),
	[NSET_GAMES_SYSTEM]   = NSET_GAMES_DEF("notif-games-system", "system", "System"),
#undef NSET_GAMES_DEF
};
_Static_assert(NOTIF_DISPLAY_MS == 4000u, "Display Time's default: 4 s (the author, 2026-12-22)");

/* Each type's row's note: what the type carries, then the switch */
static const char *const nset_games_note[NSET_NGAMES] = {
	"Pop-ups for a title's copy or move between storages: its end, or why it stopped." NSET_GAMES_TAIL,
	"Pop-ups for a USB drive: what was found on it once it is read." NSET_GAMES_TAIL,
	"Pop-ups for an error report: where it was saved, once its notice is closed." NSET_GAMES_TAIL,
	"Pop-ups for a setting that could not be saved, and the WGP map's results." NSET_GAMES_TAIL,
	"Pop-ups for the system: a new version, or one that did not work and gave way to the one before." NSET_GAMES_TAIL,
};

static inline const char *nset_note(unsigned kind)
{
	return kind == NSET_POPUPS ? NSET_POPUPS_NOTE : kind == NSET_PREVIEW ? NSET_PREVIEW_NOTE
	     : kind == NSET_TIME ? NSET_TIME_NOTE : kind < NSET_N ? nset_games_note[kind - NSET_GAMES_FIRST] : "";
}

/* The tests' controls in the adjustment's ctl (struct hudo_ui; 0 in the launcher; HUDO_UI_CTL_SAVE_IN_NAV is 1 << 0) */
enum { NSET_UI_CTL_ROW_BLIND = 1u << 1,         /* home.h: the adjustment takes the first row's setting on every row */
       NSET_UI_CTL_TOGGLE_SLIDER = 1u << 2,     /* nset_nav: a two-valued row adjusts as a slider (before the toggle) */
       NSET_UI_CTL_NO_TOGGLE_HINT = 1u << 3 };  /* nset_ok_verb: a two-valued row offers no confirm hint (before it) */

/* The confirm hint's verb on Notifications' focused row kind, not adjusting: "Change" on a two-valued row (confirm
 * flips it; the Home menu's verb for its value rows, launcher/home_menu_draw.h hmd_hint_verbs); NULL on Display Time
 * (Back alone, as the HUD's slider rows before confirm). */
#define NSET_TOGGLE_HINT "Change"
static inline const char *nset_ok_verb(const struct hudo_ui *u, unsigned kind)
{
	return kind < NSET_N && nset_defs[kind].n == 2 && !(u->ctl & NSET_UI_CTL_NO_TOGGLE_HINT) ? NSET_TOGGLE_HINT : NULL;
}

/* The pad on Notifications' row kind (saved: its value in its file now), as uset_nav, but a two-valued row flips on
 * one confirm: the other value in u->val and u->save set, no adjustment opened (the launcher writes it: NAV_NOTIF_SET,
 * the same save path and the same banner on a failed save as a slider's pick). Display Time adjusts (uset_nav). */
static inline bool nset_nav(struct hudo_ui *u, unsigned kind, unsigned saved, int dx, bool back, bool ok, bool *moved)
{
	const unsigned k = kind < NSET_N ? kind : 0;
	if (!u->adj && ok && nset_defs[k].n == 2 && !(u->ctl & NSET_UI_CTL_TOGGLE_SLIDER)) {
		u->kind = k;
		u->val = uset_next(&nset_defs[k], saved);
		u->save = true;
		*moved = true;
		return true;
	}
	return uset_nav(u, nset_defs, NSET_N, kind, saved, true, dx, back, ok, moved);
}

/* A notification type's "during games" row (NSET_N: none, Title and Trophies) */
static inline unsigned nset_games_kind(unsigned type)
{
	switch (type) {
	case NOTIF_T_COPIES: return NSET_GAMES_COPIES;
	case NOTIF_T_STORAGE: return NSET_GAMES_STORAGE;
	case NOTIF_T_REPORTS: return NSET_GAMES_REPORTS;
	case NOTIF_T_SETTINGS: return NSET_GAMES_SETTINGS;
	case NOTIF_T_SYSTEM: return NSET_GAMES_SYSTEM;
	default: return NSET_N;
	}
}

/* Over a running title (step 4): whether a type's pop-up shows, by the user's values v[NSET_N] */
static inline bool nset_games_shows(const unsigned v[NSET_N], unsigned type)
{
	const unsigned k = nset_games_kind(type);
	return k >= NSET_N || uset_use(&nset_defs[k], v[k]) == NSET_ALWAYS;
}

/* The store's quiet types while a title is on the screen (launcher/notify.h notif_quiet): each type whose row is Not
 * during games (Title and Trophies have no row: always); every type when the banner cannot be drawn over this title
 * (drawn false: no HUD thread with its layer, launcher/hud_live.h), so none runs out its time unseen and is called seen.
 * Do Not Disturb (step 5, the list's) is not here: it is the store's own flag (notify.h notif_dnd), every screen. */
static inline uint32_t nset_title_quiet(const unsigned v[NSET_N], bool drawn)
{
	if (!drawn)
		return NOTIF_QUIET_ALL;
	uint32_t m = 0;
	for (unsigned t = 0; t < NOTIF_T_COUNT; t++)
		if (!nset_games_shows(v, t))
			m |= 1u << t;
	return m;
}

/* The three the store and the banner use now (launcher/notify.h notif_settings) */
static inline void nset_apply(struct notif_store *s, const unsigned v[NSET_N])
{
	notif_settings(s, uset_use(&nset_defs[NSET_POPUPS], v[NSET_POPUPS]) == NSET_ON,
	               uset_use(&nset_defs[NSET_PREVIEW], v[NSET_PREVIEW]) == NSET_ON,
	               uset_use(&nset_defs[NSET_TIME], v[NSET_TIME]));
}

/* Every row's file in data_dir into v (each 0 read, 1 missing, -1 refused: the default); the worst rc. log: one line
 * each into stdout with its prefix (NULL: quiet). */
static inline int nset_load_all(const char *data_dir, unsigned v[NSET_N], unsigned ctl, const char *log)
{
	int worst = 0;
	for (unsigned k = 0; k < NSET_N; k++) {
		char why[PATH_MAX + 96];
		const int rc = uset_load(&nset_defs[k], data_dir, &v[k], ctl, why, sizeof why);
		if (rc < 0 || (rc > 0 && worst == 0))
			worst = rc;
		if (log)
			printf("%s %s (%s)\n", log, nset_defs[k].word, rc > 0 ? "no file: the default" : why);
	}
	return worst;
}

#endif
