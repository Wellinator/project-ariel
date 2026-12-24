# S7+S8: the characterization matrix and the model of the load's clock drop (design, 2026-11-29)

Status: **approved 2026-11-29, every recommended option** (section 13: matrix A; counting A,
or A + in-IB B by run 0b's branch; runs 0a / 0b with the author present; held-out title D's menu
and the launcher; temperature states A; the offset control; budget B-A, 92 W on `Power[1]`
provisional; under ACTIVITY + TEMPERATURE S9 reads the clock). **Results** (runs 0a-4, 6; run 5 postponed): `bc250-power-characterization/results.md`, 2026-12-01. Steps S7 and S8 of
`research/bc250-ps5-power-model.md` (section 6), merged into one smaller matrix by the author's
decision of 2026-11-29 ("accelerated but safe", `docs/DECISIONS.md`). Written before any S7 run
and before any of its parts was built, with no data of this step seen (amendments 2-4 came later). The rules of sections
7-9 are the pre-registered verdict; a later change is an amendment written before the runs it
judges, in `research/bc250-power-characterization/`.

**Amendment 1** (2026-11-30, the parts built, before any run;
`bc250-power-characterization/amendment-1.md`) rules the build's 40 readings, replaces 7.5's noise
bound (B1), runs 0a-5 in ArielOS's safe mode with run 6 gfx-ok beside the launcher (B2), adds refs
to runs 5 and 6 (A17), states the 1500 points' limit for D-pow / D-act (A20), and lists the lines
of this text it makes stale (its section 6).
**Amendment 2** (after run 0a; `amendment-2.md`): the stack-depth line a note. **Amendment 3** (after
runs 0b, 0c, 1-B; `amendment-3.md`): K-b' / K-c' (run 0b'), cold only, `P1` the mean, L3's tail; run 1 again. 4 (`amendment-4.md`): the display-topology line a note.

Acceptance (S7+S8's "done when"):

1. the dataset in `private/power/s7/` (raw files only there), its statistics and conclusions here;
2. for each training point, every data check of section 7 held and every control failed as
   required, or the point is named as not judged with its reason;
3. a class for the temperature question (section 8.2), for the counter clock (8.3), for the power
   model and for the drop model (section 9), each with its numbers and tolerances;
4. the power budget's number, decided by the author from section 10.

## 1. Facts the design rests on (each with its source)

| Fact | Source |
|---|---|
| At a fixed request and 1000 mV the clock in effect drops under the full FMA load: `D = q_H / q_L - 1` -0.146 % (1000) .. -0.585 % (2000); `s_memtime` read inside the load counts it (VERDICT H1, `x` 1.02 / 1.00). One workload, at most 66 C edge | `research/bc250-power-clock-under-load.md`, "The results" |
| 0x37 answers the ramped set point, held about 1 ms (H-target judged, SUPPORTED); 0x0F shows the same, but its T1-T3 were applied after the data (observed, not judged); the load's drop (0.63 % at 2000) is in neither answer. A policy that reads the clock needs the sensor or a model of the drop | `research/bc250-power-telemetry-reading/results-attempt-2.md`, "What follows" |
| `Current.Power[1]` (VDDCR_GFX, the firmware's figure, no meter) under the full FMA load: 48.7-49.4 W at 1000 MHz, 90.5-92.0 W at 2000; idle 24.5-47.3 W; R-a / R-b / R-c pass | `research/bc250-power-telemetry-reading/results-runs-1-10-11.md`, "Run 11 again" |
| `pm_metrics` holds, in the same fetch as `Power[1]`: `GfxTemperature`, `SocTemperature` (centi-C), `EdgeTemperature`, `ThrottlerStatus` (no unit in the header); hwmon `temp1_input` reads `Current.GfxTemperature` | `tools/pm_metrics_read.py` field table; `research/bc250-power-management.md`, "The metrics layout" |
| The sensor wanders between cases: two 5-repetition light reads 2.3 s apart differ by up to 2.95e-04 with nothing between them | `docs/BOARD-FACTS/machine-and-clock.md` (S6 amendment 4) |
| `s_memrealtime` is the CP's counter or locked to it (slope 0.999998, within -56..+32 ticks of `RELEASE_MEM`'s timestamp), so a CP timestamp and a record's `r` share one time line; in real time it runs at about 99.81 MHz (every `100 MHz x q` figure is 0.186 % high; ratios unchanged) | `docs/BOARD-FACTS/machine-and-clock.md` (S3; S6 run 11 and amendment 6) |
| `CLOCK_MONOTONIC` is placed on that line by one-workgroup brackets with the rate fitted from the opening brackets | `research/bc250-power-telemetry-reading/amendment-2.md` B3; `amendment-5.md` |
| "Under the full load" is the window `[min r1, max r0]` of a dispatch's records, no threshold | amendment 2, B2 |
| gfx1013 takes Mesa's GFX10 counter table; a user IB may program the counters (no `parse_cs` on gfx10; uconfig registers; `RESET_FILTER_CAM` on the GFX ring); RADV exposes no counter query on GFX10, radeonsi does, with `never_stop_sq_perf_counters` (sample with `START_COUNTING \| SAMPLE_ENABLE`) | `research/bc250-perfcounters-gfx1013.md` sections 1, 4, 5 |
| Event IDs the kernel (`navi10_enum.h`) and Mesa (`radv_perfcounter.c`) both list, agreeing: GRBM `GUI_ACTIVE` 0x2; SQ `WAVES` 0x4, `INSTS_LDS` 0x3b, `INSTS_SALU` 0x3c, `INSTS_SMEM` 0x3d, `INSTS_VALU` 0x40; GL2C `REQ` 0x3, `MISS` 0x23. **Kernel only** (not in Mesa's cited lines): GRBM `COUNT` 0x0 (semantics not documented), SQ `BUSY_CYCLES` 0x3, `INSTS_EXP` 0x38, `INSTS_TEX` 0x44 (Mesa :201-202 list only `TEX_LOAD` 0x45 / `TEX_STORE` 0x46), GL2C `BUSY` 0x2 and `HIT` 0x22 (Mesa :176 lists `MISS` only; the survey's "yes" for that row rests on `MISS`). Disputed (not used): GL2C EA / MC requests, TCP `REQ` / `REQ_MISS`, every RLC event | same, section 3 |
| No perf-counter register has ever been written by Ariel on this board; the S2 board checks (section 9 of the model document) were planned "before S7" and none has run. A user-IB register write has frozen this board before (`CONTEXT_CONTROL` with shadow enables, since run only alone with the author) | `research/bc250-ps5-power-model.md` section 9; `TODO/power.md`; `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md` lines 173-192 |
| Title D's menu: frame GPU p50 42.5 ms at 1000 MHz, 21.4 ms at 2000, six graphics buffers a frame and two compute queues | `TODO/part3-title-d.md`, runs `p3` / `p4` |
| The S6 rails' load (`pm_sample --load`): about 0.29 s a dispatch at 1000, 0.15 s at 2000 (iters fixed at 65536, `LOAD_ITERS`, no flag; 4096 workgroups); its full-load window 259.7-262.7 ms at 1000, **131.1-131.9 ms at 2000**; each repetition adds two one-workgroup bracket dispatches (iters 1); `--load` accepts only 1000 / 1250 / 1500 / 1750 / 2000; exit 7 means a mid read's ret not 0 | `tests/perf/pm_sample.c` lines 72-75, 136, 186, 809; amendment 2, B1; run 11 again |
| The board's envelope: 1000-2000 MHz, 1000 mV, one run at a time, the kernel log after each; a ring timeout, a GPU reset or an SMU line ends the sequence | `research/bc250-ps5-power-model.md` section 1; `docs/SESSION-CONTROL.md` section 7 |

## 2. Closest to the PS5, checked

- **The model to match.** The PS5 estimates power from activity counters with a reference chip's
  model, not from temperature, so every console runs the same work at the same clock
  (`research/bc250-ps5-power-model.md` section 2, Sony's public description, 2020).
- **Checked against `docs/PS5-ALIGNMENT.md`.** Its evidence levels cover the API, shaders and
  command buffers; it has **no power or clock row** (read 2026-11-29: its power entries are the
  control center and the power button). The only evidence for the PS5's power model is that
  public description, recorded in the model document (line 43) as "press, level 3, not yet in
  `docs/PS5-ALIGNMENT.md`'s evidence table". This proposal does not strengthen it. The alignment row (the model, and the deviations below)
  is written with S9's policy, when there is an Ariel behaviour to align.
- **What follows for S7+S8.** Lead with a deterministic model from activity: power and the drop as
  functions of counter rates and the clock, no temperature input. Temperature is measured to judge
  whether the board's own drop also depends on it (a deviation Ariel would have to record), never
  as a model input by default.
- **Known deviations, stated up front** (model document section 2): fixed 1000 mV (no DVFS); only
  the GFX rail is modelled (the CPU rail and SmartShift are out of scope); the firmware's
  `Power[1]` is the measured output, not a meter.

## 3. The questions

| # | Question | Judged by |
|---|---|---|
| Q1 | Does the clock drop at a fixed request depend on activity only, or also on temperature? | 8.2, the T-check |
| Q2 | Does a GRBM counter count the clock in effect (then it measures the drop where no shader of ours runs: title D, the launcher)? | 8.3, H-cnt |
| Q3 | Is `Power[1]` a linear function of the clock and the counter rates, held-out workloads included? | 9.2, M-P |
| Q4 | Is the drop a function of activity that generalises across clocks and workloads? | 9.3, M-D |
| Q5 | Which power budget? | section 10, the author |

## 4. Options and recommendation

### 4.1 The matrix

| Option | For | Against |
|---|---|---|
| **A. Five loads x 1000 / 1500 / 2000 x cold / hot** (section 5) | Every pillar of the model at the envelope's ends and middle; 1500 is the held-out clock; each activity has one pure load, so each coefficient is identified by one load | Pure loads: a coefficient is not cross-checked by a second load; the mix is tested only on title D and the launcher |
| B. The model document's original: six loads x five clocks | More points | About three times the runs; refused by the 2026-11-29 decision |
| C. ALU only x three clocks x cold / hot | Smallest | No activity axis: the model would have one input |

**Recommendation: A.**

### 4.2 Counting activity

| Option | For | Against |
|---|---|---|
| **A. An external sampler, `pc_sample`**: its own context; every 10 ms one short GFX IB (no wait for idle): `PERFCOUNTER_SAMPLE`, per SE and instance a `COPY_DATA` of each counter, the CP's timestamp, `GRBM_GFX_INDEX` back to broadcast | One instrument for training and held-out workloads; title D runs unmodified (G1); closest to the PS5, where the system, not the title, reads activity; the CP timestamp puts every sample on the records' line (section 1) | The counters are global; work outside the load is counted too (nothing else runs in a case); whether its IBs run during a dispatch or only between dispatches on the one GFX ring is not known (a VMID change may force a pipeline sync). If only between, no sample window lies inside a load dispatch: the microbenchmarks then need option B (4.2.1, branch B) |
| B. Counting inside each load's own IB (RADV's begin / sample / end around the dispatch) | Exact per dispatch | Needs a second method for title D (its IBs are the title's); the two would fight over the same global registers |
| C. A hook in the title's submit path (`system/libs/agc_submit_gpu.c`) and the SDK ring | Per IB | Changes code other tracks own; one layer more; per-IB, not per-period |
| D. CPU reads through debugfs `amdgpu_regs` | No GPU work | The select registers need user-space register writes racing the driver's own accesses (`research/bc250-power-management.md`, "The race that remains"), the route the track refuses for the SMU (model document section 1) |

**Recommendation: A for every workload if run 0b shows branch A (4.2.1); under branch B, A for
the held-out workloads and B for the microbenchmarks**, with radeonsi's GFX10 sequence (the counters never stopped, sampled with
`START_COUNTING | SAMPLE_ENABLE`), since RADV has no run-time counter path on GFX10 (section 1):
the words are checked offline against the cited sequence (`research/bc250-perfcounters-gfx1013.md`
section 4), the values by the board checks of section 8.1.

Counters (one pass, within the blocks' counter counts of the S2 table): GRBM `COUNT`,
`GUI_ACTIVE` (2 of 2); SQ `BUSY_CYCLES`, `WAVES`, `INSTS_VALU`, `INSTS_SALU`, `INSTS_SMEM`,
`INSTS_LDS`, `INSTS_TEX`, `INSTS_EXP` (8 of 16, each per SE); GL2C `BUSY`, `REQ`, `HIT`, `MISS`
(4 of 4, each per instance). The kernel-only IDs among them (section 1) rest on the kernel enum
alone; K-a .. K-c judge the ones the model needs. The SE and GL2C instance counts are read at run time from the
kernel's device info (`num_shader_engines`, `num_tcc_blocks` in `struct drm_amdgpu_info_device`,
`include/uapi/drm/amdgpu_drm.h` v6.18.62 lines 1440 / 1496; the SDK already reads the first,
`sdk/src/device.c:168`) and printed; not assumed.

#### 4.2.1 The two branches, both fixed now, chosen by run 0b

Run 0b's `pc-load-2000` case (the sampler beside `pm_sample --load 2000`) decides before any
matrix run: **branch A** if every repetition has at least 3 sample CP timestamps inside its
`[min r1, max r0]`; **branch B** otherwise (none inside, or only in some repetitions: B does not
depend on the sampler's timing).

- **Branch A (the sampler runs during dispatches).** Period 10 ms: the 131.1 ms window at 2000
  holds about 12 whole windows, the 259.7 ms one at 1000 about 25. A window (two consecutive
  samples) is under load when both samples lie inside one repetition's `[min r1, max r0]`; data
  check 7.2 asks for at least one per repetition. Rate per repetition = the sum of its windows'
  counts over the sum of their cycles; tolerance `dev` over repetitions (section 8).
- **Branch B (only between dispatches).** The microbenchmarks count inside their own IB
  (`pm_sample --load --counters`, new): after the L2 write-back and `c0`, `CP_PERFMON_CNTL`
  reset and start; after `CS_PARTIAL_FLUSH` and `c1`, a sample and the copies (radeonsi's
  sequence, per SE and instance). The sampler does not run in those cases (both would program
  the same global registers). One dispatch's count includes its launch and tail, so the rate
  under the full load is the slope over two grid sizes at the same iterations (`--groups 4096 |
  8192`, new; the records buffer doubles at 8192):
  `s_X = (N_X,8192 - N_X,4096) / (Y_8192 - Y_4096)`, counter X's counts per CP tick under the
  full load, with **`Y = c1 - c0` always** (the CP's timestamps around the dispatch: a time base
  that no counter under test enters, so neither K-a nor H-cnt below is circular); medians over
  repetitions; tolerance `tol_s(X) = (dev(N_X,8192) N_X,8192 + dev(N_X,4096) N_X,4096) /
  (N_X,8192 - N_X,4096) + (dev(Y_8192) Y_8192 + dev(Y_4096) Y_4096) / (Y_8192 - Y_4096)`.
  **Premise, no source:** the launch and the tail are the same at 4096 and 8192 workgroups (each
  about one workgroup's time). The records test it: per dispatch the launch is `min r1 - c0` and
  the tail `c1 - max r0` (one time line, section 1); data check 7.2 B requires each equal at 4096
  and 8192 within the sum of their `dev`, else that load's slope is not used (named).
  The held-out workloads keep the sampler: their 1 s windows hold many IBs, and a linear model
  averages exactly over any window when power is averaged over the same window (9.2). K-b,
  judged both ways in run 0b (sampler beside `alu_test`, then in-IB), shows the two methods
  count the same waves.

### 4.3 The clock inside each load

| Option | For | Against |
|---|---|---|
| **A. Each sensor load carries S3b's four reads and 64-byte record** (`s_memtime`, `s_memrealtime` before and after its loop, magic 0xC1C70A1C), in `pm_sample --load`'s interface (v2, wave64, 64x1x1, the 32-byte block in s0..s7) | S3b's judged method; `pm_sample --load` runs it unchanged (it checks the interface, not the kernel); power pairs, records and brackets in one case | Two new kernels (LDS, memory) |
| B. `clk.s` light waves on a second queue beside the load | Loads unchanged | Two queues at once: GPU state never run on gfx1013 (S3b's option B, rejected there) |

**Recommendation: A.** The graphics load (overdraw) gets no sensor: a pixel shader with clock
reads would be a new PS path, the kind the "PS without export" freeze made an author-present matter
(model document section 1); not proposed in accelerated mode. Its drop is measured only through
H-cnt (8.3), if that holds.

### 4.4 The temperature axis

| Option | For | Against |
|---|---|---|
| **A. Two states, cold and hot, defined from a measured heat curve** (run 0c): `T_idle` = median `GfxTemperature` of the last 60 s of an idle plateau, `T_max` the same at the end of a 2000 MHz full-FMA soak, `dT = T_max - T_idle`; cold: the point's median at or below `T_idle + dT / 4`; hot: at or above `T_max - dT / 4` | The two states at least `dT / 2` apart, by construction; no temperature chosen by hand; hot reached by the board's own heaviest known load, the same at every clock (soak at 2000, then set P) | The range is the author's cooling's: S3b's runs suggest about 54 -> 66 C edge, a narrow axis; the result covers only the `dT` achieved |
| B. A continuous sweep (the drop against temperature while heating) | One curve | The clock and the temperature move together during a soak at one clock; harder to separate |

**Recommendation: A.**

### 4.5 Held-out workloads

| Option | For | Against |
|---|---|---|
| **A. 1500 MHz (the clock left out of the fit), title D's menu and the launcher's home screen at 1000 and 2000** | S8's named workloads (`TODO/power.md`); title D is the clock-bound graphics workload the policy is for | The real workloads carry no sensor: their drop is judged only if H-cnt holds |
| B. Microbenchmark mixes only | Sensor everywhere | Not the policy's workloads |

**Recommendation: A.** Title D runs headless as runs `p3` / `p4` did (from this worktree, the
title's files in `private/` only; the doc names nothing else). The launcher draws through KMS, so
its case is the author's, in the author's window (`docs/SESSION-CONTROL.md` 2.6).

### 4.6 The models (section 9)

At 1000 mV, dynamic power goes as clock times switched capacitance times activity (model document
section 5). Pre-registered forms, `f` the clock in effect (`f_rt q`, nominal MHz), `a_i` counts per
GPU cycle (section 9.1):

- **M-P (power):** `P1 = p0 + f (c0 + c_V a_VALU + c_L a_LDS + c_E a_EXP + c_R a_REQ)`.
- **M-D (drop), two forms, the simpler first:** D-pow `d = k P1_hat` (the drop set by the modelled
  power, one parameter: a power or current limit); D-act `d = b0 + f (b_V a_VALU + b_L a_LDS +
  b_E a_EXP + b_R a_REQ)`. `d = 1 - q_H / q_L` at the same request and temperature state.

No temperature term in either. One is added only if Q1's class is ACTIVITY+TEMPERATURE, and then
it is a recorded deviation from the PS5's model (To decide 8).

## 5. The matrix

| Load | Program, what it reuses | Sensor | Power | Counters |
|---|---|---|---|---|
| L0 idle | `pm_sample --pairs 50 --gap-ms 50`, GPU idle (exists, run 10) | none | yes | yes (zero activity) |
| L1 ALU (FMA) | `pm_sample --load P --blob alu_aco_clock.asb` (exists, run 11; under branch B also `--counters --groups 4096` and `8192`) | `q_H` | yes | yes |
| L2 LDS | `pm_sample --load P --blob lds_aco_clock.asb` (new kernel, 5.1; under branch B also `--counters --groups 4096` and `8192`) | `q_H` | yes | yes |
| L3 memory | `pm_sample --load P --blob mem_aco_clock.asb` (new kernel, 5.1; under branch B also `--counters --groups 4096` and `8192`, whose bytes double with the grid: these slope cases are not K-c's `pc-mem-1x` / `-2x`, which double the bytes at one grid) | `q_H` | yes | yes |
| L4 graphics | `overdraw --mode max --layers 64` 1920x1080 (exists; gfx-ok in `perf-audio-load.tests`, on ArielOS to be confirmed by its first case) with `pm_sample --pairs` beside | none | yes | yes |
| ref | `clk_test --blob clk_w1.asb --groups 96 --loops 2000000 --reps 20` before every load (exists, S3b's `clk-P-long`) | `q_L` | no | no |

Clocks 1000, 1500, 2000; states cold and hot: **5 loads x 3 clocks x 2 states = 30 points**, 18
with the sensor. Plus one offset control per clock (L1 cold at `P + k`, 8.2) and run 4's repeat.
Under branch A `pc_sample` runs in the background of every load case and of the ref case (`&`
and `wait`, as `perf-audio-load.tests` does); under branch B only beside L0 and L4.

### 5.1 The parts

| Part | Reused | New |
|---|---|---|
| clock points | `gpu-clock-set`, `clk_pairs/*.pair`, S4's writer (refuses outside 1000-2000 MHz, any voltage but 1000 mV) | pair files for `P + k`: 1003, 1504, 1995 (integers inside the envelope); `pm_sample --load` and `pm_judge.CLOCK_POINTS` extended to take them (today both take only the five 250 MHz points); for an offset case the nearest-point check stays against P (k is far below the 125 MHz half spacing), the offset itself is shown by 8.2's controls |
| `lds_aco_clock.asb` | `lds.comp`'s body (`tests/perf/README/lds.md`) | built `-DARIEL_CLOCK` at 64x1x1 in the 32-byte interface, a loop over LDS writes and reads of `iters` rounds (the work per round fixed at build so the fixed 65536 iterations last about 0.3 s at 1000), S3b's record; a static check that the four reads sit outside the loop, the loop has no VALU FMA, and the loop is not unrolled (one backward branch, its counter stepped by 1 against `iters`: `V(i)` of K-b is linear in `i` only then), each with a control; the same unrolling assertion added to `alu_clock_static.py` for `alu_aco_clock.asb` and to the memory kernel's check |
| `mem_aco_clock.asb` | none | a loop streaming each workgroup's slice of a buffer far larger than any L2 (read, then write; work per iteration fixed at build as for LDS), same interface and record; the static check; whether it streams is K-c's question |
| `pm_sample` | `--load` (brackets, records, pairs; amendments 2 and 5), `--pairs` | `GfxTemperature` checked in every fetch, the 85 C cutoff (exit 9, since 7 is taken; `telemetry.h`'s cutoff reads edge `temp1_input`, which is `Current.GfxTemperature`, section 1: the same reading); under branch B `--counters` and `--groups 4096|8192` (4.2.1); `--soak P --seconds S [--until-above T]` (back-to-back FMA dispatches, one `pm_metrics` read a second, records checked but not kept); `--wait-temp below T --cap S` (GPU idle, one read a second until the state is reached, exit 8 at the cap); `--record S` (GPU idle, one read a second for S seconds) |
| `pc_sample` | the counter registers and sequence of `research/bc250-perfcounters-gfx1013.md` sections 2-4; `tsc()` and the parsers of `clksw_common.h`; the brackets of `pm_sample --load` (amendment 2 B3, amendment 5) | the program (4.2), a raw `PCS1` file (per sample: the CP timestamp, `CLOCK_MONOTONIC` around its submit, every counter per instance), `--once` (run 0a), `--check-only`; a word test against the cited sequence in `make check` |
| `char_judge.py` | `pm_metrics_read.parse()`, `pm_judge.py`'s bracket and window code (imported) | sections 7-8; `V(iters)` counted from each blob's disassembly (K-b); `--selftest` worlds for every class and each control failing alone; mutants once (the 2026-11-29 rule) |
| `char_fit.py` | none | section 9; `--selftest` on synthetic data with known coefficients; mutants once |
| plan `tests/plans/perf-char.tests` | the runner, its kernel-log slices | the cases of section 6 |

## 6. The runs (one at a time; the kernel log read after each)

| Run | What | Cases (in order) | Estimate |
|---|---|---|---|
| 0a | First counter write (GPU state never run by Ariel; To decide 3) | `set-1000`, `pc-once-grbm` (GRBM only, GPU idle, two samples 100 ms apart), `post-clk` (the light sensor) | 2 min |
| 0b | The branch (4.2.1), counter checks K-a .. K-d (8.1) | `set-1000`, `pc-idle`, `pc-alu-4096`, `pc-alu-8192` (`alu_test --clock --iters N`, sampler beside), `pc-alu-4096-noclk` (K-d), `pc-mem-1x`, `pc-mem-2x`, `pc-load-1000` (sampler beside `pm_sample --load 1000`), `ib-load-1000-g4096`, `ib-load-1000-g8192` (`pm_sample --load 1000 --counters --groups G`, no sampler), `pm-load-1000` (neither: the instruments' cost), `set-2000`, `pc-alu-4096`, `pc-alu-8192`, `pc-load-2000` (the branch), `ib-load-2000-g4096`, `ib-load-2000-g8192`, `pm-load-2000`, `set-1000` | 10 min |
| 0c | Heat curve, no counters | `set-2000`, `idle-120s` (`--record 120`), `soak-2000-600s` (`--soak 2000 --seconds 600`), `cool-600s` (`--record 600`), `set-1000` | 23 min |
| 1, 2, 3 | P = 1000, 2000, 1500 (1500 last: the held-out clock) | `set-P`; cold: for L1, L2, L3, L4, L0: `wait-cold` (`--wait-temp below T_cold --cap 300`), `ref`, the load; offset: `set-P+k`, `ref`, L1, `set-P`; hot: `soak-2000` (`--until-above T_hot`, cap 600 s), then for L1, L2, L3, L4, L0: `topup-2000` (the same, cap 120 s), `set-P`, `ref`, the load; `set-1000` | 25-55 min each |
| 4 | The session repeat (1000b) | `set-1000`, cold L1 and L3 with `ref` twice | 12 min |
| 5 | Held-out title D (released by the author, one run) | `set-1000`, title D's menu 120 s headless with `pc_sample` and `pm_sample --pairs 1000 --gap-ms 100` beside, `set-2000`, the same, `set-1000` | 8 min |
| 6 | Held-out launcher (the author's window, `kms`) | as run 5, the home screen idle 60 s at each clock | 5 min |

**Nine runs.** Each load case is about 3-6 s of load (20 repetitions of the fixed 65536
iterations, about 0.3 s a dispatch at 1000; twice the cases under branch B; overdraw 300 frames). The waits dominate: `wait-cold` is capped at
300 s, the soak at 600 s, a top-up at 120 s. The range above is the caps (worst) against the
loads alone (best); the real figure follows from run 0c's time constants, unknown today. Total:
**about 1.5 h at best, 4 h at the caps**, in nine sittings.

Kernel log, every case: `set-*` exactly its 9 `Unsupported clock type` lines; every other case
nothing. "Illegal register access", a ring timeout, a GPU reset or an SMU line is a stop
(`docs/SESSION-CONTROL.md` section 7).

## 7. Data checks (a fail is FAIL for the point, before any class)

1. **Records and brackets** of every sensor load as amendment 2 B1 / B4 and amendment 5 (every
   record, magic, workgroup, iters, pads, `m1 > m0`, `r1 > r0`, the guard; brackets overlap with
   `f_fit`); every repetition holds at least one pair under load; the clock point nearest to P.
2. **Counters:** every sample's CP timestamp after the previous one; every counter non-decreasing
   (64-bit); the SE and instance counts as printed by the device info. Branch A: at least one
   sample window wholly inside each load repetition's `[min r1, max r0]` (sensor loads), or inside
   the frames 10 .. F-10 of overdraw (its frame CSV, `CLOCK_MONOTONIC` and GPU timestamps).
   Branch B: every load dispatch's in-IB copies written (a marker per copy), `N_8192 > N_4096`
   and `Y_8192 > Y_4096`; the launch and tail of 4.2.1's premise equal at 4096 and 8192 within
   the sum of their `dev`.
   Every case (both branches): **no other GPU client.** The case lists every process's
   `drm-engine-gfx` and `drm-engine-compute` (`/proc/<pid>/fdinfo`, the method that found the
   Steam session's work, `tests/perf/README/workloads.md` "The floor and the spikes", which shows
   `drm-engine-gfx` only; the `compute` key is the kernel's DRM usage-stats format, to be confirmed
   on the board's kernel by the first case) before and after; a process whose fdinfo cannot be
   read without sudo leaves the precondition **not proven**: the case's counters are not judged; a process not the case's own whose engine time moved is **another client**: the case's
   counters are not judged (named), the case is not a counter defect.
3. **Temperature state:** the point's median `GfxTemperature` (fetches under load) in its state
   (4.4). A point between the states is not judged (named, no retry inside the run).
4. **Throttle:** `ThrottlerStatus` reported per point; a non-zero value is reported, not judged
   (its bits have no source).
5. **The noise bound** (as S4 / S6): every tolerance computed from repetitions 0-9 must hold on
   repetitions 10-19 of the same case.
6. **Exit codes:** the cutoff (exit 9) or a cap (exit 8) ends that run; its points are not judged.

## 8. The judged checks of S7

`dev(x)` is S3's: the largest relative deviation of a repetition's value from the case's median.
`W_q(P, state)` is the largest `abs(q_L(i) / q_L(j) - 1)` among the run's `ref` cases of the same
clock and state (five per phase): the between-case wander, measured in the same run (it covers
the 2.95e-04 of section 1 if it recurs).

### 8.1 The counters (run 0b), each with a counter that must move and one that must not

- **K-a, the clock counters.** `g` = `GUI_ACTIVE` per CP tick under the full FMA load, from
  `pc-load-P` under branch A (`g` = counts over `dt_cp` of the windows under load, `tol_g` =
  `dev` over repetitions) and from `ib-load-P-g4096` / `-g8192` under branch B (`g = s_GUI_ACTIVE`
  of 4.2.1, `tol_g = tol_s`). Rule: `g(2000) / g(1000)` equals `q_H(2000) / q_H(1000)` (from the
  same cases' records) within `tol_g(2000) + tol_g(1000) + dev(q_H 2000) + dev(q_H 1000)` (no `W_q`: `g` and `q_H` come from
  the same dispatches of each case, so the between-case wander of `q_L` does not enter, and run
  0b has no `ref` case). Must not move: `pc-idle`'s `GUI_ACTIVE / dt_cp` range lies wholly below the loaded
  per-repetition range (no overlap, no factor); a loaded range above it is the control that the
  counter moves. The same for `COUNT` is reported, and whether `COUNT` ticks at idle.
- **K-b, the instruction counter, exact.** `V(i)` = the VALU instructions one wave of the blob
  issues at `iters = i`, counted from its disassembly (the loop's VALU count x `i` plus the code
  outside the loop). Expected `INSTS_VALU` over a case, summed over SEs: `alu_test` (no
  brackets) `n x reps x groups x V(iters)`; `pm_sample --load` under the sampler (pm_sample.c
  lines 72-75: per repetition the load and two one-workgroup brackets) `n x reps x (4096 V(65536)
  + 2 V(1))`; in-IB (branch B; the brackets are other IBs, outside the counted window)
  `n x G x V(65536)` per dispatch, `G` its grid (4096 or 8192). `n` one integer for every case
  (1, or 2 if a wave64 VALU instruction counts as two halves), reported. **Tolerance 0**, under a
  stated precondition: every wave runs one fixed stream (all 64 lanes active, one loop not
  unrolled whose count is `iters`, by the static checks of 5.1; no data-dependent branch), and
  **no other GPU client** runs during the case, which data check 7.2 proves case by case
  (fdinfo). With the precondition shown, any difference is a counting defect (a lost sample, an
  SE not summed, compute waves not enabled) that K-b exists to see; with "another client" seen,
  K-b is not judged for that case and the cause is named. Must not move:
  `INSTS_LDS` is 0 in the FMA kernel (no LDS instruction; S2's check 3 named an SALU control,
  replaced by LDS because the FMA loop's own SALU branch scales with `iters`) and `INSTS_VALU`
  is 0 in the idle window; a non-zero idle count with no other client seen is a counter defect,
  with another client seen it names that client.
- **K-c, the memory counter.** `REQ` per dispatch of the memory kernel at twice the bytes is twice
  the count within `dev` of each; `MISS / REQ` reported. Must not move: the FMA kernel's `REQ` at
  `iters` 4096 and 8192 is the same within `dev` (it writes only its results).

- **K-d, perfmon clock gating, reported** (S2's check 2; no pass / fail rule and no control,
  since no source says what should differ): `pc-alu-4096` against `pc-alu-4096-noclk`
  (`RLC_PERFMON_CLK_CNTL.PERFMON_CLOCK_STATE` left at 0), every counter reported for both; the
  matrix uses 1 (RADV's and radeonsi's setting). Check 2's other half (RADV's stop-and-sample
  against radeonsi's start-and-sample) is dropped: RADV's GFX10 path has no run-time use and Mesa
  sets `never_stop_sq_perf_counters` for GFX10 (section 1).

Any of K-a .. K-c failing: the counters it judges are not used by section 9 (named), the rest go on.

### 8.2 Q1, the T-check (each sensor point L1-L3 at each P)

- **T-L (the light clock):** `abs(q_L(hot) / q_L(cold) - 1) <= tol_TL = dev(q_L cold) + dev(q_L hot) + W_q(P, cold) + W_q(P, hot)`.
- **T-H (the drop):** `R_T = (q_H(hot) / q_H(cold)) / (q_L(hot) / q_L(cold)) - 1`,
  `abs(R_T) <= tol_TH = tol_TL + dev(q_H cold) + dev(q_H hot)`.
- **Controls, at each P, cold only, L1:** (a) T-L judged with `q_L(P + k)` in place of `q_L(hot)`
  must fail; (b) T-H judged with `q_H(P + k)` in place of `q_H(hot)` and `q_L(P)` kept must fail.
  `k` = +3, +4, -5 MHz (0.30 %, 0.27 %, 0.25 % of P: the smallest whole MHz of at least
  0.25 % inside the envelope): the check must see a change of 0.25-0.30 %. If a control passes,
  the SMU's request resolution is coarser than `k` (unknown today) or the noise is: that P's T-check
  is NOT DISCRIMINATING, reported with both numbers.
- **Classes:** **ACTIVITY ONLY**: T-L and T-H pass at every discriminating point; **ACTIVITY +
  TEMPERATURE**: T-H fails at one or more (each named with `R_T`, `tol_TH` and the achieved `dT`);
  **LIGHT MOVES**: T-L fails while T-H passes (the whole clock moves with temperature);
  **INCONCLUSIVE**: no discriminating point. Every class is reported with the `dT` it covers.

Expected, not a rule: at 2000, `tol_TH` about 1e-3 to 2e-3 (S3b's `tol_L` 6.7e-4 .. 9.6e-4 and
twice the wander), against S3b's drop of 5.85e-3: a temperature effect of a sixth to a third of
the 2000 MHz drop is resolved, not less.

### 8.3 Q2, H-cnt (the counter clock)

Per sensor point, `c_X` = counter X's counts per CP tick under the full load: under branch A the
windows under load of 7.2 (`c_X` = counts over `dt_cp`, `tol_c = dev` over repetitions); under
branch B the slope `s_X` of 4.2.1 from that point's 4096 and 8192 cases (`tol_c = tol_s`, `Y =
c1 - c0`). `C_X = c_X / q_H`, `q_H` from the same cases' records (an independent clock:
`s_memtime` per `s_memrealtime`), for X = `COUNT` and `GUI_ACTIVE` (busy cycles only, so equal
to `COUNT` only under a full load).

- **Rule:** `C_COUNT` is one constant across every sensor point (3 loads x 3 clocks x 2 states):
  each point within `tol_c + dev(q_H) + W_q` of the median.
- **Control:** the same rule with `q_L` in place of `q_H` must fail at L1 2000 (its drop, 5.85e-3
  in S3b, is several times the tolerance): the rule sees the drop.
- **Classes:** **COUNTER CLOCK** (rule passes, control fails): `COUNT` measures the clock in
  effect, so title D's and the launcher's drop is measured; **NOT A CLOCK**: the rule fails; then
  M-D is validated on 1500 only (9.3).

## 9. S8, the fit and the validation (offline, on S7's data)

### 9.1 Inputs

Per point: `P1` = the median of `Current.Power[1]` over the pairs under load (7.1, 7.2); `f` =
`f_rt q_H` for sensor loads; for L0 / L4 `f_rt c_COUNT / C_COUNT` if H-cnt holds (the counter
clock; `C_COUNT` comes from the sensor points only, so it is not fitted on the points it serves),
else `f_rt q_L` (the light clock, marked: an upper bound). `a_i` = counts per GPU cycle =
`c_i / (f / f_rt)`, `c_i` counter i's counts per CP tick (branch A: windows under load; branch B:
the slope `s_i`, `Y = c1 - c0`; L0 / L4 and the held-out workloads: the sampler's windows). The
cycles come from `f`, never from a counter the model uses as an input. Fit: unweighted least
squares on the point medians.

Tolerances (relative, no hand factor):

- `tol_P(point) = dev(P1) + W_P`, `W_P` = the largest `abs(P1(run 4) / P1(run 1) - 1)` over L1 and
  L3 at 1000 cold (between-session repeat);
- `tol_d(point) = dev(q_H) + dev(q_L) + W_q`;
- `tol_val(point) = tol(point) + r_max`, `r_max` the largest absolute relative residual of the fit
  on its training points: a held-out point is judged against its own noise plus the model's own
  worst in-sample miss.

### 9.2 M-P (Q3)

- **V1, the held-out clock:** fit on the 1000 and 2000 points (cold and hot, L0-L4), predict every
  1500 point within `tol_val`.
- **V2 / V3, the held-out workloads:** title D's menu and the launcher at 1000 and 2000, per 1 s
  window (counts and `P1` pairs in it; `CLOCK_MONOTONIC` placed on the CP line by `pc_sample`'s
  brackets, amendment 5's fit), the median window within `tol_val` of the prediction from that
  window's counts, with `dev` over windows.
- **Controls:** (c1) V1 with the 1000 prediction given for 1500 must fail (the tolerance sees a
  clock-sized error); (c2) the clock-only model `P1 = p0 + c0 f` fitted on the same data must fail
  at one training point or more, else the verdict carries **ACTIVITY NOT RESOLVED** (the activity
  terms are not shown to matter at this noise; c2 fails at a point when its residual there
exceeds that point's `tol_P`); (c3) V2 judged with L1's counts in place of title
  D's must fail.
- **Classes:** **FITS** (V1, V2, V3 pass); **FITS MICRO** (V1 passes, V2 or V3 fails: the counters
  do not cover that workload, named); **NO FIT** (V1 fails); **FAIL (instruments)** (a data check,
  or c1 / c3 passing). The coefficients are refitted on everything after the verdict and reported.

### 9.3 M-D (Q4)

- Training: the sensor points at 1000 and 2000 (L1-L3, both states unless Q1's class adds a T
  term); held out: the 1500 sensor points; and V2 / V3 only under COUNTER CLOCK (the drop from
  `COUNT`).
- D-pow is judged first; D-act only if D-pow fails. Pass: every held-out point within `tol_val`.
  D-pow's input is M-P's `P1_hat` when M-P is FITS or FITS MICRO; when M-P is NO FIT it is the
  measured `P1`, and a pass is then a description only (no policy can use it without a power
  model).
- Under ACTIVITY + TEMPERATURE with To decide 8 answered "read it": M-D is fitted and reported
  only, no class carried to S9; S9 reads the clock.
- **Controls:** (c4) each held-out point's prediction swapped with another load's at the same
  clock must fail at one point or more, else **ACTIVITY NOT RESOLVED** for the drop; (c5) the 1000
  prediction given for 1500 must fail.
- **Classes:** **D-POW** or **D-ACT** (the form that passed), **NO FIT**, **FAIL (instruments)**;
  with Q1's class beside it (a model with a T term is reported as a deviation, not as a pass of
  the PS5's form).

## 10. The power budget (To decide 7; the author's, from the board's cooling)

- **B-A (recommended): a budget on the GFX rail, `Power[1]`, of 92 W, provisional**: the ceiling
  of the highest value measured at the envelope's top, 91.955 W (S6 run 11 again, full FMA load,
  2000 MHz, 1000 mV), a load this cooling has carried at 2000 with at most 66 C edge in S3b's
  short runs (no throttle reading there); `throttle_status` stayed 0 in the 2026-11-06 Bazzite
  survey under the governor (`docs/BOARD-FACTS/machine-and-clock.md`); the long-soak temperature
  is run 0c's. Replaced by the ceiling of S7's highest hot `P1` at
  2000 (leakage may raise it). Under B-A no measured workload is slowed below 2000 MHz: the policy
  is deterministic and lowers the clock only for a load heavier than FMA. The price, said plainly:
  until such a load exists, the policy chooses 2000 as today's fixed state would.
- **B-B: a socket budget (`CurrentSocketPower`)**, the PS5's whole-APU form. Against: the CPU rail
  moves it and Ariel does not set the CPU clock (no SmartShift), so the GPU's clock would follow
  the CPU's activity.
- **B-C: a thermal budget**: the `P1` whose steady `GfxTemperature` meets a limit the author names,
  read off run 0c's soak (power and temperature against time). A number only with that limit and
  the room it was measured in.

## 11. Safety

- Clocks only 1000-2000 MHz (the offset points 1003 / 1504 / 1995 included), voltage only
  1000 mV, written only by `gpu-clock-set` and S4's writer. The soak is S3b's FMA kernel at 2000,
  the heaviest load already run; every soak, top-up and load case stops at 85 C (exit 9).
- Run 0a is the first perf-counter write by Ariel: a run of its own, GRBM only, GPU idle; run 0b
  only after 0a's kernel log is clean. Both may hang the GPU (register writes never made here; a
  user-IB write froze this board before, section 1), so both are **the author's, with the author
  present** (`docs/SESSION-CONTROL.md` section 7 and rule 2.6; the 2026-11-26 envelope covers
  clocks in 1000-2000 MHz, not register writes). Runs 1-6 repeat 0b's writes only after 0b is
  clean.
- Nothing writes the SMU mailbox; `pm_metrics` reads are S6's. No second queue; no new pixel
  shader; no `CONTEXT_CONTROL` shadow; RADV's profiling lock (`SET_STABLE_PSTATE`) never taken
  (it pins the clock, S2).
- Every case ends with the counters left at `DISABLE_AND_RESET` and `GRBM_GFX_INDEX` at broadcast;
  every run ends at 1000 MHz.

## 12. What is not judged

- The drop's mechanism (a power limit, stretching); D-pow passing names a fit, not a cause.
- Temperatures outside the achieved `dT`; ambient; fan state; voltages other than 1000 mV.
- The graphics load's drop unless H-cnt holds; any counter K-a .. K-c rejected; the disputed IDs.
- The instruments' own cost: `P1` at L1 1000 and 2000 with the sampler, with in-IB counting and
  with neither (run 0b), reported, not judged. Under branch A training and held-out data are both
  taken with the sampler running; under branch B the training loads count in-IB and the held-out
  workloads with the sampler, so a difference between the two costs is part of V2 / V3's error.
- `Power[1]` against a meter (the firmware's figure only); `Power[0]` and the socket (reported).
- Absolute MHz (nominal `100 MHz x q`, 0.186 % high in real time; ratios unaffected).
- The policy (S9): period, place, backstop.

## 13. To decide

1. **The matrix:** 4.1 **A** (five loads x 1000 / 1500 / 2000 x cold / hot, nine runs), B or C.
2. **Counting:** 4.2 **A** (`pc_sample`, radeonsi's GFX10 sequence) for everything under branch
   A, and **A for L0 / L4 and the held-out workloads with B (in-IB, the 4096 / 8192 slope) for the
   sensor loads** under branch B, run 0b choosing the branch (4.2.1); or B, C or D throughout.
3. **The first counter writes** (runs 0a, 0b: register writes Ariel never made on this board):
   **with the author present** (recommended, section 11), or with the author's go-ahead, not at
   the board (smart plug; not recommended: no decision lifts section 7 for register writes).
4. **Held-out workloads:** 4.5 **A**: title D's menu headless in run 5 (released by the author)
   and the launcher in run 6 (the author's window, `kms`); yes or no for each.
5. **The temperature states:** 4.4 **A** (from run 0c; soak at 2000 MHz full FMA up to 600 s,
   85 C cutoff); or B.
6. **The offset control** at 1003 / 1504 / 1995 MHz (8.2): yes (recommended) or no (the T-check
   then has no proof of its resolution).
7. **The power budget** (section 10): **B-A, 92 W on `Power[1]` provisional**, final from S7's hot
   maximum at 2000; B-B; or B-C with a temperature limit from the author.
8. **If Q1 is ACTIVITY + TEMPERATURE:** may S9's model carry a temperature term (a recorded
   deviation from the PS5's model), or must S9 read the clock (the sensor, or `COUNT` under
   COUNTER CLOCK) instead of predicting it? Recommended: read it, keeping the model
   activity-only.

## 14. Values not known today (to be measured, each by the run named)

| Value | Run |
|---|---|
| `T_idle`, `T_max`, `dT`, the heating and cooling time constants (hence the real duration) | 0c |
| Whether `pc_sample`'s IBs execute during a dispatch or only between dispatches (branch A or B) | 0b |
| What GRBM `COUNT` counts; `GUI_ACTIVE` against the clock; `INSTS_VALU`'s factor `n` per wave64 | 0b, then 1-3 (H-cnt) |
| Whether SQ counts compute waves without `COMPUTE_PERFCOUNT_ENABLE` in the load's own IB (the sampler sets it from another context; persistence not known) | 0b (K-b) |
| The SE and GL2C instance counts (device info) | 0a |
| Whether a 3-5 MHz request change moves the sensor (the SMU's resolution) | 1-3 (offset control) |
| The LDS and memory kernels' `iters`, durations, drops and `P1` | 1-3 |
| `overdraw` as a `gfx-ok` case on ArielOS | 1 (its first case) |
| Whether anything else draws during an "idle" case (S6's idle range 24.5-47.3 W is wide) | 1-3 (L0, counters) |
| `P1` hot against cold (leakage) at each point; the 2000 MHz hot maximum (the budget's final number) | 1-3 |
| `P1` with and without the sampler | 0b |
| Title D's and the launcher's `P1` and counter rates | 5, 6 |
