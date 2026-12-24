# radv_desc_ref: RADV's descriptors on gfx1013

Gets the exact descriptor bytes RADV writes, offline, on the gfx1013 drm-shim
(`docker/mesa/`, device info dumped from the BC-250), and keeps them as the reference for the
SDK's encoders (`sdk/include/ariel/desc.h`, checked by `tests/graphics/desc_test`). Same idea as
`tools/radv_draw_ref` for the draw state: the reference is a driver the desktop runs, not only
values read from source.

```sh
# inside ariel-mesa:26.2.6-f44, working directory tools/radv_desc_ref
make            # build
make update     # write tests/graphics/desc_ref/radv_desc*.txt (versioned)
```

How: `VK_EXT_descriptor_buffer`. `vkGetDescriptorEXT` returns what RADV puts in descriptor
memory for a buffer address, an image view or a sampler (`radv_write_buffer_descriptor()`,
the image view's descriptor, `radv_make_sampler_descriptor()`).

What it records:

| Kind | Cases |
|---|---|
| storage / uniform buffer | ranges 4, 6, 64, 1000, 4096, 1 MiB at two addresses (16 B each) |
| sampled image | 2D, linear, 1 level, 1 layer; R8G8B8A8_UNORM, B8G8R8A8_UNORM, R8G8B8A8_SRGB, R32_SFLOAT; 256x256, 1000x600, 1x1, 4096x2 (64 B each: T# + a zero FMASK half) |
| sampler | 5 combinations of nearest / linear, mip nearest / linear, repeat / mirror / edge / border, max LOD 0 / 4.5 / none |

`--depth` (Phase 3 step 4c, `make update` writes `tests/graphics/desc_ref/radv_desc_depth.txt` with
`RADV_DEBUG=nohiz`): the sampled-image descriptor of an OPTIMAL `D32_SFLOAT` / `D16_UNORM` image
(usage depth attachment + sampled, view aspect DEPTH) at 2560x1080, 1000x600 and 1x1, with the
image's size and alignment. Without HTILE it equals the linear `R32_SFLOAT` descriptor except
`SW_MODE` 24 (`64KB_Z_X`); D16 has `FORMAT` 16_UNORM.

`--tex` (`sdk/PROPOSAL-mips-tiling.md` step 1, `make update` writes
`tests/graphics/desc_ref/radv_desc_tex.txt` with `RADV_EXPERIMENTAL=hic`): 2D sampled images with mip
chains, in the SDK's six formats (the four above, `R8_UNORM`, `R8G8_UNORM`), nine chains
(256x256 with 9 and 1 levels, 1000x600 / 10, 2560x1080 / 1, 64x64 / 7, 16x16 / 5, 1x1 / 1,
4096x2 / 13, 300x7 / 4), three kinds: `linear` (with each level's offset and row pitch),
`tiled` (OPTIMAL, usage sampled + transfer dst + host transfer: RADV's tile swizzle is then 0,
`ac_surface.c` `use_tile_swizzle()`) and `plain` (the same without host transfer: RADV's tile
swizzle may appear in word 0). Each image three times: the whole chain, its last level alone, and
levels 1..2. Host image copy is experimental on GFX10 (`radv_host_image_copy_enabled()`); here
it only changes the tile swizzle. RADV's modes: `SW_64KB_R_X` (27) for 256x256 and up, 1000x600
and 2560x1080; `SW_4KB_D_X` (22) for 64x64 and below, 4096x2 and 300x7; linear (0) for 1x1; in
every format.

`--hic` (`sdk/PROPOSAL-mips-tiling.md` step 2, written by `make -C tools/texc update` to
`tests/graphics/desc_ref/radv_hic_tex.txt`, with `RADV_EXPERIMENTAL=hic`): the bytes of RADV's host image
copy. The tiled images of `--tex` in the five formats `tools/texc` writes are bound to zeroed
host-visible memory, every level gets the known pattern of `tools/texc/tex_pattern.h` through
`vkCopyMemoryToImageEXT` (addrlib `CopyMemToSurface`), and one line per image gives `SW_MODE`
(read back from the descriptor), size, alignment and the CRC-32 of the image's bytes.
`ARIEL_HIC_DUMP=<dir>` also writes each image's bytes there. It is the second path `texc` is
compared with (`tools/texc/README.md`).

Image VAs are read through a buffer aliasing the image's memory; `pitch` is
`VkSubresourceLayout.rowPitch`. VAs on the drm-shim are canonical (sign-extended from bit 47);
descriptors hold 48 bits.

`make update` is reproducible: two runs give byte-identical files (checked 2026-11-04;
`radv_desc_tex.txt` 2026-11-05).
