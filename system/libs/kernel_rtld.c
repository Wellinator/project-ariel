// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: the process and dynamic-linker hooks the title's libc.prx calls first
 * (step 4 of sdk/PROPOSAL-title-loader.md: written in the order the titles call them).
 *
 * Signatures and behaviour (level 3, read, not copied):
 * - sceKernelGetProcParam: returns the executable's process parameters (its PT_SCE_PROCPARAM,
 *   mapped). Kyty 4733b7e source/emulator/src/Libs/LibKernel.cpp:223 (KernelGetProcParam ->
 *   RuntimeLinker::GetProcParam = base + p_vaddr, RuntimeLinker.cpp:579, 1231-1236); AnyPS5 6c1efc7
 *   core/libs/prx/libkernel/System/src/Process.cpp:960.
 * - _sceKernelSetThreadDtors / _sceKernelSetThreadAtexitCount / _sceKernelSetThreadAtexitReport:
 *   libc registers one callback each, once; libkernel calls the destructor callback when a thread
 *   exits. AnyPS5 core/libs/prx/libkernel/System/src/Rtld.cpp:129-138 and
 *   Pthread/src/Thread.cpp:795-827 (a null callback or a second registration is an error there).
 *   The names are confirmed by the NID hash (tools/ps5scan/ps5scan.py nid()); Kyty registers the
 *   same NIDs (LibKernel.cpp:664, 667).
 */
#include <pthread.h>
#include <stddef.h>
#include <string.h>

#include "process.h"

struct ariel_process g_ariel;

void *sceKernelGetProcParam(void)
{
	ARIEL_CALL("");
	return g_ariel.procparam;
}

/*
 * What the libSceLibcInternal stand-in (the second instance of the title's libc.prx, docs/DECISIONS.md
 * 2026-11-07) gets from its own sceKernelGetProcParam (module.c, module_load_internal): the title's
 * process parameters with libc parameters that carry none of the title's settings. The title's own
 * record names its malloc replacement, and a second start-up on it ran the title's initialiser again:
 * title I's heap was made twice, the second over the first (research/libkernel-spec/libc-heap-params.md,
 * the fields as six titles' libc.prx read them, and what is Ariel's inference).
 *
 * The record is the shortest one those files accept: 0x40 bytes, version 2. They check the size and
 * version before every later field (the replacement for TLS at +0x60, the debug flags at +0x70, the
 * thread stack size at +0x78 ...), so those are absent. The heap is the libc's own, on demand from
 * flexible memory in 64 KiB steps with no limit, asked for with the values titles A, B and G give their own.
 */
struct libc_params {
	uint64_t size;
	uint32_t version;
	uint32_t heap_params;           /* 1: the pointers below are read */
	const uint64_t *heap_size;      /* rounded up to 64 KiB; all ones: no limit */
	const uint32_t *delayed_alloc;
	const uint32_t *extended_alloc; /* nonzero: the heap grows on demand */
	const uint64_t *initial_size;
	void *malloc_replace, *new_replace;
};
_Static_assert(sizeof(struct libc_params) == 0x40, "libc-heap-params.md");
_Static_assert(offsetof(struct libc_params, malloc_replace) == 0x30, "libc-heap-params.md");

#define PROCPARAM_LIBC 0x38             /* the pointer to the libc parameters */

/* RTLD_MUTATION (test builds only, system/Makefile): 0 in every real build. 1: the stand-in gets the
 * title's record, as before; 2: the title's heap settings kept, only the replacements removed.
 * system/test_libc_heap.c must fail on each. */
#ifndef RTLD_MUTATION
#define RTLD_MUTATION 0
#endif

static _Alignas(16) uint8_t g_internal_procparam[0x100];

static void internal_procparam_make(void)
{
	static const uint64_t no_limit = UINT64_MAX;
	static const uint32_t yes = 1;
	static struct libc_params lp = { sizeof lp, 2, 1, &no_limit, NULL, &yes, NULL, NULL, NULL };
	uint64_t size;
	memcpy(&size, g_ariel.procparam, sizeof size);
	/* a longer record than any seen (0x60) is handed over shorter: its readers check the size */
	if (size > sizeof g_internal_procparam)
		size = sizeof g_internal_procparam;
	memcpy(g_internal_procparam, g_ariel.procparam, size);
	memcpy(g_internal_procparam, &size, sizeof size);
	if (size < PROCPARAM_LIBC + sizeof(void *))
		return;                 /* no libc parameters in it: the libc's own refusal stands */
#if RTLD_MUTATION == 2
	const uint8_t *title;
	memcpy(&title, g_internal_procparam + PROCPARAM_LIBC, sizeof title);
	memcpy(&lp.heap_size, title + 0x10, 0x20);
#endif
	const struct libc_params *p = &lp;
	memcpy(g_internal_procparam + PROCPARAM_LIBC, &p, sizeof p);
}

void *ariel_libc_internal_proc_param(void)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	ARIEL_CALL("");
	if (!g_ariel.procparam || RTLD_MUTATION == 1)
		return g_ariel.procparam;
	pthread_once(&once, internal_procparam_make);
	return g_internal_procparam;
}

static void set_once(void **slot, void *fn, const char *what)
{
	if (!fn || *slot)
		printf("[warn] %s: %s callback (%p) %s\n", what, fn ? "a second" : "a null", fn,
		       fn ? "ignored; the first stays" : "ignored");
	else
		*slot = fn;
}

void _sceKernelSetThreadDtors(void *fn)
{
	ARIEL_CALL("%p", fn);
	set_once(&g_ariel.thread_dtors, fn, __func__);
}

void _sceKernelSetThreadAtexitCount(void *fn)
{
	ARIEL_CALL("%p", fn);
	set_once(&g_ariel.thread_atexit_count, fn, __func__);
}

void _sceKernelSetThreadAtexitReport(void *fn)
{
	ARIEL_CALL("%p", fn);
	set_once(&g_ariel.thread_atexit_report, fn, __func__);
}
