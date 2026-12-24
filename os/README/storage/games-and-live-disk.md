# ArielOS image, games and storage: Where games go on the data partition, the live disk's ARIEL-GAMES partition, which disk is the system, checking a written live disk on Windows

Part of [the games and storage document](../storage.md).

## Where your games go (image 0.4, queue step 2)

Your own dumps live on the data partition (`ARIEL-DATA`, ext4), which the image shows at the
console's own paths:

| Folder on the board | On the data partition | What goes there |
|---|---|---|
| `/user/app/<titleId>/` | `user/app/<titleId>/` | one game: its `eboot.bin` and `sce_sys/param.json` (plus the rest of the dump as it is) |
| `/data/homebrew/` | `data/homebrew/` | where a homebrew store installs apps; the launcher links them into `/user/app` |
| `/user/home/`, `/system_data/` | `user/home/`, `system_data/` | saves, users, the system's own data: made by the runtime, not by hand |

The launcher lists each folder of `/user/app` that has both files and runs it with `ariel-run`.
Copy a dump in over SFTP (below, "Copying games over the network"), or play it from a USB
drive (below, "Games on a USB drive").

How the image does it. The init exports `ARIEL_ROOT=/` (the root rule of
`system/libs/root_rule.h`: without it the runtime and the launcher fall back to
`$HOME/ariel-lab/root`), binds `user/`, `system_data/` and `data/` of the data partition at `/`,
and makes `/user/app` and `/data/homebrew`. Root owns both and the launcher runs as root, so it can
register homebrew links there (`sdk/PROPOSAL-homebrew-install.md`). SSH sessions get the same
root: dropbear clears a session's environment unless started with `-e` (dropbear 2026.93,
`svr-chansession.c:985-998`), so the init starts it with `-e` under `env -i ARIEL_ROOT=/`, which
passes that one variable beside the `USER`, `HOME`, `PATH` dropbear always sets. Without the data
partition (`data FAIL`) the folders are not made and `/user` is the initramfs's, in RAM.

QEMU judgement 10 (`image/qemu-test.sh`, the first boot): an SSH session's `ARIEL_ROOT` is `/`;
`/user/app` and `/data/homebrew` exist and are writable; a fake title folder made in `/user/app`
over SSH is listed by `ariel_launcher --dump` (`[library] 1 titles from /user/app`). Control: the
same run with `env -u ARIEL_ROOT` reads `/root/ariel-lab/root/user/app` and lists 0 titles from it.

## The live disk's games partition, `ARIEL-GAMES` (`sdk/PROPOSAL-ssd-install.md` step 2)

Since 2026-12-16 the image carries two partitions (`ARIELBOOT` 256 MiB, `ARIEL-DATA` 256 MiB) and
the first boot lays the rest of the disk out (`usr/lib/arielos/live-layout`, sourced by the
bring-up's `grow` step):

| Partition | Size | What goes there |
|---|---|---|
| `ARIEL-DATA`, ext4 | 1/16 of the disk, at least 256 MiB, at most 4 GiB (whole MiB) | what does not grow: saves, title metadata, the databases, settings |
| `ARIEL-GAMES`, exFAT, GPT type basic data | the rest, to the disk's end; none when less than 64 MiB is left | titles, written by a PC or by the launcher's copy |

A PC sees `ARIEL-GAMES`: basic data is the one GPT type Windows gives a drive letter ("Only
partitions of this type can be assigned drive letters", `PARTITION_INFORMATION_GPT`,
learn.microsoft.com); the ESP and the Linux-type `ARIEL-DATA` get none on a fixed disk ("Windows
and GPT FAQ"). Whether Windows treats a removable pendrive the same is not in Microsoft's pages:
a check on a PC is left for the author (step 11's guide).

The system disk's `ARIEL-GAMES` is mounted by `usb-mount` as a drive (read only, `nosuid,nodev`,
the same three roots, written only during the launcher's own copy and an error report's save), always at **`/mnt/usb7`**:
one path whatever the drives' arrival order, so the drives keep `/mnt/usb0` upward. It is not
mounted until the layout is final (`ARIEL/grown` written; until then the bring-up leaves
`/run/ariel/games-unready`). A live disk plugged into another Ariel system is a drive like any
other there: its `ARIEL-GAMES` is mounted at the first free slot, its `ARIELBOOT` and
`ARIEL-DATA` skipped.

How the first boot does it, each part safe to repeat: the GPT backup moved to the disk's end
(`sfdisk --relocate gpt-bak-std`), the disk's own GUIDs (below, "Which disk is the system"),
partition 2 resized (`sfdisk -N 2`), partition 3 appended
(`sfdisk --wipe-partitions always --append`, type and name: its area starts with no file system
signature), the table re-read, `e2fsck -f` and `resize2fs`, `mkfs.exfat -L ARIEL-GAMES`, and
`ARIEL/grown` written last. A boot cut anywhere before the marker does the step again: what the
table already has is skipped, the rest is redone. Partition 3 is formatted only when
`wipefs --no-act` lists no signature in it at all (file system, RAID or partition table: wipefs
lists every one it finds, where blkid names one file system at most and none when two disagree);
an exFAT labelled `ARIEL-GAMES` (blkid) is kept ("kept: already formatted"), so a laid-out disk
whose `ARIEL/grown` was lost (deleted on a PC, or the ESP not mounted at a boot) keeps its titles;
anything else (the exFAT renamed on a PC, NTFS, a nested partition table, two file systems, a
mkfs cut before it wrote the label, which it writes last, wipefs failing) is refused: `grow FAIL`, nothing formatted, `ARIEL-GAMES` not
mounted, the message says to relabel it `ARIEL-GAMES` on a PC or empty it. exfatprogs cannot resize, so `ARIEL-GAMES` is made once at its
final size. Never changed: a disk with `ARIEL/grown` (laid out already, or grown to its end by a
system before 2026-12-16: its titles stay in `/user/app`), an `ARIEL-DATA` larger than the plan
(an older layout whose marker was lost), a partition 3 that is not the plan's (`grow FAIL`,
nothing written). The sizes are the author's choices (2026-12-16), not sourced values; the 64 MiB
minimum is this step's choice.

Checks: selftest check 13c (`image/live-layout-test.sh`, the size rule over eleven disk sizes and
seventeen step paths on fake trees, seventeen controls) and QEMU judgements 2 and 24
(`kernel-image/image-and-boot-test.md`).

### Which disk is the system (step 2b, 2026-12-18)

The disk the firmware booted, as on a Linux live medium (`sdk/PROPOSAL-ssd-install.md` section 2).
Kernel patch 0006 appends `ariel.bootpart=<GUID>` to the command line: the GPT unique GUID of the
partition `BOOTX64.EFI` was read from. The bring-up takes the `ARIELBOOT` with that PARTUUID
(`find-label ARIELBOOT --partuuid GUID`) and `ARIEL-DATA` on the same disk only (`--disk NAME`),
so a second Ariel disk plugged in is never the system and is mounted as a drive. The rule by
presence (the first `ARIELBOOT` not on an NVMe disk, as before) applies when the command line has
no `ariel.bootpart`, when no `ARIELBOOT` has it within the 30 s wait, when several do, or when only
an NVMe disk's does (refused until the install, the proposal's step 8). One line says which rule
chose the disk, `ARIEL-SYSTEM-DISK: ariel.bootpart=<GUID>` or `ARIEL-SYSTEM-DISK: by presence:
<why>`, and the `disk ok` marker ends with `(system disk: <rule>)`.

Every disk written from one image file carries the image's GUIDs, so two pendrives of one image
would both match. The first boot gives the disk its own (`ll_new_guids` in `live-layout`): the GPT
disk GUID and the ESP's and `ARIEL-DATA`'s unique GUIDs, random (the kernel's UUID v4), written by
`sfdisk --disk-id` / `--part-uuid` in both GPT copies, after the backup is moved to the disk's end
and before the table changes; `ARIEL-GAMES` is made by `sfdisk --append` with a random GUID of its
own. This boot was chosen with the old GUID; the firmware gives the new one from the next boot. A
first boot cut before `ARIEL/grown` renews them again. Not renewed: a disk with `ARIEL/grown`, an
older layout (left as it is), a refused partition 3. Two never-booted disks of one image plugged
in together at a first boot: whichever `ARIELBOOT` with that GUID is there at the first look is
taken, or the presence rule when both are; the other is not changed.

Not known on the board: whether its AMI firmware keeps a boot entry that names the old ESP GUID
after the first boot (a removable disk's entry is normally made again at each boot; to see at the
board batch B0).

Checks: selftest check 19 (`image/disk-guard-test.sh`: `--partuuid` picks the matching device,
two devices with one GUID refused with exit 4, the NVMe one refused, `--disk` takes only that
disk's partition; a control for each filter) and 13c (the GUID calls before the table, three
distinct UUIDs, `ARIEL-DATA` looked for on the system disk; controls: no renewal, one UUID read
again, any disk's `ARIEL-DATA`); QEMU judgements 22 (boot 1 chosen by the image's GUID and given
new ones, boot 2's command line carries the new GUID, both GPT copies) and 25 (a never-booted disk
chosen beside a booted one, which stays byte for byte; the control with no `ariel.bootpart`, the
kernel given by QEMU's `-kernel`, takes the presence rule; two never-booted disks of one image).

### Checking a written live disk on a Windows PC (the author)

Microsoft's pages answer for fixed GPT disks only (above). On a Windows PC, with a pendrive
written from the image (Rufus or balenaEtcher) and booted once on the board (so it has
`ARIEL-GAMES`):

1. Plug it in. Note which drive letters appear and their names (expected: one, `ARIEL-GAMES`).
2. If Windows offers to format any drive, answer **Cancel**, and note which one (by size: the
   ESP is 256 MiB; `ARIEL-DATA` is 1/16 of the disk, at most 4 GiB).
3. Open Disk Management (`diskmgmt.msc`): note each partition of the pendrive, its letter (if
   any) and what Windows calls it.
4. Copy one small file into `ARIEL-GAMES`, eject the pendrive in Windows, boot the board from it:
   the file is under `/mnt/usb7`.

A pendrive written but never booted has only two partitions (no `ARIEL-GAMES` yet): steps 1-3
there tell what Windows does with the ESP and `ARIEL-DATA` alone.
