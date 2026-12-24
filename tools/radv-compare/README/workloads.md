# Phase 5, RADV comparison: the program and the three workloads

Part of [the Phase 5 comparison with RADV](../README.md).

## The program: `vkwork`

`vkwork.c`, one headless Vulkan 1.3 program (no WSI, no swapchain), one graphics queue, the
Phase 4 harness reused as it is: `tests/perf/frame_csv.h`, `tests/perf/telemetry.h` (CSV and the 85 C
cutoff), `tests/perf/calib.h`, and the CPU references. Each workload takes the flags of the Ariel
program it mirrors and judges before it times; the exit codes are the same.

```sh
make -C tools/radv-compare              # ariel-dev: vkwork and tests/perf's programs
make -C tools/radv-compare check        # ariel-dev, CPU: flag refusals, alu.spv's magic
make -C tools/radv-compare spv-check    # ariel-mesa: alu.spv reproducible from tests/perf/alu.comp
make -C tools/radv-compare shim         # ariel-mesa: one recorded submit on the gfx1013 drm-shim -> radv_ref/
```

`alu.spv` is versioned (the board has no compiler), built by `make spv` with glslang from
`tests/perf/alu.comp`, byte for byte `tools/shaderc/alu.spv`.

## Step 1: the ALU workload, the control (2026-11-06)

`vkwork alu` is `tests/perf/alu_test` through Vulkan: the same kernel and grid (4096 workgroups of
64 threads, 4096 iterations of 16 FMA), the 20-byte argument block as push constants with the
destination's buffer device address, one command buffer per repetition, submitted and waited:

1. `vkCmdFillBuffer` of the destination and a 64 KiB guard (`MARK`), a barrier transfer -> compute;
2. `vkCmdWriteTimestamp2(TOP_OF_PIPE)`, the dispatch, `vkCmdWriteTimestamp2(BOTTOM_OF_PIPE)`;
3. a barrier compute -> host; every repetition bit-exact against `tests/perf/alu_ref.h` (1024 sampled
   threads, the last included, or every thread), the guard intact, BOTTOM >= TOP.

The interval is TOP to BOTTOM, RADV's form. Ariel's side of the same interval is
`alu_test --ts both`, whose frame CSV now holds that pair (with `--ts flushed`, the default, it
still holds the flushed pair: the Phase 4 plans are unchanged).

**What RADV records (drm-shim, `make shim`, `radv_ref/alu_ibs.txt`, `alu_main.hex` 152 dwords):**
- the fill is a compute dispatch of 1088 workgroups (1,114,112 bytes, above
  `RADV_BUFFER_OPS_CS_THRESHOLD`), not a CP DMA fill as Ariel's;
- the barrier becomes `EVENT_WRITE` x 3 (the last `CS_PARTIAL_FLUSH`), a `RELEASE_MEM` end-of-pipe
  with a `WAIT_REG_MEM` on it, and an `ACQUIRE_MEM`; then the TOP `COPY_DATA` of
  `GPU_CLOCK_COUNT`: TOP is written after the fill has finished, as Ariel's CP_SYNC fill;
- the dispatch: `COMPUTE_PGM_RSRC1` 0x602c0004, Ariel's value; `COMPUTE_PGM_RSRC2` 0x0000008e
  against Ariel's 0x0000008a: 7 user SGPRs, the push constants in s2..s6, where Ariel's blob reads
  them from s0..s4; `COMPUTE_DISPATCH_INITIATOR` 0x2045, `DISPATCH_DIRECT` 4096 x 1 x 1;
- RADV's code (`RADV_DEBUG=shaders` on the same run, not kept): the loop body is
  `tests/perf/alu_aco.asb`'s instruction for instruction (`v_mul_lo_u32`, `v_add`, `v_lshrrev`,
  `v_cvt_f32_u32`, `v_mul_f32`, 15 `v_mad_f32` + 1 `v_mac_f32`, `s_add_u32`, the compare), with
  the scalar registers 2 higher.

**On the board, clock auto (`20261106-132404-phase5-alu`, PASS 5/5, gfx-ok):**
RADV GFX1013, Mesa 26.2.4, Vulkan 1.4.354, timestamp period 10 ns (100 MHz, as Ariel's
`gpu_counter_freq`), the destination in memory type 3 (device-local, host-visible, coherent).
Judged: every thread of a small grid bit-exact (`vk-alu-all`), 100 repetitions of the
calibration's size bit-exact with the guard intact and the timestamps in order (`vk-alu`); the
control `vk-alu-nodisp` failed all 5 repetitions as it must (thread 0 = `MARK`); `vk-alu-cutoff`
(30 C) stopped before repetition 1 with exit 7; Ariel's `ariel-alu-ts` passed too. No time is read
from this run: both sides show the auto clock's two states (p50 9.2 ms, max 18.2 ms).

## Step 2a: the full-screen overdraw (2026-11-06)

`vkwork overdraw` is `tests/perf/overdraw` through Vulkan: the same scene and model, now shared in
`tests/perf/overdraw_scene.h` (moved out of `overdraw.c` unchanged; `make -C tools/radv-compare check` proves
both programs print the same `[ref]` line for every plan configuration). The pixel shader is
`tests/graphics/tri.frag` as it is; the VS is `od.vert`, `tri.vert` with its positions at push-constant
offset 16 (Vulkan's stages share one push-constant block, and the pixel shader reads its color
from bytes 0..15). Per frame, one command buffer, 2 in flight: TOP, an image barrier from the
previous frame's color writes, `vkCmdBeginRendering` with `loadOp CLEAR` to the background, the
K layers (the push constants once, then the color alone, and `vkCmdDraw(3)` per layer), BOTTOM.
The judged frame copies the target to a host-visible buffer and checks every pixel;
`--control skip-last` and the cutoff as in Phase 4. `--tiling linear` (matched, run with
`RADV_DEBUG=nohiz,nonggc`) or `--tiling optimal` (as shipped, RADV's defaults).

**What RADV records (drm-shim, 2 layers, `radv_ref/od_*`; `reg_diff.py` on them):**
- matched, linear: the clear is a draw with RADV's own clear pipeline, then our pipeline's state
  again; each layer is 2 `SET_SH_REG` (the push constants) and `DRAW_INDEX_AUTO`, as Ariel's
  `set_ps_args` + `draw_auto`; the VS runs as NGG passthrough in WGP mode;
- as shipped, optimal: `CB_COLOR0_INFO.DCC_ENABLE` 1 with `COLOR_SW_MODE` 27 (`64KB_R_X`), the
  clear is two compute dispatches (the DCC fast clear: metadata only), and the VS is RADV's NGG
  **culling** shader (`PRIMGEN_PASSTHRU_EN` 0, 13 user SGPRs, LDS, CU mode);
- MAX: RADV's `CB_BLEND0_CONTROL` 0x40000161 (ONE, MAX, ONE, no separate alpha) against the
  SDK object's separate-alpha word with the same alpha function: the same result in every
  channel (the model is the SDK word's; every pixel passed).

**On the board, clock auto (`20261106-133455-phase5-overdraw`, PASS 21/21, gfx-ok):** every pixel
equal to the model's at 1, 4, 16 and 64 layers, opaque and MAX, in both configurations; the four
skip-last controls saw all 2,073,600 px; `s-cutoff` (30 C) stopped with exit 7.

Seen, NOT judged (the auto clock): with DCC the 64-layer frame's period was about 1.05 ms opaque
and MAX alike, against 2.9 ms (opaque) and 11.2 ms (MAX) on the linear target. Every layer here is
one flat color; the likely reason (not established here) is that DCC compresses such blocks best,
so the locked comparison must say that the as-shipped column measures flat colors, and a layer
with varying colors would be the test that tells (`TODO/part1-phases-0-5.md`).
RADV's frames never overlapped (0 of 299: its barrier at the frame's start waits for the previous
frame's color writes), where Ariel's frames overlap; the per-layer slope is compared, not the
period.

## Step 2b: the instanced cubes (2026-11-06)

`vkwork cubes` is `tests/perf/cubes` through Vulkan: the scene and its CPU checks now shared in
`tests/perf/cubes_scene.h` (moved out of `cubes.c` unchanged; `make -C tools/radv-compare check` proves both
programs print the same reference lines for 256 .. 32,768 cubes and the small grid);
`tests/perf/cube_inst.vert` and `tests/graphics/tri_tex.frag` as SPIR-V, set 0 = { 0 the 24x4 checker
texture (optimal, uploaded once), 1 the nearest / clamp sampler, 2 the matrix UBO }, the vertex
and instance buffers at strides 20 and 16, 16-bit indices, cull back, depth LESS with writes.
Per frame: TOP, the barriers of both targets, `vkCmdBeginRendering` with `loadOp CLEAR` (color
to the packed word `cubes` fills with, depth to 1.0), one `vkCmdDrawIndexed(36, N)` (inst) or N
`vkCmdDrawIndexed(36, 1, 0, 0, i)` (draws: Vulkan's start instance), BOTTOM. Checks 1-3 and the
control skip1 as in Phase 4, the images read back through a host-visible copy.

**What RADV records (drm-shim, 4 cubes, `radv_ref/cu_*`; `reg_diff.py --draw-b`, new, compares
draw N of one reference with draw M of the other):**
- **one RADV draw is 10 dwords**: `SET_SH_REG` of two user SGPRs (base vertex 0, start instance
  i) and `DRAW_INDEX_2`; nothing else changes between draws. Ariel's is 15: the start instance,
  `VGT_PRIMITIVE_TYPE` and the context register `VGT_GS_OUT_PRIM_TYPE` (both rewritten unchanged
  before every draw) and `DRAW_INDEX_2` (`tests/perf/cubes.c`);
- matched: the two clears are two draws (color, depth); `DB_RENDER_CONTROL.DEPTH_COMPRESS_DISABLE`
  1, no HTILE; NGG passthrough in WGP mode;
- as shipped: 5 compute dispatches clear (DCC and HTILE metadata), the cubes are the frame's
  only draw; `DB_Z_INFO.TILE_SURFACE_ENABLE` 1 with `DB_HTILE_SURFACE` and `DB_DEPTH_CLEAR` 1.0,
  `CB_COLOR0_INFO.DCC_ENABLE` 1 (`64KB_R_X`), the VS is NGG culling (10 user SGPRs, LDS, CU mode).

**On the board, clock auto (`20261106-134359-phase5-cubes`, PASS 12/12, gfx-ok):** in both
configurations the small grid exact on every judged pixel (598,828 / 598,932 px per pose, 0
wrong) in both modes, the large grid's two modes equal bit for bit at 4096, 16,384 and 32,768
cubes, skip1 seen (48 px, as Phase 4's).

Seen, NOT judged (the auto clock): RADV's frame with one draw of 4096 cubes took a 55-61 us
period against Ariel's ~170 us, whose floor is its two CP DMA fills (color and depth, about 160 us
in Phase 4); (draws - inst) / 4096 came to about 25 ns per draw. No frame overlapped the one
before it. The locked plan gives the numbers.

## Step 3: the comparison table and the closing plan (2026-11-06)

`compare.py RUN/tests [--md]` reads one run's frame CSVs, named `<side>-<case>-<rep>.csv`
(sides `ariel`, `ariel-rvs` = the SDK with RADV's VS form `tests/perf/cube_inst_vs_radv.asb`, `vkm`
= matched, `vks` = as shipped; repetitions `a`, `b`), and prints the table that goes into this
README as it prints (option 5: no hand-copied number). Per side and repetition it derives only
what the clears cancel out of (option 3):
- per draw = (P(N draws) - P(1 draw of N)) / N at N = 4096 and 16,384, P the bottom-to-bottom
  period's p50 (the programs' `[gpu period]`);
- per layer = (P(64) - P(16)) / 48, opaque and MAX;
- per layer, MAX, one frame in flight (added 2026-11-07, Ariel only, case `od-max1-64`:
  `overdraw --in-flight 1 --layer-ts`): the p50 over every frame of the intervals between
  consecutive layers' completions (`<csv>.layers.csv`, layer i >= 1). The two-in-flight MAX slope
  depends on when the CP starts the next frame ("What the context roll really does"); with one
  frame in flight every layer runs at one rate, so this is the structure-independent number;
- the ALU dispatch's interval p50, TOP to BOTTOM, **the control**: if Ariel and `vkm` differ by
  more than its tolerance the table is not printed (exit 3).

The tolerance (option 4A) of a compared pair is 3 x the larger of the two sides' spreads |a - b|;
a difference above it is printed as "differs", below as "equal within the tolerance". Percentile:
the sorted value at index round(p (n - 1)), the programs' rule.

`compare_test.py` (in `make check`) proves it on synthetic CSVs whose answers are known: the
derived values equal the ones put in (43 / 25 ns per draw, the slopes, "differs" and "equal"
where they must be); the controls: RADV's ALU 1 % slower is refused (exit 3), a missing
repetition is refused (exit 1), a missing `<csv>.layers.csv` leaves its cell empty; and `tests/plans/radv-final.tests` writes exactly the 62 CSVs the
table reads (a control proves one missing case is seen).

**The closing plan, `tests/plans/radv-final.tests` (the author: sudo, 1000 MHz, the session
stopped).** `calib`, then the whole set twice: rep `a`, then rep `b` with each workload's side
order reversed, so a drift of clock or temperature shows up as spread, not as a difference
between the sides; then `calib-after`. Per repetition: ALU (Ariel, `vkm`), overdraw opaque and MAX
at 16 and 64 layers (Ariel, `vkm`, `vks`), cubes inst and draws at 4096 and 16,384 (Ariel,
`ariel-rvs`, `vkm`, `vks`); the heaviest cases also keep the telemetry. Every case judges
before it times, as in the gfx-ok runs of steps 1-2 and Phase 4. `tests/plans/radv-final-smoke.tests`
holds the same lines, gfx-ok on the auto clock (generated together), to prove that each case runs,
judges and writes its CSV before the author's run.

**The smoke run (`20261106-143546-phase5-final-smoke`, PASS 60/60, gfx-ok, clock auto):** every
case of the closing plan ran, judged and wrote its CSV (the 60 the table reads, plus the
telemetry). `compare.py` on them refused, as it should on the auto clock: ALU Ariel 9174.04 us,
RADV 9183.18 us, +9.14 us against a tolerance of 7.44 us (exit 3). No number is read from it.
To watch in the locked run: that difference is 0.1 %, and Phase 4's locked repeat spread was
0.015 % (a tolerance near 0.05 %); if the 0.1 % is systematic, the control refuses the locked run
as well, and the next step is to find which packets inside RADV's TOP..BOTTOM interval differ from
Ariel's `--ts both` pair (`tools/radv-compare/radv_ref/alu_ibs.txt` against `tests/perf/radv_ref/ts_*`), not to
widen the tolerance.
