# Course review of 2026-11-12: the code audits C1 to C3 (the table and the first three, done)

[Back to the index](../REVIEW-2026-11-12.md). The findings (R1..R8) are in [findings](findings.md); the other audits in [audits-c4-c6](audits-c4-c6.md).

## Code audits still to do (one per session, narrow scope)

| # | Scope | What to look for |
|---|---|---|
| C1 | `system/libs/videoout.c` + `sdk/src/display.c` (the hotplug worker) | Lost wake-ups between the flip worker and the title; "away" while a rendering wait is pending; "back" racing a pending flip; R7 |
| C2 | `system/libs/agc_submit.c`, `agc_submit_gpu.c` | The 2 s stops naming every case; ioctl errors ignored; the 1B context's GDS / BO list; a compute buffer waiting on a graphics label |
| C3 | `system/loader/*.c`, `kernel_direct.c`, `kernel_memory.c` | Tables read from title threads without a lock; `MemAvailable` bounding; 16 KiB vs 4 KiB page assumptions; the one-TLS-block check against FFmpeg's TLS |
| C4 | `pthread_*.c`, `kernel_sync.c`, `kernel_signal.c`, `kernel_exception.c`, `trap.c` | Linux errno leaking into `0x80020000 \| errno`; the fault handler's stack and the title's own handlers; a crashing title thread reported by name |
| C5 | `system/libs/*.c`, the service libraries first | Functions answering success while dropping the behaviour and not recorded in `docs/PS5-ALIGNMENT.md` or the library's spec (the rule of 2026-11-10); specs that rest on rank 6 without saying so |
| C6 | `sdk/src/*.c` | Values with no source citation; type-3 header counts and register bases; the `.asb` loader's bounds before the CRC |

### C1, done 2026-11-13 (session 81)

Read: the flip worker, `screen_watch` / `screen_back` / `display_flip`, the unregister path
(`videoout.c`); the flip, dispatch and uevent calls (`sdk/src/display.c`); the rendering wait
(`agc_submit.c`, which polls `ariel_videoout_buffer_busy()` every 100 us, 2 s stop).

- **Lost wake-ups between the worker and the title: none found.** The worker waits on its
  condition under `g_lock` and the submission signals under it; the title's side is the flip
  event (equeue) and the rendering wait, a poll.
- **Fixed: a lost uevent.** `ariel_display_hotplug_read()` ended its read at `ENOBUFS` (the
  netlink socket overran, uevents dropped) and answered 0, so a disconnect in the dropped ones
  was seen only by the 1 s bound. It now answers 1 (the caller reads the connector) and drains
  on (`man 7 netlink`). Not testable offline (no uevents in the container).
- **Fixed: a stale event after a forced back.** Back after 10 s with the old commit's event not
  come, `g_ds.queued` is cleared; the event, if the blocking modeset let it come, was taken by
  the next page flip's dispatch as that flip's completion (counted shown while pending, its
  buffer released to the title still on its way to the screen). The worker now drains the
  events right after the forced modeset, with nothing queued (`flip_handler` drops them). Not
  testable with the fake display (it has no stale events); the board's `run-b-away` covers the
  unforced back only.
- **Fixed: a framebuffer removed under a pending commit.** `sceVideoOutUnregisterBuffers()` while
  away removed every framebuffer of the set but the one on the CRTC, the pending commit's
  included; removing a framebuffer in a plane's state turns the plane off (linux
  `drm_framebuffer.c` `drm_framebuffer_remove()`). While away none is removed now (kept to the
  run's end, as the shown one already was). Not tested offline (the test has no DRM device).
- **Fixed: a data race on `g_away`.** The worker wrote it without `g_lock` while the run summary
  and the test read it under the lock; the writes are under the lock now.
- **Open, for the board: the modeset back's time.** It runs in the flip worker with the title's
  flips waiting; a blocking modeset longer than 2 s (the kernel waits up to 10 s for an old
  commit, `drm_atomic_helper.c` `stall_checks()`) would stop the run at the title's rendering
  wait. The back line now prints the modeset's own milliseconds; `run-b-away` reads it.
- **The EBUSY loop.** `ariel_display_flip()` retried an `EBUSY` commit up to 1000 times,
  17 ms each, before the worker's 1 s bound applied (the "seen right after a modeset" was a
  comment, never a board measurement: every flip-test summary counts 0). C6 counted the bound
  per call; the time bound **done 2026-11-13** (`sdk/PROPOSAL-display-flip-bound.md` A).
- **Away while a rendering wait is pending:** the 1 s bound plus one 100 ms dispatch slice
  (the fake display measured 1001 ms) stays below the wait's 2 s; no change.

### C2, done 2026-11-13 (session 82)

Read: the worker and its stops (`run_job`, `run_cjob`, `job_stop`), the graphics-ring fallback's
check (`hold_until_provided`, `provided`, `entity_submitted`), the queue (`enqueue`, `worker`,
`wait_queue`) in `agc_submit.c`; every ioctl, the GDS BO list and the compute contexts in
`agc_submit_gpu.c`; the loader's stops (`trap.c`). Controls: 13 new checks in
`system/test_agc_submit` (249 in all), run first against the code before the fixes, where 9 of
them failed (the four fixes below, each seen); `make -C system check` green after.

- **Fixed: a stop left the GPU at a closed gate.** A stop after the submission (a cut not
  reached, the fence, a flip refused, any `ariel_stop` from a title thread, a fault) exited with
  the buffer's later rendering-wait gates closed: the CP, once past the slow work, waited at a
  gate only the worker opens, and the kernel timed the ring out and reset it
  (`docs/BOARD-FACTS.md`, 2026-11-09). The graphics buffer on the GPU now records its serial and
  gates (lock-free), and `ariel_agc_submit_open_gates()` opens them in `job_stop`, the loader's
  `ariel_stop` and its fault handler; `open_gate` no longer takes the memory lock. Check: a lost
  mark before a gate logs `O1` before the `STOP` (before: the `STOP` alone).
- **Fixed: the fallback's "provided" rule read stale memory first.** `--compute-ring gfx`
  submitted a buffer whose wait the memory met now, even when the buffer's own write before the
  wait, or a write on the ring not yet finished, would change that memory first: on the ring
  the CP then waits for work behind it, the hold the rule exists to prevent. The order is now the
  buffer's own write, then the writes of buffers on the ring not yet finished (dropped when their
  fence is seen), then, with no buffer on the ring holding writes the walk did not keep, the
  memory. Checks: `cq gfx (e)` (own write of 0 before a wait for 1, memory 1), `(f)` (a held
  write of 0 on the ring), `(g)` (a finished write's label reset by the CPU, which the old
  record kept providing); each stops by name now, each with its control carried out. The
  records past `AGC_MAX_WRITES` case was rewritten: a held buffer with 17 writes holds a later
  wait until it finishes, one with 16 known writes elsewhere does not. The fake GPU now carries
  out the title's known writes when a run finishes (`f_do_writes`), as the board does.
  `sdk/PROPOSAL-compute-queue/amendment-1.md` part (b) records the corrected order (no API
  change).
- **Fixed: a graphics stop did not name its waits.** A graphics buffer's cut or fence timeout now
  prints its `WAIT_REG_MEM`s on memory with the value there now, as a compute buffer's did
  (64-bit waits read 64 bits).
- **Fixed: an ioctl error not named.** A submission refused with `-ECANCELED` (linux master
  `amdgpu_cs.c` `amdgpu_cs_pass1()`, its only `-ECANCELED`: the context's generation no longer
  matches the job's; `sdk/src/device.c` reads it as a context lost in an earlier GPU reset, a
  reading not checked against the generation's source) now says so; other errors keep their
  number. Every other ioctl in
  `agc_submit_gpu.c` is checked: the GDS query or allocation failing is printed and the run
  goes on without GDS (a title shader using it then stops at a cut, named); the compute
  context's creation failing stops the queue's first buffer.
- **The 2 s stops, every case named:** the preamble, decompress, mark, gate or trace IB not
  made; a wait not provided (fallback); the submission refused; a rendering wait's buffer not
  leaving the screen (gate opened first); a cut not reached; the fence not signalled or its wait
  failing; a flip refused at its point. Each names the queue, the buffer's serial, its size and
  address; the timeouts name the cut and the waits.
- **The 1B context's GDS and BO list: no change, one open point.** Every compute context
  submits with the same BO list as the graphics one, so each job's VMID gets the whole 64 KiB
  GDS window; the kernel adds no order between them through that BO (the same VM owner,
  `amdgpu_sync.c`), so a graphics and a compute job may use GDS at once. Whether a PS5 title
  expects its compute queues to share the graphics queue's GDS is not known (no source); title
  C's shaders were not checked for GDS use. Recorded for `run-c`'s first board reading.
- **A compute buffer waiting on a graphics label (1B): no change, one open point.** It polls on
  the MEC for up to 2 s, then stops by name with its waits. A stop leaves that MEC queue at its
  `WAIT_REG_MEM`: no safe value can be written for the title's label, so the kernel's compute
  timeout and reset follow, as for any hung compute job. Seen only on the board (`run-c`), with
  the author; the fallback (`--compute-ring gfx`) never submits such a wait unprovided.
- Not changed: a failed `cq_up` leaks its IB allocations (the run stops at that buffer).

### C3, done 2026-11-13 (session 83)

Read: the direct-memory tables, allocation, mapping, release, reservations, `sceKernelMunmap`,
the queries, the batch map and the POSIX names (`kernel_direct.c`); the direct size
(`kernel_memory.c`); the module table and its run-time load (`ariel_run.c`), the traps and the
fault handler (`trap.c`), the module and image loader (`module.c`, `image.c`); the readers of the
published module table (`kernel_module.c`, `kernel_unwind.c`, `pthread_thread.c`). Controls: two
new CPU tests, `system/test_kmem` (24 checks, a fake GPU: BOs are ranges of a memfd, the VM
refuses an overlapping map with `-EINVAL` as linux `amdgpu_vm.c` `amdgpu_vm_bo_map()` does) and
`system/test_trap` (11 checks), run first against the code before the fixes, where 8 and 1 of
them failed (each fix below seen); `make -C system check` green after.

- **Fixed: a direct map refused halfway left a record behind.** A map over several BO pieces
  whose later piece the host or the GPU VM refused answered `ENOMEM` but kept the earlier pieces
  mapped, as records with no serial and `direct = false`; a later `sceKernelMunmap` there then
  freed the block's BO as if it were a flexible userptr one. The pieces mapped before are now
  undone, and a refused piece inside a reservation leaves its range reserved (it was unmapped).
  Check: a 528 MiB map with its second piece refused leaves no record, no host page and no GPU
  range.
- **Fixed: a fixed direct map over memory in use destroyed the old view.** Without no-overwrite
  (0x80) the host pages were replaced, the GPU VM then refused the overlapping range, and the
  cleanup unmapped the old view's host pages too, its record kept: the title's next access there
  faulted. FreeBSD's `MAP_FIXED` replaces the range (AnyPS5 `DirectMemory.cpp:1157-1200`); not
  modelled yet, so the run now stops by name before anything changes (a trap, not an error the
  console would not give). Never seen in a title log. The flexible map's same case already
  answered `ENOMEM` without touching anything (logged); unchanged.
- **Fixed: the GPU-idle wait held the memory lock.** `sceKernelMunmap`, the batch map's unmap
  and a display buffer's move to VRAM waited up to 2 s for the title's queue under the memory
  lock, which the submission worker takes (`ariel_gpu_range`, the tessellation ring's check in
  the graphics preamble; title H sets a ring): the worker stood still for the whole wait and the
  memory then changed under the buffers still queued. The wait now comes before the lock. Check:
  a thread calling `ariel_gpu_range` during the wait finishes within 300 ms (before: only after
  the unmap).
- **Fixed: the direct size had no host bound.** It was VRAM usable + GTT usable less the
  flexible budget and the reserve; GTT pages, flexible maps and Ariel's own memory all come from
  the host's RAM, so a GTT ceiling above `MemAvailable` (a raised `ttm.pages_limit`, the plan on
  the image) would tell the title memory the host cannot back. The GTT part is now bounded by
  `MemAvailable` at start (linux `Documentation/filesystems/proc.rst`); on this board it changes
  nothing (GTT 4,811 MiB, `MemAvailable` about 6,700 MiB). Check: GTT 12 GiB with 6 GiB available
  gives 6,119 + 6,144 - 448 - 1,024 MiB (before: the full 12 GiB counted).
- **Fixed: tables read from title threads without ordering.** The module table
  (`g_ariel.mods`, read by `__tls_get_addr`, the module queries and the unwinder) and the trap
  tables (read by the trap and fault handlers) grow while title threads run, when a module loads
  at run time; their counts were plain stores. Each entry is now written first and its count
  published with a release store, read with an acquire load (`ariel_nmods()`); slots are never
  removed, so no lock is needed (the fault handler cannot take one). Not testable for a race
  offline; the review of every reader is the check.
- **Fixed: a trap bound at run time took execute from its neighbours.** A stub written after
  `trap_finalize` made its 4 KiB page read-write for the write, so another title thread calling
  a stub on that page in that moment faulted (reported as the title's fault). Every stub is now
  written at `trap_init` (its code depends on its index and the handler only); a later trap only
  fills its table entry. Check: no `mprotect` without execute on the stub region after the
  finalize (before: one), and the stubs bound before and after it each name their own import.
- **16 KiB against 4 KiB pages: no defect found.** The title-facing grain is the PS5's 16 KiB
  (allocation, maps, reservations, `munmap` rounding, `sceKernelMprotect` inside Ariel's maps);
  the host's 4 KiB is used where the host decides (module segment protections, which overlap
  inside a 16 KiB page, `module_protect`; `mprotect` outside Ariel's maps, so a thread stack's
  neighbours are not changed). Module spans are 16 KiB multiples (`SCE_ALIGN`), as
  `ariel_gpu_image` requires.
- **The one-TLS-block check against FFmpeg's TLS: no defect found.** FFmpeg is linked as shared
  libraries, whose static TLS glibc places below the executable's block (x86-64 variant II), so
  `g_title_tls` still ends at the thread pointer; the start check (`setup_tls`) refuses a run
  where it does not, and `make check` refuses a second TLS symbol in `ariel-run`. FFmpeg's own
  decoder threads run no title code: the player's file and memory callbacks are called from its
  title-kind threads (`avplayer.c`). The image's FFmpeg (6.1.5, R2) meets the same start check.
- Not changed: a run-time module load that fails after `ariel_gpu_image` leaves the image's
  pages in GTT BOs (the load answers an error; nothing of it runs).
- **On the board** (`20261113-091558-system`, `direct`, no GPU submission): `test_direct` 50
  checks, 0 bad, on the fixed `kernel_direct.c`; the start line reads `MemAvailable` 7,116 MiB,
  above GTT's 4,811, so the direct size stays 9,459 MiB. The title runs (R3 backlog) are still
  to come.

