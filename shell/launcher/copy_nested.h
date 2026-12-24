/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a Delete question's look at the title's folder (DESIGN.md "Storage", The question; shell/ariel_copy.c
 * "Other games inside"). Header-only, CPU only; used by launcher.c and shell/copy_run_test (both define _GNU_SOURCE).
 *
 * The list. While a Delete question is open, "ariel_copy nested <folder>" is run on its title's folder
 * (copy_nest_turn, once a turn of the menu loop, never waiting): it takes no lock and changes nothing, and is polled as
 * the copy is (launcher/copy_run.h). Until it ends the Delete row is off, "Checking" (settings.h set_nest_ready). Its
 * games and their count go to the question (nest_view.h) and, with the answer, to ariel_copy's --with-nested: another
 * count then refuses the delete, and the question is asked again. Another question, or none, drops the run: SIGKILL, as
 * there is nothing to clean up, reaped on a later turn; the next one starts after that. While a delete works on the
 * internal SSD nothing is listed, whatever storage the title is on (the look for games inside follows the library's links,
 * onto the SSD too): the question says it waits (NEST_WAITS), and the list starts once the SSD is free.
 *
 * The folder. A title on a drive is a link in user/app: what it leads to can change between the moment its name was read
 * and the answer (a drive pulled, another put in its slot, the link remade). So the question is on the folder the name was
 * read from: the title's place in the library (library.h; a damaged one's, damaged.h), never the one there as it opens.
 * The list and the answer are of that folder only (copy_quest_same). Once it is another one, the list ends "changed", the
 * answer is refused, and the library is read again (launcher.c quest_turn, launcher/lib_look.h).
 *   Where the folder leads now is asked off the menu thread (launcher/place_look.h) and given to copy_quest_step and
 * copy_quest_is; copy_quest_turn and copy_quest_same ask it themselves (the tests).
 *   A folder on the internal SSD is not looked at while a delete takes the SSD off and puts it back. The SSD may have
 * another mount than when the library was read, so the folder is taken again, and only when it is the same one on the
 * same file system (place.h place_kept).
 */
#ifndef ARIEL_LAUNCHER_COPY_NESTED_H
#define ARIEL_LAUNCHER_COPY_NESTED_H

#include "copy_run.h"
#include "copy_wait.h"
#include "nest_view.h"

struct copy_quest {
	bool on;
	bool ssd;                       /* its folder is on the internal SSD */
	bool late;                      /* ssd: not looked at since it opened, or since the SSD was busy */
	char dir[512];                  /* the title's library folder (or a damaged title's) */
	struct copy_place at;           /* where it led as the title's name was read (mnt 0: not known, no answer passes) */
};
/* The internal SSD now: busy (ssd_guard.h ssd_busy), and its mount point. */
struct copy_ssd { bool busy; const char *mp; };

/* A question opens on dir. read: that title's place in the library (NULL: not known). */
static inline void copy_quest_open(struct copy_quest *q, const char *dir, const struct copy_place *read)
{
	memset(q, 0, sizeof *q);
	q->on = true;
	snprintf(q->dir, sizeof q->dir, "%s", dir);
	if (read)
		q->at = *read;
}
/* The SSD is free: its mount of now taken when the folder is the question's, else the answer finds it changed. */
static inline void copy_quest_retake(struct copy_quest *q, const struct copy_ssd *s, const struct copy_place *now, unsigned wctl)
{
	const bool path = q->at.mnt && now->mnt && !strcmp(q->at.real, now->real) && q->at.ino == now->ino;
	if ((wctl & (COPY_WCTL_ANY_SSD | COPY_WCTL_QUEST_RETAKE)) ? path : place_kept(&q->at, now, s->mp))
		q->at = *now;
	q->late = false;
}
/* One turn: the folder of the question open now (NULL: none), that title's place in the library, used as it opens, and
 * where it leads now (NULL: not known yet). */
static inline void copy_quest_step(struct copy_quest *q, const char *dir, const struct copy_place *read,
                                   const struct copy_ssd *s, const struct copy_place *now, unsigned wctl)
{
	if (!dir) {
		q->on = false;
		return;
	}
	if (!q->on || strcmp(q->dir, dir)) {
		copy_quest_open(q, dir, read);
		if (wctl & COPY_WCTL_QUEST_OPEN)
			copy_place_of(dir, &q->at);
		q->late = q->ssd = place_on(&q->at, s->mp) || (wctl & COPY_WCTL_QUEST_RETAKE);
	}
	if (s->busy)
		q->late = q->ssd;
	else if (q->late && now)
		copy_quest_retake(q, s, now, wctl);
}
static inline void copy_quest_turn(struct copy_quest *q, const char *dir, const struct copy_place *read,
                                   const struct copy_ssd *s, unsigned wctl)
{
	struct copy_place now;
	copy_quest_step(q, dir, read, s, NULL, wctl);
	if (dir && !s->busy && q->late) {
		copy_place_of(q->dir, &now);
		copy_quest_step(q, dir, read, s, &now, wctl);
	}
}
/* The question was on this folder, which still leads there. */
static inline bool copy_quest_is(const struct copy_quest *q, const char *dir, const struct copy_place *now, unsigned wctl)
{
	if (wctl & COPY_WCTL_ANY_FOLDER)
		return true;
	return q->on && !q->late && !strcmp(q->dir, dir) && copy_place_same(&q->at, now);
}
static inline bool copy_quest_same(const struct copy_quest *q, const char *dir, unsigned wctl)
{
	struct copy_place now;
	copy_place_of(dir, &now);
	return copy_quest_is(q, dir, &now, wctl);
}

/* Why ariel_copy would refuse the delete, from the list's end ("It cannot be deleted: <why>."). */
static inline void copy_nest_why(const char *status, const char *detail, char *out, size_t n)
{
	const char *held = copy_held_why(status, detail);
	const struct copy_whole *w = held ? NULL : copy_whole_why(status);
	snprintf(out, n, "%s%s", w && w->storage ? "its storage" : "", held ? held : w ? w->why : "its folder could not be read");
}

#define COPY_NEST_LEFT 8
struct copy_nest {
	struct copy_run run;
	bool drop;                      /* the run is not this question's any more: killed, its lines ignored */
	struct nest_view v;             /* the question's (at NONE: no question) */
	int key;                        /* the storage of the folder it lists (slow_at.h) */
	/* helpers killed that a drive does not let go: reaped once it does, never waited for */
	struct { pid_t pid; int key; } left[COPY_NEST_LEFT];
	unsigned nleft;
};
static inline void copy_nest_init(struct copy_nest *n)
{
	memset(n, 0, sizeof *n);
	copy_init(&n->run);
}
static inline void copy_nest_stop(struct copy_nest *n)
{
	if (n->run.at == COPY_RUNNING && !n->drop) {
		n->drop = true;
		n->run.nest = NULL;
		if (!n->run.reaped && n->run.pid > 0)
			kill(n->run.pid, SIGKILL);
	}
}
/* The list forgotten: the next turn with a question lists again. */
static inline void copy_nest_forget(struct copy_nest *n)
{
	copy_nest_stop(n);
	memset(&n->v, 0, sizeof n->v);
}

/* The list's helper left behind: its storage does not answer, so its SIGKILL waits. The next list may start. */
static inline void copy_nest_leave(struct copy_nest *n)
{
	copy_nest_stop(n);
	if (n->run.at != COPY_RUNNING || n->nleft >= COPY_NEST_LEFT)
		return;
	if (n->run.fd >= 0)
		close(n->run.fd);
	if (!n->run.reaped && n->run.pid > 0) {
		n->left[n->nleft].pid = n->run.pid;
		n->left[n->nleft++].key = n->key;
	}
	copy_init(&n->run);
	n->drop = false;
}
/* Once a turn: the helpers left behind that ended since. */
static inline void copy_nest_reap(struct copy_nest *n)
{
	for (unsigned k = 0; k < n->nleft;)
		if (waitpid(n->left[k].pid, NULL, WNOHANG))
			n->left[k] = n->left[--n->nleft];
		else
			k++;
}
static inline bool copy_nest_left_on(const struct copy_nest *n, int key)
{
	for (unsigned k = 0; k < n->nleft; k++)
		if (n->left[k].key == key)
			return true;
	return false;
}

/* The list told to go, and whether nothing of it is left (its helper reaped, so no file of it is open). Never waits. */
static inline bool copy_nest_gone(struct copy_nest *n)
{
	copy_nest_stop(n);
	if (n->run.at == COPY_RUNNING)
		copy_poll(&n->run);
	return n->run.at != COPY_RUNNING;
}

/* One turn: want, the folder of the Delete question open now (NULL: none); at, where it leads (NULL: given as it is); wait:
 * the internal SSD is busy. true: n->v changed. */
static inline bool copy_nest_turn(struct copy_nest *n, const char *prog, const char *root, const char *want,
                                  const struct copy_place *at, bool wait)
{
	bool changed = false;
	if (n->run.at == COPY_RUNNING && (copy_poll(&n->run) & COPY_EV_END) && !n->drop) {
		unsigned printed = 0, found = 0;
		if (!strcmp(n->run.status, "ok") && sscanf(n->run.detail, "%u %u", &printed, &found) == 2) {
			n->v.at = NEST_READY;
			n->v.found = found;
		} else {
			n->v.at = NEST_FAILED;
			copy_nest_why(n->run.status, n->run.detail, n->v.why, sizeof n->v.why);
		}
		changed = true;
	}
	if (!want || (n->v.at != NEST_NONE && strcmp(n->v.dir, want))) {
		changed |= n->v.at != NEST_NONE;
		copy_nest_forget(n);
	}
	if (want && wait) {
		changed |= n->v.at != NEST_WAITS;
		if (n->v.at != NEST_WAITS) {
			copy_nest_forget(n);
			n->v.at = NEST_WAITS;
			snprintf(n->v.dir, sizeof n->v.dir, "%s", want);
		}
		return changed;
	}
	if (n->v.at == NEST_WAITS)
		n->v.at = NEST_NONE;            /* free: listed now, from the start */
	if (!want || n->v.at == NEST_READY || n->v.at == NEST_FAILED)
		return changed;
	if (n->v.at == NEST_NONE) {
		n->v.at = NEST_READING;
		snprintf(n->v.dir, sizeof n->v.dir, "%s", want);
		changed = true;
	}
	if (n->run.at == COPY_RUNNING)          /* this question's, or a dropped one not reaped yet */
		return changed;
	char err[256];
	n->drop = false;
	const bool put = at && at->mnt && at->real[0];
	if (copy_start_at(&n->run, prog, root, COPY_OP_NESTED, put ? at->real : want, NULL, -1, put ? at->mnt : 0, put ? at->ino : 0, 0,
	                  err, sizeof err)) {
		copy_init(&n->run);
		n->v.at = NEST_FAILED;
		snprintf(n->v.why, sizeof n->v.why, "its folder could not be read");
		return true;
	}
	n->run.nest = &n->v;
	return changed;
}

#endif /* ARIEL_LAUNCHER_COPY_NESTED_H */
