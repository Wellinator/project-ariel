/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the system's notifications, one store and the pop-up queue
 * (sdk/PROPOSAL-notifications.md, approved 2026-12-22: 1A the keyed store, 2A in memory for the
 * session, 4A one pop-up at a time with a queue behind it; step 1). No drawing: the pop-up is
 * drawn as the banner (launcher/notif_draw.h, step 2, wired in by launcher.c and home.h
 * scene_boot; over a running title by the HUD thread, step 4, launcher/notif_live.h); the list is
 * step 5 (launcher/notif_list.h: Do Not Disturb, open, delete, Delete All).
 *
 * The console's model (Sony support, "How to check or delete notifications on PS5 consoles", read
 * 2026-12-22, level 4; docs/PS5-ALIGNMENT.md "Notifications"): the system keeps the notifications
 * (the control center's list, the most recent first) and pops each one up on the screen for the
 * user's Display Time. Ariel's own (no source): the bound, the kinds, the keys, the default time.
 *
 *   notif_init(s, display_ms)          an empty store; display_ms the pop-up's time (NOTIF_DISPLAY_MS:
 *                                     Display Time's default, 4 s; notif_draw.h's choices)
 *   notif_post(s, type, kind, key, source, title, text, now_ns)
 *                                     a notification (source: NULL or "" the system, else a title id;
 *                                     title: its first line, may be empty; text: its line): a new
 *                                     entry at the queue's end, or with a key
 *                                     (non-zero) of an entry still kept, that entry updated in place
 *                                     (source, title, text, kind, time; not seen again): the one popped up now is
 *                                     redrawn with its time started again, one still waiting keeps
 *                                     its place, one already seen waits again at the end. Past
 *                                     NOTIF_MAX entries the oldest (by its post or last update, ties
 *                                     by id, as notif_at) not popped up now is dropped, from the
 *                                     queue too. Returns the entry's id (never 0)
 *   notif_post_answer(s, type, kind, source, title, text, now_ns)
 *                                     notif_post (no key) for the answer to the user's own action in
 *                                     Settings (launcher.c: a Notifications setting not saved, the save
 *                                     of turning pop-ups off included): it pops up even with Allow
 *                                     Pop-Up Notifications off, so the answer is seen. The only post
 *                                     that does; every other one obeys the switch
 *   notif_mark(s, id, mark)            the icon of the entry just posted, when it is not its type's (enum notif_mark; every
 *                                     post sets NOTIF_M_TYPE again, an update in place too): a failure's warning, or the
 *                                     picture of a title that the library may not have yet
 *   notif_turn(s, now_ns)              the pop-up's end (its entry seen) and the next one from the
 *                                     queue; true when what pops up changed
 *   notif_turn_drawn(s, now_ns, drawn) notif_turn over a running title (launcher/notif_live.h nb_title_store_turn):
 *                                     the pop-up's end marks it seen only if drawn is its id (the HUD thread's
 *                                     hud_live_nb_drawn, the id it last drew with alpha > 0); one the thread never
 *                                     drew (no picture for the box: a mode taller than notif_draw8.h's bound) ends
 *                                     unseen, kept (seen means popped up where it could be seen)
 *   notif_shown(s)                     the text popped up now, NULL none (stable until the next
 *                                     notif_post or notif_turn)
 *   notif_busy(s)                      a pop-up up now or waiting
 *   notif_shown_entry(s)               the entry popped up now, NULL none (the banner's source, title)
 *   notif_count(s), notif_at(s, i)      the entries kept, i 0 the newest (the list's order)
 *   notif_type_name(type)              the type's name (the launcher's posters' title line)
 *   notif_settings(s, popups, preview, display_ms)
 *                                     the user's Settings > Notifications (launcher/notif_set.h):
 *                                     Allow Pop-Up Notifications (false: a post is kept, unseen,
 *                                     and pops up never; the one up now and the queue end at once,
 *                                     none marked seen), Show Preview (s->preview, read by the
 *                                     banner, notif_draw.h nb_layout_system) and Display Time (from
 *                                     the next pop-up)
 *   notif_quiet(s, types)              the types that pop up never now (a bit per enum notif_type; 0 none): over a
 *                                     running title, each type the user set "Not during games" (the console's per-type
 *                                     "turn off automatically while you're playing games"), every type when the banner
 *                                     cannot be drawn over this title (launcher/notif_set.h nset_title_quiet). A post of
 *                                     a quiet type is kept, unseen, and pops up never (the list's, step 5), as with
 *                                     Allow Pop-Up off; the one up now of a quiet type ends at once and the waiting ones
 *                                     of a quiet type leave the queue, none marked seen (seen means popped up for its
 *                                     whole time where it could be seen). Lifting it (0, the title ended) pops none of
 *                                     them up later: they stay in the list, unseen (Ariel's: no source says the console
 *                                     shows them after the game). notif_post_answer obeys it too
 *   notif_dnd(s, on)                   Do Not Disturb (the list's head, step 5; the console's control center,
 *                                     Notifications: "mutes all notifications", pop-ups do not appear "until you log
 *                                     out of or restart your PS5 console, or until you turn off Do Not Disturb"): on,
 *                                     a post is kept, unseen, and pops up never, on the system's screens and over a
 *                                     title; the one up now and the queue end at once, none marked seen. Off pops none
 *                                     of them up later (as notif_quiet's lifting). In memory only: a restart (a new
 *                                     store, notif_init) starts with it off (Ariel has no log-out). notif_post_answer
 *                                     pops up through it, as through Allow Pop-Up off (Ariel's: the answer to the
 *                                     user's own action in Settings)
 *   notif_find(s, id)                  the entry kept with that id, NULL none
 *   notif_open(s, id)                  the list's "opened by selecting it": the entry marked seen; false none
 *   notif_delete(s, id)                the list's Square: the entry removed, from the queue too; the one popped up now
 *                                     ends at once; false none
 *   notif_clear(s)                     the list's Delete All Notifications: every entry removed, the pop-up and the
 *                                     queue ended (Do Not Disturb kept)
 *   notif_unseen(s)                    the entries kept that are not seen
 *
 * One store per launcher, its loop the only caller (no lock). A text is cut to NOTIF_TEXT_MAX - 1
 * bytes, a title to NOTIF_TITLE_MAX - 1, a source to NOTIF_SOURCE_MAX - 1. now_ns is ariel_now_ns()'s clock (monotonic).
 *
 * Controls of shell/notify_test only (s->ctl): NOTIF_CTL_REPLACE (the toast before: a post while
 * one is up replaces it, nothing queued), NOTIF_CTL_NO_KEY (keys ignored: every post a new entry),
 * NOTIF_CTL_DROP_NEW (past the bound the new post is dropped, not the oldest), NOTIF_CTL_NO_SEEN (an
 * entry never marked seen), NOTIF_CTL_DROP_BY_ID (past the bound the lowest id goes, not the oldest
 * time: a seen keyed entry posted again keeps its low id), NOTIF_CTL_KEEP_QUEUED (an entry dropped
 * past the bound left in the queue), NOTIF_CTL_KEEP_LINES (an update in place keeps the entry's
 * old source and title), NOTIF_CTL_POPUP_ALWAYS (Allow Pop-Up Notifications ignored: every post
 * pops up), NOTIF_CTL_TIME_FIXED (Display Time ignored: NOTIF_DISPLAY_MS for every pop-up),
 * NOTIF_CTL_ANSWER_OBEYS (notif_post_answer obeys Allow Pop-Up Notifications as every post does), NOTIF_CTL_QUIET_BLIND
 * (notif_quiet ignored: every type pops up over a title), NOTIF_CTL_QUIET_KEEPS (notif_quiet leaves the one up now and
 * the queue as they are: a quiet type's pop-up runs out over the title and is marked seen, step 2's gap); of
 * shell/notif_live_test: NOTIF_CTL_SEEN_UNDRAWN (notif_turn_drawn's drawn ignored: a pop-up the HUD thread never drew
 * is marked seen at its end); of shell/notif_list_test: NOTIF_CTL_DND_BLIND (Do Not Disturb ignored: every post pops
 * up), NOTIF_CTL_DELETE_UP (notif_delete and notif_clear leave the pop-up up now and the queue as they are: a deleted
 * notification still pops up).
 */
#ifndef ARIEL_LAUNCHER_NOTIFY_H
#define ARIEL_LAUNCHER_NOTIFY_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NOTIF_MAX        64u     /* entries kept (Ariel's bound) */
#define NOTIF_TEXT_MAX   200u    /* bytes with the NUL (the old toast's TOAST_MAX) */
/* Display Time's default (Settings > Notifications; the author 2026-12-22, Ariel's: no source gives the console's).
 * The one number: launcher/notif_draw.h's NB_DISPLAY_MS_DEFAULT is this; the choices 2.4, 4, 8 and 12 s are the
 * Display Time row's (launcher/notif_set.h nset_defs). */
#define NOTIF_DISPLAY_MS 4000u
#define NOTIF_TITLE_MAX  64u     /* the title line, bytes with the NUL (Ariel's) */
#define NOTIF_SOURCE_MAX 16u     /* "" the system, else a title id (PPSA01234: 9 characters) */

/* The notification's type (the console's per-type settings, Settings > Notifications: Downloads and
 * Copies is the console's name; Storage, Reports and Settings are Ariel's for its own system events;
 * Title, a title's request, step 3; Trophies, the next version) */
enum notif_type { NOTIF_T_SYSTEM, NOTIF_T_COPIES, NOTIF_T_STORAGE, NOTIF_T_REPORTS, NOTIF_T_SETTINGS, NOTIF_T_TITLE,
                 NOTIF_T_TROPHIES, NOTIF_T_COUNT };
enum notif_kind { NOTIF_INFO, NOTIF_RESULT, NOTIF_ERROR, NOTIF_PROGRESS };
/* The icon (notif_draw.h nb_layout). TYPE: the type's, or the source title's picture. WARN: the warning triangle. ICON: the source
 * title's picture once the library has it, the type's icon until then (an installed package's game), never the empty square.
 * LEAD: the type's, and the title line is what happened (a drive's packages) with the text what to do about it: the list, whose rows show the text,
 * has both in it, the title line first (notif_list.h nl_row_of) */
enum notif_mark { NOTIF_M_TYPE, NOTIF_M_WARN, NOTIF_M_ICON, NOTIF_M_LEAD };

enum { NOTIF_CTL_REPLACE = 1u << 0, NOTIF_CTL_NO_KEY = 1u << 1, NOTIF_CTL_DROP_NEW = 1u << 2, NOTIF_CTL_NO_SEEN = 1u << 3,
       NOTIF_CTL_DROP_BY_ID = 1u << 4, NOTIF_CTL_KEEP_QUEUED = 1u << 5, NOTIF_CTL_KEEP_LINES = 1u << 6,
       NOTIF_CTL_POPUP_ALWAYS = 1u << 7, NOTIF_CTL_TIME_FIXED = 1u << 8,
       NOTIF_CTL_ANSWER_OBEYS = 1u << 9, NOTIF_CTL_QUIET_BLIND = 1u << 10, NOTIF_CTL_QUIET_KEEPS = 1u << 11,
       NOTIF_CTL_SEEN_UNDRAWN = 1u << 12, NOTIF_CTL_DND_BLIND = 1u << 13, NOTIF_CTL_DELETE_UP = 1u << 14 };
#define NOTIF_QUIET_ALL ((1u << NOTIF_T_COUNT) - 1u)   /* notif_quiet: every type */

/* The type's name: Downloads and Copies is the console's, the others Ariel's (Trophies the console's type) */
static inline const char *notif_type_name(unsigned type)
{
	static const char *const name[NOTIF_T_COUNT] = { "System", "Downloads and Copies", "Storage", "Reports", "Settings",
	                                                 "Title", "Trophies" };
	return type < NOTIF_T_COUNT ? name[type] : "System";
}

struct notif {
	uint32_t id;            /* 0: a free slot */
	uint32_t key;           /* 0: none */
	uint8_t type, kind;     /* enum notif_type, enum notif_kind */
	uint8_t mark;           /* enum notif_mark */
	bool seen;              /* popped up for its whole time */
	uint64_t time_ns;       /* its post, or its last update */
	char source[NOTIF_SOURCE_MAX];   /* "" the system, else the title id that posted it */
	char title[NOTIF_TITLE_MAX];     /* the first line, may be empty */
	char text[NOTIF_TEXT_MAX];
};

struct notif_store {
	struct notif e[NOTIF_MAX];        /* the slots; an entry keeps its slot while it is kept */
	uint32_t next_id;
	uint32_t q[NOTIF_MAX];           /* the ids waiting to pop up, oldest first */
	unsigned qn;
	uint32_t cur;                   /* the id popped up now, 0 none */
	uint64_t until;                 /* its end */
	uint64_t display_ns;
	bool no_popups;                 /* Allow Pop-Up Notifications off (0, the default: on) */
	bool no_preview;                /* Show Preview off (0, the default: on): the banner hides the message */
	uint32_t quiet;                 /* the types that pop up never now (notif_quiet; 0, the default: none) */
	bool dnd;                       /* Do Not Disturb (notif_dnd; false, the default and after a restart: off) */
	unsigned ctl;
};

static inline void notif_init(struct notif_store *s, unsigned display_ms)
{
	memset(s, 0, sizeof *s);
	s->next_id = 1;
	s->display_ns = (uint64_t)display_ms * 1000000ull;
}

/* Settings > Notifications' three rows the store and the banner use (launcher/notif_set.h nset_apply) */
static inline void notif_settings(struct notif_store *s, bool popups, bool preview, unsigned display_ms)
{
	s->no_popups = !popups;
	s->no_preview = !preview;
	s->display_ns = (uint64_t)((s->ctl & NOTIF_CTL_TIME_FIXED) ? NOTIF_DISPLAY_MS : display_ms) * 1000000ull;
	if (s->no_popups && !(s->ctl & NOTIF_CTL_POPUP_ALWAYS)) {
		s->qn = 0;              /* none pops up: the one up now and the waiting ones end, still unseen */
		s->cur = 0;
	}
}

static inline bool notif_quiet_type_(const struct notif_store *s, unsigned type)
{
	return type < 32u && (s->quiet >> type & 1u) && !(s->ctl & NOTIF_CTL_QUIET_BLIND);
}

static inline struct notif *notif_find_(struct notif_store *s, uint32_t id)
{
	if (!id)
		return NULL;
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		if (s->e[i].id == id)
			return &s->e[i];
	return NULL;
}

static inline void notif_unqueue_(struct notif_store *s, uint32_t id)
{
	unsigned k = 0;
	for (unsigned i = 0; i < s->qn; i++)
		if (s->q[i] != id)
			s->q[k++] = s->q[i];
	s->qn = k;
}

static inline bool notif_queued_(const struct notif_store *s, uint32_t id)
{
	for (unsigned i = 0; i < s->qn; i++)
		if (s->q[i] == id)
			return true;
	return false;
}

static inline void notif_pop_(struct notif_store *s, uint32_t id, uint64_t now_ns)
{
	s->cur = id;
	s->until = now_ns + s->display_ns;
}

/* The types that pop up never now (see the header); the one up now and the waiting ones of those types end, unseen. */
static inline void notif_quiet(struct notif_store *s, uint32_t types)
{
	s->quiet = types;
	if (!types || (s->ctl & (NOTIF_CTL_QUIET_BLIND | NOTIF_CTL_QUIET_KEEPS)))
		return;
	const struct notif *n = notif_find_(s, s->cur);
	if (n && notif_quiet_type_(s, n->type))
		s->cur = 0;                     /* ends now, unseen; the next pops up at the next notif_turn */
	unsigned k = 0;
	for (unsigned i = 0; i < s->qn; i++) {
		const struct notif *e = notif_find_(s, s->q[i]);
		if (!e || !notif_quiet_type_(s, e->type))
			s->q[k++] = s->q[i];
	}
	s->qn = k;
}

static inline uint32_t notif_post_(struct notif_store *s, unsigned type, unsigned kind, uint32_t key, const char *source,
                                  const char *title, const char *text, uint64_t now_ns, bool answer)
{
	struct notif *n = NULL;
	if (key && !(s->ctl & NOTIF_CTL_NO_KEY))
		for (unsigned i = 0; i < NOTIF_MAX && !n; i++)
			if (s->e[i].id && s->e[i].key == key)
				n = &s->e[i];
	const bool update = n != NULL;
	if (!n) {
		for (unsigned i = 0; i < NOTIF_MAX && !n; i++)
			if (!s->e[i].id)
				n = &s->e[i];
		if (!n) {                               /* full: the oldest not up now goes */
			if (s->ctl & NOTIF_CTL_DROP_NEW)
				return 0;
			for (unsigned i = 0; i < NOTIF_MAX; i++) {
				const struct notif *e = &s->e[i];
				if (e->id == s->cur)
					continue;
				if (!n || ((s->ctl & NOTIF_CTL_DROP_BY_ID) ? e->id < n->id
				           : e->time_ns < n->time_ns || (e->time_ns == n->time_ns && e->id < n->id)))
					n = &s->e[i];
			}
			if (!(s->ctl & NOTIF_CTL_KEEP_QUEUED))
				notif_unqueue_(s, n->id);
		}
		memset(n, 0, sizeof *n);
		n->id = s->next_id++;
		if (!s->next_id)
			s->next_id = 1;
		n->key = key;
	}
	n->type = (uint8_t)type;
	n->kind = (uint8_t)kind;
	n->mark = NOTIF_M_TYPE;
	n->seen = false;
	n->time_ns = now_ns;
	if (!update || !(s->ctl & NOTIF_CTL_KEEP_LINES)) {
		snprintf(n->source, sizeof n->source, "%s", source ? source : "");
		snprintf(n->title, sizeof n->title, "%s", title ? title : "");
	}
	snprintf(n->text, sizeof n->text, "%s", text ? text : "");
	if (s->ctl & NOTIF_CTL_REPLACE) {
		s->qn = 0;
		notif_pop_(s, n->id, now_ns);
		return n->id;
	}
	const bool answer_pops = answer && !(s->ctl & NOTIF_CTL_ANSWER_OBEYS);
	if (s->no_popups && !answer_pops && !(s->ctl & NOTIF_CTL_POPUP_ALWAYS))
		return n->id;                           /* kept (the list's), never popped up */
	if (s->dnd && !answer_pops && !(s->ctl & NOTIF_CTL_DND_BLIND)) {   /* Do Not Disturb: kept, unseen, never popped up */
		if (update && n->id == s->cur)
			s->cur = 0;
		notif_unqueue_(s, n->id);
		return n->id;
	}
	if (notif_quiet_type_(s, type)) {               /* a quiet type over a title: kept, unseen, never popped up */
		if (update && n->id == s->cur && !(s->ctl & NOTIF_CTL_QUIET_KEEPS))
			s->cur = 0;
		if (!(s->ctl & NOTIF_CTL_QUIET_KEEPS))
			notif_unqueue_(s, n->id);
		return n->id;
	}
	if (update && n->id == s->cur)
		notif_pop_(s, n->id, now_ns);            /* redrawn in place, its time again */
	else if (!notif_queued_(s, n->id) && s->qn < NOTIF_MAX)
		s->q[s->qn++] = n->id;
	if (!s->cur && s->qn) {
		const uint32_t id = s->q[0];
		notif_unqueue_(s, id);
		notif_pop_(s, id, now_ns);
	}
	return n->id;
}

static inline uint32_t notif_post(struct notif_store *s, unsigned type, unsigned kind, uint32_t key, const char *source,
                                 const char *title, const char *text, uint64_t now_ns)
{
	return notif_post_(s, type, kind, key, source, title, text, now_ns, false);
}

static inline void notif_mark(struct notif_store *s, uint32_t id, unsigned mark)
{
	struct notif *const n = notif_find_(s, id);
	if (n)
		n->mark = (uint8_t)mark;
}

/* the answer to the user's own action in Settings: pops up whatever Allow Pop-Up Notifications says (see above) */
static inline uint32_t notif_post_answer(struct notif_store *s, unsigned type, unsigned kind, const char *source,
                                        const char *title, const char *text, uint64_t now_ns)
{
	return notif_post_(s, type, kind, 0, source, title, text, now_ns, true);
}

/* Do Not Disturb (see the header): on, the one up now and the waiting ones end, unseen */
static inline void notif_dnd(struct notif_store *s, bool on)
{
	s->dnd = on;
	if (on && !(s->ctl & NOTIF_CTL_DND_BLIND)) {
		s->cur = 0;
		s->qn = 0;
	}
}

static inline const struct notif *notif_find(const struct notif_store *s, uint32_t id)
{
	return notif_find_((struct notif_store *)s, id);
}

/* The list's actions (see the header) */
static inline bool notif_open(struct notif_store *s, uint32_t id)
{
	struct notif *n = notif_find_(s, id);
	if (n)
		n->seen = true;
	return n != NULL;
}
static inline bool notif_delete(struct notif_store *s, uint32_t id)
{
	struct notif *n = notif_find_(s, id);
	if (!n)
		return false;
	if (!(s->ctl & NOTIF_CTL_DELETE_UP)) {
		if (s->cur == id)
			s->cur = 0;             /* its pop-up ends now; the next pops up at the next notif_turn */
		notif_unqueue_(s, id);
	}
	memset(n, 0, sizeof *n);
	return true;
}
static inline void notif_clear(struct notif_store *s)
{
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		memset(&s->e[i], 0, sizeof s->e[i]);
	if (!(s->ctl & NOTIF_CTL_DELETE_UP)) {
		s->cur = 0;
		s->qn = 0;
	}
}
static inline unsigned notif_unseen(const struct notif_store *s)
{
	unsigned k = 0;
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		k += s->e[i].id && !s->e[i].seen;
	return k;
}

static inline bool notif_turn_(struct notif_store *s, uint64_t now_ns, bool over, uint32_t drawn)
{
	bool changed = false;
	if (s->cur && now_ns >= s->until) {
		struct notif *n = notif_find_(s, s->cur);
		if (n && !(s->ctl & NOTIF_CTL_NO_SEEN) && (!over || drawn == n->id || (s->ctl & NOTIF_CTL_SEEN_UNDRAWN)))
			n->seen = true;
		s->cur = 0;
		changed = true;
	}
	if (!s->cur && s->qn) {
		const uint32_t id = s->q[0];
		notif_unqueue_(s, id);
		notif_pop_(s, id, now_ns);
		changed = true;
	}
	return changed;
}
static inline bool notif_turn(struct notif_store *s, uint64_t now_ns)
{
	return notif_turn_(s, now_ns, false, 0);
}
/* over a running title: seen at its end only if drawn (the id the HUD thread last drew) is its id */
static inline bool notif_turn_drawn(struct notif_store *s, uint64_t now_ns, uint32_t drawn)
{
	return notif_turn_(s, now_ns, true, drawn);
}

static inline const char *notif_shown(struct notif_store *s)
{
	const struct notif *n = notif_find_(s, s->cur);
	return n ? n->text : NULL;
}

static inline const struct notif *notif_shown_entry(struct notif_store *s)
{
	return notif_find_(s, s->cur);
}

static inline bool notif_busy(const struct notif_store *s)
{
	return s->cur || s->qn;
}

static inline unsigned notif_count(const struct notif_store *s)
{
	unsigned k = 0;
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		k += s->e[i].id != 0;
	return k;
}

/* the i-th entry kept, 0 the newest (by its post or last update; ties by id), NULL past them */
static inline const struct notif *notif_at(const struct notif_store *s, unsigned i)
{
	const struct notif *pick = NULL;
	uint64_t below_t = UINT64_MAX;
	uint32_t below_id = UINT32_MAX;
	for (unsigned r = 0; r <= i; r++) {
		pick = NULL;
		for (unsigned k = 0; k < NOTIF_MAX; k++) {
			const struct notif *n = &s->e[k];
			if (!n->id)
				continue;
			const bool under = n->time_ns < below_t || (n->time_ns == below_t && n->id < below_id);
			if (under && (!pick || n->time_ns > pick->time_ns || (n->time_ns == pick->time_ns && n->id > pick->id)))
				pick = n;
		}
		if (!pick)
			return NULL;
		below_t = pick->time_ns;
		below_id = pick->id;
	}
	return pick;
}

#endif
