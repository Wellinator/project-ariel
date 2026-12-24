# Proposal: Phase 5, the three workloads in Vulkan on the board's RADV (2026-11-06)

Status: **approved 2026-11-06** (a bare "prossiga": the recommended options 1A, 2A, 3, 4A, 5). **Amended 2026-11-06** (a bare "prossiga", `docs/DECISIONS.md`): the ALU control also passes inside the measured code-placement band (0.58 %). **Done**: `tools/radv-compare/README.md`, tag `phase5-done`. No SDK call changes: this proposal is
about the Vulkan program, what "like with like" means and the format of the comparison
(`docs/ROADMAP.md`, section 4; `TODO/part1-phases-0-5.md`, Phase 5).

## What is needed

Phase 4 gave Ariel's numbers, locked at 1000 MHz with the session stopped
(`20261106-124222-phase4-final`, `tests/perf/README/workloads.md`): 43-44 ns per draw, 84.4 / 214.4 us per
full-screen layer (opaque / MAX), 1889.9 GFLOP/s. Phase 5 runs the same three workloads through
Vulkan on the board's RADV and states, per number, how far apart the two are and why. The PS5
question behind it: a title that owns its command buffers should not pay more than a desktop
driver for the same work, and where the driver is faster the report must say what it does that
Ariel does not (`docs/PS5-ALIGNMENT.md`).

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| RADV uses NGG on every GFX10 except Navi14 (`RADV_DEBUG=nongg` turns it off) | 1, Mesa 26.2.6 `src/amd/vulkan/radv_physical_device.c:2721` |
| RADV's NGG **culling** is on by default on GFX10 when `max_render_backends > 1` (`nonggc` turns it off); the board has 16 RB pipes, so RADV culls in the shader on the board by default. Ariel's NGG VS does not cull | 1, `radv_physical_device.c:2726`; `docker/mesa/gfx1013_device.inc:61` (`num_rb_pipes = 16`, from the board) |
| Wave64 for compute, pixel and geometry stages by default on GFX10 | 1, `radv_physical_device.c:2739-2753` |
| HTILE on every depth attachment unless `nohiz` | 1, `radv_image.c:355` `radv_use_htile_for_image()` |
| DCC on optimal-tiled color images; never on `VK_IMAGE_TILING_LINEAR` (`nodcc` turns it off) | 1, `radv_image.c:240` `radv_use_dcc_for_image_early()` |
| `vkCmdFillBuffer` uses CP DMA below 4096 bytes and a compute shader above | 1, `radv_constants.h:49` `RADV_BUFFER_OPS_CS_THRESHOLD`, `radv_cp_dma.c:294` |
| Ariel's workloads: a **linear** color target (`size = pitch * height`), D32 at `64KB_Z_X` without HTILE, both cleared each frame by CP DMA fills; NGG VS 64 per subgroup in CU mode by default | `sdk/include/ariel/draw.h` `struct ariel_color_target`; `tests/perf/cubes.c:266`; `sdk/PROPOSAL-ngg.md`, `tests/perf/README/workloads.md` ("The VS's three forms") |
| Ariel times with RADV's own two timestamp forms (`vkCmdWriteTimestamp2` TOP and BOTTOM): the same packets bound both sides | `sdk/PROPOSAL-telemetry.md` 1A; `tests/perf/radv_ref/ts_*` |
| The board's RADV compiles our shaders to our code (9/9 equal), so the shader code is not a variable | 1, `20261105-122325-tools-aco` |
| The board has `libvulkan.so.1.4.341` and `radeon_icd`; `ariel-dev:f44` has the Vulkan headers and loader, so the program builds where Ariel's do | the board and the image, checked 2026-11-06 |
| Run-to-run spread of the same binary, locked and quiet: 4096 draws 347.9-348.5 us (0.17 %), MAX 64 layers 13,875.4 / 13,877.5 us (0.015 %) | `20261106-120100-phase4-cubes-quiet`, `20261106-124222-phase4-final` |

## Ariel to the PS5 counterpart

Unchanged: the Vulkan program is a measuring instrument, not part of the SDK or of the system.
Nothing here maps to a PS5 API.

## Options

### 1. The program

- **A (recommended).** A new `tools/radv-compare/vkwork.c`: one headless Vulkan 1.3 program (no WSI, no
  swapchain: Ariel's workloads draw off screen too), three workloads with the same flags as
  `cubes`, `overdraw` and `alu_test`, the same scene, the same frame loop (two frames in flight,
  TOP first and BOTTOM last), the same CSVs (`tests/perf/frame_csv.h`, `tests/perf/telemetry.h` reused
  as they are), the same 85 C cutoff and exit codes. It judges before it times with the same
  references (`tests/perf/inst_ref.h` and checks 1-3 for the cubes, `tests/graphics/blend_ref.h` every pixel
  for the overdraw, bit-exact for the ALU), reading the image back through a host-visible copy.
  SPIR-V from the same GLSL (`tools/shaderc` rules), versioned in `tools/radv-compare/` like the `.asb`
  blobs so the board needs no compiler.
- B. Extend `tools/radv_draw_ref`: it is a one-submit reference recorder for the drm-shim; a
  frame loop, telemetry and judging would blur what it is for.

### 2. Like with like

RADV's defaults differ from Ariel's workloads in four ways: DCC (and fast clears) on the color
target, HTILE on depth, NGG culling, NGG 128 per subgroup in WGP mode. Each is a real driver
advantage or cost, so hiding them would hide the answer; not removing them would compare
different work.

- **A (recommended).** Two RADV columns per case, both beside Ariel's:
  - **matched**: linear color target, `RADV_DEBUG=nohiz,nonggc` (no HTILE, no culling), so the
    remaining difference is the driver's command stream and the VS form (already measured in
    Phase 4: 2.4 % on the vertex-heavy frame);
  - **as shipped**: RADV's defaults (optimal tiling with DCC, HTILE, culling, `loadOp CLEAR`),
    what a Vulkan title gets.
  `RADV_DEBUG=dumpibs` on the drm-shim records both configurations once, so the report can say
  which packets differ (rule 5), not guess.
- B. Matched only. Shorter, but it never answers what DCC and HTILE are worth on this chip.
- C. Give Ariel's workloads HTILE (the SDK has it) and DCC first. DCC is not in the SDK: that is
  its own proposal, after this comparison says whether it matters.

### 3. What is compared

The clears differ by construction (Ariel: CP DMA fills; RADV: a compute fill, a fast clear or a
clear draw), so the headline numbers are the ones the clear cancels out of:
- **per draw** = (period with N draws - period with 1 draw of N) / N, at N = 4096 and 16,384;
- **per layer** = the slope of the period between 16 and 64 layers, opaque and MAX;
- **the ALU** = the dispatch's own interval (the same code on both sides: it is **the control**;
  if it differs by more than the tolerance, the harness measures the two sides differently and
  nothing else in the run is read).
The floor (one draw, one layer) is reported per side and not judged against the other.

### 4. The run and the tolerance

- **A (recommended).** One locked plan, `tests/plans/radv-final.tests` (1000 MHz, the session
  stopped, run by the author), the Ariel and Vulkan cases interleaved so both see the same clock
  and temperature, each case twice. A difference is called only above 3 times the larger of the
  two sides' measured spread between the repeats (with Phase 4's spread that is about 0.5 % for
  the draw cost). Before it, gfx-ok runs of every case with the clock on `auto`, only for the
  judging (no numbers read).
- B. Reuse Phase 4's Ariel numbers and run only Vulkan. Cheaper, but the two sides would not
  share the run, and the spread could not be measured on the same day.

### 5. The comparison

`tools/radv-compare/compare.py RUN_DIR`: reads both sides' CSVs from one run directory and prints the table
(Ariel, RADV matched, RADV as shipped, the differences in % with the tolerance), which goes into
`tools/radv-compare/README/locked-run.md` ("The comparison") as it prints. No hand-copied number.

## The steps

1. `tools/radv-compare/vkwork.c` with the ALU workload first (the control), on the drm-shim (it runs, it
   judges) and gfx-ok on the board.
2. The overdraw, then the cubes, each judged on the board (gfx-ok); the drm-shim IB dumps of
   both configurations and the packet difference.
3. `compare.py`, the locked plan for the author, `tools/radv-compare/README.md`, tag `phase5-done`.

Not in this proposal: the "A/B 24 CUs x unlocked" line of `TODO/part1-phases-0-5.md` (it needs the CU unlock,
which is a board change), DCC in the SDK, lowering the audio default.

## To decide

1. The program: A (new `tools/radv-compare/vkwork.c`) or B.
2. Like with like: A (matched and as shipped), B or C.
3. The compared quantities and the ALU as the control: as above?
4. The run: A (one interleaved locked plan, each case twice, 3x the spread) or B.
5. `compare.py` writing the table: yes?
