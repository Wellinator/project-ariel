# ArielOS: the system image (Phase 6)

The design is `sdk/PROPOSAL-system-image.md` (approved 2026-11-10). Built in Docker only; the
only output is an image file in `os/out/` that the user writes with their own program. No tool
here writes a disk or a device.

**State: step 6 of 6 done, the image boots on the board** (0.3 from a pendrive, 2026-11-13:
`ready` at 13.9 s, DHCP on `eth0`, SSH by key, `first-boot-check.py --target board` 0 failures:
kernel 6.18.62, `Initialized amdgpu`, `/dev/dri/card0`, 6144 MiB of VRAM; "The third board
boot" ([board.md](README/board.md))). Offline it boots in QEMU (`os/out/arielos-0.3.img.xz`, `os/build.sh test`: every
init step, the first-boot grow, SSH by key, a second boot; QEMU proves no GPU). The board's own
hardware: `docs/BOARD-FACTS/sound-titles-image.md`, "The image's hardware" (UEFI, no Secure Boot support, the NIC on
`r8169`).

## Parts

- [Build and files](README/build.md): How the image is built: what you need, the commands, and the files of `os/`.
- [Kernel, image layout, offline boot test, firmware](README/kernel-image.md): The pinned kernel and its patches, the disk image and its init steps, the QEMU boot test, the firmware, and the Buildroot release check.
- [Hardware stages: GPU clock, gamepad, audio, watchdog](README/hardware.md): What the image sets for the board's hardware: the GPU clock, the gamepad's kernel settings, audio through the screen, the hardware watchdog.
- [Packages on the image](README/packages.md): The libraries and programs the image builds: the launcher's and `ariel-run`'s libraries, the SDK, the launcher, `ariel-run`, the speech engine (eSpeak NG), the licence texts and the About list, SDL's controller database.
- [Games and storage](README/storage.md): Where games go on the data partition, games on a USB drive, copying over SFTP.
- [PID 1, launcher at power on, login, update](README/boot-system.md): PID 1 in C, the launcher supervised at power on, the power button, logging in, updating the system.
- [The fonts on the boot partition, and an update](README/boot-fonts.md): who brings the CJK fonts to a disk, what a console updated over the network lacks, the partition held by a title.
- [Booting the board and the board sessions](README/board.md): The user's steps to boot the board, the board session plan, and the first three board boots.
