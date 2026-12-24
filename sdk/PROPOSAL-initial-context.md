# Proposal: the console's initial context state before the title's buffer (2026-11-10)

Status: **approved 2026-11-10** (a bare "prossiga": options 1B, 2A, 3A) and implemented the same
day: `k_initial_ctx` in `sdk/src/draw.c`, the check in `system/test_agc_submit.c` (49 checks; the
proposal's `system/tests/` path below is that file), on the board `20261110-164109-system` (B lit
in every 5 s window, `4070 4058 12 12 6 6 11 7 10`; A, C, H as before; `docs/BOARD-FACTS/scanout-formats.md`, "B
with the console's initial context"). Proposed 2026-11-10. It changes what the system preamble
(`ariel_cmd_gfx_system_preamble()`, `sdk/PROPOSAL-title-submit.md` option 1A) writes (rule 4), and
reopens that proposal's choice "no PS5 defaults written by the system" with a fact found since.
Note (2026-11-11): after this initial context the system now also writes the context registers of
the internal default groups of the title's `sceAgcInit` version (`sdk/PROPOSAL-htile-surface.md`
2B), so `DB_HTILE_SURFACE` (0x00040000) joins the registers where that context and AnyPS5's differ.
**Note (2026-12-22)**: the list was rewritten clean-room and the quoted rows of the old table are
removed. It is now **92 registers**, by the rule of `research/clean-room/agc-defaults.md` section 7
(Kyty's value, different from Linux's clear state, no memory surface, not already set by the
preamble), generated into `sdk/src/initial_ctx.h`: 11 registers more and one value changed. The board
results below are of the 81 of 2026-11-10; the 92 wait for steps 11 to 13 of section 10 there.

## What is needed

Title B flips black buffers (`docs/BOARD-FACTS/scanout-formats.md`, "Why B's buffers are black"): it never writes
`CB_COLOR_CONTROL`, and after the kernel's `CLEAR_STATE` that register is 0, `MODE CB_DISABLE`, so
no draw writes a pixel. Written by the system preamble as `0x00cc0010`, B's buffers light up
(experiment and control in that entry). B also leaves four more registers unwritten that title A
writes. A title runs on the state the console leaves before its buffer; when that state is not the
console's, the title draws wrong without trapping (the silent failure the author asked to avoid
first). The question is which registers and which values that state holds.

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| B's buffers contain no `CLEAR_STATE` (type-3 opcode 0x12): buffer 1 holds one NOP only, buffer 2 opcodes 0x10, 0x27, 0x49, 0x58, 0x63, 0x64, 0x76, 0x7a, 0x9f. So what the system writes before them is what B's draws see | 1, `private/dumps/run-b` (`ARIEL_SUBMIT_DUMP`), headers walked one by one |
| After the kernel's `CLEAR_STATE` and Ariel's preamble, **84 context registers** differ from the initial context AnyPS5 gives a title's queue. Of those, B writes none of `CB_COLOR_CONTROL`, `PA_CL_CLIP_CNTL`, `PA_SC_MODE_CNTL_0`, `DB_ALPHA_TO_MASK`, `PA_SC_CONSERVATIVE_RASTERIZATION_CNTL`, nor `DB_STENCILREFMASK(_BF)`; A writes all seven. Neither writes viewports 1-15, `CB_BLEND1..7_CONTROL` or `DB_DEPTH_BOUNDS_MAX` in its first buffers | 1 (our clear state: Linux `clearstate_gfx10.h`; `sdk/src/draw.c` `k_preamble_ctx`), 3 (AnyPS5 `6c1efc7` `libSceAgcDriver/Execution/include/QueueState.hpp:220-252`); "written" from the run logs `20261110-144704-system` |
| AnyPS5's queue starts from that set, and its `CLEAR_STATE` resets the context to the same set with one change (`SPI_PS_IN_CONTROL` 2): it models the console's clear state as the PS5 defaults, not Linux's | 3, AnyPS5 `QueueState.hpp:254-279`, `Execution/src/Pm4.cpp:1113-1115` |
| The libSceAgc register-default table of that day (version 11, what `sceAgcGetRegisterDefaults2` hands the title) agreed with AnyPS5's initial context on **81 of the 84**. The values written today, each with its source: the rows with `initial_ctx` = `yes` of `research/clean-room/agc-defaults.tsv` | compared by script, 2026-11-10; today's values: 3, Kyty `4733b7e` |
| The three that disagreed: `DB_DEPTH_BOUNDS_MAX` (Kyty 0 = the clear state), `PA_SU_SC_MODE_CNTL` (Kyty 0x240; clear state 0x4; A and B both write it), `SPI_PS_IN_CONTROL` (not in the table; clear state 2; A and B both write it). Since 2026-12-22 `PA_SU_SC_MODE_CNTL` is in the list, with Kyty's value | 3, the TSV; 1, Linux `clearstate_gfx10.h` |
| Kyty's hardware context starts with `CB_COLOR_CONTROL` mode 1 and ROP 0xCC, `VPORT_SCISSOR_ENABLE` set and every `PA_CL_CLIP_CNTL` field 0; its default table carries `CB_COLOR_CONTROL` 0x00cc0010 under the same type key `0xe24f806d` | 3, Kyty `4733b7e` `Emulator/Graphics/HardwareContext.h:248-262, 347-356`, `src/Graphics/Graphics.cpp:840` |
| What the values mean, and that each is what Mesa writes for the same neutral state: `0x00cc0010` = `MODE CB_NORMAL`, `ROP3 ROP3_COPY` (RADV `radv_cmd_buffer.c:13069`); `0xaa00` = the four `ALPHA_TO_MASK_OFFSET` 2 (RADV `:13246`, radeonsi `si_state.c:379`, alpha to coverage without dither); `PA_SC_MODE_CNTL_0` 0x2 = `VPORT_SCISSOR_ENABLE` (RADV `:13280`, radeonsi `si_state.c:966`); `0x20010001` = `COLOR_SRCBLEND` and `ALPHA_SRCBLEND` `BLEND_ONE`, `SEPARATE_ALPHA_BLEND`, `ENABLE` 0 (blending off); `PA_CL_CLIP_CNTL` 0 = clipping on, `DX_CLIP_SPACE_DEF` 0 (z from -w to w) | 1, Mesa 26.2.6 `src/amd/registers/gfx10.json` (fields decoded by script), `src/amd/vulkan/radv_cmd_buffer.c` |
| The scissor that `VPORT_SCISSOR_ENABLE` turns on is already the full 16384 x 16384 window after `CLEAR_STATE` (`PA_SC_VPORT_SCISSOR_n` equal in both sets) | 1 + 3, the same comparison |
| Setting `0x28808` alone in the preamble: B `4070 4058 10 10 10 12 12 11 11` lit pixels of 4096 per 5 s; control without it all 0 | 1, `20261110-153329-system`, `-153645-system` |

Not known: whether a real console's driver writes these registers before a title's buffer, or
whether B relies on them for another reason. No PS5 measurement exists (rank 1 of
`docs/PS5-ALIGNMENT.md`); two emulators agree on the state (rank 5), and the default table agrees
with both. (Corrected 2026-11-12: the table of that day was converted from AnyPS5's format and data,
`research/libSceAgc-spec/sources-and-init.md` "Provenance", so the table and AnyPS5 are one lineage: rank 6, except
the registers Kyty, independent, also holds, such as `CB_COLOR_CONTROL`.) B's draws are the arbiter inside those ranks: a black buffer rejects the Linux clear
state as the console's.

## Options

### 1. Which registers the system writes after `CLEAR_STATE`

- A. Only the seven that some title (B) draws with and never writes. Fixes B today; the next title
  that leaves another default unwritten fails silently again, which is what this step is for.
- **B. The 81 registers where the default table and AnyPS5's initial context agree and differ
  from the clear state, with the table's values (recommended).** The state both emulators model
  as the console's, each value checked against Mesa's meaning (above). The three that disagree
  keep the clear state (`PA_SU_SC_MODE_CNTL` 0x4 is open, see below). 81 context writes in a
  few packets (consecutive addresses: viewports 0-15, blends 0-7), once per submission.
- C. Every context group of the default table: not a state, a set of per-type defaults.

### 2. Where

- **A. In `ariel_cmd_gfx_system_preamble()` only, after `k_preamble_ctx` (recommended).** The
  SDK's own `ariel_cmd_gfx_default_state()` (SDK programs, the RADV comparisons) keeps its words
  byte for byte. A table `k_initial_ctx` in `sdk/src/draw.c`, each line with its sources.
- B. In `system/libs/agc_submit_gpu.c`, after the SDK preamble. Splits one preamble over two files.

### 3. The check

- **A (recommended).** A new section of `system/tests/test_agc_submit.c`: walk the preamble's
  words, every one of the 81 registers written once after `CLEAR_STATE` with the value of the v11
  table (the second copy in the tree, read at test time); the three
  disagreeing registers not written. Control: the expected list with one value changed gives
  exactly one mismatch. `tests/graphics/draw_ib_test` unchanged (the SDK default state's words).

## Concretely (1B, 2A, 3A)

1. `sdk/src/draw.c`: `k_initial_ctx` written by `emit_preamble()` when `fixed` is false;
   `draw.h` and `sdk/README.md`: what the system preamble now holds.
2. `system/tests/test_agc_submit.c`: section and control above; `make -C system check`.
3. Board, headless gfx-ok: `run-b` (expected: lit pixels in every 5 s window, at least the first
   two near 4096 as in the experiment; the later fall to 10-12 is the next step, read with
   `ARIEL_SUBMIT_DUMP_AT` near 700), `run-a` (no regression: buffers and lit windows as
   `20261110-153329-system`), `run-c`, `run-h` (stop where they stopped).
4. Docs: `docs/PS5-ALIGNMENT.md` (the initial context, rank 5, the three disagreements),
   `docs/DECISIONS.md`, `docs/BOARD-FACTS.md` (B with the state), the status of
   `sdk/PROPOSAL-title-submit.md`, `TODO.md`.

Risk recorded before the run: `PA_CL_CLIP_CNTL` goes from clipping off to clipping on with GL
z range for B (it writes neither). If B's lit count falls against the `CB_COLOR_CONTROL`-only
experiment, that register is the first to read, and the result goes to `BOARD-FACTS.md`.

Open: `PA_SU_SC_MODE_CNTL` (the sources differ; both titles write it, so no run tells them apart
today); settles when a title draws without writing it. Since 2026-12-22 it holds Kyty's 0x240.

## To decide

1. Which registers: A (the seven), **B (the 81 the two sources agree on)** or C (the whole table)?
2. Where: **A (the system preamble in `draw.c`)** or B (`agc_submit_gpu.c`)?
3. The check: **A (`test_agc_submit`, against the v11 table, with a control)**?
