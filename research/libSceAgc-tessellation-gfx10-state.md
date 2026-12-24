# libSceAgc: the state of a tessellated draw on GFX10 / gfx1013 (study, 2026-12-09)

Status: research only, offline (no board run, no code change). It answers: what does a
tessellated draw need on GFX10 that title D's setup may lack or get wrong, and what is the most
likely cause of the hang of runs `tess3`, `tess5`, `tess6` and `tess7` (`TODO/part3-title-d.md`).
Companion of `research/libSceAgc-tessellation-notes.md` (the hull branch, who supplies the ring
V#s). Nothing here is proven on the board; each candidate cause ends with the line, dump or
experiment that settles it.

Sources (all read on 2026-12-09):

- Mesa 26.2.6 in `ariel-mesa:26.2.6-f44` (`/opt/src/mesa-26.2.6`): `src/amd/registers/gfx10.json`
  and `gfx103.json` (fields), `src/amd/common` (`ac_cmdbuf.c`, `ac_cmdbuf_cp.c`, `ac_gpu_info.c`,
  `ac_shader_util.c/.h`, `amd_family.h`, `sid.h`), `src/amd/vulkan` (RADV: `radv_cmd_buffer.c`,
  `radv_shader.c`, `radv_shader_info.c`, `radv_queue.c`, `radv_physical_device.c`),
  `src/gallium/drivers/radeonsi` (`si_state_draw.cpp`, `gfx/si_state_shaders.cpp`).
- RADV on the gfx1013 drm-shim (`RADV_DEBUG=info`, `AMDGPU_GPU_ID=gfx1013`, the board's device
  info): `max_se 2`, `max_sa_per_se 2`, `max_good_cu_per_sa 6`, `cu_mask 0x3f` per SA,
  `has_distributed_tess 1`, `tess_factor_ring_size 72 KB`, `tess_offchip_ring_size 3072 KB`,
  `hs_offchip_workgroup_size 32768 B`, `lds_alloc_granularity 512`, `pc_lines 1024`.
- Linux v6.18 (raw.githubusercontent.com, read only): `drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c`,
  `amdgpu_ib.c`, `clearstate_gfx10.h`, `include/asic_reg/gc/gc_10_1_0_default.h` (the reset values
  of GC 10.1.0, Navi10; the kernel has no 10.1.3 file, so for gfx1013 they are an assumption).
- Board logs (local, `private/`): `run-20261209-tess7.log` and `.dmesg-live`, `run-20261209-tess6`
  and `run-20261209-tess4-5.dmesg-live`, `run-20261207-dump1.log`; the dumped shader headers of run
  `dump1` (`private/work/titleD/tess/dump1/`). Only register values and counts are quoted here.

gfx1013 is GFX10 (10.1), not GFX10.3: `amd_family.h:106-110` lists `CHIP_GFX1013` under "GFX10.1
(RDNA 1)", and `ac_gpu_info.c:340` "GFX1013 is GFX10 plus ray tracing instructions". Where a
field moved in 10.3 (`gfx103.json`), the GFX10 layout applies.

## 1. What the board showed (facts)

- Every tessellated draw logged in `tess3`..`tess7` has the same state: VGT_SHADER_STAGES_EN
  `0x260210d`, VGT_LS_HS_CONFIG `0xc355`, VGT_TF_PARAM `0x40049`, the hull program in
  SPI_SHADER_PGM_LO_LS (SH `0x148`), PGM_LO_HS (SH `0x108`) not written, factor ring
  `0x20015bc000` / `0x3fff8` bytes, VGT_HS_OFFCHIP_PARAM `0x1ff` (preamble line of `tess7`).
- The draw packet is `0xc0083800`: PKT3 opcode `0x38` = `PKT3_DRAW_INDEX_INDIRECT_MULTI`
  (`sid.h:87`), an indexed draw whose arguments and count are read from GPU memory.
- Tessellation works most of the time: in `tess7` the stopping buffer's tessellated draw is the
  walk's draw number 1192, so about 1,190 tessellated draws finished before it; in `tess3` the
  loading screen ran about 6,400 graphics buffers with them.
- The stop is always a graphics buffer of about 3,330 dwords (`tess5` #24044 3338, `tess6` #26882
  3338, `tess7` #35857 3329) that does not reach its first cut (dword 1639 in `tess6`, 1786 in
  `tess7`). In `tess7` it holds one tessellated draw, at dword 971 of a jump target; where that
  jump sits in the buffer is not logged, so the hang is not yet tied to that draw. Compute queue
  `0x3d` buffer #32174 stopped too in `tess7` ("cut 1 of 3 (dword 8294) not reached in 2 s", log
  line 36883), after the graphics stop.
- No page fault in `tess6` and `tess7` (`grep` "page fault" / "PROTECTION_FAULT": 0 lines); in
  `tess5` CPG faults came only after the first ring reset. In `tess7` the compute ring's timeout
  reads `signaled seq=91900, emitted seq=91900`: that ring had no unfinished work; in `tess6` it
  had one job left (`73881` / `73882`). The kernel printed "Dumping IP State" before each reset.
- The kernel's IP dump list for GFX10 (`gfx_v10_0.c` `gc_reg_list_10_1`) holds GRBM_STATUS,
  GRBM_STATUS2/3, CP_STALLED_STAT1/2, CP_BUSY_STAT, CP_IB1/IB2_BASE_LO/HI and `_BUFSZ`,
  CP_ME/PFP_INSTR_PNTR and the UTCL1/UTCL0 status registers of IA, WD, SQC, TCP: the place the CP
  stopped and which blocks were busy.

## 2. The four values, field by field

`gfx10.json` (Mesa 26.2.6); RADV's value for the same draw where it has one.

**VGT_SHADER_STAGES_EN** (context `0x2d5`, `0x28b54`) = `0x260210d`:

| Field (bits) | Value | Meaning | RADV, GFX10, tess + NGG (`radv_cmd_buffer.c:3931-3980`) |
|---|---|---|---|
| LS_EN (0-1) | 1 | LS_STAGE_ON | LS_STAGE_ON |
| HS_EN (2) | 1 | HS_STAGE_ON | 1 |
| ES_EN (3-4) | 1 | ES_STAGE_DS (the domain shader runs as ES) | ES_STAGE_DS when NGG |
| GS_EN (5) | 0 | | 0 without a GS |
| VS_EN (6-7) | 0 | unused with NGG | 0 |
| DYNAMIC_HS (8) | 1 | | `gfx_level != GFX9` -> 1 |
| PRIMGEN_EN (13) | 1 | NGG | 1 |
| MAX_PRIMGRP_IN_WAVE (15-18) | 0 | | **2** on GFX9+ (`:3968-3969`; radeonsi `si_state_draw.cpp:133`) |
| HS_W32_EN (21) | 1 | hull waves are wave32 | `key->hs_wave32` |
| GS_W32_EN (22) | 1 | NGG waves are wave32 | `key->gs_wave32` |
| PRIMGEN_PASSTHRU_EN (25) | 1 | NGG pass-through | when the NGG shader is pass-through |
| others | 0 | | NGG_WAVE_ID_EN only with streamout or a GS |

It is the prim state's `cx[0]`: the domain shader's `0x2402008` OR the hull's `0x200105` (log
lines `[agc] prim state 5..7 with a hull shader`). Non-tessellated draws of the title have
MAX_PRIMGRP_IN_WAVE 0 too, and run.

**VGT_LS_HS_CONFIG** (context `0x2d6`, `0x28b58`) = `0xc355`: NUM_PATCHES (0-7) **85**,
HS_NUM_INPUT_CP (8-13) **3**, HS_NUM_OUTPUT_CP (14-19) **3**. RADV writes NUM_PATCHES as the plain
count, not less one (`radv_cmd_buffer.c:4611-4613`). 85 patches of 3 control points make 255
threads per hull threadgroup: under the hardware limit of 256 (`ac_shader_util.c:942`, "256
threads per workgroup is the hw limit"); RADV would pick `192 / 3` = 64 (`:944`). The 5 hull
shaders dumped in `dump1` carry `0x1043f` (63 patches, 4 in, 4 out): the drawn hulls (`LS
0x22c5828100`, `0x22bd970100`) are other shaders, created after the dump's cap of 256.

**VGT_TF_PARAM** (context `0x2db`, `0x28b6c`) = `0x40049`: TYPE (0-1) 1 TESS_TRIANGLE,
PARTITIONING (2-4) 2 PART_FRAC_ODD, TOPOLOGY (5-7) 2 OUTPUT_TRIANGLE_CW, DISTRIBUTION_MODE
(17-18) **2 DONUTS**; NUM_DS_WAVES_PER_SIMD, DISABLE_DONUTS, RDREQ_POLICY, DETECT_ONE/ZERO, MTYPE
all 0. RADV: TYPE / PARTITIONING / TOPOLOGY from the shaders and DISTRIBUTION_MODE
`pdev->tess_distribution_mode` (`radv_cmd_buffer.c:6427-6428`), which is **TRAPEZOIDS** on gfx1013:
`has_distributed_tess` is true for `gfx_level >= GFX10` (`ac_gpu_info.c:1100-1101`) and TRAPEZOIDS
is taken for `family >= CHIP_POLARIS10` (`radv_physical_device.c:2836-2840`; radeonsi the same,
`si_state_shaders.cpp:194-200`). The dumped hulls carry `0x4004a` (TESS_QUAD, DONUTS): DONUTS is the
title's choice in every case seen.

**VGT_HS_OFFCHIP_PARAM** (uconfig `0x24f`, `0x3093c`) = `0x1ff`: on GFX10 OFFCHIP_BUFFERING bits
0-8 = **511** (512 buffers, the field is "count less one" from GFX8 on: `ac_gpu_info.c:1418-1419`
subtracts 1), OFFCHIP_GRANULARITY bits 9-10 = **0** = X_8K_DWORDS, 32 KiB per buffer. (`gfx103.json`
moves them to bits 0-9 and 10-11; not this chip.) 512 x 32 KiB = 16 MiB, the size the title maps
for its off-chip buffer at `0x2042000000` (`ring-origin-notes.md`, run `hull`). RADV for this board
(`ac_fill_tess_info`, `ac_gpu_info.c:1361-1435`): `num_workgroups_per_se = MIN2(4 * 6 * 2, 128)` =
48, times 2 SEs = 96, so `S_03093C_OFFCHIP_BUFFERING_GFX7(96 - 1)` = **`0x5f`**, a 3 MiB ring
(`tess_offchip_ring_size 3072 KB` on the drm-shim). Mesa caps GFX10 at 128 workgroups per SE
(`:1393-1395`); the title asks for 512 on 2 SEs.

## 3. The ring registers: units and alignment

| Register | Ariel writes (`sdk/src/draw.c:297-313`, `agc_submit_gpu.c:218-257`) | What the register takes | Check |
|---|---|---|---|
| VGT_TF_RING_SIZE (uconfig `0x30938`), SIZE bits 0-15 | `tf_size / 4` = `0x3fff8 / 4` = `0xfffe` | **dwords**: Mesa writes `tess_factor_ring_size / 4` (`ac_cmdbuf_cp.c:347`, `:360`); GFX11+ divides by SEs, GFX10 does not (`:349-352`) | OK, 65,534 dwords = 262,136 bytes, inside the title's 0x40000-byte mapping |
| VGT_HS_OFFCHIP_PARAM (`0x3093c`) | `b | a << 9` = `0x1ff` | GFX10 layout above | OK as a value; the field order (which argument of `sceAgcDriverSetHsOffchipParam` is which) is inferred from title A's wrapper, not known |
| VGT_TF_MEMORY_BASE (`0x30940`), 32 bits | `base >> 8` = `0x20015bc0` | **256-byte units**: Mesa writes `va >> 8` (`ac_cmdbuf_cp.c:362`) | OK; the base is 16 KiB aligned |
| VGT_TF_MEMORY_BASE_HI (`0x30984`), BASE_HI bits 0-7 | `base >> 40` = 0 | `S_030984_BASE_HI(va >> 40)` (`:367`) | OK |

- Alignment: RADV allocates its ring BO with 256-byte alignment in VRAM (`radv_queue.c:906-908`) and
  puts the factor ring after the off-chip ring (`ac_cmdbuf_cp.c:346`), so the hardware needs no more
  than 256 bytes. radeonsi aligns its ring to 2 MiB because "the shader only receives the high 13
  bits" (`si_state_shaders.cpp:3999-4009`): a radeonsi shader ABI, not a register rule; title D's
  shaders take the ring V#s from the title's own table (tessellation notes, section 4 point 3).
- The size is in bytes on the title's side: the title maps 0x40000 bytes at `0x20015bc000` and then
  calls `sceAgcDriverSetTFRing(0x20015bc000, 0x3fff8)`; read as dwords it would overrun the mapping
  four times. The kernel's reset value of VGT_TF_RING_SIZE is `0xc000` (`gc_10_1_0_default.h:1162`).
- The kernel writes none of the four on GFX10.1: its `_Sienna_Cichlid` / `_Vangogh` remaps
  (`gfx_v10_0.c:83-135`) are GFX10.3; the golden list of Cyan Skillfish (`:3581-3616`) has
  GE_FAST_CLKS and cache / DB / PA settings, no VGT, GE_CNTL or SPI_SHADER register.

**Order differs from RADV.** RADV writes the rings with `VS_PARTIAL_FLUSH` then `VGT_FLUSH` before
them in every preamble variant (`radv_queue.c:1047-1058`); Ariel's preamble writes them after
CLEAR_STATE and its tables with no flush before, and its `VGT_FLUSH` comes after
(`draw.c:389-397`, `emit_preamble`). The preamble IB (`g->preamble`) opens every part of every
graphics job (`agc_submit.c`, function `gfx_part` (`:2964` at title-d of 2026-12-09), its `g->preamble` call at
`:2979` there; `:2884` in an earlier draft of this note was `cq_preamble`, the compute queues'): a
job is cut into parts at each wait carried on the CPU, and each part is its own kernel submission, so the rings can be rewritten
several times inside one title buffer. With one amdgpu context the kernel adds a pipeline sync
between submissions only for a dependency, a context switch or a VM flush
(`amdgpu_ib.c:198-203`). **Corrected 2026-12-10 (title F's reading, checked against main
of the same day):** the rewrite does not happen while earlier graphics work is in the GE. `gfx_part`
ends each part with `g->wait(seq, CUT_TIMEOUT_NS)` (or `hold_poll`, then the wait) before the
single graphics worker takes the next part, and the kernel's job fence is an end-of-pipe
RELEASE_MEM (`gfx_v10_0.c:8712-8743`); so each preamble is submitted only after the previous
graphics job has left the pipeline. Only compute work can overlap, and the compute preamble
(`cq_preamble`) writes no tess ring. Candidate 2 in section 6, downgraded.

## 4. The full list: what a GFX10 NGG tessellated draw carries, and who writes it here

Key: **(a)** the title's own PM4 (directly, or the registers `sceAgcCreatePrimState` /
`sceAgcCreateShader` hand it for its buffer); **(b)** Ariel's preamble (`draw.c` tables, the
tess rings, then the internal register defaults of `sceAgcInit` version 13 =
`agc_regdefs.c`'s version 11 internal groups); **(c)** nobody: CLEAR_STATE's value for context registers
(`clearstate_gfx10.h`), else the reset value (`gc_10_1_0_default.h`, Navi10) or whatever the
ring's last writer left (SH and uconfig registers are not touched by CLEAR_STATE). "Header" means
the dumped `dump1` headers (quad hulls and their domain shaders), the drawn hull not being among
them: their values are the pattern, not the drawn draw's.

### Context registers

| Register (offset) | RADV / radeonsi on GFX10 | Title D's draws | Who |
|---|---|---|---|
| VGT_SHADER_STAGES_EN (`0x2d5`) | section 2 | `0x260210d` (logged) | (a) prim state `cx[0]` |
| VGT_LS_HS_CONFIG (`0x2d6`) | NUM_PATCHES, input CP, output CP (`radv_cmd_buffer.c:4600-4621`) | `0xc355` (logged) | (a) the title's buffer (not the header's `0x1043f`) |
| VGT_TF_PARAM (`0x2db`) | section 2 | `0x40049` (logged) | (a) |
| VGT_HOS_MAX_TESS_LEVEL (`0x286`) | 64.0 in the preamble (`ac_cmdbuf.c:554`) | header 64.0 | (a) header; (b) 64.0 (`draw.c:147`) |
| VGT_HOS_MIN_TESS_LEVEL (`0x287`) | "cleared by CLEAR_STATE on gfx10" (`ac_cmdbuf.c:555`) | header 1.0 | (a) header; else (c) 0 (`clearstate_gfx10.h:658`) |
| VGT_TESS_DISTRIBUTION (`0x2d4`) | ISOLINE 12, TRI 30, QUAD 24, DONUT_SPLIT 24, TRAP_SPLIT 6 (`ac_cmdbuf.c:558-570`) | not in any header or PS5 default table | (b) `0xd8181e0c` = RADV's; CLEAR_STATE 0 (`clearstate_gfx10.h:736`); the PS5's value unknown |
| VGT_GS_ONCHIP_CNTL (`0x291`) | NGG: ES_VERTS = hw_max_esverts, GS_PRIMS = max_gsprims (`radv_shader.c:1927-1929`) | header `0x10020040` (64 / 64 / 64) | (a) header; (b) internal default 0 before it |
| VGT_GS_OUT_PRIM_TYPE (`0x29b`) | from the TES output (`radv_get_vgt_outprim_type`, `radv_cmd_buffer.c:2100-2116`) | hull's 2 (TRISTRIP) | (a) prim state `cx[1]` |
| VGT_ESGS_RING_ITEMSIZE (`0x2ab`) | 1 in the preamble (`ac_cmdbuf.c:557`) | header 4 | (a); (b) 1 before |
| GE_MAX_OUTPUT_PER_SUBGROUP (`0x1ff`), GE_NGG_SUBGRP_CNTL (`0x2d3`) | per NGG shader (`radv_cmd_buffer.c:3267-3270`) | header 64, 1 | (a) |
| SPI_VS_OUT_CONFIG (`0x1b1`), SPI_SHADER_POS_FORMAT (`0x1c3`), SPI_SHADER_IDX_FORMAT (`0x1c2`), PA_CL_VS_OUT_CNTL (`0x207`), VGT_GS_INSTANCE_CNT (`0x2e4`) | per NGG shader (`radv_cmd_buffer.c:3255-3266`) | header 2, 4, 1, 0, 0 | (a) |
| VGT_PRIMITIVEID_EN (`0x2a1`) | PRIMITIVEID_EN when the ES exports or uses the primitive ID (`radv_cmd_buffer.c:3261-3262`) | in no header | (c) 0 (`clearstate_gfx10.h:683`) unless the buffer writes it (not logged) |
| IA_MULTI_VGT_PARAM (`0x2aa`) | not written on GFX10 (`radv_cmd_buffer.c:7564-7568`: GE_CNTL instead) | | (c) `0xff`, unused |
| VGT_REUSE_OFF | written only on GFX10.3 (`radv_cmd_buffer.c:3886-3893`) | | not relevant |

### SH registers (not reset by CLEAR_STATE)

| Register (offset) | RADV / radeonsi on GFX10 | Title D's draws | Who |
|---|---|---|---|
| SPI_SHADER_PGM_LO_LS (`0x148`) | the merged LS-HS program on GFX10 (`radv_shader.c:2122-2126`) | logged | (a) |
| SPI_SHADER_PGM_HI_LS (`0x149`) | `address32_hi >> 8` in the preamble (`ac_cmdbuf.c:490-491`) | header 0 | (a); Ariel's preamble has no write (`draw.c:124-138`) |
| SPI_SHADER_PGM_LO_HS (`0x108`) | only before GFX9 (`radv_shader.c:2130`) | not written | correct for GFX10 |
| SPI_SHADER_PGM_RSRC1_HS (`0x10a`) | the shader's (`radv_cmd_buffer.c:3341`) | header `0x312c01c2`: VGPRS 2, SGPRS 7, FLOAT_MODE `0xc0`, DX10_CLAMP, MEM_ORDERED, LS_VGPR_COMP_CNT 3 | (a) |
| SPI_SHADER_PGM_RSRC2_HS (`0x10b`) | the shader's, **LDS_SIZE set at each draw** from the patch count (`radv_cmd_buffer.c:12515-12528`, `ac_shader_util.h:359-366`: 512-byte units on GFX10) | header `0x2800a4`: USER_SGPR 18, OC_LDS_EN 1, LDS_SIZE 10 (5,120 bytes, sized for the header's 63 patches); SCRATCH_EN 0, scratch 0 | (a); whether the buffer rewrites LDS_SIZE for 85 patches: not logged |
| SPI_SHADER_PGM_RSRC3_HS (`0x107`) | CU_EN `0xffff`, WAVE_LIMIT `0x3f` in the preamble (`ac_cmdbuf.c:483-485`) | not in headers or PS5 tables | **(c)**: reset value `0xffff0000` (`gc_10_1_0_default.h:2219`: CU_EN `0xffff`, WAVE_LIMIT 0) |
| SPI_SHADER_PGM_RSRC4_HS (`0x101`) | CU_EN for CUs 16-31 (`ac_cmdbuf.c:470-472`) | | (b) internal default `0xffff`, RADV's and the reset value (since 2026-12-22, not yet run on the board); no CU above 5 exists (`cu_mask 0x3f`) |
| SPI_SHADER_USER_ACCUM_LSHS_0..3 (`0x132`-`0x135`) | 0 (`ac_cmdbuf.c:486-489`) | | **(c)** reset value 0 (`gc_10_1_0_default.h:2259-2265`) |
| SPI_SHADER_USER_DATA_HS_0.. (`0x10c`..) | the merged HS's user SGPRs on GFX10 (`radv_shader_info.c:944-946`, `:970`) | the table pointer in user SGPRs 10-11 | (a) |
| SPI_SHADER_PGM_CHKSUM_HS (`0x100`; `gfx10.json` gives it no fields) | not written by RADV on GFX10 | each hull header writes `0x100` twice | (a); (b) internal default 0, Kyty's (since 2026-12-22, not yet run on the board) |
| The domain shader as NGG ES: PGM_LO/HI_ES (`0xc8`/`0xc9`), RSRC1/2_GS (`0x8a`/`0x8b`) | RSRC2_GS gets LDS_SIZE at the draw (`radv_cmd_buffer.c:3516`) | header RSRC2_GS `0x7001c`: USER_SGPR 14, ES_VGPR_COMP_CNT 3, **OC_LDS_EN 1**, LDS_SIZE 0 | (a); the drawn LDS_SIZE not logged (non-tessellated NGG draws run the same way) |
| SPI_SHADER_PGM_RSRC3_GS / RSRC4_GS (`0x87` / `0x81`) | per NGG shader (`radv_cmd_buffer.c:3311-3314`) | | RSRC3_GS (c) `0xfffe` reset value unless the title writes it; RSRC4_GS (b) 0. The same for every NGG draw, tessellated or not |

### Uconfig registers

| Register | RADV / radeonsi on GFX10 | Title D's draws | Who |
|---|---|---|---|
| VGT_TF_RING_SIZE, VGT_HS_OFFCHIP_PARAM, VGT_TF_MEMORY_BASE, `_HI` | section 3 | `0xfffe`, `0x1ff`, `0x20015bc0`, 0 | (b) at every graphics job |
| **GE_CNTL** (`0x25b`, `0x3096c`) | RADV, NGG: PRIM_GRP_SIZE = max_gsprims, VERT_GRP_SIZE = hw_max_esverts, BREAK_WAVE_AT_EOI with the primitive ID (`radv_shader.c:1924-1925`, `radv_cmd_buffer.c:3276-3299`), though RADV's own comment there says "Tessellation always sets GE_CNTL.VERT_GRP_SIZE = 0" (`:3282-3285`). **radeonsi, GFX10, NGG + tess: VERT_GRP_SIZE 0 and PRIM_GRP_SIZE = NUM_PATCHES**, "This must be a multiple of VGT_LS_HS_CONFIG.NUM_PATCHES" (`si_state_draw.cpp:143-153`, `si_state_shaders.cpp:4055-4060`, `:1300-1311`) | prim state `uc[0]` = the **domain** shader's GE_CNTL (`agc_shader.c:474`, OpenAGC and AnyPS5 alike). Every domain and VS header seen: `0x8040` (PRIM_GRP 64, VERT_GRP 64); the **hull** headers carry `0x1fe3f`: PRIM_GRP **63 = their NUM_PATCHES 63**, VERT_GRP 255. The value at the drawn draw is not logged | (a) |
| GE_USER_VGPR_EN (`0x262`) | per draw | 0 | (a) `uc[1]` = hull's 0; (b) 0 |
| VGT_PRIMITIVE_TYPE (`0x242`) | DI_PT_PATCH | 9 | (a) `uc[2]` |
| GE_PC_ALLOC (`0x260`) | OVERSUB_EN, NUM_PC_LINES per NGG shader (`radv_shader.c:1870`) | | (b) internal default 0; same for every NGG draw |
| GE_INDX_OFFSET, GE_MIN/MAX_VTX_INDX, VGT_INDEX_TYPE | per draw | | (b) preamble values, (a) the title's draw |

### Ring items, limits and what the kernel sets

| Item | Source | Title D |
|---|---|---|
| Factor ring and off-chip ring V#s for the shaders | RADV: its ring table (`radv_queue.c:306-311`) | the title's own table (notes, section 4 point 3): **contents not yet read** |
| VS_PARTIAL_FLUSH + VGT_FLUSH before the ring registers | `radv_queue.c:1047-1058` | absent (section 3) |
| HS threadgroup: at most 256 threads | `ac_shader_util.c:942` | 255 |
| HS LDS: 64 KiB per group on GFX9+, Mesa targets 32 KiB | `ac_shader_util.c:979-986` | RSRC2_HS LDS_SIZE at the draw unknown |
| Off-chip output per threadgroup fits one off-chip buffer (granularity) | `ac_shader_util.c:955-972` | 32 KiB per buffer; the hull's output size not known |
| NGG: ES verts per subgroup at least `24 - 1 + 3` on GFX10 | `ac_shader_util.c:1371-1373` | 64 |
| Golden registers, SPI / GE config | `gfx_v10_0.c:3581-3616` (Cyan Skillfish): none for tessellation | (c) |
| Reset values of context registers after CLEAR_STATE | `clearstate_gfx10.h`: VGT_TESS_DISTRIBUTION, VGT_LS_HS_CONFIG, VGT_TF_PARAM, VGT_HOS_* 0 | overwritten as above |

## 5. Where title D's setup differs from the Mesa model

1. GE_CNTL of a tessellated draw: the domain's NGG value (64 / 64) where radeonsi requires
   PRIM_GRP_SIZE a multiple of NUM_PATCHES (85) and VERT_GRP_SIZE 0, and where the title's own
   hull headers carry exactly that kind of value (PRIM_GRP = NUM_PATCHES). RADV does not apply
   the rule (it uses max_gsprims), so the two Mesa drivers disagree; RADV's comment at
   `radv_cmd_buffer.c:3282-3285` ("Tessellation always sets GE_CNTL.VERT_GRP_SIZE = 0") sides with
   radeonsi against its own `radv_shader.c:1924-1925`.
2. The tess ring registers rewritten at every graphics job without the flush RADV puts before them.
3. VGT_HS_OFFCHIP_PARAM: 512 buffers where Mesa caps GFX10 at 128 per SE (256 here) and RADV
   uses 96.
4. DISTRIBUTION_MODE DONUTS (RADV: TRAPEZOIDS) with RADV's VGT_TESS_DISTRIBUTION values, which
   Ariel chose for RADV's mode; the PS5's VGT_TESS_DISTRIBUTION is unknown.
5. NUM_PATCHES 85 (255 threads, RADV 64), TF ring 65,534 dwords (RADV 18,432): inside the limits.
6. MAX_PRIMGRP_IN_WAVE 0 (RADV 2); SPI_SHADER_PGM_RSRC3_HS and USER_ACCUM_LSHS never written
   (reset values), where RADV's preamble writes them.

## 6. Candidate causes, ranked

The hang is intermittent (about 1,190 tessellated draws fine, then one buffer of the same size
and kind stops), shows no page fault, and the CP does not reach the cut. The ranking assumes
that a wrong value that is the same for every draw (a missing register, a wrong unit) would hang
the first draw; that is an assumption, not a measured fact (a constant wrong value can also hang
only when a size or a timing makes it matter), so it favours, without excluding the rest, what
depends on the draw's size or on timing.

1. **GE_CNTL.PRIM_GRP_SIZE not a multiple of NUM_PATCHES (and VERT_GRP_SIZE not 0) on the
   tessellated draws.** For: radeonsi's GFX10 rule and the title's hull headers both say a
   tessellated draw's GE_CNTL is the hull's (PRIM_GRP = NUM_PATCHES); `sceAgcCreatePrimState`
   hands the domain's (`0x8040`), and a 64-primitive group over 85-patch threadgroups splits
   threadgroups between groups (and, with distributed tessellation, between SEs) depending on the
   draw's patch count, which fits an intermittent stop. RADV itself says "Tessellation always
   sets GE_CNTL.VERT_GRP_SIZE = 0" (`radv_cmd_buffer.c:3282-3285`, the GFX10 workaround it skips
   for a TES), while its NGG value is `VERT_GRP_SIZE(hw_max_esverts)` (`radv_shader.c:1924-1925`):
   the comment states the rule radeonsi applies, the code does not apply it. Against: RADV programs
   GE_CNTL from the NGG subgroup size with no such rule and runs tessellation on GFX10; both references fill
   `uc[0]` from the geometry shader; whether the title writes `uc[0]` at the draw or its own
   GE_CNTL is not logged.
   - Prove or refute, logging: print GE_CNTL (uconfig `0x25b` in the census) with each
     tessellated draw's line and in `print_tess`; a value with `PRIM_GRP_SIZE % NUM_PATCHES != 0`
     on every hanging draw supports it, the hull's value refutes it.
   - Experiment (with the author at the board, a deviation for diagnosis only): `uc[0]` = the hull
     shader's GE_CNTL when a hull shader is given; then a run at least three times longer than the
     longest hang-free span so far (`tess6`: about 4.5 min of tessellation) without a stop.
2. **The tess ring registers rewritten at each job while earlier tessellated work runs.** For:
   RADV never writes VGT_TF_RING_SIZE / VGT_HS_OFFCHIP_PARAM / VGT_TF_MEMORY_BASE without
   `VS_PARTIAL_FLUSH` + `VGT_FLUSH` first; Ariel does it at the start of every part of every
   graphics job (each part between waits carried on the CPU is a kernel submission of its own, so
   several times inside one title buffer), with no idle between submissions of one context; it is
   timing-dependent. Against: the values written are
   identical each time; and (corrected 2026-12-10) Ariel's graphics worker waits for each part's
   end-of-pipe fence before submitting the next part, so no earlier graphics work is in the GE
   when the rings are rewritten (section 3's correction). Kept only as RADV's order;
   `sdk/PROPOSAL-preamble-ring-flush.md` on title-f (2026-12-10) proposes it, low confidence.
   - Experiment: emit `VS_PARTIAL_FLUSH` and `VGT_FLUSH` before the ring writes in
     `emit_preamble` (RADV's order; checked against RADV on the drm-shim, rule 5), or write the
     rings only in the first job after they change. No hang over the long run above supports it.
3. **The indirect draw reads arguments that make it endless.** The tessellated draws are
   `DRAW_INDEX_INDIRECT_MULTI`: a count or vertex count read stale from memory (for example
   written by a compute queue whose write the graphics queue does not yet see) gives a draw of
   millions of patches, amplified by tessellation, without a fault. Not tessellation state, but it
   fits "no fault, the CP never reaches the cut".
   - Logging: at the stop, print the draw's indirect base (the last `SET_BASE`), its argument
     records and the count at `count_addr`, read by the CPU; absurd values support it.
4. **VGT_HS_OFFCHIP_PARAM asks for more off-chip buffers than the GE / SPI handle.** For: 512 is
   twice Mesa's GFX10 ceiling for 2 SEs (`ac_gpu_info.c:1388-1395`); an overflow would show only
   under load. Against: the PS5 runs this title with the value its SDK computes on a chip of the
   same family; Mesa's ceiling is not stated as a hardware limit for GFX10.
   - Experiment: write `0x5f` (RADV's 96 buffers, 3 MiB inside the title's 16 MiB) or `0xff`;
     fewer buffers cannot overrun the title's memory.
5. **Distributed tessellation in DONUTS mode with RADV's VGT_TESS_DISTRIBUTION.** For: RADV and
   radeonsi never run DONUTS on this family, so Ariel's ACCUM / DONUT_SPLIT values were never
   tested with it; the PS5's own VGT_TESS_DISTRIBUTION is unknown. Against: nothing points at it
   beyond the difference.
   - Experiment: VGT_TESS_DISTRIBUTION at CLEAR_STATE's 0 or other DONUT_SPLIT values; or
     DISTRIBUTION_MODE forced to NO_DIST in the walk (diagnosis only).
6. **SH registers nobody writes (RSRC3_HS WAVE_LIMIT 0, USER_ACCUM_LSHS).** Against: hull waves
   launch and finish about 1,190 times; what WAVE_LIMIT 0 means is in no source.
   - Experiment: RADV's preamble values for RSRC3_HS and USER_ACCUM_LSHS_0..3 in the system
     preamble.
7. **HS LDS_SIZE too small for 85 patches.** An LDS access beyond the allocation does not fault and
   need not hang. Logging: RSRC2_HS at the draw.

Refuted or unlikely, with the evidence:

- A wrong ring unit or alignment: section 3 (bytes to dwords, `>> 8`, HI 0, 256-byte aligned).
- A shader write past the factor ring or the off-chip buffer: no UTCL2 / GCVM fault in `tess6`
  and `tess7`.
- A stale SPI_SHADER_PGM_HI_LS: the hull header writes 0 there.
- Scratch: the hull header has scratch 0 and SCRATCH_EN 0.
- A compute-ring hang as the cause in `tess7`: that ring had no unfinished work (signaled =
  emitted).

The first board check for all of them costs no risk and one line each: the kernel already takes
the IP state ("Dumping IP State"); if the image's kernel has `CONFIG_DEV_COREDUMP`, reading
`/sys/class/drm/card0/device/devcoredump/data` after the next stop gives CP_IB1/IB2_BASE and
`_BUFSZ` (the dword the CP is in, so whether it is the tessellated draw) and GRBM_STATUS (whether
the GE, SPI or SX is busy). Whether the option is set in `arielos_defconfig` was not checked.

## 7. What could not be determined

- The drawn hull and domain shaders: not in `dump1` (the 256 cap). Their headers (GE_CNTL in the
  hull's specials, RSRC2_HS LDS_SIZE, VGT_HOS_*) are inferred from the five dumped hulls.
- The values the stopping buffer wrote for GE_CNTL, RSRC2_HS, RSRC2_GS, VGT_PRIMITIVEID_EN,
  VGT_GS_ONCHIP_CNTL: the walk logs only stages, LS_HS_CONFIG, TF_PARAM and the programs.
- Whether the GPU stopped at the tessellated draw at all: where the jump to its target sits.
- The contents of the title's ring table (the two V#s at +0x20 / +0x30 of the user SGPR 10-11
  pointer): whether the factor ring V# equals VGT_TF_MEMORY_BASE.
- The PS5's own values for VGT_TESS_DISTRIBUTION, SPI_SHADER_PGM_RSRC3_HS and USER_ACCUM_LSHS,
  and whether its driver rewrites the rings per submission; no source has them.
- Whether `sceAgcCreatePrimState` on the console takes the hull's GE_CNTL for a tessellated
  pipeline: both references take the geometry shader's; only a board run decides.
- The meaning of the hull and domain specials' dwords 4-7 (`0 0x120000 0x60882005 0`,
  `0 0xe0000 0x40681805 0`) and of SH `0x100` written twice in one header.
- Whether GE_CNTL's PRIM_GRP_SIZE rule is a hardware requirement on GFX10 or radeonsi's choice:
  RADV does not follow it in code, though its comment at `radv_cmd_buffer.c:3282-3285` says
  tessellation always sets VERT_GRP_SIZE 0 (against its own `radv_shader.c:1924-1925`); no source
  says what breaks.
- The reset values are Navi10's (GC 10.1.0); gfx1013's own are not in the kernel.
