/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the library read off the menu thread: the homebrew roots' scans (register.h), the library's signature,
 * its titles and their atlas (library.h) in one job (slow_io.h). Header-only, CPU only; used by launcher.c and
 * shell/slow_drive_test.
 *
 * The menu thread keeps the scheduler (reg_sched) and only looks, once a turn (look_turn), whether something is to be
 * done: the folder watches have an event (poll(2), no file), a scan is due, or the launcher asked (look_ask). Then a job
 * starts with copies of all it needs; its result is taken on a later turn and adopted by the launcher as a whole, so the
 * menu never sees half a library. A scan that is due is booked as done when it starts: what changes meanwhile books
 * its own.
 *
 * A storage that does not answer (slow_io.h) is left out: its registrations stay, its titles are listed as they were
 * read before (lib_title.kept), it is no change of the signature, and its roots are scanned, and the library read, once
 * it answers. A job that had to be left behind is asked for again at once, without that storage.
 */
#ifndef ARIEL_LAUNCHER_LIB_LOOK_H
#define ARIEL_LAUNCHER_LIB_LOOK_H

#include "library.h"
#include "register.h"
#include "slow_io.h"
#include "usb_reg.h"

struct lib_look {
	struct slow_job j;
	/* what it is to do */
	const struct reg_cfg *c;        /* NULL: no homebrew roots (--games) */
	bool drain, want, any;          /* the watches' events; the library, read again when it changed (any: in any case) */
	enum reg_due due;
	unsigned root;
	bool verbose;
	uint64_t now;                   /* the scheduler's, as it started */
	struct reg_watch w;
	char games[PATH_MAX], ssd[PATH_MAX];
	bool list;                      /* the titles can be run ("game =" in titles.conf); else none is listed */
	struct lib_geom geom;
	unsigned min_tiles;
	uint64_t sig;
	struct lib_sigs sigs;
	unsigned nold;
	struct lib_title old[LIB_MAX_TITLES];   /* the library now (folder, dir, name, id, version, at) */
	struct usb_seen seen;
	/* what it found */
	struct reg_sched ev;            /* the events' visits, at now + the wait or at now */
	struct reg_res res;
	bool read;                      /* lib, atlas, sig, sigs are a new library */
	bool nomem;
	int found;                      /* the titles there, listed or not (list) */
	int n;
	struct lib_title lib[LIB_MAX_TITLES];
	struct lib_atlas atlas;
};

struct look {
	struct slow_io *io;
	struct slow_task task;
	struct reg_live *live;          /* the scheduler (NULL: none; the watches' list is replaced by each job's) */
	const struct reg_cfg *c;
	struct usb_reg *usb;
	struct lib_geom geom;
	unsigned min_tiles;
	const char *games, *ssd;
	bool list;
	uint64_t sig;
	struct lib_sigs sigs;
	/* asked for, not started: a full scan (a copy's end: its registrations are no "installed" event), the library read
	 * again when it changed, or in any case */
	bool full, lib, any;
	bool g_full, g_lib, g_any, g_drain;     /* the same of the job that runs: asked again when it is left behind */
	enum reg_due g_due;
	unsigned g_root;
	unsigned fails;                 /* jobs that could not start, in a row */
	unsigned nwas;
	struct lib_title was[LIB_MAX_TITLES];   /* the library now, as the last adopted job read it (no covers) */
	unsigned owed;                  /* the storages a job could not read: looked at once they answer */
	unsigned ctl;
};
enum { LOOK_CTL_DROP_SILENT = 1u << 0 };        /* control: the titles of a storage that does not answer are not kept */

static inline void lib_look_drop(struct slow_job *j)
{
	struct lib_look *l = (struct lib_look *)j;
	for (int i = 0; i < l->n; i++)
		lib_cover_free(&l->lib[i]);
	free(l->atlas.rgba);
	free(l);
}

static inline void lib_look_run(struct slow_job *j)
{
	struct lib_look *l = (struct lib_look *)j;
	if (l->c && l->drain)
		reg_watch_drain(&l->w, l->c, &l->ev, l->now);
	slow_off();
	if (l->c && l->due == REG_DUE_FULL && !slow_over()) {
		reg_scan(l->c, l->verbose, &l->res);
		reg_watch_sync(&l->w, l->c);
	} else if (l->c && l->due == REG_DUE_ROOT && !slow_over())
		reg_scan_root(l->c, l->root, true, &l->res);
	slow_off();
	if (!l->want || slow_over() || (!l->games[0] && !l->any))
		return;
	struct lib_sigs sigs;
	sigs.n = 0;
	const uint64_t sig = l->games[0] ? lib_signature_keep(l->games, &l->sigs, &sigs) : 0;
	bool moved = false;
	for (unsigned k = 0; k < l->nold && !moved && !slow_over(); k++)
		if (place_moved(&l->old[k].at, l->old[k].dir, l->ssd)) {
			printf("[library] %s: not the folder read before\n", l->old[k].dir);
			moved = true;
		}
	slow_off();
	if (slow_over() || (!l->any && !l->res.n && !moved && sig == l->sig))
		return;
	l->sig = sig;
	l->sigs = sigs;
	l->n = l->games[0] ? lib_scan_keep(l->games, &l->geom, l->lib, LIB_MAX_TITLES, l->old, l->nold) : 0;
	slow_off();
	if (l->n < 0)
		l->n = 0;
	l->found = l->n;
	if (l->n && !l->list) {
		for (int i = 0; i < l->n; i++)
			lib_cover_free(&l->lib[i]);
		l->n = 0;
	}
	if (slow_over())
		return;
	l->nomem = lib_atlas_build_min(&l->atlas, &l->geom, l->lib, (unsigned)l->n, l->min_tiles) != 0;
	l->read = true;
}

/* The library to be read again when it changed (any: whatever its signature says), after a full scan when full. */
static inline void look_ask(struct look *k, bool full, bool any)
{
	k->lib = true;
	k->full |= full;
	k->any |= any;
}
static inline bool look_busy(const struct look *k) { return k->task.j != NULL; }

/* The roots of the storages in mask are due now. */
static inline void look_roots(struct look *k, unsigned mask, uint64_t now)
{
	for (unsigned r = 0; k->live && r < k->c->nroots; r++) {
		const int s = slow_key_text("", k->c->roots[r]);
		if (s >= 0 && (mask >> s & 1u))
			reg_sched_change(&k->live->s, k->c, r, now, true);
	}
}

/* news: slow_news, the storages whose state changed. What was left undone there is done once they answer. */
static inline void look_news(struct look *k, unsigned news, uint64_t now)
{
	const unsigned pay = news & k->owed & ~atomic_load(&k->io->set.silent);
	if (!pay)
		return;
	k->owed &= ~pay;
	look_roots(k, pay, now);
	look_ask(k, false, true);
}

/* The job's library is the launcher's now (taken false: the launcher kept its old one, and this one is not read again
 * until it changes). */
static inline void look_adopted(struct look *k, const struct lib_look *l, bool taken)
{
	k->sig = l->sig;
	k->sigs = l->sigs;
	if (!taken)
		return;
	k->nwas = (unsigned)l->n;
	memcpy(k->was, l->lib, sizeof k->was[0] * k->nwas);
	for (unsigned i = 0; i < k->nwas; i++) {
		struct lib_title *t = &k->was[i];
		t->cover = t->large = t->grid = t->lift = t->page = t->store = NULL;
		t->kept = 0;
	}
}

/* One turn. front: a title is on the screen (its folders are registered, the library is read when it is left); title: one
 * is open, behind Home too (no full resync); hold: nothing may be read now (the internal SSD is written: ssd_guard.h).
 * A job that ended is returned, to be adopted (look_adopted) and dropped (lib_look_drop); its watches and its visits
 * are taken here. */
static inline struct lib_look *look_turn(struct look *k, uint64_t now, bool front, bool title, bool hold)
{
	struct reg_live *v = k->live;
	if (slow_lost(&k->task)) {              /* left behind: again, without the storage that does not answer */
		k->full |= k->g_full;
		k->lib |= k->g_lib;
		k->any |= k->g_any;
		k->owed |= atomic_load(&k->io->set.silent);
		for (unsigned r = 0; v && k->g_drain && r < k->c->nroots; r++)  /* the events it took are not known */
			reg_sched_change(&v->s, k->c, r, now, false);
		if (v && (k->g_drain || k->g_due == REG_DUE_FULL))
			v->s.full_at = now;
		else if (v && k->g_due == REG_DUE_ROOT)
			reg_sched_change(&v->s, k->c, k->g_root, now, true);
	}
	struct lib_look *l = (struct lib_look *)slow_take(&k->task);
	if (l) {
		const unsigned not_read = l->j.refused | l->j.failed;
		k->owed |= not_read;
		slow_ask_all(k->io, l->j.failed);
		if (v) {
			v->w = l->w;
			for (unsigned i = 0; i < l->ev.nvisits; i++)
				reg_sched_change(&v->s, k->c, l->ev.agenda[i].root, l->now, l->ev.agenda[i].at <= l->now);
			if (l->res.unstable)
				reg_sched_again(&v->s, k->c, l->due, l->root, l->now);
		}
		if (k->usb)
			usb_reg_ended(k->usb, l->due, l->root, l->res.n, &l->seen, not_read);
		return l;
	}
	if (hold || k->task.j)
		return NULL;
	struct pollfd p = { .fd = v ? v->w.fd : -1, .events = POLLIN };
	const bool drain = v && p.fd >= 0 && poll(&p, 1, 0) > 0;
	unsigned root = 0;
	enum reg_due due = REG_DUE_NONE;
	if (v) {
		reg_sched_title(&v->s, title, now);
		due = reg_sched_due(&v->s, k->c->nroots, now, &root);
	}
	const bool full = k->full && !front;
	const bool lib = !front && (k->lib || due != REG_DUE_NONE);
	if (!drain && due == REG_DUE_NONE && !lib)
		return NULL;
	if (!(l = calloc(1, sizeof *l)))
		return NULL;
	l->j.run = lib_look_run;
	l->j.drop = lib_look_drop;
	l->c = k->c;
	l->drain = drain;
	l->now = now;
	l->verbose = k->any;
	if (full)
		due = REG_DUE_FULL;
	l->due = due;
	l->root = root;
	l->want = lib;
	l->any = k->any && lib;
	if (v) {
		l->w = v->w;
		if (due == REG_DUE_FULL)
			reg_sched_full_done(&v->s, k->c, now, false);
		else if (due == REG_DUE_ROOT)
			reg_sched_root_done(&v->s, k->c, root, now, false);
	} else
		l->w.fd = -1;
	reg_sched_init(&l->ev, k->c ? k->c : &(struct reg_cfg){ 0 }, now, v ? v->s.ctl : 0);
	snprintf(l->games, sizeof l->games, "%s", k->games ? k->games : "");
	snprintf(l->ssd, sizeof l->ssd, "%s", k->ssd);
	l->list = k->list;
	l->geom = k->geom;
	l->min_tiles = k->min_tiles;
	l->sig = k->sig;
	l->sigs = k->sigs;
	if (!(k->ctl & LOOK_CTL_DROP_SILENT)) {
		l->nold = k->nwas;
		memcpy(l->old, k->was, sizeof l->old[0] * l->nold);
	}
	if (k->usb)
		usb_reg_seen(k->usb, &l->seen);
	k->g_full = full;
	k->g_drain = drain;
	k->g_lib = lib;
	k->g_any = l->any;
	k->g_due = due;
	k->g_root = root;
	if (!slow_start(k->io, &k->task, &l->j)) {
		k->task.lost++;                 /* no thread: asked again on the next turn */
		k->fails++;
		return NULL;
	}
	k->fails = 0;
	if (full)
		k->full = false;
	if (lib)
		k->lib = k->any = false;
	return NULL;
}

/* The start's read, before there is a picture: the same job, waited for. A storage that does not answer costs the limit
 * once (slow_io.h), then the library is read without it. NULL: no thread or no memory. */
static inline struct lib_look *look_wait(struct look *k)
{
	while (k->fails < 100) {
		const uint64_t now = slow_now();
		slow_turn(k->io, now);
		struct lib_look *l = look_turn(k, now, false, false, false);
		if (l)
			return l;
		nanosleep(&(struct timespec){ 0, 500000 }, NULL);
	}
	return NULL;
}

#endif /* ARIEL_LAUNCHER_LIB_LOOK_H */
