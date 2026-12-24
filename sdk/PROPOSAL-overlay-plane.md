# Proposal: a system overlay plane, first used by a frame-rate counter (2026-11-08)

Status: **approved 2026-11-08 (the author's answers): item 1 A, item 2 the left black column.**
Implemented the same day (`sdk/src/display.c` `ariel_display_overlay*()`, `system/libs/fps_overlay.c`,
`system/libs/videoout.c`, `ariel-run --fps`; CPU test `system/test_fps` 10/10). Board: the overlay
plane 69 lists AR24 LINEAR for every CRTC (`20261108-145807-part2`); `tests/agc/scanout --overlay`
PASS (transparent = the reference CRC; the counter seen on a flip and by an overlay-only commit,
`20261108-164552-part2-kms`); the counter on the screen over title A (`20261108-164741-system-kms`).

## Why

The author asked for a frame-rate counter on the screen while a title runs. Today the rate is only
in the run's log (`[status]` every 10 s, the flips per 5 s in `ariel-run`'s summary,
`system/libs/videoout.c` `ariel_videoout_report()`). Drawing anything over a title is also open
system work: the Home menu over a running title (`TODO/part1-phase7-shell.md`, "System overlay on a KMS plane";
`docs/PS5-ALIGNMENT.md`, "How the system draws over the game": not known). A counter is the
smallest real use of a plane the system owns, so it is the first step of that item, not a
one-off. It needs new calls in the SDK's display.

## Facts

| Fact | Level, source |
|---|---|
| The board lists two primary planes and one overlay plane; the overlay lists the same XR24 modifiers as the primaries, LINEAR among them | 1, `docs/BOARD-FACTS/scanout-formats.md` "Scanout formats" (`20261108-103916-part2`) |
| amdgpu's DM exposes at most `dc->caps.max_slave_planes` overlay planes (one, "so we don't encourage userspace to use up all the pipes"), only for DCN universal planes with ARGB8888 support; overlays have a higher z-order than the primaries | 1, linux `amdgpu_dm/amdgpu_dm.c:2386-2450` (master, 2026-11-08) |
| `overlay_formats` include `DRM_FORMAT_ARGB8888` | 1, linux `amdgpu_dm/amdgpu_dm_plane.c:70-72` |
| A non-cursor plane may be positioned (`can_position = true`); a viewport must be at least `MIN_VIEWPORT_SIZE * 2` wide | 1, linux `amdgpu_dm_plane.c:1380-1433` |
| An overlay on the CRTC is MPO: DM adds all primary and overlay planes of the CRTC to the state and may put the cursor in overlay mode | 1, `amdgpu_dm.c:6362`, `6412-6439` |
| The title's 1920x1080 buffer sits at (320, 0) in the kept 2560x1080 mode; the columns x 0-319 and 2240-2559 scan out black (the CRTC's background) | 1, `20261108-131256-part2-kms`, `20261108-131556-system-kms` |
| The SDK's placed display commits the primary plane atomically (`place_commit()`), the flip with `NONBLOCK` + `PAGE_FLIP_EVENT` | 1, `sdk/src/display.c:185-213` |
| How the PS5's system draws over a game | **not known** (`docs/PS5-ALIGNMENT.md`) |
| The PS5 shows no frame-rate counter to the player; developers read the rate from their tools | level 3, common knowledge, no primary source. The counter is a development aid of Ariel's, off by default |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The SDK display gets one **overlay plane of the system's own**: two small linear ARGB8888 buffers (own VRAM BOs, CPU-mapped), drawn on the CPU, shown at (x, y) above the title's plane. A change rides on the next atomic commit (the title's flip), so the title's flip and the overlay change land on the same vblank | A display plane the system owns, the title's frame untouched; the same plane later carries the Home menu over a running title; no GPU work, no cost per frame (one redraw a second); the counter in the black column covers nothing of the picture | A second DCN pipe while it is on; MPO on this board's kernel is not tested yet (board test below) |
| B | The cursor plane (`drmModeSetCursor`, ARGB8888 up to the cursor size) | Legacy, one call | The mouse's plane, not a system layer; native cursor is drawn per pipe and limited in size; the Home menu would still need A |
| C | Draw the digits into the title's buffer before each flip (a GPU pass, like the DCC decompress) | No plane | Changes the title's own frame (and its CRC); a pass every frame into a tiled, possibly compressed target; not how a system draws over a game |

## Concretely (A)

- `sdk/include/ariel/display.h` / `sdk/src/display.c`, placed displays only:
  - `int ariel_display_overlay(struct ariel_display *ds, unsigned w, unsigned h)`: after
    `ariel_display_place()`; finds the CRTC's `DRM_PLANE_TYPE_OVERLAY` plane and its properties
    (the same set as the primary's), makes two w x h ARGB8888 linear buffers (pitch 256-byte
    aligned) and their framebuffers. -1 when there is no overlay plane for the CRTC.
  - `uint32_t *ariel_display_overlay_back(struct ariel_display *ds)`: the CPU pointer of the
    buffer not on the screen, and its pitch, to draw into.
  - `void ariel_display_overlay_show(struct ariel_display *ds, bool on, int x, int y)`: the
    next commit (modeset or flip) shows the back buffer at (x, y) and makes it the front one,
    or turns the plane off (`FB_ID` 0, `CRTC_ID` 0).
  - `int ariel_display_overlay_commit(struct ariel_display *ds, int timeout_ms)`: an overlay-only
    commit for when no flip comes (a title stalled or loading), waiting for its event.
  - Unplaced displays and every caller that never asks for an overlay keep their commits byte
    for byte.
- `system/libs/videoout.c` and `ariel-run --fps`: the flip worker counts the flips shown on the
  screen in each second (flip events, the rate the player sees, not the title's submissions), and
  once a second redraws a 160 x 48 counter (`60 fps`, seven-segment digits in 5 x 7 cells scaled 4 times,
  light on a dark translucent box) in the left black column at (24, 24). With no flip in a
  second, the worker commits the overlay alone, so a stall shows `0 fps`. `run-a-play` turns it
  on.
- Board, the author's window, `tests/agc/scanout --overlay` (a new case in `tests/plans/agc-kms.tests`),
  CRTC CRC as the objective check: (1) the placed picture alone, the reference; (2) with the
  overlay on and **fully transparent** (alpha 0 everywhere): the CRC must equal the reference
  (the plane composes, it does not replace); (3) with the digits drawn: the CRC must differ (the
  control, the check sees the plane); (4) the overlay moved and redrawn on a flip: its event
  comes. Then `run-a-play` with the counter.
- `docs/PS5-ALIGNMENT.md`: the row "How the system draws over the game" gets Ariel's choice
  (a system plane) as a choice, not as the PS5's known model.

## To decide

1. **A** (a system overlay plane in the SDK display; the counter drawn on the CPU in the black
   column, updated once a second on the title's flips), B (the cursor plane) or C (drawn into the
   title's frame)?
2. Where the counter sits: **the left black column at (24, 24)** (covers nothing of the picture),
   or over the picture's top-left corner?
