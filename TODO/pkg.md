# TODO: the package track (installing PKG / FPKG)

Part of [TODO](../TODO.md). Track `pkg`, decided 2026-12-15 (the author), **opened 2026-12-28**
(`D:\BC-250\Project Ariel-pkg`, branch `track/pkg`). The proposal: `sdk/PROPOSAL-pkg-install.md`
(every point decided on 2026-12-28). The plan, the facts observed on title P's package and each task's "done when":
`research/pkg-install.md`. Running a PS4 title is a later stage, outside this track (same file,
section 5).

**The author, 2026-12-29:** the priority is the package (`.pkg`), not the exFAT image. The track lands on `main`
only when everything is ready for the UI track to start on the screens. Order now: P3, P4b, then the Installation
Location setting and the Package Installer's state for both formats; the landing comes after them.

- [x] **Analysis and plan** (2026-12-15): title P's PS4 package read (header, 28 entries,
      metadata in clear, PFS image encrypted); plan P0-P7 written (`research/pkg-install.md`).
- [x] **P0** (2026-12-28): open the track (worktree `D:\BC-250\Project Ariel-pkg`, branch `track/pkg`, hand-off
      `next_prompt-pkg.md`, a row in `docs/WORKFLOW/parallel-tracks.md` "Parallel tracks").
- [~] **P1**: research the package and PFS formats with cited sources and their licences (PS4,
      then PS5). The part P2 uses: 2026-12-28. Open: FPKG key entries, PFS inodes, PFSC.
- [x] **P2** (2026-12-28, reviewed at `b863d3f`): the package reader on the PC, `tools/pkg/pkgread.py`, with its test and controls.
- [x] **P3** (2026-12-29, reviewed): the encrypted image of a community package opened with no Sony key
      (`system/libs/pkg_image.c`, `tools/pkg/README.md`; the format: `research/pkg-image-format.md`).
- [~] **P4**: P4a, an exFAT image copied whole and mounted (P4a-1, the mount program `image-mount`: done,
      2026-12-28; P4a-2, PID 1's shutdown unmounts it: done, 2026-12-28; P4a-3, `ariel_copy install`, the library and the title's start and end: done, 2026-12-28; next: the Installation Location setting and the Package Installer's state for the UI track; open: a real title on the board); P4b, the PFS file system of a package, read in place:
      the Kraken decoder (`system/libs/kraken.c`, reviewed) and the game's files (`system/libs/pkg_files.c`) done 2026-12-29;
      a real PS5 game package reads whole and mounts on the PC; the mount (`system/pkg_mount.c`, FUSE) done, its review fixed (`1d04158`);
      P4c, `ariel_copy install` of a `.pkg` (`system/pkg_check.c`): done, reviewed at `1cf8923`, its findings fixed after; the package list's logic (`shell/launcher/pkg_list.h`), the queue and the Installation Location: done, reviewed, wired in the launcher; next: the review of the wiring, a test image with FUSE on the board.
      A hostile 2 MB package can cost 5 s of CPU before it is refused (`pkg_files.c`, WORK): bounded, accepted for now.
- [x] **P5** (2026-12-28): `sdk/PROPOSAL-pkg-install.md`, every point decided by the author.
- [ ] **Patches of a title kept as a package:** `launcher/title_tune.h` knows a title by the files of its folder, and a package's are inside it: read from the code (not
      run), such a title starts with no Patches rows. To decide: look at them while it is mounted, or when it is installed.
- **Nothing new enters this version** (the author, 2026-12-29): add-ons, updates and the Patches of a packaged title come after it lands. Of a review, what loses data, hangs or misleads is fixed; the rest is recorded.
- [x] **Two readable PS4 packages refused** (title Q, told by the PS4 compatibility track): corrected 2026-12-30, let into this version by the author. The container type may have bit `0x40000000`
      (LibOrbisPkg: INTERNAL), and a block's last row may take the under 16 bytes left. On the PC the base is now `ready`, and the update is told as an update.
      Review PASS at `a378bd2`. Left, all low: `in_clear()` (`system/pkg_check.c`) wants type 1 alone, so one with the bit that does not open is listed with no name nor icon; `pkgread.py` still says
      `unknown-format`; the outer image's rows (`pkg_image.c`) keep the strict rule; no test sees type `0x80000001` let through, nor a last row shorter than its name (the code refuses both).
- [x] **Landed on `main`, 2026-12-30**, with the UI track's Home menu and Package Installer page (the author: as soon as possible). The checks at `9b5f412`: the launcher's all passed; the system's forced run
      had 101 of 102 groups, `ksync` failing in a control alone (`wait mutation 1`, a race found by chance; the product's test 0 wrong); the same control was missed in 2 of the 5 runs of the group that day (the forced run and one of
      three repetitions); the closing run, the other groups from the cache, had 0 failed. This branch does
      not touch `ksync`'s files or recipe. Open, on a track of its own: a control that does not depend on chance.
- [x] **Before landing** (kept as a record): `slow_drive_test` fails on a busy PC, on `main` as here (2026-12-29: 4 of 4 on each under the same load, 6 of 6 passed here with it quieter): run the
      full check with the PC free. One failure of `copy_test.sh` section 12 ("the first line, the total and the states of a copy") was seen now and then: the test's own random image, fixed in `fd3f5aa`.
      **The wiring** (`shell/launcher/pkg_wire.h`): written 2026-12-29, review PASS at `4e3f0ad`, its two rare cases fixed after; no page calls it yet (the UI track; its calls: the contract, section 9). Open in it:
      - no text for a cancel
        that cannot be, nor for a setting that could not be written;
      - an install on the internal SSD keeps the launcher off it from its beginning to its end (`ext1-write` takes it off at both): no new title is seen meanwhile, on any storage, and a title kept there does not start. To shorten it, the
        guard would have to be let go in the middle and taken again before the end (not studied);
      - Storage's row of a drive that stops answering under a package's run says "Not answering", without "Busy";
      - a system update can be installed while `ariel_copy` runs (true of a copy before this too): only a new job waits for it;
      - a disk image swapped between its mount and the opening of its copy is not seen (an install's `--is`, 2026-12-30: compared as it is opened, and again once mounted);
      - no test of the repository sees the calls inside `launcher.c` (nine of the review's mutations passed unseen), nor, in `pkg_wire.h`, `mounted` and `silent` in `pkg_wire_to_ssd`, the location's job
        told to end and `copy_paused` in `pkg_wire_silent`; nor, in `pkg_list.h`, `tried` cleared in `pkg_list_show` and a lost count. The review ran the launcher's real loop by hand, on a PC;
      - not run: the launcher's loop with a screen, the board.
      The queue (`shell/launcher/pkg_queue.h`): written 2026-12-29, reviewed. Copy and move to a drive swapped
      in its slot have no identity check yet (`ariel_copy --to` is for install only; a small change). Open in it: `no-space` of console storage, when another location was chosen, names the wrong storage.
      Deleting a package's file (`ariel_copy delete-package`, `pkg_queue_delete`): written 2026-12-29, reviewed. Open in it: never run on a real FAT or exFAT drive (their inode numbers, times and the remount back to read only); a run that is killed leaves its drive
      writable until the next write anywhere or the console's end, as a title's delete killed before its rename does; a drive not closed after it is `done`, told in the log alone, as for an install.
      The queue's second review: PASS at `c354b1a`; two low points left: an install whose last folder `fsync` fails is told `done` where `maybe` would be honest; a move
      without `--to` relies on `usb-write end` alone to see a swapped drive before its source goes. The test image's boot test: 398 passed, 1 not reached in its 120 s on a busy PC (`twob`), to run again.
      The deletion's review: PASS at `5aa3f29` (real FAT32, 13 deletions, ro again after each), its findings fixed after. exFAT passed on the board on 2026-12-30 (was: no driver on the PC: on the board, list, drop the caches,
      delete, look that the drive is read-only and clean), the `fsync` before `state closing` being made, and the real `BLKROGET` answer in `copy_test.sh`.
      Accepted in the queue: for about a second after an install on the SSD ends its free space is the old one, so a package that no longer fits can be taken and end in `no-space` at its turn (`ariel_copy` looks again).
      An install on the internal SSD keeps the launcher off it to its end (`ssd_guard.h`: a file open there at `ext1-write end` blocks the SSD until a restart): meanwhile no title there starts and no library folder is read again.
      The Installation Location (`shell/launcher/pkg_place.h`): written 2026-12-29, reviewed three times (PASS at `fca6cc4`), no path left to a wrong drive. Accepted in it, all low: two drives
      with one serial stay "not chosen" until the person chooses again or the launcher starts again, even with one of them taken out; an SSD first read while `ariel_copy` works on it may have the wrong
      identity until that run ends; an SSD really lost during a run shows as there until the run ends;
      the SSD's free space does not move during a run (the queue counts the running job whole there for that, `pkg_queue_needed`); a FAT drive first read in the instant a write begins (the mark written, the mount not
      yet read-write) shows read-only until that write is over, or until the next one when it was shorter than a second (the kernel's order not checked).
      Accepted in the list for now (review of `7d644cf`, all low): an icon that fails at the first look is not tried again; a `param.json` that cannot be read gives `not-a-title`, not `io`;
      a drive failing midway through its folder shows only the files that were read; a look under way when another job finds the drive silent becomes `io 0` until the page opens again.
- [x] **A drive pulled during an install** ended `io 5 read app.pkg` on the board (2026-12-30): now `source-gone`, once its device is seen gone (`pulled`, `shell/ariel_copy.c`).
      Not run on the board, and not to be repeated there: only the text changed (the author, 2026-12-30). A copy or a move of a title keeps the old look; an image whose mount fails as the drive goes still says what `image-mount` said.
      Review PASS at `a31dc4c`. Left, all low: a pull during the first look can still say `damaged` (a `sce_sys` read, `pkg_check.c`) or `not-a-title` (`param.json`); a real read error is told up to 2 s later.
- [~] **The UI contract**: `sdk/CONTRACT-package-installer.md`, a draft; the author reads it, answers its section 10, then it goes to the UI track.
- [ ] **Add-ons** (before updates, the author, 2026-12-29): a `.pkg` add-on installed and tied to its title by title id, an exFAT
      title included, and reported to it. Six add-ons in hand hold no game file: they only grant access. The libraries that
      answer (libSceAppContent, libSceNpEntitlementAccess) are claimed first (`tools/claims.py`).
- [ ] **Updates**: whole files over the base; a changed-blocks update (`\x7FLIH`) fits only the exact base package, never an exFAT title.
- [~] **P6**: the reader alone ran on the board on 2026-12-29 (eleven packages open, two read whole: `docs/BOARD-FACTS/sound-titles-image.md`);
      the mount needs an image with FUSE. Then: install on the board (homebrew packages made for the test: a PS5 one that starts, a PS4 one
      listed as "cannot run yet").
- [ ] **Later stage, not this track**: running PS4 titles (gfx1013 backwards compatibility modes
      to research; `research/pkg-install.md` section 5).
