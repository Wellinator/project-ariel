# TODO: Now: what is open and next

Part of the TODO index: [`TODO.md`](../TODO.md). Now: where the project stands, the 2026-11-12 course, what is open on each track, the offline queue.

## Now

- **Notice to main (2026-12-01, title E track):** `sdk/src/display.c` (`place_commit()`, `ariel_display_place()`) and `system/libs/kernel_direct.c` (`ariel_direct_to_vram()`) change on `title-e` (`sdk/PROPOSAL-display-hotplug.md` amendment 2, N-A); do not edit them on main until it lands.
- **Landed 2026-11-30 (title E track):** `sdk/src/display.c` changed on `title-e` (`sdk/PROPOSAL-display-hotplug.md`
  amendment 1, M-A: the placed display's first flip a plane-only nonblocking commit); landed on main at the 2026-11-30 commit.

**2026-11-12** (the course review, `docs/REVIEW-2026-11-12.md`; its four decisions taken the same
day, `docs/DECISIONS.md`). Phases 0-5 and the Phase 7 MVP are closed with tags.

- **Part III, the titles** (`tests/loader/README.md`, `research/import-coverage.md`): A plays from the
  launcher with its save loaded; B is in game with sound; C's compute buffers run on their own
  amdgpu context (option 1B, kept 2026-11-13 after the probe's compared output,
  `20261113-133922-system-cq`; the graphics-ring fallback removed) and C's
  graphics buffers' `sceAgcDcbJump` is followed by the submission since 2026-11-13
  (`sdk/PROPOSAL-dcb-jump.md` 1B; not seen on the board, `run-c` with the author); H reaches its
  store's server over the internet on the board (2026-11-15, `20261115-105001-system`: the
  refused local connect handled, then `https://` requests answered 200 for 45 s, no trap; the
  transport of `sdk/PROPOSAL-net.md`, steps 1-4).
- **On the board 2026-11-15** (the author present): the headless backlog passed
  (`20261115-103536-system`: A and B 45 s without a trap on R3, 0x1105 / 0x1109, the Acb
  writers and libSceNet class B steps 1-4; neither title called the epoll, GetSockInfo or the
  new resolver calls). H stopped at its 17th `sceSslInit`: the SSL contexts (16), net pools (64)
  and HTTP handles (256) were tables indexed by id, so ids of deleted handles counted; fixed the
  same day (live entries kept with their ids, ids still not reused as in AnyPS5), and H then ran
  45 s. From the launcher (`20261115-105601-phase7-kms`): A left by Home with no notice; H shows
  a picture for the first time, but **its text and HUD are missing**: headless, none of its 14
  instanced UI draws per frame leaves a pixel, only the full-screen background does, while the
  atlas, descriptors, instances, constants and state it hands the GPU all read right
  (`docs/BOARD-FACTS/community-and-milestones.md`, `run-h-scene-dry`). Suspect 1 (2026-11-15, "the pixel shader skips
  its export when no lane is left") is closed: it was an artefact of the program dump cut at
  the first `s_endpgm` (`agc_dump.c`, fixed); the whole shader ends with LLVM's null export
  (`20261115-163639-system`). The three board freezes of `tri_kill_skip_fs` tested a shape H
  does not have (`docs/BOARD-FACTS/community-and-milestones.md`, H's row). **Cause found the same day** (`uv-p10-*`,
  `uv-slots-*`): H reads all its flat inputs (the instance colours and the alpha its kill
  tests) through `v_interp_mov_f32 P10`, and on this chip a `FLAT_SHADE` input holds the
  provoking value in P0 and zero in P10 / P20 (ACO reads P0), so H's alpha is 0 everywhere,
  every lane is killed and the wave exports null. B's 32 pixel shaders use no `v_interp_mov`
  (no second case here); AnyPS5 accepts P10 of a flat input with the last vertex provoking
  (H's case) and compiles it to the flat value (level 3). **`sdk/PROPOSAL-flat-slot.md`
  approved and implemented 2026-11-15** (1A 2A 3A 4A, `system/libs/agc_flat_slot.c`): the
  submission walk rewrites those reads to P0 in the title's program, per the draw's input
  table, once per program, counted and named. Offline: on H's dumped shader exactly its 22
  reads change. **Seen on the board** (`20261115-174425-system`, `docs/BOARD-FACTS.md`): one
  `flat slot` line with the 22 reads, the glyphs and the top bar in the 10 and 20 s frames;
  the control (`ARIEL_FLAT_SLOT=0`) gives the 0-pixel interface. `run-a` / `run-b` on this
  build pass with no rewrite and no stop (`20261115-175025-system`). **From the launcher
  (`20261115-175619-phase7-kms`) H's whole interface runs** (the author: "perfectly"); an
  install answers H's own "The location isn't available": it needs `/mnt/sandbox` and the
  console's installer (`libSceAppInstUtil`, not provided), which Ariel does not have. Read
  in H's binary 2026-11-15 and proposed: `sdk/PROPOSAL-install.md`, approved 2026-11-16
  (H takes only the uninstall from the installer; `/mnt/sandbox` is its installed check; it
  installs into a homebrew mount payload's roots; corrected 2026-11-16: 1D the alias only, 2A
  H's refusal kept as a retail console's answer). **1D done 2026-11-16, corrected the same day**:
  the alias `/mnt/sandbox/<own id>_000/app0` of `/app0` in file calls and module loads, the
  folders above it read-only folders for `stat` (`kernel_file.c`, `test_files`); H's installs
  still answer "The location isn't available", which is the expected answer (2A). Not run on
  the board yet: a headless `run-h` (gfx-ok) to see H start as before. A leaving by Home still
  not exercised. Triangle stops it at `sceImeDialogInit` (the on-screen keyboard, class C).
  Still with the author: `run-b-away`, `run-c` past the jump (`system-cq`), then the image's
  first boot.
  - [ ] Open (no source): whether a retail PS5 title sees `/mnt/sandbox` at all (if it is
    confined to its own root, `PROPOSAL-install` 1C, no alias, is the faithful answer), and what
    listing or opening the folders above the alias gives (ENOENT today, which no FreeBSD gives for
    a folder that exists).
  - [x] `system/test_agc_submit`, "flat slot: a program running past GPU-visible memory stops",
    was intermittent (2 of 6 runs on 2026-11-16). **Fixed 2026-11-16**: the flat-slot scan's
    `visible()` kept a 4 KiB page after one visible word; the test's arena (64-byte aligned)
    ended at +0xf00 in its last page, so the scan read the statics after it, and the word at
    +0xb28 was the low half of the `g_log` pointer (ASLR, changes per run), sometimes a
    `v_interp_mov` of attribute 44. Production was not affected (every mapping is whole 16 KiB
    pages, `kernel_direct.c`), but `visible()` now keeps a page only when all of it is visible;
    the arena is 16 KiB aligned; a new check ends the visible part inside a page with that word
    after it (the old cache fails it, planted once). 50 runs in a row, 281 checks, 0 bad.
- [x] **Board batches in the tooling** (2026-12-02, the author approved the batch flow,
  `docs/WORKFLOW/parallel-tracks.md` "Board sessions"; `main` owns the board tooling). Today the flow is kept by
  hand. Steps: (1) `ariel update` / `sync` stamp the image with the folder's `git describe`
  (on the ESP, beside the image) and `ariel status` shows the image's, `ariel hot`'s and
  `ariel-lab`'s commits together; (2) `ariel update` refuses, without `--force`, an image whose
  stamp names a commit the folder does not contain, with a control; (3) a "board busy" mark for
  unattended runs (the track, the commit, the time; `ariel test` and `ariel hot` refuse while
  another track's mark is fresh, with a control), since two `ariel test` sessions do not see each
  other today; (4) optional: `ariel batch <branch>...` makes `board/<date>` in its own worktree
  and prints the commits it holds.
  **Status 2026-12-17: re-scoped and approved by the author as "the board only moves forward"
  (additive images, `docs/DECISIONS.md` 2026-12-17)**, in steps: (A) the commit inside the image
  (`/etc/arielos-commit`, `ariel-run`'s log and `stop.txt`, `ariel status`); (B) `ariel sync` /
  `update` refuse an image that does not contain the board's commit or is `-dirty`, without
  `--force`; (C) `docs/WORKFLOW/parallel-tracks.md` "Board sessions" step 5 moves forward to the current `main`
  image; (D) "Rules for every track": a fix that changes what runs on the board lands the same
  day its review passes. Open for the author: `ariel hot` from a track folder requiring the board
  image's commit. The check by hand before a title (`uname -v`, `grep -c ARIEL_AGC_REZ`), needed until A/B, ended 2026-12-18 (A and B seen on the board).
  - [x] A (2026-12-17, review PASS): `/etc/arielos-commit`, the `os/out` stamps, `ariel-run`'s first log line and `stop.txt` line 2, `ariel status`. In a real image since 2026-12-18 (the `main` image of 2026-12-17 on the board, `ariel status` shows it).
  - [x] B (2026-12-17, review PASS): `ariel sync` / `update` refuse without `--force` an image with no stamp, `-dirty`, or lacking a non-merge commit the board ran; the busybox `read go` handshake to be seen on the board at the next sync.
  - [x] C (2026-12-17, docs only): `docs/WORKFLOW/parallel-tracks.md` "Board sessions" states the forward rule (what `forward_refusal` refuses, no `--force` to go back) and steps 1-5 agree with it: step 3's batch image moves forward, step 5 runs `ariel hot --restore` / `--launcher --restore` first, then `ariel update --reboot` from the clean main folder (a `main` `os/out` image older than `main` is rebuilt, not synced). The manual `uname -v` / `grep -c ARIEL_AGC_REZ` check is kept there until `ariel status` shows a stamped image. The development aids moved to `docs/WORKFLOW/development-aids.md` (529 -> 453 lines; the new part 116). Follow-up (review of the 2026-12-17 commit): the forward rule keeps only what landed on `main`: commits the board ran that never landed (a failed batch track) are dropped with a warning, so a batch can return to `main` without `--force`.
  - [x] D (2026-12-17, docs only): "Rules for every track" rule 6: a fix that changes what runs on the board lands on `main` the same day its review passes, its gate the forced full check (492 s) run for that landing; the open `ariel hot` point recorded there for the author.
  **Closed 2026-12-17 (A-D done).** Seen on the board 2026-12-18 (`ariel sync` of the `main` image of 2026-12-17 18:02, `--reboot`): the board, with no stamp yet, was accepted once with the warning B prints for it; the SHA-256 check passed and the sync went through the handshake's go path; after the reboot `ariel status` shows the stamp (A). Not seen on the board: a refusal (a `-dirty` image, an image lacking a commit the board ran) and the handshake's stop answer, judged only by `ariel_test`'s controls. Whether `ariel hot` from a track's folder must contain the board image's commit is the author's to decide; the original steps (3) and (4) were not in the re-scope and stay open below. Known limits (final review of the 2026-12-17 17:59 commit): the check reads only the image stamp, so a hot-swapped `ariel-run` or launcher is outside it (step 5 restores them first), and a commit cherry-picked to `main` under another hash looks unlanded (cherry-pick is not allowed on `main`); after a batch whose track failed, an `ariel sync` of a stale `main` `os/out` file is accepted, only step 5's rebuild rule prevents it. Follow-up: an `ariel sync` warning when the image is not `main`'s current commit.
- [ ] **Board busy mark and `ariel batch`** (2026-12-17, left from "Board batches in the tooling",
  steps 3 and 4 of 2026-12-02): a "board busy" mark for unattended runs (the track, the commit,
  the time; `ariel test` and `ariel hot` refuse while another track's mark is fresh, with a
  control), since two `ariel test` sessions do not see each other; optional: `ariel batch
  <branch>...` makes `board/<date>` in its own worktree and prints the commits it holds.
- [ ] **VideoOut: the flip worker's printf on the timed away path** (2026-11-25, title E's report).
  `screen_away()` prints before the title's event is delivered (`system/libs/videoout.c:1384`,
  called on the EBUSY path at `:1578-1580`); a slow stdout (the Docker mount: 300-600 ms) delays
  the event past the 1100 ms bound. `make -C system check` now writes test_videoout's log to the
  container's `/tmp` (2026-11-25), which hides it in the test only; the cause also applies on the
  board (a slow log sink). Step: keep the message off the timed path (print after the event), with
  a check and a control where the log write blocks.
- [ ] **test_videoout: the "pacing:" records checks fail intermittently** (2026-11-25, found
  while checking the 2026-11-25 commit): 2 of 25 runs in ariel-dev:f44, with the log in `/tmp`; 42 flips shown
  and their arguments kept, but record 0 lacks `ARIEL_FR_MODESET` and records 1-40 lack the
  event's count and vblank time (`system/test_videoout.c:607-616`, also the `pacing stats` and
  `gpu:` checks). Cause not known yet.
- [ ] **Frame telemetry and the Home menu over a title** (2026-11-17, the author's request;
  `sdk/PROPOSAL-frame-telemetry.md` and `sdk/PROPOSAL-home-menu-over-title.md`, both approved the
  same day, the HUD on by default in development). One step per session:
  - [x] T1 (2026-11-17): the per-flip record from the kernel's flip event (`vblank_ns`, `sequence`)
        in the flip worker (`system/libs/frame_ring.h`, `videoout.c` `frame_record()`); `--fps`
        and the run summary's "frame pacing" line computed from it. `test_videoout` 284 checks, 0
        bad (pictures held 3 vblanks found exactly; the control timed by the CPU's clock fails 9 of
        13). A flip of the buffer already shown is no longer counted by `--fps` (no new picture).
        On the board's CPU (safe mode, 2026-11-17): `test_videoout` 284 checks, 0 bad, the control
        failing 9 of 13 as on the PC. The kernel's real flip events not seen yet: the next title run
        prints the new line (a GPU run: with the author present)
  - [x] T2 (2026-11-17, CPU part): the ring in shared memory (`frame_ring.h`: magic + size header,
        `ariel_frame_ring_map()`, `ariel_frame_drain()` counting lost records, the CSV row);
        `ariel-run` maps `ARIEL_PERF_FD` (the launcher's, step T3) or makes its own memfd for
        `--perf-csv` / `--fps`; `--perf-csv FILE` drained every 200 ms, the summary gives rows and
        lost. `test_videoout` 292 / 0: another process reads the 42 records from the memfd (control:
        mapped private, nothing found), the drain after a lap counts 477 lost and reads the last
        1023 in order, the CSV rows written by hand; `system/perf_csv_check.sh` on the drained CSV
        in `make -C system check` (control: a row cut out is seen). Fixed on the way: the copy's
        overwrite check was off by one (`<=` let the slot a push in progress fills through).
        **Not run on the board:** `test system run-a-perf` (headless, gfx-ok, a GPU run: with the
        author present): rows = the summary's flips, no frame gap, the held counts
  - [x] M1 (2026-11-17, CPU part): the close handler (`loader/trap.c` `trap_term_init`: `SIGTERM`,
        `SIGINT`, `SIGHUP`) opens the gates at once (`ariel_agc_submit_exiting`), the watch thread
        prints the summary and exits 0. `agc_submit.c`: the gates published before the submission
        (a close inside the ioctl missed them), later buffers' gates opened before their submission,
        no display hold once exiting. `test_agc_submit` M1 (a) (b) failed on the old order, (c)
        control; `test_trap` 8 (control: no handler, killed). **Not run on the board:**
        `test system run-b-term` (headless, gfx-ok, a GPU run: with the author present): exit 0,
        the "closed the title (SIGTERM)" line, no ring timeout in its dmesg; then Home from the
        launcher (`.\ariel run`) with dmesg empty
  - [x] `test_videoout`'s timed waits failed now and then under `make -C system check`'s load
        (2026-11-17, seen twice). Fixed 2026-11-17: "the next wait counts one more" now counts from
        the vblank the call was made in (`WaitVblank` ends at the grid's next vblank after its call:
        c0 + 1 + the whole periods from vblank c0's time to the call, or one more for a boundary
        between the two clock reads; the old c0 + 1 assumed the thread was not delayed); the six
        "flip shown" waits judge that the event comes, not when: 2 s (the away case's bound) instead
        of 200 ms. 8/8 under 12 busy loops on 8 CPUs: neither seen again; there the +-2 ms checks
        ("vblank waits one period apart", "vblank event: one period apart", "its time that
        vblank's") fail at times, as real-time windows do at 150 % overload; never seen under
        `make check`, left as they are
  - [x] M2 part 1 (2026-11-17, runtime): the status page in the frame ring's shared block
        (`frame_ring.h` `system` / `hud`, `ARIEL_SYS_UI_OVERLAID`, written by the launcher only;
        `g_ariel.system_page` from `ARIEL_PERF_FD`); `sceSystemServiceGetStatus`
        `is_system_ui_overlaid`; `scePadRead` / `ReadState` the intercepted record (shadPS4
        `9ac8b23`). `test_pad` 167 / 0, `test_system_service` 44 / 0: the new checks failed on the
        code before (4 bad), the controls (flag cleared) pass on both
  - [x] M2 part 2 (2026-11-17, CPU): the lease with universal planes (CRTC, connector, primary
        and cursor planes; `shell/launcher/lease.h`), the overlay left to the launcher.
        `shell/lease_test` (models of amdgpu's planes and `drm_lease.c`): 22 checks, controls
        (every possible plane: the overlay leased; the old list with the cap: `EINVAL`) seen.
        **Not run on the board:** any title from the launcher (`.\ariel run`, the author's
        window): the `[title] ... lease` line names two planes, the title runs as before
  - [ ] Board probe (the author's window): the launcher's overlay commits beside the lessee's
        flips, and title B's stall with the overlay. **Ready 2026-11-17 (CPU):**
        `shell/launcher/overlay_probe.h`, `launcher --auto ... --probe overlay`; plan cases
        `overlay-probe-a` / `overlay-probe-b` in `tests/plans/shell-kms.tests`. Part 1 judged by
        the CRTC's CRC over the launcher's still picture (transparent equal, coloured different);
        part 2 prints per 5 s phase the title's vblanks held (frame records through
        `ARIEL_PERF_FD`, `title_run.perf_fd`) and the launcher's commits. `flip_ebusy` itself is
        not visible from the launcher (the title's display counts it, no record carries it): an
        EBUSY that costs a frame shows as held 2. Then decide 1A or the fallback B
  - [ ] T3: the HUD drawn by the launcher from the ring (FPS / frame time / pacing graph).
        **Model done 2026-11-17 (CPU):** `shell/launcher/hud.h` (`hud_model_build`, `hud_lines`):
        level 1 the FPS sampled every 500 ms (MangoHud); level 2 the last screen time and p50 /
        p99 / max / 1% low over the last 200 pictures; level 3 the last 240 finished pictures as
        bars (screen time, vblanks held from the flip events, the title's frame time), vblanks
        late and latency p50. Every value at the last picture shown while the title is on time;
        the picture on the screen late (past the recent median of vblanks + 1/2 period) is live:
        the head time counts, the FPS at the HUD's clock, a live last sample finished at its own
        value when the next picture comes (`sdk/PROPOSAL-frame-telemetry.md`, three amendments).
        `shell/hud_test` (in `make check`): a scripted 60 Hz title with one frame in ten held 3;
        controls (bars timed by the submissions, live at all times, never live) seen. **Drawing
        done 2026-11-17/18 (CPU):** `shell/launcher/hud_draw.h`, MangoHud's structure in Ariel's
        palette (`DESIGN.md` "Performance HUD"); the graph MangoHud's `frame_timing` line, 200
        samples (level 2's window), scale 0 to the largest sample and never under 50 ms
        (MangoHud's fixed 0..50 drew a loading as a plateau); after the second impeccable
        critique (20/32) and the author's answers of 2026-11-18: the HUD's own desk-scale type
        (`shell/font/hud.afn`, 32/600, 24/600, 20/400, `tools/fontc` `HUD_STYLES`, CPU only),
        the panel 448 x 300 (6.5 % of the picture; 512 x 468 before; 448 x 332 with the gpu
        row of 2026-11-19), one large number, one
        pacing row, the caption on one row, colour only in the late state (`hud-held-3` on the
        head time, the live segment and the caption's max); `hud_draw8` with the kept panel
        (2.3 ms on the board at the old size); `hud_test` checks the table, the sizes, the text
        inside its padding, the line at the script's places, the caption's gutter, the stall
        live (the three coral places) and finished, two long samples apart, "--" and the caps,
        with the controls seen (fixed scale, wide caption, one ink among them); `hud_test --png
        <dir>` writes the levels over a stand-in picture. **On the board** (`20261117-2*-shell-kms`, `docs/BOARD-FACTS.md`): the
        HUD drawn in place on the probe's plane by a thread at nice 10 on CPUs 13-15, redrawn
        every vblank period: draws 2.3 ms, gaps <= 21 ms; the freezes the author saw were B's
        own stalls (the HUD's picture the same for exactly their length). Not seen on the board
        yet: the live stall and the growing scale. **The launcher's own HUD done 2026-11-18
        (CPU):** `shell/launcher/hud_live.h`; the launcher always placed, its overlay made at the
        mode's size, turned on transparent before each lease (one commit, none while the title
        runs), the memfd with the status page's level (`--hud`, default 2), a thread at nice 10 on
        the system's CPUs drawing into the shown buffer, the plane off with the modeset after the
        title; `hud_test` runs the thread's step on a scripted ring (12 checks, 2 controls). Not
        run on the board yet (`shell-kms` `hud-a`, `hud-b`; every other launcher test now runs
        placed). The HUD level from the menu: done with M3 (below). The "[error] the atomic flip: No such
        file or directory" at Home in the probe runs is the title's flip after the revoke
        (`docs/BOARD-FACTS/input-and-display.md`, "Display handover by a DRM lease"), Close title's order, not a
        launcher fault
  - [ ] M3: Home opens the menu (Resume, Performance HUD, Close title with a question); the menu's
        drawing by the UI track. **The system's side done 2026-11-17 (CPU):** the author's
        answers: the UI track lays the menu out, this track provides what it needs; only M3's
        three actions; Home held also opens it (2A). `shell/launcher/title.h` menu mode (a press
        reported at its release, a hold once at 1.0 s, Home never ends the title) and
        `title_close()`; `shell/launcher/home_menu.h` (the rules, the status page);
        `shell/launcher/canvas.h` (the CPU drawing the HUD now shares; its previews byte for byte
        the same); `shell/launcher/home_menu_draw.h` (the UI track's file: the contract and a
        stand-in). `title_test` (menu mode, close; control: legacy mode) and `shell/menu_test`
        (rules, page, the drawing's contract; four controls) in `make check`. Left: **(UI track)**
        the menu's drawing in `home_menu_draw.h` (DESIGN.md "Home menu", the M3 rows only).
        **The launcher's wiring done 2026-11-18 (CPU, option C):** the menu mode on whenever the
        HUD's thread runs; the loop feeds every pad state and Home to the rules, `hm_publish` and
        `hud_live_menu_set` on every event, Close title calls `title_close`; the HUD's thread draws
        the menu into a full-screen system-memory layer and writes it into the shown buffer with
        the HUD composed under it, no commit (`shell/launcher/hud_live.h`); the level chosen kept
        for the next titles; `--auto-home` closes through the menu's own presses. `hud_test`: six
        steps every pixel against the reference, two controls. Not run on the board: `shell-kms`
        `home-menu` (by hand), and every `--auto-home` case now ends through the menu (`hud-a`,
        `hud-b`, `title-hang`, `launcher-game-auto`). Unmeasured: the full-screen write into VRAM
        (32 ms for the first opening on the dev PC in system memory, the stand-in's float blend)
  - [ ] Later: GPU time per frame: approved 2026-11-18, `sdk/PROPOSAL-gpu-frame-time.md` (busy time split at the flips from the system's stamps, bottom of pipe at a buffer's start as the Mesa overlay's `gpu_timing`, the decompress pass apart); step 1 (the stamps and the split, `test_agc_submit`) and step 2 (the record's `gpu_ns` / `gpu_extra_ns` / `gpu_flags`, the CSV's two columns, the run summary, `hud.h`'s model; `test_videoout`, `hud_test`) done 2026-11-18, CPU; step 3 on the board 2026-11-18 (`20261118-182558-system` submit, `20261118-191431-system` run-a-perf: A's GPU time per frame p50 1.478 ms against 16.67 ms on the screen, 916 of 917 rows known, `docs/BOARD-FACTS.md`); the HUD's drawing of it done 2026-11-19 on the UI track (a gpu row and an area under the graph's line, CPU; the board owed); Home with the title kept open behind it: approved 2026-11-18, `sdk/PROPOSAL-home-with-title-open.md`; step 1 (the runtime stands aside on `ARIEL_SYS_DISPLAY_HELD`, `test_videoout`) and step 2a (the launcher: `launcher/hold.h`, `hold_test`; Home held goes to Home, Cross resumes, another title closes it) done 2026-11-18, CPU; step 2b (Home pressed on Home: the menu over Home; Options on the open title: Close title; the open title in `struct state` for the UI track) done 2026-11-18, CPU; first board round 2026-11-18 (`docs/BOARD-FACTS/community-and-milestones.md`, `20261118-133735-shell-kms`: a hold over a sample revoked it; fixed: `hold_title_answers()`, `ariel_videoout_held_early()`); step 3 on the board 2026-11-18 (`home-open-a`, `-b`, `-load`, PASS, `docs/BOARD-FACTS.md`: the hold, Home and the give back right with A and B, loading included); next: the UI track's look (step 4), and the two follow-ups below
  - [ ] Follow-up (found 2026-11-18, `home-open-b`): **title B's flip events go missing after a
    commit of the launcher beside its flips, and it does not recover** (the 1 s away / modeset
    cycle; seen first by the overlay probe, 2026-11-17, now after Home's give back; the author saw
    flickers). A, unscaled 1920x1080, recovers; B, 3840x2160 scaled by the plane, triple-buffered,
    does not. Next: read why a lessor's commit makes a lessee's page-flip event go missing
    (`drm_atomic_helper.c`, amdgpu_dm, `drm_lease.c`) and why the recovery modeset does not end it,
    offline; then a proposal with a board case ready (`docs/BOARD-FACTS/input-and-display.md`, "The system's overlay
    beside a leased title's flips")
  - [ ] **0.1.1**: the publication (the image of 2200163 passed on the board 2026-12-28; only documents changed since)
    (`docs/ROADMAP.md`, "0.1.1"; `docs/RELEASE.md`, "Checklist: a version", steps 4 to 10)
  - [ ] The system update: an update from the screen on the board, once 0.1.1 is published (the first with a manifest)
    (`sdk/PROPOSAL-system-update.md` step 6; the rest of step 6 passed on 2026-12-28)
  - [ ] First boot of a fresh drive (board, 2026-12-28; the code is 0.1.0's): `wgpcheck FAIL fused: factory-record: write
    failed`, `/system_data/priv/arielos` is not there yet when the record is written (`os/init/wgp_boot.h`)
  - [ ] The launcher on any screen mode (2026-12-27, CPU; `sdk/PROPOSAL-display-plane.md` amendment 1): on the
    board `picture-up`, `picture-down` and `picture-title` passed on 2026-12-28; left: `picture-screen` on a 4K, 1440p or
    720p screen. Then a proposal to scale the overlay plane too: text over a title is
    half as tall at 4K and too large for its boxes at 720p
  - [ ] Follow-up (found 2026-11-18, `home-open-a`): **title A launched by the launcher (`--auto`)
    sometimes never makes its first draw** (2432 buffers of 245 dwords, black, no save mounted;
    `hud-a` of `20261118-133735` drew only after buffer #128; the good runs within 64). Next,
    offline: what A waits for after its first `sceAgcDcbWaitUntilSafeForRendering` under the
    launcher; then `home-open-a` again to see A come back moving
- [x] **Pictures and a load demonstration** (2026-11-16, the author's request, outside the Part III
  queue): `tests/perf/cubes_kms` (Phase 4's instanced cubes on screen, swinging; `tests/perf/README/cubes-kms.md`,
  "The cubes on screen") and `ARIEL_FRAME_DUMP` for `tri_kms` / `cube_kms`
  (`tests/graphics/frame_dump.h`). On the board: the shots `20261116-114727-phase3-kms` (PASS 2/2), the
  cubes `20261116-115850-phase4-kms` (PASS 6/6, after a first run that showed the whole turn going
  edge-on).
- **Phase 6, the image**: track `os` (`D:\BC-250\Project Ariel-os`, `next_prompt-os.md`); boots in
  QEMU, the first board boot failed at DHCP. **The system UI**: track `ui` (`next_prompt-ui.md`).
- **Next offline**: the trophy icons (`getifaddrs` with the board's interfaces done 2026-11-17:
  `system/libs/libc_internal.c`, AnyPS5's model; `test_libc_internal` 106); H's `setsockopt` 0x1105 and 0x1109 done 2026-11-13 and seen on the board 2026-11-15
  (`research/libSceNet-spec/sockets-resolver.md`).
  On the board with the author: `run-c` past the jump; later the probe of the console's jump word (1A).
  The review's queue (R1 closed 2026-11-13: `sdk/PROPOSAL-compute-queue/amendment-1.md` amendment 1 built,
  the probe run with the author, 1B kept and the graphics-ring fallback removed;
  R7 + C1 done 2026-11-13 (the flip-queue checks deterministic, four hotplug-worker fixes;
  `docs/REVIEW-2026-11-12.md`); C2 done 2026-11-13 (gates opened at any stop, the fallback's
  "provided" order, graphics waits named); C3 done 2026-11-13 (memory and loader: six fixes,
  `system/test_kmem`, `system/test_trap`); C4 done 2026-11-13 (no errno leak; SIGFPE / SIGTRAP
  and stack overflows reported, signals blocked in a stop, the thread named); C5 done
  2026-11-13 (service libraries: four fixes with controls, three deviations and the rank of 21
  specs recorded); C6 done 2026-11-13 (the SDK: packets, registers and the `.asb` loader
  clean; seven bound fixes, `tests/graphics/sdk_bounds_test`); the audits are finished); hand-off
  `next_prompt.md`.

