# Proposal: the GPU clock policy, the PS5's way (2026-12-01)

Status: **approved 2026-12-09** (proposed and reviewed PASS 2026-12-01): the author's "Prossiga" approves 1A, 2A, 3A, 4A, 5A, 6A and item 7 as amended in the same conversation (every run unattended, the smart plug resetting the board; "To decide", item 7). Amendment 1 (item 8, after run P) **approved 2026-12-10**: the author's "Prossiga" approves 8A. Run P2 (2026-12-10) failed 8A's test (SQ latched once, GL2C never): item 8 reopened. **8E approved 2026-12-10** (the author: "Prossiga com a B (KIQ)"): the counters sampled through the KIQ (`research/bc250-power-policy/step1-amendment-2.md`). Run P3 (2026-12-10) failed amendment 2's gate; **step 1b approved 2026-12-10** (the author: "Prossiga com a recomendação"): every sample and read done by the CP in one KIQ submission (`research/bc250-power-policy/step1-amendment-3.md`). Run P4 (2026-12-10) failed its gate; **V2 approved 2026-12-10** (the author: "Prossiga com a recomendação"): the SAMPLE event added to the KIQ submission, run P5 with the author at the board (`research/bc250-power-policy/step1-amendment-4.md`). Power track step S9
(`research/bc250-ps5-power-model.md`, section 6; `TODO/power.md`). Not an SDK API change: no
title sees the clock or the policy (the console contract, `docs/ROADMAP.md`). It is a proposal
because it carries a kernel patch, changes the board's normal clock (today one fixed 1000 MHz
state written at boot, `docs/DECISIONS.md` 2026-11-13) and writes GPU registers from a new place
(`docs/SESSION-CONTROL.md` 2.6). The voltage stays the board's 1000 mV at every clock: the voltage
per clock is S10, after this (`docs/DECISIONS.md` 2026-12-01).

## What is needed

The PS5's GPU clock is set by the system from a fixed power budget and a model of power from
activity, never from temperature or a measurement, so every console runs the same work at the
same clock; the title never sets it (`research/bc250-ps5-power-model.md`, section 2; M. Cerny,
"The Road to PS5", 2020, press level 3, not yet in `docs/PS5-ALIGNMENT.md`'s table). S3-S8 built
the inputs on the BC-250: a clock reading, the clock change's latency, the power model and the
budget. This proposal chooses how they become a running policy: where it runs, what it reads,
how often, how it chooses, its backstops, and how it is judged.

## Facts (with sources)

B = the board, K = first-party kernel code, H = a hypothesis.

| Fact | Source |
|---|---|
| **The budget is 93 W on `Power[1]` (`VDDCR_GFX`), a mean over the pairs under load**, the ceiling of S7's soaked L1-2000 point (92.702 W); single reads reached 93.370 W. Confirmed by the author 2026-12-01 | `docs/DECISIONS.md` 2026-12-01; `research/bc250-power-characterization/results.md`, "The power budget" |
| **M-P (power) FITS MICRO**: `P1 = 4.02402 + f (0.0213915 + 0.00110619 a_VALU + 0.000516034 a_LDS + 0.00296685 a_EXP + 0.00213868 a_REQ)` W, `f` in MHz, `a_i` counts per GPU cycle summed over SEs / instances (SQ `INSTS_VALU`, `INSTS_LDS`, `INSTS_EXP`, GL2C `REQ`). Held out at 1500 MHz: residuals -0.8 % .. +1.0 %; the launcher (V3) +3.3 / +5.6 % (the model high). Title D's menu (V2) not judged: run 5 postponed. Largest training residual 1.43 % (L0-1000) | B, `results.md`, "M-P (Q3)" |
| **M-D (the clock drop under load) is D-ACT**: the drop (0.06-0.63 %) follows activity, not power; no temperature effect within tolerance at the one clock that resolves it (+4.25 C soaked) | B, `results.md`, "M-D (Q4)", "Q1" |
| **GRBM `COUNT` measures the clock in effect** (H-cnt COUNTER CLOCK, nine sensor points, with its control) | B, `results.md`, "H-cnt" |
| Every S7 point fits the budget at 2000 MHz: the largest point mean is 92.009 W (L1-1995), 92.702 W soaked. **At 93 W and 1000 mV, no measured load needs less than 2000 MHz** | B, `results.md`, "The points" |
| The clock change: down is one step; up ramps, arriving 4.91-4.94 ms after the `c` write returns at 1250, 22.50-22.91 ms at 2000; no stall of work in flight in any switch; the change starts 34-75 us before the write returns | B, `research/bc250-power-clock-switch/runs-amendment-4.md` |
| A request 3-4 MHz off 1000 or 1500 is not resolved (the light clock moved +0.046 % / +0.040 % for +0.30 % / +0.27 % asked); 2000 resolves a 5 MHz offset | B, `results.md`, "Q1" |
| The clock is set by `cyan_skillfish_od_edit_dpm_table`: `PP_OD_EDIT_VDDC_CURVE` stores (sclk, vddc), `PP_OD_COMMIT_DPM_TABLE` sends `RequestGfxclk` (sclk) then `ForceGfxVid` (the VID of vddc); `amdgpu_dpm_odn_edit_dpm_table()` calls it under `adev->pm.mutex`; the sysfs `pp_od_clk_voltage` is that path | K, v6.18.62 `pm/swsmu/smu11/cyan_skillfish_ppt.c` lines 482-578; `pm/amdgpu_dpm.c` lines 1236-1250 |
| The counters are programmed today by user IBs from Ariel's own instruments (`pc_sample`, `pm_sample --counters`): `CP_PERFMON_CNTL`, `SQ_PERFCOUNTER_CTRL`, `RLC_PERFMON_CLK_CNTL`, `GRBM_GFX_INDEX`, the GRBM / SQ / GL2C selects, `PERFCOUNTER_START` / `SAMPLE`; never `CONTEXT_CONTROL` | `tests/perf/README/pc-sample.md`; `tests/perf/pc_regs.h` (each value's source in its header) |
| The amdgpu PMU (`amdgpu_pmu.c`) covers the data fabric and XGMI only: the kernel has no GFX perf-counter user | K, `amdgpu/amdgpu_pmu.c` |
| gfx1013 (GC 10.1.3) has `pg_flags` = 0 and `cg_flags` = 0. Whether a CPU register read of the GFX block can meet a powered-off GFX (GFXOFF) on this board is not known (H) | K, `amdgpu/nv.c` lines 871-874 |
| The instruments' own cost: +0.13 .. +0.40 % of `P1` (L1, the sampler or the in-IB counters against neither) | B, `results.md`, "What was not judged" |
| One SMU message read costs 14.7 / 20.6-23.2 us (S6 run 1) | B, `TODO/power.md` S6 |
| The boot's clock today: `gpu-clock-set` writes `vc 0 1000 1000` and `c` once; any clock above 1000 refused unless `ARIEL_GPU_CEIL` (test runs only, at most 2000) | `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set`; `docs/DECISIONS.md` 2026-11-13, 2026-11-26 |
| Test runs in 1000-2000 MHz at 1000 mV are allowed without the author at the board | `docs/DECISIONS.md` 2026-11-26 |

## What is closest to the PS5

- **Power from activity, through the model, never measured at run time.** On the PS5 the budget
  is checked against modelled power, so the clock is a function of the work (deterministic).
  Here M-P is that model, fitted on this chip; since every BC-250 is the same chip, its
  coefficients play the reference chip's part. `Power[1]` is used only to build and check the
  model, as the plan says (`research/bc250-ps5-power-model.md`, section 5).
- **On the die, below the title.** The PS5's policy runs in the SoC's firmware. Ariel cannot
  change the PMFW; the lowest layer it owns is the kernel driver, the one owner of the SMU
  mailbox. A user-space daemon would be one layer more.
- **Temperature only as a backstop** (the PS5 has a thermal shutdown), never as an input.
- **The title never sees or sets the clock.** A fixed clock stays as the dev-kit form (the PS5's
  locked profiles), for the test plans.

Known deviations, said up front: the voltage stays fixed (S10 comes after); the budget covers the
GFX rail only, not the CPU (no SmartShift: the CPU keeps its own governor); the activity counters
are the GPU's shared perf counters, not dedicated hardware, so a title that programs them disturbs
the model (handled by a backstop, option 5); the hardware's own drop under load (D-ACT) stays, as
it is deterministic from activity.

## Options

### 1. Where the policy runs

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A kernel patch to amdgpu** (the next free patch number in `os/br2-external/patches/linux/`; 0003 is taken by title D): a delayed work in `cyan_skillfish_ppt.c` that each period reads the counters by CPU register reads, computes the clock and, when it changes, commits it through the same `od_edit_dpm_table` path under `adev->pm.mutex`. A read-write debugfs file selects the mode (option 6) | The lowest layer Ariel owns, the place the PS5's firmware stands; no GPU work and no ring submission (the title's ring is untouched); no process to die or be killed; the SMU reached only through the driver | The counters programmed and read from the CPU (MMIO, `grbm_idx_mutex`) were never tried on this board: a new board test before anything else (step 1). Whether a CPU write can latch the SQ / GL2C counters (`CP_PERFMON_CNTL` `PERFMON_SAMPLE_ENABLE`; today's path is `EVENT_WRITE PERFCOUNTER_SAMPLE` + `COPY_DATA` from an IB) is not known (H). The per-SE / per-GL2C reads set `GRBM_GFX_INDEX`, which a title's IB may also set: `grbm_idx_mutex` serialises CPU users only, so step 1's design must show the race cannot corrupt either side. The policy writes the same `cyan_skillfish_user_settings` as the sysfs `vc` (a sysfs write in `policy` mode is overwritten; `fixed` covers the test plans). The coefficients live in the kernel; a larger patch to carry |
| B | A user-space service under PID 1, built from `pc_sample` (counters by IB on its own context, every 10 ms) writing `pp_od_clk_voltage` | Its parts exist and were run on the board; easy to change | One layer more; 100 IB submits a second on GFX ring 0 beside the title, and **blind inside a long dispatch** (S7 run 0b, branch B: no `pc_sample` sample landed inside any load repetition); a process the system must keep alive; the clock written through sysfs text |
| C | Keep the fixed boot clock (1000 or another), no policy | Nothing new | Not the PS5's model; the measured loads run at half the clock they could |

### 2. The input

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Modelled power: M-P on the period's activity** (`a_i` = the counters' increments over the GRBM `COUNT` increment, summed as in the fit) | The PS5's form; deterministic: the same work gets the same clock on every board and at every temperature | M-P's error (up to 1.4 % on the matrix, +3-6 % high on the launcher) is the policy's error; title D's menu not judged yet (V2) |
| B | Measured power: `Power[1]` from `pm_metrics` in a feedback loop | No model error | Not the PS5's form; depends on the board and the temperature (`P1` +1 % at +4.25 C, soaked); the read steps by 0.72 W (`docs/BOARD-FACTS/machine-and-clock.md`); each fetch closes part of the firmware's `Average` window (H2, run 10: GROWS, `research/bc250-power-telemetry-reading.md`); a firmware transfer each period |

### 3. The period

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **10 ms** | The period `pc_sample` ran at on the board; a ramp up to 2000 (22.5-22.9 ms) lasts 2.3 periods (touches three), a step down lands within one | About 100 sets of register reads a second (the cost measured in step 1) |
| B | 1 ms | Faster reaction to a heavy burst | Below the up ramp by a factor of 5-23: a request every period during a ramp; ten times the reads |
| C | 100 ms | Lowest cost | A heavy burst runs up to 100 ms above the budget before the clock falls |

### 4. The choice in each period

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **M-P solved for the clock**: `f_max = (B - p0) / (c0 + sum c_i a_i)` with B = 93 W and the period's `a_i`, capped to 1000-2000, **floored to a 25 MHz grid**; a request sent only when the grid value changes. The comparison is against the model's value with no margin | Closed form, no search, deterministic; the grid is coarser than the unresolved 3-4 MHz and costs at most 25 MHz (1.25-2.5 %); no SMU message while the work is steady | The grid step is Ariel's choice (no source fixes it); with no margin the measured `P1` may exceed 93 W by the model's error (about 1.3 W at 93 W) |
| B | The same with a margin of M-P's `r_max` (1.43 %): B' = 93 / 1.0143 | The measured mean stays at or under 93 W on the matrix | Not the PS5's form (there the model defines the budget); about 1.3 W of budget left unused |
| C | Fixed steps (1000 / 1500 / 2000 only) | Three states, all measured in S7 | Up to 500 MHz lost; larger jumps |

### 5. The backstops (each latches the safe clock, 1000 MHz, and logs one kernel line)

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Three, each a latch until the next boot**: (1) `GfxTemperature` at or above 85 C (the cutoff every test used since 2026-11-06; S7's hottest read 74.75 C), read once a second; (2) a select register read back different from the policy's (another writer, e.g. a title, owns the counters); (3) `ThrottlerStatus` other than 0 (every S7 read was 0) | No temperature in the normal path; no recovery threshold to invent; a disturbed model is never trusted | A latch ends the session at 1000 MHz until a reboot |
| B | The same with a recovery (back to the policy below a lower temperature) | No reboot needed | The recovery threshold and its hysteresis have no source; a loop at the edge would move the clock with the temperature, the opposite of the model |

### 6. The modes

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Three modes in the debugfs file**: `policy`, `observe` (computes and logs the clock it would choose, sets nothing) and `fixed` (the policy off; `gpu-clock-set` and the test plans set the clock as today). The boot stays `fixed` at 1000 MHz until step 4 passes; then the init writes `policy` | The dev-kit form kept; every existing plan still runs; nothing changes the normal boot before the judgement | A file of Ariel's own in debugfs |
| B | The policy always on, a module parameter to disable it | Simpler | The test plans that fix a clock fight it; the normal boot changes before the judgement |

## Safety of the board runs

- The envelope stays: 1000-2000 MHz, 1000 mV, one run at a time, the kernel log read after each;
  a ring timeout, a GPU reset or an SMU error ends the sequence (`docs/DECISIONS.md` 2026-11-26).
- Step 1 writes the perf-counter registers from the CPU for the first time. The same registers were
  written from IBs in S7 runs 0a-6 with no kernel error, but a CPU write path is new. As proposed,
  its first run was the author's, with the author present; **as approved (2026-12-09) it runs
  unattended**: a GPU hang is recovered by the author's smart plug (a power cycle boots the
  pendrive's image again). Not covered by the plug: a kernel that does not boot. `ariel-update`
  keeps no previous image (`os/br2-external/board/arielos/rootfs-overlay/usr/bin/ariel-update`,
  header: "There is no fallback to the previous version after a swap"), so that case needs someone
  at the board (the BIOS's NVMe entry, or the pendrive rewritten). Accepted by the author, with
  two limits on step 1's patch: nothing of it runs at boot (in `fixed`, the boot's mode, no work
  is queued and no register written until the mode is changed through debugfs), and the image
  passes `os/build.sh test` (QEMU + OVMF boots it; QEMU has no gfx1013, so this proves the boot
  path, not the patched driver on the chip).
- Never written: `CONTEXT_CONTROL`, any `SET_SH_REG`, `COMPUTE_PERFCOUNT_ENABLE`,
  `SPI_CONFIG_CNTL` (the instruments' list, `tests/perf/README/pc-sample.md`).
- The clock write is the existing `od_edit_dpm_table` path, the same two messages the boot sends.

## Steps and checks (each step with its own pre-registered design before its runs)

1. **The counters from the CPU** (the new patch, `observe` only, no clock write): program the
   selects and read `COUNT`, `INSTS_VALU`, `INSTS_LDS`, `INSTS_EXP` and `REQ` by register reads.
   Judged against `pc_sample` on S7's loads at 1000 and 2000 (the same increments per cycle within
   a tolerance derived from S7's K-a / K-c'); the control: a wrong select changes the count. The
   reads' CPU cost measured. GFXOFF checked (H above).
   **Its design** (2026-12-09, review PASS on the second pass): `research/bc250-power-policy/step1-design.md`,
   patch 0004. Two departures from the wording above, both judged sound by the review: the rates
   under load are compared with S7's in-IB slopes and K-b's exact total, not with live `pc_sample`
   samples (S7 ran branch B: no `pc_sample` sample landed inside a load dispatch); and the
   tolerances are derived from the dev terms of S7's slopes, since K-b' and K-c' had none.
2. **`observe` on the matrix and the launcher**: the clock the policy would choose and its modelled
   `P1` beside the measured `P1` (`pm_metrics`, read by the test, not the policy), at the fixed
   clocks S7 ran. Judged: the modelled `P1` within M-P's `tol_val` of the measured.
3. **`policy` on the matrix loads and the launcher** (gw): the clock follows the model, the mean
   `P1` within the budget plus the model's error, no request oscillation on a steady load; the
   control: a budget of 70 W on L1 must hold a clock under 2000 (M-P at L1's activity: about 1500 MHz).
4. **`policy` on title D's menu** (needs run 5's conditions: title D's hang fix, the fresh
   `ariel-run`, the board-side path): V2 judged first, then the policy. After a pass, the init
   writes `policy` at boot (`gpu-clock-set`'s ceiling no longer the normal clock), documented in
   `os/README/hardware.md` and `docs/PS5-ALIGNMENT.md`.

## To decide

1. Where: **1A** (a kernel patch, a delayed work in `cyan_skillfish_ppt.c`), 1B (a user-space
   service from `pc_sample`) or 1C (no policy).
2. The input: **2A** (M-P on the period's activity) or 2B (measured `Power[1]`).
3. The period: **3A** (10 ms), 3B (1 ms) or 3C (100 ms).
4. The choice: **4A** (M-P solved for the clock, a 25 MHz grid floored, no margin), 4B (a margin of
   M-P's `r_max`) or 4C (1000 / 1500 / 2000 only).
5. The backstops: **5A** (85 C, a foreign select, a throttler bit; each latches 1000 MHz until the
   next boot) or 5B (with a recovery).
6. The modes: **6A** (`policy` / `observe` / `fixed`, the boot `fixed` at 1000 until step 4 passes)
   or 6B (always on).
7. May step 1's first run (CPU writes of the perf-counter registers) run with the author present,
   and the later steps' runs unattended inside the envelope? **Recommended: yes.**
   **Answer (2026-12-09): every run unattended, step 1's first included**, the author's smart
   plug resetting the board after a hang; the boot risk accepted ("Safety of the board runs").

## Amendment 1 (2026-12-09, after step 1's run P): the counters' start

Run P (`research/bc250-power-policy/step1-results.md`) ended **CPU CANNOT SAMPLE**. GRBM `COUNT`
counts and latches by CPU writes alone. SQ and GL2C read 0 from the CPU path, even under L3. No
source shows a CPU-only way to start or latch them: on the GFX ring drivers always pair the register with
`EVENT_WRITE PERFCOUNTER_START` / `PERFCOUNTER_SAMPLE` and read with `COPY_DATA`, and the kernel
never emits those events (`research/bc250-power-policy/step1-amendment-1.md`, section 1, with
the sources). 1A's "no GPU work and no ring submission" cannot stand as written. A kernel IB on
the GFX ring through a scheduler entity has a precedent in the kernel (the cleaner-shader job,
`amdgpu_gfx.c:1472-1522`).

8. How the policy gets SQ and GL2C:
   - **8A (recommended)**: one kernel IB at `observe` / `policy` entry (S7's begin span as run on
     the board, `PERFCOUNTER_START` included), then the CPU samples of 0004 each period. Nothing on the ring during
     play, and not blind inside a long dispatch, **if** the CPU sample latches SQ and GL2C once
     they are started. That part is not determinable from source: a probe run (P2) decides it.
     If P2 fails, the question returns here with 8B-8D.
   - 8B: a kernel IB every period (S7's proven start / sample / `COPY_DATA` sequence). It costs
     100 IBs a second on the title's ring and is blind inside a long dispatch, like 1B.
   - 8C: option 1B.
   - 8D: option 2B (measured `Power[1]`), not the PS5's form.
   - Not proposed: `SQ_PERFCOUNTER_CTRL2.FORCE_EN` by MMIO. Its meaning is undocumented; it would
     be tried only with the author at the board.

**Run P2 (2026-12-10)**: the entry IB ran (no hang), but SQ was latched only by the first CPU
sample, and GL2C never gave a value (`research/bc250-power-policy/step1-results.md`, "Run P2").
8A fails as pre-registered, and item 8 is open again: 8B, 8C or 8D. P2 also measured what 8B's
blindness costs: under L3 the entry IB signalled 135 ms after its submission, queued behind the
load's dispatch.
   - **8E (approved 2026-12-10)**: the research note `research/bc250-power-policy/counter-paths-research.md`
     ranks the KIQ first. The KIQ is the kernel's own MEC queue, apart from the GFX ring. Each
     sample becomes one KIQ submission that writes `CP_PERFMON_CNTL` 0x401 (V1), or that sends
     the SAMPLE event and then writes 0x401 (V2). The reads stay CPU MMIO. Run P3 decides it
     (amendment 2). If it fails, the note's RLC SPM path or KIQ reads come back here.

**Run P3 (2026-12-10)**: the KIQ path is fast under a GFX load (4-6.5 us), but a KIQ write of 0x401
does not make CPU MMIO reads see SQ or GL2C (`step1-results.md`, "Run P3"). 8E's next form is the
author's: V2 (the SAMPLE event on the KIQ), step 1b (the counters read by the CP, `COPY_DATA` from
PERF on the KIQ), or the research note's RLC SPM.

**Step 1b (approved 2026-12-10, the author: "Prossiga com a recomendação")**: each sample is one KIQ
submission that writes 0x401 and then copies every counter the period reads into 0004's buffer
(`COPY_DATA` from PERF, the index written by the CP), as S7's board-proven in-IB sample did on the
GFX ring. The CPU reads only memory. Run P4 decides it (`research/bc250-power-policy/step1-amendment-3.md`).

**Run P4 (2026-12-10)**: the CP's copies on the KIQ give exactly the CPU's MMIO words: SQ and GL2C do not
count after a 0x401 write from any path, while the CP's index writes take (`step1-results.md`, "Run P4").
What still differs from S7's proven sample is the SAMPLE event, the engine (ME vs the KIQ's MEC) and
the 0x401 write's packet form. 8E's next form is the author's:
V2 (the SAMPLE event in the KIQ submission) or the research note's RLC SPM.

**V2 (approved 2026-12-10, the author: "Prossiga com a recomendação")**: the KIQ submission sends
`EVENT_WRITE PERFCOUNTER_SAMPLE` before the 0x401 write, completing S7's sample on the KIQ. Run P5
decides it, with the author at the board, since the kernel never sends that packet on the KIQ
(`research/bc250-power-policy/step1-amendment-4.md`).

**Run P5 (2026-12-11)**: the KIQ took the event (559 submissions, no hang, 33-40 us each), but
the counters read exactly as in P4: SQ constant, GL2C 0, verdict CP CANNOT SAMPLE. Difference 1
(the event) is ruled out on the MEC. The engine (the GFX ring's ME, option 8B), the
`SET_UCONFIG_REG` + CAM write form, and RLC SPM go back to the author
(`research/bc250-power-policy/step1-results.md`, "Run P5").

**8B (approved 2026-12-11, the author: "Prossiga com a recomendação (a)")**: S7's exact sample in
a kernel GFX-ring IB every period (`research/bc250-power-policy/step1-amendment-5.md`). **Run P6
(2026-12-11)**: no hang; SQ and GL2C latch under load and read 0 at idle; the gate for run M
passed. A sample queued behind a long dispatch waits for it (up to 359 ms under L3), so
amendment 6 sets run M's windows from the measured latencies
(`research/bc250-power-policy/step1-results.md`, "Run P6").
