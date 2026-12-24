// SPDX-License-Identifier: MIT
/*
 * Project Ariel - TEST ONLY: kernel_direct.c's choose_va search as it was before S5 (kernel_direct.c
 * at the 2026-12-03 commit, choose_va_ph 1263-1283, the part after the fixed and hint-in-reservation branches):
 * every mapping record walked into a list with the low 64 KiB, the hole and every reservation,
 * sorted and merged (va_fit.h's va_ranges_merge), then va_fit.h's va_first_fit from the hint, then
 * from the arena's start. Kept as the reference that system/test_kd_choose_va.c compares
 * kd_maps.h's kmr_choose_va with. Never built into ariel-run.
 *
 * Verbatim but for the names: g_maps became t, g_resv / g_nresv the reservations passed in (lo, hi),
 * the static list a caller's buffer (room for t->n + nresv + 2), the constants arguments. The
 * caller computes start as choose_va_ph does (the hint aligned up to a, or the arena's start when
 * there is no hint).
 */
#ifndef ARIEL_KD_CHOOSE_VA_LINEAR_H
#define ARIEL_KD_CHOOSE_VA_LINEAR_H

#include <stdint.h>

#include "va_fit.h"

/* 0 and *out, or -1 (choose_va_ph's SCE_ENOMEM) */
static int kcl_choose_va(const struct kmr_table *t, const struct va_range *resv, unsigned nresv, struct va_range *busy,
			 uint64_t start, uint64_t arena_start, uint64_t hole_start, uint64_t hole_end, uint64_t arena_end,
			 uint64_t len, uint64_t a, uint64_t page, uint64_t *out)
{
	unsigned n = 0;
	busy[n++] = (struct va_range){ 0, 0x10000 };
	busy[n++] = (struct va_range){ hole_start, hole_end };
	for (const struct kmr_rec *m = kmr_first(t); m; m = kmr_next(m))   /* every record, O(n) */
		busy[n++] = (struct va_range){ m->va, m->va + m->len };
	for (unsigned i = 0; i < nresv; i++)
		busy[n++] = resv[i];
	n = va_ranges_merge(busy, n);
	for (int pass = 0; pass < 2; pass++) {
		if (!va_first_fit(busy, n, start, len, a, page, arena_end, out))
			return 0;
		start = arena_start;
	}
	return -1;
}

#endif
