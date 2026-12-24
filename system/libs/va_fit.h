// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the first-fit address search of kernel_direct.c's choose_va, without the page
 * walk.
 *
 * The rule it keeps (kernel_direct.c before 2026-11-10, and test_va_fit.c's reference copy): the
 * candidates are c0 = start, c(k+1) = align_up(c(k) + page, a); the answer is the first candidate
 * with c + len <= end whose [c, c + len) overlaps no occupied range. The old search tested every
 * candidate against every mapping and reservation (title B: 1923 flexible maps, 23.7 ms each,
 * 20261110-175533-system). Here the occupied ranges are sorted and merged once, and a blocked
 * candidate jumps to the first candidate at or past the end of the merged range in its way: every
 * candidate below that end overlaps the same range (it starts at or above the blocked one, so its
 * end is at or above the range's start), so no answer is skipped and the result is the same.
 *
 * Header only (static): kernel_direct.c is built into several programs; the test includes it too.
 */
#ifndef ARIEL_VA_FIT_H
#define ARIEL_VA_FIT_H

#include <stdint.h>
#include <stdlib.h>

struct va_range {
	uint64_t lo, hi;            /* [lo, hi), occupied */
};

static int va_range_cmp(const void *x, const void *y)
{
	const struct va_range *p = x, *q = y;
	return p->lo < q->lo ? -1 : p->lo > q->lo;
}

/* sorts r[0..n) by start and merges ranges that overlap or touch, in place; returns the new count.
 * A candidate overlaps the union iff it overlaps one of the pieces. Empty ranges are dropped: maps
 * and reservations never are (len 0 is EINVAL at every entry); the old overlap test would have
 * counted one strictly inside a candidate as occupied (test_va_fit.c saw it). */
static unsigned va_ranges_merge(struct va_range *r, unsigned n)
{
	qsort(r, n, sizeof *r, va_range_cmp);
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

static uint64_t va_align_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

/* the first candidate (rule above) over the merged ranges r[0..n) from va_ranges_merge; 0 and *out,
 * or -1 when no candidate fits below end. len > 0, a > 0, page > 0. */
static int va_first_fit(const struct va_range *r, unsigned n, uint64_t start, uint64_t len, uint64_t a,
			uint64_t page, uint64_t end, uint64_t *out)
{
	uint64_t c = start;
	unsigned k = 0;
	for (;;) {
		if (c + len > end)
			return -1;
		while (k < n && r[k].hi <= c)        /* c only grows: a range below it stays below */
			k++;
		if (k == n || r[k].lo >= c + len) {
			*out = c;
			return 0;
		}
		uint64_t e = r[k].hi;               /* r[k] overlaps [c, c + len): skip to its end */
		while (c < e) {
			if (c % a == 0 && a % page == 0) {
				/* from an aligned candidate the rule steps by a: c + a, c + 2a, ... */
				c = va_align_up(e, a);
				break;
			}
			c = va_align_up(c + page, a);
		}
	}
}

#endif
