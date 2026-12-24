// SPDX-License-Identifier: MIT
/*
 * Project Ariel - CPU test of libs/kernel_direct.c and libs/kernel_memory.c with a fake GPU (no
 * board): the C3 audit's fixes (docs/REVIEW-2026-11-12/audits-c1-c3.md, "C3, done").
 *
 * The fake: a BO is a range of one memfd (the CPU maps it at the BO's mmap offset, as the DRM fd
 * is mapped); the GPU VM is a list of mapped ranges that refuses an overlapping MAP with -EINVAL,
 * as amdgpu_vm_bo_map() does (linux drivers/gpu/drm/amd/amdgpu/amdgpu_vm.c: "conflict with"), an
 * UNMAP that is not a whole mapping with -ENOENT, and takes a range out of the mappings on CLEAR,
 * keeping their parts outside it (amdgpu_vm_bo_clear_mappings, v6.18 amdgpu_vm.c:2002-2103); a
 * MAP can be made to fail on purpose; libdrm's VA manager answers "outside" (the code's fallback).
 *
 *   1. the told direct size (sdk/PROPOSAL-direct-memory-pool.md S4, option A): min(13,824 MiB,
 *      GTT part + VRAM part) rounded down to 512 MiB (since 2026-12-05), the parts read from each heap's usable less used, the GTT part
 *      bounded by MemAvailable less the 512 MiB RAM floor and less the 448 MiB flexible budget, the
 *      VRAM part less the 128 MiB display reserve: the board today (13,312 MiB), the 512 MB
 *      carve-out (the cap), MemAvailable bounding the GTT part, a heap used beyond its room (0, no
 *      underflow), MemAvailable not read (no bound), a board below 512 MiB (0), the GTT part rounded
 *      down to the pool's 64 KiB (figures 16 KiB off), the GTT part handed out, and ariel_memory_init through the fake.
 *   2. a direct map whose second BO piece the GPU VM refuses: ENOMEM, and nothing of it is left
 *      (no record, no host pages, no GPU range). Before: the first piece stayed as a record with
 *      no serial and direct = false. Since the pool (case 10): the two pieces are the pool's GTT
 *      and VRAM BOs, the allocation placed across their edge; it is the parent's first, and makes
 *      the pool (two BOs).
 *   3. a fixed direct map (no 0x80) over a mapping in use replaces it (the title D sequence,
 *      2026-11-22); with 0x80 ENOMEM; over a part of a mapping the rest of it stays mapped.
 *   4. sceKernelMunmap and the batch unmap ask once, under the memory lock, whether the title's
 *      queued GPU work names the range (B1 below), and a fixed map over a mapping asks too; none
 *      waits for the queue (until 2026-12-07 they waited up to 2 s, without the lock).
 *   5. cuts (title D's second sequence, 2026-11-22): a fixed reservation, a munmap and a release
 *      of pages inside a larger direct mapping take those pages only (the GPU VM by CLEAR); a
 *      release of part of an allocation frees its offsets and keeps the rest's bytes; no BO is
 *      made or freed by an allocation or a release (the pool, case 10); a flexible mapping is not
 *      cut (the run stops by name, a child).
 *   6. a direct map that starts inside a BO (title D's second batch map, 2026-11-22): the fake's
 *      fd refuses such an offset as the board's DRM fd does; the part's bytes, a write through
 *      it, the three placements, no-overwrite. Against the 2026-11-22 commit: 12 checks fail.
 *   7. more records than Ariel's tables held (title D, 2026-11-23: its 16,385th mapping record
 *      answered ENOMEM, and it held 16,075 allocations): 17,000 views of one page and 17,000
 *      allocations of one page; the views' bytes, the host's and the GPU's count of them, one
 *      munmap of them all. With both tables at 16,384 again: 10 checks fail, each table named.
 *   8. (replaced by case 10 with the pool, sdk/PROPOSAL-direct-memory-pool.md 2A) the GTT ceiling
 *      decided for each BO of an allocation; its parts that still hold are in case 10: the count
 *      of both heaps, the other users' usage, the flexible margin, ENOMEM with both heaps short and
 *      with the usage query failing, the display move only with VRAM room, the blind control.
 *   9. mprotect's errno (research/libkernel-spec/title-e-lot2.md; AnyPS5 5e58891 PosixMemory.cpp:
 *      288-290): a host refusal with EACCES (a shared map of a file opened read only, asked to
 *      write) is EACCES 13; a range the host does not have mapped stays EINVAL. Control: the host
 *      answers EACCES there itself, and sceKernelMprotect's own code is EINVAL, which the errno
 *      check refuses (the defect before the fix).
 *  10. the pool (sdk/PROPOSAL-direct-memory-pool.md 2A), each part a child process made before
 *      the parent's first allocation, so each makes its own pool from its own heap figures: one
 *      BO creation per pool BO and none per allocation; GTT for the low offsets (the room less the
 *      flexible budget and the other users' usage), VRAM for the rest; a part as large as its
 *      heap split (one BO must be strictly smaller than its manager, amdgpu_object.c:561-589: the
 *      fake refuses one that is not); both heaps short, or the usage query failing: ENOMEM and no
 *      BO, the pool made at a later allocation; a map across two adjacent allocations, across the
 *      GTT/VRAM edge (two GPU maps, contiguous addresses, each at its BO's offset, the bytes in
 *      the right BO of the fake's file); release and a new allocation at the same offsets with no
 *      BO; a range with an unallocated part ENOMEM; the display move as an overlay (widened to
 *      64 KiB, every view remapped at its address, VirtualQuery unchanged, later maps use it, no
 *      VRAM room: stays, released: freed); 10g: reused pages zeroed at allocation, never-used ones
 *      left alone (AnyPS5 6c1efc7 DirectMemory.cpp:347-365 ZeroReusedPhysical), a clearing view
 *      refused (before the BO's first clear: its view is kept after) makes the allocation ENOMEM
 *      with nothing allocated; 10k: the clearing view kept per BO (pool_zero_reused; the board
 *      2026-12-02: a view per clear cost 104 of an allocation's 116 us): 200 reuses of 192 KiB in
 *      the GTT BO and 200 in the VRAM BO read zero in the BO with one map of the fd each and one
 *      host view kept (the fake counts the maps of its fd; /proc/self/maps the views), an overlay's
 *      pages cleared through its own view, which is gone once its BO is freed, then the pool's
 *      view clears those offsets with no new map. Against the 2026-12-01 commit's clear (a view per clear) 8 of
 *      10k's checks fail; controls (make check): test_kmem_m5 skips the memset (9 bad in 10g and
 *      10k), test_kmem_m6 makes a view per clear (8 bad), test_kmem_m7 leaves the overlay's view
 *      mapped (1 bad); 10l: the pool's clear of reused pages made after g_mem's unlock (another
 *      thread's memory call completes during it; the bytes read zero at the return; an overlay's
 *      reuse cleared under the lock), control test_kmem_m28 (every clear under the lock: 3 bad), test_kmem_m29 (the block's edge chunks
 *      cleared after the unlock too: a display move copies 48 KiB of stale bytes, 1 bad);
 *      10h: the pool's GTT part
 *      bounded by MemAvailable less the RAM floor and the flexible budget (S4), the size told their
 *      sum; 10i: told == backed, GTT used after ariel_memory_init (the module images) shrinks the
 *      size the pool fixes, backs and tells; 10j: sceKernelGetDirectMemorySize and
 *      ariel_direct_pool_init make the pool before any allocation (0 / -1 with no room); 10f: a
 *      display move into the 128 MiB reserve with the pool's VRAM part filling the rest. The heaps
 *      are given as rooms; the pool computes its size from them. Control: the fake reports no usage and the pool's GTT
 *      BO goes over the GTT, counted. Against the 2026-11-24 commit (the BO set per allocation): 49 of case 10's
 *      144 checks fail (each part's exit counted as one), and 2 of the changed ones in case 5;
 *      with the clearing's memset removed, 5 of 10g's and the restored zero check of 5c.
 *  11. (inside case 7, over its 17,000 views) the lookups by address (kernel_direct.c map_at, the
 *      records ordered by address as AnyPS5's std::map: kd_maps.h's VA tree since S4, a qsorted
 *      index before): ariel_gpu_range of one view, all of them, past them; 20 checks of all of
 *      them under 1 s (a scan of the records per lookup takes seconds); after a munmap in the
 *      middle and a new map of that page, the hole, the views after it, the new one and
 *      ariel_direct_bo_at. Controls (make check): test_kmem_m1 (KMR_MUTATION 4, the lookup
 *      without its end check: an address in no record answers the record above it, so the
 *      unmapped page answers the view after it) and test_kmem_m2 (KMR_MUTATION 5, the lookup as an in-order walk: the 20
 *      checks take seconds); each must fail. Until S4 they were the index's stale hit and stale
 *      miss (KMEM_INDEX_MUTATION 1 and 2, deleted with the index).
 *  12. the quarantine of a removed flexible mapping (sdk/PROPOSAL-vm-unmap-sync/proposal.md,
 *      "Safety"; the title's queues faked as one queue's buffers handed over and finished): removed
 *      by a fixed reservation while a buffer is pending, its userptr BO is freed while its pages are
 *      still at the title's address, then the pages (the bytes written before) are in the
 *      quarantine and the address is mapped again at once; the worker's drain after the buffer
 *      finishes releases them; a munmap while pending quarantines too, and the next removal (nothing
 *      pending) releases that range and unmaps its own pages. Controls (make check): test_kmem_m3
 *      unmaps the pages as before, test_kmem_m4 moves them before the BO is freed; each must fail.
 *  13. the memory log's rule (kernel_direct.c MEM_LINE, sdk/PROPOSAL-direct-memory-pool.md note of
 *      2026-12-02), each part a child with its own counters and stdout captured in a memfd: 13a,
 *      301 rounds of allocate, map, munmap, release, reserve, munmap print the first 256 lines of
 *      each kind and say the cap once, the aggregates (one after a 1.05 s sleep, one at the run's
 *      end, ariel_direct_report) count all 301 allocations, an error line after the cap is printed,
 *      the phase table has its five calls; 13b, ARIEL_MEMORY_LOG=all prints all 300 (the control of
 *      the cap); 13o, release_direct's overlay loop (the range tested first): an overlay inside the
 *      released range with an allocation left stays and goes with its last one, one outside stays.
 *      Controls (make check): test_kmem_m8 (no cap) and m9 (an error capped) fail 13a, m10 (the
 *      range test inverted) fails 13o. 13p, the lines kept under the lock (a hook, KMEM_TEST_HOOKS,
 *      prints under MEM_LOCK and calls back): (a) none written while it is held, written at the
 *      unlock; (b) nested, written at the outermost unlock only, in order; (c) 40 lines past g_out's
 *      2 KiB all written, in order, once. Control (make check): test_kmem_m11 writes each line at
 *      once and fails (a) and (b). 13s, a fault (SIGBUS raised under the lock, a handler that
 *      flushes as trap.c's does) and a stop from another file write the holder's kept lines before
 *      their own; another thread's flush writes nothing. Control: the handler without the flush
 *      loses the line; test_kmem_m14 (the flush without its owner check) fails the other thread's
 *      check, test_kmem_m13 (the overflow flush keeping its lines) fails 13p (c). The stop here is
 *      test_kmem's own ariel_stop, written as trap.c's; trap.c's order (the flush before its own
 *      lines at a trap, a stop and a fault) is test_trap's check. 13r, a print under the same lock
 *      between a line's formatting and its append (a hook for a raised exception's handler): every
 *      line whole, once, in order, also near the buffer's end; control test_kmem_m12, the old
 *      in-place format. 13w, the aggregate line's lock figures (t=, the wait in all, the longest,
 *      by thread, the held time): a named thread waits 200 ms for the lock held by the test hook;
 *      the 1 s line names it, the next window starts empty; a second thread's ariel_gpu_range of
 *      direct memory during the same hold answers at once and right (it takes g_tbl, not g_mem); of
 *      an address never mapped, 0 after asking again under g_mem. Controls: test_kmem_m23
 *      (the wait not charged) and test_kmem_m25 (the check under g_mem, as before) fail 13w. 13t,
 *      the check's wait for g_tbl held 200 ms by the test hook: the next 1 s line shows it and one
 *      call; control test_kmem_m24 (the wait not charged) fails 13t. 13x, the writers' side: a
 *      thread checks one stable mapping while this one maps and releases 64 others around it for
 *      1.5 s: every answer 1, none asked again under g_mem; control test_kmem_m26 (the writers
 *      without g_tbl) fails 13x. It runs the link, direct-view and release paths only (not a cut,
 *      munmap, a reserve over memory in use or a flexible map), and the control drops every
 *      writer's hold at once: it proves the writers as a whole, not each site.
 *  14. the allocations on the tree (kd_blocks.h, S3 of the churn work), the block side through the
 *      real calls in a child: a 48 KiB (by division), 64 KiB and 2 MiB alignment, an unaligned search
 *      start, sceKernelDirectMemoryQuery with and without FIND_NEXT, sceKernelAvailableDirectMemorySize
 *      (aligned, a window, an unaligned start, ENOMEM, EINVAL); 14o the overflow guard (len
 *      0xFFFFFFFFFFFFC000, an alignment of 0xFFFFFFFFFFFFC000, a wrapping start: EAGAIN; nothing
 *      that fits refused). Control (make check): test_kmem_m17, the guard removed, fails 14o. The
 *      differential test against the old array is system/test_kd_blocks.
 *  15. a fixed map inside a reservation over a mapping made there, and the names' lifetime (S4a,
 *      TODO/part3-title-d.md; title F's stale name of 2026-12-02), in a child: 15a, a fixed flexible
 *      map without no-overwrite over a direct view replaces it (VirtualQuery: one flexible mapping,
 *      its name, protection and extent; no GPU map and no direct record left at the address; the
 *      direct memory's release takes only its other view and leaves the flexible pages and bytes);
 *      15b, with no-overwrite over a mapping ENOMEM and nothing changed, over a range only reserved
 *      mapped; 15n, a named flexible map unmapped and an unnamed one at its address (no name), a
 *      named one there (its name), a named direct view cut by a munmap (its outer parts keep the
 *      name, a map in the hole has none), a view released with its direct memory (its name goes),
 *      a fixed reservation over a named map (reserve_over's drop alone). Review fixes: 15a also a
 *      flexible map over a direct view's middle page (the outer pages stay direct, on the GPU);
 *      15r, a replacing map keeps a reservation it covers exactly (a second fixed map there still
 *      replaces; control: a larger reservation); 15c, in a grandchild, CPU-only flexible maps cut
 *      by fixed ones (half of one, a hole inside one: extents, bytes, the budget per piece); 15g, a
 *      GPU-visible one cut stops by name (exit 7); 15x, mmap MAP_FIXED | MAP_EXCL over a mapping
 *      EINVAL and nothing changed (controls: over a range only reserved mapped, without EXCL
 *      replaced). Each check that judges the fix has a control in the case. Controls (make
 *      check): test_kmem_m18 skips the overlap check again (KMEM_OVERLAP_MUTATION) and fails 15a and
 *      15b; m19 keeps the names by address (KMEM_NAME_MUTATION) and fails 15n; m20 removes the
 *      covered reservations (KMEM_RESV_MUTATION) and fails 15r; m21 stops at every flexible cut
 *      (KMEM_CUT_MUTATION) and fails 15c; m22 drops MAP_EXCL (KMEM_EXCL_MUTATION) and fails 15x.
 *  16. title F's allocation (run-20261205-fifth): a told size of 0x332e30000 before the 512 MiB
 *      rounding, the title's seven blocks up to 0xada00000, then Available(0, told, 0), its run's
 *      length rounded down to a and Allocate with alignment a fits, for a = 4, 32 and 512 MiB (each
 *      in its own child). Control (make check): test_kmem_m27 leaves the told size unrounded
 *      (KMEM_END_MUTATION) and fails the 4 MiB allocation (0x80020023).
 *  17. Ariel's own wait before a change of the title's memory gone
 *      (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1), each part in its own child; the
 *      title's queues faked as in case 12 (one buffer handed over, never finished) and as
 *      ariel_agc_submit_names answers (one named range; its own logic is test_agc_submit's).
 *      17a (A1): a munmap, a fixed map over a mapping and a batch unmap with a buffer queued each
 *      return in under 50 ms. Control (make check): test_kmem_m30 brings a 2 s wait back before
 *      every unmap (KMEM_WAIT_MUTATION) and fails 17a. 17b (B1): a munmap, a fixed map and a batch
 *      unmap of a range holding a wait's label, and a munmap of the factor ring's range, each stop
 *      (in a grandchild) with the line that names the call, the range and the address; control:
 *      the unmaps of the ranges next to them go on. 17c (C1): a registration with a buffer pending
 *      stays in GTT at once (no BO made, under 50 ms), with none it moves; a buffer handed over
 *      while another thread holds the memory lock, before the registration takes it, keeps it in
 *      GTT. Control (make check): test_kmem_m31 judges the mark before the lock
 *      (KMEM_VRAM_MUTATION) and fails 17c; test_kmem_m32 brings the 2 s wait back before the
 *      move (KMEM_WAIT_MUTATION 2) and fails 17c's "at once". 17d (B1, review gap): a release of
 *      the label's direct pages and a fixed reservation over its range stop with the line naming
 *      the call and the view's VA range; control: the pages below and the range above go on, and
 *      with nothing named the label's pages release. Control (make check): test_kmem_m33 and
 *      m34 leave the release's and the reservation's check out (KMEM_NAMED_MUTATION 1, 2) and
 *      fail 17d.
 *  18. the clean-room rewrite of the mapping calls (research/clean-room/kernel_direct.md section
 *      5): mmap's EINVAL for rules 1, 2, 5 and 6 (each beside the call put right) and its named
 *      stop for any other kind (rule 4, a private file mapping included); MAP_ALIGNED_SUPER placing a
 *      non-fixed map on 2 MiB, a fixed one unchanged; an off-grid hint inside a reservation rounded
 *      up to 16 KiB; VirtualQuery of a module image's record answered as the host's region; munmap widening an unaligned range at both ends; sceKernelBatchMap2 stopping at
 *      a length-0 protect with n_out the count before it; sceKernelGetPageTableStats' EFAULT and its
 *      count, each 2 MiB block once; VirtualQuery of a thread stack (flexible, committed, read and
 *      write), of an unreadable host page (EACCES) and with flag 1 (the mapping above). Each check
 *      was seen to fail once against a mutation of its rule (2026-12-20, not kept in make check).
 * Each check failed against the code before the fixes (run first, session 83; 3d and case 5 against
 * the 2026-11-22 commit, which stops the run at 3d's fixed map: "a range crossing a mapping's edge").
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>

#include "ariel/device.h"
#include "agc_private.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
/* as trap.c's: the memory log's kept lines of a thread holding its lock written first */
void ariel_stop(const char *why)
{
	ariel_direct_log_flush_signal();
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

/* ---- the fake GPU ---- */

struct fbo { uint64_t size, off, flags; bool vram; };
static int g_fd = -1;
static uint64_t g_fd_end;
#define FAKE_BOS 32768        /* case 7 holds 17,000 allocations; the last is the userptr BO */
#define FAKE_VM  32768        /* case 7 holds 17,000 GPU ranges */
static struct fbo g_bos[FAKE_BOS];
static unsigned g_nbos;
static struct { uint64_t va, len; } g_vm[FAKE_VM];
static unsigned g_nvm;
static int g_fail_map;          /* the n-th MAP from now fails (1 = the next one), 0 never */
/* The two heaps as the kernel counts them (AMDGPU_INFO_MEMORY, linux v6.18.62 amdgpu_kms.c:803-834):
 * the bytes of the live BOs made here, plus what another user of the device holds (g_*_other: the
 * launcher, the SDK's heaps). As the kernel, the fake refuses no creation: a GTT BO that takes the
 * manager's usage over its size is made (the kernel makes it by evicting another BO of the VM, and
 * the VM's next submission is refused, amdgpu_gtt_mgr.c:128-131), and so is a VRAM BO over the
 * VRAM (the kernel makes it in GTT, amdgpu_gem.c:474-483). Each such creation is counted: the count
 * is what case 8 judges the placement by. */
static uint64_t g_vram, g_gtt;                  /* the usable sizes reported, and the managers' sizes */
static uint64_t g_gtt_used, g_vram_used, g_gtt_other, g_vram_other;
static unsigned g_gtt_over, g_vram_over;
static bool g_blind;            /* the usage reported as 0: the control of case 10 */
static unsigned g_too_big;      /* creations refused as not smaller than the manager */
static uint64_t g_vram_mgr;      /* the VRAM manager's size if not g_vram (10e only) */
static bool g_query_fail;
static bool g_no_contiguous;     /* a VRAM_CONTIGUOUS creation refused (10f's fallback) */
static unsigned g_contig_refused;

int amdgpu_device_get_fd(amdgpu_device_handle dev) { (void)dev; return g_fd; }

int amdgpu_bo_alloc(amdgpu_device_handle dev, struct amdgpu_bo_alloc_request *req, amdgpu_bo_handle *bo)
{
	(void)dev;
	if (g_nbos == FAKE_BOS - 1)
		return -ENOMEM;
	/* one BO must be strictly smaller than its manager (amdgpu_object.c:561-589: -ENOMEM) */
	bool vram = req->preferred_heap == AMDGPU_GEM_DOMAIN_VRAM;
	/* the contiguous VRAM refused when the test says so (the display move's fallback) */
	if (g_no_contiguous && (req->flags & AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS)) {
		g_contig_refused++;
		return -ENOMEM;
	}
	if (req->alloc_size >= (vram ? (g_vram_mgr ? g_vram_mgr : g_vram) : g_gtt)) {
		g_too_big++;
		return -ENOMEM;
	}
	struct fbo *b = &g_bos[g_nbos++];
	b->size = req->alloc_size, b->off = g_fd_end;
	b->vram = vram;
	b->flags = req->flags;
	if (b->vram)
		g_vram_over += (g_vram_used += b->size) + g_vram_other > g_vram;
	else
		g_gtt_over += (g_gtt_used += b->size) + g_gtt_other > g_gtt;
	g_fd_end += (req->alloc_size + 0xffff) & ~0xffffull;
	if (ftruncate(g_fd, (off_t)g_fd_end))
		return -ENOMEM;
	*bo = (amdgpu_bo_handle)(void *)b;
	return 0;
}

int amdgpu_bo_export(amdgpu_bo_handle bo, enum amdgpu_bo_handle_type t, uint32_t *h)
{
	(void)t;
	*h = (uint32_t)((struct fbo *)(void *)bo - g_bos);
	return 0;
}

int drmCommandWriteRead(int fd, unsigned long index, void *data, unsigned long size)
{
	(void)fd, (void)size;
	if (index != DRM_AMDGPU_GEM_MMAP)
		return -EINVAL;
	union drm_amdgpu_gem_mmap *mm = data;
	mm->out.addr_ptr = g_bos[mm->in.handle].off;
	return 0;
}

/* The DRM fd maps a BO only from its first page (drm_gem_mmap's exact lookup, linux v6.18
 * drivers/gpu/drm/drm_gem.c:1217): the fake's fd refuses any other offset with EINVAL, as the
 * board does (2026-11-22). The memfd itself would take any offset. */
static unsigned g_mmap_refused;
static unsigned g_fd_maps;      /* maps of the fd granted (case 10k: the clearing views made) */
static bool g_fd_refuse;        /* every map of the fd refused (case 10g: a clearing view that fails) */
void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
	static void *(*real)(void *, size_t, int, int, int, off_t);
	if (!real)
		real = (void *(*)(void *, size_t, int, int, int, off_t))dlsym(RTLD_NEXT, "mmap");
	if (fd >= 0 && fd == g_fd && g_fd_refuse) {
		errno = ENOMEM;
		return MAP_FAILED;
	}
	if (fd >= 0 && fd == g_fd) {
		bool start = false;
		for (unsigned i = 0; i < g_nbos; i++)
			start |= (uint64_t)off == g_bos[i].off;
		if (!start) {
			g_mmap_refused++;
			errno = EINVAL;
			return MAP_FAILED;
		}
		void *r = real(addr, len, prot, flags, fd, off);
		g_fd_maps += r != MAP_FAILED;
		return r;
	}
	return real(addr, len, prot, flags, fd, off);
}

static unsigned g_frees;
/* case 12: whether the host still had pages at g_watch_va when the userptr BO was freed (-1: not
 * freed since set) */
static uint64_t g_watch_va;
static int g_watch_at_free = -1;
static bool host_mapped(uint64_t va);
int amdgpu_bo_free(amdgpu_bo_handle bo)
{
	struct fbo *b = (struct fbo *)(void *)bo;
	if (b == &g_bos[FAKE_BOS - 1] && g_watch_va)
		g_watch_at_free = host_mapped(g_watch_va);
	*(b->vram ? &g_vram_used : &g_gtt_used) -= b->size;
	b->size = 0;                /* the userptr BO has none */
	g_frees++;
	return 0;
}

/* the GPU VM's MAP calls, last MAPLOG of them: which BO, from which offset, where */
#define MAPLOG 64
struct maplog { amdgpu_bo_handle bo; uint64_t off, va, len; };
static struct maplog g_maplog[MAPLOG];
static unsigned g_nmaplog;

int amdgpu_bo_va_op(amdgpu_bo_handle bo, uint64_t offset, uint64_t size, uint64_t addr, uint64_t flags, uint32_t ops)
{
	(void)flags;
	if (ops == AMDGPU_VA_OP_UNMAP) {
		for (unsigned i = 0; i < g_nvm; i++)
			if (g_vm[i].va == addr && g_vm[i].len == size) {
				g_vm[i] = g_vm[--g_nvm];
				return 0;
			}
		return -ENOENT;
	}
	if (ops == AMDGPU_VA_OP_CLEAR) {
		unsigned n = g_nvm, w = 0;
		for (unsigned i = 0; i < n; i++) {
			uint64_t s = g_vm[i].va, e = s + g_vm[i].len;
			if (!(addr < e && s < addr + size))
				continue;
			g_vm[i].len = 0;
			if (s < addr && g_nvm < FAKE_VM)
				g_vm[g_nvm].va = s, g_vm[g_nvm++].len = addr - s;
			if (e > addr + size && g_nvm < FAKE_VM)
				g_vm[g_nvm].va = addr + size, g_vm[g_nvm++].len = e - (addr + size);
		}
		for (unsigned i = 0; i < g_nvm; i++)
			if (g_vm[i].len)
				g_vm[w++] = g_vm[i];
		g_nvm = w;
		return 0;
	}
	if (g_fail_map && !--g_fail_map)
		return -EINVAL;
	for (unsigned i = 0; i < g_nvm; i++)
		if (addr < g_vm[i].va + g_vm[i].len && g_vm[i].va < addr + size)
			return -EINVAL;     /* amdgpu_vm_bo_map: a range in use is a conflict */
	if (g_nvm == FAKE_VM)
		return -ENOMEM;
	g_vm[g_nvm].va = addr, g_vm[g_nvm++].len = size;
	g_maplog[g_nmaplog % MAPLOG] = (struct maplog){ bo, offset, addr, size };
	g_nmaplog++;
	return 0;
}

int amdgpu_va_range_alloc(amdgpu_device_handle dev, enum amdgpu_gpu_va_range type, uint64_t size,
			  uint64_t align, uint64_t base, uint64_t *got, amdgpu_va_handle *h, uint64_t flags)
{
	(void)dev, (void)type, (void)size, (void)align, (void)base, (void)flags;
	*got = 0, *h = NULL;
	return -ENOSPC;             /* outside libdrm's manager: the code's fallback */
}

int amdgpu_va_range_free(amdgpu_va_handle h) { (void)h; return 0; }

int amdgpu_create_bo_from_user_mem(amdgpu_device_handle dev, void *cpu, uint64_t size, amdgpu_bo_handle *bo)
{
	(void)dev, (void)cpu, (void)size;
	*bo = (amdgpu_bo_handle)(void *)&g_bos[FAKE_BOS - 1];
	return 0;
}

int amdgpu_query_info(amdgpu_device_handle dev, unsigned id, unsigned size, void *value)
{
	(void)dev;
	if (id != AMDGPU_INFO_MEMORY || size < sizeof(struct drm_amdgpu_memory_info) || g_query_fail)
		return -EINVAL;
	struct drm_amdgpu_memory_info *mi = value;
	mi->vram.usable_heap_size = mi->cpu_accessible_vram.usable_heap_size = g_vram;
	mi->gtt.usable_heap_size = g_gtt;
	mi->vram.total_heap_size = mi->cpu_accessible_vram.total_heap_size = g_vram_mgr ? g_vram_mgr : g_vram;
	mi->gtt.total_heap_size = g_gtt;
	mi->vram.heap_usage = mi->cpu_accessible_vram.heap_usage = g_blind ? 0 : g_vram_used + g_vram_other;
	mi->gtt.heap_usage = g_blind ? 0 : g_gtt_used + g_gtt_other;
	return 0;
}

/* /proc/meminfo answered from g_meminfo (kernel_memory.c reads it with fopen) */
static const char *g_meminfo;
#define MEMINFO_LARGE "MemTotal:       67108864 kB\nMemAvailable:   67108864 kB\n"   /* 64 GiB */
FILE *fopen(const char *path, const char *mode)
{
	static FILE *(*real)(const char *, const char *);
	if (!real)
		real = (FILE *(*)(const char *, const char *))dlsym(RTLD_NEXT, "fopen");
	if (g_meminfo && !strcmp(path, "/proc/meminfo"))
		return fmemopen((void *)g_meminfo, strlen(g_meminfo), "r");
	return real(path, mode);
}

/* ---- the title's queued GPU work as B1 asks it (process.h, ariel_agc_submit_names): one named
 * range and its kind (1 the factor ring, 2 a wait's label), 0 none; whether each call came under
 * the memory lock ---- */

static uint64_t g_nm_va, g_nm_len;
static int g_nm_kind;
static unsigned g_names_calls, g_names_unlocked;
bool ariel_direct_test_held(void);

int ariel_agc_submit_names(uint64_t va, uint64_t len, uint64_t *at)
{
	g_names_calls++;
	g_names_unlocked += !ariel_direct_test_held();
	*at = 0;
	if (!g_nm_kind || !(g_nm_va < va + len && va < g_nm_va + g_nm_len))
		return 0;
	*at = g_nm_va > va ? g_nm_va : va;
	return g_nm_kind;
}

/* ---- the title's queues as the quarantine sees them (agc_private.h): one queue, its buffers handed
 * over and finished, set by case 12 ---- */

static uint32_t g_handed, g_finished;

bool ariel_agc_submit_mark(struct agc_mark *m)
{
	memset(m, 0, sizeof *m);
	m->serial[0] = g_handed;
	return g_handed != g_finished;
}

bool ariel_agc_submit_finished(const struct agc_mark *m)
{
	return (int32_t)(g_finished - m->serial[0]) >= 0;
}

/* ---- kernel_direct.c / kernel_memory.c ---- */

unsigned ariel_direct_quarantined(uint64_t *va, uint64_t *len, unsigned max);

int ariel_memory_init(struct ariel_device *d);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *out);
int sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t len, size_t alignment, int memory_type, int64_t *out);
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t start, size_t alignment);
int sceKernelMapDirectMemory2(void **addr, size_t len, int type, int prot, int flags, int64_t start, size_t alignment);
int sceKernelMunmap(void *addr, size_t len);
int sceKernelReleaseDirectMemory(int64_t start, size_t len);
int sceKernelCheckedReleaseDirectMemory(int64_t start, size_t len);
struct dq { int64_t start, end; int memory_type; };
int sceKernelDirectMemoryQuery(int64_t offset, int flags, struct dq *info, size_t info_size);
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);
int sceKernelMapFlexibleMemory(void **addr, size_t len, int prot, int flags);
int sceKernelReleaseFlexibleMemory(void *addr, size_t len);
int sceKernelAvailableFlexibleMemorySize(size_t *size);
int sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t alignment, int64_t *start_out,
				       size_t *size_out);
#define SCE_EINVAL 0x80020016
int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment);
struct vq { uint64_t start, end, offset; int32_t protection, memory_type; uint8_t bits; char name[32]; uint8_t m, r; };
int sceKernelVirtualQuery(const void *addr, int flags, struct vq *info, uint64_t info_size);
int sceKernelSetVirtualRangeName(const void *addr, uint64_t len, const char *name);
void *ariel_mmap(void *addr, size_t len, int prot, int flags, int fd, int64_t off);
struct batch_map_entry { void *start; uint64_t offset, length; uint8_t prot, type; int16_t reserved; int32_t op; };
int sceKernelBatchMap2(struct batch_map_entry *e, int n, int *n_out, int flags);
int ariel_direct_to_vram(uint64_t va, uint64_t len);
void ariel_direct_test_locked(unsigned lines, unsigned tag, void (*fn)(void));   /* KMEM_TEST_HOOKS */
void ariel_direct_test_reenter(void (*fn)(void));
size_t ariel_direct_test_kept(void);
bool ariel_direct_test_held(void);
void ariel_direct_test_clamp(void);
int sceKernelMprotect(const void *addr, size_t len, int prot);
int ariel_mprotect(void *addr, size_t len, int prot);
int ariel_munmap(void *addr, size_t len);
int sceKernelGetPageTableStats(int *cpu_total, int *cpu_avail, int *gpu_total, int *gpu_avail);

#define MiB (1ull << 20)
#define SCE_ENOMEM 0x8002000c

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static int host_prot(uint64_t va);
static bool all_bytes(uint64_t va, uint64_t len, uint8_t v);
static bool gpu_mapped(uint64_t va);

/* whether the host has anything mapped at va (/proc/self/maps) */
static bool host_mapped(uint64_t va)
{
	FILE *f = fopen("/proc/self/maps", "r");
	char line[512];
	unsigned long lo, hi;
	bool hit = false;
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "%lx-%lx", &lo, &hi) == 2 && va >= lo && va < hi)
			hit = true;
	if (f)
		fclose(f);
	return hit;
}

/* the host's protection letter at va ('r', '-'), or 0 when nothing is mapped there */
static int host_prot(uint64_t va)
{
	FILE *f = fopen("/proc/self/maps", "r");
	char line[512], perms[8];
	unsigned long lo, hi;
	int hit = 0;
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perms) == 3 && va >= lo && va < hi)
			hit = perms[0];
	if (f)
		fclose(f);
	return hit;
}

/* how many of the host's mappings are of the fake's fd */
static unsigned fd_vmas(void)
{
	FILE *f = fopen("/proc/self/maps", "r");
	char line[512];
	unsigned n = 0;
	while (f && fgets(line, sizeof line, f))
		n += strstr(line, "memfd:test_kmem") != NULL;
	if (f)
		fclose(f);
	return n;
}

/* each 16 KiB page of [p, p + len) marked with tag + its index, and the count of pages in
 * [from, to) that still carry their mark */
static void mark(void *p, uint64_t len, uint8_t tag)
{
	for (uint64_t i = 0; i < len / 0x4000; i++)
		((volatile uint8_t *)p)[i * 0x4000] = (uint8_t)(tag + i);
}

static unsigned marked(void *p, uint64_t from, uint64_t to, uint8_t tag)
{
	unsigned n = 0;
	for (uint64_t i = from / 0x4000; i < to / 0x4000; i++)
		n += ((volatile uint8_t *)p)[i * 0x4000] == (uint8_t)(tag + i);
	return n;
}

/* whether every byte of [va, va + len) is v */
static bool all_bytes(uint64_t va, uint64_t len, uint8_t v)
{
	for (uint64_t i = 0; i < len; i++)
		if (((const volatile uint8_t *)(uintptr_t)va)[i] != v)
			return false;
	return true;
}

static bool gpu_mapped(uint64_t va)
{
	for (unsigned i = 0; i < g_nvm; i++)
		if (va >= g_vm[i].va && va < g_vm[i].va + g_vm[i].len)
			return true;
	return false;
}

/* ---- case 10: the pool (sdk/PROPOSAL-direct-memory-pool.md 2A) ---- */

/* the heaps for the next pool, in MiB: GTT room above the flexible budget (448 MiB) and VRAM room
 * above the display reserve (128 MiB), no other user; the pool computes its size from them (told ==
 * backed, sdk/PROPOSAL-direct-memory-pool.md S4): gtt_room + vram_room with MemAvailable above GTT */
static void heaps(uint64_t gtt_room, uint64_t vram_room)
{
	g_gtt = (448 + gtt_room) * MiB, g_vram = (vram_room + 128) * MiB;
	g_gtt_other = g_vram_other = 0;
}

/* the byte at +at of fake BO k, read from the fake's file (where a CPU write really went) */
static int bo_byte(unsigned k, uint64_t at)
{
	uint8_t c = 0;
	return pread(g_fd, &c, 1, (off_t)(g_bos[k].off + at)) == 1 ? c : -1;
}

static long long bo_index(amdgpu_bo_handle bo) { return (long long)((struct fbo *)(void *)bo - g_bos); }

/* the MAP calls since 'from' that put BO k at va from offset off, len bytes */
static unsigned maps_of(unsigned from, unsigned k, uint64_t va, uint64_t off, uint64_t len)
{
	unsigned n = 0;
	for (unsigned i = from; i < g_nmaplog; i++) {
		const struct maplog *l = &g_maplog[i % MAPLOG];
		n += bo_index(l->bo) == k && l->va == va && l->off == off && l->len == len;
	}
	return n;
}

/* a part of case 10 in a child made before the parent's first allocation (no pool yet), with its
 * own fake file and counts; its checks are added to the parent's */
static int *g_shared;
static void run_child(const char *name, void (*fn)(void))
{
	g_shared[0] = g_shared[1] = 0;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		g_fd = memfd_create("test_kmem", 0);
		g_fd_maps = 0;
		g_fd_end = 0, g_nbos = 0, g_nvm = 0, g_frees = 0, g_nmaplog = 0, g_too_big = 0;
		g_gtt_used = g_vram_used = g_gtt_over = g_vram_over = 0;
		g_checks = g_bad = 0;
		fn();
		g_shared[0] = g_checks, g_shared[1] = g_bad;
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	g_checks += g_shared[0] + 1;
	g_bad += g_shared[1];
	if (!WIFEXITED(st) || WEXITSTATUS(st)) {
		printf("[bad] %s: the child ended with status %#x after %d checks\n", name, (unsigned)st, g_shared[0]);
		g_bad++;
	}
}

/* 10a. GTT 1,024 MiB of room, VRAM 1,024: the pool is GTT [0, 1 GiB) + VRAM [1, 2 GiB) */
static void case10a(void)
{
	heaps(1024, 1024);
	int64_t o = -1, x = -1;
	expect("10a: the first allocation (16 KiB)", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10a: at offset 0", o, 0);
	expect("10a: the pool made: two BO creations", g_nbos, 2);
	expect("10a: the first BO in GTT", g_nbos >= 1 && !g_bos[0].vram, 1);
	expect("10a: of the GTT's room, 1,024 MiB", (long long)(g_bos[0].size >> 20), 1024);
	expect("10a: the second BO in VRAM", g_nbos >= 2 && g_bos[1].vram, 1);
	expect("10a: of the rest, 1,024 MiB", (long long)(g_bos[1].size >> 20), 1024);
	expect("10a: no creation over a heap (the fake's count)", g_gtt_over + g_vram_over, 0);
	unsigned n0 = g_nbos, ok = 0;
	for (int i = 0; i < 100; i++)
		ok += !sceKernelAllocateMainDirectMemory(0x10000, 0, 12, &x);
	expect("10a: 100 more allocations", ok, 100);
	expect("10a: no BO creation for them", g_nbos - n0, 0);

	/* one map across two adjacent allocations */
	int64_t ox = -1, oy = -1;
	expect("10a: allocate X (64 KiB)", sceKernelAllocateMainDirectMemory(0x10000, 0, 12, &ox), 0);
	expect("10a: allocate Y (64 KiB)", sceKernelAllocateMainDirectMemory(0x10000, 0, 13, &oy), 0);
	expect("10a: Y right after X", oy, ox + 0x10000);
	void *vxy = NULL, *vx = NULL, *vy = NULL;
	expect("10a: one map across X and Y", sceKernelMapDirectMemory(&vxy, 0x20000, 0x33, 0, ox, 0), 0);
	if (vxy)
		mark(vxy, 0x20000, 0x40);
	expect("10a: map X alone", sceKernelMapDirectMemory(&vx, 0x10000, 0x33, 0, ox, 0), 0);
	expect("10a: map Y alone", sceKernelMapDirectMemory(&vy, 0x10000, 0x33, 0, oy, 0), 0);
	expect("10a: X's view shows X's bytes written through the one address", vxy && vx ? marked(vx, 0, 0x10000, 0x40) : 0, 4);
	expect("10a: Y's view shows Y's", vxy && vy ? marked((uint8_t *)vy - 0x10000, 0x10000, 0x20000, 0x40) : 0, 4);
	if (vy)
		((volatile uint8_t *)vy)[0x100] = 0x99;
	expect("10a: a write through Y's view reads through the one address", vxy ? ((volatile uint8_t *)vxy)[0x10100] : -1, 0x99);
	struct vq q;
	expect("10a: VirtualQuery in its Y part", vxy ? sceKernelVirtualQuery((uint8_t *)vxy + 0x14000, 0, &q, sizeof q) : -1, 0);
	expect("10a: one mapping: its start", (long long)q.start, (long long)(uintptr_t)vxy);
	expect("10a: one mapping: its end", (long long)q.end, (long long)(uintptr_t)vxy + 0x20000);
	expect("10a: one mapping: X's offset", (long long)q.offset, ox);

	/* a map across the GTT/VRAM edge: two GPU maps, back to back, each at its BO's offset */
	int64_t oe = -1;
	expect("10a: allocate 128 KiB across the edge",
	       sceKernelAllocateDirectMemory((int64_t)(1024 * MiB - 0x10000), (int64_t)(2048 * MiB), 0x20000, 0, 12, &oe), 0);
	expect("10a: at the edge less 64 KiB", oe, (long long)(1024 * MiB - 0x10000));
	unsigned l0 = g_nmaplog;
	void *ve = NULL;
	expect("10a: map it", sceKernelMapDirectMemory(&ve, 0x20000, 0x33, 0, oe, 0), 0);
	uint64_t e = (uint64_t)(uintptr_t)ve;
	expect("10a: two GPU maps", g_nmaplog - l0, 2);
	expect("10a: the GTT BO from 1 GiB less 64 KiB at the address", maps_of(l0, 0, e, 1024 * MiB - 0x10000, 0x10000), 1);
	expect("10a: the VRAM BO from 0 right after it", maps_of(l0, 1, e + 0x10000, 0, 0x10000), 1);
	if (ve) {
		((volatile uint8_t *)ve)[0xffff] = 0x5e;
		((volatile uint8_t *)ve)[0x10000] = 0x6f;
	}
	expect("10a: the byte below the edge is in the GTT BO's last byte", bo_byte(0, 1024 * MiB - 1), 0x5e);
	expect("10a: the byte above it in the VRAM BO's first", bo_byte(1, 0), 0x6f);

	/* release, then a new allocation at the same offsets: no BO, the map works */
	unsigned f0 = g_frees;
	n0 = g_nbos;
	expect("10a: release X", sceKernelReleaseDirectMemory(ox, 0x10000), 0);
	expect("10a: no BO freed", g_frees - f0, 0);
	expect("10a: X's view went", vx ? host_mapped((uint64_t)(uintptr_t)vx) : 1, 0);
	int64_t ox2 = -1;
	expect("10a: allocate 64 KiB from X's offset", sceKernelAllocateDirectMemory(ox, (int64_t)(2048 * MiB), 0x10000, 0, 12, &ox2), 0);
	expect("10a: X's offsets again", ox2, ox);
	expect("10a: no BO creation", g_nbos - n0, 0);
	void *vx2 = NULL;
	expect("10a: map them", sceKernelMapDirectMemory(&vx2, 0x10000, 0x33, 0, ox2, 0), 0);
	if (vx2)
		((volatile uint8_t *)vx2)[0x200] = 0x3c;
	expect("10a: a write through it is in the GTT BO at those offsets", bo_byte(0, (uint64_t)ox + 0x200), 0x3c);

	/* a range with an unallocated part keeps its answer */
	int64_t oz = -1;
	expect("10a: allocate 64 KiB at 512 MiB", sceKernelAllocateDirectMemory((int64_t)(512 * MiB), (int64_t)(2048 * MiB), 0x10000, 0, 12, &oz), 0);
	unsigned vm0 = g_nvm;
	void *vz = NULL;
	expect("10a: a map reaching past it: ENOMEM", (unsigned)sceKernelMapDirectMemory(&vz, 0x20000, 0x33, 0, oz, 0), SCE_ENOMEM);
	vz = NULL;
	expect("10a: a map starting below it: ENOMEM", (unsigned)sceKernelMapDirectMemory(&vz, 0x20000, 0x33, 0, oz - 0x10000, 0), SCE_ENOMEM);
	expect("10a: nothing mapped on the GPU by them", g_nvm - vm0, 0);
	vz = NULL;
	expect("10a: the allocation alone maps", sceKernelMapDirectMemory(&vz, 0x10000, 0x33, 0, oz, 0), 0);
	expect("10a: no BO refused as too big", g_too_big, 0);
}

/* 10b. no room in either heap (GTT only the flexible budget, VRAM only the display reserve): the
 * size 0, ENOMEM, no BO; the usage query failing: the same; with room, the pool is made at a later
 * allocation */
static void case10b(void)
{
	heaps(0, 0);
	int64_t o = -1;
	expect("10b: a 16 KiB allocation with no room in either heap: ENOMEM", (unsigned)sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), SCE_ENOMEM);
	expect("10b: no BO made", g_nbos, 0);
	expect("10b: no offset answered", o, -1);
	heaps(1024, 1024);
	g_query_fail = true;
	expect("10b: with the usage query failing: ENOMEM", (unsigned)sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), SCE_ENOMEM);
	expect("10b: no BO made on a guess", g_nbos, 0);
	g_query_fail = false;
	expect("10b: with room and the query answering it is made", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10b: two BOs", g_nbos, 2);
}

/* 10c. another user holds 600 MiB of GTT: the GTT part is the room less it */
static void case10c(void)
{
	heaps(1024, 1624);
	g_gtt_other = 600 * MiB;
	int64_t o = -1;
	expect("10c: allocate with another user in GTT", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10c: two BOs", g_nbos, 2);
	expect("10c: GTT 424 MiB", (long long)(g_bos[0].size >> 20), 424);
	expect("10c: VRAM 1,624 MiB", g_nbos >= 2 ? (long long)(g_bos[1].size >> 20) : -1, 1624);
	expect("10c: no creation over a heap", g_gtt_over + g_vram_over, 0);
}

/* 10d. control: the usage hidden (the code before 1A asked for none): the same pool goes over the
 * GTT, and the fake's count sees it */
static void case10d(void)
{
	heaps(1024, 1624);
	g_gtt_other = 600 * MiB;
	g_blind = true;
	int64_t o = -1;
	expect("10d: control: allocate with the usage hidden", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	g_blind = false;
	expect("10d: control: GTT 1,024 MiB", (long long)(g_bos[0].size >> 20), 1024);
	expect("10d: control: the fake counted the creation over the GTT", g_gtt_over, 1);
}

/* 10e. a part as large as its heap's manager: a VRAM part of 1,024 MiB where the manager reports
 * 1,024 MiB, and one BO must be strictly smaller than the manager: two BOs of 512 MiB; a map across
 * them. With the kernel's figures the case cannot arise today (a part is at most the usable size
 * less the flexible budget or the display reserve, and usable <= the manager's size), so the fake
 * reports a manager smaller than the usable 1,152 MiB to reach the split */
static void case10e(void)
{
	heaps(1024, 1024);       /* VRAM usable 1,152 */
	g_vram_mgr = 1024 * MiB;
	int64_t o = -1;
	expect("10e: allocate", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10e: three BOs (GTT, VRAM, VRAM)", g_nbos, 3);
	expect("10e: none refused as too big", g_too_big, 0);
	expect("10e: the VRAM part in two of 512 MiB", g_nbos == 3 && g_bos[1].vram && g_bos[2].vram &&
	       g_bos[1].size == 512 * MiB && g_bos[2].size == 512 * MiB, 1);
	int64_t oa = -1;
	expect("10e: allocate 128 KiB across the two VRAM BOs",
	       sceKernelAllocateDirectMemory((int64_t)(1536 * MiB - 0x10000), (int64_t)(2048 * MiB), 0x20000, 0, 12, &oa), 0);
	unsigned l0 = g_nmaplog;
	void *va = NULL;
	expect("10e: map it", sceKernelMapDirectMemory(&va, 0x20000, 0x33, 0, oa, 0), 0);
	expect("10e: the first VRAM BO from 512 MiB less 64 KiB", maps_of(l0, 1, (uint64_t)(uintptr_t)va, 512 * MiB - 0x10000, 0x10000), 1);
	expect("10e: the second from 0", maps_of(l0, 2, (uint64_t)(uintptr_t)va + 0x10000, 0, 0x10000), 1);
	g_vram_mgr = 0;
}

/* 10f. the display move: an overlay of the offset space */
static void case10f(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	expect("10f: allocate 1 MiB (GTT)", sceKernelAllocateMainDirectMemory(MiB, 0, 12, &o), 0);
	expect("10f: the pool's VRAM part fills the VRAM but the display reserve: usable = part + 128 MiB",
	       g_nbos >= 2 && g_bos[1].vram ? (long long)((g_vram - g_bos[1].size) >> 20) : -1, 128);
	void *v1 = NULL, *v2 = NULL;
	expect("10f: a view", sceKernelMapDirectMemory(&v1, MiB, 0x33, 0, o, 0), 0);
	expect("10f: a second view", sceKernelMapDirectMemory(&v2, MiB, 0x33, 0, o, 0), 0);
	if (!v1 || !v2)
		return;
	uint64_t a1 = (uint64_t)(uintptr_t)v1, a2 = (uint64_t)(uintptr_t)v2;
	mark(v1, MiB, 0x20);
	/* the buffer registered: [16 KiB, 528 KiB) of the offsets, the overlay [0, 576 KiB) */
	uint64_t buf = a1 + 0x4000, blen = 0x80000;
	g_vram_other = g_vram;          /* another user fills the VRAM */
	unsigned n0 = g_nbos;
	expect("10f: with VRAM full it is not moved", ariel_direct_to_vram(buf, blen), -1);
	expect("10f: no BO made", g_nbos - n0, 0);
	g_vram_other = 0;
	unsigned l0 = g_nmaplog;
	expect("10f: with room it moves", ariel_direct_to_vram(buf, blen), 1);
	expect("10f: one BO made", g_nbos - n0, 1);
	unsigned k = g_nbos - 1;
	expect("10f: in VRAM", g_bos[k].vram, 1);
	expect("10f: VRAM_CONTIGUOUS (amendment 2 of PROPOSAL-display-hotplug: the first commit's pin moves nothing)",
	       (g_bos[k].flags & AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS) != 0, 1);
	expect("10f: still always-valid and CPU-accessible",
	       (g_bos[k].flags & (AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED)) ==
	       (AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED), 1);
	expect("10f: the pool's BO not contiguous", (g_bos[0].flags & AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS) == 0, 1);
	expect("10f: widened to 64 KiB: 576 KiB", (long long)g_bos[k].size, 0x90000);
	expect("10f: both views remapped onto it at their addresses", maps_of(l0, k, a1, 0, 0x90000) + maps_of(l0, k, a2, 0, 0x90000), 2);
	expect("10f: the bytes kept in both views", marked(v1, 0, MiB, 0x20) + marked(v2, 0, MiB, 0x20), 128);
	((volatile uint8_t *)v1)[0x8000] = 0xab;
	expect("10f: a write through one view reads through the other", ((volatile uint8_t *)v2)[0x8000], 0xab);
	expect("10f: it went to the VRAM BO", bo_byte(k, 0x8000), 0xab);
	expect("10f: not to the pool", bo_byte(0, (uint64_t)o + 0x8000), 0x22);
	((volatile uint8_t *)v1)[0xa0000] = 0xcd;
	expect("10f: above the range the views stay on the pool", bo_byte(0, (uint64_t)o + 0xa0000), 0xcd);
	expect("10f: and agree", ((volatile uint8_t *)v2)[0xa0000], 0xcd);
	struct vq q;
	expect("10f: VirtualQuery of the first view", sceKernelVirtualQuery((void *)(uintptr_t)(a1 + 0x50000), 0, &q, sizeof q), 0);
	expect("10f: still one mapping: start", (long long)q.start, (long long)a1);
	expect("10f: still one mapping: end", (long long)q.end, (long long)(a1 + MiB));
	amdgpu_bo_handle bo = NULL;
	uint64_t bo_off = 1;
	expect("10f: the scanout's BO", ariel_direct_bo_at(buf, blen, &bo, &bo_off), 0);
	expect("10f: the VRAM BO", bo ? bo_index(bo) : -1, k);
	expect("10f: at 16 KiB in it", (long long)bo_off, 0x4000);
	/* a later map of the offsets uses the overlay, and the pool past it */
	l0 = g_nmaplog;
	void *v3 = NULL;
	expect("10f: a later view", sceKernelMapDirectMemory(&v3, MiB, 0x33, 0, o, 0), 0);
	uint64_t a3 = (uint64_t)(uintptr_t)v3;
	expect("10f: the VRAM BO below 576 KiB", maps_of(l0, k, a3, 0, 0x90000), 1);
	expect("10f: the pool's GTT BO above", maps_of(l0, 0, a3 + 0x90000, (uint64_t)o + 0x90000, MiB - 0x90000), 1);
	expect("10f: it shows the write", v3 ? ((volatile uint8_t *)v3)[0x8000] : -1, 0xab);
	expect("10f: moving it again: already VRAM", ariel_direct_to_vram(buf, blen), 0);
	/* a buffer in the pool's VRAM part is not moved */
	int64_t ov = -1;
	void *vv = NULL;
	expect("10f: allocate in the pool's VRAM part",
	       sceKernelAllocateDirectMemory((int64_t)(1024 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &ov), 0);
	expect("10f: map it", sceKernelMapDirectMemory(&vv, MiB, 0x33, 0, ov, 0), 0);
	n0 = g_nbos;
	expect("10f: already VRAM", vv ? ariel_direct_to_vram((uint64_t)(uintptr_t)vv, MiB) : -1, 0);
	expect("10f: no BO made", g_nbos - n0, 0);
	/* released, the overlay goes, and the offsets are the pool's again */
	unsigned f0 = g_frees;
	uint64_t vram0 = g_vram_used;
	expect("10f: release the 1 MiB", sceKernelReleaseDirectMemory(o, MiB), 0);
	expect("10f: the VRAM BO freed", g_frees - f0, 1);
	expect("10f: its VRAM given back", (long long)(vram0 - g_vram_used), 0x90000);
	int64_t o2 = -1;
	expect("10f: allocate it again", sceKernelAllocateMainDirectMemory(MiB, 0, 12, &o2), 0);
	l0 = g_nmaplog;
	void *v4 = NULL;
	expect("10f: map it", sceKernelMapDirectMemory(&v4, MiB, 0x33, 0, o2, 0), 0);
	expect("10f: the pool's GTT BO again", maps_of(l0, 0, (uint64_t)(uintptr_t)v4, (uint64_t)o2, MiB), 1);
}

/* the bytes of [p, p + len) that are not 0 */
static unsigned nonzero(const void *p, uint64_t len)
{
	unsigned n = 0;
	for (uint64_t i = 0; i < len; i++)
		n += ((const volatile uint8_t *)p)[i] != 0;
	return n;
}

/* allocate len at off, map it, write 'tag' over it, release it, allocate it again and map it: the
 * new view (NULL on a failure) */
static void *reuse(const char *what, int64_t off, uint64_t len, uint8_t tag)
{
	int64_t o = -1;
	void *v = NULL;
	char m[160];
	snprintf(m, sizeof m, "10g: %s: allocate", what);
	expect(m, sceKernelAllocateDirectMemory(off, (int64_t)(2048 * MiB), len, 0, 12, &o), 0);
	snprintf(m, sizeof m, "10g: %s: map", what);
	expect(m, o == off ? sceKernelMapDirectMemory(&v, len, 0x33, 0, o, 0) : -1, 0);
	if (!v)
		return NULL;
	memset(v, tag, len);
	snprintf(m, sizeof m, "10g: %s: release", what);
	expect(m, sceKernelReleaseDirectMemory(o, len), 0);
	v = NULL;
	snprintf(m, sizeof m, "10g: %s: allocate the same offsets again", what);
	expect(m, sceKernelAllocateDirectMemory(off, (int64_t)(2048 * MiB), len, 0, 12, &o) || o != off, 0);
	snprintf(m, sizeof m, "10g: %s: map them", what);
	expect(m, sceKernelMapDirectMemory(&v, len, 0x33, 0, o, 0), 0);
	return v;
}

/* 10g. reused pages are zeroed at allocation, never-used ones not touched (AnyPS5 6c1efc7
 * DirectMemory.cpp:347-365 ZeroReusedPhysical) */
static void case10g(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	expect("10g: the first allocation makes the pool", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	/* a clearing view that cannot be made (the GTT BO has none yet: it is made at the first clear and
	 * kept): the allocation fails, nothing allocated */
	int64_t of = -1;
	expect("10g: 1 MiB at 48 MiB", sceKernelAllocateDirectMemory((int64_t)(48 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &of), 0);
	expect("10g: released", sceKernelReleaseDirectMemory(of, MiB), 0);
	g_fd_refuse = true;
	of = -1;
	expect("10g: with the views refused the reuse is ENOMEM",
	       (unsigned)sceKernelAllocateDirectMemory((int64_t)(48 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &of), SCE_ENOMEM);
	g_fd_refuse = false;
	struct dq d;
	expect("10g: nothing allocated there", (unsigned)sceKernelDirectMemoryQuery((int64_t)(48 * MiB), 0, &d, sizeof d), 0x8002000d);
	expect("10g: no offset answered", of, -1);
	expect("10g: it succeeds once the view can be made",
	       sceKernelAllocateDirectMemory((int64_t)(48 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &of), 0);
	/* a marker in the pool's file at a never-allocated offset (8 MiB) survives its allocation */
	uint8_t mk = 0xa5;
	expect("10g: a marker written into the GTT BO at 8 MiB", pwrite(g_fd, &mk, 1, (off_t)(g_bos[0].off + 8 * MiB + 0x123)), 1);
	int64_t om = -1;
	void *vm = NULL;
	expect("10g: allocate 64 KiB at 8 MiB (never used)", sceKernelAllocateDirectMemory((int64_t)(8 * MiB), (int64_t)(2048 * MiB), 0x10000, 0, 12, &om), 0);
	expect("10g: map it", sceKernelMapDirectMemory(&vm, 0x10000, 0x33, 0, om, 0), 0);
	expect("10g: the marker is not cleared (a never-used page is left alone)", vm ? ((volatile uint8_t *)vm)[0x123] : -1, 0xa5);
	/* reused in GTT */
	void *v = reuse("GTT", (int64_t)(16 * MiB), 0x10000, 0x77);
	expect("10g: GTT: the reused bytes read zero", v ? nonzero(v, 0x10000) : 1, 0);
	expect("10g: GTT: zero in the BO", bo_byte(0, 16 * MiB + 0xfff0), 0);
	/* reused across the GTT/VRAM edge */
	v = reuse("the edge", (int64_t)(1024 * MiB - 0x10000), 0x20000, 0x6e);
	expect("10g: the edge: the reused bytes read zero", v ? nonzero(v, 0x20000) : 1, 0);
	expect("10g: the edge: zero in the VRAM BO", bo_byte(1, 0x100), 0);
	/* reused under a freed overlay: the pool still holds the bytes written before the move */
	int64_t ov = -1;
	void *vv = NULL;
	expect("10g: allocate 1 MiB at 32 MiB", sceKernelAllocateDirectMemory((int64_t)(32 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &ov), 0);
	expect("10g: map it", sceKernelMapDirectMemory(&vv, MiB, 0x33, 0, ov, 0), 0);
	if (vv)
		memset(vv, 0x5b, MiB);
	/* contiguous VRAM refused: moved all the same, by a BO made without the flag (one log line) */
	g_no_contiguous = true;
	unsigned c0 = g_contig_refused, n1 = g_nbos;
	expect("10g: moved to VRAM", vv ? ariel_direct_to_vram((uint64_t)(uintptr_t)vv, MiB) : -1, 1);
	g_no_contiguous = false;
	expect("10g: contiguous refused once, then one BO without the flag", g_contig_refused - c0 == 1 && g_nbos - n1 == 1 &&
	       !(g_bos[g_nbos - 1].flags & AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS) && g_bos[g_nbos - 1].vram, 1);
	if (vv)
		memset(vv, 0x5c, MiB);
	unsigned f0 = g_frees;
	expect("10g: release it", sceKernelReleaseDirectMemory(ov, MiB), 0);
	expect("10g: the overlay freed", g_frees - f0, 1);
	expect("10g: the pool still holds the bytes from before the move", bo_byte(0, 32 * MiB + 0x40), 0x5b);
	vv = NULL;
	expect("10g: allocate it again", sceKernelAllocateDirectMemory((int64_t)(32 * MiB), (int64_t)(2048 * MiB), MiB, 0, 12, &ov), 0);
	expect("10g: map it", sceKernelMapDirectMemory(&vv, MiB, 0x33, 0, ov, 0), 0);
	expect("10g: under the freed overlay the reused bytes read zero", vv ? nonzero(vv, MiB) : 1, 0);
}

/* the host's mappings of the fake's file in [lo, lo + len) of it (/proc/self/maps: the memfd's
 * inode, the file offset of each mapping's start) */
static unsigned fd_views(uint64_t lo, uint64_t len)
{
	struct stat st;
	if (fstat(g_fd, &st))
		return ~0u;
	FILE *f = fopen("/proc/self/maps", "r");
	char line[512], perms[8];
	unsigned long a, b, fo, ino;
	unsigned maj, mnr, n = 0;
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "%lx-%lx %7s %lx %x:%x %lu", &a, &b, perms, &fo, &maj, &mnr, &ino) == 7 &&
		    ino == (unsigned long)st.st_ino && fo >= lo && fo < lo + len)
			n++;
	if (f)
		fclose(f);
	return n;
}

/* 'cycles' times: dirty [off, off + len) in fake BO k's file at +at, release the offsets, allocate
 * them again; the cycles after which a byte there is not zero */
static unsigned dirty_cycles(int64_t off, uint64_t len, unsigned k, uint64_t at, unsigned cycles)
{
	unsigned dirty = 0;
	static uint8_t junk[0x30000];
	memset(junk, 0xc3, sizeof junk);
	for (unsigned c = 0; c < cycles; c++) {
		int64_t o = -1;
		if (pwrite(g_fd, junk, len, (off_t)(g_bos[k].off + at)) != (ssize_t)len ||
		    sceKernelReleaseDirectMemory(off, len) ||
		    sceKernelAllocateDirectMemory(off, (int64_t)(2048 * MiB), len, 0, 12, &o) || o != off) {
			dirty++;
			continue;
		}
		dirty += bo_byte(k, at) != 0 || bo_byte(k, at + len / 2) != 0 || bo_byte(k, at + len - 1) != 0;
	}
	return dirty;
}

/* 10k. the clearing view (pool_zero_reused): one CPU view per BO, made at its first clear and kept,
 * not a view per allocation (the board 2026-12-02: 104 of an allocation's 116 us were the per-clear
 * view's faults and munmap). Reused pages read zero in the GTT BO and in the VRAM BO over 200
 * cycles each, with one map of the fd per BO; an overlay's (a moved range's) view clears its pages
 * and is gone with its BO. Controls (make check): test_kmem_m5 skips the memset, test_kmem_m6 maps
 * and unmaps a view per clear (as before), test_kmem_m7 leaves the overlay's view mapped. */
static void case10k(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	expect("10k: the first allocation makes the pool", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10k: two pool BOs (GTT, VRAM)", g_nbos == 2 && !g_bos[0].vram && g_bos[1].vram, 1);
	expect("10k: no map of the fd yet", g_fd_maps, 0);
	/* GTT: 192 KiB (the board's block) at 64 MiB, first allocated (not a reuse), then 200 reuses */
	int64_t og = -1;
	expect("10k: GTT: 192 KiB at 64 MiB", sceKernelAllocateDirectMemory((int64_t)(64 * MiB), (int64_t)(2048 * MiB), 0x30000, 0, 12, &og), 0);
	unsigned m0 = g_fd_maps;
	expect("10k: GTT: 200 reuses, every one read zero in the BO", dirty_cycles(og, 0x30000, 0, 64 * MiB, 200), 0);
	expect("10k: GTT: one map of the fd for all 200 clears", g_fd_maps - m0, 1);
	expect("10k: GTT: one host view of the GTT BO, kept", fd_views(g_bos[0].off, g_bos[0].size), 1);
	/* VRAM: the same at 1,536 MiB (the VRAM BO's +512 MiB) */
	int64_t ovr = -1;
	expect("10k: VRAM: 192 KiB at 1,536 MiB", sceKernelAllocateDirectMemory((int64_t)(1536 * MiB), (int64_t)(2048 * MiB), 0x30000, 0, 12, &ovr), 0);
	m0 = g_fd_maps;
	expect("10k: VRAM: 200 reuses, every one read zero in the BO", dirty_cycles(ovr, 0x30000, 1, 512 * MiB, 200), 0);
	expect("10k: VRAM: one map of the fd for all 200 clears", g_fd_maps - m0, 1);
	expect("10k: VRAM: one host view of the VRAM BO, kept", fd_views(g_bos[1].off, g_bos[1].size), 1);
	expect("10k: the GTT BO's view still one", fd_views(g_bos[0].off, g_bos[0].size), 1);
	/* an overlay: A (16 KiB at 96 MiB) moved to VRAM makes the overlay [96 MiB, +64 KiB); B (the next
	 * 16 KiB) allocated, released and allocated again is cleared through the overlay's own view */
	int64_t oa = -1, ob = -1;
	void *va = NULL;
	expect("10k: A: 16 KiB at 96 MiB", sceKernelAllocateDirectMemory((int64_t)(96 * MiB), (int64_t)(2048 * MiB), 0x4000, 0, 12, &oa), 0);
	expect("10k: A mapped", sceKernelMapDirectMemory(&va, 0x4000, 0x33, 0, oa, 0), 0);
	unsigned n0 = g_nbos;
	expect("10k: A moved to VRAM", va ? ariel_direct_to_vram((uint64_t)(uintptr_t)va, 0x4000) : -1, 1);
	expect("10k: the overlay is one new BO of 64 KiB", g_nbos - n0 == 1 && g_bos[n0].size == 0x10000, 1);
	unsigned k = n0;
	expect("10k: B: 16 KiB at 96 MiB + 16 KiB", sceKernelAllocateDirectMemory((int64_t)(96 * MiB + 0x4000), (int64_t)(2048 * MiB), 0x4000, 0, 12, &ob), 0);
	m0 = g_fd_maps;
	expect("10k: B reused 3 times, read zero in the overlay's BO", dirty_cycles(ob, 0x4000, k, 0x4000, 3), 0);
	expect("10k: one map of the fd for the overlay's clears", g_fd_maps - m0, 1);
	expect("10k: the overlay's BO has two host views (A's and the clearing one)", fd_views(g_bos[k].off, 0x10000), 2);
	unsigned f0 = g_frees;
	expect("10k: release A and B", sceKernelReleaseDirectMemory(oa, 0x8000), 0);
	expect("10k: the overlay's BO freed", g_frees - f0, 1);
	expect("10k: no host view of the freed BO left", fd_views(g_bos[k].off, 0x10000), 0);
	/* the offsets are the pool's again: a reuse there is cleared through the GTT BO's kept view */
	m0 = g_fd_maps;
	expect("10k: B's offsets allocated again", sceKernelAllocateDirectMemory((int64_t)(96 * MiB + 0x4000), (int64_t)(2048 * MiB), 0x4000, 0, 12, &ob), 0);
	expect("10k: B reused in the pool, read zero in the GTT BO", dirty_cycles(ob, 0x4000, 0, 96 * MiB + 0x4000, 3), 0);
	expect("10k: no new map of the fd", g_fd_maps - m0, 0);
}

/* 10l. the pool's clear of reused pages after g_mem's unlock (kernel_direct.c clear_after; title E's
 * streaming bursts held g_mem 304-657 ms a second, the clear 89-245 ms of it, run trace2): during
 * the clear of a reused GTT range the calling thread does not hold g_mem and another thread's
 * memory call completes; the reused bytes still read zero when the allocation returns; an
 * overlay's reuse is cleared under the lock (no call of the hook) and reads zero; a display
 * buffer moved to VRAM while a neighbouring block's clear is pending (the hook) does not carry that
 * block's stale bytes: the block's edge chunk, shared with the buffer, was cleared under the lock.
 * Controls (make check): test_kmem_m28 (KMEM_CLEAR_MUTATION 1, every clear under the lock as
 * before): the hook is never called, 3 bad; test_kmem_m29 (KMEM_CLEAR_MUTATION 2, the edges after
 * the unlock too): the moved chunk keeps the stale bytes, 1 bad. */
extern void (*ariel_direct_test_clear_hook)(void);
static unsigned g_clear_calls;
static bool g_clear_held, g_clear_other_done;
static void *clear_other(void *unused)
{
	(void)unused;
	struct dq d;
	(void)sceKernelDirectMemoryQuery(0, 1, &d, sizeof d);   /* takes g_mem */
	return NULL;
}
static uint64_t g_move_va;     /* a display buffer the hook moves to VRAM (0: none) */
static int g_move_ret = -2;
static void clear_hook(void)
{
	if (g_move_va) {
		g_move_ret = ariel_direct_to_vram(g_move_va, 0x4000);
		g_move_va = 0;
	}
	g_clear_calls++;
	g_clear_held |= ariel_direct_test_held();
	pthread_t t;
	if (pthread_create(&t, NULL, clear_other, NULL))
		return;
	struct timespec dl;
	clock_gettime(CLOCK_REALTIME, &dl);
	dl.tv_sec += 2;
	if (!pthread_timedjoin_np(t, NULL, &dl))
		g_clear_other_done = true;
	else
		pthread_detach(t);
}
static void case10l(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	expect("10l: the first allocation makes the pool", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	ariel_direct_test_clear_hook = clear_hook;
	void *v = reuse("10l GTT", (int64_t)(16 * MiB), 0x30000, 0x5a);
	expect("10l: the reused GTT bytes read zero at the return", v ? nonzero(v, 0x30000) : 1, 0);
	expect("10l: the clear ran after the unlock (the hook called)", g_clear_calls >= 1, 1);
	expect("10l: g_mem not held by the clearing thread", g_clear_held, 0);
	expect("10l: another thread's memory call completed during the clear", g_clear_other_done || !g_clear_calls, 1);
	/* an overlay's reuse: cleared under the lock, no call of the hook */
	int64_t oa = -1;
	void *va = NULL;
	expect("10l: A: 16 KiB at 96 MiB", sceKernelAllocateDirectMemory((int64_t)(96 * MiB), (int64_t)(2048 * MiB), 0x4000, 0, 12, &oa), 0);
	expect("10l: A mapped", sceKernelMapDirectMemory(&va, 0x4000, 0x33, 0, oa, 0), 0);
	expect("10l: A moved to VRAM", va ? ariel_direct_to_vram((uint64_t)(uintptr_t)va, 0x4000) : -1, 1);
	unsigned c0 = g_clear_calls;
	void *vb = reuse("10l overlay", (int64_t)(96 * MiB + 0x4000), 0x4000, 0x6b);
	expect("10l: the overlay's reused bytes read zero", vb ? nonzero(vb, 0x4000) : 1, 0);
	expect("10l: the overlay's clear made under the lock (no hook call)", g_clear_calls - c0, 0);
	/* the move during a pending clear: D (16 KiB at 200 MiB, mapped) and B, 256 KiB reused right after
	 * it, so B's first 48 KiB share D's 64 KiB chunk; the hook moves D while B's clear is pending */
	int64_t od = -1, ob = -1;
	void *vd = NULL, *vb2 = NULL;
	expect("10l: B first allocated", sceKernelAllocateDirectMemory((int64_t)(200 * MiB + 0x4000), (int64_t)(2048 * MiB), 0x40000, 0, 12, &ob), 0);
	expect("10l: B mapped", sceKernelMapDirectMemory(&vb2, 0x40000, 0x33, 0, ob, 0), 0);
	if (vb2)
		memset(vb2, 0x7c, 0x40000);
	expect("10l: B released", sceKernelReleaseDirectMemory(ob, 0x40000), 0);
	expect("10l: D: 16 KiB at 200 MiB", sceKernelAllocateDirectMemory((int64_t)(200 * MiB), (int64_t)(2048 * MiB), 0x4000, 0, 12, &od), 0);
	expect("10l: D mapped", sceKernelMapDirectMemory(&vd, 0x4000, 0x33, 0, od, 0), 0);
	g_move_va = (uint64_t)(uintptr_t)vd;
	unsigned c1 = g_clear_calls;
	expect("10l: B reused", sceKernelAllocateDirectMemory((int64_t)(200 * MiB + 0x4000), (int64_t)(2048 * MiB), 0x40000, 0, 12, &ob), 0);
	expect("10l: the hook ran (B's whole chunks cleared after the unlock)", g_clear_calls - c1, 1);
	expect("10l: D moved to VRAM during B's pending clear", g_move_ret, 1);
	vb2 = NULL;
	expect("10l: B mapped again", sceKernelMapDirectMemory(&vb2, 0x40000, 0x33, 0, ob, 0), 0);
	expect("10l: B reads zero, its edge in D's moved chunk too", vb2 ? nonzero(vb2, 0x40000) : 1, 0);
	ariel_direct_test_clear_hook = NULL;
}

/* 10h. the pool's GTT part bounded by MemAvailable now (sdk/PROPOSAL-direct-memory-pool.md S4):
 * GTT room 1,024 MiB above the flexible budget, MemAvailable 1,560 MiB = 512 floor + 448 flexible +
 * 600: the GTT part is 600 MiB, the size told their sum with the VRAM room, 1,624 MiB, rounded
 * down to 512 MiB, 1,536, and the VRAM part the rest, 936 (the rounding takes the VRAM part's);
 * with MemAvailable below floor + flexible and no VRAM room: the size 0, ENOMEM */
static void case10h(void)
{
	heaps(1024, 0);
	g_meminfo = "MemTotal:       16000000 kB\nMemAvailable:     921600 kB\n";    /* 900 MiB */
	int64_t o = -1;
	expect("10h: MemAvailable 900 (GTT part 0), no VRAM room: ENOMEM",
	       (unsigned)sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), SCE_ENOMEM);
	expect("10h: no BO made", g_nbos, 0);
	heaps(1024, 1024);
	g_meminfo = "MemTotal:       16000000 kB\nMemAvailable:    1597440 kB\n";    /* 1,560 MiB */
	expect("10h: MemAvailable 1,560: allocate", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10h: two BOs", g_nbos, 2);
	expect("10h: GTT 600 MiB (MemAvailable - floor - flexible)", (long long)(g_bos[0].size >> 20), 600);
	expect("10h: VRAM 936 MiB (the rest of the size, not its room 1,024)", g_nbos >= 2 ? (long long)(g_bos[1].size >> 20) : -1, 936);
	expect("10h: the size told 1,536 MiB (600 + 1,024 = 1,624 rounded down to 512 MiB)",
	       (long long)(sceKernelGetDirectMemorySize() >> 20), 1536);
	expect("10h: no creation over a heap", g_gtt_over + g_vram_over, 0);
	g_meminfo = MEMINFO_LARGE;
}

/* 10i. told == backed: GTT used between ariel_memory_init and the pool (the title's module images,
 * ariel_run.c, or another user): the pool computes the size again, backs exactly it, and the title
 * is told that (924 + 1,024 = 1,948 MiB rounded down to 512 MiB: 1,536, the VRAM part 612). Before
 * (2026-11-25): the start's 2,048 MiB kept, the VRAM short of the rest, ENOMEM */
static void case10i(void)
{
	heaps(1024, 1024);
	expect("10i: memory init", ariel_memory_init(g_ariel.dev), 0);
	expect("10i: the size at start 2,048 MiB", (long long)(g_ariel.direct_size >> 20), 2048);
	g_gtt_other = 100 * MiB;        /* the images' GTT BOs, made after it */
	int64_t o = -1;
	expect("10i: the first allocation after 100 MiB more GTT", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o), 0);
	expect("10i: two BOs", g_nbos, 2);
	expect("10i: GTT 924 MiB", (long long)(g_bos[0].size >> 20), 924);
	expect("10i: VRAM 612 MiB", g_nbos >= 2 ? (long long)(g_bos[1].size >> 20) : -1, 612);
	expect("10i: the size told 1,536 MiB, what the pool backs",
	       (long long)(sceKernelGetDirectMemorySize() >> 20), 1536);
	expect("10i: the BOs add up to it", g_nbos >= 2 ? (long long)((g_bos[0].size + g_bos[1].size) >> 20) : -1, 1536);
	expect("10i: no creation over a heap", g_gtt_over + g_vram_over, 0);
	int64_t x = -1;
	expect("10i: the last 16 KiB of the told size allocates",
	       sceKernelAllocateDirectMemory((int64_t)(1536 * MiB - 0x4000), (int64_t)(4096 * MiB), 0x4000, 0, 12, &x), 0);
	expect("10i: nothing above it", (unsigned)sceKernelAllocateDirectMemory((int64_t)(1536 * MiB), (int64_t)(4096 * MiB),
	       0x4000, 0, 12, &x), 0x80020023);   /* SCE_EAGAIN */
}

/* 10j. sceKernelGetDirectMemorySize before any allocation makes the pool (the title never reads a
 * size that is not backed); no room: 0, and ariel_direct_pool_init (ariel-run's call before the
 * title's code) -1; with room both make it once */
static void case10j(void)
{
	heaps(0, 0);
	expect("10j: no room: the size read is 0", (long long)sceKernelGetDirectMemorySize(), 0);
	expect("10j: no room: ariel_direct_pool_init -1", ariel_direct_pool_init(), -1);
	expect("10j: no BO made", g_nbos, 0);
	heaps(1024, 1024);
	expect("10j: the size read before any allocation: 2,048 MiB", (long long)(sceKernelGetDirectMemorySize() >> 20), 2048);
	expect("10j: the read made the pool: two BOs", g_nbos, 2);
	expect("10j: ariel_direct_pool_init: 0, no BO more", ariel_direct_pool_init() * 100 + (int)(g_nbos - 2), 0);
	int64_t o = -1;
	expect("10j: an allocation: no BO more", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) * 100 + (int)(g_nbos - 2), 0);
}

/* ---- case 13: the memory log's rule (kernel_direct.c MEM_LINE) and the overlay loop ---- */

/* stdout into a memfd while a part runs (cap_begin), then its text back (cap_end, malloc'd) */
static int g_cap_fd = -1, g_cap_saved = -1;
static void cap_begin(void)
{
	fflush(stdout);
	g_cap_fd = memfd_create("test_kmem_log", 0);
	g_cap_saved = dup(1);
	dup2(g_cap_fd, 1);
}

static char *cap_end(void)
{
	fflush(stdout);
	dup2(g_cap_saved, 1);
	close(g_cap_saved);
	off_t n = lseek(g_cap_fd, 0, SEEK_END);
	char *s = calloc((size_t)(n > 0 ? n : 0) + 1, 1);
	if (s && n > 0 && pread(g_cap_fd, s, (size_t)n, 0) != n)
		s[0] = 0;
	close(g_cap_fd);
	return s;
}

/* the lines of text that start with prefix and hold has (NULL: any) */
static unsigned lines_with(const char *text, const char *prefix, const char *has)
{
	unsigned n = 0;
	size_t pl = strlen(prefix);
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		size_t len = e ? (size_t)(e - l) : strlen(l);
		if (len >= pl && !memcmp(l, prefix, pl)) {
			if (!has) {
				n++;
			} else {
				const char *h = l;
				size_t hl = strlen(has);
				for (; h + hl <= l + len; h++)
					if (!memcmp(h, has, hl)) {
						n++;
						break;
					}
			}
		}
		l = e ? e + 1 : l + len;
	}
	return n;
}

/* an aggregate line: "[memory] <span>: N allocate (...)"; the sum of the allocations it counts over
 * every aggregate line of text */
static unsigned long long aggregate_allocs(const char *text)
{
	unsigned long long sum = 0;
	for (const char *l = text; l && (l = strstr(l, "[memory] ")); l++) {
		if (l != text && l[-1] != '\n')
			continue;
		const char *c = strchr(l, ':'), *e = strchr(l, '\n');
		unsigned long long n;
		if (c && (!e || c < e) && c[1] == ' ' && l[9] >= '0' && l[9] <= '9' && sscanf(c + 2, "%llu allocate", &n) == 1)
			sum += n;
	}
	return sum;
}

/* the aggregate lines of a second: "[memory] <digits> s: " (a slow host may print "2 s: ") */
static unsigned period_lines(const char *text)
{
	unsigned n = 0;
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		if (!strncmp(l, "[memory] ", 9)) {
			const char *d = l + 9;
			while (*d >= '0' && *d <= '9')
				d++;
			n += d > l + 9 && !strncmp(d, " s: ", 4);
		}
		l = e ? e + 1 : NULL;
	}
	return n;
}

/* what the capture holds so far (cap_begin), malloc'd */
static char *cap_peek(void)
{
	fflush(stdout);
	off_t n = lseek(g_cap_fd, 0, SEEK_END);
	char *s = calloc((size_t)(n > 0 ? n : 0) + 1, 1);
	if (s && n > 0 && pread(g_cap_fd, s, (size_t)n, 0) != n)
		s[0] = 0;
	return s;
}

static unsigned peek_count(const char *what)
{
	char *t = cap_peek();
	unsigned n = t ? lines_with(t, what, NULL) : 99;
	free(t);
	return n;
}

/* the position of the first line starting with what in text, or -1 */
static long line_at(const char *text, const char *what)
{
	size_t wl = strlen(what);
	for (const char *l = text; l && *l;) {
		if (!strncmp(l, what, wl))
			return (long)(l - text);
		const char *e = strchr(l, '\n');
		l = e ? e + 1 : NULL;
	}
	return -1;
}

/* 13p. the lines kept under g_mem (kernel_direct.c mem_print): written at the outermost unlock */
static unsigned g_p_a, g_p_b2, g_p_b1;
static void p_a(void) { g_p_a = peek_count("[memory] test 1:"); }
static void p_b2(void) { g_p_b2 = peek_count("[memory] test 2:") + peek_count("[memory] test 3:"); }
static void p_b1(void)
{
	ariel_direct_test_locked(1, 3, p_b2);
	g_p_b1 = peek_count("[memory] test 2:") + peek_count("[memory] test 3:");
}

static void case13p(void)
{
	cap_begin();
	ariel_direct_test_locked(1, 1, p_a);
	unsigned a_after = peek_count("[memory] test 1:");
	ariel_direct_test_locked(1, 2, p_b1);
	ariel_direct_test_locked(40, 4, NULL);   /* 40 lines of ~140 bytes: past g_out's 2 KiB */
	char *t = cap_end();
	if (!t)
		return;
	expect("13p (a): a line printed under the lock not written while it is held", g_p_a, 0);
	expect("13p (a): written at the unlock (control: the capture sees it)", a_after, 1);
	expect("13p (b): nested, nothing written inside the inner lock", g_p_b2, 0);
	expect("13p (b): nor at the inner unlock", g_p_b1, 0);
	long b2 = line_at(t, "[memory] test 2:"), b3 = line_at(t, "[memory] test 3:");
	expect("13p (b): both written at the outermost unlock, in order", b2 >= 0 && b3 > b2, 1);
	unsigned in_order = 0;
	long last = -1;
	for (unsigned i = 1; i <= 40; i++) {
		char want[64];
		snprintf(want, sizeof want, "[memory] test 4: line %u of 40,", i);
		long at = line_at(t, want);
		in_order += at > last;
		last = at > last ? at : last;
	}
	expect("13p (c): past 2 KiB, all 40 lines written in order", in_order, 40);
	expect("13p (c): none twice", lines_with(t, "[memory] test 4:", NULL), 40);
	free(t);
}

/* 13s. a fault or a stop on the thread holding g_mem writes its kept lines first (trap.c calls
 * ariel_direct_log_flush_signal; the fault handler here does the same); another thread's call
 * writes nothing. Each in a grandchild whose output comes back through a pipe. */
static bool g_s_flush;
static void s_on_bus(int sig)
{
	(void)sig;
	if (g_s_flush)
		ariel_direct_log_flush_signal();
	static const char m[] = "[fault] test SIGBUS\n";
	(void)!write(1, m, sizeof m - 1);
	_exit(8);
}
static void s_raise(void) { raise(SIGBUS); }
static void s_stop(void) { ariel_stop("13s: a stop while holding the memory lock\n"); }
static void *s_other(void *arg) { (void)arg; ariel_direct_log_flush_signal(); return NULL; }
static void s_thread(void)
{
	pthread_t th;
	if (!pthread_create(&th, NULL, s_other, NULL))
		pthread_join(th, NULL);
	static const char m[] = "[test] the other thread's call returned\n";
	(void)!write(1, m, sizeof m - 1);
}

static void s_body_fault(void)
{
	struct sigaction sa = { 0 };
	sa.sa_handler = s_on_bus;
	sigaction(SIGBUS, &sa, NULL);
	ariel_direct_test_locked(1, 5, s_raise);
}
static void s_body_stop(void) { ariel_direct_test_locked(1, 6, s_stop); }
static void s_body_thread(void) { ariel_direct_test_locked(1, 7, s_thread); }

static int grandchild(void (*body)(void), char *out, size_t n)
{
	int pfd[2];
	out[0] = 0;
	if (pipe(pfd))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		close(pfd[0]);
		dup2(pfd[1], 1);
		body();
		fflush(stdout);
		_exit(0);
	}
	close(pfd[1]);
	size_t got = 0;
	ssize_t r;
	while (got + 1 < n && (r = read(pfd[0], out + got, n - 1 - got)) > 0)
		got += (size_t)r;
	out[got] = 0;
	close(pfd[0]);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* 13r. a print under the same lock between a line's formatting and its append (what a raised
 * exception's handler did on the holder before the deferral; a hook, ariel_direct_test_reenter,
 * stands for it, as SIGUSR1 into a title handler needs kernel_exception.c and a title thread): the
 * handler's lines and the interrupted one all whole, once, in order, the kept count bounded.
 * Control (make check): test_kmem_m12 formats in place and adds the count after, as before */
static size_t g_r_kept;
static void r_inner(void) { ariel_direct_test_locked(3, 9, NULL); }
static void r_near(void)
{
	ariel_direct_test_reenter(r_inner);
	ariel_direct_test_locked(1, 11, NULL);
	g_r_kept = ariel_direct_test_kept();
}

/* 13r's bound: the kept count just below the end (a line's length from it), then a handler line
 * that fits with no flush; the interrupted line, formatted for the old count, then passes 2048 with
 * the old in-place logic (m12) and must go out after a flush with the new one. The lines of tags
 * 13, 14 and 15 have one length. */
static size_t g_r_bound;
static void r_one(void) { ariel_direct_test_locked(1, 14, NULL); }
static void r_fill(void)
{
	size_t l0 = ariel_direct_test_kept();
	ariel_direct_test_locked(1, 13, NULL);
	size_t len = ariel_direct_test_kept() - l0;
	while (len && ariel_direct_test_kept() + len <= 2048 - len)
		ariel_direct_test_locked(1, 13, NULL);
	ariel_direct_test_reenter(r_one);
	ariel_direct_test_locked(1, 15, NULL);
	g_r_bound = ariel_direct_test_kept();
	ariel_direct_test_clamp();
}

static void case13r(void)
{
	cap_begin();
	ariel_direct_test_reenter(r_inner);
	ariel_direct_test_locked(1, 8, NULL);
	char *t = cap_end();
	if (!t)
		return;
	const char *pad = "(padding to about a hundred bytes)";
	expect("13r: the handler's 3 lines whole", lines_with(t, "[memory] test 9: line ", pad), 3);
	expect("13r: the interrupted line whole", lines_with(t, "[memory] test 8: line 1 of 1,", pad), 1);
	expect("13r: nothing else written (4 lines)", lines_with(t, "", NULL), 4);
	long a = line_at(t, "[memory] test 9: line 3 of 3,"), b = line_at(t, "[memory] test 8:");
	expect("13r: the handler's lines first (appended first), then the interrupted one", a >= 0 && b > a, 1);
	free(t);
	/* near the buffer's end: 15 kept lines, then the re-entry's 3 do not fit */
	cap_begin();
	ariel_direct_test_locked(15, 10, r_near);
	t = cap_end();
	if (!t)
		return;
	expect("13r: near the end, the kept count never past the buffer", g_r_kept <= 2048, 1);
	expect("13r: near the end, the 15 first lines whole", lines_with(t, "[memory] test 10: line ", pad), 15);
	expect("13r: the handler's 3", lines_with(t, "[memory] test 9: line ", pad), 3);
	expect("13r: the interrupted one", lines_with(t, "[memory] test 11: line 1 of 1,", pad), 1);
	expect("13r: nothing else (19 lines)", lines_with(t, "", NULL), 19);
	a = line_at(t, "[memory] test 10: line 15 of 15,"), b = line_at(t, "[memory] test 9: line 1 of 3,");
	long c = line_at(t, "[memory] test 11:");
	expect("13r: in order: the 15, the handler's, the interrupted one", a >= 0 && b > a && c > b, 1);
	free(t);
	/* a handler line that fits with no flush, the interrupted line formatted for the count before */
	cap_begin();
	ariel_direct_test_locked(0, 0, r_fill);
	t = cap_end();
	if (!t)
		return;
	expect("13r: bound: the kept count never past the buffer (the old logic: 2048 + a line)", g_r_bound <= 2048, 1);
	expect("13r: bound: the handler's line whole", lines_with(t, "[memory] test 14: line 1 of 1,", pad), 1);
	expect("13r: bound: the interrupted line whole", lines_with(t, "[memory] test 15: line 1 of 1,", pad), 1);
	a = line_at(t, "[memory] test 14:"), b = line_at(t, "[memory] test 15:");
	expect("13r: bound: the handler's line first", a >= 0 && b > a, 1);
	free(t);
}

/* 13d. a raised exception (SIGUSR1) on the thread holding g_mem is deferred (mem_lock's
 * ariel_defer_begin): a stand-in for kernel_exception.c's on_raise (pending inside a deferral, else
 * delivered) raised inside a locked section with a line kept is delivered once, after the unlock,
 * with g_mem not held and nothing kept. Controls (make check): test_kmem_m15 (no deferral) and m16
 * (the deferral ended before the unlock) each fail */
static volatile int g_d_count, g_d_in_fn = -1, g_d_clean = -1;
static void d_on_raise(int sig)
{
	(void)sig;
	struct ariel_thread *at = ariel_thread();
	if (__atomic_load_n(&at->defer, __ATOMIC_RELAXED)) {
		__atomic_store_n(&at->pending, 1, __ATOMIC_RELAXED);
		return;
	}
	g_d_count++;
	g_d_clean = !ariel_direct_test_held() && !ariel_direct_test_kept();
}
static void d_fn(void)
{
	raise(SIGUSR1);
	g_d_in_fn = g_d_count;
}

static void case13d(void)
{
	struct sigaction sa = { 0 };
	sa.sa_handler = d_on_raise;
	sigaction(SIGUSR1, &sa, NULL);
	cap_begin();
	ariel_direct_test_locked(1, 12, d_fn);
	int after = g_d_count;
	char *t = cap_end();
	expect("13d: not delivered inside the locked section", g_d_in_fn, 0);
	expect("13d: delivered once, after it", after, 1);
	expect("13d: with g_mem not held and nothing kept", g_d_clean, 1);
	expect("13d: control: the kept line written", t ? lines_with(t, "[memory] test 12:", NULL) : 0, 1);
	expect("13d: the deferral depth back to 0", ariel_thread()->defer, 0);
	free(t);
}

static void case13s(void)
{
	static char out[8192];
	g_s_flush = true;
	expect("13s: a fault holding the lock: the handler's exit", grandchild(s_body_fault, out, sizeof out), 8);
	long l = line_at(out, "[memory] test 5:"), f = line_at(out, "[fault] test SIGBUS");
	expect("13s: the kept line written before the fault's line", l >= 0 && f > l, 1);
	g_s_flush = false;
	expect("13s: control, the handler without the flush: the exit", grandchild(s_body_fault, out, sizeof out), 8);
	expect("13s: control: the kept line lost", line_at(out, "[memory] test 5:") < 0, 1);
	expect("13s: a stop from another file holding the lock: the stop's exit",
	       grandchild(s_body_stop, out, sizeof out), 7);
	l = line_at(out, "[memory] test 6:"), f = line_at(out, "[stop] 13s:");
	expect("13s: the kept line written before the stop's line", l >= 0 && f > l, 1);
	expect("13s: another thread's flush: a normal end", grandchild(s_body_thread, out, sizeof out), 0);
	l = line_at(out, "[memory] test 7:"), f = line_at(out, "[test] the other thread's call returned");
	expect("13s: it wrote nothing: the line comes at the unlock, after it", f >= 0 && l > f, 1);
	expect("13s: once", lines_with(out, "[memory] test 7:", NULL), 1);
}

enum { LOG_OPS = 300 };

/* one of each routine call LOG_OPS times: allocate, map, munmap, release, reserve, munmap */
static unsigned log_ops(unsigned ops)
{
	unsigned ok = 0;
	for (unsigned i = 0; i < ops; i++) {
		int64_t o = -1;
		void *v = NULL, *r = NULL;
		ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 &&
		      sceKernelMapDirectMemory(&v, 0x4000, 0x33, 0, o, 0) == 0 && sceKernelMunmap(v, 0x4000) == 0 &&
		      sceKernelReleaseDirectMemory(o, 0x4000) == 0 && sceKernelReserveVirtualRange(&r, 0x4000, 0, 0) == 0 &&
		      sceKernelMunmap(r, 0x4000) == 0;
	}
	return ok;
}

/* 13a. the default rule: the first 256 routine lines of each kind, then counted; the aggregate a
 * second and at the end; an error after the cap still printed */
static void case13a(void)
{
	heaps(1024, 1024);
	cap_begin();
	unsigned ok = log_ops(LOG_OPS);
	void *v = NULL;
	int unalloc = sceKernelMapDirectMemory(&v, 0x4000, 0x33, 0, 1024 * (int64_t)MiB, 0);
	struct timespec d = { 1, 50000000 };
	while (nanosleep(&d, &d))
		;
	int64_t o = -1;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	printf("[test] the run's end\n");
	ariel_direct_report();
	char *t = cap_end();
	if (!t)
		return;
	const char *end = strstr(t, "[test] the run's end\n");
	expect("13a: control: every call succeeded (301 rounds, more than the cap)", ok, LOG_OPS + 1);
	expect("13a: control: the map of an unallocated offset is ENOMEM", (unsigned)unalloc, SCE_ENOMEM);
	expect("13a: allocate lines printed: the first 256", lines_with(t, "[memory] direct [", "type 12: in the pool"), 256);
	expect("13a: map lines printed: 256", lines_with(t, "[memory] mapped direct [", NULL), 256);
	expect("13a: release lines printed: 256", lines_with(t, "[memory] released direct [", NULL), 256);
	expect("13a: reserve lines printed: 256", lines_with(t, "[memory] reserved ", NULL), 256);
	expect("13a: munmap lines printed: 256 (of 600)", lines_with(t, "[memory] munmap ", NULL), 256);
	expect("13a: the cap said once for allocate", lines_with(t, "[memory] 256 allocate lines printed", NULL), 1);
	expect("13a: and for munmap", lines_with(t, "[memory] 256 munmap lines printed", NULL), 1);
	expect("13a: the 257th and later counted: the aggregates sum 301 allocations", (long long)aggregate_allocs(t),
	       LOG_OPS + 1);
	expect("13a: the error line after the cap printed", lines_with(t, "[memory] map of direct [", "is not allocated"), 1);
	size_t head = end ? (size_t)(end - t) : 0;
	char *before = strndup(t, head);
	expect("13a: control of the period match: a log of routine and run-end lines has none",
	       period_lines("[memory] direct [0x0, 0x4000) type 12: in the pool\n[memory] 256 allocate lines printed, "
			    "the rest only counted: one line\n[memory] 0.0 s, at the run's end: 1 allocate\n"), 0);
	expect("13a: ... and a \"2 s: \" line is one", period_lines("[memory] 2 s: 1 allocate (0.0 MiB)\n"), 1);
	expect("13a: an aggregate line of a second (\"[memory] <digits> s: \"), before the run's end",
	       before && period_lines(before) >= 1, 1);
	free(before);
	expect("13a: the aggregate at the run's end", end ? lines_with(end, "[memory] ", "s, at the run's end: ") : 0, 1);
	expect("13a: it shows the tables empty", end ? lines_with(end, "[memory] ", "live 0 blocks / 0 mappings / 0 reservations") : 0, 1);
	expect("13a: the phase table: five calls", end ? lines_with(end, "[run]   sceKernel", " call(s): ") : 0, 5);
	/* the summary's lines, for the log */
	for (const char *l = end; l && (l = strstr(l, "\n[")); l++) {
		const char *e = strchr(l + 1, '\n');
		if (!strncmp(l + 1, "[run]", 5) || !strncmp(l + 1, "[memory]", 8))
			printf("[info] 13a: %.*s\n", (int)(e ? e - l - 1 : (long)strlen(l + 1)), l + 1);
	}
	free(t);
}

/* 13b. ARIEL_MEMORY_LOG=all: every routine line (the control of 13a's cap: the same calls) */
static void case13b(void)
{
	heaps(1024, 1024);
	setenv("ARIEL_MEMORY_LOG", "all", 1);
	cap_begin();
	unsigned ok = log_ops(LOG_OPS);
	char *t = cap_end();
	if (!t)
		return;
	expect("13b: every call succeeded", ok, LOG_OPS);
	expect("13b: every allocate line printed", lines_with(t, "[memory] direct [", "type 12: in the pool"), LOG_OPS);
	expect("13b: every map line", lines_with(t, "[memory] mapped direct [", NULL), LOG_OPS);
	expect("13b: every munmap line", lines_with(t, "[memory] munmap ", NULL), 2 * LOG_OPS);
	expect("13b: no cap said", lines_with(t, "[memory] 256 ", NULL), 0);
	free(t);
}

/* 13w. the aggregate line's lock figures: a thread named kmem-waiter allocates while this one holds
 * g_mem for 200 ms (the test hook); the 1 s line names it with its wait (150 ms or more: the waiter
 * may reach the lock up to 50 ms late), the longest wait and the window's t=; the window after it
 * starts empty (the run's end line, one call of this thread's, does not name the waiter). Control
 * (make check): test_kmem_m23, the wait not charged, fails */
static int g_w_go, g_w_ok;
static void *w_waiter(void *arg)
{
	(void)arg;
	pthread_setname_np(pthread_self(), "kmem-waiter");
	while (!__atomic_load_n(&g_w_go, __ATOMIC_ACQUIRE))
		usleep(100);
	int64_t o = -1;
	g_w_ok = sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	return NULL;
}
/* the submission's address check (ariel_gpu_range) on another thread during the same hold: of a
 * mapped range (g_w_va), timed here, then of an address Ariel never mapped (not direct memory:
 * asked again under g_mem, so it waits for the hold and answers 0) */
static int g_w_gpu = -1, g_w_gpu0 = -1;
static uint64_t g_w_va;
static double g_w_gpu_ms = -1;
static double w_now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static void *w_gpu(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&g_w_go, __ATOMIC_ACQUIRE))
		usleep(100);
	usleep(20000);          /* well inside the 200 ms hold */
	double t = w_now_ms();
	g_w_gpu = ariel_gpu_range(g_w_va, 0x4000);
	g_w_gpu_ms = w_now_ms() - t;
	g_w_gpu0 = ariel_gpu_range(0x10000, 0x1000);
	return NULL;
}
static void w_hold(void)
{
	__atomic_store_n(&g_w_go, 1, __ATOMIC_RELEASE);
	struct timespec d = { 0, 200000000 };
	while (nanosleep(&d, &d))
		;
}
/* the number after `key` in the line holding `in` (the first line with both), or -1 */
static double w_field(const char *text, const char *in, const char *key)
{
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		size_t n = e ? (size_t)(e - l) : strlen(l);
		char line[1024];
		snprintf(line, sizeof line, "%.*s", (int)n, l);
		const char *k;
		double v;
		if (strstr(line, in) && (k = strstr(line, key)) && sscanf(k + strlen(key), "%lf", &v) == 1)
			return v;
		l = e ? e + 1 : NULL;
	}
	return -1;
}
static void case13w(void)
{
	heaps(1024, 1024);
	cap_begin();
	int64_t o = -1;
	unsigned ok = sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	int64_t om = -1;
	void *vm = NULL;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &om) == 0 && sceKernelMapDirectMemory(&vm, 0x4000, 0x33, 0, om, 0) == 0;
	g_w_va = (uint64_t)(uintptr_t)vm;
	pthread_t th, tg;
	ok += pthread_create(&th, NULL, w_waiter, NULL) == 0;
	ok += pthread_create(&tg, NULL, w_gpu, NULL) == 0;
	ariel_direct_test_locked(0, 16, w_hold);
	pthread_join(th, NULL);
	pthread_join(tg, NULL);
	ok += sceKernelReleaseDirectMemory(om, 0x4000) == 0;
	struct timespec d = { 1, 50000000 };
	while (nanosleep(&d, &d))
		;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	printf("[test] the run's end\n");
	ariel_direct_report();
	char *t = cap_end();
	if (!t)
		return;
	const char *end = strstr(t, "[test] the run's end\n");
	char *before = strndup(t, end ? (size_t)(end - t) : 0);
	expect("13w: control: every call succeeded, the waiter's too", ok + (unsigned)g_w_ok, 8);
	double wait = w_field(before, "[memory] 1 s: ", "; lock wait "), longest = w_field(before, "[memory] 1 s: ", " the longest ");
	double waiter = w_field(before, "[memory] 1 s: ", "kmem-waiter "), at = w_field(before, "[memory] 1 s: ", "; t=");
	double held = w_field(before, "[memory] 1 s: ", "; held ");
	printf("[info] 13w: the 1 s line: lock wait %.1f ms, the longest %.2f, kmem-waiter %.1f, t=%.1f s, held %.2f ms\n",
	       wait, longest, waiter, at, held);
	expect("13w: the 1 s line's lock wait covers the 200 ms hold (150 ms or more)", wait >= 150, 1);
	/* the total is printed to 0.1 ms, the longest to 0.01: the total may read up to 0.05 lower */
	expect("13w: the longest wait is the waiter's, 150 ms or more, not above the total", longest >= 150 && longest <= wait + 0.05, 1);
	expect("13w: the waiter named with its wait, 150 ms or more", waiter >= 150, 1);
	expect("13w: t= since the process start, between 1 and 60 s", at >= 1 && at < 60, 1);
	expect("13w: the held time is given", held >= 0, 1);
	double gw = w_field(before, "[memory] 1 s: ", "; GPU range checks waited ");
	printf("[info] 13w: the GPU range check of direct memory during the hold: %.2f ms (answers %d, %d); the 1 s line's wait %.1f ms\n",
	       g_w_gpu_ms, g_w_gpu, g_w_gpu0, gw);
	expect("13w: the GPU range check of direct memory during the memory lock's hold answers at once (under 50 ms)",
	       g_w_gpu_ms >= 0 && g_w_gpu_ms < 50, 1);
	expect("13w: the answers: the mapped range direct memory (1), the never-mapped address, asked again, not visible (0)",
	       g_w_gpu == 1 && g_w_gpu0 == 0, 1);
	expect("13w: the 1 s line has the GPU range checks' figure", gw >= 0, 1);
	expect("13w: the window after the 1 s line starts empty: the run's end line does not name the waiter",
	       end && w_field(end, "s, at the run's end: ", "; lock wait ") >= 0 && w_field(end, "s, at the run's end: ", "kmem-waiter ") < 0, 1);
	free(before);
	free(t);
}

/* 13t. the GPU range checks' wait in the aggregate line: a thread's ariel_gpu_range waits while
 * this one holds g_tbl for 200 ms (the test hook); the next 1 s line shows the wait (150 ms or
 * more) and the longest check. Control (make check): test_kmem_m24, the wait not charged, fails */
void ariel_direct_test_tbl_locked(void (*fn)(void));       /* KMEM_TEST_HOOKS */
static int g_t_go, g_t_gpu = -1;
static void *t_gpu(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&g_t_go, __ATOMIC_ACQUIRE))
		usleep(100);
	g_t_gpu = ariel_gpu_range(0x10000, 0x1000);
	return NULL;
}
static void t_hold(void)
{
	__atomic_store_n(&g_t_go, 1, __ATOMIC_RELEASE);
	struct timespec d = { 0, 200000000 };
	while (nanosleep(&d, &d))
		;
}
static void case13t(void)
{
	heaps(1024, 1024);
	cap_begin();
	int64_t o = -1;
	unsigned ok = sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	struct timespec d = { 1, 50000000 };
	while (nanosleep(&d, &d))       /* a 1 s line before the hold: its window closes with the next call */
		;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	pthread_t tg;
	ok += pthread_create(&tg, NULL, t_gpu, NULL) == 0;
	ariel_direct_test_tbl_locked(t_hold);
	pthread_join(tg, NULL);
	d = (struct timespec){ 1, 50000000 };
	while (nanosleep(&d, &d))
		;
	ok += sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o) == 0 && sceKernelReleaseDirectMemory(o, 0x4000) == 0;
	printf("[test] the run's end\n");
	ariel_direct_report();
	char *t = cap_end();
	if (!t)
		return;
	/* the last 1 s line before the end: the window that holds the wait */
	const char *end = strstr(t, "[test] the run's end\n"), *last = NULL;
	for (const char *l = t; (l = strstr(l, "[memory] 1 s: ")) && (!end || l < end); l++)
		last = l;
	double gw = last ? w_field(last, "[memory] 1 s: ", "; GPU range checks waited ") : -1;
	double gl = last ? w_field(last, "[memory] 1 s: ", "the longest check ") : -1;
	double gn = -1;
	const char *over = last ? strstr(last, "; GPU range checks waited ") : NULL;
	if (over && (over = strstr(over, " ms over ")))
		gn = strtod(over + 9, NULL);
	printf("[info] 13t: the GPU range checks' wait %.1f ms over %.0f call(s), the longest %.2f (answer %d)\n", gw, gn,
	       gl, g_t_gpu);
	expect("13t: control: every call succeeded, the check answered 0 for a never-mapped address", ok + (g_t_gpu == 0), 5);
	expect("13t: the 1 s line's GPU range checks' wait covers the 200 ms hold of g_tbl (150 ms or more)", gw >= 150, 1);
	expect("13t: the longest check 150 ms or more, not above the total", gl >= 150 && gl <= gw + 0.05, 1);
	expect("13t: one check counted", gn == 1, 1);
	free(t);
}

/* 13x. the writers' side of g_tbl: a thread checks one stable mapping with ariel_gpu_range as fast
 * as it can while this one maps and releases 64 others around it (the tree's inserts, removals and
 * rotations). Every answer is 1 and none is asked again under g_mem: the lookup under g_tbl never
 * saw the tree mid-change. Control (make check): test_kmem_m26, the writers without g_tbl, fails */
uint64_t ariel_direct_test_gpu_slow(void);                  /* KMEM_TEST_HOOKS */
static uint64_t g_x_va;
static int g_x_stop;
static uint64_t g_x_checks, g_x_wrong;
static void *x_reader(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&g_x_stop, __ATOMIC_ACQUIRE)) {
		if (ariel_gpu_range(g_x_va, 0x10000) != 1)
			g_x_wrong++;
		g_x_checks++;
	}
	return NULL;
}
static void case13x(void)
{
	heaps(1024, 1024);
	int64_t so = -1;
	void *sv = NULL;
	unsigned ok = sceKernelAllocateMainDirectMemory(0x10000, 0, 12, &so) == 0 &&
		      sceKernelMapDirectMemory(&sv, 0x10000, 0x33, 0, so, 0) == 0;
	g_x_va = (uint64_t)(uintptr_t)sv;
	int64_t o[64];
	unsigned live = 0, rounds = 0, bad_calls = 0;
	for (unsigned i = 0; i < 64; i++)
		o[i] = -1;
	uint64_t slow0 = ariel_direct_test_gpu_slow();
	pthread_t th;
	ok += pthread_create(&th, NULL, x_reader, NULL) == 0;
	struct timespec t0, t;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	do {
		for (unsigned i = 0; i < 64; i++, rounds++) {
			if (o[i] >= 0) {
				bad_calls += sceKernelReleaseDirectMemory(o[i], 0x4000) != 0;
				o[i] = -1;
				live--;
			}
			if ((rounds * 7 + i) % 3) {
				void *v = NULL;
				if (sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &o[i]) || sceKernelMapDirectMemory(&v, 0x4000, 0x33, 0, o[i], 0))
					bad_calls++;
				else
					live++;
			}
		}
		clock_gettime(CLOCK_MONOTONIC, &t);
	} while ((t.tv_sec - t0.tv_sec) * 1000000000l + (t.tv_nsec - t0.tv_nsec) < 1500000000l);
	__atomic_store_n(&g_x_stop, 1, __ATOMIC_RELEASE);
	pthread_join(th, NULL);
	uint64_t slow = ariel_direct_test_gpu_slow() - slow0;
	printf("[info] 13x: %u map/release rounds, %" PRIu64 " checks, %" PRIu64 " wrong, %" PRIu64 " asked again, %u live at the end\n",
	       rounds, g_x_checks, g_x_wrong, slow, live);
	expect("13x: control: the stable mapping made, the reader started, every map and release succeeded", ok + (bad_calls == 0), 3);
	expect("13x: control: many rounds and checks ran together (1,000 or more each)", rounds >= 1000 && g_x_checks >= 1000, 1);
	expect("13x: every check of the stable mapping answered 1", g_x_wrong, 0);
	expect("13x: no check had to be asked again under g_mem", slow, 0);
}

/* 13o. release_direct's overlay loop tests the range first (each overlay scanned the blocks before):
 * an overlay inside the released range with an allocation left stays, freed with its last one; one
 * outside it stays. Control (make check): test_kmem_m10 inverts the range test */
static void case13o(void)
{
	heaps(1024, 1024);
	int64_t o1 = -1, o2 = -1, o3 = -1;
	expect("13o: allocate 32 KiB", sceKernelAllocateMainDirectMemory(0x8000, 0, 12, &o1), 0);
	expect("13o: and 32 KiB after it", sceKernelAllocateMainDirectMemory(0x8000, 0, 12, &o2), 0);
	expect("13o: and 64 KiB", sceKernelAllocateMainDirectMemory(0x10000, 0, 12, &o3), 0);
	expect("13o: placed back to back from 0", (long long)(o1 | (o2 ^ 0x8000) | (o3 ^ 0x10000)), 0);
	void *a = NULL, *b = NULL;
	expect("13o: a view of the two 32 KiB", sceKernelMapDirectMemory(&a, 0x10000, 0x33, 0, o1, 0), 0);
	expect("13o: a view of the 64 KiB", sceKernelMapDirectMemory(&b, 0x10000, 0x33, 0, o3, 0), 0);
	if (!a || !b)
		return;
	unsigned n0 = g_nbos;
	expect("13o: the first moved to VRAM (overlay A)", ariel_direct_to_vram((uint64_t)(uintptr_t)a, 0x10000), 1);
	expect("13o: the second (overlay B)", ariel_direct_to_vram((uint64_t)(uintptr_t)b, 0x10000), 1);
	expect("13o: two BOs made", g_nbos - n0, 2);
	unsigned kb = g_nbos - 1, f0 = g_frees;
	expect("13o: release the first 32 KiB", sceKernelReleaseDirectMemory(o1, 0x8000), 0);
	expect("13o: overlay A kept (an allocation left in it)", g_frees - f0, 0);
	expect("13o: release the second 32 KiB", sceKernelReleaseDirectMemory(o2, 0x8000), 0);
	expect("13o: overlay A freed with its last allocation", g_frees - f0, 1);
	amdgpu_bo_handle bo = NULL;
	uint64_t off = 1;
	expect("13o: overlay B outside the range kept", ariel_direct_bo_at((uint64_t)(uintptr_t)b, 0x10000, &bo, &off), 0);
	expect("13o: B's view still on its VRAM BO", bo ? bo_index(bo) : -1, kb);
	expect("13o: release the 64 KiB", sceKernelReleaseDirectMemory(o3, 0x10000), 0);
	expect("13o: overlay B freed then", g_frees - f0, 2);
}

/* 14. the allocations' tree (kd_blocks.h, S3 of the churn work): the block side through the real
 * calls, in a child with its own pool (GTT 1,024 MiB + VRAM 1,024: direct size 2 GiB). 14a a
 * non-zero alignment, 48 KiB (not a power of two: by division) and 64 KiB, 2 MiB; 14b an unaligned
 * search start; 14c sceKernelDirectMemoryQuery with and without FIND_NEXT; 14d
 * sceKernelAvailableDirectMemorySize (the first of the longest runs, aligned, a window, an unaligned
 * start, a full window ENOMEM, a non-power alignment EINVAL); 14o the overflow guard (len
 * 0xFFFFFFFFFFFFC000 wrapped cand + len; an alignment of 0xFFFFFFFFFFFFC000 wrapped align_up to 0):
 * EAGAIN, and the guard refuses nothing that fits. Control (make check): test_kmem_m17, the guard
 * removed (KDB_MUTATION 5), fails 14o. */
#define SCE_EAGAIN_14 0x80020023
#define SCE_EACCES_14 0x8002000d
static void case14(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	const int64_t big = INT64_MAX;
	/* 14a */
	expect("14a: 16 KiB at 0", (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0, 1, &o), 0);
	expect("14a: at 0", o, 0);
	expect("14a: 16 KiB aligned to 48 KiB", (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0xC000, 2, &o), 0);
	expect("14a: at 48 KiB (0 is taken; by division, a mask gives 64 KiB)", o, 0xC000);
	expect("14a: 16 KiB aligned to 64 KiB", (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0x10000, 3, &o), 0);
	expect("14a: at 64 KiB", o, 0x10000);
	expect("14a: 16 KiB aligned to 2 MiB", (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0x200000, 4, &o), 0);
	expect("14a: at 2 MiB", o, 0x200000);
	/* 14b */
	expect("14b: 16 KiB from 0x10001, no alignment", (unsigned)sceKernelAllocateDirectMemory(0x10001, big, 0x4000, 0, 5, &o), 0);
	expect("14b: at 0x14000 (the start rounded up to the page, past the block at 64 KiB)", o, 0x14000);
	expect("14b: 16 KiB from 0x10001 aligned to 48 KiB",
	       (unsigned)sceKernelAllocateDirectMemory(0x10001, big, 0x4000, 0xC000, 6, &o), 0);
	expect("14b: at 0x18000 (the first multiple of 48 KiB at or above the start)", o, 0x18000);
	expect("14b: an alignment that is not a multiple of 16 KiB",
	       (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0x2000, 6, &o), SCE_EINVAL);
	/* the blocks now: [0, 4000) type 1, [C000, 10000) 2, [10000, 14000) 3, [14000, 18000) 5,
	 * [18000, 1C000) 6, [200000, 204000) 4 */
	/* 14c */
	struct dq q = { -1, -1, -1 };
	expect("14c: query 0x2000 (inside the first block)", (unsigned)sceKernelDirectMemoryQuery(0x2000, 0, &q, sizeof q), 0);
	expect("14c: its start", q.start, 0);
	expect("14c: its end", q.end, 0x4000);
	expect("14c: its type", q.memory_type, 1);
	expect("14c: query 0x4000 (free), no flag", (unsigned)sceKernelDirectMemoryQuery(0x4000, 0, &q, sizeof q), SCE_EACCES_14);
	expect("14c: query 0x4000 with FIND_NEXT", (unsigned)sceKernelDirectMemoryQuery(0x4000, 1, &q, sizeof q), 0);
	expect("14c: FIND_NEXT: the next block's start", q.start, 0xC000);
	expect("14c: FIND_NEXT: its end", q.end, 0x10000);
	expect("14c: FIND_NEXT: its type", q.memory_type, 2);
	expect("14c: query 0x10000 with FIND_NEXT (a block holds it: that one)",
	       (unsigned)sceKernelDirectMemoryQuery(0x10000, 1, &q, sizeof q), 0);
	expect("14c: the holding block's start", q.start, 0x10000);
	expect("14c: query 0x1C000 with FIND_NEXT", (unsigned)sceKernelDirectMemoryQuery(0x1C000, 1, &q, sizeof q), 0);
	expect("14c: the block at 2 MiB", q.start, 0x200000);
	expect("14c: past the last block with FIND_NEXT", (unsigned)sceKernelDirectMemoryQuery(0x204000, 1, &q, sizeof q), SCE_EACCES_14);
	expect("14c: a negative offset", (unsigned)sceKernelDirectMemoryQuery(-0x4000, 1, &q, sizeof q), SCE_EINVAL);
	/* 14d */
	int64_t s = -1;
	size_t n = 0;
	uint64_t size = sceKernelGetDirectMemorySize();
	expect("14d: the direct size here 2 GiB", (long long)(size >> 20), 2048);
	expect("14d: available, the whole space", (unsigned)sceKernelAvailableDirectMemorySize(0, big, 0, &s, &n), 0);
	expect("14d: the tail run's start", s, 0x204000);
	expect("14d: its size", (long long)n, (long long)(size - 0x204000));
	expect("14d: aligned to 2 MiB", (unsigned)sceKernelAvailableDirectMemorySize(0, big, 0x200000, &s, &n), 0);
	expect("14d: aligned: its start", s, 0x400000);
	expect("14d: aligned: its size", (long long)n, (long long)(size - 0x400000));
	expect("14d: the window [0, 2 MiB)", (unsigned)sceKernelAvailableDirectMemorySize(0, 0x200000, 0, &s, &n), 0);
	expect("14d: the window's longest run starts at 0x1C000", s, 0x1C000);
	expect("14d: and runs to 2 MiB", (long long)n, 0x200000 - 0x1C000);
	expect("14d: the window [0, 64 KiB)", (unsigned)sceKernelAvailableDirectMemorySize(0, 0x10000, 0, &s, &n), 0);
	expect("14d: [0x4000, 0xC000)", s, 0x4000);
	expect("14d: 32 KiB", (long long)n, 0x8000);
	expect("14d: an unaligned start 0x5000 in that window", (unsigned)sceKernelAvailableDirectMemorySize(0x5000, 0x10000, 0, &s, &n), 0);
	expect("14d: rounded up to 0x8000", s, 0x8000);
	expect("14d: 16 KiB left", (long long)n, 0x4000);
	expect("14d: a window wholly allocated", (unsigned)sceKernelAvailableDirectMemorySize(0x10000, 0x18000, 0, &s, &n), SCE_ENOMEM);
	expect("14d: an alignment not a power of two", (unsigned)sceKernelAvailableDirectMemorySize(0, big, 0xC000, &s, &n), SCE_EINVAL);
	/* 14o: last (the control's bogus blocks would change what follows) */
	o = -1;
	expect("14o: len 0xFFFFFFFFFFFFC000 from 16 KiB: EAGAIN (cand + len wrapped)",
	       (unsigned)sceKernelAllocateDirectMemory(0x4000, big, 0xFFFFFFFFFFFFC000ull, 0, 7, &o), SCE_EAGAIN_14);
	expect("14o: nothing written (len)", o, -1);
	expect("14o: alignment 0xFFFFFFFFFFFFC000 with offset 0 taken: EAGAIN (align_up wrapped to 0)",
	       (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0xFFFFFFFFFFFFC000ull, 7, &o), SCE_EAGAIN_14);
	expect("14o: nothing written (alignment)", o, -1);
	expect("14o: a start whose alignment wraps: EAGAIN",
	       (unsigned)sceKernelAllocateDirectMemory(0x4000, big, 0x4000, 0xFFFFFFFFFFFFC000ull, 7, &o), SCE_EAGAIN_14);
	expect("14o: nothing written (start)", o, -1);
	expect("14o: len above the direct size: EAGAIN",
	       (unsigned)sceKernelAllocateDirectMemory(0, big, size + 0x4000, 0, 7, &o), SCE_EAGAIN_14);
	expect("14o: release the block at 0", (unsigned)sceKernelReleaseDirectMemory(0, 0x4000), 0);
	expect("14o: the same huge alignment from 0 with 0 free: the guard refuses nothing that fits",
	       (unsigned)sceKernelAllocateDirectMemory(0, big, 0x4000, 0xFFFFFFFFFFFFC000ull, 7, &o), 0);
	expect("14o: at 0", o, 0);
	expect("14o: 16 KiB in the window [0x8000, 0xC000): len equal to the room left",
	       (unsigned)sceKernelAllocateDirectMemory(0x8000, 0xC000, 0x4000, 0, 7, &o), 0);
	expect("14o: at 0x8000", o, 0x8000);
}

/* 15. a fixed map inside a reservation over a mapping, and the names' lifetime (the header's 15) */
#define VQ_FLEX15   0x11        /* is_flexible | is_committed */
#define VQ_DIRECT15 0x12        /* is_direct | is_committed */
static int vq15(uint64_t va, struct vq *q)
{
	memset(q, 0xee, sizeof *q);
	return sceKernelVirtualQuery((void *)(uintptr_t)va, 0, q, sizeof *q);
}
/* the same with flag bit 0 (find the next mapping above when none holds va) */
static int vq15n(uint64_t va, struct vq *q)
{
	memset(q, 0xee, sizeof *q);
	return sceKernelVirtualQuery((void *)(uintptr_t)va, 1, q, sizeof *q);
}

/* a part of case 15 in a grandchild (a stop ends it with 7): its bad checks as the exit status */
static int sub15(void (*fn)(void))
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		int bad0 = g_bad;
		fn();
		fflush(stdout);
		_exit(g_bad - bad0 > 100 ? 100 : g_bad - bad0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 255;
}

/* 15c: fixed CPU-only flexible maps inside a reservation over half of one and inside another */
static void cut15(void)
{
	struct vq q;
	size_t av0 = 0, av = 0;
	sceKernelAvailableFlexibleMemorySize(&av0);
	void *r = NULL;
	expect("15c: reserve 128 KiB", sceKernelReserveVirtualRange(&r, 0x20000, 0, 0), 0);
	uint64_t R = (uint64_t)(uintptr_t)r;
	void *a = r;
	expect("15c: flexible A, 64 KiB at the start", sceKernelMapNamedFlexibleMemory(&a, 0x10000, 0x3, 0x10, "A"), 0);
	memset(a, 0x11, 0x10000);
	expect("15c: control: A one mapping", vq15(R, &q) == 0 && q.start == R && q.end == R + 0x10000, 1);
	void *b = (void *)(uintptr_t)(R + 0x8000);
	expect("15c: flexible B over A's upper half and past it", sceKernelMapFlexibleMemory(&b, 0x10000, 0x3, 0x10), 0);
	expect("15c: A's lower half stays, named", vq15(R, &q) == 0 && q.bits == VQ_FLEX15 && q.start == R &&
	       q.end == R + 0x8000 && !strncmp(q.name, "A", sizeof q.name), 1);
	expect("15c: its bytes stay", all_bytes(R, 0x8000, 0x11), 1);
	expect("15c: B whole, no name", vq15(R + 0x8000, &q) == 0 && q.bits == VQ_FLEX15 && q.start == R + 0x8000 &&
	       q.end == R + 0x18000 && !q.name[0], 1);
	expect("15c: B zeroed", all_bytes(R + 0x8000, 0x10000, 0), 1);
	sceKernelAvailableFlexibleMemorySize(&av);
	expect("15c: the budget: A's upper half back, B charged", (long long)(av0 - av), 0x18000);
	memset(b, 0x22, 0x10000);
	void *c = (void *)(uintptr_t)(R + 0xC000);
	expect("15c: flexible C, a hole inside B", sceKernelMapFlexibleMemory(&c, 0x4000, 0x3, 0x10), 0);
	expect("15c: B's part below", vq15(R + 0x8000, &q) == 0 && q.start == R + 0x8000 && q.end == R + 0xC000, 1);
	expect("15c: C", vq15(R + 0xC000, &q) == 0 && q.start == R + 0xC000 && q.end == R + 0x10000, 1);
	expect("15c: B's part above", vq15(R + 0x10000, &q) == 0 && q.start == R + 0x10000 && q.end == R + 0x18000, 1);
	expect("15c: B's bytes below and above stay, C zeroed", all_bytes(R + 0x8000, 0x4000, 0x22) &&
	       all_bytes(R + 0xC000, 0x4000, 0) && all_bytes(R + 0x10000, 0x8000, 0x22), 1);
	sceKernelAvailableFlexibleMemorySize(&av);
	expect("15c: the budget unchanged by the hole", (long long)(av0 - av), 0x18000);
	expect("15c: unmap them all", sceKernelMunmap(r, 0x18000), 0);
	sceKernelAvailableFlexibleMemorySize(&av);
	expect("15c: the budget back", (long long)av, (long long)av0);
	expect("15c: the reservation holds the range", vq15(R, &q) == 0 && q.start == R && q.end == R + 0x20000 && !q.bits, 1);
}

/* 15g: a fixed flexible map over half of a GPU-visible (userptr) flexible one: stops by name */
static void cut15_gpu(void)
{
	void *r = NULL;
	sceKernelReserveVirtualRange(&r, 0x20000, 0, 0);
	void *a = r;
	if (sceKernelMapFlexibleMemory(&a, 0x10000, 0x33, 0x10))
		_exit(1);
	void *b = (char *)r + 0x8000;
	sceKernelMapFlexibleMemory(&b, 0x10000, 0x3, 0x10);
}

/* 15o: a fixed direct map OUTSIDE any reservation, over a range that holds a smaller one, replaces it
 * as MAP_FIXED does (the reviewer's p4): a later munmap across that old reservation's edge then works.
 * Without the map (the control) the same munmap crosses the kept reservation's edge and stops (7) */
static void outer15_body(bool map)
{
	void *r = NULL;
	if (sceKernelReserveVirtualRange(&r, 0x40000, 0, 0) || sceKernelMunmap(r, 0x40000))
		_exit(1);                       /* a free 256 KiB of the arena, no reservation left on it */
	void *small = (char *)r + 0x10000;      /* [64 KiB, 128 KiB): the munmap below ends at 96 KiB */
	if (sceKernelReserveVirtualRange(&small, 0x10000, 0x10, 0))
		_exit(2);
	if (map) {
		int64_t o = -1;
		if (sceKernelAllocateDirectMemory(0, INT64_MAX, 0x40000, 0, 3, &o))
			_exit(3);
		void *d = r;
		expect("15o: a fixed direct view over the 256 KiB around the small reservation",
		       sceKernelMapDirectMemory(&d, 0x40000, 0x33, 0x10, o, 0), 0);
	}
	expect("15o: munmap of the first 96 KiB (across the old reservation's edge)", sceKernelMunmap(r, 0x18000), 0);
}
static void outer15_map(void) { outer15_body(true); }
static void outer15_nomap(void) { outer15_body(false); }

static void case15(void)
{
	heaps(1024, 1024);
	struct vq q;
	amdgpu_bo_handle bo;
	uint64_t bo_off;
	/* 15a: a direct view inside a reservation, a second view of the same offsets elsewhere, then a
	 * fixed flexible map over the first without 0x80 */
	void *r = NULL;
	expect("15a: reserve 128 KiB", sceKernelReserveVirtualRange(&r, 0x20000, 0, 0), 0);
	uint64_t R = (uint64_t)(uintptr_t)r;
	int64_t o = -1;
	expect("15a: allocate 32 KiB, type 3", sceKernelAllocateDirectMemory(0, INT64_MAX, 0x8000, 0, 3, &o), 0);
	void *d = r, *d2 = NULL;
	expect("15a: map it fixed at the reservation's start", sceKernelMapDirectMemory(&d, 0x8000, 0x33, 0x10, o, 0), 0);
	expect("15a: a second view of the same offsets", sceKernelMapDirectMemory(&d2, 0x8000, 0x33, 0, o, 0), 0);
	uint64_t D2 = (uint64_t)(uintptr_t)d2;
	expect("15a: control: VirtualQuery before the map", vq15(R, &q), 0);
	expect("15a: control: the direct view seen as direct", q.bits, VQ_DIRECT15);
	expect("15a: control: the direct view on the GPU", gpu_mapped(R), 1);
	expect("15a: control: a direct record at the address", ariel_direct_bo_at(R, 0x8000, &bo, &bo_off), 0);
	void *f = r;
	expect("15a: a fixed flexible map over it, no 0x80", sceKernelMapNamedFlexibleMemory(&f, 0x8000, 0x3, 0x10, "flex-over"), 0);
	expect("15a: at the reservation's start", (long long)(uintptr_t)f, (long long)R);
	expect("15a: VirtualQuery", vq15(R, &q), 0);
	expect("15a: one flexible mapping (flexible, committed)", q.bits, VQ_FLEX15);
	expect("15a: its start", (long long)q.start, (long long)R);
	expect("15a: its end", (long long)q.end, (long long)R + 0x8000);
	expect("15a: its protection", q.protection, 3);
	expect("15a: no memory type", q.memory_type, 0);
	expect("15a: no direct offset", (long long)q.offset, 0);
	expect("15a: its name", strncmp(q.name, "flex-over", sizeof q.name), 0);
	expect("15a: VirtualQuery at its last page", vq15(R + 0x4000, &q), 0);
	expect("15a: the same flexible mapping there", q.bits == VQ_FLEX15 && q.start == R, 1);
	expect("15a: no GPU map left in the range (the flexible map is CPU only)", gpu_mapped(R) || gpu_mapped(R + 0x4000), 0);
	expect("15a: no direct record left at the address", ariel_direct_bo_at(R, 0x4000, &bo, &bo_off), -1);
	expect("15a: the flexible pages zeroed", host_prot(R) == 'r' && all_bytes(R, 0x8000, 0), 1);
	if (host_prot(R) == 'r')
		memset(f, 0x5a, 0x8000);
	/* the direct memory's views: only the second one is left, so its release takes that one only */
	expect("15a: control: the second view still mapped", host_mapped(D2), 1);
	expect("15a: release the direct memory", sceKernelReleaseDirectMemory(o, 0x8000), 0);
	expect("15a: the second view went with it", host_mapped(D2), 0);
	int pr = host_prot(R);
	expect("15a: the flexible map still readable after the release (no stale view of the offsets)", pr, 'r');
	expect("15a: its bytes stay", pr == 'r' && all_bytes(R, 0x8000, 0x5a), 1);
	expect("15a: still flexible", vq15(R, &q) == 0 && q.bits == VQ_FLEX15, 1);
	expect("15a: unmap it", sceKernelMunmap(f, 0x8000), 0);
	expect("15a: the reservation holds the range again", vq15(R, &q) == 0 && q.start == R && q.end == R + 0x20000 &&
	       !q.bits, 1);
	/* 15b: with no-overwrite */
	int64_t o2 = -1;
	expect("15b: allocate 16 KiB", sceKernelAllocateDirectMemory(0, INT64_MAX, 0x4000, 0, 4, &o2), 0);
	void *e = (void *)(uintptr_t)(R + 0x8000);
	expect("15b: map it fixed inside the reservation", sceKernelMapDirectMemory(&e, 0x4000, 0x33, 0x10, o2, 0), 0);
	void *g = e;
	expect("15b: a fixed flexible map with 0x80 over it: ENOMEM",
	       (unsigned)sceKernelMapNamedFlexibleMemory(&g, 0x4000, 0x3, 0x90, "noover"), SCE_ENOMEM);
	expect("15b: the direct view untouched", vq15(R + 0x8000, &q) == 0 && q.bits == VQ_DIRECT15 && q.memory_type == 4, 1);
	expect("15b: no name given to it", q.name[0], 0);
	expect("15b: still on the GPU", gpu_mapped(R + 0x8000), 1);
	void *h = (void *)(uintptr_t)(R + 0x10000);
	expect("15b: control: with 0x80 over a range only reserved, mapped",
	       sceKernelMapNamedFlexibleMemory(&h, 0x4000, 0x3, 0x90, "noover"), 0);
	expect("15b: control: there, flexible", vq15(R + 0x10000, &q) == 0 && q.bits == VQ_FLEX15, 1);
	g = e;
	expect("15b: the unnamed fixed map over the direct view, no 0x80", sceKernelMapFlexibleMemory(&g, 0x4000, 0x3, 0x10), 0);
	expect("15b: flexible there now", vq15(R + 0x8000, &q) == 0 && q.bits == VQ_FLEX15 && q.start == R + 0x8000, 1);
	expect("15b: the direct view's GPU map gone", gpu_mapped(R + 0x8000), 0);
	/* 15n: title F's case: a named flexible map unmapped, a map at its address */
	void *a = NULL;
	expect("15n: a named flexible map", sceKernelMapNamedFlexibleMemory(&a, 0x8000, 0x3, 0, "old-name"), 0);
	uint64_t A = (uint64_t)(uintptr_t)a;
	expect("15n: control: its name reported", vq15(A, &q) == 0 && !strncmp(q.name, "old-name", sizeof q.name), 1);
	expect("15n: unmap it", sceKernelMunmap(a, 0x8000), 0);
	void *b = a;
	expect("15n: an unnamed map at its address", sceKernelMapFlexibleMemory(&b, 0x8000, 0x3, 0x10), 0);
	expect("15n: at the same address", (long long)(uintptr_t)b, (long long)A);
	expect("15n: VirtualQuery there", vq15(A, &q), 0);
	expect("15n: no name (the unmapped range's name went with it)", q.name[0], 0);
	expect("15n: no name at its second page", vq15(A + 0x4000, &q) == 0 && !q.name[0], 1);
	expect("15n: unmap it", sceKernelMunmap(b, 0x8000), 0);
	b = a;
	expect("15n: a map there named otherwise, smaller", sceKernelMapNamedFlexibleMemory(&b, 0x4000, 0x3, 0x10, "new-name"), 0);
	expect("15n: its name", vq15(A, &q) == 0 && !strncmp(q.name, "new-name", sizeof q.name), 1);
	expect("15n: unmap it", sceKernelMunmap(b, 0x4000), 0);
	/* a named direct view cut by a munmap */
	int64_t o3 = -1;
	expect("15n: allocate 48 KiB", sceKernelAllocateDirectMemory(0, INT64_MAX, 0xC000, 0, 5, &o3), 0);
	void *v = NULL;
	expect("15n: map it", sceKernelMapDirectMemory(&v, 0xC000, 0x33, 0, o3, 0), 0);
	uint64_t V = (uint64_t)(uintptr_t)v;
	expect("15n: name it", sceKernelSetVirtualRangeName(v, 0xC000, "dname"), 0);
	expect("15n: control: the middle page named", vq15(V + 0x4000, &q) == 0 && !strncmp(q.name, "dname", sizeof q.name), 1);
	expect("15n: unmap its middle page", sceKernelMunmap((void *)(uintptr_t)(V + 0x4000), 0x4000), 0);
	void *m = (void *)(uintptr_t)(V + 0x4000);
	expect("15n: an unnamed map in the hole", sceKernelMapFlexibleMemory(&m, 0x4000, 0x3, 0x10), 0);
	expect("15n: the hole's map has no name", vq15(V + 0x4000, &q) == 0 && q.bits == VQ_FLEX15 && !q.name[0], 1);
	expect("15n: the first page keeps the name", vq15(V, &q) == 0 && !strncmp(q.name, "dname", sizeof q.name), 1);
	expect("15n: the last page keeps the name", vq15(V + 0x8000, &q) == 0 && !strncmp(q.name, "dname", sizeof q.name), 1);
	/* a view released with its direct memory: its name goes */
	expect("15n: release the first page's direct memory", sceKernelReleaseDirectMemory(o3, 0x4000), 0);
	void *w = v;
	expect("15n: an unnamed map at the released view's address", sceKernelMapFlexibleMemory(&w, 0x4000, 0x3, 0x10), 0);
	expect("15n: no name there", vq15(V, &q) == 0 && q.bits == VQ_FLEX15 && !q.name[0], 1);
	expect("15n: the last page still named", vq15(V + 0x8000, &q) == 0 && !strncmp(q.name, "dname", sizeof q.name), 1);

	/* 15a: a flexible map cutting a direct view only partly (its middle page) */
	void *r3 = NULL;
	expect("15a: reserve 64 KiB", sceKernelReserveVirtualRange(&r3, 0x10000, 0, 0), 0);
	uint64_t R3 = (uint64_t)(uintptr_t)r3;
	int64_t o4 = -1;
	expect("15a: allocate 48 KiB", sceKernelAllocateDirectMemory(0, INT64_MAX, 0xC000, 0, 6, &o4), 0);
	void *d3 = r3;
	expect("15a: map it fixed in the reservation", sceKernelMapDirectMemory(&d3, 0xC000, 0x33, 0x10, o4, 0), 0);
	void *m3 = (void *)(uintptr_t)(R3 + 0x4000);
	expect("15a: a fixed flexible map over its middle page", sceKernelMapFlexibleMemory(&m3, 0x4000, 0x3, 0x10), 0);
	expect("15a: the view's first page stays direct, alone", vq15(R3, &q) == 0 && q.bits == VQ_DIRECT15 &&
	       q.end == R3 + 0x4000 && (int64_t)q.offset == o4, 1);
	expect("15a: the middle page flexible", vq15(R3 + 0x4000, &q) == 0 && q.bits == VQ_FLEX15 && q.start == R3 + 0x4000 &&
	       q.end == R3 + 0x8000, 1);
	expect("15a: the last page direct, its offset", vq15(R3 + 0x8000, &q) == 0 && q.bits == VQ_DIRECT15 &&
	       q.start == R3 + 0x8000 && (int64_t)q.offset == o4 + 0x8000, 1);
	expect("15a: on the GPU: the outer pages only", gpu_mapped(R3) && !gpu_mapped(R3 + 0x4000) && gpu_mapped(R3 + 0x8000), 1);
	expect("15a: unmap the three", sceKernelMunmap(r3, 0xC000), 0);
	/* 15r: the replacing map keeps a reservation it covers exactly (the reviewer's p1) */
	void *r4 = NULL;
	expect("15r: reserve 64 KiB", sceKernelReserveVirtualRange(&r4, 0x10000, 0, 0), 0);
	uint64_t R4 = (uint64_t)(uintptr_t)r4;
	int64_t o5 = -1;
	expect("15r: allocate 64 KiB", sceKernelAllocateDirectMemory(0, INT64_MAX, 0x10000, 0, 3, &o5), 0);
	void *d4 = r4;
	expect("15r: a direct view over the whole reservation", sceKernelMapDirectMemory(&d4, 0x10000, 0x33, 0x10, o5, 0), 0);
	void *f4 = r4;
	expect("15r: a fixed flexible map over all of it", sceKernelMapFlexibleMemory(&f4, 0x10000, 0x3, 0x10), 0);
	f4 = r4;
	expect("15r: again over that one (still inside the reservation)", (unsigned)sceKernelMapFlexibleMemory(&f4, 0x10000, 0x3, 0x10), 0);
	expect("15r: a direct view over it again (map_direct's replace)", sceKernelMapDirectMemory(&d4, 0x10000, 0x33, 0x10, o5, 0), 0);
	expect("15r: unmap it", sceKernelMunmap(r4, 0x10000), 0);
	expect("15r: after the munmap nothing there (a munmap removes a reservation it covers exactly, as before)",
	       vq15(R4, &q), (long long)(int)0x8002000d);
	void *r5 = NULL;
	expect("15r: control: reserve 128 KiB", sceKernelReserveVirtualRange(&r5, 0x20000, 0, 0), 0);
	void *d5 = r5;
	expect("15r: control: the direct view over its first 64 KiB", sceKernelMapDirectMemory(&d5, 0x10000, 0x33, 0x10, o5, 0), 0);
	void *f5 = r5;
	expect("15r: control: a fixed flexible map over it", sceKernelMapFlexibleMemory(&f5, 0x10000, 0x3, 0x10), 0);
	f5 = r5;
	expect("15r: control: again over that one", sceKernelMapFlexibleMemory(&f5, 0x10000, 0x3, 0x10), 0);
	expect("15r: control: unmap it", sceKernelMunmap(r5, 0x10000), 0);
	expect("15r: control: the larger reservation holds the range again", vq15((uint64_t)(uintptr_t)r5, &q) == 0 &&
	       q.end == (uint64_t)(uintptr_t)r5 + 0x20000, 1);
	expect("15o: a map outside reservations replaced the smaller one: the munmap across its edge works",
	       sub15(outer15_map), 0);
	expect("15o: control: without the map the reservation is there and that munmap stops (7)", sub15(outer15_nomap), 7);
	/* 15c and 15g: cuts of flexible records, each in a grandchild (a stop ends it with 7) */
	expect("15c: CPU-only flexible maps cut by fixed ones (bad checks, 7 a stop)", sub15(cut15), 0);
	expect("15g: a GPU-visible flexible map cut: the run stops by name (exit 7)", sub15(cut15_gpu), 7);
	/* 15x: mmap MAP_FIXED | MAP_EXCL inside a reservation */
	void *r6 = NULL;
	expect("15x: reserve 128 KiB", sceKernelReserveVirtualRange(&r6, 0x20000, 0, 0), 0);
	uint64_t R6 = (uint64_t)(uintptr_t)r6;
	int64_t o6 = -1;
	expect("15x: allocate 32 KiB", sceKernelAllocateDirectMemory(0, INT64_MAX, 0x8000, 0, 3, &o6), 0);
	void *d6 = r6;
	expect("15x: a direct view at its start", sceKernelMapDirectMemory(&d6, 0x8000, 0x33, 0x10, o6, 0), 0);
	ariel_thread()->errno_bsd = 0;
	expect("15x: mmap FIXED | EXCL over it: refused", (long long)(intptr_t)ariel_mmap(r6, 0x8000, 3, 0x2 | 0x1000 | 0x10 | 0x4000, -1, 0), -1);
	expect("15x: errno EINVAL (FreeBSD mmap(2))", ariel_thread()->errno_bsd, 22);
	expect("15x: the direct view untouched", vq15(R6, &q) == 0 && q.bits == VQ_DIRECT15, 1);
	expect("15x: control: FIXED | EXCL over the part only reserved: mapped",
	       (long long)(uintptr_t)ariel_mmap((void *)(uintptr_t)(R6 + 0x10000), 0x8000, 3, 0x2 | 0x1000 | 0x10 | 0x4000, -1, 0),
	       (long long)(R6 + 0x10000));
	expect("15x: control: FIXED without EXCL over the view replaces it",
	       (long long)(uintptr_t)ariel_mmap(r6, 0x8000, 3, 0x2 | 0x1000 | 0x10, -1, 0), (long long)R6);
	expect("15x: control: flexible there now", vq15(R6, &q) == 0 && q.bits == VQ_FLEX15, 1);
	/* 15n: reserve_over's drop alone: a named flexible map, a fixed reservation over it, a map there */
	void *n1 = NULL;
	expect("15n: a named flexible map (for the reservation over it)", sceKernelMapNamedFlexibleMemory(&n1, 0x8000, 0x3, 0, "rv-name"), 0);
	uint64_t N1 = (uint64_t)(uintptr_t)n1;
	expect("15n: control: named", vq15(N1, &q) == 0 && !strncmp(q.name, "rv-name", sizeof q.name), 1);
	void *n2 = n1;
	expect("15n: a fixed reservation over it", sceKernelReserveVirtualRange(&n2, 0x8000, 0x10, 0), 0);
	void *n3 = n1;
	expect("15n: an unnamed map inside that reservation (no munmap on the way)", sceKernelMapFlexibleMemory(&n3, 0x8000, 0x3, 0x10), 0);
	expect("15n: no name there (reserve_over dropped it)", vq15(N1, &q) == 0 && q.bits == VQ_FLEX15 && !q.name[0], 1);
}

/* 13. sceKernelMapFlexibleMemory and sceKernelReleaseFlexibleMemory through the given functions, in
 * a child (the release's mark on the budget is process state): the faults counted, each printed */
typedef int (*map_fn)(void **, size_t, int, int);
typedef int (*rel_fn)(void *, size_t);
static int child_status(void (*body)(map_fn, rel_fn), map_fn map, rel_fn rel)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		body(map, rel);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void over_budget_after_release(map_fn map, rel_fn rel)
{
	void *a = NULL;
	if (map(&a, 0x4000, 0x3, 0) || rel(a, 0x4000))
		_exit(1);
	size_t avail = 0;
	sceKernelAvailableFlexibleMemorySize(&avail);
	void *b = NULL;
	printf("[child] a map over the budget after a release answered %#x\n", (unsigned)map(&b, avail + 0x4000, 0x3, 0));
}

static void over_budget_no_release(map_fn map, rel_fn rel)
{
	(void)rel;
	size_t avail = 0;
	sceKernelAvailableFlexibleMemorySize(&avail);
	void *b = NULL;
	_exit(map(&b, avail + 0x4000, 0x3, 0) == (int)SCE_ENOMEM ? 0 : 1);
}

static void release_length_0(map_fn map, rel_fn rel)
{
	void *a = NULL;
	if (map(&a, 0x4000, 0x3, 0))
		_exit(1);
	printf("[child] a release of length 0 answered %#x\n", (unsigned)rel(a, 0));
}

static int flex13(map_fn map, rel_fn rel)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		int bad0 = g_bad;
		size_t av0 = 0, av1 = 0, av2 = 0;
		sceKernelAvailableFlexibleMemorySize(&av0);
		/* the map: placed, zeroed, charged; flag 0x8000 ignored; the named map's refusals */
		void *a = NULL;
		expect("13: map 0x10000 prot 3 flags 0", map(&a, 0x10000, 0x3, 0), 0);
		uint64_t va = (uint64_t)(uintptr_t)a;
		expect("13: an address", va != 0, 1);
		expect("13: zeroed", va ? all_bytes(va, 0x10000, 0) : 0, 1);
		sceKernelAvailableFlexibleMemorySize(&av1);
		expect("13: the budget charged 0x10000", (long long)(av0 - av1), 0x10000);
		void *b = NULL;
		expect("13: flag 0x8000 accepted (AnyPS5 debt libkernel.md:122)", map(&b, 0x4000, 0x3, 0x8000), 0);
		void *g = NULL;
		expect("13: GPU prot 0x33", map(&g, 0x4000, 0x33, 0), 0);
		expect("13: GPU prot: mapped on the GPU", g ? gpu_mapped((uint64_t)(uintptr_t)g) : 0, 1);
		sceKernelAvailableFlexibleMemorySize(&av1);
		void *x = NULL;
		expect("13: flag 0x1 EINVAL", map(&x, 0x4000, 0x3, 0x1), (int)SCE_EINVAL);
		expect("13: flag 0x20 EINVAL", map(&x, 0x4000, 0x3, 0x20), (int)SCE_EINVAL);
		expect("13: prot bit 0x8 EINVAL", map(&x, 0x4000, 0x8, 0), (int)SCE_EINVAL);
		expect("13: length 0x1000 EINVAL", map(&x, 0x1000, 0x3, 0), (int)SCE_EINVAL);
		/* before any release: the budget refuses with ENOMEM */
		expect("13: over the budget with no release: ENOMEM",
		       child_status(over_budget_no_release, map, rel), 0);
		/* the release: the pages stay mapped with their bytes and protection; no-overwrite refused
		 * over them (AnyPS5 debt libkernel.md:88, a PS5 13.60); Ariel keeps the budget charged */
		if (va)
			memset(a, 0x77, 0x10000);
		expect("13: release 0x10000", va ? rel(a, 0x10000) : -1, 0);
		bool still = va && host_prot(va) == 'r';
		expect("13: released: still mapped readable", still, 1);
		expect("13: released: the bytes stay", still ? all_bytes(va, 0x10000, 0x77) : 0, 1);
		sceKernelAvailableFlexibleMemorySize(&av2);
		expect("13: released: the budget kept charged", (long long)av2, (long long)av1);
		void *f = a;
		expect("13: a fixed no-overwrite map over it ENOMEM", map(&f, 0x4000, 0x3, 0x90), (int)SCE_ENOMEM);
		expect("13: release null EINVAL", rel(NULL, 0x4000), (int)SCE_EINVAL);
		expect("13: release unaligned address EINVAL", rel((char *)a + 0x1000, 0x4000), (int)SCE_EINVAL);
		expect("13: release unaligned length EINVAL", rel(a, 0x1000), (int)SCE_EINVAL);
		expect("13: release past the top EINVAL", rel(a, ~(size_t)0x3fff), (int)SCE_EINVAL);
		/* the named stops and the budget */
		expect("13: over the budget after a release: the run stops by name (exit 7)",
		       child_status(over_budget_after_release, map, rel), 7);
		expect("13: release length 0: the run stops by name (exit 7)", child_status(release_length_0, map, rel), 7);
		fflush(stdout);
		_exit(g_bad - bad0 > 100 ? 100 : g_bad - bad0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 255;
}

/* stand-ins: the named map with flag 0x8000 kept; a release that unmaps the range (its checks Ariel's) */
static int map_keeps_8000_named(void **addr, size_t len, int prot, int flags)
{
	return sceKernelMapNamedFlexibleMemory(addr, len, prot, flags, "stand-in");
}

static int release_unmaps(void *addr, size_t len)
{
	uint64_t va = (uint64_t)(uintptr_t)addr;
	if (!va || va % 0x4000 || len % 0x4000 || len > UINT64_MAX - va)
		return (int)SCE_EINVAL;
	if (!len)
		ariel_stop("stand-in: release length 0\n");
	return sceKernelMunmap(addr, len);
}

/* ---- case 16: title F's allocation (2026-12-05): the told size's end rounded down to 512 MiB ---- */

/* The board-bounded size of title F's run was 13,102 MiB + 192 KiB (0x332e30000), not a multiple of
 * 4 MiB. The title allocated seven blocks, asked sceKernelAvailableDirectMemorySize for the largest
 * free run, [0xada00000, the end), rounded its length down to 4 MiB and allocated that with an
 * alignment of 4 MiB: the start aligned up to 0xadc00000 put the end past the size, the allocation
 * failed, and the title, which does not check it, crashed. Here the heaps give the same parts as an
 * Ariel size (GTT 7,708 MiB, VRAM 0x332e30000 less that), so before the rounding the size is
 * 0x332e30000; rounded down to 512 MiB it is 12,800 MiB, and the same sequence fits for an
 * alignment of 4 MiB, 32 MiB and 512 MiB: E - align_up(s, a) == align_down(E - s, a) when a divides E.
 * One alignment per child: a fresh pool each, no 10 GiB clear of reused pages. Control
 * (make check): test_kmem_m27, the told size not rounded (KMEM_END_MUTATION=1), fails the 4 MiB
 * allocation as the board did. */
static uint64_t g_case16_align;
/* 17. Ariel's own wait before a change of the title's memory gone (sdk/PROPOSAL-vm-unmap-sync/
 * proposal.md Amendment 1); the header says what each part checks */
static double ms_since(const struct timespec *a)
{
	struct timespec b;
	clock_gettime(CLOCK_MONOTONIC, &b);
	return (double)(b.tv_sec - a->tv_sec) * 1e3 + (double)(b.tv_nsec - a->tv_nsec) / 1e6;
}

#define VA17 0x300000000ull

/* 17a (A1): with a buffer queued and never finished, no unmap waits */
static void case17a(void)
{
	heaps(1024, 1024);
	int64_t o1 = -1, o2 = -1;
	expect("17a: allocate two 16 KiB blocks", !sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &o1) &&
	       !sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &o2), 1);
	void *v = (void *)(uintptr_t)VA17;
	expect("17a: map the first at a fixed address", sceKernelMapDirectMemory(&v, 0x4000, 0x33, 0x10, o1, 0), 0);
	g_handed = 1, g_finished = 0;           /* a runnable buffer queued, never finished here */
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	void *w = (void *)(uintptr_t)VA17;
	int r = sceKernelMapDirectMemory(&w, 0x4000, 0x33, 0x10, o2, 0);
	double ms = ms_since(&t);
	printf("[info] 17a: a fixed map over a mapping, a buffer queued: %.2f ms\n", ms);
	expect("17a: the fixed map over a mapping succeeds", r, 0);
	expect("17a: the fixed map over a mapping returns in under 50 ms (no wait)", ms < 50, 1);
	clock_gettime(CLOCK_MONOTONIC, &t);
	r = sceKernelMunmap((void *)(uintptr_t)VA17, 0x4000);
	ms = ms_since(&t);
	printf("[info] 17a: sceKernelMunmap, a buffer queued: %.2f ms\n", ms);
	expect("17a: the munmap succeeds", r, 0);
	expect("17a: sceKernelMunmap returns in under 50 ms (no wait)", ms < 50, 1);
	v = (void *)(uintptr_t)VA17;
	expect("17a: map it again", sceKernelMapDirectMemory(&v, 0x4000, 0x33, 0x10, o1, 0), 0);
	struct batch_map_entry be = { (void *)(uintptr_t)VA17, 0, 0x4000, 0, 0, 0, 1 };
	int done = -1;
	clock_gettime(CLOCK_MONOTONIC, &t);
	r = sceKernelBatchMap2(&be, 1, &done, 0);
	ms = ms_since(&t);
	printf("[info] 17a: a batch unmap, a buffer queued: %.2f ms\n", ms);
	expect("17a: the batch unmap succeeds, one entry done", r == 0 && done == 1, 1);
	expect("17a: the batch unmap returns in under 50 ms (no wait)", ms < 50, 1);
	expect("17a: the mapping gone", host_mapped(VA17), 0);
	g_finished = 1;
}

/* a call that must stop, in a grandchild: its exit status (7 for test_kmem's ariel_stop), its
 * output in out */
static int stop_child(void (*fn)(void), char *out, size_t n)
{
	int fd = memfd_create("test_kmem_17b", 0);
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(fd, 1);
		fn();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	ssize_t got = pread(fd, out, n - 1, 0);
	out[got > 0 ? got : 0] = 0;
	close(fd);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int64_t g_o17;
static void s17_munmap(void) { sceKernelMunmap((void *)(uintptr_t)(VA17 + 0x4000), 0x4000); }
static void s17_fixed(void)
{
	void *w = (void *)(uintptr_t)(VA17 + 0x4000);
	sceKernelMapDirectMemory(&w, 0x4000, 0x33, 0x10, g_o17, 0);
}
static void s17_batch(void)
{
	struct batch_map_entry be = { (void *)(uintptr_t)(VA17 + 0x4000), 0, 0x4000, 0, 0, 0, 1 };
	int done = -1;
	sceKernelBatchMap2(&be, 1, &done, 0);
}
static void s17_ring(void) { sceKernelMunmap((void *)(uintptr_t)(VA17 + 0x8000), 0x8000); }

static void expect_stop(const char *what, void (*fn)(void), const char *line)
{
	char out[4096];
	int rc = stop_child(fn, out, sizeof out);
	const char *at = strstr(out, "[stop] ");
	bool ok = rc == 7 && at && !strncmp(at + 7, line, strlen(line));
	if (!ok)
		printf("[bad] %s: exit %d, said \"%s\", want \"[stop] %s\"\n", what, rc, at ? at : out, line);
	else
		printf("[kmem] %s: %s", what, at);
	g_checks++;
	g_bad += !ok;
}

/* 17b (B1): the named stops, and their controls next to the named ranges */
static void case17b(void)
{
	heaps(1024, 1024);
	int64_t o = -1;
	expect("17b: allocate 64 KiB", sceKernelAllocateMainDirectMemory(0x10000, 0, 0, &o), 0);
	expect("17b: allocate 16 KiB for the fixed map", sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &g_o17), 0);
	void *v = (void *)(uintptr_t)VA17;
	expect("17b: map 64 KiB at a fixed address", sceKernelMapDirectMemory(&v, 0x10000, 0x33, 0x10, o, 0), 0);
	/* a wait's label (8 bytes) at +0x4010 */
	g_nm_va = VA17 + 0x4010, g_nm_len = 8, g_nm_kind = 2;
	expect_stop("17b: a munmap of the label's range", s17_munmap,
		    "sceKernelMunmap: [0x300004000, 0x300008000) holds the label of a wait carried on the CPU at "
		    "0x300004010 (not supported: the title's queued GPU work still names it)\n");
	expect_stop("17b: a fixed map over the label's range", s17_fixed,
		    "sceKernelMapDirectMemory (a fixed map over memory in use): [0x300004000, 0x300008000) holds the label "
		    "of a wait carried on the CPU at 0x300004010 (not supported: the title's queued GPU work still names it)\n");
	expect_stop("17b: a batch unmap of the label's range", s17_batch,
		    "sceKernelBatchMap2 (unmap): [0x300004000, 0x300008000) holds the label of a wait carried on the CPU at "
		    "0x300004010 (not supported: the title's queued GPU work still names it)\n");
	/* the factor ring at +0xc000, 16 KiB, graphics buffers queued; the unmap from +0x8000 holds it */
	g_nm_va = VA17 + 0xc000, g_nm_len = 0x4000, g_nm_kind = 1;
	expect_stop("17b: a munmap holding the factor ring", s17_ring,
		    "sceKernelMunmap: [0x300008000, 0x300010000) holds the tessellation factor ring (sceAgcDriverSetTFRing; "
		    "graphics buffers queued) at 0x30000c000 (not supported: the title's queued GPU work still names it)\n");
	/* controls: the ranges next to them go on */
	expect("17b: control: a munmap of the 16 KiB below the ring goes on",
	       sceKernelMunmap((void *)(uintptr_t)(VA17 + 0x8000), 0x4000), 0);
	g_nm_va = VA17 + 0x4010, g_nm_len = 8, g_nm_kind = 2;
	expect("17b: control: a munmap of the 16 KiB below the label goes on", sceKernelMunmap((void *)(uintptr_t)VA17, 0x4000), 0);
	expect("17b: control: the label's range still mapped", host_mapped(VA17 + 0x4000), 1);
	g_nm_kind = 0;
	expect("17b: with nothing named, the label's range unmaps", sceKernelMunmap((void *)(uintptr_t)(VA17 + 0x4000), 0x4000), 0);
}

/* 17d (B1, the review's gap): a release of the label's pages and a fixed reservation over its range
 * stop by name too; the release names the view's part of it (its VA, not the offset) */
static int64_t g_o17d;
static void s17_release(void) { sceKernelReleaseDirectMemory(g_o17d + 0x4000, 0x4000); }
static void s17_reserve(void)
{
	void *w = (void *)(uintptr_t)(VA17 + 0x4000);
	sceKernelReserveVirtualRange(&w, 0x4000, 0x10, 0);
}
static void case17d(void)
{
	heaps(1024, 1024);
	expect("17d: allocate 64 KiB", sceKernelAllocateMainDirectMemory(0x10000, 0, 0, &g_o17d), 0);
	void *v = (void *)(uintptr_t)VA17;
	expect("17d: map 64 KiB at a fixed address", sceKernelMapDirectMemory(&v, 0x10000, 0x33, 0x10, g_o17d, 0), 0);
	g_nm_va = VA17 + 0x4010, g_nm_len = 8, g_nm_kind = 2;
	expect_stop("17d: a release of the label's pages", s17_release,
		    "sceKernelReleaseDirectMemory: [0x300004000, 0x300008000) holds the label of a wait carried on the CPU at "
		    "0x300004010 (not supported: the title's queued GPU work still names it)\n");
	expect_stop("17d: a fixed reservation over the label's range", s17_reserve,
		    "sceKernelReserveVirtualRange (a fixed reservation over memory in use): [0x300004000, 0x300008000) holds "
		    "the label of a wait carried on the CPU at 0x300004010 (not supported: the title's queued GPU work still "
		    "names it)\n");
	/* controls: the pages and the range next to the label go on */
	expect("17d: control: a release of the 16 KiB below the label goes on",
	       sceKernelReleaseDirectMemory(g_o17d, 0x4000), 0);
	void *w = (void *)(uintptr_t)(VA17 + 0x8000);
	expect("17d: control: a fixed reservation over the 16 KiB above the label goes on",
	       sceKernelReserveVirtualRange(&w, 0x4000, 0x10, 0), 0);
	expect("17d: control: the label's range still mapped", host_mapped(VA17 + 0x4000), 1);
	g_nm_kind = 0;
	expect("17d: with nothing named, the label's pages release", sceKernelReleaseDirectMemory(g_o17d + 0x4000, 0x4000), 0);
	expect("17d: and the label's range is unmapped", host_mapped(VA17 + 0x4000), 0);
}

/* 18. the clean-room rewrite's checks (research/clean-room/kernel_direct.md section 5): mmap's
 * refusals and placement, munmap's widening, the batch map's stop, the page-table figures, and
 * VirtualQuery of memory Ariel neither mapped nor reserved */
#define P_ANON18 (0x1000 | 0x2)         /* MAP_ANON | MAP_PRIVATE (FreeBSD sys/sys/mman.h) */
static bool mmap_einval18(const char *what, void *addr, size_t len, int prot, int flags, int fd, int64_t off)
{
	ariel_thread()->errno_bsd = 0;
	void *p = ariel_mmap(addr, len, prot, flags, fd, off);
	bool ok = p == MAP_FAILED && ariel_thread()->errno_bsd == 22;
	expect(what, ok, 1);
	return ok;
}
static void s18_file(void) { ariel_mmap(NULL, 0x4000, 1, 0x1, 3, 0); }
static void s18_shared_anon(void) { ariel_mmap(NULL, 0x4000, 3, 0x1000 | 0x1, -1, 0); }
/* a private file mapping: MAP_PRIVATE alone, a real file's descriptor (made 50, for the line) */
static void s18_private_file(void)
{
	char path[] = "/tmp/ariel-kmem18-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0 || ftruncate(fd, 0x4000) || dup2(fd, 50) != 50)
		_exit(1);
	unlink(path);
	ariel_mmap(NULL, 0x4000, 1, 0x2, 50, 0);
}

static void case18(void)
{
	heaps(1024, 1024);
	struct vq q;
	/* 18a. mmap's refusals, each next to the same call with that input put right (the control) */
	mmap_einval18("18a: rule 1: length 0 EINVAL", NULL, 0, 3, P_ANON18, -1, 0);
	mmap_einval18("18a: rule 1: a length that wraps when rounded EINVAL", NULL, SIZE_MAX - 0x100, 3, P_ANON18, -1, 0);
	mmap_einval18("18a: rule 1: prot bit 0x10 (outside 0x7) EINVAL", NULL, 0x4000, 0x13, P_ANON18, -1, 0);
	mmap_einval18("18a: rule 2: MAP_EXCL without MAP_FIXED EINVAL", NULL, 0x4000, 3, P_ANON18 | 0x4000, -1, 0);
	mmap_einval18("18a: rule 2: MAP_SHARED with MAP_PRIVATE EINVAL", NULL, 0x4000, 3, P_ANON18 | 0x1, -1, 0);
	mmap_einval18("18a: rule 5: a descriptor with MAP_ANON EINVAL", NULL, 0x4000, 3, P_ANON18, 3, 0);
	mmap_einval18("18a: rule 5: an offset with MAP_ANON EINVAL", NULL, 0x4000, 3, P_ANON18, -1, 0x4000);
	void *c = ariel_mmap(NULL, 0x4000, 3, P_ANON18, -1, 0);
	expect("18a: control: the same map with those put right is made", c != MAP_FAILED, 1);
	uint64_t C = (uint64_t)(uintptr_t)c;
	expect("18a: control: as flexible committed memory (VirtualQuery)", vq15(C, &q) == 0 && q.bits == VQ_FLEX15 &&
	       q.protection == 3 && q.start == C && q.end == C + 0x4000, 1);
	void *fx = (void *)0x1100000000ull;
	mmap_einval18("18a: rule 6: a fixed address off the 16 KiB grid EINVAL", (void *)0x1100001000ull, 0x4000, 3,
		      P_ANON18 | 0x10, -1, 0);
	mmap_einval18("18a: rule 6: a fixed range that wraps EINVAL", (void *)0xFFFFFFFFFFFF0000ull, 0x20000, 3,
		      P_ANON18 | 0x10, -1, 0);
	expect("18a: control: fixed on the grid is mapped there", (long long)(uintptr_t)ariel_mmap(fx, 0x4000, 3,
	       P_ANON18 | 0x10, -1, 0), 0x1100000000ll);
	ariel_thread()->errno_bsd = 0;
	expect("18a: control: MAP_ANON alone (private by default) is mapped", ariel_mmap(NULL, 0x4000, 3, 0x1000, -1, 0) != MAP_FAILED &&
	       !ariel_thread()->errno_bsd, 1);
	/* rule 4: any other kind stops by name */
	expect_stop("18a: rule 4: a file mapping stops", s18_file,
		    "mmap: flags 0x1 with descriptor 3 (only private anonymous memory is modelled; not supported yet)\n");
	expect_stop("18a: rule 4: shared anonymous memory stops", s18_shared_anon,
		    "mmap: flags 0x1001 with descriptor -1 (only private anonymous memory is modelled; not supported yet)\n");
	expect_stop("18a: rule 4: a private file mapping stops", s18_private_file,
		    "mmap: flags 0x2 with descriptor 50 (only private anonymous memory is modelled; not supported yet)\n");

	/* 18b. MAP_ALIGNED_SUPER: a non-fixed map on 2 MiB; a fixed one unchanged */
	void *b0 = ariel_mmap((void *)0x1200000000ull, 0x4000, 3, P_ANON18, -1, 0);
	expect("18b: a 16 KiB map at a 2 MiB boundary's hint", (long long)(uintptr_t)b0, 0x1200000000ll);
	void *b1 = ariel_mmap((void *)0x1200000000ull, 0x4000, 3, P_ANON18, -1, 0);
	expect("18b: control: the same hint without MAP_ALIGNED_SUPER lands off 2 MiB", b1 != MAP_FAILED &&
	       (uint64_t)(uintptr_t)b1 % (2 * MiB) != 0, 1);
	void *b2 = ariel_mmap((void *)0x1200000000ull, 0x4000, 3, P_ANON18 | 0x1000000, -1, 0);
	expect("18b: with MAP_ALIGNED_SUPER it lands on 2 MiB", b2 != MAP_FAILED && (uint64_t)(uintptr_t)b2 % (2 * MiB) == 0, 1);
	expect("18b: above the hint", (uint64_t)(uintptr_t)b2 > 0x1200000000ull, 1);
	expect("18b: a fixed map with MAP_ALIGNED_SUPER stays at its address",
	       (long long)(uintptr_t)ariel_mmap((void *)0x1200ABC000ull, 0x4000, 3, P_ANON18 | 0x10 | 0x1000000, -1, 0),
	       0x1200ABC000ll);
	/* an off-grid non-fixed hint inside a reservation: rounded up to 16 KiB (FreeBSD vm_mmap_object's
	 * round_page), then placed there as the flexible map places a hint in a reservation */
	void *rh = NULL;
	expect("18b: reserve 128 KiB", sceKernelReserveVirtualRange(&rh, 0x20000, 0, 0), 0);
	uint64_t RH = (uint64_t)(uintptr_t)rh;
	expect("18b: a hint at +0x1000 in it lands at +0x4000",
	       (long long)(uintptr_t)ariel_mmap((void *)(uintptr_t)(RH + 0x1000), 0x4000, 3, P_ANON18, -1, 0), (long long)(RH + 0x4000));

	/* 18c. munmap widens an unaligned range at both ends to the 16 KiB grid */
	void *u = ariel_mmap((void *)0x1300000000ull, 0x10000, 3, P_ANON18 | 0x10, -1, 0);
	uint64_t U = (uint64_t)(uintptr_t)u;
	expect("18c: 64 KiB mapped", U, 0x1300000000ull);
	expect("18c: munmap of 16 KiB from +0x4100", ariel_munmap((void *)(uintptr_t)(U + 0x4100), 0x4000), 0);
	expect("18c: the page below kept", host_mapped(U), 1);
	expect("18c: the start rounded down: +0x4000 unmapped", host_mapped(U + 0x4000), 0);
	expect("18c: the end rounded up: +0x8000 unmapped", host_mapped(U + 0x8000), 0);
	expect("18c: control: the page above kept", host_mapped(U + 0xC000), 1);
	expect("18c: VirtualQuery: the record below ends at +0x4000", vq15(U, &q) == 0 && q.end == U + 0x4000, 1);
	ariel_thread()->errno_bsd = 0;
	expect("18c: length 0 EINVAL", ariel_munmap(u, 0) == -1 && ariel_thread()->errno_bsd == 22, 1);
	ariel_thread()->errno_bsd = 0;
	expect("18c: a range starting below 16 KiB EINVAL", ariel_munmap((void *)0x1000, 0x4000) == -1 &&
	       ariel_thread()->errno_bsd == 22, 1);

	/* 18d. sceKernelBatchMap2 stops at a length-0 entry: the entries before it done. The length-0
	 * entry is a protect, which as a single call answers 0 for length 0 (sceKernelMprotect): only the
	 * batch's own check refuses it */
	struct batch_map_entry be[3] = {
		{ NULL, 0, 0x4000, 3, 0, 0, 3 },
		{ NULL, 0, 0, 1, 0, 0, 2 },
		{ NULL, 0, 0x4000, 3, 0, 0, 3 },
	};
	int done = -5;
	expect("18d: the batch answers EINVAL", (unsigned)sceKernelBatchMap2(be, 3, &done, 0), SCE_EINVAL);
	expect("18d: one entry done before the length-0 one", done, 1);
	expect("18d: the first entry's address written back and mapped", be[0].start && host_mapped((uint64_t)(uintptr_t)be[0].start), 1);
	expect("18d: the third entry not run", be[2].start == NULL, 1);
	be[1].start = be[0].start, be[1].length = 0x4000;
	done = -5;
	expect("18d: control: with the length put right the other two are done", sceKernelBatchMap2(be + 1, 2, &done, 0) == 0 &&
	       done == 2, 1);
	be[1].op = 5;
	done = -5;
	expect("18d: an op outside 0..4 EINVAL, none done", (unsigned)sceKernelBatchMap2(be + 1, 1, &done, 0) == SCE_EINVAL &&
	       done == 0, 1);
	done = -5;
	expect("18d: a null array EINVAL, n_out untouched", (unsigned)sceKernelBatchMap2(NULL, 1, &done, 0) == SCE_EINVAL &&
	       done == -5, 1);
	expect("18d: a negative count EINVAL, n_out untouched", (unsigned)sceKernelBatchMap2(be, -1, &done, 0) == SCE_EINVAL &&
	       done == -5, 1);

	/* 18e. sceKernelGetPageTableStats: EFAULT for a null output; each 2 MiB block a mapping touches once */
	int ct = -1, ca = -1, gt = -1, ga = -1;
	expect("18e: a null output EFAULT", (unsigned)sceKernelGetPageTableStats(&ct, &ca, NULL, &ga), 0x8002000eu);
	expect("18e: nothing written", ct == -1 && ca == -1 && ga == -1, 1);
	expect("18e: the figures", sceKernelGetPageTableStats(&ct, &ca, &gt, &ga), 0);
	expect("18e: totals 8192", ct == 8192 && gt == 8192, 1);
	expect("18e: the CPU and GPU pairs equal", ca == ga && ca > 0 && ca < 8192, 1);
	int a0 = ca;
	void *p1 = ariel_mmap((void *)0x1400000000ull, 0x4000, 3, P_ANON18 | 0x10, -1, 0);
	sceKernelGetPageTableStats(&ct, &ca, &gt, &ga);
	expect("18e: a 16 KiB map in a fresh 2 MiB block: one fewer", p1 != MAP_FAILED && ca == a0 - 1 && ga == ca, 1);
	void *p2 = ariel_mmap((void *)0x1400100000ull, 0x4000, 3, P_ANON18 | 0x10, -1, 0);
	sceKernelGetPageTableStats(&ct, &ca, &gt, &ga);
	expect("18e: a second map in the same block: unchanged (the block counted once)", p2 != MAP_FAILED && ca == a0 - 1, 1);
	void *p3 = ariel_mmap((void *)0x14001FC000ull, 0x8000, 3, P_ANON18 | 0x10, -1, 0);
	sceKernelGetPageTableStats(&ct, &ca, &gt, &ga);
	expect("18e: control: a map across into the next block: one fewer again", p3 != MAP_FAILED && ca == a0 - 2, 1);
	ariel_munmap(p1, 0x4000), ariel_munmap(p2, 0x4000), ariel_munmap(p3, 0x8000);
	sceKernelGetPageTableStats(&ct, &ca, &gt, &ga);
	expect("18e: back after the unmaps", ca, a0);

	/* 18f. VirtualQuery of memory Ariel neither mapped nor reserved */
	int on_stack = 1;
	uint64_t S = (uint64_t)(uintptr_t)&on_stack;
	expect("18f: a thread stack answers", vq15(S, &q), 0);
	expect("18f: as flexible committed, read and write", q.bits == VQ_FLEX15 && q.protection == 3, 1);
	expect("18f: its host region holds the address", q.start <= S && S < q.end && q.start % 4096 == 0, 1);
	expect("18f: offset and type 0, no name", !q.offset && !q.memory_type && !q.name[0], 1);
	long hp = sysconf(_SC_PAGESIZE);
	void *none = mmap(NULL, (size_t)hp, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	expect("18f: an unreadable host page EACCES", (unsigned)vq15((uint64_t)(uintptr_t)none, &q), 0x8002000du);
	expect("18f: control: readable, it answers read only", mprotect(none, (size_t)hp, PROT_READ) == 0 &&
	       vq15((uint64_t)(uintptr_t)none, &q) == 0 && q.protection == 1 && q.bits == VQ_FLEX15, 1);
	munmap(none, (size_t)hp);
	expect("18f: an address in no region EACCES", (unsigned)vq15((uint64_t)(uintptr_t)none, &q), 0x8002000du);
	memset(&q, 0x5a, sizeof q);
	expect("18f: a size below 72 EINVAL", (unsigned)sceKernelVirtualQuery(&on_stack, 0, &q, 71), SCE_EINVAL);
	expect("18f: info untouched", ((uint8_t *)&q)[0] == 0x5a && ((uint8_t *)&q)[71] == 0x5a, 1);
	expect("18f: a null info EINVAL", (unsigned)sceKernelVirtualQuery(&on_stack, 0, NULL, 72), SCE_EINVAL);
	/* a loaded module's image record (ariel_gpu_image) is the host's region, with the segment's
	 * protection the loader put back, not a mapping the title made (spec 2.4 step 3) */
	const uint64_t IMG = 0x10000000000ull;  /* outside the arena, as the loader's images */
	void *img = mmap((void *)(uintptr_t)IMG, 0x8000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
			 -1, 0);
	expect("18f: an image's host pages", img == (void *)(uintptr_t)IMG, 1);
	expect("18f: made GPU-visible (a mapping record)", img == (void *)(uintptr_t)IMG ? ariel_gpu_image(IMG, 0x8000) : -1, 0);
	expect("18f: control: the record is there", ariel_gpu_range(IMG, 0x8000), 1);
	expect("18f: the segment's protection back (read and execute)", mprotect(img, 0x8000, PROT_READ | PROT_EXEC), 0);
	expect("18f: VirtualQuery of the image answers", vq15(IMG + 0x4000, &q), 0);
	expect("18f: as the host's region: read and execute, flexible committed", q.protection == 5 && q.bits == VQ_FLEX15 &&
	       q.start <= IMG && IMG + 0x8000 <= q.end, 1);
	/* find next: below the 64 KiB at U (now [U, U+0x4000) and [U+0xC000, U+0x10000)) */
	expect("18f: flag 1 from the gap finds the mapping above", vq15n(U + 0x8000, &q) == 0 && q.start == U + 0xC000, 1);
	expect("18f: control: without flag 1 the gap is no mapping", vq15(U + 0x8000, &q), (long long)(int)0x8002000d);
}

/* 17c (C1): the display buffer's move judged by the mark under the memory lock */
static volatile int g_c17_locked;
static void c17_hold(void)
{
	g_c17_locked = 1;
	struct timespec ts = { 0, 150000000 };  /* the registration reaches the lock meanwhile */
	nanosleep(&ts, NULL);
	g_handed++;                             /* a buffer handed over before the registration's lock */
}
static void *c17_thread(void *arg)
{
	(void)arg;
	ariel_direct_test_locked(0, 17, c17_hold);
	return NULL;
}
static void case17c(void)
{
	heaps(1024, 1024);
	int64_t oa = -1, ob = -1;
	void *a = NULL, *b = NULL;
	expect("17c: A: 16 KiB at 96 MiB", sceKernelAllocateDirectMemory((int64_t)(96 * MiB), (int64_t)(2048 * MiB), 0x4000, 0, 12, &oa), 0);
	expect("17c: B: 16 KiB at 97 MiB", sceKernelAllocateDirectMemory((int64_t)(97 * MiB), (int64_t)(2048 * MiB), 0x4000, 0, 12, &ob), 0);
	expect("17c: map both", !sceKernelMapDirectMemory(&a, 0x4000, 0x33, 0, oa, 0) &&
	       !sceKernelMapDirectMemory(&b, 0x4000, 0x33, 0, ob, 0), 1);
	g_handed = 1, g_finished = 0;           /* a buffer pending */
	unsigned n0 = g_nbos;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	int r = a ? ariel_direct_to_vram((uint64_t)(uintptr_t)a, 0x4000) : 9;
	double ms = ms_since(&t);
	printf("[info] 17c: a registration with a buffer pending: %.2f ms\n", ms);
	expect("17c: with a buffer pending it stays in GTT", r, -1);
	expect("17c: at once (under 50 ms, no wait)", ms < 50, 1);
	expect("17c: no VRAM BO made", g_nbos - n0, 0);
	g_finished = 1;
	r = a ? ariel_direct_to_vram((uint64_t)(uintptr_t)a, 0x4000) : 9;
	expect("17c: with none pending it moves", r, 1);
	/* the mark judged under the lock: a buffer handed over while another thread holds the lock, and
	 * before the registration gets it, keeps B in GTT */
	pthread_t th;
	g_c17_locked = 0;
	bool up = !pthread_create(&th, NULL, c17_thread, NULL);
	while (up && !g_c17_locked) {
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
	}
	r = b ? ariel_direct_to_vram((uint64_t)(uintptr_t)b, 0x4000) : 9;
	if (up)
		pthread_join(th, NULL);
	expect("17c: a buffer handed over before the registration's lock keeps it in GTT", r, -1);
	g_finished = g_handed;
	r = b ? ariel_direct_to_vram((uint64_t)(uintptr_t)b, 0x4000) : 9;
	expect("17c: control: once it finished, the same buffer moves", r, 1);
}

static void case16(void)
{
	const uint64_t gtt_part = 7708 * MiB, unrounded = 0x332e30000ull, a = g_case16_align;
	g_gtt = 448 * MiB + gtt_part, g_vram = 128 * MiB + (unrounded - gtt_part);
	g_gtt_other = g_vram_other = 0;
	char what[160];
	const char *tag = a == 4 * MiB ? "16 (4 MiB)" : a == 32 * MiB ? "16 (32 MiB)" : "16 (512 MiB)";
	/* the seven blocks of the run, in order, all type 12: [0, 0x281c000), [0x2a00000, 0x2d04000),
	 * [0x2e00000, 0x32e00000), [0x32e00000, 0x4fe00000), [0x4fe00000, 0x6c200000),
	 * [0x6c200000, 0xa7a00000), [0xa7a00000, 0xada00000) */
	static const uint64_t blk[7][2] = {
		{ 0, 0x281c000 }, { 0x2a00000, 0x2d04000 }, { 0x2e00000, 0x32e00000 }, { 0x32e00000, 0x4fe00000 },
		{ 0x4fe00000, 0x6c200000 }, { 0x6c200000, 0xa7a00000 }, { 0xa7a00000, 0xada00000 },
	};
	int64_t o = -1;
	snprintf(what, sizeof what, "%s: block 1 (AllocateMainDirectMemory)", tag);
	expect(what, sceKernelAllocateMainDirectMemory(blk[0][1], 0, 12, &o), 0);
	expect(what, o, 0);
	int64_t told = (int64_t)sceKernelGetDirectMemorySize();
	snprintf(what, sizeof what, "%s: the told size 0x332e30000 rounded down to 512 MiB: 12,800 MiB", tag);
	expect(what, told, (long long)(12800 * MiB));
	for (int i = 1; i < 7; i++) {
		o = -1;
		snprintf(what, sizeof what, "%s: block %d [%#llx, %#llx) (alignment 2 MiB)", tag, i + 1,
			 (unsigned long long)blk[i][0], (unsigned long long)blk[i][1]);
		expect(what, sceKernelAllocateDirectMemory(0, told, blk[i][1] - blk[i][0], 2 * MiB, 12, &o), 0);
		expect(what, o, (long long)blk[i][0]);
	}
	int64_t rs = -1;
	size_t rl = 0;
	snprintf(what, sizeof what, "%s: Available(0, the size, 0)", tag);
	expect(what, sceKernelAvailableDirectMemorySize(0, told, 0, &rs, &rl), 0);
	snprintf(what, sizeof what, "%s: the largest free run starts at 0xada00000", tag);
	expect(what, rs, 0xada00000);
	snprintf(what, sizeof what, "%s: it runs to the told size's end", tag);
	expect(what, rs + (int64_t)rl, told);
	uint64_t len = rl & ~(a - 1), want = ((uint64_t)rs + a - 1) & ~(a - 1);
	o = -1;
	snprintf(what, sizeof what, "%s: the run, its length rounded down to the alignment, allocates with it", tag);
	expect(what, sceKernelAllocateDirectMemory(0, told, len, a, 12, &o), 0);
	snprintf(what, sizeof what, "%s: at the run's start aligned up", tag);
	expect(what, o, (long long)want);
	snprintf(what, sizeof what, "%s: its end within the told size", tag);
	expect(what, o >= 0 && (uint64_t)o + len <= (uint64_t)told, 1);
}
static void case16_4(void) { g_case16_align = 4 * MiB; case16(); }
static void case16_32(void) { g_case16_align = 32 * MiB; case16(); }
static void case16_512(void) { g_case16_align = 512 * MiB; case16(); }

static struct ariel_device g_dev;

/* 1. the told direct size and the memory init (a case group, main's g_groups); it leaves g_meminfo
 * as the children and the parent's sequence want it */
static void init_tests(void)
{
	/* 1. the told direct size (sdk/PROPOSAL-direct-memory-pool.md S4): min(13,824 MiB, GTT part +
	 * VRAM part) rounded down to 512 MiB (kernel_memory.c ARIEL_DIRECT_END_ALIGN); GTT part =
	 * min(GTT usable - used, MemAvailable - 512) - 448; VRAM part = VRAM usable - used - 128 */
	bool capped = true;
	uint64_t board = ariel_direct_size_of(6109 * MiB, 230 * MiB, 8183 * MiB, 27 * MiB, 9260 * MiB, &capped, NULL);
	expect("1: the board today: (8,156 vs 8,748 -> 8,156) - 448 + (6,109 - 230 - 128) = 13,459 MiB, rounded down to "
	       "512 MiB: 13,312 MiB", (long long)(board >> 20), 13312);
	expect("1: the board today: bounded by the board, not the cap", capped, 0);
	expect("1: the board today: a multiple of 512 MiB", (long long)(board & (512 * MiB - 1)), 0);
	uint64_t gp = 0, odd = ariel_direct_size_of(6109 * MiB, 230 * MiB + 0x4000, 8183 * MiB, 27 * MiB + 0x4000, 9260 * MiB,
						 NULL, &gp);
	expect("1: 16 KiB more used in each heap: 13,459 MiB less 128 KiB, the 512 MiB rounding decides: 13,312 MiB",
	       (long long)(odd >> 10), 13312 * 1024);
	expect("1: its GTT part rounded down to 64 KiB (the 512 MiB rounding not deciding): 7,708 MiB less 64 KiB",
	       (long long)(gp >> 10), 7708 * 1024 - 64);
	expect("1: its VRAM part, the size less the GTT part, a multiple of 64 KiB (the pool's granule)",
	       (long long)((odd - gp) & 0xffff), 0);
	ariel_direct_size_of(6109 * MiB, 230 * MiB, 8183 * MiB, 27 * MiB, 9260 * MiB, NULL, &gp);
	expect("1: the board today: GTT part 7,708 MiB (the rounding takes the VRAM part's: 5,751 -> 5,604)",
	       (long long)(gp >> 20), 7708);
	ariel_direct_size_of(477 * MiB, 240 * MiB, 14336 * MiB, 30 * MiB, 14700 * MiB, NULL, &gp);
	expect("1: the 512 MB carve-out: GTT part 14,700 - 512 - 448 = 13,740 MiB", (long long)(gp >> 20), 13740);
	ariel_direct_size_of(6109 * MiB, 230 * MiB, 16384 * MiB, 0, 0, &capped, &gp);
	expect("1: GTT alone above the cap: the GTT part no more than the size, 13,824 MiB", (long long)(gp >> 20), 13824);
	expect("1: GTT alone above the cap: capped", capped, 1);
	uint64_t small = ariel_direct_size_of(477 * MiB, 240 * MiB, 14336 * MiB, 30 * MiB, 14700 * MiB, &capped, NULL);
	expect("1: the 512 MB carve-out (VRAM 477/240, GTT 14,336/30, MemAvailable 14,700): the cap 13,824 MiB (27 x 512)",
	       (long long)(small >> 20), 13824);
	expect("1: the 512 MB carve-out: the cap bound it", capped, 1);
	expect("1: MemAvailable 4,000 below the GTT room: GTT part 4,000 - 512 - 448, VRAM part 5,751: 8,791 -> 8,704 MiB",
	       (long long)(ariel_direct_size_of(6109 * MiB, 230 * MiB, 8183 * MiB, 27 * MiB, 4000 * MiB, NULL, NULL) >> 20),
	       8704);
	expect("1: VRAM used beyond usable - reserve: VRAM part 0, no underflow: 8,156 - 448 -> 7,680 MiB",
	       (long long)(ariel_direct_size_of(1000 * MiB, 950 * MiB, 8183 * MiB, 27 * MiB, 9260 * MiB, NULL, NULL) >> 20),
	       7680);
	expect("1: VRAM used beyond usable: VRAM part 0, no underflow: 7,680 MiB",
	       (long long)(ariel_direct_size_of(1000 * MiB, 1200 * MiB, 8183 * MiB, 27 * MiB, 9260 * MiB, NULL, NULL) >> 20),
	       7680);
	expect("1: MemAvailable below the floor: GTT part 0, no underflow: 5,751 -> 5,632 MiB",
	       (long long)(ariel_direct_size_of(6109 * MiB, 230 * MiB, 8183 * MiB, 27 * MiB, 300 * MiB, NULL, NULL) >> 20), 5632);
	expect("1: MemAvailable not read: no bound, 13,459 -> 13,312 MiB",
	       (long long)(ariel_direct_size_of(6109 * MiB, 230 * MiB, 8183 * MiB, 27 * MiB, 0, NULL, NULL) >> 20), 13312);
	expect("1: less than 512 MiB on the board (GTT part 500, no VRAM part): 0",
	       (long long)ariel_direct_size_of(0, 0, 948 * MiB, 0, 0, NULL, NULL), 0);
	g_vram = 6119 * MiB, g_gtt = 12288 * MiB;
	g_meminfo = "MemTotal:       16000000 kB\nMemFree:         1000000 kB\nMemAvailable:    6291456 kB\n";
	expect("1: memory init", ariel_memory_init(&g_dev), 0);
	expect("1: init, GTT 12 GiB, 6 GiB available: the GTT part bounded, (6,144 - 512 - 448) + (6,119 - 128) = 11,175 "
	       "-> 10,752 MiB", (long long)(g_ariel.direct_size >> 20), 10752);
	g_meminfo = "MemTotal:       16000000 kB\nMemFree:         1000000 kB\n";
	expect("1: memory init with no MemAvailable line", ariel_memory_init(&g_dev), 0);
	expect("1: init, no MemAvailable: no bound, (12,288 - 448) + (6,119 - 128) capped at 13,824",
	       (long long)(g_ariel.direct_size >> 20), 13824);
	/* the pools below: MemAvailable far above every GTT here (deterministic, not the host's) */
	g_meminfo = MEMINFO_LARGE;
}

/* 16. title F's allocation at the told size's end, one alignment per child: its own pool */
static void case16_group(void)
{
	run_child("16 (4 MiB)", case16_4);
	run_child("16 (32 MiB)", case16_32);
	run_child("16 (512 MiB)", case16_512);
}

/* the parent's own cases, in one process: its pool made by case 2, then cases 2 to 13 in order, each
 * on the state the ones before left (case 11 reads case 7's 17,000 records) */
static void seq_tests(void)
{
	/* the parent's pool, made by case 2's allocation: GTT 2,048 MiB, VRAM 2,048 MiB */
	heaps(2048, 2048);

	/* 2. a direct map refused at its second piece leaves nothing */
	int64_t off2 = -1;
	expect("allocate 528 MiB across the pool's GTT/VRAM edge (two BO pieces)",
	       sceKernelAllocateDirectMemory((int64_t)((2048 - 264) * MiB), (int64_t)(4096 * MiB), 528 * MiB, 0, 0, &off2), 0);
	expect("the first allocation made the pool: two BOs", g_nbos, 2);
	expect("at 1,784 MiB", off2, (long long)((2048 - 264) * MiB));
	void *a2 = NULL;
	g_fail_map = 2;
	expect("map: the second piece refused", (unsigned)sceKernelMapDirectMemory(&a2, 528 * MiB, 0x33, 0, off2, 0),
	       SCE_ENOMEM);
	g_fail_map = 0;
	struct vq q;
	expect("no record left at the arena's start (VirtualQuery: nothing there)",
	       sceKernelVirtualQuery((void *)0x200000000ull, 0, &q, sizeof q) == 0, 0);
	expect("no host pages left", host_mapped(0x200000000ull), 0);
	expect("no GPU range left", gpu_mapped(0x200000000ull), 0);

	/* 4. munmap asks once, under the memory lock, whether the queued work names the range (B1), and
	 * waits for nothing (A1, timed in case 17a) (the map below lands at the arena's start) */
	int64_t off4 = -1;
	void *a4 = NULL;
	expect("allocate 16 KiB", sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &off4), 0);
	expect("map it", sceKernelMapDirectMemory(&a4, 0x4000, 0x33, 0, off4, 0), 0);
	unsigned calls = g_names_calls, unlocked = g_names_unlocked;
	expect("munmap", sceKernelMunmap(a4, 0x4000), 0);
	expect("munmap asked the queued work once", g_names_calls - calls, 1);
	expect("munmap asked it under the memory lock", g_names_unlocked - unlocked, 0);
	/* 4b. sceKernelMapDirectMemory2 (title D's call: type 12, prot 0xf2, alignment 0x4000) maps as
	 * sceKernelMapDirectMemory does */
	a4 = NULL;
	expect("MapDirectMemory2", sceKernelMapDirectMemory2(&a4, 0x4000, 12, 0xf2, 0, off4, 0x4000), 0);
	expect("it answers the arena's start", (uint64_t)(uintptr_t)a4, 0x200000000ull);
	expect("mapped for the CPU", host_mapped(0x200000000ull), 1);
	expect("mapped for the GPU", gpu_mapped(0x200000000ull), 1);
	expect("munmap", sceKernelMunmap(a4, 0x4000), 0);
	expect("unmapped", host_mapped(0x200000000ull) | gpu_mapped(0x200000000ull), 0);
	a4 = NULL;
	expect("map it again", sceKernelMapDirectMemory(&a4, 0x4000, 0x33, 0, off4, 0), 0);
	struct batch_map_entry be = { a4, 0, 0x4000, 0, 0, 0, 1 };
	int done = -1;
	calls = g_names_calls, unlocked = g_names_unlocked;
	expect("batch unmap", sceKernelBatchMap2(&be, 1, &done, 0), 0);
	expect("batch: one entry done", done, 1);
	expect("batch unmap asked the queued work once", g_names_calls - calls, 1);
	expect("batch: asked under the memory lock", g_names_unlocked - unlocked, 0);

	/* 3. a fixed map over a mapping in use replaces it (AnyPS5 DirectMemory.cpp:1144-1149, :1182) */
	int64_t offa = -1, offb = -1;
	void *va = (void *)0x300000000ull;
	expect("allocate block A", sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &offa), 0);
	expect("allocate block B", sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &offb), 0);
	expect("map A fixed", sceKernelMapDirectMemory(&va, 0x4000, 0x33, 0x10, offa, 0), 0);
	memset(va, 0x5a, 0x4000);
	/* control: the fake GPU VM refuses a second MAP over A's range, so a replacement that did not
	 * unmap A first cannot pass the checks below */
	expect("control: the fake GPU VM refuses a MAP over A", amdgpu_bo_va_op(NULL, 0, 0x4000, 0x300000000ull, 0,
										 AMDGPU_VA_OP_MAP), -EINVAL);
	/* 3a. no-overwrite over A: ENOMEM, A untouched */
	void *vb = (void *)0x300000000ull;
	expect("no-overwrite fixed map over A: ENOMEM", sceKernelMapDirectMemory(&vb, 0x4000, 0x33, 0x10 | 0x80, offb, 0),
	       (int)0x8002000c);
	expect("A still readable after the refusal", ((volatile uint8_t *)va)[0], 0x5a);
	/* 3b. the fixed map of B over A */
	calls = g_names_calls, unlocked = g_names_unlocked;
	vb = (void *)0x300000000ull;
	expect("fixed map of B over A", sceKernelMapDirectMemory(&vb, 0x4000, 0x33, 0x10, offb, 0), 0);
	expect("it answers A's address", (uint64_t)(uintptr_t)vb, 0x300000000ull);
	expect("it asked the queued work once, under the memory lock", g_names_calls - calls == 1 &&
	       g_names_unlocked == unlocked, 1);
	expect("the address now shows B's bytes", ((volatile uint8_t *)va)[0], 0);
	unsigned ranges = 0;
	for (unsigned i = 0; i < g_nvm; i++)
		ranges += g_vm[i].va < 0x300004000ull && 0x300000000ull < g_vm[i].va + g_vm[i].len;
	expect("one GPU range at the address", ranges, 1);
	((volatile uint8_t *)va)[0] = 0xb7;
	void *va2 = NULL;
	expect("A's direct memory is still allocated: map it elsewhere", sceKernelMapDirectMemory(&va2, 0x4000, 0x33, 0, offa, 0), 0);
	expect("A's bytes kept", va2 ? ((volatile uint8_t *)va2)[0] : -1, 0x5a);
	void *vb2 = NULL;
	expect("B mapped a second time", sceKernelMapDirectMemory(&vb2, 0x4000, 0x33, 0, offb, 0), 0);
	expect("the write through the replaced address reached B", vb2 ? ((volatile uint8_t *)vb2)[0] : -1, 0xb7);

	/* 3c. the title's sequence (2026-11-22): reserve, map a small block at the reservation's start
	 * by a hint, then a batch map, fixed, of a larger block over it */
	int64_t offc = -1, offd = -1;
	void *rv = (void *)0x400000000ull;
	expect("reserve 0x100000", sceKernelReserveVirtualRange(&rv, 0x100000, 0x10, 0), 0);
	expect("allocate block C (0x4000)", sceKernelAllocateMainDirectMemory(0x4000, 0, 0, &offc), 0);
	expect("allocate block D (0x10000)", sceKernelAllocateMainDirectMemory(0x10000, 0, 0, &offd), 0);
	void *vc = (void *)0x400000000ull;
	expect("map C by a hint at the reservation's start", sceKernelMapDirectMemory(&vc, 0x4000, 0x33, 0, offc, 0), 0);
	expect("the hint is placed in the reservation", (uint64_t)(uintptr_t)vc, 0x400000000ull);
	memset(vc, 0xc3, 0x4000);
	struct batch_map_entry bd = { (void *)0x400000000ull, (uint64_t)offd, 0x10000, 0x33, 0, 0, 0 };
	done = -1;
	expect("batch map of D, fixed, over C", sceKernelBatchMap2(&bd, 1, &done, 0x10), 0);
	expect("batch: one entry done", done, 1);
	expect("D's bytes at the address", ((volatile uint8_t *)0x400000000ull)[0x30], 0);
	((volatile uint8_t *)0x400000000ull)[0xc000] = 0xd4;   /* past C's old end: all of D is there */
	expect("the reservation's rest still has no access", host_mapped(0x400010000ull), 1);
	expect("the reservation's rest is not on the GPU", gpu_mapped(0x400010000ull), 0);
	/* a hint, not fixed, at a part already mapped is not placed there: D stays */
	void *vh = (void *)0x400000000ull;
	expect("map C again by a hint at the mapped part", sceKernelMapDirectMemory(&vh, 0x4000, 0x33, 0, offc, 0), 0);
	expect("the hint went elsewhere", (uint64_t)(uintptr_t)vh != 0x400000000ull, 1);
	expect("C's bytes kept", ((volatile uint8_t *)vh)[0], 0xc3);
	expect("D still at the address", ((volatile uint8_t *)0x400000000ull)[0xc000], 0xd4);

	/* 3d. a fixed map covering part of D's one piece: that part is replaced, D's rest stays */
	void *ve = (void *)0x400004000ull;
	expect("fixed map of C over a part of D", sceKernelMapDirectMemory(&ve, 0x4000, 0x33, 0x10, offc, 0), 0);
	expect("C's bytes at the part", ((volatile uint8_t *)0x400004000ull)[0], 0xc3);
	expect("D's page below still mapped (its bytes)", ((volatile uint8_t *)0x400000000ull)[0x30], 0);
	expect("D's pages above still mapped (its bytes)", ((volatile uint8_t *)0x400000000ull)[0xc000], 0xd4);
	expect("the GPU has D below, C at the part, D above",
	       gpu_mapped(0x400000000ull) + gpu_mapped(0x400004000ull) + gpu_mapped(0x400008000ull), 3);

	/* 5. cuts. 5a: block E (0x80000) mapped fixed inside a reservation, as the title's allocator */
	int64_t offe = -1;
	void *re = (void *)0x500000000ull, *vE = (void *)0x500000000ull;
	expect("reserve 0x100000 for E", sceKernelReserveVirtualRange(&re, 0x100000, 0x10, 0), 0);
	expect("allocate block E (0x80000)", sceKernelAllocateMainDirectMemory(0x80000, 0, 0, &offe), 0);
	expect("map E fixed in the reservation", sceKernelMapDirectMemory(&vE, 0x80000, 0x33, 0x10, offe, 0), 0);
	mark(vE, 0x80000, 0x10);
	/* control: the fake GPU VM refuses an UNMAP of a part of E's mapping, so code that unmapped
	 * the part as if it were a whole mapping cannot pass (it stops: "the GPU VM refused") */
	expect("control: the fake GPU VM refuses an UNMAP of a part", amdgpu_bo_va_op(NULL, 0, 0x10000, 0x500030000ull, 0,
										       AMDGPU_VA_OP_UNMAP), -ENOENT);
	/* 5b. the title gives a 64 KiB page back: a fixed reservation over it ... */
	void *rp = (void *)0x500030000ull;
	expect("fixed reservation of 0x10000 inside E's mapping", sceKernelReserveVirtualRange(&rp, 0x10000, 0x10, 0), 0);
	expect("the page is off the GPU", gpu_mapped(0x500030000ull) + gpu_mapped(0x50003c000ull), 0);
	expect("E below and above it is on the GPU", gpu_mapped(0x50002c000ull) + gpu_mapped(0x500040000ull), 2);
	expect("the page has no access on the host", host_prot(0x500030000ull), '-');
	expect("E's 12 pages below keep their bytes", marked(vE, 0, 0x30000, 0x10), 12);
	expect("E's 16 pages above keep their bytes", marked(vE, 0x40000, 0x80000, 0x10), 16);
	expect("VirtualQuery below", sceKernelVirtualQuery((void *)0x500004000ull, 0, &q, sizeof q), 0);
	expect("below: start", (long long)q.start, 0x500000000ll);
	expect("below: end", (long long)q.end, 0x500030000ll);
	expect("below: offset", (long long)q.offset, offe);
	expect("VirtualQuery above", sceKernelVirtualQuery((void *)0x500044000ull, 0, &q, sizeof q), 0);
	expect("above: start", (long long)q.start, 0x500040000ll);
	expect("above: end", (long long)q.end, 0x500080000ll);
	expect("above: offset", (long long)q.offset, offe + 0x40000);
	/* ... 5c. then the release of its direct memory, part of the allocation */
	unsigned frees = g_frees;
	expect("checked release of the page", sceKernelCheckedReleaseDirectMemory(offe + 0x30000, 0x10000), 0);
	expect("no BO freed (the pool keeps its BOs)", g_frees - frees, 0);
	struct dq dq;
	expect("DirectMemoryQuery below", sceKernelDirectMemoryQuery(offe, 0, &dq, sizeof dq), 0);
	expect("below: the block ends at the page", dq.end, offe + 0x30000);
	expect("DirectMemoryQuery at the page: nothing", (unsigned)sceKernelDirectMemoryQuery(offe + 0x30000, 0, &dq, sizeof dq),
	       0x8002000d);
	expect("DirectMemoryQuery above", sceKernelDirectMemoryQuery(offe + 0x44000, 0, &dq, sizeof dq), 0);
	expect("above: the block starts after the page", dq.start, offe + 0x40000);
	expect("above: the block's end", dq.end, offe + 0x80000);
	expect("a second checked release of the page: ENOENT", (unsigned)sceKernelCheckedReleaseDirectMemory(offe + 0x30000, 0x10000),
	       0x80020002);
	int64_t offn = -1;
	void *vn = (void *)0x500030000ull;
	unsigned nbos5 = g_nbos;
	expect("allocate 0x10000 again", sceKernelAllocateMainDirectMemory(0x10000, 0, 0, &offn), 0);
	expect("first fit gives the page's offsets back", offn, offe + 0x30000);
	expect("no BO made for it (the pool backs it)", g_nbos - nbos5, 0);
	expect("map it fixed at the page", sceKernelMapDirectMemory(&vn, 0x10000, 0x33, 0x10, offn, 0), 0);
	expect("the new block's bytes are zero (a reused page is cleared, case 10g)", ((volatile uint8_t *)vn)[0], 0);
	memset(vn, 0xee, 0x10000);
	expect("E below untouched by the new block", marked(vE, 0, 0x30000, 0x10), 12);
	expect("E above untouched by the new block", marked(vE, 0x40000, 0x80000, 0x10), 16);
	expect("all of the range is on the GPU again", gpu_mapped(0x50002c000ull) + gpu_mapped(0x500030000ull) +
	       gpu_mapped(0x500040000ull), 3);

	/* 5d. a release of pages in the middle of a mapped allocation: their view goes, the rest stays;
	 * the BO is freed with the last part */
	int64_t offf = -1;
	void *vf = NULL;
	expect("allocate block F (0x40000)", sceKernelAllocateMainDirectMemory(0x40000, 0, 0, &offf), 0);
	expect("map F", sceKernelMapDirectMemory(&vf, 0x40000, 0x33, 0, offf, 0), 0);
	uint64_t f = (uint64_t)(uintptr_t)vf;
	mark(vf, 0x40000, 0x60);
	frees = g_frees;
	expect("release F's pages 4..7", sceKernelReleaseDirectMemory(offf + 0x10000, 0x10000), 0);
	expect("their view left the host", host_prot(f + 0x10000) + host_prot(f + 0x1c000), 0);
	expect("their view left the GPU", gpu_mapped(f + 0x10000) + gpu_mapped(f + 0x1c000), 0);
	expect("F's views below and above are on the GPU", gpu_mapped(f + 0xc000) + gpu_mapped(f + 0x20000), 2);
	expect("F below keeps its bytes", marked(vf, 0, 0x10000, 0x60), 4);
	expect("F above keeps its bytes", marked(vf, 0x20000, 0x40000, 0x60), 8);
	expect("VirtualQuery F above", sceKernelVirtualQuery((void *)(uintptr_t)(f + 0x24000), 0, &q, sizeof q), 0);
	expect("F above: start", (long long)q.start, (long long)(f + 0x20000));
	expect("F above: offset", (long long)q.offset, offf + 0x20000);
	expect("no BO freed", g_frees - frees, 0);
	expect("release all of F's range (the free pages skipped)", sceKernelReleaseDirectMemory(offf, 0x40000), 0);
	expect("no BO freed with its last part either (the pool keeps its BOs)", g_frees - frees, 0);
	expect("no view of F left on the host", host_prot(f) + host_prot(f + 0x20000), 0);
	expect("no view of F left on the GPU", gpu_mapped(f) + gpu_mapped(f + 0x20000), 0);

	/* 5e. sceKernelMunmap of a page inside a mapping, then of the whole range */
	int64_t offg = -1;
	void *vg = NULL;
	expect("allocate block G (0x40000)", sceKernelAllocateMainDirectMemory(0x40000, 0, 0, &offg), 0);
	expect("map G", sceKernelMapDirectMemory(&vg, 0x40000, 0x33, 0, offg, 0), 0);
	uint64_t g = (uint64_t)(uintptr_t)vg;
	mark(vg, 0x40000, 0x90);
	expect("munmap G's second page", sceKernelMunmap((void *)(uintptr_t)(g + 0x4000), 0x4000), 0);
	expect("the page left the host and the GPU", host_prot(g + 0x4000) + gpu_mapped(g + 0x4000), 0);
	expect("G's first page and its rest are on the GPU", gpu_mapped(g) + gpu_mapped(g + 0x8000), 2);
	expect("G's first page keeps its bytes", marked(vg, 0, 0x4000, 0x90), 1);
	expect("G's rest keeps its bytes", marked(vg, 0x8000, 0x40000, 0x90), 14);
	expect("munmap all of G's range", sceKernelMunmap(vg, 0x40000), 0);
	expect("nothing of G left on the host or the GPU", host_prot(g) + host_prot(g + 0x8000) + gpu_mapped(g) +
	       gpu_mapped(g + 0x8000), 0);
	void *vg2 = NULL;
	expect("G's direct memory is still allocated: map it again", sceKernelMapDirectMemory(&vg2, 0x40000, 0x33, 0, offg, 0), 0);
	expect("G's bytes kept, the unmapped page's too", vg2 ? marked(vg2, 0, 0x40000, 0x90) : 0, 16);

	/* 5f. a flexible mapping is not cut: stopped by name */
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		void *vx = NULL;
		int r = sceKernelMapNamedFlexibleMemory(&vx, 0x8000, 0x33, 0, "flex");
		if (r) {
			printf("[child] the flexible map answered %#x\n", (unsigned)r);
			fflush(stdout);
			_exit(1);
		}
		r = sceKernelMunmap((char *)vx + 0x4000, 0x4000);
		printf("[child] the munmap of half a flexible mapping answered %#x\n", (unsigned)r);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	expect("munmap crossing a flexible mapping's edge: the run stops by name (exit 7)", WIFEXITED(st) ? WEXITSTATUS(st) : -1, 7);

	/* 6. a map that starts inside a BO (title D's second batch map, 2026-11-22). Control: the
	 * fake's fd refuses such an offset, as the board's DRM fd does */
	int64_t offh = -1;
	void *vh0 = NULL;
	expect("allocate block H (0x40000)", sceKernelAllocateMainDirectMemory(0x40000, 0, 0, &offh), 0);
	expect("map all of H", sceKernelMapDirectMemory(&vh0, 0x40000, 0x33, 0, offh, 0), 0);
	mark(vh0, 0x40000, 0x30);
	unsigned refused = g_mmap_refused;
	expect("control: the fd refuses a map from inside H's BO",
	       mmap(NULL, 0x4000, PROT_READ, MAP_SHARED, g_fd, (off_t)(g_bos[g_nbos - 1].off + 0x10000)) == MAP_FAILED, 1);
	expect("control: counted", g_mmap_refused - refused, 1);
	refused = g_mmap_refused;
	unsigned vmas = fd_vmas();
	/* 6a. placed by Ariel (nothing may be replaced) */
	void *vh1 = NULL;
	expect("map H's pages 4..7 at an address Ariel picks", sceKernelMapDirectMemory(&vh1, 0x10000, 0x33, 0, offh + 0x10000, 0), 0);
	expect("they show the bytes of pages 4..7", vh1 ? marked((uint8_t *)vh1 - 0x10000, 0x10000, 0x20000, 0x30) : 0, 4);
	if (vh1)
		((volatile uint8_t *)vh1)[8] = 0x77;
	expect("a write through the part reaches H", ((volatile uint8_t *)vh0)[0x10008], 0x77);
	expect("the part is on the GPU", vh1 ? gpu_mapped((uint64_t)(uintptr_t)vh1) : 0, 1);
	expect("the host has one more mapping of the fd: the part (the head it was moved from is gone)", fd_vmas() - vmas, 1);
	/* 6b. fixed inside a reservation (the reservation's pages are replaced), the title's form */
	void *vh2 = (void *)0x500090000ull;
	struct batch_map_entry bh = { vh2, (uint64_t)offh + 0x20000, 0x20000, 0x33, 0, 0, 0 };
	done = -1;
	int r6 = sceKernelBatchMap2(&bh, 1, &done, 0x10);
	expect("batch map of H's upper half, fixed in the reservation", r6, 0);
	expect("batch: one entry done", done, 1);
	expect("it shows the bytes of pages 8..15", r6 ? 0 : marked((uint8_t *)vh2 - 0x20000, 0x20000, 0x40000, 0x30), 8);
	expect("the reservation's page above it still has no access", host_prot(0x5000b0000ull), '-');
	/* 6c. fixed without no-overwrite at a free address, and no-overwrite over it */
	void *vh3 = (void *)0x600000000ull;
	r6 = sceKernelMapDirectMemory(&vh3, 0x4000, 0x33, 0x10, offh + 0x3c000, 0);
	expect("fixed map of H's last page at a free address", r6, 0);
	expect("it shows page 15", r6 ? -1 : ((volatile uint8_t *)vh3)[0], 0x30 + 15);
	void *vh4 = (void *)0x600000000ull;
	expect("no-overwrite fixed map over it: ENOMEM", (unsigned)sceKernelMapDirectMemory(&vh4, 0x4000, 0x33, 0x10 | 0x80, offh + 0x10000, 0),
	       SCE_ENOMEM);
	expect("page 15 still there", r6 ? -1 : ((volatile uint8_t *)vh3)[0], 0x30 + 15);
	expect("Ariel asked the fd for no map from inside a BO", g_mmap_refused - refused, 0);

	/* 7. more records than the tables of 16,384 held: 17,000 views of one page, then 17,000
	 * allocations of one page. The loops stop at the first refusal, so a full table costs the
	 * count checks and the ones after them. */
	enum { MANY = 17000 };
	int64_t offm = -1;
	expect("allocate one page for the views", sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &offm), 0);
	/* the lines of these 51,000 calls are not kept, but for each thousandth map and a refusal */
	fflush(stdout);
	int out7 = dup(1), null7 = open("/dev/null", O_WRONLY);
	bool quiet7 = out7 >= 0 && null7 >= 0;
	unsigned nviews = 0;
	int rm = 0;
	vmas = fd_vmas();
	for (; nviews < MANY && !rm; nviews += !rm) {
		void *v = (void *)(uintptr_t)(0x700000000ull + nviews * 0x4000ull);
		if (quiet7 && nviews % 1000 < 2)
			fflush(stdout), dup2(nviews % 1000 ? null7 : out7, 1);
		rm = sceKernelMapDirectMemory(&v, 0x4000, 0xf2, 0x10, offm, 0);
		if (rm && quiet7) {         /* the refusal's own line was lost: the call again, shown */
			fflush(stdout), dup2(out7, 1);
			sceKernelMapDirectMemory(&v, 0x4000, 0xf2, 0x10, offm, 0);
		}
	}
	if (quiet7)
		fflush(stdout), dup2(out7, 1);
	expect("17,000 views of the page mapped", nviews, MANY);
	expect("the map that stopped the loop, if any", (unsigned)rm, 0);
	expect("the host holds that many more mappings of the fd", fd_vmas() - vmas, MANY);
	*(volatile uint8_t *)(uintptr_t)0x700000000ull = 0xa7;
	expect("the last view shows a write through the first",
	       nviews == MANY ? *(volatile uint8_t *)(uintptr_t)(0x700000000ull + (MANY - 1) * 0x4000ull) : -1, 0xa7);
	expect("the last view is on the GPU", gpu_mapped(0x700000000ull + (MANY - 1) * 0x4000ull), 1);
	/* 11. the lookups by address over these 17,000 records (map_at, title D's menu, run p1
	 * 2026-11-25): the submission's check of a range, a range past them, then a munmap in the middle
	 * (a record removed from the VA tree; before S4 the index's idx went stale here) and the same
	 * page mapped again (a new record; before S4 not yet in the index). Controls: KMR_MUTATION 4
	 * (test_kmem_m1, no end check: an address in no record answers the record above it, the
	 * unmapped page the view after it) and 5 (test_kmem_m2, an in-order walk: the 20 checks take seconds) fail here. */
	{
		const uint64_t v0 = 0x700000000ull, vend = v0 + MANY * 0x4000ull;
		expect("11: the first view is GPU-visible direct memory", ariel_gpu_range(v0, 0x4000), 1);
		expect("11: the last view too", ariel_gpu_range(vend - 0x4000, 0x4000), 1);
		expect("11: the 17,000 views as one range", ariel_gpu_range(v0, vend - v0), 1);
		expect("11: the page after them is not", ariel_gpu_range(vend, 0x4000), 0);
		expect("11: a range running past them is not", ariel_gpu_range(vend - 0x4000, 0x8000), 0);
		/* the cost: 20 checks of the whole range, 17,000 lookups each; a scan of the records for
		 * each lookup is 17,000 x 8,500 comparisons on average per check (~10^8): seconds */
		struct timespec t0, t1;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		int all = 0;
		for (int r = 0; r < 20; r++)
			all += ariel_gpu_range(v0, vend - v0);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		long long us = (t1.tv_sec - t0.tv_sec) * 1000000ll + (t1.tv_nsec - t0.tv_nsec) / 1000;
		printf("[info] 11: 20 checks of the 17,000 views: %lld us\n", us);
		expect("11: each of them answered 1", all, 20);
		expect("11: 20 checks of the 17,000 views under 1 s (a scan per lookup: seconds)", us < 1000000, 1);
		const uint64_t mid = v0 + 100 * 0x4000ull;
		expect("11: munmap of the 101st view", sceKernelMunmap((void *)(uintptr_t)mid, 0x4000), 0);
		expect("11: the unmapped page is not GPU-visible", ariel_gpu_range(mid, 0x4000), 0);
		expect("11: the view after it still is", ariel_gpu_range(mid + 0x4000, 0x4000), 1);
		expect("11: the last view still is", ariel_gpu_range(vend - 0x4000, 0x4000), 1);
		expect("11: the range across the hole is not", ariel_gpu_range(v0, vend - v0), 0);
		amdgpu_bo_handle b11 = NULL;
		uint64_t o11 = 1;
		expect("11: the view after the hole has its BO", ariel_direct_bo_at(mid + 0x4000, 0x4000, &b11, &o11), 0);
		expect("11: a BO", b11 != NULL, 1);
		void *again = (void *)(uintptr_t)mid;
		expect("11: the page mapped there again", sceKernelMapDirectMemory(&again, 0x4000, 0xf2, 0x10, offm, 0), 0);
		expect("11: it is GPU-visible", ariel_gpu_range(mid, 0x4000), 1);
		expect("11: the 17,000 views are one range again", ariel_gpu_range(v0, vend - v0), 1);
		amdgpu_bo_handle b11b = NULL;
		uint64_t o11b = 2;
		expect("11: the new view has the same BO", ariel_direct_bo_at(mid, 0x4000, &b11b, &o11b), 0);
		expect("11: and offset as its neighbour", b11b == b11 && o11b == o11, 1);
	}
	expect("one munmap of the whole range", sceKernelMunmap((void *)(uintptr_t)0x700000000ull, MANY * 0x4000ull), 0);
	expect("no view left on the host", fd_vmas() - vmas, 0);
	expect("no view left on the GPU", gpu_mapped(0x700000000ull) | gpu_mapped(0x700000000ull + (MANY - 1) * 0x4000ull), 0);
	static int64_t offs[MANY];
	unsigned nalloc = 0;
	int ra = 0;
	if (quiet7)
		fflush(stdout), dup2(null7, 1);
	for (; nalloc < MANY && !ra; nalloc += !ra)
		ra = sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &offs[nalloc]);
	if (quiet7)
		fflush(stdout), dup2(out7, 1);
	if (ra)                         /* the refusal's line again, shown */
		sceKernelAllocateMainDirectMemory(0x4000, 0, 12, &offs[nalloc]);
	expect("17,000 allocations of one page", nalloc, MANY);
	expect("the allocation that stopped the loop, if any", (unsigned)ra, 0);
	struct dq dm = { 0 };
	expect("the last allocation answers a query", nalloc == MANY ? sceKernelDirectMemoryQuery(offs[MANY - 1], 0, &dm, sizeof dm) : -1, 0);
	expect("as one page", dm.end - dm.start, 0x4000);
	unsigned nrel = 0;
	if (quiet7)
		fflush(stdout), dup2(null7, 1);
	for (unsigned i = 0; i < nalloc; i++)
		nrel += !sceKernelCheckedReleaseDirectMemory(offs[i], 0x4000);
	if (quiet7)
		fflush(stdout), dup2(out7, 1), close(out7), close(null7);
	expect("each released", nrel, MANY);

	/* 9. mprotect: a host EACCES is EACCES 13, other refusals EINVAL 22 */
	{
		char path9[] = "/tmp/ariel-kmem-XXXXXX";
		int w9 = mkstemp(path9);
		long hp = sysconf(_SC_PAGESIZE);
		expect("9: a one-page file", w9 >= 0 && !ftruncate(w9, hp), 1);
		int r9 = open(path9, O_RDONLY);
		void *m9 = mmap(NULL, (size_t)hp, PROT_READ, MAP_SHARED, r9, 0);
		expect("9: mapped shared from a read-only descriptor", m9 != MAP_FAILED, 1);
		ariel_thread()->errno_bsd = 0;
		expect("9: mprotect read+write refused", ariel_mprotect(m9, (size_t)hp, 0x3), -1);
		expect("9: errno EACCES 13 (FreeBSD kern_mprotect: KERN_PROTECTION_FAILURE)", ariel_thread()->errno_bsd, 13);
		/* control: the input really is a host EACCES, and sceKernelMprotect's own code is EINVAL:
		 * an mprotect that passed that code on (the defect) fails the errno check above */
		errno = 0;
		expect("9: control: the host refuses with EACCES itself",
		       mprotect(m9, (size_t)hp, PROT_READ | PROT_WRITE) == -1 && errno == EACCES, 1);
		expect("9: control: sceKernelMprotect's code is EINVAL",
		       (unsigned)sceKernelMprotect(m9, (size_t)hp, 0x3), 0x80020016u);
		expect("9: read only is accepted", ariel_mprotect(m9, (size_t)hp, 0x1), 0);
		munmap(m9, (size_t)hp);
		ariel_thread()->errno_bsd = 0;
		expect("9: an unmapped range refused", ariel_mprotect(m9, (size_t)hp, 0x3), -1);
		expect("9: errno EINVAL 22 (a host ENOMEM)", ariel_thread()->errno_bsd, 22);
		expect("9: a null address EINVAL", ariel_mprotect(NULL, (size_t)hp, 0x1) == -1 &&
		       ariel_thread()->errno_bsd == 22, 1);
		expect("9: length 0 is 0", ariel_mprotect(m9, 0, 0x3), 0);
		close(r9), close(w9);
		unlink(path9);
	}

	/* 12. the quarantine of a removed flexible mapping (sdk/PROPOSAL-vm-unmap-sync/proposal.md,
	 * "Safety"): removed while a buffer handed over before it is pending, its userptr BO is freed
	 * first, then its host pages move to the quarantine, the title's address free at once; released
	 * when that buffer finishes. Controls (make check): test_kmem_m3 unmaps the pages as before,
	 * test_kmem_m4 moves them before freeing the BO; each must fail here. */
	{
		uint64_t qva[4] = { 0 }, qlen[4] = { 0 };
		void *f = NULL;
		expect("12: a flexible map with GPU bits (a userptr BO)",
		       sceKernelMapNamedFlexibleMemory(&f, 0x8000, 0x33, 0, "q12"), 0);
		uint64_t fva = (uint64_t)(uintptr_t)f;
		memset(f, 0x5a, 0x8000);
		g_handed = 1, g_finished = 0;           /* a buffer handed over, not finished */
		g_watch_va = fva, g_watch_at_free = -1;
		unsigned frees = g_frees;
		void *r = f;
		expect("12a: a fixed reservation over it (reserve_over: no wait for the GPU)",
		       sceKernelReserveVirtualRange(&r, 0x8000, 0x10, 0), 0);
		g_watch_va = 0;
		expect("12a: its userptr BO freed", g_frees - frees, 1);
		expect("12a: the BO freed while its pages were still at the title's address (the BO first, then the move)",
		       g_watch_at_free, 1);
		unsigned nq = ariel_direct_quarantined(qva, qlen, 4);
		expect("12a: one range quarantined", nq, 1);
		expect("12a: of the mapping's size", (long long)qlen[0], 0x8000);
		expect("12a: the quarantine readable", nq ? host_prot(qva[0]) : 0, 'r');
		expect("12a: the bytes written before the removal are there", nq ? all_bytes(qva[0], 0x8000, 0x5a) : 0, 1);
		expect("12a: the title's address holds the reservation only (PROT_NONE)", host_prot(fva), '-');
		void *g = (void *)(uintptr_t)fva;
		expect("12a: a flexible map at the same address at once",
		       sceKernelMapNamedFlexibleMemory(&g, 0x8000, 0x33, 0x10, "q12b"), 0);
		expect("12a: at that address", (long long)(uintptr_t)g, (long long)fva);
		bool there = g == (void *)(uintptr_t)fva;
		expect("12a: the new mapping zeroed", there ? all_bytes(fva, 0x8000, 0) : 0, 1);
		if (there)
			memset(g, 0x6b, 0x8000);
		expect("12a: the quarantine unchanged by the new mapping's writes", nq ? all_bytes(qva[0], 0x8000, 0x5a) : 0, 1);
		/* 12b. the buffer finishes: the worker's call releases the range */
		g_finished = 1;
		ariel_direct_quarantine_drain();
		expect("12b: released once the buffer finished", ariel_direct_quarantined(qva + 1, qlen + 1, 3), 0);
		expect("12b: its pages gone, the reservation PROT_NONE again", nq ? host_prot(qva[0]) : 0, '-');
		/* 12c. a munmap while a buffer is pending; drained by the next removal, which has nothing
		 * pending and quarantines nothing */
		g_handed = 2;
		qlen[0] = 0;
		expect("12c: munmap of the new mapping while a buffer is pending", sceKernelMunmap(g, 0x8000), 0);
		expect("12c: quarantined", ariel_direct_quarantined(qva, qlen, 4), 1);
		expect("12c: the title's address unmapped", host_mapped(fva), 0);
		expect("12c: the new mapping's bytes there", qlen[0] == 0x8000 ? all_bytes(qva[0], 0x8000, 0x6b) : 0, 1);
		g_finished = 2;
		void *h = NULL;
		expect("12c: another flexible map", sceKernelMapNamedFlexibleMemory(&h, 0x4000, 0x33, 0, "q12c"), 0);
		expect("12c: its munmap, nothing pending", sceKernelMunmap(h, 0x4000), 0);
		expect("12c: the earlier range released at that removal, nothing new quarantined",
		       ariel_direct_quarantined(qva + 1, qlen + 1, 3), 0);
		expect("12c: that removal unmapped its own pages", h ? host_mapped((uint64_t)(uintptr_t)h) : 1, 0);
	}

	/* 13. title F's sceKernelMapFlexibleMemory and sceKernelReleaseFlexibleMemory
	 * (libkernel-spec/memory-map.md), then two defective stand-ins that must show faults */
	expect("13: Ariel's map and release", flex13(sceKernelMapFlexibleMemory, sceKernelReleaseFlexibleMemory), 0);
	int c1 = flex13(map_keeps_8000_named, sceKernelReleaseFlexibleMemory);
	int c2 = flex13(sceKernelMapFlexibleMemory, release_unmaps);
	printf("[control] 13: the map keeping 0x8000: %d faults (want 1); the release "
	       "that unmaps: %d faults (want 5)\n", c1, c2);
	expect("13: control: the map keeping 0x8000 shows 1 fault", c1, 1);
	expect("13: control: the release that unmaps shows 5 faults", c2, 5);
}

/* the case groups, in the order a full run takes them: init (case 1), each child case of 10, 13, 14,
 * 15, 16 (its three children) and 17 by its name, then seq (the parent's cases 2 to 13). A run with
 * arguments (names, each its own argument or a comma list) takes only those, still in this order, so
 * a control runs the groups its checks read and those whose state they need, not the whole test
 * (system/Makefile, check-kmem, CASE_ONLY); each group run prints "[case] <name> ran", which the
 * Makefile counts; an unknown name answers 2 before any case runs */
static const struct {
	const char *name;
	void (*child)(void);    /* a child case: run_child(name, child) */
	void (*run)(void);      /* else run in the parent */
} g_groups[] = {
	{ "init", NULL, init_tests },
	/* 10. the pool, each part in a child that makes its own */
	{ "10a", case10a, NULL },
	{ "10b", case10b, NULL },
	{ "10c", case10c, NULL },
	{ "10d", case10d, NULL },
	{ "10e", case10e, NULL },
	{ "10f", case10f, NULL },
	{ "10g", case10g, NULL },
	{ "10k", case10k, NULL },
	{ "10l", case10l, NULL },
	{ "10h", case10h, NULL },
	{ "10i", case10i, NULL },
	{ "10j", case10j, NULL },
	/* 13. the memory log's rule and the overlay loop, each in a child: its own log counters */
	{ "13a", case13a, NULL },
	{ "13b", case13b, NULL },
	{ "13w", case13w, NULL },
	{ "13t", case13t, NULL },
	{ "13x", case13x, NULL },
	{ "13o", case13o, NULL },
	{ "13p", case13p, NULL },
	{ "13s", case13s, NULL },
	{ "13r", case13r, NULL },
	{ "13d", case13d, NULL },
	/* 14. the allocations' tree, the block side through the real calls, in a child: its own pool */
	{ "14", case14, NULL },
	/* 15. a fixed map inside a reservation over a mapping, and the names' lifetime, in a child */
	{ "15", case15, NULL },
	{ "16", NULL, case16_group },
	/* 17. no wait before a change of the title's memory (Amendment 1: A1, B1, C1) */
	{ "17a", case17a, NULL },
	{ "17b", case17b, NULL },
	{ "17c", case17c, NULL },
	{ "17d", case17d, NULL },
	/* 18. the clean-room rewrite's checks (research/clean-room/kernel_direct.md section 5), in a child */
	{ "18", case18, NULL },
	{ "seq", NULL, seq_tests },
};
#define N_GROUPS (sizeof g_groups / sizeof g_groups[0])

static bool g_take[N_GROUPS];

static int select_groups(int argc, char **argv)
{
	for (unsigned g = 0; g < N_GROUPS; g++)
		g_take[g] = argc < 2;
	for (int a = 1; a < argc; a++) {
		char list[256];
		snprintf(list, sizeof list, "%s", argv[a]);
		for (char *save = NULL, *name = strtok_r(list, ",", &save); name; name = strtok_r(NULL, ",", &save)) {
			unsigned g = 0;
			while (g < N_GROUPS && strcmp(g_groups[g].name, name))
				g++;
			if (g == N_GROUPS) {
				printf("[bad] case group \"%s\": no such group\n", name);
				return -1;
			}
			g_take[g] = true;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (select_groups(argc, argv))
		return 2;
	g_dev.dev = (amdgpu_device_handle)(void *)&g_dev;
	g_ariel.dev = &g_dev;
	g_fd = memfd_create("test_kmem", 0);
	if (g_fd < 0) {
		printf("[error] memfd_create\n");
		return 1;
	}
	/* the children's counts, read by run_child */
	g_shared = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	for (unsigned g = 0; g < N_GROUPS; g++) {
		if (!g_take[g])
			continue;
		if (g_groups[g].child)
			run_child(g_groups[g].name, g_groups[g].child);
		else
			g_groups[g].run();
		printf("[case] %s ran\n", g_groups[g].name);
	}

	printf("[kmem] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}
