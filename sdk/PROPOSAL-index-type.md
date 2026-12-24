# Proposal: `ariel_cmd_set_index_size()` emits the PS5's INDEX_TYPE packet (2026-11-05)

Status: **decided 2026-11-05 by delegation: the author asked for the open decisions to be taken with the
PS5's behaviour and the project's final goal as the criterion (`docs/DECISIONS.md`).** Item 1: **A**,
`ariel_cmd_set_index_size()` emits the PS5's packet. It replaces `sdk/PROPOSAL-cube.md` 4A on that point.

**Implemented 2026-11-05** (`sdk/src/draw.c`; `draw_ib_test`: the cube and its five variants have 0
unexpected differences and exactly one more expected one, the packet form). The `--index-packet`
cases of `cube_test` now write the register themselves before the raw packet, so they still test
packet against register. Board: `tests/plans/graphics.tests` runs every indexed case through the packet.

## What changed

`sdk/PROPOSAL-cube.md` 4A writes the index size as RADV does on GFX10: `VGT_INDEX_TYPE` through
`SET_UCONFIG_REG_INDEX` index 2. The PS5 sets it with the `INDEX_TYPE` packet (0x2A,
`DcbSetIndexSize`). 4A was taken for two reasons: `draw_ib_test` compares it with RADV's state
register for register, and 0x2A had never been seen on this firmware. The second reason is gone:

| Fact | Level, source |
|---|---|
| The PS5's `DcbSetIndexSize(index_size, cache_policy)` writes two dwords: `PM4(2, IT_INDEX_TYPE, 0)` and `index_size` (Kyty refuses `cache_policy` != 0) | 3, Kyty `Graphics.cpp` `GraphicsDcbSetIndexSize` |
| `PKT3_INDEX_TYPE` 0x2A, marked "GFX6-8" in Mesa; RADV below GFX9 emits `PKT3(PKT3_INDEX_TYPE, 0, 0)` + the index type (`V_03090C_VGT_INDEX_16` 0, `_32` 1); the kernel's `nvd.h` lists 0x2A for GFX10 | 1, `sid.h:65`, `radv_cmd_buffer.c:7591-7596`, `amdgfxregs.h`, kernel `nvd.h` |
| **On the board's GFX10 CP the packet sets the index size both ways and leaves the same state as the register write:** 16 -> 32 draws the cube right per pixel; 32 -> 16 gives the same wrong image, pixel for pixel, as the 16-bit register | 1, run `20261105-123435-phase3-idxtype` (`tests/graphics/README/steps-4-5-cube.md`) |
| RADV forgets the index type after a non-indexed draw ("non-indexed draws overwrite VGT_INDEX_TYPE"); the recorder already requires `set_index_size` again after a `draw_auto` (`ariel_cmdbuf.index_bytes`) | 1, `radv_cmd_buffer.c` (`last_index_type = -1`); `sdk/src/draw.c` |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | `ariel_cmd_set_index_size(cb, 16 / 32)` emits the PS5's two dwords: `PM4_PKT3(0x2A, 0)`, then 0 / 1. Same signature, same recorder rules | The PS5's packet: Ariel's command buffers look like a PS5 title's here, and the path a replayed title takes is the one the SDK uses every day | `draw_ib_test` no longer matches RADV's packet: it must read 0x2A as a write of `VGT_INDEX_TYPE` (the equivalence the board run shows) and compare by meaning |
| B | Keep 4A (the register, RADV's form) | `draw_ib_test` compares as today | Ariel's own command buffers keep this deviation, with only the comparison as its reason |
| C | Both, chosen per command buffer | | Two paths for one call; nothing needs both |

## Concretely (A)

- `draw.c`: `ariel_cmd_set_index_size()` writes `PM4_PKT3(PM4_OP_INDEX_TYPE, 0)` (0x2A, `[K-NVD]`,
  `[M-SID]`) and 0 / 1; `index_bytes` as today. The test-only `emit_index_type_packet()` in
  `cube_test.c` and its `--index-packet` cases stay, as the board's proof of the equivalence.
- `draw_ib_test`: its state replay treats 0x2A as `VGT_INDEX_TYPE` = the body, and checks the
  body's other bits are 0. Expected difference against RADV's packets: one, documented. Controls,
  each seen: the packet with the other size, the packet left out, a nonzero reserved bit.
- `docs/PS5-ALIGNMENT.md`: the deviation row "Index size written as `VGT_INDEX_TYPE`" is removed.
- Board: `tests/plans/graphics.tests` again (every indexed case now goes through the packet; the
  `cube-u32` case is the 32-bit one). The packet is proven, so the run is gfx-ok and can be
  remote.

## To decide

1. **A** (`set_index_size` emits the PS5's 0x2A packet; `draw_ib_test` compares it by meaning)?
