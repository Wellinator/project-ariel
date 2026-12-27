// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: direct memory, allocation and mapping (research/libkernel-spec/
 * memory.md; sdk/PROPOSAL-title-loader.md option 4A as amended 2026-11-07).
 *
 * Allocation (sceKernelAllocateDirectMemory, ...Main): first fit over Ariel's table of direct
 * offsets in [search_start, min(search_end, the direct size)), aligned (0 = 16 KiB), 16 KiB pages;
 * EINVAL / EAGAIN as AnyPS5 6c1efc7 core/libs/prx/libkernel/DirectMemory/Export.cpp:238-248 and
 * MemoryPool.cpp:60-85 (Kyty 4733b7e Memory.cpp:587-648 checks fewer cases). The backing is one
 * pool addressed by offset (sdk/PROPOSAL-direct-memory-pool.md 2A, approved 2026-11-24), made at the
 * first allocation for the whole direct size: GTT (CPU-cached) for the low offsets as far as GTT has
 * room, VRAM for the rest. An allocation is only an offset range of it; a map is the pool's BO at
 * the offset; the range of a display buffer is moved to a VRAM BO of its own when the buffer is
 * registered (an overlay of the offset space; sdk/PROPOSAL-direct-memory-placement.md A; the
 * sources give memory_type values no semantics, so every type is treated alike and the value is
 * logged; libkernel-spec/memory-model.md open question).
 *
 * Mapping (sceKernelMapDirectMemory, ...Named): the address is fixed (flag 0x10; with 0x80 an
 * occupied range is ENOMEM), at or above a hint, or first fit upward from 0x200000000 below
 * 0xFC00000000, skipping the hole [0x7FFFFC000, 0x1000000000) (AnyPS5
 * core/libs/prx/libc/src/GuestArena.cpp:50-58, 96-101, 376-391; DirectMemory.cpp:928-940,
 * 1157-1200). Each pool BO (or overlay) the offset range covers is mapped at its place for the CPU (mmap of the
 * BO's offset, MAP_FIXED_NOREPLACE unless replacing) and for the GPU (the same VA, reserved in
 * libdrm's VA manager so the SDK's heaps never land on it): the step-1 form
 * (tests/loader/README/steps-1-3.md). Protection to the host: any of PS5_PROT_READS read,
 * any of PS5_PROT_WRITES write; CPU execute (4) on direct memory is EINVAL (DirectMemory.cpp:1164-1168).
 * The GPU mapping is made whatever the GPU bits (libkernel-spec/memory-map.md: "mapping always is simpler and
 * harmless").
 *
 * Reservations (sceKernelReserveVirtualRange, libkernel-spec/memory-ranges.md): address space with no memory, placed as a
 * map is; a PROT_NONE MAP_NORESERVE mapping plus the same range in libdrm's VA manager. A later map
 * whose address lies inside a reservation lands there as fixed, over the reservation's pages
 * (AnyPS5 DirectMemory.cpp:1157-1160, 1624-1651); automatic placement skips reservations.
 *
 * Errors are SCE codes: 0x80020000 | the FreeBSD errno (research/III-libkernel-spec.md,
 * conventions): EINVAL 22, ENOMEM 12, EAGAIN 35.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>

#include "ariel/device.h"
#include "agc_private.h"
#include "process.h"
#include "kd_blocks.h"

#define PS5_PAGE       (16ull << 10)
#define CHUNK           (512ull << 20)
#define SCE_EINVAL      0x80020016
#define SCE_ENOMEM      0x8002000c
#define SCE_EAGAIN      0x80020023
/* a title's protection bits (research/clean-room/kernel_direct.md, the types section): the first four are
 * also in Kyty's accepted values; 0x100 and 0x200 are known from one emulator alone (rank 6), their meaning
 * not known, and counted as a read and a write with the others (section 4, decision 2) */
#define PS5_PROT_CPU_READ   0x001
#define PS5_PROT_CPU_WRITE  0x002
#define PS5_PROT_GPU_READ   0x010
#define PS5_PROT_GPU_WRITE  0x020
#define PS5_PROT_READ_100   0x100
#define PS5_PROT_WRITE_200  0x200
#define PS5_PROT_READS      (PS5_PROT_CPU_READ | PS5_PROT_GPU_READ | PS5_PROT_READ_100)
#define PS5_PROT_WRITES     (PS5_PROT_CPU_WRITE | PS5_PROT_GPU_WRITE | PS5_PROT_WRITE_200)

#define ARENA_START     0x200000000ull
#define ARENA_END       0xFC00000000ull
#define HOLE_START      0x7FFFFC000ull
#define HOLE_END        0x1000000000ull
/* Ariel's tables, not console limits: the sources keep these records in containers that grow
 * (AnyPS5 6c1efc7 DirectMemory.cpp:546-552 std::map; Kyty 4733b7e Memory.cpp:59, 91 Vector). Title D
 * held 16,075 allocations and 16,384 mapping records (64 KiB and 16 KiB pieces, 1,788 MiB mapped)
 * when the tables of 16,384 filled (run of 2026-11-23). 65,536 mapping records: above the host's
 * limit on a process's mappings (vm.max_map_count 65,530 on the board; a direct record is one host
 * mapping), so the host refuses first, by name with its errno (map_piece). 65,536 allocations: the
 * same count, 4 times what title D held with 56 % of its direct memory allocated. The arrays are
 * zero pages until used (about 17 MiB at most: the allocations' tree nodes 5 MiB, 80 bytes each,
 * kd_blocks.h; the mapping records 12 MiB, 192 bytes each with this file's fields, kd_maps.h; since
 * S5 choose_va keeps no list of the records, only the few other ranges). A full table is said by
 * name. */
#define MAX_BLOCKS      262144
#define MAX_MAPS        1048576
/* The pool's BOs: one per heap unless a heap's part is larger than one BO may be (pool_part); the
 * overlays: one per display buffer moved to VRAM (titles register a few) */
#define MAX_POOL_BOS    16
#define MAX_OVERLAYS    64
#define POOL_ALIGN      ARIEL_DIRECT_ALIGN   /* the BOs' phys_alignment (new_bo); the pool's edges and overlays */

/* One BO of the pool: it backs the direct offsets [off, off + size). The pool is made once and
 * its BOs live until the process ends (Ariel has no teardown of direct memory). 'cpu': the BO's
 * whole CPU view for clearing reused pages, made at its first clear and kept (pool_zero_reused). */
struct pool_bo {
	amdgpu_bo_handle bo;
	uint64_t off, size, mmap_off;
	bool vram;
	uint8_t *cpu;
};
static struct pool_bo g_pool[MAX_POOL_BOS];
static unsigned g_npool;
/* One bit per 16 KiB page of the pool: set once the page has been allocated (pool_zero_reused) */
static uint64_t *g_used;

/* A range of the offset space moved to a VRAM BO of its own (a display buffer's registration,
 * ariel_direct_to_vram): every view of those offsets, present or later, maps it, not the pool. It
 * goes when none of its offsets is allocated any more (release_direct). */
struct overlay {
	amdgpu_bo_handle bo;
	uint64_t off, size, mmap_off;
	uint8_t *cpu;               /* its clearing view, as a pool BO's; unmapped before the BO is freed */
};
static struct overlay g_ovl[MAX_OVERLAYS];
static unsigned g_novl;

/* One (pool BO or overlay) range mapped at va: a record of kd_maps.h (S4 of the churn work,
 * sdk/PROPOSAL-direct-memory-pool.md note of 2026-12-03), which holds va, len, the direct flag and
 * offset, and the serial (what sceKernelVirtualQuery reports: one map call may make several pieces,
 * one serial, one ring); this file's own fields: vh, libdrm's reservation of [va, va + len), or
 * NULL; cut, a part of a larger GPU VM mapping (cut_map), it leaves by CLEAR; image, a loaded
 * module's image (ariel_gpu_image), always-valid, as direct */
#define KMR_EXTRA \
	amdgpu_va_handle vh; \
	amdgpu_bo_handle bo; \
	uint64_t bo_off; \
	int ps5_prot, type; \
	bool cut; \
	bool image;
#include "kd_maps.h"
static unsigned g_serial;

/* One lock for every table here (blocks, mappings, reservations, names, the flexible budget):
 * the title's threads allocate and map at the same time (20261107-200635-system: two concurrent
 * allocations gave one block wrong bounds). Each public function takes it first; it is released on
 * any return (the cleanup attribute). Recursive, so a public function may call another. */
static pthread_mutex_t g_mem = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
/* g_tbl: the table of mappings (g_maps) while it changes, and ariel_gpu_range's lookup in it. A
 * writer holds g_mem too (taken first, g_mem then g_tbl, never the other way) and holds g_tbl only
 * around the change itself (a record linked, removed, cut, joining the direct-view tree, its BO or
 * image flag set): not during a clear of reused pages or a kernel call. So the submission's
 * address checks (about 500,000 a second in title E's world, run run-20261205-walk3) no longer wait
 * for the memory calls, which held g_mem up to 659 ms a second (research/title-e-movement-drops/churn-and-lock.md).
 * The PS5 takes no such lock per address: its CP reads the addresses when it gets to them. Every
 * other reader of g_maps holds g_mem, which excludes the writers. */
static pthread_mutex_t g_tbl = PTHREAD_MUTEX_INITIALIZER;
static void tbl_lock(void) { pthread_mutex_lock(&g_tbl); }
static void tbl_unlock(void) { pthread_mutex_unlock(&g_tbl); }
/* a writer's hold (under g_mem) */
#if KMEM_TBL_MUTATION == 2              /* control (make check): the writers do not take g_tbl */
static void tbl_wlock(void) {}
static void tbl_wunlock(void) {}
#else
static void tbl_wlock(void) { tbl_lock(); }
static void tbl_wunlock(void) { tbl_unlock(); }
#endif
/* ariel_gpu_range's waits for g_tbl (TSC ticks), summed into the aggregate line and emptied there:
 * atomics, as the checks do not hold g_mem */
static uint64_t g_gpu_wait, g_gpu_calls, g_gpu_wait_max, g_gpu_slow;
static uint64_t g_clear_after_ticks;    /* clear_after's memsets, outside g_mem (atomic) */
#ifdef KMEM_TEST_HOOKS
uint64_t ariel_direct_test_gpu_slow(void) { return __atomic_load_n(&g_gpu_slow, __ATOMIC_RELAXED); }
#endif


/* The allocations: an ordered tree of blocks (kd_blocks.h, S3 of the churn work,
 * sdk/PROPOSAL-direct-memory-pool.md note of 2026-12-03), its nodes from a fixed pool of MAX_BLOCKS */
_Static_assert(sizeof(struct kdb_block) == 80, "the pool's size in the comment above MAX_BLOCKS");
static struct kdb_block g_block_pool[MAX_BLOCKS];
static struct kdb_table g_blocks = { .pool = g_block_pool, .cap = MAX_BLOCKS };
/* The mapping records: a fixed pool of MAX_MAPS in the trees of kd_maps.h (by address, by direct
 * offset, and the ring of each map call) */
_Static_assert(sizeof(struct kmr_rec) == 192, "the pool's size in the comment above MAX_BLOCKS");
static struct kmr_rec g_map_pool[MAX_MAPS];
static struct kmr_table g_maps = { .pool = g_map_pool, .cap = MAX_MAPS };
/* the records a call collects before it changes the trees (under g_mem) */
static struct kmr_rec *g_mscratch[MAX_MAPS];
static unsigned g_nresv;                /* the reservations' count (their table: below) */

/* ---- the memory log and the phase timers (sdk/PROPOSAL-direct-memory-pool.md, note of 2026-12-02) ----
 *
 * Titles D and E allocate, map, release and reserve direct memory thousands of times a second (title
 * E: ~179,000 of each kind in one session, 5,000-8,000 a second in bursts), and every call printed
 * one line: a write(2) under g_mem, which the GPU submission worker also takes (stdout is line-
 * buffered, ariel_run.c). Two rules here:
 *  - The lines written under g_mem are formatted into g_out and written once the outermost MEM_LOCK
 *    is released (mem_unlock), in their order. Every printf of this file goes through mem_print
 *    (the macro below): written at once by a thread that does not hold g_mem through MEM_LOCK, kept
 *    by the one that does. g_mem's holder is known by g_mem_owner (no thread-local variable:
 *    ariel-run may have only one, make check's TLS rule). The order holds per thread only: another
 *    thread's line may come between the holder's lines and their write. Exceptions to "after the
 *    unlock": ariel_direct_quarantine_drain takes g_mem without MEM_LOCK, so its lines (the
 *    quarantine's) are written at once, under the lock; prints of other files made
 *    under g_mem (agc_submit.c's, called from here) are written at once too, before the kept lines.
 *  - A stop or a fault on the holding thread writes the kept lines first: ariel_stop below (a stop
 *    of this file) and trap.c's handlers through ariel_direct_log_flush_signal (async-signal safe:
 *    write(2), no lock, no stdio). Limits: only the holder's own stop or fault writes them (another
 *    thread's write could tear a line being formatted), so a stop or fault on another thread while
 *    a holder has lines kept drops those (2 KiB at most); when the summary finds g_mem busy (a
 *    holder parked for good) the holder's kept lines are lost with the skipped report; and those
 *    exits print no last aggregate line nor the phase table (ariel_direct_report is the summary's
 *    only).
 *  - A routine success line (MEM_LINE) is printed for the first MEM_LOG_FIRST calls of its kind,
 *    then only counted; one aggregate line a second sums them (mem_tick, checked at the end of a
 *    timed call, so a second with no call prints nothing), and the last one at the run's end
 *    (ariel_direct_report). Errors, refusals, ENOMEM / EAGAIN, overlay frees, quarantine, stop and
 *    table-full lines are never capped. ARIEL_MEMORY_LOG=all prints every routine line. The
 *    aggregate's tail (mem_aggregate): t= since the process started (the time base of videoout.c's
 *    flips in each 5 s), the timed calls' wait for g_mem in the window (in all, the longest, the
 *    three threads that waited longest) and the time they held it by phase, then the wait of the
 *    submission's address checks (ariel_gpu_range: one per address a command buffer names, on the
 *    submitting thread), so a frame-rate dip can be set against the lock second by second.
 * The phase timers: each timed call (MEM_OP) charges its TSC ticks to the phase it is in (ph_to:
 * one rdtsc per switch, no system call), the lock's wait included; the rate to microseconds is
 * calibrated against CLOCK_MONOTONIC over the run, from the first timed call to the report (no
 * sleep), the same base the aggregate's second is read from. */
static unsigned g_mem_depth;            /* MEM_LOCK nesting of g_mem's holder */
static pthread_t g_mem_owner;           /* the holder through MEM_LOCK (atomic), 0 when none */
static char g_out[2048];                /* its lines, written after the outermost unlock */
static size_t g_nout;
static int g_out_kind = -1;             /* the timed call whose lines g_out holds (its write's time) */

enum mem_kind { MK_ALLOC, MK_MAP, MK_RELEASE, MK_RESERVE, MK_MUNMAP, MK_N };
enum mem_phase { PH_LOCK, PH_LOOKUP, PH_CLEAR, PH_KERNEL, PH_LOG, PH_REST, PH_N };
static struct {
	uint64_t calls, switches, ticks[PH_N];
	uint64_t write_ticks;           /* the log's write after the unlock (atomic: outside g_mem) */
} g_ph[MK_N];
static int g_op = -1;                   /* the kind of the timed call running (outermost), or -1 */
static int g_phase;
static uint64_t g_phase_t;

static bool mem_mine(void)
{
	return pthread_equal(__atomic_load_n(&g_mem_owner, __ATOMIC_RELAXED), pthread_self());
}

/* g_out written now (g_mem held through MEM_LOCK): before a stop, or when it is full */
static void mem_flush_locked(void)
{
	size_t n = g_nout;
#if KMEM_FLUSH_MUTATION != 1            /* control (make check): the kept lines not dropped, written twice */
	g_nout = 0;
#endif
	if (n)
		fwrite(g_out, 1, n, stdout);
}

#ifdef KMEM_TEST_HOOKS
/* test_kmem: called once by the next kept line between its formatting and its append, as a raised
 * exception's handler would run there and print under the same lock (13r) */
static void (*g_test_reenter)(void);
void ariel_direct_test_reenter(void (*fn)(void)) { g_test_reenter = fn; }
size_t ariel_direct_test_kept(void) { return g_nout; }   /* under the lock (13r) */
bool ariel_direct_test_held(void) { return mem_mine(); }  /* this thread holds g_mem (13d) */
/* 13r's bound scenario: a count past the buffer brought back inside it, so that the control (m12)
 * reaches its checks instead of copying past g_out at the unlock; a no-op otherwise */
void ariel_direct_test_clamp(void)
{
	if (g_nout > sizeof g_out)
		g_nout = sizeof g_out;
}
static void test_reenter(void)
{
	void (*fn)(void) = g_test_reenter;
	g_test_reenter = NULL;
	if (fn)
		fn();
}
#else
static void test_reenter(void) {}
#endif

static void mem_print(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void mem_print(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
#if KMEM_PRINT_MUTATION == 1            /* control (make check): every line written at once */
	if (true) {
#else
	if (!mem_mine()) {
#endif
		vprintf(fmt, ap);
		va_end(ap);
		return;
	}
	/* Formatted on the stack first, then appended if it fits: g_nout never passes sizeof g_out,
	 * even if a print under the same lock comes in between (the lock is recursive; a raised
	 * exception is deferred while it is held, mem_lock, but this does not rely on it). A line
	 * longer than the stack buffer, or one that no longer fits, goes after the kept ones. */
	va_list again;
	va_copy(again, ap);
#if KMEM_PRINT_MUTATION == 2            /* control (make check): formatted in place, the count added after */
	size_t at0 = g_nout;
	test_reenter();
	int n = vsnprintf(g_out + at0, sizeof g_out - at0, fmt, ap);
	if (n >= 0 && (size_t)n < sizeof g_out - at0) {
		g_nout += (size_t)n;
	} else {
		mem_flush_locked();
		vprintf(fmt, again);
	}
#else
	char line[512];
	int n = vsnprintf(line, sizeof line, fmt, ap);
	test_reenter();
	size_t at = g_nout;
	if (n >= 0 && (size_t)n < sizeof line && (size_t)n <= sizeof g_out - at) {
		memcpy(g_out + at, line, (size_t)n);
		g_nout = at + (size_t)n;
	} else if (n >= 0 && (size_t)n < sizeof line) {
		mem_flush_locked();
		fwrite(line, 1, (size_t)n, stdout);
	} else {
		mem_flush_locked();
		vprintf(fmt, again);
	}
#endif
	va_end(again);
	va_end(ap);
}

#if KMEM_DEFER_MUTATION == 2            /* control (make check): the raise delivered before the unlock */
#define DEFER_END_FIRST() ariel_defer_end()
#define DEFER_END_LAST()
#else
#define DEFER_END_FIRST()
#define DEFER_END_LAST() ariel_defer_end()
#endif

static void mem_unlock(int *unused)
{
	(void)unused;
	DEFER_END_FIRST();
	if (--g_mem_depth || !g_nout) {
		if (!g_mem_depth) {
			g_out_kind = -1;
			__atomic_store_n(&g_mem_owner, (pthread_t)0, __ATOMIC_RELAXED);
		}
		pthread_mutex_unlock(&g_mem);
		DEFER_END_LAST();
		return;
	}
	char out[sizeof g_out];
	size_t n = g_nout;
	int kind = g_out_kind;
	memcpy(out, g_out, n);
	g_nout = 0, g_out_kind = -1;
	__atomic_store_n(&g_mem_owner, (pthread_t)0, __ATOMIC_RELAXED);
	pthread_mutex_unlock(&g_mem);
	uint64_t t = __builtin_ia32_rdtsc();
	fwrite(out, 1, n, stdout);
	if (kind >= 0)
		__atomic_fetch_add(&g_ph[kind].write_ticks, __builtin_ia32_rdtsc() - t, __ATOMIC_RELAXED);
	DEFER_END_LAST();
}

/* A raised exception (SIGUSR1, kernel_exception.c) is deferred while g_mem is held, as for every
 * lock of Ariel's (process.h ariel_defer_begin/end): the title's handler would run on the holder
 * inside a memory call and could park there, or call back in under the same recursive lock. It is
 * delivered at the end of the deferral, after the unlock and the kept lines' write. The cost: a
 * thread-pointer read and two stores a lock. */
static void mem_lock(void)
{
#if KMEM_DEFER_MUTATION != 1            /* control (make check): no deferral */
	ariel_defer_begin();
#endif
	pthread_mutex_lock(&g_mem);
	if (!g_mem_depth++)
		__atomic_store_n(&g_mem_owner, pthread_self(), __ATOMIC_RELAXED);
}
#define MEM_LOCK() mem_lock(); int mem_guard_ __attribute__((cleanup(mem_unlock), unused)) = 0

#define printf(...) mem_print(__VA_ARGS__)
/* a stop under g_mem prints the lines kept before it first */
#define ariel_stop(why) (mem_mine() ? mem_flush_locked() : (void)0, ariel_stop(why))

/* trap.c, at a fault or a stop: the kept lines of the calling thread, if it holds g_mem, written with
 * write(2) and dropped from g_out; nothing else (no lock, no stdio: async-signal safe; pthread_self
 * is a read of the thread pointer in glibc, though POSIX does not list it). A line being formatted
 * when the fault came is not in g_nout yet and is left out. */
void ariel_direct_log_flush_signal(void)
{
#if KMEM_FLUSH_MUTATION != 2            /* control (make check): any thread's call writes */
	if (!mem_mine())
		return;
#endif
	size_t n = g_nout;
	g_nout = 0;
	for (size_t at = 0; at < n;) {
		ssize_t w = write(1, g_out + at, n - at);
		if (w <= 0)
			break;
		at += (size_t)w;
	}
}

#ifdef KMEM_TEST_HOOKS
/* test_kmem only: g_mem taken through MEM_LOCK, `lines` numbered lines printed under it (kept), then
 * fn called still holding it (it may call this again: nested) */
void ariel_direct_test_locked(unsigned lines, unsigned tag, void (*fn)(void))
{
	MEM_LOCK();
	for (unsigned i = 0; i < lines; i++)
		printf("[memory] test %u: line %u of %u, kept under the memory lock until the outermost unlock "
		       "(padding to about a hundred bytes)\n", tag, i + 1, lines);
	if (fn)
		fn();
}
/* test_kmem only: fn called holding g_tbl (and not g_mem) */
void ariel_direct_test_tbl_locked(void (*fn)(void))
{
	tbl_lock();
	fn();
	tbl_unlock();
}
#endif

/* the timed call's phase becomes p; the one it was in is returned (for ph_to(old) after) */
static int ph_to(int p)
{
	if (g_op < 0)
		return p;
	uint64_t t = __builtin_ia32_rdtsc();
	int old = g_phase;
	g_ph[g_op].ticks[old] += t - g_phase_t;
	g_ph[g_op].switches++;
	g_phase = p, g_phase_t = t;
	return old;
}
/* stmt in phase p, the phase before it resumed after */
#define PH(p, stmt) do { int ph_old_ = ph_to(p); stmt; ph_to(ph_old_); } while (0)

/* the log rule's figures, under g_mem */
#define MEM_LOG_FIRST 256
static const char *const k_kind[MK_N] = { "allocate", "map", "release", "reserve", "munmap" };
static int g_log_all = -1;              /* ARIEL_MEMORY_LOG=all, read at the first line */
static uint64_t g_lines[MK_N];          /* routine lines of each kind so far, printed or counted */
static struct {
	uint64_t n[MK_N], bytes, cut, over_map, over_resv;
	uint64_t wait_max;              /* the longest wait for g_mem of one timed call (ticks) */
	uint64_t other_wait, other_calls; /* the threads past MEM_THREADS */
	uint64_t ph[PH_N];              /* the phases' ticks summed over the kinds at the window's start */
} g_win;                                /* the calls since the last aggregate line */
/* The lock's wait in the window by thread, for the aggregate line (the timed calls only: g_mem's
 * other takers, MEM_LOCK without MEM_OP and the quarantine's trylock, are not in it; of those,
 * ariel_gpu_range, which takes g_tbl and not g_mem, is summed apart: g_gpu_wait). Emptied with each aggregate; a thread's name is read at its first call of a window (a
 * title names its threads after creating them, pthread_thread.c). Under g_mem. */
#define MEM_THREADS 32
static struct {
	pthread_t id;
	char name[16];                  /* the kernel's comm: 15 characters and the NUL */
	uint64_t wait, calls;
} g_thr[MEM_THREADS];
static unsigned g_nthr;
static uint64_t g_t0_ns;                /* the process's start (a constructor): the lines' t= */
__attribute__((constructor)) static void mem_clock_start(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	g_t0_ns = (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static uint64_t g_base_tsc, g_base_ns;  /* the first timed call: the calibration's base */
static uint64_t g_win_ns, g_next_tsc;   /* the window's start; the TSC at which the clock is read next */
static double g_tick_ns;                /* TSC ticks per ns, base to the last clock read */

static uint64_t mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* whether this routine line is printed: the first MEM_LOG_FIRST of its kind (all with
 * ARIEL_MEMORY_LOG=all); the line after them says the rest are counted */
static bool mem_routine(enum mem_kind k)
{
	if (g_log_all < 0) {
		const char *e = getenv("ARIEL_MEMORY_LOG");
		g_log_all = e && !strcmp(e, "all");
	}
	uint64_t nth = g_lines[k]++;
#if KMEM_LOG_MUTATION == 1              /* control (make check): no cap */
	(void)nth, (void)k_kind;
	return true;
#else
	if (g_log_all || nth < MEM_LOG_FIRST)
		return true;
	if (nth == MEM_LOG_FIRST)
		printf("[memory] %u %s lines printed, the rest only counted: one line a second sums them "
		       "(ARIEL_MEMORY_LOG=all prints each)\n", MEM_LOG_FIRST, k_kind[k]);
	return false;
#endif
}
/* a routine success line of kind k (under g_mem), its formatting timed as the log */
#define MEM_LINE(k, ...) do { if (mem_routine(k)) PH(PH_LOG, printf(__VA_ARGS__)); } while (0)

/* a timed call's wait for g_mem (ticks), charged to the window and to its thread */
static void mem_thread_wait(uint64_t w)
{
#if KMEM_LOG_MUTATION == 3              /* control (make check): the wait not charged */
	w = 0;
#endif
	if (w > g_win.wait_max)
		g_win.wait_max = w;
	pthread_t self = pthread_self();
	unsigned i = 0;
	while (i < g_nthr && !pthread_equal(g_thr[i].id, self))
		i++;
	if (i == g_nthr) {
		if (g_nthr == MEM_THREADS) {
			g_win.other_wait += w, g_win.other_calls++;
			return;
		}
		g_thr[g_nthr].id = self, g_thr[g_nthr].wait = g_thr[g_nthr].calls = 0;
		if (pthread_getname_np(self, g_thr[g_nthr].name, sizeof g_thr[g_nthr].name))
			strcpy(g_thr[g_nthr].name, "?");
		g_nthr++;
	}
	g_thr[i].wait += w, g_thr[i].calls++;
}

/* the aggregate line of the calls since the window began (none: nothing printed), into g_out; ns is
 * CLOCK_MONOTONIC now. Its tail: the window's end since the process started, the timed calls' wait
 * for g_mem (in all, the longest, the three threads that waited longest), the time they held it
 * by phase, the allocations' clears made after the unlock (clear_after) and ariel_gpu_range's wait (in all, its calls, the longest), in ms at the TSC's rate (g_tick_ns; measured here when no tick has yet) */
static void mem_aggregate(const char *span, uint64_t ns)
{
	/* the GPU range checks' figures since the last line, emptied whether or not a line is printed,
	 * as the window's own (g_win); g_gpu_slow runs on (the test reads it), its start kept here */
	static uint64_t gs0;
	uint64_t gw = __atomic_exchange_n(&g_gpu_wait, 0, __ATOMIC_RELAXED);
	uint64_t ca = __atomic_exchange_n(&g_clear_after_ticks, 0, __ATOMIC_RELAXED);
	uint64_t gn = __atomic_exchange_n(&g_gpu_calls, 0, __ATOMIC_RELAXED);
	uint64_t gm = __atomic_exchange_n(&g_gpu_wait_max, 0, __ATOMIC_RELAXED);
	uint64_t gs = __atomic_load_n(&g_gpu_slow, __ATOMIC_RELAXED);
	uint64_t any = 0, ph[PH_N] = { 0 };
	for (unsigned k = 0; k < MK_N; k++)
		any |= g_win.n[k];
	for (unsigned k = 0; k < MK_N; k++)
		for (unsigned p = 0; p < PH_N; p++)
			ph[p] += g_ph[k].ticks[p];
	if (any) {
		char tail[768];
		int n = snprintf(tail, sizeof tail, "; t=%.1f s", (double)(ns - g_t0_ns) / 1e9);
		double r = g_tick_ns;
		if (!(r > 0) && g_base_ns && ns > g_base_ns)
			r = (double)(__builtin_ia32_rdtsc() - g_base_tsc) / (double)(ns - g_base_ns);
		if (r > 0) {
			double ms = r * 1e6;
			uint64_t wait = g_win.other_wait, calls = g_win.other_calls;
			for (unsigned i = 0; i < g_nthr; i++)
				wait += g_thr[i].wait, calls += g_thr[i].calls;
			n += snprintf(tail + n, sizeof tail - (size_t)n, "; lock wait %.1f ms over %" PRIu64 " call(s), the "
				      "longest %.2f ms", (double)wait / ms, calls, (double)g_win.wait_max / ms);
			bool used[MEM_THREADS] = { 0 };
			unsigned shown = 0;
			for (; shown < 3; shown++) {
				int b = -1;
				for (unsigned i = 0; i < g_nthr; i++)
					if (!used[i] && g_thr[i].wait && (b < 0 || g_thr[i].wait > g_thr[b].wait))
						b = (int)i;
				if (b < 0)
					break;
				used[b] = true;
				n += snprintf(tail + n, sizeof tail - (size_t)n, "%s%s %.1f ms / %" PRIu64, shown ? ", " : " (by thread: ",
					      g_thr[b].name, (double)g_thr[b].wait / ms, g_thr[b].calls);
			}
			if (shown)
				n += snprintf(tail + n, sizeof tail - (size_t)n, "; %u thread(s) called%s)", g_nthr,
					      g_win.other_calls ? " and more past the table" : "");
			double d[PH_N];
			for (unsigned p = 0; p < PH_N; p++)
				d[p] = (double)(ph[p] - g_win.ph[p]) / ms;
			n += snprintf(tail + n, sizeof tail - (size_t)n, "; held %.1f ms (lookups %.1f, clear %.1f, kernel %.1f, "
				      "log %.1f, rest %.1f); clear after the unlock %.1f ms",
				      d[PH_LOOKUP] + d[PH_CLEAR] + d[PH_KERNEL] + d[PH_LOG] + d[PH_REST],
				      d[PH_LOOKUP], d[PH_CLEAR], d[PH_KERNEL], d[PH_LOG], d[PH_REST], (double)ca / ms);
			snprintf(tail + n, sizeof tail - (size_t)n, "; GPU range checks waited %.1f ms over %" PRIu64 " call(s), "
				 "the longest check %.2f ms, %" PRIu64 " asked again under the lock", (double)gw / ms, gn,
				 (double)gm / ms, gs - gs0);
		}
		printf("[memory] %s: %" PRIu64 " allocate (%.1f MiB), %" PRIu64 " map (%" PRIu64 " over memory in use), %" PRIu64
		       " release (%" PRIu64 " cut), %" PRIu64 " reserve (%" PRIu64 " over memory in use), %" PRIu64
		       " munmap; live %u blocks / %u mappings / %u reservations%s\n", span, g_win.n[MK_ALLOC],
		       g_win.bytes / 1048576.0, g_win.n[MK_MAP], g_win.over_map, g_win.n[MK_RELEASE], g_win.cut,
		       g_win.n[MK_RESERVE], g_win.over_resv, g_win.n[MK_MUNMAP], g_blocks.n, g_maps.n, g_nresv, tail);
	}
	gs0 = gs;
	memset(&g_win, 0, sizeof g_win);
	memcpy(g_win.ph, ph, sizeof ph);
	g_nthr = 0;
}

/* at the end of a timed call: the clock is read when the TSC says a second may have passed (and
 * once early, to fix the rate), and the aggregate line goes out when it has */
static void mem_tick(uint64_t tsc)
{
	if (tsc < g_next_tsc)
		return;
	uint64_t ns = mono_ns();
	if (!g_base_ns) {
		g_base_ns = g_win_ns = ns, g_base_tsc = tsc;
		g_next_tsc = tsc + 1000000;     /* well under a millisecond at any rate: the rate's first read */
		return;
	}
	if (ns > g_base_ns)
		g_tick_ns = (double)(tsc - g_base_tsc) / (double)(ns - g_base_ns);
	if (ns - g_win_ns >= 1000000000u) {
		char span[32];
		snprintf(span, sizeof span, "%" PRIu64 " s", (ns - g_win_ns) / 1000000000u);
		mem_aggregate(span, ns);
		g_win_ns = ns;
	}
	uint64_t left = g_win_ns + 1000000000u - ns, wait = (uint64_t)((double)left * g_tick_ns);
	g_next_tsc = tsc + (wait > 100000 ? wait : 100000);
}

/* a timed call begins (g_mem just taken, t0 the TSC before the lock): kind, or -1 when nested */
static int mem_op_begin(int kind, uint64_t t0)
{
	if (g_op >= 0)
		return -1;
	uint64_t t = __builtin_ia32_rdtsc();
	g_op = kind, g_phase = PH_REST, g_phase_t = t;
	g_ph[kind].calls++;
	g_ph[kind].ticks[PH_LOCK] += t - t0;
	mem_thread_wait(t - t0);
	return kind;
}

static void mem_op_end(int *kind)
{
	if (*kind < 0)
		return;
	uint64_t t = __builtin_ia32_rdtsc();
	g_ph[*kind].ticks[g_phase] += t - g_phase_t;
	g_op = -1;
	g_out_kind = *kind;
	mem_tick(t);
}
/* MEM_LOCK for a timed call of kind k; its end (before the unlock: declared after it) charges the
 * last phase */
#define MEM_OP(k) \
	uint64_t mem_t0_ = __builtin_ia32_rdtsc(); \
	MEM_LOCK(); \
	int mem_op_ __attribute__((cleanup(mem_op_end), unused)) = mem_op_begin(k, mem_t0_)

/* The record holding at, or NULL (under g_mem): the VA tree's lookup, O(log n) (kd_maps.h). The
 * sources keep the records in a map ordered by address (AnyPS5 6c1efc7 DirectMemory.cpp:546-552
 * std::map); a scan of the records for each address cost title D's menu ~10 ms of CPU per command
 * buffer (sceAgcDriverSubmitDcb checks each address it reads, ariel_gpu_range, over ~16,000
 * records; run p1 2026-11-25), and the qsorted index that replaced the scan was rebuilt, O(n log n),
 * by the first lookup after any change. The records never overlap (maps_overlap, arena_free,
 * cut_map; a fixed flexible map inside a reservation unmaps what it covers since S4a), so the one
 * record holding an address is unique. */
static struct kmr_rec *map_at(uint64_t at)
{
	return kmr_holding(&g_maps, at);
}

#define MAX_RESV        1024
struct reservation {
	uint64_t va, len;
	amdgpu_va_handle vh;        /* libdrm's reservation, or NULL */
};
static struct reservation g_resv[MAX_RESV];

/* the reservation holding all of [va, va + len), or NULL */
static const struct reservation *resv_holding(uint64_t va, uint64_t len)
{
	for (unsigned i = 0; i < g_nresv; i++)
		if (va >= g_resv[i].va && va + len <= g_resv[i].va + g_resv[i].len)
			return &g_resv[i];
	return NULL;
}

static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

/* ---- allocation ---- */

/* one BO of sz bytes in VRAM (CPU_ACCESS_REQUIRED) or in GTT (CPU-cached: no CPU_GTT_USWC), with
 * `extra` creation flags added (0 but for the display move, ariel_direct_to_vram), and its CPU mmap
 * offset; 0, or -1 with no BO left behind */
static int new_bo(uint64_t sz, bool vram, uint64_t extra, amdgpu_bo_handle *bo, uint64_t *mmap_off)
{
	struct ariel_device *d = g_ariel.dev;
	struct amdgpu_bo_alloc_request req = {
		.alloc_size = sz, .phys_alignment = 64 << 10,
		.preferred_heap = vram ? AMDGPU_GEM_DOMAIN_VRAM : AMDGPU_GEM_DOMAIN_GTT,
		.flags = AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | (vram ? AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED : 0) | extra,
	};
	if (amdgpu_bo_alloc(d->dev, &req, bo))
		return -1;
	uint32_t h;
	union drm_amdgpu_gem_mmap mm = { 0 };
	if (amdgpu_bo_export(*bo, amdgpu_bo_handle_type_kms, &h))
		goto fail;
	mm.in.handle = h;
	if (drmCommandWriteRead(amdgpu_device_get_fd(d->dev), DRM_AMDGPU_GEM_MMAP, &mm, sizeof mm))
		goto fail;
	*mmap_off = mm.out.addr_ptr;
	return 0;
fail:
	amdgpu_bo_free(*bo);
	*bo = NULL;
	return -1;
}

/* The pool's placement: Ariel counts, because the kernel refuses no creation
 * (sdk/PROPOSAL-direct-memory-placement.md, the amendment of 2026-11-23, 1A; linux v6.18.62).
 * Ariel's direct BOs are VM_ALWAYS_VALID: over the GTT manager's size a creation succeeds by putting
 * another BO of the same VM out of GTT, and every later submission of that VM is refused with -12
 * (title D, 2026-11-23; the amendment's Facts). A VRAM BO made with VRAM full is not refused
 * either: the create ioctl tries again without CPU_ACCESS_REQUIRED, then in GTT
 * (amdgpu_gem.c:474-483; amdgpu_object.c:682-686 allows a user's VRAM BO in GTT), which is the
 * same overflow by another door. So both heaps are asked once, when the pool is made, with
 * AMDGPU_INFO_MEMORY (amdgpu_kms.c:803-834): heap_usage is the manager's usage for the whole device
 * (the launcher's BOs, the module images, the SDK's heaps and userptr BOs count in it),
 * usable_heap_size the heap less its pinned part.
 *   GTT part:  the room gtt.usable_heap_size - the flexible budget - gtt.heap_usage, rounded down
 *              to 64 KiB, and no more than the direct size
 *   VRAM part: the rest; vram.heap_usage + it <= vram.usable_heap_size, and the same for
 *              cpu_accessible_vram (the BOs are CPU_ACCESS_REQUIRED)
 * The GTT margin is the flexible budget (448 MiB unless the title configures another): a flexible
 * mapping with GPU bits is a userptr BO, a GTT user that can still come after the pool, and the
 * budget bounds them all. A GTT BO takes all its pages when it is created (ttm_bo.c:136-148): the
 * whole pool is the title's from its first allocation (sdk/PROPOSAL-direct-memory-pool.md 2A). */
static bool vram_has_room(const struct drm_amdgpu_memory_info *mi, uint64_t sz)
{
	return mi->vram.heap_usage + sz <= mi->vram.usable_heap_size &&
	       mi->cpu_accessible_vram.heap_usage + sz <= mi->cpu_accessible_vram.usable_heap_size;
}

/* The direct offsets [off, off + size) as BOs of one heap. One BO must be strictly smaller than
 * its manager's size, else the creation is -ENOMEM (amdgpu_object.c:561-589, called at 668; the
 * manager's size is what AMDGPU_INFO_MEMORY reports as total_heap_size, amdgpu_kms.c:803-834): a
 * part larger than that is split into the fewest BOs that fit, of equal 64 KiB-multiple sizes but
 * the last. 0, or -1 (logged) with the BOs made so far left in g_pool for the caller to free. */
static int pool_part(uint64_t off, uint64_t size, bool vram, uint64_t manager)
{
	const char *heap = vram ? "VRAM" : "GTT";
	uint64_t max = manager > POOL_ALIGN ? (manager - 1) & ~(POOL_ALIGN - 1) : 0;
	if (size && !max) {
		printf("[memory] direct pool: the kernel reports no %s size; no BO made\n", heap);
		return -1;
	}
	uint64_t n = size ? (size + max - 1) / max : 0;
	uint64_t each = n ? align_up((size + n - 1) / n, POOL_ALIGN) : 0;
	for (uint64_t at = 0; at < size;) {
		uint64_t sz = size - at < each ? size - at : each;
		if (g_npool == MAX_POOL_BOS) {
			printf("[memory] direct pool: more than %u BOs needed (Ariel's table)\n", MAX_POOL_BOS);
			return -1;
		}
		struct pool_bo *p = &g_pool[g_npool];
		if (new_bo(sz, vram, 0, &p->bo, &p->mmap_off)) {
			printf("[memory] direct pool: the kernel refused a BO of %" PRIu64 " KiB in %s\n", sz >> 10, heap);
			return -1;
		}
		p->off = off + at, p->size = sz, p->vram = vram, p->cpu = NULL;
		g_npool++;
		at += sz;
	}
	return 0;
}

/* The pool, made before the title's code runs (ariel_direct_pool_init from ariel-run) or at the first
 * direct call, for all of [0, the direct size): GTT for the low offsets, VRAM for the rest
 * (sdk/PROPOSAL-direct-memory-pool.md 2A). Told == backed (S4, 2026-11-25): the size is computed
 * here again by ariel_direct_size_of from the heaps and MemAvailable of this moment (what was made in
 * GTT since ariel_memory_init's provisional figure, the title's module images, counted), split as it
 * splits it, and becomes g_ariel.direct_size. The CPU reads a VRAM BO at 107 MB/s and a GTT BO at
 * 13,607 (bench-cpumem, 20261108-165953-system); the GPU's CP DMA copies at the same 31.5-31.8 GB/s
 * between either kind (bench-gpumem, 20261108-170919-system). 0, or -1 (logged) with no BO left:
 * the allocation is then ENOMEM, and a later one asks again. */
static int pool_make(void)
{
	if (g_npool)
		return 0;
	uint64_t told = g_ariel.direct_size;    /* ariel_memory_init's provisional figure */
	struct drm_amdgpu_memory_info mi;
	memset(&mi, 0, sizeof mi);
	if (amdgpu_query_info(g_ariel.dev->dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi)) {
		printf("[memory] direct pool: AMDGPU_INFO_MEMORY failed, the heaps' usage is not known; no BO made\n");
		return -1;
	}
	uint64_t avail = ariel_mem_available(), gtt = 0;
	uint64_t total = ariel_direct_size_of(mi.vram.usable_heap_size, mi.vram.heap_usage, mi.gtt.usable_heap_size,
					      mi.gtt.heap_usage, avail, NULL, &gtt);
	uint64_t vram = total - gtt;
	/* the VRAM part leaves the display reserve free (ariel_direct_size_of); the CPU-visible VRAM is
	 * checked here as well, the BOs being CPU_ACCESS_REQUIRED */
	if (!total || (vram && !vram_has_room(&mi, vram + ARIEL_DISPLAY_RESERVE))) {
		printf("[memory] direct pool: GTT and VRAM cannot back it (GTT %" PRIu64 " of %" PRIu64 " MiB in use, %" PRIu64
		       " MiB kept free for flexible memory, host MemAvailable %" PRIu64 " MiB%s less a %" PRIu64
		       " MiB RAM floor (the launcher log at most %" PRIu64 " MiB of it): %" PRIu64 " MiB; VRAM %" PRIu64 " of %" PRIu64 " MiB in use (CPU-visible %" PRIu64 " of %"
		       PRIu64 "), %" PRIu64 " MiB kept for the display: %" PRIu64 " MiB); no BO made\n",
		       (uint64_t)mi.gtt.heap_usage >> 20, (uint64_t)mi.gtt.usable_heap_size >> 20, g_ariel.flexible_size >> 20,
		       avail >> 20, avail ? "" : " (not read: no bound)", (uint64_t)(ARIEL_RAM_FLOOR >> 20),
		       (uint64_t)(ARIEL_LOG_SHARE >> 20), gtt >> 20,
		       (uint64_t)mi.vram.heap_usage >> 20, (uint64_t)mi.vram.usable_heap_size >> 20,
		       (uint64_t)mi.cpu_accessible_vram.heap_usage >> 20, (uint64_t)mi.cpu_accessible_vram.usable_heap_size >> 20,
		       (uint64_t)(ARIEL_DISPLAY_RESERVE >> 20), vram >> 20);
		return -1;
	}
	struct timespec t0, t1;
	free(g_used);
	g_used = calloc((total / PS5_PAGE + 63) / 64, sizeof *g_used);
	if (!g_used) {
		printf("[memory] direct pool of %" PRIu64 " MiB: no host memory for its page map; no BO made\n", total >> 20);
		return -1;
	}
	clock_gettime(CLOCK_MONOTONIC, &t0);
	if (pool_part(0, gtt, false, mi.gtt.total_heap_size) || pool_part(gtt, vram, true, mi.vram.total_heap_size)) {
		while (g_npool)
			amdgpu_bo_free(g_pool[--g_npool].bo);
		return -1;
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	g_ariel.direct_size = total;
	uint64_t ms = (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000 + (uint64_t)((t1.tv_nsec - t0.tv_nsec) / 1000000);
	const uint64_t MIB = (uint64_t)1 << 20;
	char was[96] = "";
	if (told != total)
		snprintf(was, sizeof was, " (%" PRIu64 " MiB + %" PRIu64 " KiB at start, before the pool)", told >> 20,
			 (told % MIB) >> 10);
	printf("[memory] direct pool: the told size fixed at %" PRIu64 " MiB + %" PRIu64 " KiB%s = GTT %" PRIu64
	       " MiB + %" PRIu64 " KiB, VRAM %" PRIu64 " MiB + %" PRIu64 " KiB, %u BO(s), made in %" PRIu64 " ms\n",
	       total >> 20, (total % MIB) >> 10, was, gtt >> 20, (gtt % MIB) >> 10, vram >> 20, (vram % MIB) >> 10, g_npool, ms);
	return 0;
}

int ariel_direct_pool_init(void)
{
	MEM_LOCK();
	return pool_make();
}

/* What backs the direct offset 'off' and for how many bytes from it: an overlay holding it, else
 * the pool's BO, up to the BO's end or the next overlay; with that BO's size and its clearing view
 * (pool_zero_reused). false outside the pool. */
struct seg {
	amdgpu_bo_handle bo;
	uint64_t mmap_off, bo_off, len;
	bool vram;
	uint8_t **cpu;
	uint64_t bo_size;
	bool ovl;                   /* an overlay's (g_ovl may change once g_mem is released) */
};

static bool seg_at(uint64_t off, struct seg *s)
{
	for (unsigned i = 0; i < g_novl; i++) {
		struct overlay *o = &g_ovl[i];
		if (off >= o->off && off < o->off + o->size) {
			*s = (struct seg){ o->bo, o->mmap_off, off - o->off, o->off + o->size - off, true, &o->cpu, o->size, true };
			return true;
		}
	}
	for (unsigned k = 0; k < g_npool; k++) {
		struct pool_bo *p = &g_pool[k];
		if (off < p->off || off >= p->off + p->size)
			continue;
		uint64_t end = p->off + p->size;
		for (unsigned i = 0; i < g_novl; i++)
			if (g_ovl[i].off > off && g_ovl[i].off < end)
				end = g_ovl[i].off;
		*s = (struct seg){ p->bo, p->mmap_off, off - p->off, end - off, p->vram, &p->cpu, p->size, false };
		return true;
	}
	return false;
}

/* Pages of the pool allocated before are zeroed when they are allocated again; pages never
 * allocated are left alone (the BOs start zero), as AnyPS5 does: 6c1efc7
 * core/libs/prx/libkernel/DirectMemory/DirectMemory.cpp:347-365 ZeroReusedPhysical (a per-page
 * "used" bitmap, the reused pages memset to 0 through a temporary MAP_SHARED view), called from
 * PhysicalBacking :441 on allocation (MemoryPool.cpp:60-80 Alloc -> _commit :233 ->
 * CreateDirectMemoryBacking :1653); its map and release do not clear (Export.cpp:295, :367).
 * Evidence: one emulator only (shadPS4 does not zero, Kyty gets fresh pages per map); nothing is
 * documented for the console. Each run of used pages is cleared through what backs it (seg_at):
 * one CPU view of that whole BO (shared, read and write, at an address the host picks; mapped from
 * the BO's first page, the only offset the DRM fd maps, bo_cpu_map), made the first time a page of
 * that BO is cleared and kept for every later clear: a pool BO's until the process ends, an
 * overlay's until release_direct frees its BO (the view unmapped first). Not a view per clear:
 * on the board (2026-12-02, a title's 180 s run with per-function timers) an allocation cost
 * 116 us, 104 of them this clear (the memset 80, mostly page faults on the fresh view's 192 KiB;
 * the munmap 24), over 183,000 allocations, all under the memory lock the GPU worker takes. A kept
 * view faults each page once. Then the whole range is marked used. 0, or -1 (logged) when a view
 * could not be made: nothing is marked, and a later clear asks again. */
static bool page_used(uint64_t pg) { return g_used[pg / 64] >> (pg % 64) & 1; }

/* The clears an allocation leaves for after g_mem's unlock (clear_after): the reused pages in a
 * pool BO that lie in whole POOL_ALIGN (64 KiB) chunks of the block, whose clearing view is made
 * under the lock and kept for the process's life (g_pool does not change once made), so the memset
 * needs no table. The block is in the tree before the unlock and the call returns after the clear:
 * what the title sees at the return is as before (the pages read zero). Only whole chunks of the
 * block: a display buffer's move (ariel_direct_to_vram) copies the 64 KiB chunks its range touches
 * into a VRAM overlay under the lock, so a chunk shared with another block could be copied before
 * its clear and the clear would then land on the abandoned pool pages; a chunk wholly inside the
 * block is touched by no other block's range, and the block itself is not mapped before the call
 * returns. The reused pages of the block's partial edge chunks, an overlay's runs (release_direct
 * may free an overlay and move g_ovl) and a run past the plan's room are cleared under the lock as
 * before. A title that releases, maps or moves the new block's offset from another thread before the
 * allocation call has returned (racing its own call's result) could see the late clear land on what
 * it did there; a correct title cannot know the offset yet.
 * A failed clear empties the plan (nothing allocated, nothing cleared after). Why: the clear
 * was 89-245 ms a second of g_mem's 304-657 ms held in title E's streaming bursts, which the main
 * thread waited for (run trace2, research/title-e-movement-drops/main-thread.md). */
#define ZPLAN_MAX 8
struct zplan {
	unsigned n;
	struct { uint8_t *at; uint64_t len; } run[ZPLAN_MAX];
};
#ifdef KMEM_TEST_HOOKS
void (*ariel_direct_test_clear_hook)(void);   /* test_kmem: called by clear_after before its memsets */
#endif

static void clear_after(const struct zplan *zp)
{
	if (!zp->n)
		return;
#ifdef KMEM_TEST_HOOKS
	if (ariel_direct_test_clear_hook)
		ariel_direct_test_clear_hook();
#endif
	uint64_t t = __builtin_ia32_rdtsc();
	for (unsigned i = 0; i < zp->n; i++) {
#if KMEM_ZERO_MUTATION != 1             /* control (make check): the reused pages not cleared */
		memset(zp->run[i].at, 0, zp->run[i].len);
#endif
	}
	__atomic_fetch_add(&g_clear_after_ticks, __builtin_ia32_rdtsc() - t, __ATOMIC_RELAXED);
}

static int pool_zero_reused(uint64_t off, uint64_t len, struct zplan *zp)
{
#if KMEM_ZERO_MUTATION == 2 || KMEM_CLEAR_MUTATION == 1   /* controls: every clear under the lock */
	zp = NULL;
#endif
	uint64_t first = off / PS5_PAGE, end = (off + len) / PS5_PAGE;
	for (uint64_t pg = first; pg < end;) {
		if (!page_used(pg)) {
			pg++;
			continue;
		}
		uint64_t run = pg;
		while (run < end && page_used(run))
			run++;
		for (uint64_t at = pg * PS5_PAGE, stop = run * PS5_PAGE, n; at < stop; at += n) {
			struct seg s;
			if (!seg_at(at, &s))
				return -1;
			n = s.len < stop - at ? s.len : stop - at;
			if (!*s.cpu) {
				int fd = amdgpu_device_get_fd(g_ariel.dev->dev);
				uint8_t *v = mmap(NULL, s.bo_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)s.mmap_off);
				if (v == MAP_FAILED) {
					printf("[memory] direct [%#" PRIx64 ", +%#" PRIx64 "): the host refused a view to clear it "
					       "(the whole BO, %#" PRIx64 " bytes; Linux errno %d)\n", at, n, s.bo_size, errno);
					return -1;
				}
				*s.cpu = v;
			}
			/* the part of [at, at + n) in whole chunks of the block [off, off + len) (struct zplan) */
			uint64_t in_lo = align_up(off, POOL_ALIGN), in_hi = (off + len) & ~(POOL_ALIGN - 1);
#if KMEM_CLEAR_MUTATION == 2            /* control (make check): every pool run after the unlock, edges too */
			in_lo = off, in_hi = off + len;
#endif
			in_lo = in_lo > at ? in_lo : at;
			in_hi = in_hi < at + n ? in_hi : at + n;
			if (zp && !s.ovl && zp->n < ZPLAN_MAX && in_lo < in_hi) {
				zp->run[zp->n].at = *s.cpu + s.bo_off + (in_lo - at), zp->run[zp->n].len = in_hi - in_lo;
				zp->n++;
#if KMEM_ZERO_MUTATION != 1
				memset(*s.cpu + s.bo_off, 0, in_lo - at);                       /* the edges, now */
				memset(*s.cpu + s.bo_off + (in_hi - at), 0, at + n - in_hi);
#endif
				continue;
			}
#if KMEM_ZERO_MUTATION != 1             /* control (make check): the reused pages not cleared */
			memset(*s.cpu + s.bo_off, 0, n);
#endif
#if KMEM_ZERO_MUTATION == 2             /* control (make check): a view made and unmapped per clear, as before */
			munmap(*s.cpu, s.bo_size);
			*s.cpu = NULL;
#endif
		}
		pg = run;
	}
	for (uint64_t pg = first; pg < end; pg++)
		g_used[pg / 64] |= 1ull << (pg % 64);
	return 0;
}

static int alloc_direct(int64_t start, int64_t end, size_t len, size_t alignment, int type, int64_t *out,
			struct zplan *zp)
{
	if (start < 0 || end <= start || !len || len % PS5_PAGE || !out || (alignment && alignment % PS5_PAGE))
		return SCE_EINVAL;
	/* the pool first: it fixes the direct size the search is bounded by */
	if (pool_make()) {
		printf("[memory] direct allocation of %zu MiB: the board could not back the pool; ENOMEM\n", len >> 20);
		return SCE_ENOMEM;
	}
	uint64_t a = alignment ? alignment : PS5_PAGE;
	uint64_t lim = (uint64_t)end < g_ariel.direct_size ? (uint64_t)end : g_ariel.direct_size;
	/* first fit over the tree of blocks (kd_blocks.h kdb_fit): the lowest multiple of a at or above
	 * start whose [cand, cand + len) is free and ends at or below lim. EAGAIN when there is none,
	 * and at entry for a len above lim or a start whose alignment wraps past 2^64 (an impossible
	 * request, which the old loop answered EAGAIN too whenever its arithmetic did not wrap) */
	uint64_t cand;
	int ph = ph_to(PH_LOOKUP);
	int fit = kdb_fit(&g_blocks, (uint64_t)start, lim, len, a, &cand);
	ph_to(ph);
	if (fit)
		return SCE_EAGAIN;
	if (g_blocks.n == MAX_BLOCKS) {
		printf("[memory] direct allocation of %#zx: Ariel's table of allocations is full (%u, not a console "
		       "limit); ENOMEM\n", len, g_blocks.n);
		return SCE_ENOMEM;
	}
	int zr;
	PH(PH_CLEAR, zr = pool_zero_reused(cand, len, zp));
	if (zr)
		zp->n = 0;     /* nothing allocated: nothing cleared after (struct zplan) */
	if (zr) {
		printf("[memory] direct allocation of %zu MiB at %#" PRIx64 ": a page used before could not be cleared; "
		       "ENOMEM\n", len >> 20, cand);
		return SCE_ENOMEM;
	}
	ph = ph_to(PH_LOOKUP);
	const struct kdb_block *b = kdb_insert(&g_blocks, cand, len, type);
	ph_to(ph);
	g_win.n[MK_ALLOC]++, g_win.bytes += len;
	if (mem_routine(MK_ALLOC)) {    /* the line's figures are found for it only */
		uint64_t nv = 0;
		struct seg s;
		ph = ph_to(PH_LOG);
		for (uint64_t at = cand; at < cand + len && seg_at(at, &s);) {
			uint64_t n = s.len < cand + len - at ? s.len : cand + len - at;
			nv += s.vram ? n : 0;
			at += n;
		}
		printf("[memory] direct [%#" PRIx64 ", %#" PRIx64 ") type %d: in the pool, %" PRIu64 " KiB in GTT, %" PRIu64
		       " KiB in VRAM\n", b->off, b->off + b->len, type, (len - nv) >> 10, nv >> 10);
		ph_to(ph);
	}
	*out = (int64_t)cand;
	return 0;
}

int sceKernelAllocateDirectMemory(int64_t search_start, int64_t search_end, size_t len, size_t alignment,
				  int memory_type, int64_t *phys_addr_out)
{
	struct zplan zp = { 0 };
	int r;
	{
		MEM_OP(MK_ALLOC);
		ARIEL_CALL("%#" PRIx64 ", %#" PRIx64 ", %#zx, %#zx, %d, %p", search_start, search_end, len, alignment,
			   memory_type, (void *)phys_addr_out);
		r = alloc_direct(search_start, search_end, len, alignment, memory_type, phys_addr_out, &zp);
	}
	clear_after(&zp);       /* after the unlock, before the return (struct zplan) */
	return r;
}

int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *phys_addr_out)
{
	struct zplan zp = { 0 };
	int r;
	{
		MEM_OP(MK_ALLOC);
		ARIEL_CALL("%#zx, %#zx, %d, %p", len, alignment, memory_type, (void *)phys_addr_out);
		r = alloc_direct(0, INT64_MAX, len, alignment, memory_type, phys_addr_out, &zp);   /* bounded by the pool's size */
	}
	clear_after(&zp);       /* after the unlock, before the return (struct zplan) */
	return r;
}

/* sceKernelDirectMemoryQuery(offset, flags, info, info_size) (libkernel-spec/memory-allocate.md; AnyPS5 6c1efc7
 * DirectMemory/Export.cpp:264-273, MemoryPool.cpp:125-130; Kyty 4733b7e Memory.cpp:544-561): the
 * allocation holding 'offset', or with flag 1 (SCE_KERNEL_DMQ_FIND_NEXT) the next one above when
 * none holds it, as {int64 start; int64 end; int memory_type} (24 bytes with the tail padding).
 * EINVAL for a null info, offset < 0 or info_size < 24 (AnyPS5; Kyty wants exactly 24); EACCES when
 * nothing is found. A block is one allocation, or what a partial release left of one (AnyPS5 cuts
 * its blocks the same way and does not join them again, MemoryPool.cpp:259-286), with one type. */
struct direct_query_info {
	int64_t start, end;
	int memory_type;
};
_Static_assert(sizeof(struct direct_query_info) == 24, "libkernel-spec/memory-allocate.md: 24 bytes with tail padding");
#define SCE_EACCES_DMQ  0x8002000d

int sceKernelDirectMemoryQuery(int64_t offset, int flags, struct direct_query_info *info, size_t info_size)
{
	MEM_LOCK();
	ARIEL_CALL_HOT("%#" PRIx64 ", %#x, %p, %#zx", offset, flags, (void *)info, info_size);
	if (!info || offset < 0 || info_size < sizeof *info)
		return SCE_EINVAL;
	const struct kdb_block *hit = kdb_query(&g_blocks, (uint64_t)offset, flags & 1);
	if (!hit)
		return SCE_EACCES_DMQ;
	struct direct_query_info q = { (int64_t)hit->off, (int64_t)(hit->off + hit->len), hit->type };
	memcpy(info, &q, sizeof q);
	return 0;
}

/* ---- release ---- */

/* sceKernelReleaseDirectMemory(start, len) and sceKernelCheckedReleaseDirectMemory(start, len)
 * (memory.md; AnyPS5 Export.cpp:367-375, 482-488, MemoryPool.cpp:91-102, 259-286): every virtual
 * view of the released pages is unmapped first, then the pages are free. EINVAL for start < 0, len
 * or start not a 16 KiB multiple, or a range past the pool; the plain release skips free pages
 * (releasing free memory returns 0) and its len 0 is EINVAL; the checked one returns 0 for len 0
 * and ENOENT, freeing nothing, when any page of the range is free.
 * A range covering part of an allocation (title D gives single 64 KiB pages of its 512 KiB blocks
 * back, 2026-11-22): the block is cut at the range's ends and the part inside goes, as AnyPS5 cuts
 * its blocks (MemoryPool.cpp:259-286, DirectMemory.cpp:644-651 SplitPhysicalBlock, :1674-1684) and
 * the views of the released pages only (:653-670 ErasePhysMappings). The offsets are free at once
 * for a later allocation; the pool keeps its BOs (the memory is the title's until it ends,
 * sdk/PROPOSAL-direct-memory-pool.md 2A), and a moved range (struct overlay) none of whose offsets
 * is allocated any more is freed. A view inside a reservation leaves the range
 * reserved (PROT_NONE), else the host range is unmapped. The GPU is not waited for (Ariel submits
 * no title work yet). */
#define SCE_ENOENT      0x80020002

static void munmap_stop(const char *who, const char *what);
static void name_drop(uint64_t va, uint64_t len);

/* A mapping record leaves the GPU VM. One made by a single MAP goes by UNMAP, which the kernel
 * matches by the mapping's start (linux v6.18 drivers/gpu/drm/amd/amdgpu/amdgpu_vm.c:1948-1986
 * amdgpu_vm_bo_unmap). A record cut from a larger mapping goes by AMDGPU_VA_OP_CLEAR (3,
 * include/uapi/drm/amdgpu_drm.h:873), which removes a range and keeps the parts of a mapping
 * before and after it, their page-table entries untouched (amdgpu_vm.c:2002-2103
 * amdgpu_vm_bo_clear_mappings: "Remove all mappings in a range, split them as appropriate";
 * libdrm amdgpu/amdgpu_bo.c:776-777 passes the operation on). */
static int gpu_unmap(const struct kmr_rec *m)
{
	if (!m->bo)
		return 0;
	return amdgpu_bo_va_op(m->bo, m->bo_off, m->len, m->va, 0, m->cut ? AMDGPU_VA_OP_CLEAR : AMDGPU_VA_OP_UNMAP);
}

/* Map [va, va + len) in the GPU VM as partially resident texture pages (AMDGPU_VM_PAGE_PRT). It is
 * the console's PRT semantics for an unbacked range: reads return zero and writes are discarded by
 * the hardware instead of faulting. The AMM's MapAsPrt and UnmapToPrt use it; AllocatePaForPrt then
 * backs parts with a real BO mapping (map_piece's REPLACE replaces these PRT entries). The host
 * range stays the AMM window's PROT_NONE reservation. */
int ariel_direct_map_prt(uint64_t va, uint64_t len)
{
	if (!va || !len || (va % PS5_PAGE) || (len % PS5_PAGE) || va + len < va)
		return SCE_EINVAL;
	int r = amdgpu_bo_va_op_raw(g_ariel.dev->dev, NULL, 0, len, va, AMDGPU_VM_PAGE_PRT,
				    AMDGPU_VA_OP_REPLACE);
	if (r) {
		printf("[memory] the GPU VM refused a PRT mapping of %#" PRIx64 " bytes at %#" PRIx64 " (%d)\n",
		       len, va, r);
		return SCE_ENOMEM;
	}
	return 0;
}

/* libdrm's hold on the GPU addresses [va, va + len), or NULL when it lies outside its manager
 * (the kernel's limits still hold) */
static amdgpu_va_handle va_hold(uint64_t va, uint64_t len)
{
	amdgpu_va_handle h = NULL;
	uint64_t got = 0;
	if (amdgpu_va_range_alloc(g_ariel.dev->dev, amdgpu_gpu_va_range_general, len, PS5_PAGE, va, &got, &h, 0) ||
	    got != va) {
		if (h)
			amdgpu_va_range_free(h);
		h = NULL;
	}
	return h;
}

/* The record m becomes two at the address 'at' inside it, the second right after the first
 * (AnyPS5 keeps both sides of what it erases as mappings of their own, DirectMemory.cpp:
 * 632-642 EraseMappings); the second is returned. Nothing changes for the host or in the GPU VM: both
 * records are parts of the one mapping the kernel knows until one of them leaves (gpu_unmap). The
 * records of the same map call at or above the cut get a serial (and a ring) of their own
 * (kmr_cut), so sceKernelVirtualQuery does not report one mapping across what is removed between
 * them (new_serial false: nothing is removed, the display move, ariel_direct_to_vram). A direct
 * mapping, or a CPU-only flexible one (no BO: a plain split of the host range's record; the budget
 * counts each piece's bytes as it leaves). A GPU-visible flexible mapping owns its userptr BO whole
 * and a module's image is not the title's to cut: both stop by name. */
static struct kmr_rec *cut_map_ex(struct kmr_rec *m, uint64_t at, const char *who, bool new_serial)
{
#if KMEM_CUT_MUTATION == 1              /* control (make check): every flexible record stops, as before */
	if (!m->direct)
#else
	if (!m->direct && m->bo)
#endif
		munmap_stop(who, "a range crossing the edge of a GPU-visible (userptr) flexible mapping or of a module's image");
	if (g_maps.n == MAX_MAPS)
		munmap_stop(who, "Ariel's table of mappings is full at a cut");
	uint64_t head = at - m->va;
	tbl_wlock();
	struct kmr_rec *h = kmr_cut(&g_maps, m, at, new_serial, &g_serial);
	h->bo_off += head;
	m->cut = h->cut = true;
	tbl_wunlock();
	if (m->vh) {
		int ph = ph_to(PH_KERNEL);
		amdgpu_va_range_free(m->vh);
		m->vh = va_hold(m->va, m->len);
		h->vh = va_hold(h->va, h->len);
		ph_to(ph);
	}
	return h;
}

static struct kmr_rec *cut_map(struct kmr_rec *m, uint64_t at, const char *who) { return cut_map_ex(m, at, who, true); }

/* no mapping record crosses va or end afterwards: the records crossing va (the VA tree: the one
 * holding it, O(log n)) are cut there, then those crossing end (a record crossing both is cut at
 * va first, its upper part then at end, as the array's loop did) */
static void cut_maps(uint64_t va, uint64_t end, const char *who)
{
	unsigned k = kmr_collect_crossing(&g_maps, va, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map(g_mscratch[i], va, who);
	k = kmr_collect_crossing(&g_maps, end, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map(g_mscratch[i], end, who);
}

/* the records lying wholly inside [va, end) into g_mscratch, in the array's order (the order the
 * old loop removed them in: the quarantine's moves and lines follow it, quarantine_put); their
 * count. The VA tree's interval query, O(log n + k log k). */
static unsigned maps_inside(uint64_t va, uint64_t end)
{
	unsigned k = 0;
	for (struct kmr_rec *m = kmr_meet_first(&g_maps, va, end); m; m = kmr_meet_next(m, va, end))
		if (m->va >= va && m->va + m->len <= end)
			g_mscratch[k++] = m;
	kmr_sort_birth(g_mscratch, k);
	return k;
}

/* the host range of a view that goes: reserved again (PROT_NONE) where a reservation holds it,
 * else unmapped */
static void host_release(uint64_t va, uint64_t len)
{
	if (resv_holding(va, len))
		mmap((void *)(uintptr_t)va, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
	else
		munmap((void *)(uintptr_t)va, len);
}

static void unmap_view(struct kmr_rec *m)
{
	int ph = ph_to(PH_KERNEL);
	gpu_unmap(m);
	if (m->vh)
		amdgpu_va_range_free(m->vh);
	host_release(m->va, m->len);
	ph_to(ph);
}

/* No wait for the title's queued GPU buffers before its memory changes (sceKernelMunmap, a fixed map
 * or a batch unmap over a mapping, a display buffer moved to VRAM): until 2026-12-07 Ariel waited up
 * to 2 s for them here (wait_gpu_idle, after Kyty's wait for an idle GPU), and the queued work, gated
 * on labels the title writes later, never drained in that time (title D: 1,403 waits of 2 s in one
 * launcher run). The memory stays safe without it: a removed direct view's pages stay in the pool,
 * a removed flexible mapping's go to the quarantine until the buffers handed over before the removal
 * finish (quarantine_put); the console shows no such wait (level 3, inferred). An unmap of what the
 * queued work still names stops by name (unmap_named); a display buffer with buffers pending stays
 * in GTT (ariel_direct_to_vram). sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1 (A1, B1, C1). */

#if KMEM_WAIT_MUTATION == 1 || KMEM_WAIT_MUTATION == 2   /* controls (make check): Kyty's wait back, up to 2 s, before an unmap (1) or a display buffer's move (2) */
static void wait_mutation(void)
{
	struct agc_mark mk;
	struct timespec t0, t;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	do {
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
		clock_gettime(CLOCK_MONOTONIC, &t);
	} while (ariel_agc_submit_mark(&mk) && (t.tv_sec - t0.tv_sec) * 1000000000ll + t.tv_nsec - t0.tv_nsec < 2000000000ll);
}
#endif

static void unmap_named(const char *who, uint64_t va, uint64_t len);

static int release_direct(int64_t start, size_t len, bool checked)
{
	if (start < 0 || (uint64_t)start % PS5_PAGE || len % PS5_PAGE || (!len && !checked) ||
	    (uint64_t)start + len > g_ariel.direct_size)
		return SCE_EINVAL;
	if (!len)
		return 0;
	uint64_t lo = (uint64_t)start, hi = lo + len;
	int ph = ph_to(PH_LOOKUP);              /* the scans, cuts and table moves below; their kernel calls apart */
	/* checked: every page allocated, the blocks cover [lo, hi) with no gap (kd_blocks.h walks: the
	 * block holding lo and its adjacent successors) */
	if (checked && kdb_covered(&g_blocks, lo, hi) < hi) {
		ph_to(ph);
		return SCE_ENOENT;
	}
	static const char who[] = "sceKernelReleaseDirectMemory";
#if KMEM_NAMED_MUTATION != 1            /* control (make check): the release's B1 check left out */
	/* B1: the views of the released pages leave the GPU VM and the host below; a part of one
	 * holding what the title's queued work still names stops first, before anything changes (the
	 * views meeting [lo, hi), each one's part of it) */
	unsigned nv = kmr_collect_views(&g_maps, lo, hi, g_mscratch);
	for (unsigned i = 0; i < nv; i++) {
		const struct kmr_rec *m = g_mscratch[i];
		uint64_t a = m->direct_off > lo ? m->direct_off : lo;
		uint64_t b = m->direct_off + m->len < hi ? m->direct_off + m->len : hi;
		unmap_named(who, m->va + (a - m->direct_off), b - a);
	}
#endif
	unsigned cuts = kdb_cuts(&g_blocks, lo, hi);    /* the blocks holding lo and hi past their starts */
	if (g_blocks.n + cuts > MAX_BLOCKS)
		munmap_stop(who, "Ariel's table of allocations is full at a cut");
	kdb_cut(&g_blocks, lo);
	kdb_cut(&g_blocks, hi);
	/* the views of the released pages (the direct-view tree: the views whose offsets meet [lo, hi),
	 * O(log n) each): a record reaching past them is cut and its rest stays; then those inside go,
	 * in the array's order (kmr_sort_birth; the old loop's order) */
	unsigned blocks = 0, views = 0;
	unsigned k = kmr_collect_views_crossing(&g_maps, lo, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map(g_mscratch[i], g_mscratch[i]->va + (lo - g_mscratch[i]->direct_off), who);
	k = kmr_collect_views_crossing(&g_maps, hi, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map(g_mscratch[i], g_mscratch[i]->va + (hi - g_mscratch[i]->direct_off), who);
	k = kmr_collect_views(&g_maps, lo, hi, g_mscratch);
	kmr_sort_birth(g_mscratch, k);
	for (unsigned i = 0; i < k; i++) {
		struct kmr_rec *m = g_mscratch[i];
		name_drop(m->va, m->len);       /* the view's name goes with it */
		unmap_view(m);
		tbl_wlock();
		kmr_remove(&g_maps, m);
		tbl_wunlock();
		views++;
	}
	blocks = kdb_remove(&g_blocks, lo, hi);         /* the blocks wholly inside [lo, hi): from lo's lower bound */
	/* a moved range none of whose offsets is allocated any more goes (no view of it is left: a
	 * view needs allocated offsets, and the release above took the views of the released ones;
	 * Ariel's own clearing view, pool_zero_reused's, is unmapped here). Only one the released range
	 * meets can have lost its last allocation: the blocks are scanned for those only (they were
	 * scanned for every overlay before, O(overlays x blocks) for each release) */
	unsigned moved = 0;
	for (unsigned i = 0; i < g_novl;) {
		struct overlay *o = &g_ovl[i];
		bool used = false;
#if KMEM_OVERLAY_MUTATION == 1          /* control (make check): the range test inverted */
		if (!(o->off >= hi || o->off + o->size <= lo)) {
#else
		if (o->off >= hi || o->off + o->size <= lo) {
#endif
			i++;
			continue;
		}
		used = kdb_overlaps(&g_blocks, o->off, o->off + o->size);
		if (used) {
			i++;
			continue;
		}
		ph_to(PH_KERNEL);
#if KMEM_ZERO_MUTATION != 3             /* control (make check): the clearing view left mapped */
		if (o->cpu)
			munmap(o->cpu, o->size);    /* before the BO: a view holds the GEM object (linux v6.18
			                               drm_gem.c:1173-1188 drm_gem_mmap_obj's reference,
			                               dropped by drm_gem_vm_close :1141-1145), so the freed BO's
			                               memory would stay with the process */
#endif
		amdgpu_bo_free(o->bo);
		ph_to(PH_LOOKUP);
		memmove(o, o + 1, (g_novl - i - 1) * sizeof *o);
		g_novl--;
		moved++;
	}
	ph_to(ph);
	g_win.n[MK_RELEASE]++, g_win.cut += cuts != 0;
	if (moved)                      /* an overlay freed: never capped */
		printf("[memory] released direct [%#" PRIx64 ", %#" PRIx64 "): %u block(s)%s, %u view(s) unmapped; the offsets "
		       "are free, the pool keeps its BOs, a moved range's VRAM BO freed\n", lo, hi, blocks,
		       cuts ? ", cut from a larger allocation" : "", views);
	else
		MEM_LINE(MK_RELEASE, "[memory] released direct [%#" PRIx64 ", %#" PRIx64 "): %u block(s)%s, %u view(s) "
			 "unmapped; the offsets are free, the pool keeps its BOs\n", lo, hi, blocks,
			 cuts ? ", cut from a larger allocation" : "", views);
	return 0;
}

int sceKernelReleaseDirectMemory(int64_t start, size_t len)
{
	MEM_OP(MK_RELEASE);
	ARIEL_CALL("%#" PRIx64 ", %#zx", start, len);
	return release_direct(start, len, false);
}

int sceKernelCheckedReleaseDirectMemory(int64_t start, size_t len)
{
	MEM_OP(MK_RELEASE);
	ARIEL_CALL("%#" PRIx64 ", %#zx", start, len);
	return release_direct(start, len, true);
}

/* ---- mapping ---- */

/* whether a mapping record meets [va, va + len): the VA tree's interval query, O(log n) */
static bool maps_overlap(uint64_t va, uint64_t len)
{
	return kmr_meets(&g_maps, va, va + len);
}

static bool arena_free(uint64_t va, uint64_t len)
{
	if (va < 0x10000 || va + len > ARENA_END || (va < HOLE_END && va + len > HOLE_START))
		return false;
	if (maps_overlap(va, len))
		return false;
	for (unsigned i = 0; i < g_nresv; i++)
		if (va < g_resv[i].va + g_resv[i].len && g_resv[i].va < va + len)
			return false;
	return true;
}

/* The CPU map of [bo_off, bo_off + len) of a BO at va; va, or MAP_FAILED with errno. The DRM fd
 * maps a BO only from its first page: drm_gem_mmap looks the offset up exactly (linux v6.18
 * drivers/gpu/drm/drm_gem.c:1217, include/drm/drm_vma_manager.h:96-104), so a map that starts
 * inside the BO answers EINVAL (seen on the board 2026-11-22, title D's second batch map). Such a
 * part is mapped as the head of the BO up to its end at an address the host picks (address space
 * only: no page is touched), the part is moved to va by mremap, and the head before it is
 * unmapped. A move of the same size is allowed on these VM_PFNMAP mappings (mm/mremap.c:1723
 * returns before the check at :1736, which refuses a growth), and TTM finds a fault's page from
 * the moved VMA's own offset (drivers/gpu/drm/ttm/ttm_bo_vm.c:212-213). mremap replaces what is at
 * va, so without 'replace' the range is first taken with MAP_FIXED_NOREPLACE. */
static void *bo_cpu_map(uint64_t va, uint64_t len, uint64_t mmap_off, uint64_t bo_off, int prot, bool replace)
{
	int fd = amdgpu_device_get_fd(g_ariel.dev->dev);
	void *at = (void *)(uintptr_t)va;
	if (!bo_off)
		return mmap(at, len, prot, MAP_SHARED | (replace ? MAP_FIXED : MAP_FIXED_NOREPLACE), fd, (off_t)mmap_off);
	if (!replace) {
		void *hold = mmap(at, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
		if (hold == MAP_FAILED)
			return MAP_FAILED;
		if (hold != at) {           /* a kernel without MAP_FIXED_NOREPLACE took it as a hint */
			munmap(hold, len);
			errno = EEXIST;
			return MAP_FAILED;
		}
	}
	uint8_t *head = mmap(NULL, bo_off + len, prot, MAP_SHARED, fd, (off_t)mmap_off);
	void *p = head == MAP_FAILED ? MAP_FAILED : mremap(head + bo_off, len, len, MREMAP_MAYMOVE | MREMAP_FIXED, at);
	int e = errno;
	if (head != MAP_FAILED)
		munmap(head, p == MAP_FAILED ? bo_off + len : bo_off);
	if (p == MAP_FAILED && !replace)
		munmap(at, len);
	errno = e;
	return p;
}

/* the record it adds (linked in the VA tree, a ring of its own), or NULL */
static struct kmr_rec *map_piece(uint64_t va, uint64_t len, amdgpu_bo_handle bo, uint64_t mmap_off, uint64_t bo_off,
				 int prot, bool replace)
{
	if (g_maps.n == MAX_MAPS) {
		printf("[memory] Ariel's table of mappings is full (%u records, not a console limit): no map of %#" PRIx64
		       " bytes at %#" PRIx64 "\n", g_maps.n, len, va);
		return NULL;
	}
	int ph = ph_to(PH_KERNEL);              /* to the end: the host's map, libdrm's VA manager, the GPU VM */
	void *p = bo_cpu_map(va, len, mmap_off, bo_off, prot, replace);
	if (p == MAP_FAILED || (uint64_t)(uintptr_t)p != va) {
		ph_to(ph);
		printf("[memory] the host refused the CPU map of %#" PRIx64 " bytes at %#" PRIx64 " from +%#" PRIx64
		       " of a BO (Linux errno %d)\n", len, va, bo_off, p == MAP_FAILED ? errno : 0);
		return NULL;
	}
	struct kmr_rec *m = kmr_new(&g_maps);
	uint64_t got = 0;
	if (amdgpu_va_range_alloc(g_ariel.dev->dev, amdgpu_gpu_va_range_general, len, PS5_PAGE, va, &got, &m->vh, 0) ||
	    got != va) {
		if (m->vh)
			amdgpu_va_range_free(m->vh);
		m->vh = NULL;   /* outside libdrm's manager: the kernel's limits still hold */
	}
	/* REPLACE rather than MAP: the AMM's PRT pages are mapped straight in the GPU VM (not in
	 * this file's tables), and backing one (AllocatePaForPrt) replaces its PRT entries with the
	 * BO's pages atomically. Elsewhere no mapping is left at va (meaningless on a console). */
	int gr = amdgpu_bo_va_op_raw(g_ariel.dev->dev, bo, bo_off, len, va,
				     AMDGPU_VM_PAGE_READABLE | AMDGPU_VM_PAGE_WRITEABLE |
					     AMDGPU_VM_PAGE_EXECUTABLE,
				     AMDGPU_VA_OP_REPLACE);
	if (gr) {
		printf("[memory] the GPU VM refused the map of %#" PRIx64 " bytes at %#" PRIx64 " from +%#" PRIx64
		       " of a BO (%d)\n", len, va, bo_off, gr);
		host_release(va, len);  /* a map inside a reservation leaves it reserved, as it found it */
		if (m->vh)
			amdgpu_va_range_free(m->vh);
		kmr_discard(&g_maps, m);
		ph_to(ph);
		return NULL;
	}
	ph_to(ph);
	m->va = va, m->len = len, m->bo = bo, m->bo_off = bo_off;
	tbl_wlock();
	kmr_link(&g_maps, m);
	tbl_wunlock();
	return m;
}

/* the address of a new mapping (the header's arena model), shared by direct and flexible maps and
 * reservations; *in_resv: the address lies inside a reservation, and the map replaces its pages */
static int choose_va_ph(void *want, uint64_t len, uint64_t alignment, int flags, uint64_t *out, bool *in_resv);

/* the timed calls' address search is a lookup */
static int choose_va(void *want, uint64_t len, uint64_t alignment, int flags, uint64_t *out, bool *in_resv)
{
	int ph = ph_to(PH_LOOKUP), r = choose_va_ph(want, len, alignment, flags, out, in_resv);
	ph_to(ph);
	return r;
}

static int choose_va_ph(void *want, uint64_t len, uint64_t alignment, int flags, uint64_t *out, bool *in_resv)
{
	uint64_t a = alignment ? alignment : PS5_PAGE;
	uint64_t va = (uint64_t)(uintptr_t)want;
	*in_resv = false;
	/* a hint inside a reservation is placed there (AnyPS5 DirectMemory.cpp:1157-1160,
	 * PlaceHintInReservation) only while the range is still reserved: a part a map already took is
	 * no longer reserved there (EraseReservations after each map), so the hint then searches */
	if (va && resv_holding(va, len) && ((flags & 0x10) || !maps_overlap(va, len))) {
		if (va % PS5_PAGE)
			return SCE_EINVAL;
		*in_resv = true;
		*out = va;
		return 0;
	}
	if (flags & 0x10) {
		if (va % PS5_PAGE)
			return SCE_EINVAL;
		if (!arena_free(va, len) && (flags & 0x80))
			return SCE_ENOMEM;
		*out = va;
		return 0;
	}
	/* the ranges arena_free refuses (below 0x10000, the hole, every mapping and reservation), and
	 * a first fit over them that jumps past the range in the way (va_fit.h's rule: the same address
	 * the page-by-page walk gave, which cost title B 23.7 ms a map, 20261110-175533-system). The
	 * mappings are the VA tree's: its gap augment finds the first fit free of them in O(log n) at
	 * 16 KiB alignment, one more descent per other range in the way (S5, kd_maps.h kmr_fit: the same
	 * address; the list of every record this rebuilt and sorted on each call, O(n log n), is the
	 * test's reference now, kd_choose_va_linear.h); the reservations (they may overlap mappings), the
	 * low 64 KiB and the hole are the few other ranges, sorted and merged here */
	static struct kmr_range busy[MAX_RESV + 2];             /* under MEM_LOCK, as every table */
	unsigned n = 0;
	busy[n++] = (struct kmr_range){ 0, 0x10000 };
	busy[n++] = (struct kmr_range){ HOLE_START, HOLE_END };
	for (unsigned i = 0; i < g_nresv; i++)
		busy[n++] = (struct kmr_range){ g_resv[i].va, g_resv[i].va + g_resv[i].len };
	n = kmr_ranges_merge(busy, n);
	uint64_t start = va ? align_up(va, a) : ARENA_START;
	if (!kmr_choose_va(&g_maps, busy, n, start, ARENA_START, len, a, PS5_PAGE, ARENA_END, out))
		return 0;
	return SCE_ENOMEM;
}

static int munmap_locked(void *addr, size_t len, const char *who, bool replace);

static int map_direct(void **addr, size_t len, int prot, int flags, int64_t off, size_t alignment, const char *name)
{
	if (!addr || !len || len % PS5_PAGE || off < 0 || (uint64_t)off % PS5_PAGE ||
	    (uint64_t)off + len > g_ariel.direct_size || (prot & ~0x3f7) || (prot & 4) ||
	    (alignment && alignment % PS5_PAGE) || (flags & ~(0x10 | 0x80 | 0x400000)))
		return SCE_EINVAL;
	/* the offset range must lie wholly in allocated offsets: one allocation or several, back to
	 * back (a map across allocations is the console's; sdk/PROPOSAL-direct-memory-pool.md 2A) */
	int ph = ph_to(PH_LOOKUP);
	uint64_t at = kdb_covered(&g_blocks, (uint64_t)off, (uint64_t)off + len);
	if (at < (uint64_t)off + len) {
#if KMEM_LOG_MUTATION == 2              /* control (make check): an error line capped as a routine one */
		if (mem_routine(MK_MAP))
#endif
		printf("[memory] map of direct [%#" PRIx64 ", +%#zx): offset %#" PRIx64 " is not allocated\n", off, len, at);
		return SCE_ENOMEM;
	}
	bool fixed = flags & 0x10, noover = flags & 0x80, in_resv;
	uint64_t va;
	int e = choose_va(*addr, len, alignment, flags, &va, &in_resv);
	if (e)
		return e;
	/* A fixed map without no-overwrite over memory in use replaces it on the console (FreeBSD's
	 * MAP_FIXED): AnyPS5 unmaps the range first (DirectMemory.cpp:1144-1149 ReplaceFixedOverlap ->
	 * UnmapRegistered, called at :1182) and then maps. Ariel does the same with sceKernelMunmap's
	 * own code: the mappings in the range leave the GPU VM and the host (a direct or CPU-only
	 * flexible one reaching past the range is cut there, cut_map), the direct memory stays
	 * allocated; a map placed inside a reservation keeps the reservations in the range
	 * (munmap_locked's replace), a fixed map outside any reservation replaces them as MAP_FIXED
	 * does (they go with the mappings, as sceKernelMunmap's own path); a GPU-visible
	 * flexible mapping, a module's image or a reservation crossing the range's edge, or a range
	 * outside the arena, stops the run by name (not supported yet). With
	 * no-overwrite a range holding a mapping is ENOMEM (:1151-1155; inside a reservation too, the
	 * mapped part is no longer reserved there). */
	bool over = in_resv ? maps_overlap(va, len) : fixed && !arena_free(va, len);
	ph_to(ph);
	if (over && noover)
		return SCE_ENOMEM;
	if (over) {
		/* routine for titles D and E (a fixed map over their own reservations' pages): capped on
		 * purpose, counted in the aggregate as "map (k over memory in use)" */
		g_win.over_map++;
		MEM_LINE(MK_MAP, "[memory] map of direct [%#" PRIx64 ", +%#zx) fixed at %#" PRIx64 ": the range is in use, what "
			 "it covers is unmapped first\n", off, len, va);
		int r = munmap_locked((void *)(uintptr_t)va, len, "sceKernelMapDirectMemory (a fixed map over memory in use)",
				      in_resv);
		if (r)
			return r;
	}
	int hp = (prot & PS5_PROT_READS ? PROT_READ : 0) | (prot & PS5_PROT_WRITES ? PROT_WRITE | PROT_READ : 0);
	unsigned pieces = 0, serial = ++g_serial;
	struct kmr_rec *head = NULL;    /* the call's first record; the others join its ring in order */
	/* one record for each pool BO (or moved range) the offset range crosses, at bo_off = the
	 * offset less that BO's first offset */
	struct seg s;
	for (uint64_t done = 0, n; done < len; done += n) {
		if (!seg_at((uint64_t)off + done, &s))
			ariel_stop("sceKernelMapDirectMemory: an allocated offset outside the direct pool\n");
		n = s.len < len - done ? s.len : len - done;
		struct kmr_rec *m = map_piece(va + done, n, s.bo, s.mmap_off, s.bo_off, hp ? hp : PROT_NONE,
					      in_resv || (fixed && !noover));
		if (!m) {
			printf("[memory] map of direct [%#" PRIx64 ", +%#zx) at %#" PRIx64 ": refused (the line above says by "
			       "what); %u piece(s) mapped before it undone; ENOMEM\n", off, len, va + done, pieces);
			/* the pieces already mapped go, the last first (the ring's order is the call's): left
			 * behind they were records with no serial and direct = false, so a later munmap freed
			 * the block's BO as a flexible userptr one (C3) */
			while (head) {
				struct kmr_rec *last = head->ring_prev;
				if (last == head)
					head = NULL;
				unmap_view(last);
				tbl_wlock();
				kmr_remove(&g_maps, last);
				tbl_wunlock();
			}
			return SCE_ENOMEM;
		}
		if (head)
			kmr_ring_join(head, m);
		else
			head = m;
		pieces++;
	}
	ph = ph_to(PH_LOOKUP);
	struct kmr_rec *m = head;
	do {
		m->serial = serial, m->ps5_prot = prot;
		tbl_wlock();
		kmr_set_direct(&g_maps, m, (uint64_t)off + (m->va - va));       /* it joins the direct-view tree */
		tbl_wunlock();
		const struct kdb_block *b = kdb_holding(&g_blocks, m->direct_off);  /* the allocation at the record's start */
		if (b)
			m->type = b->type;
		m = m->ring_next;
	} while (m != head);
	ph_to(ph);
	g_win.n[MK_MAP]++;
	MEM_LINE(MK_MAP, "[memory] mapped direct [%#" PRIx64 ", +%#zx) at %#" PRIx64 " for the CPU and the GPU, prot %#x%s%s%s\n",
		 off, len, va, prot, name ? ", name " : "", name ? name : "", in_resv ? " (inside a reservation)" : "");
	*addr = (void *)(uintptr_t)va;
	return 0;
}

int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t direct_memory_start, size_t alignment)
{
	MEM_OP(MK_MAP);
	ARIEL_CALL("%p (%p), %#zx, %#x, %#x, %#" PRIx64 ", %#zx", (void *)addr, addr ? *addr : NULL, len, prot, flags,
		   direct_memory_start, alignment);
	return map_direct(addr, len, prot, flags, direct_memory_start, alignment, NULL);
}

/* sceKernelMapDirectMemory with a memory type before the protection (BQQniolj9tQ; the shape:
 * AnyPS5 6c1efc7 libkernel/include/Api.hpp:218, and title D's call site). AnyPS5 maps as the
 * call without the type and does not use it (DirectMemory/Export.cpp:303-309); so does Ariel: the
 * mapping keeps the type its direct memory was allocated with (title D passes that same type).
 * What the console does with a different type is not known here */
int sceKernelMapDirectMemory2(void **addr, size_t len, int type, int prot, int flags, int64_t direct_memory_start,
			      size_t alignment)
{
	MEM_OP(MK_MAP);
	ARIEL_CALL("%p (%p), %#zx, type %d, %#x, %#x, %#" PRIx64 ", %#zx", (void *)addr, addr ? *addr : NULL, len, type,
		   prot, flags, direct_memory_start, alignment);
	return map_direct(addr, len, prot, flags, direct_memory_start, alignment, NULL);
}

int sceKernelMapNamedDirectMemory(void **addr, size_t len, int prot, int flags, int64_t direct_memory_start,
				  size_t alignment, const char *name)
{
	MEM_OP(MK_MAP);
	ARIEL_CALL("%p (%p), %#zx, %#x, %#x, %#" PRIx64 ", %#zx, \"%s\"", (void *)addr, addr ? *addr : NULL, len, prot,
		   flags, direct_memory_start, alignment, name ? name : "");
	return map_direct(addr, len, prot, flags, direct_memory_start, alignment, name);
}

/* ---- range names ---- */

/* sceKernelSetVirtualRangeName: names a range (replacing older names inside it), at most 31
 * characters kept; EFAULT for a null name, EINVAL for a null address, len 0 or an overflow. AnyPS5
 * core/libs/prx/libkernel/DirectMemory/Export.cpp:544-552 (test core/libs/tests/GuestMemory.cpp:207);
 * not in Kyty. Ariel keeps the names for VirtualQuery (libkernel-spec/memory-ranges.md). */
#define SCE_EFAULT      0x8002000e
#define MAX_NAMES       4096

struct range_name {
	uint64_t va, len;
	char name[32];
};
static struct range_name g_names[MAX_NAMES];
static unsigned g_nnames;

static void name_range(uint64_t va, uint64_t len, const char *name)
{
	unsigned w = 0;
	for (unsigned i = 0; i < g_nnames; i++)     /* drop the older names inside the range */
		if (!(g_names[i].va >= va && g_names[i].va + g_names[i].len <= va + len))
			g_names[w++] = g_names[i];
	g_nnames = w;
	if (g_nnames < MAX_NAMES) {
		struct range_name *r = &g_names[g_nnames++];
		r->va = va, r->len = len;
		snprintf(r->name, sizeof r->name, "%s", name);
	}
}

/* The names over [va, va + len) go with the mappings removed there (an unmap, a fixed map or
 * reservation over memory in use, a direct release's views): VirtualQuery reports a name as a field
 * of the mapping it describes (research/libkernel-spec/memory-ranges.md), and the table kept names by
 * address only, so a later map at the address showed an unmapped range's name (title F, 2026-12-02).
 * A name reaching past the range keeps its parts outside it, in its place in the table (vq_name takes
 * the last match: the newer name). Whether the console keeps a name on a range that a larger
 * reservation holds again is not measured; it goes here as with every removed mapping. */
static void name_drop(uint64_t va, uint64_t len)
{
#if KMEM_NAME_MUTATION == 1             /* control (make check): the names kept by address, as before */
	(void)va, (void)len;
	return;
#else
	uint64_t end = va + len;
	bool gone = false;
	for (unsigned i = 0; i < g_nnames; i++) {
		struct range_name *r = &g_names[i];
		uint64_t s = r->va, e = r->va + r->len;
		if (e <= va || s >= end)
			continue;
		if (s < va && e > end) {        /* both sides stay: the part above becomes the next entry */
			if (g_nnames < MAX_NAMES) {
				memmove(r + 2, r + 1, (g_nnames - i - 1) * sizeof *r);
				g_nnames++;
				r[1] = r[0];
				r[1].va = end, r[1].len = e - end;
				i++;
			} else {
				static bool told;
				if (!told)
					printf("[memory] the range names' table is full (%u, not a console limit): the name \"%s\" "
					       "above %#" PRIx64 " is lost (said once)\n", (unsigned)MAX_NAMES, r->name, end);
				told = true;
			}
			r->len = va - s;
		} else if (s < va) {
			r->len = va - s;
		} else if (e > end) {
			r->va = end, r->len = e - end;
		} else {
			r->len = 0;
			gone = true;
		}
	}
	if (!gone)
		return;
	unsigned w = 0;
	for (unsigned i = 0; i < g_nnames; i++)
		if (g_names[i].len)
			g_names[w++] = g_names[i];
	g_nnames = w;
#endif
}

int sceKernelSetVirtualRangeName(const void *addr, uint64_t len, const char *name)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %#" PRIx64 ", \"%s\"", addr, len, name ? name : "(null)");
	uint64_t va = (uint64_t)(uintptr_t)addr;
	if (!name)
		return SCE_EFAULT;
	if (!addr || !len || va + len < va)
		return SCE_EINVAL;
	name_range(va, len, name);
	return 0;
}

/* ---- flexible memory ---- */

/* sceKernelMapNamedFlexibleMemory (libkernel-spec/memory-map.md; AnyPS5 Export.cpp:144-173, 325-330,
 * DirectMemory.cpp:1202-1229; Kyty Memory.cpp:421-485): zeroed process-private memory from the
 * flexible budget, placed as a direct map is (choose_va), named. Anonymous private mmap; with GPU
 * bits in prot (0x30) also a userptr BO mapped at the same GPU address (the sources make it
 * GPU-visible; docs/DECISIONS.md 2026-11-07). EINVAL: len 0 or not a 16 KiB multiple, undefined
 * prot bits, unknown flags; ENOMEM: over budget, or fixed + no-overwrite on an occupied range.
 * A fixed map inside a reservation over mappings made there replaces them as map_direct does (S4a).
 * Not yet: a fixed map over existing memory outside a reservation without no-overwrite (AnyPS5
 * replaces it and reuses the budget): refused with a log line. The budget counts Ariel's flexible
 * maps only; AnyPS5 also charges the loaded images' segments (Export.cpp:144-173): not done, logged
 * at the first map. */
static uint64_t g_flex_used;
/* set by the first sceKernelReleaseFlexibleMemory of a nonzero length: whether the console returns
 * released bytes to the budget is not measured (libkernel-spec/memory-map.md,
 * sceKernelReleaseFlexibleMemory), so a map over the budget after one stops by name */
static bool g_flex_released;

static int map_flexible_aligned(void **addr, size_t len, int prot, int flags, const char *name, uint64_t align)
{
	if (!addr || !len || len % PS5_PAGE || (prot & ~0x3f7) || (flags & ~(0x10 | 0x80 | 0x400000)))
		return SCE_EINVAL;
	if (g_flex_used + len > g_ariel.flexible_size && g_flex_released)
		ariel_stop("flexible map over the budget after a sceKernelReleaseFlexibleMemory: whether the "
			   "console gives released bytes back to the budget is not measured (not supported yet)\n");
	if (g_flex_used + len > g_ariel.flexible_size) {
		printf("[memory] flexible map of %#zx: over the budget (%#" PRIx64 " of %#" PRIx64 " used)\n", len,
		       g_flex_used, g_ariel.flexible_size);
		return SCE_ENOMEM;
	}
	uint64_t va;
	bool in_resv;
	int e = choose_va(*addr, len, align, flags, &va, &in_resv);
	if (e)
		return e;
	if ((flags & 0x10) && !in_resv && !arena_free(va, len)) {
		printf("[memory] flexible map fixed at %#" PRIx64 " over existing memory: not supported yet\n", va);
		return SCE_ENOMEM;
	}
	/* Inside a reservation a fixed map may cover mappings made there (choose_va places it without a
	 * check; a hint is placed there only while nothing is mapped in the range). The rule is
	 * map_direct's (AnyPS5 5e58891 DirectMemory.cpp:1150-1158): without no-overwrite (0x80) the
	 * mappings the range covers are unmapped first by sceKernelMunmap's code (replace: every
	 * reservation in the range kept, one the range covers exactly included; a direct or CPU-only
	 * flexible mapping reaching past the range cut there, the direct memory still allocated); with 0x80 a
	 * mapping in the range is ENOMEM (a range only reserved is not a conflict). Before, the map went
	 * over the covered record and left it in g_maps (TODO/part3-title-d.md, S4a). */
#if KMEM_OVERLAP_MUTATION == 1          /* control (make check): the overlap check skipped, as before */
	bool over = false;
#else
	bool over = in_resv && maps_overlap(va, len);
#endif
	if (over && (flags & 0x80)) {
		printf("[memory] flexible map fixed at %#" PRIx64 " with no-overwrite over a mapping inside a reservation: "
		       "ENOMEM\n", va);
		return SCE_ENOMEM;
	}
	if (over) {
		printf("[memory] flexible map of %#zx fixed at %#" PRIx64 ": the range is in use, what it covers is unmapped "
		       "first\n", len, va);
		int r = munmap_locked((void *)(uintptr_t)va, len, "sceKernelMapFlexibleMemory (a fixed map over memory in use)", true);
		if (r)
			return r;
	}
	if (g_maps.n == MAX_MAPS) {
		printf("[memory] flexible map of %#zx: Ariel's table of mappings is full (%u records, not a console "
		       "limit); ENOMEM\n", len, g_maps.n);
		return SCE_ENOMEM;
	}
	int hp = (prot & PS5_PROT_READS ? PROT_READ : 0) | (prot & PS5_PROT_WRITES ? PROT_WRITE | PROT_READ : 0) |
		 (prot & 4 ? PROT_EXEC | PROT_READ : 0);
	void *p = mmap((void *)(uintptr_t)va, len, hp ? hp : PROT_NONE,
		       MAP_PRIVATE | MAP_ANONYMOUS | (in_resv ? MAP_FIXED : MAP_FIXED_NOREPLACE), -1, 0);
	if (p == MAP_FAILED || (uint64_t)(uintptr_t)p != va) {
		if (p != MAP_FAILED)
			munmap(p, len);
		printf("[memory] flexible map at %#" PRIx64 ": the host refused the address\n", va);
		return SCE_ENOMEM;
	}
	struct kmr_rec *m = kmr_new(&g_maps);  /* linked once the map is made; back to the pool if not */
	m->va = va, m->len = len;
	m->serial = ++g_serial, m->ps5_prot = prot;
	if (prot & 0x30) {
		uint64_t got = 0;
		if (amdgpu_create_bo_from_user_mem(g_ariel.dev->dev, p, len, &m->bo)) {
			munmap(p, len);
			kmr_discard(&g_maps, m);
			printf("[memory] flexible map at %#" PRIx64 ": the userptr BO was refused\n", va);
			return SCE_ENOMEM;
		}
		if (amdgpu_va_range_alloc(g_ariel.dev->dev, amdgpu_gpu_va_range_general, len, PS5_PAGE, va, &got, &m->vh,
					  0) || got != va) {
			if (m->vh)
				amdgpu_va_range_free(m->vh);
			m->vh = NULL;
		}
		if (amdgpu_bo_va_op(m->bo, 0, len, va, 0, AMDGPU_VA_OP_MAP)) {
			if (m->vh)
				amdgpu_va_range_free(m->vh);
			amdgpu_bo_free(m->bo);
			munmap(p, len);
			kmr_discard(&g_maps, m);
			printf("[memory] flexible map at %#" PRIx64 ": the GPU VM refused the address\n", va);
			return SCE_ENOMEM;
		}
	}
	tbl_wlock();
	kmr_link(&g_maps, m);
	tbl_wunlock();
	if (!g_flex_used)
		printf("[memory] note: the flexible budget does not charge the loaded images (AnyPS5 does)\n");
	g_flex_used += len;
	if (name)
		name_range(va, len, name);
	printf("[memory] mapped flexible %#zx at %#" PRIx64 " for the CPU%s, prot %#x%s%s (budget %#" PRIx64 " of %#" PRIx64
	       " used)\n", len, va, prot & 0x30 ? " and the GPU (userptr)" : " only", prot, name ? ", name " : "",
	       name ? name : "", g_flex_used, g_ariel.flexible_size);
	*addr = p;
	return 0;
}

static int map_flexible(void **addr, size_t len, int prot, int flags, const char *name)
{
	return map_flexible_aligned(addr, len, prot, flags, name, 0);
}

int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name)
{
	MEM_LOCK();
	ARIEL_CALL("%p (%p), %#zx, %#x, %#x, \"%s\"", (void *)addr, addr ? *addr : NULL, len, prot, flags,
		   name ? name : "");
	return map_flexible(addr, len, prot, flags, name);
}

/* ...Internal: clears flag 0x8000 (meaning not in the sources), then the same (AnyPS5
 * Export.cpp:332-335) */
int sceKernelMapNamedFlexibleMemoryInternal(void **addr, size_t len, int prot, int flags, const char *name)
{
	MEM_LOCK();
	ARIEL_CALL("%p (%p), %#zx, %#x, %#x, \"%s\"", (void *)addr, addr ? *addr : NULL, len, prot, flags,
		   name ? name : "");
	return map_flexible(addr, len, prot, flags & ~0x8000, name);
}

/* sceKernelMapFlexibleMemory (libkernel-spec/memory-map.md; AnyPS5 1891347 Export.cpp:419-426;
 * Kyty Memory.cpp:487-490; shadPS4 4788f0b memory.cpp:350-352): the unnamed form of the named map.
 * Flag 0x8000 is cleared as the Internal form clears it: AnyPS5 accepts and ignores it here because
 * a retail title (PPSA22520's SDK 9 libc heap) passes it and uses the mapping, while a payload
 * process on a PS5 (13.60) had it refused (AnyPS5 docs/dev/debt/libkernel.md:122); Ariel follows the
 * title's evidence. Its meaning is not in the sources. Every other check is the named map's */
int sceKernelMapFlexibleMemory(void **addr, size_t len, int prot, int flags)
{
	MEM_LOCK();
	ARIEL_CALL("%p (%p), %#zx, %#x, %#x", (void *)addr, addr ? *addr : NULL, len, prot, flags);
	return map_flexible(addr, len, prot, flags & ~0x8000, NULL);
}

/* sceKernelReleaseFlexibleMemory(addr, len) (libkernel-spec/memory-map.md; AnyPS5 1891347
 * Export.cpp:486-491, docs/dev/debt/libkernel.md:88): EINVAL for a null or unaligned address, an
 * unaligned length or a range past the top of the address space. Releasing does not unmap: on a PS5
 * (13.60) the memory could still be read afterwards, data and protection unchanged, and mapping
 * there at a fixed address without overwriting was ENOMEM. So the pages are left as they are, as
 * AnyPS5 leaves them. There is no measurement of the flexible budget; Ariel keeps the bytes charged
 * until the range is unmapped, and a later map that would go over the budget stops by name
 * (map_flexible_aligned). Length 0: AnyPS5 answers 0, shadPS4 4788f0b memory.cpp:913-918 EINVAL;
 * unmeasured, so it stops by name */
int sceKernelReleaseFlexibleMemory(void *addr, size_t len)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %#zx", addr, len);
	uint64_t va = (uint64_t)(uintptr_t)addr;
	if (!va || va % PS5_PAGE || len % PS5_PAGE || len > UINT64_MAX - va)
		return SCE_EINVAL;
	if (!len)
		ariel_stop("sceKernelReleaseFlexibleMemory: length 0 (AnyPS5 answers 0, shadPS4 EINVAL; the "
			   "console is not measured)\n");
	g_flex_released = true;
	return 0;
}

/* ---- the quarantine of a removed flexible mapping's host pages ---- */

/*
 * sdk/PROPOSAL-vm-unmap-sync/proposal.md, "Safety", flexible memory. A flexible mapping's GPU side is
 * a userptr BO whose host pages are not pinned (linux v6.18.62 amdgpu_hmm.c:210, hmm_range_fault).
 * Ariel lists no userptr BO in a submission (agc_submit.c stops a walked range in userptr memory),
 * and the BO's notifier goes with the BO (below), so nothing waits before the host pages go: until
 * the GPU VM's clear has run (on the stock kernel after the VM's submissions, with the proposal's
 * 1A at once), a buffer that reaches the range through a descriptor could write pages Linux has
 * given to someone else. So a removal while a title buffer handed over before it is
 * still pending moves the range's pages into the quarantine (mremap MREMAP_MAYMOVE | MREMAP_FIXED:
 * the page-table entries move, the pages stay, linux v6.18.62 mm/mremap.c:791-868 move_page_tables,
 * move_ptes), a PROT_NONE reservation of addresses the host chooses at the first use (outside the
 * arena: the host places a map top down from its mmap base). The title's address is free at once.
 * A range goes back to the reservation (its pages freed) once every buffer handed over before its
 * removal has finished (agc_submit.c ariel_agc_submit_finished: each queue's last buffer carried out,
 * its fence reached): after the next buffer that finishes (the worker calls
 * ariel_direct_quarantine_drain) and at every later removal. Nothing waits on the CPU.
 * Order: the BO is freed first. Its last GEM reference goes with it (the userptr ioctl keeps only
 * the handle's, amdgpu_gem.c:587-588; no submission holds one: the BO is in no BO list, and a CS's
 * references end with its ioctl, amdgpu_cs.c:1410, 1435), and amdgpu_gem.c:156-161
 * amdgpu_gem_object_free removes the userptr notifier (amdgpu_hmm_unregister). A move under the
 * notifier waits with no timeout for every fence of the VM: the reservation it waits on is the
 * root page directory's (amdgpu_hmm.c:80-82 bo->parent, set at amdgpu_gem.c:550).
 * At the process's end the reservation goes with the address space (the run's settle waits for the
 * buffers first, loader/ariel_run.c). The bytes held there are outside the flexible budget.
 */
#define QUAR_VA  (8ull << 30)   /* host addresses reserved: no RAM until a range moves in */
#define MAX_QUAR 256
struct quar {
	uint64_t va, len;
	struct agc_mark mark;
};
static struct quar g_quar[MAX_QUAR];    /* sorted by address */
static unsigned g_nquar;                /* also read without the lock (the worker's first look) */
static uint64_t g_quar_base;

/* the ranges whose buffers all finished go back to the reservation; g_mem held */
static void quarantine_drain_locked(void)
{
	for (unsigned i = 0; i < g_nquar;) {
		struct quar *q = &g_quar[i];
		if (!ariel_agc_submit_finished(&q->mark)) {
			i++;
			continue;
		}
		if (mmap((void *)(uintptr_t)q->va, q->len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
			 -1, 0) == MAP_FAILED)
			ariel_stop("the quarantine of removed flexible memory: the host refused to release a range\n");
		printf("[memory] quarantine: %#" PRIx64 " at %#" PRIx64 " released (the buffers before its removal "
		       "finished)\n", q->len, q->va);
		memmove(q, q + 1, (g_nquar - i - 1) * sizeof *q);
		__atomic_store_n(&g_nquar, g_nquar - 1, __ATOMIC_RELEASE);
	}
}

void ariel_direct_quarantine_drain(void)
{
	if (!__atomic_load_n(&g_nquar, __ATOMIC_ACQUIRE))
		return;
	ariel_defer_begin();
	if (pthread_mutex_trylock(&g_mem)) {
		ariel_defer_end();
		return;
	}
	quarantine_drain_locked();
	pthread_mutex_unlock(&g_mem);
	ariel_defer_end();
}

/* for the tests: the quarantined ranges, at most max; how many */
unsigned ariel_direct_quarantined(uint64_t *va, uint64_t *len, unsigned max)
{
	MEM_LOCK();
	for (unsigned i = 0; i < g_nquar && i < max; i++)
		va[i] = g_quar[i].va, len[i] = g_quar[i].len;
	return g_nquar;
}

/* The host pages of [va, va + len), a flexible mapping whose userptr BO was just freed: moved to the
 * quarantine when a title buffer handed over before now is pending (true), else left for the
 * caller to unmap (false). The range may be several host mappings (an mprotect of a part splits
 * one); on 6.18 one same-size MREMAP_MAYMOVE | MREMAP_FIXED call moves them all (mm/mremap.c
 * remap_move, about lines 1850-1930). Older kernels move one mapping per call (EFAULT otherwise):
 * the halving of a refused piece, down to a 16 KiB page, is a fallback kept for them. Any other
 * refusal, or a piece still refused at 16 KiB, stops the run. g_mem held. */
static bool quarantine_put(uint64_t va, uint64_t len)
{
#if KMEM_QUARANTINE_MUTATION == 1       /* control (make check): the pages unmapped, as before */
	(void)va, (void)len, (void)g_quar_base;
	return false;
#else
	quarantine_drain_locked();              /* a later removal: what finished goes first */
	struct agc_mark mark;
	if (!ariel_agc_submit_mark(&mark))
		return false;
	if (!g_quar_base) {
		void *p = mmap(NULL, QUAR_VA, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (p == MAP_FAILED)
			ariel_stop("the quarantine of removed flexible memory: the host refused its addresses\n");
		g_quar_base = (uint64_t)(uintptr_t)p;
	}
	unsigned at = 0;
	uint64_t to = g_quar_base;
	for (; at < g_nquar && g_quar[at].va < to + len; at++)    /* first fit, in address order */
		to = g_quar[at].va + g_quar[at].len;
	if (g_nquar == MAX_QUAR || to + len > g_quar_base + QUAR_VA)
		ariel_stop("the quarantine of removed flexible memory is full: buffers handed over before the removals "
			   "are still pending (not supported yet)\n");
	for (uint64_t done = 0, step = len; done < len;) {
		if (mremap((void *)(uintptr_t)(va + done), step, step, MREMAP_MAYMOVE | MREMAP_FIXED,
			   (void *)(uintptr_t)(to + done)) != MAP_FAILED) {
			done += step;
			step = len - done;
		} else if (errno == EFAULT && step > PS5_PAGE) {
			step = step / 2 / PS5_PAGE * PS5_PAGE;
		} else {
			ariel_stop("the quarantine of removed flexible memory: the host refused to move a range\n");
		}
	}
	memmove(&g_quar[at + 1], &g_quar[at], (g_nquar - at) * sizeof g_quar[0]);
	g_quar[at] = (struct quar){ to, len, mark };
	__atomic_store_n(&g_nquar, g_nquar + 1, __ATOMIC_RELEASE);
	printf("[memory] quarantine: the pages of flexible %#" PRIx64 " at %#" PRIx64 " moved to %#" PRIx64 " until the "
	       "title's buffers handed over before now finish\n", len, va, to);
	return true;
#endif
}

/* A flexible mapping leaves (already out of the GPU VM): its userptr BO is freed, then its host
 * pages go to the quarantine if a buffer may still reach them (quarantine_put); the order is the
 * quarantine's. The caller unmaps the range or reserves it again. */
static void flexible_release(const struct kmr_rec *m)
{
	if (!m->bo)
		return;
#if KMEM_QUARANTINE_MUTATION == 2       /* control (make check): the pages moved before the BO is freed */
	quarantine_put(m->va, m->len);
	amdgpu_bo_free(m->bo);
#else
	amdgpu_bo_free(m->bo);
	quarantine_put(m->va, m->len);
#endif
}

/* ---- reservations ---- */

/* A fixed reservation without no-overwrite (0x80) over memory in use: the mappings in the range go
 * and the range is reserved, as FreeBSD's MAP_FIXED replaces what it covers and AnyPS5 does
 * (DirectMemory.cpp:1628-1635, RemapFixedIntoRegistered); the direct memory stays allocated (the
 * pool backs it still, as for sceKernelMunmap, libkernel-spec/memory-ranges.md). Title A reserves again a 1 MiB block of its
 * own heap this way (20261107-195359-system), title D single 64 KiB pages inside its 512 KiB
 * mappings (2026-11-22): a direct mapping reaching past the range is cut there and its rest stays
 * mapped (cut_map; AnyPS5 DirectMemory.cpp:632-642 EraseMappings), as is a CPU-only flexible one.
 * Ariel keeps a reservation that already holds the range; a GPU-visible flexible mapping, a
 * module's image or a reservation crossing the
 * range's edge, or memory outside the arena, stops the run (not supported yet). The title's
 * queued GPU buffers are not waited for (Amendment 1, A1, above release_direct); a range holding
 * what they still name stops the run (unmap_named), as sceKernelMunmap does. */
static int reserve_over(uint64_t va, uint64_t len, void **addr)
{
	uint64_t end = va + len;
	if (va < 0x10000 || end > ARENA_END || (va < HOLE_END && end > HOLE_START))
		ariel_stop("sceKernelReserveVirtualRange: a fixed reservation over memory outside the arena (not supported yet)\n");
	bool held = false;
	for (unsigned i = 0; i < g_nresv; i++) {
		const struct reservation *r = &g_resv[i];
		if (r->va < end && va < r->va + r->len) {
			if (va >= r->va && end <= r->va + r->len)
				held = true;
			else
				ariel_stop("sceKernelReserveVirtualRange: a fixed reservation crossing a reservation's edge (not supported yet)\n");
		}
	}
	if (!held && g_nresv == MAX_RESV)
		return SCE_ENOMEM;
#if KMEM_NAMED_MUTATION != 2            /* control (make check): the reservation's B1 check left out */
	unmap_named("sceKernelReserveVirtualRange (a fixed reservation over memory in use)", va, len);
#endif
	int ph = ph_to(PH_LOOKUP);
	cut_maps(va, end, "sceKernelReserveVirtualRange (a fixed reservation over memory in use)");
	unsigned removed = 0, k = maps_inside(va, end);
	uint64_t flex = 0;
	for (unsigned i = 0; i < k; i++) {
		struct kmr_rec *m = g_mscratch[i];
		ph_to(PH_KERNEL);
		if (gpu_unmap(m))
			ariel_stop("sceKernelReserveVirtualRange: the GPU VM refused an unmap\n");
		if (m->vh)
			amdgpu_va_range_free(m->vh);
		if (!m->direct) {           /* flexible: its userptr BO goes, its bytes return to the budget */
			flexible_release(m);
			flex += m->len;
		}
		ph_to(PH_LOOKUP);
		tbl_wlock();
		kmr_remove(&g_maps, m);
		tbl_wunlock();
		removed++;
	}
	g_flex_used -= flex;
	name_drop(va, len);
	ph_to(PH_KERNEL);
	void *p = mmap((void *)(uintptr_t)va, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
	if (p == MAP_FAILED || (uint64_t)(uintptr_t)p != va)
		ariel_stop("sceKernelReserveVirtualRange: the host refused to replace the range\n");
	if (!held) {
		struct reservation *r = &g_resv[g_nresv];
		memset(r, 0, sizeof *r);
		uint64_t got = 0;
		if (amdgpu_va_range_alloc(g_ariel.dev->dev, amdgpu_gpu_va_range_general, len, PS5_PAGE, va, &got, &r->vh, 0) ||
		    got != va) {
			if (r->vh)
				amdgpu_va_range_free(r->vh);
			r->vh = NULL;
		}
		r->va = va, r->len = len;
		g_nresv++;
	}
	ph_to(ph);
	g_win.n[MK_RESERVE]++, g_win.over_resv++;
	MEM_LINE(MK_RESERVE, "[memory] reserved %#" PRIx64 " at %#" PRIx64 " over memory in use: %u mapping piece(s) "
		 "removed%s, the direct memory kept\n", len, va, removed, held ? ", inside the reservation that held it" : "");
	*addr = p;
	return 0;
}

/* sceKernelMunmap(addr, len) (libkernel-spec/memory-ranges.md; AnyPS5 Export.cpp:343-350, DirectMemory.cpp:1615-1622;
 * Kyty Memory.cpp:492-535): EINVAL for a null address, a length of 0 or not a 16 KiB multiple; else
 * every mapping and reservation in the range goes, a range with nothing in it included: a direct
 * view leaves the GPU VM and the host (its memory stays allocated, the pool backs it), a
 * flexible one frees its userptr BO and returns its bytes to the budget, a reservation frees its GPU
 * VA. The host range is unmapped, or put back to reserved PROT_NONE where a reservation larger than
 * the range still holds it (what the console does to such a reservation is open, libkernel-spec/memory-ranges.md). The
 * title's queued GPU buffers are not waited for (Amendment 1, A1, above release_direct); a range
 * holding what they still name stops the run (unmap_named). A
 * direct mapping reaching past the range is cut there and its rest stays mapped (cut_map; AnyPS5
 * DirectMemory.cpp:632-642, :1126-1142), as is a CPU-only flexible one. A GPU-visible flexible
 * mapping, a module's image or a reservation crossing the range's edge, or a range outside the
 * arena, stops the run (not supported yet). */

static void munmap_stop(const char *who, const char *what)
{
	char why[200];
	snprintf(why, sizeof why, "%s: %s (not supported yet)\n", who, what);
	ariel_stop(why);
}

/* B1 (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1): a title that removes memory its queued GPU
 * work still names, the tessellation factor ring with graphics buffers queued or the label of a wait
 * the submission worker carries on the CPU, stops here by name, at the call that is the title's bug,
 * instead of the preamble's later stop on the ring or the worker's fault on the label. What the
 * console does then (the GPU reading an unmapped address) is not sourced, so it is a stop. Asked
 * under g_mem before anything changes; ariel_agc_submit_names takes the queues' lock briefly after
 * it (the order g_mem -> g_qlock, agc_submit.c). */
static void unmap_named(const char *who, uint64_t va, uint64_t len)
{
	uint64_t at;
	int k = ariel_agc_submit_names(va, len, &at);
	if (!k)
		return;
	char why[320];
	snprintf(why, sizeof why, "%s: [%#" PRIx64 ", %#" PRIx64 ") holds %s at %#" PRIx64 " (not supported: the "
		 "title's queued GPU work still names it)\n", who, va, va + len,
		 k == 1 ? "the tessellation factor ring (sceAgcDriverSetTFRing; graphics buffers queued)"
			: "the label of a wait carried on the CPU", at);
	ariel_stop(why);
}

/* replace: called by a fixed map over memory in use (map_direct, map_flexible_aligned): only the
 * mappings go; every reservation in the range stays, one the range covers exactly or wholly
 * included, its host range reserved again (PROT_NONE) for the map that follows. A map inside a
 * reservation keeps it in Ariel's model (the maps are checked before the reservations), so a
 * replacing map does too; a later munmap removes it as before. */
static int munmap_locked(void *addr, size_t len, const char *who, bool replace)
{
	uint64_t va = (uint64_t)(uintptr_t)addr, end = va + len;
	if (!va || !len || len % PS5_PAGE)
		return SCE_EINVAL;
	if (va < 0x10000 || end > ARENA_END || (va < HOLE_END && end > HOLE_START))
		munmap_stop(who, "a range outside the arena");
#if KMEM_WAIT_MUTATION == 1
	wait_mutation();
#endif
	unmap_named(who, va, len);
	bool held = false;
	int ph = ph_to(PH_LOOKUP);
	for (unsigned i = 0; i < g_nresv; i++) {
		const struct reservation *r = &g_resv[i];
		if (r->va < end && va < r->va + r->len && !(r->va >= va && r->va + r->len <= end)) {
			if (va >= r->va && end <= r->va + r->len)
				held = true;
			else
				munmap_stop(who, "a range crossing a reservation's edge");
		}
	}
	cut_maps(va, end, who);
	unsigned removed = 0, resv = 0, k = maps_inside(va, end);
	uint64_t flex = 0;
	for (unsigned i = 0; i < k; i++) {
		struct kmr_rec *m = g_mscratch[i];
		ph_to(PH_KERNEL);
		if (gpu_unmap(m))
			ariel_stop("sceKernelMunmap: the GPU VM refused an unmap\n");
		if (m->vh)
			amdgpu_va_range_free(m->vh);
		if (!m->direct) {
			flexible_release(m);
			flex += m->len;
		}
		ph_to(PH_LOOKUP);
		tbl_wlock();
		kmr_remove(&g_maps, m);
		tbl_wunlock();
		removed++;
	}
	g_flex_used -= flex;
	name_drop(va, len);
#if KMEM_RESV_MUTATION == 1             /* control (make check): a replacing map removes the reservations, as before */
	replace = false;
#endif
	for (unsigned i = 0; i < g_nresv && !replace;) {
		struct reservation *r = &g_resv[i];
		if (!(r->va >= va && r->va + r->len <= end)) {
			i++;
			continue;
		}
		if (r->vh)
			PH(PH_KERNEL, amdgpu_va_range_free(r->vh));
		memmove(r, r + 1, (g_nresv - i - 1) * sizeof *r);
		g_nresv--;
		resv++;
	}
	ph_to(PH_KERNEL);
	if (held) {
		mmap((void *)(uintptr_t)va, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
	} else {
		munmap((void *)(uintptr_t)va, len);
		for (unsigned i = 0; i < g_nresv && replace; i++)       /* the kept ones inside the range */
			if (g_resv[i].va >= va && g_resv[i].va + g_resv[i].len <= end)
				mmap((void *)(uintptr_t)g_resv[i].va, g_resv[i].len, PROT_NONE,
				     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
	}
	ph_to(ph);
	g_win.n[MK_MUNMAP]++;
	MEM_LINE(MK_MUNMAP, "[memory] munmap %#zx at %#" PRIx64 ": %u mapping piece(s) and %u reservation(s) removed%s; "
		 "the direct memory kept\n", len, va, removed, resv,
		 held ? ", the range reserved again (a reservation holds it)" : "");
	return 0;
}

int sceKernelMunmap(void *addr, size_t len)
{
	ARIEL_CALL("%p, %#zx", addr, len);
	MEM_OP(MK_MUNMAP);
	return munmap_locked(addr, len, "sceKernelMunmap", false);
}

/* sceKernelReserveVirtualRange(addr, len, flags, alignment) (libkernel-spec/memory-ranges.md; AnyPS5 Export.cpp:377-381,
 * DirectMemory.cpp:1624-1651; not in Kyty): EINVAL for len 0 or not a 16 KiB multiple; placed as a
 * map (fixed with flag 0x10); a fixed range already in use without 0x80 replaces it (reserve_over);
 * with 0x80, ENOMEM (FreeBSD's MAP_EXCL answer, as for the maps here). */
int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment)
{
	MEM_OP(MK_RESERVE);
	ARIEL_CALL("%p (%p), %#zx, %#x, %#zx", (void *)addr, addr ? *addr : NULL, len, flags, alignment);
	if (!addr || !len || len % PS5_PAGE || (alignment && alignment % PS5_PAGE) || (flags & ~(0x10 | 0x80 | 0x400000)))
		return SCE_EINVAL;
	if (g_nresv == MAX_RESV)
		return SCE_ENOMEM;
	uint64_t va;
	bool in_resv;
	int e = choose_va(*addr, len, alignment, flags, &va, &in_resv);
	if (e)
		return e;
	bool fixed = *addr && (flags & 0x10), noover = flags & 0x80;
	int ph = ph_to(PH_LOOKUP);
	bool in_use = in_resv || !arena_free(va, len);  /* asked once (twice before; arena_free changes nothing) */
	ph_to(ph);
	if (in_use && fixed && !noover)
		return reserve_over(va, len, addr);
	if (in_use) {
		printf("[memory] reservation of %#zx at %#" PRIx64 ": the range is in use\n", len, va);
		return SCE_ENOMEM;
	}
	ph = ph_to(PH_KERNEL);
	void *p = mmap((void *)(uintptr_t)va, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE,
		       -1, 0);
	if (p == MAP_FAILED || (uint64_t)(uintptr_t)p != va) {
		if (p != MAP_FAILED)
			munmap(p, len);
		ph_to(ph);
		printf("[memory] reservation of %#zx at %#" PRIx64 ": the host refused the address\n", len, va);
		return SCE_ENOMEM;
	}
	struct reservation *r = &g_resv[g_nresv];
	memset(r, 0, sizeof *r);
	uint64_t got = 0;
	if (amdgpu_va_range_alloc(g_ariel.dev->dev, amdgpu_gpu_va_range_general, len, PS5_PAGE, va, &got, &r->vh, 0) ||
	    got != va) {
		if (r->vh)
			amdgpu_va_range_free(r->vh);
		r->vh = NULL;
	}
	ph_to(ph);
	r->va = va, r->len = len;
	g_nresv++;
	g_win.n[MK_RESERVE]++;
	MEM_LINE(MK_RESERVE, "[memory] reserved %#zx at %#" PRIx64 " (no memory; GPU VA %s)\n", len, va,
		 r->vh ? "held in libdrm's manager" : "outside libdrm's manager");
	*addr = p;
	return 0;
}

/* ---- queries ---- */

/* sceKernelVirtualQuery's answer, 72 bytes (research/clean-room/kernel_direct.md 2.4, "The info";
 * research/libkernel-spec/memory-ranges.md "Layout") */
struct virtual_query_info {
	uint64_t start, end, offset;
	int32_t protection, memory_type;
	uint8_t bits;               /* 0 is_flexible, 1 is_direct, 2 is_stack, 3 is_pooled, 4 is_committed, ... */
	char name[32];
	uint8_t gpu_mask_id, reserved2;
};
_Static_assert(sizeof(struct virtual_query_info) == 72, "AnyPS5 SceTypes.hpp VirtualQueryInfo");
_Static_assert(__builtin_offsetof(struct virtual_query_info, name) == 33, "AnyPS5 SceTypes.hpp");
_Static_assert(__builtin_offsetof(struct virtual_query_info, gpu_mask_id) == 65, "AnyPS5 SceTypes.hpp");
#define SCE_EACCES      0x8002000d
#define VQ_FLEXIBLE     0x01
#define VQ_DIRECT       0x02
#define VQ_COMMITTED    0x10

/* the name sceKernelSetVirtualRangeName gave the range holding va into out (32 bytes, left as it is
 * when none): where names overlap the one later in g_names is the newer (name_range appends, and
 * name_drop keeps an entry's place), so the last match wins */
static void range_name_at(uint64_t va, char out[32])
{
	const struct range_name *hit = NULL;
	for (unsigned i = 0; i < g_nnames; i++)
		if (va >= g_names[i].va && va - g_names[i].va < g_names[i].len)
			hit = &g_names[i];
	if (hit)
		memcpy(out, hit->name, 32);
}

/* The host's own region holding va, from /proc/self/maps (Linux proc(5): "start-end perms ..."
 * per line, address order): its bounds and r/w/x; false when no line holds va or the map cannot be
 * read. For memory Ariel neither mapped nor reserved (a thread's stack, a module's image). */
static bool host_region(uint64_t va, uint64_t *lo, uint64_t *hi, bool *r, bool *w, bool *x)
{
	FILE *f = fopen("/proc/self/maps", "r");
	if (!f)
		return false;
	char line[512];
	bool found = false;
	while (!found && fgets(line, sizeof line, f)) {
		unsigned long long a, b;
		char perm[5] = "";
		if (sscanf(line, "%llx-%llx %4s", &a, &b, perm) == 3 && va >= a && va < b) {
			*lo = a, *hi = b;
			*r = perm[0] == 'r', *w = perm[1] == 'w', *x = perm[2] == 'x';
			found = true;
		}
		/* a line longer than the buffer: skip its rest, so its tail is not read as a line */
		while (!strchr(line, '\n') && fgets(line, sizeof line, f))
			;
	}
	fclose(f);
	return found;
}

/* sceKernelVirtualQuery(addr, flags, info, info_size) (research/clean-room/kernel_direct.md 2.4):
 * EINVAL for a null info or a size below 72; else info zeroed and filled from, in this order, a
 * mapping Ariel made (with flag bit 0 the lowest one above when none holds addr), a reservation, or
 * the host's region (EACCES when that is unreadable or there is none). Ariel's mappings before its
 * reservations: a map inside a reservation replaces the reservation's pages there (memory-ranges.md).
 * A loaded module's image is the host's region here, not a mapping the title made (2.4, 3). */
int sceKernelVirtualQuery(const void *addr, int flags, struct virtual_query_info *info, uint64_t info_size)
{
	MEM_LOCK();
	ARIEL_CALL_HOT("%p, %#x, %p, %#" PRIx64, addr, flags, (void *)info, info_size);
	if (!info || info_size < sizeof *info)
		return SCE_EINVAL;
	memset(info, 0, sizeof *info);
	uint64_t va = (uint64_t)(uintptr_t)addr;
	const struct kmr_rec *m = map_at(va);
	if (m && m->image)
		m = NULL;
	if (!m && (flags & 1)) {
		m = kmr_above(&g_maps, va);
		while (m && m->image)
			m = kmr_next(m);
	}
	if (m) {
		uint64_t s, e;
		kmr_extent(m, &s, &e);
		info->start = s, info->end = e;
		info->protection = m->ps5_prot;
		info->bits = VQ_COMMITTED | (m->direct ? VQ_DIRECT : VQ_FLEXIBLE);
		if (m->direct) {
			info->memory_type = m->type;
			/* one map call maps consecutive offsets at consecutive addresses: the offset at s */
			info->offset = m->direct_off - (m->va - s);
		}
		range_name_at(va >= s ? va : s, info->name);
		return 0;
	}
	const struct reservation *r = resv_holding(va, 1);
	if (r) {
		info->start = r->va, info->end = r->va + r->len;
		return 0;
	}
	uint64_t lo, hi;
	bool rd, wr, ex;
	if (!host_region(va, &lo, &hi, &rd, &wr, &ex) || !rd)
		return SCE_EACCES;
	info->start = lo, info->end = hi;
	info->protection = 1 | (wr ? 2 : 0) | (ex ? 4 : 0);
	info->bits = VQ_FLEXIBLE | VQ_COMMITTED;
	range_name_at(va, info->name);
	return 0;
}

/* sceKernelMprotect(addr, len, prot) (libkernel-spec/memory-ranges.md; AnyPS5 6c1efc7 DirectMemory/Export.cpp:337-341,
 * DirectMemory.cpp:1484-1585): len 0 succeeds; bits outside 0x3F7 are dropped; the range is rounded
 * out to the PS5's 16 KiB page when the rounded range lies inside memory Ariel mapped for the title,
 * else to the host page (memory Ariel did not map, such as a thread stack, must not have its
 * neighbours changed); the host protection is the maps' translation (PS5_PROT_READS,
 * PS5_PROT_WRITES, 4 execute). The new value is recorded for sceKernelVirtualQuery on the mappings inside the range
 * (one that only partly overlaps keeps its old record, logged). GPU bits: the GPU mapping stays as
 * it is (libkernel-spec/memory-ranges.md: GPU write protection is not enforced). A range the host refuses (not mapped) is
 * EINVAL, as AnyPS5's mapped-start check answers (DirectMemory.cpp:1567). */
static bool inside_maps(uint64_t va, uint64_t len)
{
	uint64_t at = va;
	while (at < va + len) {                 /* a lookup per record crossed, O(k log n) */
		const struct kmr_rec *m = map_at(at);
		if (!m)
			return false;
		at = m->va + m->len;
	}
	return true;
}

/* host_errno (may be NULL): the host's errno when it refused, else 0 (mprotect's EACCES,
 * ariel_mprotect; no __thread here: the loader's only TLS is the title's block) */
static int do_mprotect(const void *addr, size_t len, int prot, int *host_errno)
{
	MEM_LOCK();
	if (host_errno)
		*host_errno = 0;
	if (!len)
		return 0;
	prot &= 0x3f7;
	uint64_t a = (uint64_t)(uintptr_t)addr;
	uint64_t lo = a & ~(PS5_PAGE - 1), hi = align_up(a + len, PS5_PAGE);
	if (!inside_maps(lo, hi - lo)) {
		uint64_t hp = (uint64_t)sysconf(_SC_PAGESIZE);
		lo = a & ~(hp - 1);
		hi = align_up(a + len, hp);
	}
	int host = (prot & PS5_PROT_READS ? PROT_READ : 0) | (prot & PS5_PROT_WRITES ? PROT_WRITE | PROT_READ : 0) |
		   (prot & 4 ? PROT_EXEC | PROT_READ : 0);
	if (mprotect((void *)(uintptr_t)lo, hi - lo, host ? host : PROT_NONE)) {
		int e = errno;
		if (host_errno)
			*host_errno = e;
		printf("[memory] mprotect [%#" PRIx64 ", %#" PRIx64 ") prot %#x: the host refused (Linux errno %d); EINVAL\n",
		       lo, hi, prot, e);
		return SCE_EINVAL;
	}
	unsigned updated = 0, partial = 0;
	for (struct kmr_rec *m = kmr_meet_first(&g_maps, lo, hi); m; m = kmr_meet_next(m, lo, hi)) {
		if (m->va >= lo && m->va + m->len <= hi) {
			m->ps5_prot = prot;
			updated++;
		} else if (m->va < hi && lo < m->va + m->len) {
			partial++;
		}
	}
	printf("[memory] mprotect [%#" PRIx64 ", %#" PRIx64 ") prot %#x: %u mapping record(s) updated%s\n", lo, hi, prot,
	       updated, partial ? ", a partly covered one keeps its old record" : "");
	return 0;
}

int sceKernelMprotect(const void *addr, size_t len, int prot)
{
	ARIEL_CALL("%p, %#zx, %#x", addr, len, prot);
	return do_mprotect(addr, len, prot, NULL);
}

/* The loader (ariel_run.c): a loaded module's image [va, va + len) moves into always-valid GTT BOs
 * (CPU-cached) mapped at the same address for the CPU and the GPU, its bytes kept. On the PS5 the
 * title's memory, its executable included, is one address space the GPU reads (title B dispatches
 * a compute shader stored in its own eboot.bin image, 20261109-150057-system). The caller puts the
 * segment protections back afterwards (module_protect). 0, or -1 (the image is then unchanged
 * only if the first BO failed: the caller stops the run). */
int ariel_gpu_image(uint64_t va, uint64_t len)
{
	MEM_LOCK();
	if (!g_ariel.dev || !len || (va | len) & (PS5_PAGE - 1))
		return -1;
	if (mprotect((void *)(uintptr_t)va, len, PROT_READ))
		return -1;
	uint8_t *copy = malloc(len);
	if (!copy)
		return -1;
	memcpy(copy, (const void *)(uintptr_t)va, len);
	for (uint64_t at = 0; at < len;) {
		uint64_t sz = len - at < CHUNK ? len - at : CHUNK;
		amdgpu_bo_handle bo;
		uint64_t off;
		struct kmr_rec *m = NULL;
		if (new_bo(sz, false, 0, &bo, &off) || !(m = map_piece(va + at, sz, bo, off, 0, PROT_READ | PROT_WRITE, true))) {
			printf("[memory] module image [%#" PRIx64 ", +%#" PRIx64 "): no GTT BO at +%#" PRIx64 "\n", va, len, at);
			free(copy);
			return -1;
		}
		tbl_wlock();
		m->image = true;                /* the record map_piece returned (the array's last before S4) */
		tbl_wunlock();
		m->serial = ++g_serial;
		at += sz;
	}
	memcpy((void *)(uintptr_t)va, copy, len);
	free(copy);
	return 0;
}

/* the lookup of ariel_gpu_range, under g_tbl or g_mem */
static int gpu_lookup(uint64_t va, uint64_t len)
{
	int kind = 1;
	for (uint64_t at = va; at < va + len;) {
		const struct kmr_rec *m = map_at(at);
		if (!m || !m->bo)
			return 0;
		if (!m->direct && !m->image)
			kind = 2;
		at = m->va + m->len;
	}
	return kind;
}

/* For the submission (agc_submit.c): whether every byte of [va, va + len) is GPU-visible at its own
 * address. 0: some byte is not (memory Ariel did not map, or a flexible mapping without the GPU
 * bits); 1: all of it lies in direct memory (always-valid BOs, no BO list needed); 2: some of it lies
 * in a flexible userptr BO (it must be in the submission's BO list). Looked up under g_tbl, not
 * g_mem; an answer other than 1 is asked again under g_mem, so 0 and 2 are the table's after a
 * memory call under way, as before g_tbl. A 1 can come for a mapping the title is releasing right
 * then (its records stay while its pages go): the same race the title's own command buffer would
 * have with that call on the console. A writer that changed the table without g_tbl would show as
 * checks "asked again" in the 1 s line (test_kmem 13x), not as a wrong answer. */
int ariel_gpu_range(uint64_t va, uint64_t len)
{
	if (!len || va + len < va)
		return 0;
	uint64_t t0 = __builtin_ia32_rdtsc();
#if KMEM_TBL_MUTATION == 1              /* control (make check): the check under g_mem too, as before */
	MEM_LOCK();
#endif
	tbl_lock();     /* g_tbl alone (its header): a memory call's clear or kernel call does not hold it */
	uint64_t w = __builtin_ia32_rdtsc() - t0;   /* its wait, into the next aggregate line */
	int kind = gpu_lookup(va, len);
	tbl_unlock();
	if (kind != 1) {
		/* not all direct memory: asked again under g_mem, which waits for a memory call under way
		 * to finish (between two of its changes the table can show a mapping half made: a fixed
		 * map over memory in use removes the old records before its kernel calls, and a new
		 * direct record is linked before it joins the direct-view tree). The answer is the
		 * table's after that call, as before g_tbl; a title's buffers name direct memory almost
		 * always, so this path is rare (counted: g_gpu_slow) */
		uint64_t t1 = __builtin_ia32_rdtsc();
		MEM_LOCK();
		w += __builtin_ia32_rdtsc() - t1;
		kind = gpu_lookup(va, len);
		__atomic_add_fetch(&g_gpu_slow, 1, __ATOMIC_RELAXED);
	}
#if KMEM_LOG_MUTATION == 4              /* control (make check): the GPU range checks' wait not charged */
	w = 0;
#endif
	__atomic_add_fetch(&g_gpu_wait, w, __ATOMIC_RELAXED);
	__atomic_add_fetch(&g_gpu_calls, 1, __ATOMIC_RELAXED);
	for (uint64_t m = __atomic_load_n(&g_gpu_wait_max, __ATOMIC_RELAXED);
	     w > m && !__atomic_compare_exchange_n(&g_gpu_wait_max, &m, w, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED);)
		;
	return kind;
}

/* videoout.c (the scanout of a title's display buffer, sdk/PROPOSAL-agc-runtime.md 4A): the
 * direct-memory BO behind all of [va, va + len) and the offset of va in it; 0, or -1 when the range
 * is not in one BO at contiguous offsets (a framebuffer is one BO). Records cut from one mapping
 * (a moved range's edge, a partial munmap) count as one while they are back to back in one BO. */
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset)
{
	MEM_LOCK();
	if (!len || va + len < va)
		return -1;
	const struct kmr_rec *first = NULL;
	uint64_t at = va, next_off = 0;
	while (at < va + len) {
		const struct kmr_rec *m = map_at(at);
		if (m && (!m->direct || !m->bo))
			m = NULL;
		if (!m || (first && (m->bo != first->bo || m->bo_off + (at - m->va) != next_off)))
			return -1;
		if (!first)
			first = m;
		next_off = m->bo_off + m->len;
		at = m->va + m->len;
	}
	*bo = first->bo;
	*offset = first->bo_off + (va - first->va);
	return 0;
}

/* videoout.c, at a display buffer's registration (sdk/PROPOSAL-direct-memory-placement.md A;
 * sdk/PROPOSAL-direct-memory-pool.md 2A): the direct offsets behind [va, va + len), widened to
 * 64 KiB of the offset space, move to a VRAM BO of their own (struct overlay), so the scanout reads
 * VRAM (what DCN shows from GTT on this board is not measured). With a buffer of the title handed
 * over before and not finished (ariel_agc_submit_mark, judged under g_mem, so a buffer handed over
 * before the lock is seen; the wait of before was taken before the lock and missed one handed over
 * between the two), the buffer stays in GTT at once: a GPU write to the old pages after the CPU's
 * copy would be lost, and Ariel does not wait for the title's GPU work
 * (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, C1; until 2026-12-07 it waited up to 2 s).
 * A buffer another of the title's threads hands over while the registration runs is not seen (the
 * submission does not take g_mem), as for the CPU writes below. Otherwise the contents are copied by the
 * CPU (GTT reads are cached), then every CPU and GPU view of those offsets is remapped onto the new BO at
 * the same address (a view reaching past the range is cut at its edge, cut_map), and every later
 * map of them uses it: two views of one offset never diverge. The pool keeps its BOs. A CPU write
 * by another of the title's threads into the range between the copy and the remap would be lost:
 * titles register display buffers before drawing into them. 1 moved, 0 already in VRAM, -1 not in
 * direct mappings at contiguous offsets or the board refused (logged). */
int ariel_direct_to_vram(uint64_t va, uint64_t len)
{
	struct agc_mark mark;
#if KMEM_WAIT_MUTATION == 2             /* control (make check): the wait of before back, up to 2 s, before the move */
	wait_mutation();
#endif
#if KMEM_VRAM_MUTATION == 1             /* control (make check): the mark judged before the lock, as the wait was */
	bool pending = ariel_agc_submit_mark(&mark);
	MEM_LOCK();
#else
	MEM_LOCK();
	bool pending = ariel_agc_submit_mark(&mark);    /* g_mem -> g_qlock, as quarantine_put */
#endif
	if (!len || va + len < va)
		return -1;
	/* the direct offsets behind [va, va + len): direct views, back to back in offsets */
	uint64_t at = va, o_lo = 0, o_hi = 0;
	while (at < va + len) {
		const struct kmr_rec *m = map_at(at);   /* the VA tree (records never overlap: the one holding at) */
		if (m && (!m->direct || !m->bo))
			m = NULL;
		uint64_t o = m ? m->direct_off + (at - m->va) : 0;
		if (!m || (at != va && o != o_hi))
			return -1;
		if (at == va)
			o_lo = o;
		uint64_t end = m->va + m->len < va + len ? m->va + m->len : va + len;
		o_hi = o + (end - at);
		at = end;
	}
	uint64_t lo = o_lo & ~(POOL_ALIGN - 1), hi = align_up(o_hi, POOL_ALIGN);
	if (hi > g_ariel.direct_size)
		hi = g_ariel.direct_size;
	bool in_gtt = false;
	struct seg s;
	for (uint64_t o = lo; o < hi && seg_at(o, &s); o += s.len < hi - o ? s.len : hi - o)
		in_gtt |= !s.vram;
	if (!in_gtt)
		return 0;
	for (unsigned i = 0; i < g_novl; i++)
		if (g_ovl[i].off < hi && lo < g_ovl[i].off + g_ovl[i].size) {
			printf("[memory] display buffer at %#" PRIx64 ": its direct range [%#" PRIx64 ", %#" PRIx64 ") crosses a "
			       "range moved before; it stays in GTT\n", va, lo, hi);
			return -1;
		}
	if (g_novl == MAX_OVERLAYS) {
		printf("[memory] display buffer at %#" PRIx64 ": Ariel's table of moved ranges is full (%u); it stays in GTT\n",
		       va, g_novl);
		return -1;
	}
	uint64_t size = hi - lo;
	amdgpu_bo_handle nb;
	uint64_t noff;
	/* VRAM is asked first, as for the pool (pool_make): with VRAM full the kernel would make the
	 * "VRAM" BO in GTT without a word */
	struct drm_amdgpu_memory_info mi;
	memset(&mi, 0, sizeof mi);
	bool room = !amdgpu_query_info(g_ariel.dev->dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi) && vram_has_room(&mi, size);
	/* contiguous VRAM (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A 2): the first commit's pin
	 * then moves nothing. amdgpu_dm_plane_helper_prepare_fb() (amdgpu_dm_plane.c, Linux v6.18) sets
	 * AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS on every non-cursor plane's BO before amdgpu_bo_pin(), with no
	 * condition on the ASIC or on S/G display; the pin adds TTM_PL_FLAG_CONTIGUOUS to the VRAM
	 * placement (amdgpu_object.c amdgpu_bo_pin()), and a resource without it is not compatible
	 * (ttm_resource.c ttm_resource_compatible()), so a BO not made contiguous is moved at that pin
	 * unless the VRAM manager happened to give it contiguous blocks (amdgpu_vram_mgr.c
	 * amdgpu_vram_mgr_new(): placement |= TTM_PL_FLAG_CONTIGUOUS when they are). A move's copy
	 * waits for the reservation's fences, the title's jobs among them (the amendment's Facts). Made
	 * contiguous here, at registration, the move never happens under a title's commit. The create
	 * ioctl itself retries without CPU_ACCESS_REQUIRED, then in VRAM | GTT, rather than fail
	 * (amdgpu_gem.c amdgpu_gem_create_ioctl()), so a refusal here is rare; it is logged and the BO
	 * made without the flag. */
	bool contiguous = true;
	if (!pending && room && new_bo(size, true, AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS, &nb, &noff)) {
		printf("[memory] display buffer at %#" PRIx64 ": no contiguous VRAM for its piece (%" PRIu64 " KiB); "
		       "made without VRAM_CONTIGUOUS (the first commit's pin may move it)\n", va, size >> 10);
		contiguous = false;
	}
	if (pending || !room || (!contiguous && new_bo(size, true, 0, &nb, &noff))) {
		printf("[memory] display buffer at %#" PRIx64 ": %s; it stays in GTT\n", va,
		       pending ? "buffers of the title queued before the registration are pending (no wait)"
			       : "no VRAM for its piece");
		return -1;
	}
	/* the copy: the DRM fd maps a BO only from its first page (bo_cpu_map), so each source is
	 * mapped from its BO's start (address space only) and read at its offset */
	int fd = amdgpu_device_get_fd(g_ariel.dev->dev);
	uint8_t *dst = mmap(NULL, size, PROT_WRITE, MAP_SHARED, fd, (off_t)noff);
	bool copied = dst != MAP_FAILED;
	for (uint64_t o = lo, n; copied && o < hi && seg_at(o, &s); o += n) {
		n = s.len < hi - o ? s.len : hi - o;
		uint8_t *src = mmap(NULL, s.bo_off + n, PROT_READ, MAP_SHARED, fd, (off_t)s.mmap_off);
		if (src == MAP_FAILED) {
			copied = false;
			break;
		}
		memcpy(dst + (o - lo), src + s.bo_off, n);
		munmap(src, s.bo_off + n);
	}
	if (dst != MAP_FAILED)
		munmap(dst, size);
	if (!copied) {
		amdgpu_bo_free(nb);
		printf("[memory] display buffer at %#" PRIx64 ": the piece could not be mapped for the copy\n", va);
		return -1;
	}
	static const char who[] = "ariel_direct_to_vram";
	/* no view crosses lo or hi afterwards (the direct-view tree: the views crossing each, O(log n)
	 * each; one crossing both is cut at lo, its upper part then at hi, as the array's loop did) */
	unsigned k = kmr_collect_views_crossing(&g_maps, lo, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map_ex(g_mscratch[i], g_mscratch[i]->va + (lo - g_mscratch[i]->direct_off), who, false);
	k = kmr_collect_views_crossing(&g_maps, hi, g_mscratch);
	for (unsigned i = 0; i < k; i++)
		cut_map_ex(g_mscratch[i], g_mscratch[i]->va + (hi - g_mscratch[i]->direct_off), who, false);
	/* the views inside [lo, hi), remapped in the array's order */
	unsigned views = 0;
	k = kmr_collect_views(&g_maps, lo, hi, g_mscratch);
	kmr_sort_birth(g_mscratch, k);
	for (unsigned i = 0; i < k; i++) {
		struct kmr_rec *v = g_mscratch[i];
		if (!v->bo || v->direct_off < lo || v->direct_off + v->len > hi)
			continue;
		int pr = v->ps5_prot;
		int hp = (pr & PS5_PROT_READS ? PROT_READ : 0) | (pr & PS5_PROT_WRITES ? PROT_WRITE | PROT_READ : 0);
		uint64_t bo_off = v->direct_off - lo;
		void *q = bo_cpu_map(v->va, v->len, noff, bo_off, hp ? hp : PROT_NONE, true);
		if (q == MAP_FAILED || gpu_unmap(v) || amdgpu_bo_va_op(nb, bo_off, v->len, v->va, 0, AMDGPU_VA_OP_MAP))
			ariel_stop("ariel_direct_to_vram: the host or the GPU VM refused a remap halfway\n");
		tbl_wlock();
		v->bo = nb, v->bo_off = bo_off, v->cut = false;     /* a mapping of its own in the GPU VM now */
		tbl_wunlock();
		views++;
	}
	g_ovl[g_novl++] = (struct overlay){ nb, lo, size, noff, NULL };     /* no clearing view yet */
	printf("[memory] display buffer at %#" PRIx64 ": its direct range [%#" PRIx64 ", %#" PRIx64 ") (%" PRIu64
	       " KiB) moved to VRAM, %u view(s) remapped\n", va, lo, hi, size >> 10, views);
	return 1;
}

/* ---- batch 2 (research/import-coverage/table.md): the memory figures and the batch map ---- */

#define SCE_EFAULT      0x8002000e

/* the flexible budget as configured (AnyPS5 DirectMemory/Export.cpp:531-536: EINVAL for a null
 * pointer; the figure is param.json's kernel.flexibleMemorySize or 448 MiB, kernel_memory.c) */
int sceKernelConfiguredFlexibleMemorySize(size_t *size)
{
	ARIEL_CALL("%p", (void *)size);
	if (!size)
		return SCE_EINVAL;
	*size = (size_t)g_ariel.flexible_size;
	return 0;
}

/* the budget less what is mapped (Export.cpp:521-529; AnyPS5 also charges the loaded images'
 * segments, Ariel does not yet: the same deviation as map_flexible) */
int sceKernelAvailableFlexibleMemorySize(size_t *size)
{
	MEM_LOCK();
	ARIEL_CALL("%p", (void *)size);
	if (!size)
		return SCE_EINVAL;
	*size = (size_t)(g_ariel.flexible_size - (g_flex_used < g_ariel.flexible_size ? g_flex_used : g_ariel.flexible_size));
	return 0;
}

/* the largest free run of direct memory in [start, min(end, size)), its start aligned up
 * (alignment a power of two, at least the 16 KiB page); ENOMEM when there is none; both outputs
 * optional (Export.cpp:254-262, MemoryPool.cpp:156-189) */
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t alignment, int64_t *start_out,
				       size_t *size_out)
{
	MEM_LOCK();
	ARIEL_CALL("%#" PRIx64 ", %#" PRIx64 ", %#zx, %p, %p", start, end, alignment, (void *)start_out,
		   (void *)size_out);
	if (alignment & (alignment - 1))
		return SCE_EINVAL;
	uint64_t a = alignment > PS5_PAGE ? alignment : PS5_PAGE;
	/* the pool first, so the free runs are those of the size it backs; not made: nothing free */
	int64_t size = pool_make() ? 0 : (int64_t)g_ariel.direct_size;
	int64_t lim = end < size ? end : size;
	/* the free runs in order, the first of the longest (kd_blocks.h kdb_available: the walk prunes
	 * subtrees whose max_free cannot beat the best so far) */
	uint64_t best, best_size;
	kdb_available(&g_blocks, start, lim, a, PS5_PAGE, &best, &best_size);
	if (!best_size)
		return SCE_ENOMEM;
	if (start_out)
		*start_out = (int64_t)best;
	if (size_out)
		*size_out = (size_t)best_size;
	return 0;
}

/* mlock: the range rounded to pages; an overflowing range EINVAL, an empty one 0
 * (Export.cpp:879-886). The PS5 never pages a title's memory out; Ariel does not pin host pages
 * (RLIMIT_MEMLOCK; the board's memory is not swapped under a run) and answers 0 */
int sceKernelMlock(void *addr, uint64_t len)
{
	ARIEL_CALL("%p, %#llx", addr, (unsigned long long)len);
	uint64_t a = (uint64_t)(uintptr_t)addr;
	if (a + len < a)
		return SCE_EINVAL;
	return 0;
}

/* protection, then the memory type of the mapping records fully inside the range (what
 * sceKernelVirtualQuery reports); len 0 is 0 (Export.cpp:490-497, DirectMemory.cpp:1587). The
 * type changes nothing in how Ariel maps the memory (the BOs keep their placement) */
int sceKernelMtypeprotect(const void *addr, size_t len, int type, int prot)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %#zx, %d, %#x", addr, len, type, prot);
	if (!len)
		return 0;
	int e = sceKernelMprotect(addr, len, prot);
	if (e)
		return e;
	uint64_t lo = (uint64_t)(uintptr_t)addr & ~(PS5_PAGE - 1), hi = align_up((uint64_t)(uintptr_t)addr + len, PS5_PAGE);
	for (struct kmr_rec *m = kmr_meet_first(&g_maps, lo, hi); m; m = kmr_meet_next(m, lo, hi))
		if (m->va >= lo && m->va + m->len <= hi)
			m->type = type;
	return 0;
}

/* sceKernelGetPageTableStats(cpu_total, cpu_avail, gpu_total, gpu_avail)
 * (research/clean-room/kernel_direct.md 2.6, decision 1 of 2026-12-20): EFAULT for any null pointer,
 * nothing written. The console's figures were not measured: a pool of 8192 entries for the CPU and
 * one for the GPU, the console's published 16 GB of memory in 2 MiB blocks (16 GiB / 2 MiB). The counting is
 * Ariel's own model: an entry per 2 MiB block (what
 * an x86-64 page-directory entry covers, so mappings sharing a block share its table); available =
 * the pool less the blocks any mapping record touches, each block once, floored at 0. Ariel's maps are
 * the CPU's and the GPU's at once, so both pairs are equal. */
#define PT_BLOCK        (2ull << 20)
#define PT_POOL         ((unsigned)((16ull << 30) / PT_BLOCK))  /* 8192 */
int sceKernelGetPageTableStats(int *cpu_total, int *cpu_avail, int *gpu_total, int *gpu_avail)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %p, %p, %p", (void *)cpu_total, (void *)cpu_avail, (void *)gpu_total, (void *)gpu_avail);
	if (!cpu_total || !cpu_avail || !gpu_total || !gpu_avail)
		return SCE_EFAULT;
	uint64_t used = kmr_blocks_touched(&g_maps, PT_BLOCK);
	int avail = used >= PT_POOL ? 0 : (int)(PT_POOL - used);
	*cpu_total = *gpu_total = (int)PT_POOL;
	*cpu_avail = *gpu_avail = avail;
	return 0;
}

/* partially-resident-texture apertures: three slots of {addr, len} recorded, nothing mapped
 * (Export.cpp:587-600); index outside 0..2 EINVAL */
static struct { void *addr; size_t len; } g_prt[3];

int sceKernelSetPrtAperture(int index, void *addr, size_t len)
{
	MEM_LOCK();
	ARIEL_CALL("%d, %p, %#zx", index, addr, len);
	if (index < 0 || index > 2)
		return SCE_EINVAL;
	g_prt[index].addr = addr, g_prt[index].len = len;
	return 0;
}

/* the batch map: entries of 0x20 bytes run in order, stopping at the first error, the count done
 * written back (Export.cpp:603-640; the entry SceTypes.hpp:106) */
struct batch_map_entry {
	void *start;            /* in/out */
	uint64_t offset, length;
	uint8_t prot, type;
	int16_t reserved;
	int32_t op;             /* 0 map direct, 1 unmap, 2 protect, 3 map flexible, 4 type-protect */
};
_Static_assert(sizeof(struct batch_map_entry) == 0x20, "the PS5's batch-map entry");

/* sceKernelBatchMap2(entries, n, n_out, flags) (research/clean-room/kernel_direct.md 2.5): a null
 * array or a negative count EINVAL with n_out untouched (decision 4); else the entries in order, each
 * answering as its single call, until one fails: its code is the answer, the entries before it stay
 * done, and n_out (when given) counts those done. One hold of the memory lock for the whole batch (no
 * other thread's memory call between entries; the single calls take it again, it is recursive), and
 * no wait for the GPU (sdk/PROPOSAL-vm-unmap-sync/ Amendment 1, A1). A length of 0 or an operation
 * outside 0..4 is EINVAL. A map writes its address back into the entry. */
static int batch_entry(struct batch_map_entry *b, int flags)
{
	if (!b->length || b->op < 0 || b->op > 4)
		return SCE_EINVAL;
	void *at = b->start;
	int r;
	switch (b->op) {
	case 0:                 /* map direct memory, the batch's flags */
		r = sceKernelMapDirectMemory(&at, b->length, b->prot, flags, (int64_t)b->offset, 0);
		break;
	case 1:                 /* unmap: sceKernelMunmap's code, the batch named in its lines and stops */
		return munmap_locked(b->start, b->length, "sceKernelBatchMap2 (unmap)", false);
	case 2:
		return sceKernelMprotect(b->start, b->length, b->prot);
	case 3:                 /* map flexible memory: the batch's flags as given (0x8000 not cleared) */
		r = map_flexible(&at, b->length, b->prot, flags, NULL);
		break;
	default:
		return sceKernelMtypeprotect(b->start, b->length, b->type, b->prot);
	}
	if (!r)
		b->start = at;
	return r;
}

int sceKernelBatchMap2(struct batch_map_entry *e, int n, int *n_out, int flags)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %d, %p, %#x", (void *)e, n, (void *)n_out, flags);
	if (!e || n < 0)
		return SCE_EINVAL;
	int done = 0, r = 0;
	while (done < n && !(r = batch_entry(&e[done], flags)))
		done++;
	if (n_out)
		*n_out = done;
	return r;
}

/* ---- batch 3 (research/libkernel-spec/batch3.md): the POSIX memory names ---- */

/* FreeBSD's values (AnyPS5 6c1efc7 DirectMemory/PosixMemory.cpp:29-55) */
#define P_EINVAL        22
#define P_ENOMEM        12
#define P_SHARED        0x1
#define P_PRIVATE       0x2
#define P_FIXED         0x10
#define P_ANON          0x1000
#define P_EXCL          0x4000
#define P_ALIGNED_SUPER 0x1000000
#define P_USER_END      0x800000000000ull

#define P_EACCES        13              /* FreeBSD sys/sys/errno.h */
#define P_SUPERPAGE     (2ull << 20)    /* the amd64 superpage MAP_ALIGNED_SUPER asks for */

/* the POSIX names' failure: errno in FreeBSD numbers on the calling thread, -1 */
static int posix_fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

/* mmap(addr, len, prot, flags, fd, off) (research/clean-room/kernel_direct.md 2.1; FreeBSD 11
 * sys/vm/vm_mmap.c kern_mmap, mmap(2)). Only private anonymous memory is modelled, made as flexible
 * memory (the map sceKernelMapFlexibleMemory makes: its budget, its VirtualQuery answer). Checks in
 * the spec's order: the size and prot, the flag pairs FreeBSD refuses, the kind (anything else stops
 * the run by name), the descriptor and offset an anonymous map must have, a fixed address on the
 * 16 KiB grid, and MAP_FIXED | MAP_EXCL over a mapping (mmap(2): "the requested region is already
 * used by a mapping"; a range only reserved is not). A refusal of the flexible map is EINVAL when it
 * said EINVAL, else ENOMEM (vm_mmap_to_errno). */
void *ariel_mmap(void *addr, size_t len, int prot, int flags, int fd, int64_t off)
{
	MEM_LOCK();
	ARIEL_CALL("%p, %#zx, %#x, %#x, %d, %#" PRIx64, addr, len, prot, flags, fd, off);
#if KMEM_EXCL_MUTATION == 1             /* control (make check): MAP_EXCL dropped, the map only fixed */
	flags &= ~P_EXCL;
#endif
	uint64_t a = (uint64_t)(uintptr_t)addr;
	if (!len || len > UINT64_MAX - (PS5_PAGE - 1) || (prot & ~7))
		return posix_fail(P_EINVAL), MAP_FAILED;
	uint64_t size = align_up(len, PS5_PAGE);
	bool fixed = flags & P_FIXED, excl = flags & P_EXCL;
	if ((excl && !fixed) || ((flags & P_SHARED) && (flags & P_PRIVATE)))
		return posix_fail(P_EINVAL), MAP_FAILED;
	/* anonymous without SHARED or PRIVATE is private (mmap(2)); MAP_ALIGNED_SUPER is placement only */
	const int kind_bits = P_PRIVATE | P_ANON | P_FIXED | P_EXCL | P_ALIGNED_SUPER;
	if (!(flags & P_ANON) || (flags & P_SHARED) || (flags & ~kind_bits)) {
		char why[200];
		snprintf(why, sizeof why, "mmap: flags %#x with descriptor %d (only private anonymous memory is "
			 "modelled; not supported yet)\n", flags, fd);
		ariel_stop(why);
	}
	if (fd != -1 || off)
		return posix_fail(P_EINVAL), MAP_FAILED;
	if (fixed && (a % PS5_PAGE || a + size < a))
		return posix_fail(P_EINVAL), MAP_FAILED;
	if (fixed && excl && maps_overlap(a, size))
		return posix_fail(P_EINVAL), MAP_FAILED;
	/* the flexible map's flags: fixed 0x10, no-overwrite 0x80; a non-fixed address is its hint,
	 * rounded up to the 16 KiB grid (FreeBSD release/11.0.0 sys/vm/vm_mmap.c, vm_mmap_object: without
	 * MAP_FIXED, "*addr = round_page(*addr)"; here the PS5's page), and MAP_ALIGNED_SUPER a 2 MiB
	 * boundary for it (no effect on a fixed map, as FreeBSD) */
	void *at = addr;
	if (!fixed && a % PS5_PAGE)
		at = (void *)(uintptr_t)(a + (PS5_PAGE - a % PS5_PAGE));
	int r = map_flexible_aligned(&at, size, prot, (fixed ? 0x10 : 0) | (excl ? 0x80 : 0), NULL,
				     !fixed && (flags & P_ALIGNED_SUPER) ? P_SUPERPAGE : 0);
	if (r)
		return posix_fail((unsigned)r == SCE_EINVAL ? P_EINVAL : P_ENOMEM), MAP_FAILED;
	return at;
}

/* munmap(addr, len) (research/clean-room/kernel_direct.md 2.2; FreeBSD kern_munmap): the range
 * widened to the 16 KiB grid, start down and end up; EINVAL for a length of 0, a widened start of 0,
 * a range that wraps, or any refusal of sceKernelMunmap, which does the unmapping */
int ariel_munmap(void *addr, size_t len)
{
	ARIEL_CALL("%p, %#zx", addr, len);
	uint64_t a = (uint64_t)(uintptr_t)addr, lo = a & ~(PS5_PAGE - 1);
	if (!len || !lo || a + len < a || a + len > UINT64_MAX - (PS5_PAGE - 1))
		return posix_fail(P_EINVAL);
	uint64_t hi = align_up(a + len, PS5_PAGE);
	if (sceKernelMunmap((void *)(uintptr_t)lo, hi - lo))
		return posix_fail(P_EINVAL);
	return 0;
}

/* mprotect(addr, len, prot) (research/clean-room/kernel_direct.md 2.3; FreeBSD kern_mprotect,
 * mprotect(2)): length 0 is 0; a null address or a wrapping range EINVAL; prot bits outside the
 * defined 0x3F7 dropped (FreeBSD masks with VM_PROT_ALL); the change is sceKernelMprotect's
 * (do_mprotect). A host refusal for want of permission (Linux EACCES or EPERM: FreeBSD's
 * KERN_PROTECTION_FAILURE, "not allowed to change the protection") is EACCES, any other EINVAL. */
int ariel_mprotect(void *addr, size_t len, int prot)
{
	ARIEL_CALL("%p, %#zx, %#x", addr, len, prot);
	uint64_t a = (uint64_t)(uintptr_t)addr;
	if (!len)
		return 0;
	if (!a || a + len < a)
		return posix_fail(P_EINVAL);
	int host = 0;
	if (do_mprotect(addr, len, prot & 0x3f7, &host))
		return posix_fail(host == EACCES || host == EPERM ? P_EACCES : P_EINVAL);
	return 0;
}

/* mlock(addr, len) (PosixMemory.cpp:297-302): sceKernelMlock, its error's errno */
int ariel_mlock(const void *addr, size_t len)
{
	int r = sceKernelMlock((void *)(uintptr_t)addr, len);
	if (r) {
		ariel_thread()->errno_bsd = r & 0xffff;
		return -1;
	}
	return 0;
}

/* madvise(addr, len, advice) (PosixMemory.cpp:345-353): advice 10 (MADV_PROTECT) 0; advice outside
 * 0..9, an address above the user range's end (0x800000000000) or a length past it EINVAL; else 0,
 * nothing done (the advice is a hint; AnyPS5 does nothing either) */
int ariel_madvise(void *addr, size_t len, int advice)
{
	ARIEL_CALL_HOT("%p, %#zx, %d", addr, len, advice);
	uint64_t a = (uint64_t)(uintptr_t)addr;
	if (advice == 10)
		return 0;
	if (advice < 0 || advice > 9 || a > P_USER_END || len > P_USER_END - a) {
		ariel_thread()->errno_bsd = P_EINVAL;
		return -1;
	}
	return 0;
}

/* ---- the run's summary: the memory log's last aggregate and the phases ---- */

/* whether the TSC runs at one rate through frequency and sleep states (constant_tsc and nonstop_tsc
 * in /proc/cpuinfo's first flags line): else the phase times are approximate */
/* word as a whole word of line (spaces or the line's end around it) */
static bool has_word(const char *line, const char *word)
{
	size_t wl = strlen(word);
	for (const char *h = line; (h = strstr(h, word)); h += wl)
		if (h > line && h[-1] == ' ' && (h[wl] == ' ' || h[wl] == '\n' || !h[wl]))
			return true;
	return false;
}

static bool tsc_invariant(void)
{
	FILE *f = fopen("/proc/cpuinfo", "r");
	if (!f)
		return false;
	static char line[8192];         /* the summary's thread only */
	bool c = false, n = false;
	while (fgets(line, sizeof line, f))
		if (!strncmp(line, "flags", 5)) {
			c = has_word(line, "constant_tsc");
			n = has_word(line, "nonstop_tsc");
			break;
		}
	fclose(f);
	return c && n;
}

/* For the summary, on ariel-run's watch thread: g_mem is taken only if it frees within 10 ms (as
 * agc_submit.c's queue report does): a title thread may hold it and never return (a title's
 * exception handler run inside a memory call), and a blocking lock would hang the summary and the
 * close for good. Under the lock the aggregate is formatted and the figures copied; the TSC's rate
 * is measured and the table printed after it. */
void ariel_direct_report(void)
{
	bool locked = false;
	for (int i = 0; i < 100 && !(locked = !pthread_mutex_trylock(&g_mem)); i++) {
		struct timespec ts = { 0, 100000 };
		nanosleep(&ts, NULL);
	}
	if (!locked) {
		printf("[run] direct memory: the last aggregate line and the phase table skipped, the memory lock "
		       "busy for about 10 ms\n");
		return;
	}
	ariel_defer_begin();            /* once held (the watch thread is no raise's target); ended by mem_unlock */
	if (!g_mem_depth++)
		__atomic_store_n(&g_mem_owner, pthread_self(), __ATOMIC_RELAXED);
	uint64_t ns = mono_ns(), tsc = __builtin_ia32_rdtsc();
	char span[48];
	snprintf(span, sizeof span, "%.1f s, at the run's end", g_win_ns ? (double)(ns - g_win_ns) / 1e9 : 0.0);
	mem_aggregate(span, ns);
	__typeof__(g_ph) ph;
	memcpy(ph, g_ph, sizeof ph);
	uint64_t base_ns = g_base_ns, base_tsc = g_base_tsc;
	int unused = 0;
	mem_unlock(&unused);            /* the aggregate written here */
	uint64_t calls = 0;
	for (unsigned k = 0; k < MK_N; k++)
		calls += ph[k].calls;
	if (!calls)
		return;
	/* the TSC's rate against CLOCK_MONOTONIC from the first timed call to now; a span under 10 ms
	 * (a test) is measured again over 10 ms, without the lock */
	double rate, over;
	if (base_ns && ns - base_ns >= 10000000u) {
		rate = (double)(tsc - base_tsc) / (double)(ns - base_ns);
		over = (double)(ns - base_ns) / 1e9;
	} else {
		uint64_t n1, t1;
		while ((n1 = mono_ns()) - ns < 10000000u)
			;
		t1 = __builtin_ia32_rdtsc();
		rate = (double)(t1 - tsc) / (double)(n1 - ns);
		over = (double)(n1 - ns) / 1e9;
	}
	static const char *const call[MK_N] = {
		"sceKernelAllocate(Main)DirectMemory", "sceKernelMap(Named)DirectMemory(2)",
		"sceKernel(Checked)ReleaseDirectMemory", "sceKernelReserveVirtualRange", "sceKernelMunmap",
	};
	static const char *const phase[PH_N] = { "lock wait", "lookups", "clear", "kernel", "log", "rest" };
	printf("[run] direct memory's calls by phase, us per call on average (lock wait: for g_mem; lookups: the "
	       "tables' scans and moves; clear: pool_zero_reused; kernel: the host's mmap / munmap, libdrm's VA "
	       "manager, the GPU VM; log: the lines' formatting and their write after the unlock; TSC %.4f "
	       "ticks/ns against CLOCK_MONOTONIC over %.1f s%s):\n", rate, over,
	       tsc_invariant() ? "" : "; TSC not invariant: phase times approximate");
	for (unsigned k = 0; k < MK_N; k++) {
		if (!ph[k].calls)
			continue;
		double per = rate * 1e3 * (double)ph[k].calls, sum = 0;
		char row[256];
		int n = 0;
		for (unsigned p = 0; p < PH_N; p++) {
			uint64_t t = ph[k].ticks[p] + (p == PH_LOG ? __atomic_load_n(&g_ph[k].write_ticks, __ATOMIC_RELAXED) : 0);
			sum += (double)t / per;
			n += snprintf(row + n, sizeof row - (size_t)n, " %s %.2f,", phase[p], (double)t / per);
		}
		printf("[run]   %-38s %9" PRIu64 " call(s): %.2f us =%s %.1f phase switches per call\n", call[k],
		       ph[k].calls, sum, row, (double)ph[k].switches / (double)ph[k].calls);
	}
}
