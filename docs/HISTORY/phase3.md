# History: Phase 3, closed (2026-11-05, tag `phase3-done`)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Phase 3, closed (2026-11-05, tag `phase3-done`)

The Phase 3 section of `TODO/part1-phases-0-5.md` as it stood at the tag, unchanged; the steps in full are in
`tests/graphics/README.md`. The phase closed with the cube on screen: run `20261105-123014-phase3-kms`,
4/4 (`tri-kms`, `cube-kms` and their no-draw controls; frame 0 and the last frame right in
every judged pixel, the spot check right on all 1801 frames, 1801 flips in 30.03 s, the visual
questions answered yes).

- [~] **Phase 3:** graphics pipeline, textured cube with depth (`tests/graphics/README.md`)
  - [x] Tooling: pinned Mesa image with the gfx1013 drm-shim; `ariel-shaderc` around ACO
        (compute, legacy VS, PS; set-0 resources; varyings); `make radv-cmp` compares both
        stages with RADV, operands included
  - [x] Step 1: one triangle, legacy VS + PS, GNM-style draw API (`sdk/PROPOSAL-draw.md`),
        state = RADV's register by register; offscreen and on screen
  - [x] Step 2: resource descriptors (`sdk/PROPOSAL-descriptors.md`, option A): encoders = RADV
        bit for bit, va32 heaps, `TABLE32`, `.asb` v4; bit-exact on the board
  - [x] Step 3: depth (`sdk/PROPOSAL-depth.md`, option A): depth target + depth control, D32 /
        D16, no HTILE; correct per pixel on the board
  - [x] Step 4: varyings (smooth + flat), texture + sampler in the PS, depth read as a texture
        (`sdk/PROPOSAL-texture.md`); bit-exact on the board (run `20261105-091728-phase3`, 56/56)
  - [ ] **Step 5: the cube**
    - [x] Survey in the sources + RADV references: vertex input (static vertex input state),
          indexed draw (`vkCmdDrawIndexed`), a uniform buffer in the VS, culling;
          `tools/radv_draw_ref --cube` (`make cube`: `radv_ref/cube_*`, six variants, reproducible),
          ACO's cube VS (`cube_vs_aco.txt`); Kyty re-read for the index / draw packets
    - [x] `sdk/PROPOSAL-cube.md`: **approved 2026-11-05**, every recommended option
          (`VB_TABLE32`, `.asb` v5 vertex-input section, `VERTEX_OFFSET` SGPR, `set_index_size` +
          `draw_index`, UBO in the VS table, `ariel_primitive_setup`)
    - [x] 5a (2026-11-05): shaderc vertex input (`radv_nir_lower_vs_inputs.c` port, VS input
          revectorization, RADV's SGPR order, a VS with a resource table), the base vertex SGPR in
          every VS that reads `gl_VertexIndex` (step 1-4 golds recompiled), `.asb` v5 +
          `asb_pack.py` + the loader (kinds 6 / 7), `ariel_cmd_set_vertex_offset()`;
          `radv_cmp.py`: VS in order with RADV's argument layout, multiset as shipped, cube
          controls; suite 20 / 20; `gfx_blob_test` v5 corruptions; tests write vertex offset 0.
          Changes from the text: `sdk/PROPOSAL-cube.md` top
    - [x] 5b (2026-11-05): `ariel_desc_vertex_buffer`, `ariel_vertex_table_put`,
          `set_index_size` / `draw_index`, `ariel_primitive_setup`; `draw_ib_test`: the cube and
          its five variants = RADV (0 unexpected, 31 expected), 9 controls seen, the index-size
          rules refused; `desc_test`: the vertex V# = `radv_write_vertex_descriptor()` field by
          field, stride 0 raw, refusals
    - [x] Board after 5a: `tests/plans/graphics.tests` 56/56 (`20261105-105157-phase3`)
    - [x] 5c (2026-11-05), board offscreen: `cube_test`, CPU reference per pixel (edge and
          checker lines at 1/32 px), depth per pixel through 4c; variants cull none, 32-bit
          indices, vertex offset 24, 1000x600; six controls seen; 68/68 (`20261105-110202-phase3`)
    - [~] 5d, on screen: `cube_kms` written (rotation per frame, full check of frames 0 / last, spot
          check of every frame, scanout check), in `tests/plans/graphics-kms.tests`; its reference path is
          checked on the CPU over every pose of the rotation (`cube_kms --dry-run` in `make check`,
          with the clear-only framebuffer as control). **Not run on screen yet: the author runs it**
      - [x] Offscreen part (2026-11-05): `cube_test --bgra --poses / --spread` (B8G8R8A8 target,
            the rotation's poses from `cube_ref.h`), control `rgba-ref` (exactly the R != B pixels
            wrong); `--ref-only` in `make check`; 74/74 (`20261105-114609-phase3`)
    - [x] Review of step 5 (2026-11-05): the loader refuses bit 26 of an attribute dword (the PS5's
          fetch-index flag, reserved here; it was accepted); `cube_kms` reports a reference error as
          a setup error, not as wrong pixels; documents brought in line with 5a-5c
    - [ ] Tag `phase3-done`; collapse this section; update `docs/`
  - After the cube, in this order (approved 2026-11-05):
    - [ ] NGG vertex stage: shaderc (NGG lowering from `ac_nir`), a new `.asb` stage, state =
          RADV's; measured against the legacy VS
      - [x] Survey + RADV references (`make -C tools/radv_draw_ref ngg`: `tests/graphics/radv_ref/ngg_*`,
            ACO's NGG VS) + Kyty re-read (2026-11-05, remote)
      - [ ] `sdk/PROPOSAL-ngg.md`: **written, waiting for approval** (after the tag)
    - [ ] Blending (a blend control object)
    - [ ] Mip levels, non-linear color textures, single-channel formats (font atlas)
    - [ ] HTILE (Hi-Z, compression, fast clear; reference `radv_ref/tri_depth_htile_*` kept)
    - [ ] Stencil, depth bounds, depth bias values
    - [ ] Same-submission DB -> texture barrier (RADV: `FLUSH_AND_INV_DB` + `INV_L2` if not
          L2-coherent): when a frame reads its own depth
    - [ ] Scratch memory in shaderc: only when a shader needs it
  - Small follow-ups:
    - [ ] `ariel_desc_buffer/image/vertex_buffer()` take canonical high VAs (va32 heaps) as RADV
          does: `sdk/PROPOSAL-canonical-va.md` **written, waiting for approval**
    - [x] Tests for `asb_pack.py`'s refusals (2026-11-05): `tools/asb_pack_test.py`, 59 cases, three
          controls, in `make -C tests/graphics check`; found and fixed: a missing metadata field was a
          traceback, now a refusal
    - [ ] Board test of the PS5's `INDEX_TYPE` packet (0x2A): written, `tests/plans/graphics-idxtype.tests`
          (`cube_test --index-packet`, two controls); **not run: a packet never sent on this
          board, the author runs it near the board**
    - [ ] SDK policy for `WGP_MODE`: `sdk/PROPOSAL-wgp-mode.md` **written, waiting for approval**
          (RADV's rule per stage, already in shaderc; the NGG VS was the open stage)
