# Proposal: the USB drives' reading state for the loading sign (2026-12-19)

Status: **approved 2026-12-19** ("Prossiga, você troca o include": 1A, 2A, 3A; point 4: main
swaps the include in `shell/launcher/usb_sign.h`, with a note to the UI track). **Step 1 done on
the CPU 2026-12-19** (review FAIL, fixed, then PASS): `usb-mount`'s slot files with a per-arrival
token, partitions with nothing to read kept silent, `shell/launcher/usb_state.h`;
`os/image/disk-guard-test.sh` 0 failures under dash and the image's busybox, `usb_state_test` 0
failures, 5 of 5 controls. Measured on the CPU: today's wait is 10 s for a drive's top level and
15 s (the full resync) for `homebrew/` and `etaHEN/games/`; with 3A the test sees DONE at 1.3 s.
**Step 2 done on the CPU 2026-12-19** (review PASS: the wiring through `shell/launcher/usb_reg.h`, the include swapped; `usb_reg_test` plug to DONE 0.3 s, its three controls seen failing). Step 3 (the board) is next. The third item of `main`'s order for the
first public release (`docs/ROADMAP.md`, "Main's order for the release"). The UI track drew the sign
from a stand-in (2026-12-19, `shell/launcher/usb_state_standin.h`); this proposal is the state behind
it. No SDK API changes: the state is the launcher's and the image's.

## What is needed

Plugging a USB drive shows nothing until its titles appear, about 10 s later (the author on the
board, 2026-12-18, B0; `os/README/storage/usb.md`, "Games on a USB drive"). The UI track's sign shows a
pulsing dot while any drive is read and a toast with the result. It reads one struct per slot
(the shape agreed with the author 2026-12-19, `TODO/part1-phase7-ui-design-b.md:250-260`): `phase`
(NONE, SEEN, MOUNTING, SCANNING, DONE, FAILED), `name`, `titles`, `reason`, `change_ns`, through
`usb_state_read()`, once per launcher turn.

## Facts from the sources

`UM` is `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/usb-mount`; `RG` is
`shell/launcher/register.h`. Level 1 (the project's own code) unless marked.

| Fact | Source |
|---|---|
| mdev runs `usb-mount` once per disk or partition node, one call at a time, and waits for each | `UM:6-8` (busybox 1.37.0 `util-linux/mdev.c:801-808`); `etc/mdev.conf` |
| The volume label is read before the slot is chosen (`blkid`); the slot is the first free `/mnt/usb0..6` (the system disk's ARIEL-GAMES always 7); `mkdir`, then exFAT, FAT, NTFS tried in turn | `UM:52, 68-85, 86-97` |
| The mount's end: success records the slot in `/run/ariel/usb/<node>` and logs a line; failure logs "not exFAT, FAT or NTFS" and removes the folder; no free slot logs and mounts nothing; the system disk and NVMe are skipped | `UM:80, 92-93, 98, 36, 56-69` |
| Removal: the record read, `umount -l`, the folder removed | `UM:100-106` |
| The launcher watches the parent of a missing root (`/mnt` for `/mnt/usbN`) with inotify. The folder's creation makes that root dirty, **ready `stability_wait_seconds` later (default 10 s)**; a later change pushes the time later. The full resync runs every `scan_interval_seconds` (default 15 s) | `RG:465-480, 498-512, 676-688, 158-159` (ShadowMountPlus `src/sm_scanner.c` at 3530d8d, `sdk/PROPOSAL-homebrew-install.md` amendment A1 / A2, level 3) |
| A folder is stable when its `sce_sys`'s newest of ctime and mtime is older than the same wait | `RG:33, 306` |
| A scan's result holds only the count newly registered and whether a folder was still changing; a title already registered (a drive plugged in again) is not counted | `RG:287-291` |
| The launcher counts the library's titles per drive by the file system their folder is on (`stat` `st_dev` of `/mnt/usbN`), once a second | `shell/launcher/launcher.c:651-700, 784-792` |
| What the PS5 shows while an extended USB drive is read has no source in the project | `docs/PS5-ALIGNMENT.md` has no such row (row 412 covers only playing from USB) |

So the 10 s is the scheduler's stability wait after `/mnt/usbN` is created (the mount itself is
quick), and nothing reports progress or a failure today: a drive of another file system stays
silent. **Corrected by step 2's review (2026-12-19):** the parent watch on `/mnt` is one inotify
watch shared by every root under it, and `reg_watch_add` maps it to the last root added
(`/mnt/ext1`, `RG:589-593`), so creating `/mnt/usbN` never makes a drive's root due: a drive's
titles waited for the 15 s full resync, not for the 10 s wait (the 3B control measures 14.1 s).
3A no longer depends on that watch. A fix of the shared watch must keep 3A: a parent event drained
after the read would push the immediate root back by the wait (`RG:514`). Open, in
`TODO/part1-phase7-shell.md`.

## Options

### 1. Who writes the mount's phases (SEEN, MOUNTING, FAILED)

| | Model | Note |
|---|---|---|
| **A** (recommended) | `usb-mount` writes one small file per slot, `/run/ariel/usb/slot<N>` (`phase`, `name`, `reason` lines), by a temporary file and `mv` (a reader never sees half a file). SEEN when the slot is picked, MOUNTING before the first `mount`, MOUNTED or FAILED at the end; removal deletes it. The launcher watches `/run/ariel/usb` with inotify and reads the files only when they change | The only place that knows a mount failed. One writer per file, mdev calls never overlap (`UM:6-8`). `change_ns` is the launcher's clock when it first sees a phase, so the script needs no clock |
| B | The launcher infers everything: a new `/mnt/usbN` is SCANNING, no mount phases | No failure is ever shown: a drive of another file system stays silent, the case the toast "Couldn't read" exists for |
| C | A socket from `usb-mount` to the launcher | A missed message when the launcher restarts; files are read again at the start |

### 2. Who writes SCANNING and DONE

**A** (recommended): the launcher. A slot MOUNTED in the file is SCANNING in `usb_state` until the
scan of every root under `/mnt/usb<N>` has run after the mount (the root's own scan or a full
resync); then DONE, `titles` = the library's titles on that drive after the library is read again
(the `st_dev` count the Storage page already makes, not the newly registered count, so a drive
plugged in again says "3 titles", not "No titles"). **B**: `titles` from the scan's newly registered
count: wrong on a second plug.

### 3. The 10 s wait on a fresh mount

| | Rule | Note |
|---|---|---|
| **A** (recommended) | A root whose drive was mounted since the last turn (the slot's file went to MOUNTED) is scanned **at once**, not after the wait. Its folders still go through the stability check (`RG:306`), so a title copied in the last 10 s still waits | A read-only mount (`UM:86-91`) cannot be still changing; only the folder's own age can be. The sign then lasts the scan's real time. A deviation from ShadowMountPlus's scheduler, which waits on every change (it watches a writable disk) |
| B | Keep the wait; the sign shows for about 10 s on every plug | Closest to the scheduler as it is; the sign covers the wait, but the wait has no cause on a read-only mount |

### 4. The header

Main ships `shell/launcher/usb_state.h` with the stand-in's names (`USB_SLOTS`, `enum usb_phase`,
`struct usb_drive`, `struct usb_state`, `usb_state_read()`), plus the calls the launcher's loop
needs to feed it (the watch, the scan's end). Swapping the include in `shell/launcher/usb_sign.h:49`
is one line in a UI-owned file: the UI track's, or main's with that track's note. The stand-in
stays for `usb_sign_test` or goes, the UI track's choice.

### 5. Text

`name`: the volume label (`UM:52`), else "USB drive <N+1>" (the Settings page's numbering,
`launcher.c:3128`). `reason`, short: "not exFAT, FAT or NTFS", "no free slot" is not shown (no slot
to put it in; logged as today). No toast for the system disk's ARIEL-GAMES at boot: the UI already
skips a result present when the launcher starts (2026-12-19).

## Recommendation

1A, 2A, 3A, header as in point 4. Nothing here is a PS5 behaviour with a source; the closest to
the console is a system that reports its own storage, which is what a state written by the system's
mount script and read by the system's launcher is.

## Steps

1. **CPU.** `usb-mount` writes the slot files (1A); `os/image/disk-guard-test.sh` gains cases on its
   fake `blkid` / `mount`: an exFAT drive (SEEN, MOUNTING, MOUNTED, the label as name), a drive
   that no driver mounts (FAILED, the reason, the folder gone), removal (the file gone). Controls:
   the `mv` replaced by a direct write is caught by a reader that sees a half file (a fake slow
   writer); the FAILED write removed leaves the slot silent. `shell/launcher/usb_state.h` with
   `usb_state_test`: phases from files in a fake root, SCANNING to DONE on the scan's end, the
   title count by drive, the immediate scan (3A). Controls: the count by newly registered (2B)
   fails the replug case; the wait kept (3B) fails the timing case.
2. **The launcher's wiring** and the include swap (point 4); `make -C shell check`.
3. **The board** (the author's batch, a new image because `usb-mount` is in the image): plug a
   drive with titles, one with none, one formatted ext4; the sign, the toasts, the time from the
   plug to the titles (today about 10 s).

## To decide

1. Who writes the mount's phases: **A** `usb-mount`'s slot files, B the launcher alone, C a socket.
2. SCANNING / DONE and the count: **A** the launcher, titles on the drive by `st_dev`; B newly registered.
3. A fresh read-only mount: **A** scanned at once; B the 10 s wait kept.
4. The include swap in `usb_sign.h`: the UI track, or main with a note to it.
