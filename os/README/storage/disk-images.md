# ArielOS image, games and storage: a title kept as one file, an exFAT disk image or a package, mounted while it runs

Part of [storage](../storage.md). Since 2026-12-28, step P4a-1 of `sdk/PROPOSAL-pkg-install.md` (2C, the
PS5's way: an installed title stays one image, mounted when it runs).

**Installed** (step P4a-3) by `ariel_copy install <image file> console|usb<N>|ext1` (`shell/README.md`): the image must be
in a drive's top folder or in `/data/pkg`. It is copied whole as `<storage>/<title id>/app.exfat`, with the files of its
`sce_sys` beside it, which the library reads without mounting anything; the source is never changed. The folder is then a
title like any other: listed, registered from a drive, copied, moved and deleted. The PS5 has `/user/app/<id>/app.pkg` and
its metadata apart in `/user/appmeta/<id>`; here they stay together so a drive carries both.
**No screen starts it yet**: the Package Installer and the Installation Location setting are still to come; today it is a
command over SSH.

**When the title starts** the launcher mounts the image and runs the title from the mount; when it ends, however it ends, the
launcher unmounts it (`shell/launcher/title_image.h`). An image that cannot be mounted gives the notice "The title could
not be loaded" with the reason, and the launcher stays. A mount left by a launcher that was killed is undone at that
title's next start.

`usr/lib/arielos/image-mount <image file> <name>` mounts the image at `/mnt/sandbox/pfsmnt/<name>-app0`, where
the PS5 mounts a title's package image (`research/storage-layout-spec.md`, section 2, rank 4);
`image-mount -u <name>` unmounts it. The file's content decides: exFAT here, a package in the last section. Any other exit
than 0 is a refusal, the reason on stderr: 2 neither of the two, 3 cut or damaged, 1 the rest.

- **Read only, always:** exFAT through a loop device, `ro,nosuid,nodev`. The image file is never written, also
  when it is on a drive that is itself read only. The loop device frees itself at the unmount.
- **Refused before mounting:** not exFAT, or cut (the file shorter than the volume its boot sector states). Other damage is
  refused only when the kernel's exFAT driver refuses it; a damaged file inside is not looked for.
- **An unmount while a file is open** is refused: the caller ends the title first.
- **The kernel needs nothing new:** `CONFIG_BLK_DEV_LOOP=y` comes from `x86_64_defconfig`, seen in the final
  config of the build of 2026-12-28; `os/kernel/arielos.fragment` states it now, so losing it fails the build.
- The three disk images the author holds have the title's folder at their root (`eboot.bin`, `sce_sys`), what
  a title folder of the library has (only the names in the root were read).

Test: `os/image/image-mount-test.sh`, 29 checks in QEMU on the build's kernel and busybox, two of them
controls; run by `os/build.sh test`. So is
`os/image/image-install-test.sh`, 30 checks: an image, and a package, installed to `/user/app` and onto the drive it is on, started and
ended by the launcher's code, on the same kernel. **Not tested: a real title, the board, the SSD as the target of an
install with its real helper.**

**At the shutdown** (step P4a-2) PID 1 unmounts every image under `/mnt/sandbox/pfsmnt` (16 at most) after the
launcher has ended and before the drives, the SSD and `/user`: a mounted image keeps the file system its file is on
busy (`os/init/init.c`, `unmount_images`). Each is unmounted in a child of its own, left there after 30 s. The
marker says how many, never which: `shutdown: 2 of 2 disk images unmounted`. Test: `ONLY=images
os/image/stuck-drive-test.sh IMAGE DIR` in QEMU, one image on `/user` and one on a USB drive: `unmount ok`; the
init from before this step, as the control: `unmount FAIL /mnt/usb0 /user`. The cases `answers` and `stuck` have an
image on the USB drive too: still in use in the first (said in `unmount FAIL`, the restart goes on), on the drive
that stops answering in the second (the image itself unmounts at once there).

Open: a drive pulled while an image on it is mounted was not tested; an image on the internal SSD at the shutdown
was not tested, nor an image whose own unmount passes the 30 s.

## A community package (since 2026-12-29, step P4b)

`image-mount` gives a PS4 or PS5 package (`\x7FCNT`, `\x7FFIH`) to `pkg-mount` (`system/pkg_mount.c`, installed beside it by
the package `ariel-run`), which mounts it at the same place, `ro,nosuid,nodev`: the launcher, the loader and the libraries see
an ordinary folder. Linux has no driver for the package's file system, so a server of Ariel's own answers the kernel on
`/dev/fuse`, with the kernel's protocol and no library for it. It reads the package in place (`tools/pkg/README.md`: digests
checked, blocks unpacked by the CPU); nothing is written.

- **Installed** by `ariel_copy install <package> console|usb<N>|ext1` since step P4c, below.
- **Refusals** name the state contract's verdict (`sdk/PROPOSAL-pkg-install.md`): `encrypted-store`, `encrypted-image` (another
  passcode than the community's), `update-not-supported`, `io`: exit 1; `unknown-format`: 2; `damaged`, `incomplete-split`: 3.
- **The container's files in `sce_sys`:** `param.json` and the icons are not in the image but beside it in the package. The mount
  shows every clear entry that has a name (`research/pkg-install.md`, section 3), after its digest matched; a file of the image
  wins. **Ariel's own choice**; so are the bounds: 128 files, 32 MiB each.
- **The server's rights:** root opens the package and mounts; the package is read only by the server, as the user `ariel-pkg` (990),
  with no capability, no new privileges and 22 system calls (no open, no socket, no process, no executable memory).
- **Its life:** it ends at the unmount, and `image-mount -u` and PID 1 wait for that (3 s, then it is killed): until then the drive is
  busy. It holds the lock `/run/ariel/pkg-mount/<name>`. If it dies, reads fail and none waits; `-u`, the next mount of that
  name and the shutdown detach what is left. `image-mount` killed at any moment leaves nothing mounted, or a whole mount.
- **A damaged block** gives EIO to the reads that need it and one line in `/run/ariel/init.log`, with no name (32 lines at most).
- **Memory:** 4 threads, each with its reader and a buffer of 512 KiB. Measured at its highest, whole process:
  12 to 14 MB for PS5, 7 to 9 MB for PS4. The index is extra: up to about 45 MB for the largest
  package considered (`tools/pkg/README.md`), 48 MB more while it opens. The address space is limited to 512 MiB. The kernel's cache of the
  files is freed when a title needs the memory, as for any file system.
- **The kernel** needs `CONFIG_FUSE_FS`: 73,728 bytes more of `bzImage` (13,992,960 to 14,066,688, both built without the
  initramfs), about 120 KB of memory. The options for io_uring and passthrough are off.

**Speed: not settled.** Measured on 2026-12-29 on the PC (i7-7700K, WSL2, a privileged container) with other work taking most of it,
so the numbers are low and spread; one file of 373 MB of libraries packed by the test, 2.9 to 1 (PS4 2.7 to 1), 8 rounds PS5 and 8 PS4:

| | The library, one thread, no mount | Mount, first read, 1 reader | 4 readers | Read again (kernel's cache) | 4 KiB anywhere, 1 / 4 readers |
|---|---|---|---|---|---|
| PS5 | 38 to 130 MB/s | 44 to 131 | 49 to 136 | 443 to 3,686 | 101 to 302 / 162 to 776 reads/s |
| PS4 | 31 to 126 MB/s | 31 to 324 | 33 to 291 | 547 to 5,048 | 148 to 838 / 276 to 2,542 reads/s |

Round by round the mount is about as fast as the library alone. A small read costs a whole block, up to 256 KiB on PS5. To be measured
again on a quiet PC and on the board.

**The pid root kills** (when a server does not end after an unmount) is in the lock's file; the server's descriptor of it only reads, so a
server taken over by a hostile package cannot name another process (found by the review of 2026-12-29, fixed the same day). The container's
files are 96 MiB together at most: they are read while the title waits to start.

Test: `os/image/pkg-mount-test.sh`, 54 checks in QEMU, four of them controls, run by `os/build.sh test`. By hand, 2026-12-29: the two
public packages of `research/pkg-image-format.md` mount, and every file has the size the reader lists and reads to its end.
**Not tested:** a real title, the board, a drive pulled while its package is mounted, a package on a drive that does not answer, the
whole image built with it (the kernel, `pkg-mount` and `init.c`'s unmount were built and run by the test alone).

## A package installed (since 2026-12-29, step P4c)

`ariel_copy install` copies it whole as `<storage>/<title id>/app.pkg`, with the files the library reads in `sce_sys` beside it
(statuses and options: `shell/README.md`). From there it is a title as one kept in `app.exfat` is: listed, registered, moved, deleted,
mounted at its start and unmounted at its end.

- **Who looks inside it:** `usr/lib/arielos/pkg-check` (`system/pkg_check.c`, installed with `pkg-mount`), as the user `ariel-pkg`, with no
  capability and 15 system calls: no open, no socket. `ariel_copy`, which is root, gives it the open file and takes back a verdict, the
  metadata's names and sizes (checked again) and bytes, and a yes or no for each piece of the copy.
- **Refused before a byte is copied:** what a mount would refuse, plus updates and add-ons. The kinds are `tools/pkg/pkgread.py`'s
  rules, in `system/libs/pkg_kind.c`; `shell/copy_test.sh` runs both on the same packages.
- **The copy is checked as its bytes pass**, block by block, with no second read, and what a mount reads first is looked at again in the copy.
  Cost, one thread, from memory to memory (i7-7700K, WSL2, other work running, a package of 401 MB, 4 rounds): 1.15 to 1.29 s against 0.19 to
  0.22 s with no check on PS5, 1.00 to 1.30 against 0.20 to 0.24 on PS4, so some 310 MB/s or more: no bound for most USB drives,
  but one between two fast SSDs. It runs beside the write, not after it. Not measured on the board.
- **PS4:** installed, listed, not started: "Ariel cannot run PS4 titles yet". Its `param.json` is Ariel's, made from `param.sfo`, because every reader of a
  title's folder looks for that file.
- **A passcode of its own** is kept as `app.passcode`; `pkg-mount` does not read it yet, so that title does not start.
- **Tests:** `shell/copy_test.sh` section 13, with a `pkg-check` that lies (`shell/pkg_check_fake.c`) and the real one made to try 15 system calls
  (`os/image/pkg-try.c`); `os/image/image-install-test.sh` in QEMU, the same calls with root's rights given up, with the power cut in five phases on ext4 and on exFAT. A drive
  cut in a write is marked dirty and must be repaired elsewhere before Ariel writes to it, as for any copy: the test repairs it.
- **Not tested:** the board, the internal SSD with its real helper, a drive pulled in the middle of a package's copy, a real PS4 or encrypted PS5 title's install.
