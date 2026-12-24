# Board facts: the machine and the GPU clock

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## The machine (measured 2026-11-04)

| Item | Value | Source |
|---|---|---|
| GPU | gfx1013 (Cyan Skillfish), GFX IP 10.0, **24 CUs** = 2 SE x 2 SA x 6 | Phase 0, run `20261104-125203-phase0` |
| Workgroup processors | WGPs 0-2 active in each of the 4 SAs (12 WGPs); harvesting is per WGP (`cu_bitmap` bits 2w, 2w+1) | run `20261104-190443-phase2-hwid` |
| More CUs (2026-12-12) | **36 CUs run and compute correctly** with patch 0005 (`amdgpu.ariel_cu_count=36`, `active_cu_number 36`; wgp_health 18 WGPs, 0 wrong at 1000 / 2000 MHz). The new WGPs report HW_ID1 `WGP_ID` **8 / 9**, not their `cu_bitmap` positions 3 / 4. Writing CC before the RLC starts makes SPI read 0xffff until SPI is written after `rlc_resume()`. Stock registers: CC 0xfff80000, SPI 0x7, `RLC_MAX_PG_WGP` 0xc | `research/bc250-cu-count/board-results.md` |
| CU within a WGP | CU = `SIMD_ID` bit 0: SIMDs {0,2} or {1,3} in CU mode, all four in WGP mode | same run |
| CPU | Zen 2, **8 cores / 16 threads**, max 3.2 GHz (the earlier "6/12" was an assumption) | `lscpu`, run `20261104-140648-phase2` |
| Memory | 16 GB unified: **6 GiB VRAM carve-out** (all CPU-visible), `MemTotal` 9,879,988 kB | Phase 0 |
| Display | DP-1, 2560x1080 @ 60 Hz, scanout DRM XRGB8888 (bytes B, G, R, X) | Phase 0, Phase 3 step 1 |
| OS | Bazzite, Fedora 44, kernel 7.2.11-ogc | `ariel status` |
| Mesa | board: Terra's `mesa-vulkan-drivers` 26.2.4-1.fc44; the `ariel-mesa` image pins upstream 26.2.6. The board's RADV compiles our shaders to the same code as ours (`tools/shaderc/README.md`, "The board's Mesa") | runs `20261104-140648-phase2`, `20261105-122325-tools-aco` |
| 32-bit VA window | `address32_hi` = 0xffff8000, va32 heaps at 0xffff800000000000 | run `20261104-215132-phase3` |
| Idle | 54 C, about 55 W | Phase 0 |
| Vulkan | RADV GFX1013 (Mesa 26.2.4), Vulkan 1.4.354, `libvulkan.so.1.4.341`; timestamp period 10 ns (100 MHz, Ariel's `gpu_counter_freq`), 64 valid bits; memory type 3 is device-local, host-visible and coherent (heap 1) | `20261106-132404-phase5-alu` (`tools/radv-compare/vkwork`) |

The SDK never hardcodes cores or CUs: it reads `cu_active_number` / `cu_bitmap` and the CPU
affinity at runtime.

## GPU clock

- The clock is set by `oberon-governor` (userspace, `/etc/oberon-config.yaml`, 1000-2000 MHz at
  1000 mV), managed by the BC-250 Control tool. The kernel refuses `perf_level manual`.
- Under `auto` the same work runs in one of two states 2x apart (about 2 GHz and about 1 GHz):
  power 78-84 W against 56-58 W.
- To lock for a benchmark: a plan line `#!clock MHZ` (`tools/remote/ariel-clock.sh`, sudo, the
  author's window; ceiling 1000 MHz unless `--assisted`). Before it (2026-11-04): back up the
  yaml by hand, set the minimum to 2000, restart the governor, run, restore.
  Since 2026-11-26 the author allows test runs anywhere in 1000-2000 MHz without being at the
  board (`docs/DECISIONS.md`); the tool's 1000 MHz default ceiling is from the Bazzite era. On
  ArielOS the clock is written to `pp_od_clk_voltage` directly (below, and run `p4`).
- **Locked at 1000 MHz by the system tool** (2026-11-06, `20261106-093255-phase4-clock`): the
  ALU kernel (`alu_aco.asb`, 4096 x 4096, 60 repetitions) min / p50 / max 18177.5 / **18181.4** /
  18186.8 us, and 18176.0 / 18182.0 / 18189.1 us in a second case: every repetition within
  -0.03 % / +0.04 % of **R = 18181.4 us**, the same as the `auto` slow state's 18.18 ms, so the
  slow state is 1000 MHz. Over the 5 s `gpu_metrics` window (the kernel's 1.1 s plus idle) PPT
  53.6-86.9 W instantaneous, `power1_average` 57.8-75.3 W, edge 54 C max. After `restore`
  the yaml was byte for byte the original (sha256 `4fac53f3...58e6`, 98 B, `root:root 644`),
  `oberon-governor` active, no saved file left.
- Not clock readings: the middle line of `pp_dpm_sclk` (reads 2-100 MHz during kernels) and
  hwmon `freq1_input`.
- **On the ArielOS image (from 0.4)** there is no governor: the init writes `vc 0 1000 1000` and
  `c` to `pp_od_clk_voltage` once at boot (the kernel's default `ppfeaturemask`, no overdrive bit: amendment 1),
  the governor's own point 0 (`sdk/PROPOSAL-gpu-clock.md`, `os/README/hardware.md` "The GPU clock").
  Not yet run on the board: what the SMU does with it is judged by the calibration kernel there.
- **`s_memtime` follows the clock of a light SALU loop** (observed and reported, not judged: the
  S3 verdict is FAIL; power S3, 2026-11-26, ArielOS, points set by `gpu-clock-set` at 1000-2000
  MHz, 1000 mV; `research/bc250-ps5-power-model.md` section 10, "The results"): 21.00000 ticks per iteration of a 3-instruction SALU loop at every point, while
  the loop's real time went 20.682 -> 10.386 ns from 1000 to 2000 MHz; the same on SE0 and SE1.
  `s_memrealtime` is the CP's counter or locked to it (slope 0.999998, within -56..+32 ticks of
  the CP's `RELEASE_MEM` timestamp), nominally 100 MHz; in real time it runs at about 99.81 MHz
  (see the S6 run 11 and third-clock bullets below). Read through the integer 21 as cycles, the
  light-load clock is 1015.4 / 1268.5 / 1521.3 / 1771.7 / 2022.0 MHz for requests 1000 / 1250 /
  1500 / 1750 / 2000 (inferred, not judged). The full-GPU ALU kernel scales less, 1.9825x against
  the SALU loop's 1.9914x from 1000 to 2000 (its slope, so not a fixed part): the S3 verdict is
  FAIL (b); which of the two is the clock under full load is open (S3b).
- **The clock in effect drops under the full ALU load, and `s_memtime` counts it** (power S3b,
  2026-11-26, ArielOS, the same points; VERDICT H1, `research/bc250-power-clock-under-load.md`,
  "The results"): read inside the 4096-workgroup FMA kernel, `s_memtime` / `s_memrealtime` is
  0.146 % (1000) to 0.585 % (2000) below the light SALU loop's at the same request and 1000 mV,
  and it follows the kernel's own time slope (`x` = 1.02 at 2000, 1.00 at 1750; 1 = all of S3's
  gap is the clock). Through the 21-tick inference: 1013.9 / 1264.9 / 1515.1 / 1762.5 / 2009.8 MHz
  under the full load for requests 1000 / 1250 / 1500 / 1750 / 2000. The cause (SMU limit, clock
  stretching) is not identified.
- **A clock change does not stall work in flight; down is one step, up is a ramp** (power S4,
  2026-11-27, ArielOS, 1000 mV, two sampler waves; VERDICT NONE,
  `research/bc250-power-clock-switch/runs-amendment-4.md`): across `vc 0 B 1000` + `write("c")`,
  no pause down to 0.0005-0.0010 us. The new clock starts 34-75 us before the write returns
  (the syscall lasts 351.8-1321.3 us in the switch repetitions). 2000 -> 1000 and 1250 -> 1000 change in one step; 1000 -> 1250
  ramps to 4.91-4.94 ms after the return, 1000 -> 2000 to 22.50-22.91 ms (21.85-21.94 ms in the
  earlier session's data). The ramp's cause (SMU firmware) is not observed.
- **The firmware answers `GetGfxclkFrequency` (0x37)** (power S6 run 0a, 2026-11-28, ArielOS,
  set to 1000 MHz, GPU idle, one send through patch 0002's debugfs file,
  `20261128-214912-perf-smuread`): `GetGfxFrequency 0x000003e8 ret 0` (1000), the read's TSC
  span 169.69 us; S3's sensor before / after differs by -1.30e-04 (tolerance 3.34e-04); no
  kernel line besides `set-1000`'s 9. `QueryGfxclk` (0x0F) answers the same (run 0b, 22.89 /
  23.76 us). At idle both answer exactly the set clock, 1000 and 2000 (run 1, 320 reads per file
  and point, all ret 0; a 0x37 read 14.7 us median, a 0x0F read 20.6-23.2 us). What the value
  tracks under load is S6's judged runs' question (`research/bc250-power-telemetry-reading/`).
- **0x37's answer is the request at a steady clock and follows the ramp** (power S6 runs 2, 3, 8,
  2026-11-29, ArielOS, `results-runs-2-3-8.md`): every read answers exactly 1000 or 2000 at the
  set clock, at light and at the full ALU load, while the load lowers S3's sensor 0.63 % at 2000;
  across the 1000 -> 2000 ramp it takes 22-23 values a repetition and 1410 of 1534 judged reads lie
  in the sensor's clock interval, none at the request. Pre-registered verdict MIXED; 0x0F's run
  gave no class (a sensor data check failed at 1000).
- **0x37 and 0x0F answer the ramped set point, held about 1 ms** (power S6 attempt 2, 2026-11-29,
  ArielOS, `results-attempt-2.md`): both messages MIXED, the same picture (0x0F's only attempt
  with a class). On 0x37, H-target was written before this run and judged on it: SUPPORTED.
  Every steady and load read answers exactly P. On the ramp the answer never falls and changes
  22-23 times, with a median 0.997-0.999 ms between changes, and every judged read lies between
  the sensor's clock 1.2 ms earlier and after the read. The clock follows that set point; the
  load's 0.63 % drop at 2000 is not in the answer. On 0x0F the same rules hold, but they were
  applied after the data (H-target was written for 0x37 only): an observation, not a judgment.
- **`s_memrealtime` runs 1860 ppm slow against CLOCK_MONOTONIC** (power S6 run 11, 2026-11-29,
  ArielOS): 99.8135 / 99.8143 MHz over 6.0 / 3.1 s of brackets at 1000 / 2000 MHz.
- **The GPU's "100 MHz" is about 99.81 MHz in real time; CLOCK_MONOTONIC keeps the PC's time
  within 0.04 %** (S6
  amendment 6, 2026-11-29, no GPU access): the board's MONOTONIC against the dev PC's clock over
  900 s, x = -137 ppm (margin 270 ppm; the alternative, MONOTONIC fast, would be +1868 ppm),
  verdict GPU OFF; it assumes the PC's clock within about 660 ppm. The kernel calibrates the TSC
  at 3194.034 MHz (`dmesg`), 32 x 99.8136 MHz, the GPU counter's real rate: one reference
  (inferred from the ratio), running 0.186 % below its nominal 100 MHz. So every MHz figure
  computed as `100 MHz x q` (S3, S3b, S4, S6 run 0's sensor) is 0.186 % high in real time (S3's
  light 2022.0 at 2000 is about 2018.2 real), and every tick count converted at 10 ns is 0.186 %
  short in real time (S4's ramp and step times); ratios are unchanged. These real-time figures carry
  the check's own uncertainty, about +-0.04 % (x and M; 2018.2 is 2017.4-2019.0). Raw data:
  `private/power/s6-third-clock/`.
- **The firmware's gfx rail under the full ALU load** (S6 run 11 again, 2026-11-29, pm_metrics
  `Current.Power[1]`, the firmware's own figure, no meter): 48.7-49.4 W at 1000 MHz, 90.5-92.0 W
  at 2000 MHz (1000 mV); idle 24.5-47.3 W (run 10's pairs; R-b's margin only 1.4 W); the rails'
  sanity checks R-a / R-b / R-c pass.
- **S3's sensor wanders between cases** (S6 amendment 4): two 5-repetition reads of the light
  sensor 2.3 s apart differ by up to 2.95e-04 with nothing between them (ten controls).
- **`Current.Power[1]` comes in steps of about 0.72 W** (power S7, 2026-11-30 .. 12-01, ArielOS):
  the 1831 reads of runs 1-4 and 6 that `pm_judge.decode()` reads directly (idle, waits, soak, L0,
  L4, the launcher) take 55 distinct values, 24.512-93.370 W; neighbours differ by 707-721 mW (or
  a multiple). Not one fixed grid: between 37 and 41 W two ladders interleave (37.489, 38.210,
  38.931 ... and 37.970, 38.686, 39.403 ... W). Run 1-B's reads showed the same (S7 amendment 3,
  F3). So one read resolves about 0.72 W; S7 takes a point's `P1` as the mean of its pairs.
  `GfxTemperature` reads in steps of 0.25 C. Throwaway check: `private/power/s7/results-check/`.
- **The die temperature is about affine in `Power[1]` on a cold start** (power S7, the same runs;
  `research/bc250-power-characterization/results.md`): over the ten 1000 / 2000 MHz matrix points,
  each loaded from an idle heatsink (below 63.31 C), `GfxTemperature = 46.97 + 0.2492 P1` (C, W)
  within 0.66 C; later points of a run sit up to 1.8 C above the line, and L1 at 2000 right after a
  600 s soak at 2000 3.7 C above it (73.75 C, 92.702 W). Heating and cooling take tens of seconds
  (run 0c: cooling about 30 s; S7 amendment 3, F2). `ThrottlerStatus` read 0 at every S7 point, the soaked one included.
- **GRBM `COUNT` counts the clock in effect** (power S7, H-cnt COUNTER CLOCK): its counts per CP tick
  over `s_memtime` per `s_memrealtime` are one constant, 0.999895, over 3 loads x 3 clocks (each point
  within 6.6e-4 of it, inside its tolerance), and `q_L` in its place misses at 2000 by
  4.5e-3. It also ticks at idle, at the clock (10.16 per CP tick at 1000). The drop at a fixed
  request depends on the load: 0.06-0.10 % for the memory kernel, 0.12-0.43 % LDS, 0.16-0.62 % FMA
  (1000-2000 MHz).
- **Small clock requests barely move the clock at 1000 and 1500** (power S7, observed): a request of
  1003 or 1504 MHz moved the light clock +0.046 % / +0.040 % (+0.30 / +0.27 % asked); 1995 moved it
  -0.219 % (-0.25 % asked). The cause is not known.
- **The perf-counter bracket leftover** (power S7 runs 0b, 0b'; S7 amendment 3, F1 and K-b'): with
  `CP_PERFMON_CNTL` at `DISABLE_AND_RESET` between two counted IBs, waves that run in between (here
  the one-workgroup bracket dispatches) are not counted as waves (`WAVES` +0), but their
  instructions appear in the next window after `START_COUNTING` (`INSTS_VALU` +61 per bracket wave,
  `INSTS_SMEM` +4, `INSTS_SALU` +26). Shown by its control: counting each bracket in its own window
  (`pm_sample --count-brackets`) leaves every load window exact and each bracket window at 61.
  Observed, no source.
- **A monitor switch logs an HDCP line** (power S7 run 6, 2026-12-01, normal boot,
  `captures/20261201-100844-perf-char`): `[drm] Failed to add display topology, DTM TA is not
  initialized.` about 3 s after a case, when the author switched the shared monitor's input.
  `hdcp_psp.c` lines 131 / 178 (`linux-6.18.62`) print it when the PSP's DTM trusted application is
  not loaded, from `mod_hdcp_add_display()` on a display (re)add; HDCP bookkeeping, not the GPU's
  rings or the SMU (S7 amendment 4).
- **Each read of `pp_od_clk_voltage` prints 3 `Unsupported clock type` lines** (seen 2026-11-26,
  9 per `gpu-clock-set` run, 3 reads): `amdgpu_get_pp_od_clk_voltage` (v6.18) asks for 6 OD types,
  `cyan_skillfish_ppt.c` has no case for `OD_MCLK`, `OD_VDDGFX_OFFSET`, `OD_CCLK`. Not an SMU error.
- **The launcher's clock and its temperature limit work on the board** (power S13, 2026-12-18,
  main image of 2026-12-17 with the launcher of the 2026-12-18 commit hot-swapped, driven through the launcher
  channel): a title started at `fixed 1750` (`gpu-clock-set` exit 0, pair `1750 1000`); the
  limit's test file at 1 C under the reading set 1000 within 3 s; its removal brought 1750 back
  within 8 s (5 cool reads); the close wrote 1000. Not judged: the clock read by `clk_test`, the
  default 85 C limit itself (never reached), 1250 / 1500 / 2000 under a title in this run.
- **Bazzite does not set the overdrive bit** (read 2026-11-13, over ssh, no sudo,
  `captures/2026-11-13-bazzite-watchdog/`): no `amdgpu` argument on `/proc/cmdline`,
  `/sys/module/amdgpu/parameters/ppfeaturemask` = `0xfff7bfff` (the default), nothing for amdgpu
  in `/etc/modprobe.d` or `/usr/lib/modprobe.d`, no "Overdrive is enabled" line; `tainted` =
  12800 = W + O + E (a warning, out-of-tree and unsigned modules), not S. Yet
  `card1/device/pp_od_clk_voltage` exists and reads `OD_SCLK 0: 2Mhz *`, `OD_VDDC 0: 993mV *`,
  `OD_RANGE` SCLK 1000-2000 MHz, VDDC 700-1129 mV, so the `7.2.11-ogc` kernel exposes the file
  without the bit. Why (read offline, plan A1): mainline does too, 6.18.62 included, since
  `cyan_skillfish_ppt.c` sets `smu->is_apu` and the file's check is `od_enabled || is_apu`; the
  `ogc` patches touch nothing under `amd/pm` (`research/bc250-power-management.md`; on the
  image's own kernel not yet seen: `sdk/PROPOSAL-gpu-clock.md` amendment 1). `OD_VDDC` 993 mV
  under the governor, idle.
- Correctness tests do not need the lock. Any timing claim does.
- **No sensor reads the GPU clock on this board** (survey 2026-11-06,
  `20261106-081357-phase4-telemetry`, `tools/gpu_metrics.py`, the ALU kernel as load). The
  driver fills `gpu_metrics` v2.2 (`cyan_skillfish_ppt.c` `cyan_skillfish_get_gpu_metrics()`):
  `current_gfxclk` is `Current.GfxclkFrequency`, the same source as hwmon `freq1_input` and the
  middle line of `pp_dpm_sclk`, and read 2-100 under the load as at idle;
  `average_gfxclk_frequency` (`Average.GfxclkFrequency`) read about 475 idle and about 965
  under the load, while the kernel's own time (p50 9175.5 us) is the 2 GHz state's (9.17 ms
  locked): about half the real clock, so not a clock in MHz either. The clock state is known
  from a calibration kernel's time or from the governor's lock, not from a sensor.
- **Temperature and power do read:** `gpu_metrics` `temperature_gfx` (centi-degrees C) and
  hwmon `temp1_input` (edge) agree (64.75 / 64 C peak under the load, 48 idle); hwmon
  `power1_average` (PPT) went from about 50 W idle to 118 W under the ALU load. The
  `gpu_metrics` power fields (`average_socket_power`, `_gfx_power`) alternate between unrelated
  values from one sample to the next: not used. (Offline reading, 2026-11-13: these fields are
  `uint16` mW filled from the firmware's `uint32` mW, so above 65.535 W they wrap;
  `research/bc250-power-management.md`, "The metrics layout"; not yet seen on the board.) `throttle_status` stayed 0. The driver exposes
  no `temp1_crit`.
- **`power1_average` reads 0 right after a `gpu_metrics` read** (2026-11-06,
  `20261106-095027-phase4-tele`, then isolated over ssh): 8 of 8 in the order `temp1_input`,
  `gpu_metrics`, `power1_average` back to back; never with 5 ms or more between them, never
  without the `gpu_metrics` read in between; five `power1_average` reads in 1 ms all equal. The
  driver read offline (2026-11-13, same section): a hypothesis, the firmware's `Average` half
  covers the time since the previous fetch, fits all four; the check is ready, not run. `tests/perf/telemetry.h` waits 20 ms after its probe; the
  10 Hz samples are 100 ms apart (`20261106-095328-phase4-tele`: 0 zeros in 71 samples).
- **The governor's range** (`/etc/oberon-config.yaml`, root-owned, world-readable):
  `opps: frequency min 1000 max 2000, voltage min 1000 max 1000`; `oberon-governor.service`
  (`/usr/local/bin/oberon-governor`, enabled). `pp_od_clk_voltage` shows `OD_RANGE` SCLK
  1000-2000 MHz, VDDC 700-1129 mV.

Locked at 1000 MHz (the system tool, `#!clock 1000`):

| Workload | Result | Run |
|---|---|---|
| ALU kernel, ACO split, 60 repetitions | R = 18181.4 us (p50); two cases spread -0.03 % / +0.04 % around it | `20261106-093255-phase4-clock` |
| The same, judged (`--expect-us 18181.4 --tolerance 1`) | p50 18180.4 us, 0 of 60 outside 1 % (-0.028 % .. +0.024 %); control against R / 2: 10 of 10 outside, exit 6 | `20261106-101851-phase4-clock` |
| ArielOS image 0.4 (boot writes `vc 0 1000 1000` + `c`), the image's `alu_test`, 20 repetitions judged | p50 18188.4 us, 0 of 20 outside 1 % (+0.026 % .. +0.064 %); after `vc 0 2000 1000` + `c` judged against R / 2 = 9090.7 us: p50 9177.2 us, 0 of 20 outside (+0.944 % .. +0.961 %); back at 1000: 0 of 20 outside (-0.045 % .. -0.003 %). `OD_VDDC` read 993 mV throughout | title D track, 2026-11-26 (run `p4`, `TODO/part3-title-d.md`) |
| Title D's menu (300 s headless), GPU time per frame | p50 42.5 ms at 1000 MHz (run `p3`), 21.4 ms at 2000 (run `p4`): 0.50x, so compute (clock) bound | same |

Locked at 2 GHz, every result is single-state:

| Workload | Result | Run |
|---|---|---|
| Submission ring, one frame | 66.3-66.9 us | `20261104-192959-phase1` |
| Compute fill, 4 MiB | 16.8 us | Phase 4 clock-lock runs |
| Compute fill, 64 MiB | 336 GB/s. In the slow state: 171 GB/s, against 32 GB/s for CP DMA (`20261104-140648-phase2`) | `20261104-190025-phase2-llvm` |
| ALU kernel, ACO, all variants | 9.17 ms (LLVM 3.5 % faster); 60 repetitions, `aco` min / max 9169.2 / 9181.1 us (0.13 %) | ad-hoc locked runs of 2026-11-04, not captured (`tests/perf/README/alu-aco-llvm.md`, "Settled with the clock locked"). Corrected 2026-11-06: this row cited `20261104-190522-phase4-alu`, which is the `auto` run (two states mixed) |
| LDS kernel | ACO about 1.8x faster than LLVM; CU and WGP mode within 1 % | `20261104-190815-phase4-lds`. **Not locked** (corrected 2026-11-06): each blob stayed in one state (max within 0.5 % of p50), which state is not proven |

Other timings: heap sub-allocation 14 ns; user fence seen 37-52 us after the submit; 60 s of
flips 3600/3600 with 0 missed vblanks, interval p99 16.673 / 16.674 ms
(`20261104-133323-phase1-kms`, `20261104-134812-phase1-kms`).
