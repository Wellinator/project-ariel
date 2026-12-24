# Proposal: the GPU's power telemetry on the ArielOS image, a kernel patch for reading (2026-11-27)

Status: **approved 2026-11-27** (the author: "Prossiga", which approves the recommended options:
1A, 2A, To decide 3 yes, To decide 4 yes, each first send a run of its own with the author's
go-ahead). Proposed the same day. Power track step S5
(`research/bc250-ps5-power-model.md`, section 6; `TODO/power.md`). Not an SDK API change: no
title sees any of it (the console contract, `docs/ROADMAP.md`). It is a proposal because it
carries a patch to the image's kernel and sends firmware messages the kernel has never sent
(`docs/SESSION-CONTROL.md` 2.6).

## What is needed

The PS5's clock model needs two readings that the BC-250's kernel does not give
(`research/bc250-ps5-power-model.md`, section 2, P1 and P2):

1. **The clock in effect, from the firmware.** `pp_dpm_sclk`, `freq1_input` and `gpu_metrics`
   `current_gfxclk` read 2-100 MHz, `average_gfxclk_frequency` about half the clock
   (`research/bc250-ps5-power-model.md`, section 2, P1; `docs/BOARD-FACTS/machine-and-clock.md`). The one sensor that works, S3's `s_memtime` /
   `s_memrealtime` ratio, costs GPU work. Candidate C3 (power model, section 4) is the firmware's
   own answer, which a policy in the kernel or the system could read with no GPU work.
2. **The firmware's whole metrics table at full width**: per-rail power (`Power[1]` =
   `VDDCR_GFX`), currents, and the sample window (`SampleStartTime`, `SampleStopTime`, `Accnt`).
   This is what the power model (P2) is fitted against. Today the driver wraps the powers to
   16 bits in `gpu_metrics` and does not export the rails or the window at all.

S6 then builds the patch into the image and judges C3 against S3's sensor. That judgment has its
own pre-registered design, written before its runs, so it is not part of this proposal.

## Facts from the sources (read 2026-11-27)

Kernel: v6.18.62, the image's own build tree (`linux-6.18.62`, Buildroot, the `ariel-os-build`
volume), under `drivers/gpu/drm/amd/`. K = first-party code, R = community reverse engineering,
B = the board, H = a hypothesis.

| Fact | Source |
|---|---|
| The firmware lists `QueryGfxclk` 0x0F, `GetGfxFrequency` 0x37, `GetGfxVid` 0x38, `ForceGfxFreq` 0x39, `UnForceGfxFreq` 0x3A; message count 0x3E | K, `pm/swsmu/inc/pmfw_if/smu_v11_8_ppsmc.h` lines 47, 68-71, 75 |
| The driver maps 11 messages only; 0x0F and 0x37 are not among them | K, `pm/swsmu/smu11/cyan_skillfish_ppt.c` lines 69-80 (`cyan_skillfish_message_map`) |
| The driver's generic message `SMU_MSG_GetGfxclkFrequency` exists already. Van Gogh (`vangogh_ppt.c` lines 100, 729, firmware 0x1B) and SMU 13.0.5 (`smu_v13_0_5_ppt.c` lines 79, 616) map it to their own firmware's message and send it with argument 0, reading the answer as the current GFX clock in MHz for the current level of `pp_dpm_sclk` only (Van Gogh's `print_clk_levels`). Their `AMDGPU_PP_SENSOR_GFX_SCLK` does not use the message: Van Gogh's reads the metrics table (`METRICS_CURR_GFXCLK`, `vangogh_ppt.c` lines 1542-1546), and 13.0.4, 13.0.5 and Yellow Carp read `METRICS_AVERAGE_GFXCLK`; no swsmu chip sends a message for that sensor. The older powerplay drivers do: Raven's `smu10_hwmgr.c` answers `AMDGPU_PP_SENSOR_GFX_SCLK` with `PPSMC_MSG_GetGfxclkFrequency` x 100 (lines 1316-1321), and vega10 (lines 3991-3996) and smu7 (lines 4139-4143) send their own clock messages | K, `pm/swsmu/inc/smu_types.h` line 162; the files named (`pm/swsmu/`, `pm/powerplay/hwmgr/`) |
| There is no generic `SMU_MSG_QueryGfxclk`: reading 0x0F needs one new entry in `SMU_MESSAGE_TYPES` | K, `smu_types.h` (`__SMU_DUMMY_MAP` list, no such name) |
| `freq1_input` (hwmon), `AMDGPU_INFO_SENSOR_GFX_SCLK` (the DRM info ioctl) and `amdgpu_pm_info` all read `AMDGPU_PP_SENSOR_GFX_SCLK`. On this chip that sensor is `metrics->Current.GfxclkFrequency` x 100, the field that reads 2-100 MHz | K, `amdgpu_pm.c` lines 3407-3421 and 4818, `amdgpu/amdgpu_kms.c` lines 1132-1138, `cyan_skillfish_ppt.c` lines 141-143 and 201-206; B, BOARD-FACTS |
| The `c` write's default clock (`r`) and `OD_SCLK` also come from `METRICS_CURR_GFXCLK` | K, `cyan_skillfish_ppt.c` lines 302, 377 |
| **`pm_metrics`** is an upstream sysfs file (`AMDGPU_DEVICE_ATTR_RO(pm_metrics)`): one snapshot of the firmware's metrics table, raw, after a 16-byte `amdgpu_pmmetrics_header` (`structure_size`, `pad`, `mp1_ip_discovery_version`, `pmfw_version`, `pmmetrics_version`). It is hidden when the chip has no `get_pm_metrics`, or power management or DPM is not enabled (`-EOPNOTSUPP`), and read under `adev->pm.mutex` | K, `amdgpu_pm.c` lines 1703-1730, 2538; `swsmu/amdgpu_smu.c` lines 3687-3699; `amdgpu_dpm.c` lines 1480-1495; `include/kgd_pp_interface.h` lines 1596-1608 |
| Its only implementation, `smu_v13_0_6_get_pm_metrics`, fetches the table bypassing the cache, copies it raw after the header, fills the header from `amdgpu_ip_version(MP1)`, `smu_cmn_get_smc_version` and the table's `version`, and returns the size | K, `pm/swsmu/smu13/smu_v13_0_6_ppt.c` lines 784-817 |
| `SmuMetrics_t` here is 244 bytes: `Current` (116) at 0, `Average` at 116, `SampleStartTime` at 232, `SampleStopTime` at 236, `Accnt` at 240; in each half `Power[2]` (mW) is at 96 and `CurrentSocketPower` (mW, `uint32_t`) at 104 | K, `smu11_driver_if_cyan_skillfish.h` lines 39-77; offsets from gcc on that header (2026-11-27) |
| `cyan_skillfish_tables_init` sets the metrics table's size and never its `version` (so it is 0) | K, `cyan_skillfish_ppt.c` lines 87-114 before the patches (`cyan_skillfish_tables_init`) |
| `smu_cmn_get_metrics_table(smu, buf, true)` fetches with `TransferTableSmu2Dram` and copies `size` bytes to `buf`; every message goes through the one mailbox under `smu->message_lock`; an unknown status marks the SMU hung (`SMU_FW_HANG`) until a reboot | K, `smu_cmn.c` lines 1027-1055 (the fetch), 332-333, 378, 448-449, 471 (`SMU_FW_HANG` and the refusal of later sends); `research/bc250-power-management.md`, "The mailbox read tool" |
| Each fetch may close the firmware's `Average` window (H2), so every reader shortens everyone's window | H, `research/bc250-power-management.md`, "Readings (H)" |
| The community governor sends `QueryGfxclk`, `GetGfxFrequency`, `GetGfxVid` with argument 0 on the same mailbox and reads the result as-is (`GetGfxFrequency` as MHz, written over `freq1_input`) | R, `cyan-skillfish-governor` `34cea69`, `src/smu/api/queue0.rs` (`research/bc250-power-management.md`) |
| What 0x37 and 0x0F answer is not stated in any first-party source. Their names, and Van Gogh's use of its own `GetGfxclkFrequency`, are evidence, not proof | H |
| S4: a 1000 -> 2000 change ramps over 22.5-22.9 ms after the `c` write returns, and a step down is immediate | B, `research/bc250-power-clock-switch/runs-amendment-4.md` |
| Kernel patches go in `BR2_GLOBAL_PATCH_DIR` = `os/br2-external/patches` (`patches/linux/` holds only `linux.hash` today) | `os/br2-external/configs/arielos_defconfig` line 6 |

## What is closest to the PS5

On the PS5 the system owns the clock; the SoC reads activity counters and estimates power from
them with a reference chip's model (not measured, not from temperature); the title never sees
either (power model, section 2; Cerny 2020, level 3, not yet in
`docs/PS5-ALIGNMENT.md`'s table). The closest the BC-250 can come:

- the readings come **from the firmware itself, through the one owner of its mailbox (the
  driver)**, never from a second user-space writer on the same registers (the community's route
  races the driver and taints the kernel);
- they take **the kernel's existing forms** (`pm_metrics`; Van Gogh's form for the current
  level of `pp_dpm_sclk`; Raven's `smu10_hwmgr.c` form for the sensor, To decide 3). The one
  interface of Ariel's own is patch 1's debugfs reader, for S6 only;
- measured power is used to build and check the model only, never by the policy (power model,
  section 5), as the PS5 estimates power rather than measuring it;
- the title sees none of it.

## Options

### 1. The full metrics table

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **`get_pm_metrics` for cyan_skillfish, in the 13.0.6 form**: fetch bypassing the cache, the raw 244 bytes after the 16-byte header (`structure_size` 260, `pmfw_version` from the firmware, `pmmetrics_version` the table's `version`, 0 as the kernel leaves it). The upstream `pm_metrics` file then appears | Upstream's own form, nothing invented; every field at full width, the window words included; a short patch (one function, one `ppt_funcs` line) | Each read is a firmware transfer and (H2) closes the `Average` window: the policy should be its only reader (S9) |
| B | Widen `gpu_metrics` (a new `gpu_metrics_v2_x` with 32-bit powers and the rails) | Tools that read `gpu_metrics` would see it | A new layout of Ariel's own in a versioned ABI; the window words still missing; larger patch |
| C | Read the table from user space through `amdgpu_regs` debugfs (the mailbox read tool, B2) | No kernel patch | Races the driver on the mailbox (no lock held across a transaction); root and debugfs; the opposite of "one owner" |

### 2. The clock messages

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Two patches, in order.** Patch 1 (for S6): map `SMU_MSG_GetGfxclkFrequency` to 0x37 (Van Gogh's form) and a new `SMU_MSG_QueryGfxclk` to 0x0F, both argument 0, and add **one read-only debugfs file** `amdgpu_smu_gfxclk` (in the DRM device's debugfs directory) that sends both and prints the two raw 32-bit answers and their status. No existing reading changes. Patch 2 (only if S6 judges 0x37 to be the clock): the current level of `pp_dpm_sclk` comes from 0x37, exactly as on Van Gogh; the debugfs file is removed. `AMDGPU_PP_SENSOR_GFX_SCLK` (`freq1_input`, the info ioctl, `amdgpu_pm_info`) too, in Raven's form, by To decide 3 | Nothing claims to be the clock before S6 proves it (G3); patch 2 is the kernel's own form (Van Gogh, Raven); S6 can judge both messages against the same sensor, with the ramp as the control | Two patches to carry; one debugfs file of Ariel's own for one step |
| B | One patch straight to a final form: `pp_dpm_sclk` (and, by To decide 3, the sensor) from 0x37, 0x0F not mapped | One patch | The sysfs clock would change meaning before any proof; 0x0F never judged; if 0x37 is not the clock, a second wrong reading replaces the first |
| C | No clock patch: keep S3's sensor (GPU work) as the only reading | No firmware message the kernel never sent | Every reading costs a dispatch; a policy in the kernel cannot use it |

`GetGfxVid` (0x38) is left out: `OD_VDDC` already reads the measured GFX voltage
(`Current.Voltage[1]`), and the voltage is fixed at 1000 mV.

## Safety of the board run (for S6, not run here)

- The messages go under `smu->message_lock`, as every driver message does. The community
  governor sends them routinely on the same mailbox (R), so the firmware is known to accept them.
- An answer the driver does not know marks the SMU hung until a reboot (K). The board is on the
  smart plug, so the author can power-cycle it; the first read is a run of its own, with the
  author's go-ahead.
- Patch 1 writes nothing to the firmware: 0x0F and 0x37 are read messages with argument 0, and
  `get_pm_metrics` is a table transfer. Whether 0x0F has a side effect is not known (H). Its
  first send is therefore a run of its own, with the kernel log read after it.

## Steps and checks

1. The patches in `os/br2-external/patches/linux/` (patch 1 for 1A + 2A's first part), each one
   built in `ariel-os-builder`, with a compile-time check that `sizeof(SmuMetrics_t)` is 244 (the
   control: the check fails when the header is changed by one field).
2. `tools/pm_metrics_read.py` (read only, no root for `pm_metrics`): it parses the header and the
   table, refuses a `structure_size` other than 260, and has an offline `--selftest` with its
   controls (a short file, a wrong size, a byte-swapped header).
3. Offline: the image builds; the QEMU test has no amdgpu, so the file is absent, and that is
   checked as expected.
4. S6 (its own design, pre-registered): on the board, `pm_metrics` read at idle and under the ALU
   load (the rails sane against `power1_input`); `amdgpu_smu_gfxclk_freq` and `amdgpu_smu_gfxclk_query` (split 2026-11-27, R0-A of the S6 design) judged against S3's sensor
   at 1000 / 1250 / 1500 / 1750 / 2000 MHz, under load, and across the 1000 -> 2000 ramp (a
   reading that follows the request jumps at `t1`; the clock ramps for about 22 ms).
5. Patch 2 only after S6's verdict, with its own review.

## To decide

1. The full table: **1A** (`get_pm_metrics`, the upstream `pm_metrics` file), 1B (a wider
   `gpu_metrics`) or 1C (user space through `amdgpu_regs`).
2. The clock: **2A** (patch 1 with a debugfs reader of 0x37 and 0x0F for S6; patch 2, Van
   Gogh's `pp_dpm_sclk` form, only after the verdict), 2B (straight to a final form) or 2C (no
   clock patch).
3. After S6, should patch 2 also make `AMDGPU_PP_SENSOR_GFX_SCLK` (`freq1_input`, the info
   ioctl, `amdgpu_pm_info`) send 0x37? **Recommended: yes**, in Raven's form (`smu10_hwmgr.c`:
   the message's MHz x 100): every reader of the clock is then right, none reads the wrong field.
   Its cost: one mailbox transaction under `message_lock` per read, by any tool (as on Raven).
   No: the sensor keeps the metrics field (the swsmu chips' form), and only `pp_dpm_sclk` is
   right.
4. May S6 send 0x0F and 0x37 on the board (each first send a run of its own, with the author's
   go-ahead; a hang costs a power cycle)?
