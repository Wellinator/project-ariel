# Part II, step A: static analysis report

Numbers only, no title content (`PROJECT.md`, Part II limits). Tools: `tools/ps5scan/ps5scan.py`
(formats and sources in its header comment), `tests/agc/README.md`.

## Title A (2026-11-07)

A PS5 title on Unity (IL2CPP), owned by the author, decrypted, in `private/` only.

### The executable

| What | Count |
|---|---|
| Container | SELF, PS5 magic `54 14 f5 ee`, 12 segments, all plaintext (compressed size = size) |
| ELF program headers | 14 |
| Needed modules | 36 |
| Imported libraries | 38 |
| Imported symbols | 663 (0 with an unknown library id) |

Imported symbols per library:

| Library | Symbols | | Library | Symbols |
|---|---|---|---|---|
| libc | 186 | | libSceAppContent | 8 |
| libkernel | 96 | | libSceAudioOut | 7 |
| **libSceAgc** | **68** | | Il2cppUserAssemblies | 5 |
| libScePosix | 38 | | libSceImeDialog | 5 |
| libSceNet | 26 | | libSceIme | 5 |
| libSceHttp2 | 26 | | libSceSaveData_native | 5 |
| libSceAvPlayer | 20 | | libSceAmpr | 5 |
| libSceSystemService | 20 | | libSceWebBrowserDialog | 4 |
| libSceVideoOut | 18 | | libSceNpManager | 4 |
| libScePad | 18 | | libSceMsgDialog.native | 4 |
| libSceAjm | 15 | | libSceMouse | 4 |
| libSceUserService | 14 | | libSceAudioIn | 4 |
| libSceAudioOut2 | 13 | | libSceSysmodule | 3 |
| libSceSsl | 12 | | libSceHttp | 3 |
| libSceNpWebApi2 | 11 | | libSceRemoteplay | 2 |
| **libSceAgcDriver** | **9** | | PS5Util | 2 |
| | | | libSceNetCtl, libSceRandom, libSceCommonDialog | 1 each |

The symbols are NIDs, a hash of the name (AnyPS5 `6c1efc7` `core/libs/nid/src/NidCompute.cpp`): a
name can be checked, not read back. `ps5scan.py names` hashes every identifier in a set of candidate
files; with the whole AnyPS5 `6c1efc7` source as candidates (292,711 identifiers, 7,050 files)
**595 of the 663 resolve**: libSceAgc 67 of 68, libSceAgcDriver 9 of 9, libkernel 95 of 96, libc
130 of 186, every other Sony library all or all but one. A 64-bit hash matching 595 times is not
chance: the algorithm is confirmed on this title.

### The graphics API surface (libSceAgc, libSceAgcDriver)

What the title calls, by group (names as resolved; the `_NNNN` suffixes are part of the names):

| Group | Count | Functions |
|---|---|---|
| Draw command buffer (`Dcb`): one packet each | 26 | `DrawIndex`, `DrawIndexAuto`, `DrawIndexIndirect`, `DrawIndirect`, `DispatchIndirect`, `SetIndexBuffer`, `SetIndexCount`, `SetIndexSize_0600`, `SetNumInstances`, `SetBaseIndirectArgs`, `SetCxRegistersIndirect`, `SetShRegistersIndirect`, `SetUcRegistersIndirect`, `AcquireMem`, `CopyData`, `DmaData`, `WriteData`, `EventWrite`, `WaitRegMem`, `WaitUntilSafeForRendering`, `StallCommandBufferParser`, `Jump`, `ResetQueue`, `SetFlip`, `PushMarker`, `PopMarker` |
| Async compute command buffer (`Acb`) | 12 | `AcquireMem`, `CopyData`, `DispatchIndirect`, `DmaData`, `EventWrite`, `Jump`, `PushMarker`, `PopMarker`, `ResetQueue`, `WaitRegMem`, `WaitUntilSafeForRendering`, `WriteData` |
| Either command buffer (`Cb`) | 6 | `Dispatch`, `ReleaseMem`, `SetShRegisterRangeDirect` (+ `GetSize`), `SetShRegistersDirect`, `SetUcRegistersDirect` |
| Patching packets already written | 12 | `SetCx/Sh/UcRegIndirectPatchAddRegisters` / `SetAddress`, `JumpPatchSetTarget_0300`, `WaitRegMemPatchAddress`, `WriteDataPatchSetAddressOrOffset`, `QueueEndOfPipeActionPatchAddress`, `SetNop`, `GetDataPacketPayloadAddress_0090` |
| Shaders and state objects | 7 | `CreateShader`, `CreatePrimState`, `CreateInterpolantMapping_10000`, `FuseShaderHalves_0200`, `GetFusedShaderSize_0080`, `GetRegisterDefaults2`, `GetRegisterDefaults2Internal` |
| Other | 4 | `Init_0090`, `GetIsTrinityMode`, `SuspendPoint`, `DebugRaiseException` |
| Driver (`libSceAgcDriver`) | 9 | `SubmitDcb`, `SubmitAcb`, `AgrSubmitDcb`, `AddEqEvent`, `GetEqContextId`, `RegisterOwner`, `RegisterResource`, `SetHsOffchipParam`, `SetTFRing` |
| Not resolved | 1 | |

What it says (inference from the names, to check against code): there is no "set render target",
"set texture" or "set blend" call. The title's engine builds its register values itself and hands
them over as lists (`Set*RegistersIndirect`, `Set*RegistersDirect`, starting from
`GetRegisterDefaults2`); every other call writes one PM4 packet (draw, dispatch, cache, sync, DMA)
or patches one already written; the driver only submits buffers and handles events. The layer
between this title and the GPU is as thin as the SDK's: a backend's work is executing the
title's own command buffers, not translating a high-level API.

### Shaders in the executable

| What | Count |
|---|---|
| AGC shader headers ("1234", version 0x18) | 557: type 0 538, type 1 14, type 2 3, type 4 1, type 6 1 |
| Matched to their code | 556: 515 in contiguous runs (all compute), 41 on their own (blob before the header) |
| Not matched | 1 |
| Graphics stages (by their registers) | 14 pixel (type 1), 3 NGG vertex (type 2), 1 ES + GS (type 6), 1 not identified (type 4) |
| Program bytes (before the `sl00` footer) | min 16, p50 1,024, max 29,232, total 1,214,144 |
| Program words decoding as gfx1013 (LLVM 22.1.8 llvm-objdump) | **99.851 %**: 452 of 303,536 words do not |
| ... of which after the program's last `s_endpgm` (a data table, 4 shaders) | 448 |
| ... of which inside the code | 4 = 2 instructions, one form: `v_mov_b32` SDWA with `abs` on the source |

| Signature of the 515 | Count |
|---|---|
| 1D (TGID_X or one workgroup) | 515 |
| Samples an image | 0 |
| Reads its resource table from memory (`s_load` through `s[0:1]`) | 452 |
| Uses LDS | 155 |
| wave64 / wave32 | 509 / 6 |

### Step B

The title's primitive-state specials, as AnyPS5's `sceAgcCreatePrimState` passes them on (copied
from the header unchanged, level 3): its `GE_CNTL` 0x8040 and its `VGT_SHADER_STAGES_EN`
0x02002000 (no `ES_EN`, no `MAX_PRIMGRP_IN_WAVE`) drew the blit right on the board, alone and
together (`20261107-125227-part2`).

Four of the 515 ran on the board through the SDK with their own register values, each exact
against a CPU reference with a control (`20261107-115550-part2`, `20261107-121825-part2`;
`tests/agc/README.md`): a buffer copy (resource table in the user SGPRs), two bounded fills (the
table in memory, self-relative offsets), and an exclusive prefix sum (LDS, barriers, DPP,
`v_permlanex16_b32`). Graphics: the title's blit (its NGG vertex shader and its pixel shader) drew
through the SDK, every pixel equal to its texel (`20261107-123243-part2`, up to 2560x1080).

## Title B (2026-11-07)

A second PS5 title the author owns, in `private/` only: a 2D game on its own engine (not Unity; its
data in one large package file), as an independent check of the formats.

| What | Count |
|---|---|
| Container | `eboot.bin`: a fake SELF with the **PS4** magic `4f 15 3d 1d` (written by the dump tool); beside it the plain ELF (`eboot.bin.esbak`). Both read the same way |
| ELF program headers | 14 |
| Needed modules / imported libraries | 22 / 23 |
| Imported symbols | 309; **294 resolved** by name (AnyPS5 `6c1efc7` as candidates) |
| libSceAgc / libSceAgcDriver | 64 (63 resolved) / 10 (10) |
| libc / libkernel | 86 (73) / 38 (37) |
| Others, all resolved | libScePosix 22, libSceNgs2 15, libSceNpUniversalDataSystem 11, libScePad 9, libSceNpCommerce 7, libSceSaveData 6, libSceVideoOut 6, libSceNpTrophy2 5, libSceAudioOut 5, 10 more with 1-4 |
| Bundled modules (`sce_module/`) | `libc.prx` only |
| AGC shader headers in the executable | 52: type 0 (compute) 36, type 1 (pixel) 15, type 2 (NGG vertex) 1; **all 52 matched to their code**; programs 16-1,104 bytes |

The two titles' libSceAgc calls: 51 in common. Only title B: `DrawIndexOffset`,
`DrawIndexMultiInstanced`, `DrawIndirectMulti`, `DrawIndexIndirectMulti`, `SetPredication`,
`CondExec`, `ContextStateOp_0100`, `GetDefaultCxStateFlat`, `DmaDataPatchSetDstAddressOrOffset`,
`CbDispatchGetSize`, `CbNopGetSize`, `CreateInterpolantMapping_0100`. Only title A: the `Acb`
calls beyond the five both use, `CopyData`, the markers, `JumpPatchSetTarget_0300`, `SetNop`,
`WriteDataPatchSetAddressOrOffset`, `CbSetUcRegistersDirect`, `GetIsTrinityMode`. The same shape
in both: packet writers, register lists, patching, submit.

Not done yet for title B: the disassembly rate of its 52 programs (`shaders --disasm` needs the
Mesa image's llvm-mc), and its graphics shaders on the board.
