# Proposal: the vertex shader on the NGG path (after Phase 3, first work after the tag) (2026-11-05)

Status: **decided 2026-11-05 by delegation: the author asked for the open decisions to be taken with the
PS5's behaviour and the project's final goal as the criterion (`docs/DECISIONS.md`).** Options 1A, 2A and 3A as
recommended. Item 4 is **not** the recommended one: the subgroup size is the PS5's 64. Item 7: CU
mode (`sdk/PROPOSAL-wgp-mode.md`, option A). The text below is the proposal as written; where it
says "recommended" for item 4 or for `WGP_MODE`, the section "Decision" at the end replaces it.

**Board condition met (2026-11-05, run `20261105-163749-phase3`, 137/137):** a 192-triangle mesh
that crosses the subgroup boundaries draws the same image (color and depth CRCs) with 64 per
subgroup in CU mode and with 128 in WGP mode, right in every judged pixel. 64 / CU stays the
default. On screen too: `cube_kms` with the NGG blob, run `20261105-185358-phase3-kms` (4/4). **Done**; open:
timing in Phase 4.

Done for this proposal: RADV references of the triangle and the cube on RADV's default vertex
path (`make -C tools/radv_draw_ref ngg`: `tests/graphics/radv_ref/ngg_*`, reproducible, 23 files equal
on a second run), each compared with its legacy reference and the culling one with the
passthrough one (`reg_diff.py`); ACO's code for the NGG vertex shader (`ngg_*_vs_aco.txt`); the
sources below; a third reading of Kyty for what a PS5 vertex shader looks like on this path.

Direction already decided (2026-11-05, `docs/DECISIONS.md`, `docs/PS5-ALIGNMENT.md`): PS5 geometry
runs on the NGG path, the legacy VS is a bring-up path, NGG is required for Part III, and no step 5
call may depend on legacy VS registers. This proposal defines how the VS becomes NGG.

## What is needed

Every draw the SDK makes today (the triangle of steps 1 to 4, the cube of step 5) drawn with the
vertex shader on the NGG primitive-shader path, with the same image bit for bit, the state equal
to RADV's for the same draw register by register, and the shader code equal to ACO's for RADV's NGG
vertex shader. The API calls of steps 1 to 5 stay as they are.

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

### When RADV uses NGG, and NGG culling

| Fact | Source |
|---|---|
| `use_ngg` = GFX10 or later except NAVI14, unless `RADV_DEBUG=nongg`: gfx1013 draws with NGG by default | `radv_physical_device.c:2721` |
| `use_ngg_culling` = `use_ngg` and more than one render backend and (GFX10 or GFX10_3), unless `RADV_DEBUG=nonggc`: on by default on gfx1013: the drm-shim entry is the board's own device info, `num_rb_pipes` 16 (`docker/mesa/gfx1013_device.inc`, from the board's `amdgpu_dump_states`), so RADV culls in the shader on the board too | `radv_physical_device.c:2726`; `radv_instance.c` (`nonggc`, `nggc`) |
| Per shader, culling is used only if the key allows it, the PS reads at most `nggc_max_ps_params` inputs, the primitive is a triangle, the shader writes no memory and reads no subgroup invocation id (`radv_consider_culling()`): the triangle and the cube both get it | `radv_shader.c:906`; `radv_shader_info.c` `radv_lower_ngg()` |
| Without culling (and no primitive id export) the NGG VS is a **passthrough** shader with **early primitive export** | `radv_shader_info.c` `radv_lower_ngg()`: `is_ngg_passthrough`, `has_ngg_early_prim_export` |

### The state: legacy VS -> NGG passthrough (`ngg_tri_nonggc_vs_tri.txt`, `ngg_cube_nonggc_vs_cube.txt`)

| Fact | Source |
|---|---|
| The triangle: 33 registers differ, the cube 25; **no packet changes** (the same 11 / 13 packets in the same order: `DRAW_INDEX_AUTO` / `DRAW_INDEX_2`, `VGT_INDEX_TYPE`, `PA_SU_SC_MODE_CNTL`, the PS and the depth state are untouched) | `tests/graphics/radv_ref/ngg_*_vs_*.txt` |
| Every legacy VS register goes away (`SPI_SHADER_PGM_*_VS`, `SPI_SHADER_LATE_ALLOC_VS`, `SPI_SHADER_USER_DATA_VS_*`, `VGT_GS_MODE`); the program address goes into the **ES** slot (`SPI_SHADER_PGM_LO_ES` / `HI_ES`) and `RSRC1` / `RSRC2` / `RSRC3` / `RSRC4` and the user data into the **GS** registers | same; `radv_shader.c` `radv_precompute_registers_hw_ngg()` |
| `VGT_SHADER_STAGES_EN` 0x00010000 -> **0x02012010**: `ES_EN` REAL, `PRIMGEN_EN` 1, `PRIMGEN_PASSTHRU_EN` 1 (`VS_EN` REAL and `MAX_PRIMGRP_IN_WAVE` 2 as before) | `ngg_tri_nonggc_ibs.txt`; `radv_cmd_buffer.c:3961` |
| `GE_CNTL` 0x00020080 -> **0x0000F680**: `PRIM_GRP_SIZE` 128, `VERT_GRP_SIZE` 123 = `ES_VERTS_PER_SUBGRP` - 5, a GFX10 workaround for "a possible hang with non-tessellation cases" | `radv_cmd_buffer.c:3283-3291`; `radv_shader.c` (`ge_cntl`) |
| `VGT_GS_ONCHIP_CNTL` **0x20040080** (`ES_VERTS_PER_SUBGRP` 128, `GS_PRIMS_PER_SUBGRP` 128, `GS_INST_PRIMS_IN_SUBGRP` 128), `GE_MAX_OUTPUT_PER_SUBGROUP` **0x80**, `GE_NGG_SUBGRP_CNTL` **1** (`PRIM_AMP_FACTOR` 1), `VGT_GS_INSTANCE_CNT` **4** (`CNT` 1, `ENABLE` 0), `SPI_SHADER_IDX_FORMAT` **1** (`IDX0` 1COMP) | `radv_shader.c:1880-1930`; `radv_shader_info.c` `gfx10_get_ngg_info()` -> `ac_ngg_compute_subgroup_info()` (128 vertices / 256 lanes limits) |
| `SPI_SHADER_PGM_RSRC4_GS` 0x0018FFFF (`CU_EN` 0xFFFF, `LATE_ALLOC_GS` 24 from `ac_compute_late_alloc()`), `RSRC3_GS` 0x003FFFF3 (the same value as `RSRC3_VS` today); `GE_PC_ALLOC` 0x1FF unchanged | `radv_shader.c:1838-1858` |
| `RSRC1_GS` = 0x0A2C0002 for both draws: the legacy fields plus **`WGP_MODE` 1** (no LDS) and `GS_VGPR_COMP_CNT` 0. `RSRC2_GS.USER_SGPR` counts the user SGPRs **after** the 8 system SGPRs (the cube: 4); `ES_VGPR_COMP_CNT` 0; **`LDS_SIZE` 0** | `ngg_cube_nonggc_ibs.txt`; `ngg_cube_nonggc_vs_cube.txt` |
| Unchanged and already written by the SDK: `SPI_SHADER_POS_FORMAT`, `SPI_VS_OUT_CONFIG`, `PA_CL_VS_OUT_CNTL`, `VGT_PRIMITIVEID_EN`, `VGT_GS_OUT_PRIM_TYPE` (TRISTRIP), `VGT_ESGS_RING_ITEMSIZE` 1, `GE_USER_VGPR_EN` 0, `PA_SC_NGG_MODE_CNTL` 0x200, `VGT_VERTEX_REUSE_BLOCK_CNTL` 14 | the same `*_ibs.txt` (equal in the legacy and NGG dumps) |

### The NGG vertex shader (`ngg_cube_nonggc_vs_aco.txt`, `ngg_tri_nonggc_vs_aco.txt`)

| Fact | Source |
|---|---|
| Hardware stage `NEXT_GEN_GEOMETRY_SHADER`; the stage is handled as a merged GS: **8 system SGPRs first**: `s[0:1]` ring offsets, `s2` `gs_tg_info`, `s3` `merged_wave_info`, `s4` offchip offset, `s5` scratch offset, `s6`/`s7` unused; **user SGPRs start at s8** (`SPI_SHADER_USER_DATA_GS_0` = s8) | `radv_shader_args.c:574-577, 600-612, 785-800` ("for merged shaders the user SGPRs start at 8") |
| The cube's user SGPRs: `s8` vertex buffer table, `s9` base vertex, `s10` set 0, `s11` `ngg_lds_layout` (`AC_UD_NGG_LDS_LAYOUT`, written 0: no LDS). The order of step 5 is kept; one SGPR is added at the end | ACO listing; `radv_shader_args.c` `declare_ngg_sgprs()` |
| VGPRs: `v0` = the packed vertex indices of the input primitive (what passthrough exports), `v5` = VertexID | ACO listing; `ac_nir_lower_ngg.c` `ngg_nogs_init_vertex_indices_vars()` (passthrough: 9-bit fields at 10 * v) |
| The code around the vertex shader: `s_barrier` (Navi1x workaround so that all NGG waves launch before the next message), wave 0 sends `s_sendmsg gs_alloc_req` with the vertex and primitive counts from `gs_tg_info` (`s_bfe_u32 s2, 0x90016` / `0x9000c`), the threads that have a primitive export it with **`exp prim`** (`v0`, `en:r`, done), then the vertex part: the step 5 fetch and `exp pos0` / `exp param0` unchanged | `aco_select_nir.cpp:1506-1509`; `ac_nir_lower_ngg.c:1595-1612` (`ac_nir_ngg_alloc_vertices_and_primitives`, `emit_ngg_nogs_prim_export`) |
| With culling the shader is 5x longer (`ngg_cube_vs_aco.txt`, 338 lines against 64): positions and culling in LDS (`LDS_SIZE` 8), five more user SGPRs (`nggc_settings`, the viewport scale and translate: values of the draw's viewport and cull mode), `GS_VGPR_COMP_CNT` 1, `WGP_MODE` 0, `PRIMGEN_PASSTHRU_EN` 0, `LATE_ALLOC_GS` 60, `GE_PC_ALLOC` 0x3FF | `ngg_cube_vs_nonggc.txt`; `radv_shader_args.c:367-372` |

### PS5 side (levels 2 and 3; never a source for values)

Kyty `4733b7e` (`Shader.cpp` `vs_check()`, `Shader.cpp:1655-1685`, `ShaderSpirv.cpp:7310-7330`,
`Graphics.cpp` `GraphicsCreatePrimState()`), read 2026-11-05:

| Fact (level 3) | Against RADV's NGG passthrough |
|---|---|
| A PS5 vertex shader runs as the merged stage: the program address from the ES registers, `RSRC1` / `RSRC2` / user data from the GS registers (already recorded) | **the same** |
| Its user SGPRs are shifted by 8 (`shift_regs = 8` when `gs_prolog`), it reads `s3` as `[7:0]` vertices / `[15:8]` primitives (`merged_wave_info`), VertexID in `v5`, InstanceID in `v8` | **the same** system SGPR layout and VertexID register |
| It exports its primitive itself: `exp prim` with `en` 0x1 and done (Kyty parses it and drops it); it uses `s_sendmsg` (skipped) | **the same** instructions as RADV's passthrough code |
| `RSRC2_GS.LDS_SIZE` must be 0, `SCRATCH_EN` 0; `FLOAT_MODE` 192, `DX10_CLAMP` 1 | `LDS_SIZE` 0 only **without culling**; `FLOAT_MODE` / `DX10_CLAMP` the same |
| `GS_VGPR_COMP_CNT` 3, `ES_VGPR_COMP_CNT` 3 | RADV loads fewer VGPRs (0 / 0): what the code reads |
| `RSRC1_GS` bit 27 (`WGP_MODE`, Kyty's `lds_configuration`) must be 0: the vertex shaders ran in CU mode (`Shader.cpp:720`) | RADV's passthrough VS is WGP mode (`WGP_MODE` 1, no LDS): `sdk/PROPOSAL-wgp-mode.md` |
| `VGT_GS_ONCHIP_CNTL` subgroup sizes 0 or 0x40, `GE_MAX_OUTPUT_PER_SUBGROUP` 0 or 0x40, `VGT_GS_INSTANCE_CNT` 0, `GE_NGG_SUBGRP_CNTL` 0 or 1, `SPI_SHADER_IDX_FORMAT` 0 or 1, `VGT_ESGS_RING_ITEMSIZE` 0 or 4 | RADV: 128 / 128 / 4 (`CNT` 1 with `ENABLE` 0) / 1 / 1 / 1. These are values Kyty accepts, not values to copy |
| The shader binary carries "special" registers: `GE_CNTL`, `VGT_SHADER_STAGES_EN`, `VGT_GS_OUT_PRIM_TYPE`, `GE_USER_VGPR_EN`, which the primitive state copies | RADV also computes them per shader (`radv_precompute_registers_hw_ngg()`, `ge_cntl` in `shader->regs`) |
| Kyty's PS5 path passes the vertex shader as one shader object of type 2 (`gs`) to `GraphicsCreatePrimState(cx_regs, uc_regs, hs, gs, prim_type)`, which copies its special registers; there is no separate primitive-shader object (the PS4 call name is `setVsShader`, level 2) | one object, one call: the shape of `ariel_cmd_set_vs()` |

Reading: the PS5 VS looks like RADV's NGG VS without culling: the same ABI, the same primitive
export, no LDS. Kyty's `LDS_SIZE` 0 rule says the titles it ran did not cull in the shader; that is
level 3 and about those titles only.

### The step 5 calls under NGG (checklist item 5, `docs/PS5-ALIGNMENT.md`)

| Call | Under NGG | Source |
|---|---|---|
| `ariel_cmd_set_index_size()`, `ariel_cmd_draw_index()`, `ariel_cmd_draw_auto()` | unchanged: the same `VGT_INDEX_TYPE` write and the same packets | `ngg_cube_nonggc_vs_cube.txt` (no packet changes) |
| `ariel_primitive_setup` + `ariel_cmd_set_primitive_setup()` | unchanged: `PA_SU_SC_MODE_CNTL` is the same (passthrough does no culling in the shader; the rasterizer culls) | same |
| `ariel_desc_vertex_buffer()`, `ariel_vertex_table_put()`, `VB_TABLE32` | unchanged: the same V# and table; the table pointer is a user SGPR (s8 instead of s2) | ACO listing |
| `ariel_cmd_set_vs_args()`, `ariel_cmd_set_vertex_offset()` | API unchanged; the registers move from `SPI_SHADER_USER_DATA_VS_n` to `SPI_SHADER_USER_DATA_GS_n`, chosen from the blob's stage (the blob already carries the SGPR positions) | `ngg_cube_nonggc_vs_cube.txt` (`GS_0..3` = the old `VS_2..4` values) |
| `ariel_cmd_set_ps_inputs()`, `ariel_ps_inputs_init()` | unchanged: `SPI_VS_OUT_CONFIG` and the PS input table are the same | same |
| `ariel_cmd_gfx_default_state()` | keeps legacy values of `VGT_SHADER_STAGES_EN` and `GE_CNTL`; an NGG `set_vs` writes both, as RADV writes them per shader. Nothing else in it changes | `tests/graphics/README/steps-1-3.md` step 1 (the default state); the diffs above |

With culling, `ariel_cmd_set_viewport()` and `ariel_cmd_set_primitive_setup()` would also have to
write the VS's user SGPRs (the viewport and the cull settings live in the shader's arguments):
hidden coupling between state objects, against checklist item 4.

## Options

### 1. How an NGG vertex shader is represented

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The same VS stage (`ariel_vs`, `ariel_cmd_set_vs()`); the `.asb` VS blob says which hardware stage its code is for (legacy VS or NGG) and, for NGG, carries the NGG registers its code needs (section below). shaderc compiles NGG by default; legacy stays selectable | The PS5 shape: one vertex shader object, set by one call, whose binary carries its own stage registers ("specials", level 3). No API change for steps 1-5. The legacy path stays for the A/B measurement the roadmap asks for | `.asb` v6; the loader and `set_vs` gain an NGG branch |
| B | A new stage and call (`ariel_ngg_vs`, `ariel_cmd_set_ngg_vs()`) | Separate code paths | A second vertex-shader API that the PS5 does not have; every caller changes |
| C | NGG only, the legacy VS removed | Less code | Loses the baseline the roadmap measures NGG against, and the step 1-5 bring-up path |

### 2. Culling in the shader

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | Passthrough, no shader culling (RADV with `nonggc`): `PRIMGEN_PASSTHRU_EN` 1, no LDS | Closest to what Kyty shows of PS5 vertex shaders (`LDS_SIZE` 0, the same primitive export); 64-line shader, 25 registers against the legacy cube; no shader argument depends on the viewport or the cull mode | Not RADV's default on gfx1013: the reference uses `RADV_DEBUG=nonggc` |
| B | RADV's default (culling) | RADV's default state | The viewport and cull mode in the VS's user SGPRs (coupling between state objects), LDS, 5x the code; Kyty's `LDS_SIZE` 0 rule says PS5 titles do not do this |
| C | A first, B later as an option | | B's cost later; decide when a workload asks for it (Phase 4) |

### 3. Where the NGG registers come from

(Amended 2026-12-12 by `sdk/PROPOSAL-ngg-late-alloc.md`: `GE_PC_ALLOC` and `SPI_SHADER_PGM_RSRC4_GS`
are no longer the blob's; the loader fills them from the device, the blob's words are 0.)

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | shaderc computes them as RADV does (`ac_ngg_compute_subgroup_info()`, `radv_precompute_registers_hw_ngg()`) and writes the register values into the blob; the loader checks each against its field rules and the device | The PS5 shape (the binary carries its stage registers); RADV's values; nothing computed at draw time | More bytes in the blob; the loader checks more fields |
| B | The blob carries the inputs (vertices / primitives per subgroup, late alloc); the SDK computes the registers | Smaller blob | The SDK grows a copy of RADV's rules; what the hardware sees is not in the blob |

### 4. Subgroup sizes

RADV's (128 vertices, 128 primitives, `VERT_GRP_SIZE` 123) **(recommended)**, the only level 1
values. Kyty's 0x40 is what its titles carried, not a source for a value; it is recorded as an
observation. A title converted later brings its own values in its binary.

## What A + A + A + 4 mean concretely

- **`.asb` v6** (VS only; compute and PS blobs stay v4 / v5): one stage word, the hardware stage
  (0 = legacy VS, 1 = NGG passthrough), and for NGG an NGG section with the register values:
  `VGT_SHADER_STAGES_EN`, `GE_CNTL`, `VGT_GS_ONCHIP_CNTL`, `GE_MAX_OUTPUT_PER_SUBGROUP`,
  `GE_NGG_SUBGRP_CNTL`, `VGT_GS_INSTANCE_CNT`, `SPI_SHADER_IDX_FORMAT`, `GE_PC_ALLOC`,
  `SPI_SHADER_PGM_RSRC4_GS` (late alloc), and the user-data shift (8). `rsrc1` / `rsrc2` become the
  GS words. One new user-entry kind, `NGG_LDS_LAYOUT` (1 SGPR, written 0 by `set_vs`, as RADV). The
  loader refuses: `LDS_SIZE` != 0, `PRIMGEN_PASSTHRU_EN` 0, subgroup sizes above RADV's limits or
  inconsistent (`VERT_GRP_SIZE` != `ES_VERTS_PER_SUBGRP` - 5 on GFX10), `GS_INSTANCE_CNT.ENABLE`
  1, a reserved field set. Exact byte layout: in the implementation, as v5 was.
- **`ariel_cmd_set_vs()`**, NGG blob: `SPI_SHADER_PGM_LO_ES` / `HI_ES`, `RSRC1..4_GS`, the
  context and uconfig registers above, `SPI_SHADER_POS_FORMAT`, `SPI_VS_OUT_CONFIG`,
  `PA_CL_VS_OUT_CNTL` (as today), `SPI_SHADER_USER_DATA_GS_n` for `NGG_LDS_LAYOUT`. Legacy blob: as
  today. `set_vs_args` / `set_vertex_offset` pick `USER_DATA_GS_0` or `USER_DATA_VS_0` from the blob.
- **No new call**, no changed signature. The structs `ariel_vs` / `ariel_cs_abi` gain the NGG
  words (internal fields, listed in the implementation's proposal note as in step 5).

## shaderc

- Port of RADV's NGG lowering for a VS without culling: `ac_nir_lower_ngg_nogs()` with RADV's
  options (`passthrough` true, `early_prim_export` true, `can_cull` false), the NGG argument
  layout (8 system SGPRs, then the step 5 user SGPRs, then `ngg_lds_layout`), ACO with the NGG
  hardware stage; the registers from `ac_ngg_compute_subgroup_info()` as RADV's
  `gfx10_get_ngg_info()` calls it.
- To confirm while porting (not needed by the step 5 shaders): which register feeds `s[0:1]` (the
  ring offsets; our shaders use no scratch, today's ABI has no ring offsets), and whether the
  user-data shift is hardware behaviour or only RADV's convention (`radv_shader_args.c` says the
  former; the board run below shows it).
- `radv_cmp.py`: the NGG VS of `tri`, `tri_uv`, `tri_tex`, `cube` against RADV with
  `RADV_DEBUG=nonggc`, in order with RADV's argument layout and as a multiset as shipped (step 5's
  rule). Controls: the culling variant (the code differs), a legacy blob passed as NGG (refused).

## CPU tests (before the board)

`draw_ib_test`: every step 1-5 draw recorded with the NGG blobs and replayed against the
`ngg_*_nonggc` references (the triangle and the cube now; `tri_uv`, `tri_tex`, `tri_depth`
references added the same way): **0 unexpected differences**, the expected ones the documented ABI
differences (ring offsets) and user data by meaning. Controls, each must be seen: `PRIMGEN_PASSTHRU_EN`
cleared, `VERT_GRP_SIZE` 128 (the workaround dropped), `ES_VERTS_PER_SUBGRP` 64 (Kyty's value: a
state difference against RADV), the program address in the VS slot, user data written to `VS_n`
instead of `GS_n`, `NGG_LDS_LAYOUT` not written. `gfx_blob_test`: the v6 refusals above, and every
single-bit flip of the NGG section refused.

## Board tests (`tests/plans/graphics.tests` with the NGG blobs; gfx-ok, no screen)

New graphics state on this board: **the first run happens with the author near the board** (the
remote rule: a hang needs someone to reset it). The plan, once:

- the whole step 1-5 plan (74 cases today) with every VS blob compiled NGG: each case's checks
  unchanged (the image per pixel, depth, guards, controls), so NGG must give **the same image bit
  for bit** as the legacy VS in every case;
- one A/B case per draw: the legacy blob and the NGG blob in the same run, the two images compared
  per pixel (0 differences), with a control (the NGG blob with the cube's index control: seen);
- recorded: any kernel message during the run.

Controls that would leave the GE waiting (no `gs_alloc_req`, no primitive export) are not run on
the board: a hang proves nothing the CPU comparison does not, and costs a reset. The CPU controls
above see those defects in the state.

Order: shaderc + `radv_cmp`, commit; `.asb` v6 + loader + `set_vs` + `draw_ib_test`, commit; board
with the author near, commit. Then `cube_kms` with NGG blobs on screen (the author).

## To decide

1. Representation: **A** (the same VS stage and call; the blob names its hardware stage; NGG by
   default, legacy kept for measurement)?
2. Culling: **A** (passthrough, no shader culling; RADV's `nonggc` state as the reference)?
3. NGG registers: **A** (computed by shaderc as RADV does, carried in the blob, checked by the
   loader)?
4. Subgroup sizes: RADV's values (Kyty's 0x40 recorded as an observation only)?
5. Scope: the step 1-5 draws (triangle lists, one instance, no streamout, no primitive id, no
   geometry or tessellation stage); `.asb` v6 for VS blobs only?
6. Board check as written, the first run with the author near the board?
7. `WGP_MODE` of the NGG VS: decided in `sdk/PROPOSAL-wgp-mode.md` (recommended: RADV's rule, WGP
   mode without LDS)?

## Decision (2026-11-05)

Taken with `CLAUDE.md` rule 3 as the criterion (closest to the PS5; the goal is converted PS5
titles), after reading the two points below in Mesa 26.2.6.

| Item | Decision |
|---|---|
| 1 | **A**: the same VS stage and call; the blob names its hardware stage; NGG by default, legacy kept for the A/B measurement |
| 2 | **A**: passthrough, no shader culling |
| 3 | **A**: the NGG registers are computed by shaderc with Mesa's functions and carried in the blob |
| 4 | **The PS5's subgroup size, 64** (one wave64 per subgroup), computed by Mesa's own function. RADV's 128 stays selectable and is the configuration compared with the RADV reference with 0 differences |
| 5 | Scope as written (the step 1-5 draws; `.asb` v6 for VS blobs only) |
| 6 | Board check as written; the author said the board is available (2026-11-05) |
| 7 | **CU mode** (`WGP_MODE` 0), the PS5's: `sdk/PROPOSAL-wgp-mode.md` option A |

Why item 4 can be the PS5's value without breaking rule 2 (level 3 is never a source for a value):

- The subgroup size is a **parameter** of Mesa's computation, not a value Mesa derives:
  `ac_ngg_compute_subgroup_info(..., target_workgroup_size, max_workgroup_size, wave_size, ...)`
  starts from `max_gsprims_base = max_esverts_base = target_workgroup_size`
  (`ac_shader_util.c:1350`), and RADV passes the literals `128, 256` (`radv_shader_info.c:1291`,
  `gfx10_get_ngg_info()`). With 64 the same function gives 64 vertices and 64 primitives: above
  the hardware minimum it enforces (`min_esverts` = 24 - 1 + 3 = 26 on GFX10) and a whole wave
  (`align(max_esverts, wave_size)`).
- Every register field is then derived by RADV's formulas (`radv_precompute_registers_hw_ngg()`,
  the `GE_CNTL` workaround in `radv_cmd_buffer.c:3283`): `VGT_GS_ONCHIP_CNTL` 64 / 64 / 64,
  `GE_MAX_OUTPUT_PER_SUBGROUP` 64, `GE_CNTL` `PRIM_GRP_SIZE` 64 and `VERT_GRP_SIZE` 64 - 5 = 59.
  Level 3 only says which legal input the PS5's binaries use.
- **Condition:** the board shows the same image bit for bit with 64 and with 128. If 64 fails on
  the board, 128 becomes the default and the finding goes to `docs/BOARD-FACTS.md`.
  Note from the review of 2026-11-05: the step 1-5 draws do not test this. The largest is the
  cube, 12 triangles, below both sizes, so the two configurations never form a second subgroup.
  The condition needs a test draw of more than 128 primitives (`TODO/part1-phases-0-5.md`, NGG step 3).

What stays RADV's, with the PS5's value accepted by the loader and checked on the board as a blob
variant (not behaviour: a shader that loads more inputs than it reads, a disabled counter):
`GS_VGPR_COMP_CNT` / `ES_VGPR_COMP_CNT` = what the code reads (0 / 0; the PS5's binaries carry
3 / 3), `VGT_GS_INSTANCE_CNT` = 4 (`CNT` 1, `ENABLE` 0; the PS5's 0). The loader takes any
consistent value: a converted title brings its own in its binary.

Checks that follow from the decision:

- `radv_cmp` and `draw_ib_test` compare the **RADV configuration** (subgroup 128, WGP mode) with
  the references with 0 unexpected differences, and the default (64, CU mode) against the same
  references with exactly the differences the two inputs explain, each listed.
- The board plan runs both configurations and the blob variant with the PS5's other values.
