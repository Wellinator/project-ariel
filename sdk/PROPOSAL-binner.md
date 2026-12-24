# Proposal: the PS5's binner setting in the default state, and the MAX layer (2026-11-06)

Status: **approved 2026-11-07** (a bare "prossiga": options 1A, 2A, 3A). **Implemented 2026-11-07**
(`sdk/src/draw.c` default state; `draw_ib_test` counts the register as the PS5's choice in every
comparison, with a control). Proposed 2026-11-06 and **revised the same evening**: the MAX
regression turned out to be the measurement's structure, not the draw's (item 2 below), so the
proposal is the binner change alone. **The locked run is in** (`20261106-235329-phase5-binner-1000`,
42/42, calib within 0.06 % of R): it confirms the smoke; the numbers are in the table. It changes
what the SDK's default state emits (rule 4).

## What is needed

After `sdk/PROPOSAL-prim-state.md` the full-screen MAX layer went from 214 to 237 us
(`tools/radv-compare/README/max-layer-roll.md`, "The MAX layer and the context roll"). Looking for the cause showed two
things: the MAX layer is fast when **any** context register is written between the overlapping
layers (the old draw did it by accident), and the SDK's default binner setting is RADV's, not the
PS5's; the PS5's makes the opaque layer about a fifth cheaper.

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| Per MAX layer, locked 1000 MHz, repeats a / b: none (the SDK now) 237.1 / 237.2 us; `BREAK_BATCH` between layers 237.4 / 238.0; `VGT_GS_OUT_PRIM_TYPE` again (context) **214.6 / 214.4**; `PA_SC_CLIPRECT_RULE` again (another context register) **214.2 / 214.5**; `VGT_PRIMITIVE_TYPE` again (uconfig) 237.5 / 237.7; RADV's disabled binner (0x10040123) 236.4 / 236.3. Opaque: none 84.4 / 84.5, context write 84.4 / 84.5, RADV's disabled binner **73.1 / 73.2**. Every frame judged pixel by pixel; the largest repeat spread 0.64 us; calib +0.015 .. +0.068 % of R | 1, `20261106-212719-phase5-layersep-1000` (`tests/perf/overdraw --layer-sep`) |
| So a context write between overlapping MAX layers makes each 9.6 % cheaper, whatever the register; closing the binner's batch, a uconfig write or turning the binner off do not. **Why is not established** (no source found) | 1, the same run |
| The SDK's default state writes `PA_SC_BINNER_CNTL_0` 0x19FC01B0: `BINNING_MODE` 0 (`BINNING_ALLOWED`), 256x256 bins, `FPOVS_PER_BATCH` 63, `OPTIMAL_BIN_SELECTION`, `FLUSH_ON_BINNING_TRANSITION` (RADV's `radv_emit_binning_state()` for one 32-bpp target); `PA_SC_BINNER_CNTL_1` RADV's (`MAX_ALLOC_COUNT` pc_lines / 3 - 1, `MAX_PRIM_PER_BATCH` 1023) | `sdk/src/draw.c` (`k_fixed_state`, the preamble); Mesa 26.2.6 `src/amd/vulkan/radv_cmd_buffer.c` |
| The PS5's register defaults (what `sceAgcGetRegisterDefaults2` hands the title) set `PA_SC_BINNER_CNTL_0` **0x00000002** and `PA_SC_BINNER_CNTL_1` 0x03FF0080 | 3, Kyty `4733b7e` `source/emulator/src/Graphics/Graphics.cpp` (`g_cx_reg_info1` entry 57), `LibGraphicsDriver.cpp` (`GraphicsGetRegisterDefaults2`) |
| `PA_SC_BINNER_CNTL_0` bits [1:0] `BINNING_MODE`: 0 `BINNING_ALLOWED`, 1 `FORCE_BINNING_ON`, 2 `DISABLE_BINNING_USE_NEW_SC`, 3 `DISABLE_BINNING_USE_LEGACY_SC`. So the PS5's 0x2 is the binner off with the new scan converter, every other field 0; RADV's disabled value (0x10040123) is mode 3, the legacy one | 1, Mesa `src/amd/registers/gfx10.json` (`BinningMode`), `radv_get_disabled_binning_state()` |
| **Per layer, locked 1000 MHz**, repeats a / b: opaque: the SDK 84.44 / 84.44 us, a context write between layers 84.44 / 84.43, RADV's disabled binner 73.16 / 73.15, **the PS5's 0x2 66.56 / 66.56 (-21.2 %)**, the PS5's with the context write 66.56 / 66.54. MAX: the SDK 237.66 / 237.83, context write 214.97 / 215.47, RADV's disabled 236.00 / 236.01, **the PS5's 240.60 / 240.14 (+1.1 %, beyond the tolerance of 1.4 us = 3x the larger spread)**, the PS5's with the context write 216.22 / 215.60 (+0.4 % against the context write alone, within 1.9 us). Every frame judged; calib +0.009 .. +0.059 % of R before, -0.018 .. +0.019 % after | 1, `20261106-235329-phase5-binner-1000` (the smoke `20261106-214525-phase5-binner` agreed: opaque 42.5 -> 33.5, MAX unchanged within its spread) |
| RADV keeps binning allowed on gfx1013 (its shipped default) | 1, `docs/BOARD-FACTS.md`, Mesa 26.2.6 `radv_device.c` (`device->pbb_allowed`: GFX9+ unless `RADV_DEBUG=nobinning`) |
| A PS5 title sets its context state per draw with the register-set calls (`DcbSetCxRegistersIndirect`, the state objects); the draw emits the draw alone. Nothing in the library adds a context write the title did not ask for | 3, Kyty `Graphics.cpp` (`GraphicsDcbDrawIndexAuto`, `GraphicsCreatePrimState`), `docs/PS5-ALIGNMENT.md` |
| **The roll's gain is the CP being held**: a `WAIT_REG_MEM` throttle with no context write gives the same 137-138 us per MAX layer (auto clock). The hold delays the next frame's IB start, whose GL2 invalidates (the kernel's per-job `ACQUIRE_MEM`, `gfx_v10_0_emit_mem_sync()`, and the ring's) make the following blended layers slower for the rest of the frame. With one frame in flight the old draw and the new give the same layer (160-162). The 138 state needs two overlapping frames on one target; its mechanism is not established | smokes `20261106-223959` .. `-233019` (`tools/radv-compare/README/max-layer-roll.md`, "What the context roll really does") |

## Options

### 1. The default binner setting

- **A (recommended).** The PS5's: the default state writes `PA_SC_BINNER_CNTL_0` = 0x00000002
  (`DISABLE_BINNING_USE_NEW_SC`) instead of RADV's 0x19FC01B0. Closest to the PS5 (its library's
  default) and the fastest measured for opaque (-21 %); the MAX layer pays 1.1 % in the overdraw
  structure, a cost stated, not hidden. `PA_SC_BINNER_CNTL_1` stays RADV's (with the
  binner off its effect was not measured; changing it too would be a second change in one step).
  A title that wants the binner writes the register itself (`ariel_cmd_set_context_regs()`), as on
  the PS5.
- B. RADV's disabled value (0x10040123, mode 3): RADV's own form, but -13 % instead of -21 %
  and not the PS5's.
- C. Keep RADV's `BINNING_ALLOWED` (today). The opaque layer stays ~27 % slower than it can be.

### 2. The MAX layer

- **A (recommended).** Nothing in the SDK: the regression was the measurement's. The old per-draw
  context writes held the CP, which moved the next frame's GL2 invalidates from layer 3 to the last
  seven layers; the slope then measured mostly fast layers. The draw itself costs the same either
  way (one frame in flight: 160-162 us old and new). What changes: the Phase 5 MAX rows are
  re-measured with the structure-independent metric (`tests/perf/overdraw --in-flight 1 --layer-ts`,
  the median completion interval, locked), the README says what the MAX rows compare, and the
  board facts record the GL2-invalidate effect. A hidden context write (the earlier option B) would
  have bought a benchmark artifact at ~5.9 ns per draw.

### 3. The comparison with RADV

- **A (recommended).** `draw_ib_test` records `PA_SC_BINNER_CNTL_0` as one of "the PS5's choices"
  (the existing category, as the NGG VS choices): RADV's value against ours, with the source,
  and a control that sees the old value as a difference. Every other register as today.

## Concretely (1A, 2A, 3A)

- `sdk/src/draw.c`: `k_fixed_state` `PA_SC_BINNER_CNTL_0` 0x00000002 with its source (Kyty level 3,
  `gfx10.json` for the field). `draw.h` and `sdk/README.md`: the binner line and the MAX note.
- `tests/graphics/draw_ib_test.c`: the register as a PS5 choice in every comparison; the blend-mask0
  case's expected difference adjusted (RADV's 0x19FC0240 against ours, now 0x2); the control.
- Board: `tests/plans/graphics.tests` and the Phase 4 plans gfx-ok (every image judged as today; the
  binner off must not change a pixel); then, the author, the Phase 5 comparison again
  (`tests/plans/radv-final.tests`): predicted opaque per layer 66.6 us locked (measured with the
  instrument), MAX ~240 (none), per draw unchanged within its tolerance.
- `tests/perf/overdraw --layer-sep` and the plans stay as the instrument (`nobin` / `newsc` then
  measure the old and the default, as `cubes --draw-regs both` does).
- `docs/PS5-ALIGNMENT.md`: a mapping row (the default state's binner, `sceAgcGetRegisterDefaults2`);
  `docs/DECISIONS.md`, `docs/BOARD-FACTS.md`, `tools/radv-compare/README.md`, `TODO.md`.

## To decide

1. The default binner setting: **A** (the PS5's 0x00000002), B (RADV's disabled) or C (as today)?
2. The MAX layer: **A** (nothing in the SDK; the rows re-measured with the robust metric)?
3. The comparison: **A** (a PS5 choice in `draw_ib_test`, with a control)?
