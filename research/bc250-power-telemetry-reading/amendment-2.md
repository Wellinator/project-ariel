# S6, amendment 2: run 11's load pairs (2026-11-28, before any S6 run)

Part of `research/bc250-power-telemetry-reading.md` (the design, at its 500-line limit). Written
before any S6 run: no data has been seen. The design names `pm_sample --load P` ("the same ALU
dispatch, repeated, pairs during it", section 9) and run 11's cases `pm-pairs-load-1000`,
`set-2000`, `pm-pairs-load-2000`, `set-1000` (section 10), and R-a / R-b judge
`Current.Power[1]` "under the full load" (section 8). It does not say how many dispatches, how
many pairs, what "during" and "full" are, or what P does. This amendment fixes those before the
part is built. No rule, threshold or class of sections 4-8 changes; B2 and B4 add data checks.

## B1. What a load case runs (`pm_sample --load P --reps N --gap-ms G`)

- The dispatch: S3b's `alu_aco_clock.asb` (`research/bc250-power-clock-under-load.md`, "The
  kernel"; the 32-byte block `{ u64 dst; u32 iters; u32 seed; float a; u32 pad; u64 rec; }` in
  s0..s7), 4096 workgroups, `--iters 65536` (section 4's "full" row: about 292 ms at 1000 MHz,
  146 ms at 2000). One dispatch per repetition, one at a time (the next is submitted after the
  previous one's fence).
- During each dispatch, from its submit until its fence is seen signalled
  (`ariel_ring_frame_done()`, `sdk/include/ariel/ring.h`, non-blocking): the pair sequence of
  `--pairs` (pm_metrics, power1_input, in0_input, in1_input; gpu_metrics, power1_input),
  unchanged, then a sleep of G ms, repeated. The fence is checked after every sequence and every
  1 ms of the sleep, so the pairs stop within one sequence and 1 ms of the dispatch's end.
- Run 11's values: `--reps 20 --gap-ms 10` (about 6 s of load at 1000 MHz, 3 s at 2000; each
  dispatch about 0.3 s, far below the 10 s job timeout and the 5 s fence, section 11). G = 10 ms,
  not the idle pairs' 50 ms, so a 120 ms window (B2, at 2000) still holds several pairs.
- P (1000..2000, a multiple of 250, S3's points): the point the case is at, recorded, never
  written. The clock is set by the plan's `set-*` cases (run 11's row), as the design lists them;
  a `pm-*` case writes nothing (its kernel log must stay empty, section 7: a
  `pp_od_clk_voltage` read prints 3 lines). B4 checks that the case really ran at P.
- Each dispatch's records are checked as `alu_test --clock` checks them (every record written,
  magic 0xC1C70A1C, its workgroup, iters echoed, pads zero, m1 > m0, r1 > r0, the guard after
  them intact); a failure ends the case (exit 3, guard exit 5, fence timeout exit 2). The ALU
  results are not compared with the CPU reference (the records prove each workgroup ran its
  loop to the end; the arithmetic is S3b's, already checked there).

## B2. "Under the full load": the window of one dispatch

On the dispatch's own records (S3b's `r0` / `r1`, `s_memrealtime` before and after each
workgroup's loop): the window is **[min over workgroups of r1, max over workgroups of r0]**.
Derivation: before the first workgroup ends (min r1) no slot has been freed, so every workgroup
launched so far still runs; from then until the last workgroup starts (max r0) a workgroup is
still waiting, so every freed slot is filled again. Inside the window the GPU is as full as the
kernel makes it; outside it (the launch at the start, the tail after the last start) it may not
be. No threshold is involved. The window is empty if max r0 <= min r1: then the dispatch has no
pair under load (B4).

## B3. Placing the pairs on the records' line: brackets

`s_memrealtime` is a 100.000 MHz counter (BOARD-FACTS `machine-and-clock.md`, S3: slope
0.999998 against the CP's timestamp), so one tick is 10 ns. A bracket is S4's idea
(`research/bc250-power-clock-switch.md`) with `CLOCK_MONOTONIC` for the CPU side: t_a, a
one-workgroup dispatch of the same kernel (`--iters 1`, its own records region), its fence, t_b;
its record's r0 was read between t_a and t_b. So the offset `o = t - 10 r` (ns) of that moment
lies in `[t_a - 10 r0, t_b - 10 r0]`. Each repetition: a bracket, the load dispatch with its
pairs, a bracket. The repetition's offset interval is the hull of its two brackets' intervals.

- Data check: the two intervals overlap (else the two clocks disagree by more than the
  brackets' width over one repetition: FAIL, the time line is not trusted).
- A pair (the six reads of one sequence) is **under load** when its first read's t0 >=
  `10 min r1 + o_hi` and its last read's t1 <= `10 max r0 + o_lo` (inside the window for every
  offset in the hull). Other pairs are kept in the file and reported (count), never used by R-a /
  R-b.
- The rate between the clocks is not fitted: over one repetition (about 0.3 s) a 2 ppm rate
  error moves the offset by 0.6 us, inside the brackets' width (each bracket a dispatch and a
  fence wait, tens of microseconds); the overlap check catches a larger one.

## B4. The judge's use of a load case (`pm_judge.py`)

- Data checks (FAIL, before any class): B1's record checks recomputed; every bracket's
  t_a < t_b; B3's overlap in every repetition; **every repetition holds at least one pair under
  load** (a window with no pair means the gap or the sequence is longer than the window: the run
  measured nothing it can judge); **the clock point**: the case's clock, `100 MHz x` the median
  over every workgroup of every load dispatch of `(m1 - m0) / (r1 - r0)` (S3b's `f_rt q`), is
  nearest to P among 1000, 1250, 1500, 1750, 2000 (half the spacing, 125 MHz, against S3b's
  inference offsets of at most 22.0 MHz: 1015.4 / 2022.0 light at 1000 / 2000, BOARD-FACTS,
  lower under the load, S3b), else the `set-*`
  case did not take.
- R-a and R-b (section 8) use only the pairs under load of `pm-pairs-load-*`; R-c, the
  identities I1 / I2 and the wrap W use every pair of every case (they do not depend on the load).
- Reported, not judged: per case the pairs under load and outside, the windows' lengths, the
  clock point's value, the brackets' widths.

## B5. The file (PMS1, version 1, new mode 5)

Mode 5 = pairs under load. In each repetition, in this order: a bracket record, the pair
records (kinds 0, 2, 3, 4, 1, 2 as `--pairs`, seq counting across repetitions, arg = the
repetition), the dispatch record, a bracket record. New kinds: **7** the load dispatch (t0 = the
stamp after its submit returned, t1 = the stamp when its fence was seen; arg = the repetition;
seq = P; content: `u64 c0, u64 c1` (the RELEASE_MEM timestamps around the dispatch, as
`alu_test`), then 4096 records of 64 bytes, S3b's layout); **8** a bracket (t0 = t_a, t1 = t_b;
arg = the repetition; seq 0 before, 1 after; content: its one 64-byte record). The other modes'
readers refuse mode 5 (`check_shape`).

## Not decided here

- Nothing about runs 2-9; K1's `s` and the timeouts stay open as amendment 1 lists.

## Readings the build fixed (2026-11-28, still before any run)

- G = 10 ms against the window: at 2000 MHz a dispatch lasts about 146 ms and a workgroup about
  12.5 ms (half of section 4's 25 ms), so the window is about 146 - 2 x 12.5 = 121 ms.
- "Nearest to P" is strict: a clock exactly half-way between two points (for P 1000, 1125.0 MHz)
  is a FAIL.
- The judge does not recheck `c0 < c1` (B1's list for the judge does not hold it); `pm_sample`
  checks it (exit 3).
