# S7+S8: the results of runs 0a-4 and 6 (2026-11-30 .. 2026-12-01, ArielOS)

Part of `research/bc250-power-characterization.md` (the design, at its 500-line limit), judged by
its sections 7-9 as amended by `amendment-1.md` .. `amendment-4.md` (every rule written before the
runs it judges, except amendment 4, a kernel-log rule written after run 6 and changing no number).
Run one at a time, the kernel log read after each. Data, the judge's and the fit's output and the
throwaway checks of this page: `private/power/s7/` (`jall.txt`, `tall.json`, `fall.txt`; the
re-run and the checks in `results-check/`).

Reproduced for this page (2026-12-01): `python -I tests/perf/char_judge.py <0a> <0b> <0b'> <0c> <1>
<2> <3> <4> <6> --out <table>` then `python -I tests/perf/char_fit.py <table>`: both exit 0; the
table is identical to `tall.json`, the fit's report to `fall.txt` byte for byte, and the judge's
report to `jall.txt` but for one more note (run 0a's stack-depth line: `jall.txt` was made without
run 0a's folder; 0a carries no judged number). With `--observe <1-B>` the observation of run 1-B
is printed beside it (below).

## The runs

| Run | Folder (`captures/`) | Deployed | Cases | Kernel log |
|---|---|---|---|---|
| 0a (attempt) | `20261130-161404-perf-char` | 2026-11-30 12:27 | stopped at `pc-once-grbm`, exit 1, before any counter write | the deploy gap (`char_fdinfo.sh` not shipped), fixed in the 2026-11-30 commit (amendment 2) |
| 0a | `20261130-162530-perf-char` | 2026-11-30 13:23 | 3, exit 0 | `pc-once-grbm`: one stack-depth line, a note (amendment 2) |
| 0b | `20261130-163223-perf-char` | 2026-11-30 13:31 | 19, exit 0 | set cases' 9 lines only |
| 0c | `20261130-163548-perf-char` | 2026-11-30 13:31 | 5, exit 0 | set cases' 9 lines only |
| 1-B (observation) | `20261130-170008-perf-char` | 2026-11-30 13:59 | 55, exit 0 | set cases' 9 lines only (amendment 3, section 1) |
| 0b' (author present) | `20261130-215843-perf-char` | 2026-11-30 17:54 | 9, exit 0 | set cases' 9 lines only |
| 1 (B, P = 1000) | `20261130-220103-perf-char` | 2026-11-30 19:00 | 26, exit 0 | set cases' 9 lines only |
| 2 (B, P = 2000, soak) | `20261130-220425-perf-char` | 2026-11-30 19:00 | 30, exit 0 | set cases' 9 lines only |
| 3 (B, P = 1500) | `20261130-221738-perf-char` | 2026-11-30 19:00 | 26, exit 0 | set cases' 9 lines only |
| 4 (B, repeat) | `20261130-222040-perf-char` | 2026-11-30 19:00 | 9, exit 0 | set cases' 9 lines only |
| 5 (title D's menu) | **postponed by the author** | | | |
| 6 (launcher, normal boot, the author's window) | `20261201-100844-perf-char` | 2026-11-30 19:00 | 9, exit 0; both visual answers "yes" | `r6-ref-1000-a`: 2 stack-depth lines (amendment 2); `r6-set-2000`: the HDCP display-topology line at the author's monitor switch (amendment 4) |

Run 5 waits for title D's track to close its graphics x compute hang fix, a fresh `ariel-run`
build, and a board-side path to the title that keeps the title's ID out of the repository
(amendment 4, "Effect"). No case of any run ended in a ring timeout, a GPU reset, an SMU line or
an illegal register access. Every `ThrottlerStatus` read 0.

## Branch and counters (run 0b, run 0b')

- **Branch B**: no sampler sample lay inside any repetition's `[min r1, max r0]` of `pc-load-2000`
  (min 0, max 0). The microbenchmarks count in-IB (the 4096 / 8192 slope), L0 / L4 and the
  workloads with `pc_sample`.
- **K-a PASS** (run 0b): `g(2000) / g(1000)` 1.980520 against `q_H` 1.981014, `|R - 1|` 2.49e-4,
  tolerance 2.02e-3. Must not move: `GUI_ACTIVE` idle per window at most 0.0346 per CP tick, the
  loaded per-repetition minimum 10.14. `COUNT` ticks at idle (10.15-10.16 per CP tick; loaded
  10.14-20.1).
- **K-b FAIL** (run 0b, on record): no single `n` gives every in-IB count; the per-dispatch excess
  over `G V(65536)` is 61 or 122 (`V(1)` = 61), every sampler case exact at n = 1.
  **K-b' PASS** (run 0b', amendment 3 D1): the slope `med N(8192) - med N(4096)` = 5905739776 =
  `4096 V(65536)` exactly (n = 1; tolerance 0). The control: with `--count-brackets` every load
  dispatch's excess is 0 and 39 of 39 bracket windows hold `V(1)` = 61 (repetition 0's opening 122
  and 61). The mechanism in the plain cases: 122 = `2 V(1)` in every dispatch of repetitions 1-19.
  `INSTS_VALU` 0 at idle, `INSTS_LDS` 0 throughout. So the excess is the **bracket leftover**: the
  two one-workgroup bracket waves run while the counters are reset, and their instructions appear
  in the next load window.
- **K-c FAIL** (run 0b, on record): `|2x / (2 x 1x) - 1|` 5.13e-6 against 1.77e-8; `2x - 2 x 1x` =
  -16511 per dispatch (the per-wave and bracket constant). **K-c' PASS** (run 0b'): `REQ` per
  dispatch 805322860 / 1610629228 / 3221241964 at iters 32768 / 65536 / 131072, `N(131072) - 3
  N(65536) + 2 N(32768)` = 0 against 0; the control (K-c's doubling on the same cases) 16492
  against 0: fails, as required; growth holds; `MISS / REQ` 0.3326 in all three.
- **K-d, reported** (run 0b, `PERFMON_CLOCK_STATE` 1 / 0): instruction and wave counts identical
  (`INSTS_VALU` 7385169920, `INSTS_SALU` 673054720, `INSTS_SMEM` 327680, `WAVES` 81920, `REQ`
  658720, `HIT` 658580, `MISS` 140); cycle counts within 5.2e-5 (`COUNT` 3546773077 / 3546588183,
  `BUSY_CYCLES`, `GUI_ACTIVE`); GL2C `BUSY` 36964083 / 34889491 (-5.6 %).
- **No counter rejected** (amendment 3: `INSTS_VALU` / `INSTS_LDS` back by K-b', `REQ` by K-c').

## H-cnt: COUNTER CLOCK

`C_COUNT = c_COUNT / q_H` is one constant over the 9 sensor points: median 0.999895, every point
within its `tol_c + dev(q_H) + W_q` (the worst against its tolerance: L2-1000 1.94e-4 / 1.34e-3,
L1-1000 1.30e-4 / 1.71e-3, L1-1500 7.36e-5 / 1.63e-3; the points range 0.999765 (L1-1000) ..
1.000551 (L3-1500)). The control (`q_L` in place of `q_H` at L1-2000) 4.46e-3 against 1.09e-3:
fails, as required. GRBM `COUNT` measures the clock in effect; L0 / L4 and the workloads take
`f = f_rt c_COUNT / C_COUNT` (9.1).

## The points (amendment 3: cold only, `P1` the mean)

Every point below passed every data check (7.1-7.5; 7.3 as amendment 3 3.2; 7.5's family 146
series, m = 9). `T` is the point's median `GfxTemperature` under load (a covariate, not judged).
`d = 1 - q_H / q_L` (sensor loads); `tol_d = dev(q_H) + dev(q_L) + W_q`. For L0 / L4, `d_cnt` is the
same form with the counter clock `c_COUNT / C_COUNT` in place of `q_H` (reported only: 9.3 trains on
the sensor points).

| Point | `P1` W (dev) | `T` C | `d` (`tol_d`) | `d_cnt` |
|---|---|---|---|---|
| L0-1000 | 25.392 (2.9e-2) | 52.75 | | -1.98e-4 |
| L1-1000 | 49.114 (4.4e-3) | 59.25 | 1.589e-3 (1.19e-3) | |
| L2-1000 | 42.278 (1.7e-3) | 57.50 | 1.194e-3 (7.9e-4) | |
| L3-1000 | 40.435 (1.0e-2) | 57.00 | 6.26e-4 (9.5e-4) | |
| L4-1000 | 31.938 (4.5e-2) | 54.75 | | +3.23e-4 |
| L1-1003 (offset) | 49.226 (6.6e-3) | 59.75 | 1.803e-3 | |
| L0-1500 | 36.725 (2.0e-2) | 56.75 | | -3.03e-4 |
| L1-1500 | 70.972 (6.8e-3) | 65.50 | 4.260e-3 (9.1e-4) | |
| L2-1500 | 61.119 (3.8e-3) | 63.00 | 2.813e-3 (9.1e-4) | |
| L3-1500 | 51.917 (8.0e-3) | 60.75 | 8.61e-4 (1.06e-3) | |
| L4-1500 | 44.240 (1.6e-1) | 59.25 | | +8.55e-4 |
| L1-1504 (offset) | 71.181 (5.3e-3) | 66.50 | 4.309e-3 | |
| L0-2000 | 47.269 (1.5e-2) | 59.25 | | -1.87e-4 |
| L1-2000 | 91.794 (6.9e-3) | 69.50 | 6.170e-3 (7.5e-4) | |
| L2-2000 | 79.468 (6.0e-3) | 66.50 | 4.295e-3 (7.8e-4) | |
| L3-2000 | 62.581 (6.2e-3) | 62.75 | 9.95e-4 (9.5e-4) | |
| L4-2000 | 56.666 (6.9e-2) | 61.75 | | +8.31e-4 |
| L1-1995 (offset) | 92.009 (6.2e-3) | 71.25 | 6.329e-3 | |
| **L1-2000 soaked** | **92.702** (6.2e-3) | 73.75 | 6.265e-3 | |
| L1-1000b (run 4) | 49.184 (5.1e-3) | 60.00 | 2.139e-3 | |
| L3-1000b (run 4) | 40.514 (1.0e-2) | 57.50 | 5.60e-4 | |

The idle `d_cnt` (L0, -1.9e-4 .. -3.0e-4) is the counter clock's offset from the light clock with
no load, inside `W_q` (3.6e-4 .. 5.4e-4); L4's `d_cnt` (graphics, no sensor) is reported against it,
not judged. Run 1-B, the observation (`--observe`, amendment 3's rule; never judged, not in the
table): its cold points' `P1` 25.622 / 49.344 / 42.494 / 40.751 / 31.722 W (L0-L4 at 1000), within
0.5-0.9 % of run 1's, either way.

**The die temperature is about affine in `P1`.** `char_fit`'s line over M-P's 10 training points is
`T = 46.97 + 0.2492 P1` (C, W); over those points its residual is within 0.66 C, the 1500 and
repeat points lie 0.4-1.3 C above it, the offsets (run last in each run) up to 1.79 C, and the
soaked point 3.68 C (`results-check/tab.txt`, recomputed). The reads step by 0.25 C.

## Q1: REPORTED (cold only, amendment 3 D2: nothing judged); run 0c's `dT` 15.25 C

Run 0c: `T_idle` 59.50 C, `T_max` 74.75 C, `T_cold` 63.31, `T_hot` 70.94 (`T_hot` unused).

- **The request's resolution** (8.2's controls with `W_q(P, cold)` in both slots). 1000 (offset
  1003, +0.30 %): (a) 4.60e-4 against 1.46e-3, (b) 2.46e-4 against 2.29e-3: both pass, **the offset
  is not resolved**. 1500 (1504, +0.27 %): (a) 4.05e-4 / 1.48e-3, (b) 3.56e-4 / 1.80e-3: not
  resolved. 2000 (1995, -0.25 %): (a) 2.19e-3 / 1.00e-3, (b) 2.35e-3 / 1.44e-3: both fail, **2000
  resolves the 5 MHz offset**. Observed, not judged: the light clock moved +0.046 % for 1003 and
  +0.040 % for 1504 (not +0.30 / +0.27 %), -0.219 % for 1995 (-0.25 % asked). Why the small
  requests barely move it is not known.
- **The soaked point against L1-2000 cold** (run 2, right after the 600 s soak, its last read
  74.00 C): die temperature **+4.25 C**, `P1` **+0.99 %** (92.702 against 91.794 W), light ratio
  5.10e-5 (`tol_L` 1.00e-3), `R_S` -9.56e-5 (`tol_S` 1.51e-3): **no effect on the clock or the
  drop within the tolerance**, at the one clock (2000) that resolves the offset. Described, not
  judged.

## M-P (Q3): FITS MICRO

Terms `c_V`, `c_L`, `c_E`, `c_R` (no counter rejected). Fit on 1000 / 2000 (10 points; `f` in MHz,
`a_i` counts per GPU cycle summed over SEs / instances):

`P1 = 4.02402 + f (0.0213915 + 0.00110619 a_VALU + 0.000516034 a_LDS + 0.00296685 a_EXP +
0.00213868 a_REQ)` W.

`W_P` 1.950e-3 (L3: 40.514 / 40.435; L1 1.43e-3). `r_max` 1.433e-2 (L0-1000, +1.43e-2 against its
`tol_P` 3.05e-2). `tol_val = dev(P1) + W_P + r_max`.

| Held out | Residual | `tol_val` | |
|---|---|---|---|
| V1 L0-1500 | -4.17e-3 | 3.59e-2 | pass |
| V1 L1-1500 | -7.65e-3 | 2.31e-2 | pass |
| V1 L2-1500 | -3.00e-3 | 2.01e-2 | pass |
| V1 L3-1500 | -6.93e-3 | 2.43e-2 | pass |
| V1 L4-1500 | +9.80e-3 | 1.72e-1 | pass (L4's `dev(P1)` 0.156: a weak check) |
| V3 launcher 1000 (51 windows) | +5.61e-2 (median) | 1.93e-1 | pass (counter clock) |
| V3 launcher 2000 (52 windows) | +3.29e-2 | 1.60e-1 | pass (counter clock) |
| V2 title D 1000 / 2000 | | | **not judged** (run 5 postponed) |

V3's tolerance is set by the launcher's own window spread (`P1` per window 24.80-29.44 W at
1000, mean 25.63; 45.99-53.10 W at 2000, mean 47.37), as A7 foresaw; its prediction is 3-6 % high.

Controls (`results-check/mp.txt`): **c1** (the 1000 prediction for 1500) -21 % .. -32 % at every
1500 point against `tol_val` 2.0e-2 .. 1.7e-1: fails, as required. **c2** (`P1 = 7.98 + 0.0295 f`)
misses 10 of 10 training points (-27 % .. +49 % against `tol_P` 3.6e-3 .. 7.1e-2): the activity terms
matter. **c3** not judged (title D). So **FITS MICRO**: V1 and V3 pass, V2 not judged (A8).

Refit on every matrix point (reported): `p0` 4.08072, `c0` 0.0213923, `c_V` 0.00110993, `c_L`
0.000490839, `c_E` 0.00153394, `c_R` 0.0021483.

The T term (amendment 3 D2, reported): +0.813 W per C of `u` (the temperature the power does not
explain), `rho` 5.21e-3 (`u` holds 0.5 % of `T`'s spread: weakly identified), `r_max` with it
1.026e-2.

Seen, not a rule: two training points miss their own `tol_P` (L1-1000 -1.30e-2 against 6.35e-3,
L2-1000 -4.32e-3 against 3.60e-3). M-P has no training-fit rule (T-FIT is M-D's, amendment 1
section 9 item 1), so the class stands; the misfit enters every `tol_val` through `r_max`.

## M-D (Q4): D-ACT

Training: the 6 sensor points at 1000 / 2000; held out: the 3 at 1500. Residual: A14's `(1 - d_hat)
/ (1 - d) - 1` (`results-check/md.txt`).

- **D-pow** (`d = k P1_hat`, `P1_hat` from M-P's V1 fit): `k` 4.596e-5 per W, `r_max` 1.95e-3.
  **T-FIT fails** at L3-1000 (-1.25e-3 against `tol_d` 9.45e-4), L1-2000 (+1.95e-3 / 7.50e-4) and
  L3-2000 (-1.87e-3 / 9.45e-4): the drop is not proportional to the power (L3 at 2000 draws 62.6 W
  and drops 1.0e-3, L2 at 1000 draws 42.3 W and drops 1.2e-3). Its 1500 points would pass (+1.03e-3,
  +1.2e-5, -1.51e-3 within 2.86e-3 .. 3.01e-3), as amendment 1 section 4 derived. D-act is tried.
- **D-act**: `d = -0.00251437 + f (2.10153e-7 a_VALU + 2.88725e-7 a_LDS + 5.07457e-7 a_REQ)`; `b_E`
  not identified (no training load exports; A16) and taken as 0. Every training point within its
  `tol_d` (largest 2.22e-4 = `r_max`). Held out at 1500: **L1 +3.14e-4, L2 +1.14e-4, L3 +5.1e-5**
  against `tol_val` 1.13e-3, 1.13e-3, 1.29e-3: pass.
- Controls: **c4** (another load's prediction, L1 -> L2 -> L3 -> L1) +1.57e-3, +2.01e-3, -3.09e-3:
  fails at every point, as required (the activity is resolved). **c5** (the 1000 prediction for
  1500) +2.46e-3 and +1.85e-3 at L1 and L2: outside; at L3 +4.4e-5: inside (L3's drop barely moves
  with the clock: 6.3e-4 / 8.6e-4 / 9.9e-4). By A9 the control passes only when every pair is
  within tolerance, so c5 fails, as required.
- **D-ACT.** Four parameters on six training points: two degrees of freedom. The fit is exact
  enough to pass, not overdetermined enough to prove the form beyond these three loads.
- The T term (reported): +7.10e-4 of `d` per C of `u`, `rho` 7.63e-4, `r_max` with it 2.46e-4.
- **The launcher (described, not judged: its `q_L` is measured beside it, amendment 1 B2).** It
  issues about 3.75 `INSTS_VALU`, 0.078 `INSTS_EXP` and 1.13 `REQ` per CP tick (window medians);
  its counter clock lies above its `q_L` (no drop seen). D-act's residual +2.08e-3 (1000) and
  +2.29e-3 (2000) against `tol_val` 1.10e-3 / 1.02e-3 would be outside; D-pow's -1.52e-3 / -2.29e-3
  inside. The launcher exports and `b_E` is taken as 0, so D-act cannot see an export-driven part
  of its drop.

## The power budget (design section 10, B-A; amendment 3 To decide 3)

The input is the soaked point's `P1`, its ceiling: **92.702 W, so the budget on `Power[1]` is 93 W**
(whole watts, as the provisional 92 W was the ceiling of 91.955 W). It replaces the provisional 92 W
(`docs/DECISIONS.md`, 2026-12-01). The highest point mean of the cold matrix is 92.009 W (L1-1995);
run 0b's uncontrolled-temperature L1 2000 cases read 92.15-92.52 W. Single reads are higher: the
largest seen, 93.370 W, is in both 600 s soaks (`r2-soak`, run 0c's `soak-2000-600s`), in run 0b's `ib-load-2000-g4096 / -g8192` and in run 2's `r2-L1-soak-*`. The budget
is a mean over the pairs under load; how S9 averages before comparing is S9's.

## What was not judged, and why

- **V2, c3 and title D's drop**: run 5 postponed by the author (above).
- **The hot state and the T-check as a class**: dropped by amendment 3 D2 (cold only); Q1 reported.
- **L4's and L0's drop**: no sensor; `d_cnt` reported only (9.3 trains on L1-L3).
- **The launcher's drop**: described (B2).
- **`b_E`**: no training load exports (A16); an export-driven drop is not modelled.
- **The instruments' cost** (design section 12, "reported"): `char_judge.py` does not print it.
  Recomputed here (`results-check/cost.txt`, observed): L1 `P1` with the sampler / in-IB at 4096 /
  in-IB at 8192 / neither, 49.492 / 49.501 / 49.572 / 49.427 W at 1000 and 92.384 / 92.348 / 92.517
  / 92.148 W at 2000 (run 0b; the cases ran back to back without a cold wait, so their order and
  heat are not controlled): against neither, the instruments add +0.13 / +0.15 / +0.29 % at 1000 and
  +0.26 / +0.22 / +0.40 % at 2000.
- Temperatures outside run 0c's `dT`; ambient; voltages other than 1000 mV; `Power[1]` against a
  meter; absolute MHz (the 0.186 % of `docs/BOARD-FACTS/machine-and-clock.md`).

## What follows

- S7 is done except run 5; S8's fit is done on S7's data (M-P FITS MICRO, M-D D-ACT), V2 pending
  run 5. When run 5 runs, the judge and the fit are re-run on every folder above plus run 5's,
  with no rule changed.
- S9, the policy's proposal: a deterministic clock from activity (M-P for power, D-act for the
  drop, both activity-only, the PS5's form: Q1 showed no temperature effect at the one resolving
  clock, +4.25 C), or the clock read from GRBM `COUNT` (COUNTER CLOCK); a budget of 93 W on
  `Power[1]`; the averaging period against the 0.72 W read step; whether a 3-4 MHz request step is
  meaningful (1000 and 1500 did not resolve it).
