# libSceAgc clean-room specification: the internal contract and the tests

Part of the [libSceAgc clean-room specification](../av-agc.md) (index; the section numbers are the
whole specification's).

## 5. Internal contract

Symbols bound in `nid_table.c` (names and NIDs unchanged): `sceAgcCreateInterpolantMapping_10000`
`dbOlWdppb4o`, `sceAgcUpdateInterpolantMapping_10000` `vieBRwlh1Lw`,
`sceAgcCreateInterpolantMapping_0100` `HV4j+E0MBHE`, `sceAgcLinkShaders` `MqAdbRMdNz4`,
`sceAgcFuseShaderHalves_0200` `fd5Bp5tGTgo`, `sceAgcGetFusedShaderSize_0080` `dolOmWH+huQ`,
`sceAgcDcbWaitRegMem` `VmW0Tdpy420`, `sceAgcAcbWaitRegMem` `htn36gPnBk4`, `sceAgcDcbDmaData`
`WmAc2MEj6Io`, `sceAgcAcbDmaData` `-RnpfpxIhec`, `sceAgcDcbCopyData` `1rZSWUv1IRc`,
`sceAgcAcbCopyData` `qzMN2XKGA4k` (and the kept `sceAgcCreateShader`, `sceAgcGetGsOversubscription`).

Callers of the cut writers with these signatures: `system/cq_probe.c`, `cq_probe_cb.h`,
`label_vis_probe.c`, `vm_unmap_probe.c`, `test_agc_cb.c`, `test_agc_submit.c`, `test_agc_shader.c`.

Exported helpers: `ariel_agc_oversub_values(onchip, ngg, vs_out, pa_out, max_out, stages, budget,
factor, ..., out[2])` is kept (used by `sceAgcGetGsOversubscription` and `test_agc_shader`); with N4
its ninth parameter (the form selector) goes, and the test's prototype with it.
`ariel_agc_oversub_differ` and `ariel_agc_fused_shared_vgprs` are removed (only `test_agc_shader`
used them; tests read the fused count from the import's output). Unchanged:
`ariel_agc_shader_count`, `ariel_agc_prim_hull_differ`, `ariel_agc_prim_state_report`
(`loader/ariel_run.c`), `ariel_agc_vert_grp_rewrites`.

The wait frame is read back by kept code, so its shape is a contract:
- the patch functions' frame checker (`agc_cb.c`, used by `sceAgcWaitRegMemPatchAddress`,
  `...PatchReference`, `...PatchCompareFunction`): dword 0 `0xc0027904` or `0xc0027900`, dword 1
  `0x342`, dword 2's high half `0xc801` (32-bit) or `0xc802` (64-bit), the wait at dword 4 with
  header PM4_PKT3(0x3c, 5) or PM4_PKT3(0x93, 7), the closing tag right after the wait (`0xc0017900`
  with dword 0's low byte, `0x342`, `0xc8000000`); reference low at wait dword 4, compare in wait
  dword 1 bits 0-2, address at wait dwords 2-3 and in the tag;
- `agc_submit.c`'s parser: WAIT_REG_MEM 7 dwords, WAIT_REG_MEM64 9 dwords; dword 1 fields as in 3.6;
  reference and mask at dwords 4 / 5 (64-bit: 4-5 / 6-7); ENGINE_SEL bit 8 refused on the compute
  queue. COPY_DATA and DMA_DATA are parsed with the field positions of 3.7-3.8
  (`ariel_agc_submit_check_copies` in `agc_private.h`);
- `sceAgcDmaDataPatchSetDstAddressOrOffset` / `...SrcAddressOrOffsetOrImmediate` require dword 0
  `PM4_PKT3(0x50, 5)`; the GetSize functions answer 0x1c, 0x18, 56 / 64, which each writer must
  advance (the "sibling" checks of `test_agc_cb`).

## 6. Tests

`system/test_agc_cb.c` (audited clean): stands as the requirement, including the console rows
(WaitRegMem row b, CopyData a-c, DmaData a-c, Acb rows, title C's arguments, RADV's timestamp,
the sibling sizes, the patches on the writers' frames). Since 2026-12-22 the console rows are local
(`private/prosper-rows/`), not in the repository; the other checks stand. Checks that change only if section 7 is
decided away from today: N7, N8, N11 (N6's recommendation changes none). Each changed check keeps a
control seen failing on a mutant.

`system/test_agc_shader.c`:
- Stand (Ariel's own cases or facts): CreateShader, the prim-state tests other than the block
  below, the vert-group rule, UpdatePrimState, GetGsPrimPayload, the oversubscription stops, budget
  0 / `~0` and OpenAGC's vector (the last row of the oversubscription table); the interpolant
  tests on OpenAGC's four vectors (`in1` / `want1`, Apache-2.0 test data), the split-default case,
  the identity cases, the stops and the update form's cases; the LinkShaders cases; the fusion
  refusals (types, wave sizes with the other stage's bit as control), the fused size (56, align 4)
  and the stop cases with their controls.
- Rewritten from this spec (copied data or values worked out from the removed code):
  - the oversubscription table's first ten rows (AnyPS5's own vectors and expected values) and
    every check of the second form or of the difference counter: new vectors worked out by hand
    from 3.2 (wave32 and wave64, the "0 or 1, one more" case, both GE_PC_ALLOC branches), each
    with a control;
  - the interpolant block `in2` / `out2` / `want2` (AnyPS5's test vectors): new inputs of the
    test writer's own, expected words worked out from 3.3, covering high-only, low-only, both,
    flat, custom and unmatched inputs;
  - the `_0100` case (`0x02480127`): re-derive from 3.3 (same word) plus one input of the writer's
    own; the `_10000` form stays the control;
  - the prim-state block "AnyPS5's own vectors" (GE_CNTL `0x123`, GE_USER_VGPR_EN 7, primType 7, then
    HS_EN / 4, from AnyPS5's tests): replace with a vector of the writer's own checking the same
    rules;
  - the fused shared-VGPR vectors (4 checks of the removed helper) and the geometry / hull fusion
    pairs' expected registers: re-derive from 3.5 and N2 / N3 / N5 as decided, each with a control.

Build and run `make -C system test_agc_shader test_agc_cb test_agc_submit`; the full check before landing.
