# Proposal: depth (Phase 3 step 3) (2026-11-05)

Status: **approved 2026-11-05: option A**, the four points at the end as recommended ("the
option closest to the PS5, focused on the final goal"). Implemented the same day
(`sdk/include/ariel/draw.h`, `sdk/src/draw.c`), CPU-tested against RADV (`tests/graphics/draw_ib_test`).
Changes from the text below, found while implementing:

- The RADV depth references are recorded with `tri_z_vs` (the board test's VS), not `tri_vs`.
- `set_depth_target(NULL)` writes what RADV's null state writes (`DB_Z_INFO` / `DB_STENCIL_INFO`
  INVALID, `DB_RENDER_CONTROL`, `DB_RENDER_OVERRIDE2`) plus `PA_SU_POLY_OFFSET_DB_FMT_CNTL` 0; the
  other 11 surface registers keep the last target's values, inert with `Z_INVALID`, as with RADV.
- `ariel_depth_clear_word()` was added (what the clear writes, for checks).

## What is needed

A game binds a depth target and a depth test state, clears the depth target, and draws.
Triangles behind what is already drawn are rejected per pixel. The step ends with a board test in
which a triangle drawn later but farther away loses where the two overlap, checked per pixel.

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

| Fact | Source |
|---|---|
| **GFX10 depth is never linear.** addrlib refuses `ADDR_SW_LINEAR` for depth / stencil, and for depth it allows only the Z modes (`Gfx10ZSwModeMask` = `ADDR_SW_64KB_Z_X` \| `ADDR_SW_VAR_Z_X`). RADV's surface has `DB_Z_INFO.SW_MODE` = 24 = `64KB_Z_X` | `addrlib/src/gfx10/gfx10addrlib.cpp` `ValidateSwModeParams()` (`if (linear) { if (zbuffer \|\| ...) valid = FALSE; }`), `HwlGetPreferredSurfaceSetting()` (`if (flags.depth \|\| flags.stencil) allowed &= Gfx10ZSwModeMask`); `gfx10addrlib.h`; `tests/graphics/radv_ref/tri_depth_ibs.txt` |
| Layout of one level of `64KB_Z_X`: 64 KiB blocks of **128x128 px at 4 B** (D32) and **256x128 px at 2 B** (D16); size = width and height aligned to the block, times bytes per pixel; base aligned to 64 KiB | RADV's `VkMemoryRequirements` at five sizes (`tri_depth_sizes.txt`): 2560x1080 D32 = 20x9 blocks = 11 796 480 B; 1000x600 D16 = 4x5 blocks = 1 310 720 B (128x256 blocks would give 24); 1x1 = 64x64 = one block; alignment 65 536 |
| The blocks are swizzled with pipe / bank XOR bits: a CPU cannot read pixel (x, y) at `y * pitch + x * bpp` | addrlib (`64KB_Z_X` = Z-order + XOR); the address equation is not reimplemented here |
| RADV's state for the triangle + D32, LESS, writes on, **no HTILE** (`RADV_DEBUG=nohiz`) differs from the no-depth triangle in **18 registers and nothing else** (no extra packet: no flush, no clear) | `tri_main.hex` vs `tri_depth_main.hex` decoded with `gfx10.json` (list below) |
| D16 instead of D32 changes only `DB_Z_INFO.FORMAT` (`Z_16`) and `PA_SU_POLY_OFFSET_DB_FMT_CNTL` (`NEG_NUM_DB_BITS` -16, not float) | `tri_depth16_main.hex`; `radv_cmd_buffer.c` `radv_emit_depth_bias_state()` |
| GFX10 DB register order: `DB_RENDER_CONTROL`, `DB_DEPTH_VIEW`, `DB_HTILE_SURFACE`, `DB_RENDER_OVERRIDE2`, `DB_HTILE_DATA_BASE`, `DB_DEPTH_SIZE_XY`, then 7 from `DB_DEPTH_INFO` (`RESOURCE_LEVEL` 1), `DB_Z_INFO`, `DB_STENCIL_INFO`, `DB_Z_READ_BASE`, `DB_STENCIL_READ_BASE`, `DB_Z_WRITE_BASE`, `DB_STENCIL_WRITE_BASE`, then 5 `*_BASE_HI` (`BASE_HI` = va >> 40, 8 bits) | `radv_cmd_buffer.c` `radv_gfx6_emit_fb_ds_state()` (GFX10 branch); `ac_descriptors.c` `ac_init_gfx9_ds_surface()`, `ac_set_mutable_ds_surface_fields()` |
| Without HTILE RADV sets `DB_RENDER_CONTROL.DEPTH_COMPRESS_DISABLE` and `STENCIL_COMPRESS_DISABLE` | `radv_gfx6_emit_fb_ds_state()` (`if (!depth_compressed)`) |
| `ZRANGE_PRECISION` 1 is set in `DB_Z_INFO` even without HTILE (RADV passes `zrange_precision = true`) | `radv_image_view.c` `radv_initialise_ds_surface()`, `ac_set_mutable_ds_surface_fields()` |
| `DB_DEPTH_CONTROL` = `Z_ENABLE`, `Z_WRITE_ENABLE`, `ZFUNC` (`CompareFrag`: NEVER 0, LESS 1, EQUAL 2, LEQUAL 3, GREATER 4, NOTEQUAL 5, GEQUAL 6, ALWAYS 7), stencil functions ALWAYS | `radv_emit_depth_stencil_state()`; `gfx10.json` |
| Unchanged by depth for this PS: `DB_SHADER_CONTROL` (already `EARLY_Z_THEN_LATE_Z`), `PA_SC_BINNER_CNTL_0`, `DB_RENDER_OVERRIDE`, `DB_COUNT_CONTROL` | the same diff (absent from it) |
| Flush: the frame fence's `RELEASE_MEM CACHE_FLUSH_AND_INV_TS` is RADV's GFX10 event when both CB and DB need flushing | `radv_cs.c` (`cb_db_event = V_028A90_CACHE_FLUSH_AND_INV_TS_EVENT`) |
| RADV's clear without HTILE (`loadOp CLEAR`, `nohiz`) is a **draw** (meta shaders, `ZFUNC ALWAYS`, writes on); with HTILE it is a fill of the HTILE metadata plus `DB_DEPTH_CLEAR` | `--zclear 0.25` run (one extra `DRAW_INDEX_AUTO`, `DB_DEPTH_CONTROL 0x00700776`); `vulkan/meta/radv_meta_clear.c` |
| HTILE (RADV's default, TC-compatible when the image is `SAMPLED`): +294 924 B for 2560x1080, a compute fill of the metadata at the layout transition, `TILE_SURFACE_ENABLE`, `DECOMPRESS_ON_N_ZPLANES` 5, `ITERATE_FLUSH`, `DB_HTILE_SURFACE` (`FULL_CACHE`, `PIPE_ALIGNED`), `FLUSH_AND_INV_DB_META` | `tri_depth_htile_*` (kept, not compared yet); `ac_descriptors.c` |

The 18 registers (RADV, D32, 2560x1080, no HTILE; `va` = the depth surface's address):

| Register | Value | Fields |
|---|---|---|
| `DB_RENDER_CONTROL` | `0x00000060` | `STENCIL_COMPRESS_DISABLE`, `DEPTH_COMPRESS_DISABLE` |
| `DB_DEPTH_VIEW` | `0x02000000` | `STENCIL_READ_ONLY` (no stencil aspect); slice 0, mip 0 |
| `DB_HTILE_DATA_BASE` / `_HI`, `DB_HTILE_SURFACE` | 0 | no HTILE |
| `DB_DEPTH_SIZE_XY` | `0x043709ff` | `X_MAX` 2559, `Y_MAX` 1079 |
| `DB_DEPTH_INFO` (`DB_RESERVED_REG_2` in `gfx10.json`) | `0x10000000` | `RESOURCE_LEVEL` 1 |
| `DB_Z_INFO` | `0x80000183` | `FORMAT Z_32_FLOAT`, `SW_MODE` 24, `ZRANGE_PRECISION` |
| `DB_Z_READ_BASE`, `DB_STENCIL_READ_BASE`, `DB_Z_WRITE_BASE`, `DB_STENCIL_WRITE_BASE` | `va >> 8` | stencil = depth (no stencil plane) |
| the four `*_BASE_HI` | `va >> 40` | |
| `DB_DEPTH_CONTROL` | `0x00700716` | `Z_ENABLE`, `Z_WRITE_ENABLE`, `ZFUNC LESS`, stencil ALWAYS |
| `PA_SU_POLY_OFFSET_DB_FMT_CNTL` | `0x000001e9` | `NEG_NUM_DB_BITS` -23, `DB_IS_FLOAT_FMT` |

(`DB_STENCIL_INFO` stays 0 = `STENCIL_INVALID`, as now.)

PS5 side (public descriptions of GNM, **not verified** against SDK documents we do not have):
`Gnm::DepthRenderTarget` is initialized once from a description (size, format, tile mode) and
reports the size and alignment the game must allocate; the game binds it with
`setDepthRenderTarget(&drt)` (null for none). The test is a small state object,
`Gnm::DepthStencilControl` (`init()`, `setDepthControl(zWrite, compareFunc)`,
`setDepthEnable()`), bound with `setDepthStencilControl()`. Depth is tiled on the PS5 too; HTILE
is a separate buffer the target points at, and depth clears are done by a draw (Gnmx) or by
writing HTILE. CPU access to tiled surfaces goes through a tiling library (`sce::GpuAddress`).

## Open questions of the handoff, answered

1. **Does the GFX10 DB take a linear surface?** No (table, first row). The depth target is
   `64KB_Z_X`, so the CPU cannot check pixel (x, y) directly.
2. **HTILE first or not?** Not first. Without it the depth target is plain data (18 registers, no
   metadata to initialize, no decompress before reading it as a texture, no DB_META flush), and
   RADV's `nohiz` IB is an exact reference for it. What HTILE adds: Hi-Z rejection of whole 8x8
   tiles, Z compression (bandwidth), fast clears (only the ~2.5 % metadata is written). The PS5
   uses it, so it comes back as its own step (the `tri_depth_htile_*` reference is already kept).
3. **Clear: CP DMA fill or DB clear?** A fill. The swizzle only permutes elements, so filling the
   whole surface with one value is correct without knowing the layout; it is what we already do
   for color targets (`ariel_cmd_fill`, `CP_SYNC`). A DB clear without HTILE is a full-screen draw
   with its own shaders (RADV's meta path); with HTILE it becomes the fast clear, later.
4. **How to check the result?** Per pixel through the **color** target (linear, CPU reference), and
   the depth surface through a **value histogram**, which does not depend on the layout: with
   flat triangles (constant z) the surface holds only the clear value and the triangles' z values,
   and the count of each is known exactly from the CPU reference (padding inside the 64 KiB
   blocks keeps the clear value). Per-pixel depth readback needs the layout: it comes with the
   texture step (sample the depth surface in a shader, as games do), not with a CPU detiler.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **GNM style**: a depth target object (described once, reports size / alignment, carries its registers), `set_depth_target` (NULL = none), a depth-control state object bound with `set_depth_control`, and `clear_depth_target` (a fill now, the fast clear when HTILE arrives). No HTILE in this step | Same shape as `DepthRenderTarget` / `DepthStencilControl`; registers precomputed, the cmd calls copy them (as the color target); the clear call keeps its signature when HTILE comes | The game must allocate with the reported alignment (64 KiB); clear by fill costs a full write (11.8 MB at 2560x1080 D32) |
| B | Depth as part of the color target call (`set_render_targets(color, depth)`, render-pass style) | One call | Not GNM; the depth target is a separate object and binding on the PS5 |
| C | A with HTILE from the start | Closer to what PS5 games run | Four more mechanisms in one step (metadata init, TC-compatible decompress, DB_META flush, fast-clear values), each a possible silent failure; the no-HTILE state must work first anyway |

## What A means concretely

```c
/* ---- depth targets (GFX10: 64KB_Z_X, never linear) ---- */
#define ARIEL_DEPTH_D32_FLOAT        1u      /* DB_Z_INFO.FORMAT Z_32_FLOAT */
#define ARIEL_DEPTH_D16_UNORM        2u      /* Z_16 */
#define ARIEL_DEPTH_ALIGN            65536u  /* one 64 KiB Z block */

struct ariel_depth_target_desc {
	uint64_t va;                    /* ARIEL_DEPTH_ALIGN aligned */
	uint32_t width, height;         /* 1..16384 */
	uint32_t format;                /* ARIEL_DEPTH_* */
};
struct ariel_depth_target {
	uint32_t width, height, format;
	uint32_t block_w, block_h;      /* 128x128 (D32), 256x128 (D16) */
	uint64_t size_bytes;            /* the allocation; also what the clear fills */
	uint32_t db_render_control, db_depth_view, db_depth_size_xy;
	uint32_t db_depth_info, db_z_info, db_stencil_info;
	uint32_t base, base_hi;         /* va >> 8, va >> 40 (Z and stencil read / write) */
	uint32_t pa_su_poly_offset_db_fmt_cntl;
};
/* Size and alignment before allocating (GNM: the init reports SizeAlign). */
int ariel_depth_target_layout(uint32_t format, uint32_t width, uint32_t height,
                              uint64_t *size_bytes, uint32_t *align_bytes);
int ariel_depth_target_init(struct ariel_depth_target *dt, const struct ariel_depth_target_desc *d,
                            char *err, size_t errsz);

/* GNM DepthStencilControl: depth only in this step (stencil, depth bounds later). */
#define ARIEL_COMPARE_NEVER 0u  /* .. LESS 1, EQUAL 2, LEQUAL 3, GREATER 4, NOTEQUAL 5, GEQUAL 6, ALWAYS 7 */
struct ariel_depth_control { uint32_t db_depth_control; };
void ariel_depth_control_init(struct ariel_depth_control *c, bool test, bool write, uint32_t func);

bool ariel_cmd_set_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt); /* NULL = none */
bool ariel_cmd_set_depth_control(struct ariel_cmdbuf *cb, const struct ariel_depth_control *c);
/* The whole surface set to 'depth' (D32: its float bits; D16: round(depth * 65535) twice per
 * dword), CP DMA with CP_SYNC: later draws in the same submission see it. */
bool ariel_cmd_clear_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt, float depth);
```

- `ariel_cmd_gfx_default_state()` does not change: depth stays off by default (the 18 registers'
  "none" values it writes today). `set_depth_target(NULL)` writes the same "none" values back.
- `set_depth_target` emits RADV's GFX10 sequence above, in RADV's order; it does not touch
  the scissors (the color target sets the render area; a depth target smaller than the color
  target is refused by a debug check in the test, not by the SDK, as GNM leaves it to the game).
- The SDK does not cross-check that a bound depth target exists when the test is on: the DB with
  `FORMAT Z_INVALID` and `Z_ENABLE` is a state RADV never emits; the board test has a control for
  it only if it is safe (see below), otherwise it stays documented.
- Not in this step: HTILE, stencil, depth bounds, depth bias values, MSAA depth, mip levels /
  arrays, reading the depth target as a texture, `Z_READ_ONLY`.

## Shader

`tri.vert` has `z = 0`. A new `tri_z.vert`: the same three `vec2` positions plus one `float z`
for the triangle (28 bytes, 7 user SGPRs, under the 16 limit), `gl_Position = vec4(p, z, 1)`.
Flat triangles keep every expected depth value exact: the viewport maps z with scale 1 and
offset 0 (`set_viewport(..., 0, 1)`), so D32 stores z itself and D16 stores `round(z * 65535)`.
Its ACO code is compared with RADV's (`make radv-cmp`, operands and modifiers, not only opcodes).

## CPU test (before the board)

`tests/graphics/draw_ib_test` gets a depth case: record the triangle with `tri_z`'s registers + depth
target + control, replay on the clear-state model, and compare with `tri_depth_*` (D32) and
`tri_depth16_*` (D16): **0 unexpected differences**, the same expected list as now. Controls,
each must be seen: `ZFUNC` changed, writes off, `SW_MODE` linear, `DEPTH_COMPRESS_DISABLE`
dropped, the D16 IB against RADV's D32 one. Plus `ariel_depth_target_layout()` against the ten
sizes in `tri_depth_sizes.txt`.

## Board test (`tests/graphics/tri_depth_test`, model `tri_test`, plan `tests/plans/graphics.tests`, gfx-ok)

Frame 1: fill the color target, clear the depth target to 1.0 (both with guards before and
after), draw triangle A (near, z 0.25, color 1) and then triangle B (far, z 0.75, color 2) that
overlaps A, with `LESS` and writes on; fence. Expected, per pixel from the CPU reference: A's
color inside A, B's color inside B outside A, the clear color elsewhere. Depth surface
histogram: exactly `|A|` values of 0.25, `|B \ A|` of 0.75, the rest 1.0 (padding included).
Guards intact. D32 and D16, 2560x1080 and 1000x600 (partial blocks on both axes).

Controls (each must change the result the way the reference predicts):

- **test off** (`ZFUNC ALWAYS`): B wins in the overlap (draw order), histogram changes
  accordingly;
- **GREATER**: nothing passes against a 1.0 clear: only the clear color, histogram all 1.0;
- **writes off** (`LESS`): both pass against 1.0, B wins in the overlap, histogram all 1.0;
- **clear 0.5**: A passes, B is rejected everywhere;
- **no depth target bound** while the test is on: only if a dry run on the board shows it is
  harmless (it is not a state RADV emits); otherwise not run, and noted.

## To decide

1. Option A (GNM-style objects, no HTILE in this step)?
2. Clear by CP DMA fill (`ariel_cmd_clear_depth_target`), the fast clear later with HTILE?
3. Check by color per pixel + depth histogram now; per-pixel depth readback in the texture step?
4. Both D32 and D16 in this step (the reference shows D16 costs two register values)?
