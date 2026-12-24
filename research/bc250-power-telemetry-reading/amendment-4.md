# S6, amendment 4: run 0b's check 3 and the sensor's wander (2026-11-28)

Part of `research/bc250-power-telemetry-reading.md` (at its 500-line limit; amendments 1-3 in
this folder). Written after run 0b failed check 3 and before any further run: the stop rule of
section 3 ("no further send until the cause is understood and written here"). Rule changed: check
3 only (C4 below). Every other check, threshold and class stays.

## C1. Runs 0a and 0b (ArielOS, set 1000, 1000 mV, the GPU idle)

| Run | Send | Answer | TSC span | q_pre (dev) | q_post (dev) | x = q_post / q_pre - 1 | dev + dev | Check 3 |
|---|---|---|---|---|---|---|---|---|
| `20261128-214912-perf-smuread` (0a, 2026-11-28) | once-freq, 0x37 | `GetGfxFrequency 0x000003e8 ret 0` | 169.69 us | 10.159169 (1.78e-04) | 10.157852 (1.56e-04) | -1.30e-04 | 3.34e-04 | PASS |
| `20261128-215034-perf-smuread` (0b, 2026-11-28) | once-query, 0x0F | `QueryGfxclk 0x000003e8 ret 0` | 22.89 us | 10.159229 (1.01e-04) | 10.156506 (1.33e-04) | -2.68e-04 | 2.34e-04 | **FAIL** |

Checks 1, 2 and 4 passed in both: ret 0, the kernel log only set-1000's 9 `Unsupported clock
type` lines, `ariel status` answers. The runner's sensor files (`tests/<case>.sensors.*`) read
the edge temperature 53-55 C around both (1 C steps; 55 C in 0b's `once-query` and
`dbg-umount` files after the send, 54 C before it): a 1 C step, not resolved further.

## C2. What the data show (no new run)

The repetitions' medians in time (`c0`, 100 MHz; t from pre-clk's first repetition):

- 0a: pre-clk 10.157363, 10.159169, 10.159013, 10.159544, 10.160271 (t 0-0.169 s); post-clk
  10.157314, 10.156586, 10.157852, 10.158118, 10.159436 (t 2.322-2.492 s).
- 0b: pre-clk 10.160251, 10.159415, 10.159229, 10.158453, 10.158206 (falling, -2.0e-04 in
  0.170 s, **before** the send); post-clk 10.155151 .. 10.157067 (t 2.320-2.489 s).

S3's six no-send series (`captures/20261126-15*-perf-clksensor/tests/clk-*-long.csv`, 20
repetitions each, the same kernel and loops): taking every pair of disjoint 5-repetition blocks
(66 per series) and applying check 3 to it, **35 of 396 fail** (1000 0, 2000 0, 1250 0, 1750 28,
1500 7, 1000b 0). The largest |x| is 2.51e-04; the largest excess `|x| - (dev + dev)` 1.02e-04
(0b's: 0.34e-04). Between S3 (2026-11-26; `clk-1000-long` 10.153673, `clk-1000b-long`
10.153850) and today's pre-clk (10.1592) the level at request 1000 moved by about +5.4e-04,
with no send. (S3b's light `q_L` 10.153535, section 1, is another series.)

Conclusion: `dev(q_pre) + dev(q_post)` bounds the spread inside one 5-repetition case, not the
wander between two cases about 2.3 s apart. Check 3 fails without any send (S3, about 9 % of the
pairs), so 0b's FAIL does not show the send moved the clock; it does not rule out a move of that
size either. The wander's cause (temperature, the firmware's own regulation) is not identified.
The design's section 3 wrote S3's 1000 / 1000b agreement (2e-5) as the precedent; that was two
medians of 20 repetitions, not two of 5.

## C3. The control run (run 0x), before any further send

`python tools/ariel.py test perf-smuread set-1000 pre-clk ctl-wait post-clk`, where `ctl-wait`
is `true`: the same cases as run 0c with nothing between the sensors. The send cases run in
1.00-1.01 s of the runner's time (0a, 0b), the runner's own overhead per case; `ctl-wait` is
expected in the same time (checked: its row's time is printed). Known difference: a send case
also opens and closes the render node (`smuclk_test` sets up the device before the read);
`ctl-wait` opens nothing. If a later send fails C4, a control with the device open and no read
separates the two before any conclusion.

Ten runs, one at a time, each read before the next (`smuclk_judge.py --run0-ctl` on it); the
author's ok covers the ten. A control run is refused (the series stops, the cause is written
here before any send) if a case fails, the kernel log is not set-1000's 9 lines and none
elsewhere, or a send case is in it.

`smuclk_judge.py --run0-ctl RUN_1 .. RUN_10` (exactly ten distinct runs, the first ten run;
none added after a send is seen): per run x, `tol = dev + dev` and `e = |x| - tol`; **E =
max(0, max e)**. Exit 0 when every run is accepted and E < 1e-3; 1 otherwise. Printed, not
judged: each run's spacing, pre-clk's first repetition to post-clk's (`c0`; 2.322 s in 0a,
2.320 s in 0b), so a control spaced unlike the sends is visible.

## C4. Check 3, amended (runs 0b again, 0c, and every later run 0)

`abs(q_post / q_pre - 1) <= dev(q_pre) + dev(q_post) + E`, E from C3's ten controls of the same
session (`smuclk_judge.py --run0 RUN --ctl CTL_1 .. CTL_n`; without `--ctl` the judge applies
section 3's original bound, so 0a's and 0b's verdicts above are reproduced as they were).

- E >= 1e-3 (1 MHz at the 1000 MHz request; the requests are whole MHz,
  `pp_od_clk_voltage`): the sensor cannot see a one-step move of the request, check 3 is NOT
  JUDGEABLE, the run fails the stop rule and the author decides.
- The bound's false-alarm rate: E is the largest of ten excesses, so a no-send pair exceeds it
  about once in eleven. A FAIL under C4 is the stop rule's, as before.
- Control of the check (the selftest): with E from synthetic controls, a move of E + tol + 1e-6
  fails and E + tol - 1e-6 passes (and the same move fails section 3's bound alone); a 1e-3 move
  fails; a control set with a refused run, other than ten runs or a repeated run is refused.

## C5. What is run, in order

1. Run 0x, ten times (C3), with the author's ok.
2. Run 0b again (fresh send), judged by C4 with the ten controls. The first 0b's data stay in C1
   as they were: its check 3 is not re-judged.
3. Run 0c (C4), then run 1 as section 3 says.

## C6. The results (2026-11-29, ArielOS, the 2026-11-28 commit deployed)

Run 0x, ten controls `20261129-011139` .. `20261129-011332-perf-smuread`, all accepted: x from
-2.95e-04 to +1.49e-04 with no send, spacing 2.327-2.334 s (the sends' 2.320-2.322 s), one of
ten beyond dev + dev (+6.72e-06). **E = 6.72e-06.** The wander as large as 0b's -2.68e-04 is
seen with no send (-2.95e-04, -2.76e-04, -2.77e-04).

| Run | Send | Answer | TSC span | x | dev + dev + E | Check 3 (C4) |
|---|---|---|---|---|---|---|
| `20261129-011355-perf-smuread` (0b again) | once-query, 0x0F | `QueryGfxclk 0x000003e8 ret 0` | 23.76 us | -1.22e-04 | 3.18e-04 | PASS |
| `20261129-011419-perf-smuread` (0c) | pm-once | 260 bytes accepted, pmfw_version 0x00580600 | - | +1.67e-04 | 2.11e-04 | PASS |

Checks 1, 2 and 4 passed in both. Run 0 is complete: 0a, 0b, 0c pass; run 1 may start.
