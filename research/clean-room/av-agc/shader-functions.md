# libSceAgc clean-room specification: the shader functions (sections 3.1 to 3.5)

Part of the [libSceAgc clean-room specification](../av-agc.md) (index; the section numbers are the
whole specification's).

## 3.1 sceAgcCreateShader (`f3dg2CSgRKY`): the program register of each type (kept function, one call replaced)

The import writes the code's address into the shader's own program register pair: LO = address
>> 8, the following HI register's MEM_BASE (bits 0-7) = address >> 40, the other HI bits kept
(Mesa `gfx10.json` SPI_SHADER_PGM_HI_*, COMPUTE_PGM_HI). The kept code does that; it needs, per
type, which LO register (an SH offset), "no register", or "unknown type":

| type | register (Mesa `gfx10.json`, SH dword offset) | source |
|---|---|---|
| 0 | COMPUTE_PGM_LO 0xB830 (0x20c) | Mesa: the compute program register |
| 1 | SPI_SHADER_PGM_LO_PS 0xB020 (0x008) | Mesa: the PS stage |
| 2 | SPI_SHADER_PGM_LO_ES 0xB320 (0x0c8) | Mesa RADV on GFX10 programs a merged geometry stage there |
| 3 | SPI_SHADER_PGM_LO_LS 0xB520 (0x148) | Mesa RADV on GFX10 programs a merged hull stage there |
| 6 | SPI_SHADER_PGM_LO_GS 0xB220 (0x088) | needs a source (section 4, N1) |
| 7 | SPI_SHADER_PGM_LO_HS 0xB420 (0x108) | needs a source (N1) |
| 4, 5, 8 | none: the header is kept, no register written | AnyPS5, rank 6 |
| any other | stop ("a shader type Ariel has not seen") | Ariel |

Title A's type-6 header carries both a PGM_LO_ES and a PGM_LO_GS pair at 0 (its blob, rank 2). A
front half (4 / 5) ends by jumping to `s[6:7]` (`s_setpc_b64 s[6:7]` `0xbe802006` or
`s_swappc_b64 null, s[6:7]` `0xbefd2106`; the kept code logs where); what the hardware loads into
`s[6:7]` on gfx1013 is not measured (board test in `TODO/part3-queue-history-optional.md`).

## 3.2 sceAgcGetGsOversubscription (`NKIzURsgV7I`): the waves of a subgroup (kept function, tail rewritten)

**Amended 2026-12-22** by `agc-shader-facts.md` section 3 (F12, F13; the larger count): where they differ, that file holds.

What stays: the argument checks, budget 0 / `0xffffffff`, the five context-register lookups, the
reading of the stages, and in the exported value function the two per-subgroup counts and all the
arithmetic after the number of waves. What the implementer writes:

- **The number of waves a subgroup takes** (OpenAGC `game_compat.c:1332`, "bundled SPRX @
  0x11d00", rank 4): the smaller of the two counts already computed (the subgroup's primitives,
  GS_PRIMS_PER_SUBGRP x PRIM_AMP_FACTOR, and GE_MAX_OUTPUT_PER_SUBGROUP, each in units of 32
  rounded up); halved (integer division) when GS_W32_EN (VGT_SHADER_STAGES_EN bit 22) is clear,
  that is for wave64; then, if the result is 0 or 1, one more. The rest of the function uses this
  value as before.
- **The answer**: regs[0].value and regs[1].value (GE_PC_ALLOC, SPI_SHADER_PGM_RSRC4_GS) are the two
  values of that one form; returns 0. No second form is computed and nothing is compared (N4).
- Logging the first calls (budget, factor, the two values) is the implementer's choice.
- The exported value function loses its form selector (section 5).

## 3.3 The interpolant mapping: sceAgcCreateInterpolantMapping_10000 (`dbOlWdppb4o`), sceAgcUpdateInterpolantMapping_10000 (`vieBRwlh1Lw`), sceAgcCreateInterpolantMapping_0100 (`HV4j+E0MBHE`)

**Amended 2026-12-22** by `agc-shader-facts.md` (F16 to F19; DEFAULT_VAL): where they differ, that file holds.

`int f(struct agc_reg_pair regs[32], const struct agc_shader *gs, const struct agc_shader *ps)`:
one pair per pixel-shader input, wiring it to the producing stage's output of the same semantic.
Returns 0 on success.

Sources: `_10000` OpenAGC `game_compat.c:1444-1689` ("recovered from the FW 11.60 create/update
interpolant export pair", rank 4) and AnyPS5 (agrees except one field, below); the update form
OpenAGC `:1682` and AnyPS5 agree (rank 4/5); JobManager's wrapper of the update (`+0x99a0`, rank
2) answers `0x8a6c000a` for no array, no geometry or no pixel shader and `0x8a6c0008` for a
geometry shader not of type 2 or a pixel shader not of type 1, then jumps to the import. `_0100`
(the older SDK's form, title B): AnyPS5 only (rank 6; OpenAGC has none). Title A's wrapper refuses
a null array before the create call (rank 2).

**The semantic word** (u32; AnyPS5 `ShaderSemantic` and OpenAGC `agc_shader.h:189-195` agree, rank
5): bits 0-7 the semantic, 8-12 the hardware slot, 20-21 the f16 halves (1 low, 2 high, 3 both),
22 flat, 24 custom, 28-29 the default (of the low half / of a 32-bit input), 30-31 the high half's
default.

**The value** is an SPI_PS_INPUT_CNTL_n word (Mesa `gfx10.json`: OFFSET 0-5, DEFAULT_VAL 8-9,
FLAT_SHADE 10, FP16_INTERP_MODE 19, USE_DEFAULT_ATTR1 20, DEFAULT_VAL_ATTR1 21-22, ATTR0_VALID 24,
ATTR1_VALID 25). OFFSET's bit 5 means "use the default"; bits 0-4 a producer slot. For input word
`in` (entry i of the pixel shader's input table), the producer is the first output word of `gs`
whose semantic (bits 0-7) equals `in`'s; when there is none the input is unmatched. "Produced
halves" are the f16 bits that are set in both `in` and the producer's word (none when unmatched).

- A 32-bit input (f16 bits 0): OFFSET bit 5 when unmatched or custom; DEFAULT_VAL = `in`'s
  default (28-29).
- An f16 input (f16 bits not 0): FP16_INTERP_MODE set; ATTR0_VALID = `in`'s low-half bit, ATTR1_VALID
  = `in`'s high-half bit; DEFAULT_VAL_ATTR1 = `in`'s high default (30-31).
  - `_10000`, high half only (f16 bits 2): OFFSET bit 5 when the high half is not produced.
  - every other f16 input of `_10000`, and every f16 input of `_0100`: OFFSET bit 5 when the low
    half is not produced; USE_DEFAULT_ATTR1 when the high half is not produced.
  - DEFAULT_VAL: `_10000` the high default (30-31) (OpenAGC; AnyPS5 takes the low one, 28-29, the
    one disagreement, OpenAGC chosen by rank); `_0100` the low default (28-29) (AnyPS5).
- Matched inputs, any kind: OFFSET bits 0-4 |= the producer's slot (its bits 8-12); FLAT_SHADE when
  `in` is flat or custom.

**The array.** Entry i for i < n (n = the pixel shader's input count): offset `0x191 + i`
(SPI_PS_INPUT_CNTL_0 = context 0x28644 -> 0x191), value as above. The create forms then
fill entries n..31 with `{0x191 + i, i}` (the identity); the update form writes the inputs'
entries only (none when n is 0). A create form with no pixel shader writes the identity for all 32
and answers 0 (AnyPS5; OpenAGC refuses it; Ariel keeps the identity, log line implementer's choice).
The offsets: OpenAGC writes `0x10000000 + i`, AnyPS5 `0x191 + i`; Ariel writes `0x191 + i` because
the title hands the array to `sceAgcDcbSetCxRegistersIndirect` and the board's CP reads it as
context-relative offsets (measured, run `20261107-213039-phase3`; deviation recorded in
`docs/PS5-ALIGNMENT.md`).

**Stops** (the console's answer is not known): no array; the update form with no pixel shader;
more than 32 inputs; inputs counted with a null input table; inputs with no producing shader;
the producer's outputs counted with a null output table. On a stop nothing needs to be written.
Counting inputs whose low and high defaults differ (where the references disagree) and logging
the first calls are the implementer's choice.

## 3.4 sceAgcLinkShaders (`MqAdbRMdNz4`)

`int sceAgcLinkShaders(struct agc_reg_pair context[34], struct agc_reg_pair primitive[3], const void
*reserved, const struct agc_shader *vertex, const struct agc_shader *pixel, uint32_t primitiveType)`
(AnyPS5 `Shader/src/LinkShaders.cpp`, rank 6; OpenAGC, Kyty and prosper have none). Title H
(`eboot.bin+0x2724c5`) treats any answer but 0 as a failure (rank 2) and on the board links its
shaders and draws (run `20261109-213014-system`).

- Success, 0: `context[0..1]` = the two context pairs and `primitive[0..2]` = the three uconfig
  pairs that this library's own `sceAgcCreatePrimState(context, primitive, no hull shader, vertex,
  primitiveType)` gives (all its rules included: `test_agc_shader` "title F through
  sceAgcLinkShaders"); `context[2..33]` = the 32 pairs of `sceAgcCreateInterpolantMapping_0100`
  with `vertex` as producer and `pixel` as consumer (a null pixel shader: the identity).
- Refused with `0x8a6c0005`, nothing written, when any of these holds: a null context or
  primitive array; a non-null `reserved`; no vertex shader, or one whose type is not 2; vertex
  outputs counted with a null output table; a pixel shader whose type is not 1, or with more than
  32 inputs, or with inputs counted and a null input table. One code for all, so their order is
  not observable.
- If either the prim state or the mapping does not answer 0, that answer is returned and neither
  array is written (both are built before anything reaches the title's arrays).

## 3.5 sceAgcFuseShaderHalves_0200 (`fd5Bp5tGTgo`) and sceAgcGetFusedShaderSize_0080 (`dolOmWH+huQ`)

`int sceAgcFuseShaderHalves_0200(struct agc_shader *result, const struct agc_shader *front, const
struct agc_shader *back, void *room)`; `int sceAgcGetFusedShaderSize_0080(struct { uint64_t size;
uint64_t align; } *dst, const struct agc_shader *front, const struct agc_shader *back)`. Titles A,
B and C import both. The only source of the import's behaviour is AnyPS5 (rank 6; OpenAGC and Kyty
have no fusion); facts from the callers are rank 2.

Callers (rank 2): A's and C's `libSceJobManager.prx` (`+0x98f0` / `+0x9710`) and B's `eboot.bin`
(`+0x16bb940`) wrap the fuse call: a null result, front or back is answered `0x8a6c000a` and never
reaches the import; after the call any answer other than `0x8a6c0008` also clears the result's
`user_data` (+0x08). The size call is wrapped the same way (`+0x98c0`, B `+0x16bb920`). A's and C's
`eboot.bin` call the fuse import directly once each.

**Ariel's model** (`docs/DECISIONS.md` 2026-11-12, lot 12d-2; kept): no code is joined or moved.
The halves stay where `sceAgcCreateShader` put them; the title supplies room only for registers.

- **Size**: `size` = the back half's SH register count x 8 (the room for its pairs), `align` = 4;
  answers 0 (AnyPS5, rank 6). Halves that are not a pair (below): `0x8a6c0008`, `dst` untouched.
- **Pairs**: front type 4 with back type 6 (geometry), front 5 with back 7 (hull); anything else
  `0x8a6c0008` (AnyPS5; the callers test for this code, rank 2). For a pair, the halves must agree
  on the wave size, else `0x8a6c0008` (AnyPS5): GS_W32_EN (VGT_SHADER_STAGES_EN bit 22) for
  geometry, HS_W32_EN (bit 21) for hull, read from each half's specials. A wrong-type pair is
  refused whether or not its halves have specials. On any refusal nothing is written.
- **The result** (`*result`, 0x60 bytes): a copy of the back half's header with `type` 2
  (geometry) or 3 (hull). With room: the back half's SH pairs are copied into the room and the
  result's `sh_registers` points there (the back half's own list unchanged). Without room: a hull
  fusion edits the back half's own list in place (AnyPS5); a geometry fusion stops.
- **The registers of the result** (fields: Mesa `gfx10.json`; SH offsets RSRC1_GS 0x08a, RSRC2_GS
  0x08b, RSRC1_HS 0x10a, RSRC2_HS 0x10b; RSRC1 VGPRS 0-5, GS_VGPR_COMP_CNT 29-30 (GS) /
  LS_VGPR_COMP_CNT 28-29 (HS); RSRC2 USER_SGPR 1-5, ES_VGPR_COMP_CNT 16-17 (GS), OC_LDS_EN 18
  (GS), USER_SGPR_MSB 27, SHARED_VGPR_CNT 28-31). The merged wave runs the front half first, then
  the back half (the jump of section 3.1), so the stage's registers must satisfy both halves.
  Requirements (Ariel's, from the fields' meaning; the exact merge set is N2, the shared count N3):
  - the stage's program register (PGM_LO_ES for geometry, PGM_LO_LS for hull, and its HI's
    MEM_BASE bits 0-7) holds the **front** half's code address, as `sceAgcCreateShader` would write
    it for the whole stage; the back half's own pair (PGM_LO_GS / _HS) keeps the back half's
    address written at its creation;
  - VGPRS: at least each half's (the larger); the VGPR component counts (GS_VGPR_COMP_CNT and
    ES_VGPR_COMP_CNT, or LS_VGPR_COMP_CNT): at least each half's (the larger of each);
  - USER_SGPR and USER_SGPR_MSB: the front half's (user data arrive at the wave's start, in the
    front half);
  - geometry OC_LDS_EN: the front half's (the ES part's off-chip LDS);
  - SHARED_VGPR_CNT: N3;
  - every other field and register: the back half's.
- **Other header fields.** Geometry: `code`, `input_semantics` and `num_input_semantics` the front
  half's (the stage's inputs are the vertex part's); `scratch_size_dw_per_thread` the larger. Hull:
  `code` the back half's. `user_data`: N5.
- **Stops** (the console's answer is not known): a null result, front, back (callers never pass
  one) or a null `dst` for the size; a pair with a half without specials; geometry with no room; a
  half that lacks a register the result needs (RSRC1 / RSRC2 of the stage in either half, the
  program LO / HI pair in the back half). These are found before anything is written.
- Logging is the implementer's choice. Not run on the board yet (no title fused in a board run).
