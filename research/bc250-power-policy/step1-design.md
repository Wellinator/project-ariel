# S9 step 1: the counters from the CPU (pre-registered design, 2026-12-09)

Status: **draft, before any of its parts is built and before any run.** Step 1 of
`sdk/PROPOSAL-power-policy.md` ("Steps and checks", item 1; approved 2026-12-09: 1A, 3A, 5A, 6A
and item 7). Scope: kernel patch 0004 in `observe` only, **no clock write**; the counters M-P
needs are programmed and read by CPU register access every 10 ms and judged against S7's
instruments on S7's loads. The rules of sections 5-6 are the verdict; a later change is an
amendment written before the runs it judges, in this folder.

Patch number: `git log --all --oneline -- os/br2-external/patches/linux` and `git ls-tree` of
every branch (main, power, title-d, title-f, ui, os, site, board/2026-12-07) and of every
worktree hold 0001-0003 only (0003 is title D's): **0004 is free**. It applies after 0002 and
uses 0002's debugfs hook (`amdgpu_smu.c` 4090, `cyan_skillfish_debugfs_init()`).

Line numbers below are the board's kernel v6.18.62 as built (`ariel-os-build` volume, patches
0001-0003 applied), `drivers/gpu/drm/amd/` unless a path is given; Mesa is 26.2.6
(`ariel-mesa:26.2.6-f44`, `/opt/src/mesa-26.2.6/src`).

## 1. Facts (with sources)

B = the board, K = kernel code, M = Mesa, H = a hypothesis (section 2 says how each is decided).

| Fact | Source |
|---|---|
| The registers and words of S7: `GRBM_GFX_INDEX` mm 0x2200 (BASE_IDX 1), `CP_PERFMON_CNTL` 0x3808, `GRBM_PERFCOUNTER0_SELECT` 0x3840, `_LO` 0x3040, `SQ_PERFCOUNTER0_SELECT` 0x39c0 (+n), `_LO` 0x31c0 (+2n), `SQ_PERFCOUNTER_CTRL` 0x39e0, `GL2C_PERFCOUNTER0_SELECT` 0x3b80, `_LO` 0x3380 (+2n), `RLC_PERFMON_CLK_CNTL` 0x3ce4; events GRBM `COUNT` 0x0, SQ `INSTS_VALU` 0x40, `INSTS_LDS` 0x3b, `INSTS_EXP` 0x38, GL2C `REQ` 0x3; SQ select word `event \| 0xF000` (`SQC_BANK_MASK` 15); `PERFMON_STATE` DISABLE_AND_RESET 0, START_COUNTING 1, `PERFMON_SAMPLE_ENABLE` bit 10 | K `include/asic_reg/gc/gc_10_1_0_offset.h` 7433, 8219-8223, 8363, 8495, 8771, 8797-8799, 8901, 8933, 8989, 9153; `gc_10_1_0_sh_mask.h` 30932-30936; `navi10_enum.h` (lines in `tests/perf/pc_regs.h` [K-ENUM]); M `ac_perfcounter_gfx10.c` (pc_regs.h [M-G10]) |
| On this board: 2 SEs, 16 GL2C instances (`num_shader_engines`, `num_tcc_blocks`) | B, every S7 `PCS1` header (e.g. run 0b `pc-alu-4096-1000.pcs`: n_se 2, n_gl2c 16); K `amdgpu_kms.c` 910, 988 (`gfx.config.max_shader_engines`, `max_texture_channel_caches`) |
| `gfx_v10_0_select_se_sh(se, sh, instance)` writes `GRBM_GFX_INDEX` by `WREG32_SOC15`; `0xffffffff` in a slot sets that slot's `*_BROADCAST_WRITES` bit. `(se, 0xffffffff, inst)` gives the same word as pc_regs.h's `pc_gfx_index(se, inst)`; all three broadcast give 0xE0000000 | K `amdgpu/gfx_v10_0.c` 5056-5081; `amdgpu_gfx.h` 550 (`amdgpu_gfx_select_se_sh`); `gc_10_1_0_sh_mask.h` 27814-27819 |
| The kernel's runtime pattern for a banked register read: `grbm_idx_mutex`, `amdgpu_gfx_select_se_sh()`, `RREG32`, select back to broadcast, unlock | K `amdgpu/amdgpu_debugfs.c` 150-176 (the `regs` file), 1103-1111 (`wave`) |
| The user-space MMR read ioctl (`AMDGPU_INFO_READ_MMR_REG`) takes `reset_domain->sem` (read), `amdgpu_gfx_off_ctrl(adev, false)`, reads (banked through `nv_read_register()`), then `amdgpu_gfx_off_ctrl(adev, true)`: the kernel's own form of a CPU GC read while rings run | K `amdgpu_kms.c` 871-887; `nv.c` 387-408 |
| `grbm_idx_mutex` serialises CPU users only: nothing on the GPU side takes it. No packet the kernel puts on a ring writes `GRBM_GFX_INDEX`. A grep of `gfx_v10_0.c` finds: the golden-register tables (531-566 and on, applied by MMIO at init), 3846 (MMIO, queue reset), 4369 (`reg_access_ctrl->grbm_idx`, the RLCG register map for SR-IOV), 5062-5080 (`select_se_sh`, MMIO), 7946 (MMIO, MGCG, only under `cg_flags`, 0 here), 10225 (MMIO, GC 10.3 power brake); none is an `amdgpu_ring_write` | K `amdgpu_device.c` 4561; `gfx_v10_0.c` as listed |
| GC 11 / 12 take a **hardware** mutex, `CP_GFX_INDEX_MUTEX` ("unlocked or locked by firmware"), but only around the `CP_VMID_RESET` queue reset (a broadcast `GRBM_GFX_INDEX` write, then `CP_VMID_RESET`); their `select_se_sh` does not take it. The register exists on GC 10.1 (mm 0x1e78, fields REQUEST / CLIENTID) but no GFX10 code uses it | K `gfx_v11_0.c` 4971-5003, 5044-5060; `mes_v11_0.c` 402-412; `gc_10_1_0_offset.h` 5007; `gc_10_1_0_sh_mask.h` 19128-19132 |
| No kernel `.c` file uses `PERFMON_SAMPLE_ENABLE` (only the sh_mask headers define it): the kernel never samples the GC counters from the CPU. The amdgpu PMU covers DF / XGMI only | K grep of `amd/amdgpu/`; `amdgpu_pmu.c` (proposal's facts) |
| Mesa samples with `EVENT_WRITE PERFCOUNTER_SAMPLE` first: radeonsi then writes `CP_PERFMON_CNTL` = START (GFX10) \| SAMPLE_ENABLE, after the comment "The recommended sampling procedure: sample, wait-idle, stop global, read values"; RADV's sample is the event alone, its stop STOP \| SAMPLE_ENABLE. Start is `EVENT_WRITE PERFCOUNTER_START` then `CP_PERFMON_CNTL` = START_COUNTING. GFX10 never stops SQ counters | M `radeonsi/si_perfcounter.c` 133-145, 149-177; `radv_perfcounter.c` 61-83, 624-628; `ac_gpu_info.c` 1044-1046. RADV's start (`radv_perfcounter.c` 61-66) is the `CP_PERFMON_CNTL` = START_COUNTING write alone, no event: the nearest source for H-start |
| A CPU cannot emit an EVENT_WRITE (a PM4 packet); the CPU's only lever is the `CP_PERFMON_CNTL` register | consequence of the two rows above |
| `RLC_PERFMON_CLK_CNTL.PERFMON_CLOCK_STATE` is written by MMIO in the kernel's own helper | K `gfx_v10_0.c` 4553-4567 |
| GC 10.1.3: `cg_flags` = 0, `pg_flags` = 0 | K `amdgpu/nv.c` 871-874 |
| GFXOFF is never allowed by the driver on GC 10.1.3: `gfx_off_req_count` starts at 1; `gfx_v10_0_set_powergating_state()` has no 10.1.3 case (the other `true` calls seen, `amdgpu_kms.c` 886 and `pm/amdgpu_dpm.c` 1119, follow their own `false`; the debugfs `amdgpu_gfxoff` write is the user's lever); `cyan_skillfish_ppt_funcs` has no `.gfx_off_control`, so `smu_gfx_off_control()` sends nothing. `amdgpu_gfx_off_ctrl(false / true)` is the kernel's bracket around GC register access | K `amdgpu_device.c` 4634; `gfx_v10_0.c` 8440-8476; `pm/swsmu/smu11/cyan_skillfish_ppt.c` 619-641; `pm/swsmu/smu_internal.h` 48; `amdgpu_gfx.c` 777-833; precedents `gfx_v10_0.c` 8330-8337, 9733-9736 |
| The RLC-SMU handshake is left at its default (GFXOFF possible on the firmware side) because the default `amdgpu_pp_feature_mask` 0xfff7bfff holds `PP_GFXOFF_MASK` 0x8000 | K `gfx_v10_0.c` 5495-5523; `amdgpu_drv.c` 202; `include/amd_shared.h` 229 |
| `amdgpu_gfxoff` (debugfs) reads `adev->gfx.gfx_off_state` | K `amdgpu_debugfs.c` 1433-1468 |
| MMIO accesses outside a reset hold, or can take, the read side of `reset_domain->sem`; `RREG32` on a non-SR-IOV device is a `readl` | K `amdgpu_device.c` 690-712, 726-745; `amdgpu.h` 1444-1446; `soc15_common.h` 66-84 |
| The board's kernel: `CONFIG_HZ=1000`, `CONFIG_PREEMPT_RT=y`, `CONFIG_DEBUG_FS=y`, amdgpu built in | K `.config` 473-474, 126, 5257, 3396 |
| On ArielOS `ariel` is uid 0: debugfs is written without sudo; S6 mounted it in a gfx-ok case (`dbg-mount`) | `os/README/boot-system.md` 144; `tests/plans/perf-smuread.tests` |
| S7 was branch B: no `pc_sample` sample lay inside any load dispatch, so L1-L3's rates are the in-IB slopes of `pm_sample --counters` (4096 / 8192); `pc_sample` gave exact totals (every sampler case exact at n = 1, K-b) and L0 / L4 | B `research/bc250-power-characterization/results.md`, "Branch and counters"; `amendment-3.md` F1 |
| The FMA kernel: `V(i) = 22 i + 39` VALU instructions a wave, `V(1)` = 61; in-IB `INSTS_VALU` and `REQ` are the same in every dispatch (K-b', K-c'); L1 has no LDS instruction | B `amendment-3.md` F1, 3.1, 3.6; `tests/perf/char_vcount.json` |

## 2. Hypotheses step 1 decides

| H | Statement | Decided by |
|---|---|---|
| H-start | A CPU write `CP_PERFMON_CNTL` = START_COUNTING, with no `PERFCOUNTER_START` event, starts GRBM, SQ and GL2C counting | `p1-probe-L3` (5.1) |
| H-latch | A CPU write `CP_PERFMON_CNTL` = START_COUNTING \| SAMPLE_ENABLE (0x401) latches the counters' `_LO` / `_HI` (classes LATCHED / LIVE / STUCK per block) | `p1-probe-idle`, `p1-probe-L3` |
| H-rb | The select registers, `CP_PERFMON_CNTL` and `GRBM_GFX_INDEX` read back the value written (5A(2) rests on it) | both probes |
| H-se | A CPU read under a per-SE / per-instance `GRBM_GFX_INDEX` returns that instance's counter, as the CP's `COPY_DATA` did in S7 | J1 and its control C2 (5.2) |
| H-gfxoff | A CPU read of a GC register with the GFX ring idle meets a powered-off GFX (stale, 0 or 0xFFFFFFFF values). Our hypothesis; the sources above say the driver never allows GFXOFF here, the firmware's own behaviour is not documented | `p1-idle-obs` (5.3) |
| H-steer | A CP register write that lands while the CPU holds a non-broadcast `GRBM_GFX_INDEX` is steered by it (the title's side of the race, 3a) | not decided in step 1 (section 7); only its absence of effect on step 1's loads is observed |

## 3. What patch 0004 does

**Files** (in the DRM device's debugfs directory, created by `cyan_skillfish_debugfs_init()` as
0002's are, MP1 11.0.8 only):

- `amdgpu_smu_clock_policy` (0600). Read: the mode and the status block below. Write:
  `fixed`, `observe`, `observe-control` (5.2 C1, test only), `probe` (5.1). `policy` is refused
  (-EINVAL) until step 3. `observe*` and `probe` are accepted only from `fixed`.
- `amdgpu_smu_clock_policy_samples` (0400): the ring of period records, one text line each.

**At boot: nothing.** The mode is `fixed`; the files exist; no work is queued, no register
written, no memory allocated, no kernel line printed. The ring is allocated when `observe*` is
written, kept after `fixed` (so the test reads it) and freed at the next `observe*`.

**`observe` (entry), under `grbm_idx_mutex`, `amdgpu_gfx_off_ctrl(adev, false)` and a read-side
trylock of `reset_domain->sem`** (busy: -EBUSY): S7's begin span (`pc_emit_begin()`, pc_regs.h)
as MMIO writes, word for word: `CP_PERFMON_CNTL` = 0; `SQ_PERFCOUNTER_CTRL` = 0x7f;
`RLC_PERFMON_CLK_CNTL` = 1; `GRBM_GFX_INDEX` = 0xE0000000; the 14 selects of pc_regs.h in its slots
(GRBM 0 `COUNT`, 1 `GUI_ACTIVE`; SQ 0-7 as `pc_sq_events` \| 0xF000, so `INSTS_VALU` slot 2,
`INSTS_LDS` slot 5, `INSTS_EXP` slot 7; GL2C 0-3 as `pc_gl2c_events`, `REQ` slot 1; both
`SELECT1` = 0); then `CP_PERFMON_CNTL` = 1. The only departure: no `PERFCOUNTER_START` event
(H-start). Then the delayed work is queued (`queue_delayed_work`, `msecs_to_jiffies(10)` = 10
jiffies at HZ 1000), re-armed at the end of each run of the work. The same select state as S7
makes the counts comparable slot for slot.

**Each period** (the work): `pm_runtime_get_if_active()` (skip if not active), reset trylock
(skip if busy), `amdgpu_gfx_off_ctrl(adev, false)`, `grbm_idx_mutex`; `t0 = ktime_get_ns()`
(CLOCK_MONOTONIC); `preempt_disable()` around the MMIO only (no sleeping call inside: `readl` /
`writel`, PREEMPT_RT); then

1. read `CP_PERFMON_CNTL` (compared in its `PERFMON_STATE` field only, expected 1; H-rb); write
   0x401 (the sample, H-latch);
2. `select_se_sh(0, ~0, 0)`: read GRBM select 0 and `COUNT` `_LO`, `_HI`;
3. per SE s in 0..1, `select_se_sh(s, ~0, 0)`: read SQ selects 2, 5, 7 and their `_LO`, `_HI`;
4. per GL2C instance i in 0..15, `select_se_sh(0, ~0, i)`: read GL2C select 1 and its `_LO`,
   `_HI` (S7's indices, `pc_values()`);
5. read `GRBM_GFX_INDEX` (expected the last word written), then `select_se_sh(~0, ~0, ~0)`;

`t1 = ktime_get_ns()`; unlock in reverse order. 71 reads and 21 writes a period (writes: the sample, 1 + 2 + 16 index words, the broadcast). Sums as M-P's fit
summed (`a_i` "summed over SEs / instances", results.md "M-P"): VALU, LDS, EXP over both SEs,
REQ over the 16 instances, `COUNT` from SE 0 / instance 0 alone (as S7 read it).

**Deltas.** Each counter's delta is taken from `_LO` modulo 2^32 (the largest per-period delta,
L1 `INSTS_VALU` at 2000 on one SE, is about 2e8, under 2^32 for any period below about 200 ms);
`_HI:_LO` is used only to see a reset (a 64-bit value below the previous one). A period longer
than 100 ms is marked `late` and gives no delta (Ariel's bound, half the 2^32 limit above).

**Compared bits.** `CP_PERFMON_CNTL` is compared in `PERFMON_STATE` only (mask 0xF), so a
`SAMPLE_ENABLE` trigger that self-clears (pc_regs.h's uncertain repeated sample) cannot raise a
flag. `GRBM_GFX_INDEX` is compared under the union of its fields, 0xE0FFFFFF. **Each select is
compared as a whole word**, so a foreign writer that keeps the event but changes another field
(SQ `SQC_BANK_MASK` 0xF000 / `PERF_MODE` 0xF0000000, GL2C `CNTR_MODE` / `PERF_MODE`) is seen,
minus only the bits 5.1's probe showed as RB OUTSIDE for that register: the compared mask of a
select = 0xFFFFFFFF minus the bits where `p1-probe-L3`'s read-back differed from the word written
outside `PERF_SEL` (GRBM 0x3F, SQ 0x1FF, GL2C 0x3FF). The patch takes the same mask at each
`observe` entry from its own read-back right after writing (refusing the entry, -EIO, if a
`PERF_SEL` differs); the entry's mask is printed in the status block and must equal the probe's
(a data check of every obs case). (K `gc_10_1_0_sh_mask.h` 30933-30936, 31030, 31599-31601,
31616-31619, 32021-32025, 27820-27825.)

**Flags** (per period, and counted in the status): `sel` (a select read back different from
the word written under its compared mask: 5A(2)'s detector), `cntl` (`PERFMON_STATE` not 1), `idx` (step
5's read-back differs: someone wrote `GRBM_GFX_INDEX` during the sequence), `reset` (a counter went down),
`stall` (`COUNT` did not advance, or a read returned 0xFFFFFFFF: H-gfxoff), `late`, `skip`
(runtime PM or reset). A flagged period gives no delta, with one exception: in
`observe-control` a `sel` flag is counted but the period keeps its delta (C1 must see the wrong
count, 5.2). The first period of each flag kind in an
observe session prints one kernel line (`clock policy: <flag>`); nothing else is printed. In step
1 a flag latches nothing (no clock is written; 5A's latch is step 3's).

**Status block** (read): mode; periods, skips; each flag's count; `t_seq = t1 - t0` and the whole
work's time: count, sum, min, max (ns); the cumulative 64-bit totals of the five sums and of each
SE's `INSTS_VALU` / `INSTS_LDS` / `INSTS_EXP` and each instance's `REQ` (for C2); the last probe's
result.

**Sample line**: seq, `t0`, `t_seq`, flags, the five deltas (sums).

**`fixed` (exit)**: `cancel_delayed_work_sync()`, then under the same locks S7's end span
(`pc_emit_end()`): `CP_PERFMON_CNTL` = 0, `RLC_PERFMON_CLK_CNTL` = 0, `GRBM_GFX_INDEX` = 0xE0000000:
the state S7's design section 11 required after every case.

**`probe`** (one shot, from `fixed`, in the write's process context, same locks): the entry
sequence; `udelay(1000)`; then reads `R1`; `udelay(1000)`; `R2` (no write between); write 0x401;
`R3`; `udelay(1000)`; `R4`; write 0x401; `R5`; then the read-back of every select word written,
`CP_PERFMON_CNTL` and `GRBM_GFX_INDEX`; then the exit sequence. Each `R` is `COUNT`, SQ slot 2 of
SE 0, GL2C slot 1 of instance 0 (`_LO`, `_HI`). Results in the status block, raw: every `R` and
every read-back word in full (32 bits), so the compared fields and the rest are both seen.

**Not written by 0004, ever**: the clock (`od_edit_dpm_table`), any SMU message,
`CONTEXT_CONTROL` or any packet (it submits nothing), `COMPUTE_PERFCOUNT_ENABLE`,
`SPI_CONFIG_CNTL`, `CP_GFX_INDEX_MUTEX`. The module parameter list is unchanged.

The ME's `RESET_FILTER_CAM` question (pc_regs.h) is about packet writes; a CPU write is not a
packet, so it does not arise for 0004's own writes (no source either way; 3a covers the side
effect on an IB).

## 4. Hazards

**(a) `GRBM_GFX_INDEX` against an IB.** One register, two writers: the CPU under
`grbm_idx_mutex` and any IB that writes it with `SET_UCONFIG_REG`.

- *CPU reads the wrong instance* (an IB writes the index inside steps 2-5). Detected: `idx` (step
  5) and, for a foreign counter user, `sel` / `cntl` / `reset`. Not detected: an IB that writes and
  restores the same word inside one sequence (it would have to restore exactly the CPU's word).
- *The IB's own writes misdirected* (a write steered by the CPU's word while it is not
  broadcast, H-steer): its exposure is `t_seq` per 10 ms, measured and reported (`t_seq` mean /
  10 ms). A second effect, no source: if the IB writes the index with the ME's CAM holding that
  same value from before the CPU's change, the CAM may skip it.
- *Step 1's loads write no `GRBM_GFX_INDEX`*: `pm_sample --load` without `--counters` and its
  bracket IBs carry no `SET_UCONFIG_REG` (`load_ib_check()`, `tests/perf/README/pc-sample.md`
  "In-IB counting"); `overdraw` (L4) draws through the SDK, and no file under `sdk/` or
  `tests/perf/overdraw*` names `GRBM_GFX_INDEX` or its address 0x30800 (grep, 2026-12-09; only
  the proposal does); the kernel's ring packets carry none (section 1).
  So the only IB-side writers in step 1 are the reference cases (`--counters`, never while
  observing) and C3 (on purpose). What step 1 can show for the IB side is that a load's records
  and its exact VALU count (J1) are unharmed while the CPU sequence runs; it cannot prove
  H-steer false. Titles that program counters are the policy's backstop case (5A(2)), judged in a
  later step; `CP_GFX_INDEX_MUTEX` is the kernel's own answer on GC 11, unproven on GC 10.1.

**(b) GFXOFF.** The driver never allows it on GC 10.1.3 (section 1), so no read needs it held
off; the period still brackets its access with `amdgpu_gfx_off_ctrl(false / true)` as the
kernel's own GC readers do (a counter step, no SMU message while the count stays above 0).
Detected: `stall`; `amdgpu_gfxoff` read 0 before and after each run (P and M). H-gfxoff is judged
on the longest idle gap (`p1-idle-obs`, 5 s of a GFX ring with no work).

**(c) Another programmer of the counters.** `pc_sample` and `pm_sample --counters` begin with
DISABLE_AND_RESET and end at DISABLE_AND_RESET with the index at broadcast (pc_regs.h,
`pc_ib_check()`). Kept apart in time: every reference case first reads the mode file and exits 1
unless it is `fixed`; every observe case writes `fixed` on every exit (a shell `trap`). The kernel's
entry reprograms from DISABLE_AND_RESET, so a reference case leaves nothing it depends on. Seen if
it happens anyway: `reset`, `cntl`, `sel`. C3 runs `pc_sample` inside an observe session on
purpose and requires the flags.

**(d) The cost.** `t_seq` and the work's time per period, from `ktime_get_ns()` (count, sum,
min, max), at idle (`p1-idle-obs`) and under each load; reported as the mean share of the 10 ms
period. Not judged: no source sets a limit; S6's one SMU message (14.7-23.2 us) is the scale. The
effect on `P1` is step 2's.

**(e) Boot.** Nothing runs at boot (section 3); `p1-boot` checks it on the board, and the image
passes `os/build.sh test` before it goes into a batch (the proposal's two limits). Not covered by
the smart plug: a kernel that does not boot (the proposal's "Safety of the board runs").

## 5. The judgement

`dev(x)` is S3's (the largest relative deviation of a repetition from the median). Every rule
below is computed by a new `tests/perf/policy_judge.py` from the captures; its `--selftest` holds
a world for each rule failing alone and each control.

### 5.1 The probe (H-start, H-latch, H-rb)

`p1-probe-idle` judges GRBM and the read-backs only (SQ and GL2C count nothing at idle, so their
idle class is NOT STARTED by construction and is not used). GRBM again, SQ and GL2C under L3
(`p1-probe-L3`, `pm_sample
--load 1000` with the memory kernel). L3 streams both: 46.4 `INSTS_VALU` and 46.4 `REQ` per CP
tick, against L1's 0.00114 `REQ` per CP tick, whose few requests a wave come at its start and end
(K-c), so a 1 ms window under L1 may hold none (S7's capture table `private/power/s7/tall.json`,
L1-1000 and L3-1000 rows). With `d12 = R2 - R1`, `d23`, `d34`, `d45` (64-bit), per block, the
classes are exhaustive:

- **NOT STARTED**: every `R` is 0 (H-start false);
- **LIVE**: `d12 > 0` and `d34 > 0` (it moves with no write);
- **LATCHED**: `d12 = 0`, `d23 > 0`, `d34 = 0`, `d45 > 0`;
- **STUCK**: every `d` is 0 and `R1 > 0` (a CPU write does not sample);
- **UNCLASSIFIED**: anything else (e.g. `R1 = R2 = R3 = 0 < R4`, a negative `d`, a block that
  moves only sometimes).

Read-backs, per register (the probe holds every word in full): **RB EXACT** (equal to the word
written); **RB OUTSIDE** (equal in the compared field of section 3, different elsewhere, e.g.
`CP_PERFMON_CNTL` 0x001 after 0x401: `SAMPLE_ENABLE` self-clearing): allowed, the flags are not
affected, reported with the bits that differ; **RB FIELD DIFF** (the compared field differs): that
flag would fire every period.

**The gate for run M**: every block of `p1-probe-L3` LIVE or LATCHED (GRBM also at idle), no RB FIELD DIFF, and NO GFXOFF SEEN (5.3).
Otherwise run M does not run and step 1 ends with: **CPU CANNOT SAMPLE** (a block STUCK or NOT
STARTED: the proposal's 1A goes back to the author, no fallback is invented here); **PROBE
UNCLASSIFIED** (the raw values reported; an amendment written before any further run decides);
**RB FIELD DIFF** (named: the detector and the flag logic of section 3 cannot work as designed,
an amendment to this design and to 5A(2) first). The class sets the skew term: LATCHED
`e_skew = 0`; LIVE `e_skew = 2 t_seq,max / T`, `T` the summed length of the windows a rate uses
(a window's counts telescope, so only its two ends carry the within-sequence skew).

### 5.2 The cases under load (run M)

At P = 1000 and 2000, for L1 (FMA), L2 (LDS), L3 (memory), as S7 defined them
(`research/bc250-power-characterization.md` section 5; 4096 groups, 65536 iterations, 20
repetitions, brackets), in this order: the reference `m1-ref-P-L-g4096`, `-g8192`
(`pm_sample --load P --blob X --counters --groups G`, mode `fixed`), then `m1-obs-P-L`
(`observe`; 0.5 s idle; `pm_sample --load P --blob X`; 0.5 s idle; `fixed`).

**Data checks** (a failure makes the point NOT JUDGED, named): no other GPU client (fdinfo before
and after, `char_fdinfo.sh`, design 7.2); `pm_sample` exit 0 with its record and bracket checks;
the reference pair's 7.2 B (launch equal; L3's tail as amendment 3 D4); no flag in the observe
session (except `sel` in `m1-ctl-1000-L1`, which C1 requires); no ring overflow; the kernel log clean (section 6).

**Windows under load.** Each sample's `t0` is placed on the CP's time line by the case's own
bracket fit (`research/bc250-power-telemetry-reading/amendment-5.md`, as `pm_judge` uses it). A
window (two consecutive samples) is under load when both ends lie inside one repetition's
`[min r1, max r0]` (design 4.2.1 branch A); the first and last such window of each repetition are
dropped (a 10 ms guard against the fit's error, Ariel's choice); each repetition needs at least 3
left. Rate per repetition: `a_X(rep) = sum dX / sum dCOUNT` over its windows; the point's `a_X,k`
is the median over repetitions, `dev_k` its `dev`.

**J1, exact total (the comparison with `pc_sample`), L1 at 1000 and 2000, tolerance 0.** The
kernel's `INSTS_VALU`, summed over every period whose end `t0` is after the load's start
(CLOCK_MONOTONIC logged by the case just before `pm_sample` starts; so the period that spans the
start is counted) up to the last period before `fixed` is written (0.5 s after `pm_sample`
exits, the GPU idle: nothing of the load is left out), equals K-b's sampler-case expectation `n x reps x (4096 V(65536) + 2 V(1))`, n = 1:
**5 905 739 898 a repetition, 118 114 797 960 for 20** (design 8.1 K-b; every `pc_sample` case of
run 0b met it exactly). What appears before the load (S7's leftover of uncounted bracket waves,
amendment 3 F1) is reported, not judged.

**J2, the rate against the in-IB slope**, at every point for `INSTS_VALU` (L1, L2, L3),
`INSTS_LDS` (L2), `REQ` (L3):

    a_X,ref = (med N8_X - med N4_X) / (med N8_COUNT - med N4_COUNT)
    |a_X,k / a_X,ref - 1| <= tol_J2 = dev_k + tau_X + tau_COUNT + t_add + e_skew
    tau_Y = (dev(N8_Y) med N8_Y + dev(N4_Y) med N4_Y) / (med N8_Y - med N4_Y)

Derivation: each median lies within `dev N` of every dispatch of its case, so a difference of two
medians is off by at most the sum of the two `dev N` terms (design 4.2.1's `tol_s`, first term);
a ratio of two such differences is off by at most the sum of their relative bounds (first order).
The time term of `tol_s` (`Y = c1 - c0`) does not enter: both sides are counts of the same
dispatches, cycles from `COUNT` on both (H-cnt: `COUNT` is the clock in effect, results.md). For step 2:
these `a_X` are per `COUNT` tick, M-P's per cycle of `f` (`f_rt q_H`); they differ by `C_COUNT`,
within about 1e-4 of 1 at most points (results.md "H-cnt": median 0.999895, range 0.999765-1.000551). The
kernel's median is within `dev_k` of every repetition. `t_add` is amendment 3 D4's tail term, L3
only, from the same reference pair. `e_skew` is 5.1's.

From S7's own captures (runs 1 and 2, re-derived with `char_judge.slope()`, observed):

| Point | `tau_X` | `tau_COUNT` | `t_add` | sum |
|---|---|---|---|---|
| L1-1000 VALU | 5.9e-6 | 1.67e-4 | | 1.7e-4 |
| L1-2000 VALU | 5.8e-6 | 2.06e-4 | | 2.1e-4 |
| L2-1000 VALU / LDS | 9.2e-6 / 3.7e-9 | 2.18e-4 | | 2.3e-4 / 2.2e-4 |
| L2-2000 VALU / LDS | 9.2e-6 / 3.7e-9 | 2.43e-4 | | 2.5e-4 / 2.4e-4 |
| L3-1000 REQ | 0 | 1.31e-3 | 2.41e-2 | 2.5e-2 |
| L3-2000 REQ | 0 | 1.19e-3 | 3.27e-2 | 3.4e-2 |

So J2 resolves about 2e-4 on L1 / L2 (plus `dev_k` and `e_skew`, measured in the run) and only
2.5-3.4 % on L3, as S7's own L3 slopes did (the tail). That is the honest limit of the comparison
for `REQ`; `REQ`'s exactness rests on K-c' (S7), not on step 1.

**J3, must not move**: over each `m1-obs-P-L1`, `INSTS_LDS` and `INSTS_EXP` totals 0 (K-b' 3.1
item 4; no export in L1); over `p1-idle-obs`, `INSTS_VALU`, `INSTS_LDS`, `INSTS_EXP` and `REQ` 0
(S7's L0 rows at 1000, 1500, 2000: all four 0, `private/power/s7/tall.json`).

**J4, moves**: `INSTS_LDS` > 0 in L2 and `REQ` > 0 in L3 (in J2); `INSTS_EXP` > 0 in
`m1-obs-1000-L4` (`overdraw --mode max --layers 64`, S7's L4; its rate reported beside S7's
1.2965 per CP tick (L4-1000 row, `private/power/s7/tall.json`), not judged: S7 measured it with `pc_sample` windows, not comparable).

**Controls** (each must fail its rule, else the check is CONTROL BLIND and fails):

- **C1, a wrong select** (`m1-ctl-1000-L1`, `observe-control`: SQ slot 2 is written `INSTS_SALU`
  0x3c \| 0xF000 while the expected word stays `INSTS_VALU`). Its periods keep their deltas
  despite `sel` (section 3), so J2 is computed on them as on any obs case, against
  `m1-ref-1000-L1`'s `a_VALU,ref`. J2 for VALU must fail (S7's K-d: SALU / VALU = 673054720 /
  7385169920 = 0.091 in the FMA kernel, so `|a/a_ref - 1|` about 0.91 against about 2e-4), and
  `sel` must be set in every period. If 5.1 found the select's `PERF_SEL` RB FIELD DIFF, run M does
  not run at all (the gate), so C1 is never judged blind.
- **C2, the sum over SEs** (offline, on J1's data): J1 with SE 0's total alone must fail (S7 saw
  instructions on both SEs, amendment 3 F1).
- **C3, a foreign programmer** (`m1-foreign-pc`, last: `observe`; `pc_sample --period-ms 100
  --seconds 1`, GPU otherwise idle; `fixed`): `reset` or `cntl` must be counted at least once. This
  case is the race of 4a provoked on purpose, so it runs last; its counts are not used.

### 5.3 GFXOFF (H-gfxoff)

`p1-idle-obs`: 5 s of `observe` with no GPU client. **NO GFXOFF SEEN**: `stall` 0, every period's
`dCOUNT` > 0, `amdgpu_gfxoff` 0 before and after; `dCOUNT / dt` reported beside S7's idle
`COUNT` (10.158 per CP tick, L0-1000 row, `private/power/s7/tall.json`). Else **GFXOFF SEEN** (named), and the
policy's read path needs a decision before run M.

### 5.4 Verdicts

- **CPU COUNTERS MATCH**: 5.1's gate passed (every block LIVE or LATCHED, no RB FIELD DIFF); J1 at both clocks; J2 at every
  judged point and counter; J3; J4 (L2, L3); C1, C2, C3 failing as required; NO GFXOFF SEEN; every
  kernel log as section 6.
- **CPU COUNTERS DIFFER**: any of J1-J4 fails with its data checks met (each named with its
  numbers).
- **CPU CANNOT SAMPLE**, **PROBE UNCLASSIFIED**, **RB FIELD DIFF**: 5.1's gate failed; run M not
  run.
- **RB OUTSIDE** is reported with the verdict (which bits); it fails nothing.
- **NOT JUDGED**: a point whose data checks fail (named); the verdict then covers the rest.
- Reported with every verdict, never judged: the probe classes, `t_seq` and the work's time,
  `dev_k`, `e_skew`, the leftover before each load, L4's EXP rate, `t0`'s period jitter.

## 6. The runs

Plan `tests/plans/perf-policy.tests` (new), every case gfx-ok (render node, no screen, uid 0 on
ArielOS, no sudo), in ArielOS's safe mode as S7 (no launcher). **One run at a time; the kernel log
of every case read after each run.**

| Run | Cases, in order | About |
|---|---|---|
| P | `p1-safe`, `p1-dbg-mount`, `p1-boot` (mode `fixed`, no period, no 0004 line in the boot log), `p1-set-1000`, `p1-gfxoff-pre` (`amdgpu_gfxoff`), `p1-probe-idle`, `p1-probe-L3` (`pm_sample --load 1000` L3 behind it, `probe` 1 s in), `p1-idle-obs`, `p1-gfxoff-post` | 2 min |
| M | `m1-safe`, `m1-gfxoff-pre`, `m1-set-1000`; for L1, L2, L3: `m1-ref-1000-L-g4096`, `-g8192`, `m1-obs-1000-L`; `m1-obs-1000-L4`; `m1-ctl-1000-L1`; `m1-set-2000`; for L1, L2, L3 the same at 2000; `m1-set-1000`; `m1-gfxoff-post`; `m1-foreign-pc` | 8 min |

Run M runs only after run P is judged (5.1, 5.3). Each run ends at 1000 MHz (`gpu-clock-set`,
`clk_pairs/*.pair`, 1000 mV); the mode ends `fixed`.

**Kernel log**: each `set-*` case exactly its 9 `Unsupported clock type` lines (S7's rule);
`m1-ctl-1000-L1` exactly one `clock policy: sel` line; `m1-foreign-pc` one line per flag kind it
sets; every other case nothing. An `Illegal register access`, a ring timeout, a GPU reset or an
SMU line ends the sequence (`docs/DECISIONS.md` 2026-11-26).

**Envelope** (the proposal's "Safety of the board runs"): 1000-2000 MHz, 1000 mV, one run at a
time; **unattended** (item 7, answered 2026-12-09), a hang recovered by the author's smart plug
(the pendrive's image boots again; nothing of 0004 runs at boot).

**What each needs**: the image with patch 0004, built and passed by `os/build.sh test`, put on
the board only through a board batch (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions": one image from one
commit for the session; this track never runs `ariel update` or `ariel sync`); the plan run with
`ariel test` from the batch's commit (the "Deployed commit" checked). No `ariel hot`: no title
runs in step 1.

## 7. What is not judged in step 1

- Any clock write, the model's clock (M-P solved, 4A) and its log: steps 2-3. `observe` here
  exports counters only, though 6A's `observe` will also compute the clock.
- `Power[1]`, the reads' effect on `P1`, the cost against a limit (none has a source).
- H-steer, and the race with an IB that writes `GRBM_GFX_INDEX` (a title, the launcher): step 1's
  loads write none; `CP_GFX_INDEX_MUTEX` untried.
- The backstops' latch (5A): step 1 only counts the flags.
- 1500 MHz, L0's rates, L4's rate, the launcher, title D.
- Suspend / resume or a GPU reset with `observe` on (the board does neither in these runs; a reset
  skips periods by the trylock, untested).
- Long sessions (hours), and `REQ` finer than L3's 2.5-3.4 % (S7's tail).
