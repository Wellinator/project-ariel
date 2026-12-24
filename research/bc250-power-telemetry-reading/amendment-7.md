# S6, amendment 7: two points, and what was open before run 8 (2026-11-29, before runs 2-9)

Part of `research/bc250-power-telemetry-reading.md` (amendments 1-6 in this folder). Written
before any of runs 2-9 and before their programs' new modes (`smuclk_test --load`, the verdict of
sections 4-7 in `smuclk_judge.py`) are built. The author's decision of 2026-11-29 ("accelerated
but safe", `docs/DECISIONS.md`) cuts S6 to what the policy needs. Every rule not named here
stands as written.

## G1. The points: 1000 and 2000 (section 10, runs 2-7)

Runs 2-7 become **run 2 (P = 1000) and run 3 (P = 2000)**, each with section 10's line for
runs 2-7 unchanged. Runs 4-7 (1250, 1750, 1500, 1000b) are not run unless G6 says so.

Checked against sections 4-6, hypothesis by hypothesis (the claim: no rule needs a third point):

- **L rules.** 1000 is the anchor (`Rc(1000) = Rr(1000) = 1` by construction). Section 4
  expects L-disc at 2000 only (the light ratio's departure from `P / 1000` is largest there,
  -0.45 % against tolerances of at least 0.30 %). 1250-1750 were never expected to discriminate.
- **H rules.** Section 4 expects H-disc at 1500-2000 and the largest margin at 2000 (-0.59 %
  against 0.20 %). 1500 and 1750 would repeat the same test with smaller margins; no hypothesis
  of section 4 is separated by them and not by 2000.
- **Proportionality between the points.** A reading equal to the clock at 1000 and 2000 but not
  between them (a non-linear scale, a limit, a staircase) is not hidden by dropping 1250-1750:
  the 1000 -> 2000 ramp (run 8) passes through every clock between them, and ramp-clk judges
  `v_k / v_B` against the sensor at every discriminating read. The staircase world of section 9
  stays in the selftest, on two points.
- **MOVE** uses 1000 and 2000 only (unchanged). **K3** fails at every point but 1000
  (unchanged: 2000 is the point it judges).
- **K2** (nearest other point): with two points each is the other's nearest. K2 then shows only
  that the rule tells 1000 from 2000 (a 2x gap, not section 4's 14-25 %). This weakening is
  stated, not compensated: the fine separation is L-disc's and H-disc's margins and K1.
- **Lost, not judged:** the anchor's repeat (1000b: a drift of the steady levels between the
  first and last steady run), and the load drop at 1250-1750 (section 12 adds them).

`smuclk_judge.py` takes the steady points as `{1000, 2000}`; a missing one is a data FAIL. "At
every point" in sections 5-6 means at every point of that set. H-disc is expected true at 2000
and false at 1000 (the selftest asserts this at integer-MHz resolution, in place of "true at
1500-2000 and false at 1000-1250").

## G2. Run 8 kept, run 9 deferred

Run 8 runs as section 10 lists it. Run 9 (`rd-sw-2000-1000-<f>`, `rd-sw-1000-1250-<f>`) is not
run unless G6 says so; it would also need a 1250 steady run (its B tolerances). Rules 6 and 7's
"every discriminating ramp read (both ramp cases)" reads "of the ramp cases run". The minimum of
rule 5 and K1 were on `rd-sw-1000-2000-<file>` only already.

## G3. The read gap (section 4, decided by run 1)

Run 1's shortest read is 14.63 us (`results-runs-1-10-11.md`), below the 24.4 us a 4096-read
window needs. As section 4 says, the ramp cases (`rd-sw-1000-2000-freq`, `rd-sw-1000-2000-query`)
run with `--gap-us 25`; `rd-sw-1000-2000-freq-g1000` with `--gap-us 1000`; the steady cases
(`rd-ctl-P-<f>`) and the load (`rd-load-P-<f>`) read back to back (gap 0). The data check that
the second window ended by its time (past `t1 + 100 ms`), not by the cap, stays.

## G4. K1's `s` (section 6; amendment 1, "Open")

`len = tb - ta + 2 w`, `w` = S4's largest `w` (25.8 us), once at each end of the span. The
median is **pooled**: every read of run 1 (both points, both files, burst and spaced), as
`smuclk_judge.py --run1` reports it: 20.02 us + 51.6 us = 71.6 us. Every other reading gives
the same outcome: the largest per-point, per-file median is 23.19 us (74.8 us with `2 w`) and
even the longest single read, 401.14 us, gives 452.7 us; all are below 0.5 ms. So **`s` = 2 ms**.

## G5. Time units and timeouts

- **The verdict's times are on the GPU's 100 MHz line** (ticks x 10 ns): `ta`, `tb`
  (`AMDGPU_INFO_TIMESTAMP`), the epoch, the spans, `s`, F, the windows' ends (`t1 + 100 ms`) and
  the load's `min r0 + 1 ms`. Every rule is a ratio or a comparison on that one line, so
  amendment 6's 0.186 % does not change any class. Real time (x 1 / 0.998135, amendment 6 E4) is
  reported beside the times, never judged. `s` = 2 ms is 2.0037 ms real; it is a choice either way.
- **Timeouts** (section 10, "as S4 (60 s a case)"): 30 s for the cases that last about 3 s or
  less (`set-*`, `rd-idle-*`, `dbg-*`), 60 s for every GPU case (`ctl-*`, `rd-ctl-*`, `load-*`,
  `rd-load-*`, `stall-*`, `sw-*`, `rd-sw-*`). A timeout ends a case as a FAIL, never a pass.

## G6. When more points or run 9 are run

Only when the verdict on runs 2, 3 and 8 is **INCONCLUSIVE or MIXED** for a message, or H-disc
fails at 2000 (the load drop resolved nowhere). Then a new amendment, written before that run,
names which of 1250, 1500, 1750, 1000b or run 9 and why. FAIL (instruments or reading not
bounded) is fixed in the instruments, not with more points. CLOCK, REQUEST and NEITHER close
the message's question.

## G7. Mutation once

The mutated copies of section 9 (`smuclk_judge.py`) run once, at the end of S6's parts, not per
amendment (`docs/DECISIONS.md`, 2026-11-29). The selftest worlds and controls are required for
every rule before any judged run.

## G8. `smuclk_test --load` (part 7): the repetition and its file (section 9)

Section 9 asks for "S3b's `alu_aco_clock.asb`, 4096 workgroups, records, S4's epoch brackets
around it". S4's bracket is a one-wave dispatch of `clksw.s` between two `tsc()` reads; this
mode loads one blob only, so its brackets are amendment 2's (one workgroup of the same
`alu_aco_clock.asb`, `iters` 1, its own records region), stamped with `tsc()` (not
CLOCK_MONOTONIC) and stored in S4's bracket record `{ t_a, r_e, m_e, t_b }` with `r_e` = the
record's `r0` and `m_e` its `m0`. They play S4's role exactly: one GPU stamp of `s_memrealtime`
and `s_memtime` between two TSC reads, so S4's epoch (the intersection over 16 brackets) and
K4's same-rate check apply unchanged.

One repetition (5 a case, `--reps`): S4's writer sets P (`vc 0 P 1000`, `c`; settle 500 ms, as
S4's sampler at its start); 8 brackets; the dispatch (4096 workgroups, `iters` 65536, seed
`SEED0 + k`, `c0` / `c1` by RELEASE_MEM before and after it, as `pm_sample --load`); `t_sub` =
`tsc()` right after the submit; reads of the one file back to back until the fence (end 3) or
8192 reads (end 2), the fence checked after each read; then the fence waited for (5 s), `t_f` =
`tsc()`; 8 brackets; the checks (S3b's records, `c0 < c1`, guards); the file `PREFIX-r<k>.bin`.
`--no-reads` (case `load-P`): the same with no read (file 2, bit 16). The stop rule is
amendment 3 B2's: after the first failed read no further read, the dispatch waited for, the
brackets after it run, the file written (end 4), exit with the read's code, no further
repetition. Refused: a clock outside 1000-2000 or not a plain integer, any voltage option.

SMC1 **mode 4**, little-endian: the 32-byte header as mode 3's with mode 4, word 6 = P (MHz)
in place of `gap_us`, word 7 the window word (bits 0-7 the one window's end, bit 16
`--no-reads`); then `csw_bytes` bytes of the load part: u32 magic 0x31444C41 ("ALD1"), u32
groups (4096), u32 iters (65536), u32 brackets (16), u64 `t_sub`, u64 `t_f`, u64 `c0`, u64 `c1`
(48 bytes), then 16 bracket records of 32 bytes (8 before, 8 after, in order), then the 4096
records of S3b, 64 bytes each, as the GPU wrote them (`alu.comp -DARIEL_CLOCK`: magic, workgroup,
iters, pad, u64 m0, r0, m1, r1, pad); then the reads as mode 3's (32 bytes each).

The judge's under-load rule (section 5) uses the records' `r0`; a read's span is placed on that
line with the epoch from the 16 brackets (section 4).

## G9. Points the verdict's build fixed (before runs 2, 3 and 8)

- **The kernel log per case** (section 7: "3 per `pp_od_clk_voltage` read by `clksw_test` /
  `smuclk_test`"): `ctl-*`, `stall-*`, `rd-ctl-*` 15 (one read a repetition, S4's count,
  `perf-clksw.tests`), `sw-*`, `rd-sw-*` 30 (two reads a repetition), `load-*`, `rd-load-*` 0
  (`smuclk_test --load` writes the file and never reads it; writes print no line: S4's ctl
  cases write A and show 3 lines, their one read's), `set-*` 9, `dbg-*`, `rd-idle-*` 0. Any other
  count or line is section 7's stop.
- **The noise-bound check against a Gaussian tail** (section 9, "S4's seeds rule", 16 of 20
  seeds caught): a message has 4 noise-bounded measures (`v`'s), S4 had 6; the selftest's seeds
  1-20 give 13 of 20. The rule's 16 was S4's for its measure count; a bar for 4 measures was not
  fixed before the result was seen, so none is asserted now: the selftest asserts that each
  FAIL there is the check's own, and reports 13 / 20. A weakness, stated: the check is shown to
  see an unbounded noise, not how often.
- **Readings of the text** used by `smuclk_verdict.py` (no class depends on another reading in
  the selftest's worlds): section 7's "the second window ended by its time" is amendment 3 B1's
  end code 1; K6's "a read between `leave` and `arrive`" is a read span inside
  `[r_leave, r_(arrive - 1)]` of wave 0; the window ratios are plain `dm / dr` sums over the
  windows' intervals (section 4); the ramp's reads are window 2's with `ta >= t1` and before
  the arrived window, with defined windows; K4 is S4's C4 and K5 S4's C3 from `clksw_judge`'s
  own judge on the run's S4 cases; the stall detector on `rd-ctl-*` is S4's on the whole wave;
  the ramp's disturbance compares wave 0's `arrive - t1` with `sw-1000-2000`'s range widened by
  the median sample interval.
