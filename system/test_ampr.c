// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceAmpr's recording calls and measures (libs/ampr.c) and of
 * libkernel's path calls (libs/kernel_apr.c) against research/clean-room/lot5-ampr.md: the order of
 * the refusals, the ranges at their edges, whole records, every size step with its record, the markers, the open
 * map and the read flag, the eight path calls, the descriptors the files behind the ids take. What the records do when they run, and the calls'
 * ordinary use, are test_files.c's. Run by `make -C system check-ampr`, which also builds this
 * program against the two libraries with one rule broken (AMPR_MUTATION, APR_PATH_MUTATION, APR_QUEUE_MUTATION: their
 * headers) and requires each to fail the check that names the rule.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include "apr_cmd.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
static int g_stop_to_stderr;    /* the cases that throw their long log away */
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	if (g_stop_to_stderr)
		dprintf(2, "[stop] %s", why);
	_exit(9);
}
uint64_t sceKernelGetProcessTimeCounter(void) { return 1; }

/* the linker sends kernel_apr.c's calls here (--wrap): the last path it looked up, "" for none */
static char g_looked_up[4096];
int __real_ariel_file_open_ro(const char *path);
int __wrap_ariel_file_open_ro(const char *path);
int __wrap_ariel_file_open_ro(const char *path)
{
	snprintf(g_looked_up, sizeof g_looked_up, "%s", path);
	return __real_ariel_file_open_ro(path);
}

/* an exFAT drive as Linux shows it: the file system's magic, an inode number made up each time, and the
 * creation time the case gives (g_born_ns after the second g_born_s) */
static int g_exfat;
static int64_t g_born_s = 1700000000;
static uint32_t g_born_ns;
int __real_fstatfs(int fd, struct statfs *fs);
int __wrap_fstatfs(int fd, struct statfs *fs);
int __wrap_fstatfs(int fd, struct statfs *fs)
{
	const int r = __real_fstatfs(fd, fs);
	if (!r && g_exfat)
		fs->f_type = EXFAT_SUPER_MAGIC;
	return r;
}
int __real_statx(int fd, const char *path, int flags, unsigned mask, struct statx *st);
int __wrap_statx(int fd, const char *path, int flags, unsigned mask, struct statx *st);
int __wrap_statx(int fd, const char *path, int flags, unsigned mask, struct statx *st)
{
	static uint64_t made_up = 1ull << 40;
	const int r = __real_statx(fd, path, flags, mask, st);
	if (!r && g_exfat) {
		st->stx_ino = made_up++;
		st->stx_mask |= STATX_BTIME;
		st->stx_btime.tv_sec = g_born_s;
		st->stx_btime.tv_nsec = g_born_ns;
	}
	return r;
}

/* the title's exception raised on this thread with a lock just taken: the g_raise_at-th from now */
static __thread int g_raise_at;
int __real_pthread_mutex_lock(pthread_mutex_t *m);
int __wrap_pthread_mutex_lock(pthread_mutex_t *m);
int __wrap_pthread_mutex_lock(pthread_mutex_t *m)
{
	const int r = __real_pthread_mutex_lock(m);
	if (g_raise_at && !--g_raise_at)
		raise(ARIEL_RAISE_SIGNAL);
	return r;
}

/* a drive that takes its time to open a file: until the case says so, or 5 s */
static int g_gate, g_gate_reached, g_gate_open, g_gate_late, g_host_opens;
int __real_ariel_file_open_host_ro(const char *host, bool app0);
int __wrap_ariel_file_open_host_ro(const char *host, bool app0);
int __wrap_ariel_file_open_host_ro(const char *host, bool app0)
{
	__atomic_fetch_add(&g_host_opens, 1, __ATOMIC_SEQ_CST);
	if (g_gate) {
		__atomic_store_n(&g_gate_reached, 1, __ATOMIC_SEQ_CST);
		int ms = 0;
		while (!__atomic_load_n(&g_gate_open, __ATOMIC_SEQ_CST) && ms++ < 5000)
			usleep(1000);
		if (ms > 5000)
			g_gate_late = 1;
	}
	return __real_ariel_file_open_host_ro(host, app0);
}

/* a slow drive: the time for the other threads to open more files than APR holds, with this one in use */
static int g_slow, g_read_fails;
ssize_t __real_pread(int fd, void *to, size_t n, off_t at);
ssize_t __wrap_pread(int fd, void *to, size_t n, off_t at);
ssize_t __wrap_pread(int fd, void *to, size_t n, off_t at)
{
	if (g_slow)
		usleep(500);
	if (g_read_fails) {
		errno = EIO;
		return -1;
	}
	return __real_pread(fd, to, n, at);
}

typedef struct apr_cmdbuf cb;
int sceAmprCommandBufferConstructor(cb *);
int sceAmprAprCommandBufferConstructor(cb *, uint64_t *, uint64_t *);
int sceAmprCommandBufferSetBuffer(cb *, void *, uint32_t);
int sceAmprCommandBufferReset(cb *);
void *sceAmprCommandBufferClearBuffer(cb *);

int sceAmprAprCommandBufferReadFile(cb *, uint64_t *, uint64_t *, uint32_t, void *, uint64_t, uint64_t);
int sceAmprAprCommandBufferReadFileGather(cb *, uint64_t *, uint64_t *, uint64_t, uint64_t);
int sceAmprAprCommandBufferReadFileScatter(cb *, uint64_t *, uint64_t *, void *, uint64_t);
int sceAmprAprCommandBufferReadFileGatherScatter(cb *, uint64_t *, uint64_t *, void *, uint64_t, uint64_t);
int sceAmprAprCommandBufferResetGatherScatterState(cb *, uint64_t *, uint64_t *);
int sceAmprCommandBufferWriteKernelEventQueue_04_00(cb *, uint64_t, int32_t, uint64_t, uint64_t);
int sceAmprCommandBufferWriteAddress_04_00(cb *, uint64_t, uint64_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(cb *, uint64_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromCounter_04_00(cb *, uint64_t, uint8_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromCounterPair_04_00(cb *, uint64_t, uint8_t, uint64_t);
int sceAmprCommandBufferWriteCounter_04_00(cb *, uint8_t, uint8_t, uint64_t, uint8_t, uint8_t);
int sceAmprCommandBufferWaitOnAddress_04_00(cb *, uint64_t, uint64_t, uint8_t, uint8_t);
int sceAmprCommandBufferWaitOnCounter_04_00(cb *, uint8_t, uint8_t, uint64_t, uint8_t, uint8_t, uint64_t, uint8_t);
int sceAmprCommandBufferNop(cb *, uint32_t);
int sceAmprCommandBufferNopWithData(cb *, uint32_t, const uint32_t *);
int sceAmprCommandBufferConstructNop(cb *, int16_t, const void *, uint32_t, const uint32_t *);
int sceAmprCommandBufferSetMarker(cb *, const char *);
int sceAmprCommandBufferSetMarkerWithColor(cb *, const char *, const uint32_t *);
int sceAmprCommandBufferPushMarker(cb *, const char *);
int sceAmprCommandBufferPushMarkerWithColor(cb *, const char *, uint32_t);
int sceAmprCommandBufferPopMarker(cb *);
int sceAmprCommandBufferConstructMarker(cb *, uint32_t, const char *, const uint32_t *);
int sceAmprAprCommandBufferMapBegin(cb *, uint64_t, uint64_t, int32_t, int32_t);
int sceAmprAprCommandBufferMapDirectBegin(cb *, uint64_t, uint64_t, uint64_t, int32_t, int32_t);
int sceAmprAprCommandBufferMapEnd(cb *);

uint64_t sceAmprMeasureCommandSizeWriteAddress_04_00(uint64_t, uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(uint64_t, uint8_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(uint64_t, uint8_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteCounter_04_00(uint8_t, uint8_t, uint64_t, uint8_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeWaitOnAddress_04_00(uint64_t, uint64_t, uint8_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeWaitOnCounter_04_00(uint8_t, uint8_t, uint64_t, uint8_t, uint8_t, uint64_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeNop(uint32_t);
uint64_t sceAmprMeasureCommandSizeNopWithData(uint32_t);
uint64_t sceAmprMeasureCommandSizeSetMarker(const char *);
uint64_t sceAmprMeasureCommandSizeSetMarkerWithColor(const char *, uint32_t);
uint64_t sceAmprMeasureCommandSizePushMarker(const char *);
uint64_t sceAmprMeasureCommandSizePushMarkerWithColor(const char *, uint32_t);
uint64_t sceAmprMeasureCommandSizePopMarker(void);
uint64_t sceAmprMeasureCommandSizeReadFileGather(uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeReadFileScatter(void *, uint64_t);
uint64_t sceAmprMeasureCommandSizeReadFileGatherScatter(void *, uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeResetGatherScatterState(void);
uint64_t sceAmprMeasureCommandSizeMapBegin(uint64_t, uint64_t, uint32_t, uint32_t);
uint64_t sceAmprMeasureCommandSizeMapDirectBegin(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t);
uint64_t sceAmprMeasureCommandSizeMapEnd(void);

int sceKernelAprResolveFilepathsToIds(const char **, uint32_t, uint32_t *, uint32_t *);
int sceKernelAprResolveFilepathsToIdsAndFileSizes(const char **, uint32_t, uint32_t *, uint64_t *, uint32_t *);
int sceKernelAprResolveFilepathsWithPrefixToIds(const char *, const char **, uint32_t, uint32_t *, uint32_t *);
int sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizes(const char *, const char **, uint32_t, uint32_t *, uint64_t *,
							    uint32_t *);
int sceKernelAprResolveFilepathsToIdsForEach(const char **, uint32_t, uint32_t *, int *);
int sceKernelAprResolveFilepathsToIdsAndFileSizesForEach(const char **, uint32_t, uint32_t *, uint64_t *, int *);
int sceKernelAprResolveFilepathsWithPrefixToIdsForEach(const char *, const char **, uint32_t, uint32_t *, int *);
int sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizesForEach(const char *, const char **, uint32_t, uint32_t *,
								   uint64_t *, int *);
int sceKernelAprGetFileSize(uint32_t, uint64_t *);
int sceKernelAprGetFileStat(uint32_t, void *);
int sceKernelAprSubmitCommandBuffer(const cb *, uint32_t);
int sceKernelAprSubmitCommandBufferAndGetId(const cb *, uint32_t, uint32_t *);
int sceKernelAprWaitCommandBuffer(uint32_t);
int sceKernelOpen(const char *, int, uint16_t);
int sceKernelClose(int);

#define EINVAL_ ((int)0x80020016u)
#define EPERM_ ((int)0x80020001u)
#define NO_SIZE 0x80020016ull   /* a measure of arguments out of range */
#define SPOT 0x200000000ull     /* an address and a map start in range; nothing here runs a record */

static int g_checks, g_bad;

static void check(const char *what, const char *part, uint64_t got, uint64_t want)
{
	g_checks++;
	if (got == want)
		return;
	g_bad++;
	printf("[bad] %s%s: got %#llx, want %#llx\n", what, part, (unsigned long long)got, (unsigned long long)want);
}

/* ---- a buffer and its memory, compared whole ---- */

struct bench {
	cb b;
	uint64_t gather, scatter;
	uint8_t mem[512];
};

static void make(struct bench *t)
{
	memset(t, 0xA5, sizeof *t);
	sceAmprCommandBufferConstructor(&t->b);
	sceAmprAprCommandBufferConstructor(&t->b, &t->gather, &t->scatter);
	sceAmprCommandBufferSetBuffer(&t->b, t->mem, sizeof t->mem);
}

/* with a map open, and the memory taken away when `bound` is 0 */
static void make_mapped(struct bench *t, int bound)
{
	make(t);
	check("setup: map begin", "", (uint32_t)sceAmprAprCommandBufferMapBegin(&t->b, SPOT, 0x4000, 0, 3), 0);
	if (!bound)
		sceAmprCommandBufferClearBuffer(&t->b);
}

/* the call answers `want` and leaves the object and its memory as they were */
#define REFUSED(what, t, call, want) do { \
	const struct bench was_ = *(t); \
	check(what, "", (uint32_t)(call), (uint32_t)(want)); \
	check(what, ": nothing changed", memcmp(&was_, (t), sizeof was_) != 0, 0); \
} while (0)

/* the measure answers `bytes`; the recording takes as many, in `records` commands, and touches
 * nothing else of the object or the memory */
static void taken(const char *what, const struct bench *was, const struct bench *t, uint64_t measure, int r, uint32_t bytes,
		  uint32_t records)
{
	const uint32_t at = was->b.offset;
	check(what, ": measure", measure, bytes);
	check(what, ": recorded", (uint32_t)r, 0);
	check(what, ": bytes used", t->b.offset - at, bytes);
	check(what, ": commands", t->b.num_commands - was->b.num_commands, records);
	check(what, ": the object's other fields", t->b.type != was->b.type || t->b.size != was->b.size ||
	      t->b.base != was->b.base, 0);
	check(what, ": the memory around the record",
	      memcmp(t->mem, was->mem, at) || memcmp(t->mem + at + bytes, was->mem + at + bytes, sizeof t->mem - at - bytes), 0);
}

#define TAKEN_N(what, t, measure, call, bytes, records) do { \
	if (sizeof (t)->mem - (t)->b.offset < 200) \
		sceAmprCommandBufferReset(&(t)->b); \
	const struct bench was_ = *(t); \
	const uint64_t m_ = (measure); \
	const int r_ = (call); \
	taken(what, &was_, (t), m_, r_, bytes, records); \
} while (0)
#define TAKEN(what, t, measure, call, bytes) TAKEN_N(what, t, measure, call, bytes, 1)

/* word k of the last record, which is n words long */
static uint32_t word_of(const struct bench *t, uint32_t n, uint32_t k)
{
	uint32_t w;
	memcpy(&w, t->mem + t->b.offset - n * 4 + k * 4, 4);
	return w;
}

/* fn in a child: its exit status (9: ariel_stop) and what it printed */
static int in_child(void (*fn)(void *), void *arg, char *out, size_t n)
{
	int p[2], st = 0;
	fflush(stdout);
	if (pipe(p))
		return -1;
	const pid_t pid = fork();
	if (!pid) {
		dup2(p[1], 1);
		close(p[0]);
		close(p[1]);
		alarm(20);
		fn(arg);
		fflush(stdout);
		_exit(0);
	}
	close(p[1]);
	size_t got = 0;
	for (ssize_t k; got < n - 1 && (k = read(p[0], out + got, n - 1 - got)) > 0;)
		got += (size_t)k;
	out[got] = 0;
	close(p[0]);
	if (pid < 0 || waitpid(pid, &st, 0) != pid)
		return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- the order of the refusals (section 2) ---- */

#define WRITES 6
static const char *const g_write_name[WRITES] = { "WriteAddress", "WriteAddressFromTimeCounter", "WriteAddressFromCounter",
						  "WriteAddressFromCounterPair", "WriteCounter", "WriteKernelEventQueue" };

/* write k; good 0: an argument out of range */
static int write_k(int k, cb *b, int good, uint64_t at_start)
{
	const uint64_t a = good ? SPOT : 0;
	switch (k) {
	case 0: return sceAmprCommandBufferWriteAddress_04_00(b, a, 1, at_start);
	case 1: return sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(b, a, at_start);
	case 2: return sceAmprCommandBufferWriteAddressFromCounter_04_00(b, a, 1, at_start);
	case 3: return sceAmprCommandBufferWriteAddressFromCounterPair_04_00(b, a, 2, at_start);
	case 4: return sceAmprCommandBufferWriteCounter_04_00(b, 1, good ? 1 : 8, 1, 0, (uint8_t)at_start);
	default: return sceAmprCommandBufferWriteKernelEventQueue_04_00(b, a, 1, 1, at_start);
	}
}

static void order(void)
{
	struct bench t;
	char what[160];
	for (int k = 0; k < WRITES; k++) {
#define NAMED(text) (snprintf(what, sizeof what, "order: %s, " text, g_write_name[k]), what)
		make(&t);
		REFUSED(NAMED("a bad argument with a null buffer"), &t, write_k(k, NULL, 0, 0), EINVAL_);
		REFUSED(NAMED("a null buffer"), &t, write_k(k, NULL, 1, 0), EINVAL_);
		REFUSED(NAMED("a bad argument"), &t, write_k(k, &t.b, 0, 0), EINVAL_);
		sceAmprCommandBufferClearBuffer(&t.b);
		REFUSED(NAMED("a bad argument with no memory"), &t, write_k(k, &t.b, 0, 0), EINVAL_);
		REFUSED(NAMED("no memory"), &t, write_k(k, &t.b, 1, 0), EPERM_);
		make_mapped(&t, 1);
		REFUSED(NAMED("a bad argument in a map"), &t, write_k(k, &t.b, 0, 0), EINVAL_);
		snprintf(what, sizeof what, "map: %s on completion refused", g_write_name[k]);
		REFUSED(what, &t, write_k(k, &t.b, 1, 0), EPERM_);
		if (k < 5) {
			const uint32_t before = t.b.num_commands;
			snprintf(what, sizeof what, "map: %s at start accepted", g_write_name[k]);
			check(what, "", (uint32_t)write_k(k, &t.b, 1, 1), 0);
			check(what, ": a command", t.b.num_commands, before + 1);
			check(what, ": says at start", APR_OWN(word_of(&t, k == 4 ? 1 : 2, 0)) & APR_OWN_AT_START, 1);
		}
		make_mapped(&t, 0);
		REFUSED(NAMED("on completion in a map with no memory"), &t, write_k(k, &t.b, 1, 0), EPERM_);
		REFUSED(NAMED("a bad argument in a map with no memory"), &t, write_k(k, &t.b, 0, 0), EINVAL_);
		if (k < 5)
			REFUSED(NAMED("at start in a map with no memory"), &t, write_k(k, &t.b, 1, 1), EPERM_);
#undef NAMED
	}
	/* the 64-bit at_start of the four address writes (the event's: stops) */
	for (int k = 0; k < 4; k++) {
		make_mapped(&t, 1);
		snprintf(what, sizeof what, "order: %s, at_start 2^32 counts as 1", g_write_name[k]);
		check(what, ": taken in a map", (uint32_t)write_k(k, &t.b, 1, 1ull << 32), 0);
		check(what, ": recorded so", APR_OWN(word_of(&t, 2, 0)) & APR_OWN_AT_START, APR_OWN_AT_START);
	}

	/* the calls a map does not concern: argument, buffer, memory */
	make(&t);
	const uint32_t word = 7;
	REFUSED("order: read, size 0 and a null buffer", &t,
		sceAmprAprCommandBufferReadFile(NULL, &t.gather, &t.scatter, 0, NULL, 0, 0), EINVAL_);
	REFUSED("order: read, a null buffer", &t, sceAmprAprCommandBufferReadFile(NULL, &t.gather, &t.scatter, 0, NULL, 1, 0), EINVAL_);
	REFUSED("order: wait on address, a null buffer", &t, sceAmprCommandBufferWaitOnAddress_04_00(NULL, SPOT, 0, 0, 0), EINVAL_);
	REFUSED("order: wait on counter, a null buffer", &t, sceAmprCommandBufferWaitOnCounter_04_00(NULL, 0, 0, 0, 0, 0, 0, 0),
		EINVAL_);
	REFUSED("order: reset of the read state, a null buffer", &t,
		sceAmprAprCommandBufferResetGatherScatterState(NULL, &t.gather, &t.scatter), EINVAL_);
	REFUSED("order: map end, a null buffer", &t, sceAmprAprCommandBufferMapEnd(NULL), EINVAL_);
	REFUSED("order: map begin, a null buffer", &t, sceAmprAprCommandBufferMapBegin(NULL, SPOT, 0x4000, 0, 3), EINVAL_);
	REFUSED("order: set marker, a null buffer", &t, sceAmprCommandBufferSetMarker(NULL, "a"), EINVAL_);
	REFUSED("order: push marker, a null buffer", &t, sceAmprCommandBufferPushMarkerWithColor(NULL, "a", 1), EINVAL_);
	REFUSED("order: pop marker, a null buffer", &t, sceAmprCommandBufferPopMarker(NULL), EINVAL_);
	REFUSED("order: construct marker 3, a null buffer", &t, sceAmprCommandBufferConstructMarker(NULL, 3, NULL, NULL), EINVAL_);
	sceAmprCommandBufferClearBuffer(&t.b);
	REFUSED("order: read, size 0 with no memory", &t,
		sceAmprAprCommandBufferReadFile(&t.b, &t.gather, &t.scatter, 0, NULL, 0, 0), EINVAL_);
	REFUSED("order: read with no memory", &t, sceAmprAprCommandBufferReadFile(&t.b, &t.gather, &t.scatter, 0, NULL, 1, 0), EPERM_);
	REFUSED("order: wait on address, compare 7 with no memory", &t, sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, 0, 7, 0),
		EINVAL_);
	REFUSED("order: wait on address with no memory", &t, sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, 0, 0, 0), EPERM_);
	REFUSED("order: wait on counter with no memory", &t, sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 0, 0, 0, 0, 0, 0, 0), EPERM_);
	REFUSED("order: a null text with no memory", &t, sceAmprCommandBufferSetMarker(&t.b, NULL), EINVAL_);
	REFUSED("order: marker with no memory", &t, sceAmprCommandBufferPushMarker(&t.b, "a"), EPERM_);
	REFUSED("order: construct marker 4 with no memory", &t, sceAmprCommandBufferConstructMarker(&t.b, 4, "a", &word), EINVAL_);
	REFUSED("order: map of nothing with no memory", &t, sceAmprAprCommandBufferMapBegin(&t.b, SPOT, 0, 0, 3), EINVAL_);
	REFUSED("order: map begin with no memory", &t, sceAmprAprCommandBufferMapBegin(&t.b, SPOT, 0x4000, 0, 3), EPERM_);
	REFUSED("order: reset of the read state with no memory", &t,
		sceAmprAprCommandBufferResetGatherScatterState(&t.b, &t.gather, &t.scatter), EPERM_);

	/* the Nops: buffer, memory, argument */
	REFUSED("order: Nop of 0 words with no memory", &t, sceAmprCommandBufferNop(&t.b, 0), EPERM_);
	REFUSED("order: Nop of 17 words with no memory", &t, sceAmprCommandBufferNop(&t.b, 17), EPERM_);
	REFUSED("order: NopWithData of 16 words with no memory", &t, sceAmprCommandBufferNopWithData(&t.b, 16, NULL), EPERM_);
	REFUSED("order: ConstructNop of 61 bytes with no memory", &t, sceAmprCommandBufferConstructNop(&t.b, 0, "", 61, NULL), EPERM_);
	REFUSED("order: ConstructNop, a null payload with no memory", &t, sceAmprCommandBufferConstructNop(&t.b, 0, NULL, 4, NULL),
		EPERM_);
	REFUSED("order: Nop of 0 words, a null buffer", &t, sceAmprCommandBufferNop(NULL, 0), EINVAL_);
	REFUSED("order: NopWithData, a null buffer", &t, sceAmprCommandBufferNopWithData(NULL, 1, &word), EINVAL_);
	REFUSED("order: ConstructNop, a null buffer", &t, sceAmprCommandBufferConstructNop(NULL, 0, &word, 4, NULL), EINVAL_);
}

/* ---- the ranges at their edges ---- */

static void ranges(void)
{
	struct bench t;
	make(&t);
#define READ(dst, size, off) sceAmprAprCommandBufferReadFile(&t.b, &t.gather, &t.scatter, 9, (void *)(uintptr_t)(dst), size, off)
#define GATHER(size, off) sceAmprAprCommandBufferReadFileGather(&t.b, &t.gather, &t.scatter, size, off)
#define SCATTER(dst, size) sceAmprAprCommandBufferReadFileScatter(&t.b, &t.gather, &t.scatter, (void *)(uintptr_t)(dst), size)
#define GSCATTER(dst, size, off) \
	sceAmprAprCommandBufferReadFileGatherScatter(&t.b, &t.gather, &t.scatter, (void *)(uintptr_t)(dst), size, off)
#define M_GATHER sceAmprMeasureCommandSizeReadFileGather
#define M_SCATTER(dst, size) sceAmprMeasureCommandSizeReadFileScatter((void *)(uintptr_t)(dst), size)
#define M_GSCATTER(dst, size, off) sceAmprMeasureCommandSizeReadFileGatherScatter((void *)(uintptr_t)(dst), size, off)
	const uint64_t big = 1ull << 32, far = 1ull << 40, end = APR_USER_LIMIT;
	TAKEN("range: read of 2^32 bytes", &t, 32, READ(0, big, 0), 32);
	REFUSED("range: read of 2^32 + 1 bytes", &t, READ(0, big + 1, 0), EINVAL_);
	REFUSED("range: read of 2^64 - 1 bytes", &t, READ(0x10000, ~0ull, 0), EINVAL_);
	TAKEN("range: read at 2^40 - 1", &t, 32, READ(0, 1, far - 1), 32);
	REFUSED("range: read at 2^40", &t, READ(0, 1, far), EINVAL_);
	TAKEN("range: read ending at the limit", &t, 32, READ(end - 16, 16, 0), 32);
	REFUSED("range: read ending past the limit", &t, READ(end - 16, 17, 0), EINVAL_);
	REFUSED("range: read starting at the limit", &t, READ(end, 1, 0), EINVAL_);
	REFUSED("range: read starting past the limit", &t, READ(end + 1, 1, 0), EINVAL_);

	TAKEN("range: gather of 2^32 bytes at 2^40 - 1", &t, M_GATHER(big, far - 1), GATHER(big, far - 1), 12);
	check("range: gather of 2^32 bytes at 2^40 - 1", ": its offset", (uint64_t)APR_OWN(word_of(&t, 3, 0)) << 32 | word_of(&t, 3, 2),
	      far - 1);
	check("range: gather of 2^32 bytes at 2^40 - 1", ": its size - 1", word_of(&t, 3, 1), 0xFFFFFFFFu);
	REFUSED("range: gather of 2^32 + 1 bytes", &t, GATHER(big + 1, 0), EINVAL_);
	REFUSED("range: gather of 0 bytes", &t, GATHER(0, 0), EINVAL_);
	REFUSED("range: gather at 2^40", &t, GATHER(1, far), EINVAL_);
	check("range: gather measures, out of range", "", M_GATHER(big + 1, 0) == NO_SIZE && M_GATHER(1, far) == NO_SIZE, 1);

	TAKEN("range: scatter ending at the limit", &t, M_SCATTER(end - 8, 8), SCATTER(end - 8, 8), 12);
	check("range: scatter ending at the limit", ": its destination",
	      (uint64_t)APR_OWN(word_of(&t, 3, 0)) << 32 | word_of(&t, 3, 1), end - 8);
	REFUSED("range: scatter ending past the limit", &t, SCATTER(end - 8, 9), EINVAL_);
	REFUSED("range: scatter of 0 bytes", &t, SCATTER(0, 0), EINVAL_);
	TAKEN("range: scatter of 2^32 bytes to null", &t, M_SCATTER(0, big), SCATTER(0, big), 12);
	REFUSED("range: scatter of 2^32 + 1 bytes", &t, SCATTER(0, big + 1), EINVAL_);
	check("range: scatter measures, out of range", "", M_SCATTER(end - 8, 9) == NO_SIZE && M_SCATTER(0, 0) == NO_SIZE &&
	      M_SCATTER(0, big + 1) == NO_SIZE, 1);

	TAKEN("range: gather-scatter at every upper edge", &t, M_GSCATTER(end - big, big, far - 1), GSCATTER(end - big, big, far - 1), 20);
	check("range: gather-scatter at every upper edge", ": its offset", (uint64_t)word_of(&t, 5, 4) << 32 | word_of(&t, 5, 3), far - 1);
	REFUSED("range: gather-scatter past the limit", &t, GSCATTER(end - big + 1, big, 0), EINVAL_);
	REFUSED("range: gather-scatter of 2^32 + 1 bytes", &t, GSCATTER(0, big + 1, 0), EINVAL_);
	REFUSED("range: gather-scatter at 2^40", &t, GSCATTER(0, 1, far), EINVAL_);
	check("range: gather-scatter measures, out of range", "", M_GSCATTER(end - big + 1, big, 0) == NO_SIZE &&
	      M_GSCATTER(0, big + 1, 0) == NO_SIZE && M_GSCATTER(0, 1, far) == NO_SIZE, 1);

	/* addresses: the five calls that take one, and their measures */
	static const uint64_t bad[] = { 0, SPOT + 1, SPOT + 4, APR_ADDRESS_MAX + 8, ~7ull };
	static const char *const bad_name[] = { "null", "off 8 by 1", "off 8 by 4", "the multiple of 8 past the bound", "2^64 - 8" };
	char what[160];
#define FIVE(a, where) \
	WRITE_OR_WAIT("WriteAddress", a, where, sceAmprMeasureCommandSizeWriteAddress_04_00(a, 1, 0), \
		      sceAmprCommandBufferWriteAddress_04_00(&t.b, a, 1, 0)); \
	WRITE_OR_WAIT("WriteAddressFromTimeCounter", a, where, sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(a, 0), \
		      sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(&t.b, a, 0)); \
	WRITE_OR_WAIT("WriteAddressFromCounter", a, where, sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(a, 3, 0), \
		      sceAmprCommandBufferWriteAddressFromCounter_04_00(&t.b, a, 3, 0)); \
	WRITE_OR_WAIT("WriteAddressFromCounterPair", a, where, sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(a, 2, 0), \
		      sceAmprCommandBufferWriteAddressFromCounterPair_04_00(&t.b, a, 2, 0)); \
	WRITE_OR_WAIT("WaitOnAddress", a, where, sceAmprMeasureCommandSizeWaitOnAddress_04_00(a, 0, 6, 1), \
		      sceAmprCommandBufferWaitOnAddress_04_00(&t.b, a, 0, 6, 1))
#define WRITE_OR_WAIT(name, a, where, measure, call) do { \
	snprintf(what, sizeof what, "range: %s, an address %s", name, where); \
	REFUSED(what, &t, call, EINVAL_); \
	check(what, ": measure", measure, NO_SIZE); \
} while (0)
	for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
		FIVE(bad[i], bad_name[i]);
	}
#undef WRITE_OR_WAIT
#define WRITE_OR_WAIT(name, a, where, measure, call) do { \
	snprintf(what, sizeof what, "range: %s, an address %s", name, where); \
	TAKEN(what, &t, measure, call, 8); \
	check(what, ": kept whole", apr_addr(word_of(&t, 2, 0), word_of(&t, 2, 1)), a); \
} while (0)
	FIVE(APR_ADDRESS_MAX, "at the bound");
	FIVE(8ull, "of 8");
#undef WRITE_OR_WAIT

	/* maps */
#define MAP(a, size, prot) sceAmprAprCommandBufferMapBegin(&t.b, a, size, 0, prot)
#define DIRECT(a, off, size, prot) sceAmprAprCommandBufferMapDirectBegin(&t.b, a, off, size, 0, prot)
#define M_MAP(a, size, prot) sceAmprMeasureCommandSizeMapBegin(a, size, 0, prot)
#define M_DIRECT(a, off, size, prot) sceAmprMeasureCommandSizeMapDirectBegin(a, off, size, 0, prot)
	static const struct { const char *name; uint64_t a, size; uint32_t prot; } no_map[] = {
		{ "map: address 0", 0, 0x4000, 3 },
		{ "map: size 0", SPOT, 0, 3 },
		{ "map: an address off 0x4000", SPOT + 0x2000, 0x4000, 3 },
		{ "map: a size off 0x4000", SPOT, 0x6000, 3 },
		{ "map: ending past the limit", APR_USER_LIMIT - 0x4000, 0x8000, 3 },
		{ "map: starting at the limit", APR_USER_LIMIT, 0x4000, 3 },
		{ "map: wrapping past 2^64", SPOT, 0ull - 0x4000, 3 },
		{ "map: protection 0x4", SPOT, 0x4000, 4 },
		{ "map: protection 0x3F7", SPOT, 0x4000, 0x3F7 },
		{ "map: protection 0x400", SPOT, 0x4000, 0x400 },
		{ "map: protection 0x80000000", SPOT, 0x4000, 0x80000000u },
	};
	make(&t);
	for (size_t i = 0; i < sizeof no_map / sizeof *no_map; i++) {
		const uint64_t a = no_map[i].a, size = no_map[i].size;
		const uint32_t prot = no_map[i].prot;
		REFUSED(no_map[i].name, &t, MAP(a, size, (int32_t)prot), EINVAL_);
		REFUSED(no_map[i].name, &t, DIRECT(a, 0, size, (int32_t)prot), EINVAL_);
		check(no_map[i].name, ": measures", M_MAP(a, size, prot) == NO_SIZE && M_DIRECT(a, 0, size, prot) == NO_SIZE, 1);
	}
	REFUSED("map: a direct offset off 0x4000", &t, DIRECT(SPOT, 0x2000, 0x4000, 3), EINVAL_);
	TAKEN("map: ending at the limit, protection 0x3F3", &t, M_MAP(APR_USER_LIMIT - 0x4000, 0x4000, 0x3F3),
	      MAP(APR_USER_LIMIT - 0x4000, 0x4000, 0x3F3), 12);
	check("map: ending at the limit, protection 0x3F3", ": its address",
	      ((uint64_t)(APR_OWN(word_of(&t, 3, 0)) & 3) << 32 | word_of(&t, 3, 1)) << 14, APR_USER_LIMIT - 0x4000);
	check("setup: map end", "", (uint32_t)sceAmprAprCommandBufferMapEnd(&t.b), 0);
	make(&t);
	TAKEN("map: all of user memory from 0x4000", &t, M_MAP(0x4000, APR_USER_LIMIT - 0x4000, 0),
	      MAP(0x4000, APR_USER_LIMIT - 0x4000, 0), 12);
	check("map: all of user memory from 0x4000", ": its size",
	      ((uint64_t)(APR_OWN(word_of(&t, 3, 0)) >> 2 & 3) << 32 | word_of(&t, 3, 2)) << 14, APR_USER_LIMIT - 0x4000);
	make(&t);
	const uint64_t last = (1ull << 63) - 0x4000;
	TAKEN("map: direct, the last offset below 2^63", &t, M_DIRECT(SPOT, last, 0x4000, 3), DIRECT(SPOT, last, 0x4000, 3), 16);
	check("map: direct, the last offset below 2^63", ": its offset",
	      ((uint64_t)(APR_OWN(word_of(&t, 4, 0)) >> 4) << 32 | word_of(&t, 4, 3)) << 14, last);
	check("map: direct, an offset of 2^63 measures 16", "", M_DIRECT(SPOT, 1ull << 63, 0x4000, 3), 16);

	/* the small arguments */
	make(&t);
	TAKEN("range: write counter 127, access 7, operation 4", &t, sceAmprMeasureCommandSizeWriteCounter_04_00(127, 7, 1, 4, 0),
	      sceAmprCommandBufferWriteCounter_04_00(&t.b, 127, 7, 1, 4, 0), 8);
	check("range: write counter 127, access 7, operation 4", ": its fields", APR_OWN(word_of(&t, 2, 0)),
	      127u << 1 | 7u << 8 | 4u << 11);
	REFUSED("range: write counter 128", &t, sceAmprCommandBufferWriteCounter_04_00(&t.b, 128, 0, 1, 0, 0), EINVAL_);
	REFUSED("range: write counter, access 8", &t, sceAmprCommandBufferWriteCounter_04_00(&t.b, 0, 8, 1, 0, 0), EINVAL_);
	REFUSED("range: write counter, operation 5", &t, sceAmprCommandBufferWriteCounter_04_00(&t.b, 0, 0, 1, 5, 0), EINVAL_);
	check("range: write counter measures, out of range", "",
	      sceAmprMeasureCommandSizeWriteCounter_04_00(128, 0, 1, 0, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWriteCounter_04_00(0, 8, 1, 0, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWriteCounter_04_00(0, 0, 1, 5, 0) == NO_SIZE, 1);
	TAKEN("range: wait on counter 255, access 7, compare 6, flush 1", &t,
	      sceAmprMeasureCommandSizeWaitOnCounter_04_00(255, 7, 1, 6, 0, 0, 1),
	      sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 255, 7, 1, 6, 0, 0, 1), 8);
	check("range: wait on counter 255, access 7, compare 6, flush 1", ": its fields", APR_OWN(word_of(&t, 2, 0)),
	      255u | 6u << 8 | 7u << 11);
	REFUSED("range: wait on counter, access 8", &t, sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 0, 8, 0, 0, 0, 0, 0), EINVAL_);
	REFUSED("range: wait on counter, compare 7", &t, sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 0, 0, 0, 7, 0, 0, 0), EINVAL_);
	REFUSED("range: wait on counter, mask op 2", &t, sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 0, 0, 0, 0, 2, 0, 0), EINVAL_);
	REFUSED("range: wait on counter, flush 2", &t, sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 0, 0, 0, 0, 0, 0, 2), EINVAL_);
	check("range: wait measures, out of range", "",
	      sceAmprMeasureCommandSizeWaitOnCounter_04_00(0, 8, 0, 0, 0, 0, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWaitOnCounter_04_00(0, 0, 0, 7, 0, 0, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWaitOnCounter_04_00(0, 0, 0, 0, 2, 0, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWaitOnCounter_04_00(0, 0, 0, 0, 0, 0, 2) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWaitOnAddress_04_00(SPOT, 0, 7, 0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeWaitOnAddress_04_00(SPOT, 0, 0, 2) == NO_SIZE, 1);
	REFUSED("range: wait on address, compare 7", &t, sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, 0, 7, 0), EINVAL_);
	REFUSED("range: wait on address, flush 2", &t, sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, 0, 0, 2), EINVAL_);
}

/* ---- whole records, field by field, every field wider than any narrower type would keep ---- */

static void records(void)
{
	struct bench t;
	make(&t);
	const uint64_t dst = 0x123456789ABCull, size = 0xFEDCBA98ull, offset = 0x87654321FEull;
	TAKEN("record: read", &t, 32, sceAmprAprCommandBufferReadFile(&t.b, &t.gather, &t.scatter, 0x89ABCDEFu,
	      (void *)(uintptr_t)dst, size, offset), 32);
	struct apr_read_file rd;
	memcpy(&rd, t.mem + t.b.offset - sizeof rd, sizeof rd);
	check("record: read", ": the head", rd.head, APR_HEAD_W(APR_OP_READ_FILE, 8, 0));
	check("record: read", ": the file id", rd.file_id, 0x89ABCDEFu);
	check("record: read", ": the destination", rd.dst, dst);
	check("record: read", ": the size", rd.size, size);
	check("record: read", ": the offset", rd.offset, offset);

	static const int32_t ident[] = { 0x12345678, -0x12345678 };
	const uint64_t queue = 0x123456789ABCDEF0ull, data = 0xFEDCBA9876543210ull;
	for (int i = 0; i < 2; i++) {
		TAKEN("record: event", &t, 24, sceAmprCommandBufferWriteKernelEventQueue_04_00(&t.b, queue, ident[i], data, 0), 24);
		struct apr_write_equeue ev;
		memcpy(&ev, t.mem + t.b.offset - sizeof ev, sizeof ev);
		check("record: event", ": the head", ev.head, APR_HEAD_W(APR_OP_WRITE_KERNEL_EVENT_QUEUE, 6, 0));
		check("record: event", ": the ident", (uint32_t)ev.ident, (uint32_t)ident[i]);
		check("record: event", ": the queue", ev.equeue, queue);
		check("record: event", ": the data", ev.data, data);
	}

	const uint64_t at = 0x812345678000ull, length = 0x512340004000ull, from = 0x6FEDCBA987654000ull;
	for (int direct = 0; direct < 2; direct++) {
		const char *const what = direct ? "record: map direct" : "record: map";
		const uint32_t n = direct ? 4 : 3;
		make(&t);
		TAKEN(what, &t, direct ? M_DIRECT(at, from, length, 3) : M_MAP(at, length, 3),
		      direct ? DIRECT(at, from, length, 3) : MAP(at, length, 3), n * 4);
		const uint32_t head = word_of(&t, n, 0), own = APR_OWN(head);
		check(what, ": the record's number and words", APR_OP(head) == (direct ? APR_OP_MAP_DIRECT_BEGIN : APR_OP_MAP_BEGIN) &&
		      APR_WORDS(head) == n, 1);
		check(what, ": the address", ((uint64_t)(own & 3) << 32 | word_of(&t, n, 1)) << 14, at);
		check(what, ": the size", ((uint64_t)(own >> 2 & 3) << 32 | word_of(&t, n, 2)) << 14, length);
		check(what, ": the offset", direct ? ((uint64_t)(own >> 4) << 32 | word_of(&t, n, 3)) << 14 : own >> 4, direct ? from : 0);
	}

	/* the numbers (section 5): distinct, 1 to 63; 0 is left out so that zeroed memory is no record */
	static const uint8_t number[] = {
		APR_OP_NOP, APR_OP_READ_FILE, APR_OP_READ_FILE_GATHER, APR_OP_READ_FILE_SCATTER, APR_OP_READ_FILE_GATHER_SCATTER,
		APR_OP_RESET_GATHER_SCATTER_STATE, APR_OP_WRITE_ADDRESS, APR_OP_WRITE_ADDRESS_FROM_TIME_COUNTER,
		APR_OP_WRITE_ADDRESS_FROM_COUNTER, APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR, APR_OP_WRITE_COUNTER,
		APR_OP_WRITE_KERNEL_EVENT_QUEUE, APR_OP_WAIT_ON_ADDRESS, APR_OP_WAIT_ON_COUNTER, APR_OP_SET_MARKER,
		APR_OP_PUSH_MARKER, APR_OP_POP_MARKER, APR_OP_MAP_BEGIN, APR_OP_MAP_DIRECT_BEGIN, APR_OP_MAP_END,
	};
	uint64_t seen = 1;
	int distinct = 1;
	for (size_t i = 0; i < sizeof number; i++) {
		distinct &= number[i] < 64 && !(seen >> (number[i] & 63) & 1);
		seen |= 1ull << (number[i] & 63);
	}
	check("record: twenty numbers, distinct, 1 to 63", "", distinct && sizeof number == 20, 1);
	make(&t);
	const uint32_t word = 7;
	check("record: Nop's number", "", sceAmprCommandBufferNop(&t.b, 1) == 0 && APR_OP(word_of(&t, 1, 0)) == APR_OP_NOP, 1);
	check("record: NopWithData's number", "", sceAmprCommandBufferNopWithData(&t.b, 1, &word) == 0 &&
	      APR_OP(word_of(&t, 2, 0)) == APR_OP_NOP, 1);
	check("record: ConstructNop's number", "", sceAmprCommandBufferConstructNop(&t.b, 0, &word, 4, NULL) == 0 &&
	      APR_OP(word_of(&t, 2, 0)) == APR_OP_NOP, 1);
}

/* ---- every size step, the measure and the record together ---- */

static void sizes(void)
{
	struct bench t;
	char what[160];
	make(&t);
	static const struct { uint64_t value; uint32_t bytes; } addr[] = {
		{ 0, 8 }, { 3, 8 }, { 4, 12 }, { (1ull << 34) - 1, 12 }, { 1ull << 34, 16 }, { ~0ull, 16 } };
	for (size_t i = 0; i < sizeof addr / sizeof *addr; i++) {
		const uint64_t v = addr[i].value;
		snprintf(what, sizeof what, "size: write address, value %#llx", (unsigned long long)v);
		TAKEN(what, &t, sceAmprMeasureCommandSizeWriteAddress_04_00(SPOT, v, 0),
		      sceAmprCommandBufferWriteAddress_04_00(&t.b, SPOT, v, 0), addr[i].bytes);
		check(what, ": the measure at start", sceAmprMeasureCommandSizeWriteAddress_04_00(SPOT, v, 1), addr[i].bytes);
	}
	TAKEN("size: write address from the time counter", &t, sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(SPOT, 0),
	      sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(&t.b, SPOT, 0), 8);
	static const struct { uint8_t counter; uint32_t bytes; } from[] = { { 0, 8 }, { 3, 8 }, { 4, 12 }, { 127, 12 } },
								 pair[] = { { 0, 8 }, { 2, 8 }, { 4, 12 }, { 126, 12 } };
	for (int i = 0; i < 4; i++) {
		snprintf(what, sizeof what, "size: write address from counter %u", from[i].counter);
		TAKEN(what, &t, sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(SPOT, from[i].counter, 0),
		      sceAmprCommandBufferWriteAddressFromCounter_04_00(&t.b, SPOT, from[i].counter, 0), from[i].bytes);
		check(what, ": the counter kept", from[i].bytes == 8 ? APR_OWN(word_of(&t, 2, 0)) >> 1 & 3 : word_of(&t, 3, 2),
		      from[i].counter);
		snprintf(what, sizeof what, "size: write address from pair %u", pair[i].counter);
		TAKEN(what, &t, sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(SPOT, pair[i].counter, 0),
		      sceAmprCommandBufferWriteAddressFromCounterPair_04_00(&t.b, SPOT, pair[i].counter, 0), pair[i].bytes);
	}
	check("size: from counter 128 and pair 254 measure 12", "",
	      sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(SPOT, 128, 0) == 12 &&
	      sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(SPOT, 255, 0) == 12 &&
	      sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(SPOT, 128, 0) == 12 &&
	      sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(SPOT, 254, 0) == 12, 1);
	REFUSED("size: from counter 128 not recorded", &t, sceAmprCommandBufferWriteAddressFromCounter_04_00(&t.b, SPOT, 128, 0), EINVAL_);
	REFUSED("size: from pair 128 not recorded", &t, sceAmprCommandBufferWriteAddressFromCounterPair_04_00(&t.b, SPOT, 128, 0), EINVAL_);
	REFUSED("size: from pair 1 not recorded", &t, sceAmprCommandBufferWriteAddressFromCounterPair_04_00(&t.b, SPOT, 1, 0), EINVAL_);
	check("size: from pair 1 not measured", "", sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(SPOT, 1, 0), NO_SIZE);

	static const struct { const char *name; uint64_t value, kept; uint8_t access, operation; uint32_t bytes; } counter[] = {
		{ "size: write counter, 0xFFF stored in 32 bits", 0xFFF, 0xFFF, 1, 0, 4 },
		{ "size: write counter, 0x1000 stored in 32 bits", 0x1000, 0x1000, 1, 0, 8 },
		{ "size: write counter, 0xFFF added in 32 bits", 0xFFF, 0xFFF, 1, 4, 8 },
		{ "size: write counter, 0 stored in 64 bits", 0, 0, 0, 0, 8 },
		{ "size: write counter, 2^32 - 1 stored in 64 bits", 0xFFFFFFFFull, 0xFFFFFFFFull, 0, 0, 8 },
		{ "size: write counter, 2^32 stored in 64 bits", 1ull << 32, 1ull << 32, 0, 0, 12 },
		{ "size: write counter, cut to 32 bits: 2^32 + 5", (1ull << 32) + 5, 5, 1, 0, 4 },
		{ "size: write counter, cut to 16 bits: 2^40 + 0x12345", (1ull << 40) + 0x12345, 0x2345, 2, 0, 8 },
		{ "size: write counter, cut to 16 bits, the high half", 0x54321, 0x4321, 3, 1, 8 },
		{ "size: write counter, cut to 8 bits: 0x1FF", 0x1FF, 0xFF, 4, 4, 8 },
		{ "size: write counter, cut to 8 bits, the top byte", ~0ull, 0xFF, 7, 0, 8 },
	};
	for (size_t i = 0; i < sizeof counter / sizeof *counter; i++) {
		const uint64_t v = counter[i].value;
		const uint8_t access = counter[i].access, op = counter[i].operation;
		const uint32_t n = counter[i].bytes / 4;
		TAKEN(counter[i].name, &t, sceAmprMeasureCommandSizeWriteCounter_04_00(6, access, v, op, 0),
		      sceAmprCommandBufferWriteCounter_04_00(&t.b, 6, access, v, op, 0), n * 4);
		check(counter[i].name, ": the value kept", n == 1 ? APR_OWN(word_of(&t, 1, 0)) >> 8
						    : word_of(&t, n, 1) | (n == 3 ? (uint64_t)word_of(&t, 3, 2) << 32 : 0),
		      counter[i].kept);
	}

	static const struct { uint64_t ref; uint32_t bytes; } wait[] = {
		{ 0, 8 }, { 1, 12 }, { 0xFFFFFFFFull, 12 }, { 1ull << 32, 16 }, { ~0ull, 16 } };
	for (size_t i = 0; i < sizeof wait / sizeof *wait; i++) {
		snprintf(what, sizeof what, "size: wait on address, reference %#llx", (unsigned long long)wait[i].ref);
		TAKEN(what, &t, sceAmprMeasureCommandSizeWaitOnAddress_04_00(SPOT, wait[i].ref, 1, 0),
		      sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, wait[i].ref, 1, 0), wait[i].bytes);
		const uint32_t n = wait[i].bytes / 4;
		check(what, ": the reference kept", (n > 2 ? word_of(&t, n, 2) : 0) | (n > 3 ? (uint64_t)word_of(&t, n, 3) << 32 : 0),
		      wait[i].ref);
	}
	static const struct { const char *name; uint64_t ref, mask; uint8_t access, masked; uint32_t bytes; } cwait[] = {
		{ "size: wait on counter, 32 bits, 0xFF", 0xFF, 0, 1, 0, 4 },
		{ "size: wait on counter, 32 bits, 0x100", 0x100, 0, 1, 0, 8 },
		{ "size: wait on counter, 16 bits, 0xFF", 0xFF, 0, 2, 0, 8 },
		{ "size: wait on counter, 64 bits, 2^32 - 1", 0xFFFFFFFFull, 0, 0, 0, 8 },
		{ "size: wait on counter, 64 bits, 2^32", 1ull << 32, 0, 0, 0, 12 },
		{ "size: wait on counter, no mask op: the mask ignored", 1, ~0ull, 1, 0, 4 },
		{ "size: wait on counter, masked, both 0xFFFF", 0xFFFF, 0xFFFF, 1, 1, 8 },
		{ "size: wait on counter, masked, reference 0x10000", 0x10000, 1, 1, 1, 12 },
		{ "size: wait on counter, masked, mask 0x10000", 1, 0x10000, 1, 1, 12 },
		{ "size: wait on counter, masked, both 2^32 - 1", 0xFFFFFFFFull, 0xFFFFFFFFull, 0, 1, 12 },
		{ "size: wait on counter, masked, reference 2^32", 1ull << 32, 1, 0, 1, 20 },
		{ "size: wait on counter, masked, mask 2^32", 1, 1ull << 32, 0, 1, 20 },
	};
	for (size_t i = 0; i < sizeof cwait / sizeof *cwait; i++) {
		const uint64_t ref = cwait[i].ref, mask = cwait[i].mask;
		const uint8_t access = cwait[i].access, masked = cwait[i].masked;
		TAKEN(cwait[i].name, &t, sceAmprMeasureCommandSizeWaitOnCounter_04_00(9, access, ref, 2, masked, mask, 0),
		      sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 9, access, ref, 2, masked, mask, 0), cwait[i].bytes);
		if (cwait[i].bytes == 20)
			check(cwait[i].name, ": reference and mask kept",
			      ((uint64_t)word_of(&t, 5, 2) << 32 | word_of(&t, 5, 1)) == ref &&
			      ((uint64_t)word_of(&t, 5, 4) << 32 | word_of(&t, 5, 3)) == mask, 1);
		else if (masked)
			check(cwait[i].name, ": reference and mask kept", cwait[i].bytes == 8
			      ? word_of(&t, 2, 1) == (ref | mask << 16) : word_of(&t, 3, 1) == ref && word_of(&t, 3, 2) == mask, 1);
		else
			check(cwait[i].name, ": the reference kept", cwait[i].bytes == 4 ? APR_OWN(word_of(&t, 1, 0)) >> 11
			      : word_of(&t, cwait[i].bytes / 4, 1) | (cwait[i].bytes == 12 ? (uint64_t)word_of(&t, 3, 2) << 32 : 0), ref);
		const uint32_t own = APR_OWN(word_of(&t, cwait[i].bytes / 4, 0));
		check(cwait[i].name, ": the counter and the compare kept", own & 0x7FF, 9 | 2u << 8);
	}

	check("setup: a read", "", (uint32_t)READ(0x10000, 4, 0), 0);
	TAKEN("size: gather at 0x3FFFF", &t, M_GATHER(4, 0x3FFFF), GATHER(4, 0x3FFFF), 8);
	check("size: gather at 0x3FFFF", ": its offset", APR_OWN(word_of(&t, 2, 0)), 0x3FFFF);
	TAKEN("size: gather at 0x40000", &t, M_GATHER(4, 0x40000), GATHER(4, 0x40000), 12);
	TAKEN("size: gather-scatter at 2^32 - 1", &t, M_GSCATTER(0x10000, 4, 0xFFFFFFFFull), GSCATTER(0x10000, 4, 0xFFFFFFFFull), 16);
	TAKEN("size: gather-scatter at 2^32", &t, M_GSCATTER(0x10000, 4, 1ull << 32), GSCATTER(0x10000, 4, 1ull << 32), 20);
	TAKEN("size: reset of the read state", &t, sceAmprMeasureCommandSizeResetGatherScatterState(),
	      sceAmprAprCommandBufferResetGatherScatterState(&t.b, &t.gather, &t.scatter), 4);
	TAKEN("size: pop marker", &t, sceAmprMeasureCommandSizePopMarker(), sceAmprCommandBufferPopMarker(&t.b), 4);

	/* the Nops: NopWithData measures the head too, and records one word more than it is given (A5) */
	uint32_t data[16];
	for (uint32_t i = 0; i < 16; i++)
		data[i] = 0x1000 + i;
	static const uint32_t words[] = { 1, 2, 16 };
	for (int i = 0; i < 3; i++) {
		const uint32_t n = words[i];
		uint32_t held = 0;
		snprintf(what, sizeof what, "size: Nop of %u words", n);
		sceAmprCommandBufferReset(&t.b);
		memset(t.mem, 0x3C, sizeof t.mem);
		TAKEN(what, &t, sceAmprMeasureCommandSizeNop(n), sceAmprCommandBufferNop(&t.b, n), n * 4);
		for (uint32_t k = 1; k < n; k++)
			held += word_of(&t, n, k) == 0x3C3C3C3Cu;
		check(what, ": the words after the head keep the memory's", held, n - 1);
		snprintf(what, sizeof what, "size: NopWithData, %u words with the head", n);
		TAKEN(what, &t, sceAmprMeasureCommandSizeNopWithData(n), sceAmprCommandBufferNopWithData(&t.b, n - 1, data), n * 4);
		check(what, ": the data", n > 1 && memcmp(t.mem + t.b.offset - (n - 1) * 4, data, (n - 1) * 4), 0);
		snprintf(what, sizeof what, "size: NopWithData, null data, %u words with the head", n);
		TAKEN(what, &t, sceAmprMeasureCommandSizeNopWithData(n), sceAmprCommandBufferNopWithData(&t.b, n - 1, NULL), n * 4);
		check(what, ": the last word", word_of(&t, n, n - 1), n > 1 ? 0x3C3C3C3Cu : APR_HEAD_W(APR_OP_NOP, 1, 0));
	}
	check("size: Nop measures of 0 and 17", "", sceAmprMeasureCommandSizeNop(0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeNop(17) == NO_SIZE && sceAmprMeasureCommandSizeNopWithData(0) == NO_SIZE &&
	      sceAmprMeasureCommandSizeNopWithData(17) == NO_SIZE, 1);
	REFUSED("size: Nop of 0 words", &t, sceAmprCommandBufferNop(&t.b, 0), EINVAL_);
	REFUSED("size: Nop of 17 words", &t, sceAmprCommandBufferNop(&t.b, 17), EINVAL_);
	REFUSED("size: NopWithData of 16 words", &t, sceAmprCommandBufferNopWithData(&t.b, 16, data), EINVAL_);
	REFUSED("size: ConstructNop of 61 bytes", &t, sceAmprCommandBufferConstructNop(&t.b, 0, data, 61, NULL), EINVAL_);
	REFUSED("size: ConstructNop of 57 bytes and a word", &t, sceAmprCommandBufferConstructNop(&t.b, 0, data, 57, data), EINVAL_);
	TAKEN("size: ConstructNop of nothing", &t, 4, sceAmprCommandBufferConstructNop(&t.b, 0x7FF5, NULL, 0, NULL), 4);
	check("size: ConstructNop of nothing", ": the type's low 4 bits", APR_OWN(word_of(&t, 1, 0)), 5);
	TAKEN("size: ConstructNop of 56 bytes and a word", &t, 64, sceAmprCommandBufferConstructNop(&t.b, -1, data, 56, &data[15]), 64);
	check("size: ConstructNop of 56 bytes and a word", ": word, then payload", word_of(&t, 16, 1) == data[15] &&
	      !memcmp(t.mem + t.b.offset - 56, data, 56) && APR_OWN(word_of(&t, 16, 0)) == 15, 1);
	TAKEN("size: ConstructNop of 1 byte", &t, 8, sceAmprCommandBufferConstructNop(&t.b, 0, "\xEE", 1, NULL), 8);
	check("size: ConstructNop of 1 byte", ": zeros after it", word_of(&t, 2, 1), 0xEE);
}

/* ---- the markers ---- */

/* the text at an address that cannot be read: the answers when there is no buffer */
static void unread_case(void *arg)
{
	const char *const nowhere = (const char *)(uintptr_t)16;
	const uint32_t color = 1;
	(void)arg;
	const int answer[] = { sceAmprCommandBufferSetMarker(NULL, nowhere), sceAmprCommandBufferPushMarker(NULL, nowhere),
			       sceAmprCommandBufferSetMarkerWithColor(NULL, nowhere, &color),
			       sceAmprCommandBufferPushMarkerWithColor(NULL, nowhere, color),
			       sceAmprCommandBufferConstructMarker(NULL, 1, nowhere, NULL),
			       sceAmprCommandBufferConstructMarker(NULL, 6, nowhere, &color) };
	int refused = 0;
	for (size_t i = 0; i < sizeof answer / sizeof *answer; i++)
		refused += answer[i] == EINVAL_;
	printf("[child] %d refused\n", refused);
}

/* first of all in main: a call is traced only its first times, and the trace must not read the text either */
static void unread_text(void)
{
	char out[4096];
	check("marker: a null buffer, the text not read", "", (uint32_t)in_child(unread_case, NULL, out, sizeof out), 0);
	check("marker: a null buffer, the text not read", ": traced", strstr(out, "[call] sceAmprCommandBufferPushMarkerWithColor") != NULL, 1);
	check("marker: a null buffer, the text not read", ": all six refused", strstr(out, "[child] 6 refused") != NULL, 1);
}

/* the text of the `n` bytes of records that end at the offset, checked record by record */
static void marker_text(const char *what, const struct bench *t, uint32_t n, uint32_t op, const char *text, const uint32_t *color)
{
	const uint8_t *at = t->mem + t->b.offset - n, *end = t->mem + t->b.offset;
	char got[512] = "";
	size_t len = 0;
	int first = 1, form = 1;
	while (at < end) {
		uint32_t w[16] = { 0 };
		memcpy(w, at, 4);
		const uint32_t words = APR_WORDS(w[0]), own = APR_OWN(w[0]), lead = first && color ? 2 : 1;
		if (words < 2 || words > 16 || at + words * 4 > end) {
			form = 0;
			break;
		}
		memcpy(w, at, words * 4);
		form &= APR_OP(w[0]) == op && own == ((first ? 0u : 2u) | (first && color ? 1u : 0u));
		if (first && color)
			check(what, ": the colour in the first record", w[1], *color);
		memcpy(got + len, &w[lead], (words - lead) * 4);
		len += (words - lead) * 4;
		at += words * 4;
		first = 0;
	}
	check(what, ": every record's head", form, 1);
	size_t zeros = 0;
	for (size_t k = strlen(text); k < len; k++)
		zeros += got[k] == 0;
	check(what, ": the text from its records", !strncmp(got, text, len) && zeros == len - strlen(text) && zeros > 0, 1);
}

#if !defined AMPR_MUTATION && !defined APR_PATH_MUTATION
#define CHUNK (64ull << 20)
/* the longest text a marker takes: 2^30 - 1 words of records, the most whose bytes fit 32 bits (60 bytes
 * of text in every 64). 4 GiB of one 64 MiB piece mapped again and again; the mutants leave it out */
static void marker_limit(void)
{
	const uint64_t longest = 4026531835ull, room = (longest / CHUNK + 1) * CHUNK;
	const int fd = memfd_create("ariel-ampr", 0);
	char *const text = mmap(NULL, room, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	int ok = fd >= 0 && text != MAP_FAILED && !ftruncate(fd, CHUNK);
	/* the first piece fills the file, the last one is private: it takes the terminator */
	for (uint64_t at = 0; ok && at < room; at += CHUNK) {
		const int last = at + CHUNK == room;
		ok = mmap(text + at, CHUNK, PROT_READ | PROT_WRITE, (last ? MAP_PRIVATE : MAP_SHARED) | MAP_FIXED, fd, 0) != MAP_FAILED;
		if (ok && !at)
			memset(text, 'a', CHUNK);
	}
	check("setup: a text of 4 GiB", "", ok, 1);
	if (ok) {
		struct bench t;
		make(&t);
		text[longest + 1] = 0;
		const uint64_t over = sceAmprMeasureCommandSizeSetMarker(text);
		check("marker: a text one byte over the limit: measure", "", over, NO_SIZE);
		if (over == NO_SIZE)
			REFUSED("marker: a text one byte over the limit", &t, sceAmprCommandBufferSetMarker(&t.b, text), EINVAL_);
		text[longest] = 0;
		check("marker: the longest text: measure", "", sceAmprMeasureCommandSizeSetMarker(text), 0xFFFFFFFCull);
	}
	if (text != MAP_FAILED)
		munmap(text, room);
	if (fd >= 0)
		close(fd);
}
#else
static void marker_limit(void) {}
#endif

static void markers(void)
{
	static const struct { uint32_t len, plain, plain_n, colored, colored_n; } step[] = {
		{ 0, 8, 1, 12, 1 },         { 3, 8, 1, 12, 1 },         { 4, 12, 1, 16, 1 },
		{ 55, 60, 1, 64, 1 },       { 56, 64, 1, 64 + 8, 2 },   { 59, 64, 1, 64 + 8, 2 },
		{ 60, 64 + 8, 2, 64 + 12, 2 }, { 115, 64 + 60, 2, 64 + 64, 2 }, { 116, 64 + 64, 2, 128 + 8, 3 },
		{ 119, 64 + 64, 2, 128 + 8, 3 }, { 120, 128 + 8, 3, 128 + 12, 3 },
	};
	struct bench t;
	const uint32_t color = 0x89ABCDEFu;
	char text[200], what[160];
	for (size_t i = 0; i < sizeof step / sizeof *step; i++) {
		const uint32_t len = step[i].len, p = step[i].plain, pn = step[i].plain_n, c = step[i].colored, cn = step[i].colored_n;
		for (uint32_t k = 0; k < len; k++)
			text[k] = (char)('!' + k % 90);
		text[len] = 0;
#define MARKER(name, measure, call, bytes, records, op, col) do { \
	make(&t); \
	snprintf(what, sizeof what, "marker: %s of %u bytes, %u record(s)", name, len, records); \
	TAKEN_N(what, &t, measure, call, bytes, records); \
	marker_text(what, &t, bytes, op, text, col); \
} while (0)
		MARKER("set", sceAmprMeasureCommandSizeSetMarker(text), sceAmprCommandBufferSetMarker(&t.b, text), p, pn,
		       APR_OP_SET_MARKER, NULL);
		MARKER("push", sceAmprMeasureCommandSizePushMarker(text), sceAmprCommandBufferPushMarker(&t.b, text), p, pn,
		       APR_OP_PUSH_MARKER, NULL);
		MARKER("coloured set", sceAmprMeasureCommandSizeSetMarkerWithColor(text, color),
		       sceAmprCommandBufferSetMarkerWithColor(&t.b, text, &color), c, cn, APR_OP_SET_MARKER, &color);
		MARKER("coloured push", sceAmprMeasureCommandSizePushMarkerWithColor(text, color),
		       sceAmprCommandBufferPushMarkerWithColor(&t.b, text, color), c, cn, APR_OP_PUSH_MARKER, &color);
		MARKER("construct 1, its colour ignored,", p, sceAmprCommandBufferConstructMarker(&t.b, 1, text, &color), p, pn,
		       APR_OP_SET_MARKER, NULL);
		MARKER("construct 2", p, sceAmprCommandBufferConstructMarker(&t.b, 2, text, NULL), p, pn, APR_OP_PUSH_MARKER, NULL);
		MARKER("construct 5", c, sceAmprCommandBufferConstructMarker(&t.b, 5, text, &color), c, cn, APR_OP_SET_MARKER, &color);
		MARKER("construct 6", c, sceAmprCommandBufferConstructMarker(&t.b, 6, text, &color), c, cn, APR_OP_PUSH_MARKER, &color);
	}
	make(&t);
	TAKEN("marker: construct 3", &t, 4, sceAmprCommandBufferConstructMarker(&t.b, 3, "ignored", &color), 4);
	check("marker: construct 3", ": pops", APR_OP(word_of(&t, 1, 0)), APR_OP_POP_MARKER);
	static const uint32_t no_type[] = { 0, 4, 7, 0x80000001u };
	for (int i = 0; i < 4; i++) {
		snprintf(what, sizeof what, "marker: construct type %#x", no_type[i]);
		REFUSED(what, &t, sceAmprCommandBufferConstructMarker(&t.b, no_type[i], "a", &color), EINVAL_);
	}
	REFUSED("marker: construct 5 without a colour", &t, sceAmprCommandBufferConstructMarker(&t.b, 5, "a", NULL), EINVAL_);
	REFUSED("marker: construct 6 without a colour", &t, sceAmprCommandBufferConstructMarker(&t.b, 6, "a", NULL), EINVAL_);
	REFUSED("marker: construct 1 without a text", &t, sceAmprCommandBufferConstructMarker(&t.b, 1, NULL, &color), EINVAL_);
	REFUSED("marker: set without a text", &t, sceAmprCommandBufferSetMarker(&t.b, NULL), EINVAL_);
	REFUSED("marker: push without a text", &t, sceAmprCommandBufferPushMarker(&t.b, NULL), EINVAL_);
	REFUSED("marker: coloured set without a text", &t, sceAmprCommandBufferSetMarkerWithColor(&t.b, NULL, &color), EINVAL_);
	REFUSED("marker: coloured set without a colour", &t, sceAmprCommandBufferSetMarkerWithColor(&t.b, "a", NULL), EINVAL_);
	REFUSED("marker: coloured push without a text", &t, sceAmprCommandBufferPushMarkerWithColor(&t.b, NULL, color), EINVAL_);
	check("marker: measures without a text", "", sceAmprMeasureCommandSizeSetMarker(NULL) == NO_SIZE &&
	      sceAmprMeasureCommandSizePushMarker(NULL) == NO_SIZE && sceAmprMeasureCommandSizeSetMarkerWithColor(NULL, 1) == NO_SIZE &&
	      sceAmprMeasureCommandSizePushMarkerWithColor(NULL, 1) == NO_SIZE, 1);
}

/* ---- what a buffer remembers: a read to go on from, an open map ---- */

static void memory(void)
{
	struct bench t;
	make(&t);
	REFUSED("reads: gather before any read", &t, GATHER(4, 0), EINVAL_);
	REFUSED("reads: scatter before any read", &t, SCATTER(0x10000, 4), EINVAL_);
	REFUSED("reads: gather-scatter before any read", &t, GSCATTER(0x10000, 4, 0), EINVAL_);
	check("reads: a refused read", "", (uint32_t)READ(0, 0, 0), (uint32_t)EINVAL_);
	REFUSED("reads: gather after a refused read", &t, GATHER(4, 0), EINVAL_);
	TAKEN("reads: read", &t, 32, READ(0x10000, 4, 0), 32);
	TAKEN("reads: gather after a read", &t, M_GATHER(4, 0), GATHER(4, 0), 8);
	sceAmprCommandBufferReset(&t.b);
	TAKEN("reads: scatter after the buffer's Reset", &t, M_SCATTER(0x10000, 4), SCATTER(0x10000, 4), 12);
	uint8_t *const mem = sceAmprCommandBufferClearBuffer(&t.b);
	REFUSED("reads: gather with no memory", &t, GATHER(4, 0), EPERM_);
	REFUSED("reads: the reset with no memory", &t, sceAmprAprCommandBufferResetGatherScatterState(&t.b, &t.gather, &t.scatter),
		EPERM_);
	sceAmprCommandBufferSetBuffer(&t.b, mem, sizeof t.mem);
	TAKEN("reads: gather-scatter after a refused reset", &t, M_GSCATTER(0x10000, 4, 0), GSCATTER(0x10000, 4, 0), 16);
	check("reads: the reset", "", (uint32_t)sceAmprAprCommandBufferResetGatherScatterState(&t.b, &t.gather, &t.scatter), 0);
	REFUSED("reads: gather after the reset", &t, GATHER(4, 0), EINVAL_);
	REFUSED("reads: scatter after the reset", &t, SCATTER(0x10000, 4), EINVAL_);
	REFUSED("reads: gather-scatter after the reset", &t, GSCATTER(0x10000, 4, 0), EINVAL_);

	make(&t);
	REFUSED("map: end with none open", &t, sceAmprAprCommandBufferMapEnd(&t.b), EPERM_);
	TAKEN("map: begin", &t, M_MAP(SPOT, 0x4000, 3), MAP(SPOT, 0x4000, 3), 12);
	REFUSED("map: a second begin", &t, MAP(SPOT, 0x4000, 3), EPERM_);
	REFUSED("map: a second begin, direct", &t, DIRECT(SPOT, 0, 0x4000, 3), EPERM_);
	REFUSED("map: a second begin with a bad argument", &t, MAP(0, 0x4000, 3), EINVAL_);
	REFUSED("map: a second begin, direct, an offset of 2^63", &t, DIRECT(SPOT, 1ull << 63, 0x4000, 3), EPERM_);
	const uint32_t before = t.b.num_commands;
	check("map: what an open map takes", "", READ(0x10000, 4, 0) == 0 && GATHER(4, 0) == 0 &&
	      sceAmprCommandBufferWaitOnAddress_04_00(&t.b, SPOT, 0, 0, 0) == 0 &&
	      sceAmprCommandBufferWaitOnCounter_04_00(&t.b, 1, 1, 0, 0, 0, 0, 0) == 0 && sceAmprCommandBufferNop(&t.b, 1) == 0 &&
	      sceAmprCommandBufferPushMarker(&t.b, "a") == 0 && sceAmprCommandBufferPopMarker(&t.b) == 0 &&
	      t.b.num_commands == before + 7, 1);
	TAKEN("map: end", &t, sceAmprMeasureCommandSizeMapEnd(), sceAmprAprCommandBufferMapEnd(&t.b), 4);
	REFUSED("map: a second end", &t, sceAmprAprCommandBufferMapEnd(&t.b), EPERM_);
	TAKEN("map: a write on completion after the end", &t, 8, write_k(0, &t.b, 1, 0), 8);
	TAKEN("map: begin again, direct", &t, M_DIRECT(SPOT, 0x8000, 0x4000, 3), DIRECT(SPOT, 0x8000, 0x4000, 3), 16);
	sceAmprCommandBufferReset(&t.b);
	REFUSED("map: still open after the buffer's Reset", &t, write_k(0, &t.b, 1, 0), EPERM_);
	sceAmprCommandBufferClearBuffer(&t.b);
	REFUSED("map: end with no memory", &t, sceAmprAprCommandBufferMapEnd(&t.b), EPERM_);
	sceAmprCommandBufferSetBuffer(&t.b, t.mem, sizeof t.mem);
	TAKEN("map: end after a refused end", &t, 4, sceAmprAprCommandBufferMapEnd(&t.b), 4);
}

/* ---- the stops by name ---- */

static void stop_case(void *arg)
{
	const char *const which = arg;
	struct bench t;
	const uint32_t word = 1;
	int r = 0;
	if (!strcmp(which, "event at start in a map")) {
		make_mapped(&t, 1);
		sceAmprCommandBufferWriteKernelEventQueue_04_00(&t.b, 1, 1, 1, 1);
	} else if (!strcmp(which, "event at start 2^32")) {
		make(&t);
		sceAmprCommandBufferWriteKernelEventQueue_04_00(&t.b, 1, 1, 1, 1ull << 32);
	} else if (!strcmp(which, "event, null buffer")) {
		make(&t);
		r = sceAmprCommandBufferWriteKernelEventQueue_04_00(NULL, 1, 1, 1, 1);
	} else if (!strcmp(which, "offset, null buffer")) {
		make(&t);
		r = sceAmprAprCommandBufferMapDirectBegin(NULL, SPOT, 1ull << 63, 0x4000, 0, 3);
	} else if (!strcmp(which, "offset, no memory")) {
		make(&t);
		sceAmprCommandBufferClearBuffer(&t.b);
		r = DIRECT(SPOT, 1ull << 63, 0x4000, 3);
	} else if (!strcmp(which, "room: used above the bound")) {
		make(&t);
		sceAmprCommandBufferSetBuffer(&t.b, t.mem, 72);
		t.b.offset = 100; /* the title's object: it can hold anything */
		sceAmprCommandBufferNop(&t.b, 1);
	} else if (!strcmp(which, "null payload")) {
		make(&t);
		sceAmprCommandBufferConstructNop(&t.b, 0, NULL, 60, NULL);
	} else if (!strcmp(which, "offset")) {
		make(&t);
		DIRECT(SPOT, 1ull << 63, 0x4000, 3);
	} else {
		make(&t);
		sceAmprCommandBufferSetBuffer(&t.b, t.mem, 72);
		sceAmprCommandBufferNop(&t.b, 2);
		sceAmprCommandBufferNop(&t.b, 1);
		if (!strcmp(which, "room: exact"))
			sceAmprCommandBufferNop(&t.b, 15);
		else if (!strcmp(which, "room: marker"))
			sceAmprCommandBufferSetMarkerWithColor(&t.b, "123456789012345678901234567890123456789012345678901234567890", &word);
		else
			sceAmprCommandBufferNop(&t.b, 16);
	}
	printf("[child] answered %#x\n[child] ran on, %u bytes\n", (unsigned)r, t.b.offset);
}

static void stops(void)
{
	static const struct { char which[32]; int status; const char *line; } stop[] = {
		{ "event at start in a map", 9, "[stop] sceAmprCommandBufferWriteKernelEventQueue_04_00: an event recorded at_start" },
		{ "event at start 2^32", 9, "[stop] sceAmprCommandBufferWriteKernelEventQueue_04_00: an event recorded at_start" },
		{ "event, null buffer", 0, "[child] answered 0x80020016" },
		{ "null payload", 9, "[stop] sceAmprCommandBufferConstructNop: a null payload" },
		{ "offset", 9, "[stop] sceAmprAprCommandBufferMapDirectBegin: a direct memory offset" },
		{ "offset, null buffer", 0, "[child] answered 0x80020016" },
		{ "offset, no memory", 0, "[child] answered 0x80020001" },
		{ "room: exact", 0, "[child] ran on, 72 bytes" },
		{ "room: used above the bound", 9, "a 4-byte record does not fit: the title bound 72 bytes and 100 are used" },
		{ "room: a word short", 9, "a 64-byte record does not fit: the title bound 72 bytes and 12 are used" },
		{ "room: marker", 9, "a 76-byte record does not fit: the title bound 72 bytes and 12 are used" },
	};
	char out[4096], what[160];
	for (size_t i = 0; i < sizeof stop / sizeof *stop; i++) {
		snprintf(what, sizeof what, "stop: %.31s", stop[i].which);
		check(what, "", (uint32_t)in_child(stop_case, (void *)(uintptr_t)stop[i].which, out, sizeof out), (uint32_t)stop[i].status);
		check(what, ": what it says", strstr(out, stop[i].line) != NULL, 1);
	}
	/* a null queue is refused before the stop */
	struct bench t;
	make(&t);
	REFUSED("stop: an event at start on a null queue", &t, sceAmprCommandBufferWriteKernelEventQueue_04_00(&t.b, 0, 1, 1, 1), EINVAL_);
}

/* ---- the path calls (section 6) ---- */

#define PREFIXED 1
#define SIZED 2
#define EACH 4
static const char *const g_form[8] = { "ToIds", "WithPrefixToIds", "ToIdsAndFileSizes", "WithPrefixToIdsAndFileSizes",
				       "ToIdsForEach", "WithPrefixToIdsForEach", "ToIdsAndFileSizesForEach",
				       "WithPrefixToIdsAndFileSizesForEach" };

/* the call of a form; `last` is error_index or results */
static int resolve_form(int f, const char *prefix, const char **paths, uint32_t n, uint32_t *ids, uint64_t *sz, void *last)
{
	switch (f) {
	case 0: return sceKernelAprResolveFilepathsToIds(paths, n, ids, last);
	case PREFIXED: return sceKernelAprResolveFilepathsWithPrefixToIds(prefix, paths, n, ids, last);
	case SIZED: return sceKernelAprResolveFilepathsToIdsAndFileSizes(paths, n, ids, sz, last);
	case SIZED | PREFIXED: return sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizes(prefix, paths, n, ids, sz, last);
	case EACH: return sceKernelAprResolveFilepathsToIdsForEach(paths, n, ids, last);
	case EACH | PREFIXED: return sceKernelAprResolveFilepathsWithPrefixToIdsForEach(prefix, paths, n, ids, last);
	case EACH | SIZED: return sceKernelAprResolveFilepathsToIdsAndFileSizesForEach(paths, n, ids, sz, last);
	default: return sceKernelAprResolveFilepathsWithPrefixToIdsAndFileSizesForEach(prefix, paths, n, ids, sz, last);
	}
}

/* the two files, and what every form must answer for them */
static uint32_t g_id[2];
static const uint64_t g_size[2] = { 3, 7 };

/* three entries, entry `gone` missing (3: none; null_entry: a null pointer for it) */
static void three(int f, int gone, int null_entry)
{
	const char *const full[2] = { "/app0/dir/one.bin", "/app0/dir/two.bin" }, *const rel[2] = { "one.bin", "two.bin" };
	const char *paths[3];
	for (int i = 0; i < 3; i++)
		paths[i] = i != gone ? (f & PREFIXED ? rel : full)[i & 1] : null_entry ? NULL
			   : f & PREFIXED ? "none.bin" : "/app0/dir/none.bin";
	uint32_t ids[4] = { 71, 72, 73, 74 };
	uint64_t sz[4] = { 81, 82, 83, 84 };
	int last[4] = { 91, 92, 93, 94 };
	char what[160];
	snprintf(what, sizeof what, "paths: %s, %s %d", g_form[f], gone == 3 ? "all found" : null_entry ? "a null entry at" : "missing at",
		 gone);
	ariel_thread()->errno_bsd = 0;
	const int r = resolve_form(f, "/app0/dir/", paths, 3, ids, sz, last), plain_failed = !(f & EACH) && gone < 3;
	if (f & EACH)
		check(what, ": returns how many resolved", (uint32_t)r, gone == 3 ? 3 : 2);
	else
		check(what, ": answer", (uint32_t)r, plain_failed ? 0xFFFFFFFFu : 0);
	check(what, ": errno", (uint32_t)ariel_thread()->errno_bsd, plain_failed ? 2 : 0);
	int slots = 1, results = 1;
	for (int i = 0; i < 3; i++) {
		const int reached = !plain_failed || i <= gone;
		slots &= ids[i] == (!reached ? 71u + (uint32_t)i : i == gone ? 0xFFFFFFFFu : g_id[i & 1]);
		slots &= sz[i] == (!reached || !(f & SIZED) ? 81u + (uint64_t)i : i == gone ? 0 : g_size[i & 1]);
		if (f & EACH)
			results &= last[i] == (i == gone ? (int)0x80020002u : 0);
	}
	if (plain_failed)
		check(what, ": the failed slot, and those after it untouched", slots, 1);
	else
		check(what, ": the slots", slots, 1);
	check(what, ": nothing past the count", ids[3] == 74 && sz[3] == 84 && last[3] == 94, 1);
	if (f & EACH)
		check(what, ": the results", results, 1);
	else
		check(what, ": the error index", (uint32_t)last[0], plain_failed ? (uint32_t)gone : 91);

	/* the last pointer may be null */
	uint32_t again[3] = { 0 };
	check(what, ": the same with a null last argument", resolve_form(f, "/app0/dir/", paths, 3, again, sz, NULL) == r &&
	      (plain_failed || !memcmp(again, ids, sizeof again)), 1);
}

static void null_args(int f)
{
	const char *paths[1] = { f & PREFIXED ? "one.bin" : "/app0/dir/one.bin" };
	static const char *const which[4] = { "prefix", "paths", "ids", "sizes" };
	char what[160];
	for (int k = 0; k < 4; k++) {
		if ((k == 0 && !(f & PREFIXED)) || (k == 3 && !(f & SIZED)))
			continue;
		uint32_t id = 71;
		uint64_t sz = 81;
		int last = 91;
		/* the one form whose sizes may be null */
		const int accepted = k == 3 && f == (SIZED | PREFIXED);
		snprintf(what, sizeof what, "paths: %s, null %s", g_form[f], which[k]);
		ariel_thread()->errno_bsd = 0;
		check(what, "", (uint32_t)resolve_form(f, k == 0 ? NULL : "/app0/dir/", k == 1 ? NULL : paths, 1, k == 2 ? NULL : &id,
						      k == 3 ? NULL : &sz, &last), accepted ? 0 : 0xFFFFFFFFu);
		check(what, ": errno", (uint32_t)ariel_thread()->errno_bsd, accepted ? 0 : 22);
		check(what, ": the slots", id == (accepted ? g_id[0] : 71) && sz == 81 && last == 91, 1);
	}
	uint32_t id = 71;
	uint64_t sz = 81;
	int last = 91;
	snprintf(what, sizeof what, "paths: %s, a count of 0", g_form[f]);
	check(what, "", resolve_form(f, "/app0/dir/", paths, 0, &id, &sz, &last) == 0 && id == 71 && sz == 81 && last == 91, 1);
}

static void log_case(void *arg)
{
	const char *paths[3] = { "one.bin", "none.bin", NULL };
	uint32_t ids[3], at;
	(void)arg;
	sceKernelAprResolveFilepathsWithPrefixToIds("/app0/dir/", paths, 1, ids, &at);
	sceKernelAprResolveFilepathsWithPrefixToIds("/app0/dir/", paths, 3, ids, &at);
}

static void put(const char *dir, const char *name, const char *text)
{
	char p[600];
	snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

/* sceKernelAprGetFileStat of an id no file has: -1, errno 45 with and without a pointer, the
 * structure left alone (title-i-libkernel.md, 3.1; what it fills is test_files.c's) */
static void stat_unknown(const char *what, uint32_t id)
{
	uint8_t st[120], before[120];
	memset(st, 0xA5, sizeof st);
	memcpy(before, st, sizeof st);
	for (int null = 0; null < 2; null++) {
		ariel_thread()->errno_bsd = 0;
		check(what, "", (uint32_t)sceKernelAprGetFileStat(id, null ? NULL : st), 0xFFFFFFFFu);
		check(what, null ? ": errno 45 before the pointer" : ": errno 45", (uint32_t)ariel_thread()->errno_bsd, 45);
	}
	check(what, ": the structure left alone", !memcmp(st, before, sizeof st), 1);
}

static void paths(void)
{
	const char *full[2] = { "/app0/dir/one.bin", "/app0/dir/two.bin" };
	uint64_t sz[2] = { 81, 0 };
	char what[160];
	ariel_thread()->errno_bsd = 0;
	check("file size: id 0 before any file", "", sceKernelAprGetFileSize(0, sz) == -1 && ariel_thread()->errno_bsd == 45 &&
	      sz[0] == 81, 1);
	stat_unknown("file stat: id 0 before any file", 0);
	check("setup: the two files", "", (uint32_t)sceKernelAprResolveFilepathsToIdsAndFileSizes(full, 2, g_id, sz, NULL), 0);
	check("setup: two ids and sizes", "", g_id[0] != g_id[1] && sz[0] == g_size[0] && sz[1] == g_size[1], 1);
	for (int f = 0; f < 8; f++) {
		for (int gone = 0; gone < 4; gone++)
			three(f, gone, 0);
		three(f, 1, 1);
		null_args(f);
	}

	/* the prefix goes directly before the path: no separator is added */
	const char *rest[1] = { "ne.bin" }, *bare[1] = { "one.bin" }, *empty[1] = { "/app0/dir/two.bin" };
	uint32_t id = 71;
	check("paths: a prefix that ends inside a name", "",
	      sceKernelAprResolveFilepathsWithPrefixToIds("/app0/dir/o", rest, 1, &id, NULL) == 0 && id == g_id[0], 1);
	check("paths: a prefix with no separator is not given one", "",
	      (uint32_t)sceKernelAprResolveFilepathsWithPrefixToIds("/app0/dir", bare, 1, &id, NULL), 0xFFFFFFFFu);
	check("paths: an empty prefix", "", sceKernelAprResolveFilepathsWithPrefixToIds("", empty, 1, &id, NULL) == 0 && id == g_id[1], 1);

	/* a long joined path. The mounts take 1,023 characters, so past that the look-up itself is read
	 * (g_looked_up). 2,047 characters must be held whole (section 6). Section 6 does not say how much
	 * more a buffer may hold: a longer path is looked up whole or not at all, never cut, and is a
	 * missing file; at 2,048, cut by one, it would name one.bin */
	static const size_t whole[] = { 1023, 2047, 2048, 3000 };
	static char prefix[3100], joined[3100];
	for (int k = 0; k < 4; k++) {
		const char *tail[1] = { k < 2 ? "one.bin" : "one.binX" };
		const size_t before = whole[k] - strlen(tail[0]);
		memset(prefix, '/', sizeof prefix);
		memcpy(prefix, "/app0/dir", 9);
		prefix[before] = 0;
		memcpy(joined, prefix, before);
		strcpy(joined + before, tail[0]);
		id = 71;
		g_looked_up[0] = 0;
		ariel_thread()->errno_bsd = 0;
		const int r = sceKernelAprResolveFilepathsWithPrefixToIds(prefix, tail, 1, &id, NULL);
		snprintf(what, sizeof what, "paths: a joined path of %zu characters", whole[k]);
		check(what, k < 2 ? ": looked up whole" : ": never looked up cut", !strcmp(g_looked_up, joined) ||
		      (k > 1 && !g_looked_up[0]), 1);
		if (k == 0)
			check(what, ": found", r == 0 && id == g_id[0], 1);
		if (k > 1)
			check(what, ": a missing file", r == -1 && id == 0xFFFFFFFFu && ariel_thread()->errno_bsd == 2, 1);
	}

	char out[4096];
	check("paths: the log", "", (uint32_t)in_child(log_case, NULL, out, sizeof out), 0);
	const char *ok = strstr(out, "[apr] resolved"), *no = strstr(out, "[apr] resolve:");
	check("paths: the log", ": a line for the call that resolved, then one for the failure", ok && no && ok < no &&
	      !strstr(ok + 1, "[apr] resolved"), 1);
	if (no) {
		char line[300];
		snprintf(line, sizeof line, "%.*s", (int)strcspn(no, "\n"), no);
		check("paths: the log", ": the failure names the whole path, its index and the count",
		      strstr(line, "/app0/dir/none.bin") && strstr(line, "path 1 of 3"), 1);
	}

	/* sceKernelAprGetFileSize (A3) */
	static const uint32_t unknown[] = { 0x7FFFFFFF, 0xFFFFFFFF, 2 };
	uint64_t size = 81;
	for (int i = 0; i < 3; i++)
		for (int null = 0; null < 2; null++) {
			ariel_thread()->errno_bsd = 0;
			check("file size: an unknown id", "", (uint32_t)sceKernelAprGetFileSize(unknown[i], null ? NULL : &size), 0xFFFFFFFFu);
			check("file size: an unknown id", null ? ": errno 45 before the pointer" : ": errno 45",
			      (uint32_t)ariel_thread()->errno_bsd, 45);
		}
	check("file size: an unknown id", ": the size left alone", size, 81);
	check("file size: a known id, a null pointer", "", (uint32_t)sceKernelAprGetFileSize(g_id[0], NULL), 0xFFFFFFFFu);
	check("file size: a known id, a null pointer", ": errno 22", (uint32_t)ariel_thread()->errno_bsd, 22);
	check("file size: a known id", "", sceKernelAprGetFileSize(g_id[1], &size) == 0 && size == g_size[1], 1);

	/* sceKernelAprGetFileStat */
	for (int i = 0; i < 3; i++)
		stat_unknown("file stat: an unknown id", unknown[i]);
	ariel_thread()->errno_bsd = 0;
	check("file stat: a known id, a null pointer", "", (uint32_t)sceKernelAprGetFileStat(g_id[0], NULL), 0xFFFFFFFFu);
	check("file stat: a known id, a null pointer", ": errno 22", (uint32_t)ariel_thread()->errno_bsd, 22);
}

/* ---- the files behind the ids and the process's descriptors (apr.md, "The files behind the ids") ----
 * Each case is a child of its own with a limit of 256 descriptors. APR may hold APR_HELD of them */

#if !defined AMPR_MUTATION && !defined APR_QUEUE_MUTATION && (!defined APR_PATH_MUTATION || APR_PATH_MUTATION >= 8)
#define MANY 3000
#define APR_HELD 32
#define READERS 8       /* the last four only read, each with a priority (and so a worker) of its own; the others only
			 * look: these open files all the while */
static uint32_t g_many[MANY];
static int g_reads_wrong, g_stats_wrong;
static __thread uint32_t g_priority;     /* read_is submits with it */

static uint32_t many_words(uint32_t i) { return 4096 + i; }

static void many_put(const char *dir, const char *name, uint32_t i)
{
	char p[600];
	snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = fopen(p, "w");
	for (uint32_t k = 0; f && k < many_words(i); k++) {
		const uint32_t w = i << 16 | k;
		fwrite(&w, 4, 1, f);
	}
	if (f)
		fclose(f);
}

/* the whole file of an id, and that nothing but file i came */
static int read_is(uint32_t id, uint32_t i)
{
	static __thread uint32_t got[4096 + MANY];
	struct bench t;
	uint32_t run = 0, k = 0;
	make(&t);
	memset(got, 0xFF, sizeof got);
	if (sceAmprAprCommandBufferReadFile(&t.b, &t.gather, &t.scatter, id, got, many_words(i) * 4, 0) ||
	    sceKernelAprSubmitCommandBufferAndGetId(&t.b, g_priority, &run) || sceKernelAprWaitCommandBuffer(run))
		return 0;
	while (k < many_words(i) && got[k] == (i << 16 | k))
		k++;
	return k == many_words(i);
}

static void *reader(void *arg)
{
	uint32_t x = 12345 + (uint32_t)(uintptr_t)arg * 7919;
	g_priority = (uint32_t)(uintptr_t)arg;
	for (int n = 0; n < 20000; n++) {
		int64_t st[15];
		x = x * 1103515245u + 12345u;
		const uint32_t i = (x >> 8) % MANY;
		/* the APR threads read while the others look at files on their own threads */
		if ((uintptr_t)arg >= READERS - 4) {
			if (n < 300 && !read_is(g_many[i], i))
				__atomic_fetch_add(&g_reads_wrong, 1, __ATOMIC_RELAXED);
			continue;
		}
		if (sceKernelAprGetFileStat(g_many[i], st) || st[9] != many_words(i) * 4)       /* st_size at 0x48 */
			__atomic_fetch_add(&g_stats_wrong, 1, __ATOMIC_RELAXED);
	}
	return NULL;
}

static int descriptors(void)
{
	int n = -1;     /* the directory's own */
	DIR *d = opendir("/proc/self/fd");
	for (struct dirent *e; d && (e = readdir(d));)
		n += e->d_name[0] != '.';
	if (d)
		closedir(d);
	return n;
}

static int title_opens(void)
{
	const int fd = sceKernelOpen("/app0/dir/one.bin", 0, 0);
	sceKernelClose(fd);
	return fd;
}

static void limit_256(void)
{
	struct rlimit l;
	getrlimit(RLIMIT_NOFILE, &l);
	l.rlim_cur = 256;
	setrlimit(RLIMIT_NOFILE, &l);
}

static void resolve_many(const char *format, uint32_t from, uint32_t n, uint32_t *ids)
{
	static char name[MANY][64];
	static const char *list[MANY];
	for (uint32_t i = 0; i < n; i++) {
		snprintf(name[i], sizeof name[i], format, from + i);
		list[i] = name[i];
	}
	uint32_t at = 0;
	if (sceKernelAprResolveFilepathsToIds(list, n, ids, &at)) {
		printf("[child] \"%s\" did not resolve\n", name[at]);
		exit(8);
	}
}

/* what the calls leave on disk or in the table is the parent's: each line is a [child] line it wants */
static void many_case(void *arg)
{
	(void)arg;
	static uint32_t again[MANY];
	pthread_t t[READERS];
	const int lowest = title_opens(), before = descriptors();
	resolve_many("/app0/many/f%u.bin", 0, MANY, g_many);
	int in_order = 1;
	for (uint32_t i = 0; i < MANY; i++)
		in_order &= g_many[i] == g_many[0] + i;
	dprintf(2, "[child] ids in order %d\n", in_order);
	dprintf(2, "[child] title's number kept %d\n", title_opens() == lowest);
	g_slow = 1;
	for (uintptr_t k = 0; k < READERS; k++)
		pthread_create(&t[k], NULL, reader, (void *)k);
	for (int k = 0; k < READERS; k++)
		pthread_join(t[k], NULL);
	g_slow = 0;
	dprintf(2, "[child] wrong: %d reads, %d stats\n", g_reads_wrong, g_stats_wrong);
	dprintf(2, "[child] descriptors within bound %d\n", descriptors() <= before + APR_HELD && title_opens() <= lowest + APR_HELD);
	resolve_many("/app0/MANY/F%u.BIN", 0, 200, again);
	dprintf(2, "[child] ids kept %d\n", !memcmp(again, g_many, 200 * sizeof *again));
	/* the title takes every descriptor there is: APR closes one of its own for the next file */
	while (dup(0) >= 0)
		;
	resolve_many("/app0/many/f%u.bin", 0, 200, again);
	int ok = 1;
	for (uint32_t i = 0; i < 100; i++)
		ok &= read_is(g_many[i], i);
	dprintf(2, "[child] with none left %d\n", ok && !memcmp(again, g_many, 200 * sizeof *again));
}

static void none_left_case(void *arg)
{
	(void)arg;
	const char *p[1] = { "/app0/many/f0.bin" };
	uint32_t id, at;
	while (dup(0) >= 0)
		;
	dprintf(2, "[child] answered %d\n", sceKernelAprResolveFilepathsToIds(p, 1, &id, &at));
}

/* a file of the title's changed after its resolve: 0 gone, 1 another in its place, both after APR closed
 * it; 2 deleted, 3 renamed over while APR still had it open; 4 renamed and resolved by the new name */
static void changed_case(void *arg)
{
	const int which = (int)(uintptr_t)arg, data = which >= 2;
	const char *host = data ? getenv("TEST_DATA") : getenv("TEST_MANY");
	const char *p[1] = { data ? "/data/x.bin" : "/app0/many/x.bin" }, *q[1] = { "/data/y.bin" };
	char x[700], y[700];
	uint32_t id = 0, other = 0, ids[2 * APR_HELD], at;
	snprintf(x, sizeof x, "%s/x.bin", host);
	snprintf(y, sizeof y, "%s/y.bin", host);
	many_put(host, "x.bin", 7);
	if (sceKernelAprResolveFilepathsToIds(p, 1, &id, &at)) {
		dprintf(2, "[child] \"%s\" did not resolve\n", p[0]);
		return;
	}
	int first = read_is(id, 7);
	resolve_many("/app0/many/f%u.bin", 0, 2 * APR_HELD, ids);
	for (uint32_t i = 0; i < 2 * APR_HELD; i++)     /* only files of /app0 are closed for these */
		first &= read_is(ids[i], i);
	if (which == 0 || which == 2) {
		unlink(x);
	} else if (which == 4) {
		rename(x, y);
		sceKernelAprResolveFilepathsToIds(q, 1, &other, &at);
	} else {
		if (which == 1)
			unlink(x);      /* the next file may get its inode number */
		many_put(host, "y.bin", 7 + (uint32_t)which);
		rename(y, x);
		sceKernelAprResolveFilepathsToIds(p, 1, &other, &at);
	}
	if (which == 1)
		dprintf(2, "[child] a new id %d\n", other != id);
	dprintf(2, "[child] first %d, now %d, ids %s\n", first, read_is(id, 7), other == id ? "equal" : "differ");
}

/* the files read again from the drive, whose creation times are steps of 10 ms */
static void exfat_case(void *arg)
{
	(void)arg;
	uint32_t ids[100], again[100];
	g_exfat = 1;
	g_born_ns = 129999999;
	resolve_many("/app0/many/f%u.bin", 0, 100, ids);
	g_born_ns = 120000000;
	resolve_many("/app0/MANY/F%u.BIN", 0, 100, again);
	int ok = 1;
	for (uint32_t i = 0; i < 100; i++)
		ok &= read_is(ids[i], i);
	dprintf(2, "[child] same ids %d, read %d\n", !memcmp(ids, again, sizeof ids), ok);
}

/* 0: a file with nothing in it, read again with the time its entry was given before; 1: another file,
 * made in the next step of 10 ms */
static void exfat_time_case(void *arg)
{
	const char *p[1] = { "/app0/many/x.bin" };
	char x[700];
	int64_t st[15];
	uint32_t id, at;
	snprintf(x, sizeof x, "%s/x.bin", getenv("TEST_MANY"));
	if (arg)
		many_put(getenv("TEST_MANY"), "x.bin", 7);
	else
		close(open(x, O_WRONLY | O_CREAT | O_TRUNC, 0644));
	g_exfat = 1;
	g_born_ns = 120000000;
	if (sceKernelAprResolveFilepathsToIds(p, 1, &id, &at))
		return;
	if (arg)
		g_born_ns = 130000000;
	else
		g_born_s--;
	dprintf(2, "[child] stat %d\n", sceKernelAprGetFileStat(id, st));
}

/* a title's handler that ends its thread, behind the rule of kernel_exception.c's on_raise */
static void ends_the_thread(int sig)
{
	(void)sig;
	struct ariel_thread *at = ariel_thread();
	if (__atomic_load_n(&at->defer, __ATOMIC_RELAXED))
		__atomic_store_n(&at->pending, 1, __ATOMIC_RELAXED);
	else
		pthread_exit((void *)1);
}

/* one call with the exception raised at its n-th lock: 0 the size, 1 the stat, 2 the resolve */
struct raised { int call, n; uint32_t id; };
static void *raised_call(void *arg)
{
	const struct raised *r = arg;
	const char *p[1] = { "/app0/many/f1.bin" };
	uint64_t size;
	uint32_t id, at;
	int64_t st[15];
	g_raise_at = r->n;
	if (r->call == 0)
		sceKernelAprGetFileSize(r->id, &size);
	else if (r->call == 1)
		sceKernelAprGetFileStat(r->id, st);
	else
		sceKernelAprResolveFilepathsToIds(p, 1, &id, &at);
	return NULL;
}

#define RAISED_ROUNDS 50
static void handler_case(void *arg)
{
	(void)arg;
	static const struct { int call, n; } at[] = { { 0, 1 }, { 1, 1 }, { 1, 2 }, { 1, 3 }, { 2, 1 }, { 2, 2 } };
	struct sigaction sa = { .sa_handler = ends_the_thread };
	uint32_t id;
	int64_t st[15];
	int ended = 0;
	alarm(20);
	sigaction(ARIEL_RAISE_SIGNAL, &sa, NULL);
	resolve_many("/app0/many/f%u.bin", 0, 1, &id);
	int ok = !sceKernelAprGetFileStat(id, st);      /* open from here on: a stat takes the lock 3 times */
	for (int k = 0; k < RAISED_ROUNDS; k++)
		for (size_t c = 0; c < sizeof at / sizeof *at; c++) {
			struct raised r = { at[c].call, at[c].n, id };
			pthread_t t;
			void *how = NULL;
			pthread_create(&t, NULL, raised_call, &r);
			pthread_join(t, &how);
			ended += how == (void *)1;
		}
	uint64_t size = 0;
	ok &= !sceKernelAprGetFileSize(id, &size) && size == many_words(0) * 4 && read_is(id, 0);
	dprintf(2, "[child] ended %d of %d, then %d\n", ended, RAISED_ROUNDS * (int)(sizeof at / sizeof *at), ok);
}

static void *stat_it(void *arg)
{
	int64_t st[15];
	return (void *)(uintptr_t)(!sceKernelAprGetFileStat(*(uint32_t *)arg, st) && st[9] == many_words(0) * 4);
}

/* two threads ask for a file the drive is slow to open, and a third goes on meanwhile */
static void slow_open_case(void *arg)
{
	(void)arg;
	uint32_t ids[2], more;
	pthread_t t[2];
	uint64_t size = 0;
	void *right[2];
	resolve_many("/app0/many/f%u.bin", 0, 2, ids);
	g_gate = 1;
	pthread_create(&t[0], NULL, stat_it, &ids[0]);
	while (!__atomic_load_n(&g_gate_reached, __ATOMIC_SEQ_CST))
		usleep(100);
	pthread_create(&t[1], NULL, stat_it, &ids[0]);
	const int ok = !sceKernelAprGetFileSize(ids[1], &size) && size == many_words(1) * 4;
	resolve_many("/app0/many/f%u.bin", 2, 1, &more);
	__atomic_store_n(&g_gate_open, 1, __ATOMIC_SEQ_CST);
	pthread_join(t[0], &right[0]);
	pthread_join(t[1], &right[1]);
	dprintf(2, "[child] others went on %d\n", ok && !g_gate_late);
	dprintf(2, "[child] both right %d, opened %d\n", right[0] && right[1], g_host_opens);
}

static void read_fails_case(void *arg)
{
	(void)arg;
	uint32_t id;
	resolve_many("/app0/many/f%u.bin", 0, 1, &id);
	g_read_fails = 1;
	read_is(id, 0);
}

/* in_child with the limit, and only what the case says (stderr) and the stop: the file log is long */
static int limited_child(void (*fn)(void *), void *arg, char *out, size_t n)
{
	int p[2], st = 0;
	fflush(stdout);
	if (pipe(p))
		return -1;
	const pid_t pid = fork();
	if (!pid) {
		const int null = open("/dev/null", O_WRONLY);
		dup2(null, 1);
		dup2(p[1], 2);
		close(null);
		close(p[0]);
		close(p[1]);
		alarm(60);
		limit_256();
		g_stop_to_stderr = 1;
		fn(arg);
		_exit(0);
	}
	close(p[1]);
	size_t got = 0;
	for (ssize_t k; got < n - 1 && (k = read(p[0], out + got, n - 1 - got)) > 0;)
		got += (size_t)k;
	out[got] = 0;
	close(p[0]);
	if (pid < 0 || waitpid(pid, &st, 0) != pid)
		return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void says(const char *what, const char *out, const char *line)
{
	const int there = strstr(out, line) != NULL;
	check(what, "", there, 1);
	if (!there)
		printf("[note] wanted \"%s\", the case said:\n%s\n", line, out);
}

static void files_behind_ids(const char *app0, const char *data)
{
	char dir[200], name[32], out[8192];
	snprintf(dir, sizeof dir, "%s/many", app0);
	mkdir(dir, 0755);
	setenv("TEST_MANY", dir, 1);
	setenv("TEST_DATA", data, 1);
	for (uint32_t i = 0; i < MANY; i++) {
		snprintf(name, sizeof name, "f%u.bin", i);
		many_put(dir, name, i);
	}
	const int r = limited_child(many_case, NULL, out, sizeof out);
	check("descriptors: 3000 files resolved and read with 256", "", (uint32_t)r, 0);
	if (!r) {
		says("descriptors: ids in order", out, "ids in order 1");
		says("descriptors: the title's open after 3000 resolves gets the number it got before", out, "title's number kept 1");
		says("descriptors: 8 threads, every read and stat its own file's", out, "wrong: 0 reads, 0 stats");
		says("descriptors: APR holds at most 32", out, "descriptors within bound 1");
		says("descriptors: the ids kept, in another case", out, "ids kept 1");
		says("descriptors: the title holds all the rest: resolves and reads go on", out, "with none left 1");
	} else {
		printf("[note] exit %d, the case said:\n%s\n", r, out);
	}
	check("descriptors: none at all: a stop, not a missing file", "", (uint32_t)limited_child(none_left_case, NULL, out, sizeof out), 9);
	says("descriptors: none at all: the stop names the file and the cause", out,
	     "[stop] APR: resolving \"/app0/many/f0.bin\": the process has no descriptor left (EMFILE, errno 24)");
	check("changed: an /app0 file gone: a stop", "", (uint32_t)limited_child(changed_case, (void *)0, out, sizeof out), 9);
	says("changed: an /app0 file gone: named", out, "/many/x.bin\": the file is no longer there");
	check("changed: another file in its place: a stop", "", (uint32_t)limited_child(changed_case, (void *)1, out, sizeof out), 9);
	limited_child(changed_case, (void *)2, out, sizeof out);
	says("changed: a /data file deleted while open: still read", out, "first 1, now 1");
	limited_child(changed_case, (void *)3, out, sizeof out);
	says("changed: a /data file replaced while open: the first still read, the new one a new id", out, "first 1, now 1, ids differ");
	limited_child(changed_case, (void *)4, out, sizeof out);
	says("changed: a file renamed keeps its id", out, "first 1, now 1, ids equal");
	limited_child(exfat_case, NULL, out, sizeof out);
	says("exfat: inode numbers made up at each open, times cut to 10 ms: the same ids and files", out, "same ids 1, read 1");
	limited_child(exfat_time_case, (void *)0, out, sizeof out);
	says("exfat: an empty file with its entry's earlier time: the same file", out, "stat 0");
	check("exfat: another file in its place: a stop", "", (uint32_t)limited_child(exfat_time_case, (void *)1, out, sizeof out), 9);
	says("exfat: another file in its place: named", out, "/many/x.bin\": another file is in its place");
	limited_child(handler_case, NULL, out, sizeof out);
	says("handler: 300 threads ended by it at each lock of a size, a stat and a resolve: the lock is free", out,
	     "ended 300 of 300, then 1");
	limited_child(slow_open_case, NULL, out, sizeof out);
	says("slow open: the other threads' size and resolve go on", out, "others went on 1");
	says("slow open: two threads ask for the file: opened once", out, "both right 1, opened 1");
	check("read error: a stop", "", (uint32_t)limited_child(read_fails_case, NULL, out, sizeof out), 9);
	says("read error: the stop names the file", out, " at 0, of \"/");
	says("read error: and the cause", out, "/many/f0.bin\": Linux errno 5 (Input/output error)");
}
#endif

/* ---- a queue per priority (apr.md, "A queue per priority") ---- */

#if !defined AMPR_MUTATION && !defined APR_PATH_MUTATION
#define BACKGROUND 3    /* the two priorities title D submits with */
#define URGENT 1
#define ADDS 200        /* counter changes, and pair reads, of one buffer */

struct long_buffer {
	cb b;
	uint8_t mem[ADDS * 16 + 64];
};

static void begin(struct long_buffer *t)
{
	memset(t, 0, sizeof *t);
	sceAmprCommandBufferConstructor(&t->b);
	sceAmprCommandBufferSetBuffer(&t->b, t->mem, sizeof t->mem);
}

static uint32_t send(struct long_buffer *t, uint32_t priority)
{
	uint32_t id = 0;
	check("queues: a buffer is taken", "", (uint32_t)sceKernelAprSubmitCommandBufferAndGetId(&t->b, priority, &id), 0);
	return id;
}

static uint64_t seen(const uint64_t *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }

/* true once *p is v, false after 2 s */
static int comes_to(const uint64_t *p, uint64_t v)
{
	for (int n = 0; n < 2000 && seen(p) != v; n++)
		usleep(1000);
	return seen(p) == v;
}

struct waiter {
	uint32_t id;
	uint64_t started, back;
	const uint64_t *by_then;        /* what the buffer writes, as it was when the wait returned */
	uint64_t was;
};

static void *wait_for(void *arg)
{
	struct waiter *w = arg;
	__atomic_store_n(&w->started, 1, __ATOMIC_RELEASE);
	sceKernelAprWaitCommandBuffer(w->id);
	w->was = seen(w->by_then);
	__atomic_store_n(&w->back, 1, __ATOMIC_RELEASE);
	return NULL;
}

#define AT(v) ((uint64_t)(uintptr_t)&(v))

#define FULL 300        /* more buffers than a queue takes (kernel_apr.c APR_QUEUE_MAX, 256) */
#define SLOW (64u << 20)

/* FULL short buffers of one priority; arg counts the ones taken */
static void *fill(void *arg)
{
	struct long_buffer t;
	begin(&t);
	sceAmprCommandBufferNop(&t.b, 1);
	for (int i = 0; i < FULL; i++) {
		sceKernelAprSubmitCommandBuffer(&t.b, BACKGROUND);
		__atomic_fetch_add((uint64_t *)arg, 1, __ATOMIC_RELEASE);
	}
	return NULL;
}

static int raised_in_wait(bool room);

/* a full queue makes the next submission wait for room, but not when a wait command holds it */
static void full_queue(const char *app0)
{
	static struct long_buffer t;
	static uint64_t taken_busy, taken_held, taken_before, slow_ran, reads_ran, go, go_late;
	char p[600];
	const char *name = "/app0/dir/slow.bin";
	uint32_t file = 0, at = 0;
	pthread_t th;
	snprintf(p, sizeof p, "%s/dir/slow.bin", app0);
	const int fd = open(p, O_CREAT | O_WRONLY, 0644);
	check("full: the slow file", "", (uint64_t)(fd >= 0 && !ftruncate(fd, SLOW) &&
						    !sceKernelAprResolveFilepathsToIds(&name, 1, &file, &at)), 1);
	close(fd);
	check("raised: a thread that waits for room runs its handler, which calls APR", "", (uint64_t)raised_in_wait(true), 0);
	check("raised: so does one that waits for a buffer", "", (uint64_t)raised_in_wait(false), 0);
	void *to = malloc(SLOW);
	uint64_t gather = 0, scatter = 0;
	begin(&t);
	for (int i = 0; i < 16; i++)
		sceAmprAprCommandBufferReadFile(&t.b, &gather, &scatter, file, to, SLOW, 0);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(slow_ran), 1, 0);
	send(&t, BACKGROUND);
	fill(&taken_busy);
	check("full: the submission past the bound waits for the slow buffer before it", "", seen(&slow_ran), 1);
	begin(&t);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(go), 1, 0, 0);
	send(&t, BACKGROUND);
	pthread_create(&th, NULL, fill, &taken_held);
	check("full: a queue held by a wait command takes more", "", (uint64_t)comes_to(&taken_held, FULL), 1);
	__atomic_store_n(&go, 1, __ATOMIC_RELEASE);
	pthread_join(th, NULL);
	/* one buffer reads, then waits: no buffer ends between the submission that sleeps and the hold */
	begin(&t);
	for (int i = 0; i < 60; i++)
		sceAmprAprCommandBufferReadFile(&t.b, &gather, &scatter, file, to, SLOW, 0);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(reads_ran), 1, 0);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(go_late), 1, 0, 0);
	send(&t, BACKGROUND);
	pthread_create(&th, NULL, fill, &taken_before);
	comes_to(&taken_before, 255);
	usleep(20000);
	check("full: a submission sleeps before the hold begins", "",
	      (uint64_t)(seen(&taken_before) == 255 && !seen(&reads_ran)), 1);
	for (int i = 0; i < 10 && !comes_to(&reads_ran, 1); i++)
		;       /* the reads may take longer than comes_to waits */
	check("full: the hold lets in the submission that slept before it", "", (uint64_t)comes_to(&taken_before, FULL), 1);
	__atomic_store_n(&go_late, 1, __ATOMIC_RELEASE);
	pthread_join(th, NULL);
	begin(&t);
	sceKernelAprWaitCommandBuffer(send(&t, BACKGROUND));
	free(to);
}

/* the title's exception on a thread that waits in APR (for room, or for an id): its handler runs at once
 * and calls APR itself. A child: a broken rule leaves the queues locked, and the alarm ends it */
static uint64_t g_handled;
static uint32_t g_wait_id;
static void calls_apr(int sig)
{
	(void)sig;
	struct ariel_thread *at = ariel_thread();
	if (__atomic_load_n(&at->defer, __ATOMIC_RELAXED)) {
		__atomic_store_n(&at->pending, 1, __ATOMIC_RELAXED);
		return;
	}
	const int was = errno;
	struct long_buffer t;
	begin(&t);
	sceKernelAprWaitCommandBuffer(send(&t, URGENT));
	__atomic_fetch_add(&g_handled, 1, __ATOMIC_RELEASE);
	errno = was;
}

static void *waits_for_id(void *arg)
{
	(void)arg;
	sceKernelAprWaitCommandBuffer(g_wait_id);
	return NULL;
}

static int raised_in_wait(bool room)
{
	fflush(stdout);
	const pid_t pid = fork();
	if (!pid) {
		static struct long_buffer t;
		static uint64_t go, taken, gather, scatter, ended;
		struct sigaction sa = { .sa_handler = calls_apr };
		pthread_t th;
		uint32_t file = 0, at = 0;
		const char *name = "/app0/dir/slow.bin";
		alarm(10);
		sigaction(ARIEL_RAISE_SIGNAL, &sa, NULL);
		begin(&t);
		if (room) {
			void *to = malloc(SLOW);
			sceKernelAprResolveFilepathsToIds(&name, 1, &file, &at);
			for (int i = 0; i < 60; i++)
				sceAmprAprCommandBufferReadFile(&t.b, &gather, &scatter, file, to, SLOW, 0);
			sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(ended), 1, 0);
		} else {
			sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(go), 1, 0, 0);
		}
		g_wait_id = send(&t, BACKGROUND);
		pthread_create(&th, NULL, room ? fill : waits_for_id, &taken);
		if (room)
			comes_to(&taken, 255);
		usleep(20000);
		const int blocked = !room || seen(&taken) == 255;
		pthread_kill(th, ARIEL_RAISE_SIGNAL);
		const int ran = comes_to(&g_handled, 1), late = seen(&ended) != 0;     /* late: only once there was room */
		__atomic_store_n(&go, 1, __ATOMIC_RELEASE);
		if (ran)
			pthread_join(th, NULL);
		_exit(!blocked ? 3 : !ran ? 4 : late ? 5 : 0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st);
}

/* nothing here can hang when a rule is broken: what is held is let go after the look at it */
static void queues(void)
{
	static struct long_buffer t, u;
	static uint64_t go, go_next, held_ran, next_began, next_ran, urgent_ran, met, met_ran;
	pthread_t th[2];

	begin(&t);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(go), 1, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(held_ran), 1, 0);
	struct waiter held = { .id = send(&t, BACKGROUND), .by_then = &held_ran };
	begin(&t);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(next_began), 1, 0);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(go_next), 1, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(next_ran), 1, 0);
	struct waiter next = { .id = send(&t, BACKGROUND), .by_then = &next_ran };
	begin(&t);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(urgent_ran), 1, 0);
	const uint32_t urgent = send(&t, URGENT);
	check("queues: ids count over all the priorities", "", next.id == held.id + 1 && urgent == next.id + 1, 1);
	const int ran = comes_to(&urgent_ran, 1);
	check("queues: an urgent buffer runs with another priority's held before it", "", (uint64_t)ran, 1);
	if (ran)
		sceKernelAprWaitCommandBuffer(urgent);
	sceKernelAprWaitCommandBuffer(urgent + 1000);   /* not issued: at once */
	pthread_create(&th[0], NULL, wait_for, &held);
	pthread_create(&th[1], NULL, wait_for, &next);
	check("queues: the waiters run", "", (uint64_t)(comes_to(&held.started, 1) && comes_to(&next.started, 1)), 1);
	usleep(30000);
	check("queues: the wait for a held buffer goes on after a later one ended", "", seen(&held.back), 0);
	check("queues: so does the wait for the one behind it", "", seen(&next.back), 0);
	check("queues: the next buffer of the same priority waits its turn", "", seen(&next_began), 0);
	check("queues: the held buffer is held", "", seen(&held_ran), 0);
	/* the buffer behind is made long by a second hold, so a wait that returns at the first end shows */
	__atomic_store_n(&go, 1, __ATOMIC_RELEASE);
	pthread_join(th[0], NULL);
	check("queues: a wait returns with its buffer run", "", held.was, 1);
	usleep(30000);
	check("queues: the wait behind goes on after the first one ended", "", seen(&next.back), 0);
	__atomic_store_n(&go_next, 1, __ATOMIC_RELEASE);
	pthread_join(th[1], NULL);
	check("queues: and returns with its own run", "", next.was, 1);

	/* a wait that only a buffer of another priority, submitted after it, satisfies */
	begin(&t);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(met), 1, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(met_ran), 1, 0);
	send(&t, BACKGROUND);
	begin(&t);
	sceAmprCommandBufferWriteAddress_04_00(&t.b, AT(met), 1, 0);
	send(&t, URGENT);
	check("queues: one priority's write lets another's wait go on", "", (uint64_t)comes_to(&met_ran, 1), 1);
	__atomic_store_n(&met, 1, __ATOMIC_RELEASE);

	/* two workers change one counter at the same time: no change is lost */
	static uint64_t start, total;
	begin(&t);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(start), 1, 0, 0);
	for (int i = 0; i < ADDS; i++)
		sceAmprCommandBufferWriteCounter_04_00(&t.b, 20, 1, 1, 4, 0);
	const uint32_t adds[2] = { send(&t, BACKGROUND), send(&t, URGENT) };
	__atomic_store_n(&start, 1, __ATOMIC_RELEASE);
	sceKernelAprWaitCommandBuffer(adds[0]);
	sceKernelAprWaitCommandBuffer(adds[1]);
	begin(&t);
	sceAmprCommandBufferWriteAddressFromCounter_04_00(&t.b, AT(total), 20, 0);
	sceKernelAprWaitCommandBuffer(send(&t, URGENT));
	check("queues: two priorities add to one counter", "", total, 2 * ADDS);

	/* one worker writes both halves of a pair alike, the other reads the pair: never two halves of
	 * different writes */
	static uint64_t pair[ADDS];
	__atomic_store_n(&start, 0, __ATOMIC_RELEASE);
	begin(&t);
	begin(&u);
	sceAmprCommandBufferWaitOnAddress_04_00(&t.b, AT(start), 1, 0, 0);
	sceAmprCommandBufferWaitOnAddress_04_00(&u.b, AT(start), 1, 0, 0);
	for (uint64_t i = 0; i < ADDS; i++) {
		sceAmprCommandBufferWriteCounter_04_00(&t.b, 22, 0, (i + 1) << 32 | (i + 1), 0, 0);
		sceAmprCommandBufferWriteAddressFromCounterPair_04_00(&u.b, AT(pair[i]), 22, 0);
	}
	const uint32_t both[2] = { send(&t, BACKGROUND), send(&u, URGENT) };
	__atomic_store_n(&start, 1, __ATOMIC_RELEASE);
	sceKernelAprWaitCommandBuffer(both[0]);
	sceKernelAprWaitCommandBuffer(both[1]);
	int torn = 0;
	for (int i = 0; i < ADDS; i++)
		torn += (uint32_t)pair[i] != pair[i] >> 32;
	check("queues: a pair of counters is read whole", "", (uint64_t)torn, 0);
}
#endif

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	alarm(120);
	char base[] = "/tmp/ariel-ampr-XXXXXX", app0[64], dir[80], cmd[80];
	if (!mkdtemp(base))
		return 1;
	snprintf(app0, sizeof app0, "%s/app0", base);
	snprintf(dir, sizeof dir, "%s/dir", app0);
	mkdir(app0, 0755);
	mkdir(dir, 0755);
	put(dir, "one.bin", "one");
	put(dir, "two.bin", "two two");
	snprintf(dir, sizeof dir, "%s/sce_sys", app0);
	mkdir(dir, 0755);
	put(dir, "param.json", "{\"titleId\": \"TEST00001\"}");       /* a title with parameters has a /data */
	snprintf(cmd, sizeof cmd, "%s/root", base);
	setenv("ARIEL_ROOT", cmd, 1);
	g_ariel.app0_dir = app0;

	unread_text();
	order();
	ranges();
	records();
	sizes();
	markers();
	marker_limit();
	memory();
	stops();
	paths();
#if !defined AMPR_MUTATION && !defined APR_QUEUE_MUTATION && (!defined APR_PATH_MUTATION || APR_PATH_MUTATION >= 8)
	char data[80];
	snprintf(data, sizeof data, "%s/root/data", base);
	files_behind_ids(app0, data);
#endif
#if !defined AMPR_MUTATION && !defined APR_PATH_MUTATION
	full_queue(app0);       /* its children first */
	queues();       /* last: a child made after it would have no worker threads */
#endif

	snprintf(cmd, sizeof cmd, "rm -rf %s", base);
	(void)!system(cmd);
	printf("[ampr] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
