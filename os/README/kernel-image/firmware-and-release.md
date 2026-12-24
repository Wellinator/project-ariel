# ArielOS image: the firmware and the Buildroot release check

Part of [Kernel, image layout, offline boot test, firmware](../kernel-image.md), in [the ArielOS image document](../../README.md).

## The firmware

`ariel-firmware` installs, into `/lib/firmware/amdgpu/` of the target, exactly the files named by
`"amdgpu/cyan_skillfish..."` strings in the pinned kernel's `drivers/gpu/drm/amd`: in 6.18.62, nine
(`gfx_v10_0.c` six, `sdma_v5_0.c` two, `amdgpu_device.c` one). They come from linux-firmware
**20250211**, the version and hash of Buildroot 2025.02.19's own `linux-firmware` package: the
Cyan Skillfish files last changed in linux-firmware on 2022-02-18 (git.kernel.org log), so a newer
tag would carry the same bytes. `cyan_skillfish_gpu_info.bin` is not in linux-firmware and the
kernel asks for it only without an IP discovery table, as optional: the one allowed absence.
Control: an invented name not in the allow list must fail.

The NIC's (image 0.4): every board boot logged `r8169 0000:04:00.0: Unable to load firmware
rtl_nic/rtl8168h-2.fw (-2)`; the link came up at 1 Gbps without it. `os/kernel/nic-firmware.sh`
takes the chip name r8169 prints for the board's NIC (`eth0: RTL8168h/8111h, ...`, set once as
`ARIEL_FIRMWARE_NIC_CHIP` in `ariel-firmware.mk`), finds its entry in `rtl_chip_infos[]` of the
kernel's `drivers/net/ethernet/realtek/r8169_main.c` (52 entries in 6.18.62, all parsed), and
copies the file its `FIRMWARE_*` macro names: `FIRMWARE_8168H_2` = `rtl_nic/rtl8168h-2.fw` (976
bytes, SHA-256 `0b4beab0...c8cec7e6`, from the same linux-firmware 20250211; its licence is the
text under `Driver: r8169` in `WHENCE`, now in the package's licence files). Controls (selftest
9b): an invented chip name fails; a real chip whose entry names no firmware (`RTL8168ep/8111ep`)
fails. `check-image.py` looks for the file in the initramfs (control 12d: an extra name the image
lacks fails, and only it). The firmware is loaded when `eth0` is brought up (8.26 s in the third
boot), long after the initramfs is in place.

`first-boot-check.py` missed it: judgement 3 matched only the loader's `Direct firmware load for X
failed`, and r8169 asks with `firmware_request_nowarn()` (`r8169_firmware.c`,
`rtl_fw_request_firmware()`), which suppresses that line (`FW_OPT_NO_WARN`,
`drivers/base/firmware_loader/main.c`), then prints its own `Unable to load firmware X (rc)`.
Judgement 3 now matches both; the third boot's log (0.3) fails it (`MISSING
rtl_nic/rtl8168h-2.fw`), as it fails 8, 9 and 10. Control in `build.sh test`: r8169's line added
to QEMU's log fails it (QEMU has no RTL8168h: no r8169 line of its own).

Result 2026-11-13: the build reinstalls `ariel-firmware` every time (its stamp does not see the
tree's scripts change); `rootfs.cpio` 16,685,056 bytes, the image `.img.xz` 22,796,708 bytes;
selftest 0 failures, 0 skipped; `os/build.sh test` 0 failures. Image 0.4-dev rebuilt, not written,
not booted. Not judged offline: r8169 taking the file on the board (no `Unable to load firmware`
line, judgement 3 of the next board boot) and what the firmware changes in the PHY.

## The Buildroot release check

`buildroot-2025.02.19.tar.xz.sign` (buildroot.org/downloads) carries the SHA256
`e5e58bff1da91f022f60cefdfe280140c08023cd0aeec1e5f6f9da0ea866d69c`. Its PGP signature was checked
once, 2026-11-10, in a `debian:bookworm-20250203` container: "Good signature from Arnout
Vandecappelle <arnout@rnout.be>", primary key `18C7 DF28 19C1 733D 822D 599E A500 D6EE 9CB0 E540`,
the key the `.sign` file names (`gitlab.com/-/snippets/4836881`). The Dockerfile then checks the
hash on every build. A new Buildroot version repeats this check and records it here.
