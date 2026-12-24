# TODO: Part I: environment and Phases 0-5, closed

Part of the TODO index: [`TODO.md`](../TODO.md). Part I, environment and Phases 0 to 5 (all done, tags `phase0-done` to `phase5-done`).

## Part I: base system (PoC)

- [x] **Environment:** repository, `ariel-dev` and `ariel-mesa` images, LAN test bench
      (`tools/ariel.ps1`), SSH with a dedicated key, sleep masked on the board
- [x] **Phase 0:** PM4 hello world (`DMA_DATA`) + KMS (tag `phase0-done`)
  - [ ] Follow-up: kernel prints "DTM TA is not initialized" / "Unsupported clock type" at
        modesets and during flip loops; from the display path, no effect seen so far
- [x] **Phase 1:** SDK foundation: fixed heaps, PM4 recorder, submission ring, flips on vblank
      (tag `phase1-done`, `sdk/README.md`)
  - [ ] Follow-up: always-valid heap scanout as the default (longer run first)
- [x] **Phase 2:** offline shaders, `.asb` blobs, compute fill; hand-written = LLVM = ACO on the
      board; HW_ID topology (tag `phase2-done`, `tests/compute/README.md`)
- [x] **Phase 3:** graphics pipeline, textured cube with depth (tag `phase3-done`,
      `tests/graphics/README.md`; full record of the steps: `docs/HISTORY/phase3.md`, "Phase 3, closed").
      Steps 1-5: triangle, descriptors, depth, varyings + texture + depth as texture, the cube
      (vertex buffers, indexed draw, culling, a constant buffer); state = RADV's register by
      register, code = RADV's (the board's own RADV too); on the board per pixel offscreen
      (`20261105-114609-phase3`, 74/74) and on screen (`20261105-123014-phase3-kms`, 4/4)
  - After the cube, in this order (approved 2026-11-05):
    - [x] NGG vertex stage (`sdk/PROPOSAL-ngg.md`, decided 2026-11-05: 1A, 2A, 3A, subgroup 64 and
          CU mode as the PS5)
      - [x] Survey + RADV references + Kyty re-read (2026-11-05)
      - [x] Step 1, shaderc: code = RADV's NGG passthrough VS, in order (2026-11-05)
      - [x] Step 2, `.asb` v6 + loader + `ariel_cmd_set_vs()`: state = RADV's for the five draws,
            the default differs in the four documented registers only (2026-11-05, CPU)
      - [x] Step 3, the board
        - [x] Probe, three cases (2026-11-05, `20261105-133051-phase3`, 3/3): the NGG triangle
              (64 per subgroup, CU mode) right in every judged pixel, its image CRC equal to the
              legacy VS's, no kernel message. Judged: one triangle, two colors. Not judged: depth,
              varyings, textures, the cube, the RADV-configuration and PS5-value blobs
        - [x] The whole `tests/plans/graphics.tests` (2026-11-05, `20261105-163749-phase3`, 137/137;
              before it `20261105-133125-phase3`, 89 of 99): the A/B cases as cases,
              `ngg-repeat-cube`, the 11 grid cases
        - [x] `cube_kms` on screen with the NGG blob (2026-11-05, `20261105-185358-phase3-kms`, 4/4: the
              triangle and the cube right on all 1801 frames before their flip, both visual
              answers yes, the no-draw controls seen, no kernel message)
        - [x] A draw that fills more than one subgroup. Found in the review of 2026-11-05: the
              cube (36 indices, 12 triangles) reaches neither 64 nor 128 per subgroup. CPU done
              (2026-11-05): `cube_test --grid 4`, 192 triangles with the boundaries inside a
              face, the mesh's reference = the plain cube's where both judge (`make check`, with
              a control), 11 cases in `tests/plans/graphics.tests` (control, default, legacy, RADV, PS5
              values, A/B by `[hash]`). Board (`20261105-163749-phase3`): 11/11, the same CRCs at
              64 / CU and 128 / WGP: the decision's condition met
      - [x] Phase 4: time NGG against the legacy VS, CU against WGP mode, 64 against 128 per subgroup:
            all three right through `cubes --vs`; locked (`20261106-124222-phase4-final`): 32,768
            cubes in 221.9 (64 / CU) / 216.6 (128 / WGP) / 218.8 us (legacy), 4096 draws equal
    - [x] Blending (`sdk/PROPOSAL-blend.md`, approved 2026-11-05: option A, the PS5's form);
          RADV references `tests/graphics/radv_ref/blend_*` (`make -C tools/radv_draw_ref blend`)
      - [x] Board probe with raw registers (`tests/graphics/blend_probe.c`, `tests/plans/graphics-blendprobe.tests`,
            runs `20261105-150727` / `-151918-phase3-blendprobe`): the SX word is read (0x06000600
            disables the blend, lying words are obeyed, 0 = RADV's word); MIN / MAX apply the
            factors; the straight-alpha blend rounds to nearest
      - [x] CPU (2026-11-05): `ariel_blend_control`, `ariel_cmd_set_blend_control()` /
            `_set_blend_color()` / `_set_render_target_mask()`; the default state's
            `SX_MRT0..7_BLEND_OPT` at 0; `draw_ib_test` section 10: 12 draws against RADV with 0
            unexpected differences, the PS5's packet forms, 16 controls seen
      - [x] The board test, CPU side (2026-11-05): `tri_blend_test` + `blend_ref.h` (the model =
            the probe's board values and hand arithmetic), 27 cases in `tests/plans/graphics.tests`, each
            checked by `--ref-only` in `make check` (`tools/plan_blend_ref.py`)
      - [x] Board (2026-11-05, `20261105-163749-phase3`): the 27 blending cases exact (0 off by
            1 LSB in 67 histograms), the whole plan 137/137 on the new default state; the
            decision's condition by `tools/hash_cmp.py` against `20261105-133125-phase3`: 33 of
            33 CRCs equal
    - [x] Mip levels, non-linear color textures, single-channel formats (font atlas)
          (`sdk/PROPOSAL-mips-tiling.md`, approved 2026-11-05: 1A, 2A, 3A)
      - [x] Step 1, CPU (2026-11-05): `radv_desc_ref --tex` (`tests/graphics/desc_ref/radv_desc_tex.txt`,
            378 descriptors); `desc.h`: `levels`, `sw_mode`, `size_bytes`, R8 / R8G8,
            `ariel_desc_image_set_level_range()`, `ariel_tex_sw_align()`; `desc_test`: every
            descriptor = RADV's, 306 linear level offsets / pitches = RADV's, controls seen
      - [x] Step 2: `tools/texc` + `.atx` + `ariel_texture_blob_parse()`; tiled bytes against
            RADV's host image copy (2026-11-05)
        - [x] CPU (2026-11-05): `texc` (addrlib per texel), `texture.h`, `texture_test`; layouts =
              RADV's 90 of 90, bytes = RADV's host image copy 41 of 45, the same on Mesa 26.2.4;
              80 controls seen, 50 refusals; 7 fixtures in `tests/graphics/atx/` (`tools/texc/README.md`)
        - [x] R8G8 in `SW_64KB_R_X` (4 chains): texc and RADV's host image copy disagree. Board
              (`20261105-173200-phase3-atxprobe`): texc's bytes right (0 pixels wrong), RADV's
              wrong (72 390 of 145 161); texc's other chains right in modes 22, 27 and linear;
              controls seen. 8 `atx-*` cases added to `tests/plans/graphics.tests` (not yet run as a whole
              plan)
      - [x] Step 3: shaderc's implicit LOD (`texture()`) against RADV (CPU, 2026-11-05):
            `tri_tex_mip` PS = RADV's in order (24 instructions, `s_wqm_b64` + `image_sample`),
            control against `textureLod` 0 seen; `tests/graphics/aco/tri_tex_mip_fs`
      - [x] Step 4: board tests (explicit level, implicit LOD, the font atlas shape; gfx-ok)
        - [x] Tests 1 and 2 (2026-11-05, `20261105-174523-phase3`, 38/38; whole plan
              `20261105-173608-phase3`, 145/145): every level right at its rounded-down size, the
              implicit LOD exact at k = 0..5, controls seen. The 38 cases are in `tests/plans/graphics.tests`.
              The whole plan with them and the 7 atlas cases: `20261105-180452-phase3`, 190/190, no
              kernel message, 81 of 81 `[hash]` CRCs = `20261105-173608-phase3`
        - [x] Test 3 (2026-11-05, `20261105-180233-phase3`, 7/7): `tri_tex_alpha.frag` (code =
              RADV's), `tex_test --blend`: an R8 `.atx` blended straight-alpha over two backgrounds,
              per pixel against `blend_ref.h` with the FP16 alpha the shader exports; white
              bit-exact, controls seen
        - [ ] Open (observed, inside the tolerance): with a color of 0.75 the B channel is off by
              1 LSB in 0.4-1.2 % of the pixels; not an FP16 rounding of the product. Model the
              CB's blend precision if a later test needs tolerance 0 (`docs/BOARD-FACTS.md`)
      - [x] Step 5: `docs/PS5-ALIGNMENT.md` rows (2026-11-05): `initAs2d`, `setMipLevelRange`,
            the pre-tiled asset path, Kyty's linear chains, the host image copy finding; two
            deviations (no runtime tiler, tile swizzle 0)
    - [x] HTILE (Hi-Z, compression, fast clear; `sdk/PROPOSAL-htile.md`, approved 2026-11-05:
          1A 2A 3A 4A 5A)
      - [x] Step 1, CPU (2026-11-05): RADV references `radv_ref/htile_*` (NGG passthrough, TC
            LOAD / CLEAR 1.0 / CLEAR 0.0, depth-only LOAD / CLEAR 0.5, D16 TC;
            `make -C tools/radv_draw_ref htile`); `texc --depth-layout` (`desc_ref/depth_layout.txt`,
            addrlib: 1024x512 px per 32 KiB block, 32 KiB alignment); `radv_desc_depth_htile.txt`.
            SDK: `ariel_depth_target_htile_layout()`, the desc's `htile` / `htile_va` /
            `clear_depth`, `ariel_cmd_init_depth_htile()`, the fast clear, the TC descriptor,
            `FLUSH_AND_INV_DB_META` at every frame end. `draw_ib_test` section 11: 6 cases, 0
            unexpected (RADV's `COND_EXEC` / `LOAD_CONTEXT_REG_INDEX` now modelled), the fill words
            = RADV's, RADV's wait sequence, 16 + 3 controls seen; `desc_test`: 40 layouts = addrlib,
            4 descriptors = RADV's, the words = Mesa's macros, refusals
      - [x] Step 2, board (2026-11-05): `tests/plans/graphics-htile.tests`, `20261105-195544-phase3-htile`,
            22/22, no kernel message. The first run hung in every HTILE case; bisected
            (`tests/plans/graphics-htilediag.tests`) to the DB wait's `RELEASE_MEM` in the frame fence's
            form (never wrote); fixed to RADV's form. Fast clear = metadata only (the marker),
            Hi-Z seen rejecting tiles, the cube's color CRCs = the no-HTILE run's; the gfx1013
            Z-range bug not reproduced by the probe (`docs/BOARD-FACTS.md`). The whole plan with
            the frame-end DB_META flush: `20261105-195742-phase3`, 190/190, 81 of 81 CRCs equal
      - [x] Step 3 (2026-11-05): `docs/PS5-ALIGNMENT.md` rows (the separate HTILE, two
            deviations: the fill instead of the DB clear draw, the fixed clear value)
      - [x] `cube_kms --htile depth-only` on screen (2026-11-05, run by the author,
            `20261105-201409-phase3-kms-htile`, 1/1: frame 0 and the last frame right in every judged
            pixel, the spot check right on 1801 of 1801 frames, 60.0 flips per second, visual answer
            yes, no kernel message)
      - [ ] Later, when a workload needs them: the DB clear draw (`DEPTH_CLEAR_ENABLE`, the titles'
            form), partial clears, HTILE with stencil / mips; which of `INT_SEL` / `CACHE_POLICY`
            makes the DB TS event write (not isolated)
    - [ ] Stencil, depth bounds, depth bias values
    - [ ] Same-submission DB -> texture barrier (RADV: `FLUSH_AND_INV_DB` + `INV_L2` if not
          L2-coherent): when a frame reads its own depth
    - [ ] Scratch memory in shaderc: only when a shader needs it
  - Small follow-ups:
    - [x] Canonical addresses (2026-11-05, `sdk/PROPOSAL-canonical-va.md` A, scope yes; CPU):
          `ariel_va_canonical()` (`ariel/heap.h`); `ariel_desc_buffer/vertex_buffer/image()`
          (and the depth texture), the color and depth target inits take the address as the heap
          gave it (a va32 heap's `0xffff8000_...` too), encode its low 48 bits (= RADV's words)
          and refuse any other value. `desc_test`: RADV's addresses unmasked, 24 buffers / 16
          images / 6 depth textures bit for bit; `draw_ib_test`: targets at RADV's canonical
          addresses, 0 unexpected; refusals and controls seen (`tests/graphics/README/canonical-va-ngg.md`). No board run
          needed: the words for today's (low) addresses did not change
    - [x] Tests for `asb_pack.py`'s refusals (2026-11-05): `tools/asb_pack_test.py`, 59 cases, three
          controls, in `make -C tests/graphics check`; found and fixed: a missing metadata field was a
          traceback, now a refusal
    - [x] Board test of the PS5's `INDEX_TYPE` packet (0x2A): works both ways, the same state as
          the register write (`20261105-123435-phase3-idxtype`)
    - [x] `ariel_cmd_set_index_size()` emits the PS5's 0x2A packet (2026-11-05,
          `sdk/PROPOSAL-index-type.md` A; CPU): `draw_ib_test` reads the packet as a write of
          `VGT_INDEX_TYPE`, the cube and its variants = RADV with 32 expected differences (31 +
          the packet form) and 0 unexpected; controls seen: the other size, the packet left out,
          a reserved bit
      - [x] Board: `tests/plans/graphics.tests` again (2026-11-05, `20261105-131737-phase3`, 74/74, the
            same numbers; every cube command buffer one dword shorter, the two-dword packet in
            place of the three-dword register write). Run on the legacy VS, before NGG became
            the default
      - [ ] Board, optional: `tests/plans/graphics-idxtype.tests` again (its three cases now write the
            register themselves after the SDK call; not run since that change)
    - [x] SDK policy for `WGP_MODE` (decided 2026-11-05, `sdk/PROPOSAL-wgp-mode.md` option A): the
          NGG vertex shader runs in CU mode as on the PS5, set by shaderc (NGG step 1); compute
          keeps RADV's rule. Open on the board: correctness in NGG step 3, time in Phase 4
- [x] **Phase 4:** workloads (draws, fill rate, compute) + telemetry + thermal cutoff (tag
      `phase4-done`, 2026-11-06, `20261106-124222-phase4-final`; numbers in `tests/perf/README/workloads.md`;
      full record: `docs/HISTORY/phase4.md`, "Phase 4, closed"). Open follow-ups:
  - [ ] After the tag: the measured frames reuse one target (the next fill overlaps the
        layers); two targets would make after-fill-to-bottom the layers' own time
  - [ ] The fill itself: 31 bytes per clock with CP DMA; whether a clear by a compute or
        draw pass is faster is not measured (check what RADV uses first); measure before choosing
  - [ ] The SDK writes `VGT_PRIMITIVE_TYPE` and `VGT_GS_OUT_PRIM_TYPE` before every draw (RADV:
        on change only); measure their share of the per-draw cost before changing draw.c
  - [ ] A sweep of the output size to turn "the flush delay grows with the dirty bytes" into a
        number (two points so far)
- [x] **Phase 5:** comparison with RADV; A/B 24 CUs x unlocked (tag `phase5-done`, 2026-11-06,
      `20261106-144312-phase5-final`, read with the code-placement band; `tools/radv-compare/README/locked-run.md`;
      full record: `docs/HISTORY/phase5.md`, "Phase 5, closed"). Open follow-ups (polish phase):
  - [ ] Seen with DCC (auto clock, not judged): 64 flat-color layers in about 1 ms against 2.9 / 11.2 ms
        linear; decide with the author whether a varying-color layer joins the closing plan
  - [ ] Follow-up: the draw without the redundant `VGT_PRIMITIVE_TYPE` / `VGT_GS_OUT_PRIM_TYPE` writes (which one
        costs Ariel 16 ns per draw against RADV), then a proposal (SDK change)
  - [ ] **Regression to explain**: the MAX layer 214 -> 237-238 us (+11 %) after the change, opaque and RADV
        unchanged. Hypothesis (not established): the binner batches consecutive layers once no context
        register is written between them (RADV: one context state per bin on GFX10). Test: `BREAK_BATCH` / the
        old context write between layers in `tests/perf/overdraw`, gfx-ok smoke then locked
  - [ ] Open (not established): why a GL2 invalidate slows blended layers for the rest of the frame; why
        the 138 us state needs the two-frame structure (no single-frame sequence reproduces it); why a draw
        clear leaves the frame at 174 against the CP DMA's 162; the one-in-flight frame gap growing with
        the frame; with three in flight the CP entering the next IB late (143 of 299)
  - [ ] Follow-up: a layer with varying colors in `vkwork overdraw` (tiling against DCC's flat-color compression),
        then a proposal for tiled / DCC color targets
  - [ ] Follow-up (not established): why RADV matched is 3.2 % (opaque) and 18 % (MAX) slower per layer on the
        same linear target
