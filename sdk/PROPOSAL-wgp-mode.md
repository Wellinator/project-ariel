# Proposal: the SDK's WGP_MODE policy, per stage (2026-11-05)

Status: **decided 2026-11-05 by delegation: the author asked for the open decisions to be taken with the
PS5's behaviour and the project's final goal as the criterion (`docs/DECISIONS.md`).** Item 1: **A for the NGG vertex
shader** (CU mode, the PS5's), not the recommended B; RADV's rule stays for compute. Item 2: yes.
See "Decision" at the end.

## Already decided and in place

- 2026-11-04 (`docs/DECISIONS.md`, `tests/perf/README/lds.md`): `WGP_MODE` is a property of the
  compiled code, set only by the compiler; `asb_pack.py --cu-mode` (WGP-compiled code run in CU
  mode, safe) is the only change allowed. Code compiled for CU mode with LDS and run in WGP mode
  misses waits (measured: ACO waits before 11 of 11 LDS reads when compiled for WGP, `phase4`).
- shaderc applies RADV's rule (`tools/shaderc/ariel_shaderc.c`, `[R-WGP]`): WGP mode unless the
  shader uses LDS, never for the PS; `--cu` / `--wgp` exist for tests only.
- Legacy VS and PS: `SPI_SHADER_PGM_RSRC1_VS` / `_PS` have no `WGP_MODE` field (`gfx.h`); the
  packer refuses `wgp_mode` for a graphics stage (`tools/asb_pack_test.py`, case "wgp_mode on a
  VS"). The legacy VS code is still compiled with ACO's `wgp_mode` true, as RADV does: only the
  wait insertion depends on it, and WGP-compiled code is the safe direction.

## Facts from the sources (Mesa 26.2.6)

| Fact | Source |
|---|---|
| `radv_should_use_wgp_mode()`: false below GFX10; false for NGG above GFX10 ("it can hang", VanGogh); false for the fragment stage; otherwise **WGP mode iff the shader uses no LDS** ("LDS is faster with CU mode") | `radv_shader.c:1593-1612` |
| The bit lands in `RSRC1` of the hardware stage: compute `S_00B848_WGP_MODE`, NGG / merged GS `S_00B228_WGP_MODE` (bit 27 on GFX10), HS `S_00B428` | `radv_shader.c:2394, 2461, 2547, 2579` |
| On gfx1013 (GFX10, not above) an NGG VS without LDS is WGP mode: RADV's passthrough cube and triangle have `RSRC1_GS.WGP_MODE` 1; with shader culling (LDS) 0 | `tests/graphics/radv_ref/ngg_*_ibs.txt`, `ngg_cube_vs_nonggc.txt` |
| The LDS limit per workgroup is 64 KiB in both modes; WGP mode only doubles what one WGP can hold for occupancy | `ac_gpu_info.c:319` (`lds_size_per_workgroup`); `radv_shader.c:2973-2976` |
| On the board: CU and WGP mode within 1 % on the LDS kernel | `docs/BOARD-FACTS/machine-and-clock.md` (`20261104-190815-phase4-lds`) |

PS5 side (level 3, Kyty `4733b7e`, never a source for a value): a PS5 vertex shader's
`RSRC1_GS` bit 27 (`WGP_MODE` in Kyty's `Pm4.h:847`, stored as `lds_configuration`) must be 0
(`Shader.cpp:720`): the titles Kyty ran had their vertex shaders in **CU mode**. Compute is not
checked there.

## Options (only the NGG vertex shader is open)

| | Model | Pros | Cons |
|---|---|---|---|
| A | NGG VS always compiled for CU mode (`WGP_MODE` 0), as Kyty's titles | Closest to what PS5 binaries carry (level 3 only) | Not RADV's code for gfx1013: ACO's waits differ, so `radv_cmp` cannot check the VS against RADV (RADV has no switch for it); the value comes from level 3, which may not set values |
| **B** (recommended) | RADV's rule for every stage, NGG included: WGP mode iff no LDS (the passthrough VS: WGP) | RADV's code, checked by `radv_cmp`; one rule; the safe direction remains available (`--cu-mode`) | Differs from the Kyty observation for the VS |
| C | B now, and an A/B board measurement of the NGG VS in CU mode (`--cu-mode`, safe) in Phase 4 / 5 | Answers whether the PS5's choice matters here | One more measurement |

## To decide

1. The rule: **B** (RADV's, per stage, in shaderc; the blob's bit is the compiled mode; the loader
   takes it; `--cu-mode` the only change), and record Kyty's CU-mode vertex shaders as an
   observation in `docs/PS5-ALIGNMENT.md`?
2. Measure the NGG VS in CU mode (`--cu-mode`) against WGP mode on the board when the Phase 4
   workloads exist (option C's measurement)?

## Decision (2026-11-05)

1. **The NGG vertex shader runs in CU mode (`RSRC1_GS.WGP_MODE` 0), as PS5 vertex shaders do**
   (option A). Compute keeps RADV's rule (WGP mode iff no LDS): Kyty does not check compute, so
   there is no PS5 observation to follow there. The legacy VS and the PS have no field.
2. Yes: CU against WGP mode on the board, for correctness now (the same image, in the NGG board
   plan) and for time when the Phase 4 workloads exist.

Why option A's "con" does not hold as written:

- CU mode is not outside level 1. ACO compiles for both modes (`aco_compiler_options.wgp_mode`),
  and RADV itself compiles an NGG vertex shader for CU mode whenever it uses LDS (the culling
  shader: `tests/graphics/radv_ref/ngg_cube_ibs.txt`, `WGP_MODE` 0). The value is chosen by the compiler,
  as the rule of 2026-11-04 requires: shaderc passes `wgp_mode` false for an NGG VS and writes the
  bit it compiled for.
- What `wgp_mode` changes in ACO is the wait insertion around memory and LDS events and barriers
  (`aco_insert_waitcnt.cpp:502-509`, `aco_scheduler.cpp:1275-1277`) and wave-count statistics
  (`aco_live_var_analysis.cpp:628-658`). `radv_cmp` therefore still compares our CU-mode VS with
  RADV's WGP-mode VS: the result is either identity or a list of wait differences, measured in
  NGG step 1 and recorded. `ariel_shaderc --wgp` (test only) gives RADV's configuration, compared
  with 0 differences.
- Running WGP-compiled code in CU mode was already the one allowed change (`--cu-mode`, safe).
