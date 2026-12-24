# Proposal: a title's DB_SHADER_CONTROL with Z_ORDER RE_Z on the BC-250 (2026-12-11)

Status: **approved 2026-12-11 as a temporary correction, the recommended options 1A 2A 3A** (the
author: "implemente a correção temporária para que possamos prosseguir com o titulo"). Title F
track. The search for the cause (1C) goes on; see "The cause, first lead".

## Why

Title F froze the BC-250 in every run since 2026-12-07, always inside its first 3D frame: a
graphics buffer of about 34,350 dwords whose wait at dword 11605 never completed. The kernel's gfx
ring reset failed each time and the board needed a power cycle. On 2026-12-11 the cause was
isolated with headless runs (`ariel-dialog-host`, `--pad-control`):

| Run | Change | Result |
|---|---|---|
| remote1 | the GFX10 GE_CNTL rule (`PROPOSAL-ge-cntl-vert-grp.md`) | froze at 11605 |
| remote3 | `ARIEL_AGC_NOP_DRAWS=9808:9808` (the culling draw) | froze at 11605 |
| remote4 | `ARIEL_AGC_NOP_DRAWS=9808:11592` (44 draws) | passed 11605, 15687, 15782, 16145; froze before 19876 |
| remote5 | `ARIEL_DIAG_HTILE=off` (applied: DB_Z_INFO 0x00000183 in the dump) | froze at 11605 |
| remote6 | Z_ORDER RE_Z rewritten to EARLY_Z_THEN_LATE_Z, nothing else | **ran the whole 150 s, 8197 flips, the board alive** |

## Facts

| Fact | Level, source |
|---|---|
| `DB_SHADER_CONTROL` is context register 0x2880C (context offset 0x203); `Z_ORDER` is bits 5:4: LATE_Z 0, EARLY_Z_THEN_LATE_Z 1, RE_Z 2, EARLY_Z_THEN_RE_Z 3; `KILL_ENABLE` is bit 6 | 1, Mesa 26.2.4 `src/amd/registers/gfx10.json` |
| Title F's two freezing spans (dwords 9826..11592 and 17704..19828 of the buffer) are the only ones with DB_SHADER_CONTROL 0x60: RE_Z with KILL_ENABLE (a depth pre-pass and a shadow pass with alpha test, no color target). Every draw of the buffer that completes has 0x10 or 0x00, on the same depth targets, with depth writes and HTILE | 1, the remote1 buffer decode (`private/`), run remote4 |
| With only that field changed (0x60 to 0x50) the title runs | 1, run remote6 (`private/`) |
| RADV never writes RE_Z: `z_order` is EARLY_Z_THEN_LATE_Z, or LATE_Z for a PS that writes memory without early tests | 1, Mesa `src/amd/vulkan/radv_shader.c:1974-1975` |
| radeonsi never writes RE_Z either. Its table allows EarlyZ_Then_ReZ for a PS with no early tests and no memory writes, says "Don't use ReZ without profiling" and the code sets EARLY_Z_THEN_LATE_Z there | 1, Mesa `src/gallium/drivers/radeonsi/gfx/si_state_shaders.cpp:1730-1759` |
| At the freeze GRBM_STATUS has DB, SC, PA, SPI, SX and GE busy, no wave is resident, no VM fault is logged | 1, run remote2 (debugfs `amdgpu_regs`, the wave reader) |
| The pixel shaders of those draws end as ACO's do: `exp null ... done` on both paths; SPI_SHADER_COL_FORMAT is not zero, so export memory is allocated | 1, the disassembly; Mesa `radv_pipeline_graphics.c:3136-3158` |
| Ruled out on the board or by reading: GE_CNTL, the fully-culled NGG bug, HTILE, DB_DFSM_CONTROL (FORCE_OFF by the internal defaults), unmapped indices | 1, the runs above |
| Why RE_Z freezes here and not on the console is **not known**: another register the console's driver programs, or a difference of the BC-250's silicon or firmware | open |

RE_Z and EARLY_Z_THEN_LATE_Z are expected to give the same picture (not compared on screen yet): both run the depth test again after a PS that
may kill; they differ only in when pixels are rejected (cost).

## Options

### 1. What a title's RE_Z becomes

- **1A (recommended): EARLY_Z_THEN_LATE_Z (1).** What Mesa writes for a PS that kills, on this
  chip, and what run remote6 proved. A deviation from the console recorded in
  `docs/PS5-ALIGNMENT.md` until the cause is found.
- 1B: EARLY_Z_THEN_RE_Z (3). Closer to the title's value, allowed by radeonsi's table, never
  written by Mesa and not tested on the board; a test costs a possible power cycle.
- 1C: keep RE_Z and look for the register that makes it work. No lead today; title F stays
  blocked meanwhile.

### 2. Where

- **2A (recommended): in the submit walk**, on every DB_SHADER_CONTROL a title's graphics buffer
  writes (register arrays of LOAD_CONTEXT_REG_INDEX and SET_CONTEXT_REG), in the title's memory,
  where `ARIEL_DIAG_HTILE` already acts. It covers every route a value takes (shader specials,
  arrays the title builds itself). One line in the run's log at the first change.
- 2B: in `sceAgcCreateShader`, on the shader's specials. Misses values a title writes itself.

### 3. Scope

- **3A (recommended): every title, always**, as the GE_CNTL rule: the freeze takes the whole
  board. `ARIEL_AGC_REZ=keep` leaves the title's value, for the search of 1C.
- 3B: only pure RE_Z with KILL_ENABLE (title F's case). Narrower, but RE_Z without kill is
  untested and Mesa never writes it either.

## Test and control

`test_agc_submit`: a buffer with DB_SHADER_CONTROL 0x60 in a register array reads 0x50 after the
walk (the SET_CONTEXT_REG route calls the same function and has no test of its own;
`ARIEL_AGC_REZ=keep` is not tested either); 0x10, 0x00 and 0x70 are untouched; mutant m37 leaves the value and the test
must fail. Board: title F, headless, 150 s without a stop (run remote6 repeated from the commit).

## The cause, first lead

A comparison of the version 10 public defaults Ariel handed out that day with what Ariel leaves
before a title's buffer, over the registers title F's buffer never writes, found 16 that differ
(2026-12-11). The first is `PA_SC_MODE_CNTL_1` (0x28A4C): Ariel leaves the kernel CLEAR_STATE's 0,
and Mesa sets three of its fields "always 1" (MULTI_SHADER_ENGINE_PRIM_DISCARD_ENABLE,
FORCE_EOV_CNTDWN_ENABLE, **FORCE_EOV_REZ_ENABLE**; `radv_cmd_buffer.c:4651-4654`,
`si_state.c:3311`). Others: `PA_SC_BINNER_CNTL_0`, `DB_COUNT_CONTROL`, `DB_RMI_L2_CACHE_CONTROL`,
`PA_SC_BINNER_CNTL_1`. Whether the console's driver starts a title's buffer from the public defaults
is an assumption (`docs/PS5-ALIGNMENT.md`). The test: title F with `ARIEL_AGC_REZ=keep` and those
registers at the defaults' values; if it runs, this rule is replaced by writing them (its own
proposal).

**Note (2026-12-22)**: the default tables were rewritten from permissive sources
(`research/clean-room/agc-defaults.md`). The values of `PA_SC_MODE_CNTL_1`, `PA_SC_BINNER_CNTL_0` and
`DB_COUNT_CONTROL` have changed, so the count of 16 is of that day; the new ones wait for the board
steps in section 10 there (20, 22, 23).

## Amendment 1 (2026-12-11): the cause, and the correction that replaces the rule

Status: **waiting for approval.**

Run remote8 kept the title's RE_Z (`ARIEL_AGC_REZ=keep`) and wrote one register after the internal
defaults: `PA_SC_MODE_CNTL_1` with Mesa's three "always 1" bits set and the rest 0. The title
ran its 150 s (5348 flips), the board alive. With that register at the kernel CLEAR_STATE's 0 the
same RE_Z froze the board in seven runs. So the cause is Ariel's starting state, not RE_Z and not
the BC-250's silicon: the title never writes `PA_SC_MODE_CNTL_1` and relies on what it finds.

| Fact | Level, source |
|---|---|
| The three bits are MULTI_SHADER_ENGINE_PRIM_DISCARD_ENABLE (17), FORCE_EOV_CNTDWN_ENABLE (25), FORCE_EOV_REZ_ENABLE (26) | 1, Mesa `gfx10.json` |
| RADV and radeonsi set those three in every draw state, commented "always 1" | 1, Mesa `radv_cmd_buffer.c:4651-4654`, `si_state.c:3311` |
| The public default Ariel hands out for versions 10 to 13 is RADV's whole word for one sample, `0x760201bc`, the three bits among its fields (since 2026-12-22; the value has changed and the new one waits for the board, step 23). What the console holds is not known: Kyty has 0 | 1 for the word, `research/clean-room/agc-defaults.md` section 5; 3, Kyty |
| Ariel's system preamble does not write the register (its own SDK draws do: `sdk/src/draw.c:293`, the fixed state) | 1, `sdk/src/draw.c` |
| Which of the three bits matters was not separated (one run) | open |
| Measured, not explained: the GPU time per frame was 20.7 ms in remote8 and 8.9 ms in remote6 (the rule). One run each, the title's state on screen not compared | 1, the runs' logs |

Options:

- **A1 (recommended): the system preamble writes `PA_SC_MODE_CNTL_1` with the three bits for every
  title version, and the RE_Z rule is removed.** The title's values reach the GPU unchanged again.
  Mesa calls the bits "always 1" on this chip, and a title that writes the register itself still
  wins (the preamble comes first). Which word to write, the three bits alone (what remote8 ran) or
  RADV's whole word, is open since 2026-12-22.
- A2: the version's own public default. Closest to the tables; version 8 has no public table.
- A3: all the registers that differ from the public defaults. Wider than the evidence; each
  needs its own check (binning, the count control). A queue item, not this step.
- A4: keep the rule as well as A1. Two corrections for one cause.

To decide: A1 (recommended), A2, A3 or A4. The frame time difference is looked at before the rule
is removed: one run of A1 without `keep` against one with, the same menu.

## As built

`system/libs/agc_submit.c` `rez_rule`, called for every context register a title's buffer writes
(register arrays and SET_CONTEXT_REG); one log line at the first change; `ARIEL_AGC_REZ=keep`.
`test_agc_submit` ("rez:" checks), mutant m37 (`AGC_REZ_MUTATION`).

## To decide

1. What RE_Z becomes: 1A (recommended), 1B or 1C.
2. Where: 2A (recommended) or 2B.
3. Scope: 3A (recommended) or 3B.
