// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Part III: one address for the CPU and the GPU (the PS5's unified memory).
 *
 *   same_va --kind vram|gtt|userptr --va ADDR [--size BYTES] [--control no-submit]
 *
 * A PS5 title writes its own command buffers and descriptors with the addresses of its own memory,
 * the same numbers its CPU code uses. Submitted as they are on the BC-250 (a loader that runs the
 * title's code natively, research/III-anyps5-arch.md), the GPU must see that memory at those same
 * virtual addresses. This test maps memory at one chosen address ADDR on both sides and has the GPU
 * use it by that address:
 *
 *   vram     a BO in VRAM (AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED | VM_ALWAYS_VALID)
 *   gtt      a BO in GTT, CPU-cached (VM_ALWAYS_VALID)
 *   userptr  anonymous CPU memory mapped first, then made a BO (amdgpu_create_bo_from_user_mem);
 *            the form for memory the title's code already lives in (its own ELF segments)
 *
 * CPU side: the BO's mmap offset (DRM_IOCTL_AMDGPU_GEM_MMAP, as libdrm amdgpu_bo.c
 * amdgpu_bo_cpu_map() gets it) mapped with MAP_FIXED_NOREPLACE at ADDR; for userptr the anonymous
 * mapping is made at ADDR. GPU side: the VA reserved in libdrm's VA manager at ADDR
 * (amdgpu_va_range_alloc with va_base_required, libdrm amdgpu_vamgr.c), so the SDK's own heaps
 * never land on it; if the manager refuses (the address is outside its ranges) the BO is mapped at
 * ADDR anyway with amdgpu_bo_va_op and the line says so: the kernel's own limits are only
 * va >= AMDGPU_VA_RESERVED_BOTTOM (64 KiB), not in the hole [0x800000000000, 0xffff800000000000),
 * and below the VM size minus AMDGPU_VA_RESERVED_TOP (linux amdgpu_gem.c amdgpu_gem_va_ioctl(),
 * amdgpu_vm.h, master read 2026-11-07).
 *
 * The work: the CPU writes a pattern into the first half through its pointer (whose value is
 * ADDR); one IB, with every address in it the CPU pointer's value, CP-DMA-copies the first half to
 * the second half and then signals a fence word at ADDR + SIZE - 32 (RELEASE_MEM after a cache
 * write-back, ariel_cmd_signal). The CPU then reads the fence and the second half through its own
 * pointer: every word must equal the pattern. Control: --control no-submit builds the IB but never
 * submits it; the check must then see a wrong fence and the second half still its 0xdeadbeef.
 *
 * Exit: 0 ok, 1 setup error, 2 fence timeout, 3 data wrong (or the control not seen),
 * 6 the address refused (CPU mapping or GPU mapping): a finding about that address, not a crash.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <xf86drm.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"

#define FENCE_MAGIC 0x600df00du

static uint32_t pattern(uint64_t i)
{
	uint64_t x = i * 0x9e3779b97f4a7c15ull + 0x3c6ef372fe94f82bull;
	x ^= x >> 29;
	x *= 0xbf58476d1ce4e5b9ull;
	return (uint32_t)(x ^ (x >> 32));
}

int main(int argc, char **argv)
{
	const char *kind = NULL, *ctl = "";
	uint64_t va = 0, size = 2ull << 20;
	static const struct option opts[] = {
		{ "kind", required_argument, 0, 'k' }, { "va", required_argument, 0, 'a' },
		{ "size", required_argument, 0, 's' }, { "control", required_argument, 0, 'c' }, { 0, 0, 0, 0 } };
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 'k': kind = optarg; break;
		case 'a': va = strtoull(optarg, NULL, 0); break;
		case 's': size = strtoull(optarg, NULL, 0); break;
		case 'c': ctl = optarg; break;
		default: return 1;
		}
	}
	const bool vram = kind && !strcmp(kind, "vram"), gtt = kind && !strcmp(kind, "gtt");
	const bool user = kind && !strcmp(kind, "userptr"), no_submit = !strcmp(ctl, "no-submit");
	if ((!vram && !gtt && !user) || !va || va % 4096 || size < 4096 || size % 4096 ||
	    (size / 2) % DMA_DATA_COPY_ALIGN || (*ctl && !no_submit)) {
		fprintf(stderr, "usage: %s --kind vram|gtt|userptr --va ADDR (4 KiB aligned) [--size BYTES] "
			"[--control no-submit]\n", argv[0]);
		return 1;
	}

	struct ariel_device d;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[vm] libdrm/kernel ranges: low 0x%" PRIx64 "..0x%" PRIx64 ", high 0x%" PRIx64 "..0x%" PRIx64 "\n",
	       (uint64_t)d.info.virtual_address_offset, (uint64_t)d.info.virtual_address_max,
	       (uint64_t)d.info.high_va_offset, (uint64_t)d.info.high_va_max);

	int rc = 1, fd = amdgpu_device_get_fd(d.dev);
	struct ariel_heap up = { 0 };
	amdgpu_bo_handle bo = NULL;
	amdgpu_va_handle vh = NULL;
	amdgpu_bo_list_handle list = NULL;
	void *cpu = MAP_FAILED;
	bool gpu_mapped = false;
	if (ariel_heap_create(&d, &up, "ib", ARIEL_HEAP_GTT_UPLOAD, 2ull << 20, true))
		goto out;

	/* the memory, CPU side first for userptr */
	if (user) {
		cpu = mmap((void *)(uintptr_t)va, size, PROT_READ | PROT_WRITE,
			   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
		if (cpu == MAP_FAILED || (uint64_t)(uintptr_t)cpu != va) {
			printf("[refused] CPU: anonymous mmap at 0x%" PRIx64 ": %s\n", va, strerror(errno));
			rc = 6;
			goto out;
		}
		int r = amdgpu_create_bo_from_user_mem(d.dev, cpu, size, &bo);
		if (r) {
			printf("[refused] userptr BO over 0x%" PRIx64 ": %d (%s)\n", va, r, strerror(-r));
			rc = 6;
			goto out;
		}
	} else {
		struct amdgpu_bo_alloc_request req = {
			.alloc_size = size, .phys_alignment = 4096,
			.preferred_heap = vram ? AMDGPU_GEM_DOMAIN_VRAM : AMDGPU_GEM_DOMAIN_GTT,
			.flags = AMDGPU_GEM_CREATE_VM_ALWAYS_VALID | (vram ? AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED : 0),
		};
		int r = amdgpu_bo_alloc(d.dev, &req, &bo);
		if (r) {
			fprintf(stderr, "[error] amdgpu_bo_alloc: %d\n", r);
			goto out;
		}
		uint32_t handle;
		union drm_amdgpu_gem_mmap mm = { 0 };
		if (amdgpu_bo_export(bo, amdgpu_bo_handle_type_kms, &handle)) {
			fprintf(stderr, "[error] amdgpu_bo_export\n");
			goto out;
		}
		mm.in.handle = handle;
		if (drmCommandWriteRead(fd, DRM_AMDGPU_GEM_MMAP, &mm, sizeof mm)) {
			fprintf(stderr, "[error] DRM_AMDGPU_GEM_MMAP: %s\n", strerror(errno));
			goto out;
		}
		cpu = mmap((void *)(uintptr_t)va, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE,
			   fd, mm.out.addr_ptr);
		if (cpu == MAP_FAILED || (uint64_t)(uintptr_t)cpu != va) {
			printf("[refused] CPU: BO mmap at 0x%" PRIx64 ": %s\n", va, strerror(errno));
			rc = 6;
			goto out;
		}
	}

	/* the GPU side: the same number */
	uint64_t got = 0;
	const char *how = "libdrm's VA manager (general range)";
	int r = amdgpu_va_range_alloc(d.dev, amdgpu_gpu_va_range_general, size, 4096, va, &got, &vh, 0);
	if (r || got != va) {
		if (!r)
			amdgpu_va_range_free(vh);
		vh = NULL;
		how = "libdrm's VA manager (32-bit range)";
		r = amdgpu_va_range_alloc(d.dev, amdgpu_gpu_va_range_general, size, 4096, va, &got, &vh,
					  AMDGPU_VA_RANGE_32_BIT);
		if (r || got != va) {
			if (!r)
				amdgpu_va_range_free(vh);
			vh = NULL;
			how = "the kernel only (outside libdrm's VA manager: the SDK's heaps could land on it)";
		}
	}
	r = amdgpu_bo_va_op(bo, 0, size, va, 0, AMDGPU_VA_OP_MAP);
	if (r) {
		printf("[refused] GPU: map at 0x%" PRIx64 " (reserved through %s): %d (%s)\n", va, how, r, strerror(-r));
		rc = 6;
		goto out;
	}
	gpu_mapped = true;
	printf("[map] %s, %" PRIu64 " KiB: CPU pointer %p, GPU VA 0x%" PRIx64 " (reserved through %s)\n",
	       kind, size >> 10, cpu, va, how);
	if (user && amdgpu_bo_list_create(d.dev, 1, &bo, NULL, &list)) {
		fprintf(stderr, "[error] amdgpu_bo_list_create\n");
		goto out;
	}

	/* the CPU writes through its pointer */
	const uint64_t half = size / 2, nw = half / 4;
	uint32_t *w = cpu;
	for (uint64_t i = 0; i < nw; i++)
		w[i] = pattern(i);
	for (uint64_t i = nw; i < size / 4; i++)
		w[i] = 0xdeadbeefu;
	__sync_synchronize();

	/* one IB, every address in it the CPU pointer's value */
	uint64_t ptr = (uint64_t)(uintptr_t)cpu, fence = ptr + size - 32;
	struct ariel_alloc ibm;
	struct ariel_cmdbuf cb;
	if (!ariel_heap_alloc(&up, 64 << 10, 256, &ibm))
		goto out;
	ariel_cmd_begin(&cb, &ibm);
	bool ok = ariel_cmd_copy(&cb, ptr + half, ptr, half - 32 - (half % 32), true);
	ok &= ariel_cmd_signal(&cb, fence, FENCE_MAGIC);
	int dw = ariel_cmd_end(&cb, d.ib_pad_dw);
	if (!ok || dw < 0) {
		fprintf(stderr, "[error] IB overflow\n");
		goto out;
	}
	const uint64_t copied = (half - 32 - (half % 32)) / 4;
	printf("[ib] %d dwords: CP DMA copy 0x%" PRIx64 " -> 0x%" PRIx64 " (%" PRIu64 " bytes), fence at 0x%" PRIx64 "%s\n",
	       dw, ptr, ptr + half, copied * 4, fence, no_submit ? "  CONTROL: not submitted" : "");
	if (!no_submit) {
		uint64_t seq;
		if (ariel_submit_gfx(&d, ibm.va, (unsigned)dw, list, &seq))
			goto out;
		r = ariel_wait_gfx(&d, seq, 2000000000ull);
		if (r) {
			printf("[timeout] the fence did not signal (%d)\n", r);
			rc = 2;
			goto out;
		}
	}

	/* the CPU reads through its pointer */
	uint64_t wrong = 0, still = 0;
	for (uint64_t i = 0; i < copied; i++) {
		uint32_t v = w[nw + i];
		wrong += v != pattern(i);
		still += v == 0xdeadbeefu;
	}
	uint32_t f = *(volatile uint32_t *)(uintptr_t)fence;
	bool good = f == FENCE_MAGIC && wrong == 0;
	printf("[check] fence %08x (%s); %" PRIu64 " of %" PRIu64 " copied words wrong (%" PRIu64 " still 0xdeadbeef)\n",
	       f, f == FENCE_MAGIC ? "written by the GPU" : "not written", wrong, copied, still);
	if (no_submit) {
		bool seen = !good && still == copied;
		printf("[control] no-submit: %s\n", seen ? "the check sees the missing work" : "NOT SEEN");
		rc = seen ? 0 : 3;
	} else {
		if (good)
			printf("[ok] the GPU read and wrote the CPU's memory at the CPU's own addresses (0x%" PRIx64 ", %s)\n",
			       va, kind);
		rc = good ? 0 : 3;
	}
out:
	if (list)
		amdgpu_bo_list_destroy(list);
	if (gpu_mapped)
		amdgpu_bo_va_op(bo, 0, size, va, 0, AMDGPU_VA_OP_UNMAP);
	if (vh)
		amdgpu_va_range_free(vh);
	/* a BO before the user memory under it; the CPU mapping of a BO before the BO */
	if (user && bo)
		amdgpu_bo_free(bo);
	if (cpu != MAP_FAILED)
		munmap(cpu, size);
	if (!user && bo)
		amdgpu_bo_free(bo);
	if (up.bo)
		ariel_heap_destroy(&up);
	ariel_device_close(&d);
	return rc;
}
