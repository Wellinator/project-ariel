# Proposal: descriptors take canonical high GPU addresses (a small API change) (2026-11-05)

Status: **decided 2026-11-05 by delegation: the author asked for the open decisions to be taken with the
PS5's behaviour and the project's final goal as the criterion (`docs/DECISIONS.md`).** Item 1: **A**. Item 2: **yes**,
the color and depth target addresses too (the depth target's high-address registers are read first).

**Implemented 2026-11-05** (`sdk/include/ariel/heap.h` `ariel_va_canonical()`, `sdk/src/desc.c`,
`sdk/src/draw.c`; `desc_test`, `draw_ib_test`). Three points where the code is the reference, not
the text below:

- "The masked form gives the same words" cannot hold next to the refusal of
  `0x0000_8000_0000_0000`: every RADV address is a high one, so its 48-bit masked form has bit 47
  set and a zero high half, which is not canonical. The rule won: the masked form of a high address
  is **refused**; the tests check that the canonical form encodes to the masked form's field
  values. A caller that used to mask (only tests did) now passes the address the heap gave.
- The image address is set in `ac_descriptors.c` `ac_set_mutable_tex_desc_fields()` (`:666-667`,
  `S_008F14_BASE_ADDRESS_HI`, an 8-bit field), not at the lines cited below.
- Read before the target part, as asked: `radv_gfx6_emit_fb_ds_state()` writes the four
  `DB_*_BASE_HI` registers as `S_0280xx_BASE_HI(base >> 32)` with `base = va >> 8`, an 8-bit field
  (`radv_cmd_buffer.c:5052-5062`); the color `_BASE_EXT` registers the same way (`:4796-4800`). The
  SDK already wrote those words; the new part is the refusal.

## What is needed

A va32 heap (`ariel_heap_create_va32()`, the resource and vertex tables) hands out addresses in
the canonical high form, `0xFFFF8000_xxxxxxxx` (bits 63..48 = bit 47). Today
`ariel_desc_buffer()`, `ariel_desc_vertex_buffer()` and `ariel_desc_image()` refuse any address
above 48 bits, so a caller that puts a buffer or a texture in such a heap must mask the address
first (`tests/graphics/desc_test.c` `VA48()`), while `ariel_cmd_draw_index()` (step 5b) already takes a
canonical address. Two rules for the same kind of value, and the caller has to know which heap an
address came from.

## Facts from the sources (Mesa 26.2.6)

| Fact | Source |
|---|---|
| RADV's buffer descriptor writes `S_008F04_BASE_ADDRESS_HI(va >> 32)`; the macro masks to the 16-bit field, so a canonical high address encodes as its low 48 bits | `ac_descriptors.c:871` `ac_build_buffer_descriptor()`; `build/src/amd/common/amdgfxregs.h:5448` (`& 0xFFFF`) |
| The same for RADV's vertex buffer descriptor | `radv_cmd_buffer.c:7046` `radv_write_vertex_descriptor()` |
| Images: `S_00A004_BASE_ADDRESS_HI(va >> 40)`, an 8-bit field; word 0 = `va >> 8` | `ac_descriptors.c:1615`, `:361`; `amdgfxregs.h:6609` (`& 0xFF`) |
| RADV does not check the high bits: any value is masked. Ariel's `ariel_cmd_draw_index()` accepts a canonical address and refuses a non-canonical one (`(int64_t)(va << 16) >> 16 == va`) | `sdk/src/draw.c:864` |
| `desc_test` compares our descriptors with RADV's (`vkGetDescriptorEXT`) bit for bit; RADV's addresses there are canonical high ones, masked by the test before our call | `tests/graphics/desc_test.c:49`, `:120`, `:141` |

PS5 side (level 2): GNM's `Buffer::initAsVertexBuffer()` / `Texture` take the address the game's
allocator returned, as a pointer; the game does not reshape it. Closest: the SDK takes the address
the heap gave.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | Every descriptor encoder takes a **canonical** 48-bit address (bits 63..48 = bit 47) and encodes its low 48 bits; a non-canonical one is refused. One helper, the rule of `ariel_cmd_draw_index()` | RADV's encoding; one rule across the SDK; the caller passes what the heap gave (the PS5 shape) | The refusal is stricter than RADV (which masks anything) |
| B | Keep 48 bits only; callers mask | No change | Two rules; the caller must know the heap's address form |
| C | Mask anything, as RADV | RADV's literal behaviour | A wrong high half (a corrupted pointer) is silently aliased to another address |

Scope question: the same rule for the color and depth target addresses
(`ariel_color_target_desc.va`, `ariel_depth_target_desc.va`)? For the color target RADV masks too:
`CB_COLOR0_BASE_EXT` = `S_028E40_BASE_256B(cb_color_base >> 32)` with `cb_color_base` in 256-byte
units (`radv_cmd_buffer.c:4796`); the depth target's high-address registers are not checked yet
(to read before implementing). Recommended yes, for one rule everywhere an address enters the
SDK; targets are not in va32 heaps today, so nothing else changes.

## Concretely (A)

- `static inline bool ariel_va_canonical(uint64_t va)` in a public header (the `draw_index` test,
  shared); `ariel_desc_buffer()`, `ariel_desc_vertex_buffer()`, `ariel_desc_image()` (and so
  `ariel_desc_image_from_depth()`), the target inits if the scope question is yes: refuse
  `!ariel_va_canonical(va)` instead of `va >> 48`, encode `va & 0xFFFFFFFFFFFF`. Signatures
  unchanged; only the accepted inputs grow.
- Error text: "address 0x... is not a canonical 48-bit GPU address".

## Tests (CPU)

- `desc_test`: RADV's canonical addresses passed unmasked give the same descriptors bit for bit
  (each case of `radv_desc.txt`, `radv_desc_depth.txt`); the masked form gives the same words
  (both forms of one address are one address).
- Refusals, each seen: `0x0000_8000_0000_0000` (bit 47 set, high half 0), `0xFFFF_0000_0000_0000`
  (high half set, bit 47 clear), `0x0001_0000_0000_0000`.
- Control: the `VA48()` mask left out of the old code path would now be accepted. Before the
  change, `desc_test` asserts that the unmasked address is refused (so the test sees the
  behaviour change when it lands).
- No board test: the words reaching the GPU are the same as today's masked ones (checked above).

## To decide

1. Rule: **A** (canonical accepted and encoded in 48 bits, non-canonical refused)?
2. Scope: the descriptor encoders **and** the color / depth target addresses (one rule)?
