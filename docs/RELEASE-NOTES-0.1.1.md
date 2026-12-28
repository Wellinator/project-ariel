# ArielOS 0.1.1

ArielOS can now update itself, and your saves, settings and games stay.

## What is new

- **System updates** in Settings > System > System Software. The console looks for a new version when it starts (you can turn that off) or when you ask, and installs only when you say so.
- **A way back:** a new version that fails to start three times gives way to the previous one.
- **4K, 1440p and 720p screens:** the launcher no longer closes on them. Not tried on a real one yet.
- **A monitor that is off or slow** at power on is waited for. Tested only on a PC.
- **Sound:** one kind of large mix that stopped a game now runs. How it sounds has not been judged yet.
- **After a kernel panic** the board restarts by itself.

## Update from 0.1.0

This once, by hand, from a PC on the same network. Nothing is erased, but this one update has **no way back**: copy your saves (`/user/home`) first, close any game, and do not cut the power.

1. Download `arielos-0.1.1.efi` and `arielos-update.txt` below.
2. In **FileZilla**, connect to `sftp://<address>`, user `ariel`, password `ariel` (unless you added a key), and copy `arielos-0.1.1.efi` into the folder `/tmp`.
3. FileZilla cannot start the installation. Paste this one line in PowerShell, with the 64 characters of the `sha256` line of `arielos-update.txt` in place of `<SHA256>`:

   ```
   ssh ariel@<address> ariel-update --reboot /tmp/arielos-0.1.1.efi <SHA256>
   ```

`refused` means that 0.1.0 is still in place. After `done` and the restart, leave the launcher on for a few minutes. If the drive does not start after a power cut, [this repairs it](https://github.com/Wellinator/project-ariel/blob/v0.1.1/os/README/board.md) ("Updating without writing the drive again"). If Windows offers to format a partition, choose Cancel: it holds your saves.

**New drive?** Write `arielos-0.1.1.img.xz` with Rufus or balenaEtcher (it erases the drive): [step by step](https://github.com/Wellinator/project-ariel/blob/v0.1.1/os/README/board.md).

## Good to know

- An update from the launcher's screen was tested only on a PC: this is the first version it can be tried with. By hand, it worked on the board.
- Updates are not signed. The console checks GitHub's certificate, the size and the SHA-256.
- Menus and messages over an open game are half as tall on a 4K screen, and too large at 720p.
- Only a few games run today. The other limits are those of [0.1.0](https://github.com/Wellinator/project-ariel/blob/v0.1.1/docs/RELEASE-NOTES-0.1.0.md).
- Anyone on your network can log in with the password `ariel`, until you add your own SSH key.

Ariel is MIT; the image's other programs keep their licences (sources in `arielos-0.1.1-gpl-sources.tar`). No games, keys or console firmware are included. Not affiliated with Sony or AMD.
