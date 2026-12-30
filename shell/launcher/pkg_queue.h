/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the queue of the Package Installer (sdk/CONTRACT-package-installer.md sections 5, 6 and 9): the installs
 * asked for, one running at a time. The state only: no drawing, no text. Header-only, CPU only; shell/pkg_queue_test.
 *
 *   ask       pkg_queue_add, on a row of the list (pkg_list.h) and the Installation Location: 0, the job is in the queue, or why not. It
 *             looks at what the caller hands in and at slow_io.h's state, never at a file. The room is the location's now, less what the jobs
 *             before it still take there (pkg_queue_needed); ariel_copy looks at it again at the job's turn
 *   twice     a file that is in the queue, or a title id that is (another file of the same title): PKG_R_BUSY, nothing added, and the
 *             job there stays as it was, with its location. So is a full queue
 *   worker    the launcher's one struct copy_run, shared with Storage's copy, move and delete. A job waits, `queued`, while one of those
 *             runs; one asked for while a job runs is refused, busy, by copy_run.h copy_refusal_of as for any run
 *   turn      pkg_queue_turn, once a turn of the loop, after slow_turn and right after copy_poll of that run, before anything that can start
 *             another there (launcher.c copy_wait_go, the start's sweep): a run started in between takes the job's end away, and the job then
 *             ends `failed`, `maybe`. The queue looks whether the run is its own (pid and op) before it reads or signals it.
 *             `hold`: nothing may start now. What runs is not touched by it. The caller sets it for:
 *               - what holds an answer of Storage (copy_wait.h): a title open or its launch screen up, the error report being saved, the
 *                 launcher's stop;
 *               - an answer of Storage that waits (g_ask), and the start's sweep, to do or making the SSD free (ssd_guard.h);
 *               - a delete's end not told yet (g_hold, copy_run.h COPY_HOLD_MS): a start wipes the run it is told from. The queue waits that
 *                 time by itself too, after a delete that ended ok;
 *               - the library still being read after an install
 *   failed    how the last job of a file failed is kept for its row (pkg_row.last, by pkg_queue_mark) until the page closes (pkg_queue_forget), it
 *             is asked for again, or it is another file: another mount, inode, size or time. The row's state is the list's all the same
 *   pause     copy_run.h copy_pause on the shared run, as for a copy: the job is then `paused`, and can be cancelled whatever it was doing (it
 *             ends `done` when it was past ariel_copy's last look)
 *   end       one for each job, in the order they ended, one a turn: pkg_queue_turn returns it. The job is out of the array by then. A drive that was not closed
 *             after the work was done: `done`, with `win`
 *   placed    a title that is in its place is `done`, whatever came after: ariel_copy killed, its drive not closed or pulled. When that cannot be
 *             known (cut during the rename, or its end not seen) the job is `failed`, io, with `maybe`: its text may not say that nothing was
 *             installed. copy_run.h copy_placed_of
 *   place     a job keeps the location it was given. A USB drive changed in its slot, or a location gone or not answering at the job's
 *             turn: PKG_R_LOCATION. The internal SSD is only looked for: each write there mounts it anew (ext1-write). From there on it is
 *             ariel_copy's: pkg_place.id goes with the job (--to), so a drive changed while the job runs or is paused never gets the title
 *   silent    a drive that stops answering under the running job: nothing here times it. The launcher tries the drives of a run that says
 *             nothing for a limit (launcher.c copy_listen, which knows Storage's answer only): the wiring gives it pkg_queue_stores while
 *             the queue `runs`, for slow_ask_all, and shows and pauses by slow_silent on the same drives as for a copy
 *   source    its drive gone or changed: PKG_R_SOURCE, at once for the jobs that wait (the running one's end is ariel_copy's to say);
 *             not answering: the same, at the job's turn
 *   id        a disk image's title id is known only once ariel_copy has mounted it, and ariel_copy looks for it on the target alone: a title
 *             the library has, on any storage, is stopped there, before its copy: PKG_R_INSTALLED
 *   delete    pkg_queue_delete, on a row, whatever its state: its file goes, what was installed from it stays (contract, section 5). A job as
 *             the others (`remove`), its end from pkg_queue_turn too. Refused while the shared run goes or the file is in the queue. It goes before
 *             the installs that wait, at the next turn that may start one, and nothing else starts until it ended. It is of the file the list
 *             read (pkg_row.was, --is): another in its place stays, PKG_R_CHANGED. Waiting, it can be cancelled; once it runs, not, paused or
 *             not. It begins once the list's look at that file ended, and the list begins no other: a deleted file that is still open keeps its
 *             drive from being made read only (fs/namespace.c, sb_prepare_remount_readonly, s_remove_count; Linux 6.18). The row handed in is a
 *             copy made when the question opened: pkg_view's are made anew each turn, and one looked for again by its name can be another file
 *   power     nothing of the queue is written anywhere: the power gone, it is gone. The leftovers are the start's sweep's
 */
#ifndef ARIEL_LAUNCHER_PKG_QUEUE_H
#define ARIEL_LAUNCHER_PKG_QUEUE_H

#include "copy_run.h"
#include "pkg_list.h"

#define PKG_QUEUE_MAX 64u
#define PKG_FAT_MAX   0xffffffffull     /* a FAT file's largest size (ariel_copy.c FAT_MAX) */

enum pkg_job_state { PKG_JOB_NONE, PKG_JOB_QUEUED, PKG_JOB_CHECKING, PKG_JOB_INSTALLING, PKG_JOB_FINISHING, PKG_JOB_PAUSED,
                     PKG_JOB_DONE, PKG_JOB_CANCELLED, PKG_JOB_FAILED, PKG_JOB_DELETING };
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
	bool maybe;                     /* PKG_JOB_FAILED: the title may be in its place all the same; remove: the file may be gone */
	struct copy_win win;            /* PKG_JOB_DONE: at is not COPY_WIN_NONE when its drive was not closed; told by copy_run.h copy_window_text, as Storage's */
	bool remove;                    /* the file is deleted, not installed: no location; PKG_JOB_DELETING for the four states of an install */
	char target[8];                 /* its location, as pkg_place.target; "" with remove */
	/* the queue's own */
	bool ran;                       /* ariel_copy was started for it */
	char id[16];
	unsigned source_gen, target_gen;
	uint64_t target_id;
	struct pkg_was was;
};
enum pkg_place_can { PKG_PLACE_YES, PKG_PLACE_READ_ONLY, PKG_PLACE_NOT_ANSWERING, PKG_PLACE_MISSING };
struct pkg_place {                      /* the Installation Location */
	char name[48], fs[8];           /* fs as Settings writes it: vfat is "FAT" (settings.h) */
	unsigned long long free;
	enum pkg_place_can can;
	char target[8];                 /* ariel_copy's word: "console", "usb<N>", "ext1" */
	/* which drive that is (0: not known, nothing is installed there), read where `free` is, off the menu's thread: a USB drive's
	 * mount, place.h copy_mount_of; the SSD's file system, copy_fs_id. Console storage has none */
	uint64_t id;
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
	PKG_QCTL_WINDOW = 1u << 11,     /* the title in place and no ok said: failed */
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
	PKG_QCTL_TARGET = 1u << 26,     /* ariel_copy not told which drive */
	PKG_QCTL_RUN = 1u << 27,        /* the shared run taken for the job's, whichever it is */
	PKG_QCTL_PAUSED = 1u << 28,     /* one paused as it finishes not cancelled */
	PKG_QCTL_TOLD = 1u << 29,       /* started over a delete whose end is not told */
	PKG_QCTL_AHEAD = 1u << 30,      /* the space that the jobs before it take not looked at */
};
/* the same for a deletion (pkg_queue.dctl) */
enum {
	PKG_DCTL_WORKER = 1u << 0,      /* asked for while the shared run goes: taken */
	PKG_DCTL_FILE = 1u << 1,        /* a file of the queue taken */
	PKG_DCTL_NTFS = 1u << 2,
	PKG_DCTL_SOURCE = 1u << 3,      /* a source gone or silent taken */
	PKG_DCTL_LAST = 1u << 4,        /* it goes after the installs that wait */
	PKG_DCTL_CANCEL = 1u << 5,      /* one that runs is cancelled */
	PKG_DCTL_LOOK = 1u << 6,        /* the list's look not looked at */
	PKG_DCTL_LEAVE = 1u << 7,       /* the list not told */
	PKG_DCTL_MARK = 1u << 8,        /* its row shown as an install's */
	PKG_DCTL_ID = 1u << 9,          /* a row whose folder's mount is not known taken */
	PKG_DCTL_FULL = 1u << 10,       /* a full queue says yes and adds nothing */
	PKG_DCTL_LAST_ANY = 1u << 11,   /* a row's last end by its file's name alone (these two: installs' ends too) */
	PKG_DCTL_LAST_KEPT = 1u << 12,  /* and kept when it is asked for again */
	PKG_DCTL_WIN = 1u << 13,        /* a drive that was not closed not told; installs' too */
	PKG_DCTL_IS = 1u << 14,         /* an install's ariel_copy not told which file */
};

struct pkg_queue {
	const char *prog, *root;                                /* ariel_copy, and its --root; the caller's, as the two below */
	bool (*installed)(const void *ctx, const char *id);     /* pkg_list's */
	const void *ctx;
	struct pkg_list *list;          /* the launcher's; NULL: none looks at the files */
	unsigned n;                     /* job[0 .. n - 1]: what is drawn, the running one first, then the queued ones in their order */
	unsigned ended;                 /* job[n ..]: those that ended and were not given yet, the oldest first */
	struct pkg_queue_job job[PKG_QUEUE_MAX];
	struct pkg_queue_job last;      /* the one pkg_queue_turn gave */
	bool runs;                      /* job[0] is the shared run */
	bool known, have;               /* its title id was looked for in the library; it is there */
	bool busy;                      /* the shared run went at the last turn, */
	pid_t pid;                      /* and which it was */
	pid_t mine;                     /* job[0]'s */
	uint64_t held;                  /* a delete's end seen at, */
	bool told;                      /* and its time over at the last turn */
	/* how the last job of a file failed, for its row, until pkg_queue_forget, or it is asked for again; when full the oldest goes */
	struct pkg_failed { char file[PKG_FILE]; unsigned char source; struct pkg_was was; struct pkg_last last; } failed[PKG_QUEUE_MAX];
	unsigned nfailed;
	unsigned ctl, dctl;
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
static inline void pkg_failed_drop(struct pkg_queue *q, int source, const char *file)
{
	for (unsigned i = 0; i < q->nfailed;)
		if (q->failed[i].source == source && !strcmp(q->failed[i].file, file))
			memmove(&q->failed[i], &q->failed[i + 1], (--q->nfailed - i) * sizeof *q->failed);
		else
			i++;
}
/* its file has none: asked for again, it was dropped */
static inline void pkg_failed_add(struct pkg_queue *q, const struct pkg_queue_job *j)
{
	if (q->nfailed == PKG_QUEUE_MAX)
		memmove(&q->failed[0], &q->failed[1], --q->nfailed * sizeof *q->failed);
	struct pkg_failed *const f = &q->failed[q->nfailed++];
	*f = (struct pkg_failed){ .source = j->source, .was = j->was, .last = { j->reason, j->maybe, j->remove, j->io, .needed = j->needed, .free = j->free } };
	memcpy(f->last.location, j->location, sizeof f->last.location);
	memcpy(f->file, j->file, sizeof f->file);
}
/* the page was closed: no row says how its last job failed */
static inline void pkg_queue_forget(struct pkg_queue *q) { q->nfailed = 0; }

static inline bool pkg_was_same(const struct pkg_was *a, const struct pkg_was *b) { return a->mnt == b->mnt && a->ino == b->ino && pkg_same(a->st, b->st); }
/* a row of `source`, as pkg_list.h made it, given its job's state (none, or its deletion: left as it is), and how the last one of that very
 * file failed */
static inline void pkg_queue_mark(const struct pkg_queue *q, struct pkg_row *r, int source)
{
	const int i = pkg_queue_find(q, source, r->file);
	for (unsigned k = 0; k < q->nfailed; k++)
		if (q->failed[k].source == source && !strcmp(q->failed[k].file, r->file) && (pkg_was_same(&q->failed[k].was, &r->was) || q->dctl & PKG_DCTL_LAST_ANY)) {
			r->last = q->failed[k].last;
			break;
		}
	if (i < 0 || (q->job[i].remove && !(q->dctl & PKG_DCTL_MARK)))
		return;
	r->state = !i && q->runs ? PKG_ST_INSTALLING : PKG_ST_QUEUED;
	r->place = r->state == PKG_ST_QUEUED ? (unsigned)i + !q->runs : 0;
}
/* job i ended: out of the queue, to be given by a turn */
static inline void pkg_queue_out(struct pkg_queue *q, unsigned i, enum pkg_job_state state, enum pkg_reason reason)
{
	struct pkg_queue_job j = q->job[i];
	const unsigned all = q->n + q->ended;
	if (!i && j.remove && q->list)
		pkg_list_leave(q->list, 0, NULL);
	j.state = state;
	j.reason = (unsigned char)reason;
	if (state == PKG_JOB_FAILED)
		pkg_failed_add(q, &j);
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

/* the shared run is job[0]'s */
static inline bool pkg_run_mine(const struct pkg_queue *q, const struct copy_run *r)
{
	return (r->at != COPY_IDLE && r->op == (q->job[0].remove ? COPY_OP_DELETE_PACKAGE : COPY_OP_INSTALL) && r->pid == q->mine) || q->ctl & PKG_QCTL_RUN;
}
/* the storages the running job reads and writes, for slow_ask_all (bit k: slow_at.h's number); 0: none, or none runs */
static inline unsigned pkg_queue_stores(const struct pkg_queue *q)
{
	const int k = q->runs ? pkg_target_key(q->job[0].target) : SLOW_NONE;
	return (k == SLOW_NONE ? 0 : 1u << k) | (q->runs && q->job[0].source != PKG_CONSOLE ? 1u << q->job[0].source : 0);
}

/* ---- what the person asks ---- */

/* The bytes the installs of the queue still take of p->free. The internal SSD's `free` is not read while ariel_copy works there (pkg_place.h), so
 * the one that runs counts whole */
static inline unsigned long long pkg_queue_needed(const struct pkg_queue *q, const struct pkg_place *p)
{
	unsigned long long all = 0;
	for (unsigned i = 0; i < q->n; i++) {
		const struct pkg_queue_job *const j = &q->job[i];
		const bool in = !i && q->runs && pkg_target_key(p->target) != SLOW_SSD;
		if (!j->remove && !strcmp(j->target, p->target) && j->target_id == p->id)
			all += j->total - (!in ? 0 : j->done < j->total ? j->done : j->total);
	}
	return all;
}
/* why a row of `source` (pkg_view.at's number) cannot be installed in p now; PKG_R_NONE: it can. PKG_R_NO_SPACE: r->size
 * and pkg_queue_needed are needed, p->free there */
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
	if ((p->can == PKG_PLACE_MISSING || p->can == PKG_PLACE_NOT_ANSWERING || (!p->id && pkg_target_key(p->target) != SLOW_NONE)) &&
	    !(q->ctl & PKG_QCTL_PLACE))
		return PKG_R_LOCATION;
	if (p->can == PKG_PLACE_READ_ONLY && !(q->ctl & PKG_QCTL_PLACE))
		return PKG_R_READ_ONLY;
	if (!strcmp(p->fs, "FAT") && r->size > PKG_FAT_MAX && !(q->ctl & PKG_QCTL_FAT))
		return PKG_R_FAT32;
	const unsigned long long ahead = q->ctl & PKG_QCTL_AHEAD ? 0 : pkg_queue_needed(q, p);
	if ((ahead > p->free || r->size > p->free - ahead) && !(q->ctl & PKG_QCTL_SPACE))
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
	*j = (struct pkg_queue_job){ .state = PKG_JOB_QUEUED, .source = (unsigned char)source, .total = r->size, .was = r->was };
	if (!(q->dctl & PKG_DCTL_LAST_KEPT))
		pkg_failed_drop(q, source, r->file);
	memcpy(j->file, r->file, sizeof j->file);
	memcpy(j->name, r->name, sizeof j->name);
	memcpy(j->id, r->title_id, sizeof j->id);
	memcpy(j->location, p->name, sizeof j->location);
	memcpy(j->target, p->target, sizeof j->target);
	j->source_gen = source == PKG_CONSOLE ? 0 : io->s[source].gen;
	j->target_id = p->id;
	j->target_gen = k == SLOW_NONE ? 0 : io->s[k].gen;
	q->n++;
	return PKG_R_NONE;
}

/* The file of a row of `source` deleted (asked for after the question that names it). PKG_R_NONE: it is a job, whose end comes from a turn. Else
 * nothing is: PKG_R_BUSY, PKG_R_SOURCE its source is gone or does not answer, PKG_R_READ_ONLY a file system usb-write does not write */
static inline enum pkg_reason pkg_queue_delete(struct pkg_queue *q, const struct copy_run *r, const struct slow_io *io, const struct pkg_row *row,
                                               int source)
{
	const bool usb = source != PKG_CONSOLE;
	unsigned i = 0;
	if (usb && (!io->s[source].mounted || slow_silent(io, source)) && !(q->dctl & PKG_DCTL_SOURCE))
		return PKG_R_SOURCE;
	if (!row->was.mnt && !(q->dctl & PKG_DCTL_ID))
		return PKG_R_SOURCE;
	if (usb && strcmp(io->s[source].type, "exfat") && strcmp(io->s[source].type, "vfat") && !(q->dctl & PKG_DCTL_NTFS))
		return PKG_R_READ_ONLY;
	if ((q->runs || r->at == COPY_RUNNING) && !(q->dctl & PKG_DCTL_WORKER))
		return PKG_R_BUSY;
	if (pkg_queue_find(q, source, row->file) >= 0 && !(q->dctl & PKG_DCTL_FILE))
		return PKG_R_BUSY;
	if (q->n + q->ended >= PKG_QUEUE_MAX)
		return q->dctl & PKG_DCTL_FULL ? PKG_R_NONE : PKG_R_BUSY;
	while (i < q->n && (q->job[i].remove || (!i && q->runs) || q->dctl & PKG_DCTL_LAST))
		i++;
	struct pkg_queue_job *const j = &q->job[i];
	memmove(j + 1, j, (q->n + q->ended - i) * sizeof *j);
	*j = (struct pkg_queue_job){ .state = PKG_JOB_QUEUED, .remove = true, .source = (unsigned char)source, .total = row->was.st.size, .was = row->was };
	if (!(q->dctl & PKG_DCTL_LAST_KEPT))
		pkg_failed_drop(q, source, row->file);
	memcpy(j->file, row->file, sizeof j->file);
	memcpy(j->name, row->name, sizeof j->name);
	j->source_gen = usb ? io->s[source].gen : 0;
	q->n++;
	return PKG_R_NONE;
}

/* the running job as ariel_copy says it, paused or not. A package's copy is opened again after its last byte, still in "copying" */
static inline enum pkg_job_state pkg_run_state(const struct pkg_queue *q, const struct copy_run *r)
{
	if (q->job[0].remove)
		return PKG_JOB_DELETING;
	if (!r->state[0])
		return PKG_JOB_CHECKING;
	if (!strcmp(r->state, "copying") && (r->done < r->total || !r->total || q->ctl & PKG_QCTL_PHASE))
		return PKG_JOB_INSTALLING;
	return PKG_JOB_FINISHING;
}
/* false: there is no such job, or it finishes (paused: it can still be), or it is a deletion that runs. true: its end comes from a turn, and is `done` when the cancel came too late */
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
	if (!pkg_run_mine(q, r))                /* over: its end comes */
		return false;
	if (q->job[0].remove && !(q->dctl & PKG_DCTL_CANCEL))
		return false;
	if (pkg_run_state(q, r) == PKG_JOB_FINISHING && !(copy_paused(r) && !(q->ctl & PKG_QCTL_PAUSED)) && !(q->ctl & PKG_QCTL_FINISH))
		return false;
	return q->ctl & PKG_QCTL_DEAF || !copy_cancel(r);
}

/* ---- the turn ---- */

/* the job makes a drive writable */
static inline bool pkg_job_opens(const struct pkg_queue_job *j) { return j->remove ? j->source != PKG_CONSOLE : pkg_target_key(j->target) != SLOW_NONE; }
/* the run's end, in the contract's words */
static inline void pkg_queue_end(struct pkg_queue *q, const struct copy_run *r)
{
	struct pkg_queue_job *const j = &q->job[0];
	const enum copy_placed placed = !(q->ctl & PKG_QCTL_WINDOW) ? copy_placed_of(r) : strcmp(r->status, "ok") ? COPY_PLACED_NO : COPY_PLACED_YES;
	enum pkg_job_state state = PKG_JOB_FAILED;
	enum pkg_reason reason = PKG_R_NONE;
	j->done = r->done, j->total = r->total;
	j->maybe = placed == COPY_PLACED_MAYBE;
	const struct copy_win w = copy_window_of(r->status, r->detail, r->why, r->wctl);
	if (placed == COPY_PLACED_YES) {
		state = PKG_JOB_DONE;
		if (copy_win_done(&w) && !(q->dctl & PKG_DCTL_WIN))
			j->win = w;
		else if (!strcmp(r->status, "lost") && pkg_job_opens(j) && !(q->dctl & PKG_DCTL_WIN))         /* killed as it closed the drive */
			j->win = (struct copy_win){ .at = COPY_WIN_OPEN, .ext1 = pkg_target_key(j->target) == SLOW_SSD };
	} else if (!strcmp(r->status, "cancelled") && !q->have)
		state = PKG_JOB_CANCELLED;
	else if (!strcmp(r->status, "cancelled") || (!strcmp(r->status, "exists") && !(q->ctl & PKG_QCTL_WORDS)))
		reason = PKG_R_INSTALLED;
	else if (!strcmp(r->status, "target-gone") && !(q->ctl & PKG_QCTL_WORDS))
		reason = PKG_R_LOCATION;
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
	printf("[packages] %s%s: %s%s%s%s (%s%s%s)%s%s\n", j->remove ? "file deletion" : "install to ", j->target,
	       state == PKG_JOB_DONE ? "done" : state == PKG_JOB_CANCELLED ? "cancelled" : "failed", reason ? ", " : "", pkg_reason_word[reason],
	       j->maybe ? j->remove ? ", perhaps gone" : ", perhaps in its place" : "", r->status, r->detail[0] ? " " : "", r->detail, r->why[0] ? ": " : "", r->why);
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
	char is[160];
	snprintf(is, sizeof is, "%llu:%llu:%llu:%lld.%09lld", (unsigned long long)j->was.mnt, (unsigned long long)j->was.ino, j->was.st.size, j->was.st.s,
	         j->was.st.ns);
	if (j->remove && q->list && !(q->dctl & PKG_DCTL_LEAVE))
		pkg_list_leave(q->list, j->source, j->file);
	const int k = pkg_target_key(j->target);
	const uint64_t id = k == SLOW_NONE || q->ctl & PKG_QCTL_TARGET ? 0 : j->target_id;
	if (j->remove ? copy_start_is(r, q->prog, q->root, COPY_OP_DELETE_PACKAGE, at, NULL, -1, 0, 0, 0, 0, is, 0, err, sizeof err)
	              : copy_start_is(r, q->prog, q->root, COPY_OP_INSTALL, at, j->target, -1, 0, 0, k == SLOW_SSD ? 0 : id, k == SLOW_SSD ? id : 0,
	                              j->was.mnt && !(q->dctl & PKG_DCTL_IS) ? is : NULL, 0, err, sizeof err)) {
		printf("[packages] %s not started: %s\n", j->remove ? "file deletion" : "install", err);
		copy_init(r);
		if (!(q->ctl & PKG_QCTL_START))
			pkg_queue_out(q, 0, PKG_JOB_FAILED, PKG_R_IO);
		return;
	}
	printf("[packages] %s%s: pid %d\n", j->remove ? "file deletion" : "install to ", j->target, (int)r->pid);
	q->runs = true, q->known = q->have = false;
	q->busy = true, q->pid = q->mine = r->pid;
	j->ran = true;
	j->state = j->remove ? PKG_JOB_DELETING : PKG_JOB_CHECKING;
}
/* the list's look at the file of the first job, a deletion, goes: it ends in PKG_LOOK_MS at most */
static inline bool pkg_queue_looked(const struct pkg_queue *q)
{
	return q->job[0].remove && q->list && pkg_list_reads(q->list, q->job[0].source, q->job[0].file) && !(q->dctl & PKG_DCTL_LOOK);
}

/* The end of the run there now has been told: any but an ok delete's at once, that one's COPY_HOLD_MS after it was seen, and a turn
 * more, as the launcher tells it in its next one. news: the run ended since the last turn */
static inline bool pkg_run_told(struct pkg_queue *q, const struct copy_run *r, bool news)
{
	if (r->at != COPY_ENDED || r->op != COPY_OP_DELETE || strcmp(r->status, "ok") || q->ctl & PKG_QCTL_TOLD)
		return true;
	if (news)
		q->held = slow_now(), q->told = false;
	const bool was = q->told;
	q->told = was || slow_now() - q->held >= COPY_HOLD_MS * 1000000ull;
	return was;
}

/* Once a turn. The job that ended, good until the next turn; NULL: none did */
static inline const struct pkg_queue_job *pkg_queue_turn(struct pkg_queue *q, struct copy_run *r, const struct slow_io *io, bool hold)
{
	/* a run that ended since the last turn: slow_turn may have read the mounts before its drive was closed */
	const bool fresh = (q->busy || q->pid != r->pid) && !(q->ctl & (PKG_QCTL_EARLY | PKG_QCTL_WORKER));
	const bool goes = r->at == COPY_RUNNING, told = pkg_run_told(q, r, q->busy || q->pid != r->pid);
	q->busy = goes, q->pid = r->pid;
	if (q->runs && !pkg_run_mine(q, r)) {
		printf("[packages] %s%s: its end was not seen: another run took its place\n", q->job[0].remove ? "file deletion" : "install to ", q->job[0].target);
		q->job[0].maybe = true;
		pkg_queue_out(q, 0, PKG_JOB_FAILED, PKG_R_IO);
		q->runs = false;
	} else if (q->runs) {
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
	if (q->n && !q->runs && (!goes || q->ctl & PKG_QCTL_WORKER) && !fresh && told && (!hold || q->ctl & PKG_QCTL_HOLD) && !pkg_queue_looked(q))
		pkg_queue_start(q, r, io);
	if (!q->ended)
		return NULL;
	q->last = q->job[q->n];
	memmove(&q->job[q->n], &q->job[q->n + 1], --q->ended * sizeof q->last);
	return &q->last;
}

#endif /* ARIEL_LAUNCHER_PKG_QUEUE_H */
