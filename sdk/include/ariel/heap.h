/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - fixed heaps.
 *
 * The console model: memory is reserved once at startup and the game
 * sub-allocates from it. After ariel_heap_create() there are no more kernel
 * calls for memory: allocation is pointer arithmetic, the GPU virtual address
 * and the CPU pointer are both known up front, and nothing is ever freed back
 * to the kernel until shutdown.
 *
 * One heap = one BO + one GPU VA mapping + one CPU mapping.
 *
 * Kinds (domain + creation flags, include/uapi/drm/amdgpu_drm.h):
 *   VRAM         AMDGPU_GEM_DOMAIN_VRAM + CPU_ACCESS_REQUIRED
 *                GPU-fast. On the BC-250 all 6 GiB are CPU-visible, but CPU
 *                reads are slow (~27 MB/s measured in Phase 0): write-only for the CPU.
 *   GTT_UPLOAD   AMDGPU_GEM_DOMAIN_GTT + CPU_GTT_USWC (write-combined)
 *                CPU writes stream fast; CPU reads are slow. Command buffers,
 *                constants, staging.
 *   GTT_READBACK AMDGPU_GEM_DOMAIN_GTT, CPU-cached
 *                For data the CPU reads back (queries, timestamps, results).
 *
 * always_valid: AMDGPU_GEM_CREATE_VM_ALWAYS_VALID. The BO shares the VM's
 * reservation and stays resident for the whole process, so submissions need
 * no BO list (kernel amdgpu_cs.c creates an empty list when none is given;
 * libdrm amdgpu_cs.c accepts resources == NULL). It cannot be shared with
 * other processes, which a console game never needs.
 */
#ifndef ARIEL_HEAP_H
#define ARIEL_HEAP_H

#include <stdbool.h>
#include <stdint.h>
#include "ariel/device.h"

enum ariel_heap_kind {
	ARIEL_HEAP_VRAM,
	ARIEL_HEAP_GTT_UPLOAD,
	ARIEL_HEAP_GTT_READBACK,
};

/* Heap base VA alignment: 2 MiB, so the GPU can use large page fragments. */
#define ARIEL_HEAP_VA_ALIGN     (2ull << 20)

struct ariel_heap {
	const char *name;
	enum ariel_heap_kind kind;
	bool always_valid;
	amdgpu_bo_handle bo;
	amdgpu_va_handle va_handle;
	uint64_t va;            /* GPU virtual address of byte 0 */
	uint8_t *cpu;           /* CPU pointer to byte 0 */
	uint64_t size;
	uint64_t head;          /* next free offset (linear allocator) */
	uint64_t high_water;    /* largest 'head' ever reached */
	uint64_t allocs;        /* successful allocations since creation */
};

/* A GPU address as a heap hands it out is canonical: 48 bits, sign-extended to 64 (bits 63..48
 * are copies of bit 47). On the board a va32 heap is at 0xffff8000_xxxxxxxx and the other heaps
 * are low, 0x1_xxxxxxxx (run 20261105-114609-phase3: targets at 0x100020000 / 0x100ac0000,
 * tables at 0xffff800000000000). The kernel maps nothing in between: linux
 * drivers/gpu/drm/amd/amdgpu/amdgpu_gmc.h AMDGPU_GMC_HOLE_START 0x0000800000000000 / _END
 * 0xffff800000000000 with 48-bit addresses (the board's va32 heaps start at _END), and
 * amdgpu_gem.c amdgpu_gem_va_ioctl() refuses a va_address in the hole (read 2026-11-05, master).
 * The hardware fields hold the low 48 bits (_HOLE_MASK), which RADV gets by masking to each
 * field (sdk/PROPOSAL-canonical-va.md, option A). The descriptor encoders (desc.h), the
 * color / depth target inits and ariel_cmd_draw_index() (draw.h) take the canonical form, as the
 * heap gave it, encode its low 48 bits and refuse any other value: a wrong high half is not
 * aliased to another address. */
#define ARIEL_VA_BITS           48u
#define ARIEL_VA_MASK           ((1ull << ARIEL_VA_BITS) - 1)   /* the bits the hardware gets */
static inline bool ariel_va_canonical(uint64_t va)
{
	return (uint64_t)((int64_t)(va << (64 - ARIEL_VA_BITS)) >> (64 - ARIEL_VA_BITS)) == va;
}

/* A sub-allocation: the same bytes seen from the GPU (va) and the CPU (cpu). */
struct ariel_alloc {
	uint64_t va;
	void *cpu;
	uint64_t offset;
	uint64_t size;
};

/* Reserves 'size' bytes (rounded up to 2 MiB). The only kernel calls a heap ever makes. */
int  ariel_heap_create(struct ariel_device *d, struct ariel_heap *h, const char *name,
		       enum ariel_heap_kind kind, uint64_t size, bool always_valid);
/* Same, with the VA in the 32-bit window (AMDGPU_VA_RANGE_HIGH | AMDGPU_VA_RANGE_32_BIT, as RADV
 * for descriptor memory; device.h [L-SW]): every VA in it has the high 32 bits
 * d->address32_hi, so a shader reaches it through one 32-bit user SGPR. For resource tables;
 * fails if the window is full (4 GiB for the process) or the VA is not in it. */
int  ariel_heap_create_va32(struct ariel_device *d, struct ariel_heap *h, const char *name,
			    enum ariel_heap_kind kind, uint64_t size, bool always_valid);
void ariel_heap_destroy(struct ariel_heap *h);

/* Linear sub-allocation; 'align' must be a power of two. O(1), no kernel call.
 * Returns false when the heap is full (the caller's budget was wrong). */
bool ariel_heap_alloc(struct ariel_heap *h, uint64_t size, uint64_t align, struct ariel_alloc *out);

/* Stack-style lifetime: take a mark, allocate, then release everything after it
 * at once (per frame, per level...). */
static inline uint64_t ariel_heap_mark(const struct ariel_heap *h) { return h->head; }
static inline void ariel_heap_release_to(struct ariel_heap *h, uint64_t mark)
{
	if (mark <= h->head)
		h->head = mark;
}

const char *ariel_heap_kind_name(enum ariel_heap_kind kind);
void ariel_heap_print(const struct ariel_heap *h);

#endif /* ARIEL_HEAP_H */
