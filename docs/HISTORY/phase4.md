# History: Phase 4, closed (2026-11-06, tag `phase4-done`)

Part of the history record: see [`docs/HISTORY.md`](../HISTORY.md) (the index).

## Phase 4, closed (2026-11-06, tag `phase4-done`)

- [x] **Phase 4:** workloads (draws, fill rate, compute) + telemetry + thermal cutoff (tag `phase4-done`,
      `20261106-124222-phase4-final`; numbers in `tests/perf/README/workloads.md`)
  - [x] Preparation: ALU kernel ACO vs LLVM, LDS + barriers, clock states understood and locked
        by hand (`tests/perf/README.md`, `docs/BOARD-FACTS.md`)
  - [x] Workloads: thousands of instanced cubes, full-screen overdraw, compute on every CU: all three
        judged on the board and measured locked and quiet (`20261106-124222-phase4-final`): opaque
        84.4 us / MAX 214.4 us per full-screen layer, 1889.9 GFLOP/s, 43-44 ns per draw
    - [ ] After the tag: the measured frames reuse one target (the next fill overlaps the
          layers); two targets would make after-fill-to-bottom the layers' own time
    - [x] Full-screen overdraw (`tests/perf/overdraw.c`, `20261106-121616-phase4-overdraw` PASS 11/11): K
          layers at 1920x1080, opaque and MAX blend, every pixel exact against `blend_ref.h`, the
          skip-last control seen in both modes
    - [x] Compute on every CU (`alu_test --csv --tele-csv --cutoff`, `20261106-121919-phase4-compute`
          PASS 2/2): 300 repetitions bit-exact, the CSVs, edge 64 C; the frame time there is the
          CPU's result check (57 ms), the GPU's is the dispatch
    - [~] Instanced cubes, the draw-call cost (`tests/perf/cubes.c`, `tests/perf/README/workloads.md`): judged
          before timed (the small grid per pixel in both modes, the large grid's fit on the CPU,
          one draw = N draws bit for bit on the GPU; controls skip1 and the half-distance camera);
          board `20261106-113452-phase4-cubes` PASS 10/10 with clock auto (not judged): the
          one-draw frame floor about 170 us at every N, N draws +17..43 ns per draw (the clock
          changed state inside runs), CPU 16-18 ns per draw
      - [x] `tests/plans/perf-cubes-1000.tests` locked at 1000 MHz (`20261106-114625-phase4-cubes-1000`,
            PASS 12/12, the calibration held before and after): 41.0-44.0 ns per draw at N >= 1024
            (about 43 GPU clocks), the floor 170-171 us, CPU 12.5-16.6 ns per draw
      - [x] The floor isolated (`cubes --phase-ts`, `20261106-115538-phase4-cubes-floor`): the color
            fill 77-79 us + the depth clear 82 us (CP DMA, 31-32 GB/s at the slow state); it DOES
            follow the GPU clock (two clusters 2x apart unlocked): the earlier note corrected
      - [x] The period spikes explained: the Steam session's GPU work, 1.26-1.43 ms every 16.6 ms,
            not hidden by 1-4 frames in flight (`cubes --in-flight`); `docs/PS5-ALIGNMENT.md` row
      - [x] `tests/plans/perf-cubes-quiet.tests` (`20261106-120100-phase4-cubes-quiet`, PASS 8/8, the
            author): the bursts gone (p99 within 1 us of p50), 43.3 / 44.0 ns per draw, the floor =
            fills 79.4 + 82.1 us, one frame in flight idles 24.3 us per frame
      - [ ] The fill itself: 31 bytes per clock with CP DMA; whether a clear by a compute or
            draw pass is faster is not measured (check what RADV uses first); measure before choosing
      - [ ] The SDK writes `VGT_PRIMITIVE_TYPE` and `VGT_GS_OUT_PRIM_TYPE` before every draw (RADV:
            on change only); measure their share of the per-draw cost before changing draw.c
  - [x] Telemetry (GPU timestamps, temperature; no sensor reads the clock) to a CSV; thermal cutoff
  - [x] The system owns the governor range: a title needs a fixed clock (lock, run, restore):
        `ariel-clock.sh` + `#!clock` + the calibration case (applied at title launch: Phase 6)
  - [x] Telemetry survey (2026-11-06, `20261106-081357-phase4-telemetry`, `tools/gpu_metrics.py`):
        no sensor reads the GPU clock (`avg_gfxclk` about half the real clock), temperature and
        PPT power do; two BOARD-FACTS rows corrected (the locked ALU times were ad-hoc runs)
  - [~] `sdk/PROPOSAL-telemetry.md` (approved 2026-11-06, first lock at 1000 MHz: the author's
        limit; 2000 only assisted at the board): RADV's two timestamp forms, the clock lock as a
        system tool with a calibration case, telemetry in the harness, a cutoff at 85 C, the CSV
    - [x] `tools/remote/ariel-clock.sh` + the runner's `#!clock` (restore on every exit);
          `ariel-clock-test.sh` 0 failures, 1/1 control
    - [x] Board: `tests/plans/perf-clock.tests` at 1000 MHz (`20261106-093255-phase4-clock`): R =
          18181.4 us, both cases within -0.03 % / +0.04 %; the yaml byte for byte after
    - [x] `alu_test --expect-us R --tolerance PCT` (`tests/perf/calib.h`, exit 6), checked with a
          control in `alu_selftest`; the plan judges with R
    - [x] Board: the judged plan (`20261106-101851-phase4-clock`, PASS 3/3): `calib` 0 of 60
          outside 1 % of R; `calib-control` 10 of 10 outside R / 2, exit 6; the yaml byte for byte
    - [x] `ariel_cmd_write_timestamp()` = RADV's two forms on the CPU (`tests/perf/ts_ib_test.c`, 6/6
          and 8/8 dwords, 3/3 controls); `ariel_gpu_ticks_to_ns()`
    - [x] `tests/perf/telemetry.h`, `frame_csv.h` (CSV, p50 / p99 / max), the 85 C cutoff (exit 7):
          `tele_test` with controls; board `20261106-095328-phase4-tele` PASS 4/4 (the 30 C
          control tripped at the first sample); found: PPT reads 0 right after `gpu_metrics`
    - [x] The first workload writes the frame CSV and polls the cutoff (`tests/perf/cubes`; `tele_test`'s
          85 C trip-time check fixed: it took t0 after the write, so a fast sample underflowed)
    - [x] The cutoff stops a running workload (`od-cutoff`, `cu-cutoff`, limit 30 C: exit 7 within
          3 frames / 1 repetition); a real trip at 85 C not reached (64 C at most)
    - [x] Board: a known amount of work timed both ways (`alu_test --ts both`, `ts_pair.h`,
          `20261106-102423-phase4-ts` PASS 4/4): the intervals equal (0.00 us p50, ratio 1.000);
          the flush shifts both ends by 0.4-2.6 us instead of adding to the interval
    - [ ] A sweep of the output size to turn "the flush delay grows with the dirty bytes" into a
          number (two points so far)
  - [x] Instancing (`NUM_INSTANCES` > 1, the instance index in the VS), for the instanced
        cubes: `sdk/PROPOSAL-instancing.md` approved 2026-11-06 (1A, 2A, 3A per attribute)
    - [x] Step 1: `radv_draw_ref --instances / --first-instance / --inst-attr`, `make instancing`
          (`tests/perf/radv_ref/inst_*`): the start instance at `GS_2` after the base vertex, `ES_VGPR_COMP_CNT` 3
    - [x] Step 2: shaderc `:instance` (per attribute) and `gl_InstanceIndex`: NGG code = RADV's in
          order (`make radv-cmp`), suite 23 / 21 with controls
    - [x] Step 3: `ariel_cmd_set_num_instances()`, `ariel_cmd_set_start_instance()`, bit 26; `draw_ib_test`
          section 12: 0 unexpected against every `inst_*` reference, 3/3 controls
    - [x] Step 4: the board, `tests/perf/inst_test` (`20261106-111300-phase4-inst`, PASS 5/5): 16 cubes in one draw,
          every judged pixel exact, from entry 0 and 5; controls count1 and start0 seen
