/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the Home menu over a running title, its state and rules
 * (sdk/PROPOSAL-home-menu-over-title.md, options 2A, 3A, 4A; TODO/now.md M3). No drawing and no
 * device: the drawing is the UI track's (launcher/home_menu_draw.h, on launcher/canvas.h), and
 * shell/menu_test runs the rules on the CPU.
 *
 * What the system provides (this track) and what the drawing reads:
 *   view      HM_CLOSED (the title alone), HM_MENU (the rows), HM_ASK (the question
 *             "Close <title>?" in place of the rows, DESIGN.md "Home menu"), HM_LIST (the bell's panel, the
 *             notification list: launcher/notif_list.h, sdk/PROPOSAL-notifications.md 6A, step 5)
 *   rows      HM_ROW_RESUME, HM_ROW_HUD (the performance HUD's level: Off, FPS, FPS + frame time,
 *             Graph; sdk/PROPOSAL-frame-telemetry.md 3A), HM_ROW_HUD_OPACITY (the HUD's opacity, 100 to
 *             20 % in steps of 20: launcher/hud_opacity.h; the author, 2026-12-18), HM_ROW_HUD_SIZE (Large,
 *             Medium, Small) and HM_ROW_HUD_POSITION (the four corners; both the author's, 2026-12-19),
 *             HM_ROW_RATE_CAP (the running title's frame-rate cap: Off, every 2nd or 3rd vblank, labelled from the
 *             mode's refresh by launcher/rate_cap_text.h; sdk/PROPOSAL-frame-rate-cap.md 4A, Amendment 1; the author,
 *             2026-12-19), HM_ROW_PATCHES (the title's Patches, launcher/patches.h: opens HM_PATCHES, the screen its
 *             page's Options has too; the author, 2026-12-27), HM_ROW_CLOSE (asks first). The order of this enum is the order the rules move through;
 *             a row that does not exist (hm_row_on) is skipped; the drawing places them
 *   focus     the focused row (HM_MENU), Resume on every opening, so a blind press returns
 *   answer    the focused answer (HM_ASK): Keep playing on every question
 *   hud       the HUD level the menu holds (0..3), kept while the menu is closed
 *   opacity   the HUD's opacity the menu holds (percent, a step of hud_opacity.h), the same; hm_init
 *             starts it at 100, the launcher then sets the user's (launcher.c)
 *   size, corner  the HUD's size (percent of Large) and corner, the same; hm_init starts them at Medium and
 *             the top left, the launcher then sets the user's
 *   rate_cap, cap_row  the running title's frame-rate cap (0..2) and whether its row exists: only for a title with
 *             a status page (the frame records' block, where the cap is published) and a title id (a library
 *             title: a titles.conf entry has no setting, launcher/title_options.h). hm_init starts with no row;
 *             the launcher calls hm_rate_cap_load at every opening: the value live in the page (its rate_cap
 *             word, what the runtime applies; the title page's Options store without publishing), the stored one
 *             (title_opts_rate_cap) only with no page
 *   patch_row, pt, ptv, rep_*  the title's Patches: the row exists (hm_patches_load at every opening; a title with no
 *             patches, or none known yet, has none); pt, the launcher's rows and rules (the loop's side only); ptv, what
 *             HM_PATCHES shows, copied with the menu for the drawing; a direction held there repeats (400 ms, then
 *             every 120 ms: osk_pad.h), the lists being of any length
 *   since_ns  when the view last changed (the drawing's transitions; DESIGN: 260 ms)
 *   where     HM_OVER_TITLE (the title on the screen under the menu) or HM_OVER_HOME (the
 *             launcher's Home on the screen, the title kept open behind it:
 *             sdk/PROPOSAL-home-with-title-open.md 3A); set by the launcher when the screen
 *             changes hands (hm_where_set)
 *   direct    the question was asked with no rows behind it (Options on the open title's tile)
 *   nstore, nl_name, nl_titles, nl_nt  the launcher's notification store and how a title's name is found for a source
 *             line (set by the launcher after hm_init; nstore NULL: no bell). Read and changed by the rules on the
 *             loop's side only: the drawing reads nlv, never the store (the HUD thread draws a copy; it tests nstore
 *             against NULL only)
 *   bell      the focus is on the bell (HM_MENU, with a store), the rows' focus kept under it for down; set with
 *             HM_LIST too (the bell's panel open)
 *   nl, nlv   the list's rules' state (launcher/notif_list.h struct nl_ui) and the view the drawing reads (struct
 *             nl_view, made again after every step of the list and by hm_list_refresh when the store changes; its
 *             unseen is the bell's counter)
 *
 * The rules (the PS5's model: docs/PS5-ALIGNMENT.md, "The system over a running title"; the
 * button roles: Cross confirms, as the launcher's Home; Circle is Back):
 *   Home      over the title: a press opens the menu (a hold goes to Home with the title kept
 *             open, the launcher's rule, title.h; hm_home() with held still opens the menu, for a
 *             title with no status page); with the menu up a press closes it (Resume), a hold
 *             does nothing. Over Home: a press opens the menu, a press with it up dismisses it
 *   Up/Down   move the focus (the rows or the answers), stopping at the ends
 *   Left/Right on the HUD row: the level down / up, stopping at Off and Graph; on the opacity row: a
 *             step down / up, stopping at 20 and 100 %; on the size row: smaller / larger, stopping at Small and
 *             Large; on the position row: the previous / next corner (Top left, Top right, Bottom left, Bottom
 *             right), stopping at the ends; on the frame-rate cap row: the value down / up, stopping at Off and
 *             at the last (every 3rd vblank)
 *   The bell (step 5; the author, 2026-12-23: the list behind a bell, not a row; Ariel's place over a title: the
 *             menu's top right, where the launcher's screens have it, this menu having no power button): Up on the
 *             first row focuses it (with a store); Down returns to that row; Cross opens its panel (HM_LIST, Do Not
 *             Disturb focused); Circle on it closes the menu as on a row. In the panel the presses are the list's
 *             (launcher/notif_list.h nl_nav: up / down, Cross, Circle, Square, Options); Circle on the list closes
 *             the panel, the focus on the bell. Home closes the menu from the panel too. A change to the store (Do
 *             Not Disturb, an opening, a deletion) is HM_EV_NOTIF, the launcher's cue to tell its banner
 *             (notif_sync). hm_home_notif(): Home while a banner is up (its Home cue) opens the menu straight on the
 *             bell's panel with that notification opened
 *   Cross     Resume: closes the menu (the title comes back, from Home too). HUD: the next level
 *             (Graph wraps to Off). Opacity: the next step down (20 wraps to 100). Size: the next smaller
 *             (Small wraps to Large). Position: the next corner (Bottom right wraps to Top left). Frame rate cap: the
 *             next value (the last wraps to Off); its event HM_EV_RATE_CAP is the launcher's cue to store the value
 *             for the title and publish it into the running title's page (hm_rate_cap_apply: at its next flip,
 *             4A). Close title: the
 *             question. In the question: Keep playing
 *             closes it (over the title the title comes back; over Home, Home stays and the title
 *             is kept open); Close title closes the menu and asks the launcher to close the title
 *   Circle    the menu: closes it (over the title Resume, over Home a dismissal). The question:
 *             back to the rows, Close title focused; a direct question (Options): dismissed
 *   Options   hm_ask(), called by the launcher for Options on the open title's tile over Home:
 *             the question at once, Keep playing focused (3A as amended 2026-11-18)
 *   Buttons count on their press (an edge against the last state the menu saw), so a button
 *   already held when the menu opened does nothing until it is pressed again.
 *   Left stick the four directions as the D-pad (hm_stick_dirs, folded into the buttons word by
 *             the callers): pushed beyond 64 from rest, the launcher's own threshold (launcher.c,
 *             nav_update), on its dominant axis; released once back within 32 of rest on the
 *             held axis, so a push near the threshold gives one press, not a flicker of them.
 *
 * What the title is told (3A): hm_publish() writes the system's status page in the frame
 * records' shared block (system/libs/frame_ring.h): ARIEL_SYS_UI_OVERLAID while the menu is up
 * and while the title is behind Home (the runtime answers sceSystemServiceGetStatus
 * is_system_ui_overlaid = 1 and the pad's reads intercepted; sdk/PROPOSAL-home-with-title-open.md
 * 2A), and while a title's dialog is up (`dialog`, set by the launcher from launcher/dialog_host.h:
 * the keyboard has the pad then, as the menu has it; Ariel's rule: the bit is the union, so neither
 * clears it under the other), the HUD level, its opacity, size and corner.
 *
 * Controls of menu_test only: HM_CTL_ASK_ANY (Cross in the question closes the title whatever the
 * focus), HM_CTL_LEVEL (held buttons repeat: no edge), HM_CTL_NO_FLAG (the status page not told),
 * HM_CTL_NO_WHERE (the rules and the page as if always over the title: a dismissal on Home
 * resumes the title, the title behind Home told it is not overlaid), HM_CTL_MENU_ONLY (the bit from the
 * menu's state alone, the dialog not counted; shell/osk_pad_test), HM_CTL_OPA_FREE (the opacity row's left / right
 * not kept in 20..100), HM_CTL_PLACE_WRAP (the size and position rows' left / right wrapping past their ends),
 * HM_CTL_CAP_ANY (the frame-rate cap row whatever the page and the id), HM_CTL_CAP_WRAP (its left / right wrapping
 * past the ends), HM_CTL_CAP_STOP (its Cross stopping at the last value), HM_CTL_CAP_HUD_EV (its change told as
 * HM_EV_HUD, which the launcher does not store), HM_CTL_CAP_NO_PUBLISH (stored, not published), HM_CTL_CAP_NO_LOAD
 * (the value of the last opening kept, not read again), HM_CTL_CAP_STORED (the stored value shown at an opening though
 * the page holds the live one).
 */
#ifndef ARIEL_LAUNCHER_HOME_MENU_H
#define ARIEL_LAUNCHER_HOME_MENU_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "ariel/pad.h"
#include "../../system/libs/frame_ring.h"
#include "hud_opacity.h"
#include "notif_list.h"
#include "osk_pad.h"
#include "patches.h"
#include "rate_cap_text.h"
#include "title_options.h"

_Static_assert(RCAP_N == TOPTS_RATE_MAX + 1u, "the cap's labels and the stored values agree");

enum hm_view { HM_CLOSED, HM_MENU, HM_ASK, HM_LIST, HM_PATCHES };
enum hm_where { HM_OVER_TITLE, HM_OVER_HOME };
enum hm_row { HM_ROW_RESUME, HM_ROW_HUD, HM_ROW_HUD_OPACITY, HM_ROW_HUD_SIZE, HM_ROW_HUD_POSITION, HM_ROW_RATE_CAP,
              HM_ROW_PATCHES, HM_ROW_CLOSE, HM_ROWS };
enum hm_answer { HM_ANS_KEEP, HM_ANS_CLOSE, HM_ANSWERS };
enum { HM_HUD_LEVELS = 4 };     /* 0 off, 1 FPS, 2 + frame time, 3 graph (launcher/hud.h) */

/* What a step did, for the launcher: HM_EV_CLOSE_TITLE is its cue to call title_close();
 * HM_EV_RESUME, the menu closed and the title to be on the screen (over Home: the launcher's cue
 * to give the screen back); HM_EV_HUD, the HUD's level, opacity, size or corner changed; HM_EV_DISMISS, the menu or the question closed with the screen under
 * it kept (over Home only); HM_EV_RATE_CAP, the frame-rate cap changed (the launcher stores and publishes it:
 * hm_rate_cap_apply); HM_EV_NOTIF, the notification list changed the store (Do Not Disturb, an opening, a deletion:
 * the launcher tells its banner). Every event other than NONE means "redraw and publish". */
enum hm_event { HM_EV_NONE, HM_EV_OPEN, HM_EV_RESUME, HM_EV_FOCUS, HM_EV_HUD, HM_EV_ASK, HM_EV_CLOSE_TITLE,
                HM_EV_DISMISS, HM_EV_RATE_CAP, HM_EV_NOTIF };

enum { HM_CTL_ASK_ANY = 1u << 0, HM_CTL_LEVEL = 1u << 1, HM_CTL_NO_FLAG = 1u << 2, HM_CTL_NO_WHERE = 1u << 3,
       HM_CTL_MENU_ONLY = 1u << 4, HM_CTL_OPA_FREE = 1u << 5, HM_CTL_PLACE_WRAP = 1u << 6, HM_CTL_CAP_ANY = 1u << 7,
       HM_CTL_CAP_WRAP = 1u << 8, HM_CTL_CAP_STOP = 1u << 9, HM_CTL_CAP_HUD_EV = 1u << 10,
       HM_CTL_CAP_NO_PUBLISH = 1u << 11, HM_CTL_CAP_NO_LOAD = 1u << 12, HM_CTL_CAP_STORED = 1u << 13 };

/* The left stick as D-pad bits (ARIEL_PAD_BUTTON_LEFT / RIGHT / UP / DOWN, at most one): *held is
 * the direction the stick holds, kept by the caller across states (0 at rest). Pushed: beyond
 * HM_STICK_ON from rest (128) on the dominant axis; held until back within HM_STICK_OFF of rest on
 * that axis's side (hysteresis: one press per push). y grows downwards (ariel/pad.h). */
enum { HM_STICK_ON = 64, HM_STICK_OFF = 32 };

static inline uint32_t hm_stick_dirs(uint32_t *held, uint8_t x, uint8_t y)
{
	const int dx = (int)x - 128, dy = (int)y - 128;
	const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
	uint32_t d = *held;
	if (d) {
		const int v = (d & (ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_RIGHT)) ? dx : dy;
		const int out = (d & (ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_UP)) ? -v : v;
		if (out < HM_STICK_OFF)
			d = 0;
	}
	if (!d && (ax > HM_STICK_ON || ay > HM_STICK_ON))
		d = ax >= ay ? (dx < 0 ? ARIEL_PAD_BUTTON_LEFT : ARIEL_PAD_BUTTON_RIGHT)
		             : (dy < 0 ? ARIEL_PAD_BUTTON_UP : ARIEL_PAD_BUTTON_DOWN);
	*held = d;
	return d;
}

struct home_menu {
	enum hm_view view;
	unsigned focus;                 /* enum hm_row */
	unsigned answer;                /* enum hm_answer */
	unsigned hud;                   /* 0 .. HM_HUD_LEVELS - 1 */
	unsigned opacity;               /* the HUD's, percent: a step of hud_opacity.h */
	unsigned size;                  /* the HUD's size, percent of Large (hud_opacity.h HUDSET_SIZE) */
	unsigned corner;                /* the HUD's corner (hud_opacity.h enum hud_corner) */
	unsigned rate_cap;              /* the running title's frame-rate cap, 0..2 (launcher/title_options.h) */
	bool cap_row;                   /* its row exists: a status page and a title id (hm_rate_cap_load) */
	uint64_t since_ns;
	enum hm_where where;
	bool direct;                    /* HM_ASK with no rows behind it (hm_ask) */
	bool dialog;                    /* a title's dialog is up (the launcher's, dialog_host.h): overlaid too */
	uint32_t prev_buttons;          /* the pad's buttons the menu last saw */
	char title[128];                /* the running title's name ("Close <title>?") */
	struct notif_store *nstore;     /* the launcher's notifications (NULL: no bell); the loop's only */
	nl_name_fn nl_name;             /* a title's name by its id for a source line (NULL: none), over nl_titles */
	const void *nl_titles;
	unsigned nl_nt;
	bool bell;                      /* the focus on the bell (HM_MENU), or its panel open (HM_LIST) */
	struct nl_ui nl;                /* the list's rules (HM_LIST) */
	struct nl_view nlv;             /* what the drawing reads: the list, the bell's counter */
	struct patches *pt;             /* the title's Patches (NULL: none); the loop's only */
	bool patch_row;
	struct patch_view ptv;          /* what the drawing reads of them */
	uint32_t rep_dir;               /* the direction held in HM_PATCHES, and when it counts again */
	uint64_t rep_ns;
	unsigned ctl;
};

static const char *const hm_hud_names[HM_HUD_LEVELS] = { "Off", "FPS", "FPS + frame time", "Graph" };

static inline void hm_init(struct home_menu *m, const char *title, unsigned hud)
{
	*m = (struct home_menu){ .view = HM_CLOSED, .hud = hud < HM_HUD_LEVELS ? hud : 0, .opacity = HUDO_DEFAULT,
	                         .size = HUDS_DEFAULT, .corner = HUDP_DEFAULT };
	snprintf(m->title, sizeof m->title, "%s", title ? title : "");
}

/* Row r exists in this menu: every row but the frame-rate cap's, which needs a status page and a title id, and
 * Patches', which needs a title that has some. */
static inline bool hm_row_on(const struct home_menu *m, unsigned r)
{
	return r < HM_ROWS && (r != HM_ROW_PATCHES || m->patch_row) && (r != HM_ROW_RATE_CAP || m->cap_row || (m->ctl & HM_CTL_CAP_ANY));
}

/* The list's view made again from the store (the launcher's call on a change of the store while the menu is up: a
 * post, a pop-up seen); also the bell's counter. */
static inline void hm_list_refresh(struct home_menu *m)
{
	if (m->nstore)
		nl_view(&m->nlv, m->nstore, &m->nl, m->nl_name, m->nl_titles, m->nl_nt);
}

/* The frame-rate cap row at an opening (the launcher's call, with every HM_EV_OPEN): ring, the title's status page
 * (its frame records' block; NULL: none); id, its title id (NULL or "": a titles.conf entry); stored, the value kept
 * for it (title_opts_rate_cap). The row exists with a page and an id. Its value is what is live: the page's rate_cap
 * word (the one the runtime applies at each flip, which the Options page's store does not change), the stored one only
 * with no page; a value outside 0..2 reads 0. */
static inline void hm_rate_cap_load(struct home_menu *m, const struct ariel_frame_ring *ring, const char *id,
                                    unsigned stored)
{
	m->cap_row = ring && id && id[0];
	const unsigned v = ring && !(m->ctl & HM_CTL_CAP_STORED) ? __atomic_load_n(&ring->rate_cap, __ATOMIC_ACQUIRE)
	                                                         : stored;
	if (!(m->ctl & HM_CTL_CAP_NO_LOAD))
		m->rate_cap = v < RCAP_N ? v : 0u;
}

/* The focus just went (a sync of this turn): the direction held is pressed again to count, one
 * pressed in this same turn too: it was meant for the focus on the screen, the old one. Now, not at the next input: the loss
 * may be over by then. */
static inline void hm_rep_lost(struct home_menu *m)
{
	if (m->pt->lost_new && !(m->pt->ctl & PTC_GONE))
		m->rep_dir = 0;
}

/* The title's Patches at an opening and at every turn while the menu is up (the launcher's calls): p the launcher's
 * rows, src where they come from, id the title's. True when the row came or went, or the screen's rows did: redraw. */
static inline bool hm_patches_load(struct home_menu *m, struct patches *p, const struct patch_src *src, const char *id)
{
	const bool changed = patches_sync(p, src, id), was = m->patch_row;
	m->pt = p;
	hm_rep_lost(m);
	m->patch_row = p->n > 0;
	if (!m->patch_row && m->view == HM_PATCHES)
		m->view = HM_MENU;
	if (!m->patch_row && m->focus == HM_ROW_PATCHES)
		m->focus = HM_ROW_RESUME;
	if (m->view == HM_PATCHES)
		m->ptv = p->v;
	return changed || was != m->patch_row;
}

/* The right stick, every turn, the menu up or not (patches_stick): it reads HM_PATCHES' long note. True: draw it again. */
static inline bool hm_stick(struct home_menu *m, uint8_t y, uint8_t dead, uint64_t now)
{
	if (m->view != HM_PATCHES || !m->pt || !patches_stick(m->pt, y, dead, now))
		return false;
	hm_rep_lost(m);
	m->ptv = m->pt->v;
	return true;
}

/* The rows that exist after row from, up to and with row to: the Down presses from one to the other. */
static inline unsigned hm_rows_between(const struct home_menu *m, unsigned from, unsigned to)
{
	unsigned n = 0;
	for (unsigned r = from + 1; r <= to && r < HM_ROWS; r++)
		n += hm_row_on(m, r);
	return n;
}

/* HM_EV_RATE_CAP's action (the launcher's): the menu's value stored for the title id (the file written; -1 and why in
 * note when it could not be, the value still held for this run) and published into the running title's page (ring
 * NULL: none), which the runtime applies at its next flip. Returns title_opts_set_rate_cap's. */
static inline int hm_rate_cap_apply(const struct home_menu *m, struct title_opts *o, const char *id,
                                    struct ariel_frame_ring *ring, char *note, size_t n)
{
	const int rc = title_opts_set_rate_cap(o, id, m->rate_cap, note, n);
	if (!(m->ctl & HM_CTL_CAP_NO_PUBLISH))
		title_opts_publish_rate_cap(ring, m->rate_cap);
	return rc;
}

static inline enum hm_event hm_set_view(struct home_menu *m, enum hm_view v, uint64_t now, enum hm_event ev)
{
	m->view = v;
	m->since_ns = now;
	if (v != HM_ASK)
		m->direct = false;
	return ev;
}

static inline bool hm_on_home(const struct home_menu *m)
{
	return m->where == HM_OVER_HOME && !(m->ctl & HM_CTL_NO_WHERE);
}

/* Closed with the screen under it kept: over the title that is the title (Resume); over Home,
 * Home (a dismissal, the title still behind it). */
static inline enum hm_event hm_close_keep(struct home_menu *m, uint64_t now)
{
	return hm_set_view(m, HM_CLOSED, now, hm_on_home(m) ? HM_EV_DISMISS : HM_EV_RESUME);
}

/* The screen changed hands (the launcher's call): the menu closed, the page not written (the
 * launcher publishes). */
static inline void hm_where_set(struct home_menu *m, enum hm_where w, uint64_t now)
{
	if (m->view != HM_CLOSED)
		hm_set_view(m, HM_CLOSED, now, HM_EV_NONE);
	m->where = w;
}

/* Options on the open title's tile over Home: the question at once, Keep playing focused. Only
 * over Home with nothing up (the launcher's own notice is the launcher's to check). */
static inline enum hm_event hm_ask(struct home_menu *m, uint64_t now)
{
	if (m->view != HM_CLOSED || !hm_on_home(m))
		return HM_EV_NONE;
	m->answer = HM_ANS_KEEP;
	hm_set_view(m, HM_ASK, now, HM_EV_ASK);
	m->direct = true;
	return HM_EV_ASK;
}

/* Home while a banner is up (its Home cue, launcher/notif_draw.h): the menu opens on the list, notification id opened
 * (seen; launcher/notif_list.h nl_cue_open). Only with the menu closed and the store holding id: else HM_EV_NONE and
 * the caller's Home as ever. */
static inline enum hm_event hm_home_notif(struct home_menu *m, uint32_t id, uint64_t now)
{
	if (m->view != HM_CLOSED || !m->nstore || !nl_cue_open(&m->nl, m->nstore, id))
		return HM_EV_NONE;
	m->focus = HM_ROW_RESUME;
	m->answer = HM_ANS_KEEP;
	m->bell = true;
	hm_list_refresh(m);
	return hm_set_view(m, HM_LIST, now, HM_EV_OPEN);
}

/* Home, from title_poll(): held = TITLE_EV_HOME_HOLD, else TITLE_EV_HOME_PRESS. */
static inline enum hm_event hm_home(struct home_menu *m, bool held, uint64_t now)
{
	if (m->view == HM_CLOSED) {
		m->focus = HM_ROW_RESUME;
		m->answer = HM_ANS_KEEP;
		m->bell = false;
		hm_list_refresh(m);             /* the bell's counter */
		return hm_set_view(m, HM_MENU, now, HM_EV_OPEN);
	}
	if (held)
		return HM_EV_NONE;
	return hm_close_keep(m, now);
}

/* The pad's buttons word now (ARIEL_PAD_BUTTON_*): one step of the rules on its presses. Called
 * with every state read, the menu up or not (so the edges start from what was held at opening). */
static inline enum hm_event hm_buttons(struct home_menu *m, uint32_t buttons, uint64_t now)
{
	const uint32_t press = (m->ctl & HM_CTL_LEVEL) ? buttons : buttons & ~m->prev_buttons;
	m->prev_buttons = buttons;
	if (m->view == HM_PATCHES && m->pt) {
		const uint32_t dirs = ARIEL_PAD_BUTTON_UP | ARIEL_PAD_BUTTON_DOWN | ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_RIGHT;
		uint32_t k = press;
		if (press & dirs) {
			m->rep_dir = press & dirs;
			m->rep_ns = now + OSKP_REPEAT_FIRST_MS * 1000000ull;
		} else if (!(buttons & m->rep_dir))
			m->rep_dir = 0;
		else if (!press && now >= m->rep_ns) {
			k = m->rep_dir;
			m->rep_ns = now + OSKP_REPEAT_NEXT_MS * 1000000ull;
		}
		if (!k)
			return HM_EV_NONE;
		const int dx = k & ARIEL_PAD_BUTTON_LEFT ? -1 : k & ARIEL_PAD_BUTTON_RIGHT ? 1 : 0;
		const int dy = k & ARIEL_PAD_BUTTON_UP ? -1 : k & ARIEL_PAD_BUTTON_DOWN ? 1 : 0;
		const enum patches_ev e = patches_nav(m->pt, dx, dy, k & ARIEL_PAD_BUTTON_CIRCLE, k & ARIEL_PAD_BUTTON_CROSS);
		hm_rep_lost(m);
		m->ptv = m->pt->v;
		return e == PTN_LEAVE ? hm_set_view(m, HM_MENU, now, HM_EV_FOCUS) : e == PTN_NONE ? HM_EV_NONE : HM_EV_FOCUS;
	}
	if (m->view == HM_CLOSED || !press)
		return HM_EV_NONE;
	if (m->pt && m->pt->lost && !(m->pt->ctl & PTC_GONE))   /* Patches fell back to this view, not drawn yet */
		return HM_EV_NONE;
	const bool up = press & ARIEL_PAD_BUTTON_UP, down = press & ARIEL_PAD_BUTTON_DOWN;
	const bool left = press & ARIEL_PAD_BUTTON_LEFT, right = press & ARIEL_PAD_BUTTON_RIGHT;
	const bool cross = press & ARIEL_PAD_BUTTON_CROSS, circle = press & ARIEL_PAD_BUTTON_CIRCLE;

	if (m->view == HM_LIST) {       /* the notification list's presses (launcher/notif_list.h) */
		const unsigned keys = (up ? NL_KEY_UP : 0u) | (down ? NL_KEY_DOWN : 0u) | (cross ? NL_KEY_OK : 0u) |
		                      (circle ? NL_KEY_BACK : 0u) | (press & ARIEL_PAD_BUTTON_SQUARE ? NL_KEY_SQUARE : 0u) |
		                      (press & ARIEL_PAD_BUTTON_OPTIONS ? NL_KEY_OPTIONS : 0u);
		if (!keys || !m->nstore)
			return HM_EV_NONE;
		const enum nl_ev e = nl_nav(&m->nl, m->nstore, keys);
		if (e == NL_EV_LEAVE) {         /* the panel closed, the focus on the bell */
			m->bell = !(m->nl.ctl & NL_CTL_LEAVE_LOST);
			hm_list_refresh(m);
			return hm_set_view(m, HM_MENU, now, HM_EV_FOCUS);
		}
		hm_list_refresh(m);
		return e == NL_EV_NONE ? HM_EV_NONE : e == NL_EV_MOVED ? HM_EV_FOCUS : HM_EV_NOTIF;
	}

	if (m->view == HM_ASK) {
		if (cross) {
			if (m->answer == HM_ANS_CLOSE || (m->ctl & HM_CTL_ASK_ANY))
				return hm_set_view(m, HM_CLOSED, now, HM_EV_CLOSE_TITLE);
			return hm_close_keep(m, now);
		}
		if (circle) {
			if (m->direct)
				return hm_close_keep(m, now);
			m->focus = HM_ROW_CLOSE;
			return hm_set_view(m, HM_MENU, now, HM_EV_FOCUS);
		}
		if (up && m->answer > 0) {
			m->answer--;
			return HM_EV_FOCUS;
		}
		if (down && m->answer + 1 < HM_ANSWERS) {
			m->answer++;
			return HM_EV_FOCUS;
		}
		return HM_EV_NONE;
	}

	/* HM_MENU */
	if (m->bell) {                  /* the bell: Cross its panel, Down the row under it, Circle as on a row */
		if (!m->nstore) {
			m->bell = false;
			return HM_EV_FOCUS;
		}
		if (cross) {
			nl_enter(&m->nl);
			hm_list_refresh(m);
			return hm_set_view(m, HM_LIST, now, HM_EV_FOCUS);
		}
		if (circle)
			return hm_close_keep(m, now);
		if (down) {
			m->bell = false;
			return HM_EV_FOCUS;
		}
		return HM_EV_NONE;
	}
	if (cross) {
		switch (m->focus) {
		case HM_ROW_RESUME:
			return hm_set_view(m, HM_CLOSED, now, HM_EV_RESUME);
		case HM_ROW_HUD:
			m->hud = (m->hud + 1u) % HM_HUD_LEVELS;
			return HM_EV_HUD;
		case HM_ROW_HUD_OPACITY:
			m->opacity = hudo_next(m->opacity);
			return HM_EV_HUD;
		case HM_ROW_HUD_SIZE:
			m->size = hudset_next(HUDSET_SIZE, m->size);
			return HM_EV_HUD;
		case HM_ROW_HUD_POSITION:
			m->corner = hudset_next(HUDSET_POSITION, m->corner);
			return HM_EV_HUD;
		case HM_ROW_RATE_CAP:
			if (!hm_row_on(m, HM_ROW_RATE_CAP))
				return HM_EV_NONE;
			m->rate_cap = (m->ctl & HM_CTL_CAP_STOP) ? rcap_step(m->rate_cap, 1) : rcap_next(m->rate_cap);
			return (m->ctl & HM_CTL_CAP_HUD_EV) ? HM_EV_HUD : HM_EV_RATE_CAP;
		case HM_ROW_PATCHES:
			if (!m->patch_row || !m->pt)
				return HM_EV_NONE;
			patches_open(m->pt);
			m->ptv = m->pt->v;
			m->rep_dir = 0;
			return hm_set_view(m, HM_PATCHES, now, HM_EV_FOCUS);
		default:
			m->answer = HM_ANS_KEEP;
			return hm_set_view(m, HM_ASK, now, HM_EV_ASK);
		}
	}
	if (circle)
		return hm_close_keep(m, now);
	if (m->focus == HM_ROW_HUD && (left || right)) {
		const unsigned was = m->hud;
		if (left && m->hud > 0)
			m->hud--;
		else if (right && m->hud + 1u < HM_HUD_LEVELS)
			m->hud++;
		return m->hud != was ? HM_EV_HUD : HM_EV_NONE;
	}
	if (m->focus == HM_ROW_HUD_OPACITY && (left || right)) {
		const unsigned was = m->opacity;
		m->opacity = (m->ctl & HM_CTL_OPA_FREE) ? m->opacity + (right ? HUDO_STEP : 0u - HUDO_STEP)
		                                        : hudo_step(m->opacity, right ? 1 : -1);
		return m->opacity != was ? HM_EV_HUD : HM_EV_NONE;
	}
	if ((m->focus == HM_ROW_HUD_SIZE || m->focus == HM_ROW_HUD_POSITION) && (left || right)) {
		const unsigned kind = m->focus == HM_ROW_HUD_SIZE ? HUDSET_SIZE : HUDSET_POSITION;
		unsigned *v = kind == HUDSET_SIZE ? &m->size : &m->corner;
		const unsigned was = *v;
		*v = hudset_step(kind, *v, right ? 1 : -1);
		if (*v == was && (m->ctl & HM_CTL_PLACE_WRAP))  /* control: past the end to the other end */
			*v = hudset_next(kind, *v);
		return *v != was ? HM_EV_HUD : HM_EV_NONE;
	}
	if (m->focus == HM_ROW_RATE_CAP && hm_row_on(m, HM_ROW_RATE_CAP) && (left || right)) {
		const unsigned was = m->rate_cap;
		m->rate_cap = rcap_step(m->rate_cap, right ? 1 : -1);
		if (m->rate_cap == was && (m->ctl & HM_CTL_CAP_WRAP))   /* control: past the end to the other end */
			m->rate_cap = right ? 0u : RCAP_N - 1u;
		if (m->rate_cap == was)
			return HM_EV_NONE;
		return (m->ctl & HM_CTL_CAP_HUD_EV) ? HM_EV_HUD : HM_EV_RATE_CAP;
	}
	if (up || down) {       /* the next row that exists that way; none: the focus stays */
		for (unsigned r = m->focus; up ? r > 0 : r + 1u < HM_ROWS;) {
			r = up ? r - 1u : r + 1u;
			if (hm_row_on(m, r)) {
				m->focus = r;
				return HM_EV_FOCUS;
			}
		}
		if (up && m->nstore && !(m->nl.ctl & NL_CTL_NO_BELL)) {  /* up past the first row: the bell (the rows' focus
			                                                          * kept for down) */
			m->bell = true;
			return HM_EV_FOCUS;
		}
	}
	return HM_EV_NONE;
}

/* The system's flags the menu stands for: ARIEL_SYS_UI_OVERLAID while it is up, while the title is
 * behind Home, and while a title's dialog is up (the union). */
static inline uint32_t hm_system_flags(const struct home_menu *m)
{
	if (m->ctl & HM_CTL_NO_FLAG)
		return 0u;
	const bool dialog = m->dialog && !(m->ctl & HM_CTL_MENU_ONLY);
	return m->view != HM_CLOSED || hm_on_home(m) || dialog ? (uint32_t)ARIEL_SYS_UI_OVERLAID : 0u;
}

/* The status page in the title's shared block (NULL: a title with no block; nothing to tell). */
static inline void hm_publish(const struct home_menu *m, struct ariel_frame_ring *ring)
{
	if (!ring)
		return;
	__atomic_store_n(&ring->hud, m->hud, __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_opacity, hudo_use(m->opacity), __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_size, (uint16_t)hudset_use(HUDSET_SIZE, m->size), __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_corner, (uint16_t)hudset_use(HUDSET_POSITION, m->corner), __ATOMIC_RELEASE);
	/* the system's hold of the screen (launcher/hold.h) is not the menu's: kept */
	const uint32_t keep = ariel_system_flags(ring) & (uint32_t)ARIEL_SYS_DISPLAY_HELD;
	ariel_system_set(ring, hm_system_flags(m) | keep);
}

#endif
