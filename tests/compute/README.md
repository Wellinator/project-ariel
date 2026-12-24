# Phase 2: offline shaders

| Step | What | Status |
|---|---|---|
| 1 | Hand-written GFX10 ISA (`fill.s`) + `ariel/compute.h` dispatch | done, run `20261104-140648-phase2` |
| 2 | `.asb` blobs (`ariel/shader.h`, `tools/asb_pack.py`) | done, runs `20261104-144448/144512-phase2` |
| 3 | Offline compiler probe: ACO vs LLVM | done; decision below (2026-11-04) |
| 4 | Compiled fill runs and matches | CPU part done (container); board part pending (physical access) |
| 5 | Which CU ran each workgroup (`HW_ID`) | sources checked, test written (container); board run pending (physical access) |
| S11 | Per-WGP health test (power track, below) | CPU selftest done (container); board run pending |

## Step 3: offline compiler probe (2026-11-04, all in the `ariel-dev:f44` container, no GPU)

Question: which compiler can turn shader source into gfx1013 code **plus the
metadata the SDK needs** (resource counts, RSRC values, user-SGPR layout),
offline, reproducibly?

### ACO (Mesa's compiler, used by RADV)

ACO has no stand-alone command-line tool; it runs inside RADV when a pipeline
is created. RADV can only be created on a GPU or on a fake one:

- Fedora's `mesa-vulkan-drivers` 26.2.6 (installed in a throw-away container)
  says so itself: `AMD_FORCE_FAMILY=<family> has been removed. Please use
  AMDGPU drm-shim now.` With `AMD_FORCE_FAMILY` / `RADV_FORCE_FAMILY` set to
  `gfx1013` no RADV device appears (only llvmpipe).
- The AMDGPU drm-shim (`libamdgpu_noop_drm_shim.so`) is not packaged by Fedora
  (`dnf repoquery` finds nothing); it needs a Mesa build with `-Dtools=drm-shim`.
- Even then, the output would be RADV's internal shader binary (format tied to
  the Mesa version) and RADV's own user-SGPR ABI (descriptor sets, inlined push
  constants), which the SDK would have to reverse from each Mesa release.

Possible later: compile on the board with the real RADV (pipeline creation
only, no submission) and read `VK_KHR_pipeline_executable_properties`
(statistics, disassembly). Useful for comparing code quality, not as the SDK's
compiler.

### LLVM (`clang -target amdgcn-amd-amdhsa`, already in the image)

The same fill written in OpenCL C (`-nogpulib`, builtins only):

```c
__attribute__((reqd_work_group_size(64, 1, 1)))
__kernel void ariel_fill(__global uint *dst, uint value)
{
	uint i = __builtin_amdgcn_workgroup_id_x() * 64u + __builtin_amdgcn_workitem_id_x();
	dst[i] = value;
}
```

```sh
clang -x cl -cl-std=CL2.0 -target amdgcn-amd-amdhsa -mcpu=gfx1013 -mwavefrontsize64 \
      -nogpulib -O2 fill.cl -o fill_cl.co        # links with ld.lld into a code object
llvm-objdump -d --mcpu=gfx1013 --mattr=+wavefrontsize64 fill_cl.co
llvm-readelf --notes fill_cl.co                  # AMDGPU metadata (msgpack, printed as YAML)
```

What comes out (clang/LLVM 22.1.8):

- **An ELF code object** with the kernel code (12 instructions, 72 bytes; the
  hand-written one has 6), a 64-byte **kernel descriptor** (`ariel_fill.kd`)
  and a metadata note. Layout of the descriptor: LLVM
  `llvm/include/llvm/Support/AMDHSAKernelDescriptor.h` (rsrc3/1/2 at bytes
  44/48/52, `kernel_code_properties` at 56). Decoded with the field definitions
  of Mesa `gfx10.json`:

  | Field | LLVM | Hand-written (step 1) |
  |---|---|---|
  | RSRC1 | `0xe0af0000`: VGPRS 0, FLOAT_MODE 0xF0, DX10_CLAMP, IEEE_MODE, **WGP_MODE**, MEM_ORDERED, FWD_PROGRESS | `0x40200000`: VGPRS 0, DX10_CLAMP, MEM_ORDERED |
  | RSRC2 | `0x8c`: USER_SGPR 6, TGID_X_EN | `0x86`: USER_SGPR 3, TGID_X_EN |
  | RSRC3 | 0 | 0 |
  | User SGPRs | s[0:3] private segment buffer, s[4:5] kernarg pointer, s6 workgroup id | s[0:1] destination, s2 value, s3 workgroup id |
  | Arguments | 12-byte kernarg buffer in memory, read with `s_load` | directly in user SGPRs |
  | Metadata note | VGPRs 3, SGPRs 9, kernarg 12 B, workgroup 64x1x1, wave64, private/group segment 0 | (in `fill.json`) |

- The ABI is documented and stable (AMDGPUUsage: code object V5, HSA user-SGPR
  order), so the SDK can program it without reverse engineering.
- Disassembly note: `llvm-objdump` prints gfx10 code as wave32 unless given
  `--mattr=+wavefrontsize64` (`vcc_lo` instead of `vcc`; the encoding is the
  same). `tests/compute/Makefile` now passes it.

### Decision (2026-11-04): LLVM now for compute, ACO as the main compiler from Phase 3

**Now (Phase 2, and compute in Phase 4): LLVM.** It works today, offline, in
the existing image, with a documented code object, kernel descriptor and ABI.

**From Phase 3 (graphics) on: ACO**, through a pinned Mesa build in the image
(first with the AMDGPU drm-shim, then a small tool of our own around
`aco_compile_shader()`, SPIR-V -> NIR -> ACO). Reasons:

- Graphics and SPIR-V. Phase 3 needs VS/PS/NGG, and Part III needs SPIR-V
  (what AnyPS5 produces for shaders that cannot run natively) turned into
  gfx1013 code without Vulkan. OpenCL C covers compute only; there is no
  maintained front end from SPIR-V/GLSL to LLVM's AMDGPU backend (LLPC, from
  AMDVLK, was discontinued). SPIR-V -> NIR -> ACO is what RADV runs for games
  every day, NGG and gfx10 hardware workarounds included.
- Our own ABI. `aco_compile_shader()` (Mesa `src/amd/compiler/aco_interface.h`)
  takes the user-SGPR layout from the caller (`struct ac_shader_args`), so the
  SDK keeps its own console-style ABI instead of RADV's.
- A clean comparison. Phase 5 and III.5 compare against RADV to isolate the
  cost of the API and driver. With ACO the GPU code of a shader is the same as
  RADV's, so any frametime difference comes from the submission path, which is
  what the project claims to improve. With another compiler, every difference
  would mix "driver" and "shader code".
- Performance. The compiler does not touch the project's central gains (CPU
  per draw, frametime consistency); the GPU ceiling does not change either.
  ACO's biggest PC advantage (compile time, stutter) does not apply offline.
  On ALU-heavy shaders the expectation is ACO equal or slightly better; this
  is to be measured here, not assumed (plan below).

Cost accepted: Mesa's internal API changes between versions, so the Mesa
commit is pinned and the tool is updated deliberately. Fallback if pinning
proves unworkable in Phase 3: NGG shaders in hand-written ISA or LLVM IR for
the cube (fine for a PoC, does not scale to Part III).

LLVM stays as the reference disassembler (`llvm-objdump`, also for Part II
step A) and as a second opinion on compute shaders.

SDK consequence: the loader must not care which compiler made a blob. `.asb`
v2 describes the user-SGPR layout generically (a table: "SGPR n holds X"),
instead of assuming the HSA layout LLVM uses.

Measurements planned:

1. Step 4: hand-written fill vs LLVM fill (do extra instructions cost anything
   in a memory-bound shader?), and the LLVM fill in WGP vs CU mode (one RSRC1 bit).
2. Phase 4: an ALU-heavy compute shader compiled by ACO (RADV on the board,
   pipeline creation only, no submission) and by LLVM, same loader and
   dispatch, GPU time p50/p99.

What step 4 has to add to use LLVM:

1. `asb_pack.py` reads the code object: code from the kernel entry (must be
   256-byte aligned; it is: `.text` is aligned to 256), counts from the
   metadata note, RSRC1/2/3 from the kernel descriptor.
2. `.asb` v2: a generic user-SGPR table (for LLVM: s[0:3] private segment
   buffer, s[4:5] kernarg pointer; then the workgroup ids) and the kernarg size.
3. The loader's RSRC rule changes: today it requires RSRC1/2/3 to equal its own
   computation. LLVM sets mode bits the loader does not derive (FLOAT_MODE,
   IEEE_MODE, WGP_MODE, FWD_PROGRESS). New rule: the resource fields (VGPRS,
   USER_SGPR, TGID_*, TIDIG_COMP_CNT, SCRATCH_EN, LDS_SIZE) must match the
   counts; mode bits are allowed only from an explicit list; anything else is refused.
4. Kernarg: the SDK allocates the 12-byte argument block per dispatch (frame
   scratch), puts its address in s[4:5], and zeroes s[0:3] (no scratch, so the
   private segment buffer is never read: `private_segment_fixed_size` 0).
5. WGP mode is new for us: the hand-written shader ran in CU mode. Step 4 runs
   the LLVM shader with the compiler's RSRC1 as is, compared against the
   step 1 result.

## Step 4: the LLVM fill, packed from the code object (2026-11-04)

### CPU part (done, all in the `ariel-dev:f44` container)

**`.asb` v2** (`sdk/include/ariel/shader.h`; the loader still accepts v1).
The header grows from 128 to 208 bytes; the first 96 bytes are unchanged. New:

- a **user-SGPR table**, one entry per SGPR or SGPR group, in SGPR order with no
  gaps: `PRIVATE_SEGMENT_BUFFER` (4, zeroed), `KERNARG_PTR` (2),
  `USER_U32` (1) and `USER_ADDR64` (2), the last two with a byte offset into the
  argument block;
- the **argument block** size and alignment. A shader takes one block laid out
  like a C struct; the table says how it gets there. The hand-written fill and
  the LLVM fill take the same block, `{ u64 dst; u32 value; }`:

  | Blob | Table | How the arguments arrive |
  |---|---|---|
  | `fill.asb` (hand-written, `fill.json`) | `s0=addr64@0 s2=u32@8` | in SGPRs, as in step 1 |
  | `fill_cl.asb` (LLVM) | `s0=psb s4=kernarg` | block copied into frame scratch; address in s[4:5] |

  This is the PS5 model too: a fixed set of user-data SGPRs, typically one
  pointer to a table in memory, defined by the SDK, not by the compiler.
  The workgroup ids still come from `TGID_*` in RSRC2 (s3 for the hand-written
  fill, s6 for LLVM's).

**RSRC rule** (loader, `ariel_cs_rsrc()`):

- resource fields are computed from the counts and must match: VGPRS, SGPRS
  (0 on GFX10), USER_SGPR, TGID_*, TIDIG_COMP_CNT, SCRATCH_EN and LDS_SIZE (0,
  not supported yet), RSRC3 (0);
- RSRC1 mode bits come from the blob (v2), only from an explicit list:
  FLOAT_MODE, DX10_CLAMP, IEEE_MODE, WGP_MODE, MEM_ORDERED, FWD_PROGRESS;
- any other bit is refused: RSRC1 PRIORITY, PRIV, DEBUG_MODE, BULKY,
  CDBG_USER, FP16_OVFL, reserved bits; RSRC2 TRAP_PRESENT, TG_SIZE_EN,
  EXCP_EN*, bit 31. v1 blobs keep the old rule (default mode
  DX10_CLAMP | MEM_ORDERED).

Field positions: Mesa `gfx10.json` and LLVM `AMDHSAKernelDescriptor.h`
(llvmorg-22.1.8) agree on every bit both list; LLVM also names DEBUG_MODE (22),
BULKY (24), CDBG_USER (25), FP16_OVFL (26).

**`tools/asb_pack.py --elf`** reads the code object (pyelftools; the AMDGPU
metadata note is msgpack, decoded by a 60-line strict decoder because the image
has no msgpack module):

- the kernel descriptor (`ariel_fill.kd`, 64 bytes): RSRC1/2/3,
  `kernel_code_properties`, segment sizes, entry offset; reserved bytes must be 0;
- the metadata note: VGPR/SGPR counts, kernarg size/alignment, argument layout,
  `reqd_workgroup_size`, wave size, WGP mode;
- the code: the **whole `.text`** (320 bytes), which must start at the kernel
  entry (`kd + kernel_code_entry_byte_offset` = 0x580 + 0x1080 = 0x1600, the
  start of `.text`, 256-byte aligned). `.text` also holds a callable copy of
  the kernel (`__clang_ocl_kern_imp_ariel_fill`) and LLVM's `s_code_end`
  padding. Copying the whole section keeps any call inside `.text` valid; the
  packer refuses any other loadable data the code could address (only the
  64-byte descriptors may live in `.rodata`), dynamic relocations, LDS,
  scratch, dynamic stack, kernarg preload, and any SGPR input other than the
  private segment buffer and the kernarg pointer;
- the user-SGPR table in HSA order (AMDGPUUsage, "SGPR Register Set Up Order"),
  checked against RSRC2.USER_SGPR;
- `--args ptr,u32` checks the kernarg layout against the argument block the
  SDK will build (offsets 0/8, sizes 8/4).

Three independent derivations of the registers agree: LLVM's kernel descriptor,
the packer's rule from the counts, and the C loader's rule:
`0xe0af0000 / 0x0000008c / 0`. `fill_cl_cu.asb` is the same blob with
RSRC1.WGP_MODE cleared (`0xc0af0000`), for measurement (b).

Packer refusals, one test kernel each (scratch dir, not versioned):

| Kernel | Refused with |
|---|---|
| `__local` array + barrier | LDS (group segment) not supported yet |
| `__constant` table | section .rodata (96 bytes) could hold data the code addresses |
| no `reqd_work_group_size` | kernel needs reqd_work_group_size |
| arguments swapped `(uint, uint *)` | argument 0: offset 0 size 4 by_value, expected 0 8 global_buffer |
| `volatile` private array | scratch (private segment) not supported yet |

**Kernarg** (`ariel_frame_dispatch()`, `compute.h`): the argument block is
copied into the frame's scratch (16-byte minimum alignment, HSA), followed by
`sfence` (the upload heap is write-combined), and its address goes into
s[4:5]; s[0:3] are zeroed (`private_segment_fixed_size` 0, SCRATCH_EN 0, so the
private segment buffer is never read). The shader reads the block with
`s_load` through the scalar cache; `ariel_ring_begin()`'s ACQUIRE_MEM already
invalidates it (GLK_INV), so a reused slot is never read stale. The per-iteration
fill value in `compute_test` would catch a stale block.

**`blob_test`** (CPU only):

| Blob | Result |
|---|---|
| `fill.asb` (v2, hand-written) | = the step 1 shader; the table turns the argument block into step 1's raw user dwords; 45 corruptions refused for the right reason; all 224 code and 1,664 header single-bit flips refused |
| `fill_v1.asb` (v1) | = the step 1 shader; 19 corruptions; 224 + 1,024 bit flips refused |
| `fill_cl.asb` (LLVM) | descriptor values, HSA table (s[0:3] = 0, s[4:5] = kernarg address), entry at `.text` start; 46 corruptions refused; 2,560 + 1,664 bit flips refused |
| `fill_cl_cu.asb` | same, WGP_MODE cleared |

Allowed mode bits (WGP_MODE, IEEE_MODE, FLOAT_MODE) toggled in the header
give a different but still valid blob: accepted, as they must be. For WGP_MODE
the parser cannot know better: the code does not say which mode it was compiled
for, and it matters (ACO and LLVM emit different barrier waits for each mode;
`tests/perf/README/lds.md`, "LDS"). So the rule lives in the writer: the bit comes only
from the compiler, and `asb_pack.py --cu-mode` (WGP -> CU, inferred safe, as for
`fill_cl_cu.asb`) is the only change allowed (`shader.h`).

**`compute_test`**: v2 blobs go through the table (`ariel_frame_dispatch`).
The identity lock now also requires the table to produce step 1's raw user
dwords, so `--blob fill.asb` emits exactly step 1's state. `--compiled` replaces
the identity lock for compiler-made code with an interface check (v2, kernarg,
wave64, 64x1x1, TGID_X only, 12-byte arguments).

### Board part (2026-11-04)

- `tests/plans/compute.tests` (remote-safe): 17/17 PASS (run `20261104-185746-phase2`).
- `tests/plans/compute-llvm.tests`: 18/18 PASS (run `20261104-190025-phase2-llvm`). First
  dispatch of compiler-made code: the LLVM fill (WGP and CU mode) and the ACO fill
  (`tests/compute/aco/`) correct at 1 KiB, 4 MiB VRAM and GTT, guard intact, no-dispatch
  controls caught. Measurements, 50 iterations, min / p50 / max in us:

  | Fill | 4 MiB | 64 MiB |
  |---|---|---|
  | hand-written (6 instr.) | 28.6 / 29.0 / 29.8 | 199.4 / 199.6 / 392.3 |
  | LLVM, WGP mode | 29.0 / 29.3 / 30.2 | 199.6 / 200.1 / 393.5 |
  | LLVM, CU mode | 29.0 / 29.4 / 30.8 | 199.6 / 200.1 / 392.9 |
  | ACO (8 instr.) | 28.3 / 28.8 / 29.6 | 199.4 / 199.8 / 393.0 |
  | hand-written again | | 199.4 / 199.7 / 392.7 |

  (a) hand-written vs LLVM and (c) ACO: equal within 1%; the fill is memory-bound, so
  instruction count does not show. (b) WGP vs CU: no difference. The 64 MiB p50 is
  336 GB/s; the max (~393 us, 171 GB/s, the step 1 figure) is the same 2x clock state
  seen in Phase 1 and in `tests/perf/README/alu-aco-llvm.md` (board results): step 1's 171 GB/s was
  measured in the slow state.

  Re-run with the clock locked at 2000 MHz (`oberon-governor` range 2000-2000; run
  `20261104-193036-phase2-llvm`), min / p50 / max in us:

  | Fill | 4 MiB | 64 MiB |
  |---|---|---|
  | hand-written | 16.6 / 16.8 / 17.1 (250 GB/s) | 199.4 / 199.5 / 199.9 (336 GB/s) |
  | LLVM, WGP mode | 16.8 / 17.0 / 17.8 | 199.7 / 200.0 / 204.5 |
  | LLVM, CU mode | | 199.7 / 199.9 / 200.6 |
  | ACO | 16.6 / 16.8 / 17.4 | 199.5 / 199.6 / 200.0 |

  The 4 MiB runs above (~29 us) were all in the slow state: a short burst never made
  the governor raise the clock. Locked, the 64 MiB max no longer doubles. Conclusions
  (a)-(c) stand: all fills equal within ~1%.

## Step 5: which WGP / SIMD ran each wave (2026-11-04)

### HW_ID on GFX10, from the sources

GFX10 has no single `HW_ID` register: it was split into `HW_ID1` and
`HW_ID2`, read with `s_getreg_b32` (hwreg ids 23 and 24; LLVM `SIDefines.h`
`ID_HW_ID1/2`, `AMDGPUAsmUtils.cpp` names `HW_REG_HW_ID1/2` for GFX10+). Three
sources agree on the fields (Linux `gc_10_1_0_sh_mask.h` `SQ_WAVE_HW_ID1/2`,
Mesa `gfx10.json`, and Mesa `ac_debug.c`, which decodes umr wave dumps):

| Register | Fields |
|---|---|
| HW_ID1 | WAVE_ID [4:0], SIMD_ID [9:8], WGP_ID [13:10], SA_ID [16], SE_ID [19:18] |
| HW_ID2 | QUEUE_ID [3:0], PIPE_ID [5:4], ME_ID [9:8], STATE_ID [14:12], WG_ID [20:16], VM_ID [27:24], COMPAT_LEVEL [30:29] |

What the sources say, and what they do not:

- **There is no CU field.** HW_ID1 names the WGP; Mesa's own debug code stores
  WGP_ID as "cu" on GFX10. SIMD_ID has 2 bits, so up to 4 SIMDs per WGP
  (the usual RDNA description is 2 per CU; not confirmed in these sources).
  Which SIMDs belong to which CU is not stated anywhere I found. Hypothesis: SIMD 0-1 = CU 0, SIMD 2-3 = CU 1.
- **Harvesting is per WGP.** The kernel reads the inactive-WGP masks
  (`CC_GC_SHADER_ARRAY_CONFIG`, `GC_USER_SHADER_ARRAY_CONFIG`) and turns each
  active WGP w into CU bits 2w and 2w+1 (`gfx_v10_0_get_cu_active_bitmap_per_sh()`);
  `amdgpu_kms.c` copies that bitmap into `drm_amdgpu_info_device.cu_bitmap[SE][SA]`.
  So user space knows exactly which WGP ids exist, and the BC-250's 24 CUs
  should be 12 WGPs, 3 per SA. Their ids need not be 0..2.
- **Placement rule** (LLVM AMDGPUUsage, "Memory Model GFX10-GFX11"): the waves
  of one work-group run in the same WGP; in CU mode in the same CU, in WGP mode
  possibly in both CUs of the WGP.

### Test (`hwid.s`, `hwid_test.c`, `tests/plans/compute-hwid.tests`)

`hwid.s` (hand-written, 30 instructions, 10 VGPRs): every wave reads HW_ID1/2,
takes `s_memrealtime`, busy-waits `spin` x `s_sleep 1` so that waves stay
resident and spread, takes `s_memrealtime` again, and lane 0 writes a 32-byte
record `{HW_ID1, HW_ID2, wg, wave | magic, t0, t1}` at `wg * waves_per_wg + wave`.
Arguments come through the v2 table: `s0=addr64@0 s2=u32@8 s3=u32@12`
(record base, spin, waves per workgroup). Three blobs: 1 wave per workgroup
(CU mode), 4 waves (CU mode), 4 waves (WGP mode).

`hwid_test` checks (exit 4 if any fails, because then the decode is wrong):

- every record written, with its own workgroup and wave index; guard intact;
- SE and SA in range, and the WGP active in the kernel's `cu_bitmap`;
- all waves of a workgroup on the same SE/SA/WGP.

And reports: waves per WGP and per SIMD, active WGPs used, HW_ID2 values
(ME/PIPE/QUEUE/VM_ID), the largest number of waves resident at once (from
t0/t1 order only), and for 4-wave CU-mode workgroups whether any of them
mixed SIMDs {0,1} and {2,3}: if one does, the CU hypothesis is refuted.
Control: `--no-dispatch` must see every record missing.

Built and blob-checked in the container (`blob_test --generic` on the three
blobs: 45 corruptions refused, every bit flip refused). Disassembly matches
`hwid.s` (`hwid.lst`).

### Board results (2026-11-04, run `20261104-190443-phase2-hwid`: 11/11 PASS)

- **Topology:** `cu_bitmap` 0x3f in each of SE0/SE1 x SA0/SA1, so WGPs **0, 1, 2** are
  active in every SA: 12 WGPs = 24 CUs (`cu_active_number` 24). `amdgpu_dump_states`
  (run `20261104-185938-tools-mesa`) agrees and adds `num_cu_per_sh` 10: of up to 5 WGPs
  per SA, the upper 2 (WGPs 3 and 4) are disabled in every SA.
- Every record correct; every wave on an active WGP; all waves of a workgroup on one
  WGP (0 outside, 7,200 multi-wave workgroups). All 12 WGPs used, evenly (2,400 waves
  each, 600 per SIMD). Up to 960 waves resident at once = 20 per SIMD x 48 SIMDs.
  HW_ID2: ME 0, PIPE 0, QUEUE 6, VM_ID 6-7.
- **CU inside the WGP:** the hypothesis "SIMD 0-1 = CU0, 2-3 = CU1" is **refuted**: in
  CU mode every 4-wave workgroup used SIMDs **{0,2} or {1,3}** (3,600 + 3,600), never
  both parities; in WGP mode every one used {0,1,2,3} (the control: the decode sees the
  mixing when it happens). So the CU is **SIMD_ID bit 0** (0,2 = one CU, 1,3 = the
  other). Measured, not from a source; `hwid_test` now prints the SIMD-set histogram
  and both hypotheses.

The analysis is in `hwid_analyze.h`, shared with `hwid_selftest` (CPU only,
also in the remote-safe `tests/plans/compute.tests`): synthetic records on a
BC-250-like topology (2 SE x 2 SA, WGPs 0/2/4 active), clean and with one
planted defect per case (unwritten record, wrong wave or workgroup index,
harvested WGP, missing SE, a wave on another WGP, mixed SIMD pairs, t1 < t0,
undocumented bits), plus the field macros against the kernel's masks and the
overlap sweep on known intervals: 22 checks pass (the SIMD-set histogram added after
the board run). It caught a real bug before
the board run: the "known bits" mask included HW_ID1 bit 17, which is not a
field (SA is bit 16, SE bits 18-19).

## Per-WGP health test (power track S11, 2026-12-11)

Why: the S11 kernel patch enables CUs fused off at manufacture (24 -> 36, later 40;
`research/bc250-cu-count.md`); a bad one may compute wrong results silently. Design:
`research/bc250-cu-count/facts.md` section 5, "Detection (a per-CU test)". Files: `wgp_health.s` (hand-written, 4 waves per
workgroup, CU mode, `wgp_health_w4_cu.json`), `wgp_health_analyze.h` (reference and judge),
`wgp_health_test.c`, `wgp_health_selftest.c`, plan `tests/plans/compute-health.tests`.

What each lane runs (its answer computed again on the CPU): a float chain `f = fma(f, 1 - 2^-11,
0.5)` (`v_fma_f32`, one rounding, as C's `fmaf()`), an integer chain `i = i * 0x9E3779B1 +
0x7F4A7C15; i ^= i >> 15`, both `--iters` times (default 2048); an LDS write and a read of another
lane's word (`ds_write_b32` / `ds_read_b32`); a `global_load_dword` from a 256 KiB table; one
`global_store_dwordx4` of the four results, each mixed with the lane's global index `g = wave * 64
+ lane`: the seeds repeat every 1024 waves, `g` does not, so a stale LDS word or a store landing
in a twin wave's slot cannot match. Lane 0 writes the wave's `HW_ID1` / `HW_ID2` header (hwid.s's
decode). The dispatch is sized from `cu_bitmap`: 512 waves per active WGP, so the same
command serves 24, 36 and 40 CUs. The SDK's `COMPUTE_STATIC_THREAD_MGMT_SE*` is 0xFFFFFFFF
(`sdk/src/compute.c`), so the SDK masks no CU.

The verdict, per WGP of the kernel's `cu_bitmap` (one `[wgp]` line each, then `[verdict]`):
PASS = in every repetition (judged one by one, not summed), every WGP >= N = 64 waves and each of
its 4 SIMDs >= 8; no wave outside the bitmap; every header and every result word right. N: the mean is 512 per WGP (128 per
SIMD), and the Phase 2 board run split waves evenly over WGPs and SIMDs (2,400 per WGP, 600 per
SIMD, above); 64 and 8 are 1/8 and 1/16 of the mean, low enough for an uneven but working
dispatcher, high enough that each CU (SIMD_ID bit 0, measured above) runs the workload at least
16 times. Exit codes: 3 headers missing, 4 a wave outside the bitmap, 5 guard, 6 wrong results
(the `WRONG` lines name the WGPs; the first wrong word's wave, lane, kind, value and expected value
on stderr), 7 coverage (`LOW`).

Controls. CPU, `make -C tests/compute check` (`wgp_health_selftest`, 33 checks): the reference
against first iterations computed by hand; clean 24-, 36- (SA0 WGPs 0-4, SA1 WGPs 0-3 per SE) and
40-CU tables PASS; one wrong word of each kind on one WGP FAILs with exit 6 naming that WGP and no
other; a WGP of the bitmap that no wave reached, one with a SIMD no wave used, and one reached in
repetition 1 only (the sum would pass) FAIL with exit 7; the coverage boundary (64 / 8 pass,
63 / 7 fail); an inactive WGP added to the bitmap is the only LOW one; a wave outside the bitmap
exit 4; an unwritten header, or one with the magic but the wrong workgroup or wave index, exit 3;
an unwritten lane exit 6; twins 1024 waves apart share no expected word, and a slot holding its
twin's words fails all 256. Board, on real records: `--no-dispatch` (every header missing),
`--inject` (one bit flipped in the CPU's copy: exactly that word, on wave 0's WGP),
`--extra-wgp 1.1.4` (an inactive WGP added to the judged bitmap: coverage fails on it and on no
other; valid only while that WGP is off).

Build: the blobs are run-time data, never a program's prerequisite, so ArielOS's board build
(`make -B` of the programs in `ariel-os-builder`, which has no LLVM) builds `wgp_health_test`,
`hwid_test`, `blob_test` and `compute_test` from the tree as built in `ariel-dev`. Checked with
`tools/ariel.py`'s `os_build_script` in `ariel-os-builder:2025.02.19` (all six programs x86-64
ELF); control: the previous Makefile fails there at `llvm-mc` (hwid_test needed the hwid blobs).

What it does not prove: no image sample (this folder has no image plumbing; the graphics tests
cover the texture path, not per WGP); no scalar memory or instruction-cache stress beyond the
kernel's own fetch; no transcendental or f64 units; one LDS word per lane, not the whole 64 KiB;
a CU that fails only under heat or a particular voltage needs the run at the clock and
temperature where it fails (the plan runs 1000 and 2000 MHz, cold). A PASS says the WGPs ran
this workload right, at these clocks, this time. Not run on the board yet.

### HW_ID1's WGP_ID is not the cu_bitmap position (2026-12-12, 36 CUs)

At 36 CUs (kernel patch 0005) the newly enabled WGPs report `WGP_ID` 8 (position 3) and 9
(position 4); ids 0-2 stay positions 0-2 (`research/bc250-cu-count/board-results.md`, "Step 2, 36 CUs active").
`hwid_analyze.h` holds the one decode both tools use (`hwid_wgp_map_board`, `hwid_wgp_pos()`): 0-2,
8 -> 3, 9 -> 4, every other id unmapped. An observation on this board, not a documented layout;
open: whether ids 3-7 / 10-15 occur, and whether position 4 still reports 9 when position 3 is
off (a non-consecutive mask run answers it). A wave the decode cannot place on the bitmap is never
folded: both tools print one `[outside] SE s SA a WGP_ID id` line per raw id (unmapped, or mapped
outside the bitmap) and exit 4, so a new numbering shows up by its raw ids. The `[hwid]` / `[wgp]`
lines print each position's id. Controls (`hwid_selftest` 24 checks, `wgp_health_selftest` 33):
synthesized ids 8 / 9 at 36 CUs PASS, counted at positions 3 / 4; an unmapped id (5) is reported
under its raw id and fails; the 24-CU tables pass with or without the map; the same 36-CU table
judged with an identity map (no 8 -> 3, 9 -> 4) fails with exit 4.
