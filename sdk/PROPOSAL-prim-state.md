# Proposal: a primitive-state object, and draws that emit the draw alone (2026-11-06)

Status: **approved 2026-11-06** (a bare "prossiga": the recommended options 1A, 2A, 3A, 4A, 5A). **Implemented 2026-11-06**
(`sdk/src/draw.c`; 13 programs and the launcher's `shell/launcher/ui_gpu.h` moved; `draw_ib_test`: every RADV
comparison as before, the primitive state's rules and the draw alone checked with controls). It changes the SDK's draw calls (rule 4).

## What is needed

Phase 5 measured Ariel's draw at 43.3-44.0 ns against RADV's 27-28 ns
(`20261106-144312-phase5-final`). The locked follow-up (`20261106-161649-phase5-drawregs-1000`,
`tools/radv-compare/README/draw-cost.md`, "Where the draw cost goes") showed where the time goes:
`ariel_cmd_draw_index()` rewrites two registers before every draw with unchanged values, and
without them Ariel's draw is **21.7-22.3 ns, faster than RADV's**. The PS5 keeps both registers in
a state object built once; its draw call emits the draw alone. The SDK should do the same.

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| Per draw, locked 1000 MHz, draws 2..N writing: both registers (the SDK) 43.3 / 44.0 ns (N = 4096 / 16,384); only `VGT_PRIMITIVE_TYPE` 37.4 / 38.1; only `VGT_GS_OUT_PRIM_TYPE` 27.6 / 28.2; none 21.7 / 22.3. The control (the SDK's bytes rewritten by the instrument) equal to the default within 0.01 ns (tolerance 3x the repeat spread, 0.06 / 0.04 ns); the two costs add up (15.7 + 5.9 = 21.6 ns) | 1, `20261106-161649-phase5-drawregs-1000` (`tests/perf/cubes --draw-regs`), calib -0.067 .. +0.037 % of R |
| **The larger cost is `VGT_PRIMITIVE_TYPE`** (uconfig, `SET_UCONFIG_REG_INDEX` index 1), about 15.7 ns per write; `VGT_GS_OUT_PRIM_TYPE` (a context register) about 5.9 ns. Why the uconfig write costs this much is **not established** (no source says) | 1, the same run |
| The PS5's AGC builds a primitive state from the VS (the "GS" stage of the NGG path) and the primitive type: context registers `VGT_SHADER_STAGES_EN`, `VGT_GS_OUT_PRIM_TYPE`; uconfig registers `GE_CNTL`, `GE_USER_VGPR_EN`, `VGT_PRIMITIVE_TYPE` (the type passed in). The title sets them with the register-set calls (`DcbSetCxRegistersIndirect`, `DcbSetUcRegistersIndirect`); the draw call (`DcbDrawIndexAuto`) emits only the draw | 3, Kyty `Graphics.cpp` `GraphicsCreatePrimState`, `GraphicsDcbDrawIndexAuto`; `LibGraphicsDriver.cpp` (the exported names) |
| RADV writes a tracked context register only when its value changes and marks the write as a context roll (`ac_cmdbuf_opt_set_ctx_reg()`); `VGT_PRIMITIVE_TYPE` only when the topology is dirty (`RADV_CMD_DIRTY_VGT_PRIM_STATE`); on GFX10 through `SET_UCONFIG_REG_INDEX` index 1, Ariel's encoding | 1, Mesa 26.2.6 `src/amd/common/ac_cmdbuf.h`, `src/amd/vulkan/radv_cmd_buffer.c` (`radv_emit_vgt_gs_out()`, the `VGT_PRIMITIVE_TYPE` write, `RADV_DYNAMIC_PRIMITIVE_TOPOLOGY`), `ac_cmdbuf_set_ucfg_reg_idx()` |
| radeonsi writes `VGT_PRIMITIVE_TYPE` only when the primitive changes (`prim != sctx->last_prim`), on GFX10+ with plain `SET_UCONFIG_REG` | 1, `src/gallium/drivers/radeonsi/si_state_draw.cpp` |
| Today the SDK splits that state three ways: `ariel_cmd_set_vs()` writes `VGT_SHADER_STAGES_EN` and `GE_CNTL` (NGG), the default state `GE_USER_VGPR_EN` 0 and the legacy `VGT_SHADER_STAGES_EN`, and every draw `VGT_PRIMITIVE_TYPE` + `VGT_GS_OUT_PRIM_TYPE`. `ARIEL_PRIM_TRILIST` is the only primitive type accepted | `sdk/src/draw.c`, `sdk/include/ariel/draw.h` |
| 13 programs call `ariel_cmd_draw_index()` / `ariel_cmd_draw_auto()` (tests/graphics: 10, tests/perf: 3) | the tree |

## Ariel to the PS5 counterpart

| Ariel (proposed) | PS5 (AGC, level 3 names from Kyty) |
|---|---|
| `struct ariel_prim_state` + `ariel_prim_state_init(&p, &vs, ARIEL_PRIM_TRILIST)` | `sceAgcCreatePrimState(cx_regs, uc_regs, hs, gs, prim_type)` |
| `ariel_cmd_set_prim_state(cb, &p)` | `DcbSetCxRegistersIndirect` + `DcbSetUcRegistersIndirect` with the object's registers |
| `ariel_cmd_draw_index(cb, count, va)`, `ariel_cmd_draw_auto(cb, count)`: the draw alone | `DcbDrawIndex*` / `DcbDrawIndexAuto` |

## Options

### 1. Where the primitive registers live

- **A (recommended).** A primitive-state object, AGC's: `ariel_prim_state_init()` fills it from the
  VS and the type with the five registers of `sceAgcCreatePrimState` (the NGG VS's
  `VGT_SHADER_STAGES_EN` and `GE_CNTL`, `GE_USER_VGPR_EN` 0, `VGT_GS_OUT_PRIM_TYPE`, and
  `VGT_PRIMITIVE_TYPE`; a legacy VS gets the legacy values the default state has today).
  `ariel_cmd_set_prim_state()` writes them; the draws no longer take a primitive type and emit
  only `NUM_INSTANCES` (when needed) and the draw packet. `ariel_cmd_set_vs()` stops writing
  `VGT_SHADER_STAGES_EN` / `GE_CNTL` (they move into the object, as on the PS5). The title says when
  the state changes; nothing is tracked behind it.
- B. Keep the signatures and track the last values in the recorder (RADV's way): a draw writes
  the registers only when they differ. The same packets for the cubes, no API change, but it is a
  driver's state tracker under a console API: the SDK would decide what to emit, not the title.
- C. A and B together. Two mechanisms for one thing.

### 2. How the object is set

- **A (recommended).** One call, `ariel_cmd_set_prim_state(cb, &p)`, emitting the two register
  sets (one `SET_CONTEXT_REG` run, the uconfig writes) exactly as the object holds them. The
  recorder can then check a draw against it (item 4).
- B. No call: the title passes the object's arrays to `ariel_cmd_set_context_regs()` /
  `ariel_cmd_set_uconfig_regs()`, AGC's literal form. The recorder cannot tell that a draw has
  its primitive state.

### 3. `VGT_PRIMITIVE_TYPE`'s encoding

- **A (recommended).** Keep `SET_UCONFIG_REG_INDEX` index 1, RADV's on GFX10 (what `draw_ib_test`
  compares against today). It is written once per state now, so its cost no longer matters per draw.
- B. Plain `SET_UCONFIG_REG`, radeonsi's on GFX10+. Not needed for the gain; a later board test
  could say whether the two forms cost the same.

### 4. What the recorder refuses

- **A (recommended).** A draw with no primitive state set in the command buffer; a primitive state
  built for a VS of the other hardware stage (NGG / legacy) than the last `ariel_cmd_set_vs()`
  (today's draw would hang or draw garbage, silently). Both return false and record nothing.
- B. Nothing: the PS5's library checks nothing either (level 3: Kyty's `CreatePrimState` only
  asserts its own inputs).

### 5. The callers

- **A (recommended).** All 13 programs move to the new calls in the same step (one `set_prim_state`
  after `set_vs`); no compatibility wrapper for the old signatures. `tests/perf/cubes --draw-regs` stays
  as the instrument: `both` then measures the old cost on purpose.

## Concretely (1A, 2A, 3A, 4A, 5A)

- `draw.h` / `draw.c`: `struct ariel_prim_state { uint32_t cx[2], uc[3]; bool ngg; }` (the register
  values; addresses fixed), `ariel_prim_state_init()`, `ariel_cmd_set_prim_state()`, the two draw
  signatures; `ariel_cmd_set_vs()` without the two registers; the recorder's `prim_state_set` and
  stage checks.
- Checked against RADV with the existing references (`draw_ib_test`, rule 5): every reference's
  state register by register as today (the registers now come from `set_prim_state`, written once
  where RADV writes them once); the draw packets of the cubes' references (`tests/perf/radv_ref/inst_*`,
  `tools/radv-compare/radv_ref/cu_*`) compared draw by draw: Ariel's draw becomes the start-instance SGPR and
  `DRAW_INDEX_2` (9 dwords; RADV's 10, base vertex and start instance in one `SET_SH_REG`).
  Controls, each seen: a draw without a primitive state refused; a legacy object after an NGG VS
  refused; a reference with the primitive state left out differs.
- Board: `tests/plans/graphics.tests` and the Phase 4 plans gfx-ok (every image judged as today); then the
  draw cost locked (`tests/plans/radv-drawregs-1000.tests` again: the default must now equal `none`,
  about 22 ns, and `both` must still show the old cost) and the Phase 5 comparison's per-draw rows
  again (`tests/plans/radv-final.tests`, the author).
- `docs/PS5-ALIGNMENT.md`: the per-draw note becomes "done", the mapping table gains the row above.

## To decide

1. Where the primitive registers live: **A** (an AGC-style object; draws emit the draw alone), B or C?
2. How it is set: **A** (`ariel_cmd_set_prim_state()`) or B (the generic register-set calls)?
3. `VGT_PRIMITIVE_TYPE`'s encoding: **A** (index 1, RADV's) or B (plain, radeonsi's)?
4. What the recorder refuses: **A** (no state; a state for the other VS stage) or B (nothing)?
5. The callers: **A** (all 13 move in one step, no wrapper)?
