# Proposal: measuring on the board: GPU timestamps, the clock owned by the system, telemetry, a thermal cutoff (2026-11-06)

Status: **approved 2026-11-06 with the author's change**: the recommended options 1A, 2A, 3, 4A,
with the first lock at **1000 MHz** instead of 2000 (2000 is the BC-250 Control Center's
"Extreme" level: only in a session with the author at the board); the governor's own
configuration (`auto`, 1000-2000) is left as it is; the author runs the sudo plans remotely. The first part of Phase 4
(`docs/ROADMAP.md`, section 3), before any workload: every Phase 4 and Phase 5 number depends
on it. The survey is done (`20261106-081357-phase4-telemetry`, `docs/BOARD-FACTS/machine-and-clock.md`, "GPU
clock"). **Done 2026-11-06** with Phase 4 (tag `phase4-done`): the clock lock as a system tool
(`tools/remote/ariel-clock.sh`), telemetry and the 85 C cutoff beside every workload
(`tests/perf/README/timestamps-telemetry-clock.md`).

## What is needed

Phase 4 is done when "each workload produces a CSV with frametime p50/p99/max, CPU per frame,
clock and temperature" (`PROJECT.md`, Phase 4). Under the governor's `auto` the same work runs
in one of two states 2x apart, so a time means nothing until the clock state is fixed and
proven. The console contract asks the same of the system: "a fixed clock for the title" and
"telemetry and thermal cutoff" (`docs/ROADMAP.md`, the contract table). Four pieces:

1. **GPU timestamps** inside a command buffer: the only new SDK call.
2. **The clock owned by the system**: lock a range for a run and restore it, with a check that
   proves the state.
3. **Telemetry** sampled beside a run: temperature and power.
4. **A thermal cutoff** and **the CSV** each workload writes.

## Facts from the sources

| Fact | Level, source |
|---|---|
| A timestamp at the bottom of the pipe: `RELEASE_MEM` with event `BOTTOM_OF_PIPE_TS`, `EOP_INT_SEL_SEND_DATA_AFTER_WR_CONFIRM`, `EOP_DATA_SEL_TIMESTAMP`, to memory; at the top of the pipe: `COPY_DATA` from `COPY_DATA_TIMESTAMP` to memory with write confirm and `COUNT_SEL` (64-bit) | 1, Mesa 26.2.6 `src/amd/vulkan/radv_query.c` `radv_write_timestamp()` (`vkCmdWriteTimestamp2`) |
| The counter runs at `gpu_counter_freq` kHz, reported by the kernel (`drm_amdgpu_info_device`); the SDK already converts with it (`tests/perf/alu_test.c`) | 1, libdrm `amdgpu_query_info`; `sdk/include/ariel/device.h` |
| PS4 / PS5 titles write an end-of-pipe clock counter in their own command buffers: `RELEASE_MEM` (event 0x04 or 0x28, the counter source) and a PS5-only packet with `data_sel` 3 | 3, Kyty `4733b7e` `Graphics/GraphicsRun.cpp` `cp_op_release_mem`, `WriteAtEndOfPipe64`, `GraphicsRender.cpp` `GraphicsRenderWriteAtEndOfPipeClockCounter()` |
| The Phase 4 tests time with `CACHE_FLUSH_AND_INV_TS` plus an L2 write-back, not RADV's form | `tests/perf/alu_test.c` `ts_flushed()` |
| No sensor gives the GPU clock: `current_gfxclk`, hwmon `freq1_input` and `pp_dpm_sclk`'s current line share one source and read 2-100 under load; `average_gfxclk_frequency` read about half the real clock. The ALU kernel's time does tell the state: 9.17 ms at 2 GHz | 1, the board (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock"); kernel `cyan_skillfish_ppt.c` `cyan_skillfish_get_gpu_metrics()` |
| Temperature: hwmon `temp1_input` (edge, m°C) and `gpu_metrics` `temperature_gfx` (centi-°C) agree; power: hwmon `power1_average` (PPT, µW), 50 W idle to 118 W under the ALU load; no `temp1_crit` | 1, the board, same run |
| The clock is the userspace `oberon-governor`'s, from `/etc/oberon-config.yaml` (`frequency min 1000 max 2000`); the kernel refuses `perf_level manual`; the lock used so far: back up the yaml, set the minimum to 2000, restart the governor, run, restore | 1, the board (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock") |

## Ariel to the PS5 counterpart

| Ariel | Counterpart |
|---|---|
| `ariel_cmd_write_timestamp(cb, va, ARIEL_TS_BOTTOM_OF_PIPE / _TOP_OF_PIPE)` (`cmdbuf.h`, new) | the end-of-pipe clock counter write titles emit (level 3, above) |
| the clock lock, the telemetry, the cutoff | the system's own: a PS5 title neither sets clocks nor reads sensors (no title-side call is proposed) |

## Options

### 1. The timestamp call

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | `ariel_cmd_write_timestamp(cb, va, where)`, both of RADV's forms: bottom of pipe (`RELEASE_MEM`, after all prior work) and top of pipe (`COPY_DATA`, when the CP reaches it); the words = RADV's, checked on the drm-shim. `ariel_device` gets `ariel_gpu_ticks_to_ns()` | The same packets titles emit and RADV emits, so Phase 5 compares like with like; no hidden flush in the call | The Phase 4 tests' flushing form stays for them (they time a dispatch plus its write-back, and say so) |
| B | Bottom of pipe only | One form | A frame's CPU-to-GPU latency needs the top form |

### 2. The clock owned by the system

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | A root tool, `tools/remote/ariel-clock.sh lock MHZ / restore / status`: backs up the governor's yaml once, writes `min = max = MHZ`, restarts the governor, and restores the backup byte for byte. A plan line `#!clock 2000` makes the runner lock before the plan and restore after it, on failure and on Ctrl-C too (as it stops and restores the graphical session for `kms` plans). **Every locked plan starts with a calibration case**: the ALU kernel (9.17 ms at 2 GHz) must time within its tolerance, or the plan stops: the lock is proven, not assumed | The system owns the range, the title never touches it (the contract's row); the proof is objective and costs a second | Needs sudo: locked plans are the author's runs |
| B | No lock; each timed window is classified by a calibration kernel run before and after it | No sudo | A state change inside a window is not seen; half the windows can land in the slow state; not "a fixed clock" |
| C | Drive the clock through `pp_od_clk_voltage` / `power_dpm_force_performance_level` | Kernel interface | The kernel refuses `manual` on this board, and the governor would fight it |

**The frequency (the author's limit, 2026-11-06):** no lock at 2000 MHz without the author
at the board; it is the BC-250 Control Center's "Extreme" level. The first lock is **1000 MHz**,
the lower bound of the governor's own range and the slow state the board already takes by
itself under `auto` (56-58 W, `tests/perf/README/alu-aco-llvm.md`). `ariel-clock.sh` refuses any frequency
above its ceiling (1000 by default; higher only with an explicit `--assisted` flag, for a
session with the author present) and never writes the voltage lines: it changes only the
frequency `min` / `max`, inside the range the yaml already has.

**The calibration at 1000 MHz:** the reference time is measured locked first, then becomes the
criterion. Expected near the `auto` slow state's 18.18 ms (`20261104-190522-phase4-alu`:
18174.0-18183.9 µs over 20 repetitions of `aco-denorm`, 0.05 %), but an `auto` observation is
not a locked reference. The rule, once the reference R is measured: **every repetition within
±1 % of R**; the fast state (about R / 2) fails it.

**The 2 GHz numbers for the record, not used now:** the ALU kernel (`alu_aco.asb`, 4096
workgroups, 4096 iterations, 60 repetitions), **every repetition within ±1 % of 9173 µs**
(min and max, not only the p50). Derivation: locked at 2 GHz the 60 repetitions spread 0.13 % (9169.2-9181.1 µs,
`tests/perf/README/alu-aco-llvm.md`, the ad-hoc locked runs of 2026-11-04), so ±1 % is about 7 times that
spread; the slow state is 18.18 ms, +98 %, so one slow repetition fails it. Today's `auto` run
(`20261106-081357-phase4-telemetry`: p50 9175.5 µs, max 18181.3 µs) fails it, as it must: a
p50 alone would have passed an unlocked run. It proves only the 2 GHz lock; a lock at another
frequency needs its own reference time, measured locked first.

Found while deriving it: `docs/BOARD-FACTS/machine-and-clock.md` cited the `auto` run `20261104-190522-phase4-alu`
for the locked ALU times, and the LDS times as locked; both rows are corrected (the locked
numbers are from ad-hoc runs that were not captured).

### 3. Telemetry

A small reader in the Phase 4 harness (`tests/perf/telemetry.h`, not SDK API): a thread sampling at
10 Hz hwmon `temp1_input` and `power1_average`, plus `gpu_metrics` `temperature_gfx` /
`_soc` and `throttle_status`. **No clock column from a sensor**: the CSV's clock is the locked
value and the calibration's result. `tools/gpu_metrics.py` stays as the survey tool.

### 4. Thermal cutoff and the CSV

- **Cutoff:** a workload stops (exit 7, a new code) when the edge temperature reaches **85 °C**
  (A) or 90 °C (B). Ariel's choice either way: the driver gives no critical temperature, the
  board reached 64 °C under the ALU load. Checked by a control: the limit set below the current
  temperature must stop the run within 0.2 s.
- **CSV per workload** (`captures/<run>/tests/<name>.csv`, one row per frame): `frame`,
  `cpu_begin_ns`, `cpu_submit_ns` (CLOCK_MONOTONIC), `gpu_begin_ns`, `gpu_end_ns` (the
  timestamps), `flip_ns` (when a flip applies); a second CSV for telemetry rows (`t_ns`,
  `temp_edge_mC`, `temp_gfx_cC`, `ppt_uW`, `throttle`). The summary line: frame time, GPU time
  and CPU time p50 / p99 / max, the clock (locked value, calibration ms), temperature max.

## Steps and checks

1. **CPU:** `ariel_cmd_write_timestamp()` both forms = RADV's words (a new
   `tools/radv_draw_ref` capture of `vkCmdWriteTimestamp2` at the top and bottom stages on the
   drm-shim; control: a wrong event type seen); `telemetry.h` against a fake sysfs directory
   (values by hand; control: a missing file reported, not read as 0); the CSV writer and the
   percentiles against hand-computed values (control: p99 of a list with one outlier).
2. **The board, the clock (sudo, the author):** `ariel-clock.sh lock 1000`, the calibration
   reference measured, `restore`: the yaml equal to the backup byte for byte and the governor active; then
   the same calibration without the lock shows whichever state `auto` gives (recorded). The
   cutoff control.
3. **The board, timestamps (gfx-ok):** a known amount of work timed both ways (top to bottom
   around a dispatch) against the existing flushing form; then the first workload of Phase 4
   uses all of it.
4. **Docs:** `docs/PS5-ALIGNMENT.md` (the timestamp row), `docs/BOARD-FACTS.md`, the contract
   rows in `docs/ROADMAP.md`.

## To decide

1. The timestamp call: **A** (both of RADV's forms, the words = RADV's)?
2. The clock: **A** (a root tool on the governor's range, `#!clock` in plans with restore on
   every exit, a calibration case first), B (classify, no lock)? First lock at **1000 MHz**,
   the tool's ceiling 1000 unless `--assisted`, the voltage never touched; 2000 only in an
   assisted session at the board.
3. Telemetry in the harness, no SDK API, no sensor clock column?
4. Cutoff at **85 °C** (A) or 90 °C (B); the CSV columns as above?
