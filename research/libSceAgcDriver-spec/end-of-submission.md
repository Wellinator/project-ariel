# libSceAgcDriver: the end-of-submission event (title E, 2026-11-30)

Part of [`research/libSceAgcDriver-spec.md`](../libSceAgcDriver-spec.md) (the index): the
queue-0 graphics-core event Ariel raises at the end of each submitted DCB.

## The facts and their evidence

- **Observed** (title E's renderer, disassembly): id 0, null udata; each DCB ends with a WRITE_DATA
  of 1 (2 dwords, write confirm) to a 64-bit label, no release asks for an interrupt; it waits with no
  timeout until the label reads 1, never reading the event's data. No event: asleep after its first
  worker buffer (9 frames, board); an event per buffer (diagnostic): 250 buffers, 234 wakes in 30 s.
- **Not established by any source**: AnyPS5 6c1efc7 raises the event only for a title RELEASE_MEM
  with an interrupt INT_SEL (not 0, not 3), its SubmitDcb adds no release, flips raise no graphics
  EOP event (its note citing the 13.60 kernel); nothing documents a driver-added end-of-submission
  interrupt either way. Title A waits 500 ms at most, so never showed it.
- **INT_SEL 3 is no interrupt** (resolved 2026-11-30). It is SEND_DATA_AND_WRITE_CONFIRM: the
  data is written after the write confirm and no interrupt is sent (mesa `sid.h`
  `EOP_INT_SEL_SEND_DATA_AFTER_WR_CONFIRM`, RADV `radv_write_timestamp`;
  `sdk/include/ariel/cmdbuf.h` `RELEASE_MEM_INT_SEL_DATA_CONFIRM`), and AnyPS5 treats it like 0
  (above). Until then `system/libs/agc_submit.c` took every non-zero INT_SEL as an interrupt, so
  a title release with INT_SEL 3 made a cut and a queue-0 event with its dword 7 as context. Now
  it is no cut, is not counted in "release(s) with an interrupt", and its data is written as for
  INT_SEL 0. INT_SEL 1, 2 and 4-7 are unchanged (no source to change them).

## Ariel's choice, an inference from title E (to confirm on a PS5)

- The driver ends each submission with its own end-of-pipe interrupt (it retires it), delivered as
  the queue-0 event. `system/libs/agc_submit.c` `run_job` calls `ariel_agc_eos_event(0)` once per
  graphics buffer after its last part's fence, an end-of-pipe release with the GL2 write-back
  behind the title's packets (linux `gfx_v10_0_ring_emit_fence`), so its label is visible first.
- It is raised also after a buffer whose own releases raised events: the console's driver retires
  every submission.
- Context 0: the system's release carries no title context (not established; title E does not
  read it).
- **Two interrupts pending before a wait.** A title release's interrupt (context X) and the end
  event can both arrive before the waiter takes the event; EV_CLEAR reports one event. What the
  console reports then is **not established**. Ariel keeps the title's context: the end event
  (`ariel_agc_eos_event`, `system/libs/agc_driver.c`) writes its data only when the event is not
  pending, because the title's context is the one a title can read (`sceAgcDriverGetEqContextId`);
  a title release's interrupt still writes its data as before. Title A (which imports
  GetEqContextId, waits on the queue-0 event and ends its buffers with an interrupt release) was
  **not rerun** on the board after this change.

## Tests

- `system/test_agc_submit` "end of submission": one buffer with no interrupt release, one event
  after its fence; two buffers, two. Control `AGC_EOS_MUTATION=1` (`test_agc_submit_m2`, in
  `make -C system check`, exactly 2 bad lines): the event left out.
- `system/test_agc_submit` "INT_SEL 3": a buffer ending with a RELEASE_MEM INT_SEL 3 (64-bit 1 to a
  label, context 0x77) is one IB with no mark, its label written, only the end event (context 0),
  no event with 0x77. Control `AGC_ISEL3_MUTATION=1` (`test_agc_submit_m3`, in `make -C system
  check`, exactly 2 bad lines): INT_SEL 3 taken as an interrupt again (a cut, `I0,0x77`).
- `system/test_agc_driver` "end of submission": alone, data 0 (queue 0, context 0); after a release's
  interrupt with context 0x4321 and no wait between, one event that still carries 0x4321. Control
  `AGC_EOS_MUTATION=2` (`test_agc_driver_m2`, in `make check`, exactly 2 bad lines): the pending
  context overwritten.
- `system/test_submit` (board, plan `submit`): one end event for the interrupt buffer, after its
  interrupt. Not run on the board for this change.

## Open

- An empty DCB (`dw_num` 0) returns 0 in `submit()` before it is queued and raises no event. What
  the console does for it is not established.
- Compute queues: AnyPS5 raises title-release events on compute queues too, and Ariel's compute
  path already does (`cq_part`, unchanged here). An end-of-submission event on compute queues is
  not raised: no source, and no title waiting for one is known.
- The event's context on the console, and whether the kernel packs other fields into its data for
  the driver's own release (not measured).
