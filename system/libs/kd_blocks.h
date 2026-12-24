// SPDX-License-Identifier: MIT
/*
 * Project Ariel - kernel_direct.c's table of direct-memory allocations (g_blocks) on the ordered
 * tree of kd_rbtree.h (header only; S3 of the direct-memory churn work,
 * sdk/PROPOSAL-direct-memory-pool.md, note of 2026-12-03).
 *
 * Why: titles D and E allocate and release direct memory 5,000-10,000 times a second with about
 * 10,000 live entries; the sorted array this replaces cost a scan and a memmove of the table per
 * call (an allocation about 95-110 us, all under the memory lock the GPU submission worker takes).
 * Here every walk is O(log n + k), k the blocks the call touches (the first fit at 16 KiB alignment
 * O(log n); a coarser alignment below).
 *
 * The shape is FreeBSD vm_map's (the PS5 kernel's base): the blocks ordered by offset, each with
 * the free gap before it (from its predecessor's end, or from offset 0) and the largest gap in its
 * subtree (max_free); plus max_end, the largest end in the subtree (prunes subtrees wholly below a
 * search's start). Red-black, not splayed: kd_rbtree.h says why.
 *
 * Semantics kept from the sorted array (system/libs/kd_linear.h holds that code verbatim, test
 * only; system/test_kd_blocks checks both agree on 10^6 random operations):
 *  - kdb_fit: the lowest multiple of a (any multiple of 16 KiB: alignment by division, not by mask)
 *    at or above start whose [c, c + len) lies in free space with c + len <= lim, as alloc_direct's
 *    loop found it. The first fit is exact: the subtrees are entered left first and skipped only
 *    when no gap in them can hold the request (max_free < len, or max_end < start + len).
 *    FreeBSD's over-search (max_free >= len + a - 16 KiB) is not used: it can skip an earlier
 *    aligned fit and so change the offset returned. Cost: at 16 KiB every gap edge is aligned, so
 *    a subtree entered holds a fit: one path down, O(log n). A coarser alignment can enter subtrees
 *    whose gaps are long enough but hold no aligned start: at worst each node once (n + h), never
 *    more than the array's loop.
 *  - Overflow (fixed here; the array's loop had it): a len above lim and a start whose alignment
 *    wraps past 2^64 are refused at entry (-1, the caller's EAGAIN: no candidate exists below the
 *    limit); inside the search an alignment that wraps (a huge a) is a candidate past the limit,
 *    and the limit test is c <= lim - len (never c + len).
 *  - Blocks are never merged; a cut (kdb_cut) splits one in two with the same type.
 *  - kdb_query, kdb_covered, kdb_cuts, kdb_remove, kdb_overlaps and kdb_available answer what the
 *    array's scans did (each says which).
 *
 * The nodes come from the caller's fixed pool of cap entries: handed out in order (the pool's pages
 * stay zero pages until used), then from a free list of released ones. The caller checks
 * t->n < cap (its "table full" error) before kdb_insert and before kdb_cut.
 *
 * KDB_VISIT(n), if the includer defines it (with KD_RB_VISIT) before the include, counts each node
 * this file's walks step through and each augment call; test_kd_blocks.c counts the cost with it.
 *
 * KDB_MUTATION (test_kd_blocks.c's controls and one of test_kmem's, never in a real build): 1 the
 * search ignores start, 2 alignment by mask, 3 the successor's gap not updated on a remove, 4 the
 * first fit as an in-order walk (right answers, O(n)), 5 the overflow guards removed.
 */
#ifndef ARIEL_KD_BLOCKS_H
#define ARIEL_KD_BLOCKS_H

#include <stdbool.h>
#include <stdint.h>

#include "kd_rbtree.h"

#ifndef KDB_VISIT
#define KDB_VISIT(n) ((void)0)
#endif

struct kdb_block {              /* one allocated run: [off, off + len) of direct memory */
	struct kd_rb_node rb;       /* keyed by off; rb.parent links the free list while released */
	uint64_t off, len;
	int type;
	uint64_t gap;               /* own: off - (the predecessor's end, or 0) */
	uint64_t max_free, max_end; /* augmented over the subtree */
};

struct kdb_table {
	struct kd_rb_root root;
	struct kdb_block *pool;     /* cap entries */
	unsigned cap, n, hw;        /* n live; pool[hw..] never used yet */
	struct kdb_block *free;     /* released entries */
};

#define KDB(nd) kd_rb_entry(nd, struct kdb_block, rb)

static inline void kdb_aug(struct kd_rb_node *nd)
{
	KDB_VISIT(nd);
	struct kdb_block *b = KDB(nd);
	uint64_t mf = b->gap, me = b->off + b->len;
	if (nd->left) {
		const struct kdb_block *l = KDB(nd->left);
		mf = l->max_free > mf ? l->max_free : mf;
		me = l->max_end > me ? l->max_end : me;
	}
	if (nd->right) {
		const struct kdb_block *r = KDB(nd->right);
		mf = r->max_free > mf ? r->max_free : mf;
		me = r->max_end > me ? r->max_end : me;
	}
	b->max_free = mf;
	b->max_end = me;
}

static inline struct kdb_block *kdb_first(const struct kdb_table *t)
{
	struct kd_rb_node *nd = kd_rb_first(&t->root);
	return nd ? KDB(nd) : NULL;
}

static inline struct kdb_block *kdb_last(const struct kdb_table *t)
{
	struct kd_rb_node *nd = kd_rb_last(&t->root);
	return nd ? KDB(nd) : NULL;
}

static inline struct kdb_block *kdb_next(const struct kdb_block *b)
{
	struct kd_rb_node *nd = kd_rb_next(&b->rb);
	return nd ? KDB(nd) : NULL;
}

/* the block with the largest offset <= at, or NULL */
static inline struct kdb_block *kdb_floor(const struct kdb_table *t, uint64_t at)
{
	struct kd_rb_node *nd = t->root.node, *best = NULL;
	while (nd) {
		KDB_VISIT(nd);
		if (KDB(nd)->off <= at) {
			best = nd;
			nd = nd->right;
		} else {
			nd = nd->left;
		}
	}
	return best ? KDB(best) : NULL;
}

/* the first block whose offset is >= at, or NULL */
static inline struct kdb_block *kdb_lower(const struct kdb_table *t, uint64_t at)
{
	struct kd_rb_node *nd = t->root.node, *best = NULL;
	while (nd) {
		KDB_VISIT(nd);
		if (KDB(nd)->off >= at) {
			best = nd;
			nd = nd->left;
		} else {
			nd = nd->right;
		}
	}
	return best ? KDB(best) : NULL;
}

/* the block holding the offset at (off <= at < off + len), or NULL */
static inline struct kdb_block *kdb_holding(const struct kdb_table *t, uint64_t at)
{
	struct kdb_block *f = kdb_floor(t, at);
	return f && at - f->off < f->len ? f : NULL;
}

/* links a new block [off, off + len) (free space; the caller checked t->n < t->cap) */
static inline struct kdb_block *kdb_insert(struct kdb_table *t, uint64_t off, uint64_t len, int type)
{
	struct kdb_block *b;
	if (t->free) {
		b = t->free;
		t->free = b->rb.parent ? KDB(b->rb.parent) : NULL;
	} else {
		b = &t->pool[t->hw++];
	}
	b->off = off, b->len = len, b->type = type;
	struct kd_rb_node **link = &t->root.node, *parent = NULL, *pred = NULL, *succ = NULL;
	while (*link) {
		parent = *link;
		KDB_VISIT(parent);
		if (off < KDB(parent)->off) {
			succ = parent;
			link = &parent->left;
		} else {
			pred = parent;
			link = &parent->right;
		}
	}
	b->gap = off - (pred ? KDB(pred)->off + KDB(pred)->len : 0);
	kd_rb_insert(&t->root, &b->rb, parent, link, kdb_aug);
	if (succ) {                 /* the successor's gap is its own field: it now starts at this end */
		KDB(succ)->gap = KDB(succ)->off - (off + len);
		kd_rb_aug_path(succ, kdb_aug);
	}
	t->n++;
	return b;
}

/* unlinks b and returns it to the pool */
static inline void kdb_erase(struct kdb_table *t, struct kdb_block *b)
{
	uint64_t lo = b->off - b->gap;
	struct kd_rb_node *succ = kd_rb_next(&b->rb);
	kd_rb_erase(&t->root, &b->rb, kdb_aug);
#if KDB_MUTATION != 3                   /* control 3: the successor's gap left as it was */
	if (succ) {
		KDB(succ)->gap = KDB(succ)->off - lo;
		kd_rb_aug_path(succ, kdb_aug);
	}
#else
	(void)lo, (void)succ;
#endif
	b->rb.parent = t->free ? &t->free->rb : NULL;
	t->free = b;
	t->n--;
}

/* ---- the first fit (alloc_direct) ---- */

struct kdb_fitq {
	uint64_t start, len, a, lim;
};

/* the candidate in a gap starting at lo: c = the lowest multiple of a at or above max(lo, start);
 * false when it is past the limit (c + len > lim, or the alignment wraps past 2^64) */
static inline bool kdb_cand(uint64_t lo, const struct kdb_fitq *q, uint64_t *c)
{
#if KDB_MUTATION == 1                   /* control 1: the search's start ignored */
	uint64_t v = lo;
#else
	uint64_t v = lo > q->start ? lo : q->start;
#endif
#if KDB_MUTATION == 2                   /* control 2: alignment by mask (right for powers of two only) */
	*c = (v + q->a - 1) & ~(q->a - 1);
#else
#if KDB_MUTATION != 5                   /* control 5: no overflow guard */
	if (v + (q->a - 1) < v)
		return false;
#endif
	*c = (v + q->a - 1) / q->a * q->a;
#endif
#if KDB_MUTATION == 5
	return *c + q->len <= q->lim;
#else
	return *c <= q->lim - q->len;   /* len <= lim: checked at entry */
#endif
}

#if KDB_MUTATION == 4
/* control 4: the same answers by an in-order walk of every block */
static inline int kdb_fit_walk(const struct kdb_table *t, const struct kdb_fitq *q, uint64_t *out)
{
	for (struct kdb_block *b = kdb_first(t); b; b = kdb_next(b)) {
		KDB_VISIT(&b->rb);
		uint64_t c;
		if (!kdb_cand(b->off - b->gap, q, &c))
			return -1;
		if (c + q->len <= b->off) {
			*out = c;
			return 1;
		}
	}
	return 0;
}
#else
/* 1 found, 0 none in this subtree, -1 stop (a candidate passed the limit: every later one does) */
static inline int kdb_fit_sub(const struct kd_rb_node *nd, const struct kdb_fitq *q, uint64_t *out)
{
	if (!nd)
		return 0;
	KDB_VISIT(nd);
	const struct kdb_block *b = KDB(nd);
#if KDB_MUTATION == 1
	if (b->max_free < q->len || b->max_end < q->len)
#else
	if (b->max_free < q->len || b->max_end < q->start + q->len)
#endif
		return 0;
	int r = kdb_fit_sub(nd->left, q, out);
	if (r)
		return r;
	uint64_t c;
	if (!kdb_cand(b->off - b->gap, q, &c))
		return -1;
	if (c + q->len <= b->off) {
		*out = c;
		return 1;
	}
	return kdb_fit_sub(nd->right, q, out);
}
#endif

/* The first fit in [0, lim): 0 with *out, or -1 when there is none (EAGAIN). a: any multiple of
 * 16 KiB, not 0 (the caller's default applied). */
static inline int kdb_fit(const struct kdb_table *t, uint64_t start, uint64_t lim, uint64_t len, uint64_t a,
			  uint64_t *out)
{
	struct kdb_fitq q = { start, len, a, lim };
#if KDB_MUTATION != 5
	/* the overflow guard: no candidate can fit (c + len would pass 2^64, or the start's alignment
	 * does) */
	if (len > lim || start + (a - 1) < start)
		return -1;
#endif
#if KDB_MUTATION == 4
	int r = kdb_fit_walk(t, &q, out);
#else
	int r = kdb_fit_sub(t->root.node, &q, out);
#endif
	if (r)
		return r > 0 ? 0 : -1;
	const struct kdb_block *l = kdb_last(t);    /* the tail: from the last block's end */
	uint64_t c;
	if (!kdb_cand(l ? l->off + l->len : 0, &q, &c))
		return -1;
	*out = c;
	return 0;
}

/* ---- the other walks ---- */

/* sceKernelDirectMemoryQuery: the block holding x, or with find_next the first above x when none
 * holds it (the array's scan: the first block in order that holds x, or with the flag starts
 * above it) */
static inline struct kdb_block *kdb_query(const struct kdb_table *t, uint64_t x, bool find_next)
{
	struct kdb_block *f = kdb_floor(t, x);
	if (f && x - f->off < f->len)
		return f;
	if (!find_next)
		return NULL;
	return f ? kdb_next(f) : kdb_first(t);
}

/* how far the blocks cover [lo, hi) with no gap from lo: the first offset not covered, or an
 * offset >= hi (the array's loop: at advanced over each block holding it, in order) */
static inline uint64_t kdb_covered(const struct kdb_table *t, uint64_t lo, uint64_t hi)
{
	uint64_t at = lo;
	for (const struct kdb_block *b = kdb_holding(t, at); b && at < hi;) {
		at = b->off + b->len;
		b = kdb_next(b);
		if (b && b->off != at)
			break;
	}
	return at;
}

/* the cuts a release of [lo, hi) makes: a block holding lo past its start, one holding hi past
 * its start (the same block may count twice) */
static inline unsigned kdb_cuts(const struct kdb_table *t, uint64_t lo, uint64_t hi)
{
	const struct kdb_block *a = kdb_holding(t, lo), *b = kdb_holding(t, hi);
	return (a && a->off < lo) + (b && b->off < hi);
}

/* the block holding the offset 'at' past its start becomes two, the same type (the caller checked
 * t->n < t->cap) */
static inline void kdb_cut(struct kdb_table *t, uint64_t at)
{
	struct kdb_block *b = kdb_holding(t, at);
	if (!b || b->off == at)
		return;
	uint64_t end = b->off + b->len;
	b->len = at - b->off;
	kd_rb_aug_path(&b->rb, kdb_aug);        /* its end is an input of max_end */
	kdb_insert(t, at, end - at, b->type);
}

/* removes every block lying wholly inside [lo, hi); their count */
static inline unsigned kdb_remove(struct kdb_table *t, uint64_t lo, uint64_t hi)
{
	unsigned n = 0;
	for (struct kdb_block *b = kdb_lower(t, lo), *nx; b && b->off < hi; b = nx) {
		nx = kdb_next(b);
		if (b->off + b->len <= hi) {
			kdb_erase(t, b);
			n++;
		}
	}
	return n;
}

/* whether any block meets [lo, hi) (hi > lo): the one starting last below hi is the one ending
 * last there */
static inline bool kdb_overlaps(const struct kdb_table *t, uint64_t lo, uint64_t hi)
{
	const struct kdb_block *f = kdb_floor(t, hi - 1);
	return f && f->off + f->len > lo;
}

/* ---- sceKernelAvailableDirectMemorySize: the largest free run in [start, lim), aligned ----
 *
 * The array's loop, restated per gap: the gap before block b runs from its predecessor's end g
 * (or 0); the loop's cursor there is cb = max(cur0, g) (cur0: start rounded down to the page, or
 * 0); the loop has stopped once cb >= lim; else low = max(cb, start), high = min(b's offset, lim),
 * al = low aligned up, and the run [al, high) replaces the best only when strictly longer (the
 * first of equal ones wins); the tail gap runs to lim. Walked in order, skipping a subtree whose
 * max_free cannot beat the best (a run is never longer than its gap) or whose max_end is at or
 * below the search's floor (every gap in it ends there). Cost: O(log n) per gap that beats the
 * best so far; at worst each gap of the window once. */
struct kdb_avq {
	int64_t start, lim;
	uint64_t a, cur0, floor;
	uint64_t best, best_size;
};

static inline int kdb_av_gap(struct kdb_avq *q, uint64_t g, uint64_t run_end)
{
	uint64_t cb = g > q->cur0 ? g : q->cur0;
	if (cb >= (uint64_t)q->lim)
		return -1;
	int64_t low = (int64_t)cb > q->start ? (int64_t)cb : q->start;
	int64_t high = (int64_t)run_end < q->lim ? (int64_t)run_end : q->lim;
	int64_t al = (int64_t)((((uint64_t)low + q->a - 1) / q->a) * q->a);
	if (low < high && al < high && (uint64_t)(high - al) > q->best_size)
		q->best = (uint64_t)al, q->best_size = (uint64_t)(high - al);
	return 0;
}

static inline int kdb_av_sub(const struct kd_rb_node *nd, struct kdb_avq *q)
{
	if (!nd)
		return 0;
	KDB_VISIT(nd);
	const struct kdb_block *b = KDB(nd);
	if (b->max_free <= q->best_size || b->max_end <= q->floor)
		return 0;
	int r = kdb_av_sub(nd->left, q);
	if (r)
		return r;
	if (kdb_av_gap(q, b->off - b->gap, b->off))
		return -1;
	return kdb_av_sub(nd->right, q);
}

/* the best run, *best_size 0 when there is none; a a power of two >= 16 KiB, page its 16 KiB */
static inline void kdb_available(const struct kdb_table *t, int64_t start, int64_t lim, uint64_t a, uint64_t page,
				 uint64_t *best, uint64_t *best_size)
{
	struct kdb_avq q = { start, lim, a, start > 0 ? (uint64_t)start & ~(page - 1) : 0, 0, 0, 0 };
	q.floor = start > 0 && (uint64_t)start > q.cur0 ? (uint64_t)start : q.cur0;
	*best = *best_size = 0;
	if (lim <= 0)
		return;
	if (!kdb_av_sub(t->root.node, &q)) {
		const struct kdb_block *l = kdb_last(t);
		kdb_av_gap(&q, l ? l->off + l->len : 0, (uint64_t)lim);
	}
	*best = q.best, *best_size = q.best_size;
}

#endif
