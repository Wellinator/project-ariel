// SPDX-License-Identifier: MIT
/*
 * Project Ariel - differential test of libs/kd_blocks.h, kernel_direct.c's table of direct-memory
 * allocations on the ordered tree (S3 of the direct-memory churn work), against libs/kd_linear.h,
 * the sorted array it replaced (the old code verbatim, test only). CPU only, make check.
 *
 * Why a test of its own and not test_kmem: kernel_direct.c's calls clear every reused page
 * (pool_zero_reused), print a [call] line each and run against test_kmem's fake GPU; 10^6 of them
 * would cost minutes and gigabytes of the fake's file. The block side is all in kd_blocks.h, which
 * kernel_direct.c calls; each call's wrapper here (t_alloc, t_release, t_query, t_available) is
 * kernel_direct.c's own sequence around it: the same argument checks (EINVAL), the same order of
 * errors (EINVAL, EAGAIN, the full table's ENOMEM; release: EINVAL, ENOENT, the full table's stop),
 * with the pool's size fixed (the pool's ENOMEM and the clear's ENOMEM are test_kmem's, cases 10b
 * and 10g). test_kmem case 14 runs the same block side through the real calls.
 *
 * 1. Random operations (seeded xorshift64*, 10^6; argv[1] may lower it), each through both sides:
 *    allocate (a random start, often unaligned or past the size; end INT64_MAX or a window;
 *    alignment 0, 16 KiB, powers of two to 1 GiB, multiples that are not powers of two such as
 *    48 KiB; len 1-256 pages, some invalid or larger than the size), release (a whole block, a part
 *    of one, a run over several blocks and their gaps, any range; plain or checked; some invalid),
 *    sceKernelDirectMemoryQuery (inside a block, at its edges, free offsets, past the size,
 *    negative; flags 0, 1, 2, 3) and sceKernelAvailableDirectMemorySize (any start, end and
 *    alignment, some not powers of two); on every fourth operation the block holding a random
 *    offset (map_direct's type), the coverage of a random range (map_direct, the checked release)
 *    and whether a range meets a block (the overlay loop). Every result, every output and every
 *    error code must be identical. The live count is swept: up to 10,000, down to 500, up to
 *    10,000, down to 0 (titles D and E hold about 10,000). Every 1,000 operations (every one for
 *    the first 2,000): the full in-order dump of both (offset, length, type), the red-black
 *    invariants, every gap, max_free and max_end recomputed from scratch, and the count. Then 20,000
 *    operations on a table of 64 entries (the full table's ENOMEM and the release's stop).
 * 2. The first fit's visits per query (KDB_VISIT, KD_RB_VISIT: the tree's walks, the search's
 *    nodes, augment calls) by alignment: 16 KiB (each query bounded, 12 log2(n + 1) + 12), powers of
 *    two from 32 KiB, non-powers of two, 2 MiB and coarser. Coarse alignment keeps the exact first
 *    fit (no FreeBSD over-search), so its visits are reported, not bounded.
 * 3. Cost by visits, the tree alone, at n = 1,000 and 16,000 live blocks under churn: the worst
 *    allocate (16 KiB alignment: the first fit and the insert), release (a whole block or a part of
 *    one: the cut count, up to two cuts, the removal) and query (with and without FIND_NEXT) within
 *    their bounds, and each worst grows less than 2 times from 1k to 16k.
 * 4. The overflow guard: len 0xFFFFFFFFFFFFC000 (cand + len wrapped), an alignment of
 *    0xFFFFFFFFFFFFC000 (align_up wrapped to 0), a start whose alignment wraps: EAGAIN; the guard
 *    refuses nothing that fits (len equal to the room, the huge alignment at offset 0).
 * Controls (KDB_MUTATION, make check): 1 the search ignores start, 2 alignment by mask: "[bad] diff";
 * 3 the successor's gap not updated on remove: "[bad] aug"; 4 the first fit as an in-order walk:
 * "[bad] cost" only; 5 the overflow guard removed: "[bad] overflow".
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

static uint64_t g_visits;
#define KD_RB_VISIT(n) ((void)(n), g_visits++)
#define KDB_VISIT(n) ((void)(n), g_visits++)
#include "libs/kd_blocks.h"
#include "libs/kd_linear.h"

#define PAGE       (16ull << 10)
#define SIZE       (4ull << 30)       /* the direct size: 262,144 pages */
#define CAP        24576u
#ifndef RANDOM_OPS
#define RANDOM_OPS 1000000u
#endif
#define COST_C     12.0

/* the codes kernel_direct.c returns (0x80020000 | errno), and the release's stop */
#define E_INVAL    22
#define E_NOMEM    12
#define E_AGAIN    35
#define E_NOENT    2
#define E_ACCES    13
#define E_STOP     (-7)

static struct kdb_block g_tpool[CAP];
static struct kdb_table T;
static struct kdl_block g_larr[CAP];
static struct kdl_table L;
static unsigned g_ops = RANDOM_OPS;

static void tables_reset(unsigned cap)
{
	memset(&T, 0, sizeof T);
	T.pool = g_tpool, T.cap = cap;
	memset(&L, 0, sizeof L);
	L.b = g_larr, L.cap = cap;
}

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
	g_rng ^= g_rng >> 12;
	g_rng ^= g_rng << 25;
	g_rng ^= g_rng >> 27;
	return g_rng * 0x2545F4914F6CDD1Dull;
}
static uint64_t rnd_below(uint64_t n) { return n ? rnd() % n : 0; }

/* ---- checks ---- */
enum { K_ORDER, K_RB, K_AUG, K_DIFF, K_COST, K_OVERFLOW, K_N };
static const char *const g_kind_name[K_N] = { "order", "rb", "aug", "diff", "cost", "overflow" };
static unsigned g_bad, g_bad_kind[K_N], g_checks;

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

/* ---- the two sides of each call: kernel_direct.c's sequence around the block side ---- */

/* alloc_direct, after the pool (its size SIZE) */
static int t_alloc(bool tree, int64_t start, int64_t end, size_t len, size_t alignment, int type, int64_t *out)
{
	if (start < 0 || end <= start || !len || len % PAGE || !out || (alignment && alignment % PAGE))
		return E_INVAL;
	uint64_t a = alignment ? alignment : PAGE;
	uint64_t lim = (uint64_t)end < SIZE ? (uint64_t)end : SIZE;
	uint64_t cand;
	if (tree) {
		if (kdb_fit(&T, (uint64_t)start, lim, len, a, &cand))
			return E_AGAIN;
		if (T.n == T.cap)
			return E_NOMEM;
		kdb_insert(&T, cand, len, type);
	} else {
		unsigned i;
		if (kdl_fit(&L, start, lim, len, a, &cand, &i))
			return E_AGAIN;
		if (L.n == L.cap)
			return E_NOMEM;
		kdl_insert_at(&L, i, cand, len, type);
	}
	*out = (int64_t)cand;
	return 0;
}

/* release_direct's block side; *blocks and *cuts as its log line counts them */
static int t_release(bool tree, int64_t start, size_t len, bool checked, unsigned *blocks, unsigned *cuts)
{
	*blocks = *cuts = 0;
	if (start < 0 || (uint64_t)start % PAGE || len % PAGE || (!len && !checked) || (uint64_t)start + len > SIZE)
		return E_INVAL;
	if (!len)
		return 0;
	uint64_t lo = (uint64_t)start, hi = lo + len;
	if (tree) {
		if (checked && kdb_covered(&T, lo, hi) < hi)
			return E_NOENT;
		*cuts = kdb_cuts(&T, lo, hi);
		if (T.n + *cuts > T.cap)
			return E_STOP;
		kdb_cut(&T, lo);
		kdb_cut(&T, hi);
		*blocks = kdb_remove(&T, lo, hi);
	} else {
		if (checked && kdl_covered(&L, lo, hi) < hi)
			return E_NOENT;
		*cuts = kdl_cuts(&L, lo, hi);
		if (L.n + *cuts > L.cap)
			return E_STOP;
		kdl_block_cut(&L, lo);
		kdl_block_cut(&L, hi);
		*blocks = kdl_remove(&L, lo, hi);
	}
	return 0;
}

struct qinfo {
	int64_t start, end;
	int type;
};

static int t_query(bool tree, int64_t offset, int flags, struct qinfo *q)
{
	if (offset < 0)
		return E_INVAL;
	if (tree) {
		const struct kdb_block *b = kdb_query(&T, (uint64_t)offset, flags & 1);
		if (!b)
			return E_ACCES;
		*q = (struct qinfo){ (int64_t)b->off, (int64_t)(b->off + b->len), b->type };
	} else {
		const struct kdl_block *b = kdl_query(&L, offset, flags);
		if (!b)
			return E_ACCES;
		*q = (struct qinfo){ (int64_t)b->off, (int64_t)(b->off + b->len), b->type };
	}
	return 0;
}

static int t_available(bool tree, int64_t start, int64_t end, size_t alignment, int64_t *s_out, size_t *n_out)
{
	if (alignment & (alignment - 1))
		return E_INVAL;
	uint64_t a = alignment > PAGE ? alignment : PAGE;
	int64_t size = (int64_t)SIZE;
	int64_t lim = end < size ? end : size;
	uint64_t best, best_size;
	if (tree)
		kdb_available(&T, start, lim, a, PAGE, &best, &best_size);
	else
		kdl_available(&L, start, lim, a, PAGE, &best, &best_size);
	if (!best_size)
		return E_NOMEM;
	*s_out = (int64_t)best;
	*n_out = (size_t)best_size;
	return 0;
}

/* ---- the full check: order, red-black, augments ---- */

static int rb_check(const struct kd_rb_node *n, const struct kd_rb_node *parent)
{
	if (!n)
		return 1;
	if (n->parent != parent) {
		bad(K_RB, "block at %#" PRIx64 ": parent pointer wrong", KDB(n)->off);
		return -1;
	}
	if (n->red && ((n->left && n->left->red) || (n->right && n->right->red))) {
		bad(K_RB, "block at %#" PRIx64 ": a red node with a red child", KDB(n)->off);
		return -1;
	}
	int l = rb_check(n->left, n), r = rb_check(n->right, n);
	if (l < 0 || r < 0)
		return -1;
	if (l != r) {
		bad(K_RB, "block at %#" PRIx64 ": black heights %d left, %d right", KDB(n)->off, l, r);
		return -1;
	}
	return l + !n->red;
}

static void aug_check(const struct kd_rb_node *n, unsigned op, uint64_t *mf, uint64_t *me)
{
	const struct kdb_block *b = KDB(n);
	uint64_t f = b->gap, x = b->off + b->len;
	if (n->left) {
		uint64_t p, q;
		aug_check(n->left, op, &p, &q);
		f = p > f ? p : f;
		x = q > x ? q : x;
	}
	if (n->right) {
		uint64_t p, q;
		aug_check(n->right, op, &p, &q);
		f = p > f ? p : f;
		x = q > x ? q : x;
	}
	if (b->max_free != f || b->max_end != x)
		bad(K_AUG, "op %u: block at %#" PRIx64 ": max_free %#" PRIx64 " (recomputed %#" PRIx64 "), max_end %#" PRIx64
		    " (recomputed %#" PRIx64 ")", op, b->off, b->max_free, f, b->max_end, x);
	*mf = f;
	*me = x;
}

static int tree_height(const struct kd_rb_node *n)
{
	if (!n)
		return 0;
	int l = tree_height(n->left), r = tree_height(n->right);
	return 1 + (l > r ? l : r);
}

/* 0 = the same blocks in the same order (the augments' lines are counted, the run goes on) */
static int full_check(unsigned op)
{
	g_checks++;
	unsigned i = 0;
	uint64_t prev_end = 0;
	for (const struct kdb_block *b = kdb_first(&T); b; b = kdb_next(b), i++) {
		if (i >= L.n || b->off != L.b[i].off || b->len != L.b[i].len || b->type != L.b[i].type) {
			bad(K_ORDER, "op %u: the in-order dump differs at index %u (tree [%#" PRIx64 ", +%#" PRIx64 ") type %d)",
			    op, i, b->off, b->len, b->type);
			return -1;
		}
		if (b->gap != b->off - prev_end)
			bad(K_AUG, "op %u: block at %#" PRIx64 ": gap %#" PRIx64 ", want %#" PRIx64, op, b->off, b->gap,
			    b->off - prev_end);
		prev_end = b->off + b->len;
	}
	if (i != L.n || T.n != L.n) {
		bad(K_ORDER, "op %u: the tree has %u blocks (count %u), the array %u", op, i, T.n, L.n);
		return -1;
	}
	if (T.root.node) {
		if (T.root.node->red) {
			bad(K_RB, "op %u: the root is red", op);
			return -1;
		}
		if (rb_check(T.root.node, NULL) < 0) {
			printf("       (op %u)\n", op);
			return -1;
		}
		uint64_t a, b;
		aug_check(T.root.node, op, &a, &b);
	}
	return 0;
}

/* ---- random arguments ---- */

static uint64_t rnd_len(void)
{
	uint64_t r = rnd_below(100);
	if (r < 70)
		return (1 + rnd_below(8)) * PAGE;
	if (r < 95)
		return (1 + rnd_below(64)) * PAGE;
	return (1 + rnd_below(256)) * PAGE;
}

/* the kinds the visits are reported by */
enum { A_16K, A_POW2, A_NONPOW2, A_COARSE, A_N };
static const char *const g_akind[A_N] = { "16 KiB (0 or 16 KiB; each query bounded)",
					    "32 KiB-1 MiB power of two", "non power of two (48 KiB, 80 KiB, ...)",
					    "2 MiB and coarser (to 1 GiB)" };

static size_t rnd_align(void)
{
	uint64_t r = rnd_below(100);
	if (r < 30)
		return 0;
	if (r < 50)
		return PAGE;
	if (r < 65)
		return PAGE << (1 + rnd_below(6));                  /* 32 KiB to 1 MiB */
	if (r < 75)
		return 2ull << 20;
	if (r < 80)
		return 3 * PAGE;                                    /* 48 KiB */
	if (r < 93) {
		uint64_t k;
		do
			k = 3 + rnd_below(62);
		while (!(k & (k - 1)));
		return k * PAGE;                                    /* a multiple not a power of two */
	}
	if (r < 98)
		return (4ull << 20) << rnd_below(9);                /* 4 MiB to 1 GiB */
	return rnd_below(2) ? 0x2000 : PAGE + 0x1000;           /* not a multiple of 16 KiB: EINVAL */
}

static int align_kind(size_t al)
{
	uint64_t a = al ? al : PAGE;
	if (a == PAGE)
		return A_16K;
	if (a >= (2ull << 20))
		return A_COARSE;
	return (a & (a - 1)) ? A_NONPOW2 : A_POW2;
}

/* a random live block (the array's index), or -1 */
static int rnd_block(void) { return L.n ? (int)rnd_below(L.n) : -1; }

struct stats {
	uint64_t n, sum, max, max_live;
};

static unsigned g_diff_stop;

static void op_alloc(unsigned op, struct stats *st)
{
	uint64_t r = rnd_below(100);
	int64_t start;
	if (r < 50)
		start = 0;
	else if (r < 75)
		start = (int64_t)(rnd_below(SIZE / PAGE) * PAGE);
	else if (r < 90)
		start = (int64_t)rnd_below(SIZE);                   /* unaligned */
	else if (r < 95)
		start = (int64_t)(SIZE + rnd_below(SIZE));          /* past the size */
	else
		start = -(int64_t)(1 + rnd_below(PAGE));            /* EINVAL */
	r = rnd_below(100);
	int64_t end;
	if (r < 70)
		end = INT64_MAX;
	else if (r < 95)
		end = start + (int64_t)rnd_below(256ull << 20) + 1;
	else
		end = start - (int64_t)rnd_below(PAGE);             /* end <= start: EINVAL */
	size_t len = rnd_len();
	r = rnd_below(100);
	if (r == 0)
		len = 0;
	else if (r == 1)
		len += 0x1000;
	else if (r == 2)
		len = SIZE + PAGE * rnd_below(4);                   /* above the size: EAGAIN */
	size_t al = rnd_align();
	int type = (int)rnd_below(16);
	/* the first fit's visits, measured alone on the table as the call finds it (a query that
	 * passes the argument checks; the insert not counted) */
	if (start >= 0 && end > start && len && !(len % PAGE) && !(al % PAGE)) {
		unsigned live = T.n;
		struct stats *s = &st[align_kind(al)];
		uint64_t a = al ? al : PAGE, lim = (uint64_t)end < SIZE ? (uint64_t)end : SIZE, c;
		g_visits = 0;
		(void)kdb_fit(&T, (uint64_t)start, lim, len, a, &c);
		uint64_t v = g_visits;
		s->n++;
		s->sum += v;
		if (v > s->max)
			s->max = v, s->max_live = live;
		double bound = COST_C * log2(live + 1.0) + COST_C;
		if (a == PAGE && (double)v > bound)
			bad(K_COST, "op %u: a 16 KiB first fit visited %" PRIu64 " nodes at n %u, above %.0f", op, v, live, bound);
	}
	int64_t ot = -1, ol = -1;
	int rt = t_alloc(true, start, end, len, al, type, &ot);
	int rl = t_alloc(false, start, end, len, al, type, &ol);
	if (rt != rl || ot != ol) {
		bad(K_DIFF, "op %u: allocate start %#" PRIx64 " end %#" PRIx64 " len %#zx align %#zx: tree %d at %#" PRIx64
		    ", linear %d at %#" PRIx64, op, (uint64_t)start, (uint64_t)end, len, al, rt, (uint64_t)ot, rl,
		    (uint64_t)ol);
		g_diff_stop = 1;
	}
}

static void op_release(unsigned op)
{
	uint64_t r = rnd_below(100);
	int64_t start = 0;
	size_t len = 0;
	int i = rnd_block();
	if (r < 40 && i >= 0) {                                 /* a whole block */
		start = (int64_t)L.b[i].off, len = L.b[i].len;
	} else if (r < 60 && i >= 0) {                          /* a part of one */
		uint64_t pages = L.b[i].len / PAGE, p0 = rnd_below(pages), p1 = p0 + 1 + rnd_below(pages - p0);
		start = (int64_t)(L.b[i].off + p0 * PAGE), len = (p1 - p0) * PAGE;
	} else if (r < 80 && i >= 0) {                          /* a run over several blocks and their gaps */
		unsigned j = (unsigned)i + (unsigned)rnd_below(8);
		if (j >= L.n)
			j = L.n - 1;
		uint64_t lo = L.b[i].off + rnd_below(L.b[i].len / PAGE) * PAGE;
		uint64_t hi = L.b[j].off + L.b[j].len - rnd_below(L.b[j].len / PAGE) * PAGE;
		if (hi <= lo)
			hi = lo + PAGE;
		start = (int64_t)lo, len = hi - lo;
	} else if (r < 92) {                                    /* any range */
		start = (int64_t)(rnd_below(SIZE / PAGE) * PAGE), len = (1 + rnd_below(1024)) * PAGE;
	} else if (r < 96) {                                    /* invalid */
		start = (int64_t)(rnd_below(SIZE / PAGE) * PAGE);
		uint64_t k = rnd_below(4);
		if (k == 0)
			start += 0x1000;
		else if (k == 1)
			len = 0x1000;
		else if (k == 2)
			start = (int64_t)(SIZE - PAGE), len = 2 * PAGE;
		else
			start = -(int64_t)PAGE, len = PAGE;
	}                                                       /* else: len 0 */
	if (start + (int64_t)len > (int64_t)SIZE && r < 92)
		len = SIZE - (uint64_t)start;
	bool checked = rnd_below(2);
	unsigned bt, ct, bl, cl;
	int rt = t_release(true, start, len, checked, &bt, &ct);
	int rl = t_release(false, start, len, checked, &bl, &cl);
	if (rt != rl || bt != bl || ct != cl) {
		bad(K_DIFF, "op %u: release%s [%#" PRIx64 ", +%#zx): tree %d (%u blocks, %u cuts), linear %d (%u, %u)", op,
		    checked ? " (checked)" : "", (uint64_t)start, len, rt, bt, ct, rl, bl, cl);
		g_diff_stop = 1;
	}
}

static void op_query(unsigned op)
{
	uint64_t r = rnd_below(100);
	int64_t x;
	int i = rnd_block();
	if (r < 40 && i >= 0)
		x = (int64_t)(L.b[i].off + rnd_below(L.b[i].len));
	else if (r < 50 && i >= 0)
		x = (int64_t)(rnd_below(2) ? L.b[i].off : L.b[i].off + L.b[i].len);
	else if (r < 80)
		x = (int64_t)rnd_below(SIZE);
	else if (r < 90)
		x = (int64_t)(SIZE + rnd_below(SIZE));
	else if (r < 95)
		x = -(int64_t)(1 + rnd_below(PAGE));
	else
		x = 0;
	int flags = (int)rnd_below(4);
	struct qinfo qt = { -1, -1, -1 }, ql = { -1, -1, -1 };
	int rt = t_query(true, x, flags, &qt), rl = t_query(false, x, flags, &ql);
	if (rt != rl || qt.start != ql.start || qt.end != ql.end || qt.type != ql.type) {
		bad(K_DIFF, "op %u: query %#" PRIx64 " flags %d: tree %d [%#" PRIx64 ", %#" PRIx64 ") %d, linear %d [%#" PRIx64
		    ", %#" PRIx64 ") %d", op, (uint64_t)x, flags, rt, (uint64_t)qt.start, (uint64_t)qt.end, qt.type, rl,
		    (uint64_t)ql.start, (uint64_t)ql.end, ql.type);
		g_diff_stop = 1;
	}
}

static void op_available(unsigned op)
{
	uint64_t r = rnd_below(100);
	int64_t start = r < 30 ? 0 : r < 70 ? (int64_t)rnd_below(SIZE) : r < 85 ? (int64_t)(rnd_below(SIZE / PAGE) * PAGE) :
			r < 92 ? -(int64_t)rnd_below(SIZE) : (int64_t)(SIZE + rnd_below(PAGE));
	r = rnd_below(100);
	int64_t end = r < 50 ? INT64_MAX : r < 90 ? start + (int64_t)rnd_below(512ull << 20) : -(int64_t)rnd_below(PAGE);
	r = rnd_below(100);
	size_t al = r < 30 ? 0 : r < 45 ? PAGE : r < 75 ? (size_t)(PAGE << rnd_below(8)) : r < 85 ? (size_t)1 << rnd_below(14) :
		    r < 95 ? (size_t)(2ull << 20) << rnd_below(4) : (size_t)(3 * PAGE * (1 + rnd_below(4)));
	int64_t st = -1, sl = -1;
	size_t nt = 0, nl = 0;
	int rt = t_available(true, start, end, al, &st, &nt), rl = t_available(false, start, end, al, &sl, &nl);
	if (rt != rl || st != sl || nt != nl) {
		bad(K_DIFF, "op %u: available start %#" PRIx64 " end %#" PRIx64 " align %#zx: tree %d %#" PRIx64 " +%#zx, linear %d "
		    "%#" PRIx64 " +%#zx", op, (uint64_t)start, (uint64_t)end, al, rt, (uint64_t)st, nt, rl, (uint64_t)sl, nl);
		g_diff_stop = 1;
	}
}

/* map_direct's type per record, its coverage scan and the checked release's; the overlay loop */
static void op_lookups(unsigned op)
{
	int i = rnd_block();
	uint64_t x = i >= 0 && rnd_below(2) ? L.b[i].off + rnd_below(L.b[i].len) : rnd_below(SIZE);
	const struct kdb_block *h = kdb_holding(&T, x);
	int tt = h ? h->type : -1, tl = kdl_type_at(&L, x);
	uint64_t lo = i >= 0 && rnd_below(2) ? L.b[i].off : rnd_below(SIZE / PAGE) * PAGE;
	uint64_t hi = lo + (1 + rnd_below(256)) * PAGE;
	uint64_t ct = kdb_covered(&T, lo, hi), cl = kdl_covered(&L, lo, hi);
	bool ot = kdb_overlaps(&T, lo, hi), ol = kdl_overlaps(&L, lo, hi);
	if (tt != tl || ct != cl || ot != ol) {
		bad(K_DIFF, "op %u: lookups: type at %#" PRIx64 " tree %d linear %d; covered [%#" PRIx64 ", %#" PRIx64 ") tree %#"
		    PRIx64 " linear %#" PRIx64 "; overlaps tree %d linear %d", op, x, tt, tl, lo, hi, ct, cl, ot, ol);
		g_diff_stop = 1;
	}
}

/* one random run; cap the tables' capacity, targets the live-count sweep */
static void random_run(const char *name, unsigned ops, unsigned cap, const unsigned targets[4], struct stats *st)
{
	tables_reset(cap);
	unsigned n[5] = { 0 }, maxn = 0, maxh = 0, checks0 = g_checks;
	for (unsigned op = 0; op < ops; op++) {
		unsigned target = targets[op / ((ops + 3) / 4)];
		bool grow = L.n < target;
		uint64_t r = rnd_below(100);
		int kind;
		if (r < (grow ? 50u : 20u))
			kind = 0;
		else if (r < 70)
			kind = 1;
		else if (r < 85)
			kind = 2;
		else
			kind = 3;
		if (kind == 0)
			op_alloc(op, st);
		else if (kind == 1)
			op_release(op);
		else if (kind == 2)
			op_query(op);
		else
			op_available(op);
		n[kind]++;
		if (!(op & 3)) {
			op_lookups(op);
			n[4]++;
		}
		if (L.n > maxn)
			maxn = L.n;
		if (g_diff_stop) {
			printf("[kd_blocks] %s: stopped at op %u (the two sides differ from here)\n", name, op);
			return;
		}
		if (op < 2000 || op % 1000 == 999) {
			int h = tree_height(T.root.node);
			if ((unsigned)h > maxh)
				maxh = (unsigned)h;
			if (full_check(op) < 0)
				return;
		}
		if (g_bad > 200) {
			printf("[kd_blocks] stopped after 200 [bad] lines\n");
			return;
		}
	}
	printf("[kd_blocks] %s: %u ops (seed xorshift64* %#" PRIx64 "), %u allocate, %u release, %u query, %u available, "
	       "%u lookups; live up to %u, height up to %u; %u full checks; every result identical\n", name, ops,
	       (uint64_t)0x9E3779B97F4A7C15ull, n[0], n[1], n[2], n[3], n[4], maxn, maxh, g_checks - checks0);
}

/* the codes and outcomes each side gave, counted over the main run */
static void random_ops(void)
{
	struct stats st[A_N] = { 0 };
	random_run("random", g_ops, CAP, (const unsigned[]){ 10000, 500, 10000, 0 }, st);
	for (int k = 0; k < A_N; k++)
		printf("[kd_blocks] first fit, %s alignment: %" PRIu64 " queries; visits per query mean %.1f, max %" PRIu64
		       " (at n %" PRIu64 ")\n", g_akind[k], st[k].n, st[k].n ? (double)st[k].sum / st[k].n : 0.0, st[k].max,
		       st[k].max_live);
	if (g_diff_stop || g_bad_kind[K_ORDER] || g_bad_kind[K_RB])
		return;
	/* a table of 64: the full table's ENOMEM and the release's stop, both sides */
	struct stats small[A_N] = { 0 };
	unsigned ops = g_ops < RANDOM_OPS ? 4000 : 20000;
	random_run("table of 64", ops, 64, (const unsigned[]){ 64, 64, 64, 64 }, small);
}

/* ---- 3: cost by visits, the tree alone ---- */
struct cost {
	uint64_t alloc, rel, query;
};

static struct cost cost_run(unsigned n, uint64_t win)
{
	struct cost c = { 0 };
	tables_reset(CAP);
	/* fill to n with 16 KiB first fits from random starts (len 1-16 pages) */
	while (T.n < n) {
		uint64_t s = rnd_below(win / PAGE) * PAGE, out, len = (1 + rnd_below(16)) * PAGE;
		if (!kdb_fit(&T, s, win, len, PAGE, &out))
			kdb_insert(&T, out, len, 0);
	}
	unsigned ops = g_ops < RANDOM_OPS ? 20000 : 200000;
	for (unsigned op = 0; op < ops; op++) {
		/* allocate: the first fit and the insert (16 KiB alignment, a random start or 0) */
		uint64_t s = rnd_below(2) ? 0 : rnd_below(win / PAGE) * PAGE, out, len = (1 + rnd_below(16)) * PAGE;
		g_visits = 0;
		if (!kdb_fit(&T, s, win, len, PAGE, &out))
			kdb_insert(&T, out, len, 0);
		if (g_visits > c.alloc)
			c.alloc = g_visits;
		/* release one block back to n: the whole of it, or a part (cuts), by its offset */
		while (T.n > n) {
			uint64_t x = rnd_below(win);
			const struct kdb_block *b = kdb_floor(&T, x);       /* not counted: picks the block */
			if (!b)
				continue;
			uint64_t lo = b->off, hi = b->off + b->len;
			if (rnd_below(2) && b->len > PAGE) {
				uint64_t pages = b->len / PAGE, p0 = rnd_below(pages), p1 = p0 + 1 + rnd_below(pages - p0);
				lo = b->off + p0 * PAGE, hi = b->off + p1 * PAGE;
			}
			/* release_direct's block side (t_release's, without its argument checks: the window here
			 * may pass SIZE) */
			g_visits = 0;
			(void)kdb_covered(&T, lo, hi);                      /* a checked release's coverage */
			(void)kdb_cuts(&T, lo, hi);
			kdb_cut(&T, lo);
			kdb_cut(&T, hi);
			(void)kdb_remove(&T, lo, hi);
			if (g_visits > c.rel)
				c.rel = g_visits;
		}
		/* query: a random offset, with or without FIND_NEXT */
		g_visits = 0;
		(void)kdb_query(&T, rnd_below(win), rnd_below(2));
		if (g_visits > c.query)
			c.query = g_visits;
	}
	printf("[kd_blocks] cost at n = %u (height %d): worst visits allocate %" PRIu64 ", release %" PRIu64 ", query %" PRIu64
	       "\n", n, tree_height(T.root.node), c.alloc, c.rel, c.query);
	return c;
}

/* The bounds: COST_C log2 n per tree operation the call makes, COST_C = 12 as test_rbtree's (an
 * empirical bound for one walk-heavy operation: random trees stay near height 1.2 log2 n; the
 * proven worst of an insert or erase is about 12 log2(n + 1) + 12). Allocate: the first fit (one
 * path down at 16 KiB: within one operation's bound) and an insert: 2 x. Release: the coverage and
 * the cut count (three lookups, one operation's worth), up to two cuts (a lookup, a path and an
 * insert each: one operation each), the removal (a lower bound and an erase, here of one block):
 * 4 x. Query: a floor and a next: 1 x. The
 * ratio check (below 2 from 1k to 16k) catches O(n) (16 times), not O(log^2 n). */
static void cost_check(void)
{
	unsigned ns[2] = { 1000, 16000 };
	static const char *const what[3] = { "allocate", "release", "query" };
	static const double mult[3] = { 2, 4, 1 };
	struct cost c[2];
	for (int k = 0; k < 2; k++) {
		c[k] = cost_run(ns[k], (uint64_t)ns[k] * 32 * PAGE);    /* about 27% occupied */
		uint64_t w[3] = { c[k].alloc, c[k].rel, c[k].query };
		for (int j = 0; j < 3; j++) {
			double bound = mult[j] * COST_C * log2(ns[k]);
			if ((double)w[j] > bound)
				bad(K_COST, "n = %u: worst %s visits %" PRIu64 " above %.0f (%.0f x %.0f log2 n)", ns[k], what[j],
				    w[j], bound, mult[j], COST_C);
		}
	}
	uint64_t a[3] = { c[0].alloc, c[0].rel, c[0].query }, b[3] = { c[1].alloc, c[1].rel, c[1].query };
	for (int j = 0; j < 3; j++) {
		double ratio = a[j] ? (double)b[j] / a[j] : 1e9;
		printf("[kd_blocks] cost ratio 16k / 1k, %s: %.2f\n", what[j], ratio);
		if (ratio >= 2.0)
			bad(K_COST, "worst %s visits grew %.2f times from n = 1,000 to 16,000 (limit 2)", what[j], ratio);
	}
}

/* ---- 4: the overflow guard ---- */
static void overflow_expect(const char *what, int got, int want, int64_t out, int64_t want_out)
{
	g_checks++;
	if (got != want || (want == 0 && out != want_out))
		bad(K_OVERFLOW, "%s: got %d at %#" PRIx64 ", want %d at %#" PRIx64, what, got, (uint64_t)out, want,
		    (uint64_t)want_out);
}

/* the call made before its result and *out are read (an argument list has no order) */
#define OX(what, call, want, want_out) do { int r_ = (call); overflow_expect(what, r_, want, o, want_out); } while (0)

static void overflow_checks(void)
{
	tables_reset(CAP);
	int64_t o = -1;
	const uint64_t huge = 0xFFFFFFFFFFFFC000ull;
	OX("16 KiB at 0", t_alloc(true, 0, INT64_MAX, PAGE, 0, 1, &o), 0, 0);
	OX("a block at 48 KiB", t_alloc(true, 3 * PAGE, INT64_MAX, PAGE, 0, 1, &o), 0, 3 * PAGE);
	o = -1;
	OX("len 0xFFFFFFFFFFFFC000 from 16 KiB (cand + len wrapped to 0): EAGAIN",
	   t_alloc(true, (int64_t)PAGE, INT64_MAX, huge, 0, 2, &o), E_AGAIN, -1);
	OX("len 0xFFFFFFFFFFFFC000 from 0, empty below: EAGAIN",
	   t_alloc(true, 0, INT64_MAX, huge, 0, 2, &o), E_AGAIN, -1);
	OX("alignment 0xFFFFFFFFFFFFC000, offset 0 taken (align_up wrapped to 0): EAGAIN",
	   t_alloc(true, 0, INT64_MAX, PAGE, huge, 2, &o), E_AGAIN, -1);
	OX("a start whose alignment wraps: EAGAIN",
	   t_alloc(true, (int64_t)PAGE, INT64_MAX, PAGE, huge, 2, &o), E_AGAIN, -1);
	OX("a start near 2^63 whose alignment wraps: EAGAIN",
	   t_alloc(true, INT64_MAX - (int64_t)PAGE, INT64_MAX, PAGE, huge, 2, &o), E_AGAIN, -1);
	OX("len one page above the size: EAGAIN", t_alloc(true, 0, INT64_MAX, SIZE + PAGE, 0, 2, &o), E_AGAIN, -1);
	OX("nothing was added", (int)T.n, 2, 0);
	/* the guard refuses nothing that fits */
	OX("len equal to the room in [16 KiB, 48 KiB)", t_alloc(true, (int64_t)PAGE, 3 * PAGE, 2 * PAGE, 0, 3, &o),
	   0, PAGE);
	unsigned b, c;
	o = 0;
	OX("release the block at 0", t_release(true, 0, PAGE, false, &b, &c), 0, 0);
	OX("alignment 0xFFFFFFFFFFFFC000 with offset 0 free: at 0",
	   t_alloc(true, 0, INT64_MAX, PAGE, huge, 4, &o), 0, 0);
	tables_reset(CAP);
	OX("len equal to the whole size from 0", t_alloc(true, 0, INT64_MAX, SIZE, 0, 5, &o), 0, 0);
	printf("[kd_blocks] overflow guard: %u [bad] (len 0xFFFFFFFFFFFFC000, alignment 0xFFFFFFFFFFFFC000, a wrapping "
	       "start: EAGAIN; nothing that fits refused)\n", g_bad_kind[K_OVERFLOW]);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && atoi(argv[1]) >= 4000)
		g_ops = (unsigned)atoi(argv[1]);
	printf("[kd_blocks] a tree node %zu bytes (kernel_direct.c's pool of 65,536: %zu KiB), an array entry %zu\n",
	       sizeof(struct kdb_block), sizeof(struct kdb_block) * 65536 >> 10, sizeof(struct kdl_block));
	overflow_checks();
	random_ops();
	if (!g_bad_kind[K_ORDER] && !g_bad_kind[K_RB] && !g_diff_stop)
		cost_check();
	for (int k = 0; k < K_N; k++)
		if (g_bad_kind[k])
			printf("[kd_blocks] %u [bad] %s\n", g_bad_kind[k], g_kind_name[k]);
	printf("[kd_blocks] %s\n", g_bad ? "FAILED" : "all checks passed");
	return g_bad ? 1 : 0;
}
