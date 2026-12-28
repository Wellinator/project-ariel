# libSceAgc shader helpers: the facts that rested on OpenAGC, each on a new basis

Status: written 2026-12-22 on `cr-agc-defaults` (from the 2026-12-22 commit), the specification step. No code
changed, nothing built, nothing run on the board. Scope: `system/libs/agc_shader.c` (primitive state,
payload, oversubscription, instrumentation, interpolants) and the vectors of
`system/test_agc_shader.c`. It amends `av-agc/shader-functions.md` sections 3.2 and 3.3 where the two differ.

Why: OpenAGC (Apache-2.0) was the stated source. Its register-defaults table proved equal to a
GPL-2.0-only project's, so its licence label does not prove origin.

## 0. Sources and rules

- **Order of preference**: titles' own code (A to H, `eboot+offset`); Mesa 26.2.6 and the Linux
  headers; Kyty `4733b7e` (MIT); the board; else Ariel's choice, with its reason.
- Short names: *gfx10.json* = Mesa `src/amd/registers/gfx10.json`; *navi10* = Linux
  `navi10_enum.h`; *soc21* = Linux `soc21_enum.h` (GFX11); *JM* = `libSceJobManager.prx` (A, C).
- **The local module check.** A libSceAgc module from a dump's `fakelib/` was read to check the
  results. `docs/DECISIONS.md` (2026-12-22) lets it check, not found: a difference changes a value
  only with another source or a board test. Below, "check: agrees / differs" is that conclusion
  alone; it is never the basis. Its origin is likely the console, not proven.
- AnyPS5 and OpenAGC are not a basis either. Where nothing else exists the row says so.
- The implementer reads this file, `av-agc/rules-and-cut.md` section 0 and the files it allows. Not
  `private/references/`, not the removed code.

## 1. The facts

Verdicts: **keep** (code stays, its comment takes the new basis), **change** (the result changes),
**rewrite** (cut and written again from this file). "Effect" is on titles A to H.

| # | Fact (lines today) | New basis | Verdict, effect |
|---|---|---|---|
| F1 | `sceAgcCreatePrimState(cx[2], uc[3], hs, gs, primType)` (377-379, 520) | Titles' inline wrappers pass these five and test hs type 3 or null, gs type 2: A+0x3a5660, B+0x16bb9d0, C+0x6888360, D+0x4ec0, E+0x7425c0, G+0x71e500; F calls it directly (F+0x777f308). Kyty `Graphics.cpp:1606-1637` | keep, none |
| F2 | The specials block: GE_CNTL 0x00, stages 0x08, GS output primitive 0x20, GE_USER_VGPR_EN 0x28 (380-382, 418-426) | Kyty `Shader.h:947-956`; the titles' own shader headers carry these register offsets there | keep, none |
| F3 | Both arrays null: 0, nothing written (525) | Ariel's choice: there is nothing to fill and no input is wrong | keep, none |
| F4 | cx[0] stages, uc[0] GE_CNTL, uc[1] GE_USER_VGPR_EN copied as pairs; uc[2] = {0x242, primType} | Kyty `Graphics.cpp:1606-1637`; 0x242 = VGT_PRIMITIVE_TYPE, gfx10.json 0x30908 | keep, none |
| F5 | cx[1]: the shader's own pair with GS_EN, else {0x29b, by primType} (534) | A geometry program declares its own output; without one the output follows the input. Mesa decides the same way (`radv_pipeline_graphics.h:247-258`) | keep, none |
| F6 | Hull shader: stages OR-ed; no GS_EN in either: the hull's output pair; uc[1] the hull's (386-396) | The stages register holds one bit per stage of the whole pipeline (gfx10.json), so two halves combine by OR. The tessellated output comes from the tessellator (`radv_cmd_buffer.c:2098-2118`); D's hull headers carry it (dump: hull pair 2, no GS_EN in hull or domain). uc[1]: inference, the vertex stage in front of the hull takes the user VGPRs; D's tessellated draws ran with it. Check: agrees | keep, none |
| F7 | GS_EN only in the hull's stages: the table's value (390-396, 555-570) | **None.** A hull header that turns on a GS contradicts itself. Never seen: 0 of D's calls (`TODO/part3-title-d.md`), none in the headers read | **change** to a named stop. None seen |
| F8 | The table by primType (411-417) | Section 2 | **rewrite**; type 17 gives 3 with PRIMGEN_EN, 2 without; types 8, 14, 15 and 22 up stop. 17: title I (2026-12-26) |
| F9 | The "AnyPS5's order" counter, its log line, `ariel_agc_prim_hull_differ` (428-443, 553-570) | Not a fact: it compares two projects. F7's stop replaces it | **rewrite**: removed; `ariel_agc_prim_state_report` may keep the count of hull calls in neutral words |
| F10 | `sceAgcUpdatePrimState`: with neither GS_EN nor HS_EN the output primitive in cx[1] is replaced; the type in uc[2] is replaced (574-596) | JM+0x9a10, D+0x4ef0, G+0x71e530. G creates with type 0 (G+0x6c55d0) and updates later (caller G+0x6b94c4), so it must find its place in the same arrays. GS_EN / HS_EN: F5 and F6, those pipelines do not take the output from the type. Same table as F8 | **rewrite**: replace the whole 6-bit fields (gfx10.json: OUTPRIM_TYPE 0-5, PRIM_TYPE 0-5), today 3 and 5 bits. None: no written value uses the extra bits |
| F11 | `sceAgcGetGsPrimPayload`: only the first SPI_SHADER_IDX_FORMAT pair counts (603-607, 619-624) | 8 or 0: format 2 is two 32-bit components (gfx10.json SPI_SHADER_32_GR; navi10 SPI_SHADER_2COMP), 8 bytes; 0 otherwise is a rank-6 fact. Repeated pair: the pairs are register writes, so the **last** one is what the chip would hold. The check differs from today's rule and from this one in one case each (section 5, item 3) | **change**. None: 251 of 251 type-2 shaders of D's dump and all eboot headers have one pair, format 1 |
| F12 | Oversubscription, waves of a subgroup: the smaller count, halved for wave64, one more at 0 or 1 (638-645, 666-671) | An NGG invocation exports at most one vertex and one primitive (Mesa's NGG lowering; that file is not on the PC, the implementer cites the line), so a subgroup needs as many lanes as the **larger** count. Never 0: a subgroup that runs takes a wave. Rounding down on the wave64 halving: no independent basis (rounding up is the natural reading). Check: larger, rounded down, at least 1 | **change**, with a rewrite. None in any title: D passes 0 and 0xffffffff only (D+0x73f45c0, +0x73f45f3); A and C import the function only in `libSceJobManager.prx`, in a wrapper nothing calls; G's wrapper has no caller; B, E, F and H do not import it |
| F13 | The rest of that arithmetic (672-702) | Section 3 | **rewrite**, same results |
| F14 | The target rounds the product, then adds (690) | None. A fused multiply-add can differ by one unit in rare cases. Check: fused | keep, none (section 5, item 8; section 9) |
| F15 | Instrumentation value kept and handed back (741-762) | JM+0x5b20 / +0x5b30, D+0x4cc0 / +0x4cd0, G+0x71df20 / +0x71df34: a setter and a getter whose bit 0 the titles test. A title reads what it set. Check: agrees | keep, none |
| F16 | The semantic word: name 0-7, slot 8-15 (5 bits used), f16 20-21, flat 22, custom 24, default 28-29, high default 30-31 (790-801) | Kyty `Shader.h:958-972`, the same fields in the same order; OFFSET holds slots 0-31 (gfx10.json, bit 5 is the default) | keep, none |
| F17 | Interpolants: OFFSET bit 5 for no producer, FLAT, FP16 with valid bits, second-attribute default, identity tail | Mesa `radv_cmd_buffer.c:3657-3695`, which differs in two points: ATTR0_VALID set for a high-only input too, and the second attribute's default never used; Kyty `Graphics.cpp:1640-1698` (slot, flat); fields gfx10.json SPI_PS_INPUT_CNTL_0. The high-only case of `_10000` and the identity tail have only rank 6. Check: agrees | keep, none |
| F18 | `_10000`: DEFAULT_VAL of every f16 input takes the **high** default (827-828) | DEFAULT_VAL is attribute 0's, DEFAULT_VAL_ATTR1 attribute 1's (gfx10.json); attribute 0 is the low half, 1 the high (Mesa, same lines); the word has a default for each half (F16). So the low default, except in an input of the high half alone, where OFFSET stands for the high half. Check: agrees with this | **change**. None seen: no eboot pixel shader has an f16 input (shaders in packages not read) |
| F19 | Offsets SPI_PS_INPUT_CNTL_0 + n (774-776) | Kyty writes the same; the board reads the array as it lies (`20261107-213039-phase3`). Check: agrees | keep, none; the deviation row in `docs/PS5-ALIGNMENT.md` can close |

Totals: keep 11, change 4 (F7, F11, F12, F18), rewrite 4 (F8, F9, F10, F13).

**Shape.** The table's name and form follow OpenAGC's, and the comments and logs argue between two
projects: hence F8 and F9. F10's two statements have AnyPS5's order and masks. The
oversubscription function is laid out differently from AnyPS5's, but its helper values were written
from OpenAGC, whose source is not on this PC: its shape cannot be cleared, so F13 is a rewrite. The
create function is short copies fixed by the interface; it changes with F7 and F8. The interpolants
were written clean-room on 2026-12-21: only F18's line changes.

## 2. The output primitive by primitive type (F8, F10)

Input names: gfx10.json `VGT_DI_PRIM_TYPE`, navi10:14097-14118. GFX10 outputs: 0 POINTLIST,
1 LINESTRIP, 2 TRISTRIP, 3 RECTLIST (navi10:14347-14355). GFX11 has 3 RECT_2D and 4 RECTLIST
(soc21:16919-16925); **4 has no meaning in any GFX10 source**. "RADV" is
`radv_pipeline_graphics.h:199-243`.

| Type | Name | Today | New | Basis | Asked by |
|---|---|---|---|---|---|
| 0 | none | 2 | 2 | the register's default (Kyty `Graphics.cpp:886`; `agc-defaults.tsv` 0x29b); nothing is drawn with it. Must not stop | G (create, then update) |
| 1 | point list | 0 | 0 | RADV | C |
| 2, 3 | line list, strip | 1 | 1 | RADV | C (2) |
| 4, 5, 6 | triangle list, fan, strip | 2 | 2 | RADV | C, H; board logs 4, 5, 6 |
| 7 | 2D rectangle | 3 | 3 | GFX10's only rectangle output; GFX11 names 3 RECT_2D. Six titles pass it as a literal; calls with it are in the board logs (launcher, F) | B+0x15d626f, C+0x5e3e5c1, D+0x1e5025, E+0x74a823, F+0xa65339f, G+0x6be884 |
| 9 | patch | 2 | 2 | with a hull the value is not used (F6). Without one there is no surface to draw: the register's default, as type 0. RADV's converter has 0 there | C, D, G |
| 10, 11 | line list, strip with adjacency | 1 | 1 | RADV | G passes them through |
| 12, 13 | triangle list, strip with adjacency | 2 | 2 | RADV | G passes them through |
| 16 | triangles with W flags | 2 | 2 | by name: triangles | not seen |
| 17 | rectangle list | 4 | **3** with PRIMGEN_EN, 2 without | RADV, `radv_pipeline_graphics.h:216-217`: `is_ngg ? V_028A6C_RECTLIST : V_028A6C_TRISTRIP`, no chip condition; RECTLIST is 3 in `gfx10.json:930`. Drawn right on the board (section 7, T1). Check: favours 4 | I: literal 17 at I+0x1baa537 (with its own shader I+0x26ce140) and I+0x1bcfe6a (its clears); Kyty draws it (`GraphicsRender.cpp`, auto draw) |
| 18 | line loop | 1 | 1 | `radv_cmd_buffer.c:7269-7277` | not seen |
| 19, 20 | quad list, strip | 2 | 2 | filled quads: RADV gives 2; Kyty draws 19 filled | not seen |
| 21 | polygon | 2 | 2 | by name: a filled polygon | not seen |
| 8, 14, 15 | unused | 2 | **stop** | the chip has no such type | not seen |
| 22 and up | no name | 2 | **stop** | the same | not seen |

"Not seen" covers literals in the eboots, C's table (C+0x78bf180), G's map (G+0x6c1640) and the board
logs. A, B, D and E also pass a type from a state field that was not traced.

A wrong output value draws the wrong shape: a rectangle as one triangle (half of it missing), lines
as filled triangles, or with an undefined value nothing predictable, a hang included.

Form: the implementer writes a `switch` or a table indexed by the enum names above, under a new
name, with one function used by create and update that stops by name with the type's number.

## 3. The oversubscription (F12, F13): what each number is

Inputs, all from the geometry shader's context registers (fields: gfx10.json):

- `V` = GE_MAX_OUTPUT_PER_SUBGROUP bits 0-9, in units of 32, rounded up. 0 stops, as today.
- `P` = GS_PRIMS_PER_SUBGRP (0x291 bits 11-21) x PRIM_AMP_FACTOR (0x2d3 bits 0-8), the same units.
- `W`, waves per subgroup: the larger of V and P; for wave64 (GS_W32_EN, stages bit 22, clear) half,
  rounded down; at least 1.
- `E`, exported parameters rounded up to an even number: 2 x (SPI_VS_OUT_CONFIG bits 2-5 + 1).
  VS_EXPORT_COUNT is bits 1-5 and holds the count less one, so dropping bit 1 rounds to pairs.
  (`3 << 2` in the vectors is therefore 7 exports, 8 after rounding, not 4 as the test says.)
- `X`, position exports: 1 + PA_CL_VS_OUT_CNTL bits 21, 22 and 23 (the MISC, CCDIST0 and CCDIST1
  vectors).

Vertices that fit, without and with oversubscription, each `/ V x W` with integer division first:

| Limit | Without | With | Basis |
|---|---|---|---|
| Parameter cache | 2048 / E | 4096 / E | 1024 lines on this chip (Mesa `pc_lines`, `sdk/PROPOSAL-ngg-late-alloc.md:27`), a pair of parameters to a line (inference); NUM_PC_LINES can add up to 1024 more. NO_PC_EXPORT (bit 7): 2048 both, rank 6 |
| Exports | 128 / X x 4 | 382 / X x 4 | **rank 6 only**. Check: agrees |

- `base` = the smaller "without"; `top` = the smallest of the two "with", `budget >> 5` (wave32) or
  `>> 6` (wave64), and 1024. `target` = base + trunc(factor x max(top - base, 0)).
- target <= base: both registers 0.
- target below the export limit "without": GE_PC_ALLOC = OVERSUB_EN | (lines - 1) << 1, where lines =
  (target - pc without) x 1024 / (pc with - pc without), at most 1024, at least 1. The "less one" is
  how Mesa writes the field (the same proposal, line 28). LATE_ALLOC_GS = 127.
- else GE_PC_ALLOC = 0x7ff and LATE_ALLOC_GS = (target - export without) x 127 / (export with -
  export without), at most 127.
- budget 0: both 0. Budget 0xffffffff: 0x7ff and 127 << 16, each field at its largest.

## 4. Test vectors, worked by hand

### 4.1 Primitive state (replaces 163-260, 647-655)

- Table: one check for each type of section 2, on create and on update; stops for 8, 14, 15, 22 in a
  child process. Type 17 with and without PRIMGEN_EN; its control (AGC_SHADER_MUTATION 33) gives 2 with it.
- Hull, gs pair 3, hull pair 1, primType 9: no GS_EN: 1. GS_EN in gs: 3. GS_EN in both: 3. GS_EN in
  the hull alone: stop. Remove the `any` column and the differ counts.
- The case with primType 17 (line 249) is unchanged: its value is the hull's.
- Update: cx[1] 0x13f, type 4: 0x102 (field cleared, bit 8 kept). uc[2] 0xffff, type 4: 0xffc4.

### 4.2 Payload (replaces 665-673)

| Pairs of 0x1c2 | Result | Why |
|---|---|---|
| 0x12 | 8 | bits 0-3 are 2 |
| 0x21 | 0 | bits 0-3 are 1; bit 5 is not the field |
| 0x01 then 0x02 | 8 | the last write is 2 |
| 0x02 then 0x01 | 0 | the last write is 1 |
| 0x02 beyond the count | 0 | not a pair of the shader |

### 4.3 Oversubscription (replaces the `g_ov` rows; the last one was OpenAGC's)

Rows 1 to 5 and 7 have `vs_out = 3 << 2` (E 8), `pa_out = 0` (X 1). Columns pc and export are
"without / with".

| # | prims, amp, max_out, wave, budget, factor | V, P, W | pc | export | base, top, target | GE_PC_ALLOC | LATE << 16 |
|---|---|---|---|---|---|---|---|
| 1 | 64, 2, 96, 32, 20480, 1.0 | 3, 4, 4 | 340 / 680 | 680 / 2036 | 340, 640, 640 | 300 x 1024 / 340 = 903, less 1: **0x70d** | **0x7f0000** |
| 2 | 32, 1, 128, 32, 12288, 1.0 | 4, 1, 4 | 256 / 512 | 512 / 1528 | 256, 384, 384 | 128 x 1024 / 256 = 512: **0x3ff** | **0x7f0000** |
| 3 | 64, 1, 96, 64, 8192, 1.0 | 3, 2, 1 | 85 / 170 | 170 / 509 | 85, 128, 128 | 43 x 1024 / 85 = 518: **0x40b** | **0x7f0000** |
| 4 | 64, 4, 192, 64, 16384, 1.0 | 6, 8, 4 | 168 / 340 | 340 / 1016 | 168, 256, 256 | 88 x 1024 / 172 = 523: **0x415** | **0x7f0000** |
| 5 | 20, 1, 32, 64, 24576, 1.0 | 1, 1, 1 | 256 / 512 | 512 / 1528 | 256, 384, 384 | 512: **0x3ff** | **0x7f0000** |
| 6 | 32, 16, 128, 32, 1 << 20, 0.5; `vs_out` 0x80, `pa_out` 7 << 21 (X 4) | 4, 16, 16 | 8192 / 8192 | 512 / 1520 | 512, 1024, 768 | **0x7ff** | 256 x 127 / 1008 = 32: **0x200000** |
| 7 | 64, 2, 96, 64, 10240, 1.0 | 3, 4, 2 | 170 / 340 | 340 / 1018 | 170, 160, 170 | **0** | **0** |
| 8 | row 1 with factor 0 | 3, 4, 4 | 340 / 680 | 680 / 2036 | 340, 640, 340 | **0** | **0** |

Division order, row 1: 256 / 3 = 85, x 4 = 340; 512 / 3 = 170, x 4 = 680; 1528 / 3 = 509, x 4 = 2036.

Controls (`AGC_SHADER_MUTATION`, and the check names in `system/Makefile` that go with them):

- 1, the smaller count: row 1 gives 0x7ff / 0, row 2 gives 0x7ff / 0.
- 2, no halving: rows 3 and 4 give 0 / 0.
- 3, no minimum of 1: row 5 gives 0 / 0. The old rule (one more at 0 or 1) fails row 3 with 0 / 0,
  as rounding up would.

### 4.4 Interpolants (replaces 453-463, 478-482, 730-746)

OpenAGC's four vectors go; the file's own ten inputs (`g_own_*`) cover the same cases and serve the
update test too (10 entries, no tail). Three `_10000` values change with F18, all of low-only or
both-halves inputs whose two defaults differ:

| Entry | Defaults low, high | Old | New |
|---|---|---|---|
| 2, low half alone, produced | 1, 0 | 0x0118000b | ATTR0 0x01000000, FP16 0x80000, USE_DEFAULT_ATTR1 0x100000, DEFAULT_VAL 1 0x100, slot 11: **0x0118010b** |
| 3, both, only the high produced | 0, 1 | 0x03280133 | both ATTR 0x03000000, FP16 0x80000, DEFAULT_VAL_ATTR1 1 0x200000, OFFSET 0x20, slot 19: **0x03280033** |
| 8, low half alone, unmatched | 0, 2 | 0x01580220 | ATTR0, FP16, USE_DEFAULT_ATTR1, DEFAULT_VAL_ATTR1 2 0x400000, OFFSET 0x20: **0x01580020** |

Entries 0 and 1 (high half alone) keep the high default. The split-default case (low half, defaults
0 and 1, unmatched) becomes 0x01000000 + 0x80000 + 0x100000 + 0x200000 + 0x20 = **0x01380020**.
Control 6 becomes "the high default for every f16 input" and must fail entry 2.

## 5. To decide

1. **May the local module be a basis, or only a check?** Recommended: only a check, as
   `docs/DECISIONS.md` says. `docs/SESSION-CONTROL.md` 2.3 and the ContextStateOp notes treat such
   modules more freely, so the two texts need one answer. As a basis it would settle items 2, 3, 5
   and 8.
2. **Waves (F12)**: recommended, the larger count, halved rounding down, at least 1. "Larger" has its
   own reason; the rounding down has only rank 6 and the check behind it.
3. **Payload with a repeated pair (F11)**: recommended, the last pair (register-write order).
   Alternative: 8 if any pair has format 2, which is what rank 6 and the check give; the two differ
   only for "2, then something else". No shader seen has two pairs.
4. **f16 default (F18)**: recommended, the low default except for a high-only input.
5. **GS_EN only in the hull (F7)**: recommended, a named stop. Alternative: today's value, which the
   check confirms.
6. **Type 17**: recommended, 3 (Mesa, this chip), with board test T1 before a title depends on it.
   Alternatives: a named stop until T1; today's 4, which no GFX10 source defines.
7. **Types 8, 14, 15 and 22 up**: recommended, a named stop.
8. **Rounding of the target (F14)**: recommended, leave it; at most one unit, no title seen reaches it.
9. **The export capacities 128 and 382 (section 3)**: recommended, keep them, marked rank 6 in the
   comment. Alternative: any budget other than 0 and 0xffffffff stops, which could stop A, C or G.
10. **`sceAgcLinkShaders` as its own step** (section 8): recommended, yes, after this one.

**Decided 2026-12-22 (the main session):** 1 to 5 and 7 to 10 as recommended. **6: a named stop for type 17**, not 3:
no title asks for it, the check disagrees with 3 and no GFX10 source defines 4, so either value would be a guess;
board test T1 decides it later. (Amended 2026-12-26: 3 again, with PRIMGEN_EN; title I asks for it and T1 has its answer,
section 7.) The marked passages were cut
in this commit: the implementer starts from the tree as it is.

**Implemented 2026-12-22.** F12's Mesa line: `src/amd/common/ac_shader_util.c:888-904`,
`ac_compute_ngg_workgroup_size` (26.2.6): "1 invocation can only output up to 1 vertex and 1 primitive".

## 6. What the implementer rewrites, and OpenAGC's removal

`agc_shader.c`: comment 377-406; table and comment 411-417; 428-443; 534-570 (F7 to F9); 574-596;
599-624; 628-647 and 658-703; comments 741-748, 764-777, 790; line 827-828. The vertex group rule
(445-518), the argument stops and the import signatures stay. `test_agc_shader.c`: section 4.
`system/Makefile`: the names of controls 1, 2, 3 and 6. `loader/ariel_run.c` 329 and 483 only if the
report function goes.

**After that OpenAGC's entry can go**: no table and no vector of its would remain. Together, in one
commit, because `about-licences.sh` refuses a row without its counterpart:

- `THIRD-PARTY.md` line 12; `system/libs/LICENSE.openagc`;
- `os/br2-external/board/arielos/about-ariel.list` line 25 (`entry`) and line 35 (`row`);
- `os/README/packages.md` 366-369.

The check itself, `about-licences.sh`, stays: it is general and names no project. OpenAGC is still
cited for facts, with no copied data, in `agc_cb.c` 212 and 1819, `agc_driver.c` 249,
`agc_submit.c` 1970 and `tests/core/ctxstate_probe.c` 107. They need no licence entry, but by this
file's own reason each deserves the same look; not done here.

Documents to update with the code: `docs/PS5-ALIGNMENT.md` (the interpolant offset row closes; type
17), `av-agc/shader-functions.md` 3.2 and 3.3 (a pointer here).

## 7. Board checks

- **T1, type 17**: one rectangle list, 3 vertices, output 3. Expected: a full rectangle, judged by pixel
  readback. **Answered on 2026-12-26 by a run already made, no new test.** In RADV's matched configuration
  (`RADV_DEBUG=nohiz,nonggc`, linear target) `loadOp CLEAR` is one `DRAW_INDEX_AUTO` of 3 vertices with
  `VGT_PRIMITIVE_TYPE` 17, `VGT_GS_OUT_PRIM_TYPE` 3, PRIMGEN_EN and PRIMGEN_PASSTHRU_EN
  (`tools/radv-compare/radv_ref/cu_draws_matched_ibs.txt:1025-1147`, `:1656`: title I's stages, plus ES_EN and
  MAX_PRIMGRP_IN_WAVE). `20261106-134359-phase5-cubes` ran it on the board: each judged frame had its own clear
  color, and all 598,828 / 598,932 judged pixels were right, those outside the cubes included; a rectangle drawn as
  one triangle leaves half of them old. The command buffer is from the PC's Mesa 26.2.6, the board's was 26.2.4.
- **Output 4 is not run**: no GFX10 source defines it, it may hang, and nothing needs it. Not known: what the
  console's own library writes there (the local module check favours 4). A title that reads the pair back would
  see the difference; title I only sends it to the GPU.
- **T2, type 7**: the same readback with output 3. Board logs have titles' calls with it; whether a picture was
  judged was not verified.
- The other changes reach no call seen, so a title run proves only that nothing broke: one short run
  of D (tessellation, oversubscription) and one of F or the launcher (type 7).

## 8. Seen on the way, outside the list

- **`sceAgcLinkShaders`** (H, types 4 and 5, null third argument): the check differs from Ariel. It
  has the 32 interpolants first and the two primitive pairs last (Ariel: the reverse), and treats the
  third argument as the hull shader (Ariel refuses it). H draws on the board with today's order,
  which is expected if it writes all 34 pairs.
- **`sceAgcCreateShader`**: the check adds a non-zero program address in the header as an offset;
  Ariel stops there. No title has reached that stop.
- The 0x10000000 offsets once reported for the interpolants are a "not initialised" marker in the
  check, not what a title receives: this is why F19's deviation can close.

## 9. Not verified

Shaders inside the titles' packages (only D's dump and the eboot headers were read); the types A, B, D
and E take from state fields; LLVM was not consulted; OpenAGC's source is not on this PC, so its shape
was judged from our own comments.

Traced since (2026-12-22): the budgets of the oversubscription. No title reaches its arithmetic (F12), so
F12 changes no register in any title.

F14: against a fused multiply-add the result can differ by one unit of `target`, which can show in
NUM_PC_LINES; no title reaches it.
