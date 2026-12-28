# systemd-boot as ArielOS's boot loader: facts and a QEMU trial (2026-12-26)

Step 1 of `sdk/PROPOSAL-system-update.md`. **Answer: systemd-boot fits, on the evidence of its source
and of QEMU + OVMF. The board's firmware starts it and lets it count (2026-12-28)** (last section but one).

Source read: systemd **v256.17**, the version Buildroot 2025.02.19 pins; the archive's SHA-256 is the
one in `package/systemd/systemd.hash` (`72568721...7cbcb`). `file:line` below is in its
`src/boot/efi/` unless a path is given. Later versions were not read. EDK2 lines are of
`edk2-stable202211`, the release the trial's OVMF (Debian 2022.11-6) is built from.

## 1. EFI variables it writes

Vendor GUID `4a67b082-0a4c-41cf-b6c7-440b29bb8c4f` unless said. Every write goes through
`efivar_set_raw` (util.c:11-17), which always adds boot and runtime access; "non-volatile" is only
there when the caller passes it.

**Volatile (RAM, gone at the reset), every boot, not avoidable by configuration:**
`LoaderTimeInitUSec`, `LoaderInfo`, `LoaderFirmwareInfo`, `LoaderFirmwareType`, `LoaderFeatures`,
`LoaderImageIdentifier`, `LoaderDevicePartUUID` (boot.c:2595-2612), `LoaderEntries` (2493),
`LoaderEntrySelected` (2502), `LoaderTimeExecUSec` (2435), `LoaderBootCountPath` when an entry was
counted (1402), `LoaderTimeMenuUSec` when the menu is shown (2767), and `ShimRetainProtocol` under
shim's GUID (shim.c:107).

**Non-volatile (the firmware's flash):**

| Variable | When | How it is avoided |
|---|---|---|
| `LoaderEntryLastBooted` written (boot.c:2513) | only with `default @saved` | do not use it |
| `LoaderEntryLastBooted`, `LoaderEntryOneShot`, `LoaderConfigTimeoutOneShot` deleted (2516, 1615, 1602) | only if the variable exists: `efivar_unset` reads first (util.c:67-80) | not by configuration. Ariel never makes them; another systemd-boot on the same board could |
| `LoaderEntryDefault`, `LoaderConfigTimeout`, `LoaderConfigConsoleMode` (1110-1136) | keys pressed in the menu | `timeout menu-disabled`: no key is read (2745-2747) |
| `OsIndications` (628) | the "Reboot Into Firmware Interface" entry | `auto-firmware no` |
| `BootNext` for Windows (2039) | `reboot-for-bitlocker` | off by default |
| Secure Boot keys, `CustomMode` (secure-boot.c:66, 180) | setup mode and `loader/keys` present (boot.c:2523-2529) | `secure-boot-enroll off` (default is `if-safe`, 1568) |

- **Random seed**: writes a file on the ESP, never a variable, and only if `loader/random-seed` exists
  (random-seed.c:191-201). Ariel does not create it. `LoaderSystemToken` is only read (50-72); `bootctl`
  writes it, which Ariel does not have.
- **TPM**: measurements extend PCRs and the event log, not variables; `-Dtpm=false` leaves them out.
- A `LoaderEntryDefault` or `LoaderConfigTimeout` already in the flash **overrides** `loader.conf`
  (1593-1597, 1754-1759).

To make the rule hold by construction, a one-line patch can make `efivar_set_raw` refuse the
non-volatile flag, and the same in `set_custom_mode`, which calls `SetVariable` itself (proposed,
not done).

## 2. How a type #1 entry is started

- `efi` (or `linux`) names a file on the partition the loader came from (boot.c:1458-1473, 2631). An entry
  whose file is missing is dropped (1509-1513). No `.osrel` is asked for. The system file has
  none, so it cannot be a type #2 entry.
- `image_start` (2360): `make_file_device_path(entry->device, ...)`, then `LoadImage` with that path and no
  buffer (shim.c:92), then `StartImage` (2436). `options` become `LoadOptions` (2427-2429).
- **DeviceHandle is the ESP**: EDK2 finds the file system handle from the path
  (`MdeModulePkg/Core/Dxe/Image/Image.c:1224`) and stores it (1350). The trial confirms it.
- The kernel gives the built-in command line, then the entry's `options`, then `ariel.bootpart`.
- `efi` is the better key: `linux` also adds a compatibility entry point and a command line from SMBIOS
  (2419-2425, 2442), which Ariel does not need.

## 3. Boot counting

- **The rename comes before the start**: `boot_entry_bump_counters` (2787), then `image_start` (2793).
  So a hang, a panic and a power cut all count. The entry's `.conf` is renamed and flushed
  (1387-1397); the system file is not touched.
- **A failed rename is ignored** (2787 drops the result): the system starts uncounted, every time. On
  media the firmware cannot write there is **no way back**.
- **A next name that is already on the disk refuses the rename**, so that entry starts uncounted, every time: seen with
  OVMF 2026-12-27 (`+3` beside `+2-1` of one system: 7 panics, both names unchanged, the previous system never
  started; `os/image/update-boot-test.sh`, 13). So Ariel never gives a start's number (`DONE`) back.
- **Two entries of one system**, equal but for the counter: the file's name decides (`strverscmp_improved`, 1711), the
  higher left first, and one with a counter before one without. Seen the same day: `+3-1` beside `+2-1`, 5 starts, then the
  previous system.
- EDK2's FAT driver removes the old directory entry, then makes the new one (`FatPkg/EnhancedFatDxe/Info.c`,
  `FatRemoveDirEnt` then `FatCreateDirEnt`). A power cut in between can lose that entry; the other one is
  not touched. The previous system must therefore always have an entry with no counter.
- **Order** (`boot_entry_compare`, 1674-1726): entries with 0 tries left last; then `sort-key`; then
  `machine-id`; then `version`, newest first; then the file name. A counted entry with tries left
  sorts as a good one. The first is chosen (1771-1776) unless `default` names one: **Ariel must not set
  `default`**, or a bad entry could still be chosen.
- **Every entry bad**: no refusal. The newest bad one starts, each time; its count goes on
  (`+0-3`, `+0-4`, ...: 1352-1353).
- **A file that does not load** (`LoadImage` fails) ends the loader (2793-2795): the next entry is not
  tried in that power-on, and the firmware goes on with its own boot order. Each of the 3 tries then
  needs a restart by the user. The hash check before the install is what makes this case rare.

## 4. Building it alone

Yes: `meson setup`, then `ninja src/boot/efi/systemd-bootx64.efi`: 28 steps, 2 s, **147,968 bytes**.

- Options: `--auto-features=disabled -Dmode=release -Dbootloader=enabled -Defi=true -Dtpm=false
  -Dsbat-distro= -Dman=disabled -Dtests=false`.
- Host tools: meson 0.60 or later (1.0.1 used), ninja, gperf, python3 with jinja2 and pyelftools
  (`meson.build:13, 692, 1732, 1888`). `gnu-efi`, which Buildroot's recipe selects, is not needed.
- `meson setup` still asks for libcap, libmount and libcrypt (`meson.build:1050-1055, 1165`), though the
  EFI program links none of them.
- Built here natively with Debian's gcc 12.2, offline. **Not tried**: Buildroot's cross compiler.
- Licence: LGPL-2.1-or-later in every file of `src/boot/efi` and `src/fundamental` (their SPDX lines). It
  is a separate program; the release must carry its source and licence text, and a row in
  `THIRD-PARTY.md`.

## 5. Marking a boot good

`systemd-bless-boot` renames `NAME+LEFT-DONE.conf` to `NAME.conf` without overwriting, then syncs the
folder and the file system (`src/boot/bless-boot.c:277-294, 441-476`). For Ariel this is a `mv` and a `sync` on the ESP.
It learns the name from `LoaderBootCountPath`; Ariel can put `ariel.system=<version>` in the entry's
`options` and read `/proc/cmdline`, with no EFI variable involved.

## The trial

`os/image/loader-trial.sh`, in the builder container: QEMU 7.2 (TCG) + OVMF, the published 0.1.0 image on a USB
disk, the variable store kept between a case's boots. Final run: 17 PASS, 0 FAIL.

`loader.conf`: `timeout menu-disabled`, `editor no`, `auto-entries no`, `auto-firmware no`,
`secure-boot-enroll off`. Entries: `title`, `sort-key arielos`, `version`, `efi`, `options ariel.system=<version>`.
Both systems are the same 0.1.0 file; "0.1.1" is only the entry's version. The broken one is
either the same kernel with `rdinit=/broken panic=1` (it panics and restarts by itself: "stops early")
or the file with its `MZ` zeroed ("does not load").

| | Case | Result |
|---|---|---|
| a | one good entry | ready; `ariel.bootpart` = the image's ESP GUID |
| a | a newer, working `+3` | chosen first; `+2-1` on the disk; `ariel.bootpart` = the guest's `blkid` PARTUUID; renamed over SSH; the next boot takes it, no counter |
| b | stops early, `+3` | 3 panics, then 0.1.0 ready, 71 s, one power-on, nobody touching it; `+0-3` left |
| b | does not load, `+3` | `+2-1`, `+1-2`, `+0-3` over three power-ons, none starts a system; the 4th starts 0.1.0 |
| c | control: stops early, no counter | 5 panics, 0.1.0 never started |
| - | the entry read only (the rename refused) | 5 panics, 0.1.0 never started, still `+3` |
| - | both entries `+0-3` | 5 panics of the newest, 0.1.0 never started, `+0-8` |
| d | the store, all records, deleted ones too | per boot `ConIn` x4, `ConOut` x6, `ErrOut` x4, `MTC` x1, **the same as with no loader** |
| d | control: `default @saved` | `LoaderEntryLastBooted` appears |

What (d) shows: the loader added no non-volatile write in 11 of its starts (a1-a3, b1's four, f1-f4). The four
names are OVMF's own; `MTC` is EDK2's boot counter. c1, r1 and z1 were not judged for (d).

## Found on the way

**The 0.1.0 kernel has EFI runtime services on**, in QEMU: "efivars: Registered efivars operations", and
`efivarfs` mounted read only listed the loader's variables. `sdk/PROPOSAL-ssd-install.md:59-60` and kernel
patch 0006 say they are off. Linux 6.18.62 has `EFI_DISABLE_RUNTIME` "default y if PREEMPT_RT"
(`drivers/firmware/efi/Kconfig:236-238`), so why they are on was not found. Nothing mounts `efivarfs` in the
image, and no write was seen.

## What step 2 needs

1. A kernel panic timeout: the trial used `panic=1` on the entry; without one a panic waits for the user.
2. The previous system's entry without a counter, never replaced while the new one is unproven.
3. No `default` in `loader.conf`, no `loader/random-seed`, no `loader/keys`.
4. A new entry written last, after its system file is on the disk and read back.

## As built (step 2, 2026-12-26)

The package `ariel-systemd-boot` builds the loader with Buildroot's cross compiler. Two patches: every
non-volatile variable write or delete is refused, and the loader's own settings in the flash are
read as absent (a one-shot choice that can no longer be deleted would be obeyed for ever); meson does not ask for the
libraries only the rest of systemd needs. The panic timeout is 10 s. The tests and what a power cut
leaves: `os/README/boot-system.md`.

## What only the board could prove

**On the board, 2026-12-28**: a USB drive with a system that panics (`rdinit=/broken panic=5`, 3 tries) before the
published 0.1.0. The author saw three failures, each restarted by itself, then the launcher. Read over SSH afterwards: the
entry's name ends in `+0-3`, and the running system's command line has `ariel.system=0.1.0`. So the first two points
below are proven, and of the third that a panic's restart comes back to the same drive. The rest was not looked at.

- That its firmware starts the loader from `EFI/BOOT/BOOTX64.EFI` and that `DeviceHandle` is the ESP there.
- **That its FAT driver renames** (the counter really goes down on the drive). If not, no way back.
- What it does after the loader returns with an error, and that a panic's restart comes back to the same drive.
- That its flash gets no write: the variables listed before and after, from another system.

## If the board refuses it: our own program (outline)

One EFI program, about the same rule, no variable calls at all: find the partition from its own
`DeviceHandle`; read a small state file (two slots: file name, version, tries left, good or not) kept in
two copies with a checksum and a sequence number; pick the newest slot that is good or has tries left, else the good
one; write the lowered count over the older copy **in place** (no rename) and flush; if that write fails,
start the good slot, not the new one; `LoadImage` / `StartImage` with the ESP's device path; if the load fails,
try the other slot at once. The last three points improve on systemd-boot; the cost is boot code of our own to
prove on real firmware.
