// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceLibcInternal for a title whose libc.prx is a stub (sdk/PROPOSAL-libc-internal.md,
 * option A, approved 2026-11-09), batch "libc 1": the heap (malloc and the rest on the title's
 * flexible memory), sceLibcMspace* (Ariel's own allocator over the region the title gives) and the
 * thin functions that need code of their own (errno, the title's heap, FreeBSD's names). The
 * thin functions with the same ABI and behaviour on FreeBSD and glibc are bound to glibc's own
 * (nid_table.c). Spec: research/libkernel-spec/libc1.md. The loader binds these rows only for a
 * stub libc.prx: a title with a real one keeps its second instance (modules answer first).
 *
 * The allocator (Ariel's own code, no external source): chunks with a 32-byte header in the
 * region itself, payloads aligned to 32 (AnyPS5 6c1efc7 core/libs/prx/libc/src/Mspace.cpp:21-23
 * uses the same minimum alignment, level 3), free chunks in 64 size-class lists (first fit),
 * neighbours merged on free. Each region ends in a used fence chunk, so a merge never leaves it.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "process.h"

#define BSD_ENOMEM      12
#define BSD_EINVAL      22

static void set_errno(int e) { ariel_thread()->errno_bsd = e; }

/* ---- the allocator ---- */

#define CH_HDR          32u
#define CH_ALIGN        32u
#define CH_MIN          64u             /* a header and the smallest payload */
#define CH_USED         1u
#define CH_FENCE        2u
#define CH_FLAGS        31u
#define CH_MAGIC        0x41726965c0de5eedull
#define NBINS           64

struct pool;
struct chunk {
	uint64_t size;          /* the whole chunk, a multiple of 32; the low bits CH_USED, CH_FENCE */
	uint64_t prev_size;     /* the previous chunk's size in the region, 0 for the first */
	struct pool *pool;
	uint64_t check;         /* its own address ^ CH_MAGIC */
	struct chunk *next, *prev;      /* a free chunk's list links, in its payload */
};
_Static_assert(offsetof(struct chunk, next) == CH_HDR, "the links are payload");

struct pool {
	pthread_mutex_t lock;
	uintptr_t base, end;    /* an mspace's region as the title gave it; 0 for the heap */
	size_t in_use, peak, system;
	struct chunk *bins[NBINS];
	bool live, grows;
	const char *what;
};

/* the test's control: a free that does not merge its neighbours (test_libc_core) */
bool ariel_heap_control_no_merge;

static inline uint64_t csize(const struct chunk *c) { return c->size & ~(uint64_t)CH_FLAGS; }
static inline struct chunk *cnext(struct chunk *c) { return (struct chunk *)((char *)c + csize(c)); }
static inline uintptr_t align_up(uintptr_t v, uintptr_t a) { return (v + a - 1) & ~(a - 1); }

static unsigned bin_of(uint64_t size)
{
	return 63u - (unsigned)__builtin_clzll(size);
}

static void bin_put(struct pool *p, struct chunk *c)
{
	unsigned b = bin_of(csize(c));
	c->size &= ~(uint64_t)CH_USED;
	c->next = p->bins[b];
	c->prev = NULL;
	if (c->next)
		c->next->prev = c;
	p->bins[b] = c;
}

static void bin_take(struct pool *p, struct chunk *c)
{
	unsigned b = bin_of(csize(c));
	if (c->prev)
		c->prev->next = c->next;
	else
		p->bins[b] = c->next;
	if (c->next)
		c->next->prev = c->prev;
}

static void chunk_init(struct chunk *c, struct pool *p, uint64_t size, uint64_t prev_size)
{
	c->size = size;
	c->prev_size = prev_size;
	c->pool = p;
	c->check = (uint64_t)(uintptr_t)c ^ CH_MAGIC;
}

/* a region [start, end) joins the pool: one free chunk and the fence */
static bool region_add(struct pool *p, uintptr_t start, uintptr_t end)
{
	start = align_up(start, CH_ALIGN);
	end &= ~(uintptr_t)(CH_ALIGN - 1);
	if (end <= start || end - start < CH_HDR + CH_MIN)
		return false;
	struct chunk *c = (struct chunk *)start, *f = (struct chunk *)(end - CH_HDR);
	chunk_init(c, p, end - CH_HDR - start, 0);
	chunk_init(f, p, CH_HDR | CH_USED | CH_FENCE, csize(c));
	bin_put(p, c);
	p->system += end - start;
	return true;
}

static struct chunk *chunk_of(const void *ptr)
{
	struct chunk *c = (struct chunk *)((char *)ptr - CH_HDR);
	if (((uintptr_t)ptr & (CH_ALIGN - 1)) || c->check != ((uint64_t)(uintptr_t)c ^ CH_MAGIC) ||
	    (c->size & (CH_USED | CH_FENCE)) != CH_USED)
		return NULL;
	return c;
}

/* the size a request needs, header included; 0 when it overflows */
static uint64_t need_of(size_t size)
{
	if (size > SIZE_MAX - CH_HDR - CH_ALIGN)
		return 0;
	uint64_t n = align_up(size ? size : 1, CH_ALIGN) + CH_HDR;
	return n < CH_MIN ? CH_MIN : n;
}

/* the tail of a used chunk beyond 'need' becomes free when it can hold a chunk */
static void split_tail(struct pool *p, struct chunk *c, uint64_t need)
{
	uint64_t have = csize(c);
	if (have - need < CH_MIN)
		return;
	struct chunk *t = (struct chunk *)((char *)c + need);
	c->size = need | CH_USED;
	chunk_init(t, p, have - need, need);
	struct chunk *n = cnext(t);
	if (!(n->size & CH_USED) && !ariel_heap_control_no_merge) {
		bin_take(p, n);
		t->size += csize(n);
	}
	cnext(t)->prev_size = csize(t);
	bin_put(p, t);
}

/* c, free and taken out of its list, holds a payload of 'need' at an address aligned to 'align' */
static struct chunk *carve(struct pool *p, struct chunk *c, uint64_t need, uintptr_t align)
{
	uintptr_t pay = (uintptr_t)c + CH_HDR, at = align_up(pay, align);
	if (at != pay && at - pay < CH_MIN)
		at = align_up(pay + CH_MIN, align);
	uint64_t lead = at - pay;
	if (lead) {
		uint64_t total = csize(c);
		struct chunk *n = (struct chunk *)((char *)c + lead);
		c->size = lead;
		chunk_init(n, p, total - lead, lead);
		cnext(n)->prev_size = csize(n);
		bin_put(p, c);
		c = n;
	}
	c->size |= CH_USED;
	split_tail(p, c, need);
	cnext(c)->prev_size = csize(c);
	p->in_use += csize(c);
	if (p->in_use > p->peak)
		p->peak = p->in_use;
	return c;
}

static bool fits(const struct chunk *c, uint64_t need, uintptr_t align)
{
	uintptr_t pay = (uintptr_t)c + CH_HDR, at = align_up(pay, align);
	if (at != pay && at - pay < CH_MIN)
		at = align_up(pay + CH_MIN, align);
	return at - CH_HDR + need <= (uintptr_t)c + csize(c);
}

static int heap_grow(struct pool *p, uint64_t need, uintptr_t align);

/* a payload of 'size' bytes aligned to 'align' (a power of two), or NULL; the caller holds the lock */
static void *pool_alloc(struct pool *p, size_t size, uintptr_t align)
{
	if (align < CH_ALIGN)
		align = CH_ALIGN;
	uint64_t need = need_of(size);
	if (!need || align > (uintptr_t)1 << 40)
		return NULL;
	for (int tries = 0; tries < 2; tries++) {
		for (unsigned b = bin_of(need); b < NBINS; b++)
			for (struct chunk *c = p->bins[b]; c; c = c->next)
				if (fits(c, need, align)) {
					bin_take(p, c);
					return (char *)carve(p, c, need, align) + CH_HDR;
				}
		if (!p->grows || heap_grow(p, need, align))
			break;
	}
	return NULL;
}

static void pool_free(struct pool *p, struct chunk *c)
{
	p->in_use -= csize(c);
	c->size &= ~(uint64_t)CH_USED;
	if (!ariel_heap_control_no_merge) {
		struct chunk *n = cnext(c);
		if (!(n->size & CH_USED)) {
			bin_take(p, n);
			c->size += csize(n);
		}
		if (c->prev_size) {
			struct chunk *b = (struct chunk *)((char *)c - c->prev_size);
			if (!(b->size & CH_USED)) {
				bin_take(p, b);
				b->size += csize(c);
				c = b;
			}
		}
	}
	cnext(c)->prev_size = csize(c);
	bin_put(p, c);
}

/* the chunk of a payload this pool gave, or a stop naming the call (a bad pointer would corrupt
 * the heap; the PS5's libc aborts on one too, its behaviour not measured) */
static struct chunk *owned(struct pool *p, const void *ptr, const char *fn)
{
	struct chunk *c = chunk_of(ptr);
	if (!c || (p && c->pool != p)) {
		char why[160];
		snprintf(why, sizeof why, "%s(%p): not a live allocation of %s\n", fn, ptr, p ? p->what : "Ariel's heap");
		ariel_stop(why);
	}
	return c;
}

static void *pool_realloc(struct pool *p, void *ptr, size_t size)
{
	struct chunk *c = owned(p, ptr, "realloc");
	p = c->pool;
	uint64_t need = need_of(size);
	if (!need)
		return NULL;
	uint64_t have = csize(c);
	if (need <= have) {
		p->in_use -= have;
		split_tail(p, c, need);
		p->in_use += csize(c);
		return ptr;
	}
	struct chunk *n = cnext(c);
	if (!(n->size & CH_USED) && have + csize(n) >= need) {
		bin_take(p, n);
		p->in_use -= have;
		c->size += csize(n);
		cnext(c)->prev_size = csize(c);
		split_tail(p, c, need);
		p->in_use += csize(c);
		if (p->in_use > p->peak)
			p->peak = p->in_use;
		return ptr;
	}
	void *q = pool_alloc(p, size, CH_ALIGN);
	if (!q)
		return NULL;
	memcpy(q, ptr, have - CH_HDR);
	pool_free(p, c);
	return q;
}

/* ---- the heap: malloc and the rest, on the title's flexible memory ---- */

/* The heap grows by flexible maps of at least HEAP_STEP (Ariel's figure: the PS5's libc sizes its
 * heap from sceLibcParam, and a stub title has none, sdk/PROPOSAL-libc-internal.md), CPU
 * read / write (prot 0x3), named for sceKernelVirtualQuery. */
#define HEAP_STEP       (16ull << 20)
#define PS5_PAGE        0x4000ull

int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name);

static struct pool g_heap = { .lock = PTHREAD_MUTEX_INITIALIZER, .live = true, .grows = true, .what = "Ariel's heap" };

static int heap_grow(struct pool *p, uint64_t need, uintptr_t align)
{
	uint64_t len = align_up(need + align + CH_HDR + CH_MIN, PS5_PAGE);
	if (len < HEAP_STEP)
		len = HEAP_STEP;
	void *a = NULL;
	int r = sceKernelMapNamedFlexibleMemory(&a, len, 0x3, 0, "ariel libc heap");
	if (r) {
		printf("[libc] the heap cannot grow by %#" PRIx64 " (%#x); %#zx in use\n", len, r, p->in_use);
		return -1;
	}
	return region_add(p, (uintptr_t)a, (uintptr_t)a + len) ? 0 : -1;
}

/* Ariel's own callers (realpath with a null buffer, strdup): memory the title frees with free() */
void *ariel_heap_malloc(size_t n)
{
	pthread_mutex_lock(&g_heap.lock);
	void *r = pool_alloc(&g_heap, n, CH_ALIGN);
	pthread_mutex_unlock(&g_heap.lock);
	return r;
}

/* malloc(n): n 0 gives a unique minimal block (FreeBSD's jemalloc); ENOMEM and NULL on failure */
void *ariel_malloc(size_t n)
{
	ARIEL_CALL_HOT("%#zx", n);
	void *r = ariel_heap_malloc(n);
	if (!r)
		set_errno(BSD_ENOMEM);
	return r;
}

void ariel_free(void *ptr)
{
	ARIEL_CALL_HOT("%p", ptr);
	if (!ptr)
		return;
	pthread_mutex_lock(&g_heap.lock);
	pool_free(&g_heap, owned(&g_heap, ptr, "free"));
	pthread_mutex_unlock(&g_heap.lock);
}

/* calloc(n, size): an overflowing product ENOMEM and NULL (FreeBSD's jemalloc; AnyPS5
 * FileAndHeap.cpp:1022 NULL) */
void *ariel_calloc(size_t n, size_t size)
{
	ARIEL_CALL_HOT("%#zx, %#zx", n, size);
	if (size && n > SIZE_MAX / size) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	void *r = ariel_heap_malloc(n * size);
	if (!r)
		set_errno(BSD_ENOMEM);
	else
		memset(r, 0, n * size);
	return r;
}

/* realloc(ptr, n): a null ptr is malloc; n 0 frees and returns NULL (AnyPS5 Mspace.cpp:208, the
 * same rule for the mspaces); on failure the block stays and ENOMEM */
void *ariel_realloc(void *ptr, size_t n)
{
	ARIEL_CALL_HOT("%p, %#zx", ptr, n);
	if (!ptr)
		return ariel_malloc(n);
	if (!n) {
		ariel_free(ptr);
		return NULL;
	}
	pthread_mutex_lock(&g_heap.lock);
	void *r = pool_realloc(&g_heap, ptr, n);
	pthread_mutex_unlock(&g_heap.lock);
	if (!r)
		set_errno(BSD_ENOMEM);
	return r;
}

static bool pow2(size_t a) { return a && !(a & (a - 1)); }

/* posix_memalign(out, align, n): EINVAL (returned, errno kept) for an alignment below
 * sizeof(void *) or not a power of two, ENOMEM when no block (POSIX; AnyPS5
 * FileAndHeap.cpp:1030-1031) */
int ariel_posix_memalign(void **out, size_t align, size_t n)
{
	ARIEL_CALL_HOT("%p, %#zx, %#zx", (void *)out, align, n);
	if (!out || align < sizeof(void *) || !pow2(align))
		return BSD_EINVAL;
	pthread_mutex_lock(&g_heap.lock);
	void *r = pool_alloc(&g_heap, n, align);
	pthread_mutex_unlock(&g_heap.lock);
	if (!r)
		return BSD_ENOMEM;
	*out = r;
	return 0;
}

/* aligned_alloc(align, n): C11; a non-power-of-two alignment EINVAL and NULL (FreeBSD's
 * jemalloc), no block ENOMEM and NULL */
void *ariel_aligned_alloc(size_t align, size_t n)
{
	ARIEL_CALL_HOT("%#zx, %#zx", align, n);
	if (!pow2(align)) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	pthread_mutex_lock(&g_heap.lock);
	void *r = pool_alloc(&g_heap, n, align);
	pthread_mutex_unlock(&g_heap.lock);
	if (!r)
		set_errno(BSD_ENOMEM);
	return r;
}

/* malloc_usable_size(ptr): the payload's bytes; 0 for NULL */
size_t ariel_malloc_usable_size(const void *ptr)
{
	ARIEL_CALL_HOT("%p", ptr);
	if (!ptr)
		return 0;
	return csize(owned(&g_heap, ptr, "malloc_usable_size")) - CH_HDR;
}

/* ---- sceLibcMspace*: the allocator above over a region the title hands
 * (research/clean-room/libc.md section 8) ----
 *
 * The handle is the region's base. Each live mspace has a pool in a fixed table (Ariel's own
 * memory, nothing of it in the title's region); the region's first MSPACE_RESERVED bytes are left
 * unused (spec section 12 item 5, Ariel's choice) and the rest is one allocator region. A region
 * may lie wholly inside a live one (a block turned into a nested mspace), never across one. */

#define MSPACE_SLOTS     64     /* live mspaces at once: Ariel's choice (spec section 8) */
#define MSPACE_RESERVED  64u    /* bytes kept at the region's start: Ariel's choice (spec 12 item 5) */

static struct pool g_ms_pool[MSPACE_SLOTS];
static char g_ms_label[MSPACE_SLOTS][48];
static pthread_mutex_t g_ms_table = PTHREAD_MUTEX_INITIALIZER;

/* the live mspace a handle names, or NULL */
static struct pool *ms_lookup(const void *handle)
{
	struct pool *found = NULL;
	if (!handle)
		return NULL;
	pthread_mutex_lock(&g_ms_table);
	for (unsigned i = 0; i < MSPACE_SLOTS && !found; i++)
		if (g_ms_pool[i].live && g_ms_pool[i].base == (uintptr_t)handle)
			found = &g_ms_pool[i];
	pthread_mutex_unlock(&g_ms_table);
	return found;
}

void *sceLibcMspaceCreate(const char *name, void *base, size_t capacity, unsigned flags)
{
	ARIEL_CALL("\"%s\", %p, %#zx, %#x", name ? name : "(null)", base, capacity, flags);
	uintptr_t lo = (uintptr_t)base;
	/* bit 0 alone is defined (the caller's promise of single-threaded use); Ariel locks anyway */
	if (!lo || (lo & 15) || (flags & ~1u) || capacity > UINTPTR_MAX - lo || capacity < MSPACE_RESERVED) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	uintptr_t hi = lo + capacity;
	pthread_mutex_lock(&g_ms_table);
	struct pool *slot = NULL;
	for (unsigned i = 0; i < MSPACE_SLOTS; i++) {
		struct pool *o = &g_ms_pool[i];
		if (!o->live) {
			if (!slot)
				slot = o;
			continue;
		}
		bool crosses = lo < o->end && o->base < hi;
		bool nested = lo > o->base && hi <= o->end;
		if (crosses && !nested) {
			pthread_mutex_unlock(&g_ms_table);
			set_errno(BSD_EINVAL);
			return NULL;
		}
	}
	if (!slot) {
		pthread_mutex_unlock(&g_ms_table);
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	unsigned idx = (unsigned)(slot - g_ms_pool);
	memset(slot, 0, sizeof *slot);
	pthread_mutex_init(&slot->lock, NULL);
	slot->base = lo;
	slot->end = hi;
	snprintf(g_ms_label[idx], sizeof g_ms_label[idx], "mspace \"%s\"", name ? name : "");
	slot->what = g_ms_label[idx];
	if (!region_add(slot, lo + MSPACE_RESERVED, hi)) {
		pthread_mutex_destroy(&slot->lock);
		pthread_mutex_unlock(&g_ms_table);
		set_errno(BSD_EINVAL);
		return NULL;
	}
	slot->live = true;
	pthread_mutex_unlock(&g_ms_table);
	printf("[libc] %s: %p, %#zx bytes\n", slot->what, base, capacity);
	return base;
}

int sceLibcMspaceDestroy(void *handle)
{
	ARIEL_CALL_HOT("%p", handle);
	int r = -1;
	pthread_mutex_lock(&g_ms_table);
	for (unsigned i = 0; i < MSPACE_SLOTS; i++)
		if (handle && g_ms_pool[i].live && g_ms_pool[i].base == (uintptr_t)handle) {
			g_ms_pool[i].live = false;
			pthread_mutex_destroy(&g_ms_pool[i].lock);
			r = 0;
			break;
		}
	pthread_mutex_unlock(&g_ms_table);
	return r;
}

void *sceLibcMspaceMalloc(void *handle, size_t n)
{
	ARIEL_CALL_HOT("%p, %#zx", handle, n);
	struct pool *p = ms_lookup(handle);
	if (!p) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	pthread_mutex_lock(&p->lock);
	void *r = pool_alloc(p, n, CH_ALIGN);
	pthread_mutex_unlock(&p->lock);
	if (!r)
		set_errno(BSD_ENOMEM);
	return r;
}

void sceLibcMspaceFree(void *handle, void *ptr)
{
	ARIEL_CALL_HOT("%p, %p", handle, ptr);
	if (!ptr)
		return;
	struct pool *p = ms_lookup(handle);
	if (!p) {
		set_errno(BSD_EINVAL);
		return;
	}
	pthread_mutex_lock(&p->lock);
	pool_free(p, owned(p, ptr, "sceLibcMspaceFree"));
	pthread_mutex_unlock(&p->lock);
}

void *sceLibcMspaceCalloc(void *handle, size_t n, size_t size)
{
	ARIEL_CALL_HOT("%p, %#zx, %#zx", handle, n, size);
	if (size && n > SIZE_MAX / size) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	void *r = sceLibcMspaceMalloc(handle, n * size);
	if (r)
		memset(r, 0, n * size);
	return r;
}

void *sceLibcMspaceRealloc(void *handle, void *ptr, size_t n)
{
	ARIEL_CALL_HOT("%p, %p, %#zx", handle, ptr, n);
	if (!ptr)
		return sceLibcMspaceMalloc(handle, n);
	if (!n) {
		sceLibcMspaceFree(handle, ptr);
		return NULL;
	}
	struct pool *p = ms_lookup(handle);
	if (!p) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	pthread_mutex_lock(&p->lock);
	owned(p, ptr, "sceLibcMspaceRealloc");
	void *r = pool_realloc(p, ptr, n);
	pthread_mutex_unlock(&p->lock);
	if (!r)
		set_errno(BSD_ENOMEM);
	return r;
}

/* posix_memalign's contract (POSIX): the error is the answer, errno untouched (spec 12 item 6) */
int sceLibcMspacePosixMemalign(void *handle, void **out, size_t align, size_t n)
{
	ARIEL_CALL_HOT("%p, %p, %#zx, %#zx", handle, (void *)out, align, n);
	if (!out || align < 8 || !pow2(align))
		return BSD_EINVAL;
	struct pool *p = ms_lookup(handle);
	if (!p)
		return BSD_EINVAL;
	pthread_mutex_lock(&p->lock);
	void *r = pool_alloc(p, n, align);
	pthread_mutex_unlock(&p->lock);
	if (!r)
		return BSD_ENOMEM;
	*out = r;
	return 0;
}

/* no handle: the block may belong to any live mspace */
size_t sceLibcMspaceMallocUsableSize(const void *ptr)
{
	ARIEL_CALL_HOT("%p", ptr);
	if (!ptr)
		return 0;
	struct chunk *c = chunk_of(ptr);
	bool known = false;
	if (c) {
		pthread_mutex_lock(&g_ms_table);
		known = c->pool >= g_ms_pool && c->pool < g_ms_pool + MSPACE_SLOTS && c->pool->live;
		pthread_mutex_unlock(&g_ms_table);
	}
	if (!known) {
		char why[128];
		snprintf(why, sizeof why, "sceLibcMspaceMallocUsableSize(%p): not a live block of any mspace\n", ptr);
		ariel_stop(why);
		return 0;
	}
	return csize(c) - CH_HDR;
}

/* the test's view of the counters: a null handle the heap, a live one its mspace, else 0 and 0 */
void ariel_heap_stats(void *mspace, size_t *in_use, size_t *system)
{
	struct pool *p = mspace ? ms_lookup(mspace) : &g_heap;
	*in_use = 0;
	*system = 0;
	if (!p)
		return;
	pthread_mutex_lock(&p->lock);
	*in_use = p->in_use;
	*system = p->system;
	pthread_mutex_unlock(&p->lock);
}

/* ---- thin functions with code of their own ---- */

/* glibc's call with the title's errno: a value glibc sets is copied (ERANGE 34 and EINVAL 22 are
 * the same numbers on FreeBSD), the host's errno is put back */
#define WITH_ERRNO(type, call) \
	do { \
		int saved_ = errno; \
		errno = 0; \
		type r_ = call; \
		if (errno) \
			set_errno(errno); \
		errno = saved_; \
		return r_; \
	} while (0)

long ariel_strtol(const char *s, char **end, int base) { WITH_ERRNO(long, strtol(s, end, base)); }
long long ariel_strtoll(const char *s, char **end, int base) { WITH_ERRNO(long long, strtoll(s, end, base)); }
unsigned long ariel_strtoul(const char *s, char **end, int base) { WITH_ERRNO(unsigned long, strtoul(s, end, base)); }
unsigned long long ariel_strtoull(const char *s, char **end, int base) { WITH_ERRNO(unsigned long long, strtoull(s, end, base)); }
double ariel_strtod(const char *s, char **end) { WITH_ERRNO(double, strtod(s, end)); }
float ariel_strtof(const char *s, char **end) { WITH_ERRNO(float, strtof(s, end)); }
long double ariel_strtold(const char *s, char **end) { WITH_ERRNO(long double, strtold(s, end)); }
long ariel_wcstol(const wchar_t *s, wchar_t **end, int base) { WITH_ERRNO(long, wcstol(s, end, base)); }
long long ariel_wcstoll(const wchar_t *s, wchar_t **end, int base) { WITH_ERRNO(long long, wcstoll(s, end, base)); }
unsigned long ariel_wcstoul(const wchar_t *s, wchar_t **end, int base) { WITH_ERRNO(unsigned long, wcstoul(s, end, base)); }
unsigned long long ariel_wcstoull(const wchar_t *s, wchar_t **end, int base) { WITH_ERRNO(unsigned long long, wcstoull(s, end, base)); }
double ariel_wcstod(const wchar_t *s, wchar_t **end) { WITH_ERRNO(double, wcstod(s, end)); }
float ariel_wcstof(const wchar_t *s, wchar_t **end) { WITH_ERRNO(float, wcstof(s, end)); }
long double ariel_wcstold(const wchar_t *s, wchar_t **end) { WITH_ERRNO(long double, wcstold(s, end)); }

/* strdup / strndup: the copy in the title's heap (it frees it with free()); ENOMEM on failure */
char *ariel_strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *r = ariel_heap_malloc(n);
	if (!r) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	return memcpy(r, s, n);
}

char *ariel_strndup(const char *s, size_t max)
{
	size_t n = strnlen(s, max);
	char *r = ariel_heap_malloc(n + 1);
	if (!r) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	memcpy(r, s, n);
	r[n] = 0;
	return r;
}

/* FreeBSD's classification helpers behind <math.h>'s macros: 1 or 0 (glibc's __isinff gives -1
 * for -inf). AnyPS5 6c1efc7 core/libs/prx/libc/src/Math.cpp:942-944, 3724 (level 3). */
int ariel_isfinite(double x) { return __builtin_isfinite(x) ? 1 : 0; }
int ariel_isfinitef(float x) { return __builtin_isfinite(x) ? 1 : 0; }
int ariel_isinff(float x) { return __builtin_isinf(x) ? 1 : 0; }
int ariel_isnormal(double x) { return __builtin_isnormal(x) ? 1 : 0; }
int ariel_isnormalf(float x) { return __builtin_isnormal(x) ? 1 : 0; }

/* rand / srand (research/clean-room/libc.md section 7, rank 6): one 64-bit state for the process,
 * 1 at start; each rand steps it (state * 0x5851F42D4C957F2D + 1 mod 2^64) and answers bits 32..61
 * of the new state; srand sets the state to the seed. A compare-and-swap loop keeps concurrent
 * callers from losing a step (the implementer's choice the spec leaves). */
static uint64_t g_rand_state = 1;

int ariel_rand(void)
{
	uint64_t cur = __atomic_load_n(&g_rand_state, __ATOMIC_RELAXED), nxt;
	do
		nxt = cur * 0x5851F42D4C957F2Dull + 1;
	while (!__atomic_compare_exchange_n(&g_rand_state, &cur, nxt, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED));
	return (int)((nxt >> 32) & 0x3FFFFFFF);
}

void ariel_srand(unsigned seed)
{
	__atomic_store_n(&g_rand_state, (uint64_t)seed, __ATOMIC_RELAXED);
}

/* ---- strncasecmp, strlcpy / strlcat, the multibyte calls, the wide string calls, lldiv
 * (research/clean-room/libc.md sections 5 and 7) ----
 *
 * The PS5's wchar_t is 16 bits (research/clean-room/libc.md section 2, rank 6), so these take
 * and give 16-bit units, never glibc's 32-bit wchar_t. */

#define BSD_EILSEQ      86

/* strncasecmp (research/clean-room/libc.md section 7, rank 6): at most n bytes, only A-Z folded,
 * bytes unsigned, the answer's sign only (-1, 0, 1) */
int ariel_strncasecmp(const char *a, const char *b, size_t n)
{
	const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
	for (size_t i = 0; i < n; i++) {
		unsigned cx = (unsigned)(x[i] - 'A') < 26u ? x[i] + 32u : x[i];
		unsigned cy = (unsigned)(y[i] - 'A') < 26u ? y[i] + 32u : y[i];
		if (cx != cy)
			return cx < cy ? -1 : 1;
		if (!cx)
			break;
	}
	return 0;
}

/* strlcpy / strlcat: FreeBSD's contract (strlcpy(3), rank 3): the answer is the length tried;
 * the result cut to size - 1 and terminated when size > 0 */
size_t ariel_strlcpy(char *dst, const char *src, size_t size)
{
	size_t len = strlen(src);
	if (size) {
		size_t keep = len < size ? len : size - 1;
		memcpy(dst, src, keep);
		dst[keep] = 0;
	}
	return len;
}

size_t ariel_strlcat(char *dst, const char *src, size_t size)
{
	size_t used = strnlen(dst, size);
	if (used == size)       /* no terminator within size: nothing appended */
		return size + strlen(src);
	return used + ariel_strlcpy(dst + used, src, size - used);
}

/* ---- multibyte: UTF-8 of 1 to 3 bytes to one 16-bit unit (research/clean-room/libc.md
 * section 5) ----
 *
 * The title's mbstate_t: Ariel's own layout in its first 8 bytes (the spec allows 16): the bytes
 * of the current character seen so far, the length that character needs, and the bits gathered.
 * All zero is the initial state. A call that answers (size_t)-1 leaves the state as it was before
 * the call (the spec leaves it to the implementer). */
struct mb_progress {
	uint8_t seen;           /* bytes of the pending character consumed, 0 = initial */
	uint8_t length;         /* its total length, 2 or 3 while pending */
	uint16_t reserved;
	uint32_t bits;          /* the code bits gathered so far */
};
_Static_assert(sizeof(struct mb_progress) <= 16, "Ariel reads at most 16 bytes of the title's mbstate_t");

#define MB_BAD          ((size_t)-1)
#define MB_MORE         ((size_t)-2)

static void mb_read(struct mb_progress *m, const void *state)
{
	memcpy(m, state, sizeof *m);
	/* anything this code never writes is taken as the initial state */
	if (!m->seen || m->length < 2 || m->length > 3 || m->seen >= m->length)
		memset(m, 0, sizeof *m);
}

static void mb_write(void *state, const struct mb_progress *m) { memcpy(state, m, sizeof *m); }

/* feeds up to n bytes to the character in progress: the bytes used by this call when a character
 * completes (0 when it is the null character, *unit set), MB_MORE when n ran out first (*m holds
 * the progress), MB_BAD on an invalid byte (*m untouched). Bytes are read one by one and each is
 * judged before the next is read, so a terminator inside a sequence stops the read there. */
static size_t mb_feed(struct mb_progress *m, const unsigned char *s, size_t n, uint16_t *unit)
{
	struct mb_progress w = *m;
	for (size_t i = 0; i < n; i++) {
		unsigned b = s[i];
		if (!w.seen) {
			if (b < 0x80)
				w.length = 1, w.bits = b;
			else if (b >= 0xC0 && b <= 0xDF)
				w.length = 2, w.bits = b & 0x1F;
			else if (b >= 0xE0 && b <= 0xEF)
				w.length = 3, w.bits = b & 0x0F;
			else
				return MB_BAD;
		} else if ((b & 0xC0) == 0x80) {
			w.bits = w.bits << 6 | (b & 0x3F);
		} else {
			return MB_BAD;
		}
		if (++w.seen == w.length) {
			*unit = (uint16_t)w.bits;
			memset(m, 0, sizeof *m);
			return w.bits ? i + 1 : 0;
		}
	}
	*m = w;
	return MB_MORE;
}

/* each converting call's own state for a title that passes none (C11 7.29.6.3, 7.22.7), per
 * thread under a pthread key (no __thread here: system/Makefile) */
struct mb_own { struct mb_progress mbrtowc, mbtowc, mbrlen, mbsrtowcs; };
static pthread_key_t g_mb_key;
static pthread_once_t g_mb_once = PTHREAD_ONCE_INIT;
static void mb_key_make(void) { pthread_key_create(&g_mb_key, free); }

static struct mb_own *mb_own(void)
{
	pthread_once(&g_mb_once, mb_key_make);
	struct mb_own *o = pthread_getspecific(g_mb_key);
	if (!o) {
		o = calloc(1, sizeof *o);
		if (!o)
			ariel_stop("libSceLibcInternal: no memory for a thread's multibyte states\n");
		pthread_setspecific(g_mb_key, o);
	}
	return o;
}

/* one step on a state in the title's memory or Ariel's: MB_BAD sets EILSEQ */
static size_t mb_step(void *state, const char *src, size_t n, uint16_t *unit)
{
	struct mb_progress m;
	mb_read(&m, state);
	size_t r = mb_feed(&m, (const unsigned char *)src, n, unit);
	if (r == MB_BAD) {
		set_errno(BSD_EILSEQ);
		return r;
	}
	mb_write(state, &m);
	return r;
}

size_t ariel_mbrtowc(uint16_t *dst, const char *src, size_t n, void *state)
{
	if (!state)
		state = &mb_own()->mbrtowc;
	if (!src) {             /* as mbrtowc(NULL, "", 1, state) (C11 7.29.6.3.2) */
		dst = NULL;
		src = "";
		n = 1;
	}
	uint16_t u = 0;
	size_t r = mb_step(state, src, n, &u);
	if (r != MB_BAD && r != MB_MORE && dst)
		*dst = u;
	return r;
}

/* mbtowc: its own state; a null source resets it; at most 3 bytes looked at; an unfinished
 * character -1 with errno untouched, its bytes kept for the next call (spec section 5, rank 6) */
int ariel_mbtowc(uint16_t *dst, const char *src, size_t n)
{
	struct mb_progress *own = &mb_own()->mbtowc;
	if (!src) {
		memset(own, 0, sizeof *own);
		return 0;
	}
	uint16_t u = 0;
	size_t r = mb_step(own, src, n > 3 ? 3 : n, &u);
	if (r == MB_BAD || r == MB_MORE)
		return -1;
	if (dst)
		*dst = u;
	return (int)r;
}

/* wcrtomb: a 16-bit unit to UTF-8 (1 to 3 bytes; a surrogate is encoded as it is); a null
 * destination gives 1 (AnyPS5 Multibyte.cpp:22-38, 153-156). The state is not read. */
size_t ariel_wcrtomb(char *dst, uint32_t unit, void *state)
{
	(void)state;
	uint16_t u = (uint16_t)unit;
	if (!dst)
		return 1;
	if (u < 0x80) {
		dst[0] = (char)u;
		return 1;
	}
	if (u < 0x800) {
		dst[0] = (char)(0xc0 | (u >> 6));
		dst[1] = (char)(0x80 | (u & 0x3f));
		return 2;
	}
	dst[0] = (char)(0xe0 | (u >> 12));
	dst[1] = (char)(0x80 | ((u >> 6) & 0x3f));
	dst[2] = (char)(0x80 | (u & 0x3f));
	return 3;
}

/* wcschr: the first unit equal to c, the terminator itself when c is 0 (AnyPS5 Strings.cpp:998) */
uint16_t *ariel_wcschr(const uint16_t *s, uint32_t c)
{
	uint16_t u = (uint16_t)c;
	for (;; s++) {
		if (*s == u)
			return (uint16_t *)s;
		if (!*s)
			return NULL;
	}
}

/* wmemmove: n 16-bit units (AnyPS5 Strings.cpp:819-822) */
uint16_t *ariel_wmemmove(uint16_t *dst, const uint16_t *src, size_t n)
{
	if (n)
		memmove(dst, src, n * sizeof *dst);
	return dst;
}

/* lldiv (research/clean-room/libc.md section 7): the quotient toward zero (C11 7.22.6.2); a
 * divisor of -1 negates with wrap-around (LLONG_MIN / -1 is LLONG_MIN, remainder 0, rank 6); a
 * divisor of 0 faults on the console as x86 idiv does, so the run stops (Ariel's choice) */
typedef struct { long long quot, rem; } ariel_lldiv_t;

ariel_lldiv_t ariel_lldiv(long long num, long long den)
{
	ariel_lldiv_t r = { 0, 0 };
	if (!den) {
		ariel_stop("lldiv: a divisor of 0 (the console faults, as x86 idiv does)\n");
		return r;
	}
	if (den == -1) {
		r.quot = (long long)(0ull - (unsigned long long)num);
		return r;
	}
	r.quot = num / den;
	r.rem = num % den;
	return r;
}

/* ---- the narrow class calls, "C" locale (research/clean-room/libc.md section 3) ----
 *
 * The console answers a class call with the character's class bits ANDed with the call's mask
 * (rank 6). Membership is the C locale's (C11 7.4); bytes 128..255 have no class. */
enum {
	NC_HEX = 0x01, NC_UPPER = 0x02, NC_BLANK = 0x04, NC_PUNCT = 0x08, NC_LOWER = 0x10,
	NC_DIGIT = 0x20, NC_CTLSPACE = 0x40, NC_CNTRL = 0x80, NC_TAB = 0x400,
};

static unsigned c_locale_bits(unsigned b)
{
	if (b >= 0x80)
		return 0;
	unsigned bits = 0;
	bool digit = b - '0' < 10u, upper = b - 'A' < 26u, lower = b - 'a' < 26u;
	if (b < 0x20 || b == 0x7F)
		bits |= NC_CNTRL;
	if (b == ' ')
		bits |= NC_BLANK;
	if (b - '\t' < 5u)
		bits |= NC_CTLSPACE;
	if (b == '\t')
		bits |= NC_TAB;
	if (digit)
		bits |= NC_DIGIT | NC_HEX;
	if (upper)
		bits |= NC_UPPER | (b <= 'F' ? NC_HEX : 0);
	if (lower)
		bits |= NC_LOWER | (b <= 'f' ? NC_HEX : 0);
	if (b > 0x20 && b < 0x7F && !digit && !upper && !lower)
		bits |= NC_PUNCT;
	return bits;
}

/* the class of c, or a stop outside -128..255 (the console reads past its table: Ariel's choice);
 * -128..-1 stand for the bytes 128..255 (EOF among them), which have none */
static unsigned narrow_bits(int c, const char *call)
{
	if (c < -128 || c > 255) {
		char why[96];
		snprintf(why, sizeof why, "%s(%d): outside -128..255, the console reads past its class table\n", call, c);
		ariel_stop(why);
		return 0;
	}
	return c < 0 ? 0 : c_locale_bits((unsigned)c);
}

int ariel_isalnum(int c) { return (int)(narrow_bits(c, "isalnum") & (NC_UPPER | NC_LOWER | NC_DIGIT)); }
int ariel_isalpha(int c) { return (int)(narrow_bits(c, "isalpha") & (NC_UPPER | NC_LOWER)); }
int ariel_iscntrl(int c) { return (int)(narrow_bits(c, "iscntrl") & NC_CNTRL); }
int ariel_islower(int c) { return (int)(narrow_bits(c, "islower") & NC_LOWER); }
int ariel_isprint(int c) { return (int)(narrow_bits(c, "isprint") & (NC_UPPER | NC_LOWER | NC_DIGIT | NC_PUNCT | NC_BLANK)); }
int ariel_ispunct(int c) { return (int)(narrow_bits(c, "ispunct") & NC_PUNCT); }
int ariel_isspace(int c) { return (int)(narrow_bits(c, "isspace") & (NC_BLANK | NC_CTLSPACE)); }
int ariel_isupper(int c) { return (int)(narrow_bits(c, "isupper") & NC_UPPER); }
int ariel_isxdigit(int c) { return (int)(narrow_bits(c, "isxdigit") & NC_HEX); }

/* only A-Z / a-z change; every other value in range comes back as it is, negatives included */
int ariel_tolower(int c)
{
	narrow_bits(c, "tolower");
	return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

int ariel_toupper(int c)
{
	narrow_bits(c, "toupper");
	return c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
}

/* ---- the rune data and the wide class calls (research/clean-room/libc.md section 4) ----
 *
 * _DefaultRuneLocale is FreeBSD's _RuneLocale (include/runetype.h, rank 3), 4224 bytes a title's
 * inline macros read directly. Its 256 types are those of FreeBSD 11.0's
 * lib/libc/locale/table.c; they are computed here from the C locale's classes with
 * include/_ctype.h's bits, a digit and a hexadecimal letter carrying its value in the low byte. */
#define RL_SIZE         4224
#define RL_ENCODING     8
#define RL_INVALID      56
#define RL_TYPES        64
#define RL_MAPLOWER     (RL_TYPES + 256 * 8)
#define RL_MAPUPPER     (RL_MAPLOWER + 256 * 4)
#define RL_RANGES       (RL_MAPUPPER + 256 * 4)
_Static_assert(RL_MAPLOWER == 2112 && RL_MAPUPPER == 3136 && RL_RANGES == 4160, "FreeBSD _RuneLocale offsets");

/* FreeBSD include/_ctype.h */
#define CT_A    0x00000100ull   /* alpha */
#define CT_C    0x00000200ull   /* control */
#define CT_D    0x00000400ull   /* digit */
#define CT_G    0x00000800ull   /* graph */
#define CT_L    0x00001000ull   /* lower */
#define CT_P    0x00002000ull   /* punct */
#define CT_S    0x00004000ull   /* space */
#define CT_U    0x00008000ull   /* upper */
#define CT_X    0x00010000ull   /* hex digit */
#define CT_B    0x00020000ull   /* blank */
#define CT_R    0x00040000ull   /* print */
#define CT_I    0x00080000ull   /* ideogram */
#define CT_T    0x00100000ull   /* special */
#define CT_Q    0x00200000ull   /* phonogram */
#define CT_N    0x00400000ull   /* number */

unsigned char ariel_DefaultRuneLocale[RL_SIZE] __attribute__((aligned(16)));
void *ariel_CurrentRuneLocale = ariel_DefaultRuneLocale;
int ariel_mb_cur_max = 1;
int ariel_mb_sb_limit = 256;

static uint64_t rune_type_of(unsigned b)
{
	if (b >= 0x80)
		return 0;
	uint64_t t = 0;
	if (b < 0x20 || b == 0x7F)
		t |= CT_C;
	if (b - '\t' < 5u || b == ' ')
		t |= CT_S;
	if (b == '\t' || b == ' ')
		t |= CT_B;
	if (b >= 0x20 && b < 0x7F)
		t |= CT_R;
	if (b > 0x20 && b < 0x7F)
		t |= CT_G;
	if (b - '0' < 10u)
		t |= CT_D | CT_X | CT_N | (b - '0');
	else if (b - 'A' < 26u)
		t |= CT_U | CT_A | (b <= 'F' ? CT_X | (b - 'A' + 10) : 0);
	else if (b - 'a' < 26u)
		t |= CT_L | CT_A | (b <= 'f' ? CT_X | (b - 'a' + 10) : 0);
	else if (b > 0x20 && b < 0x7F)
		t |= CT_P;
	return t;
}

/* filled before any title runs (a constructor: the spec leaves the way to the implementer) */
__attribute__((constructor)) static void rune_locale_fill(void)
{
	unsigned char *rl = ariel_DefaultRuneLocale;
	memset(rl, 0, RL_SIZE);
	memcpy(rl, "RuneMagi", 8);
	memcpy(rl + RL_ENCODING, "NONE", 4);
	int32_t invalid = 0xFFFD;
	memcpy(rl + RL_INVALID, &invalid, 4);
	for (unsigned b = 0; b < 256; b++) {
		uint64_t t = rune_type_of(b);
		int32_t lo = (int32_t)(b - 'A' < 26u ? b + 32 : b), up = (int32_t)(b - 'a' < 26u ? b - 32 : b);
		memcpy(rl + RL_TYPES + 8 * b, &t, 8);
		memcpy(rl + RL_MAPLOWER + 4 * b, &lo, 4);
		memcpy(rl + RL_MAPUPPER + 4 * b, &up, 4);
	}
}

/* the type of c (below 256) in the table _CurrentRuneLocale names */
static uint64_t rune_type(uint32_t c)
{
	uint64_t t;
	memcpy(&t, (const unsigned char *)ariel_CurrentRuneLocale + RL_TYPES + 8 * c, 8);
	return t;
}

/* FreeBSD's __istype: any bit of the mask, for c below 256; nothing from 256 up (no ranges) */
static int wide_is(uint32_t c, uint64_t mask) { return c < 256 && (rune_type(c) & mask) ? 1 : 0; }

int ariel_iswalnum(uint32_t c) { return wide_is(c, CT_A | CT_N); }
int ariel_iswalpha(uint32_t c) { return wide_is(c, CT_A); }
int ariel_iswblank(uint32_t c) { return wide_is(c, CT_B); }
int ariel_iswcntrl(uint32_t c) { return wide_is(c, CT_C); }
int ariel_iswdigit(uint32_t c) { return wide_is(c, CT_D); }
int ariel_iswgraph(uint32_t c) { return wide_is(c, CT_G); }
int ariel_iswlower(uint32_t c) { return wide_is(c, CT_L); }
int ariel_iswprint(uint32_t c) { return wide_is(c, CT_R); }
int ariel_iswpunct(uint32_t c) { return wide_is(c, CT_P); }
int ariel_iswspace(uint32_t c) { return wide_is(c, CT_S); }
int ariel_iswupper(uint32_t c) { return wide_is(c, CT_U); }
int ariel_iswxdigit(uint32_t c) { return wide_is(c, CT_X); }
int ariel_iswctype(uint32_t c, uint64_t mask) { return wide_is(c, mask); }

/* wctype: FreeBSD 11.0's property names and masks (lib/libc/locale/wctype.c, rank 3), matched
 * exactly; any other name 0 */
uint64_t ariel_wctype(const char *name)
{
	static const struct { char name[10]; uint64_t mask; } props[] = {
		{ "alnum", CT_A | CT_N }, { "alpha", CT_A }, { "blank", CT_B }, { "cntrl", CT_C },
		{ "digit", CT_D }, { "graph", CT_G }, { "lower", CT_L }, { "print", CT_R },
		{ "punct", CT_P }, { "space", CT_S }, { "upper", CT_U }, { "xdigit", CT_X },
		{ "ideogram", CT_I }, { "special", CT_T }, { "phonogram", CT_Q }, { "number", CT_N },
		{ "rune", 0xFFFFFF00ull },
	};
	for (size_t i = 0; name && i < sizeof props / sizeof props[0]; i++)
		if (!strcmp(name, props[i].name))
			return props[i].mask;
	return 0;
}

static uint32_t rune_map(uint32_t c, unsigned at)
{
	if (c >= 256)
		return c;
	int32_t v;
	memcpy(&v, (const unsigned char *)ariel_CurrentRuneLocale + at + 4 * c, 4);
	return (uint32_t)v;
}

uint32_t ariel_towlower(uint32_t c) { return rune_map(c, RL_MAPLOWER); }
uint32_t ariel_towupper(uint32_t c) { return rune_map(c, RL_MAPUPPER); }

#define WEOF_16         0xFFFFFFFFu

/* btowc (spec section 4, rank 6): EOF is WEOF; else the low byte: ASCII itself; a lead byte
 * 0xC0..0xEF WEOF with errno untouched; 0x80..0xBF and 0xF0..0xFF WEOF with EILSEQ */
uint32_t ariel_btowc(int c)
{
	if (c == -1)
		return WEOF_16;
	unsigned b = (unsigned)c & 0xFF;
	if (b < 0x80)
		return b;
	if (b < 0xC0 || b > 0xEF)
		set_errno(BSD_EILSEQ);
	return WEOF_16;
}

/* wctob (rank 6): the low 16 bits; ASCII itself, anything else -1 */
int ariel_wctob(uint32_t c)
{
	uint16_t u = (uint16_t)c;
	return u < 0x80 ? u : -1;
}

/* ---- the locale group, "C" only (research/clean-room/libc.md sections 2 and 6) ----
 * Only the "C" locale exists (section 2, rank 6): collation is the code order and the transforms
 * are copies. */

/* setlocale: "C" for a null, empty or "C" name, null for any other; the category is not read */
const char *ariel_setlocale(int category, const char *name)
{
	(void)category;
	return !name || !name[0] || !strcmp(name, "C") ? "C" : NULL;
}

/* localeconv (research/clean-room/libc.md section 6): the console's libc is Dinkumware's and so is
 * its lconv, 0x90 bytes (offsets rank 6); the "C" locale's values are C11 7.11.2.1's. One object
 * for the run. */
struct dinkumware_lconv {
	const char *monetary[7];        /* 0x00: the seven monetary strings, "" */
	char fields[14];                /* 0x38: the monetary and sign fields, CHAR_MAX */
	char pad[2];
	const char *decimal_point;      /* 0x48 */
	const char *grouping;           /* 0x50 */
	const char *thousands_sep;      /* 0x58 */
	const char *frac_grouping;      /* 0x60: Dinkumware's own */
	const char *frac_sep;           /* 0x68 */
	const char *false_name;         /* 0x70 */
	const char *true_name;          /* 0x78 */
	const char *no_name;            /* 0x80 */
	const char *yes_name;           /* 0x88 */
};
_Static_assert(sizeof(struct dinkumware_lconv) == 0x90, "Dinkumware lconv size");
_Static_assert(offsetof(struct dinkumware_lconv, fields) == 0x38 &&
	       offsetof(struct dinkumware_lconv, decimal_point) == 0x48 &&
	       offsetof(struct dinkumware_lconv, false_name) == 0x70 &&
	       offsetof(struct dinkumware_lconv, yes_name) == 0x88, "Dinkumware lconv offsets");

static struct dinkumware_lconv g_lconv = {
	.monetary = { "", "", "", "", "", "", "" },
	.fields = { CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX,
		    CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX, CHAR_MAX },
	.decimal_point = ".", .grouping = "", .thousands_sep = "", .frac_grouping = "", .frac_sep = "",
	.false_name = "false", .true_name = "true", .no_name = "", .yes_name = "",
};

void *ariel_localeconv(void) { return &g_lconv; }

/* strcoll in the C locale (rank 6): unsigned byte order, the difference of the first bytes that
 * differ */
int ariel_strcoll(const char *a, const char *b)
{
	const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
	while (*x && *x == *y)
		x++, y++;
	return (int)*x - (int)*y;
}

/* strxfrm (rank 6): the length of src; with count > 0, the copy with its terminator when it fits
 * in count, else exactly count bytes */
size_t ariel_strxfrm(char *dst, const char *src, size_t count)
{
	size_t len = strlen(src);
	if (count)
		memcpy(dst, src, len < count ? len + 1 : count);
	return len;
}

/* wcscmp on 16-bit units (rank 6): unsigned, the answer -1, 0 or 1 */
int ariel_wcscmp(const uint16_t *a, const uint16_t *b)
{
	for (;; a++, b++) {
		if (*a != *b)
			return *a < *b ? -1 : 1;
		if (!*a)
			return 0;
	}
}

int ariel_wcscoll(const uint16_t *a, const uint16_t *b) { return ariel_wcscmp(a, b); }

/* wcsxfrm: strxfrm in 16-bit units */
size_t ariel_wcsxfrm(uint16_t *dst, const uint16_t *src, size_t count)
{
	size_t len = 0;
	while (src[len])
		len++;
	if (count)
		memcpy(dst, src, (len < count ? len + 1 : count) * sizeof *dst);
	return len;
}

/* mbrlen: mbrtowc with no destination, on the given state or its own; a null source resets that
 * state and answers 0 (spec section 5, rank 6) */
size_t ariel_mbrlen(const char *src, size_t n, void *state)
{
	if (!state)
		state = &mb_own()->mbrlen;
	if (!src) {
		struct mb_progress initial = { 0 };
		mb_write(state, &initial);
		return 0;
	}
	uint16_t u;
	return mb_step(state, src, n, &u);
}

/* mbsrtowcs (spec section 5, rank 6): characters of at most 3 bytes each from *src; with a
 * destination its first unit is 0 even when nothing is converted, *src is left at the next
 * character after cap units, at the bad character on an error, and null after the terminator;
 * with none, cap is ignored and *src never moves */
size_t ariel_mbsrtowcs(uint16_t *dst, const char **src, size_t cap, void *state)
{
	if (!state)
		state = &mb_own()->mbsrtowcs;
	const unsigned char *s = (const unsigned char *)*src;
	struct mb_progress m;
	mb_read(&m, state);
	if (dst)
		dst[0] = 0;
	size_t count = 0;
	for (;;) {
		if (dst && count == cap) {
			*src = (const char *)s;
			break;
		}
		uint16_t u = 0;
		size_t used = mb_feed(&m, s, 3, &u);
		if (used == MB_BAD || used == MB_MORE) {
			set_errno(BSD_EILSEQ);
			if (dst)
				*src = (const char *)s;
			return MB_BAD;
		}
		if (!used) {
			if (dst) {
				dst[count] = 0;
				*src = NULL;
			}
			break;
		}
		if (dst)
			dst[count] = u;
		count++;
		s += used;
	}
	mb_write(state, &m);
	return count;
}

/* wcstombs (spec section 5, rank 6): each unit as ariel_wcrtomb encodes it; with a destination
 * the call stops after cap bytes, even inside a character, and stores the terminator only when
 * it fits; no state */
size_t ariel_wcstombs(char *dst, const uint16_t *src, size_t cap)
{
	size_t out = 0;
	for (;; src++) {
		if (!*src) {
			if (dst && out < cap)
				dst[out] = 0;
			return out;
		}
		char enc[3];
		size_t k = ariel_wcrtomb(enc, *src, NULL);
		for (size_t i = 0; i < k; i++, out++) {
			if (!dst)
				continue;
			if (out == cap)
				return out;
			dst[out] = enc[i];
		}
	}
}
