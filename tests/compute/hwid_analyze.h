/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 2, step 5: analysis of the hwid.s records (CPU only).
 *
 * Shared by hwid_test (records from the GPU) and hwid_selftest (synthetic
 * records with one planted defect each), so the checks are tested before
 * the first board run. Field layout and sources: hwid.s, tests/compute/README.md.
 */
#ifndef ARIEL_HWID_ANALYZE_H
#define ARIEL_HWID_ANALYZE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define HWID_MARK       0x6A6A6A6Au     /* what the CP DMA writes before the dispatch */
#define HWID_REC_BYTES  32u
#define HWID_REC_MAGIC  0xA5170000u

/* HW_ID1 fields */
#define H1_WAVE(x)      ((x) & 0x1Fu)
#define H1_SIMD(x)      (((x) >> 8) & 0x3u)
#define H1_WGP(x)       (((x) >> 10) & 0xFu)
#define H1_SA(x)        (((x) >> 16) & 0x1u)
#define H1_SE(x)        (((x) >> 18) & 0x3u)
#define H1_KNOWN        0x000D3F1Fu     /* bit 17 is not a field (SA is 16, SE 18..19) */
#define H1_LOCATION     0x000D3C00u     /* SE | SA | WGP */
#define H1_MAKE(se, sa, wgp, simd, wave) \
	(((uint32_t)(se) << 18) | ((uint32_t)(sa) << 16) | ((uint32_t)(wgp) << 10) | \
	 ((uint32_t)(simd) << 8) | (uint32_t)(wave))
/* HW_ID2 fields */
#define H2_QUEUE(x)     ((x) & 0xFu)
#define H2_PIPE(x)      (((x) >> 4) & 0x3u)
#define H2_ME(x)        (((x) >> 8) & 0x3u)
#define H2_VMID(x)      (((x) >> 24) & 0xFu)

struct hwid_rec {
	uint32_t h1, h2, wg, wave;
	uint64_t t0, t1;
};
_Static_assert(sizeof(struct hwid_rec) == HWID_REC_BYTES, "record layout");

/* HW_ID1 WGP_ID -> the WGP's position in the kernel's cu_bitmap (CU bits 2p and 2p + 1).
 *
 * AN OBSERVATION ON THIS BOARD, NOT A DOCUMENTED LAYOUT (research/bc250-cu-count/board-results.md, "Step 2, 36
 * CUs active", 2026-12-12): at 24 CUs every SA's three WGPs report ids 0-2 (Phase 2 step 5); with
 * kernel patch 0005 at 36 CUs the newly enabled WGPs report id 8 (position 3) and id 9 (position 4),
 * id 8 alone in a 4-WGP SA, each with as many waves as ids 0-2. Open: whether ids 3-7 or 10-15
 * ever occur, and whether position 4 still reports id 9 when position 3 is off (a run with a
 * non-consecutive mask answers it). Every other id is UNMAPPED: counted and reported by its raw
 * value ([outside] lines), never folded into a position. */
#define HWID_WGP_UNMAPPED 0xFFu
#define U_ HWID_WGP_UNMAPPED
static const uint8_t hwid_wgp_map_board[16] = { 0, 1, 2, U_, U_, U_, U_, U_, 3, 4, U_, U_, U_, U_, U_, U_ };
#undef U_

/* What the kernel reports (drm_amdgpu_info_device), and the id map the decode uses. */
struct hwid_topo {
	unsigned nse, nsa;
	uint32_t cu_bitmap[4][4];
	const uint8_t *wgp_map;         /* NULL: hwid_wgp_map_board (selftests pass others as controls) */
};

/* The one decode of HW_ID1's WGP_ID, used by hwid and wgp_health: a cu_bitmap position or
 * HWID_WGP_UNMAPPED. */
static inline unsigned hwid_wgp_pos(const struct hwid_topo *t, unsigned id)
{
	const uint8_t *m = t->wgp_map ? t->wgp_map : hwid_wgp_map_board;
	return id < 16 ? m[id] : HWID_WGP_UNMAPPED;
}

/* The id a position reports (for printing and synthesis), or HWID_WGP_UNMAPPED. */
static inline unsigned hwid_wgp_id(const struct hwid_topo *t, unsigned pos)
{
	for (unsigned id = 0; id < 16; id++)
		if (hwid_wgp_pos(t, id) == pos)
			return id;
	return HWID_WGP_UNMAPPED;
}

/* Waves the decode could not place on the bitmap, by raw (SE, SA, WGP_ID): unmapped ids and ids
 * whose position the bitmap does not hold. One [outside] line each, so a new numbering is seen. */
static inline void hwid_print_outside(const struct hwid_topo *t, const uint64_t o[4][2][16], FILE *out)
{
	for (unsigned se = 0; se < 4; se++)
		for (unsigned sa = 0; sa < 2; sa++)
			for (unsigned id = 0; id < 16; id++) {
				if (!o[se][sa][id])
					continue;
				unsigned p = hwid_wgp_pos(t, id);
				if (p == HWID_WGP_UNMAPPED)
					fprintf(out, "[outside] SE%u SA%u WGP_ID %u: unmapped (no known cu_bitmap position), "
						     "waves %llu\n", se, sa, id, (unsigned long long)o[se][sa][id]);
				else
					fprintf(out, "[outside] SE%u SA%u WGP_ID %u: cu_bitmap position %u, not in the bitmap, "
						     "waves %llu\n", se, sa, id, p, (unsigned long long)o[se][sa][id]);
			}
}

struct hwid_stats {
	uint64_t waves[4][2][16], simd[4][2][16][4], total;     /* by cu_bitmap position */
	uint64_t outside[4][2][16];     /* waves not placed, by raw WGP_ID (hwid_print_outside) */
	unsigned unmapped;              /* of those, waves whose WGP_ID has no known position */
	unsigned bad_rec, bad_iters, contradictions, span_wgp, mixed_pairs, multi_wave_groups;
	unsigned bad_time, overlap_max;
	unsigned simd_sets[16];         /* multi-wave workgroups by the set of SIMD_IDs they used (bit mask) */
	uint32_t h1_unknown, me, pipe, queue, vmid;     /* bit masks of values seen */
};

static inline bool hwid_wgp_active(const struct hwid_topo *t, unsigned se, unsigned sa, unsigned w)
{
	/* GFX10 harvests whole WGPs: CU bits 2w and 2w+1 (gfx_v10_0_get_cu_active_bitmap_per_sh) */
	return se < t->nse && sa < t->nsa && w < 16 && ((t->cu_bitmap[se][sa] >> (2 * w)) & 3) == 3;
}

static inline int hwid_cmp_ev(const void *a, const void *b)
{
	const uint64_t *x = a, *y = b;     /* (time << 1) | is_start: on a tie the end sorts first */
	return *x < *y ? -1 : *x > *y;
}

/* Largest number of [t0, t1] intervals open at the same instant; touching
 * intervals (one ends where the next starts) do not overlap. ev: 2n slots. */
static inline unsigned hwid_max_overlap(const struct hwid_rec *r, unsigned n, uint64_t *ev)
{
	for (unsigned i = 0; i < n; i++) {
		ev[2 * i] = (r[i].t0 << 1) | 1;
		ev[2 * i + 1] = r[i].t1 << 1;
	}
	qsort(ev, 2 * (size_t)n, sizeof *ev, hwid_cmp_ev);
	unsigned cur = 0, best = 0;
	for (unsigned i = 0; i < 2 * n; i++) {
		if (ev[i] & 1) {
			if (++cur > best)
				best = cur;
		} else if (cur) {
			cur--;
		}
	}
	return best;
}

/* Analyzes one dispatch: groups * wpg records in wg-major order. Accumulates into s;
 * returns the number of bad records of this dispatch. If any record is bad, the
 * per-workgroup and overlap checks are skipped for it (they would read garbage).
 * log: where to print the first problem of each kind (NULL: silent). */
static inline unsigned hwid_analyze(const struct hwid_topo *t, const struct hwid_rec *rec, unsigned groups,
				    unsigned wpg, uint64_t *ev, struct hwid_stats *s, FILE *log)
{
	unsigned nrec = groups * wpg, bad = 0;
	for (unsigned i = 0; i < nrec; i++) {
		const struct hwid_rec *r = &rec[i];
		unsigned wg = i / wpg, wave = i % wpg;
		if (r->wg != wg || r->wave != (HWID_REC_MAGIC | wave)) {
			if (!bad++ && log)
				fprintf(log, "[ERROR] record %u (wg %u wave %u) = %08x %08x %08x %08x\n",
					i, wg, wave, r->h1, r->h2, r->wg, r->wave);
			continue;
		}
		unsigned se = H1_SE(r->h1), sa = H1_SA(r->h1), id = H1_WGP(r->h1), simd = H1_SIMD(r->h1);
		unsigned w = hwid_wgp_pos(t, id);
		s->h1_unknown |= r->h1 & ~H1_KNOWN;
		s->me |= 1u << H2_ME(r->h2);
		s->pipe |= 1u << H2_PIPE(r->h2);
		s->queue |= 1u << H2_QUEUE(r->h2);
		s->vmid |= 1u << H2_VMID(r->h2);
		if (r->t1 < r->t0)
			s->bad_time++;
		if (w == HWID_WGP_UNMAPPED || !hwid_wgp_active(t, se, sa, w)) {
			if (!s->contradictions++ && log)
				fprintf(log, "[ERROR] wave on SE%u SA%u WGP_ID %u (%s), not a WGP the kernel reports "
					     "as active (HW_ID1 0x%08x)\n", se, sa, id,
					w == HWID_WGP_UNMAPPED ? "unmapped" : "mapped outside the bitmap", r->h1);
			s->outside[se][sa][id]++;
			s->unmapped += w == HWID_WGP_UNMAPPED;
			continue;
		}
		s->waves[se][sa][w]++;
		s->simd[se][sa][w][simd]++;
		s->total++;
	}
	if (bad) {
		s->bad_iters++;
		s->bad_rec += bad;
		return bad;
	}
	for (unsigned g = 0; g < groups && wpg > 1; g++) {
		const struct hwid_rec *r = &rec[g * wpg];
		unsigned pairs = 0, set = 0;
		for (unsigned j = 0; j < wpg; j++) {
			set |= 1u << H1_SIMD(r[j].h1);
			if ((r[j].h1 & H1_LOCATION) != (r->h1 & H1_LOCATION) && !s->span_wgp++ && log)
				fprintf(log, "[ERROR] workgroup %u spans WGPs (HW_ID1 0x%08x vs 0x%08x)\n",
					g, r->h1, r[j].h1);
			pairs |= 1u << (H1_SIMD(r[j].h1) >> 1);
		}
		s->multi_wave_groups++;
		s->simd_sets[set & 15]++;
		if (pairs == 3)
			s->mixed_pairs++;
	}
	unsigned ov = hwid_max_overlap(rec, nrec, ev);
	if (ov > s->overlap_max)
		s->overlap_max = ov;
	return 0;
}

#endif /* ARIEL_HWID_ANALYZE_H */
