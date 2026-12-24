# S4: the parts as built, the runs and the amendments (2026-11-26 onwards)

Part of [S4, the clock change's latency](../bc250-power-clock-switch.md). The design they amend:
[design](design.md); its section names ("What is judged", "The runs", "Tests offline") are
cited here as they are there.

## The parts as built (2026-11-26, offline)

`tests/perf/clksw.s`, `clksw_static.py`, `clksw_test.c`, `clksw_judge.py`, `clksw_mutate.py`,
plan `tests/plans/perf-clksw.tests`. Repetitions are numbered from 0 (`<case>-r0.bin` ..
`-r4.bin`). The judge requires exactly 16 brackets. The judge's mutants are versioned:
`make -C tests/perf mutate-clksw` (not in `check`), 140 mutants since amendment 2 (112 after run 1's amendment, 113 before), 130 killed, about 40 min on
8 CPUs; the 10 survivors are listed with their reason in `clksw_mutate.py` (`EXPECTED_SURVIVORS`), and the run
fails when a survivor is not listed or a listed one is killed. Each survivor is unreachable
(the size check first), equivalent on the selftest's data (C2 with `leave` only; the noise
bound's judged tolerances from the train repetitions, or its held-out deviation against the
full median), within `w` of the write (`T0` with `d_hi`), printing only (the TSC's us scale), or
a tolerance choice that the synthetic noise cannot separate (arrived with `tol_q(A)`; stall (q)
with the smaller tolerance; C3's excess tolerance x 2 and its dm threshold at 2 tol).

## Run 1 (2026-11-26): refused by its data checks; the amendment

Run `20261126-221629-perf-clksw`, deployed the 2026-11-26 commit, the author present.
Every case exited 0; the kernel logs held only the expected `Unsupported clock type` lines (0,
0, 15 x 5, 9: the counts of design.md, "The runs"), no other line. The judge (`--runs 1`) gave **FAIL, data
checks**, no answer read. Two causes, both in the parts, neither in the board:

1. **The polls read stale data.** The marker was written by a CP DMA fill at the head of the
   sampler's IB, so the first polls, right after the submit, ran before it and found the
   previous repetition's samples (or a former owner's data) as "written": 1102 of 1102 polls
   saw a sample at 1000 MHz from the first poll, and the epoch intersection was empty by up to
   22 million ticks (the late `r` of a sample "seen" at the first poll). The judge's own check
   caught it; `sw-no-dispatch` showed it too (rep 0: 1 poll saw a sample, with no dispatch) but
   did not judge it. Fix (`clksw_test.c`): the CPU writes the marker over the sample area and
   its guard before the submit; `--no-dispatch` first writes the marker's complement, and now
   fails (exit 3) when any poll saw a sample, so a fill placed after the polls is seen.
2. **`OD_VDDC` is a measurement.** Linux v6.18.62 `cyan_skillfish_ppt.c`,
   `cyan_skillfish_print_clk_levels`, case `SMU_OD_VDDC_CURVE`, prints
   `cyan_skillfish_get_smu_metrics_data(METRICS_VOLTAGE_VDDGFX)`, the firmware metrics'
   `Current.Voltage[1]`; the request goes to the firmware as an SVI2 VID
   (`(1550 - vddc) * 160 / 1000`, case `PP_OD_COMMIT_DPM_TABLE`). Run 1 read 987 mV (and once
   981) at 2000 MHz after the settle, 993 at 1000 and 1250. The rule "993 mV" was a wrong
   reading of S3's data; the judge now checks only that the read took place and reports the
   value. Not checked by this test: the voltage the firmware applied (the write's success and
   S3 are the evidence).

Neither fix changes a tolerance, a threshold or the verdict's rules about the clock. Run 1's
files (`private/power/s4-20261126/run1-void/`) are not judged again; run 1 is repeated with the
fixed tool, and only the repeat makes the tolerances. Reported from the void run, not judged:
the fence at `t_sub` + 1100.03 ms (1000 MHz), 880.43 ms (1250), 553.02 ms (2000); wave 0's
`dm/dr` about 10.15, 12.68 and 20.22.

## Run 1 repeated (2026-11-26): data valid, control C3 failed

Run `20261126-223034-perf-clksw`, deployed the 2026-11-26 commit, the author present.
Every case exited 0; the kernel logs as expected (0, 0, 15 x 5, 9), no other line. The
no-dispatch control: 0 records written, 0 polls saw a sample. Judge `--runs 1`
(`private/power/s4-20261126/run1/`): **FAIL, control C3 did not fail (20 of 20 waves)**; no
answer read (runs 2-4 not run). Valid: every epoch intersection (w 15.7-25.8 us), the
tolerances and the noise-bound check at 1000, 1250 and 2000 MHz:

| P | q_P | tol_q | dm_nom | tol_dm (cycles) |
|---|---|---|---|---|
| 1000 | 10.13810 | 0.009615 | 8516 | 0.000117 (1) |
| 1250 | 12.67262 | 0.005988 | 8516 | 0.000117 (1) |
| 2000 | 20.27619 | 0.009734 | 8516 | 0.000235 (2) |

Why C3 failed, from the files (measured, not yet a rule):

1. **`dm` has a per-repetition level.** Within a repetition `dm` is constant to a cycle, but
   the level is 8516 in some repetitions and 8517 in others (8517, both waves: `ctl-2000-r1`,
   `-r4`, `stall-1000-r0`, `-r4`, `stall-2000-r0`, `-r2`); in an 8517 repetition wave 0's interval 2 is
   8518 and wave 1's interval 1 is 2 cycles below the level; interval 1 differs from the level by one
   cycle in many other repetitions. The five `ctl-1000` repetitions all
   sat at 8516, so `tol_dm(1000)` is 1 cycle and `stall-1000-r0` / `-r4`'s interval 2 (8518)
   read as a stall (dm). The noise-bound check passed because the train and held-out
   repetitions happened to share the level: the dm noise is not bounded across repetitions at
   this sample size, and a switch case at 1000 MHz on the 8517 level would give a false stall.
2. **The excess is not 21 E.** The stall interval is 16911 (8516 level) or 16912 (8517
   level): 8395 cycles above its own repetition's level in all 20 waves, 21 E - 5 for E = 400
   (20.9875 per extra iteration). The 21 cycles per iteration (S3) was observed on whole
   windows and its meaning inferred; at this resolution it does not hold, and one E cannot
   separate a per-iteration cost from a constant.

Next (a new pre-registered amendment, reviewed before any run): `dm` judged against its own
repetition's median, the dm tolerance from every no-write repetition at that level, and C3's
size from two E values (the excess's slope and offset measured, not assumed). Run 1 is then
repeated.

## Amendment 2 (2026-11-26, after run 1 repeated, before any further run)

Pre-registered: written and reviewed before run 1 is repeated; only the repeat makes the
tolerances. It replaces the stall (dm) row of "What is judged" and control C3; every other rule
stands. No factor is chosen by hand: each bound below is a tolerance measured by the controls,
times the number of measured values it combines.

**The level.** For each wave of each repetition, `lvl` is the median of `dm_i` over all its
intervals `i = 1 .. N-1` (an odd count, so one measured value; a stall is one interval of
131071 and does not move it). Run 1 repeated is why: `dm` is constant to a cycle inside a
repetition, but the level is 8516 or 8517 from one repetition to the next (both waves), and the
deviations from the own level are only at intervals 1 and 2, at most 2 cycles, in all 25
repetitions (checked on those files when this amendment was written; that check is not a
verdict).

**`tol_dm(P)`**, per clock: the largest `abs(dm_i / lvl - 1)`, each interval against its own
wave's and repetition's level, over every no-write repetition at P: every interval of `ctl-P`
and every interval of the stall cases at P (`stall-P`, `stall-P-e800`, `stall-P-e1200`) except
their interval `S + 1`. `dm_nom(P)` (the median of the levels) is reported, not judged. `q_P` and
`tol_q(P)` are unchanged (from `ctl-P` alone). The median of the levels, `dm_nom(P)`, is taken over the same cases as
`tol_dm(P)`. One level per wave also in a switch repetition assumes that `dm` does not depend
on the clock: run 1 repeated measured 8516 at all three clocks; were it false, the intervals on
one side of the change would read as stalls (dm), an answer SEEN, never a silent NONE.

**The noise-bound check, same base.** For `dm`: `tol_dm(P)` computed from repetitions 0-2 of
those cases alone MUST hold for every interval of their repetitions 3-4 (`S + 1` excluded), each
against its own level. For `q`: unchanged.

**Stall (dm)** (write repetitions, "after" intervals): an interval with
`dm_i > lvl (1 + max(tol_dm(A), tol_dm(B)))`, `lvl` the wave's own level in that repetition; its
excess `dm_i - lvl` cycles, in time at the interval's own `q`.

**C3, the stall detector sees a pause of the size asked**, at P = 1000 and 2000, from three
stall cases per clock with `E` = 400, 800 and 1200 (`stall-P`, `stall-P-e800`, `stall-P-e1200`;
S = 65536, no write). One `E` cannot separate a per-iteration cost from a constant (run 1
repeated: 8395 = 21 E - 5 at E = 400), and two fit any line exactly; three test the line. Write
`x = dm_{S+1} - lvl` per wave and repetition, `t = tol_dm(P) lvl` (cycles, the largest
deviation of one interval; in conditions 4 and 5, which combine waves, the largest `t` of the
waves at P), and `X(E)` the median of `x` over the case's waves and repetitions.
C3 holds at P (else it "did not fail") when all of these hold:

1. `tol_dm(P) < 0.5`;
2. in every repetition and wave of the three cases: the stall (dm) intervals (`dm_i > lvl (1 +
   tol_dm(P))`, every interval searched) are exactly `[S + 1]`, and there is no stall (q);
3. the same size everywhere: `abs(x - X(E)) <= 2 t` for every wave and repetition (`x` and
   `X(E)` are each one interval `S + 1` against its level, each off by at most `t`);
4. the size grows with `E`: `X(800) - X(400) > 2 t` and `X(1200) - X(800) > 2 t` (a pause of
   constant size, or an excess measured in the wrong interval, fails);
5. the size is linear in `E`: `abs(X(1200) - 2 X(800) + X(400)) <= 4 t` (the second difference
   of three sizes, each off by at most `t`, weights 1, 2, 1).

Reported per P, not judged: the slope `a = (X(1200) - X(400)) / 800` (cycles per extra
iteration) and the offset `b = X(400) - 400 a`; S3's 21 cycles per iteration for comparison.
The constant 21 is no longer judged.

**How the PS5 does it, and what we lack.** It does not apply: this is the instrument that
measures a pause, not a part of the console's model (the PS5's clock is changed by its firmware,
section "How the PS5 does it"). What we lacked was a measured per-iteration cost at the
resolution of one interval; the three stall sizes measure it.

**The cost.** Four more cases in run 1 (`stall-1000-e800`, `-e1200`, `stall-2000-e800`,
`-e1200`), each as `stall-P` (5 repetitions, about 9 s); the stall lengthens one interval to at
most about 4 times its length (E = 1200: about 34 us at 1000 MHz), negligible in the dispatch of
about 1.1 s.

**As built (2026-11-26, offline).** `clksw_judge.py` follows this amendment, with
the readings above. Since condition 2's "exactly `[S + 1]`" can only fail when `S + 1` is not
above `t` (the tolerance already holds every other interval of those cases), its mutant
"contains" survives as equivalent (the limit, found by the review: a real extra hold inside
repetitions 0-2 of a stall case widens `tol_dm(P)` instead of failing condition 2; it is caught
by condition 1 only when `tol_dm` reaches 0.5, or by the noise-bound check when it falls in
repetitions 3-4; the printed `tol_dm` and smallest pause show it); so does condition 4's `>` as `>=` (no step of exactly `2 t`
in the synthetic data). The selftest's synthetic model no longer has a per-sample cost that is
not clock-bound (`C_T`): with one level per wave it made false stalls in switch waves, and the
board's `dm` does not depend on the clock. Judged on run 1 repeated's files (`--runs 1`, FAIL for
the 20 missing e800 / e1200 files, as it must): `tol_dm` 2 / 1 / 2 cycles at 1000 / 1250 / 2000,
the noise-bound check holds, and every wave of `stall-1000` and `stall-2000` has its one stall
(dm) at `S + 1` with `x` = 8395 cycles against its own level. Not a verdict: run 1 is repeated.

## Runs 1-4 with amendment 2 (2026-11-26, captures `20261127-0111..0118`)

Deployed the 2026-11-26 commit, one run at a time, run by the session with the author's
go-ahead. Every case exited 0; every kernel log as expected (0, 0, 15 per ctl / stall case, 30
per same / sw case, 9 per `set-1000`), no other line; the no-dispatch control 0 records, 0 polls
seeing a sample. Files: `private/power/s4-20261127/run1b`, `run2`, `run3`, `run4` (each with the
judge's output, `judge.txt`). Judge `--runs 1,2,3,4` over the four: **VERDICT NONE**, every data
check, the noise bound and every control as required.

- Tolerances (run 1b): `q_P` 10.13810 / 12.67262 / 20.27619, `tol_q` 0.009734 / 0.006106 /
  0.009615, `tol_dm` 2 / 2 / 2 cycles (`dm_nom` 8516) at 1000 / 1250 / 2000.
- C3 at both clocks: `X` = 8395, 16795, 25195 cycles for E = 400, 800, 1200 in every wave and
  repetition; slope 21.0000 cycles per extra iteration, offset -5 cycles.
- **Stall: NONE** over 20 switch and 10 B = A repetitions, both waves (the smallest pause each
  case could see: 0.001-0.002 us). The message alone (B = A) moves neither the clock nor the
  work.
- **The change starts before the write returns**, in every repetition: `leave` is 36-74 us
  before `t1` (all four transitions). Against `t0` it follows the write's own length (`t1 - t0`
  348-1326 us in the switch repetitions): 284-1290 us.
- **Down (2000 -> 1000, 1250 -> 1000): one step.** `arrive` = `leave` in every wave; the
  transition is the one straddling interval.
- **Up: a ramp.** 1000 -> 1250: 6711 intervals off both levels, `arrive` 4.91-4.95 ms after
  `t1`, length 4.97-5.00 ms. 1000 -> 2000: `arrive` median 22.9 ms after `t1`, length median
  22.95 ms (8 of 10 waves within 22.0-23.0 ms). About 50 and 44 MHz per ms.
- Both waves `leave` in the same interval to within one interval (one clock for both CUs seen).

**What is not an answer: the upper bound of 1000 -> 2000's `arrive`.** Two waves (`r2` wave 1,
`r3` wave 0) give `arrive` 231 and 358 ms, each set by one interval long after the ramp (`r3` wave 0 has a
second such interval, so three in all): `dm`
8517 over `dr` 416 ticks, `q` 20.4736, beyond `q_2000 (1 + tol_q)` 20.4711. `tol_q(2000)` was set
by 8516 / 416 (an 8516-level control); `dr` moves in steps of 4 ticks (416-428), so on an 8517-level
repetition the same step is one cycle beyond. It is the per-repetition level, now in `q`; the
rule is not changed after the data. Pre-registered next (amendment 3, before this answer is
final): `q`'s tolerance on the same per-level base as `dm`. The stall answer and `leave` do not
depend on it (no stall (q) was seen; `leave` is the first excursion and C2 held), nor does the
median of `arrive`; the median `arrive` of 1000 -> 2000 is reported as measured. Amendment 3 is judged on new
runs only (run 1 and run 3 again): judging these files with it would change a rule after the
data.

## Amendment 3 (2026-11-27, offline, before any further run): `q` against the wave's own level

Pre-registered: written and reviewed before run 1 and run 3 are run again. It changes the `q`
of every rule of "What is judged" and of amendment 2; every other rule stands. The files of
2026-11-27 are not judged with it (that would change a rule after the data); their verdict
stays the one above.

**Why.** On the board `dm` is constant to a cycle inside a repetition, at a level of 8516 or
8517 cycles that moves from one repetition to the next (amendment 2), and `dr` moves in steps
of 4 ticks: in all 75 files of 2026-11-27 every `dr` is a multiple of 4 and every `r` is 2
modulo 4 (checked when this amendment was written; not a verdict). One cycle more per interval
is 0.05-0.1 tick of time (at 2000 and 1000 MHz), a fortieth of a step or less, so the observed
`dr` does not see the level while `q = dm / dr` carries it in its numerator: on an 8517-level
repetition `q` sits 1 / 8516 = 1.2e-4 above the same `dr` on an 8516-level control, and the
largest `q` of the controls (8516 / 416 at 2000 MHz) is beaten by one cycle (8517 / 416), the
three late intervals above. Amendment 2 already took each `dm_i` against its own wave's level;
`q` did not.

**The rule.** For every interval of every wave, `q_i = (dm_i - lvl + R) / dr_i`: `dm_i` against
its own wave's level `lvl` (amendment 2's median of its `dm_i`), on one reference level `R`, the
median of the levels of every `ctl-*` wave (one value per judge call, over the three clocks:
`dm` does not depend on the clock, amendment 2). `q` stays a clock in cycles per tick. `q_P`
(the median) and `tol_q(P)` (the largest `abs(q_i / q_P - 1)`) are taken from these `q_i` of
`ctl-P`, and every rule that reads `q` reads them: level A and C5, arrived, leave, arrive,
stall (q), C2, C3's condition 2 (no stall (q)) and the noise-bound check for `q`. Stall (q)'s
excess is `dr_i - (dm_i - lvl + R) / min(q_A, q_B)`; stall (dm)'s is unchanged, `(dm_i - lvl)`
cycles at the interval's own `q`.

**Why this form.** It is amendment 2's base (each `dm_i` against its own wave's level) applied
to `q`'s numerator, with no factor: the numerator is `R + (dm_i - lvl)`, the same integers in a
wave of any level, so the level leaves `q` exactly; on the board's searched intervals (`dm_i =
lvl`) it is `R / dr_i`. The other forms: dividing by the level, `(dm_i / lvl) / dr_i`, leaves
the level in `(lvl + j) / lvl` when an interval is `j` cycles off its level (`j (lvl' - lvl) /
(lvl lvl')` apart for two levels: tiny, but a tolerance that is a largest value is beaten by
any amount); a `tol_q` per level has no tolerance for a level the controls did not
show at that clock (2026-11-27: `ctl-2000` showed only 8516, while three `sw-1000-2000`
repetitions and one `same-2000` were at 8517); widening `tol_q` by the levels' spread adds a term
chosen for the purpose.

**Its premise, checked (a data check), and what is left.** The level still takes time: one
cycle more per interval is `1 / q` tick more of `dr`, which this form does not remove. The
form needs that time to stay below `dr`'s step. Per judge call: `s` = the greatest common
divisor of every `dr` of the `ctl-*` cases (the measured step; 4 on the board, 1 for a reader
that counts every tick); `D` = the largest level minus the smallest over every wave of every
repetition judged; the check holds when `D / q_min < s`, `q_min` the smallest `q_P` (the slowest
clock, where a cycle is the most ticks). Otherwise a data-check FAIL ("the levels' spread is
visible in dr"), never an answer. Within it, the level's time can still carry an interval
across a step at the far end of `dr`'s spread, a step the controls did not reach: a false
excursion. That residual is stated, not removed: in the selftest's model of the board (`dm`
constant, `r` read 0-8 ticks late, in steps of 4) a spread of 0.1 and 0.2 tick at 1000 MHz gave
no false excursion, 0.3 tick gave one (one interval of a `same-1000` wave, a false C2: a FAIL;
one seed each). In a switch repetition (A != B) the same excursion is not a FAIL: it moves
`leave` earlier or `arrive` later to that interval, silently. The premise check does not bound
this residual (0.3 tick is below `s` = 4); the files of 2026-11-27 have `D` = 1 cycle, 0.099 tick at 1000 MHz and
0.049 at 2000 MHz, with `s` = 4 (stated for scale, not a verdict). A false excursion of this
kind is the first or last interval beyond `tol_q` by one `dr` step; the judge prints `D / q_min`
and `s` with the tolerances.

**How the PS5 does it, and what we lack.** It does not apply: this is the instrument, not the
console's model (section "How the PS5 does it"). What we lack is a time read finer than 4 ticks
inside the shader; the rule takes the level, which the 4-tick step cannot see, out of the clock
reading's numerator.

**What it changes, and what not.** The stall answer and `leave` of the runs above did not depend
on it (above). It decides whether `arrive` of 1000 -> 2000 has an upper bound set by the ramp or
by one interval long after it. New runs: run 1 (the tolerances) and run 3 (1000 -> 2000), then
runs 2 and 4 again, since every write repetition is judged by the new `q`.

**As built (2026-11-27, offline).** `clksw_judge.py` follows this amendment; its independent
recomputation in the selftest computes `R`, `q` and the stall excesses on its own. The
selftest's synthetic reader gained the board's model (`rq` 4: every `r` rounded down to a
multiple of 4; `rj` 8: each `r` read 0-8 ticks late; `jit` 0: `dm` constant), used by the
cases whose levels move: (a) ctl and stall repetitions one cycle up and two write repetitions
two up (NONE, `tol_dm` not widened); (g) a held wave in a repetition 10 cycles up (its excess
6000 cycles against its own level); (h) every repetition of `sw-1000-2000`, `same-2000` and
`sw-2000-1000` one cycle up, 2026-11-27's case (NONE, the latency inside its reported
interval; the judge before this amendment, `q = dm / dr`, gives a false C2 on those synthetic
files);
a stall (q) in a repetition two cycles up (its excess compared with the recomputation); C3
with `stall-1000` one cycle up (each `x` against its own level, 21 E). The premise's control:
one write repetition 15 cycles up and one 10 cycles up (exactly one step, 1.000 tick), each a
data-check FAIL naming the premise, with every `r` read (`s` = 1). 88 selftest cases (85 before).
The judge's mutants: 150 (140 before), 140 killed, the same 10 listed survivors; the 10 new
ones (q without the level, divided by it, with the level not taken off, `R` the mean, the
stall (q) excess without the level, the premise off, `<=`, at the fastest clock, with `s` = 1
and with `D` = 0) are all killed. `make -C tests/perf check` and `make -C system check` pass.

## Runs 1-4 with amendment 3 (2026-11-27, captures `20261127-1250..1253`, `-1304`)

Deployed the 2026-11-27 09:40 commit (runs 1-4) and the 2026-11-27 10:03 commit (the controls'
run: this document's split only), one run at a time, run by the session with the author's
go-ahead. Run 1 `20261127-125026`, run 3 `-125222`, run 2 `-125259`, run 4 `-125334`; their
`sw-check-only`, `sw-no-dispatch` and `set-1000` were left out of those runs and run after
them, together (`20261127-130427`; they feed no rule of the judge). Every case exited 0; every
kernel log as expected (15 per ctl / stall case, 30 per same / sw case, 0 per
`sw-check-only` / `sw-no-dispatch`, 9 for `set-1000`), no other line; the no-dispatch control
0 of 1310810 records written, no poll saw a sample. Files: `private/power/s4-20261127b/run1`,
`run2`, `run3`, `run4`; the judge's output `judge.txt` there.

**VERDICT: FAIL (data check): the noise is not bounded at this sample size**, at two of the six
measures. The rest of the judge's output is not an answer (design, "What is judged": a data
check FAIL is never an answer):

| P | measure | train (reps 0-2) | held out (reps 3-4) | the interval beyond it |
|---|---|---|---|---|
| 1250 | `dm` | 0.000117 (1 cycle) | 0.000235 (2 cycles) | `ctl-1250-r4` wave 1, interval 1, `dm` 2 cycles below its level 8517 |
| 2000 | `q` | 0.009615 (`dr` 416) | 0.009667 | `ctl-2000-r4` wave 1, interval 1, `dm` 2 cycles below its level, `dr` 424 |

The other four held: `q` at 1000 / 1250, `dm` at 1000 / 2000 (whose base holds the stall cases
too, four times `ctl-1250`'s intervals). Amendment 3's premise held: levels 8516..8517 over
150 waves, `D` 1 cycle = 0.099 tick at 1000 MHz against `s` = 4. C3 held at both clocks
exactly as before (`X` 8395 / 16795 / 25195, slope 21.0000, offset -5).

**Where the noise is (observed, not judged).** Over the 90 ctl and stall waves of these runs
and the 90 of 2026-11-26/27's (`s4-20261127/run1b`), every interval whose `dm` is off its
wave's level is interval 1 or 2 of the wave, by 1 or 2 cycles (here: interval 1 -1 cycle 34
times, -2 11, +1 11; interval 2 +1 11; there: 28, 7, 17; 7); `S + 1` of the stall cases aside,
every interval from 3 to N - 1 equals the level exactly. Both FAILs are interval 1. `dr`
moves in steps of 4 ticks (1000 MHz: 832-844; 1250: 668-676; 2000: 416-424, 416 seen in two
repetitions of five), so `q`'s largest deviation is set by `dr`'s rarest step as well.

**Reported, not an answer (the verdict is FAIL).** Stall: none in any write repetition.
`leave`'s interval lies 37-73 us before `t1` in all four transitions (each wave's interval, both edges). Down
(2000 -> 1000, 1250 -> 1000): one step (`arrive` within one interval of `leave` in every wave). 1000 -> 1250: `arrive` 4.89-4.95 ms after `t1`.
1000 -> 2000: `arrive` 21.86-22.93 ms after `t1` (both edges) in all 10 waves: no
interval long after the ramp, unlike the runs with amendment 2.

**Next, pre-registered before any further run (amendment 4):** the design's rule for this FAIL
("a margin derived from the measured noise, a new pre-registered rule"). Amendment 4 is judged
on new runs only; these files keep this verdict.

## Amendment 4 (2026-11-27, offline, before any further run): the start transient and the readers' steps

Pre-registered: written and reviewed before runs 1-4 are run again. It changes which intervals
the rules read and how `tol_q` and `tol_dm` are taken from the controls; every other rule
stands, amendments 2 and 3 included. The files of runs 1-4 with amendment 3 keep their FAIL:
judging them with this amendment would change a rule after the data (they are run through the
new judge below only to check its code).

**Why: two sources of the tails that beat the noise bound.**

1. **The start transient.** Over the 180 ctl and stall waves of the two sets
   (`s4-20261127/run1b`, `s4-20261127b/run1`) every `dm` off its wave's level is interval 1 or 2
   (interval 1: -2 to +1 cycles; interval 2: +1); from interval 3 on every interval equals the
   level exactly (`S + 1` of the stall cases aside). The 60 write waves of `s4-20261127b`
   (runs 2-4) show the same: no interval from 3 on is off its level, before or after `T0`
   (checked when this amendment was written; not a verdict). Both FAILs were interval 1. This
   is a start-up of every wave, not the noise a tolerance measures; its cause is not known (not
   investigated).
2. **The readers' steps.** `dr` moves in steps of `s` = 4 ticks and its extremes are rare: over
   the 1310690 intervals (from 3 on) of each `ctl-P` of `s4-20261127b`, `dr` 416 appears 8
   times at 2000 MHz, 832 192 times at 1000 MHz. A tolerance that is the largest value seen is
   set by the rarest step; when the held-out repetitions hold a step the train ones did not,
   the noise bound fails although only the repetition the rare step fell in changed (2000
   MHz's 416 was seen in 2 of 5 repetitions). `dm` is a reader of the same kind, an integer
   counter (a step of one cycle): with the head left out its controls deviate by 0 cycles at
   every interval on the board, so a largest-value tolerance would be 0, beaten by the first
   interval one cycle off.

**The rule.**

- **The head.** `HEAD` = 2: intervals 1 and 2 of every wave are left out of `q_P`, `tol_q`,
  `tol_dm`, the noise-bound check, level A and C5 (now the median `q` of the "before"
  intervals 3 .. `nb - 1`; with none, the level A check fails), and C3's search (condition 2).
  `leave`, `arrive` and the stalls are searched over the "after" intervals as before: when level
  A passes, the first "after" interval is past the head. The level (amendment 2's median of
  every `dm_i`) and `R` (amendment 3) are unchanged: two intervals do not move a median of
  thousands.
- **The head's premise (a data check).** Per clock P, over the cases of `tol_dm(P)`: the largest
  `abs(dm_i - lvl)` at interval 3 MUST NOT exceed the largest at every interval from 4 on
  (`S + 1` excluded); else FAIL ("the start transient reaches interval 3"). On the board (`dm`
  exact from 3 on) it reads "interval 3 on its level"; in a model with per-interval noise,
  "interval 3 no noisier than the rest". Without it, a transient one interval longer in a train
  repetition would widen the tolerance silently (in a held-out one the noise bound catches it).
- **One reader step.** Each tolerance holds the controls' largest deviation one step of its
  reader beyond:
  - `tol_q(P)`: the largest `abs(n_i / (dr_i -+ s) / q_P - 1)`, `n_i = dm_i - lvl + R`
    (amendment 3's numerator) and `s` amendment 3's r step (the gcd of every `dr` of the
    `ctl-*` cases): each interval's `q` with its `dr` read one step earlier and one later.
    `q_P` is unchanged (the median of the `q_i`, from interval 3 on).
  - `tol_dm(P)`: the largest `(abs(dm_i - lvl) + 1) / lvl`.
  - The noise-bound check builds the train tolerances the same way from repetitions 0-2 and
    compares them with the plain deviations of repetitions 3-4 (`abs(q_i / q_P - 1)` with the
    train repetitions' median as `q_P`, `abs(dm_i - lvl) / lvl`): a held-out interval one step beyond the train extreme holds; two
    steps fail.

**Why this form.** The step is the reader's own resolution, measured per judge call (`s`) or
fixed by the counter's unit (one cycle), not a factor: the board's rare values are points of
the same lattice, and one step is the smallest margin that holds the lattice's next point. The
other forms:

- the head without the step: `tol_dm` would be 0 cycles (above), the lattice failure again;
- the step without the head: it would hold both of today's FAILs (1250 `dm`: train 1 + 1
  against held-out 2; 2000 `q`: held-out `(R - 2) / 424` inside `dr` 412-428), but the transient
  would set `tol_dm` (3 cycles instead of 1): a tolerance sized by a start-up, not by the noise;
- a longer head (3 or more): no interval from 3 on shows it, and the premise catches it;
- a margin of more than one step, or a factor on the tolerance: chosen by hand;
- the stall cases pooled into `tol_q`'s base (four times the intervals at 1000 and 2000): the
  rare steps would be seen more often, not bounded, and 1250 keeps `ctl-1250` alone;
- the step on the train tolerance only, or on the judged one only: the noise bound would then
  not test the rule that judges.

**What it costs.** `tol_q` grows by one step: on the 2026-11-27 files (below) 0.014493 /
0.012048 / 0.019417 at 1000 / 1250 / 2000 MHz, against amendment 3's 0.009615 / 0.006106 /
0.009667 on the same files (`s4-20261127b/judge.txt`; stated for scale). A clock stop is seen
(stall (q)) when it lengthens an interval by about one more step (4 ticks, 0.04 us); the
smallest pause each case could see stays set by `tol_dm`, now one cycle (amendment 3 on the
same files: 2 cycles, set by the head). The noise bound becomes blind to a tail finer than
one step of its reader: a held-out maximum must now beat the train one by more than a step. Its
selftest control (design, "a Gaussian tail MUST give this FAIL") keeps its meaning only with
tails wide against the step: `dm` sigma 20 cycles and each `r` read with a Gaussian error of
sigma 7 ticks (before: 2 cycles and a uniform 0-3 ticks); seeds 1-30 were caught 27 times when
this was written (seeds 1-10 alone 7), so the control takes 20 seeds and requires at least 16
(the design's 8 of 10). Amendment 3's residual (the level's time carrying an interval across a
step beyond the controls' extreme) now needs two steps: reduced, not removed.

**How the PS5 does it, and what we lack.** It does not apply: this is the instrument, not the
console's model. What we lack is the cause of the start transient; it is left out, not
explained.

**What it changes, and what not.** Runs 1-4 again, with `sw-check-only`, `sw-no-dispatch` and
`set-1000` inside each run as "The runs" lists (with amendment 3 they ran after the four,
together). The rules' meaning is unchanged: only the intervals they read and the tolerances'
margin.

**As built (2026-11-27, offline).** `clksw_judge.py` follows this amendment (`HEAD`, the head
premise, the two steps); its independent recomputation in the selftest takes the head and the
steps on its own. The synthetic reader gained `head` (cycles added to given intervals) and `gr`
(a Gaussian `r` error); `gauss` is now `dm`'s sigma. New selftest cases: (i) the board's model
with 2026-11-27's transient (interval 1 two cycles low, interval 2 one high) in every write
repetition and in the held-out ctl and stall repetitions alone: NONE, `tol_dm` 1 cycle; (i2)
interval 1 400 cycles and interval 2 five up in every repetition of every case: NONE; (i3)
interval 1 400 cycles up in the held-out ctl and stall repetitions alone: NONE, the noise bound
holds; (j) the transient one interval longer in a train repetition (board model, interval 3 one
cycle low) and (j2) interval 3 ten cycles up with per-interval noise: each a FAIL naming the
head premise; (k) one held-out `r` read one step (4 ticks) early: NONE at the train tolerance's
edge, and (k2) two steps: the noise bound's FAIL; (l) one held-out interval one cycle up: NONE,
and (l2) two cycles: FAIL; (l3) one interval of a write repetition one cycle up: no stall;
(a2) the stall repetitions 1 and 3 two cycles up (beyond `tol_dm` against `dm_nom`; C3 judges
each against its own level): NONE. The level A case "1.6 tol_q(1000) high" is rebuilt on the
new `tol_q` (10.0 x 1.0036 MHz); (k3) a clock stop of two r steps (8 ticks) at 1000 MHz after
2000 -> 1000 in the board's exact model: within the larger `tol_q` (2000's 0.0096), beyond the
smaller (1000's 0.0048): no stall. The selftest passes (102 cases; the Gaussian control caught
17 of 20 seeds). Mutants: 167 (17 new for this amendment), 159 killed, 8 survivors, each listed
with its reason. New: "A4 level A reads the head" (equivalent: two intervals do not move the
median of the "before" intervals). Now killed and removed from the list: amendment 2's
"judged tolerances / tol_dm from train only" (by (k) and (l)) and "stall q: max tol -> min tol"
(its reason, the two clocks' `tol_q` closer than the noise, no longer held with the step: by
(k3), added on review). "C3 cond 2: against dm_nom" survived a first pass (one cycle against
`dm_nom` is within `tol_dm` with the step): case (a2) was added for it.
Judged with this amendment, as a check of the code and not a verdict: `s4-20261127b` (runs 1-4
with amendment 3) and `s4-20261127` (with amendment 2) both give NONE, the head premise holds
(interval 3: 0 cycles, later: 0), the noise bound holds at all six measures, `tol_dm` 1 cycle;
1000 -> 2000's `arrive` after `t1` 21.85-21.94 ms in `s4-20261127b` and 21.89-21.94 ms in
`s4-20261127` (corrected 2026-11-27: this sentence first gave 21.85-21.94 ms "in both", the union).

The runs judged by this amendment, and the answer: [runs-amendment-4.md](runs-amendment-4.md).
