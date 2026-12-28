# libSceAgc's register-default tables and the initial context: clean-room specification

Status: written 2026-12-22 on `cr-agc-defaults`, step 1 of the clean-room rewrite
(`research/clean-room/README.md`) of the tables the audit found equal to a GPL-2.0-only project's
(`docs/DECISIONS.md`, the four rows of 2026-12-22). It covers `system/libs/agc_defaults_v8.c`,
`_v10.c`, `_v11.c`, `k_initial_ctx` in `sdk/src/draw.c`, and the generator `tools/agc_defaults.py`.
This file and `research/clean-room/agc-defaults.tsv` (one row per entry) are the whole input of the
implementer. Section 11 is decided. Corrected the same day after a review: three values, the sources and
classes of nine rows, the reasons of the class `choice`, and the board plan (section 10).

**None of this is the console's measured data.** The values are the ones an MIT project reports (Kyty),
values of AMD's MIT headers, RADV's, or Ariel's own choice. The word "default" below means "what Ariel
hands out".

## 0. Rules for the implementer

- Run the cut first, once, from the repository root, **without opening the script**:
  `bash research/clean-room/cuts/agc-defaults.sh`. It prints file names and counts and refuses (exit 1,
  nothing changed) when a block changed since this spec. It has had a syntax check only; it was not run.
- Read: this file and its TSV; `README.md` here; what remains of `system/libs/agc.c`,
  `agc_defaults.h`, `agc_submit.c`, `sdk/src/draw.c`; `system/test_agc.c`, `test_agc_submit.c`;
  `system/Makefile`. Public sources, by version: Linux v6.12 `drivers/gpu/drm/amd` (MIT headers), Mesa
  26.2.6 `src/amd` (MIT), Kyty `4733b7e` (MIT).
- Do **not** read: `private/`; the removed tables in any form (`git log -p`, `git show`, `git blame`, an
  old checkout, another worktree's copy, a build made before the cut); AnyPS5; OpenAGC;
  `research/libSceAgc-spec/sources-and-init.md`, `sdk/PROPOSAL-htile-surface.md` and
  `sdk/PROPOSAL-initial-context.md`, which quote the removed values.
- A value you think is wrong is a question for the main session, not a silent change.
- Titles are named by letter. "A+0x3a2135" is title A's `eboot.bin` at that address (evidence rank 2).

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `system/libs/agc_defaults_v8.c`, `_v10.c`, `_v11.c` | the files | 331, 345, 355 |
| `tools/agc_defaults.py` | the file (it read OpenAGC's tables) | 105 |
| `sdk/src/draw.c` | `k_initial_ctx`, its macro and its comment | 35 |
| `system/libs/agc.c` | the header comment (its facts are restated in section 2) | 60 |
| `system/test_agc_submit.c` | the expected list of the initial context and its exceptions | 27 |

Kept as Ariel's own: all the code of `agc.c` (how the groups are laid out in memory, the getters, the
context-state list), `agc_defaults.h`'s two structures and `agc_internal_groups()`, and
`ariel_agc_internal_regs()` in `agc_submit.c`. Comments elsewhere that cite the removed files or their
source are corrected by hand (section 9).

## 2. The interface

### Exported functions (`nid_table.c`, unchanged)

| Function | Answer |
|---|---|
| `sceAgcInit(version)`, `sceAgcInit_0090(state, version)` | 0; the version is recorded. A null `state` stops the run by name |
| `sceAgcGetRegisterDefaults2(version)` | the public table of the version |
| `sceAgcGetRegisterDefaults2Internal(version)` | the internal table of the version |
| `sceAgcGetRegisterDefaults()` | version 11's public table with 8-byte type entries |
| `sceAgcGetDefaultCxStateFlat(out, size)` | the public context values below offset 512, by offset |

Title A calls `sceAgcInit_0090(&word, 13)` (A+0x3a4954); title H calls `sceAgcInit(8)` and takes anything
but 0 as a failure (H+0x27177f). B and F ask for version 10 (F+0xa6495e8, and in every logged run of F),
E for 12, I for 7, A, C, D and G for 13 (their own calls).

| Version asked | Data | Why |
|---|---|---|
| 10, 12 | "v10" | titles B (10) and E (12) look up exactly the same 128 public and 28 internal keys; F (10) looks up 50 of these, 48 public |
| 11, 13 | "v11" | A, C, D and G (13) look up one other key set: 8 public keys more, 4 internal keys fewer |
| 7 | "v7" (2026-12-23) | title I (SDK 1.00) looks up 126 public and 21 internal keys: v10's public but `UcMemoryMappingMask` and `CxDualSourceBlendControl`, v8's internal but `CxNggModeCntl` |
| 8 | internal groups only | the system sends them (below); no title asks a getter for 8 |
| other | the run stops by name | no table exists, and none is invented |

Two getter calls with versions of the same data return the same pointer. The tables are built once and
never freed; a title may keep pointers into them.

### What a getter returns (0x40 bytes)

Source: title A's walk (A+0x3a489d, A+0x3a20e0) and Kyty `Graphics.cpp:766-775`.

| Offset | Type | Meaning |
|---|---|---|
| 0x00 | pointer[4] | per bank, the array of group pointers; NULL when the bank has no group |
| 0x20 | u32[4] | per bank, the number of registers in all its groups |
| 0x30 | pointer | the type entries |
| 0x38 | u32 | the number of type entries |

A type entry is `{u32 key, u32 slot << 2 | bank, u32 0}` (12 bytes); from `sceAgcGetRegisterDefaults()`
it is `{u32 key, u32 slot << 2 | bank}` (8 bytes, title H). The slot field is 8 bits wide (titles mask
with 0x3fc), so a bank has at most 256 groups. A group is an array of `{u32 offset, u32 value}`; the offset
counts dwords from the bank's base.

| Bank | Space | Base | Packet |
|---|---|---|---|
| 0 | context | 0x28000 | SET_CONTEXT_REG |
| 1 | SH | 0xB000 | SET_SH_REG |
| 2 | uconfig | 0x30000 | SET_UCONFIG_REG |
| 3 | config | 0x8000 | none: Ariel never sends it; titles copy its groups, no use of a copy was found |

Bank 3 is the config space: its three keys are the hashes of `CfVgtHsOffchipParam`, `CfNop` and
`CfTessellationFactorMemory`, with the prefix `Cf` where the other banks' names have `Cx`, `Sh`, `Uc`.
(Kyty files them in uconfig, at offsets that name live registers there. Do not follow it.)

### What a missing key does

Not a stop in the title. Title A's lookup, when the key is not found or its group pointer is NULL, stores
all ones, offset and value 0xffffffff, and goes on with the next key (A+0x3a2200, A+0x3a214b and
A+0x3a2296; title B the same, B+0x16babfd). The all-ones pair later goes to the GPU as a register. So
**a group is never left out**: a key a title asks for has a group, if need be on a harmless register
(section 6).

### Ariel's internal contract

`agc_defaults.h` keeps `struct agc_reg`, `struct agc_def_group` and `agc_internal_groups(version, &n)`
(7, 8, 10/12, 11/13; NULL otherwise). The arrays keep their names, `agc_defaults_v{7,10,11}_{primary,internal}`
and `agc_defaults_v8_internal`, each with `_count`. `agc_defaults_v8_primary` goes: nothing uses it.

The internal groups are also what the system writes after its preamble and before a title's buffer
(`ariel_agc_internal_regs`, banks 0 to 2; on a compute queue only the COMPUTE registers of bank 1). So
the internal values **run on the GPU for every title**, asked for or not.

## 3. Keys

`key = (h ^ (h >> 32)) & 0xffffffff`, with `h` the 64-bit FNV-1a hash (offset basis 0xcbf29ce484222325,
prime 0x100000001b3; the algorithm is in the public domain) of the type's name in ASCII, without a
terminator. Check: `CxCbControl` gives 0xe24f806d and `ShNop` gives 0x50685f29.

Column `type_name` of the TSV holds the name for 155 of the 165 keys. They are **Ariel's reconstruction**:
a search over words of register names, where a hit is accepted only if the name describes the
register of its group. A wrong but fitting name is possible and would change nothing (the key is what
counts). Do not present them as names from an SDK.

| `key_source` | Keys | Meaning |
|---|---|---|
| `name+kyty` | 143 | the name hashes to the key and Kyty lists the same key |
| `name+titles` | 12 | the name hashes to it and titles ask for it |
| `kyty` | 6 | Kyty lists it; no name found (three PA_SC grid registers, two border-colour addresses, the restart enable) |
| `titles` | 4 | only titles' requests: 0xa14657c5 (A, C, D, G), 0xf899653a, 0xf9754e16, 0xf8e274f5 (G only) |

The generator computes the key from the name when there is one and fails if it differs from column `key`.

Which key is in which table comes from what titles ask (section 2) and, for version 8, from Kyty: its
internal table (`g_cx_reg_info2`, `g_sh_reg_info2`, `g_uc_reg_info2`) has exactly the 22 keys. One
exception: 0xb994ad29 in v11's public table is asked by no title there (section 11, D11).

## 4. Order

| Order | Required? | Rule |
|---|---|---|
| pairs inside a group | **by titles**: they copy the first N pairs and patch them by position | the TSV's column `pair` |
| groups in a bank (the slot) | free: titles find groups by key | ascending key; slot = position in its bank, from 0 |
| type entries | free: titles scan them | bank, then key |
| registers of a bank in memory | contiguous, slot order: title H walks bank 0 as one array of `counts[0]` pairs (H+0x274310) | follows from the slots |

An offset that appears more than once in a table must carry one value everywhere, or the merged context
list and H's walk would depend on the slot order. That holds in the TSV (0xdb, 0x1e0, 0x2af in bank 0;
0x280 in bank 1).

**Pair order, how it is known.** Kyty's order for each group, with these additions:

- *The depth target.* v10 has Kyty's 16 pairs; B copies 16, and so does I (v7). v11 has 17; A, C, D and G copy 0x88 bytes.
  Title A's own code fixes the position of each: it writes the read and write bases to pairs 2 to 5, their
  high parts to pairs 6 to 9, HTILE's high part to 10, the view to 11, HTILE's base to 12, bits
  19-20 of HTILE_SURFACE to **13**, the size to 14 (A+0x3a8dc2..+0x3a8fa4), the depth clear float to 15 and the
  stencil clear byte to 16 (A+0x11e294c, +0x11e2956). So the seventeenth register is `DB_HTILE_SURFACE`, at
  position 13.
- *Families.* Where Kyty lists the first element only, the group holds the hardware's whole family:
  8 render targets of 16 registers, 16 viewports of 10, 6 clip planes of 4, 4 clip rectangles of 2,
  8 blend controls, 16 sample locations, 32 PS inputs, 32 or 16 user SGPRs, 4 accumulators, 3 user VGPRs. All
  registers of the first instance come before the second's. Titles copy the first instance, or index by it.
- *Bank 3.* A, C, D, E and G copy one pair of `CfVgtHsOffchipParam`, one of `CfNop` and **three** of
  `CfTessellationFactorMemory` (24 bytes: A+0x3a5335, C+0x6887e9e, D+0x48f5, E+0x742349, G+0x71d870); B only
  looks the keys up. So the first two are Kyty's single pair, and the third keeps three where Kyty has one:
  with fewer, a title reads past the bank. Which registers its second and third pairs name is Ariel's reading.
- *The blend colour.* Kyty lists red, blue, green, alpha; the TSV uses register order, red, green, blue,
  alpha (D5).

## 5. Values

The rule, in order. Column `class` says which applied, `source` where, `reason` why.

| Class | Rows | Entries over the seven tables | Rule |
|---|---|---|---|
| `kyty` | 597 | 1787 | Kyty's value for the same key and register; a family repeats the first element's. One row, `CxDualSourceBlendControl`, takes that of another key |
| `kyty-read` | 52 | 156 | Kyty's value read as what it encodes (below) |
| `clear` | 4 | 8 | no Kyty entry: Linux's GFX10 clear state (`clearstate_gfx10.h`) |
| `reset` | 6 | 18 | no usable Kyty entry: the reset value in `gc_10_1_0_default.h` |
| `radv` | 7 | 27 | an internal group: what RADV writes on GFX10 |
| `choice` | 46 | 122 | Ariel's own, with its reason |
| | **712** | **2118** | |

(A row is one entry, shared by the tables of column `tables`: `v7p`, `v7i`, `v8i`, `v10p`, `v10i`, `v11p`, `v11i`.
Version 7 added no row: each of its keys had one, and nothing found asks for another value.)

| Table | Groups | Registers in banks 0 / 1 / 2 / 3 |
|---|---|---|
| v7 public | 126 | 481 / 159 / 27 / 0 |
| v7 internal | 21 | 3 / 15 / 0 / 5 |
| v8 internal | 22 | 4 / 15 / 0 / 5 |
| v10 public | 128 | 482 / 159 / 28 / 0 |
| v10 internal | 28 | 9 / 15 / 1 / 5 |
| v11 public | 137 | 488 / 162 / 29 / 0 |
| v11 internal | 24 | 8 / 12 / 1 / 5 |

**Kyty's 0x4e7e0000** (viewport scales, guard bands) is the float 1065353216.0, and 1065353216 is
0x3f800000: the bits of 1.0 stored as a number and converted. The TSV holds 0x3f800000. The clear
state's guard bands are 1.0 as well.

**Kyty's internal table is all zeros**, among them the compute-unit masks (no unit at all). It is a
placeholder there, used for keys and registers but not for values, except where 0 also stands on
its own (the start coordinates, the checksums, the dispatch tunnel, late allocation).

### The choices that are not about an unknown register

| Register | Value | Reason |
|---|---|---|
| `DB_COUNT_CONTROL` | 0x11000102 | what RADV writes while a query counts (`radv_cmd_buffer.c:6068-6073`): PERFECT_ZPASS_COUNTS ("always enable", for partly covered tiles and discards), ZPASS_ENABLE, both slice enables. State bits at 0: SAMPLE_RATE (one sample), DISABLE_CONSERVATIVE_ZPASS_COUNTS (precise queries only). With 0 an occlusion query of a title that keeps the default counts nothing |
| `DB_Z_INFO`, `DB_STENCIL_INFO` | 0x80000180, 0x20000180 | Kyty's word plus SW_MODE 24 (64KB_Z_X). Title A replaces other fields and keeps the default's SW_MODE (mask 0xfff0fff0, A+0x3a8e2f). It is the chip's only depth mode: addrlib has two Z modes (`gfx10addrlib.h:82-83`), and VAR_Z_X needs RB+, a GFX10.3 feature (`gfx10addrlib.cpp:971-975`) |
| `DB_HTILE_SURFACE` | 0x00040000 | PIPE_ALIGNED, as RADV for every GFX10 HTILE (`ac_descriptors.c:1065-1066`); A keeps the bit from the default (A+0x3a8f0c). RADV's FULL_CACHE is left out: D4 |
| `CB_COLOR0..7_ATTRIB3` | 0x0cc6c000 | Kyty's COLOR_SW_MODE 27, plus what RADV sets for every GFX10 target: RESOURCE_LEVEL 1, CMASK_PIPE_ALIGNED 1, FMASK_SW_MODE 24 (`ac_descriptors.c:1330, 1523-1525`); the FMASK mode is COLOR_SW_MODE & ~3 (`ac_surface.c:2304-2308`). RESOURCE_TYPE is a property of each image, so it stays 0 for the title to set; so do MIP0_DEPTH and DCC_PIPE_ALIGNED |
| `VGT_SHADER_STAGES_EN` | 0x00002000 | PRIMGEN_EN: PS5 geometry is NGG. 0 is the legacy path, and going from NGG to it needs a VGT_FLUSH on GFX10 (`radv_cmd_buffer.c:8950-8956`). RADV's NGG word also has ES_EN and MAX_PRIMGRP_IN_WAVE 2 (`:3956, 3969`). ES_EN says which shader feeds the geometry stage, so it belongs to a pipeline: a title's prim state writes the whole word. MAX_PRIMGRP_IN_WAVE is 0 in title A's own word (0x260210d, `research/libSceAgc-tessellation-gfx10-state.md` section 2) |
| `PA_SC_MODE_CNTL_1` | 0x760201bc | RADV's word, field by field below |
| `SPI_SHADER_PGM_RSRC3_HS / GS / PS` | all units | 0 enables no compute unit. HS and PS: the reset values (HS keeps its mask in the high half). GS: the reset value leaves one unit out; RADV does so only with late allocation, which is off |
| `VGT_MULTI_PRIM_IB_RESET_INDX` | 0xffffffff | Kyty's value, on the register the type's name and the value mean (restart index); Kyty names another |
| `CB_BLEND0_CONTROL` in `CxDualSourceBlendControl` | 0x20010001 | dual-source blending exists on target 0 only: same register, same value as the first `CxBlendControl` entry |

`PA_SC_MODE_CNTL_1`, as `radv_cmd_buffer.c:4647-4654` builds it (field positions: Mesa `gfx10.json`):

| Field (bits) | Value | Depends on |
|---|---|---|
| WALK_ALIGN8_PRIM_FITS_ST (2) | 1 | the generation: always 1 before GFX11 (`:4644`) |
| WALK_FENCE_ENABLE (3), WALK_FENCE_SIZE (4-6) | 1, 3 | the chip: 2 with 2 tile pipes, else 3; this one has 16 (GB_ADDR_CONFIG, `tools/texc/texc.c:98-103`) |
| SUPERTILE_ (7), TILE_WALK_ORDER_ENABLE (8) | 1, 1 | "always 1" |
| MULTI_SHADER_ENGINE_PRIM_DISCARD_ENABLE (17), FORCE_EOV_CNTDWN_ (25), FORCE_EOV_REZ_ENABLE (26) | 1, 1, 1 | "always 1" |
| OUT_OF_ORDER_WATER_MARK (28-30) | 7 | the generation: 7 before GFX12 |
| PS_ITER_SAMPLE (16) | 0 | state: 1 only when the pixel shader runs per sample (`:4659-4662`); the default is one sample |
| OUT_OF_ORDER_PRIMITIVE_ENABLE (27) | 0 | state: 1 only for a pipeline whose order cannot be seen; 0 keeps the order |

Neither the sample count alone nor the primitive type changes it. The sum is 0x760201bc: the word of RADV's own
command buffers for this chip (`tests/graphics/radv_ref/blend_*_ibs.txt`) and of the SDK's draws (`sdk/src/draw.c`),
which have run on the board. Under a title it has not.

Internal, sent for every title: `DB_DFSM_CONTROL` 2, `PA_SC_NGG_MODE_CNTL` 0x200, `SPI_INTERP_CONTROL_0`
0x86b, `COMPUTE_DISPATCH_TUNNEL` 0, `SPI_SHADER_PGM_RSRC4_PS` 0xffff are the words the system preamble
already writes from RADV, so the internal groups no longer change them. `SPI_SHADER_PGM_RSRC4_HS` 0xffff: RADV
and reset. `SPI_SHADER_PGM_RSRC4_GS` 0: no late allocation, which can deadlock
(`ac_shader_util.c:795-829`). Compute-unit masks: all ones; for engines 2 and 3, which do not exist here, that is the
reset value (`gc_10_1_0_default.h:2315, 2317`), as RADV writes 0 there.

## 6. Offsets with no permissive source

A harmless register takes the write. "Harmless" is argued from headers and drivers, **not measured**:
section 10 measures it.

| Groups | Register | Offset (byte address) |
|---|---|---|
| `CxNop`, `CxPaScFsrEnable`, `CxFsrRecursions` (2), the three `CxVrs*`, 0xa14657c5 | `CONTEXT_RESERVED_REG0` | 0xdb (0x2836c) |
| `ShNop`, 0xf899653a, 0xf9754e16, 0xf8e274f5 | `SH_RESERVED_REG0` | 0x280 (0xba00) |
| `UcNop`, `UcGeVrsRate` | `UCONFIG_RESERVED_REG0` | 0xa2 (0x30288) |
| `UcFsrAlphaValues` (2) | `SCRATCH_REG1`, both | 0x41 (0x30104) |
| `UcFsrWindow` (2) | `SCRATCH_REG1`, `SCRATCH_REG2` | 0x41, 0x42 |
| `UcFsrExtendSubpixelRounding`, `UcMemoryMappingMask` | `SCRATCH_REG5` | 0x45 (0x30114) |
| `UcTextureGradientControl` | `SCRATCH_REG6` | 0x46 (0x30118) |
| `UcTextureGradientFactors`, value 0x40000040 | `SCRATCH_REG7` | 0x47 (0x3011c) |
| `UcFsrControlPoints` (4) | `PA_SC_PERFCOUNTER0_LO`, `0_HI`, `1_LO`, `1_HI` | 0x1140-0x1143 (0x34500-0x3450c) |

- The reserved registers have one 32-bit DATA field and no user in Linux or Mesa. They are named in
  `gc_10_3_0_offset.h` only; gfx1013's `gc_10_1` header leaves the addresses unnamed.
- The variable-rate-shading groups name GFX10.3 registers that `gc_10_1` lacks; their real addresses could
  hold something else on this chip. Value 0: no rate change.
- `CxPaScFsrEnable` and `CxFsrRecursions`: Kyty has placeholders (`Pm4.h:723-725`), no AMD header a name.

### The scratch registers

`SCRATCH_REG0..7` are plain storage, one 32-bit field each, at 0x30100..0x3011c (`gc_10_1_0_offset.h:7125-7139`,
the same in `gc_10_3_0_offset.h`). Who uses them, Linux v6.12 `gfx_v10_0.c`: REG0 in the ring test
(`:3948`), REG0 to REG3 by name for the register access path of a virtual machine's guest (`:4298-4301`), which
does not run here. REG4 to REG7: nobody. Mesa `src/amd` and Ariel: none of REG1 to REG7. What the command
processor's **firmware** does with them cannot be read; the old write-back (`SCRATCH_UMSK`, `SCRATCH_ADDR`) has its
fields marked OBSOLETE. So REG0 is never used, and nothing goes past REG7: next to it, 0x48 is
`CP_PIPE_STATS_DOORBELL` (10.1) or `SCRATCH_REG_ATOMIC` (10.3).

### What title F adds to the offsets

F copies 4 control-point pairs, 2 alpha pairs and 2 window pairs and derives more registers from them
(F+0xd75a0, called with index 0 and then 1). With each base from the table:

| Group | F adds | Registers reached with the table above |
|---|---|---|
| `UcFsrControlPoints`, pair i | +0, +4, +8, +12 | 0x1140+i, 0x1144+i, 0x1148+i, 0x114c+i: exactly 0x1140-0x114f |
| `UcFsrAlphaValues`, pairs 0 and 1 | +0, +4 and +2, +6 | 0x41, 0x43, 0x45, 0x47 |
| `UcFsrWindow`, pairs 0 and 1 | +0, +2 | 0x41, 0x43, 0x42, 0x44 |

**Four scratch registers cannot serve the control points.** From REG4..REG7 (0x44-0x47), +4 reaches 0x48-0x4b,
+8 reaches 0x4c-0x4f and +12 reaches 0x50-0x53: the doorbell or atomic register, `CP_APPEND_DATA_HI` (0x4c) and
`SCRATCH_UMSK` (0x50). One shared base does not fit either: any start in REG1..REG7 puts
+12 at 0x4d or later, and starts below REG0 hit `CP_PIPE_STATS_CONTROL`, `CP_STRMOUT_CNTL` or REG0. No other run
of plain storage of that shape exists in the uconfig space of either header.

So they go on counters. `PA_SC_PERFCOUNTER0_LO..7_HI` (`gc_10_1_0_offset.h:8307-8337`) is 16 registers in a row, each one
32-bit result field, named in both headers: F's reach is all 16 and nothing else. They are the results of
counters nobody selects; Ariel's clock reads SQ, GRBM and GL2C counters, not these. Runner-ups:
`SQ_PERFCOUNTER8_LO` (0x11d0) and `CPG_PERFCOUNTER1_LO` (0x1000, byte 0x34000). The last was the first idea: it lies in the
command processor's own block, and "any value is harmless" there is a guess. For none of the three was
a driver found that writes a result register, so the probe comes first (section 10).

## 7. The initial context (`k_initial_ctx`)

What the system preamble writes after CLEAR_STATE for a title only, not for SDK programs. The rule, on v11's
public context entries: a register is in the list when

1. its value differs from Linux's clear state; and
2. the value is Kyty's (`kyty`, `kyty-read`). A value Ariel chose is no evidence of what a title starts
   from, so it is handed out by the table but not written; and
3. it does not describe a memory surface (the render and depth targets, HTILE), and is not a foveation
   or reserved register; and
4. the preamble does not already set it from RADV: `DB_RMI_L2_CACHE_CONTROL`, `CB_RMI_GL2_CACHE_CONTROL`,
   `PA_SC_BINNER_CNTL_1`, `VGT_TESS_DISTRIBUTION`, `PA_SU_SMALL_PRIM_FILTER_CNTL`, `PA_SU_POINT_SIZE`,
   `PA_SU_POINT_MINMAX`, `PA_SU_VTX_CNTL`, `PA_CL_VTE_CNTL`.

It gives **92 registers**: column `initial_ctx` = `yes` in the TSV (the first entry when a register repeats).

| Registers | Count |
|---|---|
| `PA_CL_VPORT_{X,Y,Z}SCALE` and `PA_SC_VPORT_ZMAX`, 16 viewports | 64 |
| `CB_BLEND0..7_CONTROL`; `PA_SC_CLIPRECT_0..3_BR` | 8; 4 |
| `CB_TARGET_MASK`, `CB_SHADER_MASK`, `CB_COLOR_CONTROL`, `DB_STENCILREFMASK`, `_BF`, `DB_ALPHA_TO_MASK` | 6 |
| `PA_CL_CLIP_CNTL`, `PA_SU_SC_MODE_CNTL`, `PA_SU_LINE_CNTL`, `PA_SU_POLY_OFFSET_DB_FMT_CNTL`, `PA_SC_MODE_CNTL_0`, `PA_SC_BINNER_CNTL_0`, `PA_SC_CONSERVATIVE_RASTERIZATION_CNTL` | 7 |
| `VGT_MULTI_PRIM_IB_RESET_INDX`, `VGT_GS_OUT_PRIM_TYPE`, `VGT_GS_MAX_VERT_OUT` | 3 |

Write them in ascending register order, so that neighbours share a packet. The generator writes this list too, so
that the SDK and the table have one source; the SDK must not depend on `system/`, so it is a file of its
own under `sdk/src/`.

## 8. Building the data

`research/clean-room/agc-defaults.tsv` is the source of truth, tab-separated, with a header line: `bank`, `key`,
`type_name` (`-` when none), `key_source`, `tables`, `pair`, `register`, `offset`, `value`, `class`, `source`,
`initial_ctx`, `reason`. Source line numbers are those of the versions in section 0 ("Kyty Graphics.cpp:N" is
`source/emulator/src/Graphics/Graphics.cpp`).

Write a small generator of your own (suggested name `tools/agc_regdefs.py`, MIT, standard library only) that
reads it, checks it (keys, pairs 0..n-1 in each group of each table, one value per repeated offset, slot
below 256) and writes one C file for `system/libs/` and the SDK's list. The outputs are committed, and `make check` has
the generator compare them with the TSV. Layout, sharing and names are yours; groups that are equal in v10 and
v11 may share their registers. Keep `reason` out of the C file: a comment with the register's name is enough.

## 9. The rest of the change

- `tools/agc_defaults.py` is retired (deleted by the cut). Nothing replaces its input.
- `system/Makefile`: the lists that name the three data files name the new one.
- `system/libs/agc.c`: a new header comment from section 2. `agc_defaults.h`: the comments, and v8's public externs go.
- Licences. `system/libs/LICENSE.openagc` goes with its row in `THIRD-PARTY.md` and its `entry` and `row` in
  `os/br2-external/board/arielos/about-ariel.list`. In their place: Kyty, MIT, "Copyright (c) 2021 InoriRus",
  `github.com/InoriRus/Kyty` commit `4733b7e`, with its `LICENSE` text added as `system/libs/LICENSE.kyty`.
  `os/image/about-licences-test.sh` mutates the `openagc` entry in one control: point it at the new entry.
- Comments naming OpenAGC or the removed files for a value: `sdk/src/draw.c` (the compute preamble; those values are
  RADV's), `sdk/include/ariel/draw.h` (the initial context: 92, this file), `tests/graphics/draw_ib_test.c`
  (`cs_why_ours`).
- Documents, by the main session after the review: `research/libSceAgc-spec/sources-and-init.md`,
  `docs/PS5-ALIGNMENT.md`, `docs/DECISIONS.md`, status lines of the three proposals;
  `sdk/PROPOSAL-db-shader-control-rez.md`, which calls 0x06020000 the default of `PA_SC_MODE_CNTL_1`.

### Visible changes

Against today's build (the tables on `main`), 28 groups differ; the other groups are equal, pair for pair. Old
values are not published here.

| What | Groups |
|---|---|
| values, public | `CxConservativeRasterizationControl`, `CxPaStereoCntl`, `CxSmallPrimFilterCntl`, `CxPaScBinnerControl`, `CxFoveatedWindow`, `CxPsShaderRateControl`, `CxDbCountControl`, `CxRenderTarget`; v11 also `CxVrsControl` (9) |
| values, internal | `CxNggModeCntl`, `CxSpiInterpControl`, `ShComputeDispatchTunnel`, `ShShaderResource4Hs`, `ShShaderResource4Ps`; v11 also `ShShaderChecksumHs` (6) |
| offsets | `CxPaScFsrEnable`, `CxFsrRecursions`, `UcFsrExtendSubpixelRounding`, `UcTextureGradientControl`, `UcTextureGradientFactors` (5) |
| offset and value | 0xf899653a, 0xf9754e16, 0xf8e274f5 (3) |
| offsets and number of pairs | `UcFsrAlphaValues`, `UcFsrControlPoints`, `UcFsrWindow`, `UcMemoryMappingMask` (4) |
| number of pairs | `CfNop`, never sent (1) |

| Title | Changed groups it asks for | Known readers of an offset change |
|---|---|---|
| A, C, D | 25 | A: gradient, FSR; C, D: none (they read `CxVrsControl`, a value change) |
| B, E | 23 | B: gradient; E: none found |
| G | 28 | none found |
| F | 9, all public | FSR (adds to the offsets), gradient factors |
| H | asks no key; walks all of v11's bank 0 (11 changed groups) | none |

The system sends the changed internal groups for **every** title. The initial context gains 11 registers (81 to 92)
and changes one value; none leaves it. The slots of nearly all groups change, which no title sees.

If the hardware has the FSR and gradient registers at the addresses used until now, A, B and F lose their
effect. Section 10 compares the picture.

## 10. Tests

### In `system/` (no board)

Each has a real mutant: a build switch, or a changed copy of the TSV, with the check seen failing.

| # | Check | Mutant |
|---|---|---|
| 1 | the tables from the getters equal the TSV, read by the test itself: every key of every table, all pairs, no extra group | one value changed in a copy of the TSV |
| 2 | every named key is the hash of its name | one letter changed in a name |
| 3 | **the data comes from the sources, not from an older table's order**: in each bank the slots ascend by key, starting at 0 with no gap, and the type entries follow bank then key | the generator keeping the TSV in another order (two groups swapped) |
| 4 | one offset, one value within each table, and between public and internal of a version | 0x1e0 changed in `CxDualSourceBlendControl` only |
| 5 | F's reach: from the three groups' offsets, every sum of section 6 is in 0x41..0x47 or 0x1140..0x114f | the control points at 0x44 |
| 6 | v11's depth group: 17 pairs, offset 0x2af at pair 13; v10's: 16, without it | 0x2af appended at the end |
| 7 | the preamble writes the TSV's 92 once each with v11's value, and `DB_COUNT_CONTROL` and `PA_SC_MODE_CNTL_1` not at all; the SDK's default state writes none of viewport 15's | one register dropped from the list |
| 8 | no value of class `kyty`, `clear` or `reset` differs from its source: run by hand by the reviewer against the three public files, not in `make check` | - |

Existing checks that stay, with new numbers: public groups 137 / 128, internal 24 / 28; register counts v11
488 / 162 / 29 / 0; context-state list 487 pairs for versions 13 and 12, 481 for 7; internal registers sent v7 3 / 15 / 0, v8 4 / 15 / 0,
v10 9 / 15 / 1, v11 8 / 12 / 1, on a compute queue 9, 9, 9, 8. In `test_agc_submit.c` the control for the dispatch
tunnel must expect a value other than 0; "the graphics preamble alone" now differs in 9 of the 16 SH and uconfig
registers (engines 2 and 3, the four checksums, RSRC4_GS, RSRC4_HS, GE_PC_ALLOC), the compute preamble in 3 of 9.
In `test_agc.c` the control of the flat state that relied on SH offset 0x080 needs another SH offset, one whose
value differs from the context register at the same offset.

### On the board

**How a step is isolated.** There is no switch, and none is added. The probes are a program. Every other step is a
build: the main session keeps a local branch off `main`, `agc-defaults-steps`, never pushed and never landed, where the
tables of today stay and each step is one commit that puts this file's rows in place of its groups only (by
key, with a script, so that nobody copies old values; steps 11 to 13: its registers of the initial context only).
The commits add up, so a step runs on those that passed. `ariel test` prints the deployed commit, which names the
step. Same clock, a baseline the same day, one step at a time.

**What runs.** Unless said otherwise, title A without a screen (`tests/plans/system.tests` `run-a`, 45 s, gfx-ok) with
`ARIEL_FRAME_DUMP` set, then one result line: step, commit, exit code, new dmesg lines, flips, the step's
registers as the log shows them. A run stops at its first failure. The author is needed twice, for runs 12 and 13.

**Failure** is any of: "Illegal register access" or a page fault in dmesg, a ring reset, a fence that does not
arrive, flips outside the spread of two baseline runs, a frame the author sees as different. After a freeze (the
author power-cycles the board) the step named last is the suspect.

| # | Step, lowest risk first | Every title? | Run | Risk |
|---|---|---|---|---|
| 1 | probe (a new case beside `tests/core/ctxstate_probe.c`'s readback): write 0, all ones, 0xa5a5a5a5 to `SCRATCH_REG7`, read back with COPY_DATA; then REG6 to REG1 | - | 1 | very low |
| 2 | the same for `SH_RESERVED_REG0`, `CONTEXT_RESERVED_REG0`, `UCONFIG_RESERVED_REG0` (a value not read back is no failure) | - | 1 | low |
| 3 | the same for `PA_SC_PERFCOUNTER0_LO` alone | - | 2 | **no precedent** |
| 4 | the same for all 16; the clock's counters still move | - | 2 | **no precedent** |
| 5 | `CxSpiInterpControl` | **yes** | 3 | low: the preamble's word |
| 6 | `ShShaderResource4Ps` | **yes** | 3 | low: the preamble's word |
| 7 | `ShShaderResource4Hs` | **yes** | 3 | low: the reset value |
| 8 | `ShShaderChecksumHs` | **yes**, of versions 11 and 13 | 3 | low |
| 9 | `CxNggModeCntl` | **yes** | 4, alone | **can hang**; the preamble's word |
| 10 | `ShComputeDispatchTunnel` | **yes**, compute queues too | 5, alone | **can hang**; the preamble's word |
| 11 | initial context: `PA_SC_BINNER_CNTL_0` | **yes** | 6, alone | **can hang**; the SDK has run this word (20261106-235329-phase5-binner-1000) |
| 12 | initial context: `VGT_GS_OUT_PRIM_TYPE` with `VGT_GS_MAX_VERT_OUT` | **yes** | 7 | moderate: the geometry path |
| 13 | initial context: the rest of the 92 | **yes** | 7 | low; the picture may change |
| 14 | `CxVrsControl`: A, then C (`tests/plans/system-cq.tests` `run-c`), a reader | no | 8 | low |
| 15 | `CxPaScFsrEnable` | no | 8 | low |
| 16 | `CxFsrRecursions` | no | 8 | low |
| 17 | gradient control, rounding, mapping mask; then the gradient factors | no | 8 | low |
| 18 | FSR window and alpha; then the control points | no | 8 | low; control points moderate |
| 19 | conservative, stereo, small primitive, foveation | no | 8 | low |
| 20 | `CxDbCountControl` (new: PERFECT_ZPASS_COUNTS) | no | 8 | low; may cost depth speed |
| 21 | `CxRenderTarget` (new: CMASK_PIPE_ALIGNED) | no | 8 | moderate: every colour target built from the default |
| 22 | `CxPaScBinnerControl`, the public group | no | 9, alone | **can hang** |
| 23 | `CxPsShaderRateControl` (new: the full `PA_SC_MODE_CNTL_1`) | no | 10, alone | moderate: the walk order of every draw that keeps it |
| 24 | title G's three keys (0xf899653a, 0xf9754e16, 0xf8e274f5), title G | no | 11 | low |
| 25 | everything: B, C, D, H, then G | no | 11 | low |
| 26 | A on the screen with everything (`run-a-screen`), and the frames of runs 3 to 11 beside the baseline's | - | 12, author | low |
| 27 | title F last: its control points alone, then everything | no | 13, author | **highest: the only one that adds to the offsets** |

Runs 1 to 11 need no screen; "alone" means no other step in the run. G and F have no line in
`tests/plans/` yet: steps 24 and 27 add one each. Unchanged in value, so not a new risk: the
compute-unit masks, `VGT_SHADER_STAGES_EN`, `DB_DFSM_CONTROL`. `CfNop` is never sent, so it has no step. If step 3 or
4 fails, probe `SQ_PERFCOUNTER8_LO..` the same way before any title.

## 11. To decide (recommendation first)

| # | Question | Recommendation | Else |
|---|---|---|---|
| D1 | Where F's 16 control-point registers go | **`PA_SC_PERFCOUNTER0_LO..7_HI`**: exactly 16, outside the command processor | `SQ_PERFCOUNTER8_LO..`; `CPG_PERFCOUNTER1_LO` (0x34000) |
| D2 | How many pairs the FSR and mapping groups hold | **Kyty's: 2, 4, 2, 1**, what titles copy | more, all on the same harmless registers |
| D3 | `UcTextureGradientFactors` at Kyty's 0x382 | **no, `SCRATCH_REG7`**: no AMD header names 0x382 to 0x384 in uconfig | probe 0x382 once on the board; if reads show a register and pictures change, use it |
| D4 | `DB_HTILE_SURFACE` | **0x00040000** | 0x00040002: with RADV's FULL_CACHE, a matter of speed |
| D5 | Order of the blend colour's pairs | **red, green, blue, alpha**: register order; the title code read writes one value to all four, so it does not tell | Kyty's red, blue, green, alpha |
| D6 | The initial context's rule | **section 7, 92 registers**: every exception has a reason | keep today's 81 names; that choice of registers has no permissive source |
| D7 | Version 8's public table | **drop it** | stop by name stays either way |
| D8 | Internal values where Kyty has 0 | **RADV's**: the preamble already runs them | leave those groups unsent |
| D9 | G's three keys | **a reserved SH register, 0**. By elimination they may be the CS, GS and PS checksums (v11 drops those three internal keys as G's three appear), but nothing ties a key to a register | the checksum registers, 0 |
| D10 | `PA_SC_MODE_CNTL_1`, `VGT_SHADER_STAGES_EN`, `DB_COUNT_CONTROL` against Kyty's 0 | **the table of section 5** | Kyty's 0, each tried on the board |
| D11 | 0xb994ad29 in v11's public table | **keep it**: nobody asks, and a lookup would otherwise get all ones | drop it: 136 groups |

**Decided 2026-12-22 (the main session, under the author's approvals of the same day): D1 to D11 as recommended.**
D1 stays open to the board: `PA_SC_PERFCOUNTER0_LO` is probed alone before any title gets the table; if the probe
fails, F's group waits for a new choice. The cut has been run (this commit): the implementer starts from the tree as
it is.

## 12. Not verified

- The board: nothing here has run on it. The new `PA_SC_MODE_CNTL_1` and `DB_COUNT_CONTROL` words are RADV's,
  not a console's.
- That writes to the reserved, scratch and counter registers have no effect; what the CP firmware does with the
  scratch registers.
- What the FSR and gradient registers do on the PS5, and whether gfx1013 has them.
- The type names (section 3), and the names for which chance hits cannot be excluded.
- C, D, E and G were searched for lookups and for readers of the changed offsets, not read in full: "none found" is not
  "none".
