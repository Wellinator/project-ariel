// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the stand-in libc.prx of test_libc_heap.c: a shared object the test turns into a PS5
 * module file. Ariel's own code; it reads the process parameters by the rules recorded in
 * research/libkernel-spec/libc-heap-params.md (what six titles' libc.prx do at start-up), and has
 * a bump allocator where they have a real one. system/Makefile gives its imports and exports their
 * "<NID>#<library>#<module>" names.
 */
#include <stddef.h>
#include <stdint.h>

void *sceKernelGetProcParam(void);
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);

struct table {
	uint64_t size, version;
	int (*init)(void);
	int (*fini)(void);
	void *(*malloc)(size_t);
	void (*free)(void *);
};
struct params {
	uint64_t size;
	uint32_t version, heap_params;
	const uint64_t *heap_size;
	const uint32_t *delayed, *extended;
	const uint64_t *initial;
	const struct table *malloc_replace;
	const void *new_replace;
	const void *after40[4];
	const struct table *tls_replace;        /* +0x60 */
};

#define STEP 0x10000ull

static uint64_t g_limit, g_used;
static int g_extended;
static uint8_t *g_at, *g_end;

static void *own_malloc(size_t n)
{
	n = (n + 31) & ~(size_t)31;
	if (!g_at || n > (size_t)(g_end - g_at)) {
		uint64_t len = g_extended ? (n + STEP - 1) & ~(STEP - 1) : g_limit;
		void *p = NULL;
		if (n > len || (g_limit != UINT64_MAX && g_used + len > g_limit) ||
		    sceKernelMapNamedFlexibleMemory(&p, len, 3, 0, "SceLibcHeap"))
			return NULL;
		g_used += len;
		g_at = p;
		g_end = g_at + len;
	}
	void *r = g_at;
	g_at += n;
	return r;
}
static void own_free(void *p) { (void)p; }

static void *(*g_malloc)(size_t) = own_malloc;
static void (*g_free)(void *) = own_free;

void *mod_malloc(size_t n) { return g_malloc(n); }
void mod_free(void *p) { g_free(p); }

int mod_init(size_t argc, const void *argv, void *fn)
{
	(void)argc, (void)argv, (void)fn;
	const uint8_t *pp = sceKernelGetProcParam();
	if (!pp || *(const uint64_t *)pp < 0x40)
		return 1;
	const struct params *p = *(const struct params *const *)(pp + 0x38);
	if (!p || p->size < 0x40)
		return 1;
	const struct table *r = p->version >= 2 && p->heap_params == 1 ? p->malloc_replace : NULL;
	const struct table *tls = p->size >= 0x68 ? p->tls_replace : NULL;
	if (tls && tls->init && tls->init())
		return 1;
	if (r && r->init) {
		g_malloc = r->malloc;
		g_free = r->free;
		return r->init();
	}
	g_limit = 0x40000;
	if (p->version < 2 || p->heap_params != 1) {
		g_limit = UINT64_MAX;
		g_extended = 1;
		return 0;
	}
	if (p->heap_size)
		g_limit = *p->heap_size > ~(STEP - 1) ? UINT64_MAX : (*p->heap_size + STEP - 1) & ~(STEP - 1);
	g_extended = p->extended && *p->extended;
	return 0;
}
