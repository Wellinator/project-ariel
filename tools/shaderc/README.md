# ariel-shaderc: SPIR-V -> GFX10 code with ACO, in the SDK's ABI

Offline shader compiler for the SDK: Mesa's ACO (the compiler RADV uses), called
directly through `aco_compile_shader()`, with the SDK's own user-SGPR layout
instead of RADV's. No GPU, no Vulkan, no drm-shim.

```sh
# inside ariel-mesa (docker/mesa/)
docker run --rm -v <repo>:/work -w /work/tools/shaderc ariel-mesa:26.2.6-f44 make test
./ariel_shaderc in.spv --target gfx1013 --name NAME --out-bin X.bin --out-json X.json [--cu]
python3 ../asb_pack.py --code X.bin --meta X.json --out X.asb
make radv-cmp   # resource-table cases vs RADV on the gfx1013 drm-shim (radv_cmp.py)
```

`make radv-cmp` compiles each resource-table case (`tests/graphics/desc_read.comp`, `tests/res_*`)
with ariel-shaderc and with RADV itself (`tools/aco_probe --set0`, same descriptor set) and
requires the same instructions in the same order, the same modifiers (a16, offen, clamp, ...)
and the same memory offsets; register numbers differ by our ABI (table in s0, RADV's set in
s2). Two controls check that the comparison sees a different shader and a dropped modifier.

## The board's Mesa (checked 2026-11-05)

The image pins upstream Mesa 26.2.6. The board runs Terra's `mesa-vulkan-drivers`
26.2.4-1.fc44 (vendor Terra, `rpm -q`), which may carry patches of its own. "The same code as the
board's RADV" has been checked twice:

- **Upstream 26.2.4.** The image builds with `MESA_VERSION=26.2.4` (`docker/mesa/Dockerfile`;
  the tarball's SHA256 `bce5f7fb...` is the one in Mesa's `docs/relnotes/26.2.4.rst`), giving
  `ariel-mesa:26.2.4-f44`. In it, `make test` rebuilds every versioned output **byte for byte
  equal** to the 26.2.6 golds: `tests/compute/aco`, `tests/graphics/aco` (with `cube_vs`), `tests/perf/aco`, and the
  20 `tests/gold` cases. `make radv-cmp` is all equal against RADV 26.2.4. The source diff
  26.2.4 -> 26.2.6 in what shaderc uses is small. ACO changed in 6 files: two bug fixes that can
  change code (`aco_optimizer_postRA.cpp` `can_rewrite_def()` for exec reassignment;
  `aco_select_nir_alu.cpp`, undef halves of packed 16-bit vectors), the rest refactoring or below
  GFX10. NIR changed in a few narrow places (`iadd3` restricted to 64 bits, `tex` CSE, loop
  continue constructs), and `radv_nir_lower_vs_inputs.c` changed only for 64-bit formats. None of
  them touches the shaders we have.
- **The board itself.** `tests/plans/tools-aco.tests` has the board's RADV compile the `radv_cmp`
  cases (pipeline creation only, nothing submitted). `board_cmp.py` then compares the board's
  final assembly with ours under `radv_cmp`'s rules. Run `20261105-122325-tools-aco`: **all 9
  cases equal**, the 4 VS both in order with RADV's argument layout and as a multiset as shipped;
  both controls seen. As in `radv_cmp`, register numbers and non-memory immediates are not part
  of the comparison.

Both checks hold for these shaders and these Mesa versions. A board Mesa update means running
`tools-aco` again.

## What it does

1. `spirv_to_nir` with RADV's options, then a faithful subset of RADV's NIR
   passes for compute (Mesa 26.2.6: `radv_shader_spirv_to_nir`, `radv_optimize_nir`,
   `radv_postprocess_nir`), same order and options. Each block in
   `ariel_shaderc.c` names the RADV function it comes from.
2. **The ABI is ours**: the push-constant block is the argument block, and push
   dword i goes to user SGPR s<i> (RADV's inline push constants, without RADV's
   `ring_offsets` pair in s[0:1]); then the workgroup ids that are used; v0..v2
   are the local ids. The `.json` it writes describes this as an `.asb` v2 table
   (`u32` entries), so `asb_pack.py` and the SDK loader check it like any other blob.
3. Target info: `ac_fill_compiler_info()` with `CHIP_GFX1013` / `GFX10` and the
   board's `num_shader_visible_vgprs` (1024 = 512 wave64 VGPRs per SIMD; the only kernel
   field it reads for compute), from `amdgpu_dump_states` (`docker/mesa/gfx1013_device.inc`).
   It equals the GFX10 default, so no blob changed; shaderc refuses to run if the result
   is not 512. ACO gets the real family, so any gfx1013-specific rule
   in ACO applies. `--target navi10` exists only to compare with RADV.
4. RSRC mode bits as RADV sets them for compute: DX10_CLAMP, FLOAT_MODE from ACO,
   MEM_ORDERED, and WGP_MODE (RADV's rule: compute without LDS uses WGP mode, with LDS
   CU mode; `--cu` / `--wgp` force one, and ACO compiles for it: WGP-mode code waits for
   its LDS accesses before each barrier, CU-mode code does not). The mode goes into the
   `.json` because it belongs to the code: the `.asb` parser cannot tell which mode a
   binary was compiled for, so `asb_pack.py` takes it only from the compiler and never
   turns CU code into WGP code (`shader.h`). Only s_code_end padding
   after the code is dropped.
5. Shared memory (LDS, up to 64 KiB): the byte count ACO reports (`config.lds_size`)
   goes into the `.json` as `"lds"`; `asb_pack.py` and the loader encode RSRC2.LDS_SIZE
   (`tests/perf/README/lds.md`, "LDS").

Refused for now (exit 2, with the reason; `tests/` has one kernel per reason): descriptors (UBO/SSBO/images/samplers;
use `buffer_reference` + push constants), LDS over 64 KiB, scratch, push constants with a
dynamic offset, constant data next to the code, `gl_NumWorkGroups`, local
invocation index / subgroup id (TG_SIZE), variable workgroup size, wave32.

## First result (2026-11-04): the fill

`tools/aco_probe/fill.comp` -> `tests/compute/aco/fill_aco.bin` (versioned, so the
`ariel-dev` image can pack it; `make test` checks the output is reproducible):

- gfx1013, 8 instructions, 48 bytes, 4 VGPRs; s[0:1] address, s2 value,
  s3 workgroup id: the same interface as the hand-written `tests/compute/fill.s`.
- **Same code as RADV.** On navi10 the listing equals RADV's own (through the
  drm-shim, `tools/aco_probe`) after shifting every SGPR by 2 (RADV's
  `ring_offsets` in s[0:1]). For this shader the gfx1013 and navi10 bytes are equal.
- LLVM (`disasm.py`, `llvm-mc --mcpu=gfx1013`) disassembles it with no invalid
  instruction, listing equal to ACO's.
- `.asb`: RSRC1 0x602c0000 (FLOAT_MODE 0xc0, DX10_CLAMP, WGP_MODE, MEM_ORDERED),
  RSRC2 0x86; `blob_test --generic` passes.
- FLOAT_MODE differs from LLVM's (0xc0 vs 0xf0): ACO/RADV flush FP32 denormals by
  default, LLVM's OpenCL keeps them. Irrelevant for the fill, worth knowing for ALU shaders.

Not run on the GPU yet: `tests/plans/compute-llvm.tests` (physical access only) has the
ACO fill next to the hand-written and LLVM ones.

## Floating-point controls (2026-11-04)

Two SPIR-V capabilities RADV supports are accepted, for code that needs fused
multiply-add (`tests/perf/README/alu-aco-llvm.md`):

- `FMAKHR` (SPV_KHR_fma, RADV `VK_KHR_shader_fma`): `OpFmaKHR` becomes a strict NIR
  `ffma` -> `v_fma_f32`. GLSL `fma()` alone becomes `ffma_weak`, which Mesa splits on
  gfx10 and ACO turns into `v_mad_f32` (product rounded first) when FP32 denormals are
  flushed, the default (FLOAT_MODE 0xc0).
- `DenormPreserve` (SPV_KHR_float_controls): ACO sets FLOAT_MODE 0xf0 and can no
  longer use `v_mad_f32`, so the same GLSL `fma()` is fused.

## Regression suite (`tests/`, 2026-11-04)

`make test` also runs `tests/run.py` over `tests/cases.txt`: 7 kernels that must
compile and 8 that must be refused. Outputs are versioned in `tests/gold/`
(`make update` rewrites them, and the fill's, after a deliberate change).

| Kernel | Exercises | Code | VGPRs | User SGPRs | RSRC2 |
|---|---|---|---|---|---|
| `int_arith` | mul, shifts, xor, `/` and `%` by run-time values (`v_rcp_f32` sequence) | 252 B | 12 | 5 | 0x8a |
| `float_alu` | fma, sqrt, exp2, min, a float push constant | 104 B | 8 | 5 | 0x8a |
| `loop` | trip count from a push constant (loop kept, backward branch) | 92 B | 8 | 3 | 0x86 |
| `divergent_if` | if/else on `i & 1` with a loop in one side (EXEC masking, `s_cbranch_execz`) | 192 B | 8 | 5 | 0x8a |
| `int64` | 64-bit mul/shift/add/sub, 64-bit loads and stores | 156 B | 12 | 6 | 0x8c |
| `many_push` | 16 push dwords (s0..s15, the maximum), 8x8 workgroup, TGID x/y in s16/s17 | 164 B | 8 | 16 | 0x9a0 |
| `ids3d` | 4x4x4 workgroup: TGID x/y/z, TIDIG_COMP_CNT 2 | 132 B | 8 | 4 | 0x1388 |

All have FLOAT_MODE 0xc0 and WGP mode (RSRC1 0x602c000N).

Per compiled kernel: identical to gold; LLVM decodes every instruction; the
`.json` ABI equals the case's expectation (push dwords, TGID, TIDIG, workgroup,
FLOAT_MODE); the listing has the case's patterns (e.g. a backward branch for
`loop`, `input:v2` = the first instruction naming v2 reads it, for `ids3d`);
`asb_pack.py` accepts it and `blob_test --generic` passes.

Refused (exit 2, reason checked): shared memory, an SSBO binding, a push
constant indexed at run time, 17 push dwords, a constant table indexed at run
time (constant data), `gl_NumWorkGroups`, `gl_LocalInvocationIndex` in a 2D
workgroup (TG_SIZE), a 1 KiB private array indexed at run time (scratch).

Controls, each showing a check sees its defect: a gold file with one byte
changed; code with `0xffffffff` appended (LLVM: invalid encoding); metadata with
0 VGPRs (`asb_pack.py`); a blob with a code byte flipped (`blob_test`); an ABI
expectation off by one; every asm pattern must *not* match the plain fill (this
caught a weak `v2` pattern: the fill uses v2 as a temporary); every refusal
reason matches only its own case; and `--control-skip-shared-lowering` must be
stopped by the pre-ACO guard (exit 3).

What the suite found in v0 (fixed):

- **Two crashes.** Shared memory and a large private array reached ACO as
  unlowered variable derefs; ACO's isel error path prints to
  `program->debug.output`, which `aco_interface.cpp` never sets (RADV never
  gets there), so it segfaulted. v0 was missing RADV passes: the compute
  shared-memory lowering (`radv_shader_spirv_to_nir`:
  `nir_opt_shared_vars_to_subgroup`, `nir_lower_vars_to_explicit_types`,
  `nir_lower_explicit_io` for shared), and from `radv_compile_cs()`
  `ac_nir_lower_indirect_derefs` (arrays >= 256 B to scratch, smaller ones to
  if-else trees), `nir_lower_vars_to_ssa` and the second `radv_optimize_nir`;
  also `nir_lower_disordered_control_barriers`, `nir_propagate_invariant` and
  `nir_lower_flrp`. Now ported (the fill's code did not change), and a guard
  refuses any deref left before ACO (exit 3, "a RADV pass is missing").
  Scratch is refused from `nir->scratch_size` before ACO, because the ABI has no
  scratch arguments yet. Not covered yet: scratch from ACO's register spilling
  (refused after ACO via `scratch_bytes_per_wave`, but ACO would compile it
  without scratch arguments first; no test kernel spills yet).
- **A `blob_test` bug**: the "unused table entry" corruption wrote
  `user[num_user]`, past the array when the table is full (16 entries,
  `many_push`), into the name. Now not applicable for a full table.
- Not a bug: a 16-entry table of small constants was not "constant data" —
  NIR packed it into a 64-bit immediate (`v_lshrrev_b64` by `4 * index`); the
  refusal case now uses 32-bit values.

No kernel here has run on the GPU; the suite checks the compiler, not the
results.

## Graphics: vertex and fragment shaders (Phase 3 step 1, 2026-11-04)

The stage comes from the SPIR-V entry point (execution model Vertex / Fragment /
GLCompute). The vertex shader is the **legacy hardware VS**, not NGG: RADV uses NGG
on gfx1013 by default (`radv_physical_device.c`, `use_ngg`, with NGG culling), but
also keeps the legacy path (NAVI14, `RADV_DEBUG=nongg`), and it needs fewer
registers and no LDS, so the first triangle has fewer suspects. NGG comes after
the triangle draws, as a measured step.

What is ported (sources in the file header, `[R-GFE]` .. `[R-GCFG]`): the graphics
front-end passes of `radv_shader_spirv_to_nir()`, `radv_nir_lower_io()` and I/O
scalarization, `ac_nir_lower_legacy_vs()` (position export, no params) and
`ac_nir_lower_ps_late()` (color export as `SPI_SHADER_FP16_ABGR`, the format RADV
picks for an 8_8_8_8 UNORM target), RADV's VS/PS argument layout, and
`SPI_PS_INPUT_ENA` = `LINE_STIPPLE_TEX` for a PS without inputs (RADV: at least one
PERSP/LINEAR/LINE_STIPPLE input must be enabled; LINE_STIPPLE_TEX initializes the
fewest VGPRs).

ABI differences from RADV: no `ring_offsets` pair (as for compute). Until Phase 3 step 5 there
was also no `base_vertex` SGPR (`load_first_vertex` lowered to 0); since step 5a a VS that reads
`gl_VertexIndex` has it, as RADV's (below, "Vertex input and the base vertex").

Checked against RADV itself: `tools/aco_probe` now creates a graphics pipeline
(`aco_probe vs.spv fs.spv`) on the gfx1013 drm-shim with `RADV_DEBUG=nongg`.
For the triangle (`tests/graphics/tri.vert`, `tri.frag`), as of step 1 (since step 5a our VS has the
base vertex too: RADV's 14 instructions, the base vertex in s0 and the positions in s1..s6):

| | RADV (legacy VS) | ariel-shaderc |
|---|---|---|
| VS | 14 instructions, 8 VGPRs: positions in s3..s8, `v_add` of base_vertex (s2) to v0 | 13 instructions, 8 VGPRs: the same code with positions in s0..s5 and no `v_add` |
| PS | 4 instructions, 4 VGPRs: color in s2..s5 | identical, color in s0..s3 |

```
tri_vs: s_setprio 3; v_cmp_eq_i32 vcc, 1, v0; 4 x v_mov; 4 x v_cndmask_b32 (selects);
        v_cmp_eq_i32 vcc, 0, v0; exp pos0 v1, v2, v3, v4 done vm; s_endpgm
tri_fs: v_cvt_pkrtz_f16_f32 v0, s0, s1; v_cvt_pkrtz_f16_f32 v1, s2, s3;
        exp mrt0 v0, v0, v1, v1 done compr vm; s_endpgm
```

The `.json` for a graphics stage carries what the SDK will program besides the code
(stage, user SGPRs, mode bits; VS: VGPR_COMP_CNT 0, 1 position export, 0 params;
PS: SPI_PS_INPUT_ENA/ADDR 0x80, SPI_SHADER_COL_FORMAT 0x4, 0 interpolants). There is
no graphics `.asb` format yet (next part), so `asb_pack.py` is not run on them.

Refused with a reason (one test shader each): vertex attributes, VS outputs other
than `gl_Position`, `gl_InstanceIndex` (and draw / primitive ids), FS inputs,
`gl_FragCoord` (and other FS system values, discard), FS outputs other than one color
at location 0. Suite: 11 compiled, 14 refused, with controls for the graphics ABI
check (wrong SPI_PS_INPUT_ENA, wrong stage).

### Varyings (Phase 3 step 4a, `sdk/PROPOSAL-texture.md`, 2026-11-05)

VS outputs and FS inputs at generic locations 0..31 (32-bit), FS inputs smooth (perspective,
pixel center) or flat. Ported from RADV:

- VS: parameter *i* = the *i*-th written location (`radv_set_vs_output_param()`), passed to
  `ac_nir_lower_legacy_vs()` as `param_offsets`; the JSON gets `param_exports` and `param_mask`.
- FS: after `nir_lower_io` a smooth input is a `load_interpolated_input` of
  `load_barycentric_pixel`, a flat one a `load_input`; `ac_nir_assign_fs_input_locations()` (as
  `radv_fill_shader_info()`) makes input *i* the *i*-th read location (= `attrN` and
  `SPI_PS_INPUT_CNTL_n`); `SPI_PS_INPUT_ENA` = `PERSP_CENTER` with a smooth input, else
  `LINE_STIPPLE_TEX` (`radv_compute_spi_ps_input()`); the JSON gets `num_interp`, `input_mask`,
  `flat_mask`.
- The masks go into the `.asb` stage words (VS word 3, PS words 5 / 6); the SDK builds the
  (VS, PS) input table from them (`ariel_ps_inputs_init()`).

Refused with a reason: point size / clip distances / layer / viewport outputs, non-generic FS
inputs (`gl_PrimitiveID`, point coord), 16-bit and 64-bit varyings, explicit (per-vertex) inputs,
centroid / sample / offset interpolation, noperspective. `make radv-cmp` compares both stages
of `tri_uv` (smooth + flat) and `tri_tex` (texture at a smooth uv) with RADV (`RADV_DEBUG=nongg`):
PS identical in order, VS the same multiset of instructions minus RADV's base-vertex
`v_add_u32` (it changes ACO's schedule; that exception ended with step 5a, below). Suite: 17
compiled, 19 refused.

### Vertex input and the base vertex (Phase 3 step 5a, `sdk/PROPOSAL-cube.md`, 2026-11-05)

A vertex shader fetches attributes from strided vertex buffers, laid out at compile time:

    ariel_shaderc cube_vs.spv --vertex-binding 0:20 \
        --vertex-attrib 0:0:R32G32B32_SFLOAT:0 --vertex-attrib 1:0:R32G32_SFLOAT:12 ...

(the fields of `VkVertexInputBindingDescription` / `VkVertexInputAttributeDescription`, vertex
rate). Ported from RADV for a static vertex input state (`[R-VSIN]`, `[R-VSARG]`, `[R-LINK]` in the
source header): `radv_nir_optimize_vs_inputs_to_const()` before the I/O lowering (a `vec4` read of a
3-channel format gets w = 1.0), the VS-input revectorization of
`radv_graphics_shaders_link_varyings()` (one load per attribute, holes allowed), and
`radv_nir_lower_vs_inputs()` after the VS sink: the V# of binding *b* at byte `16 * rank(b)` of the
vertex buffer table, an untyped `buffer_load_dword*` with the attribute offset in the instruction,
fetch index = VertexID + base vertex. `vertex_binding_align` as
`radv_generate_graphics_state_key()`.

User SGPRs in RADV's order: the vertex buffer table (`vb_table32`, its u64 at argument offset 0)
when attributes are fetched, the base vertex (`vertex_offset`, not in the argument block) when the
VS reads `gl_VertexIndex` or fetches attributes, then the resource table, then push constants.
RADV declares the base vertex for every legacy VS; ours only when it is read (proposal 3A). The
step 1-4 VS (`tri`, `tri_z`, `tri_uv`, `tri_tex`) gained it: their golds changed, and their
`.asb` is now v5 (`tools/asb_pack.py`). A VS may have a resource table too (the cube's matrix in a
uniform buffer).

`make radv-cmp` (`radv_cmp.py`): every VS is now compared **in order** with RADV's argument
layout (`--control-radv-ring-offsets`, a test-only flag that adds RADV's ring offsets in s[0:1]
and scratch offset; never packed) and as a multiset as shipped (`s_clause` aside: ACO places it
where memory instructions are adjacent, which the 2-SGPR shift can change). Results: `res_fs`,
`tri_tex` VS equal in order as shipped too; `tri_uv` 2 positions and the cube 17 positions in
another order as shipped; all four equal in order with RADV's layout (the cube to the registers).
The cube (`tests/graphics/cube.vert` with `tests/uv_color.frag`, a PS without resources so that set 0 is
only the VS's UBO at offset 0 on both sides): 31 VS + 9 PS instructions equal. Controls: uv at
offset 8 and the attributes swapped in the buffer differ; recorded fact: stride 24 compiles to the
same code (the stride is in the V#, not in the code).

Refused with a reason: 8 / 16-bit and packed formats (typed loads), offsets or strides not a
multiple of 4, a read location without `--vertex-attrib`, `gl_BaseVertex` (and, since
instancing, `gl_BaseInstance` and draw ids; `gl_InstanceIndex` is accepted: below).
Usage errors: an attribute the shader does not read, bindings not dense from 0 or without an
attribute, an attribute outside its stride. Suite: 20 compiled (new: `vi_two`, two bindings, a
`vec4` from 3 channels, a `uvec2`; `vi_skip`, only z read: one dword at offset + 8; `uv_color`),
20 refused (new: `reject_vi_format`; `reject_vertex_attr` now for the missing `--vertex-attrib`).
A case's extra options are in `tests/NAME.args`.

### Instanced draws (`sdk/PROPOSAL-instancing.md` step 2, 2026-11-06)

`--vertex-attrib LOC:B:FORMAT:OFFSET:instance` fetches that attribute per instance, at start
instance + InstanceID: RADV's `calc_vs_input_index_instance_rate()` with divisor 1
(`radv_nir_lower_vs_inputs.c`). The rate is per attribute (the PS5 attribute dword's flag, bit 26
in the `.asb`), so one binding can hold both rates (`tests/inst_mixed`); Vulkan's rate is per
binding, so the RADV comparison uses a binding of its own. `gl_InstanceIndex` = InstanceID + start
instance (`nir_lower_system_values`). Either one adds the start-instance SGPR right after the base
vertex (user kind `start_instance`, RADV's `declare_vs_specific_input_sgprs()` order; the base
vertex is then declared too, as RADV declares it for every VS) and loads the InstanceID VGPR (v8 on
NGG): `ES_VGPR_COMP_CNT` 3 (`VGPR_COMP_CNT` 3 for the legacy VS), RADV's values (`radv_shader.c`).
`instance_rate_inputs` also goes to `ac_nir_lower_ngg_nogs()`, as RADV passes it.

`make radv-cmp`: `cube_inst` (`tests/perf/cube_inst.vert`, location 2 per instance from binding 1) and
`cube_iid` (`tests/perf/cube_iid.vert`, `gl_InstanceIndex`): the NGG VS equal to RADV's passthrough VS
in order, both configurations (55 and 59 instructions); the NGG registers equal to RADV's command
buffer (`tests/perf/radv_ref/inst_attr_n4_ibs.txt`, `inst_iid_n4_ibs.txt`); the legacy VS with RADV's
argument layout equal in order. Controls: the attribute at vertex rate differs from RADV's
per-instance code; the user table (`vb_table32`, `vertex_offset`, `start_instance`, `table32`,
`ngg_lds_layout`: RADV's `USER_SGPR` 5) and `ES_VGPR_COMP_CNT` 3 checked. Recorded fact: the
legacy `cube_inst` VS as shipped (no ring offsets) has RADV's instructions plus one
`s_waitcnt_depctr`: ACO's GFX10 `VMEMtoScalarWriteHazard` mitigation (`aco_insert_NOPs.cpp`) before
`s_buffer_load_dwordx16 s[0:15]` after a `buffer_load` that read `s[8:11]`; with RADV's layout the
registers are `s[16:23]` and nothing overlaps. `radv_cmp.py` reports exactly that case as a fact,
only when the RADV-layout listing is equal in order.

Suite: 23 compiled (new: `inst_attr`, `inst_mixed`, `inst_index`; keys `si=1`, `iid=1`, `:i` after a
per-instance attribute in `vin=`), 21 refused (`reject_instance` replaced by `reject_base_instance`
and `reject_draw_id`); controls: the ABI check fails without `si=1`, without `iid=1`, and with the
attribute at vertex rate. The four NGG blobs of `cube_inst_vs` / `cube_iid_vs` (default and
`_radv`) are versioned in `tests/perf/aco/` (`make update`, checked by `make test`).

### The NGG vertex shader (after Phase 3, `sdk/PROPOSAL-ngg.md`, 2026-11-05)

`--ngg` compiles a vertex shader for the NGG primitive-shader path, the PS5's geometry path
(`docs/PS5-ALIGNMENT.md`), instead of the legacy hardware VS. Since the `.asb` v6 step (2026-11-05) it is the default for a vertex shader:
`--legacy-vs` selects the legacy hardware VS, `--ngg-radv` RADV's NGG configuration
(`--ngg-subgroup 128 --wgp`), `--ngg` only says the default explicitly.

| Piece | RADV source (Mesa 26.2.6) | Here |
|---|---|---|
| Lowering | `radv_shader.c` `radv_lower_ngg()` -> `ac_nir_lower_ngg_nogs()`, in place of `ac_nir_lower_legacy_vs()` | passthrough (no culling in the shader, no LDS), early primitive export when the body is one block, 3 vertices per primitive, no streamout, no queries |
| Arguments | `radv_shader_args.c` `declare_shader_args()` (an NGG VS is declared as a merged GS), `declare_ngg_sgprs()`, `declare_vs_input_vgprs()` | s[0:1] ring offsets, s2 `gs_tg_info`, s3 `merged_wave_info`, s4 offchip, s5 scratch, s6 / s7 unused; user SGPRs from **s8**: the step 5 ones in RADV's order, then `ngg_lds_layout`; v0 the packed primitive, v5 VertexID, v8 InstanceID |
| Subgroup sizes | `radv_shader_info.c` `gfx10_get_ngg_info()` -> `ac_ngg_compute_subgroup_info()` | the same function; `--ngg-subgroup` is its `target_workgroup_size`: **64** by default (one wave per subgroup, what PS5 binaries carry), 128 = RADV's literal |
| `RSRC1_GS` / `RSRC2_GS` | `radv_shader.c` `radv_postprocess_binary_config()` | `GS_VGPR_COMP_CNT` 0, `ES_VGPR_COMP_CNT` 0, no LDS; `WGP_MODE` = the mode compiled for: **CU mode** by default (the PS5's), `--wgp` = RADV's rule |
| Per-shader registers | `radv_shader.c` `radv_precompute_registers_hw_ngg()`, `radv_cmd_buffer.c` `radv_emit_hw_ngg()` (the GFX10 `VERT_GRP_SIZE` = `ES_VERTS_PER_SUBGRP` - 5 workaround), `radv_emit_vgt_shader_config_gfx6()` | the `"ngg"` object of the `.json`: `VGT_SHADER_STAGES_EN`, `GE_CNTL`, `VGT_GS_ONCHIP_CNTL`, `GE_MAX_OUTPUT_PER_SUBGROUP`, `GE_NGG_SUBGRP_CNTL`, `VGT_GS_INSTANCE_CNT`, `SPI_SHADER_IDX_FORMAT`, `VGT_PRIMITIVEID_EN`, `GE_PC_ALLOC`, `SPI_SHADER_PGM_RSRC4_GS` |

Device values behind those registers (`ac_compute_late_alloc()`, the PC oversubscription) are the
board's, as RADV prints them on the gfx1013 drm-shim with `RADV_DEBUG=info`:
`min_good_cu_per_sa` 6, `pc_lines` 1024, `has_ngg_passthru_no_msg` 0, every CU enabled. Since
2026-12-12 (`sdk/PROPOSAL-ngg-late-alloc.md`) `GE_PC_ALLOC` and `SPI_SHADER_PGM_RSRC4_GS` stay in the
`.json` as RADV's values for this reference device (compared by `radv_cmp.py`), but `asb_pack.py`
writes 0 in the blob and the loader fills them from the running device's CU count.

The `.json` of an NGG VS has `"hw_stage": "ngg"` (absent = legacy), `wgp_mode` in its mode list
when compiled for it, the user entry `{ "kind": "ngg_lds_layout" }` last (one SGPR, written 0 by
the draw: the ESGS ring size), `gs_vgpr_comp_cnt` / `es_vgpr_comp_cnt` in place of
`vgpr_comp_cnt`, and the `"ngg"` object. User entries count from s8
(`SPI_SHADER_USER_DATA_GS_0`).

**Our ABI is RADV's here.** The ring offsets are two of the eight system SGPRs, so there is no
2-SGPR shift: `make radv-cmp` compares every NGG VS with RADV's NGG passthrough VS
(`RADV_DEBUG=nonggc`; RADV's default on gfx1013 culls in the shader) **in order, with no control
layout and no multiset**. Results (2026-11-05), for `res_fs` (`tri.vert`), `tri_uv`, `tri_tex`
and the cube:

| VS | Instructions | RADV's configuration (128, WGP) | Default (64, CU) | The two builds |
|---|---|---|---|---|
| `tri` | 30 | equal in order | equal in order | the same 148 bytes |
| `tri_uv` | 36 | equal in order | equal in order | the same 196 bytes |
| `tri_tex` | 33 | equal in order | equal in order | the same 172 bytes |
| cube | 47 | equal in order | equal in order | the same 248 bytes |

So neither the subgroup size nor the mode changes ACO's code for these shaders: the PS5's two
choices cost nothing in "code = RADV's". ACO's listing of the cube is RADV's reference
(`tests/graphics/radv_ref/ngg_cube_nonggc_vs_aco.txt`) to the registers.

Registers: for RADV's configuration the 10 registers of the `"ngg"` object equal RADV's command
buffer for the same vertex shader (`tests/graphics/radv_ref/ngg_tri_nonggc_ibs.txt`,
`ngg_cube_nonggc_ibs.txt`); the default differs in `VGT_GS_ONCHIP_CNTL` (0x10020040),
`GE_MAX_OUTPUT_PER_SUBGROUP` (0x40) and `GE_CNTL` (0x7640: `PRIM_GRP_SIZE` 64, `VERT_GRP_SIZE`
59) only, each by RADV's formula with 64 in place of 128.

Controls, each seen for every pair: RADV's culling VS, our legacy VS and our NGG VS without its
primitive export differ from RADV's passthrough VS; a register changed in the reference is seen.
`make test` still passes with every versioned output unchanged: the legacy path is untouched.

Refused: an NGG VS that would need LDS (exit 2), `--ngg` for a target other than gfx1013 (the
registers use the board's device values), `--ngg-subgroup` other than 64 or 128.

**The default flipped (NGG step 2, 2026-11-05).** Every vertex shader of `tests/graphics/aco/` is now
compiled three times: `NAME` (NGG, subgroup 64, CU mode), `NAME_radv` (`--ngg-radv`) and
`NAME_legacy` (`--legacy-vs`). Checked when the default changed: each `NAME_legacy.bin` is byte for
byte the `NAME.bin` versioned before (5 of 5; the `.json` differs in the name only), and each
`NAME_radv.bin` is the same bytes as `NAME.bin`. Suite (`tests/cases.txt`): a VS case is NGG unless
it says `hw=legacy` (`vi_skip`, with `--legacy-vs` in its `.args`); `vi_two` runs `--ngg-radv`
(`subgroup=128 mode=wgp`); the check looks at `hw_stage`, the `ngg_lds_layout` entry, the GS / ES
component counts, `VGT_GS_ONCHIP_CNTL` for the case's subgroup size and the mode. `radv_cmp.py`
compiles the legacy VS with `--legacy-vs` for its old checks. 20 compiled, 20 refused; `make
radv-cmp` 50 checks.

### Implicit LOD (`sdk/PROPOSAL-mips-tiling.md` step 3, 2026-11-05)

`tests/graphics/tri_tex_mip.frag` is `tri_tex.frag` with `texture()` in place of `textureLod(..., 0)`: the
texture unit picks the level from the derivatives of the uv, so the pixel shader runs in whole
quads. `make radv-cmp` case `tri_tex_mip` (the same pair with `tri_tex.vert`): **the PS equals
RADV's in order, 24 instructions** (`s_wqm_b64 exec` around the interpolation, then
`image_sample`, exec restored before the export), and the VS in every configuration as for
`tri_tex`. Control: RADV's `tri_tex_mip` against our `tri_tex` differs, in `s_wqm_b64`,
`image_sample` / `image_sample_lz`, `s_mov_b64` and `s_waitcnt_depctr`. Versioned as
`tests/graphics/aco/tri_tex_mip_fs.{bin,json}` (`make update` added it and left every other output
byte for byte unchanged); `make test` packs it. Its board test is step 4.

### A push-constant color with a texture (`sdk/PROPOSAL-mips-tiling.md` step 4, test 3, 2026-11-05)

`tests/graphics/tri_tex_alpha.frag`: the font atlas shape, `vec4(args.color.rgb, textureLod(...).r)`, the
color in push constants after the resource table (user SGPRs: the table, then four dwords at
argument offsets 8..20; `args` 24). `make radv-cmp` case `tri_tex_alpha` (with `tri_tex.vert`):
**the PS equals RADV's in order, 17 instructions** (`image_sample_lz` with `dmask` 0x1, two
`v_cvt_pkrtz_f16_f32`, a compressed export); the VS as for `tri_tex`. Versioned as
`tests/graphics/aco/tri_tex_alpha_fs.{bin,json}` (`make update` left every other output unchanged). Board:
`tex_test --blend` (`tests/graphics/README/blend-mips.md`, "Step 4, test 3").
