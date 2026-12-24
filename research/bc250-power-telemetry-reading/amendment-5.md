# S6, amendment 5: B3 with the rate fitted from the run's own brackets (2026-11-29)

Part of `research/bc250-power-telemetry-reading.md` (at its 500-line limit; amendments 1-4 and
the run records in this folder). Written **after** run 11 failed amendment 2 B3's overlap check
(`results-runs-1-10-11.md`) and before run 11 is run again. Rules changed: B3's offsets and the
window's ends in CPU time (D1-D2). Every other check, threshold and class of amendment 2 (B1,
B2, B4, B5) and of sections 4-8 stays.

## D0. Why B3 changes

B3 converts `s_memrealtime` ticks to CPU nanoseconds at exactly 10 ns a tick (100.000 MHz) and
says a rate error is "inside the brackets' width". Run 11 measured the two clocks 1865 / 1857 ppm
apart (a line through every bracket, `results-runs-1-10-11.md`), so from the opening bracket to
the closing one (299.5 ms at 1000, 154.4 ms at 2000) the offset `t - 10 r` moves 0.56 / 0.29 ms,
more than most brackets are wide (medians 79 / 67 us). The check failed on that premise, not on
the time line inside one repetition (D3).

## D1. The rate: a line through the opening brackets

Per load case, the rate is fitted from the case's **opening brackets** (seq 0), one per
repetition: the least-squares line `t = a + k r` through the points `(r0, (t_a + t_b) / 2)`,
`r0` the bracket's record, `t_a` / `t_b` its stamps. `k` is in CPU ns per tick; `f_fit = 1000 / k`
MHz. Computed in exact rational arithmetic (Python `fractions`), so a synthetic world whose
points lie on a line gets that line's `k` exactly.

- The **closing brackets** (seq 1) are not in the fit: they test it (D2's check can fail).
- Data checks (FAIL, before any class): at least 2 repetitions whose opening bracket passed its
  record check (fewer: no slope, the check could not fail); the opening brackets' `r0` strictly
  increasing over the repetitions (the counter runs forward; equal `r0` gives no slope).
- Reported, not judged: `f_fit` (MHz), the opening brackets' largest residual
  `|(t_a + t_b) / 2 - (a + k r0)|`.

## D2. B3 with `k`

- A bracket's offset interval is `[t_a - k r0, t_b - k r0]` (B3's with `k` for 10).
- Data check, unchanged in form: per repetition the two intervals overlap (touching accepted).
- The hull `[o_lo, o_hi]` as B3. A pair is **under load** when its first read's
  `t0 >= k min r1 + o_hi` and its last read's `t1 <= k max r0 + o_lo`.
- The windows' lengths are reported as `k (max r0 - min r1)` ns.

## D3. What the overlap check now tests, and the residual's bound

- **The classification does not need the rate.** If within one repetition the clocks are
  related by any line `t = a' + k' r`, the offset `t - k r` is a line in `r` too, so between the
  two brackets it lies between their two true offsets; each true offset is inside its bracket's
  interval (the record's `r0` was read between `t_a` and `t_b`); so it is inside the hull, and a
  pair B3 calls under load is inside B2's window for any `k`. A wrong `k` widens nothing; it only
  makes the overlap check fail, as run 11's did.
- **The overlap check tests that the line holds inside each repetition at the case's rate.** It
  fails when the closing bracket's true offset leaves the opening one's interval: a local rate
  off `f_fit` by more than (the two brackets' widths, summed) / (their spacing) always fails it,
  and one by more than about half that typically does. At run 11's medians, 158 us / 299.5 ms =
  528 ppm guaranteed, about 264 ppm typical (1000), and 134 us / 154.4 ms = 868 / 434 ppm (2000);
  a wide bracket loosens it for its own repetition only. `k > 0` is not checked: it holds
  whenever the opening stamps rise with `r0` (two sequences in the same order have a positive
  covariance). This is the residual's bound: no separate
  threshold is added.
- The residual of D1's line over the whole case (seconds) is reported, not judged: an offset
  that wanders over seconds (a step between repetitions, a slow curve) does not move the
  classification, which uses each repetition's own hull.

## D4. Not decided here

- Which clock is off (the GPU's 100 MHz reference or CLOCK_MONOTONIC): the third clock's check,
  next step. `f_fit` is a ratio between the two clocks, not a frequency of either.
- B4's clock point stays `100 MHz x` the median `(m1 - m0) / (r1 - r0)` (nominal): its margin is
  125 MHz against a scale uncertainty of 0.19 % (about 4 MHz at 2000).

## D5. Seen data, stated

This rule was written after run 11's data was seen, and checked on it before being written:
with D1 and D2, 0 of 20 repetitions fail to overlap at either point; `f_fit` 99.8136 (1000) and
99.8145 MHz (2000); the smallest overlap 38.2 / 33.6 us. So run 11 is **not** judged by this
amendment: run 11 is run again and the new run is the one judged.

## D6. The control of the check (the selftest)

- A world whose every repetition runs at 99.81 MHz: B3 with 10 ns a tick fails it (each
  repetition's offset moves 57 us, past the synthetic brackets' 50 us slack); D2 passes it.
- A broken line: two repetitions, the second at a rate 4000 ppm off (both ways), its opening
  bracket on the first's line (so `k` is exactly 10): D2 fails repetition 1.
- One repetition: FAIL (no slope). Opening `r0` decreasing, and equal: FAIL.
- The line goes through the midpoints: touching intervals with unequal opening widths are
  accepted (a fit through `t_a` would refuse them).
- At 99.81 MHz a pair ending 1 us before the window's end is under load (window ends converted
  at 10 ns a tick would refuse it: about 0.95 ms off at the synthetic counter's values).
- `pm_judge.py --selftest` 139 worlds; `make -C tests/perf mutate-pm` 183 mutants, 177 killed,
  the 6 listed survivors as before (each with its reason in `pm_mutate.py`).
- The existing B3 worlds (offset intervals 10 ns apart / touching) stay as they are: their
  opening brackets lie on a line of exactly 10 ns a tick, so `k` = 10 exactly.
