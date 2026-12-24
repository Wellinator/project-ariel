# S3b: the clock sensor under the calibration's load (design, offline, 2026-11-26)

The follow-up of S3 (`research/bc250-ps5-power-model.md` section 10, "The results"). Written
before any S3b run: the rules below are the pre-registered verdict.

## The problem

S3 found two clock-following measures that disagree by up to 0.45 % at 2000 MHz: the sensor's
`s_memtime` / `s_memrealtime` ratio `q`, read by light waves (`tests/perf/clk.s`, 96 one-wave
workgroups, a SALU loop), and the calibration clock `f_cal`, from the time slope of the ALU kernel
(`alu_aco`, 4096 workgroups, the whole GPU busy). S3's (b) deviation `(q_P / q_1000) / (f_cal(P) /
1000) - 1` was +0.146 %, +0.284 %, +0.365 %, +0.447 % at 1250, 1500, 1750, 2000. Two explanations
fit those runs:

- **H1, the clock drops under the full load**: the SMU runs the GPU slower when every CU is busy
  (at the fixed 1000 mV: a current or power limit); the sensor would read that lower clock if it
  ran inside the full load.
- **H2, the ALU loop is not purely clock-bound**: the clock under the full load is the light one;
  part of the ALU kernel's iteration time does not scale with the clock.

S3b reads the sensor inside the full load itself, so that both measures come from one dispatch.

## The choice: the two reads inside `alu.comp` (ACO), not a second queue

| Option | For | Against |
|---|---|---|
| **A. `alu.comp` built with the two reads around its loop** (`-DARIEL_CLOCK`) | One dispatch: the sensor and `f_cal` see the same load and the same clock, by construction. No GPU state Ariel has not run: the same kernel, plus two SMEM reads that ran in S3. | The variant is a new blob: its loop must be shown to be the calibration's loop (below). |
| B. `clk.s` waves on a second queue, beside `alu_aco` | The calibration kernel unchanged. | Two queues at once is GPU state never run on gfx1013 (author present); the light waves' share of the CUs and their timing against the ALU waves are not controlled. |

**Decision: A.** Its sources:

- GLSL `clock2x32ARB()` (`GL_ARB_shader_clock`) is SPIR-V `OpReadClockKHR` at subgroup scope, and
  `clockRealtime2x32EXT()` (`GL_EXT_shader_realtime_clock`) is the same at device scope; Mesa
  translates both to NIR `shader_clock`, and ACO selects `s_memtime` for the subgroup scope below
  GFX10_3 and `s_memrealtime` for the device scope below GFX11
  (`compiler/instruction_selection/aco_select_nir_intrinsics.cpp:4765-4789`, Mesa 26.2.6;
  research section 8).
- Probe (2026-11-26, `ariel-mesa:26.2.6-f44`, `tools/shaderc` on gfx1013), checked again on the
  versioned `tests/perf/aco/alu_aco_clock.bin`: `s_memtime s[10:11]`, `s_memrealtime s[12:13]`
  before the loop and `s_memtime s[4:5]`, `s_memrealtime s[14:15]` right after its
  `s_cbranch_scc0`, in that order both times (so each counter's read latency cancels in its own
  delta, as in `clk.s`); the first `s_waitcnt lgkmcnt(0)` comes after the second pair. The record
  is written after the `dst` store, as four `uvec4` stores: written straight after the loop as 16
  dword stores, ACO took 24 VGPRs (an occupancy different from `alu_aco`'s). The loop body (44 dwords, `v_mul_lo_u32` to `s_cbranch_scc0`) is
  **byte-identical** to `alu_aco`'s; both use 20 VGPRs (the same occupancy) and the same
  `FLOAT_MODE` / `wgp_mode`. The loop starts at byte 12 mod 64 in the variant against 0 in
  `alu_aco` (ACO's `s_nop` padding differs): the instruction-cache line split differs, so the
  variant's time is not assumed to be `alu_aco`'s; `f_cal` is measured with the variant itself.

The argument block grows from 20 to 32 bytes: `{ u64 dst; u32 iters; u32 seed; float a;
u32 pad; u64 rec; }`. One wave per workgroup (`local_size_x = 64`, wave64); the wave's first
active lane (`subgroupElect()`) writes one 64-byte record per workgroup:
`{ 0xC1C70A1C, wg, iters, 0, m0 lo, m0 hi, r0 lo, r0 hi, m1 lo, m1 hi, r1 lo, r1 hi, 0, 0, 0, 0 }`.

## The runs (gw, one point per run, as S3)

Order 1000, 2000, 1250, 1750, 1500, 1000b. Each run: `set-P` (`gpu-clock-set`, `ARIEL_GPU_CEIL=2000`,
1000 mV), then the variant at `--iters 4096` and `8192` (4096 workgroups, 20 repetitions, the frame
CSV and the records' CSV), then `clk.s` light (`clk-P-long`, 96 workgroups, 2000000 loops,
20 repetitions). The kernel log of every case is read before the next run.

## What is judged (`tests/perf/clkload_judge.py`, on the PC)

Per point P, from the same run:

- `s_P`, `f_cal(P) = 1000 MHz * s_1000 / s_P`: the variant's time slope `(T8192 - T4096) / 4096`,
  as section 10 (the medians over repetitions of the frame CSV's GPU time).
- `q_H(P)`: median over repetitions of the median over workgroups of `dm / dr` in the 8192
  dispatch (the sensor under the full load).
- `q_L(P)`: as section 10's `q` (the light sensor, `clk-P-long`).
- `dev(x)`: section 10's (largest relative deviation of a repetition from its median); `dev(s)`
  section 10's worst-case bound of a difference.

| # | Check | Passes when |
|---|---|---|
| H1 | the load lowers the clock and the sensor sees it | `R_H(P) = (q_H(P) / q_H(1000)) / (f_cal(P) / 1000)` within `tol_H(P) = dev(q_H(P)) + dev(q_H(1000)) + dev(s_P) + dev(s_1000)` of 1 |
| H2 | the load does not change the clock the sensor sees | `R_L(P) = (q_H(P) / q_H(1000)) / (q_L(P) / q_L(1000))` within `tol_L(P) = dev(q_H(P)) + dev(q_H(1000)) + dev(q_L(P)) + dev(q_L(1000))` of 1 |
| gap | the point can tell H1 from H2 | `gap(P) = abs((f_cal(P) / 1000) / (q_L(P) / q_L(1000)) - 1)` (S3's (b) deviation, measured again) is above `tol_H(P) + tol_L(P)`: a **discriminating** point. With the signed `g(P) = (f_cal(P) / 1000) / (q_L(P) / q_L(1000)) - 1` (`gap = abs(g)`; S3's (b) deviations give `g` < 0), `R_L / R_H = 1 + g`, so at such a point H1 and H2 cannot both pass |

Verdict, over the discriminating points (1000 and 1000b are never discriminating; 1000b is
judged against 1000 like the others):

- none: **INCONCLUSIVE** (S3's disagreement is not seen again above the noise);
- H1 passes and H2 fails at every one: **H1**;
- H2 passes and H1 fails at every one: **H2**;
- anything else: **MIXED**, with `x(P) = (R_L(P) - 1) / ((f_cal(P) / 1000) / (q_L(P) / q_L(1000)) - 1)`
  reported: the share of the gap the sensor sees as a clock drop (0 = H2, 1 = H1).

The resolution of each verdict, from the rules themselves: with the signed `g`, `x = (R_L - 1) / g`, so
`R_L - 1 = x g` and, to first order, `R_H - 1 = (x - 1) g`; at a point H1 therefore passes for
`abs(x - 1) <= tol_H / gap` (from below: `x >= 1 - tol_H / gap`) and H2 for `abs(x) <= tol_L / gap`. `tol_H` (the calibration's time noise) is about 100 times `tol_L` (the
sensor's), so **H1 means "most of the gap is a clock drop", not "all of it"**: at S3's numbers
(2000 MHz, `tol_H` 0.0015 against a gap of 0.0045) H1 accepts `x` from about 0.65, while H2
accepts `x` only below about 0.005. The judge prints `x` and both bounds for every discriminating
point with every verdict, H1 and H2 included.

A limit of `q_H`: it is one window's ratio (8192 dispatch), so the reads' offsets at the window's
start and end are not cancelled by a slope as `f_cal`'s are. With `tol_L` near 1e-5, a bias that
moves with the clock would read as a small `x`, MIXED rather than H2. S3 measured that bias for
the light sensor at about 3.1e-4 between two windows (section 10); for `q_H` it is reported (the
4096 window against the 8192 one), not judged. A MIXED with every `x` of that order is read
against that reported bias, not as a clock drop.

The tolerances are sums of the data's own worst deviations, no factor chosen by hand. From S3's
numbers (`tol_P` 0.0015-0.0017, almost all of it `dev(s)`; `q`'s own deviations near 1e-5), 1500,
1750 and 2000 are expected to discriminate and 1250 is not; that is an expectation, not a rule. The
judge's selftest reproduces that at S3's noise (synthetic `tol_H` 0.0014-0.0018); at about three
times S3's calibration noise (`tol_H` near 0.005) no point discriminates and the verdict is
INCONCLUSIVE: the step's resolution is the calibration's repeatability.

The limit of H2: it says only that the sensor reads the same clock under the full load as under
the light one. A change of the effective clock that `s_memtime` does not count (clock stretching,
an issue throttle that leaves the counter's clock alone) would also read as H2; S3b cannot tell it
from a non-clock part of the ALU loop.

Controls, from the same data; each MUST fail, or the verdict is FAIL:

1. **H2 sees a clock change**: H2 judged with `q_L` taken from the nearest other point (the
   order of section 10) must fail at every point.
2. **H1 sees a clock change**: H1 judged against the nearest other point's `f_cal` must fail at
   every point.
3. **A constant-rate counter is not taken for the clock**: H1 judged with `q_H` replaced by the
   heavy records' `dr / dc` (the real-time counter against the CP's, a constant rate) must fail
   at every point but 1000 and 1000b.

Data checks (a fail is FAIL, before any verdict): every record present, magic and workgroup
right, `m1 > m0`, `r1 > r0`, `c1 > c0`; every repetition with all its workgroups; the ALU results
bit-exact and the guard intact (`alu_test`'s own checks, exit 3 / 5 on the board).

Reported, not judged: `D(P) = q_H(P) / q_L(P) - 1` (the absolute difference under load at each
point, the 1000 point included); `f_rt q_H` against `f_rt q_L` in MHz (`f_rt` = 100 MHz, S3 (a));
`q_H` at 4096 against 8192 (the window's bias); `q_H` of the first and the last half of the
workgroups by `r0` (whether the tail, when the GPU empties, reads differently); the ticks per ALU
iteration `(dm_8192 - dm_4096) / 4096` (medians over workgroups and repetitions); the variant's
`s_1000` against S3's `alu_aco` (the alignment's cost).

## Tests offline (`make -C tests/perf check`)

- The loop identity: the variant's loop body equal byte for byte to `alu_aco`'s, and the four
  clock reads outside it (one pair before the loop's first instruction, one after its back
  branch); control: a copy with one byte of the body changed must be refused.
- `alu_test --check-only` on the variant (its 32-byte interface) and `--expect-refusal` of
  `alu_aco.asb` in clock mode, and of the variant without it.
- `clkload_judge.py --selftest`: synthetic runs of H1, H2, MIXED and INCONCLUSIVE, each giving
  its verdict, also at S3's calibration noise (MIXED at x 0.3; H1 at one point and H2 at the
  others); every control passing gives FAIL, and so does each control passing at a single point,
  for every point it judges (the point's clock write not applied: left at 1000 MHz for control 3,
  at its nearest point's clock for controls 1 and 2, in an H2 and an H1 world); controls 1 and 2
  at the anchor 1000 are not covered on their own: they compare the same 1000 / 1250 pair as the
  1250 point's controls, which are; each data check has its corruption case (a missing repetition makes the judge stop on
  an exception, not pass). The selftest
  recomputes every formula (R, tolerances, gap, the pass flags, the verdict, control 3) from the
  raw CSVs on its own and compares; near-bound cases put the discrimination threshold (gap at
  0.97 and 1.03 of it) and H2's pass rule (R_L - 1 at 0.83 and 1.26 of tol_L) and H1's (R_H - 1 at
  +-0.9 and +-1.1 of tol_H) inside the test, so a threshold changed by 3 %, a tol_L changed by
  about 25 % or a tol_H by 10 % (or a one-sided H1 rule) is seen. Mutated copies of the
  judge (each rule, term, control and data check changed in turn) fail the selftest; the survivors
  found, the H1 verdict without "and not H2" and the H2 verdict without "and not H1", are
  equivalent at a discriminating point (they differ only within a factor 1 / (1 - tol_H) of the
  threshold, inside its 3 %). Also not seen, each unable to change a verdict on board data:
  control 1 judged with tol_H (its ratios are either about 0, a stuck point, or 0.12 and up, a
  real neighbour, so either tolerance gives the same answer); `>=` for `>` in the threshold
  (exact ties only); the 1000 / 1000b exclusion from discriminating (1000's gap is 0 by
  construction; S3's 1000b deviation 0.00043 against a tolerance of 0.00165); the light files'
  counter_khz (one board, one counter); the slope divided by 8192 instead of 4096 (every ratio
  unchanged); the `dc_8192 == dc_4096` guard (without it the judge stops on a division by zero).

## The results (gw, 2026-11-26): VERDICT H1

Six runs, one point each, in the order above (`20261126-190307` with the three interface /
control checks, `-190340`, `-190405`, `-190429`, `-190453`, `-190517`; deployed commit of 2026-11-26;
the CSVs and the judge's output in `private/power/s3b-20261126/`, `judge.txt`, and
`judge-with-s3.txt` with S3's `calib-1000-*.csv` added for the alignment line). Every case exit 0;
every record correct (4096 per repetition, 20 repetitions), timestamps in order, guard intact;
the ALU results bit-exact in every repetition; `load-no-dispatch` saw 2 of 2 repetitions wrong and
8192 of 8192 records missing; `load-refuse-plain` refused `alu_aco.asb` in clock mode.
`OD_VDDC` read back 993 mV at every point. Edge temperature: at most 66 C in `alu_test`'s own
telemetry (`load-2000-8192.log`, `[summary] ... edge max 66.0 C`); at most 60 C in the runner's
`.sensors.pre` / `.post` snapshots. Kernel log: nothing in any GPU case; each `set-P` left its
9 known `Unsupported clock type` lines (section 10's cause). No ring timeout, no reset. The last
run left the board's request at 1000 MHz (`clk_pairs/1000.pair`, the boot's state).

| Point | f_cal | q_H | q_L | R_H - 1 | tol_H | R_L - 1 | tol_L | gap | H1 | H2 | discriminating |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1000 | 1000.00 | 10.138759 | 10.153535 | +0.00000 | 0.00250 | +0.00000 | 0.00095 | 0.00000 | pass | pass | no |
| 2000 | 1982.49 | 20.098205 | 20.216510 | -0.00009 | 0.00209 | -0.00440 | 0.00067 | 0.00431 | pass | fail | yes |
| 1250 | 1247.36 | 12.648897 | 12.682841 | +0.00017 | 0.00240 | -0.00122 | 0.00086 | 0.00139 | pass | fail | no |
| 1750 | 1738.42 | 17.625282 | 17.714793 | -0.00001 | 0.00227 | -0.00360 | 0.00078 | 0.00359 | pass | fail | yes |
| 1500 | 1494.00 | 15.150739 | 15.212643 | +0.00022 | 0.00267 | -0.00262 | 0.00095 | 0.00284 | pass | fail | no |
| 1000b | 1000.10 | 10.140097 | 10.154675 | +0.00003 | 0.00266 | +0.00002 | 0.00096 | 0.00001 | pass | pass | no |

Discriminating: 2000 and 1750; H1 passes and H2 fails at both: **H1**. `x` = 1.021 at 2000 (H1
accepts `x` >= 0.52, H2 `x` <= 0.155) and 1.002 at 1750 (H1 >= 0.37, H2 <= 0.216). 1500 is not
discriminating this time (gap 0.00284 against `tol_H + tol_L` 0.00362; the design expected it
to be), and 1250 is not, as expected: both pass H1 and fail H2 too, which the verdict does not
count. Controls 1, 2 and 3 failed as required at every point they judge (their ratios 0.12 and
up). The resolution: H1 says **most** of the gap is a clock drop (`x` >= 0.52 at 2000); the point
estimates are 1.02 and 1.00.

**What it means.** At a fixed request and 1000 mV, the clock in effect under the full ALU load
is lower than under the light SALU loop, and `s_memtime` read inside the full load counts that
lower clock: the calibration kernel's iteration is clock-bound within its noise, and S3's
disagreement was the clock, not the ALU loop. The drop grows with the clock. Its cause (a power
or current limit in the SMU, clock stretching, another mechanism) is not identified by S3b; the
sensor is what S3b judges.

For the track's goal (the PS5's model: the clock decided by an activity model, the same on
every console): good for the reading, C1 measures the clock in effect under the work itself,
with no firmware or kernel patch, and the calibration kernel is a valid reference; a confounder
for the policy, the board already moves the clock with the load at a fixed request and voltage,
by a mechanism Ariel does not control. S3b saw one workload (FMA) at about 60 C: whether that
drop depends on the activity only (deterministic, compatible with the PS5's model) or also on
the temperature (a deviation) is not known; S7 gets a temperature axis for it (`TODO/power.md`).
The request is not the clock (+1.5 % at 1000 MHz under the light load, inferred): a policy reads
the clock, it does not assume it.

Reported, not judged (`clkload_judge.py`'s reported lines):

- `D = q_H / q_L - 1`: -0.146 % (1000), -0.268 % (1250), -0.407 % (1500), -0.505 % (1750),
  -0.585 % (2000); 1000b -0.144 %. The full load lowers the clock at every point, 1000 included
  (R and x are relative to 1000, so this part is not in the gap).
- Through section 10's 21-tick inference (`f_rt q`, `f_rt` 100.000 MHz at every point): under the
  full load 1013.9 / 1264.9 / 1515.1 / 1762.5 / 2009.8 MHz for requests 1000 / 1250 / 1500 /
  1750 / 2000, against the light 1015.4 / 1268.3 / 1521.3 / 1771.5 / 2021.7 (inferred, not judged).
- The window's bias, `q_H` at 4096 against 8192: within 1.8e-4 (-1.81e-4 at 1000), small against
  `D` (1.4e-3 to 5.9e-3). First and last half of the workgroups by `r0`: within 4.2e-5 of `q_H`
  (the tail, as the GPU empties, reads the same clock).
- `s_memtime` ticks per ALU iteration: 387.35 / 387.81 / 388.25 / 388.46 / 387.69 at 1000 /
  1250 / 1500 / 1750 / 2000, 387.32 at 1000b (not monotonic in the clock; within 0.3 %).
- The variant's `s_1000` 4459.54 ns per iteration against S3's `alu_aco` 4434.77: +0.56 %
  (the loop's alignment, or run to run; S3b's `f_cal` uses the variant only).
- Repeatability against S3 (section 10's table): `f_cal` within 1.3e-4 at 1250-2000 (1982.49
  against 1982.52 at 2000) and 5.1e-4 at 1000b (1000.10 against 999.59); `q_L` within 2.0e-4 at
  every point.
- Board power (`power` in the runner's `.sensors.pre` / `.post` snapshots, one read each, not
  timed against the load): 53-91 W, the highest after `set-1750`; not judged.

Next: S4 (the clock change's latency, read with the sensor), and C2 (`GUI_ACTIVE`) on its own run.
