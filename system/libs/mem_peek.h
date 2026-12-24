// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a value of the title's memory read for a report (the stop's and the fences',
 * agc_submit.c, and the run's first tessellated draw's dump on the submit thread, tess_dump), never
 * a fault: sdk/PROPOSAL-vm-unmap-sync/proposal.md, "Not covered by B1" (the reports read every
 * recorded label, past and GPU-side ones too, which B1 does not protect).
 *
 * pread on /proc/self/mem: linux v6.18 fs/proc/base.c:921-931 (mem_rw, FOLL_FORCE, access_remote_vm)
 * and mm/memory.c:6827-6873 (__access_remote_vm: where the page lookup fails it asks the mapping's
 * vm_ops->access). An address in no mapping answers EIO. The title's direct memory is an mmap of an
 * amdgpu BO (VM_IO | VM_PFNMAP, ttm_bo_vm.c:506), which the page lookup refuses; amdgpu's BO mappings
 * read through ttm_bo_vm_access (amdgpu_gem.c:189-194), so a label there reads its value.
 * process_vm_readv cannot be used: it reads through pin_user_pages_remote only (mm/process_vm_access.c,
 * mm/gup.c check_vma_flags refuses VM_IO | VM_PFNMAP), so every label in direct memory would read as
 * missing (system/test_direct.c's control shows it on the board). With the kernel's default
 * CONFIG_PROC_MEM_ALWAYS_FORCE (fs/proc/base.c:121-129, proc_mem_foll_force; os/kernel/arielos.fragment
 * sets no PROC_MEM_*) FOLL_FORCE also reads a range reserved again PROT_NONE (its value, zeros for a
 * fresh reservation); under the "ptrace" or "never" settings it answers EIO, still no fault. EIO also
 * comes when nothing could be copied from a mapping (ttm_bo_vm_access failing).
 */
#ifndef ARIEL_MEM_PEEK_H
#define ARIEL_MEM_PEEK_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

/* the value of `bytes` (4 or 8) at va, or false with errno set (EIO: in no mapping) */
static inline bool ariel_mem_peek(uint64_t va, unsigned bytes, uint64_t *v)
{
#if AGC_PEEK_MUTATION == 1              /* control (make check): the direct read the reports used */
	*v = bytes == 8u ? *(const volatile uint64_t *)(uintptr_t)va : *(const volatile uint32_t *)(uintptr_t)va;
	return true;
#else
	/* opened for each read, not kept: the title's fds are host fds (kernel_file.c), so a title's
	 * double close could take a kept one, and a kept one stays on the mm it was opened on */
	int f = open("/proc/self/mem", O_RDONLY | O_CLOEXEC);
	if (f < 0)
		return false;
	uint64_t x = 0;
	ssize_t got = pread(f, &x, bytes, (off_t)va);
	int e = errno;
	close(f);
	if (got != (ssize_t)bytes) {
		errno = got >= 0 ? EIO : e;
		return false;
	}
	*v = x;
	return true;
#endif
}

/* `n` bytes at va into dst in one read (a record, not one value), or false with errno set, as above */
static inline bool ariel_mem_read(uint64_t va, void *dst, size_t n)
{
#if AGC_PEEK_MUTATION == 1              /* control (make check): the direct read the reports used */
	memcpy(dst, (const void *)(uintptr_t)va, n);
	return true;
#else
	int f = open("/proc/self/mem", O_RDONLY | O_CLOEXEC);
	if (f < 0)
		return false;
	ssize_t got = pread(f, dst, n, (off_t)va);
	int e = errno;
	close(f);
	if (got != (ssize_t)n) {
		errno = got >= 0 ? EIO : e;
		return false;
	}
	return true;
#endif
}

#endif
