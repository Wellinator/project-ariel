// SPDX-License-Identifier: MIT
/*
 * Project Ariel - kernel_direct.c's mapping records (g_maps and its address index before) on the
 * ordered trees of kd_rbtree.h (header only; S4 of the direct-memory churn work,
 * sdk/PROPOSAL-direct-memory-pool.md, note of 2026-12-03).
 *
 * Why: titles D and E map and unmap direct memory 5,000-10,000 times a second with about 10,000
 * live records (title F maps flexible memory through the same records); the array this replaces
 * was scanned, and memmoved, by every map, unmap, release and query (a map 76-85 us, all under the
 * memory lock the GPU submission worker takes, and the worker's own address checks rebuilt a
 * qsorted index after each change). Here every lookup is O(log n + k), k the records the call
 * touches.
 *
 * One pool of records (cap entries, fixed: handed out in order, then from a free list), each in:
 *  - the VA tree, keyed by (va, the record's address as a tiebreak), augmented with va_max_end,
 *    the largest end in the subtree: an interval tree, so the record holding an address and the
 *    records meeting a range are found in O(log n + k). Records never overlap after S4a (every
 *    path that adds one either places it in free space or unmaps what it covers first:
 *    map_direct, map_flexible_aligned, choose_va; ariel_gpu_image maps a module's image at the
 *    loader's own address, outside the arena), so the record holding an address is unique; the
 *    max-end augment is kept anyway (it costs one field and an augment call, and keeps the range
 *    queries right if two ever did overlap: they visit what meets the range, nothing is missed);
 *    and (S5) with va_min and va_max_gap, the first record's start and the longest free gap
 *    between the subtree's records, so choose_va's first fit is a descent (the search at the end
 *    of this file);
 *  - the direct-view tree (direct records only), keyed by (direct_off, va, address), augmented
 *    with dv_max_end, the largest direct end in the subtree: an interval tree over the offsets,
 *    because views of one offset may alias (a page mapped at several addresses, test_kmem case 7).
 *    It answers the release's "which views show these offsets" and the display move's;
 *  - the serial ring: an intrusive circular list of the records of one map call (one serial; a
 *    cut that removes something between them gives the part above a serial and a ring of its own),
 *    so sceKernelVirtualQuery's extent and the cut's renumbering are O(pieces of that call).
 *
 * The array's order (what the removals ran in, and so the order of the quarantine's moves and
 * lines, kernel_direct.c quarantine_put) is kept as the key (birth, va): a record's birth is its
 * append to the array (kmr_link), and a cut's upper part, which the array inserted right after
 * the lower one, inherits the lower part's birth (pieces of one appended record stay contiguous in
 * the array, in address order). kmr_sort_birth orders a collected set that way; test_kd_maps
 * checks it against the array's order on every check.
 *
 * Semantics kept from the array (system/libs/kd_maps_linear.h holds that code verbatim, test only;
 * system/test_kd_maps checks both agree on 10^6 random operations): the record holding an address
 * (map_at and its index), whether a range meets a record (maps_overlap, arena_free), the lowest
 * record above an address (VirtualQuery's FIND_NEXT), the extent of a serial, a cut (two records,
 * the upper part's serial renumbered with the records of the call above the cut), a removal.
 *
 * The caller's own fields go in KMR_EXTRA, defined before the include (kernel_direct.c: the BO,
 * its offset, libdrm's VA handle, the PS5 protection and type, the cut and image flags); a cut
 * copies them to the upper part and the caller adjusts what depends on the address (bo_off).
 *
 * Not thread safe: the caller locks (kernel_direct.c's g_mem). The caller checks t->n < t->cap
 * (its "table full" errors) before kmr_new and kmr_cut.
 *
 * KMR_VISIT(n), if the includer defines it (with KD_RB_VISIT) before the include, counts each node
 * this file's walks step through and each augment call; test_kd_maps.c counts the cost with it.
 *
 * KMR_MUTATION (test_kd_maps.c's controls and two of test_kmem's, never in a real build):
 * 1 the VA tree's max end not re-augmented at a cut (the lower part's walk and the upper part's
 * insert run without the augment), 2 the direct-view
 * tree not given a cut's upper part, 3 the serial ring not split at a cut, 4 the address lookup
 * without its end check (an address in no record answers the record above it), 5 the address lookup as an in-order walk (right answers, O(n)).
 * test_kd_choose_va.c's (S5, the address search below): 6 the VA tree's gap fields not updated at a
 * cut, 7 a candidate's collision with the other ranges (reservations, the low 64 KiB, the hole)
 * ignored, 8 the search as an in-order walk of every record (right answers, O(n)).
 * test_kd_maps.c's again (the running block count): 9 a new record's blocks counted without its
 * neighbours' (a shared block twice), 10 a removed record's blocks kept.
 */
#ifndef ARIEL_KD_MAPS_H
#define ARIEL_KD_MAPS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "kd_rbtree.h"

#ifndef KMR_VISIT
#define KMR_VISIT(n) ((void)0)
#endif
#ifndef KMR_EXTRA
#define KMR_EXTRA
#endif
#ifndef KMR_FIT_EMUL                    /* test_kd_choose_va counts the inputs kmr_fit_emul takes */
#define KMR_FIT_EMUL() ((void)0)
#endif

struct kmr_rec {                /* one mapping record: [va, va + len) */
	struct kd_rb_node va_rb;    /* the VA tree; va_rb.parent links the free list while released */
	struct kd_rb_node dv_rb;    /* the direct-view tree, while in_dv */
	struct kmr_rec *ring_next, *ring_prev;  /* the serial ring (itself alone: a ring of one) */
	uint64_t va, len;
	uint64_t direct_off;        /* the direct-memory offset at va (direct records) */
	uint64_t birth;             /* the array's order: (birth, va) */
	uint64_t va_max_end;        /* augmented: the largest va + len in the VA subtree */
	uint64_t va_min;            /* augmented: the lowest va in the VA subtree (its first record's) */
	uint64_t va_max_gap;        /* augmented: the longest free gap between the subtree's own records (S5) */
	uint64_t dv_max_end;        /* augmented: the largest direct_off + len in the view subtree */
	unsigned serial;            /* the map call (sceKernelVirtualQuery's extent) */
	bool direct;
	bool in_dv;                 /* linked in the direct-view tree */
	KMR_EXTRA
};

struct kmr_table {
	struct kd_rb_root va, dv;
	struct kmr_rec *pool;       /* cap entries */
	unsigned cap, n, hw;        /* n linked; pool[hw..] never used yet */
	struct kmr_rec *free;
	uint64_t births;
	uint64_t blocks;            /* the KMR_BLOCK blocks the linked records touch, each once (kmr_blocks_own) */
};

/* the block of the table's running count: 2 MiB (sceKernelGetPageTableStats, kernel_direct.c) */
#define KMR_BLOCK (2ull << 20)

#define KMR_VA(nd) kd_rb_entry(nd, struct kmr_rec, va_rb)
#define KMR_DV(nd) kd_rb_entry(nd, struct kmr_rec, dv_rb)

/* The VA tree's augment: the max end, and S5's gap fields. A gap is the free space before a record
 * from the largest end of the records before it (0 when they reach it); va_max_gap is the longest
 * such gap inside the subtree, measured from the subtree's own records only: the gap before its
 * first record depends on records outside it and is the search's (kmr_fit_sub, from va_min). So the
 * fields depend on the subtree alone (the augmentation contract of kd_rbtree.h): no neighbour's own
 * field to keep (kd_blocks.h's gap), an insert, erase or cut is right with the walks the tree and
 * kmr_cut already make. Records never overlap, so a gap measured inside a subtree is the record's
 * real gap; if two ever did, it would be an upper bound (records outside reach only further), and
 * the search prunes on upper bounds, so it would still miss nothing. */
static inline void kmr_va_aug_fields(struct kd_rb_node *nd, bool gaps)
{
	KMR_VISIT(nd);
	struct kmr_rec *r = KMR_VA(nd);
	uint64_t me = r->va + r->len, mn = r->va, mg = 0;
	if (nd->left) {
		const struct kmr_rec *l = KMR_VA(nd->left);
		mn = l->va_min;
		mg = l->va_max_gap;
		if (r->va > l->va_max_end && r->va - l->va_max_end > mg)
			mg = r->va - l->va_max_end;
		if (l->va_max_end > me)
			me = l->va_max_end;
	}
	if (nd->right) {
		const struct kmr_rec *rt = KMR_VA(nd->right);
		if (rt->va_min > me && rt->va_min - me > mg)    /* me: the largest end before it, so far */
			mg = rt->va_min - me;
		if (rt->va_max_gap > mg)
			mg = rt->va_max_gap;
		if (rt->va_max_end > me)
			me = rt->va_max_end;
	}
	r->va_max_end = me;
	if (gaps)
		r->va_min = mn, r->va_max_gap = mg;
}

static inline void kmr_va_aug(struct kd_rb_node *nd)
{
	kmr_va_aug_fields(nd, true);
}

#if KMR_MUTATION == 6
/* control 6: the max end alone (the gap fields not updated at a cut) */
static inline void kmr_va_aug_end(struct kd_rb_node *nd)
{
	kmr_va_aug_fields(nd, false);
}
#endif

static inline void kmr_dv_aug(struct kd_rb_node *nd)
{
	KMR_VISIT(nd);
	struct kmr_rec *r = KMR_DV(nd);
	uint64_t me = r->direct_off + r->len;
	if (nd->left && KMR_DV(nd->left)->dv_max_end > me)
		me = KMR_DV(nd->left)->dv_max_end;
	if (nd->right && KMR_DV(nd->right)->dv_max_end > me)
		me = KMR_DV(nd->right)->dv_max_end;
	r->dv_max_end = me;
}

/* the keys' order: a < b */
static inline bool kmr_va_less(const struct kmr_rec *a, const struct kmr_rec *b)
{
	if (a->va != b->va)
		return a->va < b->va;
	return (uintptr_t)a < (uintptr_t)b;
}

static inline bool kmr_dv_less(const struct kmr_rec *a, const struct kmr_rec *b)
{
	if (a->direct_off != b->direct_off)
		return a->direct_off < b->direct_off;
	if (a->va != b->va)
		return a->va < b->va;
	return (uintptr_t)a < (uintptr_t)b;
}

static inline void kmr_va_insert(struct kmr_table *t, struct kmr_rec *r, kd_rb_aug_fn aug)
{
	struct kd_rb_node **link = &t->va.node, *parent = NULL;
	while (*link) {
		parent = *link;
		KMR_VISIT(parent);
		link = kmr_va_less(r, KMR_VA(parent)) ? &parent->left : &parent->right;
	}
	kd_rb_insert(&t->va, &r->va_rb, parent, link, aug);
}

static inline void kmr_dv_insert(struct kmr_table *t, struct kmr_rec *r)
{
	struct kd_rb_node **link = &t->dv.node, *parent = NULL;
	while (*link) {
		parent = *link;
		KMR_VISIT(parent);
		link = kmr_dv_less(r, KMR_DV(parent)) ? &parent->left : &parent->right;
	}
	kd_rb_insert(&t->dv, &r->dv_rb, parent, link, kmr_dv_aug);
	r->in_dv = true;
}

/* ---- the pool, linking and removal ---- */

/* a zeroed record from the pool, not linked, a ring of its own (the caller checked t->n < t->cap) */
static inline struct kmr_rec *kmr_new(struct kmr_table *t)
{
	struct kmr_rec *r;
	if (t->free) {
		r = t->free;
		t->free = r->va_rb.parent ? KMR_VA(r->va_rb.parent) : NULL;
	} else {
		r = &t->pool[t->hw++];
	}
	memset(r, 0, sizeof *r);
	r->ring_next = r->ring_prev = r;
	return r;
}

/* a record from kmr_new never linked goes back */
static inline void kmr_discard(struct kmr_table *t, struct kmr_rec *r)
{
	r->va_rb.parent = t->free ? &t->free->va_rb : NULL;
	t->free = r;
}

/* the KMR_BLOCK blocks only r touches, r linked: its own less the one it may share with the record
 * before it and the one it may share with the record after it. Records never overlap and come in
 * address order, so no other record reaches a block of r's that these two do not. An empty record
 * touches none and is passed over. */
static inline uint64_t kmr_blocks_own(const struct kmr_rec *r)
{
	if (!r->len)
		return 0;
	uint64_t lo = r->va / KMR_BLOCK, hi = (r->va + r->len - 1) / KMR_BLOCK;
	const struct kd_rb_node *p = kd_rb_prev(&r->va_rb), *n = kd_rb_next(&r->va_rb);
	while (p && !KMR_VA(p)->len)
		p = kd_rb_prev(p);
	while (n && !KMR_VA(n)->len)
		n = kd_rb_next(n);
	if (p && (KMR_VA(p)->va + KMR_VA(p)->len - 1) / KMR_BLOCK >= lo)
		lo = (KMR_VA(p)->va + KMR_VA(p)->len - 1) / KMR_BLOCK + 1;
	if (n && KMR_VA(n)->va / KMR_BLOCK < hi + 1)
		hi = KMR_VA(n)->va / KMR_BLOCK - 1;
	return hi + 1 > lo ? hi + 1 - lo : 0;
}

/* r (va, len set) joins the VA tree: appended to the array's order */
static inline void kmr_link(struct kmr_table *t, struct kmr_rec *r)
{
	r->birth = ++t->births;
	kmr_va_insert(t, r, kmr_va_aug);
	t->n++;
#if KMR_MUTATION == 9                   /* control 9: the neighbours' blocks counted again */
	t->blocks += r->len ? (r->va + r->len - 1) / KMR_BLOCK - r->va / KMR_BLOCK + 1 : 0;
#else
	t->blocks += kmr_blocks_own(r);
#endif
}

/* r becomes a direct view of the offset off and joins the direct-view tree */
static inline void kmr_set_direct(struct kmr_table *t, struct kmr_rec *r, uint64_t off)
{
	r->direct = true;
	r->direct_off = off;
	kmr_dv_insert(t, r);
}

/* r joins head's ring, as its last member */
static inline void kmr_ring_join(struct kmr_rec *head, struct kmr_rec *r)
{
	r->ring_next = head;
	r->ring_prev = head->ring_prev;
	head->ring_prev->ring_next = r;
	head->ring_prev = r;
}

static inline void kmr_ring_unlink(struct kmr_rec *r)
{
	r->ring_prev->ring_next = r->ring_next;
	r->ring_next->ring_prev = r->ring_prev;
	r->ring_next = r->ring_prev = r;
}

/* r leaves the trees and its ring and goes back to the pool */
static inline void kmr_remove(struct kmr_table *t, struct kmr_rec *r)
{
#if KMR_MUTATION != 10                  /* control 10: a removed record's blocks stay counted */
	t->blocks -= kmr_blocks_own(r);
#endif
	kd_rb_erase(&t->va, &r->va_rb, kmr_va_aug);
	if (r->in_dv)
		kd_rb_erase(&t->dv, &r->dv_rb, kmr_dv_aug);
	r->in_dv = false;
	kmr_ring_unlink(r);
	kmr_discard(t, r);
	t->n--;
}

/* ---- the cut ---- */

/* r becomes two at the address 'at' inside it (r->va < at < its end): r keeps [va, at), the new
 * record returned holds [at, end) with r's fields (the caller adjusts its own address-dependent
 * ones), the direct offset moved with it, in r's ring right after r, of r's birth (the array put it
 * right after r). The two touch the blocks r did: t->blocks stands. new_serial: the records of r's
 * ring at or above at take ++*serial and a ring of their own (the array's renumbering of every
 * record with r's serial and va >= at). The caller checked t->n < t->cap. */
static inline struct kmr_rec *kmr_cut(struct kmr_table *t, struct kmr_rec *r, uint64_t at, bool new_serial,
				      unsigned *serial)
{
	struct kmr_rec *h = kmr_new(t);
	uint64_t head = at - r->va;
	memcpy(h, r, sizeof *h);
	h->va = at, h->len = r->len - head, h->direct_off = r->direct_off + head;
	h->in_dv = false;
	r->len = head;
	/* r's end is an input of both trees' max end. In the VA tree r is on h's insert path (r is h's
	 * predecessor: the last node the descent went right at), so h's insert re-augments it too; the
	 * explicit walk keeps that from resting on the argument. In the view tree an aliasing view may
	 * sit between them: the walk is needed. */
#if KMR_MUTATION == 1                   /* control 1: the VA tree not re-augmented at a cut (r's walk and h's insert) */
	kd_rb_aug_fn va_aug = NULL;
#elif KMR_MUTATION == 6                 /* control 6: the gap fields not updated at a cut (the max end is) */
	kd_rb_aug_fn va_aug = kmr_va_aug_end;
	kd_rb_aug_path(&r->va_rb, kmr_va_aug_end);
#else
	kd_rb_aug_fn va_aug = kmr_va_aug;
	kd_rb_aug_path(&r->va_rb, kmr_va_aug);
#endif
	if (r->in_dv) {
		kd_rb_aug_path(&r->dv_rb, kmr_dv_aug);
#if KMR_MUTATION != 2                   /* control 2: the upper part never joins the view tree */
		kmr_dv_insert(t, h);
#endif
	}
	kmr_va_insert(t, h, va_aug);
	t->n++;
	/* the ring: h right after r */
	h->ring_prev = r;
	h->ring_next = r->ring_next;
	r->ring_next->ring_prev = h;
	r->ring_next = h;
#if KMR_MUTATION != 3                   /* control 3: the ring not split (the call's extent spans the hole) */
	if (new_serial) {
		unsigned s = ++*serial;
		struct kmr_rec *nr = NULL;
		for (struct kmr_rec *x = r->ring_next, *nx; x != r; x = nx) {
			nx = x->ring_next;
			KMR_VISIT(&x->va_rb);
			if (x->va < at)
				continue;
			kmr_ring_unlink(x);
			x->serial = s;
			if (nr)
				kmr_ring_join(nr, x);
			else
				nr = x;
		}
	}
#else
	if (new_serial)
		++*serial;
#endif
	return h;
}

/* ---- lookups ---- */

static inline struct kmr_rec *kmr_first(const struct kmr_table *t)
{
	struct kd_rb_node *nd = kd_rb_first(&t->va);
	return nd ? KMR_VA(nd) : NULL;
}

static inline struct kmr_rec *kmr_next(const struct kmr_rec *r)
{
	struct kd_rb_node *nd = kd_rb_next(&r->va_rb);
	return nd ? KMR_VA(nd) : NULL;
}

/* the record holding the address at (va <= at < va + len), or NULL: the one starting last at or
 * below it (records never overlap: the only one that can hold it) */
static inline struct kmr_rec *kmr_holding(const struct kmr_table *t, uint64_t at)
{
#if KMR_MUTATION == 5                   /* control 5: an in-order walk (right answers, O(n)) */
	struct kmr_rec *best = NULL;
	for (struct kmr_rec *r = kmr_first(t); r && r->va <= at; r = kmr_next(r)) {
		KMR_VISIT(&r->va_rb);
		best = r;
	}
#else
	struct kd_rb_node *nd = t->va.node, *b = NULL;
	while (nd) {
		KMR_VISIT(nd);
		if (KMR_VA(nd)->va <= at) {
			b = nd;
			nd = nd->right;
		} else {
			nd = nd->left;
		}
	}
	struct kmr_rec *best = b ? KMR_VA(b) : NULL;
#endif
#if KMR_MUTATION == 4                   /* control 4: no end check; an address past a record answers its
					 * neighbour above (never one below it: kernel_direct.c's walks step to
					 * the answer's end, and an answer below the address looped them forever) */
	if (best && at - best->va < best->len)
		return best;
	return best ? kmr_next(best) : kmr_first(t);
#else
	return best && at - best->va < best->len ? best : NULL;
#endif
}

/* the record with the lowest va above at, or NULL (VirtualQuery's FIND_NEXT) */
static inline struct kmr_rec *kmr_above(const struct kmr_table *t, uint64_t at)
{
	struct kd_rb_node *nd = t->va.node, *b = NULL;
	while (nd) {
		KMR_VISIT(nd);
		if (KMR_VA(nd)->va > at) {
			b = nd;
			nd = nd->left;
		} else {
			nd = nd->right;
		}
	}
	return b ? KMR_VA(b) : NULL;
}

/* the first record in address order meeting [lo, hi) (hi > lo), or NULL. One path down: a left
 * subtree is entered only when its max end passes lo (it holds the first record ending above lo,
 * and every record meeting the range ends above lo); if that record starts at or above hi, so does
 * every later one. */
static inline struct kmr_rec *kmr_meet_sub(struct kd_rb_node *nd, uint64_t lo, uint64_t hi)
{
	while (nd) {
		KMR_VISIT(nd);
		struct kmr_rec *r = KMR_VA(nd);
		if (r->va_max_end <= lo)
			return NULL;
		if (nd->left && KMR_VA(nd->left)->va_max_end > lo) {
			nd = nd->left;
			continue;
		}
		if (r->va >= hi)
			return NULL;
		if (r->va + r->len > lo)
			return r;
		nd = nd->right;
	}
	return NULL;
}

static inline struct kmr_rec *kmr_meet_first(const struct kmr_table *t, uint64_t lo, uint64_t hi)
{
	return kmr_meet_sub(t->va.node, lo, hi);
}

/* the next record after r in address order meeting [lo, hi), or NULL (records never overlap: the
 * next one in order, while it starts below hi) */
static inline struct kmr_rec *kmr_meet_next(const struct kmr_rec *r, uint64_t lo, uint64_t hi)
{
	for (struct kmr_rec *x = kmr_next(r); x && x->va < hi; x = kmr_next(x))
		if (x->va + x->len > lo)
			return x;
	return NULL;
}

/* whether any record meets [lo, hi) (hi > lo) */
static inline bool kmr_meets(const struct kmr_table *t, uint64_t lo, uint64_t hi)
{
	return kmr_meet_first(t, lo, hi) != NULL;
}

/* the same over the direct-view tree: the first view (by direct offset) whose offsets meet
 * [lo, hi), and the next */
static inline struct kmr_rec *kmr_dv_first(const struct kmr_table *t, uint64_t lo, uint64_t hi)
{
	struct kd_rb_node *nd = t->dv.node;
	while (nd) {
		KMR_VISIT(nd);
		struct kmr_rec *r = KMR_DV(nd);
		if (r->dv_max_end <= lo)
			return NULL;
		if (nd->left && KMR_DV(nd->left)->dv_max_end > lo) {
			nd = nd->left;
			continue;
		}
		if (r->direct_off >= hi)
			return NULL;
		if (r->direct_off + r->len > lo)
			return r;
		nd = nd->right;
	}
	return NULL;
}

/* views may alias, so a view after r in order may end at or below lo: the walk skips those; it
 * descends from the root again past a run of them (the subtree's max end says none ahead in it
 * meets the range: kmr_dv_after) */
static inline struct kmr_rec *kmr_dv_after(const struct kd_rb_node *from, uint64_t lo, uint64_t hi)
{
	/* the first view after `from` in order meeting [lo, hi): climb until a right subtree may hold
	 * one, then search it as kmr_dv_first does */
	const struct kd_rb_node *nd = from;
	for (;;) {
		if (nd->right && KMR_DV(nd->right)->dv_max_end > lo) {
			struct kd_rb_node *s = nd->right;
			while (s) {
				KMR_VISIT(s);
				struct kmr_rec *r = KMR_DV(s);
				if (s->left && KMR_DV(s->left)->dv_max_end > lo) {
					s = s->left;
					continue;
				}
				if (r->direct_off >= hi)
					return NULL;
				if (r->direct_off + r->len > lo)
					return r;
				s = s->right;
				if (s && KMR_DV(s)->dv_max_end <= lo)
					s = NULL;
			}
			/* nothing in that subtree: go on above it */
		}
		const struct kd_rb_node *p;
		while ((p = nd->parent) && nd == p->right) {
			KMR_VISIT(p);
			nd = p;
		}
		if (!p)
			return NULL;
		KMR_VISIT(p);
		struct kmr_rec *r = KMR_DV(p);
		if (r->direct_off >= hi)
			return NULL;
		if (r->direct_off + r->len > lo)
			return r;
		nd = p;
	}
}

static inline struct kmr_rec *kmr_dv_next(const struct kmr_rec *r, uint64_t lo, uint64_t hi)
{
	return kmr_dv_after(&r->dv_rb, lo, hi);
}

/* the extent of r's map call: the lowest start and highest end of its ring */
static inline void kmr_extent(const struct kmr_rec *r, uint64_t *start, uint64_t *end)
{
	uint64_t s = r->va, e = r->va + r->len;
	for (const struct kmr_rec *x = r->ring_next; x != r; x = x->ring_next) {
		KMR_VISIT(&x->va_rb);
		if (x->va < s)
			s = x->va;
		if (x->va + x->len > e)
			e = x->va + x->len;
	}
	*start = s;
	*end = e;
}

/* the number of aligned blocks of `block` bytes (a power of two) that the records touch, each block
 * counted once however many records meet it (research/clean-room/kernel_direct.md 2.6 and decision
 * 1). The tests' reference for t->blocks, which sceKernelGetPageTableStats reads: title D calls it
 * with about 50,000 records live, and this walk took 90 % of its main thread (board, 2026-12-28).
 * One in-order walk: the records never overlap and come in address order, so a block already counted
 * can only be the last one seen. */
static inline uint64_t kmr_blocks_touched(const struct kmr_table *t, uint64_t block)
{
	uint64_t n = 0, next = 0;       /* next: the first block not counted yet (0 before any) */
	bool any = false;
	for (const struct kmr_rec *r = kmr_first(t); r; r = kmr_next(r)) {
		if (!r->len)
			continue;
		uint64_t lo = r->va / block, hi = (r->va + r->len - 1) / block;
		if (any && lo < next)
			lo = next;
		if (lo <= hi)
			n += hi - lo + 1;
		if (!any || hi + 1 > next)
			next = hi + 1;
		any = true;
	}
	return n;
}

/* ---- collected sets (a walk that changes the tables collects first) ---- */

/* the records meeting [lo, hi) in address order into out (room for t->n); their count */
static inline unsigned kmr_collect_meet(const struct kmr_table *t, uint64_t lo, uint64_t hi, struct kmr_rec **out)
{
	unsigned k = 0;
	for (struct kmr_rec *r = kmr_meet_first(t, lo, hi); r; r = kmr_meet_next(r, lo, hi))
		out[k++] = r;
	return k;
}

/* the records crossing the address at (va < at < va + len) */
static inline unsigned kmr_collect_crossing(const struct kmr_table *t, uint64_t at, struct kmr_rec **out)
{
	unsigned k = 0;
	if (!at)
		return 0;
	for (struct kmr_rec *r = kmr_meet_first(t, at - 1, at + 1); r; r = kmr_meet_next(r, at - 1, at + 1))
		if (r->va < at && at < r->va + r->len)
			out[k++] = r;
	return k;
}

/* the direct views whose offsets meet [lo, hi), in offset order */
static inline unsigned kmr_collect_views(const struct kmr_table *t, uint64_t lo, uint64_t hi, struct kmr_rec **out)
{
	unsigned k = 0;
	for (struct kmr_rec *r = kmr_dv_first(t, lo, hi); r; r = kmr_dv_next(r, lo, hi))
		out[k++] = r;
	return k;
}

/* the direct views crossing the offset off (direct_off < off < direct_off + len) */
static inline unsigned kmr_collect_views_crossing(const struct kmr_table *t, uint64_t off, struct kmr_rec **out)
{
	unsigned k = 0;
	if (!off)
		return 0;
	for (struct kmr_rec *r = kmr_dv_first(t, off - 1, off + 1); r; r = kmr_dv_next(r, off - 1, off + 1))
		if (r->direct_off < off && off < r->direct_off + r->len)
			out[k++] = r;
	return k;
}

static inline int kmr_birth_cmp(const void *a, const void *b)
{
	const struct kmr_rec *x = *(struct kmr_rec *const *)a, *y = *(struct kmr_rec *const *)b;
	if (x->birth != y->birth)
		return x->birth < y->birth ? -1 : 1;
	return x->va < y->va ? -1 : x->va > y->va;
}

/* a collected set in the array's order */
static inline void kmr_sort_birth(struct kmr_rec **v, unsigned k)
{
	if (k > 1)
		qsort(v, k, sizeof *v, kmr_birth_cmp);
}

/* ---- the address search (kernel_direct.c's choose_va, S5) ----
 *
 * choose_va places a request that is not fixed at the first candidate whose [c, c + len) meets no
 * occupied range: the records, and the other ranges the caller passes (kernel_direct.c: below
 * 0x10000, the hole, every reservation; reservations may overlap records, so they are not tree
 * entries). The candidates (va_fit.h's rule, kept): c0 = start, then each multiple of a above c0;
 * the answer is the first with c + len <= end, or none; two passes, from start then from the arena's
 * start. Before S5 it walked every record into a list, sorted and merged it with the others and ran
 * va_first_fit over it (O(n log n) a call; system/libs/kd_choose_va_linear.h keeps that code, test
 * only, and system/test_kd_choose_va checks both give the same answer on 10^6 random requests).
 *
 * Here: the lowest candidate at or above x free of records, from the tree (kmr_fit_sub: left first,
 * a subtree skipped when its records all end below x + len or no gap in it is len long), then the
 * other ranges, sorted and merged: if that candidate meets one, every candidate below that range's
 * end meets it too, so x moves to the first candidate at or past its end and the tree is asked
 * again; else it is the answer. Each range moves x past itself once: at most (ranges + 1) descents.
 * Cost: at 16 KiB alignment every gap edge is aligned, so a subtree entered holds a fit unless its
 * gap is the one holding x: O(log n) a descent. A coarser alignment can enter subtrees whose gaps
 * are long enough but hold no aligned start (kd_blocks.h's open note): at worst each node once a
 * descent, and the descents cover disjoint stretches of the address space, so never more than the
 * old walk's O(n) plus O(log n) a range.
 *
 * Exactness: the steps above compute the same set rule as va_first_fit when no sum can wrap past
 * 2^64. kmr_fit checks that first (a a multiple of page, c0 a multiple of a or of page, every range
 * end + a - 1 + len below 2^64); kernel_direct.c's callers always meet it (alignments are multiples
 * of 16 KiB; the ends are below 2^48). An input that does not (an alignment near 2^64, a hint whose
 * c0 + len wraps) takes kmr_fit_emul: va_first_fit's own steps, over the records walked in order
 * and merged with the other ranges as it goes (no list), with its wrapping arithmetic as it is.
 *
 * KMR_MUTATION 7 (control): a candidate's collision with the other ranges ignored; 8: the tree's
 * search as an in-order walk of every record (right answers, O(n)).
 */

struct kmr_range {
	uint64_t lo, hi;            /* [lo, hi), occupied */
};

static inline int kmr_range_cmp(const void *x, const void *y)
{
	const struct kmr_range *p = x, *q = y;
	return p->lo < q->lo ? -1 : p->lo > q->lo;
}

/* sorts r[0..n) by start and merges ranges that overlap or touch, dropping empty ones (va_fit.h's
 * va_ranges_merge); the new count */
static inline unsigned kmr_ranges_merge(struct kmr_range *r, unsigned n)
{
	qsort(r, n, sizeof *r, kmr_range_cmp);
	unsigned m = 0;
	for (unsigned i = 0; i < n; i++) {
		if (r[i].hi <= r[i].lo)
			continue;
		if (m && r[i].lo <= r[m - 1].hi) {
			if (r[i].hi > r[m - 1].hi)
				r[m - 1].hi = r[i].hi;
		} else {
			r[m++] = r[i];
		}
	}
	return m;
}

struct kmr_fitq {
	uint64_t x, len, a, end;      /* x: the lowest candidate still open */
};

/* the lowest candidate at or above v: x itself up to x (x is c0 or a multiple of a past it), else
 * the next multiple of a (v > x >= c0; v is a record's end, below the exactness check's bound) */
static inline uint64_t kmr_cand(const struct kmr_fitq *q, uint64_t v)
{
	if (v <= q->x)
		return q->x;
	return (v + q->a - 1) / q->a * q->a;
}

#if KMR_MUTATION == 8
/* control 8: the same answers by an in-order walk of every record */
static inline int kmr_fit_walk(const struct kmr_table *t, const struct kmr_fitq *q, uint64_t *out, uint64_t *pe_out)
{
	uint64_t pe = 0;
	for (const struct kmr_rec *r = kmr_first(t); r; r = kmr_next(r)) {
		KMR_VISIT(&r->va_rb);
		uint64_t z = kmr_cand(q, pe);
		if (z + q->len > q->end)
			return -1;
		if (z + q->len <= r->va) {
			*out = z;
			return 1;
		}
		if (r->va + r->len > pe)
			pe = r->va + r->len;
	}
	*pe_out = pe;
	return 0;
}
#else
/* the first candidate in the gaps of nd's subtree, pe the largest end of the records before it:
 * 1 found, 0 none there, -1 stop (a candidate passed the end: every later one does) */
static inline int kmr_fit_sub(const struct kd_rb_node *nd, uint64_t pe, const struct kmr_fitq *q, uint64_t *out)
{
	if (!nd)
		return 0;
	KMR_VISIT(nd);
	const struct kmr_rec *r = KMR_VA(nd);
	/* a fit needs a gap len long ending at or above x + len: a gap ends at a record's start, below
	 * the subtree's max end; the gap before its first record runs from pe */
	if (r->va_max_end < q->x + q->len)
		return 0;
	if (r->va_max_gap < q->len && (r->va_min <= pe || r->va_min - pe < q->len))
		return 0;
	int res = kmr_fit_sub(nd->left, pe, q, out);
	if (res)
		return res;
	uint64_t lo = pe;
	if (nd->left && KMR_VA(nd->left)->va_max_end > lo)
		lo = KMR_VA(nd->left)->va_max_end;
	uint64_t z = kmr_cand(q, lo);
	if (z + q->len > q->end)
		return -1;
	if (z + q->len <= r->va) {
		*out = z;
		return 1;
	}
	if (r->va + r->len > lo)
		lo = r->va + r->len;
	return kmr_fit_sub(nd->right, lo, q, out);
}
#endif

/* the lowest candidate at or above q->x whose range meets no record, with c + len <= end: 0 and
 * *out, or -1 */
static inline int kmr_fit_tree(const struct kmr_table *t, const struct kmr_fitq *q, uint64_t *out)
{
#if KMR_MUTATION == 8
	uint64_t tail = 0;
	int res = kmr_fit_walk(t, q, out, &tail);
#else
	int res = kmr_fit_sub(t->va.node, 0, q, out);
	uint64_t tail = t->va.node ? KMR_VA(t->va.node)->va_max_end : 0;
#endif
	if (res)
		return res > 0 ? 0 : -1;
	uint64_t z = kmr_cand(q, tail);         /* the gap after every record */
	if (z + q->len > q->end)
		return -1;
	*out = z;
	return 0;
}

/* va_first_fit's steps as they are (its wrapping sums included) over the records in order merged
 * with r[0..n) as the walk goes: the inputs kmr_fit's exactness check refuses */
struct kmr_emul {
	const struct kmr_rec *m;    /* the next record */
	const struct kmr_range *r;
	unsigned i, n;
	bool ok;                    /* lo, hi: the current merged range */
	uint64_t lo, hi;
};

/* the next non-empty piece (record or range) in start order, or false */
static inline bool kmr_emul_piece(struct kmr_emul *e, uint64_t *lo, uint64_t *hi)
{
	for (;;) {
		bool hm = e->m != NULL, hr = e->i < e->n;
		if (!hm && !hr)
			return false;
		if (hm && (!hr || e->m->va <= e->r[e->i].lo)) {
			KMR_VISIT(&e->m->va_rb);
			*lo = e->m->va, *hi = e->m->va + e->m->len;
			e->m = kmr_next(e->m);
		} else {
			*lo = e->r[e->i].lo, *hi = e->r[e->i].hi;
			e->i++;
		}
		if (*hi > *lo)
			return true;
	}
}

/* the next merged range (overlapping or touching pieces joined), or ok false */
static inline void kmr_emul_next(struct kmr_emul *e)
{
	uint64_t lo, hi;
	if (!kmr_emul_piece(e, &e->lo, &e->hi)) {
		e->ok = false;
		return;
	}
	e->ok = true;
	for (;;) {
		/* peek: the next piece's start */
		const struct kmr_rec *m0 = e->m;
		unsigned i0 = e->i;
		if (!kmr_emul_piece(e, &lo, &hi))
			return;
		if (lo > e->hi) {           /* not joined: put it back */
			e->m = m0, e->i = i0;
			return;
		}
		if (hi > e->hi)
			e->hi = hi;
	}
}

static inline int kmr_fit_emul(const struct kmr_table *t, const struct kmr_range *r, unsigned n, uint64_t start,
			       uint64_t len, uint64_t a, uint64_t page, uint64_t end, uint64_t *out)
{
	struct kmr_emul e = { kmr_first(t), r, 0, n, false, 0, 0 };
	kmr_emul_next(&e);
	uint64_t c = start;
	for (;;) {
		if (c + len > end)
			return -1;
		while (e.ok && e.hi <= c)
			kmr_emul_next(&e);
		if (!e.ok || e.lo >= c + len) {
			*out = c;
			return 0;
		}
		uint64_t x = e.hi;
		while (c < x) {
			if (c % a == 0 && a % page == 0) {
				c = (x + a - 1) / a * a;
				break;
			}
			c = (c + page + a - 1) / a * a;
		}
	}
}

/* One pass of choose_va's first fit from start: the records and r[0..n), sorted and merged
 * (kmr_ranges_merge); 0 and *out, or -1. len > 0, a > 0, page > 0. */
static inline int kmr_fit(const struct kmr_table *t, const struct kmr_range *r, unsigned n, uint64_t start, uint64_t len,
			  uint64_t a, uint64_t page, uint64_t end, uint64_t *out)
{
	/* the exactness check: every sum below stays under 2^64 (the comment above) */
	uint64_t h = end + page < end ? UINT64_MAX : end + page;
	if (t->va.node && KMR_VA(t->va.node)->va_max_end > h)
		h = KMR_VA(t->va.node)->va_max_end;
	if (n && r[n - 1].hi > h)
		h = r[n - 1].hi;
	if (a % page || (start % a && start % page) || len > UINT64_MAX - (a - 1) || h > UINT64_MAX - (a - 1) - len ||
	    start > UINT64_MAX - len) {
		KMR_FIT_EMUL();
		return kmr_fit_emul(t, r, n, start, len, a, page, end, out);
	}
	struct kmr_fitq q = { start, len, a, end };
	unsigned k = 0;
	for (;;) {
		if (q.x + len > end)
			return -1;
		uint64_t z;
		if (kmr_fit_tree(t, &q, &z))
			return -1;
#if KMR_MUTATION != 7                   /* control 7: the other ranges ignored */
		while (k < n && r[k].hi <= z)
			k++;
		if (k < n && r[k].lo < z + len) {
			q.x = (r[k].hi + a - 1) / a * a;    /* the first candidate past it (r[k].hi > z >= c0) */
			continue;
		}
#else
		(void)k;
#endif
		*out = z;
		return 0;
	}
}

/* choose_va's search: from start, then (if nothing fits) from arena; 0 and *out, or -1 */
static inline int kmr_choose_va(const struct kmr_table *t, const struct kmr_range *r, unsigned n, uint64_t start,
				uint64_t arena, uint64_t len, uint64_t a, uint64_t page, uint64_t end, uint64_t *out)
{
	if (!kmr_fit(t, r, n, start, len, a, page, end, out))
		return 0;
	return kmr_fit(t, r, n, arena, len, a, page, end, out);
}

#endif
