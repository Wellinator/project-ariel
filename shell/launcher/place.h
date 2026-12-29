/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - which folder a title is, whatever its path leads to later. Header-only, CPU only; used by the library
 * (library.h, damaged.h: each title's place, taken as its name is read), a question on it (copy_nested.h), its answer
 * (copy_wait.h) and their tests. statx(2) is called by its number: glibc declares it with _GNU_SOURCE alone, which not
 * every user of the library defines.
 *
 * A place is the path with every link resolved, its mount and its inode. A mount's identity is statx(2)'s unique mount id
 * (Linux 6.8, never used again after an unmount): a drive pulled, or another put in its slot, never passes; a remount
 * read-write or read only keeps it. FAT and exFAT make inode numbers up and may give a folder another (iunique,
 * fs/inode.c): not compared there.
 *
 * The internal SSD is taken off and put back by every write on it (ext1-write), so a place there is told by its file
 * system instead of its mount (place_kept): statfs(2) f_fsid, made of its UUID on btrfs and ext4 (Linux 6.18.62
 * fs/btrfs/super.c:1827-1831, fs/ext4/super.c:6905). Another disk there is another place.
 *
 * Not told apart: a block by block clone in the SSD's place; on FAT and exFAT, a folder replaced at the same path of the
 * same mount.
 */
#ifndef ARIEL_LAUNCHER_PLACE_H
#define ARIEL_LAUNCHER_PLACE_H

#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <linux/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>
#include "slow_at.h"

/* A folder: where a path leads with every link resolved, the mount it is on (0: the path does not answer), its inode
 * there (0: not compared, FAT and exFAT) and its file system (copy_fs_id). */
struct copy_place { uint64_t mnt, ino, fs; char real[PATH_MAX]; };

/* The file systems whose inode numbers are made up (include/uapi/linux/magic.h: MSDOS_SUPER_MAGIC, EXFAT_SUPER_MAGIC);
 * copy_run_test has its own, which can take any for one of them. */
#ifndef COPY_PLACE_NO_INO
#define COPY_PLACE_NO_INO(type) ((type) == 0x4d44 || (type) == 0x2011BAB0)
#endif

#ifndef AT_EMPTY_PATH
#define AT_EMPTY_PATH 0x1000            /* include/uapi/linux/fcntl.h; glibc gives it with _GNU_SOURCE alone */
#endif

/* The mount of path from the folder open at `at`, by statx(2)'s flags. 0: it does not answer. */
static inline uint64_t copy_mount_at(int at, const char *path, int flags)
{
#ifdef STATX_MNT_ID_UNIQUE
	const unsigned want = STATX_MNT_ID_UNIQUE;
#else
	const unsigned want = 0x4000u;          /* include/uapi/linux/stat.h, Linux 6.8 */
#endif
	struct statx x;
	if (!syscall(SYS_statx, at, path, flags, want, &x) && (x.stx_mask & want))
		return x.stx_mnt_id;
	if (!syscall(SYS_statx, at, path, flags, STATX_MNT_ID, &x) && (x.stx_mask & STATX_MNT_ID))
		return x.stx_mnt_id;    /* an older kernel (the dev PC) */
	return 0;
}
/* The mount a path is on, links followed. 0: the path does not answer. */
static inline uint64_t copy_mount_of(const char *path)
{
	return slow_at(path) ? copy_mount_at(AT_FDCWD, path, 0) : 0;
}

/* statfs(2) f_fsid as a number */
static inline uint64_t copy_fs_id(const struct statfs *fs)
{
	uint64_t id;
	_Static_assert(sizeof id == sizeof fs->f_fsid, "f_fsid is 64 bits");
	memcpy(&id, &fs->f_fsid, sizeof id);
	return id;
}

/* Where a path leads now. The three are the resolved path's own, so what is compared is what ariel_copy is given. */
static inline void copy_place_of(const char *path, struct copy_place *p)
{
	struct stat st;
	struct statfs fs;
	memset(p, 0, sizeof *p);
	if (!slow_at(path) || !realpath(path, p->real)) {
		slow_failed(errno);
		p->real[0] = 0;
		return;
	}
	p->mnt = copy_mount_of(p->real);
	if (!slow_at(p->real) || statfs(p->real, &fs)) {
		slow_failed(errno);
		p->mnt = 0;             /* gone since */
		return;
	}
	p->fs = copy_fs_id(&fs);
	if (!COPY_PLACE_NO_INO(fs.f_type) && !stat(p->real, &st))
		p->ino = st.st_ino;
}
static inline bool copy_place_same(const struct copy_place *a, const struct copy_place *b)
{
	return a->mnt && a->mnt == b->mnt && a->real[0] && !strcmp(a->real, b->real) && a->ino == b->ino;
}

/* p is on the storage mounted at mp, by its path. */
static inline bool place_on(const struct copy_place *p, const char *mp)
{
	const size_t l = strlen(mp);
	return !strncmp(p->real, mp, l) && (!p->real[l] || p->real[l] == '/');
}
/* The folder read as a is the one at b. ssd: the internal SSD's mount point: there another mount of the same file system
 * is the same storage; anywhere else another mount is another drive. */
static inline bool place_kept(const struct copy_place *a, const struct copy_place *b, const char *ssd)
{
	if (!place_on(a, ssd))
		return copy_place_same(a, b);
	return a->mnt && b->mnt && a->fs == b->fs && a->ino == b->ino && !strcmp(a->real, b->real);
}
/* path leads to another folder than the one read as a, so what was read there is to be read again. A path that does not
 * answer has not moved: its registration is dropped instead (register.h reg_prune). */
static inline bool place_moved(const struct copy_place *a, const char *path, const char *ssd)
{
	struct copy_place now;
	copy_place_of(path, &now);
	return now.mnt && !place_kept(a, &now, ssd);
}

#endif /* ARIEL_LAUNCHER_PLACE_H */
