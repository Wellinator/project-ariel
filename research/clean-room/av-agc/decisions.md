# libSceAgc clean-room specification: what needed a source, and what was decided

Part of the [libSceAgc clean-room specification](../av-agc.md) (index; the section numbers are the
whole specification's).

## 4. Constants and tables

Console or public facts: the opcodes, register offsets and fields above (Mesa / PAL / kernel, as
cited); the frames and dword-1 values of the rows (prosper, rank 4); the GetSize values; the
semantic-word layout (rank 5); the error codes (rank 6, corroborated rank 2); the
`_10000` value rules (OpenAGC, rank 4); the waves rule (OpenAGC, rank 4).

**Needs a source or Ariel's own choice** (AnyPS5-only or no source; the main session decides):

- **N1** Types 6 / 7 -> SPI_SHADER_PGM_LO_GS / _HS (AnyPS5's mapping; title A's type-6 header holds
  a PGM_LO_GS pair, rank 2). Recommendation: keep, as Ariel's choice backed by that header; the
  `s[6:7]` board test decides it.
- **N2** Which RSRC2 bits the fused stage takes from the front half (USER_SGPR, USER_SGPR_MSB, and
  OC_LDS_EN for geometry) and that the comp counts and VGPRS take the larger (AnyPS5's merge set).
  Recommendation: the requirements of 3.5 as Ariel's own reading of the fields; SPI_SHADER_PGM_
  CHKSUM_HS (two entries in a hull half; AnyPS5 copies the front's) stays the back half's: a
  checksum has no effect on execution, so no merge.
- **N3** SHARED_VGPR_CNT of the fused stage. AnyPS5 derives it from both halves' totals by a
  formula of its own (the audit: a heuristic, not ABI). Recommendation: the larger of the two
  halves' SHARED_VGPR_CNT, with VGPRS the larger of theirs: the allocation then covers each half's
  plain plus shared VGPRs (never fewer than either half was compiled for). A behaviour change for
  fused stages (no title has fused on the board yet); listed in the step's commit.
- **N4** The second form of the waves (AnyPS5's: the larger count, at least 1) and the counter of
  calls where it differs. Recommendation: drop both; OpenAGC's form alone.
- **N5** The result's `user_data`. AnyPS5 keeps it for geometry, clears it for hull. Sony's wrappers
  clear it after every answer but `0x8a6c0008` (rank 2). Recommendation: null for both stages.
- **N6** The 32-bit wait frame's tag (AnyPS5: `0xc801 << 16 | address bits 32-47`) and its operation
  encoding (AnyPS5: bits 0-1 -> ENGINE_SEL 8-9, bits 2-3 -> OPERATION 6-7, up to 0xf). No console
  row. Recommendation: keep `0xc801` (the patch functions' checker and `test_agc_cb` require it; the
  console's `0xc802` for the 64-bit wait and `0xc800` for the close make it the natural value; the
  board's CP ignores the tag's value); encode the operation as the console's 64-bit row shows (bit
  0 -> ENGINE_SEL bit 8, bits 1-2 -> OPERATION 6-7) for both sizes, an operation past 7 stops.
  Titles seen pass operation 0 (A, C), so neither choice changes their words.
- **N7** The poll interval. AnyPS5: `pollCycles >> 4`, a stop past 16 bits. Kyty's DcbWaitRegMem:
  `pollCycles / 40`. The console's measured AcquireMem writes `pollCycles / 40` clamped to `0xffff`
  (`agcbuild_AcbAcquireMem_a`: `0x44444444` -> `0xffff`, kept in `agc_cb.c`), and the Dcb wait row
  shows `0xffff` from an undefined stack value (a clamp, not a stop). Recommendation: `/ 40`,
  clamped to `0xffff`, no stop. Changes `test_agc_cb` "wait 32 ... poll 0x40 >> 4" (4 -> 1) and
  title A's word (400: 25 -> 10).
- **N8** An address not aligned to the wait's width. Today a stop. The console wrote the tag with
  the raw address and the wait's address field with the low bits cleared (rows b of both forms).
  Recommendation: follow the console (tag as given, wait address with the low 3 bits (64-bit) or 2
  bits (32-bit) cleared, no stop); `test_agc_cb` can then take the console's row b word for word
  (address 5) and its "an unaligned address stops" check becomes a check of the cleared bits.
- **N9** DMA_DATA dword 6 bit 31. AnyPS5 puts `writeConfirm` there as given; Mesa names the bit
  DIS_WC ("disable write confirm"); the Dcb rows b and c show some stack argument reaching bit 31.
  Recommendation: keep `writeConfirm` at bit 31 as given, marked rank 6 (no title call with 1 is
  recorded).
- **N10** Dcb COPY_DATA ENGINE (bit 30) = `src` bit 0 (AnyPS5; no row has an odd `src`).
  Recommendation: keep: the Dcb selectors are shifted by one bit on the console, and the console's
  wait row shows the same SDK convention (the argument's bit 0 is the engine).
- **N11** COPY_DATA with SRC_SEL 5 (immediate), a 32-bit item and an immediate above 32 bits: AnyPS5
  refuses; Ariel stops today (`test_agc_cb` lot 12b stops 5 and 7). Recommendation: no stop, write
  the 64 bits as given (the CP reads the low dword for a 32-bit item; every measured writer masks or
  writes, none refuses); the two `test_agc_cb` checks become checks of the written words.
- **N12** `_0100`'s two differences from `_10000` (rank 6). Recommendation: keep them, rank 6 noted.

## 7. To decide (recommendation first; the main session decides)

1. N6: tag `0xc801` kept; operation as the console's 64-bit row for both sizes (alt: AnyPS5's split).
2. N7: poll `/ 40` clamped to `0xffff` (the console's AcquireMem, Kyty; alt: `>> 4` and a stop).
3. N8: unaligned wait addresses as the console wrote them (alt: the stop of today).
4. `sceAgcDcbWaitRegMem` size past 1: null, nothing written, as the console (today a stop; a fix).
5. N3: fused SHARED_VGPR_CNT the larger of the halves'. N2 / N5: 3.5's requirements, CHKSUM_HS the
   back half's, `user_data` null. N4: drop the second waves form and its counter.
6. N9 / N10 / N12 keep (rank 6 noted); N11 no stop; N1 keep until the `s[6:7]` board test.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written. Behaviour change listed in the implementer's commit: sceAgcDcbWaitRegMem answers null for a size above 1, as the console row shows, instead of stopping; title A's poll word changes from 25 to 10. PGM_LO_GS / HS for types 6 and 7 stay until a board test (queued for the author's batch with the fusion run). The PM4 citations must be checked by the implementer against the packet definitions already in sdk/include/ariel. The agc_defaults tables are untouched here: they wait for the author's decision.

**Decided 2026-12-22 (main session, at the review of the 2026-12-22 commit):**
- **WAIT_REG_MEM operations (3.6).** AMD PAL's `gfx9_plus_merged` PM4 headers list OPERATION 1 on the ME
  and 2 on the PFP as undefined, and OPERATION 1 on the PFP as a write, wait, write on registers, whose
  address dwords can be register offsets: it may hang the GPU. The writer keeps encoding what the
  console's row shows. At submission (`agc_submit.c`) a WAIT_REG_MEM or WAIT_REG_MEM64 with an operation
  other than 0 stops the run by name, with the operation, the engine and the address, until it is
  measured. Known titles pass 0. This replaces W3 of `sdk/PROPOSAL-compute-queue/amendment-2.md` (left on
  the GPU and counted).
- **Fusion and scratch (3.5).** Both fused forms, hull included, take the larger
  `scratch_size_dw_per_thread`; RSRC2's SCRATCH_EN stays the back half's. A front half with SCRATCH_EN
  set (bit 0 of its own RSRC2_GS / RSRC2_HS) over a back half with it clear would run without scratch, and
  whether the console sets the bit is not known: that pair stops the run by name, before anything is
  written.
