# S6: runs 2, 3 and 8 and the verdict (2026-11-29, ArielOS; the 2026-11-29 commit deployed)

Part of `research/bc250-power-telemetry-reading.md` (amendment 7: two points, run 9 deferred).
Run one at a time, each read before the next; every case exit 0; the kernel log of every case
held exactly amendment 7 G9's count of `Unsupported clock type` lines (15 / 30 / 0 / 9) and
nothing else. Judged by `python -I tests/perf/smuclk_verdict.py` (selftest 105 checks) over the
three runs. Data and the verdict's full output: `private/power/s6-runs-2-3-8/`.

| Run | Folder | Cases |
|---|---|---|
| 2 (1000) | `20261129-165100-perf-smuread` | ctl, rd-ctl freq / query, load, rd-load freq / query, rd-idle |
| 3 (2000) | `20261129-165222-perf-smuread` | the same at 2000 |
| 8 | `20261129-165328-perf-smuread` | ctl-1000 / 2000, the six stall cases, sw-1000-2000, rd-sw-1000-2000 freq / query / freq-g1000 |

## freq (GetGfxclkFrequency, 0x37): VERDICT MIXED (rule 9)

Every data check holds; K1-K6 as required (K5 holds at 1000 and 2000).

| Point | `q_s` (light) | `v_L` | `q_H` (full load) | `v_H` | L-clk / L-req | H-clk / H-req | disc |
|---|---|---|---|---|---|---|---|
| 1000 | 10.156231 | 1000 | 10.139098 | 1000 | pass / pass (anchor) | pass / pass | L no, H no |
| 2000 | 20.216024 | 2000 | 20.089011 | 2000 | **fail** (Rc 1.004770, tc 0.003890) / pass (Rr 1.000000) | **fail** (Lc 1.006322, hc 0.002291) / pass | L no (gL -0.004748), **H yes** (q_H / q_s 0.993717) |

- Steady: every read of every steady case answers the set clock exactly (1000 or 2000), at
  light and full load; tol_v is one count. The full load lowers the sensor's clock 0.63 % at 2000
  (H-disc) and the answer does not move: at the one discriminating steady point the request
  rules pass and the clock rules fail.
- The ramp (`rd-sw-1000-2000-freq`, 25 us gap): 304-309 ramp reads a repetition, every one
  discriminating; **clk 1410, req 0, none 124** over the five repetitions; 22-23 distinct values
  in each ramp; K1 eligible 304-309 each side. The 1 ms-gap variant (reported): 112 ramp reads, clk
  109, req 0, none 3. Best-fit lag +0.0 ms.
- So the answer follows the clock while it ramps and stays on the request when the load lowers
  the clock at a fixed request: neither CLOCK nor REQUEST by the pre-registered rules.
- Disturbance: NONE in the steady, load and ramp cases by the stall detector and the load's
  `q_H`; the ramp's `arrive` SEEN in repetitions 0 and 4 (1 ms gaps: 0, 1, 2, 4) against
  `sw-1000-2000`'s range (21.885-21.923 ms after `t1`, widened by one interval).
- Not located by the verdict's output: where in the ramp the 124 none reads lie.

## query (QueryGfxclk, 0x0F): VERDICT FAIL (instruments, rule 1)

One data check fails: `rd-ctl-1000-query`'s sensor window bound (section 5, the noise-bound
check on `tol_qs`): held-out worst 0.001194 against the training repetitions' 0.001048. The same
bound on `rd-ctl-1000-freq` (same run, same sampler) held: 0.000919 against 0.001198. No rule
on `v` was reached; K4-K6 as required. By rule 1 no class is given.

## What follows (not decided here)

- freq: amendment 7 G6 asks for a new amendment before any further run. More steady points
  (1250-1750) or run 9 would not separate the two readings seen here: at every steady point the
  answer is the request, and the ramp already passes through every clock between. A hypothesis
  that fits both (the firmware's own ramped set point, not the clock the load lowers) is not one
  of section 4's and would have to be written, with its rules, before a run judges it.
- query: rule 1 is an instrument failure, fixed in the instruments (G6), not with points. The
  failing bound is the sensor's, measured on 5 repetitions of one case; whether the sampler
  case is rerun under the same rule or the bound pools the two messages' cases is an amendment's
  question, to be written before any rerun.
- For the policy (S9): 0x37 does not show the load's clock drop (0.63 % at 2000); a clock
  reading the PS5's way needs the sensor or a model of the drop.
