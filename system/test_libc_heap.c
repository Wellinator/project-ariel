// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of the two libc instances' heaps (loader/module.c
 * module_load_internal, libs/kernel_rtld.c ariel_libc_internal_proc_param;
 * research/libkernel-spec/libc-heap-params.md).
 *
 * A stand-in libc.prx (test_libc_heap_mod.c) is loaded twice by the real loader code, as ariel-run
 * does: as the title's libc and as libSceLibcInternal. The title's process parameters are title I's
 * shape: a malloc replacement, a replacement for TLS, a heap size of 0 with extended allocation.
 *   1. the title's initialisers run once, and what the title wrote in its heap is still there;
 *   2. the title's libc allocates from the title's heap, libSceLibcInternal from its own, made on
 *      demand from flexible memory, with nothing mapped at start-up;
 *   3. the title's own record is what every other caller still gets, unchanged;
 *   4. a longer record than Ariel's copy is handed over cut, its size with it.
 * Controls (system/Makefile): test_libc_heap_m1, the title's record given to both instances, as
 * before, fails 1; test_libc_heap_m2, the replacements removed and the title's heap settings kept,
 * fails 2 (no memory from a heap of size 0).
 */
#define _GNU_SOURCE
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "module.h"
#include "process.h"
#include "trap.h"

#define HEAP_SIZE 0x100000ull

/* the loader's surroundings */
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(9); }
uint64_t trap_func(const char *lib, const char *nid) { printf("[trap] %s %s\n", lib, nid); return 0; }
uint64_t trap_data(const char *lib, const char *nid) { return trap_func(lib, nid); }
bool trap_contains(uint64_t a) { return false; }
void *sceKernelGetProcParam(void);

static unsigned g_flex_maps;
static uint64_t g_flex_bytes;
static uint8_t *g_flex_at;
static int map_flexible(void **addr, size_t len, int prot, int flags, const char *name)
{
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED)
		return -1;
	g_flex_maps++, g_flex_bytes += len, g_flex_at = p;
	*addr = p;
	return 0;
}
uint64_t ariel_lib_lookup(const char *lib, const char *nid)
{
	if (!strcmp(lib, "libkernel") && !strcmp(nid, "959qrazPIrg"))
		return (uint64_t)(uintptr_t)sceKernelGetProcParam;
	if (!strcmp(lib, "libkernel") && !strcmp(nid, "mL8NDH86iQI"))
		return (uint64_t)(uintptr_t)map_flexible;
	return 0;
}
bool ariel_lib_contains(uint64_t a)
{
	return a == (uint64_t)(uintptr_t)sceKernelGetProcParam || a == (uint64_t)(uintptr_t)map_flexible;
}

/* the title: its heap at one fixed place, made anew by each run of its initialiser */
static uint8_t *g_heap;
static size_t g_heap_at;
static unsigned g_inits, g_tls_inits, g_frees;
static int title_init(void)
{
	g_inits++;
	memset(g_heap, 0, HEAP_SIZE);
	g_heap_at = 0;
	return 0;
}
static int title_fini(void) { return 0; }
static void *title_malloc(size_t n)
{
	void *p = g_heap + g_heap_at;
	g_heap_at += (n + 31) & ~(size_t)31;
	return p;
}
static void title_free(void *p) { g_frees++; }
static void title_other(void) { ariel_stop("a function of the title's table this test does not use\n"); }
static int title_tls_init(void) { g_tls_inits++; return 0; }

static const uint64_t g_zero;
static const uint32_t g_one = 1;
static uint64_t g_mrep[15] = { 0x78, 2 }, g_nrep[24] = { 0xc0, 3 }, g_trep[7] = { 0x38, 1 };
static uint64_t g_lp[20] = { 0xa0, 13 | 1ull << 32 };
static uint64_t g_pp[0x140 / 8] = { 0x60, 0x54942524full };

static int g_bad, g_checks;
static void expect(const char *what, uint64_t got, uint64_t want)
{
	g_checks++;
	if (got == want)
		return;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
}
static bool in_heap(const void *p) { return (const uint8_t *)p >= g_heap && (const uint8_t *)p < g_heap + HEAP_SIZE; }

/* The shared object as a PS5 module file: the type, and three dynamic tags (module.h): the soname
 * becomes export library 0, the auxiliary name import library 1, the hash table's symbol count the
 * symbol table's size. */
static int make_prx(const char *so, const char *prx)
{
	static uint8_t b[1 << 20];
	FILE *f = fopen(so, "rb");
	size_t n = f ? fread(b, 1, sizeof b, f) : 0;
	if (f)
		fclose(f);
	if (n < sizeof(Elf64_Ehdr) || n == sizeof b)
		return -1;
	Elf64_Ehdr *eh = (Elf64_Ehdr *)(void *)b;
	const Elf64_Phdr *ph = (const Elf64_Phdr *)(void *)(b + eh->e_phoff);
	eh->e_type = ET_SCE_DYNAMIC;
	unsigned done = 0;
	for (unsigned i = 0; i < eh->e_phnum; i++) {
		if (ph[i].p_type != PT_DYNAMIC)
			continue;
		Elf64_Dyn *d = (Elf64_Dyn *)(void *)(b + ph[i].p_offset);
		for (; d->d_tag != DT_NULL; d++) {
			if (d->d_tag == DT_SONAME) {
				d->d_tag = 0x61000047, done |= 1;
			} else if (d->d_tag == DT_AUXILIARY) {
				d->d_tag = 0x61000049, d->d_un.d_val |= 1ull << 48, done |= 2;
			} else if (d->d_tag == DT_HASH) {       /* in the first segment: its vaddr is its offset */
				uint32_t nchain;
				memcpy(&nchain, b + d->d_un.d_ptr + 4, 4);
				d->d_tag = 0x6100003f, d->d_un.d_val = nchain * sizeof(Elf64_Sym), done |= 4;
			}
		}
	}
	f = fopen(prx, "wb");
	if (done != 7 || !f)
		return -1;
	n -= fwrite(b, 1, n, f);
	return fclose(f) || n ? -1 : 0;
}

typedef int (*init_fn)(size_t, const void *, void *);
typedef void *(*malloc_fn)(size_t);
typedef void (*free_fn)(void *);

int main(int argc, char **argv)
{
	char dir[] = "/tmp/ariel-libc-heap-XXXXXX", prx[64];
	if (argc < 2 || !mkdtemp(dir))
		return 2;
	snprintf(prx, sizeof prx, "%s/libc.prx", dir);
	if (make_prx(argv[1], prx)) {
		printf("[bad] %s: not the shape the test expects\n", argv[1]);
		return 2;
	}
	g_heap = mmap(NULL, HEAP_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	g_mrep[2] = (uintptr_t)title_init, g_mrep[3] = (uintptr_t)title_fini;
	g_mrep[4] = (uintptr_t)title_malloc, g_mrep[5] = (uintptr_t)title_free;
	g_trep[2] = (uintptr_t)title_tls_init, g_trep[3] = (uintptr_t)title_fini;
	g_trep[4] = (uintptr_t)title_malloc, g_trep[5] = (uintptr_t)title_free;
	/* a libc.prx refuses a table with a hole in it */
	for (unsigned k = 6; k < 14; k++)
		g_mrep[k] = (uintptr_t)title_other;
	g_trep[6] = (uintptr_t)title_other;
	g_lp[2] = (uintptr_t)&g_zero, g_lp[4] = (uintptr_t)&g_one, g_lp[5] = (uintptr_t)&g_zero;
	g_lp[6] = (uintptr_t)g_mrep, g_lp[7] = (uintptr_t)g_nrep, g_lp[12] = (uintptr_t)g_trep;
	g_pp[2] = 0x0400003109040001ull, g_pp[7] = (uintptr_t)g_lp;
	g_ariel.procparam = g_pp;
	uint64_t pp0[0x60 / 8], lp0[20];
	memcpy(pp0, g_pp, sizeof pp0);
	memcpy(lp0, g_lp, sizeof lp0);

	/* 4. a longer record, in a child (the stand-in's record is made once per process) */
	pid_t pid = fork();
	if (!pid) {
		g_pp[0] = 0x140;
		const uint64_t *l = ariel_libc_internal_proc_param();
		_exit(l != g_pp && l[0] == 0x100 && l[7] != g_pp[7] ? 0 : 1);
	}
	int st = -1;
	waitpid(pid, &st, 0);
	expect("a longer record cut to Ariel's copy, its size with it", (unsigned)st, 0);

	static struct module m[2];
	if (module_load(&m[0], prx, 2) || module_load_internal(&m[1], prx, 3) ||
	    module_link(&m[0], m, 2) || module_link(&m[1], m, 2)) {
		printf("[bad] the stand-in modules do not load\n");
		return 2;
	}
	unlink(prx);
	rmdir(dir);
	expect("the loader's own checks, the title's libc", module_check(&m[0], m, 2), 0);
	expect("the loader's own checks, libSceLibcInternal", module_check(&m[1], m, 2), 0);
	if (module_protect(&m[0]) || module_protect(&m[1]))
		return 2;
	malloc_fn tm = (malloc_fn)module_find_export(&m[0], "libc", "gQX+4GDQjpM");
	malloc_fn im = (malloc_fn)module_find_export(&m[1], "libSceLibcInternal", "gQX+4GDQjpM");
	free_fn ifree = (free_fn)module_find_export(&m[1], "libSceLibcInternal", "tIhsqj0qsFE");
	if (!tm || !im || !ifree || tm == im) {
		printf("[bad] two instances with their exports\n");
		return 1;
	}

	/* 1. the start-ups in ariel-run's order, the title's heap in use between them */
	expect("the title's libc start-up", (unsigned)((init_fn)(m[0].base + m[0].init))(0, NULL, NULL), 0);
	expect("the title's initialiser after its libc", g_inits, 1);
	uint64_t *mark = tm(sizeof *mark);
	*mark = 0x1234567890abcdefull;
	expect("libSceLibcInternal's start-up", (unsigned)((init_fn)(m[1].base + m[1].init))(0, NULL, NULL), 0);
	expect("the title's initialiser after both", g_inits, 1);
	expect("the title's TLS heap initialiser after both", g_tls_inits, 1);
	expect("the title's heap contents after both", *mark, 0x1234567890abcdefull);

	/* 2. whose heap serves whom */
	expect("nothing mapped at start-up", g_flex_maps, 0);
	void *t = tm(100), *i = im(100);
	expect("the title's libc allocates in the title's heap", in_heap(t), 1);
	expect("libSceLibcInternal allocates", i != NULL, 1);
	expect("libSceLibcInternal not in the title's heap", in_heap(i), 0);
	expect("one 64 KiB step of flexible memory", g_flex_maps == 1 && g_flex_bytes == 0x10000, 1);
	expect("libSceLibcInternal's block is in it",
	       i && (uint8_t *)i >= g_flex_at && (uint8_t *)i < g_flex_at + g_flex_bytes, 1);
	void *big = im(0x500000);
	expect("its heap grows past the title's size and the default 256 KiB", big && !in_heap(big), 1);
	ifree(i);
	expect("its free is not the title's", g_frees, 0);

	/* 3. the title's record */
	expect("the title's own pointer", (uintptr_t)sceKernelGetProcParam(), (uintptr_t)g_pp);
	expect("the title's parameters unchanged", !memcmp(pp0, g_pp, sizeof pp0) && !memcmp(lp0, g_lp, sizeof lp0), 1);
	const uint64_t *v = ariel_libc_internal_proc_param();
	expect("the stand-in's record keeps the size, magic and SDK version", !memcmp(v, g_pp, 0x38), 1);
	expect("... and what follows the libc parameters", !memcmp(v + 8, g_pp + 8, 0x20), 1);

	printf("[libc-heap] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
