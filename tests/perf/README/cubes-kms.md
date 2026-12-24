# Phase 4: the cubes on screen (cubes_kms)

Part of the Phase 4 measurements: [index](../README.md).

## The cubes on screen: a load demonstration (`cubes_kms`, 2026-11-16)

`tests/perf/cubes_kms.c` draws the scene of `cubes` (`cubes_scene.h`) into the two scanout buffers
(linear XRGB8888 as B8G8R8A8 color targets, as `tests/graphics/cube_kms`) with one D32 depth target, the
grid swinging 40 degrees either side of face-on, one swing every 1440 frames (`big_mvp_yaw()`, new
in `cubes_scene.h`; `big_mvp()` is that at the fixed yaw, so `cubes` and `tools/radv-compare/vkwork` draw what
they drew; the first version turned a whole circle, below), one frame in flight, flipped
on vblank. `--mode inst` (one draw of N, the default) or `draws` (N draws of one); N from 2 to
32,768. The clear color is Ariel's abyss ground (`DESIGN.md`).

What is judged, since the scene is too large for a per-pixel reference (check 1 of `cubes`):

- before the screen, on the CPU, at every 4th of the swing's 1440 poses: every vertex of every
  cube inside the view volume (`big_fit()`; the camera's radius bounds the grid at any yaw), and
  the grid's box at least 120 px (3 sample steps) wide and high on screen, so the samples land on
  it;
- frame 0 and the last frame: the same pose drawn in the other mode into the other scanout
  buffer, equal bit for bit, both showing cubes and the clear color (check 3 of `cubes`);
- every frame before its flip: a sample grid (every 40th pixel both ways, 64 x 27 at 2560x1080)
  shows cubes and the clear color;
- flips delivered and `drmModeGetCrtc` after the modeset, every 10 s and at the end.

Controls: `--control no-draw` (no cube in any frame's samples) and `--control skip1` (cube N/2
left out of the comparison's draws; both comparisons must differ). Offline (`make check`,
`--dry-run`): the swing fits at 4096, 16,384 and 32,768 cubes at 2560x1080 (smallest margins
0.0558, 0.0556 and 0.0557 of w; the grid at least 602, 606 and 604 px on screen), the edge-on pose
a whole turn reaches (yaw 90) is refused as too thin (20, 10 and 7 px: the control), and the
sample check reads a clear-only frame as no cube and a frame with no clear pixel as no clear.

The numbers are `frame_csv.h`'s (frame flip to flip from the flip event's vblank time, GPU top to
bottom, CPU record + submit; p50 / p99 / max) and the per-frame CSV. One frame in flight: the CPU
waits for the fence and samples before it flips, so a frame is the larger of the vblank period and
GPU + CPU. The clock is automatic: **seen, not judged**. The 85 C cutoff stops a run (exit 7).
What Phase 5 measured against RADV stands beside any number shown from it: per draw RADV pays
about 37 % less, per layer of fill Ariel is ahead (`tools/radv-compare/README.md`).

`ARIEL_FRAME_DUMP` (`tests/graphics/frame_dump.h`) writes the frame just checked, before its flip, in the
titles' format; `tools/ariel.py` downloads it and makes the PNG. A dumped frame flips late and
the output names it.

Plan: `tests/plans/perf-kms.tests` (the two controls, inst at 4096, 16,384 with three frames
written, 32,768, draws at 16,384).

**First run, the whole turn** (`20261116-115324-phase4-kms`, the author remote, FAIL 1 PASS 2
SKIP 3; no hang, the session restored): both controls passed (no-draw: no cube in 301 frames;
skip1: 41 and 62 px differ). `cubes-kms-4096` failed on the check, not on the image: frame 0 and
frame 1201 equal to the other mode bit for bit, but 14 of 1201 frames' samples saw no cube, at
poses 216..222 and 936..942, yaw 89..91 and 269..271. The grid is a flat sheet (z = 0,
`inst_grid_offset()`), so it was edge-on there, a strip narrower than the 40 px sample step (the
dry run now puts it at 20 px for 4096 cubes). The swing above replaces the turn. Seen, not judged
(clock auto): 60.0 flips per second at the mode's 59.978 Hz; GPU top to bottom p50 750 us at 4096
cubes and 830 us at 16,384 (the controls' run); CPU record + submit p50 76-78 us; edge at most
46 C.

**With the swing** (`20261116-115850-phase4-kms`, the author remote, **PASS 6/6**, no hang): the
controls seen (no-draw: no cube in 301 frames; skip1: 24 and 46 px differ); in every other run
frame 0 and the last frame equal to the other mode bit for bit and the sample check right on
every frame (1201, 1160, 1201, 1201). Three frames of 16,384 cubes written (5, 10 and 15 s,
PNGs in `private/frames/20261116-115850-phase4-kms/`); those three flipped late by design (frame
max 250 ms, 57.9 flips per second in that run). Seen, not judged (clock auto), p50:

| Run | GPU top to bottom | CPU record + submit | Flips per second |
|---|---|---|---|
| no draw (fills and state only), 16,384 | 716.4 us | 78.1 us | 58.8 |
| inst 4096 | 749.1 us | 78.6 us | 59.9 |
| inst 16,384 | 830.2 us | 77.4 us | 57.9 (3 frames dumped) |
| inst 32,768 | 940.6 us | 78.8 us | 59.9 |
| draws 16,384 | 1088.9 us | 983.5 us | 60.0 |

Against the no-draw frame the cubes cost 33, 114 and 224 us (about 6.8 ns a cube at 32,768);
16,384 draws of one cost 259 us more GPU time than one draw of 16,384 (about 16 ns a draw) and
906 us more CPU time (about 55 ns a draw to record). These are top-to-bottom times with one frame
in flight at 2560x1080, not `cubes`' bottom-to-bottom period: not comparable with Phase 5's per
draw numbers. Every run held the mode's 60 Hz: the load fits well inside a frame.
