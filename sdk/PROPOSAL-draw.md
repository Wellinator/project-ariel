# Proposal: the draw API (Phase 3 step 1, part 2b) (2026-11-04)

Status: **approved 2026-11-04: option A** (stateful recorder, GNM style). **Implemented** the
same day (`sdk/include/ariel/draw.h`, `sdk/src/draw.c`), CPU-tested against RADV's own IB for
the triangle (`tests/graphics/draw_ib_test`, `tests/graphics/README/steps-1-3.md`). Changes from the text below, found
while implementing:

- The reference is RADV's real command buffer (`tools/radv_draw_ref`, gfx1013 drm-shim), not a
  hand-written list: the test compares the whole register state at the draw.
- Binning is **not** disabled: RADV keeps `BINNING_ALLOWED` on gfx1013 and the SDK does the same.
- `ariel_cmd_set_color_target()` also writes the window / screen scissors (the render area =
  the target), as RADV does at `vkCmdBeginRendering`.
- `ariel_cmd_draw_auto()` also writes `VGT_GS_OUT_PRIM_TYPE` (derived from the primitive type).
- The color target description has no pitch: on GFX10 it is not programmable for linear
  surfaces; `ariel_color_target.pitch_bytes` returns it.
- `ariel_vs_init()` / `ariel_ps_init()` / `ariel_gfx_device_init()` (pure) were added so the
  registers can be computed without a device or heap.
- Both open points below are settled: `CLEAR_STATE` restores `PA_SC_TILE_STEERING_OVERRIDE`
  (the kernel puts it in the clear state, `gfx_v10_0_cp_gfx_start()`), and the GFX10 CB takes a
  linear target (RADV renders to one; pitch = width aligned to 256 bytes, addrlib).

## What is needed

A game must be able to draw with a VS blob and a PS blob it loaded (`.asb` v3), into a color
target it describes, with every register the draw depends on written by the SDK. The GFX ring
is shared with Mesa (the desktop): context and SH registers hold whatever the previous user
left, exactly as for compute.

## Facts from the sources (Mesa 26.2.6, pinned in `ariel-mesa`)

| Fact | Source |
|---|---|
| RADV starts every graphics submission with `CONTEXT_CONTROL` (load/shadow enables) + `CLEAR_STATE`, then a fixed preamble | `radv_queue.c` `radv_emit_graphics()` |
| `CLEAR_STATE` is used on GFX7..GFX10.3 (`has_clear_state`); gfx1013 is GFX10 | `ac_gpu_info.c` (`has_clear_state = gfx_level >= GFX7 && < GFX11`) |
| GFX10 preamble: SPI_SHADER_PGM_RSRC3/4 (CU masks), USER_ACCUM_*, DB/CB_RMI_L2 cache policy, PA_SU_SMALL_PRIM_FILTER_CNTL, PA_SC_BINNER_CNTL_1, PA_SC_NGG_MODE_CNTL, VGT_VERTEX_REUSE_BLOCK_CNTL, GE_MIN/MAX_VTX_INDX, GE_INDX_OFFSET, VGT_INSTANCE_BASE_ID, ... | `ac_cmdbuf.c` `gfx10_init_graphics_preamble_state()` |
| Plus, in RADV's preamble: SPI_SHADER_PGM_HI_VS, PA_CL_NGG_CNTL, PA_SU_POINT_SIZE/MINMAX, SPI_INTERP_CONTROL_0, PA_SU_VTX_CNTL, PA_CL_VTE_CNTL, PA_SU_LINE_STIPPLE_SCALE | `radv_queue.c` `radv_emit_graphics()` |
| Legacy VS bind: SPI_SHADER_PGM_LO/HI/RSRC1/RSRC2_VS in one SET_SH_REG, then SPI_VS_OUT_CONFIG, SPI_SHADER_POS_FORMAT, PA_CL_VS_OUT_CNTL (context), SPI_SHADER_PGM_RSRC3_VS + LATE_ALLOC_VS, GE_PC_ALLOC (uconfig) | `radv_cmd_buffer.c` `radv_emit_hw_vs()` |
| PS bind: SPI_SHADER_PGM_LO/HI/RSRC1/RSRC2_PS, then SPI_PS_INPUT_ADDR, SPI_PS_IN_CONTROL, PA_SC_SHADER_CONTROL (context), SPI_PS_INPUT_CNTL_n per interpolant | `radv_emit_fragment_shader()`, `radv_emit_ps_inputs()` |
| Legacy VS stages: VGT_SHADER_STAGES_EN = MAX_PRIMGRP_IN_WAVE(2) (+ VS_W32_EN), no NGG bits | `radv_emit_vgt_shader_config_gfx6()` |
| GE_CNTL (uconfig) for legacy VS without GS/tess: PRIM_GRP_SIZE 128, VERT_GRP_SIZE 256 | `gfx10_emit_ge_cntl()` |
| Draw: `DRAW_INDEX_AUTO` with count + `DI_SRC_SEL_AUTO_INDEX` | `radv_cs_emit_draw_packet()` |
| GFX10 CB/DB flush = `RELEASE_MEM` with `CACHE_FLUSH_AND_INV_TS`: the event the ring's fence already uses (`cmdbuf.h` `ariel_cmd_signal()`) | `radv_cs.c` GFX10 cache flush path |

PS5 side (public descriptions of GNM, **not verified** against SDK documents we do not
have): the draw command buffer is a stateful recorder. The game calls
`initializeDefaultHardwareState()` at the start of a command buffer, binds shaders with
`setVsShader()` / `setPsShader()` (the shader objects carry their own precomputed register
values), sets user data per stage, binds render targets with `setRenderTarget(slot, &rt)`
(a `RenderTarget` object initialized once from a description), sets viewport / scissor and
small fixed-function state objects, then `setPrimitiveType()` + `drawIndexAuto(count)`.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Stateful recorder, GNM style**: a default-state packet sequence once per command buffer, then one call per piece of state, then a draw call that emits only the primitive type and the draw packet | Same shape as the PS5 (Part III maps 1:1 onto it); state is set once and reused across draws (cheap draws, the property we want to measure); each call is a small, testable packet group | The game must call the default-state function first in each submission (the ring is shared): a draw recorded without it is a bug the SDK cannot see. Mitigation: the CPU test, and a debug flag in the cmdbuf |
| B | One `ariel_cmd_draw(cb, vs, ps, args, rt, viewport, count)` that writes everything every time (the handoff's first idea) | Impossible to forget state | Not how the PS5 works; ~60+ registers per draw; Part III would need a translation layer on top |
| C | Pipeline object (VS + PS + fixed state baked, Vulkan style) | Fewer packets per draw | Rejected on 2026-11-04 already (`.asb` v3: no pipeline object) |

## What A means concretely (step 1 scope only)

Header `sdk/include/ariel/draw.h` (new), sources `sdk/src/draw.c`. All register values
precomputed on the CPU when an object is created; the `cmd` calls only copy them into packets.

```c
/* Shaders: loaded from .asb v3; distinct types so a PS cannot be bound as a VS. */
struct ariel_vs { uint64_t va; uint32_t rsrc1, rsrc2; unsigned user_sgprs;
                  struct ariel_cs_abi abi;
                  uint32_t spi_vs_out_config, spi_shader_pos_format, pa_cl_vs_out_cntl; };
struct ariel_ps { uint64_t va; uint32_t rsrc1, rsrc2; unsigned user_sgprs;
                  struct ariel_cs_abi abi;
                  uint32_t spi_ps_input_ena, spi_ps_input_addr, spi_ps_in_control,
                           spi_shader_col_format, spi_shader_z_format, spi_baryc_cntl,
                           cb_shader_mask, db_shader_control, pa_sc_shader_control; };
int ariel_vs_load_blob(struct ariel_vs *, const struct ariel_device *, struct ariel_heap *,
                       const void *blob, size_t size, char *err, size_t errsz);
int ariel_ps_load_blob(struct ariel_ps *, ...same...);

/* Color target: described once (GNM RenderTarget). Step 1: linear, VRAM, one format. */
struct ariel_color_target_desc { uint64_t va; uint32_t pitch_px, width, height; uint32_t format; };
struct ariel_color_target { uint32_t cb_color_base, cb_color_view, cb_color_info,
                            cb_color_attrib, cb_color_attrib2, cb_color_attrib3, ...; };
int ariel_color_target_init(struct ariel_color_target *, const struct ariel_color_target_desc *,
                            char *err, size_t errsz);

/* Recording. */
bool ariel_cmd_gfx_default_state(struct ariel_cmdbuf *cb, const struct ariel_device *dev);
bool ariel_cmd_set_vs(struct ariel_cmdbuf *cb, const struct ariel_vs *vs);
bool ariel_cmd_set_ps(struct ariel_cmdbuf *cb, const struct ariel_ps *ps);
bool ariel_cmd_set_vs_args(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, const void *args, size_t n);
bool ariel_cmd_set_ps_args(struct ariel_cmdbuf *cb, const struct ariel_ps *ps, const void *args, size_t n);
bool ariel_cmd_set_color_target(struct ariel_cmdbuf *cb, unsigned slot, const struct ariel_color_target *rt);
bool ariel_cmd_set_viewport(struct ariel_cmdbuf *cb, float x, float y, float w, float h,
                            float zmin, float zmax);
bool ariel_cmd_set_scissor(struct ariel_cmdbuf *cb, unsigned x, unsigned y, unsigned w, unsigned h);
bool ariel_cmd_draw_auto(struct ariel_cmdbuf *cb, unsigned prim_type, unsigned vertex_count);
```

- **`ariel_cmd_gfx_default_state()`**: `CONTEXT_CONTROL` + `CLEAR_STATE` + the GFX10 preamble
  above (RADV's values, each cited), plus the step-1 fixed-function defaults: no culling,
  depth / stencil off (DB_Z_INFO / DB_STENCIL_INFO formats invalid, DB_RENDER_CONTROL,
  DB_DEPTH_CONTROL 0), blending off with RGBA write mask on MRT0 (CB_TARGET_MASK,
  CB_COLOR_CONTROL normal, CB_BLEND0_CONTROL 0), binning off (PA_SC_BINNER_CNTL_0), legacy
  VS stages (VGT_SHADER_STAGES_EN, GE_CNTL), clipping as RADV (PA_CL_CLIP_CNTL). Later steps
  add setters for these (GNM's small state objects: primitive setup, depth, blend), one at a
  time with a test each; until then they are fixed and documented.
- **Args**: the user-SGPR table of each stage turns the argument block into
  SPI_SHADER_USER_DATA_VS_0.. / PS_0.. (same table and rules as `ariel_frame_dispatch()`;
  graphics stages take only U32 / ADDR64 entries, already enforced by the v3 loader).
- **Primitive types**: step 1 accepts only the triangle list (`VGT_PRIMITIVE_TYPE`
  uconfig on GFX10, value from `gfx10.json`); `VGT_NUM_INSTANCES` = 1 and `VGT_INDEX_TYPE`
  are written by the draw call.
- **Color formats**: step 1 accepts only 8_8_8_8 UNORM (the scanout format is XRGB8888), the
  one the PS blob's SPI_SHADER_COL_FORMAT (FP16_ABGR) was chosen for. `set_ps` + `set_color_target`
  do not cross-check each other in step 1; a debug check comes with the second format.
- **Flush for the CPU / display**: no new call. The frame fence (`ariel_ring_submit()`) is
  already `RELEASE_MEM CACHE_FLUSH_AND_INV_TS` + GL2 write-back, which is RADV's GFX10 CB
  flush; part 3 proves it on the board with a control.
- **Not in step 1**: NGG, depth, MSAA, DCC/CMASK/FMASK, indexed draws, instancing, vertex
  buffers / descriptors (option A of the descriptor proposal comes after the triangle).

## CPU test (part 2b), before the board

`tests/graphics/draw_ib_test`: records a triangle frame into a heap-less buffer and decodes the IB
(packet headers, SET_*_REG ranges) into a register map, compared to an expected list of
`(register, value, source)` built from the sources above (values for the triangle's
blobs and a 2560x1080 target). Controls: drop one packet / change one value / swap VS and
PS user data in the recorder, and the comparison must fail for that reason. A second check:
every register the draw depends on (the list) is written after `CLEAR_STATE`, so nothing
comes from the previous user of the ring.

## Open points (to settle in the implementation, each with its source)

- Whether `CLEAR_STATE` on the kernel's gfx10 clear-state data already sets
  PA_SC_TILE_STEERING_OVERRIDE (the board's dump has 1187840; RADV only writes it on GFX11+,
  "set by CLEAR_STATE on gfx10"): read the kernel's `clearstate_gfx10.h`.
- That GFX10's CB accepts a linear color surface (CB_COLOR0_ATTRIB3 swizzle mode linear)
  with the pitch / alignment rules: `ac_surface.c`, `radv_image.c` / `ac_descriptors.c`
  (`ac_set_mutable_cb_surface_fields` or equivalent).
