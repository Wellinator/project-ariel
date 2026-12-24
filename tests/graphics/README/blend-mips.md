# Phase 3 after the tag: blending, mip levels and tiled textures

Part of the Phase 3 record: [index](../README.md).

## Blending (after NGG; `sdk/PROPOSAL-blend.md`, approved 2026-11-05)

GNM's three pieces: a blend control object per target slot (`ariel_blend_control`: the equation
as the game gives it, in `CB_BLENDn_CONTROL`), the blend color and the render target mask, each
its own call and its own `SET_CONTEXT_REG`, the forms PS5 command buffers were seen to write.

**The board probe that shaped it** (`blend_probe.c`, `tests/plans/graphics-blendprobe.tests`, runs
`20261105-150727` / `-151918-phase3-blendprobe`; `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "Blending"):
`SX_MRT0_BLEND_OPT` is read on this board although RB+ is not allowed. With RADV's "blending off"
value (0x06000600, what the SDK's default state wrote) a blend enabled in the CB does not happen;
with 0 (the clear state, radeonsi's value here) the image is RADV's word's, bit for bit. PS5
command buffers do not write the register, so **the default state now writes 0 to all eight
`SX_MRTn_BLEND_OPT`**, and the blend object carries no SX word. MIN / MAX apply the factors on
this hardware, so nothing is rewritten: a game gives ONE, ONE for the usual MIN / MAX.

**CPU (2026-11-05, `draw_ib_test` section 10, `make check`: 444 checks).** RADV references
`radv_ref/blend_*` (`make -C tools/radv_draw_ref blend`: the NGG passthrough triangle with seven
blend presets, three write masks and the B8G8R8A8 target).

| Check | Result |
|---|---|
| The object | init = 0; the PS5's default word 0x20010001 expressible; the alpha equation in the word only with separate alpha, in either call order; 40 bad factors (dual source, `BOTH_*`, out of range) and 2 bad functions refused with the object unchanged; control: the 75 listed pairs accepted |
| The packets | `CB_BLENDn_CONTROL` 0xC0016900 at 0x1E0 + slot, the blend color 0xC0046900 at 0x105 (four floats), `CB_TARGET_MASK` 0xC0016900 at 0x08E: the dwords Kyty reads from PS5 command buffers; slot 8 refused |
| 12 draws against RADV | `alpha`, `premul`, `add`, `minmax` (ONE, ONE), `const`, `srcsat`, `alpha` + mask 0x7, `alpha` into B8G8R8A8, `alpha` on the default NGG blob: **0 unexpected**, `CB_BLEND0_CONTROL` = RADV's word and the hand value. `revsub`: 1 expected (RADV's operand commute, both words exact). Mask 0x3: RADV's linked PS reads two arguments less. Mask 0: 4 expected (RADV also disables the CB and the PS's export; exact values) |
| Every comparison of the test (all sections) | the eight `SX_MRTn_BLEND_OPT` must be written 0 by the SDK; where RADV's value differs, one expected difference each (8 per draw: the earlier sections' "30 expected" are 38 now) |
| 16 controls, each seen | a factor, the function, `SEPARATE_ALPHA_BLEND`, `ENABLE`, the blend color changed or not written, the control in slot 1 or missing, the mask in slot 1's bits, `SX_MRT0` at RADV's 0x06000600 and at RADV's own blend word (equal to RADV, still refused), `SX_MRT5` at 0x06000600, the three cases with their own lists compared without them, and the plain triangle with `SX_MRT0` at RADV's value |

Not judged on the CPU: what the hardware computes.

**The board test (2026-11-05; run `20261105-163749-phase3`, below).** `tri_blend_test.c`: the step 1 triangle with a
constant color over two backgrounds, blended through the SDK's calls, per pixel against
`blend_ref.h` (the probe's model plus the constant factors and the mask: MIN / MAX of the weighted
terms, clamp, round to nearest). Tolerance per channel: 0 where the expected value is exact in
UNORM8 or the channel is masked, 1 LSB where it was rounded (the CB's blend precision is not
documented; the probe's one rounded case matched exactly); the histogram is printed.

- `--self-test` (`make check`): the model gives the eight pixels the board drew in the probe
  (straight alpha, ONE / ONE, MAX with ZERO / ZERO, blending off, two backgrounds each), three
  results written out by hand (the constant factors, the mask, premultiplied with the clamp), the
  eight presets' words; controls: swapped factors give another pixel, a rounding tie is flagged,
  factor 15 is refused.
- 27 cases in `tests/plans/graphics.tests` (137 in all). Five controls first, each judged against the
  model of the PLANTED state (the image must be wrong the way the model says): blending off, the
  factors swapped, `SX_MRT0_BLEND_OPT` written raw to RADV's 0x06000600 (the blend must not
  happen: the probe's finding as a standing check), the blend color missing, the mask not applied.
  Then: no blend control, the PS5's default word 0x20010001 (must draw as blending off), straight
  alpha (R8G8B8A8, B8G8R8A8, 1000x600, source alpha 1 and 0 with tolerance 0), premultiplied,
  additive (exact, and saturating), the constant color (both formats), MAX / MIN with ONE / ONE,
  MAX with ONE / ZERO (the factors apply: the source, not max(src, dst)), masks 0x7, 0 and 0x5,
  the legacy and RADV-configuration vertex shaders, and three A/B by `[hash]`.
- `tools/plan_blend_ref.py` (`make check`) runs every `tri_blend_test` command of the plan with
  `--ref-only`: 35 commands, none with a rounding tie, every control predicted visible by more
  than the tolerances; its own controls (a tie, a control that cannot be seen) are refused.
- **Killed pixels (`--kill`, 2026-11-15, run `20261115-135855-phase3`).** For title H's missing
  interface (`docs/BOARD-FACTS/community-and-milestones.md`): `tests/graphics/kill/` holds two hand-written pixel shaders
  (`llvm-mc`, wave64, one smooth input: `tri_uv_vs`'s barycentric weight a of vertex 0, the SDK
  loader's `PERSP_CENTER` rule) that kill a > 0.5 and export the color elsewhere.
  `tri_kill_null_fs` makes the null export LLVM and ACO make when no lane is left;
  `tri_kill_skip_fs` skips every export then, as H's shader does. `DB_SHADER_CONTROL` is written
  raw with `KILL_ENABLE` (test code, no SDK call). Judged: a > 0.5 inside the triangle = the
  background exactly, a < 0.5 = the blend, |a - 0.5| < 0.002 (about 1 px) not judged. Control:
  `tri_fs` under `--kill` must fail (exit 3). On the board: `kill-null` exact (85,701 killed,
  258,479 kept, 0 wrong), the control caught; **`tri_kill_skip_fs` hung the GPU on its first draw
  and froze the board**, so it is kept out of `tests/plans/graphics.tests` (the command is in a comment).
  `--ps-wave32` also writes `SPI_PS_IN_CONTROL` raw with `PS_W32_EN`, so the same code runs as
  wave32, title H's size (the SDK loads graphics shaders as wave64 only; the kill shaders mean the
  same in both). Plan: `kill-null-w32`, `kill-null-w32-h50` (both passed,
  `20261115-142748-phase3`); the wave32 skip froze the board too, so it runs only by hand, alone,
  with the author at the board.
- **The decision's condition** is judged with `tools/hash_cmp.py RUN_A RUN_B`: the `[hash]` lines
  of every case present in both runs must be equal. Against `20261105-133125-phase3` that is 33
  cases (`tri_test` and `cube_test`: the others print no hash and are judged per pixel). Tried on
  the captures: `133125` = `133051` in their 3 common cases; a copy with one CRC changed is seen.

**On the board (run `20261105-163749-phase3`, the whole plan, 137/137, no kernel message).**

- The 27 blending cases pass. In all 67 histograms every judged channel is exactly the model
  (0 off by 1 LSB, also where the tolerance allowed 1); each of the five controls drew the image
  of its planted state, `SX_MRT0_BLEND_OPT` at 0x06000600 included (the probe's finding as a
  standing check).
- **The decision's condition is met**: `tools/hash_cmp.py captures/20261105-133125-phase3
  captures/20261105-163749-phase3`: 33 cases with `[hash]` lines in both, 33 equal, 0 different.
  SX at 0 changes no image without blending; the other 104 cases pass per pixel. Option A stands,
  option B is not needed.

## Mip levels and tiled textures (`sdk/PROPOSAL-mips-tiling.md`, approved 2026-11-05)

### Step 1: the descriptors (2026-11-05, CPU)

`ariel_image_info` gains `levels`, `sw_mode` and `size_bytes` (0 keeps the old meaning: one
level, linear), with `ARIEL_TEX_R8_UNORM` / `R8G8_UNORM`, `ariel_desc_image_set_level_range()`
(GNM `setMipLevelRange`) and `ariel_tex_sw_align()`. The SDK does not tile: a tiled image's mode
and size will come from its `.atx` (step 2). A linear chain's layout is computed in the SDK, by
addrlib's rule (`Gfx10Lib::HwlComputeSurfaceInfoLinear()`: smallest level first, each level's
pitch aligned to 256 bytes, level sizes rounded **up**, `GetMipSize()`), and exposed per level
(`level_offset[]`, `level_pitch_bytes[]`) for the game to write.

Reference: `tools/radv_desc_ref --tex` (`tests/graphics/desc_ref/radv_desc_tex.txt`, reproducible): six
formats, nine chains, three views each, linear / tiled with the host-transfer usage (RADV's tile
swizzle 0) / tiled without it.

| Check (`desc_test`, `make check`) | Result |
|---|---|
| Linear chains (126 descriptors, views included) | = RADV's bit for bit; size and alignment 256 = RADV's |
| Linear level offsets and row pitches | 306 of 306 = RADV's `vkGetImageSubresourceLayout` |
| Tiled chains (126), the mode as RADV chose it | = RADV's bit for bit; `ariel_tex_sw_align()` = RADV's alignment |
| Tiled without host transfer (126) | equal except RADV's tile swizzle in word 0 below the alignment (non-zero in 33) |
| RADV's modes | 27 `SW_64KB_R_X` (256x256 and up), 22 `SW_4KB_D_X` (64x64 and below, 4096x2, 300x7), 0 for 1x1, every format the same |
| Controls, each seen | LAST_LEVEL / MAX_MIP one less (72 of 72), MAX_MIP 0 (72), another mode (48 of 48), R8 with RGBA's swizzle (18), floor level sizes (another chain size in 12 of 36: the non-power-of-two chains) |
| Refusals | tiled without size, a 64 KB mode at a 4 KiB-aligned address, mode 11, 10 levels for 256x256, a linear size that disagrees, level ranges 0..9 and 3..2 |

The old references and checks are unchanged (`radv_desc.txt`, `radv_desc_depth.txt` byte for
byte). Not judged: what the texture unit does with these words (step 4, on the board).

### Step 2: `tools/texc`, `.atx`, `ariel_texture_blob_parse()` (2026-11-05, CPU)

`tools/texc` lays a chain out with Mesa's addrlib, one `ac_surface_addr_from_coord()` call per
texel, on the board's device values and with the surface flags RADV gives a sampled image with host
transfer. It writes an `.atx` (`sdk/include/ariel/texture.h`): a 432-byte header with a CRC, the
level table, the data at byte 512. `ariel_texture_blob_parse()` checks it and fills an
`ariel_image_info`; the game copies the data to an aligned address. Detail and sources:
`tools/texc/README.md`.

| Check | Result |
|---|---|
| `make -C tools/texc test` (`ariel-mesa`): texc's mode, size, alignment = RADV's tiled lines; linear offsets and pitches = RADV's | 45 of 45, 45 of 45 |
| The bytes of the known pattern through texc = through RADV's host image copy (`radv_desc_ref --hic`), CRC-32 | 41 of 45; **R8G8 in `SW_64KB_R_X` differs** (4 chains, the same elements in another order): the board shows RADV's wrong (below) |
| Controls (two texels swapped, another mode), refusals, the `--in` / `--mips box` path | 80 controls seen, 20 refusals, by hand |
| The same tool and references on Mesa 26.2.4 (the board's) | identical |
| `texture_test` (`make check`): 7 fixtures in `tests/graphics/atx/` parsed; each placed at RADV's address gives RADV's descriptor; data CRC = RADV's host image copy (R8G8 in 27: still different; its RADV-bytes twin equal); the linear chain's texels where the SDK puts them | all, 73 checks |
| Board, `tests/plans/graphics-atxprobe.tests` (`tex_test --atx`, level 0, per pixel), run `20261105-173200-phase3-atxprobe` | texc's chains right in modes 22, 27 and linear, R8G8 in 27 included (0 of 145 161 pixels wrong); the same chain with RADV's host-image-copy bytes 72 390 wrong; controls seen |
| Parser refusals, each for its reason (a corruption with the header CRC re-made), controls: a header byte without a new CRC, a data byte flipped | 30 |
| Review C6 (2026-11-13): a blob cut to 480 bytes (header only) refused; it read past its end before. The SDK's other bounds in `sdk_bounds_test` (`make check`; `docs/REVIEW-2026-11-12/audits-c4-c6.md`, "C6, done") | 31 refusals; 20 bounds checks |

Found while implementing:

- **A level's texels are its logical size, rounded down** (`max(1, dim >> L)`, Vulkan's extent;
  addrlib asserts it in its non-block-compressed view). The rounded-up size of step 1 is the memory
  addrlib reserves: an odd chain's level can carry a padding row or column, left at 0. Which size
  the texture unit addresses stays a step 4 question.
- **The difference** above, and the board's answer. RADV keeps host image copy off on GFX10 for
  addrlib regressions, so neither path was an authority. `tests/plans/graphics-atxprobe.tests` gave the
  board the same R8G8 256x256 chain twice (`r8g8_256x256_1.atx`, texc; `_radvhic.atx`, RADV's
  bytes, same header), sampled by `tex_test --atx` per pixel: **texc's right, RADV's wrong** (run
  `20261105-173200-phase3-atxprobe`). The same plan sampled level 0 of chains in modes 22, 27 and
  linear, with controls (`SW_MODE` 0 on tiled data, the complement texture, a LINEAR sampler). The
  cases with texc's bytes are now in `tests/plans/graphics.tests` (8 cases, 145 in all).

### Step 3: the implicit LOD in the pixel shader (2026-11-05, CPU)

`tri_tex_mip.frag` = `tri_tex.frag` with `texture()`: the level comes from the uv's derivatives.
`make radv-cmp` (`tools/shaderc/README.md`, "Implicit LOD"): the pixel shader equals RADV's in
order, 24 instructions, `s_wqm_b64` (whole quads for the derivatives) and `image_sample`; the
control against `textureLod(..., 0)` differs in exactly those instructions. The blob is
`aco/tri_tex_mip_fs.{bin,json}`, packed into `tri_tex_mip_fs.asb` by `make`; step 4 runs it.

### Step 4: levels and the implicit LOD on the board (2026-11-05, tests 1 and 2)

`tex_test --atx` gained `--level L` (level L read through the sampler's `MIN_LOD = MAX_LOD = L`, or
`--via range`: the descriptor's level range L..last, `ariel_desc_image_set_level_range()`) and
`--implicit` (`tri_tex_mip_fs.asb`, level 0 = 2^k x the target, so the LOD is exactly k). Every
pixel inside the scissor is judged bit-exact against level L's (or k's) pattern texels. Two new
fixtures: R8G8 250x150 / 8 in `SW_4KB_D_X` and R8 250x150 / 8 linear, odd (level 2 is 62x37,
addrlib reserves 63x38). `radv_desc_ref` gained the 250x150 chain in a second pass, so the old
reference lines are unchanged (432 lines now, 50 host-image-copy chains, `texc` = RADV in all but
the 4 known ones).

| Run | Result |
|---|---|
| `20261105-173608-phase3`: the whole plan with the 8 `atx-*` cases (code of the 2026-11-05 commit plus uncommitted step 4 sources not used by the plan) | 145/145, no kernel message; the 81 cases with `[hash]` lines equal to `20261105-163749-phase3` |
| `20261105-174523-phase3`, `-Only` the 38 `lvl-*` / `lod-*` cases (the tree of this commit) | 38/38, no kernel message |

- **Explicit level, test 1** (26 cases): levels 0-5 of the odd chains in mode 22 and linear,
  levels 1, 3, 5, 6 of R8 256x256 in `SW_64KB_R_X` (5 and 6 inside the mip tail), levels 1, 2, 4 of
  RGBA8 64x64 in 22; both ways (LOD clamp, level range) where both ran: all bit-exact.
  **The texture unit addresses a level at its rounded-down size**: level 2 of 250x150 (62x37) is
  right in every pixel in both layouts, which the rounded-up size (63x38) would have moved.
  Controls: `LAST_LEVEL` = L - 1 (every inside pixel wrong), `SW_MODE` 0.
- **Implicit LOD, test 2** (12 cases): R8 256x256 at k = 0..5, RGBA8 64x64 at k = 1..3: every pixel =
  level k's texel. Controls: `LAST_LEVEL` = k - 1 (2021 of 2025 wrong) and the `textureLod(uv, 0)`
  shader (2022 of 2025 wrong; the few right pixels are texels equal by chance in an 8-bit pattern).
- Not done: a non-power-of-two derivative (recorded, not judged, by the proposal).
- `tex_test --atx FILE`: the texture is a `.atx` through the SDK's loader; the expected pixel is
  level 0's pattern texel as the format returns it (R8: (r, 0, 0, 255); R8G8: (r, g, 0, 255)),
  bit-exact by the existing argument. `--control sw0` clears `SW_MODE` in the descriptor.

### MIMG opcode 0xa0 probe (2026-12-10; run 2026-12-11: 0xa0 runs as image_sample, all 3 cases pass)

A PS5 title's pixel shaders use MIMG opcode 0xa0 (image_sample, 0x20, with op bit 7 = word 0 bit 0,
LLVM `SIInstrFormats.td` `MIMGe_gfx10`), which LLVM, ACO and AMD's RDNA ISA XML do not define;
third-party readings (level 3, unverified) are in the plan's header. `tex_test --mimg-patch a0`
patches every image_sample of the loaded pixel shader's code in the heap (after the loader's CRC
check, walked instruction by instruction with `ariel_gfx10_insn_dwords()`'s length rules) and
prints each patched dword. `--control mimg-dmask1` patches the same word to DMASK 0x1 (legal, only R
written): exit 0 = the checks saw the wrong pixels, proving the heap patch reaches the GPU. Both on
the `lod-r8-256-k0` draw (`tri_tex_mip_fs.asb`, one image_sample). Plan
`tests/plans/graphics-mimga0.tests` (`#!attended`: the draw may freeze the board); exit meanings
are in its header.

S# word 3 (2026-12-11, not run yet): the title's shader ORs a per-quad mask (`s_quadmask_b64` << 12)
into the sampler's word 3 right before its 0xa0 sample, bits gfx10 leaves undefined (only
BORDER_COLOR_PTR [11:0] and BORDER_COLOR_TYPE [31:30], Mesa `gfx10-rsrc.json`).
`tex_test --samp-w3-or HEX` ORs HEX (bits 12-29 only) into the S# it builds, prints the word
before and after, and reads it back from each table in the heap. Rows `mimg-0x20-sw3` and
`mimg-a0-sw3` (0x0ffff000): a hang only with 0xa0 points at its "adjust" reading of word 3; a hang
with 0x20 too at the undefined bits alone; exact pixels in both clear only this form (all-ones
mask, DMASK 0xf, R8, the test's descriptors), not the title's (a per-quad mask, DMASK 0x8).

### Step 4, test 3: the font atlas shape (2026-11-05)

`tri_tex_alpha.frag`: the color from the argument block (push constants after the resource table:
the table at argument 0, the color at 8), alpha = the texture's red channel at level 0. `make
radv-cmp`: 17 instructions, equal to RADV's in order; the VS in every configuration as `tri_tex`.
The blob (`aco/tri_tex_alpha_fs`, `make update` changed no other output) exports
`v_cvt_pkrtz_f16_f32(b, tex.r)`: the alpha reaches the CB as FP16 **rounded toward zero**.

`tex_test --atx --blend` (an R8 `.atx`): the target is filled with one of `tri_blend_test`'s two
backgrounds per iteration, straight alpha is bound through the SDK (`tri_blend_test`'s "alpha",
`CB_BLEND0_CONTROL` 0x65010504), and every pixel inside the scissor is judged against
`blend_ref.h` with the source (color, a(b)), a(b) = b / 255 in FP32 then FP16 rounded toward zero.
Tolerance: `blend_ref.h`'s, 0 on channels exact in UNORM8, 1 LSB on rounded ones. The pattern has
every coverage value 0..255. `--ref-only` (in `make check`): hand arithmetic for b = 0, 128, 255,
a(b) for four values, each control visible (254 / 256 and 251 / 256 coverage values against
blending off). Controls: `blend-off` (no blend control bound) and `other-table` (the complement
texture): every inside pixel must be the planted state's model.

| Run | Result |
|---|---|
| `20261105-180233-phase3`, `-Only` the 7 `atlas-*` cases | 7/7: both controls seen (every pixel = the planted state's model), linear and `SW_64KB_R_X` chains, level 3 through the LOD clamp, white, 10 iterations |
| `20261105-180452-phase3`, the whole plan (190 cases) | 190/190, no kernel message; 81 of 81 `[hash]` CRCs = `20261105-173608-phase3` |

- **White text (1, 1, 1) is bit-exact** in every channel over both backgrounds: 0 pixels off
  the model in 290 322.
- **The CB sees the FP16 alpha, not b / 255**: where the two models round differently (12 548
  and 8022 pixels per iteration with color 1, 0, 0.75; 17 456 and 7782 with white), R, G and A
  equal the FP16 model in every pixel.
- **With color 0.75 the B channel is off by 1 LSB** in 590 of 145 161 pixels (background 0,
  always -1) and 1746 (background 1, always +1); R, G and A exact. Inside the tolerance. Not a
  plain FP16 rounding of the product `0.75 * a` (to nearest it predicts +1 in 5400 pixels on
  background 0 and -1 / +1 in 534 / 3644 on background 1; toward zero -1 in 6063 and 3198): the CB's internal blend precision stays unmodelled
  (open, `docs/BOARD-FACTS.md`). Colors of 0 and 1 are exact.
