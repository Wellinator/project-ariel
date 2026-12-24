# gfx1013 performance counters: GRBM, GRBMSE, RLC, SQ, GL2C, TCP (survey, step S2, 2026-11-26)

Step S2 of `research/bc250-ps5-power-model.md` (its section 9 holds the conclusions and the
board checks). Offline: Mesa and the kernel read, nothing run on the board.

Sources: Mesa 26.2.6 (`/opt/src/mesa-26.2.6`, image `ariel-mesa:26.2.6-f44`), paths under `src/amd/`
unless noted. Linux master (raw.githubusercontent.com, fetched 2026-11-26): `gc_10_1_0_offset.h`,
`gc_10_1_0_sh_mask.h`, `navi10_enum.h`, `amdgpu_cs.c`, `amdgpu_ctx.c`, `gfx_v10_0.c`.
Byte addresses are Mesa's (`R_xxxxxx`, confirmed in `registers/gfx10.json` register_mappings);
kernel dword offsets are `mm*` with BASE_IDX 1 (byte = (mm + 0xA000) * 4, e.g. 0x3040 -> 0x34100).

## 1. Which branch gfx1013 takes, and gating

| Fact | Source |
|---|---|
| GC IP 10.1 -> `gfx_level = GFX10` (not GFX10_3) | `common/ac_gpu_info.c:774-775` |
| `CHIP_GFX1013 /* AMD BC-250 */` sits between NAVI10 and NAVI21 | `common/amd_family.h:107-112` |
| `ac_init_perfcounters`: `case GFX10: ac_gfx10_get_perfcounters()` (table `groups_gfx10`) | `common/ac_perfcounter.c:708-723`, `ac_perfcounter_gfx10.c:787-825` |
| RADV always builds the table (`ac_init_perfcounters` at device init) | `vulkan/radv_physical_device.c:2819` |
| **VK_KHR_performance_query is OFF on GFX10**: `radv_perf_query_supported` = `gfx_level == GFX10_3 \|\| (GFX11..<GFX12)`, and not in RGP trace mode. No env/perftest override found. Reason for excluding GFX10: no source found | `vulkan/radv_physical_device.c:57-65, 760` |
| radeonsi exposes the counters on GFX10 (GL perf monitors / HUD) unless `RADEON_DISABLE_PERFCOUNTERS` | `gallium/drivers/radeonsi/gfx/si_gfx_screen.c:1013-1014` |
| GFX10 quirk `never_stop_sq_perf_counters` (GFX10 and GFX10_3): radeonsi samples with `START_COUNTING\|SAMPLE_ENABLE` instead of `STOP_COUNTING`; RADV ignores it (only used on 10_3 anyway) | `common/ac_gpu_info.c:1044-1045`, `si_perfcounter.c:170-175`, `radv_perfcounter.c:68-74` |
| GFX1013 compute queue disabled by Mesa ("known to have broken compute queue") -> sample on GFX ring | `common/ac_gpu_info.c:486-489` |

## 2. Blocks on GFX10 (table `groups_gfx10`, Mesa `ac_perfcounter_gfx10.c`)

| Block | Distribution / flags | Counters | Select regs | Counter regs (LO; HI = LO+4) | Selectors | Source |
|---|---|---|---|---|---|---|
| GRBM | global | 2 | `GRBM_PERFCOUNTER0_SELECT` 0x36100 (mm 0x3840), `..1_SELECT` 0x36104 (mm 0x3841) | `GRBM_PERFCOUNTER0_LO` 0x34100 (mm 0x3040), `..1_LO` 0x3410C (mm 0x3043) - not stride 8, explicit list | 46 | gfx10.c:144-161, 803; offset.h:8219-8225, 8797-8799 |
| GRBMSE | per SE | 4 (one per SE0..SE3) | `GRBM_SE0..3_PERFCOUNTER_SELECT` 0x36108/0C/10/14 (mm 0x3842..) | `GRBM_SE0_PERFCOUNTER_LO` 0x34114 (mm 0x3045), stride 8 | 18 | gfx10.c:163-178, 804; offset.h:8227, 8801 |
| RLC | global | 2 | `RLC_PERFCOUNTER0_SELECT` 0x37304 (mm 0x3cc1), `..1_SELECT` 0x37308 | `RLC_PERFCOUNTER0_LO` 0x35200 (mm 0x3480), `..1_LO` 0x35208 | 6 | gfx10.c:643-656, 808; offset.h:8607-8613, 9139-9141 |
| SQ | per SE, `AC_PC_BLOCK_SE\|SHADER`; select OR `SQC_BANK_MASK(15)` (bits 15:12) | 16 | `SQ_PERFCOUNTER0..15_SELECT` 0x36700..0x3673C (mm 0x39c0..0x39cf); `SQ_PERFCOUNTER_CTRL` 0x36780 (mm 0x39e0) | `SQ_PERFCOUNTER0_LO` 0x34700 (mm 0x31c0), stride 8 (15_LO 0x34778) | 511 | gfx10.c:685-719, 811; offset.h:8363, 8901-8933; sh_mask.h:31594-31600 |
| GL2C | global, instances = `num_tcc_blocks` | 4 | `GL2C_PERFCOUNTER0..3_SELECT` 0x36E00/08/10/14 (mm 0x3b80..); `SELECT1` 0x36E04/0C | `GL2C_PERFCOUNTER0_LO` 0x34E00 (mm 0x3380), stride 8 | 234 | gfx10.c:555-579, 802; ac_perfcounter.c:769-772; offset.h:8495, 8989 |
| TCP | per SA, instances = `max_good_cu_per_sa`, `SE\|INSTANCE_GROUPS\|SHADER_WINDOWED` | 4 | `TCP_PERFCOUNTER0..3_SELECT` 0x36D00/08/10/14 (mm 0x3b40..); `SELECT1` 0x36D04/0C | `TCP_PERFCOUNTER0_LO` 0x34D00 (mm 0x3340), stride 8 | 76 | gfx10.c:721-746, 814; ac_perfcounter.c:783-786; offset.h:8479, 8977 |

Control registers: `CP_PERFMON_CNTL` 0x36020 (mm 0x3808; PERFMON_STATE[3:0], SPM_PERFMON_STATE[7:4],
PERFMON_ENABLE_MODE[9:8], PERFMON_SAMPLE_ENABLE bit 10; sh_mask.h:30929-30932); `GRBM_GFX_INDEX` 0x30800
(INSTANCE_INDEX 0, SA_INDEX 8, SE_INDEX 16, SA_BCAST 29, INSTANCE_BCAST 30, SE_BCAST 31; sh_mask.h:27814-27819);
`RLC_PERFMON_CLK_CNTL` 0x37390 (PERFMON_CLOCK_STATE bit 0); `COMPUTE_PERFCOUNT_ENABLE` 0xB82C (SH reg);
`SQ_PERFCOUNTER_CTRL` PS..CS_EN bits 0..6, CNTR_RATE at bit 8 (sh_mask.h:31738-31746).
`CP_PERFMON_STATE`: 0 DISABLE_AND_RESET, 1 START, 2 STOP (gfx10.json enum; navi10_enum.h:15808-15815).
Event types: CS_PARTIAL_FLUSH 7, PERFCOUNTER_START 23, PERFCOUNTER_STOP 24, PERFCOUNTER_SAMPLE 27 (gfx10.json `VGT_EVENT_TYPE`).
gfx10.json has **no** perf-select enums; event IDs below come from `navi10_enum.h` (kernel) and `radv_perfcounter.c`.

## 3. Useful events (select IDs)

| Block | Event | ID | Kernel `navi10_enum.h` | Mesa `radv_perfcounter.c` | Agree? |
|---|---|---|---|---|---|
| GRBM | COUNT | 0x0 | :15602 | - | semantics not documented |
| GRBM | GUI_ACTIVE | 0x2 | :15604 | :164 `GRBM_PERF_SEL_GUI_ACTIVE`, :232 "GPU active cycles" (unit CYCLES) | yes |
| GRBM | CP_BUSY 0x3, SPI_BUSY 0xb, TA_BUSY 0xd, RLC_BUSY 0x1b, TCP_BUSY 0x1c, GE_BUSY 0x20, EA_BUSY 0x23, GL2CC_BUSY 0x28 | - | :15605-15641 | - | kernel only |
| SQ | CYCLES 0x2, BUSY_CYCLES 0x3 | - | :13192-13193 | - | kernel only |
| SQ | WAVES 0x4 (WAVES_32 0x5, WAVES_64 0x6), LEVEL_WAVES 0x7, WAVE_CYCLES 0x1a | - | :13194-13197, 13216 | :194 WAVES=0x4 | yes (0x4) |
| SQ | INSTS_ALL 0x31 | - | :13239 | :195 | yes |
| SQ | INSTS_VALU 0x40, INSTS_SALU 0x3c, INSTS_SMEM 0x3d, INSTS_LDS 0x3b, INSTS_GDS 0x37 | - | :13245-13254 | :196-200 | yes |
| SQ | INSTS_TEX (VMEM) 0x44, TEX_LOAD 0x45, TEX_STORE 0x46, INSTS_FLAT 0x39 | - | :13247, 13258-13260 | :201-202 (0x45/0x46) | yes |
| SQ | INSTS_EXP (export) 0x38, INSTS_BRANCH 0x32, INSTS_SENDMSG 0x3f | - | :13240-13253 | - | kernel only |
| SQ | INST_CYCLES_VALU 0x75, INST_CYCLES_VMEM 0x78, INST_CYCLES_LDS 0x7b, INST_CYCLES_EXP_GDS 0x7e | - | :13307-13318 | :203 (0x75) | yes (0x75) |
| GL2C | CYCLE 0x1, BUSY 0x2, REQ 0x3, READ 0x6, WRITE 0x7 | - | :15298-15304 | :174 REQ=0x3 | yes (0x3) |
| GL2C | HIT 0x22, MISS 0x23 | - | :15331-15332 | :176 MISS_GFX101=0x23 | yes |
| GL2C | MC_WRREQ / EA_WRREQ_64B / EA_RDREQ_32B..128B | kernel 0x45 / 0x46 / 0x53..0x56 | :15366-15381 | :177-182 GFX101 = 0x4b / 0x4c / 0x59..0x5c | **NO** (Mesa = kernel + 6) |
| TCP | "REQ", "REQ_MISS" | Mesa 0x9 / 0x12 | kernel names 0x9 TCP_TCR_STARVE_CYCLES, 0x12 TCR_RDRET_STALL (:15123, :15132) | :219-220 `TCP_PERF_SEL_REQ_GFX10`, `REQ_MISS_GFX10` | **NO** |
| TCP | TOTAL_ACCESSES 0x1c, TOTAL_READ 0x1d, TOTAL_WRITE 0x1f, TOTAL_HIT_LRU_READ 0x20, TOTAL_MISS_LRU_READ 0x21, TCC_READ_REQ 0x41, TCC_WRITE_REQ 0x42 | - | :15142-15180 | - | kernel only |
| RLC | (6 selectors) | - | no RLC perf-select enum in navi10_enum.h | - | **no source found** |

Note: RADV's `_GFX101` GL2C/TCP IDs are never used by RADV at run time (the query is off below GFX10_3, sec. 1),
so they have no run-time test behind them in RADV; the kernel enum is the Navi1x header. Neither is verified on gfx1013.

## 4. RADV's sample sequence (`vulkan/radv_perfcounter.c`, all GFX ring PM4 from a user IB)

Begin (`radv_pc_begin_query`, :671-733):
1. WRITE_DATA fence=0; wait idle = EVENT_WRITE CS_PARTIAL_FLUSH + ACQUIRE_MEM (size 0xffffffff, GCR_CNTL 0) + PFP_SYNC_ME (:592-615).
2. `CP_PERFMON_CNTL = DISABLE_AND_RESET` (:52-57).
3. `RLC_PERFMON_CLK_CNTL.PERFMON_CLOCK_STATE = 1` (inhibit perfmon clock gating; `common/ac_cmdbuf_cp.c:588-603`).
4. `SPI_CONFIG_CNTL` with ENABLE_SQG_TOP/BOP_EVENTS=1 (written as uconfig R_031100 on GFX9+; `ac_cmdbuf_cp.c:606-630`).
5. `SQ_PERFCOUNTER_CTRL = 0x7f` (all stages; GFX10 writes only CTRL, :18-35).
6. Per pass, under COND_EXEC: SET_UCONFIG_REG `xxx_PERFCOUNTERn_SELECT = event | select_or`, with the packet's
   RESET_FILTER_CAM bit (bit 2 of the header) set on GFX10 GFX ring ("ME CAM ... can skip register writes due to
   GRBM_GFX_INDEX"; `common/ac_cmdbuf.h:330-345`, :298-303); `SELECTn1 = 0` for each SPM module (:517-547).
7. `GRBM_GFX_INDEX` = SE/SA/INSTANCE broadcast (:494-513); then stop-and-sample once (baseline), then
   `CP_PERFMON_CNTL = START_COUNTING` (:60-65), EVENT_WRITE PERFCOUNTER_START + SH `COMPUTE_PERFCOUNT_ENABLE=1` (:37-49).

Sample/stop (`radv_pc_stop_and_sample`, :618-668): EVENT_WRITE PERFCOUNTER_SAMPLE (:76-81) -> wait idle ->
GRBM_GFX_INDEX broadcast -> PERFCOUNTER_STOP + COMPUTE_PERFCOUNT_ENABLE=0 -> `CP_PERFMON_CNTL = STOP_COUNTING |
PERFMON_SAMPLE_ENABLE` (:68-74) -> for every SE (if `AC_PC_BLOCK_SE`) and instance: GRBM_GFX_INDEX = that SE/instance,
then per counter COPY_DATA src_sel=PERF(4) reg=LO>>2, dst=TC_L2(2), COUNT_SEL (64-bit LO+HI), WR_CONFIRM (:550-589;
`common/sid.h:99-113`). End (`radv_pc_end_query`, :736-763): EOP fence + WAIT_REG_MEM, wait idle, sample,
DISABLE_AND_RESET, SPI_CONFIG_CNTL events off, clock gating allowed again.

Profiling lock: `vkAcquireProfilingLockKHR` -> `AMDGPU_CTX_OP_SET_STABLE_PSTATE` (instance profile pstate) via the
winsys (`vulkan/radv_device.c:1935-1975`, `winsys/amdgpu/radv_amdgpu_cs.c:1600-1636`; kernel `amdgpu_ctx.c:711-718`).
This pins the clock for reproducibility; it is not needed to program the registers.

## 5. May a user IB program them? (amdgpu, gfx10)

| Fact | Source |
|---|---|
| CS submit only parses/patches IBs when the ring has `parse_cs`/`patch_cs_in_place`; gfx_v10_0.c defines neither (grep: no match) -> no register validation for gfx10 user IBs | `amdgpu_cs.c:1056, 1086-1098`; `gfx_v10_0.c` |
| Protection is in the CP: a privileged register write raises PRIV_REG_INT -> "Illegal register access in command stream" | `gfx_v10_0.c:9383-9389, 9244-9258` |
| All registers above are in the uconfig range (0x30000-0x3FFFF, `CIK_UCONFIG_REG_OFFSET`, `common/sid.h:22`) written with SET_UCONFIG_REG (0x79) by RADV and radeonsi from user IBs; Mesa notes SPI_CONFIG_CNTL was protected only on GFX6-8 | `common/ac_cmdbuf_cp.c:623-627` |
| RADV needs from the kernel only: CS submit, a BO for results, optionally STABLE_PSTATE; no AMDGPU_INFO query, no module parameter, no reserved VMID (VMID reservation / `update_spm_vmid` is for SPM/SQTT streaming, `gfx_v10_0.c:8307-8335`) | `radv_perfcounter.c`, `radv_device.c:1952` |
| Kernel touches `RLC_PERFMON_CLK_CNTL` itself only in `gfx_v10_0_update_perfmon_mgcg` (RLC funcs) | `gfx_v10_0.c:4557-4571, 4581` |
| `amdgpu.cg_mask` / `pg_mask` change clock/power gating globally (could affect counting) | `amdgpu_drv.c:537, 545` |

## 6. gfx1013-specific

No perf-counter exception for CHIP_GFX1013 / IP 10.1.3 in Mesa (`ac_perfcounter*.c`, `radv_perfcounter.c`) or in
`gfx_v10_0.c` (its IP_VERSION(10,1,3) cases are golden settings, fw-write-wait, clock counter, RLC funcs). Silence.
Only adjacent facts: compute queue disabled (sec. 1) and GFX10's `never_stop_sq_perf_counters`.
