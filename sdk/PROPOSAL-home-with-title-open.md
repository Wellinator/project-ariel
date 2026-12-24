# Proposal: Home with the title kept open behind it (2026-11-18)

Status (board, 2026-11-18): **step 3 done** with the live titles (`home-open-a`, `-b`, `-load`,
build of the same day, `docs/BOARD-FACTS.md`): the hold answered in 1.1 to 5.3 ms, the owner's modeset
on the leased CRTC accepted, Home on the screen, the give back in 23.8 to 32.0 ms. Two follow-ups
(`TODO/now.md`): B's flip events go missing after the return (the known lessor-commit cycle), and A
did not draw in its run. Next: step 4 (the UI track's look).

Status: **approved 2026-11-18** (the author: "Vamos seguir as recomendações"): 1A, 2A, 4A, the
100 ms bound, and 3A **amended** after the PS5's behaviour was checked the same day (below,
"The PS5 checked"): starting another title from Home closes the open one with no question, and
Options on the open title offers Close title. Step 5 of
`sdk/PROPOSAL-home-menu-over-title.md` ("Home with the title kept open behind it, the display taken
back while the title runs"). The other "Later" item of `TODO/now.md` T3, GPU time per frame, is not
part of this proposal (a proposal of its own).

## Why

On the PS5, holding the PS button goes to the home screen with the game still open, and the game
is closed from the system's menu (`docs/PS5-ALIGNMENT.md`, "The system over a running title").
Ariel's menu over a title is wired (CPU, 2026-11-18), but Home held only opens that menu ("until
Home with the title open exists", `sdk/PROPOSAL-home-menu-over-title.md` 2A): the launcher's Home
screen cannot be shown while a title holds the display, so the only way back to Home is to close
the title.

## Facts

| Fact | Level, source |
|---|---|
| The owner (the master with no lessor) controls every mode object, leased ones included: `_drm_lease_held_master()` answers true for any id when the master has no lessor; a lessee controls only what it leases | 1, linux `drivers/gpu/drm/drm_lease.c:49-50` (DOC), `:88-94`, master `20eef29`, read 2026-11-18 |
| The owner and its lessees are masters at the same time | 1, `drm_lease.c:58-63` |
| A revoke empties the lessee's lease for good: `_drm_lease_revoke()` removes every object from `master->leases`; no ioctl adds objects to an existing lease (create, list, get, revoke only), so giving the display back after a revoke needs a new lessee file | 1, `drm_lease.c:300-334`, `:480-568` (`drm_mode_create_lease_ioctl()`: a new file per lease) |
| A running title sees a revoke as `ENOENT` on its next page flip (the CRTC hidden from it) | 1 + board, `docs/BOARD-FACTS/input-and-display.md`, "A running title sees the revoke as a KMS error" (`20261105-215940-phase7-kms`) |
| The runtime already runs a title with no screen: while "away" (the monitor gone) its flips go on the port's vblank clock (events, count, buffers released, gates opened), the pending commit is left to the kernel, and the screen comes back by a modeset of the title's latest buffer | 1 (Ariel), `system/libs/videoout.c:1279-1292`, `screen_away()` `:1311`, `screen_back()` `:1322-1356`; `sdk/PROPOSAL-display-hotplug.md` A. Its board case `run-b-away` **not run yet** (`TODO/now.md:59`) |
| The launcher's own renderer (`ui_gpu`) is made once and kept while a title runs; its scanout buffers too | 1, `shell/launcher/launcher.c:1069-1071`, `run_title()` `:563-756` |
| The status page: two words in the frame records' block, written by the launcher only, read by the runtime (`system`: `ARIEL_SYS_UI_OVERLAID`; `hud`) | 1, `system/libs/frame_ring.h:64-93` |
| A stopped (`SIGSTOP`) or ended title that holds a gate the CP waits on leaves a ring timeout | 1 + board, `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, "A process that exits with the CP at a gate leaves the ring waiting; the kernel resets it" (the `SIGTERM` case; a stop holds the gates the same way, not measured) |
| The PS5: "Press and hold to go to the home screen"; "some games and apps are paused when you display the home screen" | Sony support pages, `docs/PS5-ALIGNMENT.md:220-226` |
| How the PS5 shows its home screen over an open game (a plane, a compositor, the game's frame taken back) and which status a title reads then | **not known** (`docs/PS5-ALIGNMENT.md:228`); the status fields `is_system_ui_overlaid` and `is_in_background_execution` exist (level 3, Kyty `4733b7e`), what the PS5 sets on its home screen is not known |
| Whether the owner's commit of its own buffer on the primary plane of a CRTC leased to a live lessee works on this board, and whether the lessee's modeset back works after it | **not measured** (the owner's overlay commit beside a lessee is: `docs/BOARD-FACTS/input-and-display.md`, "The system's overlay beside a leased title's flips") |

## Options

### 1. How the launcher takes the display back

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The lease kept; the title stands aside.** The launcher sets a status bit (`ARIEL_SYS_DISPLAY_HELD`); the title's flip worker lets its pending flip land, then goes "away" with a third reason ("the system holds the screen"): its flips on the vblank clock, exactly as with the monitor gone, and it acknowledges on the page. The launcher, the owner, then commits its own buffer on the primary plane and runs Home as today. Back: the launcher's last flip lands, it clears the bit, the runtime's `screen_back()` modesets the title's latest buffer | No new file, no buffer imported again; the launcher's Home unchanged; the runtime's away path reused (one more reason, not a new mode); no flip of the title can meet a launcher commit (no `EBUSY`, no lost event: the problem of step 3 of the menu proposal) | Rests on the title's cooperation: a title whose flip worker is stuck never acknowledges (bounded: below); the owner's commit on a leased CRTC not measured |
| B | Revoke, and a new lease sent back over a socket (`SCM_RIGHTS`) | Does not need the title to cooperate to take the screen | A revoke is final (facts): the runtime must import every buffer into the new file and add its framebuffers again, and the title's flip in flight at the revoke fails with `ENOENT` (today a title ends on it); more code on both sides |
| C | Home drawn over the still flipping title on the overlay, on the CPU, with no commit (as the menu) | Nothing new in the runtime | The whole Home screen, today drawn by the GPU renderer, drawn again on the CPU at full screen; the UI track's renderer duplicated |

The PS5's own mechanism is not known (facts), so no option is closer to it by evidence; A is the
one with no extra layer (the screen's owner and the title's existing away path).

With A, when the title does not acknowledge within a bound (proposed 100 ms, six vblanks: a
pending flip lands within one or two), the launcher falls back to B's revoke for this title (it
is hung or dead anyway): the screen is taken, and the title can only be closed (Close title), not
resumed. The bound is a design value, not measured.

### 2. The title while Home is up

| | Model |
|---|---|
| **A** (recommended) | The title keeps running, its flips on the vblank clock (60 per second, events and gates as when the monitor is away); `sceSystemServiceGetStatus()` answers `is_system_ui_overlaid = 1` (as under the menu) and `is_in_background_execution = 0` (what the PS5 sets is not known); the pad answers the intercepted state (as under the menu); audio goes on (no source either way). "Some games are paused": the title decides, from the status, as the PS5's games do |
| B | The system stops the title (`SIGSTOP`) | Rejected: a stopped title holding a gate leaves a ring timeout (facts) |

### 3. Home's rules with a title open

| | Model |
|---|---|
| **A** (recommended, amended 2026-11-18) | A press over the title opens the menu (unchanged); a hold goes to Home (the PS5's model; replaces 2A's "held also opens the menu"). On Home the open title is marked open (the state given to the UI track's drawing); Cross on it resumes it (Sony: "select it from your games home"); Options on it asks Close title (the question of the menu, Keep playing focused); Cross on another title closes the open one and starts the new one, with no question (the PS5 at launch: one game active, no confirmation from Home); Home pressed on Home opens the menu over Home (Resume returns to the title, Close title closes it). One title open at a time. If the title ends while Home is up, the end notice is shown as today (`sdk/PROPOSAL-title-end-notice.md`) |
| B | Home held still only opens the menu; Home with the title open stays a later step | Nothing changes |

## The PS5 checked (2026-11-18)

| Point | What is known | Level, source |
|---|---|---|
| Back to the game from Home | "Some games and apps are paused when you display the home screen." "To return to the game you were playing, select it from your games home." | Sony, `playstation.com/en-us/support/games/customize-ps5-control-center/`, read 2026-11-18 |
| One game at a time; another started from Home | "Only one game [can] be active at once"; selecting another game on the home menu starts it "without a confirmation prompt" and the previous one is closed; the Switcher asks first | press, TweakTown 2020-11 (`tweaktown.com/news/76241`), the launch firmware; a later firmware not checked |
| Closing from Home | The game's tile, Options, Close Game | third-party guides (alphr.com, seekingtech.com), consistent; no Sony page found |
| How the home screen is drawn over a game | **Not known.** AnyPS5's "overlay bus" (PR #10507) is the title's own VideoOut overlay port (the title's menus), not the system's; homebrew draws its menus by injecting into SceShellUI, which suggests a system process of its own drawing over games (not a Sony statement) | press / homebrew only |
| What the title reads on Home (`is_in_background_execution` or `is_system_ui_overlaid`) and whether it is suspended | **Not known.** Emulators answer 0 for both (AnyPS5 PR #9586); a devkit option "Instant App Suspending" is described (psdevwiki, seen only in a search summary, the page not opened) as resuming "from a suspended state rather than a background state", which suggests a game normally stays running | none confirmed |

### 4. Who builds what

| | Model |
|---|---|
| **A** (recommended) | This track: the status bit and the acknowledgement, the runtime's third away reason, the launcher's hand-over and its Home loop with a title open (the title polled, its end, the question's rules), CPU tests with controls, the board case. The UI track: the look of the open title on Home and of the question (`DESIGN.md`), as the rest of the launcher |

## Concretely (option A of each)

- **The status page** (`frame_ring.h`): a bit `ARIEL_SYS_DISPLAY_HELD` in `system` (the launcher
  writes) and a third word `held_ack` written by the runtime only: the number of the hold it has
  stood aside for (the launcher counts its holds; the bit plus the count tells an old
  acknowledgement from a new one). The rule "written by the launcher only" becomes "each word has
  one writer".
- **The runtime** (`videoout.c`, the flip worker, before each flip and while idle): the bit set
  and not away for it: the pending flip's event taken (or the away bound), `screen_away("the
  system holds the screen")`, `held_ack` = the hold's number. While held, `screen_watch()` does no
  modeset back. The bit cleared: `screen_back(latest, false)` and `held_ack` = 0. The monitor
  going away while held is the same away (one state, two reasons kept apart in the summary).
- **The launcher** (`launcher.c`): Home held over the title: the HUD's thread paused (it writes
  into the overlay's shown buffer, which the launcher now commits off), the bit set, the
  acknowledgement waited for (100 ms); then the launcher's modeset of its own buffer and Home's
  loop, which also runs `title_poll()` (the title's end, its notice) and the question's rules.
  Resume: the launcher's flips landed, the overlay put back on, transparent (one commit, as before
  the lease), the bit cleared, the HUD's thread resumed, the title's loop again.
- **Tests (CPU)**: `system/test_videoout` on the fake display: the bit makes the worker stand
  aside after its pending flip, flips counted on the clock, the acknowledgement, the modeset back
  on the clear (control: the bit ignored, the worker flips on). `shell/title_test` / `menu_test`:
  hold goes to Home, the question's rules, the fallback when no acknowledgement comes (control:
  the old 2A rule). A launcher model of the hand-over order (no launcher commit before the
  acknowledgement; control: the commit sent first is caught).
- **Board** (the author's window, `shell-kms`, new case `home-open`): A and B; Home held at 20 s,
  Home kept 10 s, Cross on the title, 10 s, Close title. Measured: the hand-over's time, the
  title's frame records on the clock while held (60 per second), the launcher's modeset and the
  title's modeset back accepted, no `EBUSY` and no lost event after the return, dmesg clean.

## Steps (one per session)

1. The runtime's side: the bit, `held_ack`, the third away reason; `test_videoout` checks and the
   control. CPU only. **Done 2026-11-18 (CPU):** `system/libs/frame_ring.h`
   (`ARIEL_SYS_DISPLAY_HELD`, the launcher's `hold`, the runtime's `held_ack`; each word one
   writer); `system/libs/videoout.c` `held_watch()`, read by port 1's flip worker before each flip
   and every 10 ms while it idles: set, the screen away for "the system holds the screen" (no flip
   is pending then: `display_flip()` waits for each event) and `held_ack` = `hold`; while held,
   `screen_watch()` makes no look and no way back; cleared, `held_ack` 0 and the way back at once
   (the modeset of the latest buffer); headless, the hold only answered; the run summary counts
   the holds. `test_videoout` (`held_run`): answered in 11 ms with the title idle and 5 ms while
   it flips (the dev PC's container; the launcher's bound is 100 ms), four flips on the clock with
   no page flip or modeset, a uevent while held brings nothing back, given back by one modeset
   then page flips, a second hold; the control (the page not read: no answer in 150 ms, the
   title's flip page flipped) seen. `make -C system check` and `make -C shell check` green.
2. The launcher's side: the hand-over, Home's loop with the title open, the rules of 3A, the
   fallback; tests and controls; the UI track's state for the open title (a stand-in look). CPU
   only. **2a done 2026-11-18 (CPU):** `shell/launcher/hold.h` (`hold_take()`: the number, the
   bit, the answer within 100 ms, then the launcher's commit; `hold_back()`: the launcher's last
   commits with the bit set, then the bit cleared; `hm_publish()` keeps the bit) and
   `shell/hold_test` against a model of the runtime's flip worker (answered in 2.2 ms, the take
   never inside a flip, no take at 101 ms with no answer; controls: no wait, the bit cleared
   first). `launcher.c`: `run_title()` split into `title_start()`, `title_loop()` (Home held in
   the menu's mode returns to Home), `title_go_home()` (the HUD's thread stopped, overlaid set,
   the hold, the launcher's modeset with the overlay off; no answer: the revoke, not
   resumable), `title_resume()` (the launcher's flip landed, the overlay on again, the bit
   cleared, the HUD's thread again), `title_finish()` (no modeset when the launcher is already
   on the screen) and `title_close_open()`; the main loop polls the open title every frame, Cross
   on it resumes, Cross on another closes it with no question and starts that one; a launcher
   stopping closes it. `--auto-home` now presses Home (a hold goes to Home);
   `--auto-home-open T`; plan cases `home-open-a` / `-b`. `make -C shell check` green, plan_lint
   70/0. On the board's CPU (2026-11-18, over ssh, no screen, no sudo, no GPU; commit of 2026-11-18 11:29):
   `hold_test` PASS, answered in 1.1 ms, no answer stopped at 100.7 ms; `test_videoout` 314
   checks, 0 bad, hold 1 answered in 10.7 ms with the title idle (the worker's 10 ms idle look)
   and 5.2 ms while it flips. Not measured: the launcher's modeset on a CRTC leased to a live
   title, the title's modeset back after it, whether the title's modeset keeps the launcher's
   overlay plane on (the board cases `home-open-a` / `-b`, the author's window).
   **2b done 2026-11-18 (CPU):** `launcher/home_menu.h` over Home: `where` (set by the launcher
   when the screen changes hands), `hm_ask()` for Options on the open title (the question at once,
   Keep playing focused), `HM_EV_DISMISS` (Circle, Home again, Keep playing: Home stays) beside
   `HM_EV_RESUME` (Resume: the screen given back), the status page overlaid while the title is
   behind Home. `launcher.c`: on Home the pad's states go to those rules while the menu or the
   question is up (the launcher's navigation waits), drawn by the same `home_menu_draw()` into
   the launcher's own overlay (its back buffer, riding on its next flip); Close title on Home ends
   the title with no wait (its end polled, Home stays); the hold that went to Home counts as no
   press there. The open title for the UI track: `struct state` `open`, `open_resumable`
   (`launcher/home.h`; not drawn: the UI track's). `menu_test`: the session over Home and the page
   (control `HM_CTL_NO_WHERE` seen); `--auto-home-open` now opens and dismisses the menu, then the
   question, on Home. `make -C shell check` green, plan_lint 70/0. Not measured: the overlay's
   layer riding on the launcher's flips while a title holds the lease (the board cases).
   **Board, 2026-11-18 (`20261118-133735-shell-kms`, commit of 2026-11-18 12:12):** launcher, title-pad,
   hud-a, hud-b PASS; but in title-pad Home held over the samples (Triangle, Cube: the SDK's own
   display, no runtime) found no answer, the fallback revoked the lease, the sample's next flip
   failed and it ended with exit 9 and AR-304 (an error the system caused). Fixed the same day:
   `launcher/hold.h` `hold_title_answers()`, the hold asked only of a title whose runtime block
   is set up; any other is closed by the hold, as before (hold_test, control
   `HOLD_CTL_ANY_TITLE`). (A first note here said a runtime title still loading has no block
   and is closed by a hold; wrong: `ariel_run.c` sets the block up before the title runs, so a
   loading title was asked, and only port 1's flip worker, born at the first flip, answered: no
   answer, the revoke. Fixed below.)
   **The hold while the title loads (2026-11-18, CPU):** `system/libs/videoout.c`
   `ariel_videoout_held_early()`, called by `ariel_run.c` with the page: a thread makes the
   worker's look every 10 ms until port 1's flip worker runs (one look at a time, `g_held_mu`); a
   hold answered before the title's screen is up sends the screen away as soon as it is up, so
   the title's first flip goes on the clock and never modesets over Home; cleared, its latest
   buffer by a modeset. `test_videoout` (`held_early_run`): answered in 1.1 ms before any flip,
   answered only while the screen is down, away at once when it comes up, two flips on the clock
   with no page flip or modeset, given back in 11 ms by one modeset, then page flips; control (no
   early look) seen: no answer in 150 ms. 325 checks, 0 bad; `make -C system check` and
   `make -C shell check` green. Home is now reachable from a runtime title at any time, as on the
   PS5.
   The launcher's frame on Home moved into `launcher/home_open.h` the same day (no change of
   behaviour) and checked on the CPU by `home_open_test` (four controls seen).
   **Review of the step (2026-11-18, CPU):** the hand-over's order, the page's flags and the rules
   of 3A read against this proposal, every check green again. One window closed: the early look's
   thread read "the worker exists" outside `g_held_mu`, so a look of its own could follow the
   worker's first look and answer a hold set in between while the worker's first flip (its
   modeset) was in flight (the launcher's commit beside the title's, the order 1A forbids); now
   the worker's birth is read under the same lock as the look (reasoned from the locks, no check
   sees it: a window of microseconds). Board case `home-open-load` added (the hold at 3 s, inside
   B's loading). Open, for the UI track: Resume / Cross on a title whose lease was revoked
   (`state.open_resumable` false) does nothing but a log line today; the drawing should not offer
   it.
   **On the board's CPU again (2026-11-18, safe mode: over ssh, no screen, no sudo, no GPU;
   commit of 2026-11-18 15:53):** `menu_test`, `hold_test`, `home_open_test` PASS; `test_videoout` 325
   checks, 0 bad. Hold answered in 1.0 ms (`hold_test`), no answer stopped at 100.2 ms; with the
   runtime, 10.7 ms idle, 5.3 ms flipping, 1.1 ms while the title loads (the early look), given
   back in 10.7 ms. The screen hand-over itself is still the board cases' (step 3).
3. The board case `home-open`, with the author (after `run-b-away`, which first shows the away
   path on the board).
4. The UI track: the look of the open title and of the question.

## To decide

All decided 2026-11-18: 1A (the lease kept, the title stands aside), 2A (runs on, told overlaid,
pad intercepted, audio on), 3A as amended (hold goes to Home, one title open, another title
closes it with no question, Options asks Close title), 4A, the 100 ms bound (not measured) and
then the revoke fallback.
