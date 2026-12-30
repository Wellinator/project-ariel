/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification list, its rules and what its drawings read (sdk/PROPOSAL-notifications.md
 * option 6A, step 5). The UI track's file. No drawing and no device: the list is the panel the bell beside the power
 * button expands (the author, 2026-12-23: "a bell notification button next to the power button, with a counter, that
 * expands the notifications when pressed"), laid out by launcher/notif_panel.h and painted on the launcher's screens
 * by launcher/notif_list_draw.h (GPU quads) and over a running title by launcher/home_menu_draw.h (the Home menu's
 * bell, on the CPU in the HUD thread's layer); both read the same rules here and the same words.
 *
 * The console's (Sony support, "How to check or delete notifications on PS5 consoles", read 2026-12-22, level 4): the
 * control center's Notifications entry lists "your most recent notifications at the top"; one is opened by selecting
 * it; the square button deletes the one highlighted; the options button, then Delete All Notifications; Do Not Disturb
 * is in the same entry. Ariel's (no source): the place (a bell button with a counter beside the power button, its
 * panel hanging under it: Ariel has no control center), Do Not Disturb as the list's first row, the unseen mark (a
 * dot), the question before Delete All (the launcher's grammar: a Delete asks first, Settings > Storage), Square
 * deleting at once with no question (the console's page names no question), what "opened" shows (the whole
 * notification in the panel), and the words.
 *
 * The list: row 0 is Do Not Disturb (On / Off, confirm flips it: launcher/notify.h notif_dnd, never written to a file:
 * a restart starts with it off); row 1 + i is the i-th notification kept, the newest first (notif_at's order: its post
 * or its last update). The focus follows its notification by id when the list changes under it (a new post on top, an
 * update moving one up); a deleted one leaves the focus at its place (the next one, or the last). At most NL_SHOWN
 * notifications are drawn at once under Do Not Disturb; the window (top) follows the focus.
 *
 *   nl_order(s, ids)                  the ids kept, the newest first; their count
 *   nl_sync(u, s)                     the focus and the window after a change of the store (called by nl_nav and
 *                                     the drawings' nl_view; a view never changes u)
 *   nl_nav(u, s, keys)                one press (NL_KEY_*): see below; the event
 *   nl_cue_open(u, s, id)             the banner's Home cue: the list opened on that notification, opened (seen)
 *   nl_view(v, s, u, titles, nt)      what the drawings read: the rows shown, the focused or opened one, the counts
 *
 * The keys (each a press):
 *   the list     up / down move (row 0 Do Not Disturb, then the notifications); confirm on Do Not Disturb flips it, on a
 *                notification opens it (NL_OPEN; marked seen: notify.h notif_open); Square deletes the focused
 *                notification at once (notif_delete; its pop-up ends if it is up); Options opens the menu (with at least
 *                one notification); back leaves (NL_EV_LEAVE: the caller's place before)
 *   opened       back or confirm: the list, on it; Square deletes it, the list on its place
 *   the menu     one item, Delete All Notifications (NL_DEL_ALL); confirm asks; back or Options close it
 *   the question "Delete all N notifications?", Keep focused; up / down; confirm on Delete All deletes every one
 *                (notif_clear; Do Not Disturb kept), the focus on Do Not Disturb; on Keep, or back: the list as it was
 *
 * Controls of shell/notif_list_test only (u->ctl): NL_CTL_FOCUS_BY_INDEX (the focus kept by its row, not its id: a new
 * post moves it to another notification), NL_CTL_SQUARE_OFF_BY_ONE (Square deletes the row's index as an entry's,
 * Do Not Disturb not counted: the one under the focus), NL_CTL_OPEN_NO_SEEN (opening does not mark it seen),
 * NL_CTL_ASK_SKIPPED (Delete All deletes at once, no question), NL_CTL_OLDEST_FIRST (the list the oldest first),
 * NL_CTL_NO_MARK (the views mark none unseen), NL_CTL_CUE_MENU (the cue opens nothing: as before step 5); read by the
 * bell's places (launcher/home.h, launcher/home_menu.h): NL_CTL_NO_BELL (the bell never takes the focus: past the last
 * tab the power button, up from the Home menu's first row nothing), NL_CTL_LEAVE_LOST (back from the panel leaves the
 * focus off the bell: the tab, or the menu's row); NL_CTL_SOURCE_REPEAT (a row's line never marked as repeating its
 * type's name: the opened one's type drawn under a line that is the same words, as before 2026-12-23), NL_CTL_LEAD_BLIND
 * (a post marked NOTIF_M_LEAD drawn as any other: its title line, what was found, cut at the row's right).
 */
#ifndef ARIEL_LAUNCHER_NOTIF_LIST_H
#define ARIEL_LAUNCHER_NOTIF_LIST_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "notify.h"

#define NL_SHOWN        7u      /* notifications drawn at once under Do Not Disturb (Ariel's: the rows' column at 1080) */
#define NL_DND_LABEL    "Do Not Disturb"
#define NL_EMPTY        "No notifications"
#define NL_DEL_ALL      "Delete All Notifications"
#define NL_KEEP         "Keep"
#define NL_DEL_ANSWER   "Delete All"
#define NL_ASK_NOTE     "Every notification in the list is deleted, seen or not. Do Not Disturb stays as it is."
#define NL_MENU_NOTE    "Deletes every notification in the list. It asks first."
#define NL_OPEN_KEYS    "Back returns to the list. Square deletes it."      /* before 2026-12-23 (nlp_ctl's control) */

enum nl_at { NL_LIST, NL_OPEN, NL_MENU, NL_ASK };
enum nl_ev { NL_EV_NONE, NL_EV_MOVED, NL_EV_DND, NL_EV_OPENED, NL_EV_DELETED, NL_EV_CLEARED, NL_EV_LEAVE };
enum { NL_KEY_UP = 1u << 0, NL_KEY_DOWN = 1u << 1, NL_KEY_OK = 1u << 2, NL_KEY_BACK = 1u << 3, NL_KEY_SQUARE = 1u << 4,
       NL_KEY_OPTIONS = 1u << 5 };
enum { NL_CTL_FOCUS_BY_INDEX = 1u << 0, NL_CTL_SQUARE_OFF_BY_ONE = 1u << 1, NL_CTL_OPEN_NO_SEEN = 1u << 2,
       NL_CTL_ASK_SKIPPED = 1u << 3, NL_CTL_OLDEST_FIRST = 1u << 4, NL_CTL_NO_MARK = 1u << 5, NL_CTL_CUE_MENU = 1u << 6,
       NL_CTL_NO_BELL = 1u << 7, NL_CTL_LEAVE_LOST = 1u << 8, NL_CTL_SOURCE_REPEAT = 1u << 9,
       NL_CTL_LEAD_BLIND = 1u << 10 /* a post's leading title line left at the row's right, cut */ };

struct nl_ui {
	unsigned at;            /* enum nl_at */
	unsigned sel;           /* 0 Do Not Disturb, 1 + i the i-th notification (nl_order) */
	uint32_t sel_id;        /* the focused notification's id (0: Do Not Disturb) */
	unsigned top;           /* the first notification drawn */
	uint32_t open_id;       /* NL_OPEN: the one opened */
	unsigned asel;          /* NL_ASK: 0 Keep, 1 Delete All */
	unsigned ctl;
};

/* The ids kept, the newest first (by the post or the last update, ties by id: notify.h notif_at's order) */
static inline unsigned nl_order(const struct notif_store *s, unsigned ctl, uint32_t ids[NOTIF_MAX])
{
	const struct notif *p[NOTIF_MAX];
	unsigned n = 0;
	for (unsigned i = 0; i < NOTIF_MAX; i++) {
		const struct notif *e = &s->e[i];
		if (!e->id)
			continue;
		unsigned k = n++;
		while (k > 0 && (p[k - 1]->time_ns < e->time_ns || (p[k - 1]->time_ns == e->time_ns && p[k - 1]->id < e->id))) {
			p[k] = p[k - 1];
			k--;
		}
		p[k] = e;
	}
	for (unsigned i = 0; i < n; i++)
		ids[i] = p[(ctl & NL_CTL_OLDEST_FIRST) ? n - 1 - i : i]->id;
	return n;
}

/* The focus (by id), the window and the view after a change; ids/n: nl_order's */
static inline void nl_sync_(struct nl_ui *u, const struct notif_store *s, const uint32_t *ids, unsigned n)
{
	if (u->sel_id && !(u->ctl & NL_CTL_FOCUS_BY_INDEX))
		for (unsigned i = 0; i < n; i++)
			if (ids[i] == u->sel_id)
				u->sel = 1 + i;
	if (u->sel > n)
		u->sel = n;
	u->sel_id = u->sel ? ids[u->sel - 1] : 0;
	if (u->at == NL_OPEN && !notif_find(s, u->open_id))
		u->at = NL_LIST;
	if ((u->at == NL_MENU || u->at == NL_ASK) && !n)
		u->at = NL_LIST;
	if (u->sel) {
		const unsigned e = u->sel - 1;
		if (e < u->top)
			u->top = e;
		if (e >= u->top + NL_SHOWN)
			u->top = e + 1 - NL_SHOWN;
	}
	const unsigned most = n > NL_SHOWN ? n - NL_SHOWN : 0;
	if (u->top > most)
		u->top = most;
}
static inline void nl_sync(struct nl_ui *u, const struct notif_store *s)
{
	uint32_t ids[NOTIF_MAX];
	const unsigned n = nl_order(s, u->ctl, ids);
	nl_sync_(u, s, ids, n);
}

/* The list's place at its opening: Do Not Disturb focused, the window at the top */
static inline void nl_enter(struct nl_ui *u)
{
	const unsigned ctl = u->ctl;
	*u = (struct nl_ui){ .ctl = ctl };
}

/* One press (keys: NL_KEY_*, the first that applies); the store changed by its actions */
static inline enum nl_ev nl_nav(struct nl_ui *u, struct notif_store *s, unsigned keys)
{
	uint32_t ids[NOTIF_MAX];
	unsigned n = nl_order(s, u->ctl, ids);
	nl_sync_(u, s, ids, n);
	const bool up = keys & NL_KEY_UP, down = keys & NL_KEY_DOWN, ok = keys & NL_KEY_OK, back = keys & NL_KEY_BACK,
	           sq = keys & NL_KEY_SQUARE, opt = keys & NL_KEY_OPTIONS;
	switch (u->at) {
	case NL_OPEN:
		if (sq) {
			notif_delete(s, u->open_id);
			u->at = NL_LIST;
			u->sel_id = 0;          /* its place kept: the next one */
			n = nl_order(s, u->ctl, ids);
			nl_sync_(u, s, ids, n);
			return NL_EV_DELETED;
		}
		if (back || ok) {
			u->at = NL_LIST;
			return NL_EV_MOVED;
		}
		return NL_EV_NONE;
	case NL_MENU:
		if (ok) {
			if (u->ctl & NL_CTL_ASK_SKIPPED) {
				notif_clear(s);
				u->at = NL_LIST;
				u->sel = u->top = 0;
				u->sel_id = 0;
				return NL_EV_CLEARED;
			}
			u->at = NL_ASK;
			u->asel = 0;
			return NL_EV_MOVED;
		}
		if (back || opt) {
			u->at = NL_LIST;
			return NL_EV_MOVED;
		}
		return NL_EV_NONE;
	case NL_ASK:
		if (ok && u->asel == 1) {
			notif_clear(s);
			u->at = NL_LIST;
			u->sel = u->top = 0;
			u->sel_id = 0;
			return NL_EV_CLEARED;
		}
		if (ok || back) {
			u->at = NL_LIST;
			return NL_EV_MOVED;
		}
		if ((up && u->asel) || (down && !u->asel)) {
			u->asel = up ? 0 : 1;
			return NL_EV_MOVED;
		}
		return NL_EV_NONE;
	default:
		break;
	}
	if (back)
		return NL_EV_LEAVE;
	if (up || down) {
		if (up ? !u->sel : u->sel >= n)
			return NL_EV_NONE;
		u->sel = up ? u->sel - 1 : u->sel + 1;
		u->sel_id = 0;
		nl_sync_(u, s, ids, n);
		return NL_EV_MOVED;
	}
	if (ok && !u->sel) {
		notif_dnd(s, !s->dnd);
		return NL_EV_DND;
	}
	if (ok) {
		u->at = NL_OPEN;
		u->open_id = ids[u->sel - 1];
		if (!(u->ctl & NL_CTL_OPEN_NO_SEEN))
			notif_open(s, u->open_id);
		return NL_EV_OPENED;
	}
	if (sq && u->sel) {
		const unsigned k = (u->ctl & NL_CTL_SQUARE_OFF_BY_ONE) && u->sel < n ? u->sel : u->sel - 1;
		notif_delete(s, ids[k]);
		u->sel_id = 0;                  /* its place kept: the next one, or the last */
		n = nl_order(s, u->ctl, ids);
		nl_sync_(u, s, ids, n);
		return NL_EV_DELETED;
	}
	if (opt && n) {
		u->at = NL_MENU;
		return NL_EV_MOVED;
	}
	return NL_EV_NONE;
}

/* The banner's Home cue (the console's pop-up: its system button opens the notification; docs/PS5-ALIGNMENT.md "The
 * pop-up's PS button cue"): the list on notification id, opened and marked seen. false: not kept (nothing opened). */
static inline bool nl_cue_open(struct nl_ui *u, struct notif_store *s, uint32_t id)
{
	if ((u->ctl & NL_CTL_CUE_MENU) || !notif_find(s, id))
		return false;
	nl_enter(u);
	u->sel_id = id;
	nl_sync(u, s);
	u->at = NL_OPEN;
	u->open_id = id;
	notif_open(s, id);
	return true;
}

/* ---- what the drawings read ---- */

#define NL_LINE_MAX     128     /* a title's name (home.h struct title name) or a post's title line */
struct nl_row {
	uint32_t id;
	uint8_t type, kind;
	bool seen;
	char line[NL_LINE_MAX];         /* its source line: a title's name, else its own title line, else its id or type */
	bool repeat;                    /* line is only its type's name (a system post, launcher.c notif_show): the type
	                                 * is not written again beside it (notif_panel.h) */
	char text[NOTIF_TEXT_MAX];
};
struct nl_view {
	unsigned at, sel, top, asel;    /* the rules' (nl_ui), after nl_sync */
	unsigned n, unseen;             /* the notifications kept, those unseen */
	bool dnd;                       /* Do Not Disturb */
	unsigned nrows;                 /* notifications drawn: row[k] is the (top + k)-th */
	struct nl_row row[NL_SHOWN];
	bool has_cur;                   /* cur: the focused notification (NL_LIST on one) or the one opened (NL_OPEN) */
	struct nl_row cur;
	unsigned ctl;
};

/* A notification's source line, as the banner names it (launcher/notif_draw.h nb_layout, Show Preview on): a title's
 * name (titles: its id, via name_of; NULL none), else its own title line, else its id; the system's: its title line,
 * else its type's name. repeat: a system post's line that is its type's name (the banner's rule, notif_draw.h
 * nb_repeats_type: the type's name is not drawn twice) */
typedef const char *(*nl_name_fn)(const void *titles, unsigned nt, const char *id);
static inline void nl_row_of(struct nl_row *r, const struct notif *e, nl_name_fn name_of, const void *titles,
                             unsigned nt, unsigned ctl)
{
	const char *tn = e->source[0] && name_of ? name_of(titles, nt, e->source) : NULL;
	const char *line = tn ? tn : e->title[0] ? e->title : e->source[0] ? e->source : notif_type_name(e->type);
	r->id = e->id;
	r->type = e->type;
	r->kind = e->kind;
	r->seen = e->seen || (ctl & NL_CTL_NO_MARK);
	snprintf(r->line, sizeof r->line, "%s", line);
	r->repeat = !e->source[0] && !strcmp(line, notif_type_name(e->type)) && !(ctl & NL_CTL_SOURCE_REPEAT);
	snprintf(r->text, sizeof r->text, "%s", e->text);
	if (e->mark == NOTIF_M_LEAD && e->title[0] && !(ctl & NL_CTL_LEAD_BLIND)) {     /* a source line is cut at the row's right */
		snprintf(r->line, sizeof r->line, "%s", notif_type_name(e->type));
		r->repeat = true;
		snprintf(r->text, sizeof r->text, "%s: %.*s", e->title, (int)(sizeof r->text - sizeof e->title - 2), e->text);
	}
}

/* The view of u over s (u itself unchanged: a copy is synced) */
static inline void nl_view(struct nl_view *v, const struct notif_store *s, const struct nl_ui *u0, nl_name_fn name_of,
                           const void *titles, unsigned nt)
{
	uint32_t ids[NOTIF_MAX];
	struct nl_ui u = *u0;
	const unsigned n = nl_order(s, u.ctl, ids);
	nl_sync_(&u, s, ids, n);
	memset(v, 0, sizeof *v);
	v->at = u.at;
	v->sel = u.sel;
	v->top = u.top;
	v->asel = u.asel;
	v->n = n;
	v->unseen = (u.ctl & NL_CTL_NO_MARK) ? 0 : notif_unseen(s);
	v->dnd = s->dnd;
	v->ctl = u.ctl;
	for (unsigned k = 0; k < NL_SHOWN && u.top + k < n; k++)
		nl_row_of(&v->row[v->nrows++], notif_find(s, ids[u.top + k]), name_of, titles, nt, u.ctl);
	const uint32_t cid = u.at == NL_OPEN ? u.open_id : u.sel ? ids[u.sel - 1] : 0;
	const struct notif *c = cid ? notif_find(s, cid) : NULL;
	if (c) {
		v->has_cur = true;
		nl_row_of(&v->cur, c, name_of, titles, nt, u.ctl);
	}
}

/* The unseen count the bell's counter shows (the views' rule: none under NL_CTL_NO_MARK) */
static inline unsigned nl_unseen(const struct nl_ui *u, const struct notif_store *s)
{
	return (u->ctl & NL_CTL_NO_MARK) ? 0u : notif_unseen(s);
}

/* The Delete All question's line */
static inline void nl_ask_text(unsigned n, char *out, size_t sz)
{
	if (n == 1)
		snprintf(out, sz, "Delete the notification?");
	else
		snprintf(out, sz, "Delete all %u notifications?", n);
}

#endif
