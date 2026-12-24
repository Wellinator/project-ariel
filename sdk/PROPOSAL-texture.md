# Proposal: interpolants, texture in the PS, depth read as a texture (Phase 3 step 4) (2026-11-05)

Status: **approved 2026-11-05** ("prossiga": the recommended options, 1. A, 2. 1, 3. A, 4. smooth +
flat only, 5. the derived tolerance). 4a, 4b, 4c implemented and run on the board the same day (runs
`20261105-090657-phase3`, `20261105-091202-phase3`, `20261105-091728-phase3`). Changes from the text below, found while implementing:

- **FLAT_SHADE control.** With the provoking vertex first, dropping `FLAT_SHADE` changes no
  pixel: the PS reads a flat input with `v_interp_mov_f32 P0`, and P0 is v0's value either way
  (observed, run `20261105-090452-phase3`). The control runs over a last provoking vertex
  (`--provoking last`), where it is seen: with `FLAT_SHADE` P0 is the provoking vertex's value.
  `--provoking last` is also a variant of its own (flat = v2, exact).
- **The CB's FP16 -> UNORM8 is round-to-nearest** (observed: 99.998 % of 6.9 M smooth channels
  equal it, the 130 others one step away, as the derived tolerance allows; truncation matches
  only 50 %).
- `radv_cmp.py` needed `RADV_DEBUG=nongg` (RADV's VS is NGG by default on gfx1013; the PS-only
  cases did not show it). The VS is compared as a multiset, because RADV's extra base-vertex
  `v_add_u32` changes ACO's schedule (same instructions, other order).
- The loader is stricter than the text: `SPI_PS_INPUT_ENA` must be exactly `PERSP_CENTER` with a
  smooth input and exactly `LINE_STIPPLE_TEX` without (what shaderc emits, RADV's rule).
- 4b (run `20261105-091202-phase3`) and 4c (run `20261105-091728-phase3`, 56/56) done as written;
  4c's readback is a mode of `tri_depth_test` (`--readback`, control `linear-desc`) rather than
  a separate program, to reuse its simulation. D16 sampled = word / 65535.0f exactly (observed).
- `set_ps_inputs` not called is seen on the CPU only through `CNTL_1` (the clear state's `CNTL_0`
  is 0, RADV's value for this pair); on the board the registers keep the previous user's values.

## What is needed

- **4a.** A vertex shader writes varyings; the pixel shader reads them, smooth (interpolated) or
  flat (provoking vertex). The game pairs any VS with any PS at draw time (no pipeline object).
- **4b.** The pixel shader samples a texture through its resource table at an interpolated
  coordinate: a textured triangle on the board, bit-exact per pixel.
- **4c.** The depth target of step 3 read back as a texture, per pixel (the "per-pixel depth"
  check step 3 deferred).

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

### 4a: interpolants

The reference draw is the step 1 triangle with `tests/graphics/tri_uv.vert` / `tri_uv.frag`: location 0
smooth `vec2` (the one-hot of v0 and v1 = their barycentric weights in the PS), location 1 flat
`vec2` (the one-hot of v0 and v2: (1, 0) when the provoking vertex is the first). Every component
is per-vertex and read by the PS, so RADV's link-time varying optimization has nothing to do.

| Fact | Source |
|---|---|
| Against the step 1 triangle, RADV's state differs in **12 registers and no packet**: `SPI_VS_OUT_CONFIG` (`VS_EXPORT_COUNT` 1, `NO_PC_EXPORT` 0), `SPI_PS_INPUT_ENA` / `_ADDR` (`PERSP_CENTER` instead of `LINE_STIPPLE_TEX`), `SPI_PS_IN_CONTROL.NUM_INTERP` 2, `SPI_PS_INPUT_CNTL_0` = `0x00000000`, `SPI_PS_INPUT_CNTL_1` = `0x00000401`, plus the PS's own RSRC / user SGPRs (shader-dependent) | `tests/graphics/radv_ref/tri_uv_diff.txt` (`reg_diff.py tri tri_uv`) |
| `SPI_PS_INPUT_CNTL_n` fields: `OFFSET` [5:0] (the VS parameter index; bit 5 set = no parameter, use `DEFAULT_VAL`), `DEFAULT_VAL` [9:8], `FLAT_SHADE` [10]; the rest (FP16, point sprite, cylindrical wrap) not used here | `gfx10.json` |
| **The table is computed at draw time from the pair.** `radv_emit_ps_inputs()` walks the PS's inputs in location order; entry *i* gets `OFFSET` = the VS's parameter index for that location, `FLAT_SHADE` unless the PS interpolates it (`float32_shaded_mask`), or `OFFSET 0x20, DEFAULT_VAL 0` (= (0, 0, 0, 0)) if the VS does not write the location. Emitted right after the PS (`radv_emit_shaders()`) | `radv_cmd_buffer.c` `radv_emit_ps_inputs()`, `input_mask_to_ps_inputs()`, `offset_to_ps_input()` |
| **VS parameter index** = rank of the location among the VS's written outputs (`VAR0..31` in slot order; layer / primitive ID / viewport would also count, none is supported) | `radv_shader_info.c` `radv_set_vs_output_param()`, `assign_outinfo_params()` |
| **PS input index** = rank of the location among the PS's read inputs ("prefix bitcount"). It is the NIR `base`, which ACO uses as `attrN` in `v_interp_*` and RADV as the `SPI_PS_INPUT_CNTL_n` index | `ac_nir_assign_io_locations.c` `ac_nir_assign_fs_input_locations()` (called in `radv_fill_shader_info()`); `aco_select_nir_intrinsics.cpp` `visit_load_interpolated_input()` |
| `NUM_INTERP` = number of inputs read (`util_bitcount64(inputs_read)`); `VS_EXPORT_COUNT` = max(params, 1) - 1, `NO_PC_EXPORT` = (params == 0) | `radv_shader_info.c` `gather_shader_info_fs()`; `radv_shader.c` `radv_precompute_registers_hw_fs()`, `_hw_vs()` |
| `PERSP_CENTER_ENA` for a smooth input (2 VGPRs: I, J); a PS with only flat inputs keeps `LINE_STIPPLE_TEX` (flat inputs need only `M0` = prim mask) | `radv_shader.c` `radv_compute_spi_ps_input()`; the ACO code below |
| ACO code. VS: `exp param0` / `exp param1` (`en:rg`), after `pos0`. PS: `s_mov_b32 m0, prim_mask`; smooth = `v_interp_p1_f32` + `v_interp_p2_f32` (`attr0.x/.y`); flat = `v_interp_mov_f32 P0` (`attr1.x/.y`); then `v_cvt_pkrtz_f16_f32` (**FP16, round toward zero**) and `exp mrt0 compr` (`SPI_SHADER_COL_FORMAT` FP16_ABGR) | `aco_probe tri_uv_vs.spv tri_uv_fs.spv --ir Assembly` |
| Already in the default state, as RADV: `SPI_INTERP_CONTROL_0.FLAT_SHADE_ENA` 1 and `PA_SU_SC_MODE_CNTL.PROVOKING_VTX_LAST` 0, so flat = the **first** vertex (Vulkan's default) | `sdk/src/draw.c` default table; `tri_ibs.txt` |
| RADV links a monolithic pipeline's stages (`nir_opt_varyings`: dead outputs removed, uniform / constant outputs moved into the PS, slots compacted). The SDK compiles each stage alone (the PS5 model), so it must match RADV's **unlinked** layout; the test shaders above are chosen so that linking is a no-op, and the reference shows it is (`CNTL_0` = smooth at parameter 0, `CNTL_1` = flat at parameter 1) | `radv_pipeline_graphics.c` `radv_graphics_shaders_link_varyings()`; `tri_uv_diff.txt` |

### 4b: texture in the PS

Reference: `tests/graphics/tri_tex.vert` (one smooth `uv = p * 0.5 + 0.5`) and `tri_tex.frag`
(`textureLod(sampler2D(tex, smp), uv, 0)`, set 0 = binding 0 texture, binding 1 sampler), a
2560x1080 linear `R8G8B8A8_UNORM` texture, nearest sampler, clamp to edge (`radv_draw_ref --tex`).

| Fact | Source |
|---|---|
| Against the triangle, the state differs only as 4a with one smooth input (`CNTL_0` = 0, `NUM_INTERP` 1) plus the set's address in a PS user SGPR. **No other register**: `TA_BC_BASE_ADDR` stays 0 (written in the preamble in both, as the SDK's default state does: no border color), the preamble is unchanged | `tri_tex_diff.txt`, `tri_tex_ibs.txt` |
| One extra packet: the texture's layout barrier = `ACQUIRE_MEM` with `GCR_CNTL` 0x300 (`GLV_INV`, `GL1_INV`). The SDK's frame-start `ACQUIRE_MEM` (`ring.c`, all caches) already covers a texture the CPU wrote before the submit | `tri_tex_ibs.txt` |
| The SDK side is ready: a PS may take a `TABLE32` user entry (`gfx.c`), `.asb` v4 carries a PS resource table, `res_fs.frag` (texture through the table) is RADV's code on the CPU. It has never run on the board | `sdk/src/gfx.c`, `tools/shaderc/radv_cmp.py` (`res_fs`) |

### 4c: depth read as a texture

| Fact | Source |
|---|---|
| RADV's sampled-image descriptor of a depth image without HTILE (`nohiz`) equals the **linear `R32_FLOAT` one bit for bit except `SW_MODE` = 24** (`64KB_Z_X`, word 3); width / height = the target's, base = `va >> 8`, swizzle (X, 0, 0, 1). D16: `FORMAT` 7 = `GFX10_FORMAT_16_UNORM`, the rest the same | `tests/graphics/desc_ref/radv_desc_depth.txt` vs `radv_desc.txt` (`R32_SFLOAT 1000x600`), decoded with `gfx10-rsrc.json`; `amdgfxregs.h` |
| With RADV's default HTILE the descriptor also sets `META_PIPE_ALIGNED`, `COMPRESSION_EN` and the metadata address (words 6-7): not for us (no HTILE) | `radv_desc_ref --depth` without `nohiz` |
| Same-command-buffer DB -> texture: RADV's barrier adds `FLUSH_AND_INV_DB` (+ `INV_L2` if the image is not L2-coherent, + DB_META with HTILE). Across submissions the frame fence (`CACHE_FLUSH_AND_INV_TS`, L2 write-back) and the next frame's `ACQUIRE_MEM` already do it | `radv_cmd_buffer.c` `radv_src_access_flush()`; `radv_cs.c` |

### PS5 side (public descriptions of GNM, **not verified** against SDK documents we do not have)

A `VsShader` binary carries a table of its **export semantics**, a `PsShader` binary the table of
its **input semantics** (semantic, flat / linear, default value). `Gnm::generatePsShaderUsageTable()`
takes the two tables and produces the `SPI_PS_INPUT_CNTL_n` words; the command buffer's
`setPsShaderUsage(table, count)` (libSceGnmDriver `sceGnmSetPsShaderUsage`) writes them after
`setPsShader()`. Gnmx's context does this for the game when it binds a pair. A depth target is read
by building a `Gnm::Texture` from it (`Texture::initFromDepthRenderTarget()`), which keeps its tile
mode.

## Options

### Where the VS output -> PS input matching lives (the handoff's question)

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **GNM's split.** Each blob carries its own interface (VS: locations written; PS: locations read + which are flat). A pure function builds the table from a (VS, PS) pair, `ariel_ps_inputs_init()` (= `generatePsShaderUsageTable`); `ariel_cmd_set_ps_inputs()` (= `setPsShaderUsage`) writes it. The game builds it once per pair it uses | Same shape and call order as GNM; the cmd call only copies precomputed words (like every SDK object); RADV computes exactly this table (`radv_emit_ps_inputs()`), so the IB is RADV's | One more call per draw-state change; forgetting it after `set_ps` leaves stale `CNTL_n` (documented; `draw_ib_test` sees it) |
| B | `ariel_cmd_set_ps()` computes the table from the last bound VS (the recorder remembers it) | One call less | Hidden state in the recorder (RADV's model, not GNM's); the order `set_vs` -> `set_ps` becomes a rule |
| C | Fixed slots: PS input *i* always reads parameter *i*; both stages compiled against one layout | No table work | Not GNM; breaks with any VS that writes more than the PS reads; RADV's layout is not this |

### How a blob records its interface

| | Encoding | Note |
|---|---|---|
| **1** (recommended) | **Location masks in the stage words** that are zero today: VS `stage_regs[3]` = written-location mask; PS `stage_regs[5]` = read-location mask, `[6]` = flat mask (by location). `.asb` stays v3 / v4 | Lossless for what RADV supports here: RADV's own data is these masks (`input_mask`, `float32_shaded_mask`, ranks). Today's loaders already refuse non-zero stage words, so an old SDK cannot misread a new blob |
| 2 | GNM-like semantic tables (one byte per entry: location, flags) in a new `.asb` v5 section | More general (default values, FP16, linear / centroid per entry) but nothing here needs it yet; can come with those features |

### Depth as a texture (4c)

| | API | Note |
|---|---|---|
| **A** (recommended) | `ariel_desc_image_from_depth(&img, &depth_target)` (= `Texture::initFromDepthRenderTarget()`): `R32_FLOAT` / `16_UNORM`, `SW_MODE` 24, the target's size, `size_bytes` = the target's, `pitch_bytes` 0 (not linear) | The exact GNM call; reuses the target's layout facts; no tiling knob exposed yet |
| B | A `swizzle_mode` field in `ariel_image_info` | The general path for tiled color textures later; exposes a hardware mode the game cannot pick safely today |

## What A + 1 + A mean concretely

```c
/* gfx.h: the step 1 limits widen */
#define ARIEL_VS_MAX_PARAM_EXPORTS      32u     /* VS_EXPORT_COUNT [5:1]; locations VAR0..31 */
#define ARIEL_PS_MAX_INTERP             32u     /* NUM_INTERP [5:0]; SPI_PS_INPUT_CNTL_0..31 */
struct ariel_gfx_shader_desc {
	...
	uint32_t param_exports;         /* VS: = popcount(param_mask) (checked) */
	uint32_t param_mask;            /* VS: bit L = writes location L; parameter i = the i-th set bit */
	...
	uint32_t num_interp;            /* PS: = popcount(input_mask) (checked) */
	uint32_t input_mask;            /* PS: bit L = reads location L; input i = the i-th set bit */
	uint32_t flat_mask;             /* PS: bit L = location L is flat (subset of input_mask) */
};

/* draw.h: GNM generatePsShaderUsageTable / setPsShaderUsage */
struct ariel_ps_inputs {
	unsigned n;                     /* = the PS's num_interp */
	uint32_t cntl[32];              /* SPI_PS_INPUT_CNTL_0..n-1 */
	uint32_t defaulted;             /* locations the PS reads and the VS does not write: (0,0,0,0) */
};
/* Pure. Entry i (the PS's i-th location L): OFFSET = rank of L in the VS's param_mask, FLAT_SHADE
 * if L is flat; if the VS does not write L: OFFSET 0x20, DEFAULT_VAL 0 and bit L in 'defaulted'
 * (as RADV). */
void ariel_ps_inputs_init(struct ariel_ps_inputs *t, const struct ariel_vs *vs, const struct ariel_ps *ps);
/* SPI_PS_INPUT_CNTL_0..n-1 (nothing if n == 0). After ariel_cmd_set_ps(), whenever the VS or
 * the PS changes. */
bool ariel_cmd_set_ps_inputs(struct ariel_cmdbuf *cb, const struct ariel_ps_inputs *t);

/* desc.h: GNM Texture::initFromDepthRenderTarget */
int ariel_desc_image_from_depth(struct ariel_image_desc *d, const struct ariel_depth_target *dt,
                                char *err, size_t errsz);
```

- `ariel_vs` keeps `param_mask`, `ariel_ps` keeps `input_mask` / `flat_mask`; `set_vs` / `set_ps`
  are unchanged (they already emit `SPI_VS_OUT_CONFIG` and `NUM_INTERP` from the counts).
- The loader checks: masks inside 32 bits, counts = popcounts, `flat_mask` subset of `input_mask`,
  `PERSP_CENTER_ENA` set iff some input is smooth (else `LINE_STIPPLE_TEX`), as RADV's rule.
- Not in this step: noperspective / centroid / sample interpolation, FP16 varyings, explicit
  (per-vertex) inputs, clip / cull distances, point size, layer / viewport / primitive ID,
  `gl_FragCoord` (each stays refused by shaderc with its reason).
- 4b needs no new SDK call: only shaderc (PS inputs) and the limits above.

## shaderc

- Allow VS outputs `VAR0..31` (32-bit) and FS inputs `VAR0..31` smooth or flat; keep refusing the
  rest with a reason (updated refusal tests: noperspective, centroid, clip distance, FP16, a
  `gl_FragCoord` read).
- VS: parameter offsets as `radv_set_vs_output_param()` (rank of the location) into
  `ac_nir_lower_legacy_vs(..., param_offsets, has_param_exports = params > 0, ...)`.
- PS: `ac_nir_assign_fs_input_locations()` before ACO; `SPI_PS_INPUT_ENA/ADDR` per
  `radv_compute_spi_ps_input()`; the masks from `nir->info.inputs_read` and the flat inputs.
- JSON + `asb_pack.py`: `param_mask` / `input_mask` / `flat_mask`; counts derived from them.
- Code = RADV: extend `radv_cmp.py` to compare **both** stages of a pair (today only the last
  program, the PS). The VS's known difference is our ABI's missing `v_add` of `base_vertex`
  (RADV adds `s[2]`, its base-vertex user SGPR): the tool must expect exactly that one
  instruction and nothing else, with a control that sees a real difference. Cases: `tri_uv`
  (both stages), `tri_tex` (both, PS with the table).

## CPU tests (before the board)

`tests/graphics/draw_ib_test`: record `tri_uv` and `tri_tex` with the SDK and replay against
`radv_ref/tri_uv_*` / `tri_tex_*`: **0 unexpected differences** (the expected ones are the
documented ABI registers: PS user SGPRs and RSRC2). Controls, each must be seen: table entries
swapped, `FLAT_SHADE` dropped, `NUM_INTERP` off by one, `set_ps_inputs` not called, a PS input the
VS does not write (`DEFAULT_VAL`). `ariel_ps_inputs_init()` unit cases: holes in the masks, all 32,
the default path. `desc_test`: `ariel_desc_image_from_depth()` = `radv_desc_depth.txt` for the six
cases (D32 / D16 x 3 sizes); control: `SW_MODE` 0.

## Board tests (`tests/plans/graphics.tests`, gfx-ok, no screen)

**4a `tri_uv_test`** (model `tri_depth_test`): the `tri_uv` pair at 2560x1080 and 1000x600.
Expected per pixel from the CPU reference: B = 255, A = 0 (flat = v0) **exact**; R, G = the
barycentric weights of v0 and v1, through FP16 round-toward-zero and the CB's FP16 -> UNORM8
conversion. The tolerance is derived, not tuned: the GPU's FP32 interpolation and the CPU's differ
by a few ulps, which can only move a value across one rounding boundary, so |R - R_ref| <= 1 and
|G - G_ref| <= 1, and the test reports how many pixels are off by one (expected: few, near
boundaries). The CB's FP16 -> UNORM8 rounding is **observed and recorded**, not assumed (the
reference computes both round-to-nearest and truncation and reports which one the board matches).
Outside the triangle: the clear color. Controls: `PROVOKING_VTX_LAST` 1 (B = 0, A = 255), entries
swapped (R, G get the flat pair), `FLAT_SHADE` dropped on input 1 (B, A become gradients), the VS
of step 1 (`tri_vs`, no outputs: every input `DEFAULT_VAL`, R = G = B = A = 0).

**4b `tri_tex_test`**: a big triangle clipped by the scissor covers a rectangle; the texture is
half the target's size with a per-texel hash pattern, nearest. With `uv = p * 0.5 + 0.5` each pixel
center falls at 1/4 or 3/4 of a texel, never on an edge, so the result is **bit-exact per pixel**
(texel `(x / 2, y / 2)`). Controls: another table pointing at the complement texture (every pixel
the complement), sampler LINEAR (at 1/4 and 3/4 it blends neighbors: differs where they differ),
descriptor `B8G8R8A8` on the RGBA data (R and B swapped).

**4c `depth_read_test`**: frame 1 = `tri_depth_test`'s frame (A near, B far); frame 2 = a compute
shader (`depth_read.comp`: `floatBitsToUint(textureLod(...).r)` at each texel center, into a linear
buffer) through `ariel_desc_image_from_depth()`. Expected per pixel: D32 exactly 0.25 / 0.75 / the
clear value from the CPU reference; D16 the value whose `round(f * 65535)` is the stored word
(the 16 UNORM -> float conversion observed and recorded). Control: the same descriptor with
`SW_MODE` 0 (linear): the per-pixel check fails while the value histogram stays the same (proves
the check sees the layout). The same-submission DB -> texture barrier is not needed for this test
and stays a follow-up.

Order: 4a (shaderc + SDK + CPU + board), commit; 4b, commit; 4c, commit. The cube follows.

## To decide

1. Matching VS -> PS: **A** (GNM split: `ariel_ps_inputs_init` + `ariel_cmd_set_ps_inputs`)?
2. Blob encoding: **1** (location masks in today's zero stage words, `.asb` stays v3 / v4)?
3. Depth as texture: **A** (`ariel_desc_image_from_depth`)?
4. Scope of 4a: smooth (perspective, center) and flat only, everything else refused for now?
5. 4a smooth check with the derived +-1 tolerance on R, G (flat exact), the CB rounding observed?
