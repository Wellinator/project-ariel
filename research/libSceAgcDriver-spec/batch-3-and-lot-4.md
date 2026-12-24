# libSceAgcDriver specification: batch 3 (title H) and lot 4 (title A and C's job manager)

Part of the [libSceAgcDriver specification](../libSceAgcDriver-spec.md) (index).

## Batch 3, title H (2026-11-09)

### sceAgcDriverGetTFRing

- NID `e-YMQ+2tj9M`. `int f(uint64_t *base, uint32_t *size)`: the ring `sceAgcDriverSetTFRing`
  recorded, 0 answered (AnyPS5 `State/src/Configuration.cpp:38`). Before a title sets one, the
  console's default, `0xff0000000` and 128 KiB (AnyPS5 note `libSceAgcDriver.md:338`, measured by
  a third party). A null pointer stops (AnyPS5 throws).
- **Title H** sets its ring, reads it back and goes on only when both words are the ones it set
  (`eboot.bin+0x271cc3`, `+0x272007`: its base and `0x1b000`).

### sceAgcDriverGetWaitRenderingPacketSizeInDwords, sceAgcDriverWaitUntilSafeForRendering

- NIDs `0MtUJ3BpGhE`, `u8BkdHb1+Po`. `u32 f(void)`; `u32 f(u32 **cmd, u32 capacity, u32 mode, u32
  handle, int index)` (AnyPS5 `Submit/src/Dcb.cpp:97-99, 141-151`, level 2, no other source): the
  driver-level form of `sceAgcDcbWaitUntilSafeForRendering`, the packet written at `*cmd` and the
  cursor moved past it.
- AnyPS5 answers 4 dwords and writes a NOP of its own. Ariel writes its own rendering wait
  (`agc_private.h`, also 4 dwords), the packet its submission already holds work behind, and
  answers 0. A port not open gets it too, as AnyPS5 (the submission's wait finds no busy buffer
  there). Stops where AnyPS5 throws: a null cursor, a capacity under 4, a mode other than 0, an
  index out of 0..15.
- **Title H** stores both in its driver's table of function pointers (`eboot.bin+0x27162d`,
  `+0x27163b`); the run so far has not called them.
- Test (`test_agc_driver.c`, 48 checks): the default before a ring, the title's ring after (with
  H's 0x1b000) and the control that it is not the default; the packet word for word, the cursor,
  nothing past; three stops and a control that does not stop.

## Lot 4, title A and C's job manager (2026-11-09)

The libSceAgcDriver imports of `libSceJobManager.prx`, a module titles A and C ship, and the two
multi-submits their executables import too (`research/import-coverage/table.md`, the recount). The
companion libraries the same module imports are in `system/libs/razor_cpu.c` (libSceRazorCpu
`sceRazorCpuJobManagerDispatch`, `Job`, `Sequence`: 0, no profiler attached; AnyPS5
`libSceRazorCpu/Export.cpp:15-40`) and `system/libs/ulobjmgr.c` (`_sceUlobjmgrRegisterObject`:
object 0, kind 0 or a null id 22, else id 0 and 0; `_sceUlobjmgrUnregisterObject`: id 0x4000 or
over 22, else 0; AnyPS5 `ulobjmgr/Export.cpp:12-33`; plain errno values, as AnyPS5 returns them).
Both are rank 6, one emulator alone (stated 2026-11-13, C5): that a console with no profiler
attached answers 0 is AnyPS5's reading, not a measurement.
`sceAgcDriverSubmitAcb` and `sceAgcDriverSubmitMultiAcbs` (compute queues): next section.

### sceAgcDriverSubmitAcb, sceAgcDriverSubmitMultiAcbs (2026-11-12)

- NIDs `gSRnr79F8tQ`, `HF3YllT3mXU`. `int SubmitAcb(u32 queue, const Packet *packet)`, the packet
  of `SubmitDcb`; `int SubmitMultiAcbs(u32 queue, u32 *const *addrs, const u32 *sizes_dw, u32
  count)` (AnyPS5 `6c1efc7` `Submit/src/Acb.cpp:13-27`, `Dcb.cpp:16-32`, level 3).
- Queues: `SubmitAcb` takes `0x20 <= queue < 0x59`, `SubmitMultiAcbs` `0x20..0x57`
  (`SubmissionRing.hpp:12-13`); any other stops the run (AnyPS5 throws; on a PS5 queue `0x1F`
  faulted, their measurement). `SubmitMultiAcbs` answers 0 for count 0 before it looks at the
  queue; a null array, or a null buffer with a size, stops. Flags other than 0 stop, an empty
  buffer answers 0, as in `SubmitDcb`.
- The walk with the compute flag (`sdk/PROPOSAL-compute-queue/proposal.md`, Concretely 4): the packets of
  Ariel's `Acb*` writers and the shared `Cb*` ones pass to the usual checks; draws and their index
  state, context registers, `CLEAR_STATE`, `CONTEXT_CONTROL`, `PFP_SYNC_ME`, a `WAIT_REG_MEM` on the
  PFP (mesa `sid.h:95`), the flip and the rendering wait stop by name; so does any packet no
  compute buffer has carried yet. `SET_UCONFIG_REG` passes only for the thread-trace tag
  `SQ_THREAD_TRACE_USERDATA_2/3` (uconfig `0x342`), which the console's own `sceAgcAcbWaitRegMem`
  words write on this queue.
- Carried out: each title queue is its own stream with its own worker (2A); one submission per
  buffer of the compute preamble, the title's runs and a mark after each interrupt release; each
  mark raises the event of that queue (`ariel_agc_eop_interrupt(queue, context)`: the event id is
  the queue). A cut or the fence not reached in 2 s stops the run, printing the buffer's
  `WAIT_REG_MEM`s with the value at each address (3A, a deviation).
- The GPU side (`agc_submit_gpu.c`, 2026-11-12, option 1B; not run on the board yet): each title
  queue is an amdgpu context of its own on compute ring 0, made on its first buffer, with the
  title's memory and GDS; the preamble IB is `ACQUIRE_MEM` over all memory then the compute
  preamble; the marks are end-of-pipe `RELEASE_MEM`s into the queue's own labels. For each
  queue's first four buffers the log prints the value at each `COPY_DATA` destination once the
  buffer is done (C's GPU clock calibration). Board runs: `tests/plans/system-cq.tests`, only with
  the author present.
- **A wait across queues that outlasts the limit (title D, 2026-11-23, read from its code and one
  log; no fix yet).** Its engine gives every command queue a fence: two 8-byte labels in direct
  memory, both written by the GPU and by nothing else (`eboot.bin+0x73e4310` makes them and the
  CPU stores 0 once; the queue's index counts from 0, `+0x73e41b0`, `+0x74a8d31`). Each list a
  queue submits ends with `sceAgcCbReleaseMem(0x28, 0, 1, 3, label1, 2, value, 0, 1, 2, 0xcafe)`
  and the same with cache policy 0 on label2 (`+0x60a6c30`; 0x28 is BOTTOM_OF_PIPE_TS, mesa
  `sid.h`); the CPU polls label1 (`+0x60a7930`). A list that depends on another queue's list
  starts with `sceAgc{Acb,Dcb}WaitRegMem(size 1, function 5, label2 of that queue, value, mask
  all ones, 400)` (`+0x6094640`, `+0x6095144`): WAIT_REG_MEM64, function 5 = greater or equal
  (mesa `sid.h:93` `WAIT_REG_MEM_GREATER_OR_EQUAL`). The value is given out while the other
  list is still being recorded, so on the console a queue may sit at such a wait until another
  thread submits that list; nothing bounds it there. Compute lists go to queue 0x3d (index
  below 2) or 0x45, the others to `sceAgcDriverSubmitDcb`. Run `ao2q`: queue 0x3d's buffer #7
  (64 dwords: the wait, then its own fence) waited for value 1 of queue index 0's fence, the
  first list that queue would ever submit; the 2 s limit stopped the run, the job stayed on the
  ring with nothing left to release it, and the kernel reset the ring at its own timeout
  (linux `amdgpu_drv.c`, `lockup_timeout`: 10000 ms for all jobs by default). What the log
  cannot say (it prints a queue's first three buffers only): whether queue index 0's list had
  been handed to Ariel. Options: `sdk/PROPOSAL-compute-queue/amendment-2.md`, "Amendment 2" (proposed
  2026-11-23, not decided: the wait carried out on the CPU by the queue's worker).
- **The same wait, answered (2026-11-23, runs `holdw`, `qz1`, `qz2` with `--hold-waits`, and
  more of the title's code).** The engine's queue object (vtable `eboot.bin+0x9e06808`):
  `Execute(list)` `+0x60a6c30`, `Signal(fence, value)` `+0x65365c0` (kept in a table of the
  queue, `+0x120`, and written as the acquire and the two releases into the next list that queue
  executes), `Wait(fence, value)` `+0x60a7230` (kept at `+0x370` unless the fence already reads
  the value, and written as the `WaitRegMem` into the next list begun on that queue,
  `+0x6094f43`; a wait on the queue's own fence is skipped, `+0x6094670`). A queue's own fence
  is made in its constructor (`+0x653408a`, the device's slot `+0x68` = `+0x73e4310`) and its
  index counts from 0 (`+0x74a8d31`, `+0x73e41ec`). Compute lists go out through one thunk
  (`+0x49f0`: queue id `(low byte * 8 + 0x20) | high byte` of 0x503 or 0x504, so 0x3d and 0x45),
  the others through `sceAgcDriverSubmitDcb` or `sceAgcDriverAgrSubmitDcb` (`+0x4910`); the
  device's present builds and submits a buffer of its own (`+0x73e1120`). The title binds every
  submit function; the 11 libSceAgcDriver functions it leaves to traps are resource queries.
  Observed (run `qz1`, every buffer printed): queue 0x3d's buffers release index 1's fence with
  their own number, queue 0x45's releases index 2's, the 275 graphics buffers release the
  fences of three later queues (each also a label of its own, at `+0x18` of a page); nothing
  releases index 0's. So queue index 0 had begun its first list and not executed it. Why: the
  thread that goes on to it ("RenderThread") maps over its own mappings meanwhile, and Ariel's
  wait for an idle GPU before such a map (`kernel_direct.c` `wait_if_replacing`, 2 s at most;
  removed on 2026-12-07, `sdk/PROPOSAL-vm-unmap-sync/proposal.md` Amendment 1)
  ran out every time, the held buffer being the one queued: 10 maps in the 20 s of the hold.
  The console has no such wait. Fixed for the held case (below); run `qz2` then goes on to the
  title's first draw calls and stops at `sceAgcDcbContextStateOp_0100` operation 3, queue
  index 0's list still not handed over (whether it comes is not seen yet). Not read: which
  kind queue index 0 is.
- **`ariel-run --hold-waits` (2026-11-23; a diagnosis, off by default, not the console's way and
  not the amendment's design; board runs `holdw`, `qz1`, `qz2`, no ring reset).** With it the walk's record of a buffer's waits
  on memory and of its last eight writes of data to memory (`RELEASE_MEM` with data select 1 or
  2, mesa `sid.h:165-166`, or 3 the timestamp, value not known; `WRITE_DATA` to memory) is
  printed, one line per buffer of every queue, and a buffer whose first wait on memory does not
  hold (`(value & mask) <function> reference`; the functions as AnyPS5 `Pm4.cpp:599-613` reads
  them, level 3) is kept by its queue's worker until the CPU reads a value that meets it, or
  until a buffer whose release to that label meets it has finished on its queue; then the buffer
  is submitted whole and unchanged. After 20 s held the run stops by name with every queue's
  state, the label's last release handed over and finished, and the label released with it by
  the same buffer with the same value (a fence's other label); nothing of the held buffer was
  submitted. A buffer that writes the label before its own wait is never held. What it does not
  do: cut the buffer (what precedes the first wait runs after it), look at later waits, or
  change anything with the option off. `test_agc_submit` `hold_tests()` (32 checks). While a
  queue's first buffer is held, a wait for an idle GPU before a change of the title's memory
  (`ariel_agc_submit_idle`, removed on 2026-12-07 with the wait itself,
  `sdk/PROPOSAL-vm-unmap-sync/proposal.md` Amendment 1) did not count that queue's buffers (2026-11-23, title D above):
  nothing of them is on the GPU, and the thread that waits may be the one whose next buffer
  releases the label; the memory then changes under a buffer submitted later, as on the console,
  where the buffer sits at its wait while the title maps. The wait at the end of a run is
  unchanged. Two bounds to know when reading its report: only the first 256 buffer lines are
  printed whatever they hold, and the record of labels keeps 64 (titles whose every buffer
  releases a label of its own fill it; "no buffer handed over so far releases it" is then not
  proof).

### sceAgcDriverSubmitMultiDcbs, sceAgcDriverAgrSubmitMultiDcbs

- NIDs `6UzEidRZwkg`, `+T8Xo6LtFJI`. `int f(u32 *const *addrs, const u32 *sizes_dw, u32 count)`
  (AnyPS5 `Submit/src/Dcb.cpp:16-32, 158-170`, level 3): count 0 answers 0; else buffer i goes
  through `sceAgcDriverSubmitDcb({addrs[i], sizes_dw[i], flags 0})`, in order, and the call
  answers 0. A buffer of 0 dwords is skipped (as `SubmitDcb` skips it). A null array, or a null
  buffer with a size, stops the run (AnyPS5 throws). The Agr form is the same call.

### The debug side: validation, capture, trace, shader debugging

- A retail system has none of them (AnyPS5 `Unimplemented.cpp:10, 21-53`,
  `State/src/Status.cpp:10-40`, level 3): `sceAgcDriverIsSubmitValidationEnabled`,
  `IsCaptureInProgress`, `IsTraceInProgress` answer false; `SetValidationErrorOutputFrequency`,
  `Set/GetSubmitValidationMode`, `Set/GetSubmitValidationConfig`, `RequestCaptureStart`,
  `RequestCaptureStop`, `TriggerCapture` answer 0x8A6C1000 (AnyPS5's `DEBUG_UNAVAILABLE`) and
  write nothing. `sceAgcDriverGetShaderDebuggingStatus` answers 1: AnyPS5 gives the value no
  meaning, and what the console answers is not known (to observe when a title reads it).

### sceAgcDriverRegisterWorkloadStream, sceAgcDriverUnregisterWorkloadStream

- NIDs `3AyTaWcF-H8`, `n5ElQVYsU1A`. `int f(u32 id, const void *stream)`, `int f(u32 id)` (AnyPS5
  `Resource/src/Registration.cpp:11-15, 53-60, 88-94`, level 3): ids 1 to 31. Register: an id
  outside them or registered already 0x8A6C0033 (`WORKLOAD_STREAM_INVALID_ID`), checked before a
  null stream 0x8A6C0035; else the id is marked and 0. Unregister: an id outside them 0x8A6C0033,
  one not registered 0x8A6C003A, else 0. Only the set of ids is kept; no profiler reads streams.

**Tests.** `test_agc_driver` (74): the debug answers and that nothing is written, the stream ids'
edges, the order of the checks, a register after an unregister. `test_agc_submit` (28): a
multi-submit of [buffer, null of 0 dwords, buffer] gives exactly two submissions whose GPU log is
the single submission's twice; count 0 submits nothing; a null array stops; control: the same list
with the null entry given 5 dwords stops, so the pass is the size-0 rule's. `test_kbatch3` (154):
the RazorCpu and ulobjmgr answers.
