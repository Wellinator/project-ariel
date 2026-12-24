# Proposal: the title's compute queues in the submission (2026-11-11), the proposal itself

Part of [the proposal of the title's compute queues](../PROPOSAL-compute-queue.md) (status lines and the amendments are there). Amendment 1: [amendment-1.md](amendment-1.md); amendment 2: [amendment-2.md](amendment-2.md); amendment 3: [amendment-3.md](amendment-3.md).

## What is needed

Title C, 1 s in, stops at libSceAgcDriver `sceAgcDriverSubmitAcb` (`eboot.bin+0x6888000`,
headless `20261111-175810-system`). It has just built an asynchronous compute buffer (`Acb`) of
four `WAIT_REG_MEM` on a label its graphics buffer releases, each followed by a `COPY_DATA` of
the GPU timestamp (lot 12c-1): a clock calibration. Titles A and C's `libSceJobManager.prx`
import the same call and `sceAgcDriverSubmitMultiAcbs`. Lot 12c's other `Acb*` writers are only
useful once a compute buffer can run. Nothing of a compute buffer reaches the GPU today.

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| `int sceAgcDriverSubmitAcb(u32 queue, const Packet *packet)`, the packet `{u32 *addr; u32 dw_num; u8 flags; u8 reserved[3]}` of `SubmitDcb`; queues `0x20 <= q < 0x59` accepted, anything else refused; `SubmitMultiAcbs(queue, addrs, sizes_dw, count)`: count 0 answers 0, queues `0x20..0x57` | 3, AnyPS5 `6c1efc7` `libSceAgcDriver/Submit/src/Acb.cpp:12-27`, `Execution/include/Driver/Queues/SubmissionRing.hpp:12-13` |
| One driver path for both kinds: queue 0 is graphics, `0x20..0x58` compute; flags other than 0 refused | 3, AnyPS5 `Execution/src/Driver/Queues/Submission.cpp:484-493` |
| Tried from a retail title's process on a PS5 (firmware 13.40), with a buffer that only writes a label: `SubmitAcb` gave 0 and the label was written for the queue numbers `0x20`, `0x58` and four between them (`0x30`, `0x40`, `0x50`, `0x57`). With `0x1F` the thread that made the call got a SIGSEGV, raised in libkernel by the driver's own code: the submission goes through the console's system, not a doorbell the title rings | 4, AnyPS5 `docs/dev/debt/libSceAgcDriver.md:54` (their measurement) |
| Four other titles call it from one small wrapper with queue = `0x20 + 8 * low byte | next byte` of its argument | 4, the same line (their disassembly) |
| Title C's wrapper (`eboot.bin+0x6887fb0`) is that one: queue = `0x20 + 8 * (arg & 0xff) + (arg >> 8 & 0xff)`; size 0 answers 0 without the call; more than `0xfffff` dwords answers `0x8a6c0020`; flags 0. Its caller (`+0x5e5fcea`, in `+0x5e5fc60`) takes the 16-bit argument from an object's field `+8` and builds the calibration buffer first (`+0x5e60010`); `+0x5e56910` calls it for two objects (`+0x180` and `+0x440` of one global): **C submits on two compute queues**, which values is not read | 2, C's executable, read this session (scratchpad tools, not versioned) |
| The PS5's queue numbering has the hardware's shape: a pipe byte and a queue byte, 8 queues per pipe. GC 10.1.3 (the BC-250) has 2 MECs x 4 pipes x 8 queues. That the console gives each title queue a hardware queue of its own is an inference from that shape, not read anywhere | 1, `drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c:4767-4778` (Linux master); the inference: none |
| amdgpu exposes 8 kernel compute queues (`num_kcq` -1 = 8), spread across MEC 1's pipes | 1, `amdgpu_gfx.c:208-230, 1469-1477`, `amdgpu_drv.c:239, 998`; the board: `/sys/module/amdgpu/parameters/num_kcq` = -1, kernel 7.2.11 |
| A context has 4 compute entities (`AMDGPU_HW_IP_COMPUTE` ring 0..3, 4 or more is `-EINVAL`); each entity is one ordered stream that the scheduler places on one of the 8 queues (load-balanced, `drm_sched_entity_init` with every compute scheduler of the context's priority). Jobs of one entity run in order; two entities have no order between them | 1, `amdgpu_ctx.c:36-38, 205-262, 455-470` |
| Two entities may land on the same hardware queue, where a `WAIT_REG_MEM` of one holds the other | 1, the same (the scheduler picks by load, not by the title's queue); not seen on the board |
| **KFD drives GC 10.1.3**: `kgd2kfd_probe` takes `IP_VERSION(10, 1, 3)` (`gfx_target_version` 100103, `gfx_v10_kfd2kgd`). On the board `/sys/class/kfd/kfd/topology/nodes/1` is the GPU: `gpu_id` 59513, `gfx_target_version` 100103, `num_cp_queues` 24 (the 32 of MEC 1 less the 8 kernel queues), `cwsr_size` 8368128, `ctl_stack_size` 12288, CP firmware 144; `sched_policy` 0 (the CP's hardware scheduler maps the user queues), `cwsr_enable` 1; `/dev/kfd` is `crw-rw-rw-` | 1, Linux master `drivers/gpu/drm/amd/amdkfd/kfd_device.c:151, 374-379`; the board, read this session without sudo |
| A KFD queue of type `KFD_IOC_QUEUE_TYPE_COMPUTE` (0) is a PM4 queue (2 is AQL): the process writes PM4 into its ring and rings a doorbell, no kernel call per buffer | 1, `include/uapi/linux/kfd_ioctl.h:62-66`, `kfd_chardev.c:326-350` |
| `AMDKFD_IOC_ACQUIRE_VM {drm_fd, gpu_id}` makes the KFD process use the VM of an open render node file: the title's memory, mapped by Ariel through that file, is the queue's memory | 1, `kfd_ioctl.h:408-411, 1657`, `kfd_chardev.c:1047-1085` |
| A queue's ring, read pointer and write pointer (and on a compute queue its EOP buffer and CWSR area) must each be exactly one mapping of that VM, of the expected size | 1, `kfd_queue.c:196-300` (`kfd_queue_buffer_get`, `kfd_queue_acquire_buffers`) |
| `ACQUIRE_VM` turns the render node's VM into a compute VM (`amdgpu_vm_make_compute`: page-table updates by SDMA or CPU, `is_compute_context`) and puts KFD's eviction fence on the VM root's reservation. Ariel's title memory is `VM_ALWAYS_VALID` and shares that reservation, so moving it stops the queues first; KFD's restore validates the VM's evicted BOs and updates the mappings KFD does not manage (`amdgpu_vm_handle_moved`). On GFX10 KFD places its trap handler at the top of the VM (`AMDGPU_VA_RESERVED_TRAP_START`) and no IB page | 1, Linux v7.2.11 (the board's version) `kfd_process.c:1741-1800`, `amdgpu_amdkfd_gpuvm.c:1440-1470, 1564-1588, 2926-3075`, `amdgpu_vm.c:2696-2737`, `kfd_flat_memory.c:343-360` |
| The doorbell: `CREATE_QUEUE` returns an mmap offset of `/dev/kfd` with the queue's byte offset inside the process's doorbell slice in its low bits (SOC15); the slice is 1024 doorbells of 8 bytes and mmap refuses any other size. The PM4 write pointer is 64-bit in dwords, written to the write-pointer memory and then to the doorbell; the read pointer is 32-bit dwords, wrapping at the ring size | 1, `kfd_chardev.c:381-465, 3759-3800`, `kfd_doorbell.c:50-146`; 4, ROCm ROCT-Thunk-Interface `06a9b94` `src/queues.c:631-729`, `tests/kfdtest/src/PM4Queue.cpp:37-71` |
| **On the board (`20261112-091725-system`, `system/kfd_probe.c`, headless):** KFD interface 1.23; `ACQUIRE_VM` on Ariel's own render-node file passed; a graphics `WRITE_DATA` on that file worked before it (the control) and **after** it; queue 1 (ring 64 KiB, pointers, EOP 4 KiB, CWSR 8,392,704 bytes = `cwsr_size` 8,368,128 + 768 waves x 32, all render-node `VM_ALWAYS_VALID` GTT BOs at CPU address = GPU address) was created, doorbell at byte 0 of the page. **Queue 2's `CREATE_QUEUE` answered EIO; right after, the GPU's hwmon read "device busy" and the board left the network** (a power cycle needed). Nothing ran on either queue; isolation and the results check (question 5) were not reached. Why: not read (the kernel log of that boot). Not shown, a reading of the code: with the CP's scheduler (`sched_policy` 0) a second queue is mapped by unmapping the first (a preemption); KFD answers a failed preemption with EIO and a GPU reset | 1, the board; the cause: none yet |
| RADV's preamble on a compute queue: `radv_emit_compute(device, cs, true)` = `ac_init_compute_preamble_state` (GFX10: `CP_COHER_START_DELAY` 0x20, compute border colour base, `COMPUTE_PGM_HI`, CU masks SE0-3, `USER_ACCUM_0..3` 0, `DISPATCH_TUNNEL` 0) and `COMPUTE_START_X/Y/Z` 0; then the shader pointers and scratch | 1, Mesa 26.2.6 `src/amd/vulkan/radv_queue.c:627-680, 1066-1076`, `src/amd/common/ac_cmdbuf.c:52-92` |
| **Mesa exposes no compute queue on the BC-250**: `ac_fill_hw_ip_info()` returns false for `AMD_IP_COMPUTE` on GFX1013 ("GFX1013 is known to have broken compute queue"), in RADV and radeonsi. The commit: "BC250 is known to have non-functional compute queue. Thousands of Vulkan CTS tests fail, and many games are known to have visual glitches. RADV_DEBUG=nocompute is the known workaround". The MR: "Compute-only queue doesn't work properly ... disables it for now, until the root cause is known"; the issue's CTS run: failures fast (hundreds of microseconds), no hang and nothing in dmesg, most gone with `nocompute`. Those were amdgpu's kernel compute queues (MEC 1, the queues of option B); whether KFD's queues (also MEC 1, mapped by the CP's scheduler) share the defect is not known: no source says, the root cause is not known | 1, Mesa 26.2.6 `src/amd/common/ac_gpu_info.c:486-489`; commit `7271b8ee` (2025-01-18), MR 33116, issue 11982 (gitlab.freedesktop.org/mesa/mesa); the drm-shim: `tools/radv_draw_ref --compute-queue` on gfx1013 finds no compute-only family (`tests/perf/radv_ref/cq_gfx1013_run.txt`) |
| Ariel's graphics preamble already writes that GFX10 branch (`emit_compute_preamble`, `sdk/src/draw.c:315-348`), minus `COMPUTE_PGM_HI` (the title writes it), plus `COMPUTE_RESOURCE_LIMITS` 0 and `COMPUTE_TMPRING_SIZE` 0 (the PS5 defaults); without these SH registers a title's dispatch ran on the previous user's values (`20261108-072658-system`) | 1, Ariel |

## Options

### 1. What a title's compute queue is on the kernel

- **A. A KFD user-mode PM4 queue per title queue (recommended, if the probe passes).** Each title
  queue is one hardware queue slot of its own, mapped by the CP's scheduler: ordered, independent
  of the graphics ring and of the title's other queues, and no kernel scheduler between the
  title's buffer and the CP; the closest in shape to the console's numbering (24 slots free, C
  needs two). The system's worker writes `INDIRECT_BUFFER`s into the queue's ring and rings its
  doorbell. Before any code in the submission, a probe on the board answers the open facts
  (Concretely, 2); if one fails, the probe's result is written here and B is taken.
- B. One amdgpu context per title queue, on compute ring 0. Each title queue is one ordered
  stream, but the kernel places it on one of its 8 queues by load: two title queues may share a
  hardware queue, so a title whose two compute queues wait on each other could stall. Known,
  shorter (the path the graphics queue already takes), recorded as a deviation if taken.
- C. One context for all, title queue `q` on compute ring `(q - 0x20) % 4`. At most 4 streams:
  queues 0x20 and 0x24 fold into one order, a coupling the console does not have.
- D (rejected). The compute buffers on the graphics ring, in the graphics order: C's buffer
  waits for labels its graphics buffer writes; a compute buffer that waits for a later graphics
  buffer would hold the ring for ever.

### 2. The workers

- **A. One worker thread per title queue (recommended)**, made on its first buffer: each queue's
  buffers are carried out in order, as the graphics worker does today (cuts, marks, events), and
  a compute buffer waiting on a label does not hold the graphics worker or another queue.
- B. One compute worker for every queue: simpler, but queue 0x21 waits behind 0x20.

### 3. A buffer that does not finish

- **A. The same 2 s stop as graphics (recommended)**, the message naming the queue and, from the
  walk, the label and value of the buffer's waits: the author's priority is no silent hang. It
  is a deviation (the console waits without a limit) and is recorded as one. If a title's
  compute queue legitimately waits longer (a queue fed once a frame, a load), the stop shows it
  and the limit is revisited with that title's numbers.
- B. No limit on compute queues (the console's behaviour): a defect becomes a silent hang.

### 4. The compute preamble

- **A. A public SDK function `ariel_cmd_compute_system_preamble(cb, g)` (recommended)**: the
  compute half the graphics preamble already writes (`emit_compute_preamble`), sent as the first
  IB of every compute submission. Rule 5: its registers compared with RADV's
  `radv_emit_compute(.., true)` on the gfx1013 drm-shim, register by register, the
  differences listed with their reason (`COMPUTE_PGM_HI`, the two PS5 defaults); control: one
  value changed is one difference. The SH/uconfig banks of the internal default groups stay out
  (their amendment to `sdk/PROPOSAL-htile-surface.md` is still open in `TODO/part3-title-h-runs.md`).
- B. No preamble: the queue runs on whatever the queue's previous user left (the failure above).

## Where this differs from the PS5 (with 1A, 2A, 3A, 4A)

Each goes into `docs/PS5-ALIGNMENT.md`, "Known deviations", in the step that makes it true.

| Deviation | Why | Cost |
|---|---|---|
| The title's buffer reaches the queue through a system worker thread (cuts, marks, gates), not the console's driver call | The same walk the graphics queue has (`sdk/PROPOSAL-title-submit.md`); the flip and the rendering wait are already listed as CPU-carried | Latency of the worker's poll steps, as for graphics |
| A compute buffer that does not finish in 2 s stops the run | No silent hangs (3A); the console waits | A title whose queue legitimately waits longer stops until the limit is revisited |
| The compute preamble is RADV's, the console's is not known | No source writes what the PS5's system puts on a compute queue; the same status as the graphics preamble | A register the console sets and RADV does not stays at its reset value |
| (only if the probe fails and 1B is taken) Two title queues may share one hardware queue | amdgpu's scheduler places contexts by load | A title whose compute queues wait on each other could stall; the 2 s stop names it |

## Concretely (1A, 2A, 3A, 4A)

1. SDK: `ariel_cmd_compute_system_preamble()` in `sdk/include/ariel/compute.h`, `sdk/src/draw.c`
   (the existing static function made public, no new words); the drm-shim comparison with its
   control (`docs/WORKFLOW/sources-and-radv-reference.md`, RADV reference tools). **Done 2026-11-11.** Mesa has no compute
   queue on gfx1013 (facts), so the reference is taken twice: the compute block of RADV's gfx1013
   graphics preamble (`radv_emit_compute(.., false)`; on GFX10 `false` changes no register, only
   RESET_FILTER_CAM on the GFX11+ pair packets, `ac_pm4.c` `need_reset_filter_cam()`), and RADV's
   real compute-queue preamble on navi10 (`make compute`, `tests/perf/radv_ref/cq_navi10_*`), which
   writes the same 16 registers with the same values plus `COMPUTE_PIPELINESTAT_ENABLE` (the
   initial flush's) and an `ACQUIRE_MEM` (the submission's cache flush, step 3).
   `tests/graphics/draw_ib_test` section 13: 15 registers equal, 3 expected differences
   (`COMPUTE_PGM_HI` not written; `COMPUTE_RESOURCE_LIMITS`, `COMPUTE_TMPRING_SIZE` 0 added), only
   `SET_SH_REG` / `SET_UCONFIG_REG`, the words appear unchanged inside the graphics preamble;
   controls: one value changed is one difference, the `USER_ACCUM` packet moved is 8, a 4-SE
   device is 2, no expected list is 3.
2. Probe, before the submission changes (`system/kfd_probe.c`, headless gfx-ok, no sudo): first
   the open facts read in the kernel (the VM after `ACQUIRE_VM`, the doorbell, evictions of
   render-node buffers), then on the board, with Ariel's own device open: `ACQUIRE_VM` on its
   render node file; two PM4 queues whose ring, pointers, EOP and CWSR are render-node buffers;
   a buffer of `WRITE_DATA` + end-of-pipe `RELEASE_MEM` run through an `INDIRECT_BUFFER` and the
   doorbell; queue 1 held at a `WAIT_REG_MEM` while queue 2 finishes (the isolation the console
   has; control: both buffers on one queue, the second is seen held); a graphics submission on
   the same file before and after `ACQUIRE_VM` (control: the one before passes). Each result
   into this file's facts; a failure takes 1B, recorded in the status line. **Run once
   2026-11-12: ACQUIRE_VM and graphics after it yes, one queue yes, the second queue hung the
   board** (facts table); 1B taken by this rule, pending the kernel log of that boot. The probe
   now lives in `tests/plans/system-kfd.tests`, only with the author at the board.
3. `agc_submit_gpu.c`: per title queue a KFD queue (1A) or an amdgpu context on compute ring 0
   (1B); the same title memory (and GDS for 1B's BO list); the marks are the same end-of-pipe
   `RELEASE_MEM` (with 1A the buffer's end is a mark, KFD has no per-buffer fence); a gate is
   `WAIT_REG_MEM` without `PFP_SYNC_ME` (the MEC has no PFP). **Done 2026-11-12 with 1B**: a
   context per title queue made on its first buffer, `AMDGPU_HW_IP_COMPUTE` ring 0, the title's
   GDS BO list (the compute ring switches GDS as the graphics ring does, `gfx_v10_0.c`
   `gfx_v10_0_ring_funcs_compute`; no implicit order between the queues through that BO: same
   file, same owner, `AMDGPU_SYNC_NE_OWNER`, Linux v7.2.11 `amdgpu_cs.c:1227-1238`,
   `amdgpu_sync.c:205-214`); the preamble IB is `ACQUIRE_MEM` over all memory then
   `ariel_cmd_compute_system_preamble()`; marks are `ariel_cmd_signal()` (the kernel's own
   compute-ring fence form, `gfx_v10_0_ring_emit_fence`) into the queue's own labels; IB padding
   from the compute IP's `ib_size_alignment`. No gate yet: the compute walk lets no rendering
   wait through.
4. `agc_submit.c`: `sceAgcDriverSubmitAcb` and `SubmitMultiAcbs` (AnyPS5's ranges; a queue
   outside stops the run, as AnyPS5 throws; `0x1F` faulted on the console). The walk takes a
   compute flag: the opcodes Ariel's `Acb*` writers emit pass; graphics-only packets (draws,
   context registers, `LOAD_CONTEXT_REG_INDEX`) and the flip / rendering wait (until
   `AcbSetFlip` and `AcbWaitUntilSafeForRendering` are written) stop the run by name. A
   `RELEASE_MEM` with an interrupt raises the event of that queue.
5. Diagnosis for the first test: for the first 4 compute buffers, after their end, the log
   prints the 64-bit value at each `COPY_DATA` destination (C's timestamps: expected not 0 and
   increasing). **Done 2026-11-12** (`agc_submit.c` `print_copies`, per queue, the first 4
   destinations of a buffer kept by the walk).
6. `system/test_agc_submit.c`: two compute queues and the graphics queue with the fake GPU ops:
   each queue's order kept; a compute buffer held at a gate does not hold the graphics worker
   nor the other queue; queue `0x1F` and `0x59` stop; a draw in an `Acb` stops. Controls: one
   worker for all queues (2B) is seen to hold the second queue; a draw left in passes the
   compute walk only when the flag is off.
7. Board, headless gfx-ok: `run-c` (C past `SubmitAcb`, its two queues, the timestamps), `run-a`
   and `run-b` (no regression).
8. Docs: `research/libSceAgcDriver-spec.md`, `docs/PS5-ALIGNMENT.md` (the deviations above),
   `docs/DECISIONS.md`, `docs/BOARD-FACTS.md` (KFD on the board, the probe), `TODO.md`,
   `docs/WORKFLOW.md`, this status line.

## To decide

1. What a title's compute queue is: **A (a KFD PM4 queue per title queue, after the probe;
   B if it fails)**, B (one amdgpu context per title queue) or C (one context, 4 rings)?
2. Workers: **A (one per title queue)** or B (one for every compute queue)?
3. A buffer that does not finish: **A (2 s stop, naming the queue and its waits, recorded as a
   deviation)** or B (no limit)?
4. The compute preamble: **A (public `ariel_cmd_compute_system_preamble`, RADV-checked)** or B
   (none)?
5. (Found in step 1; **decided 2026-11-11: the recommendation**, the author delegated the choice
   to the option closest to the PS5. A hardware queue per title queue is the console's shape,
   facts table; the graphics ring would fold the title's asynchronous queues into one stream, the
   furthest from it, so it stays the last resort, reached only if the probe sees KFD's results
   wrong.) Mesa turns the BC-250's compute queues off for wrong results of
   unknown cause. The recommendation: keep 1A and add to the probe (step 2) a check of results,
   not only of `WRITE_DATA`: the same compute shader dispatched on a KFD queue and on the
   graphics ring (where compute is known to work, title A's dispatches and Mesa's own), its
   output compared word for word (control: a changed argument is seen). If KFD's queues are
   wrong too, 1B shares the defect (the same MEC), and the question becomes the graphics ring
   (1D, rejected above for the deadlock) with the waits carried by the system worker, a new
   amendment. Approve the probe check, or choose otherwise?
