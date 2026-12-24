// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track S11: self-test of the per-WGP health judge (CPU only, no GPU).
 *
 *   wgp_health_selftest
 *
 * Feeds wh_check() / wh_verdict() (wgp_health_analyze.h, the code wgp_health_test runs on the
 * GPU's records) with synthetic dispatches: every lane's words from the reference, every wave
 * placed round robin over the WGPs of a topology and over the 4 SIMDs. Cases:
 *
 *   clean-24   the BC-250 as fused (cu_bitmap 0x3f: WGPs 0-2 in each of 2 SE x 2 SA, 12 WGPs) PASS
 *   clean-36   S11's 36 CUs (per SE: SA0 WGPs 0-4 = 0x3ff, SA1 WGPs 0-3 = 0xff; 18 WGPs) PASS
 *   clean-40   all 20 WGPs (0x3ff everywhere) PASS
 *   (a) one wrong word on one WGP (each of the four kinds in turn): FAIL with exit 6, that WGP
 *       and no other named, the wave / lane / word recorded
 *   (b) a WGP of the bitmap that no wave reached: FAIL with exit 7, that WGP named
 *   (b') a WGP reached by enough waves but one SIMD by none: FAIL with exit 7
 *   (c) a wave whose HW_ID1 names a WGP outside the bitmap: FAIL with exit 4
 *   (g) the WGP_ID map (hwid_analyze.h, observed at 36 CUs on this board): the synthesized headers
 *       carry ids 0-2 / 8 / 9; the 36- and 40-CU tables PASS with them; an unmapped id (5) is
 *       reported on an [outside] line by its raw id and FAILs with exit 4; control: the same
 *       36-CU table judged with an identity map (no 8 -> 3, 9 -> 4) FAILs with exit 4, while the
 *       24-CU table (ids 0-2 only) still PASSes with it
 *   (b'') a WGP reached in repetition 1 only (none in repetition 2): FAIL with exit 7, although
 *       the two repetitions' sum clears the rule (coverage is judged per repetition)
 *   (b''') an inactive WGP added to the judged bitmap (the board's --extra-wgp control): exit 7,
 *       that WGP the only LOW one
 *   (b'''') --judge-wgp (not a control): an inactive WGP added through wh_add_wgp, the plain
 *       verdict exit 7 with that WGP's [wgp] line LOW and no other LOW; wh_add_wgp refuses an
 *       active WGP, a missing SE and WGP 16; control: the run without it PASSes
 *   (d) an unwritten header: FAIL with exit 3; a header with the right magic but the wrong
 *       workgroup or wave index: exit 3; an unwritten lane (the CP DMA mark): exit 6
 *   (e) the reference itself: hand-computed first iterations, and the CPU ref is deterministic
 *   (f) twins: waves 1024 apart share their seeds but no expected word; a wave's slot holding
 *       its twin's words (a misdirected store) FAILs with exit 6, all 256 words wrong
 *
 * Exit codes: 0 ok, 3 a check failed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wgp_health_analyze.h"

#define WPG     4u
#define ITERS   64u             /* the judge does not depend on the count; keeps the selftest fast */
#define PER     96u             /* waves per WGP in the synthetic dispatch */

static unsigned g_fail;
static struct wh_ref g_ref;

/* The cu_bitmap position a synthesized HW_ID1 decodes to (the board map, hwid_analyze.h) */
static unsigned POS(uint32_t h1)
{
	const struct hwid_topo t = { 0 };
	return hwid_wgp_pos(&t, H1_WGP(h1));
}

static void check(int ok, const char *what)
{
	printf(ok ? "[ok]   %s\n" : "[FAIL] %s\n", what);
	g_fail += !ok;
}

static struct hwid_topo topo_of(uint32_t sa0, uint32_t sa1)
{
	struct hwid_topo t = { .nse = 2, .nsa = 2 };
	for (unsigned se = 0; se < 2; se++) {
		t.cu_bitmap[se][0] = sa0;
		t.cu_bitmap[se][1] = sa1;
	}
	return t;
}

struct table {
	unsigned nwaves;
	struct wh_hdr *hdr;
	struct wh_lane *data;
};

/* A clean dispatch on t: PER waves per WGP of the bitmap, wave n on the (n mod WGPs)-th WGP
 * and on SIMD (n / WGPs) mod 4; every lane's words from the reference. skip_* (or skip_se 9):
 * a WGP left out of the placement (its waves go to the next WGP), as when the SPI never
 * dispatches to it. */
static struct table make(const struct hwid_topo *t, unsigned skip_se, unsigned skip_sa, unsigned skip_wgp)
{
	unsigned loc[64][3], n = 0;
	for (unsigned se = 0; se < t->nse; se++)
		for (unsigned sa = 0; sa < t->nsa; sa++)
			for (unsigned w = 0; w < 16; w++)
				if (hwid_wgp_active(t, se, sa, w) && !(se == skip_se && sa == skip_sa && w == skip_wgp)) {
					loc[n][0] = se;
					loc[n][1] = sa;
					loc[n][2] = w;
					n++;
				}
	struct table tb = { .nwaves = wh_active_wgps(t) * PER };
	tb.hdr = calloc(tb.nwaves, sizeof *tb.hdr);
	tb.data = calloc((size_t)tb.nwaves * WH_LANES, sizeof *tb.data);
	if (!tb.hdr || !tb.data) {
		perror("calloc");
		exit(1);
	}
	for (unsigned v = 0; v < tb.nwaves; v++) {
		const unsigned *l = loc[v % n];
		tb.hdr[v].h1 = H1_MAKE(l[0], l[1], hwid_wgp_id(t, l[2]), (v / n) % 4, v % 20);
		tb.hdr[v].h2 = 3u << 24;
		tb.hdr[v].wg = v / WPG;
		tb.hdr[v].wave = WH_MAGIC | (v % WPG);
		for (unsigned k = 0; k < WH_LANES; k++)
			tb.data[(size_t)v * WH_LANES + k] = wh_expect(&g_ref, v, k);
	}
	return tb;
}

static void drop(struct table *tb)
{
	free(tb->hdr);
	free(tb->data);
}

static const struct wh_rules k_rules = { .min_waves = 64, .min_simd = 8 };

static int judge(const struct hwid_topo *t, const struct table *tb, struct wh_stats *s, bool show)
{
	memset(s, 0, sizeof *s);
	wh_check(t, &g_ref, tb->hdr, tb->data, tb->nwaves, WPG, s, NULL);
	FILE *sink = show ? stdout : fopen("/dev/null", "w");
	int rc = wh_verdict(t, s, &k_rules, sink ? sink : stdout);
	if (!show && sink)
		fclose(sink);
	return rc;
}

/* Only (se, sa, w) has wrong words, exactly 'words' of them. */
static int only_wrong(const struct hwid_topo *t, const struct wh_stats *s, unsigned se, unsigned sa, unsigned w,
		      uint64_t words)
{
	for (unsigned a = 0; a < t->nse; a++)
		for (unsigned b = 0; b < t->nsa; b++)
			for (unsigned c = 0; c < 16; c++)
				if (s->bad_words[a][b][c] != (a == se && b == sa && c == w ? words : 0))
					return 0;
	return 1;
}

static void clean_case(const char *name, uint32_t sa0, uint32_t sa1, unsigned wgps)
{
	struct hwid_topo t = topo_of(sa0, sa1);
	struct table tb = make(&t, 9, 0, 0);
	struct wh_stats s;
	printf("--- %s ---\n", name);
	int rc = judge(&t, &tb, &s, true);
	char what[160];
	snprintf(what, sizeof what, "%s: %u WGPs judged, %u waves placed, PASS (exit 0)", name, wgps, tb.nwaves);
	check(wh_active_wgps(&t) == wgps && s.total == tb.nwaves && rc == WH_PASS, what);
	drop(&tb);
}

int main(void)
{
	/* (e) the reference: seed 3, one iteration, by hand. f = fma(3, 1 - 2^-11, 0.5) =
	 * 3.5 - 3 * 2^-11 = 3.49853515625 (exact in f32: 0x405FE800); i = 3 * 0x9E3779B1 + 0x7F4A7C15
	 * = 0x59F0E928 (mod 2^32), then i ^= i >> 15 (0xB3E1) = 0x59F05AC9. */
	wh_ref_init(&g_ref, 1);
	check(g_ref.f[3] == 0x405FE800u, "reference: seed 3, 1 iteration, float = 0x405FE800 (by hand)");
	check(g_ref.i[3] == 0x59F05AC9u, "reference: seed 3, 1 iteration, int = 0x59F05AC9 (by hand)");
	check(g_ref.f[0] == 0x3F000000u && g_ref.i[0] == (0x7F4A7C15u ^ (0x7F4A7C15u >> 15)),
	      "reference: seed 0, 1 iteration (0.5; 0x7F4A7C15 ^ >> 15)");
	struct wh_lane e = wh_expect(&g_ref, 1, 50);   /* g 114; LDS from lane (50 + 17) & 63 = 3, g 67 */
	check(e.f == (g_ref.f[114] ^ 114) && e.i == (g_ref.i[114] ^ 114) &&
	      e.lds == (g_ref.i[67] ^ WH_LDS_XOR ^ 67) && e.gl == (wh_in_word(114 ^ 0x5555) ^ g_ref.i[114] ^ 114),
	      "reference: wave 1 lane 50 (g 114) reads lane 3's LDS word (g 67) and in[114 ^ 0x5555], words ^ g");
	wh_ref_init(&g_ref, ITERS);
	static struct wh_ref again;
	wh_ref_init(&again, ITERS);
	check(!memcmp(&g_ref, &again, sizeof again), "reference: two computations identical");
	unsigned distinct = 0;
	for (unsigned k = 1; k < WH_SEEDS; k++)
		distinct += g_ref.f[k] != g_ref.f[k - 1];
	check(distinct > WH_SEEDS / 2, "reference: the float chain keeps the seeds apart (not converged)");
	/* (f) twins: waves w and w + 1024 (and + 1024 * k, up to the test's 65536 waves) share seeds */
	{
		unsigned same = 0;
		for (unsigned w = 0; w < 1024; w += 37)
			for (unsigned k = 1; k < 64; k += 9)
				for (unsigned l = 0; l < WH_LANES; l++) {
					struct wh_lane a = wh_expect(&g_ref, w, l), b = wh_expect(&g_ref, w + 1024 * k, l);
					same += (a.f == b.f) + (a.i == b.i) + (a.lds == b.lds) + (a.gl == b.gl);
				}
		check(!same, "(f) twins 1024 * k waves apart (same seeds): no expected word equal");
	}

	/* (c-clean) the three counts */
	clean_case("clean-24", 0x3f, 0x3f, 12);
	clean_case("clean-36", 0x3ff, 0xff, 18);
	clean_case("clean-40", 0x3ff, 0x3ff, 20);

	/* (a) one wrong word on one WGP, each kind in turn, on the 36-CU table */
	struct hwid_topo t36 = topo_of(0x3ff, 0xff);
	for (unsigned kind = 0; kind < 4; kind++) {
		struct table tb = make(&t36, 9, 0, 0);
		unsigned v = 7 * 18 + 13;                 /* some wave; its WGP from its header */
		uint32_t h1 = tb.hdr[v].h1;
		(&tb.data[(size_t)v * WH_LANES + 33].f)[kind] ^= 0x00010000u;
		struct wh_stats s;
		printf("--- (a) wrong %s word ---\n", wh_word_name[kind]);
		int rc = judge(&t36, &tb, &s, kind == 0);
		char what[200];
		snprintf(what, sizeof what, "(a) one wrong %s word on SE%u SA%u WGP%u: FAIL exit 6, that WGP only, "
			 "wave %u lane 33 recorded", wh_word_name[kind], H1_SE(h1), H1_SA(h1), POS(h1), v);
		check(rc == WH_WRONG && only_wrong(&t36, &s, H1_SE(h1), H1_SA(h1), POS(h1), 1) && s.first &&
		      s.f_se == H1_SE(h1) && s.f_sa == H1_SA(h1) && s.f_wgp == POS(h1) && s.f_wave == v &&
		      s.f_lane == 33 && s.f_word == kind && s.kind[kind] == 1 &&
		      s.bad_waves[H1_SE(h1)][H1_SA(h1)][POS(h1)] == 1, what);
		drop(&tb);
	}
	/* (a) on the 24-CU table too, a WGP in SE1 SA1 */
	{
		struct hwid_topo t = topo_of(0x3f, 0x3f);
		struct table tb = make(&t, 9, 0, 0);
		unsigned v = 0;
		while (!(H1_SE(tb.hdr[v].h1) == 1 && H1_SA(tb.hdr[v].h1) == 1 && POS(tb.hdr[v].h1) == 2))
			v++;
		tb.data[(size_t)v * WH_LANES].gl ^= 1;
		struct wh_stats s;
		int rc = judge(&t, &tb, &s, false);
		check(rc == WH_WRONG && only_wrong(&t, &s, 1, 1, 2, 1),
		      "(a) 24 CUs: one wrong global word on SE1 SA1 WGP2: FAIL exit 6, that WGP only");
		drop(&tb);
	}

	/* (b) a WGP of the bitmap that no wave reached: SE1 SA0 WGP4 (one of the unlocked ones) */
	{
		struct table tb = make(&t36, 1, 0, 4);
		struct wh_stats s;
		printf("--- (b) SE1 SA0 WGP4 never reached ---\n");
		int rc = judge(&t36, &tb, &s, true);
		check(rc == WH_COVERAGE && s.waves[1][0][4] == 0 && only_wrong(&t36, &s, 0, 0, 0, 0),
		      "(b) 36 CUs, SE1 SA0 WGP4 in the bitmap and reached by no wave: FAIL exit 7");
		drop(&tb);
	}
	/* (b) the same on the 24-CU table: SE0 SA1 WGP0 */
	{
		struct hwid_topo t = topo_of(0x3f, 0x3f);
		struct table tb = make(&t, 0, 1, 0);
		struct wh_stats s;
		int rc = judge(&t, &tb, &s, false);
		check(rc == WH_COVERAGE && s.waves[0][1][0] == 0, "(b) 24 CUs, SE0 SA1 WGP0 reached by no wave: FAIL exit 7");
		drop(&tb);
	}
	/* (b') enough waves on a WGP, but one SIMD never used */
	{
		struct table tb = make(&t36, 9, 0, 0);
		for (unsigned v = 0; v < tb.nwaves; v++) {
			uint32_t h1 = tb.hdr[v].h1;
			if (H1_SE(h1) == 0 && H1_SA(h1) == 1 && POS(h1) == 3 && H1_SIMD(h1) == 3)
				tb.hdr[v].h1 = H1_MAKE(0, 1, 8, 1, H1_WAVE(h1));
		}
		struct wh_stats s;
		int rc = judge(&t36, &tb, &s, false);
		check(rc == WH_COVERAGE && s.waves[0][1][3] == PER && s.simd[0][1][3][3] == 0,
		      "(b') SE0 SA1 WGP3 with all its waves but none on SIMD3: FAIL exit 7");
		drop(&tb);
	}
	/* the coverage boundary: exactly min_waves passes, one fewer fails */
	{
		struct hwid_topo t = topo_of(0x3f, 0x3f);
		struct wh_stats s;
		memset(&s, 0, sizeof s);
		for (unsigned se = 0; se < 2; se++)
			for (unsigned sa = 0; sa < 2; sa++)
				for (unsigned w = 0; w < 3; w++) {
					s.waves[se][sa][w] = 64;
					for (unsigned m = 0; m < 4; m++)
						s.simd[se][sa][w][m] = 16;
				}
		memcpy(s.min_waves, s.waves, sizeof s.waves);
		memcpy(s.min_simd, s.simd, sizeof s.simd);
		s.reps = 1;
		FILE *sink = fopen("/dev/null", "w");
		int at = wh_verdict(&t, &s, &k_rules, sink);
		s.min_waves[1][1][1] = 63;
		int below = wh_verdict(&t, &s, &k_rules, sink);
		s.min_waves[1][1][1] = 64;
		s.min_simd[1][1][1][2] = 7;
		int simd_below = wh_verdict(&t, &s, &k_rules, sink);
		fclose(sink);
		check(at == WH_PASS && below == WH_COVERAGE && simd_below == WH_COVERAGE,
		      "coverage boundary: 64 waves / 8 per SIMD pass; 63 waves or 7 on one SIMD fail");
	}

	/* (b'') reached in repetition 1 only: SE0 SA0 WGP4; the sum (96 + 0) would clear 64 */
	{
		struct table r1 = make(&t36, 9, 0, 0), r2 = make(&t36, 0, 0, 4);
		struct wh_stats s;
		memset(&s, 0, sizeof s);
		wh_check(&t36, &g_ref, r1.hdr, r1.data, r1.nwaves, WPG, &s, NULL);
		wh_check(&t36, &g_ref, r2.hdr, r2.data, r2.nwaves, WPG, &s, NULL);
		printf("--- (b'') SE0 SA0 WGP4 in repetition 1 only ---" "\n");
		int rc = wh_verdict(&t36, &s, &k_rules, stdout);
		unsigned others = 0;
		for (unsigned se = 0; se < 2; se++)
			for (unsigned sa = 0; sa < 2; sa++)
				for (unsigned w = 0; w < 16; w++)
					if (hwid_wgp_active(&t36, se, sa, w) && !(se == 0 && sa == 0 && w == 4))
						others += wh_wgp_low(&s, &k_rules, se, sa, w);
		check(rc == WH_COVERAGE && s.reps == 2 && s.waves[0][0][4] == PER && s.min_waves[0][0][4] == 0 &&
		      !others, "(b'') SE0 SA0 WGP4 reached in repetition 1 only (sum 96 >= 64): FAIL exit 7, the only LOW");
		/* and two clean repetitions PASS */
		memset(&s, 0, sizeof s);
		wh_check(&t36, &g_ref, r1.hdr, r1.data, r1.nwaves, WPG, &s, NULL);
		wh_check(&t36, &g_ref, r1.hdr, r1.data, r1.nwaves, WPG, &s, NULL);
		FILE *sink = fopen("/dev/null", "w");
		rc = wh_verdict(&t36, &s, &k_rules, sink);
		fclose(sink);
		check(rc == WH_PASS && s.reps == 2 && s.min_waves[0][0][4] == PER, "(b'') two clean repetitions: PASS");
		drop(&r1);
		drop(&r2);
	}
	/* (b''') the board's --extra-wgp control: SE1 SA1 WGP4 added to the 36-CU bitmap */
	{
		struct table tb = make(&t36, 9, 0, 0);
		struct hwid_topo tx = t36;
		tx.cu_bitmap[1][1] |= 3u << 8;
		struct wh_stats s;
		int rc = judge(&tx, &tb, &s, false);
		unsigned low = 0;
		for (unsigned se = 0; se < 2; se++)
			for (unsigned sa = 0; sa < 2; sa++)
				for (unsigned w = 0; w < 16; w++)
					if (hwid_wgp_active(&tx, se, sa, w))
						low += wh_wgp_low(&s, &k_rules, se, sa, w);
		check(rc == WH_COVERAGE && low == 1 && wh_wgp_low(&s, &k_rules, 1, 1, 4),
		      "(b''') SE1 SA1 WGP4 added to the judged bitmap: FAIL exit 7, the only LOW WGP");
		drop(&tb);
	}

	/* (b'''') --judge-wgp (the bring-up's ARIEL/wgp-test-fail switch, not a control): SE0 SA1 WGP4,
	 * off at 36 CUs, added through wh_add_wgp as wgp_health_test does; the plain verdict is exit 7
	 * with that WGP's [wgp] line LOW (the line wgp-boot health-record reads) and no other LOW; an
	 * active WGP, an SE the topology lacks and WGP 16 are refused, the bitmap unchanged */
	{
		struct table tb = make(&t36, 9, 0, 0);
		struct hwid_topo tj = t36, tr = t36;
		bool added = wh_add_wgp(&tj, 0, 1, 4);
		struct wh_stats s;
		memset(&s, 0, sizeof s);
		wh_check(&tj, &g_ref, tb.hdr, tb.data, tb.nwaves, WPG, &s, NULL);
		char *out = NULL;
		size_t len = 0;
		FILE *f = open_memstream(&out, &len);
		int rc = f ? wh_verdict(&tj, &s, &k_rules, f) : -1;
		if (f)
			fclose(f);
		unsigned low = 0;
		for (unsigned se = 0; se < 2; se++)
			for (unsigned sa = 0; sa < 2; sa++)
				for (unsigned w = 0; w < 16; w++)
					if (hwid_wgp_active(&tj, se, sa, w))
						low += wh_wgp_low(&s, &k_rules, se, sa, w);
		const char *line = out ? strstr(out, "[wgp] SE0 SA1 WGP4 ") : NULL;
		const char *eol = line ? strchr(line, '\n') : NULL;
		bool line_low = line && eol && eol - line > 4 && !strncmp(eol - 4, " LOW", 4);
		check(added && rc == WH_COVERAGE && low == 1 && line_low,
		      "(b'''') --judge-wgp SE0 SA1 WGP4 (off at 36 CUs): exit 7, its [wgp] line LOW, no other LOW");
		free(out);
		bool refused = !wh_add_wgp(&tr, 0, 0, 0) && !wh_add_wgp(&tr, 2, 0, 4) && !wh_add_wgp(&tr, 0, 1, 16) &&
			       !memcmp(&tr, &t36, sizeof tr);
		check(refused, "(b'''') wh_add_wgp refuses an active WGP, a missing SE and WGP 16, the bitmap unchanged");
		/* control: the same table without the added WGP passes (the judge sees the addition) */
		check(judge(&t36, &tb, &s, false) == WH_PASS, "(b'''') control: without --judge-wgp the same run PASSes");
		drop(&tb);
	}

	/* (c) a wave on a WGP outside the bitmap (WGP_ID 9 = position 4 on SE0 SA1, which holds 0-3 at 36 CUs) */
	{
		struct table tb = make(&t36, 9, 0, 0);
		tb.hdr[5].h1 = H1_MAKE(0, 1, 9, 0, 0);
		struct wh_stats s;
		int rc = judge(&t36, &tb, &s, false);
		check(rc == WH_OUTSIDE && s.outside == 1 && s.unmapped == 0 && s.outside_ids[0][1][9] == 1,
		      "(c) one wave on SE0 SA1 WGP_ID 9 (position 4, outside the bitmap): FAIL exit 4, not unmapped");
		drop(&tb);
	}

	/* (g) the WGP_ID map */
	{
		struct table tb = make(&t36, 9, 0, 0);
		unsigned ids = 0;
		for (unsigned v = 0; v < tb.nwaves; v++)
			ids |= 1u << H1_WGP(tb.hdr[v].h1);
		check(ids == ((1u << 0) | (1u << 1) | (1u << 2) | (1u << 8) | (1u << 9)),
		      "(g) the 36-CU table's headers carry WGP_IDs 0, 1, 2, 8, 9 (the board's, 2026-12-12)");
		struct wh_stats s;
		check(judge(&t36, &tb, &s, false) == WH_PASS && s.waves[0][0][3] == PER && s.waves[0][0][4] == PER &&
		      s.waves[0][1][3] == PER, "(g) 36 CUs with WGP_IDs 8 / 9: PASS, counted at positions 3 / 4");

		/* an unmapped id: reported by its raw value, fails */
		tb.hdr[77].h1 = H1_MAKE(1, 0, 5, 2, 0);
		char *buf = NULL;
		size_t len = 0;
		FILE *mem = open_memstream(&buf, &len);
		memset(&s, 0, sizeof s);
		wh_check(&t36, &g_ref, tb.hdr, tb.data, tb.nwaves, WPG, &s, NULL);
		int rc = wh_verdict(&t36, &s, &k_rules, mem);
		fclose(mem);
		check(rc == WH_OUTSIDE && s.unmapped == 1 && s.outside_ids[1][0][5] == 1 &&
		      strstr(buf, "[outside] SE1 SA0 WGP_ID 5: unmapped") && strstr(buf, "1 on an unmapped WGP_ID"),
		      "(g) one wave on SE1 SA0 WGP_ID 5 (unmapped): [outside] line by raw id, FAIL exit 4");
		free(buf);
		drop(&tb);

		/* control: without the map the 36-CU table fails; the 24-CU table does not care */
		static const uint8_t identity[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
		tb = make(&t36, 9, 0, 0);
		struct hwid_topo tid = t36;
		tid.wgp_map = identity;
		rc = judge(&tid, &tb, &s, false);
		check(rc == WH_OUTSIDE && s.outside == 6 * PER && s.unmapped == 0 && s.outside_ids[0][0][8] == PER &&
		      s.outside_ids[0][0][9] == PER,
		      "(g) control: the 36-CU table with an identity map (8 / 9 read as positions 8 / 9): FAIL exit 4");
		drop(&tb);
		struct hwid_topo t24 = topo_of(0x3f, 0x3f), t24id = t24;
		t24id.wgp_map = identity;
		tb = make(&t24, 9, 0, 0);
		check(judge(&t24, &tb, &s, false) == WH_PASS && judge(&t24id, &tb, &s, false) == WH_PASS,
		      "(g) the 24-CU table (WGP_IDs 0-2) PASSes with the board map and with the identity map");
		drop(&tb);
	}
	/* (d) an unwritten header; an unwritten lane */
	{
		struct table tb = make(&t36, 9, 0, 0);
		memset(&tb.hdr[40], 0x6A, sizeof tb.hdr[40]);
		struct wh_stats s;
		int rc = judge(&t36, &tb, &s, false);
		check(rc == WH_HDR && s.bad_hdr == 1, "(d) one header left at the CP DMA mark: FAIL exit 3");
		drop(&tb);
		tb = make(&t36, 9, 0, 0);
		tb.hdr[42].wg ^= 1;                                      /* magic right, workgroup wrong */
		rc = judge(&t36, &tb, &s, false);
		check(rc == WH_HDR && s.bad_hdr == 1, "(d) one header with the magic but the wrong workgroup: FAIL exit 3");
		drop(&tb);
		tb = make(&t36, 9, 0, 0);
		tb.hdr[43].wave = WH_MAGIC | ((43 + 1) % WPG);           /* magic right, wave index wrong */
		rc = judge(&t36, &tb, &s, false);
		check(rc == WH_HDR && s.bad_hdr == 1, "(d) one header with the magic but the wrong wave index: FAIL exit 3");
		drop(&tb);
		tb = make(&t36, 9, 0, 0);
		uint32_t h1 = tb.hdr[41].h1;
		memset(&tb.data[41 * WH_LANES + 9], 0x6A, sizeof(struct wh_lane));
		rc = judge(&t36, &tb, &s, false);
		check(rc == WH_WRONG && only_wrong(&t36, &s, H1_SE(h1), H1_SA(h1), POS(h1), 4),
		      "(d) one lane left at the CP DMA mark: FAIL exit 6, 4 wrong words on its WGP");
		drop(&tb);
	}
	/* (f) a misdirected store: wave 476's slot holds its twin 1500's words (40 CUs: 1920 waves) */
	{
		struct hwid_topo t40 = topo_of(0x3ff, 0x3ff);
		struct table tb = make(&t40, 9, 0, 0);
		uint32_t h1 = tb.hdr[476].h1;
		memcpy(&tb.data[476 * WH_LANES], &tb.data[1500 * WH_LANES], WH_LANES * sizeof(struct wh_lane));
		struct wh_stats s;
		int rc = judge(&t40, &tb, &s, false);
		check(rc == WH_WRONG && only_wrong(&t40, &s, H1_SE(h1), H1_SA(h1), POS(h1), 4 * WH_LANES),
		      "(f) wave 476's slot holding its twin 1500's words (same seeds): FAIL exit 6, all 256 words wrong");
		drop(&tb);
	}

	printf(g_fail ? "[FAIL] %u checks failed\n" : "[ok] all checks passed\n", g_fail);
	return g_fail ? 3 : 0;
}
