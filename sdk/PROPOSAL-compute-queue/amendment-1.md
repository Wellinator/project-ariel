# Proposal: the title's compute queues, amendment 1

Part of [the proposal of the title's compute queues](../PROPOSAL-compute-queue.md). "Above" below means [proposal.md](proposal.md) (the facts table, options 1A-1D, "Concretely" steps).

# Amendment 1: the graphics-ring fallback and the compared output (2026-11-12)

Status: **approved 2026-11-12, options F1 A, F2 A, F3 A** (the author: "Prossiga", the recommended
options; course review `docs/REVIEW-2026-11-12/findings.md`, R1). **Decided and closed 2026-11-13**: the
probe passed on 1B (128 checks, 0 bad, `20261113-133922-system-cq`), its outputs the graphics
ring's word for word, so by F2 A 1B stays and the fallback is removed: `--compute-ring`,
`cq_up_gfx_locked`, the provided check and its record of writes (`struct agc_labelwrite`,
`ariel_agc_cq_written`, `ariel_agc_wait_compares`), the fallback's tests (`cq_gfx`,
`label_writes`) and the plan's `probe-gfx` / `run-c-gfx`. `cq_probe` stays as 1B's probe (no
switch); `tools/radv_draw_ref --compute-on-gfx` and `system/test_agc_cb` section 28 stay as RADV
reference records. The steps below are the history of the path built and removed.
Concretely 1 **done 2026-11-12**: the
walk keeps each buffer's first four label writes (`struct agc_labelwrite`: address, size, value,
known or not) and every compute buffer's write ranges (`ariel_agc_cq_written()`, 256 ranges, then
"unknown"); `test_agc_submit` 169 checks (controls: a graphics buffer's write stays out of the
set, an overflowed set answers unknown, never "not written"). Concretely 2 **done 2026-11-12**:
`tools/radv_draw_ref --compute-on-gfx` (`tests/perf/radv_ref/cqgfx_*`; the drm-shim confirms gfx1013's
only family with compute is the general one) and `system/test_agc_cb` section 28: every packet the
`Acb*` writers emit holds an engine and shader-type value RADV itself writes on the graphics ring
(`ACQUIRE_MEM` dword 1 = 0 is the PFP, RADV's own choice there; `WAIT_REG_MEM`, `COPY_DATA`,
`DMA_DATA` on the ME as RADV's; `WRITE_DATA` ME, RADV writes ME and PFP), **no rewrite needed**.
One expected difference, already measured: `DISPATCH_DIRECT` / `_INDIRECT` without SHADER_TYPE,
the console's own headers, which ran title A's shaders right on that ring
(`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, `20261107-215103-part2`). Controls: an `ACQUIRE_MEM` on the ME and a wait
on the PFP are one difference each, no expected list gives two. Concretely 3, part (a), **done
2026-11-12**: `ariel-run --compute-ring compute|gfx` (default compute, 1B); with `gfx` every
title queue's buffers go to the graphics context's GFX ring 0 (`agc_submit_gpu.c`
`cq_up_gfx_locked`), each opening with RADV's preamble for that case (`cqgfx_ibs.txt`: the full
graphics preamble, then `ACQUIRE_MEM` last), marks into the queue's own labels, the graphics
fence. Not judged offline (the fake GPU ops do not reach it); the board's probe (step 5) does.
Parts (b) and (c) **done 2026-11-12** (`agc_submit.c` `hold_until_provided`,
`entity_submitted`, only with `gfx`): one lock covers the check, the submission and the record of
the submitted writes. A wait is provided when the memory meets it now, or when the buffer's own
last write there before the wait meets it, or when the last write there already submitted on
the entity meets it (values known on the CPU only). The compare functions come from AnyPS5
`Execution/src/Pm4.cpp:599-613` (level 3: 0 always, 1 `<`, 2 `<=`, 3 `==`, 4 `!=`, 5 `>=`,
6 `>`, 7 never); Mesa `sid.h:91-93` names 3, 4 and 5 (level 1). The walk now keeps a wait's
function and 64-bit reference and mask, and 16 waits and 16 writes per buffer (title C's `Acb`
holds 6 writes, the four clock copies first). Past those limits: a wait stops the run by name
(a compute buffer's always, a graphics buffer's once compute memory exists); a write empties the
record, so no stale value provides. A wait not provided in 2 s stops naming the queue, the
buffer, the wait, its value now and the writes there. **Corrected 2026-11-13** (audit C2,
`docs/REVIEW-2026-11-12/audits-c1-c3.md`; no API change): the memory came first, so a stale value there
let a buffer onto the ring that a write before its wait then held. The first rule that applies
now decides: the buffer's own last write before the wait; else the last write there by a buffer
on the ring not yet finished (the record drops a buffer's writes when its fence is seen); else,
unless such a buffer holds writes past the walk's 16, the memory now. Step 4 **done 2026-11-12**
(`system/test_agc_submit.c` `cq_gfx()`, against the fake GPU, each case in a child): (a) a compute
buffer submitted before the graphics buffer that writes its label is held and joins after it;
(b) a graphics wait on a compute label holds the graphics buffer until the compute buffer is
submitted; (c) a ping-pong inside one graphics buffer stops by name in 2 to 4 s, nothing
submitted; (d) without compute queues the graphics submissions are identical with the check on.
Controls: the check off submits (a) in the wrong order and (b) at once; a write of another value
provides nothing (stop). Also the eight compare functions and the 64-bit form, 17 waits stop
(16 pass), 17 writes in between empty the record (16 keep it). 202 checks. Step 5's offline part
**done 2026-11-12**: `system/cq_probe.c` (F3 A, items 1 and 2) goes the title's way, its buffers
written with Ariel's `sceAgc*` writers into direct memory (the shaders' code there too) and
handed over with `SubmitDcb` (the reference) and `SubmitAcb` on queue 0x20 (`--compute-ring
compute|gfx`, the path under test); the dispatch state is `ariel_cmd_dispatch()`'s, register for
register, in the console's packets. The buffers live in `system/cq_probe_cb.h`, which
`test_agc_submit` walks offline as a graphics and a compute buffer (both pass; part 2's labels
known as 1, its timestamps not known; control: the copies at one address are four writes there;
236 checks); `cq_probe --selftest` checks the judges and their controls in `make -C system
check`. `tests/plans/system-cq.tests`: `probe-compute`, `probe-gfx`, `run-c`, `run-c-gfx`, the
criterion above. The board run with the author and step 6 to do. It
changes no public SDK function; it adds a second path to the system's submission
(`system/libs/agc_submit.c`, `agc_submit_gpu.c`) and a board probe.

Why now: 1B ran title C's first compute buffer without a hang (step 7), but on the queues Mesa
turns off on this chip for wrong results without a hang. "Done" is not "right" there, and the
graphics-ring fallback, rejected above as 1D for its deadlock, was only named in question 5. This
amendment makes it a design that can be built offline while the board is away, and states the
test that picks between 1B and it.

### Facts

| Fact | Level, source |
|---|---|
| On gfx1013 RADV exposes one queue family only, the general one (graphics + compute + transfer, `queueCount` 1): `radv_compute_queue_enabled()` is false when `info.ip[AMD_IP_COMPUTE].num_queues` is 0, which `ac_fill_hw_ip_info()` makes it on this chip. Every Vulkan compute dispatch on the BC-250 therefore runs on the graphics ring; this is the workaround the Mesa commit names (`nocompute`, now `RADV_QUEUE_DISABLE=compute`) | 1, Mesa 26.2.6 `src/amd/vulkan/radv_physical_device.c:148-161, 2981-2995`, `radv_instance.c:362-366`, `src/amd/common/ac_gpu_info.c:486-489` |
| RADV writes the same dispatch packets on both rings: `DISPATCH_DIRECT` / `DISPATCH_INDIRECT` with `PKT3_SHADER_TYPE_S(1)` whatever the ring | 1, `radv_cmd_buffer.c:14760, 14775, 14876` |
| Where the forms differ on GFX10: `ACQUIRE_MEM` dword 1 is the engine select on the graphics ring only (0 on the MEC); `RELEASE_MEM` is the same 8 dwords on both; `WAIT_REG_MEM` bit 8 selects the PFP, which the MEC lacks (Ariel's `AcbWaitRegMem` writes 0 there: the ME) | 1, `ac_cmdbuf_cp.c:405-428` (`ac_emit_cp_acquire_mem`), `:455-500` (`ac_emit_cp_release_mem`), `sid.h:95`. What engine value 0 means in an `Acb`'s `ACQUIRE_MEM` on the graphics ring is not read: step 2 below compares it with RADV's |
| Jobs of one amdgpu context's entity run in submission order; two contexts (two entities) on the same ring have no order between them: the scheduler picks among entities | 1, Linux v7.2.11 `amdgpu_ctx.c:205-262` (one `drm_sched_entity` per context, ring and IP), the facts table above |
| Ariel's graphics queue is one amdgpu context's GFX ring 0 entity (`g_ariel.dev->ctx`), one submission per title buffer, each opening with the system's full preamble (`CLEAR_STATE`, RADV's GFX10 preamble, the internal defaults): no register state of the title carries from one graphics submission to the next | 1, Ariel `agc_submit_gpu.c:12-26, 272-274`, `sdk/PROPOSAL-title-submit.md` 1A |
| Title C's compute buffer: four `WAIT_REG_MEM` on a label its graphics buffer releases, each followed by a `COPY_DATA` of the GPU timestamp; it ran on 1B in 227 / 289 us. The four copies the log printed share one address | 2, lot 12c-1 and step 7 above |
| The compute walk already keeps each buffer's first four memory waits (address, reference, mask) and `COPY_DATA` destinations; it does not keep the label writes (`RELEASE_MEM` / `WRITE_DATA` destination and value) of either kind of buffer | 1, Ariel `agc_submit.c:497-509, 677-691`, `agc_private.h:154, 164` |

### The deadlock, stated

On one ring a buffer that waits for a label holds every buffer behind it. Option 1D above fails
when a compute buffer reaches the ring before the graphics buffer that writes its label (C's
case if its `Acb` is submitted first), or when a graphics buffer waits for a label of a compute
buffer that is behind it. The fallback's rule: **nothing reaches the ring before every label it
waits for is either already in memory or written by work already ahead of it on the same
entity.** A wait that meets neither is carried by the system worker on the CPU, not by the GPU.

### Against `docs/PS5-ALIGNMENT.md` (checked 2026-11-12)

The console's shape is a hardware queue per title queue (the facts table above, level 1 for the
shape, the mapping an inference); the "Known deviations" rows of 1B (lines 333-334) already state
the cost of not having it. The fallback is further from the console than 1B: the title's queues
lose their concurrency with graphics. It is what Mesa itself does on this chip (the facts), so it
is the closest *correct* path if 1B's results are wrong; it is not chosen while 1B's are right.

### Options

#### F1. The fallback's shape

- **A. One ordered stream, the cross-queue waits carried by the worker (recommended).** A compute
  buffer is one submission on the graphics context's GFX ring 0 entity (the graphics queue's
  own), made of the system's mark/ACQUIRE IBs, the compute preamble (as on 1B, the graphics-ring
  form of its `ACQUIRE_MEM`) and the title's runs, unchanged. Its compute worker (2A, one per
  title queue, kept) submits it only when each of its memory waits is *provided*: the condition
  holds in memory now, or a label write already submitted on that entity (or earlier in the same
  buffer) satisfies it (address equal, `(value & mask) <func> reference` true). Otherwise the
  worker polls the memory and re-checks after every submission on the entity; 2 s without it
  stops the run naming the queue, the wait and what is provided (3A, unchanged). The graphics
  worker does the same for a graphics wait **only on an address some compute buffer writes**
  (the set grows as the walk sees compute buffers): with no compute queue in a title, the
  graphics path is today's, word for word (titles A and B unchanged). The title's own
  `WAIT_REG_MEM` packets stay in the stream: once provided they pass on the GPU, so the GPU still
  orders the work and the CPU only decides when a buffer may join the ring.
- B. A plus segments: a compute buffer cut at each of its waits, each segment inserted inside
  the graphics submission right after the release that provides it, with a restore IB of the
  graphics buffer's compute SH registers after it and of the compute buffer's before each later
  segment. Exact GPU timing (C's timestamps at the graphics points, not after the whole graphics
  buffer) and the ping-pong case inside one buffer (graphics writes X, compute waits X and writes
  Y, the same graphics buffer waits Y), which A stops by name. A new register shadow of two
  banks; built only when a title's stop names the need.
- C (rejected). Slots in every graphics submission, a gate plus an IB the worker fills at run
  time with the compute runs ready then: the compute runs become IB2, so a compute buffer's own
  `INDIRECT_BUFFER` (a jump) could not be followed (no IB3), and every graphics buffer pays the
  gates.
- D (rejected). A second amdgpu context on the GFX ring for the compute buffers: two entities,
  no order between them (facts), so "already ahead on the ring" would mean nothing.

#### F2. Which path runs, and when it is decided

- **A. The board decides, by compared output (recommended).** Both 1B and the fallback are built;
  `ariel-run --compute-ring gfx` selects the fallback (default 1B) until the board run of step
  5. If the probe's outputs on 1B equal the graphics ring's, 1B stays (closest to the PS5) and
  the switch and the fallback are removed in the decision's commit; if any word differs, the
  fallback becomes the only path, 1B and the switch are removed, and `docs/PS5-ALIGNMENT.md`
  gets the fallback's deviation instead of 1B's. A row in `docs/DECISIONS.md` either way. No
  dormant second path stays in the system.
- B. Take the fallback now on Mesa's word alone: no board time, but it gives up the concurrency
  the console has before seeing that this program's results are wrong.

#### F3. The acceptance criterion (for 1B and for the fallback)

- **A. A system probe with compared output, then `run-c` (recommended).** `system/cq_probe.c`,
  in `tests/plans/system-cq.tests`, the author at the board (gfx-ok, no sudo):
  1. **Results.** The SDK's two deterministic compute shaders (`tests/compute/fill.asb` hand-written,
     `tests/compute/fill_cl.asb` LLVM), each at three sizes (1 workgroup, 64, 16,384 x 64 threads) and
     five argument values, dispatched once on a 1B compute context and once on the graphics
     ring, into separate buffers with guards; every output word compared, the guards intact.
     Control: one argument changed on the compute side only must give a difference, counted.
  2. **Waits and timestamps.** A compute buffer of Ariel's `Acb*` words: four
     `WAIT_REG_MEM` + `COPY_DATA` of the GPU timestamp into **four distinct addresses**, the
     four labels released by one graphics submission with a timestamp of its own at each
     release. Expected: four non-zero values, strictly increasing, each not before its
     graphics release's timestamp. Control: the four copies into one address leave one value
     (today's log). Run on 1B and on the fallback.
  3. `run-c` on each path: C's buffers done and C at the same next stop (today
     `sceAgcDcbJump`); its `COPY_DATA` values printed as now. `run-c` alone judges nothing about
     results: the probe does.
  What this judges: two shaders, three sizes, the wait/copy order; not the queue in general
  (Mesa's failures came from thousands of CTS cases). The verdict says so.
- B. `run-c` alone with the buffer done and the timestamps non-zero (today's step 7): Mesa's
  defect is a wrong result without a hang, which this cannot see.

### Concretely (F1 A, F2 A, F3 A)

1. The walk keeps each buffer's label writes (the first `AGC_MAX_WAITS` of `RELEASE_MEM` with
   data select 1 or 2 and of `WRITE_DATA` to memory: address and value); a write whose value is
   not known on the CPU (a timestamp, a shader's store) is kept as "unknown" and provides only
   through memory. The set of addresses compute buffers write, in the submission.
2. Rule 5 for the packets: each opcode the compute walk lets through, in the form Ariel's `Acb*`
   writers emit, against RADV's form for the same job in a gfx1013 graphics command buffer on
   the drm-shim (`radv_draw_ref` with a compute dispatch, `ACQUIRE_MEM` / `RELEASE_MEM` /
   `WAIT_REG_MEM`); a difference that changes the engine is either rewritten by the walk into the
   graphics form (recorded) or stops the run by name. Control: one engine field changed is one
   difference.
3. `agc_submit.c` / `agc_submit_gpu.c`: the fallback (F1 A) behind `--compute-ring gfx`: the
   provided check in both workers (one lock over the entity's submission order and the written
   labels), the compute submission on the graphics context with the compute preamble, marks and
   events as on 1B.
4. `system/test_agc_submit.c` with the fake GPU ops: (a) compute submitted before the graphics
   buffer that writes its label: held, then submitted after it, never before; (b) a graphics
   wait on a compute label: the graphics buffer held until the compute buffer is submitted;
   (c) the ping-pong inside one graphics buffer: stopped by name within 2 s, not hung; (d) a
   title with no compute queue: the graphics submissions identical, IB for IB, to today's.
   Controls: the provided check off is seen to submit (a) in the wrong order; a wait provided by
   a write with another value is held.
5. `system/cq_probe.c` and `tests/plans/system-cq.tests` (F3 A); the board run with the author when
   the board is back (queue item 5 of the review), then the decision (F2 A) in its own commit.
6. Docs: this status line, `docs/PS5-ALIGNMENT.md` (the path decided), `docs/DECISIONS.md`,
   `docs/BOARD-FACTS.md` (the probe), `TODO.md`, `docs/WORKFLOW.md`.

### Where the fallback differs from the PS5 (only if it is taken)

| Deviation | Why | Cost |
|---|---|---|
| A title's compute queues run on the graphics ring, in one order with its graphics buffers | 1B's results wrong on this chip (the probe), the console's hardware queue per title queue not reachable (1A hung) | No concurrency between the title's compute and graphics work; a frame's async compute costs its full time on the ring |
| A compute buffer joins the ring only once its waits are provided; the worker carries the cross-queue wait on the CPU | No buffer may wait on the ring for work behind it | Latency of the poll; C's timestamps taken at the end of the providing graphics buffer, not at its release (B fixes it) |
| A graphics buffer and a compute buffer waiting on each other inside one graphics buffer stop the run | F1 A has no segments | The stop names it; F1 B is then built |

### To decide (amendment 1)

1. F1, the fallback's shape: **A (one ordered stream, the cross-queue waits carried by the
   worker; B only when a stop names the need)**, B now, or another?
2. F2, which path runs: **A (both built, the probe's compared output decides, the loser
   removed)** or B (the fallback now, 1B removed)?
3. F3, the acceptance: **A (the probe: two shaders compared word for word, four distinct
   timestamps, then `run-c`)** or B (`run-c` alone)?
