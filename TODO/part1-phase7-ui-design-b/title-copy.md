# TODO: Part I: Phase 7, titles between storages (copy, move, delete)

Part of [`TODO/part1-phase7-ui-design-b.md`](../part1-phase7-ui-design-b.md) (the file manager module's first item): the
title copy's steps, on the runtime's side and on the screen, and what a delete still does not reach.

- [ ] Titles between console storage and a USB drive: `sdk/PROPOSAL-title-copy.md`, **approved
      2026-11-19** (the PS5's flow: Options on a title + Settings > Storage, no directory browser).
      Steps: 1 `main` ships `ariel-copy` + `usb-write` (CPU test, QEMU); 2 the UI's prototype and
      `DESIGN.md` "Storage" (**done 2026-11-19**, approved by the author); 3 the launcher (Settings > Storage's rows, panel and titles' list **done 2026-11-21**;
      the title page's Options and its questions **done 2026-11-21**, the answers inert until
      step 1's `ariel-copy`; next, after it lands: the progress, the toast, Delete in Settings); 4 the board with the author. Saves' backup stays open above.
      **The UI side is complete (2026-12-01, parts 1-4 below)**, pending step 4 on the board with the author.
      **Step 4 started 2026-12-02** (batch `board/2026-12-02`): copy to console storage PASS (1.1 GB, 22 323 files, about 1000 s, `usb0` read only after); the move out, the pull mid-copy, Delete and a title started mid-copy not run. The speed: Amendment 1 **proposed 2026-12-03**, measured on the board the same day (the per-file fsync is 95-97 % of the copy; a syncfs each 64 MiB: 837 s against 1283-1621 s; on the SSD 33 s against 99 s and 1.0 GB written against 12.8 GB), waiting for the author. The copy in step 4 went to the system pendrive (console storage is `/user/app` on `sdb2`): Amendment 2 (Settings > Storage > Installation Location as the PS5's, M.2 SSD storage by default when present; the UI track's work after approval) **proposed 2026-12-03**.
      **Amendment 1's S2 done 2026-12-07** (no fsync per file, a syncfs each 64 MiB, Amendment 2's step 2b link; QEMU 204 PASS, 0 failures; review fixes in the next commit: `copy_test` 66 checks, 10 controls, an `LD_PRELOAD` fsync counter). **Fixed 2026-12-11** (the review's open point): a move onto the SSD points `/user/app/<id>` at the SSD's copy before the source is deleted; a link that fails ends `io <errno> link user/app/<id> (the source kept)` and deletes nothing (`copy_test` 71 checks, 11 controls; QEMU judgements 17 and 18 again; 2026-12-11, review
      PASS). Open from that review: a power loss on a move from console storage between the folder's
      rename aside and the link leaves `/user/app/<id>` absent and the next sweep removes the `.del`
      folder (nothing lost: the SSD's copy stands and the launcher's scan of `/mnt/ext1` lists it
      again; not with a custom scanpath); the same after a failed rename back. Closing it:
      `renameat2(RENAME_EXCHANGE)` of the new link with the folder, and a sweep that keeps a
      `.copy-<id>.del` while `/user/app/<id>` is absent. Also: no control of its own for the console
      fail-link case; a console folder named other than its titleId leaves other links dangling after
      a move. QEMU judgement 17 copies onto the SSD but does not move: the move's link on the real
      helper is the board's (S3). Next: S3 on the board with the author.
      **Step 1b done 2026-12-01** (review PASS): `usr/lib/arielos/usb-write`
      (`sdk/PROPOSAL-usb-sftp.md` Amendment 1), QEMU judgement 18. Review notes, not
      blocking: `end`'s loud path (EBUSY, a mark still set) has no control; FAT12/16 not
      judged; a non-atomic take-over between two concurrent `begin`s (one copy at a time
      today); `end` does not check its caller is the owner.
      **Step 1a done 2026-11-22** (CPU): `shell/ariel_copy` (copy, move, delete, sweep;
      the line protocol, version 1, in its header and in `shell/README.md`, "`ariel_copy`"),
      `copy_test.sh` 32 checks with 3 controls in `make -C shell check`. Delete is a mode of
      `ariel_copy` (the proposal did not say who deletes; the session's choice, confirmed
      by the author on 2026-11-22). **Left of step 1:** 1b `usb-write <N> begin|end` on the image, the
      package and a QEMU judgement (an exFAT and a FAT32 drive: a move out and a copy
      back, read only again after; a 4 GiB file refused for FAT32; NTFS never remounted;
      a hot-remove mid-copy). Then the UI's steps start `ariel_copy` and read its lines
      - [x] Step 3, the progress (UI, step 1 of 5; the 2026-12-01 commit + fixes of 2026-12-01; reviews FAIL x4 then PASS 2026-12-01; `shell/README.md`, "The title copy in the
            launcher"): `launcher/copy_run.h` (start, the pipe read every turn, the lines,
            cancel, reaped), the Options answers start `ariel_copy`, the title page's progress
            and its Cancel question, the library read again on `ok` (an empty one accepted), the helper cancelled and
            reaped at the launcher's exit within PID 1's STOP_MS, the start's sweep; `copy_run_test` (25 checks, 27 controls) and
            `copy_draw_test` (10 checks, 10 controls) in `make -C shell check`. Review gaps: main()'s exit order,
            the whole exit's time and the reap bound after SIGKILL reached by no CPU test; refusals (the
            sweep, --games) only in the log; a title being moved or deleted can still be played from
            Home until the pause (3A) lands. Next: the end's toast,
            the Library cover's bar and Home's chip, the pause while a title plays, Delete in
            Settings > Storage
      - [x] Step 3, part 2: the copy shown elsewhere (UI, step 2 of 5; 2026-12-01, review PASS on the first pass; review gaps: test 22 counts one toast but not its turn, the bar's and chip's colours unchecked, a failed copy_start shows no toast, a move's or delete's failure uses copy wording; `shell/README.md`, "The
            title copy in the launcher, (2)"): the end's toast, one line per `ariel_copy` status
            (`copy_run.h` `copy_toast_text`, `copy_end_toast`: once, on the end's turn, never for the start's
            sweep), a refused answer's toast (`copy_refusal_of`, `copy_refusal_toast`), the toast drawn over
            everything (`home.h` `toast_scene` from `scene_boot`, gone after 2.4 s), the Library cover's bar
            (`cbar_box`), Home's card chip ("Copying 33%", "Moving 33%"; `chip_draw`); the pills' shapes in
            `launcher/copy_shapes.h`, a row of the atlas right of the boot's lockup. `copy_run_test` 28 checks,
            31 controls; `copy_show_test` 5 checks, 6 controls; previews in `captures/copy2-previews/`. Waits
            for the author's look and the review. Not drawn: the toast's fade and rise, the chip during the
            row's move, "Paused" (the next step's)
      - [x] Step 3, part 3: the pause while a title plays (UI, step 3 of 5; 2026-12-01, review PASS on the first pass; review notes: a move turning to deleting between Play's check and the SIGSTOP, a forked usb-write child not stopped, --auto retrying a refused title; `shell/README.md`,
            "The title copy in the launcher, (3)"; proposal 3A): `copy_run.h` `copy_pause_plan` (one decision per
            title event: SIGSTOP before `title_spawn`, SIGCONT at a failed spawn and in `title_finish`, every end
            of a title; stays stopped behind Home until the title closes; a run started with a title open
            stopped at once, the start's sweep too; never a signal to a helper reaped or not running; a helper
            told to end never stopped, `copy_cancel` resumes it), `copy_pause`; `home.h` `copy_view_pause`: the
            page's "Paused while playing", Home's chip "Paused". `copy_run_test` 33 checks, 38 controls (the
            fake really stopped, 'T', and resumed; the exit with it stopped inside the budget);
            `copy_draw_test` 11 checks, 11 controls; `copy_show_test` 6 checks, 7 controls; previews in
            `captures/copy3-previews/`. The Home menu has no storage line in the prototype: none drawn. Play of
            a title being deleted (a delete of it, its move at "state deleting") starts nothing and shows
            "<title> is being deleted" (`copy_play_refused`; the author, 2026-12-01). Previews approved by the
            author; waits for the review
      - [x] Step 3, part 4: Delete in Settings > Storage (UI, step 4 of 5, the last UI step; 2026-12-01, reviews FAIL x2 then PASS; review notes: a folder mismatch refused with the "storage not there" toast, the drive copy's return after a copy-in untested;
            `shell/README.md`, "The title copy in the launcher, (4)"): ok on a storage's title asks "Delete
            <title>?" in the rows' place (Keep focused); Delete starts `ariel_copy delete` on that title's
            library folder on that storage (`home.h` `copy_list_dir`, through `copy_begin`: one run at a time,
            the refusals' toasts, the end's toast and the reload of steps 1-2); the run's value in the list
            ("Copying 33%", "Moving 33%", "Paused", "Deleting") and its note in the panel; no action and no ok
            hint on NTFS or on the title ariel_copy works on; the cover greyed with Delete focused (a baked card
            under the Storage card in its slot, `library.h` `lib_gone_xy`). `copy_store_test` 13 checks, 14
            controls (review FAIL 2026-12-01: the question named the title at the list's focus index while
            Delete took the stored one, a drive pulled moved the indices; fixed: drawn and answered from the
            stored title, `set_del_sync` re-finds or closes it; second review FAIL: a library read left the
            Storage model on the old indices for up to 1 s, "Delete A?" deleting B; fixed: the model rebuilt
            at once after a read, and the question keyed by the title's folder, `copy_list_dir` refusing a
            folder other than the one asked about); the drive's copy after a copy in is not listed
            (a deviation, in DESIGN.md "Storage"); previews in `captures/copy4-previews/`. Waits for the author's look and the review.
            **With it the UI side of the title copy is complete**, pending step 4 on the board with the author
            and `main`'s `usb-write` (step 1b)
- [ ] Later (the author, 2026-11-19: "manteremos 1 cópia apenas. Futuramente melhoraremos isso"):
      the same title on two drives. Today the first registered plays and the other is ignored and
      not listed anywhere (`shell/launcher/register.h`, "another app's registration"); a drive's
      number follows its mount order (`/mnt/usbN`), the volume label would be steadier (main)
- [ ] Titles that still cannot be deleted, because nothing lists them (the review of the launcher's delete,
      2026-12-23; the author's rule: content that cannot be deleted is wrong): a second copy of a title whose id
      is already registered; the titles past the library's 32, and the damaged ones past 32; a link in
      `/user/app` that leads nowhere; and the titles of an eighth USB drive, whose row has no place beside
      the internal SSD's
- [ ] What a question's folder does not tell apart (2026-12-23; `shell/README.md`, "Delete on every storage"): on FAT and
      exFAT, a folder replaced at the same path of the same mount; and a block by block clone in the SSD's place. A drive
      swapped before the question opens is told apart since 2026-12-23 (each title's place is kept with its name)
- [ ] Before the program lines of `titles.conf` are removed (the review of the launcher's delete, 2026-12-23): with
      none of them and a single title whose folder is replaced by one with `eboot.bin` and no `param.json`, the library's
      empty read is rejected (`launcher.c`, `library_adopt`): the old title stays, its delete is always
      refused and the atlas is rebuilt at every scan. The image cannot reach it while it ships Triangle and Cube there
- [ ] No check fails when the second look at a title's place is removed, in `lib_scan` (`library.h`) or in `dmg_one`
      (`damaged.h`) (the same review)
- [x] A library re-read with a title open behind Home (2026-12-23): the open title is found again by its folder and
      its index and pointer follow it (`launcher/title_follow.h`, `library_adopt`; `slow_drive_test`, "follow", with a control)
- [x] A delete's progress on the title's page, the Library cover and Storage's list, and Cancel while a delete
      waits for its drive (2026-12-23; on `main` at the 2026-12-23 commit; `shell/README.md`, "A delete's
      progress"). PC tests only: the board by hand is in "First board use of this batch" below
- [ ] **A drive that does not answer** (the board, 2026-12-23: a delete, then the launcher frozen for minutes).
      Done on the PC, on `main` at the 2026-12-23 commit: no file call that can reach a drive runs on the menu thread, the "Not answering" state, a stuck
      helper, restart and power off within a bounded time (`shell/docs/slow-drives.md`). Left:
      - the board: a drive that really stops, its pull, a restart and a power off meanwhile; none of it ran there
      - the author's look at the new words (`copy_store_test --png`, `copy_draw_test --png`: `*-silent`) and
        DESIGN.md "Storage" and "Launch screen" (its bar moves while the drive is waited for; "Waiting for USB
        drive 1" after an answer), which are the UI track's
      - QEMU judgements 17, 18 and 27 on a new image (27's cases passed on 2026-12-23 with this init, `ext1-write` and
        busybox laid over an older image)
      - `reboot`, `poweroff` and `ariel-update --reboot` over SSH call busybox's `sync` first, which waits for a stuck drive
      - a folder that two roots share (`/mnt/usb1` and `/mnt/usb1/homebrew`) is watched for the last one only
        (`reg_watch_add`), so a new title in `homebrew/` may wait for the 15 s scan (older than this work)
      - a delete paused under a title kept open behind Home still holds the library's reads back (`launcher.c`,
        `copy_keeps_library`): a drive plugged in then shows its games only when that title closes
      - a delete that waits for the internal SSD's readers (`COPY_HOLD_SSD`) has no waiting view (`launcher.c`,
        `copy_show`): the moving bar, "Counting the files" and no Cancel, though nothing has started
      - an answer cancelled while its drive sleeps keeps the only look (`g_alook`) for what is left of the 15 s: a
        delete then confirmed on another drive waits for the first one (`copy_wait_cancel`; review of the 2026-12-23 commit)
      - with a long name the banner cuts "<title> was not deleted: USB drive 1 is not answering" before the reason
      - `slow_drive_test` measures its turns by wall time and can fail on a loaded PC (`flap`; every slow turn used
        under 1 ms of CPU): record the CPU time beside it, to tell a stalled machine from a blocked call
- [ ] **An app under `/data/homebrew` can only be deleted, and the menu still offers Move** (the board,
      2026-12-24: two moves refused, "The copy stopped: outside"). The words are fixed (`copy_move_fail_text`). Left,
      after 0.1.0: let `ariel_copy` copy and move it (a move deletes its source: its own tests and review), or do not
      offer what is refused (the menu is the UI track's).
- [ ] **First board use of this batch** (2026-12-23): the register-default tables and the initial context ran on the
      board at the 2026-12-22 commit (titles A, B, C, D, F, H; the author approved title A's and title F's pictures); the
      clean-room shader helpers (2026-12-22, `system/libs/agc_shader.c`) and the delete with a real drive and the
      real internal SSD have passed PC tests only. The author checks them by hand on the new image.
