# The PS5's clock model on the BC-250: the investigation (opened 2026-11-26)

The `power` track's research document (`docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks"). Question: can
ArielOS set the GPU clock the way the PS5 does (a fixed power budget, the frequency chosen by the
system from the workload's activity, the same on every board), and what does it take? What is
learned is written here, step by step; facts already recorded elsewhere are linked, not copied.

Earlier work this builds on:

- `research/bc250-power-management.md`: the SMU's messages, the mailbox, the metrics layout, the
  read-only mailbox tool (`tools/smu_mailbox_read.py`, never run).
- `research/bc250-gpu-clock-plan.md`: track A (a known fixed clock, done) and track B (B3-B6),
  which this document replaces and extends.
- `sdk/PROPOSAL-gpu-clock.md`: the image's fixed state at boot (approved 2026-11-13, in effect).
- `docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock": what the board measured.

## 1. The author's decisions (2026-11-26)

| # | Decision | Words |
|---|---|---|
| 1 | The work gets its own track, `power` (`D:\BC-250\Project Ariel-power`, branch `power`); everything learned is documented | "Documente tudo e vamos fazer esse trabalho em uma nova trilha dedicada" |
| 2 | **Board tests between 1000 and 2000 MHz are allowed** without the author at the board: the last 2000 MHz run went well (run `p4` of the title D track) and the board is on a smart plug, so it can be power-cycled if it hangs | "Os teste estão liberados entre 1000 e 2000 MHz ... a placa está conectada em uma tomada inteligente e pode ser desligada/reiniciada se travar" |
| 3 | The goal is a lasting solution, not a quick one; lower abstraction, kernel changes and bolder (safe) routes are in scope, since every BC-250 is the same chip | the author's message opening the track |

What stays as before (not changed by decision 2):

- **The voltage is the board's own 1000 mV** at every clock (`docs/DECISIONS.md`, 2026-11-06 and
  2026-11-13). No other voltage, no curve, no undervolt, unless the author decides otherwise in a
  proposal.
- **One board run at a time**, the kernel log read after each; a ring timeout, a GPU reset or an
  SMU error ends the sequence until understood (`docs/SESSION-CONTROL.md`, section 7). The author
  is told before a run and power-cycles the board through its smart plug if it hangs (the
  board boots ArielOS by itself, `docs/BOARD-FACTS/sound-titles-image.md`).
- **No user-space write to the SMU's mailbox while the driver runs** (the community's route,
  `research/bc250-power-management.md`, "The race that remains"). A firmware message outside the
  kernel's own set is sent only by a reviewed kernel patch, through the driver's lock.
- The rule "PS without export" and the CONTEXT_CONTROL shadow freeze stay as they are (the plans
  here do not need them).

## 2. The PS5's model, and what the BC-250 lacks

How the PS5 does it (Sony's public description: M. Cerny, "The Road to PS5", 2020; Sony's
statement quoted by Igor's Lab, "the clock rates of PS5 are fully automatic set"; press, level 3,
not yet in `docs/PS5-ALIGNMENT.md`'s evidence table):

1. **A fixed power budget** for the whole APU; CPU (up to 3.5 GHz) and GPU (up to 2.23 GHz)
   clocks move so the total stays inside it.
2. **Power is estimated from activity, not measured, and not from temperature.** The SoC reads
   activity counters and applies the model of a reference chip, so every console runs the same
   work at the same clock (deterministic).
3. **AMD SmartShift** moves unused CPU budget to the GPU.
4. A few percent of clock saves a large share of power (Cerny: about 10 % of power for a couple
   of percent of frequency, with voltage scaling), so worst-case dips are small.
5. **The title never sets the clock.** Dev kits offer locked profiles for optimization.

What the BC-250 lacks for the same model, the two pillars of this track:

| Pillar | What is missing | Why it is needed |
|---|---|---|
| **P1, a clock reading** | No sensor reads the GPU clock: `pp_dpm_sclk`, `freq1_input`, `gpu_metrics` `current_gfxclk` all read 2-100 MHz; `average_gfxclk_frequency` reads about half (B, `docs/BOARD-FACTS/machine-and-clock.md`) | Every claim about the clock in effect needs the ALU calibration kernel now; a policy must see what it set and how fast it took effect |
| **P2, a power model from activity** | No activity-to-power table exists for this chip; the per-rail powers the firmware reports are not exported (`Power[1]` = `VDDCR_GFX`), the exported ones wrap at 65.535 W (K, `research/bc250-power-management.md`, "The metrics layout") | It is the PS5's input: the budget is checked against modelled power |

Two differences that stay, said up front:

- **Voltage.** The PS5 scales voltage with frequency (DVFS); here the voltage is fixed at 1000
  mV (section 1). At a fixed voltage, dynamic power is roughly proportional to frequency times
  activity, so the budget buys less clock than on the PS5. The model is built at 1000 mV only.
- **Where the policy runs.** On the PS5 it is on the die (firmware). Ariel cannot change the
  PMFW; the lowest layer it owns is the kernel driver (`cyan_skillfish_ppt.c`). A user-space
  daemon would be one layer more.

## 3. What is already known (numbers, with their runs)

| Fact | Source |
|---|---|
| The image writes `vc 0 1000 1000` + `c` at boot; 1000 and 2000 MHz both judged within 1 % by the calibration kernel, back and forth, `OD_VDDC` 993 mV throughout | run `p4`, 2026-11-26, `docs/BOARD-FACTS/machine-and-clock.md` |
| Calibration: ALU kernel R = 18181.4 us at 1000 MHz, 9177.2 us at 2000 (R / 2 + 0.95 %) | same |
| Title D's menu: GPU time a frame p50 42.5 ms at 1000 MHz, 21.4 ms at 2000 (0.50x): bound by the clock | runs `p3` / `p4` |
| Bazzite under `auto`: 78-84 W in the fast state, 56-58 W slow; ALU load PPT up to 118 W; edge 64-65 C peak; `throttle_status` 0 | `docs/BOARD-FACTS/machine-and-clock.md` |
| The kernel's clock request is `RequestGfxclk` (0x0E) then `ForceGfxVid`; the firmware lists `GetGfxFrequency` (0x37), `QueryGfxclk` (0x0F), `GetGfxVid` (0x38), `ForceGfxFreq` (0x39) unused by the kernel | K, `research/bc250-power-management.md` |
| The image's kernel is 6.18.62, built by Buildroot; kernel patches go in `BR2_GLOBAL_PATCH_DIR` (`os/br2-external/patches`) | `os/br2-external/configs/arielos_defconfig` |

Not yet known, each one a step below: whether any reading is the clock; how long a clock change
takes to take effect and whether the GPU stalls during it; the GFX rail's power against clock and
activity; which performance counters work on gfx1013; the SMU's own thermal and power limits.

## 4. Pillar P1: candidates for a clock reading

Each candidate is judged against the calibration kernel at points the kernel's table does not
name (1000, 1250, 1500, 1750, 2000 MHz, at 1000 mV), with a control: a reading taken while the
request and the clock in effect differ must follow the clock, not the request
(`research/bc250-power-management.md`, review: "Two points do not prove a sensor").

| # | Candidate | How it would read | To verify first (offline) | Risk |
|---|---|---|---|---|
| C1 | **A shader that reads two counters**: `s_memtime` (a 64-bit counter of the GPU's own clock, if it is that on gfx10) and `s_memrealtime` (a fixed-rate real-time counter) at the start and the end of a timed loop; the ratio of the two deltas times the real-time rate is the clock | GPU work, a few instructions; no firmware, no mailbox | S1 (section 8): both 64-bit and present on gfx1013; `s_memrealtime` constant-rate, its frequency unstated; which clock `s_memtime` counts is stated by no source; S3 decides | low: an ordinary compute dispatch |
| C2 | **A GPU counter of busy cycles against the CP's timestamp**: the GRBM's `GUI_ACTIVE` performance counter ("GPU active cycles" in RADV; that it counts the shader clock is unproven, section 9); the CP writes a timestamp at a fixed rate (the 100 MHz counter of `gpu_counter_freq`) | PM4 in Ariel's own command buffer: counter select, start, stop, copy | S2 (section 9): GRBM `GUI_ACTIVE` exists and a user IB may program it; that it counts the shader clock is only RADV's label; S3 decides | medium: perf counter registers never written by Ariel; one at a time |
| C3 | **The firmware's own answer**, `GetGfxFrequency` (0x37) and `QueryGfxclk` (0x0F), through a kernel patch that maps them in `cyan_skillfish_message_map` and fills hwmon `freq1_input` | sysfs read | the argument format (R only: argument 0, `cyan-skillfish-governor` `34cea69`); the patch's form (a proposal) | medium: firmware messages the kernel never sent; through the driver's lock |
| C4 | The calibration kernel itself (the reference) | the ALU kernel's time against R | none | none |

Expected outcome: C1 or C2 becomes the sensor (independent of the firmware, deterministic), C3 a
cross-check and the reading a policy in the kernel can use without GPU work. The measurement of
**the clock change's latency** (how long from `c` to the new clock, and whether work in flight
stalls) uses whichever of C1 / C2 passes, sampled in a loop across the change.

## 5. Pillar P2: the power model

### Inputs: activity

The PS5 reads activity on the die. The BC-250's equivalents are the GPU's performance counters,
read by the system:

- SQ counters (waves, instructions by kind: VALU, SALU, VMEM, LDS, export; busy cycles);
- GRBM / RLC busy (`GUI_ACTIVE`, the same bit `oberon-governor` samples from `GRBM_STATUS`);
- the memory side (GL2C / TCP requests: traffic to VRAM).

Which counters gfx1013 has, how they are selected and read, and whether they can be sampled while
a title runs without disturbing it: an offline survey first (Mesa `ac_perfcounter.c` gfx10 block
table, kernel `gc_10_1_0` headers), then a board check per counter with a control (a workload that
must move it and one that must not).

### Output: measured power, for calibration only

- The GFX rail's power (`Power[1]`, `VDDCR_GFX`) and the socket power (`CurrentSocketPower`) are in
  the firmware's metrics table at full width (K); the driver exports only part of it, wrapped to
  16 bits in `gpu_metrics`. A kernel patch (a proposal) exports the whole table, with
  `SampleStartTime`, `SampleStopTime` and `Accnt`, so each sample's window is known
  (hypothesis H2, `research/bc250-power-management.md`).
- hwmon `power1_input` (socket, instant) is usable now, coarse on 6.18 (whole watts plus up to
  0.744 W, K).
- Sanity of each power field is checked before use: idle against load, a known load against its
  repeat (`tools/smu_metrics_check.py` holds the read-only checks W and A).

Measured power is used **only to build and check the model**, never by the policy itself: the
PS5's policy runs on modelled power so that every board behaves the same.

### The model

A first form to fit, refined by what the data shows:

```
P_gfx(f, a) = P_static + f * sum_i( c_i * a_i )      at 1000 mV
```

with `f` the clock and `a_i` the activity rates (per cycle). Built from a characterization
matrix: a microbenchmark set spanning the activity space (ALU, memory streaming, LDS, raster and
export, mixed, idle), each at five clocks (1000-2000 MHz in 250 MHz steps), power sampled over a
known window. Validated on workloads left out of the fit: title D's menu, the launcher, the
Phase 4 workloads. The tolerance and its derivation are stated with the fit (`CLAUDE.md` rule 7).

### The policy (later; a proposal)

- Every period (a few ms; the clock-change latency of P1 decides the floor), read the activity,
  compute the highest clock in 1000-2000 MHz whose modelled power fits the budget, request it.
- Temperature only as a safety backstop (the PS5 has one too: thermal shutdown), never as the
  normal input. The SMU's own limits are measured, not assumed (U12 of the old plan).
- Where: the kernel driver (`cyan_skillfish_ppt.c`), the lowest layer Ariel owns, against a user
  daemon (one layer more). Decided in the proposal.
- The budget: a number to decide with the author from the characterization (the board's cooling,
  the measured 118 W ALU peak, the 2000 MHz run's temperatures).
- Titles never see the clock (`docs/ROADMAP.md`, console contract); a fixed profile per title stays
  possible as the dev-kit mode.

## 6. The steps

Classes: **off** offline; **ro** board, read only; **gw** board, GPU work or clock writes in
1000-2000 MHz at 1000 mV (allowed unattended since 2026-11-26, one run at a time, the author told
and able to power-cycle); **kp** a kernel patch (proposal first, then build, then a gw run).

| # | Step | Class | Done when |
|---|---|---|---|
| S0 | Open the track, document the decisions and this plan | off | this commit |
| S1 | C1's semantics: what `s_memtime` / `s_memrealtime` count on gfx10, from the ISA document, LLVM and ACO, each with its citation | off | a section here: "counts X at rate Y" with sources, or "not a clock" |
| S2 | The counter survey: gfx1013's GRBM / RLC / SQ / GL2C counters, how RADV selects and reads them, whether a user IB may | off | a table here with sources; the candidate set for C2 and P2 |
| S3 | The clock-sensor test (C1, and C2 if S2 allows): a small compute test, its expected values at each point, its control; built and smoke-tested offline | off, then gw | at 1000 / 1250 / 1500 / 1750 / 2000 MHz the reading within its stated tolerance of the calibration kernel's clock, the control fails as predicted |
| S4 | The clock change's latency, sampled across `c` with the sensor of S3 (design: `research/bc250-power-clock-switch.md`) | off, then gw | the latency and whether in-flight work stalls, both with numbers |
| S5 | Proposal: the kernel patch for reading (C3 messages, the full metrics table), its sysfs form | off | `sdk/PROPOSAL-power-telemetry.md`, the author's answer |
| S6 | The patch built into the image; C3 judged against S3's sensor; the full table's powers checked for sanity (design: `research/bc250-power-telemetry-reading.md`) | kp, gw | C3's verdict; the rail powers sane or not, with data |
| S7 | The characterization matrix: microbenchmarks x clocks, activity counters and power per run; since S3b, each point cold and hot (the load-dependent clock drop against the temperature) | gw | the dataset in `private/power/`, conclusions and statistics here |
| S8 | The model's fit and its validation on held-out workloads | off | the model, its error, the tolerance's derivation |
| S9 | Proposal: the policy (budget, period, place, backstop), then its implementation and test | off, kp, gw | the author's answer; the policy judged on title D's menu |

S1 and S2 are independent and can run in parallel (different sources, no board). S3 needs S1.
Nothing here lands on `main` before its review gate (`docs/SESSION-CONTROL.md`, section 5).

## 7. Open questions for the author (not blocking S1-S4)

1. The power budget: what the board's cooling is expected to sustain (the author's own setup;
   the S7 data will propose a number).
2. Whether the policy may ever choose clocks above 2000 MHz (the community reports 2230 at 1060
   mV, which needs another voltage): out of scope unless the author opens it.

## 8. S1: what `s_memtime` and `s_memrealtime` count on gfx10 (offline, 2026-11-26)

Sources: AMD "RDNA 1.0 Instruction Set Architecture Reference Guide" (25 September 2020; amd.com
now redirects, read from the Wayback Machine copy of
`developer.amd.com/wp-content/resources/RDNA_Shader_ISA.pdf`), cited as [ISA] with its section;
LLVM `llvmorg-22.1.8` (`llvm/lib/Target/AMDGPU/`, `llvm/docs/LangRef.rst`); Mesa 26.2.6
(`src/amd/`); Linux master `25faec9ce61c` (fetched 2026-11-26, `drivers/gpu/drm/amd/`).

| Question | `s_memtime` | `s_memrealtime` |
|---|---|---|
| What it reads | "a 64-bit clock counter" into SDST, SDST+1; the clock is not named [ISA 7.2.3]; opcode table: "Return current 64-bit timestamp" (SMEM opcode 36) | "a 64-bit 'real time-counter' ... from a clock for which the frequency is constant (not affected by power modes or core clock frequency changes)" [ISA 7.2.4]; opcode table: "Return current 64-bit RTC" (opcode 37) |
| Rate | **no source states it** | constant; **its frequency is stated by no source** |
| Width | 64 bits, result `SReg_64` (LLVM `SMInstructions.td:204-206`) | same |
| Path | scalar memory: counted in LGKM_CNT like a two-dword load [ISA 4.4, LGKM_CNT; 7.3]; LLVM marks it an SMEM access (`SIInsertWaitcnts.cpp:2754-2758`), so the result needs `s_waitcnt lgkmcnt(0)` | same |
| On gfx10.1 / gfx1013 | yes: SMEM 0x024 (`SMInstructions.td:1272`), `FeatureSMemTimeInst` in `FeatureGFX10` (`AMDGPU.td:1631`), gfx1013 = `FeatureISAVersion10_1_3` (`GCNProcessors.td:229`); Mesa: "GFX6-GFX10", gone on gfx11 (`compiler/aco_opcodes.py:863`) | yes: SMEM 0x025 (`SMInstructions.td:1271`), `FeatureSMemRealTime` in `FeatureGFX10` (`AMDGPU.td:1622`) |
| What compilers map to it | LLVM `llvm.readcyclecounter` (`SMInstructions.td:1095-1099`), which LangRef calls only a "cycle counter ... or similar" (`LangRef.rst:15120`); ACO: `shader_clock` at subgroup scope below GFX10_3 (`compiler/instruction_selection/aco_select_nir_intrinsics.cpp:4765-4789`) | LLVM `llvm.readsteadycounter` (`SMInstructions.td:1111-1115`), "fixed frequency clock ... frequency implementation defined" (`LangRef.rst:15151`); ACO: `shader_clock` at device scope below GFX11 (same lines) |

Neighbouring facts:

- RADV advertises `shaderSubgroupClock` and `shaderDeviceClock` on gfx10
  (`vulkan/radv_physical_device.c:1203-1204`); no Mesa comment, test or `ac_gpu_info` field gives
  either instruction's rate. Mesa's `clock_crystal_freq` is the kernel's `gpu_counter_freq`
  (`common/ac_gpu_info.c:1205`), used for timestamp queries and not tied to either instruction.
- The kernel's GPU counter on Cyan Skillfish (GC 10.1.3 / 10.1.4) is the SMUIO
  `GOLDEN_TSC_COUNT_UPPER/LOWER` pair, with the comment "The SMUIO TSC clock frequency is 100MHz"
  (`amdgpu/gfx_v10_0.c:7716-7735`). `gpu_counter_freq` = `amdgpu_asic_get_xclk() * 10` kHz
  (`amdgpu/amdgpu_kms.c:974`); `nv_get_xclk()` returns `spll.reference_freq` (`amdgpu/nv.c:312-314`),
  which for this chip comes from the VBIOS `gfx_info` table (`golden_tsc_count_lower_refclk` or
  `rlc_gpu_timer_refclk`, `amdgpu/amdgpu_atomfirmware.c:825-920`). The board reports 100 MHz
  (`docs/BOARD-FACTS/machine-and-clock.md`, Vulkan row). Ariel's `RELEASE_MEM` GPU-clock write
  counts at that `gpu_counter_freq` (`sdk/include/ariel/cmdbuf.h`, `RELEASE_MEM_DATA_GPU_CLOCK`);
  that it is the same SMUIO counter is inferred, not sourced (S3 (a) needs only its rate).

Where the sources are silent (each one decided on the board in S3):

1. **Which clock `s_memtime` counts.** The ISA sets it against the constant-rate `s_memrealtime`,
   so a counter that follows the core clock is the likely reading (inferred), but no source says
   so, nor whether it counts at the shader clock or a multiple or fraction of it.
2. **`s_memrealtime`'s frequency**, and whether it is the kernel's 100 MHz `GOLDEN_TSC`.
   (Measured since: nominally 100 MHz, about 99.81 MHz in real time, S6 amendment 6,
   `docs/BOARD-FACTS/machine-and-clock.md`.)
3. **Whether the counters are global or per shader engine.**
4. **The read latency**: both go through the scalar memory return path; the ISA gives none.

Verdict: C1 stays a candidate, unproven. If `s_memtime` ticks at the shader clock (or a fixed
multiple of it) and `s_memrealtime` at a known constant `f_rt`, then
`f_sclk = f_rt * d(memtime) / d(memrealtime)`, the read latency cancelling over a long window.
Neither condition has a source for gfx1013.

What S3 measures, in one compute dispatch per clock point:

- (a) `f_rt`: `d(memrealtime)` against the CP's 100 MHz counter (`RELEASE_MEM` before and after)
  over the same window; the ratio must be the same at every clock point (a ratio that moved with
  the clock would mean `s_memrealtime` is not constant, against [ISA 7.2.4]).
- (b) `d(memtime) / d(memrealtime)` at 1000, 1250, 1500, 1750 and 2000 MHz against the
  calibration kernel's clock: it must scale with the clock; (a) is the control, flat across the
  same points.
- (c) The noise: the ratio's spread over repeated windows and its dependence on the window
  length, which sets the tolerance.
- (d) Global or per SE: waves on different shader engines compared (the deltas at least, the
  values too if they agree after a common barrier).

## 9. S2: the performance counters of gfx1013 (offline, 2026-11-26)

The survey with every register, event ID and source: `research/bc250-perfcounters-gfx1013.md`.
Conclusions:

- gfx1013 takes Mesa's `GFX10` branch (`common/ac_gpu_info.c:774-775`) and its counter table
  `groups_gfx10` (`common/ac_perfcounter_gfx10.c:787-825`). No perf-counter exception for gfx1013
  in Mesa or the kernel.
- **RADV does not expose `VK_KHR_performance_query` on GFX10** (only GFX10_3 and GFX11,
  `vulkan/radv_physical_device.c:57-65`), so RADV's GFX10 event IDs have no run-time use behind
  them; radeonsi does use the counters on GFX10 (`gallium/drivers/radeonsi/gfx/si_gfx_screen.c:1013`).
  The RADV reference (`CLAUDE.md` rule 5) can compare the programming sequence only, not a RADV
  result; the values are judged by controls on the board.
- **A user IB may program them**: amdgpu parses no gfx10 user IB (`amdgpu/amdgpu_cs.c:1056,
  1086-1098`; `gfx_v10_0.c` defines no `parse_cs`); every register involved is uconfig, written by
  RADV and radeonsi with `SET_UCONFIG_REG`; a privileged write would raise the CP's "Illegal
  register access" (`gfx_v10_0.c:9383`). GFX10's GFX ring needs `RESET_FILTER_CAM` on those writes
  (`common/ac_cmdbuf.h:330-345`). Ariel MUST NOT take RADV's profiling-lock path
  (`AMDGPU_CTX_OP_SET_STABLE_PSTATE`, `vulkan/radv_device.c:1952`): it pins the clock.
- **C2's candidate**: GRBM `GUI_ACTIVE` (0x2) in `GRBM_PERFCOUNTER0_SELECT` (0x36100), read from
  `GRBM_PERFCOUNTER0_LO/HI` (0x34100), against the CP's 100 MHz counter. Kernel `navi10_enum.h:15604`
  and RADV (`vulkan/radv_perfcounter.c:164`) agree on the ID. That it counts the shader clock is
  only RADV's label "GPU active cycles" (`radv_perfcounter.c:232`).
- **P2's candidates**: SQ `WAVES` 0x4, `BUSY_CYCLES` 0x3, `INSTS_VALU` 0x40, `INSTS_SALU` 0x3c,
  `INSTS_SMEM` 0x3d, `INSTS_LDS` 0x3b, `INSTS_TEX` 0x44, `INSTS_EXP` 0x38, `INST_CYCLES_VALU` 0x75
  (kernel and Mesa agree wherever both list one); GRBM busy bits (kernel only); GL2C `REQ` 0x3,
  `HIT` 0x22, `MISS` 0x23 (both agree).
- **Disagreements**: Mesa's GFX101 GL2C memory-request IDs are the kernel's plus 6, and Mesa's TCP
  `REQ` 0x9 / `REQ_MISS` 0x12 are stall counters in the kernel's enum. Neither is used until a
  board check settles it. The RLC block has no event names in any source: not used.

Board checks (the first in S3, the rest before S7), each with a counter that must move and one
that must not:

1. `GUI_ACTIVE` over a fixed CP-timestamp window kept busy by a spin kernel: the count per 100 MHz
   tick must double from 1000 to 2000 MHz; the same window idle must stay near 0. The same run
   says whether `COUNT` (0x0) ticks while idle.
2. Counting with and without `RLC_PERFMON_CLK_CNTL.PERFMON_CLOCK_STATE` = 1, and RADV's
   stop-and-sample against radeonsi's start-and-sample (`never_stop_sq_perf_counters` is set for
   GFX10, `common/ac_gpu_info.c:1044`).
3. SQ: `INSTS_VALU` = waves x the shader's known VALU count; `INSTS_SALU` must not change when
   only VALU instructions are added.
4. GL2C / TCP disputed IDs: a buffer read of known size must move the request counter by the
   expected amount; the candidate stall ID must not scale with it.

Not determined offline: the BC-250's SE, SA and GL2C instance counts (runtime `num_se`,
`num_tcc_blocks`), needed to sum the per-instance counters.

## 10. S3: the clock-sensor test, its design (offline, 2026-11-26)

The step: prove whether `d(s_memtime) / d(s_memrealtime)` (C1) follows the clock in effect.
C2 (`GUI_ACTIVE`) is **not** in S3: a perf-counter write is GPU state Ariel never ran, so it gets
its own run, alone, after S3 (section 9, check 1). The two counter reads are SMEM instructions;
`s_memrealtime` already ran on the board (`tests/compute/hwid.s`); `s_memtime` first ran in S3's
own runs (2026-11-26, results below).

### The parts

| Part | What it does |
|---|---|
| `tests/perf/clk.s` | hand-written GFX10 wave64 (the style of `tests/compute/hwid.s`): per wave `HW_ID1`, then `s_memtime` m0, `s_memrealtime` r0, `s_waitcnt lgkmcnt(0)`, a SALU loop of `loops` iterations, `s_memtime` m1, `s_memrealtime` r1 (the same order, so the read latency cancels in each delta), `s_waitcnt lgkmcnt(0)`; lane 0 writes one record |
| `tests/perf/clk_test.c` | one IB per repetition: records zeroed, the CP's 100 MHz counter (`RELEASE_MEM`, flushed form) c0, the dispatch, `CS_PARTIAL_FLUSH`, c1. Checks every record on the board (written, magic, m1 > m0, r1 > r0, guard) and writes the raw records and c0 / c1 to a CSV; prints a summary. `--check-only` (blob interface, CPU), `--no-dispatch` (control: every record missing) |
| `tests/perf/clk_judge.py` | the verdict, on the PC, from the CSVs of all points (below); its selftest on synthetic runs, with controls, in `make -C tests/perf check` |
| `gpu-clock-set` | the image's own clock writer (`os/.../usr/lib/arielos/gpu-clock-set`) sets each point: the same two writes as the boot. Its ceiling stays 1000 MHz by default; `ARIEL_GPU_CEIL` may raise it for a test run, never above 2000 (the 2026-11-26 envelope); the voltage stays 1000 mV |

### The reference clock: the calibration kernel's slope

At each point P the ALU kernel (`alu_test`, 20 repetitions) runs with `--iters 4096` and `8192`.
Its time is `T = iters * k / f + o`, with `o` a possible fixed part (the 2000 MHz point of run
`p4` read +0.95 % from R / 2: either `o` of about 170 us or a clock of about 1981 MHz; the data of
`p4` cannot tell them apart). The slope `s_P = (T8192 - T4096) / 4096` has no `o`, so
`f_cal(P) = 1000 MHz * s_1000 / s_P`, anchored on the 1000 MHz point (the boot's own state,
judged within 1 % of R by `p4`). Assumed, and contradicted by the runs (below): the kernel's per-iteration time is clock-bound (no
memory access in its loop, `tests/perf/README/alu-aco-llvm.md`).

### What is judged (`clk_judge.py`)

Per point: `q_P` = the median over repetitions of the median over waves of `dm / dr` (long
window); `a_P = (dr_long - dr_short) / (dc_long - dc_short)`, the slope of the real-time counter
against the CP's counter over two window lengths (cancels the dispatch's own overhead).

| # | Check | Passes when |
|---|---|---|
| (a) | `f_rt` constant | every `a_P` within `tol_a` of their mean |
| (b) | `q` follows the clock | `(q_P / q_1000) / (f_cal(P) / 1000)` within `tol_P` of 1 at every point |
| (c) | the tolerance, from the data | `dev(x)` = the largest relative deviation of a repetition from its median. `tol_P = dev(q_P) + dev(q_1000) + dev(s_P) + dev(s_1000)`, with `dev(s) = (T8192 dev(T8192) + T4096 dev(T4096)) / (T8192 - T4096)`, the worst-case bound of a difference: no factor chosen by hand. The short window's `q` against the long one's is reported (the read latency's bias). The test is **inconclusive (FAIL)** if `tol_P` is not below half of `abs(f_req(P) / f_req(nearest other point) - 1)` (at 1750 against 2000: 12.5 %, so 6.25 %; a tie takes the smaller gap) |
| (d) | global or per SE | each SE's `q_P` (from `HW_ID1.SE_ID`) within `tol_P` of the global one; reported too: whether `m - q * r` agrees across SEs (one counter pair for the chip, or one per SE) |

Controls, each computed from the same data and each MUST fail, or the verdict is FAIL:

1. **A counter that does not follow the clock**: (b) judged with `f_cal(P)` replaced by 1000 MHz
   at every point (what a constant-rate counter would show) must fail at every point but 1000.
2. **Discrimination**: (b) judged against the nearest other point's `f_cal` must fail at every
   point.
3. **(a) sees a clock-following counter**: (a) with `s_memtime` in place of `s_memrealtime`
   (`dm` against the CP's counter) must fail, computed within each SE (`dm` over that SE's waves,
   so per-SE counters with different offsets do not mask it) and failing for every SE.

Reported, not judged: `f_rt = a * 100 MHz`, the sensor's absolute clock `f_rt * q` against the
request and against `f_cal` (whether a 2000 MHz request gives 2000 or about 1981 MHz), and
whether r0 / r1 fall between c0 and c1 (whether `s_memrealtime` is the CP's counter itself).

### The runs (gw, one point per run, the kernel log read between runs)

Order 1000, 2000, 1250, 1750, 1500, then 1000 again (not monotonic, so a drift with temperature
does not look like the clock). Each run: set the point, `OD_VDDC` read back, the two calibration
cases, the two sensor cases. The last run leaves the board at 1000 MHz, the boot's state.

### The results (gw, 2026-11-26): VERDICT FAIL (b)

Six runs, one point each, in the order above (`20261126-153125` with the three sensor checks,
`-153456`, `-153527`, `-153553`, `-153618`, `-153645`; the CSVs and the judge's output in
`private/power/s3-20261126/`, `judge.txt`). Every case exit 0; every record correct, guard intact;
the no-dispatch control saw 192 of 192 records missing; `clk-one` (s_memtime's first run) one
correct record. `OD_VDDC` read back 993 mV at every point. Edge temperature: at most 65 C in `alu_test`'s own telemetry during the calibration
(`calib-2000-8192.log`, `[summary] ... edge max 65.0 C`); at most 59 C in the runner's
`.sensors.pre` / `.post` snapshots.
Kernel log: nothing in any GPU case; each `set-P` left 9 lines `Unsupported clock type`, from the
script's 3 reads of `pp_od_clk_voltage`: the read path (`amdgpu_pm.c` v6.18
`amdgpu_get_pp_od_clk_voltage`, 6 OD types per read) asks `cyan_skillfish_print_clk_levels` for
`OD_MCLK`, `OD_VDDGFX_OFFSET` and `OD_CCLK`, which hit its `default: dev_warn` (3 per read), not
an SMU message. No ring timeout, no reset.

| Point | f_cal | q (long) | f_est | (q/q_1000) / (f_cal/1000) - 1 | tol_P | (b) |
|---|---|---|---|---|---|---|
| 1000 | 1000.00 | 10.153673 | 1015.37 | +0.00000 | 0.00170 | PASS |
| 2000 | 1982.52 | 20.219955 | 2022.00 | +0.00447 | 0.00150 | FAIL |
| 1250 | 1247.52 | 12.685346 | 1268.53 | +0.00146 | 0.00172 | PASS |
| 1750 | 1738.59 | 17.717424 | 1771.74 | +0.00365 | 0.00159 | FAIL |
| 1500 | 1494.07 | 15.213448 | 1521.34 | +0.00284 | 0.00161 | FAIL |
| 1000b | 999.59 | 10.153850 | 1015.38 | +0.00043 | 0.00165 | PASS |

(a) PASS: `a` = 0.999998 at every point (`f_rt` = 100.000 MHz). (d) PASS: both SEs (0, 1; 960
waves each) agree with the global `q` to 1e-5; `m - q r` agrees across SEs to a few ticks: one
counter pair for the chip, as far as two SEs show. Controls 1, 2 and 3 failed as required. Not
inconclusive: every `tol_P` (0.0015-0.0017) is far below half the gap (0.0625-0.1). The 1000b
point repeats 1000 to 4e-4 in (b) and 2e-5 in `q`: no drift with temperature or time.

**What fails is the agreement of two clock-following measures, not the sensor's clock-following.**
Reported, not judged (`clk_judge.py`'s reported lines):

- `s_memtime` counts **21.00000 ticks per iteration of the SALU loop** (3 instructions) at all six
  points, while the loop's real time per iteration scales from 20.682 ns (1000) to 10.386 ns
  (2000). The counter and the clock that runs this SALU loop are the same clock: C1 counts the
  clock in effect for the sensor's own light work. Rule 2 ("undocumented behaviour is observed"):
  that the loop costs 21 cycles, so that one tick is one shader clock, is inferred from the
  integer, not from a source; `f_est = f_rt q` is the absolute clock under that inference.
- The calibration kernel (4096 workgroups of FMA, the whole GPU busy) scales less: 1982.5 / 1000
  from 1000 to 2000 MHz, against 1991.4 for the SALU loop. Its slope cancels a fixed part `o`,
  so `p4`'s +0.95 % at 2000 MHz is **not** `o`: it is in the per-iteration time. Either the clock
  in effect under the full load is lower than under the light one (the SMU lowering it at the
  fixed 1000 mV, a current or power limit; `throttle_status` was 0 in the 2026-11-06 survey), or
  the ALU kernel's iteration has a part that is not clock-bound. These runs cannot tell the two
  apart: the design assumed one clock per point, and the two workloads disagree by up to 0.45 %.
- Against the request (light load, under the inference above): 1015.4, 1268.5, 1521.3, 1771.7,
  2022.0 MHz for 1000, 1250, 1500, 1750, 2000: +1.5 % at 1000, +1.1 % at 2000; not a constant
  ratio nor a constant offset.
- `q_short / q_long - 1` within about 3.1e-4 (-3.04e-4 at 1500; the read latency's bias, small).
- `s_memrealtime` is the CP's 100 MHz counter or one locked to it: `a` = 0.999998 and r0 lies
  within -56..+32 CP ticks of c0 (absolute values about 1.7e12). r0 < c0 in 3648 of 3840 waves:
  the `RELEASE_MEM` that writes c0 completes after the first waves read r0 (an end-of-pipe write
  that does not hold the next dispatch); c1 - r1 is 72-152 ticks, always positive.

Next (S3b, before S4): the sensor under the calibration's load, so that the two measures see the
same clock in effect: the clock-sensor waves read `s_memtime` / `s_memrealtime` inside, or beside,
the full ALU load at each point, with its own verdict rules written before its runs.
Its design and pre-registered verdict: `research/bc250-power-clock-under-load.md`.

