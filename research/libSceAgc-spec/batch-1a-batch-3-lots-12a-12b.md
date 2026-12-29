# libSceAgc specification: batch 1a, batch 3 (title H), lots 12a and 12b

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## Batch 1a (the lib cycle, 2026-11-09)

The 37 libSceAgc functions title B imports that nothing supplied (`research/import-coverage/status.md`);
35 written, 2 left out. Code: `agc_cb.c` (end of file), `agc.c`, `agc_shader.c`; each function's
comment has its sources and every decision.

- **Console words** (prosper `agcbuild.golden.tsv`, rows `agcbuild_<name>_a-c`, level 3 for the
  register arguments; the stack arguments the rows left undefined are AnyPS5's packing, level 2):
  `AcbAcquireMem` (not the Dcb form with engine 1, as AnyPS5 has it: dw1 0, plain 256-byte
  rounding, poll clamped to 0xffff), `AcbDmaData`, `DcbDmaData` (DMA_DATA, every selector masked
  to its field), `AcbEventWrite`, `AcbWaitRegMem` (the Dcb frame with tag headers `0xc0027900` /
  `0xc0017900`; a size past 1 answers null), `DcbCondExec`, `DcbDispatchIndirect`,
  `DcbDrawIndirect`, `DcbDrawIndexIndirect`, `DcbDrawIndirectMulti`, `DcbDrawIndexIndirectMulti`,
  `DcbDrawIndexMultiInstanced` (the three in the thread-trace frame, tags `0xc6000008/5/6`),
  `DcbDrawIndexOffset`, `DcbJump` (INDIRECT_BUFFER with the console's constant `0x0f200000`),
  `DcbSetBaseIndirectArgs` (a type past 1 stops: the console ORs it into the header),
  `DcbSetIndexBuffer`, `DcbSetIndexCount`, `DcbSetPredication`, `DcbStallCommandBufferParser`,
  `DcbContextStateOp_0100` (the plain form's operation 1: CONTEXT_CONTROL `0 0x80018001` and
  CLEAR_STATE `1`; other operations stop. Since 2026-11-23 the `_0100` form is known to write
  more: "sceAgcDcbContextStateOp_0100, the four operations" in `context-state-op-and-board.md`).
- **Found in the rows, not in AnyPS5**: the indexed indirect draw's start-index location (modifier
  bit 1: dw2 bits 16-31 = base + bits 14-18, dw3 bit 28; rows a and b), put in the multi form's
  dw5 / control by analogy (not measured).
- **Console sizes** (`agc_size_*` rows): `CbDispatchGetSize` 20, `CbNopGetSize` 4n,
  `CbSetShRegisterRangeDirectGetSize` 8 + 4n; `CbSetShRegistersDirect` writes one SET_SH_REG per
  pair (12 bytes each, the console's size).
- **AnyPS5 only** (level 2, not measured): `AcbWriteData` (DST_SEL = dst, no engine bit),
  `DmaDataPatchSetDstAddressOrOffset`, the six `Set{Cx,Sh,Uc}RegIndirectPatch{AddRegisters,
  SetAddress}`, `CreateInterpolantMapping_0100` (every f16 input in the low-half form, the low
  default), `DebugRaiseException` (logged, 0), `GetDefaultCxStateFlat` (512 dwords; Ariel takes
  the context bank of the init version's table, AnyPS5 every bank of version 8).
- **Unsure on gfx1013**: opcode `0x3a` (mesa knows it only as GFX6's MPEG_INDEX), the jump's VMID
  bits (mesa chains with VALID, bit 23), CLEAR_STATE's body 1. None of these packets is taken by
  the submission yet (`agc_submit.c` refuses an opcode it does not check): each is a board test
  when the submission learns it.
- **Left out of this batch**: `sceAgcFuseShaderHalves_0200` and `sceAgcGetFusedShaderSize_0080`,
  written later in lot 12d-2 (`lots-12c-12d.md`, "Lot 12d-2, shader fusion").
- Test: `test_agc_cb.c` (215 checks with the others: every row above word for word, a control
  that flips one word, the stops and their controls, the patches), `test_agc_shader.c` (the
  `_0100` value and the `_10000` control), `test_agc.c` (the flat state; the control: the SH
  bank's 0x080 is not taken). Coverage of title B: libSceAgc unbound 37 -> 2.

## Batch 3, title H (2026-11-09)

Title H (an open-source homebrew with its own GL driver over AGC, `research/import-coverage/status.md`)
imports four libSceAgc functions nothing supplied. Code: `agc.c`, `agc_cb.c`, `agc_shader.c`.

### sceAgcInit

- NID `kW3GLb7QfPg`. Signature: `int sceAgcInit(uint32_t version)`, one argument (OpenAGC
  `game_compat.c:588-614`, read from the FW 5.50 and 11.60 library: the wrapper moves EDI, the
  version, to ESI and calls the common initializer with its own state in EDI; AnyPS5
  `DcbState/src/Init.cpp:12`).
- **Title H** calls `sceAgcInit(8)` at `eboot.bin+0x27177f` and `+0x275f5d` and takes anything
  but 0 as a failure of its GL start-up.
- Answers: OpenAGC 0 up to version 12 and `0x80890001` above; AnyPS5 0 for every version. AnyPS5's
  note (`libSceAgc.md:11`) records a console probe on 13.60 answering `0x8a6c0004` for scalar
  versions 2-13: it contradicts both references and title H's expectation (open; no other
  source). Ariel records the version and answers 0; `sceAgcInit_0090` shares the record.

### sceAgcGetRegisterDefaults

- NID `Wi82ArQtAwg`. Signature: `void *sceAgcGetRegisterDefaults(void)`.
- Which table: AnyPS5 (`Misc/src/RegisterDefaults.cpp:12`, note `libSceAgc.md:10`) hands out the
  system software's table, measured by a third party (ps5-vulkan: 137 groups over 84 context
  slots on 12.02 and 13.x, version 11's shape), with the type table as 8-byte `{key, slot << 2 |
  bank}` pairs, the layout that homebrew reads. OpenAGC hands out the table of the version
  `sceAgcInit` got (`game_compat.c:775`), not measured. Ariel takes the measured shape: version
  11's public table, 8-byte entries, a table of its own, the same pointer on every call. Since
  2026-12-22 its values are the clean-room data of `sceAgcGetRegisterDefaults2(13)`: Kyty's, Linux's
  and Mesa's, entry by entry with the source (`research/clean-room/agc-defaults.tsv`, the rules in
  `research/clean-room/agc-defaults.md`).
- **What title H reads** (`eboot.bin+0x2725d6`): `bank[0]`, the u32 at `0x20` (the context bank's
  register count), then `eboot.bin+0x274310` walks `bank[0][0]` for that many `{offset, value}`
  pairs looking for the colour-target registers (`0x318` and up). The walk needs the counts and
  the contiguous banks of the layout above; with Ariel's earlier table (counts 0) it would read
nothing. Version 11's register counts are in `research/clean-room/agc-defaults.md`.

### sceAgcDcbSetIndexSize

- NID `GIIW2J37e70`. `uint32_t *f(buf, u8 indexSize, u8 cachePolicy)`: the form the console rows
  of `sceAgcDcbSetIndexSize_0600` above were written by (prosper `agcbuild_DcbSetIndexSize_a-c`),
  so the same three dwords; one writer behind both forms.

### sceAgcLinkShaders

- NID `MqAdbRMdNz4`. Signature: `int f(ShaderRegister context[34], ShaderRegister primitive[3],
  const void *reserved, const Shader *vertex, const Shader *pixel, u32 primitiveType)` (AnyPS5
  `Shader/src/LinkShaders.cpp:12-41`, the only source, level 2: OpenAGC, Kyty and prosper have
  none).
- Behaviour (AnyPS5): `sceAgcCreatePrimState(context, primitive, no hull shader, vertex,
  primitiveType)` fills `context[0-1]` and `primitive[0-2]`, then
  `sceAgcCreateInterpolantMapping_0100(context + 2, vertex, pixel)` the 32 registers
  `context[2-33]`; the arrays are written only when both succeed. Refused with
  `GRAPHICS5_ERROR_INVALID_SHADER_PROGRAM` (`0x8a6c0005`, `ShaderConstants.hpp:39`), nothing
  written: a null array, a reserved pointer, no vertex shader or one not of type 2 (GS), outputs
  counted with no table, a pixel shader not of type 1 (PS), more than 32 inputs or inputs counted
  with no table. A null pixel shader is accepted (the identity mapping). AnyPS5's own driver step
  after it (`AgcDriverResolveGraphicsAbi`) is its emulator's, not taken.
- **Title H** (`eboot.bin+0x2724c5`): its vertex shader (type 2, 0 in / 1 out) and pixel shader
  (type 1), primitive type 5, the arrays in its own memory; it hands them to
  `sceAgcDcbSet{Cx,Uc}RegistersIndirect` after its register defaults.

### Test and board

- `test_agc.c` (54 checks): `sceAgcInit(8)` 0 and recorded; the legacy table its own, 137 groups,
  every one by its key through 8-byte entries, H's walk of bank 0 (488 registers, every group in
  slot order, `CB_COLOR_CONTROL` in it); the counts of the version 11 table; controls: the 12-byte
  stride on the legacy table misses groups, version 10's groups against version 11's
  bank 0 mismatch. `test_agc_cb.c` (217): the plain form against the console rows (the control
  flips a word of it). `test_agc_shader.c` (72): the link's 34 and 3 pairs, the identity tail,
  nothing past them; four refusals and a check that they wrote nothing.
- Board `20261109-213014-system` (run-h, its `/data` fresh): `sceAgcInit(8)`, two shaders created,
  `sceAgcLinkShaders` 0, the video-out port and two 3840 x 2160 buffers, the register defaults,
  101 context registers built from them (`0x318` = the colour target), a draw submitted and done
  on the GPU in 156 us; then title H goes on to its network (`sceHttpInit`, class B).

## Lot 12a, the GetSize functions (2026-11-10)

Titles A and C (their `eboot.bin`, `libSceJobManager.prx`, `libSceFontGsm.prx`) import 40
`*GetSize` functions nothing supplied: the bytes the sibling writer puts in a command buffer, asked
before writing to reserve room. Code: `agc_cb.c`, after `sceAgcCbSetShRegisterRangeDirectGetSize`.

- **Console sizes** (prosper `agc.golden.tsv`, row `agc_size_<name>` with the argument 0 and, for
  eight of them, `agc_size_<name>_n4` with 4; level 3): 4 bytes per dword of the packet, the
  thread-trace frame included where the function writes one (WaitOnAddress). A register range or a
  WRITE_DATA grows by one dword per value, Set{Sh,Uc}RegistersDirect is one 3-dword packet per
  register, and Set{Cx,Sh,Uc}RegistersIndirect is one LOAD_*_REG_INDEX whatever the count. The
  argument of DmaData and CondWrite does not change the size. Ariel's answers are in `agc_cb.c`,
  "Lot 12a".
- **AnyPS5 only** (level 2, not measured): WaitOnAddress of size 1 is 64 and of any other size 0
  (`Acb` and `DcbFlow` `src/Sync.cpp`; the writer of a size past 1 answers null, as the console's
  `AcbWaitRegMem` row does); AcbEventWrite is 8 for every type; a register list whose size passes
  32 bits is refused (`Cb/src/Registers.cpp`), so it stops in Ariel.
- **Stops**: DcbEventWriteGetSize of PIXEL_PIPE_STAT_CONTROL (0x38; AnyPS5 answers 16; 0x39, DUMP,
  is 16 since 2026-12-23) and of a type above 0x3f, as `sceAgcDcbEventWrite` stops for them: no size for a packet
  Ariel does not write.
- **The siblings agree**: of the 40, 18 have a writer in Ariel (Acb/Dcb AcquireMem, Acb/Dcb
  DmaData, Acb/Dcb EventWrite, DcbDispatchIndirect, DcbDrawIndirect, DcbDrawIndexAuto, DcbJump,
  DcbSetNumInstances, DcbStallCommandBufferParser, DcbSetBaseIndirectArgs for the draw,
  DcbSet{Cx,Sh,Uc}RegistersIndirect, CbSetShRegistersDirect, DcbWriteData); each moves the
  cursor by exactly the console's size. The other 22 sizes are for writers of later lots (12b-d),
  which must then write that many bytes.
- Test: `test_agc_cb.c` "lot 12a" (241 checks with the others): the 47 rows, a control that
  changes one size (1 mismatch), the 18 siblings, the stops with their controls (0x37 and the
  largest count that fits do not stop). Coverage: unbound 389 -> 349 (A 232, C 254).

## Lot 12b, the direct register and flow writers (2026-11-11)

Titles A and C (their `eboot.bin`, `libSceJobManager.prx`, `libSceFontGsm.prx`) import ten
writers nothing supplied. Nine are packets, written now (`agc_cb.c`, after
`sceAgcCbSetShRegistersDirect`); one is not. Opcodes from mesa `src/amd/common/sid.h`; field
positions from mesa `src/amd/packets/cp_pm4_table_data_gfx11.json` (the GFX11 table: mesa has no
GFX10 one; every field a console row shows agrees with it). The console rows are prosper's
`agcbuild_<name>_a-c` (level 3): arguments past the fifth are stack arguments the oracle left
undefined, so what lay there shows in the words and says nothing about the console.

- **DcbSet{Cx,Sh,Uc}RegisterDirect(buf, reg)**: one register, the `{offset, value}` pair passed
  by value in one 8-byte argument (AnyPS5 `DcbState/src/Registers.cpp:19,36,53`). The console:
  SET_CONTEXT_REG `0xc0016900`, SET_SH_REG `0xc0017600`, SET_UCONFIG_REG `0xc0017900`, the offset
  kept to 16 bits, the value whole.
- **CbSetUcRegisterRangeDirect(buf, offset, values, count)**: the SH range writer's packet with
  SET_UCONFIG_REG (AnyPS5 `Cb/src/Registers.cpp:21`); row c: the SH row's words with
  the other opcode (header `0xc0007900` for a count of 0).
- **CbSetUcRegistersDirect(buf, regs, n)**: no console words; the console's size is 12 bytes a
  register (lot 12a), so one SET_UCONFIG_REG of one register per pair, as
  `sceAgcCbSetShRegistersDirect` does (AnyPS5 merges neighbours, never more than that size).
- **CbBranch**: COND_INDIRECT_BUFFER (opcode `0x3F` with 14 dwords; mesa
  `pm4_it_opcodes_gfx11.h`), run buffer 1 or 2 by a 64-bit compare of `(*address & mask)` with
  the reference (mode 1 if-then, 2 if-then-else; functions 0 always .. 6 greater, mesa's
  enums). The console: `0xc00c3f00`, dw1 `mode & 3 | (function & 7) << 8`, the compare address with
  its low three bits cleared and its high half (`compare_addr_lo [31:3]`), mask and reference whole.
  The buffers are stack arguments: AnyPS5's packing (`Cb/src/Branch.cpp:12`, level 2), which the
  table's fields fit (dw8-9 buffer 1, dw10 `ib_size1 [19:0] | cache_policy1 [29:28]`, dw11-13 buffer
  2). The rows' stack held a null buffer 1 with a size, written as it was (AnyPS5 refuses that):
  Ariel takes it. Stops (no row; AnyPS5 refuses): a cache policy past 3, a size past 20 bits, an
  unaligned buffer.
- **CbCondWrite**: COND_WRITE, `0xc0074500`; dw1 `(function & 7) | 0x10 | (writeSpace & 3) <<
  8` (`function [2:0]`, `poll_space [4]` = memory, `write_space [9:8]`: 0 register, 1 memory, 2
  scratch); the poll address, reference, mask, the write address and the data in AnyPS5's order
  (`Cb/src/Branch.cpp:31`), the addresses whole. The console masked what AnyPS5 refuses (a
  function past 6, a space other than memory: rows a and b wrote space 2).
- **DcbCopyData**: COPY_DATA, `0xc0044000`; dw1 `SRC_SEL [3:0] = (src >> 1) & 0xf`, `DST_SEL
  [11:8] = (dst >> 1) & 0xf`, both cache policies masked to 2 bits (the source's at 13, the
  destination's at 25), the source then the destination whole. The item size (COUNT_SEL [16], set in
  all three rows by the undefined stack), write confirm ([20]) and `ENGINE_SEL [30] = src & 1` (no
  row has an odd source) are AnyPS5's packing (`Command/src/Memory.cpp:29`, level 2). Stops (AnyPS5
  refuses, no row): item size or confirm past 1. Since 2026-12-22 an immediate wider than its 32-bit
  item does not stop: it is written whole, and the CP reads the low dword
  (`research/clean-room/av-agc/decisions.md`, N11).
- **DcbRewind(buf, state)**: REWIND (`0x59`), `(state & 1) << 31` in `valid [31]`; AnyPS5's
  words (`Command/src/Control.cpp:14`, level 2), the console's size 8.
- **CbMemsetExclusive (not written)**: AnyPS5 leaves it unimplemented; its note
  (`docs/dev/debt/libSceAgc.md`, a third party's disassembly of a later firmware, not measured)
  says the console dispatches an internal compute shader (SH registers, 9 user-data registers
  holding the 16-byte pattern, a 16x1x1 dispatch). The shader's code is in no source Ariel has,
  so the import stays unbound and its trap names it (no stand-in that pretends to clear).

**The submission** (`agc_submit.c`) takes SET_CONTEXT_REG (inside the context space;
ARIEL_DIAG_HTILE reaches a DB_Z_INFO it writes, as in the arrays), COPY_DATA from memory, TC_L2,
an immediate or the clock to memory or TC_L2 (both addresses GPU-visible), COND_WRITE polling and
writing memory, and REWIND with VALID set. It stops, naming the case, on: COND_INDIRECT_BUFFER
(the buffers it may run are not followed, as for DcbJump's INDIRECT_BUFFER), a REWIND with VALID
clear (who sets it later is not known to the census; a wait nobody ends hangs the ring), a
COPY_DATA or COND_WRITE with a register, GDS, counter or scratch end, a COND_WRITE function 7.

**Diagnostic aids** (`agc_submit.c`, not the console's way, off unless their variable is set).
`ARIEL_AGC_NOP_DRAWS="LO:HI[:MIN_DWORDS]"` (decimal, read once at the first graphics buffer; added
2026-12-11 to bisect a hang among one buffer's draws on the board): in every graphics buffer handed
over of at least MIN_DWORDS dwords (default 30000), each draw packet whose header's dword index is
in [LO, HI] becomes `PKT3(PKT3_NOP, count, 0)` with the draw's own count, so the CP skips its body
(Mesa `sid.h` `PKT3_NOP` 0x10; a NOP of `num_dw` dwords has count `num_dw - 2`,
`radv_amdgpu_cs.c:341`). The draws are the walk's: `sid.h` `PKT3_DRAW_INDIRECT` 0x24,
`PKT3_DRAW_INDEX_INDIRECT` 0x25, `PKT3_DRAW_INDEX_2` 0x27, `PKT3_DRAW_INDIRECT_MULTI` 0x2C,
`PKT3_DRAW_INDEX_AUTO` 0x2D, `PKT3_DRAW_INDEX_OFFSET_2` 0x35, `PKT3_DRAW_INDEX_INDIRECT_MULTI` 0x38,
and the console's DRAW_INDEX_MULTI_INST 0x3a (`agc_cb.c`); no dispatch. It runs before the walk
(the census and the shader, target and tessellation checks see no draw there) and writes the
title's memory, not restored: the buffer goes to the GPU where it lies, there is no copy to change
instead. Only the buffer handed over, not a jump's target; `ARIEL_SUBMIT_DUMP` then writes the
changed buffer. A draw whose NOP would read as a header-only pad (count 0x3fff) or as Ariel's flip
or rendering-wait mark is left and counted. The log: one line when the variable is read, then
`[agc] ARIEL_AGC_NOP_DRAWS: buffer #N: K draw(s) in dwords LO..HI replaced by NOP (diagnostic)` for
each of the first 8 buffers it changed and each 1000th after; a malformed value gives one line and
is ignored. Test: `test_agc_submit.c` "nop draws" (9 checks: the middle of three draws, both ends
inclusive, unset, MIN_DWORDS not met, an empty range, three malformed values); control m36
(`AGC_NOP_DRAWS_MUTATION=1`, the headers left) fails 2 of them. Not run on the board yet.

- Test: `test_agc_cb.c` "lot 12b" (265 checks with the others): the 19 console rows above, a
  control that changes one word (1 mismatch), REWIND's and the list writer's words, the stops
  with controls (cache policy 3, size `0xfffff`, and since 2026-12-22 an immediate wider than its
  item do not stop), the nine writers each moving the cursor by its console size. `test_agc_submit.c` (83):
  the five new packets pass in a title-shaped buffer; each defect stops (context offset `0x400`,
  a register destination, a source outside GPU memory, function 7, a register write space, a
  clear REWIND, a CbBranch); the passing buffer is the control; "off" clears TILE_SURFACE_ENABLE
  in a SET_CONTEXT_REG, the key unset leaves it. Coverage: unbound 349 -> 340 (A 223, C 245).
- Board `20261111-093838-system` (headless, `run-a`, `run-c`, PASS): title A runs 45 s with no
  trap (2088 buffers, flips per 5 s 141 263 298 208 1 286 298 297 296; a near-empty 20-25 s
  window was seen before, `20261110-153329-system`, not read) and calls none of the nine in
  that time; C stops at libScePlayGo `scePlayGoInitialize` as before. Which of A's paths call
  them, and when, is still to be seen.

