/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer in the launcher: the list (pkg_list.h), the queue (pkg_queue.h) and the Installation Location
 * (pkg_place.h) as one thing that launcher.c turns and the page asks. No drawing, no input, no page. Header-only, CPU only; shell/pkg_wire_test.
 *
 * When each call is made. launcher.c's:
 *   pkg_wire_open     at the start, once, after slow_open; with the default library alone (without it `on` stays false and every call does nothing)
 *   pkg_wire_drives   once a turn, right after slow_turn (drives_turn): the location, then the list. l->v is remade: rows with no job's state yet
 *   pkg_wire_turn     once a turn, right after copy_turn (it has the copy_poll of the shared run), before anything that can start another run
 *                     there (copy_wait_go, the start's sweep): the queue, then the shown rows marked. Returns the job that ended, once
 *   pkg_wire_title    before a title starts, as the running copy is paused (copy_pause_at, COPY_PEV_SPAWN)
 *   pkg_wire_stop     at the launcher's stop, before the title's close (copy_stop_begin). Nothing of it is waited for; the run has its SIGTERM
 *                     from there, as a copy
 * the page's, all on the menu's thread, after pkg_wire_turn (the input and the drawing come after it):
 *   pkg_wire_page_open, pkg_wire_page_close    as the page opens and closes. Closed, no row says how its last job failed
 *   pkg_wire_view, pkg_wire_silent             once a turn, to draw. Good until the next turn's pkg_wire_drives
 *   pkg_wire_install, _delete, _cancel, _place on an answer: at once PKG_R_NONE, accepted, or why not. No file is looked at (_place writes the setting)
 *   pkg_wire_row_text, pkg_wire_delete_text    with that reason, or a refused row's own
 *   and of the headers below: pkg_list_show(&w->list, i) for another source, pkg_list_icon, pkg_focus_*; w->q.job[0 .. n - 1] the jobs;
 *   w->loc.view the choices
 *
 *   rows      the view's rows are the list's own copy (pkg_list.row), made anew by pkg_wire_drives. pkg_wire_turn marks them where they are, once
 *             for each time they are made, and only with the page open: no second copy
 *   hold      nothing of the queue starts while one of struct pkg_wire_now is so. What runs goes on
 *   a title   open, on the screen or behind Home, or its launch screen up: no job of the list or of the location begins, one under way is told to
 *             end, and the queue holds. The rows are let go as it starts; until it has ended the view has its sources and no row, `known` false,
 *             and the location is as it was last read. Then all is read again: a source's `count` is `known` anew, which is no new drive (that is
 *             slow_store.gen)
 *   the SSD   an install there takes it off and puts it back at both ends (ext1-write), so it is one of ssd_guard.h's runs: its readers are told to
 *             stop first, and the job waits, `queued`, until none is left. One that does not answer is not cleared: the queue refuses the job
 *   texts     the contract's, sections 5 and 6, the same for the notification and for the page. The one name in a line is cut, never inside a letter,
 *             so that the line fits NOTIF_TEXT_MAX
 */
#ifndef ARIEL_LAUNCHER_PKG_WIRE_H
#define ARIEL_LAUNCHER_PKG_WIRE_H

#include "notify.h"
#include "pkg_place.h"
#include "ssd_guard.h"

#define PKG_WIRE_ICON PKG_ICON_SIDE     /* the rows' pictures, pixels a side: the drawing's to choose, PKG_ICON_SIDE at most, never while it runs */
#define PKG_WIRE_NAME 121u              /* a name in the launcher's own lines (copy_run.h's cut, "%.120s") */

/* the tests' controls (pkg_wire.ctl), each a rule left out; 0 in the launcher. Bits 0 to 7: one of pkg_wire_now's, in its order */
enum {
	PKG_WCTL_HOLD = 1u << 0,
	PKG_WCTL_FREE = 1u << 8,        /* a title starts: the list kept, its jobs going */
	PKG_WCTL_UNDER = 1u << 9,       /* jobs begun under a title */
	PKG_WCTL_CLOSE = 1u << 10,      /* the page closed: nothing told */
	PKG_WCTL_MARK = 1u << 11,       /* the rows not marked */
	PKG_WCTL_TWICE = 1u << 12,      /* an end told again */
	PKG_WCTL_SSD = 1u << 13,        /* the SSD's readers not told to stop */
	PKG_WCTL_ASK = 1u << 14,        /* a deletion taken while an answer of Storage waits */
	PKG_WCTL_CUT = 1u << 15,        /* names not cut */
	PKG_WCTL_STOP = 1u << 16,       /* the launcher's stop not told */
	PKG_WCTL_NAME = 1u << 17,       /* a deletion called by its title's name */
};

struct pkg_wire_now {
	bool stop;                      /* the launcher is told to end */
	bool title;                     /* a title is open, or its launch screen is up */
	bool report;                    /* the error report is being saved */
	bool ask;                       /* an answer of Storage waits (copy_wait.h) */
	bool told;                      /* a delete's end is not told yet (copy_run.h copy_hold) */
	bool sweep;                     /* the start's sweep was not started yet */
	bool update;                    /* the system is being installed (update_run.h upd_holds) */
	bool library;                   /* the library is still being read after a run's end */
};
struct pkg_wire_cfg {
	struct slow_io *io;
	struct copy_run *run;           /* the launcher's one */
	const char *prog, *root;        /* ariel_copy, and its --root. All kept by the caller, but dir */
	const char *dir;                /* the user's settings' folder */
	bool (*installed)(const void *ctx, const char *id);     /* the library now has a title of this id */
	const void *ctx;
	struct ssd_win *ssd;
	bool (*clear)(void);            /* the SSD's readers told to stop (ssd_guard.h ssd_clear); true: none is left */
};
struct pkg_wire {
	bool on;
	struct pkg_wire_cfg c;
	struct pkg_list list;
	struct pkg_queue q;
	struct pkg_loc loc;
	struct pkg_wire_now now;        /* the last turn's */
	bool open;                      /* the page is */
	bool stopped;
	bool clears;                    /* job[0] waits for the SSD's readers */
	bool began;                     /* job[0] was started in this turn */
	unsigned ctl;
};

/* ---- the texts ---- */

struct pkg_words {
	enum pkg_job_state state;       /* PKG_JOB_DONE, _CANCELLED, _FAILED: a job's end; PKG_JOB_NONE: a row's reason, or why a request was refused */
	enum pkg_reason reason;
	bool remove, maybe;
	int io;
	const char *name, *source, *location;   /* name: the row's; the file's with remove */
	unsigned long long needed, free;
};
/* as Storage writes a size, and below 1 GB as the Information sheet does */
static inline void pkg_size_text(unsigned long long b, char *out, size_t n)
{
	if (b >= 1000000000ull || !b)
		set_gb_short(b, out, n);
	else
		snprintf(out, n, "%.1f %s", (double)b / (b >= 1000000ull ? 1e6 : 1e3), b >= 1000000ull ? "MB" : "KB");
}
static inline int pkg_words_make(const struct pkg_words *w, const char *name, char *out, size_t n)
{
	char a[24], b[24];
	if (w->remove) {
		if (w->state == PKG_JOB_DONE)
			return snprintf(out, n, "%s deleted from %s", name, w->source);
		if (w->state == PKG_JOB_CANCELLED)
			return snprintf(out, n, "%s was not deleted.", name);
		if (w->maybe)
			return snprintf(out, n, "Deleting %s did not finish. Look in the list: it may still be there.", name);
		switch (w->reason) {
		case PKG_R_CHANGED:   return snprintf(out, n, "%s was not deleted: it was removed or changed.", name);
		case PKG_R_READ_ONLY: return snprintf(out, n, "%s was not deleted: %s cannot be written.", name, w->source);
		case PKG_R_SOURCE:    return snprintf(out, n, "%s was not deleted: %s is not connected or does not answer.", name, w->source);
		case PKG_R_BUSY:      return snprintf(out, n, "%s was not deleted: another task is running. Try again when it ends.", name);
		default:              return snprintf(out, n, "%s was not deleted: a read or write error (io %d).", name, w->io);
		}
	}
	if (w->state == PKG_JOB_DONE)
		return snprintf(out, n, "%s installed on %s", name, w->location);
	if (w->state == PKG_JOB_CANCELLED)
		return snprintf(out, n, "Installation cancelled: nothing was kept");
	if (w->maybe)
		return snprintf(out, n, "The installation was cut at its end. Look in the library: %s may be there.", name);
	switch (w->reason) {
	case PKG_R_STORE:       return snprintf(out, n, "This is a PlayStation Store package. Ariel cannot install it.");
	case PKG_R_ENCRYPTED:   return snprintf(out, n, "Ariel cannot open this package. It may be a store package or be damaged.");
	case PKG_R_DAMAGED:     return snprintf(out, n, "This package is damaged or incomplete. Nothing was installed.");
	case PKG_R_SPLIT:       return snprintf(out, n, "This is one part of a package split into several files. Ariel cannot install it.");
	case PKG_R_UNKNOWN:     return snprintf(out, n, "This file is not a package Ariel knows.");
	case PKG_R_NOT_A_TITLE: return snprintf(out, n, "There is no game in this file that Ariel can start.");
	case PKG_R_UPDATE:      return snprintf(out, n, "This is an update. Ariel cannot install updates yet.");
	case PKG_R_ADDON:       return snprintf(out, n, "This is an add-on. Ariel cannot install add-ons yet.");
	case PKG_R_INSTALLED:   return snprintf(out, n, "%s is already installed.", name);
	case PKG_R_NO_SPACE:
		pkg_size_text(w->needed, a, sizeof a), pkg_size_text(w->free, b, sizeof b);
		return snprintf(out, n, "Not enough space on %s: %s needed, %s free.", w->location, a, b);
	case PKG_R_LOCATION:    return snprintf(out, n, "%s is not connected. Connect it or change the Installation Location.", w->location);
	case PKG_R_FAT32:       return snprintf(out, n, "%s is FAT32: it cannot hold a file of 4 GB or more.", w->location);
	case PKG_R_READ_ONLY:   return snprintf(out, n, "%s cannot be written.", w->location);
	case PKG_R_SOURCE:      return snprintf(out, n, "%s was removed: the installation stopped. Nothing was installed.", w->source);
	case PKG_R_CHANGED:     return snprintf(out, n, "%s was not installed: its file was removed or changed.", name);
	case PKG_R_BUSY:        return snprintf(out, n, "Another task is running. Try again when it ends.");
	default:
		return snprintf(out, n, w->state == PKG_JOB_FAILED ? "The installation stopped: a read or write error (io %d). Nothing was installed."
		                                                   : "This package could not be read (io %d).", w->io);
	}
}
static inline void pkg_words_text(const struct pkg_words *w, char *out, size_t n, unsigned ctl)
{
	char name[PKG_FILE];
	const size_t bare = (size_t)pkg_words_make(w, "", out, n), room = bare < n ? n - bare : 1;
	pkg_text(name, room < sizeof name && !(ctl & PKG_WCTL_CUT) ? room : sizeof name, w->name);
	pkg_words_make(w, name, out, n);
}
/* a source, pkg_view.at's number, as section 2 names it */
static inline const char *pkg_source_name(int source, char *out, size_t n)
{
	if (source != PKG_CONSOLE)
		return slow_name(source, out, n);
	snprintf(out, n, "Console storage");
	return out;
}
/* what a job is called: its title, a deletion's file */
static inline const char *pkg_job_name(const struct pkg_queue_job *j, unsigned ctl) { return j->remove && !(ctl & PKG_WCTL_NAME) ? j->file : j->name; }
/* the notification of a job that ended */
static inline void pkg_end_text(const struct pkg_queue_job *j, char *out, size_t n, unsigned ctl)
{
	char source[32], name[61];      /* copy_window_text's own cut, here never inside a letter */
	const struct pkg_words w = { .state = j->state, .reason = (enum pkg_reason)j->reason, .remove = j->remove, .maybe = j->maybe, .io = j->io,
	                             .name = j->remove ? j->file : j->name, .source = pkg_source_name(j->source, source, sizeof source),
	                             .location = j->location, .needed = j->needed, .free = j->free };
	pkg_text(name, sizeof name, w.name);
	if (j->state != PKG_JOB_DONE ||
	    !copy_window_text(j->remove ? COPY_OP_DELETE_PACKAGE : COPY_OP_INSTALL, &j->win, name, j->location, source, out, n))
		pkg_words_text(&w, out, n, ctl);
}

/* ---- launcher.c's: when, above ---- */

static inline void pkg_wire_open(struct pkg_wire *w, const struct pkg_wire_cfg *c, unsigned ctl)
{
	memset(w, 0, sizeof *w);
	w->c = *c;
	w->ctl = ctl;
	w->list.cfg = (struct pkg_look_cfg){ .prog = PKG_CHECK_PROG, .side = PKG_WIRE_ICON };   /* ariel_copy's own default, g_pkgc */
	w->list.installed = w->q.installed = c->installed;
	w->list.ctx = w->q.ctx = c->ctx;
	w->q.prog = c->prog, w->q.root = c->root;
	w->q.list = &w->list;
	pkg_loc_open(&w->loc, c->io, c->root, c->dir, c->run, 0);
	pkg_view_make(&w->list);
	w->on = true;
}

/* a job under way told to end */
static inline void pkg_wire_quiet(struct pkg_wire *w)
{
	pkg_job_stop(&w->list);
	if (w->loc.task.j)
		atomic_store(&w->loc.task.j->stop, true);
}
/* title: pkg_wire_now's */
static inline void pkg_wire_drives(struct pkg_wire *w, uint64_t now, bool title)
{
	if (!w->on)
		return;
	if ((title || w->stopped) && !(w->ctl & PKG_WCTL_UNDER)) {      /* the drives that came and went alone: no file, no new job */
		pkg_wire_quiet(w);
		pkg_list_take(&w->list, w->c.io);
		pkg_view_make(&w->list);
		pkg_loc_make(&w->loc, w->c.io);
		return;
	}
	pkg_loc_turn(&w->loc, w->c.io, now);
	if (w->open)
		pkg_list_turn(&w->list, w->c.io, now);
	else
		pkg_list_closed_turn(&w->list, w->c.io);
}

static inline bool pkg_wire_holds(const struct pkg_wire_now *n, unsigned ctl)
{
	const bool h[] = { n->stop, n->title, n->report, n->ask, n->told, n->sweep, n->update, n->library };
	bool hold = false;
	for (unsigned i = 0; i < sizeof h / sizeof *h; i++)
		hold |= h[i] && !(ctl & PKG_WCTL_HOLD << i);
	return hold;
}
/* the next job goes to the internal SSD, and may begin */
static inline bool pkg_wire_to_ssd(const struct pkg_wire *w)
{
	return w->q.n && !w->q.runs && w->c.run->at != COPY_RUNNING && pkg_target_key(w->q.job[0].target) == SLOW_SSD &&
	       w->c.io->s[SLOW_SSD].mounted && !slow_silent(w->c.io, SLOW_SSD) && !(w->ctl & PKG_WCTL_SSD);
}
static inline const struct pkg_queue_job *pkg_wire_turn(struct pkg_wire *w, const struct pkg_wire_now *now)
{
	if (!w->on)
		return NULL;
	const bool ran = w->q.runs;
	bool hold = pkg_wire_holds(now, w->ctl) || w->stopped;
	w->now = *now;
	if (!hold && pkg_wire_to_ssd(w)) {
		if (!w->clears || !w->c.ssd->install)   /* an answer of Storage that came and went took the window */
			*w->c.ssd = (struct ssd_win){ .on = true, .install = true };
		w->clears = true;
		hold = !w->c.clear();
	} else if (w->clears) {
		w->clears = false;
		if (!now->ask)                  /* else the window is that answer's by now */
			w->c.ssd->clearing = false;
	}
	const struct pkg_queue_job *e = pkg_queue_turn(&w->q, w->c.run, w->c.io, hold);
	w->began = w->q.runs && !ran;
	if (w->began) {
		w->clears = false;
		*w->c.ssd = (struct ssd_win){ .on = pkg_target_key(w->q.job[0].target) == SLOW_SSD, .install = true };
	}
	for (unsigned i = 0; w->open && i < w->list.v.nrow && !(w->ctl & PKG_WCTL_MARK); i++)
		pkg_queue_mark(&w->q, &w->list.row[i], w->list.v.at[w->list.v.source]);
	return !e && w->ctl & PKG_WCTL_TWICE && w->q.last.state ? &w->q.last : e;
}

static inline void pkg_wire_title(struct pkg_wire *w)
{
	if (!w->on || w->ctl & PKG_WCTL_FREE)
		return;
	pkg_wire_quiet(w);
	pkg_list_free(&w->list);
}
static inline void pkg_wire_stop(struct pkg_wire *w)
{
	if (!w->on || w->ctl & PKG_WCTL_STOP)
		return;
	w->stopped = true;
	pkg_wire_quiet(w);
}

/* The shared run is a job of the queue, going or just ended: no title's copy, so nothing of the last title is shown for it */
static inline bool pkg_wire_run(const struct copy_run *r)
{
	return r->at != COPY_IDLE && (r->op == COPY_OP_INSTALL || r->op == COPY_OP_DELETE_PACKAGE);
}
/* of job[0], as it begins: what the launcher's lines and its refusals call it, and whether it opens a drive's write window */
static inline void pkg_wire_name(const struct pkg_wire *w, char *out, size_t n)
{
	pkg_text(out, n < PKG_WIRE_NAME ? n : PKG_WIRE_NAME, w->q.n ? pkg_job_name(&w->q.job[0], w->ctl) : "");
}
static inline bool pkg_wire_writes(const struct pkg_wire *w)
{
	const struct pkg_queue_job *const j = &w->q.job[0];
	return copy_writes_drive(j->remove ? COPY_OP_DELETE_PACKAGE : COPY_OP_INSTALL, j->target, j->source != PKG_CONSOLE);
}
/* what the failed runs' log calls a job: its title's id, else its file */
static inline const char *pkg_wire_log_id(const struct pkg_queue_job *j) { return j->id[0] ? j->id : j->file; }

/* ---- the page's: when, above ---- */

static inline void pkg_wire_page_open(struct pkg_wire *w) { w->open = w->on; }
static inline void pkg_wire_page_close(struct pkg_wire *w)
{
	if (!w->open)
		return;
	w->open = false;
	if (w->ctl & PKG_WCTL_CLOSE)
		return;
	pkg_list_stop(&w->list);
	pkg_queue_forget(&w->q);
}
static inline const struct pkg_view *pkg_wire_view(const struct pkg_wire *w) { return &w->list.v; }
/* the first of the running job's drives that does not answer (slow_name), SLOW_NONE: none, or it is paused */
static inline int pkg_wire_silent(const struct pkg_wire *w)
{
	const unsigned m = w->on && w->q.runs && !copy_paused(w->c.run) ? pkg_queue_stores(&w->q) : 0;
	for (int k = 0; k < SLOW_N; k++)
		if (m >> k & 1u && slow_silent(w->c.io, k))
			return k;
	return SLOW_NONE;
}

/* row: a copy of the whole row, made when the question opened (the view's are made anew each turn); source: pkg_view.at's number then */
static inline enum pkg_reason pkg_wire_install(struct pkg_wire *w, const struct pkg_row *row, int source)
{
	return !w->on || w->stopped ? PKG_R_BUSY : pkg_queue_add(&w->q, w->c.io, row, source, &w->loc.view.now);
}
static inline enum pkg_reason pkg_wire_delete(struct pkg_wire *w, const struct pkg_row *row, int source)
{
	if (!w->on || w->stopped || (w->now.ask && !(w->ctl & PKG_WCTL_ASK)))
		return PKG_R_BUSY;
	return pkg_queue_delete(&w->q, w->c.run, w->c.io, row, source);
}
/* PKG_R_BUSY: it cannot be, now (it finishes, or is a deletion that runs), or it is over. No text of the contract is for that */
static inline enum pkg_reason pkg_wire_cancel(struct pkg_wire *w, int source, const char *file)
{
	return w->on && pkg_queue_cancel(&w->q, w->c.run, source, file) ? PKG_R_NONE : PKG_R_BUSY;
}
/* p: one of loc.view.choice as it was drawn. PKG_R_IO: not written; the contract has no text for it */
static inline enum pkg_reason pkg_wire_place(struct pkg_wire *w, const struct pkg_place *p)
{
	return !w->on || w->stopped ? PKG_R_BUSY : pkg_loc_set(&w->loc, w->c.io, *p);
}

/* why this row is not installed: pkg_wire_install's answer, or the row's own (pkg_row.reason; PKG_R_INSTALLED for `installed`) */
static inline void pkg_wire_row_text(const struct pkg_wire *w, const struct pkg_row *row, int source, enum pkg_reason reason, char *out, size_t n)
{
	char s[32];
	const struct pkg_place *const p = &w->loc.view.now;
	const struct pkg_words t = { .reason = reason, .io = row->io, .name = row->name, .source = pkg_source_name(source, s, sizeof s),
	                             .location = p->name, .needed = row->size + pkg_queue_needed(&w->q, p), .free = p->free };
	pkg_words_text(&t, out, n, w->ctl);
}
/* pkg_wire_delete's answer */
static inline void pkg_wire_delete_text(const struct pkg_wire *w, const struct pkg_row *row, int source, enum pkg_reason reason, char *out, size_t n)
{
	char s[32];
	const struct pkg_words t = { .reason = reason, .remove = true, .name = row->file, .source = pkg_source_name(source, s, sizeof s) };
	pkg_words_text(&t, out, n, w->ctl);
}

#endif /* ARIEL_LAUNCHER_PKG_WIRE_H */
