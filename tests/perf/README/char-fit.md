# S8: the fit and the validation (`char_fit.py`, power track, 2026-11-30)

Part of the Phase 4 measurements: [index](../README.md). The design is
`research/bc250-power-characterization.md` (approved 2026-11-29): section 8.2 (Q1, reported since
amendment 3 D2), section 9 (M-P, M-D, their tolerances, controls c1-c5 and classes), and section 4.6
(the forms). `char_fit.py` runs on the PC. It reads one point table that `char_judge.py` writes from
S7's runs. It never reads raw files.

    python3 -I char_fit.py TABLE.json     # the classes, coefficients and every number; exit 1 on an input error
    python3 -I char_fit.py --selftest     # in make check

## The point table (`ariel-charfit-2`)

The table is one JSON object. Its header holds `f_rt_mhz` (100: `f = f_rt q`), `hcnt_class`
(8.3's `COUNTER CLOCK` or `NOT A CLOCK`), `rejected_counters` (counters that K-a .. K-c rejected;
their terms are dropped) and `dT` (run 0c). `points` lists one row per point. Every field is
present in every row: `null` where the row's kind has no value. The script's docstring gives the
full field list. The kinds:

| kind | rows | fields used |
|---|---|---|
| `matrix` | 15 points, L0-L4 x 1000 / 1500 / 2000, cold only (amendment 3 D2) | `P1` (the mean, D3), `dev_P1`, `q_L`, `dev_q_L`, `W_q`, `c_X`, `GfxTemperature` (the covariate); L1-L3 also `q_H`, `dev_q_H`, `C_COUNT` |
| `offset` | 8.2's L1 cold at `P + k` (`P_req` 1003 / 1504 / 1995) | `q_L`, `q_H` and their `dev` |
| `repeat` | run 4's L1 and L3 at 1000 cold | `P1` (for `W_P`) |
| `soak` | at most one: L1 at 2000 after run 2's 600 s soak, state `soaked` (D2) | `P1`, `q_H`, `q_L`, their `dev`, `GfxTemperature`; described only |
| `workload` | title D and the launcher at 1000 and 2000 | `windows` (the 1 s windows: `P1`, `c_X`, `c_COUNT`); `q_L`, `dev_q_L`, `W_q` for the drop |

`held_out` must equal the design's sets (the 1500 matrix rows and every workload row). `data` is
`ok`, `FAIL: ...` (a data check of section 7: FAIL (instruments) for each model that uses the
point) or `not judged: ...` (the point is left out, and the report names it).

## What it computes

- **Q1** (`q1_report()`, amendment 3 D2: reported, nothing judged, one class `REPORTED`): each
  clock's resolution (the offset controls (a) and (b) with `W_q(P, cold)` in both slots), the
  soaked point against L1 2000 cold (`R_S` beside `tol_S` in 8.2's forms, the `P1` and die
  temperature differences), and the T terms below.
- **The T terms** (`t_term()`, reported): M-P's V1 fit and M-D's judged form refitted with one more
  column `u = T - (a + b P1)`, the point's die temperature less the line of the training points'
  own (`P1`, `T`): the coefficient, `rho` (the share of `T`'s spread `u` holds) and `r_max` with it.
- **M-P** (9.2): unweighted least squares on 1000 and 2000. V1 checks the 1500 points. V2 and V3
  check the median per-window ratio. Controls c1-c3. The classes are FITS, FITS MICRO, NO FIT
  and FAIL (instruments), with the qualifier ACTIVITY NOT RESOLVED from c2. The coefficients are
  refitted on every matrix point and reported.
- **M-D** (9.3): D-pow first, D-act only if D-pow fails. Residuals are taken on the ratio
  `q_H / q_L`. Controls c4 and c5. The launcher's drop is described, not judged: its q_L is
  measured beside the launcher, which cannot be paused (amendment 1 B2). A form linear in f per
  load passes at 1500 on its own r_max (amendment 1 A20), so each form must first fit every
  training point within its `tol_d` (T-FIT, amendment 1 section 9, approved 2026-11-30): a form
  that misses one is NO FIT and D-act is tried. T-FIT tells D-pow from D-act on the matrix's three
  loads; title D under COUNTER CLOCK still checks the form on a mix the matrix lacks.

## The selftest

The selftest builds synthetic worlds with known coefficients, computing `P1`, `q_H` and the
counts from the 4.6 forms by a fixed-point solve:

- In the noise-free worlds, every coefficient is recovered within 1e-6. `b_E` is named as not
  identified, because no compute load exports.
- The PS5's activity-only world gives D-ACT or D-POW.
- Each class is reached: FITS, FITS MICRO, NO FIT and FAIL (instruments) of M-P; D-POW, D-ACT,
  NO FIT and FAIL (instruments) of M-D. Q1 (amendment 3): every clock resolving or none or 1000
  alone; the soaked point within / beyond `tol_S`, at its bound, absent; the T terms near 0 with no
  temperature effect, recovering the stored heat's drop (2e-4 / C) and leakage (0.3 W / C) within
  10 %, and not identified when `u` is 0.
- Each control c1-c5 fails alone in its own world. c2's world (the launcher's rows only, the drop
  from activity) shows A20 caught: with no judged workload, D-pow passes at every 1500 point but
  fails T-FIT, and M-D is D-ACT with c4 and c5 failing.
- T-FIT: it passes in the noise-free D-pow world and fails D-pow in a D-act world with no judged
  workload (D-ACT).
- A rejected counter, NOT A CLOCK, and a point that is not judged each give their stated result.
- Worlds at each rule's boundary, added by the mutation run: the offset controls' tolerances (a)
  and (b) each just inside (the clock not resolved); W_P from the larger repeat; V1 on r_max alone
  (perturbed at 1000: with the cold-only matrix's ten training points a 2000 point's 1 % error
  reaches 1500 by more than r_max); V1 failing at one point; c1 with one 1500 point
  passing; V3 failing alone; V3 not judged (NOT A CLOCK, no q_L); V2 inside dev(P1) and inside W_P;
  a P1 glitch and a COUNT glitch in one window (the medians hold); `tol_d` just inside for 1500 and
  for title D; T-FIT at its bound; C_COUNT 2 and a drop ten times larger (the workloads' f from COUNT); a rank deficit
  (A16); four training points for five coefficients and W_P missing (M-P without a model: M-D
  still judged on the measured P1, a description only, A15); c3 judged at one clock only (title
  D 2000 not judged: c3 not judged, so not passing, A11).
- 38 malformed tables are refused (every check of `read_table()`; amendment 3: a hot matrix row,
  the soak row at 1000, of L2, cold, twice, without `q_H`, a matrix row without `GfxTemperature`).

- Amendment 3's mutation run: (a)'s tolerance with both W_q (5.5e-4 inside 6e-4); the soaked
  point's R_S with its clock off in q_H and q_L alike (the light ratio divides it out), not judged
  (not compared), and 2000 not resolving while 1000 does; `t_term()` on a hand-made set (y = 5 + 2
  u: the coefficient, the line, rho's formula, r_max 0 with the term; two points not identified);
  M-P's T line from the measured `P1`; M-D's T term in D-act's columns; A15 under FITS: D-pow's k
  fitted on `P1_hat` at the sensor points and title D's windows on `P1_hat` from their counts;
  c5 failing at one 1500 point and passing at the others (c5 passes only at every point); an
  offset row of L2 refused.

Result: 146 of 146 checks (amendment 3 and its mutation run).

## The mutation run

`make mutate-char` (`char_mutate.py`, S7's one mutation run, the 2026-11-29 rule) changes
`char_fit.py` above its selftest at one place per mutant and runs `--selftest`: 119 mutants (115,
then 4 for T-FIT). The first pass left 63 of the 115 alive: 23 table checks never refused, the
T-check's tolerance terms and precedence, W_P, r_max, the medians of V2 and of the workloads' drop,
the clocks with C_COUNT 1. The worlds and refusals above kill all but 7, each listed in
`char_mutate.py` with its reason: equivalent (the explicit `m < n` check, which the rank check
already covers; c3 with L1 hot's counts; c5 with the 2000 prediction, since every synthetic drop is
linear in f), or below the worlds' resolution (`RANK_TOL` 1e-3, C_COUNT's mean, c2 at 2 tol_P, the
residual absolute instead of relative). No mutant showed a rule implemented against the design or
amendment 1.

Amendment 3's run (2026-11-30): 128 mutants (the T-check's 14 and the ACTIVITY + TEMPERATURE
branch's 3 gone with the code; `q1_report()` 11, `t_term()` 8, the soak row and the hot state 4,
A11's c3 and A15's `P1_hat` 3 added). The new and changed ones ran first: 11 of 29 survived, the
checks above kill them all, and with them two listed before (c3 with L1 hot's counts: no hot row
now; the residual absolute: A15's window check pins the relative form). The whole set then ran:
three unchanged mutants had come alive with amendment 3's rewrite of the selftest (the offset
row's load check, reached only by a hot row before; c5 with `any`, whose mixed world had been a
hot one; D-act taken whenever fitted). The first two are killed by the last two checks above;
the third is now equivalent (D-act is fitted only when D-pow fails) and listed. Six listed
survivors remain (the explicit `m < n`, `RANK_TOL` 1e-3, C_COUNT's mean, c2 at 2 tol_P, c5's 2000
prediction, D-act when fitted). No mutant showed a rule implemented differently from amendment 3.
