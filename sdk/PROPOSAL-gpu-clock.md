# Proposal: the GPU clock on the ArielOS image (2026-11-13)

Status: **approved 2026-11-13** (the author: "Gostei da proposta...", then "Sim, aprovar tudo"):
1A, 2A, 3A, and To decide 3 answered yes (the board's own 1000 mV is within the voltage rule;
`docs/DECISIONS.md`). Steps and checks 1-3 implemented 2026-11-13 (the plan's A3, image 0.4-dev,
`os/README/hardware.md` "The GPU clock"); Bazzite read 2026-11-13: it does **not** set the bit (mask
`0xfff7bfff`, no `amdgpu` argument), yet has `pp_od_clk_voltage` (its ogc kernel; the facts
row below said "Bazzite must set it": refuted, the image's own mask unchanged); **amendment 1
(2026-11-13, approved and implemented, option A): the bit is not needed on mainline either, the
image keeps the kernel's default mask** (the facts row
missed `smu->is_apu`); the board's proof is the plan's A5 (`research/bc250-gpu-clock-plan.md`). Image 0.4, first item (`TODO/part1-phase6-image.md`, "Image
0.4: the launcher can run"). Not an SDK API change: the title never sees the clock (the console
contract, `docs/ROADMAP.md`); a proposal because it decides what the system writes to the GPU's
power management, and the author's rules on clock and voltage apply (`docs/DECISIONS.md`,
2026-11-06).

## What is needed

On Bazzite the GPU clock comes from `oberon-governor`, a user-space daemon. The image has none:
on the third board boot the GPU sat at `auto`, 899 mV, 55 W idle, and the clock it would run work
at is not known (`docs/BOARD-FACTS/sound-titles-image.md`, "The image's third board boot"). Before any GPU work on
the image (the launcher, image 0.4 step 6) the clock state must be known, and stay known when
nobody is at the board.

## Facts from the sources (read 2026-11-13)

| Fact | Level, source |
|---|---|
| `oberon-governor` is MIT (Copyright 2024 Alexander Warnecke), C++20, about 400 lines; needs `libdrm`, `libdrm_amdgpu` and `yaml-cpp` (fetched by CMake `FetchContent` from `yaml-cpp`'s `master`, not pinned); a systemd unit (`Restart=on-failure`, `RestartSec=5`) | 1, `gitlab.com/mothenjoyer69/oberon-governor` commit `7e13da6` (2025-11-13): `LICENSE`, `CMakeLists.txt`, `init/oberon-governor.service.in` |
| **How it sets the clock:** it writes `vc 0 <MHz> <mV>` then `c` to `/sys/class/drm/<node>/device/pp_od_clk_voltage`. Two operating points from `/etc/oberon-config.yaml`: point 0 = (frequency min, voltage min), point 1 = (frequency max, voltage max); on the board (1000, 1000) and (2000, 1000) | 1, same commit, `src/oberon.cpp` `Oberon::setOpp()`, `Oberon::opps[]`; the board's yaml (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock") |
| **Its policy:** a sampling thread reads `GRBM_STATUS` (`0x8010`, bit 31 `GUI_ACTIVE`) every 5 ms through `amdgpu_read_mm_registers` over a 100 ms window; every 50 ms: load >= 40 % jumps to point 1, load < 20 % for 1 s steps down one point; `temperature_gfx` >= 95 C or `temperature_soc` >= 90 C forces point 0 for 5 s. Point 0 is written at start and at exit | 1, same commit, `src/governor.cpp`, `src/governor.hpp`, `src/oberon.cpp` |
| The kernel side (6.18, `cyan_skillfish_ppt.c`): `vc 0 S V` stores the pair (S in 1000-2000 MHz, V in 700-1129 mV, else `-EINVAL`); `c` sends the SMU `RequestGfxclk(S)` and then `ForceGfxVid((1550 - V) * 160 / 1000)`; `r` stores the default clock and a magic voltage, after which `c` sends `RequestGfxclk(default)` and `UnforceGfxVid` (the voltage back to the firmware). **There is no way to request a clock without a voltage in `vc`** (`size != 3` is refused) | 1, kernel v6.18 `drivers/gpu/drm/amd/pm/swsmu/smu11/cyan_skillfish_ppt.c` `cyan_skillfish_od_edit_dpm_table()` |
| The "default" clock of `r` is `METRICS_CURR_GFXCLK` read once when DPM starts: the field that reads 2-100 MHz on this board (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock"); a default below 1000 makes `c` fail its range check. So `r` + `c` probably fails here: **not verified**, a board check | 1, same file, `cyan_skillfish_is_dpm_running()`, `PP_OD_COMMIT_DPM_TABLE` |
| **Refuted 2026-11-13, amendment 1** (the file exists on this chip without the bit, `smu->is_apu`): `pp_od_clk_voltage` exists only with overdrive on: `amdgpu.ppfeaturemask` with bit `PP_OVERDRIVE_MASK` (`0x4000`); the default mask `0xfff7bfff` has it off. With it on, amdgpu taints the kernel (`TAINT_CPU_OUT_OF_SPEC`) and prints "Overdrive is enabled, please disable it before reporting any bugs unrelated to overdrive." The image's command line (`console=ttyS0,115200 console=tty0`) does not set it, so the file is probably absent on the image (not read on the third boot: a board check). Bazzite must set it, since the governor runs (its `/proc/cmdline` not recorded: a board check) | 1, kernel v6.18 `amdgpu_drv.c` (`amdgpu_pp_feature_mask`, `amdgpu_init()`), `amd_shared.h`, `swsmu/amdgpu_smu.c` `smu_set_funcs()`, `amdgpu_pm.c` `pp_od_clk_voltage_attr_update()`; `os/kernel/arielos.fragment` |
| Reading `pp_od_clk_voltage` gives `OD_SCLK` and `OD_VDDC` from the SMU metrics (`METRICS_CURR_GFXCLK`, `METRICS_VOLTAGE_VDDGFX`) and the fixed `OD_RANGE`: the `OD_SCLK` line is the same non-clock field as `pp_dpm_sclk`'s middle line | 1, same file, `cyan_skillfish_print_clk_levels()` |
| The kernel refuses `power_dpm_force_performance_level manual` on this board; under the governor's `auto` the same work runs in two states 2x apart; locked at 1000 MHz the ALU calibration kernel gives R = 18181.4 us (-0.03 % / +0.04 %); no sensor reads the clock | 1, the board (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock") |
| Every Phase 4 / 5 lock ran on the governor's own pairs: (1000 MHz, 1000 mV) and, assisted, (2000 MHz, 1000 mV). The voltage has been 1000 mV under every load the board ran on Bazzite; 899 mV is what the firmware picked on the image idle | 1, the board (`docs/BOARD-FACTS.md`) |
| The PS5's GPU clock is not fixed either: constant power, frequency varying with the workload (up to 2.23 GHz), set from workload activity and not from temperature, the same on every console, never by the title; **locked profiles exist on dev kits** for optimisation, retail titles always run the variable clock | Sony's public description (Cerny, "The Road to PS5", 2020) and Sony's statement quoted by Igor's Lab (`igorslab.de`, "the clock rates of PS5 are fully automatic set"); press, not in the evidence table |
| The PMFW has messages the kernel does not use: `GetGfxFrequency` (0x37), `ForceGfxFreq` / `UnForceGfxFreq` (0x39 / 0x3A), `QueryGfxclk` (0x0F), `GetGfxVid` (0x38), WGP and CPU-clock messages. The community reaches them over the SMN index / data pair (host bridge config `0xB8` / `0xBC`); its "queue 0" is the kernel's own mailbox (C2PMSG 66 / 82 / 90), shared without the driver's lock | kernel v6.18 `smu_v11_8_ppsmc.h`, `smu_v11_0.c`; third-party `bc250_smu` and `cyan-skillfish-governor` (MIT): `research/bc250-power-management.md` |

## What is closest to the PS5

On the PS5 the system owns the clock and the title never touches it; the frequency is
deterministic (the same work, the same clock on every console). A load-following daemon like
`oberon-governor` is the opposite of deterministic on this board (two states 2x apart for the same
work). Ariel has no model of the PS5's power-based policy, and no sensor that reads the clock, so
the deterministic choice it can prove is a **fixed state set by the system**; the title's profile
at launch (the contract's "fixed clock for the title") is the same mechanism with another pair.

## Options

### 1. Who sets the clock

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Ariel's init writes one fixed state at boot**: `vc 0 <MHz> <mV>` then `c` to `pp_od_clk_voltage`, the same two writes the governor makes, once, no daemon. It logs what it wrote and reads `pp_od_clk_voltage` back (`OD_VDDC` is a real reading of the voltage the SMU reports). `amdgpu.ppfeaturemask` gets bit `0x4000` on the kernel command line (`CONFIG_CMDLINE`). Later the title-launch profile is the same write with another pair, and back at exit | Deterministic; the state every Phase 4 lock ran at; nothing to fight it; no C++ / yaml-cpp in the image; a few lines of shell in the init | The kernel is tainted "CPU out of spec" (as Bazzite must be); no thermal fallback of the governor's kind: at 1000 MHz none is needed (its fallback *is* point 0), a 2000 MHz profile needs one (with that profile, later) |
| B | Package `oberon-governor` in Buildroot (C++ toolchain, `yaml-cpp` pinned instead of `master`, an init script in place of the systemd unit) | The same behaviour as Bazzite: the same numbers the author knows; its thermal fallback | Not deterministic (two states 2x apart for the same work: what Phase 4 had to lock around); a daemon fighting any lock unless stopped; C++20 + yaml-cpp in the image; the yaml format to keep |
| C | Leave the firmware's `auto` (no overdrive) | No taint; nothing written | Clock and voltage unknown (899 mV idle); a timing run is meaningless; the contract's fixed clock impossible without overdrive anyway |
| D | The PMFW's own `ForceGfxFreq`, in one of two forms: (i) from user space on the SMN pair like the community; (ii) a small kernel patch mapping `ForceGfxFreq` / `GetGfxFrequency` in `cyan_skillfish_ppt.c`, so the messages go through the driver's lock | No overdrive taint; `GetGfxFrequency` may give the first clock reading (to be judged against the calibration kernel); (ii) is the clean form | (i) a second writer on the driver's mailbox, unsafe; (ii) a kernel patch to carry; both: message meanings from reverse engineering only, voltage still to choose (`ForceGfxVid`) or left to the firmware (unknown) |

Ranking against the PS5: the PS5's retail model (power-based, deterministic) is out of reach until
Ariel measures power against clock per workload on this board (`research/bc250-power-management.md`,
"What this changes", 4). Its dev-kit locked profile is what 1A + 2A give: a system-set fixed clock
for measuring. 1D is a later step for the same fixed clock, worth it if `GetGfxFrequency` proves
to read the clock.

### 2. The state written at boot

| | Pair | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **1000 MHz, 1000 mV**: the governor's point 0 from the board's own yaml | The author's ceiling of 2026-11-06 (no lock above 1000 MHz unless the author is at the board); the measured R = 18181.4 us proves it; idle power as the governor's idle | Half the GPU's speed for the launcher (it needs far less) |
| B | 2000 MHz, 1000 mV | Full speed | Above the author's ceiling: only with the author at the board; unattended boots would run it |
| C | `r` then `c` (the kernel's default clock, the firmware's voltage) | No voltage chosen by Ariel | The default is the bogus `CURR_GFXCLK` field: `c` probably fails its range check; even if it passes, the clock is unknown |

**On the voltage.** The interface takes no clock without a voltage, so writing any clock writes a
voltage. Option 2A writes **only the value the board has always run at under Bazzite's governor**
(1000 mV, from the board's own yaml), never a new one; the project's rule "never touch voltage"
(`docs/DECISIONS.md`, 2026-11-06) read as "never choose a voltage of our own". This reading is the
author's to confirm (To decide, 3).

### 3. Where the pair lives

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | A small text file in the system part of the image (`/usr/lib/arielos/gpu-clock`, `MHZ MV`), built in; the init refuses a pair outside the kernel's range or with a voltage other than 1000 (a check, not a policy) | The pair is part of the system that an update replaces; one place to change; the refusal keeps a typo from reaching the SMU | Changing it means a new image (fine until the UI owns the hardware settings, `docs/MINI-SYSTEM.md`, "Hardware control") |
| B | On the data partition | Changeable without a new image | A user file that can hold any voltage: against the rule above; the system / data split says system settings belong to the system |

## The proof (no sensor reads the clock)

1. Offline: the QEMU test cannot see a GPU; the selftest checks the init's parsing and refusals
   (a pair out of range and a voltage other than 1000 must be refused: the controls).
2. On the board, read only (`gfx-ok`), when the author announces it: on Bazzite, `/proc/cmdline`
   (the `ppfeaturemask`) and `pp_od_clk_voltage`; on the image 0.4, the init's log (the two
   writes, their return codes, `OD_VDDC` after) and `pp_od_clk_voltage` present.
3. With the author at the board (image 0.4 step 6, before the launcher): the ALU calibration
   kernel (`tests/perf/calib.h`) must time within 1 % of R = 18181.4 us; that proves 1000 MHz. Its
   control: the same case judged against R / 2 must fail (as in `20261106-101851-phase4-clock`).

## Steps and checks

1. (Replaced by amendment 1: no mask on the command line.) The kernel command line gets `amdgpu.ppfeaturemask=<0xfff7bfff | 0x4000>` = `0xfff7ffff`
   (the default with only the overdrive bit added; not Bazzite's mask unless the board check
   shows it is the same); `first-boot-check.py` accepts the taint line as expected.
2. The init's clock stage, after amdgpu is up: read the pair, check it, write `vc` and `c`, log
   the result and `OD_VDDC`; on any failure log it and leave the firmware's state (never retry
   with another value). The stage's markers in the serial log, checked by the QEMU test as
   "skipped: no amdgpu".
3. The selftest's controls (above); `os/README/hardware.md` and `docs/BOARD-FACTS.md` say what the image
   writes and why.

## To decide

1. Who sets the clock: **1A** (Ariel's init, one fixed state, no daemon), 1B (package
   `oberon-governor`), 1C (firmware `auto`) or 1D (the PMFW's `ForceGfxFreq`; a board test of
   `GetGfxFrequency` first, research table row 1).
2. The state at boot: **2A** (1000 MHz, 1000 mV), 2B (2000 MHz) or 2C (`r` + `c`).
3. The voltage: is writing the board's own 1000 mV (the value Bazzite's governor always wrote)
   within the rule "never touch voltage"? If not, only 1C is left, and the image cannot have a
   known clock.
4. Where the pair lives: **3A** (built into the system part) or 3B (data partition).

## Amendment 1: the overdrive bit is not needed (2026-11-13)

Status: **approved 2026-11-13, option A** (the author: "Prossiga"); implemented the same day:
the bit dropped, the init reports the mask, `first-boot-check.py` check 8 and the QEMU test turned
around, with a control (the bit's mask and line added to the log fail); `build`, `test` and
`selftest` pass. The board's proof waits for the next boot. Found offline by the plan's A1
(`research/bc250-power-management.md`, "The `ogc` kernel and `pp_od_clk_voltage`").

| Fact | Source |
|---|---|
| The `ogc` kernel (`github.com/OpenGamingCollective/linux`, tag `v7.2.11-ogc4`, Bazzite's `7.2.11-ogc4.1`) changes nothing under `drivers/gpu/drm/amd/pm/` against stable `v7.2.11`; its only amdgpu change is the `iommu_perfopt` parameter | K, GitHub compare `gregkh:v7.2.11...v7.2.11-ogc4` |
| `pp_od_clk_voltage_attr_update()` keeps the file when `amdgpu_dpm_is_overdrive_supported()`, which is `smu->od_enabled \|\| smu->is_apu`; `cyan_skillfish_set_ppt_funcs()` sets `is_apu = true`. So the file exists on the BC-250 with the default mask, in v6.18.62 and in v7.2.11 alike | K, `amdgpu_pm.c`, `amdgpu_dpm.c`, `swsmu/smu11/cyan_skillfish_ppt.c` |
| The write path (`smu_od_edit_dpm_table()`, `cyan_skillfish_od_edit_dpm_table()`) checks no overdrive flag; on this chip the bit only sets `od_enabled` (unused by its path) and taints the kernel ("Overdrive is enabled", `TAINT_CPU_OUT_OF_SPEC`) | K, `amdgpu_smu.c`, `amdgpu_drv.c` `amdgpu_init()` |
| Bazzite: mask `0xfff7bfff`, no taint S, the file present, the governor's writes working since Phase 4 | B, `docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock" |

**Options**

| | What | Cost |
|---|---|---|
| **A** (recommended) | **Drop the bit**: the command line back to `console=ttyS0,115200 console=tty0`; the kernel's default mask, as Bazzite runs. `first-boot-check.py` check 8 and the QEMU test's boot1 check turn around: no "Overdrive is enabled" line, `ppfeaturemask` = `0xfff7bfff`; the clock stage unchanged | One rebuild; the claim "the file exists without the bit" on the image's own kernel proven on the next board boot (read only) |
| B | Keep `0xfff7ffff` | A taint and a warning line in every log for nothing; a mask that differs from the kernel's default with no reason left |

A is the closest to the PS5 model in the only sense that applies: the system sets nothing it does
not need (the console has no "out of spec" mode), and it matches what the board has run all along.

**The proof.** On the next boot of an image built with A (read only, `gfx-ok`): `ppfeaturemask`
= `0xfff7bfff` (the control: it shows the bit really is off, so the file was not made by the
bit), no "Overdrive is enabled" line, `pp_od_clk_voltage` present, and the clock stage's two
writes returning success with `OD_VDDC` read after. If the file is absent, the image goes back to
B in one commit (a kernel fact the source reading missed, recorded in `docs/BOARD-FACTS.md`).

**To decide**

1. **A** (drop the bit) or B (keep it).
