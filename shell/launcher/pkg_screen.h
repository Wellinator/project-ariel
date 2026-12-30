/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Debug Settings > Game > Package Installer, and Settings > Storage > Installation Location: the words and
 * the rules (sdk/CONTRACT-package-installer.md; the author approved the screens on 2026-12-29, docs/DECISIONS.md). The state is the
 * package track's, only read here: launcher/pkg_list.h (struct pkg_view), pkg_queue.h (struct pkg_queue), pkg_place.h (struct
 * pkg_loc_view). No drawing, no file, no allocation. Checked by shell/pkg_screen_test.
 *
 *   entries   the left list (pks_entries): each source, then "Queue" while it has a job. The one shown is `key`. An entry that goes
 *             leaves the list's own source shown, and the focus on the left list
 *   rows      pks_row, one at a time: the packages of the source shown, or the queue's jobs. The focus is a file, not a number
 *   confirm   pks_ok_of says what it does on a row, by pkg_queue_refusal, the queue's own rule: what the queue would refuse is not offered
 *   question  in the rows' place, the safe answer focused. It keeps a copy of the row it is about (a row found again by its name can be
 *             another file), its state and, for an install, the location: any of them another, it closes (pks_stands)
 *   turn      pks_turn, once a turn of the loop, after the list's, the queue's and the location's. pks_nav calls it too, so an input is
 *             always for what is there now
 *   settle    what confirm would do changed by itself under the focus: for PKS_SETTLE_NS a confirm does nothing
 *   acts      navigation only changes struct pks_ui (a copy of it is safe). PKS_EV_ACT: the owner does `act` on act_row, that
 *             copy, of source act_k, and hands the answer to pks_answer. The source to read is asked for by pks_show, every turn
 *
 * Text comes from packages: what the font has no glyph for (beyond Latin-1), and bytes that are not UTF-8, never reach a text (pks_text).
 */
#ifndef ARIEL_LAUNCHER_PKG_SCREEN_H
#define ARIEL_LAUNCHER_PKG_SCREEN_H

#include <stdarg.h>
#include "notify.h"
#include "pkg_place.h"

#define PKS_SETTLE_NS   500000000ull    /* update_screen.h UPP_SETTLE_NS: a choice, no measurement */
#define PKS_VIEW        6u              /* rows in full; the seventh fades */
#define PKS_ABOVE       4u              /* rows over the focused one before the list moves */
#define PKL_VIEW        8u              /* the same two for the location's choices, whose rows are lower */
#define PKL_ABOVE       6u

#define PKS_DEBUG       "Debug Settings"
#define PKS_GAME        "Game"
#define PKS_GAME_NOTE   "Installs games from package files."
#define PKS_LABEL       "Package Installer"
#define PKS_NOTE        "Installs games from .pkg and .exfat files on a USB drive or in the console's /data/pkg."
#define PKS_PATH        "Debug Settings\xc2\xa0> Game\xc2\xa0> Package Installer"      /* no line ends before a '>' */
#define PKS_PATH_BAR    "Settings\xc2\xa0> " PKS_PATH  /* from the bar: a banner is read on any page */
#define PKS_LOCATION    "Installation Location"
#define PKS_DELETE_FILE "Delete Package File"
#define PKS_GONE        "The drive for installations"   /* a location that is not there and has no place of its own */
#define PKS_PS4         "Ariel cannot run PS4 games yet."
#define PKS_GOES        "It goes on if you leave this page, and pauses while you play."
#define PKS_LOOKING     "Looking at the drives."
#define PKS_PAUSED      "Paused while a game is open"
#define PKS_NEXT        "A change counts for the next installations."
#define PKS_DOT         " \xc2\xb7 "

/* The tests' controls (shell/pkg_screen_test), 0 in the launcher: each a rule left out */
enum {
	PKS_CTL_QUEUE_STAYS = 1u << 0,  /* the Queue's entry with no job in it */
	PKS_CTL_COUNT      = 1u << 1,   /* a source's count drawn while it is not known */
	PKS_CTL_ENTRY      = 1u << 2,   /* the entry shown kept after its drive went */
	PKS_CTL_HEAD       = 1u << 3,   /* the heading without its status */
	PKS_CTL_LATIN      = 1u << 4,   /* a name the font cannot draw shown */
	PKS_CTL_LOOSE      = 1u << 5,   /* a character's length taken from its first byte alone */
	PKS_CTL_INDEX      = 1u << 6,   /* the focus stays on its number when the rows move */
	PKS_CTL_TOP        = 1u << 7,   /* the list's position not limited to its last rows */
	PKS_CTL_SHARE      = 1u << 8,   /* no bar */
	PKS_CTL_LOCK       = 1u << 9,   /* no padlock */
	PKS_CTL_LAST       = 1u << 10,  /* how the last job failed not said */
	PKS_CTL_WHERE      = 1u << 11,  /* a location named in a sentence as in a list */
	PKS_CTL_AHEAD      = 1u << 12,  /* the free space without what the queue takes */
	PKS_CTL_FITS       = 1u << 13,  /* a row that the queue refuses offered all the same */
	PKS_CTL_NO_ASK     = 1u << 14,  /* the first install starts at once */
	PKS_CTL_PS4        = 1u << 15,  /* a PS4 game asked as any other */
	PKS_CTL_ASK_ALL    = 1u << 16,  /* the question with a job in the queue too */
	PKS_CTL_CHANGE     = 1u << 17,  /* nothing offered when the location is not there */
	PKS_CTL_RETRY      = 1u << 18,  /* Try Again on a damaged package */
	PKS_CTL_FINISH     = 1u << 19,  /* a job that finishes can be cancelled */
	PKS_CTL_YES        = 1u << 20,  /* a question opens on its act */
	PKS_CTL_STANDS     = 1u << 21,  /* a question stays, whatever became of its file */
	PKS_CTL_DELETE     = 1u << 22,  /* a file that cannot be deleted now: asked all the same */
	PKS_CTL_TITLE      = 1u << 23,  /* the delete question names the game, not the file */
	PKS_CTL_NO_WAIT    = 1u << 24,  /* a confirm right after its row changed */
	PKS_CTL_LOC_OFF    = 1u << 25,  /* a location that cannot be written can be chosen */
	PKS_CTL_LOC_EARLY  = 1u << 26,  /* said to be missing while the drives are looked at */
	PKS_CTL_LOC_NAME   = 1u << 27,  /* the owner's name for the one that is not there */
	PKS_CTL_LOC_NOW    = 1u << 28,  /* the current location not marked */
	PKS_CTL_MAYBE      = 1u << 29,  /* an end that is not known said to be a failure */
	PKS_CTL_PLURAL     = 1u << 30,  /* "1 packages" */
};
enum {
	PKS_CTL2_NAME      = 1u << 0,   /* a question's file known by its name alone */
	PKS_CTL2_MORE      = 1u << 1,   /* a count that stopped at PKG_ROWS said to be exact */
	PKS_CTL2_WIN       = 1u << 2,   /* an end whose drive was not closed told as a good one */
	PKS_CTL2_STAYS     = 1u << 3,   /* the delete question says that an installed game stays when none was installed */
	PKS_CTL2_NEXT      = 1u << 4,   /* the location's page does not say what a change does to the queue */
	PKS_CTL2_ROOM      = 1u << 5,   /* nothing offered for a package that the location has no room for */
	PKS_CTL2_SELF      = 1u << 6,   /* the install question's free space without the package it asks about */
	PKS_CTL2_BUSY      = 1u << 7,   /* what "Busy" waits for not said */
	PKS_CTL2_UNREAD    = 1u << 8,   /* a list that has rows said to be not read */
	PKS_CTL2_SAME      = 1u << 9,   /* the panel says "Not read yet" of what could not be read, and repeats that there is no package */
	PKS_CTL2_UNDO      = 1u << 10,  /* "This cannot be undone." as dim as the rest */
	PKS_CTL2_LAST      = 1u << 11,  /* the location and the figures of a failure for want of room not said */
	PKS_CTL2_LOC_READ  = 1u << 12,  /* a setting that could not be read said to be a drive that is not there */
	PKS_CTL2_BOTH      = 1u << 13,  /* a drive with games and packages: its games not said */
	PKS_CTL2_WARN      = 1u << 14,  /* a failure's notification without its mark */
	PKS_CTL2_MID       = 1u << 16,  /* a deletion's end with a file's long name in the way of what happened */
	PKS_CTL2_HELD      = 1u << 17,  /* with a game open, said to be reading */
	PKS_CTL2_CHANGED   = 1u << 18,  /* an install whose file was removed or changed told as a read or write error */
};
static unsigned pks_ctl, pks_ctl2;

/* The owner's, once a turn: a title is open, on the screen or behind Home, and nothing is read until it ends (pkg_wire.h). What would be said to be
 * going on is then said to be paused */
static bool pks_title;
static inline bool pks_held(void) { return pks_title && !(pks_ctl2 & PKS_CTL2_HELD); }
static inline const char *pks_looking(void) { return pks_held() ? PKS_PAUSED "." : PKS_LOOKING; }

/* What the page reads: the launcher's own, as they are after their turns */
struct pks_in {
	const struct pkg_view *v;
	const struct pkg_queue *q;
	const struct slow_io *io;
	const struct copy_run *run;     /* the shared run: a file is not deleted while it goes */
	const struct pkg_loc_view *loc;
};

/* ---- text ---- */

/* printf into out, cut at a character's start */
__attribute__((format(printf, 3, 4))) static inline void pks_put(char *out, size_t n, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	const int l = vsnprintf(out, n, fmt, a);
	va_end(a);
	if (l < 0)
		out[0] = 0;
	if (l < 0 || (size_t)l < n)
		return;
	size_t k = n - 1;                       /* the last character's start: gone when it is not whole */
	while (k && ((unsigned char)out[k - 1] & 0xc0) == 0x80)
		k--;
	if (k && (unsigned char)out[k - 1] >= 0xc0) {
		const unsigned char c = (unsigned char)out[k - 1];
		if (k - 1 + (c >= 0xf0 ? 4u : c >= 0xe0 ? 3u : 2u) > n - 1)
			out[k - 1] = 0;
	}
}

#define PKS_BAD 0xffffffffu
/* One character of [*p, end), which is not empty: *p goes on by one byte at least and never past end. PKS_BAD: not UTF-8 (RFC 3629) */
static inline uint32_t pks_next(const unsigned char **p, const unsigned char *end)
{
	const unsigned char c = *(*p)++;
	const unsigned more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 4;
	uint32_t cp = more == 0 ? c : more == 1 ? c & 0x1fu : more == 2 ? c & 0x0fu : c & 0x07u;
	if (more == 4)
		return PKS_BAD;
	for (unsigned i = 0; i < more; i++) {
		if (*p == end || ((**p & 0xc0) != 0x80 && !(pks_ctl & PKS_CTL_LOOSE)))
			return PKS_BAD;
		cp = cp << 6 | (*(*p)++ & 0x3fu);
	}
	if ((more == 2 && cp < 0x800) || (more == 3 && cp < 0x10000) || (cp >= 0xd800 && cp < 0xe000) || cp > 0x10ffff)
		return PKS_BAD;
	return cp;
}
/* s (size bytes at most) as the font can draw it: '?' in the place of what it cannot. true: it could draw all of it, and there is something
 * to see */
static inline bool pks_text(const char *s, size_t size, char *out, size_t n)
{
	const unsigned char *p = (const unsigned char *)s, *const end = p + strnlen(s, size);
	bool all = true, ink = false;
	size_t k = 0;
	while (p < end) {
		uint32_t cp = pks_next(&p, end);
		if (!((cp >= 0x20 && cp < 0x7f) || (cp >= 0xa0 && cp <= 0xff)))
			cp = '?', all = false;
		ink |= cp != ' ' && cp != 0xa0;
		if (k + (cp < 0x80 ? 1 : 2) >= n)
			break;
		if (cp >= 0x80)
			out[k++] = (char)(0xc0 | cp >> 6), cp = 0x80 | (cp & 0x3f);
		out[k++] = (char)cp;
	}
	out[k] = 0;
	return all && ink;
}
/* a package's name: its file's when the font cannot draw it, or when it has none */
static inline void pks_name(const char name[PARAM_STR], const char file[PKG_FILE], char *out, size_t n)
{
	if (!pks_text(name, PARAM_STR, out, n) && !(pks_ctl & PKS_CTL_LATIN && name[0]))
		pks_text(file, PKG_FILE, out, n);
}

static inline const char *pks_file(const char file[PKG_FILE], char *out, size_t n)
{
	pks_text(file, PKG_FILE, out, n);
	return out;
}

/* "1.6 MB", "6.9 GB", "104 GB" */
static inline void pks_size(unsigned long long b, char *out, size_t n)
{
	if (b >= 999950000ull)
		set_gb_short(b, out, n);
	else if (b >= 100000)
		pks_put(out, n, "%.1f MB", (double)b / 1e6);
	else
		pks_put(out, n, "%.1f KB", (double)b / 1e3);
}
/* "2.3 of 6.9 GB", "512.0 MB of 6.9 GB" */
static inline void pks_of(unsigned long long done, unsigned long long total, char *out, size_t n)
{
	char a[32], b[32];
	pks_size(done < total ? done : total, a, sizeof a);
	pks_size(total, b, sizeof b);
	const size_t l = strlen(a), m = strlen(b);
	if (!done)
		pks_put(a, sizeof a, "0");
	else if (l > 3 && m > 3 && !strcmp(a + l - 3, b + m - 3))
		a[l - 3] = 0;
	pks_put(out, n, "%s of %s", a, b);
}
/* done of total in parts of `whole`, rounded down */
static inline unsigned pks_share(unsigned long long done, unsigned long long total, unsigned whole)
{
	while (total > UINT64_MAX / 1000)
		total >>= 1, done >>= 1;
	return !total ? 0 : done >= total ? whole : (unsigned)(done * whole / total);
}
/* more: the count stopped there, it is no exact number */
static inline void pks_packages(unsigned n, bool more, char *out, size_t size)
{
	pks_put(out, size, "%s%u package%s", more && !(pks_ctl2 & PKS_CTL2_MORE) ? "More than " : "", n, n == 1 && !(pks_ctl & PKS_CTL_PLURAL) ? "" : "s");
}
static inline void pks_place_word(unsigned place, char *out, size_t n)
{
	const unsigned d = place % 100 >= 11 && place % 100 <= 13 ? 0 : place % 10;
	if (place <= 1)
		pks_put(out, n, "Next");
	else
		pks_put(out, n, "%u%s", place, d == 1 ? "st" : d == 2 ? "nd" : d == 3 ? "rd" : "th");
}

/* A storage by its target ("console", "ext1", "usb<N>"; else the location that is not there): its name alone, as in a list */
static inline bool pks_target_usb(const char *t) { return !strncmp(t, "usb", 3) && t[3] >= '0' && t[3] <= '7' && !t[4]; }
static inline const char *pks_label(const char *target, char *out, size_t n)
{
	if (pks_target_usb(target))
		pks_put(out, n, "USB drive %d", target[3] - '0' + 1);
	else
		pks_put(out, n, "%s", !strcmp(target, "console") ? "Console storage" : !strcmp(target, "ext1") ? SET_SSD_NAME : PKS_GONE);
	return out;
}
/* and in a sentence; first: it begins it */
static inline const char *pks_where(const char *target, bool first, char *out, size_t n)
{
	pks_label(target, out, n);
	if (pks_ctl & PKS_CTL_WHERE)
		return out;
	if (!strcmp(target, "ext1"))
		pks_put(out, n, "The internal SSD");
	if (!first && !pks_target_usb(target))
		out[0] = (char)(out[0] | 0x20);
	return out;
}
/* the same from a storage's name, where its target is not kept */
static inline const char *pks_named(const char *name, char *out, size_t n)
{
	if (!strcmp(name, "Console storage"))
		return pks_where("console", false, out, n);
	if (!strcmp(name, SET_SSD_NAME))
		return pks_where("ext1", false, out, n);
	pks_put(out, n, "%s", name);
	return out;
}
static inline const char *pks_source_target(int k, char out[8])
{
	if (k == PKG_CONSOLE)
		pks_put(out, 8, "console");
	else
		pks_put(out, 8, "usb%d", k & 7);
	return out;
}
static inline const char *pks_source(int k, bool first, char *out, size_t n)
{
	char t[8];
	return pks_where(pks_source_target(k, t), first, out, n);
}

/* ---- the panel: its picture, head, facts under it, bar, paragraphs, and the foot's facts ---- */

#define PKS_BAR_NONE  -1
#define PKS_BAR_MOVES -2                /* a segment that moves: no figure exists */
#define PKS_PARAS     4
struct pks_panel {
	bool pic, locked;               /* a picture: icon's, or the box when it is -1; its padlock */
	bool file;                      /* head is a file's name: where it is cut, its end stays */
	int icon;                       /* pkg_list_icon's number */
	char head[PKG_FILE], facts[160];
	int bar;                        /* PKS_BAR_*, or 0 to 1000 */
	char by[64], pc[8];             /* under the bar: left, right */
	unsigned npar, nfact;
	struct { char text[PKG_FILE + 200]; bool ink; } par[PKS_PARAS];
	char fact[3][2][48];
};
static inline void pks_panel_new(struct pks_panel *p)
{
	memset(p, 0, sizeof *p);
	p->bar = PKS_BAR_NONE;
	p->icon = -1;
}
static inline void pks_par(struct pks_panel *p, bool ink, const char *text)
{
	if (p->npar >= PKS_PARAS || !text[0])
		return;
	pks_put(p->par[p->npar].text, sizeof p->par[0].text, "%s", text);
	p->par[p->npar++].ink = ink;
}
static inline void pks_fact(struct pks_panel *p, const char *k, const char *v)
{
	if (p->nfact >= 3)
		return;
	pks_put(p->fact[p->nfact][0], sizeof p->fact[0][0], "%s", k);
	pks_put(p->fact[p->nfact++][1], sizeof p->fact[0][0], "%s", v);
}

/* ---- the location ---- */

/* PENDING: the drives are still looked at, and what is known is no answer yet. UNREAD: the setting is there and could not be read: no drive is missing */
enum pks_loc_at { PKS_LOC_FINE, PKS_LOC_PENDING, PKS_LOC_MISSING, PKS_LOC_UNREAD, PKS_LOC_SILENT, PKS_LOC_LOCKED };
#define PKS_NO_LOC "The location could not be read. Choose one."
static inline enum pks_loc_at pks_loc_of(const struct pkg_loc_view *l)
{
	const struct pkg_place *const p = &l->now;
	const bool early = !l->known && !(pks_ctl & PKS_CTL_LOC_EARLY);
	if (l->unread && p->can == PKG_PLACE_MISSING && !(pks_ctl2 & PKS_CTL2_LOC_READ))
		return PKS_LOC_UNREAD;
	/* no identity: nothing is installed there (pkg_queue_refusal). Before the first read Console storage is there, with no byte free */
	if (p->can == PKG_PLACE_MISSING || (p->can == PKG_PLACE_YES && !p->id && strcmp(p->target, "console")))
		return early ? PKS_LOC_PENDING : PKS_LOC_MISSING;
	if (p->can == PKG_PLACE_NOT_ANSWERING)
		return PKS_LOC_SILENT;
	if (p->can == PKG_PLACE_READ_ONLY)
		return PKS_LOC_LOCKED;
	return early && !p->free ? PKS_LOC_PENDING : PKS_LOC_FINE;
}
/* the location in two words where it is not one to install on; NULL: its name says it */
static inline const char *pks_loc_word(enum pks_loc_at at)
{
	return at == PKS_LOC_PENDING ? pks_held() ? "Paused" : "Checking" : at == PKS_LOC_MISSING ? "Not connected" : at == PKS_LOC_UNREAD ? "Not read" : at == PKS_LOC_SILENT ? "Not answering" : NULL;
}
/* what is left there for the next package; *after: the queue takes some of it */
static inline unsigned long long pks_left(const struct pks_in *in, bool *after)
{
	const unsigned long long need = pks_ctl & PKS_CTL_AHEAD ? 0 : pkg_queue_needed(in->q, &in->loc->now);
	*after = need > 0;
	return in->loc->now.free > need ? in->loc->now.free - need : 0;
}
/* asked: the package of the install question, or NULL. What is free is then said as it will be with it, and not at all when it is not known */
static inline void pks_loc_facts(const struct pks_in *in, const struct pkg_row *asked, struct pks_panel *p)
{
	const enum pks_loc_at at = pks_loc_of(in->loc);
	char v[48];
	bool after;
	const char *const word = pks_loc_word(at);
	pks_fact(p, "Installs to", word ? word : pks_label(in->loc->now.target, v, sizeof v));
	if (word)
		return;
	const unsigned long long left = pks_left(in, &after);
	if (asked && !(pks_ctl2 & PKS_CTL2_SELF)) {
		if (!asked->size || asked->size > left)
			return;
		set_gb_short(left - asked->size, v, sizeof v);
		pks_fact(p, "Free after installing", v);
		return;
	}
	set_gb_short(left, v, sizeof v);
	pks_fact(p, after ? "Free after the queue" : "Free space", v);
}

#define PKL_ROWS (PKG_LOC_MAX + 1)
struct pkl_row {
	char name[48], value[32];
	bool off;                       /* it cannot be chosen */
	bool now;                       /* the location: its mark */
	int choice;                     /* its number in pkg_loc_view.choice; -1: the one that is not there */
};
static inline unsigned pkl_rows(const struct pkg_loc_view *l, struct pkl_row w[PKL_ROWS])
{
	unsigned n = 0;
	char s[32];
	for (unsigned i = 0; i < l->n && i < PKG_LOC_MAX; i++) {
		const struct pkg_place *const p = &l->choice[i];
		struct pkl_row *const r = &w[n++];
		pks_label(p->target, r->name, sizeof r->name);
		if (pks_target_usb(p->target) && p->fs[0])
			pks_put(r->name + strlen(r->name), sizeof r->name - strlen(r->name), PKS_DOT "%s", p->fs);
		set_gb_short(p->free, s, sizeof s);
		if (p->can == PKG_PLACE_YES)
			pks_put(r->value, sizeof r->value, "%s free", s);
		else
			pks_put(r->value, sizeof r->value, "%s", p->can == PKG_PLACE_READ_ONLY ? "Read only" : p->can == PKG_PLACE_MISSING ? "Not connected"
			        : "Not answering");
		r->off = p->can != PKG_PLACE_YES && !(pks_ctl & PKS_CTL_LOC_OFF);
		r->now = l->at == (int)i && !(pks_ctl & PKS_CTL_LOC_NOW);
		r->choice = (int)i;
	}
	const enum pks_loc_at at = pks_loc_of(l);
	if (l->at < 0 && (at == PKS_LOC_MISSING || at == PKS_LOC_SILENT)) {
		struct pkl_row *const r = &w[n++];
		if (pks_ctl & PKS_CTL_LOC_NAME)
			pks_put(r->name, sizeof r->name, "%s", l->now.name);
		else
			pks_label(l->now.target, r->name, sizeof r->name);
		pks_put(r->value, sizeof r->value, "%s", at == PKS_LOC_SILENT ? "Not answering" : "Not connected");
		r->off = true;
		r->now = !(pks_ctl & PKS_CTL_LOC_NOW);
		r->choice = -1;
	}
	return n;
}
/* why nothing is installed now; "": it is, or it is not known yet */
static inline void pks_loc_trouble(const struct pkg_loc_view *l, char *out, size_t n)
{
	const enum pks_loc_at at = pks_loc_of(l);
	char w[48];
	pks_where(l->now.target, true, w, sizeof w);
	out[0] = 0;
	if (at == PKS_LOC_UNREAD)
		pks_put(out, n, "%s", PKS_NO_LOC);
	else if (at == PKS_LOC_MISSING)
		pks_put(out, n, "%s is not connected. Nothing is installed until it is, or until you choose another location.", w);
	else if (at == PKS_LOC_SILENT)
		pks_put(out, n, "%s is not answering. Nothing is installed until it does, or until you choose another location.", w);
	else if (at == PKS_LOC_LOCKED)
		pks_put(out, n, "%s cannot be written. Nothing is installed until you choose another location.", w);
}

/* Storage's row "Installation Location": its value and its panel. false: confirm does nothing yet */
static inline bool pkl_storage(const struct pkg_loc_view *l, char *value, size_t n, struct pks_panel *p)
{
	const enum pks_loc_at at = pks_loc_of(l);
	char s[160];
	const char *const word = pks_loc_word(at);
	if (word)
		pks_put(value, n, "%s", word);
	else
		pks_label(l->now.target, value, n);
	pks_panel_new(p);
	pks_put(p->head, sizeof p->head, PKS_LOCATION);
	pks_loc_trouble(l, s, sizeof s);
	pks_par(p, true, s);
	pks_put(s, sizeof s, "Where packages are installed. To install one: " PKS_PATH ". %s",
	        at == PKS_LOC_PENDING ? pks_looking() : PKS_NEXT);
	pks_par(p, false, s);
	if (!word) {
		set_gb_short(l->now.free, s, sizeof s);
		pks_fact(p, "Free space", s);
		if (l->now.fs[0])
			pks_fact(p, "File system", l->now.fs);
	}
	return at != PKS_LOC_PENDING;
}

/* The choices' page, from Storage or from the installer */
struct pkl_ui {
	bool open;
	bool moved;                     /* the user moved: until then the focus is the location's */
	unsigned sel;
	char target[8];                 /* the focused choice; "" with gone */
	uint64_t id;
	bool gone;                      /* it is the one that is not there */
	uint64_t sig, until;            /* the settle time, as pks_ui's */
	struct pkg_place pick;          /* PKS_SET: for pkg_loc_set */
	enum pkg_reason refused;        /* what that answered */
};
enum pks_ev { PKS_EV_NONE, PKS_EV_MOVED, PKS_EV_ACT };

#define PKS_FNV 14695981039346656037ull
static inline uint64_t pks_mix(uint64_t h, const void *d, size_t n)     /* FNV-1a */
{
	for (const unsigned char *p = d; n--; p++)
		h = (h ^ *p) * 1099511628211ull;
	return h;
}
static inline uint64_t pks_mix_n(uint64_t h, uint64_t v) { return pks_mix(h, &v, sizeof v); }

static inline void pkl_focus(struct pkl_ui *u, const struct pkg_loc_view *l, const struct pkl_row *w, unsigned n, unsigned sel)
{
	u->sel = !n ? 0 : sel < n ? sel : n - 1;
	const int c = n ? w[u->sel].choice : -1;
	u->gone = n && c < 0;
	pks_put(u->target, sizeof u->target, "%s", c < 0 ? "" : l->choice[c].target);
	u->id = c < 0 ? 0 : l->choice[c].id;
}
static inline uint64_t pkl_sig(const struct pkl_ui *u, const struct pkl_row *w, unsigned n)
{
	uint64_t h = pks_mix(PKS_FNV, u->target, strlen(u->target));
	h = pks_mix_n(h, u->id);
	return pks_mix_n(h, !n ? 9 : (u->gone ? 4u : 0) | (w[u->sel].off ? 2u : 0) | (w[u->sel].now ? 1u : 0));
}
static inline void pkl_turn(struct pkl_ui *u, const struct pkg_loc_view *l, uint64_t now)
{
	struct pkl_row w[PKL_ROWS];
	if (!u->open)
		return;
	const unsigned n = pkl_rows(l, w);
	unsigned to = n, slot = n;
	for (unsigned i = 0; i < n; i++) {
		const int c = w[i].choice;
		if (!u->moved ? l->at == c && (c >= 0 || w[i].now) : c < 0 ? u->gone : !u->gone && !strcmp(l->choice[c].target, u->target)) {
			slot = i;
			if (!u->moved || c < 0 || l->choice[c].id == u->id)
				to = i;
		}
	}
	pkl_focus(u, l, w, n, to < n ? to : slot < n ? slot : u->sel);
	const uint64_t sig = pkl_sig(u, w, n);
	if (sig != u->sig)
		u->until = now + PKS_SETTLE_NS, u->refused = PKG_R_NONE;
	u->sig = sig;
}
static inline void pkl_open(struct pkl_ui *u, const struct pkg_loc_view *l)
{
	memset(u, 0, sizeof *u);
	u->open = true;
	pkl_turn(u, l, 0);
	u->until = 0;
}
static inline bool pkl_can(const struct pkl_row *w) { return !w->off && !w->now; }

static inline enum pks_ev pkl_nav(struct pkl_ui *u, const struct pkg_loc_view *l, uint64_t now, int dx, int dy, bool back, bool ok)
{
	struct pkl_row w[PKL_ROWS];
	if (!u->open)
		return PKS_EV_NONE;
	pkl_turn(u, l, now);
	const unsigned n = pkl_rows(l, w);
	if (back || dx < 0) {
		u->open = false;
		return PKS_EV_MOVED;
	}
	if (ok) {
		if (!n || !pkl_can(&w[u->sel]) || w[u->sel].choice < 0 || (now < u->until && !(pks_ctl & PKS_CTL_NO_WAIT)))
			return PKS_EV_NONE;
		u->refused = PKG_R_NONE;
		u->pick = l->choice[w[u->sel].choice];
		return PKS_EV_ACT;
	}
	const int to = (int)u->sel + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
	if (!dy || to < 0 || to >= (int)n)
		return PKS_EV_NONE;
	u->moved = true;
	u->refused = PKG_R_NONE;
	pkl_focus(u, l, w, n, (unsigned)to);
	u->sig = pkl_sig(u, w, n);
	u->until = 0;
	return PKS_EV_MOVED;
}
/* what pkg_loc_set answered. Taken: the page closes, back to where it was opened */
static inline void pkl_answer(struct pkl_ui *u, enum pkg_reason r)
{
	u->refused = r;
	if (r == PKG_R_NONE)
		u->open = false;
}
static inline const char *pkl_hint(const struct pkl_ui *u, const struct pkg_loc_view *l)
{
	struct pkl_row w[PKL_ROWS];
	const unsigned n = pkl_rows(l, w);
	return u->sel < n && pkl_can(&w[u->sel]) ? "Choose" : "";
}
/* jobs: the queue has some, which keep the location they were given */
static inline void pkl_panel(const struct pkl_ui *u, const struct pkg_loc_view *l, bool jobs, struct pks_panel *p)
{
	struct pkl_row w[PKL_ROWS];
	const unsigned n = pkl_rows(l, w);
	char a[48], s[200];
	pks_panel_new(p);
	if (u->sel >= n) {
		pks_put(p->head, sizeof p->head, PKS_LOCATION);
		pks_par(p, false, pks_looking());
		return;
	}
	const struct pkl_row *const r = &w[u->sel];
	const struct pkg_place *const c = r->choice < 0 ? &l->now : &l->choice[r->choice];
	pks_put(p->head, sizeof p->head, "%s", r->choice < 0 ? r->name : pks_label(c->target, a, sizeof a));
	pks_where(c->target, true, a, sizeof a);
	if (u->refused != PKG_R_NONE) {
		pks_where(u->pick.target, true, a, sizeof a);
		if (u->refused == PKG_R_LOCATION)
			pks_put(s, sizeof s, "%s is not connected or does not answer.", a);
		else if (u->refused == PKG_R_READ_ONLY)
			pks_put(s, sizeof s, "%s cannot be written.", a);
		else
			pks_put(s, sizeof s, "The choice could not be saved.");
		pks_par(p, true, s);
	} else if (!r->off) {
		pks_par(p, false, r->now ? "Packages are installed here." : "Packages are installed here once you choose it.");
	} else if (!r->now) {
		if (c->can == PKG_PLACE_READ_ONLY)
			pks_put(s, sizeof s, "%s cannot be written. Nothing can be installed on it.", a);
		else
			pks_put(s, sizeof s, "%s is not answering. Nothing can be installed on it until it does.", a);
		pks_par(p, false, s);
	}
	pks_loc_trouble(l, s, sizeof s);
	pks_par(p, true, s);
	if (jobs && !(pks_ctl2 & PKS_CTL2_NEXT))
		pks_par(p, false, PKS_NEXT);
	if (r->choice < 0 || c->can == PKG_PLACE_NOT_ANSWERING || c->can == PKG_PLACE_MISSING)
		return;
	set_gb_short(c->free, s, sizeof s);
	pks_fact(p, "Free space", s);
	if (c->fs[0])
		pks_fact(p, "File system", c->fs);
}

/* ---- the installer: its state ---- */

#define PKS_QUEUE   PKG_SOURCES         /* the entry "Queue"; the others are pkg_view.at's numbers */
#define PKS_NOWHERE (-1)                /* no entry: the list has no source yet */

enum pks_act { PKS_NONE, PKS_ADD, PKS_CANCEL, PKS_DELETE, PKS_SET };
enum pks_ask { PKS_ASK_NONE, PKS_ASK_INSTALL, PKS_ASK_CANCEL, PKS_ASK_DELETE };
struct pks_ui {
	bool open;
	int key;                        /* the entry shown */
	bool rows;                      /* the focus is in its rows; false: in the left list */
	bool entered;                   /* it was there since this entry is shown: the focus follows its file. false: the first row */
	struct pkg_focus list, jobs;    /* the focused package; the focused job */
	bool menu;                      /* Options, under the focused row */
	unsigned menu_sel;              /* 0 Installation Location, 1 Delete Package File */
	enum pks_ask ask;
	unsigned ask_sel;               /* 0: the safe answer */
	int ask_k;                      /* what it is about: a source's */
	struct pkg_row ask_row;         /* row as it was, whole; of a job whose row is not listed: its file, name and was */
	unsigned ask_state;             /* the row's state (delete), or whether the job waits and is a deletion (cancel), */
	char ask_target[8];             /* and the location (install) */
	uint64_t ask_id;
	struct pkl_ui place;            /* the Installation Location's page, in the rows' place */
	uint64_t sig, until;            /* what confirm would do, and until when it does nothing */
	enum pks_act act;               /* PKS_EV_ACT: what the owner does; PKS_SET: place.pick */
	int act_k;
	struct pkg_row act_row;         /* for pkg_queue_add and pkg_queue_delete; its file for pkg_queue_cancel */
	enum pkg_reason refused;        /* why it did nothing (pks_answer) */
};

/* ---- the entries ---- */

struct pks_entry {
	char name[24];
	int key;
	char count[8];                  /* "11", "256+"; "": not known */
	bool apart;                     /* the Queue: set apart from the sources */
};
static inline unsigned pks_nsource(const struct pks_in *in) { return in->v->nsource < PKG_SOURCES ? in->v->nsource : PKG_SOURCES; }
static inline unsigned pks_entries(const struct pks_in *in, struct pks_entry e[PKG_SOURCES + 1])
{
	const unsigned ns = pks_nsource(in);
	unsigned n = 0;
	char t[8];
	for (; n < ns; n++) {
		const struct pkg_count *const c = &in->v->count[n];
		e[n] = (struct pks_entry){ .key = in->v->at[n], };
		if (c->known || pks_ctl & PKS_CTL_COUNT)
			pks_put(e[n].count, sizeof e[0].count, "%u%s", c->n, c->more && !(pks_ctl2 & PKS_CTL2_MORE) ? "+" : "");
		pks_label(pks_source_target(e[n].key, t), e[n].name, sizeof e[n].name);
	}
	if (in->q->n || pks_ctl & PKS_CTL_QUEUE_STAYS) {
		e[n] = (struct pks_entry){ .key = PKS_QUEUE, .apart = true };
		pks_put(e[n].count, sizeof e[0].count, "%u", in->q->n);
		pks_put(e[n++].name, sizeof e[0].name, "Queue");
	}
	return n;
}
/* the list's own source, the one its rows are of */
static inline int pks_listed(const struct pks_in *in)
{
	const unsigned ns = pks_nsource(in);
	return !ns ? PKS_NOWHERE : in->v->at[in->v->source < ns ? in->v->source : 0];
}
/* the entry shown is a source, and the list's rows are its own (after another is chosen: from the next turn) */
static inline bool pks_shown(const struct pks_ui *u, const struct pks_in *in) { return u->key != PKS_NOWHERE && u->key == pks_listed(in); }

/* for pkg_list_show, every turn while the page is open; -1: nothing to do */
static inline int pks_show(const struct pks_ui *u, const struct pks_in *in)
{
	if (!u->open || u->key == PKS_QUEUE || pks_shown(u, in))
		return -1;
	for (unsigned i = 0; i < pks_nsource(in); i++)
		if (in->v->at[i] == u->key)
			return (int)i;
	return -1;
}

/* ---- a row ---- */

static inline unsigned pks_nrow(const struct pks_ui *u, const struct pks_in *in)
{
	return u->key == PKS_QUEUE ? in->q->n : pks_shown(u, in) ? in->v->nrow : 0;
}
static inline unsigned pks_sel(const struct pks_ui *u) { return u->key == PKS_QUEUE ? u->jobs.row : u->list.row; }
/* the first row in view: whole rows from the top */
static inline unsigned pks_top_of(unsigned sel, unsigned n, unsigned view, unsigned above)
{
	const unsigned last = n > view ? n - view : 0, at = sel > above ? sel - above : 0;
	return at < last || pks_ctl & PKS_CTL_TOP ? at : last;
}
static inline unsigned pks_top(unsigned sel, unsigned n) { return pks_top_of(sel, n, PKS_VIEW, PKS_ABOVE); }
static inline unsigned pkl_top(unsigned sel, unsigned n) { return pks_top_of(sel, n, PKL_VIEW, PKL_ABOVE); }

/* what confirm does on a row */
enum pks_ok { PKS_OK_NONE, PKS_OK_ASK, PKS_OK_ADD, PKS_OK_RETRY, PKS_OK_CANCEL, PKS_OK_CHANGE };
/* one row as the rules see it */
struct pks_seen {
	bool has;                       /* r is there: false for a job whose source is not the list's */
	struct pkg_row r;               /* with its job's state and its last failure (pkg_queue_mark) */
	int k;                          /* its source */
	int job;                        /* its number in the queue; -1: none */
	enum pkg_reason no;             /* why it cannot be installed now */
	bool wait;                      /* the location is not known yet */
	bool failed;                    /* its last installation did not end well */
	enum pks_ok ok;
};
static inline bool pks_cancels(const struct pkg_queue_job *j)
{
	switch (j->state) {
	case PKG_JOB_QUEUED:
	case PKG_JOB_CHECKING:
	case PKG_JOB_INSTALLING: return true;
	case PKG_JOB_PAUSED:     return !j->remove;
	case PKG_JOB_FINISHING:  return pks_ctl & PKS_CTL_FINISH;
	default:                 return false;
	}
}
static inline enum pks_ok pks_ok_of(const struct pks_in *in, const struct pks_seen *s)
{
	if (s->job >= 0)
		return pks_cancels(&in->q->job[s->job]) ? PKS_OK_CANCEL : PKS_OK_NONE;
	if (s->r.state != PKG_ST_READY)
		return pks_ctl & PKS_CTL_FITS && s->r.state == PKG_ST_REFUSED ? PKS_OK_ADD : PKS_OK_NONE;
	if (s->wait || (s->failed && s->r.last.reason == PKG_R_DAMAGED && !(pks_ctl & PKS_CTL_RETRY)))
		return PKS_OK_NONE;
	if (s->no == PKG_R_LOCATION || s->no == PKG_R_READ_ONLY)
		return pks_ctl & PKS_CTL_CHANGE ? PKS_OK_NONE : PKS_OK_CHANGE;
	if ((s->no == PKG_R_NO_SPACE || s->no == PKG_R_FAT32) && !(pks_ctl & PKS_CTL_FITS))     /* another location may take it */
		return pks_ctl2 & PKS_CTL2_ROOM ? PKS_OK_NONE : PKS_OK_CHANGE;
	if (s->no != PKG_R_NONE && !(pks_ctl & PKS_CTL_FITS))
		return PKS_OK_NONE;
	if (s->failed)
		return PKS_OK_RETRY;
	return ((!in->q->n || pks_ctl & PKS_CTL_ASK_ALL) && !(pks_ctl & PKS_CTL_NO_ASK)) ||
	       (s->r.platform == PKG_P_PS4 && !(pks_ctl & PKS_CTL_PS4)) ? PKS_OK_ASK : PKS_OK_ADD;
}
static inline void pks_see_row(const struct pks_in *in, unsigned i, struct pks_seen *s)
{
	const enum pks_loc_at at = pks_loc_of(in->loc);
	*s = (struct pks_seen){ .has = true, .r = in->v->row[i], .k = pks_listed(in) };
	pkg_queue_mark(in->q, &s->r, s->k);
	s->job = pkg_queue_find(in->q, s->k, s->r.file);
	s->failed = s->r.last.reason && !s->r.last.remove && s->r.state == PKG_ST_READY && !(pks_ctl & PKS_CTL_LAST);
	if (s->job < 0 && s->r.state == PKG_ST_READY) {
		s->no = pkg_queue_refusal(in->q, in->io, &s->r, s->k, &in->loc->now);
		s->wait = at == PKS_LOC_PENDING && s->no != PKG_R_SOURCE && s->no != PKG_R_BUSY;
		if (s->wait)
			s->no = PKG_R_NONE;
	}
	s->ok = pks_ok_of(in, s);
}
static inline int pks_find(const struct pks_in *in, int k, const char *file)
{
	for (unsigned i = 0; k == pks_listed(in) && i < in->v->nrow; i++)
		if (!strcmp(in->v->row[i].file, file))
			return (int)i;
	return -1;
}
static inline void pks_see_job(const struct pks_in *in, unsigned i, struct pks_seen *s)
{
	const struct pkg_queue_job *const j = &in->q->job[i];
	const int r = pks_find(in, j->source, j->file);         /* the job has no picture, platform, kind or version of its own */
	if (r >= 0) {
		pks_see_row(in, (unsigned)r, s);
	} else {
		*s = (struct pks_seen){ .k = j->source };
		memcpy(s->r.file, j->file, sizeof s->r.file);
		memcpy(s->r.name, j->name, sizeof s->r.name);
		s->r.size = j->total;
		s->r.was = j->was;
		s->r.icon = -1;
	}
	s->job = (int)i;
	s->ok = pks_ok_of(in, s);
}
/* row i of the entry shown, i below pks_nrow */
static inline void pks_see(const struct pks_ui *u, const struct pks_in *in, unsigned i, struct pks_seen *s)
{
	(u->key == PKS_QUEUE ? pks_see_job : pks_see_row)(in, i, s);
}

struct pks_row {
	char name[PKG_FILE], value[48];
	bool dim;                       /* it cannot be installed: the row and its picture */
	bool faint;                     /* its file was not looked at yet: the name alone, no picture */
	bool locked;                    /* the padlock */
	int icon;                       /* pkg_list_icon's number; -1: the box */
	int bar;                        /* PKS_BAR_*, or 0 to 1000 */
	unsigned place;                 /* in the queue, 1 is the next; 0: it does not wait */
	enum pks_ok ok;
};
static inline const char *pks_refused_word(enum pkg_reason r)
{
	switch (r) {
	case PKG_R_STORE:       return "Store package";
	case PKG_R_ENCRYPTED:   return "Does not open";
	case PKG_R_DAMAGED:     return "Damaged";
	case PKG_R_SPLIT:       return "Split package";
	case PKG_R_UNKNOWN:     return "Not a package";
	case PKG_R_NOT_A_TITLE: return "No game in it";
	case PKG_R_UPDATE:
	case PKG_R_ADDON:       return "Not supported yet";
	default:                return "Not read";
	}
}
static inline int pks_job_bar(const struct pkg_queue_job *j)
{
	if (pks_ctl & PKS_CTL_SHARE || j->state == PKG_JOB_QUEUED)
		return PKS_BAR_NONE;
	return (j->state == PKG_JOB_INSTALLING || j->state == PKG_JOB_PAUSED) && j->total ? (int)pks_share(j->done, j->total, 1000) : PKS_BAR_MOVES;
}
static inline void pks_row(const struct pks_in *in, const struct pks_seen *s, struct pks_row *w)
{
	const struct pkg_row *const r = &s->r;
	char z[32];
	memset(w, 0, sizeof *w);
	pks_name(r->name, r->file, w->name, sizeof w->name);
	w->icon = r->icon;
	w->bar = PKS_BAR_NONE;
	w->ok = s->ok;
	w->locked = s->has && r->state == PKG_ST_REFUSED && r->locked && !(pks_ctl & PKS_CTL_LOCK);
	if (s->job >= 0) {
		const struct pkg_queue_job *const j = &in->q->job[s->job];
		w->bar = pks_job_bar(j);
		switch (j->state) {
		case PKG_JOB_QUEUED:
			w->place = (unsigned)s->job + !in->q->runs;
			if (j->remove)
				pks_put(w->value, sizeof w->value, "Waiting to delete");
			else
				pks_place_word(w->place, w->value, sizeof w->value);
			break;
		case PKG_JOB_INSTALLING: pks_put(w->value, sizeof w->value, "Installing %u%%", pks_share(j->done, j->total, 100)); break;
		case PKG_JOB_CHECKING:   pks_put(w->value, sizeof w->value, "Checking"); break;
		case PKG_JOB_PAUSED:     pks_put(w->value, sizeof w->value, "Paused"); break;
		case PKG_JOB_DELETING:   pks_put(w->value, sizeof w->value, "Deleting"); break;
		default:                 pks_put(w->value, sizeof w->value, "Finishing"); break;
		}
		return;
	}
	switch (r->state) {
	case PKG_ST_READING:            /* the heading says it once for all */
		w->faint = true;
		return;
	case PKG_ST_INSTALLED:
		pks_put(w->value, sizeof w->value, "Installed");
		return;
	case PKG_ST_READY:
		break;
	default:
		pks_put(w->value, sizeof w->value, "%s", pks_refused_word((enum pkg_reason)r->reason));
		w->dim = true;
		return;
	}
	const bool damaged = s->failed && r->last.reason == PKG_R_DAMAGED;
	w->dim = damaged || (s->no != PKG_R_NONE && s->no != PKG_R_LOCATION && s->no != PKG_R_READ_ONLY);
	if (!damaged && (s->no == PKG_R_NO_SPACE || s->no == PKG_R_FAT32)) {
		pks_put(w->value, sizeof w->value, "%s", s->no == PKG_R_FAT32 ? "Too large for FAT32" : "Not enough space");
	} else if (s->failed) {
		pks_put(w->value, sizeof w->value, "%s", r->last.maybe && !(pks_ctl & PKS_CTL_MAYBE) ? "Interrupted" : "Failed");
	} else {
		pks_size(r->size, z, sizeof z);
		pks_put(w->value, sizeof w->value, "%s%s", r->platform == PKG_P_PS4 ? "PS4" PKS_DOT : "", z);
	}
}

/* ---- the heading, and the text in the place of rows ---- */

struct pks_head {
	char text[PKG_FILE + 32], note[32];
	bool warn;                      /* the note with the warning mark */
};
static inline bool pks_silent(const struct pks_in *in, int k) { return k != PKG_CONSOLE && k >= 0 && k < SLOW_SSD && slow_silent(in->io, k); }
static inline void pks_head(const struct pks_ui *u, const struct pks_in *in, struct pks_head *h)
{
	const struct pkg_view *const v = in->v;
	const enum pks_loc_at at = pks_loc_of(in->loc);
	char a[PKG_FILE], t[8];
	const char *note = "";
	memset(h, 0, sizeof *h);
	if (u->place.open) {
		pks_put(h->text, sizeof h->text, PKS_LOCATION);
		return;
	}
	if (u->ask) {
		const int j = pkg_queue_find(in->q, u->ask_k, u->ask_row.file);
		const bool file = (u->ask == PKS_ASK_DELETE && !(pks_ctl & PKS_CTL_TITLE)) || (u->ask == PKS_ASK_CANCEL && j >= 0 && in->q->job[j].remove);
		if (file)
			pks_text(u->ask_row.file, sizeof u->ask_row.file, a, sizeof a);
		else
			pks_name(u->ask_row.name, u->ask_row.file, a, sizeof a);
		pks_put(h->text, sizeof h->text, "%s %s?", u->ask == PKS_ASK_INSTALL ? "Install" : u->ask == PKS_ASK_DELETE ? "Delete" : file ? "Cancel deleting"
		        : "Cancel installing", a);
		return;
	}
	if (u->key == PKS_QUEUE || u->key == PKS_NOWHERE) {
		pks_put(h->text, sizeof h->text, "%s", u->key == PKS_QUEUE ? "Queue" : PKS_LABEL);
		return;
	}
	pks_label(pks_source_target(u->key, t), h->text, sizeof h->text);
	const bool shown = pks_shown(u, in);
	h->warn = true;
	if (pks_silent(in, u->key))
		note = "Not answering";
	else if (shown && v->unread)
		note = !v->nrow ? "" : pks_ctl2 & PKS_CTL2_UNREAD ? "Not read. Trying again" : "Not updated. Trying again";         /* with no row the text says it */
	else if (shown && v->nrow && at >= PKS_LOC_MISSING)
		note = at == PKS_LOC_MISSING ? "Location not connected" : at == PKS_LOC_UNREAD ? "Location not read" : at == PKS_LOC_SILENT ? "Location not answering" : "Location read only";
	else if (!shown || !v->known || v->reading)
		note = pks_held() ? PKS_PAUSED : "Reading", h->warn = false;
	else if (v->more) {
		pks_put(h->note, sizeof h->note, "%u shown. There are more", v->nrow);
		h->warn = false;
	}
	if (note[0])
		pks_put(h->note, sizeof h->note, "%s", note);
	if (!h->note[0] || pks_ctl & PKS_CTL_HEAD)
		h->note[0] = 0, h->warn = false;
}
/* What stands where the rows would be: a line in the ink, one dim; false: there are rows, or nothing to say yet */
static inline bool pks_empty(const struct pks_ui *u, const struct pks_in *in, char ink[96], char dim[96])
{
	char s[48];
	ink[0] = dim[0] = 0;
	if (u->key == PKS_QUEUE || u->key == PKS_NOWHERE || pks_nrow(u, in))
		return false;
	if (pks_silent(in, u->key)) {
		pks_put(ink, 96, "%s is not answering.", pks_source(u->key, true, s, sizeof s));
		pks_put(dim, 96, "Nothing can be installed from it until it does.");
	} else if (pks_shown(u, in) && in->v->unread) {
		pks_put(ink, 96, u->key == PKG_CONSOLE ? "The packages in /data/pkg could not be read." : "The packages on this drive could not be read.");
		pks_put(dim, 96, "Ariel tries again by itself.");
	} else if (pks_shown(u, in) && in->v->known) {
		pks_put(ink, 96, "No packages found.");
		pks_put(dim, 96, "Put .pkg or .exfat files in the root of a USB drive or in /data/pkg.");
	}
	return ink[0];
}

/* ---- the reasons ---- */

/* why a row cannot be installed, as it is now. In no case a job of it began */
static inline void pks_no_text(const struct pks_in *in, const struct pkg_row *r, int k, enum pkg_reason no, char *out, size_t n)
{
	const enum pks_loc_at at = pks_loc_of(in->loc);
	char a[PKG_FILE], w[48], x[32], y[32];
	bool after;
	switch (no) {
	case PKG_R_STORE:       pks_put(out, n, "This is a PlayStation Store package. Ariel cannot install it."); break;
	case PKG_R_ENCRYPTED:   pks_put(out, n, "Ariel cannot open this package. It may be a store package or be damaged."); break;
	case PKG_R_DAMAGED:     pks_put(out, n, "This package is damaged or incomplete. Nothing was installed."); break;
	case PKG_R_SPLIT:       pks_put(out, n, "This is one part of a package split into several files. Ariel cannot install it."); break;
	case PKG_R_UNKNOWN:     pks_put(out, n, "This file is not a package Ariel knows."); break;
	case PKG_R_NOT_A_TITLE: pks_put(out, n, "There is no game in this file that Ariel can start."); break;
	case PKG_R_UPDATE:      pks_put(out, n, "This is an update. Ariel cannot install updates yet."); break;
	case PKG_R_ADDON:       pks_put(out, n, "This is an add-on. Ariel cannot install add-ons yet."); break;
	case PKG_R_INSTALLED:
		pks_name(r->name, r->file, a, sizeof a);
		pks_put(out, n, "%s is already installed.", a);
		break;
	case PKG_R_NO_SPACE:
		pks_size(r->size, x, sizeof x);
		set_gb_short(pks_left(in, &after), y, sizeof y);
		pks_put(out, n, "Not enough space on %s%s: %s needed, %s free.", pks_where(in->loc->now.target, false, w, sizeof w), after ? " after the queue" : "",
		        x, y);
		break;
	case PKG_R_LOCATION:
		pks_where(in->loc->now.target, true, w, sizeof w);
		if (at == PKS_LOC_UNREAD)
			pks_put(out, n, "%s", PKS_NO_LOC);
		else if (at == PKS_LOC_SILENT)
			pks_put(out, n, "%s is not answering. Nothing can be installed on it until it does.", w);
		else
			pks_put(out, n, "%s is not connected. Connect it or change the Installation Location.", w);
		break;
	case PKG_R_FAT32:
		pks_put(out, n, "%s is FAT32: it cannot hold a file of 4 GB or more.", pks_where(in->loc->now.target, true, w, sizeof w));
		break;
	case PKG_R_READ_ONLY:
		pks_put(out, n, "%s cannot be written. Change the Installation Location.", pks_where(in->loc->now.target, true, w, sizeof w));
		break;
	case PKG_R_SOURCE:
		pks_put(out, n, "%s is not answering. Nothing can be installed from it until it does.", pks_source(k, true, w, sizeof w));
		break;
	case PKG_R_BUSY:        pks_put(out, n, "Another task is running. Try again when it ends."); break;
	default:                pks_put(out, n, "This package could not be read (io %d).", r->io); break;
	}
}
/* how the last installation of a row's file ended; the location it had by its name (pkg_last.location: pkg_place.name), "": not kept */
static inline void pks_last_text(const struct pks_in *in, const struct pkg_row *r, int k, char *out, size_t n)
{
	char a[PKG_FILE], w[48], x[32], y[32];
	enum pkg_reason no = (enum pkg_reason)r->last.reason;
	if (no == PKG_R_CHANGED && pks_ctl2 & PKS_CTL2_CHANGED)
		no = PKG_R_IO;
	if (r->last.maybe && !(pks_ctl & PKS_CTL_MAYBE)) {
		pks_name(r->name, r->file, a, sizeof a);
		pks_put(out, n, "The installation was cut at its end. Look in the library: %s may be there.", a);
		return;
	}
	switch (no) {
	case PKG_R_NO_SPACE:
		if (r->last.location[0] && r->last.needed && !(pks_ctl2 & PKS_CTL2_LAST)) {
			pks_size(r->last.needed, x, sizeof x);
			set_gb_short(r->last.free, y, sizeof y);
			pks_put(out, n, "Not enough space on %s: %s needed, %s free.", pks_named(r->last.location, w, sizeof w), x, y);
		} else {
			pks_put(out, n, "The installation stopped: there was not enough space. Nothing was installed.");
		}
		break;
	case PKG_R_LOCATION:  pks_put(out, n, "The installation stopped: its location was removed or did not answer. Nothing was installed."); break;
	case PKG_R_FAT32:     pks_put(out, n, "Its location is FAT32: it cannot hold a file of 4 GB or more. Nothing was installed."); break;
	case PKG_R_READ_ONLY: pks_put(out, n, "The installation stopped: its location cannot be written. Nothing was installed."); break;
	case PKG_R_SOURCE:
		pks_put(out, n, "%s was removed: the installation stopped. Nothing was installed.", pks_source(k, true, w, sizeof w));
		break;
	case PKG_R_IO:        pks_put(out, n, "The installation stopped: a read or write error (io %d). Nothing was installed.", r->last.io); break;
	case PKG_R_CHANGED:     /* before the copy; approved by the author (2026-12-30) */
		pks_name(r->name, r->file, a, sizeof a);
		pks_put(out, n, "%s was not installed: its file was removed or changed.", a);
		break;
	default:              pks_no_text(in, r, k, no, out, n); break;
	}
}
/* How the deletion of a package's file ended, or why it did not begin: the contract's section 5, all of its texts, approved by the author
 * (2026-12-29): only here. file: as it is to be shown */
static inline void pks_delete_text(enum pkg_job_state state, const char *file, int k, enum pkg_reason no, int io, bool maybe, char *out, size_t n)
{
	char w[48];
	pks_source(k, false, w, sizeof w);
	if (state == PKG_JOB_DONE)
		pks_put(out, n, "%s deleted from %s", file, w);
	else if (state == PKG_JOB_CANCELLED)
		pks_put(out, n, "%s was not deleted.", file);
	else if (maybe && !(pks_ctl & PKS_CTL_MAYBE))
		pks_put(out, n, "Deleting %s did not finish. Look in the list: it may still be there.", file);
	else if (no == PKG_R_CHANGED)
		pks_put(out, n, "%s was not deleted: it was removed or changed.", file);
	else if (no == PKG_R_READ_ONLY)
		pks_put(out, n, "%s was not deleted: %s cannot be written.", file, w);
	else if (no == PKG_R_SOURCE)
		pks_put(out, n, "%s was not deleted: %s is not connected or does not answer.", file, w);
	else if (no == PKG_R_BUSY)
		pks_put(out, n, "%s was not deleted: another task is running. Try again when it ends.", file);
	else
		pks_put(out, n, "%s was not deleted: a read or write error (io %d).", file, io);
}

/* ---- the options ---- */

#define PKS_BUSY "Busy"
/* why a row's file cannot be deleted now, in a word; NULL: it can. pkg_queue_delete's rules, with the row's own job said first */
static inline const char *pks_delete_no(const struct pks_in *in, const struct pks_seen *s)
{
	const bool usb = s->k != PKG_CONSOLE;
	const char *const type = usb ? in->io->s[s->k].type : "";
	if (pks_ctl & PKS_CTL_DELETE)
		return NULL;
	if (s->job >= 0)
		return in->q->job[s->job].state == PKG_JOB_QUEUED ? "In the queue" : in->q->job[s->job].remove ? "Deleting" : "Installing";
	if (usb && (!in->io->s[s->k].mounted || pks_silent(in, s->k)))
		return "Not answering";
	if (!s->r.was.mnt)
		return "Not available";
	if (usb && strcmp(type, "exfat") && strcmp(type, "vfat"))
		return "Read only";
	return in->q->runs || in->run->at == COPY_RUNNING || in->q->n + in->q->ended >= PKG_QUEUE_MAX ? PKS_BUSY : NULL;
}
/* what "Busy" waits for; "": it is not that, or nothing runs (a full queue that did not begin) */
static inline const char *pks_busy_text(const struct pks_in *in, const struct pks_seen *s)
{
	const char *const no = pks_delete_no(in, s);
	if (!no || strcmp(no, PKS_BUSY) || pks_ctl2 & PKS_CTL2_BUSY)
		return "";
	if (in->q->runs && !in->q->job[0].remove)
		return "Files can be deleted when nothing is being installed.";
	return in->q->runs || in->run->at == COPY_RUNNING ? "Files can be deleted when the task that is running ends." : "";
}
struct pks_option { char label[32], value[16]; bool off; };
#define PKS_OPTIONS 2
/* the focused row's options; false: it has none (the Queue's rows, and with no row) */
static inline bool pks_options(const struct pks_ui *u, const struct pks_in *in, struct pks_option o[PKS_OPTIONS])
{
	struct pks_seen s;
	memset(o, 0, PKS_OPTIONS * sizeof *o);
	if (u->key == PKS_QUEUE || pks_sel(u) >= pks_nrow(u, in))
		return false;
	pks_see(u, in, pks_sel(u), &s);
	const char *const no = pks_delete_no(in, &s);
	pks_put(o[0].label, sizeof o[0].label, PKS_LOCATION);
	pks_put(o[1].label, sizeof o[1].label, PKS_DELETE_FILE);
	pks_put(o[1].value, sizeof o[1].value, "%s", no ? no : "");
	o[1].off = no != NULL;
	return true;
}

/* ---- the panel ---- */

static inline void pks_facts(const struct pks_seen *s, bool size, char *out, size_t n)
{
	static const char *const word[] = { [PKG_K_UNKNOWN] = "", [PKG_K_BASE] = "game", [PKG_K_UPDATE] = "update", [PKG_K_ADDON] = "add-on", [PKG_K_IMAGE] = "" };
	const struct pkg_row *const r = &s->r;
	const char *const p = r->platform == PKG_P_PS5 ? "PS5" : r->platform == PKG_P_PS4 ? "PS4" : "";
	const char *const k = r->kind < sizeof word / sizeof word[0] ? word[r->kind] : "";
	char v[sizeof r->version * 2], z[32], a[64] = "";
	if (r->kind == PKG_K_IMAGE)
		pks_put(a, sizeof a, "Disk image");
	else
		pks_put(a, sizeof a, "%s%s%s", p, p[0] && k[0] ? " " : "", k);
	if (!p[0] && k[0] && r->kind != PKG_K_IMAGE)
		a[0] = (char)(a[0] & ~0x20);
	if ((r->kind == PKG_K_BASE || r->kind == PKG_K_UPDATE) && pks_text(r->version, sizeof r->version, v, sizeof v))
		pks_put(a + strlen(a), sizeof a - strlen(a), PKS_DOT "Version %s", v);
	pks_size(r->size, z, sizeof z);
	pks_put(out, n, "%s%s%s", a, a[0] && size ? PKS_DOT : "", size ? z : "");
}
static inline void pks_panel_job(const struct pks_in *in, const struct pks_seen *s, bool ask, struct pks_panel *p)
{
	const struct pkg_queue_job *const j = &in->q->job[s->job];
	char w[48];
	p->bar = pks_job_bar(j);
	if (j->state == PKG_JOB_QUEUED) {
		if (s->has && s->r.platform == PKG_P_PS4 && !j->remove)
			pks_par(p, true, "It can be installed, but " PKS_PS4);
		pks_par(p, false, ask ? j->remove ? "It leaves the queue. The package file stays."
		                      : "It leaves the queue. Nothing was copied, and the package file stays."
		        : s->job ? "In the queue. It starts when the installations before it end."
		        : in->run->at == COPY_RUNNING ? "In the queue. It starts when the task that is running ends." : "In the queue. It starts next.");
	} else {
		if (j->state == PKG_JOB_INSTALLING || (j->state == PKG_JOB_PAUSED && !j->remove)) {
			pks_of(j->done, j->total, p->by, sizeof p->by);
			if (j->done)
				pks_put(p->pc, sizeof p->pc, "%u%%", pks_share(j->done, j->total, 100));
		} else {
			pks_put(p->by, sizeof p->by, "%s", j->remove ? "Deleting the file" : j->state == PKG_JOB_CHECKING ? "Checking the package" : "Finishing");
		}
		pks_par(p, false, ask ? "Cancelling deletes what was copied. The package file stays."
		        : j->state == PKG_JOB_PAUSED ? "Paused while playing. It goes on when the game closes."
		        : j->state == PKG_JOB_FINISHING || j->remove ? "It can no longer be cancelled." : PKS_GOES);
	}
	char t[8];
	pks_fact(p, "From", pks_label(pks_source_target(s->k, t), w, sizeof w));
	if (!j->remove)
		pks_fact(p, "Installs to", pks_label(j->target, w, sizeof w));
}
static inline void pks_panel_row(const struct pks_ui *u, const struct pks_in *in, const struct pks_seen *s, struct pks_panel *p)
{
	const struct pkg_row *const r = &s->r;
	char t[PKG_FILE + 200], w[48], z[32], a[PKG_FILE];
	p->pic = true;
	p->icon = r->icon;
	p->locked = s->has && r->state == PKG_ST_REFUSED && r->locked && !(pks_ctl & PKS_CTL_LOCK);
	pks_name(r->name, r->file, p->head, sizeof p->head);
	pks_facts(s, u->ask != PKS_ASK_INSTALL, p->facts, sizeof p->facts);
	if (u->ask == PKS_ASK_DELETE) {
		pks_text(r->file, sizeof r->file, p->head, sizeof p->head);
		p->file = true;
		pks_name(r->name, r->file, a, sizeof a);
		pks_size(r->size, z, sizeof z);
		/* a disk image's game is not known before it is installed, so whether it was is not either */
		const bool in_library = r->state == PKG_ST_INSTALLED || pks_ctl2 & PKS_CTL2_STAYS;
		pks_put(t, sizeof t, "Deletes this file from %s and frees %s.%s%s%s", pks_source(s->k, false, w, sizeof w), z,
		        in_library ? " The installed game, " : r->kind == PKG_K_IMAGE ? " If a game was installed from it, the game stays." : "",
		        in_library ? a : "", in_library ? ", stays." : "");
		pks_par(p, false, t);
		pks_par(p, !(pks_ctl2 & PKS_CTL2_UNDO), "This cannot be undone.");
		return;
	}
	if (u->refused != PKG_R_NONE && (u->act == PKS_ADD || u->act == PKS_DELETE)) {
		if (u->act == PKS_ADD)
			pks_no_text(in, r, s->k, u->refused, t, sizeof t);
		else
			pks_delete_text(PKG_JOB_FAILED, pks_file(r->file, a, sizeof a), s->k, u->refused, 0, false, t, sizeof t);
		pks_par(p, true, t);
	}
	if (s->job >= 0) {
		pks_panel_job(in, s, u->ask == PKS_ASK_CANCEL, p);
		return;
	}
	if (r->last.reason && r->last.remove && !p->npar) {
		pks_delete_text(PKG_JOB_FAILED, pks_file(r->file, a, sizeof a), s->k, (enum pkg_reason)r->last.reason, r->last.io, r->last.maybe, t, sizeof t);
		pks_par(p, true, t);
	}
	if (r->state == PKG_ST_READING) {
		pks_par(p, false, pks_held() ? PKS_PAUSED "." : "Still being read.");
		return;
	}
	if (r->state != PKG_ST_READY) {
		pks_no_text(in, r, s->k, r->state == PKG_ST_INSTALLED ? PKG_R_INSTALLED : (enum pkg_reason)r->reason, t, sizeof t);
		pks_par(p, true, t);
		return;
	}
	if (s->failed && (s->no == PKG_R_NONE || s->no != (enum pkg_reason)r->last.reason) && !p->npar) {
		pks_last_text(in, r, s->k, t, sizeof t);
		pks_par(p, true, t);
	}
	if (s->no != PKG_R_NONE && s->no != u->refused) {
		pks_no_text(in, r, s->k, s->no, t, sizeof t);
		pks_par(p, true, t);
	}
	if (s->no == PKG_R_NONE && u->refused == PKG_R_NONE && r->platform == PKG_P_PS4)
		pks_par(p, true, "It can be installed, but " PKS_PS4);
	if (s->wait)
		pks_par(p, false, pks_looking());
	if (u->ask == PKS_ASK_INSTALL) {
		pks_par(p, false, PKS_GOES);
		pks_size(r->size, z, sizeof z);
		pks_fact(p, "Size", z);
	}
	pks_loc_facts(in, u->ask == PKS_ASK_INSTALL ? r : NULL, p);
}
/* the left list's focus: the entry */
static inline void pks_panel_entry(const struct pks_ui *u, const struct pks_in *in, struct pks_panel *p)
{
	const struct pkg_view *const v = in->v;
	char s[128], a[48], t[8];
	if (u->key == PKS_NOWHERE) {
		pks_put(p->head, sizeof p->head, PKS_LABEL);
		pks_par(p, false, pks_looking());
		return;
	}
	if (u->key == PKS_QUEUE) {
		pks_put(p->head, sizeof p->head, "Queue");
		pks_packages(in->q->n, false, a, sizeof a);
		pks_put(s, sizeof s, "%s%s", a, in->q->n > 1 ? ", one after the other." : ".");
		pks_par(p, false, s);
		return;
	}
	const bool shown = pks_shown(u, in);
	const unsigned n = pks_nrow(u, in);
	pks_label(pks_source_target(u->key, t), p->head, sizeof p->head);
	pks_packages(n, shown && v->more, a, sizeof a);
	if (n && pks_silent(in, u->key)) {
		pks_no_text(in, &v->row[0], u->key, PKG_R_SOURCE, s, sizeof s);
		pks_par(p, true, s);
	} else {
		const bool same = pks_ctl2 & PKS_CTL2_SAME, silent = pks_silent(in, u->key);
		if (!n)         /* the rows' place says the rest (pks_empty) */
			pks_put(s, sizeof s, "%s", shown && v->unread && !silent && !same ? "Could not be read." : !shown || v->unread || !v->known || silent ? "Not read yet."
			        : same ? "No packages found." : u->key == PKG_CONSOLE ? "Files in /data/pkg" : "Files in the drive's root");
		else if (v->reading)
			pks_put(s, sizeof s, pks_held() ? "%s." : "%s, still being read.", a);
		else
			pks_put(s, sizeof s, "%s %s.", a, u->key == PKG_CONSOLE ? "in /data/pkg" : "on this drive");
		pks_par(p, false, s);
	}
	pks_loc_facts(in, NULL, p);
}
static inline void pks_panel(const struct pks_ui *u, const struct pks_in *in, struct pks_panel *p)
{
	struct pks_seen s;
	if (u->place.open) {
		pkl_panel(&u->place, in->loc, in->q->n, p);
		return;
	}
	pks_panel_new(p);
	if (!u->rows || pks_sel(u) >= pks_nrow(u, in)) {
		pks_panel_entry(u, in, p);
		return;
	}
	pks_see(u, in, pks_sel(u), &s);
	pks_panel_row(u, in, &s, p);
	if (u->menu)
		pks_par(p, true, pks_busy_text(in, &s));
}

/* ---- the question ---- */

static inline bool pks_ask_deletion(const struct pks_ui *u) { return u->ask == PKS_ASK_CANCEL && u->ask_state & 2; }
/* its two answers, the safe one first */
static inline const char *pks_ask_row(const struct pks_ui *u, unsigned i)
{
	if (u->ask == PKS_ASK_INSTALL)
		return i ? "Install" : "Not Now";
	if (u->ask == PKS_ASK_DELETE)
		return i ? "Delete" : "Keep";
	return i ? pks_ask_deletion(u) ? "Cancel Deletion" : "Cancel Installation" : u->ask_state & 1 ? "Keep in Queue" : "Keep Installing";
}
static inline unsigned pks_job_kind(const struct pkg_queue_job *j) { return (j->state == PKG_JOB_QUEUED ? 1u : 0) | (j->remove ? 2u : 0); }
/* what it asks about still holds: that very file, in the same state, and the location it would go to */
static inline bool pks_stands(const struct pks_ui *u, const struct pks_in *in)
{
	struct pks_seen s;
	if (pks_ctl & PKS_CTL_STANDS)
		return true;
	if (u->ask == PKS_ASK_CANCEL) {
		const int i = pkg_queue_find(in->q, u->ask_k, u->ask_row.file);
		return i >= 0 && pks_cancels(&in->q->job[i]) && pks_job_kind(&in->q->job[i]) == u->ask_state && (pkg_was_same(&in->q->job[i].was, &u->ask_row.was) || pks_ctl2 & PKS_CTL2_NAME);
	}
	const int i = pks_find(in, u->ask_k, u->ask_row.file);
	if (i < 0)
		return false;
	pks_see_row(in, (unsigned)i, &s);
	if (!pkg_was_same(&s.r.was, &u->ask_row.was) && !(pks_ctl2 & PKS_CTL2_NAME))
		return false;
	if (u->ask == PKS_ASK_DELETE)
		return s.r.state == u->ask_state && !pks_delete_no(in, &s);
	return (s.ok == PKS_OK_ASK || s.ok == PKS_OK_ADD || s.ok == PKS_OK_RETRY) && !strcmp(in->loc->now.target, u->ask_target) &&
	       in->loc->now.id == u->ask_id;
}
static inline void pks_ask_open(struct pks_ui *u, const struct pks_in *in, enum pks_ask ask, const struct pks_seen *s)
{
	const bool job = ask == PKS_ASK_CANCEL;
	u->ask = ask;
	u->ask_sel = pks_ctl & PKS_CTL_YES ? 1 : 0;
	u->ask_k = s->k;
	u->ask_row = s->r;
	if (job)
		u->ask_row.was = in->q->job[s->job].was;
	u->ask_state = job ? pks_job_kind(&in->q->job[s->job]) : s->r.state;
	memcpy(u->ask_target, in->loc->now.target, sizeof u->ask_target);
	u->ask_id = in->loc->now.id;
}

/* ---- the turn ---- */

static inline void pks_focus_turn(struct pks_ui *u, const struct pks_in *in)
{
	const struct pkg_queue *const q = in->q;
	if (u->key == PKS_QUEUE) {
		int i = u->entered ? pkg_queue_find(q, u->jobs.k, u->jobs.file) : 0;
		if (i < 0 || pks_ctl & PKS_CTL_INDEX)
			i = (int)u->jobs.row;
		u->jobs.row = !q->n ? 0 : (unsigned)i < q->n ? (unsigned)i : q->n - 1;
		u->jobs.k = q->n ? q->job[u->jobs.row].source : 0;
		pks_put(u->jobs.file, sizeof u->jobs.file, "%s", q->n ? q->job[u->jobs.row].file : "");
	} else if (pks_shown(u, in)) {
		if (!u->entered || pks_ctl & PKS_CTL_INDEX)
			pkg_focus_set(&u->list, in->v, u->entered ? u->list.row : 0);
		else
			pkg_focus_turn(&u->list, in->v);
	}
}
/* what confirm would do now, and to what */
static inline uint64_t pks_sig(const struct pks_ui *u, const struct pks_in *in)
{
	struct pks_seen s;
	uint64_t h = pks_mix_n(PKS_FNV, (uint64_t)(u->key + 1));
	h = pks_mix_n(h, u->place.open ? 1 : u->ask ? 1u + u->ask : u->menu ? 5 : u->rows ? 6 : 7);
	if (u->place.open || !u->rows || pks_sel(u) >= pks_nrow(u, in))
		return h;
	pks_see(u, in, pks_sel(u), &s);
	h = pks_mix(h, s.r.file, strnlen(s.r.file, sizeof s.r.file));
	h = pks_mix_n(h, (uint64_t)s.k);
	h = pks_mix_n(pks_mix_n(h, s.r.was.mnt), s.r.was.ino);
	h = pks_mix_n(pks_mix_n(pks_mix_n(h, s.r.was.st.size), (uint64_t)s.r.was.st.s), (uint64_t)s.r.was.st.ns);
	if (u->menu)
		return pks_mix_n(h, !pks_delete_no(in, &s));
	h = pks_mix_n(h, s.ok);
	if (s.ok == PKS_OK_CANCEL)
		h = pks_mix_n(h, pks_job_kind(&in->q->job[s.job]));
	if (s.ok == PKS_OK_ASK || s.ok == PKS_OK_ADD || s.ok == PKS_OK_RETRY)
		h = pks_mix_n(pks_mix(h, in->loc->now.target, strnlen(in->loc->now.target, sizeof in->loc->now.target)), in->loc->now.id);
	return h;
}
static inline void pks_home(struct pks_ui *u, int key)
{
	u->key = key;
	u->rows = u->entered = u->menu = false;
	u->menu_sel = 0;
	u->ask = PKS_ASK_NONE;
}
/* Once a turn while the page is open, after the state's own turns. true: a question or the options closed by themselves */
static inline bool pks_turn(struct pks_ui *u, const struct pks_in *in, uint64_t now)
{
	struct pks_entry e[PKG_SOURCES + 1];
	if (!u->open)
		return false;
	const bool over = u->ask || u->menu;
	const unsigned n = pks_entries(in, e);
	bool there = false;
	for (unsigned i = 0; i < n; i++)
		there |= e[i].key == u->key;
	if (!there && !(pks_ctl & PKS_CTL_ENTRY && u->key != PKS_NOWHERE))
		pks_home(u, pks_nsource(in) || !n ? pks_listed(in) : e[0].key);         /* no source yet, and jobs: the Queue */
	char was[PKG_FILE];
	memcpy(was, u->list.file, sizeof was);
	pks_focus_turn(u, in);
	if (!pks_nrow(u, in))
		pks_home(u, u->key);
	if (u->menu && strcmp(was, u->list.file))
		u->menu = false;
	if (u->ask && !pks_stands(u, in))
		u->ask = PKS_ASK_NONE;
	pkl_turn(&u->place, in->loc, now);
	const uint64_t sig = pks_sig(u, in);
	if (sig != u->sig)
		u->until = now + PKS_SETTLE_NS, u->refused = PKG_R_NONE;
	u->sig = sig;
	return over && !u->ask && !u->menu;
}
/* The page opens on the source the list kept, the focus on the left list. When it closes (`open` false) the owner calls pkg_list_stop and
 * pkg_queue_forget */
static inline void pks_open(struct pks_ui *u, const struct pks_in *in)
{
	memset(u, 0, sizeof *u);
	u->open = true;
	u->key = pks_listed(in);
	pks_turn(u, in, 0);
	u->until = 0;
}

/* ---- the input ---- */

static inline enum pks_ev pks_do(struct pks_ui *u, enum pks_act act, int k, const struct pkg_row *row)
{
	u->act = act;
	u->act_k = k;
	u->act_row = *row;
	return PKS_EV_ACT;
}
static inline enum pks_ev pks_nav_ask(struct pks_ui *u, int dy, bool back, bool ok)
{
	static const enum pks_act act[] = { PKS_NONE, PKS_ADD, PKS_CANCEL, PKS_DELETE };
	if (back || ok) {
		const enum pks_ask ask = u->ask;
		u->ask = PKS_ASK_NONE;
		return ok && !back && u->ask_sel ? pks_do(u, act[ask], u->ask_k, &u->ask_row) : PKS_EV_MOVED;
	}
	const unsigned to = dy > 0 ? 1 : dy < 0 ? 0 : u->ask_sel;
	if (to == u->ask_sel)
		return PKS_EV_NONE;
	u->ask_sel = to;
	return PKS_EV_MOVED;
}
static inline enum pks_ev pks_nav_menu(struct pks_ui *u, const struct pks_in *in, const struct pks_seen *s, int dy, bool back, bool ok)
{
	if (back) {
		u->menu = false;
		return PKS_EV_MOVED;
	}
	if (ok) {
		if (u->menu_sel && pks_delete_no(in, s))
			return PKS_EV_NONE;
		u->menu = false;
		if (u->menu_sel)
			pks_ask_open(u, in, PKS_ASK_DELETE, s);
		else
			pkl_open(&u->place, in->loc);
		return PKS_EV_MOVED;
	}
	const unsigned to = dy > 0 ? 1 : dy < 0 ? 0 : u->menu_sel;
	if (to == u->menu_sel)
		return PKS_EV_NONE;
	u->menu_sel = to;
	return PKS_EV_MOVED;
}
static inline enum pks_ev pks_nav_row(struct pks_ui *u, const struct pks_in *in, const struct pks_seen *s)
{
	switch (s->ok) {
	case PKS_OK_CANCEL:
		pks_ask_open(u, in, PKS_ASK_CANCEL, s);
		return PKS_EV_MOVED;
	case PKS_OK_CHANGE:
		pkl_open(&u->place, in->loc);
		return PKS_EV_MOVED;
	case PKS_OK_ADD:
		return pks_do(u, PKS_ADD, s->k, &s->r);
	case PKS_OK_RETRY:              /* an install as any other: asked by the same rule */
		if (in->q->n && s->r.platform != PKG_P_PS4)
			return pks_do(u, PKS_ADD, s->k, &s->r);
		/* fall through */
	case PKS_OK_ASK:
		pks_ask_open(u, in, PKS_ASK_INSTALL, s);
		return PKS_EV_MOVED;
	default:
		return PKS_EV_NONE;
	}
}
static inline enum pks_ev pks_nav_do(struct pks_ui *u, const struct pks_in *in, uint64_t now, int dx, int dy, bool back, bool ok, bool opt)
{
	struct pks_entry e[PKG_SOURCES + 1];
	struct pks_seen s;
	const bool wait = now < u->until && !(pks_ctl & PKS_CTL_NO_WAIT);
	const unsigned n = pks_nrow(u, in), sel = pks_sel(u);
	if (!u->rows) {
		if (back) {
			u->open = false;
			return PKS_EV_MOVED;
		}
		if (ok || dx > 0) {
			if (!n || (ok && wait))
				return PKS_EV_NONE;
			u->rows = u->entered = true;
			return PKS_EV_MOVED;
		}
		const unsigned ne = pks_entries(in, e);
		int at = 0;
		while (at < (int)ne && e[at].key != u->key)
			at++;
		at += dy < 0 ? -1 : dy > 0 ? 1 : 0;
		if (!dy || at < 0 || at >= (int)ne)
			return PKS_EV_NONE;
		pks_home(u, e[at].key);
		pks_focus_turn(u, in);
		return PKS_EV_MOVED;
	}
	if (ok && wait)
		return PKS_EV_NONE;
	if (u->ask)
		return pks_nav_ask(u, dy, back, ok);
	if (sel >= n)
		return PKS_EV_NONE;
	pks_see(u, in, sel, &s);
	if (u->menu)
		return pks_nav_menu(u, in, &s, dy, back || opt, ok);
	if (back || dx < 0) {
		u->rows = false;
		return PKS_EV_MOVED;
	}
	if (ok)
		return pks_nav_row(u, in, &s);
	if (opt) {
		if (u->key == PKS_QUEUE)
			return PKS_EV_NONE;
		u->menu = true;
		u->menu_sel = 0;
		return PKS_EV_MOVED;
	}
	const int to = (int)sel + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
	if (!dy || to < 0 || to >= (int)n)
		return PKS_EV_NONE;
	if (u->key == PKS_QUEUE) {
		u->jobs.row = (unsigned)to;
		u->jobs.k = in->q->job[to].source;
		memcpy(u->jobs.file, in->q->job[to].file, sizeof u->jobs.file);
	} else {
		pkg_focus_set(&u->list, in->v, (unsigned)to);
	}
	return PKS_EV_MOVED;
}
/* One input on the open page: a direction, Circle, Cross or Options. PKS_EV_ACT: u->act is the owner's to do, then pks_answer */
static inline enum pks_ev pks_nav(struct pks_ui *u, const struct pks_in *in, uint64_t now, int dx, int dy, bool back, bool ok, bool opt)
{
	enum pks_ev ev;
	if (!u->open)
		return PKS_EV_NONE;
	if (pks_turn(u, in, now) && (back || ok || opt || dx || dy))
		return PKS_EV_MOVED;            /* it was for what just closed */
	if (u->place.open) {
		ev = pkl_nav(&u->place, in->loc, now, dx, dy, back, ok);
		if (ev == PKS_EV_ACT)
			u->act = PKS_SET;
		if (u->place.open)
			return ev;
	} else {
		ev = pks_nav_do(u, in, now, dx, dy, back, ok, opt);
	}
	if (ev != PKS_EV_NONE && u->open) {     /* the user's own change: nothing to wait for */
		u->refused = PKG_R_NONE;
		u->sig = pks_sig(u, in);
		u->until = 0;
	}
	return ev;
}
/* what the owner's call answered: pkg_queue_add, pkg_queue_delete, pkg_loc_set. A cancel's no is not said: its job's end comes */
static inline void pks_answer(struct pks_ui *u, const struct pks_in *in, enum pkg_reason r)
{
	if (u->act == PKS_SET) {
		pkl_answer(&u->place, r);
		u->sig = pks_sig(u, in);
	} else if (u->act != PKS_CANCEL) {
		u->refused = r;
	}
}
/* the hints: Cross's word ("": it does nothing), and whether Options has something */
static inline const char *pks_hint(const struct pks_ui *u, const struct pks_in *in)
{
	struct pks_seen s;
	if (u->place.open)
		return pkl_hint(&u->place, in->loc);
	if (!u->rows)
		return pks_nrow(u, in) ? "Select" : "";
	if (u->ask)
		return pks_ask_row(u, u->ask_sel);
	if (pks_sel(u) >= pks_nrow(u, in))
		return "";
	pks_see(u, in, pks_sel(u), &s);
	if (u->menu)
		return !u->menu_sel ? "Open" : pks_delete_no(in, &s) ? "" : "Select";
	switch (s.ok) {
	case PKS_OK_ASK:    return "Install";
	case PKS_OK_ADD:    return "Add to Queue";
	case PKS_OK_RETRY:  return "Try Again";
	case PKS_OK_CHANGE: return "Change Location";
	case PKS_OK_CANCEL: return in->q->job[s.job].remove ? "Cancel Deletion" : "Cancel Installation";
	default:            return "";
	}
}
static inline bool pks_hint_options(const struct pks_ui *u) { return u->rows && !u->ask && !u->menu && !u->place.open && u->key != PKS_QUEUE; }

/* ---- the notifications ---- */

enum pks_mark { PKS_MARK_ICON, PKS_MARK_DOWN, PKS_MARK_WARN, PKS_MARK_USB };    /* the game's picture, the arrow, the warning, the drive */
struct pks_note {
	char head[PKG_FILE];            /* the line over the text; "": the text is a sentence of its own */
	char text[240];
	enum pks_mark mark;
};

/* a name in a sentence of a banner's: 60 bytes at most, as copy_run.h's own lines have it, cut between two characters */
static inline const char *pks_short(const char *name, char out[61])
{
	const size_t l = strlen(name);
	size_t k = l <= 60 ? l : 57;
	while (k < l && k && ((unsigned char)name[k] & 0xc0) == 0x80)
		k--;
	pks_put(out, 61, "%.*s%s", (int)k, name, k < l ? "..." : "");
	return out;
}

/* a file's name in a deletion's end: what comes after it says whether the file is there, and a banner holds about 56 characters. Over 24, its
 * middle goes: the first 10 and the last 11, with the extension */
static inline const char *pks_mid(const char *name, char out[61])
{
	size_t chars = 0, at = 0, a = 0, b = 0;
	for (const char *p = name; *p; p++)
		chars += ((unsigned char)*p & 0xc0) != 0x80;
	if (chars <= 24 || pks_ctl2 & PKS_CTL2_MID)
		return pks_short(name, out);
	for (const char *p = name; *p; p++) {
		if (((unsigned char)*p & 0xc0) == 0x80)
			continue;
		if (at == 10)
			a = (size_t)(p - name);
		if (at == chars - 11)
			b = (size_t)(p - name);
		at++;
	}
	pks_put(out, 61, "%.*s...%s", (int)a, name, name + b);
	return out;
}

static inline void pks_note_failed(const struct pkg_queue_job *j, char *out, size_t n)
{
	char w[48];
	pks_where(j->target, false, w, sizeof w);
	switch (j->reason == PKG_R_CHANGED && pks_ctl2 & PKS_CTL2_CHANGED ? PKG_R_IO : j->reason) {
	case PKG_R_STORE:       pks_put(out, n, "it is a PlayStation Store package"); break;
	case PKG_R_ENCRYPTED:   pks_put(out, n, "Ariel cannot open the package"); break;
	case PKG_R_DAMAGED:     pks_put(out, n, "the package is damaged or incomplete"); break;
	case PKG_R_SPLIT:       pks_put(out, n, "it is one part of a split package"); break;
	case PKG_R_UNKNOWN:     pks_put(out, n, "it is not a package Ariel knows"); break;
	case PKG_R_NOT_A_TITLE: pks_put(out, n, "no game in it that Ariel can start"); break;
	case PKG_R_UPDATE:      pks_put(out, n, "Ariel cannot install updates yet"); break;
	case PKG_R_ADDON:       pks_put(out, n, "Ariel cannot install add-ons yet"); break;
	case PKG_R_INSTALLED:   pks_put(out, n, "it is already installed"); break;
	case PKG_R_NO_SPACE:    pks_put(out, n, "not enough space on %s", w); break;
	case PKG_R_LOCATION:    pks_put(out, n, "%s is not connected or does not answer", w); break;
	case PKG_R_FAT32:       pks_put(out, n, "%s is FAT32, and the file too large for it", w); break;
	case PKG_R_READ_ONLY:   pks_put(out, n, "%s cannot be written", w); break;
	case PKG_R_SOURCE:      pks_put(out, n, "%s was removed", pks_source(j->source, false, w, sizeof w)); break;
	case PKG_R_BUSY:        pks_put(out, n, "another task is running"); break;
	case PKG_R_CHANGED:     pks_put(out, n, "its file was removed or changed"); break;
	default:                pks_put(out, n, "a read or write error (io %d)", j->io); break;
	}
}
/* a job's end, as pkg_queue_turn gave it; false: it did not end */
static inline bool pks_note_end(const struct pkg_queue_job *j, struct pks_note *o)
{
	char w[100], a[61], to[48], from[48];
	memset(o, 0, sizeof *o);
	if (j->state != PKG_JOB_DONE && j->state != PKG_JOB_CANCELLED && j->state != PKG_JOB_FAILED)
		return false;
	if (j->remove)
		pks_text(j->file, sizeof j->file, o->head, sizeof o->head);
	else
		pks_name(j->name, j->file, o->head, sizeof o->head);
	if (j->remove)
		pks_mid(o->head, a);
	else
		pks_short(o->head, a);
	pks_where(j->target, false, to, sizeof to);
	pks_source(j->source, false, from, sizeof from);
	o->mark = j->state == PKG_JOB_FAILED ? PKS_MARK_WARN : j->state == PKG_JOB_DONE && !j->remove ? PKS_MARK_ICON : PKS_MARK_DOWN;
	/* done, and its drive not closed: what the user must do is said in place of the good end */
	if (j->state == PKG_JOB_DONE && j->win.at != COPY_WIN_NONE && !(pks_ctl2 & PKS_CTL2_WIN) &&
	    copy_window_text(j->remove ? COPY_OP_DELETE_PACKAGE : COPY_OP_INSTALL, &j->win, a, to, from, o->text, sizeof o->text)) {
		o->head[0] = 0;
		o->mark = PKS_MARK_WARN;
	} else if (j->remove) {
		pks_delete_text(j->state, a, j->source, (enum pkg_reason)j->reason, j->io, j->maybe, o->text, sizeof o->text);
		o->head[0] = 0;
	} else if (j->state == PKG_JOB_DONE) {
		pks_put(o->text, sizeof o->text, "Installed on %s", to);
	} else if (j->state == PKG_JOB_CANCELLED) {
		pks_put(o->text, sizeof o->text, "Installation cancelled: nothing was kept");
	} else if (j->maybe && !(pks_ctl & PKS_CTL_MAYBE)) {
		pks_put(o->text, sizeof o->text, "Interrupted at its end: look in the Library");
	} else {
		pks_note_failed(j, w, sizeof w);
		pks_put(o->text, sizeof o->text, "Not installed: %s", w);
	}
	return true;
}
/* a USB drive that was connected, k as pkg_view.at; titles: the library's on it. With both, one sentence and no path. false: it has no package, or it
 * was not counted yet */
static inline bool pks_note_drive(int k, unsigned titles, const struct pkg_count *c, struct pks_note *o)
{
	char a[48], w[48];
	memset(o, 0, sizeof *o);
	if (!c->known || !c->n || k == PKG_CONSOLE)
		return false;
	pks_packages(c->n, c->more, a, sizeof a);
	pks_source(k, false, w, sizeof w);
	o->mark = PKS_MARK_USB;
	if (titles && !(pks_ctl2 & PKS_CTL2_BOTH)) {
		a[0] = (char)(a[0] == 'M' ? 'm' : a[0]);        /* "More than", inside the sentence */
		pks_put(o->text, sizeof o->text, "%u game%s and %s on %s", titles, titles == 1 ? "" : "s", a, w);
		return true;
	}
	pks_put(o->head, sizeof o->head, "%s on %s", a, w);
	pks_put(o->text, sizeof o->text, PKS_PATH_BAR);
	return true;
}

/* a note into the store: its head as the entry's own title line. id: the installed game's, whose picture and name the library gives */
static inline uint32_t pks_note_post(struct notif_store *s, const struct pks_note *o, unsigned type, const char *id, uint64_t now)
{
	char head[61], text[NOTIF_TEXT_MAX];
	const bool warn = o->mark == PKS_MARK_WARN, icon = o->mark == PKS_MARK_ICON;
	pks_put(text, sizeof text, "%s", o->text);
	const uint32_t n = notif_post(s, type, warn ? NOTIF_ERROR : NOTIF_RESULT, 0, icon ? id : NULL, pks_short(o->head, head), text, now);
	notif_mark(s, n, warn && !(pks_ctl2 & PKS_CTL2_WARN) ? NOTIF_M_WARN : icon ? NOTIF_M_ICON : o->mark == PKS_MARK_USB && head[0] ? NOTIF_M_LEAD : NOTIF_M_TYPE);
	return n;
}

#endif /* ARIEL_LAUNCHER_PKG_SCREEN_H */
