/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the queue of the Package Installer (sdk/CONTRACT-package-installer.md sections 5, 6 and 9): the installs
 * asked for, one running at a time. The state only: no drawing, no text. Header-only, CPU only; shell/pkg_queue_test.
 *
 *   ask       pkg_queue_add, on a row of the list (pkg_list.h) and the Installation Location: 0, the job is in the queue, or why not. It
 *             looks at what the caller hands in and at slow_io.h's state, never at a file. The room is the location's now: what the jobs
 *             before it will take is not counted, ariel_copy looks at it again at the job's turn
 *   twice     a file that is in the queue, or a title id that is (another file of the same title): PKG_R_BUSY, nothing added, and the
 *             job there stays as it was, with its location. So is a full queue
 *   worker    the launcher's one struct copy_run, shared with Storage's copy, move and delete. A job waits, `queued`, while one of those
 *             runs; one asked for while a job runs is refused, busy, by copy_run.h copy_refusal_of as for any run
 *   turn      pkg_queue_turn, once a turn of the loop, after slow_turn and after copy_poll of that run. `hold`: nothing may start now (what
 *             holds an answer of Storage, copy_wait.h: a title open, the error report being saved, the start's sweep to do, an answer that waits,
 *             the launcher's stop; and the library still being read after an install). What runs is not touched by it
 *   pause     copy_run.h copy_pause on the shared run, as for a copy: the job is then `paused`
 *   end       one for each job, in the order they ended, one a turn: pkg_queue_turn returns it. The job is out of the array by then
 *   place     a job keeps the location it was given. A USB drive changed in its slot, or a location gone or not answering at the job's
 *             turn: PKG_R_LOCATION. The internal SSD is only looked for: each write there mounts it anew (ext1-write)
 *   source    its drive gone or changed: PKG_R_SOURCE, at once for the jobs that wait (the running one's end is ariel_copy's to say);
 *             not answering: the same, at the job's turn
 *   id        a disk image's title id is known only once ariel_copy has mounted it, and ariel_copy looks for it on the target alone: a title
 *             the library has, on any storage, is stopped there, before its copy: PKG_R_INSTALLED
 *   power     nothing of the queue is written anywhere: the power gone, it is gone. The leftovers are the start's sweep's
 */
#ifndef ARIEL_LAUNCHER_PKG_QUEUE_H
#define ARIEL_LAUNCHER_PKG_QUEUE_H

#include "copy_run.h"
#include "pkg_list.h"

#define PKG_QUEUE_MAX 64u
#define PKG_FAT_MAX   0xffffffffull     /* a FAT file's largest size (ariel_copy.c FAT_MAX) */

enum pkg_job_state { PKG_JOB_NONE, PKG_JOB_QUEUED, PKG_JOB_CHECKING, PKG_JOB_INSTALLING, PKG_JOB_FINISHING, PKG_JOB_PAUSED,
                     PKG_JOB_DONE, PKG_JOB_CANCELLED, PKG_JOB_FAILED };
/* the contract's struct pkg_job; pkg_list.h has that name for its reading jobs */
struct pkg_queue_job {
	enum pkg_job_state state;
	unsigned char source;           /* its row's: pkg_view.at's number, */
	char file[PKG_FILE];            /* and its file */
	char name[PARAM_STR], location[48];
	unsigned long long done, total; /* PKG_JOB_INSTALLING, PKG_JOB_PAUSED: bytes */
	unsigned long long needed, free;        /* PKG_R_NO_SPACE */
	unsigned char reason;           /* PKG_JOB_FAILED: enum pkg_reason */
	int io;                         /* PKG_R_IO */
	/* the queue's own */
	char id[16], target[8];
	unsigned source_gen, target_gen;
};
enum pkg_place_can { PKG_PLACE_YES, PKG_PLACE_READ_ONLY, PKG_PLACE_NOT_ANSWERING, PKG_PLACE_MISSING };
struct pkg_place {                      /* the Installation Location */
	char name[48], fs[8];           /* fs as Settings writes it: vfat is "FAT" (settings.h) */
	unsigned long long free;
	enum pkg_place_can can;
	char target[8];                 /* ariel_copy's word: "console", "usb<N>", "ext1" */
};

/* the tests' controls (pkg_queue.ctl), each a rule left out; 0 in the launcher */
enum {
	PKG_QCTL_ORDER = 1u << 0,       /* the last asked for starts first */
	PKG_QCTL_WORKER = 1u << 1,      /* Storage's run not looked at */
	PKG_QCTL_HOLD = 1u << 2,        /* hold not looked at */
	PKG_QCTL_EARLY = 1u << 3,       /* started in the turn another run ended */
	PKG_QCTL_PHASE = 1u << 4,       /* the copy opened again is still `installing` */
	PKG_QCTL_PAUSE = 1u << 5,       /* a paused job shown as going */
	PKG_QCTL_FINISH = 1u << 6,      /* one that finishes cancelled too */
	PKG_QCTL_DEAF = 1u << 7,        /* a cancel says yes and sends nothing */
	PKG_QCTL_QUIET = 1u << 8,       /* a waiting job cancelled gives no end */
	PKG_QCTL_WORDS = 1u << 9,       /* ariel_copy's words not translated: `exists` is `io` */
	PKG_QCTL_NUMBER = 1u << 10,     /* a status not in the table takes a number from its detail */
	PKG_QCTL_WINDOW = 1u << 11,     /* the title in place and its drive not closed: failed */
	PKG_QCTL_ROW = 1u << 12,        /* a row that is not `ready` taken */
	PKG_QCTL_FILE = 1u << 13,       /* the same file taken twice */
	PKG_QCTL_TITLE = 1u << 14,      /* the same title id taken twice */
	PKG_QCTL_PLACE = 1u << 15,      /* the location's `can` not looked at */
	PKG_QCTL_FAT = 1u << 16,
	PKG_QCTL_SPACE = 1u << 17,
	PKG_QCTL_SLOT = 1u << 18,       /* a location by its slot: the drive there now is taken for the one it was */
	PKG_QCTL_SSD = 1u << 19,        /* the internal SSD's mount compared too */
	PKG_QCTL_SOURCE = 1u << 20,     /* a source's drive gone or changed not looked at */
	PKG_QCTL_SILENT = 1u << 21,     /* started on a drive that does not answer */
	PKG_QCTL_ID = 1u << 22,         /* a disk image's id not looked for in the library */
	PKG_QCTL_START = 1u << 23,      /* a helper that could not start tried for ever */
	PKG_QCTL_MARK = 1u << 24,       /* a job matched to its row by the file alone */
	PKG_QCTL_FULL = 1u << 25,       /* a full queue says yes and adds nothing */
};

struct pkg_queue {
	const char *prog, *root;                                /* ariel_copy, and its --root; the caller's, as the two below */
	bool (*installed)(const void *ctx, const char *id);     /* pkg_list's */
	const void *ctx;
	unsigned n;                     /* job[0 .. n - 1]: what is drawn, the running one first, then the queued ones in their order */
	unsigned ended;                 /* job[n ..]: those that ended and were not given yet, the oldest first */
	struct pkg_queue_job job[PKG_QUEUE_MAX];
	struct pkg_queue_job last;      /* the one pkg_queue_turn gave */
	bool runs;                      /* job[0] is the shared run */
	bool known, have;               /* its title id was looked for in the library; it is there */
	bool busy;                      /* the shared run went at the last turn, */
	pid_t pid;                      /* and which it was */
	unsigned ctl;
};

/* ---- the jobs ---- */

/* the job of a source's file; -1: none */
static inline int pkg_queue_find(const struct pkg_queue *q, int source, const char *file)
{
	for (unsigned i = 0; i < q->n; i++)
		if ((q->job[i].source == source || q->ctl & PKG_QCTL_MARK) && !strcmp(q->job[i].file, file))
			return (int)i;
	return -1;
}
/* a row of `source`, as pkg_list.h made it, given its job's state (none: left as it is) */
static inline void pkg_queue_mark(const struct pkg_queue *q, struct pkg_row *r, int source)
{
	const int i = pkg_queue_find(q, source, r->file);
	if (i < 0)
		return;
	r->state = !i && q->runs ? PKG_ST_INSTALLING : PKG_ST_QUEUED;
	r->place = r->state == PKG_ST_QUEUED ? (unsigned)i + !q->runs : 0;
}
/* job i ended: out of the queue, to be given by a turn */
static inline void pkg_queue_out(struct pkg_queue *q, unsigned i, enum pkg_job_state state, enum pkg_reason reason)
{
	struct pkg_queue_job j = q->job[i];
	const unsigned all = q->n + q->ended;
	j.state = state;
	j.reason = (unsigned char)reason;
	memmove(&q->job[i], &q->job[i + 1], (all - 1 - i) * sizeof j);
	q->job[all - 1] = j;
	q->n--, q->ended++;
}

static inline int pkg_target_key(const char *target)
{
	return !strncmp(target, "usb", 3) ? target[3] - '0' : !strcmp(target, "ext1") ? SLOW_SSD : SLOW_NONE;
}
static inline bool pkg_source_there(const struct pkg_queue *q, const struct slow_io *io, const struct pkg_queue_job *j)
{
	return j->source == PKG_CONSOLE || q->ctl & PKG_QCTL_SOURCE || (io->s[j->source].mounted && io->s[j->source].gen == j->source_gen);
}
static inline bool pkg_target_there(const struct pkg_queue *q, const struct slow_io *io, const struct pkg_queue_job *j)
{
	const int k = pkg_target_key(j->target);
	const bool mount = k == SLOW_SSD ? (q->ctl & PKG_QCTL_SSD) != 0 : !(q->ctl & PKG_QCTL_SLOT);
	return k == SLOW_NONE || (io->s[k].mounted && (!mount || io->s[k].gen == j->target_gen));
}
static inline bool pkg_silent(const struct pkg_queue *q, const struct slow_io *io, int k)
{
	return slow_silent(io, k) && !(q->ctl & PKG_QCTL_SILENT);
}

/* ---- what the person asks ---- */

/* why a row of `source` (pkg_view.at's number) cannot be installed in p now; PKG_R_NONE: it can. PKG_R_NO_SPACE: r->size
 * needed, p->free there */
static inline enum pkg_reason pkg_queue_refusal(const struct pkg_queue *q, const struct slow_io *io, const struct pkg_row *r, int source,
                                                const struct pkg_place *p)
{
	if (r->state == PKG_ST_REFUSED && !(q->ctl & PKG_QCTL_ROW))
		return (enum pkg_reason)r->reason;
	if (r->state == PKG_ST_INSTALLED && !(q->ctl & PKG_QCTL_ROW))
		return PKG_R_INSTALLED;
	if (pkg_queue_find(q, source, r->file) >= 0 && !(q->ctl & PKG_QCTL_FILE))
		return PKG_R_BUSY;
	if (r->state != PKG_ST_READY && !(q->ctl & (PKG_QCTL_ROW | PKG_QCTL_FILE)))     /* still `reading` */
		return PKG_R_BUSY;
	for (unsigned i = 0; i < q->n && r->title_id[0] && !(q->ctl & PKG_QCTL_TITLE); i++)
		if (!strcmp(q->job[i].id, r->title_id))
			return PKG_R_BUSY;
	if (source != PKG_CONSOLE && ((!io->s[source].mounted && !(q->ctl & PKG_QCTL_SOURCE)) || pkg_silent(q, io, source)))
		return PKG_R_SOURCE;
	if ((p->can == PKG_PLACE_MISSING || p->can == PKG_PLACE_NOT_ANSWERING) && !(q->ctl & PKG_QCTL_PLACE))
		return PKG_R_LOCATION;
	if (p->can == PKG_PLACE_READ_ONLY && !(q->ctl & PKG_QCTL_PLACE))
		return PKG_R_READ_ONLY;
	if (!strcmp(p->fs, "FAT") && r->size > PKG_FAT_MAX && !(q->ctl & PKG_QCTL_FAT))
		return PKG_R_FAT32;
	if (r->size > p->free && !(q->ctl & PKG_QCTL_SPACE))
		return PKG_R_NO_SPACE;
	return q->n + q->ended >= PKG_QUEUE_MAX && !(q->ctl & PKG_QCTL_FULL) ? PKG_R_BUSY : PKG_R_NONE;
}
static inline enum pkg_reason pkg_queue_add(struct pkg_queue *q, const struct slow_io *io, const struct pkg_row *r, int source,
                                            const struct pkg_place *p)
{
	const enum pkg_reason no = pkg_queue_refusal(q, io, r, source, p);
	if (no || q->n + q->ended >= PKG_QUEUE_MAX)
		return no;
	struct pkg_queue_job *const j = &q->job[q->n];
	const int k = pkg_target_key(p->target);
	memmove(j + 1, j, q->ended * sizeof *j);
	*j = (struct pkg_queue_job){ .state = PKG_JOB_QUEUED, .source = (unsigned char)source, .total = r->size };
	memcpy(j->file, r->file, sizeof j->file);
	memcpy(j->name, r->name, sizeof j->name);
	memcpy(j->id, r->title_id, sizeof j->id);
	memcpy(j->location, p->name, sizeof j->location);
	memcpy(j->target, p->target, sizeof j->target);
	j->source_gen = source == PKG_CONSOLE ? 0 : io->s[source].gen;
	j->target_gen = k == SLOW_NONE ? 0 : io->s[k].gen;
	q->n++;
	return PKG_R_NONE;
}

/* the running job as ariel_copy says it, paused or not. A package's copy is opened again after its last byte, still in "copying" */
static inline enum pkg_job_state pkg_run_state(const struct pkg_queue *q, const struct copy_run *r)
{
	if (!r->state[0])
		return PKG_JOB_CHECKING;
	if (!strcmp(r->state, "copying") && (r->done < r->total || !r->total || q->ctl & PKG_QCTL_PHASE))
		return PKG_JOB_INSTALLING;
	return PKG_JOB_FINISHING;
}
/* false: there is no such job, or it finishes. true: its end comes from a turn, and is `done` when the cancel came too late */
static inline bool pkg_queue_cancel(struct pkg_queue *q, struct copy_run *r, int source, const char *file)
{
	const int i = pkg_queue_find(q, source, file);
	if (i < 0)
		return false;
	if (i || !q->runs) {
		pkg_queue_out(q, (unsigned)i, PKG_JOB_CANCELLED, PKG_R_NONE);
		q->ended -= (q->ctl & PKG_QCTL_QUIET) != 0;
		return true;
	}
	if (pkg_run_state(q, r) == PKG_JOB_FINISHING && !(q->ctl & PKG_QCTL_FINISH))
		return false;
	return q->ctl & PKG_QCTL_DEAF || !copy_cancel(r);
}

/* ---- the turn ---- */

/* the run's end, in the contract's words */
static inline void pkg_queue_end(struct pkg_queue *q, const struct copy_run *r)
{
	struct pkg_queue_job *const j = &q->job[0];
	const struct copy_win w = copy_window_of(r->status, r->detail, r->why, 0);
	enum pkg_job_state state = PKG_JOB_FAILED;
	enum pkg_reason reason = PKG_R_NONE;
	j->done = r->done, j->total = r->total;
	/* the title is in its place though its drive's helper failed after it */
	if (!strcmp(r->status, "ok") || (copy_win_done(&w) && !(q->ctl & PKG_QCTL_WINDOW)))
		state = PKG_JOB_DONE;
	else if (!strcmp(r->status, "cancelled") && !q->have)
		state = PKG_JOB_CANCELLED;
	else if (!strcmp(r->status, "cancelled") || (!strcmp(r->status, "exists") && !(q->ctl & PKG_QCTL_WORDS)))
		reason = PKG_R_INSTALLED;
	else {
		for (unsigned k = PKG_R_STORE; k < PKG_REASONS && !reason; k++)
			if (!strcmp(r->status, pkg_reason_word[k]))
				reason = (enum pkg_reason)k;
		if (reason == PKG_R_IO || (!reason && q->ctl & PKG_QCTL_NUMBER))
			j->io = atoi(r->detail);
		if (reason == PKG_R_NO_SPACE)
			sscanf(r->detail, "%llu %llu", &j->needed, &j->free);
		reason = reason ? reason : PKG_R_IO;
	}
	printf("[packages] install to %s: %s%s%s (%s%s%s)%s%s\n", j->target,
	       state == PKG_JOB_DONE ? "done" : state == PKG_JOB_CANCELLED ? "cancelled" : "failed", reason ? ", " : "", pkg_reason_word[reason],
	       r->status, r->detail[0] ? " " : "", r->detail, r->why[0] ? ": " : "", r->why);
	pkg_queue_out(q, 0, state, reason);
	q->runs = false;
}

/* the first job begins, or ends at once */
static inline void pkg_queue_start(struct pkg_queue *q, struct copy_run *r, const struct slow_io *io)
{
	char at[PATH_MAX + PKG_FILE], err[PATH_MAX + 64];
	const char *const root = strcmp(q->root, "/") ? q->root : "";
	if (q->ctl & PKG_QCTL_ORDER) {
		const struct pkg_queue_job l = q->job[q->n - 1];
		memmove(&q->job[1], &q->job[0], (q->n - 1) * sizeof l);
		q->job[0] = l;
	}
	struct pkg_queue_job *const j = &q->job[0];
	if (j->source != PKG_CONSOLE && pkg_silent(q, io, j->source)) {
		pkg_queue_out(q, 0, PKG_JOB_FAILED, PKG_R_SOURCE);
		return;
	}
	if (!pkg_target_there(q, io, j) || pkg_silent(q, io, pkg_target_key(j->target))) {
		pkg_queue_out(q, 0, PKG_JOB_FAILED, PKG_R_LOCATION);
		return;
	}
	if (j->source == PKG_CONSOLE)
		snprintf(at, sizeof at, "%s/data/pkg/%s", root, j->file);
	else
		snprintf(at, sizeof at, "%s/mnt/usb%d/%s", root, j->source, j->file);
	if (copy_start(r, q->prog, q->root, COPY_OP_INSTALL, at, j->target, 0, err, sizeof err)) {
		printf("[packages] install not started: %s\n", err);
		copy_init(r);
		if (!(q->ctl & PKG_QCTL_START))
			pkg_queue_out(q, 0, PKG_JOB_FAILED, PKG_R_IO);
		return;
	}
	printf("[packages] install to %s: pid %d\n", j->target, (int)r->pid);
	q->runs = true, q->known = q->have = false;
	q->busy = true, q->pid = r->pid;
	j->state = PKG_JOB_CHECKING;
}

/* Once a turn. The job that ended, good until the next turn; NULL: none did */
static inline const struct pkg_queue_job *pkg_queue_turn(struct pkg_queue *q, struct copy_run *r, const struct slow_io *io, bool hold)
{
	/* a run that ended since the last turn: slow_turn may have read the mounts before its drive was closed */
	const bool fresh = (q->busy || q->pid != r->pid) && !(q->ctl & (PKG_QCTL_EARLY | PKG_QCTL_WORKER));
	const bool goes = r->at == COPY_RUNNING;
	q->busy = goes, q->pid = r->pid;
	if (q->runs) {
		struct pkg_queue_job *const j = &q->job[0];
		if (!q->known && r->id[0]) {
			q->known = true;
			q->have = goes && !r->term && q->installed && q->installed(q->ctx, r->id) && !(q->ctl & PKG_QCTL_ID) && !copy_cancel(r);
		}
		if (!goes)
			pkg_queue_end(q, r);
		else {
			j->state = copy_paused(r) && !(q->ctl & PKG_QCTL_PAUSE) ? PKG_JOB_PAUSED : pkg_run_state(q, r);
			j->done = r->done;
			j->total = r->total ? r->total : j->total;
		}
	}
	for (unsigned i = q->runs; i < q->n;)
		if (pkg_source_there(q, io, &q->job[i]))
			i++;
		else
			pkg_queue_out(q, i, PKG_JOB_FAILED, PKG_R_SOURCE);
	if (q->n && !q->runs && (!goes || q->ctl & PKG_QCTL_WORKER) && !fresh && (!hold || q->ctl & PKG_QCTL_HOLD))
		pkg_queue_start(q, r, io);
	if (!q->ended)
		return NULL;
	q->last = q->job[q->n];
	memmove(&q->job[q->n], &q->job[q->n + 1], --q->ended * sizeof q->last);
	return &q->last;
}

#endif /* ARIEL_LAUNCHER_PKG_QUEUE_H */
