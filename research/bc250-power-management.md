# The BC-250's power management: what is documented, what is reverse engineered, what is open (2026-11-13)

Survey for `sdk/PROPOSAL-gpu-clock.md`. Question: how far can ArielOS get towards the PS5's
model (constant power, frequency set by the system from the workload, the same on every console)
with what is known about this chip, and what must be found out on the board?

## Evidence levels used here

- **K** (level 1): the Linux kernel v6.18 source.
- **R** (third-party reverse engineering, like level 3 of `docs/PS5-ALIGNMENT.md`): community
  code that runs on the board, MIT-licensed, read only. Its message meanings are its authors'
  readings, not verified by Ariel.
- **B**: measured on this board by Ariel (`docs/BOARD-FACTS.md`).

No AMD document describes the power-management firmware (PMFW, run by the SMU in the MP1 block)
of this chip. The kernel's headers are the only first-party source.

## Sources read

| Source | What it is | Read at |
|---|---|---|
| kernel v6.18 `drivers/gpu/drm/amd/pm/swsmu/smu11/cyan_skillfish_ppt.c`, `inc/pmfw_if/smu_v11_8_ppsmc.h`, `inc/pmfw_if/smu11_driver_if_cyan_skillfish.h`, `smu11/smu_v11_0.c` | the driver for this chip's SMU | tag `v6.18` |
| `gitlab.com/mothenjoyer69/oberon-governor` | Bazzite's governor on this board (C++, MIT) | `7e13da6` |
| `github.com/bc250-collective/bc250_smu_oc`, package `bc250_smu` | Python library and CPU overclocking tools that talk to the SMU directly (MIT) | `327014d` (2026-09-27) |
| `github.com/filippor/cyan-skillfish-governor` | the community's current governor, "SMU" backend (Rust, MIT) | `34cea69` (2026-11-02) |
| `elektricm.github.io/amd-bc250-docs` ("system/governor", "system/power") | community wiki | 2026-11-13 |

## Facts

### The SMU's messages (K)

`smu_v11_8_ppsmc.h` lists the PMFW's messages for this chip. The driver maps only 11 of them
(`cyan_skillfish_message_map`): version and table transfer, `GetEnabledSmuFeatures`,
`RequestGfxclk` (0xE), `ForceGfxVid` (0x3B), `UnforceGfxVid` (0x3C). Listed in the header and
**not used by the kernel**, among others:

| ID | Name | Use for Ariel |
|---|---|---|
| 0x0F | `QueryGfxclk` | a clock reading (meaning to verify) |
| 0x18 / 0x1E | `RequestActiveWgp` / `QueryActiveWgp` | WGP count (the CU-count work in `docs/MINI-SYSTEM.md`) |
| 0x19 | `SetMinDeepSleepGfxclkFreq` | idle behaviour |
| 0x2C | `SetCoreEnableMask` | CPU cores |
| 0x35 / 0x36 | `SetSoftMinCclk` / `SetSoftMaxCclk` | CPU clock range |
| 0x37 | `GetGfxFrequency` | **a clock reading from the firmware** |
| 0x38 | `GetGfxVid` | the GFX voltage code |
| 0x39 / 0x3A | `ForceGfxFreq` / `UnForceGfxFreq` | a forced clock, not tied to a voltage in the message |

The names are first-party; the argument formats of the unused ones are not in the kernel.

### How the kernel reaches the SMU (K)

`smu_v11_0_set_smu_mailbox_registers()`: message `MP1_SMN_C2PMSG_66`, argument `_82`, response
`_90`. Every driver message goes through this one mailbox under the driver's own lock; reading
`gpu_metrics` sends `TransferTableSmu2Dram` through it.

### How the community reaches the SMU (R)

`bc250_smu/transport.py`: through the host bridge's PCI config space
(`/sys/bus/pci/devices/0000:00:00.0/config`), index at `0xB8`, data at `0xBC` (the SMN index /
data pair), root only. Five mailboxes ("queues"); the addresses come from "the Ghidra descriptor
table" (the authors' disassembly of the PMFW):

| Queue | CMD | RSP | ARG | Used for |
|---|---|---|---|---|
| 0 | `0x03B10A08` | `0x03B10A68` | `0x03B10A48` | the GFX messages of the kernel's header (IDs equal) |
| 2 | `0x03B10528` | `0x03B10564` | `0x03B10998` | device information, feature control |
| 3 | `0x03B10A20` | `0x03B10A80` | `0x03B10A88` | CPU overclocking, voltage offsets, temperature limits |

**Queue 0 is the kernel's own mailbox** (Ariel's reading, from the addresses): with a C2PMSG base
of `0x03B10900`, register *n* is at `0x03B10900 + 4n`, so 66 = `0xA08`, 82 = `0xA48`, 90 = `0xA68`,
exactly queue 0's CMD / ARG / RSP. The library says so too ("can conflict with the OS driver").
So a user-space tool on queue 0 and the driver can interleave writes to the same three registers:
the community's lock (`flock`) only covers its own processes. Not seen to fail by Ariel; the wiki
reports a black screen after a GPU crash with the governor running.

Status codes (R): `0x01` OK, `0xFF` failed, `0xFE` unknown command, `0xFD` rejected
(prerequisite), `0xFC` busy. The library notes the PMFW checks its arguments very little.

### What the community governor does (R)

`cyan-skillfish-governor`'s SMU backend: `UnForceGfxFreq` + `UnforceGfxVid` at start; for each
step `ForceGfxVid(mV)` then `ForceGfxFreq(MHz)`; reads the clock with `GetGfxFrequency` (optionally
writing it over hwmon `freq1_input`, "fix-freq"); load from the `GRBM_STATUS` busy flag, 250 us
samples; a frequency ramp in MHz per ms; a thermal limit (85 C default). Its shipped curve: 1000
MHz at 800 mV up to 2000 MHz at 960 mV, voltage interpolated. No `ppfeaturemask` needed (it does
not use `pp_od_clk_voltage`). The wiki lists boards reaching 2230 MHz at 1060 mV (air) and warns
never to go below 700 mV.

### What the metrics table holds (K)

`SmuMetricsTable_t`, kept twice (`Current`, `Average`): GFX clock, temperatures (GFX, SoC, edge,
cores, L3), clocks of SoC / video / memory, **per-rail voltage, current and power for VDDCR_VDD and
VDDCR_GFX**, `CurrentSocketPower`, `ThrottlerStatus`, per-core power and C0 residency. The driver
copies only part of it to `gpu_metrics` (rail voltages and currents not exported). (B) The
`gpu_metrics` power fields alternate between unrelated values from sample to sample, and its
GFX clock fields are not the clock (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock").

## What this changes

1. **A clock reading may exist.** `GetGfxFrequency` (0x37) is a firmware message, used by the
   community as "the real value". Ariel has a way to judge it: the calibration kernel (R =
   18181.4 us at 1000 MHz). If the reading matches the kernel's time in both states (and a
   control state differs), the project gets its first clock sensor. Board test, author present;
   reading through queue 0 is a write to the driver's mailbox, so it is not "read only".
2. **A clock without overdrive.** `ForceGfxFreq` sets a clock with no `ppfeaturemask` (no
   "out of spec" taint). The cost: a second writer on the driver's mailbox. A clean form exists
   in the kernel: map `ForceGfxFreq` / `GetGfxFrequency` in `cyan_skillfish_message_map` and
   expose them (a small kernel patch, one file), so every message goes through the driver's lock.
3. **The voltage is not a free parameter in any route.** Bazzite's oberon writes 1000 mV at
   every clock; the community's curve uses 800 mV at 1000 MHz and 960 mV at 2000 MHz; the
   firmware alone chose 899 mV idle on the image. `UnforceGfxVid` hands the voltage back to the
   firmware, but whether the firmware then picks a safe voltage for a forced clock is not known.
4. **The PS5's model needs a power input.** The firmware reports GFX rail power and socket
   power (K); Ariel has not seen them read sanely (B). The PS5 derives frequency from workload
   activity, not from a power sensor (Sony's public description), so a deterministic policy here
   would be a table built by Ariel's own measurements: power against clock per workload,
   measured with the calibration kernel and the metrics. That part is Ariel's to find out:
   nobody has published it for this chip.

## What has to be found on the board (none run yet)

| # | Question | How | Who |
|---|---|---|---|
| 1 | Does `GetGfxFrequency` read the clock? | read it at 1000 and 2000 MHz (Bazzite, governor locked) beside the calibration kernel | author present (queue 0 write) |
| 2 | Does `QueryGfxclk` (0x0F) say the same? | same run | same |
| 3 | Is `/proc/cmdline` on Bazzite setting `ppfeaturemask`? | `cat /proc/cmdline` | `gfx-ok`, read only |
| 4 | Are the metrics' rail powers sane when read from the full table? | the `gpu_metrics` alternation looked at against the struct layout (`Current` / `Average`) | offline first (driver code), then `gfx-ok` |
| 5 | What voltage does the firmware pick for a forced clock after `UnforceGfxVid`? | only with the author, low clocks first | author present |

## Review of the plan (2026-11-13, later the same day)

Checked after writing the above:

- The image's kernel is 6.18.62; its `cyan_skillfish_ppt.c` is byte for byte v6.18's, and
  `amdgpu_discovery.c` adds the SMU block for MP1 11.0.8 only with `AMD_APU_IS_CYAN_SKILLFISH2`
  (the BC-250's `0x13FE`). So what was read applies to the image. Bazzite runs 7.2.11-ogc, a
  patched kernel **not read**: what its driver does is known from the board's behaviour only.
- Queue 0 = the driver's mailbox, now from the header instead of arithmetic:
  `mp_11_0_offset.h` `mmMP1_SMN_C2PMSG_66 / _82 / _90` = `0x0282 / 0x0292 / 0x029a`, times 4 =
  `0xA08 / 0xA48 / 0xA68`, the low bits of queue 0's CMD / ARG / RSP.

Corrections to the board table:

- **Row 1 must not run with a governor alive.** oberon reads `gpu_metrics` every 50 ms, and each
  read is a driver message (`TransferTableSmu2Dram`, cache bypassed) on the same mailbox. The
  test's form: set the clock through the kernel (`pp_od_clk_voltage`, as oberon does), stop the
  governor, no telemetry sampler, no `sensors` / `amdgpu_top`, then the one `GetGfxFrequency`
  read, then the calibration kernel. With no reader the driver sends nothing by itself.
- **Two points do not prove a sensor.** A message that echoes the last request would pass at
  1000 and 2000. Add a third point the kernel's table does not name (1500 MHz at the board's
  1000 mV; the ALU time expected near R x 1000 / 1500 = 12121 us), and one read with the request
  left at 1000 while the calibration runs. Even so the test shows "the reading follows the clock
  in effect at the tested points", not that it is a measurement.
- **Order by risk:** row 3 (`/proc/cmdline`, read only) first; then on the image, read only,
  whether `pp_od_clk_voltage` is absent; then 1A on the image (the kernel's own path, the one
  Bazzite has used since Phase 4); row 1 only after that, on Bazzite, the author present; row 5
  (voltage left to the firmware at a forced clock) last or never: nothing in the plan needs it.

## The `ogc` kernel and `pp_od_clk_voltage` (A1 / U5, 2026-11-13, offline)

The question from the Bazzite reading: `pp_od_clk_voltage` exists on Bazzite with the default
mask `0xfff7bfff` (overdrive bit `0x4000` off). Why, if mainline needs the bit?

- **The `ogc` kernel's source is public:** `github.com/OpenGamingCollective/linux`, a fork of
  the stable tree (`gregkh/linux`), tagged `v<stable>-ogc<n>`; the board runs `7.2.11-ogc4.1`,
  tag `v7.2.11-ogc4`. GitHub's compare `gregkh:v7.2.11...v7.2.11-ogc4`: 238 commits, 168 files,
  **none under `drivers/gpu/drm/amd/pm/`**. Its only amdgpu change is a new module parameter
  `iommu_perfopt` (`amdgpu.h`, `amdgpu_drv.c`; commit `c8218368afb4`, "Enable PerfOpt IOMMU perf
  optimization when GPU in identity domain", marked `[FROM-ML]`). So the `ogc` patches do not
  explain the file. (K, the fork's tags read through the GitHub API.)
- **The file does not need the bit in mainline either; the proposal's fact was wrong.** In both
  v6.18.62 (the image) and v7.2.11 (Bazzite's base), read from `gregkh/linux`:
  - `amdgpu_pm.c` `pp_od_clk_voltage_attr_update()` keeps the file when
    `amdgpu_dpm_is_overdrive_supported()` is true (and the attribute's flags match the mask);
  - `amdgpu_dpm.c` `amdgpu_dpm_is_overdrive_supported()` returns, for the software SMU,
    `smu->od_enabled || smu->is_apu`;
  - `swsmu/amdgpu_smu.c` `smu_set_funcs()` sets `od_enabled` from `PP_OVERDRIVE_MASK`, but
    `swsmu/smu11/cyan_skillfish_ppt.c` `cyan_skillfish_set_ppt_funcs()` sets
    **`smu->is_apu = true`** (the device is listed `CHIP_CYAN_SKILLFISH | AMD_IS_APU` in
    `amdgpu_drv.c`, `0x13FE` included).

  So on this board the file exists whatever the mask. The write path checks no overdrive flag
  either: `smu_od_edit_dpm_table()` (`amdgpu_smu.c`) checks only `pm_enabled` / `dpm_enabled`,
  and `cyan_skillfish_od_edit_dpm_table()` only the ranges. The bit's only effects here are
  `od_enabled` (unused by this chip's path) and amdgpu's taint line ("Overdrive is enabled",
  `TAINT_CPU_OUT_OF_SPEC`, `amdgpu_init()`). The facts row of `sdk/PROPOSAL-gpu-clock.md` read
  `smu_set_funcs()` and the attribute's update but missed the `|| smu->is_apu` term. (K)
- **6.18.62 against 7.2.11 for this chip:** `cyan_skillfish_ppt.c` changed only in the driver's
  shared plumbing (feature bit sets, `emit_clk_levels` in place of `print_clk_levels`, the
  metrics cache through `smu_driver_table_*`, the mailbox set up by `smu_v11_0_init_msg_ctl()`)
  and in the socket power read: v6.18 converts `CurrentSocketPower` with `<< 8 / 1000`, v7.2
  returns it raw (relevant to B1). `od_edit_dpm_table` and `is_apu` are the same. (K)
- **What carries to the image:** Bazzite's behaviour (file present without the bit, the
  governor's writes working) comes from mainline code the image shares, so the image does not
  need the bit for 1A. Not yet seen on the image's own kernel: a board read (the file present,
  `/sys/module/amdgpu/parameters/ppfeaturemask` = `0xfff7bfff`, no "Overdrive is enabled" line)
  after a build without the bit. The author dropped the bit the same day
  (`sdk/PROPOSAL-gpu-clock.md`, amendment 1); the read is the next board boot's report.

## The metrics layout (B1 / U6, 2026-11-13, offline)

Read: v6.18.62 from the image's build tree (`linux-6.18.62`, Buildroot), v7.2.11 from
`git.kernel.org` stable (`plain/...?h=v7.2.11`): `smu11_driver_if_cyan_skillfish.h`,
`cyan_skillfish_ppt.c`, `smu_v11_0.c` / `.h`, `smu_cmn.c`, `amdgpu_smu.c` / `.h`, `amdgpu_pm.c`,
`kgd_pp_interface.h`. **H** below marks a hypothesis that fits the board's observations but is
not proven; each has a board check ready in `tools/smu_metrics_check.py` (read only, sysfs, no
root; `--selftest` offline with its controls, 11 of 11 pass).

### Facts

- **The interface version matches; the layout is not the cause.** The header sets
  `MP1_DRIVER_IF_VERSION 0x8`; `smu_v11_0.h` `SMU11_DRIVER_IF_VERSION_Cyan_Skillfish 0x8`;
  `smu_v11_0_check_fw_version()` logs only on a mismatch (6.18). Bazzite's log
  (`captures/20261110-os-survey/survey.txt`) prints the line with both `0x00000008`, firmware
  `0x00580600` (88.6.0) (B; 7.2 prints it on every boot, `dev_info_once()` in `smu_cmn.c`). The header is byte-identical in 6.18.62
  and 7.2.11. (K)
- **The table.** `SmuMetrics_t` = `SmuMetricsTable_t Current`, `SmuMetricsTable_t Average`, then
  `SampleStartTime`, `SampleStopTime`, `Accnt` (`uint32_t` each, no comment in the header). The
  driver allocates `sizeof(SmuMetrics_t)` in VRAM and fetches it with `TransferTableSmu2Dram`
  (table id 6, `TABLE_SMU_METRICS`) through `smu_cmn_update_table()`. Units from the header's
  comments: clocks MHz, temperatures centi-degrees C, `Voltage[2]` mV, `Current[2]` mA, `Power[2]`
  mW (index 0 `VDDCR_VDD`, 1 `VDDCR_GFX`), **`CurrentSocketPower` mW as a `uint32_t`**. (K)
- **The caches.** `smu_cmn_get_metrics_table()` refetches when asked to bypass, or when more than
  `msecs_to_jiffies(1)` passed since the last fetch (one jiffy at `HZ=1000`, the image's
  `CONFIG_HZ`; Bazzite's `HZ` not read). Every fetch, bypass or not, refreshes the shared cached
  copy and its time. hwmon and `pp_dpm_*` go through the cache; `gpu_metrics` bypasses it. 7.2
  adds a second cache for the `gpu_metrics` output itself, `SMU_GPU_METRICS_CACHE_INTERVAL` 5 ms
  (`smu_driver_table_is_valid()` in `smu_sys_get_gpu_metrics()`); 6.18 has none. (K)
- **What goes where.**

  | Reader | Source field | Conversion |
  |---|---|---|
  | `gpu_metrics` `average_socket_power` (`uint16_t`) | `Current.CurrentSocketPower` (`uint32_t`, mW) | none: **stored modulo 65536** |
  | `gpu_metrics` `average_soc_power` / `average_gfx_power` (`uint16_t`) | `Current.Power[0]` / `[1]` (`uint32_t`, mW) | none: modulo 65536 |
  | `gpu_metrics` `average_core_power[i]` | `Average.CorePower[i]` | none |
  | `gpu_metrics` `average_*clk_frequency` / `current_*` | `Average.*` / `Current.*` (`uint16_t`) | none (`fclk` and `uclk` both from `MemclkFrequency`) |
  | hwmon `power1_input` | `Current.CurrentSocketPower` | 6.18: `(mW << 8) / 1000`, printed `power_2_mwatt(q) * 1000` uW; 7.2: mW, printed `q * 1000` uW |
  | hwmon `power1_average` | `Average.CurrentSocketPower` | the same |
  | hwmon `in0_input` / `in1_input` (`VDDGFX` / `VDDNB`) | `Current.Voltage[1]` / `[0]` | none (mV) |

  The `gpu_metrics` names say "average" but every power field but the cores' comes from the
  `Current` half. hwmon `temp1_input`, labelled "edge", reads `Current.GfxTemperature`, and
  the hotspot sensor (`AMDGPU_PP_SENSOR_HOTSPOT_TEMP`; `temp2_input` is "SOC15 dGPUs only" in
  `amdgpu_pm.c`) `SocTemperature`. The rail currents (`Current[2]`), `EdgeTemperature`, `C0Residency`
  and the three trailing words are not exported anywhere. (K)
- **6.18's hwmon power is coarse.** `power_2_mwatt()` reads the low byte of the 8.8 fixed-point
  watts as milliwatts, not as 1/256 W: the printed value is whole watts plus 0..255 mW, at most
  0.744 W under the true value (50.5 W prints 50.128 W; a value ending in 999 mW loses the most: 999 mW gives q = 255, printed 255 mW). 7.2 prints the firmware's mW exactly.
  The image runs 6.18. (K, arithmetic in the tool's selftest)

### Readings (H) and their board checks

- **H1, the wrap.** A `uint16_t` holds at most 65.535 W. Bazzite's PPT went from about 50 W idle
  to 118 W under the ALU load (`docs/BOARD-FACTS/machine-and-clock.md`): above 65.535 W the `gpu_metrics` socket
  power reads the power minus 65.536 W (118 W reads 52.464 W), so a load near that line reads
  values that jump by 65 W between samples. This is a cause of "unrelated values" by itself; it
  does not explain alternation at idle, if any was seen there (the raw samples of 2026-11-06 were
  not kept, only the conclusion). Check W pairs `gpu_metrics` with `power1_input` (the same
  `Current` field through the same fetch) and predicts the hwmon value exactly, per kernel, for
  each candidate `v + 65536 k`. Judged only above 65.535 W (a GPU load run by the author or the
  SDK track at the same time); at idle every pair must be "same" (the control that the pair
  reads one fetch).
- **H2, the `Average` window.** The trailing `SampleStartTime` / `SampleStopTime` / `Accnt` suggest
  the firmware accumulates the `Average` half over a window that each transfer closes. The board's
  "`power1_average` reads 0 right after a `gpu_metrics` read" fits it on all four counts: `temp1_input`
  fetches (window long), `gpu_metrics` bypasses the cache and fetches again at once (window near 0,
  `Average` 0), `power1_average` within the jiffy reads that cached fetch (0); 5 ms or more later
  it fetches with a longer window; without the `gpu_metrics` read in between it reads the
  `temp1_input` fetch; five reads in 1 ms are one cached fetch. Check A separates H2 from "the
  `gpu_metrics` path is special": with `power1_average` alone after a gap past the cache, H2
  predicts zeros, the other none; 50 ms is the control (no zeros, or no verdict).

### What this changes

1. **Power on the image comes from hwmon, never from `gpu_metrics`'s power fields** (wrap), and
   instantaneous socket power is `power1_input`; per-rail power (GFX, SoC) has no exported full-
   width reader. `tools/gpu_metrics.py` (SDK track) prints the wrapped fields and reads
   `power1_average` right after `gpu_metrics`: its power columns are suspect on both counts.
2. **Every reader shortens everyone's window (if H2).** On Bazzite `oberon-governor` reads
   `gpu_metrics` every 50 ms, each read a fetch, so any `Average` value there covers at most
   50 ms. On the image there is no governor; a PS5-like policy that reads power (B5, B6) should
   be the only reader and choose its window. `Accnt` and the two times would make the window
   explicit, but the driver exports none of them: a full-table reader needs a kernel change
   (a proposal, like B4) or the firmware's own table through the driver's debugfs, not looked at.
3. **B5 can start from `power1_input`** (`Current`, mW on 7.2, about 1 W on 6.18), sampled
   apart from any `gpu_metrics` read. Whether `Current` is an instant sample or a short firmware
   average is not stated anywhere (H; it bounds how fast a policy can react).

## The mailbox read tool (B2 / U9, 2026-11-13, offline)

`tools/smu_mailbox_read.py`, Ariel's own, for plan B3 only (the author present, after A5). Not
run. Sources: v6.18.62 from the build tree; v7.2.11 from git.kernel.org stable (the board's
Bazzite runs 7.2.11-ogc, whose `amd/pm` equals stable, A1).

### Facts (K)

- **The protocol** (`smu_cmn.c`, `smu_cmn_send_smc_msg_with_param` and `__smu_cmn_send_msg`;
  7.2: `__smu_msg_v1_send`, same order): under `smu->message_lock`, poll `C2PMSG_90` until
  non-zero, write `C2PMSG_90 = 0`, the argument to `C2PMSG_82`, the message index to `C2PMSG_66`,
  poll `C2PMSG_90` again, read the result from `C2PMSG_82` (`smu_cmn_read_arg`). The poll is
  `usec_timeout x 20` iterations of 1 us (`AMDGPU_MAX_USEC_TIMEOUT` 100000: about 2 s). Status
  `0` means busy (`-ETIME`), `1` OK, `0xFF/0xFE/0xFD/0xFC` fail / unknown / prerequisite / busy;
  any other value is `-EREMOTEIO` and marks the SMU hung (`SMU_FW_HANG`): every later driver
  message is refused until a reboot.
- **The registers**: `SOC15_REG_OFFSET(MP1, 0, mmMP1_SMN_C2PMSG_66 / _82 / _90)` = the MP1
  instance 0 segment 0 base (dwords, from IP discovery) + `0x282 / 0x292 / 0x29a` (all `BASE_IDX`
  0). The kernel exports that base in sysfs: `ip_discovery/die/0/MP1/0/base_addr` (first line),
  with `major` / `minor` / `revision` beside it (`amdgpu_discovery.c`).
- **amdgpu's own register file**: debugfs `dri/<n>/amdgpu_regs` (`amdgpu_debugfs.c`): the file
  position is the MMIO byte offset (`RREG32(*pos >> 2)`, writes `amdgpu_mm_wreg_mmio_rlc`); bit 23
  of the position takes `adev->pm.mutex` around the access (`pm_pg_lock`). No taint. Same in 7.2.
  It does not take `message_lock`; a transaction is several accesses, so nothing holds a lock
  across it. Debugfs writes are blocked under kernel lockdown (`debugfs_locked_down`); the
  board has no Secure Boot (`docs/BOARD-FACTS.md`), so no automatic lockdown.
- **The community's route taints the kernel.** `amd_node.c` (6.18 and 7.2) reserves the whole
  config space of every AMD host bridge for the kernel (`pci_request_config_region_exclusive`, "a
  few SMN index/data pairs ... shouldn't be accessed by user space"); a user write there logs
  "Unexpected write to kernel-exclusive config offset" once and taints `TAINT_USER` (`pci-sysfs.c`).
  The community tools write `0xB8` / `0xBC` of `0000:00:00.0` through sysfs, so they hit this. The
  kernel's own SMN user pair is `0x60` / `0x64` (`amd_smn_read`), with a debugfs (`amd_smn`) only
  under the boot parameter `amd_smn_debugfs_enable`, whose writes taint `TAINT_CPU_OUT_OF_SPEC`.
- **The read messages' argument**: not in the kernel. The community governor (`cyan-skillfish-
  governor` `34cea69`, `src/smu/api/queue0.rs`) sends `QueryGfxclk`, `GetGfxFrequency` and
  `GetGfxVid` with argument 0 and reads the result as-is; it converts `GetGfxVid`'s result with
  1.55 V - 6.25 mV x code (R), the SVI2 formula the kernel uses in powerplay
  (`smu_helper.c convert_to_vddc`: `(6200 - vid x 25) / 4`). It does not wait for a non-zero
  response before writing, and it also clears `C2PMSG_83` (an `arg_high` the 6.18 driver does
  not use).

### The tool's form

- Path: `amdgpu_regs` with `pm_pg_lock`, the MP1 base and version (11.0.8, else refused) from the
  kernel's discovery: the driver's own registers through the driver's own file, no taint, no
  value typed from a disassembly. The community's SMN addresses are a cross-check only (the low
  bits `0xA08 / 0xA48 / 0xA68` agree; selftest).
- Messages: only `0x0F`, `0x37`, `0x38`, argument 0, the kernel's order; refused before any
  access for any other ID (control: `0x39`, `0x0E`, `0x3B` touch nothing).
- Refusals: not root; lockdown not `none`; a known SMU user alive (governors, `amdgpu_top`,
  `sensors`, LACT, CoolerControl, nvtop, radeontop, MangoHud, Ariel's own `gpu_metrics.py` and
  `smu_metrics_check.py`: a list, not a proof that nothing else reads); `C2PMSG_90 = 0` before
  the write (a message in flight); no `--author-present` (only `--probe` runs without it: it
  reads the three registers and writes nothing, and only reports the SMU users alive, since
  reads cannot collide with the driver's writes).
- Stops at the first status other than OK, or after 2 s with no answer, and sends nothing more.
  Reports the kernel's taint before and after (expected unchanged).
- Selftest: 27 checks against a fake firmware (order, refusals, timeout, status names, offsets,
  SVI2, lockdown, `/proc` scan, discovery, debugfs choice), each refusal with its control.

### The race that remains (H, from the code)

If the driver starts a message inside the tool's transaction (between its write of `C2PMSG_90 =
0` and the firmware's answer), the driver's first poll sees 0 and waits up to 2 s for the tool's
answer, then sends its own: normally only a delay. If the driver writes between the tool's
argument and message writes, the tool's message carries the driver's argument and the driver's
own message waits on it. Neither path writes a value outside `0 / 1 / 0xFx` to the response, so
the driver's `-EREMOTEIO` (the hung state) needs the firmware itself to answer something else.
The refusal of known readers and the author's stopped governor make the window rare, not
impossible; `journalctl -k` after the run shows any `SMU: I'm not done with your ...` line.

### Board order for B3 (author present, after A5)

1. `--probe` (reads only): `C2PMSG_90` a known status and `C2PMSG_66` a driver message index
   (below `0x3E`, `PPSMC_Message_Count`) prove the offsets are the mailbox. If not: stop.
2. The U9 run of `research/bc250-gpu-clock-plan.md` (governor stopped, no reader, clocks set
   through `pp_od_clk_voltage`, then one tool run per point beside the calibration kernel).
3. `journalctl -k` and `/proc/sys/kernel/tainted` after.
