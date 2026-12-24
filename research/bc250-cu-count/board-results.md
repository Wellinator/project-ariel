# The CU count on the BC-250: board test results (step 1 reads, step 2 at 36 CUs, masks, title F)

Index: [`research/bc250-cu-count.md`](../bc250-cu-count.md).
Sources (K, M, CC, ED) and marks ([S] source-cited, [I] inferred, [O] open): [facts.md](facts.md). O1-O10 are the open questions of [proposal.md](proposal.md); the steps are its board test.

## Board test results

### Step 1, reads only (2026-12-11, 24 CUs)

Main's image (efi 49dcae9c…), the launcher idle, no title. As root, by debugfs `amdgpu_regs`
(K `amdgpu/amdgpu_debugfs.c:60-140`: bit 62 bank select, SE bits 24-33, SA bits 34-43, instance
0x3FF broadcast), 4-byte reads by BusyBox `dd`. GC segment bases from the board's IP discovery
(`ip_discovery/die/0/GC/0/base_addr`, GC 10.1.3): seg 0 0x1260, seg 1 0xA000. Control: an
unbanked `GRBM_STATUS` (0xda4, seg 0) read 0x00003028, a plausible idle value. Kernel log:
`SE 2, SH per SE 2, CU per SH 10, active_cu_number 24`.

| Register | Unbanked and every SE / SA | Reading |
|---|---|---|
| `CC_GC_SHADER_ARRAY_CONFIG` | 0xfff80000 | As the community's; WGPs 0-2 active (O1) |
| `GC_USER_SHADER_ARRAY_CONFIG` | 0x00000000 | No `disable_cu` |
| `SPI_PG_ENABLE_STATIC_WGP_MASK` | 0x00000007 | WGPs 0-2, as the community's (O1) |
| `GCRD_SA_TARGETS_DISABLE` | 0x00000000 | No WGP marked a disabled target (O4 answered: an unlock leaves no TCP / SQC out of invalidation) |
| `UTCL1_UTCL0_INVREQ_DISABLE` | 0x00000000 | Same (O4) |
| `RLC_PG_ALWAYS_ON_WGP_MASK` | 0x00000003 | WGPs 0-1 always powered |
| `RLC_MAX_PG_WGP` | 0x0000000c | **12 powered-up WGPs = 24 CUs**: a cap matching the fused count (O5). The step 2 patch raises it to the new total |

The expected values held, so the plan goes on. Not proven: that the bank select took. Every SA
read the same value, as the fused layout predicts, so the read cannot tell a banked read from a
broadcast one.

### Step 2, first boot with `amdgpu.ariel_cu_count=36` (2026-12-12, the author at the board)

Batch `board/2026-12-12` (main of 2026-12-11 12:15 + power with patch 0005 at the 2026-12-11 22:14 commit; one batch-only commit
adds the parameter to `CONFIG_CMDLINE`). Checks, build and QEMU test exit 0. Safe mode, fresh boot.
Kernel log (`captures/20261212-s11-step2/`):

- CC read back per SA exactly as written (0xffe00000, 0xfff00000, 0xffe00000, 0xfff00000): CC
  is writable, and the per-SA values prove the bank select takes (step 1's open point).
- `RLC_MAX_PG_WGP` 0xc -> 0x12, as written.
- `SPI_PG_ENABLE_STATIC_WGP_MASK` read back **0x0000ffff in all four SAs** (written 0x1f / 0x0f).
  The patch judged it "did not stick" and restored all three registers (read back 0xfff80000,
  0x7, 0xc). `active_cu_number 24`. No error beyond the display's usual init lines, no hang.

Live probes afterwards by debugfs `amdgpu_regs` (RLC running, GPU idle, no launcher; each value
restored and read back):
- SPI SE0 SA0 written 0x1f reads 0x1f; the other SAs stay 0x7. SPI is per SA.
- CC SE0 SA0 written 0xffe00000, then SPI 0x1f: both read back as written.
- `RLC_MAX_PG_WGP` written 0x12: SPI stays 0x7.

Only the SPI write made before `rlc_resume()` reads back 0xffff. Patch 0005 v2 therefore writes CC
and `RLC_MAX_PG_WGP` before `get_cu_info()` and SPI after the RLC starts. If that fails, it
restores everything and rebuilds `cu_info` at 24.

The health test (`tests/plans/compute-health.tests`) on the same boot at 24 CUs: the controls
(`20261212-015913-compute-health`) PASS; the verdict (`20261212-015933-compute-health`) PASS at 1000
and 2000 MHz: 12 WGPs, 61440 waves in 10 repetitions, every WGP >= 64 waves per repetition, 0
wrong results. The board was restored to main's efi 49dcae9c… (launcher running, no parameter).

### Step 2, 36 CUs active (2026-12-12, patch 0005 v2, the author at the board)

Batch `board/2026-12-12` with 0005 v2 (merge of the same day; the batch-only `CONFIG_CMDLINE`
commit). Checks, build and QEMU test exit 0. Safe mode, fresh boot. Kernel log
(`captures/20261212-s11-step2/s11-step2b-dmesg.txt`):

- At `constants_init`, the CC write alone (SPI not written) makes SPI read 0x0000ffff in every SA.
  So v1's 0xffff came from the CC write, not from the SPI write.
- After `rlc_resume()` / `cp_resume()`, the RLC left SPI at 0xffff and CC / `RLC_MAX_PG_WGP` as
  written. The SPI write then took: 0x1f / 0x0f / 0x1f / 0x0f.
- `ariel_cu_count 36: active, active_cu_number 36`; amdgpu: `SE 2, SH per SE 2, CU per SH 10,
  active_cu_number 36`. No hang, no error beyond the display's usual init lines.

**The hardware's WGP numbering.** HW_ID1's `WGP_ID` is not the `cu_bitmap` position. With a
diagnostic histogram (`hwid-w4-cu-many`, 2400 workgroups x 4 waves x 3), every SA's first three
WGPs report ids 0-2, as at 24 CUs. The newly enabled ones report **ids 8 and 9** in a 5-WGP SA and
id 8 in a 4-WGP SA: SE0 SA0 8 / 9, SE0 SA1 8, SE1 SA0 8 / 9, SE1 SA1 8. Each id got ~1600 waves,
as many as ids 0-2. So waves reach all 18 WGPs evenly. With the stock decode, hwid and wgp_health
counted those waves as outside the bitmap (exit 4 and exit 3). The run below maps 8 -> 3 and 9 -> 4
(`hwid-board-map.diff`, batch only, reverted): an observation on this board, not a documented layout.
Which physical WGP the kernel's mask bit 3 / 4 selects is not known beyond this order.

**Health at 36 CUs** (the mapped decode): the controls PASS (`20261212-115739-compute-health`);
the verdict PASS at 1000 and 2000 MHz (`20261212-115756-compute-health`): **18 WGPs, 92160 waves in
10 repetitions, every WGP 512 waves per repetition, 128 per SIMD, 0 wrong results**. Sensors
around the 2000 MHz case: 52 C edge, 72-77 W. The case runs only 1.4 s, so this is not a thermal
or power measurement.

Not done in that session: power and temperature under sustained load (L1) at 36 CUs, M-P refitted,
title F's measurement, 40 CUs (the sustained load and title F's measurement are recorded below; M-P
and 40 CUs stay open in `TODO/power.md` S11). The board was restored to main's efi 49dcae9c… (24
CUs, launcher running).

### Sustained load at 36 CUs (2026-12-12)

Run `20261212-121930-perf-cusoak`: run 0c's soak (`pm_sample --soak 2000 --seconds 600`,
`alu_aco_clock`, 4096 workgroups, `perf-char.tests:128-133`) on the 36-CU boot, with
`--until-above 84` as a stop. It ran the full 600 s. Exit 8 means "T not reached", but the plan
counted it a failure: the cool-down was skipped and the clock was set back to 1000 by hand. It is
compared with run 0c's soak at 24 CUs (`20261130-163548-perf-char`), read with
`pm_judge.read_pms` / `pm_metrics_read.parse`:

| | 24 CUs | 36 CUs | Ratio |
|---|---|---|---|
| Dispatches in 600 s (same work each) | 3959 | 5858 | 1.48 (ideal 1.50) |
| `Power[1]` median (mW) | 92663 | 115262 | 1.24 |
| `CurrentSocketPower` median (mW) | 118830 | 141420 | 1.19 |
| `GfxTemperature` max / last (C) | 75.50 / 74.50 | 81.00 / 77.75 | +5.5 |

Reading: compute throughput scales with the CUs. At 2000 MHz the GFX rail reads 115 W, so 36 CUs
under full ALU load exceed S9's 93 W `Power[1]` budget at 2000. The policy would give such a load a
lower clock, which is the PS5's own trade. Work per joule on the rail is 1.48 / 1.24 = 1.19 times
24 CUs'. One run, one load and one ambient; M-P is not refitted.

### Masks with a gap hang the SMU (2026-12-12, patch 0005 v3)

Each boot used the batch image with `amdgpu.ariel_wgp_mask=...`, in safe mode
(`captures/20261212-s11-masks/`):

| Mask (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1) | CUs | Gap in a mask | Factory WGP off | Result |
|---|---|---|---|---|
| 0x1f,0x0f,0x1f,0x0f (v2's 36, two boots) | 36 | no | no | active; SMU answers; soak at 2000 ran |
| 0x17,0x0f,0x1d,0x0f | 32 | yes | yes (SE1.SA0 WGP 1) | `active_cu_number 32`, then **SMU hang** |
| 0x17,0x0f,0x17,0x0f (control) | 32 | yes | no | `active_cu_number 32`, then **SMU hang** |

In both hangs the kernel accepted the masks and every register read back as written.
`active_cu_number` was 32. Then the boot's first clock request, `PPSMC_MSG_RequestGfxclk` (0xE,
K `smu_v11_8_ppsmc.h:46`) with argument 1000, never completed:
`SMU: I'm not done with your previous command: SMN_C2PMSG_66:0x0000000E SMN_C2PMSG_82:0x000003E8`,
`Set sclk failed!`. Every later SMU access failed (`pp_dpm_sclk` reads time out, the metrics
export fails).

A warm reboot did not come back either time: the plain `ariel sync --reboot`, and the second time
`sysrq b`, which skips the drivers' shutdown. The board needed a power cycle at the plug. A
switched-off factory WGP is ruled out as the cause by the control. Left open: a gap in a mask,
or the total of 16 WGPs (`RLC_MAX_PG_WGP` 0x10). The next control, 0x0f,0x0f,0x0f,0x0f (32 CUs,
no gap, 16 WGPs), separates them. If gaps are the cause, the user cannot pick single WGPs, only a
count per SA from WGP 0 up. That changes `research/bc250-cu-count-control.md`.

Two more boots the same day:

| Patch, mask | CUs | `RLC_MAX_PG_WGP` written | `RLC_PG_ALWAYS_ON_WGP_MASK` | Result |
|---|---|---|---|---|
| v3, 0x0f,0x0f,0x0f,0x0f (no gap) | 32 | 0x10 | 0x3 (not written; read on the hung boot) | **SMU hang**, as with the gaps |
| v3, 0x1f,0x0f,0x1f,0x0f (v2's layout) | 36 | 0x12 | 0x3 (not written) | works: `gpuclock ok`, SMU answers |

So the gap is not the cause, and neither is v3's code: the same code works at 36. What every hung
boot shares is 16 WGPs, written as `RLC_MAX_PG_WGP` 0x10, and SE0.SA0 no longer at 0x1f. Patch
0005 v4 (2026-12-12) stops writing `RLC_MAX_PG_WGP` and writes the always-on mask as the AND of the
masks, the registers the community's live tool uses, which worked on this board at 40 CUs.
Its first test is the 0x0f,0x0f,0x0f,0x0f mask that hung under v3.

### Patch 0005 v4 on the board (2026-12-12)

v4 (2026-12-12) leaves `RLC_MAX_PG_WGP` as read (0x0c) and writes `RLC_PG_ALWAYS_ON_WGP_MASK` as the
AND of the masks. Batch `board/2026-12-12`, safe mode:

| Mask | CUs | Always-on | SMU | hwid | wgp_health 1000 / 2000 MHz |
|---|---|---|---|---|---|
| 0x0f,0x0f,0x0f,0x0f (hung under v3) | 32 | 0x0f | answers, `gpuclock ok` | 9600 records ok, every wave on an active WGP | PASS / PASS, 16 WGPs, 81920 waves, 0 wrong |
| 0x17,0x0f,0x1d,0x0f (gaps, factory WGP 1 of SE1.SA0 off) | 32 | 0x05 | answers, `gpuclock ok` | 28800 waves, 16 of 16 WGPs used, 0 waves outside their workgroup's WGP | PASS / PASS, 0 wrong |

Captures: `captures/20261212-155753-compute-hwid`, `captures/20261212-155840-compute-health`, the
gap mask's pair after them, and `captures/20261212-s11-masks/v4-*`.

What this settles:
- **Under v3 the SMU hung because of `RLC_MAX_PG_WGP` at 16** (or the always-on mask left at 0x3
  with it). The same masks work once the register is left as read. v3 at 36 CUs (0x12) worked.
  Which of the two v3 values caused it is not separated, and need not be: v4 writes neither form.
- **Gaps work:** a WGP may be switched off between two that are on, and a factory WGP may be
  switched off. The user's board-wide map (`research/bc250-cu-count-control.md`) stands as
  designed.
- **`WGP_ID` follows the position, not the count:** position 4 reports 9 with position 3 off
  (SE0.SA0), and position 3 reports 8 with position 1 off (SE1.SA0). The map in `hwid` and
  `wgp_health` (0-2, 8 and 9) holds for any mask.
- Not covered: 40 CUs, a mask with a single WGP per SA, and the always-on mask of 0x01 (the AND
  of masks that share only WGP 0).

**v4 at 36 CUs** (0x1f,0x0f,0x1f,0x0f, always-on 0x0f; `captures/20261212-s11-masks/v4-36-dmesg.txt`
and the compute-health capture after it): `active_cu_number 36`, the SMU answers, wgp_health PASS
at 1000 and 2000 MHz (18 WGPs, 92160 waves, 0 wrong). Left on the board for title F's test.

**The launcher does not start at 36 CUs.** It gives up after three exits with `NGG blob compiled
for another device: RSRC4_GS 0x0018ffff / GE_PC_ALLOC 0x1ff, this device gives 0x0020ffff /
0x1ff`. `sdk/src/draw.c:471-479` refuses a prebuilt NGG blob whose late alloc
(`ac_compute_late_alloc`, from the CU count per SA) differs from the running device's; the UI's
blobs were built for 24 CUs. Any prebuilt NGG blob is refused the same way once the count changes.
Fixed 2026-12-12 (`sdk/PROPOSAL-ngg-late-alloc.md` 1A-3A): the loader fills the late alloc from the
device, blobs carry 0, the per-SA minimum from `cu_bitmap`; board cases B1 and B2 pass
(`sdk/PROPOSAL-ngg-late-alloc.md`, "Board results (2026-12-12)").

**Title F at 36 CUs** (title F track, 2026-12-12; the same binary at both counts, the v4 image at
36 and main's image at 24; same play spot, p50 of the last 25 s, one valid run per point; reported
by that track, record in `TODO/part3-title-f.md` on `title-f`):

| Clock | GPU ms a frame, 24 -> 36 CUs | fps | Mean power | Hottest |
|---|---|---|---|---|
| 1000 MHz | 34.8 -> 25.5 (-27 %) | 25.9 -> 33.8 | 86 -> 92 W | 63 C at 36 |
| 2000 MHz | 20.1 -> 16.1 (-20 %) | 40.5 -> 49.6 | 129 -> 141 W | 74 -> 76 C |

No GPU error in the 36-CU runs. Limit: the launcher ran only in the 24-CU runs (3 % of the GPU),
so up to about 3 points of each gain may come from that. An extra 24-CU run at 2000 MHz stopped
with the known "the GPU did not reach a cut in 2 s", which also happens on main's image, so it is
not specific to 36 CUs. The NGG blob refusal also stops titles: Ariel's own DCC decompress pass
uses a prebuilt NGG blob. Title F measured at 36 with an uncommitted diagnostic in `sdk/src/draw.c`
that accepts a LATE_ALLOC_GS difference and writes the device's value (CU_EN and GE_PC_ALLOC
differences still refused). Its copy is `private/work/titleF/cu36/diag-latealloc.patch` in the
title F folder. The SDK proposal is the power track's.
