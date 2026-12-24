// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 2, step 5: self-test of the hwid record analysis (CPU only, no GPU).
 *
 *   hwid_selftest
 *
 * Feeds hwid_analyze() (hwid_analyze.h, the code hwid_test uses on the GPU's
 * records) with synthetic records on a BC-250-like topology (2 SE x 2 SA,
 * active WGPs 0, 2, 4 in each SA: cu_bitmap 0x333; position 4 reports WGP_ID 9, the board's
 * numbering at 36 CUs, hwid_analyze.h hwid_wgp_map_board), first clean, then with one
 * planted defect per case, and checks that exactly the expected counter moves.
 * Also checks the field macros against the masks in Linux gc_10_1_0_sh_mask.h.
 *
 * Exit codes: 0 ok, 3 a check failed.
 */
#include <stdio.h>
#include <string.h>

#include "hwid_analyze.h"

#define G 24            /* workgroups */
#define W 4             /* waves per workgroup */

static unsigned g_fail;
static const unsigned k_wgp[3] = { 0, 2, 9 };   /* HW_ID1 WGP_IDs of positions 0, 2, 4 */
static const unsigned k_pos[3] = { 0, 2, 4 };
static struct hwid_rec g_rec[G * W];
static uint64_t g_ev[2 * G * W];

static void check(int ok, const char *what)
{
	printf(ok ? "[ok]   %s\n" : "[FAIL] %s\n", what);
	g_fail += !ok;
}

static struct hwid_topo topo(void)
{
	struct hwid_topo t = { .nse = 2, .nsa = 2 };
	for (unsigned se = 0; se < 2; se++)
		for (unsigned sa = 0; sa < 2; sa++)
			t.cu_bitmap[se][sa] = 0x333;    /* WGPs 0, 2, 4: CU bits 0-1, 4-5, 8-9 */
	return t;
}

/* A clean dispatch: workgroup g on SE g%2, SA (g/2)%2, WGP {0,2,4}[(g/4)%3];
 * its waves on one SIMD pair (CU-mode consistent); each workgroup's waves share
 * one time interval, and workgroups do not overlap in time. */
static void clean(unsigned groups, unsigned wpg)
{
	for (unsigned g = 0; g < groups; g++)
		for (unsigned j = 0; j < wpg; j++) {
			struct hwid_rec *r = &g_rec[g * wpg + j];
			r->h1 = H1_MAKE(g % 2, (g / 2) % 2, k_wgp[(g / 4) % 3], (g % 2 ? 2 : 0) + (j % 2), j);
			r->h2 = (3u << 24) | (0u << 8);        /* VM_ID 3, ME 0, PIPE 0, QUEUE 0 */
			r->wg = g;
			r->wave = HWID_REC_MAGIC | j;
			r->t0 = 100ull * g;
			r->t1 = 100ull * g + 50;
		}
}

static struct hwid_stats run(unsigned groups, unsigned wpg)
{
	struct hwid_topo t = topo();
	struct hwid_stats s;
	memset(&s, 0, sizeof s);
	hwid_analyze(&t, g_rec, groups, wpg, g_ev, &s, NULL);
	return s;
}

static int only(const struct hwid_stats *s, unsigned bad_rec, unsigned contra, unsigned span,
		unsigned mixed, unsigned bad_time)
{
	return s->bad_rec == bad_rec && s->contradictions == contra && s->span_wgp == span &&
	       s->mixed_pairs == mixed && s->bad_time == bad_time;
}

static unsigned overlap_of(const uint64_t (*iv)[2], unsigned n)
{
	struct hwid_rec r[8];
	for (unsigned i = 0; i < n; i++) {
		r[i].t0 = iv[i][0];
		r[i].t1 = iv[i][1];
	}
	return hwid_max_overlap(r, n, g_ev);
}

int main(void)
{
	struct hwid_stats s;

	/* field macros vs gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1/2 *_MASK */
	check(H1_MAKE(0, 0, 0, 0, 0x1F) == 0x0000001Fu && H1_MAKE(0, 0, 0, 3, 0) == 0x00000300u &&
	      H1_MAKE(0, 0, 0xF, 0, 0) == 0x00003C00u && H1_MAKE(0, 1, 0, 0, 0) == 0x00010000u &&
	      H1_MAKE(3, 0, 0, 0, 0) == 0x000C0000u && H1_MAKE(3, 1, 0xF, 3, 0x1F) == H1_KNOWN,
	      "HW_ID1 fields = kernel masks WAVE 0x1f SIMD 0x300 WGP 0x3c00 SA 0x10000 SE 0xc0000");
	check(H2_QUEUE(0x0000000Fu) == 0xF && H2_PIPE(0x00000030u) == 3 && H2_ME(0x00000300u) == 3 &&
	      H2_VMID(0x0F000000u) == 0xF && H2_ME(~0x00000300u) == 0 && H2_VMID(~0x0F000000u) == 0,
	      "HW_ID2 fields = kernel masks QUEUE 0xf PIPE 0x30 ME 0x300 VM_ID 0xf000000");
	unsigned roundtrip = 0;
	for (unsigned se = 0; se < 4; se++)
		for (unsigned sa = 0; sa < 2; sa++)
			for (unsigned w = 0; w < 16; w++)
				for (unsigned simd = 0; simd < 4; simd++) {
					uint32_t h = H1_MAKE(se, sa, w, simd, (se + w + simd) & 0x1F);
					roundtrip += H1_SE(h) != se || H1_SA(h) != sa || H1_WGP(h) != w ||
						     H1_SIMD(h) != simd || H1_WAVE(h) != ((se + w + simd) & 0x1F);
				}
	check(!roundtrip, "HW_ID1 encode/decode round trip over every SE/SA/WGP/SIMD");

	/* overlap sweep */
	static const uint64_t a[][2] = { { 0, 10 }, { 5, 15 }, { 12, 20 } };
	static const uint64_t b[][2] = { { 0, 5 }, { 5, 10 } };
	static const uint64_t c[][2] = { { 0, 100 }, { 10, 20 }, { 30, 40 } };
	static const uint64_t e[][2] = { { 7, 9 }, { 7, 9 }, { 7, 9 } };
	check(overlap_of(a, 3) == 2, "overlap: chained intervals -> 2");
	check(overlap_of(b, 2) == 1, "overlap: touching intervals do not overlap -> 1");
	check(overlap_of(c, 3) == 2, "overlap: nested intervals -> 2");
	check(overlap_of(e, 3) == 3, "overlap: identical intervals -> 3");

	/* clean dispatches */
	clean(G, W);
	s = run(G, W);
	check(only(&s, 0, 0, 0, 0, 0) && s.total == G * W && s.multi_wave_groups == G && s.overlap_max == W &&
	      s.me == 1u && s.vmid == 1u << 3 && s.pipe == 1u && s.queue == 1u && !s.h1_unknown,
	      "clean, 4 waves: nothing flagged; totals, HW_ID2 masks and overlap (4) right");
	check(s.simd_sets[0x3] == G / 2 && s.simd_sets[0xc] == G / 2,
	      "clean: SIMD-set histogram = half {0,1}, half {2,3} (as planted)");
	unsigned spread = 0;
	for (unsigned se = 0; se < 2; se++)
		for (unsigned sa = 0; sa < 2; sa++)
			for (unsigned i = 0; i < 3; i++)
				spread += s.waves[se][sa][k_pos[i]] == (G / 12) * W;
	check(spread == 12, "clean: waves counted on all 12 active WGPs, 8 each");
	clean(G, 1);
	s = run(G, 1);
	check(only(&s, 0, 0, 0, 0, 0) && s.total == G && !s.multi_wave_groups && s.overlap_max == 1,
	      "clean, 1 wave: nothing flagged, no per-workgroup checks, overlap 1");

	/* one planted defect each */
	clean(G, W);
	memset(&g_rec[5], 0x6A, sizeof g_rec[5]);
	s = run(G, W);
	check(only(&s, 1, 0, 0, 0, 0) && s.bad_iters == 1 && !s.multi_wave_groups,
	      "unwritten record (MARK): 1 bad record, per-workgroup checks skipped");

	clean(G, W);
	g_rec[6].wave = HWID_REC_MAGIC | 3;
	s = run(G, W);
	check(only(&s, 1, 0, 0, 0, 0), "record with the wrong wave index: 1 bad record");

	clean(G, W);
	g_rec[9].wg = 3;
	s = run(G, W);
	check(only(&s, 1, 0, 0, 0, 0), "record with the wrong workgroup: 1 bad record");

	clean(G, W);
	for (unsigned j = 0; j < W; j++)
		g_rec[j].h1 = H1_MAKE(0, 0, 1, j % 2, j);       /* WGP 1 is harvested */
	s = run(G, W);
	check(only(&s, 0, W, 0, 0, 0), "workgroup on a harvested WGP: 4 contradictions");

	clean(G, W);
	for (unsigned j = 0; j < W; j++)
		g_rec[W + j].h1 = H1_MAKE(2, 0, 0, j % 2, j);   /* SE 2 does not exist */
	s = run(G, W);
	check(only(&s, 0, W, 0, 0, 0), "workgroup on a missing SE: 4 contradictions");

	clean(G, W);
	g_rec[2 * W + 3].h1 = H1_MAKE(0, 0, 9, 1, 3);         /* wg 2 is on SE0 SA1 WGP0; id 9 = position 4 */
	s = run(G, W);
	check(only(&s, 0, 0, 1, 0, 0), "one wave on another active WGP: 1 wave outside its workgroup's WGP");

	clean(G, W);
	g_rec[3 * W + 1].h1 = (g_rec[3 * W + 1].h1 & ~0x300u) | (0u << 8);   /* wg 3 uses SIMDs 2-3 */
	s = run(G, W);
	check(only(&s, 0, 0, 0, 1, 0), "one wave on the other SIMD pair: 1 mixed workgroup (CU hypothesis test)");

	clean(G, W);
	g_rec[11].t1 = g_rec[11].t0 - 1;
	s = run(G, W);
	check(only(&s, 0, 0, 0, 0, 1), "t1 < t0: flagged");

	clean(G, W);
	g_rec[12].h1 |= 1u << 5;                                 /* bit 5: between WAVE_ID and SIMD_ID */
	g_rec[13].h1 |= 1u << 17;                                /* bit 17: between SA_ID and SE_ID */
	s = run(G, W);
	check(only(&s, 0, 0, 0, 0, 0) && s.h1_unknown == ((1u << 5) | (1u << 17)),
	      "undocumented HW_ID1 bits 5 and 17: reported, not fatal, not part of the location");

	clean(G, W);
	for (unsigned i = 0; i < G * W; i++) {                   /* all at once: like a full GPU */
		g_rec[i].t0 = 1000 + i % 7;
		g_rec[i].t1 = 5000;
	}
	s = run(G, W);
	check(only(&s, 0, 0, 0, 0, 0) && s.overlap_max == G * W, "every wave resident at once: overlap 96");

	/* the WGP_ID map: an unmapped id is counted by its raw value; without the map, id 9 is not placed */
	clean(G, W);
	for (unsigned j = 0; j < W; j++)
		g_rec[j].h1 = H1_MAKE(0, 0, 5, j % 2, j);       /* WGP_ID 5: no known position */
	s = run(G, W);
	check(only(&s, 0, W, 0, 0, 0) && s.unmapped == W && s.outside[0][0][5] == W,
	      "workgroup on WGP_ID 5 (unmapped): 4 contradictions, counted under raw id 5 as unmapped");
	clean(G, W);
	for (unsigned j = 0; j < W; j++)
		g_rec[j].h1 = H1_MAKE(0, 0, 1, j % 2, j);       /* WGP_ID 1 = position 1, harvested here */
	s = run(G, W);
	check(s.contradictions == W && s.unmapped == 0 && s.outside[0][0][1] == W,
	      "workgroup on WGP_ID 1 (mapped, not in the bitmap): counted under raw id 1, not unmapped");
	{
		static const uint8_t identity[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
		struct hwid_topo t = topo();
		t.wgp_map = identity;
		clean(G, W);
		memset(&s, 0, sizeof s);
		hwid_analyze(&t, g_rec, G, W, g_ev, &s, NULL);
		check(s.contradictions == G * W / 3 && s.outside[0][0][9] + s.outside[0][1][9] + s.outside[1][0][9] +
		      s.outside[1][1][9] == G * W / 3,
		      "control: the clean dispatch with an identity map (id 9 read as position 9): every id-9 wave not placed");
	}

	printf(g_fail ? "[ERROR] %u check(s) failed\n" : "[ok] all hwid analysis checks passed\n", g_fail);
	printf("[end] exit code %d\n", g_fail ? 3 : 0);
	return g_fail ? 3 : 0;
}
