// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: memory (research/libkernel-spec/memory.md; written in call order).
 *
 * The model (sdk/PROPOSAL-title-loader.md option 4A, amended 2026-11-07 in docs/DECISIONS.md):
 * direct memory is amdgpu BOs mapped at the same address for the CPU and the GPU
 * (tests/loader/README/steps-1-3.md step 1); a flexible mapping whose protection has the GPU bits (0x10 / 0x20) is
 * GPU-visible at the same address too (a userptr BO), as both references make it (AnyPS5 6c1efc7
 * DirectMemory.cpp:1188-1189, 1218-1219; Kyty 4733b7e Memory.cpp:443-447, 474-477).
 *
 * The direct-memory size told to the title (the author's option A, 2026-11-24,
 * sdk/PROPOSAL-direct-memory-pool.md S4; it replaces the 2026-11-07 formula, VRAM usable + GTT
 * usable - the flexible budget - a 1 GiB Ariel reserve): the console's figure, bounded by what the
 * board can back at start, read from the kernel rather than reserved by a guess:
 *   direct = min(13,824 MiB, GTT part + VRAM part) rounded down to 512 MiB, each part to 64 KiB
 *   GTT part  = min(gtt.usable_heap_size - gtt.heap_usage, MemAvailable - the RAM floor) - the flexible budget
 *   VRAM part = vram.usable_heap_size - vram.heap_usage - the display reserve
 * each part clamped at 0. GTT pages, the flexible maps and the title's process all come from the
 * host's RAM, so the GTT part is bounded by what the host can still give (/proc/meminfo
 * MemAvailable at start; linux Documentation/filesystems/proc.rst: an estimate of the memory
 * available for starting new applications without swapping) less the RAM floor (process.h); a GTT
 * ceiling above it (ttm.pages_limit raised) would let a title allocate backing the host cannot
 * hold. MemAvailable not readable: no such bound.
 * Told == backed (2026-11-25): ariel_memory_init computes a provisional figure at start; the pool
 * (kernel_direct.c), made before the title's code runs (ariel-run) or at the first direct call,
 * computes the size again with the same function from the figures of that moment (the images'
 * GTT BOs made in between counted), backs exactly that, and sets the size the title is told.
 * The flexible budget defaults to 448 MiB (AnyPS5 Export.cpp:48-59, from param.json
 * kernel.flexibleMemorySize; Kyty Memory.cpp:80). The parts are rounded down to the pool's 64 KiB
 * granule (ARIEL_DIRECT_ALIGN, process.h), a multiple of the PS5's 16 KiB page
 * (libkernel-spec/memory-model.md, "Cross-cutting facts"), so the pool backs the told size exactly.
 * The told size itself is rounded down to 512 MiB (ARIEL_DIRECT_END_ALIGN), the largest power of
 * two dividing the console's 13,824 MiB (27 x 512 MiB): when the end E is a multiple of a, E -
 * align_up(s, a) == align_down(E - s, a), so a title that asks for the largest free run, rounds its
 * length down to a and allocates it with alignment a always fits, as on the console, for every
 * power of two a up to 512 MiB (title F, 2026-12-05: a board-bounded 13,102 MiB + 192 KiB broke
 * that at a = 4 MiB, ENOMEM). The GTT part stays min(GTT part, size): the VRAM part shrinks first.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ariel/device.h"
#include "process.h"

#define FLEXIBLE_DEFAULT        (448ull << 20)
/* the PS5's direct memory, 13,824 MiB (AnyPS5 6c1efc7 DirectMemory.hpp:10-11; level 3) */
#define PS5_DIRECT              (13824ull << 20)
/* the told size's end alignment: 512 MiB, the largest power of two dividing PS5_DIRECT (13,824 MiB
 * = 27 x 512 MiB), so the console's end and Ariel's are multiples of the same alignments */
#define ARIEL_DIRECT_END_ALIGN  (512ull << 20)
_Static_assert(PS5_DIRECT % ARIEL_DIRECT_END_ALIGN == 0, "the PS5's direct size is a multiple of the end alignment");
_Static_assert(PS5_DIRECT / ARIEL_DIRECT_END_ALIGN % 2 == 1, "the end alignment is the largest power of two dividing it");

static uint64_t sub0(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

uint64_t ariel_direct_size_of(uint64_t vram_usable, uint64_t vram_used, uint64_t gtt_usable, uint64_t gtt_used,
			      uint64_t avail, bool *capped, uint64_t *gtt_part)
{
	uint64_t gtt = sub0(gtt_usable, gtt_used);
	/* On the BC-250 the host's MemAvailable sits a few hundred MiB below the free GTT
	 * (kernel, initramfs, launcher): capping at MemAvailable - 512 MiB and then rounding down
	 * to 512 MiB left a 12 GiB direct pool, while the GTT (less the 448 MiB flexible reserve)
	 * backs 13 GiB. title F asks for a 6.09 GiB contiguous AMM block after ~5.4 GiB of heaps,
	 * which needs the 13 GiB pool. Only cap when the host cannot even back GTT minus 512 MiB. */
	if (avail && gtt > avail + ARIEL_RAM_FLOOR)
		gtt = sub0(avail, ARIEL_RAM_FLOOR);
	gtt = sub0(gtt, FLEXIBLE_DEFAULT) & ~(ARIEL_DIRECT_ALIGN - 1);
	uint64_t vram = sub0(sub0(vram_usable, vram_used), ARIEL_DISPLAY_RESERVE) & ~(ARIEL_DIRECT_ALIGN - 1);
	uint64_t board = gtt + vram;
	uint64_t size = board > PS5_DIRECT ? PS5_DIRECT : board;
#if KMEM_END_MUTATION != 1              /* control (make check): the told size not rounded to 512 MiB */
	size &= ~(ARIEL_DIRECT_END_ALIGN - 1);  /* a multiple of 64 KiB too: the GTT part is, so the VRAM part is */
#endif
	if (capped)
		*capped = board > PS5_DIRECT;
	if (gtt_part)
		*gtt_part = gtt < size ? gtt : size;    /* the VRAM part, size - this, is at most vram */
	return size;
}

uint64_t ariel_mem_available(void)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[128];
	unsigned long long kb = 0;
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1)
			break;
	if (f)
		fclose(f);
	return (uint64_t)kb << 10;
}

int ariel_memory_init(struct ariel_device *d)
{
	struct drm_amdgpu_memory_info mi;
	memset(&mi, 0, sizeof mi);
	if (amdgpu_query_info(d->dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi)) {
		printf("[error] AMDGPU_INFO_MEMORY\n");
		return -1;
	}
	uint64_t vram = mi.vram.usable_heap_size, vram_used = mi.vram.heap_usage;
	uint64_t gtt = mi.gtt.usable_heap_size, gtt_used = mi.gtt.heap_usage, avail = ariel_mem_available();
	bool capped = false;
	g_ariel.flexible_size = FLEXIBLE_DEFAULT;
	g_ariel.direct_size = ariel_direct_size_of(vram, vram_used, gtt, gtt_used, avail, &capped, NULL);
	bool avail_bounds = avail && sub0(avail, ARIEL_RAM_FLOOR) < sub0(gtt, gtt_used);
	printf("[memory] VRAM %" PRIu64 " MiB usable, %" PRIu64 " used; GTT %" PRIu64 " MiB usable, %" PRIu64
	       " used; host MemAvailable %" PRIu64 " MiB less a %" PRIu64 " MiB RAM floor (the launcher log at most %"
	       PRIu64 " MiB of it)%s; display reserve %" PRIu64
	       " MiB, flexible %" PRIu64 " MiB; direct memory at start %" PRIu64 " MiB (provisional: the pool fixes the "
	       "size it backs), %s\n",
	       vram >> 20, vram_used >> 20, gtt >> 20, gtt_used >> 20, avail >> 20, (uint64_t)(ARIEL_RAM_FLOOR >> 20),
	       (uint64_t)(ARIEL_LOG_SHARE >> 20),
	       !avail ? " (MemAvailable not read: no bound)" : avail_bounds ? ", which bounds the GTT part" : "",
	       (uint64_t)(ARIEL_DISPLAY_RESERVE >> 20), g_ariel.flexible_size >> 20,
	       g_ariel.direct_size >> 20, capped ? "the PS5's 13,824 MiB (the board could back more)" : "bounded by the board");
	return g_ariel.direct_size ? 0 : -1;
}

/* sceKernelGetDirectMemorySize: the size of the direct-memory pool (libkernel-spec/memory-allocate.md; AnyPS5 Api.hpp:215,
 * Export.cpp:226; Kyty Memory.cpp:537-542). The pool is made first if it is not, so the title never
 * reads a size that is not backed; the pool not made (its named line printed): 0. */
size_t sceKernelGetDirectMemorySize(void)
{
	ARIEL_CALL("");
	return ariel_direct_pool_init() ? 0 : (size_t)g_ariel.direct_size;
}
