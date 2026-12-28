# ArielOS 0.1.1

ArielOS can now update itself. ArielOS is system software for the AMD BC-250: it boots the board from a USB drive straight into a console launcher that you drive with a gamepad. It loads PS5 games you own and dumped from your own console, with their files unmodified. Today only a few of them run.

**Already on 0.1.0?** This first update takes one manual step: "Update from 0.1.0", below. Writing the image again also works, but erases the drive.

## What is new

- **System updates**, in Settings > System > System Software. The console looks for a new version once each time it starts (you can turn that off) or when you ask. It downloads and installs only when you say so. Saves, settings and games stay.
- **A way back.** A new version that fails to start three times gives way to the previous one by itself.
- **4K, 1440p and 720p screens.** The launcher closed on them in 0.1.0; now its picture is scaled to the screen. The scaling was seen up and down on a 2560x1080 monitor, **never on a real 4K, 1440p or 720p screen**.
- **A monitor that is off or comes late.** The launcher now waits for it; 0.1.0 gave up after three quick tries. Tested only on a PC.
- **Sound.** Large sound mixes that a game hands to the PS5's audio processor are now computed, in the one form seen so far. One game stopped at its first such mix, after about 15 minutes of play. On the board, in a development build with the same sound code, that game met the same mix twice and went on; nobody has judged how it sounds yet. The calculation comes from the game's own code and was not compared with a PS5; other forms still stop the game with a code.
- **After a kernel panic** the board restarts by itself after 10 seconds. On the board this was seen with a test system set to 5 seconds.

### What was tested of the updates

- On the board: the published 0.1.0, with real saves and a game, was updated by the manual step below to a development image of 0.1.1. Every file of the saves and games partitions was the same afterwards.
- On the board: on a drive prepared with a system that panics as it starts, that system was tried three times, then 0.1.0 came back by itself.
- Only on a PC, in an emulator: a whole update through the launcher's screen, against a stand-in for GitHub.
- On the board: the new updater, run by hand in that development image, installed 0.1.1 beside it in 11 seconds. 0.1.1 started and was accepted, a game opened, and the 1509 files of saves and settings were the same.
- **Not seen yet on the board:** an update from the launcher's screen, and the way back when it is the launcher that fails. An update from the real GitHub needs a published version with the update files, and this is the first.

### What the updates do not do

- They are **not signed**. The console checks GitHub's HTTPS certificate, then the file's size and SHA-256. This shows that the file is the one published on this project's page. It does not protect you if somebody takes over that page.
- The way back covers a system that does not start: the launcher must show its first picture and keep running for a minute. It does not notice a broken pad, sound or game. If a new version hangs, turn the power off and on, up to three times.
- Put the USB drive first in the firmware's boot order. Otherwise a restart may start something else, and you must pick the drive again.

## Update from 0.1.0

0.1.0 has no update screen, so this one is done from a PC on the same network. Nothing on the drive is erased.

**This one update has no way back by itself.** Copy your saves (`/user/home`) to the PC first, and do not cut the power while it runs.

1. Download `arielos-0.1.1.efi` and `arielos-update.txt` from this release. Open the text file: the line `sha256` has the 64 characters you need in step 3.
2. Close any open game. In a terminal on the PC (PowerShell on Windows), in the folder of the download:

   ```
   scp arielos-0.1.1.efi ariel@<address>:/tmp/
   ssh ariel@<address>
   ```

   `<address>` is the board's address ("Files and logs over the network", below). The password is `ariel`, unless you added your own key.
3. On the board, in that SSH session:

   ```
   ariel-update --reboot /tmp/arielos-0.1.1.efi <SHA256>
   ```

It prints `done` and restarts into 0.1.1. If it prints `refused`, 0.1.0 is still in place and the line says why. Leave the launcher on for a few minutes after the first start: the system then moves to the new layout, and later updates have the way back.

**If the power is cut** at the wrong moment, between two renames at the end, the drive does not start. On a PC, in the folder `EFI/BOOT` of the `ARIELBOOT` partition, rename `BOOTX64.OLD` to `BOOTX64.EFI`: 0.1.0 starts again. **If Windows offers to format a partition, choose Cancel: it holds your saves.** Windows hides that partition: [how to open it](https://github.com/Wellinator/project-ariel/blob/v0.1.1/os/README/board.md), "Updating without writing the drive again".

## What works (seen on the board, on 0.1.0 or later)

- The board boots from the USB drive into the launcher, with gamepad and sound through the monitor.
- A game folder that a PC copied into the drive's `ARIEL-GAMES` partition is listed by the launcher. Games on a second USB drive in exFAT are listed and play from there.
- Home returns to the launcher and keeps the game open behind it.
- Ray tracing, in one game: with the game's own ray tracing option on, a run of almost four minutes had no errors. It has not been checked in other games.
- Pads by USB: those Linux handles as Xbox pads (`xpad`), and the DualShock 4.
- Copying a game from a USB drive to the console's storage, and deleting one from the console's storage or from a USB drive in exFAT.
- Notifications, the on-screen keyboard, the sign shown while a USB drive is read, the performance display's size and position, the frame rate cap, and the About page with the licence texts.
- When a game stops with an error, the launcher can save an error report to the USB drive.
- Login over the network with your own SSH key, for files and logs (below).

## Tested only on a PC so far

- Generic USB pads through SDL's controller database.
- Game drives in FAT32 and NTFS (NTFS is read only).
- Moving a game, deleting one from the internal SSD, and the handling of a drive that stops answering. On the board the SSD's delete was tried and refused, because the SSD had not been closed cleanly by its other system; a move was refused because the launcher cannot move apps kept in `/data/homebrew` yet.
- Login over the network with the password `ariel` (below).

## What does not work, or can go wrong

- **Only a few games run today.** One that needs something Ariel does not have stops with a code: `AR-` and three digits, explained in [the list of codes](https://github.com/Wellinator/project-ariel/blob/v0.1.1/docs/ERROR-CODES.md).
- **Known issue:** what is drawn over an open game (the Home menu, the performance display, messages, the keyboard) is not scaled yet. Its text is half as tall on a 4K screen, and too large for its boxes at 720p.
- Games are not isolated from the system: run only your own dumps.
- PlayStation Network is always offline. There is no Wi-Fi and no Bluetooth: network by cable, pads by USB.
- The DualSense has never been tried. Touch, motion and rumble do not work yet on any pad.
- A USB drive that stopped answering froze the launcher for minutes in a development image. The fix, in since 0.1.0, has not been seen on the board; a running game that reads such a drive still waits.
- Do not pull a drive while the launcher writes to it: the launcher then refuses to write there until you check the drive on a PC. A deleted game is gone: there is no trash bin.
- ArielOS cannot be installed on the internal SSD, and has no backup of saves. Trophies are not shown.
- Ariel is tested on one board, with one 2560x1080 monitor. That board gives 512 MB of its memory to the GPU (a BIOS value; the stock BIOS gives 8 GB). With another split, games may get less memory.

## What you need

- An AMD BC-250 with its power supply, a monitor, a USB gamepad, and an Ethernet cable for the network.
- A USB drive for the system: **writing the image erases all of it.** An 8 GB drive has been used; your games need room too.

## Write the image (a new drive)

1. Download `arielos-0.1.1.img.xz` and `arielos-0.1.1.img.xz.sha256` into one folder.
2. Check the file. In Windows PowerShell, `Get-FileHash arielos-0.1.1.img.xz` must show the first word of the `.sha256` file (capitals do not matter). On Linux: `sha256sum -c arielos-0.1.1.img.xz.sha256`.
3. Write the `.img.xz` as it is with Rufus (choose DD if it asks for a mode) or balenaEtcher. Check the drive's letter, size and name twice.
4. Plug the drive into the board, power on and pick it in the firmware's boot menu. The first boot turns the rest of the drive into `ARIEL-GAMES`.
5. Turn the board off: the power button at the top of the launcher, then **Power off**. On the PC, copy each game's folder, the one with `eboot.bin` and `sce_sys`, into `ARIEL-GAMES`. If Windows offers to format another partition, choose Cancel: it holds your saves.

## Files and logs over the network

ArielOS answers to SSH and SFTP, with full control of the system: read its logs (`/run/ariel`, gone at power off), copy your saves (`/user/home`), run commands. Put large games on `ARIEL-GAMES` with a PC instead: SFTP cannot write there.

- Log in with `ssh ariel@<address>`, password `ariel`. For files, use WinSCP or FileZilla: protocol SFTP, port 22, the same user and password.
- The screen shows the address just before the launcher starts. In your router's list the board calls itself `arielos`.

**Anyone on the same network can log in with this password.** Your own key in `ARIEL/authorized_keys` turns the password off: [how to add it](https://github.com/Wellinator/project-ariel/blob/v0.1.1/os/README/board.md), step 3.

## Report an error

On the error screen choose **Save report**: a zip goes to the folder `ARIEL-REPORTS` in `ARIEL-GAMES`. It names the game; IP and MAC addresses, device serial numbers and the login's password and key lines are removed. Read the files before you share them. Attach the zip to [an issue](https://github.com/Wellinator/project-ariel/issues), never game files or pictures of a game.

If you ran a development image from before 0.1.0, its saves must be converted once: [the notes of 0.1.0](https://github.com/Wellinator/project-ariel/blob/v0.1.1/docs/RELEASE-NOTES-0.1.0.md), "Only if you ran a development image".

## Licences and legal limits

- Ariel is MIT (`LICENSE`); a few files keep their source's licence (`THIRD-PARTY.md`). The image also carries the Linux kernel, a boot loader (systemd-boot), other programs, and the AMD and Realtek firmware files the board's GPU and network chip need, under their own licences, GPL-2.0 and LGPL-2.1 among them. The sources and licence texts are in `arielos-0.1.1-gpl-sources.tar`, attached to this release.
- No games, keys or console firmware are included, and none ever will be. You can only run games you own and dumped from your own console.
- Project Ariel is not affiliated with, endorsed by or sponsored by Sony or AMD; their names and those of their products are their owners' trademarks and are used only to describe compatibility.
