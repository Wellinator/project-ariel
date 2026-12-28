# A stop with GPU work pending, then a frozen board (title F, runs 12, 14, 15, 16)

**Board run 2026-12-08 (run seventeenth, commit of the same day): fix A held.** Title F stopped at the
same trap as runs 15 and 16 (a library stop on a title thread, the held compute buffer and the
graphics buffer mid-exchange); the log reads `[settle] GPU queues settled in 7.4 ms: 2 buffer(s)
finished, 0 left`. The kernel log, streamed live (`dmesg -w`) from before the run to 648 s after
the stop, has no ring timeout, no reset, no fault (only a stack-depth line); runs 15 and 16 froze
within about 5 min. One run: H1 (the trigger) confirmed, H2 (the mechanism) not tested directly.

**Fix B, built (2026-12-08, title F track), after title D's run tess3.** The case
(`private/games/<title D id>-logs/launcher-20261208-tess3.log` 21564-21604): graphics #23557 hung on
the GPU between two of its own releases (a real GPU hang, not a hold of Ariel's); the graphics
worker stopped after 2 s ("the GPU did not reach a cut"), the settle ran its 3 s bound ("0
buffer(s) finished, 6 left ...; 8 on this thread's own graphics queue, not carried out, its last
submission not waited for"), the process exited with #23557 on the ring, and the board froze (no
kernel log captured): fix A cannot drain a job that can never finish, and the exit left it to a
ring reset after the VM was gone (H2). Now, when a stop's or an exit's settle ends with a submitted
job still unsignaled, on any queue and the stopping worker's own included,
`settle_kernel` (`system/libs/agc_submit.c`, called by `ariel_agc_submit_settle_stop` and by
`ariel_agc_submit_settle`: every stop, the fault handler, the title's exits, the import trap and the
run's end) keeps the process, and so its render-node file, VM, contexts and memory, until the
kernel has timed the job out and reset its queue (the screen2 shape, the reset with the VM alive),
then exits. **The kernel's timeout**: 10000 ms for gfx and compute when `amdgpu.lockup_timeout` is
not given (`amdgpu_device.c:4370-4371`; `amdgpu_drv.c:356-371`); the image's command line is
`CONFIG_CMDLINE` alone (`os/kernel/arielos.fragment:57`, no `lockup_timeout`; the kernel boots as
`EFI/BOOT/BOOTX64.EFI`, no boot loader adds arguments). The timer is re-armed each time a job
reaches the hardware (`scheduler/sched_main.c:403-409`, `:501-507`), and at most 2 jobs per ring are
there (`amdgpu_sched_hw_submission`, `amdgpu_drv.c:178`; `amdgpu_ring.c:238`), so with the hung job
at a ring's head the reset comes at most 10 s after the wait starts (a job ahead of it still running
then delays it: its end restarts the timer). **The bound**: 10 s + 2 s margin from the start of the
wait (the queue reset's KIQ ring tests are each bounded by `adev->usec_timeout`, `amdgpu.h:970`, =
`AMDGPU_MAX_USEC_TIMEOUT` 100 ms, `amdgpu.h:283`; the timer's jiffy and the TDR worker's
scheduling), **re-armed once** when a fence ends with an error while another stays open: every
title compute queue is a context on compute ring 0, and after the first reset the other contexts'
jobs are re-emitted and the timer restarts (`amdgpu_ring.c:820-835`), so a second hung job there is
timed out about 10 s later; then the exit regardless. After a fence that ended with an error, 100
ms more, so the exit's teardown does not run into the reset's own end (the ring test, the re-emit,
the scheduler restarted, all after the guilty fence signals). **The wait**: first the workers are
told to hand nothing more to the kernel (no job, no write-back: the set is closed and no title job
re-arms a timer; every caller exits next), and a submission already in the kernel's hands is waited
for, so its fence is known (review of 2026-12-08: without it, a submission returning after the
list was made was never waited for). The fences are each queue's last submission (not the ones its
worker saw signaled, not the stopping worker's own when its own wait already answered), a GL2
write-back outstanding on a queue's own context (amendment 3) or on the system's VM (amendment 4);
one look first, not blocking: when all have signaled nothing is written and the exit is at once
(normally no look at all: the workers saw their fences). Else each open fence is looked at every 1
ms (DRM_AMDGPU_WAIT_CS, which answers a signaled fence's error, `amdgpu_cs.c:1553-1554`: -62 ETIME
the guilty job, -125 ECANCELED its context's later ones, `amdgpu_fence.c:805-807`; -61 ENODATA after
a soft recovery, `amdgpu_ring.c:456-475`, which gfx_v10_0.c does not define for these rings; a
failed ring reset marks the job -ETIME and runs a full GPU recovery, `amdgpu_job.c:150-170`, whose
fences may signal before it has finished: the 100 ms covers that only in part). One more
`[settle]` line: the time, whether the bound was re-armed and the 100 ms taken, each fence waited
for and how it ended (or "still unsignaled at the bound"). **Worst case**: the stop's 3 s settle +
24 s (one re-arm) + 0.1 s = 27.1 s from the stop; with one hung job 15.1 s (tess3's shape would end
about 5 s earlier: its job had been on the ring 2 s before the stop and 3 s more in the settle).
**The wait's own cost**: holding every later part back can itself turn a job into a timeout (a job
of the title that waits on the GPU for a part held back, a W-A split's next part or another
queue's work); that can only happen when something was already open at the settle's end. **The
fault handler** waits the same way: the wait is atomic loads, `clock_gettime`, `nanosleep` and the
fence ioctl (libdrm's query takes no lock; the queue's context is already up), no lock taken; a
second fault on the same thread inside it ends the process at once, as before fix B. Host tests
(`test_agc_submit` 519, `stop_kernel_tests`): tess3's shape, a graphics job that never signals until
the fake kernel's timeout 300 ms after the stop: the exit comes after it and its 100 ms (100.2 ms)
and the line names `-62 ETIME`; a fence that never signals ends the wait at the bound (400 ms
there), the exit regardless; a compute submission still in the kernel's hands when the settle ends
is waited for, then its fence; the run's end / import trap settle (`ariel_agc_submit_settle`) waits
the same way for a compute fence; two hung jobs, the compute one timed out 300 ms after the
graphics one, with a 400 ms bound: both answered because the bound is re-armed; a refused
submission leaves nothing in flight (its worker clears the mark before its stop; without that the
run's end settle waited 500 ms instead of 100, checked once by hand); a stop with nothing on a ring
writes no such line. Controls, in `check-agc-submit`: `test_agc_submit_m13` (`AGC_STOP_MUTATION` 5)
exits without the wait (6 "stop settle: kernel" checks fail; `m9`, no settle at all, fails them
too: 12); `_m14` (6) does not wait for a submission in flight (the race case fails); `_m15` (7)
enters the wait with nothing open (the fast-path check fails); `_m16` (8) never re-arms the bound
(the two-job case fails). Not covered: a third hung job on
one ring, a ring whose second slot was free and took another process's job after the wait began
(its timer re-armed once, the reset may come after the bound: then the exit is as before fix B), a
full GPU recovery slower than the margin (not seen: run 14 and screen2 both "reset succeeded"), the
launcher's close (SIGTERM, then SIGKILL 2 s later, `shell/launcher/launcher.c`) and other exits
Ariel cannot catch (fix D). Not run
on the board yet: the decisive run is tess3's stop with the kernel log streamed (section 5): a
`ring gfx_0.0.0 timeout` **with** a "Process ..." line before the exit, no CPG faults, no freeze.

**Fix A, built (2026-12-08, title F track).** Every stop and exit now settles
the queues before `_exit`: `ariel_stop` (after its reports and the gates), the fault handler (both
its exits, the missing data import included) and the title's own exits (`_exit`, `exit`, `_Exit`,
the exit handler, `scePthreadExit` on the main thread, `LoadExec("exit")`) call
`ariel_stop_settle()` (`system/loader/trap.c`), which calls `ariel_agc_submit_settle_stop(3 s)`
(`system/libs/agc_submit.c`): the process marked ending first (every buffer's gates open before its
submission, no hold for the display: no buffer carried out during the settle stops at a gate only
its worker opens, the 2026-11-09 shape; the gates opened once more at the end), the queues closed,
the workers left running, so a held buffer still gets its write-backs and is handed over; at most
3 s (the import trap's and the run's end bound; 3 s after `job_stop`'s 2 s stays under the
kernel's 10 s gfx timeout). A submission worker that stops (found by its thread id: the loader
holds no TLS of its own) does not carry out the rest of its own queue (counted apart) and, once the
other queues are empty, waits for its own last submission's fence for the rest of the bound; a job
that can never finish (a wrong wait, run 12's and screen2's 2 s stop) still stays on the ring: fix
B. The queues' lock only by trylock, so a fault on a thread holding it ends at the bound instead of
deadlocking. Since 2026-12-27 the settle ends before its 3 s when no GPU work left can release the
held buffers (`settle_held`: every job's fence seen signaled, only buffers held on the CPU left, three
more write-backs done; a `[settle] held buffer(s)` line names them). A CPU thread of the title could
still write such a label within the 3 s: its buffer is then dropped, not carried out, with nothing of
it on a ring.
The title's other threads keep running during the settle (at most 3 s): a second stop
may interleave its report, and the first end record is the one kept. One `[settle]` line per stop:
buffers finished, left, on the caller's own queue and its last fence, the time. Host tests:
`test_agc_submit` (run 15's shape on a title-thread stop and on a graphics-worker stop, a buffer at
a rendering wait during the settle; controls `test_agc_submit_m9` no settle, `_m10` waiting for the
worker's own queue, `_m11` not waiting for its last fence, `_m12` not marking the process ending),
`test_trap` case 10, and the title exits in `test_tz`, `test_stdio`, `test_threads`,
`test_system_service` (`ariel_run.c`'s exit handler is not tested on the host). Not covered: a job
genuinely hung on the GPU (fix B) and exits Ariel cannot catch (SIGKILL; fix D). The analysis below
is unchanged.

Status: investigation, 2026-12-08, read-only (no board run, nothing changed). Sources: the logs
in `private/games/<title F id>-logs/` (ends only), Ariel's `system/`, and the image's own kernel
tree, Linux 6.18.62 with the image's three patches, read in the `ariel-os-build` volume
(`/build/arielos/build/linux-6.18.62`, its `.config`). Kernel paths below are relative to that
tree; line numbers are that tree's.

## 1. What the logs show

**The stop leaves a cross-queue ping-pong half done** (runs 14, 15, 16 alike; 12 the same shape
before amendments 3 / 4). Run 15 at its stop (`run-20261208-fifteenth.log` 6128-6185):

| Graphics #1361, on the GPU | Compute queue 0x20 #1205, HELD on the CPU |
|---|---|
| writes 0x63 to `..8ba0` at dword 438, to `..8b00` at 549, to `..8b80` at 937 | opening wait (carried on the CPU, W-A) on `..8ba0` == 0x63, reads 0x1 |
| waits on the GPU at dword 661 for `..8b00` == 0xf111ed (reads 0x1) | writes 0xf111ed to `..8b00` (dword 197), `..8ba0` (213), `..8b80` (513) |
| waits at 726 on `..8ba0`, at 947 on `..8b80`, both for 0xf111ed | waits at 175 / 223 on `..8b00` / `..8b80` for 0x63 (left on the GPU) |

#1361 had not reached dword 438 yet (its RELEASE_MEM at dword 400 still 0). With the worker
alive the pair would resolve: #1361 writes 0x63, a write-back makes it visible, the worker hands
#1205 over, #1205 writes 0xf111ed, #1361 goes on. After the exit nobody hands #1205 over, so
**#1361 can never pass dword 661**: it is not a slow job, it is a guaranteed hang on the ring.
Run 14 (#890 / #878, labels `0x2032452780/820/800`, lines 5483-5536), run 16 (#1270 / #1085)
and run 12 (#186 / #1, lines 2376-2429) show the same pairing.

**What the kernel did afterwards** (only run 14 has it). `run-20261208-screen3.dmesg` holds, after
`===== FOLLOW =====`, a kernel log that kept streaming through run 14 (run 14's own buffers carry
monotonic stamps t=29743..29757, the same clock as the kernel's):

- 29757: last buffer done in run 14; the stop follows. 29761.04: `ariel_launcher (627)` exits.
- 29768.23: `ring gfx_0.0.0 timeout, signaled seq=1778537, emitted seq=1778539`, **no
  "Process ..." line**, `Starting gfx_0.0.0 ring reset`, `Ring gfx_0.0.0 reset succeeded`,
  `device wedged, but recovered through reset`.
- 29768.2326 onwards (0.3 ms later): exactly **10** `[gfxhub] page fault (src_id:0 ring:40
  vmid:1 pasid:2)`, client CPG, `GCVM_L2_PROTECTION_FAULT_STATUS:0x00140C51` (PERMISSION_FAULTS
  0x5, RW 0x1: writes), pages `0x10d080000`..`0x10d087000`, then `0x10d0a0000`, `0x10d0a1000`.
- Then nothing more in the stream.

Two facts in that block matter. The missing "Process" line means the TDR found no VM for the
job's pasid (`amdgpu_job.c:126-129` prints it from `amdgpu_vm_get_task_info_pasid`;
`amdgpu_vm_fini` erases the pasid, `amdgpu_vm.c:2781-2784`): **the title's VM was already torn
down when the ring was reset.** And 10 is the burst of `printk_ratelimit()` (`gmc_v10_0.c:158`;
5 s / 10, `include/linux/ratelimit_types.h:9-10`): more faults may have come and been dropped;
a continuing storm would have printed "callbacks suppressed" 5 s later, and the stream shows
nothing, so either the faults stopped or the board (or the stream) died within about 5 s.

**The control in the same boot**: run screen2 (`run-20261208-screen2.dmesg`, FOLLOW part,
23566.89) is the same stop shape (graphics #37 vs held 0x20 #23, `screen2.launcher.log`
5071-5075) and the same TDR and ring reset, but **with** `Process ariel-run pid 984 thread
Renderer::Delay`: the VM still existed at the reset. No fault followed, and the board ran 1.7 h
more (screen3, run 14). One sample, but it separates "a ring reset" from "a ring reset after the
VM is gone".

Runs 15 and 16: the `dmesg` diff was taken right at the exit (`ariel-run ... used greatest stack
depth` at 8207.99 and 149.27, printed by `do_exit`); the TDR comes 10 s later and was not
captured. Run 16's exit came about 1 s after its last finished buffer (t=148.19 -> 149.27), so the
exit was not held anywhere waiting for the GPU.

## 2. Ariel's stop path (system/)

- **`ariel_stop()` does not drain** (`loader/trap.c:402-416`): report the queues and pending
  buffers, `trap_end`, `ariel_agc_submit_open_gates()` (opens Ariel's own rendering-wait gates
  only, `libs/agc_submit.c:1575`), `_exit()`. Every stop of runs 12-16 is this path
  ("[trap] Ariel stops the run": a no-source stop in a library, or `job_stop`'s 2 s stop,
  `agc_submit.c:1606`, 2140). `on_fault` likewise (`trap.c:357-376`).
- **The missing-import trap does drain** (`trap_handler`, `trap.c:331-354`):
  `ariel_agc_submit_settle(3 s)` closes the queues (`g_closing`) and waits while the workers
  keep running (`agc_submit.c:3028-3055`), so a hold still gets its write-backs and is handed
  over. `summary_exit` (`loader/ariel_run.c:443-455`) does the same for `--run-for` and the PS
  button. This is the 2026-11-09 fix (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "A process
  that exits with the CP at a gate").
- `_exit` kills the queue workers with the process; the held buffer is never submitted. No
  explicit teardown runs: no `amdgpu_cs_ctx_free`, no BO frees, no `vm2_drop` (that one runs
  only when `vm2_make` fails, `agc_submit_gpu.c:804-823`, 891-893). Everything is the kernel's
  file release. The amendment-4 write-back VM is a second render-node file (fd 12 in run 14,
  line 1947); in runs 14-16 its last write-backs were all seen signaled at the stop ("none
  outstanding" in 15 / 16; in 14 one fence outstanding for 0.1 ms).
- The title's GPU memory: direct memory at `0x20xx_xxxx_xx` (the `[memory]` lines); Ariel's
  system IBs and labels at `0xffff800000000000`; graphics is one amdgpu context
  (`agc_submit_gpu.c:364-366`, the SDK device's `d->ctx`), each compute queue one context of its
  own on compute ring 0 (`:655`). The faulting pages `0x10d08xxxx` appear in no `[memory]` line
  of run 14; who owns them is not known (section 5).

## 3. The kernel's path when such a process exits (6.18.62)

1. `filp_close` -> `amdgpu_flush` (`amdgpu_drv.c:3059-3069`): `amdgpu_ctx_mgr_entity_flush` with
   `MAX_WAIT_SCHED_ENTITY_Q_EMPTY` = 1 s (`include/drm/gpu_scheduler.h:33`). For an exiting task
   `drm_sched_entity_flush` waits only until the entity's software queue is empty
   (`scheduler/sched_entity.c:297-302`); a job already on the ring does not count. Entity kill
   only on SIGKILL (`:309-312`). `amdgpu_vm_wait_idle` flushes only the VM's page-table update
   entities (`amdgpu_vm.c:2455-2462`). **Nothing in close waits for the running job.**
2. `drm_file_free`: `drm_fb_release`, `drm_syncobj_release`, then **`drm_gem_release` before
   `postclose`** (`drm_file.c:253-267`). Each handle -> `amdgpu_gem_object_close`
   (`amdgpu_gem.c:302-357`) -> `amdgpu_vm_bo_del` + `amdgpu_vm_clear_freed` (`:343`).
3. `amdgpu_vm_clear_freed` with the image's patch 0003 and `amdgpu.vm_unmap_explicit_sync=1`
   (on the image's command line, `os/kernel/arielos.fragment:57`, confirmed in every 2026-12-08
   boot log): `AMDGPU_SYNC_EXPLICIT` instead of `EQ_OWNER` (`amdgpu_vm.c:1567-1577`). **The PTEs
   of every BO are cleared at once, while #1361 still runs in that VM**, and for a graphics VM
   no TLB flush comes with the clear (the patch's own text, `amdgpu_vm.c:1085`, `:2603`,
   `:2742` as it cites). Upstream (`EQ_OWNER`) would make this clear wait for the job.
4. `amdgpu_driver_postclose_kms` (`amdgpu_kms.c:1487-1542`): `amdgpu_ctx_mgr_fini` then
   `amdgpu_vm_fini` (`:1524-1525`). Entity fini kills only queued jobs (`sched_entity.c:329-346`,
   `:232-262`). `amdgpu_vm_fini` erases the pasid (`amdgpu_vm.c:2781-2784`) and unrefs the page
   tables (`:2803`). The memory itself waits: the CS added the job's fence to every locked object,
   the root PD included (`amdgpu_cs.c:940`, `:1356-1371`), and TTM's delayed delete waits for
   all fences (`ttm/ttm_bo.c:234-246`). The PASID is freed after the PD's fences
   (`amdgpu_kms.c:1528`).
5. 10 s after the job became the ring's head (`amdgpu_device.c:4370`, no `lockup_timeout` on the
   command line): `amdgpu_job_timedout` (`amdgpu_job.c:88-181`). gfx_v10_0.c defines no
   `soft_recovery`, so `amdgpu_ring_soft_recovery` returns false (`amdgpu_ring.c:465`). Per-queue
   reset is enabled on gfx10 (`gfx_v10_0.c:4955-4963`): `gfx_v10_0_reset_kgq`
   (`gfx_v10_0.c:9518-9583`: `CP_VMID_RESET` for the job's vmid through the KIQ, the queue
   re-initialised and re-mapped). `amdgpu_ring_reset_helper_end` (`amdgpu_ring.c:813-837`)
   force-completes the guilty fence (-ETIME) and marks the same context's later fences
   -ECANCELED (`amdgpu_fence.c:779-815`), then re-emits only other contexts' commands
   (`amdgpu_fence.c:836-871`). Only then do the job's fences signal, so the page tables and the
   title's BOs are freed after the reset.
6. If the per-queue reset failed: `amdgpu_device_should_recover_gpu` returns true before its
   CYAN_SKILLFISH "disabled" case is reached, because RAS poison mode is not supported
   (`amdgpu_device.c:5762-5764` vs `:5785`; `amdgpu_ras.c:4247-4255`), so a full recovery
   would run; `nv_asic_reset_method` gives MODE1 for MP1 11.0.8 when BACO is not reported
   (`nv.c:442-474`), and `cyan_skillfish_ppt.c` has no `mode1_reset`, so it would be the PSP
   path (`amdgpu_device.c` ~5817-5822). Not seen on this board; run 14 and screen2 both report
   "reset succeeded".

Image facts that shape the capture: PREEMPT_RT kernel; `CONFIG_SOFTLOCKUP_DETECTOR`,
`HARDLOCKUP_DETECTOR`, `DETECT_HUNG_TASK`, `PSTORE` all unset (a hard hang prints nothing and
leaves nothing); `CONFIG_PANIC_TIMEOUT=0`; `CONFIG_NETCONSOLE=y` built in but
`NETCONSOLE_DYNAMIC` unset (configurable only by the boot parameter); `CMDLINE_BOOL=y`, no
`CMDLINE_OVERRIDE` (boot-loader arguments are added to the built-in line); `MAGIC_SYSRQ=y`;
`/bin/dmesg` is util-linux's (82 KB, not busybox), so `dmesg -w` exists; `SECURITY_DMESG_RESTRICT`
unset (the image user reads the log, as runs 12-16 did). `CONFIG_AMD_IOMMU=y`, but the boot logs
have no `AMD-Vi` line, only the generic "Default domain type: Translated": whether the GPU's DMA
is behind an IOMMU on this board is not established. The TCO watchdog is armed by PID 1 and fed
every 20 s from its loop (`os/init/init.c:8-9`, `:224-260`; timeout the driver's default).

## 4. Hypotheses, ranked

**H1 (trigger, near certain): the stop exits with a graphics job that can never finish.**
For: section 1's pairing in all four runs; `ariel_stop` neither drains nor submits the held
buffer; run 14's TDR exactly 10 s after the stop. Against: none for 14; for 15 / 16 the TDR is
inferred, not seen. Decisive and cheap: the streamed kernel log of the next such stop
(section 5) shows `ring gfx_0.0.0 timeout` about 10 s after the exit with no "Process" line.

**H2 (best candidate for the freeze): the ring reset happens after the VM was torn down, and the
GPU still touches that VM.** Patch 0003 lets the exit clear every PTE without waiting for the
job (step 3); the TDR then resets a queue whose VM no longer exists (no pasid), the reset signals
the fences, and TTM frees the page tables and the title's memory (steps 4-5) while vmid 1's
hardware context still names the old page directory until the next job grabs vmid 1. Observed:
10 CPG writes faulting in vmid 1 within 0.3 ms of "reset succeeded", then silence. A GPU write
that goes through a stale TLB entry or a freed page table does not fault and lands in memory the
kernel has reused; with no IOMMU line in the log, nothing would stop it. That fits a silent,
delayed freeze that takes the network with it. For: run 14 vs screen2 (same stop, same reset;
VM alive -> survived, VM gone -> faults + freeze); freezes began after patch 0003 (2026-12-01)
while the 2026-11-09 exits with a hung ring survived (but that was most likely Bazzite's kernel,
ArielOS boots the board only since 2026-11-25, and before amendments 3 / 4).
Against / unknown: which job wrote `0x10d08xxxx` after the reset
(the guilty one is not re-emitted; the second outstanding fence, 1778539, is either the same
context, -ECANCELED and not re-emitted, or another context's job, e.g. the launcher restarted by
`hot --restore`); whether the stale writes really reach freed RAM is inferred, not observed.
Decisive: (a) the same stop with the job drained before the exit (fix A below): no TDR, no
faults, no freeze; (b) separately, the same stop on a boot with `vm_unmap_explicit_sync=0`: TDR
and reset expected, **no CPG faults and no freeze** if H2 holds. (b) needs another command line
(a boot-loader argument or an image), so (a) is cheaper and is also the fix.

**H3 (less likely): the per-queue reset itself leaves the GPU or the SoC unstable on gfx1013,
whatever the VM state.** For: the only freezes with a captured log all follow a reset. Against:
screen2 reset and survived 1.7 h; BOARD-FACTS records ring resets that recovered (2026-11-05,
2026-11-08, 2026-11-09). Decisive: H2's test (b): a reset with no faults that still freezes the
board points here.

**H4 (weak): the leftover same-context fence (1778539 vs 1778537) never signals and blocks the
restarted launcher.** `amdgpu_fence_driver_guilty_force_completion` writes only the guilty
fence's sequence (`amdgpu_fence.c:813`); a later fence of the same context stays unsignaled until
a newer job's fence passes it, else a second TDR 10 s later. Against: that would print a second
timeout (none in run 14), and a hung GPU queue alone does not stop ping. Decisive: the streamed
log shows a second `ring gfx_0.0.0 timeout` and the launcher's frames stop, with ping still up.

**H5 (open, cheap to rule out): the machine is not hard-hung, only the network is.** The watchdog
is fed by PID 1 (userspace). Decisive and free: after the next freeze, does the board come back by
itself within about a minute (the TCO firing, a hard hang), and what does the next boot's
`watchdog ok ... bootstatus` line say (`os/init/init.c:260`)? A board that stays dark with the
watchdog not firing means the kernel still schedules PID 1: then look at the NIC, not the CPU.

## 5. Evidence that survives a freeze (next run of this stop)

All without sudo unless said; one command per window, the board's address only from `.env`.

1. **Stream the kernel log to the PC before the run and keep it until the board is gone**:
   in its own window, `ssh <board> 'exec dmesg -w --time-format=raw'` (util-linux; or
   `exec cat /dev/kmsg`), redirected to `private/games/<title F id>-logs/run-<date>-<n>.kmsg`.
   It loses the last lines still in TCP buffers when the kernel dies, nothing earlier.
2. **A heartbeat in a second window**: `ssh <board> 'while :; do cat /proc/uptime; sleep 1; done'`
   to a `.hb` file: the last line dates the death against the TDR in the stream.
3. **Name what was on the ring** (optional; the stream alone decides H1 and most of H2): the run
   log already has the `[pending]` lines; if the author runs it with sudo, `cat
   /sys/kernel/debug/dri/0/amdgpu_fence_info` and `.../amdgpu_ring_gfx_0.0.0` within the 10 s
   between the exit and the TDR (debugfs is root-only on the image).
4. **Do not restore at once**: wait about 20 s after the exit (past the TDR) before
   `ariel hot --restore`, so the stream shows the reset and its faults before a new launcher
   submits anything (separates H2 from H4).
5. **Record whether the board comes back by itself** and the next boot's watchdog line (H5).
6. **Netconsole (needs an image or boot argument, the main track's)**: the kernel has
   `CONFIG_NETCONSOLE=y` built in; `netconsole=@/eth0,6666@<pc-ip>/<pc-mac>` on the command
   line sends every kernel line by UDP straight from the driver, oops and panic included, with no
   ssh in the way; the PC listens with any UDP receiver. With the soft/hard lockup detectors and
   `DETECT_HUNG_TASK` built in (plus `softlockup_panic` / `hung_task_panic` off), a wedged CPU
   would at least print a backtrace there. pstore is not built (no `ramoops`, no `efi_pstore`);
   kdump is configured (`KEXEC`, `CRASH_DUMP`) but needs `crashkernel=` and a capture kernel:
   heavier than netconsole. The command line also has `console=ttyS0,115200`; whether the board
   exposes a serial header was never surveyed.

## 6. Fixes in Ariel (options; nothing proposed for approval here)

What a console does at a process's end (the system takes the process's queues away before its
memory) is not documented in any source read for this note; the options are judged on this
board's kernel only.

- **A. Drain in every stop, as `trap_handler` already does.** In `ariel_stop` (and the fault
  handler), before `_exit`: close the queues and `ariel_agc_submit_settle(bound)`; the workers
  keep releasing holds with write-backs, so the ping-pong of section 1 completes and nothing is
  left on a ring. For: one existing function, the same path that fixed 2026-11-09; covers runs
  14-16. Against: `ariel_stop` may run on a worker itself (`job_stop`, e.g. run 12, screen2),
  where it cannot wait for its own queue; a title thread stopped while holding a lock a worker
  needs makes the settle time out (bounded, so only the old behaviour). Does not help when the
  GPU work is genuinely hung (a wrong wait, run 12's and screen2's 2 s stop).
- **B. Then wait for the GPU, with the VM still alive, longer than the kernel's timeout.** After
  A, if a submission is still unsignaled (any thread can wait on its fence, e.g.
  `amdgpu_cs_query_fence_status` with a timeout), keep the process (and so its file and VM) alive
  until it signals or until a bound past the 10 s TDR, then exit. The kernel then resets the
  queue while the VM exists, which is the screen2 case that survived. For: covers the truly hung
  job and the worker-thread stop; no kernel change. Against: such a stop costs up to ~11 s more,
  and leans on one observed survival of a reset with the VM alive. **Built 2026-12-08** (the top
  of this note; title D's tess3 is its case): bound 12 s, re-armed once after a reset (chained
  hangs on one ring), worst case 27.1 s from the stop. **On the board** (title D, 2026-12-09):
  tess5 (the board froze) and tess6 (it did not). In both, the exit waited for the kernel's
  timeout and the gfx ring reset ran with the VM alive (`[settle]` "timed out by the kernel (-62
  ETIME)", the reset 100 ms before the exit). tess6: the gfx and the comp ring resets both
  succeeded, 0 page faults, no full GPU reset, the board stayed up, the title exit 0 at 309 s
  (`run-20261209-tess6.log`, `.dmesg-live`). tess5: CPG page faults on vmid 1 in 10 pages at
  0x10c690000 started 15 µs after the reset, while the process and its VM were still alive. So
  that freeze is not this note's exit path (H2). The address is in none of the title's mappings
  (likely an Ariel-owned BO, unnamed until title D's `[gpu-alloc]` log). The next job then timed
  out again, the ring reset failed, and the full GPU reset never came back from PSP resume. A
  full GPU reset is fatal on this board: that is fix D's (the kernel's) concern.
- **C. Do not leave a held buffer behind: hand it over, or open its waits.** Submitting the held
  #1205 as it is moves the wait to the GPU (the old pre-W-A behaviour, which amendment 2 replaced
  for a reason); writing the labels the GPU waits on from the CPU forges the title's own
  synchronisation, and Ariel keeps only 16 of a buffer's waits (`AGC_MAX_WAITS`,
  `agc_private.h:319`; #1361 had 38). Not recommended beyond what A already achieves.
- **D. Backstop in the kernel patch (the os / main track's, a proposal of its own):** scope
  `vm_unmap_explicit_sync` to the explicit unmap paths Ariel needs (the VA ioctl and the CS), and
  keep upstream's `EQ_OWNER` in `amdgpu_gem_object_close` (or for a task with `PF_EXITING`), so an
  exit's PTE clear waits for the VM's last job again. This covers exits Ariel cannot catch
  (SIGKILL from the bench or the launcher's Home close, a crash in Ariel itself). Against: a
  kernel change, its own review and board proof; the user-space fixes stay needed so that no stop
  waits 10 s for a TDR.
- **Order of release: nothing to change in user space.** The kernel already ends contexts before
  the VM (`amdgpu_kms.c:1524-1525`) and closing a context does not stop a job on the ring;
  freeing contexts or BOs explicitly before `_exit` would only move the same PTE clears earlier.

Recommended order of work: A first (cheapest, covers the observed case), then B for the stops A
cannot drain, with the section 5 stream on the first run of each; D proposed to the main track
as the backstop.

## 7. Not checked / open

- Which job wrote `0x10d080000..0x10d0a1fff` in vmid 1 after the reset, and what Ariel or the
  title had mapped there (no `[memory]` line names it; Ariel's own heaps from libdrm's general VA
  range were not mapped out). A run log line with Ariel's own GPU ranges would answer it.
- The exact meaning of the PERMISSION_FAULTS bits on gfx10 (no source read here decodes them).
- Whether the board has an IOMMU in front of the GPU (no `AMD-Vi` line; `ls /sys/class/iommu`
  on the board would tell).
- Whether the earlier ariel-run exit at uptime 4122 in run 15's boot left work on a ring.
- Why screen2's TDR still found the VM (the title still running its stop report, its exit held,
  or its file released late): the launcher log has no kernel-clock stamp to place the end; one
  sample only.
