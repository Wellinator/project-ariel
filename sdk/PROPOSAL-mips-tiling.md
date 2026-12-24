# Proposal: mip levels, tiled color textures, single-channel formats (2026-11-05)

Status: **approved 2026-11-05, done 2026-11-05** (steps 1-5). Approved by a bare "prossiga": the recommended options, 1A, 2A, 3A, R8 and
R8G8 now with BC1-BC7 next, implicit LOD judged only where it is exactly derivable. Step 1 done
the same day (CPU; `tests/graphics/README/blend-mips.md`, "Mip levels and tiled textures"). Changes from the text, found while implementing:

- **Level sizes round up.** addrlib's `Gfx10Lib::GetMipSize()` shifts with `ShiftCeil`, so
  1000x600's level 4 is 63x38, not Vulkan's 62x37. The linear chain's offsets follow it (RADV's
  `vkGetImageSubresourceLayout` = the SDK's at all 306 levels), and a floor-rounding control
  gives another size in 12 of the 36 linear chains. The texture unit's own level sizes (what
  `textureSize()` returns, what it addresses) are a board question for step 4.
- **A view of a middle range writes both fields**: levels 1..2 give `BASE_LEVEL` 1 and
  `LAST_LEVEL` 2; `MAX_MIP` keeps the image's.
- **RADV's tiled image of 1x1 is linear** (`SW_MODE` 0, alignment 256); 4096x2 / 13 and 300x7 / 4
  take `SW_4KB_D_X`. The SDK accepts mode 0 in a `.atx` as a linear image.
- `ariel_image_info.size_bytes` is checked for a linear image too (it must equal the layout's when
  given), so a `.atx` holding a linear chain is checked the same way.

Step 2 done the same day on the CPU (`tools/texc/README.md`, `tests/graphics/README/blend-mips.md`). Changes and
findings:

- **The rounded-up level size is memory, not texels.** A level's texels are `max(1, dim >> L)`
  (rounded down, as Vulkan); addrlib reserves the rounded-up size, so an odd chain's level can have
  a padding row or column (0 in the `.atx`). Step 4 still asks the board which size the texture
  unit addresses.
- **The `.atx` level table holds byte ranges**: the first and last byte of each level's texels
  (they overlap inside the mip tail), plus the row pitch for a linear chain. addrlib gives per-level
  offsets for linear surfaces only. The loader requires a linear chain's table to equal the SDK's
  layout.
- **The byte check found a difference, and the board decided it**: texc and RADV's host image copy
  disagree on R8G8 in `SW_64KB_R_X` (4 of the 45 chains; the same elements in another order), and
  agree on the other 41. As the proposal said, the board decided (`tests/plans/graphics-atxprobe.tests`,
  run `20261105-173200-phase3-atxprobe`): the texture unit reads texc's bytes (0 pixels wrong) and
  not RADV's (72 390 of 145 161). RADV's host image copy is wrong there on GFX10, which agrees with
  RADV keeping it off on this generation.
- The byte reference is a CRC-32 per image (`tests/graphics/desc_ref/radv_hic_tex.txt`), not the images
  (60 MB); `ARIEL_HIC_DUMP` writes them when a difference must be located.

Step 3 done the same day (CPU): `texture()` in a pixel shader compiles to RADV's code in order
(`tri_tex_mip`, `make radv-cmp`), with a control against `textureLod(..., 0)`. No change from the
text.

Step 4, board tests 1 and 2, done the same day (runs `20261105-173608-phase3`, 145/145, and
`20261105-174523-phase3`, 38/38; `tests/graphics/README/blend-mips.md`). Changes: the explicit level is selected by
the sampler's LOD clamp or the descriptor's level range on the existing `textureLod(uv, 0)` shader,
not by a shader constant (no new shader needed; both ways agree). The step 1 board question is
answered: the texture unit addresses a level at its rounded-down size.

Step 4, test 3, done the same day (run `20261105-180233-phase3`, 7/7; `tests/graphics/README/blend-mips.md`, "Step 4,
test 3"). Changes and findings: the test is `tex_test --blend` (the existing texture path) with a
new pixel shader, `tri_tex_alpha.frag` (code = RADV's). The model's alpha is the shader's FP16
export (rounded toward zero), which the board confirmed where it differs from b / 255. White text
is bit-exact; a color of 0.75 is off by 1 LSB in B in 0.4-1.2 % of the pixels, inside the
tolerance and not explained by an FP16 rounding of the product (open, `docs/BOARD-FACTS.md`).

Step 5 done the same day: `docs/PS5-ALIGNMENT.md` has the rows for `initAs2d`,
`setMipLevelRange`, the pre-tiled asset path, the linear chain's agreement with Kyty, the host
image copy finding, and two deviations (no runtime tiler, tile swizzle 0). **The proposal is
done.**

The text below is the proposal as approved. The facts marked "probe" come from a scratch run of `tools/radv_desc_ref` with two
extra modes (`--tiled`, `--linmip`) on the gfx1013 drm-shim, Mesa 26.2.6, 2026-11-05; step 1
versions those modes and their output in `tests/graphics/desc_ref/`.

## What is needed

Today an image is 2D, one mip level, linear, in four formats (`sdk/include/ariel/desc.h`). The
next work in `docs/ROADMAP.md` (order 3, approved 2026-11-05) needs:

- **Mip chains**: a texture with all its levels, the sampler choosing the level (`texture()` in a
  pixel shader) or the shader naming it (`textureLod()`).
- **Tiled ("non-linear") color textures**: the layout the texture unit is built for. Linear
  textures sample slowly and are what a real title rarely ships.
- **Single-channel formats**: `R8_UNORM` (the launcher's font atlas) and `R8G8_UNORM` (two
  channels: normal maps, signed-distance fonts with a second channel).

## Facts from the sources

### The descriptor (level 1)

| Fact | Source |
|---|---|
| Mip fields: `BASE_LEVEL` [15:12] and `LAST_LEVEL` [19:16] in word 3, `MAX_MIP` [7:4] in word 5. `SW_MODE` [24:20] in word 3 | `gfx10-rsrc.json` `SQ_IMG_RSRC_WORD3`, `_WORD5` |
| RADV, a 9-level 256x256 chain: `LAST_LEVEL` 8, `MAX_MIP` 8, `BASE_LEVEL` 0. A view starting at level 8 changes **only** `BASE_LEVEL` (8); `LAST_LEVEL` and `MAX_MIP` keep the image's | probe `--tiled` (word 3 `91b80fac` vs `91b88fac`, word 5 `00400080` both) |
| The base address is the start of the whole chain (`va >> 8`). The hardware finds each level from width, height, levels and `SW_MODE`; the descriptor holds no per-level offset or pitch | probe; `ac_descriptors.c` `ac_set_mutable_tex_desc_fields()` |
| Formats: `GFX10_FORMAT_8_UNORM` = 1, `GFX10_FORMAT_8_8_UNORM` = 14. RADV's swizzles: R8 = (X, 0, 0, 1) (word 3 low bits `0x204`), R8G8 = (X, Y, 0, 1) (`0x22c`) | `gfx10-rsrc.json` enum `GFX10_FORMAT`; probe |
| Linear R8 1000x600: row pitch 1024 bytes (256-byte aligned), as the existing linear rule `[M-LIN]` gives | probe (`vkGetImageSubresourceLayout`) |

### Tiled layouts: what RADV picks (level 1)

Every case: `OPTIMAL`, usage `SAMPLED | TRANSFER_DST`, one layer, one sample. Swizzle mode names
from addrlib `inc/addrtypes.h` `AddrSwizzleMode`.

| Image | `SW_MODE` | Alignment | Size |
|---|---|---|---|
| RGBA8 2560x1080, 1 level | 27 `SW_64KB_R_X` | 65536 | 11 796 480 |
| RGBA8 256x256, 9 levels | 27 `SW_64KB_R_X` | 65536 | 393 216 |
| RGBA8 1000x600, 10 levels | 27 `SW_64KB_R_X` | 65536 | 3 801 088 |
| RGBA8 64x64, 7 levels / 16x16, 5 levels | 22 `SW_4KB_D_X` | 4096 | 24 576 / 4096 |
| R8 and R8G8: the same split (256x256 and up 64 KB R_X, 64x64 and down 4 KB D_X) | 27 / 22 | 65536 / 4096 | R8 256x256x9: 131 072 |
| BC1 (not in scope, for the record) | 26 `SW_64KB_D_X` / 22 | 65536 / 4096 | |

- RADV gets these from addrlib (`ac_surface.c` `gfx9_compute_surface()`, addrlib
  `Addr2GetPreferredSurfaceSetting()`), with the chip's address configuration. The choice depends
  on size, format, level count and usage; it is not one fixed mode.
- **Tile swizzle.** RADV XORs a per-image "pipe/bank swizzle" into the base address (word 0's low
  bits: `0x...880` for an image at `0x...800`, `tile_swizzle` 128). It comes from a monotonic
  counter per allocated image, to spread render targets over memory channels; it is 0 for
  shareable, host-transfer, depth and some other images (`ac_surface.c` `use_tile_swizzle()`).
  In the probe it was 0, 64, 128 or 192 depending on the image. It is a performance hint for
  render targets, not needed for correctness.
- No DCC or other metadata in these descriptors (words 6-7 are 0). DCC stays out of scope.

### Linear mip chains (level 1, agreeing with level 3)

RADV accepts linear images with mip chains on gfx1013 (`radv_formats.c`: linear limits mips only
for 96-bit formats). The layout (probe `--linmip`, `vkGetImageSubresourceLayout` per level):

- **Smallest level first.** RGBA8 256x256, 9 levels: level 8 at offset 0, level 7 at 256, ...,
  level 0 at 98 048; total 360 192, alignment 256.
- Each level's row pitch is its width in bytes aligned to 256; its size is pitch x height. RGBA8
  1000x600: pitches 4096, 2048, 1024, 512, then 256; total 3 283 712.
- The descriptor: `SW_MODE` 0, `LAST_LEVEL` / `MAX_MIP` = levels - 1, base = the chain's start.
- **The same numbers appear in Kyty** (level 3). `source/emulator/src/Graphics/Tables/
  TileTextureInfo_0_56.inc` (auto-generated; the file does not say from what) holds the layouts
  of PS5 textures Kyty met. For `k8_8_8_8UNorm` 256x256, 9 levels, `kLinear`, it has the same
  total (360 192), alignment (256) and per-level offsets (98 048, 32 512, ..., 256, 0). The 3840x2160
  one-level entry (33 177 600) matches too. Kyty's PS5 path takes only linear textures
  (`Texture.cpp`: `EXIT_NOT_IMPLEMENTED(tile != 0)` for the new formats), so this shows PS5
  titles **do** ship linear mip chains. It does not show that they never ship tiled ones.

### CPU-side tiling in Mesa (level 1)

- `ac_surface.c` `ac_surface_addr_from_coord()`: the byte address of texel (x, y) of level L
  through addrlib `Addr2ComputeSurfaceAddrFromCoord()`. It is exact by construction, but slow
  (one call per element).
- `ac_surface_copy_mem_to_surface()` (addrlib `CopyMemToSurface`) tiles a whole region. RADV uses
  it for `VK_EXT_host_image_copy`. **On GFX10 RADV keeps this off by default**:
  `radv_physical_device.c` `radv_host_image_copy_enabled()` says "HIC is supported on GFX10 but
  the recent addrlib bump introduced few regressions that should be fixed soon". It is reachable
  with `RADV_EXPERIMENTAL=hic`. So it can serve as a second reference, but not as an authority.
- `tools/shaderc` already links `libamd_common.a` and `libaddrlib.a` and builds a gfx1013
  `radeon_info`. A tool can call the same `ac_compute_surface()` as RADV. It also needs the
  board's address configuration (`docker/mesa/gfx1013_device.inc`, the drm-shim's source).

### The shader side (level 1, checked today)

- `textureLod()` already works (step 4b). **Implicit-LOD `texture()` in a pixel shader already
  compiles**: today's `ariel_shaderc` gives `s_wqm_b64 exec` + `image_sample` (no `_l`) for
  `tri_tex.frag` with `texture()`. It has not been compared with RADV (`radv_cmp.py`) or run on
  the board.
- The sampler already has `mip` (nearest / linear between levels) and `min_lod` / `max_lod`
  (`ariel_sampler_info`).

### PS5 side (level 2, public descriptions of GNM; not verified)

- Textures ship as **pre-tiled asset files** (GNF on the PS4). Sony's offline tools tile them,
  and the game copies the bytes into its own memory and points a `Gnm::Texture` at them. No tiling
  happens at runtime for shipped art.
- `Gnm::Texture::initAs2d(width, height, numMipLevels, dataFormat, tileMode, ...)` builds the
  descriptor. `Texture::setMipLevelRange(base, last)` narrows the levels. The `GpuAddress` library
  (`computeTextureSurfaceOffsetAndSize()`, `tileSurface()`) gives level offsets and tiles data
  generated at runtime on the CPU.
- On the PS5 (AGC), the names Kyty's tables carry are `k8_8_8_8UNorm` and `kLinear` (level 3).

## Options

### 1. Where tiled texture data comes from

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Offline, pre-tiled, as the PS5's assets.** A tool, `tools/texc` (links Mesa's addrlib as `shaderc` links ACO), turns linear levels into a texture blob, `.atx`: a header (format, width, height, levels, `SW_MODE`, alignment, size, each level's offset and size) and the data in the hardware layout. The SDK loads the header and checks it (as it loads `.asb`); the game copies the data to an aligned heap address and builds the descriptor | The PS5 model (art tiled by tools, the runtime only points at it). The layout is addrlib's, the code RADV uses, with no tiling code in the SDK. The SDK runtime stays C with no C++ dependency | Data made at runtime (a font atlas rasterized on the console) cannot be tiled: it stays linear (allowed) until option B or C exists |
| B | **Runtime CPU tiler in the SDK** (`GpuAddress::tileSurface`): either link addrlib (C++) into the SDK, or port the gfx10 swizzle equations to C | Covers runtime data | Linking addrlib puts a large C++ library in every title. A port is new code that must be proven equal to addrlib for each mode, format and level (possible, but it is the "invented layout" risk) |
| C | **GPU tiling.** Upload linear, then copy into the tiled image with a compute shader (image store) | The texture unit itself writes the layout, so nothing to get wrong on the CPU | Needs storage images in shaderc (refused today). It is a runtime pass, where the PS5 ships tiled art |

### 2. Which swizzle mode a texture gets

| | Rule | Note |
|---|---|---|
| **A** (recommended) | **addrlib's preferred mode, asked as RADV asks** (`SAMPLED \| TRANSFER_DST`, no metadata). The mode goes into the blob; the SDK accepts the modes the tool can write (today 22, 26, 27) and the matching alignment (4096 / 65536) | The descriptor equals RADV's for the same image, so `desc_test` compares bit for bit |
| B | One fixed mode (`SW_64KB_R_X`) for every texture | Simpler, but small textures take 64 KB each, and RADV's descriptor differs for them |

**Tile swizzle: 0** in both. RADV's value comes from a counter, so it is not a property of the
image. Every comparison against RADV then has exactly one expected difference: word 0's low bits
where RADV's counter gave a non-zero value. Alternatively, the reference images are made with the
host-transfer usage, where RADV's own value is 0 (`use_tile_swizzle()`), and they compare with no
difference. Step 1 uses the second way.

### 3. The API

| | Shape | Note |
|---|---|---|
| **A** (recommended) | **Widen `ariel_image_info`** with `levels` and `sw_mode`. 0 means today's meaning (one level, linear), so existing callers are unchanged. `ariel_desc_image()` builds the GNM `initAs2d` equivalent. `ariel_desc_image_set_level_range()` (= `setMipLevelRange`) rewrites `BASE_LEVEL` / `LAST_LEVEL`. `ariel_texture_blob_parse()` checks a `.atx` and fills an `ariel_image_info` (except `va`) | One descriptor call, as GNM. A linear chain's level offsets are computed in the SDK by the rule above (smallest first, pitch aligned to 256), checked against RADV for every case, because a game writes those levels itself |
| B | A separate `ariel_desc_texture()` for tiled and mipped images | Two calls for one hardware object; GNM has one |

## What A + A + A mean concretely

```c
/* desc.h */
enum ariel_tex_format {
	...                             /* 1..4 unchanged */
	ARIEL_TEX_R8_UNORM = 5,         /* GFX10_FORMAT_8_UNORM 1, swizzle (X, 0, 0, 1) as RADV */
	ARIEL_TEX_R8G8_UNORM = 6,       /* GFX10_FORMAT_8_8_UNORM 14, swizzle (X, Y, 0, 1) as RADV */
};
/* SW_MODE values (addrlib AddrSwizzleMode); only these are accepted */
#define ARIEL_SW_LINEAR      0u
#define ARIEL_SW_4KB_D_X     22u      /* alignment 4096 */
#define ARIEL_SW_64KB_D_X    26u      /* alignment 65536 (block-compressed later) */
#define ARIEL_SW_64KB_R_X    27u      /* alignment 65536 */
#define ARIEL_TEX_MAX_LEVELS 15u      /* LAST_LEVEL [19:16]; 16384 needs 15 */

struct ariel_image_info {
	uint64_t va;                    /* aligned: 256 linear, 4096 / 65536 tiled */
	uint32_t width, height;
	uint32_t format;
	uint32_t levels;                /* 0 or 1: one level (as today); up to the full chain */
	uint32_t sw_mode;               /* 0: linear (as today); else from a .atx header */
	uint64_t size_bytes;            /* tiled: the .atx's size (checked); linear: 0 = computed */
};
struct ariel_image_desc {
	uint32_t dw[8];
	uint32_t width, height, levels, sw_mode;
	uint32_t pitch_bytes;           /* linear: level 0's pitch (as today); tiled: 0 */
	uint64_t size_bytes;            /* the whole chain */
	uint64_t level_offset[ARIEL_TEX_MAX_LEVELS]; /* linear only (where the game writes level L) */
	uint32_t level_pitch_bytes[ARIEL_TEX_MAX_LEVELS];
};
int ariel_desc_image(struct ariel_image_desc *d, const struct ariel_image_info *info, char *err, size_t errsz);
/* GNM Texture::setMipLevelRange: BASE_LEVEL / LAST_LEVEL, base <= last < levels */
int ariel_desc_image_set_level_range(struct ariel_image_desc *d, unsigned base, unsigned last);

/* texture.h (new): the .atx header, checked as .asb is */
int ariel_texture_blob_parse(const void *blob, size_t bytes, struct ariel_image_info *info,
                             const void **data, char *err, size_t errsz);
```

- Refused: a tiled `sw_mode` without `size_bytes`, an address not aligned for the mode, more
  levels than the chain has (`floor(log2(max(w, h))) + 1`), an unknown mode or format.
- `.atx` v1: magic, version, format, width, height, levels, `SW_MODE`, alignment, size, the
  per-level offsets and sizes (for tools and tests; the hardware needs none of them), then the
  data. Tile swizzle 0 is part of the format.

## `tools/texc`

- Input: raw linear levels (or level 0 plus `--mips box`, a 2x2 box filter, deterministic,
  documented; it is content, not hardware). Formats: RGBA8, BGRA8, sRGB RGBA8, R8, R8G8.
- `ac_compute_surface()` with RADV's flags for a sampled image (the `radv_image.c` path for
  `SAMPLED | TRANSFER_DST`, no DCC) and the board's address configuration. Then each element is
  placed with `ac_surface_addr_from_coord()`, the slow exact path. `CopyMemToSurface` is not used,
  because of the GFX10 caveat above.
- Refusals with a reason, as `shaderc` and `asb_pack.py`, with a test for each.

## CPU tests (before the board)

- `desc_test`: the SDK's descriptors = RADV's bit for bit. Cases: linear chains (RGBA8 / R8 /
  R8G8, the sizes of the probe), tiled single levels and chains in modes 22 and 27, level ranges.
  Also the linear chains' level offsets and pitches = RADV's `vkGetImageSubresourceLayout`.
  Controls, each must be seen: `LAST_LEVEL` off by one, `MAX_MIP` 0, the wrong `SW_MODE`, R8's
  swizzle as RGBA's.
- **The tiled bytes against a second path**: `radv_desc_ref` gains a mode that tiles a known
  pattern through `vkCopyMemoryToImageEXT` (`RADV_EXPERIMENTAL=hic`, host-transfer usage, tile
  swizzle 0) and dumps the image memory. `texc`'s output must be equal byte for byte. A
  difference is investigated, not resolved in either's favor: the board decides. Control: a
  pattern with two texels swapped.
- shaderc: `radv_cmp.py` for an implicit-LOD pixel shader (`texture()`), code = RADV's.

## Board tests (`tests/plans/graphics.tests`, gfx-ok, no screen)

Every level carries a different per-texel hash pattern, so a wrong level, a wrong layout or a
wrong offset changes the pixels.

1. **Explicit level, exact.** A screen-aligned quad samples `textureLod(uv, L)` with nearest
   filtering at level L's texel centers (a scissored target of level L's size). The expected
   image is level L's texels, **bit for bit**. One case per (format, layout, level), for the
   linear chain, the 64 KB R_X chain and the 4 KB D_X chain, in RGBA8, R8 and R8G8. Controls:
   the descriptor with `SW_MODE` 0 on tiled data (pixels scrambled), `LAST_LEVEL` = L - 1 (the
   sampler clamps to L - 1: the pixels are that level's), the level range starting above L.
2. **Implicit LOD, exact where it is derivable.** A quad whose screen-space derivative is exactly
   2^k texels per pixel in x and y (texture size = 2^k x target size, uv spans [0, 1]). The LOD
   is then exactly k, and with mip filtering NEAREST the texture unit reads level k at its texel
   centers: the expected image is level k bit for bit. A non-power-of-two derivative (between
   levels) is not judged per pixel: it is reported, and the level histogram is recorded.
   Control: `max_lod` = k - 1 (the image is level k - 1's, sampled at 2x2 texel steps).
3. **The font atlas shape.** An R8 texture blended over a colored target (blending step), as the
   launcher will draw text. The model is the blend arithmetic of `blend_ref.h` with the R8 value
   as alpha. Tolerance: the one `blend_ref.h` already derived.

What is not judged: trilinear filtering and anisotropy (the texture unit's weights are not
specified to the bit; a later step can record them as observed), block-compressed formats, arrays,
cube maps, 3D textures, DCC.

## Order (each step committed with its documents)

1. `radv_desc_ref --tiled / --linmip` versioned, plus the `desc.h` change and `desc_test` (CPU).
2. `texc` + `.atx` + `ariel_texture_blob_parse()` + the byte check against host image copy (CPU).
3. shaderc's implicit LOD against RADV (CPU).
4. Board tests 1 and 2, then 3 (gfx-ok).
5. `docs/PS5-ALIGNMENT.md`: the rows for `initAs2d`, `setMipLevelRange`, the GNF-like asset
   path, and the linear-chain agreement with Kyty.

## To decide

1. Where tiled data comes from: **A** (`tools/texc` writes pre-tiled `.atx` blobs, as the PS5's
   assets; runtime-made data stays linear for now)?
2. Swizzle mode: **A** (addrlib's preferred mode, as RADV asks; tile swizzle 0)?
3. API: **A** (`levels` and `sw_mode` in `ariel_image_info`, `ariel_desc_image_set_level_range()`,
   `ariel_texture_blob_parse()`)?
4. Formats in this step: **R8_UNORM and R8G8_UNORM**, with block-compressed formats (BC1-BC7, what
   shipped art uses) as the next proposal?
5. Implicit-LOD check only where the LOD is exactly derivable (power-of-two derivatives), the rest
   recorded, not judged?
