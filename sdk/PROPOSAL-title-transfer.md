# Proposal: how the owner's dumps reach the console (2026-11-19)

Status: **superseded by `sdk/PROPOSAL-usb-sftp.md`** (2026-11-19): its options were never decided; its facts are still cited there. Before that: not decided here; material for `main` (2026-11-19). Asked by the author on 2026-11-19
(where the dumps are put and how the system takes them in). The author's answer the same
day settles the scope:
- The image track only assembles the image.
- The features belong to `main` and are designed there: loading games from USB drives (exFAT,
  FAT32 and NTFS) and an SFTP option for the first release. The author writes the file manager.
- The `os` branch lands on `main` (2026-11-19), so `main` does both the behaviour and its image
  parts.

Keep from this document: the facts table, the options as a starting point, and the image parts
any choice needs. Those parts are:
- the kernel's file systems: `EXFAT_FS`, and `NTFS3_FS` for NTFS (in tree since 5.15; writing to
  it is less proven than exFAT, so whether NTFS is mounted read only is `main`'s call);
- OpenSSH's `sftp-server` at `/usr/libexec/sftp-server`, which dropbear already calls;
- the init's hotplug (`mdev`) calling whatever `main` ships when a drive arrives or leaves;
- a QEMU test with exFAT and NTFS disks hot-added.

Options 1 to 3 below are not the author's decision. `main` writes its own proposal.

## What is needed

A user with a Windows PC and a dump must get the title onto the console's library
(`/user/app`, `sdk/PROPOSAL-storage-layout.md` 3A) with no Linux tool. Today the dumps can live on
the data partition, but that partition is **ext4, which Windows cannot read or write**
(`os/README/board.md`, "Booting the board": Windows offers to format it, "answer Cancel"). The only way
in is SSH: `tar c <folder> | ssh root@<board> "tar x -C /user/app"`, or `scp -O -r`. Windows'
`scp` speaks SFTP by default, and the image has no SFTP server.

## Facts from the sources (read 2026-11-19)

| Fact | Source |
|---|---|
| The image: a USB disk with an ESP (`ARIELBOOT`, FAT32, the system) and an ext4 data partition (`ARIEL-DATA`, grown to the disk's end) bound at `/user`, `/system_data`, `/data` | `sdk/PROPOSAL-system-image.md` 5A; `rootfs-overlay/init:125-131` |
| ext4 was chosen for the data partition: links (homebrew registration), owners and modes, the SSH host key | `sdk/PROPOSAL-system-image.md` 5A; `sdk/PROPOSAL-homebrew-install.md` 2A |
| The launcher's library is the folder: each `<root>/user/app/<titleId>/` with `sce_sys/param.json` and `eboot.bin`. Homebrew roots are scanned by ShadowMountPlus's rules: a stable folder becomes the link `/user/app/<id>` -> the folder. Only roots under `/data` are read today; `/mnt/usb*` and `/mnt/ext*` are skipped as "not part of Ariel's tree" | `shell/launcher/register.h:5-27, 140-169`; `sdk/PROPOSAL-homebrew-install.md` 2A |
| **ShadowMountPlus's default scan roots include USB drives**: `/mnt/usb0/homebrew` ... `/mnt/usb7/homebrew`, `/mnt/usb<N>/etaHEN/games`, and `/mnt/usb0` ... `/mnt/usb7` themselves, plus `/mnt/ext0`, `/mnt/ext1`. A jailbroken console plays a dump in place from a USB drive, without copying it | `github.com/drakmor/ShadowMountPlus` `3530d8d`, `include/sm_paths.h:26-44` |
| The console names USB drives `/mnt/usb0` ... `/mnt/usb7` | `research/storage-layout-spec.md:58` |
| etaHEN, the jailbreak's homebrew enabler, ships an FTP server on port 1337, on by default: the scene's other way in | `github.com/etaHEN/etaHEN` README, "Features" and the INI table |
| A retail PS5 cannot play PS5 games from USB extended storage; it copies them to console storage first. It formats a normal USB drive as exFAT | `playstation.com/en-us/support/hardware/ps5-extended-storage/` |
| The image's kernel: `USB_STORAGE`, `USB_UAS`, `VFAT_FS` and the UTF-8 NLS are on; **`EXFAT_FS` is off**; `DEVTMPFS_MOUNT` on, no uevent helper. busybox has `mdev` with `mdev.conf` support, not used by the init yet | the image's `linux-6.18.62/.config` and busybox `.config`, 2026-11-19 |
| Dropbear (the image's SSH server) is built with `DROPBEAR_SFTPSERVER 1` and runs `/usr/libexec/sftp-server` when a client asks for SFTP; the image has no such file | dropbear `src/default_options.h:354-359`; the image's target |
| Buildroot's OpenSSH 9.9p2 installs `sftp-server` to `/usr/libexec/sftp-server` with its server option (with `sshd`, which the image would not run) | `package/openssh/openssh.mk:158-163`, `Config.in:23-27` |
| Windows formats and writes exFAT and FAT32 itself; it offers to format the ext4 data partition as unreadable | `os/README/board.md`, "Booting the board" (the "answer Cancel" note); Windows' format dialog |
| The pinned kernel has the exFAT driver in tree (`config EXFAT_FS`, selects `NLS`) | `fs/exfat/Kconfig:3-9` (6.18.62) |

## Options

### 1. The way in

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **USB drives as scan roots, ShadowMountPlus's way.** The user copies the dump to an exFAT or FAT32 drive on the PC and plugs it into the board. The system mounts it at `/mnt/usb<N>` and the launcher scans its roots by the rules it already follows (`homebrew`, `etaHEN/games` and the drive's top level, depth 1, 10 s stable). Each title is linked as `/user/app/<id>` and plays in place | What the scene does on a console (the same scan list); no network or PC software; Windows writes the drive; nothing is copied, so no wait and no space used on the system disk; the launcher's rules are reused, not new | exFAT has no owners, modes or links (fine for a read-only `app0`); the drive must stay plugged in; a drive pulled during a run kills the title (its files vanish), the same as a console's |
| **B** | **SFTP over the network**: OpenSSH's `sftp-server` alone in `/usr/libexec`. Dropbear already calls it, with the same key the user already set up. WinSCP or FileZilla copy into `/user/app` | Copies onto the system disk; uses the existing SSH key, so nothing new to secure; small | Needs the network and a PC program; a copy of tens of GB takes long over 1 Gb/s; not how a console works |
| C | FTP like etaHEN's (busybox `ftpd`) | The scene's habit | Clear text with no authentication on the LAN; worse than B for the same result |
| D | The data partition as exFAT | Windows opens the system disk itself | Breaks the homebrew links, the SSH host key's mode and owners; reverses 5A |
| E | The launcher copies from a USB drive into `/user/app` (the retail console's "copy to console storage") | The retail way; the drive can be unplugged after | A copy UI and progress are the UI track's; the copy takes as long as B's; can come after A on the same mounts |

**Recommended: A now, B as the second way in** (a small package, the same step or the next).
E stays for the UI track once A's mounts exist.

### 2. Mounting a drive (with 1A)

- **2A (recommended): the init mounts it on hotplug.** The image gets `EXFAT_FS=y` (`fs/exfat/Kconfig`). The init starts `mdev` as the hotplug handler, so block devices and partitions are seen
  when they arrive.
  - A partition is mounted only if it is FAT32 or exFAT and not on the system disk (the disk that
    holds `ARIEL-DATA`). It goes at the first free `/mnt/usb0` ... `/mnt/usb7`, in plug order.
  - Mount options: **read only**, `nosuid,nodev`, `utf8`. Not `noexec`: `ariel-run` maps the
    title's code from it.
  - Read only means a pull loses nothing and the title's `app0` is read only anyway. The title's
    writes still go to `/data` and its saves on the system disk.
  - On removal the mount is lazily detached (`umount -l`). Its links in `/user/app` dangle, and
    the library already skips a dead link with a line (`homebrew-install` 2A).
- 2B: mount once at boot only, with no hotplug. Simpler, but a drive plugged in later needs a
  reboot.

### 3. The launcher's roots (with 1A, `main`'s code)

`register.h` today reads only roots under `/data`. **3A (recommended):**
- also read ShadowMountPlus's `/mnt/usb<N>` roots that are mounted, the same list and depth;
- skip `/mnt/ext*`, which the image does not make.

A `scanpath=` in `config.ini` may then name a `/mnt/usb<N>` path. A title id found both as a real
folder in `/user/app` (a dump on the system disk) and on a drive keeps the real folder (the rule
that exists). This is a change to `main`'s launcher, so that track does it: one rule in
`register.h` with its test and a control, merged into `os` before the image gets the mounts.

## What is not changed

- Where a title's data goes: `/data`, `/download0`, `/temp0` and the saves stay on the system
  disk's data partition. A drive is never written.
- The library's rules: stability wait, `eboot.bin` and `param.json` required, depth, dead links
  skipped.
- SSH as the way in for anything else.

## Steps and checks

1. **`main` (3A):** `register.h` takes mounted `/mnt/usb<N>` roots. CPU test with fake roots: a
   title on a fake `mnt/usb0` is linked and listed. Controls: the same tree with the old
   `/data`-only rule finds nothing, and an unmounted `usb1` folder is not scanned.
2. **`os` (1A, 2A), after merging step 1:**
   - `EXFAT_FS=y` in the fragment;
   - the init's `mdev` hotplug with a mount script (FAT32/exFAT only, never the system disk,
     read only, `/mnt/usb<N>`).
   
   QEMU test: a second USB disk image formatted exFAT with a fake title folder, hot-added through
   QEMU's monitor. Judged:
   - `/mnt/usb0` mounted read only;
   - the launcher's `--dump` lists the title;
   - after the disk's removal, the mount is gone and the title is no longer listed.

   Controls:
   - an ext4 second disk is not mounted;
   - the system disk's own partitions never appear under `/mnt/usb*`.
3. **`os` (1B):** `sftp-server` alone in `/usr/libexec` (Buildroot's OpenSSH built, only that
   file kept). QEMU test: `sftp -b` with the test key puts a file in `/user/app`. Control: the
   other key is refused.
4. Documents: `os/README/storage.md` gets a section for the user: copy the dump folder to the drive's top
   level or `homebrew/`, plug it in, see it in the launcher; or WinSCP with the SSH key. Also
   `TODO.md` and this status.
5. **The board** (with the author): a real exFAT drive with a dump, plugged in at the launcher.

## To decide

1. The way in: **USB drives scanned in place, ShadowMountPlus's way (A)**, plus **SFTP (B)** as
   the second way; FTP (C) and an exFAT data partition (D) rejected; the copy to console
   storage (E) left for the UI track?
2. Drives mounted on hotplug by the init, read only, at `/mnt/usb0..7`, never the system disk
   (**2A**)?
3. `main`'s launcher reads mounted `/mnt/usb<N>` roots (**3A**), done by the SDK / system track
   before the image's mounts?
4. The order: `main`'s 3A first, then the image's mounts; SFTP right after; `ariel-run` on the
   image (the queue's step 2) unchanged, before or after this?
