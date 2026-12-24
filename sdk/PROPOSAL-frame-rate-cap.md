# Proposal: a per-title frame-rate cap chosen by the user (2026-12-11)

Status: **approved 2026-12-11** (the author: "Prossiga com as recomendações": 1A, 2A, 3A, 4A, 5A, and B1 / B2 unattended). Power track step S12 (`TODO/power.md`). **In the first public release** (the author, 2026-12-19); **backend only on the power track** (the author, 2026-12-19: the menu row and its rules move to the UI track, "Amendment 1" below). Step 1 built 2026-12-19 ("Step 1 as built"); step 2 (the backend) built 2026-12-19 ("Step 2 as built"); B1 / B2 passed on the board 2026-12-19 ("B1 / B2 on the board").
The direction is the author's (`docs/DECISIONS.md` 2026-12-11, "A per-title frame-rate cap chosen by
the user"): a per-title setting, default off, in the advanced area and the overlay menu; the
mechanism the console's own `sceVideoOutSetFlipRate` rate (1 = 30 fps, 2 = 20 fps at 60 Hz) forced by
the system on the title's port, vblank-locked, through Ariel's flip worker; the deviation recorded
in `docs/PS5-ALIGNMENT.md`; a proposal before code. This proposal chooses how. No title-facing SDK
call changes: what is new is a system word in the launcher / runtime status page, a launcher file and
an `ariel-run` option. Line numbers below are `main`'s (`system/libs/videoout.c` is the same on
`power` and `main` on 2026-12-11: `git diff power main -- system/libs/videoout.c` is empty).

## What is needed

Some titles run uneven on this board (title F: 24 fps at 1000 MHz, its frames alternating 2 and 3
vblanks). A steady lower rate is often better to play than an uneven higher one, and a held rate
leaves the GPU idle between frames, which the clock model (S9) can later turn into a lower clock.
The user chooses it per title; a title never sees that a system chose it.

## Facts (with sources)

B = the board, C = Ariel's code on `main`, H = a hypothesis.

| Fact | Source |
|---|---|
| `sceVideoOutSetFlipRate(handle, rate)`: 0, 1 or 2 (a flip at most every 1, 2, 3 vblanks), else INVALID_VALUE; a port not open stops the run. Ariel stores the rate in `g_flip_rate[handle]`, nothing else | C, `system/libs/videoout.c:362-378`; AnyPS5 `Output.cpp:177-190` (level 3, read only, GPL: facts only); `research/libSceVideoOut-spec.md:125-129` |
| `ariel_videoout_flip_rate(handle)` reads the same array; used by `test_videoout` only | C, `videoout.c:380-383`; `system/test_videoout.c:3297-3302` |
| **The flip worker, headless and on the clock**: a flip goes at `k` = the first vblank after its submission, raised to `min_k = last_vblank + 1 + g_flip_rate[handle]` once a flip was shown; it sleeps to `grid0 + k * period` | C, `videoout.c:2467-2471`, `2561` |
| **The flip worker, on the screen**: a page flip lands on the first vblank after it is asked for, so with rate > 0 the worker sleeps to `last_shown_ns + rate * period + period / 2`, then flips; `k` is then read from the clock | C, `videoout.c:2533-2541`, `2559`; comment `726-727` |
| `g_flip_rate[handle]` is read twice per turn: under `g_lock` (2469) and again after the lock is dropped (2537) | C, `videoout.c:2469`, `2496` (unlock), `2537` |
| After a flip is shown: `last_vblank = k`, the flip status `count + 1`, `flipArg`, `currentBuffer`, process time, `flip_pending_num - 1`, then the flip event on every queue | C, `videoout.c:2588-2605` |
| A 17th queued flip answers `FLIP_QUEUE_FULL` (0x80290012); nothing blocks in `sceVideoOutSubmitFlip` | C, `videoout.c:2719-2724`; `research/libSceVideoOut-spec.md:131-137` |
| `sceVideoOutGetVblankStatus` counts vblanks on the port's grid, independent of flips | C, `videoout.c:3180-3208` |
| The frame records: `held` = the vblanks the previous picture held; the run summary prints "vblanks held 1: N, 2: N, 3: N, 4+: N" | C, `system/libs/frame_ring.h:54-55`, `62`; `videoout.c:1514-1517` |
| The existing check: rate 0 places two flips on consecutive vblanks, rate 2 three apart, each the other's control; the mutation "a worker ignoring the flip rate" fails "three vblanks apart" | C, `test_videoout.c:3341-3369`; `docs/REVIEW-2026-11-12/findings.md:178-185` |
| The status page: one shared block (memfd, `ARIEL_PERF_FD`) the launcher makes before the lease; words with one writer each: `system`, `hud`, `hold` the launcher's, `held_ack` the runtime's; a reader refuses a block whose `size` is not its own `sizeof` | C, `frame_ring.h:75-103`, `163-168`; `shell/launcher/launcher.c:1157-1166`; `system/loader/ariel_run.c:357-386` |
| The HUD level already travels this way: written before the title starts (`launcher.c:1166`) and on every menu change (`shell/launcher/home_menu.h:268-277`); the runtime reads it with an acquire load | C |
| The block exists only when the launcher's overlay is on (`hud_begin` returns false with no overlay or a failed overlay commit); with no block there is no Home menu either | C, `launcher.c:1148-1164`, `1542` |
| The HUD and the menu are drawn into the overlay's shown buffer with no commit, by the launcher's thread, on each new frame record and at least once per vblank period: independent of the title's flip rate. The `--fps` counter rides on the title's flips (a second with none commits it alone) | C, `shell/launcher/hud_live.h:7-36`; `videoout.c:813-817`, `2425-2463` |
| The launcher keeps its per-title system record in the console's `app.db` / `appinfo.db` under `<root>/system_data/priv/mms/`, persistent on ArielOS; the old text record `ariel-played` is only imported once and renamed. A library title's key is its `titleId` (`param.json`); a `titles.conf` line has an empty id and no `app.db` row | C, `shell/launcher/appdb.h:1-12`, `56-58`; `played.h:9-14`; `launcher.c:1526`; `os/README/storage.md:14` |
| A library title is started as `titles.conf`'s `game = <command>` (`ariel-run ...`) with its folder as the last argument; the `titles.conf` test programs are other commands | C, `shell/README.md:839-841` |
| The launcher's probe runs give the title no HUD block (`o->hud = !pr && hud_begin(...)`), but the probe's own memfd reaches the title as its `ARIEL_PERF_FD` block (corrected 2026-12-19, "Step 2 as built") | C, `launcher.c` `title_start` (`o->hud = !pr && hud_begin(...)`, `o->r.perf_fd = pr ? pr->fd : perf_fd`; line 1542 on 2026-12-11) |
| The design prototype already shows a "Frame rate cap" row in a title's Options (values "Off", "60", "30", illustrative) | `shell/design/home.html:1378`, `1399`; `sdk/PROPOSAL-title-copy.md:33` |
| Titles set their own rate: title A sets 0 before its first flip; title D sets 1 (30 fps) itself | `research/libSceVideoOut-spec.md:129`, `137-140`; `TODO/part3-title-d.md:650-653` |
| **Title F, headless, rate 1 forced by a temporary override**: at 2000 MHz 700 of 700 frames held exactly 2 vblanks, every flip 33.33 ms apart, the title's GPU 19.8 ms a frame; at 1000 MHz about 39 ms of GPU, 24 fps, 2 and 3 vblanks alternating. Power and temperature not judged (instantaneous reads 80-157 W) | B, `docs/DECISIONS.md` 2026-12-11; title F's `TODO/part3-title-f.md` (commit of the same day) |
| No libSceVideoOut call Ariel supplies returns the rate to the title (no getter in Ariel's names table). Whether the console has one is not known | C, `system/libs/nid_names.tsv` (the libSceVideoOut rows) |
| On the PS5 the flip rate is the title's call; no source read for this proposal shows the system setting a title's rate | level 3 (AnyPS5, Kyty: the call) |
| H, not read for this proposal: the PS5's "Game Presets" (performance / resolution) may be a system setting titles read and act on themselves. Kept out of the deviation row; to check before it is cited anywhere | H |

## What is closest to the PS5

- **The console's own mechanism.** A rate of 1 or 2 is a state the console's flip path produces when
  a title asks for it; Ariel's worker already implements it. The cap makes the system ask it on the
  title's behalf, with no new pacing code and no wait anywhere else.
- **The title's own choice is kept.** A title that asked for a lower rate than the cap keeps it; the
  title's stored rate is never overwritten, so turning the cap off returns the title's own.
- **Nothing title-visible beyond what that rate shows on a console**: the same flip events, the same
  status fields, the same vblank counts, as if the title had called `sceVideoOutSetFlipRate` itself.
- The deviation itself (the user, not the title, chooses) cannot be avoided: it is the feature.

## What a title sees under the cap

- **Flip events and `sceVideoOutGetFlipStatus`**: one per shown flip, at most every `1 + cap`
  vblanks; `count`, `flipArg`, `currentBuffer` and the process time move at the capped pace.
  `flip_pending_num` stays higher for longer (`videoout.c:2603`, `2772`).
- **A title pacing on its flip events, or on `IsFlipPending`, is throttled by its own waits**: its
  loop runs at the capped rate, as under its own rate 1. Title A, before its first flip, waits
  until no flip is pending (`research/libSceVideoOut-spec.md:138-139`); its later loop not read.
- **A title that does not wait for its flips** fills the 16-slot queue and gets `FLIP_QUEUE_FULL`
  whenever it submits faster than flips are shown: the check depends on the queue, not the rate
  (`videoout.c:2721`), so a rate-0 title submitting above 60 per second meets it too. The cap makes
  it reachable at a lower submission rate: above 30 (cap 1) or 20 (cap 2) per second. Whether every
  title handles it is not known: the smoke run under the cap shows it (Checks, B2).
- **A title that scales its resolution from its flip-to-flip time** (dynamic resolution judged on
  the frame time it sees, not its GPU time) may lower its resolution under the cap, as it would
  under its own rate 1. Not detectable by Ariel; part of the user's choice.
- **Vblank status, vblank events and `sceVideoOutWaitVblank`** are unchanged: still every period.
- **A title that steps its simulation per frame instead of per elapsed time runs slower** (half
  speed at rate 1). Nothing in Ariel can detect it; it is the cost of the user's choice (the
  deviation's row, below), and why the default is off.
- **The system's own views**: the frame records' `held` reads 2 (or 3) and the HUD's FPS 30 (or 20):
  what the screen shows. The HUD and the menu keep their own pace (the overlay, no commit). The
  `--fps` counter rides on fewer flips; unchanged in kind.
- **The screen held by the system** (Home with the title open, `ARIEL_SYS_DISPLAY_HELD`): the
  title's flips go on the clock through `min_k`, so the cap holds there too (`videoout.c:2467-2471`).

## Options

### 1. The mechanism (approved in substance, `docs/DECISIONS.md` 2026-12-11)

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A floor in the flip worker**: the effective rate of a turn is `max(g_flip_rate[handle], cap)`, read **once** per turn under `g_lock` (2469) into a local that the screen path (2537) reuses; the title's `g_flip_rate` untouched; port 1 only (the port on the screen) | The console's rate semantics; the title's own higher rate kept; a later `SetFlipRate` by the title neither lifts nor lowers the floor; turning the cap off gives the title's rate back; also closes the second, unlocked read of 2537 | A deviation (the user chooses) |
| B | The cap written into `g_flip_rate[handle]` (as the temporary override did) | One line | The title's own value is lost; the title's next `SetFlipRate` overrides the user (title D sets it on its own); off cannot restore the title's choice |
| C | Throttle the title elsewhere (block `sceVideoOutSubmitFlip` or the GPU submission) | A cap in fps of any value | Not the console's path: changes the timing of calls the title makes, can stall a render thread, not vblank-locked |

### 2. Where the per-title setting lives

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One file of Ariel's beside `app.db`**: `<root>/system_data/priv/mms/ariel-title-options`, text, one line per title and option: `<titleId> <option> <value>` (here option `flip_rate_cap`, values 0, 1, 2). Library titles only: a `titles.conf` line has no id and no `app.db` row, so it gets no stored cap (no new `conf:` key is made for it). Read once at the launcher's start, written whole to `.tmp`, fsync, rename (the safe-write rules `played.h` used). A missing file or line = 0 (off). The same file can hold S11's CU choice later | The console's place for per-title system state (`/system_data/priv/mms`), without writing a key the console does not have into its own database; persistent on ArielOS; one writer (the launcher) | A file name and form of Ariel's, a new one (`ariel-played` is retired) |
| B | A row in `appinfo.db` `tbl_appinfo` under an Ariel key | One database | Writes a key the console's file never holds into the console's schema (`sdk/PROPOSAL-appdb.md` keeps to the console's tables and keys); a later import of a console's `appinfo.db` mixes the two |
| C | Not kept: chosen at each launch | Nothing on disk | The author asked for a per-title setting; the user chooses again every time |

### 3. How the runtime gets it (at the start and in play)

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The start value by option, changes by a word of the status page.** (1) `ariel-run --flip-rate-cap N`: the launcher inserts it before the folder in a library title's `game =` command (the stored setting; nothing when 0); a run with no launcher passes it by hand (the dev-kit form; title F's measurements). It holds for the whole run when there is no block (no overlay; the probe's block carries the same value, "Step 2 as built"). (2) With a block, `rate_cap` (0, 1, 2; the launcher's, as `hud`), written before the lease from the same setting and again by the menu on each change; the flip worker loads it (acquire) at each turn, so a change takes effect at the next flip. **Precedence**: with a block the page word wins from the first flip on (the launcher writes both from one setting, so they agree at the start; the menu then changes only the word); without one the option stands. A word outside 0..2 is read as 0 and logged once | The path the HUD level already takes; no new channel, no message, no thread; the cap holds with no overlay too; the next flip after a change is the first one paced by it | The block's layout grows (both sides built from one commit; the `size` check refuses a mismatch). Two inputs, one rule of precedence. Without a block no change in play (no menu either) |
| B | An environment variable at `execv` for the start, the page word for changes | Works with no overlay at the start | Two paths for one value; no change in play without the page anyway |
| C | A new message channel (socket) to the title's process | General | A thread and a protocol for one number; the page already exists |

### 4. Changes in play

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **From the overlay menu, at once**: the next flip is placed by the new value (a cap raised: the next flip waits `1 + cap` vblanks after the last shown one; lowered: the next vblank after its submission) | What the author asked; no restart; one transition frame at most | None found |
| B | At the next title start only | Nothing changes under a running title | The overlay row would only edit the stored setting |

### 5. The values shown

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Off / 30 / 20 at a 60 Hz mode; in general the mode's refresh over 2 and 3**, rounded to whole fps (the launcher knows the mode: `sys_facts.mode_hz`, `shell/launcher/settings.h`) | True on any monitor (the rate counts vblanks, not fps) | A label that changes with the monitor |
| B | Always "30" and "20" | Simple | Wrong on a 75 or 144 Hz monitor (37.5 / 72 fps at rate 1) |

## The contract for the UI track (no layout)

- **State**: one value per title, `flip_rate_cap` in 0..2: 0 off (default), 1 = every second vblank,
  2 = every third. Shown as Off / 30 / 20 at 60 Hz (option 5A: the mode's refresh / 2, / 3).
- **Where it is written**: the title's Options (the advanced area the UI track places; the prototype's
  "Frame rate cap" row, `home.html:1399`, becomes Off / 30 / 20) writes the stored setting through
  the launcher (2A); the Home menu over a running title has a row whose value changes the running
  title's cap at once and stores it for that title (4A). Left / Right step the value as the HUD row
  does, stopping at Off and 20; Cross steps to the next and wraps (the HUD row's rules,
  `home_menu.h:228-244`).
- **Where it is read**: the launcher reads the file at its start; the page's `rate_cap` before each
  lease; the menu's state holds the running title's value (`struct home_menu`, a field beside `hud`).
- **The rules** (state, stepping, the publish into the page) are this track's on `main`
  (`home_menu.h`, the launcher), checked by `menu_test`; the drawing (`home_menu_draw.h`, the
  title page) is the UI track's. With no status page (no overlay) the menu row does not exist; the
  stored setting still applies at the start (3A's option). `titles.conf` entries have no setting.
- **Shared file**: `shell/launcher/home_menu.h` is `main`'s rules file, which the UI track's drawing
  reads; the power track edits it in step 2 only after agreeing the change with the UI track
  (`docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks", the claims rule), never before.
- A short note for the row, the UI's words: a cap can slow a title that counts frames instead of
  time, and can lower the resolution of one that scales it from its frame time.

## Safety

- CPU only: a wait in the flip worker that already exists. No register, no GPU work, no clock
  change. A wrong value can only space flips wider (at most 3 vblanks, the console's limit).
- The run summary and the log say the cap: `[videoout] the system's frame-rate cap: rate N` at the
  first flip and at each change, so every log of a capped run is read as one.

## Checks (each with a control that proves it sees the defect, rule 5)

CPU (`make -C system check`, `system/test_videoout`, headless grid; the same on the fake screen,
`ariel_videoout_screen_fake`, `test_videoout.c:1105-1113`; flips placed by the worker's own record,
`ariel_videoout_flip_vblanks`, not the waiter's clock, as the existing rate checks):

1. Title rate 0, page `rate_cap` 1: two flips 2 vblanks apart.
2. Title rate 2, cap 1: 3 apart (the title's own higher rate kept).
3. Cap 2, then the title calls `SetFlipRate(1, 0)`: still 3 apart; `ariel_videoout_flip_rate(1)`
   reads 0 (the title's value stored, not replaced).
4. Cap back to 0 in the page between two flips: the next pair 1 apart (the change at the next flip).
5. Page word 3 and 0xffffffff: read as 0 (pairs 1 apart), one log line for the run (not one per turn).
6. `--flip-rate-cap 1` with no page: as 1 (pairs 2 apart).
7. The page layout: the launcher's and the runtime's `sizeof` agree; a short block refused.
8. Precedence: option 1 with a page word 0: pairs 1 apart (the word wins); option 1 with a page
   word 2: 3 apart.
9. **On the fake screen** (`ariel_videoout_screen_fake`, `videoout.c:2288-2290`; the fake display `test_videoout.c:357-421`; the page-flip path of `videoout.c:2533-2559`), in a fork child before the flip worker starts, as every fake-screen case (`test_videoout.c:427-428`):
   checks 1 and 3 again, judged by the worker's record (`ariel_videoout_flip_vblanks`; on that path `k` is read from the clock after the flip, `videoout.c:2559`).

Controls (each mutation run once, the step's rule): a worker that uses the cap alone fails 2; one
that uses the title's rate alone fails 1; `min` instead of `max` fails 2 and 3; a cap read only at
the port's start fails 4; the cap written into `g_flip_rate` fails 3 (on the spacing, or on the read-back: a one-time write followed by the title's `SetFlipRate(1, 0)` passes the read-back and fails only the spacing); a worker that logs a bad word on every turn fails 5's one line; the word used
unclamped (3 spaces pairs 4 apart) fails 5; the option parsed but not applied fails 6; the `size`
check removed (a mismatched layout accepted) fails 7; the option ignored when a page exists, or the
word ignored when the option is set, fails 8; **the screen path still reading `g_flip_rate` at 2537
instead of the turn's effective local** fails 9 (the headless checks 1-8 cannot see it).
`menu_test`: the row's stepping and the publish into the page, with its control (a menu that does
not publish).

Board (gfx-ok, headless; 1000-2000 MHz at 1000 mV, the envelope of `docs/DECISIONS.md` 2026-11-26).
These are title runs: the board-using track's session is asked first and told "done" after, one run
at a time, the board left as found; any run that may freeze the GPU is announced to the author first,
under the board rule in force when it runs (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions"; the author's
rule of 2026-12-11 replaces the presence question with the announcement and the smart plug). The cap adds no GPU work, but a
title run is still a title run.

- **B1, title F at 2000 MHz, `--flip-rate-cap 1`**: judged on the summary's "vblanks held" line:
  every picture held 2 (title F's override run: 700 / 700); a 1 fails the floor, a 3 is allowed
  only on a frame whose GPU time passed 33.3 ms (the record's `gpu_ns`). Then cap 2: every picture
  held 3. **Control**: an uncapped title F run at 2000 MHz in the same window must show holds of 1
  (if it shows none, B1 is INCONCLUSIVE, not a pass: the floor is then not shown to be what spaced them). Title F measures (its track).
- **B2, a short smoke run with cap 1**: title F first (no `FLIP_QUEUE_FULL` stop, no new trap); the
  other titles at most one short run each, only if the cap looks risky for them, otherwise said as
  not rerun (the one-title focus rule).
- **B3, power** (S9's averaged window on `Power[1]`, not instantaneous reads): title F at 2000 MHz
  with and without cap 1; recorded, not judged (no claim depends on it yet).
- Not judged on the board here: the screen path (`--display`) and the menu's change in play: the
  author's batch (rule 8), one case.

## The deviation row for `docs/PS5-ALIGNMENT.md` (draft, written with the code)

| Deviation | Why it was accepted | What it costs later |
|---|---|---|
| **The user can cap a title's frame rate** (`system/libs/videoout.c`'s flip worker; `sdk/PROPOSAL-frame-rate-cap.md`): a per-title setting, default off, raises the title's main port's flip rate to at least 1 or 2 (a flip at most every 2 or 3 vblanks) as if the title had called `sceVideoOutSetFlipRate`; the title's own higher rate is kept | On the PS5 only the title chooses its rate (the call is the title's, level 3; no source shows the system choosing it). The author's decision of 2026-12-11: a steady lower rate plays better than an uneven one on this board's GPU, and leaves GPU time for a lower clock. The console's own mechanism, so nothing new reaches the title | A title that steps its simulation per frame runs slower under the cap; one that scales its resolution from its frame time may lower it; a title that does not wait for its flips meets `FLIP_QUEUE_FULL` at a lower submission rate (above 30 or 20 per second instead of above 60). All the user's choice, off by default |

## The link to the power model (moved to S9, the author 2026-12-19)

**Moved:** "the lowest clock that holds the cap" is a clock policy, and the clock's policy is S9's
(the sub-track `power-clock`, `sdk/PROPOSAL-power-policy.md`); under a fixed clock (S13) there is
nothing to lower. S12 ends at B3, whose numbers go to S9 as an input; the rule is an S9 item, an
Ariel-only rule beside the PS5's budget model, only while a cap is on, its deviation recorded when it
is built (`docs/DECISIONS.md` 2026-12-19). The note below is kept as that item's starting point.

With the cap held, the GPU idles between frames (title F: 19.8 ms of GPU in a 33.3 ms frame at
2000 MHz). S9's policy chooses the highest clock under the 93 W budget from activity, the PS5's
model; it does not lower the clock for a held rate. "The lowest clock that holds the cap" is a
second, Ariel-only rule beside the PS5's: its input would be the frame records' GPU time against
`(1 + cap)` periods, with a margin derived from the records' spread. It waits for S9's step 4 (the
policy on a title) and comes as its own proposal, with B3's numbers. A first bound from title F
alone, not a claim: if its frame scaled with the clock (title D's did, 0.50x from 1000 to 2000,
`TODO/part3-title-d.md:646-651`), 19.8 ms at 2000 MHz is 33.3 ms near 1190 MHz, before any margin.

## Steps

1. The floor in the flip worker (1A), `--flip-rate-cap` (3A's start value), the log line; CPU
   checks 1-6 and 9 with their controls; the deviation row; B1 and B2.
2. The page word, its precedence and the launcher's file (2A, 3A); the option in the `game =`
   command; the menu's rules and publish (4A, 5A), after agreeing the `home_menu.h` change with the
   UI track; checks 7, 8 and `menu_test`; the contract handed to the UI track.
3. B3 (power with and without the cap), the last of S12; its numbers go to S9, which now owns the
   lowest clock that holds the cap (the author, 2026-12-19).

## To decide

1. The mechanism: **1A** (a floor, `max(title, cap)`, read once per turn), 1B (overwrite the
   title's rate) or 1C (throttle elsewhere).
2. Where the setting lives: **2A** (`system_data/priv/mms/ariel-title-options`, Ariel's file beside
   `app.db`), 2B (an Ariel key in `appinfo.db`) or 2C (not kept).
3. The transport: **3A** (`--flip-rate-cap` at the start, the status-page word read at each flip
   winning when a block exists), 3B (an environment variable plus the page) or 3C (a new channel).
4. Changes in play: **4A** (at the next flip) or 4B (at the next start only).
5. The labels: **5A** (the mode's refresh / 2 and / 3; Off / 30 / 20 at 60 Hz) or 5B (fixed 30 / 20).
6. Board: B1 and B2 unattended on the free board (gfx-ok, the clock envelope, the board-using track
   asked first, one run at a time)? **Recommended: yes.**

## Amendment 1 (the author, 2026-12-19): the menu rules are the UI track's

"As alterações de UI devem ser repassadas para a trilha. Você trabalha apenas com o backend." This
replaces "The rules [...] are this track's on `main` (`home_menu.h` [...])" and "the power track
edits it in step 2" in the contract above: the Home menu row (after HUD position, before Close
title, as the UI track placed it), its stepping, its hiding with no status page, the title's Options
row and the labels are the UI track's (told and acknowledged the same day). The power track
delivers on `main` only the backend: the status-page word `rate_cap` in `system/libs/frame_ring.h`
(after the UI track's HUD size / position words, once that step lands), the launcher's header for the
stored setting (load, get, set and save, publish into the running title's word), the
`--flip-rate-cap N` in a library title's `game =` command, and the function names sent to the UI
session. `menu_test`'s row check moves with the row to the UI track.

## Step 1 as built (2026-12-19)

- `system/libs/videoout.c`: `flip_rate_turn()` (under `g_lock`, once per worker turn) gives port 1
  `max(g_flip_rate[1], cap)`; other ports keep the title's rate; `g_flip_rate` is never written by
  the cap. The cap: the word set by `ariel_videoout_flip_rate_cap_word()` (acquire, read each turn)
  when one is set, else `ariel_videoout_flip_rate_cap_option()` (0..2). A word above 2 counts as 0
  and is said once a run. The screen path's wait uses the turn's rate (its second, unlocked read of
  `g_flip_rate` is gone). The Safety line `[videoout] the system's frame-rate cap: rate N` is said at
  the first flip with a cap and at each change (`rate 0 (off: the title's own rate)` at its end); an
  uncapped run says nothing, so its log is unchanged.
- `system/loader/ariel_run.c`: `--flip-rate-cap N` (only 0, 1, 2; with `--until-trap`; else the
  usage error), set before anything loads, with the line `[videoout] frame-rate cap: rate N [...]`.
- `system/test_videoout.c`: checks 1-6 and 9 (headless and on the fake screen, judged by
  `ariel_videoout_flip_vblanks`) and check 10, the Safety line said once at the first flip and once
  at its end; after the review (PASS, two gaps): `cap port` (a child: port 2 keeps the title's rate
  0 under cap 2, port 1 under the same word three apart as its control) and `cap screen: an uncapped
  run says no cap line` (the process's first flips, captured). `make -C system check-videoout
  CHECK_FORCE=1`: exit 0; `test_videoout` 581 checks.
- Controls, each run once by hand and reverted: the cap alone fails 2; the title's rate alone
  fails 1, 3, 4, 6 and the screen's 1 and 3; `min` fails 1, 2, 3, 4, 6; a cap latched at the first
  turn that sees a word fails 3-6; the cap written into `g_flip_rate` fails 3's read-back and 4-6;
  a bad word said every turn fails 5's one line; the word unclamped fails 5 (word 3, four apart);
  the option setter not storing fails 6; the screen path reading `g_flip_rate` fails the screen's
  1 and 3 only (the headless 1-6 pass, so check 9 is the only one that sees it); the Safety line said
  every turn fails 10 (4 and 2 lines), never said fails 10 (0 and 0); the cap on every port fails
  `cap port` only (port 2 three apart); a line said at the first turn (`g_cap_said` starting at 99)
  fails only the uncapped-run check.
- Not covered by a CPU check: `ariel-run`'s own call of the option setter with a title (its parse and
  usage refusal tried by hand); that path is B1's on the board. Not done here: checks 7 and 8 (the
  page word, step 2); B1, B2 and B3.

## Step 2 as built (2026-12-19, the backend only, Amendment 1)

- `system/libs/frame_ring.h`: `rate_cap` (the launcher's, 0..2) and 4 bytes of padding after the
  records, so the records stay at offset 48 (the UI track's HUD size / corner words filled the old
  padding) and the page grows by 8 bytes; static asserts fix both. Both sides come from one build; a
  block of another size is refused (`ariel_frame_ring_map` for a short file, `ariel_frame_ring_ready`
  for another `size`). Helpers `ariel_system_rate_cap_set` (launcher) and `ariel_system_rate_cap_word`.
- `system/loader/ariel_run.c` `perf_init`: the launcher's block only (`ARIEL_PERF_FD`) points the flip
  worker at its `rate_cap`, so the word wins over `--flip-rate-cap` from the first flip (3A); this
  process's own memfd (`--fps`, `--perf-csv` with no launcher) leaves the option standing. One `[perf]`
  line says it.
- `shell/launcher/title_options.h` (2A): the file `<root>/system_data/priv/mms/ariel-title-options`,
  lines `<titleId> flip_rate_cap <0|1|2>`, read once at the launcher's start, written whole to `.tmp`,
  fsync, rename (`played.h`'s rules); a missing file or line, or another value, is 0; other lines kept;
  a file over 64 KiB is read to its last whole line and never written (a set then holds in memory).
  For the UI track: `title_opts_rate_cap(o, id)`, `title_opts_set_rate_cap(o, id, v, note, n)` (store
  and save; -1 with a note when it cannot save, the value still held for the run),
  `title_opts_publish_rate_cap(ring, v)` (the running title's word, at its next flip); the launcher's
  state is `g_topts`, the running title's id `g_open.id`.
- `shell/launcher/launcher.c`: a library title with a stored cap starts with `--flip-rate-cap N` before
  its folder (`title_opts_game_argv`; nothing for 0 or a `titles.conf` program); `hud_begin` writes
  the same value into `rate_cap` before the lease. A `--probe overlay` run has a block too (the probe's
  memfd, which the runtime takes as the launcher's): the launcher writes the cap into it after
  `probe_open`, else its 0 would override the option (found by the review of step 2; the text of 3A
  calling the probe case "no block" was wrong).
- Checks: `test_videoout` "cap 7" (the layout, a block 8 bytes short refused) and "cap 8" (option 1
  with word 0: 1 apart; word 2: 3 apart; the word removed: 2; option 0: 1), 587 checks;
  `shell/title_opts_test` (38 checks: the round trip, missing = 0, other lines kept, values outside
  0..2, the safe write and a failed `.tmp`, memory only, the publish, `ariel_frame_ring_ready` refusing
  another size, the `game =` words). Controls run once by hand, each failing its check: the save
  dropped, either clamp dropped, the file written in place, the insertion dropped, other lines dropped,
  either size check removed, the word ignored when the option is set, the option kept beside the word.
- Not covered by a CPU check: the fsync; `ariel_run.c`'s own registration of the word (`perf_init` is
  static; the precedence is checked through the same setters in the same order); the launcher writing
  the word before the lease. Those are the board's (B1 / B2, then the author's batch with the menu row).

## B1 / B2 on the board (2026-12-19): PASS

Headless title F (`ariel-run --until-trap --run-for 90 [--flip-rate-cap N] --perf-csv`), the image
of 2026-12-18 with `ariel hot` of `ariel-run` from the 2026-12-19 commit (no `ARIEL_PERF_FD`: the run's own block, so
the image's launcher and its older page were not involved), 2000 MHz at 1000 mV for each run only
(`ARIEL_GPU_CEIL=2000 gpu-clock-set`, back to 1000 after each), one run at a time, the card's
temperature read every 2 s with an 85 C stop (never reached: 71, 68, 67 C). Judged on the whole
`--perf-csv` (every flip with a measured hold), not only the summary's last 960:

| Run | Flips | Holds of 1 / 2 / 3 / longer | Summary (last 960) | Log lines |
|---|---|---|---|---|
| Control, no cap | 4,224 | 3,478 / 745 / 1 / 0 | 41.0 fps; 514 / 445 / 0 / 0 | none (no cap line, as check "cap screen" requires) |
| Cap 1 | 2,539 | 0 / 2,538 / 0 / 1 (11) | 30.0 fps; 0 / 959 / 0 / 0 | `frame-rate cap: rate 1 ..., the user's`; `the system's frame-rate cap: rate 1` |
| Cap 2 | 1,694 | 0 / 0 / 1,693 / 1 (6) | 20.0 fps; 0 / 0 / 959 / 0 | the same with rate 2 |

- **B1: PASS.** The control shows holds of 1 (so the floor is what spaced the capped runs); under
  cap 1 no picture held fewer than 2 vblanks, under cap 2 none fewer than 3. The one longer hold in
  each capped run is the title's own: it submitted nothing for 233 ms (cap 1, frame 700, GPU 3.7 ms)
  and 183 ms (cap 2, frame 496, GPU 8.2 ms), so the flip came late; the floor never lengthens a hold
  past the next allowed vblank (the next flips hold 2 / 3 again). The proposal's "a 3 only when GPU
  time passed 33.3 ms" assumed the title submits on time; a late submission is the other cause, read
  from `cpu_submit_ns`.
- **B2 (title F): PASS.** All three runs exit 0 at `--run-for`, no `FLIP_QUEUE_FULL`, no new trap or
  stop. Other titles not rerun (the one-title focus rule; the cap adds no GPU work).
- **Seen, not judged:** under cap 1 the time from submission to screen rose to p50 43.5 ms (cap 2:
  77.0 ms) from 8.2 ms uncapped: the title submits ahead and its flips wait in the queue for the
  floor's vblank, up to the queue's depth. That is the latency a held rate costs; a title that paces
  itself on its flips' completion would submit later. Recorded for the menu's description and for
  the power step.
- Not on the board yet: the launcher's path (the page word, the stored setting, `game =`), which needs
  an image from the 2026-12-19 commit or later (the 2026-12-18 commit's launcher has the older page); the screen path
  (`--display`); B3 (power).
