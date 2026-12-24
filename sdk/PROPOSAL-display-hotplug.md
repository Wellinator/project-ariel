# Proposal: a title keeps running when the monitor goes away (2026-11-12)

Status: **approved 2026-11-12, option A** (the author: "Vamos manter todas as caracteristicas do
PS5, focando no comportamento padrão": the console's default behaviour, the title keeps running
with the display gone). Question 2 answered as the author's direction, not as an observation of a
console: the PS5 claim stays without a source in `docs/PS5-ALIGNMENT.md`. Question 3 (the board
case with `drm.debug=0x4`) not answered: stays open, asked again when the board is free.
**Implemented 2026-11-12** by the Concretely below (`sdk/src/display.c`, `system/libs/videoout.c`;
`system/test_videoout` on a fake display, 33 checks, the control with the bound off); not run on
the board yet (`tests/plans/system-kms.tests` `run-b-away`, the author's window). One difference from
the Concretely: a monitor back with another preferred mode does not stop with its own line; the
modeset back keeps the old mode, and if the kernel refuses it the screen stays away (one line,
tried again every 500 ms) while the title runs on.

## Why

Switching the shared monitor's input while a title runs on the screen stops the run, twice in
`20261111-134016-system-kms` (`run-b-audio` at ~151 s, `run-b-burst-htile-off` at ~88 s; no PS
hold in either, the author switched input): the flip worker's page flip gets no event, the
title's next rendering wait (`sceAgcDcbWaitUntilSafeForRendering`, a gate the system opens when
the buffer leaves the screen, `system/libs/agc_submit.c` `run_job()`) times out after 2 s and
Ariel stops with "a rendering wait on a buffer that does not leave the screen" (agc_submit.c:1204).
The flip worker's own stop ("a flip event did not come in 2 s", `videoout.c` `display_flip()`)
would come later (1 s `wait_queued` + 2 s of dispatch), so the GPU wait is the one seen. The
screen stays black after the author switches back (nothing commits any more: the run is over).
The status line before the first stop reads 553 flips in its last 10 s instead of 600: the flips
stopped ~0.8 s before that line, ~2 s before the stop.

A console with its TV on another input does not end the game. The same holds for the launcher
and for any title the system starts, so the display must survive the monitor leaving and coming
back.

## Facts

| Fact | Level, source |
|---|---|
| On an HPD where the sink is gone, amdgpu's DM sets the connector's `dc_sink` to NULL, its modes to 0, notifies the audio ELD, and **leaves the CRTC and its stream alone**: "1. Update status of the drm connector 2. Send an event and let userspace tell us what to do" | 1, linux `amdgpu_dm/amdgpu_dm_connector.c:584`, disconnect branch `:625-650` (`amdgpu_dm_update_connector_after_detect()`; master `ee83899`, 2026-11-12) |
| A DP short pulse with the same sink (link loss, CTS) changes nothing in the connector ("Do nothing!!"); link loss is handled by retraining in the HPD-RX path | 1, `amdgpu_dm_connector.c:565-570`; `amdgpu_dm/amdgpu_dm_irq.c:1193-1216` (`dc_link_dp_handle_link_loss()`) |
| After either kind of HPD, the DM fires the hotplug uevent (`HOTPLUG=1`, `CONNECTOR=<id>`, on the card's primary node) | 1, `amdgpu_dm_irq.c:1413-1418`, `1457-1462`; `drm_sysfs.c:463-476` |
| On an HPD where a sink appears and differs from the one the CRTC's stream was made for, the DM **commits a full modeset itself** (`dm_restore_drm_connector_state()` -> `dm_force_atomic_commit()`, `mode_changed = true`, the CRTC's current state, blocking, under `drm_modeset_lock_all`): "when a display is unplugged then plugged back ... and when running without usermode desktop manager support" | 1, `amdgpu_dm_irq.c:1449-1458`; `amdgpu_dm_connector.c:3550-3646` |
| Before that, detecting a DP SST 8b/10b sink verifies the link destructively: every stream on the link goes DPMS off, then link training with retries | 1, linux `dc/link/link_detection.c:946-1010` (`should_verify_link_capability_destructively()`), `:890-905` |
| A blocking commit waits up to 10 s for the previous commit on the CRTC to clean up (`cleanup_done timed out` otherwise); a nonblocking one whose predecessor's `flip_done` has not come gets `EBUSY` | 1, linux `drm_atomic_helper.c:2381-2425` (`stall_checks()`) |
| The SDK's placed flip is an atomic `NONBLOCK` + `PAGE_FLIP_EVENT` commit; one pending flip per CRTC; the next flip waits for the event (1 s), the system worker then dispatches up to 2 s more | 1, `sdk/src/display.c:480-510`; `system/libs/videoout.c` `display_flip()` |
| The kernel lines in the stopped runs: `DTM TA is not initialized` and two `HDR SB` lines, the pattern of a stream enabled by a modeset (`docs/BOARD-FACTS/sound-titles-image.md`, "The display lines, more data"); Ariel made no modeset after its first | 1 (the lines), the cause a **correlation**: they fit the DM's own restore commit on the monitor's return, not checked |
| Whether the monitor drops HPD when switched away (a long pulse, sink gone) or keeps it (no HPD, the link just stops) | **not known**: the dmesg has no DM debug lines (`drm.debug` off) |
| Whether the flip event can come while the sink is gone and the stream still on (the OTG running into a dead link) | **not known**: the runs show only that it did not come within ~2 s; the event may come only after the DM's restore commit, or never for that commit |
| How the PS5 behaves when its display goes away: the title keeps running (flips, vblank, audio) and the picture is back when the TV returns | **not in any source of the project**: the author's console experience; AnyPS5 (a desktop window) and Kyty never lose a display. `sceVideoOutAddSetModeEvent` exists (event id 8, AnyPS5 `VideoOutDriver.hpp:88`, raised there only on a host HDR change, `VideoOutDriver.cpp:587-598`), so a title can hear that the output changed; what the console raises on a TV disconnect is not known |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The title never waits on the monitor.** When a page flip's event does not come in a bound (1 s), or the hotplug uevent says the connector is gone, the system's flip worker marks the screen **away**: the title's flips go on the port's vblank clock (the headless path that already exists: events, flip count, buffers released, rendering waits opened), the pending commit is left to the kernel. The worker watches the connector (the uevent on a netlink socket, the connector's status read with `drmModeGetConnectorCurrent`, no probe); when it reads connected with a mode and the old commit's event has come (or 10 s passed), it commits the title's latest buffer with a modeset (`ariel_display_modeset`, the first-flip path) and goes back to page flips | The console's model as far as anyone knows: the system owns the output, the title only sees its flip cadence; no new title-visible behaviour; reuses the headless clock; the launcher gets the same | Two new SDK display calls (below); one more thread's work in the worker; the bound must not trip on a slow but alive flip (its derivation in Concretely) |
| B | The same, but only the timeout, no uevent | No netlink code | A monitor that keeps HPD and only stops the link is caught anyway; one gone for good is never retried without a status read, so the status read stays: only the uevent is saved |
| C | Pause the title (its threads) until the display returns | Nothing rendered unseen | Not what a console does (audio, network, timers stop); the title's clocks jump |
| D | Keep the stop, with a clear reason ("the screen was lost") | One line | The run still ends; not a console |

## Concretely (A)

- `sdk/include/ariel/display.h` / `sdk/src/display.c` (API change, hence this proposal):
  - `int ariel_display_connected(struct ariel_display *ds)`: 1 when the display's connector reads
    connected with at least one mode (`drmModeGetConnectorCurrent()`, no forced probe), 0 if not,
    -1 on error.
  - `int ariel_display_hotplug_fd(struct ariel_display *ds)`: a `NETLINK_KOBJECT_UEVENT` socket
    (group 1, nonblocking) and `int ariel_display_hotplug_read(struct ariel_display *ds)`: 1
    when a `HOTPLUG=1` uevent of this card (its `DEVNAME` = the primary node) has come since the
    last read. Kernel-group netlink needs no udev and no root (`man 7 netlink`; to check on the
    board: the run is under sudo today, the launcher not).
  - `ariel_display_flip()` unchanged; a flip still pending stays in `ds->queued` and its event is
    taken by `ariel_display_dispatch()` whenever it comes.
- `system/libs/videoout.c`, the flip worker: a page flip waits for its event at most **1 s**
  (derivation: the run summaries' "at most" from a flip's turn to its event, which includes the
  first flip's modeset, are 455, 553 and 595 ms in the three kms runs of title B whose full logs print it
  (`20261110-211700`, `20261111-134930`, `20261112-132212`),
  16-17 ms on average; 1 s is above them all and below the 2 s rendering wait, so the title's
  wait never fires first; the modeset keeps today's bound); past it, or on a uevent with the connector gone, the
  screen is **away**: one log line (`[videoout] the screen: away (no flip event in N ms /
  connector N disconnected); the title's flips go on the vblank clock`), the title's flips go
  the headless way, the overlay counter stops. Every 500 ms and on each uevent the worker drains
  events and reads the connector; connected with a mode and nothing pending (or 10 s since
  away): the title's latest flip is shown by a modeset (`ds->shown = -1` path), one log line
  (`... back after N ms`), page flips again. The run summary counts the times away and the time
  spent. The rendering wait (`ariel_videoout_buffer_busy`) needs no change: on the clock the
  buffers leave the queue as before.
- The connector's mode is kept as today; a monitor that returns with a different preferred mode
  is not handled (the place stays computed for the old one): it stops with a clear line, an open
  item, as the console's mode change is not known.
- `docs/PS5-ALIGNMENT.md`: a row "the display goes away" with Ariel's choice and the evidence
  level of the PS5 claim (the author's observation).
- Tests: `system/test_videoout` (CPU, a fake display): a flip whose event never comes makes the
  screen away within the bound and the next flips are shown on the clock (events, count, buffers
  free); the connector back gives one modeset and page flips; control: with the bound off, the
  same flips stay pending (the check sees the defect). Board, the author's window
  (`tests/plans/system-kms.tests`, a new `run-b-away` case): run B, switch the monitor away for ~10 s
  and back; expected in the log "away" then "back", the run goes on, the author sees the picture
  again; `drm.debug=0x4` for that case only if the author agrees (it answers the two "not known"
  rows above).

## To decide

1. **A** (the screen away -> the title's flips on the vblank clock; back by a modeset), B
   (timeout only), C (pause) or D (keep the stop)?
2. The PS5 claim: does the author's own console keep a game running (sound, timers) with the TV
   on another input or off, and show it again on return? This is the only evidence for the model
   and goes into `docs/PS5-ALIGNMENT.md` as the author's observation.
3. The board case with `drm.debug=0x4` (kernel DM messages for one run, sudo, to learn whether the
   monitor drops HPD and whether the old flip's event comes): yes or no?

# Amendment 1: the title never waits on the screen's first commit (2026-11-30)

Status: **approved 2026-11-30, M-A** (the author: "Aprovado", after "Devemos resolver como o PS5
faz"; the work on the title E track, `libSceVideoOut` claimed, the implementation in a new
session; the SDK part, `sdk/src/display.c`, done on that track with main told). **Built 2026-11-30** (items 1-4, CPU: `system/test_videoout`, 493 checks; nine skeptical reviews, the ninth PASS at the 2026-11-30 commit). **Board 2026-11-30 FAIL** (AR-203: the plane-only commit accepted, its event never came; the cause led to amendment 2), **board 2026-12-01 PASS with amendment 2** (below).

## Why

Title E's first run from the launcher with the screen (`private/games/<id>-logs/launcher-20261130-manual1.log`)
ended in AR-203 after 3.87 s: buffer #3's rendering wait on display buffer 0 found it "still on the
screen or in a flip after 2 s" (`system/libs/agc_submit.c`, the 2 s stop). The title has 2 display
buffers; its first flip (buffer 0) is the first commit, a **blocking** atomic commit with
`ALLOW_MODESET` (`ariel_display_modeset`, `sdk/src/display.c:388-403`, called by `display_flip()`
in `system/libs/videoout.c` while `g_ds.shown < 0`). This proposal bounded the page flips at 1 s
and left that commit unbounded ("the modeset keeps today's bound", Concretely above). The log has
no `[kms] modeset OK` and no `[error] the atomic modeset` before the stop: the flip worker spent
the 2 s in or before that commit; the log cannot tell which. Until it returns, the flip of buffer
0 stays queued and buffer 1's flip waits behind it, so buffer 0 is busy (`ariel_videoout_buffer_busy`).

## Facts

| Fact | Source | Level |
|---|---|---|
| A title's first commit is usually fast: at most 17.86 ms from turn to event, the first modeset included (215 flips); the modesets back after a Home hold 5-31 ms | `run-20261124-dscreen1.log` (title D), `launcher-20261125-wa2.log`, `launcher-20261126-s1.log` | board, Ariel |
| Under sudo without a lease the first flip's turn-to-event maxima were 455-595 ms | this proposal, Concretely | board, Ariel |
| A flip waits only for its vblank (last flip's + 1 + rate); a CPU flip is queued and returns, a full queue answers FLIP_QUEUE_FULL; the GPU's flip never stalls the command processor | AnyPS5 libSceVideoOut (VideoOutDriver) | emulator |
| The output exists before a port: AnyPS5 creates its surface when the driver starts; Kyty's register blocks until the window is ready; no flip waits for output setup | AnyPS5, Kyty VideoOut | emulator |
| Before any flip GetFlipStatus answers 0 with `flipArg` and `currentBuffer` -1, the rest zero (Ariel matches, `videoout.c` open) | AnyPS5 debt notes, firmware 12.70 payload; `research/libSceVideoOut-spec.md` | console |
| A buffer counts as off the screen once the next flip is shown (the label rule) | AnyPS5 (from shadPS4; "not measured on a console") | emulator |
| What a PS5 shows between registration and the first flip | none | gap |
| Ariel's launcher keeps its loading screen until the title's first picture (the first frame record) | `shell/launcher/hud_live.h`, `launcher.c` | Ariel |
| Ariel's page flips on the placed plane are already `NONBLOCK | PAGE_FLIP_EVENT` atomic commits waited for under the bound | `sdk/src/display.c:486-499`, `videoout.c` `display_flip()` | Ariel |
| A CRTC needs a modeset only when its mode, its active state or its connectors change (`drm_atomic_crtc_needs_modeset()`, include/drm/drm_atomic.h); a commit that would need one without `ALLOW_MODESET` is refused with `EINVAL` (`drm_atomic_helper_check_modeset()`). The title's first commit keeps the mode ("2560x1080 kept" in the log) and changes only the plane: its framebuffer, source size and position | Linux master (torvalds/linux, read 2026-11-30): `drm_atomic_helper_check_modeset()` sets `mode_changed` only on a mode or enable change, `connectors_changed` on connector routing, link status, bpc or colour format, `active_changed` on the active state; a plane change (`drm_atomic_helper_plane_changed()`) sets only `planes_changed`; `drm_atomic_check_only()` refuses a CRTC that needs a modeset without `allow_modeset` with `-EINVAL`. A driver's plane check may still set `mode_changed` itself (the helper's own doc comment) | source (the core); amdgpu DM's own checks not read |
| Whether amdgpu DM takes that plane-only commit (a new size and position on the placed plane) as a nonblocking flip with an event on the leased CRTC, and what it waits on | not read in the kernel source | to check on the board |

The PS5 model as far as the sources go: the system owns the output; a title's flip is queued, shown
at a vblank, and never waits for the output to be set up. Ariel's deviation "a port is not a
display controller: the title still does its own modeset" (`docs/PS5-ALIGNMENT.md`) is where the
wait comes from.

## Options

| | What | For | Against |
|---|---|---|---|
| **M-A** (recommended) | **The title never sets up the screen: its first flip is a flip like the others.** The mode stays the system's (the launcher's, kept on the leased CRTC). The title's first commit changes only the plane (its framebuffer, size and position) and goes the same bounded path as every later flip: an atomic commit `NONBLOCK | PAGE_FLIP_EVENT` with **no** `ALLOW_MODESET`, its event waited for under the away bound counted from before the call. If the kernel refuses it as needing a modeset (`EINVAL`), the same commit once with `ALLOW_MODESET` added, still nonblocking and bounded, and one log line saying so. Past the bound (or `EBUSY`) the screen is **away**: the title's flips go on the vblank clock, buffers are released, and the watch brings the screen back. A modeset proper is left to the system's side of that return (the monitor back, Home given back), bounded the same way. Each commit's time is logged once (`[kms] ... in N ms`), which also answers where the 2 s went | The PS5's split as far as the sources go: the system owns the output and its mode, the title only flips, and a flip waits only for its vblank; it removes the deviation "the title still does its own modeset" for the title's frames; one path for every flip; no flip waits on the screen past 1 s; the launcher's loading screen stays until the title's first picture, as now | `sdk/src/display.c` changes (the SDK is main's: coordinated); whether amdgpu DM takes the plane-only commit without a modeset is to be checked on the board (the fallback covers a refusal) |
| M-B | The commit at `sceVideoOutRegisterBuffers` (Kyty's order): the screen set up before any flip | The output exists before the first flip | What to show is open: the title's undrawn buffer (garbage or black) would replace the loading screen early; the commit moves to the title's thread (a lock shared with the worker, the Home hold before the first flip to respect); still blocking, so it moves the wait instead of bounding it |
| M-C | Measure only (timestamps around the commit), decide after | No change before the cause is known | The title stays stopped on the screen meanwhile |

Not offered: a longer rendering wait or no stop (it would hide the defect, `CLAUDE.md` rule "no
false positives").

## Concretely (M-A)

1. `sdk/src/display.c`: with a placed plane, the title's first commit is the flip's own atomic
   commit (`NONBLOCK | PAGE_FLIP_EVENT`, no `ALLOW_MODESET`), its event taken by
   `ariel_display_dispatch()` like any flip's; on `EINVAL` the same commit once with
   `ALLOW_MODESET` added (one line). The unplaced path (`drmModeSetCrtc`, the demos) unchanged.
   `ds->saved` (the CRTC to restore at close) is taken before that first commit, as now. Each
   commit that sets up or restores the screen logs its time.
2. `system/libs/videoout.c`: `display_flip()` sends the first flip down the bounded flip path (no
   `g_ds.shown < 0` branch to a blocking modeset); `screen_back()`'s commit, the system restoring
   the output, is bounded the same way; `docs/PS5-ALIGNMENT.md`'s deviation "the title still does
   its own modeset" narrowed to that return.
3. `system/test_videoout.c`: a fake first flip whose event never comes: the screen goes away within
   the bound and buffer 0 is released; control: the bound off, the old stop.
4. `system/libs/videoout.c`, the flip worker's stages timed: for the title's first flip and for
   each return of the screen, one line with the time spent in each stage of the turn, from the
   flip's turn in the queue to its event: the system's hold (`held_watch`), the monitor's look
   (`screen_watch`), the commit, the wait for its event. Permanent and cheap (once per first flip
   or return, not per frame); a stage past the bound also gets its own line when it ends.
5. Board (the author's window, launcher): title E's run from the launcher; expected the title on
   the screen with its first commit logged without a modeset (or the one fallback line), or "the
   screen: away" with the commit's time and the title running on. Three questions answered there:
   does amdgpu DM take the plane-only commit, what it waits on, and in which stage the failing
   run's 2 s went. Title D's and A's runs from the launcher as the regression.

## What M-A does not settle

- **The cause.** The failing log shows only that the flip worker did not finish the first flip in
  2 s. The bound covers the commit and the wait for its event; a stall before them (the hold's
  look, the monitor's look) is not bounded by M-A. Item 4 tells which stage it was; a stall
  outside the commit is fixed in a step of its own, once it is known.
- **A wait on the title's GPU work is unlikely to be the cause.** Title D made 215 flips on the
  screen on the same path, at most 17.86 ms from turn to event (`run-20261124-dscreen1.log`), so a
  commit waiting on the title's gated buffers would have shown there. If the stall is in the commit, it is something
  of the first commit's own (`ALLOW_MODESET`, the plane's new size and position).
- **A flip can still take up to the bound (1 s).** On a PS5 a flip practically never takes more
  than a frame; the bound is the cost of sharing the screen with Linux KMS and was already there
  for every later flip.
- **Not a different architecture.** The flip worker in `ariel-run` is already the system's side
  (the title's code never touches DRM), as the PS5's libSceVideoOut and video driver are; moving
  the commits to another process would not be closer to the PS5, only slower.
- **A wedged commit (found by the review, decided 2026-11-30).** A commit whose event never
  comes keeps every later nonblocking commit on its plane refused with `EBUSY`: the nonblocking
  check of `drm_atomic_helper_setup_commit()` waits on the plane's and connector's old commit's
  `flip_done`, which only the event completes (`drm_send_event_helper()`), while the CRTC's list
  is cleared by `drm_atomic_helper_commit_cleanup_done()` after the 10 s
  `drm_atomic_helper_wait_for_flip_done()` (amdgpu `amdgpu_dm_atomic_commit_tail()`); only a
  blocking commit gets past, after `drm_atomic_helper_wait_for_dependencies()` (up to 10 s per
  wait). Torvalds/linux master, read 2026-11-30. Before M-A the forced return (10 s away with a
  commit pending) was that blocking modeset inside the flip worker. **Decided (the author,
  2026-11-30, "Commit bloqueante à parte"):** the forced return is one blocking modeset of the
  title's latest buffer sent by the system on a thread of its own; the flip worker does not wait
  for it (the title stays on the vblank clock) and makes no commit while it runs; when it
  returns, the screen is back (or still away, tried again later). Not seen on the board.

## To decide

1. **M-A**, M-B or M-C?
2. The SDK part (`sdk/src/display.c`) done on this track with main told, or handed to main?

# Amendment 2: the title's commit never waits on the title's own later GPU work (2026-11-30)

Status: **approved 2026-12-01, N-A, its three parts in one step** (the author: "prossiga", the recommended options); the work on the title E track, `libSceVideoOut` claimed, `sdk/src/display.c` with main told. **Built 2026-12-01** (the 2026-12-01 08:33 commit + the close fix; test_videoout 517, test_kmem 382; review PASS). **Board PASS 2026-12-01** (main of 2026-12-01 17:16, title E from the launcher: the image on the screen up to its main menu, no display stop; the first commit plane-only in 41.4 ms, the first flip's event 22 ms after it; no IN_FENCE_FD refusal; the title then stopped at libSceTextToSpeech2, unrelated; `docs/BOARD-FACTS/input-and-display.md`, "The title's first flip"). Proposed 2026-11-30, after M-A's first board run (item 5).

## Why

Title E from the launcher with M-A (`private/games/<id>-logs/launcher-20261130-ma1.log`, build
of 2026-11-30): amdgpu DM took the plane-only first commit in 0.2 ms, with no `EINVAL`. Its event never
came: "the first flip's turn: hold 0 ms, monitor look 0 ms, commit 0 ms, event 1000 ms". The screen
went away at 1001 ms, as designed, yet display buffer 0 was still busy for the rendering wait of the
title's buffer #3 at 2 s, so the run stopped with AR-203 as before. dmesg shows nothing new. The 2 s
of the first run (amendment 1, "Why") are in the same place: the first commit's completion.

## Facts

| Fact | Source | Level |
|---|---|---|
| Title E's display buffers are its own direct memory (`videoout.c` display_buffer, `ariel_direct_bo_at`), BOs made `AMDGPU_GEM_CREATE_VM_ALWAYS_VALID` (`kernel_direct.c` new_bo; no `VRAM_CONTIGUOUS`, no `EXPLICIT_SYNC`) and moved to VRAM at registration (`ariel_direct_to_vram`) | repository | Ariel |
| An always-valid BO shares the VM root's reservation object (`amdgpu_gem_create_ioctl()`); every CS locks the root (`amdgpu_cs_parser_bos()` -> `amdgpu_vm_lock_pd()`) and adds its fence to every locked object with `DMA_RESV_USAGE_WRITE` (`amdgpu_cs_submit()`): every job of the title is a writer of every display buffer, in a BO list or not | Linux v6.18 (the board runs 6.18.62) | source |
| `EXPLICIT_SYNC` only changes what a CS waits on (`amdgpu_cs_sync_rings()`), not the fence it adds | same | source |
| An atomic commit's prepare_fb (`amdgpu_dm_plane_helper_prepare_fb()` -> `drm_gem_plane_helper_prepare_fb()`) takes, with no `IN_FENCE_FD` on the plane, every unsignalled `WRITE` and `KERNEL` fence of the framebuffer's object at ioctl time; commit_tail waits for them with no timeout (`drm_atomic_helper_wait_for_fences()`) before programming the plane. With an `IN_FENCE_FD` set, only the `KERNEL` fences (moves, clears) are taken; the helper's comment: it exists so "explicit fencing can be used to overrule implicit fencing". `IN_FENCE_FD` is a property of every atomic plane (`drm_plane.c`, `drm_atomic_uapi.c`) | same | source |
| Ariel hands a title's buffer to the GPU before its cut-0 gate opens; the gate holds the GPU inside the buffer until the display buffer leaves the screen (`agc_submit.c`: `g->submit`, then the busy loop) | repository | Ariel |
| With 2 display buffers the wait is a cycle: buffer #3's job waits for buffer 0 to leave the screen, the commit of buffer 0 waits for buffer #3's fence. Title D rotates 3 buffers and its first flip came before any gated job (`run-20261124-dscreen1.log`), so it never met it | the log, by elimination (#1 and #2 were waited done, #3 was the only unsignalled job) | inference |
| The flip worker reads the flipped buffer with the CPU (the once-a-second sample, `ariel_videoout_nonblack`) before it publishes the flip as shown (`current_buffer`, the queue pop). A CPU fault on a BO with a pending move waits for the move's fence (`ttm_bo_vm_fault_idle()`); the first commit's pin may move the BO to contiguous VRAM (`amdgpu_dm_plane_helper_prepare_fb()`), and the move's copy depends on the reservation's fences, buffer #3's job among them. A probe of the flip worker with a slow sample (1.5 s) keeps buffer 0 busy past 2 s, as on the board; without it buffer 0 is free 18 ms after away | Linux v6.18; a CPU probe on the fake display | inference (the board has not shown which wait held the sample) |
| The PS5: a flip waits only for its vblank; a GPU flip is ordered by the command buffer itself; the system never waits on the title's later work to show a buffer | amendment 1, "Facts" (AnyPS5 VideoOutDriver, Kyty) | emulator |

## Options

| | What | For | Against |
|---|---|---|---|
| **N-A** (recommended) | **Explicit fences for the title's flips, and the release before the sample.** (1) Every atomic commit of a title's buffer sets the plane's `IN_FENCE_FD` to a fence already signalled (a `sync_file` from a signalled syncobj): Ariel commits a buffer only after the title's flip mark was reached on the GPU (the flip cut), so the title's work before the flip is done and its later jobs are no reason to wait; the kernel's own fences (moves, clears) still hold the commit. (2) The display buffers moved to VRAM at registration are allocated `VRAM_CONTIGUOUS`, so the first commit's pin moves nothing. (3) The flip worker publishes a flip as shown (`current_buffer`, the queue, the title's flip event) before its CPU sample, and samples nothing in a turn that went away | The PS5's order: a flip waits only for its vblank, the GPU's order is the command buffer's; one documented kernel mechanism (explicit fencing overrules implicit); no change to the title's submissions | `sdk/src/display.c` again (main told); a `sync_file` per commit or one kept fd (to measure); whether amdgpu DM takes `IN_FENCE_FD` on gfx1013, and whether the pin of a contiguous BO moves nothing, are the board's |
| N-B | Display buffers out of the VM's shared reservation (not always-valid, their own resv) | The title's jobs no longer fence them | Breaks "a display buffer is the title's direct memory at its own address" (the always-valid mapping); every CS would list them; a larger change |
| N-C | Hand a gated buffer to the GPU only after its gate opens | No kernel mechanism needed | Moves the gate to the CPU (the GPU idles between buffers); the cycle comes back through the next commit (buffer 1's commit captures any job submitted before it) |

## Concretely (N-A)

1. `sdk/src/display.c`: a signalled syncobj made once at `ariel_display_place()`, its `sync_file` fd set as the
   plane's `IN_FENCE_FD` in `place_commit()` on every commit of a title's buffer (the property id looked up with the
   others; refused, one log line and the commit without it, as today). Sources in the comment.
2. `system/libs/kernel_direct.c` `ariel_direct_to_vram()`: the VRAM BO allocated `AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS`
   (without it, logged, when VRAM has no contiguous room).
3. `system/libs/videoout.c` flip worker: the flip published as shown before the CPU sample; no sample in a turn
   that went away.
4. `system/test_videoout.c`: the wrapped commit sees `IN_FENCE_FD` on every title commit; a slow sample no longer
   keeps the buffer busy past the release (control: the old order).
5. Board (the author's window, launcher): title E; expected the first commit's event in about a frame, the title on
   the screen, no AR-203; then titles D and A as the regression.

## To decide

1. **N-A**, N-B or N-C?
2. N-A's three parts in one step (recommended: one cause), or (1) alone first, to see on the board whether the fence
   alone frees the commit?
