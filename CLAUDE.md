# Project Ariel: context for every session

A console-style SDK (GNM / AGC-like) and minimal system software for the AMD BC-250 (gfx1013,
the PS5's sibling chip): the game owns its memory, writes its own PM4 command buffers and flips
fixed display buffers through KMS, with no Vulkan. Goal: the board becomes a mini console
(boot into a launcher, gamepad, audio), and in the end runs PS5 titles, the owner's own dumps,
unmodified (Ariel's own loader and libraries, no conversion).

## Rules

1. **Language.** Talk to the author in PT-BR. Everything in the repository is EN-US: docs,
   comments, program and tool output, test plans, commit messages. The only exceptions are the
   local hand-offs `next_prompt.md` and `next_prompt-ui.md`, PT-BR on purpose.
2. **Never invent** a register, PM4 opcode, IOCTL, field or layout. Cite the source of each
   value (Mesa `src/amd`, kernel `drivers/gpu/drm/amd`, LLVM, libdrm). If something is uncertain
   on gfx1013, say so and leave a board test ready. Undocumented behaviour is observed and
   recorded, not assumed.
3. **Closest to the PS5.** When a design has options, lead with the one closest to the PS5
   model, with no extra abstraction or compatibility layer. Check the claim against
   `docs/PS5-ALIGNMENT.md` (evidence levels), do not assert it.
4. **Propose before changing the SDK API.** Write `sdk/PROPOSAL-<topic>.md` in the format of the
   approved ones (facts with sources, options, recommendation, "To decide") and wait for
   approval. A bare "prossiga" approves the recommended options; record that in the status line.
5. **RADV is the reference.** What the SDK emits is compared with RADV on the gfx1013 drm-shim:
   state register by register, descriptors bit for bit, shader code with operands. Every check
   has a control that proves it sees the defect.
6. **Small steps**, each one buildable and testable, each explained against the PS5 model.
   Commit at the end of every working step. Tags are `v<semver>` and `daily-YYYY-MM-DD`
   (`docs/RELEASE.md`); the phase tags (`phaseN-done`) are only in the old records.
7. **Honest numbers.** State what was judged, what was not, and the tolerance with its
   derivation. Objective checks before visual answers.
8. **The board.** Ask whether it is available before planning tests on it. Plans without screen
   or sudo (`gfx-ok`) may be run directly; anything with the screen, sudo or a passphrase is run
   by the author in their own window. One monitor is shared with the dev PC. One board serves
   every track: unattended runs from the track's folder when the board is free, the author's
   manual tests in batches, one image built from one commit (`docs/WORKFLOW/parallel-tracks.md`, "Board
   sessions"); a track never puts its own image on the board.
9. **Keep the documents current** in the same commit as the work (table in
   `docs/WORKFLOW/keeping-documents-current.md`), then rewrite your track's hand-off.
10. **Parallel tracks, separate worktrees.** The SDK / system track works in
    `D:\BC-250\Project Ariel` on `main` (hand-off `next_prompt.md`); the project
    website track works in `D:\BC-250\Project Ariel-site` on `site` (hand-off
    `next_prompt-site.md`); the title E track (opened 2026-11-22 in
    `D:\BC-250\Project Ariel-title-e` on `title-e`) landed and closed on 2026-12-07: its open
    items went to `main`, the UI track and the author
    (`TODO/part3-storage-coverage-title-e.md`); the title D track (opened 2026-11-24) landed and was closed by the author on 2026-12-29
    (`TODO/part3-title-d.md`), its folder deleted; the title F track (opened 2026-11-24)
    works in `D:\BC-250\Project Ariel-title-f` on `title-f` (hand-off `next_prompt-title-f.md`
    there; paused 2026-12-16, resumed 2026-12-18, libSceAgcDriver claimed again);
    the title G track (opened 2026-12-16, paused the same day) was closed by the author on 2026-12-28, none of
    its library code landed: the branch is kept as a record only (`TODO/part3-title-g-closed.md`);
    the title I track (hardware ray tracing, opened 2026-12-23) landed and was closed on 2026-12-29
    (`TODO/part3-title-i.md`), its folder deleted; what is open in either gets a new folder from `main`;
    the power track (the GPU clock the PS5's way, opened 2026-11-26) works in
    `D:\BC-250\Project Ariel-power` on `power` (hand-off `next_prompt-power.md` there); its sub-track for the automatic
    clock (S9, opened 2026-12-14) works in
    `D:\BC-250\Project Ariel-power-clock` on `power-clock` (hand-off `next_prompt-power-clock.md`
    there) and merges back into `power`, not into `main`;
    the package track (installing packages, opened 2026-12-28) works in `D:\BC-250\Project Ariel-pkg` on
    `track/pkg` (hand-off `next_prompt-pkg.md` there).
    The USB update track (the system updated by file, with no network, opened 2026-12-28) works in
    `D:\BC-250\Project Ariel-usb-update` on `track/usb-update` (hand-off `next_prompt-usb-update.md` there); its screen is
    done on the UI track (the author, 2026-12-29; the folder `D:\BC-250\Project Ariel-usb-update-ui`, `track/usb-update-ui`, opened for it that day, is not used).
    **All graphical interface work, of any track, is done and reviewed on the UI track** (the author, 2026-12-29); each track keeps its logic.
    The release build track (GitHub's build faster and smaller, opened 2026-12-29) works in
    `D:\BC-250\Project Ariel-release-build` on `track/release-build` (hand-off `next_prompt-release-build.md` there).
    The frame generation track (an investigation up to a proposal, no product code before its approval, opened 2026-12-29) works in
    `D:\BC-250\Project Ariel-frame-gen` on `track/frame-gen` (hand-off `next_prompt-frame-gen.md` there).
    The title J track (the first title installed from a package, opened 2026-12-29) works in
    `D:\BC-250\Project Ariel-title-j` on `track/title-j` (hand-off `next_prompt-title-j.md` there).
    The title K track (a large open-world title installed from a package, opened 2026-12-31) works in
    `D:\BC-250\Project Ariel-title-k` on `track/title-k` (hand-off `next_prompt-title-k.md` there).
    The PS4 compatibility track (title P, a PS4 title: an analysis up to a proposal, no product code before its approval, opened 2026-12-29) works in
    `D:\BC-250\Project Ariel-ps4-compat` on `track/ps4-compat` (hand-off `next_prompt-ps4-compat.md` there).
    **Nothing is implemented on `main`** (the author, 2026-12-28): each feature has its own folder and
    branch; `main` receives landings, the release's steps and records of decisions.
    **Every track, present or future**
    (another title, any other task) follows `docs/WORKFLOW/parallel-tracks.md` "Rules for every track": `main`
    is the stable release line and a track lands there the steps that passed their review at the
    end of the day, after `make -j8 -k -C system check CHECK_FORCE=1` (the full run, not the cache),
    never before (a fix that changes what runs on the board: as soon as its review passes, rule 6
    there); it takes `main` often; and each part of a task has
    one owner (drawing and input: the UI track; a library's logic, a dialog's included: the
    title track). **Before implementing a missing import, on any track, claim its library**
    (`python -I tools/claims.py check|claim|release`, `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks",
    "Claims"): a library another track holds is not touched until it lands. The system image track (`os`) landed and closed on 2026-11-19: image
    work (`os/`) is done on `main`. The system UI track works in `D:\BC-250\Project Ariel-track-ui` on
    `track/ui` (hand-off `next_prompt-ui.md` there; opened 2026-12-29 on the public history, its folder before,
    `Project Ariel-ui`, is a record): it landed on `main` on 2026-11-22 and was reopened
    the same day, so a UI session and a system session can run at once; the design (`DESIGN.md`,
    `PRODUCT.md`, the look of the launcher's drawing) follows the UI's rules. It is only the visual
    implementation's track: its work reaches users through `main` alone, it never pushes or
    publishes by itself (the author, 2026-12-27). Work and commit only in your own folder; never `reset`,
    `commit --amend`, rebase or force a branch; fix with a new commit. How a track lands on
    `main`: `docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks".

## Where things are (read on demand)

| Question | File |
|---|---|
| How every session and agent works: the goal, decisions, step lifecycle, subagents, the review gate (read at every session start) | `docs/SESSION-CONTROL.md` |
| Optimization ideas (append only, not read during sessions) | `docs/OPTIMIZATION-BACKLOG.md` |
| How a track's hand-off (`next_prompt*.md`) is written: at most 250 lines, rewritten each session | `docs/HANDOFF-RULES.md` |
| Documents: at most 500 lines, how to split and what to sanitize | `docs/DOC-RULES.md` |
| What is open, what is next | `TODO.md` |
| The course review of 2026-11-12: findings, gaps against the PS5, the correction queue | `docs/REVIEW-2026-11-12.md` |
| The order of future work and why; console contract status | `docs/ROADMAP.md` |
| What was decided, what is still open | `docs/DECISIONS.md` |
| Is this the PS5 way? Evidence, API mapping, known deviations | `docs/PS5-ALIGNMENT.md` |
| What the board measured and how the hardware behaved | `docs/BOARD-FACTS.md` |
| The mini system (Phase 6, ArielOS): origin, layers, memory plan, cost against the PS5 | `docs/MINI-SYSTEM.md` |
| Sources, RADV reference tools, commands, machine traps, parallel tracks | `docs/WORKFLOW.md` (the index of its parts: `docs/WORKFLOW/`); development aids (dumps, `--pad-control`, diagnosis switches): `docs/WORKFLOW/development-aids.md` |
| Finished work in full detail | `docs/HISTORY.md`, each area's `README.md` (the layout: `README.md`) |
| A title's Patches (speed options): the parts, the file format, how to add one | `docs/TITLE-PATCHES.md` |
| The graphics pipeline so far | `tests/graphics/README.md`, `sdk/PROPOSAL-*.md`, `sdk/include/ariel/draw.h` |
| The system UI: users, screens, what the renderer can draw, brand | `PRODUCT.md` |
| The system UI's design system: tokens, components, rules | `DESIGN.md` |
| The project website: pages, every claim with its source, the web adaptation | `docs/SITE.md`; brief `.impeccable/surfaces/site-index-html.md` |
| SDK overview | `sdk/README.md`; shader compiler: `tools/shaderc/README.md`; test bench: `tools/README.md` |
| Project definition, parts II and III, legal limits | `PROJECT.md` (local, not versioned) |
| This session's goal and hand-off | `next_prompt.md` (SDK / system work, the system image included since 2026-11-19) or `next_prompt-ui.md` (system UI work, in the UI folder), local, not versioned |
| Which folder and branch a session works in | `docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks" |

## Limits that never move

- Game files, dumps and extracted shaders live only in `private/` and are never committed or
  published. Only conclusions and statistics are published.
- The board's address, user and key live only in the local `.env`.
