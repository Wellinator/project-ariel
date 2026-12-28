# Proposal: the system keeps its output mode and places a title's buffer on the plane (2026-11-08)

Status: **approved 2026-11-08 ("prossiga com a recomendação"): item 1, A.** Implemented the same
day (`sdk/src/display.c` `ariel_display_place()`, `system/libs/videoout.c`, `tests/agc/scanout --place`);
**board: `20261108-131256-part2-kms`** (the placed buffer's CRTC CRC = the reference's after the
atomic modeset and after an atomic flip; the control at x 321 differs) and
`20261108-131556-system-kms` (title A at (320, 0) in the kept 2560x1080 mode). The deviation row
is gone from `docs/PS5-ALIGNMENT.md`.

## Why

Title A runs on the real display (`20261108-115726-system-kms`), but the system changes the
monitor's mode to the title's buffer size: 1920x1080 on the board's 2560x1080 monitor
(`system/libs/videoout.c` `display_up()`). `docs/PS5-ALIGNMENT.md` records it as a deviation: the
PS5's system keeps its own output mode and its display engine fits the title's buffer into it. The
mode change also costs a blank on the monitor each time a title starts or ends, and the monitor,
not the system, decides how a 16:9 mode is shown on a 21:9 panel. `sdk/PROPOSAL-agc-runtime.md`
4A (approved) has the system own the mode; this proposal is about which mode it sets and how
the buffer is fitted into it, which needs a new call in the SDK's display.

## Facts

| Fact | Level, source |
|---|---|
| The PS5's system keeps its output mode and fits a title's display buffer into it | as recorded in `docs/PS5-ALIGNMENT.md` (the deviation row "The system sets the mode of the title's buffer size") |
| The SDK's display is legacy KMS: `drmModeSetCrtc` for the first frame, `drmModePageFlip` after (`sdk/include/ariel/display.h`) | 1, `sdk/src/display.c` |
| Legacy `SETCRTC` refuses a framebuffer smaller than the mode: `drm_crtc_check_viewport()` checks the mode's whole `hdisplay` x `vdisplay` against the framebuffer's source coordinates | 1, linux `drivers/gpu/drm/drm_crtc.c:682-699` |
| amdgpu's DM lets a non-cursor plane be positioned and scaled in an atomic commit: `amdgpu_dm_plane_helper_check_state()` passes `can_position = true` to `drm_atomic_helper_check_plane_state()`, with the scale limits of the DC plane caps; a viewport must be at least `MIN_VIEWPORT_SIZE * 2` wide | 1, linux `amdgpu_dm/amdgpu_dm_plane.c:1380-1433` (master, 2026-11-08). The board's kernel is not checked: board test below |
| A 1920x1080 buffer in 2560x1080 with its aspect kept: height 1080 to 1080, scale 1:1, placed at x = 320, black columns 320 wide on each side. A 3840x2160 buffer would be 2:1 down | arithmetic |
| A SW_64KB_R_X framebuffer without DCC scans out right on the primary plane (`tests/agc/scanout --kms`) | 1, `20261108-105812-part2-kms` |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The SDK display gets an atomic path: `ariel_display_place(ds, w, h)` makes the framebuffers' size w x h, the mode stays the connector's (the launcher's), and the primary plane shows the buffer centered with its aspect kept (`CRTC_X/Y/W/H` from the fit, `SRC_*` the whole buffer). Modeset and flip are atomic commits (`ALLOW_MODESET` once, then `NONBLOCK` + `PAGE_FLIP_EVENT`); the flip event and its API stay as they are | The PS5's model: the system's mode never changes for a title; no blank at title start and end; the system, not the monitor, decides the fit | New atomic code in `display.c` (properties looked up by name); the black columns are the plane's background, not a buffer, so the CRTC CRC check needs a reference made for it |
| B | Keep the mode change (today) | Nothing to write | The deviation stays; a blank at each title start and end; the fit is the monitor's |
| C | Legacy: a black 2560x1080 framebuffer on the primary plane and the title's buffer on an overlay plane (`drmModeSetPlane`) | Legacy calls only | Two planes for one picture; an overlay's flips are not the CRTC's page flip events, so the flip timing changes; DCN overlay formats and modifiers to check again |

## Concretely (A)

- `display.h` / `display.c`: `ariel_display_place(struct ariel_display *ds, unsigned w, unsigned h)`
  before the framebuffers are made: the client caps `UNIVERSAL_PLANES` and `ATOMIC`, the primary
  plane of the CRTC, its property ids (`FB_ID`, `CRTC_ID`, `SRC_*`, `CRTC_*`), the CRTC's
  `MODE_ID` and `ACTIVE`, the connector's `CRTC_ID`; the fit (integer, centered, aspect kept,
  never above the mode). `ariel_display_modeset()` and `ariel_display_flip()` take the atomic path
  when placed; unplaced displays (the launcher, every Phase 1-7 tool) keep the legacy path, byte
  for byte.
- `system/libs/videoout.c`: `display_up()` keeps the connector's preferred mode and places the
  title's buffer size; the flip worker is unchanged.
- Board, the author's window: `tests/agc/scanout --place` (a new case in `tests/plans/agc-kms.tests`):
  native 2560x1080, a 1920x1080 SW_64KB_R_X picture placed at x = 320; its CRTC CRC must equal
  that of the same picture drawn into a linear 2560x1080 framebuffer with black columns (shown
  full-screen, legacy). Control: placed at x = 321, the CRC differs. Then `run-a-screen` again.
- `docs/PS5-ALIGNMENT.md`: the deviation row is removed when the board run passes.

## To decide

1. **A** (the SDK display gets the atomic, placed path; the system keeps the monitor's mode and
   centers the title's buffer, aspect kept), B (keep the mode change) or C?

## Amendment 1: the launcher's own picture (2026-12-27)

Status: **implemented 2026-12-27, for 0.1.1; the scaling seen on the board 2026-12-28 (below), not yet on a 4K, 1440p or
720p screen.** The author asked for the fix in 0.1.1 ("Pode incluir") and for its
definitive form; this form was explained to them the same day, with no objection so far. No SDK API change.

The system keeps the connector's mode for itself too. The launcher draws 1080 design lines at the mode's aspect
(`shell/launcher/picture.h`, the table in `shell/README.md`, "The picture on any screen mode") and calls
`ariel_display_place()` with that size; the plane scales it. A 1080-line mode stays 1:1.

| Fact | Source (level 1, linux v6.18.62, `drivers/gpu/drm/amd/display`) |
|---|---|
| The plane scales ARGB8888 / XRGB8888 from 1/4 to 16x | `dc/resource/dcn201/dcn201_resource.c` `plane_cap` (`max_upscale_factor` 16000, `max_downscale_factor` 250), applied by `amdgpu_dm/amdgpu_dm_plane.c` `amdgpu_dm_plane_get_min_max_dc_plane_scaling()` |
| It must cover at least 24 x 12 px of the CRTC | `amdgpu_dm_plane_helper_check_state()`, `dc/dc.h` `MIN_VIEWPORT_SIZE` 12 |
| A source scaled down across is at most 3840 px wide | `dcn201_resource.c` `max_downscale_src_width`, `dc/dpp/dcn201/dcn201_dpp.c` `dpp201_get_optimal_number_of_taps()` |
| A 1920x1080 picture is 2x at 3840x2160, 1.33x at 2560x1440, 0.67x at 1280x720: inside all three | arithmetic; `shell/picture_test` |

**On the board, 2026-12-28: the plane scales up** (1280x540 at 2x) **and down** (3840x1620 at 2/3), full screen and steady on the
2560x1080 monitor (the author; `picture-up`, `picture-down`, `picture-title`). Before, only title B's 2:1 down was seen there.
If the display refuses the scaled commit, the launcher shows the picture unscaled and centred, or, on a mode smaller
than the picture, ends with status 21 (1 when the display's check refuses it unscaled too: not the scaling's fault). Still to see: `picture-screen`
(`tests/plans/shell-kms.tests`), a 4K, 1440p or 720p screen.

**Titles.** A title opens the display itself and places its own buffers (`system/libs/videoout.c` `display_up()`), so it
does not see the launcher's picture. Every commit of either writes the plane's whole source and place
(`place_commit()`), so each one's first commit replaces the other's scaling.

**Title B's lost flip events** (`TODO/now.md`, `home-open-b`): the cause is not known, so the scaled launcher is not
cleared of it. On its own screens the launcher is the only one that commits, one at a time (`ariel_display_flip()` and
`ariel_display_overlay_commit()` wait for the queued flip), so the known trigger, a second process's commit beside the
flips, is absent. It is present where it was seen, around Home over an open title. If scaling is part of the cause, every
title is exposed on a screen of another size, title A included: its 1920x1080 is scaled at 4K, 1440p and 720p.

**Left out, needs an SDK change:** the overlay plane is 1:1 (`overlay_props()` sends one size for source and CRTC), so
text over a title is small at 4K and too large for its boxes at 720p. The same `plane_cap` would let it be drawn at the
picture's size and scaled like it; that takes a second size in `struct ariel_overlay` and in `ariel_display_overlay()`.
