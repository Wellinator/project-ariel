# ArielOS image: the pinned kernel, its configuration, the NVMe and NIC drivers

Part of [Kernel, image layout, offline boot test, firmware](../kernel-image.md), in [the ArielOS image document](../../README.md).

## The kernel

Linux **6.18.62**, the newest longterm on kernel.org on 2026-11-10 (`releases.json`: mainline
7.4-rc2, stable 7.3.3, 7.2 end of life). Its SHA256
`490a7aedf1b355c565d3a6c05333ccccb5da82064eca46b590448a7099d7d651` is the line of
`cdn.kernel.org/pub/linux/kernel/v6.x/sha256sums.asc`, whose signature was checked 2026-11-10 in a
`debian:bookworm-20250203` container: "Good signature from Kernel.org checksum autosigner
<autosigner@kernel.org>", key `B886 8C80 BA62 A1FF FAF5 FDA9 632D 3A06 589D A6B1` (found by WKD).
`BR2_DOWNLOAD_FORCE_CHECK_HASHES=y`: a download without a hash, or with a wrong one, stops the
build. The toolchain's headers are the same kernel's (`BR2_KERNEL_HEADERS_AS_KERNEL`; Buildroot
2025.02.19's newest headers choice is "6.12.x or later").

The licence files' hashes (`COPYING`, `LICENSES/preferred/GPL-2.0`,
`LICENSES/exceptions/Linux-syscall-note`, checked by `make legal-info`) are in the same two files,
`patches/linux/linux.hash` and `patches/linux-headers/linux-headers.hash`, and `external.mk` makes
them the packages' only hash files (`LINUX_HASH_FILES`, `LINUX_HEADERS_HASH_FILES`). Linux 6.17
changed `GPL-2.0`'s text; Buildroot 2025.02.19's own `linux/linux.hash` has the older kernels'
hash, and `check-hash` fails on any matching line of any hash file, so `legal-info` failed on
6.18.62 (2026-12-19). The three lines are Buildroot's own for kernels from 6.17
(`linux/from-6.17/linux.hash`, commit `0e3ddc9d`, "split hash file in before and from 6.17",
2026-02-02); the `GPL-2.0` hash, `8780e78a…c5aa`, is also what the 6.18.62 tarball's file gave.

The configuration is the kernel's own `x86_64_defconfig` (`arch/x86/Makefile`: `KBUILD_DEFCONFIG`)
plus `kernel/arielos.fragment`. `make olddefconfig` drops a symbol that does not exist or whose
dependencies are not met, silently; `check-config.sh` makes that a build failure. Its controls in
`selftest` re-run the kernel's own `olddefconfig` on a copy of the final `.config`: an invented
symbol (`CONFIG_ARIEL_DOES_NOT_EXIST=y`) and a real one with an unmet dependency
(`CONFIG_XFS_POSIX_ACL=y` without `XFS_FS`, `fs/xfs/Kconfig:95-97`; `BTRFS_FS_POSIX_ACL` until
2026-11-25) must fail, and a kernel without the NVMe and btrfs drivers must fail on those two
settings (check 7b).

The board's NVMe SSD, with its Bazzite install, is seen and can later be read, never written
(`sdk/PROPOSAL-nvme-games.md`, 1A, approved 2026-11-25; until then `# CONFIG_BLK_DEV_NVME is not
set`, the author's rule of 2026-11-10, now lifted for reading only). `CONFIG_BLK_DEV_NVME=y`
("depends on PCI && BLOCK", `drivers/nvme/host/Kconfig:5-8`) and `CONFIG_BTRFS_FS=y` (Bazzite's
storage; it selects the zlib, LZO and zstd decompressors, `fs/btrfs/Kconfig:3-21`, which the
fragment also lists so `check-config` sees them). Step 1 mounts nothing on the SSD. Its guards:
`usr/lib/arielos/find-label` (the bring-up's label search, `blkid -t LABEL=... -o device`) never
returns an `nvme*` device as `ARIELBOOT` or `ARIEL-DATA`, the disk step and the first boot's grow
refuse an `nvme*` disk again, `etc/mdev.conf` hands only `sd*` to `usb-mount`, which refuses
`nvme*` itself. The bring-up reports the NVMe disks it sees (`ARIEL-REPORT: nvme nvme0n1`, or
`none`), names only from `/sys/class/block`. Checks: selftest check 19
(`image/disk-guard-test.sh`, the `find-label` and `usb-mount` guards on a fake `blkid` and `mount`, each removed as a
control) and QEMU judgement 16 (an emulated NVMe disk with the system's own labels).
Step 3 mounts the SSD's games folder read only (`usr/lib/arielos/ext1-mount`: Bazzite's btrfs
`home` subvolume `ro,rescue=nologreplay,nosuid,nodev` at `/run/ariel/ext1-home`, its `ariel` folder
bound read only at `/mnt/ext1`; [storage.md](../storage.md), "Games on the board's SSD"). It needs no
new setting: `subvol=` and `rescue=nologreplay` are options of the btrfs driver already built in
(`fs/btrfs/super.c:241, 249, 187`; nologreplay refused without `ro`, `super.c:693`).
Step 3b writes there only during a copy (`usr/lib/arielos/ext1-write`; [storage.md](../storage.md),
"Copying a game onto the SSD"): step 3's mounts off, `home` mounted afresh read-write with the
driver's own options (`notreelog` among them, `super.c:467-472`), only `ariel` bound out of it,
then step 3 again. No new setting either.

amdgpu is a module (`CONFIG_DRM_AMDGPU=m`, `sdk/PROPOSAL-cu-map-boot.md`, amendment 1, 1C,
approved 2026-12-14; built in until then). The bring-up loads it right after the data step
(`usr/lib/arielos/wgp-boot`, step 2w: [boot-system.md](../boot-system.md), "amdgpu loaded by the
bring-up"), so the user's WGP map, a file on the data partition, reaches patch 0005's boot
parameter `ariel_wgp_mask` before amdgpu's first init; built in, amdgpu registered at
`module_init` (`amdgpu_drv.c:3275`), before `/init` ran. With `=m`, `olddefconfig` also turns
TTM, SCHED, EXEC, BUDDY, SUBALLOC, DISPLAY_HELPER, PANEL_BACKLIGHT_QUIRKS, I2C_ALGOBIT and
CEC_CORE into modules; DRM, KMS_HELPER, CLIENT and GEM_SHMEM stay built in for `DRM_VIRTIO_GPU`
(QEMU) (an `olddefconfig` run on a copy of the tree's `.config`, 2026-12-14, `check-config.sh` 60
of 60). The modules live in the initramfs (`/lib/modules/6.18.62`, Buildroot's `depmod`), the
firmware stays in `/lib/firmware`. busybox's `modprobe` still passes the command line's
`ttm.pages_limit` and `amdgpu.vm_unmap_explicit_sync` to each module it loads
(`modutils/modprobe.c:372-396, 470-472`), and options on its own command line come after them
(the last value wins in `parse_args`). Nothing in the system unloads amdgpu (amendment 1, point
7); `MODULE_UNLOAD` stays for the other modules.

The firmware's framebuffer before amdgpu (power track S11, the author 2026-12-14):
`CONFIG_SYSFB_SIMPLEFB=y`, `CONFIG_DRM_SIMPLEDRM=y` and `CONFIG_FB_DEVICE=y` (the legacy `/dev/fb*` node, `drivers/video/fbdev/core/Kconfig:13-21`, "default FB", off without `FB`: the first QEMU run had simpledrm's `fb0` in the kernel log and no `/dev/fb0`; fbcon does not need it). `sysfb_init` (`drivers/firmware/sysfb.c:
142-224`, a `device_initcall`) registers the EFI GOP buffer as a `simple-framebuffer` device when
its format is one simplefb knows (`sysfb_simplefb.c:27`; else the legacy `efi-framebuffer`, which
nothing in this image binds), simpledrm binds it with its fbdev (`/dev/fb0`, `simpledrmdrmfb`)
and fbcon. `EFIDRM` (6.16+, for the legacy device) excludes `SYSFB_SIMPLEFB` in its Kconfig: one
or the other. amdgpu's probe removes simpledrm (`amdgpu_device.c:4713`
`aperture_remove_conflicting_pci_devices`, `drivers/video/aperture.c:347-360`). The bring-up's
step 1p draws the launcher's boot screen there ([boot-system.md](../boot-system.md), "The boot
picture"). `CONFIG_MAGIC_SYSRQ=y` (from `x86_64_defconfig`, `.config:5253`) gives
`/proc/sysrq-trigger`, which board case V3b's test switch uses.

The NIC is the board's own: Realtek RTL8168h, `CONFIG_R8169=y` (the board survey, step 5,
`docs/BOARD-FACTS/sound-titles-image.md`, "The image's hardware"); `E1000` and `VIRTIO_NET` stay for QEMU. The
survey's other candidates left the fragment; `E1000E` comes from `x86_64_defconfig` itself, so
the fragment switches it off (`# CONFIG_E1000E is not set`). `kernel/board-config-diff.sh`
compares the fragment with a running kernel's config (the board's, in the survey).

Buildroot merges the fragment only when it configures the kernel. Before every kernel build
`build.sh kernel` / `build` run `check-config.sh` on the tree's existing `.config`, and a mismatch
runs `linux-reconfigure` ("the tree does not match the fragment"). A line only deleted from the
fragment is not a mismatch: to remove a symbol, write `# CONFIG_X is not set`.
