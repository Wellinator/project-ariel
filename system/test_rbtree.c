// SPDX-License-Identifier: MIT
/*
 * Project Ariel - test of libs/kd_rbtree.h, the intrusive augmented red-black tree for
 * kernel_direct.c's tables (CPU only, make check).
 *
 * The entries are what kernel_direct.c will keep (step S3): occupied ranges [start, end) in a
 * window [WIN_LO, WIN_HI), never overlapping, ordered by start, multiples of 16 KiB. The
 * augmentation is FreeBSD vm_map's: each entry's own gap (the free space between its predecessor's
 * end, or the window's start, and its own start) and max_free, the largest gap in its subtree;
 * plus max_end, the largest end in the subtree (an interval tree's field; here it prunes subtrees
 * that end below the search's start), and cnt, the subtree's entry count (a sum, not a max: a
 * node augmented in the wrong order or skipped shows, where a max-only field can hide it).
 *
 * 1. Random operations (seeded xorshift64*, RANDOM_OPS = 10^6 of them, the live count swept
 *    between 0 and 20,000) against a reference, a sorted array: a first-fit insert (the tree's
 *    search and the linear one must agree), an insert at a random free place, an erase of a
 *    random entry, and on every operation a floor and a lower-bound lookup of a random address.
 *    Every 1,000 operations (every operation for the first 2,000): the in-order sequence forward
 *    (first / next) and backward (last / prev) equals the reference; the red-black invariants
 *    hold (root black, no red node with a red child, the same black height on every path, every
 *    child's parent pointer); each entry's gap, max_free, max_end and cnt equal a from-scratch
 *    recomputation. On those same operations, max_end and cnt (the fields that do not depend on
 *    a neighbour) are also checked right after kd_rb_insert / kd_rb_erase returns, before the
 *    caller's own augment walk from the successor, which would repair a path the tree missed.
 * 2. First fit with alignment by division (any multiple of 16 KiB, as alloc_direct does): the
 *    tree's search descends left first, skips a subtree whose max_free is below the length or
 *    whose max_end is below start + length, and stops at the first candidate past the limit. It
 *    must give the same answer as kernel_direct.c's linear loop (copied in ref_fit). Visits per
 *    query are printed, by alignment kind; at 16 KiB (every gap edge aligned) each query must
 *    stay within COST_C * log2(n + 1) + COST_C visits.
 * 3. Cost, by counting node visits (KD_RB_VISIT, aug calls, the caller's descent and the search's
 *    nodes), not wall time: at n = 1,000 and n = 16,000 under churn, the worst visits of an
 *    insert, an erase and a first fit stay within COST_C * log2(n), and the 16k / 1k ratio of each
 *    worst stays below 2 (see cost_check: an empirical bound).
 * Controls (KD_RB_MUTATION, make check): 1 the augment not re-run after a rotation, 2 erase's
 * successor case not re-augmenting the old successor's parent, 5 no augment walk when the
 * successor is the erased node's right child, 6 a rotation augmenting the upper node first: each
 * must give "[bad] aug"; 3 a recolour skipped in insert's fixup must give "[bad] rb"; 4 the first
 * fit as a full in-order walk and 7 insert augmenting the whole tree must agree everywhere and
 * give "[bad] cost" only.
 * Exit 0 = no [bad] line.
 */
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t g_visits;
#define KD_RB_VISIT(n) ((void)(n), g_visits++)
#include "libs/kd_rbtree.h"

#define PAGE       (16ull << 10)
#define WIN_LO     0x200000000ull
#define MAXE       24576u
#define RANDOM_OPS 1000000u      /* argv[1] may lower it (controls 4 and 7 run 100,000: O(n) each) */
#define COST_C     12.0            /* see cost_check */

struct ent {
	struct kd_rb_node rb;
	uint64_t start, end;        /* [start, end), the key is start */
	uint64_t gap;               /* own: start - (predecessor's end, or the window's start) */
	uint64_t max_free, max_end; /* augmented over the subtree */
	uint64_t cnt;               /* augmented: the subtree's entries */
};

static struct ent g_pool[MAXE];
static unsigned g_free[MAXE], g_nfree;
static struct kd_rb_root g_root;
static uint64_t g_win_hi;
static unsigned g_ops = RANDOM_OPS;
static unsigned g_bad, g_bad_kind[8];
static int g_mid;                   /* check right after the tree's call (mid_check) */

#define E(n) kd_rb_entry(n, struct ent, rb)

static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
	g_rng ^= g_rng >> 12;
	g_rng ^= g_rng << 25;
	g_rng ^= g_rng >> 27;
	return g_rng * 0x2545F4914F6CDD1Dull;
}
static uint64_t rnd_below(uint64_t n) { return rnd() % n; }

static uint64_t align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

static void ent_aug(struct kd_rb_node *n)
{
	g_visits++;
	struct ent *e = E(n);
	uint64_t mf = e->gap, me = e->end, cnt = 1;
	if (n->left) {
		struct ent *l = E(n->left);
		cnt += l->cnt;
		if (l->max_free > mf)
			mf = l->max_free;
		if (l->max_end > me)
			me = l->max_end;
	}
	if (n->right) {
		struct ent *r = E(n->right);
		cnt += r->cnt;
		if (r->max_free > mf)
			mf = r->max_free;
		if (r->max_end > me)
			me = r->max_end;
	}
	e->max_free = mf;
	e->max_end = me;
	e->cnt = cnt;
}

static int cmp_start(const struct kd_rb_node *n, const void *key)
{
	uint64_t a = E(n)->start, k = *(const uint64_t *)key;
	return a < k ? -1 : a > k;
}

static void pool_reset(void)
{
	g_root.node = NULL;
	g_nfree = 0;
	for (unsigned i = MAXE; i-- > 0;)
		g_free[g_nfree++] = i;
}

static void mid_check(const char *what);

/* the caller's insert: descend by start, link, then the successor's gap (its own field) */
static struct ent *tree_insert(uint64_t start, uint64_t len)
{
	struct ent *e = &g_pool[g_free[--g_nfree]];
	e->start = start;
	e->end = start + len;
	struct kd_rb_node **link = &g_root.node, *parent = NULL, *pred = NULL, *succ = NULL;
	while (*link) {
		parent = *link;
		g_visits++;
		if (start < E(parent)->start) {
			succ = parent;
			link = &parent->left;
		} else {
			pred = parent;
			link = &parent->right;
		}
	}
	e->gap = start - (pred ? E(pred)->end : WIN_LO);
	kd_rb_insert(&g_root, &e->rb, parent, link, ent_aug);
	if (g_mid)
		mid_check("insert");
	if (succ) {
		E(succ)->gap = E(succ)->start - e->end;
		kd_rb_aug_path(succ, ent_aug);
	}
	return e;
}

static void tree_erase(struct ent *e)
{
	uint64_t lo = e->start - e->gap;
	struct kd_rb_node *succ = kd_rb_next(&e->rb);
	kd_rb_erase(&g_root, &e->rb, ent_aug);
	if (g_mid)
		mid_check("erase");
	if (succ) {
		E(succ)->gap = E(succ)->start - lo;
		kd_rb_aug_path(succ, ent_aug);
	}
	g_free[g_nfree++] = (unsigned)(e - g_pool);
}

/* ---- first fit: the candidate rule of alloc_direct (cand = align_up(start, a); a block in the
 * way moves it to align_up(block end, a)); none when cand + len > lim ---- */
struct fitq {
	uint64_t start, len, a, lim;
};

#if KD_RB_MUTATION == 4
/* control 4: the same answers by a full in-order walk */
static int tree_fit(const struct fitq *q, uint64_t *out)
{
	uint64_t lo = WIN_LO;
	for (struct kd_rb_node *n = kd_rb_first(&g_root); n; n = kd_rb_next(n)) {
		g_visits++;
		struct ent *e = E(n);
		uint64_t c = align_up(lo > q->start ? lo : q->start, q->a);
		if (c + q->len > q->lim)
			return -1;
		if (c + q->len <= e->start) {
			*out = c;
			return 0;
		}
		lo = e->end;
	}
	uint64_t c = align_up(lo > q->start ? lo : q->start, q->a);
	if (c + q->len > q->lim)
		return -1;
	*out = c;
	return 0;
}
#else
/* 1 found, 0 none in this subtree, -1 stop (the candidate passed the limit) */
static int fit_sub(struct kd_rb_node *n, const struct fitq *q, uint64_t *out)
{
	if (!n)
		return 0;
	g_visits++;
	struct ent *e = E(n);
	if (e->max_free < q->len || e->max_end < q->start + q->len)
		return 0;
	int r = fit_sub(n->left, q, out);
	if (r)
		return r;
	uint64_t lo = e->start - e->gap;
	uint64_t c = align_up(lo > q->start ? lo : q->start, q->a);
	if (c + q->len > q->lim)
		return -1;
	if (c + q->len <= e->start) {
		*out = c;
		return 1;
	}
	return fit_sub(n->right, q, out);
}

static int tree_fit(const struct fitq *q, uint64_t *out)
{
	int r = fit_sub(g_root.node, q, out);
	if (r == 1)
		return 0;
	if (r < 0)
		return -1;
	struct kd_rb_node *l = kd_rb_last(&g_root);  /* the tail gap */
	uint64_t lo = l ? E(l)->end : WIN_LO;
	uint64_t c = align_up(lo > q->start ? lo : q->start, q->a);
	if (c + q->len > q->lim)
		return -1;
	*out = c;
	return 0;
}
#endif

/* ---- the reference: a sorted array of pool indices ---- */
static unsigned g_ref[MAXE], g_nref;

#define RS(i) g_pool[g_ref[i]].start
#define RE(i) g_pool[g_ref[i]].end

/* the first index whose start is >= v */
static unsigned ref_lower(uint64_t v)
{
	unsigned lo = 0, hi = g_nref;
	while (lo < hi) {
		unsigned m = (lo + hi) / 2;
		if (RS(m) < v)
			lo = m + 1;
		else
			hi = m;
	}
	return lo;
}

/* kernel_direct.c's alloc_direct loop, over the sorted array */
static int ref_fit(const struct fitq *q, uint64_t *out)
{
	uint64_t cand = align_up(q->start, q->a);
	unsigned i = 0;
	for (;;) {
		while (i < g_nref && RE(i) <= cand)
			i++;
		if (cand + q->len > q->lim)
			return -1;
		if (i < g_nref && RS(i) < cand + q->len) {
			cand = align_up(RE(i), q->a);
			continue;
		}
		break;
	}
	*out = cand;
	return 0;
}

static void ref_insert(struct ent *e)
{
	unsigned i = ref_lower(e->start);
	memmove(&g_ref[i + 1], &g_ref[i], (g_nref - i) * sizeof g_ref[0]);
	g_ref[i] = (unsigned)(e - g_pool);
	g_nref++;
}

static void ref_erase(unsigned i)
{
	memmove(&g_ref[i], &g_ref[i + 1], (g_nref - i - 1) * sizeof g_ref[0]);
	g_nref--;
}

/* ---- checks ---- */
enum { K_ORDER, K_RB, K_AUG, K_FIT, K_LOOKUP, K_COST };
static const char *const g_kind_name[] = { "order", "rb", "aug", "fit", "lookup", "cost" };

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

/* black height of the subtree, or -1 after a [bad] rb line */
static int rb_check(const struct kd_rb_node *n, const struct kd_rb_node *parent)
{
	if (!n)
		return 1;
	if (n->parent != parent) {
		bad(K_RB, "node at %#" PRIx64 ": parent pointer wrong", E(n)->start);
		return -1;
	}
	if (n->red && ((n->left && n->left->red) || (n->right && n->right->red))) {
		bad(K_RB, "node at %#" PRIx64 ": a red node with a red child", E(n)->start);
		return -1;
	}
	int l = rb_check(n->left, n), r = rb_check(n->right, n);
	if (l < 0 || r < 0)
		return -1;
	if (l != r) {
		bad(K_RB, "node at %#" PRIx64 ": black heights %d left, %d right", E(n)->start, l, r);
		return -1;
	}
	return l + !n->red;
}

/* recomputes max_free / max_end / cnt from scratch (the gaps checked against the reference
 * first); with no_gap, only max_end and cnt (mid_check: the successor's gap is not set yet) */
static void aug_check(const struct kd_rb_node *n, int no_gap, const char *when, uint64_t *mf, uint64_t *me,
		      uint64_t *cnt)
{
	const struct ent *e = E(n);
	uint64_t f = e->gap, x = e->end, c = 1;
	if (n->left) {
		uint64_t a, b, k;
		aug_check(n->left, no_gap, when, &a, &b, &k);
		f = a > f ? a : f;
		x = b > x ? b : x;
		c += k;
	}
	if (n->right) {
		uint64_t a, b, k;
		aug_check(n->right, no_gap, when, &a, &b, &k);
		f = a > f ? a : f;
		x = b > x ? b : x;
		c += k;
	}
	if ((!no_gap && e->max_free != f) || e->max_end != x || e->cnt != c)
		bad(K_AUG, "%snode at %#" PRIx64 ": max_free %#" PRIx64 " (recomputed %#" PRIx64 "%s), max_end %#" PRIx64
		    " (recomputed %#" PRIx64 "), cnt %" PRIu64 " (recomputed %" PRIu64 ")", when, e->start, e->max_free, f,
		    no_gap ? ", not judged" : "", e->max_end, x, e->cnt, c);
	*mf = f;
	*me = x;
	*cnt = c;
}

static void mid_check(const char *what)
{
	if (g_root.node) {
		char when[64];
		uint64_t a, b, c;
		snprintf(when, sizeof when, "right after kd_rb_%s, before the caller's walk: ", what);
		aug_check(g_root.node, 1, when, &a, &b, &c);
	}
}

static int tree_height(const struct kd_rb_node *n)
{
	if (!n)
		return 0;
	int l = tree_height(n->left), r = tree_height(n->right);
	return 1 + (l > r ? l : r);
}

/* 0 = structure sound (order and rb); the aug lines are counted but do not stop the run */
static int full_check(unsigned op)
{
	unsigned i = 0;
	for (struct kd_rb_node *n = kd_rb_first(&g_root); n; n = kd_rb_next(n), i++)
		if (i >= g_nref || E(n) != &g_pool[g_ref[i]]) {
			bad(K_ORDER, "op %u: forward walk differs at index %u", op, i);
			return -1;
		}
	if (i != g_nref) {
		bad(K_ORDER, "op %u: forward walk has %u entries, the reference %u", op, i, g_nref);
		return -1;
	}
	for (struct kd_rb_node *n = kd_rb_last(&g_root); n; n = kd_rb_prev(n))
		if (!i || E(n) != &g_pool[g_ref[--i]]) {
			bad(K_ORDER, "op %u: backward walk differs", op);
			return -1;
		}
	if (i) {
		bad(K_ORDER, "op %u: backward walk short by %u", op, i);
		return -1;
	}
	if (g_root.node) {
		if (g_root.node->red) {
			bad(K_RB, "op %u: the root is red", op);
			return -1;
		}
		if (rb_check(g_root.node, NULL) < 0) {
			printf("       (op %u)\n", op);
			return -1;
		}
	}
	unsigned before = g_bad_kind[K_AUG];
	for (unsigned k = 0; k < g_nref; k++) {
		uint64_t want = RS(k) - (k ? RE(k - 1) : WIN_LO);
		if (g_pool[g_ref[k]].gap != want)
			bad(K_AUG, "op %u: entry at %#" PRIx64 ": gap %#" PRIx64 ", want %#" PRIx64, op, RS(k),
			    g_pool[g_ref[k]].gap, want);
	}
	if (g_root.node) {
		uint64_t a, b, c;
		aug_check(g_root.node, 0, "", &a, &b, &c);
	}
	if (g_bad_kind[K_AUG] != before && g_bad_kind[K_AUG] <= 5)
		printf("       (op %u, n %u)\n", op, g_nref);
	return 0;
}

/* a length in pages: mostly small, sometimes large (up to 256 pages = 4 MiB) */
static uint64_t rnd_len(void)
{
	uint64_t r = rnd_below(100);
	if (r < 70)
		return (1 + rnd_below(8)) * PAGE;
	if (r < 95)
		return (1 + rnd_below(64)) * PAGE;
	return (1 + rnd_below(256)) * PAGE;
}

/* any multiple of 16 KiB from 16 to 256 KiB, sometimes 2 MiB */
static uint64_t rnd_align(void)
{
	return rnd_below(20) ? (1 + rnd_below(16)) * PAGE : (2ull << 20);
}

static int is_pow2(uint64_t a) { return !(a & (a - 1)); }

/* ---- 1 + 2: random operations against the reference ---- */
struct fit_stats {
	uint64_t n, sum, max;
};

static void random_ops(void)
{
	pool_reset();
	g_nref = 0;
	g_win_hi = WIN_LO + (16ull << 30);
	struct fit_stats st[4] = { 0 };     /* 16 KiB, 32-256 KiB power of two, not a power of two, 2 MiB */
	unsigned fits = 0, none = 0, rand_ins = 0, erases = 0, checks = 0, maxn = 0, maxh = 0;
	unsigned target = 20000;
	for (unsigned op = 0; op < g_ops; op++) {
		/* the live count is swept: up to 20,000, down to 500, up to 20,000, down to 0 */
		unsigned phase = op / ((g_ops + 3) / 4);
		target = (unsigned[]){ 20000, 500, 20000, 0 }[phase];
		unsigned grow = g_nref < target ? 70 : 30;
		g_mid = op < 2000 || op % 1000 == 999;
		uint64_t r = rnd_below(100);
		if (g_nref + 1 >= MAXE)
			r = 99;
		if (r < grow * 2 / 3 && g_nref + 1 < MAXE) {
			struct fitq q = { .len = rnd_len(), .a = rnd_align(), .lim = g_win_hi };
			q.start = rnd_below(4) ? WIN_LO : WIN_LO + rnd_below((g_win_hi - WIN_LO) / PAGE) * PAGE;
			if (rnd_below(8) == 0)
				q.lim = q.start + rnd_below(64 << 20);  /* a tight limit */
			if (q.lim > g_win_hi)
				q.lim = g_win_hi;
			uint64_t t = 0, rf = 0;
			unsigned live = g_nref;
			g_visits = 0;
			int rt = tree_fit(&q, &t);
			uint64_t v = g_visits;
			int rr = ref_fit(&q, &rf);
			if (rt != rr || (!rt && t != rf)) {
				bad(K_FIT, "op %u: start %#" PRIx64 " len %#" PRIx64 " align %#" PRIx64 " lim %#" PRIx64
				    ": tree %d %#" PRIx64 ", linear %d %#" PRIx64, op, q.start, q.len, q.a, q.lim, rt,
				    t, rr, rf);
			} else if (!rt) {
				struct ent *e = tree_insert(t, q.len);
				ref_insert(e);
				fits++;
			} else {
				none++;
			}
			struct fit_stats *s = &st[q.a == PAGE ? 0 : q.a == (2ull << 20) ? 3 : is_pow2(q.a) ? 1 : 2];
			double lim16 = COST_C * log2(live + 1.0) + COST_C;
			if (q.a == PAGE && (double)v > lim16)
				bad(K_COST, "op %u: a 16 KiB first fit visited %" PRIu64 " nodes at n %u, above %.0f "
				    "(%.0f log2(n + 1) + %.0f)", op, v, live, lim16, COST_C, COST_C);
			s->n++;
			s->sum += v;
			if (v > s->max)
				s->max = v;
		} else if (r < grow && g_nref + 1 < MAXE) {
			uint64_t len = rnd_len();
			uint64_t s = WIN_LO + rnd_below((g_win_hi - WIN_LO) / PAGE) * PAGE;
			unsigned i = ref_lower(s);
			if (s + len <= g_win_hi && (!i || RE(i - 1) <= s) && (i == g_nref || RS(i) >= s + len)) {
				struct ent *e = tree_insert(s, len);
				ref_insert(e);
				rand_ins++;
			}
		} else if (g_nref) {
			unsigned i = (unsigned)rnd_below(g_nref);
			struct ent *e = &g_pool[g_ref[i]];
			ref_erase(i);
			tree_erase(e);
			erases++;
		}
		/* lookups of a random address */
		uint64_t a = WIN_LO + rnd_below(g_win_hi - WIN_LO);
		unsigned i = ref_lower(a);
		struct kd_rb_node *lb = kd_rb_lower_bound(&g_root, &a, cmp_start);
		struct kd_rb_node *fl = kd_rb_floor(&g_root, &a, cmp_start);
		struct ent *want_lb = i < g_nref ? &g_pool[g_ref[i]] : NULL;
		unsigned j = (i < g_nref && RS(i) == a) ? i + 1 : i;   /* floor: the last start <= a */
		struct ent *want_fl = j ? &g_pool[g_ref[j - 1]] : NULL;
		if ((lb ? E(lb) : NULL) != want_lb || (fl ? E(fl) : NULL) != want_fl)
			bad(K_LOOKUP, "op %u: address %#" PRIx64 ": lower bound or floor differs", op, a);
		if (g_nref > maxn)
			maxn = g_nref;
		if (op < 2000 || op % 1000 == 999) {
			checks++;
			int h = tree_height(g_root.node);
			if ((unsigned)h > maxh)
				maxh = (unsigned)h;
			if (full_check(op) < 0)
				return;
		}
		if (g_bad > 200) {
			printf("[rbtree] stopped after 200 [bad] lines\n");
			return;
		}
	}
	printf("[rbtree] random: %u ops (seed xorshift64* %#" PRIx64 "), %u first-fit inserts, %u none found, "
	       "%u random inserts, %u erases, live up to %u, height up to %u, %u full checks\n", g_ops,
	       (uint64_t)0x9E3779B97F4A7C15ull, fits, none, rand_ins, erases, maxn, maxh, checks);
	static const char *const kind[4] = { "16 KiB (each query bounded)", "32-256 KiB power-of-two",
					     "48-240 KiB non power-of-two", "2 MiB" };
	for (int k = 0; k < 4; k++)
		printf("[rbtree] first fit, %s alignment: %" PRIu64 " queries agreed with the linear loop; "
		       "visits per query mean %.1f, max %" PRIu64 "\n", kind[k], st[k].n,
		       st[k].n ? (double)st[k].sum / st[k].n : 0.0, st[k].max);
}

/* ---- 3: cost by visits, at a fixed live count under churn ---- */
struct cost {
	uint64_t ins, era, fit;     /* the worst visits */
	double fit_mean;
};

static unsigned g_live[MAXE], g_nlive;

/* an insert at a random free place, or 0 when the place drawn is taken */
static int cost_insert(uint64_t *visits)
{
	uint64_t len = (1 + rnd_below(16)) * PAGE;
	uint64_t s = WIN_LO + rnd_below((g_win_hi - WIN_LO) / PAGE) * PAGE;
	if (s + len > g_win_hi)
		return 0;
	struct kd_rb_node *f = kd_rb_floor(&g_root, &s, cmp_start);   /* not counted: the caller's check */
	if (f && E(f)->end > s)
		return 0;
	struct kd_rb_node *nx = f ? kd_rb_next(f) : kd_rb_first(&g_root);
	if (nx && E(nx)->start < s + len)
		return 0;
	g_visits = 0;
	struct ent *e = tree_insert(s, len);
	*visits = g_visits;
	g_live[g_nlive++] = (unsigned)(e - g_pool);
	return 1;
}

static struct cost cost_run(unsigned n)
{
	struct cost c = { 0 };
	pool_reset();
	g_nlive = 0;
	g_mid = 0;
	g_win_hi = WIN_LO + (uint64_t)n * 32 * PAGE;    /* about 27% occupied (8.5 pages of 32 a slot) */
	uint64_t v, fsum = 0, fn = 0;
	while (g_nlive < n)
		cost_insert(&v);
	/* 200,000 operations; 20,000 when argv[1] lowered the random run (controls 4 and 7, O(n) each) */
	unsigned ops = g_ops < RANDOM_OPS ? 20000 : 200000;
	for (unsigned op = 0; op < ops; op++) {
		if (op & 1) {
			/* churn: erase a random entry found by address (the caller's descent counted), insert one */
			unsigned k = (unsigned)rnd_below(g_nlive);
			struct ent *e = &g_pool[g_live[k]];
			g_live[k] = g_live[--g_nlive];
			uint64_t key = e->start;
			g_visits = 0;
			struct kd_rb_node *f = kd_rb_floor(&g_root, &key, cmp_start);
			tree_erase(E(f));
			if (g_visits > c.era)
				c.era = g_visits;
			while (!cost_insert(&v))
				;
			if (v > c.ins)
				c.ins = v;
		} else {
			uint64_t a = (uint64_t[]){ 1, 2, 4 }[rnd_below(3)] * PAGE;
			struct fitq q = { .len = (1 + rnd_below(16)) * PAGE, .a = a, .lim = g_win_hi };
			q.start = rnd_below(2) ? WIN_LO : WIN_LO + rnd_below((g_win_hi - WIN_LO) / PAGE) * PAGE;
			uint64_t out;
			g_visits = 0;
			(void)tree_fit(&q, &out);
			fsum += g_visits;
			fn++;
			if (g_visits > c.fit)
				c.fit = g_visits;
		}
	}
	c.fit_mean = (double)fsum / fn;
	printf("[rbtree] cost at n = %u (height %d): worst visits insert %" PRIu64 ", erase %" PRIu64
	       ", first fit %" PRIu64 " (mean %.1f); bound %.0f\n", n, tree_height(g_root.node), c.ins, c.era,
	       c.fit, c.fit_mean, COST_C * log2(n));
	return c;
}

/* COST_C * log2(n) is an empirical bound, set well above what random trees reach (their height
 * stays near 1.2 log2 n). The proven worst case is higher: an erase is at most six walks no longer
 * than the height h (the caller's lookup, the successor for the gap, erase's successor search, its
 * augment path, its fixup climb, the successor's augment path) plus at most three rotations (two
 * aug calls each), and a red-black tree has h <= 2 log2(n + 1): about 12 log2(n + 1) + 12 visits;
 * an insert has fewer. A first fit with an alignment that divides every free gap's edge (16 KiB
 * here) visits one path down and one up per subtree it enters; a coarser one can enter subtrees
 * whose gaps are long enough but misaligned (not bounded by log n; at worst each node once, about
 * n + h, never more than the linear loop; the cost run uses 16 to 64 KiB, the random run prints
 * the rest). An O(n) walk is far above the bound at 16k and grows 16 times; the ratio check (below
 * 2) would not see O(log^2 n) (1.96 from 1k to 16k), only the bound might. */
static void cost_check(void)
{
	unsigned ns[2] = { 1000, 16000 };
	struct cost c[2];
	for (int k = 0; k < 2; k++) {
		c[k] = cost_run(ns[k]);
		double bound = COST_C * log2(ns[k]);
		const char *what[3] = { "insert", "erase", "first fit" };
		uint64_t w[3] = { c[k].ins, c[k].era, c[k].fit };
		for (int j = 0; j < 3; j++)
			if ((double)w[j] > bound)
				bad(K_COST, "n = %u: worst %s visits %" PRIu64 " above %.0f (%.0f log2 n)", ns[k], what[j], w[j],
				    bound, COST_C);
	}
	const char *what[3] = { "insert", "erase", "first fit" };
	uint64_t a[3] = { c[0].ins, c[0].era, c[0].fit }, b[3] = { c[1].ins, c[1].era, c[1].fit };
	for (int j = 0; j < 3; j++) {
		double ratio = a[j] ? (double)b[j] / a[j] : 1e9;
		printf("[rbtree] cost ratio 16k / 1k, %s: %.2f\n", what[j], ratio);
		if (ratio >= 2.0)
			bad(K_COST, "worst %s visits grew %.2f times from n = 1,000 to 16,000 (limit 2)", what[j], ratio);
	}
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && atoi(argv[1]) >= 4000)
		g_ops = (unsigned)atoi(argv[1]);
	random_ops();
	if (!g_bad_kind[K_ORDER] && !g_bad_kind[K_RB])
		cost_check();
	for (int k = 0; k <= K_COST; k++)
		if (g_bad_kind[k])
			printf("[rbtree] %u [bad] %s\n", g_bad_kind[k], g_kind_name[k]);
	printf("[rbtree] %s\n", g_bad ? "FAILED" : "all checks passed");
	return g_bad ? 1 : 0;
}
