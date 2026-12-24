# Proposal: the hardware watchdog on the ArielOS image (2026-11-13)

Status: **approved 2026-11-13** (the author: "Prossiga" = 1A, 2A, 3A and the test hook of To
decide 4; `docs/DECISIONS.md`). Steps and checks 1-3 implemented 2026-11-13 (image 0.4-dev,
`os/README/hardware.md` "The hardware watchdog"); the QEMU test fires `i6300esb` (30 s after the feeding
stopped), not the board's TCO. The Bazzite check (proof 2) done 2026-11-13: the driver probes
(`Using 0xfed80b00 ...`, `initialized. heartbeat=60 sec`), identity `SP5100 TCO timer`,
`bootstatus` 0, systemd `RuntimeWatchdogUSec=0` (`docs/BOARD-FACTS/sound-titles-image.md`). Left: proof 3 with the
author. Image 0.4, the safety net item (`TODO/part1-phase6-image.md`,
"Image 0.4: the launcher can run"). Not an SDK API change: no title sees the watchdog. A proposal
because it changes the init (PID 1) and adds a way for the board to reset itself, and the author's
rule applies: the board must never hang unattended, and nobody resets it when the author is away
(2026-11-13; `research/bc250-gpu-clock-plan.md`, D6).

## What is needed

On the image a hang that stops the whole system (a kernel panic, a lock-up of every CPU or of the
bus, user space starved) leaves the board dead until someone presses its button. Bazzite boots
again after any reset (the firmware's boot order was not changed: the image is picked by hand), so
a reset is the safe landing. What is missing is something that resets the board when the image
stops answering, and nothing else.

## Facts from the sources (read 2026-11-13)

| Fact | Level, source |
|---|---|
| The board's FCH SMBus function is **`1022:780b` rev `0x16`** at `00:14.0` ("FCH SMBus Controller", `piix4_smbus`, modules `i2c_piix4, sp5100_tco`); on Bazzite `sp5100_tco` is **loaded** (`lsmod`, 0 users) | 1, the board on Bazzite, `captures/20261110-os-survey/survey.txt` (`lspci -nnk`, `lsmod`; local) |
| `sp5100_tco` matches `1022:780b` (`PCI_DEVICE_ID_AMD_HUDSON2_SMBUS`) and picks the register layout from the revision: `780b` with revision `>= 0x41` is `efch`, `790b` with revision `>= 0x51` is `efch_mmio` (the Zen one), anything else of AMD's is **`sb800`**. So on this board the driver takes the **`sb800` layout**: PM index / data I/O ports `0xCD6` / `0xCD7`, the timer base read from PM register `0x48`, 1 s resolution set in PM `0x4C`. That the old layout works on this FCH is **not known**; the probe either logs `Using 0x... for watchdog MMIO address` and `initialized. heartbeat=60 sec (nowayout=0)`, or fails with `Watchdog hardware is disabled` (control bit 3) | 1, kernel v6.18.62 `drivers/watchdog/sp5100_tco.c` `tco_reg_layout()`, `sp5100_tco_setupdevice()`, `sp5100_tco_timer_init()`, `sp5100_tco.h`; `include/linux/pci_ids.h` |
| A loaded module does not prove a working probe: `sp5100_tco_init()` registers a platform device and driver; a failed probe leaves the module loaded. The Bazzite kernel log was not captured in the survey: **a board check** | 1, same file, `sp5100_tco_init()` |
| The driver's defaults: heartbeat 60 s (`heartbeat`, 1-65535), action reset (`action=0`; 1 = power off), `nowayout` = `CONFIG_WATCHDOG_NOWAYOUT`. At probe it **stops** the timer: nothing counts until a process opens `/dev/watchdog`. It reads the "fired" bit (control bit 1) before clearing it and reports it as `bootstatus` `WDIOF_CARDRESET` (`0x20`), so the first kernel that loads the driver after a watchdog reset can tell | 1, same file, module parameters, `sp5100_tco_timer_init()`; `include/uapi/linux/watchdog.h` |
| Opening starts it, any write pings it. A close without the magic `V` leaves it running ("watchdog did not stop!"); with `nowayout` not even `V` stops it. The driver calls `watchdog_stop_on_reboot()`: a clean `reboot` / `poweroff` stops the timer from the reboot notifier (`ops->stop` directly, so also with `nowayout`) | 1, kernel v6.18.62 `drivers/watchdog/watchdog_dev.c` `watchdog_release()`, `watchdog_core.c` `watchdog_reboot_notifier()` |
| The image today: `CONFIG_WATCHDOG=y`, `CONFIG_SP5100_TCO` not set, `CONFIG_WATCHDOG_NOWAYOUT` not set, `CONFIG_PANIC_TIMEOUT=0` (a panic waits forever), soft / hard lock-up detectors off. Bazzite: `SP5100_TCO=m`, `NOWAYOUT` not set, `PANIC_TIMEOUT=0`, both lock-up detectors on | 1, the image's `.config` (build volume); the survey's Bazzite config |
| busybox 1.37.0 in the image has the `watchdog` applet: it daemonizes, opens the device, `WDIOC_SETTIMEOUT` (`-T`, default 60 s), writes a zero byte every `-t` (default half of `-T`); **on any fatal signal (TERM among them) it writes `V` and closes**, which disarms a watchdog without `nowayout` | 1, `busybox-1.37.0/miscutils/watchdog.c`; the image's busybox `.config` (`CONFIG_WATCHDOG=y`) |
| QEMU in the builder emulates a PCI watchdog, `i6300esb` (`-device i6300esb`, `-action watchdog=reset`); its Linux driver is `I6300ESB_WDT`, which binds only to Intel's `8086:25ab`, absent on the board | 1, `qemu-system-x86_64 -device help`, `-action help` in the builder; kernel v6.18.62 `drivers/watchdog/Kconfig` |
| The PS5: no public source describes a system watchdog or what the console does when its system hangs | none |

## What is closest to the PS5

No source, so no claim: the PS5 column cannot rank these options. The console's principle that
does apply is the one the project already follows: the system owns the machine's liveness and no
title can turn it off (`docs/ROADMAP.md`, the console contract). The options below are ranked on
that and on the author's rule (no unattended hang, a reset lands on Bazzite).

## Options

### 1. Who feeds the watchdog

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **PID 1 itself**: the init opens `/dev/watchdog` once (fd 3, never closed) and writes to it from its main loop; `CONFIG_WATCHDOG_NOWAYOUT=y` so nothing can stop it but a clean reboot | Liveness = the system's own process, the one that will supervise the launcher (`init`, header comment: it becomes a C program); PID 1 never exits, so the fd never closes; no daemon; nobody (no title, no SSH session) can disarm it | The init's loop wakes every 20 s instead of every hour; the boot stages before arming are not covered (2) |
| B | busybox `watchdog -T 60 /dev/watchdog`, started by the init | One line; a known tool | Feeds while PID 1 itself is stuck; a `kill` of the daemon writes `V` and **disarms** it (only `nowayout` prevents that); one more process |
| C | No hardware watchdog; only `panic=` (3) | Nothing to fail on the FCH | A frozen bus or all CPUs locked stay frozen: the case the item is for |

### 2. When it is armed, and the heartbeat

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Armed just before the GPU clock stage (3b)**, heartbeat **60 s** (the driver's default), fed after each later stage and every 20 s in the loop | Covers the first write to the GPU's power management (the SMU) and everything after; the stages after 3b are bounded (clock wait 10 s, network 10 s + `udhcpc` 5 x 2 s, `dropbear` 1 s): far below 60 s | The disk stage (the first boot's grow and `e2fsck` of a 1 TB partition, unbounded) and the kernel's own boot (amdgpu probe) are not covered |
| B | Armed at the init's start, 60 s | Covers the disk stage too | A first-boot grow longer than 60 s resets the board in the middle of `resize2fs` |
| C | Armed at `ready` | Nothing in the boot can trip it | The clock stage, the riskiest step of the boot, not covered |

### 3. A kernel panic

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Leave `PANIC_TIMEOUT=0`**: after a panic nobody feeds, the hardware resets in at most 60 s | One mechanism; a panic is the watchdog's case anyway; the panic text stays on the screen for up to a minute | A panic before arming (in the kernel's boot) still waits forever |
| B | `panic=10` on the command line | A faster reset, also before arming | The panic on the screen for only 10 s; a reset that no longer proves the hardware watchdog in the board test (the kernel would reset first) |

Lock-up detectors (Bazzite has them) are not proposed: a soft lock-up of one CPU leaves PID 1
running and feeding; making it panic is a policy of its own, for later if a board run shows one.

## The proof

1. **Offline (QEMU, every `build.sh test`):** the image also gets `I6300ESB_WDT=y` (binds nothing
   on the board) and the QEMU test runs with `-device i6300esb -action watchdog=reset`. Checks: the
   init's marker `watchdog ok <identity> timeout 60`; **control**: a test hook the init honours
   (a file `ARIEL/watchdog-test` on the ESP: PID 1 stops feeding after `ready`) must make QEMU
   reset, seen as a second `ArielOS ... init` banner in the serial log within 60 + 20 s (only
   the reset itself is judged there, not a fired bit). Without the hook: no second banner in
   120 s.
2. **On Bazzite, read only (`gfx-ok`), when the author announces the board:** `dmesg | grep -i
   'tco\|watchdog'`, `ls /sys/class/watchdog/`, for each: `identity`, `state`, `timeout`,
   `bootstatus`; `systemctl show -p RuntimeWatchdogUSec -p RebootWatchdogUSec` (whether Bazzite's
   systemd arms it). If the probe failed (`Watchdog hardware is disabled` or no `SB800 TCO`), the
   item stops here and 1C is all the image can have: the author decides then.
3. **With the author at the board** (the image 0.4 boot): the init's `watchdog ok` marker; then
   the hook (1): the board must reset by itself and Bazzite come up; on Bazzite
   `/sys/class/watchdog/watchdog0/bootstatus` = `32` (`WDIOF_CARDRESET`). **Control:** a plain
   `reboot` over SSH from the image must leave `bootstatus` = `0` (the reboot notifier stopped it).

## Steps and checks (after approval)

1. Fragment: `SP5100_TCO=y`, `I6300ESB_WDT=y`, `WATCHDOG_NOWAYOUT=y` (`check-config` holds each).
2. Init: open the first `/dev/watchdog*`, log its `identity` and `timeout` (marker `watchdog ok |
   FAIL | skipped: none`), `WDIOC_SETTIMEOUT` is not available from `sh`: the 60 s comes from the
   driver default (no module parameter needed), checked by reading `timeout` in sysfs; feed after
   each stage from 3b on and in the main loop (`sleep 20`); the ESP hook; no watchdog = the boot
   goes on (a marker, never a failure that stops the boot).
3. The QEMU test's two runs (with and without the hook); `first-boot-check.py` judges the marker on
   the board; `os/README/hardware.md` and `docs/BOARD-FACTS.md` say what the image arms and what it does
   not cover.

## To decide

1. Who feeds: **1A** (PID 1, `nowayout`), 1B (busybox daemon) or 1C (none, `panic=` only).
2. When and how long: **2A** (before the clock stage, 60 s), 2B (at the init's start) or 2C (at
   `ready`).
3. A panic: **3A** (no `panic=`, the watchdog resets) or 3B (`panic=10`).
4. The ESP test hook (`ARIEL/watchdog-test`, PID 1 stops feeding): acceptable on a system image?
   It can only cause a reset, the safe direction; without it the board test has no way to fire
   the watchdog on purpose.

## Amendment 1 (2026-11-19): armed before the bring-up

Approved with `sdk/PROPOSAL-boot-to-launcher.md` (point 6, "Prossiga" 2026-11-19). PID 1 is now
a C program (`os/init/init.c`) that runs the boot's steps 2-7 as a script. It opens the watchdog
right after its own mounts, before the disk step, and feeds it every 20 s from its own loop for
the life of the system; the bring-up script no longer touches it. Point 2's "armed before the
first write to the GPU's power management" still holds (earlier, not later), and the disk wait
and the first-boot grow are now covered too (they were not: "Not covered" in `os/README/hardware.md`).
Only a hang of the kernel or of PID 1 stops the feeding, as before. The test hook keeps its
meaning: the bring-up reads `ARIEL/watchdog-test` and leaves `/run/ariel/watchdog-test`; PID 1
stops feeding when the bring-up ends (after `ready`). The markers are unchanged; the `watchdog`
line now comes right after `mounts`.
