# Proposal: games on the board's NVMe SSD, beside Bazzite (2026-11-25)

Status: **approved 2026-11-25** (the author, "Prossiga com o plano"): **1A**, **2D** (added the same
day at the author's question, with the folder named `ariel`), **3A** in its 2D form. 2A, 2B and 2C
are not taken. **Step 1 offline done 2026-11-25** (review PASS on safety): the NVMe
and btrfs drivers, `find-label` and the guards, selftest 7b and 19, QEMU judgement 16 with its
`nvmeonly` control (`os/README/kernel-image/kernel.md`,
`os/README/kernel-image/image-and-boot-test.md`). The board read done the same day (2026-11-25,
`docs/BOARD-FACTS/sound-titles-image.md`): Bazzite is one btrfs volume. **Step 3 offline done
2026-11-25**: `usr/lib/arielos/ext0-mount`, selftest check 19 extended, QEMU
judgement 16 on real btrfs volumes shaped like Bazzite's (the builder gained `btrfs-progs`;
`os/README/storage/ssd.md`, "Games on the board's SSD"). **Step 4 offline done 2026-11-25** (review
PASS): the launcher's `/mnt/ext0` roots (`shell/launcher/register.h`, `shell/reg_usb_test`).
**Step 3b offline done 2026-11-25** (its review failed, the four findings fixed the
same day in "ArielOS: ext0-write refuses before any conversion; skip_balance; the notreelog
control", review of the fix pending): `usr/lib/arielos/ext0-write`, `ariel_copy`'s
target `ext0` (`--ext0-write`), QEMU judgement 17 with its controls (`os/README/storage.md`,
"Copying a game onto the SSD"). The fix: `begin` reads the superblock's raw flags and the
volume's sysfs answers and refuses, before any read-write mount, a volume the mount would convert
or resume work on (no valid free space tree, no zstd, `BIG_METADATA` missing, more than one
device, a paused balance, a replace target, quotas); `skip_balance` joins the options; `end`
compares the raw flags; the read-only view is moved into place already read only; a control
shows the kill mid-copy without `notreelog` leaves a log. The second review's findings, fixed
2026-11-25 (review pending): `begin` also refuses a `btrfs.*` property on `home`'s root folder or
on `ariel` (read on the read-only mount), `cache_generation` not 0, and `uuid_tree_generation`
not equal to `generation`; `end` compares those too; the `notreelog` control runs the same kill
with `commit=600` with and without `notreelog`; the relocation recovery is a named limit (step
3b below). The kernel's answer (6.18.62): neither `remount,rw` nor a second
read-write mount beside step 3's works (one superblock; `nologreplay` is kept and refused with
`rw`: `fs/btrfs/super.c:2188-2189, 2091-2093, 2034-2040, 1515-1524, 692-693`), so `begin` unmounts
step 3's two mounts and mounts `home` afresh, binding only `ariel` out of it. One option added to
Amendment 1's safe list, `notreelog` (no bit on disk, `super.c:467-472`; an fsync commits,
`tree-log.c:7520-7521`), so a power loss mid-copy leaves no log to replay (seen in QEMU).
**Step 3b passed its review 2026-12-01** (the third review: FAIL on one finding, `end` exiting 0
after a failed `chown`, fixed in the 2026-12-01 commit with a QEMU control; the re-review PASS). Not yet on the
board (step 3c). **Amendment 2 approved 2026-11-25** ("Aprovado prossiga"): the SSD at
`/mnt/ext1`, the PS5's M.2 path; every `ext0` name above is now `ext1` (`ext1-mount`,
`ext1-write`, `ariel_copy ... ext1`).

Asked by the author on 2026-11-25 for the first release: games load from the board's NVMe SSD,
which is much faster than a USB drive. Only games: installing ArielOS itself on the SSD is a later,
separate feature (the author: "a sensitive feature, implemented in the future"). Bazzite stays
on the SSD as the second boot entry, and this system MUST NOT damage it.

## Why

Today games come from the system disk's data partition (`/data`) or from USB drives
(`sdk/PROPOSAL-usb-sftp.md`). The author measured on the board that USB loading is much slower
than the SSD. That is a visual judgement; no number is recorded yet (step 5 measures it). The
board's SSD is not visible to ArielOS at all.

## Facts (read 2026-11-25)

| Fact | Source |
|---|---|
| The image's kernel has no NVMe driver, on purpose: "the Bazzite install on the board's NVMe can never be seen, so never written, by this system (the author's terms, 2026-11-10)" | `os/kernel/arielos.fragment:127-129`; `os/README/kernel-image/kernel.md:26-28`; `os/README/board.md:9` |
| The SSD: Silicon Motion SM2263 (`126f:2263`), driven by `nvme` on Bazzite; Bazzite is installed on it | `docs/BOARD-FACTS/sound-titles-image.md:181` |
| The M.2 slot is PCIe 2.0 x2 | `docs/BOARD-FACTS/community-and-milestones.md:57` |
| The SSD's partition table and free space under Bazzite are **not recorded** | none: step 1 reads them |
| The bring-up finds its own two partitions by label (`ARIELBOOT`, `ARIEL-DATA`) with `blkid -L`, and the first-boot grow resizes the partition of the disk that holds `ARIEL-DATA` | `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup:15-16, 52-75, 95-104` |
| USB hotplug mounts only `sd*` devices (`mdev.conf`: `sd[a-z]+[0-9]*` -> `usb-mount`); an NVMe device is named `nvme0n1p<N>`, so it is never handed to `usb-mount` | `rootfs-overlay/etc/mdev.conf:1`; `sdk/PROPOSAL-usb-sftp.md` 2 |
| The image already has ext4 built in | `os/kernel/arielos.fragment:93-95` |
| On the PS5, extended storage is `/mnt/ext0`, and titles installed on it keep the `/user/app/` shape | `research/storage-layout-spec.md:58` (level 4: ps5-pkg-manager; title H names `/mnt/ext<N>`) |
| ShadowMountPlus's default roots include `/mnt/ext0` and `/mnt/ext1`; Ariel left them out because "the image has no extended storage" | `shell/launcher/register.h:16-19` (its `include/sm_paths.h:25-45`) |

## Options

### 1. Seeing the SSD

| | Option | For | Against |
|---|---|---|---|
| **A** (taken) | `CONFIG_BLK_DEV_NVME=y`, with guards: the bring-up and the grow refuse any `nvme*` disk for `ARIELBOOT` / `ARIEL-DATA`; nothing mounts an NVMe partition except as point 2 says, and never for writing (2D). `check-image.py` checks the driver and the guards, each with a control | The driver is the kernel's own (G2, native hardware); the guards keep Bazzite's partitions untouched | Reverses the author's 2026-11-10 term: the author's explicit approval is needed |
| B | No driver; games stay on USB | No risk to Bazzite | The author's request is not met |

### 2. Where Ariel's games live on the SSD

| | Option | For | Against |
|---|---|---|---|
| A (first recommended, not taken) | **A partition of its own**, ext4, labelled `ARIEL-GAMES`, made by the author **from Bazzite** with Bazzite's own partition tool (shrink Bazzite's file system, then create the partition in the freed space) | ArielOS never writes outside its own partition, and holds no partitioning step for the NVMe; Bazzite's tools resize Bazzite's file system | The author does a one-time step on Bazzite, with its own risk (a resize); the free space needed is not known yet (step 1) |
| B | A folder inside Bazzite's file system (needs `BTRFS_FS` if Bazzite uses btrfs: not checked) | No partition change | ArielOS writes into another system's file system: one bug can damage Bazzite. Rejected |
| C | An ext4 image file inside Bazzite's file system, loop-mounted | No partition change | The same risk as B, plus a slower path. Rejected |
| **D** (taken) | **Bazzite's own file system, read only.** The games sit in a folder named `ariel` in Bazzite's storage (where exactly: step 1 reads the layout), copied there from Bazzite (since Amendment 1: by ArielOS's own copy). ArielOS mounts that file system read only, with nothing replayed at mount (on btrfs: `ro,rescue=nologreplay`), and never writes to it (since Amendment 1: only into `ariel/` during a copy) | No resize, no new partition: Bazzite's free space is used as it is; ArielOS writes nothing on the SSD | Games are copied from Bazzite, not from ArielOS (SFTP cannot write there). Needs Bazzite's file system driver (btrfs, if step 1 confirms it); a compressed file system costs CPU per read (step 5 measures it) |

### 3. The mount point and the launcher's roots

| | Option | For | Against |
|---|---|---|---|
| **A** (taken, in its 2D form) | The `ariel` folder shown at **`/mnt/ext1`** (the PS5's M.2 expansion SSD path; first approved as `/mnt/ext0`, the USB extended storage path, changed by Amendment 2), read only, `nosuid,nodev`, by the bring-up when the folder exists (Bazzite's file system mounted read only out of sight, the folder bound there; 2A's form would have been a read-write `ARIEL-GAMES` partition). The launcher adds ShadowMountPlus's `/mnt/ext1` roots back (`register.h`, as `sm_paths.h:33, 44` list them) | The PS5's own path for its M.2 expansion SSD (Amendment 2); the store and the scan already know it | A layout `/mnt/ext1/...` to document for the author's copies |
| B | Bind it under `/data/homebrew` | No launcher change | Hides two disks behind one path, which the PS5 does not do |

Without the folder, the system boots as today and says so once (`ARIEL-REPORT: ext1 none`).
Copying games in: by ArielOS's `ariel_copy` (Amendment 1, E1); 2D as first approved copied from Bazzite.

## What does not change

- Bazzite's partitions, its ESP and its boot entries. The firmware's boot order stays as the
  author set it.
- Saves, users and system data stay on `ARIEL-DATA` (the pendrive).
- USB drives keep their rules (`sdk/PROPOSAL-usb-sftp.md`).

## Deviation to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

On the PS5, the internal SSD holds the system and the games (`/user`). Here the system and the
saves stay on the pendrive; the SSD is the M.2 expansion storage at `/mnt/ext1` (Amendment 2) until ArielOS is installed
on it (a later feature).

## Steps and checks

1. **The drivers and their guards (offline + one read on the board).** The fragment (NVMe, and
   btrfs), the bring-up guards, `check-image.py` checks with controls (a driver missing, a guard
   removed), QEMU with an emulated NVMe disk holding fake `ARIELBOOT` / `ARIEL-DATA` labels: the
   system must not take it. Nothing on the NVMe is mounted in this step. On the board, over SSH
   and read only: `lsblk -f` and `blkid` record the SSD's partitions and file systems in
   `docs/BOARD-FACTS`.
2. ~~The author makes the `ariel` folder from Bazzite~~ **Replaced by Amendment 1 (E1,
   2026-11-25):** the folder is made and filled by ArielOS's own copy (steps 3b and 3c).
3. **The mount**, read only with nothing replayed, the `ariel` folder at `/mnt/ext1`, with a QEMU
   test and controls (a disk with the folder: shown; without it: `ext1 none`; a write to
   `/mnt/ext1` refused; the device's write counter unchanged by the mount).
   Decided by the main session (2026-11-25): the folder is `ariel` at the **top of the `home`
   subvolume** (Bazzite's `/home/ariel`), so no Bazzite user has to be picked. Done offline
   (2026-11-25): the bring-up's step 2b, only once the system's own disk is taken, runs
   `usr/lib/arielos/ext1-mount`. Candidates: the btrfs file systems on `nvme*` devices
   (`blkid -c /dev/null -t TYPE=btrfs -o device`); each probed with
   `ro,rescue=nologreplay,subvol=home,nosuid,nodev` (works only where `home` is a subvolume,
   `fs/btrfs/super.c:1207-1211`); exactly one is used, none or several give `ext1 none`. Its
   `home` at `/run/ariel/ext1-home` (0700), its `ariel` folder (never a symbolic link) bound at
   `/mnt/ext1` and remounted `ro,nosuid,nodev`; PID 1 unmounts both at the shutdown. Report:
   `ARIEL-REPORT: ext1 <device> home/ariel ro`, or `ARIEL-REPORT: ext1 none (<reason>)`, and then
   `/mnt/ext1` does not exist. Kernel 6.18.62: the option is `rescue=nologreplay`
   (`super.c:187, 600-602`), refused without `ro` (`super.c:693`, `check_ro_option`); a replay
   would write (`disk-io.c:3661-3663`). Nothing mounts the SSD read-write in this step.
4. **The launcher's roots** for `/mnt/ext1` (`register.h`, `reg_usb_test`-style test with a
   control).
5. **Measured on the board:** the same title's load from USB and from the SSD (time to first flip,
   bytes read in the first seconds, the method of `docs/BOARD-FACTS/sound-titles-image.md`
   "Title A's start on ArielOS"), recorded with the run ids.

## Amendment 1 (2026-11-25): copying games onto the SSD from ArielOS

Status: **approved 2026-11-25** (the author: "Prossiga"): **E1**. Asked by the author the same day: the
author does not want to boot Bazzite to copy games, and asked whether ArielOS's own copy can put a game
on the SSD. This changes 2D's "ArielOS never writes to the SSD".

### Facts (read 2026-11-25)

| Fact | Source |
|---|---|
| Bazzite's volume: subvolumes `root`, `home`, `var`; `/home` is `subvol=home` with `compress=zstd:1`; one user, uid / gid 1000, home mode 0700; 121.7 GiB free; features `block_group_tree compress_zstd extended_iref free_space_tree no_holes skinny_metadata`, `space_cache=v2` | `docs/BOARD-FACTS/sound-titles-image.md`, "The board's NVMe SSD as ArielOS sees it" (a read-only mount, 0 sectors written) |
| `ariel_copy` copies a title into a staging folder `.copy-<titleId>`, fsyncs every file, compares lengths, syncs, then renames; a power loss leaves only the staging folder, which `sweep` removes. A drive is made writable for the copy by a helper, `P <N> begin` / `P <N> end` | `shell/ariel_copy.c:1-25` |
| That helper (`usr/lib/arielos/usb-write`) is named by `ariel_copy` but not in the image yet | `shell/ariel_copy.c:12, 95`; the image's `usr/lib/arielos/` |
| A read-write mount sets on disk only `MIXED_BACKREF` (always), `COMPRESS_ZSTD` (with `compress=zstd`) and `BIG_METADATA` (nodesize > page size); this volume already has zstd, and any kernel that mounts it today (`block_group_tree`: 6.1 or later) knows all three. With no `space_cache` option the free space tree follows the on-disk bit; `nospace_cache` / `space_cache=v1` are refused on a volume with the free space tree or the block group tree; `clear_cache` rebuilds the free space tree (no new bit, a whole tree rewritten). Other feature writers are ioctls, sysfs, quotas, verity, new RAID profiles and the `btrfs.compression=lzo` property, none a mount. Safe options: `rw,subvol=home,space_cache=v2,compress=zstd:1,noatime`; never `clear_cache`, `nospace_cache`, `space_cache=v1`, `usebackuproot`, `rescue=*`; copy without `btrfs.*` xattrs | kernel 6.18.62 `fs/btrfs/disk-io.c:3162-3256` (`btrfs_check_features`, bits stored at :3255), `:3035-3066, 3102-3117`; `super.c:690-708, 769-772`; `props.c:328-330` |
| A read-write mount also changes or resumes, beyond the bits above (review of 3b): `space_cache=v2` builds a free space tree and sets `FREE_SPACE_TREE` / `_VALID` (compat_ro 0x1 / 0x2) on a volume without one, and rebuilds one not valid; it resumes a paused balance (convert filters included) unless `skip_balance`, a started or suspended device replace whose target (devid 0) is present, and a qgroup rescan. Each is visible before the mount: the superblock's `compat_ro_flags` (`0x100B4`), `incompat_flags` (`0x100BC`), `nodesize` (`0x10094`) and `num_devices` (`0x10088`); on a read-only mount `/sys/fs/btrfs/<uuid>/exclusive_operation` (`balance paused`), `devinfo/<devid>`, `qgroups/` | `super.c:236, 530-532, 569-570`; `disk-io.c:3042-3046, 3103-3111, 3121, 3125, 3131, 3185-3199, 3576, 3654`; `volumes.c:4779-4807, 4790-4793, 4813-4878`; `dev-replace.c:72, 172, 1189-1218`; `qgroup.c:433-443, 4124-4133`; `sysfs.c:1263-1300, 2205-2233, 2626-2652`; `include/uapi/linux/btrfs.h:298, 308, 317, 321, 327`; `btrfs_tree.h:667-705` |
| And (second review of 3b): a new inode inherits its parent's `btrfs.*` properties, and `btrfs.compression=lzo` sets `COMPRESS_LZO` when applied (seen read only: the extended attributes of `home`'s root folder and of `ariel`, busybox `getfattr`); a v1 space cache is cleaned and `cache_generation` (`0x1022B`) set to 0 when it is not 0; the UUID tree is rescanned when `uuid_tree_generation` (`0x10233`) differs from `generation` (`0x10048`), created when missing. Not visible read only with the image's tools: a relocation to recover (only after a balance or shrink that crashed mid-way; Bazzite's next mount recovers it the same way). Harmless housekeeping: orphan cleanup and dead-root drops, `discard=async` on an SSD | `inode.c:6729`; `props.c:328-330, 377-386, 388-450`; `free-space-cache.c:4102-4104, 4128-4150`; `disk-io.c:3032, 3080-3091, 3097, 3115-3116, 3133-3140, 3565-3567, 3688-3692, 3703-3705`; `transaction.c:1976-1981`; `super.c:530-532, 792-797`; `btrfs_tree.h:667-711` |
| A log to replay (an unclean shutdown): the superblock's `log_root` (`__le64`, struct offset 96, disk byte `0x10060`; the superblock at 64 KiB, magic `_BHRfS_M` at `0x10040`) is not 0. A mount replays it unless `nologreplay` is set, and even a plain read-only mount then writes the superblock | `include/uapi/linux/btrfs_tree.h:680, 725`; `fs/btrfs/accessors.h:834`; `fs.h:72`; `disk-io.c:2037-2087` (`btrfs_commit_super` at :2080-2084), `:3661-3668` |

### Options

| | Option | For | Against |
|---|---|---|---|
| **E1** (recommended) | **Writable only during a copy.** A helper `ext1-write begin` mounts `subvol=home` read-write at a hidden folder (only for the copy), `end` syncs and unmounts it, and the read-only view stays at `/mnt/ext1`. `ariel_copy` gains the target `ext1` and writes only inside the `ariel` folder at the top of the `home` subvolume (Bazzite's `/home/ariel`, the folder step 3 shows; the helper makes it when it is missing). The folder and the copied files are owned by the user whose folders fill the `home` subvolume when they all share one uid / gid (on the board: 1000), so Bazzite's user can move or delete them; otherwise by root, readable by all. The helper refuses when the volume's log needs a replay (Bazzite not shut down cleanly: boot Bazzite once) and when a feature would change (checked before and after, from `/sys/fs/btrfs/<uuid>/features`) | No Bazzite boot to copy a game; the same copy model as USB drives; btrfs writes copy-on-write, so a power loss mid-copy leaves the old tree whole | ArielOS writes to Bazzite's volume; the 2D promise becomes "only into `ariel/`, only during a copy" |
| E2 | Keep 2D as approved: copies only from Bazzite | ArielOS never writes to the SSD | A Bazzite boot for every new game |
| E3 | Mount `home` read-write all the time | Simplest | Every bug of any program could write there. Rejected |

### Steps (E1), after step 3

- **3b. The helper and the target.** The kernel sources for the two open facts above, cited; the
  helper with its guards; `ariel_copy ... ext1`; a QEMU test on a real btrfs volume shaped like
  Bazzite's (`root`, `home`, `var`, `compress=zstd:1`, the same features; the builder needs
  `btrfs-progs`): a copy lands in `home/ariel/<titleId>` (Bazzite's `/home/ariel/<titleId>`) owned by the user, nothing else
  in the volume changes (a file list with sizes and the features compared), the view is read only
  again after `end`; controls: a volume with a log to replay (a stand-in made dirty in QEMU: written, fsync'ed, the guest killed before the commit, `log_root` at `0x10060` seen non-zero) refused by the helper and still mounted with no replay by step 3 (0 sectors written; the same boot with `rescue=nologreplay` dropped must write: the control the review of step 3 asked for), a write outside `ariel/`
  refused, a pulled power (QEMU killed mid-copy) leaves only `.copy-*`, removed by `sweep`.
  Accepted, named limit (second review): a relocation to recover (`disk-io.c:3097`) is not
  detectable read only with the image's tools and `btrfs-progs` is not added to the image for
  it; it exists only after a balance or shrink of Bazzite's volume crashed mid-way, a paused
  balance is already refused, and the kernel's own next read-write mount (Bazzite's) does the
  same recovery. Also done by the read-write mount and accepted as harmless: orphan cleanup and
  dead-root drops (`disk-io.c:3080-3091, 3703-3705`), `discard=async` on an SSD
  (`super.c:792-797`). Details: `os/README/storage/ssd.md`, "What a read-write mount still does".
- **3c. On the board, with the author:** one game copied from the USB disk to the SSD, then
  Bazzite booted once to see that it starts normally and shows the files. The copy was done on
  2026-12-03; the Bazzite boot was dropped by the author on 2026-12-16 (their files are saved,
  and `PROPOSAL-ssd-install.md` step 10 may erase the SSD).

### To decide

1. E1 (copies from ArielOS, writes only into `ariel/` during a copy) or E2 (keep 2D).

## Amendment 2 (2026-11-25): /mnt/ext1, the M.2 path

Status: **approved 2026-11-25** (the author: "Aprovado prossiga"). 3A's mount point changes from
`/mnt/ext0` to `/mnt/ext1`; nothing else of 2D, 3A or E1 changes.

### Facts (read 2026-11-25)

| Fact | Source |
|---|---|
| On the PS5, `/mnt/ext0` is the USB extended storage and `/mnt/ext1` the M.2 expansion SSD: ShadowMountPlus's default roots label `/mnt/ext0/...` "Extended Storage" and `/mnt/ext1/...` "M.2 Drive", and its path helper counts `/mnt/ext0` as USB storage | level 4: ShadowMountPlus `3530d8d`, `include/sm_paths.h:30-33`, `src/sm_path_utils.c:36-41` |
| The scene's installers and mounters use the same split: `/mnt/ext1` for the M.2 drive | level 4: phantomptr/ps5upload `payload/include/install_guard.h`; leolobato/playden-ps5 `install_volumes.cpp`; quer3q/kraken-mount |
| Sony separates USB extended storage, which cannot run PS5 games, from M.2 expansion storage, which can | Sony's PS5 support pages (extended storage, M.2 SSD) |
| The board's SSD is an M.2 drive (PCIe 2.0 x2) that games are loaded from | `docs/BOARD-FACTS/community-and-milestones.md:57`; this proposal |

### The change

The `ariel` folder is shown at **`/mnt/ext1`**, read only, `nosuid,nodev`, as 3A described it for
`/mnt/ext0`. The image's names follow: `usr/lib/arielos/ext1-mount`, `usr/lib/arielos/ext1-write`,
`/run/ariel/ext1-*`, the report `ARIEL-REPORT: ext1 ...`, `ariel_copy`'s target `ext1` (option
`--ext1-write`). The launcher's roots become ShadowMountPlus's `/mnt/ext1` entries
(`include/sm_paths.h:33` and `:44`, in its order); `/mnt/ext0` is left out (the image has no USB
extended storage: USB drives are `/mnt/usb<N>`, `sdk/PROPOSAL-usb-sftp.md`), and `reg_in_tree`
takes `/mnt/ext1` and below only. `/mnt/ext0` stays unused.

### To decide

1. Show the SSD at `/mnt/ext1` (the PS5's M.2 path) instead of `/mnt/ext0` (USB extended
   storage). **Approved.**

## Decided (2026-11-25)

1. Seeing the SSD: **1A**, the NVMe driver with guards; the author's 2026-11-10 rule is lifted
   for reading, and since Amendment 1 (E1) for writing only into the `ariel` folder during an
   `ariel_copy`.
2. Where the games live: **2D**, a folder named `ariel` in Bazzite's storage, read only.
3. Mount point: **3A**, `/mnt/ext1` since Amendment 2 (first `/mnt/ext0`).
