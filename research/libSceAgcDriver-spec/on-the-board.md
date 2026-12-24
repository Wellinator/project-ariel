# libSceAgcDriver specification: the board runs

Part of the [libSceAgcDriver specification](../libSceAgcDriver-spec.md) (index).

## On the board

- `20261107-184505-system`: the event queue and its graphics event run; title A sets its flip rate
  and window margins (`research/libSceVideoOut-spec.md`), maps its first command memory and writes
  its first packet: libSceAgc `sceAgcCbReleaseMem` from `eboot.bin+0x3a5825`.
- `20261107-192200-system` (`run-a`): `sceAgcDriverSetTFRing(ring, 0x3fff8)` and
  `sceAgcDriverSetHsOffchipParam(0, 0x1ff)`; title A leaves its graphics start-up for audio:
  libSceAjm `sceAjmInitialize` from `eboot.bin+0x1bea45b`.
- `20261108-063906-system` (`run-a`): title A's first command buffer, 298 dwords, passes every
  check: 49 packets (4 DISPATCH_DIRECT, 1 DRAW_INDEX_2 of 6 16-bit indices, 7 ACQUIRE_MEM,
  6 RELEASE_MEM of which 1 has an interrupt, 6 EVENT_WRITE, 8 LOAD_*_REG_INDEX, 5 SET_SH_REG,
  1 WRITE_DATA, 1 WAIT_REG_MEM, 4 NOP of which 1 is the flip); all of it in direct memory (no
  userptr range). The run stops there: the GPU submission is the next step.
- `20261108-064613-system` (`run-a`): the walk also lists the registers the buffer writes (the
  LOAD_*_REG_INDEX arrays and the SET_* packets): 136 context registers (render and depth
  targets, viewport and scissor, interpolants, blend, stages, MSAA), 44 SH (its shaders'
  programs and user data), 7 uconfig. The state the buffer starts from is the subject of
  `sdk/PROPOSAL-title-submit.md`.
- `20261108-072321-system` (`run-a`): the first submission of title A's buffer hung the GFX ring
  (a timeout, a ring reset that succeeded, no VM fault). `20261108-072658-system` (`run-a-trace`):
  the CP stopped at the title's `CS_PARTIAL_FLUSH` (dword 143); `20261108-073332-system`: with a
  flush after each dispatch, at the first dispatch (dword 36, 96 x 1 x 1). Its program is title
  A's shader 0525: it writes GDS. `20261108-073752-part2`: neither the title's V# dword 3
  (`RESOURCE_LEVEL` 0) nor its `COMPUTE_TMPRING_SIZE` 0x500 changes a copy that runs.
- `20261108-074607-system` (`run-a`): with the GDS in the BO list, **title A's first buffer ran on
  the GPU**: 6 IBs, the flip (port 1, buffer 0, mode 3) carried out after 177 us, the interrupt's
  event after 194 us, the fence after 214 us; no kernel message. The title goes on to libSceAgc
  `sceAgcDcbResetQueue` (`eboot.bin+0x11b412d`).
- `20261108-083053-system` (`run-a`): **three of title A's buffers ran**, each with a rendering
  wait, a flip and an interrupt release (8 IBs): the gates for buffers 1 and 2 opened at once
  (held 0-1 us), each buffer done in under 0.3 ms; four flips in all (the blank one first). The
  title records its fourth buffer and stops at libSceAgc `sceAgcDcbDrawIndexAuto`
  (`eboot.bin+0x11d733f`).
- `20261108-112446-system` and `20261108-115726-system-kms`: **the DCC decompress pass** (sdk/PROPOSAL-agc-runtime.md
  amendment 1). The walk keeps, at each draw, the CB target whose base is a registered DCC display
  buffer (its 14 + 6 CB registers); a flip of that buffer gets, before its mark, an IB of the
  system's: CB flush and wait, the SDK's default state, CB0 = the title's registers, MODE
  CB_DCC_DECOMPRESS, a covering triangle, CB flush and wait, the DCC keys filled with 0xFF. A draw
  or dispatch after such a flip in the same buffer stops the run (the pass changes the state it
  would run with; title A's buffers end with the flip and an interrupt release). Headless the keys
  read 0xff after 45 s; on the screen the title's frames are right (the author's answer).
- `20261108-121132-system`: the pass's GPU time from three GPU counter values in its IB (top of
  pipe before and after the first flush, bottom of pipe at its end): 25.9 us on average, the
  flush before it 2.5 us; the title's buffers 0.49 ms from submission to fence.
