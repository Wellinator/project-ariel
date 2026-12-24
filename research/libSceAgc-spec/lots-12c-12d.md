# libSceAgc specification: lots 12c-1 and 12d (compute COPY_DATA, shader and state functions, fusion, patches)

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## Lot 12c-1, the compute COPY_DATA title C writes first (2026-11-11)

Title C's first compute-queue writers, after its first graphics submission
(`eboot.bin+0x5e60060..`, read from its code): four times, `sceAgcAcbWaitRegMem` on a label then
`sceAgcAcbCopyData(buf, 2, 3, va, 9, 3, 0, 1, 0)`. Its graphics twin just before writes
`sceAgcDcbCopyData(buf, 4, 3, va, 0x12, 3, 0, 1, 0)` after each `CbReleaseMem` / `DcbWaitRegMem`
pair. In both forms the selectors are `COPY_DATA_TIMESTAMP` (9) to `COPY_DATA_TC_L2` (2), a
64-bit item (mesa `src/amd/common/sid.h`): a GPU timestamp written to the same address on each
queue, a clock calibration (reading of the code, not shown by a run past the submission).

- **AcbCopyData**: COPY_DATA, `0xc0044000`, 24 bytes (`agc_size_AcbCopyData`). The console
  (`agcbuild_AcbCopyData_a-c`) writes the Dcb form's words except that `SRC_SEL [3:0] = src &
  0xf` and `DST_SEL [11:8] = dst & 0xf`, with no shift and no `ENGINE_SEL`. AnyPS5 packs it the same
  way (`Command/src/Memory.cpp:29`, `compute` set: the compute engine has no PFP). Cache policies,
  COUNT_SEL, WR_CONFIRM and the stops as in the Dcb form. One helper, `record_copy()` in `agc_cb.c`,
  writes both.
- **Rule 5**: RADV's TOP_OF_PIPE timestamp (`radv_query.c` `radv_write_timestamp` ->
  `ac_emit_cp_copy_data(COPY_DATA_TIMESTAMP, COPY_DATA_DST_MEM, 0, va, WR_CONFIRM | COUNT_SEL)`,
  `ac_cmdbuf_cp.c:237`) is `0xc0044000, 0x00110509, 0, 0, va`. `test_agc_cb` gives the Acb
  writer RADV's destination and confirm and requires those six words; the control writes the
  same arguments with the Dcb form, whose shifted selectors must not match.
- Test: 3 console rows, the RADV words + control, title C's arguments (dw1 `0x06016209`), 2 stops
  with 2 controls, the sibling size. `test_agc_cb` 265 -> 273. Unbound 271 -> 270 (A 190, C 176;
  `unbound23.tsv`).
- Board `20261111-175810-system` (headless `run-c`, PASS, 1 s): the four `AcbCopyData` calls with
  the arguments above; C stops at libSceAgcDriver `sceAgcDriverSubmitAcb`
  (`eboot.bin+0x6888000`), which needs a compute queue in the submission (TODO "12c").

## Lot 12d-1, the shader / state functions JobManager imports (2026-11-11)

Titles A and C import six from their `libSceJobManager.prx` (Sony's code in the dump, level 2),
which reaches each through a wrapper of its own (disassembled at the offsets below; the wrappers'
error codes are JobManager's, the import's own codes are not known, so Ariel stops where they are
missing). **Amended 2026-12-22:** the first three were written again from
`research/clean-room/agc-shader-facts.md`, which has each rule with its source, and the lines
below say what the code does now; the instrumentation pair and the update mapping are F15 to F19
there. Register offsets and fields: mesa `src/amd/registers/gfx10.json`. Ariel:
`system/libs/agc_shader.c`.

- **UpdatePrimState(cx[2], uc[3], primType)** (`Y3ymLfZ1384`; JobManager `+0x9a10` jumps with no
  check): when cx[0] (the stages) has neither GS_EN (bit 5) nor HS_EN (bit 2), cx[1]'s OUTPRIM_TYPE
  takes the output primitive for primType; uc[2]'s PRIM_TYPE takes primType. Both fields are bits 0-5
  and are replaced whole, the other bits kept; either array may be null. The output of a type is
  sceAgcCreatePrimState's, its stops included (F10 and section 2 of that file).
- **GetGsPrimPayload(payload, gs)** (`ICkECTBxrMw`; wrapper `+0x9c10`: no shader `0x8a6c000a`,
  type other than 2 `0x8a6c003c`): 8 when the shader's SPI_SHADER_IDX_FORMAT (context `0x1c2`,
  `0x28708`) has IDX0_EXPORT_FORMAT (bits 0-3) 2, else 0. The pairs are register writes in order, so
  of a repeated register the last one counts (F11; no shader seen repeats it). Stops: no payload, no
  shader, a count without its table.
- **GetGsOversubscription(regs[2], gs, budget, factor)** (`NKIzURsgV7I`; wrapper `+0x9bc0`: no
  array or shader `0x8a6c000a`; a budget below -1 signed, or a factor outside [0, 2.0] (the bound
  is the float at `+0xe04c`; NaN too) `0x8a6c000b`; a type other than 2 `0x8a6c0008`). regs[0]
  GE_PC_ALLOC (uconfig `0x260`; OVERSUB_EN 0, NUM_PC_LINES 1-10), regs[1] SPI_SHADER_PGM_RSRC4_GS
  (SH `0x81`; LATE_ALLOC_GS 16-22). Budget 0: both 0; `0xffffffff`: `0x7ff`, `0x7f0000`. Otherwise a
  target between the occupancy without and with oversubscription, from five context registers
  (VGT_GS_ONCHIP_CNTL GS_PRIMS_PER_SUBGRP, GE_NGG_SUBGRP_CNTL PRIM_AMP_FACTOR,
  GE_MAX_OUTPUT_PER_SUBGROUP, PA_CL_VS_OUT_CNTL bits 21-23, SPI_VS_OUT_CONFIG bit 7 and bits 2-5)
  and GS_W32_EN (stages bit 22). A subgroup takes the waves of the **larger** of its primitive and
  vertex counts, in units of 32, halved for wave64 rounding down, at least 1 (F12). The capacities,
  the arithmetic and what of it is rank 6 only: section 3 of that file. VS_EXPORT_COUNT is bits 1-5
  and holds the count less one, so bits 2-5 give the count in pairs. Stops: no array; a budget with no
  shader, registers or specials; a missing register of the five; GE_MAX_OUTPUT_PER_SUBGROUP 0; a
  factor outside [0, 2.0] (the wrapper lets none through; it keeps the float-to-integer step
  defined).
- **Set / GetShaderInstrumentation** (`RTpj-tIlvZc`, `SwI6QxqwAC0`; JobManager `+0x5b20` jumps to
  the setter, `+0x5b30` returns the getter's bit 0): the value is kept and handed back (OpenAGC
  `:497`, "the compatibility SPRX stores this value verbatim"; AnyPS5 `Misc/src/Debug.cpp:22`).
  Nothing in Ariel reads it.
- **UpdateInterpolantMapping_10000(regs, gs, ps)** (`vieBRwlh1Lw`, the name AnyPS5's from the NID;
  wrapper `+0x99a0`: no array, geometry or pixel shader `0x8a6c000a`, types other than 2 / 1
  `0x8a6c0008`): the create form ("sceAgcCreateInterpolantMapping_10000" in `command-buffer-and-shaders.md`) without the identity tail: only the inputs'
  entries are written, none for a pixel shader without inputs; no pixel shader stops (OpenAGC
  `:1682` `sceAgcUnknownVieBRwlh1Lw`, AnyPS5 `InterpolantMapping.cpp:168`, the same).

- Test (`system/test_agc_shader.c`): UpdatePrimState's whole fields, every type 0 to 23, GS_EN and
  HS_EN leave cx[1]; GetGsPrimPayload's five cases (the repeated register in both orders) and its
  stops; GetGsOversubscription on eight rows worked out by hand (sections 4.2 and 4.3 of that file),
  its stops and factor 2.0 as the control that does not stop; the instrumentation value; the update
  mapping's values, no tail (the create form as the control) and its stop. Controls:
  `AGC_SHADER_MUTATION` 1 to 3, 10, 28 and 31, each failing its named check. Unbound 340 -> 334
  (A 217, C 239) on 2026-11-11.
- Board `20261111-100742-system` (headless `run-a`, PASS): title A runs 45 s with no trap (2095
  buffers, flips per 5 s 114 298 299 81 114 297 297 299 296) and calls none of the six in that
  time (no `[agc] gs oversubscription` line): the JobManager paths that reach them are still to
  be seen. C stops at PlayGo before.

## Lot 12d-2, shader fusion (2026-11-12)

Titles A, B and C import **FuseShaderHalves_0200** (`fd5Bp5tGTgo`) and
**GetFusedShaderSize_0080** (`dolOmWH+huQ`). The only source of what the import does is AnyPS5
6c1efc7 `Misc/src/ShaderFusion.cpp` (no stated source, not measured; OpenAGC 3c7e807 and Kyty
4733b7e have no fusion). GPL-2.0, read only. Ariel's code was written again on 2026-12-22 from
`research/clean-room/av-agc/shader-functions.md` 3.5, whose merge is Ariel's own reading of the fields; this section
says what it does now. Register fields checked in mesa `src/amd/registers/gfx10.json`. Ariel:
`system/libs/agc_shader.c`.

- **The callers** (disassembled, level 2: Sony's code in the dumps). A's and C's
  `libSceJobManager.prx` (`+0x98f0` / `+0x9710`) and B's `eboot.bin` (`+0x16bb940`) wrap the fuse
  call the same way: a null result, front or back is answered `0x8a6c000a` and never reaches the
  import; any other answer than `0x8a6c0008` also clears the result's `user_data` (`+0x8`). The
  size call is wrapped the same way (`+0x98c0` / B `+0x16bb920`, `0x8a6c000a` for a null pointer,
  then a tail jump). A's and C's `eboot.bin` call the fuse import directly once each.
- **The model.** GetFusedShaderSize answers the room the back half's SH registers take
  (`num_sh_registers * 8`, alignment 4; AnyPS5), so the title gives room for registers only and no
  code is joined: the halves stay where `sceAgcCreateShader` left them. The fused header is the back
  half's, of the whole stage's type (geometry 4 + 6 -> 2, hull 5 + 7 -> 3), its SH registers copied
  into the room; the front half's address goes to SPI_SHADER_PGM_LO_ES / _LS (HI keeps its upper
  bits), the back half's stays in PGM_LO_GS / _HS. The front half jumps to the back one through
  `s[6:7]` (section "sceAgcCreateShader" in `command-buffer-and-shaders.md`; what the hardware loads there is not measured on gfx1013).
  AnyPS5's geometry path joins both programs in host memory and relocates the front half's
  embedded constants: an emulator's step, not followed.
- **The merge.** One wave runs both halves, the front one first: its start is the front half's, its
  allocation the larger of the two. VGPRS (RSRC1 0-5) and SHARED_VGPR_CNT (RSRC2 28-31) the larger
  (that shared VGPRs still work when the halves' VGPRS differ is not shown on the board); USER_SGPR
  (RSRC2 1-5) and USER_SGPR_MSB (27) the front half's. Geometry: GS_VGPR_COMP_CNT (RSRC1 29-30) and
  ES_VGPR_COMP_CNT (RSRC2 16-17) the larger, OC_LDS_EN (RSRC2 18) the front half's; the input
  semantics and `code` the front half's. Hull: LS_VGPR_COMP_CNT (RSRC1 28-29) the larger (OC_LDS_EN,
  bit 7 in RSRC2_HS, stays the back half's); `code` the back half's. Both kinds:
  `scratch_size_dw_per_thread` the larger, the user data null (what the titles' wrappers leave after
  the call). Every other bit and register is the back half's, SPI_SHADER_PGM_CHKSUM_HS and RSRC2's
  SCRATCH_EN (bit 0) included.
- **Refusals.** `0x8a6c0008` (GRAPHICS5_ERROR_INVALID_SHADER_HALVES, AnyPS5; the callers test for
  it) for halves other than 4 + 6 or 5 + 7, and for halves that differ in wave size
  (VGT_SHADER_STAGES_EN GS_W32_EN bit 22 for geometry, HS_W32_EN bit 21 for hull, from their
  specials). A hull fusion with no room merges into the back half's own registers (AnyPS5).
- **Stops** (the console's answer is not known): a null result, half or size (the callers never
  pass one); a half without specials; geometry halves with no room; a half without RSRC1 or RSRC2
  of the stage, or a back half without the stage's program LO / HI pair; **a front half with
  SCRATCH_EN set over a back half with it clear** (decided 2026-12-22): the result keeps the back
  half's bit, so the front half would run without scratch, and whether the console sets the bit is
  not known. All are found before anything is written.
- Test (`system/test_agc_shader.c`): geometry and hull pairs worked out by hand from the rules above
  (every merged register, the kept ones, code, semantics, scratch, user data); the four SCRATCH_EN
  combinations and the larger scratch size for both stages; the hull merge in place with no room;
  the wave-size refusal for both stages, with the other stage's bit as the control; wrong types for
  both functions; the size; the stops with controls that do not stop. At the lot (2026-11-12)
  unbound went 253 -> 251 (A 184, B 17, C 172).
- Not run on the board. Title A ran 45 s without reaching JobManager's fusion before
  (`20261111-100742-system`); the first board run that fuses prints
  `[agc] fusion 0: types ... + ... -> ..., ... RSRC1 ..., RSRC2 ..., scratch ... dwords` (the first
  8 fusions; the first 8 refusals print `[agc] fusion refused`). Whether a merged geometry
  wave really starts with PGM_LO/HI_GS in `s[6:7]` stays the open board question (TODO/part3-queue-history-optional.md).

## Lot 12d-3, patches, semaphore memory, SetNop and the packet predicate (2026-11-12)

Titles A and C import eight more (the lot's list in `TODO/part3-title-h-libc-agc.md` named a "SetSemaphoreLabel": there
is none; the eighth is the non-AMM registration). The only source for all of them is AnyPS5
6c1efc7 (`Patch/src/{Jump,Branch,IndirectRegisters,Nop}.cpp`, `Predication/src/Predication.cpp`,
`Misc/src/Semaphore.cpp`; GPL-2.0, read only); OpenAGC 3c7e807 and Kyty 4733b7e have none of
them; no console rows. Ariel: `system/libs/agc_cb.c` (patches, SetNop, predicate),
`system/libs/agc.c` (semaphore memory).

- **The callers** (disassembled, level 2: Sony's code in the dumps; `private/` holds the folders).
  A's `eboot.bin` jumps to JumpPatchSetTarget_0300 as it is (`+0x3a7b90`) and through a wrapper
  (`+0x3a7ba0`: `(cmd, target, size)` becomes `(cmd, 0, target, size)`), and jumps to SetNop
  (`+0x3a7c10`). C's `eboot.bin` has the same two for the jump (`+0x68880d0`, `+0x68880e0`), the
  same pair for BranchPatchSetThenTarget_0300 (`+0x68880c7` behind the `+0x68880c0` wrapper; the
  wrapper is the plain `sceAgcBranchPatchSetThenTarget`'s shape), and jumps to
  SetCxRegIndirectPatchSetNumRegisters (`+0x6888120`) and SetPacketPredication (`+0x6888160`).
  So the plain forms are the `_0300` ones with cache policy 0. Both titles' `libSceJobManager.prx`
  jump to SetAmmSemaphoreMemory (`+0x5b10`; C also to SetSemaphoreMemory, `+0x5b20`) and call
  GetSemaphoreLabel (A `+0xa0bb`, C `+0x9edb`): on any answer but 0 the caller returns null; on 0
  it hands the label to `sceAgcAcbMemSemaphore` (`q4VuU-QsLOE`, still unbound).
- **JumpPatchSetTarget_0300(cmd, cachePolicy, target, size)** (`Ikfdt-rIqCE`): the
  INDIRECT_BUFFER `sceAgcDcbJump` writes (header `0xc0023f00`): dw1-2 the target, dw3 IB_SIZE
  [19:0] and CACHE_POLICY [29:28] (the writer's fields, mesa's GFX11 table); CHAIN and the
  constant `0x0f200000` stay. The policy is taken as a byte (AnyPS5 types it 64-bit; the callers
  hand a 32-bit 0 or pass on what they got).
- **BranchPatchSetThenTarget_0300(cmd, cachePolicy, target, size)** (`7Wa3aeJgeVU`): buffer 1 of
  the COND_INDIRECT_BUFFER `sceAgcCbBranch` writes (header `0xc00c3f00`): dw8-9 the address, dw10
  the size and policy; buffer 2 and the compare stay. AnyPS5's note gives the signature from
  another title's calls (the branch packet first, then 0, the target, which is aligned, and 4).
- **SetCxRegIndirectPatchSetNumRegisters(cmd, n)** (`whb1RL7K4Ss`): dw4 of the
  LOAD_CONTEXT_REG_INDEX `sceAgcDcbSetCxRegistersIndirect` writes is set to n (the AddRegisters
  patch adds to it).
- **SetNop(buf, size)** (`K2mciNVxUCE`): `sceAgcCbNop`'s padding, by the same writer (AnyPS5 sends
  both to one; the header-only NOP `0xffff1000` for 1 dword, else a NOP of that total size with a
  zero body).
- **SetPacketPredication(packet, predication)** (`w6Dj1VJt5qY`): header bit 0, PREDICATE (mesa
  `sid.h` `PKT3_PREDICATE`), set or cleared; the CP then runs the packet only when the last
  SET_PREDICATION passed. The submission sends such packets on as they are; Ariel's own flip and
  rendering-wait NOPs act on the CPU, which does not follow SET_PREDICATION, so a predicated one
  stops the walk (`agc_submit.c`).
- **SetRangePredication(begin, end, predication)** (`n8vgpaQg6dA`, title E, added 2026-12-07;
  the name confirmed by the NID's hash): PREDICATE on every type-3 header of `[begin, end)`, then
  0. Title E's executable takes the DCB's write pointer before and after one draw, marks the range
  with 1 and sets `sceAgcDcbSetPredication(1, 0, 1, 0)`; it ignores the answer. The walk, where a
  dump's stand-in (title D's `fakelib/libSceAgc.sprx`, export `+0xcfc0`, a static read of 2026-12-07 that the
  review did not repeat; the AnyPS5 half it checked) and
  AnyPS5 (`Predication.cpp:20`) agree: bit 0 set to the predication, other bits kept; the next
  header count + 2 dwords on (count bits 29:16, mesa `sid.h`); the one-dword NOP (`h & 0x3fffff00
  == 0x3fff1000`) skipped by one and left unmarked; an empty range changes nothing. Stops where
  they differ or no source gives the console's answer: a predication past 1 (the stand-in clears
  the bit, AnyPS5 refuses), a null bound, begin past end, a type-2 word (stand-in: a counted
  packet; AnyPS5: one dword), a type-0/1 header, a packet past the end (AnyPS5 refuses). A
  predicated Ariel flip or rendering-wait NOP inside the range stops the submission walk, as for
  SetPacketPredication. `test_agc_cb` "range", control `test_agc_cb_m1` (the one-dword NOP
  marked).
- **The semaphore memory** (`OQTgEXyihvA` Amm, `v3G+IipShZs`, `hFQ9pUxoLQ4` label). AnyPS5's
  note (`docs/dev/debt/libSceAgc.md`) says its checks, codes and clearing are the firmware's
  (read from it, not measured). In order: memory already registered, by either call,
  `0x8a6c0048`; a size not a multiple of `0x4000` `0x8a6c0002`; for the non-AMM call a size past
  1 GiB `0x8a6c000b`; memory off a `0x4000` boundary `0x8a6c0002`. Then the range is cleared and
  kept; a size of 0 keeps nothing. A label is 32 bytes into the range: nothing registered
  `0x8a6c0049` (whatever the output pointer), an index past the range `0x8a6c000b`. **Not done**,
  per the same note: the libkernel check of the range (`qSleeVC6lwI`, an ioctl the AMM call always
  makes and the other only for memory from 8 TiB up to 15 TiB) and the
  `sceAgcDriverPassInfoDownward` that tells the driver. Their refusals are not known, so Ariel takes
  a range the console might refuse (a deviation, `docs/PS5-ALIGNMENT.md`); nothing reads the
  memory before `sceAgcAcbMemSemaphore`, which is not bound. Each registration prints
  `[agc] sceAgc...SemaphoreMemory(<memory>, <size>) -> <answer>`.
- **Stops** (AnyPS5 throws; the console's answer is not known): a patch on any packet but its
  writer's (whole header; for the count patch dw3 `0x80000000` and a count within 14 bits too); a
  null or unaligned target, a size past 20 bits, a cache policy past 3; a count past 14 bits; a NOP
  size of 0 or past `0x4001`; a predication past 1, a null packet, a header not of type 3, and the
  header-only NOP (no length; AnyPS5 sets the bit on it); a null memory with a size, a range that
  wraps, a label into a null pointer (the firmware faults, per the note).
- Test: `system/test_agc_cb.c` "lot 12d-3" (314 checks with the others): the jump patch's words
  with CHAIN and the constant bits kept, the plain form's policy 0, the patched packet equal to
  `sceAgcDcbJump` with the same arguments (a changed policy as the control); the branch patch
  touching buffer 1 only, equal to `sceAgcCbBranch` with that buffer (one changed word as the
  control); the count set, not added; SetNop's words equal to `sceAgcCbNop`'s; the predicate set
  and cleared; 20 stops and controls. `system/test_agc.c` (92): the codes in the firmware's order
  (three order checks), the empty registration, exactly the range cleared, five labels, the
  last index and the one past it, a second registration refused by either call before any other
  check, three stops. `system/test_agc_submit.c` (136): a predicated flip stops the walk (the
  unpredicated buffer is the control). Unbound 251 -> 243 (A 180, C 165).
- Board `20261112-123832-system` (headless, PASS): title A runs 45 s with no trap (2116 buffers,
  2115 flips) and calls none of the eight, nor lot 12d-2's fusion (no `[agc] fused halves` or
  semaphore line); B runs 45 s and 90 s with no trap; title H's preamble prints `[agcdriver] the
  internal defaults of version 8: 4 context registers after the preamble` (queue F2). Which of A's
  paths reach JobManager's semaphores and fusion is still to be seen.

## Lot 12e, title D's 22 Dcb GetSize functions (2026-11-23)

Title D imports 22 `sceAgcDcb*GetSize` functions Ariel did not bind. Code: `agc_cb.c`, "Lot 12e",
after the WaitOnAddress sizes; test: `test_agc_cb`, `test_lot12e`, with a control that changes one
console size and must see one mismatch.

- **Console sizes** (prosper 3ea5cb9 `agc.golden.tsv`, row `agc_size_Dcb<name>`, no argument;
  level 3): 4 bytes per dword of the packet, the thread-trace frame included where the function
  writes one (the three multi draws). Ariel's answers are in `agc_cb.c`, "Lot 12e".
- **Title D's stand-in libSceAgc (read only, disassembled, not loaded)**: the same 22 numbers. Two
  read their argument: BeginOcclusionQuery (type 0: 16, type 1: 0x120, any other: 0) and
  ContextStateOp (operation 0: 20, 1 and 2: 108, 3: 128, past 3: 0), which AnyPS5 6c1efc7 also
  answers (`DcbDraw/src/Stats.cpp:24`, `DcbState/src/ContextState.cpp:15`, 64-bit return); the
  values past argument 0 are level 2, not measured. The three multi draws are computed there as
  2X + 10 (indirect) and 2X + 9 (instanced) dwords, X from a call to the import NID `VhLnEiTuuWo`
  (not resolved); the console's answers give X = 3, and Ariel answers the console's constants.
- **Sibling writers**: 10 of the 11 Ariel has move the cursor by exactly their size (CondExec,
  DrawIndex, DrawIndexIndirect, DrawIndexIndirectMulti, DrawIndirectMulti, DrawIndexMultiInstanced,
  DrawIndexOffset, SetIndexBuffer, SetIndexCount, SetIndexSize and `_0600`). Not
  `sceAgcDcbContextStateOp_0100`: it takes only operation 1 and writes 20 bytes where the size is
  108 (the known gap of the `_0100` form, `context-state-op-and-board.md`; it waits for
  `sdk/PROPOSAL-context-state.md`).


## Lot 12f, four patches title D imports (2026-11-23)

Title D imports four patches whose siblings lot 12d-3 bound: BranchPatchSetElseTarget_0300
(`rP5xLdOf26k`), BranchPatchSetCompareAddress (`GXBlM-ekzrI`), SetShRegIndirectPatchSetNumRegisters
(`nCUgItdN2ms`) and SetUcRegIndirectPatchSetNumRegisters (`fRG-JOH5+sI`). Code: `agc_cb.c`,
"Lot 12f", after BranchPatchSetThenTarget_0300; test: `test_agc_cb`, `test_lot12f`.

- **Sources.** AnyPS5 6c1efc7 `Patch/src/Branch.cpp` (else target at dw11, compare address at
  dw2-3) and `Patch/src/IndirectRegisters.cpp` (`SetIndirectCount` with opcodes 0x63 / 0x64). Title
  D's stand-in libSceAgc (read only, disassembled, not loaded; level 4): the else patch writes dw11
  `(dw11 & 3) | (address & ~3)`, dw12 the high half, dw13 `(dw13 & 0xcff00000) | size [19:0] |
  (policy & 3) << 28`, the same code as its then patch at dw8-10; the compare patch writes dw2
  `(dw2 & 7) | (address & ~7)` and dw3 the high half; the two count patches are its Cx patch's code
  with opcode 0x63 / 0x64, dw4 `[13:0]`. Every patch checks only the opcode byte. No console rows.
- **The words.** As both sources write them. The compare address loses its low three bits, as the
  console's writer does (`agcbuild_CbBranch_a`, level 3); neither the writer nor the stand-in
  refuses an address, null included, so Ariel takes any (AnyPS5 refuses one not 8-byte aligned).
- **Not followed: the stand-in's refusals.** On a packet that is not the writer's, the stand-in
  answers `0x8a6c000c` and writes nothing; it masks a size, policy or count out of range where
  AnyPS5 throws. The console's own answer is not known, so Ariel stops by name, as lot 12d-3's
  siblings (the whole header checked; a null or unaligned target, a size past 20 bits, a policy past
  3, a count past 14 bits). Open: whether the patches answer `0x8a6c000c` (the stand-in is a
  third-party module; the same question holds for the lot 12d-3 patches). A null else target stops too, although the
  console's writer took a null buffer 1 (`agcbuild_CbBranch` rows) and the stand-in refuses none:
  kept as the 12d-3 then patch; to revisit if title D patches a null target. Title D's call sites
  for the four were not read (arguments from the stand-in's code only).
- Test: the else patch touches dw11-13 only and equals `sceAgcCbBranch` with that buffer 2 (a
  changed policy as the control); the compare patch touches dw2-3 only and equals the writer with
  that address (another address as the control); both count patches set dw4, keep the header and
  dw3; 17 stops and controls, among them an unaligned and a null compare address that do not stop.
  `test_agc_cb` 399 -> 434. Title D's unbound count: 91 -> 87. Not rerun: title D (the board is
  hung, waiting for the author).

## Lot 12g, seven patches with writers in Ariel (2026-11-24)

Title D imports seven more patches on packets Ariel already writes: CondExecPatchSetCommandAddress
(`YWTKOju587o`), CondExecPatchSetEnd (`ORWsxIbk4TE`), their Async twins (`3ZWa3AoyWZQ`,
`k-JpyR2dYAM`), RewindPatchSetRewindState (`ziVA3whp3p4`), its Async twin (`eWaWyFegzgQ`) and
DmaDataPatchSetSrcAddressOrOffsetOrImmediate (`cdDRpqcFGbU`); each NID recomputed from its name.
Code: `agc_cb.c`, "Lot 12g", after lot 12f; test: `test_agc_cb`, `test_lot12g`.

- **Sources.** AnyPS5 6c1efc7 `Patch/src/CondExec.cpp`, `Rewind.cpp`, `Dma.cpp:19`. Title D's
  stand-in libSceAgc (read only, disassembled, not loaded; level 4), code at module +0xce00..0xcf5a
  and +0xd0e0: each checks only the opcode byte (0x22, 0x59, 0x50) and answers `0x8a6c000c` on
  another. The address patch writes dw1 `(dw1 & 3) | (address & ~3)` and dw2 the high half; the end
  patch writes dw4 `[13:0]` = ((32-bit byte difference buffer - cmd) / 4 - 5) & 0x3fff, the dw4's
  other bits and dw3 kept; the rewind patch writes dw1 `(dw1 & 0x7fffffff) | (state & 1) << 31`; the
  source patch writes the quadword at dw2-3. The Async forms are the same code. AnyPS5 writes the
  same words; it refuses a null or unaligned address or end, a count past 0x3fff, a state past 1, and
  stores the rewind word with release order.
- **The words.** As both sources write them. The command address takes any value, null included, as
  the writer (`agcbuild_DcbCondExec_a`, level 3) and the stand-in do, the rule of the 12f compare
  patch. The rewind word keeps dw1[30:0] (the stand-in; the writer leaves them 0, so AnyPS5's whole
  store gives the same word) and is stored with release order (AnyPS5): the CP waits at a REWIND
  until VALID is set, and the CPU's earlier writes must be seen first.
- **Not followed: the stand-in's masking.** As lot 12f, Ariel checks the whole header the writer
  wrote (0xc0032200 for both COND_EXEC writers, 0xc0005900 for both REWIND writers, DMA_DATA's 7
  dwords) and stops by name on another packet, an end before the packet's end or unaligned, a count
  past 14 bits (a masked count would skip the wrong dwords), a state past 1. Open, as 12f: whether
  the console answers `0x8a6c000c`. Title D's call sites for the seven were not read.
- Test: each patch equals its writer with the new value (another value as the control) and touches
  only its words; dw1[1:0] and dw4's high bits kept; the Async pair on the Acb writers' packets;
  22 stops and controls, among them a null and an unaligned command address that do not stop.
  `test_agc_cb` 494 checks. Title D's unbound count by NID against `nid_table.c`: 88 -> 81 (libSceAgc 36 -> 29; lot 12f wrote 87, another count). Not
  rerun: title D (offline session).

## Lot 12h, ten patches and SetIndexIndirectArgs (2026-12-02)

Title D imports ten more patches on packets Ariel writes and one writer: WriteDataPatchSetDst
(`tmy-+rBpspY`), WriteDataPatchSetCachePolicy (`eAy8eGNsCuU`), their Async twins (`EJBA4dbmvfg`,
`y5K5tPktiL8`), AsyncWriteDataPatchSetAddressOrOffset (`d4NZIlguzv0`), WaitRegMemPatchReference
(`7nOoijNPvEU`), WaitRegMemPatchCompareFunction (`n485EBnIWmk`), QueueEndOfPipeActionPatchGcrCntl
(`J8YCgfKAMQs`), QueueEndOfPipeActionPatchData (`MlEw1feXcjg`), QueueEndOfPipeActionPatchType
(`T9fjQIINoeE`) and DcbSetIndexIndirectArgs (`0o3VDdtA6nM`); each NID recomputed from its name
(`tools/ps5scan` nid()). Code: `agc_cb.c`, "Lot 12h", after lot 12g; test: `test_agc_cb`,
`test_lot12h` and three console rows in `check_batch1a`.

- **Sources.** AnyPS5 6c1efc7 `Patch/src/WaitRegMem.cpp:25-97` (the WRITE_DATA and wait patches),
  `Patch/src/QueueEndOfPipeAction.cpp:33-58`, `DcbDraw/src/IndexBuffer.cpp:45`. Title D's stand-in
  libSceAgc (read only, disassembled, not loaded; level 4): the patches at module +0xd1b0..0xd58f,
  its `sceAgcCbReleaseMem` at +0x2700, its SetIndexIndirectArgs at +0x7320. prosper's rows
  `agcbuild_DcbSetIndexIndirectArgs_a-c` (level 3); no row covers a patch. Field positions: mesa
  26.2.6 `src/amd/packets/pm4_it_opcodes_gfx11.h` (IT_INDEX_ATTRIBUTES_INDIRECT 0x91) and
  `cp_pm4_table_data_gfx11.json`.
- **The words where the sources agree.** WRITE_DATA dw1: ENGINE_SEL bit 30 = dst bit 0 and DST_SEL
  [11:8] = dst bits 1-4 (Dcb), DST_SEL = dst (Async), CACHE_POLICY [26:25]; the Async address patch
  dw2-3 as its Dcb sibling. The wait (inside the tag frame): dw4 = the 32-bit reference, the 64-bit
  wait's dw5 kept; dw1 [2:0] = the compare function. RELEASE_MEM: dw1 GCR_CNTL [23:12]; dw1
  EVENT_TYPE [5:0] with EVENT_INDEX [11:8] 6 from action 0x2f and 5 below; dw5-6 the data. Each
  equals what Ariel's writer writes with that value (tested).
- **Not followed: the stand-in's checks and masking.** As lots 12f and 12g: the stand-in checks the
  opcode byte only (0x37, 0x49, and 0x79 then 0x3c / 0x93 for the wait), answers `0x8a6c000c` on
  another packet, and masks a value out of range where AnyPS5 throws. Ariel checks the whole header
  its writer wrote (WRITE_DATA type 3, opcode 0x37, header bits 0-7 clear, COUNT 3..0x3fff; the
  whole wait frame, as `sceAgcWaitRegMemPatchAddress`, whose check is now shared; RELEASE_MEM
  0xc0064900) and stops by name on a dst past 5 bits, a policy past 3, a GCR past 12 bits, an
  action past 6 bits, an unaligned Async address (as the writer).
- **Stops where the sources, or Ariel's writer, differ.**
  - Dst: Ariel takes only the destinations its writers take (DST_SEL 2 or 5); others stop. The
    stand-in's Dcb patch also clears dw1 bit 31, which AnyPS5 keeps and Ariel's writer never sets:
    a dw1 with bit 31 set stops.
  - Compare function: both sources mask the byte to 3 bits; Ariel stops past 6, as its writer (7
    is reserved; a masked value would wait on another function).
  - GCR control with GL2_INV and not GL2_WB (`(gcr & 0x300) == 0x100`): AnyPS5's patch adds GL2_WB
    (0x200), as AnyPS5's writer (`Cb/src/Sync.cpp:51`) and the stand-in's writer (+0x2721) do; the
    stand-in's patch writes the value as it is, as Ariel's writer does. That case stops.
  - Action 0x31-0x3f: both sources (patches and writers, `Cb/src/Sync.cpp:54`, stand-in +0x2738)
    give EVENT_INDEX 6 to every action from 0x2f; Ariel's writer gives 6 only to CS_DONE 0x2f and
    PS_DONE 0x30 (mesa `ac_emit_cp_release_mem`). The patch stops there, so a patched packet stays
    one Ariel's writer could write.
  - Data: the stand-in writes nothing (and answers 0) when INT_SEL is 4 or DATA_SEL is 5 (GDS,
    dw5-6 hold the GDS offset and size), where AnyPS5 writes the data; AnyPS5 throws on data past
    32 bits with DATA_SEL 1, where the stand-in writes it. All three stop.
- **SetIndexIndirectArgs, the console's words.** Header 0xc0029100, dw1 the address with its low four
  bits cleared (the rows prove bits 0-1 only; bits 2-3 from mesa's attribute_base_lo [31:4] and the
  stand-in's `& 0xfffffff0`), dw2 its high half, dw3 the index's low 16 bits: mesa's GFX11 fields
  (indirect_mode [0] left 0, attribute_base_lo [31:4], attribute_index [15:0]). The stand-in writes
  the same words. Nothing is refused, as the console (AnyPS5 refuses an unaligned address and an
  index past 16 bits). Open: mesa has the packet only in its GFX11 and GFX12 tables, so whether
  gfx1013's CP takes it is not known (a board test, when the submission takes it; the same open
  point as DrawIndexMultiInstanced).
- **Open (Ariel's writer, older than this lot).** `sceAgcCbReleaseMem` differs from both sources'
  writers on the two cases above (GL2_INV alone, actions 0x31-0x3f); no console row covers either
  (the rows' GCR values 0x222, 2 and 0x444, actions 0x11, 1, 0x22). Not changed here. Open, as
  12f: whether the console's patches answer `0x8a6c000c` on a foreign packet. Title D's call sites
  for the eleven were not read.
- Test: each patch equals its writer with the new value (another value as the control) and touches
  only its words (a bit mask of the changed dwords); the 64-bit wait keeps the reference's high
  half; the Async forms on the Acb writers' packets; 42 stops and controls. The writer: rows a-c word
  for word (the table's control flips a word). Title D's unbound count by NID against `nid_table.c`:
  60 -> 49 (libSceAgc 29 -> 18; other tracks' landings took the count from lot 12g's 81 to 60). Not
  rerun: title D (offline session).
