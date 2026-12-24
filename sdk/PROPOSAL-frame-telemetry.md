# Proposal: frame telemetry: the rate, the frame times and the pacing of a running title, and the system's HUD (2026-11-17)

Status: **approved 2026-11-17** (the author: "Vamos prosseguir com as recomendações. Sobre o HUD
como estamos em modo desenvolvimento, ele virá ativo por padrão. Prossiga."): the recommended
options 1A, 2A, 3A, 4A, **with the author's change to 5: the HUD on by default** (development
builds). **Step 1 done 2026-11-17** (`system/libs/frame_ring.h`, the flip worker's records in
`system/libs/videoout.c`, the `--fps` counter and the run summary's "frame pacing" line computed
from them; `system/test_videoout`: 41 flips on the fake display with pictures held 3 vblanks at
events 10, 20, 30, 40, all seen; the control timed by the CPU's clock fails 9 of its 13 checks;
the ring's order across its wrap; not run on the board yet). **Step 2 done 2026-11-17 (CPU)**:
the ring in a memfd (`ARIEL_PERF_FD`, or `ariel-run`'s own for `--perf-csv` / `--fps`; the ring
starts with a magic and its size, written by the title's process before its first record),
`--perf-csv FILE` drained every 200 ms with lost records counted, the CSV checked by
`system/perf_csv_check.sh`; `test_videoout` reads the records from another process (control: a
private mapping is not seen); the headless board case `run-a-perf` is in
`tests/plans/system.tests`, not run yet. The launcher's memfd comes with step 4 (its reader). The
steps are at the end. Companion proposal, the same day:
`sdk/PROPOSAL-home-menu-over-title.md` (who owns the overlay plane, the menu that turns the HUD on
and off).

**Amended 2026-11-17, MangoHud's patterns** (the author: "Vamos seguir com as recomendações e os
padrões do MangoHud", after `20261117-195319-shell-kms`, where the HUD drawn on the CPU took 7.7
to 25 ms a picture, starved at `SCHED_IDLE` under title B, redrew only on a new picture and read
5 s windows): level 1's FPS is sampled every 500 ms (MangoHud's `fps_sampling_period` default:
`src/overlay.cpp` `update_hud_info`, frames since the last sample over the time elapsed), the last
whole period of the clock; level 2's p50 / p99 / max and 1% low are over the last 200 pictures
(MangoHud's frame time history, from which it takes min / max); the graph keeps its 232 points. The
drawing: the panel kept, the rest blended in 8 bits (`shell/launcher/hud_draw.h` `hud_draw8`,
0.60 ms against 7.77 ms on the test CPU); redrawn on every picture and every 100 ms with none
(mangoapp waits 100 ms for a frame message: `src/app/main.cpp`), from the title's first frame, by a
thread at nice 10 (below the title, not starved). Sources read 2026-11-17 (MangoHud master).

**Amended again 2026-11-17, finished pictures only** (the author, after `20261117-204955-shell-kms`:
the probe's clock under the HUD never stopped, but "uma barra alta aguarda o frame terminar e depois
é reposicionada na linha do tempo... aplique a mesma UI do MangoHUD"; that run: no gap between two
HUD draws reached 150 ms, every freeze seen was a title picture held). MangoHud writes one frame
time per present, the time since the previous present, and nothing for a frame in progress
(`src/overlay.cpp` `update_hud_info` / `update_hud_info_with_frametime`; the graph plots that ring
oldest first, `src/hud_elements.cpp` `frame_timing`). So the pending bar and the stall state (FPS
and the time stalled in coral, growing) are gone: a picture becomes a bar when the next one is
shown, and every value is taken at the last picture shown, not at the HUD's clock. A stall leaves
the HUD as it was; the long picture then enters the graph whole. This replaces "a stall reads 0
fps and a growing bar" below.

**Amended a third time 2026-11-17, the stall shown as it happens and the graph's scale** (the
author, after `20261117-223148-shell-kms`: "o nosso HUD engasga junto com o jogo", and on the
graph: "ele não teve um simples pico, teve uma nova plataforma. O MangoHud e o RTSS escalam o
gráfico para maior precisão"; "Vamos seguir a recomendação"). The probe showed the cause: with
finished pictures only the HUD's picture stayed byte for byte the same for exactly each of B's
stalls (0.55 s at 17.10 s, the title picture held 550.2 ms at 17.10 s), while the HUD thread drew
every vblank period (gaps <= 21 ms, 0 records skipped). MangoHud behaves the same by construction
and cannot do otherwise: its overlay is drawn inside the title's `vkQueuePresentKHR`
(`src/vulkan.cpp` `overlay_QueuePresentKHR`, the present waiting on the overlay's semaphore), and
mangoapp, with a loop of its own, redraws only on a frame message (`src/app/main.cpp`: `wait_for`
100 ms, then `continue`); on a PC stalls of 150 to 550 ms are rare, in B's loading there are
twenty in four seconds. This HUD has its own thread, clock and plane, so: while the title is on
time nothing changes (as before); once the picture on the screen is late (on it longer than the
recent median of vblanks held plus half a period: 25 ms at 60 Hz and median 1, past the vblank
at which it was due, never tripped by a draw inside an on-time frame), the head row's time
counts its time on the screen so far, the FPS is sampled at the HUD's clock, and the graph ends
in a live sample of that time; when the next picture comes the sample is finished at the very
value the live one had reached (next shown minus own shown), so the line slides one sample and
nothing jumps. The graph's scale: 0 to the largest sample, never under 50 ms. MangoHud's default
is fixed 0..50 ms with longer times drawn at 49.9 (`src/hud_elements.cpp` `frame_timing`:
`max_time = 50.0`, `TransformForward_Custom`), which drew B's loading as a flat line at the top,
the plateau; its `dynamic_frame_timing` option (not the default) puts the axis at
`min_frametime..max_frametime`, whose top is taken here with the default's 50 ms as the floor.
RTSS is closed; its graph's scale is not cited. Deviation chosen on purpose: the live sample and
the growing scale, which MangoHud has not. `shell/hud_test`: the title on time still between two
pictures; late past 25.000 ms and not at it; the stall at 1.5 s as 0 fps, head time 1.5 s, live
sample at the top; the finished sample 1 us from the live one; two long samples on different
rows; controls: live at all times (moves between on-time pictures), never live (the stall leaves
the model), the fixed scale (the two long samples on one row).

## Why

The author asked for a tool that shows how Ariel performs while a title runs: the frame rate, the
frame time and a frame pacing graph, measured precisely. What exists is the `ariel-run --fps`
counter (`sdk/PROPOSAL-overlay-plane.md` A): the flips shown in each second, drawn by the title's
own process on the overlay plane. Three things keep it from being that tool:

1. **Its clock is the CPU's, not the screen's.** A flip counts as shown at `mono_ns()` after
   `display_flip()` returns (`system/libs/videoout.c:1466`): the wait for the event plus the flip
   worker's wake-up. The kernel's event carries the vblank's own time stamp and the CRTC's vblank
   count, and the SDK already hands both over (`struct ariel_flip_event`,
   `sdk/include/ariel/display.h:95-101`, `sdk/src/display.c:406-428`); videoout does not use them.
2. **One number a second.** No frame time, no percentile, no count of vblanks a frame held the
   screen, so uneven pacing (a 30 fps title showing frames for 1, 3, 1, 3 vblanks) reads as a
   steady 30.
3. **Not under the launcher.** The lease holds the CRTC's primary and cursor planes only
   (`shell/launcher/launcher.c:31`), so a title started from the launcher runs without a counter
   (`TODO/part3-title-h-runs.md`, "No frame-rate counter"; the author 2026-11-10: "the counter in every title").

## Facts

| Fact | Level, source |
|---|---|
| A flip event's time stamp is the vblank's: `drm_crtc_send_vblank_event()` stamps the event with the vblank time, which with a driver's high-precision query is the scanout position converted to time and subtracted from the query's raw time, "vblank_time timestamp for end of vblank"; the query also returns an upper bound of its own error | 1, linux `drivers/gpu/drm/drm_vblank.c:795-812` (`drm_crtc_vblank_helper_get_vblank_timestamp_internal()`), `:1048-1071` (`send_vblank_event()`), master read 2026-11-17 |
| The event's `sequence` is the CRTC's vblank count at the flip; `tv_sec` / `tv_usec` are `CLOCK_MONOTONIC` (the SDK converts them to `vblank_ns`) | 1, linux `drm_vblank.c:1057-1066`; `sdk/src/display.c:416-421` |
| The SDK's flip event already carries `sequence`, `vblank_ns` and `received_ns`, and a callback (`ds->on_flip`) hands each event to its owner; nothing in `system/` or `shell/` sets it | 1, `sdk/include/ariel/display.h:95-103`, `:150`; grep of `on_flip`, 2026-11-17 |
| The title's submission time of each flip is already kept (`f.submitted_ns`, the vblank grid `grid0_ns` / `period_ns`, a history of submitted / shown vblanks) | 1, `system/libs/videoout.c:660-672`, `:1429-1433`, `:1503-1510` |
| The SDK writes GPU time stamps in a command buffer, RADV's words (`ariel_cmd_write_timestamp()`, top and bottom of pipe), proven on the board | 1, `docs/PS5-ALIGNMENT.md` row "`ariel_cmd_write_timestamp()`" (`20261106-102423-phase4-ts`) |
| The Phase 4 per-frame CSV and its p50 / p99 / max summary, with its percentile rule | 1, `tests/perf/frame_csv.h` |
| The GPU clock is not readable on this board (no sensor gives it) and the governor moves it between 1000 and 2000 MHz; temperature and power are readable (hwmon) | 1, `docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock"; `sdk/PROPOSAL-telemetry.md` |
| The PS5 shows no frame-rate counter to the player; developers read the rate from their tools | level 3, common knowledge, no primary source (`sdk/PROPOSAL-overlay-plane.md`). The HUD is Ariel's development aid, not a PS5 feature |
| With `--fps` on the screen directly, title B stopped about 1 s after its first flip (a buffer that did not leave the screen), not diagnosed; suspect: the first commit carrying the overlay beside B's scaled 3840x2160 primary | 1, `TODO/part3-title-h-runs.md` "No frame-rate counter" (`20261110-203213-system-kms`) |

## Options

### 1. The clock of a frame

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | Every number from the kernel's flip event: the frame's start on the screen is its `vblank_ns`, how long it held the screen is the next frame's `vblank_ns` minus its own, and how many refreshes that was is the `sequence` difference | The screen's own clock, the error bound the kernel's (scanout position, not a thread's wake-up); the vblank count makes pacing exact in refreshes, independent of the time stamp's jitter | None found; headless runs have no event (their flips go on the vblank grid, so the grid's time stands in, marked as such) |
| B | Keep `mono_ns()` after the flip returns | No change | The flip worker's wake-up inside every number |

### 2. Where the records go

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | One record per flip in a ring in **shared memory** (a `memfd` the launcher makes and passes to the title like `ARIEL_END_FD`, `sdk/PROPOSAL-title-end-notice.md`): the title's flip worker writes, the system process reads; the same ring written to a CSV with `--perf-csv FILE` | The title's process measures (only it sees its submissions and its events), the system draws (the companion proposal); a lock-free single-writer ring costs one store per flip; the CSV gives objective checks (rule 7) | A new channel between the processes (one fd, one env variable) |
| B | The title's process computes and draws everything itself, as `--fps` does | No channel | Only one overlay plane exists: the menu over the title needs it too (companion proposal), so the drawing has to be the system's anyway |

### 3. What the HUD shows

| | Model |
|---|---|
| **A** (recommended) | Three levels, chosen in the Home menu: **FPS** (frames shown in the last 1 s; amended above: sampled every 500 ms); **FPS + frame time** (the last frame's screen time, and p50 / p99 / max and the 1% low over the last 5 s; amended above: the last 200 pictures); **graph** (one bar per frame for the last ~240 frames, its height the screen time, its colour the number of vblanks it held, lines at 1, 2 and 3 vblanks of the current mode; a second trace with the title's own frame time, submission to submission). Plus, in the graph level: vblanks missed in the window and the latency from submission to screen (p50) |

### 4. GPU time per frame

| | Model |
|---|---|
| **A** (recommended) | Later, a step of its own: the system writes a time stamp before and after each title submission on its own ring (`ariel_cmd_write_timestamp()`), the difference into the same record. Not in the first steps: the screen and submission times answer "how does it run", the GPU time answers "why", and its insertion touches the submission path (`system/libs/agc_*`), which needs its own check against the submissions' words |

### 5. Default

The author's change: **on by default** while Ariel is in development (level FPS + frame time); the
Home menu turns it off. The recommended option (off by default, as the PS5 shows nothing) is the
setting for a release build.

## Concretely

- **The record** (`system/libs/frame_ring.h`, header-only so the launcher reads it with no runtime):
  `{ seq_of_record, flip_arg, submitted_ns, vblank_ns, vblank_seq, vblanks_held, flags }`, 64 bytes,
  a ring of 1024 records with a write counter (single writer, readers copy and check the counter
  around the copy). `flags`: on the screen / on the vblank clock (headless or away), the same
  buffer shown again.
- **The writer** (`system/libs/videoout.c`): the flip worker sets `g_ds.on_flip` and takes
  `vblank_ns` / `sequence` from the event of each flip it shows; the `--fps` counter and the
  run's summary are computed from the records (same numbers as the HUD), and the summary gains
  p50 / p99 / max screen time, the 1% low, missed vblanks and submission-to-screen latency.
- **The channel**: `ARIEL_PERF_FD` (the launcher's `memfd`, mapped by both); `ariel-run` alone
  makes its own when `--perf-csv` or `--fps` asks for it.
- **The CSV**: one row per record, `tests/perf/frame_csv.h`'s columns where they mean the same
  (`flip_ns` = `vblank_ns`), plus `vblank_seq` and `vblanks_held` (as built: also `flags`, `index`
  and `flip_arg`; `cpu_begin_ns` and the GPU columns empty, `ARIEL_FRAME_CSV_HEADER`).
- **The HUD**: drawn by the system process on the overlay plane (the companion proposal), from the
  ring, at most once per title flip and at least once a second (a stall reads 0 fps and a growing
  bar).

## Checks (each with a control that proves it sees the defect, rule 5)

- CPU, `system/test_videoout` (fake display): records from scripted events; the control injects a
  frame held 3 vblanks every 10 frames and the summary and ring must report exactly those; a copy
  that times with `mono_ns()` instead of the event must fail the jitter check.
- Board, gfx-ok: `cubes_kms`-like workload headless writes the CSV; with flip rate 1 (30 fps)
  every record holds 2 vblanks.
- Board, the author's window: the same at 60 and 30 fps on the screen; the screen time's spread
  must stay within the kernel's reported error bound (the tolerance comes from that bound, measured,
  not assumed); HUD on vs off: the same distribution and no new `EBUSY` in `flip_ebusy` (the HUD
  must not change what it measures).
- Comparisons between runs only with the clock locked (1000 MHz, `tools/remote/ariel-clock.sh`):
  the governor moves the clock 2x and nothing reads it.

## Steps (one per session)

1. The record and the writer in the flip worker, from the event (CPU test + control). Offline.
2. The ring in shared memory, `--perf-csv`, the new summary. CPU + headless (`gfx-ok`).
3. Board probe with the author (with the companion proposal's): the launcher's overlay commits
   beside a lessee's flips, and B's stall with the overlay.
4. The HUD drawn by the launcher from the ring. **The model done 2026-11-17 (CPU):**
   `shell/launcher/hud.h`, what each level shows from a copy of the records at a time `now`:
   every value at the last picture shown while the title is on time, the late picture live
   (the three amendments above, the last one the same evening); the bars' vblanks come from the
   flip events, not from a time over the period; `shell/hud_test` against a scripted title,
   controls seen (the bars timed by the submissions, live at all times, never live). **The
   drawing done 2026-11-17 (CPU):** `shell/launcher/hud_draw.h`, MangoHud's structure in
   Ariel's palette (`DESIGN.md` "Performance HUD"), the graph MangoHud's line on the growing
   scale; drawn in place on the probe's plane by a thread at nice 10 on the system's CPUs
   (`docs/BOARD-FACTS/input-and-display.md`). 2026-11-18, after a second impeccable critique: the HUD's own
   desk-scale type (`shell/font/hud.afn`), the panel 448 x 300, colour only in the late state
   (`hud-held-3`), the graph's 200 samples one window with level 2. 2026-11-18, the launcher's
   own HUD (CPU, not on the board yet): `shell/launcher/hud_live.h`, the launcher always placed
   with its overlay on through each title, the memfd's status page carrying the level (point 5's
   default, FPS + frame time; `--hud`), no commit while the title runs. Left: the level from the
   Home menu (M3).
5. Later: GPU time per frame (option 4).

## To decide

All decided (above). Open details, settled in their step and recorded here: the HUD's exact
position and size (the left black column of the 2560x1080 mode holds 320 px; the graph level may
need the picture's corner), and whether the HUD level is kept across sessions (a launcher setting).
