# Kernel clear state (GFX10)

Copies of two Linux files, MIT-licensed (the license is in each file), used by
`tests/graphics/draw_ib_test` to model what `CLEAR_STATE` does on the BC-250:

| File | Source | Last change upstream |
|---|---|---|
| `clearstate_gfx10.h` | `drivers/gpu/drm/amd/amdgpu/clearstate_gfx10.h` | commit `1f43631be5f98738ecac57366745d78812638d0f` (2019) |
| `clearstate_defs.h` | `drivers/gpu/drm/amd/amdgpu/clearstate_defs.h` | commit `bd098eb0ee07790a2379aab4d2124f95773d8192` (2015) |

Fetched from torvalds/linux master on 2026-11-04; neither changed since the dates above, so
they are what the board's kernel (7.2.11) uses.

What they mean: at GFX ring start, `gfx_v10_0_cp_gfx_start()` (`gfx_v10_0.c`) sends, between
`PREAMBLE_BEGIN_CLEAR_STATE` and `PREAMBLE_END_CLEAR_STATE`, a `CONTEXT_CONTROL` and one
`SET_CONTEXT_REG` per extent of `gfx10_cs_data`, plus `PA_SC_TILE_STEERING_OVERRIDE` from the
device info (1187840 on the board). A later `CLEAR_STATE` packet resets the context registers
to those values. SH and UCONFIG registers are not part of it.
