# Proposal: the Home menu over a running title, drawn by the system on the overlay plane (2026-11-17)

Status: **approved 2026-11-17** (the author: "Vamos prosseguir com as recomendações. [...]
Prossiga."): the recommended options 1A, 2A, 3A, 4A, 5A. Step 1 done 2026-11-17 (CPU; the board
case `run-b-term` not run yet); the steps are at the end. Companion proposal, the same day: `sdk/PROPOSAL-frame-telemetry.md` (the HUD this menu turns
on and off).

## Why

Today Home held 1.0 s while a title runs revokes the lease, sends `SIGTERM` to the title's group
and `SIGKILL` 2.0 s later (`shell/launcher/title.h:44-45`, `launcher.c:35-36`): the title is
closed abruptly, with no question, and a short press does nothing. The PS5's model is known from
Sony's own pages (`docs/PS5-ALIGNMENT.md`, "The system over a running title"): one press opens the
control center over the running game, held goes to the home screen with the game still open, and
a game is closed from the system's menu, not by holding the button. The design prototype follows
it (`TODO/part1-phase7-ui-design-a.md`, "The Home menu over a title, the prototype", 2026-11-07). The author asked for the
menu over the title (2026-11-17), with the performance HUD's switches in it.

## Facts

| Fact | Level, source |
|---|---|
| The owner of the device (the master with no lessor) "controls" every mode object, the leased ones included; a lessee controls only what it leases. Objects a master does not control cannot be changed by the state ioctls | 1, linux `drivers/gpu/drm/drm_lease.c:20-48` (DOC), `:88-94` (`_drm_lease_held_master()`), `drm_mode_object.c:151-153` (the lookup check), master read 2026-11-17 |
| The owner and its lessees are masters at the same time ("all of these get activated simultaneously when the top level device owner changes") | 1, `drm_lease.c:58-63` |
| A lessor without `DRM_CLIENT_CAP_UNIVERSAL_PLANES` leasing a CRTC gives its primary and cursor planes implicitly; with the cap, the lease must name at least one plane and holds only the planes named | 1, `drm_lease.c:346-376` (`validate_lease()`), `:439-455` (`fill_object_idr()`) |
| The launcher opens a legacy (unplaced) display and leases the CRTC and the connector only, so the title holds the primary and cursor planes; the overlay plane is leased to nobody | 1, `shell/launcher/launcher.c:31-34`, `:423`, `:699` |
| amdgpu's DM adds every primary and overlay plane of the CRTC to a commit that touches one of them (MPO); a nonblocking commit while another on the same CRTC has not reached flip_done fails with `EBUSY` | 1, linux `amdgpu_dm.c:6362`, `:6412-6439` (cited in `sdk/PROPOSAL-overlay-plane.md`); `sdk/src/display.c:504-512` (`drm_atomic_helper.c` `stall_checks()`) |
| **Whether a lessor's overlay commit on a CRTC its lessee is flipping works on this board, and what it does to the lessee's flips (EBUSY, a late event), is not measured** | none: board probe, step 3 |
| The PS5: one press opens the control center, held goes to Home, the game is closed from the Switcher; "some games and apps are paused when you display the home screen", nothing said for the control center | Sony support pages, `docs/PS5-ALIGNMENT.md:220-226` |
| The title is told by `sceSystemServiceGetStatus()`: `is_system_ui_overlaid`, `is_in_background_execution`; Ariel always answers 0 | level 3, Kyty `4733b7e` (`docs/PS5-ALIGNMENT.md:227`); `system/libs/system_service.c:52-58`, `:96-103` |
| While the system holds the pad, an emulator answers `scePadRead` with the buttons word set to the "intercepted" bit `0x80000000`, the sticks centred (128, 128), connected and time stamp kept | level 3, shadPS4 `9ac8b23` `src/core/libraries/pad/pad.h:149`, `pad.cpp:376-388` (PS4's libScePad; the PS5's libScePad shares the call, the bit on the PS5 is **not confirmed**) |
| The launcher and the title open the pad's evdev node each on its own (`O_RDONLY`); the launcher reads only Home while a title runs | 1, `sdk/src/pad.c:303-327`, `shell/launcher/launcher.c:441-460` |
| `SIGTERM` to a title with the CP waiting on one of its gates leaves a ring timeout ("GPU hang" in dmesg); the fix proposed 2026-11-17 (a `SIGTERM` handler in `ariel-run` that opens the gates first) is made (step 1, below), not yet seen on the board | 1, `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "A process that exits with the CP at a gate leaves the ring waiting; the kernel resets it"; `next_prompt.md`, session 126 |

## Options

### 1. Who owns the overlay plane while a title runs

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The launcher, the system's process**: it stays out of the lease (the lease names the CRTC, the connector, the primary and the cursor plane, with universal planes), and the launcher commits the overlay alone on the CRTC: the HUD and the menu are its drawings | Closest to the PS5's split (the system's UI is a process of its own, the game's frame untouched); the menu works even when the title hangs; one owner for the one plane | Two masters committing on one CRTC: not measured (step 3); the launcher needs a placed (atomic) display |
| B | The title's runtime (`ariel-run`) owns the plane, as `--fps` does, and draws what the launcher tells it over a channel | Known to work on the board (`--fps`) | The system's UI drawn inside the game's process; dead with a hung title, so the menu could not close it |

### 2. What Home does

| | Model |
|---|---|
| **A** (recommended) | A press opens the menu over the running title; held 1.0 s also opens it until "Home with the title open" exists (then it goes there, the PS5's model). Home held no longer ends the title. The menu: **Resume**, **Performance HUD** (Off / FPS / FPS + frame time / Graph), **Close title** (asks first, Cancel focused). Home or Circle closes the menu |
| B | Keep holding Home as a forced close, with a longer hold |

### 3. The title while the menu is up

| | Model |
|---|---|
| **A** (recommended) | The title keeps running (Sony says nothing of a pause for the control center); `sceSystemServiceGetStatus()` answers `is_system_ui_overlaid = 1`; `scePadRead` / `scePadReadState` answer the intercepted state (the buttons word `0x80000000`, sticks centred, connected and time stamp kept: shadPS4's model, level 3, marked unconfirmed on the PS5). The status comes over the same shared page as the frame records (`sdk/PROPOSAL-frame-telemetry.md` 2A), written by the launcher |
| B | `EVIOCGRAB` on the pad's node: the title's reads see no events, so a button held when the menu opened stays held in its state |

### 4. How the menu is closed and how a title is closed

| | Model |
|---|---|
| **A** (recommended) | Close title (after the question): the gates opened first (the `SIGTERM` handler of session 126, a prerequisite), then `SIGTERM`, then `SIGKILL` 2.0 s later, as today; the end notice rules unchanged (`sdk/PROPOSAL-title-end-notice.md`) |

### 5. Who builds what

| | Model |
|---|---|
| **A** (recommended) | This track (SDK / system, `main`): the lease with universal planes, the launcher's overlay commits, the shared status page, the pad's intercepted state, the system status, Home's new rules, the close. The UI track (`ui`): the menu's drawing in the launcher, from the prototype's structure (`shell/design/`), in the existing grammar (`DESIGN.md`) |

## Concretely

- **Lease** (`shell/launcher/launcher.c`): `DRM_CLIENT_CAP_UNIVERSAL_PLANES` and `ATOMIC` on the
  launcher's file; the lease lists the CRTC, the connector, the CRTC's primary and cursor planes.
  The title's runtime then sees no overlay plane (a lessee sees only what it leases), so its own
  `--fps` drawing turns itself off under the launcher, as today.
- **The launcher's overlay**: full-size ARGB8888 linear buffers (the mode's size), shown as a small
  rectangle for the HUD and full size for the menu (the plane's source and CRTC rectangles), so
  the size changes with no new buffer. Commits only of the overlay plane, made right after a new
  frame record (the title has just flipped) to keep clear of its next flip.
- **The status page**: in the shared memory of `PROPOSAL-frame-telemetry`, a word the launcher
  writes (menu up, HUD level) and the runtime reads in `sceSystemServiceGetStatus()` and the pad
  reads.
- **Home** (`shell/launcher/title.h`): `title_poll()` loses the kill on hold; a press edge (and the
  1.0 s hold) returns "menu"; the old behaviour stays as a control in `shell/title_test`.

## Board probe (step 3, the author's window; the companion's probe in the same plan)

1. The launcher's overlay committed (a transparent rectangle, then a coloured one) while the
   leased title flips at 60 Hz: the overlay seen (CRTC CRC differs from the reference, the
   transparent one equals it), the title's flips keep their vblank count, `flip_ebusy` counted
   with the overlay on and off (the control: off).
2. The same with title B's scaled 3840x2160 primary, the case that stopped with `--fps`
   (`TODO/part3-title-h-runs.md`, "No frame-rate counter").
3. If 1 fails: option B is the fallback, back here with the measurement.

## Steps (one per session)

1. The `SIGTERM` handler that opens the gates (session 126's fix; a prerequisite of Close title).
   **Done 2026-11-17 (CPU):** `loader/trap.c` `trap_term_init()`: `SIGTERM`, `SIGINT` and
   `SIGHUP` call `ariel_agc_submit_exiting()` (async-signal-safe: a flag and the gate stores), and
   `ariel-run`'s watch thread ends the run with the summary and exit 0 within 100 ms. In
   `agc_submit.c` the buffer's gates are now published before its submission (a close inside the
   ioctl found none before), and once the process is ending each later buffer's gates are opened
   before it is submitted, with no hold for the display. Checks: `test_agc_submit` M1 (a), (b)
   failed against the old order (3 bad), pass now; (c) the control (no close: the hold and then the
   gate) passes on both; `test_trap` 8 (the handler, `SA_RESTART`, every signal blocked; control:
   no handler, the child dies by `SIGTERM`). Board: `test system run-b-term` (headless, `SIGTERM`
   at 20 s; its dmesg must hold no ring timeout), with the author present.
2. The lease with universal planes and the overlay kept by the launcher; the status page and the
   pad's intercepted state in the runtime (CPU tests + controls). **Runtime part done 2026-11-17:**
   the page is two words in the frame ring's shared block (`frame_ring.h`: `system`, the flag
   `ARIEL_SYS_UI_OVERLAID`, and `hud`, the level), written by the launcher only;
   `g_ariel.system_page` is set when the block came from `ARIEL_PERF_FD`. While the flag is set,
   `sceSystemServiceGetStatus()` answers `is_system_ui_overlaid = 1` and the pad's reads answer
   the intercepted record (shadPS4 `9ac8b23` `pad.cpp` `ProcessStates`, read 2026-11-17: buttons
   `0x80000000`, sticks 128, orientation identity, connected / time stamp / connected count kept,
   the rest zero; the events are still consumed). Checks: `test_pad` 167 / 0 and
   `test_system_service` 44 / 0; the new checks failed against the code before (4 bad), the
   controls (flag cleared: the ordinary record and status again) pass on both. **Lease part done
   2026-11-17 (CPU):** `shell/launcher/lease.h`: `UNIVERSAL_PLANES` and `ATOMIC` on the launcher's
   file after the display opens (its own modesets and flips stay legacy); the lease names the
   CRTC, the connector and the CRTC's primary and cursor planes (of each type, the plane whose
   `possible_crtcs` is exactly the CRTC's bit, else the only one including it; amdgpu_dm's masks).
   `shell/lease_test` against models of amdgpu's planes and of `drm_lease.c`'s rules: accepted,
   the overlay not leased, the same set as the old lease; controls (every plane that can show on
   the CRTC: the overlay leased; the old list with the cap: `EINVAL`) seen failing. The launcher's
   overlay commits are T3's (with the probe of step 3 first).
3. The board probe above. **Prepared 2026-11-17 (CPU):** `shell/launcher/overlay_probe.h`,
   `launcher --auto NAME --probe overlay` (plan cases `overlay-probe-a`, `overlay-probe-b`). The
   launcher's display is placed 1:1 at the mode's size for it (`ariel_display_place`: no SDK
   change; `ariel_display_overlay` needs a placed display), and the overlay is a 512 x 128 buffer
   pair at (96, 96). The probe's CRC is read over the launcher's still picture just before the
   title (the title's picture moves, and stopping the title would hold its gates on the GPU);
   over the title the plane is the author's eye. The title's flips are counted from its frame
   records through a memfd the launcher passes (`ARIEL_PERF_FD`), per 5 s phase (off,
   transparent, coloured, off). `flip_ebusy` is the title's display's own count and reaches no
   record: a refusal that costs a frame shows as a frame held 2 vblanks. Expected from the
   source: the overlay commit takes the plane's CRTC (`drm_atomic_uapi.c:190-215`) and a
   nonblocking commit meets `EBUSY` while the CRTC's previous commit has not reached flip_done
   (`drm_atomic_helper.c:2381-2404`, `:2541`), so a commit between two title flips may hold one.
   **Run 2026-11-17** (`docs/BOARD-FACTS/input-and-display.md`, "The system's overlay beside a leased title's
   flips"): the plane shows over a lessee; each launcher commit beside the title's flips costs A a
   frame (two vblanks blocked) and makes B's flip events go missing, B then freezing about once a
   second and not recovering. A second probe (`--probe overlay-still`, the plane on before the
   title and no commit during it) ran B with no lost event. Options 1A's "commits right after a
   frame record" fail; the way forward is "Step 3's answer", below (to decide).
4. Home's new rules and the menu (the UI track draws it), Close title with the question.
   **System side done 2026-11-17 (CPU)**, the author's answers that day: the UI track does the
   layout and this track provides what it needs; the menu holds only Resume, Performance HUD and
   Close title; Home held opens it too (2A). `shell/launcher/title.h`: a menu mode (`r->menu`)
   where Home is reported and never acted on: a press at its release (the release tells a press
   from a hold), a hold once at 1.0 s; `title_close()` is Close title (the lease revoked, then
   `SIGTERM`, `SIGKILL` 2.0 s later). The old hold-to-close stays the launcher's mode until its
   overlay commits exist, and is `title_test`'s control. `shell/launcher/home_menu.h`: the view
   (closed, the rows, the question), the focus (Resume on every opening; Keep playing in the
   question), the HUD level, the rules on button presses (Cross, Circle, the D-pad; a button held
   at opening does nothing), `hm_publish()` (`ARIEL_SYS_UI_OVERLAID` and the HUD level on the
   status page). `shell/launcher/canvas.h`: the CPU drawing (premultiplied ARGB8888, the
   launcher's font atlas), now shared with the HUD. `shell/launcher/home_menu_draw.h`: the UI
   track's file, the drawing's contract (a full-screen canvas at the mode's size, the state read
   only, a return value for running transitions) and a stand-in. Checks: `title_test` (menu mode,
   close; control: legacy mode ends the title), `shell/menu_test` (the rules, the page, the
   drawing's contract; controls: Cross on Keep playing closing, a held button counted again, the
   page not told, the closed check on an open menu). Left: the drawing (UI track). **The
   launcher's wiring done 2026-11-18 (CPU), on "Step 3's answer" C:** the HUD's thread is the
   plane's one writer and draws the menu too, into a full-screen layer in system memory written
   into the shown buffer with no commit, the HUD composed under the menu; the loop runs the rules
   on every pad state and Home event, `hm_publish()` and hands the state to the thread; Close
   title calls `title_close()`; the menu mode is on whenever that thread runs (legacy
   hold-to-close otherwise). `hud_test` checks every pixel of six steps (controls: the HUD raw
   over the menu, the layer not written at the closing). Board: `shell-kms` `home-menu`, not run.
5. Later: Home with the title kept open behind it (the display taken back while the title runs). **Proposed 2026-11-18:** `sdk/PROPOSAL-home-with-title-open.md`.

## Step 3's answer: no launcher commit while a title flips (2026-11-17)

Status: **C approved 2026-11-17** (the author: "Ok, prossiga"), with the author's rule for the
HUD the same day: the HUD only reads and is never put before the title or its performance (a
metric to guide the developer), yet it runs at the tightest timing possible so that what it
reports matches the picture on the screen. So: no commit, no GPU work and no wait on the title's
flips for the HUD; it is drawn once per title picture, not once a second, from a thread at the
lowest CPU priority (`SCHED_IDLE`), and a drawing that comes late is dropped for the newer record.
`ariel_display_overlay_front()` is in the SDK (`sdk/test_display_flip.c`: the front and back
buffers before and after a show). The board case: `--probe overlay-hud`
(`tests/plans/shell-kms.tests` `overlay-hud-a`, `-b`).

Facts (board, `docs/BOARD-FACTS/input-and-display.md` "The system's overlay beside a leased title's flips"): any
overlay commit by the launcher beside the title's flips costs A a frame and, beside B, loses B's
flip events for good; the plane turned on before the title and left alone costs nothing seen.
The plane's buffers are linear VRAM BOs the launcher maps (`sdk/src/display.c`,
`ariel_display_overlay`), so what the plane scans out can change with no commit at all: the
display reads the buffer every refresh. How the PS5 draws its UI over a game is not known
(`docs/PS5-ALIGNMENT.md`, "The system over a running title", level none).

| | Model | Pros | Cons |
|---|---|---|---|
| **C** (recommended) | **The plane on through the whole title, drawn in place**: before the lease the launcher turns the overlay on at the mode's size, transparent (one commit, as `overlay-still`); while the title runs it makes no commit and draws the HUD and the menu straight into the buffer being scanned out; after the title it turns the plane off (the lease revoked first). A new SDK call gives the shown buffer (`ariel_display_overlay_front()`, an API change: approval here) | No commit beside the title ever (the measured cause is gone); the title untouched; the menu still draws with a hung title | A change written while the display reads it can show half old, half new for one refresh (a tear, one frame) on the rows being written; the full-screen plane always on (2560 x 1080 x 4 B, about 0.66 GB/s read at 60 Hz: not measured); B's dips with the plane on not judged yet (above) |
| D | Commits only when the drawing changes (the menu opened, a move, the HUD's numbers once a second) | Tear-free | Every commit still meets the title's flips: A loses a frame each time, B may lose its events and freeze for good (one commit was enough to keep the cycle going in the probe's last phase) |
| B (option 1B) | The title's runtime owns the plane and carries the system's drawing in its own flips | One commit per frame, the title's | The system's UI in the title's process (dead with a hung title); `ariel-run --fps` stopped B on its first counter flip (2026-11-10, not diagnosed) |

Recommendation: C, with a board case before T3 and M3 build on it: the plane at the mode's size,
transparent, on through A and B (the `overlay-still` probe at full size), then the HUD written in
place on every title picture (the author's rule, above); judged by the title's pictures per phase
against a phase with no writes, no "screen: away", the HUD's latency from the picture, and the
author's eye for tears. Kept for later: reading in amdgpu_dm
why a lessor's commit makes a lessee's flip event go missing (an upstream question).

## To decide

All decided (above). Open, settled in its step and recorded here: whether the launcher draws the
menu with its GPU renderer into the linear overlay buffer or on the CPU. Step 4 (2026-11-17)
provides the CPU (`shell/launcher/canvas.h`, as the HUD: no GPU work beside the title, and the
menu still draws when the title has hung the GPU); a full-screen redraw is the UI track's cost to
watch (a still menu draws once per change). Still open: the PS5's real `scePadRead` answer while
its system UI is up (no PS5 source; the shadPS4 bit is PS4's).
