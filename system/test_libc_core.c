// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of batch "libc 1" (libs/libc_core.c, research/libkernel-spec/libc1.md):
 * the heap a stub libc.prx's title gets (malloc and the rest, growing by flexible maps, here a
 * stand-in that mmaps), sceLibcMspace*, and the thin functions with code of their own (errno, the
 * title's heap, FreeBSD's names, rand) and, since the clean-room rewrite (research/clean-room/libc.md), the
 * ctype, rune, multibyte, locale and string calls. Seven controls, printed at the end (the first:
 * an allocator that does not merge freed neighbours must fail the merge check). Run by
 * `make -C system check`. Exit 0 = every expectation held and every control failed as it must.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(9); }

/* the flexible map the heap grows by: an mmap here, counted, and refusable */
static unsigned g_maps;
static size_t g_map_len;
static bool g_map_refuse;
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name)
{
	(void)prot, (void)flags, (void)name;
	if (g_map_refuse)
		return (int)0x8002000c;
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED)
		return (int)0x8002000c;
	*addr = p;
	g_maps++;
	g_map_len = len;
	return 0;
}

void *ariel_malloc(size_t);
void ariel_free(void *);
void *ariel_calloc(size_t, size_t);
void *ariel_realloc(void *, size_t);
int ariel_posix_memalign(void **, size_t, size_t);
void *ariel_aligned_alloc(size_t, size_t);
size_t ariel_malloc_usable_size(const void *);
void ariel_heap_stats(void *mspace, size_t *in_use, size_t *system);
extern bool ariel_heap_control_no_merge;
void *sceLibcMspaceCreate(const char *, void *, size_t, unsigned);
int sceLibcMspaceDestroy(void *);
void *sceLibcMspaceMalloc(void *, size_t);
void sceLibcMspaceFree(void *, void *);
void *sceLibcMspaceCalloc(void *, size_t, size_t);
void *sceLibcMspaceRealloc(void *, void *, size_t);
int sceLibcMspacePosixMemalign(void *, void **, size_t, size_t);
size_t sceLibcMspaceMallocUsableSize(const void *);
long ariel_strtol(const char *, char **, int);
unsigned long long ariel_strtoull(const char *, char **, int);
double ariel_strtod(const char *, char **);
long double ariel_strtold(const char *, char **);
long ariel_wcstol(const wchar_t *, wchar_t **, int);
double ariel_wcstod(const wchar_t *, wchar_t **);
char *ariel_strdup(const char *);
char *ariel_strndup(const char *, size_t);
int ariel_isfinite(double), ariel_isfinitef(float), ariel_isinff(float), ariel_isnormal(double), ariel_isnormalf(float);
int ariel_rand(void);
void ariel_srand(unsigned int);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}
static int err(void) { return ariel_thread()->errno_bsd; }
static void clear_err(void) { ariel_thread()->errno_bsd = 0; }

/* a cheap generator of the test's own (not the one under test) */
static uint64_t g_x = 88172645463325252ull;
static uint64_t next(void) { g_x ^= g_x << 13; g_x ^= g_x >> 7; g_x ^= g_x << 17; return g_x; }

/* allocate / free / realloc at random, each block filled with a byte of its own and checked
 * before it goes; 'ms' NULL = the heap. Returns the number of corrupt blocks seen. */
#define SLOTS 512
static unsigned stress(void *ms, unsigned ops, size_t max)
{
	static uint8_t *ptr[SLOTS];
	static size_t len[SLOTS];
	unsigned corrupt = 0;
	memset(ptr, 0, sizeof ptr);
	for (unsigned i = 0; i < ops; i++) {
		unsigned s = (unsigned)(next() % SLOTS);
		size_t n = (size_t)(next() % max);
		if (ptr[s]) {
			for (size_t k = 0; k < len[s]; k++)
				if (ptr[s][k] != (uint8_t)s) {
					corrupt++;
					break;
				}
			if (next() & 1) {
				uint8_t *q = ms ? sceLibcMspaceRealloc(ms, ptr[s], n + 1) : ariel_realloc(ptr[s], n + 1);
				if (!q)
					continue;
				size_t keep = len[s] < n + 1 ? len[s] : n + 1;
				for (size_t k = 0; k < keep; k++)
					if (q[k] != (uint8_t)s) {
						corrupt++;
						break;
					}
				ptr[s] = q, len[s] = n + 1;
				memset(q, s, n + 1);
				continue;
			}
			ms ? sceLibcMspaceFree(ms, ptr[s]) : ariel_free(ptr[s]);
			ptr[s] = NULL;
			continue;
		}
		ptr[s] = ms ? sceLibcMspaceMalloc(ms, n) : ariel_malloc(n);
		if (!ptr[s])
			continue;
		if ((uintptr_t)ptr[s] & 31)
			corrupt++;
		len[s] = n;
		memset(ptr[s], s, n);
	}
	for (unsigned s = 0; s < SLOTS; s++)
		if (ptr[s]) {
			for (size_t k = 0; k < len[s]; k++)
				if (ptr[s][k] != (uint8_t)s) {
					corrupt++;
					break;
				}
			ms ? sceLibcMspaceFree(ms, ptr[s]) : ariel_free(ptr[s]);
		}
	return corrupt;
}

/* an mspace of 'cap' bytes is fragmented by 64 blocks, all freed; then one block of 3/4 of it.
 * Returns whether that block was given (it needs the freed neighbours merged). */
static bool merge_check(size_t cap)
{
	void *buf = aligned_alloc(64, cap);
	void *ms = sceLibcMspaceCreate("merge", buf, cap, 0);
	void *b[64];
	for (int i = 0; i < 64; i++)
		b[i] = sceLibcMspaceMalloc(ms, cap / 80);
	for (int i = 0; i < 64; i += 2)
		sceLibcMspaceFree(ms, b[i]);
	for (int i = 1; i < 64; i += 2)
		sceLibcMspaceFree(ms, b[i]);
	void *big = sceLibcMspaceMalloc(ms, cap / 4 * 3);
	sceLibcMspaceDestroy(ms);
	free(buf);
	return big != NULL;
}

/* runs fn in a child; its exit status (9 = ariel_stop) */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (!p) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* lot hb1 (research/clean-room/libc.md) */
int ariel_strncasecmp(const char *, const char *, size_t);
size_t ariel_strlcpy(char *, const char *, size_t), ariel_strlcat(char *, const char *, size_t);
size_t ariel_mbrtowc(uint16_t *, const char *, size_t, void *);
int ariel_mbtowc(uint16_t *, const char *, size_t);
size_t ariel_wcrtomb(char *, uint32_t, void *);
uint16_t *ariel_wcschr(const uint16_t *, uint32_t);
uint16_t *ariel_wmemmove(uint16_t *, const uint16_t *, size_t);
typedef struct { long long quot, rem; } ariel_lldiv_t;
ariel_lldiv_t ariel_lldiv(long long, long long);
static void lldiv_zero(void) { ariel_lldiv(1, 0); }

/* lot hb6 (research/clean-room/libc.md) */
int ariel_isalnum(int), ariel_isalpha(int), ariel_iscntrl(int), ariel_islower(int), ariel_isprint(int),
	ariel_ispunct(int), ariel_isspace(int), ariel_isupper(int), ariel_isxdigit(int), ariel_tolower(int),
	ariel_toupper(int);
int ariel_iswalnum(uint32_t), ariel_iswalpha(uint32_t), ariel_iswblank(uint32_t), ariel_iswcntrl(uint32_t),
	ariel_iswdigit(uint32_t), ariel_iswgraph(uint32_t), ariel_iswlower(uint32_t), ariel_iswprint(uint32_t),
	ariel_iswpunct(uint32_t), ariel_iswspace(uint32_t), ariel_iswupper(uint32_t), ariel_iswxdigit(uint32_t),
	ariel_iswctype(uint32_t, uint64_t);
uint64_t ariel_wctype(const char *);
uint32_t ariel_towlower(uint32_t), ariel_towupper(uint32_t), ariel_btowc(int);
int ariel_wctob(uint32_t);
extern unsigned char ariel_DefaultRuneLocale[4224];
extern const unsigned char *ariel_CurrentRuneLocale;
extern int ariel_mb_cur_max, ariel_mb_sb_limit;
/* lot hb7 (research/clean-room/libc.md) */
const char *ariel_setlocale(int, const char *);
void *ariel_localeconv(void);
int ariel_strcoll(const char *, const char *);
size_t ariel_strxfrm(char *, const char *, size_t);
int ariel_wcscmp(const uint16_t *, const uint16_t *), ariel_wcscoll(const uint16_t *, const uint16_t *);
size_t ariel_wcsxfrm(uint16_t *, const uint16_t *, size_t);
size_t ariel_mbrlen(const char *, size_t, void *);
size_t ariel_mbsrtowcs(uint16_t *, const char **, size_t, void *);
size_t ariel_wcstombs(char *, const uint16_t *, size_t);
static const char *lc_str(const void *lc, size_t off) { const char *p; memcpy(&p, (const char *)lc + off, 8); return p; }

static void isalpha_out_of_range(void) { ariel_isalpha(256); }
static void toupper_out_of_range(void) { ariel_toupper(-129); }

static uint64_t rune_u64(size_t off) { uint64_t v; memcpy(&v, ariel_DefaultRuneLocale + off, 8); return v; }
static int32_t rune_i32(size_t off) { int32_t v; memcpy(&v, ariel_DefaultRuneLocale + off, 4); return v; }

/* FreeBSD 11.0 lib/libc/locale/table.c, _DefaultRuneLocale's runetype[0..127] as runs of equal
 * rows (include/_ctype.h's bits); a run with a first value adds first + (c - lo) to each row */
enum { RA = 0x100, RC = 0x200, RD = 0x400, RG = 0x800, RL = 0x1000, RP = 0x2000, RS = 0x4000, RU = 0x8000,
       RX = 0x10000, RB = 0x20000, RR = 0x40000, RN = 0x400000 };
static const struct { int lo, hi; uint64_t bits; int first; } k_table_c[] = {
	{ 0x00, 0x08, RC, -1 }, { 0x09, 0x09, RC | RS | RB, -1 }, { 0x0a, 0x0d, RC | RS, -1 },
	{ 0x0e, 0x1f, RC, -1 }, { 0x20, 0x20, RS | RB | RR, -1 }, { 0x21, 0x2f, RP | RR | RG, -1 },
	{ 0x30, 0x39, RD | RR | RG | RX | RN, 0 }, { 0x3a, 0x40, RP | RR | RG, -1 },
	{ 0x41, 0x46, RU | RX | RR | RG | RA, 10 }, { 0x47, 0x5a, RU | RR | RG | RA, -1 },
	{ 0x5b, 0x60, RP | RR | RG, -1 }, { 0x61, 0x66, RL | RX | RR | RG | RA, 10 },
	{ 0x67, 0x7a, RL | RR | RG | RA, -1 }, { 0x7b, 0x7e, RP | RR | RG, -1 }, { 0x7f, 0x7f, RC, -1 },
};

/* the rows of a 4224-byte rune table that differ from table.c (types, lower and upper maps) */
static int rune_table_wrong(const unsigned char *rl)
{
	int wrong = 0;
	for (int c = 0; c < 256; c++) {
		uint64_t want = 0, got;
		for (size_t r = 0; r < sizeof k_table_c / sizeof k_table_c[0]; r++)
			if (c >= k_table_c[r].lo && c <= k_table_c[r].hi)
				want = k_table_c[r].bits | (k_table_c[r].first < 0 ? 0 : (uint64_t)(k_table_c[r].first + c - k_table_c[r].lo));
		int32_t lo, up;
		memcpy(&got, rl + 64 + 8 * c, 8);
		memcpy(&lo, rl + 2112 + 4 * c, 4);
		memcpy(&up, rl + 3136 + 4 * c, 4);
		wrong += got != want;
		wrong += lo != ((c >= 'A' && c <= 'Z') ? c + 32 : c);
		wrong += up != ((c >= 'a' && c <= 'z') ? c - 32 : c);
	}
	return wrong;
}

/* the narrow answers that differ from what section 3 derives from the rune type: upper 0x02,
 * lower 0x10, digit 0x20, hex 0x01, punct 0x08, cntrl 0x80, ' ' 0x04, '\t'..'\r' 0x40; the
 * bytes -128..-1 have no class */
static int narrow_wrong(void)
{
	int wrong = 0;
	for (int c = -128; c < 256; c++) {
		uint64_t t = c < 0 ? 0 : rune_u64(64 + 8 * (size_t)c);
		int up = t & RU ? 0x02 : 0, low = t & RL ? 0x10 : 0, dig = t & RD ? 0x20 : 0;
		int sp = c == ' ' ? 0x04 : 0, ws = (t & RS) && c != ' ' ? 0x40 : 0, pu = t & RP ? 0x08 : 0;
		wrong += ariel_isupper(c) != up;
		wrong += ariel_islower(c) != low;
		wrong += ariel_isalpha(c) != (up | low);
		wrong += ariel_isalnum(c) != (up | low | dig);
		wrong += ariel_isxdigit(c) != (t & RX ? 0x01 : 0);
		wrong += ariel_iscntrl(c) != (t & RC ? 0x80 : 0);
		wrong += ariel_ispunct(c) != pu;
		wrong += ariel_isspace(c) != (sp | ws);
		wrong += ariel_isprint(c) != (up | low | dig | pu | sp);
		wrong += ariel_tolower(c) != (c >= 'A' && c <= 'Z' ? c + 32 : c);
		wrong += ariel_toupper(c) != (c >= 'a' && c <= 'z' ? c - 32 : c);
	}
	return wrong;
}

static void *g_ms_a, *g_ms_b;
static void foreign_free(void) { sceLibcMspaceFree(g_ms_b, sceLibcMspaceMalloc(g_ms_a, 100)); }
static void double_free(void) { void *p = ariel_malloc(100); ariel_free(p); ariel_free(p); }
static void wild_free(void) { static char x[256] __attribute__((aligned(64))); ariel_free(x + 64); }

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	size_t in_use, sys;

	/* ---- the heap ---- */
	void *z = ariel_malloc(0), *z2 = ariel_malloc(0);
	expect("malloc(0) gives a block", z != NULL, 1);
	expect("malloc(0) twice: two blocks", z != z2, 1);
	expect("the first malloc maps one flexible region", g_maps, 1);
	expect("of 16 MiB", (long long)g_map_len, 16 << 20);
	ariel_free(z), ariel_free(z2);
	ariel_free(NULL);
	void *a = ariel_malloc(100);
	expect("malloc: aligned to 32", (uintptr_t)a & 31, 0);
	expect("malloc(100): usable 128", (long long)ariel_malloc_usable_size(a), 128);
	expect("malloc_usable_size(NULL)", (long long)ariel_malloc_usable_size(NULL), 0);
	memset(a, 0xab, 100);
	uint8_t *r = ariel_realloc(a, 5000);
	expect("realloc grows, the bytes kept", r && r[0] == 0xab && r[99] == 0xab, 1);
	r = ariel_realloc(r, 10);
	expect("realloc shrinks in place", r && r[9] == 0xab, 1);
	expect("realloc(p, 0): NULL", ariel_realloc(r, 0) == NULL, 1);
	uint8_t *d = ariel_malloc(4096);
	memset(d, 0x5a, 4096);
	ariel_free(d);
	uint8_t *c = ariel_calloc(1024, 4);
	int zero = 1;
	for (int i = 0; c && i < 4096; i++)
		zero &= !c[i];
	expect("calloc zeroes a reused block", c && zero, 1);
	ariel_free(c);
	clear_err();
	expect("calloc overflow: NULL", ariel_calloc(SIZE_MAX / 2, 4) == NULL, 1);
	expect("calloc overflow: ENOMEM", err(), 12);
	void *pm = NULL;
	for (size_t al = 8; al <= (1u << 20); al <<= 1) {
		void *q = NULL;
		int rc = ariel_posix_memalign(&q, al, 333);
		g_checks++;
		if (rc || !q || ((uintptr_t)q & (al - 1))) {
			printf("[bad] posix_memalign(%zu): %d %p\n", al, rc, q);
			g_bad++;
		}
		ariel_free(q);
	}
	clear_err();
	expect("posix_memalign(4): EINVAL", ariel_posix_memalign(&pm, 4, 10), 22);
	expect("posix_memalign(24): EINVAL", ariel_posix_memalign(&pm, 24, 10), 22);
	expect("posix_memalign: errno untouched", err(), 0);
	expect("aligned_alloc(3): NULL", ariel_aligned_alloc(3, 10) == NULL, 1);
	expect("aligned_alloc(3): EINVAL", err(), 22);
	void *al = ariel_aligned_alloc(4096, 10);
	expect("aligned_alloc(4096)", al && !((uintptr_t)al & 4095), 1);
	ariel_free(al);
	unsigned maps = g_maps;
	void *huge = ariel_malloc(40u << 20);
	expect("a 40 MiB block grows the heap", huge && g_maps == maps + 1, 1);
	expect("by a region that holds it", g_map_len >= (40u << 20), 1);
	ariel_free(huge);
	g_map_refuse = true;
	clear_err();
	expect("no flexible memory left: NULL", ariel_malloc(200u << 20) == NULL, 1);
	expect("no flexible memory left: ENOMEM", err(), 12);
	g_map_refuse = false;
	expect("the heap stress: no block corrupt", stress(NULL, 200000, 6000), 0);
	ariel_heap_stats(NULL, &in_use, &sys);
	expect("the heap: nothing in use after the stress", (long long)in_use, 0);
	printf("[libc_core] heap: %u flexible maps, %#zx bytes\n", g_maps, sys);
	expect("double free: the run stops", in_child(double_free), 9);
	expect("free of a pointer never given: the run stops", in_child(wild_free), 9);

	/* ---- sceLibcMspace* ---- */
	size_t cap = 1u << 20;
	uint8_t *buf = aligned_alloc(64, cap), *buf2 = aligned_alloc(64, cap);
	clear_err();
	expect("Create(NULL base): NULL", sceLibcMspaceCreate("x", NULL, cap, 0) == NULL, 1);
	expect("Create(NULL base): EINVAL", err(), 22);
	expect("Create(base + 8): NULL", sceLibcMspaceCreate("x", buf + 8, cap - 8, 0) == NULL, 1);
	expect("Create(64 bytes): NULL", sceLibcMspaceCreate("x", buf, 64, 0) == NULL, 1);
	expect("Create(flags 2): NULL", sceLibcMspaceCreate("x", buf, cap, 2) == NULL, 1);
	void *ms = sceLibcMspaceCreate("test", buf, cap, 1);
	expect("Create: the handle is the base", ms == buf, 1);
	expect("Create over it: NULL", sceLibcMspaceCreate("x", buf - 4096 + 64, cap, 0) == NULL, 1);
	void *inner = sceLibcMspaceMalloc(ms, 8192);
	void *nested = sceLibcMspaceCreate("nested", inner, 8192, 0);
	expect("Create inside a block of another: allowed", nested == inner, 1);
	void *nb = sceLibcMspaceMalloc(nested, 100);
	expect("the nested mspace gives a block inside it", nb && (uint8_t *)nb > (uint8_t *)inner &&
	       (uint8_t *)nb < (uint8_t *)inner + 8192, 1);
	expect("Destroy(nested)", sceLibcMspaceDestroy(nested), 0);
	expect("Destroy(unknown)", sceLibcMspaceDestroy(buf2), -1);
	sceLibcMspaceFree(ms, inner);
	clear_err();
	expect("Malloc(unknown handle): NULL", sceLibcMspaceMalloc(buf2, 10) == NULL, 1);
	expect("Malloc(unknown handle): EINVAL", err(), 22);
	void *m1 = sceLibcMspaceMalloc(ms, 1000);
	expect("Malloc: inside the region, past its 64-byte header",
	       (uint8_t *)m1 >= buf + 64 + 32 && (uint8_t *)m1 < buf + cap, 1);
	expect("MallocUsableSize(1000)", (long long)sceLibcMspaceMallocUsableSize(m1), 1024);
	expect("MallocUsableSize(NULL)", (long long)sceLibcMspaceMallocUsableSize(NULL), 0);
	sceLibcMspaceFree(ms, NULL);
	sceLibcMspaceFree(ms, m1);
	clear_err();
	expect("Malloc(2 MiB) of 1 MiB: NULL", sceLibcMspaceMalloc(ms, 2u << 20) == NULL, 1);
	expect("Malloc(2 MiB) of 1 MiB: ENOMEM", err(), 12);
	void *full = sceLibcMspaceMalloc(ms, cap - 64 - 32 - 32 - 32);
	expect("one block of the whole region", full != NULL, 1);
	sceLibcMspaceFree(ms, full);
	uint8_t *cz = sceLibcMspaceCalloc(ms, 100, 10);
	expect("Calloc", cz && !cz[0] && !cz[999], 1);
	cz = sceLibcMspaceRealloc(ms, cz, 50000);
	expect("Realloc grows, the bytes kept", cz && !cz[999], 1);
	expect("Realloc(p, 0): NULL", sceLibcMspaceRealloc(ms, cz, 0) == NULL, 1);
	void *pa = NULL;
	expect("PosixMemalign(65536)", sceLibcMspacePosixMemalign(ms, &pa, 65536, 100), 0);
	expect("PosixMemalign: aligned", (uintptr_t)pa & 65535, 0);
	sceLibcMspaceFree(ms, pa);
	expect("PosixMemalign(12): EINVAL", sceLibcMspacePosixMemalign(ms, &pa, 12, 100), 22);
	expect("PosixMemalign(2 MiB): ENOMEM", sceLibcMspacePosixMemalign(ms, &pa, 64, 2u << 20), 12);
	expect("the mspace stress: no block corrupt", stress(ms, 100000, 3000), 0);
	ariel_heap_stats(ms, &in_use, &sys);
	expect("the mspace: nothing in use after the stress", (long long)in_use, 0);
	expect("the merge check", merge_check(cap), 1);
	g_ms_a = ms;
	g_ms_b = sceLibcMspaceCreate("b", buf2, cap, 0);
	expect("Free of another mspace's block: the run stops", in_child(foreign_free), 9);
	/* PosixMemalign answers its error and leaves errno alone (research/clean-room/libc.md 12 item 6) */
	clear_err();
	expect("PosixMemalign(unknown handle): EINVAL", sceLibcMspacePosixMemalign(buf2 + 4096, &pa, 64, 100), 22);
	expect("PosixMemalign(unknown handle): errno untouched", err(), 0);
	/* at most 64 live mspaces (section 8, Ariel's choice) */
	sceLibcMspaceDestroy(g_ms_b);
	sceLibcMspaceDestroy(ms);
	static uint8_t lots[65][1024] __attribute__((aligned(64)));
	void *hs[65];
	int made = 0;
	clear_err();
	for (int i = 0; i < 65; i++)
		made += (hs[i] = sceLibcMspaceCreate("many", lots[i], sizeof lots[i], 0)) != NULL;
	expect("64 live mspaces at most", made, 64);
	expect("the 65th: NULL, ENOMEM", hs[64] == NULL && err() == 12, 1);
	for (int i = 0; i < 65; i++)
		sceLibcMspaceDestroy(hs[i]);
	expect("Create on the base of a live mspace: NULL", sceLibcMspaceCreate("x", buf, cap, 0) != NULL &&
	       sceLibcMspaceCreate("y", buf, cap / 2, 0) == NULL, 1);
	sceLibcMspaceDestroy(buf);

	/* ---- the thin functions ---- */
	clear_err();
	errno = 77;
	expect("strtol overflow", ariel_strtol("99999999999999999999", NULL, 10), LONG_MAX);
	expect("strtol overflow: the title's ERANGE", err(), 34);
	expect("strtol: the host's errno put back", errno, 77);
	clear_err();
	expect("strtol(\"-42\")", ariel_strtol("-42", NULL, 10), -42);
	expect("strtol: no errno when it fits", err(), 0);
	expect("strtoull(\"0x10\", 0)", (long long)ariel_strtoull("0x10", NULL, 0), 16);
	char *end;
	expect("strtod(\"1e999\") = inf", isinf(ariel_strtod("1e999", &end)), 1);
	expect("strtod(\"1e999\"): ERANGE", err(), 34);
	expect("strtold(\"1.5\") as 80-bit", ariel_strtold("1.5", NULL) == 1.5L, 1);
	clear_err();
	expect("wcstol(L\"123\")", ariel_wcstol(L"123", NULL, 10), 123);
	expect("wcstod(L\"0.25\")", ariel_wcstod(L"0.25", NULL) == 0.25, 1);
	char *s = ariel_strdup("ariel");
	expect("strdup: the copy", s && !strcmp(s, "ariel"), 1);
	expect("strdup: in the title's heap", s && ariel_malloc_usable_size(s) == 32, 1);
	ariel_free(s);
	s = ariel_strndup("abcdef", 3);
	expect("strndup(3)", s && !strcmp(s, "abc"), 1);
	ariel_free(s);
	expect("__isinff(-inf) = 1 (glibc gives -1)", ariel_isinff(-INFINITY), 1);
	expect("__isfinite(nan)", ariel_isfinite(NAN), 0);
	expect("__isfinitef(1)", ariel_isfinitef(1.0f), 1);
	expect("__isnormal(denormal)", ariel_isnormal(4.9e-324), 0);
	expect("__isnormalf(1)", ariel_isnormalf(1.0f), 1);
	uint64_t st = 1ull * 0x5851f42d4c957f2dull + 1;
	int r1 = ariel_rand();
	expect("rand: the first value", r1, (int)((st >> 32) & 0x3fffffff));
	int rmax = 0;
	for (int i = 0; i < 100000; i++) {
		int v = ariel_rand();
		rmax = v > rmax ? v : rmax;
	}
	expect("rand: below 0x40000000", rmax < 0x40000000 && rmax > 0x3f000000, 1);
	/* srand: the seed is the whole state (research/clean-room/libc.md section 7) */
	ariel_srand(1);
	expect("srand(1) restarts the start sequence", ariel_rand(), r1);
	ariel_srand(0x80000000u);
	st = 0x80000000ull * 0x5851f42d4c957f2dull + 1;
	expect("srand: the seed zero-extended", ariel_rand(), (int)((st >> 32) & 0x3fffffff));
	ariel_srand(0);
	expect("srand(0): state 0, the first value 0", ariel_rand(), 0);
	/* control: glibc's srand(1) + rand gives another first value, so the check sees a stand-in */
	srand(1);
	expect("control: glibc srand(1)/rand differs", rand() != r1, 1);

	/* ---- lot hb1 ---- */
	expect("strncasecmp equal in 5", ariel_strncasecmp("DOOM1.WAD", "doom1.wad", 5), 0);
	expect("strncasecmp: -1, not a difference", ariel_strncasecmp("abc", "abz", 3), -1);
	expect("strncasecmp: 1", ariel_strncasecmp("b", "A", 1), 1);
	expect("strncasecmp: n 0", ariel_strncasecmp("a", "b", 0), 0);
	expect("strncasecmp: stops at the terminator", ariel_strncasecmp("ab", "ab\0x", 4), 0);
	expect("strncasecmp: shorter first", ariel_strncasecmp("ab", "abc", 3), -1);
	expect("strncasecmp: no fold above ASCII", ariel_strncasecmp("\xc9", "\xe9", 1), -1);

	/* strlcpy / strlcat (research/clean-room/libc.md section 7) */
	char lb[8];
	memset(lb, 'x', sizeof lb);
	expect("strlcpy: the source length", ariel_strlcpy(lb, "abcdef", 4), 6);
	expect("strlcpy: cut to size - 1 and terminated", !memcmp(lb, "abc\0xxxx", 8), 1);
	memset(lb, 'x', sizeof lb);
	expect("strlcpy size 0: the length, nothing written", ariel_strlcpy(lb, "ab", 0) == 2 && lb[0] == 'x', 1);
	expect("strlcpy: fits", ariel_strlcpy(lb, "ab", 8) == 2 && !strcmp(lb, "ab"), 1);
	expect("strlcat: the length it tried", ariel_strlcat(lb, "cdefgh", 6), 8);
	expect("strlcat: cut to size - 1", !strcmp(lb, "abcde"), 1);
	memset(lb, 'x', sizeof lb);
	expect("strlcat: no terminator in size, size + strlen", ariel_strlcat(lb, "ab", 4) == 6 && lb[3] == 'x', 1);
	/* control: strncpy, a stand-in, leaves the cut copy unterminated, so the check above sees it */
	memset(lb, 'x', sizeof lb);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-truncation"   /* the cut is the point of the control */
	strncpy(lb, "abcdef", 4);
#pragma GCC diagnostic pop
	expect("control: strncpy's cut copy is not terminated", !memcmp(lb, "abc\0xxxx", 8), 0);

	unsigned char mst[128];
	memset(mst, 0, sizeof mst);
	uint16_t wu[2] = { 0, 0xbeef };
	expect("mbrtowc \"A\"", (long long)ariel_mbrtowc(wu, "A", 1, mst), 1);
	expect("mbrtowc: one 16-bit unit written", wu[0] == 'A' && wu[1] == 0xbeef, 1);
	expect("mbrtowc e-acute (2 bytes)", (long long)ariel_mbrtowc(wu, "\xc3\xa9", 2, mst), 2);
	expect("mbrtowc e-acute: U+00E9", wu[0], 0xe9);
	expect("mbrtowc euro (3 bytes)", (long long)ariel_mbrtowc(wu, "\xe2\x82\xac", 3, mst), 3);
	expect("mbrtowc euro: U+20AC", wu[0], 0x20ac);
	expect("mbrtowc: incomplete (-2)", (long long)ariel_mbrtowc(wu, "\xe2\x82", 2, mst), -2);
	/* the pending character lives in the title's state object and nowhere else: a copy resumes
	 * it, the original zeroed is back at the initial state (research/clean-room/libc.md 12 item 4) */
	{
		unsigned char copy[32], orig[32];
		memset(copy, 0x5a, sizeof copy);
		memcpy(copy, mst, 16);
		memcpy(orig, copy, sizeof orig);
		memset(mst, 0, 16);
		clear_err();
		expect("mbrtowc: a zeroed state does not continue the pending euro",
		       (long long)ariel_mbrtowc(wu, "\xac", 1, mst) == -1 && err() == 86, 1);
		wu[0] = 0;
		expect("mbrtowc: a copy of the state resumes the euro (1 byte)", (long long)ariel_mbrtowc(wu, "\xac", 1, copy), 1);
		expect("mbrtowc: completed U+20AC", wu[0], 0x20ac);
		expect("mbrtowc: the state's bytes past 16 untouched", !memcmp(copy + 16, orig + 16, 16), 1);
		memset(mst, 0, sizeof mst);
	}
	clear_err();
	expect("mbrtowc: null source with a lead pending is -1",
	       (long long)ariel_mbrtowc(wu, "\xc3", 1, mst) == -2 && (long long)ariel_mbrtowc(NULL, NULL, 0, mst) == -1, 1);
	expect("mbrtowc: null source with a lead pending sets EILSEQ", err(), 86);
	memset(mst, 0, sizeof mst);
	clear_err();
	expect("mbrtowc: a 4-byte lead is EILSEQ", (long long)ariel_mbrtowc(wu, "\xf0\x9f\x98\x80", 4, mst), -1);
	expect("mbrtowc: errno 86", err(), 86);
	expect("mbrtowc: a stray continuation is -1", (long long)ariel_mbrtowc(wu, "\x80", 1, mst), -1);
	expect("mbrtowc: n 0 is -2", (long long)ariel_mbrtowc(wu, "A", 0, mst), -2);
	expect("mbrtowc: the NUL is 0", (long long)ariel_mbrtowc(wu, "", 1, mst), 0);
	expect("mbrtowc: null source, no state given", (long long)ariel_mbrtowc(NULL, NULL, 0, NULL), 0);
	expect("mbrtowc: own state works", (long long)ariel_mbrtowc(wu, "\xc3\xa9", 2, NULL), 2);

	/* mbtowc (research/clean-room/libc.md section 5): its own state, the count capped at 3 */
	expect("mbtowc e-acute", ariel_mbtowc(wu, "\xc3\xa9", 2), 2);
	expect("mbtowc e-acute: U+00E9", wu[0], 0xe9);
	expect("mbtowc euro, count 10 capped", ariel_mbtowc(wu, "\xe2\x82\xac" "xyz", 10), 3);
	expect("mbtowc: the NUL is 0", ariel_mbtowc(wu, "", 1), 0);
	expect("mbtowc: null source, stateless 0", ariel_mbtowc(NULL, NULL, 0), 0);
	expect("mbrtowc's own state left pending", (long long)ariel_mbrtowc(wu, "\xe2", 1, NULL), -2);
	expect("mbtowc: not mbrtowc's state", ariel_mbtowc(wu, "A", 1), 1);
	expect("mbtowc: incomplete is -1", ariel_mbtowc(wu, "\xe2\x82", 2), -1);
	expect("mbtowc: null source clears its state", ariel_mbtowc(NULL, NULL, 0), 0);
	expect("mbtowc: after the clear", ariel_mbtowc(wu, "A", 1) == 1 && wu[0] == 'A', 1);
	clear_err();
	expect("mbtowc: a 4-byte lead -1, errno 86", ariel_mbtowc(wu, "\xf0\x9f\x98\x80", 4) == -1 && err() == 86, 1);
	ariel_mbrtowc(NULL, NULL, 0, NULL);
	/* control: glibc's mbtowc in the C locale refuses e-acute, so the check above sees a stand-in */
	wchar_t gw;
	expect("control: glibc's mbtowc of e-acute is not 2", mbtowc(&gw, "\xc3\xa9", 2) != 2, 1);

	char mb[4] = { 0, 0, 0, 0x5a };
	expect("wcrtomb 'A'", (long long)ariel_wcrtomb(mb, 'A', NULL), 1);
	expect("wcrtomb U+00E9", (long long)ariel_wcrtomb(mb, 0xe9, NULL), 2);
	expect("wcrtomb U+00E9 bytes", (unsigned char)mb[0] == 0xc3 && (unsigned char)mb[1] == 0xa9, 1);
	expect("wcrtomb U+20AC", (long long)ariel_wcrtomb(mb, 0x20ac, NULL), 3);
	expect("wcrtomb U+20AC bytes, the 4th kept", (unsigned char)mb[0] == 0xe2 && (unsigned char)mb[1] == 0x82 &&
	       (unsigned char)mb[2] == 0xac && mb[3] == 0x5a, 1);
	expect("wcrtomb: only 16 bits taken", (long long)ariel_wcrtomb(mb, 0x10041, NULL), 1);
	expect("wcrtomb: null destination is 1", (long long)ariel_wcrtomb(NULL, 0x20ac, NULL), 1);

	const uint16_t ws[] = { 'd', 'o', 'o', 'm', 0, 'x' };
	expect("wcschr 'o'", ariel_wcschr(ws, 'o') == ws + 1, 1);
	expect("wcschr: absent", ariel_wcschr(ws, 'x') == NULL, 1);
	expect("wcschr: 0 gives the terminator", ariel_wcschr(ws, 0) == ws + 4, 1);
	expect("wcschr: 16 bits of c", ariel_wcschr(ws, 0x1006d) == ws + 3, 1);
	uint16_t wm[6] = { 1, 2, 3, 4, 5, 0x7777 };
	expect("wmemmove returns dst", ariel_wmemmove(wm + 1, wm, 4) == wm + 1, 1);
	expect("wmemmove: overlap, 4 units", wm[0] == 1 && wm[1] == 1 && wm[2] == 2 && wm[3] == 3 && wm[4] == 4 &&
	       wm[5] == 0x7777, 1);

	ariel_lldiv_t q = ariel_lldiv(-7, 2);
	expect("lldiv(-7, 2) toward zero", q.quot == -3 && q.rem == -1, 1);
	q = ariel_lldiv(LLONG_MIN, -1);
	expect("lldiv(LLONG_MIN, -1) wraps", q.quot == LLONG_MIN && q.rem == 0, 1);
	expect("lldiv by 0 stops the run", in_child(lldiv_zero), 9);

	/* lot hb6: the narrow class table, the console's mask bits (research/clean-room/libc.md section 3) */
	expect("isalpha 'a' is the lower bit 0x10", ariel_isalpha('a'), 0x10);
	expect("isalpha 'Q' is the upper bit 0x02", ariel_isalpha('Q'), 0x02);
	expect("isalnum '7' is the digit bit 0x20", ariel_isalnum('7'), 0x20);
	expect("isspace tab 0x40", ariel_isspace('\t'), 0x40);
	expect("isspace ' ' 0x04", ariel_isspace(' '), 0x04);
	expect("isprint ' ' 0x04", ariel_isprint(' '), 0x04);
	expect("isprint tab 0", ariel_isprint('\t'), 0);
	expect("iscntrl DEL 0x80", ariel_iscntrl(0x7f), 0x80);
	expect("iscntrl newline 0x80", ariel_iscntrl('\n'), 0x80);
	expect("ispunct '~' 0x08", ariel_ispunct('~'), 0x08);
	expect("ispunct 'a' 0", ariel_ispunct('a'), 0);
	expect("islower 'a' 0x10", ariel_islower('a'), 0x10);
	expect("isupper 'a' 0", ariel_isupper('a'), 0);
	expect("isxdigit 'f' 0x01", ariel_isxdigit('f'), 0x01);
	expect("isxdigit 'g' 0", ariel_isxdigit('g'), 0);
	expect("isalpha EOF 0", ariel_isalpha(-1), 0);
	expect("isalpha 0xe9 0 (the C locale)", ariel_isalpha(0xe9), 0);
	expect("isalpha signed 0xe9 (-23) 0", ariel_isalpha(-23), 0);
	expect("tolower 'A'", ariel_tolower('A'), 'a');
	expect("tolower EOF kept", ariel_tolower(-1), -1);
	expect("tolower -23 kept", ariel_tolower(-23), -23);
	expect("toupper 'z'", ariel_toupper('z'), 'Z');
	expect("toupper 0xe9 kept", ariel_toupper(0xe9), 0xe9);
	expect("isalpha 256 stops the run", in_child(isalpha_out_of_range), 9);
	expect("toupper -129 stops the run", in_child(toupper_out_of_range), 9);

	/* the rune data (research/clean-room/libc.md section 4): the header fields one by one, then
	 * the whole table against FreeBSD 11.0's lib/libc/locale/table.c (written below as its runs
	 * of rows) and the narrow calls against it under section 3's masks */
	expect("_CurrentRuneLocale is _DefaultRuneLocale", ariel_CurrentRuneLocale == ariel_DefaultRuneLocale, 1);
	expect("rune magic RuneMagi", !memcmp(ariel_DefaultRuneLocale, "RuneMagi", 8), 1);
	expect("rune encoding NONE, the rest of its 32 bytes zero", !memcmp(ariel_DefaultRuneLocale + 8, "NONE", 5) &&
	       !memcmp(ariel_DefaultRuneLocale + 13, (const char[27]){ 0 }, 27), 1);
	expect("rune getrune / putrune null", rune_u64(40) == 0 && rune_u64(48) == 0, 1);
	expect("rune invalid 0xfffd", rune_i32(56), 0xfffd);
	bool tail0 = true;
	for (size_t o = 4160; o < 4224; o++)
		tail0 = tail0 && !ariel_DefaultRuneLocale[o];
	expect("rune ranges and variable empty", tail0, 1);
	expect("rune type '7': digit print graph hex number, value 7", (long long)rune_u64(64 + 8 * '7'), 0x450c07);
	expect("rune type 'b': lower hex print graph alpha, value 11", (long long)rune_u64(64 + 8 * 'b'), 0x5190b);
	expect("rune type 0x80 none", (long long)rune_u64(64 + 8 * 0x80), 0);
	expect("__mb_cur_max 1", ariel_mb_cur_max, 1);
	expect("__mb_sb_limit 256", ariel_mb_sb_limit, 256);
	expect("rune table: FreeBSD table.c's 256 types and both case maps", rune_table_wrong(ariel_DefaultRuneLocale), 0);
	expect("narrow calls: each byte's rune type under the console's masks", narrow_wrong(), 0);
	/* control 7: a copy of the table with one bit flipped ('?' loses its punctuation bit) must be seen */
	static unsigned char bent[4224];
	memcpy(bent, ariel_DefaultRuneLocale, sizeof bent);
	bent[64 + 8 * '?' + 1] ^= 0x20;
	int bent_wrong = rune_table_wrong(bent);

	/* wctype and the wide classes */
	expect("wctype alpha 0x100", (long long)ariel_wctype("alpha"), 0x100);
	expect("wctype alnum 0x400100", (long long)ariel_wctype("alnum"), 0x400100);
	expect("wctype rune 0xffffff00", (long long)ariel_wctype("rune"), 0xffffff00);
	expect("wctype Alpha (case) 0", (long long)ariel_wctype("Alpha"), 0);
	expect("wctype empty 0", (long long)ariel_wctype(""), 0);
	expect("wctype number 0x400000", (long long)ariel_wctype("number"), 0x400000);
	expect("iswalpha 'a'", !!ariel_iswalpha('a'), 1);
	expect("iswalpha 0xe9 0", ariel_iswalpha(0xe9), 0);
	expect("iswalpha 0x141 0 (no class from 256 up)", ariel_iswalpha(0x141), 0);
	expect("iswalpha WEOF 0", ariel_iswalpha(0xffffffff), 0);
	expect("iswalnum '5'", !!ariel_iswalnum('5'), 1);
	expect("iswdigit '5'", !!ariel_iswdigit('5'), 1);
	expect("iswblank tab", !!ariel_iswblank('\t'), 1);
	expect("iswblank newline 0", ariel_iswblank('\n'), 0);
	expect("iswspace newline", !!ariel_iswspace('\n'), 1);
	expect("iswcntrl 0", !!ariel_iswcntrl(0), 1);
	expect("iswgraph ' ' 0", ariel_iswgraph(' '), 0);
	expect("iswprint ' '", !!ariel_iswprint(' '), 1);
	expect("iswpunct '!'", !!ariel_iswpunct('!'), 1);
	expect("iswupper 'A'", !!ariel_iswupper('A'), 1);
	expect("iswlower 'A' 0", ariel_iswlower('A'), 0);
	expect("iswxdigit 'F'", !!ariel_iswxdigit('F'), 1);
	expect("iswctype '7' number", !!ariel_iswctype('7', ariel_wctype("number")), 1);
	expect("iswctype 'A' mask 0", ariel_iswctype('A', 0), 0);
	expect("towlower 'A'", ariel_towlower('A'), 'a');
	expect("towlower 0xc9 kept", ariel_towlower(0xc9), 0xc9);
	expect("towupper 0x10061 kept", ariel_towupper(0x10061), 0x10061);
	expect("towupper WEOF kept", ariel_towupper(0xffffffff), 0xffffffff);

	/* btowc / wctob (research/clean-room/libc.md section 4) */
	clear_err();
	expect("btowc EOF is WEOF", ariel_btowc(-1), 0xffffffff);
	expect("btowc 'A'", ariel_btowc('A'), 'A');
	expect("btowc 0x141 is its byte 'A'", ariel_btowc(0x141), 'A');
	expect("btowc lead 0xe9 WEOF, errno untouched", ariel_btowc(0xe9) == 0xffffffff && err() == 0, 1);
	expect("btowc continuation 0x80 WEOF, errno 86", ariel_btowc(0x80) == 0xffffffff && err() == 86, 1);
	clear_err();
	expect("btowc 0xf0 WEOF, errno 86", ariel_btowc(0xf0) == 0xffffffff && err() == 86, 1);
	clear_err();
	expect("btowc lead 0xc3 WEOF, errno untouched", ariel_btowc(0xc3) == 0xffffffff && err() == 0, 1);
	expect("btowc continuation 0xbf WEOF, errno 86", ariel_btowc(0xbf) == 0xffffffff && err() == 86, 1);
	expect("wctob 'A'", ariel_wctob('A'), 'A');
	expect("wctob 0x80 -1", ariel_wctob(0x80), -1);
	expect("wctob 0x20ac -1", ariel_wctob(0x20ac), -1);
	expect("wctob 0x10041: the 16-bit unit 'A'", ariel_wctob(0x10041), 'A');
	expect("wctob 0x80000000: the 16-bit unit 0", ariel_wctob(0x80000000u), 0);

	/* ---- lot hb7: the locale group, "C" only ---- */
	/* setlocale (AnyPS5 StdioExtras.cpp:97-101) */
	expect("setlocale null is C", !strcmp(ariel_setlocale(0, NULL), "C"), 1);
	expect("setlocale empty is C", !strcmp(ariel_setlocale(1, ""), "C"), 1);
	expect("setlocale C is C", !strcmp(ariel_setlocale(6, "C"), "C"), 1);
	expect("setlocale POSIX is null", ariel_setlocale(0, "POSIX") == NULL, 1);
	expect("setlocale en_US.UTF-8 is null", ariel_setlocale(0, "en_US.UTF-8") == NULL, 1);

	/* localeconv: Dinkumware's lconv (research/clean-room/libc.md section 6) */
	void *lc = ariel_localeconv();
	expect("localeconv: one object", lc == ariel_localeconv(), 1);
	int lc_ok = 1;
	for (size_t i = 0; i < 7; i++)
		lc_ok &= !strcmp(lc_str(lc, i * 8), "");
	expect("localeconv: the seven monetary strings empty", lc_ok, 1);
	lc_ok = 1;
	for (size_t i = 0; i < 14; i++)
		lc_ok &= ((const signed char *)lc)[56 + i] == CHAR_MAX;
	expect("localeconv: the fourteen chars CHAR_MAX", lc_ok, 1);
	expect("localeconv: decimal_point at 0x48 is .", !strcmp(lc_str(lc, 0x48), "."), 1);
	expect("localeconv: grouping, thousands_sep empty", !strcmp(lc_str(lc, 0x50), "") && !strcmp(lc_str(lc, 0x58), ""), 1);
	expect("localeconv: frac grouping / sep empty", !strcmp(lc_str(lc, 0x60), "") && !strcmp(lc_str(lc, 0x68), ""), 1);
	expect("localeconv: false at 0x70", !strcmp(lc_str(lc, 0x70), "false"), 1);
	expect("localeconv: true at 0x78", !strcmp(lc_str(lc, 0x78), "true"), 1);
	expect("localeconv: no / yes empty", !strcmp(lc_str(lc, 0x80), "") && !strcmp(lc_str(lc, 0x88), ""), 1);

	/* strcoll / strxfrm (research/clean-room/libc.md section 6) */
	expect("strcoll abc abd", ariel_strcoll("abc", "abd"), -1);
	expect("strcoll equal", ariel_strcoll("abc", "abc"), 0);
	expect("strcoll unsigned bytes: e9 - 61", ariel_strcoll("\xe9", "a"), 0x88);
	expect("strcoll ab a: the b", ariel_strcoll("ab", "a"), 'b');
	char xf[8];
	memset(xf, 'x', sizeof xf);
	expect("strxfrm length", ariel_strxfrm(xf, "abc", 8), 3);
	expect("strxfrm copy with its terminator", !memcmp(xf, "abc\0x", 5), 1);
	memset(xf, 'x', sizeof xf);
	expect("strxfrm cut: length", ariel_strxfrm(xf, "abc", 2), 3);
	expect("strxfrm cut: 2 bytes, no terminator", !memcmp(xf, "abx", 3), 1);
	memset(xf, 'x', sizeof xf);
	expect("strxfrm exact: count 3", ariel_strxfrm(xf, "abc", 3) == 3 && !memcmp(xf, "abcx", 4), 1);
	expect("strxfrm count 0, null destination", ariel_strxfrm(NULL, "abcd", 0), 4);

	/* wcscmp / wcscoll / wcsxfrm on 16-bit units (research/clean-room/libc.md section 6) */
	static const uint16_t wa[] = { 'A', 0xe9, 0 }, wb[] = { 'A', 0x20ac, 0 }, wc_[] = { 0x8000, 0 },
		wd[] = { 'A', 0 }, we[] = { 'A', 0xe9, 0 };
	expect("wcscmp e9 < 20ac", ariel_wcscmp(wa, wb), -1);
	expect("wcscmp 20ac > e9", ariel_wcscmp(wb, wa), 1);
	expect("wcscmp equal", ariel_wcscmp(wa, we), 0);
	expect("wcscmp unsigned: 8000 > A", ariel_wcscmp(wc_, wd), 1);
	expect("wcscmp longer is 1, not a difference", ariel_wcscmp(wa, wd), 1);
	expect("wcscoll is wcscmp", ariel_wcscoll(wa, wb) == -1 && ariel_wcscoll(wa, we) == 0, 1);
	uint16_t wx[6];
	for (int i = 0; i < 6; i++)
		wx[i] = 0xbeef;
	expect("wcsxfrm length", ariel_wcsxfrm(wx, wa, 6), 2);
	expect("wcsxfrm copy with its terminator", wx[0] == 'A' && wx[1] == 0xe9 && wx[2] == 0 && wx[3] == 0xbeef, 1);
	for (int i = 0; i < 6; i++)
		wx[i] = 0xbeef;
	expect("wcsxfrm cut", ariel_wcsxfrm(wx, wa, 1) == 2 && wx[0] == 'A' && wx[1] == 0xbeef, 1);
	expect("wcsxfrm count 0, null destination", ariel_wcsxfrm(NULL, wb, 0), 2);

	/* mbrlen (research/clean-room/libc.md section 5) */
	uint16_t wu1;
	expect("mbrlen euro", ariel_mbrlen("\xe2\x82\xac", 3, NULL), 3);
	expect("mbrlen A", ariel_mbrlen("A", 5, NULL), 1);
	expect("mbrlen NUL", ariel_mbrlen("", 1, NULL), 0);
	expect("mbrlen count 0 is -2", ariel_mbrlen("A", 0, NULL), (long long)(size_t)-2);
	expect("mbrlen euro cut is -2", ariel_mbrlen("\xe2\x82", 2, NULL), (long long)(size_t)-2);
	/* mbrtowc's own state still holds the lone 0xe2 left above: the 0xac continues that one
	 * (-2), where mbrlen's pending euro would have ended (1, 0x20ac) */
	expect("mbrlen: not mbrtowc's state", ariel_mbrtowc(&wu1, "\xac", 1, NULL), (long long)(size_t)-2);
	expect("mbrlen: its own state continues", ariel_mbrlen("\xac", 1, NULL), 1);
	expect("mbrlen e-acute cut is -2", ariel_mbrlen("\xc3", 1, NULL), (long long)(size_t)-2);
	expect("mbrlen: null source clears, 0", ariel_mbrlen(NULL, 0, NULL), 0);
	expect("mbrlen: after the clear", ariel_mbrlen("A", 1, NULL), 1);
	unsigned char lst[16] = { 0 };
	expect("mbrlen on the title's state", ariel_mbrlen("\xc3", 1, lst), (long long)(size_t)-2);
	expect("mbrlen on the title's state: the rest", ariel_mbrlen("\xa9", 1, lst), 1);
	clear_err();
	expect("mbrlen continuation alone -1, errno 86", ariel_mbrlen("\x80", 1, NULL) == (size_t)-1 && err() == 86, 1);

	/* mbsrtowcs (research/clean-room/libc.md section 5) */
	static const char mbs[] = "A\xc3\xa9\xe2\x82\xac";
	uint16_t mw[8];
	const char *mp = mbs;
	for (int i = 0; i < 8; i++)
		mw[i] = 0xbeef;
	expect("mbsrtowcs 3 characters", ariel_mbsrtowcs(mw, &mp, 8, NULL), 3);
	expect("mbsrtowcs units and terminator", mw[0] == 'A' && mw[1] == 0xe9 && mw[2] == 0x20ac && mw[3] == 0 && mw[4] == 0xbeef, 1);
	expect("mbsrtowcs: the source null at the end", mp == NULL, 1);
	mp = mbs;
	for (int i = 0; i < 8; i++)
		mw[i] = 0xbeef;
	expect("mbsrtowcs capacity 2", ariel_mbsrtowcs(mw, &mp, 2, NULL), 2);
	expect("mbsrtowcs capacity 2: source at the euro", mp == mbs + 3 && mw[1] == 0xe9 && mw[2] == 0xbeef, 1);
	mp = mbs;
	expect("mbsrtowcs no destination counts", ariel_mbsrtowcs(NULL, &mp, 0, NULL), 3);
	expect("mbsrtowcs no destination: source kept", mp == mbs, 1);
	mw[0] = 0xbeef;
	expect("mbsrtowcs capacity 0 zeroes the first unit", ariel_mbsrtowcs(mw, &mp, 0, NULL) == 0 && mw[0] == 0 && mp == mbs, 1);
	static const char mbad[] = "A\x80Z";
	mp = mbad;
	clear_err();
	expect("mbsrtowcs invalid -1, errno 86", ariel_mbsrtowcs(mw, &mp, 8, NULL) == (size_t)-1 && err() == 86, 1);
	expect("mbsrtowcs invalid: source at the bad byte", mp == mbad + 1 && mw[0] == 'A', 1);
	static const char mcut[] = "A\xe2\x82";
	mp = mcut;
	clear_err();
	expect("mbsrtowcs cut sequence -1, errno 86", ariel_mbsrtowcs(NULL, &mp, 0, NULL) == (size_t)-1 && err() == 86 && mp == mcut, 1);

	/* wcstombs (research/clean-room/libc.md section 5) */
	static const uint16_t ws3[] = { 'A', 0xe9, 0x20ac, 0 };
	char mbo[10];
	expect("wcstombs no destination: 6 bytes", ariel_wcstombs(NULL, ws3, 0), 6);
	memset(mbo, 'x', sizeof mbo);
	expect("wcstombs 6", ariel_wcstombs(mbo, ws3, 10), 6);
	expect("wcstombs bytes and terminator", !memcmp(mbo, "A\xc3\xa9\xe2\x82\xac\0x", 8), 1);
	memset(mbo, 'x', sizeof mbo);
	expect("wcstombs capacity 2 cuts inside e-acute", ariel_wcstombs(mbo, ws3, 2) == 2 && !memcmp(mbo, "A\xc3x", 3), 1);
	memset(mbo, 'x', sizeof mbo);
	expect("wcstombs capacity 6: no terminator", ariel_wcstombs(mbo, ws3, 6) == 6 && mbo[6] == 'x', 1);

	/* ---- the controls ---- */
	ariel_heap_control_no_merge = true;
	bool merged = merge_check(cap);
	ariel_heap_control_no_merge = false;
	printf("[libc_core] control 1 (must fail): a free that does not merge, the 3/4 block %s\n",
	       merged ? "given: NOT SEEN" : "refused: seen");
	clear_err();
	strtol("99999999999999999999", NULL, 10);
	int bare = err();
	printf("[libc_core] control 2 (must fail): glibc's strtol bare, the title's errno %d: %s\n", bare,
	       bare ? "NOT SEEN" : "seen");

	/* control 3: glibc's own mbrtowc (32-bit wchar_t) into the title's 16-bit buffer must spill
	 * into the unit after it: the defect the 16-bit functions avoid */
	uint16_t spill[4] = { 0, 0xbeef, 0, 0 };
	mbstate_t gst;
	memset(&gst, 0, sizeof gst);
	mbrtowc((wchar_t *)(void *)spill, "A", 1, &gst);
	bool kept = spill[1] == 0xbeef;
	printf("[libc_core] control 3 (must fail): glibc's mbrtowc into 16-bit units, the next unit %s\n",
	       kept ? "kept: NOT SEEN" : "overwritten: seen");

	/* control 4: glibc's isalpha (the binding before lot hb6) answers with its own bit, not the
	 * console's lower-case bit 0x10, so the mask checks above see a glibc stand-in */
	int glibc_alpha = isalpha('a');
	bool same_alpha = glibc_alpha == 0x10;
	printf("[libc_core] control 4 (must fail): glibc's isalpha('a') = %#x, %s\n", glibc_alpha,
	       same_alpha ? "the console's 0x10: NOT SEEN" : "not the console's 0x10: seen");
	/* control 5: glibc's wctype("alpha") is a handle of its own, not FreeBSD's _CTYPE_A 0x100 */
	bool same_wctype = (uint64_t)wctype("alpha") == 0x100;
	printf("[libc_core] control 5 (must fail): glibc's wctype(\"alpha\") %s\n",
	       same_wctype ? "is 0x100: NOT SEEN" : "is not 0x100: seen");

	/* control 6: glibc's localeconv lays out POSIX's struct lconv (decimal_point first), so a
	 * title reading Dinkumware's decimal_point at 0x48 finds another field: the layout checks
	 * above see a glibc stand-in */
	bool same_lconv = !strcmp(lc_str(localeconv(), 0x48), ".");
	printf("[libc_core] control 6 (must fail): glibc's localeconv at 0x48 %s\n",
	       same_lconv ? "is \".\": NOT SEEN" : "is not \".\": seen");

	printf("[libc_core] control 7 (must fail): the rune table with one bit flipped, %d row(s) wrong: %s\n",
	       bent_wrong, bent_wrong == 1 ? "seen" : "NOT SEEN");

	bool ctl = !merged && !bare && !kept && !same_alpha && !same_wctype && !same_lconv && bent_wrong == 1;
	printf("[libc_core] %d checks, %d bad; %s\n", g_checks, g_bad,
	       ctl ? "the seven controls failed as they must" : "a CONTROL WAS NOT SEEN");
	return g_bad || !ctl;
}
