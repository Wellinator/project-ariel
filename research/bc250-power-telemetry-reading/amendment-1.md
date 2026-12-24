# S6, amendment 1: readings the build fixed (2026-11-28, before any S6 run)

Part of `research/bc250-power-telemetry-reading.md` (the design, at its 500-line limit, so
amendments live here, as S4's do in `research/bc250-power-clock-switch/`). Written before any S6
run: no data has been seen. Each item below resolves a place where the design's text allows two
readings or contradicts itself. No rule, threshold or class changes.

## A1. The window has 113 reads (section 8, "The window (H2)")

The text: "gaps ... of 0, 2, 5, 10, 20, 50, 100 ms cycled in that order 16 times (112 reads,
about 3 s ...)". Sixteen cycles of seven gaps are 112 gaps, and a gap lies between two reads,
so they need 113 reads; 112 reads give 111 gaps and leave the 100 ms group with 15. Read as:
`pm-window-idle` makes **113** `pm_metrics` reads; read 0 has no gap and belongs to no group;
reads 1..112 have the gaps in the cycle's order, so **every group holds 16 reads**. `G_k`,
`dur_k / G_k` and `cont_k` are defined for k >= 1. A window file whose groups do not each hold
16 reads fails a data check. Found by the `pm_sample --window` build (its count check).

## A2. `rd-idle-P` runs two invocations (sections 3, 9, 10)

Section 3: "`smuclk_test --idle`: 256 reads of each file back to back, then 64 of each 20 ms
apart"; section 9: "`--file freq` or `--file query` (the one file it reads)"; section 10's run
1 row names one case `rd-idle-P`. Read as: the case `rd-idle-P` runs `smuclk_test --file freq
--idle` and then `smuclk_test --file query --idle` (one file per invocation, freq first, the
second only if the first exits 0), leaving `rd-idle-P-freq.bin` and `rd-idle-P-query.bin`. No
read of one file lies between two reads of the other. The case is reported only (section 5's
table), so section 4's one-file rule for judged cases is kept anyway.

## A3. The mid-read windows (section 8, "Reported, not judged")

The text: "`pm-window-freq` and `pm-window-query`, the 50 ms gap with one read of that file in
its middle, against the plain 50 ms group". The count is not stated. Read as: **17**
`pm_metrics` reads with 16 gaps of 50 ms (the plain group's 16, A1), and in every gap one read
of that file 25 ms after the previous `pm_metrics` read ends; the rest of the gap is slept so
the next read starts 50 ms after the previous one ended. Reported only.

## A4. The order the parts are built (section 9)

Section 9 lists the parts "to build (offline, before the runs)". Read as: before the runs that
use them. Run 0's checks (section 3) are complete on their own, so run 0's parts were built
first (2026-11-28): `smuclk_test --once`, `pm_sample --once`, `smuread_dbg.sh`, the run-0 cases
and `smuclk_judge.py --run0`; then run 1's (`--idle`, `--run1`). Runs 2-11 start only when every
part of section 9 they use is built and reviewed, the verdict of sections 4-8 included.

## A5. `pm_judge.py`'s readings of section 8

Each where the text allows two readings; the judge (`tests/perf/pm_judge.py`) and its selftest
follow these.

- The wrap (line "the sequence `gpu_metrics` (a fetch), `power1_input` (its cached copy, within
  1 ms)"): only pairs whose hwmon read ends less than 1 ms after the `gpu_metrics` read began are
  judged, as the identities; later pairs are reported.
- "`wrap` (k = 1)": strict, so a pair matched only by k = 2 is REFUTED. "REFUTED: any judged
  pair otherwise" is tested before NOT JUDGED: a wrong pair at 64.255 W or less with no pair at
  66.000 W or more is REFUTED.
- The window's control ("required for an H2 verdict"): when rule 1 holds and the shifted-gap
  control does not fail, the class is **NOT PROVEN** (H2's rule held, its control did not fail),
  never H2.
- The stale-buffer data check ("for reads 5 ms or more apart"): the measured gap, from read k-1's
  end to read k's start, at least 5 ms; judged on `pm-window-idle`, reported on the mid-read
  windows.
- R-c ("in every fetch"): the `Current` half of every `pm_metrics` read of every case, the
  windows included.
- The rails' class when R-c passes and R-a or R-b has no load data (run 11 not run): **NOT
  JUDGED**, with R-c's result printed.
- An identity whose control fails no judged pair: "holds, not discriminating (unproven)", as the
  text says; it is not a data FAIL.
- `CurrentSocketPower` against `power1_average` (reported, not judged): not collected. The pairs
  read `power1_input` only, and a `power1_average` read in the sequence would change what the
  identities' cached copy is. Dropped from the report.

## Open, to fix before run 8 (not decided here)

- K1's `s`: "if run 1's median span `len` (with `2 w`) is longer than 0.5 ms". Neither whether
  the median pools both points, both files and both parts, nor whether `w` enters once or twice
  on each side, is stated. `smuclk_judge.py --run1` reports the median over every read plus
  `2 w` (S4's largest `w`, 25.8 us); the rule is written here before run 8.
- Section 10's timeouts ("as S4 (60 s a case)"): the plan gives 30 s to the cases that last
  about 3 s or less (`set-*`, `rd-idle-*`). A timeout ends a case as a FAIL, never a pass.
