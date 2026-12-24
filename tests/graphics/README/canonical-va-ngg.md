# Phase 3 after the tag: canonical addresses and the NGG vertex stage

Part of the Phase 3 record: [index](../README.md).

## Canonical addresses (2026-11-05, `sdk/PROPOSAL-canonical-va.md`, option A, scope yes; CPU)

One rule wherever a descriptor or a target takes an address: the value the heap gave, canonical
(48 bits sign-extended to 64, `ariel_va_canonical()` in `ariel/heap.h`), encoded as its low 48
bits; any other value is refused ("address 0x... is not a canonical 48-bit GPU address").
Before, the descriptor encoders refused everything above 48 bits (a va32 heap's
`0xffff8000_xxxxxxxx` had to be masked by the caller) and the targets masked anything.

- Mesa 26.2.6, what RADV writes for an address (it masks, it does not check):
  buffers `S_008F04_BASE_ADDRESS_HI(va >> 32)`, 16 bits (`ac_descriptors.c:871`,
  `radv_cmd_buffer.c:7046`); images `va >> 8` and `S_008F14_BASE_ADDRESS_HI(va >> 40)`, 8 bits
  (`ac_descriptors.c:666-667`); color target `cb_color_base = va >> 8` (64-bit,
  `ac_descriptors.c:1477`), `CB_COLOR0_BASE` its low 32 bits and `CB_COLOR0_BASE_EXT` /
  `_CMASK_BASE_EXT` / `_FMASK_BASE_EXT` = `S_028E40_BASE_256B(cb_color_base >> 32)`, 8 bits
  (`radv_cmd_buffer.c:4781-4800`); depth target `db_depth_base = va >> 8`, `db_stencil_base`
  the same without a stencil plane (`ac_descriptors.c:1022-1023`), the four bases its low 32
  bits and the four `_BASE_HI` = `S_028068_BASE_HI(base >> 32)`, 8 bits, `DB_HTILE_DATA_BASE_HI`
  0 without HTILE (`radv_cmd_buffer.c:5052-5062`). Field widths: `gfx10.json` `BASE_256B` [7:0],
  `BASE_HI` [7:0]; `gfx10-rsrc.json` `BASE_ADDRESS_HI` [15:0] (V#), [7:0] (T#).
- The SDK's words for a canonical address are those: for a low address nothing changed, and
  the targets already encoded `va >> 8` and bits 47..40. New: the refusal, and the encoders
  accepting the high form.
- `desc_test`: RADV's addresses (all canonical high, `0xffff8001_xxxxxxxx`) passed as they are:
  **24 buffers, 16 images, 6 depth textures equal to RADV's bit for bit**, the address fields
  the low 48 bits. The 48-bit form of each (bit 47 set, high half 0: in the kernel's hole) is
  refused, 24 / 16 / 6; the same address below the hole gives RADV's dwords but the top
  `BASE_ADDRESS_HI` bit. Refused by every encoder: `0x0000_8000_0000_0000`,
  `0xFFFF_0000_0000_0000`, `0x0001_0000_0000_0000`, and each + 64 KiB; control: the low 48 bits
  of those + 64 KiB, sign-extended, are accepted, and an unaligned canonical image address is
  refused as unaligned.
- `draw_ib_test`: the color and depth targets are at RADV's canonical addresses
  (`0xffff8001_00200000`, `0xffff8001_00e00000`), and every comparison with RADV still has 0
  unexpected; controls seen: `CB_COLOR0_BASE_EXT` and each of the four `DB_*_BASE_HI` 0x80 ->
  0x00. A low address gives the same words but `_BASE_EXT` / `_BASE_HI` 0. Refused by both
  inits: RADV's address masked to 48 bits and the three values above.
- The new checks failed on the SDK before the change, and see each planted defect: a mask left
  out (buffer, image, color, depth), a check left out (buffer, vertex buffer, image, targets),
  the rule at 47 bits.
- No board run: targets and textures are in low heaps today, where the words are the same as
  before. Not covered by the rule: shader code addresses (`ariel_vs_init()` and the like mask
  `PGM_HI`), the CP DMA fills.

## The NGG vertex stage (after the tag; `sdk/PROPOSAL-ngg.md`, decided 2026-11-05)

The PS5's geometry path. The decisions (`docs/DECISIONS.md`): the same VS object and call, the blob
naming its hardware stage; passthrough, no culling in the shader; the registers computed by shaderc
with Mesa's functions and carried in the blob; **64 vertices / primitives per subgroup and CU mode,
the PS5's two choices**, with RADV's configuration (128, WGP mode) kept as the one compared with
RADV with no difference.

### Step 1: shaderc (2026-11-05, CPU)

`tools/shaderc/README.md`, "The NGG vertex shader". The NGG VS of `tri`, `tri_uv`, `tri_tex` and the
cube equals RADV's NGG passthrough VS (`RADV_DEBUG=nonggc`) in order, with no control layout (our
ABI is RADV's on this path); the two configurations compile to the same bytes.

### Step 2: `.asb` v6, the loader, `ariel_cmd_set_vs()` (2026-11-05, CPU)

`sdk/README.md`, "Version 6". Blobs: `NAME.asb` (NGG, the default), `NAME_radv.asb`,
`NAME_legacy.asb`, and `NAME_ps5v.asb` = the default with the other values PS5 binaries carry
(`GS_VGPR_COMP_CNT` / `ES_VGPR_COMP_CNT` 3 / 3, `VGT_GS_INSTANCE_CNT` 0; `asb_pack.py --set`).
`make check` (410 checks):

| Check | Result |
|---|---|
| `draw_ib_test` section 9, RADV's configuration: the triangle, + D32 depth, `tri_uv`, `tri_tex`, the cube against `radv_ref/ngg_*_nonggc` | 0 unexpected differences each; no `USER_SGPR` difference for the VS (RADV's layout) |
| The same five draws with the default blobs | 0 unexpected; exactly 4 more expected ones, each with its exact value: `RSRC1_GS` (`WGP_MODE`), `VGT_GS_ONCHIP_CNTL` 0x10020040, `GE_MAX_OUTPUT_PER_SUBGROUP` 0x40, `GE_CNTL` 0x7640 |
| One new expected difference on this path | `SPI_SHADER_PGM_HI_VS`: RADV's preamble writes the high half of the code address of every stage; the legacy VS is the unused one here |
| Controls on the cube, each seen | `PRIMGEN_PASSTHRU_EN` cleared; `VERT_GRP_SIZE` 128; 32 vertices per subgroup (both configurations); `GS_VGPR_COMP_CNT` 1; the ES code address, the `NGG_LDS_LAYOUT` SGPR and `RSRC4_GS` not written; the user data in the VS registers; the legacy VS bound; the NGG IB by the legacy rules; RADV's legacy reference |
| `gfx_blob_test` section 6 | `tri_vs.asb` v6 read back with `RSRC1_GS` / `RSRC2_GS` and the ten registers computed by hand (since 2026-12-12 `GE_PC_ALLOC` / `RSRC4_GS` 0: the loader's, `sdk/PROPOSAL-ngg-late-alloc.md`); 38 corruptions of the NGG section each refused for its reason; subgroups of 128, 256 and 26 accepted; every single-bit flip refused; `cube_vs_radv` = RADV's `RSRC1_GS` 0x0a2c0002; `cube_vs_ps5v` accepted |
| The device's late alloc (since 2026-12-12, `sdk/PROPOSAL-ngg-late-alloc.md` 1A) | the cube's blob through `ariel_vs_init()` on 6 / 8 / 10 / 2 CUs in the smallest SA: `RSRC4_GS` 0x0018ffff / 0x0020ffff / 0x0028ffff / 0x0000ffff, `GE_PC_ALLOC` 0x1ff / 0x1ff / 0x1ff / 0, `RSRC3_GS` without CUs 2-3 except at 2; refused: `GE_CNTL` off by one, a non-zero `RSRC4_GS` or `GE_PC_ALLOC` word; the unchanged blob loads. Mutations seen: late alloc from a fixed 6 (fails 8 and 10), `GE_PC_ALLOC` kept without late alloc, the CU 2-3 mask kept at 2 (each fails 2) |
| The per-SA minimum from `cu_bitmap` (3A) | WGP maps 0x07 x 4, 0x1f/0x0f/0x1f/0x0f, 0x1b/0x0f/0x1f/0x0f, 0x1f/0x03/0x1f/0x1f, 0x1f/0x01/0x1f/0x1f give 6, 8, 8, 4, 2; an empty SA, an odd count and a sum other than `cu_active_number` refused. Mutations seen: Mesa's `num_cu` formula (8 on the last two), no sum check, no empty-SA guard, no odd-count guard (each fails its refusal) |
| `draw_ib_test` section 9 on 36 and 40 CUs (2026-12-12, `sdk/PROPOSAL-ngg-late-alloc.md` check 5) | RADV's references on the drm-shim with the board's v4 map (0x3ff/0xff/0x3ff/0xff, 36 CUs) and with every WGP (40), `radv_ref/cu36`, `cu40` (`tools/radv_draw_ref/README.md`, "Other CU maps"); Ariel's loader on the same device info: the ten comparisons at each count 0 unexpected, the same counts as at 24 (RADV's own change is `RSRC4_GS` 0x0020ffff / 0x0028ffff). Control: the cube's default VS loaded for the 24-CU device against each reference: 1 unexpected, `SPI_SHADER_PGM_RSRC4_GS` |
| `asb_pack_test.py` | 84 cases (25 new for v6); since 2026-12-12 the two device words packed 0 whatever the JSON holds, with two controls (a non-zero word at that place is seen; the section's `VGT_SHADER_STAGES_EN` 8 words before, so a wrong offset fails) |

The legacy sections 1 to 8 of both tests now take the `NAME_legacy.asb` blobs, byte for byte the
blobs Phase 3 closed with (2026-11-05, tag `phase3-done`, in the development before publication).

### Step 3: the board

`tests/plans/graphics.tests`: the plan's 74 cases load the default blobs, so they are the NGG run; 25 new
cases (`ngg-*`) run the legacy, RADV-configuration and PS5-value blobs through the same per-pixel
checks (15), compare whole images by CRC between variants (`[hash]` lines of `tri_test` and
`cube_test`: 7 cases and 2 controls) and repeat the cube over 48 poses (1). 99 cases in all.

**More than one subgroup (2026-11-05, CPU).** No draw above reaches a subgroup boundary (the cube
is 12 triangles; the default splits at 64 primitives, RADV's configuration at 128). `cube_test
--grid 4` draws the same cube with each face cut into 4 x 4 quads (`build_cube_mesh()`,
`cube_ref.h`): 150 vertices, 192 triangles, 576 16-bit indices, so three subgroups on the default
and two on RADV's configuration. The idea of the review (the quads' edges on the checker lines)
had a flaw, found before implementing: faces in order put the boundaries at draw triangles 64 and
128 exactly between two faces (32 triangles per face), where no vertex is shared, so a subgroup
would never need a vertex the previous one used. The triangle list is therefore rotated by half a
face (16 triangles): both boundaries fall inside a face (triangle 16 of faces +Y and +Z).

- Reference: built from the mesh actually drawn (192 triangles, each edge with the same 1/32 px
  band, so the quads' diagonals are not judged either); the expected colors and depths are the
  cube's, since the surface and the uv are. The log adds the judged pixels per 64 draw
  triangles; the two fixed sides judge all three ranges (2560x1080: 84 677 / 62 049 / 67 463 and
  22 212 / 46 359 / 145 491) and the run fails if a range has none.
- `--ref-only --grid 4` compares the mesh's reference with the plain cube's at every pixel both
  judge: 0 differences in class, face or color, 0 depths beyond the sum of the two bounds (2.76 M
  pixels per iteration at 2560x1080; also at 1000x600, with `--cull none` and at the plan's seven
  poses, all in `make check`). Control `grid-uv` (the middle vertex of +X moved by half a cell):
  357 pixels disagree in the iteration that shows +X: seen.
- The plain cube's reference is unchanged: the `[ref]` lines of `--ref-only` at the plan's
  settings equal those of the previous commit.
- Board control `index-last-subgroup`: one wrong index in the most covered triangle among draw
  triangles 128 and later, the last subgroup in both configurations.
- 11 new cases in `tests/plans/graphics.tests` (110 in all then; 137 with the blending cases): the control, the mesh on the default (two
  sides, `--cull none`, B8G8R8A8 at the plan's seven poses), on the legacy, RADV-configuration and
  PS5-value blobs, and the A/B by `[hash]` against the default for each (the decision's condition:
  the same image with 64 and with 128 per subgroup), with a control. Timeouts 120 / 180 s: the
  reference of 192 triangles costs about 2.5 s per iteration at 2560x1080 on the dev PC.

**The A/B cases were broken until 2026-11-05 (found by the blending probe, never run before).**
All 13 `ngg-ab-*` cases ended in `{ [ "$ha" = "$hb" ] || exit 3; }`; the runner splits plan lines
at every `|` (`IFS='|' read`), so the command was cut before `||` and the rest became a visual
question the runner waits on at the board's keyboard. They now end in `if [ ... ]; then exit 3;
fi`, and `tools/plan_lint.py` checks every plan in `make check`. None of them had run on the board
(the NGG probe ran three cases without A/B), so no recorded result changes.

### NGG on the board

**So far: a three-case probe (2026-11-05, run `20261105-133051-phase3`, 3/3, commit of the same day).**
Three cases of the plan, chosen as the smallest NGG draw with its control and its legacy twin:

| Case | Vertex shader | Result |
|---|---|---|
| `tri-no-draw` (control) | NGG, 148 B | no pixel has the color: seen |
| `tri-draw` | NGG default (`tri_vs.asb`, 148 B: 64 per subgroup, CU mode), IB 520 dwords | 2 iterations: 345 560 of 345 560 inside pixels have the color, 2 419 160 of 2 419 160 outside pixels keep the clear value, row padding and guards unchanged, direct VRAM read = GPU copy |
| `ngg-legacy-tri` | legacy (`tri_vs_legacy.asb`, 68 B), IB 489 dwords | the same counts |

- The `[hash]` lines (CRC-32 of every byte of the color image) of `tri-draw` and `ngg-legacy-tri`
  are equal in both iterations (`0x2d0c8705`, `0x5879a461`): the NGG triangle is the legacy
  triangle bit for bit, the edge pixels the per-pixel check does not judge included. Read from
  the two logs; the plan's `ngg-ab-legacy-tri` makes the same comparison as a case.
- No kernel message during the three cases.
- **This is the first draw through the NGG path on this board**, with the PS5's subgroup size
  and CU mode.

Judged: one triangle of three vertices, two colors. Not judged yet: depth, varyings, textures,
the cube (vertex buffers, indexed draw, the base vertex, the constant buffer), the
RADV-configuration and PS5-value blobs, the other A/B cases: the other 96 cases of the plan.

**Then the plan of the 2026-11-05 commit, 89 of its 99 cases (run `20261105-133125-phase3`, 89/89).** Started
at 13:31 by an earlier session and found running on 2026-11-05 at 15:27: every case on the NGG
default blobs (74) and every `ngg-legacy-*` / `ngg-radv-*` / `ngg-ps5v-*` case (15) passed, with no
kernel message. At case 90 (`ngg-ab-ctl-tri`) the runner waited on the `||` defect above for
1 h 55 min until it was stopped, so the 9 A/B cases and `ngg-repeat-cube` did not run. Their
comparison read from the logs' `[hash]` lines instead: the triangle and the cube (color and depth,
both iterations) have the same CRCs on the default, legacy, RADV-configuration and PS5-value
blobs. Not yet on the board: the A/B cases as cases, `ngg-repeat-cube`, the 11 grid cases (more
than one subgroup), `cube_kms`.

**Then the whole plan of the 2026-11-05 commit, 137 cases (run `20261105-163749-phase3`, 137/137, 337 s, no
kernel message).** Run remotely (no screen, gfx-ok) on the new default state (SX at 0, see
"Blending"). New on the board in it:

| Cases | Result |
|---|---|
| The 11 grid cases (192 triangles: three subgroups at 64, two at 128, both boundaries inside a face) | the default blob right in every judged pixel (2.76 M per iteration; each range of 64 draw triangles judged: 84 677 / 62 049 / 67 463 and 22 212 / 46 359 / 145 491); `--cull none`, B8G8R8A8 at the seven poses, legacy, RADV-configuration and PS5-value blobs right; control `index-last-subgroup` seen in 2 of 2 iterations |
| The 13 A/B cases (`ngg-ab-*`, by `[hash]`) | the triangle, the cube, the poses and the grid: equal CRCs (color and depth) on the default (64, CU mode), legacy, RADV-configuration (128, WGP mode) and PS5-value blobs; the three controls seen |
| `ngg-repeat-cube` | 48 poses right, depth's largest error 2.784e-05 |

**The condition of the decision is met**: the same image on the board with 64 and with 128 per
subgroup, on a draw that crosses the subgroup boundaries (`sdk/PROPOSAL-ngg.md`). **On screen too** (`20261105-185358-phase3-kms`,
`tests/plans/graphics-kms.tests`, run by the author, commit of 2026-11-05): `tri_kms` and `cube_kms` with the
NGG blobs (`tri_vs.asb`, `cube_vs.asb`), 4/4: frame 0 and the last frame right in every judged
pixel, the spot check right on all 1801 frames before their flip, 60.0 flips per second, both
visual answers yes, the no-draw controls seen on 481 of 481 frames, no kernel message. Open:
timing against the legacy VS and 128 / WGP mode in Phase 4.
