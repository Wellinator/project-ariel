// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: the application heap hook and the sanitizer queries the title's
 * libc.prx makes at init (step 4, in call order).
 *
 * - _sceKernelRtldSetApplicationHeapAPI(void *api[]): libc hands libkernel its allocator, 10
 *   pointers (malloc at [0], free at [1] required). AnyPS5 6c1efc7
 *   core/libs/prx/libkernel/System/src/Rtld.cpp:100-111, 145 (copies 10 entries; refuses a null
 *   malloc / free); Kyty 4733b7e source/emulator/src/Libs/LibKernel.cpp:232 (api[0] malloc, [1]
 *   free, [6] posix_memalign).
 * - sceKernelGetSanitizerMallocReplaceExternal / sceKernelGetSanitizerNewReplaceExternal: return a
 *   table of replacement allocator functions, all null when no sanitizer is active; the first
 *   member is the table's size. Layouts: AnyPS5 core/libs/SceTypes.hpp:294-324 (MallocReplace: size
 *   + 13 pointers = 0x70 bytes; NewReplace: size + 12 = 0x68), the functions
 *   core/libs/prx/libkernel/System/src/Sanitizer.cpp:14-22 (size set, pointers null); Kyty
 *   LibKernel.cpp:330-346 (a zeroed static).
 * - sceKernelIsAddressSanitizerEnabled: 0. AnyPS5 Sanitizer.cpp:6.
 * NIDs checked by the hash (tools/ps5scan/ps5scan.py nid()): p5EcQeEeJAE, py6L8jiVAN8,
 * bnZxYgAFeA0, and the titles' import for sceKernelIsAddressSanitizerEnabled.
 */
#include <string.h>

#include "process.h"

void *(*ariel_app_heap)(size_t n);

static void *g_heap_api[10];

void _sceKernelRtldSetApplicationHeapAPI(void *api[])
{
	ARIEL_CALL("%p", (void *)api);
	if (!api || !api[0] || !api[1]) {
		printf("[warn] %s: no malloc / free in the table; ignored\n", __func__);
		return;
	}
	if (g_heap_api[0]) {
		/* a second libc instance (libSceLibcInternal, docs/DECISIONS.md 2026-11-07): the title's
		 * libc.prx registered first, and its heap stays the application heap */
		printf("[warn] %s: a second table (%p); the first stays\n", __func__, (void *)api);
		return;
	}
	memcpy(g_heap_api, api, sizeof g_heap_api);
}

/* memory the title frees with its own free(): the application heap's malloc ([0]); NULL before
 * libc registered its table (libc_internal.c's realpath with a null buffer, AnyPS5 RealPath.cpp:
 * 232 ApplicationHeapAllocate) */
void *ariel_app_malloc(size_t n)
{
	/* a stub libc.prx (sdk/PROPOSAL-libc-internal.md): the loader aims this at Ariel's heap
	 * (libc_core.c), the title's */
	if (ariel_app_heap)
		return ariel_app_heap(n);
	void *(*fn)(size_t) = (void *(*)(size_t))g_heap_api[0];
	return fn ? fn(n) : NULL;
}

struct malloc_replace {
	uint64_t size;
	void *fn[13];
};
struct new_replace {
	uint64_t size;
	void *fn[12];
};
_Static_assert(sizeof(struct malloc_replace) == 0x70, "AnyPS5 SceTypes.hpp MallocReplace");
_Static_assert(sizeof(struct new_replace) == 0x68, "AnyPS5 SceTypes.hpp NewReplace");

void *sceKernelGetSanitizerMallocReplaceExternal(void)
{
	static struct malloc_replace r = { sizeof r, { 0 } };
	ARIEL_CALL("");
	return &r;
}

void *sceKernelGetSanitizerNewReplaceExternal(void)
{
	static struct new_replace r = { sizeof r, { 0 } };
	ARIEL_CALL("");
	return &r;
}

int sceKernelIsAddressSanitizerEnabled(void)
{
	ARIEL_CALL("");
	return 0;
}
