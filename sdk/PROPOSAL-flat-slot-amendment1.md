# Amendment 1 to the flat slot: a passthrough input is not flat (2026-12-09)

Status: **approved 2026-12-09: 5A, 6A (as improved below, at the author's request: "inclua a
melhoria e prossiga") and 7A.** Amends `sdk/PROPOSAL-flat-slot.md`
(approved 1A 2A 3A 4A). It changes which inputs count as flat for 1A and 3A. It changes no
SDK API.

## Why

Title F stopped at 3A on the board twice, at about 38 s. The stop is the same in the headless run
and in the screen run. The stop's diagnosis (screen run of 2026-12-09,
`private/games/titleF-logs/launcher-20261209-screen2.log`) shows the pixel shader at
0x210802cb00 (3748 bytes) at two draws:

- **Its first draw:** `SPI_PS_INPUT_CNTL_2` / `_3` = 0x422 / 0x423, FLAT_SHADE with OFFSET's bit 5.
  That is a **passthrough** input, not a flat one.
- **The draw that stopped:** 0x2 / 0x3, smooth.

The program reads attributes 2 and 3 only with `v_interp_mov` P10 / P20. It has 10 such reads and
no `s_getpc` / `s_setpc` / `s_swappc`.

Today the code counts any input with FLAT_SHADE as flat (`system/libs/agc_flat_slot.c`
`ariel_agc_flat_slot`: `d->cntl[a] & FLAT_SHADE`). So it rewrote the 10 reads to P0 at the
passthrough draw, and 3A fired when the same program came back with smooth inputs. By the sources
below, the title's own words are right on both chips at both draws. On gfx1013 they are right if
the board confirms the facts marked "not measured". The rewrite is what is wrong: P0 of a
passthrough input is raw v0, but the title reads P10, which is raw v1.

## Facts

| Fact | Level, source |
|---|---|
| SPI_PS_INPUT_CNTL_n: OFFSET [5:0], DEFAULT_VAL [9:8], FLAT_SHADE [10] | 1, Mesa `src/amd/registers/gfx10.json` |
| The kinds, by `bits & 0x420`: 0 smooth, 0x400 flat, 0x20 a default value, 0x420 passthrough. RADV writes passthrough for "explicit" inputs: "force parameter cache to be read in passthrough mode" | 1, Mesa 26.2.6 `src/amd/vulkan/radv_cmd_buffer.c` `offset_to_ps_input` |
| On gfx10, ACO reads vertex k of a passthrough input with VSRC (k + 2) % 3. With VSRC 0 = P10, 1 = P20, 2 = P0 (llvm-mc gfx1013), P0, P10 and P20 hold the raw v0, v1 and v2 | 1, Mesa `aco_isel_helpers.cpp:500`; LLVM `SIInstrInfo.td` `InterpSlot` |
| On the console model, a passthrough input (`(bits & 0x420) == 0x420`) is read per vertex with no subtraction | 3, AnyPS5 `ShaderStageInputInfo.hpp` `InputIsPassthrough`, `SpirvModuleEmitter.cpp:372-400` (GPL: facts read, nothing copied) |
| Ariel's interpolant mapping makes a passthrough input for a matched custom semantic: `0x20 \| producer slot \| FLAT_SHADE` | 1, `system/libs/agc_shader.c` `interp_value` |
| gfx1013, **true flat** (0x401, OFFSET 1): P0 holds the provoking value, and P10 and P20 hold 0 | 1, `uv-slots-first/-last`, `docs/BOARD-FACTS/hardware-memory-raster.md` |
| Title H's interface inputs are true flat (0x402..0x407, no bit 5), 56 pairs each. So H's rewrite stays exactly as it is | 1, `private/frames/20261115-163639-system/run-h-scene-dry` (pairs in the dumps) |
| gfx1013, read with P0 / P10 / P20: passthrough (0x421) gives the raw v0 / v1 / v2, with v0 and with v2 provoking; smooth (0x001) gives v0 / v1 - v0 / v2 - v0; a default (0x120, 0x320) gives the constant in P0 and 0 in P10 / P20 | 1, `uv-slots-pass`, `-pass-last`, `-smooth`, `-default1`, `-default3`, runs `20261209-224854-graphics` .. `-225020-`; `docs/BOARD-FACTS/hardware-memory-raster.md` |
| The first-draw input tables of title F's other 12 rewritten programs | not logged: the log prints a table only at a 3A stop |

## Question 5: what a passthrough input is to the flat slot

- **5A. Not flat. Only `(bits & 0x420) == 0x400` counts as flat for 1A and 3A.** A read of a
  passthrough input is left as the title wrote it: on gfx10 its P10 / P20 already hold raw v1 / v2,
  as on the console. With 5A, the program that stopped title F is never rewritten, and its later
  smooth draw is not a change of kind for 3A. A program rewritten at a true flat draw and drawn
  later as passthrough still stops by 3A: its P0 word would give v0 where the title reads v1.
- 5B. Keep it flat, as today. That is wrong where the three vertices differ, and title F stops
  at 3A.
- 5C. Keep a copy of the program per input table (the research's option (a)). That is not needed
  when 5A holds, and it costs the redirection of the title's PGM_LO packet.

Recommended: **5A**. Its condition is met: `uv-slots-pass` gave the raw v0 / v1 / v2
(`(128,191,191,128)`) on the board on 2026-12-09.

Scope (from the review of the 2026-12-09 commit): 5A covers 32-bit inputs only, the kind the board measured. With
FP16_INTERP_MODE set, OFFSET's bit 5 means "low half not produced" (`system/libs/agc_shader.c`
`interp_value`), not passthrough. So an fp16 input with FLAT_SHADE keeps the approved 1A rule as
before: it counts as flat, and its reads are rewritten.

## Question 6: a default input (0x20 without FLAT_SHADE) at a rewritten read

The case: a program rewritten at a true-flat draw is drawn later with that attribute as a default
input. On gfx1013 a default gives the constant in P0 and 0 in P10 / P20 (facts), which is also the
console model. So the title's original P10 / P20 word would give 0 there, and the rewritten P0 word
gives the constant's channel. The two agree exactly where that channel's constant is 0.

- **6A (improved). Per channel: continue where the result is identical, stop elsewhere.** At a
  draw where the attribute's kind changed to default (`bits & 0x420 == 0x20`), every rewritten read
  of that attribute is checked by its channel (ATTRCHAN in the read's word, kept by the 3A
  diagnostics). If every such channel's constant is 0, the run continues: DEFAULT_VAL 0 =
  (0,0,0,0), 1 = (0,0,0,1), 2 = (1,1,1,0), 3 = (1,1,1,1) (Mesa `src/amd/common/nir/ac_nir.h`
  `AC_EXP_PARAM_DEFAULT_VAL_0000..1111`). Otherwise 3A stops by name, as today. The check runs only
  on draws where the kind changed, so a normal draw costs nothing more.
  - **Guard:** an input with FP16_INTERP_MODE at a rewritten read is never classified. There,
    OFFSET's bit 5 means "low half not produced" (`system/libs/agc_shader.c` `interp_value`), so
    3A stops with a name that says fp16.
  - **Still a stop:** a program drawn first without a flat input and later with a true-flat one.
    The title's own word gives 0 on this chip where the console gives the flat value, and only a
    copy of the program per table would serve both. No title needs that yet.
- 6B. Unchanged: any default at a rewritten read stops by 3A. That is safe, but it stops where
  the console's result and Ariel's are the same.

Recommended and approved: **6A (improved)**.

## Question 7: the record

- **7A.** Record the change in four places:
  - this file;
  - a status line in `sdk/PROPOSAL-flat-slot.md` that points here;
  - "The flat slot" in `research/libSceAgcDriver-spec/registry-and-flat-slot.md`;
  - the board facts in `docs/BOARD-FACTS/hardware-memory-raster.md`, after the run.

  The deviation row in `docs/PS5-ALIGNMENT.md` gets narrower: a passthrough read is no longer
  touched.

Recommended: **7A**.

## Check and control

- **Board (done 2026-12-09, gfx-ok):** `uv-slots-pass`, `-pass-last`, `-smooth`, `-default1` and
  `-default3` gave the values in the facts table.
- **`test_agc_submit`:** a program first drawn with passthrough inputs (0x422 / 0x423) is not
  rewritten, and the same program drawn later with smooth inputs (0x2 / 0x3) does not stop. A
  program rewritten at a flat draw (0x402) and drawn later with 0x422 stops by 3A. H's case
  (0x402..0x407) is rewritten as before.
- **Control `m24`:** the old test, FLAT_SHADE alone counting as flat, must fail the first check.
- **6A tests:** a program rewritten at 0x402 continues at 0x120 when it reads `.x`, and stops
  at 0x120 when it reads `.w` and at 0x320. An fp16 input at a rewritten read stops with the
  fp16 name. Control `m25`: the old rule, where any default stops, must fail the `.x` case.
- **Title F (screen, author at the board):** the 3A stop at 0x210802cb00 is gone. Each of the
  other 12 programs keeps its flat-slot line only if its inputs are true flat.

## To decide

5. 5A (passthrough is not flat; `uv-slots-pass` agreed on the board), 5B or 5C.
6. 6A (improved: per channel, continue where the constant is 0, fp16 stops) or 6B.
7. 7A (this file, the status line, the spec, the board facts, the narrower deviation row).
