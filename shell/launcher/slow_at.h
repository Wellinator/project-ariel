/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a storage that may stop answering: what a worker thread says before it touches one. Header-only, CPU
 * only; the menu thread's side is launcher/slow_io.h, the rule and the list of calls shell/docs/slow-drives.md.
 *
 * A file call on a drive that stopped answering does not return, nor can its thread be killed (state D), until the drive
 * answers or is removed. So the launcher's calls that can reach a drive's or the internal SSD's folders are made by a
 * job (struct slow_job) on a thread that can be left behind. The code that makes them is shared with programs that have
 * no jobs (ariel_copy, the tests): it calls slow_at(path) first, which outside a job only says "go on". In a job it
 * tells the menu thread which storage the thread is about to wait for and since when, and refuses (false, errno EIO)
 * a storage that is not answering, one the launcher must keep off (a delete on the SSD), and everything once the job was
 * left behind.
 */
#ifndef ARIEL_LAUNCHER_SLOW_AT_H
#define ARIEL_LAUNCHER_SLOW_AT_H

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SLOW_SSD  8                     /* /mnt/ext1; 0 .. 7: /mnt/usb<k> */
#define SLOW_N    9
#define SLOW_GENS 8                     /* mounts of one slot told apart in slow_set.left */
#define SLOW_NONE (-1)                  /* the storage the launcher itself is on, and everything else */

/* What the jobs read of the menu thread's. root and links are set once, before the first job. */
struct slow_set {
	char root[256];                 /* the system root on the host ("" for "/") */
	char links[PATH_MAX];           /* the library's folder: its links are read, as those of the console's folders */
	atomic_uint silent;             /* bit k: storage k does not answer */
	atomic_uint closed;             /* bit k: nothing may look at it now (launcher/ssd_guard.h) */
	/* the threads left behind whose call has not returned yet: by storage and mount (slow_store.gen), and on no storage
	 * known by name */
	atomic_int left[SLOW_N][SLOW_GENS], left_other;
};

enum { SLOW_RUN, SLOW_DONE, SLOW_LEFT };
struct slow_job {
	const struct slow_set *set;
	void (*run)(struct slow_job *);         /* on the job's thread */
	void (*drop)(struct slow_job *);        /* frees it: the one who has it last (the menu, or the thread once left) */
	atomic_int state;
	atomic_int at;                          /* 1 + the storage a call may be waiting for (0: none) */
	atomic_ullong beat;                     /* CLOCK_MONOTONIC ns as that call began */
	atomic_bool stop;                       /* told to end at its next file */
	atomic_int *left;                       /* the count it is in once left behind (slow_leave) */
	unsigned refused;                       /* the storages it was not let into: what it says of them is not known */
	unsigned failed;                        /* those where a call ended with an error that is not "not there" */
};
static __thread struct slow_job *slow_me;       /* the job of this thread (NULL: none, the menu thread) */

static inline uint64_t slow_now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* The storage of a path by its text: no file is looked at. */
static inline int slow_key_text(const char *root, const char *p)
{
	const size_t n = strlen(root);
	if (strncmp(p, root, n))
		return SLOW_NONE;
	p += n;
	if (!strncmp(p, "/mnt/usb", 8) && p[8] >= '0' && p[8] < '0' + SLOW_SSD && (!p[9] || p[9] == '/'))
		return p[8] - '0';
	return !strncmp(p, "/mnt/ext1", 9) && (!p[9] || p[9] == '/') ? SLOW_SSD : SLOW_NONE;
}
/* A folder whose links slow_key may read: the console's own storage (its mounts are os/init/init.c's) and the library's
 * folder. Anything else is not read: it may be a file system that does not answer either. at: a path without a link. */
static inline bool slow_reads(const struct slow_set *s, const char *at)
{
	static const char *const own[] = { "/user", "/data", "/system_data", "/mnt/ariel" };
	const size_t n = strlen(s->root), l = strlen(s->links);
	if (l && !strncmp(at, s->links, l) && (!at[l] || at[l] == '/'))
		return true;
	if (strncmp(at, s->root, n))
		return false;
	at += n;
	for (unsigned k = 0; k < sizeof own / sizeof own[0]; k++) {
		const size_t o = strlen(own[k]);
		if (!strncmp(at, own[k], o) && (!at[o] || at[o] == '/'))
			return true;
	}
	return false;
}
#define SLOW_HOPS 16                    /* links followed for one path; more: no storage is named */
/* The storage a path is on, its links followed by their text: each name is looked at in the console's folders only
 * (slow_reads), and the path is a storage's as soon as its text is, so nothing on a drive is touched. */
static inline int slow_key(const struct slow_set *s, const char *p)
{
	const size_t n = strlen(s->root), ln = strlen(s->links);
	char at[PATH_MAX], rest[PATH_MAX], to[PATH_MAX], next[PATH_MAX];
	int k = slow_key_text(s->root, p);
	if (k != SLOW_NONE)
		return k;
	/* a library's folder outside the root (--games) begins at itself */
	const bool lib = ln && !strncmp(p, s->links, ln) && p[ln] == '/';
	const size_t base = lib ? ln : n;
	if ((!lib && strncmp(p, s->root, n)) || strlen(p) >= sizeof rest)
		return SLOW_NONE;
	memcpy(at, p, base);
	at[base] = 0;
	snprintf(rest, sizeof rest, "%s", p + base);
	const char *r = rest;
	for (unsigned hops = 0;;) {
		r += strspn(r, "/");
		const size_t c = strcspn(r, "/"), l = strlen(at);
		if (!c)
			return SLOW_NONE;
		if (c == 1 && r[0] == '.') {
			r++;
			continue;
		}
		if (c == 2 && r[0] == '.' && r[1] == '.') {
			char *up = strrchr(at, '/');
			if (up)
				*up = 0;
			r += 2;
			continue;
		}
		/* the names in / and in /mnt are taken as they are, not looked at: a mount point may be among them */
		const bool reads = slow_reads(s, at);
		if ((!reads && l != n && strcmp(at + n, "/mnt")) || l + 1 + c >= sizeof at)
			return SLOW_NONE;
		at[l] = '/';
		memcpy(at + l + 1, r, c);
		at[l + 1 + c] = 0;
		r += c;
		k = slow_key_text(s->root, at);
		if (k != SLOW_NONE)
			return k;
		if (!reads)
			continue;
		const ssize_t t = readlink(at, to, sizeof to - 1);
		if (t < 0 && errno != EINVAL)           /* not there */
			return SLOW_NONE;
		if (t <= 0)
			continue;
		to[t] = 0;
		at[l] = 0;                              /* a relative link begins in its own folder */
		const char *from = to;
		if (to[0] == '/') {
			if (strncmp(to, s->root, n))
				return SLOW_NONE;
			memcpy(at, s->root, n);
			at[n] = 0;
			from += n;
		}
		if (++hops > SLOW_HOPS || strlen(from) + strlen(r) >= sizeof next)
			return SLOW_NONE;
		strcpy(next, from);
		strcat(next, r);
		strcpy(rest, next);
		r = rest;
	}
}

/* The job goes on: a long walk's next file. */
static inline void slow_beat(void)
{
	if (slow_me)
		atomic_store(&slow_me->beat, slow_now());
}
/* Nothing is waited for from here (the storage the launcher is on, work in memory). */
static inline void slow_off(void)
{
	if (slow_me)
		atomic_store(&slow_me->at, 0);
}
/* The job was left behind or told to end: it stops as soon as it can. */
static inline bool slow_over(void)
{
	return slow_me && (atomic_load(&slow_me->state) == SLOW_LEFT || atomic_load(&slow_me->stop));
}

/* Before a file call on path. false: do not make it. `at` is stored before the masks are read, and the menu thread closes
 * a storage before it reads `at`: one of the two sees the other. */
static inline bool slow_at(const char *path)
{
	struct slow_job *j = slow_me;
	if (!j)
		return true;
	const int k = slow_key(j->set, path);
	atomic_store(&j->beat, slow_now());
	atomic_store(&j->at, k + 1);
	const unsigned bit = k < 0 ? 0 : 1u << k;
	if (!slow_over() && !((atomic_load(&j->set->silent) | atomic_load(&j->set->closed)) & bit))
		return true;
	j->refused |= bit;
	atomic_store(&j->at, 0);
	errno = EIO;
	return false;
}

/* errno after a failed call says that the file is not there (else: not known, the drive failed or did not answer). */
static inline bool slow_absent(int e)
{
	return e == ENOENT || e == ENOTDIR || e == ELOOP || e == EACCES || e == ENAMETOOLONG;
}
/* A call failed with errno e: true when that says nothing about the file; its storage is then looked at by the menu. */
static inline bool slow_failed(int e)
{
	if (slow_absent(e) || !e)
		return false;
	const int k = slow_me ? atomic_load(&slow_me->at) - 1 : -1;
	if (k >= 0)
		slow_me->failed |= 1u << k;
	return true;
}

static inline DIR *slow_opendir(const char *path)
{
	return slow_at(path) ? opendir(path) : NULL;
}

#endif /* ARIEL_LAUNCHER_SLOW_AT_H */
