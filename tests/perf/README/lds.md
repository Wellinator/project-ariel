# Phase 4: LDS (shared memory) and barriers

Part of the Phase 4 measurements: [index](../README.md).

## LDS: shared memory and barriers, end to end on the CPU (2026-11-04)

The SDK now accepts LDS (shared memory) in `.asb` v2 blobs. In the PS5 model the shader
binary states its LDS need and the runtime allocates it per dispatch; here that is
`RSRC2.LDS_SIZE`, computed by the loader from the header's byte count, like every other
resource field (`sdk/include/ariel/compute.h` [M-LDS], [L-LDS]).

The rule, from the sources:

| What | Value | Source |
|---|---|---|
| Field | `COMPUTE_PGM_RSRC2.LDS_SIZE`, bits 23:15 | Mesa `gfx10.json` |
| Allocation granule on GFX10 | 512 bytes (1024 from GFX10.3) | Mesa `ac_shader_get_lds_alloc_granularity()` |
| Encoding | `align(bytes, 512) / 512` | Mesa `ac_shader_encode_lds_size()`, used by `radv_postprocess_binary_config()` |
| Limit per workgroup | 64 KiB | Mesa `ac_gpu_info.c` `lds_size_per_workgroup`; ACO `lds_limit` |
| ACO's byte count | `aco_shader_info.lds_size` = NIR `shared_size` in, `config.lds_size` out (may grow with LDS spilling) | `radv_aco_shader_info.h`, `aco_isel_setup.cpp`, `aco_spill.cpp` |
| LLVM's byte count | `group_segment_fixed_size`; the descriptor's `LDS_SIZE` "Must be 0", the CP writes it | AMDGPUUsage (llvmorg-22.1.8), `GRANULATED_LDS_SIZE` |
| CU vs WGP mode | RADV: CU mode when the shader uses LDS ("LDS is faster with CU mode"); LLVM keeps WGP mode | `radv_should_use_wgp_mode()`; LLVM descriptor |

What changed:

- **Loader** (`ariel_cs_rsrc()`, `ariel_shader_blob_parse()`): `lds_bytes` in the
  description; LDS_SIZE computed from it, so a header whose byte count and RSRC2
  disagree is refused by the existing RSRC check; more than 64 KiB refused; a v1 blob
  with LDS refused (v1 defined the field as 0).
- **Packer** (`asb_pack.py`): `"lds"` in the JSON metadata; `--elf` takes
  `group_segment_fixed_size`, requires the descriptor's LDS_SIZE to be 0 and compares the
  three derivations with that field masked; refuses dynamic LDS (a `__local` pointer
  argument).
- **shaderc**: RADV's compute shared-memory lowering (item 1) plus `lds_size` to ACO,
  CU mode with LDS as RADV (`--wgp` forces WGP mode, for the test below), the final
  `config.lds_size` in the JSON; refuses more than 64 KiB. Regression suite: two LDS
  kernels (`lds_one_wave`, `lds_reduce`: 4 waves, `s_barrier`, `ds_read2st64`) and a
  65,540-byte refusal. Its first version passed by accident: NIR shrinks a shared array
  to the highest index written, so the test kernel now writes every element.
- **blob_test**: LDS one granule more than RSRC2 says, refused (RSRC mismatch; v1: "v1
  blob"); over 64 KiB with RSRC agreeing, refused; rounded up inside the same granule,
  accepted (same allocation); one byte past the granule, refused. Every bit flip still refused.

Two findings on the way:

1. **The code depends on the mode it was compiled for.** ACO compiled for CU mode puts
   no `s_waitcnt lgkmcnt(0)` before `s_barrier` (0 of 11 barriers in `lds_aco_big`);
   compiled for WGP mode it waits before every one (11 of 11). LLVM, in WGP mode, waits
   too (10 of 11). So `RSRC1.WGP_MODE` is not a free switch for LDS code: setting it on
   a CU-compiled binary removes an ordering the code relies on (in CU mode a
   workgroup's waves share one CU's LDS path). The `.asb` format today lists WGP_MODE
   among the mode bits a blob may choose, and `asb_pack.py --cu-mode` clears it on LLVM
   code (WGP to CU: the extra waits stay, which is safe). The opposite direction is the
   unsafe one; the WGP blob here is compiled for WGP (`shaderc --wgp`), not patched.
   **Rule (2026-11-04):** WGP_MODE comes only from the compiler (shaderc JSON, LLVM
   descriptor); no packer option sets it. `--cu-mode` (WGP -> CU) is the one change
   allowed, as an inference, and refuses code already compiled for CU mode (control in
   `make check`: LLVM built with `-mcumode`). The board checks the inference with LDS:
   `lds_cl_big_cu.asb` (the LLVM 32 KiB code in CU mode) must be bit-exact
   (`lds-llvm-32k-cu` in `tests/plans/perf-lds.tests`).
2. **LLVM over-allocates VGPRs when LDS limits occupancy.** With 32 KiB of LDS the
   metadata says 5 VGPRs (`.amdhsa_next_free_vgpr` 101, `num_vgpr` 5 in the assembly) and
   the descriptor allocates 104: as much as occupancy 4 allows (8 / 32 / 60 / 104 / 172
   VGPRs for 4 / 8 / 16 / 32 / 64 KiB). AMDGPUUsage defines the field as
   `ceil(vgprs_used / 4) - 1`; the reason for the difference is not in the sources
   checked. It does not cost occupancy (LDS already limits it). `asb_pack.py` now takes
   the descriptor's count when it is larger (what the HSA runtime would program) and
   refuses a descriptor smaller than the metadata; the 3-way RSRC check caught it first.

Test kernel (`lds.comp`, `lds_cl.cl`, `lds_ref.h`; `LDS_WORDS` 256 or 8192): 256 threads
(4 wave64) fill the whole shared array with hashes of (workgroup, index, seed), barrier,
each thread folds what the **next wave** wrote, barrier, tree reduction with a barrier per
level; `dst = acc ^ sum`. Integer results, bit-exact against the CPU. Static facts
(`make check`, `lds_static.py`):

| Blob | VGPRs | LDS bytes / LDS_SIZE | Mode | `s_barrier` with `lgkmcnt(0)` before | Occupancy by VGPRs / by LDS |
|---|---|---|---|---|---|
| `lds_aco.asb` | 8 | 1024 / 2 | CU | 1 of 11 | 20 / 20 |
| `lds_aco_big.asb` | 68 | 32768 / 64 | CU | 0 of 11 | 7 / 4 |
| `lds_aco_big_wgp.asb` | 68 | 32768 / 64 | WGP | 11 of 11 | 7 / 4 |
| `lds_cl_big.asb` (LLVM) | 104 (descriptor) | 32768 / 64 | WGP | 10 of 11 | 4 / 4 |
| `lds_cl_big_cu.asb` (LLVM, `--cu-mode`) | 104 (descriptor) | 32768 / 64 | CU | 10 of 11 | 4 / 4 |
| `ctl/ctl_lds_under.asb` | 68 | 512 / 1 | CU | 0 of 11 | 7 / 20 |

**Board results (2026-11-04, run `20261104-190815-phase4-lds`).** All five blobs bit-exact
for every thread (1 workgroup, then 1,536 workgroups x 10 repetitions); the no-dispatch
control caught 12,288 of 12,288 threads wrong; guard intact. So the WGP -> CU inference
holds on the board with LDS and barriers (`lds_cl_big_cu`). Times, 1,536 workgroups:

| Blob | min / p50 / max (us) |
|---|---|
| `lds_aco` (1 KiB) | 16.9 / 17.0 / 17.2 |
| `lds_aco_big` (CU) | 195.0 / 195.6 / 196.4 |
| `lds_aco_big_wgp` | 193.8 / 194.2 / 194.5 |
| `lds_cl_big` (LLVM, WGP) | 349.1 / 349.4 / 349.7 |
| `lds_cl_big_cu` (LLVM, CU) | 358.4 / 358.9 / 359.1 |

ACO is ~1.8x faster than LLVM here (unrolled loops, 492 vs 165 instructions). CU vs WGP
mode: within 1% for ACO, LLVM 2.7% slower in CU mode; no case for RADV's "LDS is faster
with CU mode" on this kernel, so the SDK policy item stays as written (CU with LDS by
default). The under-allocated control (`lds-under-control`, run `20261104-191542-phase4-lds`,
desktop session stopped, nothing else on `/dev/dri`): PASS: 12,288 of 12,288 threads wrong
in 3 of 3 repetitions, fence signalled, guard intact, no kernel messages, no hang. So
`RSRC2.LDS_SIZE` is what the hardware allocates, and accesses past the allocation do not
fault or hang the GPU. Results are non-zero garbage (e.g. 0x77280bda vs 0x3898f32a), so
they are not simply dropped-writes-read-as-0; whether they land in another workgroup's
LDS is not decided by this test.

**Re-run after the shaderc fidelity fix (2026-11-05, run `20261105-065142-phase4-lds`).**
shaderc now sets `cs.uses_full_subgroups` as RADV does (radv_shader_info.c: workgroup size a
multiple of the wave size), so ACO assumes EXEC = all ones at entry and the ACO blobs shrank
(`lds_aco` 696 -> 684 B, `lds_aco_big` 3140 -> 3128 B / 489 instructions, `lds_aco_big_wgp`
3148 -> 3136 B / 491); VGPRs, LDS and barriers unchanged. All eight cases PASS again,
bit-exact (the LLVM blobs did not change). Times within noise of the first run (clock not
locked): `lds_aco` 16.8 / 16.9 / 17.1, `lds_aco_big` 195.7 / 196.8 / 197.2, `lds_aco_big_wgp`
194.2 / 194.4 / 195.0 us. The under-allocated control (its blob changed the same way as
`lds_aco_big`), run `20261105-065356-phase4-lds` with the desktop session stopped (sddm
inactive since 06:53:48, test at 06:53:56): PASS, 12,288 of 12,288 threads wrong in 3 of 3
repetitions, fence signalled, guard intact, no kernel messages; the same first wrong value as
on 2026-11-04 (0x77280bda vs 0x3898f32a).

ACO unrolls the 32-iteration loops of the 32 KiB kernel (492 instructions, 489 since 2026-11-05; 68 VGPRs);
LLVM keeps them (165 instructions). Occupancy by LDS: 2 workgroups of 32 KiB per CU
(64 KiB), 4 waves each over 2 SIMDs = 4 (WGP mode: 4 workgroups over 4 SIMDs, also 4).

`lds_test` checks the interface before opening the device (v2, 256x1x1, TGID_X, the
12-byte block, and LDS bytes exactly `4 * --words`, so a blob and its reference cannot
disagree silently; `make check` proves it on 5 blobs that must be refused). Board plans:
`tests/plans/perf.tests` (CPU-only lines, remote-safe) and `tests/plans/perf-lds.tests`
(**physical access only**): no-dispatch control, 1 workgroup, then 1,536 workgroups for
each blob, and last the under-allocated control (`--expect-wrong`: passes only if the
results are wrong while the fence signals and the guard holds, which shows LDS_SIZE is
what the hardware allocates; what happens to the accesses beyond the allocation is not
in the sources checked, so the run records it).

## S7: the clocked LDS and memory loads (power track, 2026-11-30)

Two more loads for the power characterization (`research/bc250-power-characterization.md`
5.1, the matrix's L2 and L3; K-b and K-c in 8.1), in S3b's interface (`alu.comp -DARIEL_CLOCK`,
`research/bc250-power-clock-under-load.md`): the 32-byte block `{ u64 dst; u32 iters; u32 seed;
float a; u32 pad; u64 rec; }` in s0..s7 (`a` and `pad` unused), one wave64 per workgroup
(64x1x1, TGID_X), the sensor's `s_memtime` / `s_memrealtime` pair before and after one loop of
`iters` rounds, and S3b's 64-byte record per workgroup. Built by `tools/shaderc` (ACO), versioned
in `aco/` (`lds_aco_clock`, `mem_aco_clock`; `make test` there checks they are reproducible).

| Blob | Source | Per round, per wave (the disassembly) | VGPRs / LDS / mode |
|---|---|---|---|
| `lds_aco_clock.asb` | `lds.comp -DARIEL_CLOCK` (`LDS_WORDS` 64) | one element per thread: `s[l] = hash(...)`, `acc = acc * 31 + s[(l + 1) & 63]`; 22 instructions: 14 VALU (3 `v_mul_lo_u32`, no FMA), 6 SALU, `ds_write_b32` + `ds_read_b32` | 8 / 256 B / CU |
| `mem_aco_clock.asb` | `mem.comp` | the dword of thread l in chunk `j & 127` of the workgroup's 32 KiB slice at `dst + wg * 32768`, read then written back plus `seed`: 256 B read + 256 B written; 13 instructions: 6 VALU, 5 SALU, `global_load_dword` + `global_store_dword` | 8 / 0 / WGP |

With one wave per workgroup, ACO emits no `s_barrier` and no wait between the LDS write and the
read (a wave's LDS operations run in order). The LDS load writes `dst[wg * 64 + l] = acc` after
the loop (the ALU kernel's 4096 x 64 dwords); the memory load writes only its slices, so its `dst`
must hold `groups x 32 KiB` (128 MiB at 4096 workgroups, 256 MiB at 8192); with `iters` 1 a
workgroup touches only the first 256 bytes of its slice. The L2 is `num_tcc_blocks x 256 KiB`
(Mesa `ac_gpu_info.c`, the GFX10 default; the count is read in run 0a), so the buffer exceeds it
for any count below 512. A wave comes back to a chunk every 128 rounds, while the other resident
waves touch their own 32 KiB each: whether the loop streams to memory or hits in the L2 is K-c's
question on the board (`MISS / REQ`), not assumed.

**The work per round, from measured numbers** (`pm_sample --load` runs 65536 rounds of 4096
workgroups; the design asks about 0.3 s at 1000 MHz):

- LDS. `lds_aco_big` (the same element: the hash, one LDS write, one LDS read, the fold) did
  1536 x 256 x 32 = 12,582,912 elements in 196.8 us (p50, run `20261105-065142-phase4-lds`,
  above): 63.9 G elements/s, in one of the board's two clock states, which one not proven
  (`docs/BOARD-FACTS/machine-and-clock.md`, "LDS kernel"; 1000 or 2000 MHz). The load is
  4096 x 64 x 65536 = 17.18 G elements at one element per thread and round: **0.27 s** if that
  state was 1000 MHz, 0.54 s if it was 2000. Per element `lds_aco_big` issues 11.1 VALU (355 / 32,
  its reduction included) and 3.03 `v_mul_lo_u32` (97 / 32), this loop 14 and 3: if the VALU
  count sets the time, x 1.26, so 0.34-0.68 s. One element per thread is the smallest round
  (every lane writes and reads LDS), so it is the round: 0.27-0.68 s at 1000 MHz; two would be
  0.54-1.36 s.
- Memory. One dword per thread read and written is the smallest round with every lane active:
  4096 x 65536 x 512 B = 137.4 GB per dispatch. Measured, a compute fill of 64 MiB (writes only)
  ran at 336 GB/s at 2 GHz and 171 GB/s in the slow state (`docs/BOARD-FACTS/machine-and-clock.md`,
  "Locked at 2 GHz"): **0.41-0.80 s**. The board's nominal 448 GB/s
  (`docs/BOARD-FACTS/community-and-milestones.md`) bounds it from below at 0.31 s, so 0.3 s is
  out of reach for this load; its duration is measured (`c1 - c0`) on its first run.

Both stay far below `pm_sample`'s 5 s fence timeout, also at 8192 workgroups (twice as long).

**Static checks** (`clock_kernel_static.py lds|mem`, `make check`): the four clock reads outside
the loop (one pair before its first instruction, one after its back branch); the loop not unrolled
(`alu_clock_static.unroll_bad()`: one backward branch, no other branch in the body, the back branch
on an `s_cmp_*` of a counter with `iters` (s2), the counter written once, by `+ 1`, and set to 0
before the loop: K-b's `V(i)` is linear in `i` only then); LDS: a `ds_write*` and a `ds_read*`,
no vector memory and no VALU FMA (`v_fma*`, `v_fmac*`, `v_mad*`, `v_mac*` on floats) in the loop;
memory: exactly one dword load and one dword store, no LDS. Printed: the instruction classes per
round. The same unroll rule is rule 5 of `alu_clock_static.py` (judged before the body identity,
on `alu_aco.asb` and `alu_aco_clock.asb`). Controls, each refused for its own reason:
`--patch reads-in-loop` (the back branch aimed at the first `s_memtime`), `step-2` (the counter's
immediate 1 -> 2), `cmp-other` (the compare's s2 -> s1), `second-back` (a copy of the back branch
after the loop), `branch-in-body` (a forward branch in the body), on both loads (and the last
three on `alu_aco_clock.asb` under `alu_clock_static.py`); `alu_aco_clock.asb` judged as LDS
(its FMA loop), each load judged as the other kind.

`pm_sample --load` and `--soak` run both blobs. Each clocked kernel is known by its name and its
code's CRC-32 (`clk_kernels[]` in `clk_kernels.h`, shared with `alu_test`), and its `dst` is sized
by it: the ALU and LDS
loads write 256 bytes a workgroup (1 MiB at 4096 workgroups, 2 MiB at 8192), the memory load its
32 KiB slice (128 MiB at 4096, 256 MiB at 8192), each with a 64 KiB guard, in VRAM. A blob in the
interface but not in the table is refused, and a `dst` that cannot be allocated in VRAM is exit 10,
never moved to GTT. `pm_words_test.py` in `make check` derives the sizes from the sources and the
memory kernel's code (its slice offset is `s_lshl_b64` by 15) and checks them, with controls.
`alu_test --clock` sizes `dst` for the ALU kernel only (one dword per thread) and checks the
results against the ALU reference, so it accepts the ALU clock kernel alone: a blob in the clocked
interface whose name and code CRC-32 are not `clk_kernels.h`'s `alu_aco_clock` row is refused, exit
1 (`mem_aco_clock.asb` would otherwise write 128 MiB past its 1 MiB `dst`). `make check` runs
`--expect-refusal` and `--check-only` on both loads; controls: `alu_aco_clock.asb` accepted
(`--expect-refusal` exit 3), `mem_aco_clock` renamed `alu_aco_clock` and `alu_aco_clock` renamed
`alu_aco_clocx` refused, an unchanged copy with its CRCs recomputed accepted.

`pm_sample --load ... --iters 131072` (K-c, the characterization's 8.1: `pc-mem-1x` / `pc-mem-2x`
of run 0b, the memory kernel at twice the bytes on one grid): the load dispatch's `iters`, 65536
(the default, unchanged) or 131072, only with `--groups 4096` and never with `--soak`. The memory
kernel moves 512 bytes per wave and round, so its bytes double; its footprint does not (round `j`
visits chunk `j mod 128` of the same 32 KiB slice), so no kernel's `dst` changes. The brackets stay
at `iters` 1; every load record must echo the dispatch's `iters`. Duration at 1000 MHz, scaled
linearly in `iters` from the 0.41-0.80 s estimate at 65536: about 0.8-1.6 s against the 5 s fence
limit (8192 x 131072 would be 1.6-3.2 s and is refused). The file: PMS1 version 2 (a version-1
reader takes `iters` 65536); `iters` is in every kind-7 record's workgroup records, dword 2 (the
header has no free field). `pm_words_test.py` checks the 32-byte block's dword 2 (131072, with and
without the counters), the same `dst` as at 65536 for each kernel, `--iters 65536` given equal to
the default word for word, and the refusals (any other value, with `--groups 8192`, with `--soak`
or `--pairs`); controls: each IB judged with the other `iters`, and the one 131072 word set back.
`--iters 32768` (amendment 3 section 7, the K-c' third byte point, run 0b'): also `--groups 4096`
only, half the default's work, the same `dst`; `pm_words_test.py` section 5b checks its dword 2 with
and without the counters, its control and its refusal at 8192 groups.
