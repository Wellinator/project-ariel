/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track S11: the per-WGP health test's reference and judge (CPU only).
 *
 * Shared by wgp_health_test (records from the GPU) and wgp_health_selftest (synthetic tables
 * with planted defects), so the judge is tested before any board run. The workload and the
 * record layout are wgp_health.s's; the HW_ID1 decode and the kernel topology (cu_bitmap,
 * whole WGPs: CU bits 2w and 2w+1) are hwid_analyze.h's, measured on the board in Phase 2
 * step 5 (tests/compute/README.md, "Step 5").
 *
 * The reference: each lane's answer is computed here from its seed with the same operations
 * in the same order. fmaf() is IEEE 754 fused multiply-add with one rounding (C11 7.12.13.1),
 * as v_fma_f32 under FLOAT_MODE 0 (round to nearest even); the chain stays in [0.5, 65536), so
 * the f32 denormal flush of FLOAT_MODE 0 never applies. The integer chain is exact (mod 2^32).
 */
#ifndef ARIEL_WGP_HEALTH_ANALYZE_H
#define ARIEL_WGP_HEALTH_ANALYZE_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hwid_analyze.h"

#define WH_MAGIC        0xA5180000u     /* header word 3: wave | magic (hwid.s uses 0xA517....) */
#define WH_SEEDS        65536u          /* seed = (wave_global * 64 + lane) & 0xFFFF */
#define WH_LANES        64u             /* wave64 */
#define WH_HDR_BYTES    16u
#define WH_WAVE_BYTES   (WH_LANES * 16u)
#define WH_F_MUL        0x3f7fe000u     /* 1 - 2^-11 */
#define WH_F_ADD        0.5f
#define WH_I_MUL        0x9E3779B1u
#define WH_I_ADD        0x7F4A7C15u
#define WH_LDS_XOR      0x5A5A5A5Au
#define WH_GL_XOR       0x5555u
#define WH_NEIGHBOUR    17u             /* the LDS word read is lane (lane + 17) & 63's */

struct wh_hdr {
	uint32_t h1, h2, wg, wave;
};
_Static_assert(sizeof(struct wh_hdr) == WH_HDR_BYTES, "header layout");

struct wh_lane {
	uint32_t f, i, lds, gl;
};
_Static_assert(sizeof(struct wh_lane) == 16, "lane layout");

static const char *const wh_word_name[4] = { "float", "int", "lds", "global" };

/* The input table the host uploads (65536 dwords, all distinct). */
static inline uint32_t wh_in_word(uint32_t k)
{
	return (k * 0x01000193u) ^ 0xDEADBEEFu;
}

struct wh_ref {
	uint32_t f[WH_SEEDS], i[WH_SEEDS];
};

static inline uint32_t wh_fbits(float x)
{
	uint32_t u;
	memcpy(&u, &x, 4);
	return u;
}

static inline void wh_ref_init(struct wh_ref *r, unsigned iters)
{
	float a;
	uint32_t ab = WH_F_MUL;
	memcpy(&a, &ab, 4);
	for (uint32_t s = 0; s < WH_SEEDS; s++) {
		float f = (float)s;
		uint32_t i = s;
		for (unsigned k = 0; k < iters; k++) {
			f = fmaf(f, a, WH_F_ADD);
			i = i * WH_I_MUL + WH_I_ADD;
			i ^= i >> 15;
		}
		r->f[s] = wh_fbits(f);
		r->i[s] = i;
	}
}

/* g = wave_global * 64 + lane is mixed into every word, so each lane's four words are unique in
 * a dispatch (< 2^22 lanes) although the seeds repeat every 1024 waves. */
static inline struct wh_lane wh_expect(const struct wh_ref *r, uint32_t wave_global, unsigned lane)
{
	uint32_t g = wave_global * WH_LANES + lane;
	uint32_t ng = wave_global * WH_LANES + ((lane + WH_NEIGHBOUR) & (WH_LANES - 1));
	uint32_t seed = g & (WH_SEEDS - 1), nseed = ng & (WH_SEEDS - 1);
	struct wh_lane e = {
		.f = r->f[seed] ^ g,
		.i = r->i[seed] ^ g,
		.lds = r->i[nseed] ^ WH_LDS_XOR ^ ng,
		.gl = wh_in_word(seed ^ WH_GL_XOR) ^ r->i[seed] ^ g,
	};
	return e;
}

struct wh_stats {
	uint64_t waves[4][2][16], simd[4][2][16][4];            /* summed over the repetitions */
	/* coverage is judged per repetition: the fewest waves any one repetition placed */
	uint64_t rep_waves[4][2][16], rep_simd[4][2][16][4];     /* this repetition (scratch) */
	uint64_t min_waves[4][2][16], min_simd[4][2][16][4];     /* minimum over the repetitions */
	unsigned reps;
	uint64_t bad_waves[4][2][16], bad_words[4][2][16];
	uint64_t total, bad_hdr, outside, unattributed_words, kind[4];
	uint64_t outside_ids[4][2][16]; /* waves not placed, by raw WGP_ID (hwid_print_outside) */
	uint64_t unmapped;              /* of those, waves whose WGP_ID has no known position */
	bool first;                     /* first wrong word on an active WGP seen */
	unsigned f_se, f_sa, f_wgp, f_lane, f_word;
	uint32_t f_wave, f_got, f_want;
};

/* Judges one dispatch: nwaves headers and nwaves * 64 lanes. A wave with a wrong or missing
 * header (wg / wave index or magic) cannot be placed: it counts in bad_hdr and its wrong words
 * in unattributed_words. A wave on a WGP the kernel does not report active counts in outside
 * (its words likewise unattributed). log: first problem of each kind (NULL: silent). */
static inline void wh_check(const struct hwid_topo *t, const struct wh_ref *r, const struct wh_hdr *hdr,
			    const struct wh_lane *data, unsigned nwaves, unsigned wpg, struct wh_stats *s, FILE *log)
{
	memset(s->rep_waves, 0, sizeof s->rep_waves);
	memset(s->rep_simd, 0, sizeof s->rep_simd);
	for (unsigned w = 0; w < nwaves; w++) {
		const struct wh_hdr *h = &hdr[w];
		unsigned bad = 0, first_lane = 0, first_word = 0;
		uint32_t got = 0, want = 0;
		for (unsigned l = 0; l < WH_LANES; l++) {
			struct wh_lane e = wh_expect(r, w, l);
			const uint32_t *g = &data[(size_t)w * WH_LANES + l].f, *x = &e.f;
			for (unsigned k = 0; k < 4; k++)
				if (g[k] != x[k]) {
					if (!bad) {
						first_lane = l;
						first_word = k;
						got = g[k];
						want = x[k];
					}
					bad++;
					s->kind[k]++;
				}
		}
		bool hdr_ok = h->wg == w / wpg && h->wave == (WH_MAGIC | (w % wpg));
		/* hwid_analyze.h's one decode: WGP_ID -> cu_bitmap position (an observation, see there) */
		unsigned se = H1_SE(h->h1), sa = H1_SA(h->h1), id = H1_WGP(h->h1), g = hwid_wgp_pos(t, id);
		if (!hdr_ok) {
			if (!s->bad_hdr++ && log)
				fprintf(log, "[ERROR] wave %u: header %08x %08x %08x %08x (wg %u wave %u expected)\n",
					w, h->h1, h->h2, h->wg, h->wave, w / wpg, w % wpg);
			s->unattributed_words += bad;
			continue;
		}
		if (g == HWID_WGP_UNMAPPED || !hwid_wgp_active(t, se, sa, g)) {
			if (!s->outside++ && log)
				fprintf(log, "[ERROR] wave %u on SE%u SA%u WGP_ID %u (%s), not a WGP of the judged "
					     "bitmap (HW_ID1 0x%08x)\n", w, se, sa, id,
					g == HWID_WGP_UNMAPPED ? "unmapped" : "mapped outside the bitmap", h->h1);
			s->outside_ids[se][sa][id]++;
			s->unmapped += g == HWID_WGP_UNMAPPED;
			s->unattributed_words += bad;
			continue;
		}
		s->waves[se][sa][g]++;
		s->simd[se][sa][g][H1_SIMD(h->h1)]++;
		s->rep_waves[se][sa][g]++;
		s->rep_simd[se][sa][g][H1_SIMD(h->h1)]++;
		s->total++;
		if (bad) {
			s->bad_waves[se][sa][g]++;
			s->bad_words[se][sa][g] += bad;
			if (!s->first) {
				s->first = true;
				s->f_se = se;
				s->f_sa = sa;
				s->f_wgp = g;
				s->f_wave = w;
				s->f_lane = first_lane;
				s->f_word = first_word;
				s->f_got = got;
				s->f_want = want;
				if (log)
					fprintf(log, "[ERROR] wave %u on SE%u SA%u WGP%u SIMD%u lane %u: %s word 0x%08x, "
						     "0x%08x expected (%u wrong words in this wave)\n", w, se, sa, g,
						H1_SIMD(h->h1), first_lane, wh_word_name[first_word], got, want, bad);
			}
		}
	}
	/* fold this repetition's placement into the per-repetition minimum */
	for (unsigned a = 0; a < 4; a++)
		for (unsigned b = 0; b < 2; b++)
			for (unsigned c = 0; c < 16; c++) {
				uint64_t v = s->rep_waves[a][b][c];
				if (!s->reps || v < s->min_waves[a][b][c])
					s->min_waves[a][b][c] = v;
				for (unsigned m = 0; m < 4; m++) {
					v = s->rep_simd[a][b][c][m];
					if (!s->reps || v < s->min_simd[a][b][c][m])
						s->min_simd[a][b][c][m] = v;
				}
			}
	s->reps++;
}

/* Coverage rules, in EVERY repetition: every active WGP at least min_waves waves, each of its 4
 * SIMDs at least min_simd (the CU inside a WGP is SIMD_ID bit 0, measured in Phase 2 step 5, so
 * every SIMD covered means both CUs ran the workload). Judged on the per-repetition minimum. */
struct wh_rules {
	unsigned min_waves, min_simd;
};

static inline bool wh_wgp_low(const struct wh_stats *s, const struct wh_rules *ru, unsigned se, unsigned sa,
			      unsigned w)
{
	const uint64_t *m = s->min_simd[se][sa][w];
	return !s->reps || s->min_waves[se][sa][w] < ru->min_waves || m[0] < ru->min_simd ||
	       m[1] < ru->min_simd || m[2] < ru->min_simd || m[3] < ru->min_simd;
}

enum {
	WH_PASS = 0,
	WH_HDR = 3,             /* headers missing or wrong: waves not placed */
	WH_OUTSIDE = 4,         /* a wave on a WGP outside the judged bitmap */
	WH_WRONG = 6,           /* a wrong result on a WGP */
	WH_COVERAGE = 7,        /* a WGP of the bitmap below the coverage rule */
};

static inline unsigned wh_active_wgps(const struct hwid_topo *t)
{
	unsigned n = 0;
	for (unsigned se = 0; se < t->nse; se++)
		for (unsigned sa = 0; sa < t->nsa; sa++)
			for (unsigned w = 0; w < 16; w++)
				n += hwid_wgp_active(t, se, sa, w);
	return n;
}

/* A WGP the kernel does not report added to the judged bitmap (wgp_health_test's --extra-wgp
 * control and its --judge-wgp requirement): both CU bits set, so wh_verdict judges it as any other
 * WGP. false (t unchanged) for an SE or SA the topology lacks, a WGP above 15, or one already
 * active. */
static inline bool wh_add_wgp(struct hwid_topo *t, unsigned se, unsigned sa, unsigned w)
{
	if (se >= t->nse || sa >= t->nsa || w > 15 || hwid_wgp_active(t, se, sa, w))
		return false;
	t->cu_bitmap[se][sa] |= 3u << (2 * w);
	return true;
}

static inline void wh_print_topo(const struct hwid_topo *t, FILE *out)
{
	for (unsigned se = 0; se < t->nse; se++)
		for (unsigned sa = 0; sa < t->nsa; sa++) {
			fprintf(out, "[topo] SE%u SA%u cu_bitmap 0x%08x  WGPs:", se, sa, t->cu_bitmap[se][sa]);
			for (unsigned w = 0; w < 16; w++)
				if (hwid_wgp_active(t, se, sa, w))
					fprintf(out, " %u", w);
			fprintf(out, "\n");
		}
	unsigned n = wh_active_wgps(t);
	fprintf(out, "[topo] judged: %u WGPs = %u CUs\n", n, 2 * n);
}

/* One line per WGP of the bitmap, then the verdict line. Returns the exit code: the first of
 * WH_HDR, WH_OUTSIDE, WH_WRONG, WH_COVERAGE that applies, else WH_PASS. */
static inline int wh_verdict(const struct hwid_topo *t, const struct wh_stats *s, const struct wh_rules *ru,
			     FILE *out)
{
	unsigned n = wh_active_wgps(t), wrong = 0, low = 0;
	char wrong_list[512] = "", low_list[512] = "";
	for (unsigned se = 0; se < t->nse; se++)
		for (unsigned sa = 0; sa < t->nsa; sa++)
			for (unsigned w = 0; w < 16; w++) {
				if (!hwid_wgp_active(t, se, sa, w))
					continue;
				const uint64_t *m = s->min_simd[se][sa][w];
				uint64_t waves = s->waves[se][sa][w];
				bool is_low = wh_wgp_low(s, ru, se, sa, w);
				bool is_wrong = s->bad_words[se][sa][w] != 0;
				char tag[40];
				snprintf(tag, sizeof tag, " SE%u.SA%u.WGP%u", se, sa, w);
				if (is_wrong) {
					wrong++;
					if (strlen(wrong_list) + strlen(tag) < sizeof wrong_list)
						strcat(wrong_list, tag);
				}
				if (is_low) {
					low++;
					if (strlen(low_list) + strlen(tag) < sizeof low_list)
						strcat(low_list, tag);
				}
				fprintf(out, "[wgp] SE%u SA%u WGP%-2u (WGP_ID %2u) waves %7llu  per repetition min %6llu, SIMD0..3 "
					     "%5llu %5llu %5llu %5llu  wrong waves %llu words %llu  %s\n", se, sa, w, hwid_wgp_id(t, w),
					(unsigned long long)waves, (unsigned long long)s->min_waves[se][sa][w],
					(unsigned long long)m[0], (unsigned long long)m[1], (unsigned long long)m[2],
					(unsigned long long)m[3], (unsigned long long)s->bad_waves[se][sa][w],
					(unsigned long long)s->bad_words[se][sa][w],
					is_wrong ? (is_low ? "WRONG LOW" : "WRONG") : is_low ? "LOW" : "ok");
			}
	if (s->kind[0] | s->kind[1] | s->kind[2] | s->kind[3])
		fprintf(out, "[info] wrong words by kind: float %llu, int %llu, lds %llu, global %llu\n",
			(unsigned long long)s->kind[0], (unsigned long long)s->kind[1],
			(unsigned long long)s->kind[2], (unsigned long long)s->kind[3]);
	hwid_print_outside(t, (const uint64_t (*)[2][16])s->outside_ids, out);
	int rc = s->bad_hdr ? WH_HDR : s->outside ? WH_OUTSIDE : wrong ? WH_WRONG : low ? WH_COVERAGE : WH_PASS;
	if (rc == WH_PASS) {
		fprintf(out, "[verdict] PASS: %u WGPs (%u CUs), %llu waves in %u repetitions, in each one every "
			     "WGP >= %u waves and every SIMD >= %u, 0 wrong results\n", n, 2 * n,
			(unsigned long long)s->total, s->reps, ru->min_waves, ru->min_simd);
		return rc;
	}
	fprintf(out, "[verdict] FAIL (exit %d): %u WGPs (%u CUs) judged;", rc, n, 2 * n);
	if (s->bad_hdr)
		fprintf(out, " %llu waves with a missing or wrong header (%llu wrong words not placed);",
			(unsigned long long)s->bad_hdr, (unsigned long long)s->unattributed_words);
	if (s->outside)
		fprintf(out, " %llu waves on a WGP outside the bitmap (%llu on an unmapped WGP_ID: [outside] lines);",
			(unsigned long long)s->outside, (unsigned long long)s->unmapped);
	if (wrong)
		fprintf(out, " wrong results on%s;", wrong_list);
	if (low)
		fprintf(out, " coverage below %u waves / %u per SIMD in some repetition on%s;", ru->min_waves,
			ru->min_simd, low_list);
	fprintf(out, "\n");
	return rc;
}

#endif
