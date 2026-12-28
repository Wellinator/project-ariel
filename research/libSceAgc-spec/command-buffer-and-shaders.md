# libSceAgc specification: the command buffer, the first writers and the shader functions

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index).

## The command buffer and the packet writers

- **The object** the title records into (Kyty `Graphics.cpp:777-830`, AnyPS5 `SceTypes.hpp:400`,
  the same layout): `0x00 bottom, 0x08 top, 0x10 cursor_up, 0x18 cursor_down, 0x20 callback,
  0x28 user_data, 0x30 u32 reserved_dw`. A packet is taken at `cursor_up`, which moves up; the room
  is `cursor_down - cursor_up` less `reserved_dw` dwords. A packet that does not fit makes the
  library call `callback(buffer, dwords + reserved_dw, user_data)`; the title moves the cursors to
  new memory and answers true (both references).
- Ariel (`system/libs/agc_cb.c`, `cb_alloc`): as described, once for every writer. Not known, so
  the run stops with a message: a null buffer, cursors out of order, a full buffer with no
  callback, a callback answering false or leaving too little room (AnyPS5 throws on all of these;
  Kyty returns a null packet when the callback fails).
- Every writer returns the address of its packet (prosper, `ptr+0` in every `agcbuild_*` row).

### sceAgcCbReleaseMem

- Signature: `uint32_t *f(buf, u8 action, u16 gcrControl, u8 dst, u8 cachePolicy, const Label
  *address, u8 dataSelect, u64 data, u16 gdsOffset, u16 gdsSize, u8 interrupt, u32
  interruptContextId)` (AnyPS5 `Cb/src/Sync.cpp:25`, Kyty `Graphics.cpp:1763`).
- **Title A** calls it through a wrapper (`eboot.bin+0x3a57c0`) that fixes `dst` 1, `gdsOffset` 0
  and `gdsSize` 1, clears the data selector when the interrupt selector is 1, and writes nothing
  when the interrupt selector is 4 or more with a cache policy or GCR bits set. Its first call on
  the board: `action 0x28` (BOTTOM_OF_PIPE_TS), GCR 0, cache policy 0, data selector 3 (the GPU
  clock), no interrupt.
- **The packet**: RELEASE_MEM, 8 dwords (linux `nvd.h` `PACKET3_RELEASE_MEM_*`, level 1). Dword 1:
  `EVENT_TYPE` = action, `EVENT_INDEX` 6 for CS_DONE (0x2f) and PS_DONE (0x30) and 5 otherwise
  (mesa `ac_cmdbuf_cp.c` `ac_emit_cp_release_mem`), `GCR_CNTL` bits 12-23, `CACHE_POLICY` 25-26.
  Dword 2: `DST_SEL` 16, `INT_SEL` 24, `DATA_SEL` 29. Dwords 3-4 the address, 5-6 the data, or for
  data selector 5 (GDS) `offset | dwords << 16` (mesa `sid.h` `EOP_DATA_GDS`), 7 the interrupt
  context id.
- **What a console wrote** (prosper `agcbuild_CbReleaseMem_a`, `_b`, `_c`): header `0xc0064900`;
  GCR kept to 12 bits, `dst` to 2, the cache policy to 2 and the address's low two bits cleared.
  The oracle passed only the register arguments, so dwords 5-7 and the interrupt and data selectors
  hold whatever its stack held: nothing is learned about them. The console refused none of these;
  AnyPS5 throws on reserved bits instead.
- Ariel: masks as the console did, the interrupt and data selectors to their 3-bit fields; the
  data words are written whole for every selector. Two differences from AnyPS5, both open:
  AnyPS5 uses event index 6 for every action from 0x2f up, mesa only for CS_DONE and PS_DONE
  (Ariel follows mesa: the other event types above 0x30 are not end-of-pipe events); and AnyPS5
  adds GL2 write-back (GCR `0x200`) when the title asks for GL2 invalidate alone (`0x100`), which
  no source explains (RADV's L2 invalidate sets the two together, mesa `radv_cs.c:70`,
  `gfx10_cs_emit_cache_flush`); Ariel writes
  the title's bits. First suspect if the title's GL2 contents go stale.
- Test (`system/test_agc_cb.c`, 34 checks): the three console rows (dwords 0-4); a typical
  end-of-pipe release decoded with field positions taken from `nvd.h` in the test itself, and the
  reserved bits clear; event index for 0x14, 0x2e, 0x2f, 0x30, 0x31; the GDS data words; the room
  with `reserved_dw`, the callback asked for `8 + reserved_dw` and the packet in its memory; the
  four stops. Control: one console word changed must give exactly one mismatch.

### sceAgcDcbAcquireMem

- Signature: `uint32_t *f(buf, u8 engine, u32 cbDbOp, u32 gcrControl, const void *base, u64
  sizeBytes, u32 pollCycles)` (AnyPS5 `DcbFlow/src/Memory.cpp:12`).
- **Title A** (`eboot.bin+0x3ac9dc`, the graphics-queue branch; the other branch calls another
  writer with the same values) passes engine 0, cbDbOp 0, GCR `0x280` (GLK_INV | GL1_INV, nvd.h
  `PACKET3_ACQUIRE_MEM_GCR_CNTL_*`: the scalar and GL1 caches invalidated), its command memory and
  that memory's size in bytes (`0x96000` on the board), 400 cycles.
- **The packet**: ACQUIRE_MEM, 8 dwords, in the order of the kernel's `gfx_v10_0_emit_mem_sync`
  and mesa's `ac_emit_cp_acquire_mem` (level 1): dword 1 `ENGINE_SEL` bit 31 (mesa
  `amd_cp_packets_gfx11.h`: 0 PFP, 1 ME) with CP_COHER_CNTL, 2-3 the size, 4-5 the base, both in
  256-byte units with an 8-bit high part (gfx10.json `CP_COHER_SIZE_HI`, `CP_COHER_BASE_HI`), 6
  POLL_INTERVAL (16 bits), 7 GCR_CNTL (19 bits, nvd.h `PACKET3_ACQUIRE_MEM__GCR_CNTL`).
- **What a console wrote** (prosper `agcbuild_DcbAcquireMem_a`, `_b`, `_c`; the poll interval is
  a stack argument the oracle left undefined, so dword 6 says nothing): engine kept to bit 0; of
  the cbDbOp bits the rows set (`0x66666666`), 6, 9, 10, 13, 14, 25 and 26 kept (the CB / DB
  destination-base and action bits), the rest dropped; GCR bits 20 and up dropped; the range
  rounded out to whole 256-byte blocks (the base down, the end up); and base 0 size 0 written as
  base 1, size `0xff_fffffffe`, nearly the whole 48-bit space.
- Ariel (`agc_cb.c`): as measured; GCR kept to the kernel's 19 bits; the poll interval divided by
  40 as AnyPS5 does (title A's 400 -> 10, the value the kernel and mesa write). The run stops,
  with a message, where no row says what the console does: a cbDbOp bit outside `0x66666666`, GCR
  bit 18 (GCR_RANGE_IS_PA, a physical range), size 0 at any base but 0, a range past the 40-bit
  fields, a poll interval past 16 bits. AnyPS5 differs on size 0 (it writes size 0) and throws
  on reserved bits.
- **Title A's second acquire** (`20261107-220844-system`): `(.., 0, 0x7fc0, 0x380, 0x100, ~0,
  400)` after its first dispatch and a PS_PARTIAL_FLUSH. cbDbOp `0x7fc0` is CB0-7_DEST_BASE_ENA
  and DB_DEST_BASE_ENA (bits 6-14, `gfx10.json` CP_ME_COHER_CNTL; bits 25-26 are CB/DB_ACTION_ENA
  of CP_COHER_CNTL). The rows tried CB0, 3, 4, 7 and DB and the console kept them; Ariel also
  keeps the untried CB1, 2, 5, 6 (bits 7, 8, 11, 12), the same field for the other colour
  targets, which PAL's `BuildAcquireMemInternal` writes as one group on GFX10
  (`CpMeCoherCntlStallCb`): mask `0x06007fc0`, level 2. Mesa writes no CP_COHER_CNTL bits on
  GFX10 (`ac_emit_cp_acquire_mem`). Size `~0` from base `0x100` (no row) would wrap: Ariel writes
  the console's whole-range words of the size-0 row (base 1, size `0xff_fffffffe`), which the
  measured rounding also gives with the end clamped to the 40-bit field; level 2, only for bases
  below `0x200`, any other wrap stops. On the board (`tests/agc/agc_cs --title-sync`,
  `20261107-221221-part2`): this EVENT_WRITE and ACQUIRE_MEM after the console's dispatch, the
  copy right.
- Test (`system/test_agc_cb.c`, 17 more checks, 51 in all): the three console rows (dwords 0-5
  and 7), title A's call decoded with the kernel's field positions, a 2-byte range across a block
  boundary, engine 1, the five stops. Control: one console word changed gives exactly one
  mismatch. Title A's second acquire adds 6 (95 in all): `0x7fc0` kept, the whole range from
  `0x100`, GCR `0x380`, the stops on bit 0 and on `~0` from `0x200`, and a control that `~0` from
  `0x1ff` does not stop.

## sceAgcCreateShader

- Signature: `int f(Shader **dst, void *header, const void *code)` (Kyty `Graphics.cpp:1432`, AnyPS5
  `Shader/src/CreateShader.cpp:14`, prosper `src/hle/graphics/hle_agc.cpp:1700`). OpenAGC has only
  a stub that returns 0 and writes nothing.
- **The header** is the SDK's `Shader` object in the title's memory, the same layout in all three
  (prosper checks it against its titles' blobs): `0x00 '1234'`, `0x04` version `0x18`, `0x08`
  user_data, `0x10` code, `0x18` CX registers, `0x20` SH registers, `0x28` specials, `0x30` / `0x38`
  input / output semantics, `0x40` header size, `0x44` code size, `0x48` embedded constant buffer
  size, `0x4c` target, `0x50` input count, `0x54` scratch, `0x56` output count, `0x58` specials
  size, `0x5a` type, `0x5b` CX count, `0x5c` SH count. Its pointers are stored relative to their
  own address (`ptr += &ptr`, null stays null), and so are user_data's direct-resource pointer and
  four sharp-resource pointers.
- **What it does** (all three): relocates those pointers in place, stores `code` at `0x10`, writes
  the code's address into the shader's program register pair, and answers 0 with `*dst = header`.
  The pair by type (AnyPS5's type numbers: 0 compute, 1 pixel, 2 geometry, 3 hull, 4 / 5 the
  front halves, 6 / 7 the back halves, 8 fetch; Kyty agrees for 1 and 2): `COMPUTE_PGM_LO` 0x20c,
  `SPI_SHADER_PGM_LO_PS` 0x8, `_ES` 0xc8, `_LS` 0x148, the registers mesa programs for those
  stages on GFX10 (`gfx10.json`; radv puts the merged geometry stage at `PGM_LO_ES` and the merged
  hull stage at `PGM_LO_LS`), each followed by its `PGM_HI` (MEM_BASE, bits 0-7). Kyty and prosper
  write the address over the header's value; AnyPS5 adds the header's value to it as an offset.
- **The halves** (types 4 / 6 geometry, 5 / 7 hull): a front half carries no program register
  and its code ends by jumping to `s[6:7]` (AnyPS5 `ShaderFusion.cpp:131`: `s_setpc_b64 s[6:7]`
  `0xbe802006` or `s_swappc_b64 null, s[6:7]` `0xbefd2106`); a back half's address goes to
  `SPI_SHADER_PGM_LO_GS` 0x88 (type 6) or `_HS` 0x108 (type 7), AnyPS5's mapping, and when the
  halves are fused the front's address goes to `PGM_LO_ES` / `_LS`. For that to work the hardware
  must start a merged wave with `PGM_LO/HI_GS` in `s[6:7]`. Mesa declares s6 and s7 of a merged
  stage's 8 system SGPRs "unused" on GFX9-10 (radeonsi `gfx/si_shader_args.c:321-322`) and, on
  GFX11, reads `PGM_LO/HI_GS` as `s[0:1]` (`si_descriptors.c:2873`): consistent, but not a
  statement about GFX10. **Not measured on gfx1013**; the board test is in `TODO/part3-queue-history-optional.md`.
- **Title A**: its first shader on the board is type 2, 288 bytes of code, target `0xe`, 10 CX and
  6 SH registers, no semantics; the header matched `'1234'` / `0x18` and held 0 in its program
  register, so the three references give the same result. At start-up it creates 52 shaders
  (`20261107-191530-system`): 23 compute, 24 pixel, 3 geometry, one front half (type 4) and one
  back half (type 6). Every header's program register held 0. The SH registers the headers carry
  (logged): `PGM_LO/HI`, `PGM_RSRC1/2` of the stage, and two entries at offset 0x80
  (`SPI_SHADER_PGM_CHKSUM_GS` in `gfx10.json`) whose values look like checksums; the compute
  shaders carry `COMPUTE_PGM_LO/HI`, `COMPUTE_PGM_RSRC1/2` (0x212-0x213), 0x22a twice, 0x228 and
  `COMPUTE_NUM_THREAD_X/Y/Z` (0x207-0x209). The front half's code holds `0xbefd2106` (`s_swappc_b64
  null, s[6:7]`) at byte `0xdc` of `0x210` (the rest is its trailer), as AnyPS5 describes; the back
  half carries both `PGM_LO_ES` and `PGM_LO_GS` at 0, and Ariel writes `PGM_LO_GS` only.
- Ariel (`system/libs/agc_shader.c`): as described. The run stops, with a message, on a null
  argument (title A's wrapper refuses these first), another magic or version, code not 256-byte
  aligned or above 48 bits, a code size of 0 or not in whole dwords, a type above 8, a missing
  program register or high half, and a program address already in the header (overwrite or
  offset: not known). Types 4, 5 and 8 get no program register (AnyPS5). The first 64 shaders are
  logged with their SH registers, and for a front half where its jump to `s[6:7]` is.
- Not done here: the code must be visible to the GPU where it lies (option 5A); the shader object
  is not copied or registered anywhere (the console's own bookkeeping, if any, is not known).
- Test (`system/test_agc_shader.c`): a header built from the layout above, with self-relative
  pointers: every pointer relocated (null sharp pointers left null), the code bound, `PGM_LO` =
  code >> 8 and `PGM_HI` MEM_BASE = code >> 40 with its other bits kept, the object being the
  header; types 0, 2, 3, 6, 7 patched at their register, type 4 untouched; eight stops (among them
  a back half with only `PGM_LO_ES`). Control: one expected address changed gives exactly one
  mismatch.

## sceAgcCreatePrimState

- Signature: `int f(ShaderRegister cx[2], ShaderRegister uc[3], const Shader *hs, const Shader
  *gs, u32 primType)` (OpenAGC `game_compat.c:1188`, "FW 5.50 @ 0xe2d0", reconstructed from the
  SPRX; AnyPS5 `Shader/src/PrimState.cpp:29`; prosper `hle_agc.cpp:2023`).
- The geometry shader's specials block (the header's `0x28`), the same in the three: `{offset,
  value}` pairs at `0x00` GE_CNTL, `0x08` VGT_SHADER_STAGES_EN, `0x20` VGT_GS_OUT_PRIM_TYPE, `0x28`
  GE_USER_VGPR_EN (`0x10-0x1f` OpenAGC leaves unnamed; AnyPS5 reads a dispatch modifier, the
  user-data range and a draw modifier there).
- What it fills: `cx[0]` the stages pair; `cx[1]` the shader's GS output pair when the stages
  enable a GS (`GS_EN`, bit 5, `gfx10.json` VGT_SHADER_STAGES_EN), else `{0x29b
  VGT_GS_OUT_PRIM_TYPE, the output of primType}`; `uc[0]` GE_CNTL, `uc[1]` GE_USER_VGPR_EN, `uc[2] =
  {0x242 VGT_PRIMITIVE_TYPE, primType}` (offsets: mesa `gfx10.json` 0x28a6c, 0x30908). The output of
  each primitive type, with its source, is in `research/clean-room/agc-shader-facts.md` section 2 (Amended
  2026-12-22: it replaces the table that was here). The types with no name stop the run. The
  **rectangle list (17)**, since 2026-12-26: 3 (RECTLIST) when the stages have PRIMGEN_EN (bit 13), 2
  without (Mesa 26.2.6 `radv_pipeline_graphics.h:216-217`, `gfx10.json:930`); the board drew it so
  (that file, section 7, T1). Both arrays null: 0 and nothing written. The pairs are copied with the offsets
  the header holds (AnyPS5 refuses other offsets for three of them).
- **Title A** calls it after each geometry shader with a null hull shader and primType 4 (a
  triangle list).
- **Title I** (2026-12-26) has nine call sites, all with a null hull shader. Two use 17, each for a
  draw of 3 vertices: its rectangle pass (`eboot.bin+0x1baa440`, six callers, among them its context-state
  passes) and its target clear (`+0x1bceff0`). The first uses the title's own built-in shader
  (`+0x26ce140`, code `+0x26da500`, not a fused one): three corners from the vertex index, `exp prim v0`
  as the GPU hands it (PRIMGEN_PASSTHRU_EN), stages 0x02002000, no GS_EN, GE_CNTL 0x7640 with
  ES_VERTS_PER_SUBGRP 59, which the rule below lowers to 0x6c40. RADV applies the same rule to its
  own rectangle lists (GE_CNTL 0xf680 with 128). The 568 other whole geometry shaders in the executable
  with no GS_EN have PRIMGEN_EN and the passthrough too, so none reaches the 2.
- **With a hull shader** (title D, the first, 2026-11-22; the title's call path and how the
  references differed then: `research/libSceAgc-tessellation-notes.md`). Amended 2026-12-22: the rule
  and its sources are `research/clean-room/agc-shader-facts.md` F4 to F7. The hull shader's
  specials block is read with the same layout. `cx[0]` is the geometry shader's stages pair with the
  hull shader's stages OR-ed into the value; `cx[1]` the geometry shader's GS output pair when its own
  stages have GS_EN, else the **hull** shader's; `uc[0]` the geometry shader's GE_CNTL; `uc[1]` the
  **hull** shader's GE_USER_VGPR_EN; `uc[2]` as without one.
- Ariel (`agc_shader.c`): as described. The calls with a hull shader are counted: an `[agc] prim
  state N with a hull shader` line for the first 8, and a `[run] sceAgcCreatePrimState` line in
  `--run-for`'s summary. Named stops (the console's answer is in no source): a null geometry shader
  or specials, a hull shader without specials, and GS_EN in the hull shader's stages but not in the
  geometry shader's. The shader types are not tested: title D's inline wrapper
  (`eboot.bin+0x4ec0`) answers `0x8a6c0008` / `0x8a6c000a` itself before the import.
- **Ariel's one change to a value (since 2026-12-11, `sdk/PROPOSAL-ge-cntl-vert-grp.md` 1A; not the
  console's):** `uc[0]`'s GE_CNTL takes Mesa's GFX10 rule (Mesa 26.2.4 radeonsi
  `gfx/si_state_shaders.cpp:1300-1316`, RADV `radv_cmd_buffer.c:3282-3293`). With no hull shader,
  no HS_EN in the geometry shader's stages, `uc[0]` at GE_CNTL's offset (uconfig `0x25b`, mesa
  `gfx10.json` 0x3096c) and the shader's context registers holding VGT_GS_ONCHIP_CNTL (`0x291`,
  0x28a44): when ES_VERTS_PER_SUBGRP (bits 0-10) is not 256, is above 5, and VERT_GRP_SIZE (GE_CNTL
  bits 9-17) is above ES - 5, VERT_GRP_SIZE becomes ES - 5, every other bit kept. Logged once per
  (old, new) pair (`[agc] GE_CNTL 0x8040 -> 0x7640: ...`); without VGT_GS_ONCHIP_CNTL the value is
  left and that is logged once. Title F: 0x8040 with ONCHIP 0x10020040 (ES 64) -> 0x7640. The same
  value reaches `sceAgcLinkShaders`' primitive pairs. The command-buffer walk prints once a
  non-tessellated draw whose buffer wrote GE_CNTL and VGT_GS_ONCHIP_CNTL with the rule broken
  (`agc_submit.c` `vert_grp_check`, no stop). Why: `docs/PS5-ALIGNMENT.md`, "Known deviations".
- Test (`system/test_agc_shader.c`): the five pairs from a specials block written in the test, the
  output of each primitive type 0 to 23 on create and on update (six of them stop), the shader's own
  pair under `GS_EN`, the stop for no geometry shader. With a hull shader (primType 9; the geometry
  shader's pair 3, the hull's 1, the type's 2, so the source of `cx[1]` shows): GS_EN in neither, in
  the geometry shader's stages and in both, each with the five pairs; GS_EN in the hull's alone
  stops; each array alone; one specials block for both shaders; the stops for a hull shader without
  specials and for one with no geometry shader. Controls: `AGC_SHADER_MUTATION` 29 (that stop
  removed) and 30 (the type stops removed), each failing its named check.
  The VERT_GRP_SIZE rule: title F's values -> 0x7640, the other GE_CNTL bits kept, ES 6 -> 1;
  unchanged with a hull shader, with HS_EN, with ES 256, with ES 5, with VERT_GRP_SIZE at or below
  ES - 5, with no VGT_GS_ONCHIP_CNTL and with another first offset; through `sceAgcLinkShaders`
  too; title F's line logged once (`check-agc-shader`). Control: `test_agc_shader_m35` leaves the
  value unchanged and fails the 8 "vert grp:" checks of the rewritten values.
  `test_agc_submit` (`vert_grp_tests`): the walk's line once for a buffer that loads 0x8040 and
  draws twice; none for 0x7640, none without VGT_GS_ONCHIP_CNTL in the buffer.

## sceAgcCreateInterpolantMapping_10000

- NID `dbOlWdppb4o`; the name is AnyPS5's, derived from the NID (`docs/dev/debt/libSceAgc.md:26`).
  Signature: `int f(ShaderRegister regs[32], const Shader *gs, const Shader *ps)` (AnyPS5
  `Shader/src/InterpolantMapping.cpp:164`; OpenAGC `src/game_compat.c:1673`,
  `sceAgcUnknownDbOlWdppb4o`). It wires each pixel shader input to the producing stage's output
  with the same semantic: one `{offset, value}` pair per input whose value is an
  SPI_PS_INPUT_CNTL_n word, then entries up to 32.
- **Title A** (`eboot.bin+0x3a5610`, its wrapper): a null `regs` answers `0x8a6c000a`, and so does a
  pixel shader without a geometry shader; a geometry shader of a type other than 2, or a pixel
  shader of a type other than 1, answers `0x8a6c0008`; otherwise it jumps to the import. A null
  pixel shader with a geometry shader reaches the library. The caller (`eboot.bin+0x11b0f6c`)
  allocates the 32 pairs (256 bytes), ignores the result and keeps the array in a cache in its draw
  state (`+0x340`); it imports `sceAgcDcbSetCxRegistersIndirect`, the writer that takes such arrays.
- **The semantic word** (AnyPS5 `SceShaders.hpp:53` `ShaderSemantic`; OpenAGC
  `include/agc_shader.h:189-195`): bits 0-7 semantic, 8-12 hardware slot (AnyPS5 8-15, then masked
  to 5 bits), 20-21 the f16 halves (1 low, 2 high, 3 both), 22 flat, 24 custom, 28-29 the default,
  30-31 the high half's default.
- **The value**, read against the register's fields (mesa `gfx10.json` SPI_PS_INPUT_CNTL_0: OFFSET
  0-5, DEFAULT_VAL 8-9, FLAT_SHADE 10, FP16_INTERP_MODE 19, USE_DEFAULT_ATTR1 20, DEFAULT_VAL_ATTR1
  21-22, ATTR0_VALID 24, ATTR1_VALID 25). Without f16: OFFSET bit 5 (use the default) when nothing
  produces the semantic or the input is custom, DEFAULT_VAL = the default. With f16: ATTR0/1_VALID
  from the halves, FP16_INTERP_MODE, OFFSET bit 5 when the low half (high half, for a high-only
  input) is not produced by both, USE_DEFAULT_ATTR1 when the high half is not (not for high-only),
  DEFAULT_VAL_ATTR1 = the high default, DEFAULT_VAL = the low default, or the high one for a high-only
  input. When produced: OFFSET |= the producer's slot, FLAT_SHADE when the input is flat or custom.
- **Where the references differ** (no console measurement in either; what Ariel does, and why, is
  below the table):

  | | OpenAGC 3c7e807 | AnyPS5 6c1efc7 |
  |---|---|---|
  | Stated source | "recovered from the FW 11.60 create/update interpolant export pair" (`game_compat.c:1497`) | name from the NID; no source for the values |
  | Offsets | `0x10000000 + n`, "raw CX indirect-register descriptors, not decoded SPI_PS_INPUT_CNTL register offsets" (`:1444`) | SPI_PS_INPUT_CNTL_0 + n, context `0x191 + n` (`ShaderUtils.cpp:164`) |
  | DEFAULT_VAL with a low f16 half (modes 1, 3) | the high default | the low default |
  | A null pixel shader | an error | the 32-entry identity |

  prosper (3ea5cb9, `hle_agc.cpp:626-645`, `2086-2105`) writes `0x10000000 + n` for one title and
  SPI_PS_INPUT_CNTL_0 + n for another; it says it does not interpret the descriptors.
- **Ariel** (`agc_shader.c`; amended 2026-12-22, the rules and their sources are
  `research/clean-room/agc-shader-facts.md` F16 to F19): the values as above. DEFAULT_VAL is
  the first attribute's default, which is the low half's (mesa `gfx10.json`; RADV's use of the two
  attributes), so it takes the low default, except in an input of the high half alone. **The offsets
  are SPI_PS_INPUT_CNTL_0 + n (context `0x191 + n`)**, Kyty's too, because the board's command
  processor reads the array as it lies: the
  title hands it to `sceAgcDcbSetCxRegistersIndirect`, LOAD_CONTEXT_REG_INDEX in its
  offset_and_data form, whose pairs hold offsets relative to the context register space (see
  that section; measured on the board, `20261107-213039-phase3`). The entries past the inputs are
  `{0x191 + n, n}`.
  A null pixel shader gets the identity and is logged (title A ignores the result, and a draw
  without a pixel shader reads no interpolants). Stops: no array, more than 32 inputs, inputs
  without a producing shader, a count without its table.
- Test (`system/test_agc_shader.c`): ten inputs of the test's own, worked out by hand (each half
  alone, both, 32 bits; produced in full, in part or not at all; flat, custom, defaults that differ
  between the halves), the low half's default on its own case (`0x01380020`), the identity with no
  inputs and with no pixel shader, every offset `0x191 + n`, the stops; controls: one expected value
  changed gives exactly one mismatch, and `AGC_SHADER_MUTATION` 4 to 9, each failing its named check.
