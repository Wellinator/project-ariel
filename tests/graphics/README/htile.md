# Phase 3 after the tag: HTILE, and the order after the cube

Part of the Phase 3 record: [index](../README.md).

## HTILE (`sdk/PROPOSAL-htile.md`, approved 2026-11-05)

Depth metadata: 4 bytes per 8x8 tile, a separate buffer the depth target points at
(`htile_va`), the PS5 shape (Kyty's next-gen table has HTILE as its own allocation, 32 KiB
aligned; its 1920x1080 and 3840x2160 sizes, 196 608 and 655 360 B, are exactly addrlib's for this
chip). Two of RADV's modes:
- `ARIEL_HTILE_TEXTURE`, RADV's choice for a sampled depth image: TC-compatible, so the texture unit
  reads the compressed surface. On gfx1013 it uses the Z/S encoding and sets `ZRANGE_PRECISION`
  from the fast-clear value, because of the TC Z clear bug (`ac_gpu_info.c`). It fast-clears to
  0.0 or 1.0 only.
- `ARIEL_HTILE_DEPTH_ONLY`: Z encoding, any fast-clear value, cannot be sampled.

The fast-clear value is fixed in the target, so `DB_DEPTH_CLEAR` and `ZRANGE_PRECISION` are known
when it is bound. RADV, which does not know the last clear at bind time, keeps both in memory and
uses `COND_EXEC` / `LOAD_CONTEXT_REG_INDEX`.

The fast clear is a CP DMA fill of the HTILE with RADV's clear word (RADV fills by compute). It is
preceded by RADV's wait for the DB: `FLUSH_AND_INV_DB_META`, then `RELEASE_MEM
FLUSH_AND_INV_DB_DATA_TS` waited on through a dword after the HTILE (`ARIEL_HTILE_SYNC_BYTES`). It
is followed by `FLUSH_AND_INV_DB_META`. Every frame end now emits `FLUSH_AND_INV_DB_META` before its
fence.

### Step 1 (2026-11-05, CPU)

- References: `make -C tools/radv_draw_ref htile` (`radv_ref/htile_*`, each with its `_diff.txt`
  against `ngg_tri_depth_nonggc`); `texc --depth-layout` (`desc_ref/depth_layout.txt`, 40 lines);
  `radv_desc_ref --depth` without `nohiz` (`desc_ref/radv_desc_depth_htile.txt`).
- `reg_diff.py` does not model `COND_EXEC`, so its diffs show RADV's TC `ZRANGE_PRECISION` as 0
  where the GPU keeps 1. `draw_ib_test` now replays `WRITE_DATA` to memory, `COND_EXEC` and
  `LOAD_CONTEXT_REG_INDEX`. A control shows that without the `COND_EXEC` model the TC LOAD
  reference reads 0.
- `draw_ib_test` section 11: TC LOAD, TC fast clear 1.0 and 0.0, depth-only LOAD and fast clear
  0.5, D16 TC LOAD. Results:
  - 0 unexpected differences. One expected difference in the two LOAD TC cases:
    `DB_DEPTH_CLEAR` is RADV's never-written metadata (0) against the target's value.
  - The fill words equal RADV's: depth-only bit for bit; TC equal in the bits RADV's masked fill
    writes, with RADV's full Z/S word in the stencil bits.
  - Each HTILE fill comes after `FLUSH_AND_INV_DB_META` and a `WAIT_REG_MEM`, with
    `FLUSH_AND_INV_DB_META` after the last.
  - Controls, each seen: `TILE_SURFACE_ENABLE`, `ZRANGE_PRECISION`, `TILE_STENCIL_DISABLE`,
    `DB_DEPTH_CLEAR`, the wait removed, the Z-only word, the model without `COND_EXEC`.
- `desc_test`:
  - the depth and HTILE layouts equal addrlib's at 40 of 40;
  - the TC sampled descriptor equals RADV's at 4 of 4 (`COMPRESSION_EN`, `META_PIPE_ALIGNED`,
    `META_DATA_ADDRESS`);
  - the words equal Mesa's macros by hand;
  - the refusals.

### Step 2: the board (2026-11-05, `tests/plans/graphics-htile.tests`, gfx-ok)

The first run (`20261105-194604-phase3-htile`) hung the GFX ring in every HTILE case. The no-HTILE
cube in between passed. The bisect (`tests/plans/graphics-htilediag.tests`, runs `-194935`, `-195126`)
found the cause:
- the HTILE itself was right: the fast clear written by hand, without the wait, drew right in both
  modes;
- RADV's DB wait hung by itself, with no HTILE at all, because its `RELEASE_MEM
  FLUSH_AND_INV_DB_DATA_TS` was written in the frame fence's form (`INT_SEL` 0, `CACHE_POLICY` 3)
  and never wrote its dword.

In RADV's form (`INT_SEL` 3, LRU) it works. `ariel_cmd_wait_eop()` now emits that form, and
`draw_ib_test` compares the packet with RADV's, with the old form as its control.

Then `20261105-195544-phase3-htile`: 22/22, no kernel message.
- `tri_depth_test --htile texture|depth-only`, D32 / D16, 2560x1080 / 1000x600, fast clear 1.0 /
  0.0 / 0.5, full clear (TEXTURE asked for 0.5), writes off, `GREATER`: every judged color as the
  simulation. In TEXTURE mode the depth read through the texture is per pixel right (D32
  bit-exact).
- The fast clear writes only the metadata: the raw surface keeps the frame's fill in at least the
  derived bound of elements (2 341 568; measured 2 867 192 TC, 2 872 600 depth-only), and in none
  after a full clear. The controls are seen: full clear (the marker gone), `GREATER`, writes off.
- `cube_test --htile texture`: color and depth per pixel right, and the color CRCs equal those of
  the run without HTILE in both iterations (the raw depth CRC differs, as it must).
- The whole plan with the frame-end `FLUSH_AND_INV_DB_META` (5A): `20261105-195742-phase3`, 190/190,
  81 of 81 `[hash]` CRCs equal to `20261105-180452-phase3`. The HTILE cases and an A/B of the cube's
  color CRCs are now in `tests/plans/graphics.tests` (not yet run as part of it).
- On screen: `cube_kms --htile depth-only` (`tests/plans/graphics-kms-htile.tests`, run by the author,
  `20261105-201409-phase3-kms-htile`): 1801 frames right before their flip, visual answer yes.
- Observations (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`): Hi-Z rejects every tile when the HTILE says Z range
  [0, 0] (0 pixels drawn of 586 554); the gfx1013 Z-range bug was not reproduced by the probe
  (the workaround stays).

## After the cube

Why legacy VS first: fewer registers and no LDS / primitive export, so if nothing draws there
are fewer suspects. It is a bring-up path: RADV's default on gfx1013 is NGG, and PS5 geometry
runs on the NGG path too (`docs/PS5-ALIGNMENT.md`). NGG is measured against this path.

Order (approved 2026-11-05, replacing "NGG last"): NGG first after the cube, then blending, mip
levels and non-linear textures (the launcher needs them), then HTILE and stencil
(`docs/ROADMAP.md`).
