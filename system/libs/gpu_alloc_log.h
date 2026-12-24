// SPDX-License-Identifier: MIT
/*
 * Project Ariel - one log line per GPU allocation the system makes for itself.
 *
 * The title's own memory (direct and flexible mappings at the addresses the title chose,
 * kernel_direct.c) is logged as "[memory]" lines. What Ariel allocates for its own use in a GPU VM
 * (the submission heaps, the gate labels, the GDS, the GL2 write-back's own VM, the frame-rate
 * overlay) was not logged: a GPU page fault at one of its addresses could not be named
 * (title D's tess5, 2026-12-09: CPG faults at 0x10c691000..0x10c69a000, VMID 1, no "[memory]" line
 * for them). Each such allocation prints one line when it is made and one when it is freed:
 *
 *   [gpu-alloc] made [<va>, <end>) <size> bytes <domain>: <purpose>
 *   [gpu-alloc] freed [<va>, <end>) <size> bytes <domain>: <purpose>
 *   [gpu-alloc] made (no GPU address) <size> bytes <domain>: <purpose>
 *   [gpu-alloc] made in the system's own VM [<va>, <end>) <size> bytes <domain>: <purpose>
 *
 * The last form (ariel_gpu_alloc_log_own_vm) is for a BO in a VM that is not the title's (the GL2
 * write-back's, agc_submit_gpu.c): its fixed words keep a grep for a fault address of the title's
 * VM ("made [0x...") from matching it.
 * <va>, <end> and <size> in hex (end = va + size, not included); <domain> as the BO was asked for
 * (GTT, VRAM, GDS). A pool carved into many pieces is logged once with its whole range: no line per
 * piece (the carve-outs at a high rate would flood the log), the purpose names what lives in it.
 * Header-only, so every library and test can use it; the format is the tests' (test_agc_submit.c
 * alloc_log_tests) and a stable prefix to grep for.
 */
#ifndef ARIEL_GPU_ALLOC_LOG_H
#define ARIEL_GPU_ALLOC_LOG_H

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* the line into buf (with its newline); what snprintf answers */
static inline int ariel_gpu_alloc_format_in(char *buf, size_t n, bool made, bool own_vm, uint64_t va,
					    uint64_t size, const char *domain, const char *purpose)
{
#if ARIEL_GPU_ALLOC_LOG_MUTATION == 1   /* control (make check): the size left out of the line */
	size = 0;
#endif
	if (!va)
		return snprintf(buf, n, "[gpu-alloc] %s (no GPU address) %#" PRIx64 " bytes %s: %s\n",
				made ? "made" : "freed", size, domain, purpose);
	return snprintf(buf, n, "[gpu-alloc] %s %s[%#" PRIx64 ", %#" PRIx64 ") %#" PRIx64 " bytes %s: %s\n",
			made ? "made" : "freed", own_vm ? "in the system's own VM " : "", va, va + size, size, domain,
			purpose);
}

/* a BO in the title's VM */
static inline int ariel_gpu_alloc_format(char *buf, size_t n, bool made, uint64_t va, uint64_t size,
					 const char *domain, const char *purpose)
{
	return ariel_gpu_alloc_format_in(buf, n, made, false, va, size, domain, purpose);
}

/* a GPU allocation of the system's own made (va 0: one with no GPU address, the GDS) */
static inline void ariel_gpu_alloc_log(uint64_t va, uint64_t size, const char *domain, const char *purpose)
{
	char line[512];
	ariel_gpu_alloc_format(line, sizeof line, true, va, size, domain, purpose);
	fputs(line, stdout);
}

/* the same allocation freed */
static inline void ariel_gpu_free_log(uint64_t va, uint64_t size, const char *domain, const char *purpose)
{
	char line[512];
	ariel_gpu_alloc_format(line, sizeof line, false, va, size, domain, purpose);
	fputs(line, stdout);
}

/* the same two for a BO in the system's own VM, not the title's */
static inline void ariel_gpu_alloc_log_own_vm(uint64_t va, uint64_t size, const char *domain, const char *purpose)
{
	char line[512];
	ariel_gpu_alloc_format_in(line, sizeof line, true, true, va, size, domain, purpose);
	fputs(line, stdout);
}

static inline void ariel_gpu_free_log_own_vm(uint64_t va, uint64_t size, const char *domain, const char *purpose)
{
	char line[512];
	ariel_gpu_alloc_format_in(line, sizeof line, false, true, va, size, domain, purpose);
	fputs(line, stdout);
}

#endif
