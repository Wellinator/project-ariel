# S7+S8, amendment 3: K-b', the cold-only matrix, P1 the mean, L3's tail (2026-11-30, after runs 0b, 0c and 1-B)

**Status: approved 2026-11-30.** The author answered section 7 the same day, every item as
recommended: K-c' added on new data in run 0b' (3.6), run 0b' with the author present, the power
budget's input the soaked point's `P1`, and D3 for the workload windows. Built before any of its runs.

Part of `research/bc250-power-characterization.md` (the design, approved 2026-11-29), after
amendments 1 and 2. Written after runs 0b, 0c and 1-B were seen and before run 0b' and the re-run of
run 1, the first runs it judges. The decisions (section 2) are the author's, taken 2026-11-30 on the
findings of section 1; the rules of section 3 are this amendment's reading of them, written precisely
enough to judge, and built in `char_judge.py` / `char_fit.py` (section 6). Runs 0a and 0c stand. Run
0b's results stand on record (K-b FAIL included). Run 1-B was seen before these rules, so **run 1 is
run again under this amendment**; 1-B stays an observation (`char_judge.py --observe`), never judged.

## 1. What was seen

All three runs exited 0 in every case; every kernel log held only its set cases' 9 lines. Judged with amendment 2's code: branch **B** (no sample inside any
repetition of `pc-load-2000`); **K-a PASS** (`g(2000) / g(1000)` 1.980520 against `q_H` 1.981014,
`|R - 1|` 2.49e-4, tolerance 2.02e-3); **K-b FAIL**; **K-c FAIL**; `INSTS_VALU`, `INSTS_LDS`, `REQ`
rejected. Run 0c's states (committed in `tests/perf/char_states.env`): `T_idle` 59.50 C, `T_max` 74.75
C, `dT` 15.25 C, `T_COLD` 63.31, `T_HOT` 70.94. Run 1-B's cold points were ok except L3 (7.2 B, the
tail); every hot point but L3 was "not judged: between the states" (54.50-61.00 C against `T_hot`
70.94), L3 hot FAIL (the tail).

Captures: 0b `captures/20261130-163223-perf-char`, 0c `captures/20261130-163548-perf-char`, 1-B
`captures/20261130-170008-perf-char`. The numbers below are re-derived from them by throwaway scripts
(the session's scratchpad: `f1.py`, `kc_probe.py`, `tfit.py`, `salu.py`, and the analyses' `kb_dump.py`,
`p1case.py`, `tline.py`, `curve.py`, `endprof.py`, `gap.py`, `lt.py`); each is labelled observed.

**F1, K-b (run 0b).** In-IB `INSTS_VALU` per dispatch (FMA kernel, iters 65536, `V(i) = 22 i + 39`,
`char_vcount.json`) minus `G V(65536)`:

| Case | Repetition 0 | Repetitions 1-19 |
|---|---|---|
| `ib-load-1000-g4096`, `ib-load-2000-g4096` | +61 | +122 each |
| `ib-load-1000-g8192`, `ib-load-2000-g8192` | +122 | +122 each |

61 = `V(1)`, one wave of the bracket dispatch (iters 1). Per SE (the kind-9 values, 2 SEs): +61 on
each SE in repetitions 1-19, +61 on SE 0 only in repetition 0 of the 4096 case. `INSTS_SMEM` +8 per
dispatch (+4 in those repetition 0s: 4 per wave, K-d's 327680 / 81920 waves), `INSTS_SALU` 26 more on
each SE that holds the extra wave (repetition 0's SE 1 against the others, `salu.py`), `WAVES` +0. Every sampler case is exact at n = 1 (`pc-alu-*`, `pc-load-*`,
`pc-mem-*`). Observed, no source: the bracket waves run while the counters are at
DISABLE_AND_RESET (after the previous load IB's end span, before the next begin span), and their
instruction counts appear after the next START_COUNTING; repetition 0 holds what ran uncounted
since the previous case's last window. `WAVES` +0 says the waves themselves are not counted again,
only their instructions. On run 0b's own data the slope `med N(8192) - med N(4096)` is
5905739776 = `4096 V(65536)` exactly at both clocks: seen, so not judged (D1: new data).
**The report's defect:** `char_judge.py` (2026-11-30, `run0b()` K-b's case line) printed the first
dispatch's count and expectation beside "20 dispatches", which reads as a total.

**K-c, the same kind of defect.** `REQ` per dispatch under the sampler (medians over 20
dispatches): 1x 1610629247, 2x 3221241983. `2x - 1x` = 1610612736 = 6 x 4096 x 65536 exactly;
`2x - 2 x 1x` = -16511 = -(4096 x 4 + 127). So `REQ = 4096 (6 iters + 4) + c`: 4 requests per wave
outside the loop and a remainder from the brackets the sampler windows include (13 of 40 bracket
dispatches lie inside their dispatch's sample pair, `kc_probe.py`). The rule "twice the bytes give
twice the count within `dev`" has no constant term, and its `dev` is 1.77e-8: the constant alone
fails it. In-IB (run 1-B, L3 at 1000): `med N(8192) - med N(4096)` = 1610629120 = 4096 x (6 x 65536
+ 4), the per-wave constant in the slope and a remainder of 108 per dispatch. Observed. Section 7,
To decide 1.

**F2, the hot state.** The die temperature follows the power almost at once: `T` ~ 47.9 + 0.248
C/W x `P1` (the analyses' fit over runs 0c and 1-B; re-derived on 1-B's 18 load cases alone: 47.47 +
0.263 `P1`, largest residual 0.94 C, `tfit.py`). Stored heat is about 4 C: the soak's per-minute
median at `P1` > 80 W rises 73.00 -> 74.75 C over the 600 s (74.12 by the second minute); the cooling's
medians are 63.25 C (0-5 s), 60.50 (15-30 s), 59.25 (30-60 s), 59.5 after (a time constant near
30 s). Run 1-B's hot procedure (top-up at 2000, then `set-1000`, `ref`, the load): the top-up ended at
71.0 C, 91.955 W; L1 hot's first reads 6.6 s later were 54.5 C idle, then 57.75-60.5 C under load.
Every 1000 MHz hot point's median landed -0.25 to +0.75 C from its cold point's (the analyses saw
loads 0-1.5 C above cold): "not judged" by 7.3.

**F3, `P1`.** `Current.Power[1]` comes in steps of about 0.721 W (the distinct values seen, 30.280
.. 37.489 W, differ by 720-721 mW; 48.000 .. 50.149 W by 716-717 mW). The medians of L1 at 1000 land
on one step: cold, hot and 1003 all 49.433 W; the means differ (49.344, 49.401, 49.374 W, both grids
pooled).

**F4, L3 in 7.2 B.** Launch (`min r1 - c0`) 77207 / 77202 us at 4096 / 8192, equal; tail (`c1 - max
r0`) 41568 / 49899 us, +20 %; `Y` 363903 / 710860 us. The analysis: about 960 waves resident, all
sharing the memory bandwidth, so the last partial generation is 256 waves at 4096 (4096 - 4 x 960)
and 512 at 8192. The tail's difference, 8331 us, is 2.40 % of `Y_8192 - Y_4096` = 346957 us: the
most the slope can carry from it.

## 2. Decisions (the author, 2026-11-30)

- **D1.** K-b is re-judged as **K-b'** on the slope: `N(8192) - N(4096)` per dispatch must equal
  exactly `4096 x V(iters)` x n (the bracket leftover is a constant that cancels), judged on NEW data
  from a short run 0b' (in-IB cases at 1000, both grids), with a CONTROL that must show the
  mechanism: a variant whose prediction is excess 0, the smallest `pm_sample` change, every existing
  safety check kept, in `pm_words_test.py`. Run 0b's K-b FAIL stays on record. `INSTS_VALU` /
  `INSTS_LDS` come back only if K-b' passes on 0b'. K-c stays as judged (FAIL, `REQ` rejected) unless
  a defect of the same kind is found in it (found: section 1, To decide 1).
- **D2.** The temperature axis is cold only: every matrix point measured once from an idle heatsink
  (the wait-below-`T_COLD` cases as now); each point's die temperature recorded as a covariate in the
  table and in section 9's models; Q1 / the T-check reported, not judged. The stored heat measured as
  a description at one point: L1 at 2000 right after a 600 s soak at 2000 (run 2), reported against
  L1-2000-cold. The hot cases and the top-ups leave the plan. 7.5's family recounted with amendment
  1 B1's rule.
- **D3.** `P1` per point is the MEAN over the pairs under load, not the median; its `dev` from the
  repetitions' means.
- **D4.** L3: in 7.2 B the launch must still match; the measured tail difference is added to the
  slope's tolerance instead of a FAIL. Other loads unchanged.
- Run 1 is run again under this amendment; 1-B stays an observation.

## 3. The rules

### 3.1 K-b' (D1), run 0b'

Cases (FMA kernel, iters 65536, `--counters`, 1000 MHz, 20 repetitions): `kb-1000-g4096`,
`kb-1000-g8192` (as run 0b's in-IB cases), `kb-1000-g4096-cb`, `kb-1000-g8192-cb` (with
`--count-brackets`), and `0b2-pc-idle` (`pc_sample --period-ms 10 --seconds 2`, as `pc-idle`). `n` is
K-b's integer in {1, 2}. Tolerance 0 throughout; K-b's precondition (7.2: no other client, every case
passed) for every case, else K-b' is "not judged".

1. **Slope.** `med N_VALU(8192) - med N_VALU(4096) = n x (8192 - 4096) x V(65536)` for exactly one
   n in {1, 2} (medians over the 20 dispatches, as 4.2.1).
2. **Control (the mechanism shown).** In both `-cb` cases every load dispatch's `N_VALU = n G
   V(65536)` exactly (excess 0 in every repetition, 0 included), and every bracket window's
   `INSTS_VALU = n V(1)`, except repetition 0's opening bracket (reported: it holds what ran uncounted
   before the case).
3. **Mechanism, the plain cases.** Every load dispatch of repetitions 1-19 holds exactly `2 n V(1)`
   beyond `n G V(65536)` (the two bracket waves since the previous window); repetition 0 reported.
4. **Must not move.** `INSTS_LDS` 0 in every dispatch and bracket window of the four cases;
   `INSTS_VALU` 0 over `0b2-pc-idle`.

K-b' PASS needs 1-4. **Rejection:** `INSTS_VALU` and `INSTS_LDS` are rejected when K-b' fails, or
when K-b failed and K-b' did not pass (not judged included). Under K-b' PASS the matrix's slopes of
both counters are used (the leftover cancels in `N_8192 - N_4096`; L2's bracket waves carry LDS
instructions, a constant per dispatch as well).

**The control's build (`pm_sample --count-brackets`, with `--counters` only).** Each bracket's IB
(`bracket_build()`) holds the load IB's three spans around its own dispatch: `pc_emit_begin()` after
the fills and before the dispatch, `pc_emit_sample()` into the bracket's own slot, `pc_emit_end()`
after its `CS_PARTIAL_FLUSH`. It reuses `pc_regs.h` alone, no new register, event or packet:
`CP_PERFMON_CNTL` (DISABLE_AND_RESET, START_COUNTING, START_COUNTING | SAMPLE_ENABLE),
`SQ_PERFCOUNTER_CTRL`, `RLC_PERFMON_CLK_CNTL`, `GRBM_GFX_INDEX`, the GRBM / SQ / GL2C selects,
EVENT_WRITE `PERFCOUNTER_START` / `PERFCOUNTER_SAMPLE`, COPY_DATA (each with its source in
`pc_regs.h`: radeonsi's `si_pc_query_resume()` / `si_pc_query_suspend()`, `ac_perfcounter_gfx10.c`,
`gc_10_1_0_offset.h`, `navi10_enum.h`). The IB passes `load_ib_check()` unchanged (no
`CONTEXT_CONTROL`, no `COMPUTE_PERFCOUNT_ENABLE`, nothing outside a span, the end span last), and
the end IB is still owed and sent on every exit. A kind-9 record (seq 0 / 1 the bracket, groups 1)
follows each bracket's kind 8. The bracket's waves then run inside a counting window of their own,
so the mechanism predicts excess 0 in every load window and `V(1)` per bracket window; any other
cause of the excess (the load dispatch counting extra by itself) keeps it, and K-b' fails.
`pm_words_test.py` section 6: the bracket IB word for word (fills, begin span, `COMPUTE_USER_DATA`
with iters 1, `DISPATCH_DIRECT` 1 x 1 x 1, `CS_PARTIAL_FLUSH`, sample span into `bpcres`, end span,
nothing after), the load and end IBs unchanged by the option, no counter packet without it, the
refusal without `--counters`, and five controls.

### 3.2 Cold only (D2)

- **The plan.** Runs 1-3: per load, `rN-wait-L` (`--wait-temp below "$T_COLD" --cap 300`), `ref`, the
  load; then `set-P+k`, **`rN-wait-off`** (new), `ref`, L1 at P+k, `set-P-off`. Run 2 then holds the
  soaked point: `r2-soak` (`pm_sample --soak 2000 --seconds 600`, run 0c's soak, no `--until-above`),
  L1 at 2000 (`r2-L1-soak-A`, or `-g4096` / `-g8192`), and its `ref` after the load (a ref first
  would lose the stored heat: about 30 s, F2). No `soak`, `topup-*` or hot block in runs 1-3.
- **7.3 replaced.** A cold point is judged only when its wait case (`rN-wait-L`, `rN-wait-off`,
  `r4-wait-L`) passed and its last read is at or below `T_cold`; else "not judged: 7.3 ...". A wait
  case that failed with an exit other than 8 or 9 makes its point FAIL (design 7: a fail is FAIL for
  the point), and a data FAIL of the point (7.2, 7.5) is reported before 7.3's not-judged. The
  point's median `GfxTemperature` over its pairs under load is recorded (`GfxTemperature`, the
  covariate), never judged: at 2000 it is about 70 C by F2's line, above `T_cold`, and that is the
  point's own heat. The soaked point needs `r2-soak` passed (exit 9 at 85 C: not judged); 7.5 and the
  counters do not apply to it.
- **7.5's family** (amendment 1 B1's rule, recounted). Sensor rows 9 matrix + 3 offsets + 2 repeats =
  14; L0 / L4 6; workloads 4: **N(A) = 14 x 4 + 6 x 2 + 4 x 2 = 76, N(B) = 14 x 9 + 6 x 2 + 4 x 2 =
  146**. For 20 repetitions **m = 8 (A, chance 3.57e-4 a series, at most 0.027 over 76) and m = 9
  (B, 5.95e-5, at most 0.0087 over 146)**; for L0's 50 pairs m = 10 in both (B was 11); n = 14 now
  has m = 7 in B.
- **The table** (`ariel-charfit-2`): `state` is `cold` for every matrix, offset and repeat row; one
  row of kind `soak` (L1, P 2000, state `soaked`). The hot rows are refused.
- **The models' temperature term (`char_fit.t_term()`, reported).** The judged forms stay 4.6's,
  activity only (the PS5's form). Each judged model (M-P's V1 fit; M-D's judged form, D-pow or D-act)
  is refitted on the same training points with one more column `u = T - (a + b P1)`, `T` the point's
  median die temperature and `a`, `b` the least-squares line of the training points' own (`P1`,
  `T`). Printed: the coefficient of `u` (W per C for M-P, drop per C for M-D), `rho = sum u^2 / sum
  (T - mean T)^2` (the share of the temperature's spread the point's power does not explain), the
  line, and `r_max` with the term. `rho` at or below `RANK_TOL` (1e-9) is "not identified".
- **Identification.** On a cold-start matrix `T` is close to an affine function of `P1` (F2: the
  residual within about 1 C over 18 cases). So `T` itself cannot enter either model as a cause: in
  M-P it would be a copy of the fitted quantity (`P1` explains `T`), and in D-pow it is collinear with
  `k P1`. `u` is by construction orthogonal to (1, `P1`) over the training points, so it carries only
  the heat history (the stored heat, the ambient, the reads' 0.25 C step). With every point started
  from an idle heatsink `u` spans about 1 C, so the coefficient is weakly identified and `rho` says
  how weakly; the one point with a large `u` (about 4 C) is the soaked one, outside the fit.
- **Q1 / the T-check becomes `char_fit.q1_report()`: reported, class `REPORTED (cold only, amendment
  3 D2: nothing judged)`.** (1) Each clock's resolution: 8.2's controls (a) and (b) with `W_q(P,
  cold)` in both `W_q` slots; a clock whose two controls fail resolves a change of the offset's size.
  (2) The soaked point against L1 2000 cold in 8.2's forms: the light ratio beside `tol_L = dev(q_L
  cold) + dev(q_L soak) + 2 W_q(2000, cold)`, `R_S = (q_H(soak) / q_H(cold)) / (q_L(soak) / q_L(cold))
  - 1` beside `tol_S = tol_L + dev(q_H cold) + dev(q_H soak)`, the `P1` and die temperature
  differences, and whether 2000 resolves the offset. (3) The T terms above. None moves a class; 9.3's
  M-D is judged as for ACTIVITY ONLY (D-act only when D-pow fails). To decide 8 of the design does not
  arise.

### 3.3 P1 the mean (D3)

A point's `P1` is the mean of `Current.Power[1]` over all its pairs under load (both grids pooled
under B); `dev_P1` is S3's `dev` of the repetitions' means; 7.5's `P1` series are the repetitions'
means. L0 / L4: the mean of the pairs inside the window, `dev_P1` over those pairs (B18 kept). A
workload window's `P1` is the mean of its pairs (this amendment's reading of D3 for the windows).
**With medians:** each median is one 0.72 W step (F3), so `W_P` (9.1, `|P1(run 4) / P1(run 1) - 1|`)
would be 0 or at least one step, 1.46 % at 49 W, never in between, and `r_max` (9.1) would carry up to
half a step that no model term can fit (0.73 % at 49 W, 0.39 % at 92 W): both are set by the
reading's step, not by the power. The mean averages the step out over 400-1000 pairs.

### 3.4 L3's tail (D4)

For L3 (the matrix point and the repeat) 7.2 B requires the launch equal as before; the tail is not
required equal. `t_add = |med tail(8192) - med tail(4096)| / (med Y_8192 - med Y_4096)` (the tail `c1 -
max r0`, `Y = c1 - c0`) is added to every counter's `tol_s` of that point: `tol_s(X) = (dev N8 N8 + dev
N4 N4) / (N8 - N4) + (dev Y8 Y8 + dev Y4 Y4) / (Y8 - Y4) + t_add`. It enters H-cnt's tolerance (the only
use of `tol_s` in the matrix). On run 1-B (observed) `t_add` = 0.024. The other loads keep 7.2 B as
written.

### 3.6 K-c' (section 7 item 1, decided)

Cases in run 0b', after the K-b' cases: `kc-1000-i32768`, `kc-1000-i65536`, `kc-1000-i131072` (the memory
kernel, `--counters`, 4096 groups, 1000 MHz, 20 repetitions). `N(i)` is the median in-IB `REQ` per
dispatch, `dev(i)` S3's dev over the 20 dispatches.

- **Rule:** `|N(131072) - 3 N(65536) + 2 N(32768)| <= dev(131072) N(131072) + 3 dev(65536) N(65536)
  + 2 dev(32768) N(32768)`, which is `N(131072) - N(65536) = 2 [N(65536) - N(32768)]` (the bytes
  added by 65536 rounds are twice those added by 32768). **The tolerance's derivation:** each
  median is within `dev(i) N(i)` of every dispatch of its case, so the linear form with coefficients
  1, -3, 2 is off by at most the sum of `|coefficient| dev(i) N(i)`. Any constant per wave (the 4
  requests outside the loop) or per dispatch (the brackets' remainder) has coefficient sum 1 - 3 + 2
  = 0 and cancels. With deterministic counts (run 1-B's in-IB `REQ` was the same in all 20
  dispatches of each L3 case, observed) every `dev` is 0 and the rule is exact.
- **Control:** K-c's doubling on the same cases, `|N(131072) - 2 N(65536)| <= dev(131072) N(131072)
  + 2 dev(65536) N(65536)`, must fail: the constant K-c's rule could not see is seen. If it passes,
  K-c' is "not discriminating" and fails.
- **Growth:** `N(32768) < N(65536) < N(131072)`. `MISS / REQ` reported for each case.
- K-c' PASS needs all three. **`REQ` comes back only if K-c' passes**: it is rejected when K-c' fails,
  or when K-c failed (run 0b, on record) and K-c' did not pass.
- **`--iters 32768`** (`pm_sample`, `--groups 4096` only, as 131072): half the default's work (about
  0.2-0.4 s a dispatch at 1000 MHz by the kernels' estimate, far inside the 5 s fence limit), the
  destination and its sizing unchanged (no kernel's footprint depends on `iters`), the IB the
  default's but for `COMPUTE_USER_DATA_2`; every other refusal kept. `pm_words_test.py` section 5b:
  dword 2 = 32768 with and without the counters, the destination as at 65536, its control (judged as
  65536) seen, the refusal at 8192 groups.

### 3.5 The report (F1)

K-b's line for an in-IB case sums every dispatch (`measured`, `V-expected`) and gives the excess per
dispatch over n = 1 (min, median, max); K-c's line adds `2x - 2 x 1x` and `2x - 1x` per dispatch.

## 4. What this makes stale

- **The design:** 4.4 (A: the hot state, its definition and option table) and 4.1's "x cold / hot";
  section 5's "5 x 3 x 2 = 30 points, 18 with the sensor" (now 15 and 9); section 6's runs 1-3 hot
  phase and its time estimate; 7.3; 8.2 as a judged check and its classes; 8.3's "3 loads x 3 clocks x
  2 states"; 9.1's "`P1` = the median"; 9.2 V1's "cold and hot"; 9.3's "both states unless Q1's class
  adds a T term"; 10's "S7's highest hot `P1` at 2000" (To decide 3 below); 13's To decide 5 and 8;
  section 14's rows on `T_max` as a state and "`P1` hot against cold at each point".
- **Amendment 1:** B1's numbers (`N(A) = 124`, `N(B) = 239`, m for L0 11 in B; the rule stands); A4,
  A19 (Q1's precedence, both forms reported under ACTIVITY + TEMPERATURE: no longer reachable); B5
  (the hot phase); B6's `T_HOT` use (the env file keeps it, unused); B12's K-b rejection (now 3.1's);
  B18's L0 / L4 `P1` the median (now the mean); section 5's run table where it lists hot cases.
- **Amendment 2:** nothing.
- **Run 1-B** is not run 1's data.

## 5. The runs

| Run | Mode | Cases (in order) | Note |
|---|---|---|---|
| 0b' | safe mode | `0b2-safe`, `0b2-set-1000`, `0b2-pc-idle`, `kb-1000-g4096`, `kb-1000-g8192`, `kb-1000-g4096-cb`, `kb-1000-g8192-cb`, `kc-1000-i32768`, `kc-1000-i65536`, `kc-1000-i131072` | K-b' (3.1), K-c' (3.6); 1000 MHz throughout; about 4 min; **the author present**, as runs 0a and 0b (decided) |
| 1 (1-B) | safe mode | `r1-safe`, `r1-set-1000`; per L1, L2, L3, L4, L0: wait, ref, load; `r1-set-1003`, `r1-wait-off`, ref, L1, `r1-set-1000-off`; `r1-set-1000-end` | re-run; P = 1000 |
| 2 (2-B) | safe mode | as run 1 at 2000 (offset 1995), then `r2-soak`, `r2-L1-soak-g4096`, `-g8192`, `r2-ref-L1-soak-B`, `r2-set-1000-end` | P = 2000 and the soaked point |
| 3 (3-B) | safe mode | as run 1 at 1500 (offset 1504) | the held-out clock |
| 4 (4-B) | safe mode | `r4-safe`, `r4-set-1000`, per L1, L3: wait, ref, load | the session repeat |
| 5 | safe mode | unchanged (title D, refs around each case) | released by the author |
| 6 | normal boot | unchanged (the launcher, gfx-ok) | `safe-off`, then a reboot |

Runs 1-4 keep both branch variants in the plan; branch B is the one run 0b chose. Order: 0b', then
1, 2, 3, 4, 5, 6, one at a time, the kernel log after each (`tests/plans/perf-char.tests`, generated
by `char_judge.py --plan`: 191 cases, 14 stated runs).

## 6. The code (built with this amendment, before any of its runs)

- `pm_sample.c`: `--count-brackets` (3.1), `bracket_build()` shared by the run and `--check-only`
  (which also dumps the bracket IB); `--iters 32768` (3.6); `pm_words_test.py` sections 5b and 6.
- `char_judge.py`: K-c' (`kc_prime()`) and `REQ`'s rejection by it (3.6), its three cases in run 0b'.
- `char_judge.py`: K-b' (`kb_prime()`), the rejection of 3.1, the F1 report, K-c's signed lines;
  run 0b' and the cold-only runs in `model()` (amendment 2's plan kept as `model(legacy=True)` for
  `--observe`); `cold_check()` (7.3), the soaked row, `pairs_stats()` and the L0 / L4 / window means
  (D3), `launch_tail(tail_in_tol=True)` for L3 (D4), `nb_series()` 76 / 146; `observe()`.
- `char_fit.py`: `ariel-charfit-2` (cold rows, one soak row), `q1_report()`, `t_term()` in M-P and
  M-D, M-D without the ACTIVITY + TEMPERATURE branch.
- Selftests: `char_judge` 225 checks (K-c': base PASS, K-c failing with K-c' passing, each rule
  failing alone, the tolerance's dev terms at work, K-c' not judged with K-c failing) (a world for each rule that the rule before it judged otherwise:
  run 0b's leftover with K-b' passing, a 2000 point above `T_cold` with its wait ok, L3's tail 3x at
  8192, the mean against the median; each K-b' control failing alone), `char_fit` 129.
- The mutation run for this amendment (a separate step, 2026-11-30): `char_mutate.py` 432 mutants
  (`char_judge` 262, `char_fit` 128, the word tests 42), 421 killed, 11 listed survivors; selftests
  then `char_judge` 240, `char_fit` 146, `pm_words_test` with seven more bracket-IB controls. No mutant
  showed a rule implemented differently from this amendment.

## 7. To decide: decided 2026-11-30 (the author, every item as recommended)

1. **K-c, the defect of the same kind (section 1).** (a) Keep K-c as judged: `REQ` rejected, M-P and
   D-act without `c_R` / `b_R` (L3's memory activity then enters no model term). (b) **Recommended:**
   K-c' on new data in run 0b', on the difference, as K-b': in-IB `REQ` of the memory kernel at
   4096 groups and iters 32768, 65536 and 131072, `[N(131072) - N(65536)] = 2 [N(65536) - N(32768)]`
   within the sum of the three cases' `dev` terms (the per-wave and per-dispatch constants cancel);
   its control: the same with `N(65536)` alone in place of the difference must fail. It needs
   `pm_sample --iters 32768` (today only 65536 / 131072 are taken) and three cases (about 1 min).
   **Decided: (b), K-c' added (3.6; its control as written there: K-c's doubling on the same cases
   must fail).**
2. **Run 0b' with the author present** (recommended: the same counter writes as run 0b's in-IB cases,
   in one more IB, the bracket's), or released remotely. **Decided: the author present** (the plan's
   header and the note of run 0b' say so).
3. **The power budget's number (design section 10, B-A).** "Replaced by the ceiling of S7's highest
   hot `P1` at 2000": with no hot state, the soaked point's `P1` (L1 at 2000 after 600 s) is the
   recommended input; or the highest cold `P1` at 2000. **Decided: the soaked point's `P1`, its
   ceiling** (in place of section 10's "S7's highest hot `P1` at 2000"; until run 2, 92 W stays
   provisional).
4. **D3 for the workload windows** (3.3: a window's `P1` the mean of its pairs): confirm.
   **Decided: yes** (as built: `workload()`'s windows).
