# Proposal: the ArielOS image, built in Docker (2026-11-10)

Status: **approved 2026-11-10** ("prossiga": every recommended option, 1A to 11, the real-time
tuning after Phase 5 with the RT kernel from the first image; the author asks for small steps,
one per session). Step 1, the builder, done 2026-11-10 (`os/README/build.md`; `os/build.sh selftest`
0 failures, the wrong-hash control stops the build). Steps 2 (the kernel) and 3 (the first
image, `os/out/arielos-0.1.img`, checked as a file, not booted) done 2026-11-10. Two details
settled in step 3: the "grown" marker is `ARIEL/grown` on the ESP (read before the disk changes),
and the data partition is made with 4 KiB blocks for its grown size. Phase 6's first task (`os` track,
`docs/DECISIONS.md` 2026-11-10). It turns `docs/MINI-SYSTEM.md` (preliminary, 2026-11-09) into
the design of the first image, under the author's terms of 2026-11-10, which are not options here:

- The build runs in Docker wherever it can: a new collaborator needs only Docker.
- The build's only output is an image file and the steps to write it. No project tool ever
  writes a disk or a device; the user writes the image with their own program (Rufus,
  balenaEtcher or similar).
- The system is kept apart from the data, so the system can be replaced whole as an update
  (launcher, UI, SDK) without touching titles and saves.
- The test medium is the author's 1 TB USB hard disk. It is a reference for size and type only.

## What is needed

A file `os/out/arielos-<version>.img` that, written to a USB disk and booted on the BC-250, reaches
a shell over SSH with `amdgpu` loaded (`/dev/dri/card*`), with the data partition mounted as the
PS5 storage tree (`sdk/PROPOSAL-storage-layout.md`). The launcher, `ariel-run` and the PS5
libraries come in the step after, built with the image's own toolchain. Before the board sees it,
the image boots in QEMU inside Docker with its markers checked, and fails with its controls.

## Facts from the sources (read 2026-11-10)

| Fact | Source |
|---|---|
| Buildroot's releases today: **long-term 2025.02.x, maintained until March 2028, last 2025.02.19**; stable 2026.08.x until December 2026, last 2026.08.1; old stable 2026.05.x (until September 2026) | `buildroot.org/download.html` |
| Release tarballs come with a PGP-signed `.sign` file that carries the SHA256. `2026.08.1`: `34fb7bea...0f2b` (checked against the download); `2025.02.19`: `e5e58bff...d69c`. The `2026.02.3` `.sign` names the signer's key at a gitlab snippet (`arnout@rnout.be`) | `buildroot.org/downloads/*.sign` |
| Package versions, 2025.02.19 / 2026.08.1: glibc 2.41 / 2.44, libdrm 2.4.124 / 2.4.134, busybox 1.37.0 / 1.38.0, dropbear 2026.93 / 2026.94, linux-firmware 20250211 / 20260810, **FFmpeg 6.1.5 in both** | `package/*/*.mk` of each tag |
| The board's FFmpeg is 8.1.3 (sonames `.so.62`), which `ariel-run` links | `docker/Dockerfile` (FFmpeg layer), `docs/DECISIONS.md` 2026-11-08 |
| Buildroot's own builder container: `debian:bookworm-20250203` with the Debian snapshot archive of that date as the package source (`Check-Valid-Until: no`), `qemu-system-x86` included | `support/docker/Dockerfile`, `support/docker/debian.sources` (2026.08.1) |
| Boot loaders in Buildroot for x86-64 EFI: GRUB2 (`BR2_TARGET_GRUB2_X86_64_EFI`), syslinux (`BR2_TARGET_SYSLINUX_EFI`), systemd-boot (`BR2_PACKAGE_SYSTEMD_BOOT`). **systemd-boot sits inside `if BR2_PACKAGE_SYSTEMD`, which `depends on BR2_INIT_SYSTEMD`**: it needs systemd as init | `boot/grub2/Config.in:70`, `boot/syslinux/Config.in:56`, `package/systemd/Config.in:16-18,109,117` (2026.08.1) |
| An initramfs built into the kernel: `BR2_TARGET_ROOTFS_INITRAMFS` sets the kernel's `CONFIG_INITRAMFS_SOURCE` to the rootfs cpio and rebuilds the kernel after the rootfs | `linux/linux.mk:412-416` (2026.08.1) |
| Buildroot's reference EFI PC image: GPT by `genimage`, a 16 MiB FAT ESP (`EFI/` + `bzImage`), an ext4 root; `BR2_DOWNLOAD_FORCE_CHECK_HASHES=y` | `configs/pc_x86_64_efi_defconfig`, `board/pc/genimage-efi.cfg` |
| A kernel configuration fragment is a Buildroot option | `BR2_LINUX_KERNEL_CONFIG_FRAGMENT_FILES`, `linux/Config.in:224` |
| Packages the image can draw on exist: `dropbear`, `e2fsprogs`, `util-linux`, `gptfdisk`, `dosfstools`, `efibootmgr`, `kmod`, `pciutils`; `host-genimage` | `package/` (2026.08.1) |
| kernel.org today: mainline 7.4-rc2, stable 7.3.3, **7.2 end of life (7.2.15)**, newest longterm **6.18.62**, then 6.12.116 | `kernel.org/releases.json` |
| The board runs Bazzite's `7.2.11-ogc` (its patches not inventoried) | `docs/BOARD-FACTS/machine-and-clock.md` |
| x86 selects `ARCH_SUPPORTS_RT` in both 6.18.62 and 7.3.3, so `PREEMPT_RT` is a plain option; the amdgpu, display and DRM Kconfigs do not mention `PREEMPT_RT` | `arch/x86/Kconfig:133` (6.18.62), `:136` (7.3.3); `drivers/gpu/drm/amd/amdgpu/Kconfig`, `display/Kconfig`, `drm/Kconfig` |
| Cyan Skillfish firmware named by the kernel, the same nine files in 6.18.62 and 7.3.3: `cyan_skillfish2_{ce,pfp,me,mec,mec2,rlc}.bin` (`gfx_v10_0.c`), `cyan_skillfish2_sdma.bin`, `cyan_skillfish2_sdma1.bin` (`sdma_v5_0.c`), `cyan_skillfish_gpu_info.bin` (`amdgpu_device.c`). Only these three files were searched by hand; the build's script searches the whole `drivers/gpu/drm/amd` tree | kernel source, `MODULE_FIRMWARE` lines |
| **linux-firmware has eight of the nine**: `cyan_skillfish_gpu_info.bin` is not in its `amdgpu/` (tag 20250211). The kernel asks for it only without an IP discovery table (`if (adev->mman.discovery_bin) return 0;` for `CHIP_CYAN_SKILLFISH`, then requested as `AMDGPU_UCODE_OPTIONAL`). Whether the board has the table: the survey (no "gpu_info" line in its kernel log would say so) | `git.kernel.org` linux-firmware tree; `amdgpu_device.c` `amdgpu_device_parse_gpu_info_fw()` (6.18.62) |
| What the board's firmware is: UEFI or not, Secure Boot state, the NIC and its driver, what `amdgpu` loads at boot | **surveyed 2026-11-10** (step 5): UEFI 2.6 (AMI), no Secure Boot support, Realtek RTL8168h on `r8169`, the same eight `cyan_skillfish2_*` files, no `gpu_info` request (`docs/BOARD-FACTS/sound-titles-image.md`, "The image's hardware") |
| How ProsperoOS lays out and updates its own system software | **no source in the project** (`docs/PS5-ALIGNMENT.md` has none). The system / data split is the author's requirement, not a PS5 claim |

## Options

### 1. The build environment

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A builder image `ariel-os-builder:<buildroot version>`** from `os/docker/Dockerfile`: Buildroot's own `support/docker` recipe (pinned Debian tag + snapshot archive), plus `ovmf` from the same snapshot for the QEMU test. The Buildroot tarball is downloaded at image build and checked against a SHA256 kept in the repository (copied from the signed `.sign`; the signature checked once by hand, recorded in the commit). The build tree, `dl/` and `ccache` live in **named Docker volumes** (`ariel-os-build`, `ariel-os-dl`), never on NTFS. `os/` is mounted read only as `BR2_EXTERNAL`. Wrappers `os/build.ps1` and `os/build.sh` (`build`, `test`, `shell`, `clean`); the finished image and its `.sha256` are copied to `os/out/` | Buildroot's CI environment, so its known-good host; one prerequisite (Docker); fast and symlink-safe storage | The snapshot archive is slow at times; the first build takes long (toolchain + kernel), cached after |
| B | The project's Fedora `ariel-dev` image | One image fewer | Not Buildroot's tested host; Fedora moves |
| C | WSL2 Ubuntu directly | No container | Not "only Docker"; per-machine state |

### 2. The Buildroot version

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **2025.02.19, long-term (until March 2028)**, with what the project pins carried as its own packages in `os/br2-external` (the kernel, linux-firmware, later FFmpeg 8.1.x and libdrm if the SDK needs newer than 2.4.124) | Security fixes for over a year with no forced upgrades; the right base for a community-maintained image (`docs/MINI-SYSTEM.md`, "prefer what survives") | Older packages (glibc 2.41) |
| B | 2026.08.1 stable | Newer glibc 2.44, libdrm 2.4.134, linux-firmware 20260810 | Out of maintenance in December 2026: an upgrade every three months |

Either way FFmpeg is 6.1.5, not the board's 8.1.3: libSceAvPlayer needs its own FFmpeg package
(the step after this one; `ariel-run` is rebuilt against the image's libraries either way).

### 3. The boot loader

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **No boot loader: the kernel's EFI stub.** One `bzImage` with `CONFIG_EFI_STUB`, the root file system built in (`BR2_TARGET_ROOTFS_INITRAMFS`) and the command line built in, copied to the ESP as `EFI/BOOT/BOOTX64.EFI`, the path a UEFI firmware boots from removable media with no boot entry | **The whole system is one file**: an update replaces one file; nothing to configure; the smallest boot path | No menu; a kernel argument change is a rebuild; a fallback (A/B) needs a firmware boot entry or a small chooser later |
| B | GRUB2 x86-64-efi (Buildroot's reference PC image) | Menu, scripting, A/B through its environment block | The largest; a second configuration language |
| C | syslinux EFI | Small, menu | Little used on EFI, little gain over A |
| D | systemd-boot | Clean A/B with boot counting | **Needs systemd as init in Buildroot** (facts): against the image's own init |

### 4. Where the system lives (the system / data split)

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The system is the EFI file of option 3A**: kernel + firmware + the whole user space (busybox, glibc, dropbear, later the launcher and `ariel-run`) in the built-in initramfs. Nothing of the system is on a writable partition; `/` is in RAM, rebuilt at every boot | The update is one file; the system can never be half-written or changed by a title; nothing to mount before init runs | **The user space costs RAM** while it runs (the uncompressed cpio stays resident): the build prints its size and the boot reports it; against the memory budget of about 500 MiB for the system (`docs/ROADMAP.md`, Phase 6) |
| B | A kernel EFI file + a read-only squashfs of the user space beside it on the ESP, mounted by a small initramfs | Only touched pages in RAM | Two files per system version; a mount step before init |

If A's cpio passes **64 MiB** once FFmpeg and the libraries are in, the image moves to B (the
threshold is a proposal, about an eighth of the system budget).

### 5. Partitions

| | Model |
|---|---|
| **A** (recommended) | **GPT, two partitions.** (1) ESP, FAT32, **512 MiB**, label `ARIELBOOT`: `EFI/BOOT/BOOTX64.EFI`, room for a second system file (A/B, point 9) and `ARIEL/` (the boot log and the SSH key, point 6). (2) Data, ext4, label `ARIEL-DATA`, **256 MiB in the image**, the last partition. **On the first boot the system itself grows it to the end of the disk**: moves GPT's backup header to the disk's end (`sfdisk --relocate gpt-bak-std`), grows partition 2 (`sfdisk -N 2`), `resize2fs`, then writes a marker so it never runs again. The image file is under 800 MiB; no PC tool partitions anything |
| B | The same, not grown: the user grows it with a PC tool | Nothing runs on the board's disk | A 256 MiB data partition is useless for titles; a PC tool step |
| C | Only the ESP in the image; the data partition created on first boot (`mkfs`) | Smallest file | The tree exists only after a first boot; the QEMU test of the data mount needs the first boot to run |

**The data partition is the PS5 tree.** The partition is mounted at `/mnt/ariel` and its `user/`,
`system_data/` and `data/` are bound at the console's own paths `/user`, `/system_data`, `/data`
(on the image `/` is the system's, so option 1B of `sdk/PROPOSAL-storage-layout.md`, rejected on
Bazzite for mixing with Fedora's `/`, becomes possible); `ARIEL_ROOT=/`. Titles at
`/user/app/<title id>/`, saves at `/user/home/<%08x>/savedata_prospero/...`, as there. The
resolver accepting `ARIEL_ROOT=/` is checked when `ariel-run` joins the image.

### 6. The init and the first boot

Ariel's own init as `/init` in the initramfs, no systemd. **First image: a busybox `sh` script**
(readable, enough for mounts and services); it becomes a C program when it starts supervising the
launcher (the step after). In order, each step printing a marker `ARIEL-INIT: <step> ok|FAIL` to
the serial line (`console=ttyS0,115200`) and to `tty1`:

1. Mount `proc`, `sys`, `devtmpfs`, `tmpfs` on `/run` and `/tmp`.
2. Find the ESP and the data partition by label, on the disk the system booted from; first boot:
   grow (point 5); `e2fsck -p`; mount; bind the PS5 tree.
3. Report: kernel, the initramfs size, `MemTotal`, `mem_info_vram_total`, any line
   `Direct firmware load ... failed` from the kernel log, `/dev/dri/card*`.
4. Network: `udhcpc` on the first Ethernet interface with a link; hostname `arielos`.
5. SSH: dropbear, **root by key only** (no password login exists). The key: **`ARIEL/authorized_keys`
   on the ESP**, a file the user copies after writing the image (the ESP is FAT, Windows shows it).
   So the image carries no key and is the same file for everyone. The host key is made on the first
   boot and kept on the data partition (`/system_data/priv/arielos/dropbear/`, Ariel's name), so
   it survives system updates.
6. Write the boot log (markers + kernel log) to `ARIEL/boot.log` on the ESP and unmount the ESP:
   if SSH does not come up on the first board boot (an unknown NIC driver is the likeliest cause),
   the log is readable on the PC.
7. `tty1` shows the version, the IP address and `ssh root@<ip>`; then a shell on `tty1` stays off.

Alternative for 5: the key built into the image from a local file outside git (`os/local/`,
ignored). It saves the user one copy, but each build is then personal.

### 7. The kernel

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **6.18.y longterm (6.18.62 today), `PREEMPT_RT`**, pinned in `os/br2-external` with its hash; moved to the 2026 longterm once kernel.org names it | Maintained, pinned (`docs/MINI-SYSTEM.md`: pin an LTS); the same Cyan Skillfish firmware list as 7.3 | Older than the 7.2 the board was measured on: amdgpu changes between them not inventoried, so the board boot decides |
| B | 7.3.y stable | Nearest to the measured 7.2 | Out of maintenance within months; a moving pin |

Configuration: Buildroot's x86-64 defconfig base plus one fragment `os/kernel/arielos.fragment`
(EFI stub, built-in command line, `PREEMPT_RT`, amdgpu built in, USB storage / xHCI / HID,
`xpad`, the NIC candidates and QEMU's `virtio` / `e1000`, ext4, vfat, `FW_LOADER`).
`CONFIG_MODULES` stays on for the small kernel module of `docs/MINI-SYSTEM.md` item 4.
**`os/kernel/check-config.sh FRAGMENT .config`**: every line of the fragment (`CONFIG_X=y|m|value`
and `# CONFIG_X is not set`) must be in the final `.config` exactly, because `olddefconfig`
drops a wrong or unmet symbol silently. It runs after every kernel configure and fails the build.
Its control: a fragment with `CONFIG_ARIEL_DOES_NOT_EXIST=y` must fail, and a symbol with an
unmet dependency must fail.

### 8. The firmware

Only the Cyan Skillfish blobs, **the list taken from the pinned kernel itself**:
`os/kernel/amdgpu-firmware.sh` greps `MODULE_FIRMWARE("amdgpu/cyan_skillfish...")` in its
`drivers/gpu/drm/amd`, copies exactly those files from the pinned linux-firmware into the
initramfs' `/lib/firmware/amdgpu/`, and fails if any is missing, except the names in a short
allow list, each with its reason: today only `cyan_skillfish_gpu_info.bin` (absent from
linux-firmware, optional to the kernel, facts). A list of files typed by hand is never used.
Control: a name added that linux-firmware lacks, not in the allow list, must fail. On the board the boot report
(point 6, step 3) lists any `Direct firmware load ... failed`, so a blob the kernel asks for but
does not name shows there.

### 9. Updates

| | Model |
|---|---|
| **A** (recommended now) | **One slot**: an update replaces `EFI/BOOT/BOOTX64.EFI` (by the system over the network or by the user on the PC). The data partition is never touched. The ESP is sized for two |
| B (later) | **A/B**: `EFI/ARIEL/A.EFI` and `B.EFI`, two firmware boot entries (`efibootmgr`, run by the system on the board), the new one tried once (`BootNext`) and kept only if it reports healthy; `BOOTX64.EFI` the last good one for a first boot from removable media. Proposed separately when the system can update itself |

### 10. The offline test

`os/build.sh test`, in the builder container, on a copy of the image (the original file is never
changed): the test key added to the copy's ESP with `mtools` (a file write inside a file),
`qemu-system-x86_64 -machine q35 -m 4G` with OVMF, the copy as a raw disk, user networking with
SSH forwarded to the host. Judged:

1. Every `ARIEL-INIT` marker `ok` on the serial line within 180 s (KVM is used if the container
   has it, else TCG; the timeout is set from the first TCG run, measured, and recorded).
2. The first boot grows the data partition: the copy is extended by 1 GiB before booting, and
   the data partition's size after is within 1 MiB of the expected (GPT alignment).
3. `ssh -i test_key root@localhost -p <port> cat /proc/version` answers with the pinned kernel.
4. A second boot of the same copy does not grow again (the marker).

Controls, each must fail: no disk (no marker); the copy's `BOOTX64.EFI` with its `MZ` header
zeroed (OVMF refuses it); SSH with a key not in `authorized_keys`. **QEMU proves no GPU**:
`amdgpu` finds no device there; only the board shows `/dev/dri/card*`.

### 11. The real-time tuning (`isolcpus`, `nohz_full`, IRQ pinning)

Not decided (`docs/DECISIONS.md`, 2026-11-10). **Recommended: the `PREEMPT_RT` kernel from the
first image, the tuning after Phase 5.** Phase 5 compares against RADV on Bazzite; Phase 6's own
close compares the same binary on Bazzite, isolated Bazzite and the image, so the tuning is
what that comparison measures, and it is worth adding with that comparison ready. The
alternatives: all tuning now, or a non-RT first image.

## The board survey (when the board returns, `gfx-ok`, no screen, no sudo where avoidable)

On Bazzite, read only: `lspci -nnk` (NIC, USB, audio and their drivers), `lsmod`, the running
kernel's `/boot/config-$(uname -r)` (the symbols the fragment needs: compared by a script, not by
eye), `ls /sys/firmware/efi` (UEFI), `mokutil --sb-state` (Secure Boot), the `amdgpu` firmware
lines of the kernel log (needs `journalctl -k`; sudo if the user cannot read it). The results go
to `docs/BOARD-FACTS.md` and fix the fragment's NIC.

## Steps and checks

1. **The builder** (`os/docker/Dockerfile`, `os/build.ps1`, `os/build.sh`): the image builds,
   the tarball hash checked; control: a wrong hash in the repository stops it.
2. **The kernel and its checks**: `check-config.sh` and `amdgpu-firmware.sh` with their controls;
   a kernel builds with the fragment.
3. **The first image**: init, partitions, dropbear; `os/out/arielos-0.1.img` + `.sha256`.
4. **The offline test** (point 10), with its three controls.
5. **The board survey** (above), then the fragment's NIC.
6. **The board boot**, the author at the board: written by the author with Rufus (DD mode) or
   balenaEtcher to the USB disk, Secure Boot as the survey found, the USB chosen in the boot menu;
   judged by SSH (`/dev/dri/card*`, no failed firmware load, the data partition at the disk's
   size) and by `ARIEL/boot.log` read on the PC. Bazzite on the NVMe is not touched.
7. Documents: `os/README/board.md` (the user's steps: write, Secure Boot, boot menu, what the screen
   shows, the SSH key file, SSH), `docs/MINI-SYSTEM.md`, `docs/WORKFLOW/tests-and-commands.md` (the commands),
   `docs/BOARD-FACTS.md`, `TODO.md`.

## To decide

1. The builder as Buildroot's own `support/docker` recipe, volumes for the build, wrappers, the
   image copied to `os/out/` (**A**)?
2. Buildroot **2025.02.19 long-term**, the project's pins in `os/br2-external` (**A**), or
   2026.08.1 (B)?
3. No boot loader: the kernel's EFI stub as `BOOTX64.EFI` (**A**)?
4. The whole system in the built-in initramfs, one file (**A**), moving to a squashfs beside it
   (B) past 64 MiB?
5. GPT: ESP 512 MiB + ext4 data, grown to the disk's end by the system on its first boot (**A**);
   the data partition bound at the console's own `/user`, `/system_data`, `/data`, `ARIEL_ROOT=/`?
6. The init as a busybox script first, the SSH key as a file the user copies to the ESP (point
   6), or built in from a local file (alternative)?
7. Kernel **6.18.y longterm** with `PREEMPT_RT` (**A**), or 7.3.y (B)?
8. The firmware list taken from the kernel, as in point 8?
9. One slot now, A/B proposed later (**A**)?
10. The offline test and its controls as in point 10?
11. The real-time tuning after Phase 5, the RT kernel from the first image (recommended), all
    now, or a non-RT first image?
