// SPDX-License-Identifier: MIT
/*
 * Project Ariel - TEST ONLY: kernel_direct.c's table of direct-memory allocations as it was before
 * S3 (a sorted array, linear scans; kernel_direct.c at the 2026-12-03 commit), kept as the reference that
 * system/test_kd_blocks.c compares the tree (kd_blocks.h) with. Never built into ariel-run.
 *
 * Each function is the old code's block-side part, verbatim but for the names: g_blocks / g_nblocks
 * became t->b / t->n, the SCE codes became -1, and the functions return what their callers used.
 * Its known defects are kept with it (the overflow in kdl_fit: len 0xFFFFFFFFFFFFC000 wraps
 * cand + len, a huge alignment wraps align_up to 0): the test does not drive it there.
 *
 * Old line numbers (kernel_direct.c at the 2026-12-03 commit): kdl_fit 846-862 (alloc_direct's first fit),
 * kdl_insert_at 876-879, kdl_query 934-941 (sceKernelDirectMemoryQuery), kdl_covered 1108-1111
 * (release_direct, checked) and 1388-1390 (map_direct, the same loop), kdl_cuts 1116-1120,
 * kdl_block_cut 1050-1063, kdl_remove 1145-1154, kdl_overlaps 1172-1173 (the overlay loop),
 * kdl_type_at 1450-1452 (map_direct's type per record), kdl_available 2514-2527
 * (sceKernelAvailableDirectMemorySize).
 */
#ifndef ARIEL_KD_LINEAR_H
#define ARIEL_KD_LINEAR_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

struct kdl_block {
	uint64_t off, len;
	int type;
};

struct kdl_table {
	struct kdl_block *b;
	unsigned n, cap;
};

static inline uint64_t kdl_align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

/* 0 with *out and the insert index, or -1 (EAGAIN) */
static inline int kdl_fit(const struct kdl_table *t, int64_t start, uint64_t lim, size_t len, uint64_t a,
			  uint64_t *out, unsigned *at)
{
	uint64_t cand = kdl_align_up((uint64_t)start, a);
	/* first fit: g_blocks is kept sorted by offset */
	unsigned i = 0;
	for (;;) {
		while (i < t->n && t->b[i].off + t->b[i].len <= cand)
			i++;
		if (cand + len > lim)
			return -1;
		if (i < t->n && t->b[i].off < cand + len) {
			cand = kdl_align_up(t->b[i].off + t->b[i].len, a);
			continue;
		}
		break;
	}
	*out = cand;
	*at = i;
	return 0;
}

static inline void kdl_insert_at(struct kdl_table *t, unsigned i, uint64_t cand, size_t len, int type)
{
	memmove(&t->b[i + 1], &t->b[i], (t->n - i) * sizeof *t->b);
	struct kdl_block *b = &t->b[i];
	b->off = cand, b->len = len, b->type = type;
	t->n++;
}

static inline const struct kdl_block *kdl_query(const struct kdl_table *t, int64_t offset, int flags)
{
	const struct kdl_block *hit = NULL;
	for (unsigned i = 0; i < t->n && !hit; i++) {      /* g_blocks is sorted by offset */
		const struct kdl_block *b = &t->b[i];
		if ((uint64_t)offset >= b->off && (uint64_t)offset < b->off + b->len)
			hit = b;
		else if ((flags & 1) && b->off > (uint64_t)offset)
			hit = b;
	}
	return hit;
}

static inline uint64_t kdl_covered(const struct kdl_table *t, uint64_t lo, uint64_t hi)
{
	uint64_t at = lo;
	for (unsigned i = 0; i < t->n && at < hi; i++)       /* sorted by offset */
		if (t->b[i].off <= at && t->b[i].off + t->b[i].len > at)
			at = t->b[i].off + t->b[i].len;
	return at;
}

static inline unsigned kdl_cuts(const struct kdl_table *t, uint64_t lo, uint64_t hi)
{
	unsigned cuts = 0;
	for (unsigned i = 0; i < t->n; i++) {
		const struct kdl_block *b = &t->b[i];
		cuts += (b->off < lo && lo < b->off + b->len) + (b->off < hi && hi < b->off + b->len);
	}
	return cuts;
}

/* the block holding the offset 'at' inside it becomes two */
static inline void kdl_block_cut(struct kdl_table *t, uint64_t at)
{
	for (unsigned i = 0; i < t->n; i++) {
		struct kdl_block *b = &t->b[i];
		if (b->off < at && at < b->off + b->len) {
			memmove(b + 2, b + 1, (t->n - i - 1) * sizeof *b);
			t->n++;
			b[1] = b[0];
			b[1].off = at, b[1].len = b->off + b->len - at;
			b->len = at - b->off;
			return;
		}
	}
}

static inline unsigned kdl_remove(struct kdl_table *t, uint64_t lo, uint64_t hi)
{
	unsigned blocks = 0;
	for (unsigned i = 0; i < t->n;) {
		struct kdl_block *b = &t->b[i];
		if (!(b->off >= lo && b->off + b->len <= hi)) {
			i++;
			continue;
		}
		memmove(b, b + 1, (t->n - i - 1) * sizeof *b);
		t->n--;
		blocks++;
	}
	return blocks;
}

static inline bool kdl_overlaps(const struct kdl_table *t, uint64_t lo, uint64_t hi)
{
	bool used = false;
	for (unsigned k = 0; k < t->n && !used; k++)
		used = t->b[k].off < hi && lo < t->b[k].off + t->b[k].len;
	return used;
}

/* the type of the block holding at, or -1 when none (the old loop left the record's type as it was) */
static inline int kdl_type_at(const struct kdl_table *t, uint64_t at)
{
	int type = -1;
	for (unsigned k = 0; k < t->n; k++)    /* the type of the allocation at the record's start */
		if (t->b[k].off <= at && at < t->b[k].off + t->b[k].len)
			type = t->b[k].type;
	return type;
}

static inline void kdl_available(const struct kdl_table *t, int64_t start, int64_t lim, uint64_t a, uint64_t page,
				 uint64_t *best_out, uint64_t *best_size_out)
{
	uint64_t cur = start > 0 ? (uint64_t)start & ~(page - 1) : 0;
	uint64_t best = 0, best_size = 0;
	for (unsigned i = 0; i <= t->n && lim > 0 && cur < (uint64_t)lim; i++) {
		/* the free run [cur, next block's start) (g_blocks sorted by offset) */
		uint64_t run_end = i < t->n ? t->b[i].off : (uint64_t)lim;
		if (i < t->n && t->b[i].off + t->b[i].len <= cur)
			continue;
		int64_t low = (int64_t)cur > start ? (int64_t)cur : start;
		int64_t high = (int64_t)run_end < lim ? (int64_t)run_end : lim;
		int64_t al = (int64_t)kdl_align_up((uint64_t)low, a);
		if (low < high && al < high && (uint64_t)(high - al) > best_size)
			best = (uint64_t)al, best_size = (uint64_t)(high - al);
		if (i < t->n)
			cur = t->b[i].off + t->b[i].len;
	}
	*best_out = best;
	*best_size_out = best_size;
}

#endif
