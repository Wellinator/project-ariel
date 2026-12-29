# ArielOS image, games and storage: a title kept as an exFAT disk image, mounted by image-mount

Part of [storage](../storage.md). Since 2026-12-28, step P4a-1 of `sdk/PROPOSAL-pkg-install.md` (2C, the
PS5's way: an installed title stays one image, mounted when it runs). **Nothing calls it yet.**

`usr/lib/arielos/image-mount <image file> <name>` mounts the image at `/mnt/sandbox/pfsmnt/<name>-app0`, where
the PS5 mounts a title's package image (`research/storage-layout-spec.md`, section 2, rank 4);
`image-mount -u <name>` unmounts it. Exit 1 is a refusal, the reason on stderr.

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
controls; run by `os/build.sh test`.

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
