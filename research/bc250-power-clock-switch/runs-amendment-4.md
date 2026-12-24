# S4: the runs with amendment 4 (2026-11-27), the answer

Continues [runs and amendments](runs-and-amendments.md) (its last section, "Amendment 4", is the
rule these runs are judged by; the design is [design.md](design.md), "What is judged").

## A fix to the sampler before the runs: every repetition polls at least once (2026-11-27)

The first try of run 1 (`20261127-173732`, deployed the 2026-11-27 commit) stopped at
`sw-no-dispatch` (exit 3): repetition 1 made no poll, so the control's poll check saw nothing
(`[info] control (no dispatch): 1 repetitions made no poll`). The other four made one poll each,
none saw a sample, and 0 of 1310810 records were seen written. Both kernel logs were empty, as
expected. The cause is in `clksw_test.c`: the poll loop checked the fence before the first poll,
and the no-dispatch IB (a partial flush only) can signal before the first iteration. The design
already states that every repetition makes at least one poll (design, "The parts",
`--no-dispatch`). The fix: the fence is not checked until the first poll is made. In a dispatch
repetition the first iteration is right after the submit, long before `t_sub + F` (F = 100 ms),
so it never writes; nothing else in the loop changed. The judge and its selftest are unchanged,
so no new mutant round is needed. `make -C tests/perf check` and `make -C system check` pass.
That try's data are not used.

## Runs 1-4 with amendment 4 (captures `20261127-174209`, `-174358`, `-174436`, `-174512`)

Deployed the 2026-11-27 commit in all four. One run at a time, run by the session with
the author's go-ahead (board available, not at the board). The controls were inside each run,
as "The runs" plans: run 1 = `sw-check-only sw-no-dispatch ctl-1000 ctl-1250 ctl-2000
stall-1000 stall-1000-e800 stall-1000-e1200 stall-2000 stall-2000-e800 stall-2000-e1200
set-1000`; run 2 = `same-1000 same-2000 set-1000`; run 3 = `sw-1000-2000 sw-2000-1000
set-1000`; run 4 = `sw-1000-1250 sw-1250-1000 set-1000`. Every case exited 0. Each kernel log
held only `Unsupported clock type` lines, in the expected count: 0 for `sw-check-only` and
`sw-no-dispatch`, 15 per ctl / stall case, 30 per same / sw case, 9 per `set-1000`. The
no-dispatch control: 0 of 1310810 records seen written, no poll saw a sample, every repetition
polled. The board was left at 1000 MHz (`set-1000`). Files: `private/power/s4-20261127c/run1`
.. `run4` (75 `.bin`: 45, 10, 10, 10); the judge's output `judge.txt` there
(`python3 -I tests/perf/clksw_judge.py --runs 1,2,3,4 ...`, exit 0).

**VERDICT: NONE (no stall).** Every data check held, and the controls C1-C5 each failed as
required:

| P (MHz) | `tol_q` | `tol_dm` | noise bound `q`: train / held-out max | `dm`: train / held-out max | head premise (interval 3 / later, cycles) |
|---|---|---|---|---|---|
| 1000 | 0.014493 | 0.000117 (1 cycle) | 0.014493 / 0.009615 | 0.000117 / 0 | 0 / 0 |
| 1250 | 0.012048 | 0.000117 | 0.012048 / 0.005988 | 0.000117 / 0 | 0 / 0 |
| 2000 | 0.019417 | 0.000117 | 0.019417 / 0.009615 | 0.000117 / 0 | 0 / 0 |

`q_P` 10.13810 / 12.67262 / 20.27619 ticks per r tick, `R` 8516.0 cycles, `s` = 4 ticks. C3 at
both clocks: `X` 8395 / 16795 / 25195 cycles for `E` 400 / 800 / 1200, steps 8400 and 8400,
second difference 0, slope 21.0000 cycles per iteration, offset -5 (as S3 and the earlier runs).
The smallest pause each case could have seen (`min(tol_q, tol_dm)` x the median interval):
0.0005 us (2000 MHz cases) to 0.0010 us (1000 MHz).

### The answer

**Stall: NONE.** No interval of any switch or B = A repetition (`same-1000`, `same-2000`,
`sw-*`; 2 waves x 5 repetitions each) is a stall (q) or a stall (dm). Work in flight does not
pause while the clock changes, down to the smallest pause above. The message alone (B = A)
neither stalls the work nor moves the clock (no `leave` in any `same-*` wave).

**Latency**, over the 10 waves of each transition. "After t0" is from the start of
`write("c")`, "after t1" from its return. The syscall itself lasts 351.8-1321.3 us in the switch
repetitions (up to 1357.3 us with the B = A ones; the judge's `write`), so the t0 bounds
are wide (they include the syscall time). The change starts before the write returns in every
repetition of every transition:

| transition | `leave` after `t1`, us (min .. max, median middle) | `arrive` after `t1`, us | transition length, us | shape |
|---|---|---|---|---|
| 1000 -> 2000 | -69.23 .. -33.97, -52.05 | 22503.17 .. 22912.30, 22890.94 | 22556.12 .. 22958.84, 22942.06 | a ramp (39613 intervals between the levels, all 10 waves) |
| 2000 -> 1000 | -74.64 .. -37.33, -55.87 | -74.64 .. -37.33, -55.87 | -7.52 .. 7.52, 0.00 | one step (one interval between the levels per wave) |
| 1000 -> 1250 | -72.64 .. -35.48, -53.86 | 4910.86 .. 4944.12, 4927.81 | 4972.68 .. 4992.72, 4981.30 | a ramp (6690 intervals, all 10 waves) |
| 1250 -> 1000 | -73.09 .. -38.01, -53.78 | -73.53 .. -38.77, -55.79 | -15.00 .. 7.88, 0.00 | one step (8 intervals in 8 of 10 waves) |

Against `t0`: `leave` 288-1285 us for every transition; `arrive` 23.24-24.23 ms (1000 -> 2000),
5.30-6.26 ms (1000 -> 1250), and the same as `leave` for the downward steps. Every repetition
arrived (no NOT ARRIVED). The two waves of a repetition leave within -8.3 .. +8.3 us of each
other, except `sw-1000-2000-r0` (-16.28 .. 0 us); this is reported, not judged.

In words: the SMU starts the new clock about 34-75 us before the `c` write returns. Going down
is one step at once. Going up ramps: about 4.9 ms after the return for 1000 -> 1250 and about
22.5-22.9 ms for 1000 -> 2000, while the GPU keeps running. Reported, not judged: the two ramps'
mean rates differ (250 MHz in 4.98 ms, about 50 MHz/ms, to 1250; 1000 MHz in 22.94 ms, about 44 MHz/ms, to
2000; from the median transition lengths); whether it is a fixed
slew or depends on the gap was not judged.

**Not judged:** voltage other than 1000 mV; clocks other than 1000, 1250, 2000 MHz (the
envelope is 1000-2000 MHz); the temperature (it is in the runner's snapshots, not in these
files); load other than the two sampler waves (a full-load change is S7's); the cause of the
ramp (SMU firmware, not observable here); the syscall's own length (reported only).

**Compared with the earlier runs (reported, not judged):** 1000 -> 2000's `arrive` after `t1`
was 21.86-22.93 ms with amendment 3 (judged FAIL, so not an answer). Re-judged with amendment 4,
the two earlier data sets give 21.85-21.94 ms (`s4-20261127b`) and 21.89-21.94 ms
(`s4-20261127`). Here it is 22.50-22.91 ms. The ~0.6-1.0 ms difference between sessions is not
explained; the down steps and the 1250 ramp agree with every earlier run.
