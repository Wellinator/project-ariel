# Board facts: input devices, the page flip, the DRM lease handover, the system overlay

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## Input devices (observed 2026-11-05, over ssh, no screen, no sudo)

The gamepad is a Machenike G5 Pro on its 2.4 GHz dongle. Read with `/proc/bus/input/devices`,
`evtest` (capabilities only) and a raw `struct input_event` reader on the node, while the author
pressed each control in a fixed order (two recordings, 90 s and 45 s).

- **Mode and driver.** The dongle first offers a fake Switch Pro mode (`057e:2009`, bcdDevice
  `0x2000`). A local udev rule from 2026-10-31 (`/etc/udev/rules.d/10-machenike-g5pro-xbox.rules`)
  unbinds `usbhid` from it, so the dongle reconnects as `2345:e02f` (bcdDevice 1.10), and then
  loads `xpad` and writes the id to its `new_id`. The kernel's `xpad` (in-tree) binds interface
  0; `xone_gip` is installed but not used. Without the dongle, `xpad` is not loaded.
- **Nodes.** Interface 0: `event4` + `js0`, name "Generic X-Box pad" (xpad's name for an id that
  is not in its table), `/dev/input/by-id/usb-_USB_Controller_<serial>-event-joystick`.
  Interface 1 also gives a "Mouse" (`event2`) and a "Keyboard" (`event3`) node. The controller
  has no extra buttons (no paddles, no capture button), and nothing reached the pad node besides
  the codes below.
- **Layout.** The controller's face buttons carry Nintendo Switch labels (A right, B bottom, X
  top, Y left). The author pressed them by the Xbox positions named in the request (A bottom, B
  right, X left, Y top), so below A / B / X / Y mean the Xbox positions, not the printed labels.
- **Codes** (each one seen, in the order pressed): A (bottom) `BTN_SOUTH` 304, B (right)
  `BTN_EAST` 305, X (left) `BTN_NORTH` 307, Y (top) `BTN_WEST` 308, LB `BTN_TL` 310, RB `BTN_TR` 311, View `BTN_SELECT` 314,
  Menu `BTN_START` 315, Home `BTN_MODE` 316, L3 `BTN_THUMBL` 317, R3 `BTN_THUMBR` 318. LT
  `ABS_Z`, RT `ABS_RZ`: 0..255, the full range reached. Sticks `ABS_X` / `ABS_Y` and `ABS_RX` /
  `ABS_RY`: -32768..32767 (fuzz 16, flat 128), the extremes reached; up is negative Y on both
  sticks. D-pad: `ABS_HAT0X` / `ABS_HAT0Y` -1..1, up is -1. No `EV_MSC` or other types on the pad
  node. Force feedback: `FF_RUMBLE`. The compass names do not match the buttons' places here:
  X (left) arrives as `BTN_NORTH` and Y (top) as `BTN_WEST`, because the kernel defines
  `BTN_X` as `BTN_NORTH` and `BTN_Y` as `BTN_WEST` (`include/uapi/linux/input-event-codes.h`,
  kernel-headers 7.2.4) and xpad sends `BTN_X` / `BTN_Y`. A mapping must therefore be keyed by
  code and driver, not by the compass name.
- **Rest.** In 6 s with the sticks untouched the node sent no axis event at all, so the stick
  noise at rest stays inside the kernel's fuzz. **At rest X reads 0 and Y reads -1** (both
  sticks; `evtest` and `EVIOCGABS` at open in run `20261105-203909-phase7-pad`). The cause:
  xpad reports Y as the bitwise NOT of the controller's value (`~(__s16)raw`, Linux
  `drivers/input/joystick/xpad.c`, `xpad360_process_packet()`, v6.12), so a raw 0 arrives as
  -1. The survey's first `evtest` read 0 on every axis, probably before the controller's first
  report. A conversion that treats Y like X puts rest at 127.
- **Dead zone: 0.** Through the SDK (0..255 scale), every release of either stick settled at
  exactly 128: 20 left and 23 right in run `20261105-205056-phase7-pad` (`pad_dump --expect
  deadzone`, a release = the state the stick rests in, no new state for 250 ms), and 18 + 19 +
  4 + 4 more in runs `-204643` and `-204239` by the same rule applied to their logs. While
  moving, offsets of 1 to 3 from 128 do appear, so the 0 is not a coarse resolution: the
  controller returns its rest value exactly. `ariel_pad_info` reports 0 for both sticks. This is
  the controller's value, not xpad's.
- **Reconnection.** One unplug and replug of the dongle gave three enumerations (run
  `20261105-204500-phase7-pad`, kernel log): the fake Switch mode (`057e:2009`, refused by the
  udev rule) 6.3 s after the unplug, the Xbox mode 1.7 s later, then **a disconnect by the dongle
  itself 3.4 s after that** and the Xbox mode again 2.1 s later. The SDK followed both cycles:
  `connected` false in between, the pad back 0.9 s and 0.8 s after the kernel's input device
  (the rescan runs once a second), `connected_count` 1 -> 2 -> 3. A dead zone is still needed for small offsets after release: the release values crossed
  ±24000 on the way back, but the final rest value was not recorded.
- **On the image, 2026-11-22** (ArielOS 0.4-dev, kernel 6.18.62, over SSH as uid 0; the kernel
  log and sysfs). Bazzite's kernel command line carries the pad's settings too
  (`captures/20261104-124150-phase0/env.md`): `usbcore.quirks=2345:e00b:i,057e:2009:i,
  2345:e02e:i,2345:e02f:i,2345:e02d:i,2345:e02b:i usbhid.quirks=0x057e:0x2009:0x4`. The image had
  none of this, and its launcher had no pad.
  - **A third mode, where the dongle stays.** At that cold boot (from a pendrive) the kernel's
    first enumeration of the dongle, at 6.2 s, was already `2345:e02e` (bcdDevice 1.00, product
    "MACHENIKE G5Pro", two HID interfaces 03/00/00): `hid-generic` bound it as "Gamepad", and the
    SDK refused it ("no mapping table for its driver"). The Switch and Xbox modes were not seen
    by the kernel at that boot; what moved the dongle past them before 6.2 s is not known (the
    firmware's own USB start is the suspect, not shown).
  - **Software does not bring it back from `e02e`.** With `usbhid` unbound from both interfaces
    it stayed `e02e` for 35 s; so it did after `authorized` 0 -> 1 and after an unbind / bind of
    its controller (`ohci-pci 0000:00:13.0`), with the `usbcore` quirk set. The root hub's port
    has no power switch in sysfs. Only pulling the dongle restarted the modes.
  - **The replug, with the quirk set and `usbhid` taken off the Switch mode within 40 ms** (a
    script, the udev rule's part): `057e:2009` 8.1 s after the unplug, gone 0.66 s later,
    `2345:e02f` (bcdDevice 1.10, "USB Controller") 1.2 s after that under `xpad`, the dongle's
    own disconnect 2.9 s later and the Xbox mode again after 8.5 s, as in the 2026-11-05 record.
    The launcher took the pad (`[pad] labels xbox (2345:e02f xpad)`).
  - **`xpad` needs no `new_id` on 6.18.62.** With the dynamic id removed, `bind` of interface 0
    (ff/5d/01) to `xpad` succeeded: its table has the vendor
    (`drivers/input/joystick/xpad.c:591`, `XPAD_XBOX360_VENDOR(0x2345)`). With the `new_id` set,
    `xpad` also took interface 2 (03/01/00) as a second "Generic X-Box pad"; without it that
    `bind` fails. The udev rule's `new_id` is not needed on this kernel.
  - Not separated: whether the `usbcore` quirk matters (every change of mode seen on the image
    had it set). Not seen yet: a cold boot of the image with both settings on its command line
    (`os/kernel/arielos.fragment`).
- **Permissions.** With the author's session active on seat0 (tty1, gamescope), logind's
  uaccess ACL gives the user `rw` on `event4` (and on the Steam virtual pad), so the user can read
  the pad over ssh without sudo or the `input` group. The interface 1 nodes (`event2`,
  `event3`) get no ACL: opening them gives `EACCES`. **With the graphical session stopped** (the
  runner's `kms` mode, the launcher's case) the pad node has no ACL for the user, only
  `root:input` 0660 (run `20261105-212128-phase7-kms`): a launcher without a session needs root
  or the `input` group (a udev rule or the console user's group on the Phase 6 image).
- **Other readers.** The running Steam session (`steam -gamepadui`) has `event4` open, without
  a grab, so a second reader receives every event too. Steam also creates a virtual pad,
  `28de:11ff` "Microsoft X-Box 360 pad 0" (`event5`, `js1`), with the same codes. A launcher must
  open the physical node, or it would see each press twice while Steam is running.

## A DualShock 4 over USB (observed 2026-12-19, ArielOS, `sdk/PROPOSAL-sony-pads.md` step 2)

The author's DualShock 4 by USB, read through the SDK by `shell/pad_dump` (no screen, no sudo),
image commit of 2026-12-19 and later, `tests/plans/shell-pad.tests` `sony-*`, one case at a time.

- **The device.** `054c:09cc` (DS4 v2), bus 3, driver `playstation`, name "Sony Interactive
  Entertainment Wireless Controller" (`20261219-221721-shell-pad`). The kernel registers it as
  "DualShock4 controller hw_version=0x0000b408 fw_version=0x0000a00a" with three input nodes,
  the gamepad, "Motion Sensors" and "Touchpad"; full-speed USB on `ohci-pci`
  (`20261219-223602-shell-pad` dmesg).
- **Every mapped bit** set and cleared, the sticks 0..255 on both axes, PS seen on the system
  side, Share only as `CREATE` on the system side, the touch pad's click as `TOUCH_PAD`
  (`0x100000`) from the sibling Touchpad node, opened by the test runner's user on the image (the launcher's own run not checked)
  (`20261219-223757-shell-pad`; the first try, `20261219-221756`, ran out of its 90 s window
  and judged rest as exactly 128).
- **Directions.** Up and left are 0 on both sticks; the D-pad's up and left give `UP` (`0x10`)
  and `LEFT` (`0x80`) only (`20261219-223232-shell-pad`), as the PS5's layout.
- **Triggers.** `ABS_Z` / `ABS_RZ` are L2 / R2: each reaches 255 with the other at 0. The
  controller's own bit turns on early: L2 at analog 3..13, R2 at 2..4 (`20261219-223408-shell-pad`).
- **Rest and dead zone.** Unlike the Machenike (silent at rest, exactly 128), the DS4 reports
  every 4 ms at rest, each axis trembling by 1 or 2, and rests off centre (L about (127..132,
  122..126), R about (119..123, 119..121)). Over 20 releases per stick the largest settled offset
  was 8 on the left stick and 10 on the right (offsets 3..8 and 5..10,
  `20261219-222553-shell-pad`); `sdk/src/pad.c` reports 8 / 10 for the `playstation` table.
  `pad_dump`'s release rule had to change for a pad that reports at rest (2026-12-19): the first
  run (`20261219-222144`) counted 1 release per stick.
- **Reconnection.** Each unplug and replug counted once: `connected_count` 1 to 4 over three
  replugs (`20261219-223602-shell-pad`).
- **The Machenike unchanged** after the second table: `pad-all` passes, rest at 128, dead zone 0
  (`20261219-224258-shell-pad`).

## The page flip's EBUSY (checked 2026-11-13, over ssh, no screen, no sudo, no GPU work)

- The board's kernel is 7.2.11-ogc4.1 (Bazzite). In upstream stable `v7.2.11` the three functions
  the flip's bound rests on (`drm_mode_page_flip_ioctl()`, `stall_checks()`,
  `drm_atomic_helper_page_flip()`) are identical to linux master `7e1392a`, and amdgpu's DM sets
  `.page_flip = drm_atomic_helper_page_flip` (`amdgpu_dm_crtc.c:556` there):
  `sdk/PROPOSAL-display-flip-bound.md`'s facts hold for the board's base. Bazzite's own patches
  on top were not read.
- `EBUSY` from a page flip has never been counted on the board: every flip-test summary prints
  `EBUSY retries: 0` (`20261104-133323-phase1-kms`, `20261104-134812-phase1-kms`).
- The CPU-only tests built for the 2026-11-13 commit pass on the board as on the PC: `sdk/test_display_flip`
  18 checks (always EBUSY: `-EBUSY` after 301.0 ms, 19 tries), `cq_probe --selftest` 9, the 49
  `system` test binaries none failing (`test_videoout` 267).

## Display handover by a DRM lease (observed 2026-11-05, `20261105-215244-phase7-kms`)

The launcher, master on `card1`, leases CRTC 80 and connector 87 to a title
(`sdk/PROPOSAL-title-launch.md`); `cube_kms` runs on the lessee fd unchanged.

- **amdgpu (DC) takes KMS on a lessee:** `cube_kms` found the one connector and CRTC through
  `GETRESOURCES` on the lease, did its legacy `SetCrtc`, and flipped at **60.0 per second** (301
  flips in 5.02 s), frame checks right, as when it is the master itself. No kernel message other
  than the known "DTM TA is not initialized" at modesets (see "System" above).
- **The lessee id is 1** for each lease; the lessee fd number in the child was 6.
- **Revoking after the title's end returns `ENOENT`** ("already ended"): when the lessee's file
  closes the lease is gone (normal exit and `SIGSEGV`). Revoking a live lease (the stopped title,
  `SIGSTOP`) returns 0. Revoking does not change the screen: the frozen cube stayed until the
  title was killed.
- **After a crash the CRTC is off:** with the launcher's modeset skipped (the control), the CRTC
  showed fb 0 with `mode_valid` 0, the title's framebuffers removed with its file
  (`drm_fb_release()`). After a normal exit the title's `ariel_display_close()` had already put
  the launcher's buffer back.
- **The return** (the title's end to the launcher's modeset and scanout check): 9.6 and 6.1 ms
  after a normal exit (the CRTC still on), 39.1 ms after a crash and after `SIGKILL` (the CRTC
  enabled again from off). One run each; not a distribution.
- A title stopped with `SIGSTOP` takes `SIGTERM` as pending and ends only with `SIGKILL`
  (6.10 s: Home held from 3 s, end at 4.01 s, kill 2.0 s later), as `launcher/title.h` expects.
- **A running title sees the revoke as a KMS error** (`20261105-215940-phase7-kms`, Home held on
  `cube_kms`): its next `drmModePageFlip` fails with `ENOENT` (the CRTC is no longer in its
  lease: `drm_mode_object.c` `__drm_mode_object_find()` hides it), and `cube_kms` ends itself
  with its "flip failed" code 9, 0.09 s after the revoke, before `SIGTERM` reaches it. The
  launcher reports "exit 9 (Home)". `tri_kms` on the same lease ran its 30 s to exit 0
  (1801 flips at 60.0 per second, every check right).
- **The same with a placed title's atomic flip** (read from the logs 2026-11-18): all 14 overlay
  probe runs of 2026-11-17 (`20261117-190125` .. `-233238-shell-kms`) print, at Home, "[error]
  the atomic flip: No such file or directory" and the runtime's `[videoout]` trap ("the modeset
  or the flip was refused"), and the launcher reports "exit 0 (Home)": the title's next atomic
  commit after the revoke meets the same hidden CRTC, before `SIGTERM` reaches it. The launcher's
  own placed display is not the cause (its modeset and scanout check after the title are right in
  every one). The order is Close title's (`shell/launcher/title.h`: the lease revoked, then
  `SIGTERM`), so the title cannot draw once the system has taken the screen. Since 2026-11-24
  the runtime checks the lease when a flip is refused (`videoout.c` `lease_revoked()`,
  `DRM_IOCTL_MODE_GET_LEASE`): an empty lease is the screen away for good, not the trap.
- With titles in between, the launcher's own flip rate over its menu time was **59.5 per
  second** (2383 flips in 40.03 s; the earlier 58.2 was a single 40 s run with no title).

## The system's overlay beside a leased title's flips (observed 2026-11-17)

The launcher (DRM master, the lessor) keeps the overlay plane 69 out of the title's lease and
commits it while the title (the lessee) flips its primary plane 64 on CRTC 80
(`sdk/PROPOSAL-home-menu-over-title.md` step 3; `shell/launcher/overlay_probe.h`). Mode
2560x1080 at 59.978 Hz; title A's 1920x1080 buffers unscaled at (320, 0), title B's 3840x2160
scaled to 1920x1080 at (320, 0). The title's numbers come from its frame records (pictures per
5 s phase, vblanks held), the launcher's from its own commits.

- **The plane works under a lessee.** Before each title the launcher's still picture: the CRTC
  CRC with the overlay transparent equals the reference, coloured differs (the control), off
  again equals (4 runs, `20261117-190125-shell-kms`, `20261117-193118-shell-kms`, 0 failed
  commits). The author saw the mint rectangle over both titles.
- **An overlay-only commit beside the title's flips costs the title frames** (`20261117-190125`,
  one blocking commit right after each title flip). A: 60.0 pictures per second with no commit;
  10.0 (transparent) and 11.8 (coloured) with them, nearly every picture held 2 vblanks; each
  launcher commit blocked 32.1 ms p50 (two vblanks); back to 59.6 with the plane off again. As
  the source predicts (`stall_checks`, `drm_atomic_helper.c`), measured now.
- **Beside title B the commits make its flip events go missing, and it does not recover.** B
  with the same commits: 15.8 and 8.5 pictures per second, stops up to 1.03 s; the launcher's
  commits blocked up to 1.03 s. The title's log shows 15 times "the screen: away (no flip event
  in ~1000 ms)", then a modeset about 510 ms later, "page flips again", and away again 1 s
  later: the author saw B freeze about once a second. The cycle kept going with the plane off
  again (24.6 per second in the last phase, one launcher commit in it). No kernel message but the
  CRC configure's known warning (see "Scanout formats").
- **With the plane on and no commit beside the title, B runs** (`20261117-193118`, the plane
  turned on once before the lease, then no launcher commit): no "screen: away" in either title,
  dmesg empty, the author saw no freeze. B: 51.4, 14.0, 42.8, 60.0 pictures per second over the
  four phases (stops up to 567 ms in the second); A: 60.0, 19.4, 23.2, 53.0 (stops up to 167 ms).
  **Not judged:** whether the dips from 15 to 25 s after the launch are the titles' own (loading)
  or cost of the plane: no run of either title under the launcher without the plane over that
  window exists (the first run's commit phases covered it). The cause of the lost events is the
  launcher's commits beside the title's flips, not the plane being on. Why a lessor's commit makes
  a lessee's flip event go missing is not read in the source yet.
- **The HUD drawn in place, no commit** (`--probe overlay-hud`, the plane at 2560x1080,
  transparent, on before the title). First version (`20261117-195319-shell-kms`, the float drawing
  at `SCHED_IDLE`, per picture only, from 15 s): draw time p50 7.7 to 9.5 ms on A, 25.4 ms on B,
  max about 40 ms; the author saw it stall and lag by seconds. Second version
  (`20261117-201937-shell-kms`, B only: `hud_draw8`, nice 10, per picture or every 100 ms, from the
  first frame): draw time (model, drawing, copy to the plane) p50 2.1 to 2.9 ms, max 2.6 to 3.1 ms
  in the phases (43.9 ms once before them, the title starting), the picture to the HUD p50 2.5 to
  3.3 ms, max 3.8 ms, no record skipped; about 4x the test CPU's 0.60 ms. No "screen: away", no
  launcher commit. B's pictures per phase: 60.0, 18.6, 28.4, 60.0; the drops fall in the same 15 to
  25 s window as in every earlier run of B, written or not (its own load, as far as these runs
  tell). The author still saw the HUD freeze at times: not explained yet (the probe's two
  "no writes" phases stand the HUD still for 5 s each on purpose; B's own stops up to 550 ms move
  the graph only per picture). Explained by the third run (`20261117-204955-shell-kms`,
  `--probe overlay-hud-on`, A and B, the HUD written the whole time with a clock under it): the
  author saw the clock never stop; no gap between two draws reached 150 ms (longest 101 to 104 ms,
  the 100 ms redraw with no picture), draw time p50 2.2 to 3.0 ms; every event listed was a title
  picture held 150 ms or more (A: 8, among them 6.3 s from 16.7 s and 2.8 s from 31.6 s; B: 21,
  150 to 550 ms, most in 16.5 to 20.5 s). What looked like a freeze was the drawing: the picture
  still on the screen was a pending bar growing, then placed in the timeline when the frame ended.
  The HUD now shows finished pictures only, MangoHud's way (`sdk/PROPOSAL-frame-telemetry.md`,
  "Amended again"). The title's own stops (A's long ones included) are left for later.
  Fourth and fifth runs, B only, finished pictures only (`20261117-222021-shell-kms`, then
  `20261117-223148-shell-kms` with the HUD thread pinned to the CPUs outside a title's 0x1FFF,
  mask 0xe000 = CPUs 13 to 15, and redrawn every vblank period instead of every 100 ms): the
  thread off the title's CPUs draws in p50 2.3 to 2.4 ms, max 2.9 ms in the phases, and the gaps
  between draws are all under 21 ms (in 222021, not pinned, with the 100 ms wait: 20 to 50 ms
  while B loaded on every CPU, up to 105 ms, a 2 ms draw taking 41 ms once); 0 records skipped;
  the picture to the HUD p50 2.5 to 2.7 ms, max 4.8 ms. The longest time the HUD's picture stayed
  byte for byte the same matched B's stalls to the millisecond (223148: 0.55 s at 17.10 s against
  a title picture held 550.2 ms at 17.10 s; 0.40 s at 6.71 s against 400.1 ms at 6.71 s), and
  4.52 s from 25.05 s with B at 60.0 fps, every screen time one vblank (298 of 299 draws the same:
  a straight line and the same numbers). So what the author saw as the HUD "choking with the
  game" is the model's input: with finished pictures only the HUD has nothing new until the stall
  ends, as MangoHud, drawn inside the title's present, also has not. From this run the late
  picture is shown live and the graph's scale grows with the largest sample (the proposal's third
  amendment); not yet seen on the board. Also in both runs, after the title, "[error] the atomic
  flip: No such file or directory" with a videoout trap, not investigated. The "before the phases"
  draw max of 49 ms in 223148 (no gap of 50 ms or more) is probably the first draw: not verified.

## The title's first flip on the placed display (observed 2026-12-01, title E from the launcher)

Build: main of 2026-12-01 hot-swapped (`sdk/PROPOSAL-display-hotplug.md` amendments 1 and 2), kernel
6.18 with the image's patch 0003; the author ran title E from the launcher with the screen.

- amdgpu DM accepts the first commit of the title's buffers on the leased plane as plane-only,
  `NONBLOCK | PAGE_FLIP_EVENT` with no `ALLOW_MODESET`, and with `IN_FENCE_FD` set to an
  already-signalled sync_file: committed in 41.4 ms, its flip event 22 ms later; the next
  placement's first flip 0 ms and 16 ms. No EINVAL, no `IN_FENCE_FD` refusal. On 2026-11-30 the
  same plane-only commit without `IN_FENCE_FD` was accepted in 0.2 ms and its event never came
  (implicit fences of the title's own VM, amendment 2).
- `AMDGPU_GEM_CREATE_VRAM_CONTIGUOUS` was refused for the title's display buffers: three 3840x2160
  buffers (32640 KiB each) and one 8640 KiB one were made without it (the logged fallback); the
  flips worked with the pin of the first commit.
- One "away" in the run (no flip event in 1001 ms), back after 515 ms on its own; nothing new in
  dmesg.
- The launcher's log reached 577 MB in /run (RAM) for this run: a longer run risks the OOM killer
  (title D was killed so on the same build; the fix is main's).

