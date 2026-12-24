# Proposal: GPU time per frame: how long the GPU worked on each picture of a running title (2026-11-18)

Status: **approved 2026-11-18** (the author: "Vamos seguir com as recomendações então"): 1A, 2A,
3A, compute queues out (point 4), with the amendment below. **Step 1 done 2026-11-18 (CPU)**:
the stamps (`agc_submit_gpu.c` `stamp_ib`, `stamp`; in each mark and gate IB) and the split
(`agc_submit.c` `ariel_agc_split_*`, incremental, so the frame is closed at its flip's mark, before
the flip goes to videoout, as step 2 needs); the run summary's "the title's work per frame" line;
`test_agc_submit` 301 checks (the split fed numbers, the worker with scripted stamps; controls: the
wall span, the pass not subtracted); `test_submit` (board, gfx-ok) gains the stamps' checks, not run
yet. **Step 2 done 2026-11-18 (CPU)**: the worker's flip carries the frame closed at its mark
(`ariel_videoout_submit_flip_gpu`, sceVideoOutSubmitFlip's checks and queue); a buffer's end keeps
its time for a CPU flip (`struct agc_split` `done_ns`), which takes it at submission through the
source the worker sets (`ariel_videoout_gpu_source`), flagged `ARIEL_FR_GPU_CPUFLIP`; the record's
`pad[2]` is `gpu_ns`, `gpu_extra_ns`, `gpu_flags`, `reserved` (64 bytes kept; the values uint32 ns,
saturated); the CSV gains `gpu_ns,gpu_extra_ns` (13 columns, `perf_csv_check.sh`);
`ariel_frame_stats` gains `gpu_*` (p50 / p99 / max, extra p50) and the run summary a line;
`hud.h`'s model the same over level 2's window, the picture on the screen's and each bar's.
Checks: `test_agc_submit` 307 (each flip carries its frame; a CPU flip takes the finished buffers,
the running one goes to the next frame; control: a buffer's end not kept), `test_videoout` 331
(each value in its own record and CSV row; control: handed to the next record), `hud_test`
(control: the next picture's time on a bar). Not in the CSV: `ARIEL_FR_GPU_CPUFLIP` (in the
record and the summary only). Step 3 prepared 2026-11-18: `perf_csv_check.sh --gpu` (at least one
row with a GPU time; p50 / max; the rows above the time since the previous counted row, printed, not
judged) in `run-a-perf`; checked in `make check` on `test_videoout`'s GPU rows, control: the pacing
CSV with none. **Step 3 done 2026-11-18 on the board** (`20261118-182558-system`,
`20261118-191431-system`, `docs/BOARD-FACTS/community-and-milestones.md`): the gate's empty wait left out on the real GPU
(busy 7.8 us, wall 49.9 ms); title A's GPU time per frame p50 1.478 ms, max 1.580, every flip in
its buffers known; the extra p50 33.2 us. Left: the HUD's drawing (the UI track). The words are `ariel_cmd_write_timestamp()`'s, already checked against RADV
(`tests/perf/ts_ib_test.c`): nothing new is emitted. Option 4 of
`sdk/PROPOSAL-frame-telemetry.md` ("Later, a step of its own"), the last "Later" item of `TODO/now.md`
T3 besides Home with the title open.

**Amended 2026-11-18, before approval: what MangoHud and the Mesa overlay do** (sources read
2026-11-18: MangoHud master, mesa main `src/vulkan/overlay-layer/overlay.cpp`). MangoHud measures
no GPU time per frame: its AMD "GPU" row is a load percent from `gpu_metrics`
`average_gfx_activity` (`src/amdgpu.cpp:64`, `:110`), with `gpu_busy_percent` as the fallback
(`:540`), option 1C. Its ancestor, the Mesa overlay layer's `gpu_timing`, writes a **bottom of
pipe** stamp at the start and at the end of every command buffer (`overlay.cpp:2314`, `:2332`)
and adds the differences up per present (`:1984`): the family of 1A, gaps between buffers out.
Taken from it: the stamp at a buffer's start is **bottom of pipe**, not top (it is written once
the earlier work on the ring is done, so the Steam session's work still in the pipe on the dev
board is not counted as the title's); top of pipe stays only after a gate. Not taken: the Mesa
overlay waits for a fence inside the present to read its results (`:1950-1954`), holding the
title; here the worker reads the stamps after the marks it already waits for. A GPU load row from
`gpu_metrics` (MangoHud's) is left for a board read first: this board's `gpu_metrics` clock and
power fields are not valid (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock"), `average_gfx_activity` was never
read.

## Why

The frame telemetry answers "how does the title run": when each picture reached the screen, how
many vblanks it held, when the title submitted it. It does not answer "why": a picture held 3
vblanks may be a GPU that worked 45 ms on it, or a GPU that worked 8 ms and waited for the CPU.
The records already have the columns (`ARIEL_FRAME_CSV_HEADER`'s `gpu_begin_ns` / `gpu_end_ns`,
empty, `system/libs/frame_ring.h:220-221`) and 16 spare bytes (`pad[2]`, `frame_ring.h:57`).

## Facts

| Fact | Level, source |
|---|---|
| One worker thread takes the title's graphics buffers in order and makes each ONE amdgpu submission: the system's preamble IB, the title's runs, after each cut a system IB (a mark: end-of-pipe release writing a label; or a gate: a CP wait for a label the CPU writes); it waits for the submission's fence before the next buffer | 1, `system/libs/agc_submit.c:24-41` (header), `run_job()` `:1416-1535` (`g->submit` `:1455`, `g->wait` `:1518`) |
| So the title's graphics work never overlaps itself across buffers: buffer n+1 is submitted after buffer n's fence | 1, same, `:1518` before the function returns |
| A flip in a title's buffer is a cut: the worker submits it (`sceVideoOutSubmitFlip`) once the mark after the work before it is reached | 1, `agc_submit.c:1508-1511` |
| The system already times a part of each frame on the GPU this way: the DCC decompress pass's IB writes a top-of-pipe stamp, flushes, a second one, draws, a bottom-of-pipe stamp; the worker reads them after the flip's mark (`decompress_time`, `span_add(&g_dec_pass ...)`) | 1, `system/libs/agc_submit_gpu.c:379-455` (stamps `:408`, `:410`, `:429`); `agc_submit.c:1497-1507`; on the board: 25.9 us headless, 36.5 us on the screen (`docs/MINI-SYSTEM.md`, `20261108-121132-system`, `20261108-131556-system-kms`) |
| The two stamps are RADV's `vkCmdWriteTimestamp2` words: top of pipe (COPY_DATA of the counter when the CP reaches it) and bottom of pipe (RELEASE_MEM BOTTOM_OF_PIPE_TS, written after all earlier work left the pipe), no flush added | 1, `sdk/include/ariel/cmdbuf.h:147-175` (mesa 26.2.6 `radv_query.c` `radv_write_timestamp()`), checked on the drm-shim (`tests/perf/ts_ib_test.c`) and on the board (`20261106-102423-phase4-ts`) |
| The counter runs at 100 MHz (10 ns), 64 valid bits, whatever the shader clock | 1, `docs/BOARD-FACTS/machine-and-clock.md`, "The machine" table, Vulkan row (`20261106-132404-phase5-alu`) |
| The shader clock is not readable and the governor moves it between 1000 and 2000 MHz | 1, `docs/BOARD-FACTS/machine-and-clock.md` "GPU clock"; `sdk/PROPOSAL-telemetry.md` |
| On the dev board the Steam session renders on the same gfx ring; between two Ariel submissions its work can run, inside one submission it cannot (one job) | 1, `docs/PS5-ALIGNMENT.md:332` (`20261106-115538-phase4-cubes-floor`); the kernel schedules jobs, not IBs |
| A title's compute queues are amdgpu contexts of their own on the compute ring, in parallel with the graphics ring | 1, `agc_submit_gpu.c:461-500` (`sdk/PROPOSAL-compute-queue/proposal.md` 1B) |
| On the console, a title's GPU markers (`sceAgcDcbPopMarker`) are thread-trace user-data writes (SQ_THREAD_TRACE_USERDATA_2), the port a capture tool reads, as RADV's RGP markers: the GPU's timeline is taken by the system's tool from outside the title's work | words: 1, `research/libSceAgc-spec/packet-writers.md`, "sceAgcDcbPushMarker, sceAgcDcbPopMarker" (prosper `agcbuild_DcbPopMarker`); "the tool is the system's, reading a trace": level 3, inferred from the port, no PS5 tool source |
| The PS5 shows the player no GPU time; developers read it in their tools | level 3, as the frame-rate counter (`sdk/PROPOSAL-frame-telemetry.md`, Facts). This is Ariel's development aid |

## Options

### 1. What "the GPU time of a frame" is

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The GPU's busy time, split at the flips.** The system's own IBs stamp the title's graphics work: bottom of pipe when a buffer starts (amended above), bottom of pipe at each cut and at the buffer's end, and around each gate (bottom of pipe before it, top of pipe after it). Frame k's time is the busy time from frame k-1's flip mark to frame k's: the time the ring held the title's work, without the gaps between buffers and without a gate's wait while the pipe was empty (`max(0, top after - bottom before)`) | The frames' times add up to the GPU's busy time, nothing counted twice (the next frame's work that overlaps the end of this one counts from this one's mark on, the usual split); the title's words are not touched; all stamps in the system's IBs, as the decompress pass already does | A frame boundary inside the pipe is the mark's end-of-pipe point, not when the next frame's first draw started (overlap of a few us at most, the drain at a mark) |
| B | The wall span: first stamp after the previous flip to this flip's mark | Two stamps a frame | Counts the gates' waits and the gaps between buffers (waiting for the CPU) as GPU time: it would read 33 ms for a 30 fps title that works 8 ms, the question it should answer |
| C | Utilisation from the kernel (`gpu_busy_percent`, `fdinfo` `drm-engine-gfx`) | No command words | A percent per sampling window, not per frame; counts every process on the ring (the Steam session above) |

### 2. What else is in the number

| | Model |
|---|---|
| **A** (recommended) | Two numbers per frame: the **title's** time (its runs, with the system's preamble and marks, which a console's driver also adds in its own form) and the **system's extra** time, the DCC decompress pass, which the PS5 does not need (its display reads the compressed buffer, level 3: `docs/PS5-ALIGNMENT.md:326`); the pass is already stamped (above) and is subtracted from the busy time it lies in. The compute queues: not in the first step (their work runs beside the frame's, no split by flips is defined); their busy time per buffer stays in the run summary, a column later if a title needs it |
| B | One number with the pass inside | Mixes Ariel's cost with the title's |

### 3. A flip the title makes from the CPU (`sceVideoOutSubmitFlip` called directly, not in a buffer)

| | Model |
|---|---|
| **A** (recommended) | The busy time of the buffers whose fences were reached since the port's previous flip is taken at the flip's submission, flagged `ARIEL_FR_GPU_CPUFLIP` (work still on the GPU at that moment goes to the next frame). Title A flips in its buffers (it imports `sceAgcDcbSetFlip`, `research/A-report.md:55`); how often titles flip from the CPU is not counted, so this path is kept and flagged |
| B | No GPU time for CPU flips | A title that flips from the CPU reads empty |

## Concretely

- **The stamps** (`agc_submit_gpu.c`): one stamp area per worker submission in the labels heap
  (`g_labels`, GTT readback, as the decompress words); the start stamp an IB of its own before the
  preamble (bottom of pipe, amended above); the mark IB gains a bottom-of-pipe stamp
  before its signal; the gate IB a bottom-of-pipe stamp before the wait and a top-of-pipe stamp
  after `PFP_SYNC_ME`; an end IB with a bottom-of-pipe stamp before the fence. `agc_gpu_ops` gains
  (as built) `stamp_ib(end)` and `stamp(slot)` (`AGC_STAMP_*`, ns of the GPU counter, 0 unwritten). Every stamp area zeroed when its IB is made; a missing
  stamp makes the frame's time unknown (0, counted in the summary), never a guess.
- **The split** (`agc_submit.c` `run_job`): after each mark the worker adds the busy segment to
  the port's open frame; at a flip cut it closes the frame (title time, extra time) and hands it
  with the flip (`sceVideoOutSubmitFlip`'s internal path carries the two values; the flip worker
  stores them in the record it writes for that flip). As built: the split is incremental
  (`ariel_agc_split_start` / `_gate` / `_mark` / `_end` on a `struct agc_split` carried across
  buffers), taken as each mark's label arrives (the gates' and the start's stamps before it are in
  memory by then: the end-of-pipe releases retire in order, the top-of-pipe copy is confirmed), so
  the CPU test feeds it numbers and the frame is closed before its flip is submitted.
- **The record** (`frame_ring.h`): `pad[2]` becomes `uint32_t gpu_ns, gpu_extra_ns; uint32_t
  gpu_flags; uint32_t reserved;` (64 bytes kept; 4.29 s fits a stalled frame of a loading title's
  2 s cut limit); `ARIEL_FR_GPU` (known), `ARIEL_FR_GPU_CPUFLIP`. CSV: `gpu_begin_ns` stays empty
  (no common clock with `CLOCK_MONOTONIC` without a calibration, not needed for the question),
  two columns appended, `gpu_ns,gpu_extra_ns`.
- **The summary and the HUD's model**: the run summary gains GPU time p50 / p99 / max over the
  frames with `ARIEL_FR_GPU`; `shell/launcher/hud.h` gains the same over its 200-picture window
  (data only). **The drawing is the UI track's** (a note for `next_prompt-ui.md`: where the GPU
  time goes in the HUD, e.g. a second trace of the graph at level 3, as MangoHud's `gpu_time`
  row); this track ships the model and its test.

## Checks (each with a control that proves it sees the defect, rule 5)

- CPU, `system/test_agc_submit` (fake GPU ops with scripted stamps): a buffer with two flips and a
  gate: the two frames' times exactly the scripted busy segments; the gate's empty-pipe wait out,
  an overlapping one counted once; the decompress pass in the extra number only; a missing stamp
  gives "unknown", not 0 ms. Controls: the wall span (option B) must fail the gate case; a split
  that ignores the pass must fail the extra check.
- CPU, `system/test_videoout`: the values given with a flip land in that flip's record and CSV row
  (control: handed to the next flip's record is seen).
- CPU, the drm-shim: the new IBs' words equal RADV's timestamp words (`tests/perf/ts_ib_test.c`'s
  references), so nothing new is emitted.
- Board, gfx-ok (headless, `run-a-perf`): title A's GPU time per frame below its frame time on
  every known frame; the sum of a buffer's frames equal to its stamped busy time within 10 ns per
  segment (one counter tick); the decompress extra within the known 25.9 us range. Comparisons
  between runs only with the clock locked (1000 MHz).

## Steps (one per session)

1. The stamps and the split (`agc_submit_gpu.c`, `agc_submit.c`), `test_agc_submit` + controls,
   the drm-shim words. CPU.
2. The record, the CSV columns, the summary, `hud.h`'s model; `test_videoout`, `hud_test`. CPU.
3. Board, headless (`run-a-perf`, gfx-ok), then the note to the UI track for the drawing.

## To decide

1. The definition: 1A (busy time split at the flips) or B (wall span)?
2. The decompress pass apart (2A) or inside (2B)?
3. CPU flips: 3A (taken at the flip, flagged) or B (none)?
4. Compute queues left out of the per-frame number in this proposal (their own column only when a
   title needs it)?
