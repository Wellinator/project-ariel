/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - where a title's folder leads (place.h), asked off the menu thread (slow_io.h). Header-only, CPU only;
 * used by launcher.c (an open question, its answer, a title's start) and shell/slow_drive_test.
 *
 * One folder at a time: place_look_turn is called each turn with the folder wanted. An answer is of the look asked for
 * last (serial): one that comes late for another folder, or for the same one asked again, is dropped.
 *
 * No wait is without an end: a folder not known after slow_io.h's limit is PLACE_SILENT, also on a storage the launcher has no
 * name for, whose calls slow_turn has no limit for. That look keeps its one thread, and is used if it ends.
 */
#ifndef ARIEL_LAUNCHER_PLACE_LOOK_H
#define ARIEL_LAUNCHER_PLACE_LOOK_H

#include "place.h"
#include "slow_io.h"
#include "title_exe.h"
#include "../../system/libs/title_id_rule.h"

enum place_state { PLACE_WAITS, PLACE_KNOWN, PLACE_SILENT };
#define PLACE_LEFT_MAX 4        /* looks left behind on storages with no name (slow_at.h slow_key), at most */

struct place_job {
	struct slow_job j;
	unsigned serial, gen;
	bool touch;
	char dir[512], id[ARIEL_TITLE_ID_MAX];
	struct copy_place at;
};
struct place_look {
	struct slow_task task;
	char dir[512];                  /* "": none wanted */
	bool touch;                     /* read the first 4 KiB of its eboot.bin (or disk image) too, past every cache: the drive must answer */
	bool have;
	bool failed;                    /* a read of it failed: not known before its drive was tried (slow_ask) */
	unsigned serial;
	uint64_t since;                 /* the folder is waited for since (0: it is not) */
	uint64_t began;                 /* the job's start */
	unsigned gen;                   /* its storage's mount as the look began (slow_store.gen): the answer is of that one only */
	struct copy_place at;           /* have: where dir leads (mnt 0: nowhere) */
	char id[ARIEL_TITLE_ID_MAX];    /* touch: its title id by the runtime's rule (title_id_rule.h; "": none) */
};

static inline void place_job_run(struct slow_job *j)
{
	struct place_job *p = (struct place_job *)j;
	copy_place_of(p->dir, &p->at);
	if (!p->touch || !p->at.mnt)
		return;
	if (ariel_title_id_dir(p->at.real, p->id))
		p->id[0] = 0;
	char f[PATH_MAX + 16];
	snprintf(f, sizeof f, "%s/%s", p->at.real, title_exe_name(p->at.real));
	slow_beat();
	const int fd = open(f, O_RDONLY | O_DIRECT | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)                             /* a file system with no O_DIRECT (a test's): the folder's word */
		return;
	_Alignas(4096) char b[4096];
	errno = 0;
	if (pread(fd, b, sizeof b, 0) < 0 && errno != EINVAL)
		slow_failed(errno);
	close(fd);
}
static inline void place_job_drop(struct slow_job *j) { free(j); }

/* The same folder looked at again: the answer it had is forgotten. */
static inline void place_look_again(struct place_look *l)
{
	l->have = false;
	l->since = 0;
	l->serial++;
}

static inline enum place_state place_look_step(struct place_look *l, struct slow_io *io, const char *dir, uint64_t now)
{
	slow_lost(&l->task);
	struct place_job *p = (struct place_job *)slow_take(&l->task);
	if (strcmp(l->dir, dir ? dir : "")) {
		snprintf(l->dir, sizeof l->dir, "%s", dir ? dir : "");
		place_look_again(l);
	}
	if (p) {
		if (p->j.failed)
			slow_ask_all(io, p->j.failed);
		if (p->serial == l->serial && !p->j.refused) {
			l->at = p->at;
			l->gen = p->gen;
			memcpy(l->id, p->id, sizeof l->id);
			l->have = true;
			l->failed = p->j.failed != 0;
		}
		place_job_drop(&p->j);
	}
	if (!l->dir[0])
		return PLACE_WAITS;
	const int k = slow_key(&io->set, l->dir);
	if (slow_silent(io, k)) {
		l->have = false;
		return PLACE_SILENT;
	}
	/* another folder's look, on a storage with no name, past the limit: it does not keep this one waiting */
	const struct place_job *const o = (const struct place_job *)l->task.j;
	if (o && strcmp(o->dir, l->dir) && now - l->began > io->limit && atomic_load(&o->j.at) == 0 &&
	    atomic_load(&io->set.left_other) < PLACE_LEFT_MAX)
		slow_leave(io, &l->task, SLOW_NONE);
	const unsigned gen = k >= 0 ? io->s[k].gen : 0;
	if (l->have && l->gen != gen)
		place_look_again(l);
	if (l->have)
		return l->failed && k >= 0 && (io->s[k].ask || io->s[k].probe.j) ? PLACE_WAITS : PLACE_KNOWN;
	if (l->task.j || (k >= 0 && (atomic_load(&io->set.closed) >> k & 1u)) || !(p = calloc(1, sizeof *p)))
		return PLACE_WAITS;
	p->j.run = place_job_run;
	p->j.drop = place_job_drop;
	p->serial = l->serial;
	p->gen = gen;
	p->touch = l->touch;
	snprintf(p->dir, sizeof p->dir, "%s", l->dir);
	l->began = now;
	slow_start(io, &l->task, &p->j);
	return PLACE_WAITS;
}
/* dir: the folder wanted now (NULL: none). */
static inline enum place_state place_look_turn(struct place_look *l, struct slow_io *io, const char *dir)
{
	const uint64_t now = slow_now();
	const enum place_state at = place_look_step(l, io, dir, now);
	if (at != PLACE_WAITS || !l->dir[0]) {
		l->since = 0;
		return at;
	}
	if (!l->since)
		l->since = now;
	const struct place_job *const o = (const struct place_job *)l->task.j;  /* the same folder's, asked for before */
	const bool old = o && !strcmp(o->dir, l->dir) && now - l->began > io->limit;
	if ((now - l->since <= io->limit && !old) || (io->ctl & SLOW_CTL_NEVER))
		return PLACE_WAITS;
	slow_ask(io, slow_key(&io->set, l->dir));       /* many short waits on a storage with a name: is it well? */
	return PLACE_SILENT;
}

#endif /* ARIEL_LAUNCHER_PLACE_LOOK_H */
