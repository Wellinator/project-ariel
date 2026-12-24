// SPDX-License-Identifier: MIT
/* Project Ariel SDK - fixed heaps. See ariel/heap.h. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ariel/heap.h"

#define ALIGN_UP(x, a) (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

const char *ariel_heap_kind_name(enum ariel_heap_kind kind)
{
	switch (kind) {
	case ARIEL_HEAP_VRAM:         return "vram";
	case ARIEL_HEAP_GTT_UPLOAD:   return "gtt-upload(wc)";
	case ARIEL_HEAP_GTT_READBACK: return "gtt-readback(cached)";
	}
	return "?";
}

static int heap_create(struct ariel_device *d, struct ariel_heap *h, const char *name,
		       enum ariel_heap_kind kind, uint64_t size, bool always_valid, uint64_t va_flags);

int ariel_heap_create(struct ariel_device *d, struct ariel_heap *h, const char *name,
		      enum ariel_heap_kind kind, uint64_t size, bool always_valid)
{
	return heap_create(d, h, name, kind, size, always_valid, 0);
}

int ariel_heap_create_va32(struct ariel_device *d, struct ariel_heap *h, const char *name,
			   enum ariel_heap_kind kind, uint64_t size, bool always_valid)
{
	int r = heap_create(d, h, name, kind, size, always_valid, AMDGPU_VA_RANGE_HIGH | AMDGPU_VA_RANGE_32_BIT);
	if (r)
		return r;
	/* the whole heap must be in the window the shaders assume */
	if (h->va >> 32 != d->address32_hi || (h->va + h->size - 1) >> 32 != d->address32_hi) {
		fprintf(stderr, "[error] heap '%s': VA 0x%" PRIx64 "..0x%" PRIx64 " is not in the 32-bit window "
			"(address32_hi 0x%08x)\n", name, h->va, h->va + h->size - 1, d->address32_hi);
		ariel_heap_destroy(h);
		return -1;
	}
	return 0;
}

static int heap_create(struct ariel_device *d, struct ariel_heap *h, const char *name,
		       enum ariel_heap_kind kind, uint64_t size, bool always_valid, uint64_t va_flags)
{
	memset(h, 0, sizeof *h);
	h->name = name;
	h->kind = kind;
	h->always_valid = always_valid;
	h->size = ALIGN_UP(size, ARIEL_HEAP_VA_ALIGN);

	struct amdgpu_bo_alloc_request req = {
		.alloc_size = h->size,
		.phys_alignment = 4096,
	};
	switch (kind) {
	case ARIEL_HEAP_VRAM:
		req.preferred_heap = AMDGPU_GEM_DOMAIN_VRAM;
		req.flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED;
		break;
	case ARIEL_HEAP_GTT_UPLOAD:
		req.preferred_heap = AMDGPU_GEM_DOMAIN_GTT;
		req.flags = AMDGPU_GEM_CREATE_CPU_GTT_USWC;
		break;
	case ARIEL_HEAP_GTT_READBACK:
		req.preferred_heap = AMDGPU_GEM_DOMAIN_GTT;
		req.flags = 0;
		break;
	}
	if (always_valid)
		req.flags |= AMDGPU_GEM_CREATE_VM_ALWAYS_VALID;

	int r = amdgpu_bo_alloc(d->dev, &req, &h->bo);
	if (r) {
		fprintf(stderr, "[error] heap '%s' (%s, %" PRIu64 " MiB%s): amdgpu_bo_alloc %d\n",
			name, ariel_heap_kind_name(kind), h->size >> 20,
			always_valid ? ", always-valid" : "", r);
		return r;
	}
	r = amdgpu_va_range_alloc(d->dev, amdgpu_gpu_va_range_general, h->size,
				  ARIEL_HEAP_VA_ALIGN, 0, &h->va, &h->va_handle, va_flags);
	if (r) {
		fprintf(stderr, "[error] heap '%s': amdgpu_va_range_alloc %d\n", name, r);
		goto err_bo;
	}
	/* amdgpu_bo_va_op maps R|W|X (libdrm amdgpu_bo.c). */
	r = amdgpu_bo_va_op(h->bo, 0, h->size, h->va, 0, AMDGPU_VA_OP_MAP);
	if (r) {
		fprintf(stderr, "[error] heap '%s': amdgpu_bo_va_op(MAP) %d\n", name, r);
		goto err_va;
	}
	void *cpu = NULL;
	r = amdgpu_bo_cpu_map(h->bo, &cpu);
	if (r) {
		fprintf(stderr, "[error] heap '%s': amdgpu_bo_cpu_map %d\n", name, r);
		goto err_map;
	}
	h->cpu = cpu;
	return 0;

err_map:
	amdgpu_bo_va_op(h->bo, 0, h->size, h->va, 0, AMDGPU_VA_OP_UNMAP);
err_va:
	amdgpu_va_range_free(h->va_handle);
err_bo:
	amdgpu_bo_free(h->bo);
	memset(h, 0, sizeof *h);
	return r;
}

void ariel_heap_destroy(struct ariel_heap *h)
{
	if (!h->bo)
		return;
	if (h->cpu)
		amdgpu_bo_cpu_unmap(h->bo);
	amdgpu_bo_va_op(h->bo, 0, h->size, h->va, 0, AMDGPU_VA_OP_UNMAP);
	amdgpu_va_range_free(h->va_handle);
	amdgpu_bo_free(h->bo);
	memset(h, 0, sizeof *h);
}

bool ariel_heap_alloc(struct ariel_heap *h, uint64_t size, uint64_t align, struct ariel_alloc *out)
{
	if (!size || !align || (align & (align - 1)))
		return false;
	uint64_t off = ALIGN_UP(h->head, align);
	if (off < h->head || off + size > h->size || off + size < off)
		return false;
	h->head = off + size;
	if (h->head > h->high_water)
		h->high_water = h->head;
	h->allocs++;
	out->offset = off;
	out->size = size;
	out->va = h->va + off;
	out->cpu = h->cpu + off;
	return true;
}

void ariel_heap_print(const struct ariel_heap *h)
{
	printf("[heap] %-9s %-21s %6" PRIu64 " MiB  VA=0x%" PRIx64 "%s  used=%" PRIu64
	       " high_water=%" PRIu64 " allocs=%" PRIu64 "\n",
	       h->name, ariel_heap_kind_name(h->kind), h->size >> 20, h->va,
	       h->always_valid ? " always-valid" : "", h->head, h->high_water, h->allocs);
}
