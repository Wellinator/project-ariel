# ArielOS image, games and storage: Games on a USB drive: how the image mounts it, writing to a drive with usb-write, the error reports folder

Part of [the games and storage document](../storage.md).

## Games on a USB drive (image 0.4, queue step 3)

Format a drive on the PC as exFAT, FAT32 or NTFS, copy the dump folder (the one with `eboot.bin`
and `sce_sys/param.json`) to the drive's top level, to `homebrew/` or to `etaHEN/games/`, and plug
the drive into the board. Within about 10 s the title is in the launcher's library; it plays from
the drive, nothing is copied. Pull the drive and the title leaves the library (a title running from
it ends). The drive is mounted read only and written only while the launcher copies, moves or
deletes a title on it (below, "Writing to a drive"); at any other time it can be pulled.

| What | Where on the board |
|---|---|
| The drives, in plug order | `/mnt/usb0` .. `/mnt/usb7`, read only, `nosuid,nodev` (the system disk's `ARIEL-GAMES` always `/mnt/usb7`) |
| A title found there | the link `/user/app/<titleId>` -> its folder on the drive |
| What happened, per device | the `ARIEL-USB:` lines of `/run/ariel/init.log` (and `ARIEL/boot.log`) |

How the image does it (`sdk/PROPOSAL-usb-sftp.md`, 2A and 3A, approved 2026-11-19):
- The kernel has `EXFAT_FS`, `NTFS3_FS` (the in-tree NTFS driver, never mounted read-write here)
  and `NTFS3_LZX_XPRESS` beside `VFAT_FS` (`kernel/arielos.fragment`).
- The init's step 2a writes the system disk's name to `/run/ariel/system-disk` and starts busybox
  `mdev -d`, which first walks the devices already there (a drive plugged in before power on)
  and then follows the kernel's uevents. `etc/mdev.conf` never touches `/dev` (devtmpfs owns it:
  every rule ends in `!`) and runs `usr/lib/arielos/usb-mount` for each `sd*` device.
- `usb-mount` refuses any NVMe device (`nvme*`, the board's SSD; `sdk/PROPOSAL-nvme-games.md`
  step 1: the SSD is seen but never mounted here), skips the system disk (by name and by the
  `ARIELBOOT` / `ARIEL-DATA` labels; its own `ARIEL-GAMES` is mounted, at `/mnt/usb7`) and a
  disk that has partitions (its partitions are tried), tries `exfat`, `vfat`, `ntfs3` in that
  order (each driver refuses what is not its own, so ext4 is never mounted) and mounts at the
  first free `/mnt/usb<N>`. On removal it detaches the mount (`umount -l`) and removes the folder.
- The reading state for the launcher's USB sign (`sdk/PROPOSAL-usb-state.md` 1A): `usb-mount` writes
  `/run/ariel/usb/slot<N>` (phase SEEN, MOUNTING, MOUNTED or FAILED; the label, else "USB drive
  <N+1>"; the reason; a token, a fresh UUID from `/proc/sys/kernel/random/uuid` per arrival, so a
  drive swapped into a slot between two of the launcher's reads is seen as new), always a new file
  renamed into place, deleted on removal. Beside it `/run/ariel/usb/<node>` holds `N`, or `failed N`
  for a drive no driver mounted (its removal clears its slot file; a drive taking the slot first
  forgets it). A partition blkid gives no type (a GPT disk's Microsoft reserved partition) or a swap
  area gets no slot file; a whole disk or an ext4 partition shows FAILED. `os/image/disk-guard-test.sh`.
- The launcher scans ShadowMountPlus's roots on the drives and drops a registration whose folder
  is gone (`shell/README.md`, "Apps a homebrew store installs").

NTFS is read only: ntfs3 refuses a read-write mount of a volume Windows left dirty
(`fs/ntfs3/super.c:1409-1413`), and the PS5 itself only names exFAT. Playing in place from a drive
is the scene's way (ShadowMountPlus), not a retail console's, which copies a PS5 game to its own
storage first (`docs/PS5-ALIGNMENT.md`, "Known deviations").

QEMU judgement 11 (`image/qemu-test.sh`), four drive images:
- FAT32 in an MBR partition (Windows' usual layout), the title in `homebrew/` (mtools);
- exFAT and NTFS on the whole disk, the titles at the top level and in `etaHEN/games/`, written by
  the guest's own drivers in a preparation boot with the two disks on virtio;
- an ext4 drive with a title.

They are hot-added one by one as USB disks through QEMU's monitor, then hot-removed. Judged:
- at boot mdev skips the system disk (`sda`, `sda1`, `sda2`) and mounts only its `ARIEL-GAMES` (`sda3`, `/mnt/usb7`);
- the three drives are mounted at `/mnt/usb0..2` `ro,nosuid,nodev` (`vfat`, `exfat`, `ntfs3`), and
  a write to each is refused;
- the launcher registers and lists their three titles, and not the ext4 drive's;
- before the hot-removal, the exFAT drive is pulled and plugged back by software, the way the
  board is tested in safe mode with nobody there to pull a drive: its USB device's `authorized`
  file (`drivers/usb/core/sysfs.c`, `authorized_store`), found from the mount (up from the block
  device to the first folder with `idVendor`), and refused if it is the system disk's port (on
  the board the system is a USB drive too). `0`: `/mnt/usb1` detached, the launcher drops its
  title and keeps the other two drives'; `1`: mounted again at `/mnt/usb1`, the title registered
  and listed again;
- after the removal each is detached, no mount or `/mnt/usb` folder is left, the launcher drops
  the three registrations and lists none;
- the four images are byte for byte unchanged after the boot.

Controls: the ext4 drive is not mounted; `authorized` set to `1` on a drive already authorized
removes nothing (so the removal judged after the `0` is the `0`'s doing); the two virtio disks
never reach `usb-mount`; the
preparation's read-write mounts change the exFAT and NTFS images (so the hash comparison sees a
write).

The builder container gained `exfatprogs` and `ntfs-3g` for these images (`docker/Dockerfile`).

Result 2026-11-19, without the board:
- `test`: 0 failures, 53 PASS (was 38).
- `selftest`: 0 failures, 0 skipped; `check-image.py` 56 checks (was 53: `etc/mdev.conf`, and
  `usr/lib/arielos/usb-mount` present and executable); `check-config` 56 settings.
- `board-plan-smoke`: 0 failures. Its wait went from 4 to 20 s: each fake call takes 2-3 s under
  Git Bash, and 4 s ended the hook stage's poll before the fake's reset (a timing fault of the
  smoke, unchanged plan).
- Cost: `rootfs.cpio` 36,551,680 -> 36,561,920 bytes; `bzImage` 30,180,352 -> 30,372,864 (the two
  drivers); the `.img.xz` 30,154,524 bytes.

The pull and plug by software, 2026-11-19 (`ARIEL_QEMU_TIMEOUT=300`, the host slow that day):
`test` 0 failures, 60 PASS (was 56: the drive's USB device `usb1/1-4/1-4.1`, the control, the pull,
the plug, which came back as `sdd` at `/mnt/usb1`). The first run failed both boot controls: the
new check's variable had overwritten the test's SSH port, so QEMU refused its `hostfwd` rule; the
variable was renamed.

Not judged offline: a real drive on the board's USB ports, a title run from a drive.

### Writing to a drive: `usb-write` (the title copy, the error report)

The launcher's Copy / Move / Delete (`sdk/PROPOSAL-title-copy.md`) runs `ariel_copy`, which
brackets every write to `/mnt/usb<N>` with `usr/lib/arielos/usb-write <N> begin` and `end`
(`sdk/PROPOSAL-usb-sftp.md`, Amendment 1, approved 2026-12-01, U1A and U2A; the sources are in the
script's header). Since 2026-12-19 the error report's `ariel_report --usb <N>`
(`sdk/PROPOSAL-error-reports.md` step 3; below, "Error reports") does the same: it calls
`usb-write` itself, so the window's recorded owner (the helper's caller) is `ariel_report`, and it
closes every file of the zip before `end`:
- `begin` remounts the drive read-write (`mount -o remount,rw`, the mount's own options kept), only
  when it is a slot `usb-mount` mounted, exFAT or FAT, read only now, and not marked dirty in its
  boot sector (exFAT `vol_flags` `VOLUME_DIRTY`; FAT's state byte `FAT_STATE_DIRTY`). NTFS, and
  anything else, is refused. One window is open at a time: a second `begin` is refused while the
  first window's owner lives, an `ariel_copy` or an `ariel_report` (`/proc/<pid>/comm`; the refusal
  names the program and its pid: "a copy is already open on /mnt/usb7 (ariel_report 1234)"); a
  window whose owner died (or whose pid now names another program) is closed (read only again) and
  taken over.
- `end` remounts read only (which writes the drive out; no `sync`, it would wait for every other
  drive), then checks `/proc/mounts` says `ro` and the dirty mark is
  clear. A drive pulled meanwhile ends it with exit 1 ("the drive is gone").
- A drive that does not answer (2026-12-23, `shell/docs/slow-drives.md`): `end` waits with it, and a
  pull ends it. A dead owner's window on such a drive is given `CLOSE_S` (10 s), then set aside as
  `usb-write.<slot>`, so another drive can be written; it is read only as soon as it answers. Its late
  `end` leaves the other drive's record alone (compared and removed under `/run/ariel/usb-write.lock`).
  `os/image/usb-write-test.sh` (offline, a fake mount).
- Each call leaves an `ARIEL-USB: usb-write ...` line in `/run/ariel/init.log`; a failure to return
  to read only is also on the kernel log.

A drive marked dirty (pulled during a write, or from a PC that crashed) is refused for writes with
"check the drive on a PC first": Linux never clears that mark (a file system check on the PC is
what is expected to; not judged here). It is still read, played from and copied from. A pull during a write leaves
the drive marked dirty and the copy's `.copy-<titleId>` staging folder on it, removed by `sweep`
after the PC's check. A power-off from the menu unmounts the drives first, so it leaves them clean.

QEMU judgement 18 (2026-12-01; `kernel-image/image-and-boot-test.md`, the judgements table): on FAT32 and exFAT
drives a title moved out from console storage and copied back, the files equal, each drive `ro`
and its mark clear after; a 4 GiB file refused for FAT32 with no remount; NTFS refused; a second
`begin` while the owner lives refused; a killed copy taken over by `sweep`; a hand-mounted slot
refused; a dirty FAT32 refused and left byte for byte unchanged; a pull mid-copy ends `io` with no
read-write mount left. The whole test: 196 PASS, 0 failures.

### Error reports: `ARIEL-GAMES\ARIEL-REPORTS` (sdk/PROPOSAL-error-reports.md, step 3)

The error screen's "Save report" (the launcher's side is step 4) runs
`/system/ariel/shell/ariel_report --usb 7 --out-dir /mnt/usb7/ARIEL-REPORTS ...`: inside one
`usb-write 7` window it makes the folder `ARIEL-REPORTS` on the system disk's `ARIEL-GAMES` when
missing and writes one zip, `AR-<code>_<titleId>_<UTC yyyymmdd-hhmmss>.zip` (the title id in its
safe form, `shell/README.md` "The error report"), then returns the partition to read only. On a
PC, the live disk's one lettered partition is `ARIEL-GAMES` (above), so the reports are in
`<its letter>:\ARIEL-REPORTS\`, one zip per save, ready to attach to a report. The folder holds no
`eboot.bin`, so the launcher's scan never lists it as a title. Step 4a: the folder keeps the 20
newest reports, the oldest (by the UTC time in its name) deleted at the next save; files of any
other name are never touched, so a user's own file there stays. Two saves in the same second get
`-1`, `-2`, ... before `.zip`. A report's `<name>.zip.tmp` left by a save cut off (a power loss)
is removed by the next save (a tmp of any other name is not); a save stopped by a signal removes its own and returns the partition to read
only. Not done yet (step 4): the fallback to another USB drive when there is no `ARIEL-GAMES`, the
screen's states.

QEMU judgement 26 (2026-12-19; `kernel-image/image-and-boot-test.md`): a fake failed run saved
through the real `usb-write`, the zip read back on the host by Python's `zipfile` (the entries, no
`.bin`, the title id, the guest's IP address absent), `/mnt/usb7` read only and clean after, the
scan; a second `begin` refused while a held `ariel_report` owns the window, a killed one's window
taken over; control: `usb-write` with the owner check of before (only `ariel_copy` alive) takes a
living `ariel_report`'s window over. The whole test: 248 PASS, 0 failures.
