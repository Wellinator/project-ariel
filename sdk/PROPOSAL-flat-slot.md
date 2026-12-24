# Proposal: a title's `v_interp_mov_f32` on the P10 / P20 slot of a flat input (2026-11-15)

Status: **approved 2026-11-15, the recommended options 1A 2A 3A 4A** (the author's bare "continue
with the hand-off" after the proposal, read as "prossiga"). **Amended** 2026-12-09 by
`sdk/PROPOSAL-flat-slot-amendment1.md` (approved 5A 6A 7A): only a true-flat input (`bits & 0x420`
== 0x400) counts as flat; a passthrough input is not; and a default input at a rewritten read
continues where the channel's constant is 0. **Implemented** in
`system/libs/agc_flat_slot.c`, called by the submission walk at each draw (`agc_submit.c`
`flat_slot()`); the spec is `research/libSceAgcDriver-spec/registry-and-flat-slot.md` ("The flat slot"), not
libSceAgc's, because the walk is the driver's. Checked offline: `test_agc_submit` and the
instruction lengths against llvm-mc on 31 dumped pixel shaders. **Seen on the board**
(`20261115-174425-system`, `run-h-scene-dry`): the 22 reads rewritten, H's glyphs and top bar in
its frames; the control `run-h-flat-off-dry` gives the 0-pixel interface (`docs/BOARD-FACTS.md`). Title H's missing interface
(`TODO/now.md` "Now"; `docs/BOARD-FACTS/community-and-milestones.md`, H's row, and `docs/BOARD-FACTS/hardware-memory-raster.md`, the `FLAT_SHADE` fact under "Rasterizer").

## Why

Title H draws its whole interface (panels, icons, cards, glyphs) with one pixel shader whose
every flat input, the instance colours and the alpha its kill tests among them, is read with
`v_interp_mov_f32 ..., p10, attrN.c` (22 reads of attributes 2 to 7). On this board a `FLAT_SHADE`
input holds the provoking vertex's value in P0 and zero in P10 and P20, so the shader gets alpha
0 everywhere, `v_cmpx_nge_f32 0, alpha` kills every lane and the wave exports null: nothing is
drawn, nothing hangs, the background (a shader with no interpolants) is untouched. The console
runs the same binary and draws the interface, so there P10 holds the value. Ariel cannot make
the SPI of this chip do that from user space (facts 7 and 8), so the title's code has to change
or the interface stays missing. Changing what a title submits is a deviation (rule 3, rule 4):
proposed first.

## Facts

| Fact | Level, source |
|---|---|
| H's interface pixel shader (2432 bytes, dumped whole): 7 `v_interp_p1/p2` on attributes 0-1, 22 `v_interp_mov_f32 p10` on attributes 2-7 (`attr2.w`, `attr3.w` = the two alphas it lerps and kills on), no `p0`, no `p20`. At its 14 draws: `SPI_PS_INPUT_CNTL_2..7` `FLAT_SHADE` 1, `_0..1` 0, `SPI_INTERP_CONTROL_0` 0x86b (`FLAT_SHADE_ENA` 1, RADV's word), `PA_SU_SC_MODE_CNTL.PROVOKING_VTX_LAST` 1, `SPI_PS_IN_CONTROL` `NUM_INTERP` 8 | 1, `20261115-163639-system` `run-h-scene-dry`, `private/work/h-text/dis.sh` and `dcb_read.py` |
| On gfx1013 a `FLAT_SHADE` input holds the provoking vertex's value in P0 and **zero in P10 and P20**, with the first and with the last vertex provoking (`(P10.x, P0.x, P20.y, P20.x)` = (128, 191, 128, 128) with v0, (128, 128, 128, 128) with v2, each channel 0.5 + 0.25 x slot, every inside pixel); the flat pair read through `p10` is (0, 0) in 345,560 of 345,560 pixels, through `p0` exact | 1, `20261115-164137-phase3` `uv-p10-first/-last`, `20261115-164455-phase3` `uv-slots-first/-last`, `tests/graphics/kill/tri_uv_p10_fs.s`, `tri_uv_slots_fs.s` |
| `v_interp_mov_f32` VSRC: 0 = P10, 1 = P20, 2 = P0; on gfx10 the slot is the low byte of the 32-bit VINTRP word (`0xc8` high byte, op 2 = mov in bits [17:16]): `v8, p10, attr3.w` = `00 0f 22 c8`, `p20` = `01 0f 22 c8`, `p0` = `02 0f 22 c8` | 1, LLVM `SIInstrInfo.td` (`InterpSlot`), `llvm-mc -mcpu=gfx1013 -show-encoding` |
| Mesa reads a flat input with P0: ACO `v_interp_mov_f32 ..., p0` (the `tri_uv_fs` blob), `ac_llvm_build.c` `ac_build_fs_interp_mov` ("2 = P0"); LLVM's `SILateBranchLowering` and ACO never read P10 / P20 of a flat input | 1, `tests/graphics/aco/tri_uv_fs.bin`, Mesa 26.2.6 |
| The 32 pixel shaders of title B's scene use `v_interp_p1/p2` only (no `v_interp_mov`): no second title case on this board; A and C have no submission dump | 1, `private/frames/20261110-203857-system-kms/run-b-scene` |
| AnyPS5 compiles `v_interp_mov` P0, P10 or P20 of a `FLAT_SHADE` input to one flat SPIR-V input (the provoking vertex's value under the pipeline's provoking-vertex mode) and records which slot was read; it accepts **P10 only with the last vertex provoking and P20 only with the first** ("not measured" otherwise); a P10 / P20 read of a smooth input is a per-vertex read ("vertexOrder") | 3, AnyPS5 `5e58891` `core/shader/recompiler/SpirvBackend/src/SpirvMemory/SpirvInputOutput.cpp:48-77`, `core/libs/prx/libSceAgcDriver/Graphics/src/Pipeline.cpp:161-174`, `tests/Graphics.cpp:11029-11060`; `docs/dev/debt/libSceAgcDriver.md:283` (`PROVOKING_VTX_LAST` itself not measured on a console) |
| shadPS4 (PS4 titles, the same compiler lineage): `V_INTERP_MOV_F32` of a flat input gives the flat value whatever the selector; of a smooth input, vertex `(sel + 1) % 3` minus P0 (a per-vertex read) | 3, shadPS4 `811bfcd` `src/shader_recompiler/frontend/translate/vector_interpolation.cpp:98-121` (GPL: read, not copied) |
| No context, SH or uconfig register of gfx10 names a parameter slot: `SPI_PS_INPUT_CNTL_n` (`OFFSET`, `DEFAULT_VAL`, `FLAT_SHADE`, `CYL_WRAP`, `PT_SPRITE_TEX`, `DUP`, `FP16_INTERP_MODE`, `USE_DEFAULT_ATTR1`, `DEFAULT_VAL_ATTR1`, `PT_SPRITE_TEX_ATTR1`, `ATTR0_VALID`, `ATTR1_VALID`), `SPI_INTERP_CONTROL_0` (`FLAT_SHADE_ENA`, the point-sprite fields), `SPI_PS_IN_CONTROL` (`NUM_INTERP`, `PARAM_GEN`, `OFFCHIP_PARAM_EN`, `LATE_PC_DEALLOC`, `BC_OPTIMIZE_DISABLE`, `PS_W32_EN`) | 1, Mesa `src/amd/registers/gfx10.json` |
| The SPI's privileged configuration is the kernel's: amdgpu writes `SPI_CONFIG_CNTL_1` 0x00070104 among the gfx10 golden settings; the Cyan Skillfish list adds no SPI register. A userspace process cannot write them | 1, Linux v6.12 `drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c:487`, `:3552-3600` |
| Ariel's submission walk already reads every program a draw points at (`code()`: PGM_LO / PGM_HI, 256 GPU-visible bytes) and every `LOAD_CONTEXT_REG_INDEX` pair the title loads (`wrote()`), and the dumper finds a program's end (the first `s_endpgm` no forward branch jumps past) | 1, `system/libs/agc_submit.c:308-327`, `:296-302`, `system/libs/agc_dump.c` |

## Question 1: what Ariel does with `v_interp_mov p10` / `p20` on a `FLAT_SHADE` input

- **1A. Rewrite the slot to P0 in the program the title points at, for the attributes whose
  `SPI_PS_INPUT_CNTL` at that draw has `FLAT_SHADE`.** The pixel then gets what the console gives
  it, the provoking vertex's value (facts 2, 6). The code the GPU runs differs from the title's
  by one byte per read; the change is counted and named in the log. A P10 / P20 read of a
  smooth input is left alone: there the slot holds the barycentric delta on both chips (fact 7
  of shadPS4's model, the ISA's P10 = P1 - P0), and AnyPS5 treats it as a per-vertex read.
- 1B. Rewrite every `v_interp_mov p10` / `p20` to `p0`, whatever the input table says. No
  context tracking; wrong for a per-vertex read of a smooth input (not seen in any title here).
- 1C. Leave the code alone and look for a hardware setting. None exists in the registers a
  process can write (fact 8); the privileged SPI configuration is the kernel's (fact 9) and no
  source says which bit, if any, changes the slots. H keeps no interface.

Recommended: **1A**.

## Question 2: where and when

- **2A. At the submission walk, the first time a draw's pixel program is seen at a GPU address**
  (a small table of addresses with the program's first dwords): scan it to its end as the
  dumper does, rewrite in place in the title's memory (CPU-visible, as the dump reads it),
  before the buffer is sent. The GPU has not executed those words yet (the first submission that
  points at them is the one being walked), so no instruction cache holds the old ones. If the
  first dwords at a known address change (the title uploaded other code there), the program is
  scanned again, as the title's own cache invalidation already covers that upload on the
  console. One log line per program: `[agc] flat slot: program 0x... N v_interp_mov p10/p20 ->
  p0 (attributes ...)`.
- 2B. Rescan at every draw. The same result at a cost per draw (H: 15 draws x 2.4 KiB per
  frame); nothing gained.

Recommended: **2A**.

## Question 3: a rewritten program drawn later with a table where that attribute is not flat

- **3A. Stop with a name** (`[agc] flat slot: program 0x... attribute N read P10 as flat at
  draw X, now smooth`): the rewritten word would then be a wrong per-vertex read, and no title
  here does it.
- 3B. Ignore. Silent wrong output.

Recommended: **3A**.

## Question 4: the record

- **4A. A row in `docs/PS5-ALIGNMENT.md` "Known deviations" (the console's SPI gives P10 the
  flat value; this chip's gives zero; Ariel rewrites the read), the fact in `docs/BOARD-FACTS.md`
  (already there), the entry in `docs/DECISIONS.md` "Accepted deviations", `research/libSceAgc-spec.md`.**
- 4B. Only the code comment.

Recommended: **4A**.

## Check and control

`run-h-scene-dry` (gfx-ok): H's 14 instanced draws must leave pixels (the glyph rectangles
with the glyph colour, the top bar's rectangle its own colour: the counts `frame_ctl.py` /
`glyph_px.py` already make), the log one `flat slot` line for the 2432-byte program with 22
rewrites. Control: the same run with the rewrite off (`ARIEL_FLAT_SLOT=0`, test only) must show
the 0-pixel frame of `20261115-111658-system`. `test_agc_submit`: a program with `p10` reads
on flat and on smooth attributes, the flat ones rewritten and counted, the smooth one untouched;
a second table making the attribute smooth stops with the name (3A). `uv-p10-*` stay as the
chip's record (exit 3 expected). The SDK's own shaders (ACO, P0) are not touched: `draw_ib_test`
and the RADV comparisons unchanged (checklist 3).

## To decide

1. 1A (rewrite the flat reads to P0, per the draw's input table) or 1B / 1C.
2. 2A (at the walk, once per program address) or 2B.
3. 3A (stop when a rewritten attribute turns smooth) or 3B.
4. 4A (deviation row, DECISIONS, spec) or 4B.
