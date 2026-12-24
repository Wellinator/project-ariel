# Proposal: a live system and an installed one; the SSD, the games partition, backup (2026-12-15)

Status: **approved 2026-12-16**, every point decided (the author: "O plano de instalação parece
bom juntamente com as recomendações", then the answers recorded in "Decided"); **step 1 done
2026-12-16** (review PASS); **step 2a done 2026-12-16** (review PASS; the
live layout); **step 2b done 2026-12-18** (review PASS; `ariel.bootpart` picks the system
disk, new GUIDs on the first boot); **B0 passed on the board 2026-12-18** (the live disk). **Paused 2026-12-18** by the author: steps 3-11 (the SSD install, backup, save sizes and the rest) wait until after the first public release, whose scope is the live disk as it is (`docs/ROADMAP.md`, "The first public release") (step 1: the Windows PC question answered by the author the same
day, "On a Windows PC" in point 2; the Bazzite boot dropped). First proposed 2026-12-15, when the author moved the SSD install from version 2 into the
first release ("Vamos antecipar a instalação ... a instalação é opcional e deve ser feita pelo
menu avançado do Ariel"). Rewritten as one consistent text on 2026-12-16 after the final review
(the earlier forms are not kept). Revisits `sdk/PROPOSAL-nvme-games.md`
(":103-104", "until ArielOS is installed on it", and ":219-221", the SSD written only inside
`ariel/` during a copy) and `sdk/PROPOSAL-system-image.md` (the image's layout).

## Why

A new user needs a pendrive with the system plus a second device for games, and the board's SSD
is usable only when another system has prepared it as a btrfs volume with a `home` subvolume
(`ext1-mount:42-61`); a blank SSD is reported `ext1 none`. A PC cannot write games onto the
system's disk either: `ARIEL-DATA` is ext4 (`sdk/PROPOSAL-title-copy.md:14`).

The goal: **one USB device is enough**, in two modes from one image, as a Linux live medium:

- **Live**: the pendrive (or a USB SSD / HDD) boots the complete system and changes nothing on
  the SSD. It carries a games partition any PC can write, and keeps its own saves.
- **Installed**: the same system on the internal SSD, put there from the live system (Settings >
  Advanced), optional. The live disk stays usable and is the way back into a board whose
  installed system does not start.

## Facts

Paths without a folder are under `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/`.

### The PS5 (level 4 = an official PlayStation support page; read 2026-12-15 / 16)

The wording passed through a fetch tool: re-read each page before quoting it to users.

| Fact | Source |
|---|---|
| A new M.2 SSD: "When your PS5 console turns on, the formatting guide appears"; formatting erases it; the whole drive is formatted; games are launched from it. The page never names the M.2 as a place for the system (an inference from silence) | `playstation.com/en-us/support/hardware/ps5-install-m2-ssd/` |
| Safe Mode: "Reset PS5 (Reinstall System Software)" deletes all user data and the system software; the file comes from a FAT32 / exFAT USB drive (`PS5/UPDATE/PS5UPDATE.PUP`). "Update System Software" from USB is a separate option (that it keeps the data is not quoted from the page) | `.../safe-mode-playstation/`; `.../reinstall-playstation-system-software-safe-mode/` |
| Updates: "Don't turn off your console during the installation"; a failed update -> a manual update -> a reinstall -> PlayStation Repairs. Two system copies with a fallback: **no official source** (a community hint could not be read) | `.../ps5/system-software/`; `.../update-playstation-system-software-safe-mode/` |
| Backup: Settings > System > System Software > Back Up and Restore, to a FAT32 or exFAT USB drive; games and apps, saved data, captures, settings; not trophies, not what is on USB extended or M.2 storage; name and size shown before the confirmation, an optional description. Restore erases the console's data; "the current system software version must be the same version or newer than the version ... when the backup was made". File format and folder name: not stated | `.../back-up-ps5-data-USB/` |
| The console's storage: `/user` is one mount; titles in `/user/app/<title id>/`, saves in `/user/home/<user>/savedata_prospero/` (this path unconfirmed), so saves and titles share one file system. Each save is its own image | `research/storage-layout-spec.md`, sections 2 and 3 (rank 4) |
| A save is made with the size its title declares (`blocks` in `sceSaveDataMount3`'s parameter); the result carries `required_blocks`; NO_SPACE_FS is `0x809f000a`, the one code a title's own call site retries. Whether the console reserves the whole declared size at creation: not in the project's sources | `research/libSceSaveData-spec.md:24-28, 82-83, 149-152` (ranks as given there; the block size, 64 KiB, is an emulator's) |

The PS5 has no "install the system" step. Its nearest act is Safe Mode's reinstall, which erases
the target and writes the system from a USB file: Ariel's install is that act, aimed at the SSD.

### Ariel today

| Fact | Source |
|---|---|
| The whole system runs from RAM: the system file is the kernel with its initramfs inside; the disk holds that file (ESP `ARIELBOOT`, FAT32, 512 MiB until step 2a, 256 MiB since) and the data partition (`ARIEL-DATA`, ext4, 256 MiB grown to the disk's end on the first boot until step 2a, marker `ESP/ARIEL/grown`; since step 2a the live layout of point 1). The system file is 39.5 MB (0.4-dev) | `os/br2-external/board/arielos/genimage.cfg:16, 28`; `bringup:104-151`; `os/out/arielos-0.4-dev.efi` |
| The bring-up finds the two partitions by label with `find-label`, which skips every `nvme*` device; the disk step fails when either is on an NVMe or the two are on different disks | `bringup:15-16, 68-100`; `find-label:21-36` |
| `usb-mount` refuses `nvme*`, skips the system disk and any `ARIELBOOT` / `ARIEL-DATA` label, and mounts exFAT / FAT32 / NTFS read only; titles play in place from a drive; the launcher scans the top level, `homebrew/` and `etaHEN/games/`; a drive is written only during the launcher's own copy (`usb-write`) | `usb-mount:31-33, 50-53`; `os/README/storage/usb.md`, "Games on a USB drive", "Writing to a drive" |
| `ext1-mount` takes only a btrfs NVMe partition with a `home` subvolume, `home/ariel` at `/mnt/ext1` read only; `ext1-write` opens it for a copy | `ext1-mount:39-77`; `ext1-write:127, 176-268` |
| `ariel-update` writes `BOOTX64.NEW`, checks it after a remount, swaps, then removes the old file: two copies at once, none kept; no A/B slot; it trusts `/run/ariel/esp-dev` | `/usr/bin/ariel-update:16-28, 98-139` |
| The firmware loads `EFI/BOOT/BOOTX64.EFI`; the image writes no boot entry; EFI runtime services stay off ("no firmware write") | `docs/DECISIONS.md` 2026-12-14; `sdk/PROPOSAL-cu-map-boot.md:45, 307` |
| Nothing tells the running system which disk the firmware booted (same labels on every Ariel disk; `BootCurrent` needs runtime services). The firmware gives the kernel's EFI stub the booted device: `EFI_LOADED_IMAGE_PROTOCOL.DeviceHandle`, whose device path has a Hard Drive node with the partition's GPT GUID | UEFI specification, "EFI Loaded Image Protocol", "Hard Drive Media Device Path"; the stub's code, read in step 1 (2026-12-16): `x86-stub.c` `efi_allocate_bootparams()` holds the loaded image and converts its load options to the boot command line; the stub opens protocols on handles (`file.c:81`); no existing code reads the Hard Drive node, so kernel patch 0006 does (`os/README/kernel-image/kernel-patches.md`) |
| `/user`, `/system_data`, `/data` are bound from `ARIEL-DATA`; the app databases are `system_data/priv/mms/app.db`, `appinfo.db` (SQLite, held open by the launcher, missing rows rebuilt from the library) | `bringup:161-171`; `shell/launcher/appdb.h:11, 34, 544-545` |
| The save library keeps saves as folders, writes the declared size to `<name>.blocks`, and does not enforce it: "Not done: the size limit and the free-space check" | `research/libSceSaveData-spec.md:97, 131`; `system/libs/savedata.c:487-491` |
| In the image: `sfdisk`, `blkid` (util-linux), `e2fsck`, `resize2fs`, `mke2fs` (e2fsprogs, always installed); since step 1 also `wipefs` (util-linux's own option: the basic set passes `--disable-wipefs`, so it was **not** in the image before, as this row first said), `mkfs.fat` / `mkfs.vfat` (dosfstools), `mkfs.exfat` (exfatprogs 1.2.5). exfatprogs has **no resize tool** (its programs: mkfs, fsck, tune, label, dump, exfat2img): `ARIEL-GAMES` is made once at its final size. `tar` is busybox's; as root it keeps owners, modes (setuid, sticky), symbolic and hard links and long names through `tar -c` / `tar -x` (QEMU judgement 23; extended attributes, device nodes and FIFOs not tried: whether the data tree holds any is checked in step 5). Kernel: `EXFAT_FS`, `VFAT_FS`, `BTRFS_FS`, `BLK_DEV_NVME` | `arielos_defconfig:31-45`; `package/util-linux/util-linux.mk:175, 236`; `exfatprogs-1.2.5/Makefile.am:5`; `os/image/check-image.py` `check_formatters`; `os/kernel/arielos.fragment:140, 150-152, 179, 188` |
| How `main` hands a feature to the UI track: a header in `system/libs` with the rules and a host test, versioned files with a CRC under `system_data/priv/arielos/`, a bring-up step; a long job is a helper with a line protocol run by `execv` | `system/libs/wgp_map.h:1-31`; `shell/launcher/settings.h:470-480`; `shell/launcher/copy_run.h:87, 414` |
| QEMU: `nvme-disk.py` makes one fixed NVMe layout; the NVMe's write counter is `/sys/block/nvme0n1/stat` field 7 | `os/image/nvme-disk.py:1-14`; `os/image/qemu-test.sh:1437, 1459` |
| Measured on the board 2026-12-16 (the pendrive in use since 2026-11, 14 titles): saves 22 MiB, `user/appmeta` 38 MiB, app databases under 1 MiB, `data/homebrew` 151 MiB, the store's own data 12 MiB, `user/download` and `user/temp` under 1 MiB; 253 MiB of development run logs and stop dumps in `system_data/priv/ariel`. 8 saves of 5 titles declare 48 to 1535 blocks (183 MiB at 64 KiB a block) and hold 18 MiB | the board, `df`, `du`, the `.blocks` files |
| The board's SSD holds Bazzite (one btrfs volume) and the titles copied to its `home/ariel` | `sdk/PROPOSAL-nvme-games.md:149`; `TODO/part1-phase6-image.md`, step 3c |

## The design (as decided)

### 1. Disk layouts

| Disk | Partitions | Made by |
|---|---|---|
| **Live** (USB) | `ARIELBOOT` FAT32 **256 MiB** (fixed); `ARIEL-DATA` ext4, **1/16 of the disk, at least 256 MiB, at most 4 GiB**; `ARIEL-GAMES` **exFAT**, the rest | the image carries the first two (256 + 256 MiB); the first boot grows `ARIEL-DATA` to its size and makes `ARIEL-GAMES` |
| **Installed** (internal SSD) | `ARIELBOOT` FAT32 256 MiB; `ARIEL-DATA` ext4, the rest (system data, saves and titles in `/user/app`, one shared space: the PS5's internal storage) | the installer |
| **M.2 storage** (internal SSD, no install) | `ARIEL-M2` ext4, at `/mnt/ext1`, read only, writable only during a copy | "Format as M.2 SSD storage" |

- The sizes are choices, not sourced values. 256 MiB for the ESP holds `ariel-update`'s two
  copies (2 x 39.5 MB today); the image check fails the build when two copies plus the logs no
  longer fit. On a 2 GB pendrive (about 1900 MiB) about 1.3 GiB is left for games.
- A live disk made before this layout (its `ARIEL-DATA` already grown to the disk's end, marker
  `ARIEL/grown`) keeps working unchanged, with its titles in `/user/app`; it gets a games
  partition only by writing the image again (a backup first, point 6).
- exFAT because a PC must write it and FAT32 cannot hold a file of 4 GiB or more
  (`PROPOSAL-title-copy.md:34`); it has no journal, so it is mounted by the USB drive rules: read
  only, the same three roots, written only during the launcher's own copy, delete or install.
  The installed SSD is all ext4: it is not carried to a PC.
- On a Windows PC (the author, 2026-12-16, from a handheld's SD card of the same pattern, not
  this image): each partition gets a drive letter, only the one Windows can read opens, and
  Windows asks to format the others. A live disk will therefore offer "format?" for
  `ARIEL-DATA` (ext4), and answering yes erases the saves. To weigh in step 2 (whether a GPT
  partition attribute keeps the letter off, from a cited source, and checked on a PC) and in the
  formatting guide's text (step 11).
  Found in step 2a (2026-12-16, Microsoft's pages, level 4 for Windows): "Only partitions of this
  type [basic data] can be assigned drive letters" (`PARTITION_INFORMATION_GPT`,
  learn.microsoft.com/en-us/windows/win32/api/winioctl/ns-winioctl-partition_information_gpt);
  "Only basic data partitions are assigned drive letters or mount points", the ESP "doesn't have
  an assigned drive letter" ("Windows and GPT FAQ", learn.microsoft.com/en-us/windows-hardware/
  manufacture/desktop/windows-and-gpt-faq). So on a GPT disk `ARIEL-DATA` (Linux type
  0FC63DAF-...) and the ESP get no letter by their type, and no attribute is needed; the handheld's
  card may have been MBR, where this rule does not apply (an inference, not checked). The attribute bits
  (`GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER` 0x8000000000000000, `_HIDDEN` 0x4000000000000000)
  exist only for basic data partitions. Not in any Microsoft page: whether Windows applies the
  same rule to a **removable** pendrive (multi-partition removable media since Windows 10 1703):
  a check on a PC with the step 2 image is left for the author (step 2b).
- **On a live disk `ARIEL-DATA` keeps only what does not grow**: saves, title metadata, the
  databases, settings. Titles, installed homebrew (`homebrew/`, a root already scanned), backups
  and captures go to `ARIEL-GAMES`; "Copy to console" on a live system writes there.
  Development run logs and stop dumps get a size cap.
- Deviation: on a live disk saves and titles do not share one space as they do on the PS5; on
  the installed SSD they do.

### 2. Which disk is the system

**The disk the firmware booted**, as on a Linux live medium. A small kernel patch in the EFI stub
(0006) appends `ariel.bootpart=<GPT partition GUID>` to the command line, read from the loaded
image's device path; the bring-up takes the `ARIELBOOT` with that GUID and the `ARIEL-DATA` on
the same disk. An NVMe disk is accepted as the system only this way and only when its ESP has
`ARIEL/installed`. Any other Ariel disk present is not the system: never grown, never bound at
`/user`.

Fallback, if the stub cannot give the GUID (decided in step 1, the reason recorded): by
presence, a non-NVMe Ariel disk at start is the system, else the installed SSD. It is wrong in
one case: the SSD first in the boot order with a live disk plugged in.

Rejected: "the installed SSD always wins" with a switch file on the pendrive (not a live system).

### 3. Booting the SSD

Ariel's own ESP on the SSD with `EFI/BOOT/BOOTX64.EFI`; **no NVRAM write**; the user sets the
boot order in the firmware, as today. Rejected: `efibootmgr` (needs EFI runtime services, a
firmware write). Not known: whether the board's AMI firmware lists a second ESP on a disk that
has another system's (board case B3; with a whole-disk install there is one ESP).

### 4. The install

Offered from the live system, Settings > Advanced > "Install ArielOS on the SSD". **The
installer lists the internal SSD only** (`nvme*`); another bootable USB disk is made on a PC by
writing the image.

- A blank SSD is offered directly. An SSD with partitions (Bazzite, Windows, an Ariel storage):
  the screen lists them and offers (i) erase the whole SSD, with a second confirmation naming
  what is lost, or (ii) the unpartitioned space at its end, the other partitions never written.
  **No minimum space for games**: the only limit is what the layout needs (the ESP plus the data
  copied); the space left for games is shown before the confirmation. Rejected: shrinking
  another system's file system.
- Copied: the live disk's saves, title metadata, databases and settings, and, ticked by the
  user, its titles and homebrew from `ARIEL-GAMES` into the SSD's `/user/app` and
  `/data/homebrew`. The live disk is never written by the installer.

The helper `ariel-install` (root, the line protocol of `ariel_copy`: `begin`, `progress`,
`end ok` / `end fail <reason>`). An interruption is harmless: the SSD gets `ARIEL/installed` last.

1. Refuse when: a title is running, the target is not `nvme*`, it is the running system's disk,
   one of its partitions is mounted (`/mnt/ext1` is unmounted first), or the space is short.
2. Whole disk: `wipefs -a`, a new GPT. Free space: partitions appended (`sfdisk --append`), the
   others' bytes unchanged (a hash of the table and of each partition's first and last MiB,
   before and after).
3. `mkfs.vfat -F 32` `ARIELBOOT`, `mke2fs -t ext4 -b 4096` `ARIEL-DATA` (the image's block size).
4. The running system file and its `.sha256` copied and checked after a remount (as
   `ariel-update`); `ARIEL/authorized_keys` and the ESP switches that are settings
   (`ARIEL/wgp-fused`) copied, not `ARIEL/no-launcher`.
5. The data copied with its data version (point 6), migrated when the installing system is
   newer; `sync`; `e2fsck -f -n`.
6. `ARIEL/installed` written, `sync`, `end ok`.

The screens are a stepper (the author: "um stepper bem claro e intuitivo"); `main` gives each
step's data and refusals, the look is the UI track's. Steps 1-4 write nothing.

| Step | Shows | From `main` |
|---|---|---|
| 1. Disk | the internal SSD: model, size, what is on it (or "no SSD found") | `system/libs/ssd_state.h` |
| 2. What is on it | its partitions; "erase the whole disk" or "use the free space" (when there is some) | the partition list, the free space |
| 3. What will be done | the layout, what is copied with sizes (titles and homebrew ticked), the space left for games | the plan, computed |
| 4. Confirm | what is lost, by name; a second confirmation when the disk holds partitions | the refusals |
| 5. Installing | progress by stage, no way back | `progress` lines |
| 6. Done | "Turn the console off, remove the USB drive, turn it on", or the failure and what was left untouched | `end ok` / `end fail` |

### 5. Live and installed side by side

| Booted | SSD | What happens |
|---|---|---|
| Live | blank | the formatting guide at start (the PS5's): format as M.2 storage, or leave; the install stays in Settings > Advanced |
| Live | another system, Bazzite | nothing at start; Bazzite's `home/ariel` as today; the install or the format only from Settings, with the confirmations |
| Live | Ariel M.2 storage | its titles at `/mnt/ext1`; the install erases it (two confirmations) |
| Live | installed ArielOS | the SSD is a disk like any other, read only: its titles (`user/app`) at `/mnt/ext1`, playable; the live system keeps its own saves. Settings > Advanced offers **Repair** (the live system's file written to the SSD's ESP, data kept: the PS5's update from USB), **Reinstall** (erase and install: the PS5's reinstall), and backup / restore of the SSD's data (point 6) |
| Installed | (itself) | a live disk plugged in later is a USB drive: its `ARIEL-GAMES` titles listed read only |

No "try or install" question at start. The screen names the running mode ("Live, from USB" /
"Installed, on the SSD") from the bring-up's report. Updates: `ariel-update` as today, aimed at
the running system's ESP; no automatic fallback (recovery = boot the live disk and repair).

### 6. The data version, backup and restore

**The data version.** Every `ARIEL-DATA` carries `system_data/priv/arielos/data-version`: the
layout number of the tree under `user/`, `system_data/`, `data/` (a record in the style of
`wgp_map.h:15-31`: magic, version, size, CRC-32). Today's layout is version 1; a partition
without the file is version 1. A system that changes the layout raises the number and ships the
step `N -> N+1` (`system/libs/data_version.h`, a host test per step). The steps run in order
from the bring-up (after the mount, before the launcher), from the restore and from the
installer. A step works on a copy of what it changes and renames it in; the number is written
last, after a `sync`. **A failed step leaves the data untouched at its old version and the
system says so at start.** Data newer than the system is refused, never opened (the PS5's rule).
Files with their own version (`wgp-map`, `wgp-health`) keep it.

**Backup and restore** (Settings > System > "Back Up and Restore", the PS5's place and words).
One file in `ARIEL/BACKUP/` on a FAT32 / exFAT USB drive or on the live disk's `ARIEL-GAMES`: a
tar archive (owners, modes, links kept) whose first member is a manifest: the backup format's
version, the data version, the system's version, the board id, the date, the user's description,
the size and SHA-256 of the rest.

- **Data only, never titles**: saves (`user/home`), `system_data` (the app databases included),
  the store's own data under `data/`; not `user/app`, not installed homebrew.
- Taken with no title running and after the launcher has closed the databases.
- Restore lists the backups found with date, description and versions; refuses a damaged one and
  one of a newer data version ("update the system first"); after a confirmation writes into a
  new folder, migrates it, checks it, then swaps it in (it needs twice the data's space, said
  before the confirmation). A FAT32 drive refuses a file of 4 GiB or more, with the reason.
- On another board everything is restored; the WGP records carry the board id and read as empty
  there (`wgp_map.h:31`).
- Deviation: the PS5 includes games and apps and ties a restore to the account; Ariel backs up
  data only and has no account.

### 7. Save sizes, the PS5's way

A save has the size its title declared and cannot pass it. A save is made only when the storage
has that whole size free, counting the declared sizes of the saves already made (not the bytes
in use); else the mount answers NO_SPACE_FS with `required_blocks`. A save once made never fails
for want of space on the storage. The same rule in both modes: the storage is the shared
`ARIEL-DATA` on the SSD, the small one on a live disk (about 37 MiB declared per title in the
board's sample, so 4 GiB holds about 110 titles with saves). Beside it, Ariel's own: a reserve
for the system's files, a warning at start when space is low, the saves listed with sizes for
deletion.

`libSceSaveData` work: the library is claimed first (`tools/claims.py`); the block size and the
codes are re-read from a source that is not one emulator's alone before a value is written.

## What does not change

- Nothing is written to the SSD without the user's confirmation on the screen.
- USB drives (`sdk/PROPOSAL-usb-sftp.md`), SFTP, and the Bazzite folder mode for an SSD that is
  neither installed nor formatted (`sdk/PROPOSAL-nvme-games.md`).
- No firmware write; the boot order stays the user's.

## Deviations to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

- The system is installed by the user from a USB disk (the PS5 ships it installed); free space
  beside another system has no PS5 counterpart.
- A live disk: saves and titles on separate partitions, titles played from exFAT.
- A backup holds data only.

## Steps and checks

Each step: a test with a control, `make -C system check` / `os/build.sh test`, a commit, the
review gate (`docs/SESSION-CONTROL.md`). Steps 1-9 are offline.

1. **Tools and facts** (done 2026-12-16, see `TODO/part1-phase6-image.md`; the Windows PC
   answer is the author's observation of a similar card).
   The EFI stub read and patch 0006 written (or the fallback taken);
   `mke2fs`, `mkfs.vfat`, `mkfs.exfat` in the image with `check-image.py` checks and controls;
   whether exfatprogs can resize (it cannot); whether the image's `tar` keeps owners, modes
   and links (it does: Facts, "In the image"); `nvme-disk.py` layouts: blank, Windows-like
   (ESP + NTFS), Bazzite-like, Bazzite with free space (partition tables only; the file systems
   a case needs are written by the QEMU case that uses the layout, as judgement 16 does, from
   step 7 on). With the author, on a Windows PC: what a removable disk with the three
   partitions shows (drive letters, a "format this disk?" prompt).
2. **The live layout** (QEMU): the ESP 256 MiB, the size rule, `ARIEL-GAMES` made on the first
   boot and mounted by the USB rules. Judged: a title written into it from outside the guest is
   listed and read; read only outside a copy; a second boot makes nothing; a first boot cut
   between the table and the format is finished by the next; an old-layout disk is left byte
   for byte (control); the image check's two-copies rule with a control. Found in step 1: every
   disk written from one image file carries the same partition GUIDs, so two live disks of one
   image both match `ariel.bootpart`; to settle here (new GUIDs on the first boot, or the
   ambiguous case taken as the fallback), with a QEMU case of two such disks.
   Split on 2026-12-16: **2a** the layout (`usr/lib/arielos/live-layout`, `os/README/storage.md`,
   "The live disk's games partition"): the system disk's `ARIEL-GAMES` is mounted at a fixed
   slot, `/mnt/usb7` (a choice of this step: one path whatever the drives' arrival order, which
   step 3 needs to find it; the drives keep `/mnt/usb0` upward); `ARIEL-GAMES` gets none below
   64 MiB (a choice); `ARIEL-DATA` is never shrunk and a foreign partition 3 never formatted; partition 3 is made with its area wiped (`sfdisk --wipe-partitions always`) and formatted only while `wipefs --no-act` lists no signature in it (an exFAT `ARIEL-GAMES` is kept, anything else refused).
   **2b** `ariel.bootpart` choosing the system disk, new GUIDs on the first boot, the two-disk
   QEMU case, the author's Windows PC check.
3. **Homebrew, copies and captures on `ARIEL-GAMES`**: how a store's install reaches an exFAT
   folder (no owners, no links: `sdk/PROPOSAL-homebrew-install.md`) is **not designed**: a short
   amendment there first, then the code; "Copy to console" on a live system; the log caps.
4. **The data version** (host tests): version 1 and a test-only step 1 -> 2; a cut at each
   point leaves version 1 whole; a newer tree refused; control: a step that writes the number
   first fails the cut test.
5. **Backup and restore** (`ariel-backup`; QEMU): every file back with owner, mode and link
   target (a tree hash); a damaged archive, a newer version, a 4 GiB file on FAT32 refused; a
   restore cut at each point leaves the old data whole; an old-version backup restored
   migrated; a restore onto a console with other titles keeps the order and last-played of the
   titles present and lists none that is absent (what `appdb.h` does with absent titles' rows
   is not confirmed).
6. **Save sizes** (the library, host tests + one title run): the limit, the creation check,
   NO_SPACE_FS with `required_blocks`; the rule for saves that have no `.blocks` file (to
   settle from the source: counting them at the library's default of 16384 blocks would fill a
   live disk at once).
7. **`ssd_state.h` and format as M.2 storage** (QEMU): each state from a planted table with a
   control; no NVMe write before the confirmation (write counter and image hash; control: a
   confirmed format changes both); `ARIEL-M2` at `/mnt/ext1`; the free-space mode keeps the
   other partitions' bytes.
8. **The install** (QEMU): an install, then a boot with the NVMe only (`ready`, the copied
   saves and titles); both disks in each boot order (the pendrive first: live, with the SSD's
   titles read only; the NVMe first: installed; control: `ariel.bootpart` removed gives the
   fallback and its log line); repair keeps the data; a run killed in each of steps 2-5 leaves
   the live disk booting and the SSD "incomplete"; a non-NVMe and a mounted target refused.
9. **Update on the SSD** (QEMU): `ariel-update` swaps the SSD's file, the live disk's unchanged.
10. **The board, with the author** (the SSD may be erased: "a minha placa está liberada e o SSD
    interno pode ser apagado"): B0 the new live image boots (the 256 MiB ESP on this firmware),
    a title from `ARIEL-GAMES`; B1 format as M.2 storage; B2 a whole-disk install; B3 the
    firmware lists the SSD's ESP; B4 the SSD boots, a title; B5 the live disk booted beside the
    install (repair). Erasing the SSD ends Bazzite on the board: the Bazzite boot of
    `PROPOSAL-nvme-games.md` step 3c was dropped by the author on 2026-12-16 ("não tenho
    pretenção de bootar o Bazzite, os meus arquivos já estão salvos"), and the Bazzite folder
    mode is covered only by QEMU afterwards.
11. **The UI track's screens** on the contracts above: the stepper, Repair / Reinstall, the
    formatting guide, Format as M.2 SSD storage, Back Up and Restore, the save list, the
    low-space and failed-migration notices.

## Decided (2026-12-16, the author)

- The plan as recommended: live and installed, the booted disk is the system, whole disk or
  free space, no firmware write, the install copies the data, `ariel-update` unchanged.
- No minimum space for games ("Existem jogos bem menores").
- A games partition on the live disk a PC can write (the author's model: ArkOS's card layout).
- Backup and restore with a data version; **data only** ("Sem jogos no backup apenas os dados");
  a failed migration leaves the data untouched and the system says so at start.
- The installer lists the internal SSD only ("mudei de ideia! ... deve listar apenas o SSD
  interno"); the installed SSD has no exFAT partition.
- `ARIEL-DATA` on a live disk: 1/16 of the disk, 256 MiB to 4 GiB ("aprovado"; the cap "parece
  bom"); what grows leaves it.
- The ESP 256 MiB, fixed ("ESP de 256MiB aprovada e fixa").
- Save sizes the closest to the PS5 ("Vamos aplicar a abordagem mais próxima do PS5 possível").
- The board's SSD may be erased for the tests.

## Later (the next version, not this plan)

- **Saves as image files** (the PS5's own form: one image per save, of its declared size) kept
  on the games partition, so a live disk has one shared space as the console has (the author,
  2026-12-16: a future improvement). To be measured before it is proposed: a power cut with
  exFAT mounted read-write (QEMU), the mount time per save; it rewrites the folder-based save
  library.
- A/B system slots with an automatic fallback: needs a loader that counts boot attempts; no PS5
  source.
- The image's size on the PC (compressed download, smaller first-boot partitions).
