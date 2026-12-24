# Proposal: launching a title from the launcher, handing over the display (2026-11-05)

Status: **approved 2026-11-05** ("prossiga": the recommended options 1A, 2A, 3, 4, 5, 6). It is
the third part of the MVP slice of Phase 7 (`docs/ROADMAP.md`, section 2a), after input
(`sdk/PROPOSAL-input.md`) and the launcher (`sdk/PROPOSAL-launcher.md`).

**One detail fixed in the implementation:** the lease names only the CRTC and the connector.
The launcher's file does not set `DRM_CLIENT_CAP_UNIVERSAL_PLANES`, so the kernel adds the CRTC's
primary and cursor planes to the lease itself (`drm_lease.c` `fill_object_idr()`, v7.2), and a
legacy `SetCrtc` on the lessee checks the primary plane (`drm_crtc.c` `drm_mode_setcrtc()`).

**Step 1 done 2026-11-05** (`shell/README.md`, "Launching a title"): `ARIEL_DISPLAY_FD` in
`sdk/src/device.c`, `shell/launcher/title.h`, the launch in `launcher.c` (`--auto` for the
plan); `title_test` 0 failures, its 4 controls seen. Step 2 is ready in
`tests/plans/shell-kms.tests` (`title-*`), step 3 is its `title-pad` case. One change to step 2's
control: it runs after a crash (SIGSEGV), because a title that exits normally restores the CRTC
it found (`ariel_display_close()`), which is the launcher's buffer.

**Step 2 done 2026-11-05** (`20261105-215244-phase7-kms`, 4/4, visual yes): amdgpu takes the
lessee's `SetCrtc` and flips (60.0 per second), the launcher back in 6.1 to 39.1 ms after an
exit, a crash and a stopped title ended by Home; the control seen (`docs/BOARD-FACTS/input-and-display.md`,
"Display handover by a DRM lease").

**Step 3 done 2026-11-05** (`20261105-215940-phase7-kms`, 1/1, visual yes): Cube and Triangle
from the pad, Home held. Found: a running title's next flip after the revoke fails with
`ENOENT` and `cube_kms` ends itself (exit 9) before `SIGTERM`. **Step 4 done**
(`docs/PS5-ALIGNMENT.md` rows). **The proposal is done.**

## What is needed

The launcher (`shell/ariel_launcher`) holds the DRM master and draws the menu. Cross on a
title must start it as its own process, give it the display, wait for it, and take the display
back when it exits, crashes or hangs; a long press of Home must end a title that does not end
on its own. The first titles are `tests/graphics/tri_kms` and `tests/graphics/cube_kms` (`shell/titles.conf`),
which open the primary node and do their own KMS through the SDK (`ariel_device_open(&d, NULL,
false)`, `ariel_display_open()`).

On the PS5 a title does not own the display controller. It opens a video out port
(`sceVideoOutOpen(user, bus type, index, param)`), registers its buffers
(`sceVideoOutRegisterBuffers`) and submits flips (`sceVideoOutSubmitFlip`); the system keeps
the display, puts its own UI over the title (`SystemServiceStatus.is_system_ui_overlaid`) and
keeps the PS button. Ariel's shape for the MVP: the launcher plays the system, the title gets
the display through it.

## Facts from the sources

Kernel files read at tag `v7.2` (the board runs 7.2.11-ogc, `docs/BOARD-FACTS/machine-and-clock.md`); libdrm at
`main`. All read only, in the scratchpad.

| Fact | Level, source |
|---|---|
| Opening a primary node (`/dev/dri/cardN`) when the device has no master makes that file the master (a new `drm_master`, `is_master`, `authenticated`, `was_master`); when there is a master the file only takes a reference to it | 1, `drivers/gpu/drm/drm_file.c` `drm_open_helper()` -> `drm_auth.c` `drm_master_open()`, `drm_new_set_master()`, `drm_set_master()` |
| `DRM_IOCTL_SET_MASTER` 0x1e / `DRM_IOCTL_DROP_MASTER` 0x1f (`DRM_IO`, no argument); libdrm's `drmSetMaster(fd)` / `drmDropMaster(fd)` are exactly these ioctls | 1, `include/uapi/drm/drm.h`; libdrm `xf86drm.c` |
| Permission for both: allowed without `CAP_SYS_ADMIN` when the file was master once (`was_master`) **and** the caller's thread group is the one that opened the file; otherwise `CAP_SYS_ADMIN` is required (`EACCES`). A master file's pid is never updated (`drm_file_update_pid()` returns early on `was_master`), so a file inherited by a child keeps the parent's pid | 1, `drm_auth.c` `drm_master_check_perm()` and the comment above it; `drm_file.c` `drm_file_update_pid()` |
| `SET_MASTER` returns `EBUSY` while another file is master; `DROP_MASTER` returns `EINVAL` when the caller is not the current master | 1, `drm_auth.c` `drm_setmaster_ioctl()`, `drm_dropmaster_ioctl()` |
| When a file is closed (the process exits or is killed: the same path) its framebuffers are removed, which takes them off any CRTC or plane showing them; then, if it was the current master, the master is dropped and its leases revoked | 1, `drm_file.c` `drm_file_free()` (`drm_fb_release()` before `drm_master_release()`); `drm_framebuffer.c` `drm_framebuffer_remove()`; `drm_auth.c` `drm_master_release()` |
| The in-kernel console (fbdev emulation) restores its mode only when the **last** file of the device is closed (`drm_lastclose()` -> `drm_client_dev_restore()`). The launcher keeps its file open, so the console does not take the screen between titles | 1, `drm_file.c` `drm_release()`, `drm_lastclose()` |
| Leases: `DRM_IOCTL_MODE_CREATE_LEASE` (0xC6, `struct drm_mode_create_lease`: object ids, flags `O_CLOEXEC` / `O_NONBLOCK` only) needs `DRM_MASTER`. It needs at least one CRTC and one connector, and a plane when the client has universal planes. It returns a **new file** (`file_clone_open()` of the lessor's file) that is master of only the leased objects. `REVOKE_LEASE` (0xC9) empties the lease; `LIST_LESSEES` 0xC7, `GET_LEASE` 0xC8 | 1, `drm.h`; `drm_ioctl.c` (the ioctl table); `drm_lease.c` `drm_mode_create_lease_ioctl()`, `validate_lease()`, `_drm_lease_revoke()` |
| The lessor (a master with no lessor) can still use every object, the leased ones included. A lessee sees only its leased CRTCs and connectors in `GETRESOURCES` | 1, `drm_lease.c` `_drm_lease_held_master()`; `drm_mode_config.c` `drm_mode_getresources()` (`drm_lease_held()`) |
| Revoking a lease only empties the lessee's object table: it does not change what is on screen, and it does not stop the lessee's GPU work (the amdgpu ioctls are on the file, not on the lease) | 1, `drm_lease.c` `_drm_lease_revoke()` |
| The lessee file is a full open of the device: amdgpu's open callback runs for it, so it has **its own GPU VM**, as a file opened by the title would | 1, `drm_lease.c` (`file_clone_open()` goes through the device's `open`); `amdgpu/amdgpu_kms.c` `amdgpu_driver_open_kms()` -> `amdgpu_vm_init()` |
| A title sharing the launcher's file (an inherited fd) would share its master, its VM and its framebuffers: a crash would leave its buffers alive on the launcher's file | 1, from the rows above (one `drm_file`, one `amdgpu_fpriv`) |
| amdgpu's GPU job timeout is 2000 ms for every queue by default; after it the scheduler starts a GPU recovery | 1, `amdgpu/amdgpu_drv.c`, `lockup_timeout` |
| The PS5 call names: `sceVideoOutOpen`, `RegisterBuffers`, `SubmitFlip`, `GetFlipStatus`, `AddFlipEvent`, `SetFlipRate`, `Close`; `sceSystemServiceGetStatus` with `is_system_ui_overlaid`, `is_in_background_execution` | 3, Kyty `4733b7e`, `source/emulator/src/Libs/LibVideoOut.cpp`, `Graphics/VideoOut.cpp`, `Libs/LibSystemService.cpp`. Kyty runs PS4 and PS5 titles; which titles import which call was not checked |
| The board without the graphical session: the pad node is `root:input`, the launcher and titles run as root (the runner's `kms` mode) | 1, `docs/BOARD-FACTS/input-and-display.md`, "Permissions" |

Not checked: amdgpu DC with a lessee doing a legacy `drmModeSetCrtc` and page flips (SteamVR
leases amdgpu displays this way, but that is not a source). It is the first thing step 2 tests.

## Options

### 1. How the display is handed over

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A lease.** The launcher stays master all the time. For a title it leases the CRTC, the connector and the CRTC's primary plane, and the child inherits the lessee fd. When the title exits the lessee file closes and the lease ends; on Home-long or a hang the launcher revokes the lease at once, then ends the process. The launcher then modesets its own buffer | Closest to the PS5: the system never gives the display away, the title holds a revocable slice of it (the video out port), and the system can still put its UI over it later (a KMS plane, the ROADMAP's overlay). No master race, no `CAP_SYS_ADMIN` needed by the title, its own VM | The SDK must accept a display given by the system (point 2: a small API change). amdgpu with a lessee doing KMS is not yet seen on the board |
| B | **Drop and reopen.** The launcher calls `DROP_MASTER`, starts the child, which opens `card0` and becomes master as the first opener; when the child's file closes the master is free and the launcher calls `SET_MASTER` (allowed: `was_master` and its own pid) | No SDK change: today's titles run unchanged | The title owns the whole display controller (not the PS5 model); any process that opens the node in the gap becomes master; a hung title keeps the master until it is killed, and if it cannot be killed (stuck in the kernel) the launcher cannot get the screen back |
| C | Inherit the launcher's fd | Simplest code | Refused: one file, one VM and one set of framebuffers for both (facts above) |

### 2. How the title gets the display (option 1A)

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The launcher puts the lessee fd number in `ARIEL_DISPLAY_FD` (the fd inherited without `O_CLOEXEC`). `ariel_device_open(d, NULL, false)` uses that fd when the variable is set instead of scanning `/dev/dri`; without it, it opens `card*` as today (a title run by hand). The title's code does not change | The title asks for "the display", as `sceVideoOutOpen` does, and the system decides what it is. `cube_kms` / `tri_kms` work unchanged under the launcher and alone | The fd number travels in the environment (no protocol yet) |
| B | A new call `ariel_device_open_fd(d, fd)`, the title reads the variable itself | Explicit | Every title repeats the same code; not the PS5's shape |
| C | Pass the fd through a Unix socket (`SCM_RIGHTS`) | The model of a later system service | A protocol before there is a service; better on the Phase 6 image |

### 3. The child process

- `fork()` then `execv()` of the `titles.conf` command split on spaces (no shell, the launcher
  runs as root), working directory the repository root as today, `setpgid(0, 0)` so the launcher
  can signal the whole group. The child keeps root for the MVP (the pad node is `root:input`
  without a session); dropping privileges belongs with the Phase 6 image (a known deviation).
- Before the lease the launcher waits for its pending flip (`ariel_display_acquire`) and makes no
  KMS call while the title runs; it does not submit GPU work either.
- The launcher reaps with `waitpid()` (non-blocking, polled with the pad at 120 ms as the menu
  loop) and prints the result (`exit N` or `signal N`), which the test plans read.

### 4. Ending a title: Home long and the watchdog

- The launcher keeps its pad handle and reads only `ariel_pad_system_buttons()` while the title
  runs (input 2A: the title never sees Home). **Home held 1.0 s** ends the title: revoke the
  lease (the screen is the system's at once), `SIGTERM` to the group, `SIGKILL` 2.0 s later if it
  is still alive, then `waitpid()`. A short Home press does nothing for now (it is for the
  overlay later). The 1.0 s and 2.0 s are choices, not measurements.
- No automatic hang detection in the MVP: a title that stops drawing is ended by Home long. A
  GPU hang is the kernel's (2000 ms timeout, then recovery); what a recovery does to the
  launcher's own context (it is innocent but may see `ECANCELED` / lost VRAM) is **not known
  on gfx1013** and is not tested in this proposal (point 6 of "To decide").
- After the title: the launcher drains its pad queue and ignores buttons until all are released
  (the title's presses must not move the menu), modesets its buffer, checks the scanout
  (`ariel_display_check_scanout`), and draws again.

### 5. The launcher's resources while a title runs

The launcher keeps its device, its heap and its two scanout buffers (2 x 2560 x 1080 x 4 bytes =
22.1 MB) so that the return is a single modeset. The fixed slice the title gets (the
console contract) is not enforced yet; that is the Phase 6 image's work.

## Ariel to the PS5 counterpart (level 3 names)

| Ariel | Counterpart |
|---|---|
| The launcher leases CRTC + connector + plane, revokes on Home long | The system owns video out; `sceVideoOutOpen` gives the title a port |
| `ariel_device_open` / `ariel_display_open` take the system's display (`ARIEL_DISPLAY_FD`) | `sceVideoOutOpen(user, bus type, index, param)` |
| The launcher keeps Home (`ariel_pad_system_buttons()`) | The PS button is the system's |

## Steps and checks

1. **CPU** (`ariel-dev`, `make -C shell check`): the launcher's process code
   (`shell/launcher/title.c`: spawn, reap, Home-long state machine, signal sequence) tested with
   stand-in children (`/bin/true`, `/bin/false`, a `sleep` that ignores `SIGTERM`, one that
   raises `SIGSEGV`) and a scripted Home timeline. Expected: the reported exit or signal, `SIGKILL`
   only after the 2.0 s, Home short does nothing. Controls, each seen failing: Home held 0.9 s,
   a child that ignores `SIGTERM` without the `SIGKILL` step, a missed reap. `ARIEL_DISPLAY_FD`
   in `device.c`: a test that the variable's fd is used and `/dev/dri` is not scanned (an invalid
   number must fail, not fall back).
2. **The board, screen and sudo** (`kms`, the author in their window; `tests/plans/shell-kms.tests`):
   the launcher gets `--auto <title>,<seconds>`: select the title without the pad after 2 s, and
   for the crash and hang cases end it by a signal after N seconds. Cases:
   a. `Cube`, exits on its own (5 s): the title's own frame checks pass on the lessee, exit 0,
      the launcher's scanout check passes after the return; twice in a row.
   b. `Cube` killed with `SIGSEGV` after 3 s (the kernel path of a crash: the file is released):
      the launcher back, scanout check passes.
   c. `Cube` stopped with `SIGSTOP` after 3 s, then the Home-long path forced by `--auto` (revoke,
      `SIGTERM`, `SIGKILL`): the launcher back within 3.0 s + one frame.
   d. **Control:** the return without the launcher's modeset must fail its scanout check (the
      title's buffer is gone and the CRTC is off), proving the check sees the defect.
   Measured and stated, not judged: the time from the title's end to the launcher's first flip.
3. **The board with the pad** (`kms`, the author presses): one launch with Cross and Home long
   on a running `Cube`; visual answer.
4. **Docs:** `docs/PS5-ALIGNMENT.md` (the rows above; the child as root, the env var instead of a
   service, and no enforced slice as known deviations), `docs/BOARD-FACTS.md` (amdgpu leases,
   the return time), `shell/README.md`, `titles.conf` header.

## To decide

1. Handover by a **lease** (**A**, the launcher stays master), drop and reopen (B)?
2. The title takes the system's display through `ARIEL_DISPLAY_FD` inside `ariel_device_open`
   (**A**, title code unchanged), a new call (B), or a socket (C)?
3. The child: `fork` + `execv` with no shell, its own process group, root for the MVP?
4. Home held **1.0 s** ends the title (revoke, `SIGTERM`, `SIGKILL` after 2.0 s); short Home no
   action yet?
5. The launcher keeps its device and buffers while a title runs (point 5)?
6. GPU hang recovery left out of this proposal (a separate board probe later)?
