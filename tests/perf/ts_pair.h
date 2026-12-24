/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4: one dispatch timed both ways in the same repetition
 * (sdk/PROPOSAL-telemetry.md, step 3; alu_test --ts both).
 *
 * The IB of one repetition, in this order:
 *   f0      ts_flushed()     CACHE_FLUSH_AND_INV_TS + L2 write-back, at the end of the pipe
 *   top     ariel_cmd_write_timestamp(TOP_OF_PIPE)     COPY_DATA, when the CP reaches it
 *           dispatch
 *   bottom  ariel_cmd_write_timestamp(BOTTOM_OF_PIPE)  RELEASE_MEM, after all earlier work
 *           CS_PARTIAL_FLUSH
 *   f1      ts_flushed()
 * RADV's interval is bottom - top (vkCmdWriteTimestamp2 around a dispatch); the flushing form's
 * is f1 - f0 (the dispatch plus the L2 write-back of what it wrote). Both read the same counter:
 * RADV subtracts a COPY_DATA timestamp from a RELEASE_MEM one (mesa 26.2.6 radv_query.c).
 *
 * The rule, per repetition: all four non-zero (the buffer is zeroed first), top < bottom (the
 * dispatch lies between them), bottom <= f1 (f1's event follows bottom's at the end of the
 * pipe), f0 < f1. NOT judged: top against f0. The CP does not wait at f0's RELEASE_MEM, so it
 * can reach the top write before f0's event retires; top - f0 is reported, signed.
 *
 * Pure C, no SDK: alu_test.c judges with it, alu_selftest.c checks it against values by hand.
 */
#ifndef ARIEL_PHASE4_TS_PAIR_H
#define ARIEL_PHASE4_TS_PAIR_H

#include <stdbool.h>
#include <stdint.h>

struct ts_pair {
	uint64_t f0, top, bottom, f1;   /* the order in the repetition's 32 bytes */
};

/* NULL if the repetition obeys the rule, else what is wrong. */
static inline const char *ts_pair_bad(const struct ts_pair *t)
{
	if (!t->f0 || !t->top || !t->bottom || !t->f1)
		return "a timestamp was not written";
	if (t->top >= t->bottom)
		return "top is not before bottom";
	if (t->bottom > t->f1)
		return "bottom is after the flushed end";
	if (t->f0 >= t->f1)
		return "the flushed start is not before its end";
	return 0;
}

#endif /* ARIEL_PHASE4_TS_PAIR_H */
