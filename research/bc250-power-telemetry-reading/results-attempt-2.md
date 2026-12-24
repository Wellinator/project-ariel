# S6: attempt 2 of runs 2, 3 and 8, and H-target (2026-11-29, ArielOS; the 2026-11-29 commit deployed)

Part of `research/bc250-power-telemetry-reading.md`; amendment 8 (H3, H4) decided what this
attempt judges before it ran. The first set: `results-runs-2-3-8.md`. Run one at a time, each
read before the next, after `set-1000 pre-clk` (`20261129-182528`); every case exit 0; the
kernel log of every case held exactly amendment 7 G9's count of `Unsupported clock type` lines
(15 / 30 / 0 / 9) and nothing else. Data, the verdict's output, H-target's and the none report:
`private/power/s6-attempt-2/`.

| Run | Folder |
|---|---|
| 2 (1000) | `20261129-182547-perf-smuread` |
| 3 (2000) | `20261129-182707-perf-smuread` |
| 8 | `20261129-182815-perf-smuread` |

## query (QueryGfxclk, 0x0F): VERDICT MIXED (rule 9), attempt 2 and the last

Every data check holds now, the noise bound included (`rd-ctl-1000-query`: held-out 0.001076
against the training 0.001195); K1-K6 as required. query's S6 verdict is this one (H4): the second and last try, after the first set's FAIL.

| Point | `v_L` | `v_H` | L-clk / L-req | H-clk / H-req | disc |
|---|---|---|---|---|---|
| 1000 | 1000 | 1000 | pass / pass (anchor) | pass / pass | L no, H no |
| 2000 | 2000 | 2000 | **fail** (Rc 1.004652, tc 0.003915) / pass | **fail** (Lc 1.006414, hc 0.002240) / pass | L no (gL -0.004631), **H yes** (0.993627) |

Ramp: clk 1464, req 0, none 142 (320-322 discriminating reads a repetition, 24 values); lag
+0.0 ms. Disturbance: NONE in the steady, load and ramp cases; the ramp's `arrive` SEEN in
repetition 2. The same picture as freq's: the request at both steady points, light and full load;
the clock through the ramp. H-target (H3) is written for freq only and is not judged on query.

## freq (GetGfxclkFrequency, 0x37): MIXED again (a replication; S6's verdict stays the first set's)

Every data check holds; K1-K6 as required. 2000: L-clk fails (Rc 1.004739, tc 0.004184), H-clk
fails (Lc 1.006366, hc 0.002370), H-disc yes (0.993674); every read of every steady and load
case answers exactly 1000 or 2000. Ramp: clk 1415, req 0, none 161; lag +0.0 ms; `arrive` SEEN in
repetition 4 (1 ms gaps: none).

## H-target (amendment 8 H3, judged here for the first time): SUPPORTED

`python -I tests/perf/smuclk_target.py <run2> <run3> <run8>`:

- **T1 holds:** every read of `rd-ctl-P-freq` and every read under load of `rd-load-P-freq`
  answers exactly P at 1000 and 2000; H-disc holds at 2000.
- **T2 holds:** v never falls; 22-23 changes a repetition; the median interval between changes
  is 0.997-0.999 ms (band 0.8-1.2).
- **T3 holds:** every discriminating ramp read (304-321 a repetition) is inside `[lo', hi]`,
  each one counted.

So 0x37 answers **a set point that ramps from 1000 to 2000, sampled and held about 1 ms, which
the clock follows; the load's drop at a fixed set point (0.63 % at 2000) is not in the answer**.
Section 6's class stays MIXED. H-target is a finding next to it, not a seventh class.

## Reported (not judged)

- The none report (`smuclk_none_report.py`, H1's) on attempt 2: freq 161 none, all below the
  band, in the ramp's first half (61, 60, 23, 9 and 8 in tenths 1-5); query 142, all below, the
  same tenths. This is the same place as the first set's.
- The ramp from `t1` to the arrived window took 22.89-22.91 ms for freq and 22.89-22.93 ms for query in this session (one repetition
  22.16), against 21.88-21.96 ms in the first set: a 1 ms difference between sessions, as the
  old note says (S4 too). Not explained.

## What follows

- S6's question is answered for the policy. 0x37 reports the ramped set point (H-target judged); 0x0F shows the same (T1-T3 applied to it after the data, all hold: not a judgment). Neither
  shows the load's drop in clock. Reading the clock the PS5's way (S9) needs the sensor
  (`clksw.s`-style counting) or a model of the drop, which S7+S8 measures.
- The mutants of the verdict and of H-target (G7, H5): done (2026-11-29); the review passed.
