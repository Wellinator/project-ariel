// SPDX-License-Identifier: MIT
/*
 * Project Ariel - differential test of kd_maps.h's address search (kmr_choose_va: the VA tree's gap
 * augment, S5 of the direct-memory churn work) against libs/kd_choose_va_linear.h, kernel_direct.c's
 * choose_va search before S5 (every record walked into a list with the low 64 KiB, the hole and the
 * reservations, sorted, merged, va_first_fit; verbatim, test only). CPU only, make check.
 *
 * kernel_direct.c builds the other ranges (0x10000, the hole, the reservations), merges them and
 * calls kmr_choose_va with start = the hint aligned up (or the arena's start); this test does the
 * same, with kernel_direct.c's constants (kernel_direct.c:56-64).
 *
 * 1. Random operations (seeded xorshift64*, 10^6; argv[1] may lower it): maps at a chosen address
 *    (first-fit packing) or at a random one (a fixed map: what it covers unmapped first), unmaps
 *    (whole records, holes, runs: the cuts), reservations added (overlapping records and each other)
 *    and removed (up to 256), and on every operation one search through both sides: hints none,
 *    in the records' region (page-aligned or any byte), below the arena, at the hole, at the
 *    arena's end, at a record's or reservation's edge, anywhere below 2^40 or anywhere; alignments
 *    16 KiB, 32 KiB-2 MiB, multiples of 16 KiB that are not powers of two, 4 MiB-1 GiB, 2^36-2^63,
 *    and (1 in 5,000) 4-12 KiB; lengths 1-16 pages, to 256 pages, to 256 MiB, to 2^40, and any.
 *    The address or the error identical on every one. The live count is swept: up to 1,000, down
 *    to 100, up to 2,000, down to 0 (the reference sorts every record on each call). Every 1,000
 *    operations (every one for the first 2,000): the VA tree's red-black invariants and its
 *    augment (max end, first start, longest inner gap) recomputed from scratch.
 * 2. Cost by visits (KMR_VISIT, KD_RB_VISIT), the tree side alone, at n = 1,000 and 16,000 live
 *    records (about 25 % of the span mapped) with 16 reservations in it: the worst search at
 *    16 KiB alignment within its bound and growing less than 2 times from 1k to 16k; 2 MiB said.
 * Controls (KMR_MUTATION, make check): 6 the gap fields not updated at a cut: "[bad] aug"; 7 a
 * collision with the other ranges ignored: "[bad] diff"; 8 the search as an in-order walk:
 * "[bad] cost" only.
 * Exit 0 = no [bad] line.
 */
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t g_visits, g_emul;
#define KD_RB_VISIT(n) ((void)(n), g_visits++)
#define KMR_VISIT(n) ((void)(n), g_visits++)
#define KMR_FIT_EMUL() ((void)g_emul++)
#include "libs/kd_maps.h"
#include "libs/kd_choose_va_linear.h"

#define PAGE        (16ull << 10)
#define ARENA_START 0x200000000ull      /* kernel_direct.c's */
#define ARENA_END   0xFC00000000ull
#define HOLE_START  0x7FFFFC000ull
#define HOLE_END    0x1000000000ull
#define MAX_RESV    256u
#define REGION      (4ull << 30)        /* the records' main region: [ARENA_START, + 4 GiB) */
#define CAP         24576u
#ifndef RANDOM_OPS
#define RANDOM_OPS 1000000u
#endif
#define COST_C      12.0

static struct kmr_rec g_pool[CAP];
static struct kmr_table T;
static unsigned g_serial;
static struct va_range g_resv[MAX_RESV];
static unsigned g_nresv;
static struct va_range g_busy[CAP + MAX_RESV + 2];
static struct kmr_range g_other[MAX_RESV + 2];
static struct kmr_rec *g_s[CAP];
static unsigned g_ops = RANDOM_OPS;

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
	g_rng ^= g_rng >> 12;
	g_rng ^= g_rng << 25;
	g_rng ^= g_rng >> 27;
	return g_rng * 0x2545F4914F6CDD1Dull;
}
static uint64_t rnd_below(uint64_t n) { return n ? rnd() % n : 0; }

enum { K_RB, K_AUG, K_DIFF, K_COST, K_N };
static const char *const g_kind_name[K_N] = { "rb", "aug", "diff", "cost" };
static unsigned g_bad, g_bad_kind[K_N];

static void bad(int kind, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void bad(int kind, const char *fmt, ...)
{
	g_bad++;
	if (g_bad_kind[kind]++ < 5) {
		va_list ap;
		va_start(ap, fmt);
		printf("[bad] %s: ", g_kind_name[kind]);
		vprintf(fmt, ap);
		printf("\n");
		va_end(ap);
	}
}

static void tables_reset(void)
{
	memset(&T, 0, sizeof T);
	T.pool = g_pool, T.cap = CAP;
	g_nresv = 0;
}

/* ---- the records: kernel_direct.c's sequences (map_piece's link, cut_maps, maps_inside) ---- */

static void t_link(uint64_t va, uint64_t len)
{
	struct kmr_rec *m = kmr_new(&T);
	m->va = va, m->len = len, m->serial = ++g_serial;
	kmr_link(&T, m);
}

static void t_munmap(uint64_t lo, uint64_t hi)
{
	unsigned k = kmr_collect_crossing(&T, lo, g_s) + kmr_collect_crossing(&T, hi, g_s);
	if (T.n + k > T.cap)
		return;
	k = kmr_collect_crossing(&T, lo, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], lo, true, &g_serial);
	k = kmr_collect_crossing(&T, hi, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], hi, true, &g_serial);
	k = 0;
	for (struct kmr_rec *m = kmr_meet_first(&T, lo, hi); m; m = kmr_meet_next(m, lo, hi))
		if (m->va >= lo && m->va + m->len <= hi)
			g_s[k++] = m;
	for (unsigned i = 0; i < k; i++)
		kmr_remove(&T, g_s[i]);
}

/* ---- the two sides ---- */

static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }   /* kernel_direct.c's */

/* choose_va_ph's search through kd_maps.h, as kernel_direct.c calls it */
static int t_choose(uint64_t hint, uint64_t len, uint64_t a, uint64_t *out)
{
	unsigned n = 0;
	g_other[n++] = (struct kmr_range){ 0, 0x10000 };
	g_other[n++] = (struct kmr_range){ HOLE_START, HOLE_END };
	for (unsigned i = 0; i < g_nresv; i++)
		g_other[n++] = (struct kmr_range){ g_resv[i].lo, g_resv[i].hi };
	n = kmr_ranges_merge(g_other, n);
	uint64_t start = hint ? align_up(hint, a) : ARENA_START;
	return kmr_choose_va(&T, g_other, n, start, ARENA_START, len, a, PAGE, ARENA_END, out);
}

static int l_choose(uint64_t hint, uint64_t len, uint64_t a, uint64_t *out)
{
	uint64_t start = hint ? align_up(hint, a) : ARENA_START;
	return kcl_choose_va(&T, g_resv, g_nresv, g_busy, start, ARENA_START, HOLE_START, HOLE_END, ARENA_END, len, a, PAGE,
			     out);
}

/* ---- the full check: red-black, and the augment recomputed ---- */

static int rb_check(const struct kd_rb_node *n, const struct kd_rb_node *parent)
{
	if (!n)
		return 1;
	if (n->parent != parent || (n->red && ((n->left && n->left->red) || (n->right && n->right->red)))) {
		bad(K_RB, "a parent pointer or a red node's child wrong");
		return -1;
	}
	int l = rb_check(n->left, n), r = rb_check(n->right, n);
	if (l < 0 || r < 0)
		return -1;
	if (l != r) {
		bad(K_RB, "black heights %d left, %d right", l, r);
		return -1;
	}
	return l + !n->red;
}

struct aug {
	uint64_t max_end, min, gap;
};

/* from scratch, in order: the subtree's records, the largest end so far, the longest inner gap */
static void aug_walk(const struct kd_rb_node *n, bool *first, uint64_t *pe, struct aug *a)
{
	if (!n)
		return;
	aug_walk(n->left, first, pe, a);
	const struct kmr_rec *r = KMR_VA(n);
	if (*first) {
		a->min = r->va;
		*first = false;
	} else if (r->va > *pe && r->va - *pe > a->gap) {
		a->gap = r->va - *pe;
	}
	if (r->va + r->len > *pe)
		*pe = r->va + r->len;
	a->max_end = *pe;
	aug_walk(n->right, first, pe, a);
}

static unsigned aug_check(const struct kd_rb_node *n, unsigned op)
{
	if (!n)
		return 0;
	unsigned c = aug_check(n->left, op) + aug_check(n->right, op);
	struct aug a = { 0, 0, 0 };
	bool first = true;
	uint64_t pe = 0;
	aug_walk(n, &first, &pe, &a);
	const struct kmr_rec *r = KMR_VA(n);
	if (r->va_max_end != a.max_end || r->va_min != a.min || r->va_max_gap != a.gap) {
		bad(K_AUG, "op %u: record at %#" PRIx64 ": max end %#" PRIx64 " min %#" PRIx64 " gap %#" PRIx64
		    " (recomputed %#" PRIx64 " %#" PRIx64 " %#" PRIx64 ")", op, r->va, r->va_max_end, r->va_min, r->va_max_gap,
		    a.max_end, a.min, a.gap);
		c++;
	}
	return c;
}

static int full_check(unsigned op)
{
	if (!T.va.node)
		return 0;
	if (T.va.node->red || rb_check(T.va.node, NULL) < 0) {
		printf("       (op %u)\n", op);
		return -1;
	}
	/* recomputing each subtree from scratch is O(n log n): about 2,000 live records at most here */
	return aug_check(T.va.node, op) ? -1 : 0;
}

/* ---- random arguments ---- */

static uint64_t rnd_pages(void)
{
	uint64_t r = rnd_below(100);
	if (r < 70)
		return 1 + rnd_below(4);
	if (r < 95)
		return 1 + rnd_below(16);
	return 1 + rnd_below(64);
}

static uint64_t rnd_align(void)
{
	uint64_t r = rnd_below(10000);
	if (r < 4000)
		return PAGE;
	if (r < 7500)
		return PAGE << (1 + rnd_below(7));                  /* 32 KiB - 2 MiB */
	if (r < 8500)
		return PAGE * (3 + rnd_below(14));                  /* 48 KiB, 80 KiB, ... (some powers of two) */
	if (r < 9500)
		return PAGE << (8 + rnd_below(9));                  /* 4 MiB - 1 GiB */
	if (r < 9998)
		return 1ull << (36 + rnd_below(28));                /* 64 GiB - 2^63 */
	return 4096 * (1 + rnd_below(3));   /* 4-12 KiB, not a page multiple: both sides walk page by page */
}

static uint64_t rnd_len(void)
{
	uint64_t r = rnd_below(1000);
	if (r < 600)
		return (1 + rnd_below(16)) * PAGE;
	if (r < 850)
		return (1 + rnd_below(256)) * PAGE;
	if (r < 970)
		return (1 + rnd_below(16384)) * PAGE;               /* to 256 MiB */
	if (r < 990)
		return (1 + rnd_below(1ull << 26)) * PAGE;          /* to 2^40 */
	return rnd() | 1;                                       /* any */
}

static uint64_t rnd_hint(void)
{
	uint64_t r = rnd_below(100);
	if (r < 20)
		return 0;
	if (r < 55)
		return ARENA_START + rnd_below(REGION / PAGE) * PAGE;
	if (r < 65)
		return ARENA_START + rnd_below(REGION);
	if (r < 70)
		return 0x10000 + rnd_below(ARENA_START - 0x10000);
	if (r < 75)
		return HOLE_START - (1ull << 30) + rnd_below(HOLE_END - HOLE_START + (2ull << 30));
	if (r < 80)
		return ARENA_END - (1ull << 30) + rnd_below(2ull << 30);
	if (r < 88 && T.n) {                                    /* a record's edge */
		const struct kmr_rec *m = kmr_holding(&T, ARENA_START + rnd_below(REGION));
		if (!m)
			m = kmr_first(&T);
		return rnd_below(2) ? m->va : m->va + m->len;
	}
	if (r < 92 && g_nresv) {                                /* a reservation's edge */
		const struct va_range *v = &g_resv[rnd_below(g_nresv)];
		return rnd_below(2) ? v->lo : v->hi;
	}
	if (r < 97)
		return rnd_below(1ull << 40);
	return rnd();
}

/* a record somewhere: mostly the main region, sometimes below the arena, at the hole, at its end */
static uint64_t rnd_va(uint64_t len)
{
	uint64_t r = rnd_below(100);
	if (r < 90)
		return ARENA_START + rnd_below((REGION - len) / PAGE) * PAGE;
	if (r < 94)
		return 0x10000000 + rnd_below((ARENA_START - 0x10000000 - len) / PAGE) * PAGE;
	if (r < 97)
		return HOLE_START - (256ull << 20) + rnd_below((HOLE_END - HOLE_START + (512ull << 20)) / PAGE) * PAGE;
	return ARENA_END - (512ull << 20) + rnd_below((512ull << 20) / PAGE) * PAGE;
}

struct counts {
	unsigned maps, placed, munmaps, resv_add, resv_del;
	uint64_t requests, found, emul;
};

/* one search through both sides; the answer (0 = none) */
static uint64_t request(unsigned op, uint64_t hint, uint64_t len, uint64_t a, struct counts *c, bool *stop)
{
	uint64_t ot = 0, ol = 0;
	int rt = t_choose(hint, len, a, &ot), rl = l_choose(hint, len, a, &ol);
	c->requests++;
	if (rt != rl || (!rt && ot != ol)) {
		bad(K_DIFF, "op %u: hint %#" PRIx64 " len %#" PRIx64 " align %#" PRIx64 ": tree %d %#" PRIx64 ", list %d %#" PRIx64
		    " (%u records, %u reservations)", op, hint, len, a, rt, rt ? 0 : ot, rl, rl ? 0 : ol, T.n, g_nresv);
		*stop = true;
		return 0;
	}
	c->found += !rt;
	return rt ? 0 : ot;
}

static void random_run(unsigned ops)
{
	static const unsigned targets[4] = { 1000, 100, 2000, 0 };
	tables_reset();
	struct counts c = { 0 };
	unsigned maxn = 0;
	bool stop = false;
	uint64_t e0 = g_emul;
	for (unsigned op = 0; op < ops && !stop; op++) {
		unsigned target = targets[op / ((ops + 3) / 4)];
		bool grow = T.n < target;
		uint64_t r = rnd_below(100);
		if (r < (grow ? 45u : 10u)) {
			uint64_t len = rnd_pages() * PAGE;
			if (rnd_below(100) < 70) {                      /* placed by the search, then mapped there */
				uint64_t a = rnd_below(4) ? PAGE : rnd_align();
				if (a % PAGE || a > (2ull << 20))
					a = PAGE;
				uint64_t at = request(op, rnd_below(4) ? 0 : rnd_hint(), len, a, &c, &stop);
				if (at && at % PAGE == 0 && T.n < T.cap) {
					t_link(at, len);
					c.placed++;
				}
			} else {                                        /* a fixed map: what it covers goes first */
				uint64_t va = rnd_va(len);
				t_munmap(va, va + len);
				if (T.n < T.cap)
					t_link(va, len);
			}
			c.maps++;
		} else if (r < 75) {
			const struct kmr_rec *m = T.n ? kmr_holding(&T, ARENA_START + rnd_below(REGION)) : NULL;
			if (!m && T.n)
				m = kmr_first(&T);
			uint64_t lo, hi;
			if (m && rnd_below(2)) {
				lo = m->va, hi = m->va + m->len;
				if (m->len > 2 * PAGE && rnd_below(2))
					lo += PAGE, hi -= PAGE;                 /* a hole in its middle */
			} else {
				lo = rnd_va(PAGE << 8), hi = lo + (1 + rnd_below(256)) * PAGE;
			}
			t_munmap(lo, hi);
			c.munmaps++;
		} else if (r < 82) {
			if (g_nresv < MAX_RESV && (g_nresv < 44 || !rnd_below(8))) {    /* about 44 (title E's) */
				uint64_t len = (1 + rnd_below(rnd_below(4) ? 64 : 4096)) * PAGE, lo = rnd_va(len);
				g_resv[g_nresv++] = (struct va_range){ lo, lo + len };
				c.resv_add++;
			} else if (g_nresv) {
				unsigned i = (unsigned)rnd_below(g_nresv);
				g_resv[i] = g_resv[--g_nresv];
				c.resv_del++;
			}
		}
		if (!stop)
			(void)request(op, rnd_hint(), rnd_len(), rnd_align(), &c, &stop);
		if (T.n > maxn)
			maxn = T.n;
		if ((op < 2000 || op % 1000 == 999) && !stop && full_check(op) < 0)
			stop = true;
		if (g_bad > 200)
			stop = true;
		if (stop)
			printf("[kd_choose_va] stopped at op %u\n", op);
	}
	printf("[kd_choose_va] random: %u ops (seed xorshift64* %#" PRIx64 "): %" PRIu64 " searches (%" PRIu64 " found, %"
	       PRIu64 " through the exact emulation: alignments not a page multiple or sums past 2^64), %u maps (%u placed by "
	       "the search), %u unmaps, %u reservations added, %u removed; live up to %u records; %s\n", ops,
	       (uint64_t)0x9E3779B97F4A7C15ull, c.requests, c.found, g_emul - e0, c.maps, c.placed, c.munmaps, c.resv_add,
	       c.resv_del, maxn, g_bad_kind[K_DIFF] ? "the answers differ" : "every answer identical");
}

/* ---- 2: cost by visits, the tree side alone ---- */

static void cost_fill(unsigned n, uint64_t span)
{
	while (T.n < n) {
		uint64_t len = (1 + rnd_below(4)) * PAGE, va = ARENA_START + rnd_below(span / PAGE - len / PAGE) * PAGE;
		if (!kmr_meets(&T, va, va + len))
			t_link(va, len);
	}
}

/* the worst search at alignment a over many requests, the records churned between them */
static uint64_t cost_run(unsigned n, uint64_t a)
{
	tables_reset();
	uint64_t span = (uint64_t)n * 40 * PAGE;    /* about 25 % of the addresses mapped */
	cost_fill(n, span);
	for (unsigned i = 0; i < 16; i++) {
		uint64_t len = (1 + rnd_below(64)) * PAGE, lo = ARENA_START + rnd_below(span / PAGE) * PAGE;
		g_resv[g_nresv++] = (struct va_range){ lo, lo + len };
	}
	uint64_t worst = 0;
	unsigned ops = g_ops < RANDOM_OPS ? 20000 : 200000;
	for (unsigned op = 0; op < ops; op++) {
		uint64_t hint = rnd_below(4) ? ARENA_START + rnd_below(span) : 0, len = (1 + rnd_below(16)) * PAGE, out;
		g_visits = 0;
		(void)t_choose(hint, len, a, &out);
		if (g_visits > worst)
			worst = g_visits;
		struct kmr_rec *x = kmr_holding(&T, ARENA_START + rnd_below(span));
		if (x)
			kmr_remove(&T, x);
		cost_fill(n, span);
	}
	return worst;
}

/* The bound at 16 KiB: one descent is a path down with the siblings it tests and at most one
 * subtree entered for the gap holding x (2 walks of COST_C log2 n, test_rbtree's empirical constant
 * per walk); a collision with one of the 16 reservations costs one more descent, and a request
 * rarely meets more than one here (they hold 1-64 pages of a span 40 n pages wide): 2 descents,
 * 4 x. The ratio check (below 2 from 1k to 16k) catches O(n) (16 times). */
static void cost_check(void)
{
	unsigned ns[2] = { 1000, 16000 };
	uint64_t w16[2], w2m[2];
	for (int k = 0; k < 2; k++) {
		w16[k] = cost_run(ns[k], PAGE);
		w2m[k] = cost_run(ns[k], 2ull << 20);
		double bound = 4 * COST_C * log2(ns[k]);
		printf("[kd_choose_va] cost at n = %u: worst visits at 16 KiB alignment %" PRIu64 " (bound %.0f), at 2 MiB %" PRIu64
		       "\n", ns[k], w16[k], bound, w2m[k]);
		if ((double)w16[k] > bound)
			bad(K_COST, "n = %u: worst search visits %" PRIu64 " above %.0f (4 x %.0f log2 n)", ns[k], w16[k], bound,
			    COST_C);
	}
	double r16 = w16[0] ? (double)w16[1] / w16[0] : 1e9, r2m = w2m[0] ? (double)w2m[1] / w2m[0] : 1e9;
	printf("[kd_choose_va] cost ratio 16k / 1k: %.2f at 16 KiB, %.2f at 2 MiB (said, not judged: kd_blocks.h's open "
	       "note on coarse alignments)\n", r16, r2m);
	if (r16 >= 2.0)
		bad(K_COST, "worst search visits grew %.2f times from n = 1,000 to 16,000 (limit 2)", r16);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && atoi(argv[1]) >= 4000)
		g_ops = (unsigned)atoi(argv[1]);
	random_run(g_ops);
	if (!g_bad_kind[K_RB])
		cost_check();
	for (int k = 0; k < K_N; k++)
		if (g_bad_kind[k])
			printf("[kd_choose_va] %u [bad] %s\n", g_bad_kind[k], g_kind_name[k]);
	printf("[kd_choose_va] %s\n", g_bad ? "FAILED" : "all checks passed");
	return g_bad ? 1 : 0;
}
