# libSceAgcDriver specification: the sources, the eq events, the tessellation rings

Part of the [libSceAgcDriver specification](../libSceAgcDriver-spec.md) (index).

Scope: the libSceAgcDriver functions title A calls, in the order it calls them, as Ariel supplies
them (`sdk/PROPOSAL-agc-runtime.md` options 2A, submission, and 3A, GPU events; code in
`system/libs/agc_driver.c`). Title A's modules import 28 functions together, the executable 9
(`research/A-report.md`). Each section is added when the title reaches the function.

Sources, evidence level 3, read only: AnyPS5 commit `6c1efc7` (GPL-2.0-only, no code copied),
`core/libs/prx/libSceAgcDriver` and its notes `docs/dev/debt/libSceAgcDriver.md`, where its
authors record what they read in the PS5 kernel's and the module's code ("(AnyPS5 note)").

## sceAgcDriverAddEqEvent, sceAgcDriverDeleteEqEvent

- `int sceAgcDriverAddEqEvent(KernelEqueue eq, int id, void *udata)` (AnyPS5 `Eq/src/Event.cpp`):
  the event a GPU end-of-pipe interrupt raises, on the title's queue: ident = id, filter -14
  (EVFILT_GRAPHICS_CORE), flags EV_ADD | EV_CLEAR, the title's udata (AnyPS5 also stores the id in
  `data` at the add; a wait reports `data` only after a trigger, which writes it). Delete removes
  it. A negative id, a null or unknown queue, a delete of an event not there: AnyPS5 throws
  (unmeasured), Ariel stops the run.
- The trigger (AnyPS5 note :102, from the PS5 13.60 kernel's code): `data = queue | context << 16`,
  where context is the low 28 bits of dword 7 in the `RELEASE_MEM` that raised the event; the kernel
  packs more fields (pipe, ME, generation, VMID) into the low bits, not filled here (not measured).
  On amdgpu no GPU interrupt reaches user space: the submission worker raises it when the fence of
  the run holding the packet signals (option 3A, to come with the submission).
- **Title A** (`eboot.bin+0x11e57a7`): creates "Eop Event Queue GfxDeviceAgc", adds id 0 with a
  null udata, and a thread then waits on it with a 500 ms timeout.

## sceAgcDriverGetEqContextId, sceAgcDriverGetEqEventType

- `uint32_t GetEqContextId(const KernelEvent *ev)` = `data >> 16`; `int GetEqEventType(ev)` = the
  low 32 bits of `data` for a graphics event, else `data` as an int (AnyPS5 `Eq/src/Query.cpp`; its
  note :102 found the same in the module of firmware 10.01). A null event, or a graphics query on
  another filter, is thrown at there: the run stops.
- Test (`system/test_agc_driver.c`, 15 checks): the event's fields; an interrupt on another queue
  is not delivered; the data, context and type of one on queue 0; reported once (EV_CLEAR); none
  after a delete; control: another queue's interrupt expected to arrive must be seen as wrong.

## sceAgcDriverSetTFRing

- Signature: `int f(const void *base, u32 size)` (AnyPS5 `State/src/Configuration.cpp:31`): it
  records the pair and answers 0; its note (`libSceAgcDriver.md:338`) gives the console's ring
  before a title sets one as `0xff0000000`, 128 KiB, measured by a third party (PS5_Vulkan).
- **Title A** calls it through an inline SDK wrapper (`eboot.bin+0x3a54c0`) that answers
  `0x8a6c000a` for a null base and `0x8a6c0002` for a base not 256-byte aligned, then calls the
  import: on the board `(ring, 0x3fff8)`.
- **On the board** the ring is the uconfig registers `VGT_TF_MEMORY_BASE` (0x30940, 256-byte
  units), `VGT_TF_MEMORY_BASE_HI` (0x30984, bits 0-7) and `VGT_TF_RING_SIZE` (0x30938, SIZE bits
  0-15, in dwords) (mesa `gfx10.json`), which mesa writes in its queue preamble (radv
  `radv_queue.c:385` `radv_emit_tess_factor_ring` -> `ac_emit_cp_tess_rings`). Title A's
  `0x3fff8` bytes are `0xfffe` dwords, inside the 16-bit field; its base is 256-byte aligned.
- Ariel (`agc_driver.c`): records the pair and answers 0; the submission path (option 2A) is to
  write those registers before the title's buffers, as the PS5's system does for its rings. A
  null base or a size of 0 stops the run (AnyPS5 throws; the console's answer is not known).
- **A tessellated draw in a title's buffer** (2026-11-22, `agc_submit.c` `tess_draw`;
  `research/libSceAgc-tessellation-notes.md`, option A2): the command-buffer walk takes a draw
  for tessellated when the VGT_SHADER_STAGES_EN (context `0x2d5`, `gfx10.json` 0x28b54) its
  buffer wrote has HS_EN (bit 2); a buffer that did not write it starts from the preamble's
  CLEAR_STATE, HS_EN clear.
  - Since 2026-12-11 the draw reaches the GPU in every run, as on the console
    (`research/libSceAgc-tessellation-notes.md`, Amendment A2-1); until then the first one stopped
    the run unless `ariel-run --allow-tess`, which is now accepted and does nothing.
  - A title that set no factor ring stops by name: the console's default ring
    (`0xff0000000`) is not mapped in Ariel and the preamble writes no VGT_TF_MEMORY_BASE without
    one.
  - Otherwise the draw is counted (`[run] N tessellated draw(s)` in `--run-for`'s summary) and
    the first 8 are logged with the hull program addresses the buffer wrote (SH `0x148`
    SPI_SHADER_PGM_LO_LS, `0x108` `_HS`), VGT_LS_HS_CONFIG (context `0x2d6`, 0x28b58), VGT_TF_PARAM
    (context `0x2db`, 0x28b6c) and the ring. The register values pass as the title wrote them.
  - Test (`system/test_agc_submit.c`, `tess_tests`): the stop without the option names it; with
    the option and no ring the other stop; with both the draw passes and is counted in each walk.
    Controls: the same buffer with HS_EN clear passes uncounted, with and without the option.

## sceAgcDriverSetHsOffchipParam

- The references disagree on the arguments (AnyPS5 `Configuration.cpp:23`: three u64; OpenAGC
  `game_compat.c:183`: pipe id, list address, entry count) and agree on the behaviour: nothing
  kept, 0 answered.
- **Title A** reaches it through an inline SDK wrapper (`eboot.bin+0x3a54e0`) that takes a size in
  bytes and calls the import with `(0, (u16)((bytes >> 15) - 1))`: for its 16 MiB, `(0, 0x1ff)`
  (seen on the board).
- That is the shape of `VGT_HS_OFFCHIP_PARAM` (uconfig 0x3093c, mesa `gfx10.json`):
  OFFCHIP_BUFFERING bits 0-8, the number of off-chip buffers less one, and OFFCHIP_GRANULARITY bits
  9-10, 0 = 8K dwords = 32 KiB per buffer. (On GFX10.3 the fields move to bits 0-9 and 10-11; the
  board is GFX10.1.) Which argument is which field is inferred from the wrapper, not known.
- Ariel: records both values and answers 0. Nothing is written to the GPU yet: title A has no hull
  shader so far; the submission path is to write the register with the TF ring.
- Test (`system/test_agc_driver.c`, 24 checks): both recorded as given, nothing before; the TF
  ring's two stops.
