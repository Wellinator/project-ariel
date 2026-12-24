# When the CPU sees a label the GPU released (2026-11-24, read; measured 2026-12-07)

The question behind option W-A of `sdk/PROPOSAL-compute-queue/amendment-2.md`: the queue's worker
polls a title's label on the CPU. The title releases it with its own `RELEASE_MEM` (end of pipe,
64-bit data, cache policy 0 as the title wrote it). Does the CPU ever see that write, and when?
The sections up to "The probe" are read from sources or inferred; "Results" is measured.

## How Ariel maps a title's memory

- The BOs are created with `VM_ALWAYS_VALID`, VRAM ones also with `CPU_ACCESS_REQUIRED`, none with
  `CPU_GTT_USWC` (`system/libs/kernel_direct.c:150-151`). The VA maps pass flags 0
  (`kernel_direct.c:690, 982, 1549`), so no MTYPE is asked for.
- Linux v6.18 `gmc_v10_0.c:503-507` turns that default into MTYPE_NC, which the GPU's L2 caches;
  UC is set only for COHERENT / UNCACHED BOs (`:533-536`).

## GTT

- Without USWC the pages are cached for the CPU (`amdgpu_ttm.c:1162-1165`), so the PTE is SNOOPED
  (`:1400-1404`): once the write has left the GPU's L2, the CPU's caches are coherent with it and
  a plain load sees it.
- Cache policy 0 is LRU (`nvd.h:367-372`): the write may stay dirty in L2.
- Inference, the mirror of a measured fact: through an NC mapping the CP never saw a CPU write
  (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md:137-142`, 2026-11-08).

## VRAM

- The BC-250 is a Cyan Skillfish APU (`amdgpu_drv.c:2190-2197`); its aperture is the carve-out
  itself (`gmc_v10_0.c:716-719`). The CPU mapping is write-combined, so CPU reads are uncached
  (`amdgpu_vram_mgr.c:608-611`, `amdgpu_ttm.c:1999`): no stale CPU cache, but no SNOOPED either.
- So the write is seen once L2 writes the line back.

## What bounds the delay

- After every job the kernel emits its ring fence (and a user fence if any) (`amdgpu_ib.c:281-293`,
  `amdgpu_fence.c:143`): a `RELEASE_MEM` with `GCR_SEQ | GL2_WB | GLM_WB | GLM_INV`, cache policy 3,
  `CACHE_FLUSH_AND_INV_TS` (`gfx_v10_0.c:8728-8736`), on the graphics and compute rings alike
  (`:9870`, `:9915`). Any dirty label line reaches memory **no later than the end of the job that
  carries the title's release**. Before that, nothing in the sources bounds it.
- A release that makes memory visible by itself needs `GCR_GL2_WB` (bit 21) with `GCR_SEQ` (bit 22)
  and `GLM_WB` / `GLM_INV` (bits 12-13), or cache policy 3; the destination select (`nvd.h:387`,
  bits 16-17: 0 memory controller, 1 L2) matters too. Whether the title's packets set them is not
  known: the walk decodes only DATA_SEL and INT_SEL (`system/libs/agc_submit.c`). Not checked:
  whether an end-of-pipe data write with destination 0 bypasses L2 on gfx10 (Mesa `sid.h`
  `EOP_DST_SEL`); the kernel writing L2 back for its own fence suggests it does not.

## The risk for W-A (inference)

A job that releases a label and then, in the same job, waits for something only the CPU or
another queue provides: the label may never leave L2 and the poll never ends, a cycle between L2
and the hold. W-A cuts before an opening wait, so the release is in a job that ends; a wait left
on the GPU after state (W2-a) is the case to watch.

## The smallest board check (no screen)

- Per title `RELEASE_MEM`: log the whole dword 1 (event type and index, GCR bits 12-22, cache
  policy bits 25-26) and the destination select in dword 2.
- In the worker: the time from the releasing job's submission to the first poll that holds, and
  from that hold to the job's kernel fence. A hold before the fence shows visibility at the packet;
  a hold only at the fence shows the job's end is what releases it.
- Control: the same label read through an MTYPE_UC alias (as `agc_submit_gpu.c:121-130` does for
  the rendering wait's gates) should hold at the packet.

## The probe (2026-12-07, written and run the same day)

Title F's twelfth run made the question concrete for a `WRITE_DATA` (dst_sel TC_L2, policy 0)
followed in the same job by a GPU wait (`TODO/part3-title-f.md`, "The cross-queue wait of the
twelfth run"). `system/label_vis_probe.c` (plan `tests/plans/system-labelvis.tests`, gfx-ok, one
case per run, 20 iterations) writes the title's packet to a label in title memory (NC) and then
holds the job at a UC gate the CPU opens after 200 ms; the CPU polls the label at 50 us steps.
Cases: `l2` (the suspect), `l2wb` / `l2job` (a compute buffer on queue 0x20 handed over 20 ms in,
with or without an `ACQUIRE_MEM` GL2_WB), `mem` / `bypass` (dst_sel 5, policy 0 / 3), and the
controls `uc` (the same packet into a UC label) and `end` (no gate, the job ends). Read, not
measured: every compute job Ariel submits opens with an `ACQUIRE_MEM` over all memory with GL2_WB
(`agc_submit_gpu.c:606`), so any compute job is a write-back; the kernel's `emit_mem_sync` is not
emitted for Ariel's IBs (`amdgpu_ib.c:211`, flag `AMDGPU_IB_FLAG_EMIT_MEM_SYNC` not set).

## Results (2026-12-07, the board, commit of the same day)

One case per run, 20 iterations each, every run exit 0 and no kernel message (each run's
`tests/*.dmesg`). The labels are Ariel's direct memory in GTT (the probe's `[memory]` lines: the
pool's BO is GTT); title memory in VRAM was not measured.

| Case | What | Result | Run (`captures/`) |
|---|---|---|---|
| `uc` (control) | the title's packet into a UC-mapped label, then the gate | VISIBLE 20 of 20, at the first poll | `20261207-223101-system-labelvis` |
| `end` (control) | the title's packet, no gate: the job ends | VISIBLE 20 of 20, after the job's fence | `20261207-223126-system-labelvis` |
| `l2` | `WRITE_DATA` dst_sel 2 TC_L2, policy LRU, NC label, then the gate | HIDDEN 20 of 20: the CPU read 0 for 200 ms; 0x63 after the job ended | `20261207-223151-system-labelvis` |
| `l2wb` | as `l2`, plus a compute buffer on queue 0x20 20 ms in: `ACQUIRE_MEM` GL2_WB \| GLM_WB \| GLM_INV, then `WRITE_DATA` to a UC label | VISIBLE 20 of 20, 0.108-0.248 ms after the compute hand-over (mean 0.158) | `20261207-223222-system-labelvis` |
| `l2job` | as `l2wb` without the `ACQUIRE_MEM` (Ariel's compute preamble alone, which opens with one) | VISIBLE 20 of 20, 0.108-0.292 ms after the hand-over (mean 0.132) | `20261207-223242-system-labelvis` |
| `mem` | dst_sel 5 (memory), policy LRU | HIDDEN 20 of 20 | `20261207-223302-system-labelvis` |
| `bypass` | dst_sel 5, policy 3 BYPASS | VISIBLE 20 of 20, at the first poll | `20261207-223325-system-labelvis` |

What it answers: a GPU write that goes through the GL2 into title memory (MTYPE NC) is not seen
by the CPU while its job waits; dst_sel 5 alone does not change that, policy BYPASS does. The
write is not lost: a GL2 write-back shows it, and any compute job Ariel hands over is one (the
preamble's `ACQUIRE_MEM`, the kernel's fence at its end; which of the two did it was not
separated). Title F's twelfth run is this case: the cause of its stop. What is done about it:
`sdk/PROPOSAL-compute-queue/amendment-3.md` (a write-back job on the held queue while a wait
carried on the CPU misses). Not answered: the GCR bits and cache policy of a title's own
`RELEASE_MEM` (why title F's earlier 0x63 writes were seen within 1 ms, amendment 3 "To
decide"), title memory in VRAM, what the console's GL2 does.

## A write-back from a VM of its own (2026-12-08, built and run)

Why: title F's run screen2 stopped with one write-back of amendment 3 outstanding for the whole
hold, its fence never signaled, with no compute-ring timeout (`sdk/PROPOSAL-compute-queue/
amendment-3.md`, "Run screen2"). The inference is that the kernel held that job behind a
dependency of the title's VM on the waiting graphics job. The candidate fix hands the write-back
over from a second VM, which has none of the title VM's dependencies; it rests on the GL2 being
one per device, so a write-back from any VM writes back every dirty line (an inference: the
`ACQUIRE_MEM` range is all memory and no source here scopes GL2_WB to a VMID).

Two cases of `system/label_vis_probe.c` (plan `tests/plans/system-labelvis.tests`, gfx-ok,
`label_vis_probe --selftest` 33 checks):

| Case | What | What each result would mean |
|---|---|---|
| `l2vm` | as `l2`; 20 ms in, amendment 3's write-back IB (`ariel_cmd_acquire_mem_all`, GCR 0x8030, the kernel's COHER_SIZE_HI 0x00ffffff) on COMPUTE ring 0 from a second VM: the render node opened again (its own DRM file and so its own VM, one per open file in the kernel), its own libdrm handle (`amdgpu_device_initialize2`, no deduplication), its own context and its own IB BO; no BO shared with the writer | VISIBLE with the fence seen before the open: a job from another VM shows the write; the fix is possible. It does not say which part did it: the IB's `ACQUIRE_MEM` or the kernel fence's own GL2 write-back at the job's end (as `l2wb` / `l2job`, not separated). HIDDEN with the fence seen: the write-back from another VM does not show it (the GL2 write-back would be per VM, against the inference); the fix is not. HIDDEN without the fence before the open: the second VM's job was held (by the ring or the scheduler) while graphics waited |
| `l2vmblk` | as `l2vm`, and at S seen the title VM gets an extra job that stays blocked: a graphics IB X behind the waiting job on Ariel's graphics context, then a compute job B on a second context of the title VM depending on X's fence (`amdgpu_cs_request.dependencies`); B must read 0 at the open and 1 after it | VISIBLE with the fence before the open: the scheduler does not hold one entity's job (the second VM's write-back) behind another entity's unmet dependency (B's on X). Not a shared-ring result: B is held in the scheduler and never reaches a ring, and the kernel may give each context's compute entity a different compute ring (its scheduler list holds every compute ring; Linux v6.18 `amdgpu_ctx.c` `amdgpu_ctx_init_entity`, `drm_sched_entity_select_rq`, read, lines not checked here). Not covered: the title VM's own page-table or BO-move dependency (`vm->last_update`), the mechanism inferred for screen2; the probe has no sourced way to make one without a memory change, and the kernel's patch 0003 changed the one `vm_unmap_probe.c` used |

Neither case exercises amendment 3's "To decide" case 4 (a write-back queued behind another
queue's job that waits on the GPU, on a shared compute ring): no job of either case waits at a
`WAIT_REG_MEM` on a compute ring.

Safety as the other cases (the gate always opened: the iteration, `ariel_stop`, the 1.5 s
watchdog, signals, `atexit`), and every job the probe hands over itself (the second VM's
write-back, X and B) is waited for, up to 1 s each after the open; one not finished is a `[bad]`
line and the run stops there. B waits on X's fence in the scheduler, never at a `WAIT_REG_MEM` on
the GPU. Board runs: `python tools\ariel.py test system-labelvis labelvis-l2vm`, then
`labelvis-l2vmblk`, one at a time.

## Results of the second VM's write-back (2026-12-08, the board, commit of the same day)

One case per run, 20 iterations each, exit 0, each run's `tests/*.dmesg` empty. Labels in GTT, as
in "Results" above.

| Case | Result | Run (`captures/`) |
|---|---|---|
| `l2vm` | VISIBLE 20 of 20: the label seen 0.116-0.161 ms after the second VM's hand-over (mean 0.129); its fence seen before the gate's open 20 of 20 | `20261208-172637-system-labelvis` |
| `l2vmblk` | VISIBLE 20 of 20: 0.115-0.169 ms after the hand-over (mean 0.131), the fence before the open 20 of 20; the title VM's B read 0 at the open and 1 after it, X 1 after it, 20 of 20 (the blocked pair held as built) | `20261208-172702-system-labelvis` |

What it answers: a job from a VM that shares no BO with the writer makes the writer's GL2 write
visible to the CPU, as fast as a job on the writer's own VM (`l2wb`, `l2job`: 0.108-0.292 ms), so
the GL2 write-back is not per VM (the inference above, now measured for this path). With a job of
the title's VM held in the scheduler behind the waiting one, the second VM's job is not held.
What it does not answer: which part of the job wrote back (the `ACQUIRE_MEM` or the kernel's
fence); the title VM's own page-table or BO-move dependency inferred for screen2; a shared ring
behind another queue's GPU wait (amendment 3 case 4); title memory in VRAM; the graphics ring.
What is proposed with it: `sdk/PROPOSAL-compute-queue/amendment-4.md` (G4-A, the write-back from
a VM of the system's own).

Sources: Linux v6.18 `drivers/gpu/drm/amd/amdgpu` (`gmc_v10_0.c`, `amdgpu_ttm.c`, `amdgpu_ib.c`,
`amdgpu_fence.c`, `gfx_v10_0.c`, `nvd.h`, `amdgpu_vram_mgr.c`, `amdgpu_drv.c`), line numbers of
that version.
