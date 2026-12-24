/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title folder's size on disk, for the Information sheet (shell/README.md, "Step (e2)").
 * Header-only: used by the launcher and shell/ui_layout_test.
 *
 * The size is what `du -s -B1` reports: the blocks the folder's files and directories take (st_blocks x 512,
 * POSIX's unit for st_blocks on Linux), each inode once (a hard link is not counted twice), symbolic links
 * not followed (the folder itself is resolved first: a registered app is a link, launcher/register.h), other
 * file systems not entered. The largest regular file's length (st_size) comes with it: a FAT drive cannot hold a file
 * of 4 GiB or more (its directory entry keeps a file's size in 32 bits: struct msdos_dir_entry's __le32 size,
 * the kernel's include/uapi/linux/msdos_fs.h), so Options' move asks it (DESIGN.md "Storage"). The walk runs on its own thread (dirsize_start), the menu draws "Counting..."
 * until dirsize_poll hands the result; one walk at a time. dirsize_stop ends one under way: a walk on the internal SSD
 * holds a folder open there, and ext1-write must unmount it before a delete. The walk is a job (launcher/slow_io.h): one
 * whose drive stops answering is left behind, and its folder has no size until it is counted again (dirsize.silent).
 */
#ifndef ARIEL_LAUNCHER_DIRSIZE_H
#define ARIEL_LAUNCHER_DIRSIZE_H

#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "slow_io.h"

#define DIRSIZE_SEEN 4096       /* the inodes with more than one link remembered (beyond: counted again) */

struct dirsize_walk_state {
	const atomic_bool *stop;        /* the walk ends at its next file (NULL: never) */
	unsigned long long bytes, files, largest;
	unsigned nseen;
	struct { dev_t dev; ino_t ino; } seen[DIRSIZE_SEEN];
};
static __thread struct dirsize_walk_state *dirsize_cur;

static int dirsize_visit(const char *path, const struct stat *st, int flag, struct FTW *fw)
{
	(void)path;
	(void)fw;
	struct dirsize_walk_state *w = dirsize_cur;
	if ((w->stop && atomic_load(w->stop)) || slow_over())
		return 1;
	slow_beat();
	if (flag == FTW_NS)
		return 0;
	if (st->st_nlink > 1 && !S_ISDIR(st->st_mode)) {
		for (unsigned i = 0; i < w->nseen; i++)
			if (w->seen[i].dev == st->st_dev && w->seen[i].ino == st->st_ino)
				return 0;
		if (w->nseen < DIRSIZE_SEEN) {
			w->seen[w->nseen].dev = st->st_dev;
			w->seen[w->nseen].ino = st->st_ino;
			w->nseen++;
		}
	}
	w->bytes += (unsigned long long)st->st_blocks * 512ull;
	w->files += S_ISREG(st->st_mode);
	if (S_ISREG(st->st_mode) && (unsigned long long)st->st_size > w->largest)
		w->largest = (unsigned long long)st->st_size;
	return 0;
}

/* The size of dir on disk, in bytes, its regular files and the largest one's length (largest may be NULL); 0, or -1
 * (the folder unreadable). */
static inline int dirsize_walk_until(const char *dir, unsigned long long *bytes, unsigned long long *files,
                                     unsigned long long *largest, const atomic_bool *stop)
{
	char real[PATH_MAX];
	if (!slow_at(dir) || !realpath(dir, real))
		return -1;
	struct dirsize_walk_state *w = calloc(1, sizeof *w);
	if (!w)
		return -1;
	w->stop = stop;
	dirsize_cur = w;
	const int r = nftw(real, dirsize_visit, 32, FTW_PHYS | FTW_MOUNT);
	dirsize_cur = NULL;
	*bytes = w->bytes;
	*files = w->files;
	if (largest)
		*largest = w->largest;
	free(w);
	return r ? -1 : 0;
}
static inline int dirsize_walk(const char *dir, unsigned long long *bytes, unsigned long long *files,
                               unsigned long long *largest)
{
	return dirsize_walk_until(dir, bytes, files, largest, NULL);
}

/* One walk on its own thread. busy: started and not yet handed by dirsize_poll. */
struct dirsize_job {
	struct slow_job j;
	char dir[512];
	int rc;
	unsigned long long bytes, files, largest;
	double ms;
};
struct dirsize {
	struct slow_task task;
	bool busy;
	atomic_bool stop;
	bool silent;                    /* rc -1 because its storage did not answer: no size yet, not a failed one */
	char dir[512];
	int rc;
	unsigned long long bytes, files, largest;
	double ms;
};

static inline void dirsize_run(struct slow_job *j)
{
	struct dirsize_job *d = (struct dirsize_job *)j;
	const uint64_t t0 = slow_now();
	errno = 0;
	d->rc = dirsize_walk_until(d->dir, &d->bytes, &d->files, &d->largest, NULL);
	if (d->rc && !slow_over())
		slow_failed(errno);
	d->ms = (double)(slow_now() - t0) / 1e6;
}
static inline void dirsize_drop(struct slow_job *j) { free(j); }

/* Starts a walk of dir. false: one is running, or no thread. */
static inline bool dirsize_start(struct slow_io *io, struct dirsize *d, const char *dir)
{
	struct dirsize_job *j = d->busy ? NULL : calloc(1, sizeof *j);
	if (!j)
		return false;
	j->j.run = dirsize_run;
	j->j.drop = dirsize_drop;
	snprintf(j->dir, sizeof j->dir, "%s", dir);
	snprintf(d->dir, sizeof d->dir, "%s", dir);
	atomic_store(&d->stop, false);
	return d->busy = slow_start(io, &d->task, &j->j);
}

/* true once the walk has ended (the result in d: rc, bytes, files, ms, for d->dir) or was left behind; the next one may
 * start. */
static inline bool dirsize_poll(struct dirsize *d)
{
	struct dirsize_job *j = d->busy ? (struct dirsize_job *)slow_take(&d->task) : NULL;
	const bool lost = slow_lost(&d->task);
	if (!j && !(d->busy && lost))
		return false;
	d->busy = false;
	d->rc = j ? j->rc : -1;
	d->silent = !j || (j->rc && j->j.refused);
	d->bytes = j ? j->bytes : 0;
	d->files = j ? j->files : 0;
	d->largest = j ? j->largest : 0;
	d->ms = j ? j->ms : 0;
	if (j)
		dirsize_drop(&j->j);
	return true;
}

/* The walk under way told to end, and waited for at most wait_ms (it looks at the flag at each file). Its result is no
 * size: dirsize_stopped, asked when dirsize_poll hands it. true: none is reading any more. */
static inline bool dirsize_stop(struct dirsize *d, unsigned wait_ms)
{
	if (!d->busy)
		return true;
	atomic_store(&d->stop, true);
	if (d->task.j)
		atomic_store(&d->task.j->stop, true);
	for (unsigned k = 0; k < wait_ms && d->task.j && atomic_load(&d->task.j->state) == SLOW_RUN; k++)
		nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
	return !d->task.j || atomic_load(&d->task.j->state) != SLOW_RUN;
}
static inline bool dirsize_stopped(const struct dirsize *d) { return d->rc && atomic_load(&d->stop); }

#endif /* ARIEL_LAUNCHER_DIRSIZE_H */
