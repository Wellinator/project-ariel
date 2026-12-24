# Phase 4: the workloads (cubes, overdraw, compute), locked numbers, audio under load

Part of the Phase 4 measurements: [index](../README.md).

## The first workload: thousands of instanced cubes, the cost of a draw call (2026-11-06)

`cubes` (`cubes.c`) draws N copies of the cube (the blobs of `inst_test`) on a ceil(sqrt N) grid,
one fixed pose, the whole grid on screen, two ways and in the same order: `inst` is ONE draw
(`ariel_cmd_set_num_instances(N)`), `draws` is N draws of one instance (`set_num_instances(1)`
once, then `ariel_cmd_set_start_instance(i)` and `ariel_cmd_draw_index()` per cube). The
draw-call cost is the difference, per cube. One SDK draw is 15 dwords today: the start instance
(SET_SH_REG, 3), `VGT_PRIMITIVE_TYPE` (3) and `VGT_GS_OUT_PRIM_TYPE` (a context register, 3),
both written before every draw whether they changed or not (RADV writes them only on a change),
and `DRAW_INDEX_2` (6). That redundancy is part of what `draws` measures.

**The reference for thousands of cubes (decided here).** `inst_ref.h` judges at most 21
instances (`struct pxref`'s 8-bit triangle id) and loops over every triangle per pixel, so it is
not stretched to thousands. Instead every case judges three things before it times anything:

1. the small grid (16 cubes, `inst_test`'s camera, 2 poses) per pixel against `inst_ref.h`, in
   BOTH modes: this judges the per-draw start instance path too;
2. the large grid on the CPU: every vertex of every cube inside the view volume, margin printed
   (`make check` for N = 256 .. 16,384; control: the camera at half distance must fail);
3. the large grid on the GPU: the one-draw and the N-draw images equal bit for bit (the same
   triangles in the same order give the same depth results), with cubes and the clear color on
   screen. Control `skip1`: cube N/2 left out of the N draws must make them differ.

Not judged for the large grid: the pixels against a reference (only the two modes against each
other, and 1 for the same pipeline at 16 cubes).

Then F frames (300 in the plans), two in flight, the pose's UBO written once: `cpu_begin` after
`ariel_ring_begin()`, `cpu_submit` after the submit, `ariel_cmd_write_timestamp()` TOP first and
BOTTOM last in the IB; the frame CSV (`frame_csv.h`) and the telemetry CSV (`telemetry.h`, 10 Hz)
in `$ARIEL_TESTS_DIR`; the 85 C cutoff polled every frame (exit 7).

**The GPU number is the period, bottom to bottom.** On the board the CP reached frame k+1's top
before frame k's bottom in 286-290 of 299 frame pairs of the one-draw cases, so top to bottom
(`frame_csv.h`'s "gpu") overstates them; `cubes` prints `[gpu period]` with that count.

### On the board, clock auto (`20261106-113452-phase4-cubes`, PASS 10/10): numbers NOT judged

| N | period p50, one draw | period p50, N draws | + per draw | CPU p50, one draw / N draws |
|---|---|---|---|---|
| 256 | 170.3 us | 178.5 us | 32.0 ns | 11.2 / 11.3 us |
| 1024 | 170.2 us | 212.5 us | 41.3 ns | 11.3 / 27.3 us |
| 4096 | 170.6 us (170.6 again last) | 348.2 us | 43.4 ns | 7.8 / 76.9 us |
| 16,384 | 170.9 us | 449.4 us | 17.0 ns | 7.3 / 277.1 us |

Every check passed: the small grid exact in both modes (598,828 and 598,932 judged px per pose),
the large grids' images equal (101,171 .. 111,966 px of cubes), `skip1` seen (48 px differ), 0
frames with bad timestamps, edge at most 55 C, no kernel message. `20261106-113744-phase4-cubes`
repeated the 4096 pair: 170.7 / 348.1 us.

What it shows, and what it does not:
- the one-draw frame is about 170 us at every N: a fixed cost (probably the 2.4 MB CP DMA color
  fill and the depth clear; not isolated) hides even 196,608 triangles;
- CPU recording costs 15.7-17.8 ns per draw at N >= 1024 (not tied to the GPU clock);
- the per-draw GPU cost is not comparable across N: the auto clock changed state inside the runs
  (the CSVs show two clusters a factor 2 apart: draws-16384 219 frames at 425-450 us and 46 at
  875-900 us), so each p50 picked whichever state held most frames. The locked plan
  `tests/plans/perf-cubes-1000.tests` (sudo, the author: calibration first and last) decides it.

### Locked at 1000 MHz (`20261106-114625-phase4-cubes-1000`, PASS 12/12, run by the author)

The calibration held before and after the cubes (0 of 60 and 0 of 30 repetitions outside 1 % of
R = 18181.4 us; -0.004 % .. +0.045 %), so every frame below ran in the same clock state. Every
cubes check passed again (the same judged pixel counts, the large images equal at every N).

| N | period p50, one draw | period p50, N draws | + per draw | CPU p50, one draw / N draws |
|---|---|---|---|---|
| 256 | 170.3 us | 178.6 us | 32.2 ns | 11.3 / 11.6 us |
| 1024 | 170.6 us | 212.6 us | 41.0 ns | 11.0 / 23.8 us |
| 4096 | 170.8 us (170.8 again last) | 348.2 us | 43.3 ns | 7.0 / 73.4 us |
| 16,384 | 171.1 us | 891.2 us | 44.0 ns | 11.3 / 283.8 us |

- **One SDK draw costs about 43 GPU clocks** (41-44 ns at 1 GHz for N >= 1024; a line through
  1024 and 16,384: 44.2 ns). At 256 part of the draws hides under the floor. The 15 dwords
  include the two primitive registers the SDK writes before every draw; their share is not
  measured yet.
- **CPU recording: 12.5-16.6 ns per draw**, about a third of the GPU's cost: the GPU's command
  processing, not the CPU, bounds the N-draw frames (CPU 283.8 us against a 891.2 us period).
- The floor: 170-171 us locked (split in the next section: the two CP DMA fills). This section
  first said it did not follow the GPU clock; the next run showed it does (corrected there).
- The unlocked 17.0 ns at 16,384 was the 2000 MHz state: locked, 252 of 299 periods fall at
  875-900 us, the unlocked run's slow cluster.
- The period spikes (p99 0.5-2.1 ms, 3-10 % of the frames, locked too): explained in the next
  section (the Steam session, every refresh).

Tolerance: none is applied to these numbers; they are p50s of 299 periods each, and the 4096
one-draw case repeated within 0.1 us (170.8 / 170.8), the unlocked 4096 pair within 0.2 us across
two runs.

### The floor and the spikes (`20261106-115538-phase4-cubes-floor`, PASS 7/7, gfx-ok, clock auto)

Two options of `cubes` (off by default, so the plans before keep their IB): `--phase-ts` writes
a `COPY_DATA` TOP timestamp after the color fill and after the depth clear. Both are CP DMA fills
whose last packet has `CP_SYNC` ("CP waits for the DMA", `sdk/include/ariel/pm4.h` from the
kernel's `nvd.h`), so each timestamp is written when its fill has finished. `--in-flight K` sets
the ring's slots (1..4). Every run prints `[spikes]`: the periods >= 1.5 x p50, split into "the
GPU idle before the frame's top" and "a longer frame".

**The floor is the two fills.** Color fill (2,457,600 bytes) p50 79.3 us (inst) / 77.2 us
(draws), depth clear (2,621,440 bytes) 82.0 / 82.0 us, about 31-32 GB/s each; the rest of the
frame 35.4 us with one draw, 181.2 us with 4096. And the fills **follow the GPU's clock state**:
unlocked, the one-draw periods split into 80-100 us and 160-180 us clusters in every in-flight
case (a factor 2), so the earlier "does not follow" was two runs that both stayed slow. The fast
state also explains the 128.4 us p50 of `flight-3` and the 181.8 us of `flight-draws-4`: they
are p50s over mixed states, not comparable with the locked numbers.

**The spikes are another GPU client, every refresh.** In the locked run 93 of 94 spikes were the
GPU idle before the frame's top, the frame itself not longer and the CPU's submit on time. The
idle gaps come in bursts every 16.6 ms (16.56-16.74, a few 17.46 ms apart) of 1.26-1.43 ms each,
and 1, 2, 3 or 4 frames in flight change nothing (each run: 18 gaps of 150 us or more in 6
bursts, at most 777-788 us per gap). The board's Steam session uses the gfx engine
(`/proc/<pid>/fdinfo` `drm-engine-gfx` over 2 s, no sudo: two `steamwebhelper` 9.0 % and 8.5 %,
`Xwayland` 2.3 %). With `K = 1` the classification changes (139 of 168 spikes "a longer frame"):
with one slot every frame waits for the previous one, so the periods are noisier by construction;
that case says nothing about the queue.

### With the GPU to itself (`20261106-120100-phase4-cubes-quiet`, PASS 8/8, run by the author)

The graphical session stopped (the runner's `kms` mode: `systemctl isolate multi-user.target`)
and the clock locked at 1000 MHz; the calibration held before and after (0 of 60 and 0 of 30
outside 1 % of R, -0.037 % .. +0.023 %). Every cubes check passed.

**The bursts are gone.** 0 spikes in 5 of the 6 cubes cases, 1 in `q-phase-draws-4096` (one
296.5 us idle gap in 599 periods); with the session running the same cases had 9-22. The period
p99 now sits on its p50:

| Case | period p50 | p99 | max | with the session (p50 / p99) |
|---|---|---|---|---|
| one draw of 4096, 2 in flight | 171.1 us | 172.0 | 172.6 | 170.8 / 526.2 |
| one draw of 4096, 4 in flight | 170.8 us | 171.8 | 172.8 | 169.2 / 442.8 (auto) |
| one draw of 16,384 | 170.9 us | 171.7 | 185.7 | 171.1 / 609.4 |
| 4096 draws | 348.5 us | 348.8 | 639.5 | 348.2 / 1188.1 |
| 16,384 draws | 891.0 us | 891.4 | 891.5 | 891.2 / 2072.8 |

**The clean numbers, at 1000 MHz:**
- one SDK draw: (348.5 - 171.1) / 4096 = **43.3 ns**, (891.0 - 170.9) / 16,384 = **44.0 ns**: the
  session did not move the p50s (it took whole frames' worth of idle, not time inside frames);
- the floor: color fill 79.4 / 77.3 us + depth clear 82.1 / 82.1 us (31-32 GB/s), the rest 35.4 us
  with one draw and 183.7 us with 4096;
- one frame in flight costs 45 us a frame: period 216.0 us against 170.8 with 2 or 4, the GPU
  idle 24.3 us p50 (19.0 .. 72.0) between a frame's bottom and the next top (the CPU seeing the
  fence, recording, the submit ioctl, the kernel's scheduler); 2 frames in flight hide it fully;
- CPU recording 17.5-18.6 ns per draw.

Not measured: which part of the 43 clocks is the two primitive registers written before every
draw (`TODO/part1-phases-0-5.md`).

## The second workload: full-screen overdraw, the fill rate (2026-11-06)

`overdraw` (`overdraw.c`): each frame a CP DMA fill of the target, then K triangles that each cover
it (clip (-1,-1), (3,-1), (-1,3): phase 3's `tri_vs` / `tri_fs`, packed here as `tri_vs.asb` /
`tri_fs.asb`), layer i in its own color. `opaque` binds no blend control; `max` binds MAX, ONE, ONE
in color and alpha (separate alpha), so the CB reads the destination (a blend's read-modify-
write). The colors are multiples of 2^-11 (exact in FP16) and the last layer is above every other
in every channel, so both modes end on the last layer and no rounding accumulates.

Judged before timing: every pixel of one frame against `tests/graphics/blend_ref.h` chained over the K
layers from the background, 0 LSB where the expected value is exact in UNORM8, 1 LSB where it was
rounded (`tri_blend_test`'s rule). Control `skip-last` (K-1 layers drawn): the model predicts a
gap of 204-210 LSB, and the check must see it. Timed: a TOP timestamp after the fill (`CP_SYNC`)
to the BOTTOM one is the K layers alone (`[layers]`: p50, p99, Gpx/s, us per layer). Telemetry
and the cutoff as in `cubes`, with `--cutoff C` to set the limit.

Board, gfx-ok and unlocked (`20261106-121616-phase4-overdraw`, PASS 11/11): every pixel equal to
the model's byte in every channel at 1, 4, 16 and 64 layers in both modes (none even 1 LSB off);
both controls seen (all 2,073,600 px); `od-cutoff` (limit 30 C, edge about 50 C) stopped the
running workload at frame 3 with exit 7. The rates are not read from this run: p99 up to twice
the p50 (the clock state). The locked numbers: `tests/plans/perf-final.tests`.

## The third workload: compute on every CU (2026-11-06)

`alu_test`'s workload form (`--csv`, `--tele-csv`, `--cutoff C`; off by default, the plans before
unchanged): the calibration's kernel (4096 workgroups of 64 threads over the 24 CUs, 4096
iterations of 16 FMA), one repetition = one frame (record, submit, wait, check 1024 sampled
threads bit for bit and the guard). The CSV's GPU interval is the flushed pair around the dispatch;
the frame time is dominated by the CPU's check (57 ms p50 against a 9.2 / 18.2 ms dispatch), so
the GPU column is the one to read. `20261106-121919-phase4-compute` (PASS 2/2): 300 repetitions
bit-exact, edge at most 64 C; `cu-cutoff` (30 C) stopped it before repetition 1 with exit 7.

## The VS's three forms through the cubes (2026-11-06)

`cube_inst_vs_radv.asb` (NGG, 128 per subgroup, WGP mode: RADV's configuration) and
`cube_inst_vs_legacy.asb` (the legacy hardware VS; new in `tools/shaderc`'s `P4_INST`,
reproducible by `make test`) are packed beside the default (NGG, 64 per subgroup, CU mode: the
PS5's form) and run with `cubes --vs`. All three pass checks 1-3 on the board
(`20261106-122243-phase4-vsab`, `20261106-122435-phase4-vsab`): the legacy VS's first instanced
draws. At 4096 draws the period is the CP's (348 us in all three); the vertex work shows in the
"rest" after the clears with one draw of 32,768 cubes (`--phase-ts`), which
`tests/plans/perf-final.tests` times locked.

## Phase 4's numbers, locked and quiet (`20261106-124222-phase4-final`, run by the author)

The graphical session stopped and 1000 MHz locked. 16 of 18 cases passed; `audio-load` failed on
setup (with the session stopped the seat's ACL on the PCM node is gone: "Permission denied") and
the runner then skipped `calib-after`. The clock state is proven anyway, objectively: `calib`
first (0 of 60 outside 1 % of R), `cu-workload` as case 10 judged against R (0 of 100 outside),
and after it the two states differ by a factor 2 while the later cases repeat the locked values
of earlier runs: 4096 draws 347.9-348.2 us (348.5 in `20261106-120100-phase4-cubes-quiet`), and
the overdraw inside `audio-load` (case 17) 13,877.5 us against `od-max-64`'s 13,875.4 us. Every
judgment passed (every overdraw pixel, ALU bit-exact, cubes checks 1-3 for the three VS forms).

**Overdraw (1920x1080 R8G8B8A8, period p50 in us, 300 frames each):**

| layers | 1 | 4 | 16 | 64 |
|---|---|---|---|---|
| opaque | 272.7 | 343.7 | 1362.6 | 5414.0 |
| MAX blend | 269.4 | 948.6 | 3583.1 | 13,875.4 |

The measured frames reuse one target, so frame k+1's fill overlaps frame k's layers (top before
the previous bottom in nearly every frame): `[layers]` then holds both and is not the layers'
cost (4735 us for 16 MAX layers against a 3583 us period). The per-layer cost is the period's
slope, and the two intervals agree within 0.6 % (opaque) and 2.4 % (MAX):
- **opaque: 84.4 us per full-screen layer = 24.6 Gpx/s = 24.6 pixels per clock** (16 -> 64;
  84.9 us for 4 -> 16), 98 GB/s of color written;
- **MAX blend: 214.4 us per layer = 9.67 Gpx/s = 9.7 pixels per clock** (219.5 us for 4 -> 16),
  2.54 times the opaque layer, 77 GB/s with the destination read and written;
- at 1 layer the period is the 8.3 MB fill (about 261 us at the CP DMA's 31.8 GB/s) with the
  layer under it.

**Compute (the ALU kernel, 4096 x 4096, 100 repetitions):** 18,180.4 us p50, **1889.9 GFLOP/s at
1000 MHz**, every repetition within 1 % of R, results bit-exact, edge at most 57 C.

**The VS's three forms (one draw of 32,768 cubes = 393,216 triangles; 4096 draws):**

| VS form | inst 32,768, period p50 / p99 | 4096 draws, period p50 |
|---|---|---|
| NGG, 64 per subgroup, CU mode (the PS5's form, the SDK's default) | 221.9 / 222.2 us | 348.1 us |
| NGG, 128 per subgroup, WGP mode (RADV's) | 216.6 / 218.0 us | 348.2 us |
| legacy hardware VS | 218.8 / 219.2 us | 347.9 us |

RADV's configuration is 5.3 us (2.4 %) faster than the PS5's form on the vertex-heavy frame and
the legacy VS 3.1 us (1.4 %); with 4096 draws the CP bounds the frame and the forms are equal
within 0.3 us. The frame here still holds the two fills (about 160 us) overlapping the vertex
work, so the share of the vertex path itself is larger than 2.4 %, not measured alone.

## Audio under GPU load (`20261106-125208-phase4-audio-load`, PASS 3/3, gfx-ok)

`tests/plans/perf-audio-load.tests`: `shell/tone` for 30 s at volume 0 (the samples still flow
through the port; the underruns are the port state's counter) with the session up (its seat ACL
opens the PCM node). 2 periods idle: 0 underruns; 2 periods while overdraw max 64 ran (3000
frames, 9.0 ms each): **0 underruns**, the rate 47,999.79 Hz (-0.0004 %); 4 periods under the
same load: 0. Not loaded: the CPU (the overdraw records 1608 dwords a frame), which is what
underruns usually come from. Lowering the default from 4 periods is an SDK change: a proposal,
not decided here.
