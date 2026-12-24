# Phase 4 (preparation): ALU-heavy compute, ACO vs LLVM

Part of the Phase 4 measurements: [index](../README.md).

Board runs: `tests/plans/perf.tests` (CPU only, safe remotely) and `tests/plans/perf-alu.tests`
(**physical access only**: first dispatch of these kernels, then the measurement).

Why this matters for the SDK. The PS5 model compiles shaders offline and ships the
binary; the console then only loads and dispatches. So the compiler choice is a
GPU-time question, settled once, offline. The project's decision (`tests/compute/README.md`)
is LLVM for compute now and ACO as the main compiler from Phase 3, partly so that Ariel
and RADV run the same GPU code in the Phase 5 comparison. This measurement checks the
cost of that choice on an ALU-bound kernel, where the compiler matters most (the
memory-bound fill of Phase 2 cannot show it).

## The kernel

`alu.comp` (GLSL, ACO through `tools/shaderc`) and `alu_cl.cl` (OpenCL C, LLVM through
`asb_pack.py --elf`) compute the same thing; `alu_ref.h` is the CPU reference.

- One argument block for both compilers, `{ u64 dst; u32 iters; u32 seed; float a; }`
  (20 bytes): 5 push-constant dwords in s0..s4 for ACO, behind the kernarg pointer
  s[4:5] for LLVM. The `.asb` v2 table says which; `ariel_frame_dispatch()` does the rest.
- Per thread, per iteration: a 32-bit LCG (1 integer multiply, 1 add, 1 shift,
  1 convert, 2 exact scalings) feeds 8 independent FP32 accumulators, each updated with
  2 multiply-adds (16 per iteration = 32 FLOP). One store at the end, every 4096
  iterations in the measurement: the kernel is VALU-bound.
- Results are **bit-exact by construction**, so the board check is equality, not a
  tolerance: integer ops are exact, the convert is of a 24-bit value, the scalings are
  by powers of two, adds are correctly rounded, and the reference models the
  multiply-add exactly in either arithmetic (below). The output is the XOR of the 8
  accumulators' bit patterns, so a 1-ulp difference anywhere shows.
- No denormals, checked rather than assumed (`alu_selftest`): with `a = 0.7182818`
  and `a_k = a - k * 2^-12` per accumulator, the smallest positive intermediate value
  over 8,192 threads x 1,024 iterations x 2 seeds is `0x1.34fp-10`, far above
  `FLT_MIN` (2^-126). So FTZ and denormal-preserving FLOAT_MODEs give the same results
  for the same instructions.

Two bugs the self-test caught in the first version of the kernel, before any GPU run:
with a single shared `a` all 8 accumulators converged to the same value within ~25
iterations, so their XOR was 0 for every thread (and a stale result from another seed
would have passed); and with a float sum as output, 1-ulp differences were rounded away
(only 41% of threads distinguished the two arithmetics). Hence `a_k` and the XOR.

## Finding: ACO splits GLSL `fma()` on gfx10, and FLOAT_MODE decides it

The first compile showed ACO emitting `v_mad_f32` / `v_mac_f32` for GLSL `fma()`
(even with `precise`), where LLVM emits `v_fma_f32` / `v_fmac_f32`. These are
different arithmetic: `v_mad_f32` rounds the product before adding (two roundings),
`v_fma_f32` rounds once. The chain, in the pinned Mesa 26.2.6:

1. `GLSLstd450Fma` becomes `ffma_weak` in NIR (`vtn_glsl450.c`): Vulkan lets `fma()`
   have the precision of a multiply followed by an add.
2. On gfx10 Mesa marks fp32 multiply-add as "prefers split", because the chip has
   `v_mad_f32` (`ac_nir.c` `ac_nir_set_options`: "gfx10 and older prefer MAD for F32
   because of the legacy instruction"; `has_mad32` is true below GFX10.3,
   `ac_gpu_info.c`). `nir_opt_algebraic` then splits `ffma_weak` into `fmul` + `fadd`.
3. ACO's optimizer folds `v_mul_f32` + `v_add_f32` into `v_mad_f32` **only when FP32
   denormals are flushed** (`aco_optimizer.cpp`: `has_mad32 && fp_mode.denorm32 == 0`);
   `v_mad_f32` always flushes denormals (`aco_ir.h`, `enum fp_denorm`). With no
   no-contraction check on that fold, ACO treats the pair and `v_mad_f32` as the same
   arithmetic in that mode.
4. ACO flushes FP32 denormals unless the shader asks otherwise ("preserving fp32
   denorms is expensive, so only do it if asked", `aco_select_nir.cpp`): FLOAT_MODE
   0xc0. LLVM's OpenCL keeps them: 0xf0.

So the same source gives different numbers under the two compilers, and the
FLOAT_MODE is what decides the instruction. Two more ACO builds test that:

| Blob | Source | FMA-class instructions | Arithmetic | FLOAT_MODE |
|---|---|---|---|---|
| `alu_aco.asb` | GLSL `fma()` (what RADV gives a game) | `v_mad_f32`, `v_mac_f32` | split | 0xc0 |
| `alu_aco_fused.asb` | `OpFmaKHR` (SPV_KHR_fma; RADV exposes `VK_KHR_shader_fma`) | `v_fma_f32`, `v_fmac_f32` | fused | 0xc0 |
| `alu_aco_denorm.asb` | GLSL `fma()` + `DenormPreserve` (SPV_KHR_float_controls) | `v_fma_f32`, `v_fmac_f32` | fused | 0xf0 |
| `alu_cl.asb` | OpenCL `__builtin_fmaf` | `v_fma_f32`, `v_fmac_f32` | fused | 0xf0 |

`alu_aco_denorm` has the same code as `alu_aco_fused` except the operand order of two
commutative multiplies (`s4 * v2` vs `v2 * s4`): with denormals preserved, ACO fuses
the same GLSL into FMA. Between those two only the FLOAT_MODE bit differs, which the
board run measures on its own.

Mesa's own rate table (`ac_nir.c`) gives gfx10 full rate for both MAD and FMA F32,
so the split arithmetic should cost nothing in time; it changes the numbers. For the
SDK: shaders that need fused results (or bit-equality with an LLVM/CPU reference)
should use `OpFmaKHR` or `DenormPreserve`; ordinary game shaders get what RADV gives.

`alu_selftest` shows the board check can tell the two apart: a known answer
(`(1+2^-23)^2 - (1+2^-22)`: fused `2^-46`, split `0`), and over the measurement's
parameters fused and split results differ in 7,028 of 8,192 threads (86%: each
accumulator differs with p ~ 0.22 after rounding; the XOR shows any of the 8); a seed
off by one changes 8,191 of 8,192.

## Static comparison (`make check` -> `static.txt`, 2026-11-04)

ACO from Mesa 26.2.6 (`ariel-mesa`), LLVM 22.1.8 (`ariel-dev`), both gfx1013 wave64.
Instruction counts from `llvm-mc` (the LLVM kernel's `.text` is 1,088 B because it also
holds a callable copy of the kernel; counted here from the entry to the first `s_endpgm`).

| | aco | aco-fused | aco-denorm | llvm |
|---|---|---|---|---|
| kernel instructions | 58 (432 B) | 58 (432 B) | 58 (432 B) | 62 (452 B) |
| loop body instructions | 25 (176 B) | 25 (176 B) | 25 (176 B) | 25 (168 B) |
| loop: FMA-class | 16 | 16 | 16 | 16 |
| loop: integer multiply | 1 `v_mul_lo_u32` | 1 `v_mul_lo_u32` | 1 `v_mul_lo_u32` | 1 `v_mad_u64_u32` |
| loop: other VALU | 5 | 5 | 5 | 5 (incl. 1 `v_mov`) |
| loop: SALU + branch | 3 | 3 | 3 | 3 |
| llvm-mca, cycles/iteration, 1 wave (model) | 49.03 | 49.03 | 49.03 | 41.03 |
| llvm-mca, block reciprocal throughput (model) | 25.00 | 25.00 | 25.00 | 24.00 |
| VGPRs / SGPRs | 20 / 108 | 20 / 108 | 20 / 108 | 19 / 10 |
| occupancy, RADV rule (wave64 per SIMD) | 20 | 20 | 20 | 20 |
| RSRC1 | 0x602c0004 | 0x602c0004 | 0x602f0004 | 0xe0af0004 |
| FLOAT_MODE | 0xc0: denorm32 flush | 0xc0 | 0xf0: denorm32 keep | 0xf0 |
| IEEE_MODE / WGP_MODE | 0 / 1 | 0 / 1 | 0 / 1 | 1 / 1 |

Reading it:

- **The loops are the same size.** The integer part differs: LLVM computes the LCG
  `h * 1664525 + 1013904223` with one `v_mad_u64_u32` (low 32 bits), ACO with
  `v_mul_lo_u32` + `v_add_nc_u32`; LLVM spends the saved slot on a `v_mov` (register
  shuffling around `v_fmac`). SALU: ACO counts up and compares, LLVM counts down.
- **Occupancy is not a factor**: 19-20 VGPRs allow 25 waves by VGPRs, capped at 20
  (RADV `radv_get_max_waves()` with `max_waves_per_simd` 20 and 512 wave64 VGPRs per
  SIMD, `ac_gpu_info.c` defaults; LLVM's own remark: `Occupancy [waves/SIMD]: 20`).
  The 108 "SGPRs" ACO reports is the fixed GFX10 allocation (`ac_gpu_info.c`:
  `max_sgpr_alloc = 108`), not usage; SGPRs do not limit occupancy on GFX10.
- **llvm-mca is a model, not a measurement**: LLVM's gfx10 scheduling model, one wave,
  dispatch width 1. The single-wave latency (49 vs 41) does not matter with 20 waves
  per SIMD to hide it; the throughput figures (25 vs 24) say "equal within one slot".
  The model gives `v_mul_lo_u32` the same throughput as an FMA, which real hardware
  may not (integer 32-bit multiply is commonly quarter rate on AMD GPUs; not confirmed
  in the sources here): that is one of the things the board run tells.
- IEEE_MODE (LLVM only) affects NaN handling of min/max; this kernel has none.

Expectations for the board, to be confirmed or refuted (`tests/plans/perf-alu.tests`):

1. `aco` = `aco-fused` in time (MAD and FMA F32 both full rate on gfx10, Mesa `ac_nir.c`),
   different results (split vs fused, both bit-exact against their reference).
2. `aco-fused` = `aco-denorm` in time and results: the FLOAT_MODE bit alone costs
   nothing when no denormals occur.
3. `llvm` within a few percent of `aco`; any gap comes from the LCG (one
   `v_mad_u64_u32` vs `v_mul_lo_u32` + add) and the extra `v_mov`.
4. Throughput ceiling, for scale (assumption, not from the sources checked here:
   wave64 issues over 2 cycles on a 32-lane SIMD; Mesa gives 2 SIMDs per CU on GFX10,
   `ac_gpu_info.c`): 24 CUs x 2 SIMDs x 32 lanes x 2 FLOP = 3,072 FLOP per clock at
   100% FMA. This loop has 16 FMA in at least 22 VALU slots (more if the integer
   multiply is slower): at most ~73%, ~2.2 TFLOP/s per GHz of shader clock. The plan
   reads `pp_dpm_sclk` before and after, since clocks are on `auto`.

### Board results (2026-11-04, run `20261104-190522-phase4-alu` + two ad-hoc runs)

All 4 blobs bit-exact against their own reference in every run (1 workgroup, small grid,
full grid, 20-repetition measurement); the no-dispatch controls were caught; guard intact.
4096 workgroups x 64 threads x 4096 iterations, 20 repetitions, clocks on `auto`:

| A-B-C-D-A | min (us) | p50 (us) | max (us) | p50 GFLOP/s |
|---|---|---|---|---|
| aco (split, `v_mad_f32`) | 9170.2 | 9171.6 | 18179.8 | 3746 |
| aco-fused (`v_fma_f32`) | 18176.1 | 18180.0 | 18183.1 | 1890 |
| aco-denorm | 18174.0 | 18179.4 | 18183.9 | 1890 |
| llvm | 17522.8 | 17530.7 | 17536.3 | 1960 |
| aco again | 9172.0 | 9173.3 | 18181.4 | 3746 |

The times take **two values, 2x apart** (9.17 / 18.18 ms for ACO), the same 2x as the
Phase 1 ring (~66 / ~132 us) and the 64 MiB fill (Phase 2, ~200 / ~393 us). What the
runs show:

- **It is not the instruction rate.** With 60 repetitions (ad hoc) the fused blob reached
  min **9173.8 us** = the split blob's 9170.0, and LLVM 8850.8 us: `v_fma_f32` runs at
  full rate, as Mesa says (`ac_gpu_info.c` `has_fast_fma32` for GFX9+, no gfx1013
  exception). Expectations 1 and 2 hold in the fast state; the p50 gap is the state.
- **It is a clock state, chosen differently for the two kernels.** `hwmon power1_input`
  sampled every 50 ms during the runs: split 78-84 W; fused mostly 56-58 W with some
  samples at 77-78 W (its fast repetitions). Same work, same instruction count, so
  the 2x is the shader clock. The arithmetic bounds it: 3746 GFLOP/s with 16 FMA in
  25 VALU slots needs >= 1.9 GHz on 3,072 FLOP/clock, so the fast state is ~2 GHz and
  the slow one ~1 GHz (the two `pp_dpm_sclk` levels). Why the SMU keeps fused code in
  the slow state is open; the clock lock (sudo, below) settles it.
- **Not usable as clock readings on this board:** the middle line of `pp_dpm_sclk` (2 to
  100 MHz while a kernel runs) and `hwmon freq1_input` (always 100 MHz).
- **Expectation 3:** LLVM is 3.6% faster in the fast state (8851 vs 9170 us = 3882 vs 3746
  GFLOP/s), matching llvm-mca's 24 vs 25 slots. **Expectation 4:** ACO at 3746 GFLOP/s is
  95% of the 25-slot ceiling at 2 GHz (3,932), so `v_mul_lo_u32` costs about one slot
  here; a quarter-rate multiply (28 slots, 3,511 max) is ruled out, if the fast state is
  2 GHz.
- Conclusion for measurements: until the clock is locked, compare **min** (fast state)
  across blobs, never p50, and say so.

**Settled with the clock locked (same night).** The 1 / 2 GHz choice is made by
`oberon-governor`, a userspace governor installed on this Bazzite (`/etc/oberon-config.yaml`,
written by the BC-250 Control tool: frequency 1000-2000 MHz, voltage 1000 mV). It sets the
clock through `pp_od_clk_voltage`; `power_dpm_force_performance_level` = `manual` is refused
by the kernel ("Failed to set performance level 2"). With the governor's range set to
2000-2000 (backup, edit, restore afterwards; voltage unchanged), 60 repetitions each:

| Blob | min / p50 / max (us) | p50 GFLOP/s |
|---|---|---|
| aco (split) | 9169.2 / 9173.7 / 9181.1 | 3746 |
| aco-fused | 9172.0 / 9174.5 / 9177.0 | 3745 |
| aco-denorm | 9171.5 / 9174.5 / 9176.6 | 3745 |
| llvm | 8848.6 / 8851.5 / 8853.2 | 3882 |
| aco again | 9170.6 / 9172.7 / 9174.8 | 3746 |

One state only (max within 0.1% of p50, first repetition included), power 77-82 W for
every blob, 65 C peak. Expectations 1 and 2 confirmed (split = fused = denorm in time),
3 confirmed (LLVM 3.5% faster), 4 as above. The governor's load-based choice, not the
code, put the fused runs in the slow state. The Phase 1 ring (66.3-66.9 us per frame, no
~132 us state) and the Phase 2 fills (`tests/compute/README.md`) were re-run the same way.
For the SDK this is a console-contract item: a title needs a fixed clock, which on this
board means owning the governor's range (Phase 6/7 system software).

## Files

| File | What |
|---|---|
| `alu.comp` | GLSL kernel; `-DARIEL_FUSED` (OpFmaKHR), `-DARIEL_DENORM` (DenormPreserve), `-DARIEL_CLOCK` (the power track's S3b: `alu_aco_clock.asb`, the split build with `s_memtime` / `s_memrealtime` around the loop, 32-byte block; `alu_test --clock`) |
| `alu_cl.cl` | OpenCL C twin (`-cl-kernel-arg-info`: `asb_pack.py --args ptr,u32,u32,f32` checks types too) |
| `aco/` | ACO outputs, versioned (built in `ariel-mesa`, `tools/shaderc` `make update`; `make test` checks they are reproducible) |
| `alu_ref.h` | CPU reference, fused and split |
| `alu_selftest.c` | reference checks (known answer, no denormals, discrimination); the calibration rule with its control |
| `calib.h` | the clock calibration rule: every repetition within PCT % of R (`alu_test --expect-us R --tolerance PCT`, exit 6) |
| `alu_test.c` | board program: interface lock, guard, bit-exact check, GPU timestamps |
| `ts_ib_test.c` | CPU: `ariel_cmd_write_timestamp()` against RADV's `vkCmdWriteTimestamp2` (`radv_ref/ts_main.hex`) |
| `radv_ref/ts_*` | RADV's IBs for a triangle with a top and a bottom timestamp (`tools/radv_draw_ref` `make timestamp`) |
| `cube_inst.vert`, `cube_iid.vert` | instanced cubes: a per-instance attribute; `gl_InstanceIndex` alone |
| `radv_ref/inst_*` | RADV's IBs, register diffs and ACO's VS for the instanced cube (`make instancing`) |
| `telemetry.h`, `frame_csv.h` | the harness's telemetry thread with the cutoff, and the per-frame CSV with its summary |
| `tele_test.c` | CPU: both headers against a fake sysfs, values by hand and controls |
| `tele_run.c` | board: telemetry for S seconds, the CSV, the cutoff's control (`tests/plans/perf-tele.tests`) |
| `overdraw.c` | the second workload: K full-screen layers, opaque or MAX blend, judged per pixel (`blend_ref.h`), then timed frames (`tests/plans/perf-overdraw.tests`) |
| `cubes.c` | the first workload: N cubes in one instanced draw or N draws, judged first, then timed frames with both CSVs and the cutoff (`tests/plans/perf-cubes.tests`, `perf-cubes-1000.tests`) |
| `make_controls.py` | blobs the interface lock must refuse (wrong workgroup, TGID, argument order/size) |
| `alu_static.py` | the static comparison above |
| `alu_clock_static.py` | S3b: `alu_aco_clock`'s loop body equal to `alu_aco`'s byte for byte, its clock reads outside it; control: one body byte changed is refused |

`make check` (CPU only): self-test; `blob_test --generic` on the 4 blobs (it now also
handles the HSA kernarg table); the interface lock accepts the 4 blobs and refuses 6
others for the right reason (`tests/compute/fill_aco.asb`, `tests/compute/fill_cl.asb`, and the 4
controls); the static comparison.
