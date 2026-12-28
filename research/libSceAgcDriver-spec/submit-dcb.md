# libSceAgcDriver specification: sceAgcDriverSubmitDcb

Part of the [libSceAgcDriver specification](../libSceAgcDriver-spec.md) (index).

## sceAgcDriverSubmitDcb

- NID `UglJIZjGssM`. `int f(const Packet *packet)`, `Packet` = `{ u32 *addr; u32 dw_num; u8
  flags; u8 reserved[3]; }` (AnyPS5 `SceTypes.hpp:2429`, `Submit/src/Dcb.cpp`). Title A's wrapper
  (`eboot.bin+0x3a5350`) answers `0x8a6c0020` itself above 0xfffff dwords, 0 for none, sends
  queue 1 to `sceAgcDriverAgrSubmitDcb`, fills `flags` with 0, and returns the result.
- Design: `sdk/PROPOSAL-agc-runtime.md` 2A, the title's buffer at its own address as the IB of
  an amdgpu submission, cut at Ariel's private packets.
- **The walk** (`system/libs/agc_submit.c`), when the title hands the buffer over. Checked: the
  buffer GPU-visible; every word a type-3 packet (or the
  1-dword `0xffff1000`) that fits; only opcodes Ariel's libSceAgc writes; every address a packet
  hands the GPU (WRITE_DATA to memory, RELEASE_MEM with data, WAIT_REG_MEM on memory, the
  LOAD_*_REG_INDEX arrays, the index buffer sized from the last VGT_INDEX_TYPE) not 0 and
  GPU-visible at its own address (`ariel_gpu_range`: direct memory, or a flexible userptr BO,
  counted for the BO list); every register-array offset inside its space (context and SH 0x400
  dwords, uconfig 0x4000; an interpolant descriptor `0x10000000 + n` stops); a flip names an
  open port; the first 256 bytes of every shader program a draw or dispatch runs (the PGM_LO /
  HI the buffer wrote) GPU-visible. Non-zero `flags` stop (no source says what they mean). A
  range in flexible userptr memory stops: the BO list for it is not written yet. A census is
  printed for the first three buffers, with each program's first words and CRC.
- **The submission** (`agc_submit.c`, `agc_submit_gpu.c`; `sdk/PROPOSAL-title-submit.md`, "As
  carried out"): the walk cuts the buffer at each flip (the NOP left out) and after each release
  with an interrupt (INT_SEL not 0 and, since 2026-11-30, not 3: send data after the write
  confirm, no interrupt; `end-of-submission.md`); the buffer is queued and the call returns 0. One worker makes each buffer
  one amdgpu submission: the system's preamble (`ariel_cmd_gfx_system_preamble()` with the TF
  ring and `VGT_HS_OFFCHIP_PARAM = b | a << 9` from the two calls above), the runs where they
  lie, a mark after each cut, with the BO list that holds the title's GDS (64 KiB, the whole of
  it). At each mark's label: the flip through `sceVideoOutSubmitFlip`, or the interrupt's event
  on queue 0 (AnyPS5 `Submit/src/Dcb.cpp:154`: a DCB goes on queue 0). A cut or the fence not
  reached in 2 s stops the run. The loader's import trap waits up to 3 s for queued buffers (less when
  only held buffers that no GPU work left can release remain: `agc_submit.c` `settle_held`), so
  a run that stops at the next import shows what its last buffers did.
- **The stop dump** (`agc_dump.c` `ariel_agc_stop_dump`, 2026-12-10; a diagnosis, always on, no
  environment variable: a title the launcher starts gets none). Title F's graphics buffer #894
  (34359 dwords) hung between dword ~9744 and its own RELEASE_MEM at 11593; the kernel's ring
  reset failed and a MODE1 reset froze the board about 10 s later, so `/tmp` and `/run` (tmpfs)
  were lost. Now, at a cut or fence stop (2 s), before the teardown (one call in each of the three
  stop paths, the gates opened first), every buffer still pending (the `[pending]` report's,
  `ariel_agc_submit_pending_list`, at most 32), the stopped one first, is written in
  `ARIEL_SUBMIT_DUMP`'s format: `dcb-<n>.bin` (n the serial; `q<queue>-<serial>` on a compute
  queue), `dcb-<n>.txt` with an `ib <dword> <va> <bytes> call|chain [in <va>]` line per jump and
  each jump target as `dcb-<n>-<va>.bin`. Jumps are followed as the walk follows them
  (INDIRECT_BUFFER dword 3: IB_SIZE [19:0], CHAIN [20], Mesa 26.2.6
  `build/src/amd/common/amdgfxregs.h:403-408`, `R_3F3_IB_CONTROL`): a call one level deeper (at
  most 8 nested calls), a chain in place of the rest at the same level, at most 2^20 dwords followed
  per buffer (a loop ends), 64 targets per buffer. For the stopped buffer also its draws' and
  dispatches' programs (`code` lines, to the first `s_endpgm` no forward branch jumps past, at most
  128 of 64 KiB) and its `LOAD_*_REG_INDEX` arrays (`load` lines, at most 256). As
  `ARIEL_SUBMIT_DUMP`'s `mem()`: each address written once per buffer, a line per packet. All of
  its programs, not only those between the last wait that holds and the first write not seen: the
  window is an inference, and `stop.txt` gives the reader each wait (holds now or not) and each
  write (the value there now) to narrow it. `stop.txt` also names the stopped buffer, every file
  and every skip; its second line (since 2026-12-17) is the commits the run comes from,
  `image <c>, ariel-run <r>`, as `ariel-run`'s log's first line (`system/libs/build_stamp.h`;
  `unknown (no /etc/arielos-commit)` on an image built before the stamp). Where: `<root>/system_data/priv/ariel/stop-dumps/<pid>-<UTC time>/`, `<root>` the
  system root (`/` on ArielOS, where `/system_data` is the data partition's ext4 `system_data/`,
  persistent; `/mnt/ext1`, the game SSD, is mounted read only outside `ariel_copy`'s write window,
  `os/README/storage.md`), else `/tmp/ariel-stop-dumps/`. Every folder of the path is opened from
  `/` with `O_NOFOLLOW` (a symbolic link refuses the path); files are new in the new folder
  (`O_EXCL | O_NOFOLLOW`, 0600, nothing removed first), fsynced, the folders fsynced; the title's
  memory is read through a memfd (`pwrite` answers EFAULT for an address no longer mapped, never a
  fault: the dump says "not readable" / "N of its bytes readable"). A line per file and a last
  line naming the folder come before the stop's own line. Bounds: 16 MiB in all (the data
  partition is a USB stick: its write speed bounds the fsyncs); the time is checked before each
  1 MiB chunk of a file, each chunk fsynced, none started past 2.5 s (the file kept short, said):
  the worst case is 2.5 s, one chunk's write and fsync, and the small text files' fsyncs after it
  (the stop's settle adds up to 3 s; the kernel's job timeout is about 10 s after the submission).
  Once per process: a second stop waits for the first one's dump (at most 3.5 s). The descriptors
  it holds meanwhile (the folder, `stop.txt`, the memfd, a file being written) are host
  descriptors in the title's descriptor space: a title thread's double close in that window could
  close one (the write fails and is said as a skip; `mem_peek.h` notes the same for its reads).
  Test: `stop_dump_tests` (the buffer, its called jump target, the end of nine chains past it, its
  pixel shader and an array loaded three times in one file, with their bytes; the page of the
  program and the targets unmapped after the hand-over said as not readable; a symbolic link
  refused, the fallback used; the time bound passed after a file's first 1 MiB chunk keeps that
  file at 1 MiB, named with 1048576 bytes and said as a skip in `stop.txt`, driven by the
  test-only hook `ariel_agc_stop_dump_hook`, which sets the bound to 1 ns after the chunk, no wait;
  two stops at once, the first dump held by the hook until the second has polled: the second
  returns only after the first one's `stop.txt` ends, within the bound and 1 s, one folder);
  controls (`AGC_STOPDUMP_MUTATION`): `test_agc_submit_m29` (1, no jump target written) fails its
  two jump-target checks, `m30` (2, direct reads) dies by SIGSEGV in the unmapped case, `m31` (3,
  links followed) fails the link check, `m33` (5, the bound not looked at between chunks) fails
  the late check, `m34` (6, the second stop does not wait) fails the two-stops check. The order
  of the lines and the 0600 mode have no control. Not yet run on the board: the time it takes on the USB stick is not
  measured.
- **The number of cuts has no bound of its own** (2026-12-26; before, 16 a part and 256 a buffer,
  Ariel's numbers: title I's fifth graphics buffer stopped at its 17th). A cut is Ariel's need: under
  amdgpu the interrupt of a release in a user IB reaches the kernel's fence handling only (linux v6.18
  `gfx_v10_0.c`, the EOP interrupt), so a system IB after the release writes the label the worker
  polls. The limit that exists is the kernel's IBs per job: 192 graphics, 125 compute
  (`amdgpu_ring.c` `amdgpu_ring_max_ibs`, checked in `amdgpu_cs.c`); a cut costs two. Past it:
  - **graphics**: still one job; one system IB calls every run, mark and gate in order with
    INDIRECT_BUFFER, CHAIN clear, RADV's form for secondary command buffers (mesa 26.2.6
    `radv_amdgpu_cs.c:662-702`). A second job would start from CLEAR_STATE and lose the title's state.
    A buffer of this form may hold only packets shown to work in a called IB on GFX10, by the board run
    below or by mesa 26.2.6 writing them in a secondary or generated command buffer; the list, with a
    source each, is `shown_in_called_ib` in `agc_submit.c`. Every other packet stops by name before the
    buffer is submitted: COND_WRITE, REWIND, DRAW_INDEX_MULTI_INST, CONTEXT_CONTROL,
    SET_PREDICATION, CLEAR_STATE but for the context push and pop; an EVENT_WRITE or a wait in a form
    not shown, by dword 1: PIXEL_PIPE_STAT_CONTROL (0x38), a wait on a register, on the PFP or with
    a compare function other than Mesa's or the measured one; so does a flip's DCC pass. A
    rendering wait's gate is let in since `cuts-called-gate` and `-gate-flip` passed (2026-12-26),
    PIXEL_PIPE_STAT_DUMP (0x39; Mesa writes it from GFX11 on only) since `cuts-called-pixel-pipe` did,
    FLUSH_AND_INV_CB_PIXEL_DATA (0x31, the color caches written back; title I writes it, Mesa never does)
    since `cuts-called-cb-data` did.
    LOAD_CONTEXT_REG_INDEX is let in on Mesa's offset and count form (`ac_cmdbuf_cp.c:579`); a title's
    offset and value pairs passed in `cuts-called-load-cx`. Not measured by itself: a SET_BASE, INDEX_BASE or INDEX_BUFFER_SIZE of one called run used in a later one;
  - **compute**: RADV does not call IBs on compute queues (`radv_cmd_buffer.c:10254`), so the rest
    goes in a further job after the first one's fence, opened by the preamble and an IB that writes
    again the SH registers and SET_BASE the buffer had set. Their values are the GPU's: a DMA_DATA
    copies each run just before the CP reads it, and each LOAD_SH_REG_INDEX array just before its
    packet (the runs end there, and after each WAIT_REG_MEM, REWIND, EVENT_WRITE and ACQUIRE_MEM,
    behind which the CP may see an earlier write: `shows_writes`), and the worker reads the copies after
    the fence. The title's memory is not read again: an interrupt of the job has let the title reuse
    it. A cut costs three IBs there (41 a job), each such packet two more; the parts before the last
    wait carried on the CPU set no register and are not copied. What it cannot rebuild stops by name: a register
    packet under a COND_EXEC, a COND_EXEC range across the split, a DMA into registers, a packet that
    writes into its own run, a LOAD_SH_REG_INDEX changed after the hand-over, one of those four packets
    that does not end its run (in a COND_EXEC's range, or written after the hand-over). Not seen: a write by a dispatch, another
    queue or the CPU into the run the CP is in with none of them between (nothing orders it before the
    CP's read). Mesa says that packet "hangs with compute
    queues until GFX10.3" (`radv_physical_device.c:2735`), so a title's own is unproven here.
  Test: `test_agc_submit cuts` (16, 17, 33, both sides of each limit, 300; the array and the packets
  rewritten at an event, by the buffer, by a dispatch before a flush and by another queue; the stops;
  controls `m50` to `m59`). On the board, plan `tests/plans/system-cuts.tests` passed 7 of 7 on
  2026-12-26 (`captures/20261226-233914-system-cuts` to `20261226-234014-system-cuts`): releases and
  dispatches in both forms, and draws whose context state other called runs set. That run has no wait,
  flush or register array in a compute buffer of more than one job. Left with a limit: 16 DCC
  decompress passes a job, and the trace below.
- **The rendering wait** (`sdk/PROPOSAL-agc-runtime.md` 2A: "a rendering wait holds the runs
  after it until the buffer it names is off the screen"): the walk also cuts at Ariel's
  rendering-wait NOP, and the submission puts a **gate** there instead of a mark: a system IB
  with WAIT_REG_MEM (ME, memory, equal, poll interval 4) on a gate label, then PFP_SYNC_ME (the
  SDK's `ariel_cmd_wait_eop` wait). Still one submission per buffer. The worker, taking the cuts
  in order (the flips before it already submitted), polls libSceVideoOut every 100 us and writes
  the gate label once the buffer is neither the one shown nor in a flip not yet shown; after 2 s
  it opens the gate and stops the run, so the GPU is not left waiting. **The gate labels must be
  mapped uncached for the GPU** (`AMDGPU_VM_MTYPE_UC`, as RADV maps a host-set VkEvent on GFX9+:
  mesa `radv_event.c` `RADEON_FLAG_GL2_BYPASS`, `radv_amdgpu_bo.c`): with the labels heap's
  mapping the CP never saw the CPU's write and the ring timed out (`20261108-082734-system`).
  They are a 4 KiB GTT BO of their own, allocated in `agc_submit_gpu.c` with libdrm.
- **The trace** (`ARIEL_SUBMIT_TRACE=1`, plan `run-a-trace`): every packet an IB of its own after
  a WRITE_DATA of its offset to a label, and a `CS_PARTIAL_FLUSH` plus label after each dispatch;
  a stop names the packet the CP stopped at (up to 192 IBs, the kernel's limit for one GFX job:
  linux `amdgpu_cs.c:127`, `amdgpu_ring.c:58`). It found the GDS dispatch below.
- **Jumps** (`sceAgcDcbJump`, 2026-11-13, `sdk/PROPOSAL-dcb-jump.md` 1B, 2A, 3A): title C ends a
  135-dword buffer with a chained jump (mode 1) to a 26-dword buffer, its target patched by
  `sceAgcJumpPatchSetTarget_0300` before `sceAgcDriverSubmitMultiDcbs`
  (`20261113-133922-system-cq`).
  The walk follows it as AnyPS5 does (`Submission.cpp:141-226`, level 3): the packet (4 dwords,
  not predicated, IB_SIZE [19:0] not 0, the target GPU-visible for its whole size, not inside a
  COND_EXEC's range) is left out; the target is walked with the same checks and the CP's state
  carried (index size, SET_BASE, INDEX_BASE, the decompress flag). CHAIN [20] (mesa
  `amdgfxregs.h` R_3F3): the target replaces the rest of the buffer, which is not read; without
  it a call: the target, then the dword after the packet (mesa `radv_amdgpu_cs.c:662-693`, IB2).
  The runs become pieces in the CP's order, each one IB of the one submission, the cuts between
  them; any number of pieces, 2^20 dwords followed and 8 nested calls per buffer. A defect in a target
  names it ("dword N of the jump target 0x..."). Still stopping: `sceAgcCbBranch`'s
  COND_INDIRECT_BUFFER, a jump in a compute buffer (no `sceAgcAcbJump` yet), a jump under
  `ARIEL_SUBMIT_TRACE=1`. `ARIEL_SUBMIT_DUMP` writes the buffer handed over only. Test
  (`test_agc_submit`, 12 checks): a chain whose target holds a flip, a call, a chain inside a
  call give the expected IB lists; eight defects stop by name; control: the chain unchained reads
  the word after it and stops; the test against the previous `agc_submit.c` fails all 12.
- Test (`test_agc_submit.c`, 19 checks): a buffer shaped like title A's, written with Ariel's
  libSceAgc into an arena that stands for GPU-visible memory, passes (19 packets, one flip);
  eight defects each stop for their own reason (an unpatched fence, a type-2 word, a register
  array in another form, an offset outside its space, a closed port, a packet past the end, an
  unknown opcode, a release outside the arena); the control (the clean buffer) does not. Then,
  against a fake GPU, the IBs of the one submission and the order of the flip, the interrupt and
  the fence; a fence that does not signal stops; control: a mark whose label never arrives keeps
  the flip from being carried out. A rendering wait: the gate in the cut's place, three polls of
  the busy buffer, then the gate opened; a buffer that never leaves the screen stops the run
  after 2 s with the gate opened first.
- Board test (`system/test_submit.c`, plan `submit`, 27 checks): a buffer made with Ariel's
  libSceAgc in direct memory, title A's TF ring, a flip, a release with an interrupt, the second
  run at 4 mod 32 bytes: one submission of five IBs; the flip once with its arguments, after the
  writes before it; the interrupt on queue 0 with its context, after its release's write. Control:
  the same buffer with its WRITE_DATA as a NOP: the check sees the label not written at the flip
  (`20261108-072039-system`). The rendering wait (`20261108-083022-system`): WRITE_DATA to D, the
  wait (buffer reported busy for 50 ms), WRITE_DATA to E: through 311 polls D was written and E
  not; the gate opened at 50.08 ms and the buffer was done 67 us later, E written. Control: E
  written before the wait is seen during the hold.
- **The title's buffer as an IB, measured** (`tests/agc/agc_cs --odd-ib`, `20261108-064341-part2`):
  title A's buffer starts 16 bytes past a 32-byte boundary and is 298 dwords; mesa gives the CP
  only IBs at 256-byte boundaries padded to 8 dwords (`ac_gpu_info.c`; the kernel reports
  `ib_start_alignment` 32), and Ariel cannot pad the title's memory. One amdgpu submission of two
  IBs, an 8-dword NOP IB then a 7-dword IB at 16 mod 32 whose last packet is a label write: the
  kernel takes it and the label is written, so the CP ran the second IB to its last dword; the
  control (the write as a NOP) leaves the label. No kernel message. The system's preamble can
  be the first IB of the submission and the title's buffer the second, where it lies.
