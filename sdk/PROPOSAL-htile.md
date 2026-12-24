# Proposal: HTILE (Hi-Z, depth compression, fast clear) (2026-11-05)

Status: **approved 2026-11-05** ("prossiga": the recommended options 1A, 2A, 3A, 4A, 5A and the
checks of point 6). Order 4 of `docs/ROADMAP.md`, section 2. **Done 2026-11-05**: the board
`20261105-195544-phase3-htile` 22/22, the whole plan `20261105-195742-phase3` 190/190, on screen
`20261105-201409-phase3-kms-htile`.

## What is needed

The depth target of `sdk/PROPOSAL-depth.md` (option A, no HTILE) gets HTILE: depth metadata, 4 bytes
per 8x8 pixel tile. It brings three things:

- **Hi-Z:** the DB rejects whole tiles against each tile's Z range before the per-pixel test.
- **Z compression:** tiles are stored as plane equations, so less bandwidth.
- **Fast clear:** only the metadata is written. That is 294 912 B instead of 11 796 480 B at
  2560x1080 D32.

RADV enables HTILE by default on this chip. It is needed for the Phase 4 fill-rate workloads and
for the like-for-like Phase 5 comparison. The images must stay exactly what they are without
HTILE. The step ends with board tests that prove three things: the images are unchanged, HTILE is
really in use (the fast clear does not touch the surface, and Hi-Z rejects tiles), and the depth
read as a texture is right.

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

| Fact | Source |
|---|---|
| RADV uses HTILE for any depth/stencil attachment of at least 8x8 px with one level (or mips with one layer on GFX10), unless `nohiz` | `radv_image.c` `radv_use_htile_for_image()` |
| **TC-compatible** HTILE (the texture unit reads the compressed surface with no decompress pass) is chosen when the image is also `SAMPLED`, `INPUT_ATTACHMENT` or `TRANSFER_SRC`; gfx1013 has `has_tc_compatible_htile` | `radv_use_tc_compat_htile_for_image()`; `ac_gpu_info.c` (`gfx_level >= GFX8 && < GFX12`) |
| Without TC compatibility, sampling the depth needs a decompress first; RADV does it at the layout transition (a DB decompress draw) | `radv_layout_is_htile_compressed()`; `radv_meta_decompress.c` |
| **gfx1013 has the "TC Z clear" bug, both encodings.** On the bugged chips the DB still widens a cleared tile's Z range during the depth test even when no fragment writes. That can flip the bit the texture unit reads as the clear value. Mesa's workaround: use the Z+stencil encoding even with no stencil, and set `DB_Z_INFO.ZRANGE_PRECISION` = 0 when the last fast clear was 0.0 and 1 otherwise | `ac_gpu_info.c`: `has_htile_tc_z_clear_bug_without_stencil = GFX8 \|\| family == CHIP_GFX1013`, `_with_stencil` the same (comment cites PAL `DepthStencilView::UpdateZRangePrecision` and a dEQP case); `RADV_DEBUG=info` on the shim prints both = 1; `radv_image.h` `radv_image_tile_stencil_disabled()`, `radv_image_has_tc_compat_zrange_metadata()` |
| So on gfx1013 a TC-compatible depth-only target uses **`TILE_STENCIL_DISABLE` 0** and the Z/S HTILE encoding (`zmask:4 sr0:2 sr1:2 smem:2 unused:2 zdelta:6 zbase:14`). A plain (non-TC) target uses **`TILE_STENCIL_DISABLE` 1** and the Z-only encoding (`zmask:4 minz:14 maxz:14`) | `radv_image_tile_stencil_disabled()`; `ac_descriptors.h` `ac_htile_dword` |
| Initial HTILE words ("uncompressed, range [0, 1]"): Z/S `HTILE_ZS_UNCOMPRESSED`; Z only `HTILE_Z_UNCOMPRESSED` | `ac_descriptors.h`; `radv_get_htile_initial_value()` |
| Fast-clear HTILE words: `HTILE_ZS_CLEAR_REG(d)` (zmask 0, sr0 = sr1 = 3, zbase = round(d * 0x3FFF)), `HTILE_Z_CLEAR_REG(d)` (zmask 0, minz = maxz = round(d * 0x3FFF)). The full value is in `DB_DEPTH_CLEAR` | `ac_descriptors.h`; `radv_meta_clear.c` `radv_get_htile_fast_clear_value()` |
| A depth-only clear of a Z/S HTILE preserves the stencil bits (mask `zmask \| zdelta \| zbase \| unused`, read-modify-write); with Z only the whole word is written | `radv_get_htile_mask()`, `clear_htile_mask()` |
| **TC-compatible fast clears only for 0.0 and 1.0**; plain HTILE takes any value in [0, 1] | `radv_can_fast_clear_depth()`, `radv_is_fast_clear_depth_allowed()` |
| HTILE state on GFX10: `DB_Z_INFO.TILE_SURFACE_ENABLE`, `ALLOW_EXPCLEAR`; `DB_HTILE_DATA_BASE` = va >> 8 (+ `_HI`); `DB_HTILE_SURFACE` = `FULL_CACHE` \| `PIPE_ALIGNED`; `DECOMPRESS_ON_N_ZPLANES` = 5 for TC (4 + 1, one sample), else 15 with `ALLOW_EXPCLEAR` or 0; TC: `DB_Z_INFO.ITERATE_FLUSH` 1, `DB_STENCIL_INFO.ITERATE_FLUSH` = !`TILE_STENCIL_DISABLE`; `DB_RENDER_CONTROL.DEPTH_COMPRESS_DISABLE` 0 | `ac_descriptors.c` `ac_init_gfx9_ds_surface()`, `ac_get_decompress_on_z_planes()`, `ac_set_mutable_ds_surface_fields()`; `radv_gfx6_emit_fb_ds_state()` |
| RADV's TC-compatible reference against the no-HTILE one: 6 DB registers differ (`DB_RENDER_CONTROL` 0x60 -> 0x20, `DB_HTILE_DATA_BASE`/`_HI`, `DB_Z_INFO` 0x80000183 -> 0xa2800983, `DB_STENCIL_INFO` 0 -> 0x800, `DB_HTILE_SURFACE` 0 -> 0x00040002), plus the init dispatch's compute registers | `tests/graphics/radv_ref/tri_depth_htile_*` against `tri_depth_*` by `reg_diff.py` (legacy VS references) |
| RADV does not know the last clear value at bind time (Vulkan `loadOp LOAD`). So it keeps the clear value and a "last clear was 0" word in memory after the HTILE. It loads `DB_DEPTH_CLEAR` with `LOAD_CONTEXT_REG_INDEX`, and re-writes `DB_Z_INFO` with `ZRANGE_PRECISION` 0 under a `COND_EXEC` on that word. `reg_diff.py` does not model `COND_EXEC`, so its "ZRANGE_PRECISION 1 -> 0" is the skipped write. The word is 0, so the GPU keeps 1 | `tri_depth_htile_ibs.txt` (`COND_EXEC` at `...988008`, `LOAD_CONTEXT_REG_INDEX` offset 11 = `DB_DEPTH_CLEAR`); `radv_update_zrange_precision()`, `radv_set_ds_clear_metadata()` |
| RADV's HTILE init (layout transition from `UNDEFINED`): `FLUSH_AND_INV_DB_META`, then `RELEASE_MEM FLUSH_AND_INV_DB_DATA_TS` + `WAIT_REG_MEM` (DB idle), then a compute fill of the whole HTILE with value / mask (`0xfffff00f` / keep `0x3f0`: the depth bits of `HTILE_ZS_UNCOMPRESSED`), then `CS_PARTIAL_FLUSH` | `tri_depth_htile_ibs.txt` lines 441-492; `radv_meta_clear.c` `clear_htile_mask()` |
| At the end of the command buffer RADV emits `FLUSH_AND_INV_DB_META` as its own event, before the end-of-pipe `RELEASE_MEM`. On GFX6-10 that event is separate from the TS flush event | `tri_depth_htile_ibs.txt` line 1811; `radv_cs.c` (`if (flush_bits & RADV_CMD_FLAG_FLUSH_AND_INV_DB_META) radeon_event_write(...)`) |
| `tcc_rb_non_coherent` = 0 on this chip (16 RBs, 16 TCC blocks), so the extra TC-compat flush of `radv_image.c:1151` does not apply | `RADV_DEBUG=info` on the shim; `ac_gpu_info.c` |
| **HTILE size and alignment (one level, GFX10):** `size = ceil(w / metaBlk.w) * ceil(h / metaBlk.h) * metaBlkSize`, `baseAlign = max(metaBlkSize, 1 << (pipesLog2 + 11))` = at least 32 KiB with 16 pipes; only `64KB_Z_X` and pipe-aligned are valid. The same for D16 and D32 (the meta block is computed for the depth/stencil data type, not the format) | `addrlib/src/gfx10/gfx10addrlib.cpp` `HwlComputeHtileInfo()` |
| At 2560x1080 the HTILE is **294 912 B**. RADV's image is 12 091 404 B = 11 796 480 depth + 294 912 HTILE + 12 B of RADV's own metadata (8 B clear values + 4 B zrange word, at `htile + 294 912`) | `tri_depth_htile_run.txt`; the `DB_HTILE_DATA_BASE` and `WRITE_DATA` addresses in `tri_depth_htile_ibs.txt` |
| A TC-compatible sampled depth descriptor gets `COMPRESSION_EN` 1, `META_PIPE_ALIGNED` 1, `META_DATA_ADDRESS` = the HTILE va (WORD6 bits from va >> 8, WORD7 = va >> 16) | `ac_descriptors.c` (GFX10-11 branch of the image descriptor); `radv_image_view.c` (`tc_compat_htile_enabled`) |

PS5 side:

- **Level 3 (Kyty, `4733b7e`).** The PS5 depth path treats HTILE as a **separate buffer** that
  `DB_HTILE_DATA_BASE` points at. It has its own size and alignment: 32 768 B alignment for every
  next-gen entry, for example 196 608 B at 1920x1080 D32 (`Tile.cpp` `infos_next_gen`). That
  alignment matches addrlib's 32 KiB floor above. The sizes are the PS5's pipe configuration, not
  ours.
- **Level 3 (Kyty), clears.** Titles clear depth with a **DB clear draw**:
  `DB_RENDER_CONTROL.DEPTH_CLEAR_ENABLE` with `DB_DEPTH_CLEAR`. Kyty turns that into a Vulkan
  `loadOp CLEAR` (`GraphicsRender.cpp:1508`) and has only seen 0.0 and 1.0 (`:1175`). Titles also
  run decompress draws (`DEPTH_COMPRESS_DISABLE` with HTILE on, `:3825`).
- **Level 2 (public descriptions of GNM, not verified).** The depth target carries the HTILE
  address and the HTILE enable, and the game allocates the HTILE from a reported size and
  alignment.

## Options

### 1. Where the HTILE lives

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A separate buffer the depth target points at**: `htile_va` in the description, `ariel_depth_target_htile_layout()` reports size and alignment (addrlib's formula) | The PS5 shape (Kyty level 3, GNM level 2); the game owns and places it; `htile_va` 0 = no HTILE, today's target unchanged | One more allocation for the game |
| B | After the depth surface in one allocation (RADV's image) | One allocation | Not the PS5 shape; RADV does it because Vulkan binds one memory per image |

### 2. Which HTILE mode

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Both RADV modes, a flag in the description**: `ARIEL_HTILE_TEXTURE` (TC-compatible, Z/S encoding on gfx1013, fast clear 0.0 / 1.0, can be sampled) and `ARIEL_HTILE_DEPTH_ONLY` (Z encoding, any fast-clear value, cannot be sampled: `ariel_desc_image_from_depth()` refuses it) | Each is exactly what RADV picks for the same use (sampled or not), so the Phase 5 comparison is like for like; the difference is a few bits and the clear word | Two references, two sets of board cases |
| B | TC-compatible only | One mode; anything can be sampled | A main depth buffer that is never sampled gets the Z/S encoding and the clear-value limit RADV would not impose |
| C | Plain only, plus a decompress pass before sampling | The best Hi-Z precision | A decompress draw: new shaders, a new pass, no gain for this project now |

### 3. The fast clear

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Fill the HTILE with the clear word by CP DMA** (`ariel_cmd_fill`, `CP_SYNC`), RADV's content with the SDK's fill engine. Before it, `FLUSH_AND_INV_DB_META` and a wait for the DB (RADV's sequence). A value the mode cannot fast-clear (TC: not 0.0 / 1.0) is a full clear: fill the surface with the value and the HTILE with the "uncompressed" word | Layout-agnostic (one word everywhere, as the no-HTILE clear); no shader; RADV's words, so checkable on the CPU | Not the titles' form (a DB clear draw); the TC Z/S depth-only clear writes the whole word, not RADV's read-modify-write. That is valid because there is no stencil, but it differs from RADV (listed in the expected differences) |
| B | A DB clear draw (`DEPTH_CLEAR_ENABLE`), the form titles use (Kyty level 3) | Closest to what PS5 command buffers contain | No RADV reference on gfx1013 (RADV clears HTILE by fill); needs a full-screen draw with its own VS / PS; nothing in Part III depends on it, because titles write that draw in their own PM4 |

### 4. The gfx1013 Z-range workaround

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The target carries its fast-clear value** (`clear_depth` in the description, fixed at init). `ZRANGE_PRECISION` (0 if the value is 0.0, else 1) and `DB_DEPTH_CLEAR` are computed once and written by `set_depth_target` | No `COND_EXEC`, no metadata in memory; the game knows its clear value, as on a console (GNM sets the clear value as state) | A target fast-clears to one value. Another value is a full clear (option 3A) |
| B | RADV's in-memory metadata + `COND_EXEC` + `LOAD_CONTEXT_REG_INDEX` | Any value at any time, like Vulkan | A driver mechanism for an API problem the SDK does not have |

### 5. Flushing the metadata

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | `ariel_cmd_clear_depth_target()` emits its own pre-sync (above), and the **frame-end signal always emits `FLUSH_AND_INV_DB_META`** before its `RELEASE_MEM` (RADV's end of command buffer) | Correct across submissions with no game action, as the color and depth data are today; one event per frame | One more event in every frame, HTILE or not (no image changes; the `[hash]` CRCs must stay equal) |
| B | Only when a target with HTILE was bound in the frame | No event without HTILE | State the frame end has to track |

The same-submission depth-to-texture barrier stays where it is (roadmap order 5). Reading depth
as a texture stays "a later frame", as in step 4c.

## What the recommended options mean concretely

```c
#define ARIEL_HTILE_NONE        0u
#define ARIEL_HTILE_TEXTURE     1u   /* TC-compatible: sampled without decompress; fast clear 0.0 / 1.0 */
#define ARIEL_HTILE_DEPTH_ONLY  2u   /* not sampled; fast clear to any value in [0, 1] */

struct ariel_depth_target_desc {
	uint64_t va;                    /* ARIEL_DEPTH_ALIGN aligned */
	uint32_t width, height, format;
	uint32_t htile;                 /* ARIEL_HTILE_* (NONE = today's target, unchanged) */
	uint64_t htile_va;              /* aligned to what ariel_depth_target_htile_layout() reports */
	float    clear_depth;           /* the fast-clear value (DB_DEPTH_CLEAR, ZRANGE_PRECISION) */
};
/* addrlib's HwlComputeHtileInfo() for one level, 64KB_Z_X, pipe-aligned. */
int ariel_depth_target_htile_layout(uint32_t width, uint32_t height,
                                    uint64_t *size_bytes, uint32_t *align_bytes);
/* The HTILE set to "uncompressed, range [0, 1]" (RADV's initial word): once, before first use. */
bool ariel_cmd_init_depth_htile(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt);
/* Unchanged signature. With HTILE and depth == dt's clear_depth (and allowed by the mode): the fast
 * clear. Otherwise: the surface filled, and the HTILE set to uncompressed. */
bool ariel_cmd_clear_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt, float depth);
```

- `ariel_depth_target` gains `db_htile_data_base`, `db_htile_surface`, `db_depth_clear`,
  `htile_va`, `htile_size`, `htile_clear_word`, `htile_init_word`. `set_depth_target` emits RADV's
  GFX10 DB sequence with those values in place of the zeros, plus `DB_DEPTH_CLEAR`.
- `ariel_desc_image_from_depth()` sets `COMPRESSION_EN` / `META_PIPE_ALIGNED` /
  `META_DATA_ADDRESS` for `ARIEL_HTILE_TEXTURE`, and refuses `ARIEL_HTILE_DEPTH_ONLY`.
- Not in this step: stencil, mips / arrays with HTILE, MSAA, the DB clear draw, the decompress
  pass, partial (rectangle) clears.

## Checks

### Step 1, CPU (`make -C tests/graphics check`, the references in `ariel-mesa`)

- **New RADV references** on the NGG passthrough path (`nonggc`), D32 2560x1080:
  - TC with `loadOp LOAD`; TC with `CLEAR 1.0`; TC with `CLEAR 0.0`;
  - plain (a new `radv_draw_ref` flag for a depth image without `SAMPLED`) with `LOAD`, and with
    `CLEAR 0.5`;
  - D16 TC with `LOAD`.

  Plus the sampled descriptor with HTILE (`radv_desc_ref`). The legacy `tri_depth_htile_*` stays
  as it is.
- **HTILE layout:** `texc` (it already links addrlib with the board's values) prints HTILE size /
  alignment at the ten `tri_depth_sizes.txt` sizes, D32 and D16. `ariel_depth_target_htile_layout()`
  must match all of them, and 294 912 B at 2560x1080 must match the RADV image above.
- **`draw_ib_test`:** for each reference, the SDK's DB state = RADV's on the clear-state model,
  with these expected differences, each listed:
  - the HTILE address;
  - the init: CP DMA instead of compute;
  - `COND_EXEC` / `LOAD_CONTEXT_REG_INDEX` replaced by fixed values, which RADV's would also be
    after the `COND_EXEC`;
  - the HTILE words: equal to RADV's fill values.

  Controls, each must be seen:
  - `TILE_SURFACE_ENABLE` dropped;
  - `ZRANGE_PRECISION` inverted;
  - `TILE_STENCIL_DISABLE` flipped;
  - a TC target with the Z-only clear word;
  - `DB_DEPTH_CLEAR` different from the fast-clear value.
- **Descriptor:** the TC sampled descriptor = RADV's bit for bit, except the address.

### Step 2, the board (gfx-ok, no screen, no sudo; `tests/plans/graphics.tests`)

`tri_depth_test --htile texture|depth-only` and `cube_test --htile texture`. With HTILE the raw
surface no longer holds plain floats (compressed tiles hold plane data, fast-cleared tiles keep
old bytes). So the value histogram of step 3 is replaced by the step 4c **readback through the
texture unit** (TC mode). That read decompresses, and it is what a game samples.

- **Same images:** every `zdepth-*` / `zread-*` / cube case with HTILE gives the same color per
  pixel as now, and in TC mode the same depth per pixel through the texture. The `[hash]` CRCs of
  the color must equal those of the no-HTILE cases (`tools/hash_cmp.py`). `depth-only` has no
  readback (it cannot be sampled), so its depth is judged through the color.
- **HTILE is live (the fast clear writes metadata only):** fill the raw depth surface with a
  marker, fast-clear to 1.0, then draw.
  - The texture read gives 1.0 in every untouched pixel.
  - The raw surface still holds the marker in tiles no triangle touched.

  Control: the same with `--htile none`. The marker is gone, because the full fill overwrote it.
- **Hi-Z is live:** a control that fills the HTILE with the "cleared to 0.0" word while
  `DB_DEPTH_CLEAR` says 1.0, then draws A and B with `LESS`. Expected: nothing drawn, because
  Hi-Z sees every tile at range [0, 0] and rejects it whole. Hi-Z rejection is not specified in
  the sources we have, so this is an **observation**: the outcome is recorded either way, and only
  "nothing drawn" counts as proof.
- **The gfx1013 Z-range bug, observed:** TC, clear to 0.0, then a draw whose fragments all fail
  the test (`LESS` at z 0.25), read back through the texture:
  - with the SDK's `ZRANGE_PRECISION` 0: 0.0 everywhere;
  - as a probe with 1: 1.0 where the bug flips the bit.

  Recorded in `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md` either way.
- `--iters 10` repeat cases, as now.

### Step 3

The rows in `docs/PS5-ALIGNMENT.md`:

- the separate HTILE buffer;
- the fill instead of the titles' DB clear draw, as a deviation;
- the fixed clear value.

Then `cube_kms` with HTILE on screen, by the author, once.

## To decide

1. HTILE as a separate buffer the depth target points at (1A)?
2. Both RADV modes, texture-compatible and depth-only, by a flag (2A)?
3. Fast clear by CP DMA fill of RADV's words, with a full clear for the values the mode cannot
   fast-clear (3A), and the DB clear draw left for later?
4. The fast-clear value fixed in the target, `ZRANGE_PRECISION` / `DB_DEPTH_CLEAR` computed once
   (4A)?
5. `FLUSH_AND_INV_DB_META` in every frame-end signal (5A)?
6. The checks above. The two observation tests (Hi-Z, the Z-range bug) count only as records,
   not as gates.
