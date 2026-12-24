# radv_draw_ref: RADV's command buffer for the triangle

Records and submits **one** triangle draw with RADV, offline, on the gfx1013 drm-shim
(`docker/mesa/`, device info dumped from the BC-250), and keeps what RADV submitted as the
reference for `tests/graphics/draw_ib_test`. It answers "which registers, with which values, does a
working driver write for this exact draw on this chip", so the SDK's graphics state is checked
against a driver the desktop runs every frame, not only against values read from source.

```sh
# inside ariel-mesa:26.2.6-f44, working directory tools/radv_draw_ref
make            # build
make update     # write tests/graphics/radv_ref/ (versioned)
```

The draw is the one of Phase 3 step 1: `tri.vert` / `tri.frag` (SPIR-V from `tools/shaderc`),
legacy VS (`RADV_DEBUG=nongg`), triangle list, 3 vertices, no culling, depth / stencil off,
blending off, RGBA write mask, 1 sample, one 2560x1080 `R8G8B8A8_UNORM` color attachment with
**linear** tiling, viewport and scissor = the whole target, push constants for both stages.

How the IBs are obtained:

- `RADV_DEBUG=dumpibs`: at submit time RADV prints every IB through Mesa's `ac_parse_ib()`
  (`radv_amdgpu_cs.c`). Each dword appears once, as 8 hex digits at the start of a line.
- `RADV_DEBUG=noibchaining`: without it the graphics preamble (`CONTEXT_CONTROL`,
  `CLEAR_STATE`, ...) lives in a separate `gfx_init` IB that the dump does not follow
  (`radv_device.c` skips `radv_create_gfx_preamble()` with this flag, so the preamble is
  emitted inline).
- `ib_extract.py` turns the dump back into raw dwords and checks that each IB walks as a
  sequence of type-3 packets ending exactly at its last dword. It also writes the address ->
  name table from `gfx10.json`, used by the test for its messages and to check the SDK's
  register addresses.

Files in `tests/graphics/radv_ref/`:

| File | What |
|---|---|
| `tri_ibs.txt` | RADV's dump, decoded field by field (colors stripped) |
| `tri_preamble.hex`, `tri_main.hex` | the two IBs, one dword per line (176 and 328 dwords) |
| `tri_regs.inc` | `{ address, "NAME" }` for every gfx10 register (gfx10.json) |
| `tri_run.txt`, `tri_run_1000.txt` | the tool's output: image size and RADV's linear row pitch at 2560 and 1000 pixels |
| `tri_bgra_*` | the same draw into a `B8G8R8A8_UNORM` target (`--bgra`; the scanout's byte order): dump, IBs, output. It differs from the R8G8B8A8 one only in `CB_COLOR0_INFO.COMP_SWAP` (`SWAP_ALT`) |
| `tri_depth_*` | Phase 3 step 3: the same draw plus a 2560x1080 `D32_SFLOAT` depth target (`--depth d32`, optimal tiling, test LESS, writes on, loadOp LOAD) **without HTILE** (`RADV_DEBUG=nohiz`) |
| `tri_depth16_*` | the same with `D16_UNORM` (`--depth d16`, no HTILE) |
| `tri_depth_htile_*` | `D32_SFLOAT` with RADV's default HTILE (TC-compatible, the image is also `SAMPLED`): kept for a later step, not compared yet |
| `tri_depth_sizes.txt` | RADV's depth image size and alignment at five sizes, D32 and D16 (no HTILE): the 64 KiB Z-block layout rule |
| `tri_uv_*` | Phase 3 step 4a: `tri_uv.vert` / `tri_uv.frag` (one smooth and one flat `vec2` varying, every component per-vertex and read, so RADV's link-time `nir_opt_varyings` changes nothing) |
| `tri_tex_*` | Phase 3 step 4b: `tri_tex.vert` / `tri_tex.frag` (smooth `uv`, `textureLod` through set 0) with `--tex 2560x1080`: a linear `R8G8B8A8_UNORM` texture and a nearest / clamp-to-edge sampler bound in set 0 for the fragment stage |
| `tri_uv_diff.txt`, `tri_tex_diff.txt` | `reg_diff.py tri <ref>`: the registers (decoded) and packets each one adds to the step 1 triangle |
| `cube_*` | Phase 3 step 5 (`make cube`): `cube.vert` (static vertex input: binding 0 stride 20, vec3 at 0, vec2 at 12; a uniform buffer at set 0 binding 2) + `tri_tex.frag`, `--tex 2560x1080 --cube --depth d32` (no HTILE), `vkCmdDrawIndexed(36, 1, 0, 0, 0)` with 16-bit indices, cull back, front CCW |
| `cube_nocull_*`, `cube_front_*`, `cube_cw_*`, `cube_vo4_*`, `cube_u32_*` | one change each against `cube`: no culling, cull front, front face CW, vertex offset 4, 32-bit indices; `cube_<v>_vs_cube.txt` = `reg_diff.py cube cube_<v>` |
| `cube_diff.txt`, `cube_nocull_diff.txt` | `reg_diff.py tri_tex cube` and `reg_diff.py tri_depth cube_nocull` |
| `cube_vs_aco.txt` | ACO's code for `cube_vs.spv` (`RADV_DEBUG=nongg,shaders` on the same run; not written by `make`, the command is in the file) |
| `blend_*` | the blending survey (`make blend`, `sdk/PROPOSAL-blend.md`): the NGG passthrough triangle (`RADV_DEBUG=nonggc`) with `--blend PRESET` (`alpha`, `premul`, `add`, `minmax`, `revsub`, `const`, `srcsat`; `radv_draw_ref.c` `k_blend`, blend constants 0.25 / 0.5 / 0.75 / 1.0), `--write-mask 3` / `0`, `alpha` with mask 7, and `alpha` into B8G8R8A8; `blend_<v>_diff.txt` = `reg_diff.py ngg_tri_nonggc blend_<v>` (the B8G8R8A8 one against `ngg_tri_bgra_nonggc`, the same draw without blending) |

Phase 4 (`make timestamp`, written into `tests/perf/radv_ref/`, not `tests/graphics/radv_ref/`):

| File | What |
|---|---|
| `inst_*` | instanced draws (`make instancing`, `sdk/PROPOSAL-instancing.md`): the NGG passthrough cube (`nonggc,nohiz`) with `--instances N` (1, 4, 1000), `--first-instance 7`, `tests/perf/cube_inst.vert` with `--inst-attr` (binding 1 at input rate instance, stride 16, location 2 `R32G32B32A32_SFLOAT`) or `tests/perf/cube_iid.vert` (`gl_InstanceIndex`); `inst_<v>_diff.txt` against `inst_cube_n1` (= `ngg_cube_nonggc`); ACO's VS in `inst_attr_vs_aco.txt`, `inst_iid_vs_aco.txt` |
| `cq_*` | the compute queue's preamble (`make compute`, `sdk/PROPOSAL-compute-queue/proposal.md` 4A): `--compute-queue` submits one empty command buffer on a compute-only queue. On gfx1013 Mesa exposes none (`ac_gpu_info.c` `ac_fill_hw_ip_info()`, "GFX1013 is known to have broken compute queue", Mesa `7271b8ee`, MR 33116): `cq_gfx1013_run.txt` keeps the refusal. `cq_navi10_*`: the same on navi10 (GFX10, 2 SEs as the BC-250): `radv_emit_compute(.., true)`, the initial `ACQUIRE_MEM` and `COMPUTE_PIPELINESTAT_ENABLE`; for `tests/graphics/draw_ib_test` section 13 |
| `cqgfx_*` | a title's compute jobs on the graphics ring (`make cqgfx`, `sdk/PROPOSAL-compute-queue/amendment-1.md` amendment 1, Concretely 2): `--compute-on-gfx SPV` records on gfx1013's general family (the only one with compute: `cqgfx_run.txt`, family 0 flags 0xf, family 1 sparse binding only) a small fill and copy, `vkCmdUpdateBuffer`, a transfer -> compute barrier, a direct and an indirect dispatch of `tests/perf/cq_gfx.comp` (no resources), two events set and waited for, timestamps at TOP and BOTTOM. `system/test_agc_cb` section 28 compares the engine and shader-type fields of Ariel's `Acb*` packets with these |
| `ts_*` | the NGG passthrough triangle (`RADV_DEBUG=nonggc`) with `--timestamps`: `vkCmdWriteTimestamp2` at `TOP_OF_PIPE` first in the command buffer and at `BOTTOM_OF_PIPE` after the rendering, a 2-query pool reset on the host (`hostQueryReset`), so the IB holds only the two timestamp packets; for `tests/perf/ts_ib_test.c` |

`reg_diff.py A B --gfx10-json PATH [--draw N]` replays both references' `SET_*_REG` writes up to
the N-th draw and prints the registers whose values differ, field by field, then compares the
sequence of the other packets (an extra flush or event shows up there).

The step 4 shaders' SPIR-V comes from `make -C ../shaderc spv4` (not compiled by `ariel_shaderc`
until it supports varyings).

Depth on GFX10 is never linear: addrlib refuses `ADDR_SW_LINEAR` for depth / stencil
(`gfx10addrlib.cpp`, `ValidateSwModeParams()`) and allows only the Z modes (`Gfx10ZSwModeMask` =
`64KB_Z_X`, `VAR_Z_X`); RADV's `DB_Z_INFO.SW_MODE` is 24 = `64KB_Z_X`.

`make update` is reproducible: two runs give byte-identical files (checked 2026-11-04). The
`[dev]` lines are not kept because the drm-shim device name contains the host CPU.

## Other CU maps (`make ngg_cu`, 2026-12-12)

The drm-shim's device table is compiled into Mesa, and its `AMDGPU_INFO_DEV_INFO` answer is the
board's 24-CU entry copied whole (`src/amd/drm-shim/amdgpu_noop_drm_shim.c`
`amdgpu_info_dev_info()`). For references at another CU count (`sdk/PROPOSAL-ngg-late-alloc.md`,
check 5) `cu_override.so` goes in `LD_PRELOAD` before the shim: it lets the shim answer, then sets
`cu_bitmap[se][sa]` from `ARIEL_CU_BITMAP` (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1), `cu_active_number`
to its popcount and `cu_ao_mask` as the kernel packs it; every other field stays the board's. Mesa
counts `num_cu` from `cu_bitmap` alone (`common/ac_gpu_info.c:1222-1245`). No image rebuild.

```sh
make ngg_cu NGGCU=36 CUMAP=0x3ff,0xff,0x3ff,0xff     # the board's v4 map 0x1f,0x0f,0x1f,0x0f
make ngg_cu NGGCU=40 CUMAP=0x3ff,0x3ff,0x3ff,0x3ff   # every WGP
```

Each writes `tests/graphics/radv_ref/cuNN/`: the five NGG passthrough draws of `draw_ib_test`
section 9 and `cu_map.txt` (the map and RADV's own `RADV_DEBUG=info` count: 36 -> `num_cu` 36,
`min_good_cu_per_sa` 8; 40 -> 40, 10). Against the 24-CU references the only change in all five IBs
is `SPI_SHADER_PGM_RSRC4_GS`: 0x0018ffff -> 0x0020ffff (36) / 0x0028ffff (40); `RSRC3_GS`,
`GE_PC_ALLOC` and the preamble are the same.
