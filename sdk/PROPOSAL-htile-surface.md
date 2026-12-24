# Proposal: who writes DB_HTILE_SURFACE before a title's buffer (2026-11-11)

Status: **approved 2026-11-11, options 1A, 2B, 3A** (the author: "I prefer right paths to short
ones", choosing the console's mechanism over the first recommendation 2A); **implemented
2026-11-11**: `ariel_agc_internal_ctx` (`system/libs/agc_submit.c`, the version's groups through
`agc_internal_groups()` in `agc_defaults.h` rather than a getter in `agc.c`, so the board-free test
reaches it), called from the preamble in `agc_submit_gpu.c` (made again when the version changes);
`system/test_agc_submit.c` 98 checks with the controls of 3A; headless `20261111-155600-system`
PASS (A and B as before; `docs/BOARD-FACTS/community-and-milestones.md`). The SH and uconfig comparison is in `TODO/part3-title-h-runs.md`.
Version 8 (title H): its internal groups since 2026-11-12, 4 context registers with
DB_HTILE_SURFACE `0x00040000`; `test_agc_submit` 135 checks; at that date not
run on the board. Step 6, the screen run of B: the author
started B from the launcher (`20261111-200118-phase7-kms`, build of 2026-11-11, 281 s, no key) and
saw no visual problem, so 0x00040000 holds (by eye, one run).
**Note (2026-12-22)**: the default tables were rewritten from permissive sources
(`research/clean-room/agc-defaults.md`), and the rows this file quoted are removed. The decisions, the
board results and `DB_HTILE_SURFACE` `0x00040000` stand; the internal values that changed have not run
on the board (section 10 there).
**Amendment 1 (2026-11-12, approved the same day, A1 A, A2 A, A3 A; the author: "Prossiga"; implemented the same day offline, not run on the board yet)**: the SH and uconfig banks of the same
internal groups (the section "Amendment 1" at the end). `ariel_agc_internal_ctx` became
`ariel_agc_internal_regs` (`system/libs/agc_submit.c`); `test_agc_submit` 153 checks.
Proposed the same day. It changes what the system preamble
(`ariel_cmd_gfx_system_preamble()`, `sdk/PROPOSAL-initial-context.md`) writes after
`CLEAR_STATE` (rule 4), and adds a fourth register to that proposal's list of registers where the
sources disagree.

## What is needed

Title B's walls show solid squares of one colour, 48 px on a side, in every session
(`TODO/part3-title-h-runs.md`, "The author's play of title B", item 3). B's depth target of 642 x 362
(`Z_32_FLOAT`) has HTILE on (`DB_Z_INFO.TILE_SURFACE_ENABLE` 1) and B never writes
`DB_HTILE_SURFACE`, so the register stays at the kernel's clear-state value 0: `PIPE_ALIGNED` 0.
With the diagnostic key `ARIEL_DIAG_HTILE=pipe-aligned` (the preamble writes RADV's GFX10 value
`0x00040002`) the author saw no square on the screen, also where they always show; without the
key, in the same session and build, they showed as always (`docs/BOARD-FACTS/community-and-milestones.md`,
`20261111-134016-system-kms` and `-134930-system-kms`). The key is a diagnostic, not the console's
way. The question is what the console holds in `DB_HTILE_SURFACE` when a title's buffer starts,
and who puts it there.

## Facts from the sources and the board

| Fact | Level, source |
|---|---|
| B's depth-target register list (the `{offset, value}` arrays its `LOAD_CONTEXT_REG_INDEX` packets load) holds 16 registers, in this order: `0x010 0x011 0x012 0x013 0x014 0x015 0x01a 0x01b 0x01c 0x01d 0x01e 0x002 0x005 0x007 0x00b 0x00a` (`DB_Z_INFO` .. `DB_DEPTH_SIZE_XY`); no `0x2af` in any list of the dumped submissions | 1, `private/frames/20261110-211700-system-kms/run-b-burst/dcb-*` (`ARIEL_SUBMIT_DUMP`), scanned by a scratch script; session 44 found no `DB_HTILE_SURFACE` write in B's buffers either |
| B initialises libSceAgc with version 10 and reads both tables: `sceAgcInit_0090(.., 10)`, `sceAgcGetRegisterDefaults2(10)`, `sceAgcGetRegisterDefaults2Internal(10)` | 1, `captures/20261111-134930-system-kms/tests/run-b-burst-htile-pipe.full.log`, lines 702-704 |
| Version 10's depth-target group holds the 16 registers B copies, without `DB_HTILE_SURFACE`; that register has a group of its own, an **internal** one in version 10. In version 11 (what title A's version 13 gets) the depth-target group has 17 registers, `DB_HTILE_SURFACE` at position 13, where title A's code writes its bits 19-20 | 1, the titles' own code (B copies 16 pairs, A 0x88 bytes; A+0x3a8dc2..+0x3a8fa4); `research/clean-room/agc-defaults.md` section 4 |
| The value Ariel hands out is `0x00040000`: `PIPE_ALIGNED` 1, `FULL_CACHE` 0, `RB_ALIGNED` 0, no VRS encoding. It is Ariel's choice: RADV sets `PIPE_ALIGNED` for every GFX10 HTILE, and title A keeps that bit from the default (A+0x3a8f0c) | `research/clean-room/agc-defaults.md` section 5; fields: Mesa 26.2.6 `src/amd/registers/gfx10.json` (`PIPE_ALIGNED` bit 18, `FULL_CACHE` bit 1) |
| On the console, `sceAgcInit` builds the public and the internal defaults of the title's version ("5. Calls register defaults init, 6. Calls register defaults internal init", read from the FW 5.50 library), and the driver receives both as `{offset, value}` pairs per bank through `sceAgcDriverNotifyDefaultStates(cx, sh, uc, counts)`. What the driver then does with the pairs (load them as the context's default state, when) is not known: OpenAGC calls its own use of them "pending hardware validation"; AnyPS5 leaves the function unsupported | 3, OpenAGC `src/game_compat.c:588-598`, `src/driver_sony_exports.c:164-171, 277-310`, `src/driver_prospero.c:1499-1504`; AnyPS5 `libSceAgcDriver/Export.cpp:60`, `tests/UnsupportedDiagnostics.cpp:32` |
| AnyPS5's initial queue context does not list `0x2af` (so 0 there, as Linux's clear state), and AnyPS5 reads `PIPE_ALIGNED` only for multisampled depth | 3, AnyPS5 `Execution/include/QueueState.hpp` (no `0x2af`), `Graphics/src/State.cpp:465-468` |
| OpenAGC's own depth-surface helper writes `DB_HTILE_SURFACE` = `PIPE_ALIGNED` when HTILE is on | 3, OpenAGC `src/graphics.c:2611-2613` (`agcGfx1013SetDepthSurface`) |
| Mesa always lays HTILE out pipe-aligned on GFX10 (`hTileFlags.pipeAligned = 1`) and writes `FULL_CACHE` + `PIPE_ALIGNED` with it; so an HTILE laid out pipe-aligned and read with `PIPE_ALIGNED` 0 has its 8 x 8 tiles addressed elsewhere: the squares' size (8 x 8 texels scaled by 6 = 48 px) | 1, Mesa 26.2.6 `src/amd/common/ac_surface.c:2373`, `ac_descriptors.c:1065-1066`; the squares' grid: `TODO/part3-title-h-runs.md` item 3 (session 44) |
| The board saw `0x00040002` (RADV's value) remove the squares, by eye, one run; `0x00040000` had not been on the board when this was written (since then: no square, by eye, one run, `20261111-200118-phase7-kms`) | 1, `20261111-134930-system-kms` |

Also found by the same comparison, not part of this proposal (recorded in `TODO/part3-title-h-runs.md`): the
internal groups of that day also moved `PA_SC_NGG_MODE_CNTL` and `SPI_INTERP_CONTROL_0` away from the
preamble's words, RADV's. Both values changed on 2026-12-22 and are now RADV's (`0x200`, `0x86b`).

## Options

### 1. Which value

- **A. `0x00040000` (`PIPE_ALIGNED` only), the value of every version of both tables
  (recommended).** The console's value as far as any source shows; no source gives `FULL_CACHE`.
  Not yet seen on the board: one screen run of B confirms it (below).
- B. `0x00040002`, RADV's GFX10 value, the one seen to remove the squares. Closer to what was
  measured, further from the console's tables (`FULL_CACHE` has no PS5 source).

### 2. How the system writes it

- A. One more register in the system preamble's initial context (`k_initial_ctx`,
  `sdk/src/draw.c`), for every title. Every version's tables give the same value, so the
  preamble does not depend on the title's `sceAgcInit` version. A shortcut: it copies one value
  of the console's data path instead of the path.
- **B. The console's mechanism: the system writes, after the preamble, the context registers of
  the internal groups of the version the title passed to `sceAgcInit` (what the driver receives
  through `sceAgcDriverNotifyDefaultStates`) (approved).** The same data the console's driver
  gets, per version. It rests on one assumption no source has measured: that the driver applies
  the pairs as the state before each title buffer (recorded in `docs/PS5-ALIGNMENT.md` as such).
  It also moves `PA_SC_NGG_MODE_CNTL` and `SPI_INTERP_CONTROL_0` to
  the tables' values (the other six context registers already hold them); the headless runs
  below judge that risk. The SH and uconfig banks of the internal groups are compared with the
  preamble in the implementing step and reported; writing them needs an amendment here.

### 3. The diagnostic key and the check

- **A (recommended).** `ARIEL_DIAG_HTILE=pipe-aligned` is retired (the preamble now holds the
  register; its count of the title undoing the value is not needed: B never writes it); `off`
  stays. `system/test_agc_submit.c`: for versions 10 and 11 (13 gets 11), the walk of the
  submission's preamble finds every context register of that version's internal groups written
  after the initial context with the table's value (9 for version 10, `DB_HTILE_SURFACE`
  `0x00040000` among them; 8 for version 11); with no `sceAgcInit` none is written. Control: the
  expected list with one value changed (`0x2af` = `0x00040002`) is exactly one mismatch.
  `tests/graphics/draw_ib_test` and the SDK's own default state unchanged (RADV's words).
- B. Keep `pipe-aligned` as a variant that writes RADV's `0x00040002` instead, for comparing the
  two values on the board.

## Concretely (1A, 2B, 3A)

1. `system/libs/agc.c`: a getter for the internal groups of the recorded `sceAgcInit` version
   (the tables `sceAgcGetRegisterDefaults2Internal` hands out).
2. `system/libs/agc_submit_gpu.c`: after `ariel_cmd_gfx_system_preamble()`, the context-bank
   registers of those groups (bank 0), in table order, one `SET_CONTEXT_REG` each; a log line
   once ("the internal defaults of version N: K context registers"). No `sceAgcInit` yet:
   nothing written, said once in the log.
3. `system/libs/agc_submit.c`, `agc_private.h`: the `pipe-aligned` variant removed (an unknown
   value still stops the run, now naming `off` as the only one).
4. `system/test_agc_submit.c`: the section and control above; `make -C system check`.
5. Board, headless gfx-ok: `run-b` and `run-a` (no regression from the two moved registers: B
   lit and at 300 flips per 5 s, A's buffers and flips as `20261111-100742-system`).
6. Screen, by the author when back: `run-b-burst` without any key: expected no square, also at
   the places where they always show. If they show with `0x00040000`, the next run is option 1B,
   and the difference (`FULL_CACHE`) goes to `docs/BOARD-FACTS.md`.
7. Docs: `docs/PS5-ALIGNMENT.md` (the internal defaults after the preamble, rank 5, the
   unmeasured assumption of 2B), `docs/DECISIONS.md`, `docs/BOARD-FACTS.md`, `TODO/part3-title-h-runs.md` (item 3
   closed after the screen run; the item on the two registers closed by this step), the status
   line here and a note in `sdk/PROPOSAL-initial-context.md`.

## To decide

1. Which value: **A (`0x00040000`, the tables')** or B (`0x00040002`, RADV's)? **A, approved.**
2. How: A (one register in the preamble's initial context, every title) or **B (the internal
   groups of the title's version)**? **B, approved.**
3. The key and the check: **A (`pipe-aligned` retired, `test_agc_submit` with a control)** or B
   (keep a variant for RADV's value)? **A, approved.**

## Amendment 1: the SH and uconfig banks of the internal groups (2026-11-12)

Status: **approved 2026-11-12, options A1 A, A2 A, A3 A** (the author: "Prossiga", the recommended options); **implemented 2026-11-12** by "Concretely" 1-3 and 5 (`ariel_agc_internal_regs`, the compute queue's preamble in `agc_submit_gpu.c`, `test_agc_submit` 153 checks, the controls' counts 1, 11 and 4); step 4, the board runs, still to do. Option 2B above writes only the
context bank (bank 0) of the internal groups and said: "The SH and uconfig banks of the internal
groups are compared with the preamble in the implementing step and reported; writing them needs
an amendment here." This is that amendment. It changes what the system writes after the preamble
for a title's buffers; the SDK's own preamble (`ariel_cmd_gfx_system_preamble()`,
`ariel_cmd_compute_system_preamble()`, RADV's words) does not change.

### Facts

**The table of values that stood here is removed (2026-12-22).** It quoted data of GPL lineage,
replaced since by `research/clean-room/agc-defaults.md` and its TSV (the rows with `v8i`, `v10i`,
`v11i`); section 5 there gives each value's reason. What the amendment rests on, with today's data:

- **Now the preamble's own words** (RADV's, `sdk/src/draw.c`): `SPI_SHADER_PGM_RSRC4_PS`,
  `COMPUTE_DISPATCH_TUNNEL`, `COMPUTE_DESTINATION_EN_SE0/SE1`, `COMPUTE_START_X/Y/Z`. The first two
  have changed, and the new values wait for steps 6 and 10 of the board plan (section 10 there).
- **Still different from the preamble**: `COMPUTE_DESTINATION_EN_SE2/SE3`, all ones (the reset value,
  `gc_10_1_0_default.h:2315, 2317`) against RADV's 0 for SEs the board does not have (Mesa
  `ac_cmdbuf.c:66-72`; 2 SEs, `docs/BOARD-FACTS/machine-and-clock.md`).
- **Not written by the preamble**: the shader checksums, `SPI_SHADER_PGM_RSRC4_GS` and `_HS`,
  `GE_PC_ALLOC`. Without the groups a title's buffer finds there whatever the ring's previous user
  left (SH and uconfig registers are not reset by `CLEAR_STATE`; seen on the board in
  `20261108-072658-system`). `RSRC4_HS` and version 11's `SPI_SHADER_PGM_CHKSUM_HS` have changed too:
  steps 7 and 8.

What the sources do not answer, for the record:

- What the console's driver does with the pairs (the same assumption as 2B: it makes them the
  state a title buffer starts from). Not measured by any source.
- Which queue they apply to. `sceAgcDriverNotifyDefaultStates(cx, sh, uc, counts)` carries the
  banks, not a queue (OpenAGC `src/driver_sony_exports.c:164-171`).
- What a CU mask for an SE the chip does not have does (`SE2/SE3` all ones on a 2-SE board): no
  source. The PS5's SE count is not recorded in this repository's sources.
- The three groups of bank 3, the config space (`CfVgtHsOffchipParam`, `CfNop`,
  `CfTessellationFactorMemory`): out of this amendment, not written.

### Against `docs/PS5-ALIGNMENT.md` (checked 2026-11-12)

- **Evidence level of the values.** None is a PS5 measurement. When this was approved they were rank
  6, one emulator lineage. Since 2026-12-22 each has a source or a reason of its own: Kyty (level 3);
  RADV and AMD's headers (level 1 for the chip, not for what a PS5 holds); Ariel's choice (no
  evidence). `DB_HTILE_SURFACE` alone has a board observation (B's squares, by eye), and its value
  did not change. Option A extends the data path to two more banks; it does not raise the evidence,
  and its board runs are the only arbiter.
- **The mechanism.** `sceAgcDriverNotifyDefaultStates` is the AGC counterpart (level 3, OpenAGC);
  that the driver applies the pairs to each title buffer stays the unmeasured assumption of 2B.
- **The queue split of A2 is Ariel's, not the console's.** No source says which queue the pairs
  reach (the call carries banks, not a queue). A2 A follows the compute preamble Ariel already
  gives both queues; it is a choice of consistency, not a PS5 fact. Both A2 options are equally
  unsourced.
- **Departure from RADV (checklist item 3).** As approved, a title's buffers no longer saw RADV's
  words for `RSRC4_PS`, `SE2/SE3` and `DISPATCH_TUNNEL`, in the system path for titles only (SDK
  programs and the RADV comparisons unchanged). Since 2026-12-22, of these, only `SE2/SE3` differ.
  Recorded at the `ariel_cmd_gfx_system_preamble()` row of `docs/PS5-ALIGNMENT.md`.
- **Deviations from the PS5 (checklist item 6).** Option A1 B (`SE2/SE3` at 0) would be one, a
  row in "Known deviations". Version 13 gets the v11 groups; whether the console has internal values
  of its own for 13 is not known.

### Options

#### A1. What is written

- **A. Every SH and uconfig register of the internal groups of the title's version, with the
  table's value, after the system preamble (recommended).** The console's data path as 2B
  already follows it for the context bank, the same data per version, no Ariel value in between.
  It changes the four differences on the board, each with an unknown effect named above.
- B. The same, except `COMPUTE_DESTINATION_EN_SE2/SE3`, which keep RADV's device-derived 0 for
  SEs the board does not have. A device adaptation (one value of the console's path replaced),
  to choose only if A shows harm on the board.
- C. Nothing more (today): the four differences stay reported only.

#### A2. On which queue

- **A. The graphics ring gets all of them; a compute queue (`sdk/PROPOSAL-compute-queue.md`) gets
  the compute registers among them (`COMPUTE_*`), after its own preamble (recommended).** Both
  queues already get the compute half of the preamble (`sdk/src/draw.c:370`,
  `system/libs/agc_submit_gpu.c:540`), so both start from the same compute state, as today.
  `SPI_SHADER_*` and `GE_PC_ALLOC` mean nothing to a dispatch and stay off the compute queue.
- B. The graphics ring only. The two queues would then start from different compute state.

#### A3. The check

- **A (recommended).** `system/test_agc_submit.c`: for versions 8, 10 and 11, the walk of the
  graphics submission's preamble finds every SH and uconfig register of that version's internal
  groups written after the preamble's own writes with the table's value (v8: 15 SH; v10: 15 SH
  and 1 uconfig; v11: 12 SH and 1 uconfig), and the compute queue's preamble its `COMPUTE_*`
  ones (v8 9, v10 9, v11 8); with no `sceAgcInit`, none. Controls: the expected list with one
  value changed is exactly one mismatch; the walk cut after the
  preamble's own writes finds every register that differs, and those never written, as mismatches
  (today's counts: `research/clean-room/agc-defaults.md` section 10). The log line becomes "the internal
  defaults of version N: K context, S SH, U uconfig registers after the preamble".
  `tests/graphics/draw_ib_test` and the RADV comparisons unchanged (the SDK's preamble does not change).

### Concretely (A1 A, A2 A, A3 A)

1. `system/libs/agc_submit.c`: `ariel_agc_internal_ctx()` writes bank 1 with `SET_SH_REG`
   (`0xB000 + 4 * offset`, offsets below `0x400`) and bank 2 with `SET_UCONFIG_REG`
   (`0x30000 + 4 * offset`), in table order after the context bank; bank 3 is skipped (said in
   the comment); a second entry, for the compute queue, writes only the SH offsets of
   `COMPUTE_*` (the registers `gfx10.json` names `COMPUTE_*`: `0x204-0x206`, `0x216`, `0x217`, `0x219`, `0x21a`, `0x22a`, `0x27d`).
2. `system/libs/agc_submit_gpu.c`: the compute queue's preamble calls it after
   `ariel_cmd_compute_system_preamble()`; the log line above, once per queue.
3. `system/test_agc_submit.c`: the section and controls of A3; `make -C system check`.
4. Board, headless gfx-ok: `run-a`, `run-b`, `run-h` and `run-c` (the compute queue): no
   regression (A's buffers and flips as `20261111-155600-system`, B lit at 300 flips per 5 s, H
   stops where it stopped, the compute queue's buffers done). If one regresses: option A1 B
   for `SE2/SE3` first, then the registers one at a time with a diagnostic key, and the finding
   to `docs/BOARD-FACTS.md`.
5. Docs: `docs/PS5-ALIGNMENT.md` (the same rank-5 assumption, now over three banks),
   `docs/DECISIONS.md`, `TODO/part3-title-h-runs.md` (the item on the SH banks closed), the status line here.

### To decide (amendment 1)

1. What is written: **A (every SH and uconfig register of the version's internal groups)**, B
   (A, with `SE2/SE3` kept at RADV's 0) or C (nothing more)?
2. On which queue: **A (graphics all; compute queue its `COMPUTE_*` ones)** or B (graphics only)?
3. The check: **A (`test_agc_submit` per version, with the two controls)**?
