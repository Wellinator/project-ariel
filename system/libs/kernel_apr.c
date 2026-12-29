// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: APR file ids (sceKernelAprResolveFilepaths*, sceKernelAprGetFileSize and
 * sceKernelAprGetFileStat),
 * the first half of the PS5's own file-read path: a title resolves paths to file ids once, then
 * reads by id through command buffers it records with libSceAmpr (ampr.c) and submits with
 * sceKernelAprSubmitCommandBuffer*, waiting with sceKernelAprWaitCommandBuffer. Sources, evidence level 3: AnyPS5 6c1efc7
 * core/libs/prx/libkernel/Apr/src/Apr.cpp (read, not copied). Not in Kyty (a PS4 emulator; APR is
 * the PS5's). research/libkernel-spec/apr.md.
 *
 * The model:
 * - File ids: a path goes through the mounts sceKernelOpen uses. The first time a file is resolved it
 *   takes the next id, from 0; the same file keeps that id whatever path names it. An id is not a
 *   descriptor: a title resolves thousands of files, more than a process may have open. The id keeps
 *   what names the file (its Linux path, device, inode and creation time), and a read opens it for the
 *   time it needs, through at most APR_OPEN_MAX open files (research/libkernel-spec/apr.md, "The files
 *   behind the ids"). A file no longer there, or another file in its place, stops the run by name.
 * - The path calls (research/clean-room/lot5-ampr.md, section 6): four stop at the first path that
 *   fails (-1, ENOENT, its index in *error_index, the slots after it untouched), the four ForEach
 *   calls try every path and return how many resolved. A failed slot holds the id 0xFFFFFFFF and the
 *   size 0. A prefix goes directly before each path. The failure answers come from one emulator and
 *   were not measured; no title in the board's logs has reached one.
 *   APR_PATH_MUTATION n (test_ampr.c's controls, never in a real build) breaks one rule: 1 a plain
 *   call goes on after a failure, 2 ForEach returns the count asked, 3 the prefix is ignored, 4 an
 *   unknown id in sceKernelAprGetFileSize answers EINVAL, 5 the joined path's buffer is a byte short,
 *   6 a joined path too long is looked up cut, 7 sceKernelAprGetFileStat looks at its pointer before
 *   the id, 8 every resolved file stays open, 9 a file opened again is not compared with the one
 *   resolved, 10 a file in use can be closed, 11 the size of an id is looked at with the raise not
 *   deferred, 12 a file is opened with the lock held, 13 a creation time on exFAT is compared as read.
 * - Submission: the recorded bytes are copied and queued, and run asynchronously as the console's APR
 *   unit does. Each priority value has a queue and an Ariel worker thread of its own, made at its first
 *   submission: buffers of one priority run in submission order, those of different priorities at the
 *   same time (research/libkernel-spec/apr.md, "A queue per priority"). Title D depends on it: it waits
 *   for its urgent reads (priority 1) with many of its background ones (priority 3) queued before them.
 *   Which of two priorities comes first where they meet (the disk, the CPU) is left to Linux: no source
 *   gives the console's order. A queue takes APR_QUEUE_MAX buffers; the next submission waits for room,
 *   unless a wait command holds the queue (what it waits for may come from the submitting thread). Each
 *   submission gets an id, counting from 1 over all the queues;
 *   sceKernelAprWaitCommandBuffer(id) returns when that submission has run, whatever the others do, at
 *   once for an id not issued yet (Apr.cpp:803-807, 925-928). The AndGetResult form writes
 *   0 to *result (:917-923). A null buffer or output pointer is -1 / EINVAL.
 *   APR_QUEUE_MUTATION n (test_ampr.c's controls) breaks one rule: 1 one queue for every priority, 2 a
 *   queue per submission, 3 a wait looks at the last buffer to end, of any priority, 4 a counter is
 *   changed without its lock, 5 a pair of counters is read one at a time, 6 a wait returns the first
 *   time a buffer of its queue ends, 7 a wait finds only the buffer that runs, 8 a queue takes any
 *   number of buffers, 9 a submission waits for room in a held queue too, 10 a waiting thread's
 *   exception runs with g_q held, 11 a hold does not wake the submissions that wait for room.
 * - ReadFile: pread from the id's file into the destination; bytes past the end of the file
 *   read as zero (Apr.cpp:200-201). An unknown id, an unknown record or a read error stops the run
 *   naming it (AnyPS5 aborts on each, :176-197, 640-660).
 * - WriteKernelEventQueue: triggers the queue's (ident, EVFILT_AMPR) event with the record's data
 *   as the kevent's data, when the run reaches the record (Apr.cpp:663-667). AnyPS5 keeps a list
 *   of pending triggers per event (Equeue.cpp:853-862); Ariel's queue keeps one, so a second
 *   trigger before the title has waited replaces the data (FreeBSD's EV_CLEAR coalescing): the run
 *   prints a line when that happens, to see on the board whether a title depends on the list. A
 *   queue or event the title has not registered is a line too (AnyPS5 ignores the answer).
 * - Lot 7, the other records (apr_cmd.h), each in its place in the buffer: WriteAddress stores 64
 *   bits (Apr.cpp:191-194); WriteAddressFromTimeCounter stores sceKernelGetProcessTimeCounter()
 *   (:669-673); Nop, the markers and MapEnd do nothing (:577-582, 598-601, 638-639). The counters
 *   (32 bits each, process wide, written by field and operation, read into an address alone or as
 *   a pair), the two waits (the run held until the compare holds) and the gather and scatter reads
 *   (the file, and the destination or the offset, from where the read before them in the same
 *   buffer ended; a stop by name with no read before them; ResetGatherScatterState forgets that
 *   read) follow research/clean-room/kernel_apr.md, the interface as that specification states it;
 *   how they run is Ariel's own (the clean-room rewrite of 2026-12-20).
 * - A wait holds the later buffers of its own priority; one of another priority runs meanwhile and may
 *   satisfy it. A wait still unsatisfied after a second prints a line.
 * - Stops by name: a write recorded at_start (no source runs it any differently from one on
 *   completion; AnyPS5 aborts on it for WriteAddress), and MapBegin / MapDirectBegin (AnyPS5 maps
 *   direct memory from its AMM pool into its AMM address range, :480-505; Ariel has neither yet).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/futex.h>
#include <linux/magic.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#include "apr_cmd.h"
#include "process.h"

#ifndef APR_PATH_MUTATION
#define APR_PATH_MUTATION 0
#endif
#ifndef APR_QUEUE_MUTATION
#define APR_QUEUE_MUTATION 0
#endif

#define BSD_ENOENT 2
#define BSD_EINVAL 22
#define BSD_ENFILE 23
#define BSD_EMFILE 24
#define BSD_EOPNOTSUPP 45
#define INVALID_ID 0xFFFFFFFFu
#define SCE_ENOENT ((int)0x80020002u)

/* kernel_file.c */
struct ps5_stat;
int ariel_file_open_ro(const char *path);
bool ariel_file_is_app0(int fd);
int ariel_file_open_host_ro(const char *host, bool app0);
void ariel_file_close_ro(int fd);
int ariel_file_stat_fd(int fd, struct ps5_stat *out);

/* Ariel's choice: files kept open for the reads at one time, of the descriptors the title shares */
#define APR_OPEN_MAX 32

/* which file it is. A creation time tells a file from one made later in its place with the inode number
 * the first gave back. FAT and exFAT (a USB drive a title plays from) have no inode numbers: Linux
 * makes one up each time the file comes back to memory (iunique in fs/fat/inode.c and
 * fs/exfat/inode.c), so there the path stands for it, in any case, as those file systems compare names.
 * What is compared must be the same after Linux drops the file from memory and reads it again
 * (Linux 6.18.62; the table is in apr.md, "The files behind the ids"). ext4 and btrfs keep the whole
 * creation time; FAT and exFAT keep steps of 10 ms (FAT_STEP_NS), and an exFAT file with nothing
 * written in it keeps another one than Linux shows until then: exfat_add_entry takes the entry's time
 * before it searches the directory, exfat_create the one in memory after, and only a later write puts
 * that on the drive. An empty file has no content to take for another's, so there the path is enough */
struct apr_name {
	char *host;             /* the Linux path, no symbolic link in it */
	dev_t dev;
	uint64_t ino;
	int64_t born_s;
	uint32_t born_ns;       /* both 0 when the file system keeps no creation time */
	bool made_up_ino;       /* FAT or exFAT */
	bool empty;
};
#define FAT_STEP_NS 10000000u   /* fs/fat/misc.c fat_time_unix2fat, fs/exfat/misc.c exfat_set_entry_time */

struct apr_file {
	struct apr_name name;
	uint64_t size;
	bool app0;
	int fd;                 /* -1: not open now; FD_OPENING */
	uint32_t users;         /* reads going on: not closed until 0 */
	uint64_t used;          /* g_uses at its last use */
};

/* a thread is opening it, without the lock: it has its place in g_open and a user, so nothing closes it */
#define FD_OPENING (-2)

/* on a title's thread taken only with the raise deferred: its handler may end the thread */
static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;
static struct apr_file *g_files;
static uint32_t g_nfiles, g_cap;
/* the ids whose file is open or being opened, and a file no longer in use or whose opening ended (all
 * under g_lk) */
static uint32_t g_open[APR_OPEN_MAX], g_nopen;
static uint64_t g_uses;
static pthread_cond_t g_idle = PTHREAD_COND_INITIALIZER;

static int fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

/* stops the run about a file; the lock is not held */
static void stop_file(const char *what, const char *path, const char *why)
{
	char line[PATH_MAX + 400];
	snprintf(line, sizeof line, "APR: %s \"%s\": %s\n", what, path, why);
	ariel_stop(line);
}

#define NO_DESCRIPTOR(e) ((e) == BSD_ENFILE ? \
	"Linux has no open file left (ENFILE, errno 23); the file may well exist, so the title is not told it is missing" : \
	"the process has no descriptor left (EMFILE, errno 24) and APR holds none it could close; the file may well " \
	"exist, so the title is not told it is missing")
_Static_assert(EMFILE == BSD_EMFILE && ENFILE == BSD_ENFILE, "the two errnos are the same on both systems");

/* which regular file a descriptor is, but for name->host and name->made_up_ino; false: not one */
static bool identify(int fd, struct apr_name *name, uint64_t *size)
{
	struct statx st;
	if (statx(fd, "", AT_EMPTY_PATH, STATX_BASIC_STATS | STATX_BTIME, &st) || !S_ISREG(st.stx_mode))
		return false;
	name->dev = makedev(st.stx_dev_major, st.stx_dev_minor);
	name->ino = st.stx_ino;
	name->born_s = st.stx_mask & STATX_BTIME ? st.stx_btime.tv_sec : 0;
	name->born_ns = st.stx_mask & STATX_BTIME ? st.stx_btime.tv_nsec : 0;
	name->empty = !st.stx_size;
	*size = st.stx_size;
	return true;
}

static bool same_file(const struct apr_name *a, const struct apr_name *b)
{
	if (a->dev != b->dev)
		return false;
	if (!a->made_up_ino)
		return a->ino == b->ino && a->born_s == b->born_s && a->born_ns == b->born_ns;
	const uint32_t step = APR_PATH_MUTATION == 13 ? 1 : FAT_STEP_NS;
	return !strcasecmp(a->host, b->host) &&
	       ((a->empty && b->empty && APR_PATH_MUTATION != 13) ||
		(a->born_s == b->born_s && a->born_ns / step == b->born_ns / step));
}

/* closes one open file nobody reads: one of /app0 first, as nothing there can be deleted under the
 * title and opened no more, then the one unused for longest. Waits for a read to end when all are
 * being read (the lock is given up meanwhile). False: none is open. The lock is held */
static bool close_one(void)
{
	while (g_nopen) {
		uint32_t best = g_nopen;
		for (uint32_t k = 0; k < g_nopen; k++) {
			const struct apr_file *f = &g_files[g_open[k]], *b = best < g_nopen ? &g_files[g_open[best]] : NULL;
			if (f->fd < 0 || (f->users && APR_PATH_MUTATION != 10))
				continue;
			if (!b || (f->app0 != b->app0 ? f->app0 : f->used < b->used))
				best = k;
		}
		if (best < g_nopen) {
			struct apr_file *f = &g_files[g_open[best]];
			ariel_file_close_ro(f->fd);
			f->fd = -1;
			g_open[best] = g_open[--g_nopen];
			return true;
		}
		pthread_cond_wait(&g_idle, &g_lk);
	}
	return false;
}

/* the lock is held, and there is room */
static void keep_open(uint32_t id, int fd)
{
	g_files[id].fd = fd;
	g_files[id].used = ++g_uses;
	g_open[g_nopen++] = id;
}

/* the file behind an id, open and not closed before file_done; -1: no such id. Reads and stats of the
 * same file share its descriptor (pread moves no position). The open runs without the lock: on a slow
 * drive the other threads' calls go on */
static int file_use(uint32_t id)
{
	pthread_mutex_lock(&g_lk);
	if (id >= g_nfiles) {
		pthread_mutex_unlock(&g_lk);
		return -1;
	}
	while (g_files[id].fd < 0) {
		if (g_files[id].fd == FD_OPENING) {
			pthread_cond_wait(&g_idle, &g_lk);
			continue;
		}
		if (g_nopen == APR_OPEN_MAX) {
			close_one();
			continue;       /* it may have waited: look again */
		}
		char host[PATH_MAX];    /* a resolve may give the file another path meanwhile */
		snprintf(host, sizeof host, "%s", g_files[id].name.host);
		struct apr_name was = g_files[id].name;
		was.host = host;
		const bool app0 = g_files[id].app0;
		g_files[id].fd = FD_OPENING;
		g_files[id].users++;
		g_open[g_nopen++] = id;
		if (APR_PATH_MUTATION != 12)
			pthread_mutex_unlock(&g_lk);

		/* the same device is the same mount, so its kind is the one the resolve found */
		struct apr_name now = { .host = host, .made_up_ino = was.made_up_ino };
		uint64_t size;
		const char *why = NULL;
		int fd = ariel_file_open_host_ro(host, app0);
		const int e = fd < 0 ? -fd : 0;
		if (e == ENOENT || e == ENOTDIR) {
			why = "the file is no longer there (deleted, renamed or its drive gone since it was resolved)";
		} else if (e) {
			why = e == EMFILE || e == ENFILE ? NO_DESCRIPTOR(e) : strerror(e);
		} else if (APR_PATH_MUTATION != 9 && (!identify(fd, &now, &size) || !same_file(&was, &now))) {
			why = "another file is in its place since it was resolved; it is not read for the first";
			ariel_file_close_ro(fd);
		}

		if (APR_PATH_MUTATION != 12)
			pthread_mutex_lock(&g_lk);
		g_files[id].users--;
		g_files[id].fd = why ? -1 : fd;
		pthread_cond_broadcast(&g_idle);
		if (!why)
			break;
		uint32_t k = 0;
		while (g_open[k] != id)
			k++;
		g_open[k] = g_open[--g_nopen];
		if (strcmp(g_files[id].name.host, host))
			continue;       /* renamed, and resolved by its new name */
		if ((e == EMFILE || e == ENFILE) && close_one())
			continue;
		pthread_mutex_unlock(&g_lk);
		char what[60];
		snprintf(what, sizeof what, "opening the file of id %u,", id);
		stop_file(what, host, why);
	}
	g_files[id].users++;
	g_files[id].used = ++g_uses;
	const int fd = g_files[id].fd;
	pthread_mutex_unlock(&g_lk);
	return fd;
}

static void file_done(uint32_t id)
{
	pthread_mutex_lock(&g_lk);
	if (!--g_files[id].users)
		pthread_cond_broadcast(&g_idle);
	pthread_mutex_unlock(&g_lk);
}

/* a title's path opened; a negative FreeBSD errno when there is no such file. Having no descriptor to
 * look with is not that answer: APR gives back its own, then stops */
static int open_title_path(const char *path)
{
	for (;;) {
		const int fd = ariel_file_open_ro(path);
		if (fd != -BSD_EMFILE && fd != -BSD_ENFILE)
			return fd;
		pthread_mutex_lock(&g_lk);
		const bool freed = close_one();
		pthread_mutex_unlock(&g_lk);
		if (!freed)
			stop_file("resolving", path, NO_DESCRIPTOR(-fd));
	}
}

/* one path: true with its id and size */
static bool resolve(const char *path, uint32_t *id, uint64_t *size)
{
	if (!path)
		return false;
	int fd = open_title_path(path);
	if (fd < 0)
		return false;
	char link[40], host[PATH_MAX];
	struct apr_file f = { .name.host = host, .app0 = ariel_file_is_app0(fd), .fd = -1 };
	struct statfs fs;
	if (!identify(fd, &f.name, &f.size) || fstatfs(fd, &fs)) {
		ariel_file_close_ro(fd);
		return false;
	}
	f.name.made_up_ino = fs.f_type == MSDOS_SUPER_MAGIC || fs.f_type == EXFAT_SUPER_MAGIC;
	snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
	const ssize_t n = readlink(link, host, sizeof host);
	if (n <= 0 || n == (ssize_t)sizeof host)
		stop_file("resolving", path, "its Linux path cannot be read or is too long");
	host[n] = 0;

	pthread_mutex_lock(&g_lk);
	uint32_t i;
	for (;;) {
		for (i = 0; i < g_nfiles && !same_file(&g_files[i].name, &f.name); i++)
			;
		if (i < g_nfiles || f.app0 || g_nopen < APR_OPEN_MAX)
			break;
		close_one();            /* it may have waited: look again */
	}
	bool kept = false;
	if (i < g_nfiles) {
		/* the path that names it now: the first may be gone since (a rename) */
		if (strcmp(g_files[i].name.host, host)) {
			char *now = strdup(host);
			if (now) {
				free(g_files[i].name.host);
				g_files[i].name.host = now;
			}
		}
	} else {
		if (g_nfiles == g_cap) {
			uint32_t cap = g_cap ? g_cap * 2 : 256;
			struct apr_file *more = realloc(g_files, cap * sizeof *more);
			if (more) {
				g_files = more;
				g_cap = cap;
			}
		}
		if (g_nfiles == g_cap || !(f.name.host = strdup(host))) {
			pthread_mutex_unlock(&g_lk);
			stop_file("resolving", path, "no memory for its id");
		}
		g_files[g_nfiles++] = f;
		/* a file the title can delete or replace stays open while there is room, so its id goes on
		 * reading what was resolved */
		if (!f.app0) {
			keep_open(i, fd);
			kept = true;
		}
		if (APR_PATH_MUTATION == 8)
			kept = true;
	}
	uint64_t sz = g_files[i].size;
	pthread_mutex_unlock(&g_lk);
	if (!kept)
		ariel_file_close_ro(fd);
	*id = i;
	if (size)
		*size = sz;
	return true;
}

/* what one path call was given; prefix and sizes are NULL when the call has none */
struct path_list {
	const char *prefix;
	const char **paths;
	uint32_t count;
	uint32_t *ids;
	uint64_t *sizes;
};

/* a prefix and its path, the terminator included */
#define JOINED_MAX (APR_PATH_MUTATION == 5 ? 2047 : 2048)

/* resolves entry i into its slots, which say so when it fails */
static bool resolve_entry(const struct path_list *l, uint32_t i)
{
	const char *path = l->paths[i];
	char joined[JOINED_MAX];
	if (l->prefix && path && APR_PATH_MUTATION != 3) {
		const int n = snprintf(joined, sizeof joined, "%s%s", l->prefix, path);
		path = n >= 0 && ((size_t)n < sizeof joined || APR_PATH_MUTATION == 6) ? joined : NULL;
	}
	uint32_t id = INVALID_ID;
	uint64_t size = 0;
	ariel_defer_begin();    /* a raised handler must not run with the lock held */
	const bool found = resolve(path, &id, &size);
	ariel_defer_end();
	l->ids[i] = id;
	if (l->sizes)
		l->sizes[i] = size;
	return found;
}

/* the plain calls: in order, up to the first failure */
static int resolve_until_missing(const struct path_list *l, uint32_t *error_index)
{
	uint32_t i = 0;
	while (i < l->count && resolve_entry(l, i))
		i++;
	if (i == l->count) {
		printf("[apr] resolved %u path(s)\n", l->count);
		return 0;
	}
	const char *path = l->paths[i];
	printf("[apr] resolve: no file \"%s%s\" (path %u of %u, counted from 0)\n", l->prefix ? l->prefix : "",
	       path ? path : "(null)", i, l->count);
	if (error_index)
		*error_index = i;
	for (uint32_t k = i + 1; APR_PATH_MUTATION == 1 && k < l->count; k++)
		resolve_entry(l, k);
	return fail(BSD_ENOENT);
}

/* the ForEach calls: every path, each with its own result */
static int resolve_one_by_one(const struct path_list *l, int *results)
{
	uint32_t found = 0;
	for (uint32_t i = 0; i < l->count; i++) {
		const bool ok = resolve_entry(l, i);
		found += ok;
		if (results)
			results[i] = ok ? 0 : SCE_ENOENT;
	}
	printf("[apr] resolved %u of %u path(s), each on its own\n", found, l->count);
	return (int)(APR_PATH_MUTATION == 2 ? l->count : found);
}

int sceKernelAprResolveFilepathsToIds(const char **paths, uint32_t count, uint32_t *ids, uint32_t *error_index)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p", (void *)paths, count, (void *)ids, (void *)error_index);
	if (!paths || !ids)
		return fail(BSD_EINVAL);
	return resolve_until_missing(&(struct path_list){ NULL, paths, count, ids, NULL }, error_index);
}

int sceKernelAprResolveFilepathsToIdsAndFileSizes(const char **paths, uint32_t count, uint32_t *ids, uint64_t *sizes,
						  uint32_t *error_index)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p, %p", (void *)paths, count, (void *)ids, (void *)sizes, (void *)error_index);
	if (!paths || !ids || !sizes)
		return fail(BSD_EINVAL);
	return resolve_until_missing(&(struct path_list){ NULL, paths, count, ids, sizes }, error_index);
}

int sceKernelAprResolveFilepathsWithPrefixToIds(const char *prefix, const char **paths, uint32_t count, uint32_t *ids,
						uint32_t *error_index)
{
	ARIEL_CALL_HOT("%p, %p, %u, %p, %p", (const void *)prefix, (void *)paths, count, (void *)ids, (void *)error_index);
	if (!prefix || !paths || !ids)
		return fail(BSD_EINVAL);
	return resolve_until_missing(&(struct path_list){ prefix, paths, count, ids, NULL }, error_index);
}

/* the one call of the eight that has sizes and takes a null pointer for them */
int sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizes(const char *prefix, const char **paths, uint32_t count,
							    uint32_t *ids, uint64_t *sizes, uint32_t *error_index)
{
	ARIEL_CALL_HOT("%p, %p, %u, %p, %p, %p", (const void *)prefix, (void *)paths, count, (void *)ids, (void *)sizes,
		       (void *)error_index);
	if (!prefix || !paths || !ids)
		return fail(BSD_EINVAL);
	return resolve_until_missing(&(struct path_list){ prefix, paths, count, ids, sizes }, error_index);
}

int sceKernelAprResolveFilepathsToIdsForEach(const char **paths, uint32_t count, uint32_t *ids, int *results)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p", (void *)paths, count, (void *)ids, (void *)results);
	if (!paths || !ids)
		return fail(BSD_EINVAL);
	return resolve_one_by_one(&(struct path_list){ NULL, paths, count, ids, NULL }, results);
}

int sceKernelAprResolveFilepathsToIdsAndFileSizesForEach(const char **paths, uint32_t count, uint32_t *ids,
							 uint64_t *sizes, int *results)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p, %p", (void *)paths, count, (void *)ids, (void *)sizes, (void *)results);
	if (!paths || !ids || !sizes)
		return fail(BSD_EINVAL);
	return resolve_one_by_one(&(struct path_list){ NULL, paths, count, ids, sizes }, results);
}

int sceKernelAprResolveFilepathsWithPrefixToIdsForEach(const char *prefix, const char **paths, uint32_t count,
						       uint32_t *ids, int *results)
{
	ARIEL_CALL_HOT("%p, %p, %u, %p, %p", (const void *)prefix, (void *)paths, count, (void *)ids, (void *)results);
	if (!prefix || !paths || !ids)
		return fail(BSD_EINVAL);
	return resolve_one_by_one(&(struct path_list){ prefix, paths, count, ids, NULL }, results);
}

int sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizesForEach(const char *prefix, const char **paths, uint32_t count,
								   uint32_t *ids, uint64_t *sizes, int *results)
{
	ARIEL_CALL_HOT("%p, %p, %u, %p, %p, %p", (const void *)prefix, (void *)paths, count, (void *)ids, (void *)sizes,
		       (void *)results);
	if (!prefix || !paths || !ids || !sizes)
		return fail(BSD_EINVAL);
	return resolve_one_by_one(&(struct path_list){ prefix, paths, count, ids, sizes }, results);
}

/* the size kept for an id; false: no such id */
static bool known_id(uint32_t id, uint64_t *bytes)
{
	if (APR_PATH_MUTATION != 11)
		ariel_defer_begin();    /* a raised handler must not run with the lock held */
	pthread_mutex_lock(&g_lk);
	const bool known = id < g_nfiles;
	*bytes = known ? g_files[id].size : 0;
	pthread_mutex_unlock(&g_lk);
	if (APR_PATH_MUTATION != 11)
		ariel_defer_end();
	return known;
}

/* an id's size. An unknown id is errno 45 before the pointer is looked at, *size left alone: a payload
 * on a PS5 11.60 got that for three ids (lot5-ampr.md, A3); a known id with a null pointer was not tried */
int sceKernelAprGetFileSize(uint32_t id, uint64_t *size)
{
	ARIEL_CALL_HOT("%u, %p", id, (void *)size);
	uint64_t bytes;
	if (!known_id(id, &bytes))
		return fail(APR_PATH_MUTATION == 4 ? BSD_EINVAL : BSD_EOPNOTSUPP);
	if (!size)
		return fail(BSD_EINVAL);
	*size = bytes;
	return 0;
}

/* what sceKernelStat answers for the file behind an id (research/clean-room/title-i-libkernel.md,
 * section 3), read now from the file itself: the present size, and file_use's rule for one that is gone.
 * An unknown id is errno 45 before the pointer is looked at, *stat left alone: measured by a third
 * party on a PS5 11.60. A known id with a null pointer was not measured: errno 22, as
 * sceKernelAprGetFileSize (D2). A pointer that cannot be written faults (D3) */
int sceKernelAprGetFileStat(uint32_t id, struct ps5_stat *stat)
{
	ARIEL_CALL_HOT("%u, %p", id, (void *)stat);
	if (APR_PATH_MUTATION == 7 && !stat)
		return fail(BSD_EINVAL);
	uint64_t bytes;
	if (!known_id(id, &bytes))
		return fail(BSD_EOPNOTSUPP);
	if (!stat)
		return fail(BSD_EINVAL);
	ariel_defer_begin();    /* a raised handler must not run with the file in use or the lock held */
	const int fd = file_use(id);
	const int e = ariel_file_stat_fd(fd, stat);
	file_done(id);
	ariel_defer_end();
	return e ? fail(e) : 0;
}

/* ======================================== submission ======================================== */

struct apr_work {
	uint8_t *bytes;
	uint32_t n, id;
	struct apr_work *next;
};

/* one priority's buffers, never freed. The first is the one that runs: it leaves the list when it has
 * run, so an id issued and in no list is done */
struct apr_queue {
	uint32_t priority;
	struct apr_work *head, *tail;
	uint32_t count;         /* the buffers in the list */
	bool held;              /* its worker is in a wait command */
	uint32_t last_done;     /* the id of the last one to end; a queue's ids ascend */
	pthread_cond_t ready;
	uint32_t changes;       /* a futex: a buffer ended, or held changed */
	uint32_t waiting;       /* title threads that wait for one */
	struct apr_queue *next;
};

/* Ariel's choice, no console source. Title D starts background reads without waiting for them and has
 * 1024 places for reads not yet collected; from a hard disk it filled them all, and then its threads
 * looked for a free place for ever, the ones that collect included. The bound slows the threads that
 * start reads, which is meant to make that unlikely; it does not count the ones done and not
 * collected, so not impossible (apr.md, "A queue per priority") */
#define APR_QUEUE_MAX 256

/* all under g_q, which is not held while a buffer runs */
static pthread_mutex_t g_q = PTHREAD_MUTEX_INITIALIZER;
static struct apr_queue *g_queues;
static uint32_t g_issued;
static uint32_t g_last_done;    /* for APR_QUEUE_MUTATION 3 only */

static void run_read(const struct apr_read_file *r)
{
	int fd = file_use(r->file_id);
	char why[200];
	if (fd < 0) {
		snprintf(why, sizeof why, "APR: ReadFile of unknown file id %u\n", r->file_id);
		ariel_stop(why);
	}
	uint8_t *dst = (uint8_t *)(uintptr_t)r->dst;
	uint64_t done = 0;
	while (done < r->size) {
		size_t want = r->size - done > (1u << 30) ? (1u << 30) : (size_t)(r->size - done);
		ssize_t got = pread(fd, dst + done, want, (off_t)(r->offset + done));
		if (got < 0) {
			const int e = errno;
			char what[80], host[PATH_MAX];
			snprintf(why, sizeof why, "Linux errno %d (%s)", e, strerror(e));
			snprintf(what, sizeof what, "ReadFile id %u at %#llx, of", r->file_id,
				 (unsigned long long)(r->offset + done));
			pthread_mutex_lock(&g_lk);
			snprintf(host, sizeof host, "%s", g_files[r->file_id].name.host);
			pthread_mutex_unlock(&g_lk);
			stop_file(what, host, why);
		}
		if (got == 0) {
			memset(dst + done, 0, (size_t)(r->size - done));    /* past the end of the file */
			break;
		}
		done += (uint64_t)got;
	}
	file_done(r->file_id);
}

#define EVFILT_AMPR (-25)

static void note_pending(struct ariel_kevent *ev, bool pending, void *arg)
{
	const struct apr_write_equeue *r = arg;
	if (pending)
		printf("[apr] event %d: triggered again before the title waited; data %#llx replaces %#llx\n",
		       r->ident, (unsigned long long)r->data, (unsigned long long)ev->data);
	ev->fflags = 0;
	ev->data = (intptr_t)r->data;
}

static void run_write_equeue(const struct apr_write_equeue *r)
{
	if (ariel_equeue_trigger_fn(r->equeue, (uintptr_t)(intptr_t)r->ident, EVFILT_AMPR, note_pending, (void *)r))
		printf("[apr] event %d on queue %#llx: not registered, nothing triggered\n", r->ident,
		       (unsigned long long)r->equeue);
}

uint64_t sceKernelGetProcessTimeCounter(void);  /* kernel_time.c */

/* ===================== lot 7: counters, waits, gather and scatter reads =====================
 * Written from research/clean-room/kernel_apr.md (sections 2 to 4). The workers of all the priorities
 * share the counters: a change, and a read of two of them, is one step under g_ctr. */

/* every counter a title can name with the API's uint8_t exists (spec section 4, choice 2) */
#define APR_NUM_COUNTERS 256u

static pthread_mutex_t g_ctr = PTHREAD_MUTEX_INITIALIZER;       /* nothing else is locked under it */
static uint32_t g_apr_ctr[APR_NUM_COUNTERS];    /* process wide, zero at start (spec 2.1); under g_ctr */

/* the n low bits set, n from 1 to 64 */
static uint64_t low_bits(unsigned n)
{
	return n >= 64 ? ~0ull : (1ull << n) - 1;
}

/* the part of the counters an access names (spec 2.1): access 0 is counters k (low) and k + 1
 * (high) as one 64-bit value, 1 counter k, 2 / 3 its low / high 16 bits, 4 to 7 its bytes 0 to 3 */
struct ctr_slice {
	uint32_t k;
	unsigned shift, bits;
};

static void ctr_bad(const char *what, uint32_t k, uint32_t access)
{
	char why[220];
	snprintf(why, sizeof why, "APR: %s of counter %u (access %u): %s (research/clean-room/kernel_apr.md)\n", what, k,
		 access, k + 1 == APR_NUM_COUNTERS && access == 0
				 ? "a 64-bit read of counter 255 names counter 256, which does not exist"
				 : "no such counter or access");
	ariel_stop(why);
}

static struct ctr_slice ctr_slice_of(const char *what, uint32_t k, uint32_t access)
{
	if (k >= APR_NUM_COUNTERS || access > 7 || (access == 0 && k + 1 >= APR_NUM_COUNTERS))
		ctr_bad(what, k, access);
	static const uint8_t shift[8] = { 0, 0, 0, 16, 0, 8, 16, 24 }, bits[8] = { 64, 32, 16, 16, 8, 8, 8, 8 };
	return (struct ctr_slice){ k, shift[access], bits[access] };
}

/* g_ctr is held for these two */
static uint64_t ctr_load(struct ctr_slice s)
{
	if (s.bits == 64)
		return g_apr_ctr[s.k] | (uint64_t)g_apr_ctr[s.k + 1] << 32;
	return g_apr_ctr[s.k] >> s.shift & low_bits(s.bits);
}

/* changes only the slice's bits */
static void ctr_store(struct ctr_slice s, uint64_t v)
{
	if (s.bits == 64) {
		g_apr_ctr[s.k] = (uint32_t)v;
		g_apr_ctr[s.k + 1] = (uint32_t)(v >> 32);
		return;
	}
	const uint32_t keep = ~(uint32_t)(low_bits(s.bits) << s.shift);
	g_apr_ctr[s.k] = (g_apr_ctr[s.k] & keep) | (uint32_t)((v & low_bits(s.bits)) << s.shift);
}

static void ctr_lock(void)
{
	if (APR_QUEUE_MUTATION != 4)
		pthread_mutex_lock(&g_ctr);
}

static void ctr_unlock(void)
{
	if (APR_QUEUE_MUTATION != 4)
		pthread_mutex_unlock(&g_ctr);
}

/* a control's build only: time for another worker to come between two steps */
static void ctr_gap(void)
{
	if (APR_QUEUE_MUTATION == 4 || APR_QUEUE_MUTATION == 5)
		usleep(50);
}

/* counter k, and k + 1 above it for the pair, for WriteAddressFromCounter (spec 2.1) */
static uint64_t ctr_words(uint32_t k, bool pair)
{
	if (k >= APR_NUM_COUNTERS || (pair && k + 1 >= APR_NUM_COUNTERS))
		ctr_bad("WriteAddressFromCounter", k >= APR_NUM_COUNTERS ? k : k + 1, 1);
	ctr_lock();
	uint64_t v = g_apr_ctr[k];
	if (pair) {
		if (APR_QUEUE_MUTATION == 5) {
			ctr_unlock();
			ctr_gap();
			ctr_lock();
		}
		v |= (uint64_t)g_apr_ctr[k + 1] << 32;
	}
	ctr_unlock();
	return v;
}

/* WriteCounter (spec 2.1): the slice's new value from its current one and `value`, cut to the
 * slice's width (so an add wraps inside the slice) */
static void apr_counter_write(uint32_t k, uint32_t access, uint32_t operation, uint64_t value)
{
	const struct ctr_slice s = ctr_slice_of("WriteCounter", k, access);
	if (operation > 4) {
		char why[120];
		snprintf(why, sizeof why, "APR: WriteCounter operation %u: not one of the five (0 to 4)\n", operation);
		ariel_stop(why);
	}
	if (APR_QUEUE_MUTATION == 5)
		ctr_gap();
	ctr_lock();
	const uint64_t old = ctr_load(s);
	uint64_t now = old;
	switch (operation) {
	case 0: now = value; break;             /* store */
	case 1: now = old | value; break;       /* or */
	case 2: now = old & ~value; break;      /* and with the complement */
	case 3: now = old ^ value; break;       /* exclusive or */
	case 4: now = old + value; break;       /* add */
	}
	if (APR_QUEUE_MUTATION == 4)
		ctr_gap();
	ctr_store(s, now & low_bits(s.bits));
	ctr_unlock();
}

/* the seven compares of a wait at `width` bits (spec 2.2); value and reference are masked first.
 * The signed compares flip the width's top bit: then the unsigned order is the signed one */
static bool apr_compare(unsigned compare, uint64_t value, uint64_t reference, uint64_t mask, unsigned width)
{
	const uint64_t m = mask & low_bits(width), top = 1ull << (width - 1);
	const uint64_t v = value & m, r = reference & m;
	switch (compare) {
	case 0: return v == r;
	case 1: return v > r;
	case 2: return v < r;
	case 3: return v != r;
	case 4: return ((v - r) & low_bits(width)) < top;      /* at or after, on a wrapping count */
	case 5: return (v ^ top) > (r ^ top);
	case 6: return (v ^ top) < (r ^ top);
	}
	char why[80];
	snprintf(why, sizeof why, "APR: a wait with compare %u: not one of the seven (0 to 6)\n", compare);
	ariel_stop(why);
	return false;
}

static const char *const g_compare_name[7] = { "equal", "above", "below", "not equal", "at or after", "greater (signed)",
					       "less (signed)" };

/* what a wait looks at: 64 bits of the title's memory, or a slice of the counters */
struct apr_wait_target {
	const uint64_t *address;        /* NULL: the counters */
	struct ctr_slice slice;
};

static uint64_t wait_target_value(const struct apr_wait_target *t)
{
	/* acquire: pairs with the release stores of the address writes and the title's own writes (spec 3) */
	if (t->address)
		return __atomic_load_n(t->address, __ATOMIC_ACQUIRE);
	ctr_lock();
	const uint64_t v = ctr_load(t->slice);
	ctr_unlock();
	return v;
}

/* g_q is held for both */
static void queue_changed(struct apr_queue *q)
{
	__atomic_fetch_add(&q->changes, 1, __ATOMIC_RELEASE);
	if (q->waiting)
		syscall(SYS_futex, &q->changes, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0);
}

/* a title's thread sleeps until the queue changes, or for less: the caller looks again. Its exception
 * may run meanwhile, with g_q free: the handler may call APR, stop for long or end the thread */
static void wait_for_change(struct apr_queue *q)
{
	const uint32_t seen = q->changes;
	q->waiting++;
	if (APR_QUEUE_MUTATION == 10) {
		const int locked = ariel_defer_open();
		usleep(100000);
		ariel_defer_close(locked);
	}
	pthread_mutex_unlock(&g_q);
	const int depth = ariel_defer_open();
	syscall(SYS_futex, &q->changes, FUTEX_WAIT_PRIVATE, seen, NULL, NULL, 0);
	ariel_defer_close(depth);
	pthread_mutex_lock(&g_q);
	q->waiting--;
}

/* the worker's queue is held by a wait command, or no more: submissions waiting for room look again */
static void set_held(struct apr_queue *q, bool held)
{
	pthread_mutex_lock(&g_q);
	q->held = held;
	if (APR_QUEUE_MUTATION != 11 || !held)
		queue_changed(q);
	pthread_mutex_unlock(&g_q);
}

/* holds the run until the compare holds (spec 2.2). Ariel's choice of how: a sleep that starts at
 * 1 us and doubles up to 256 us, so a short wait costs little and a long one notices a change
 * within a quarter of a millisecond. After a second still unsatisfied, one line says so; the wait
 * goes on. No lock is held meanwhile */
static void apr_wait(struct apr_queue *q, const struct apr_wait_target *t, unsigned compare,
		     uint64_t reference, uint64_t mask)
{
	const unsigned width = t->address ? 64 : t->slice.bits;
	if (apr_compare(compare, wait_target_value(t), reference, mask, width))
		return;
	set_held(q, true);
	struct timespec start, now, nap = { 0, 1000 };
	clock_gettime(CLOCK_MONOTONIC, &start);
	bool told = false;
	while (!apr_compare(compare, wait_target_value(t), reference, mask, width)) {
		nanosleep(&nap, NULL);
		if (nap.tv_nsec < 256000)
			nap.tv_nsec *= 2;
		if (told)
			continue;
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec - start.tv_sec > 1 || (now.tv_sec - start.tv_sec == 1 && now.tv_nsec >= start.tv_nsec)) {
			told = true;
			if (t->address)
				printf("[apr] WaitOnAddress %p (%s %#llx, mask %#llx) unsatisfied after 1 s; the later buffers "
				       "of its priority wait behind it\n", (const void *)t->address, g_compare_name[compare],
				       (unsigned long long)reference, (unsigned long long)mask);
			else
				printf("[apr] WaitOnCounter %u (%u bits at bit %u; %s %#llx, mask %#llx) unsatisfied after 1 s; "
				       "the later buffers of its priority wait behind it\n", t->slice.k, t->slice.bits, t->slice.shift,
				       g_compare_name[compare], (unsigned long long)reference, (unsigned long long)mask);
		}
	}
	set_held(q, false);
}

static void apr_wait_address(struct apr_queue *q, const uint64_t *address, unsigned compare, uint64_t reference)
{
	const struct apr_wait_target t = { address, { 0, 0, 64 } };
	apr_wait(q, &t, compare, reference, ~0ull);
}

static void apr_wait_counter(struct apr_queue *q, uint32_t k, uint32_t access, unsigned compare, uint64_t reference,
			     uint64_t mask)
{
	const struct apr_wait_target t = { NULL, ctr_slice_of("WaitOnCounter", k, access) };
	apr_wait(q, &t, compare, reference, mask);
}

/* "the read before" of gather and scatter reads (spec 2.3): one buffer's run owns it */
struct apr_prior_read {
	bool known;
	uint32_t file_id;
	uint64_t dst_end, file_end;     /* destination + size, offset + size */
};

static void apr_read_and_note(struct apr_prior_read *prior, uint32_t file_id, uint64_t dst, uint64_t size,
			      uint64_t offset)
{
	const struct apr_read_file r = { APR_HEAD(APR_OP_READ_FILE, struct apr_read_file), file_id, dst, size, offset };
	run_read(&r);
	*prior = (struct apr_prior_read){ true, file_id, dst + size, offset + size };
}

/* ReadFileGather (dst unused), ReadFileScatter (offset unused), ReadFileGatherScatter */
static void apr_read_continued(struct apr_prior_read *prior, uint32_t op, uint64_t dst, uint64_t size,
			       uint64_t offset)
{
	const char *name = op == APR_OP_READ_FILE_GATHER    ? "ReadFileGather"
			   : op == APR_OP_READ_FILE_SCATTER ? "ReadFileScatter"
							    : "ReadFileGatherScatter";
	if (!prior->known) {
		char why[260];
		snprintf(why, sizeof why, "APR: %s with no read before it in this buffer's run (none since the buffer's "
			 "start or since ResetGatherScatterState): no source gives the console's answer "
			 "(research/clean-room/kernel_apr.md)\n", name);
		ariel_stop(why);
	}
	if (op == APR_OP_READ_FILE_GATHER)
		dst = prior->dst_end;
	else if (op == APR_OP_READ_FILE_SCATTER)
		offset = prior->file_end;
	apr_read_and_note(prior, prior->file_id, dst, size, offset);
}

static void stop_at_start(const char *what)
{
	char why[200];
	snprintf(why, sizeof why, "APR: %s recorded at_start: no source runs it any differently from one on completion, "
		 "not seen in a title yet (research/libkernel-spec/apr.md)\n", what);
	ariel_stop(why);
}

static void run(struct apr_queue *q, const struct apr_work *w)
{
	struct apr_prior_read prior = { 0 };    /* a new buffer starts with no read before */
	uint32_t at = 0;
	while (at < w->n) {
		uint32_t v[APR_MAX_WORDS] = { 0 };
		if (w->n - at < 4)
			ariel_stop("APR: a truncated record at the end of a command buffer\n");
		memcpy(v, w->bytes + at, 4);
		const uint32_t head = v[0], op = APR_OP(head), words = APR_WORDS(head), own = APR_OWN(head), len = words * 4;
		if (!words || words > APR_MAX_WORDS || len > w->n - at)
			ariel_stop("APR: a malformed record in a command buffer\n");
		memcpy(v, w->bytes + at, len);
		bool known = false;
		switch (op) {
		case APR_OP_NOP:
		case APR_OP_PUSH_MARKER:
		case APR_OP_SET_MARKER:
			known = true;
			break;
		case APR_OP_POP_MARKER:
		case APR_OP_MAP_END:
			known = words == 1;
			break;
		case APR_OP_RESET_GATHER_SCATTER_STATE:
			if ((known = words == 1))
				prior = (struct apr_prior_read){ 0 };
			break;
		case APR_OP_READ_FILE:
			if ((known = len == sizeof(struct apr_read_file))) {
				struct apr_read_file r;
				memcpy(&r, v, sizeof r);
				apr_read_and_note(&prior, r.file_id, r.dst, r.size, r.offset);
			}
			break;
		case APR_OP_READ_FILE_GATHER:
			if ((known = words == 2 || words == 3))
				apr_read_continued(&prior, op, 0, (uint64_t)v[1] + 1,
						   words == 2 ? own : (uint64_t)own << 32 | v[2]);
			break;
		case APR_OP_READ_FILE_SCATTER:
			if ((known = words == 3))
				apr_read_continued(&prior, op, (uint64_t)own << 32 | v[1], (uint64_t)v[2] + 1, 0);
			break;
		case APR_OP_READ_FILE_GATHER_SCATTER:
			if ((known = words == 4 || words == 5))
				apr_read_continued(&prior, op, (uint64_t)own << 32 | v[1], (uint64_t)v[2] + 1,
						   (uint64_t)v[4] << 32 | v[3]);
			break;
		case APR_OP_WRITE_KERNEL_EVENT_QUEUE:
			if ((known = len == sizeof(struct apr_write_equeue))) {
				struct apr_write_equeue r;
				memcpy(&r, v, sizeof r);
				run_write_equeue(&r);
			}
			break;
		case APR_OP_WRITE_ADDRESS:
			if ((known = words >= 2 && words <= 4)) {
				if (own & APR_OWN_AT_START)
					stop_at_start("WriteAddress");
				__atomic_store_n((uint64_t *)(uintptr_t)apr_addr(head, v[1]),
						 (own >> 1 & 3) | (uint64_t)v[2] << 2 | (uint64_t)v[3] << 34, __ATOMIC_RELEASE);
			}
			break;
		case APR_OP_WRITE_ADDRESS_FROM_TIME_COUNTER:
			if ((known = words == 2)) {
				if (own & APR_OWN_AT_START)
					stop_at_start("WriteAddressFromTimeCounter");
				__atomic_store_n((uint64_t *)(uintptr_t)apr_addr(head, v[1]), sceKernelGetProcessTimeCounter(),
						 __ATOMIC_RELEASE);
			}
			break;
		case APR_OP_WRITE_ADDRESS_FROM_COUNTER:
		case APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR:
			if ((known = words == 2 || words == 3)) {
				if (own & APR_OWN_AT_START)
					stop_at_start("WriteAddressFromCounter");
				uint32_t k = words == 2 ? own >> 1 & 3 : v[2];
				const uint64_t value = ctr_words(k, op == APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR);
				__atomic_store_n((uint64_t *)(uintptr_t)apr_addr(head, v[1]), value, __ATOMIC_RELEASE);
			}
			break;
		case APR_OP_WRITE_COUNTER:
			if ((known = words <= 3)) {
				if (own & APR_OWN_AT_START)
					stop_at_start("WriteCounter");
				if (words == 1)
					apr_counter_write(own >> 1 & 0x7F, 1, 0, own >> 8 & 0xFFF);
				else
					apr_counter_write(own >> 1 & 0x7F, own >> 8 & 7, own >> 11 & 7,
							  (uint64_t)v[2] << 32 | v[1]);
			}
			break;
		case APR_OP_WAIT_ON_ADDRESS:
			if ((known = words >= 2 && words <= 4))
				apr_wait_address(q, (const uint64_t *)(uintptr_t)apr_addr(head, v[1]), own & 7,
						 (uint64_t)v[3] << 32 | v[2]);
			break;
		case APR_OP_WAIT_ON_COUNTER: {
			const bool masked = own >> 14 & 1;
			uint64_t reference = v[1], mask = ~0ull;
			if (words == 1) {
				apr_wait_counter(q, own & 0xFF, 1, own >> 8 & 7, own >> 11 & 0xFF, mask);
				known = true;
				break;
			}
			if (words == 2 && masked) {
				reference = v[1] & 0xFFFF;
				mask = v[1] >> 16;
			} else if (words == 3 && masked) {
				mask = v[2];
			} else if (words == 3) {
				reference |= (uint64_t)v[2] << 32;
			} else if (words == 5 && masked) {
				reference |= (uint64_t)v[2] << 32;
				mask = (uint64_t)v[4] << 32 | v[3];
			} else if (words != 2) {
				break;
			}
			apr_wait_counter(q, own & 0xFF, own >> 11 & 7, own >> 8 & 7, reference, mask);
			known = true;
			break;
		}
		case APR_OP_MAP_BEGIN:
		case APR_OP_MAP_DIRECT_BEGIN:
			if ((known = words == (op == APR_OP_MAP_BEGIN ? 3u : 4u))) {
				char why[200];
				snprintf(why, sizeof why, "APR: %s of %#llx bytes at %#llx: the AMM mapping is not supplied yet "
					 "(research/libkernel-spec/apr.md)\n",
					 op == APR_OP_MAP_BEGIN ? "MapBegin" : "MapDirectBegin",
					 (unsigned long long)((uint64_t)(own >> 2 & 3) << 32 | v[2]) << 14,
					 (unsigned long long)((uint64_t)(own & 3) << 32 | v[1]) << 14);
				ariel_stop(why);
			}
			break;
		}
		if (!known) {
			char why[120];
			snprintf(why, sizeof why, "APR: record opcode %u (%u bytes) not supplied yet\n", op, len);
			ariel_stop(why);
		}
		at += len;
	}
}

static void *apr_worker(void *arg)
{
	struct apr_queue *q = arg;
	pthread_mutex_lock(&g_q);
	for (;;) {
		while (!q->head)
			pthread_cond_wait(&q->ready, &g_q);
		struct apr_work *w = q->head;
		pthread_mutex_unlock(&g_q);
		run(q, w);
		pthread_mutex_lock(&g_q);
		q->head = w->next;
		if (!q->head)
			q->tail = NULL;
		q->count--;
		q->last_done = g_last_done = w->id;
		queue_changed(q);
		free(w->bytes);
		free(w);
	}
	return NULL;
}

/* the queue of a priority, made with its worker the first time; NULL: no memory. g_q is held */
static struct apr_queue *queue_of(uint32_t priority)
{
	if (APR_QUEUE_MUTATION == 1)
		priority = 0;
	if (APR_QUEUE_MUTATION == 2)
		priority = g_issued;
	struct apr_queue *q = g_queues;
	while (q && q->priority != priority)
		q = q->next;
	if (q || !(q = calloc(1, sizeof *q)))
		return q;
	q->priority = priority;
	pthread_cond_init(&q->ready, NULL);
	pthread_t t;
	if (pthread_create(&t, NULL, apr_worker, q))
		ariel_stop("APR: cannot start a priority's worker thread\n");
	char name[32];
	snprintf(name, sizeof name, "ariel-apr-%u", priority);
	name[15] = 0;           /* Linux's limit for a thread's name */
	pthread_setname_np(t, name);
	pthread_detach(t);
	q->next = g_queues;
	g_queues = q;
	return q;
}

static int submit(const struct apr_cmdbuf *b, uint32_t priority, uint32_t *id)
{
	struct apr_work *w = calloc(1, sizeof *w);
	if (!w || (b->offset && !(w->bytes = malloc(b->offset)))) {
		free(w);
		return fail(12);
	}
	if (b->offset)
		memcpy(w->bytes, b->base, b->offset);
	w->n = b->offset;
	pthread_mutex_lock(&g_q);
	struct apr_queue *q = queue_of(priority);
	if (!q) {
		pthread_mutex_unlock(&g_q);
		free(w->bytes);
		free(w);
		return fail(12);
	}
	while (q->count >= APR_QUEUE_MAX && (!q->held || APR_QUEUE_MUTATION == 9) && APR_QUEUE_MUTATION != 8) {
		wait_for_change(q);
	}
	q->count++;
	const uint32_t issued = w->id = ++g_issued;
	if (q->tail)
		q->tail->next = w;
	else
		q->head = w;
	q->tail = w;
	pthread_cond_signal(&q->ready);
	pthread_mutex_unlock(&g_q);
	if (id)
		*id = issued;   /* not w->id: the worker may have run and freed w */
	return 0;
}

static int k_submit(const struct apr_cmdbuf *b, uint32_t priority, uint32_t *id)
{
	if (!b)
		return fail(BSD_EINVAL);
	if (ampr_is_amm_buffer(b))
		ariel_stop("APR: an AMM command buffer (sceAmprAmmCommandBufferConstructor) submitted to APR: no "
			   "source says what the console does with one (research/libkernel-spec/apr.md, \"Title F\")\n");
	ariel_defer_begin();
	int r = submit(b, priority, id);
	ariel_defer_end();
	return r;
}

int sceKernelAprSubmitCommandBuffer(const struct apr_cmdbuf *b, uint32_t priority)
{
	ARIEL_CALL_HOT("%p (%u bytes, %u commands), %u", (const void *)b, b ? b->offset : 0, b ? b->num_commands : 0,
		       priority);
	return k_submit(b, priority, NULL);
}

int sceKernelAprSubmitCommandBufferAndGetId(const struct apr_cmdbuf *b, uint32_t priority, uint32_t *id)
{
	ARIEL_CALL_HOT("%p (%u bytes, %u commands), %u, %p", (const void *)b, b ? b->offset : 0,
		       b ? b->num_commands : 0, priority, (void *)id);
	if (!id)
		return fail(BSD_EINVAL);
	return k_submit(b, priority, id);
}

int sceKernelAprSubmitCommandBufferAndGetResult(const struct apr_cmdbuf *b, uint32_t priority, uint32_t *result,
						uint32_t *id)
{
	ARIEL_CALL_HOT("%p (%u bytes, %u commands), %u, %p, %p", (const void *)b, b ? b->offset : 0,
		       b ? b->num_commands : 0, priority, (void *)result, (void *)id);
	if (!result || !id)
		return fail(BSD_EINVAL);
	int r = k_submit(b, priority, id);
	if (!r)
		*result = 0;
	return r;
}

/* the queue a submission still is in, waiting or running; NULL: it has run, or the id was not issued.
 * A queue's ids ascend. g_q is held */
static struct apr_queue *queue_holding(uint32_t id)
{
	for (struct apr_queue *q = g_queues; q; q = q->next)
		for (const struct apr_work *w = q->head; w && w->id <= id; w = w->next)
			if (w->id == id)
				return q;
			else if (APR_QUEUE_MUTATION == 7)
				break;
	return NULL;
}

int sceKernelAprWaitCommandBuffer(uint32_t id)
{
	ARIEL_CALL_HOT("%u", id);
	ariel_defer_begin();
	pthread_mutex_lock(&g_q);
	struct apr_queue *const q = queue_holding(id);
	while (q && (APR_QUEUE_MUTATION == 3 ? g_last_done : q->last_done) < id) {
		wait_for_change(q);
		if (APR_QUEUE_MUTATION == 6)
			break;
	}
	pthread_mutex_unlock(&g_q);
	ariel_defer_end();
	return 0;
}
