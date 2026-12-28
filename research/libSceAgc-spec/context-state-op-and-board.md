# libSceAgc specification: sceAgcDcbContextStateOp_0100 and the board runs

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## sceAgcDcbContextStateOp_0100, the four operations (read 2026-11-23; implemented 2026-11-24)

Title D stops at `sceAgcDcbContextStateOp_0100(buf, 3)` (run `qz2`, thread "PWorker_4"), Ariel's
own stop: only operation 1 was written (batch 1a, from the plain form's row). Nothing was changed
in what Ariel writes; this is what was read and why the stop stays.

**Implemented** (2026-11-24, `sdk/PROPOSAL-context-state.md` C-A): `system/libs/agc_cb.c` writes the
four operations below word for word with the label and list the library sets up, except each
CONTEXT_CONTROL, written as a type-3 NOP of the same 3 dwords (decision G1; the deviation in
`docs/PS5-ALIGNMENT.md`), so the sizes stay 20 / 108 / 108 / 128; an operation past 3 writes
CLEAR_STATE `op & 0xf` and answers null. `system/libs/agc.c` sets up the label `{0, 1}` and the
list (version 13: 487 pairs since 2026-12-22) at the first `sceAgcInit*` from the system's memory
(`agc_submit_gpu.c` `lib_mem`); version 7 gets one too, 481 pairs, since 2026-12-23;
8 and 10 get no list, so operations 0 and 3 stop by name there. `system/libs/agc_submit.c` takes exactly these packets on those addresses, keeps the
label's model across graphics buffers and stops where the console's driver would get the
interrupt (a push inside a push, a pop with no push). The paragraphs below are the reading as it
stood before.

**Sources.** (1) The libSceAgc module title D's dump carries in `fakelib/` (326,986 bytes, a
plaintext SELF, the library's own `[libSceAgc]` / `[Agc]` messages in it; read in `private/`,
never loaded, conclusions only): rank 2 of `docs/PS5-ALIGNMENT.md` if it is the console's
library of another firmware, which its messages and its agreement with the measured rows say and
nothing proves (a dump's `fakelib/` can also hold a third party's module, as its libScePlayGo
is); which firmware it comes from was not read.
Both forms are in it: `_0100` (NID `qj7QZpgr9Uw`) and the plain form (NID
`HabmgqPwPw0`). (2) prosper's rows `agcbuild_DcbContextStateOp_a-c` (the plain
form, measured). (3) OpenAGC `3c7e807` `src/game_compat.c:3103-3161` (`sceAgcUnknownQj7QZpgr9Uw`)
and its test `tests/test_dcb.c:1132-1205`; AnyPS5 `5e58891` `DcbState/src/ContextState.cpp:15-60`
(the sizes and the packet lengths, NOPs for the words). (4) Title D's call sites.

**The module's plain form is the measured one**: operation 1 writes CONTEXT_CONTROL `0 0x80018001`
and CLEAR_STATE `1` (row b, word for word); an operation past 3 writes CLEAR_STATE with the
operation's low 4 bits and answers null (rows a and c). So the module agrees with the console where
the console was measured.

**The `_0100` form is not the plain form** (AnyPS5 forwards one to the other; batch 1a took the
plain row for it). It writes, per operation:

| op | words | bytes |
|---|---|---|
| 0 | R | 20 |
| 1 | S(1), CONTEXT_CONTROL `0 0x80018001`, CLEAR_STATE `1` | 108 |
| 2 | CONTEXT_CONTROL `0 0x80018003`, S(2), CLEAR_STATE `2` | 108 |
| 3 | S(3), CONTEXT_CONTROL `0 0x80018001`, CLEAR_STATE `1`, R | 128 |
| > 3 | CLEAR_STATE `op & 0xf`, answers null | |

- **S(op)**, 22 dwords, on an 8-byte label the library allocates from its own
  GPU-visible memory when it initialises and sets to `{0, 1}`:
  - `sceAgcDcbCondExec(buf, label + (op is 1 or 3 ? 0 : 4), 8)`: the next 8 dwords run only if that
    dword of the label is not 0;
  - `sceAgcCbReleaseMem(buf, 0x28, 0, 1, 3, 0, 0, 0, 0, 0, 4, 0)` with its last dword's low 28 bits
    replaced by `0x08100000 + (op & 0xfffff)`: an interrupt (INT_SEL 4) with no data written, the
    context id naming the operation. OpenAGC gives the words `0x06000528 0x04010000 0 0 0 0
    0x0810000N`, which are what Ariel's `sceAgcCbReleaseMem` writes for these arguments; the
    module's own writer was not read to its end;
  - ATOMIC_MEM, 9 dwords (its writer read to the end): `0xc0071e00`, `0x40000267` (atomic
    0x67, command 2, bit 30), the label's address, the 64-bit source `1` for operations 1 and 3
    and `0x100000000` for 2, compare 0, loop interval `0x190 >> 6` = 6.
  So the label is `{1, 0}` between an operation 1 / 3 and the next 2, `{0, 1}` otherwise, and the
  RELEASE_MEM fires only when an operation finds the label already in the state it sets (a 1 / 3
  inside a 1 / 3, a 2 with nothing before it).
- **R**, 5 dwords: `0xc0039f00`, the address of the library's flat list of context-register
  defaults (low two bits cleared), its high half, `0x80000000`, the count kept to 14 bits: the
  packet `sceAgcDcbSetCxRegistersIndirect` writes, on the record of the table `sceAgcInit` chose
  (address at +0, count at +0x18).
- Operation 3's CLEAR_STATE body is 3 and R is left out when a flag of the module is
  set; nothing in the module's code writes it (it is zero-initialised and only
  read), so in this module it is 1 with R. OpenAGC has both branches.
- The sizes 20 / 108 / 108 / 128 are the ones AnyPS5 and OpenAGC return from
  `sceAgcDcbContextStateOpGetSize`; the console's `agc_size_DcbContextStateOp` row answered 20
  with its argument not set (operation 0, if the register held 0). Title D does not import the
  size function.

**What the words mean.** CLEAR_STATE's body is the CP's `cmd` [3:0]: 0 `clear_state`, 1
`push_state`, 2 `pop_state`, 3 `push_clear_state` (Mesa 26.2.6
`src/amd/packets/cp_pm4_table_data_gfx11.json`, pfp and meg `CLEAR_STATE`; the table is gfx11's,
Mesa has none for gfx10, and Mesa itself only writes 0: `radv_queue.c:704`). CONTEXT_CONTROL's
second body dword (same table): `0x80018001` = update_shadow_enables, shadow_gfx_sh_regs,
shadow_global_uconfig, shadow_global_config; `0x80018003` adds shadow_per_context_state; the first
body dword 0 leaves the load enables alone. Read together: operation 1 saves the context state
with its shadowing off, 3 saves it and loads the library's defaults, 2 turns the shadowing back on
and restores what was saved, 0 loads the defaults. Title D: 21 call sites, of the 18 read 7 pass
3, 9 pass 2, 1 passes 1, the 3 and the 2 around a pass's draws; none of those read uses the
answer.

**Why the stop stays** (each needs a decision, none is a missing word):

- the label and the list: 8 GPU-visible bytes the library owns, and the context defaults as a
  flat (offset, value) list in GPU-visible memory;
- the walker refuses an ATOMIC_MEM in a graphics buffer (`agc_submit.c`, class A step 2) and lets
  any CONTEXT_CONTROL and CLEAR_STATE pass unread: it would have to learn these bodies;
- `push_state` / `pop_state` on gfx1013 under amdgpu were never measured, and Mesa never writes
  them. The console's kernel sets up the CP's shadow memory and is told the defaults by the
  library; what amdgpu sets up for the CP on this board was not read (RADV shadows registers
  only where the kernel reports preemption, `ac_gpu_info.c:1172` `has_kernelq_reg_shadowing`,
  `radv_device.c:1538`, and then with its own LOAD packets, never with push or pop). A CP asked
  to push with nothing set up for it may ignore it, fault or hang: a board test with the author
  present, not a headless run;
- the RELEASE_MEM asks for an interrupt with a context id the console's driver reads; under
  amdgpu an end-of-pipe interrupt only makes the ring's fences be looked at (not read in the
  kernel source for this id: to check);
- **operation 1 as Ariel writes it today is the plain form's 5 dwords, 22 short of the `_0100`
  form**, and its CLEAR_STATE `1` is a `push_state` with no `pop_state` Ariel would write. Title B
  imports the function (batch 1a); whether a buffer of title B's carried it to the GPU was not
  looked up.

The other way to carry it (the submission keeping the saved context state itself and writing the
registers back at operation 2, no CP push) is not the console's and is a design choice.

## On the board

- `20261107-180322-system` (`run-a`): `sceAgcInit_0090(.., 13)`, both register-default tables of
  version 13 and `sceAgcGetIsTrinityMode` run; title A goes on to the display: libSceVideoOut
  `sceVideoOutOpen` from `eboot.bin+0xadc9f9`.
- `20261107-185458-system` (`run-a`): `sceAgcCbReleaseMem(.., 0x28, 0, 1, 0, label, 3, 0, 0, 1, 0, 0)`,
  a GPU-clock timestamp at the bottom of the pipe, into the title's first command memory (type 12,
  mapped for the CPU and the GPU). Title A goes on to libSceAgc `sceAgcDcbAcquireMem` from
  `eboot.bin+0x3ac9e1`.
- `20261107-190125-system` (`run-a`): `sceAgcDcbAcquireMem(.., 0, 0, 0x280, cmd, 0x96000, 400)` after
  the release. Title A goes on to libSceAgc `sceAgcCreateShader` from `eboot.bin+0x11b5faa`: its
  first shader.
- `20261107-190618-system` (`run-a`): `sceAgcCreateShader` for title A's first shader (type 2, 288 bytes
  of code in its direct memory). Title A goes on to libSceAgc `sceAgcCreatePrimState` from
  `eboot.bin+0x11ea485`.
- `20261107-191530-system` (`run-a`): 52 shaders created and 3 primitive states (see
  sceAgcCreateShader, "Title A"). Title A goes on to libSceAgcDriver `sceAgcDriverSetTFRing` from
  `eboot.bin+0x11aed39`.
- `20261107-212036-system` (`run-a`): `sceAgcCreateInterpolantMapping_10000` for a geometry shader
  with one output and a pixel shader with one input, the same semantic: entry 0 = `{0x10000000, 0}`
  (slot 0, no f16, not flat). Title A goes on to libSceAgc `sceAgcDcbSetCxRegistersIndirect` from
  `eboot.bin+0x11d6d8a`.
- `20261107-213522-system` (`run-a`): the mapping now with offsets `0x191 + n`;
  `sceAgcDcbSetCxRegistersIndirect(buf, regs, 2)` with `0x203 = 0, 0x8f = 0`. Title A goes on to
  libSceAgc `sceAgcDcbSetShRegistersIndirect` from `eboot.bin+0x11d7216`.
- `20261107-214418-system` (`run-a`): `sceAgcDcbSetShRegistersIndirect(buf, regs, 11)`, a compute
  shader's registers. Title A goes on to libSceAgc `sceAgcCbSetShRegisterRangeDirect` from
  `eboot.bin+0x3a5702`.
- `20261107-214735-system` (`run-a`): `sceAgcCbSetShRegisterRangeDirect(buf, 0x240, values, 8)`.
  Title A goes on to libSceAgc `sceAgcCbDispatch` from `eboot.bin+0x11d7628`: its first dispatch.
- `20261107-215225-system` (`run-a`): `sceAgcCbDispatch(buf, 96, 1, 1, 0x1)`. Title A goes on to
  libSceAgc `sceAgcDcbPushMarker` from `eboot.bin+0x11d7253`.
- `20261107-215652-system` (`run-a`): `sceAgcDcbPushMarker(buf, "Sync", 0)`. Title A goes on to
  libSceAgc `sceAgcDcbEventWrite` from `eboot.bin+0x3ad9e1`.
- `20261107-220844-system` (`run-a`): `sceAgcDcbEventWrite(buf, 0x10, NULL)` (PS_PARTIAL_FLUSH).
  Title A goes on to `sceAgcDcbAcquireMem(.., 0, 0x7fc0, 0x380, 0x100, ~0, 400)`, whose cbDbOp
  bits no console row covers: the run stops there.
- `20261107-221359-system` (`run-a`): the acquire as above (`0x7fc0`, the whole range). Title A
  pops its marker, records two more dispatches (1 and 5 workgroups), loads 136 context, 12 SH
  and 4 UCONFIG registers indirectly (its graphics state, the interpolant offsets `0x191+n` among
  them) and goes on to libSceAgc `sceAgcDcbSetIndexSize_0600` from `eboot.bin+0x11d6f29`.
- `20261107-221736-system` (`run-a`): `sceAgcDcbSetIndexSize_0600(buf, 0, 0, 0)`. Title A goes on
  to libSceAgc `sceAgcDcbSetNumInstances` from `eboot.bin+0x11d757d`.
- `20261107-221950-system` (`run-a`): `sceAgcDcbSetNumInstances(buf, 1)`, then 12 SH registers
  from `0x8c` direct. Title A goes on to libSceAgc `sceAgcDcbDrawIndex` from
  `eboot.bin+0x11d711a`: its first draw.
- `20261107-222229-system` (`run-a`): `sceAgcDcbDrawIndex(buf, 6, .., 0x40000000)`, title A's
  first draw recorded. It pushes "Sync", writes CS_PARTIAL_FLUSH, PS_PARTIAL_FLUSH and
  FLUSH_AND_INV_CB_META (0x2e) and goes on to libSceAgc `LtTouSCZjHM` (name not known) from
  `eboot.bin+0x3addf5`.
- `20261107-222505-system` (`run-a`): that function is `sceAgcCbNop`, 10 dwords. Title A goes on
  to libSceAgc `sceAgcDcbWriteData` from `eboot.bin+0x3ade24`.
- `20261107-223137-system` (`run-a`): `sceAgcDcbWriteData(scratch, 4, 0, 0, .., 1, 0, 1)`, then
  `sceAgcCbReleaseMem(scratch, 0x2d, 0, 1, 0, NULL, 1, 1, 0, 1, 0, 0)`. Title A goes on to
  libSceAgc `sceAgcDcbWaitRegMem` from `eboot.bin+0x3ade7c`.
- `20261107-223458-system` (`run-a`): `sceAgcDcbWaitRegMem(scratch, 0, 3, 0, 0, NULL, 1,
  0xffffffff, 400)`. Title A goes on to libSceAgc `sceAgcGetDataPacketPayloadAddress_0090` from
  `eboot.bin+0x3adec2`.
- `20261108-062605-system` (`run-a`): the payload of the NOP at `..584c4` is `..584cc`, the label
  `..584d0` (3 dwords into the NOP); the WRITE_DATA (`+0x28`), the wait (`+0x5c`) and the
  release (`+0x3c`) are patched to it. Title A then calls `sceAgcDcbAcquireMem(dcb, 1, 0, 0x9000,
  label, 0x20, 400)` and `(dcb, 0, 0x7fc0, 0x300, 0x100, ~0, 400)`, pops its marker, sets
  context and SH registers, `sceAgcCbDispatch(dcb, 4, 24, 1, 1)`, and goes on to libSceAgc
  `sceAgcSuspendPoint` from `eboot.bin+0x11b3e38`.
- `20261108-062906-system` (`run-a`): `sceAgcSuspendPoint()`, then `sceAgcCbReleaseMem(dcb, 0x28,
  0, 1, 0, .., 3, 0, 0, 1, 0, 0)` (a timestamp into its own memory). Title A goes on to libSceAgc
  `sceAgcDcbSetFlip` from `eboot.bin+0x11b3f8a`.
- `20261108-063307-system` (`run-a`): `sceAgcDcbSetFlip(dcb, 1, 0, 3, 0x8000000000000000)`: buffer
  0, mode 3, then `sceAgcCbReleaseMem(dcb, 0x28, 0, 1, 3, .., 2, 0, 0, 1, 0, 0)` (a 64-bit
  timestamp). Title A goes on to libSceAgcDriver `sceAgcDriverSubmitDcb` from
  `eboot.bin+0x3a539f`: its first submission.
- `20261108-080302-system` (`run-a`): after its first buffer ran, `sceAgcDcbResetQueue(.., 0x3ff,
  0)` and `sceAgcDcbPushMarker(.., "MainLoop 1", 0)` on its next command buffer. Title A goes on
  to libSceVideoOut `sceVideoOutGetEventId` from `eboot.bin+0x11e5420`.
- `20261108-083856-system` and `-084155-system` (`run-a`): with `sceAgcDcbDrawIndexAuto`, **title
  A runs its frame loop with no trap**: over 1344 buffers in 60 s (the bench's timeout), then,
  with `--run-for 45`, 644 buffers and 644 flips in 45 s; its buffers grow to about 1900 dwords,
  each done on the GPU in about 1.7 ms; no kernel message.

**The submission accepts batch 1a's packets** (`agc_submit.c`): SET_BASE, INDEX_BASE,
INDEX_BUFFER_SIZE, COND_EXEC, SET_PREDICATION and DMA_DATA have their addresses checked as GPU-visible
(DMA_DATA by its DST_SEL / SRC_SEL, mesa `sid.h`); the indirect, offset and multi-instance draws and
DISPATCH_INDIRECT are checked as the direct ones; CONTEXT_CONTROL, CLEAR_STATE and PFP_SYNC_ME pass;
INDIRECT_BUFFER (`sceAgcDcbJump`) still stops, because the census does not follow the buffer it jumps
to. Board `20261109-150057-system` run-b: title B now builds and submits its first command buffer
(351 dwords) and stops there: a compute shader it dispatches lies inside its own `eboot.bin` image
(module+0x1a4c200), which is not GPU-visible in Ariel; on the PS5 the executable's memory is.

**The title's images are GPU-visible** (2026-11-09, closest to the PS5's one address space): after
the device opens, the loader moves each module's image into always-valid, CPU-cached GTT BOs mapped at
the same address for the CPU and the GPU (`ariel_gpu_image`, `kernel_direct.c`), then puts the
segment protections back; a module loaded at run time gets the same. Board `20261109-150825-system`:
title B's first command buffer passes (88 packets, 6 shader programs run from its `eboot.bin` image)
and B goes on to its next missing import, libSceNgs2 `sceNgs2SystemQueryBufferSize` (class D: a
proposal first); title A unchanged (45 s, 2058 command buffers, 2057 flips, no trap).
