// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: CPU self-test of the ALU kernel reference (alu_ref.h). No GPU.
 *
 *   alu_selftest [--threads N] [--iters N]
 *
 * Checks, on the parameters tests/plans/perf-alu.tests uses (a = 0.7182818, seeds 0x1234 + rep):
 *   1. known answer: fused and split differ where they must: x = a = 1 + 2^-23,
 *      r = -(1 + 2^-22): fused gives 2^-46, split gives 0 (the product's low bits are rounded
 *      away). Proves the reference really computes both modes (no contraction by the C compiler).
 *   2. the "no denormals" premise: every intermediate accumulator value is either 0 or
 *      >= FLT_MIN, and finite. Then FTZ and denormal-keeping FLOAT_MODEs give the same results.
 *   3. discrimination: fused and split results differ for most threads (else the board check
 *      could not tell which arithmetic ran; ~86% here: each accumulator differs with p ~ 0.22
 *      after rounding, and the XOR of 8 shows any of them); a reference with the seed off by one differs for
 *      almost every thread (else a stale result from an earlier repetition would pass).
 *
 * Exit codes: 0 ok, 3 a check failed.
 */
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "alu_ref.h"
#include "calib.h"
#include "ts_pair.h"

static unsigned g_fail;

static void check(int ok, const char *what)
{
	printf(ok ? "[ok]   %s\n" : "[FAIL] %s\n", what);
	g_fail += !ok;
}

int main(int argc, char **argv)
{
	unsigned threads = 4096, iters = 1024;
	static const struct option lo[] = {
		{ "threads", required_argument, 0, 't' },
		{ "iters", required_argument, 0, 'i' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		if (c == 't')
			threads = (unsigned)strtoul(optarg, NULL, 0);
		else if (c == 'i')
			iters = (unsigned)strtoul(optarg, NULL, 0);
		else
			return 1;
	}
	const float a = 0.7182818f;      /* e - 2: a full mantissa, so x * a almost never is exact */

	/* 1. known answer */
	float e = ldexpf(1.0f, -23), one_e = 1.0f + e, r = -(1.0f + 2.0f * e);
	float fu = alu_madd(one_e, one_e, r, ALU_FUSED), sp = alu_madd(one_e, one_e, r, ALU_SPLIT);
	printf("[info] (1+2^-23)^2 - (1+2^-22): fused %a, split %a\n", fu, sp);
	check(fu == ldexpf(1.0f, -46) && sp == 0.0f, "known answer: fused = 2^-46, split = 0");

	/* 2 + 3, threads spread over a 4096-workgroup grid, as the board run */
	unsigned stride = (4096u * ALU_WG) / threads;
	unsigned differ = 0, seed_differ = 0, denorm = 0, nonfin = 0;
	float min_all = FLT_MAX;
	for (unsigned rep = 0; rep < 2; rep++) {
		uint32_t seed = 0x1234u + rep;
		for (unsigned k = 0; k < threads; k++) {
			uint32_t i = k * stride;
			float mn1, mn2;
			int nf1, nf2;
			uint32_t f = alu_ref_thread(i, iters, seed, a, ALU_FUSED, &mn1, &nf1);
			uint32_t s = alu_ref_thread(i, iters, seed, a, ALU_SPLIT, &mn2, &nf2);
			uint32_t o = alu_ref_thread(i, iters, seed + 1, a, ALU_FUSED, NULL, NULL);
			differ += f != s;
			seed_differ += f != o;
			float mn = mn1 < mn2 ? mn1 : mn2;
			denorm += mn < FLT_MIN;
			nonfin += nf1 || nf2;
			if (mn < min_all) min_all = mn;
		}
	}
	unsigned n = 2 * threads;
	printf("[info] %u threads x %u iterations, a = %g, 2 seeds: smallest positive intermediate %a "
	       "(FLT_MIN %a)\n", n, iters, a, min_all, FLT_MIN);
	char msg[200];
	snprintf(msg, sizeof msg, "no denormal intermediate (%u threads below FLT_MIN), none NaN/inf (%u)", denorm, nonfin);
	check(!denorm && !nonfin, msg);
	snprintf(msg, sizeof msg, "fused and split results differ in %u of %u threads (need > 50%%)", differ, n);
	check(differ * 2 > n, msg);
	snprintf(msg, sizeof msg, "seed + 1 changes %u of %u results (need > 99%%)", seed_differ, n);
	check(seed_differ * 100 > n * 99, msg);

	/* the calibration rule (calib.h): R = 18181.4 us at 1000 MHz, 1 % */
	{
		/* the two locked runs' extremes (20261106-093255-phase4-clock): inside */
		const uint64_t locked[] = { 18177500, 18181400, 18186800, 18176000, 18189100 };
		struct calib_result r = calib_judge(locked, 5, 18181.4, 1.0);
		snprintf(msg, sizeof msg, "calib: the locked runs' extremes are inside 1 %% of R (%u outside, %+.3f %% .. %+.3f %%)",
			 r.outside, r.min_dev_pct, r.max_dev_pct);
		check(r.outside == 0 && r.min_dev_pct > -0.04 && r.min_dev_pct < -0.02 && r.max_dev_pct > 0.03 &&
		      r.max_dev_pct < 0.05, msg);
		/* control: one repetition in the fast state (2 GHz, 9175.5 us, 20261106-081357) among locked ones */
		const uint64_t one_fast[] = { 18181400, 18182000, 9175500, 18180000 };
		r = calib_judge(one_fast, 4, 18181.4, 1.0);
		snprintf(msg, sizeof msg, "calib control: one fast-state repetition is caught (%u outside, min %+.1f %%)",
			 r.outside, r.min_dev_pct);
		check(r.outside == 1 && r.min_dev_pct < -49.0, msg);
		/* boundary by hand: R = 1000 us, 1 %: 990.0 and 1010.0 inside, 989.9 and 1010.1 outside */
		const uint64_t edge[] = { 990000, 1010000, 989900, 1010100 };
		r = calib_judge(edge, 4, 1000.0, 1.0);
		snprintf(msg, sizeof msg, "calib: the 1 %% boundary (990.0 and 1010.0 us in, 989.9 and 1010.1 out: %u outside)",
			 r.outside);
		check(r.outside == 2, msg);
	}

	/* the two-forms rule (ts_pair.h), by hand; each control breaks one relation */
	{
		const struct ts_pair good = { 1000, 990, 2000, 2010 };  /* top before f0: allowed */
		const struct ts_pair c[] = {
			{ 1000, 1010, 0, 2010 },        /* bottom not written */
			{ 1000, 2000, 2000, 2010 },     /* top == bottom */
			{ 1000, 1010, 2020, 2010 },     /* bottom after f1 */
			{ 2010, 1010, 1500, 2010 },     /* f0 == f1 */
		};
		const char *want[] = { "not written", "top is not before", "bottom is after", "flushed start" };
		check(!ts_pair_bad(&good), "ts_pair: a good repetition passes (top before f0 is not judged)");
		for (unsigned i = 0; i < 4; i++) {
			const char *why = ts_pair_bad(&c[i]);
			snprintf(msg, sizeof msg, "ts_pair control %u: caught (%s)", i, why ? why : "NOT caught");
			check(why && strstr(why, want[i]), msg);
		}
	}

	printf(g_fail ? "[ERROR] %u check(s) failed\n" : "[ok] all reference checks passed\n", g_fail);
	printf("[end] exit code %d\n", g_fail ? 3 : 0);
	return g_fail ? 3 : 0;
}
