# libSceAgc specification: the first form of the shader fusion, and the occlusion counts (title I)

Part of the [libSceAgc specification](../libSceAgc-spec.md) (index). Written 2026-12-23 for title I
(AGC version 7, SDK 1.00). Read from the title's code, not from a run. The occlusion event is
measured on the board (2026-12-24, below); the fusion is not.

Sources: title I's own code (level 2); Linux `nvd.h`; Mesa 26.2.6 `src/amd`; PAL (MIT, GPUOpen-Drivers/pal
`c5e80007`, `src/core/hw/gfxip/gfx9`), read, nothing copied. *The module* is the libSceAgc of title D's
backup, read as a check (`docs/DECISIONS.md` 2026-12-22): probably the console's, not proven.

## sceAgcFuseShaderHalves (`nApJjpKNBl4`)

`int sceAgcFuseShaderHalves(struct agc_shader *result, const struct agc_shader *front, const struct
agc_shader *back, void *room)`: the form before `_0200` (`lots-12c-12d.md`, "Lot 12d-2"). Ariel:
`system/libs/agc_shader.c`, one merge for both forms.

- **The call** (one site, level 2). The title loads the halves as types 4 and 6, asks
  `sceAgcGetFusedShaderSize_0080` for the room, allocates it (none for a size of 0) and calls with
  result, front, back, room, only when both halves exist. On `0x8a6c0008` it goes on; on any other
  answer it clears the result's `user_data` (+0x08) first. A result of type 2 then goes to
  `sceAgcCreateInterpolantMapping_0100` with the pixel shader. So the arguments, the structures and the
  refusal are `_0200`'s, and the wrapper is the one titles A, B and C put around `_0200`.
- **The room's alignment**: the title uses the size import's second field as a power of two (1 << 4 = 16
  bytes). Ariel's 4 serves that reading and the one in bytes.
- **What differs from `_0200`**: the result's `user_data`. The module's first form leaves the front half's,
  its `_0200` form null. Ariel does the same, on the module's word alone: the title's clearing of the field
  is no evidence, since the wrappers around `_0200` clear it too. Title I cannot see the difference.
- **The module's two forms otherwise**: same arguments, pairs of types, wave-size bits, refusal, VGPR
  component counts, USER_SGPR and OC_LDS_EN. SHARED_VGPR_CNT is the larger of the halves in the first
  form, Ariel's rule; its `_0200` form computes the count from each half's own and shared VGPRs together.
- **Where Ariel's merge differs from the module in both forms** (older choices of lot 12d-2, not changed
  here: a module alone does not change a value): the module takes the front half's two
  SPI_SHADER_PGM_CHKSUM values; leaves `code`, the input semantics and the scratch size the back half's;
  merges geometry in place with no room, where Ariel stops; and has already written the result's header
  when it refuses for the wave size, where Ariel writes nothing.
- **Stops**, by the called form's name: as `_0200` (`lots-12c-12d.md`).
- Test (`test_agc_shader`, "first form"): for both stages the registers equal `_0200`'s, whose words are
  worked out by hand; the header equal once `user_data` is cleared, and not before (the control); the two
  refusals; the stops with a control. Mutant 32 gives the result a null `user_data`.

## The occlusion counts: PIXEL_PIPE_STAT_DUMP (event 0x39)

- **What title I does** (level 2): an occlusion query of 16 pairs of 64 bits. Begin: `sceAgcDcbWriteData`
  clears the 256 bytes, then `sceAgcDcbEventWrite(buf, 0x39, base)`. End: `sceAgcDcbEventWrite(buf, 0x39,
  base + 8)`. Reading, on the CPU: when bit 63 is set in **all 32** words, the sum of end less begin;
  otherwise the result is not ready. All its other `Dcb` event types are immediates and none is 0x38: the
  title relies on the system for the set-up.
- **The packet**: EVENT_WRITE of 4 dwords, `0xc0024600`, `0x139`, the address low, the address high.
  `nvd.h` gives EVENT_INDEX 1 to "ZPASS_DONE, PIXEL_PIPE_STAT_*"; PAL's `PM4_ME_EVENT_WRITE` has the
  layout, and `gfx9OcclusionQueryPool.cpp` writes 0x39 at begin and end on every generation it drives,
  GFX10.1 included. Mesa writes the same words from GFX11 on and ZPASS_DONE (0x15) before
  (`radv_query.c`). Event 57 is in `gfx10.json`. The module writes the same words (it drops the
  address's low 3 bits; Ariel stops on them). No console row.
- **The set-up**: PIXEL_PIPE_STAT_CONTROL (0x38, index 1) with a 64-bit word: COUNTER_ID bits 3-8, STRIDE
  9-10 (2 is 128 bits), INSTANCE_EN from bit 11, one bit per render backend (`sid.h`, PAL's
  `PixelPipeStatControl`). PAL writes it in every graphics queue's preamble: count 0, 128 bits, the enabled
  backends, "to emulate the deprecated ZPASS_DONE". Mesa writes it on GFX11 and later only.
- **Ariel**: `ariel_agc_pixel_pipe_stat` (`agc_submit.c`) writes it at the end of the system's graphics
  preamble, for every title, with the kernel's `enabled_rb_pipes_mask` (the BC-250: `0xffff`, 16 backends,
  `docker/mesa/gfx1013_device.inc`): `0xc0024600 0x138 0x07fffc00 0`. That the PS5's system writes this
  word is an inference from the title's layout and PAL. The submission walk checks that the 16 results of
  a dump (248 bytes from its address) are GPU-visible.
- **Not the same as PAL**: PAL drops its preamble when the context has not changed; Ariel writes its own on
  each submission, so the control word can fall between a query's two dumps. The counters' reset is another
  event (0x3a), so no lost counts are expected; the board test has a case for it.
- **Not only title I**: five other titles' executables have two call sites with 0x39 (one with the same clear
  and `base`, `base + 8`). They stopped there by name and now go on. No retail executable read passes 0x15
  (ZPASS_DONE) as an immediate; a few have one call whose type was not resolved.
- **Sizes**: `sceAgcDcbEventWriteGetSize(0x39)` is 16, the packet's.
- **Stops**: 0x39 to address 0 or off 8 bytes; 0x38 from a title (that the argument is the control word is
  the module's and AnyPS5's reading alone, and no title asks); 0x38 and 0x39 on the compute queue (PAL
  lets it sample the pipeline statistics only). The writers stop; the submission walk does not: a raw 0x38 on
  graphics, or either event raw on compute, would pass it (no executable read has raw packets).
- Tests: `test_agc_cb` (the words, the size, the stops and a control; mutants 20, the index, and 21, the
  address's high half); `test_agc_submit` "occlusion" (the control word and a changed mask; a begin and an
  end at the last place that fits; past it; a wrong length and the same length of another event).
- **On the board** (2026-12-24, gfx1013, `tests/plans/graphics-pixelpipe.tests`, the first GPU tests after a power
  cycle, only the launcher before them; 12 of 12 cases, no kernel message):
  - The dumps **without the set-up write nothing**: 0 of 32 words. With the control word: bit 63 in all 32 and
    the exact count (215040), the 16 backends' counts equal to ZPASS_DONE's for the same draw.
  - **The control word's state outlives its submission and its process**: the case without a set-up, repeated
    after the others, wrote all 32 words and the exact count.
  - ZPASS_DONE is not disturbed: exact without and with the control word in the submission.
  - Exact too with a second control word, and with a submission boundary and the system's preamble
    (CLEAR_STATE included), between the two dumps; 0 for a draw that fails the depth test; half for half.
  - The public defaults' DB_COUNT_CONTROL (0x11000102) gave the exact count on the unaligned rectangle
    (206664), HTILE off; with HTILE on it is not measured.
  - Not measured: a backend that never writes (title I's query would not be ready for ever), a title. Also a
  short run of a title that already works, since every title's preamble has the new packet.
