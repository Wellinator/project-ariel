# Workflow: parallel tracks, the rules for every track, board sessions, claims

Part of [Workflow](../WORKFLOW.md), the how-to of the project.

## Parallel tracks

Several sessions can work at once. Each track has its own git worktree, branch and hand-off, so
none touches another's files, index or `HEAD`. (Set up 2026-11-06, after a `reset` in one
session undid a commit the other had just made in the shared folder; the system image track
added 2026-11-10.)

| Track | Folder | Branch | Hand-off (local, PT-BR) |
|---|---|---|---|
| SDK, system software, the system image (`os/`), board | `D:\BC-250\Project Ariel` | `main` | `next_prompt.md` |
| System UI (`impeccable`, `shell/design/`, the launcher's screens), and the screens the other tracks ask for: on the public history since 2026-12-29 (the folder before, `D:\BC-250\Project Ariel-ui` on `ui`, is a record: no work there) | `D:\BC-250\Project Ariel-track-ui` | `track/ui` | `next_prompt-ui.md` |
| Project website (`site/`, GitHub Pages) | `D:\BC-250\Project Ariel-site` | `site` | `next_prompt-site.md` |
| Title E's missing imports (Part III, `system/libs/`): **closed 2026-12-07**, landed on `main`; open items to `main`, the UI track and the author (`TODO/part3-storage-coverage-title-e.md`) | (deleted) | `title-e` | (none) |
| Title D's missing imports and its board runs (Part III; since 2026-11-24): **closed 2026-12-29** by the author, landed on `main`; what is open: `TODO/part3-title-d.md` | (deleted) | `title-d`, on the old history only | (none) |
| Title F's missing imports and its board runs (Part III; since 2026-11-24, `TODO/part3-title-f.md`): paused 2026-12-16, **resumed 2026-12-18**, libSceAgcDriver claimed again | `D:\BC-250\Project Ariel-title-f` | `title-f` | `next_prompt-title-f.md` |
| Title G's missing imports (Part III; opened 2026-12-16, paused the same day): **closed 2026-12-28** by the author, none of its library code landed on `main`; the branch is kept as a record only (`TODO/part3-title-g-closed.md`) | `D:\BC-250\Project Ariel-title-g` | `title-g` | (none) |
| Title I's missing imports and its board runs (Part III; since 2026-12-23, `TODO/part3-title-i.md`): the first title whose executable holds hardware ray tracing instructions. **Closed 2026-12-29** by the author, landed on `main` | (deleted) | `title-i`, on the old history only | (none) |
| Title J's missing imports and its board runs (Part III; since 2026-12-29, `TODO/part3-title-j.md`): the first title installed from a package | `D:\BC-250\Project Ariel-title-j` | `track/title-j` | `next_prompt-title-j.md` |
| Title K's missing imports and its board runs (Part III; since 2026-12-31, `TODO/part3-title-k.md`): a large open-world title installed from a package | `D:\BC-250\Project Ariel-title-k` | `track/title-k` | `next_prompt-title-k.md` |
| The GPU clock the PS5's way: clock reading, power model from activity, the kernel's power management (since 2026-11-26, `research/bc250-ps5-power-model.md`) | `D:\BC-250\Project Ariel-power` | `power` | `next_prompt-power.md` |
| The automatic GPU clock (S9's investigation: run M, the counters' sample, the M-P refit, the policy; then S10), a sub-track of the power track: it branches from `power` and merges back into `power` when done, not into `main` (the author, 2026-12-14) | `D:\BC-250\Project Ariel-power-clock` | `power-clock` | `next_prompt-power-clock.md` |
| Installing packages: Debug Settings and the Package Installer (since 2026-12-28, `TODO/pkg.md`, `sdk/PROPOSAL-pkg-install.md`) | `D:\BC-250\Project Ariel-pkg` | `track/pkg` | `next_prompt-pkg.md` |
| The system update by file from a USB drive, with no network (since 2026-12-28, `sdk/PROPOSAL-system-update.md` point 5): the logic and the state; its screen is the UI track's | `D:\BC-250\Project Ariel-usb-update` | `track/usb-update` | `next_prompt-usb-update.md` |
| Not used: opened on 2026-12-29 for the screen of that update, which the author gave to the UI track (`track/ui`) the same day, with all graphical interface work of any track (the contract: `shell/UPDATE-USB-UI.md`) | `D:\BC-250\Project Ariel-usb-update-ui` | `track/usb-update-ui` | `next_prompt-usb-update-ui.md` |
| The release build on GitHub, faster and smaller: the compiler made once, caches from `main`, KVM, no leftovers (since 2026-12-29; approved by the author 2026-12-28) | `D:\BC-250\Project Ariel-release-build` | `track/release-build` | `next_prompt-release-build.md` |
| Frame generation: what it needs on this board and whether to do it, up to a proposal; nothing implemented in the product before the author approves it (since 2026-12-29, `TODO/frame-gen.md`) | `D:\BC-250\Project Ariel-frame-gen` | `track/frame-gen` | `next_prompt-frame-gen.md` |
| PS4 compatibility: what title P, a PS4 title, needs to run on this board and whether the PS5's way exists on gfx1013, up to a proposal; nothing implemented in the product before the author approves it (since 2026-12-29, `TODO/ps4-compat.md`) | `D:\BC-250\Project Ariel-ps4-compat` | `track/ps4-compat` | `next_prompt-ps4-compat.md` |

### Rules for every track

These apply to **every track**: the ones in the table above and any track opened later, for
another title or any other task (the author, 2026-11-24). A new track's hand-off points here.

1. **`main` is the stable release line, always ready to be pushed: nothing enters it untested** (the author,
   2026-12-31). **Nothing is implemented on it** (the author, 2026-12-28:
   working on `main` delays the other tracks and stops progress in parallel). Every feature, and
   every fix that is not a few lines, gets its own folder and branch, `main`'s own areas (rule 3:
   the SDK, the system software, the image) included. `main` receives landings, the release's
   steps and the records of decisions. A track lands on `main` only **steps that passed** their review gate
   (`docs/SESSION-CONTROL.md` section 5), **at the end of the day**, after
   `make -j8 -k -C system check CHECK_FORCE=1` (every group, no cache) passed in its folder; while
   working, only the step's targeted tests run (the author, 2026-12-11, `docs/DECISIONS.md`). A
   step that has not passed never lands. Rule 6 is the one exception to the end-of-day timing.
2. **Land every day, take `main` often.** To keep tracks from drifting apart and conflicting, a
   track runs `git merge main` at the start of each session, whenever `main` has moved, and before
   landing; and at the end of each working day it lands every step that passed that day, never
   holding them for later days or until the track pauses. How: "Landing" below.
3. **Each part of the work has one owner track.** A track does only the part of a task that is
   its own and hands the rest to the owner, never doing it itself:
   - **The system UI track owns everything drawn and the user's input on it**: system dialogs and
     screens, overlays, the on-screen keyboard, the launcher, the design (`DESIGN.md`,
     `PRODUCT.md`, `.impeccable`, the look of `*_draw.h`). It is **only** the track of the visual
     implementation: **its work reaches users through `main` alone** (the author, 2026-12-27). It
     never pushes, tags, publishes a release or puts an image on the board by itself: it lands its
     reviewed steps on `main` ("Landing" below), and `main` publishes them with the author's ok.
   - **A title track owns the logic of the PS5 libraries its title imports**, including a system
     dialog's or screen's: state machine, errors, result words, with the approved class C answer
     while nothing is drawn (`research/import-coverage/table.md`), so the title runs past these
     calls in its tests. A row with no approved answer stays a named stop. The UI track later
     draws the dialog on top of the same library code, and the result then comes from the user.
   - **`main` owns the SDK, the system software, the image and the board tooling.**
   - What a track needs from another owner is written in a versioned file landed on `main` (for
     a title: `research/title-<x>-system-ui.md`, as `research/title-e-system-ui.md`) and told to
     the author; a track never writes in another track's folder or hand-off.
4. **Claims** (below) hold for every track that implements a missing import.
4a. **A change to `system/` is tried on the board by `ariel hot`** (the author, 2026-11-24: the
   development default): only `ariel-run` and its NID names, built by the image's recipe from the
   track's folder, swapped on the running ArielOS in about 45 s, no image and no reboot; the next
   title the launcher starts runs it, until the board's next boot (`os/README/board.md`, "Hot
   swap of ariel-run"). Run it from the track's own folder (in a board batch: from the batch's
   folder, 4b), with no title open. A change outside
   `system/` (the launcher, the init, the kernel) needs a new image: it waits for the next board
   batch (4b), never an `ariel update` from the track's folder.
4b. **The board is shared, in two modes** ("Board sessions" below; the author, 2026-12-02):
   unattended runs (`ariel test` of `gfx-ok` plans, `ariel hot` with headless title runs) from
   the track's own folder on `main`'s image, one at a time, when the board is free, the board
   left as found; the author's manual tests and every new image in one batch built from one
   commit. A track never runs `ariel update` or `ariel sync` from its own folder.
5. **A new track** follows "A further track" at the end of this section and these rules from its
   first step.
6. **A fix that changes what runs on the board lands on `main` the same day its review passes**
   (the author, 2026-12-17, `docs/DECISIONS.md`): a freeze, a register rule, title loading;
   never held until the track pauses, so the next `main` image, and every batch's return to
   `main`, carries it. It is the exception to rules 1 and 2 (the full check and the landing at the
   end of the day, the author, 2026-12-11; every other step keeps them): it lands as soon as its
   review passes, without waiting for the end of the day, and the landing gate is still
   `make -j8 -k -C system check CHECK_FORCE=1` (every group, no cache; 492 s on 2026-12-17), run in the track's folder for that landing, that day, after the review passed and
   `git merge main`, then the fast-forward ("Landing" below). Open, for the author: whether
   `ariel hot` from a track's folder must refuse a folder that does not contain the board image's
   commit.

- **Branch names, tags, releases** (the author, 2026-12-22, `docs/DECISIONS.md`): from the first
  release on, a new track's branch is `track/<name>` and short work is `feat/`, `fix/` or `docs/`;
  the branches in the table keep their names until then. A tag `v<version>` or `daily-YYYY-MM-DD`
  starts a public image build ([RELEASE.md](../RELEASE.md)): only the author pushes one, on `main`,
  after the board test, never from a track.
- The system image track (`os`, `D:\BC-250\Project Ariel-os`, 2026-11-10 to 2026-11-19) landed on
  `main` by fast-forward on 2026-11-19 and closed (the author); its work (`os/`) continues on
  `main`, its queue in `TODO/part1-phase6-image.md`, "Image 0.4".
- The system UI track (`ui`, `D:\BC-250\Project Ariel-ui`, 2026-11-06 to 2026-11-22) landed on
  `main` by fast-forward on 2026-11-22 and closed (the author): what was left of the UI needed
  `main`'s work in the same step (the title copy's helper, the image's launcher package). It was
  **reopened the same day** (the author: a UI session and a system session at once in the main
  folder shared the files, the index and `HEAD`): the folder was made again from the branch
  `ui`, fast-forwarded to `main`, and UI work is done there, with its own hand-off
  `next_prompt-ui.md` and its own rules (the design is the UI's: `DESIGN.md`, `PRODUCT.md`,
  `.impeccable`, the look of the launcher's drawing). It takes `main` with `git merge main`
  and lands by fast-forward at the end of each step, as below. Since the public repository's
  history was restarted (2026-12-24), `D:\BC-250\Project Ariel-ui` is still on the old one, whose
  commits never enter the new repository: work for the next version is done in a worktree of the
  new history, and what exists only in the old one is applied there again as new commits. When a
  screen needs a track that has not landed (the update's page: `feat/system-update`), its branch
  starts from that track's, and lands on `main` right after it.
- Work, build and commit only in your own folder. Never `reset`, `commit --amend`, rebase or
  force-push; fix a commit with a new one.
- A track takes `main`'s work with `git merge main`, run in its own folder, at
  the start of a session and before landing.
- Landing a track's work on `main`: in that track's folder `git merge main`
  (conflicts resolved there), then in the main folder `git merge --ff-only <branch>`. A fast-forward only moves `main` to a commit that
  already contains it. If the main folder has uncommitted changes in a file the merge touches,
  git refuses and changes nothing: try again after that session commits.
- Shared documents (`TODO.md`, `docs/DECISIONS.md`, this file, `CLAUDE.md`): each track edits its
  own sections; git merges separate hunks without help.
- **Board sessions: unattended runs alone, manual tests in one batch** (the author, 2026-12-02).
  Several tracks, one board: the image on the pendrive, `ariel hot`'s `ariel-run`,
  `~/ariel-lab/src` and the games' folders are each one slot on the board, and the last track to
  write one wins; each names its commit (`ariel status`; `ariel-run`'s log, `stop.txt`).
  **The board only moves forward** (the author, 2026-12-17, `docs/DECISIONS.md`): `ariel sync` and
  `ariel update` refuse, without `--force`, an image with no commit stamp, a `-dirty` one, or one
  lacking a non-merge commit the board ran that landed on `main` (`tools/ariel.py`
  `forward_refusal`; the board's commit an ancestor of the image's, else none of `git log
  --no-merges <board> --not <image>` reachable from `main`; up to 5 such commits named; no `main`
  branch in the repository refuses; a board with no stamp yet is accepted once, with a warning).
  What landed is never lost; the board's commits that never landed (a batch track whose test
  failed, or not yet landed) are dropped with a warning naming them. Nothing is sent on a
  refusal. The way out is a new build from current `main`, never `--force` to go back.
  The board has shown a stamped image since 2026-12-18 (the `main` image of 2026-12-17): `ariel status`
  names the image's commit, so the earlier check by hand (`uname -v`, `grep -c ARIEL_AGC_REZ`)
  is no longer needed. Two modes:
  - **Unattended runs, any track, when the board is free.** `ariel test` of `gfx-ok` plans and
    `ariel hot` with headless title runs, within the board's safety rules
    (`docs/SESSION-CONTROL.md` 2.6 and 7: no kms, no sudo; a run that may hang the GPU is announced,
    never held for the author: a smart plug they switch remotely recovers it, 2026-12-11). From the track's own folder, on `main`'s image, one run at a time,
    the "Deployed commit" checked. Never `ariel update` or `ariel sync`. **Before the first
    run**, read the board's swap stamp (`ariel status`, "ariel hot", or `/tmp/ariel-hot-commit`
    over ssh): "none" means no swap is in place; a stamp is a `git describe` string, so a commit
    the track's own branch does not contain (`git branch --contains <commit>`) means another track
    is using the board: stop and wait (or ask the author). Do not rely on `ariel hot`'s own
    `swapped in before: <commit>` line: it is printed in the same session that already swaps,
    so it only reports a clash after it happened. **After the last run**: `ariel hot --restore`
    puts the image's own `ariel-run` back (it never brings back another track's swap, which is
    why a board with one is not used). Not free: a board while a batch runs, or while another
    track's swap stamp is there. Limit: two sessions that only run `ariel test` do not see each
    other; the tooling's lock is queued (below).
  - **The author's manual tests, and every new image, in one batch.** A test that needs the
    author (the screen, the pad, sudo, kms) or an image built from a track (the launcher, the
    init, the kernel) waits for the next batch, so the author tests everything at once:
  1. **Each track lists its waiting tests** in its hand-off, section "Placa"
     (`docs/HANDOFF-RULES.md`): the branch and the commit to test, what each test needs (the
     image, `ariel hot`, or `ariel test` only), the command, what to expect and what counts as
     a failure.
  2. **The batch is built when the author announces the board**, by the session the author
     names (by default `main`'s), in its own folder `D:\BC-250\Project Ariel-board`: a
     throwaway branch `board/<YYYY-MM-DD>` from `main`, then `git merge <branch>` for the head of
     each track with a waiting test (merges only: no rebase, no cherry-pick). The batch branch
     **never lands on `main`**: each track still lands its own branch after its own review and
     check. A merge conflict: `git merge --abort` at once, and that track stays out of the batch
     (tested in the next one); it is never resolved by editing the track's work in the batch.
     The batch folder gets no `private/` junction (the board's tests need none).
  3. **One image**: `make -j8 -k -C system check CHECK_FORCE=1` in the batch folder, then one `ariel update` from
     it (the batch contains `main`, so it moves the board forward; an earlier batch's track that
     never landed, still on the board, is dropped with a warning unless merged into this batch
     too). While the batch runs the board is not free: no unattended run from any track's folder.
     Every `ariel hot` and `ariel test` of the session runs from the batch folder, so every
     result names the same "Deployed commit", and each track's result holds for its own head
     (the batch contains it exactly).
  4. **One test at a time**, in the order written in the batch's list, each result read before
     the next (`docs/SESSION-CONTROL.md` section 7). A failure is reported to its track and its
     fix waits for the next batch: an `ariel hot` from a track's own folder in the middle of a
     batch would change `ariel-run` under every later test. Only after the batch's last test may
     a `system/` fix be tried with `ariel hot` from the track's folder, then `ariel hot
     --restore` before step 5.
  5. **At the end the board moves forward to the current `main` image**, never "back" to an
     older one. First `ariel hot --restore` and `ariel hot --launcher --restore` (each only if
     its swap is still in place: `ariel status`), so no swap of the batch outlives it; then
     `ariel update --reboot` from the main folder, clean and at the current `main`: a new build
     that contains every landed commit. `ariel sync <main folder>/os/out/arielos-<version>.efi
     --reboot` (the file named: `ariel sync` with no file takes the newest image of every
     worktree, which is the batch's) only when that file's stamp
     (`os/out/arielos-<version>.commit`) is current `main`'s `git describe`; an `os/out` image
     built before `main`'s latest commits is rebuilt, not synced (2026-12-16: such an image put
     back a freeze whose fix had landed). The forward check refuses only an image lacking a commit
     the board ran that landed on `main` (a stale `os/out` image: rebuild it); the commits of a
     batch track that did not land (its test failed, or its review or check is still due) are
     dropped with a warning naming them, no `--force`: that track is tested again in a later
     batch, and a track that passed lands first (rule 6 above) so its commits stay. Without the reboot only the
     pendrive changes and the batch keeps running. So between batches the board runs current
     `main`, the stable line. Then the batch folder and branch are deleted (`git worktree
     remove`, `git branch -D board/<date>`); if a `private/` junction was made there anyway, it
     is unlinked first with `rmdir private` (the link only), never deleted recursively.
  - The tooling that makes this safe by itself: done, the image's commit (`ariel status`, step A)
    and the forward check (`tools/README.md`, step B), both seen on the board only after the next
    `main` image; still open (`TODO/now.md`), a "board busy" mark for unattended runs and an
    `ariel batch` that builds the branch.
- **Claims: no library is implemented twice.** Several tracks implement missing imports at once
  (`title-d`, `title-e`, and any later title track; their lists overlap). Who is working on
  what is in `private/coverage/claims.tsv`, written only by `tools/claims.py`: `private/` is one
  folder for every worktree, so a claim is seen at once (a versioned file would be seen only
  after a merge). Only "being implemented" is recorded there; implemented is
  `system/libs/nid_table.c` on `main`, missing is the coverage list (`tools/coverage.py --tsv`).
  - Before starting a lot: `python -I tools/claims.py check <coverage tsv>`, then
    `python -I tools/claims.py claim <library>` (the whole library; `--nids a,b` for a part of
    it). The track is the branch name.
  - A refused claim means the other track has it: take another lot, never the same library's
    file. When nothing else is free, stop and say so.
  - When the lot has landed on `main`: `python -I tools/claims.py release <library> --commit
    <hash>`. Until then the claim stays, so the other track waits for the landing.
  - `claims.py list` marks a claim older than 3 days as stale: ask the author, never take it.
  - It prevents double work, not merge conflicts: both tracks add rows to `nid_table.c` and
    `nid_names.tsv`, resolved in the track's folder by `git merge main`.
- Board plans (`ariel test`) run from the main folder, where `.env` is.
- Local files outside git, per folder: `.env` (main folder only), `private/` (a track's folder holds
  a junction to the main folder's, `mklink /J`), `.impeccable/mocks|questions|review` and
  `PROJECT.md` (a track's folder has its own copies; the closed UI folder's are still there), `captures/` (main folder). `.git/info/exclude`
  is shared by all worktrees and lists every hand-off.
- A further track: `git worktree add -b <branch> "D:/BC-250/Project Ariel-<name>" main`, then
  the junction and copies it needs, a row in the table above, and its own hand-off file, whose
  "Ler antes" names "Rules for every track" above.
