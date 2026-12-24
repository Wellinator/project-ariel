// SPDX-License-Identifier: MIT
/*
 * Project Ariel - test of libs/va_fit.h, the first-fit address search of kernel_direct.c's
 * choose_va (CPU only, make check).
 *
 * The reference is the search as it was in kernel_direct.c before 2026-11-10, copied here: every
 * candidate c = start, align_up(c + 16 KiB, a), ... tested against every occupied range, unsorted
 * (arena_free). va_first_fit must give the same answer (address, or none) for:
 *   - fixed cases with the real arena (0x200000000 .. 0xFC00000000, the hole, the low guard): an
 *     empty arena, a hint below the guard, a fit that would cross the hole, an alignment above the
 *     arena start (the unaligned first candidate), title B's pattern of back-to-back 64 KiB maps;
 *   - random sequences in a small window (so the reference's walk stays short): overlapping ranges
 *     (maps inside reservations), touching ranges, empty ones, alignments that are and are not
 *     16 KiB multiples, hints, a window too full for the length.
 * Control: a mutant that jumps to the blocking range's end without the candidate rule
 * (align_up(end, 16 KiB)) must disagree with the reference somewhere: the comparison sees a wrong
 * jump.
 * Also printed (not judged): the time of 1923 sequential 64 KiB searches, as title B makes.
 * Exit 0 = every case agreed and the control disagreed.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "libs/va_fit.h"

#define PAGE        (16ull << 10)
#define ARENA_START 0x200000000ull
#define ARENA_END   0xFC00000000ull
#define HOLE_START  0x7FFFFC000ull
#define HOLE_END    0x1000000000ull
#define MAXR        4096

/* ---- the reference: kernel_direct.c's choose_va loop and arena_free, before 2026-11-10 ---- */
static bool ref_free(const struct va_range *r, unsigned n, uint64_t va, uint64_t len, uint64_t end)
{
	if (va + len > end)
		return false;
	for (unsigned i = 0; i < n; i++)
		if (va < r[i].hi && r[i].lo < va + len)
			return false;
	return true;
}

static int ref_fit(const struct va_range *r, unsigned n, uint64_t start, uint64_t len, uint64_t a, uint64_t end,
		   uint64_t *out)
{
	uint64_t c = start;
	while (c + len <= end && !ref_free(r, n, c, len, end))
		c = va_align_up(c + PAGE, a);
	if (c + len <= end) {
		*out = c;
		return 0;
	}
	return -1;
}

/* ---- the control: a jump to the range's end, page-aligned, ignoring a ---- */
static int mutant_fit(const struct va_range *r, unsigned n, uint64_t start, uint64_t len, uint64_t end, uint64_t *out)
{
	uint64_t c = start;
	unsigned k = 0;
	for (;;) {
		if (c + len > end)
			return -1;
		while (k < n && r[k].hi <= c)
			k++;
		if (k == n || r[k].lo >= c + len) {
			*out = c;
			return 0;
		}
		c = va_align_up(r[k].hi, PAGE);
	}
}

static int g_bad, g_cases;
static struct va_range g_r[MAXR], g_m[MAXR];

/* one comparison; the ranges are in g_r[0..n), unsorted. mutant: count disagreements instead */
static bool compare(const char *what, unsigned n, uint64_t start, uint64_t len, uint64_t a, uint64_t end,
		    bool mutant)
{
	uint64_t want = 0, got = 0;
	int wr = ref_fit(g_r, n, start, len, a, end, &want);
	memcpy(g_m, g_r, n * sizeof *g_r);
	unsigned m = va_ranges_merge(g_m, n);
	int gr = mutant ? mutant_fit(g_m, m, start, len, end, &got) : va_first_fit(g_m, m, start, len, a, PAGE, end, &got);
	bool same = wr == gr && (wr || want == got);
	if (!mutant) {
		g_cases++;
		if (!same) {
			g_bad++;
			printf("[bad] %s: start %#" PRIx64 " len %#" PRIx64 " a %#" PRIx64 ": got %d %#" PRIx64
			       ", want %d %#" PRIx64 "\n", what, start, len, a, gr, got, wr, want);
		}
	}
	return same;
}

static uint64_t g_seed = 0x9e3779b97f4a7c15ull;
static uint64_t rnd(void)
{
	g_seed ^= g_seed << 13, g_seed ^= g_seed >> 7, g_seed ^= g_seed << 17;
	return g_seed;
}

/* the real arena's fixed ranges, as choose_va adds them */
static unsigned arena_base(void)
{
	g_r[0] = (struct va_range){ 0, 0x10000 };
	g_r[1] = (struct va_range){ HOLE_START, HOLE_END };
	return 2;
}

static void fixed_cases(void)
{
	unsigned n = arena_base();
	compare("empty arena", n, ARENA_START, 64 << 10, PAGE, ARENA_END, false);
	compare("hint below the guard", n, 0x4000, 0x8000, PAGE, ARENA_END, false);
	compare("hint at 0x10000", n, 0x10000, PAGE, PAGE, ARENA_END, false);
	compare("fit crossing the hole", n, HOLE_START - (1 << 20), 2 << 20, PAGE, ARENA_END, false);
	compare("2 MiB aligned below the hole", n, HOLE_START - (3 << 20), 2 << 20, 2 << 20, ARENA_END, false);
	compare("16 GiB alignment, unaligned start", n, ARENA_START, 1 << 20, 16ull << 30, ARENA_END, false);
	compare("12 GiB alignment (not a power of 2)", n, ARENA_START, 1 << 20, 12ull << 30, ARENA_END, false);
	compare("4 KiB alignment", n, ARENA_START + 0x1000, 3 * PAGE, 0x1000, ARENA_END, false);
	compare("24 KiB alignment", n, ARENA_START, 3 * PAGE, 0x6000, ARENA_END, false);
	compare("no room at the top", n, ARENA_END - PAGE, 2 * PAGE, PAGE, ARENA_END, false);
	/* title B: 64 KiB maps back to back from the arena start, a 20 MiB one first */
	g_r[n++] = (struct va_range){ ARENA_START, ARENA_START + (20 << 20) };
	for (unsigned i = 0; i < 300; i++) {
		uint64_t at = 0;
		if (!compare("title B's pattern", n, ARENA_START, 64 << 10, PAGE, ARENA_END, false))
			break;
		ref_fit(g_r, n, ARENA_START, 64 << 10, PAGE, ARENA_END, &at);
		g_r[n++] = (struct va_range){ at, at + (64 << 10) };
	}
	/* a reservation with maps inside it and a gap after */
	n = arena_base();
	g_r[n++] = (struct va_range){ ARENA_START, ARENA_START + (8 << 20) };
	g_r[n++] = (struct va_range){ ARENA_START + (1 << 20), ARENA_START + (2 << 20) };
	g_r[n++] = (struct va_range){ ARENA_START + (9 << 20), ARENA_START + (10 << 20) };
	compare("maps inside a reservation", n, ARENA_START, 1 << 20, PAGE, ARENA_END, false);
	compare("maps inside a reservation, 2 MiB", n, ARENA_START, 2 << 20, 2 << 20, ARENA_END, false);
}

static const uint64_t g_aligns[] = { PAGE, PAGE, PAGE, 2 * PAGE, 4 * PAGE, 64 << 10, 2 << 20, 0x1000, 0x6000, 3 * PAGE,
				     0x5000, 1 << 20 };

/* a random case in a window of 'span' bytes above the arena start */
static void random_case(bool mutant, unsigned *disagree)
{
	uint64_t span = (rnd() % 4 + 1) << 24;          /* 16-64 MiB: the reference walks <= 4096 pages */
	uint64_t base = ARENA_START, end = base + span;
	unsigned n = (unsigned)(rnd() % 64);
	for (unsigned i = 0; i < n; i++) {
		uint64_t lo = base + (rnd() % (span / PAGE)) * PAGE;
		uint64_t len = (rnd() % 64 + 1) * PAGE;     /* never 0: len 0 is EINVAL at every entry */
		if (rnd() % 4 == 0)                             /* touching the previous range */
			lo = i ? g_r[i - 1].hi : lo;
		if (rnd() % 6 == 0)                             /* an unaligned piece (a host page) */
			lo += 0x1000;
		g_r[i] = (struct va_range){ lo, lo + len };
	}
	uint64_t len = (rnd() % 32 + 1) * PAGE;
	if (rnd() % 10 == 0)
		len = span;                                     /* too big: no answer */
	uint64_t a = g_aligns[rnd() % (sizeof g_aligns / sizeof *g_aligns)];
	uint64_t start = base;
	if (rnd() % 3 == 0)
		start = va_align_up(base + rnd() % span, a);   /* a hint, as choose_va aligns it */
	if (!compare("random", n, start, len, a, end, mutant) && disagree)
		(*disagree)++;
}

int main(void)
{
	fixed_cases();
	for (unsigned i = 0; i < 20000; i++)
		random_case(false, NULL);

	unsigned disagree = 0;
	g_seed = 0x2545f4914f6cdd1dull;
	for (unsigned i = 0; i < 20000; i++)
		random_case(true, &disagree);
	unsigned n = arena_base();
	g_r[n++] = (struct va_range){ ARENA_START, ARENA_START + 0x5000 };
	if (!compare("control, fixed", n, ARENA_START, PAGE, 2 << 20, ARENA_END, true))
		disagree++;
	printf("[control] the mutant jump (range end, 16 KiB aligned) disagreed in %u of 20001 cases\n", disagree);
	if (!disagree) {
		printf("[bad] control: the comparison did not see a wrong jump\n");
		g_bad++;
	}

	/* the time of title B's 1923 searches, each over every map so far (sort + merge included) */
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	static struct va_range r[2048], m[2048];
	n = 0;
	r[n++] = (struct va_range){ 0, 0x10000 };
	r[n++] = (struct va_range){ HOLE_START, HOLE_END };
	r[n++] = (struct va_range){ ARENA_START, ARENA_START + (20 << 20) };
	uint64_t at = 0, last = 0;
	for (unsigned i = 0; i < 1923; i++) {
		memcpy(m, r, n * sizeof *r);
		unsigned k = va_ranges_merge(m, n);
		if (va_first_fit(m, k, ARENA_START, 64 << 10, PAGE, PAGE, ARENA_END, &at) ||
		    (i && at != last + (64 << 10))) {
			printf("[bad] sequential map %u at %#" PRIx64 "\n", i, at);
			g_bad++;
			break;
		}
		last = at;
		r[n++] = (struct va_range){ at, at + (64 << 10) };
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	double ms = (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
	printf("[time] 1923 sequential 64 KiB searches: %.1f ms in all (not judged; the board took 45.6 s)\n", ms);

	printf("%s: %d case(s), %d bad\n", g_bad ? "FAIL" : "PASS", g_cases, g_bad);
	return g_bad != 0;
}
