# Proposal: power on -> the launcher (2026-11-19)

Status: **approved 2026-11-19** ("Prossiga": 1A, 2A, 3A, 4A, 5A, 6 as recommended). **Step 1
done 2026-11-19** (CPU): `--seconds 0` (`shell/launcher/run_end.h`, `shell/run_end_test` with its
control, `make -C shell check` clean; `shell/README.md`). **Step 2 done 2026-11-19** (the image,
offline): PID 1 in C (`os/init/init.c`, package `ariel-init`), the bring-up as
`/usr/lib/arielos/bringup`, the watchdog armed before it (`sdk/PROPOSAL-watchdog.md` amendment 1);
selftest 0/0 with `check-image.py` 62 and control 12g, QEMU `test` 0 failures with the same 60
PASS, `board-plan-smoke` 0 (`os/README/boot-system.md`, "PID 1 in C"). **Step 3 done 2026-11-21** (the image, offline): PID 1 starts the launcher after the bring-up, again 1 s after each end, gives up after 3 ends in 60 s, its log in `/run/ariel/` and `ARIEL/launcher.log`, the shutdown stops it first, `ARIEL/no-launcher` (the safe mode); selftest 0/0 (`check-image.py` 64), QEMU `test` 0 failures, 74 PASS with judgement 13 (`os/README/boot-system.md`, "The launcher at power on"); the deviation recorded in `docs/PS5-ALIGNMENT.md`. **Step 4 done 2026-11-22** (the image, offline): PID 1 opens the ACPI `Power Button` input device(s) with `KEY_POWER` before the bring-up and waits on them and a `signalfd` in one `poll(2)`; a press is the `SIGUSR2` power off; QEMU `test` 0 failures, 77 PASS with judgement 14 (`system_powerdown` seen as `KEY_POWER` on q35, `LNXPWRBN`; control: no press, the guest stays up), selftest 0/0 (`os/README/boot-system.md`, "The power button"); the deviation recorded in `docs/PS5-ALIGNMENT.md`. Next: step 5, the documents, then step 6, the board. Image 0.4 queue step 4 (`TODO/part1-phase6-image.md`): the
init starts the launcher after `ready` and supervises it (restart, the screen given back, power off
/ reboot); SSH stays as the way out. `sdk/PROPOSAL-system-image.md` point 6 (approved) already
says the init "becomes a C program when it starts supervising the launcher"; this proposal says how.

## Why

Today the image boots to a text screen with the address and `ssh root@<ip>`
(`rootfs-overlay/init:271-274`), and the launcher is started by hand over SSH
(`os/board-plan.sh:154`). A console turns on into its home screen. The first release needs the
board to boot into the launcher, come back to it if it ends, and turn off cleanly without a PC.

## Facts (read 2026-11-19)

| Fact | Source |
|---|---|
| On the PS4 the kernel's first user process (PID 1) is `/mini-syscore.elf`; it starts `SceSysCore`, which starts `SceShellCore`, the process behind the home screen. Not found for the PS5, and nothing found on whether `SceSysCore` restarts a shell that ended | level 4-5: PS4 testkit boot logs (firmware 1.76) and reverse-engineering notes, e.g. `hackingadventures.ca/posts/ps4-retailkit-part-3/` ("spawned early in SceSysCore's start up procedure just after SceShellCore is spawned"), read 2026-11-19 |
| The init is a busybox `sh` script, PID 1. It holds the watchdog on fd 3 (opened at step 3a, after the data partition), feeds it every 20 s in its last loop, and shuts down on `TERM` (busybox `reboot`) and `USR2` (busybox `poweroff`): kill dropbear, `sync`, unmount `/mnt/usb*`, `/data`, `/system_data`, `/user`, the data partition, then `reboot -f` / `poweroff -f` | `rootfs-overlay/init:178-196, 281-299` |
| The shutdown stops nothing else: a launcher or a title still running when the data partition is unmounted keeps its files open, and the unmount fails (`umount` 2>/dev/null, ignored) | `rootfs-overlay/init:283-290` |
| The launcher ends after `--seconds S`, 30 by default, at most 3600; there is no form that runs until it is stopped | `shell/launcher/launcher.c:1122, 1148, 1212, 1502, 1520` |
| `SIGTERM` / `SIGINT` set `g_stop`; the launcher then closes an open title (`SIGTERM` to the title's process group, `SIGKILL` 2 s later) and exits | `shell/launcher/launcher.c:169-170, 859-861, 1374-1375, 1957-1958`; `shell/launcher/title.h` |
| Without its shader blobs or the font atlas, or without a DRM device it can open as master, the launcher exits 1 at once (QEMU has no amdgpu: `ARIEL-REPORT: dri none`) | `shell/launcher/launcher.c:1394-1399`; `os/README/kernel-image/image-and-boot-test.md`, "What QEMU does not prove" |
| The launcher runs from `/system/ariel` and lists `/user/app` by default (`ARIEL_ROOT=/`) | `os/README/packages.md`, "The launcher on the image"; `launcher.c:1222-1226` |
| When the last file of a DRM device is closed (the master gone) the kernel restores the fbdev console's mode: `drm_release` -> `drm_lastclose` -> `drm_client_dev_restore` -> `drm_fbdev_client_restore`. So the text screen comes back by itself when the launcher ends | linux 6.18.62 `drivers/gpu/drm/drm_file.c:406-408, 441`; `drm_client_event.c:104-123`; `clients/drm_fbdev_client.c:29-41, 96`. The image has `DRM_FBDEV_EMULATION=y`, `FRAMEBUFFER_CONSOLE=y` (`.config:3351, 3498`) |
| The ACPI power button is an input device that reports `KEY_POWER` (or `KEY_SLEEP`); nothing in the image reads it today, so a press does nothing | `drivers/acpi/button.c:475, 619`; `.config:590` `ACPI_BUTTON=y`, `:2476` `INPUT_EVDEV=y` |
| QEMU's monitor command `system_powerdown` is documented as sending an ACPI power-down request to the guest; that it reaches the image's `KEY_POWER` device on q35 was not seen when this was written; **seen in step 4, 2026-11-22**: `KEY_POWER` on `/dev/input/event0`, `LNXPWRBN/button/input0` | QEMU's monitor documentation (not read in source); `os/image/qemu-test.sh` judgement 14 |
| The SDK's pad code opens `/dev/input/event*` devices that are pads; the power button is not a pad | `sdk/src/pad.c:324-347` |
| busybox ash in the image has `wait -n` (`ASH_BASH_COMPAT=y`) | busybox 1.37.0 `shell/ash.c:4657, 4688`; `.config:1148` |

Not found in any source read: how a PS5's system restarts its shell after a crash, and what the
PS5's power button does in each state (Ariel has no rest mode either way).

## Options

### 1. Who starts and supervises the launcher

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **PID 1 becomes a small C program** (`/init`). It mounts the kernel's file systems, opens and feeds the watchdog, runs today's steps 2-7 as a script (`/usr/lib/arielos/bringup`, the same markers), then starts the launcher and supervises it, and owns the shutdown and the power button | The form already approved (system-image point 6). The part that must never fail (PID 1: reaping, the watchdog, the shutdown) is small, compiled and testable; the bring-up stays readable as a script, where it is only calls to tools (sfdisk, e2fsck, mdev, udhcpc, dropbear). Closest to the PS4's split: a PID 1 that starts the system core, which starts the shell | Two files instead of one; the watchdog is armed before the bring-up (point 6 below) |
| B | Everything in C, the bring-up too | One binary | The bring-up rewritten for no gain: it is a sequence of tool calls; every QEMU judgement re-proved on new code |
| C | The `sh` init supervises (a loop with `wait -n`) | Smallest change | PID 1 stays a shell script for the life of the system, the opposite of the approved plan; signal handling and reaping in ash are harder to test |

### 2. The launcher's run time

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **`--seconds 0` means no end**: the launcher runs until `SIGTERM` | One value, no new flag; every other use unchanged | None found |
| B | A new `--system` flag (no end, plus other system-only behaviour) | Room for later system-only behaviour | A second way to say one thing today |

### 3. When the launcher ends

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **Started again after 1 s, whatever the cause; after 3 ends within 60 s PID 1 gives up** until the next boot: the marker `ARIEL-INIT: launcher FAIL gave up: 3 ends in 60 s (last: exit N / signal S)`, the text screen (back by itself, facts) shows it with `ssh root@<ip>`, and the launcher's log is saved to the ESP | A crash comes back to the home screen as on a console; a launcher that cannot start (no GPU, a missing file) stops looping and leaves the board reachable | A launcher that crashes slowly (once a minute) is restarted for ever; that is the console's behaviour too |
| B | Started again for ever, with a growing delay | Never gives up | A launcher that cannot start keeps the GPU and the log busy for ever, and QEMU (no GPU) would loop |
| C | Not started again; the text screen | Simplest | A crash leaves the user at a text screen |

### 4. The launcher's output

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **`/run/ariel/launcher.log`** (RAM), one per start, the previous start kept as `launcher.log.1`; both copied to `ARIEL/launcher.log` on the ESP when PID 1 gives up and at each clean shutdown | Read over SSH while it runs; readable on the PC after a give-up or a power off; RAM holds two runs at most | A power cut loses the last run's log (only the init's log is saved during the boot) |
| B | The launcher's lines in `init.log` | One file | The init's markers drowned in the launcher's lines |

### 5. Power off and reboot

Common to every option: busybox `poweroff` / `reboot` (over SSH, and later the UI's power entries:
`kill(1, SIGUSR2)` / `kill(1, SIGTERM)`, the contract the UI track draws on) reach PID 1 as today.
PID 1 now **stops the launcher first** (`SIGTERM`; the launcher ends its title; `SIGKILL` after 5 s),
then everything else, then unmounts and turns off.

| | Option | For | Against |
|---|---|---|---|
| **A** (recommended) | **The power button: a press turns the board off cleanly** (PID 1 reads the ACPI "Power Button" input device and does the `USR2` shutdown) | The only way to turn off cleanly without a PC: the home menu has no Power entry (the UI track, 2026-11-19); a console's power button turns it off | No rest mode (Ariel has none); a press during a title ends the title without asking |
| B | The button does nothing (today) | Nothing to build | Turning off means cutting power, with the data partition mounted |

### 6. Small points (recommended, no alternative worth a row)

- **The watchdog armed before the bring-up** (with 1A PID 1 opens it right after its mounts and
  feeds it every 20 s from its own loop while the bring-up runs). Today it is armed after the data
  step (`sdk/PROPOSAL-watchdog.md`); arming earlier also covers a hang in the disk wait or the
  first-boot grow, and the feeding no longer depends on the script's steps. Recorded as an
  amendment to the watchdog proposal.
- **`ARIEL/no-launcher` on the ESP**: the boot stops at the text screen and SSH, as today
  (`ARIEL-INIT: launcher skipped: ARIEL/no-launcher`). The safe mode for board work with nobody
  at the screen (no GPU state started), the same shape as `ARIEL/watchdog-test`.
- The launcher runs as root from `/system/ariel` with `ARIEL_ROOT=/`, fd 3 (the watchdog) closed,
  stdin `/dev/null`: `./shell/ariel_launcher --seconds 0`.

## What does not change

- The bring-up steps, their order and their markers (`ARIEL-INIT: <step> ok|FAIL`); every QEMU
  judgement 1-12 passes unchanged on the new PID 1 (that is step 2's regression test).
- SSH: started before the launcher, always on, by key only.
- The launcher's own behaviour, except `--seconds 0`.

## Deviation to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

On the PS4 `mini-syscore` (PID 1) starts a separate `SceSysCore`, which starts the shell (level
4-5, not seen for the PS5). Ariel's PID 1 plays both parts (the start of the system and the shell's
supervisor), and the launcher plays `SceShellCore` and `SceShellUI` in one process (as already
recorded). The PS5's restart policy for its shell is not known; Ariel's (point 3A) is its own.

## Steps and checks

1. **The launcher (2A)**, CPU only: `--seconds 0` accepted, negative and > 3600 still refused;
   `shell/` check with a control (`--seconds 0` before the change refused).
2. **PID 1 in C (1A, 6)**: `os/init/init.c`, a package `ariel-init` installing `/init`; today's
   steps 2-7 moved to `/usr/lib/arielos/bringup`. Proof: `os/build.sh test` and `selftest` with no
   judgement changed (60 PASS); `check-image.py` holds `/init` as an ELF and `bringup`.
3. **Supervision (3A, 4A, 5, 6)**: QEMU, with a stand-in launcher chosen by a test hook on the ESP
   (`ARIEL/launcher-test`: `usr/lib/arielos/launcher-stand-in`, a script that logs its start and
   waits for `TERM`, or exits at once):
   - QEMU's real launcher (no GPU) exits 1 three times: the give-up marker, SSH still works,
     `ARIEL/launcher.log` on the ESP;
   - the stand-in killed with `SIGKILL` is started again within 2 s;
   - `poweroff` over SSH: the stand-in's "TERM" line comes before the unmount, and QEMU exits;
   - controls: `ARIEL/no-launcher` starts nothing (no launcher process, the skipped marker); a
     stand-in that exits once (not 3 times) is not given up on.
4. **The power button (5A)**: QEMU `system_powerdown` -> the clean shutdown lines and QEMU exits;
   control: no press, the board stays up past the same wait.
5. **Documents**: `os/README/boot-system.md` (the boot, the safe mode, the log), the watchdog amendment, the
   deviation, `TODO.md`, this status.
6. **The board**, with the author (image 0.4 step 6): power on -> the launcher on screen; a title
   opened and closed; the power button; `poweroff` over SSH; `ARIEL/no-launcher`.

## To decide

1. **1A**: PID 1 in C (mounts, watchdog, supervision, shutdown, power button), the bring-up kept
   as a script it runs.
2. **2A**: `--seconds 0` = the launcher runs until stopped.
3. **3A**: started again after 1 s; given up after 3 ends in 60 s, with the text screen and SSH.
4. **4A**: the launcher's log in `/run/ariel/`, copied to the ESP on a give-up and a clean shutdown.
5. **5A**: the shutdown stops the launcher first; a press of the power button turns off cleanly.
6. **6**: the watchdog armed before the bring-up (watchdog amendment); `ARIEL/no-launcher`.
7. The order: steps 1 to 6 as above.
