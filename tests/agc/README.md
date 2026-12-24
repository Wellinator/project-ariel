# Part II: PS5 compatibility research

The question (`PROJECT.md`, Part II): how native is a PS5 title's code on the BC-250? The input is
a title the author owns, in decrypted form, kept only in `private/` (never versioned or
published). Only counts and conclusions are written here and in `research/A-report.md`.

Decided 2026-11-07 (`docs/DECISIONS.md`): the macro goal first. Part II starts now; the Phase 5
performance follow-ups wait for the polish phase.

## The tools

- `tools/ps5scan/ps5scan.py imports EBOOT`: the SELF container's ELF, its modules, libraries and
  imported symbols per library.
- `tools/ps5scan/ps5scan.py shaders FILE [--disasm] [--extract DIR]`: the AGC shader headers in
  FILE, their code, the SH registers they set, the gfx1013 decode rate (llvm-mc, run inside
  `ariel-mesa`), and the extraction of each shader's header block and program under `private/`.
- `tests/agc/agc_cs`: one extracted compute shader run through the SDK.

The formats and their sources are in the header comment of `ps5scan.py`. In short: the SELF and
the dynamic section as Kyty reads them (level 3; the PS5's SELF magic `54 14 f5 ee` differs from
the PS4's, the layout is the same: observed); the shader header is AnyPS5's `struct Shader`
(AnyPS5 `6c1efc7`, level 3: magic "1234", version 0x18), whose pointer fields hold offsets
relative to the field itself in the file, with the code of a run of headers right after the run,
one program every 256-byte boundary, each followed by an `sl00` footer (observed).

## Step A, first title (2026-11-07)

`research/A-report.md` has the numbers. The main ones: 36 modules, 663 imported symbols over 38
libraries (`libSceAgc` 68, `libSceAgcDriver` 9); 557 AGC shader headers in the executable, 515
of them matched to their code (all compute); **99.85 % of the program words decode as gfx1013**
(LLVM 22.1.8): of the 452 words that do not, 448 are a data table after the last `s_endpgm` of
four shaders, and 4 are two instructions of one form, `v_mov_b32` SDWA with `abs` on the source
(`7e3402f9 0026061e`), which LLVM refuses for gfx1013. **Every other instruction decodes.** What
the hardware does with that form is not observed yet (its two shaders have not run).

The 515 by signature (`private/work/classify.py`, local): every one 1D (TGID_X, or a single
workgroup); none samples an image; 452 read their resource table from memory (`s_load` through
the table's address in `s[0:1]`), 155 use LDS; 509 wave64, 6 wave32; workgroups of 64 threads
(423), 1 (57), 256 (14), 32 (11), 512 / 1024 (4 each), 4 (2).

## Step B: a title's compute shader on the board (2026-11-07)

`agc_cs --hdr F.hdr --code F.code [--copy N] [--no-dispatch]` parses the header (type 0 =
compute), derives the SDK's shader description from the header's registers
(`COMPUTE_NUM_THREAD_*`, `COMPUTE_PGM_RSRC1/2/3`; field layout `sdk/include/ariel/compute.h`,
Mesa `gfx10.json`), checks that `ariel_cs_rsrc()` computes the same RSRC values, loads the code
with `ariel_cs_load()` and then writes **the header's register values as they are**: the PS5
model, where the driver writes the title's registers and only fills in the code address. The
wave size comes from the header's dispatch modifier (bit 15, `CS_W32_EN`).

The shader run first (index 0351 of the extraction) is the title's buffer copy: 5 instructions
(`v_lshl_add_u32` the element from `TGID_X * 64 + thread`, `buffer_load_dword` through the V# in
`s[4:7]`, `buffer_store_dword` through `s[0:3]`, `idxen`), 8 user SGPRs, 64 x 1 x 1 threads,
wave64. Its resource table (8 dwords: `srt_size_dw` 8) sits directly in the user SGPRs, as a PS5
title writes it. `--copy N` gives it two of the SDK's strided V#s (stride 4, `NUM_RECORDS` N,
`OOB_SELECT` structured).

`tests/plans/agc.tests` (gfx-ok; the two shader files are copied by hand to
`~/ariel-lab/private/gameA/` on the board, since `private/` is not in the deploy package):
**`20261107-115550-part2`, 4/4 PASS**: the header parsed and the code loaded; the control
(`--no-dispatch`) judged wrong in all 1,048,576 dwords (the check sees a shader that did not
run); 64 dwords (one workgroup) and **1,048,576 dwords (16,384 workgroups) copied exactly, the
guard after the destination intact**. So the title's code ran on the BC-250 unchanged, its own
registers, through the SDK.

**Second round** (`20261107-121825-part2`, 10/10 with the first round's four cases): three more of the
title's shaders, each with its control (the same frame without the dispatch is judged wrong in
exactly the dwords the shader must change):
- **0248** and **0021**, the resource table in memory: user SGPRs `s[0:1]` hold the table's
  address; the shader reads a 64-bit offset **relative to the table** (at +0x40 / +0x38) and a
  count (at +0x78 / +0x74), and builds the buffer's V# in SGPRs itself (base = table + offset,
  stride 4 by `s_bitset1_b32 s1, 18`, word 3 0x16204). 0248 writes 0xFFFFFFFF bounded by the
  V#'s `NUM_RECORDS` (the count), 0021 writes 0 bounded by a compare: with N = 65,536 and count
  40,001 both wrote exactly the first 40,001 dwords and left the rest and the guard untouched.
- **0379**, an exclusive prefix sum per 256-thread workgroup, in place: four wave64 waves,
  `ds_write` / `ds_read` through 512 bytes of LDS, two `s_barrier`, DPP `row_shr` and
  `quad_perm` with row masks, `v_permlanex16_b32`, `v_readlane_b32`, `s_bfm_b64` on `exec`. The
  buffer's V# is at +0 of the table. 262,144 dwords (1,024 workgroups) equal to the CPU's sums.

`agc_cs` grew two workloads for these (`--fill`, `--scan`); the table offsets come from reading
each shader's code and are given on the command line, so the program holds nothing of the title.

What the header holds that the SDK does not compute (open, each recorded, none needed by the
copy):
- `RSRC1.SGPRS` = 1 in the title's value; the SDK writes 0 ("unused on GFX10", `compute.h`). The
  title's value is written; the copy is right with it.
- The dispatch modifier 0x21 = `COMPUTE_SHADER_EN | USE_THREAD_DIMENSIONS` (gfx10.json
  `COMPUTE_DISPATCH_INITIATOR`): the SDK dispatches with `COMPUTE_SHADER_EN | ORDER_MODE` and the
  size in workgroups. Whether AGC's dispatch passes threads with `USE_THREAD_DIMENSIONS` is not
  known: a board test when a shader's result depends on it. **Answered for Part III**
  (`--console-dispatch`, `20261107-215017-part2` / `-215103-part2`): with the bit the dimensions
  are thread counts (workgroup counts ran 1/64 of the copy); the console's packet, without the
  SHADER_TYPE bit, runs the copy and the prefix sum right.
- `COMPUTE_SHADER_CHKSUM` appears twice in every header's SH list, with different values; not
  written.
- The isolated headers (41 of the 42 the run rule left) have their blob, program then footer,
  right before the header: `ps5scan` matches 556 of 557 now.

## Step B, graphics: the title's blit drawn through the SDK (2026-11-07)

The headers outside the compute runs are graphics stages (register names from Mesa `gfx10.json`):
type 1 = pixel shader (14: `SPI_SHADER_PGM_*_PS`, and in the context `SPI_SHADER_COL_FORMAT`,
`SPI_PS_INPUT_ENA`, `DB_SHADER_CONTROL`, `CB_SHADER_MASK` ...), type 2 = an NGG vertex shader (3:
the code address in `SPI_SHADER_PGM_LO_ES`, RSRC in the GS registers, and `VGT_GS_ONCHIP_CNTL`,
`GE_NGG_SUBGRP_CNTL`, `GE_MAX_OUTPUT_PER_SUBGROUP`, `SPI_SHADER_IDX_FORMAT`: the SDK's NGG layout),
type 6 = ES + GS (1), type 4 not identified yet (1). Among them, the title's **blit**:
- **0519**, NGG vertex shader, no inputs and no user data: `exp prim` from the hardware's
  passthrough data, then `pos0 = (((id << 1) & 2) - 1, (id & ~1) - 1, 0, 1)`, the corners of a
  full-screen strip for ids 0..3. Its `ES_VGPR_COMP_CNT` / `GS_VGPR_COMP_CNT` are 3 / 3, the
  values the SDK's PS5 VS form already uses.
- **0542**, pixel shader, 16 user SGPRs: `uv = pos.xy * scale + bias` (POS_X/Y_FLOAT inputs, the
  constants by `s_buffer_load_dwordx8` through a V# in `s[12:15]`), `image_sample` 2D (T# `s[0:7]`,
  S# `s[8:11]`), 32-bit RGBA out (`SPI_SHADER_COL_FORMAT` 0x9 = 32_ABGR).

`tests/agc/agc_draw` builds `struct ariel_vs` / `ariel_ps` from SDK blobs used only as templates (for
the device-dependent registers the header does not carry: RSRC3/4_GS, GE_PC_ALLOC), puts the
title's code in their place and writes every register the headers carry as they hold them; the PS
user SGPRs get a T#, an S# and the V# of the constants from the SDK's descriptor calls. The
primitive is a 4-vertex triangle strip (`VGT_DI_PRIM_TYPE` 6) set on the SDK's primitive state.
What the headers' specials hold and the SDK uses instead (printed every run): `GE_CNTL` 0x8040
(the SDK's 0x7640) and `VGT_SHADER_STAGES_EN` 0x02002000, which lacks `ES_EN` 2 and
`MAX_PRIMGRP_IN_WAVE` 2 (the SDK's 0x02012010). By default the SDK's values are used; the title's
own, written as they are, draw right too (below, "The title's own primitive state").

First run: no hang, the controls seen, but 20 % of the pixels still the clear, a different count
each run, in bands at the top and bottom: the read-back CP DMA was in the same IB as the draw and
did not wait for it. Read back in a frame of its own (as `tests/graphics/tex_test.c` does), **`20261107-123243-part2`,
15/15: the title's blit drew 640x360, 1920x1080 and 2560x1080 targets, every pixel equal to its
texel bit for bit**, the last with a real image as the texture (the title's own key art, scaled
and centered on the PC, `private/` only); the controls: no draw (every pixel the clear) and the
constants doubled (230,391 of 230,400 pixels differ).

On screen, **`20261107-124029-part2-kms`, 2/2** (`tests/plans/agc-kms.tests`, `agc_draw --kms`, the
author's window): the same draw into the two 2560x1080 scanout buffers, flipped by KMS, 1201 flips
in 20.02 s (60.0 per second, the mode's 59.978 Hz). Frame 0 and the last frame right in every
pixel, the spot check right on all 1201 frames before their flip, the scanout check saw our
buffers on the CRTC; the author saw the key art upright, centered, sharp, no flicker. The control
(no draw, 5 s) was seen on 301 of 301 frames. No kernel messages.

### The title's own primitive state (2026-11-07)

The title imports `sceAgcCreatePrimState` (the NIDs resolved, `research/A-report.md`). AnyPS5
`6c1efc7` `core/libs/prx/libSceAgc/Shader/src/PrimState.cpp` (level 3) builds its output from the
headers' specials unchanged: context `VGT_SHADER_STAGES_EN` (ORed with the HS's when there is one)
and `VGT_GS_OUT_PRIM_TYPE`, uconfig `GE_CNTL`, `GE_USER_VGPR_EN` and `VGT_PRIMITIVE_TYPE`. So the
title's command stream is expected to carry `VGT_SHADER_STAGES_EN` 0x02002000 (fields, Mesa
`gfx10.json`: `PRIMGEN_EN`, `PRIMGEN_PASSTHRU_EN`; `ES_EN` 0, `MAX_PRIMGRP_IN_WAVE` 0) and
`GE_CNTL` 0x8040 (`PRIM_GRP_SIZE` 64, `VERT_GRP_SIZE` 64), where the SDK writes 0x02012010
(`ES_EN` 2, `MAX_PRIMGRP_IN_WAVE` 2) and 0x7640 (`VERT_GRP_SIZE` 59). `agc_draw --prim
title-ge|title-stages|title` writes the title's values: **`20261107-125227-part2`, 5/5: the blit
right in every pixel at 1920x1080 with each and with both, no hang, no kernel message.** So on
gfx1013 an NGG passthrough draw needs neither `ES_EN` nor `MAX_PRIMGRP_IN_WAVE` (observed). Not
judged: a draw large enough to fill several primitive groups (this one has 2 triangles), and
whether the PS5's driver changes the values at submit time (nothing in AnyPS5 says so).

## Part III step 6: what the display scans out (2026-11-08)

`scanout` (no title code): `--formats` prints the format modifiers each plane takes (gfx-ok;
`20261108-103916-part2`: 64K_R_X with and without DCC, the DCC only non-pipe-aligned with
independent 64-byte blocks); `--kms` shows one picture laid out by `tools/texc` linear and in
SW_64KB_R_X (title A's display-buffer mode), then a control, and compares the CRTC CRCs (the
author's window, `tests/plans/agc-kms.tests` `scanout-tiled`; `20261108-105812-part2-kms`: the tiled
CRC equal to the linear one, the control different; `--dry` makes the framebuffers only, still as
root). The files: `texc --format B8G8R8A8_UNORM --size 2560x1080 --in <key art, BGRA>` with and
without `--linear` (addrlib picks mode 27 itself), copied by hand to `~/ariel-lab/private/gameA/`.

## Next

- More of the title's compute shaders on the board, by signature: the ones that read a resource
  table through a pointer (the SRT in memory), LDS, more than one dimension.
- The title's graphics shaders: the executable holds compute only (515 matched; the 14 type-1 and
  5 other headers are among the 42 not matched). The engine's resource file `unity default
  resources` holds 135 signature matches (133 compute; 2 with impossible fields: false matches),
  15 matched to code by the run rule. The scene shaders are expected in the Unity asset files
  (compressed): not looked at yet.
- The second title the author is preparing, as an independent check of the formats.
