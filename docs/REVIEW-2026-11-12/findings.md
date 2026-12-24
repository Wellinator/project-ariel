# Course review of 2026-11-12: scope, verdict and findings R1 to R8

[Back to the index](../REVIEW-2026-11-12.md). Sections "the queue below" and "Code audits" named in this part are in [queue](queue.md) and the audit parts.

## What was reviewed, and what was not

- Reviewed: the document set (`docs/`, `TODO.md`, `README.md`, every `sdk/PROPOSAL-*.md` status
  line, `tests/loader/README.md`, `shell/README.md`), the git history (498 commits, 2026-11-04 to
  2026-11-12), the three worktrees (`main`, `ui`, `os`), the board runs as recorded, and the CPU
  test suites run in Docker at HEAD: `make -C tests/graphics check` and `make -C system check` (49 test
  programs) both exit 0; only the controls fail, as they must.
- **Not reviewed line by line** (the author stopped the code audits to save tokens): the
  submission and display path (`system/libs/agc_submit*.c`, `videoout.c`, the hotplug worker),
  the loader and libkernel (`system/loader/`, `kernel_*.c`, `pthread_*.c`: thread safety, errno
  translation, fault handling), the SDK core (`sdk/src`: uncited values, PM4 encodings, the
  `.asb` loader's bounds), and a sweep of `system/libs/*.c` for silent-success stubs. Each is an
  item of the queue below, one per session, with a narrow scope.

## Verdict

The direction is right and the foundation is unusually solid: Phases 0 to 5 and the Phase 7 MVP
are closed with tags, every step with a run id, a control and a register-by-register comparison
with RADV; the method (a proposal before any API change, a source for every value, honest
numbers, every deviation from the PS5 recorded) is the project's largest asset. Part III went
from loading to playing title A and hearing title B in five days, with 575 -> 243 imports nothing
supplies.

But the critical path to "the board is a console" is not where the effort is today. Of the
console contract's eight rows (`docs/ROADMAP.md`), the two still open (a fixed CPU / GPU slice on
an RT kernel; boot into the launcher) both depend on Phase 6, which has been stopped since
2026-11-10 at the image's first boot on the board. Meanwhile Part III stacks GPU-state changes the
board has not seen, and carries one structural hardware risk (the compute queues). The summary
layer of the documents has drifted a week behind the work.

## Findings, by impact

### R1. The compute queues are a structural risk, not a queue item

Facts: Mesa turns the gfx1013's compute queues off ("broken compute queue": wrong results, no
hang, cause unknown; `sdk/PROPOSAL-compute-queue/proposal.md`, facts table); the second KFD queue hung
the board (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "A second KFD compute queue hung the board"); the approved
fallback 1B (2026-11-12) submits on exactly the kernel compute queues Mesa turned off. Title C
submits on two compute queues, and most PS5 titles use asynchronous compute (`Acb`), so this is
not title C's problem alone.

Correction (2026-11-12, session 75): 1B was not untested when this was written. Step 7 ran with
the author at the board at 12:56 (`20261112-125649-system-cq`, rerun `20261112-125929-system-cq`):
title C's first compute buffer ran on its own amdgpu context on compute ring 0, no hang, a
non-zero timestamp from its `COPY_DATA`; C now stops at a graphics buffer's `sceAgcDcbJump`. Its
output was not compared, so the finding stands: "done" is not "right" on this queue.

What the PS5 does: the console's driver gives each title compute queue its own hardware queue
(the one-queue-per-slot numbering the proposal's 1A followed). What is closest here, in order:
1A (hung), 1B (untested, suspect), the graphics ring with the title's waits carried out by the
worker (option D, rejected for ordering, kept as the fallback of question 5).

To do:
- Design the graphics-ring fallback now, as an amendment ready to implement, so title C does not
  wait on board time for days: the compute buffers interleaved on the graphics ring at the
  points the title's own waits define, the worker carrying out the cross-queue labels.
- The `run-c` acceptance criterion (with the author at the board, `tests/plans/system-cq.tests`) must
  be **a compared output** (the probe's dispatch against the graphics ring's, and the four
  `COPY_DATA` values), not "buffer done": Mesa's defect is a wrong result without a hang.
- Record which of 1B / fallback is taken as a `docs/DECISIONS.md` row.

**Closed 2026-11-13.** The fallback was designed and built (amendment 1, F1 A), the criterion
written (`tests/plans/system-cq.tests`), and the board run with the author
(`20261113-133922-system-cq`) compared both paths: 128 checks, 0 bad on each, controls seen.
By F2 A 1B stays and the fallback was removed (`docs/DECISIONS.md`, 2026-11-13). The probe
judges two shaders and the wait / copy order, not the queue in general: Mesa's switch stays a
known risk, and a title's wrong compute output would reopen this. `run-c` reaches
`sceAgcDcbJump` on 1B.

### R2. Phase 6 is the critical path to the console, and it is stopped

Everything accepted "because there is no system service yet" resolves only on the image
(`docs/PS5-ALIGNMENT.md`, "Known deviations"): the title runs as root; the display fd travels in
an environment variable; each process reads the pad itself; one audio port per process, no
mixer; Home held ends the title (the PS5 opens its menu over the running game); the title is told
9,459 MiB of direct memory, not 13,824. The `os` track has eight commits (builder, kernel 6.18.62,
first image, QEMU boot, board survey, board boot prepared); the first board boot failed at DHCP
with no `boot.log` on the ESP (`next_prompt-os.md`). Pending there too: the image's FFmpeg is
6.1.5 where `ariel-run` links the board's 8.1.3 (`.so.62`).

To do: when the board is back, the image's first boot (read the ESP before rewriting the disk)
has the same priority as the Part III screen round. Without it the "console" claim cannot be
tested. The `os` track's docs (`TODO.md`, `docs/WORKFLOW.md`, `docs/DECISIONS.md` differ from
`main` by hundreds of lines) need a merge forward so a session on `main` does not read Phase 6
as "not started".

### R3. A backlog of GPU-state changes the board has not seen

Everything since 2026-11-12 09:17 is offline: the HTILE amendment 1 (the SH and
uconfig banks of the internal default groups written before every title buffer, among them
`COMPUTE_DESTINATION_EN_SE2/SE3` all ones on a two-SE board, `SPI_SHADER_PGM_RSRC4_PS` and
`COMPUTE_DISPATCH_TUNNEL`, against RADV's words; the last two hold RADV's since 2026-12-22), the 1B
compute context (2026-11-12), the flip worker's hotplug rewrite (2026-11-12), shader fusion
(2026-11-12), patches and predication
(2026-11-12), the reverb (2026-11-12), libSceHttp handles (2026-11-12), the v8 defaults (2026-11-12).

The default-register values are rank 6 (OpenAGC's and AnyPS5's tables are one lineage,
`research/libSceAgc-spec/sources-and-init.md`, "Provenance"), and "that the console applies them as the state each
title buffer starts from is an assumption no source has measured" (`docs/PS5-ALIGNMENT.md`).
`DB_HTILE_SURFACE` 0x40000 from the same tables fixed title B's squares, which supports the
reading; the generalisation to three banks is not yet observed.

To do: validate in order of risk, headless first (`run-a`, `run-b`, `run-h`), one change per run
where a regression would be ambiguous (the commits above are the bisection points); the
amendment's own rule applies (a regression takes A1 B, `SE2/SE3` = 0, first). Then `run-c` (R1)
and `run-b-away` (the hotplug) with the author present.

### R4. The summary layer of the documents is a week behind (rule 9)

**Done 2026-11-12** (session 75, queue item 1): every row of the table below fixed; Phases 4,
5, the Phase 7 MVP slice and Part III's course and steps 1 to 5 collapsed into
`docs/HISTORY.md` (`TODO.md` 1773 -> 1271 lines, the open items carried). `ui_test`'s glyph
samples changed text, so its board case (`tests/plans/shell.tests`, gfx-ok) runs again with the
next board round.

The per-step files are current (proposal bodies, `docs/PS5-ALIGNMENT.md`, `docs/BOARD-FACTS.md`,
`docs/DECISIONS.md`, `docs/WORKFLOW.md`); the files a new session reads first are not. Found by
the documentation audit of this review:

| Where | What it says | What is true | Fix |
|---|---|---|---|
| `TODO.md` "## Now" (lines 9-44) | "Part II started... Next: more of the title's shaders"; "Now: the MVP slice of Phase 7"; "next, Phase 4" | Phases 4, 5 and the MVP closed 2026-11-06 (tags); Part III since 11-07: A plays from the launcher (2026-11-11), B heard and on screen, C and H headless; the offline queue F1..F7; Phase 6 on `os` | A 10-line block: Part III (A/B/C/H, what waits for the author), Phase 6 on `os`, UI on `ui`, pointers to the hand-offs |
| `README.md` lines 16-19 | "In progress: the vertex stage on the NGG path... one triangle drawn on the board" | NGG done on the board and on screen 2026-11-05; Phases 4, 5, 7 MVP, Parts II and III and `system/` absent from the list | Rewrite the two bullets and the per-area list |
| `docs/ROADMAP.md` | "Last updated 2026-11-05"; line 31 NGG "not yet on screen"; line 34 Phase 6 "not started"; lines 168-178 Part III "up to the first thread call", "needs the NGG stage on screen" | NGG on screen 11-05; Phase 6 steps 1-6 on `os`; Part III as above; the SDK items Part III actually needed were the compute preamble, the placed display and the overlay plane | Update the header, the contract table and the Part III paragraph; point the title H numbers at `research/import-coverage.md` |
| `TODO.md` marks | `[~]` NGG (65, 71), HTILE (144), instanced cubes (219), telemetry (246), library (427), overlay (530), lots 4-8 (843-872), Part III steps 4-5 (1312, 1408); `[ ]` Phase 5 (281), Phase 6 (360), storage layout (719), hotplug (1210); III.3 / III.4 "fork", "converted game" (1758-1762) | All done or superseded (`docs/DECISIONS.md`; tags `phase4-done`, `phase5-done`, `phase7-mvp-done`; the no-conversion decision of 2026-11-07) | `[x]` with the open sub-items kept; strike III.3 / III.4 |
| `TODO.md` size | 1766 lines, 159 KB; Part III (718-1764) is a per-run narrative | The header claims "where the project stands and what is open"; the collapse into `docs/HISTORY.md` at each tag happened once (Phase 3) | Collapse Phases 4, 5, 7 MVP and Part III steps 1-5 into `docs/HISTORY.md`; leave open items and one line per done phase |
| `docs/HISTORY.md` | Only "Phase 3, closed" | Phases 4, 5 and the MVP closed 11-06 with tags | Add the three sections as Phase 3's was |
| Proposal status lines | `game-library` "step 3 waits for the author"; `storage-layout` "step 2 waits"; `title-loader` "step 4 under way"; `agc-runtime` "item 6.1 under way"; `telemetry`, `htile` no "done"; `ngs2` "step 1 done"; `compute-queue` headline "1A (B if the probe fails)" | All done (`shell/README.md`, `20261110-123906-system`, `tests/loader/README.md`, the tags); step 2 of ngs2 and the reverb done; 1B taken (2026-11-12) | Record the dates; "1B taken 2026-11-12" in the compute-queue headline |
| `docs/DECISIONS.md` "Accepted deviations" (146-151) | Three deviations | 53 rows in `docs/PS5-ALIGNMENT.md` | One sentence pointing at the table |
| `docs/DECISIONS.md` | No row for `PROPOSAL-agc-runtime.md` amendment 1 (DCC decompressed before each flip, approved 2026-11-08); rows 2026-11-07 (binner) before 2026-11-06 (prim state) | `docs/PS5-ALIGNMENT.md` cites the amendment | Add the row; fix the order |
| `docs/PS5-ALIGNMENT.md` line 316 | batch 3b "the offline, loopback-only network" | Superseded 2026-11-10 (the network is real); line 329 carries the note, 316 does not | Add the note |
| `docs/ROADMAP.md` line 142 | "`sdk/PROPOSAL-input.md` amended" | No amendment in the file | Add the stub or drop the word |
| `sdk/README.md` line 16, 135-139 | "graphics shader stages (legacy VS, PS)"; the 132 vs 66 us finding "not confirmed yet" | NGG default since 11-05; settled 2026-11-04 | One line each |
| `tests/loader/README/step-4.md` line 127 | "One title at a time... title B waits at sceAudioOutInit" | Amended 2026-11-09 (coverage by library); the file never mentions coverage | A dated amendment line and a pointer to `research/import-coverage.md` |
| `docs/WORKFLOW/keeping-documents-current.md` documents table | No row for `docs/MINI-SYSTEM.md`, `research/<lib>-spec.md`, "a phase closes -> `docs/HISTORY.md`" | Why R4 happened | Add the rows |
| Language | PT-BR sentences as evidence in `sdk/PROPOSAL-ngs2-reverb.md` 20-21; PT-BR glyph-sample strings in `shell/ui_test.c` 106-114 | Quoted approvals in status lines are allowed by rule 4; a full PT-BR sentence as evidence and test strings are not | Translate; keep "prossiga" in parentheses only; EN-US glyph samples with the same accented letters |
| `next_prompt.md` (local) | 1380 lines, a log of sessions 20-73 | The author's rule of 2026-11-10: concise steps so the context does not degrade | Rewritten in this review: standing orders, the state, the queue; the log archived in `private/` |

### R5. Console-contract gaps with no step yet

| Gap | PS5 | Ariel today | Step |
|---|---|---|---|
| GPU hang recovery | A hung title does not take the system down | `sdk/PROPOSAL-title-launch.md` point 6: "a later probe"; nothing tested | A probe on the board: a title buffer with an endless `WAIT_REG_MEM`, the launcher keeping its lease and the display after the kernel's reset |
| Home held | Opens the control centre over the running game; the game is closed from the switcher (`docs/PS5-ALIGNMENT.md`, "The system over a running title") | Ends the title after 1.0 s | The overlay plane is there (`--fps`); the menu over a running title is UI-track work with a proposal (the lease must include the overlay: offline item F7) |
| libSceNetCtl "no link" while the network is real | A console on a network answers IP obtained | Deliberate until the real-network batch (`docs/DECISIONS.md` 2026-11-11) | Keep; the real-network batch is scope that only title H pulls, after R1 and R2 |
| Determinism: flips and rendering waits carried out by CPU workers polling at 50 / 100 us, a DCC decompress pass per flip, 2 s stops | The CP and the system carry them out | Accepted under "the macro goal first" (2026-11-07) | Polish; the contract promises p99 / jitter, so the cost is measured when polish starts (`docs/MINI-SYSTEM.md`, "To measure") |

### R6. Provenance and licence of the register-default tables

**Decided and done 2026-11-12** (session 75): kept as data; the lineage is stated in the
header of the three generated files and in the script that wrote them. **Superseded 2026-12-22**: the
files and the script are gone, the tables rewritten from permissive sources
(`research/clean-room/agc-defaults.md`, `docs/DECISIONS.md`).

The three table files of that day were generated from OpenAGC (Apache-2.0), and the review
of 2026-11-12 found that OpenAGC converted its tables from a "reference emulator" file in
AnyPS5's (GPL-2.0) format and version map (`research/libSceAgc-spec/sources-and-init.md`, "Provenance"). The
values are facts (the numbers a console writes), which is why the project treats them as data;
but the generated file's Apache notice now rests on a GPL lineage. For the author to settle
against the project's legal limits (`README.md`, "What Ariel is not"): keep as data with the provenance stated in
the file's header, or regenerate the tables from the project's own readings.

### R7. An intermittent CPU test

`system/test_videoout` failed once with "pending 1" (a timing check) and passed three times in a
row after it (session 48, `next_prompt.md` archive). A time-dependent check in the suite that
guards every commit can hide a real regression. To do: find the check, make it deterministic (a
fake clock through the `g_sops` table the hotplug work added, or a bound derived from the worker's
step), with a control.

**Done 2026-11-13** (session 81). The check: "pending 1", read after `sceVideoOutSubmitFlip`
while the port's flip worker can already show the flip at the next vblank of the headless 60 Hz
grid (a test thread descheduled across that vblank reads 0). "pending 2" had the same race, and
the spacing checks ("one vblank apart >= 12 ms", "not two < 30 ms", "three apart >= 45 ms",
"shown within 40 ms") judged the waiter's wall clock. Now: two test hooks in `videoout.c`,
`ariel_videoout_hold_flips()` (the worker takes no flip while held) and
`ariel_videoout_flip_vblanks()` (the vblank a recent flip was submitted in and the one it was
shown at, the worker's own record); the pending counts are read with the worker held, the
spacing judged as vblank indices (first flip: submission + 1; rate 0: + 1; rate 2: + 3), the
wall-clock times printed only. Controls: held, no event in 50 ms and the count still 1; the
two rates' checks are each other's control. Mutations run once: a hold with no effect fails 3
checks, a worker ignoring the flip rate fails "three vblanks apart"; 10 runs in a row, 255
checks, 0 bad. Not changed, still wall-clock and judged with a margin: the vblank waits and
events (14.6..18.7 ms), the vblank status time (2 ms), the unread-vblank count (3..4 after a
50 ms sleep), the fake-screen cases (1 s bound 990..1300 ms, 40 ms on the clock, 500 ms
looks); a flake in one of them is the next R7.

**A second one, fixed 2026-11-16** (session 119). `system/test_agc_submit`, "flat slot: a program
running past GPU-visible memory stops", failed 2 of 6 runs. Not timing: the flat-slot scan's
`visible()` (`system/libs/agc_flat_slot.c`) kept a 4 KiB page as visible after checking one word
of it, and the test's GPU-visible arena, 64-byte aligned, ended inside its last page, so the scan
read the statics after the arena; the word it stopped at was the low half of the `g_log` pointer,
which ASLR changes per run. The title's mappings are whole 16 KiB pages, so runs on the board were
not affected. Now a page is kept only when all of it is visible, the arena is 16 KiB aligned, and
a check ends the visible part inside a page with a `v_interp_mov` of attribute 44 after it; the
old cache, planted once, fails that check. 50 runs in a row, 0 bad.

### R8. A title's folder ID reached a versioned file

`research/libSceHttp-spec.md` line 4 carried title H's folder ID since the 2026-11-12 commit (session 65),
against the rule "label H, never its folder ID in a versioned file" (`docs/ROADMAP.md`,
`docs/DECISIONS.md` 2026-11-09). Removed in this review's commit. The pre-commit leak check in the
hand-off (`git grep` of every folder name under `private/games`) was not run that session; it
is to be run before every commit, and the hand-off now carries it among the standing traps.

