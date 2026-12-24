# Proposal: the GFX10 GE_CNTL.VERT_GRP_SIZE rule on a title's primitive state (2026-12-11)

Status: **approved 2026-12-11, the recommended options 1A 2A** (the author: "Aprovado"). Title F
track. The decisive check is a headless title F run driven by `ariel-run --pad-control`.

## Why

Title F freezes the BC-250 the same way every time, 30 to 56 s after the screen comes up (five
runs on 2026-12-09 to 2026-12-11). The kernel's gfx ring reset fails, MODE1 follows, and the board
needs a power cycle. Three stop dumps (graphics buffers #894, #690 and #790) put the stuck work in
the same place: the WRITE_DATA at dword 9744 completes, and the RELEASE_MEM at dword 11593 never
writes. Between them there are only 44 DRAW_INDEX_INDIRECT_MULTI on NGG, the buffer's first large
draws.

The 2026-12-11 run had a debugfs wave reader armed. It took two reads while the gfx fence was stuck
(0.7 s after the stall, and again at Ariel's stop), and both found **no wave resident on the GPU**.
The same reader found live waves 14 s earlier. So the hang is in fixed function, not in a shader.
That fits a documented GFX10 geometry-engine hang that the title's primitive state does not avoid,
and that Ariel already avoids for its own shaders.

## Facts

| Fact | Level, source |
|---|---|
| On GFX10 "the GE only checks against the maximum number of ES verts after allocating a full GS primitive", so non-tessellated NGG needs `GE_CNTL.VERT_GRP_SIZE = VGT_GS_ONCHIP_CNTL.ES_VERTS_PER_SUBGRP - 5` when ES_VERTS_PER_SUBGRP is not 256 and is above 5. RADV calls it a "Bug workaround for a possible hang with non-tessellation cases". Tessellation sets VERT_GRP_SIZE to 0 | 1, Mesa 26.2.4 `src/gallium/drivers/radeonsi/gfx/si_state_shaders.cpp:1300-1316`, `src/amd/vulkan/radv_cmd_buffer.c:3282-3293` |
| gfx1013 is `GFX10` for that test | 1, Mesa `src/amd/common/ac_gpu_info.c` (gfx_level by IP 10.1) |
| Ariel's SDK already requires it for its own NGG shaders: `GE_CNTL` must have VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5 | 1, `sdk/src/gfx.c:112-117` |
| A title's GE_CNTL reaches the GPU unchanged. `sceAgcCreatePrimState` copies the geometry shader's specials pair into `uc[0]`, and the title loads it (title F: LOAD_UCONFIG_REG_INDEX at dword 8885) | 1, `system/libs/agc_shader.c:473-474`; the stop dumps |
| Title F's draws in the window: GE_CNTL 0x8040 (PRIM_GRP_SIZE 64, VERT_GRP_SIZE 64), VGT_GS_ONCHIP_CNTL 0x10020040 (ES_VERTS_PER_SUBGRP 64). The rule wants VERT_GRP_SIZE 59. Index counts are 0x3a98 to 0x18772 per draw | 1, the screen6 decode (`private/`) |
| The buffer's earlier NGG draws used the same GE_CNTL and completed, but each drew 12 triangles (0x24 indices), below one full vertex group | 1, the same decode |
| At the freeze no wave is resident (2560 slots read, all empty, in both reads during the stall); 14 s earlier the reader saw live waves | 1, `private/games/titleF-logs/screen7-20261211/waves-*.txt` (title D's reader, read-only debugfs `amdgpu_wave`) |
| Ruled out or weakened: MIMG opcode 0xa0 runs as image_sample on gfx1013 (one form, board fact); no tessellation, dispatch, scratch, s_trap, GDS or PS5 aperture in the window's programs; the flat slot did not rewrite those shaders | 1, `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`; the dump analysis |
| The console runs the same values, so its geometry engine presumably lacks the bug. No source measures this | inference |

## Question 1: what Ariel does with a title's GE_CNTL

- **1A. Apply Mesa's GFX10 rule in `sceAgcCreatePrimState`.** When there is no hull shader (and
  VGT_SHADER_STAGES_EN has no HS_EN), the geometry shader's `VGT_GS_ONCHIP_CNTL` is in its context
  registers, ES_VERTS_PER_SUBGRP is not 256 and is above 5, and the copied VERT_GRP_SIZE is above
  ES_VERTS_PER_SUBGRP - 5: `uc[0].value` gets VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5. Every other
  bit stays the title's. Only the value the console's driver hands the title changes, at the one
  place it is made: no command-buffer walk and no rewrite of title memory. Logged once per distinct
  (old, new) pair.
- 1B. Rewrite GE_CNTL in the submission walk, wherever a title writes it: SET_UCONFIG_REG,
  LOAD_UCONFIG_REG_INDEX arrays in title memory. That covers a title that writes GE_CNTL without
  sceAgcCreatePrimState, but it rewrites title memory per buffer, which is costlier and more
  intrusive. Title F does not need it.
- 1C. Leave it. Title F keeps freezing.

Recommended: **1A**. With 1A, the walk counts any non-tessellated draw whose GE_CNTL still breaks
the rule, and prints it once (no stop). If a title writes GE_CNTL some other way, that line shows it
and 1B can follow.

## Question 2: the record

- **2A.** A deviation row in `docs/PS5-ALIGNMENT.md` (the console's value works there; this chip
  needs Mesa's rule), `docs/DECISIONS.md`, `research/libSceAgc-spec` (sceAgcCreatePrimState), and
  the board fact once the title runs past the window.
- 2B. Code comment only.

Recommended: **2A**.

## Check and control

- **`test_agc_submit` (or the agc shader tests):** sceAgcCreatePrimState with title F's values
  (GE_CNTL 0x8040, ONCHIP 0x10020040) gives `uc[0].value` 0x7640 (VERT_GRP_SIZE 59, everything
  else the same). With a hull shader, with ES_VERTS_PER_SUBGRP 256, and with VERT_GRP_SIZE already
  at most ES - 5, the value is unchanged.
- **The mutant control:** the next free number, m35. Leaving the value unchanged must fail the
  test.
- **The decisive check is a title F run on the board, with the author present.** The freeze gone,
  with the title past 60 s, confirms the cause. If it freezes again, the wave reader and the dump
  are armed again, and the change is reverted as a fix that did not hold.

## To decide

1. 1A (fix in sceAgcCreatePrimState, plus the walk's warning), 1B or 1C.
2. 2A or 2B.

Confidence: medium. The hang matches a documented GFX10 GE bug that Ariel's own SDK already avoids,
and the no-wave reading points at fixed function. It is not proven until the board run.

## As built (2026-12-11)

- `system/libs/agc_shader.c` `vert_grp_rule`, called by `sceAgcCreatePrimState` when `uc[0]`'s
  offset is GE_CNTL's (uconfig `0x25b`, the specials pair's offset as the header stores it).
  Fields read from Mesa 26.2.4 `src/amd/registers/gfx10.json`: GE_CNTL VERT_GRP_SIZE bits 9-17,
  VGT_GS_ONCHIP_CNTL ES_VERTS_PER_SUBGRP bits 0-10. The rule as Mesa's, with no hull shader and no
  HS_EN in the geometry shader's stages; without VGT_GS_ONCHIP_CNTL in the shader's context
  registers the value is left and logged once. Title F's 0x8040 -> 0x7640.
- Mesa applies it only on its NGG path; Ariel does not test the stages' PRIMGEN_EN (bit 13), as
  the options above do not. A title with a legacy (non-NGG) GS would take it too.
- `system/libs/agc_submit.c` `vert_grp_check`: at a draw without HS_EN, in a buffer that wrote both
  GE_CNTL and VGT_GS_ONCHIP_CNTL (the walk tracks every context register), one line per process.
  A buffer that wrote only one of the two is not judged (the other's value is not in its walk).
- Tests: `system/test_agc_shader.c` `vert_grp_tests`, `system/test_agc_submit.c`
  `vert_grp_tests`; control `test_agc_shader_m35` (`AGC_VERT_GRP_MUTATION` 1, the value left).
