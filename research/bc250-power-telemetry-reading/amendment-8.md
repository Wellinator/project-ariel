# S6, amendment 8: after runs 2, 3 and 8 (2026-11-29, before attempt 2)

Part of `research/bc250-power-telemetry-reading.md` (amendments 1-7 in this folder; the first
set's results: `results-runs-2-3-8.md`). Amendment 7 G6 asks for an amendment before any run
after a MIXED or FAIL verdict. This one is written after the first set's data were seen and
before attempt 2 (H4) and the code of H3 are built. Every rule not named here stands.

## H1. Where the ramp's reads lie (a report of data already seen, not a rule)

`tests/perf/smuclk_none_report.py RUN2 RUN3 RUN8` runs the verdict's judge as the verdict does
and prints each discriminating read of `rd-sw-1000-2000-freq` with its time after `t1`, `u = v /
v_B` and the clk band. On the first set:

- **All 124 none reads lie below the band** (the answer is under the sensor's clock), 0 above.
  The shortfall below the band's lower edge: median 0.056 %, largest 0.257 %.
- **They lie in the first half of the ramp**: by tenth of `t1` to the arrived window, 54, 26,
  26, 15 and 3 in tenths 1-5, none later (the step of the answer is largest relative to the
  level there).
- **The answer changes about once a millisecond.** In each repetition it takes 23 values on the
  way up, each 41-44 MHz above the one before; the time between the first reads showing two
  successive values is 0.96-1.03 ms in every interval except the first, which starts at the
  ramp's arbitrary phase (0.66-0.71 ms; repetition 4: 1.02 then 0.66). The values differ between
  repetitions (1427, 1427, 1427, 1425, 1432 for the tenth value): not a fixed grid of
  frequencies but a sample of a ramp, held about 1 ms. S4's ramp is about 44 MHz/ms (BOARD-FACTS).
- So a none read is a read late in a hold, when the clock has already risen past the held value
  by more than the band. Section 4's clk band has no room for a hold; this is why the ramp
  rule gave none, not a third behaviour.

## H2. freq: no new point and no run 9 (G6)

G6 asks which of 1250, 1500, 1750, 1000b or run 9 runs. **None**:

- At both steady points every read answers the set clock exactly, at light and full load; a
  steady point between them can show only the same (or a third behaviour that neither CLOCK nor
  REQUEST predicts: section 6 would still not close the question).
- The ramp passes through every clock from 1000 to 2000 already (G1); run 9 (down, and 1000 ->
  1250) adds ramps of the same rules.
- What the policy needs is judged: at 2000 the full load lowers the sensor's clock 0.63 % and the
  answer does not move (H-clk fails, Lc 1.006322 against hc 0.002291).

**freq's S6 verdict is the first set's: MIXED.** The hypothesis below is not one of section 4's
and adds a finding beside it; it never changes section 6's class.

## H3. The hypothesis H-target (written after the first set; judged only on attempt 2)

**H-target:** 0x37 answers the firmware's own ramped set point, sampled and held about 1 ms; the
clock follows that set point, and the load's drop at a fixed set point is not in the answer.

It fits every fact of the first set and was built from them, so it is **judged only on attempt
2's data** (H4), with these rules, after section 6's verdict of attempt 2 is computed and only
if that verdict reached rules 4-9 (no FAIL); otherwise "H-target: not judged". `T` below are
on the GPU's tick line (G5).

- **T1, the steady answer is the request, the clock moves:** every read of `rd-ctl-P-freq` and
  every read under load of `rd-load-P-freq` answers exactly P, at 1000 and at 2000; and H-disc
  holds at 2000 (the load moved the clock by more than the tolerances).
- **T2, the hold:** in each repetition of `rd-sw-1000-2000-freq`, over window 2's reads from
  `t1` to the arrived window: `v` never falls; it changes at least 15 times (22 seen; about 21
  for a 22 ms ramp held 1 ms); a change's time is the midpoint between the last read with the
  old value (`tb`) and the first with the new one (`ta`); the median of the intervals between
  successive changes, the first excluded, lies in **[0.8, 1.2] ms** (0.96-1.03 seen; the band is
  wide enough for the selftest's 0.2 ms reads and narrow enough to refuse 0.5 ms and 2 ms).
- **T3, the held value is a past clock:** every discriminating ramp read (section 6's, the same
  set) has `lo' <= u <= hi`, with `hi` section 6's (`q_post / q_B (1 + eB)`) and `lo'` = `q_pre /
  q_B (1 - eB)` of the read's span moved **1.2 ms earlier** (the hold's band); a read whose moved
  windows are not defined is not counted, and at least 90 % of the discriminating reads must be
  counted in each repetition.

**H-target: SUPPORTED** when T1, T2 and T3 hold; else **NOT SUPPORTED (T1 / T2 / T3)**, naming
each rule that failed. Either is a finding recorded beside freq's MIXED.

`tests/perf/smuclk_target.py RUN2 RUN3 RUN8` judges it. On the first set it gives SUPPORTED
(22 changes a repetition, median interval 0.998-0.999 ms, every discriminating read inside
`[lo', hi]`): by construction, the rules were read off these data, so this is not a judgment.

The selftest (`smuclk_target.py --selftest`, 7 checks when written, 13 after the mutation run, in `make -C tests/perf check`) shows each rule seeing what it is for, on section 9's synthetic
board:

| World | v | T1 | T2 | T3 | Outcome |
|---|---|---|---|---|---|
| held target | steady and load P; ramp `2000 f(tu) / f(B)`, `tu` the last 1 ms tick | hold | hold | hold | SUPPORTED |
| held clock | as held target, but steady and load `P f / q_L(P)` (light P, load lower) | **fail** | hold | hold | NOT SUPPORTED (T1) |
| true clock | section 9's | **fail** | **fail** | hold | NOT SUPPORTED |
| true request | section 9's | hold | **fail** | **fail** | NOT SUPPORTED |
| target, no hold | as held target, `tu` the read's middle | hold | **fail** | hold | NOT SUPPORTED (T2) |
| target, 2 ms hold | as held target, ticks of 2 ms | hold | **fail** | **fail** | NOT SUPPORTED |

## H4. query: attempt 2 of runs 2, 3 and 8, and the last one

The FAIL (instruments) of the first set, located (report): `rd-ctl-1000-query`'s held-out
worst is four windows of repetition 4 (two distinct windows, reads 5901-5915 and 6239), each 32
intervals with `dr` 26804 ticks, one `s_memrealtime` step (4 ticks) shorter than the 26808 of
the next worst; the training extreme with its reader step reaches 0.001048. It is section 5's
"two fail": a held-out window two lattice steps past the training extreme. Whether a
disturbance lies there is not known: the verdict stops at rule 1 before its disturbance report,
and none was computed for this case after the fact.

- **Not pooled.** A bound over both messages' cases would be a rule changed after it failed.
- **Attempt 2:** runs 2, 3 and 8 again, in that order, one at a time, each read before the next,
  with the plan, `smuclk_test` and the verdict of section 6 unchanged (the 2026-11-29 commit's rules; the only
  new code is H3's, reported beside). All three, not run 2 alone: section 6 judges the three runs
  together, and one session keeps their levels comparable.
- **query's S6 verdict is attempt 2's.** There is no attempt 3: if attempt 2 is a FAIL again,
  query closes S6 at FAIL (instruments), and the bound's sample size goes to S7's design (more
  repetitions, or a pooled bound written before its data).
- freq on attempt 2: section 6's class is reported as a replication of the first set's MIXED (a
  different class is stated as such, not substituted); H-target is judged on it (H3).
- The rule's chance of failing on a bounded noise was never computed for 5 repetitions; it is
  not computed now. Stated as a weakness of the instrument.

## H5. Order

This text, then H3's rules and selftest in the verdict (committed before attempt 2), then
attempt 2 (runs 2, 3, 8, the kernel log read after each as G9), then the mutants of the verdict
(G7: once, at the end of S6's parts; H3's rules included), then one review, then landing.
