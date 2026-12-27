// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: APR file ids (sceKernelAprResolveFilepaths* and sceKernelAprGetFileSize),
 * the first half of the PS5's own file-read path: a title resolves paths to file ids once, then
 * reads by id through command buffers it records with libSceAmpr (ampr.c) and submits with
 * sceKernelAprSubmitCommandBuffer*, waiting with sceKernelAprWaitCommandBuffer. Sources, evidence level 3: AnyPS5 6c1efc7
 * core/libs/prx/libkernel/Apr/src/Apr.cpp (read, not copied). Not in Kyty (a PS4 emulator; APR is
 * the PS5's). research/libkernel-spec/apr.md.
 *
 * The model:
 * - File ids: a path goes through the mounts sceKernelOpen uses. The first time a file is resolved it
 *   is opened for reading and takes the next id, from 0; the same file (device and inode) keeps that
 *   id whatever path names it. The descriptor stays open for the reads.
 * - The path calls (research/clean-room/lot5-ampr.md, section 6): four stop at the first path that
 *   fails (-1, ENOENT, its index in *error_index, the slots after it untouched), the four ForEach
 *   calls try every path and return how many resolved. A failed slot holds the id 0xFFFFFFFF and the
 *   size 0. A prefix goes directly before each path. The failure answers come from one emulator and
 *   were not measured; no title in the board's logs has reached one.
 *   APR_PATH_MUTATION n (test_ampr.c's controls, never in a real build) breaks one rule: 1 a plain
 *   call goes on after a failure, 2 ForEach returns the count asked, 3 the prefix is ignored, 4 an
 *   unknown id in sceKernelAprGetFileSize answers EINVAL, 5 the joined path's buffer is a byte short,
 *   6 a joined path too long is looked up cut.
 * - Submission: the recorded bytes are copied and queued; one Ariel worker thread runs the queue in
 *   submission order, asynchronously as the console's APR unit does (AnyPS5 runs a queue per
 *   priority, Apr.cpp:714-801; Ariel records the priority and keeps one queue). Each submission
 *   gets an id, counting from 1; sceKernelAprWaitCommandBuffer(id) returns when that submission has
 *   run, at once for an id not issued yet (Apr.cpp:803-807, 925-928). The AndGetResult form writes
 *   0 to *result (:917-923). A null buffer or output pointer is -1 / EINVAL.
 * - ReadFile: pread from the id's descriptor into the destination; bytes past the end of the file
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
 * - A wait holds the one queue: AnyPS5's queue per priority would let a buffer of another priority
 *   run meanwhile and satisfy it. A wait still unsatisfied after a second prints a line, so the
 *   board run shows whether a title depends on that.
 * - Stops by name: a write recorded at_start (no source runs it any differently from one on
 *   completion; AnyPS5 aborts on it for WriteAddress), and MapBegin / MapDirectBegin (AnyPS5 maps
 *   direct memory from its AMM pool into its AMM address range, :480-505; Ariel has neither yet).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "apr_cmd.h"
#include "process.h"

#ifndef APR_PATH_MUTATION
#define APR_PATH_MUTATION 0
#endif

#define BSD_ENOENT 2
#define BSD_EINVAL 22
#define BSD_EOPNOTSUPP 45
#define INVALID_ID 0xFFFFFFFFu
#define SCE_ENOENT ((int)0x80020002u)

int ariel_file_open_ro(const char *path);       /* kernel_file.c */

struct apr_file {
	int fd;
	dev_t dev;
	ino_t ino;
	uint64_t size;
};

static pthread_mutex_t g_lk = PTHREAD_MUTEX_INITIALIZER;
static struct apr_file *g_files;
static uint32_t g_nfiles, g_cap;

static int fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

/* one path: true with its id and size */
static bool resolve(const char *path, uint32_t *id, uint64_t *size)
{
	if (!path)
		return false;
	int fd = ariel_file_open_ro(path);
	if (fd < 0)
		return false;
	struct stat st;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		close(fd);
		return false;
	}
	pthread_mutex_lock(&g_lk);
	uint32_t i;
	for (i = 0; i < g_nfiles; i++)
		if (g_files[i].dev == st.st_dev && g_files[i].ino == st.st_ino)
			break;
	if (i < g_nfiles) {
		close(fd);
	} else {
		if (g_nfiles == g_cap) {
			uint32_t cap = g_cap ? g_cap * 2 : 256;
			struct apr_file *n = realloc(g_files, cap * sizeof *n);
			if (!n) {
				pthread_mutex_unlock(&g_lk);
				close(fd);
				return false;
			}
			g_files = n;
			g_cap = cap;
		}
		g_files[i] = (struct apr_file){ fd, st.st_dev, st.st_ino, (uint64_t)st.st_size };
		g_nfiles++;
	}
	uint64_t sz = g_files[i].size;
	pthread_mutex_unlock(&g_lk);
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
	const bool found = resolve(path, &id, &size);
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

/* an id's size. An unknown id is errno 45 before the pointer is looked at, *size left alone: a payload
 * on a PS5 11.60 got that for three ids (lot5-ampr.md, A3); a known id with a null pointer was not tried */
int sceKernelAprGetFileSize(uint32_t id, uint64_t *size)
{
	ARIEL_CALL_HOT("%u, %p", id, (void *)size);
	pthread_mutex_lock(&g_lk);
	const bool known = id < g_nfiles;
	const uint64_t bytes = known ? g_files[id].size : 0;
	pthread_mutex_unlock(&g_lk);
	if (!known)
		return fail(APR_PATH_MUTATION == 4 ? BSD_EINVAL : BSD_EOPNOTSUPP);
	if (!size)
		return fail(BSD_EINVAL);
	*size = bytes;
	return 0;
}

/* the console's struct stat (FreeBSD amd64 pre-ino64, 0x78 bytes), filled from fstat(2) as
 * kernel_file.c fills it: Linux stat to the PS5's 32-bit dev/ino, times, ctime as birth time. */
struct apr_ps5_ts { int64_t tv_sec, tv_nsec; };
struct apr_ps5_stat {
	uint32_t st_dev, st_ino;
	uint16_t st_mode, st_nlink;
	uint32_t st_uid, st_gid, st_rdev;
	struct apr_ps5_ts st_atim, st_mtim, st_ctim;
	int64_t st_size, st_blocks;
	uint32_t st_blksize, st_flags, st_gen;
	int32_t st_lspare;
	struct apr_ps5_ts st_birthtim;
};
_Static_assert(sizeof(struct apr_ps5_stat) == 0x78, "PS5 struct stat is 0x78 bytes");

/* sceKernelAprGetFileStat(id, stat): an unknown id EOPNOTSUPP before the null pointer (as
 * sceKernelAprGetFileSize), a null output EINVAL; fill the console's stat from the open file's
 * fstat (AnyPS5 Apr.cpp:2348-2356, research/libkernel-spec/apr.md). title F's first APR call. */
int sceKernelAprGetFileStat(uint32_t id, void *stat)
{
	ARIEL_CALL_HOT("%u, %p", id, stat);
	pthread_mutex_lock(&g_lk);
	const bool known = id < g_nfiles;
	const int fd = known ? g_files[id].fd : -1;
	pthread_mutex_unlock(&g_lk);
	if (!known)
		return fail(APR_PATH_MUTATION == 4 ? BSD_EINVAL : BSD_EOPNOTSUPP);
	if (!stat)
		return fail(BSD_EINVAL);
	struct stat s;
	if (fstat(fd, &s) != 0)
		return fail(5);       /* BSD EIO */
	struct apr_ps5_stat o;
	memset(&o, 0, sizeof o);
	o.st_dev = (uint32_t)s.st_dev;
	o.st_ino = (uint32_t)s.st_ino;
	o.st_mode = (uint16_t)s.st_mode;
	o.st_nlink = (uint16_t)s.st_nlink;
	o.st_uid = s.st_uid;
	o.st_gid = s.st_gid;
	o.st_rdev = (uint32_t)s.st_rdev;
	o.st_atim = (struct apr_ps5_ts){ s.st_atim.tv_sec, s.st_atim.tv_nsec };
	o.st_mtim = (struct apr_ps5_ts){ s.st_mtim.tv_sec, s.st_mtim.tv_nsec };
	o.st_ctim = (struct apr_ps5_ts){ s.st_ctim.tv_sec, s.st_ctim.tv_nsec };
	o.st_birthtim = o.st_ctim;
	o.st_size = (int64_t)s.st_size;
	o.st_blocks = (int64_t)s.st_blocks;
	o.st_blksize = (uint32_t)s.st_blksize;
	memcpy(stat, &o, sizeof o);
	return 0;
}

/* for the command-buffer reads to come: the Linux descriptor behind an id, or -1 */
int ariel_apr_fd(uint32_t id)
{
	pthread_mutex_lock(&g_lk);
	int fd = id < g_nfiles ? g_files[id].fd : -1;
	pthread_mutex_unlock(&g_lk);
	return fd;
}

/* ======================================== submission ======================================== */

struct apr_work {
	uint8_t *bytes;
	uint32_t n, id, priority;
	const char *kind;
	struct apr_work *next;
};

/* BC-250: one queue and worker per priority (AnyPS5 Apr.cpp:714-801: submissions of different
 * priorities run independently, so a WaitOnCounter in one queue cannot hold another queue's
 * counter write behind it). Ids are global across all queues; g_done tracks completion per id
 * because later submissions on another priority may finish before an earlier blocked one. */
#define APR_PRIORITIES 32
struct apr_queue {
	struct apr_work *head, *tail;
	pthread_cond_t ready;
	int started;
};
static struct apr_queue g_queues[APR_PRIORITIES];
static pthread_mutex_t g_q = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_q_done = PTHREAD_COND_INITIALIZER;
static uint32_t g_issued;
static uint8_t *g_done;
static uint32_t g_done_cap;

static void run_read(const struct apr_read_file *r)
{
	int fd = ariel_apr_fd(r->file_id);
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
		if (got < 0 && errno == EFAULT) {
			/* the destination is not mapped (yet): give an asynchronous mapping time to
			 * arrive, then continue permissively instead of stopping the run */
			bool ok = false;
			for (int t = 1; t <= 250; t += t < 32 ? t : 32) {
				struct timespec ts = { 0, (long)t * 1000000L };
				nanosleep(&ts, NULL);
				got = pread(fd, dst + done, want, (off_t)(r->offset + done));
				if (got >= 0) {
					ok = true;
					break;
				}
				if (errno != EFAULT)
					break;
			}
			if (!ok) {
				printf("[apr] ReadFile id %u at %#llx: EFAULT at dst %p (size %#llx, done %#llx); "
				       "continuing permissively (rest skipped)\n", r->file_id,
				       (unsigned long long)(r->offset + done), (void *)(dst + done),
				       (unsigned long long)r->size, (unsigned long long)done);
				break;
			}
		}
		if (got < 0) {
			snprintf(why, sizeof why, "APR: ReadFile id %u at %#llx: Linux errno %d (dst %p, size %#llx"
				 ", done %#llx)\n", r->file_id,
				 (unsigned long long)(r->offset + done), errno, (void *)(dst + done),
				 (unsigned long long)r->size, (unsigned long long)done);
			ariel_stop(why);
		}
		if (got == 0) {
			memset(dst + done, 0, (size_t)(r->size - done));    /* past the end of the file */
			break;
		}
		done += (uint64_t)got;
	}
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
 * Written from research/clean-room/kernel_apr.md (sections 2 to 4). Only the worker thread runs
 * records, so only it reads or writes the counters (spec section 3): they need no lock. */

/* every counter a title can name with the API's uint8_t exists (spec section 4, choice 2) */
#define APR_NUM_COUNTERS 256u

static uint32_t g_apr_ctr[APR_NUM_COUNTERS];    /* process wide, zero at start (spec 2.1) */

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

static uint64_t ctr_load(struct ctr_slice s)
{
	if (s.bits == 64)
		return __atomic_load_n(&g_apr_ctr[s.k], __ATOMIC_ACQUIRE) |
		       (uint64_t)__atomic_load_n(&g_apr_ctr[s.k + 1], __ATOMIC_ACQUIRE) << 32;
	return __atomic_load_n(&g_apr_ctr[s.k], __ATOMIC_ACQUIRE) >> s.shift & low_bits(s.bits);
}

/* changes only the slice's bits */
static void ctr_store(struct ctr_slice s, uint64_t v)
{
	if (s.bits == 64) {
		__atomic_store_n(&g_apr_ctr[s.k], (uint32_t)v, __ATOMIC_RELEASE);
		__atomic_store_n(&g_apr_ctr[s.k + 1], (uint32_t)(v >> 32), __ATOMIC_RELEASE);
		return;
	}
	const uint32_t keep = ~(uint32_t)(low_bits(s.bits) << s.shift);
	uint32_t old = __atomic_load_n(&g_apr_ctr[s.k], __ATOMIC_RELAXED);
	__atomic_store_n(&g_apr_ctr[s.k], (old & keep) | (uint32_t)((v & low_bits(s.bits)) << s.shift),
			 __ATOMIC_RELEASE);
}

/* a whole 32-bit counter, for WriteAddressFromCounter and its pair (spec 2.1) */
static uint32_t ctr_word(uint32_t k)
{
	if (k >= APR_NUM_COUNTERS)
		ctr_bad("WriteAddressFromCounter", k, 1);
	return __atomic_load_n(&g_apr_ctr[k], __ATOMIC_ACQUIRE);
}

/* WriteCounter (spec 2.1): the slice's new value from its current one and `value`, cut to the
 * slice's width (so an add wraps inside the slice) */
static void apr_counter_write(uint32_t k, uint32_t access, uint32_t operation, uint64_t value)
{
	const struct ctr_slice s = ctr_slice_of("WriteCounter", k, access);
	const uint64_t old = ctr_load(s);
	uint64_t now;
	switch (operation) {
	case 0: now = value; break;             /* store */
	case 1: now = old | value; break;       /* or */
	case 2: now = old & ~value; break;      /* and with the complement */
	case 3: now = old ^ value; break;       /* exclusive or */
	case 4: now = old + value; break;       /* add */
	default: {
		char why[120];
		snprintf(why, sizeof why, "APR: WriteCounter operation %u: not one of the five (0 to 4)\n", operation);
		ariel_stop(why);
		return;
	}
	}
	ctr_store(s, now & low_bits(s.bits));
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
	return t->address ? __atomic_load_n(t->address, __ATOMIC_ACQUIRE) : ctr_load(t->slice);
}

/* holds the run until the compare holds (spec 2.2). Ariel's choice of how: a sleep that starts at
 * 1 us and doubles up to 256 us, so a short wait costs little. BC-250: a wait still unsatisfied
 * after 1 s is logged once (at most 128 lines per run) but keeps holding the worker; continuing
 * permissively at 1 s broke title F's PRT streaming (AMM unmapped a range before the APR ReadFile
 * the wait was protecting, giving EFAULT and skipped texture chunks). A hard safety bound (30 s by
 * default, ARIEL_APR_WAIT_LIMIT_MS) still continues permissively so a genuine deadlock does not
 * freeze the run forever. AMM runs on its own worker (ariel_apr_run_amm); its waits on APR workers
 * and the APR workers' waits on AMM handshakes have needed up to ~0.4 s while the producer works
 * through its queue. */
#define APR_WAIT_WARN_NS 1000000000ll
#define APR_WAIT_LIMIT_DEFAULT_MS 30000ull
static uint64_t apr_wait_limit_ns(void)
{
	static uint64_t limit;
	if (limit)
		return limit;
	uint64_t ms = APR_WAIT_LIMIT_DEFAULT_MS;
	const char *e = getenv("ARIEL_APR_WAIT_LIMIT_MS");
	if (e && *e) {
		char *end;
		unsigned long long v = strtoull(e, &end, 10);
		if (!*end && v >= 1000u && v <= 600000u)
			ms = v;
	}
	limit = ms * 1000000ull;
	return limit;
}

static void apr_wait(const struct apr_wait_target *t, unsigned compare, uint64_t reference, uint64_t mask,
		     const struct apr_work *w, uint32_t at)
{
	const unsigned width = t->address ? 64 : t->slice.bits;
	if (apr_compare(compare, wait_target_value(t), reference, mask, width))
		return;
	struct timespec start, now, nap = { 0, 1000 };
	clock_gettime(CLOCK_MONOTONIC, &start);
	const uint64_t limit = apr_wait_limit_ns();
	bool warned = false;
	for (;;) {
		nanosleep(&nap, NULL);
		if (apr_compare(compare, wait_target_value(t), reference, mask, width))
			return;
		if (nap.tv_nsec < 256000)
			nap.tv_nsec *= 2;
		clock_gettime(CLOCK_MONOTONIC, &now);
		int64_t el = (int64_t)(now.tv_sec - start.tv_sec) * 1000000000ll + (now.tv_nsec - start.tv_nsec);
		if (!warned && el >= (int64_t)APR_WAIT_WARN_NS) {
			warned = true;
			static unsigned noted;
			if (noted++ < 128) {
				if (t->address)
					printf("[apr] WaitOnAddress %p (%s %#llx, mask %#llx) unsatisfied after 1 s; "
					       "keeps holding (base %p off %#x, %s prio %u, thread %s)\n",
					       (const void *)t->address, g_compare_name[compare],
					       (unsigned long long)reference, (unsigned long long)mask,
					       w ? (const void *)w->bytes : NULL, at, w && w->kind ? w->kind : "?",
					       w ? w->priority : 0u, ariel_thread_name());
				else
					printf("[apr] WaitOnCounter %u (%u bits at bit %u; %s %#llx, mask %#llx) "
					       "unsatisfied after 1 s; keeps holding (base %p off %#x, "
					       "%s prio %u, thread %s)\n", t->slice.k, t->slice.bits, t->slice.shift,
					       g_compare_name[compare], (unsigned long long)reference,
					       (unsigned long long)mask, w ? (const void *)w->bytes : NULL, at,
					       w && w->kind ? w->kind : "?", w ? w->priority : 0u,
					       ariel_thread_name());
			}
		}
		if (el >= (int64_t)limit) {
			static unsigned noted;
			if (noted++ < 64) {
				if (t->address)
					printf("[apr] WaitOnAddress %p (%s %#llx, mask %#llx) unsatisfied after %.1f s; "
					       "continuing permissively (base %p off %#x, %s prio %u, thread %s)\n",
					       (const void *)t->address, g_compare_name[compare],
					       (unsigned long long)reference, (unsigned long long)mask, (double)el / 1e9,
					       w ? (const void *)w->bytes : NULL, at, w && w->kind ? w->kind : "?",
					       w ? w->priority : 0u, ariel_thread_name());
				else
					printf("[apr] WaitOnCounter %u (%u bits at bit %u; %s %#llx, mask %#llx) "
					       "unsatisfied after %.1f s; continuing permissively (base %p off %#x, "
					       "%s prio %u, thread %s)\n", t->slice.k, t->slice.bits, t->slice.shift,
					       g_compare_name[compare], (unsigned long long)reference,
					       (unsigned long long)mask, (double)el / 1e9, w ? (const void *)w->bytes : NULL, at,
					       w && w->kind ? w->kind : "?", w ? w->priority : 0u,
					       ariel_thread_name());
			}
			return;
		}
	}
}

static void apr_wait_address(const uint64_t *address, unsigned compare, uint64_t reference,
			     const struct apr_work *w, uint32_t at)
{
	const struct apr_wait_target t = { address, { 0, 0, 64 } };
	apr_wait(&t, compare, reference, ~0ull, w, at);
}

static void apr_wait_counter(uint32_t k, uint32_t access, unsigned compare, uint64_t reference, uint64_t mask,
			     const struct apr_work *w, uint32_t at)
{
	const struct apr_wait_target t = { NULL, ctr_slice_of("WaitOnCounter", k, access) };
	apr_wait(&t, compare, reference, mask, w, at);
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

static void run(const struct apr_work *w)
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
			if (words == 6) {
				const uint64_t dst = (uint64_t)v[2] | ((uint64_t)(v[4] & 0xffffu) << 32);
				const uint64_t size = (uint64_t)v[3] + 1;
				const uint64_t offset = (uint64_t)(v[4] >> 16) | ((uint64_t)v[5] << 16);
				apr_read_and_note(&prior, v[1], dst, size, offset);
				known = true;
			} else if ((known = len == sizeof(struct apr_read_file))) {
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
				uint64_t value = ctr_word(k);
				if (op == APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR)
					value |= (uint64_t)ctr_word(k + 1) << 32;
				__atomic_store_n((uint64_t *)(uintptr_t)apr_addr(head, v[1]), value, __ATOMIC_RELEASE);
			}
			break;
		case APR_OP_WRITE_COUNTER:
			if ((known = words <= 3)) {
				if (own & APR_OWN_AT_START)
					stop_at_start("WriteCounter");
				uint32_t dk = words == 1 ? own >> 1 & 0x7F : own >> 1 & 0x7F;
				uint32_t da = words == 1 ? 1 : own >> 8 & 7;
				uint32_t dop = words == 1 ? 0 : own >> 11 & 7;
				uint64_t dval = words == 1 ? (uint64_t)(own >> 8 & 0xFFF) : ((uint64_t)v[2] << 32 | v[1]);
				if (words == 1)
					apr_counter_write(own >> 1 & 0x7F, 1, 0, own >> 8 & 0xFFF);
				else
					apr_counter_write(own >> 1 & 0x7F, own >> 8 & 7, own >> 11 & 7,
							  (uint64_t)v[2] << 32 | v[1]);
				static unsigned dbg_wc;
				if (dbg_wc++ < 2048)
					printf("[apr] WriteCounter k=%u access=%u op=%u value=%#llx -> %#llx "
					       "(base %p off %#x, %s prio %u, thread %s)\n", dk, da, dop,
					       (unsigned long long)dval,
					       (unsigned long long)ctr_load(ctr_slice_of("WriteCounter", dk, da)),
					       (const void *)w->bytes, at, w->kind ? w->kind : "?", w->priority,
					       ariel_thread_name());
			}
			break;
		case APR_OP_WAIT_ON_ADDRESS:
			if ((known = words >= 2 && words <= 4)) {
				const uint64_t *wa = (const uint64_t *)(uintptr_t)apr_addr(head, v[1]);
				uint64_t wref = (uint64_t)v[3] << 32 | v[2];
				static unsigned dbg_wa;
				if (dbg_wa++ < 2048)
					printf("[apr] WaitOnAddress begin addr=%p compare=%u ref=%#llx (own %#x, "
					       "base %p off %#x, %s prio %u, thread %s)\n", (const void *)wa, own & 7,
					       (unsigned long long)wref, own, (const void *)w->bytes, at,
					       w->kind ? w->kind : "?", w->priority, ariel_thread_name());
				apr_wait_address(wa, own & 7, wref, w, at);
				if (dbg_wa <= 2048)
					printf("[apr] WaitOnAddress done addr=%p (base %p off %#x, %s prio %u, thread %s)\n",
					       (const void *)wa, (const void *)w->bytes, at,
					       w->kind ? w->kind : "?", w->priority, ariel_thread_name());
			}
			break;
		case APR_OP_WAIT_ON_COUNTER: {
			const bool masked = own >> 14 & 1;
			uint64_t reference = v[1], mask = ~0ull;
			if (words == 1) {
				static unsigned dbg_w1;
				if (dbg_w1++ < 2048)
					printf("[apr] WaitOnCounter begin k=%u access=1 compare=%u ref=%#llx "
					       "mask=%#llx (head %#x own %#x, base %p off %#x, %s prio %u, thr %p, thread %s)\n",
					       own & 0xFF, own >> 8 & 7, (unsigned long long)(own >> 11 & 0xFF),
					       (unsigned long long)mask, head, own, (const void *)w->bytes, at,
					       w->kind ? w->kind : "?", w->priority, (void *)ariel_thread(),
					       ariel_thread_name());
				apr_wait_counter(own & 0xFF, 1, own >> 8 & 7, own >> 11 & 0xFF, mask, w, at);
				if (dbg_w1 <= 2048)
					printf("[apr] WaitOnCounter done k=%u (base %p off %#x, %s prio %u, thread %s)\n",
					       own & 0xFF, (const void *)w->bytes, at, w->kind ? w->kind : "?",
					       w->priority, ariel_thread_name());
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
			static unsigned dbg_w;
			if (dbg_w++ < 2048)
				printf("[apr] WaitOnCounter begin k=%u access=%u compare=%u ref=%#llx mask=%#llx "
				       "(words %u, base %p off %#x, %s prio %u, thread %s)\n", own & 0xFF,
				       own >> 11 & 7, own >> 8 & 7, (unsigned long long)reference,
				       (unsigned long long)mask, words, (const void *)w->bytes, at,
				       w->kind ? w->kind : "?", w->priority, ariel_thread_name());
			apr_wait_counter(own & 0xFF, own >> 11 & 7, own >> 8 & 7, reference, mask, w, at);
			if (dbg_w <= 2048)
				printf("[apr] WaitOnCounter done k=%u (base %p off %#x, %s prio %u, thread %s)\n",
				       own & 0xFF, (const void *)w->bytes, at, w->kind ? w->kind : "?",
				       w->priority, ariel_thread_name());
			known = true;
			break;
		}
		case APR_OP_AMM_MAP_AS_PRT:
			if ((known = words == 3)) {
				uint64_t a = ((uint64_t)(own & 3u) << 32 | v[1]) << 14;
				uint64_t z = ((uint64_t)(own >> 2 & 3u) << 32 | v[2]) << 14;
				if (ariel_amm_map_as_prt(a, z) != 0)
					ariel_stop("AMM: MapAsPrt failed\n");
			}
			break;
		case APR_OP_AMM_ALLOCATE_PA_FOR_PRT:
			if ((known = words == 4)) {
				uint64_t a = ((uint64_t)(own & 3u) << 32 | v[1]) << 14;
				uint64_t z = ((uint64_t)(own >> 2 & 3u) << 32 | v[2]) << 14;
				int32_t type = (int32_t)v[3];
				int32_t protection = (int32_t)(own >> 4 & 0x3FFu);
				int r = ariel_amm_allocate_pa_for_prt(a, z, type, protection);
				if (r != 0) {
					static unsigned noted;
					if (noted++ < 16)
						printf("[apr] AMM: AllocatePaForPrt at %#llx size %#llx failed: %#x; "
						       "continuing permissively\n", (unsigned long long)a,
						       (unsigned long long)z, (unsigned)r);
				}
			}
			break;
		case APR_OP_AMM_UNMAP_TO_PRT:
			if ((known = words == 3)) {
				uint64_t a = ((uint64_t)(own & 3u) << 32 | v[1]) << 14;
				uint64_t z = ((uint64_t)(own >> 2 & 3u) << 32 | v[2]) << 14;
				int r = ariel_amm_unmap_to_prt(a, z);
				if (r != 0) {
					static unsigned noted;
					if (noted++ < 16)
						printf("[apr] AMM: UnmapToPrt at %#llx size %#llx failed: %#x; "
						       "continuing permissively\n", (unsigned long long)a,
						       (unsigned long long)z, (unsigned)r);
				}
			}
			break;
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

/* AMM's own asynchronous worker and FIFO. AMM command buffers wait on counters the APR workers
 * write and the APR workers wait on counters an AMM buffer writes; queueing AMM on its own worker
 * keeps both sides independent and the title's threads free to submit the work that satisfies them.
 * The recorded bytes are copied at submit, as for APR, so the title may reuse its buffer. */
static pthread_mutex_t g_amm_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_amm_cv = PTHREAD_COND_INITIALIZER;
static struct apr_work *g_amm_head, *g_amm_tail;
static bool g_amm_started;

static void *amm_worker(void *arg)
{
	(void)arg;
	pthread_setname_np(pthread_self(), "ariel-amm");
	for (;;) {
		pthread_mutex_lock(&g_amm_mu);
		while (!g_amm_head)
			pthread_cond_wait(&g_amm_cv, &g_amm_mu);
		struct apr_work *w = g_amm_head;
		g_amm_head = w->next;
		if (!g_amm_head)
			g_amm_tail = NULL;
		pthread_mutex_unlock(&g_amm_mu);
		run(w);
		free(w->bytes);
		free(w);
	}
	return NULL;
}

int ariel_apr_run_amm(const void *bytes, uint32_t len, uint32_t priority)
{
	if (!bytes || !len)
		return 0;
	struct apr_work *w = calloc(1, sizeof *w);
	if (!w)
		return -1;
	w->bytes = malloc(len);
	if (!w->bytes) {
		free(w);
		return -1;
	}
	memcpy(w->bytes, bytes, len);
	w->n = len;
	w->priority = priority;
	w->kind = "amm";
	pthread_mutex_lock(&g_amm_mu);
	if (!g_amm_started) {
		pthread_t t;
		if (pthread_create(&t, NULL, amm_worker, NULL)) {
			pthread_mutex_unlock(&g_amm_mu);
			free(w->bytes);
			free(w);
			return -1;
		}
		pthread_detach(t);
		g_amm_started = true;
	}
	if (g_amm_tail)
		g_amm_tail->next = w;
	else
		g_amm_head = w;
	g_amm_tail = w;
	pthread_cond_signal(&g_amm_cv);
	pthread_mutex_unlock(&g_amm_mu);
	return 0;
}

static void *apr_worker(void *arg)
{
	const unsigned p = (unsigned)(uintptr_t)arg;
	struct apr_queue *q = &g_queues[p];
	char name[16];
	snprintf(name, sizeof name, "ariel-apr%u", p);
	pthread_setname_np(pthread_self(), name);
	for (;;) {
		pthread_mutex_lock(&g_q);
		while (!q->head)
			pthread_cond_wait(&q->ready, &g_q);
		struct apr_work *w = q->head;
		q->head = w->next;
		if (!q->head)
			q->tail = NULL;
		pthread_mutex_unlock(&g_q);
		run(w);
		pthread_mutex_lock(&g_q);
		g_done[w->id] = 1;
		pthread_cond_broadcast(&g_q_done);
		pthread_mutex_unlock(&g_q);
		free(w->bytes);
		free(w);
	}
	return NULL;
}

static int submit(const struct apr_cmdbuf *b, uint32_t priority, uint32_t *id)
{
	static unsigned noted_prio;
	if (priority >= APR_PRIORITIES) {
		if (noted_prio++ < 4)
			printf("[apr] submission priority %u clamped to %u\n", priority, APR_PRIORITIES - 1);
		priority = APR_PRIORITIES - 1;
	}
	struct apr_work *w = calloc(1, sizeof *w);
	if (!w || (b->offset && !(w->bytes = malloc(b->offset)))) {
		free(w->bytes);
		free(w);
		return fail(12);
	}
	if (b->offset)
		memcpy(w->bytes, b->base, b->offset);
	w->n = b->offset;
	w->priority = priority;
	w->kind = "apr";
	pthread_mutex_lock(&g_q);
	if (g_issued + 1 >= g_done_cap) {
		uint32_t nc = g_done_cap ? g_done_cap : 256;
		while (nc <= g_issued + 1)
			nc *= 2;
		uint8_t *n = realloc(g_done, nc);
		if (!n) {
			pthread_mutex_unlock(&g_q);
			free(w->bytes);
			free(w);
			return fail(12);
		}
		memset(n + g_done_cap, 0, nc - g_done_cap);
		g_done = n;
		g_done_cap = nc;
	}
	struct apr_queue *q = &g_queues[priority];
	if (!q->started) {
		pthread_t t;
		if (pthread_cond_init(&q->ready, NULL) || pthread_create(&t, NULL, apr_worker, (void *)(uintptr_t)priority)) {
			pthread_mutex_unlock(&g_q);
			free(w->bytes);
			free(w);
			return fail(12);
		}
		pthread_detach(t);
		q->started = 1;
	}
	w->id = ++g_issued;
	g_done[w->id] = 0;
	if (q->tail)
		q->tail->next = w;
	else
		q->head = w;
	q->tail = w;
	pthread_cond_signal(&q->ready);
	pthread_mutex_unlock(&g_q);
	if (id)
		*id = w->id;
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

int sceKernelAprWaitCommandBuffer(uint32_t id)
{
	ARIEL_CALL_HOT("%u", id);
	ariel_defer_begin();
	pthread_mutex_lock(&g_q);
	while (id <= g_issued && !(id < g_done_cap && g_done[id])) {
		int depth = ariel_defer_open();
		pthread_cond_wait(&g_q_done, &g_q);
		ariel_defer_close(depth);
	}
	pthread_mutex_unlock(&g_q);
	ariel_defer_end();
	return 0;
}
