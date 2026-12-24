# Proposal: games from USB drives (exFAT, FAT32, NTFS) and SFTP (2026-11-19)

Status: **approved 2026-11-19** ("Prossiga": 1A, 2A, 3A, 4A as recommended). **Step 1 done 2026-11-19** (CPU): 3A in `shell/launcher/register.h` (the 26 roots, `reg_in_tree`, `reg_prune`), `shell/reg_usb_test` 6 checks + 3 controls seen, `shell/register_test.sh` 25/25, `make -C shell check` clean. **Step 2 done 2026-11-19** (the image, offline): EXFAT_FS, NTFS3_FS, mdev -d with `etc/mdev.conf` and `usr/lib/arielos/usb-mount`, QEMU judgement 11 (`os/README/storage/usb.md`, "Games on a USB drive"): test 53 PASS, selftest 0/0, smoke 0. **Steps 3 and 4 done 2026-11-19** (offline): OpenSSH's `sftp-server` alone at `/usr/libexec/sftp-server`, QEMU judgement 12 (sftp and scp with the test key, the other key refused), `check-image.py` 59; the user's sections in `os/README/storage/usb.md` ("Games on a USB drive", "Copying games over the network: SFTP"). Step 5 (the board, with the author) open. Image 0.4 queue step 3 (`TODO/part1-phase6-image.md`). Asked
by the author on 2026-11-19: loading games from USB drives (exFAT, FAT32 and NTFS) and an SFTP
option are `main`'s features for the first release, and the author writes the file manager.
This replaces the options of `sdk/PROPOSAL-title-transfer.md`, which were never decided. Its
facts table still holds and is not repeated here.

## Why

The system disk's data partition is ext4, and Windows cannot read or write it (`os/README/board.md`,
"Booting the board"). Today a dump reaches `/user/app` only through SSH, with `tar` or `scp -O`
(`os/README/storage/games-and-live-disk.md`, "Where your games go"). A user with a Windows PC needs a way in that uses no
Linux tool.

## Facts (read 2026-11-19)

| Fact | Source |
|---|---|
| The console names USB drives `/mnt/usb0` to `/mnt/usb7` | `research/storage-layout-spec.md:58` (level 4) |
| A retail PS5 cannot play PS5 games from USB extended storage; they are copied to console storage first. The console formats a drive as exFAT and removes it with "Safely Remove from PS5". The page names no other file system | `playstation.com/en-us/support/hardware/ps5-extended-storage/`, read 2026-11-19 |
| ShadowMountPlus, the scene's homebrew mounter, scans these roots by default and plays a title in place, with no copy: `/data/homebrew`, `/data/etaHEN/games`, then `/mnt/usb0..7/homebrew`, `/mnt/usb0..7/etaHEN/games`, `/mnt/usb0..7` itself, and `/mnt/ext0`, `/mnt/ext1` | `github.com/drakmor/ShadowMountPlus` `3530d8d`, `include/sm_paths.h:25-45` |
| Before each scan, ShadowMountPlus drops the registration of any title whose source folder is gone or has lost its `eboot.bin` (`cleanup_lost_sources_before_scan`) | same, `src/sm_scan.c:715-724`; `src/sm_filesystem.c:162-190, 976-1080` |
| Ariel's launcher reads only roots under `/data`. A `scanpath` outside `/data` is printed and skipped. A link already in `/user/app/<id>` that points to another folder is left alone, even when its target is gone | `shell/launcher/register.h:16-17, 27, 97-104, 166-171, 263-272` |
| `REG_MAX_ROOTS` is 16 | `shell/launcher/register.h:50` |
| The image's kernel has `VFAT_FS=y` and `NLS_UTF8=y`. `EXFAT_FS`, `NTFS3_FS` and `FUSE_FS` are off | the image's `linux-6.18.62/.config:4580-4613, 4750` |
| `NTFS3_FS` is the in-tree NTFS driver, with read and write | `fs/ntfs3/Kconfig:2-13` (6.18.62) |
| ntfs3 refuses a read-write mount when the volume is marked dirty and `force` is not given, or when its log file needs a replay that fails. A read-only mount is still allowed | `fs/ntfs3/super.c:1402-1413` |
| Mounting a FAT32 volume read-write marks it dirty on disk, and only a clean unmount or a remount read-only clears the mark. On a read-only mount nothing is written. exFAT marks itself dirty only when it writes | `fs/fat/inode.c:668-687, 815-822, 1838`; `fs/exfat/super.c:49, 102-115` and its callers |
| busybox 1.37.0 in the image: `mdev` with `mdev.conf`, the exec rule (`FEATURE_MDEV_EXEC`) and daemon mode (`FEATURE_MDEV_DAEMON`, netlink). busybox's own `blkid` would not print `TYPE` and has no NTFS probe, but the image's `/sbin/blkid` is util-linux's (`check-image.py`, not a busybox link); `usb-mount` reads only its `LABEL` and tries the drivers in turn instead | the image's busybox `.config:610-611, 656-662, 736-749` |
| The init finds the system disk's data partition by its label, `ARIEL-DATA` | `rootfs-overlay/init:19, 73` |
| Dropbear runs `/usr/libexec/sftp-server` when a client asks for SFTP, and that file is missing from the image. Dropbear runs with `-s`, so only keys are accepted, never passwords | dropbear `src/default_options.h:354-359`; `rootfs-overlay/init:224-235` |
| Buildroot's OpenSSH 9.9p2 installs `sftp-server` at `/usr/libexec/sftp-server` | `package/openssh/openssh.mk:158-163` |

Not found in any source read:
- whether a PS5 reads NTFS drives at all;
- how the console picks the `N` in `/mnt/usb<N>`.

## Options

### 1. The ways in

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **USB drives, played in place the way ShadowMountPlus does it**, plus **SFTP** as the second way | Both are what the scene uses. The drive needs no network, and SFTP needs no drive. SFTP uses the same SSH key, so there is nothing new to secure | Playing in place is the scene's way, not retail's: a known deviation |
| B | USB only | Smallest | A PC with no spare drive has no way in |
| C | Copy from USB into `/user/app` (retail's "copy to console storage") | Retail's way. The drive can be removed afterwards | Needs a copy screen with progress, which belongs to the UI track and the author's file manager. It can be added later on top of A's mounts |

FTP (etaHEN's way) was rejected in `title-transfer`: it sends everything in clear text with no
authentication.

### 2. Mounting and writing

Common to every option:
- The init's `mdev` hotplug (daemon mode, plus one scan at boot for drives already plugged in)
  calls `/usr/lib/arielos/usb-mount` when a partition, or a disk with no partition table,
  arrives or leaves.
- Only `sd*` devices are considered, and never a partition of the disk that holds `ARIEL-DATA`.
- The file system is tried in the order `exfat`, `vfat`, `ntfs3`. Each driver rejects what is not
  its own, and anything else (ext4, for example) is never mounted.
- A drive is mounted at the first free `/mnt/usb0` to `/mnt/usb7`, with `nosuid,nodev` and UTF-8
  names. It is not mounted `noexec`, because `ariel-run` maps the title's code from it.
- On removal the mount is detached (`umount -l`) and its folder removed.

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Always mounted read only.** The author's file manager gets writes later through a system helper (`usb-write <N> begin` / `end`). It remounts read-write for the copy, then syncs and remounts read only. NTFS stays read only in every case | A pull at any time other than during a copy loses nothing and leaves FAT32 clean, because a read-only mount writes nothing. A title's `app0` is read only anyway, and its saves and data are on the system disk | Writing needs the helper, which comes with the file manager, not in this step |
| B | Read-write, plus a "Safely Remove" action like the PS5's | The console's UI model | A FAT32 drive is marked dirty from the moment it is mounted (`fs/fat/inode.c:1838`), so every pull without the action leaves it dirty. Needs the action's screen first |
| C | Read only, with no way to write | Simplest | The file manager can never copy onto a drive (exporting saves, for example) |

On NTFS writes, the recommendation is **never**:
- a volume that Windows left marked dirty refuses a read-write mount
  (`fs/ntfs3/super.c:1409-1413`);
- the PS5's own page names only exFAT;
- reading NTFS is enough to load games.

NTFS support is an addition beyond the PS5, asked for by the author.

### 3. The launcher's roots (`shell/launcher/register.h`)

**A (recommended): ShadowMountPlus's default list, without `/mnt/ext*`.**
- `reg_in_data` becomes "under `/data`, or under `/mnt/usb0` to `/mnt/usb7`".
- The defaults gain the 24 USB roots, in `sm_paths.h`'s order, for 26 in all. `REG_MAX_ROOTS`
  goes from 16 to 32.
- `/mnt/ext0` and `/mnt/ext1` are left out because the image never makes them (no extended
  storage).
- A root that does not exist yet is already handled by watching its parent. A drive mounted
  later is therefore seen through `/mnt` (a new folder) or by the full resync every 15 s.

Also, **ShadowMountPlus's lost-source rule**:
- before each scan, a link in `/user/app` that points under a scan root, and whose target has no
  `eboot.bin`, is removed;
- real folders (dumps) and links that point elsewhere are never touched.

Without this rule, a title whose drive left `usb0` and came back as `usb1` would stay stuck
behind its dead link: today a link to another folder is left alone (`register.h:263-272`). A
title running from a drive that is pulled loses its files and ends, the same as on a jailbroken
console.

B: the launcher scans only the mounts it is told about (a list written by `usb-mount`). This adds
a file between the two programs that ShadowMountPlus does not need.

### 4. SFTP

**A (recommended): on.**
- Only `sftp-server` is taken from Buildroot's OpenSSH and placed at `/usr/libexec/sftp-server`;
  `sshd` and the rest are removed after the build.
- It runs as a subsystem of the dropbear that is already running, with the same key and no
  password. Turning it on opens no new port and adds no new login.
- WinSCP and FileZilla, and Windows' own `scp` (which speaks SFTP), then copy into `/user/app`.

B: off by default, with a setting to turn it on. This needs a setting that the UI track would
have to show, and it protects nothing that the SSH key does not already protect.

## What does not change

- A title's writes (`/data`, `/download0`, `/temp0`) and its saves stay on the system disk. With
  2A, a drive is never written outside the file manager's helper.
- The library's rules stay the same: the stability wait, `eboot.bin` and `param.json` required,
  the depth, and a real folder in `/user/app` keeps its name over a drive's title of the same id.
- SSH stays the way in for everything else.

## Deviation to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

PS5 titles play in place from a USB drive. A retail console copies them to console storage first.
This is the scene's way (ShadowMountPlus), and it is chosen because Windows cannot write the
system disk. NTFS is read, which the console's page does not list.

## Steps and checks

1. **Launcher (3A)**, CPU only, in `shell/register_test.sh`.
   - Checks:
     - a title on a fake `mnt/usb0` root is linked and listed;
     - after its folder is removed, the link is dropped before the next scan;
     - the same title on `mnt/usb1` is then registered.
   - Controls, each run on purpose and each expected to fail:
     - the old `/data`-only rule finds nothing;
     - without the lost-source rule, the `usb1` title stays unregistered;
     - a dump folder in `/user/app` is never removed.
2. **Image (2A)**: `EXFAT_FS=y` and `NTFS3_FS=y` in the kernel fragment; the init starts
   `mdev -d` after `mdev -s`; `mdev.conf` and `usr/lib/arielos/usb-mount`.
   - QEMU test: an exFAT, a FAT32 and an NTFS disk, each with a fake title, hot-added through the
     monitor. Judged for each:
     - `/mnt/usb<N>` is mounted read only;
     - the launcher's `--dump` lists the title;
     - after a hot-remove, the mount is gone and the title is no longer listed.
   - Controls:
     - an ext4 disk is not mounted;
     - the system disk's partitions never appear under `/mnt/usb*`;
     - a FAT32 disk's dirty bit is still clear after the pull.
   - The builder needs `mkfs.exfat` and `mkfs.ntfs` to make the test disks. Whether the build
     container has them is checked first; if it does not, they are added.
3. **Image (4A)**: `sftp-server` alone.
   - QEMU test: `sftp -b` with the test key puts a file in `/user/app`.
   - Control: the other key is refused.
4. **Documents**:
   - `os/README/storage/games-and-live-disk.md`, "Where your games go": copy the dump folder to the drive's top level or to
     `homebrew/`, plug it in, and the title appears; or use WinSCP with the SSH key;
   - the known deviation;
   - `TODO.md` and this status.
5. **The board**, with the author: a real exFAT drive and an NTFS drive with a dump, each plugged
   in while the launcher is open.

The file manager's write helper (2A's `usb-write`) is not part of these steps. It comes with the
file manager, as an amendment here once its contract is known.

## To decide

1. **1A**: USB drives played in place, plus SFTP. Copying to console storage (C) is left for the
   file manager and the UI track.
2. **2A**: drives mounted on hotplug, always read only, at `/mnt/usb0..7`, never the system disk.
   NTFS is never written. The file manager's writes come later through a remount helper.
3. **3A**: ShadowMountPlus's roots without `/mnt/ext*`, plus its lost-source rule in
   `register.h`.
4. **4A**: SFTP on, as a dropbear subsystem with the same key.
5. The order: steps 1 to 4 as above, with the launcher first.

## Amendment 1 (2026-12-01): `usb-write`, the drive's write helper

Status: **approved 2026-12-01** (the author, "prossiga": U1A and U2A as recommended). **Step 1
done 2026-12-01** (review PASS): `usr/lib/arielos/usb-write`, QEMU judgement 18
(`os/README/storage/usb.md`, "Writing to a drive"). Step 3, the board, open.

Asked by `sdk/PROPOSAL-title-copy.md` (approved 2026-11-19, 2A: `main` ships `ariel-copy` and
`usb-write`, step 1b). The caller's side is done: `shell/ariel_copy.c` runs
`/usr/lib/arielos/usb-write <N> begin` before any write to `/mnt/usb<N>` (a copy's or a move's
target, the source a move deletes, a delete, a sweep) and `usb-write <N> end` on every way out
(`shell/ariel_copy.c:133-158, 290-325`). Exit 0 means done; any other code is a refusal, with the
reason on stderr. The copy then ends `io 0 usb-write <N> begin: exit <k>` and the launcher shows
its toast. This amendment is the helper.

### Facts (read 2026-12-01, Linux 6.18.62 and busybox 1.37.0 of the image's build tree)

| Fact | Source |
|---|---|
| busybox `mount -o remount,rw <dir>` needs no device: it takes the entry from `/proc/mounts` (the image has no mtab), keeps its options (`nosuid`, `nodev`, the file system's own) and appends the new ones after them, so the last `rw`/`ro` wins; the call is `mount(2)` with `MS_REMOUNT` | busybox `util-linux/mount.c:395, 457, 592-645, 2110-2111, 2382-2386, 2524-2525`; `.config:726` |
| exFAT: every remount runs `sync_filesystem` and clears the volume's dirty flag; going read only, the clear is written to the disk (the flags flip after the call). It refuses a remount whose `iocharset`, `uid`, `gid`, `fmask`, `dmask` differ, and `show_options` prints those, so the options busybox carries over match | `fs/exfat/super.c:116-150, 751-787, 800`; `fs/super.c:1079-1088` |
| exFAT marks itself dirty on disk at its first metadata change while read-write (a synchronous, FUA write of the boot sector), not at the remount; only a remount and an unmount clear it; a flag already set when the drive was mounted is kept and never cleared by Linux | `fs/exfat/super.c:49, 73-97, 512, 529, 763`; `inode.c:43, 186`; `namei.c:574, 835, 876, 997, 1252` |
| FAT: a remount ignores the caller's options (only ro/rw acts); read only to read-write writes the dirty state to the boot sector at once; read-write to read only syncs and clears it; a volume already dirty when mounted is never cleared | `fs/fat/inode.c:668-711, 807-824, 1166-1168, 1742-1746` |
| Neither exFAT nor FAT has `sync_fs`: `sync` alone never clears the dirty state; a remount read only (or an unmount) does | `fs/exfat/super.c:207-216`; `fs/fat/inode.c:935-944` |
| Going read only fails with `EBUSY` while a file of the volume is open for writing, or unlinked and still open | `fs/super.c:1063-1069`; `fs/namespace.c:713-734` |
| FAT's largest file is 4 GiB - 1 (`s_maxbytes` 0xffffffff); exFAT's is bounded by the volume | `fs/fat/inode.c:1663`; `fs/exfat/super.c:534-535` |
| ntfs3 can be remounted read-write (refused only when its journal needs a replay or it is dirty without `force`), so the helper must refuse NTFS itself | `fs/ntfs3/super.c:416-453` |
| A pulled drive: the disk is marked dead, the file system shut down without a sync (exFAT returns `EIO` from then on; FAT has no shutdown), new I/O fails at once with `ENODEV`. A later remount or `umount -l` fails fast instead of waiting (an inference from these lines; a stall inside usb-storage's error handling before the pull is seen was not traced) | `block/genhd.c:640-679`; `fs/super.c:1470-1497`; `block/blk-core.c:324-366`; `fs/exfat/super.c:161-187` |
| `/proc/mounts`: source, mount point, type, then `ro` or `rw` first among the options; a space in a path appears as an octal escape | `fs/proc_namespace.c:87-130` |
| PID 1 unmounts `/mnt/usb0..7` at a shutdown, so a power-off from the menu during a copy leaves the drive clean | `os/init/init.c:552-555` |

Not found in any source read: what a PS5 does when a drive is pulled during a copy, beyond its
"Safely Remove from PS5" advice (this proposal's facts).

### The helper (common to every option)

- `usb-write <N> begin` refuses (exit 1, one line on stderr) unless: `N` is 0..7; `/mnt/usb<N>`
  is mounted from a device that `usb-mount` recorded for that slot (`/run/ariel/usb/<node>`
  holds `N`, and the mount's source is `/dev/<node>`); its type is `exfat` or `vfat` (anything
  else, `ntfs3` first, is never remounted); it is read only now. Then it runs
  `mount -o remount,rw /mnt/usb<N>`, and `/proc/mounts` must show `rw` after it. The open copy is
  recorded in `/run/ariel/usb-write` (the slot, the node, the caller's pid).
- `usb-write <N> end` is refused when no copy is open for `N`. It runs `sync`, then
  `mount -o remount,ro /mnt/usb<N>`, and `/proc/mounts` must show `ro`; then the record is
  removed. If the drive was pulled meanwhile (no mount, or another device in the slot), the record
  is removed and it exits 1 ("the drive is gone"), so a copy that thought it ended `ok` reports
  `io` instead. If the remount fails on a drive that is still there, it writes a loud line (stderr
  and `/dev/kmsg`, `ARIEL-USB:`), exits 1 and keeps the record.
- One line per call on the init log (`ARIEL-USB:`), as `usb-mount` does.
- Installed by `post-build.sh` beside the others (`usb-mount`, `ext1-write`).

### Options

#### U1. A `begin` that finds an open copy

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Refused while its owner lives; taken over when the owner is gone.** When the recorded pid is no longer an `ariel_copy` (`/proc/<pid>/comm`), the old copy is closed first (`sync`, remount read only) and the new `begin` goes on; if that close fails, it is refused | One copy at a time, as the launcher runs them. An `ariel_copy` killed hard (or a launcher crash) leaves a drive read-write only until the next copy, sweep or shutdown; the launcher's `sweep` at its start closes it | A pid reused by another `ariel_copy` in between would be taken for the owner (refused, harmless) |
| B | Refused until a reboot (as `ext1-write`'s `BLOCKED`) | Simplest | A crashed copy leaves the drive read-write, and blocks copies on every drive, until a reboot |

#### U2. A drive already marked dirty when it arrived (pulled before, or used by a PC that crashed)

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Refused by `begin`** ("the drive needs a check on a PC first"). Read from the boot sector: the field each driver reads at mount (FAT32's `state` byte, `FAT_STATE_DIRTY`; exFAT's `vol_flags`, `VOLUME_DIRTY`; offsets cited from `fs/fat` and `fs/exfat/exfat_raw.h` in the step) | Linux never clears that mark (facts above), and writing on a volume that may be damaged can lose more; Windows' check repairs it and clears the mark. Reading the drive still works | One more refusal; its toast is the generic "read or write error" until the UI names it |
| B | Written anyway (the kernel only warns) | No refusal | A copy onto a possibly damaged FAT, and the mark stays |

#### U3. A drive pulled during a write

This is not a choice, but a limit to record: the drive's mark stays dirty (FAT at once, exFAT from
its first change), the copy ends `source-gone` or `io`, and its staging folder is left on the
drive. Under U2A, the drive is refused for writes until a PC checks it; then `sweep` removes the
staging folder. Reading it (playing in place, copying from it) still works.

### Steps and checks

1. **Image (step 1b of `PROPOSAL-title-copy.md`)**: `usr/lib/arielos/usb-write`, installed
   (`ariel_copy` is already in the image). QEMU judgement 18, on judgement 11's boot with an exFAT
   and a FAT32 drive:
   - a title moved out from `/user/app` to each drive and copied back;
   - each drive `ro` again afterwards, its dirty mark clear (read from the image after the pull),
     the files' sizes equal;
   - a 4 GiB file refused for FAT32 (`too-large-for-fat32`), the drive never remounted;
   - the NTFS drive never remounted (`begin` refused, `/proc/mounts` still `ro`);
   - a hot-remove mid-copy (`authorized` 0, as in judgement 11) ends the copy `source-gone` or
     `io` and leaves no read-write mount.

   Controls: `end` without `begin` refused; a second `begin` while the first owner lives refused;
   a dead owner's open copy taken over; a slot not from `usb-mount` (a folder mounted by hand)
   refused; a dirty-marked FAT32 image refused (U2A).
2. **Documents**: `os/README/storage.md` (the write helper, the pull's limit), this status, the
   title copy's status and `TODO`.
3. **The board** (the title copy's step 4, with the author).

### To decide

1. **U1A**: a `begin` is refused while the open copy's owner lives; the copy is taken over when
   the owner is gone.
2. **U2A**: a drive marked dirty is refused for writes until a PC checks it.
