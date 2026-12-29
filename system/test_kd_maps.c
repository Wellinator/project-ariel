// SPDX-License-Identifier: MIT
/*
 * Project Ariel - differential test of libs/kd_maps.h, kernel_direct.c's mapping records on the
 * ordered trees (S4 of the direct-memory churn work), against libs/kd_maps_linear.h, the array and
 * index it replaced (the old code verbatim, test only). CPU only, make check.
 *
 * Why a test of its own and not test_kmem: kernel_direct.c's calls map the host, libdrm and the GPU
 * VM (test_kmem's fake) for every record; 10^6 of them would cost minutes. The record side is all
 * in kd_maps.h; each wrapper here (t_map, t_munmap, t_release, t_to_vram and the queries) is
 * kernel_direct.c's own sequence around it (map_direct's pieces and undo, cut_maps and
 * maps_inside, release_direct's views, ariel_direct_to_vram's cuts and remap, VirtualQuery,
 * inside_maps, do_mprotect, Mtypeprotect, GetPageTableStats, choose_va's list), and the linear side
 * is the old code's (kd_maps_linear.h). test_kmem runs the same record side through the real calls.
 *
 * 1. Random operations (seeded xorshift64*, 10^6; argv[1] may lower it), each through both sides:
 *    a map call (direct: 1-4 pieces back to back, one serial, views of offsets other views show
 *    too, so views alias; flexible: one record, GPU-visible or CPU-only; a refused piece undoes
 *    the call's pieces; a fixed map over records unmaps the range first, as map_direct does), an
 *    unmap (a whole record, a hole in the middle of one, a range cutting only its low or only its
 *    high end, a run over several records, any range), a release of direct offsets (its views cut
 *    and removed), the display move (the views of an offset range cut without a new serial and
 *    remapped), mprotect and Mtypeprotect; and on every operation the lookups: the record holding
 *    an address (the tree, the old scan, and every 256th the old index), whether a range meets a
 *    record, the views of an offset range, VirtualQuery (the holder or with FIND_NEXT the next
 *    above, the call's extent), inside_maps, the page-table count. Every result identical, and the
 *    records each removal took in the same order (the array's order, kd_maps.h's birth key). A
 *    stop of the old code (a GPU-visible flexible record crossing a cut, the table full at a cut)
 *    is decided before anything changes, for both sides. The live count is swept: up to 10,000,
 *    down to 500, up to 10,000, down to 0. Every 1,000 operations (every one for the first 2,000):
 *    the in-order dumps (address order; offset order for the views; the array's order), each
 *    serial's records (as a partition: the serials' values may differ), the rings (one ring per
 *    serial), the red-black invariants of both trees and both augments recomputed from scratch.
 *    Then 20,000 operations on a table of 64 (the full table's refusals and stops).
 * 2. Cost by visits (KMR_VISIT, KD_RB_VISIT), the trees alone, at n = 1,000 and 16,000 live records
 *    under churn: the worst address lookup, range-meets query, view query and cut within their
 *    bounds, and each worst grows less than 2 times from 1k to 16k.
 * Controls (KMR_MUTATION, make check): 1 the VA tree not re-augmented at a cut: "[bad] aug"; 2 the
 * view tree not given a cut's upper part: "[bad] view"; 3 the serial ring not split at a cut:
 * "[bad] serial"; 4 the lookup without its end check: "[bad] diff"; 5 the lookup as an in-order
 * walk: "[bad] cost" only; 9 a new record's blocks counted without its neighbours' and 10 a removed
 * record's blocks kept: "[bad] diff", the running block count against the array's and the walk's.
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
#define KMR_VISIT(n) ((void)(n), g_visits++)
#define KMR_EXTRA \
	bool gpu; \
	bool moved; \
	int ps5_prot, type;
#include "libs/kd_maps.h"
#include "libs/kd_maps_linear.h"

#define PAGE       (16ull << 10)
#define VA0        0x200000000ull
#define VA_PAGES   (1ull << 18)         /* 4 GiB of addresses */
#define D_PAGES    (1ull << 16)         /* 1 GiB of direct offsets: views alias often */
#define CAP        24576u
#ifndef RANDOM_OPS
#define RANDOM_OPS 1000000u
#endif
#define COST_C     12.0
#define E_STOP     (-7)

static struct kmr_rec g_tpool[CAP];
static struct kmr_table T;
static unsigned g_tserial;
static struct kml_map g_larr[CAP];
static struct kml_key g_lkey[CAP];
static struct kml_table L;
static struct kmr_rec *g_s[CAP];
static uint64_t g_gone_t[CAP], g_gone_l[CAP];
static unsigned g_ops = RANDOM_OPS;

static void tables_reset(unsigned cap)
{
	memset(&T, 0, sizeof T);
	T.pool = g_tpool, T.cap = cap;
	g_tserial = 0;
	memset(&L, 0, sizeof L);
	L.m = g_larr, L.cap = cap, L.key = g_lkey;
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
enum { K_ORDER, K_RB, K_AUG, K_RING, K_SERIAL, K_VIEW, K_DIFF, K_COST, K_N };
static const char *const g_kind_name[K_N] = { "order", "rb", "aug", "ring", "serial", "view", "diff", "cost" };
static unsigned g_bad, g_bad_kind[K_N], g_checks;
static unsigned g_diff_stop;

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

/* ---- the tree side: kernel_direct.c's sequences ---- */

/* map_direct's pieces (map_piece each: the table-full check, then the record linked; a refused
 * piece undoes the call's pieces, the last first), then its loop over the ring (serial, protection,
 * the direct offset joining the view tree, type); map_flexible_aligned is one piece, direct false */
static int t_map(uint64_t va, const uint64_t *len, unsigned n, bool direct, bool gpu, uint64_t off, int prot, int type,
		 int fail_at)
{
	unsigned serial = ++g_tserial;
	struct kmr_rec *head = NULL;
	uint64_t done = 0;
	for (unsigned p = 0; p < n; done += len[p], p++) {
		if ((int)p == fail_at || T.n == T.cap) {
			while (head) {
				struct kmr_rec *last = head->ring_prev;
				if (last == head)
					head = NULL;
				kmr_remove(&T, last);
			}
			return -1;
		}
		struct kmr_rec *m = kmr_new(&T);
		m->va = va + done, m->len = len[p], m->gpu = gpu;
		kmr_link(&T, m);
		if (head)
			kmr_ring_join(head, m);
		else
			head = m;
	}
	struct kmr_rec *m = head;
	do {
		m->serial = serial, m->ps5_prot = prot;
		if (direct)
			kmr_set_direct(&T, m, off + (m->va - va));
		m->type = type;
		m = m->ring_next;
	} while (m != head);
	return 0;
}

/* the old code's stops at the cuts of [lo, hi), decided before anything changes: a GPU-visible
 * flexible record crossing an edge, or the table full at a cut (each side counts its own) */
static int t_cut_stop(uint64_t lo, uint64_t hi)
{
	unsigned cuts = 0;
	uint64_t at[2] = { lo, hi };
	for (int e = 0; e < 2; e++) {
		unsigned k = kmr_collect_crossing(&T, at[e], g_s);
		for (unsigned i = 0; i < k; i++)
			if (!g_s[i]->direct && g_s[i]->gpu)
				return E_STOP;
		cuts += k;
	}
	return T.n + cuts > T.cap ? E_STOP : 0;
}

static int l_cut_stop(uint64_t lo, uint64_t hi)
{
	unsigned cuts = 0;
	for (unsigned i = 0; i < L.n; i++) {
		const struct kml_map *m = &L.m[i];
		bool c = (m->va < lo && lo < m->va + m->len) + (m->va < hi && hi < m->va + m->len);
		if (c && !m->direct && m->gpu)
			return E_STOP;
		cuts += (m->va < lo && lo < m->va + m->len) + (m->va < hi && hi < m->va + m->len);
	}
	return L.n + cuts > L.cap ? E_STOP : 0;
}

/* cut_maps, then maps_inside's removal (munmap_locked, reserve_over, a fixed map over records) */
static int t_munmap(uint64_t lo, uint64_t hi, unsigned *removed)
{
	*removed = 0;
	if (t_cut_stop(lo, hi))
		return E_STOP;
	unsigned k = kmr_collect_crossing(&T, lo, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], lo, true, &g_tserial);
	k = kmr_collect_crossing(&T, hi, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], hi, true, &g_tserial);
	k = 0;
	for (struct kmr_rec *m = kmr_meet_first(&T, lo, hi); m; m = kmr_meet_next(m, lo, hi))
		if (m->va >= lo && m->va + m->len <= hi)
			g_s[k++] = m;
	kmr_sort_birth(g_s, k);
	for (unsigned i = 0; i < k; i++) {
		g_gone_t[i] = g_s[i]->va;
		kmr_remove(&T, g_s[i]);
	}
	*removed = k;
	return 0;
}

static int l_munmap(uint64_t lo, uint64_t hi, unsigned *removed)
{
	*removed = 0;
	if (l_cut_stop(lo, hi))
		return E_STOP;
	kml_cut_maps(&L, lo, hi);
	*removed = kml_remove_inside(&L, lo, hi, g_gone_l);
	return 0;
}

/* the views crossing the offsets lo and hi: the release's and the display move's stop count */
static int t_view_stop(uint64_t lo, uint64_t hi)
{
	unsigned cuts = kmr_collect_views_crossing(&T, lo, g_s) + kmr_collect_views_crossing(&T, hi, g_s);
	return T.n + cuts > T.cap ? E_STOP : 0;
}

static int l_view_stop(uint64_t lo, uint64_t hi)
{
	unsigned cuts = 0;
	for (unsigned i = 0; i < L.n; i++) {
		const struct kml_map *m = &L.m[i];
		if (m->direct)
			cuts += (m->direct_off < lo && lo < m->direct_off + m->len) + (m->direct_off < hi && hi < m->direct_off + m->len);
	}
	return L.n + cuts > L.cap ? E_STOP : 0;
}

/* release_direct's views of [lo, hi) */
static int t_release(uint64_t lo, uint64_t hi, unsigned *views)
{
	*views = 0;
	if (t_view_stop(lo, hi))
		return E_STOP;
	unsigned k = kmr_collect_views_crossing(&T, lo, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], g_s[i]->va + (lo - g_s[i]->direct_off), true, &g_tserial);
	k = kmr_collect_views_crossing(&T, hi, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], g_s[i]->va + (hi - g_s[i]->direct_off), true, &g_tserial);
	k = kmr_collect_views(&T, lo, hi, g_s);
	kmr_sort_birth(g_s, k);
	for (unsigned i = 0; i < k; i++) {
		g_gone_t[i] = g_s[i]->va;
		kmr_remove(&T, g_s[i]);
	}
	*views = k;
	return 0;
}

static int l_release(uint64_t lo, uint64_t hi, unsigned *views)
{
	*views = 0;
	if (l_view_stop(lo, hi))
		return E_STOP;
	*views = kml_release_views(&L, lo, hi, g_gone_l);
	return 0;
}

/* ariel_direct_to_vram: the offsets behind [va, va + len) (map_at per record, direct with a BO),
 * widened to 4 pages (its 64 KiB), the cuts (no new serial) and the remap; the views remapped, or
 * -1 */
static int t_to_vram(uint64_t va, uint64_t len, unsigned *views)
{
	*views = 0;
	uint64_t at = va, o_lo = 0, o_hi = 0;
	while (at < va + len) {
		const struct kmr_rec *m = kmr_holding(&T, at);
		if (m && (!m->direct || !m->gpu))
			m = NULL;
		uint64_t o = m ? m->direct_off + (at - m->va) : 0;
		if (!m || (at != va && o != o_hi))
			return -1;
		if (at == va)
			o_lo = o;
		uint64_t end = m->va + m->len < va + len ? m->va + m->len : va + len;
		o_hi = o + (end - at);
		at = end;
	}
	uint64_t lo = o_lo & ~(4 * PAGE - 1), hi = (o_hi + 4 * PAGE - 1) & ~(4 * PAGE - 1);
	if (t_view_stop(lo, hi))
		return E_STOP;
	unsigned k = kmr_collect_views_crossing(&T, lo, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], g_s[i]->va + (lo - g_s[i]->direct_off), false, &g_tserial);
	k = kmr_collect_views_crossing(&T, hi, g_s);
	for (unsigned i = 0; i < k; i++)
		kmr_cut(&T, g_s[i], g_s[i]->va + (hi - g_s[i]->direct_off), false, &g_tserial);
	k = kmr_collect_views(&T, lo, hi, g_s);
	kmr_sort_birth(g_s, k);
	for (unsigned i = 0; i < k; i++) {
		struct kmr_rec *v = g_s[i];
		if (!v->gpu || v->direct_off < lo || v->direct_off + v->len > hi)
			continue;
		v->moved = true;
		(*views)++;
	}
	return 0;
}

static int l_to_vram(uint64_t va, uint64_t len, unsigned *views)
{
	*views = 0;
	uint64_t o_lo, o_hi;
	if (kml_to_vram_range(&L, va, len, &o_lo, &o_hi))
		return -1;
	uint64_t lo = o_lo & ~(4 * PAGE - 1), hi = (o_hi + 4 * PAGE - 1) & ~(4 * PAGE - 1);
	if (l_view_stop(lo, hi))
		return E_STOP;
	*views = kml_to_vram(&L, lo, hi);
	return 0;
}

/* VirtualQuery's record side */
static const struct kmr_rec *t_vq(uint64_t a, int flags, uint64_t *s, uint64_t *e)
{
	const struct kmr_rec *best = kmr_holding(&T, a);
	if (!best && (flags & 1))
		best = kmr_above(&T, a);
	if (best)
		kmr_extent(best, s, e);
	return best;
}

static bool t_inside(uint64_t va, uint64_t len)
{
	uint64_t at = va;
	while (at < va + len) {
		const struct kmr_rec *m = kmr_holding(&T, at);
		if (!m)
			return false;
		at = m->va + m->len;
	}
	return true;
}

static void t_mprotect(uint64_t lo, uint64_t hi, int prot, unsigned *updated, unsigned *partial)
{
	*updated = *partial = 0;
	for (struct kmr_rec *m = kmr_meet_first(&T, lo, hi); m; m = kmr_meet_next(m, lo, hi)) {
		if (m->va >= lo && m->va + m->len <= hi) {
			m->ps5_prot = prot;
			(*updated)++;
		} else {
			(*partial)++;
		}
	}
}

static void t_mtype(uint64_t lo, uint64_t hi, int type)
{
	for (struct kmr_rec *m = kmr_meet_first(&T, lo, hi); m; m = kmr_meet_next(m, lo, hi))
		if (m->va >= lo && m->va + m->len <= hi)
			m->type = type;
}

/* the 2 MiB blocks the records touch, each once: kernel_direct.c's own count (kd_maps.h's running one, its
 * sceKernelGetPageTableStats; research/clean-room/kernel_direct.md decision 1) */
static uint64_t t_pt_used(void)
{
	return T.blocks;
}

/* ---- the full check ---- */

static int rb_check(const struct kd_rb_node *n, const struct kd_rb_node *parent, const char *tree)
{
	if (!n)
		return 1;
	if (n->parent != parent) {
		bad(K_RB, "%s tree: a parent pointer wrong", tree);
		return -1;
	}
	if (n->red && ((n->left && n->left->red) || (n->right && n->right->red))) {
		bad(K_RB, "%s tree: a red node with a red child", tree);
		return -1;
	}
	int l = rb_check(n->left, n, tree), r = rb_check(n->right, n, tree);
	if (l < 0 || r < 0)
		return -1;
	if (l != r) {
		bad(K_RB, "%s tree: black heights %d left, %d right", tree, l, r);
		return -1;
	}
	return l + !n->red;
}

static uint64_t va_aug_check(const struct kd_rb_node *n, unsigned op)
{
	const struct kmr_rec *r = KMR_VA(n);
	uint64_t x = r->va + r->len;
	if (n->left) {
		uint64_t q = va_aug_check(n->left, op);
		x = q > x ? q : x;
	}
	if (n->right) {
		uint64_t q = va_aug_check(n->right, op);
		x = q > x ? q : x;
	}
	if (r->va_max_end != x)
		bad(K_AUG, "op %u: record at %#" PRIx64 ": va_max_end %#" PRIx64 " (recomputed %#" PRIx64 ")", op, r->va,
		    r->va_max_end, x);
	return x;
}

static uint64_t dv_aug_check(const struct kd_rb_node *n, unsigned op)
{
	const struct kmr_rec *r = KMR_DV(n);
	uint64_t x = r->direct_off + r->len;
	if (n->left) {
		uint64_t q = dv_aug_check(n->left, op);
		x = q > x ? q : x;
	}
	if (n->right) {
		uint64_t q = dv_aug_check(n->right, op);
		x = q > x ? q : x;
	}
	if (r->dv_max_end != x)
		bad(K_AUG, "op %u: view at %#" PRIx64 ": dv_max_end %#" PRIx64 " (recomputed %#" PRIx64 ")", op, r->va,
		    r->dv_max_end, x);
	return x;
}

static int tree_height(const struct kd_rb_node *n)
{
	if (!n)
		return 0;
	int l = tree_height(n->left), r = tree_height(n->right);
	return 1 + (l > r ? l : r);
}

static int lva_cmp(const void *a, const void *b)
{
	const struct kml_map *x = a, *y = b;
	return x->va < y->va ? -1 : x->va > y->va;
}

static int ldv_cmp(const void *a, const void *b)
{
	const struct kml_map *x = a, *y = b;
	if (x->direct_off != y->direct_off)
		return x->direct_off < y->direct_off ? -1 : 1;
	return x->va < y->va ? -1 : x->va > y->va;
}

static struct kml_map g_sorted[CAP];
static unsigned g_canon_t[CAP], g_canon_l[CAP];
static unsigned g_ser_seen[CAP * 4 + 64];
static uint64_t g_ser_id[CAP * 4 + 64];

/* the serials of a sequence as a partition: each replaced by the index of its first record */
static void canon(const unsigned *ser, unsigned n, unsigned *out)
{
	/* serials are below 2^32: a small open-addressed map */
	unsigned cap = CAP * 4 + 64;
	memset(g_ser_seen, 0, sizeof g_ser_seen);
	for (unsigned i = 0; i < n; i++) {
		unsigned h = (ser[i] * 2654435761u) % cap;
		while (g_ser_seen[h] && g_ser_id[h] != ser[i])
			h = (h + 1) % cap;
		if (!g_ser_seen[h]) {
			g_ser_seen[h] = i + 1;
			g_ser_id[h] = ser[i];
		}
		out[i] = g_ser_seen[h] - 1;
	}
}

/* every augment field of both trees, recomputed */
static void aug_check(unsigned op)
{
	if (T.va.node)
		va_aug_check(T.va.node, op);
	if (T.dv.node)
		dv_aug_check(T.dv.node, op);
}

static unsigned g_ser_t[CAP], g_ser_l[CAP];

static int full_check(unsigned op)
{
	g_checks++;
	if (T.n != L.n) {
		bad(K_ORDER, "op %u: the tree has %u records, the array %u", op, T.n, L.n);
		return -1;
	}
	/* address order */
	memcpy(g_sorted, L.m, L.n * sizeof *L.m);
	qsort(g_sorted, L.n, sizeof *g_sorted, lva_cmp);
	unsigned i = 0;
	for (const struct kmr_rec *r = kmr_first(&T); r; r = kmr_next(r), i++) {
		const struct kml_map *m = &g_sorted[i];
		if (i >= L.n || r->va != m->va || r->len != m->len || r->direct != m->direct ||
		    (r->direct && r->direct_off != m->direct_off) || r->gpu != m->gpu || r->moved != m->moved ||
		    r->ps5_prot != m->ps5_prot || r->type != m->type) {
			bad(K_ORDER, "op %u: the address dump differs at %u (tree [%#" PRIx64 ", +%#" PRIx64 ") direct %d off %#" PRIx64
			    ", array [%#" PRIx64 ", +%#" PRIx64 ") direct %d off %#" PRIx64 ")", op, i, r->va, r->len, r->direct,
			    r->direct_off, m->va, m->len, m->direct, m->direct_off);
			return -1;
		}
		g_ser_t[i] = r->serial;
		g_ser_l[i] = m->serial;
	}
	if (i != L.n) {
		bad(K_ORDER, "op %u: the tree's walk gave %u records, the array has %u", op, i, L.n);
		return -1;
	}
	canon(g_ser_t, i, g_canon_t);
	canon(g_ser_l, i, g_canon_l);
	for (unsigned j = 0; j < i; j++)
		if (g_canon_t[j] != g_canon_l[j]) {
			bad(K_SERIAL, "op %u: the record at %#" PRIx64 " is in another map call than the array's (tree with "
			    "record %u, array with record %u)", op, g_sorted[j].va, g_canon_t[j], g_canon_l[j]);
			return -1;
		}
	/* the array's order: (birth, va) */
	unsigned k = 0;
	for (struct kmr_rec *r = kmr_first(&T); r; r = kmr_next(r))
		g_s[k++] = r;
	kmr_sort_birth(g_s, k);
	for (unsigned j = 0; j < k; j++)
		if (g_s[j]->va != L.m[j].va) {
			bad(K_ORDER, "op %u: the array's order differs at %u (tree %#" PRIx64 ", array %#" PRIx64 ")", op, j,
			    g_s[j]->va, L.m[j].va);
			return -1;
		}
	/* the rings: one per serial (its size the serial's count), every member of the same serial */
	memset(g_ser_l, 0, i * sizeof *g_ser_l);        /* reused: the records per serial, by canon index */
	for (unsigned j = 0; j < i; j++)
		g_ser_l[g_canon_t[j]]++;
	unsigned j = 0;
	for (struct kmr_rec *r = kmr_first(&T); r; r = kmr_next(r), j++) {
		unsigned size = 1;
		for (const struct kmr_rec *x = r->ring_next; x != r; x = x->ring_next, size++)
			if (x->serial != r->serial || x->ring_prev->ring_next != x || size > i) {
				bad(K_RING, "op %u: the ring of the record at %#" PRIx64 " holds one of serial %u (its own %u)", op,
				    r->va, x->serial, r->serial);
				return -1;
			}
		if (g_ser_l[g_canon_t[j]] != size) {
			bad(K_RING, "op %u: the record at %#" PRIx64 ": its ring holds %u, its serial %u records", op, r->va,
			    size, g_ser_l[g_canon_t[j]]);
			return -1;
		}
	}
	/* the views: offset order */
	unsigned nd = 0;
	for (unsigned j = 0; j < L.n; j++)
		if (L.m[j].direct)
			g_sorted[nd++] = L.m[j];
	qsort(g_sorted, nd, sizeof *g_sorted, ldv_cmp);
	unsigned dv = 0;
	for (struct kd_rb_node *n = kd_rb_first(&T.dv); n; n = kd_rb_next(n), dv++) {
		const struct kmr_rec *r = KMR_DV(n);
		if (dv >= nd || r->va != g_sorted[dv].va || r->direct_off != g_sorted[dv].direct_off) {
			bad(K_VIEW, "op %u: the view dump differs at %u (tree %#" PRIx64 " off %#" PRIx64 ")", op, dv, r->va,
			    r->direct_off);
			return -1;
		}
	}
	if (dv != nd) {
		bad(K_VIEW, "op %u: the view tree holds %u views, the array %u", op, dv, nd);
		return -1;
	}
	/* red-black and augments */
	const struct kd_rb_root *roots[2] = { &T.va, &T.dv };
	static const char *const names[2] = { "VA", "view" };
	for (int t = 0; t < 2; t++) {
		if (!roots[t]->node)
			continue;
		if (roots[t]->node->red) {
			bad(K_RB, "op %u: the %s tree's root is red", op, names[t]);
			return -1;
		}
		if (rb_check(roots[t]->node, NULL, names[t]) < 0) {
			printf("       (op %u)\n", op);
			return -1;
		}
	}
	aug_check(op);
	return 0;
}

/* ---- random arguments ---- */

static uint64_t rnd_pages(void)
{
	if (!rnd_below(1000))
		return 1 + rnd_below(1024);     /* up to 16 MiB: whole 2 MiB blocks inside one record */
	uint64_t r = rnd_below(100);
	if (r < 70)
		return 1 + rnd_below(4);
	if (r < 95)
		return 1 + rnd_below(16);
	return 1 + rnd_below(64);
}

static int rnd_rec(void) { return L.n ? (int)rnd_below(L.n) : -1; }

struct counts {
	unsigned map, map_refused, map_over, munmap, munmap_stop, release, release_stop, vram, vram_moved, prot, lookups;
	uint64_t removed, views;
};

static void diff_stop(void) { g_diff_stop = 1; }

static void op_map(unsigned op, struct counts *c)
{
	bool direct = rnd_below(100) < 70;
	unsigned n = direct ? 1 + (unsigned)rnd_below(4) : 1;
	uint64_t len[4], total = 0;
	for (unsigned p = 0; p < n; p++)
		total += len[p] = rnd_pages() * PAGE;
	uint64_t va = VA0 + rnd_below(VA_PAGES - total / PAGE) * PAGE;
	bool gpu = direct || rnd_below(2);
	uint64_t off;
	int i = rnd_rec();
	if (direct && i >= 0 && L.m[i].direct && rnd_below(100) < 30 && L.m[i].direct_off + total <= D_PAGES * PAGE)
		off = L.m[i].direct_off;                            /* another view of offsets already shown */
	else
		off = rnd_below(D_PAGES - total / PAGE) * PAGE;
	int prot = (int)rnd_below(0x40), type = (int)rnd_below(16);
	int fail_at = rnd_below(100) < 3 ? (int)rnd_below(n) : -1;
	bool over = kml_maps_overlap(&L, va, total), over_t = kmr_meets(&T, va, va + total);
	if (over != over_t) {
		bad(K_DIFF, "op %u: meets [%#" PRIx64 ", +%#" PRIx64 "): tree %d, array %d", op, va, total, over_t, over);
		diff_stop();
		return;
	}
	if (over) {
		if (rnd_below(2))
			return;                                     /* choose_va would place it elsewhere */
		/* a fixed map over records: what it covers is unmapped first (map_direct) */
		unsigned rt, rl;
		int st = t_munmap(va, va + total, &rt), sl = l_munmap(va, va + total, &rl);
		if (st != sl || rt != rl || memcmp(g_gone_t, g_gone_l, rt * sizeof *g_gone_t)) {
			bad(K_ORDER, "op %u: the unmap before a fixed map at %#" PRIx64 ": tree %d (%u), array %d (%u)", op, va, st,
			    rt, sl, rl);
			diff_stop();
			return;
		}
		if (st)
			return;
		c->map_over++;
	}
	int rt = t_map(va, len, n, direct, gpu, off, prot, type, fail_at);
	int rl = kml_map_call(&L, va, len, n, direct, gpu, off, prot, type, fail_at);
	if (rt != rl) {
		bad(K_DIFF, "op %u: map at %#" PRIx64 ": tree %d, array %d", op, va, rt, rl);
		diff_stop();
		return;
	}
	c->map++;
	c->map_refused += rt != 0;
}

/* a range around a random record, or any */
static void rnd_range(uint64_t *lo, uint64_t *hi)
{
	uint64_t r = rnd_below(100);
	int i = rnd_rec();
	if (i < 0)
		r = 99;
	const struct kml_map *m = i >= 0 ? &L.m[i] : NULL;
	uint64_t pages = m ? m->len / PAGE : 0;
	if (r < 30) {                                           /* a whole record */
		*lo = m->va, *hi = m->va + m->len;
	} else if (r < 50 && pages >= 3) {                      /* a hole in the middle */
		uint64_t p0 = 1 + rnd_below(pages - 2), p1 = p0 + 1 + rnd_below(pages - 1 - p0);
		*lo = m->va + p0 * PAGE, *hi = m->va + p1 * PAGE;
	} else if (r < 65 && pages >= 2) {                      /* only the low end cut */
		*lo = m->va + (1 + rnd_below(pages - 1)) * PAGE, *hi = m->va + m->len + rnd_below(8) * PAGE;
	} else if (r < 80 && pages >= 2) {                      /* only the high end cut */
		*lo = m->va - rnd_below(8) * PAGE, *hi = m->va + (1 + rnd_below(pages - 1)) * PAGE;
	} else if (r < 95 && m) {                               /* a run over several */
		*lo = m->va + rnd_below(pages) * PAGE, *hi = *lo + (1 + rnd_below(128)) * PAGE;
	} else {
		*lo = VA0 + rnd_below(VA_PAGES) * PAGE, *hi = *lo + (1 + rnd_below(256)) * PAGE;
	}
}

static void op_munmap(unsigned op, struct counts *c)
{
	uint64_t lo, hi;
	rnd_range(&lo, &hi);
	unsigned rt, rl;
	int st = t_munmap(lo, hi, &rt), sl = l_munmap(lo, hi, &rl);
	if (st != sl || rt != rl) {
		bad(K_DIFF, "op %u: unmap [%#" PRIx64 ", %#" PRIx64 "): tree %d (%u removed), array %d (%u)", op, lo, hi, st, rt,
		    sl, rl);
		diff_stop();
		return;
	}
	if (memcmp(g_gone_t, g_gone_l, rt * sizeof *g_gone_t)) {
		bad(K_ORDER, "op %u: unmap [%#" PRIx64 ", %#" PRIx64 "): the %u records removed in another order", op, lo, hi, rt);
		diff_stop();
		return;
	}
	c->munmap++;
	c->munmap_stop += st != 0;
	c->removed += rt;
}

static void op_release(unsigned op, struct counts *c)
{
	uint64_t lo, hi, r = rnd_below(100);
	int i = rnd_rec();
	if (i >= 0 && L.m[i].direct && r < 80) {
		const struct kml_map *m = &L.m[i];
		uint64_t pages = m->len / PAGE, p0 = rnd_below(pages), p1 = p0 + 1 + rnd_below(pages - p0);
		if (r < 30)
			lo = m->direct_off, hi = m->direct_off + m->len;
		else if (r < 60)
			lo = m->direct_off + p0 * PAGE, hi = m->direct_off + p1 * PAGE;
		else
			lo = m->direct_off - (m->direct_off >= 4 * PAGE ? rnd_below(4) : 0) * PAGE,
			hi = m->direct_off + m->len + rnd_below(32) * PAGE;
	} else {
		lo = rnd_below(D_PAGES) * PAGE, hi = lo + (1 + rnd_below(64)) * PAGE;
	}
	unsigned vt, vl;
	int st = t_release(lo, hi, &vt), sl = l_release(lo, hi, &vl);
	if (st != sl || vt != vl) {
		bad(K_VIEW, "op %u: release [%#" PRIx64 ", %#" PRIx64 "): tree %d (%u views), array %d (%u)", op, lo, hi, st, vt,
		    sl, vl);
		diff_stop();
		return;
	}
	if (memcmp(g_gone_t, g_gone_l, vt * sizeof *g_gone_t)) {
		bad(K_ORDER, "op %u: release [%#" PRIx64 ", %#" PRIx64 "): the %u views removed in another order", op, lo, hi, vt);
		diff_stop();
		return;
	}
	c->release++;
	c->release_stop += st != 0;
	c->views += vt;
}

static void op_to_vram(unsigned op, struct counts *c)
{
	int i = rnd_rec();
	if (i < 0)
		return;
	const struct kml_map *m = &L.m[i];
	uint64_t va = m->va, len = m->len;
	if (rnd_below(2))
		len += rnd_below(8) * PAGE;                         /* may run into the next record, or past it */
	unsigned vt, vl;
	int st = t_to_vram(va, len, &vt), sl = l_to_vram(va, len, &vl);
	if (st != sl || vt != vl) {
		bad(K_VIEW, "op %u: display move of [%#" PRIx64 ", +%#" PRIx64 "): tree %d (%u views), array %d (%u)", op, va, len,
		    st, vt, sl, vl);
		diff_stop();
		return;
	}
	c->vram++;
	c->vram_moved += st == 0;
}

static void op_prot(unsigned op, struct counts *c)
{
	uint64_t lo, hi;
	rnd_range(&lo, &hi);
	int prot = (int)rnd_below(0x40);
	if (rnd_below(2)) {
		unsigned ut, pt, ul, pl;
		t_mprotect(lo, hi, prot, &ut, &pt);
		kml_mprotect(&L, lo, hi, prot, &ul, &pl);
		if (ut != ul || pt != pl) {
			bad(K_DIFF, "op %u: mprotect [%#" PRIx64 ", %#" PRIx64 "): tree %u updated %u partial, array %u %u", op, lo, hi,
			    ut, pt, ul, pl);
			diff_stop();
		}
	} else {
		t_mtype(lo, hi, prot & 15);
		kml_mtype(&L, lo, hi, prot & 15);
	}
	c->prot++;
}

static int va_list_cmp(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

/* the lookups, on every operation */
static void op_lookups(unsigned op, struct counts *c)
{
	int i = rnd_rec();
	uint64_t r = rnd_below(100), a;
	if (i >= 0 && r < 50)
		a = L.m[i].va + rnd_below(L.m[i].len);
	else if (i >= 0 && r < 70)
		a = rnd_below(2) ? L.m[i].va : L.m[i].va + L.m[i].len;     /* its edges */
	else if (i >= 0 && r < 75)
		a = L.m[i].va - 1;
	else
		a = VA0 + rnd_below(VA_PAGES * PAGE);
	/* the record holding a */
	const struct kmr_rec *ht = kmr_holding(&T, a);
	const struct kml_map *hl = kml_scan_at(&L, a);
	if ((ht ? ht->va : 0) != (hl ? hl->va : 0)) {
		bad(K_DIFF, "op %u: the record holding %#" PRIx64 ": tree %#" PRIx64 ", array %#" PRIx64, op, a, ht ? ht->va : 0,
		    hl ? hl->va : 0);
		diff_stop();
		return;
	}
	if (!(op & 255)) {                                      /* the old index (rebuilt by a miss: O(n log n)) */
		const struct kml_map *hx = kml_map_at(&L, a);
		if ((hx ? hx->va : 0) != (hl ? hl->va : 0)) {
			bad(K_DIFF, "op %u: the old index at %#" PRIx64 ": %#" PRIx64 ", its scan %#" PRIx64, op, a, hx ? hx->va : 0,
			    hl ? hl->va : 0);
			diff_stop();
			return;
		}
	}
	/* VirtualQuery */
	int flags = (int)rnd_below(2);
	uint64_t st = 0, et = 0, sl = 0, el = 0;
	const struct kmr_rec *qt = t_vq(a, flags, &st, &et);
	const struct kml_map *ql = kml_vq(&L, a, flags, &sl, &el);
	if ((qt ? qt->va : 0) != (ql ? ql->va : 0)) {
		bad(K_DIFF, "op %u: VirtualQuery %#" PRIx64 " flags %d: tree %#" PRIx64 ", array %#" PRIx64, op, a, flags,
		    qt ? qt->va : 0, ql ? ql->va : 0);
		diff_stop();
		return;
	}
	if (qt && (st != sl || et != el)) {
		bad(K_SERIAL, "op %u: VirtualQuery %#" PRIx64 ": the call's extent [%#" PRIx64 ", %#" PRIx64 ") in the tree, [%#"
		    PRIx64 ", %#" PRIx64 ") in the array", op, a, st, et, sl, el);
		diff_stop();
		return;
	}
	/* whether a range meets a record; inside_maps */
	uint64_t len = (1 + rnd_below(32)) * PAGE, lo = a & ~(PAGE - 1);
	bool mt = kmr_meets(&T, lo, lo + len), ml = kml_maps_overlap(&L, lo, len);
	bool it = t_inside(lo, len), il = kml_inside_maps(&L, lo, len);
	if (mt != ml || it != il) {
		bad(K_DIFF, "op %u: [%#" PRIx64 ", +%#" PRIx64 "): meets tree %d array %d, inside tree %d array %d", op, lo, len,
		    mt, ml, it, il);
		diff_stop();
		return;
	}
	/* the views of an offset range */
	uint64_t olo, ohi;
	if (i >= 0 && L.m[i].direct && rnd_below(2))
		olo = L.m[i].direct_off + rnd_below(L.m[i].len / PAGE) * PAGE;
	else
		olo = rnd_below(D_PAGES) * PAGE;
	ohi = olo + (1 + rnd_below(16)) * PAGE;
	unsigned kt = kmr_collect_views(&T, olo, ohi, g_s), kl = 0;
	for (unsigned j = 0; j < kt; j++)
		g_gone_t[j] = g_s[j]->va;
	for (unsigned j = 0; j < L.n; j++)
		if (L.m[j].direct && L.m[j].direct_off < ohi && olo < L.m[j].direct_off + L.m[j].len)
			g_gone_l[kl++] = L.m[j].va;
	qsort(g_gone_t, kt, sizeof *g_gone_t, va_list_cmp);
	qsort(g_gone_l, kl, sizeof *g_gone_l, va_list_cmp);
	if (kt != kl || memcmp(g_gone_t, g_gone_l, kt * sizeof *g_gone_t)) {
		bad(K_VIEW, "op %u: the views of [%#" PRIx64 ", %#" PRIx64 "): tree %u, array %u", op, olo, ohi, kt, kl);
		diff_stop();
		return;
	}
	if (!(op & 63) && t_pt_used() != kml_pt_used(&L)) {
		bad(K_DIFF, "op %u: page-table blocks (each 2 MiB once): tree %" PRIu64 ", array %" PRIu64, op, t_pt_used(), kml_pt_used(&L));
		diff_stop();
		return;
	}
	if (!(op & 63) && t_pt_used() != kmr_blocks_touched(&T, KMR_BLOCK)) {
		bad(K_DIFF, "op %u: page-table blocks: the running count %" PRIu64 ", the tree's walk %" PRIu64, op, t_pt_used(),
		    kmr_blocks_touched(&T, KMR_BLOCK));
		diff_stop();
		return;
	}
	c->lookups++;
}

static void random_run(const char *name, unsigned ops, unsigned cap, const unsigned targets[4])
{
	tables_reset(cap);
	struct counts c = { 0 };
	unsigned maxn = 0, maxh = 0, checks0 = g_checks;
	for (unsigned op = 0; op < ops; op++) {
		unsigned target = targets[op / ((ops + 3) / 4)];
		bool grow = L.n < target;
		uint64_t r = rnd_below(100);
		if (r < (grow ? 50u : 15u))
			op_map(op, &c);
		else if (r < 75)
			op_munmap(op, &c);
		else if (r < 90)
			op_release(op, &c);
		else if (r < 92)
			op_to_vram(op, &c);
		else
			op_prot(op, &c);
		if (!g_diff_stop)
			op_lookups(op, &c);
		if (L.n > maxn)
			maxn = L.n;
		if (g_diff_stop) {
			printf("[kd_maps] %s: stopped at op %u (the two sides differ from here)\n", name, op);
			aug_check(op);  /* a stale augment can be made and met in one op, before its full check */
			return;
		}
		if (op < 2000 || op % 1000 == 999) {
			int h = tree_height(T.va.node);
			if ((unsigned)h > maxh)
				maxh = (unsigned)h;
			if (full_check(op) < 0) {
				printf("[kd_maps] %s: stopped at op %u (the full check)\n", name, op);
				return;
			}
		}
		if (g_bad > 200) {
			printf("[kd_maps] stopped after 200 [bad] lines\n");
			return;
		}
	}
	printf("[kd_maps] %s: %u ops (seed xorshift64* %#" PRIx64 "): %u map calls (%u refused and undone, %u over records), "
	       "%u unmaps (%u stops, %" PRIu64 " records removed), %u releases (%u stops, %" PRIu64 " views removed), %u "
	       "display moves (%u made), %u mprotect / Mtypeprotect, %u lookup rounds; live up to %u, VA tree height up to "
	       "%u; %u full checks; every result identical\n", name, ops, (uint64_t)0x9E3779B97F4A7C15ull, c.map,
	       c.map_refused, c.map_over, c.munmap, c.munmap_stop, c.removed, c.release, c.release_stop, c.views, c.vram,
	       c.vram_moved, c.prot, c.lookups, maxn, maxh, g_checks - checks0);
}

static void random_ops(void)
{
	random_run("random", g_ops, CAP, (const unsigned[]){ 10000, 500, 10000, 0 });
	if (g_diff_stop || g_bad_kind[K_ORDER] || g_bad_kind[K_RB])
		return;
	random_run("table of 64", g_ops < RANDOM_OPS ? 4000 : 20000, 64, (const unsigned[]){ 64, 64, 64, 64 });
}

/* ---- 2: cost by visits, the trees alone ---- */
struct cost {
	uint64_t lookup, meet, view, cut;
};

/* one direct map call of 1-4 pieces at a free address (the tree side only) */
static void cost_map(uint64_t span)
{
	unsigned n = 1 + (unsigned)rnd_below(4);
	uint64_t len[4], total = 0;
	for (unsigned p = 0; p < n; p++)
		total += len[p] = (1 + rnd_below(4)) * PAGE;
	uint64_t va = VA0 + rnd_below(span / PAGE - total / PAGE) * PAGE;
	if (kmr_meets(&T, va, va + total))
		return;
	(void)t_map(va, len, n, true, true, rnd_below(D_PAGES - total / PAGE) * PAGE, 0, 0, -1);
}

static struct cost cost_run(unsigned n)
{
	struct cost c = { 0 };
	tables_reset(CAP);
	uint64_t span = (uint64_t)n * 40 * PAGE;    /* about 25% of the addresses mapped */
	while (T.n < n)
		cost_map(span);
	unsigned ops = g_ops < RANDOM_OPS ? 20000 : 200000;
	for (unsigned op = 0; op < ops; op++) {
		uint64_t a = VA0 + rnd_below(span);
		g_visits = 0;
		(void)kmr_holding(&T, a);
		if (g_visits > c.lookup)
			c.lookup = g_visits;
		g_visits = 0;
		(void)kmr_meets(&T, a & ~(PAGE - 1), (a & ~(PAGE - 1)) + (1 + rnd_below(8)) * PAGE);
		if (g_visits > c.meet)
			c.meet = g_visits;
		uint64_t o = rnd_below(D_PAGES) * PAGE;
		g_visits = 0;
		(void)kmr_dv_first(&T, o, o + PAGE);
		if (g_visits > c.view)
			c.view = g_visits;
		/* a cut of the record holding a page boundary inside it (the crossing lookup, the cut: two
		 * inserts, the augment walks, the ring's split), then the churn back to n */
		const struct kmr_rec *h = kmr_holding(&T, a);
		uint64_t at = a & ~(PAGE - 1);
		if (h && h->va < at && T.n < T.cap) {
			g_visits = 0;
			unsigned k = kmr_collect_crossing(&T, at, g_s);
			for (unsigned i = 0; i < k; i++)
				kmr_cut(&T, g_s[i], at, true, &g_tserial);
			if (g_visits > c.cut)
				c.cut = g_visits;
		}
		while (T.n >= n) {
			struct kmr_rec *x = kmr_holding(&T, VA0 + rnd_below(span));
			if (x)
				kmr_remove(&T, x);
		}
		while (T.n < n)
			cost_map(span);
	}
	printf("[kd_maps] cost at n = %u (VA tree height %d, view tree height %d): worst visits lookup %" PRIu64
	       ", meets %" PRIu64 ", view query %" PRIu64 ", cut %" PRIu64 "\n", n, tree_height(T.va.node),
	       tree_height(T.dv.node), c.lookup, c.meet, c.view, c.cut);
	return c;
}

/* The bounds: COST_C log2 n per tree walk the call makes (test_rbtree's empirical constant). A
 * lookup, a meets query and a view query: one descent each, 1 x. A cut: the crossing lookup (a
 * descent and the next record), two inserts with their fixups and the augment walks of both trees,
 * the ring's split: 6 x. The ratio check (below 2 from 1k to 16k) catches O(n) (16 times). */
static void cost_check(void)
{
	unsigned ns[2] = { 1000, 16000 };
	static const char *const what[4] = { "lookup", "meets", "view query", "cut" };
	static const double mult[4] = { 1, 1, 1, 6 };
	struct cost c[2];
	for (int k = 0; k < 2; k++) {
		c[k] = cost_run(ns[k]);
		uint64_t w[4] = { c[k].lookup, c[k].meet, c[k].view, c[k].cut };
		for (int j = 0; j < 4; j++) {
			double bound = mult[j] * COST_C * log2(ns[k]);
			if ((double)w[j] > bound)
				bad(K_COST, "n = %u: worst %s visits %" PRIu64 " above %.0f (%.0f x %.0f log2 n)", ns[k], what[j], w[j],
				    bound, mult[j], COST_C);
		}
	}
	uint64_t a[4] = { c[0].lookup, c[0].meet, c[0].view, c[0].cut }, b[4] = { c[1].lookup, c[1].meet, c[1].view, c[1].cut };
	for (int j = 0; j < 4; j++) {
		double ratio = a[j] ? (double)b[j] / a[j] : 1e9;
		printf("[kd_maps] cost ratio 16k / 1k, %s: %.2f\n", what[j], ratio);
		if (ratio >= 2.0)
			bad(K_COST, "worst %s visits grew %.2f times from n = 1,000 to 16,000 (limit 2)", what[j], ratio);
	}
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && atoi(argv[1]) >= 4000)
		g_ops = (unsigned)atoi(argv[1]);
	printf("[kd_maps] a record %zu bytes here (kernel_direct.c's carries its own fields too), an array entry %zu\n",
	       sizeof(struct kmr_rec), sizeof(struct kml_map));
	random_ops();
	if (!g_bad_kind[K_ORDER] && !g_bad_kind[K_RB] && !g_diff_stop)
		cost_check();
	for (int k = 0; k < K_N; k++)
		if (g_bad_kind[k])
			printf("[kd_maps] %u [bad] %s\n", g_bad_kind[k], g_kind_name[k]);
	printf("[kd_maps] %s\n", g_bad ? "FAILED" : "all checks passed");
	return g_bad ? 1 : 0;
}
