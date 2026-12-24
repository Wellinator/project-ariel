// SPDX-License-Identifier: MIT
/*
 * Project Ariel - TEST ONLY: kernel_direct.c's mapping records as they were before S4 (the array
 * g_maps in the order of its appends, a cut's upper part inserted right after the lower one, and
 * the qsorted index g_by_va for map_at; kernel_direct.c at the 2026-12-03 commit), kept as the reference that
 * system/test_kd_maps.c compares the trees (kd_maps.h) with. Never built into ariel-run.
 *
 * Each function is the old code's record-side part, verbatim but for the names (g_maps / g_nmaps
 * became t->m / t->n, g_serial t->serial, g_by_va t->key); what the old code did to the host, libdrm
 * and the GPU VM around it is the caller's (kernel_direct.c), and the stops (munmap_stop) are a
 * return of -1 before anything changes, decided by the test's wrapper for both sides. The fields
 * the record side does not read (the BO, its offset, libdrm's handle, the cut flag) are reduced to
 * 'gpu' (the old m->bo != NULL) and 'moved' (the display move's remap).
 *
 * Old line numbers (kernel_direct.c at the 2026-12-03 commit): kml_index_rebuild / kml_index_find / kml_map_at
 * 516-562, kml_cut_map_ex 995-1026 (the record part), kml_cut_maps 1031-1039, kml_release_views
 * 1096-1115, kml_maps_overlap 1182-1188, kml_append 1256-1277 (map_piece's record), kml_map_call
 * 1389-1415 (map_direct's pieces, serial and undo), kml_remove_inside 1931-1950 and 2024-2043
 * (reserve_over's and munmap_locked's removal), kml_vq 2185-2210 (sceKernelVirtualQuery),
 * kml_inside_maps 2249-2262, kml_mprotect 2291-2300, kml_to_vram 2414-2427 and 2504-2527,
 * kml_mtype 2614-2616, kml_busy 1323-1324 (choose_va's list). kml_pt_used is not the old code: it
 * counts each 2 MiB block once (research/clean-room/kernel_direct.md, decision 1; written anew).
 */
#ifndef ARIEL_KD_MAPS_LINEAR_H
#define ARIEL_KD_MAPS_LINEAR_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct kml_map {
	uint64_t va, len;
	bool gpu;                   /* the old m->bo != NULL */
	unsigned serial;
	int ps5_prot, type;
	bool direct;
	bool moved;                 /* remapped by the display move (the old bo / bo_off / cut = false) */
	uint64_t direct_off;
};

struct kml_key {
	uint64_t va, end;
	unsigned idx;
};

struct kml_table {
	struct kml_map *m;
	unsigned n, cap;
	unsigned serial;
	struct kml_key *key;        /* cap entries */
	unsigned nkey;
};

/* ---- map_at and its index ---- */

static int kml_key_cmp(const void *a, const void *b)
{
	const struct kml_key *x = a, *y = b;
	return x->va < y->va ? -1 : x->va > y->va;
}

static inline void kml_index_rebuild(struct kml_table *t)
{
	for (unsigned i = 0; i < t->n; i++)
		t->key[i] = (struct kml_key){ t->m[i].va, t->m[i].va + t->m[i].len, i };
	t->nkey = t->n;
	qsort(t->key, t->nkey, sizeof *t->key, kml_key_cmp);
}

static inline struct kml_map *kml_index_find(struct kml_table *t, uint64_t at)
{
	unsigned lo = 0, hi = t->nkey;
	while (lo < hi) {
		unsigned mid = lo + (hi - lo) / 2;
		if (t->key[mid].va <= at)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (!lo || at >= t->key[lo - 1].end)
		return NULL;
	unsigned i = t->key[lo - 1].idx;
	if (i < t->n && at >= t->m[i].va && at < t->m[i].va + t->m[i].len)
		return &t->m[i];
	return NULL;
}

static inline struct kml_map *kml_map_at(struct kml_table *t, uint64_t at)
{
	struct kml_map *m = kml_index_find(t, at);
	if (m)
		return m;
	kml_index_rebuild(t);
	return kml_index_find(t, at);
}

/* the scan the index stands for (the record holding at, the first in the array) */
static inline struct kml_map *kml_scan_at(struct kml_table *t, uint64_t at)
{
	for (unsigned i = 0; i < t->n; i++)
		if (at >= t->m[i].va && at < t->m[i].va + t->m[i].len)
			return &t->m[i];
	return NULL;
}

/* ---- map_piece's record and map_direct's pieces ---- */

/* map_piece's record: the next entry of the array (the caller checked t->n < t->cap) */
static inline struct kml_map *kml_append(struct kml_table *t, uint64_t va, uint64_t len, bool gpu)
{
	struct kml_map *m = &t->m[t->n];
	memset(m, 0, sizeof *m);
	m->va = va, m->len = len, m->gpu = gpu;
	t->n++;
	return m;
}

/* map_direct's pieces at va (n pieces of len[i], back to back), its undo when piece fail_at is
 * refused (the table full at it, or the host's refusal: fail_at < 0 none), then its record loop
 * (serial, protection, direct, offset, type); 0, or -1 undone. A flexible map (map_flexible_aligned:
 * one record, its own serial) is the same with n 1 and direct false. */
static inline int kml_map_call(struct kml_table *t, uint64_t va, const uint64_t *len, unsigned n, bool direct,
			       bool gpu, uint64_t off, int prot, int type, int fail_at)
{
	unsigned first = t->n, serial = ++t->serial;
	uint64_t done = 0;
	for (unsigned p = 0; p < n; done += len[p], p++) {
		if ((int)p == fail_at || t->n == t->cap) {
			while (t->n > first)
				--t->n;
			return -1;
		}
		kml_append(t, va + done, len[p], gpu);
	}
	for (unsigned i = first; i < t->n; i++) {
		struct kml_map *m = &t->m[i];
		m->serial = serial, m->ps5_prot = prot, m->direct = direct, m->direct_off = direct ? off + (m->va - va) : 0;
		m->type = type;
	}
	return 0;
}

/* ---- cut ---- */

/* the record part of cut_map_ex (its stops are the caller's) */
static inline void kml_cut_map_ex(struct kml_table *t, unsigned i, uint64_t at, bool new_serial)
{
	struct kml_map *m = &t->m[i];
	memmove(m + 2, m + 1, (t->n - i - 1) * sizeof *m);
	t->n++;
	m[1] = m[0];
	uint64_t head = at - m->va;
	m[0].len = head;
	m[1].va = at, m[1].len -= head, m[1].direct_off += head;
	if (!new_serial)
		return;
	unsigned old = m->serial, serial = ++t->serial;
	for (unsigned k = 0; k < t->n; k++)
		if (t->m[k].serial == old && t->m[k].va >= at)
			t->m[k].serial = serial;
}

static inline void kml_cut_maps(struct kml_table *t, uint64_t va, uint64_t end)
{
	for (unsigned i = 0; i < t->n; i++) {
		if (t->m[i].va < va && va < t->m[i].va + t->m[i].len)
			kml_cut_map_ex(t, i, va, true);
		if (t->m[i].va < end && end < t->m[i].va + t->m[i].len)
			kml_cut_map_ex(t, i, end, true);
	}
}

/* ---- removals: the removed records' addresses in the order the old loop removed them ---- */

static inline unsigned kml_remove_inside(struct kml_table *t, uint64_t va, uint64_t end, uint64_t *gone)
{
	unsigned removed = 0;
	for (unsigned i = 0; i < t->n;) {
		struct kml_map *m = &t->m[i];
		if (!(m->va >= va && m->va + m->len <= end)) {
			i++;
			continue;
		}
		gone[removed] = m->va;
		memmove(m, m + 1, (t->n - i - 1) * sizeof *m);
		t->n--;
		removed++;
	}
	return removed;
}

/* release_direct's views of [lo, hi) */
static inline unsigned kml_release_views(struct kml_table *t, uint64_t lo, uint64_t hi, uint64_t *gone)
{
	unsigned views = 0;
	for (unsigned k = 0; k < t->n;) {
		struct kml_map *m = &t->m[k];
		if (!m->direct || m->direct_off >= hi || m->direct_off + m->len <= lo) {
			k++;
			continue;
		}
		if (m->direct_off < lo) {
			kml_cut_map_ex(t, k, m->va + (lo - m->direct_off), true);
			k++;
			continue;
		}
		if (m->direct_off + m->len > hi)
			kml_cut_map_ex(t, k, m->va + (hi - m->direct_off), true);
		gone[views] = m->va;
		memmove(m, m + 1, (t->n - k - 1) * sizeof *m);
		t->n--;
		views++;
	}
	return views;
}

/* ---- queries ---- */

static inline bool kml_maps_overlap(const struct kml_table *t, uint64_t va, uint64_t len)
{
	for (unsigned i = 0; i < t->n; i++)
		if (va < t->m[i].va + t->m[i].len && t->m[i].va < va + len)
			return true;
	return false;
}

/* sceKernelVirtualQuery's record side: the record and the call's extent, or NULL */
static inline const struct kml_map *kml_vq(const struct kml_table *t, uint64_t a, int flags, uint64_t *s_out,
					   uint64_t *e_out)
{
	const struct kml_map *best = NULL;
	for (unsigned i = 0; i < t->n; i++) {
		const struct kml_map *m = &t->m[i];
		if (a >= m->va && a < m->va + m->len) {
			best = m;
			break;
		}
		if ((flags & 1) && m->va > a && (!best || m->va < best->va))
			best = m;
	}
	if (best) {
		uint64_t start = best->va, end = best->va + best->len;
		for (unsigned i = 0; i < t->n; i++)
			if (t->m[i].serial == best->serial) {
				if (t->m[i].va < start)
					start = t->m[i].va;
				if (t->m[i].va + t->m[i].len > end)
					end = t->m[i].va + t->m[i].len;
			}
		*s_out = start, *e_out = end;
	}
	return best;
}

static inline bool kml_inside_maps(const struct kml_table *t, uint64_t va, uint64_t len)
{
	uint64_t at = va;
	while (at < va + len) {
		unsigned i;
		for (i = 0; i < t->n; i++)
			if (at >= t->m[i].va && at < t->m[i].va + t->m[i].len)
				break;
		if (i == t->n)
			return false;
		at = t->m[i].va + t->m[i].len;
	}
	return true;
}

static inline void kml_mprotect(struct kml_table *t, uint64_t lo, uint64_t hi, int prot, unsigned *updated_out,
				unsigned *partial_out)
{
	unsigned updated = 0, partial = 0;
	for (unsigned i = 0; i < t->n; i++) {
		struct kml_map *m = &t->m[i];
		if (m->va >= lo && m->va + m->len <= hi) {
			m->ps5_prot = prot;
			updated++;
		} else if (m->va < hi && lo < m->va + m->len) {
			partial++;
		}
	}
	*updated_out = updated, *partial_out = partial;
}

static inline void kml_mtype(struct kml_table *t, uint64_t lo, uint64_t hi, int type)
{
	for (unsigned i = 0; i < t->n; i++)
		if (t->m[i].va >= lo && t->m[i].va + t->m[i].len <= hi)
			t->m[i].type = type;
}

/* sceKernelGetPageTableStats' count, not the old code's: the 2 MiB blocks the records touch, each
 * counted once (research/clean-room/kernel_direct.md, decision 1). The array is in append order, so
 * this reference sorts each record's [first, last] block and merges the runs: another way than the
 * tree's single ordered walk (kd_maps.h kmr_blocks_touched) */
struct kml_blocks { uint64_t lo, hi; };
static int kml_blocks_cmp(const void *a, const void *b)
{
	const struct kml_blocks *x = a, *y = b;
	return x->lo < y->lo ? -1 : x->lo > y->lo;
}
static inline uint64_t kml_pt_used(const struct kml_table *t)
{
	const uint64_t g = 2ull << 20;
	struct kml_blocks *b = malloc((t->n ? t->n : 1) * sizeof *b);
	unsigned k = 0;
	for (unsigned i = 0; i < t->n; i++)
		if (t->m[i].len)
			b[k++] = (struct kml_blocks){ t->m[i].va / g, (t->m[i].va + t->m[i].len - 1) / g };
	qsort(b, k, sizeof *b, kml_blocks_cmp);
	uint64_t used = 0;
	for (unsigned i = 0; i < k;) {
		uint64_t lo = b[i].lo, hi = b[i].hi;
		for (i++; i < k && b[i].lo <= hi; i++)
			if (b[i].hi > hi)
				hi = b[i].hi;
		used += hi - lo + 1;
	}
	free(b);
	return used;
}

/* ---- the display move (ariel_direct_to_vram) ---- */

/* its first loop: the direct offsets behind [va, va + len); 0 with them, -1 */
static inline int kml_to_vram_range(const struct kml_table *t, uint64_t va, uint64_t len, uint64_t *lo_out,
				    uint64_t *hi_out)
{
	uint64_t at = va, o_lo = 0, o_hi = 0;
	while (at < va + len) {
		const struct kml_map *m = NULL;
		for (unsigned i = 0; i < t->n && !m; i++)
			if (t->m[i].direct && t->m[i].gpu && at >= t->m[i].va && at < t->m[i].va + t->m[i].len)
				m = &t->m[i];
		uint64_t o = m ? m->direct_off + (at - m->va) : 0;
		if (!m || (at != va && o != o_hi))
			return -1;
		if (at == va)
			o_lo = o;
		uint64_t end = m->va + m->len < va + len ? m->va + m->len : va + len;
		o_hi = o + (end - at);
		at = end;
	}
	*lo_out = o_lo, *hi_out = o_hi;
	return 0;
}

/* its cuts and remap of the views of [lo, hi); the views remapped */
static inline unsigned kml_to_vram(struct kml_table *t, uint64_t lo, uint64_t hi)
{
	for (unsigned i = 0; i < t->n; i++) {
		const struct kml_map *m = &t->m[i];
		if (!m->direct)
			continue;
		uint64_t s0 = m->direct_off, s1 = s0 + m->len;
		if (s0 < lo && lo < s1)
			kml_cut_map_ex(t, i, m->va + (lo - s0), false);
		else if (s0 < hi && hi < s1)
			kml_cut_map_ex(t, i, m->va + (hi - s0), false);
	}
	unsigned views = 0;
	for (unsigned i = 0; i < t->n; i++) {
		struct kml_map *v = &t->m[i];
		if (!v->direct || !v->gpu || v->direct_off < lo || v->direct_off + v->len > hi)
			continue;
		v->moved = true;
		views++;
	}
	return views;
}

#endif
