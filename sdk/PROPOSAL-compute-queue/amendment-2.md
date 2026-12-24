# Proposal: the title's compute queues, amendment 2

Part of [the proposal of the title's compute queues](../PROPOSAL-compute-queue.md). "The facts table at the top" is the one in [proposal.md](proposal.md). Amended by [amendment-3.md](amendment-3.md) (the GL2 write-back while a wait carried on the CPU misses, 2026-12-07).

# Amendment 2: a wait on memory across queues (2026-11-23)

Status: **approved 2026-11-24** (the author: "prossiga com a recomendação", after asking for the
recommendation and its cost): W-A, W2-a, W3 left on the GPU, W4-a, and the diagnosis run meanwhile
(5). **W3 superseded 2026-12-22**: a wait whose operation is not 0 stops the run by name at
submission ("W3, superseded", after "To decide"). **Built 2026-11-24 (review PASS): "Concretely" items 1-4; `--hold-waits` removed;
the board run (item 5) pending.** Decided while building, recorded in `docs/PS5-ALIGNMENT.md`: a
jump, COND_EXEC or SET_PREDICATION ends the opening (the list read literally); a predicated wait
and one on memory space 2 or 3 stay on the GPU; the part after a wait goes once the part before
has fenced; the thread-trace tag before a wait is a job of its own. The cost as told to the author: "The cost, as estimated at approval", at the end. Why it was decided now: title D started from the launcher (no `--hold-waits`, run
`launcher1`) stopped at this wait after 269 s and the kernel reset ring `comp_1.1.0`. Before
approval it read: proposed 2026-11-23, waiting for the author. What
exists is a diagnosis, off by default: `ariel-run --hold-waits` (`system/libs/agc_submit.c`, "The
held waits"; `system/test_agc_submit.c` `hold_tests()`), written so that title D's next board run
leaves no job waiting on the GPU whichever option is taken. It is W-A's precursor, not W-A: it
does not cut the buffer, it holds it whole (below, "The diagnosis and what it is not"). It
changes no public SDK function; it would change how the system's submission carries a title's
`WAIT_REG_MEM` (rule 4: the submission model).

Why now: title D's first cross-queue wait ended in a GPU ring reset by the kernel (run `ao2q`,
2026-11-23). Option 3A's 2 s stop names the wait but does not take the job off the ring, and
under amdgpu no wait on the GPU may outlast the scheduler's timeout.

### Facts

| Fact | Level, source |
|---|---|
| Title D's engine gives every command queue a fence of two 8-byte labels in direct memory, written by the GPU only: each list a queue submits ends with two `RELEASE_MEM` (BOTTOM_OF_PIPE_TS, a 64-bit value), one per label. A list that depends on another queue's list opens with a `WAIT_REG_MEM64` on that queue's second label, function 5 (greater or equal), mask all ones, reference = the value that list will release. The reference is given out while the other list is still being recorded, so the waiting list may be handed over first: the wait then lasts until another CPU thread submits | 2, the title's code and one log, `research/libSceAgcDriver-spec/batch-3-and-lot-4.md`, "A wait across queues"; function 5: 1, Mesa 26.2.6 `src/amd/common/sid.h:93` |
| On the console that wait has no limit known to us: the CP holds the queue at the packet. A hardware queue per title queue (the numbering's shape, an inference) means one queue's wait holds no other | 3 and the inference: the facts table at the top; `docs/PS5-ALIGNMENT.md` row "A title's compute buffer ... stops the run after 2 s" |
| In Ariel the buffer goes to the kernel as it is: one amdgpu job per title buffer, the title's `WAIT_REG_MEM` inside it. A wait on memory is recorded by the walk (address, function, reference, mask) only to be printed at a stop | 1, `system/libs/agc_submit.c` `walk_buf()` (`OP_WAIT_REG_MEM`), `run_cjob()`, `print_waits()` |
| The kernel gives every ring's scheduler a job timeout: 10000 ms by default for graphics, compute, SDMA and video alike. The module parameter `lockup_timeout` changes it, per kind (`[GFX,Compute,SDMA,Video]`); it is read-only once the module is loaded (mode 0444), and a negative value means no timeout and taints the kernel | 1, linux v6.18.62 (the image's kernel) `amdgpu_device.c:4359-4420` (default `:4370`, negative `:4383-4386`), `:3120-3147` (one value per ring kind into `drm_sched_init`), `amdgpu_drv.c:354-373` |
| The timer starts when a job is put on the hardware ring and runs while any job is pending there; with `MAX_SCHEDULE_TIMEOUT` it is never armed | 1, v6.18.62 `drivers/gpu/drm/scheduler/sched_main.c:403-410, 501-508, 1254-1261` |
| When it fires the kernel does not ask why the job is not done: `amdgpu_job_timedout()` tries a soft recovery (gfx10 has none: `gfx_v10_0.c` sets no `soft_recovery`), prints `ring %s timeout`, then resets the ring (`gfx_v10_0_reset_kcq` for a compute ring: the queue unmapped through the KIQ, re-initialised, mapped again), raises the device's reset counter and sends the "wedged" event. A job at a `WAIT_REG_MEM` is, to the kernel, a hang | 1, v6.18.62 `amdgpu_job.c:88-185` (the recovery `:113-119`, the message `:122`, the ring reset `:132-147`), `amdgpu_ring.c:456-483`, `gfx_v10_0.c:4957-4962, 9585-9650, 9928`; the board: run `ao2q`, `ring comp_1.1.0 timeout`, "Ring ... reset succeeded", "device wedged, but recovered through reset" |
| Nothing takes a job off a ring once it is there. Destroying its context kills only the jobs still in the entity's queue (`drm_sched_entity_kill` pops that queue); a job already handed to the hardware leaves by finishing or by the timeout's reset. A reset on request exists only in debugfs (`amdgpu_gpu_recover`, the whole GPU) | 1, v6.18.62 `amdgpu_ctx.c:519-547` (`amdgpu_ctx_do_release` -> `drm_sched_entity_destroy`), `scheduler/sched_entity.c:232-270, 356-360`, `amdgpu_fence.c:1045-1109` |
| What the 2 s limit protects: the run ends by name, with the buffer's waits and the value at each; the gates of a rendering wait are opened first, so those leave the ring. What it does not: a title's own wait stays on the ring with nothing left to release it, and the kernel's reset follows about 8 s later. What that reset costs the other contexts (the launcher's) was not observed (the run was headless) | 1, `agc_submit.c` `job_stop()`, `ariel_agc_submit_open_gates()`; the board: `ao2q` |
| The CPU cannot release a title's wait at a stop the way it opens a gate: the CP sees a CPU write only through a GPU mapping made with `AMDGPU_VM_MTYPE_UC`, which the gates' own labels have and the title's memory has not | 1, the board: `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md` "A WAIT_REG_MEM on memory sees a CPU write only through an uncached GPU mapping" (2026-11-08); `agc_submit_gpu.c:121-130`; no `MTYPE` flag in `kernel_direct.c` |
| The other direction is what Ariel already relies on: the worker reads on the CPU the labels the GPU writes (every mark, the title's own CPU poll of its first fence label). **Not observed:** whether the CPU sees at once a release the title makes with cache policy 0 (`RELEASE_MEM` dword 1 bits 25-26; title D releases the label its GPU waits read with policy 0 and the one its CPU polls with policy 3). Mesa's `ac_emit_cp_release_mem` leaves dword 1's upper bits to its caller's `event_flags`; what RADV passes there was not read. **Answered 2026-12-07 for a write that stays in the GL2** (the board, `system/label_vis_probe.c`): a title's `WRITE_DATA` through the GL2 into its memory (MTYPE NC) is not seen by the CPU while its job waits, until a GL2 write-back; any compute job with Ariel's preamble makes it visible in 0.11-0.29 ms. The cache policy of a title's `RELEASE_MEM` is still not decoded. What is done about it: [amendment-3.md](amendment-3.md) | 1 for the first sentence (`agc_submit.c` `run_job()`); the open point: none, the diagnosis reports it (below); Mesa 26.2.6 `src/amd/common/ac_cmdbuf_cp.c:454-478`; the answer: `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, `research/label-visibility-to-the-cpu.md` "Results" |
| A CPU read of a label in VRAM is slow per byte and small: the CPU reads VRAM at 107 MB/s on this board; a poll reads 4 or 8 bytes | 1, `sdk/PROPOSAL-direct-memory-placement.md` (the `bench_cpumem` row) |
| `WAIT_REG_MEM` (0x3c, 7 dwords: 32-bit reference and mask) and `WAIT_REG_MEM64` (0x93, 9 dwords: 64-bit): dword 1 bits 0-2 the function, bits 4-5 the space (1 memory, 0 a register), bit 8 the PFP; the last dword the poll interval. The functions: 0 always, 1 <, 2 <=, 3 ==, 4 !=, 5 >=, 6 >, 7 never, on `(value & mask)` against the reference. Ariel's writers always write the memory space and refuse function 7; the title's bits 6-7 ("operation", from `sceAgc*WaitRegMem`'s argument) are written as given and their meaning has not been read (read since: "W3, superseded") | 1, Mesa `sid.h:90-95`, `ac_cmdbuf_cp.c:90-102`; 0x93: PAL (as in `agc_cb.c:763-790`); the functions: 3, AnyPS5 `6c1efc7` `Execution/src/Pm4.cpp:599-613`, Mesa names 3, 4, 5; `system/libs/agc_cb.c:793-829` |
| One graphics job opens with `CLEAR_STATE` and the system's preamble; one compute job with `ACQUIRE_MEM` and the compute preamble. Between two jobs of one context another context may run on the same ring (the launcher on the graphics ring; another title queue's context on the same kernel compute queue, 1B). So a buffer cut in two jobs keeps no register state across the cut unless the system restores it | 1, `agc_submit.c` (the header comment, "One submission and not one per run"), `agc_submit_gpu.c`; `amdgpu_ctx.c` (the facts table at the top) |
| A queue holds 8 buffers; a title thread that hands over a ninth waits until one is carried out. With the first buffer at a wait the queue backs up. Whether the console's submit call ever blocks is not known | 1, `agc_submit.c` `QUEUE_LEN`, `enqueue()` |
| Run `ao2q`: the waiting buffer (queue 0x3d, #7, 64 dwords) holds its wait at dword 12 and then its own fence: what precedes the wait is at most 8 dwords, not read yet. Title C's calibration buffer is four waits, each followed by a `COPY_DATA` of the GPU clock: no register state at all | 2, the log; `sdk/PROPOSAL-compute-queue/proposal.md`, "What is needed" |

### Options

#### W. Where a title's wait on memory is carried out

- **W-A. On the CPU, by the queue's worker (recommended).** The walk cuts the buffer at a wait on
  memory: the packet itself does not go to the GPU (as a followed jump does not), the pieces
  before it are one kernel job, submitted first, and the worker then polls the label (a CPU read
  of the title's memory at the worker's 50 us step) until `(value & mask) <function> reference`
  holds, and submits what follows. A buffer at a wait is on no ring: the kernel has nothing to
  time out, another title queue that shares the hardware queue is not held (1B's deviation gets
  smaller), and a stop leaves nothing behind.
  - *Which waits.* `WAIT_REG_MEM` and `WAIT_REG_MEM64` with the memory space, functions 0 to 6,
    any mask; the 32-bit form reads 4 bytes, the 64-bit form 8. The poll-interval dword is not
    used (the worker's step replaces it). A wait on a register stays on the GPU (the CPU cannot
    read it; none seen in a title, Ariel's writers do not write one). A wait with operation bits
    other than 0 stays on the GPU until those bits are read from a source (W3; superseded
    2026-12-22: it stops by name). Function 7 stops
    by name (it never ends).
  - *How far the cut reaches (W2).* A cut makes two jobs, and register state does not cross jobs
    (facts). **W2-a (recommended): the buffer's opening only**: the waits that come before the
    title's first packet that sets or uses register state (anything but NOP, the thread-trace
    tag, a wait, `COPY_DATA`, `WRITE_DATA`, `RELEASE_MEM`, `ACQUIRE_MEM`, `EVENT_WRITE`,
    `DMA_DATA`, `COND_WRITE`, `ATOMIC_MEM`). Title D's cross-queue wait and title C's four are
    there. A wait after state stays on the GPU as today, under the 2 s limit. W2-b: every wait,
    the worker restoring before the second job each register the buffer wrote before the cut (a
    shadow of the SH bank for a compute buffer; of the context, SH and uconfig banks and the
    index and base state for a graphics one): exact everywhere, a large piece of new state
    tracking, built when a title's stop names a wait after state.
  - *Order against the console.* What precedes the wait has been handed to the GPU before the
    worker looks at the label, as the CP has read it before it reaches the wait; the worker does
    not wait for that job's fence first, as the CP does not wait for the pipeline. A buffer that
    releases a label and then waits for it works: its first job writes it. Once the CPU sees the
    wait hold the rest runs without looking again, as the CP goes on once it has seen it.
  - *Cost.* Latency: the 50 us poll step, then one submission (ioctl, scheduler, ring) where the
    console's CP goes on within its own poll interval; title C's whole buffer took 227 and 289 us
    from submission to fence on this board. Jobs: one more kernel job per wait that has packets
    before it (title C's calibration: up to five small jobs where there is one, once at start;
    title D's: none or one). A label in VRAM costs a slow 8-byte read per poll (facts).
  - *The graphics queue too.* `sceAgcDcbWaitRegMem` gets the same rule: title D's graphics
    context waits on another queue's fence label (the log), and the kernel's 10 s applies to the
    graphics ring as well. The rendering wait's gate is the other arrangement and stays: there
    the condition is one only the CPU knows, the wait is the system's own packet on a label of
    its own (mapped `MTYPE_UC`), it sits after state inside one job, it is bounded by 2 s and
    opened at every stop.
  - *The limit (W4).* The 2 s limit stays for what is on the GPU (a job's cuts and fence). For a
    buffer the worker holds: **W4-a (recommended): no limit, as on the console**, and not silent:
    a line when a hold passes 2 s, one every 10 s after, the held buffers and every queue's state
    in the run's summary and at any stop. W4-b: a watchdog (20 s, the diagnosis's value) that
    stops by name with every queue's state. Either way no job is on the ring.
  - *The queue's length.* With a queue held its title threads may block at the ninth buffer.
    Kept at 8 and reported (the count of blocked threads) until a title shows it matters.
- W-B. The wait stays on the GPU and the kernel's timeout is raised or turned off for compute
  (`amdgpu.lockup_timeout=10000,-1` on the image's command line). Not recommended: it is set
  when the module loads, for every process, and turns off the kernel's recovery for a shader
  that really hangs on that ring (the board then needs a power cycle; a tainted kernel); it does
  not cover Bazzite, where the bench also runs; a title's graphics waits would need the graphics
  ring's timeout off as well, the launcher's ring; and a job waiting for ever still holds its
  hardware queue against the other title queues placed on it, and outlives the process that
  made it (nothing takes it off, facts), a dead queue until the next reset or reboot.
- W-C. Today's submission, the job cancelled at the 2 s stop. There is no way: the kernel has no
  call that takes a job off a ring (facts); destroying the context does not; the CPU cannot
  satisfy the wait by writing the label, because the CP does not see CPU writes to the title's
  memory (facts), and mapping all the title's memory uncached for the GPU to make that possible
  would change how every title read behaves. So W-C is today's behaviour: a ring reset after
  every such stop.

### The diagnosis and what it is not

`ariel-run --hold-waits` (off by default; with it off the submission is unchanged, tested):

- one line per buffer of every queue that holds a wait on memory or a write of data to memory
  (its waits: address, function, reference, mask, the value now; its last `RELEASE_MEM` with
  data and `WRITE_DATA`: address, value); 256 lines in full, then each 64th buffer whose first
  wait does not hold;
- a buffer whose **first** wait on memory does not hold is kept by its queue's worker, which
  polls the label on the CPU and submits the buffer **whole and unchanged** once it holds (the
  title's packet stays in it and passes on the GPU at once), or once a buffer that releases that
  label with a value meeting the wait has finished on its queue; the log says which of the two
  ended the hold, which is the observation the cache-policy fact above lacks. A buffer that
  writes the label itself before the wait is never held;
- after 20 s held the run stops by name: every queue's state, the label's value, its last
  release handed over and finished, and the label released with it; nothing of the buffer on
  the ring.

It is not W-A: the buffer is not cut, so what precedes the first wait runs after it (not the
console's order); only the first wait is looked at; and the title's wait packet is evaluated
again by the GPU (harmless for a fence that only grows, not exact for a value that may change
back). `system/test_agc_submit.c` `hold_tests()`: 32 checks, controls a label that already
holds, a release that does not meet the wait, a buffer that writes its own label. If W-A is
approved the option is removed in the commit that lands it (no dormant second path, as F2 A).

What its board runs showed (2026-11-23, title D, `research/libSceAgcDriver-spec/batch-3-and-lot-4.md` "The same
wait, answered"), a fact W-A has to carry whichever way W4 goes: **a buffer held at a wait must
not count for Ariel's wait for an idle GPU** (history: that wait, `ariel_agc_submit_idle`, was
removed on 2026-12-07, `sdk/PROPOSAL-vm-unmap-sync/proposal.md` Amendment 1; it was asked before
`sceKernelMunmap`, a fixed map over a mapping, a batch unmap and a display buffer's move; 2 s
at most; the console has no such wait). The title's render thread maps over its own mappings
between handing over the waiting buffer and the list that releases it: with the buffer counted
every such map took the full 2 s and the releasing list did not come in 20 s. Built for the
held case under the option (the queues of a held buffer are left out; test and control in
`hold_tests()`); the end of a run still waits for everything. With the option off (W-C, today)
the buffer is on the ring and the same maps wait 2 s each before the stop.

### Where this differs from the PS5 (with W-A, W2-a, W4-a)

Checked against `docs/PS5-ALIGNMENT.md` (2026-11-23): the rows "A title's compute buffer is
carried by a system worker per title queue and stops the run after 2 s" and "A title's compute
queue is an amdgpu context on the kernel's compute ring" are the ones this changes; both get
closer (no limit on a wait in a buffer's opening; a waiting buffer holds no hardware queue). The
new deviations, for "Known deviations" in the step that makes them true:

| Deviation | Why | Cost |
|---|---|---|
| A wait on memory in a buffer's opening is carried out by the system's worker on the CPU, not by the CP | Under amdgpu a job at a wait is a hang after 10 s and cannot be taken off the ring | The poll step plus one submission of latency after the label is written; one more kernel job per wait that has packets before it; the title's poll interval is not used |
| A wait on memory after the buffer's first state packet stays on the GPU under the 2 s stop, and a stop there still leaves a job the kernel resets | W2-a: no register restore across a cut yet | The reset of run `ao2q`, for that kind of wait only; W2-b when a title shows one |
| A queue takes 8 buffers; a title thread blocks at the ninth while the first is held | The existing queue; the console's behaviour is not known | A title that feeds a waiting queue from the thread that must release it would stop making progress; the report names blocked threads |

### Concretely (W-A, W2-a, W4-a), after approval

1. Walk: a wait on memory in the opening becomes a cut of its own kind, the packet left out of
   the pieces; the rules above for a register, operation bits and function 7. Count and log the
   waits left on the GPU (after state).
2. Workers (both kinds): at such a cut, the pieces so far as one job (none when the wait opens
   the buffer), then the poll, then on; each job with its preamble, marks and 2 s limit as
   today. The hold lines and the summary (W4-a).
3. `system/test_agc_submit.c` against the fake GPU: the jobs and their order for title D's and
   title C's shapes; nothing submitted past a wait that does not hold; a wait after state left
   in its job; the eight functions and both widths; controls: the cut off gives today's single
   job; a label written with another value does not release.
4. Remove `--hold-waits` and its tests.
5. Board, the author present (compute waits on the CPU have not run there): title D, `run-c`
   (its four waits now jobs), `run-a` and `run-b` (no regression; how many of their waits were
   in the opening).
6. Docs: this status line, `docs/PS5-ALIGNMENT.md` (the rows above), `docs/DECISIONS.md`,
   `docs/BOARD-FACTS.md`, `research/libSceAgcDriver-spec.md`, `TODO.md`.

### To decide (amendment 2)

1. W, where a title's wait on memory is carried out: **W-A (on the CPU, by the queue's worker,
   the buffer cut at the wait)**, W-B (on the GPU, the kernel's compute timeout off) or W-C
   (today's: a ring reset after such a stop)?
2. W2, how far the cut reaches: **W2-a (the waits of the buffer's opening, before its first
   state packet; a wait after state stays on the GPU under the 2 s stop)** or W2-b (every wait,
   with a register restore across the cut, now)?
3. (Superseded 2026-12-22, below.) W3, a wait whose operation bits (dword 1, bits 6-7) are not 0: **left on the GPU and counted
   until the bits are read from a source (PAL)**, or carried on the CPU as a plain wait?
4. W4, a buffer the worker holds: **W4-a (no limit, as the console; a line at 2 s and every
   10 s, the held buffers in the summary)** or W4-b (a 20 s watchdog that stops by name)?
5. The diagnosis `--hold-waits` for title D's next board run, before W-A exists: **run it
   (headless, without `--allow-tess`; it leaves no job at a wait in a buffer's first wait)**, or
   wait for W-A?

### W3, superseded (2026-12-22)

From 2026-11-24 to 2026-12-22 a wait whose operation was not 0 was left on the GPU and counted. The
bits have been read since: AMD PAL's `gfx9_plus_merged` PM4 headers list OPERATION 1 on the ME and 2
on the PFP as undefined, and 1 on the PFP as a write, wait, write on registers, whose address dwords
can be register offsets. Such a packet may hang the GPU, and none was measured on gfx1013. So a
`WAIT_REG_MEM` or `WAIT_REG_MEM64` with an operation other than 0 now stops the run by name at
submission, wherever it is in the buffer, with the operation, the engine and the address
(`system/libs/agc_submit.c` `wait_operation_stop()`, 2026-12-22; `system/test_agc_submit.c`, control
m45), until it is measured. The known titles pass 0. Decided by the main session at the review of
the 2026-12-22 commit (`research/clean-room/av-agc/decisions.md`, "Decided 2026-12-22").

### The cost, as estimated at approval (2026-11-24, not measured)

What the author was told before approving, kept here so a later measurement can be held against it:

- **Per wait carried by the worker:** up to the 50 us poll step after the label is written, then
  one submission (ioctl, scheduler, ring) where the console's CP goes on by itself. Its scale: a
  whole small buffer of title C took 227 and 289 us from submission to fence on this board, so
  tens to a few hundred us per wait. One more kernel job per wait with packets before it (title
  D's buffers: none or one). The worker's CPU time while it polls; a slow 8-byte read per poll for
  a label in VRAM.
- **Per frame:** a few such waits at 0.1-0.3 ms each would be in the order of 1-5 % of a 16.7 ms
  frame, only if they sit on the critical path. An estimate from the figures above, not measured.
- **Not this:** title D's present slowness (runs `ca2`, `dscreen1`: about 37 ms of GPU per frame at
  p50, 3-4 flips a second) was measured with `--hold-waits`, which holds a whole buffer, coarser
  than W-A; it comes from elsewhere.
- **Why W-A despite a cost:** W-B has none (the CP waits, as on the console) but needs the
  kernel's compute timeout off, so a real hang freezes the board for good (G4, safety first). A
  cost W-A shows on the board goes to `docs/OPTIMIZATION-BACKLOG.md` (for instance, a GPU
  interrupt in place of the poll).
