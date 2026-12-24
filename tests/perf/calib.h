/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4: the clock calibration's rule (sdk/PROPOSAL-telemetry.md, option 2A).
 *
 * A locked plan proves its clock state with the ALU kernel: EVERY repetition must time within
 * +-tol % of the reference R measured locked at that frequency (min and max, not only the p50:
 * a p50 alone passes a run where a few repetitions ran in the other state). At 1000 MHz
 * R = 18181.4 us (run 20261106-093255-phase4-clock, calib-ref p50; tests/perf/README/timestamps-telemetry-clock.md), tol = 1 %:
 * the two locked runs spread -0.03 % / +0.04 % around R, the fast state is about R / 2 (-50 %).
 *
 * Pure C, no SDK: alu_test.c judges with it, alu_selftest.c checks it against values by hand.
 */
#ifndef ARIEL_PHASE4_CALIB_H
#define ARIEL_PHASE4_CALIB_H

#include <stdint.h>

struct calib_result {
	unsigned outside;       /* repetitions outside +-tol % of R */
	double min_dev_pct;     /* (min - R) / R, in % */
	double max_dev_pct;     /* (max - R) / R, in % */
};

/* times in ns, n > 0, expect_us > 0, tol_pct >= 0. */
static inline struct calib_result calib_judge(const uint64_t *ns, unsigned n, double expect_us, double tol_pct)
{
	struct calib_result r = { 0, 0.0, 0.0 };
	double ref = expect_us * 1e3;
	for (unsigned i = 0; i < n; i++) {
		double dev = ((double)ns[i] - ref) / ref * 100.0;
		if (dev < -tol_pct || dev > tol_pct)
			r.outside++;
		if (i == 0 || dev < r.min_dev_pct)
			r.min_dev_pct = dev;
		if (i == 0 || dev > r.max_dev_pct)
			r.max_dev_pct = dev;
	}
	return r;
}

#endif /* ARIEL_PHASE4_CALIB_H */
