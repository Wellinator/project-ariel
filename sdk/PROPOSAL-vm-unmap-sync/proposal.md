# Proposal: a title's GPU unmaps do not wait for its own GPU work (2026-11-29)

Status: **approved 2026-12-01 ("prossiga" after the board probe: options 1A and 2A, the
recommended ones).** Proposed 2026-11-29. Written on the title D track
(`TODO/part3-title-d.md`, "Why #19935 did not start"). It is not an SDK API change, since the
title never sees it. It is a proposal because it changes the image's kernel (`os/`, done on
`main`), next to the power track's patches. Nothing here touches `os/` or the board until it is
approved. The patch, built 2026-12-01, is
`os/br2-external/patches/linux/0003-drm-amdgpu-vm-unmap-explicit-sync-param.patch` (the draft it
replaced is gone from this folder).

## What is needed

Title D's loading stops on a GPU wait that never ends (launcher runs `s1` and `s2`,
2026-11-26). Graphics buffer #24183 runs and waits on the GPU for a label that compute queue
0x3d writes. 0x3d's next buffer, #19935, is handed to the kernel but never starts. The kernel
holds it behind a page-table update, and that update waits for #24183. Nothing in Ariel's
submission can break the cycle, because the order is made in the kernel. The fix must hold for
any title that unmaps or remaps memory while its GPU work runs. Title D does this 43,813 times
in one loading.

## Facts from the sources (linux 6.18.62, the image's tree, read 2026-11-29)

| Fact | Level, source |
|---|---|
| Clearing a VM's freed mappings first syncs to every command submission of the same VM: AMDGPU_SYNC_EQ_OWNER on the root reservation, "Implicitly sync to command submissions in the same VM before unmapping" | 1, `amdgpu_vm.c:1568-1585` (`amdgpu_vm_clear_freed`) |
| That clear runs from the GEM_VA ioctl (no DELAY_UPDATE) and from every CS | 1, `amdgpu_gem.c:765, 984-985`; `amdgpu_cs.c:1151` |
| A CS's fence is added to every locked object's reservation, the root PD's included, with usage WRITE; job owner = the file's VM | 1, `amdgpu_cs.c:310, 940, 1356-1371` |
| Page-table updates are jobs on the VM's one delayed SDMA entity, run in order; a map of an always-valid BO becomes `vm->last_update` | 1, `amdgpu_vm_sdma.c:45-48, 58`; `scheduler/sched_entity.c:468-476`; `amdgpu_vm.c:1350-1351` |
| Every CS depends on `vm->last_update` and on the bo_vas' `last_pt_update` | 1, `amdgpu_cs.c:1167-1205` |
| An unmap with no map after it does not hold a later CS: the clear's fence goes to the root reservation as BOOKKEEP only, and the CS's own clear drops its fence | 1, `amdgpu_vm_sdma.c:131-132`; `amdgpu_cs.c:1151`; `amdgpu_sync.c:204-208` |
| The 6.18 GEM_VA flags are DELAY_UPDATE, the page bits and MTYPE; there is no explicit-sync flag. REPLACE frees the old pieces through the same clear | 1, `include/uapi/drm/amdgpu_drm.h:877-931`; `amdgpu_vm.c` `amdgpu_vm_bo_clear_mappings` |
| AMDGPU_SYNC_EXPLICIT still syncs to moves (owner UNDEFINED) and skips the VM's own submissions; it also drops the fences of other amdgpu devices that EQ_OWNER kept, irrelevant on one GPU | 1, `amdgpu_sync.c:182-229, 216-220` |
| On a graphics VM the clear does not flush the TLB: the flush fence exists only with `vm->need_tlb_fence`, set only for user queues or a compute VM; otherwise the VMID is flushed when the next job grabs it. A job still running may keep reaching the old pages through cached translations | 1, `amdgpu_vm.c:1085, 2603, 2742` |
| A freed BO's memory is not released while its reservation has unsignaled fences (delayed destroy); always-valid BOs share the root reservation, which holds every CS fence | 1, `ttm/ttm_bo.c:259-280`; `amdgpu_cs.c:1356-1371` |
| A BO with a reservation of its own (Ariel's flexible userptr BOs) holds only the fences of the submissions that listed it; on GEM close it also gets the clear's fence, which today waits for every submission of the VM | 1, `amdgpu_cs.c:1356-1371`; `amdgpu_gem.c:343-350`; Ariel lists one only when the walk sees its address, `system/libs/kernel_direct.c:1632-1636` |
| On gfx10 a GPU access to a cleared page of a title VMID faults to the dummy page, with no retry (CONTEXT1+ setup); `vm_fault_stop` default 0. That the GPU then does not hang is inferred from these settings, not measured | 1 for the settings, `gfxhub_v2_0.c:176-179, 283, 309-314`; `amdgpu_gmc.c:949-961`; `amdgpu_drv.c` `amdgpu_vm_fault_stop`; 3 for no hang |
| The image sets no `amdgpu.vm_update_mode`, so a graphics VM's tables are updated by SDMA | 1, `os/kernel/arielos.fragment:40`; `amdgpu_vm.c:2603, 2870-2883` |
| Ariel removes a GPU mapping without waiting for the GPU on a fixed reservation over memory in use, and waits up to 2 s for idle on `sceKernelMunmap` (removed 2026-12-07, Amendment 1 below) | 1, `system/libs/kernel_direct.c` `reserve_over`, `wait_gpu_idle` |
| Whether the console's unmap waits for the title's GPU work | **not sourced**. Kyty, an emulator, waits for idle (`libkernel-spec/memory-ranges.md`) |

## What is closest to the PS5

On the console, the title manages its memory and the GPU's view of it, and orders its own
work. Nothing in the sources says that the system makes an unmap wait for the title's GPU work.
A kernel that does that adds an order the title did not ask for. That is option 1A. It is level
3 (inferred), not sourced; `docs/PS5-ALIGNMENT.md` has no row on it.

## Options

### 1. Where the wait goes

- **A. A kernel parameter on the image (recommended).** `amdgpu.vm_unmap_explicit_sync=1`
  makes `amdgpu_vm_clear_freed` sync with AMDGPU_SYNC_EXPLICIT instead of EQ_OWNER, so it still
  waits for moves but not for the VM's own submissions. Three lines of logic
  (patch 0003); the default (0) is upstream's behaviour. It applies to every process on
  the image. Only Ariel's processes run there, and they all follow the console model. Bazzite's
  kernel is untouched.
  - The guarantee given up, for every DRM client on the image: with EQ_OWNER the clear's fence
    went onto a freed BO's reservation and waited for the VM's jobs (`amdgpu_gem.c:343-350`).
    With 1, a BO that a running job uses without listing it keeps no such fence, so its memory
    can be reused while that job still writes through stale translations.
  - Ariel is covered: its BOs are VM_ALWAYS_VALID or listed (`system/libs/agc_submit_gpu.c`
    near line 8; `sdk/src/display.c:257`), and its flexible userptr ranges are covered by the
    quarantine (Safety).
- **B. A per-mapping flag in GEM_VA.** Only mappings made with an Ariel flag skip the sync. This
  is narrower, but it invents a uAPI bit, must keep the flag in `amdgpu_bo_va_mapping`, and needs
  `amdgpu_bo_va_op_raw` in `kernel_direct.c`. It costs more for no gain on an image with no
  other GPU clients.
- **C. Ariel keeps the GPU mapping until the work handed before it has finished.** No kernel
  change, but the title remaps the same address right away (the log: reserve over, then a map at
  the same VA), so the new map has to wait or fail. That brings the wait back on the CPU.
- **D. Wait on the CPU for the GPU before an unmap** (Kyty's way, already on `sceKernelMunmap`,
  2 s). It cannot drain: the work in flight waits for work the title has not handed over yet.
  `s1` shows "14 title GPU buffer(s) still queued after 2 s" three times before its stop.

### 2. Where the parameter is set (with 1A)

- **A. In the image's built-in command line** (`CONFIG_CMDLINE`, `os/kernel/arielos.fragment`),
  next to `ttm.pages_limit` (recommended). It is on from boot, for the launcher too.
- **B. Writable at run time** (`0644`, set by `ariel-run`). This adds a moving part, and a
  wrong value would show up only under load.

## Safety

- **Direct memory.** No page is reused while the GPU may still touch it. The clear writes
  page-table entries only, the BOs are always valid (their reservation holds every CS fence),
  and Ariel's pool keeps them in any case (facts above).
- **Flexible memory (a gap already open on the stock kernel, closed in Ariel).** A flexible
  mapping's userptr BO is freed by `reserve_over` and `sceKernelMunmap` (`kernel_direct.c`), and
  its host pages go when the VA is released. Userptr pages are not pinned (`amdgpu_hmm.c:210`,
  `hmm_range_fault`).
  - Correction of 2026-12-01 (the quarantine's implementation): the MMU notifier waits on
    `bo->parent->tbo.base.resv` (`amdgpu_hmm.c:80-82`), and a userptr BO's parent is the VM
    root (`amdgpu_gem.c:550`).
  - But Ariel already frees the BO before the pages go, and the last GEM reference unregisters
    the notifier (`amdgpu_gem.c:156-161`, `587-588`; no BO list or job keeps one,
    `amdgpu_cs.c:1410, 1435`). So on the stock kernel too nothing waits when the pages go.
  - The page-table entries stay valid until the clear runs after the VM's work. So a buggy
    title's GPU write in flight could already land in host pages that Linux has given to
    someone else.
  - The patch makes the clear come sooner, which narrows the window; it does not open the gap.
    For a correct title nothing changes: it does not touch memory it has unmapped.
  - Deferring the BO's free does not help, because the pages are not pinned (review of
    2026-11-29).
  - The remedy in Ariel: on removing a flexible GPU mapping, move its host pages to a
    quarantine range with `mremap(MREMAP_MAYMOVE | MREMAP_FIXED)` instead of unmapping them.
    The title's VA is free at once. The quarantine is unmapped once the submissions handed over
    before the removal have finished, drained by their fences. A stray GPU write then lands in
    the title's own quarantined pages, and the VA is reused at once.
  - Order: free the BO first, then move the pages. The last GEM reference unregisters the
    userptr notifier (`amdgpu_gem.c:156-161`, `amdgpu_hmm_unregister`). Otherwise the move's
    invalidation waits, with no timeout, for the BO's listed fences (`amdgpu_hmm.c:80`), and a
    listed submission that waits for work the same thread hands over later deadlocks on the
    CPU. That the last reference goes at the free (no submission keeps a GEM reference) is
    to be checked while building it; until then, "no CPU wait" holds only with that order.
  - Not covered: page migration of the quarantined pages has the same notifier path. That
    exists without the patch too.
  - The move keeps the pages: it moves the page-table entries (`mm/mremap.c:791-868`
    `move_page_tables`, `move_ptes`). It fires the old range's notifier as MMU_NOTIFY_UNMAP
    (`:813-815`), which waits only for the BO's listed fences. This is part of 1A (step 3).
- **A title bug.** A title that unmaps memory its GPU work still uses gets a VM fault or a
  stale access. Once its translations are gone it reads the dummy page, its writes go nowhere
  and the kernel logs a VM fault; until the VMID is flushed (the next job that grabs it; facts
  above) a job still running may keep reaching the old pages. That the GPU does not hang is inferred from
  the fault settings (facts above), not measured. On the console the same bug is the title's.
- **Voltage and clock.** Not touched.

## Steps and checks

1. **Offline, now (title D track).** This proposal, the draft diff, and the board probe
   `system/vm_unmap_probe.c` with its selftest and plan (`tests/plans/system-vmunmap.tests`).
   - Cases `map` (unmap + map), `unmap` (unmap only) and `none` (nothing).
   - Not told apart: a hold in the kernel's scheduler from the compute worker's CS ioctl
     blocking on the CPU. The sources show no such CPU wait, and the fix removes either.
   - A stop by Ariel during a case writes L first, so no graphics wait is left behind. The one
     path left that nothing releases: the CP not seeing the CPU's write of L at all. L is on a
     UC mapping with the gate's flags (`agc_submit_gpu.c:121-134`), and the warm-up tests that
     before the timed part.
   - Pre-registered: on the stock kernel `map` HELD and `unmap`, `none` FREE; with the patch
     all FREE.
   - `none` is the control that the probe sees compute run while graphics waits.
   - The CPU releases the graphics wait after 800 ms, so a held case ends without a hang.
2. **On the board, current image, between two of the power track's measurement series.** The
   probe's three cases, one run each, to prove the cause on stock 6.18 (`map` HELD). **Done
   2026-12-01** (the author released the idle board). `none` FREE (`20261201-171248`), `map` HELD
   (`20261201-171312`; C written only after the CPU's release at 800 ms), `unmap` FREE
   (`20261201-171334`). All as pre-registered, the dmesg empty after each.
   `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`.
3. **After approval.** The patch becomes `os/br2-external/patches/linux/0003-...` on `main`, and
   the parameter goes on the command line. In the same step Ariel quarantines a removed flexible
   mapping's host pages until the submissions handed over before the removal have finished
   (Safety). Its test: a pending buffer that did not list the BO, and reaches it only through a
   descriptor, writes after the removal. The write must land in the quarantined pages, which the
   CPU reads there. Control: without the quarantine, the pages are gone before the write.
   - The patch number is agreed with the power track, which owns 0001 and 0002 and may add more.
   - Changing the patch set rebuilds the kernel (`os/build.sh`, the patch fingerprint).
   - The new image goes on the board only between the power track's series, never in the
     middle of one.
   - Checks: `os/build.sh selftest` (the applied list names 0003), the QEMU boot test, and the
     probe on the board (all FREE).
   - **Done 2026-12-01:** the 2026-12-01 commit, review PASS. The image was synced to the board and the
     parameter read as 1. The probe gave `none`, `map` and `unmap` all FREE
     (`20261201-185927`, `-185944`, `-190002`). The quarantine's GPU-write board test has not
     been run.
4. **Title D's loading** by the launcher, with the author at the screen.

## To decide

1. Option 1: A (recommended), B, C or D.
2. Option 2: A (recommended) or B.
3. Step 2: may the probe run on the current image when the power track is between series? It
   is one run per case, gfx-ok, with no hang expected. **Answered 2026-12-01: yes (the board
   idle); run, outcome as pre-registered (step 2).**

## Amendment 1: Ariel's own 2 s wait before a change of the title's memory (2026-12-07)

Status: **approved 2026-12-07 ("prossiga com as recomendações": A1, B1, C1).** Written on the title D track. No code
changes until it is approved.

### What is needed

Option 1D above, Ariel's CPU wait for its own queues before a memory change (`wait_gpu_idle`,
`system/libs/kernel_direct.c:1243`, up to 2 s), is still in place on four paths. It does not
drain: the queued work waits on the GPU for labels that the title writes later. Title D's
launcher run `h2` (2026-12-01) has 1,403 lines "still queued after 2 s", the long black screen.
Run `u1` (2026-12-01, patched image): `sceKernelMunmap` took 19.3 s in all, at most 2.0 s per
call. Option 1A and the quarantine (2026-12-01) were made so the memory stays safe without it. This
amendment checks that for each path.

### Facts from the code (title-d at the 2026-12-07 commit, read 2026-12-07)

| Fact | Source |
|---|---|
| A submission's addresses are walked once, on the title's thread, in `sceAgcDriverSubmit`, before the buffer is queued. The worker does not walk it again at hand-over | `system/libs/agc_submit.c:336-350, 2927` |
| A walked range in flexible userptr memory stops the run at submission. So a queued buffer's walked addresses are direct memory or a module image | `agc_submit.c:2915-2918` |
| The kernel BO list holds the GDS BO only. Direct memory is VM_ALWAYS_VALID BOs, so a removal cannot make a wrong BO list | `system/libs/agc_submit_gpu.c:143, 324, 686`; `kernel_direct.c:684` |
| At hand-over the worker reads Ariel's mapping tables in one place: the tessellation factor ring's check, which stops the run if the ring is no longer one direct range | `agc_submit_gpu.c:172-180` |
| The worker reads wait labels in title memory on the CPU (the waits carried on the CPU). A label in a range unmapped meanwhile faults Ariel's worker (SIGSEGV) | `agc_submit.c:2093-2095, 2134-2140` |
| The wait skips the buffers already held at a CPU wait. It covers only the buffers that can run now | `agc_submit.c:2750-2762` |
| A removed flexible GPU mapping's pages go to the quarantine until every buffer queued before the removal has finished. The mark counts buffers at queueing, not at hand-over, so Ariel's software queue is covered too. BO free comes first, then the move | `kernel_direct.c:2036-2091`; `agc_submit.c:2676, 2712, 2810-2816` |
| The quarantine stops the run when full (256 ranges or 8 GiB of addresses) | `kernel_direct.c:1977-1978, 2054-2056` |
| Two removal paths already have no wait: a fixed reservation over memory in use (`reserve_over`) and `sceKernelReleaseDirectMemory` | `kernel_direct.c:2109-2145, 1282-1291` |
| A display buffer's registration copies its direct pages on the CPU into a VRAM BO, then remaps every view at the same address. When buffers are left after the wait, the buffer stays in GTT and nothing is copied. The wait runs before `MEM_LOCK`, so work handed between the two is not covered | `kernel_direct.c:2625-2628, 2687-2711, 2734-2745`; called from `system/libs/videoout.c:1052` |
| Whether the console waits for the title's GPU work on an unmap, or moves display buffers at all | **not sourced** (see "What is closest to the PS5") |

### Per path

1. **`sceKernelMunmap`** (`kernel_direct.c:2276`) **and batch munmap** (`:2892`, once before the
   first unmap). Direct pages stay in the pool and flexible pages go to the quarantine, so the
   wait gives no memory safety. It only makes two stops less likely, and only for a title that
   unmaps memory its own queued work still names: a factor ring in the range, or a CPU-carried
   wait's label in the range (SIGSEGV today). On the console that is the title's bug.
2. **A fixed map over a mapping** (`wait_if_replacing`, `:1633`). The same as 1. The new mapping
   takes the address, and queued work sees it, which is the console's model of addresses.
3. **A display buffer's registration** (`:2627`). The copy must not race GPU writes to the old
   pages: a write after the copy is lost. The wait guards the copy, not memory safety, and it is
   not tight: it is taken before the lock.

### What is closest to the PS5

On the console the title owns its memory and the order of its GPU work. No source shows an unmap
that waits for it. Ariel's wait is its own guard, after Kyty (an emulator). Removing it on paths 1
and 2 is level 3 (inferred), as option 1A was. The console has no display buffer move at all;
Ariel moves it so that scan-out reads VRAM (`PROPOSAL-direct-memory-placement`). Ariel must not
lose the title's writes for it.

### Options

**A. Paths 1 and 2.**
- **A1. No wait (recommended).** The call returns once Ariel's tables and the kernel's VM are
  changed, as `reserve_over` and `sceKernelReleaseDirectMemory` already do.
- A2. Keep the wait with a shorter limit. It still never drains in title D, so it only adds a
  smaller delay to each call. No source gives a limit.
- A3. Keep it as it is (2 s).

**B. A title that unmaps memory its queued work names (with A1).**
- **B1. A named stop, checked under the lock at the unmap (recommended).** If the range holds the
  factor ring, or the label of a queued CPU-carried wait, the run stops with a line that names
  the call and the address. This replaces the worker's SIGSEGV and the preamble's late stop with
  a clear message at the point of the bug. Nothing is guessed: the console's answer (the GPU
  reading an unmapped label) is not sourced, so it stays a stop.
- B2. Nothing more: the existing stops (preamble) and the worker's fault.

**C. Path 3, a display buffer's registration.**
- **C1. The mark under the lock, no wait (recommended).** Take `ariel_agc_submit_mark` under
  `MEM_LOCK`. If any buffer queued before is still pending, the buffer stays in GTT (today's
  answer after 2 s, with its line), with no wait. Otherwise it moves. This closes the gap between
  the wait and the lock. The cost: a title that registers while its queues are busy scans out
  from GTT. The line is counted on the board run.
- C2. Wait for the mark only (up to 2 s), then GTT. That is tighter than today, but it still
  blocks on label-gated work.
- C3. Keep it as it is.

### Steps and checks (with A1, B1, C1)

1. Claim libkernel (the three entry points), as `docs/WORKFLOW/parallel-tracks.md` "Claims" says.
2. Code and tests in `system/test_kmem.c`:
   - a munmap and a fixed map over a mapping with a runnable buffer queued return without waiting
     (under 50 ms). Control: a mutation that brings the wait back takes about 2 s;
   - B1: an unmap of the range that holds a queued wait's label, and an unmap of the factor
     ring's range, each stops with its line. Control: an unmap next to the range goes on;
   - C1: a registration with a pending mark stays in GTT at once, and with none it moves.
     Control: a mutation that judges the mark before the lock;
   - then `make -k -C system check`.
   - **Done 2026-12-07** (tests of the same day). `wait_gpu_idle`, `wait_if_replacing` and
     `ariel_agc_submit_idle` removed; `unmap_named` in `munmap_locked` asks `ariel_agc_submit_names`
     (agc_submit.c: the ring while a graphics buffer is queued, every CPU-carried wait's label not yet
     past) under `MEM_LOCK` (order g_mem -> g_qlock); `ariel_direct_to_vram` judges
     `ariel_agc_submit_mark` under `MEM_LOCK`. test_kmem case 17 (a, b, c): 837 checks, 0 bad;
     controls test_kmem_m30 (the 2 s wait back) fails 17a, m31 (the mark before the lock) fails 17c.
     test_agc_submit: the names query against a held compute and graphics buffer, with controls
     (ranges next to the label, ring with no graphics buffer, after the drain): 451 checks, 0 bad.
     `make -k -C system check` exit 0.
3. Board, headless, unattended, from this folder on `main`'s image: title D, 300 s, the same
   command as `u1`. Expected: no "still queued after 2 s" line, no quarantine-full stop, no new
   dmesg line, the title at least as far as `u1`. Count `sceKernelMunmap`'s time (`u1`: 19.3 s)
   and the display buffers left in GTT.
   - **Done 2026-12-07, run `w1`** (built from the 2026-12-07 commit; the later commits of the step change
     tests, docs and compile-time mutations only). 300 s, no trap, the dmesg one "stack depth"
     line as in `u1`. "still queued after 2 s": 0 (`u1` 91). `sceKernelMunmap`: 818 calls,
     0.19 ms on average (`u1`: 811 calls, 23.7 ms on average, 19.3 s in all, up to 2 s each).
     Flips 5,190 (`u1` 4,515), steady from about 55 s (`u1` about 85 s). No B1 stop, no
     quarantine use, no display buffer left in GTT (C1's GTT path never fired). Warnings: only
     `clock_gettime` id 0x14, as in `u1`. No call of `u1` missing. Caveat: `u1` was a profiled run
     with diagnostic lines, `w1` was not, so the two are not quite the same kind of run.
4. Review gate, then land on `main`. Review 1 FAIL (docs), review 2 FAIL (one stale doc line), review 3 FAIL (one
   comment); each fixed by a new commit; review 4 PASS (2026-12-07).

### Not covered by B1 (review of the 2026-12-07 commit)

- `sceKernelReleaseDirectMemory` and a fixed reservation over memory in use (`reserve_over`) had
  no wait before Amendment 1 and had no B1 check: either could still remove a CPU-carried wait's
  label, and the worker then faulted reading it. **Closed 2026-12-09:** both ask `unmap_named`
  before anything changes (the release for each view's part of the released offsets, by its VA),
  `test_kmem` case 17d with controls m33 and m34.
- Labels of waits left on the GPU, and any other address a queued buffer names, are not checked
  (the submission walk does not keep them).
- A buffer walked but not queued yet (a title thread blocked handing it over to a full queue) is
  not seen: an unmap in that window passes, and the worker can fault on its label later.
- The stop and fence reports (`report_job`, `print_waits`, `agc_submit.c` near 2584-2592) read
  every recorded label, past and GPU-side ones too; one the title legitimately unmapped can fault
  inside the report. **Closed 2026-12-09:** the reports (print_waits, print_copies, report_job, the
  queues' HELD line) read through `ariel_mem_peek` (`system/libs/mem_peek.h`: pread on
  /proc/self/mem; an address in no mapping answers EIO, printed "not readable: EIO, no mapping or the
  mapping could not be read", instead of a fault; a label in an amdgpu BO mapping reads through TTM's access hook). process_vm_readv, tried
  first, cannot read BO mappings (VM_IO | VM_PFNMAP; review of the 2026-12-09 commit). The worker's own reads stay
  direct (B1 stops their unmap). `test_agc_submit` "peek" checks with control m17; board
  `test_direct` (GTT and VRAM BO mappings, process_vm_readv as the control).
- C1: a buffer handed over by another thread during the registration itself is not seen
  (submission does not take the memory lock). A display buffer left in GTT is not moved later.

### To decide

1. Paths 1 and 2: A1 (recommended), A2 or A3.
2. B1 (recommended) or B2.
3. Path 3: C1 (recommended), C2 or C3.
