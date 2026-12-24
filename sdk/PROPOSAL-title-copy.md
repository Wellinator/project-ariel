# Proposal: copying titles between console storage and a USB drive (2026-11-19)

Status: **approved 2026-11-19** (the author: "Vamos abordar esse padrão, ele é simples e objetivo": 1A, 2A, 3A, 4 and 5 as recommended, the order of point 6). Step 2 (the UI's prototype, `DESIGN.md` "Storage") done 2026-11-19, approved by the author. **Step 1a done 2026-11-22** (CPU): `shell/ariel_copy` with the line protocol, version 1 (`shell/README.md`, "`ariel_copy`"), `copy_test.sh` 32 checks and 3 controls; Delete is one of its modes (confirmed by the author 2026-11-22, `docs/DECISIONS.md`). **Step 1b done 2026-12-01** (review PASS): `usr/lib/arielos/usb-write` (`sdk/PROPOSAL-usb-sftp.md`, Amendment 1, U1A and U2A), QEMU judgement 18 (`os/README/storage/usb.md`, "Writing to a drive"). The UI's step 3 done 2026-12-01 (`shell/README.md`, "The title copy in the launcher"). Step 4 (the board) started 2026-12-02: copy to console storage passed, the other cases not run (Amendment 1, "What the board showed"). **Amendment 1 (the copy's speed, measured on the pendrive and the SSD) and Amendment 2 (the SSD as the installation location) proposed 2026-12-03.** Asked by the
author on 2026-11-19 ("a very important feature for the users"): since `sdk/PROPOSAL-usb-sftp.md`
(approved 2026-11-19) titles play from a USB drive in place, but there is no way to copy a title
onto the console's own storage, or back onto a drive. That proposal left the copy (its option 1C)
and the drive's write helper (its 2A, `usb-write`) to "the file manager". This is that proposal.
It spans both tracks: the UI track draws, `main` owns the copy, the mounts and the image
(memory "UI track owns design": `main` ships state, rules and API; the UI lays them out).

## Why

- A title on a drive dies when the drive is pulled, and the drive must stay plugged in to play.
- The system disk's data partition is ext4, which Windows cannot write
  (`os/README/board.md`, "Booting the board"), so a user with only a PC and a drive cannot put a title
  on console storage at all today; SFTP needs a PC program and the SSH key.
- A full console storage has no way out but SSH.

## Facts (read 2026-11-19)

| Fact | Source |
|---|---|
| **A PS5 has no file browser.** Moving and copying are actions on a title: in the **Game Library**, highlight the title, press Options, **Move Games and Apps** > **Move** (console to USB extended storage); back: Game Library > **Installed** tab, Options > **Copy** (USB to console) | `playstation.com/en-us/support/hardware/ps5-extended-storage/`, read 2026-11-19 (level 4) |
| Deleting and removing a drive live in Settings: **Settings > Storage > USB Extended Storage > Games and Apps** (Delete Content tab); **Settings > Storage > USB Extended Storage > Safely Remove from PS5**; formatting is also there (Format as USB Extended Storage, Format as exFAT) | same page |
| PS5 games cannot be played from USB extended storage (copied back first); PS4 games can | same page |
| The page says nothing about save data on a move or copy, nor whether a copy runs while a game is played | same page: a gap |
| Ariel's drives are mounted **read only** at `/mnt/usb0..7`; a write needs `usb-write <N> begin` / `end` (remount rw, then sync and remount ro; written 2026-12-01, `sdk/PROPOSAL-usb-sftp.md` Amendment 1); **NTFS is never written** | `sdk/PROPOSAL-usb-sftp.md` 2A; `os/README/storage/usb.md`, "Games on a USB drive" |
| A title on a drive is the link `/user/app/<titleId>` -> its folder; before each scan a link under a scan root whose target lost `eboot.bin` is dropped; **a real folder in `/user/app` keeps its name over a drive's title of the same id** | `shell/launcher/register.h` (the 26 roots, `reg_prune`); `sdk/PROPOSAL-usb-sftp.md` 3A |
| The library and the scanner skip names starting with `.` | `shell/launcher/library.h:312, 368`; `shell/launcher/register.h:341, 393` |
| `/user`, `/system_data` and `/data` are three binds of the same ext4 partition; `rename(2)` across two mount points fails with `EXDEV` even on one file system, so a staging folder must sit under `/user` | `os/README/storage/games-and-live-disk.md`, "Where your games go"; `rename(2)` (EXDEV) |
| A title's saves are at `/user/home/<user>/savedata_prospero/<title id>/`, apart from the title folder; `/data`, `/download0`, `/temp0` are on the system disk too | `sdk/PROPOSAL-storage-layout.md` 4A, 5A |
| The launcher already sizes a title folder like `du -s` on a thread (`dirsize_start` / `dirsize_poll`) and reads `statvfs` of the titles' folder for Settings, System | `shell/launcher/dirsize.h`; `shell/launcher/settings.h:12, 226` |
| The title page already has an Options action (a menu: Reset play time, Resolution, Frame rate cap, illustrative) | `shell/design/home.html` (`OPTS`) |
| FAT32 cannot hold a file of 4 GiB or more | the FAT32 format; **the kernel line (`s_maxbytes` in `fs/fat/inode.c`) not read in this session**: `main` cites it |

Not found in any source read: the PS5's progress UI for a copy, whether it copies during play,
what it does on a name clash, and whether it verifies the copy.

## Options

### 1. The model

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The PS5's flow.** Copy and move are a title's actions in its **Options** (title page in the Library): "Copy to console storage" for a title on a drive, "Move to USB drive" and "Delete" for one on console storage. **Settings > Storage** shows each storage (console, each drive) with free space and its titles by size, with Delete | The console's own places and verbs (level 4); no new screen grammar (Options menu, Settings rows); the library already knows where each title lives | A dump the scanner does not find (deeper than the roots) cannot be reached: the user moves it on the PC |
| B | A generic directory browser (two panes, folders, copy any file) | Reaches anything | Not the PS5 (a deviation to record); a new grammar; exposes the system tree; far more to build and test |
| C | A + a browser only for loose folders on a drive | Finds a dump in an odd place | The scanner already reads the drive's top level, `homebrew/` and `etaHEN/games/` (the scene's places); the rest is a PC's job |

### 2. Who copies (the contract with `main`)

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **A system helper of `main`, `ariel-copy`**, a separate program the launcher starts (one at a time). Arguments: the source folder, the target storage. It prints progress lines on a pipe (`bytes done / total`, the file), ends with a status (`ok`, `no-space`, `source-gone`, `too-large-for-fat32`, `exists`, `cancelled`, `io <errno>`). It does the space check (`statvfs` against the source's `du` size), copies into a staging folder, syncs, compares every file's size, then swaps it in (below). For a drive it brackets the copy with `usb-write <N> begin` / `end` | Testable from SSH and in QEMU without a GPU, as `usb-mount` is; a crash of either side does not take the other; pause and cancel are signals (`SIGSTOP` / `SIGCONT` / `SIGTERM`); the remount needs root, which the helper has | One more program and a small line protocol |
| B | A thread in the launcher (as `dirsize.h`) | Nothing new to ship | The launcher's code then remounts drives and deletes folders; a launcher crash leaves a drive read-write; not testable without the launcher |

### 3. While a title runs

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The copy pauses while a title runs** (`SIGSTOP` when the title starts, `SIGCONT` when it ends) and the Home menu's Storage line says "Paused while playing" | A running title never shares the disk or the drive's bandwidth with tens of GB of copy (the rule "a title cannot lose I/O") | A copy started just before playing waits for the session |
| B | Runs on at the idle I/O class | Finishes sooner | Idle class only exists under the BFQ scheduler; the image's scheduler is not checked; a title loading from the same drive would compete anyway |
| C | Refuses to start a title during a copy | Simplest | Blocks the console for minutes |

### 4. What is copied, and where

- **The title folder only** (the unpacked `app0` tree, `param.json`'s `titleId` as its name).
  Saves, `/data`, `/download0`, `/temp0` stay on the system disk, where they already are: a title
  copied in or moved out keeps its saves.
- **Drive to console:** staging in `/user/app/.copy-<titleId>/` (skipped by the scanner, same
  mount, so the swap is a `rename`). The swap: remove the link `/user/app/<titleId>`, rename the
  staging folder onto its name (a real folder now wins, the existing rule). The source on the
  drive is kept (read only anyway: the PS5's "Copy").
- **Console to drive ("Move"):** staging at `<drive>/.copy-<titleId>/`, renamed to
  **`<drive>/<titleId>/`** (the drive's top level: what the user sees on the PC; `homebrew/` is
  the other choice), sync, `usb-write end`, then the console folder is deleted. The scanner links
  the drive's copy at its next pass. NTFS drives are not offered (never written); FAT32 drives
  are refused before starting when a file is 4 GiB or more.
- **A clash** (the target name exists): refused with "already on <storage>", nothing replaced.
  The user deletes one first. (No source for the PS5's behaviour.)
- **Failure or cancel:** the staging folder is deleted, the source untouched, the drive remounted
  read only. A drive pulled mid-copy: the copy ends with `source-gone` (or `io`), the same cleanup.
  A power loss: the next start of `ariel-copy` (or the launcher's start) removes leftover
  `.copy-*` folders in `/user/app` and on each drive it is allowed to write.
- **Verification:** each file's size after `fsync`. A checksum (reading everything twice) is not
  recommended: no source says the PS5 does it, and it doubles the time. (Amendment 1, C2A,
  2026-12-03: the size is now read right after the file is written, with no `fsync` of its own;
  the flush is a `syncfs` each 64 MiB and at the end.)

### 5. The screens (the UI track's, after `main`'s contract)

- **Title page > Options** (Library): the first rows become the storage actions that apply,
  above the existing ones: "Copy to console storage" (title on a drive), "Move to USB drive" and
  "Delete" (title on console storage). Each asks first, in the grammar of "Close title":
  the sizes ("38.2 GB · 112 GB free on console storage") and Keep focused, so a blind press
  copies nothing. A drive that cannot take it is named with why (NTFS: read only; FAT32: a file
  over 4 GB; not enough space).
- **Progress:** the title page shows the message dialog's `.fbar` line (D2) in place of the
  action row while that title copies, with the rate and "Cancel"; the Library cover gets the
  same thin bar under it. One copy at a time: the others' copy actions say "Waiting for <title>".
  The end: a toast ("<title> copied to console storage"), or the reason it stopped.
- **Settings > Storage**, a category after System's place on the rail (the PS5's own place for
  storage): one row per storage, "Console storage" and "USB drive 1 · exFAT", the value its free
  space ("112 GB free"); the panel draws the used share as one bar and the facts (total, file
  system, "Read only" for NTFS). Confirm opens that storage's titles as rows with their size, the
  largest first, each with Delete (asks first); a title copying shows its progress there too.
  **No "Safely Remove":** a drive is read only except during a move, so it can be pulled at any
  time; during a move its row says "Writing, do not remove" (a deviation from the PS5's row, which
  exists because its drives are mounted read-write).

## Not handled yet: one title on two drives (the author, 2026-11-19)

One copy of a title is used: the first one registered (a console folder before any drive's). A
second copy of the same title on another drive is ignored by the scanner (`shell/launcher/register.h`,
"another app's registration") and not listed, in the Library nor in Settings > Storage, so the
console cannot delete it: the user removes it on the PC. Listing duplicates with their origin was
discussed and deferred ("manteremos 1 cópia apenas. Futuramente melhoraremos isso"): listing them
in the Library would be a deviation from the PS5 (one install per title) and would change the
`/user/app/<titleId>` contract with `main`. The copy a "Copy to console storage" leaves on the drive
(read only) is not a duplicate in this sense: the console registers its own folder and lists the
drive's copy under that drive.

## What does not change

- Playing from a drive in place (`sdk/PROPOSAL-usb-sftp.md` 1A) and its rules.
- Saves and title data: never copied, never moved.
- SSH and SFTP.

## Deviation to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

No "Safely Remove": drives are read only outside a move. The copy pauses during play (the PS5's
behaviour not read). The moved title on a drive is the plain `app0` tree, not the PS5's encrypted
extended-storage format.

## Steps and checks

1. **`main`**: `usb-write` (the amendment to `PROPOSAL-usb-sftp.md` 2A) and `ariel-copy` with the
   line protocol. CPU test on a fake tree: copy, the swap over a link, a clash refused, no space
   refused, a cancel leaves no staging, a leftover `.copy-*` swept. Controls: a copy that skips
   `fsync` and the size check is seen (a truncated file planted); the swap without removing the
   link is seen (`EEXIST`/`ENOTDIR`). QEMU: an exFAT and a FAT32 drive hot-added, a move out and a
   copy back, the drive read only again after; a FAT32 drive with a 4 GiB file refused; an NTFS
   drive never remounted read-write; a hot-remove mid-copy leaves no staging.
2. **UI, the design:** the prototype (`shell/design/home.html`): Options' storage rows, the ask,
   the progress line, the toast, Settings > Storage; `DESIGN.md` "Storage". Shown to the author
   before the commit.
3. **UI, the launcher:** Settings > Storage first (reads only: `statvfs`, the library's titles,
   their `dirsize`), CPU reference against the prototype measured in Edge, with a control; then
   the Options rows and the progress, driving `ariel-copy` through its pipe (a fake helper in the
   CPU test that prints a scripted run, and a control).
4. **The board**, the author: a real exFAT drive, a copy in, a move out, a pull mid-copy.

## To decide

1. **1A**: the PS5's flow (Options on a title + Settings > Storage), no directory browser?
2. **2A**: `main` ships `ariel-copy` (a separate helper with a line protocol) and `usb-write`;
   the launcher only starts it and draws?
3. **3A**: the copy pauses while a title runs?
4. **4**: the title folder only; drive titles copied to `/user/app/<titleId>/` (replacing the
   link), console titles moved to the drive's top level `<titleId>/`; a clash refused; size check
   without a checksum?
5. **5**: no "Safely Remove" row; Settings > Storage after System on the rail?
6. The order: `main`'s step 1 first (the request goes in its hand-off by the author or by merge),
   the UI's design (step 2) can start at the same time.

## Amendment 1 (2026-12-03): the copy's speed (one `fsync` per file)

Status: **approved 2026-12-03** (the author, "Prossiga com as recomendações": C1A and C2A); **S2 done on the CPU and in QEMU 2026-12-07** (`copy_test` 66 checks, 10 controls; the whole image test 204 PASS, 0 failures, judgement 17 on the test key `sync-every=` and a guest fsync for the `notreelog` control; pending the review); measured on the board the same day (S1
below, done). Asked by the author on 2026-12-03 ("inicie a proposta para melhorar o tempo de
cópia"; then "vamos gastar tempo e esforço no que é importante e comprovado").

### What the board showed (step 4, 2026-12-02, batch `board/2026-12-02`, image of the 2026-12-02 commit)

Copy to console storage passed (the only case the author ran; pulling the drive mid-copy, the move
out, Delete and a title started during a copy were not run): a title of 1 104 719 782 bytes in
22 323 files (1720 folders), from the author's exFAT hard disk (`/mnt/usb0`) to `/user/app`,
ended `ok` in about 1000 s, 1.1 MB/s. `usb0` was read only after it.

### S1, the measurement (board, 2026-12-03, image of the 2026-12-02 commit, Linux 6.18.62)

**Method.** A test program (`copybench`, not shipped; source, plans and the raw log in
`private/bench-copy-2026-12-03/`) runs `copy_file`'s loop from `shell/ariel_copy.c:385-432`
unchanged (1 MiB reads and writes, `O_EXCL` create, `fstat` size check per file, `nftw`
`FTW_PHYS`, the sizing walk first, one final `syncfs`), with the flush policy as a parameter and
every system call timed with `CLOCK_MONOTONIC`. Source: the same title on the same hard disk
(`/mnt/usb0/...`, exFAT). Target: `/user/.bench` on the system disk, `sdb2`, a SanDisk Cruzer
Blade USB flash drive, ext4 `noatime`, scheduler `mq-deadline`. "Cold": page cache dropped
(`drop_caches` 3) before the run; "warm": the source read once just before. The launcher idle,
no title running. Dirty memory (`/proc/meminfo` `Dirty`) sampled before each flush. Each run's
copy deleted and synced before the next.

| Run | Flush policy | Time | Flushes | Dirty at most | Longest single flush |
|---|---|---|---|---|---|
| B (warm) | **today**: `fsync` per file | 1283 s | 22 323 | 248 MB | 107 s |
| F (cold) | **today**: `fsync` per file | 1621 s | 22 323 | (not sampled) | (not sampled) |
| C (warm) | one `syncfs` at the end only | 577 s | 1 | 1151 MB | 574 s |
| J (warm, C repeated last) | one `syncfs` at the end only | 691 s | 1 | 1151 MB | 672 s |
| D (warm) | `syncfs` each 4 MiB, checked between files | 679 s | 160 | 254 MB | 84 s |
| I4 (warm) | `syncfs` each 4 MiB, checked every 1 MiB chunk | 1011 s | 249 | 11 MB | 30 s |
| I16 (warm) | the same, 16 MiB | 934 s | 65 | 28 MB | 54 s |
| I64 (warm) | the same, 64 MiB | 837 s | 17 | 89 MB | 126 s |

| Reference | Value |
|---|---|
| Reading the whole source, cold (the hard disk, exFAT) | 29.8 s plus the sizing walk 10.1 s: **about 40 s**, 37 MB/s |
| The pendrive's sequential write (256 MiB from `/dev/zero`, `dd` then `sync`) | 66.4 s: **4.0 MB/s**, so 1.1 GB cannot take less than **about 270 s** on it |
| Today's runs, where the time goes (B; F) | `fsync` 1241 s of 1283 (**97 %**); 1538 s of 1621 (**95 %**); create 35-37 s; read 0.5 s warm, 35 s cold |

**The same onto the SSD** (2026-12-03, after the pendrive runs): target Bazzite's btrfs volume
(`nvme0n1p3`, the `ariel` folder of its `home`, mounted by `usr/lib/arielos/ext1-write begin`:
`compress=zstd:1,notreelog,space_cache=v2`, `os/README/storage.md`, "Copying a game onto the
SSD"), every run cold, each policy run twice in the order fsync, chunk:64, end, fsync, chunk:64,
end, inside one `begin` / `end` (`end` exit 0: the superblock's flags equal, the view read only
again). The NVMe's own counters (`/sys/block/nvme0n1/stat`, field 7 sectors written, field 16
flushes) read before and after each copy.

| Run (SSD, cold) | Flush policy | Time (copy; + 10 s sizing walk) | Written to the NVMe | Device flushes | Dirty at most | Longest flush |
|---|---|---|---|---|---|---|
| S-F1, S-F2 | **today**: `fsync` per file | 99.9 s, 99.0 s | 12.87 GB, 12.76 GB | 22 323 | 248 MB | 643 ms, 404 ms |
| S-I1, S-I2 | `syncfs` each 64 MiB, checked every 1 MiB chunk | 33.4 s, 33.2 s | 1.02 GB, 1.01 GB | 17 | 82 MB | 315 ms, 312 ms |
| S-E1, S-E2 | one `syncfs` at the end only | 31.6 s, 31.6 s | 1.00 GB, 1.00 GB | 2 | 649 MB | 1.09 s |
| The real `ariel_copy` (today's code) through `ext1-write begin` / `end` | `fsync` per file | **120 s** start to `end ok` | 13.45 GB | 22 325 | | |

On the SSD the source is the limit once the per-file flush goes: reading took 25.7-26.0 s of the
31.6-33.4 s (the hard disk, about 42 MB/s cold). The real `ariel_copy` (120 s, with the sizing
walk and `begin` / `end`) agrees with the test program's 109 s for the same policy.

**What is judged.**

0. **On the SSD the per-file `fsync` costs time and wear.** It is 3.0 times slower (99.4 s against
   33.3 s, the two runs of each within 1 %) and writes **12.6 times more** to Bazzite's SSD
   (about 12.8 GB for a 1.1 GB title against 1.0 GB). The cause is the documented one: with
   `notreelog`, each `fsync` commits a whole btrfs transaction (`fs/btrfs/tree-log.c:7520-7521`,
   cited in `os/README/storage.md`), 22 323 commits of metadata. With a `syncfs` each 64 MiB the
   copy runs at the source's speed (5 % from the end-only flush) and keeps 82 MB pending at most.
1. **The per-file `fsync` is the cost.** It is 95-97 % of today's copy, the reading of the
   source is not (40 s cold for the whole title).
2. **Without it the copy is 1.3 to 2.8 times faster** (today 1283-1621 s; the others 577-1011 s).
3. **Fewer flushes are faster**: 4, 16, 64 MiB and the end only: 1011, 934, 837, 577-691 s.
4. **The longest single flush does not follow the amount pending** on this pendrive: 11 MB
   pending once took 30 s, 89 MB took 126 s, and today's per-file `fsync` already reached 107 s
   (a 250 MB file). A title started mid-copy may wait that long on the system disk under any
   policy; what a policy bounds is how much is pending, not the wait.
5. **Today a copy can leave about 250 MB pending** when it is paused (the largest file is written
   whole before its `fsync`): the "a running title never shares the disk" of 3A was already not
   strict.

**Tolerance.** The same policy run twice differed by 20 % (C 577 s, J 691 s, J run last) and
26 % (B warm 1283 s, F cold 1621 s; cold reading explains about 46 s of the 338 s). So
differences under about 25 % between two runs (D 679 s against I64 837 s) are **not** judged;
today against any policy without the per-file `fsync` (1283-1621 s against 577-1011 s) is. Each
policy was run once (C twice); the order of the runs was not randomised, and a slowing of the
drive over the session (it had no TRIM between runs) is not excluded. The absolute times are
slower than the author's 1000 s on 2026-12-02 with the same code path; the cause is not known.

**Not measured.** Another pendrive; a move to an exFAT or FAT32 drive (its target is the drive, not ext4); budgets above
64 MiB with the in-file check; what a title started mid-copy actually waits.

### Kernel facts (cited with line numbers in S2, Linux 6.18.62)

| Fact | Source |
|---|---|
| On ext4 with a journal, `fsync` writes the file's range and waits for it, then waits for the commit of the transaction holding the inode (a fast commit where enabled), and issues a device cache flush when barriers are on and that commit will not send one itself | `fs/ext4/fsync.c:141-189` (`ext4_sync_file`: `file_write_and_wait_range` 166, `ext4_fsync_journal` 175, `blkdev_issue_flush` 179), `:109-128` (`ext4_fsync_journal`: the barrier test 123-125, `ext4_fc_commit` 127); Linux 6.18.62 (`os/br2-external/configs/arielos_defconfig:9`) |
| `syncfs` syncs the whole file system of its descriptor and returns a write-back error recorded on that file system since the descriptor was opened or since the last `syncfs` on it (per-superblock error tracking) | `fs/sync.c:149-166` (`sync_filesystem` 160, `errseq_check_and_advance(&sb->s_wb_err, &fd_file(f)->f_sb_err)` 163); the sample taken at open: `fs/open.c:914` (`f_sb_err = file_sample_sb_err(f)`). Corrected in S2: the table said "since the caller's file was opened" and "Linux 5.8 and later" (the version not read; dropped) |
| On FAT and exFAT `syncfs` writes the data and metadata but sends **no device cache flush**: neither has a `sync_fs`, so `sync_filesystem` ends in `sync_blockdev`; a directory's `fsync` does send one (both file systems' directory operations use their file `fsync`, which ends in `blkdev_issue_flush`). The old per-file `fsync` therefore flushed a drive's cache, a `syncfs` alone does not | `fs/sync.c:30-71` (`sync_filesystem`, `sync_blockdev` 70); `fs/fat/dir.c:903` and `fs/exfat/dir.c:300` (`.fsync`); `fs/fat/file.c:186-200` (`blkdev_issue_flush` 199), `fs/exfat/file.c:571-588` (587); no `sync_fs` in `fs/fat/inode.c` nor `fs/exfat/super.c` (searched); Linux 6.18.62. Added in S2's review |
| `dirty_background_ratio` 10, `dirty_ratio` 20 on the board (read 2026-12-03, `/proc/sys/vm`), 15.5 GB of RAM: the kernel starts writing on its own only past about 1.5 GB dirty, which is why run C held the whole title in memory | the board, `/proc/sys/vm/*`, `/proc/meminfo` |
| The launcher pauses the copy with `SIGSTOP` (3A); data already written keeps being written back by the kernel while the title runs | `shell/launcher/copy_run.h:22-23, 46-48`; `signal(7)` |
| What the PS5 does (flush policy, verification, its copy rate): no source read | a gap |

### Options

#### C1. When the copy flushes

| | Option | Measured | For | Against |
|---|---|---|---|---|
| **A** (recommended) | **No `fsync` per file; a `syncfs` of the target each 64 MiB written, counted every 1 MiB chunk (so inside a large file too), and the final `syncfs` before the swap** | Pendrive: 837 s against 1283-1621 s (1.5-1.9 times faster), at most 89 MB pending. **SSD: 33 s against 99 s (3.0 times), 1.0 GB written against about 12.8 GB (12.6 times less wear on Bazzite's SSD)**, at most 82 MB pending, longest flush 315 ms | Pending data bounded below today's (89 MB against about 250 MB); 17 flushes instead of 22 323; the largest budget measured | Not the fastest: the end-only flush was faster by an amount near the noise (577-691 s); an error no longer names the file |
| B | The same, 4 MiB, counted between files only | 679 s | Faster than A within the noise | Pending bounded only by the largest file (254 MB here; a 4 GB file would be 4 GB) |
| C | One `syncfs` at the end only | Pendrive 577-691 s (1.9-2.8 times faster); SSD 31.6 s, 649 MB pending | The fastest | The whole title pending (1.15 GB here): a title started mid-copy loads while the kernel writes it out for 10 minutes on this pendrive; a power loss loses it all (the staging folder, swept at the next start) |
| D | Today's per-file `fsync` | Pendrive 1283-1621 s; SSD 99 s and about 12.8 GB written | An error names the file | 95-97 % of the time in flushes on the pendrive; 12.6 times the writes on the SSD |

#### C2. The size check

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Kept per file, without the flush:** `fstat` of the written file against the source's size right after it is written; the write-back's errors come from C1's `syncfs` | The step-1 control (a file one byte short, `short=<rel>`) still sees the defect; no extra pass (the measured runs did it, its cost is in the times above) | The size is the cached inode's; a media error is `syncfs`'s to report (today the size is also the inode's, read after the flush) |
| B | A second pass after the final `syncfs` | Checks after the flush | Walks 22 323 entries again for nothing the inode cache does not already give |

### What does not change

The line protocol (version 1), the staging and the swap, `usb-write` around a drive write, the
pause, the cancel, the sweep. A move to a drive takes the same C1 rule (not measured there),
plus one `fsync` of the staging folder after the final `syncfs`, before the swap and `usb-write
end`: FAT's and exFAT's `syncfs` sends no device cache flush (Kernel facts), so without it a move
could delete its source before the drive holds the data (added in S2's review, 2026-12-03). The
UI may show the bytes copied instead of 0 % (the protocol already carries them; the UI track's
call).

### Steps and checks

1. **S1, the measurement: done 2026-12-03** (above).
2. **S2, the change (CPU):** `copy_file` without `fsync`; the 64 MiB budget counted per chunk;
   the final `syncfs` kept. `copy_test.sh` keeps its checks and controls, plus: a control that a
   copy with no flush at all is seen (the number of `syncfs` calls printed under a test flag:
   `ceil(bytes / 64 MiB)` + 1 expected), and a `syncfs` error injected (`ctl`) ends `io`. The
   kernel lines above cited with numbers. QEMU judgement 18 rerun (copy and move).
   **CPU part done 2026-12-03, QEMU 2026-12-07 (204 PASS, 0 failures), pending the review** (with Amendment 2's step 2b; `shell/README.md`,
   "`ariel_copy`"): the count is `floor(bytes / 64 MiB)` + 1 (the final), not `ceil` + 1 (the
   budget resets at each `syncfs`; equal to `ceil` when the bytes are not a multiple); the QEMU
   judgement 18 rerun done 2026-12-07 in the whole image test (204 PASS, 0 failures).
3. **S3, the board with the author:** the same title as step 4's first case through the
   launcher, its time against today's (the gain judged only if beyond the 25 % noise above); then
   a title started mid-copy (the pause): its time to first flip against a start with no copy.

### Decided (2026-12-03)

1. **C1A**: no per-file `fsync`; a `syncfs` each 64 MiB, counted inside files too; the final one
   kept.
2. **C2A**: the size check kept per file, from the inode.

## Amendment 2 (2026-12-03): the SSD as the games' storage (the PS5's installation location)

Status: **approved 2026-12-03** (the author, "Prossiga com as recomendações": A; step 2 too, "se o [title E] já tiver sido copiado para o SSD, pode apagar do pendriver"). Step 2 done the same day (below). Asked by the author on 2026-12-03 ("O que
fazer para usar o SSD como memória principal?"), after learning that "Copy to console storage"
writes to the system pendrive; approach A of that answer approved ("Prossiga com os passos da
abordagem A"): this amendment is its step 3.

### Facts

| Fact | Source |
|---|---|
| "Console storage" is `/user/app` (this proposal, 4), on `/dev/sdb2`, the system pendrive's `ARIEL-DATA` partition (`/user`, `/data`, `/system_data` are binds of it); the system itself runs from RAM (`rootfs`) | the board's `/proc/mounts`, 2026-12-03; `os/README/storage/games-and-live-disk.md`, "Where your games go" |
| Step 4's first case (2026-12-02) therefore copied from the hard disk to the pendrive (about 1000 s); the same title onto the SSD took 120 s with today's code, 33 s with Amendment 1's C1A | Amendment 1, S1 |
| The SSD is mounted at `/mnt/ext1` (the PS5's M.2 path), read only, writable only during a copy (`ext1-write`); `ariel_copy` already copies, moves and deletes there (target `ext1`); the launcher already lists its titles | `sdk/PROPOSAL-nvme-games.md` (approved 2026-11-25, Amendments 1-2); `shell/ariel_copy.c:5-6, 99-100`; `shell/launcher/register.h:17-20` |
| Done on the board 2026-12-03 (the author's authorisation): `ext1-write begin` made the `ariel` folder (owner 1000:1000, Bazzite's user), the title copied with `ariel_copy copy ... ext1` (`end ok 1104719782 22323`), `end` exit 0 (superblock flags equal), `/mnt/ext1/<title id>` listed read only. The superblock read before: magic right, `log_root` 0, `compat_ro_flags` 0x0b (free space tree, valid, block group tree), `incompat_flags` 0x371 | the board, `/run/ariel/init.log` and the commands' output (`private/bench-copy-2026-12-03/`) |
| btrfs prints `state E` on the read-only mounts: any `rescue=` option sets `fs_error = -EROFS` ("no transaction is allowed"); not the superblock's error flag (the read-write mount prints no `E`) | `fs/btrfs/disk-io.c:3426-3432`; `fs/btrfs/messages.c:38-41` (6.18.62) |
| A title in `/user/app` as a real folder keeps its id over a drive's or the SSD's copy (so today the pendrive's copy of title E is the one listed: `[register] ... /user/app/<title id> is a folder (a dump); not registered`) | this proposal, Facts; the board's `launcher.log` |
| **The PS5:** "You can download games from PlayStation™Store to your M.2 SSD. Go to the home screen and select Settings > Storage > Installation Location"; moving: Game Library, Options, **Move Games and Apps** (tab "Movable to M.2 SSD Storage" when a USB drive is also in use); "PS5 games are playable on M.2 SSD storage"; storage of the SSD: Settings > Storage > **M.2 SSD Storage**. The page does not name the setting's choices, its default, nor where saves go | `playstation.com/en-us/support/hardware/ps5-install-m2-ssd/`, read 2026-12-03 (level 4) |

### Options

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The PS5's model: an installation location.** Settings > Storage gains "Installation Location", "Console storage" or "M.2 SSD storage", **M.2 SSD storage when the board has one mounted** (the default chosen here: no source for the PS5's). "Copy to console" becomes "Copy" to the installation location; a title on either can be moved to the other (Options > Move Games and Apps); Settings > Storage lists "M.2 SSD Storage" beside console storage and the USB drives. Saves, `/data` and settings stay on console storage (small writes) | The PS5's own setting and words (level 4); the SSD is the PS5's playable M.2 storage; 30 times faster than the pendrive for the same title (33 s against about 1000 s); nothing new in `main` (`ariel_copy` takes `ext1`, its `move` works between the two) | One more setting; a title on both stores is listed once, the console's copy winning (the rule kept) |
| B | The SSD replaces console storage for games (no setting) | Simplest for the user | Not the PS5's model; a board without the SSD needs a second path anyway |
| C | Today's: console storage (the pendrive) by default, the SSD an extra target | Nothing to change | About 1000 s per 1.1 GB on this pendrive |

### Who does what

- **`main`**: nothing in `ariel_copy` (the target names exist). Amendment 1's C1A, if approved, makes
  the SSD's copies 3 times faster and 12.6 times lighter on its writes. Docs: `os/README/storage.md`.
- **The UI track**: the Installation Location row and its stored choice, the copy's target taken
  from it, Move between console storage and the SSD, the M.2 row in Settings > Storage; `DESIGN.md`
  "Storage". Shown to the author before its commit.

### Deviation to record

The SSD is the PS5's M.2 expansion storage, not its internal storage; ArielOS's own data (saves,
settings) stays on the pendrive until ArielOS is installed on the SSD (`sdk/PROPOSAL-nvme-games.md`,
"Deviation", a later feature).

### Steps

1. Done 2026-12-03: the `ariel` folder and the first title on the SSD (Facts).
2. **Done 2026-12-03**: the SSD's and the pendrive's copies compared first (22 323 files,
   1 104 719 782 bytes, the same md5 over every file's md5 in both); `ariel_copy delete
   /user/app/<title id>` `end ok` in 2.5 s (the pendrive's data partition back to 1 % used). **Found
   then:** the launcher registered the **hard disk's** copy, not the SSD's: ShadowMountPlus's root
   order (`include/sm_paths.h:25-45`, kept in `shell/launcher/register.h:16-19, 205-216`) scans
   `/mnt/usb0..7/etaHEN/games` before `/mnt/ext1`'s top level, and the first registration wins.
   The link was pointed at `/mnt/ext1/<title id>` by hand (`rm` + `ln -s`; the scan keeps a link
   while its folder is there: confirmed 40 s later). Step 2b below makes the copy do it.
2b. **`main`, with Amendment 1's S2** (decided under `docs/SESSION-CONTROL.md` 2.5, "when in doubt,
   decide": on the PS5 the copied title is the installed one, and this proposal's console copy
   already replaces the link with the copied folder, 4): a copy or a move onto the SSD ends by
   pointing `/user/app/<titleId>` at `/mnt/ext1/<titleId>` when that name is absent or a link; a
   real folder there (a console copy) is left alone, and a move from console storage points it
   after deleting that folder. The line protocol does not change. If the link cannot be made, the
   copy still ends `end ok` (the title is copied and durable on the SSD) and the reason goes to
   stderr. On a copy, `/user/app/<titleId>` keeps its old target (the drive's copy, or nothing),
   so the launcher lists the title from there (the SSD's copy is not registered until the link is
   made). On a move the link is pointed **before** the source is deleted (fixed 2026-12-11; found
   by the review of S2's fixes, 2026-12-07): from a drive, the link first, then the source's
   links and files; from console storage, whose folder is `/user/app/<titleId>` itself, the
   folder renamed aside, the link made, then the folder removed. A link that cannot be made
   ends the move `io <errno> link user/app/<titleId> (the source kept)`: nothing deleted (the
   console folder renamed back), the copy left on the SSD, the title still listed from its
   source (`delete_title`, `shell/ariel_copy.c`; `copy_test`'s `fail-link` cases and their
   `link-after-delete` control).
   The end line
   reports the copy, not the link (decided 2026-12-07 after S2's review; a line of its own for the
   UI would change the protocol, version 1, and is left to the UI track's step 3 if wanted).
3. The UI track (above).
4. The board with the author: copy a title from the USB drive with the setting on each choice; move
   one between the two; Settings > Storage shows both.

### Decided (2026-12-03)

1. **A**: an Installation Location setting as the PS5's, M.2 SSD storage by default when present.
2. Title E's copy on the pendrive deleted (step 2, done).
