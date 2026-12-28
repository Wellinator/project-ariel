# ArielOS image: Booting the board and the board sessions

Part of [the ArielOS image document](../README.md): The user's steps to boot the board, the board session plan, and the first three board boots.

## Booting the board (step 6)

The board's own hardware is in `docs/BOARD-FACTS/sound-titles-image.md`, "The image's hardware" (survey of step 5):
UEFI 2.6 (AMI), no Secure Boot support, the NIC a Realtek RTL8168h on `r8169`. Nothing on the
board's NVMe changes: since `sdk/PROPOSAL-nvme-games.md` step 1 the kernel has the NVMe driver
and sees that disk (the report's `ARIEL-REPORT: nvme` line), but nothing mounts, grows or writes
it (the bring-up never takes an `nvme*` device as its own disk, `usb-mount` refuses one;
[kernel-image/kernel.md](kernel-image/kernel.md), "The kernel"), and the init writes no EFI variable (it never mounts `efivarfs`). What the firmware itself records
about a USB disk it boots is the firmware's doing.

**1. Check the file.** On Windows, `Get-FileHash arielos-0.1.1.img.xz` (SHA256), in the folder the
release's files were downloaded to, must equal the first word of `arielos-0.1.1.img.xz.sha256`; on
Linux, `sha256sum -c arielos-0.1.1.img.xz.sha256`. An image you built yourself is in `os/out/`.
A drive that already runs ArielOS is updated without writing it again, which would erase it:
"Updating without writing the drive again", below.

**2. Write it to the USB disk, with your own program.** No tool of this project writes a disk.
The program erases the whole disk you pick, everything on it: check the drive letter, the size
and the name twice. Both programs take the `.img.xz` as it is and decompress while writing (no
need to unpack it first): **Rufus** (`.xz` since its 2.0, ChangeLog): the device, then the
`.img.xz` as the boot selection; Rufus writes a disk image byte for byte; if it asks for a mode,
pick DD. **balenaEtcher**: "Flash from file", the `.img.xz`, the target. The written disk holds
about 513 MiB; the first boot grows the data partition to 1/16 of the disk (256 MiB to 4 GiB) and
makes `ARIEL-GAMES` from the rest.

**3. Add your SSH key (optional).** Without a key the image answers to the default login,
`ssh ariel@<address>` with the public password `ariel` ("Logging in" ([boot-system.md](boot-system.md))): anyone
on the same network can use it. With a key, that password is off. The simplest way, from Windows
too, is over SSH itself, once the board has booted (steps 4 to 6; step 6 shows the address).

On the PC, in PowerShell (`ssh-keygen` only if you have no `id_ed25519.pub` there yet):

```powershell
ssh-keygen -t ed25519
cd $env:USERPROFILE\.ssh
scp id_ed25519.pub ariel@<address>:/tmp/key.pub
ssh ariel@<address>
```

Then on the board, in that SSH session. The boot partition is not mounted while the system runs;
`/run/ariel/esp-dev` names it:

```sh
mkdir -p /tmp/esp
mount -t vfat $(cat /run/ariel/esp-dev) /tmp/esp
cat /tmp/key.pub >> /tmp/esp/ARIEL/authorized_keys
cat /tmp/esp/ARIEL/authorized_keys     # your key, one line that starts with ssh-ed25519
umount /tmp/esp
reboot
```

After the restart `ssh ariel@<address>` takes the key and refuses the password. To go back to the
password, mount the partition the same way, delete `ARIEL/authorized_keys` and restart. Run in QEMU
on 2026-12-23, on a copy of the image of the 2026-12-23 commit with a key file with CRLF line ends: the password
let `scp`, `sftp` and `ssh` in; after the restart the key logged in and the password was refused;
with the file deleted the password worked again. Not run on the board, nor from a Windows PC.

With the drive in a PC instead (before the first boot, or when the key is lost): Windows may say a
partition "needs to be formatted": that is the data partition (ext4, which Windows does not read),
**answer Cancel**. The boot partition `ARIELBOOT` is an EFI System Partition, so Windows gives it
**no drive letter** and opens it only to an administrator. In an admin PowerShell (not tried on a PC
yet), `Get-Disk` gives the USB disk's number `<n>`, then:

```powershell
Add-PartitionAccessPath -DiskNumber <n> -PartitionNumber 1 -AccessPath Z:\
Copy-Item $env:USERPROFILE\.ssh\id_ed25519.pub Z:\ARIEL\authorized_keys
Remove-PartitionAccessPath -DiskNumber <n> -PartitionNumber 1 -AccessPath Z:\
```

On Linux the partition mounts like any other. The file has no `.txt` extension and holds one public
key per line: yours (the `.pub` file, never the private one), and, to let a Claude session collect
the boot log, the public key of the key named in `.env` on a second line. The init reads it at every
boot (CRLF line ends are fine), so changing the keys needs no new image.

**4. Secure Boot.** Nothing to do: this board's firmware does not support it.

**5. Boot from the USB disk.** The Ethernet cable plugged in (DHCP), the USB disk plugged in,
the monitor on the board. Power on and open the firmware's boot menu: the key is not surveyed
(the firmware's logo screen names it; or enter its setup and pick the disk under its boot
options for one boot). Pick the USB disk's UEFI entry. Do not change the boot order: Bazzite's
entry (`Fedora`, the default) stays first, so a plain power-on boots Bazzite as before.
(Superseded 2026-11-25: the board now boots ArielOS by itself and Bazzite is out of the workflow;
`boot-system.md`, "What it does not cover". Since 2026-11-28 the pendrive is first in the
firmware's boot order, set in the BIOS: no menu is needed.)

**6. What the screen shows.** The kernel's messages, then the init's lines `ARIEL-INIT: <step>
ok`: `mounts`, `disk` (it waits up to 30 s for the USB disk), `grow` (first boot only: the data
partition grown to 1/16 of the disk, 256 MiB to 4 GiB, with `e2fsck` and `resize2fs`, and
`ARIEL-GAMES`, exFAT, made from the rest), `data`, the `ARIEL-REPORT:` lines (the kernel, `MemTotal`, the VRAM, any
missing firmware, `/dev/dri/card*`), `network`, `ssh`, `bootlog`, `ready`, then one line:
`ArielOS <version>   address <address>   ssh ariel@<address>` (followed by `   password ariel`
when the boot partition has no key). There is no shell on the screen. Each
`ARIEL-INIT` line ends with `[t=<seconds>s]`, the time since the kernel started. If the DHCP
lease comes after the init's 10 s wait (`network FAIL ... no DHCP lease yet`), udhcpc keeps
trying in the background and prints `ARIEL-LEASE: bound <interface> <address>` and the address
line when it gets one. **Take a photo of the screen** at the end (or when it stops changing):
the kernel prints its errors there too (console log level 7), and if the disk stops answering
the screen is the only record.

**7. Log in.** `ssh ariel@<address>`, with the key of step 3 or the default password (`root@`
answers to the key too). To turn the board off:
`ssh root@<address> poweroff` (the data partition is unmounted first). Unplug the USB disk and
the next power-on is Bazzite's.

**8. The first-boot check** (over SSH, no screen, no sudo, so a Claude session can run it; or
the author):

```sh
ssh root@<address> 'cat /run/ariel/init.log; echo "---- kernel log ----"; dmesg' > first-boot.log
python -I os/image/first-boot-check.py --target board first-boot.log
```

Without SSH, the same file is `ARIEL\boot.log` on `ARIELBOOT` (the disk back on the PC). The
init writes it again after the `data`, `network` and `ssh` stages (`ARIEL-LOG: saved after
<stage>` lines inside), so it holds the boot up to the last stage the init finished, with the
kernel log of that moment. Windows shows the ESP only to an administrator: in an admin
PowerShell, `Add-PartitionAccessPath -DiskNumber <n> -PartitionNumber 1 -AccessPath Z:\`, then
`Remove-PartitionAccessPath` with the same arguments. `first-boot-check.py` judges: every init step ok; the image's kernel; no
missing firmware but `regulatory.db` (the wireless database `cfg80211` asks for; no Wi-Fi on the
board); no `Oops:`, `BUG:` or kernel panic (the `int3` Oops seen only under multi-threaded TCG,
step 4, is one); `Initialized amdgpu ... on minor N`; `/dev/dri/card*`; `mem_info_vram_total`
= 512 MiB (the BIOS carve-out, set by `bc250memcfg UMA_SIZE 512` on 2026-11-25 for the direct-memory pool, `sdk/PROPOSAL-direct-memory-pool.md` S4; 6144 MiB before); the playback node `/dev/snd/pcmC0D3p`
with no `Cannot probe codecs` (above, "Audio through the screen" ([hardware.md](hardware.md))). It reports, without judging, kernel
`WARNING`s and the two amdgpu warnings Bazzite's 7.2.11 shows (7 `Failed to clear hpd(rx)`,
2 `Fence fallback timer expired on ring sdma0`) for the comparison. In `os/build.sh test` it
reads QEMU's `ARIEL/boot.log` with `--target qemu` (GPU judgements off), and its controls: the
board's judgements must fail QEMU's log on the three GPU lines, and an amdgpu firmware failure
added to the log must fail.

**If it does not boot.** No USB entry in the menu, or the firmware returns to the menu: the
firmware did not take `EFI\BOOT\BOOTX64.EFI` (record what it shows). The kernel starts but no
`ready`: the screen's last `ARIEL-INIT` line (a photo), and `ARIEL\boot.log` on the PC (from the
last stage saved). Which physical USB port is on which controller was not surveyed: another port
is the next thing to try if the disk is not found (`disk FAIL`). **Do not write the disk again
before its state is read**: the ESP as above, the data partition (ext4) read only from WSL
(`wsl --mount \\.\PHYSICALDRIVE<n> --bare`, then `e2image -r` of the partition to a file and the
journal replayed on that copy, never on the disk: a plain read-only mount still replays the
journal onto the disk, `-o ro,noload` does not but hides the writes still in the journal).

## Updating without writing the drive again

Saves, settings and games stay. What an update does on the drive: [boot-system.md](boot-system.md),
"Updating the system without writing the pendrive".

**From 0.1.1 on:** Settings > System > System Software, on the launcher's screen.

**From 0.1.0**, which has no such screen, by hand, once. Close any game. On the PC, with
`arielos-0.1.1.efi` and `arielos-update.txt` downloaded from the release:

```sh
scp arielos-0.1.1.efi ariel@<address>:/tmp/
ssh ariel@<address>
```

Then on the board, in that SSH session, with the 64 digits of the `sha256` line of `arielos-update.txt`:

```sh
ariel-update --reboot /tmp/arielos-0.1.1.efi <SHA256>
```

`refused` leaves 0.1.0 in place and says why. `done` is followed by the restart. Leave the launcher on
for a few minutes: once it has run for 60 s, 0.1.1 moves the drive to the layout that has the way back.
Done on the board on 2026-12-28 with a development image of 0.1.1 (`sdk/PROPOSAL-system-update.md`, step 6).

This first update runs 0.1.0's own `ariel-update`, so **it has no way back by itself**. A power cut
between its two last renames leaves no `EFI/BOOT/BOOTX64.EFI`, and the drive does not start. The old
system is then `BOOTX64.OLD` beside it, to be renamed on a PC. **If Windows offers to format a partition, choose Cancel: it holds your saves.**
On Windows, in an admin PowerShell (not
tried on a PC yet), with the USB disk's number `<n>` from `Get-Disk`:

```powershell
Add-PartitionAccessPath -DiskNumber <n> -PartitionNumber 1 -AccessPath Z:\
Rename-Item Z:\EFI\BOOT\BOOTX64.OLD BOOTX64.EFI
Remove-PartitionAccessPath -DiskNumber <n> -PartitionNumber 1 -AccessPath Z:\
```

On Linux, mount the partition `ARIELBOOT` and rename the same file.

## Hot swap of ariel-run

`ariel hot` (`tools/ariel.py`; the author, 2026-11-24: the development default for `system/`
changes) replaces only the title loader on the running ArielOS, with no image and no reboot:

- ArielOS's root file system is the kernel's initramfs, in RAM (`mount`: `rootfs on / type
  rootfs (rw)`), and the launcher starts `/system/ariel/system/ariel-run` again for every title
  (its `titles.conf` "game =" line; `/proc/<pid>/exe` of a title on 2026-11-24). A file renamed
  there is what the next title runs; the next boot brings back the image's file.
- **Build:** `os/build.sh hot` runs the image's own targets `ariel-sdk-dirclean
  ariel-run-dirclean`, then `ariel-sdk-rebuild ariel-run-rebuild`, in the build volume (the same
  recipe as `os/build.sh build`, so the binary links against the image's glibc and libraries;
  why the dirclean: `packages.md`) and copies `ariel-run`,
  `libs/nid_names.tsv` and, since 2026-12-28, the titles' option files (`title-options/`), with
  `SHA256SUMS`, into `os/out/hot/`. The fonts are not part of it. Needs one full `os/build.sh build`
  in the volume first; shares its container name, so the two never run at once.
- **Swap:** one SSH session, a tar of these files on its stdin, every step checked (`set -e`).
  The board refuses while `ariel-run` runs (exit 92). The files are staged in
  `/system/ariel/system/.hot-new`, on the root file system itself (`/tmp` is a separate tmpfs,
  `os/init/init.c`), checked by SHA-256 and renamed into place, so a title starting meanwhile
  gets the old or the new file whole. The option folder is swapped and restored whole, with the
  program: a file the new build lacks does not stay. The image's files are copied once to
  `/tmp/ariel-hot-orig` (through a `.tmp` folder renamed, so it is whole or absent) and never
  replaced by a later swap. The board prints each file's SHA-256 in place and `ariel hot` compares
  them with what it sent; a mismatch, or no closing line, is a failure.
- **Which build is on the board:** `os/build.sh hot` writes the tree's `git describe --always
  --dirty` to `os/out/hot/COMMIT` (`hot-launcher` to `os/out/hot/launcher/COMMIT`, so
  `--no-build` names it too) and the board keeps it in `/tmp/ariel-hot-commit`; the next swap or
  restore prints `swapped in before: <commit>`, so a track sees another's swap. The image's own
  commit is `/etc/arielos-commit` (since 2026-12-17, `os/README/build.md` "The commit stamp");
  `ariel status` shows the four stamps together and `ariel-run`'s log starts with them. One board: the
  last swap is what every track's next title runs.
- **Restore:** `ariel hot --restore` copies the image's files back, checks each against its copy,
  renames it into place, and only then deletes the copy and the commit stamp. Tried on the board
  2026-11-24: swap, restore (the image's `6e5be2fe...` back), swap again. When the copy was made by an `ariel hot` from
  before 2026-12-28 it has no `title-options/`: that folder is then left as it is, the restore says so and the copy
  is kept; the next boot brings the image's back. A build that lists no option file, or one with another name, is refused.
- **Measured 2026-11-24:** 44 s from `ariel hot` to the swap (the build 43 s); the same commit
  built twice gave the same `ariel-run` (SHA-256 `464fa571...`).
- What it does not replace: the launcher (`ariel hot --launcher`, below), the init, the kernel,
  the firmware: `ariel update`.

## Hot swap of the launcher

`ariel hot --launcher` replaces the launcher's program on the running ArielOS, with no image and
no reboot, the same way as ariel-run's, then has PID 1 start it:

- PID 1 starts the launcher as `./shell/ariel_launcher --seconds 0` from `/system/ariel`, writes
  its pid to `/run/ariel/launcher.pid`, starts it again 1 s after each end and gives up until
  the next boot after 3 ends within 60 s, "no monitor" (exit 20) not counted (`os/init/init.c`, `start_launcher`,
  `launcher_ended`). The file renamed into place is what the next start runs; the next boot
  brings back the image's file.
- **Build:** `os/build.sh hot-launcher` runs `ariel-sdk-dirclean ariel-launcher-dirclean`, then
  `ariel-sdk-rebuild ariel-launcher-rebuild` in the build volume (the image's recipe, as for
  ariel-run) and copies `shell/ariel_launcher` with its `SHA256SUMS` into `os/out/hot/launcher/`
  (its own folder: ariel-run's `SHA256SUMS` and `COMMIT` stay as they are). Only the program is
  sent: a change to the package's other files (the shader blobs, the fonts, `titles.conf`, the
  demo programs) needs an image.
- **Swap:** one SSH session, the file on its stdin, every step checked (`set -e`). The board
  refuses before writing anything while a title runs (`pidof ariel-run tri_kms cube_kms`, the
  programs of the image's `titles.conf`; exit 92), and when no launcher runs (no live pid in
  `/run/ariel/launcher.pid`: given up, `ARIEL/no-launcher`) or the test stand-in runs in its place
  (exit 94). The file is staged in `/system/ariel/shell/.hot-new`, checked by SHA-256 and renamed
  into place; the image's launcher is kept once in `/tmp/ariel-hot-launcher-orig`, the commit in
  `/tmp/ariel-hot-launcher-commit`: ariel-run's swap state is separate, so a `--restore` of one
  never touches the other.
- **Restart:** SIGTERM to the pid in `/run/ariel/launcher.pid` (the launcher's own end, as at a
  shutdown). The old pid must end within 10 s, a new pid (not the old one) must appear in the pid
  file within 10 s and still run 3 s later; otherwise exit 95 with the reason and PID 1's
  `launcher FAIL gave up` line when its log has one. The file in place stays the new one then:
  `ariel hot --launcher --restore` puts the image's back, or a reboot if PID 1 gave up. On
  success the board prints the SHA-256 of the file in place and of `/proc/<new pid>/exe`;
  `ariel hot` requires both to equal what it sent, and reports the new pid.
- **Restore:** `ariel hot --launcher --restore` copies the image's launcher back, checks it against
  its copy, renames it into place, deletes the copy and the stamp, then restarts the launcher the
  same way. Nothing swapped: it says so and ends nothing.
- Each swap or restore is one launcher end in PID 1's count: three within 60 s (counting crashes)
  and PID 1 gives up until the next boot.
- The SSH user is the image's login (`etc/arielos-login`), a second name of uid 0
  (`post-build.sh`), so it may signal the launcher PID 1 started.
- Not yet run on the board (2026-12-17): tested offline only (`tools/ariel_test.py`,
  `test_hot_launcher`: PID 1 simulated; the scripts parsed by the image's busybox `sh -n`).

## The launcher log

`sdk/PROPOSAL-launcher-log.md` (approved 1A-5A, 2026-12-02): the launcher's and every title's
stdout and stderr are the write end of one pipe PID 1 makes at boot (1 MiB) and whose read end it
keeps for the life of the system; `/usr/lib/arielos/ariel-logd` (`os/logd/`) reads it.

- **On the board, bounded:** `/run/ariel/launcher.log` (RAM), renamed `launcher.log.1` at 32 MiB
  and a new one opened: 64 MiB at most, the newest lines always in `launcher.log`. A launcher
  start still writes `ARIEL-LAUNCHER: start N` into the stream; the file is no longer cut per start.
  Both files' last 256 KiB go to `ARIEL/launcher.log` on the ESP at a give-up and a shutdown.
- **On the PC, whole:** `ariel log` runs `ssh <board> /usr/bin/ariel-logcat` and writes
  `private/logs/board-YYYYMMDD-HHMMSS.log` (`--out FILE` elsewhere) until Ctrl+C. ariel-logd keeps
  a 64 MiB ring of what no client has read yet, so a late `ariel log` gets the last 64 MiB first.
  The client is written non-blocking: a slow or absent PC drops the oldest unsent lines, and the
  next line it gets says `[log] N bytes lost (network)`. One client at a time: a new one replaces
  the connected one (told `[log] replaced by a new client` when its socket has room; `ariel log`
  then fails), so a stale `ariel-logcat` never holds the place; a client starts at a whole line.
- **The rule:** the log never holds the title. Whenever ariel-logd is not running (the 1 s
  before a restart, or for good after 3 ends in 60 s, `ARIEL-INIT: logd FAIL gave up`) PID 1
  reads the pipe itself into `launcher.log` with the same 32 MiB rotation (`os/init/log_drain.h`);
  the launcher stays on the pipe, and ariel-logd, back, appends after it. Only a pipe that could
  not be made at boot falls back to the old unbounded per-start file (a FAIL marker). Before a
  copy to the ESP, PID 1 gives the pipe's last bytes up to 500 ms to reach the file.
  ariel-logd's own lines: `/run/ariel/logd.log`.
- **Checked offline** (`os/logd/test_logd.sh`, each check with its control): the files bounded,
  every line in order to a client from the start, a stalled client never holding the writer and
  the loss counted to the byte, ariel-logd killed with PID 1's own drain code keeping the writer
  going and the file in order, a second client replacing the first at a whole line. Not yet on
  the image, in QEMU or on the board.

## The board session (image 0.4)

Everything image 0.4 still needs from the board, as one plan the author runs in their own
window, at the board the whole time: `os/board-plan.sh` (Git Bash on the PC). It drives both
systems over SSH on the board's one address (Bazzite through `~/.ssh/known_hosts`, the image
as `root` through its own `known_hosts.image` in the results folder) and writes
`captures/<date>-os-board/` (`summary.txt` with every judgement, one file per step).

**Before.** Check the `.img.xz` and write the pendrive with `os/out/arielos-0.4-dev.img.xz`: steps
1 and 2 of "Booting the board" above. `ARIEL/authorized_keys` on its ESP (step 3) is optional since
2026-11-22: without it the plan logs in by the default password (below).

| Stage | Where, who | What is judged |
|---|---|---|
| `bazzite-pre` | Bazzite, no sudo | baseline `bootstatus`; `tools/smu_metrics_check.py` at idle (plan B1; its output read in the session) |
| `image` | the pendrive booted by hand (firmware boot menu) | `first-boot-check.py --target board` (judgements 1-11: the firmware file, the overdrive mask of amendment 1, the clock stage, the codec, the watchdog's probe); **then GPU work only if the log has `gpuclock ok` and `watchdog ok`**: plan A5, the calibration kernel from `/system/ariel` (`alu_test`, 60 repetitions, every one within 1 % of R = 18181.4 us) and its control (R / 2 must exit 6), hwmon sampled every second beside it (U8; never `gpu_metrics`, B1); item 6 only if A5 passed: `ariel_launcher --no-games --seconds 40` and a visual question; then the hook `ARIEL/watchdog-test` put on the ESP by the image and a plain `reboot`: Bazzite's `bootstatus` must read 0 (the control) |
| `image-hook` | the pendrive booted by hand again | the hook's marker in the init log; the hook removed by the image at once (the init has already read it, so the reset still comes; the next image boot is a normal one); SSH lost within 60 + 15 s of `ready` (60 s the driver's timeout, the last feed at `ready`; 15 s the 2 s poll, the failing ssh's 5 s connect timeout and margin); Bazzite back by the firmware's order with `bootstatus` 32 (`WDIOF_CARDRESET`) |
| `bazzite-after` | Bazzite, sudo (password in the window) | `tools/smu_mailbox_read.py --probe` (plan B3's first step: three registers read, nothing written, the governor may run): `C2PMSG_90` a known status, `C2PMSG_66` a message index below `0x3E` |

Each stage ends by saying what the author does next. A stage that fails stops before the next
riskier step (no A5 without the clock and the watchdog, no launcher without A5); from the image,
`reboot` over SSH then returned to Bazzite (since 2026-11-25 the board boots ArielOS by itself). Not in this plan: B3's U9 run (the governor stopped,
clocks set through the kernel, the mailbox messages sent): its own plan after this one.

Offline check: `bash os/image/board-plan-smoke.sh` runs every stage against a fake board
(`os/image/board-plan-fake.sh`, a state file standing for the author's boots and the board's
resets): the passing session, 0 failures in every stage; controls, each failing on its own
judgement: the calibration out of 1 % (and no launcher after it), an init log without the clock
(no GPU work at all, `first-boot-check` fails too), the hook boot read back with `bootstatus` 0.
Result 2026-11-13: 16 of 16. Not judged offline: anything the board does; the commands on the
image's busybox (`blkid -L`, `mount -t vfat`, the sampler loop) are the init's own forms.

**Since 2026-11-22 (the launcher at power on, the default login)**, the `image` stage reads the
boot's mode from PID 1's own line and no longer starts a launcher:

| The boot | What `image` does after `first-boot-check` |
|---|---|
| normal: `ARIEL-INIT: launcher started` | **item 6**, the supervised launcher judged where it runs: started once and never ended (no `launcher ended` / `FAIL` line), its pid alive, no `[error]` line in `/run/ariel/launcher.log`; then the visual question (Home on the screen since power on, the focus moves with the pad). No A5 here: the launcher's drawing would share the GPU with the calibration kernel |
| safe mode: `ARIEL-INIT: launcher skipped` | A5, then the watchdog hook and the control reboot, as in the table above (item 6 is not run) |

- `safe-on` (the image booted): puts `ARIEL/no-launcher` on the ESP over SSH; `safe-off` removes
  it. The `image-hook` stage removes it with the hook, so the boot after the reset is a normal one.
- The order for a full session: `bazzite-pre`; boot the pendrive, `image` (item 6); `safe-on`,
  boot it again, `image` (A5, the hook); boot it again, `image-hook`; `bazzite-after`.
- The image is reached as `ariel@` (`etc/arielos-login`), by the `.env` key when the pendrive's
  `ARIEL/authorized_keys` holds it, else by the default password through an askpass program in
  the results folder (`SSH_ASKPASS_REQUIRE=force`, OpenSSH 8.4+; Git Bash here has 9.9p2). So a
  pendrive written and booted with nothing added works with the plan. **The password path is not
  seen against a real host yet** (the smoke test's fake board takes no password).

The smoke test covers both boots: the passing session (the normal boot's item 6 with no
calibration beside it, `safe-on`, the safe mode's A5) and a new control, the normal boot whose
launcher PID 1 gave up (item 6's three judgements fail). Result 2026-11-22: 21 of 21.

### The first board boot (0.1, 2026-11-10)

The firmware's boot menu took `BOOTX64.EFI` from the USB disk (the 1 TB HDD), the kernel started,
the init's lines appeared. The author read `network FAIL`, no DHCP lease, on the screen and did
not keep the later lines; `ssh` to the address Bazzite gets timed out. Read back on the PC
(2026-11-12, read only; `captures/2026-11-10-os-firstboot/`):

| Evidence | What it shows |
|---|---|
| ESP: `ARIEL/grown` = `grown 2026-11-10T22:42:59Z: 524288 -> 1952474510 sectors` | grow ok: partition 2 = 999,666,949,120 bytes, as Windows reads it |
| ext4 superblock (`dumpe2fs -h`): last checked 22:42:28Z, last mount 22:42:59Z, mount count 1, `needs_recovery` | the grow's `e2fsck -f` to the data mount took about 31 s (`resize2fs` of 256 MiB to 1 TB inside it; the `sfdisk` before it not timed); `data` ok; the board was switched off without the init's unmount |
| ext4 after its journal replayed on a metadata copy: `user/`, `system_data/`, `data/` made at 22:43:00.67-.69Z, nothing else | no write of the `ssh` stage (its first act, `mkdir -p /system_data/priv/arielos/dropbear`) reached the disk |
| ESP: no `ARIEL/boot.log` | the init did not finish the `bootlog` stage |

ext4 commits its journal every 5 s by default (`JBD2_DEFAULT_MAX_COMMIT_AGE`, kernel
`include/linux/jbd2.h`). Read on 2026-11-12 as "the init stopped or the disk stopped taking
writes"; the second boot (below) gave the likelier reading: every line the init printed cost
about 30 s on this board, so `network FAIL` on the screen came minutes after `data` and the
`ssh` stage's `mkdir` 30 s after that, and the board was most likely switched off first. Not
proven for this boot (its kernel log is lost); the no-lease cause is the second boot's.

### The second board boot (0.2, 2026-11-12)

From a 32 GB pendrive (SanDisk Cruzer Blade, 61,056,064 sectors). The init ran to `ready`;
`ARIEL/boot.log` was written at all three stages (`captures/2026-11-12-os-boot2/`: the boot log
and seven photos of the screen). `first-boot-check.py --target board`: 1 failure, the network;
kernel 6.18.62, no missing firmware but `regulatory.db`, no Oops, `Initialized amdgpu 3.64.0`,
`/dev/dri/card0`, `vram_total` 6144 MiB all pass. Reported: 8 `Failed to clear hpd(rx)` (Bazzite
7.2.11: 7) with 2 kernel `WARNING`s from `dal_irq_service_ack`/`_set` under `amdgpu_dm_hpd_init`,
0 `Fence fallback` on sdma0 (Bazzite: 2), no `int3` Oops; `MemTotal` 9,899,664 kB.

| Found | Evidence | 0.3 |
|---|---|---|
| **No lease: DHCP asked on `sit0`** | `network FAIL sit0: no DHCP lease yet`; `eth0`'s link came up at 322.6 s, 3 s after it was brought up, and the init took the first interface with a carrier: `sit0`, the IPv6-in-IPv4 tunnel (`CONFIG_IPV6_SIT=y`), carrier 1 at once. In QEMU `eth0` has its link at once and sorts first | `usr/lib/arielos/net-pick`: physical Ethernet only (type 1, `ARPHRD_ETHER`, with a `device` link); `build.sh test` runs it on a fake `/sys/class/net` shaped like the board's (control: the old rule takes `sit0` there) |
| **Every init line cost about 30 s** | from `disk ok` on, each line printed added 30.1-31.4 s (`report`, seven lines: 211 s; `ready` at 452 s). 30 s is a tty's `closing_wait` (`(3000 * HZ) / 100`, `drivers/tty/tty_port.c`, `tty_port_init`), and the init opened and closed `/dev/ttyS0` (`16550A` at `0x3f8`, IRQ 4) for every line: output that never drained. Probable, not confirmed | the serial write in the background, the init never waits on it; to confirm over SSH: `/proc/tty/driver/serial` (`tx` against what was written) |
| `rtl_nic/rtl8168h-2.fw` missing | `r8169 ... Unable to load firmware rtl_nic/rtl8168h-2.fw (-2)`; the link came up at 1 Gbps without it. The name is `FIRMWARE_8168H_2`, `drivers/net/ethernet/realtek/r8169_main.c` | not in 0.3; in 0.4-dev (below, "The firmware" ([kernel-image/firmware-and-release.md](kernel-image/firmware-and-release.md))) |

The grow on the pendrive: `disk ok` at 8.83 s to the table re-read at 39.5 s (30 s of it the
`disk ok` line), `grow ok` at 46.99 s: about 8 s for `sfdisk`, `e2fsck -f` and `resize2fs` to
30 GB, the serial wait taken out.

### The third board boot (0.3, 2026-11-13)

The same pendrive, written with 0.3 (its data partition already grown by 0.2). The screen showed
the address at 13 s; the router hands this board's MAC a reserved address, the one Bazzite gets.
Over SSH (no screen, no sudo; `captures/2026-11-13-os-boot3/`): `first-boot-check.py --target
board` on `init.log` + `dmesg`, **0 failures**. The markers: `mounts` 6.69 s, `disk` 7.83 s,
`data` 8.15 s (`e2fsck` replayed the journal 0.2 left: that boot was switched off, not
`poweroff`), `report` 8.25 s, `eth0` link up 11.04 s, the lease 12.51 s, `ssh` 13.80 s, `ready`
13.88 s. `rtl_nic/rtl8168h-2.fw` still missing (the link works without it).

The serial port, read after the boot: `/proc/tty/driver/serial` gives `ttyS0` (16550A, `0x3f8`,
IRQ 4) `tx:225`, and `/proc/interrupts` 17 interrupts on IRQ 4, while the init wrote about
1.2 KB of lines to it: the port stopped sending after 225 bytes, and the rest waited out each
close's 30 s and was dropped. That confirms the second boot's reading (output that does not
drain); why the UART stops raising its transmit interrupt is not known. The background writers
had all exited by then (`ps`: none left).

## On the board, the update of before 2026-12-26 (one file swapped)

**On the board, 2026-11-22**, by hand on the running image of that morning (which had no
`ariel-update`: the script and the `.efi` sent to `/tmp`, 30,544,896 bytes over SFTP in 1.2 s,
by the default login): `ariel-update` took 21 s on the pendrive's FAT32 partition (`/dev/sdb1`)
and ended `done`, exit 0, the partition unmounted. A fresh read-only mount then gave one file
in `EFI/BOOT`, `BOOTX64.EFI` with the build's SHA-256 (29905c57...) and the new command line in
it; `ARIEL/` unchanged, no FAT or I/O error in the kernel log, the launcher running throughout.
**The updated pendrive booted** the same day (power off and on by the author): the new command
line in `/proc/cmdline`, `ariel-update` on the PATH, `ready` at 16.1 s, the launcher started,
the data partition's titles there. A reboot over SSH before that had gone to Bazzite: the
firmware's order had the NVMe first (the pendrive is its entry `Boot000A`), so after an update
the pendrive was picked as at any boot. **Since 2026-11-25 the board boots ArielOS by itself**
(the author: Bazzite is out of the workflow): a power-on, a `reboot` over SSH and
`ariel update --reboot` all come back to ArielOS; nothing is done on Bazzite any more. Since
2026-11-28 the pendrive is the first entry of the firmware's boot order (set in the BIOS by the
author): no boot menu after an update, a reset or a power cycle.
