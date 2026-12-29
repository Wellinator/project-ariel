/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - an answer of Copy, Move or Delete kept while the error report is saved, and the log of the runs that
 * failed. Header-only, CPU only; used by launcher.c and shell/copy_run_test (both define _GNU_SOURCE: statx).
 *
 * The wait. Every answer is kept first (struct copy_ask) and started by copy_wait_turn, the same turn when nothing holds
 * it. Held:
 *   - while ariel_report goes (launcher/report_run.h): usb-write opens a drive for one writer on the whole board, so it
 *     would refuse the run. Started whatever the report's result; the report's own limit bounds the wait: SIGTERM after
 *     REPORT_TIMEOUT_MS, SIGKILL REPORT_TIMEOUT_KILL_MS later;
 *   - while a title is open (behind Home, or its launch screen up). The pause (copy_run.h copy_pause_plan) would not make
 *     a start right: it stops ariel_copy with SIGSTOP, perhaps before it holds the folder it was given, and the signal
 *     does not reach the write helper ariel_copy runs;
 *   - while something in the launcher still reads the internal SSD, for a delete there (launcher/ssd_guard.h);
 *   - while its folder's drive has not answered yet, for launcher/slow_io.h's limit at most (launcher.c copy_wait_go);
 *   - for good once the launcher is told to stop.
 * Shown as waiting (home.h copy_view_wait, copy_view_held, copy_view_drive), and it can be cancelled there.
 *
 * The folder. The answer keeps the very folder its question was on (launcher/place.h: the path with every link
 * resolved, its mount and its inode), not only the library's link: while an answer waits that link can come to lead to another copy
 * with the same title id. At the start all three are compared again, with the title in the library and the target's mount
 * (copy_wait_check), and ariel_copy is given that folder, never the link, with --at to compare it once more as it
 * takes hold of it (copy_ask_start).
 *
 * The log. <root>/system_data/priv/arielos/copy-errors.log, beside the user's settings: one line for each run that
 * failed, "<UTC date> <operation> <title id, a package's file, or -> | <end line> | <usb-write's reason or ->", the newest last. At most
 * COPY_LOG_MAX bytes: the oldest lines go first. Each write is a new file synced and renamed over the old, so a power cut
 * leaves one of the two. Its texts are the ones the launcher's log has. Written on a thread of its own (copy_log_post): the
 * console's storage can be a USB stick, whose fsync may take seconds; the exit waits for it, for a while.
 *
 * The controls: COPY_WCTL_* (launcher/copy_run.h).
 */
#ifndef ARIEL_LAUNCHER_COPY_WAIT_H
#define ARIEL_LAUNCHER_COPY_WAIT_H

#include <limits.h>
#include <pthread.h>
#include <sys/stat.h>
#include "copy_run.h"
#include "place.h"

/* What a turn finds (copy_wait_turn). */
enum copy_wait_do { COPY_WAIT_NONE, COPY_WAIT_START, COPY_HOLD_STOP, COPY_HOLD_RUN, COPY_HOLD_REPORT, COPY_HOLD_TITLE,
	            COPY_HOLD_SSD, COPY_HOLD_DRIVE };

struct copy_ask {
	bool on;                        /* it waits */
	enum copy_wait_do hold;         /* for what (the page's words) */
	bool list;                      /* given in Settings > Storage (the log's words) */
	enum copy_op op;
	char dir[512], id[64];          /* the title's library folder and its title id */
	char target[16];                /* set_ask_target's ("": a delete) */
	unsigned store;                 /* the storage it is on (launcher/settings.h store_id) */
	bool bad;                       /* a damaged title (launcher/damaged.h): not in the library */
	long with;                      /* a delete's --with-nested: the games its question named (-1: none) */
	struct copy_place at;           /* the folder its question was on */
	uint64_t dst_mnt;               /* the target's mount (0: none) */
	bool late;                      /* at is from before the internal SSD was mounted again: taken anew at the start */
};

/* The mount of a target of a run with this --root ("console": /user/app; "usb<N>": /mnt/usb<N>); 0 for a delete. */
static inline uint64_t copy_target_mount(const char *root, const char *target)
{
	char p[PATH_MAX + 32];
	if (!target[0])
		return 0;
	snprintf(p, sizeof p, "%s/%s%s", !strcmp(root, "/") ? "" : root, strcmp(target, "console") ? "mnt/" : "user/app",
	         strcmp(target, "console") ? target : "");
	return copy_mount_of(p);
}

/* stop: the launcher is told to end; report, run: ariel_report, ariel_copy run; title: one is open or its launch
 * screen is up. */
struct copy_wait_now { bool stop, report, run, title; };
static inline enum copy_wait_do copy_wait_turn(const struct copy_ask *a, const struct copy_wait_now *now, unsigned wctl)
{
	if (!a->on)
		return COPY_WAIT_NONE;
	if (now->stop && !(wctl & COPY_WCTL_NO_STOP))
		return COPY_HOLD_STOP;
	if (now->run)
		return COPY_HOLD_RUN;
	if (now->report && !(wctl & COPY_WCTL_NO_WAIT))
		return COPY_HOLD_REPORT;
	return now->title && !(wctl & COPY_WCTL_NO_TITLE) ? COPY_HOLD_TITLE : COPY_WAIT_START;
}

/* Why an answer given now starts nothing: copy_refusal_of's, or another answer that waits (for the report, for the open
 * title, or about to start). sweeping: the start's sweep is about to run (ssd_guard.h). */
static inline enum copy_refuse copy_ask_refusal(const struct copy_ask *a, bool sweeping, const struct copy_run *cur,
                                                const char *root, bool target_ok, unsigned ctl)
{
	if (a->on)
		return a->hold == COPY_HOLD_TITLE ? COPY_REFUSE_PAUSED : a->hold == COPY_HOLD_REPORT ? COPY_REFUSE_WAITING
		                                                                                 : COPY_REFUSE_BUSY;
	return sweeping ? COPY_REFUSE_SWEEP : copy_refusal_of(cur, root, target_ok, ctl);
}

/* At the start: listed, the library still has a game in that folder with that title id; src, where the folder leads now;
 * dst, the target's mount now. */
enum copy_wait_lost { COPY_WAIT_SAME, COPY_WAIT_TITLE, COPY_WAIT_TARGET };
static inline enum copy_wait_lost copy_wait_check(const struct copy_ask *a, bool listed, const struct copy_place *src,
                                                  uint64_t dst, unsigned wctl)
{
	if (wctl & COPY_WCTL_NO_RECHECK)
		return COPY_WAIT_SAME;
	if (!listed || !src->mnt || src->mnt != a->at.mnt || (!(wctl & COPY_WCTL_MOUNT_ONLY) && !copy_place_same(src, &a->at)))
		return COPY_WAIT_TITLE;
	return a->target[0] && (!dst || dst != a->dst_mnt) ? COPY_WAIT_TARGET : COPY_WAIT_SAME;
}
static inline enum copy_wait_lost copy_ask_check(const struct copy_ask *a, bool listed, const char *root, unsigned wctl)
{
	struct copy_place now;
	copy_place_of(a->dir, &now);
	return copy_wait_check(a, listed, &now, copy_target_mount(root, a->target), wctl);
}

/* ariel_copy on the answer: the folder the question was on, by its own path and --at. 0, or -1 with why in err. */
static inline int copy_ask_start(struct copy_run *r, const char *prog, const char *root, const struct copy_ask *a, unsigned wctl,
                                 char *err, size_t errn)
{
	const char *target = a->op == COPY_OP_DELETE ? NULL : a->target;
	if (wctl & COPY_WCTL_BY_LINK)
		return copy_start_with(r, prog, root, a->op, a->dir, target, a->with, 0, err, errn);
	if (!a->at.mnt || !a->at.real[0]) {
		snprintf(err, errn, "the question's folder is not known");
		return -1;
	}
	return copy_start_at(r, prog, root, a->op, a->at.real, target, a->with, a->at.mnt, a->at.ino, 0, err, errn);
}
static inline void copy_wait_lost_text(enum copy_wait_lost why, enum copy_op op, const char *title, const char *to, char *out,
                                       size_t n)
{
	if (why == COPY_WAIT_TARGET)
		snprintf(out, n, "%.100s was not %s: %s was removed or changed", title, copy_done_word[op], to);
	else
		snprintf(out, n, "%.100s was not %s: it was removed or changed", title, copy_done_word[op]);
}

/* The start's sweep, once, when nothing else could hold a drive: no run, no report, no answer waiting. (A Save pressed
 * while it goes: report_run.h report_press_beside.) */
static inline bool copy_sweep_due(bool done, const char *root, bool copy_runs, bool report_runs, bool waits, unsigned wctl)
{
	return !done && root[0] && !copy_runs && ((!report_runs && !waits) || (wctl & COPY_WCTL_SWEEP_ANY));
}

/* ---- the log ---- */
#define COPY_LOG_NAME "copy-errors.log"
#define COPY_LOG_MAX  16384u            /* the file's bytes at most */
#define COPY_LOG_LINE 640u              /* a line's at most */

/* A run to log: any end but ok and the user's own cancel, and those too when the drive's helper refused something. */
static inline bool copy_log_wanted(const struct copy_run *r, unsigned wctl)
{
	return (strcmp(r->status, "ok") && strcmp(r->status, "cancelled")) || r->why[0] || (wctl & COPY_WCTL_LOG_ALL);
}

/* One line appended to dir's log (dir made when missing). 0, or -1 with why in err. */
static inline int copy_log_add(const char *dir, time_t now, enum copy_op op, const char *id, const char *end, const char *why,
                               unsigned wctl, char *err, size_t errn)
{
	static char b[COPY_LOG_MAX + COPY_LOG_LINE];
	const size_t max = (wctl & COPY_WCTL_LOG_GROWS) ? sizeof b : COPY_LOG_MAX;
	char p[PATH_MAX], tmp[PATH_MAX + 8], line[COPY_LOG_LINE], date[32];
	struct tm tm;
	struct stat st;
	if (!dir[0] || (size_t)snprintf(p, sizeof p, "%s/%s", dir, COPY_LOG_NAME) >= sizeof p) {
		snprintf(err, errn, "no folder for it");
		return -1;
	}
	gmtime_r(&now, &tm);
	strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%SZ", &tm);
	int l = snprintf(line, sizeof line - 1, "%s %s %.63s | %.300s | %.200s", date, copy_op_word[op], id && id[0] ? id : "-",
	                 end, why && why[0] ? why : "-");
	if (l < 0 || (size_t)l > sizeof line - 2)
		l = (int)sizeof line - 2;
	for (int k = 0; k < l; k++)
		if ((unsigned char)line[k] < 0x20 || line[k] == 0x7f)
			line[k] = '?';
	line[l++] = '\n';
	for (char *s = p + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(p, 0755);
		*s = '/';
	}
	/* what is kept: the newest whole lines that leave room for this one */
	size_t n = 0;
	int fd = open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode)) {
		const size_t room = max - (size_t)l;
		const off_t from = st.st_size > (off_t)room ? st.st_size - (off_t)room : 0;
		/* one byte before: a cut that falls on a line's start keeps that line */
		char before = '\n';
		if (from && pread(fd, &before, 1, from - 1) != 1)
			before = 0;
		for (ssize_t got; n < room && (got = pread(fd, b + n, room - n, from + (off_t)n)) > 0;)
			n += (size_t)got;
		if (before != '\n') {
			const char *nl = memchr(b, '\n', n);
			const size_t cut = nl ? (size_t)(nl - b) + 1 : n;
			memmove(b, b + cut, n - cut);
			n -= cut;
		}
	}
	if (fd >= 0)
		close(fd);
	memcpy(b + n, line, (size_t)l);
	n += (size_t)l;
	snprintf(tmp, sizeof tmp, "%s.tmp", p);
	unlink(tmp);
	fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	size_t w = 0;
	for (ssize_t put; fd >= 0 && w < n && (put = write(fd, b + w, n - w)) > 0;)
		w += (size_t)put;
	const bool ok = fd >= 0 && w == n && !fsync(fd);
	const int e = errno;
	if (fd >= 0)
		close(fd);
	if (!ok || rename(tmp, p)) {
		snprintf(err, errn, "%s: %s", p, strerror(ok ? errno : e));
		unlink(tmp);
		return -1;
	}
	if ((fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) {
		fsync(fd);
		close(fd);
	}
	return 0;
}

/* The lines waiting to be written, in order, by a thread that ends with the last of them. */
#define COPY_LOG_QUEUE 8u
struct copy_log_item { char dir[PATH_MAX]; time_t now; enum copy_op op; char id[64], end[400], why[256]; };
struct copy_log {
	pthread_mutex_t mu;
	pthread_cond_t cv;
	bool runs;                      /* the thread goes */
	unsigned n;                     /* q[0 .. n - 1]; q[0] stays until it is written */
	struct copy_log_item q[COPY_LOG_QUEUE];
	unsigned slow_ms;               /* the test's slow storage */
	unsigned wctl;
};
#define COPY_LOG_INIT { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER }
static void *copy_log_thread(void *arg)
{
	struct copy_log *l = arg;
	pthread_mutex_lock(&l->mu);
	while (l->n) {
		const struct copy_log_item i = l->q[0];
		pthread_mutex_unlock(&l->mu);
		char err[PATH_MAX + 64];
		if (l->slow_ms)
			usleep(l->slow_ms * 1000u);
		if (copy_log_add(i.dir, i.now, i.op, i.id, i.end, i.why, l->wctl, err, sizeof err))
			printf("[copy] %s not written: %s\n", COPY_LOG_NAME, err);
		pthread_mutex_lock(&l->mu);
		memmove(l->q, l->q + 1, --l->n * sizeof l->q[0]);
	}
	l->runs = false;
	pthread_cond_broadcast(&l->cv);
	pthread_mutex_unlock(&l->mu);
	return NULL;
}
/* One line to write, never waiting for the storage. false: too many wait, or no thread (the launcher's own log has it). */
static inline bool copy_log_post(struct copy_log *l, const char *dir, time_t now, enum copy_op op, const char *id,
                                 const char *end, const char *why)
{
	pthread_t th;
	pthread_attr_t at;
	pthread_mutex_lock(&l->mu);
	bool ok = l->n < COPY_LOG_QUEUE;
	if (ok) {
		struct copy_log_item *i = &l->q[l->n++];
		i->now = now;
		i->op = op;
		snprintf(i->dir, sizeof i->dir, "%s", dir);
		snprintf(i->id, sizeof i->id, "%s", id ? id : "");
		snprintf(i->end, sizeof i->end, "%s", end);
		snprintf(i->why, sizeof i->why, "%s", why ? why : "");
		if (!l->runs) {
			ok = !pthread_attr_init(&at);
			if (ok) {
				pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
				ok = l->runs = !pthread_create(&th, &at, copy_log_thread, l);
				pthread_attr_destroy(&at);
			}
			if (!ok)
				l->n--;
		}
	}
	pthread_mutex_unlock(&l->mu);
	return ok;
}
/* The launcher's end: the lines still to write waited for, ms at most. true: all written. */
static inline bool copy_log_flush(struct copy_log *l, unsigned ms)
{
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_sec += ms / 1000u;
	t.tv_nsec += (long)(ms % 1000u) * 1000000l;
	if (t.tv_nsec >= 1000000000l) {
		t.tv_sec++;
		t.tv_nsec -= 1000000000l;
	}
	pthread_mutex_lock(&l->mu);
	while (l->runs && !pthread_cond_timedwait(&l->cv, &l->mu, &t))
		;
	const bool done = !l->runs;
	pthread_mutex_unlock(&l->mu);
	return done;
}

#endif /* ARIEL_LAUNCHER_COPY_WAIT_H */
