# Proposal: the title's compute queues, amendment 4

Part of [the proposal of the title's compute queues](../PROPOSAL-compute-queue.md). It amends
[amendment 3](amendment-3.md) (G-A: a GL2 write-back job on the held queue while a wait carried on
the CPU misses); "the facts table at the top" is the one in [proposal.md](proposal.md).

# Amendment 4: the GL2 write-back from a VM of the system's own (2026-12-08)

Status: **approved 2026-12-08 (the author: "Prossiga", the recommended options)**: G4-A; no
`labelvis-l2vmgfx` case before building ("To decide" 2); the flip finding stays the recorded
deviation for now and gets a measurement and a proposal of its own later ("To decide" 3).
**Built 2026-12-08** (the commit "Compute-queue amendment 4 built", "Concretely" below); the
board run of title F with the author pending. It changes no public SDK function; it changes where
the system's submission hands over amendment 3's write-back job (rule 4: the submission model),
so it is written as an amendment.

Why now: title F's run screen2 stopped (AR-203) with compute queue 0x20's buffer #23 held 2 s at
its opening wait while graphics buffer #37, which writes that label, waited on the GPU for queue
0x20 (amendment 3, "Run screen2"; `private/games/titleF-logs/run-20261208-screen2.launcher.log`
and `.dmesg`). The write-backs of that hold stopped, inferred from the run's counts (not seen),
with one outstanding whose fence never signaled. The inference is that the kernel held that job
behind a dependency of the title's VM that waits for #37. Two board cases measured today hand the
write-back over from a second VM instead, and both showed the write.

### Facts

| Fact | Level, source |
|---|---|
| Run screen2: queue 0x20 #23 held 2 s on 0x2032402ba0 for == 0x63, reading 0x1, nothing of it on the GPU; #37 writes 0x63 there (`WRITE_DATA`, dword 420) and waits at dword 643; the run's write-backs: 258 handed over, 67 holds ended after one, 0 failed. After the stop the kernel names `gfx_0.0.0`'s timeout and a ring reset, no compute-ring timeout | 1, the run's log and `.dmesg` (amendment 3, "Run screen2") |
| That #23's write-backs stopped with one outstanding is inferred from the counts: that build's log named a hold's write-backs only when the hold ended, and #23's never ended. The logging since the 2026-12-08 commit (2026-12-08: one left by an earlier hold named so) shows it at a next stop | 2, the log as built; `system/libs/agc_submit.c` `wb_state` |
| A command submission of the title's VM waits, in the scheduler, for its VM's last page-table update (`vm->last_update`) and for the fences of other owners on every BO it locks, the root page directory included (`AMDGPU_SYNC_NE_OWNER`). The root PD is locked into every submission | 1, Linux v6.18 `amdgpu_cs.c:1165-1173` (`amdgpu_cs_vm_handling`), `:1202-1229` (`amdgpu_cs_sync_rings`), `:908` (`amdgpu_vm_lock_pd`) |
| What can make such a dependency wait for the title's own work: clearing freed mappings syncs to the VM's submissions (`AMDGPU_SYNC_EQ_OWNER` on the root reservation, "Implicitly sync to command submissions in the same VM before unmapping"); a mapping syncs to the BO's moving fences; an invalidated always-valid BO is marked moved and its update runs in the next submission; a TTM copy job depends on every fence of the reservation (`DMA_RESV_USAGE_BOOKKEEP`) | 1 for each line, Linux v6.18 `amdgpu_vm.c:1273-1280`, `:1311-1312`, `:2279-2282` (`amdgpu_vm_bo_invalidate`: always valid moved, else invalidated), `amdgpu_ttm.c:2279`. That one of them held screen2's write-back: 3, inference, not measured |
| Each DRM file has its own VM: `amdgpu_driver_open_kms` makes one per open (`amdgpu_vm_init`); libdrm's `amdgpu_device_initialize2` with `deduplicate_device` false gives a second handle on a second open of the same node | 1, Linux v6.18 `amdgpu_kms.c` (read; the lines not checked against the tree used here); libdrm 2.4.124 `amdgpu_device.c:283-289`, `:172-174` (as `system/label_vis_probe.c` cites them) |
| **Measured, `l2vm`:** the title's `WRITE_DATA` (dst_sel 2 TC_L2, policy LRU) into an NC label, the graphics job then held at a UC gate; 20 ms in, amendment 3's write-back IB (`ariel_agc_wb_build`, `ACQUIRE_MEM` GCR 0x8030) handed to COMPUTE ring 0 from a second VM (the render node opened again, its own libdrm handle, context and GTT heap, no BO shared with the writer): **VISIBLE 20 of 20**, the label seen 0.116-0.161 ms after the hand-over (mean 0.129); the job's fence seen before the gate's open 20 of 20; exit 0, empty `.dmesg` | 1, the board, `captures/20261208-172637-system-labelvis` (commit of 2026-12-08) |
| **Measured, `l2vmblk`:** as `l2vm`, while the title's VM has a compute job B (a second context) whose submission depends on a graphics IB X queued behind the gated job: **VISIBLE 20 of 20**, 0.115-0.169 ms after the hand-over (mean 0.131), the fence before the open 20 of 20; B read 0 at the open and 1 after it, X 1 after it, 20 of 20; exit 0, empty `.dmesg` | 1, `captures/20261208-172702-system-labelvis` |
| What `l2vmblk` shows: the scheduler does not hold one entity's job behind another entity's unmet dependency. Not a shared ring (B is held in the scheduler and never reaches a ring; the kernel may give each context's compute entity a different compute ring), and not the title VM's own page-table or BO-move dependency inferred for screen2 (no sourced way to make one on demand) | 2, the case as built (`research/label-visibility-to-the-cpu.md`, "A write-back from a VM of its own") |
| Not separated by either case: whether the IB's `ACQUIRE_MEM` or the kernel's fence at the job's end (`RELEASE_MEM` with GL2_WB) wrote the GL2 back. Either is the second VM's own job, so the fix does not depend on which | 1, the cases as built; the fence: Linux v6.18 `gfx_v10_0.c:8712-8736` (amendment 3's facts) |
| Not measured: the labels were in GTT (title memory is in VRAM); the second VM's write-back on the graphics ring; a write-back queued behind another queue's job that waits on the GPU on a shared compute ring (amendment 3's "To decide" case 4) | 1, the probe's `[memory]` lines and cases |
| amdgpu has no ioctl that writes the GL2 back without a job: the command list is GEM create / mmap / metadata / wait idle / VA / op / userptr, CTX, BO_LIST, CS, INFO, WAIT_CS, WAIT_FENCES, VM, FENCE_TO_HANDLE, SCHED, USERQ (signal, wait) | 1, libdrm `amdgpu_drm.h:41-59` (`DRM_AMDGPU_*`, as installed in `ariel-dev:f44`) |

### Options

#### G4. Where the write-back job comes from

- **G4-A. A VM of the system's own for every write-back (recommended).** At the first title
  queue's start the system opens the render node a second time (its own DRM file, so its own VM),
  makes its own libdrm handle (`amdgpu_device_initialize2`, no deduplication), one amdgpu context
  and one small GTT heap holding the write-back IBs (one per ring, as `ariel_agc_wb_build` pads
  them). Every queue's write-back goes through it: a compute hold on that context's compute ring,
  a graphics hold on its graphics ring (the ring choice of amendment 3, unchanged). The rest of
  amendment 3 is unchanged: first miss, then every 1 ms, at most one outstanding per queue. No
  dependency of the title's VM (page tables, moves, the root reservation) can hold the job: its
  VM has only the system's IB heap. The board showed this path in 0.115-0.169 ms (both cases,
  20 of 20). The GL2 is one per device (inference; the cases are its evidence, not a source).
- G4-B. Keep the write-back on the title's VM and fall back to the second VM when one is
  outstanding longer than N ms. Not recommended: two paths for one job, N has no source (every
  such stop costs N ms first), and the fallback is the same second VM G4-A uses alone, measured as
  fast as the title-VM write-back (0.115-0.169 ms here against amendment 3's 0.108-0.292 ms).
- G4-C. Give the wait back to the GPU (the CP reads through the GL2). Not recommended, as in
  amendment 3 G-B: a wait that lasts is a hang to the kernel, 10 s and a ring reset (amendment 2,
  run `ao2q`); screen2 ended in a ring reset already.
- G4-D. Map labels or all title memory UC. Not recommended, as amendment 3 G-C and G-D: a label
  is not known when its memory is mapped; all of it UC puts every title access past the GL2.
- G4-E. Let more than one write-back be outstanding on the title's VM. Not recommended: if the
  first is held by a dependency of the VM, so is every later one; it adds submissions and
  nothing else.
- No write-back without a job: amdgpu gives user space no cache-flush ioctl (facts).

### Cost

- **One more DRM file, VM and context for the system's life** (as built: from the first
  write-back to the title's end; nothing in a run whose holds never miss): the second VM's root
  page directory and the page tables of one 4 KiB GTT BO holding the one write-back IB; the context's scheduler entities. Not measured: the probe's `[memory]` lines report the same VRAM used (229
  MiB) in both runs, which does not resolve a few KiB.
- **Per write-back:** the same job as amendment 3 (8 dwords and padding, the kernel's fence); its
  VM now differs from the title's, so its job takes a VMID of its own (Linux v6.18
  `amdgpu_ids.c:398` `amdgpu_vmid_grab`, read), which may need a flush when a VMID is reassigned;
  not measured. Only while a hold misses, as before.
- **Latency:** unchanged in the board's numbers (0.115-0.169 ms after the hand-over).

### Where this differs from the PS5

Checked against `docs/PS5-ALIGNMENT.md` (2026-12-08): the row "A title's wait on memory in a
buffer's opening is carried out by the system's worker on the CPU, not by the CP" already names
the write-back as a cost of W-A; G4-A changes only which VM hands it over, not what the title
sees. The console has no write-back to place (its CP reads through the GL2). Whether the PS5's
system submits GPU work of its own beside a title's is not known (`docs/PS5-ALIGNMENT.md`, "The
system over a running title": how the system draws over a game is not known); the second VM is
a resource of the system's submission, not a layer the title calls. No new row for G4-A.

### Not in this amendment

1. **A write-back behind another queue's GPU wait on a shared compute ring** (amendment 3 "To
   decide" case 4): a VM of its own does not change the ring. If the kernel places the second
   VM's compute entity on the ring where a title job sits at a `WAIT_REG_MEM`, the write-back
   waits behind it. G4-A could prefer the graphics ring for a compute hold whose writer is
   graphics, but the writer is not known at the hold. Open; the held line names an outstanding
   write-back and its age, which tells it from a VM dependency only together with the ring's
   state. **As built it is wider than under amendment 3** (review of the build, 2026-12-08): the
   system's VM is one context with one compute entity whose jobs run in order, so one write-back
   stuck there holds every later one, of every queue, for the rest of the run (each queue keeps
   its one outstanding), where amendment 3 lost only that queue. The sign in the log: a system-VM
   write-back outstanding for long on every held queue at once.
3. **A GPU reset:** the system VM's context may be lost after one (run screen2 ended in a gfx ring
   reset after its stop); later hand-overs on it are refused, counted and named once per hold, and
   nothing falls back to amendment 3's path (the fallback covers only a VM that could not be made).
4. **Follow-ups from the build's review, not built yet:** after a fence read that fails, a new
   system-VM write-back is handed over while the old one may still be pending (bounded by the
   kernel's per-entity job limit, which would block the hand-over under the VM's mutex); a control
   that the fence is looked at on the write-back's own context.
2. **Every flip waits for all of the title's GPU work in flight** (a side finding of the screen2
   analysis, inference from sources, not measured). A title's display buffer is in its direct
   memory, a `VM_ALWAYS_VALID` BO (`system/libs/videoout.c:1052-1060`,
   `system/libs/kernel_direct.c:684`), whose reservation is the VM's root one (always-valid BOs
   share it: Linux v6.18 `amdgpu_gem.c` `amdgpu_gem_object_create`, read, lines not checked).
   Every submission adds its fence to every locked object, the root PD included, as a WRITE
   fence (`amdgpu_cs.c:1337-1352`); the display's `prepare_fb` takes the buffer's implicit fences
   (`amdgpu_dm_plane.c:980`, `drm_gem_plane_helper_prepare_fb`; that helper's fence reading is in
   `drm_gem_atomic_helper.c`, not checked here). So a flip waits for every job of the title's
   VM handed over before it, compute queues and the next frame's graphics included. The PS5's
   flip is a packet in the title's graphics stream (`docs/PS5-ALIGNMENT.md`, the flip row), so it
   follows the graphics work before it; whether it also waits for other work is not known. Recorded as a known
   deviation in `docs/PS5-ALIGNMENT.md` (a "Not chosen" row); a topic of its own (a board
   measurement first).
3. Why title F's earlier 0x63 writes reached the CPU within 1 ms (amendment 3 "To decide" 1): the
   `[pending]` decode since the 2026-12-08 commit answers it at the next stop.

### Concretely (G4-A), built 2026-12-08

What the proposal said before approval, kept for the record: (1) a board case
`labelvis-l2vmgfx` before building (dropped by the approval); (2) the VM made with the first
title queue, one IB per ring, a failure a named stop at the start; (3) no offline test of the VM
choice, a `label_vis_probe` case through the system's `wb` op instead. What was built differs in
(2) and (3), as the main session's brief for the build set it after the approval; each difference
and its reason:

1. **The system's own VM** (`system/libs/agc_submit_gpu.c`, "The system's own VM"): the render
   node of the title's GPU opened a second time (`O_CLOEXEC`), its own libdrm handle
   (`amdgpu_device_initialize2`, no deduplication), one context, one 4 KiB GTT BO (write-combined,
   always valid in that VM, no BO list: the flags of the probe's heap) holding amendment 3's IB
   (`ariel_agc_wb_build`, padded for the compute ring of that handle). The node comes from
   `drmGetRenderDeviceNameFromFd` on the title device's fd, not from its path as the probe did:
   from the launcher the device is the lease fd (`ARIEL_DISPLAY_FD`, `sdk/src/device.c`), which
   has no path. Whether that name resolves from a lease fd is **not checked on the board**; if not,
   item 3's fallback is taken and named.
2. **One ring: COMPUTE ring 0 for every write-back**, a graphics hold's too (G4-A's text said a
   graphics hold on the second VM's graphics ring). Why: the compute ring is the path the board
   measured (`l2vm`, `l2vmblk`); graphics ring 0 is the ring every title graphics job is handed to,
   where a write-back would queue behind a title job waiting on the GPU (inference: one ring's
   jobs run in order). A graphics hold's write-back on the compute ring is not measured either
   (the write it shows would come from a compute writer); the title run is its first evidence.
3. **Made at the first write-back, not at the first title queue**; a failure is printed once by
   the backend (the step and the error), what was made is released, and `agc_submit.c` hands every
   write-back to the held queue's own context as amendment 3 built it, named once (`[waits] the
   GL2 write-back's own VM could not be made (N): write-backs go on the held queue's own context`),
   never retried. Why lazy: a run whose holds never miss pays nothing (amendment 3's "nothing while
   no hold misses"), and the VM's cost (its root page directory, a VMID while its job runs) is paid
   only by a run that needs it. Why amendment 3's path and not a stop or none: that path passed
   the board in run screen1 (2792 write-backs); no write-back at all is the twelfth run's freeze; a
   stop would end a run that amendment 3 alone carries most of the way. The run's lines say which
   path was taken.
4. **The interface** (`system/libs/agc_private.h`): `wb` and `wb_done` keep their signature; the
   queue `AGC_WB_SYSTEM_VM` names the system's VM; a new op `wb_vm` makes it once and answers 0
   or the failed step. The choice is in `agc_submit.c` `wb_target`, which the offline fakes run.
   Period 1 ms, one outstanding per queue, the counters and amendment 3's logging unchanged; the
   outstanding one's fence is looked at on the context it went to. Lines: the held line and the
   stop's queue line end with "write-backs from the system's own VM (amendment 4)" (or "on the held
   queues' own contexts (the system's VM could not be made)"); the buffer's write-back line and the
   run's count line name it too.
5. **Lifetime**: as the title's device, kept for the process's life (`ariel_run.c` never closes
   it), `O_CLOEXEC`, no atfork (the device has none; the title's process starts programs only by
   `posix_spawn`, `tts2_espeak.c`, which closes every fd from 3 in the child).
6. **Tests** (`system/test_agc_submit.c` `wb_vm_tests`, 8 checks; 496 in all, 0 bad): the fake
   GPU gets `wb_vm` and a "title VM blocked" mode, run screen2's inference (a write-back on the
   held queue's own context neither shows the value nor signals). With it, a held wait on queue
   0x20 and on the graphics queue passes, every write-back to `AGC_WB_SYSTEM_VM` (20 each), none
   to the held queue's context, every fence looked at there; the lines name the VM; with `wb_vm`
   failing (-8) the refusal is named once, the write-backs go on the held queue's context and the
   wait passes. Amendment 3's `wb_tests` run unchanged on a fake without `wb_vm`. Control
   `test_agc_submit_m8` (`AGC_WB_MUTATION=2`: amendment 3's path, the held queue): the five
   "write-back VM:" checks fail (`make -C system check`, a target of its own and a prerequisite of
   check). Not offline: the backend's own steps (the open, the context, the submission on the
   second VM); `label_vis_probe --selftest` 33 checks, 0 bad, links the changed backend.
7. **Not built**: a `label_vis_probe` case through the system's `wb` op (proposal item 3); the
   title run covers the path, and the probe's `l2vm` measured the same IB from the same kind of VM.
8. Board, the author present: title F from the launcher as screen1 / screen2. Look for the
   backend's line "the GL2 write-back's own VM (amendment 4): ... opened again" (or its failure),
   the write-back counts, and whether a hold misses with one outstanding.

### To decide (amendment 4)

Decided 2026-12-08 (the author: "Prossiga"): 1 G4-A; 2 no `labelvis-l2vmgfx` before the build;
3 the flip finding left as the recorded deviation, its own measurement and proposal later.
**For the author to confirm** (decided while building, "Concretely" 1-3, not in the text approved):
a graphics hold's write-back on the compute ring too; the VM made at the first write-back; a VM
that cannot be made falls back to amendment 3's path, named in the log, instead of a stop.

1. G4-A (recommended), G4-B, or none of them (keep amendment 3 as built and collect a next stop
   with the new logging first).
2. Whether step 1 (`labelvis-l2vmgfx`) runs before the build or the build keeps amendment 3's ring
   choice and the title run measures it.
3. The flip finding ("Not in this amendment" 2): a separate measurement and proposal, or left as
   the recorded deviation for now.
