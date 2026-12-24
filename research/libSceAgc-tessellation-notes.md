# libSceAgc: a hull shader in `sceAgcCreatePrimState` (study, 2026-11-22)

Status: Option A and A2 implemented 2026-11-22 under the author's standing go-ahead for title D.
Since 2026-12-11 (Amendment A2-1, at the end) a tessellated draw reaches the GPU in every run: the
stop without `ariel-run --allow-tess` is removed and the option does nothing. (A:
`system/libs/agc_shader.c` `sceAgcCreatePrimState`; A2: `system/libs/agc_submit.c` `tess_draw`. Options B to D and points 3 and 4 of "To
decide" are as written. The text below is the study as it was made, before the implementation.)

Title D is the first title to hand a hull shader to
`sceAgcCreatePrimState`, where Ariel stopped by name (`system/libs/agc_shader.c:275` then). This note
holds the facts for the decision, the options and what is still to decide. Nothing here was
checked on the board: it was switched off during the study, so every statement about what the
title passes at run time is marked "not checked on the board", and the run that settles it is
in "The diagnostic run".

Sources read: title D's executable (static, `private/`, conclusions only), the log of run
`fdatasync` of 2026-11-22 (local), AnyPS5 `6c1efc7` and `5e58891` (GPL-2.0, read only), Kyty
`4733b7e`, OpenAGC `3c7e807` `src/game_compat.c` (Apache-2.0; not kept in `private/references/`,
read from the public repository at that commit), Mesa 26.2.6 (`/opt/src/mesa-26.2.6` in
`ariel-mesa`), `gfx10.json`.

## 1. Who calls

- The trap's "called from 0x... (outside the title)" is not a caller inside Ariel:
  `ariel_stop` prints its own return address (`system/loader/trap.c:329`), which lies in
  `sceAgcCreatePrimState` itself. `sceAgcLinkShaders` is not involved: it passes a null hull
  shader (`agc_shader.c:706`) and title D does not import it.
- The title imports `sceAgcCreatePrimState` (stub `eboot.bin+0x7e69650`). The only reference to
  the stub is an inline SDK wrapper at `eboot.bin+0x4ec0`: a hull shader whose type (header
  `0x5a`) is not 3 answers `0x8a6c0008`; no geometry shader answers `0x8a6c000a`; a geometry
  shader whose type is not 2 answers `0x8a6c0008`; otherwise it jumps to the import. So the
  import only ever sees a null hull shader or one of type 3, and a geometry shader of type 2.
- The wrapper's only caller is a link helper of the title's at `eboot.bin+0x2031a0`
  `(state, uc[3], hs, gs, ps, primType)`: the same type checks, then the wrapper of
  `sceAgcCreateInterpolantMapping_10000(state, gs, ps)` (`+0x4e30`) and a tail jump to the
  wrapper above with `(state + 0x100, uc, hs, gs, primType)`: 32 interpolant pairs, then the two
  context pairs.
- The helper has 13 call sites. Six pass a null hull shader (`+0x1e5025`, `+0x1e894f`,
  `+0x1f8e87`, `+0x1f90a4`, `+0x1f9cd7`, `+0x1f9ef4`); at `+0x73f42ac` the hull argument was
  not followed. Six pass one: `+0x1f80b8` and `+0x1f87a8` (no fusion in the function),
  `+0x1f92c7`, `+0x1f958a`, `+0x1fa117`, `+0x1fa3da` (each after a call to the wrapper of
  `sceAgcFuseShaderHalves_0200`, `+0x4dd0`, which has 8 call sites). The pipeline objects
  therefore come in the forms: whole geometry shader, fused geometry halves, whole hull shader,
  fused hull halves.

## 2. What the references do

### `sceAgcCreatePrimState` with a hull shader

Both read the hull shader's specials block with the geometry shader's layout (`0x00` GE_CNTL,
`0x08` VGT_SHADER_STAGES_EN, `0x20` VGT_GS_OUT_PRIM_TYPE, `0x28` GE_USER_VGPR_EN).

| Step | OpenAGC `3c7e807` `game_compat.c:1188-1251` ("FW 5.50 @ 0xe2d0", reconstructed from the SPRX) | AnyPS5 `5e58891` `Shader/src/PrimState.cpp:29-67` (the same lines in `6c1efc7`; no stated source) |
|---|---|---|
| Refused | no geometry shader or specials, a hull shader without specials: an error code of its own (`:1198-1201`) | no geometry shader, a geometry shader not type 2, a hull shader not type 3, either without specials, a primType outside its table, a specials pair at another offset: throws (`:33-43`, `:49`, `:51`) |
| `cx[0]` | the geometry shader's stages pair, then `value |= hull stages` (`:1210-1211`, `:1228-1229`) | the same (`:44-47`) |
| `cx[1]` | chosen **before** the OR, from the geometry shader's own stages: GS_EN (bit 5) set -> the geometry shader's pair, else `{0x29b, table[primType]}` (`:1213-1225`); then, **after** the OR, when the OR-ed stages have no GS_EN -> the hull shader's pair (`:1230-1235`) | chosen **after** the OR: GS_EN set -> the geometry shader's pair, else the hull shader's pair; the table only with no hull shader (`:48-55`) |
| `uc[0]` | the geometry shader's GE_CNTL (`:1240-1241`) | the same (`:56`) |
| `uc[1]` | the hull shader's GE_USER_VGPR_EN (`:1242-1246`) | the same (`:56`) |
| `uc[2]` | `{0x242, primType}` (`:1247-1248`) | the same (`:56`) |
| Extra | none | `AgcDriverResolveGraphicsStagesAbi` when "primType is 9 (patch)" equals "HS_EN is set in the OR-ed stages" (`:57-63`): its own shader registry prepares the stages for recompilation (`libSceAgcDriver/Execution/src/Driver/Shaders/ShaderRegistry.cpp:2083`). It writes nothing into the two arrays (they are passed as const spans) |

- **The only difference in the values**: a geometry shader whose own stages have no GS_EN with a
  hull shader whose stages have GS_EN. OpenAGC: `cx[1]` = the table's value for primType.
  AnyPS5: the geometry shader's VGT_GS_OUT_PRIM_TYPE pair. In every other combination the five
  pairs are equal. Whether a real hull shader's specials ever carry GS_EN is not known (not
  checked on the board).
- The "ABI step" the comment in `agc_shader.c` mentions is an emulator's step (it recompiles the
  programs); Ariel runs the title's GFX10 code as it is, so it has no counterpart.
- Kyty `4733b7e` `Graphics.cpp:1606-1637`: a hull shader is not implemented
  (`EXIT_NOT_IMPLEMENTED(hs != nullptr)`, `:1616`). prosper's oracle files have no row for it.
- `sceAgcLinkShaders` (AnyPS5 `Shader/src/LinkShaders.cpp:12-41`, the same in both commits): no
  hull shader in its signature; it does not apply here.
- Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): OpenAGC's function says it was
  reconstructed from the firmware module (rank 4); AnyPS5's states no source (rank 6). OpenAGC's
  reading decides; `sceAgcUpdatePrimState` already tests GS_EN | HS_EN the same way in both.

### Downstream in the references (an emulator's view, level 3, not a source for values)

- Which program register a hull stage uses, AnyPS5 `Execution/src/Driver/Draw/DrawDecode.cpp:151-163`:
  a whole hull shader (type 3) at SPI_SHADER_PGM_LO_LS (SH `0x148`) is both the local and the hull
  stage; with halves, the front (type 5) at `0x148` and the back (type 7) at SPI_SHADER_PGM_LO_HS
  (`0x108`); resources at SH `0x10b` (SPI_SHADER_PGM_RSRC2_HS). The same registers Ariel's
  `sceAgcCreateShader` and fusion already use (`agc_shader.c:96-108`, `:845`).
- The state a tessellated draw carries, AnyPS5 `Graphics/src/State.cpp:1307-1320`: stages with
  LS_EN = 1 and ES_EN = 1 (bits 0-1 and 3-4), HS_EN; context `0x2d6` VGT_LS_HS_CONFIG
  (NUM_PATCHES 0-7, HS_NUM_INPUT_CP 8-13, HS_NUM_OUTPUT_CP 14-19) and `0x2db` VGT_TF_PARAM
  (TYPE 0-1, PARTITIONING 2-4, TOPOLOGY 5-7, DISTRIBUTION_MODE 17-18), `0x286` / `0x287`
  VGT_HOS_MAX / MIN_TESS_LEVEL, uconfig `0x25b` GE_CNTL. Field positions: Mesa `gfx10.json`
  (0x28b58, 0x28b6c, 0x28a18, 0x28a1c). All of them are registers the title writes in its own
  command buffers; none comes from `sceAgcCreatePrimState`.
- `sceAgcDriverSetHsOffchipParam`: AnyPS5 `5e58891` `State/src/Configuration.cpp:33` now names
  the arguments `(granularity, buffering)`; it takes granularities 0 to 3, and bufferings 0 to 511
  and 1023. This agrees with what Ariel inferred from title A's wrapper
  (`research/libSceAgcDriver-spec/events-and-rings.md`, "sceAgcDriverSetHsOffchipParam").

## 3. What the title passes

Known without the board:

- The stopping call is the fifth `sceAgcCreatePrimState` of the run; the four before it had a
  null hull shader and primType 4 (log, `[call]` lines).
- At the stop the hull shader is of type 3 and the geometry shader of type 2 (the wrapper's
  checks, section 1). The interpolant mapping made just before it by the same helper had 2 pixel
  inputs and 2 producer outputs (log: "interpolant mapping 7").
- No `sceAgcFuseShaderHalves_0200` or `sceAgcGetFusedShaderSize_0080` call is in the log, so
  this hull shader is a whole one (type 3 in its file), which leaves the call sites `+0x1f80b8`
  and `+0x1f87a8` (inferred, not seen: the trap does not print the title's return address).
- The tessellation rings the title set earlier in the run: `sceAgcDriverSetTFRing(0x20015bc000,
  0x3fff8)` and `sceAgcDriverSetHsOffchipParam(0, 0x1ff)`, the same values as title A's; Ariel's
  preamble carries them ("TF ring 0x20015bc000 0x3fff8 bytes, VGT_HS_OFFCHIP_PARAM 0x1ff").
- The executable holds no hull shader: 996 shader headers ('1234', version 0x18), 980 compute,
  15 pixel, 1 geometry. The hull and domain shaders come from the title's packages, which are
  only on the drive. The other four titles' executables kept locally hold none either.

Not checked on the board (the diagnostic run below):

- The hull shader's header: its SH and CX registers (which of VGT_LS_HS_CONFIG, VGT_TF_PARAM,
  VGT_HOS_MAX / MIN_TESS_LEVEL it carries), its specials (the four pairs' offsets and values,
  whether its stages carry GS_EN, what its VGT_GS_OUT_PRIM_TYPE and GE_USER_VGPR_EN are).
- The geometry (domain) shader's specials at that call, and primType (9, a patch list, is
  expected: Mesa `sid.h` `V_008958_DI_PT_PATCH`; not seen).
- How many distinct hull shaders the title links, and whether the fused-halves form occurs.
- Whether OpenAGC's and AnyPS5's `cx[1]` differ for any of them.

## 4. What Ariel already has, and what tessellation would need

Already there:

- `sceAgcCreateShader` accepts types 3, 5 and 7 and writes the code address to
  SPI_SHADER_PGM_LO_LS (type 3) or `_HS` (type 7) (`agc_shader.c:96-108`), the registers RADV
  uses for the merged hull stage on GFX10 (`radv_shader.c:2122-2140`: `PGM_LO_LS`, `RSRC1/2_HS`).
- `sceAgcFuseShaderHalves_0200` / `sceAgcGetFusedShaderSize_0080` for hull halves
  (`agc_shader.c:817`, tested in `test_agc_shader`; the jump through s[6:7] is still an open
  board test in `TODO/part3-queue-history-optional.md`).
- `sceAgcUpdatePrimState` tests GS_EN | HS_EN (`agc_shader.c:314`).
- The rings: `sceAgcDriverSetTFRing` and `sceAgcDriverSetHsOffchipParam` are recorded
  (`agc_driver.c:142`, `:234`) and written in the system's preamble before every title buffer:
  VGT_TF_RING_SIZE, VGT_HS_OFFCHIP_PARAM, VGT_TF_MEMORY_BASE and `_HI`
  (`agc_submit_gpu.c:165-204`, `sdk/src/draw.c:297-313`), the registers and order of Mesa's
  `ac_emit_cp_tess_rings` (`src/amd/common/ac_cmdbuf_cp.c:343-367`, called from
  `radv_queue.c:385-398`).
- The command-buffer walk knows both hull program registers (`agc_submit.c:209`: SH `0x108`,
  `0x148`) and checks that the code of every program a draw runs is GPU-visible
  (`agc_submit.c:655-673`). It has no rule about VGT_SHADER_STAGES_EN, VGT_LS_HS_CONFIG or
  VGT_TF_PARAM: the title's register writes pass as they are.
- Nothing is translated: the title's hull and domain code is GFX10 machine code the board runs
  as it lies (the model of every other stage).

What is missing or uncertain:

1. **The hull branch of `sceAgcCreatePrimState`** (certain: about 15 lines, section 5).
2. **No tessellated draw has ever run on the board in this project** (`docs/BOARD-FACTS.md` has
   no such entry; the SDK has no hull or domain stage; `tools/shaderc` compiles none). That the
   BC-250's GFX10 runs a merged LS / HS wave from `PGM_LO_LS` with the fixed-function tessellator
   reading the factor ring is what RADV does on GFX10 (`radv_cmd_buffer.c:3937-3945`: LS_EN on,
   HS_EN, DYNAMIC_HS, ES_EN = DS with NGG; `radv_emit_ls_hs_config` `:4600-4621`;
   `radv_emit_tess_factor_ring`), so it is expected, not measured on gfx1013.
3. **How the title's hull and domain code finds the factor ring and the off-chip buffers** is
   not known. RADV hands its shaders both addresses through a descriptor table
   (`radv_queue.c:306-310` fills the two ring descriptors, `nir/radv_nir_lower_abi.c:29-37`,
   `:72-77` loads them) and puts the off-chip ring before the factor ring in one buffer
   (`ac_cmdbuf_cp.c:346`: the factor ring's address is the buffer's plus
   `tess_offchip_ring_size`). The PS5's ABI for this is in no reference. The title passes a
   factor ring of 0x3fff8 bytes and only a count for the off-chip buffers (0x200 buffers of
   32 KiB by `VGT_HS_OFFCHIP_PARAM`, 16 MiB); where those 16 MiB live is not known. If the
   title's code takes the addresses from its own user data, Ariel has nothing to add; if the
   console's system supplies them (a system-owned ring at the address AnyPS5's note gives as the
   default, `0xff0000000`), Ariel must map memory there. To be read from a hull shader's code
   once one is dumped (the diagnostic run).
   **Answered 2026-12-07 (run `dump1`, `ariel-run --dump-shaders`, title D headless, 240 s;
   disassembled with LLVM `llvm-mc -mcpu=gfx1013`; the code stays in `private/`): the title
   supplies both.** Title D created 5 hull shaders (type 3; 4 with identical code up to
   `s_endpgm`, their trailers differing, one with other table offsets; 5 is also the count of
   `sceAgcCreatePrimState` calls with a hull shader, a cross-check since the dump reached its cap
   of 256 shaders and later ones were not written). Each loads the factor ring's V# and the off-chip buffer's V# with `s_load_dwordx4`
   from one pointer in user SGPRs 10-11 (s[18:19], user SGPRs starting at s8 for merged stages,
   `radv_shader_args.c:607`), at +0x20 and +0x30. It then stores the tess factors with soffset s4
   (tcs_factor_offset) and the off-chip data with soffset s2 (tess_offchip_offset), the hardware
   SGPRs of `radv_shader_args.c:704-712`. No V# is a literal or PC-relative, and s[0:1] (RADV's
   ring table) is never read as input. The domain shaders (type 2, ES_EN = DS, NGG; for merged
   NGG stages s2 is gs_tg_info, s3 merged_wave_info, s4 tess_offchip_offset,
   `radv_shader_args.c` near line 786) are the 5 type-2 shaders that read with soffset s4; all 5
   load the off-chip V# the same way (+0x30 from user SGPRs 10-11), 2 of them read in full. Every header checked
   gives direct resource kind 4 at user SGPR 10 (`direct_resource_offset[4] = 0xa`). The title
   writes the user SGPRs itself (SET_SH_REG), and the off-chip base (0x2042000000) reaches no
   system call (from the CPU-side reading of run `hull`, 2026-11-23, not from `dump1`'s log) (SetHsOffchipParam takes a count only; gfx10 has no off-chip base register), so
   only the title can fill that table. **Ariel has nothing to add for the shaders**; the
   fixed-function tessellator's VGT_TF_MEMORY_BASE is already written by the preamble from
   SetTFRing. Hull wave setup read from the headers: RSRC2_HS USER_SGPR 18, OC_LDS_EN 1;
   VGT_SHADER_STAGES_EN 0x200105 (LS_EN, HS_EN, DYNAMIC_HS, HS_W32_EN). Not proven: the table's
   contents (expected V# bases 0x20015bc000 and 0x2042000000), seen only by reading the 0x40
   bytes at that pointer at the first tessellated draw; the meaning of direct resource kind 4
   (no permitted source); shaders created after the dump's cap of 256.
4. **The hull wave's start state** on gfx1013 for native PS5 code (which SGPRs hold the off-chip
   offset, the wave info and the factor offset: RADV's own order is `radv_shader_args.c:704-712`)
   is the hardware's and so the same for RADV's and the title's code; not measured.
5. **Risk on the board**: a hull or domain wave that never finishes can hang the GPU, as the
   pixel shader that ended a wave without an export did, 3 times of 3 (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`). The first submission that enables
   HS_EN must be made with the author at the board.

## 5. Options

- **A. The hull branch as OpenAGC reconstructed it (recommended; closest to the PS5: its
  firmware module's steps, rank 4).** In `sceAgcCreatePrimState`: `cx[0]` = the geometry
  shader's stages with the hull shader's OR-ed in; `cx[1]` = the geometry shader's pair when its
  own stages have GS_EN, else the table's value, then the hull shader's pair when the OR-ed
  stages have no GS_EN; `uc[1]` = the hull shader's GE_USER_VGPR_EN; `uc[0]`, `uc[2]` unchanged.
  A hull shader without specials stays a named stop (OpenAGC's code is its own, AnyPS5 throws).
  The calls where AnyPS5's order would give another `cx[1]` are counted and printed, as
  `sceAgcGetGsOversubscription` does for its open point. No ABI step. Size: one function (about
  15 lines), `system/test_agc_shader.c`, the spec's section, `docs/PS5-ALIGNMENT.md` if a
  deviation appears. No SDK API change.
  - Test without the title: specials written in the test for a hull and a geometry shader:
    OR-ed stages; the hull's output pair with no GS_EN anywhere; the geometry shader's pair with
    its own GS_EN; the table's value when only the hull's stages carry GS_EN (the case the
    references differ on, with the counter at 1); the hull's GE_USER_VGPR_EN; the stop for a
    hull shader without specials. AnyPS5's own vectors (`libSceAgc/tests/ShaderHelpers.cpp:134-150`)
    as a second set where both agree. Control: AnyPS5's order in the expected values gives
    exactly one mismatch.
  - On the board: the diagnostic run below first, then the title's run to its next stop.
- **A2 (with A, its own step). The walk names a tessellated draw.** In `agc_submit.c`: a draw
  whose VGT_SHADER_STAGES_EN has HS_EN is counted and logged with the hull program's address and
  the VGT_LS_HS_CONFIG / VGT_TF_PARAM the buffer wrote, and stops by name when the title set no
  factor ring (the console's default ring is not mapped in Ariel). About 30 lines and a case in
  the submission test with its control (the same buffer without HS_EN is not counted).
- **B. Prove tessellation on gfx1013 with Ariel's own shaders before the title's.** A hull and a
  domain stage in the SDK and `tools/shaderc`, compared with RADV on the drm-shim register by
  register (rule 5), then on the board. It gives level 1 evidence for points 2 to 4 of section 4
  and a control. It needs an SDK API proposal (rule 4) and several sessions, and it does not
  answer point 3 for the PS5's ABI, and the title's own code waits meanwhile.
- **C. AnyPS5's order for `cx[1]`.** One source with no stated origin against a firmware
  reconstruction: not recommended; A counts the cases instead.
- **D. Answer an error for a hull shader.** No source gives one, and the title's wrapper already
  filters the types: not an option (it would be a stub to get past the stop).

Recommendation: A now (CPU), then the diagnostic run, then A2 before the first tessellated
submission, which is made with the author at the board. B only if that submission fails in a
way the title's own buffers do not explain.

## The diagnostic run (when the board is back; headless, no screen, no sudo, one run)

Update 2026-12-02: the code dump is now a committed option, `ariel-run --dump-shaders DIR`
(`system/libs/agc_shader.c`, types 2-7: header as passed, code, decoded fields). The run is
headless without `--allow-tess`; the walker's stop (option A2) keeps the first tessellated draw
off the GPU, so the submit stop below is no longer needed. The plan as first written follows.

Temporary logging, never committed, in `sceAgcCreatePrimState` when the hull shader is not null
(with option A's values returned so the title goes on):

- per distinct hull shader (by header address, a table of 256): type, code address and size,
  target, the SH and CX register pairs, the specials block as dwords, the input and output
  semantics, the user-data counts, the first 8 and last 6 code dwords;
- the same for each distinct geometry shader linked with a hull shader;
- per call: primType, the OR-ed stages, `cx[1]` by OpenAGC's and by AnyPS5's order and whether
  they differ, the running count of distinct hull shaders;
- the code of the first hull shader and of its geometry shader written to a file in the
  board's `/tmp`, fetched into `private/` and removed (for the disassembly that answers point 3
  of section 4);
- **no graphics buffer reaches the GPU after the first hull shader**: `submit()` in
  `agc_submit.c` stops the run by name for queue 0 once the flag is set (compute queues go on),
  so the run cannot hang the board unattended.

Command: the session's headless script with a tag such as `tessdiag` and 120 s. Expected: the
`[diag-tess]` lines, then the stop at the first graphics submission (or the run's time limit).
A failure: no `[diag-tess]` line (the title took another path), a fault while reading a header
(the layout differs for a hull shader), or any kernel message. Afterwards: `/tmp` on the board
empty, the two source files restored (`git status` clean).

## To decide

1. Option A for the hull branch (OpenAGC's order, AnyPS5's counted)?
2. A2 before the first tessellated submission, and that submission only with the author at the
   board?
3. Is B wanted at all before the title's own tessellated draw has been tried?
4. Point 3 of section 4 (who supplies the ring addresses to the shaders): answered 2026-12-07,
   the title (section 4, point 3); no proposal needed for it.

## Amendment A2-1 (2026-12-11): tessellation by default

Approved by the author ("Aprovado tesselação por padrão", 2026-12-11), title F track. The stop
without `--allow-tess` had two reasons: no tessellated draw had run on gfx1013, and a frozen board
needed the author present. Neither holds now: title D ran thousands of tessellated draws with `--allow-tess`
(its own hang is a compute dispatch before them; the title D track's message to this track,
2026-12-11, recorded in `TODO/part3-title-f.md`), title F's first ones ran on 2026-12-11 (the author's screen run to the first
cutscene), and the board's power is switched remotely (`docs/DECISIONS.md`, 2026-12-11). So the
console's behaviour is restored: the draw reaches the GPU. What stays: a title that set no factor
ring stops by name (the console's default ring is not mapped), and the first tessellated draw's
registers are still logged. `ariel-run --allow-tess` is accepted and does nothing, so the commands
and plans that give it still run. `test_agc_submit` "tess:" checks (a ring and no option: counted;
no ring: a named stop that names no option).
