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
#include "process.h"

struct ariel_process g_ariel;

void *sceKernelGetProcParam(void)
{
	ARIEL_CALL("");
	return g_ariel.procparam;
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
