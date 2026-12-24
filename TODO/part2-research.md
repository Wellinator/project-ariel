# TODO: Part II: PS5 compatibility research

Part of the TODO index: [`TODO.md`](../TODO.md). Part II: PS5 compatibility research (Steps A and B).

## Part II: PS5 compatibility research
Started 2026-11-07 (`docs/DECISIONS.md`: the macro goal first; Phase 5's performance follow-ups wait
for the polish phase). `tests/agc/README.md`, `research/A-report.md`.
- [~] **Step A:** static analysis (independent of the phases)
  - [x] ELF script: imports/NIDs per library (`tools/ps5scan/ps5scan.py imports`): title A, 36 modules,
        663 symbols over 38 libraries (`libSceAgc` 68, `libSceAgcDriver` 9)
  - [x] Shader extraction + disassembly (`ps5scan.py shaders --disasm --extract`): 557 AGC headers in the
        executable, 515 matched to code (all compute), 99.85 % of the words decode as gfx1013
  - [x] `research/A-report.md` (numbers only)
  - [x] Locate the 452 words that do not decode: 448 a data table after `s_endpgm` (4 shaders), 4 = two
        `v_mov_b32` SDWA with `abs` (LLVM refuses the form; the hardware's behaviour not observed)
  - [x] The 42 headers not matched to code: 41 have their blob right before the header (556 of 557 matched);
        type 1 = pixel, type 2 = NGG vertex, type 6 = ES + GS (by their registers); type 4 not identified
  - [ ] The graphics shaders in the Unity asset files (compressed)
  - [x] NID names (`ps5scan.py names`, AnyPS5's source as candidates): 595 of 663 resolved, libSceAgc 67 of
        68, libSceAgcDriver 9 of 9; the API surface in `research/A-report.md` (packet writers, register lists,
        patching, submit: no high-level state calls)
  - [ ] Check against code what the title's `Set*RegistersIndirect` lists hold (which registers, how many)
  - [ ] The second title (the author's), as an independent check of the formats
- [~] **Step B:** isolated shader on the board (depends on Phase 2)
  - [x] Dispatch with synthetic inputs: the title's buffer copy, its own registers, through the SDK
        (`tests/agc/agc_cs`, `tests/plans/agc.tests`): **`20261107-115550-part2` 4/4**, 1,048,576 dwords exact, control
        and guard
  - [x] More of the title's compute shaders by signature (`20261107-121825-part2`, 10/10): the table in memory with
        self-relative offsets (0248, 0021: bounded fills), LDS + barriers + DPP + `v_permlanex16` (0379: prefix
        sum). None of the 515 is 2D / 3D or samples an image
  - [ ] A shader with the `v_mov_b32` SDWA `abs` form (0290-0293) on the board
  - [x] Graphics: the title's blit (NGG VS 0519 + PS 0542) through the SDK, `tests/agc/agc_draw`: **`20261107-123243-part2`
        15/15**, every pixel equal to its texel up to 2560x1080 (a real image too), two controls
  - [x] The blit on screen (`tests/plans/agc-kms.tests`, the author's window): **`20261107-124029-part2-kms` 2/2**,
        1201 flips at 60.0/s, every frame right before its flip, control seen, the author saw it
  - [x] The title's `VGT_SHADER_STAGES_EN` 0x02002000 (no `ES_EN` / `MAX_PRIMGRP_IN_WAVE`) and `GE_CNTL` 0x8040,
        as AnyPS5's `sceAgcCreatePrimState` passes them on: the blit right with each and both
        (**`20261107-125227-part2` 5/5**, `agc_draw --prim`)
  - [ ] Open: the title's prim-state values on a draw that fills several primitive groups
  - [ ] Open: the dispatch modifier's `USE_THREAD_DIMENSIONS` (the SDK dispatches workgroups);
        `RSRC1.SGPRS` 1 in the title's value (the SDK writes 0)

