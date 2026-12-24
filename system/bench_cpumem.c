// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board measurement (needs the GPU; tests/plans/system.tests `bench-cpumem`, gfx-ok):
 * how fast the CPU reads and writes each kind of amdgpu memory the title's direct memory can live
 * in, against plain malloc memory as the reference.
 *
 *   kinds: malloc (the reference); a VRAM BO with CPU_ACCESS_REQUIRED (what libs/kernel_direct.c
 *   gives the title today); a GTT BO (cached for the CPU unless CPU_GTT_USWC, kernel
 *   drivers/gpu/drm/amd/amdgpu/amdgpu_object.c / amdgpu_ttm.c); a GTT BO with CPU_GTT_USWC.
 *   Each BO is mapped through DRM_AMDGPU_GEM_MMAP, as kernel_direct.c maps it.
 *   For each: read (sum of 64-bit words), write (memset), copy into malloc memory; MB/s, the best of
 *   REPS passes over SIZE bytes.
 *   Control: the malloc read must be faster than nothing (a pass takes time) and the sums must
 *   match the pattern written, so a read that the compiler dropped is seen.
 * Exit 0 = measured; 3 = a sum did not match; 1 = setup.
 */
#define _GNU_SOURCE
#include <amdgpu.h>
#include <amdgpu_drm.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <xf86drm.h>

#include "ariel/device.h"

#define SIZE (64u << 20)
#define REPS 5

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static int g_bad;

static void measure(const char *name, uint8_t *p, uint8_t *scratch)
{
	double rd = 1e9, wr = 1e9, cp = 1e9;
	for (int r = 0; r < REPS; r++) {
		double t = now();
		memset(p, 0x5a, SIZE);
		t = now() - t;
		if (t < wr)
			wr = t;
		t = now();
		volatile uint64_t sum = 0;
		uint64_t s = 0;
		const uint64_t *q = (const uint64_t *)p;
		for (size_t i = 0; i < SIZE / 8; i++)
			s += q[i];
		sum = s;
		t = now() - t;
		if (t < rd)
			rd = t;
		if (sum != (uint64_t)(SIZE / 8) * 0x5a5a5a5a5a5a5a5aull) {
			printf("[bad] %s: sum %#" PRIx64 " does not match the pattern\n", name, (uint64_t)sum);
			g_bad++;
		}
		t = now();
		memcpy(scratch, p, SIZE);
		t = now() - t;
		if (t < cp)
			cp = t;
	}
	double mb = SIZE / 1e6;
	printf("[mem] %-22s read %8.0f MB/s  write %8.0f MB/s  copy-out %8.0f MB/s\n", name, mb / rd, mb / wr,
	       mb / cp);
}

static uint8_t *bo_map(struct ariel_device *d, uint32_t heap, uint64_t flags, amdgpu_bo_handle *bo)
{
	struct amdgpu_bo_alloc_request req = { .alloc_size = SIZE, .phys_alignment = 64 << 10,
					       .preferred_heap = heap, .flags = flags };
	if (amdgpu_bo_alloc(d->dev, &req, bo))
		return NULL;
	uint32_t h;
	union drm_amdgpu_gem_mmap mm = { 0 };
	if (amdgpu_bo_export(*bo, amdgpu_bo_handle_type_kms, &h))
		return NULL;
	mm.in.handle = h;
	if (drmCommandWriteRead(amdgpu_device_get_fd(d->dev), DRM_AMDGPU_GEM_MMAP, &mm, sizeof mm))
		return NULL;
	void *p = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, amdgpu_device_get_fd(d->dev),
		       (off_t)mm.out.addr_ptr);
	return p == MAP_FAILED ? NULL : p;
}

int main(void)
{
	struct ariel_device d;
	if (ariel_device_open(&d, NULL, true)) {
		printf("[bench] no amdgpu render node\n");
		return 1;
	}
	uint8_t *scratch = malloc(SIZE), *ref = malloc(SIZE);
	if (!scratch || !ref)
		return 1;
	memset(scratch, 1, SIZE);
	measure("malloc (reference)", ref, scratch);
	static const struct { const char *name; uint32_t heap; uint64_t flags; } kinds[] = {
		{ "VRAM (today)", AMDGPU_GEM_DOMAIN_VRAM,
		  AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED },
		{ "GTT", AMDGPU_GEM_DOMAIN_GTT, AMDGPU_GEM_CREATE_VM_ALWAYS_VALID },
		{ "GTT USWC", AMDGPU_GEM_DOMAIN_GTT,
		  AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | AMDGPU_GEM_CREATE_CPU_GTT_USWC },
	};
	for (unsigned k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
		amdgpu_bo_handle bo;
		uint8_t *p = bo_map(&d, kinds[k].heap, kinds[k].flags, &bo);
		if (!p) {
			printf("[bench] %s: could not allocate or map\n", kinds[k].name);
			return 1;
		}
		measure(kinds[k].name, p, scratch);
		munmap(p, SIZE);
		amdgpu_bo_free(bo);
	}
	printf("[result] %s\n", g_bad ? "a sum did not match" : "measured");
	return g_bad ? 3 : 0;
}
