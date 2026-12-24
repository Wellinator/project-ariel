# texc: textures in the hardware's layout, offline

`texc` writes `.atx` texture blobs (`sdk/include/ariel/texture.h`): a checked header and the whole
mip chain exactly as the texture unit reads it from the image's base address. It is step 2 of
`sdk/PROPOSAL-mips-tiling.md` (approved 2026-11-05, option 1A). It follows the PS5 model, where
offline tools tile the art and the runtime only points at it. The SDK never tiles: it checks the
header (`ariel_texture_blob_parse()`), the game copies the data to an aligned address, and
`ariel_desc_image()` builds the descriptor.

```sh
# inside ariel-mesa:26.2.6-f44, working directory tools/texc
make            # build (links Mesa's libamd_common.a / libaddrlib.a, as tools/shaderc links ACO)
make test       # the checks below
make update     # rewrite tests/graphics/desc_ref/radv_hic_tex.txt and the fixtures in tests/graphics/atx/
texc --format R8_UNORM --size 256x256 --levels full --in font.raw --mips box --out font.atx
```

## How the layout is made

| Step | Source (Mesa 26.2.6) |
|---|---|
| The device: every `radeon_info` field `ac_surface.c` reads, with the board's values | RADV's `RADV_DEBUG=info` on the gfx1013 drm-shim (built from the board's `amdgpu_dump_states`); `GB_ADDR_CONFIG` 0x00100044 is the dump's register 0x263e (`texc.c` `board_info()`) |
| The surface: `ac_compute_surface()` with the flags RADV gives a sampled image with host transfer (mode 2D, `DISABLE_DCC`, `NO_FMASK`, `HOST_TRANSFER`, `NO_HTILE`, modifier invalid) | `radv_image.c` `radv_get_surface_flags()`, `radv_surface_init()`, `radv_get_ac_surf_info()` |
| The swizzle mode: addrlib's preferred one, tile swizzle 0 | `ac_surface.c` `gfx9_compute_surface()`; `use_tile_swizzle()` (0 with host transfer) |
| Every element: `ac_surface_addr_from_coord()`, one call per texel | addrlib `Addr2ComputeSurfaceAddrFromCoord()` |
| `--linear`: RADV's LINEAR tiling (`LINEAR_ALIGNED`, no host transfer) | `radv_choose_tiling()` |

Not used: `ac_surface_copy_mem_to_surface()` (addrlib `CopyMemToSurface`), what RADV's host image
copy uses. RADV keeps host image copy off on GFX10 because "the recent addrlib bump introduced few
regressions" (`radv_physical_device.c` `radv_host_image_copy_enabled()`). It serves as the second
path below, not as the authority.

Level sizes: a level's texels are its logical size, `max(1, dim >> L)` (rounded down, Vulkan's
extent; addrlib asserts it in `gfx10addrlib.cpp`). addrlib reserves `ShiftCeil` of it
(`GetMipSize()`), so a level of an odd-sized chain can have one padding row or column, which both
paths leave at 0. Which size the texture unit addresses is checked on the board in step 4.

The `.atx` level table: for each level, the byte range its texels occupy (tiled levels inside the
mip tail overlap) and, for a linear chain, the row pitch. The loader requires a linear chain's
table to equal the SDK's own layout (`desc.h` `[M-LIN]`).

## Checks (`make test`)

| Check | Result (2026-11-05) |
|---|---|
| RADV's side reproducible: `radv_desc_ref --hic` = `tests/graphics/desc_ref/radv_hic_tex.txt` | equal |
| Mode, size, alignment = RADV's `tiled` lines of `radv_desc_tex.txt` (5 formats x 10 chains) | 50 of 50 |
| Linear chains: size, alignment, every level's offset and pitch = RADV's `linear` lines | 50 of 50 |
| The bytes: the known pattern (`tex_pattern.h`) through texc = through RADV's host image copy, by CRC-32 | **46 of 50**; the other 4 differ, and the board shows RADV's wrong (below) |
| Controls: two texels swapped; another swizzle mode | seen in 45 of 45 and 45 of 45 cases |
| `--in` path: the pattern from a file = `--pattern`; `--mips box` = the means by hand | equal |
| Refusals, each with its reason | 20 |
| Fixtures `tests/graphics/atx/*.atx` reproducible | 9 of 9 |
| The same with Mesa 26.2.4, the board's (`ariel-mesa:26.2.4-f44`, `MESA=/opt/src/mesa-26.2.4`) | identical: texc's bytes, RADV's bytes, the 4 differences |
| `--detile` (2026-11-10, `detile_check.py`): a 384x256 image tiled by texc in `SW_64KB_R_X`, back to linear, the PNG decoded by zlib; both pixel formats; linear; the frame dump's size formula = addrlib's surface size at 3 sizes | 11 of 11; controls (`SW_64KB_D_X`, tiled read as linear, the other format, a truncated file) each fail |
| `--detile` 10-bit (2026-12-07, `detile_check.py`, title F's 0x8100000000000000): the same dwords read as 2:10:10:10, red in bits 20-29 (tiled) or 0-9 (linear, `0x8100000022000000`), each field to 8 bits rounded, equal to Python's conversion | 2 of 2; controls (the 10-bit frame read as 8-bit; a PQ format refused) each fail |
| `--detile --scale` (2026-12-03, `detile_check.py`): the same image to 96x64 (4 x 4 boxes) and 100x70 (uneven boxes) equals a box filter computed in Python from the known pixels | 2 of 2; controls (`--control-scale rows`: each box's first row only; a scale larger than the frame, refused) each fail |

## A flipped display buffer to a PNG (`--detile`)

`texc --detile FRAME.bin W H tiled|linear PITCH PIXEL_FORMAT OUT.png` takes the fields of a
`frames.txt` line written by `ARIEL_FRAME_DUMP` (`system/libs/videoout.c`) and writes an 8-bit
RGB PNG: a tiled buffer through `ac_surface_addr_from_coord()` with the surface forced to
`SW_64KB_R_X` (the plane's modifier), the two display formats by their red-low bit (alpha
dropped: the plane scans out X formats, XB24 / XR24 / XB30 / XR30); with bit 56 (the 10-bit variants, title F) each 10-bit
field becomes 8 bits, `(v * 255 + 511) / 1023`. `sh frames_png.sh DIR` does every frame of a dir.
`--scale OWxOH` after `OUT.png` writes the PNG downscaled by a box filter: output pixel (ox, oy)
is the rounded mean of the source pixels in `[ox*W/OW, (ox+1)*W/OW) x [oy*H/OH, (oy+1)*H/OH)`
(integer division, so every pixel falls in one box). It serves `ariel-run --pad-control`'s
`frame` (`tools/ariel.py frame`, 480x270 by default): a picture to navigate by, not to judge the
image (`sdk/PROPOSAL-scripted-input.md`, section 3). `--control-scale rows` is the check's control.
The tiled path rests on texc's own `SW_64KB_R_X` layout, which the board read right (below);
the first board frames (title B, `20261110-171405-system`) came out sharp, text legible.

## A dumped texture back to linear (`--detile-raw`)

`texc --detile-raw IN W H BPE OUT` reads a `W` x `H` surface of `BPE`-byte elements (1, 2, 4 or
8) in `SW_64KB_R_X`, as the board's GPU addresses it (the same addrlib surface as `--detile`,
the element size given), and writes it back as linear rows of `W * BPE` bytes. `IN` may be
longer than the surface (a whole allocation dumped with `ARIEL_SUBMIT_DUMP_VA`). First use
(2026-11-15, `20261115-111658-system`): title H's first font atlas, 2048 x 679 R8 in its
2 MiB allocation, read back equal to the bitmap at the end of its font file, every byte of
679 rows; read as stored (linear), the same memory matched 13% of the bytes (the control).

## Blocks that flicker in a burst (`frame_blocks`)

`frame_blocks DIR [THRESHOLD]` (`frame_blocks.c`, zlib only, built by `make` beside texc) reads
the PNGs of each burst of `ARIEL_FRAME_DUMP_BURST` (`frame-<s>s-<k>.png`, consecutive flips) and
prints numbers only. At 8x8 and 64x64 blocks, `d(i, j)` is the mean of `|frame i - frame j|` over
a block's pixels and channels; a block flickers at frame k+1 when `d(k, k+1)` and `d(k+1, k+2)`
are both `>= T` and `d(k, k+2) <= T / 4` (it went back). Flicker blocks of one frame join into
4-connected regions, printed largest first with place and size in pixels, after each pair's share
of changed blocks. T = 16 by default is a choice, not a derivation: a solid square of another
colour passes it by far, an 8-bit gradient moving one pixel per flip (a hard edge included) does
not. `frames_png.sh` runs it on any burst and writes `blocks.txt`. Checks
(`frame_blocks_check.py`, in `make test`): two squares drawn every other flip, 16 and 64 px, found
in place and size at both block sizes, and a PNG with Sub-filtered rows reads the same (6 checks);
the controls, the moving gradient alone and squares that turn on and stay, find nothing (2).

A -> B -> A also counts motion, so each burst ends with the **solid squares there for one flip
only** (title B's glitch: one colour, gone the flip before and after). An 8x8 block is solid when
every channel spans at most 6 over its pixels; it counts in frame k when it is solid there and
`d >= T` to frames k-1 and k+1. Such blocks join into 4-connected regions of one colour (means
within 6 per channel); a region with both sides `>= 32` px is a square, printed with place, size
and mean colour, with the count per middle frame. 6 comes from the squares measured by hand (one
colour +-3) and 32 px from their size (48 px, whose whole 8x8 blocks are 40 px); both are choices.
Checks: a 40 px square for one flip in place and colour, a 48 px one off the 8 px grid seen by its
whole 40 px of blocks, the per-frame count, the black 64 px square every other flip (5); controls:
the moving gradient, a solid square that comes and stays, a textured square for one flip (which
A -> B -> A does see) count no square (3).

## Where RADV's host image copy is wrong

**texc and RADV's host image copy disagree on `R8G8_UNORM` in `SW_64KB_R_X` (27)**, in all four
such chains (256x256 with 9 and 1 levels, 1000x600 with 10, 2560x1080 with 1). They agree on the
mode, the size and the alignment. The bytes are the same multiset of 2-byte elements, but about
half of them sit elsewhere, mostly moved by 256 bytes either way, in every 64 KiB block. Every other
case agrees byte for byte, including R8 and RGBA8 in the same mode and R8G8 in `SW_4KB_D_X`. The
two paths are two addrlib functions: the per-element address equation and `CopyMemToSurface`.

**The board decided for texc** (run `20261105-173200-phase3-atxprobe`, `tests/plans/graphics-atxprobe.tests`).
`tests/graphics/atx/` holds the 256x256 chain twice with one header: `r8g8_256x256_1.atx` (texc) and
`r8g8_256x256_1_radvhic.atx` (RADV's bytes, `atx_with_data.py`). Sampled per pixel by
`tests/graphics/tex_test --atx`, texc's gives 0 wrong pixels of 145 161 and RADV's 72 390. So RADV's host
image copy, which RADV keeps off on GFX10 for addrlib regressions, is wrong for this format and
mode on Mesa 26.2.6 and 26.2.4; the address equation texc uses is what the texture unit reads.
Only level 0 was judged on the board (step 4 judges the other levels). `texc_check.py` still
requires the four cases to differ (`OPEN`), so a Mesa update that changes either side is noticed.
