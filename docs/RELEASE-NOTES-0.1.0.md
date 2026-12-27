# ArielOS 0.1.0

The first public release. ArielOS is system software for the AMD BC-250: it boots the board from a USB drive straight into a console launcher that you drive with a gamepad. It loads PS5 games you own and dumped from your own console, with their files unmodified. Today only a few of them run.

## What works (seen on the board)

- The board boots from the USB drive into the launcher, with gamepad and sound through the monitor.
- A game folder that a PC copied into the drive's `ARIEL-GAMES` partition is listed by the launcher. Games on a second USB drive in exFAT are listed and play from there.
- Home returns to the launcher and keeps the game open behind it.
- Ray tracing, in one game: with the game's own ray tracing option on, a run of almost four minutes had no errors. It has not been checked in other games.
- Pads by USB: those Linux handles as Xbox pads (`xpad`), and the DualShock 4.
- Copying a game from a USB drive to the console's storage, and deleting one from the console's storage or from a USB drive in exFAT.
- Notifications, the on-screen keyboard, the sign shown while a USB drive is read, the performance display's size and position, the frame rate cap, and the About page with the licence texts.
- When a game stops with an error, the launcher can save an error report to the USB drive.
- Login over the network with your own SSH key, for files and logs (below).

## In this release, but tested only on a PC so far

- Generic USB pads through SDL's controller database.
- Game drives in FAT32 and NTFS (NTFS is read only).
- Moving a game, deleting one from the internal SSD, and the handling of a drive that stops answering. On the board the SSD's delete was tried and refused, because the SSD had not been closed cleanly by its other system; a move was refused because the launcher cannot move apps kept in `/data/homebrew` yet.
- Login over the network with the password `ariel` (below).

## What does not work, or can go wrong

- **Only a few games run today.** One that needs something Ariel does not have stops with a code: `AR-` and three digits, explained in [the list of codes](https://github.com/Wellinator/project-ariel/blob/v0.1.0/docs/ERROR-CODES.md).
- **Known issue:** the launcher closes on screens whose preferred mode is not 1080 lines high, such as 4K, 1440p or 720p. A fix is planned for 0.1.1.
- Games are not isolated from the system: run only your own dumps.
- PlayStation Network is always offline. There is no Wi-Fi and no Bluetooth: network by cable, pads by USB.
- The DualSense has never been tried. Touch, motion and rumble do not work yet on any pad.
- A USB drive that stopped answering froze the launcher for minutes in a development image. The fix is in this release but has not run on the board; a running game that reads such a drive still waits.
- Do not pull a drive while the launcher writes to it: the launcher then refuses to write there until you check the drive on a PC. A deleted game is gone: there is no trash bin.
- ArielOS cannot be installed on the internal SSD, and has no backup of saves. Trophies are not shown.
- Ariel is tested on one board, with one 2560x1080 monitor. That board gives 512 MB of its memory to the GPU (a BIOS value; the stock BIOS gives 8 GB). With another split, games may get less memory.

## What you need

- An AMD BC-250 with its power supply, a monitor, a USB gamepad, and an Ethernet cable for the network.
- A USB drive for the system: **writing the image erases all of it.** An 8 GB drive has been used; your games need room too.

## Write the image

1. Download `arielos-0.1.0.img.xz` and `arielos-0.1.0.img.xz.sha256` into one folder.
2. Check the file. In Windows PowerShell, `Get-FileHash arielos-0.1.0.img.xz` must show the first word of the `.sha256` file (capitals do not matter). On Linux: `sha256sum -c arielos-0.1.0.img.xz.sha256`.
3. Write the `.img.xz` as it is with Rufus (choose DD if it asks for a mode) or balenaEtcher. Check the drive's letter, size and name twice.
4. Plug the drive into the board, power on and pick it in the firmware's boot menu. The first boot turns the rest of the drive into `ARIEL-GAMES`.
5. Turn the board off: the power button at the top of the launcher, then **Power off**. On the PC, copy each game's folder, the one with `eboot.bin` and `sce_sys`, into `ARIEL-GAMES`. If Windows offers to format another partition, choose Cancel: it holds your saves.

## Files and logs over the network

ArielOS answers to SSH and SFTP, with full control of the system: read its logs (`/run/ariel`, gone at power off), copy your saves (`/user/home`), run commands. Put large games on `ARIEL-GAMES` with a PC instead: SFTP cannot write there.

- Log in with `ssh ariel@<address>`, password `ariel`. For files, use WinSCP or FileZilla: protocol SFTP, port 22, the same user and password.
- The screen shows the address just before the launcher starts. In your router's list the board calls itself `arielos`.

**Anyone on the same network can log in with this password.** Your own key in `ARIEL/authorized_keys` turns the password off: [how to add it](https://github.com/Wellinator/project-ariel/blob/v0.1.0/os/README/board.md), step 3.

## Report an error

On the error screen choose **Save report**: a zip goes to the folder `ARIEL-REPORTS` in `ARIEL-GAMES`. It names the game; IP and MAC addresses, device serial numbers and the login's password and key lines are removed. Read the files before you share them. Attach the zip to [an issue](https://github.com/Wellinator/project-ariel/issues), never game files or pictures of a game.

## Only if you ran a development image

Saves made by earlier development images are not read until you convert them. Writing the image again erases them, so this is for a drive updated in place. Close any game, log in by SSH and run:

```
/system/ariel/system/ariel-savedata-migrate --dry-run    # only counts what it would convert
/system/ariel/system/ariel-savedata-migrate              # converts
```

The old files stay, and a second run changes nothing. It ran on the board on 2026-12-23: 7 saves and 1 memory area, no errors, and the saves load. Trophies start from zero.

## Licences and legal limits

- Ariel is MIT (`LICENSE`); a few files keep their source's licence (`THIRD-PARTY.md`). The image also carries the Linux kernel, other programs, and the AMD and Realtek firmware files the board's GPU and network chip need, under their own licences, GPL-2.0 among them. The sources and licence texts are in `arielos-0.1.0-gpl-sources.tar`, attached to this release.
- No games, keys or console firmware are included, and none ever will be. You can only run games you own and dumped from your own console.
- Project Ariel is not affiliated with, endorsed by or sponsored by Sony or AMD; their names and those of their products are their owners' trademarks and are used only to describe compatibility.
