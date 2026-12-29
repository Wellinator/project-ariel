# ArielOS image: PID 1, launcher at power on, login, update

Part of [the ArielOS image document](../README.md): PID 1 in C, the launcher supervised at power on, the power button, logging in, updating the system.

## PID 1 in C (image 0.4, queue step 4)

`sdk/PROPOSAL-boot-to-launcher.md`, approved 2026-11-19; its step 2. `/init` is `os/init/init.c`
(package `ariel-init`, built with `-Wall -Wextra -Werror` by the image's toolchain). In order:
1. the kernel's file systems and the console as stdin / stdout / stderr; `ArielOS <version>,
   init` and `ARIEL-INIT: mounts ok` (or `mounts FAIL <mount point> (<error>)`);
2. the watchdog (above, "The hardware watchdog" ([hardware.md](hardware.md))), its marker right after `mounts`;
3. `/bin/sh /usr/lib/arielos/bringup`, the steps `disk` to `ready` with the same markers (the old
   sh init without its step 1, its watchdog block and its last loop), fed meanwhile;
4. when the bring-up ends: `ARIEL-INIT: bringup FAIL exit|signal N` if it did not exit 0, the
   watchdog's test hook, then the loop: feed every 20 s, reap any orphan (`mdev -d`, `udhcpc`,
   dropbear are the bring-up's children, reparented to PID 1), and on `SIGTERM` / `SIGUSR2` the
   shutdown (dropbear stopped, console storage written back with `syncfs`, `/mnt/usb0..7`, `/data`,
   `/system_data`, `/user`, `/mnt/ariel` unmounted, `reboot(2)`; no `sync(2)` since 2026-12-23). A signal during the bring-up is kept and
   acted on when it ends (the sh init had no trap then and lost it).

PID 1 writes each line to `init.log`, `tty1` and the serial line, which it keeps open with
`O_NONBLOCK` and never closes (each close of `/dev/ttyS0` waited about 30 s on the board, above).
The launcher's supervision (next section) is the proposal's step 3; the power button ("The power button", below) is step 4.

Result 2026-11-19, without the board: `build` clean; `selftest` 0 failures, 0 skipped,
`check-image.py` 62 checks (was 59: `/usr/lib/arielos/bringup` present and executable, `/init` an
x86-64 ELF whose interpreter and NEEDED libraries are in the image), control 12g (the ELF check
pointed at the bring-up script fails, only it); `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 60
PASS, the same judgements as before (the regression proof of the step); `board-plan-smoke` 0
failures. Cost: `rootfs.cpio` 36,724,224 -> 36,736,512 bytes; the `.img.xz` 30,227,196 bytes
(SHA-256 of the image 0c036346...). Not booted on the board.

## amdgpu loaded by the bring-up (the WGP map, power track S11)

`sdk/PROPOSAL-cu-map-boot.md`, amendment 1 (1C), approved 2026-12-14: amdgpu is a module
([kernel-image/kernel.md](kernel-image/kernel.md)) and the bring-up loads it in its step **2w**,
right after the data step and before anything uses the GPU, with the user's WGP map. The step
runs `usr/lib/arielos/wgp-boot boot` (`os/init/wgp-boot.c`, package `ariel-init`; its logic
`os/init/wgp_boot.h`, the decision `system/libs/wgp_var.h`), or `boot --no-data` when the data
step failed. In order:
1. `ARIEL/wgp-fused` on the ESP (read with the other ESP switches in step 2, left as
   `/run/ariel/wgp-fused`; when the ESP cannot be mounted in step 2 the switch is not seen and
   ignored) or no data partition: source `fused`, the map file not read,
   `modprobe amdgpu ariel_wgp_mask=` (the empty value comes after any command-line mask busybox
   passes, the last value wins, and patch 0005 takes empty as the fused map with no write);
2. else the last `amdgpu.ariel_wgp_mask` on `/proc/cmdline` (batch images): source `cmdline`,
   the file not read, nothing added (busybox passes the value itself); a value patch 0005 would
   refuse is reported `fused` and gets the empty option;
3. else `/system_data/priv/arielos/wgp-map` (32 bytes, `wgp_var.h`'s layout): a file whose board
   id is not this board's (the CRC-32 of DMI `product_uuid`, else `board_serial`, placeholders
   such as all zero or "Default string" skipped, and `03000200-0400-0500-0006-000700080009`,
   reported as a common AMI default UUID, not verified, skipped too; else `eth0`'s MAC; board
   case V1 reads the BC-250's own `product_uuid` and `board_serial`) is not applied (source
   `fused`, `ariel_wgp_mask=`); else `wgpv_decide()`, a needed write (the tried mark, a drop,
   the counter, a demotion) done first (a temporary file, `write`, `fsync` checked, `rename`, the
   folder's `fsync`, a read-back; a failure unlinks the temporary file and the boot runs the fused
   map), then `modprobe amdgpu ariel_wgp_mask=m0,m1,m2,m3`; every fused source, in any branch,
   loads with the empty `ariel_wgp_mask=` (the review of 2026-12-14: no command-line value, an odd
   spelling the parser missed included, can reach the registers);
4. for a source that writes masks: `modprobe`'s exit code and `cu_active_number`
   (`AMDGPU_INFO_DEV_INFO` on amdgpu's render node) against 2 x the WGPs of the masks; a
   mismatch, a failed `modprobe` or no render node is `not-applied`.

The outcome goes to `/run/ariel/wgp-source` (first line the source or `not-applied`, then
`decided`, `masks`, `modprobe ... exit N`, `cu N expected M` for a checked source, `board`,
`reason`) and to the marker `ARIEL-INIT: wgp ok|FAIL <source> <masks>, modprobe amdgpu ... exit N;
<reason>` (FAIL: `modprobe` failed or `not-applied`). If `wgp-boot` could not run at all, the step
still loads amdgpu with `ariel_wgp_mask=` so the screen and the launcher come up. The gates the
system's map code (step 3 of the proposal) runs at `ready`, `wgp-boot promote | clear-counter |
end-oneshot`, read that first line and refuse `not-applied`; `wgp_var.h` adds the source and
entry rules. `wgp-boot board-id` prints this board's id. amdgpu is never unloaded (an `rmmod` and
a new load would run patch 0005's first init again). The screen keeps the firmware's picture until
amdgpu's fbdev, now after the data step ([O], board case V1). amdgpu's `delayed_init_work` (its
IB tests, 2 s after the probe, `amdgpu_device.c:100, 4897-4898`) now runs beside steps 3b
(`gpu-clock-set`) and 3c (`sound-out`); no wait was added: `gpu-clock-set` already waits up to
`ARIEL_GPU_WAIT` (10 s) for the overdrive file. HDMI audio: amdgpu now loads at about t = 9.8 s
(QEMU, 2026-12-14) instead of before `/init`, so the HDA codec of the GPU's audio function may not
be bound when `sound-out` runs (step 3c, no wait of its own): `sound-out` would then say "skipped"
or fail, and whether `snd_hda_intel` binds at all with amdgpu loaded later is [O]; board case V1's
`sound` marker answers both.

The PS5's flat apertures (`sdk/PROPOSAL-ps5-apertures.md`, option A, approved 2026-12-23; kernel
patch 0007, [kernel-image/kernel-patches.md](kernel-image/kernel-patches.md)): before `wgp-boot`
runs, step 2w writes `/etc/modprobe.d/ariel-ps5-apertures.conf`, `options amdgpu
ariel_ps5_apertures=1`. busybox 1.37.0's modprobe reads every `*.conf` there and puts those
options first on the module's load, before `/proc/cmdline`'s and its own arguments
(`modutils/modprobe.c`: the read of `/etc/modprobe.d` at lines 657-658, the `*.conf` filter at
262-269, the `options` lines at 307-312, their place on the load at 468-473), so both loads (`wgp-boot`'s and the
fallback's) carry it and `wgp-boot`'s `modprobe amdgpu ariel_wgp_mask=...` line and its records
are unchanged. The rollback needs no new image: `/system_data/priv/arielos/ps5-apertures-off` on
the data partition (any content) leaves the file out, and amdgpu keeps Linux's apertures. Without
the data partition the switch cannot be read and the default (on) applies. After the load the step
reads `/sys/module/amdgpu/parameters/ariel_ps5_apertures` and appends `; ps5 apertures on|off by
<file>, amdgpu.ariel_ps5_apertures=<value>` to the `wgp` marker; a value other than the one asked
for (`none` on a kernel without 0007, or a failed write) makes the marker `FAIL`. Judged by the
offline boot test, judgement 20 (`os/image/qemu-test.sh`: the line, the sysfs parameter 1 and the
marker, with four controls), passed 2026-12-23 on a title-f build (256 PASS,
0 failures). On the board since 2026-12-24 (image 0.1.0-dev at the 2026-12-24 commit): the marker says `ps5
apertures on, amdgpu.ariel_ps5_apertures=1` (read over SSH from the board's `/run/ariel/init.log` on
2026-12-24, boot 957c3195; not kept in a capture), dmesg names the two apertures, and the GPU reads them
(`20261224-131402-compute-ldsaperture`). Still to be judged on the board: the rollback file, which
was not exercised in QEMU either.

Cost (the build of 2026-12-14): `amdgpu.ko` is 22,115,584 bytes, debug sections stripped
(`readelf -S`: none), its symbol table and relocations kept for loading: text 10,124,497 bytes
(`size`), data 407,100, bss 223,648, `.rela.text` 3,819,024, `.symtab` 930,984, `.strtab` 544,198.
It brings a new dependency, `amdxcp.ko` (11,528 bytes), with ttm, gpu-sched, drm_buddy, drm_exec,
drm_suballoc_helper, drm_ttm_helper, drm_display_helper, drm_panel_backlight_quirks,
i2c-algo-bit and cec (`modules.dep`; 21 modules, 23.4 MB in `/lib/modules`). The initramfs is
RAM-resident, so the `.ko` files stay in RAM beside the loaded copy (about 22 MB more than the
built-in driver). The build's `rootfs.cpio` is 74,781,696 bytes, the kernel EFI (with the
initramfs) 40,199,168, the `.img.xz` 40,034,104 (after the review's fixes) (the last size recorded before this change,
`hardware.md`, was 30,317,496 for an older 0.4-dev, so the module's own share is not isolated).

Checks: `make -C system check-wgp-boot` (`system/test_wgp_boot.c`: every case of the amendment's
CPU paragraph on a temporary folder with a fake `modprobe` and a fake CU count, and four controls:
`modprobe` before the needed write, the file read when the command line has a mask, a gate that
ignores `not-applied`, a placeholder `product_uuid` taken as the board id); QEMU judgement 20
([kernel-image/image-and-boot-test.md](kernel-image/image-and-boot-test.md)).

**The simulated crash (board case V3b, the author 2026-12-14, in place of a cut at the plug).**
A file `ARIEL/wgp-test-crash` on the ESP (read with the other switches in step 2, left as
`/run/ariel/wgp-test-crash`): right after `wgp-boot` has durably written the tried mark of a
pending or one-shot map (the write's `fsync`, `rename`, the folder's `fsync` and the read-back all
passed; no `sync` added) and before `modprobe`, it writes `b` to `/proc/sysrq-trigger`:
`write_sysrq_trigger` -> `__handle_sysrq(c, false)` (no `sysrq_enabled` check) ->
`sysrq_handle_reboot` -> `emergency_restart()` (`drivers/tty/sysrq.c:163-168, 583-608,
1206-1228`; `CONFIG_MAGIC_SYSRQ=y`): no sync, no unmount, no device shutdown. It cannot loop: the
next boot reads the tried mark, `wgp_var.h` drops the entry (`fallback-validated` or
`fallback-fused`), writes no tried mark, so there is no second crash. A counter write, a drop, a
demotion or a failed write never fire it. If the write returns (no reset), the boot goes on and
the reason says so. `check-wgp-boot` proves it with an injected crash (`struct wgpb_cfg`
`crash_fn`): the crash after the tried mark of a pending and a one-shot map with the file already
holding it and no `modprobe`, the next boot's rollback with no second crash, none after a counter
write, a failed write or without the switch, a crash write that returns, and the real write path
writing exactly `b` to a plain file; control 5 (the crash after any needed write) is caught. What
it does not cover: a real power loss also takes the USB stick's power, so its own write cache is
lost with it; after `sysrq b` the board's reset may leave the stick powered and its cache
flushed. Whether the stick keeps what `fsync` returned through a real power loss stays untested
(the proposal, amendment 1, "Checks and board cases").

### amdgpu.ko deleted once loaded (the author, 2026-12-15)

With amdgpu a module, `rootfs.cpio` is 71.5 MiB, above the 64 MiB of `sdk/PROPOSAL-system-image.md`
point 4 (the initramfs stays resident in RAM). amdgpu is never unloaded (amendment 1, point 7), so
once `/sys/module/amdgpu` exists (the `wgp-boot` load or the fallback `modprobe`) the bring-up deletes
`/lib/modules/<release>/kernel/drivers/gpu/drm/amd/amdgpu/amdgpu.ko` (22,115,584 bytes; its
dependencies stay); the `wgp` marker says so, and a missing file or a failed `rm` makes it FAIL.
`check-image.py` judges the size resident after the bring-up (the cpio's file bytes minus the
`.ko`: 52,620,567, 50.2 MiB; page rounding not counted) against 64 MiB, control 12h (the `.ko` not
subtracted, 71.3 MiB) fails; `qemu-test.sh` checks the file gone, the module loaded and `ttm.ko`
kept, with a control. The peak until the load stays 71.5 MiB. The definitive form is the squashfs of
that proposal's option B (`TODO/part1-phase6-image.md`).

### The map checked before `ready` (step 3d, `wgp-check`; the proposal, "Step 3 as built")

`usr/lib/arielos/wgp-check`, sourced by the bring-up after the clock (3b) and the sound (3c) steps,
marker `wgpcheck`, reads this boot's source from `/run/ariel/wgp-source`:
- `pending`: `/system/ariel/tests/compute/wgp_health_test` (`--reps 10`, killed after 120 s) at
  1000 MHz, then at 2000 MHz (`ARIEL_GPU_CEIL=2000 gpu-clock-set`, 1000 mV), then the clock back to
  1000 MHz; two PASS: `wgp-boot promote` and `health-record promoted`. Any failure: `health-record
  rejected`, `wgp-boot reject`, the log to the ESP, `reboot`, with **no GPU or clock write after the
  failed run** (a hung GPU could block it while PID 1 keeps feeding the watchdog). PID 1 holds a
  reboot asked during the bring-up and does it when the script ends, before the launcher
  (`os/init/init.c`, "a reboot / power off asked during the bring-up"). A clock not set (the test
  not run) rejects without marking any WGP failed.
- `validated` / `fallback-validated`: `wgp-boot clear-counter`.
- `fused` / `fallback-fused`: `wgp-boot factory-record` (the factory masks from `AMDGPU_INFO`
  `cu_bitmap` into `wgp-health`; nothing in QEMU, which has no AMD device).
- anything else: nothing. A missing `wgp-boot` is a FAIL marker, never a stop.
Checks: `check-wgp-boot` (reject, health-record, factory-record and their controls),
`os/image/wgp-check-test.sh` on fakes (selftest 13b: promote, fail at 1000 / 2000, a hang killed,
the clock not set, the test switch below, nine controls), the QEMU fused path. The blob comes
from the versioned `tests/compute/llvm/wgp_health.bin`, equal to `wgp_health.s` assembled (`make -C
tests/compute check-llvm-bin`). Not yet on the board.

**The forced failure (the S11 board batch).** A file `ARIEL/wgp-test-fail` on the ESP (read with
the other switches in step 2, left as `/run/ariel/wgp-test-fail`): on a `pending` boot the 1000 MHz
run gets `--judge-wgp SE.SA.WGP` for the first WGP that is off in this boot's masks
(`wgp-source`'s `masks` line, SE0.SA0 .. SE1.SA1, WGP 0..4). The test judges it as a real
requirement and no wave can reach it, so the run's own verdict is coverage failed (exit 7, that
WGP's `[wgp]` line `LOW`) and the normal failure path runs: `health-record rejected`, `reject`, one
restart. It is not `--extra-wgp`: that is the test's control, which exits 0 when it sees the
planted defect; the first version of this switch used it and the board batch of 2026-12-15 saw the
map promoted (exit 0). The marker says the switch was set and which WGP; with every WGP on, the
switch is ignored and the marker says so. `health-record` marks the judged WGP failed (a run
judged it, though it is off in the map) and the map's WGPs by their own lines (`ok` in every run:
passed). For the same batch `wgp-boot`
sets and reads the map from a shell, through `system/libs/wgp_map.h` (the launcher's own rules
and writes): `status`, `set-pending m0,m1,m2,m3`, `cancel-pending`, `restore-factory`
(`os/init/wgp-boot.c`; `check-wgp-boot` cases with controls 9-13; control 14: `health-record`
ignoring the judged WGP). `wgp_health_selftest` case (b'''') judges `--judge-wgp` on the host.

## The boot picture (power track S11, the author 2026-12-14)

With amdgpu a module (above), the screen had no framebuffer until step 2w and kept the firmware's
last picture for about 10 s. Now the kernel's simpledrm shows the firmware's EFI GOP buffer from
its `device_initcall` on (`CONFIG_SYSFB_SIMPLEFB`, `CONFIG_DRM_SIMPLEDRM`, `CONFIG_FB_DEVICE` for `/dev/fb0`:
[kernel-image/kernel.md](kernel-image/kernel.md)), and the bring-up's first step, **1p**, runs
`usr/lib/arielos/boot-picture draw` (`os/init/boot-picture.c`, package `ariel-init`) before the
disk wait:
- **The picture** is the launcher's boot screen at rest (DESIGN.md "Boot"), not a new design:
  `shell/launcher/boot.h`'s `boot_bake()`, the lockup baked composed in the Aurora theme as the
  launcher's atlas bakes it (`library.h`), 360 lines tall at 1080 and centred at (960, 520) of the
  1080-line grid (`boot.h` `BOOT_CX`, `BOOT_CY`; `shell/design/measure/boot-1920.txt`: the box
  551.08 x 360 at 684.46, 340), scaled by `yres / 1080` and moved right by the launcher's
  `grid_ox()` on a wider screen, the rest deep-trench rgb(2, 10, 16). No SVG rasteriser: the
  header's own sampler, compiled from the tree's `shell/launcher` (libm only).
- **The node**: `/dev/fb0`, simpledrm's fbdev, written with `write(2)`. A DRM dumb buffer would not
  outlive the program: at its file's close `drm_fb_release` takes the program's framebuffer off
  the plane and the last close restores the fbdev's own buffer (`drm_framebuffer.c:790`,
  `drm_file.c:406`). The fbdev buffer is the kernel's: the write marks the damage, the last close
  flushes it (`fb_chrdev.c:368-377`, `fb_defio.c:436-446`), and the picture stays until amdgpu's
  probe removes simpledrm.
- **No console text on it**: first `KDSETMODE KD_GRAPHICS` on tty1 (`vt_ioctl.c:252-280, 376-381`):
  `do_blank_screen(1)` hides the cursor and sets `console_blanked`, so no tty write updates a
  pixel (`vt.c:284-287`), fbcon goes inactive without touching the buffer (`fbcon.c:2234-2273`,
  its blink work `fb_flashcursor`, `fbcon.c:372-398`, stopped by `fbcon_blank`'s `fbcon_del_cursor_work`, `fbcon.c:2268-2269`), and the kernel's messages skip the console
  (`vt.c:3406`). The mode outlives the program (only `reset_vc` resets it: a VT switch under
  `VT_PROCESS`, SAK, a console's first init). The serial line and `init.log` keep every marker.
  The kernel's own messages before step 1p (simpledrm's probe to `/init`) still show on the
  screen for that time (no `quiet`: it would also cut the serial log).
- **Back to text**: right after step 2w, when an amdgpu card is bound (its probe removed simpledrm,
  its fbdev took fbcon) or the step failed, `boot-picture text` puts tty1 back in `KD_TEXT`
  (`ARIEL-REPORT: picture ok /dev/tty1 in KD_TEXT`): the markers show on amdgpu's console as
  before, until the launcher's first frame. With no amdgpu device and step 2w ok (QEMU) the
  picture stays.
- **Never a reason to stop**: no `/dev/fb0` (no GOP, a format simplefb does not take), a format it
  does not write or a screen narrower than the lockup: `ARIEL-INIT: picture skipped: <why>`;
  else `picture ok <w>x<h> simpledrmdrmfb 32 bpp, the lockup WxH at (x, y), /dev/tty1 in
  KD_GRAPHICS`.
- **The device nodes**: simpledrm is a DRM device with no render node. Its `card` node is gone
  once amdgpu's probe has run (amdgpu may then be `card1`: a minor is freed only when its last
  user lets go, `drm_drv.c:142-160`). Nothing depends on `card0`: the SDK scans `card0..15` /
  `renderD128..` for the amdgpu driver (`sdk/src/device.c:86-99`), `wgp-boot` reads each render
  node's driver link, `display.c` takes the hotplug name from its own file, `gpu-clock-set` and
  the report glob `card*`; `sound-out`'s `card0` is ALSA's. The report now names each card's
  driver (`ARIEL-REPORT: dri /dev/dri/card0 (simple-framebuffer)` in QEMU, the platform
  device's driver name), and `first-boot-check.py`'s board judgement 6 wants a `(amdgpu)` card.

Checks: QEMU judgement 21 ([kernel-image/image-and-boot-test.md](kernel-image/image-and-boot-test.md))
reads QEMU's own screen; `first-boot-check.py` judges the marker (and on the board the `KD_TEXT`
line). Result 2026-12-14, without the board: `build` clean; `test` (`ARIEL_QEMU_TIMEOUT=300`)
210 PASS, 0 failures, judgement 21 exact on OVMF's 1280 x 800 with its three controls failing;
`picture ok` 0.8-1.1 s after `mounts` under TCG. Cost: `rootfs.cpio` 74,781,696 -> 74,806,784
bytes (`boot-picture` 22,536), the kernel EFI 40,199,168 -> 40,223,744, the `.img.xz`
40,034,104 -> 40,057,428. Not on the board: the BC-250's GOP mode and format, simpledrm's removal
by amdgpu, the console given back, the picture's time on screen. For the UI track (`TODO/power.md`, S11, open): on the board the text console shows between
amdgpu's load and the launcher's first frame, and DESIGN.md's orbit (the i starting upside down,
not built yet: `boot.h` step g2) and the first run's welcome (the lockup fading in at y 480) would
start from another picture than this one at rest: the hand-off may show a jump.

## The launcher at power on (image 0.4, queue step 4)

`sdk/PROPOSAL-boot-to-launcher.md` 3A, 4A, 5A (its shutdown part) and 6; its step 3. When the
bring-up ends (SSH is already up), PID 1 starts the launcher and keeps it running:

- **Started**: in its own session (`setsid`), from `/system/ariel`, as
  `./shell/ariel_launcher --seconds 0` (no end), `ARIEL_ROOT=/`, stdin `/dev/null`, no watchdog
  descriptor (close-on-exec). Marker `ARIEL-INIT: launcher started pid N (start K)`; the pid in
  `/run/ariel/launcher.pid`.
- **Its output**: since 2026-12-02 the log pipe read by `ariel-logd`, which writes
  `/run/ariel/launcher.log` (RAM) rotated at 32 MiB to `launcher.log.1` (`board.md`, "The
  launcher log"); each start writes `ARIEL-LAUNCHER: start K [t=...]` into it. Only without the pipe
  (it could not be made at boot): the old file, one per start, the start before kept as
  `launcher.log.1`. Both are copied
  (the last 256 KiB of each) to `ARIEL/launcher.log` on the ESP when PID 1 gives up and at each
  clean shutdown (`ARIEL-INIT: launcher log ok ARIEL/launcher.log (<why>)`). The bring-up leaves
  the ESP's device in `/run/ariel/esp-dev` for this.
- **An end, whatever the cause**: `ARIEL-INIT: launcher ended: exit N|signal S after X s, started
  again in 1 s`, and it is. **Three ends within 60 s**: `ARIEL-INIT: launcher FAIL gave up: 3 ends
  in 60 s (last: ...)`, the logs copied, and nothing more until the next boot: the text screen comes back (the DRM
  master's last close restores fbcon) and SSH stays on. **No monitor** (exit 20) is not counted: started again
  every 3 s for ever, `launcher waits: ...` logged once (0.1.0 gives up).
- **The shutdown** (`reboot` / `poweroff`): the launcher first, `SIGTERM` (it ends its title and
  exits), `SIGKILL` to its session after 5 s (`launcher stopped: exit 0 after SIGTERM, X s` or
  `launcher FAIL stopped by SIGKILL: ...`); then dropbear, the unmounts, now a marker of their own
  (`unmount ok`, or `unmount FAIL <mount point> (<error>)`; "not mounted" is not a failure), the
  launcher's log to the ESP, `reboot(2)`. The console's storage is written back first (`syncfs`), and
  again when it stays mounted because a file is open there. The titles' disk images go next (`storage/disk-images.md`,
  at most 30 s, a marker only when there was one), since each keeps its file's file system busy. The drives and the SSD are unmounted in child processes,
  at most 30 s together, the watchdog fed; when one was left, `reboot(2)` has 20 s, then sysrq `b`
  (`init/in_time.h`, `init/in_time_test.c`, `image/stuck-drive-test.sh`; `shell/docs/slow-drives.md`).
- **The safe mode**: a file `ARIEL/no-launcher` on the ESP. The bring-up reads it with the ESP,
  the screen says so before `ready`, and PID 1 starts nothing (`ARIEL-INIT: launcher skipped:
  ARIEL/no-launcher`): the text screen and SSH only, as before this step, no GPU state touched.
  For board work with nobody at the screen.
- **The test hook**: a file `ARIEL/launcher-test` on the ESP starts
  `/usr/lib/arielos/launcher-stand-in` in the launcher's place, same folder, arguments and log
  (it logs its start, waits, and logs `TERM` before exiting 0). Only for the offline test.

QEMU judgement 13 (`image/qemu-test.sh`): boot 1's real launcher (no DRM device in QEMU) exits 1
three times, then the give-up marker, the give-up's log copy, SSH still on with `launcher.log`
holding starts 1 to 3 and no `launcher.log.1` (size rotation, since 2026-12-02), and after the poweroff `ARIEL/launcher.log` on the ESP
with both starts. Boot 2 with `ARIEL/launcher-test`: the stand-in killed with `SIGKILL` is started
again within 2 s of its end (the guest's own uptimes on the two markers; 1 s set); killed a second
time it is restarted, not given up (the control of the 3-in-60-s rule); `poweroff` stops it with
`SIGTERM` (`exit 0`) before `unmount ok`, and its `TERM` line is in `ARIEL/launcher.log`. Every
poweroff of the test must print `unmount ok`. Control: the RTC boot with `ARIEL/no-launcher`
starts nothing (the skipped marker, no start marker, no launcher log or pid file). The give-up
marker is the one `FAIL` the step judgement (1) leaves out, judged here instead.

Result 2026-11-21, without the board: `build` clean (`init.c` with `-Werror`); `selftest` 0
failures, 0 skipped, `check-image.py` 64 checks (was 62: the stand-in present and executable);
`test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 74 PASS (was 60: 14 new, judgement 13 and an
`unmount ok` per poweroff). Seen: boot 1's three starts 0.6-0.8 s each, the give-up at t = 48.8 s
(4.4 s after `ready`), its log copy 0.2 s later; the stand-in started again 0.98-1.01 s after its
`SIGKILL` (three runs); stopped by `SIGTERM` in 0.0-0.9 s (the stand-in's `sleep 1` ends first).
Two runs before that failed on the test's own waits (`wait_for` counts from the boot's start, and
the give-up's copy marker comes after the give-up marker), fixed in the test; the init was not
changed. Cost: `rootfs.cpio` 36,736,512 -> 36,750,336 bytes; the `.img.xz` 30,227,872 bytes
(SHA-256 of the image 1d4e9bfa...). Not booted on the board.

Not judged offline: the launcher on the screen (QEMU has no GPU), a title running when the
shutdown comes, the `SIGKILL` path. `os/board-plan.sh` item 6 started a second launcher by hand,
which the supervised one (DRM master) would block: rewritten 2026-11-22 to judge the supervised
launcher itself ("The board session" ([board.md](board.md))).

## The power button (image 0.4, queue step 4)

`sdk/PROPOSAL-boot-to-launcher.md` 5A; its step 4. A press of the board's power button turns it
off cleanly, in every state (no rest mode, no hold time):

- **Found**: right after the watchdog, before the bring-up, PID 1 opens every `/dev/input/event*`
  whose name (`EVIOCGNAME`) is `Power Button` and whose key bits (`EVIOCGBIT`) hold `KEY_POWER`:
  the ACPI button driver's input device (Linux `drivers/acpi/button.c`), registered before PID 1
  runs. Up to four are kept (ACPI has a fixed and a control-method button). Marker, a judged step
  of the boot log: `ARIEL-INIT: powerbutton ok Power Button: /dev/input/eventN (<phys>)`, or
  `powerbutton FAIL none: ...` when no such device exists.
- **Read**: PID 1's loop waits in `poll(2)` on a `signalfd` (`SIGCHLD`, `SIGTERM`, `SIGUSR2`) and
  on those devices, with the same timers as before (the watchdog's feed, the launcher's restart).
  A `KEY_POWER` down event prints `ARIEL-INIT: powerbutton pressed: KEY_POWER on
  /dev/input/eventN, power off` and takes the `SIGUSR2` path: the launcher stopped first, then SSH,
  the unmounts, the log, `reboot(2)` power off. A press during the bring-up is kept and acted on
  when it ends, like a signal; a press after a reboot or power off was asked changes nothing. A
  device that fails to read is closed and left out (`powerbutton FAIL <device>: <error>, no longer
  read`).

QEMU judgement 14 (`image/qemu-test.sh`): boot 1 has the `powerbutton ok` step; left 10 s with no
press it stays up with no power-off line (the control); then the monitor's `system_powerdown`: the
press marker before `ArielOS: poweroff`, `unmount ok`, and QEMU exits by itself. Boot 2 still
powers off over SSH (busybox `poweroff`), the other path.

Result 2026-11-22, without the board: `build` clean; `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures,
77 PASS (was 74: the device found, the control, the press before the power-off line); `selftest`
0 failures, 0 skipped (`check-image.py` 64 checks, unchanged); `board-plan-smoke` 0 failures, 16
PASS (the fake board prints the new step). Seen: on QEMU's q35 `system_powerdown` does arrive as
`KEY_POWER`, on `/dev/input/event0` (`LNXPWRBN/button/input0`, the fixed button). Cost:
`rootfs.cpio` 36,750,336 -> 36,754,432 bytes; the `.img.xz` 30,228,832 bytes (SHA-256 of the image
1da5e265...). Not booted on the board.

Not judged offline: which ACPI power button devices the BC-250 has (one, both or none: with none
the boot log's `powerbutton` step fails on the board, and the press does nothing), and a press
while a title runs.

## Logging in (image 0.4)

The author's decision of 2026-11-22 (`docs/DECISIONS.md`): the image as written lets you in
without any preparation, and a key closes that door.

| The boot partition's `ARIEL/authorized_keys` | Who logs in | The screen's line |
|---|---|---|
| absent, or with no key in it | user `ariel`, password `ariel` (SSH and SFTP) | `ssh ariel@<address>   password ariel` |
| one key or more | `ariel@` or `root@` with a key; no password is accepted | `ssh ariel@<address>` |

- **The board, checked 2026-11-28** (`ssh -v`): its pendrive holds a key, so it offers
  `publickey` only (the table's second row); the image's default, with no key, is still the
  user and password of the first row.
- **The account**: `ariel` is a second name of uid 0, with root's home and shell (everything on
  the image runs as root: the launcher needs the display and the mounts). `root` itself has no
  password (`*`), so it never logs in by password.
- **The password is public** (it is in this repository): anyone on the same network can log in as
  uid 0 while no key is there. Fine on a home network; anywhere else, add a key ("Booting the
  board" ([board.md](board.md)), step 3), which turns every password login off (dropbear's `-s`).
- **One place**: `rootfs-overlay/etc/arielos-login`, one line `<user> <password>`. `post-build.sh`
  makes the `passwd` and `shadow` lines from it (SHA-512 crypt, a fixed salt, so the same tree
  gives the same image); the bring-up and `usr/lib/arielos/login-hint` (the screen's line, also
  for a late DHCP lease) read the same file.
- **Markers**: `ARIEL-INIT: ssh ok dropbear on 22, N key(s), password logins off`, or `ssh ok
  dropbear on 22, no key in ARIEL/authorized_keys: the default login ariel (password ariel) is
  on`. A boot with no key was `ssh FAIL` before this; it is `ok` now.

QEMU judgement 15 (`image/qemu-test.sh`): on boot 1 (the test key on the ESP) `ariel@` with the
key is uid 0 with home `/root`, and the default password is refused (the control of "a key turns
it off"). A boot of the image as written, with no key (`nokey`): the ssh step is ok and names the
login, the screen's line gives the password, and that password logs in as uid 0 with
`ARIEL_ROOT=/`. Controls there: a wrong password is refused; `root` with the default password is
refused.

Result 2026-11-22, without the board: `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 83 PASS (was
77); `selftest` 0 failures, 0 skipped, `check-image.py` 66 checks (was 64: the login file and
`login-hint` present); `board-plan-smoke` 0 failures. Cost: `rootfs.cpio` 36,754,432 ->
36,755,968 bytes; the `.img.xz` 30,224,888 bytes (SHA-256 of the image c73b51f1...). Not booted
on the board. SFTP by the password: seen by hand in QEMU on 2026-12-23 (`scp` in and `sftp` out; [board.md](board.md), step 3); no
judgement of `test` covers it (SFTP by key is judgement 12).
`os/board-plan.sh` logs in as `ariel@` by key or by this password since the same day ("The
board session" ([board.md](board.md))).

## Updating the system without writing the pendrive (two systems since 2026-12-26)

Writing the image again erases the data partition (the titles, the saves). A system is one file on
the boot partition, so an update writes a new file there, beside the running one
(`sdk/PROPOSAL-system-update.md`, point 3):

1. `os/build.sh build` leaves `os/out/arielos-<version>.efi` and its `.sha256` beside the image.
2. Send it to the board's `/tmp` (RAM) over SFTP: `scp arielos-<version>.efi ariel@<address>:/tmp/`.
3. Over SSH: `ariel-update --reboot /tmp/arielos-<version>.efi <the SHA-256>`; without the hash it
   reads `<file>.sha256`, if sent too.

From the PC in one command: `ariel sync`, `ariel update` (`tools/README.md`). The CJK fonts, carried by the `.efi`: [boot-fonts.md](boot-fonts.md).

**The boot partition**

| File | What |
|---|---|
| `EFI/BOOT/BOOTX64.EFI` | the boot loader: systemd-boot 256.17 alone (package `ariel-systemd-boot`), patched to refuse every non-volatile EFI variable write and to ignore its own settings in the flash. No update changes it |
| `ARIEL/SYSTEM/<name>.efi` | a system; `<name>` is `<version>-<12 digits of its SHA-256>`. At most two |
| `loader/entries/arielos-<name>.conf` | its entry: `version` is an install number (the last installed starts first, whatever its release), `options ariel.system=<name>` tells the system which one it is |
| `...+<left>-<done>.conf` | the same, on trial: the loader renames it before each start; with 0 left it comes after the others. `<done>` counts every start, given back or not |
| `ARIEL/SYSTEM/<name>.why` | while on trial: how far its last start got, for the previous system to say |
| `loader/loader.conf` | no menu, no keys, no `default` line |

What is particular to this loader is in `usr/lib/arielos/boot-loader` and its package only; the rest is
`system-slots` (shared), `system-boot` and `usr/bin/ariel-update`.

**An update** never touches the running system's file or entry, which must have no counter. In
order, each synced: the other entry removed, its file removed, the new file written, the partition
unmounted and mounted again and the file hashed from the drive, its entry with 3 starts written last. A
power cut anywhere before that last write leaves the running system as the only choice.

**A start on trial** is settled once, by PID 1 (`os/init/init.c`, step 4c; the rules: `init/trial.h`):

| What happens | What it does |
|---|---|
| the first flip of the launcher that runs was delivered (its own pid in `/run/ariel/launcher-shown`, a file removed before each start) and it has run 60 s; or `ARIEL/no-launcher`, at the bring-up's end | good: the counter goes |
| the launcher ends with status 20, "no monitor" (every connector disconnected), 3 times, none of its ends a failure | the try is given back, once; no restart; still on trial, the launcher started again every 3 s: a later row can follow, and a failure then takes the try again |
| it ends with 21, "a screen the launcher cannot use" (the mode is smaller than its picture; the display refuses the picture scaled, and its check takes a part of it unscaled), 3 times in a row | the try is given back, no restart, the launcher off until the next start, SSH on |
| the launcher ends otherwise 3 times (no GPU, no mode, no CRTC, not DRM master, every modeset refused, a crash) | `launcher-ended` recorded, the board restarted, the try used |
| no first frame 60 s after the launcher's start | the same, `launcher-hung` |
| a clean power-off or restart is asked for, and the launcher failed before in this start | `launcher-ended` recorded, the try used, whatever the next launcher has shown |
| a restart (not a power-off) is asked for before the launcher was ever started | `unknown` recorded, the try used: a bring-up that restarts by itself ends after 3 |
| any other clean power-off or restart: the running launcher has shown a frame / has not | good / the try is given back |
| a kernel panic (restart after 10 s, `CONFIG_PANIC_TIMEOUT`), a power cut | the try used |

After the third used try the previous system starts, and writes `/run/ariel/system-returned` at each start: `version=`,
`system=` and `why=` of the one that failed. `why` is its last start's: `launcher-ended`, `launcher-hung`, `no-start` (it
left no word on the boot partition: it never got to its bring-up) or `unknown` (its bring-up ran and nobody saw the end, or
its word had no room). The failed one is not tried again unless it is installed again. With no good system to go back to,
and in a good system, nothing restarts the board: PID 1's give-up as before.

**A power cut while a try is given back or a system is marked good.** The entry is copied to its new name and
synced, then the old one is removed and synced: a FAT rename writes two places in no promised order and could lose
both. A cut leaves the old entry (with nothing, or a text that is not whole and is skipped, under the new name), the new
one, or both:
- a try given back, `+3-1` beside `+2-1`: the loader takes the first and counts it (`+2-2`), its bring-up removes the
  other. If no bring-up is reached again: 5 starts at most, then the previous system;
- marked good, `.conf` beside `+2-1.conf`: the loader takes the counted one first, later the other, the same system. To
  Ariel it is a good one, and the next update removes the second entry.
The loader's own rename at each start is the firmware's and keeps that exposure (`research/system-update-loader.md`, 3).

**A disk of 0.1.0** (`BOOTX64.EFI` is the system itself), also after 0.1.0's own `ariel-update` put this
version there, is moved once this system is good (`ss_move`; never in a shutdown): the copy of the system, the loader's
files, the entry and `BOOTX64.NEW` are written, synced and read back; then `BOOTX64.NEW` is renamed
onto `BOOTX64.EFI`. A cut before the rename leaves the system in `BOOTX64.EFI`, which starts and begins
again. The rename rewrites one 32-byte directory entry in place (`vfat_rename()`,
`fs/fat/namei_vfat.c:961-980`), so the name is never absent; a cut right after it can leave the
old file's clusters taken by no file (space only).

**Marked good although broken.** The test is one frame, then 60 s or a clean shutdown. So a system passes with:
- anything but the launcher's start broken: pads, sound, network, drives, titles, the next update;
- a wrong or black picture (a flip was delivered, nobody looks at it), or a launcher that froze after its first frame;
- a launcher that fails once or twice in a start and then runs 60 s, or that fails later than that;
- a shutdown asked seconds after the first frame; with `ARIEL/no-launcher`, any launcher at all.

**What needs the user:**
- **A bring-up that hangs** (PID 1 feeds the watchdog meanwhile), a kernel that hangs before it, a file the firmware does
  not load: three power cycles, one a try. Three power cuts in the first minute use up a working system's tries, too.
- **No monitor**: one connected or switched on, no restart. **A screen the launcher cannot use**: another one and a restart.
  A new system that is wrong about either (then a power cut costs no try), whose black screen is always powered off cleanly
  within the 60 s, or that powers itself off in its bring-up, stays on trial for ever. A panic behind a late monitor costs none.

What it does not cover:
- **A boot partition the new system cannot write at all** (not only full): nothing is recorded or marked, so the
  three tries end and the reason said is `no-start`.
- **The first update from 0.1.0 has no way back until the move**: `BOOTX64.EFI` is the new system alone.
  **A 0.1.0 system file installed on the new layout always reverts** at the fourth start: it cannot mark itself good.
- **The firmware must let the loader rename a file**, or the counter never goes down. The board's does (2026-12-28, `research/system-update-loader.md`).
- **The hash proves the transfer, not the origin** (no signature: the proposal's 2B).

Tests: selftest check 17 (`image/update-test.sh`: a folder as the boot partition, a cut before, inside and after every
write but those of a `failed` after an `again` (reasoned through in the review only), the refusals, each rule taken out and seen), 28 (`init/trial_test.c`) and `os/build.sh test-update OLD.img.xz`
(`image/update-boot-test.sh`: QEMU, from the published 0.1.0).

Result 2026-12-27, in QEMU only. At 70b9014: check 17, 108 passed; 28, 0 bad; in QEMU (no KVM)
`test-update`, all 15 cases in one run, 71 passed, 0 failed, 37 min (limit 900 s a start: a loaded PC took 374 s
to `ready` before; [the test](kernel-image/image-and-boot-test.md), "The update test"): every case back to the system it names, with its `why`; a panicking system with two entries gave
way after 5 starts, and with a start's number used twice never (the control). The stand-in plays the launcher but in
case 15: the real one's statuses for a screen are not seen there. The panic's 10 s were not measured. On the board: the proposal's step 6.

The swap of one file that this replaced, on the board: [board.md](board.md), its last section.
