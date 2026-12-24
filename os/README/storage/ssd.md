# ArielOS image, games and storage: Games on the board's SSD and copying a game onto it (the read-write mount's limits, the fresh mount, the checks)

Part of [the games and storage document](../storage.md).

## Games on the board's SSD (sdk/PROPOSAL-nvme-games.md step 3)

The board's NVMe SSD holds Bazzite, and ArielOS reads games from Bazzite's own storage, read
only. Games get there by ArielOS's own copy, from a USB drive (step 3b,
`sdk/PROPOSAL-nvme-games.md` Amendment 1; its helper makes the folder, `/home/ariel` in Bazzite,
the top of the `home` subvolume, when it is missing): no Bazzite boot is needed (next section,
"Copying a game onto the SSD"). From Bazzite the same folder can be filled by hand (`/home/ariel`,
then one dump folder per title inside it, `/home/ariel/<titleId>/` with `eboot.bin` and
`sce_sys/param.json`). The launcher lists `/mnt/ext1`'s titles (step 4, `shell/launcher/register.h`).

| What | Where on the board |
|---|---|
| Bazzite's `/home/ariel` (the `ariel` folder at the top of its btrfs `home` subvolume) | `/mnt/ext1`, read only, `nosuid,nodev` (the PS5's M.2 expansion SSD path, Amendment 2) |
| Bazzite's `home` subvolume, mounted out of sight | `/run/ariel/ext1-home`, read only (mode 0700) |
| What happened | one line `ARIEL-REPORT: ext1 nvme0n1p3 home/ariel ro`, or `ARIEL-REPORT: ext1 none (<reason>)`, in `/run/ariel/init.log` and `ARIEL/boot.log` |

Without the folder (or with any reason in the `none` line) nothing of the SSD stays mounted and
`/mnt/ext1` does not exist. Nothing in ArielOS writes to the SSD at boot; only a copy does (next
section), and only into the `ariel` folder.

How the image does it: the bring-up's step 2b runs `usr/lib/arielos/ext1-mount`, only once the
system's own disk is taken (a boot that could not tell its own disk leaves the SSD alone):
- the candidates are the btrfs file systems `blkid -c /dev/null -t TYPE=btrfs -o device` finds on
  `nvme*` devices only; a btrfs volume on a USB disk is never used;
- each is mounted `ro,rescue=nologreplay,subvol=home,nosuid,nodev` at a probe folder and unmounted
  again; the mount works only where `home` is a subvolume (`fs/btrfs/super.c:1207-1211`,
  `mount_subvol`; the path is taken from the volume's top level). Exactly one such volume is used;
  none or several: `ext1 none` with the reason;
- `rescue=nologreplay`: a log left by an unclean Bazzite shutdown is not replayed, since a replay
  writes (`fs/btrfs/disk-io.c:3661-3663`); the option's name `super.c:187, 600-602`; the kernel
  refuses it without `ro` (`super.c:693`, `check_ro_option`, "nologreplay must be used with ro
  mount option"). Kernel 6.18.62, the build's own tree;
- the chosen volume's `home` at `/run/ariel/ext1-home`, its `ariel` folder (a real folder, never a
  symbolic link) bound at `/mnt/ext1` and the bind remounted `ro,nosuid,nodev`;
- PID 1's shutdown unmounts `/mnt/ext1`, then `/run/ariel/ext1-home` (`os/init/init.c`).

The kernel needs nothing new: `BTRFS_FS` and the zstd decompressor are on since step 1
(`kernel/arielos.fragment`); `subvol=` and `rescue=` are the driver's own options
(`super.c:241`, `super.c:249`).

Checks:
- selftest check 19 (`image/disk-guard-test.sh`): `ext1-mount` on a fake `blkid`, `mount` and
  `umount`: a volume with `home/ariel` on both `sdb` and `nvme0n1p3` gives `nvme0n1p3`, every
  btrfs mount with the read-only options and `sdb` never mounted; only `sdb`, two NVMe volumes, no
  `home`, no `ariel` folder and `ariel` a symbolic link each give `none` and leave nothing mounted.
  Controls: the `nvme*` filter widened mounts `sdb`; `ro` taken out of the options fails the
  read-only judgement.
- QEMU judgement 16 (`image/qemu-test.sh`), on real btrfs volumes shaped like Bazzite's
  (subvolumes `root`, `home`, `var`, a 0700 home owned by uid 1000, written by the guest's driver
  with `compress=zstd:1`; the builder gained `btrfs-progs` for `mkfs.btrfs`, `docker/Dockerfile`).
  Judged in boot `nvme`: the `ext1 nvme0n1p3` line; `/mnt/ext1` lists the title and its compressed
  files read back whole; the only NVMe mounts are the two, `ro` and `rescue=nologreplay`; a write
  to either is refused (EROFS); the NVMe's sectors written (`/sys/block/nvme0n1/stat`, 7th field)
  0; the NVMe image byte for byte unchanged. Boots `noext` (no `ariel` folder), `twovol` (two NVMe
  volumes with `home`) and `usbbtrfs` (the volume on a USB disk, no NVMe) give `none`, mount
  nothing, write nothing. Controls: the preparation boot's writes move the NVMe counter and change
  the images' hashes; its read-write mount line fails the mount judgement; the same write to
  `/tmp` succeeds; the `nvmeonly` boot (no system disk) leaves the SSD alone.

Result 2026-11-25, without the board: `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 121 PASS (was
99); `selftest` 0 failures, 0 skipped, check 19 16 checks (6 controls) under the image's busybox,
`check-image.py` 73 checks (`ext1-mount` present and executable).

Known difference from the board's volume: the stand-ins have no `block_group_tree` (bookworm's
btrfs-progs 6.2 cannot make it). Not judged offline: the board's own volume (step 3 on the board,
with the author).

## Copying a game onto the SSD (sdk/PROPOSAL-nvme-games.md step 3b)

Today, over SSH (the launcher's copy screen is the UI track's, later): plug the USB drive with the
dump folder (exFAT or FAT32, NTFS too: the source is only read), log in, and run

```
/system/ariel/shell/ariel_copy copy /mnt/usb0/homebrew/PPSA01234 ext1
```

(the folder as `ls /mnt/usb0` shows it; any folder with `eboot.bin` and `sce_sys/param.json`, on
a USB drive or in `/user/app`). It prints its progress and ends with `end ok <bytes> <files>`; the
game is then at `/mnt/ext1/<titleId>` (Bazzite's `/home/ariel/<titleId>`), owned by Bazzite's
user (uid 1000 on the board), so Bazzite can move or delete it. `ariel_copy move ... ext1` moves
it (the source deleted after), `ariel_copy delete /mnt/ext1/<titleId>` deletes it from the SSD,
`ariel_copy sweep` removes what an interrupted copy left (`.copy-*`). If it ends with
`end io 0 ext1-write begin: exit 1`, the line before says why; the usual one: `has a log to
replay ... Bazzite was not shut down cleanly; boot Bazzite once, then copy`.

The SSD is writable only during a copy (`usr/lib/arielos/ext1-write begin` / `end`, run by
`ariel_copy` around its writes):

| | Before and after a copy (step 3) | During a copy |
|---|---|---|
| `/mnt/ext1` | `home/ariel` read only | `home/ariel` read only (bound at a 0700 `/run/ariel/ext1-stage`, made `ro` there, then moved: never writable for an instant) |
| `/run/ariel/ext1-home` | `home`, `ro,rescue=nologreplay` | not mounted |
| `/run/ariel/ext1-rw` | absent | `home/ariel` only, read-write: the copy's target |

What `begin` checks first, refusing with a named reason before anything is mounted read-write: no
other copy open; the device is the one step 3 chose (`/run/ariel/ext1-device`), an NVMe device;
step 3's mounts are the only ones of it. Then the superblock as on the disk (4 KiB at 64 KiB, read
with `dd iflag=direct`, past the page cache; the fields of `struct btrfs_super_block`,
`include/uapi/linux/btrfs_tree.h:667-711`), so that a read-write mount has nothing to replay,
resume or set:

| Field (disk byte) | Wanted | What a read-write mount would do otherwise (kernel 6.18.62) |
|---|---|---|
| magic (`0x10040`) | `_BHRfS_M` | (not a btrfs superblock) |
| `log_root` (`0x10060`) | 0 | replay the log, writing (`disk-io.c:3661-3668`): boot Bazzite once |
| `num_devices` (`0x10088`) | 1 | (Bazzite's volume is one device; only that shape is written) |
| `compat_ro_flags` (`0x100B4`) | `FREE_SPACE_TREE` and `_VALID` (0x3, `include/uapi/linux/btrfs.h:298, 308`) | `space_cache=v2` (`super.c:530-532`) builds the tree and sets the bits (`disk-io.c:3103-3111`); a tree not valid is rebuilt (`:3042-3046`) |
| `incompat_flags` (`0x100BC`) | `MIXED_BACKREF`, `COMPRESS_ZSTD`, and `BIG_METADATA` when `nodesize` (`0x10094`) is over 4 KiB (0x1, 0x10, 0x20, `btrfs.h:317, 321, 327`) | `btrfs_check_features` adds them to the superblock it writes (`disk-io.c:3185-3199`, stored at `:3255`) |
| `cache_generation` (`0x1022B`: after the 98-byte `dev_item` and the 256-byte label) | 0 | a v1 space cache is active when it is not 0 (`free-space-cache.c:4102-4104`); `space_cache=v2` clears `SPACE_CACHE` (`super.c:530-532`), so the mount cleans the v1 cache and sets it to 0 (`disk-io.c:3032, 3115-3116`, `free-space-cache.c:4128-4150`, `transaction.c:1976-1979`) |
| `uuid_tree_generation` (`0x10233`) | equal to `generation` (`0x10048`) | the mount compares the two (`disk-io.c:3565-3567`) and rescans the UUID tree when they differ (`:3688-3692`); equal, each commit keeps them equal (`transaction.c:1980-1981`), and a UUID tree exists (the bit that updates it needs one, `disk-io.c:3565`), so none is created (`:3133-3140`) |

Then the volume's sysfs answers on a read-only mount (step 3's, or one made for the moment):
`exclusive_operation` `none` (a balance paused by a shutdown is loaded as `balance paused` by
every mount, `disk-io.c:3576`, `volumes.c:4813-4878`, and a read-write mount resumes it with its
convert filters, `disk-io.c:3121` -> `volumes.c:4779-4807`); no `qgroups` folder (made when the
volume has a quota tree, `disk-io.c:2260-2264, 3654`, `qgroup.c:433-443`, `sysfs.c:2626-2652`; a
read-write mount resumes a qgroup rescan, `disk-io.c:3131` -> `qgroup.c:4124-4133`); `devinfo`
one device, not devid 0 (a device replace's target has devid 0, `dev-replace.c:72, 172`, and is
listed there when present, `sysfs.c:2205-2206, 2219-2233`; a read-write mount resumes a replace
only with its target present, `disk-io.c:3125` -> `dev-replace.c:1189-1218`). On the same
read-only mount, no `btrfs.*` property (busybox's `getfattr -h -d`, in the image, which lists
every extended attribute name) on the root folder of `home` nor on `ariel` when it exists: a new
file or folder inherits its parent's properties (`fs/btrfs/inode.c:6729` -> `props.c:388-450`),
and the kernel's one property, `btrfs.compression` (`props.c:377-386`, inheritable), set to `lzo`
sets `COMPRESS_LZO` in the superblock when it is applied (`props.c:328-330`). Every `btrfs.*` name
is refused, not only `lzo`: any value changes how the copy is stored, and those two folders are
every parent a new inode of the copy has. Last, `/mnt/ext1`
not busy (no title running from it). Then it records the volume's features
(`/sys/fs/btrfs/<uuid>/features`) and the superblock's three flag words, unmounts step 3's two
mounts, mounts `home` afresh with
`rw,subvol=home,space_cache=v2,compress=zstd:1,noatime,notreelog,skip_balance,nosuid,nodev`
(never `clear_cache`, `nospace_cache`, `space_cache=v1`, `usebackuproot`, `rescue=*`;
`skip_balance`, `super.c:236, 569-570`, keeps a paused balance paused, `volumes.c:4790-4793`),
compares the features, makes `ariel` when it is missing (0755, owned by the owner of the user
folders at the top of `home` when they share one uid / gid, else root), and binds only `ariel`
read-write at `/run/ariel/ext1-rw` and read only at `/mnt/ext1`: nothing else of the volume is
reachable. `end` writes the volume back (`sync -f`, no other drive waited for), gives the folders new since `begin` (the copied titles) to that owner
(`chown -R`, no other path), compares the features, unmounts and runs `ext1-mount` again (step 3's
state), compares the features once more, and reads the superblock again past the page cache:
`compat_flags`, `compat_ro_flags`, `incompat_flags` (24 bytes from `0x100AC`) equal to `begin`'s,
`log_root` 0, `cache_generation` equal to `begin`'s (0), and `uuid_tree_generation` equal to
`generation` again (the two move together at each commit, so the relation is what `begin`
recorded, not the numbers). A difference, or a state it cannot restore, is a loud failure (stderr, an
`ARIEL-EXT1: FAIL` line in the kernel log, exit 1) and blocks every other copy until a reboot.

### What a read-write mount still does (accepted, named limits)

- **Relocation recovery** (`disk-io.c:3097`, `btrfs_recover_relocation`): not detectable read only
  with the image's tools, and `btrfs-progs` is not added to the image for it. A relocation to
  recover exists only after a balance or a shrink (`btrfs filesystem resize`) of Bazzite's volume
  crashed mid-way; a paused balance is already refused above (`balance paused`); and the kernel's
  own next read-write mount of the volume, Bazzite's, does the same recovery.
- **Orphan cleanup and dead-root drops** (`disk-io.c:3080-3091`, `btrfs_find_orphan_roots`,
  `btrfs_cleanup_fs_roots`, `btrfs_orphan_cleanup`; the cleaner woken for unfinished drops,
  `:3703-3705`): files Bazzite deleted while open and subvolumes it deleted, finished as Bazzite's
  own next mount would; no feature bit, no file of Bazzite's that still has a name.
- **`discard=async` on an SSD** (`super.c:792-797`, with no discard option given and the device
  discardable; resumed at `disk-io.c:3686`): freed extents are trimmed, as under Bazzite's own
  mount with the same default; nothing on disk changes meaning.

### Why a fresh mount, and `notreelog`

Why not a `remount,rw`, nor a second read-write mount beside the read-only one (kernel 6.18.62):
btrfs keeps one superblock per volume; a remount starts from the current options
(`fs/btrfs/super.c:2188-2189`) and nothing clears `nologreplay` (it is only set: `super.c:476, 601,
620`), so it fails (`super.c:1521-1524`, `:692-693`, EINVAL); a second mount reuses the superblock
and makes it read-write through the same reconfigure with the old options kept
(`super.c:2091-2093`, `2034-2040`, `1515-1516`): the same refusal. QEMU sees both fail.
`notreelog` (`super.c:467-472`, a mount option only, no bit on disk): an fsync commits the
transaction instead of writing a log tree (`fs/btrfs/tree-log.c:7520-7521`, `file.c:1714, 1787`).
`ariel_copy` syncs the file system each 64 MiB with `syncfs` (a transaction commit, no log) and
fsyncs no file (`sdk/PROPOSAL-title-copy.md` Amendment 1); its one fsync on the SSD is the target
folder's after the swap, and `notreelog` makes that a commit too. So a power loss mid-copy leaves
no log behind: the next boot shows the committed state (with the
`.copy-*` folder, which the next copy or `sweep` removes) and the next copy is not refused. A crash
between `begin` and `end` leaves at most the read-write bind until the reboot (PID 1 unmounts it
at a shutdown); the next boot is step 3 again. `ariel_copy` copies data and permission bits only
(no owner, no extended attribute, so no `btrfs.*` property).

### Checks

- `shell/copy_test.sh` (`make -C shell check`): `ext1` on a fake helper whose writable folder
  exists only between `begin` and `end` (a copy, a clash, a refusal by the helper, the sweep, a
  move from the SSD to console storage, a delete); control: with no helper the copy cannot land.
- QEMU judgement 17 (`image/qemu-test.sh`, guest side `image/ext1-guest.sh`), on copies of
  judgement 16's btrfs stand-ins (details there and in [kernel-image/image-and-boot-test.md](../kernel-image/image-and-boot-test.md)).

Result 2026-11-25, without the board: `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 148 PASS (27 new, judgement 17); after the review's fixes (the refusals above, `skip_balance`, the view moved in read only, no extended attribute on the copy, the `notreelog` control: without it the same kill leaves `log_root` non-zero) 161 PASS, 0 failures; after Amendment 2's rename to `/mnt/ext1` the same 161 PASS, 0 failures; after the second review's fixes (a `btrfs.*` property, `cache_generation`, `uuid_tree_generation` refused; the `notreelog` control with `commit=600` on both sides) 169 PASS, 0 failures (a first run lost boot 3's watchdog marker once, outside judgement 17; the re-run passed); `selftest` 0 failures, 0 skipped (`check-image.py` 77 checks: `ext1-write` and `ariel_copy` present and executable; check 19 16 checks); `make -C shell check` 0 failures (`copy_test` 41 checks, 4 controls).

Result 2026-12-07 (Amendment 1's S2: no fsync per file, a syncfs each 64 MiB): the first run on
the S2 image failed judgement 17 three times (2026-12-03), its expectations tied to the old
per-file fsync: the kill found no staging folder on disk, and the `notreelog` control saw no
log tree. With the kill's copy on the test key `sync-every=1` and the controls' fsync made in
the guest, the whole `test` 204 PASS, 0 failures (`e1log`: `log_root` 0080d20100000000, `e1logn`
0); `make -C shell check` 0 failures (`copy_test` 66 checks, 10 controls).

Not judged offline: the board's own volume and a Bazzite boot after a copy (step 3c, with the
author); the time a copy takes: measured on the board 2026-12-03 (`sdk/PROPOSAL-title-copy.md` Amendment 1).
