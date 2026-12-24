# The GPU clock on ArielOS: the plan (2026-11-13)

What this stage has to solve, what makes it hard, what is not known, and the order in which it
gets found out. Facts and sources: `research/bc250-power-management.md` (the survey and its
review), `sdk/PROPOSAL-gpu-clock.md` (the options, waiting for the author),
`docs/BOARD-FACTS/machine-and-clock.md` ("GPU clock"), `docs/BOARD-FACTS/sound-titles-image.md` ("The image's third board boot").

## 1. The goal, split in two

| | Goal | Needed for | Status |
|---|---|---|---|
| **G1** | **A known, fixed GPU clock on the image**, set by the system, proven by the calibration kernel, safe unattended | image 0.4: the first launcher run (the console contract's "fixed clock for the title"; the author's rule: no GPU work on the image with the clock state unknown) | the critical path |
| **G2** | **The best the BC-250 can do, the PS5's way**: a deterministic clock policy owned by the system (the PS5's retail model: constant power, frequency from the workload), a clock reading, higher clocks for titles | polish; the hardware-control features the system takes over from the BC-250 Control Center (`docs/MINI-SYSTEM.md`) | research |

G2 must not block G1. The author's order since 2026-11-07 is "run real title code before any
optimization" (macro goal first): G1 unblocks the launcher; G2 is research that runs beside it
and lands later.

## 2. The difficulties

| # | Difficulty | Why it matters | Source |
|---|---|---|---|
| D1 | **No sensor reads the GPU clock.** `pp_dpm_sclk`'s current line, hwmon `freq1_input` and `gpu_metrics` `current_gfxclk` share one field that reads 2-100 MHz; `average_gfxclk_frequency` reads about half | Every clock claim needs the calibration kernel (a timed GPU run), so every proof is GPU work, and GPU work on the image needs the author present | B, `docs/BOARD-FACTS.md` |
| D2 | **The kernel takes no clock without a voltage** (`vc 0 MHz mV`, size 3) | Any clock written writes a voltage: the rule "never touch voltage" has to be read for this case (To decide 3 of the proposal) | K, `cyan_skillfish_od_edit_dpm_table()` |
| D3 | ~~**The kernel path needs overdrive** (`ppfeaturemask` bit `0x4000`), which taints the kernel "CPU out of spec"~~ **Refuted 2026-11-13 (A1):** on this chip the file needs no bit (`smu->is_apu`); the bit only adds the taint | ~~A permanent taint line in every log~~ the bit can go (`sdk/PROPOSAL-gpu-clock.md` amendment 1) | K, `amdgpu_dpm.c`, `cyan_skillfish_ppt.c` |
| D4 | **No AMD documentation of the power firmware.** Messages the kernel does not use (`GetGfxFrequency`, `ForceGfxFreq`, WGP, CPU clock) are known by name only; formats and meanings come from the community's disassembly | Nothing beyond the kernel's own 11 messages can be called level 1; each one must be verified on the board with a control | K header names; R `bc250_smu` |
| D5 | **The community reaches the firmware on the driver's own mailbox** (C2PMSG 66 / 82 / 90) without the driver's lock | A user-space SMU tool can interleave with the driver: a wrong answer, or a hung SMU (a frozen board, nobody to reset it) | K `mp_11_0_offset.h`, `smu_v11_0.c`; R |
| D6 | **The board must never hang unattended.** Nobody resets it when the author is away; the image has no hardware watchdog yet | Any firmware experiment waits for the author; the watchdog (image 0.4, item 2) lowers the cost of a hang on the image | the author, 2026-11-13 |
| D7 | **Bazzite's kernel (7.2.11-ogc) is patched** (read 2026-11-13, A1: nothing under `amd/pm`, only an IOMMU parameter in amdgpu; its `pm/` behaviour is mainline's); the community's wiki mentions patches some governors need | What Bazzite's driver does differently (e.g. why its governor works, what the `ogc` patches touch in `pm/`) is known only from behaviour | the board; wiki |
| D8 | **Voltage per clock varies per board** (community: 2000 MHz at 960-1000 mV, 2230 at 1060, "silicon lottery"); this board has only run at the governor's 1000 mV | A table from this board is not the community's; for 1.0, any profile above the known pair is per board, with the user's consent (`docs/MINI-SYSTEM.md`, "Hardware control") | wiki; B |
| D9 | **Power readings are not sane yet**: the `gpu_metrics` power fields alternate between unrelated values; `power1_average` reads 0 right after a `gpu_metrics` read | The PS5's model needs power against clock; until the readings are understood there is no input for it | B |
| D10 | **The proof on the image depends on later image steps**: the calibration kernel is `tests/perf/alu_test`, linked with `libariel.a` and needing `libdrm_amdgpu` at run time; the image has neither (image 0.4 items 3 and 4) | G1's proof cannot run before the libraries and the toolchain build are in the image | `tests/perf/Makefile`; `TODO/part1-phase6-image.md` image 0.4 |
| D11 | **A fixed clock has no thermal fallback of its own.** oberon dropped to its point 0 at 95 C GFX / 90 C SoC; at 1000 MHz that is the fixed state itself, at 2000 it is not | A 2000 MHz profile needs a system thermal watch first (the SMU's own limits are not known) | R oberon `governor.cpp` |
| D12 | **Board time is shared** with the SDK track, and one monitor with the dev PC | Board steps are batched into one short author-run plan | `docs/WORKFLOW/parallel-tracks.md` |

K = kernel v6.18 / 6.18.62 source; B = measured on this board; R = third-party reverse engineering.

## 3. What is not known, and what depends on it

Risk classes: **off** = offline, no board; **ro** = on the board, read only, no screen, no sudo
(`gfx-ok`); **sudo-ro** = reads that need root, no hardware writes (the author's window); **AP** =
writes to GPU power management or GPU work on the image: **the author at the board**.

| # | Unknown | How it gets found | Class | Decision it feeds |
|---|---|---|---|---|
| U1 | Does Bazzite's command line set `amdgpu.ppfeaturemask`, and to what? | `cat /proc/cmdline` | ro | the image's mask (step 1 of the proposal: `0xfff7ffff` or Bazzite's own) |
| U2 | What does `pp_od_clk_voltage` read on Bazzite under the governor (`OD_SCLK`, `OD_VDDC`, `OD_RANGE`)? | `cat` | ro | whether `OD_VDDC` is a usable voltage reading (the only voltage readback 1A has) |
| U3 | Is `pp_od_clk_voltage` absent on the image, as the default mask predicts? | `ls` over SSH on the image | ro (image) | confirms D3 before 1A is built |
| U4 | Is the kernel tainted on Bazzite, and with what flags? | `cat /proc/sys/kernel/tainted`, `dmesg \| grep -i overdrive` | ro (dmesg may need root: then sudo-ro) | what `first-boot-check.py` should expect |
| U5 | What do the `ogc` kernel's patches change in `drivers/gpu/drm/amd/pm`? | find the kernel's source (Bazzite / `ogc` repository), diff `cyan_skillfish_ppt.c` and `amdgpu_smu.c` against 6.18.62 | off | whether Bazzite's behaviour carries to the image's mainline driver at all |
| U6 | Why do the `gpu_metrics` power fields alternate? Candidates: the driver's `SmuMetrics_t` layout against the firmware's (driver interface version), the `Current` / `Average` halves, the 1 ms metrics cache | read `smu11_driver_if_cyan_skillfish.h` against `GetDriverIfVersion` (the kernel logs a mismatch); then raw `gpu_metrics` dumps | off, then ro | whether power can be read (G2). **Offline part done (B1)**: not the layout (0x8 both); the `uint16` wrap and the `Average` window, both to be seen with `tools/smu_metrics_check.py` (ro; the wrap only under a GPU load) |
| U7 | Does 1A (`vc 0 1000 1000`, `c`) on the image give the same 1000 MHz as Bazzite? | the calibration kernel against R = 18181.4 us, every repetition within 1 %; control against R / 2 | AP | **G1 done** |
| U8 | Idle and load power / temperature on the image at the fixed 1000 MHz against Bazzite's governor | `tools/gpu_metrics.py` beside U7's run | AP (same run) | the cost of a fixed clock at idle |
| U9 | Does `GetGfxFrequency` (0x37) read the clock in effect? | Bazzite, governor stopped, no metrics reader: set 1000, 1500, 2000 through the kernel (1000 mV), read 0x37 once, run the calibration kernel; one read with the request at 1000 while the kernel runs; `QueryGfxclk` (0x0F) beside it | AP | whether 1D is worth a kernel patch; the first clock sensor |
| U10 | Does `ForceGfxFreq` (0x39) give a clock without the overdrive path, and what voltage does the firmware use with it when `ForceGfxVid` is not sent? | only after U9; low clocks first | AP, last | 1D's form; whether the voltage can be left to the firmware (would retire D2) |
| U11 | Power against clock per workload (the input of a PS5-like policy) | after U6: the Phase 4 workloads at 1000 / 1500 / 2000 with power sampled | AP | G2's policy |
| U12 | The SMU's own thermal and power limits on this chip | community `q3` messages (temperature limit, R only); no read without writing a mailbox | AP, much later | the 2000 MHz title profile's safety (D11) |
| U13 | Does the image have the FCH hardware watchdog (`sp5100_tco`)? | Bazzite: `lsmod`, `dmesg` | ro | image 0.4 item 2: the safety net that makes later AP steps on the image less costly |

**Answered 2026-11-13 on Bazzite (read only, no sudo; `docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock", and `docs/BOARD-FACTS/sound-titles-image.md`, "The
image's hardware"):** U1: no `amdgpu` argument, mask `0xfff7bfff` (the default), yet
`pp_od_clk_voltage` exists (mainline's `is_apu`, A1; the image dropped the bit, amendment 1). U2: `OD_SCLK 0: 2Mhz *`
(the same non-clock field), `OD_VDDC 0: 993mV *`, `OD_RANGE` 1000-2000 MHz / 700-1129 mV.
U4: `tainted` 12800 = W + O + E, no S, no overdrive line. U13: `sp5100_tco` probes (MMIO
`0xfed80b00`, heartbeat 60 s), `bootstatus` 0.

## 4. The plan

### Track A: G1, the known clock (critical path for image 0.4)

| Step | What | Class | Done when |
|---|---|---|---|
| A0 | **The author decides the proposal** (1A / 2A / 3A and the voltage reading, To decide 1-4) | — | the status line of `sdk/PROPOSAL-gpu-clock.md`, `docs/DECISIONS.md` |
| A1 | U5 offline: the `ogc` kernel's `pm/` patches, if the source is public | off | a paragraph in `research/bc250-power-management.md`, or "source not found". **Done 2026-11-13**: no `pm/` patches; the bit is not needed on mainline either (`smu->is_apu`): proposal amendment 1, approved and implemented the same day |
| A2 | Read-only board batch (when the author announces the board): U1, U2, U4, U13 on Bazzite; U3 on the image if it is booted | ro | the readings in `docs/BOARD-FACTS.md` |
| A3 | Implement 1A in the image (offline, after A0): the command-line mask from A2; the init's clock stage (read the pair, refuse anything but the board's 1000 mV and the kernel's range, write `vc` + `c`, log the results and `OD_VDDC`, never retry with another value); selftest controls; QEMU marker "skipped: no amdgpu" | off | `build.sh test` and selftest pass with their controls. **Done 2026-11-13** (`os/README/hardware.md`, "The GPU clock") |
| A4 | Image 0.4 items 2-4 (watchdog, libdrm / libdrm_amdgpu / zlib, `libariel.a` and the tests built by the Buildroot toolchain) **including `tests/perf/alu_test` and `alu_aco.asb`**, so the image can prove its own clock (D10) | off | the binaries in the image; QEMU test passes |
| A5 | **The author at the board**: boot the image, read the clock stage's log, then the calibration (U7, with its R / 2 control) and telemetry (U8); `reboot` back to Bazzite at the end | AP | U7 passes: G1 done; the launcher's first run may follow in the same session |

A5 is one short author-run plan, prepared and smoke-tested offline. If U7 fails (time not R),
the image stays without GPU work and the clock stage's log says why; the fallback is the
firmware's `auto` (1C) with no GPU work until understood.

### Track B: G2, the best the board can do (research, off the critical path)

**Continued since 2026-11-26 in `research/bc250-ps5-power-model.md`** (the `power` track):
its steps S1-S9 replace B3-B6 below, which stay as the record of the first plan.

| Step | What | Class | Gate |
|---|---|---|---|
| B1 | U6 offline: the metrics layout against the firmware's interface version; what `gpu_metrics` copies from where | off | none. **Done 2026-11-13** (`research/bc250-power-management.md`, "The metrics layout"): versions match; the power fields wrap at 65.535 W (`uint16`); the `Average` window hypothesis; board check `tools/smu_metrics_check.py` (ro, not run) |
| B2 | A small root tool for U9, Ariel's own, written from the kernel's message IDs: one mailbox transaction at a time, refusing to run if any governor or metrics reader is alive, reading only (0x37, 0x0F, 0x38) | off | B2 reviewed; never run unattended. **Done 2026-11-13** (`research/bc250-power-management.md`, "The mailbox read tool"): `tools/smu_mailbox_read.py`, through amdgpu's own debugfs `amdgpu_regs` (MP1 base from the kernel's IP discovery, no taint; the community's host-bridge route taints the kernel on 6.18 and 7.2), the kernel's order, `--probe` reads only; selftest 27/27 with controls; not run |
| B3 | U9 on Bazzite, the author present, after A5 | AP | G1 done. Its first step, `smu_mailbox_read.py --probe` (reads only), is the last stage of `os/board-plan.sh` (2026-11-13); the U9 run itself is its own plan |
| B4 | If U9 passes: propose 1D (ii), a kernel patch mapping `GetGfxFrequency` (and later `ForceGfxFreq`) in `cyan_skillfish_ppt.c`, so the reading goes through the driver's lock; a proposal first | off, then AP | U9 passed |
| B5 | U11: power against clock per workload; with U6 solved and a clock reading or the calibration kernel per point | AP | B1, B3 |
| B6 | A PS5-like policy proposal: deterministic (the same work, the same clock), from B5's table; the 2000 MHz title profile with a thermal watch (U12, D11) | off | B5 |

### Not in this plan

- Any user-space write to the firmware's mailbox while the driver runs (the community's route):
  only the read-only tool of B2, and only with the author present.
- Voltages other than the board's own 1000 mV; undervolting; the community's curves (D8).
- CU unlocking (WGP messages): its own item in `docs/MINI-SYSTEM.md`.

## 5. Order and gates

```
A0 author decides ──► A3 1A in the init ──► A4 libs + alu_test in the image ──► A5 author at the board ──► launcher
A1 ogc patches (off) ─┘        ▲
A2 read-only batch (ro) ───────┘ (the mask)
                                                   B1 metrics (off) ──► B5 power table ──► B6 policy
                                       B2 read tool (off) ──► B3 (AP, after A5) ──► B4 kernel patch
```

Offline now, while the proposal waits: A1, B1, B2 (as code, not run). Next board slot: A2 (read
only, quick). The first AP session: A5, with B3 only if time and the author allow.
