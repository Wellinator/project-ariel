# History: Phase 5, closed (2026-11-06, tag `phase5-done`)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Phase 5, closed (2026-11-06, tag `phase5-done`)

- [ ] **Phase 5:** comparison with RADV; A/B 24 CUs x unlocked
  - [x] Before it (2026-11-05): ACO 26.2.4 rebuilds every gold byte for byte
        (`ariel-mesa:26.2.4-f44`), and the board's Terra RADV compiles the `radv_cmp` cases to
        our code (`tests/plans/tools-aco.tests`, `board_cmp.py`, run `20261105-122325-tools-aco`)
  - [x] Proposal approved 2026-11-06 (`sdk/PROPOSAL-radv-compare.md`): `tools/radv-compare/vkwork`, columns "matched" and
        "as shipped", per draw / per-layer slope / ALU control, one interleaved locked plan
  - [x] Step 1: `vkwork alu`, the control (`tools/radv-compare/README/workloads.md`): RADV's IB on the drm-shim (`tools/radv-compare/radv_ref/`),
        the same loop body as `alu_aco.asb`; board gfx-ok `20261106-132404-phase5-alu` PASS 5/5 (bit-exact,
        guard, timestamps, the no-dispatch control and the cutoff seen); `alu_test --ts both` CSV = RADV's pair
  - [x] Step 2a: `vkwork overdraw` (scene shared in `tests/perf/overdraw_scene.h`), the drm-shim IBs of both
        configurations (`tools/radv-compare/radv_ref/od_*`: linear = clear draw + passthrough NGG; optimal = DCC, a fast
        clear by 2 dispatches, NGG culling); board gfx-ok `20261106-133455-phase5-overdraw` PASS 21/21
  - [x] Step 2b: `vkwork cubes` (scene shared in `tests/perf/cubes_scene.h`): RADV's draw is 10 dwords (2 user
        SGPRs + `DRAW_INDEX_2`) against Ariel's 15; shipped = HTILE + DCC + culling, cleared by 5 dispatches
        (`tools/radv-compare/radv_ref/cu_*`, `reg_diff.py --draw-b`); board gfx-ok `20261106-134359-phase5-cubes` PASS 12/12
  - [ ] Seen with DCC (auto clock, not judged): 64 flat-color layers in about 1 ms against 2.9 / 11.2 ms
        linear; decide with the author whether a varying-color layer joins the closing plan
  - [x] Step 3a: `tools/radv-compare/compare.py` (the table; `compare_test.py` in `make check`: known answers, 2 controls,
        the plan writes the 60 CSVs it reads), `tests/plans/radv-final.tests` and its gfx-ok twin
        `radv-final-smoke` (`20261106-143546-phase5-final-smoke` PASS 60/60; the ALU control refused on the
        auto clock, +0.1 %: watch it in the locked run)
  - [x] Step 3b: the author ran `tests/plans/radv-final.tests`: `20261106-144312-phase5-final` PASS 62/62, but the ALU
        control refused (+0.108 %, disjoint); diagnosed gfx-ok (`tools/radv-compare/README/locked-run.md`, "The locked run and the ALU
        control"): the loop's placement in memory changes its time by up to ~0.6 %; RADV's +0.1 % not reproduced
  - [x] Decided 2026-11-06 (option A): the ALU control passes inside the code-placement band (0.58 %);
        `compare.py` case 5 and its control; the table of `20261106-144312-phase5-final` in `tools/radv-compare/README/locked-run.md`;
        tag `phase5-done`
  - [ ] Follow-up: the draw without the redundant `VGT_PRIMITIVE_TYPE` / `VGT_GS_OUT_PRIM_TYPE` writes (which one
        costs Ariel 16 ns per draw against RADV), then a proposal (SDK change)
    - [x] The instrument `tests/perf/cubes --draw-regs`; gfx-ok smoke `20261106-155255-phase5-drawregs` PASS 24/24, not
          readable (auto clock: the control `both` differed from the default)
    - [x] The locked run `20261106-161649-phase5-drawregs-1000` PASS 26/26: `VGT_PRIMITIVE_TYPE` ~15.7 ns,
          `VGT_GS_OUT_PRIM_TYPE` ~5.9 ns per draw; without both 21.7-22.3 ns (RADV 27-28)
    - [x] `sdk/PROPOSAL-prim-state.md` approved and implemented 2026-11-06 (1A-5A): `draw_ib_test` with controls;
          board gfx-ok phase3, phase4-inst / -cubes / -overdraw / -vsab, phase7, phase5-drawregs all PASS
    - [x] The locked runs again: `20261106-170545-phase5-drawregs-1000` per draw 21.75 / 22.33 ns (was 43.3 / 44.0);
          `20261106-172058-phase5-final`: Ariel's draw 23-45 % cheaper than RADV's
    - [ ] **Regression to explain**: the MAX layer 214 -> 237-238 us (+11 %) after the change, opaque and RADV
          unchanged. Hypothesis (not established): the binner batches consecutive layers once no context
          register is written between them (RADV: one context state per bin on GFX10). Test: `BREAK_BATCH` / the
          old context write between layers in `tests/perf/overdraw`, gfx-ok smoke then locked
      - [x] Instrument `tests/perf/overdraw --layer-sep`; gfx-ok smokes `20261106-181602/-181947-phase5-layersep`
            (auto clock, not judged): any context write between MAX layers ~15 % faster, BREAK_BATCH / binner
            off do not help; binner off ~13 % faster for opaque
      - [x] Locked `20261106-212719-phase5-layersep-1000`: MAX none 237.1 / 237.2 us, any context write between
            layers 214.2-214.6 (-9.6 %), BREAK_BATCH / uconfig / RADV's binner off no change; opaque binner off
            73.1 (-13 %). The binner hypothesis is refuted; the context-roll mechanism is not established
      - [x] The PS5's default `PA_SC_BINNER_CNTL_0` is 0x2 (`DISABLE_BINNING_USE_NEW_SC`, Kyty
            `GetRegisterDefaults2`); smoke `20261106-214525-phase5-binner`: opaque -21 %, MAX unchanged, the two
            gains add up
      - [x] Locked `20261106-235329-phase5-binner-1000` (42/42): opaque 84.44 -> 66.56 us with the PS5's binner
            setting (-21.2 %), MAX 237.7 -> 240.4 (+1.1 %)
      - [x] `sdk/PROPOSAL-binner.md` approved and implemented 2026-11-07 (1A, 2A, 3A): the default state writes
            `PA_SC_BINNER_CNTL_0` 0x2; `draw_ib_test` counts it as the PS5's choice, with a control
      - [x] Board 2026-11-07: phase3, phase4-inst / -cubes / -overdraw / -vsab, phase7, phase5-drawregs all PASS;
            every color image bit for bit as before; only `cube-ht`'s raw HTILE depth bytes differ (values judged)
      - [x] The author's `radv-final` (locked) with the binner off, plus the robust MAX rows (`20261107-112115-phase5-final`)
      - [x] Why the roll helped (smokes 20261106-2239..2330, tools/radv-compare/README/max-layer-roll.md "What the context roll really
            does"): holding the CP delays the next frame's IB start, whose GL2 invalidates (kernel + ring) make
            the following MAX layers slower for the rest of the frame; the "regression" is the measurement's
            structure (two frames on one target), not the draw's. With one frame in flight old and new draw
            alike (160-162 us auto)
      - [ ] Open (not established): why a GL2 invalidate slows blended layers for the rest of the frame; why
            the 138 us state needs the two-frame structure (no single-frame sequence reproduces it); why a draw
            clear leaves the frame at 174 against the CP DMA's 162; the one-in-flight frame gap growing with
            the frame; with three in flight the CP entering the next IB late (143 of 299)
      - [x] The Phase 5 MAX rows again with the robust metric (`overdraw --in-flight 1 --layer-ts`, locked),
            for Ariel; a note on what RADV's structure measures
        - [x] 2026-11-07: cases `ariel-od-max1-64-{a,b}` in `radv-final` and `-final-smoke`; `compare.py`
              reads `<csv>.layers.csv` ("per layer, max, one frame in flight", Ariel only); `compare_test.py`
              proves it (known value, a control), the plan's CSV list is 62
        - [x] Smoke `20261107-111024-phase5-final-smoke` (64/64 PASS, auto, not judged): the new row 165.6 / 163.9 us
              per layer; every judged frame 0 px wrong
        - [x] The author's locked run `20261107-112115-phase5-final` (64/64): opaque 66.5 us, MAX slope 241.0 / 241.8, the robust
              row 241.6 / 241.7 (the same rate), draw unchanged; tools/radv-compare/README/binner-off.md "The comparison with the binner off"
  - [ ] Follow-up: a layer with varying colors in `vkwork overdraw` (tiling against DCC's flat-color compression),
        then a proposal for tiled / DCC color targets
  - [ ] Follow-up (not established): why RADV matched is 3.2 % (opaque) and 18 % (MAX) slower per layer on the
        same linear target
