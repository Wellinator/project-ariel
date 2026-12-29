# The CJK fonts: in the system's file, then on the boot partition

Part of [boot-system.md](boot-system.md), "Updating the system". The design: `sdk/PROPOSAL-font.md`, Amendments 1 and 2;
how the image gets them: [packages.md](packages.md), "The system's fonts".

A title opens the three CJK fonts (57.7 MB) from the boot partition, `ARIEL/fonts/`. **Every system file carries them**
(since 2026-12-28), so whatever brings the `.efi` brings the fonts, with no network after it: `ariel sync`, a copy by hand,
the launcher's screen, 0.1.0's and 0.1.1's own updaters. A drive written with the image has them in place already.

**In the file.** `arielos-<version>.efi` is the kernel, then the three fonts as xz streams, each on a multiple of 4096 bytes
(`board/arielos/post-image.sh`). They are in no section of the EFI program and not in the initramfs: the firmware and the
loader read them with the file and drop them, and they take no RAM while the system runs. `usr/lib/arielos/boot-fonts.list`
(hash, name, size, compressed size) and the kernel's length, from its own header, say where each one is.

**At every start** the bring-up runs `usr/lib/arielos/boot-fonts` in the background, just before the launcher:

| On the boot partition | What happens |
|---|---|
| the three, each with its size | nothing is written |
| one missing, or of another size | unpacked from the running system's own file as `.NEW`, synced, read back from the drive, checked against its SHA-256, renamed |
| no room, a drive that takes no write, held by a title or by another program | a line `ARIEL-FONTS: FAIL not on the boot partition: <why>`; the fonts go to `/run/ariel/fonts`, 57.7 MB of RAM until the restart, and the next start tries again |

- A title that opens a CJK font meanwhile waits for it, 120 s at most (`/run/ariel/fonts.lock`, `system/libs/font_files.c`),
  and then as long again if the partition is still being written.
- A restart or a power off asked while the fonts are written waits for them when the system is on trial ("marked good" needs
  the partition). Pulling the plug then costs one of its three tries, and the next start writes the fonts again.
- A power cut leaves `.NEW` files at most; the next start removes them and writes the fonts.
- A font of the right size with wrong bytes is not seen at the start (it would be 57.7 MB read each time). The title that opens it
  stops and the message names the file: delete it on a PC, and the next start writes it again.
- The log's lines begin with `ARIEL-FONTS:` (`/run/ariel/init.log`, the serial line). They come after the last save of
  `ARIEL/boot.log`, so they are not in it.
- A system started by hand, with no file of its own on the boot partition, cannot write them, and says so.
- No update removes a font. A name carries 8 digits of its hash, so the two systems of a disk share a font that is the same and
  never take each other's.

**With the two systems:**
- One writer at a time: `flock` on `/run/ariel/update.lock`, a file that stays. An update asked for while the fonts are written is
  refused and says to try again in a minute; "marked good" waits, 120 s at most; the log of a launcher given up is saved
  when they end ("launcher log waits", `os/init/init.c`).
- `ariel-update`, `system-boot` and `boot-fonts` mount the partition on one folder, `/run/ariel/update-esp`, and each clears what
  a killed one left there.
- What is copied is read back from the drive. Another program's mount to write would keep it in memory: an update beside one is refused.
- While a title has one of these fonts open the kernel refuses a mount to write. An update is refused: close the title. The
  try counter of a new system, the mark of a failed start and the launcher's log are written all the same: the title's
  read-only mount is joined and made writable for that moment (`system-slots` `ss_join`, `os/init/init.c`). Otherwise a good
  system with such a title open at its 60th second would use up its three starts. The move from 0.1.0's layout reads its copies
  back from the drive, so it waits for the next start.

**Measured** (2026-12-28, 0.1.2-dev; QEMU without KVM on a PC doing other work, so its times only compare):

| | Before | With the fonts inside |
|---|---|---|
| `.efi` | 43,578,368 bytes | 76,783,092 (33,204,724 of fonts) |
| QEMU's start to the kernel's first line, best of 4 (all 4) | 10.0 s (10.0 to 12.0) | 10.6 s (10.6 to 17.2) |
| `MemAvailable`, the fonts in place, of 4 GiB | 3,851,452 KiB | 3,853,032 KiB: no difference |
| initramfs resident, of its 64 MiB | 57.5 MiB | 57.5 MiB |
| the image, `.img.xz` | not measured: about 77 MB | 110,022,424 bytes |
| the three written and read back, once | - | 38 s and 25 s (two runs); the launcher was already up |

**Room** on the 256 MiB boot partition: 129,697,792 bytes free with one system and the fonts; a second system and 16 MiB of logs
need 93,560,320. With two systems about 53 MB stay free, so:
- a power cut in the last moment of the move from 0.1.0's layout can leave a system file's clusters taken by no file. The next
  update then has no room and says so: repair the partition on a PC (Windows: the drive's Properties, Tools, Check; Linux:
  `fsck.fat -a`). The system itself starts as before;
- another version of a CJK font would not fit beside this one: before one changes, the fonts neither system lists must be
  removed (`TODO/part1-phase6-image.md`).

The board, not measured: 0.1.1's `ariel-update` wrote and read back 41.5 MB there in 11 s
(`sdk/PROPOSAL-system-update.md`, point 6), at least 3.8 MB/s each way. By that the 33.2 MB more to read add at most 8.8 s to each start, if
the firmware reads as fast as Linux, which is not known, and the first start's fonts take about 24 s
(33.2 MB read, 57.7 MB written and read back) and their unpacking (2.7 s on a PC).

Checked: `os/image/boot-fonts-test.sh` (QEMU: written, cut, no room, a drive that takes no write, the fonts damaged, from 0.1.1) and
`os/image/update-test.sh` parts 8 and 9 (a folder in place of the partition, a cut at every write).

**On the board, 2026-12-29** (`v0.1.1-15-g4095911`, sent by `ariel sync` to the 29 GiB drive with the published 0.1.1 on it):
the firmware starts the file with the fonts after the EFI program; "ready" at 17.1 s of the kernel's clock (17.2 s on 0.1.1;
the firmware's own reading of the bigger file is before that clock and was not measured); the three fonts written and read
back in 21 s, the launcher already up; marked good at 77 s. The author then played title I, whose start opens CJK sets:
no fault seen.
