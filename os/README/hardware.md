# ArielOS image: Hardware stages: GPU clock, gamepad, audio, watchdog
Part of [the ArielOS image document](../README.md): What the image sets for the board's hardware: the GPU clock, the gamepad's kernel settings, audio through the screen, the hardware watchdog.

## The GPU clock (image 0.4)

`sdk/PROPOSAL-gpu-clock.md`, approved 2026-11-13 (1A, 2A, 3A). Bazzite's clock comes from
`oberon-governor`; the image has no daemon. Its init writes **one fixed state, once, at boot**:
1000 MHz at the board's own 1000 mV (the governor's point 0), before anything can use the GPU.

- No `amdgpu.ppfeaturemask` on the command line (`kernel/arielos.fragment`, `CONFIG_CMDLINE`):
  the kernel's default `0xfff7bfff`, overdrive bit `0x4000` off, as on Bazzite
  (`sdk/PROPOSAL-gpu-clock.md`, amendment 1, approved 2026-11-13). The file needs no bit on this
  chip: `cyan_skillfish_ppt.c` sets `smu->is_apu`, and `pp_od_clk_voltage`'s check is
  `od_enabled || is_apu` (v6.18.62 and v7.2.11 alike; the `ogc` kernel has no `amd/pm` patches:
  `research/bc250-power-management.md`, "The `ogc` kernel and `pp_od_clk_voltage`"). The bit
  would only taint the kernel ("Overdrive is enabled"). The init reports the mask
  (`ARIEL-REPORT: ppfeaturemask`); `first-boot-check.py` check 8 and the QEMU test judge it
  `0xfff7bfff` with no "Overdrive is enabled" line (control: the bit's mask and line added to the
  log fail). From 0.4-dev until amendment 1 the image set `0xfff7ffff` (the proposal's first
  reading). On the image's own kernel the file without the bit is not yet seen: the next board
  boot's report (`pp_od_clk_voltage` line, mask `0xfff7bfff`).
- The init's step 3b runs `usr/lib/arielos/gpu-clock-set`: it finds the AMD display device
  (vendor `0x1002`, class `0x03xxxx`) and its DRM card bound to `amdgpu`, waits up to 10 s for
  `pp_od_clk_voltage`, reads the pair from `usr/lib/arielos/gpu-clock` (`1000 1000`), and
  **refuses** before writing anything: a pair that is not two integers, a voltage other than
  1000 mV, a clock above 1000 MHz (a boot is unattended: the author's ceiling,
  `docs/DECISIONS.md` 2026-11-06), a clock or voltage outside the `OD_RANGE` the kernel prints in
  the same file. Then `vc 0 1000 1000` and `c`, once each; after a failed `vc` no `c`, never a
  second value, never `r`. It reads `OD_VDDC` back (the SMU's voltage reading); `OD_SCLK` is
  reported as the non-clock field it is.
- The same script sets a test run's clock points (plan `perf-clksensor`, the power track's S3):
  `ARIEL_GPU_CEIL` raises its ceiling for that run only, never above 2000 MHz (`docs/DECISIONS.md`
  2026-11-26), the voltage still 1000 mV; the boot never sets it, so the boot's ceiling stays 1000.
- Markers: `ARIEL-INIT: gpuclock ok card0: vc 0 1000 1000 ok, c ok; read back OD_VDDC N mV, ...`
  on the board; `ARIEL-INIT: gpuclock skipped: no amdgpu` with no AMD device (QEMU);
  `gpuclock FAIL <why>` otherwise, the firmware's own state left. Then one
  `ARIEL-REPORT: pp_od_clk_voltage ...` line with the file's whole text.
- Offline checks: selftest check 13 (`image/gpu-clock-test.sh`, under the image's own busybox)
  on fake `/sys` trees: the built-in pair writes `vc` then `c`; QEMU's tree is skipped; amdgpu
  without the file fails; controls, each refused with the file unchanged: 1050 mV, 2000 MHz,
  900 MHz (below `OD_RANGE`), two malformed pairs, no pair file, and a file the kernel refuses to
  write (no `c` after the failed `vc`). Not judged offline: the read-back's parsing (the fake
  file holds the last write, not the kernel's text) and anything the SMU does; those are the
  board's (`research/bc250-gpu-clock-plan.md`, A5: the calibration kernel within 1 % of
  R = 18181.4 us, its R / 2 control).
- **The clock the user chooses for titles** (`sdk/PROPOSAL-manual-gpu-clock.md`, approved
  2026-12-15; `system/libs/gpu_clock.h`): the launcher (uid 0) writes through the same script,
  with `ARIEL_GPU_CEIL=2000` and the pair in `/run/ariel/gpu-clock-pair`: 1000 MHz at its own
  start, the choice in `/system_data/priv/arielos/gpu-clock` (`fixed <MHz>`, one of 1000 1250
  1500 1750 2000; missing or other text = 1000) just before a title starts, 1000 when the title
  is reaped or did not start. A watcher thread reads the AMD card's hwmon `temp1_input` once a
  second while the clock is above 1000 or limited; at the user's limit (`/system_data/priv/arielos/gpu-clock-limit`,
  `limit <C>`, C 65..100; missing or other text = 85, read each second) or above it writes 1000 and creates `/run/ariel/gpu-clock-hot`
  (kept by a restarted launcher); once it reads 10 C below the limit (75 C by default) five
  seconds in a row the limit ends, the file goes and a running title's chosen clock is written
  again (since 2026-12-18; before, 1000 until the next boot). Test only:
  `/run/ariel/gpu-clock-hot-test-c` (a C below the user's limit) lowers the threshold and the recovery point with it (at 10 or below the limit never ends before a
  reboot). A failed write of 1000 while hot is tried again each second. `ARIEL_GPU_CLOCK=off`, or no
  script (a host build), leaves the clock alone. Log lines `[clock] ...`, each with the script's
  answer. Offline: `make -C system check-gpu-clock` (the real script on a fake `/sys`, 16
  controls) and `shell/title_test` (the reap's hook, its control).

## The board's gamepad (image 0.4)

The first boot with the launcher at power on (2026-11-22) had no pad: the board's Machenike G5
Pro was there as a plain HID gamepad (`2345:e02e` under `hid-generic`), which the SDK refuses
(it reads pads under `xpad`, `sdk/src/pad.c`). On Bazzite the same dongle ends in its Xbox mode
(`2345:e02f`, `xpad`) because of a local udev rule and two settings of its kernel command line
(`docs/BOARD-FACTS/input-and-display.md`, "Input devices", with what was measured on the image that day).

The image now carries the two settings in its own command line (`kernel/arielos.fragment`,
`CONFIG_CMDLINE`, each with its kernel source):

- `usbhid.quirks=0x057e:0x2009:0x4`: `usbhid` refuses the dongle's fake Switch Pro mode, which
  the dongle leaves only when no driver holds it (the udev rule's unbind, done by the kernel).
- `usbcore.quirks=...:i` for the dongle's six ids, as Bazzite has it.

Nothing in user space: the kernel's own `xpad` table takes the Xbox mode (no `new_id`, seen on
the image).

- Seen on the running image, 2026-11-22, by hand (the `usbcore` quirk written to
  `/sys/module/usbcore/parameters/quirks`, `usbhid` unbound from the Switch mode by a script):
  after a replug of the dongle the pad came up under `xpad` and the launcher took it.
- **A cold boot with the settings built in, 2026-11-22** (the system updated by `ariel-update`,
  power off and on): the pad worked, the author's word. The kernel log: the dongle's first
  enumeration was at 112.6 s, not at the boot, and directly `2345:e02f` under `xpad` (no
  `057e:2009` line before it). So this boot does not show the dongle present at power on going
  through its modes; whether it was plugged in, or its pad switched on, at that moment is the
  author's to say.
- **The first cold boot, without the settings.** At the cold boot of that morning the kernel's
  first sight of the dongle was already the HID mode, where it stays until it is replugged, and
  why is not known. If the next cold boot shows the same (the kernel log in `ARIEL/boot.log`:
  the `usb ...: New USB device found` lines of `2345` / `057e`), the settings are not enough at
  power on: pull the dongle and plug it back, and the pad comes up.
- A real Nintendo Switch Pro controller has the fake mode's id and is refused with it; the SDK
  has no table for one.
- Not judged offline: QEMU has no such dongle. `check-config.sh` holds the command line as it
  holds every line of the fragment.
- Result 2026-11-22, without a cold boot: `build` clean (the kernel reconfigured by the fragment
  check), `rootfs.cpio` and `bzImage` the same sizes (36,922,880 and 30,536,704 bytes), the
  `.img.xz` 30,317,496 bytes (SHA-256 of the image b309022b...); `selftest` 0 failures, 0
  skipped, `check-config` all 56 settings; `test` (`ARIEL_QEMU_TIMEOUT=300`) 0 failures, 83
  PASS, as before (the boot from a USB disk is not changed by the two settings).

## Audio through the screen (image 0.4, item 5)

The board's one sound device is the GPU's HDA function `01:00.1` `[1002:13ff]` with one codec,
"ATI R6xx HDMI" (vendor `0x1002aa01`), playback on devices 3 and 7 (`docs/BOARD-FACTS/sound-titles-image.md`, "Sound
devices", Bazzite). `x86_64_defconfig` gives the controller (`SND_HDA_INTEL`) but no codec driver:
the third board boot (0.3) logged `snd_hda_intel 0000:01:00.1: Cannot probe codecs, giving up` and
`No soundcards found`. In 6.18.62 the codec is matched by `sound/hda/codecs/hdmi/atihdmi.c`
(`HDA_CODEC_ID(0x1002aa01, "R6xx HDMI")`), built by `SND_HDA_CODEC_HDMI_ATI` under the menu
`SND_HDA_CODEC_HDMI` (`sound/hda/codecs/hdmi/Kconfig`). The fragment sets the menu, the ATI codec and
the generic HDMI code it selects (`=y`, built in like amdgpu), and switches off the menu's other
vendors (simple/VIA, Intel, Nvidia, Nvidia MCP, Tegra), each `default y` and visible under `EXPERT`.
`SND_HDA_CODEC_HDMI_GENERIC` selects `SND_DYNAMIC_MINORS`: the `/dev/snd` minors come from the
kernel, and devtmpfs makes the nodes with them (no udev needed).

- The init's report gains `ARIEL-REPORT: snd <the playback nodes /dev/snd/pcmC*p, or none>`.
- `first-boot-check.py` judgement 10, board only: the report lists `/dev/snd/pcmC0D3p` (Bazzite's
  "HDMI 0", the device the image's `titles.conf` names with `audio = 0,3`) and the kernel log has no
  `Cannot probe codecs`. The 0.3 board log fails it (`snd: not reported`, the codec line present),
  as it fails 8 and 9.
- The QEMU test (judgement 5's controls): QEMU's log fails it for the board (no sound device, now 5
  board judgements fail there, not 4); QEMU's log with the board's two playback nodes put into the
  report passes it; the same log with the 0.3 codec failure added to the kernel log fails it again.
- The fragment check holds the eight lines in the final `.config`.
- Result 2026-11-13: the tree reconfigured itself ("the tree does not match the fragment"),
  `check-config` 48 of 48 settings, no compiler warning; the image `.img.xz` 22,795,304 bytes.
  Selftest 0 failures, 0 skipped; `os/build.sh test` 0 failures (QEMU reports `snd none`), after one
  fix of the test's own control: it first added a second `snd` line, and the checker reads the first
  (QEMU's `none`); the control now replaces that line. Image 0.4-dev rebuilt, not written, not booted.
- Not judged offline: the codec probing on the board, the card and device numbers there (card 0
  assumed, as on Bazzite, where it is the only card), and sound reaching the monitor. That is the
  next board boot (first-boot-check judgement 10), then the launcher's run with the author.
  Seen on the board 2026-11-24: card 0, both nodes, the codec probed; but silent (next section).

### The sound output switch (image 0.4, 2026-11-24)

The board booted 0.4-dev with the card and the launcher's port running, and nothing was heard:
both "IEC958 Playback Switch" read 0, so the converter's digital output (`AC_DIG1_ENABLE`) was
off. The kernel starts that switch at the hardware's value and a PCM open does not change it;
on Bazzite PipeWire writes it (`docs/BOARD-FACTS/sound-titles-image.md`, "Silent on ArielOS").
As on the PS5, the system owns the output: the title only opens its port (the PS5's system
"owns the device", `docs/PS5-ALIGNMENT.md`, the "One audio port per process" row, Kyty, level 3).
At step 3c the card's controls exist when its nodes do: the codec's controls are made before
`snd_card_register()` creates `/dev/snd/controlC0` (the `snd` report line before it lists them);
the boot's judgement 12 is the check.

- `os/init/sound-out.c`, built by the package `ariel-init` and installed as
  `/usr/lib/arielos/sound-out`: every "IEC958 Playback Switch" (iface MIXER) of every card in
  `/dev/snd` written on through the control interface (`include/uapi/sound/asound.h`:
  `ELEM_LIST`, `ELEM_INFO` (a boolean expected), `ELEM_WRITE`, then `ELEM_READ` back). No
  `alsa-utils`: one ioctl sequence, no library.
- The bring-up's step 3c, after the GPU clock and before the launcher: `ARIEL-INIT: sound ok on:
  card0 IEC958 Playback Switch 0,1` (exit 0), `sound skipped: no sound card` (QEMU) or `no IEC958
  Playback Switch` (exit 2), `sound FAIL <card>: <why>` (exit 1; fails first-boot-check
  judgement 1 too).
- `first-boot-check.py` judgement 12: on the board `sound ok` with `card0 ... Switch 0` (the
  monitor's output, `pcmC0D3p`); on QEMU `sound skipped: no sound card`. `os/build.sh test`
  gains `boot1`'s skipped line and two controls (the board's line passes, a `sound FAIL` fails
  12 and 1); the board's judgements on QEMU's log now fail 7, not 6.
- `os/build.sh selftest` check 18 (`os/image/sound-out-test.c`): the program on fake control
  devices shaped like the board's card 0 (two switches at 0 among the codec's other controls, the
  same name on another interface, a longer name): both on, exactly 2 writes, nothing else
  written; controls: a write the device does not take (the read-back fails it), no card, no
  switch, a switch that is not a boolean, a DEVDIR that is not a folder.
- Result 2026-11-24: selftest check 18 7 of 7 (5 controls; the 7th, an unreadable folder, after the review); `board-plan-smoke.sh` 0 failures;
  judgement 12 both ways on synthetic logs. On the board (0.4-dev, by hand from `/tmp`, the
  launcher's port running): `on: card0 IEC958 Playback Switch 0,1`, exit 0, converter 0x02
  `Digital: Enabled`, no kernel line. **The image is not rebuilt** (the author, 2026-11-24): the
  stage runs from the next build; heard sound is judged then, with the author.
- On the board, from the image built from the 2026-11-24 commit (the title D track's build, which carries the
  stage; 2026-11-24, two boots): `ARIEL-INIT: sound ok on: card0 IEC958 Playback Switch 0,1`
  at t=9.67 s and 9.25 s (the codec's controls already there), `first-boot-check.py --target
  board` 0 failures with judgement 12 PASS, converter 0x02 `Digital: Enabled`, 0x04 not (no
  stream, as above). **Heard by the author**: a title's sound through the monitor (DP),
  "perfect". The kernel log carries no snd/hda line beyond the probe's and
  `IRQ timing workaround is activated for card #0` (seen once per boot when a stream starts).

## The hardware watchdog (image 0.4)

`sdk/PROPOSAL-watchdog.md`, approved 2026-11-13 (1A, 2A, 3A and the test hook). A hang that stops
the whole image (a panic, every CPU or the bus locked, user space starved) must reset the board by
itself; the firmware's boot order then brings up Bazzite (the image is picked by hand). Since
2026-11-28 the pendrive is first in that order (set in the BIOS by the author): a reset boots
ArielOS again.

- The fragment: `SP5100_TCO=y` (the FCH's TCO timer; the board's SMBus `1022:780b` rev `0x16`
  gives the driver its `sb800` layout), `WATCHDOG_NOWAYOUT=y`, `WATCHDOG_SYSFS=y`, and
  `I6300ESB_WDT=y`, QEMU's watchdog for the offline test (it binds only to `8086:25ab`).
- Since 2026-11-19 (`sdk/PROPOSAL-boot-to-launcher.md` point 6, the watchdog proposal's
  amendment 1): PID 1 (`os/init/init.c`) opens the lowest `/dev/watchdogN` right after its mounts,
  before the bring-up, on a close-on-exec descriptor (no child, so no SSH session, ever holds it),
  and never closes it; it feeds every 20 s from its own loop, the bring-up's steps included (the
  disk wait and the first-boot grow are now covered too). Until then the sh init opened it at its
  step 3a, just before the GPU clock stage, on fd 3, and fed after each later stage. With
  `nowayout` nothing can stop it but a clean `reboot` / `poweroff` (the driver's reboot
  notifier). The timeout is the driver's default: `sp5100_tco` 60 s; QEMU's `i6300esb` 30 s (it
  fired 30 s after the feeding stopped, 2026-11-13; the driver writes two stage timers, the
  model's sum not read).
- Markers: `ARIEL-INIT: watchdog ok <identity>, timeout N s, nowayout 1, bootstatus B
  (/dev/watchdog0)`; `watchdog skipped: none` without a device (the boot goes on);
  `watchdog FAIL open ...`. `bootstatus` 32 (`WDIOF_CARDRESET`) means the timer fired before
  this boot.
- The test hook: a file `ARIEL/watchdog-test` on the ESP. The bring-up reads it with the ESP
  (step 2), says so at its step 3a and leaves `/run/ariel/watchdog-test`; when the bring-up ends
  (after `ready`) PID 1 says `watchdog test: feeding stopped, ...` and stops feeding: the machine must
  reset within the timeout. Only a reset can follow, the safe direction; delete the file after
  the test.
- `first-boot-check.py` judgement 11: `watchdog ok` with the target's identity (`SP5100 TCO
  timer` on the board, `i6300ESB timer` on QEMU), `nowayout 1`, and no test-hook line.
- Result 2026-11-13: the tree reconfigured itself, `check-config` 53 of 53 settings; the image
  `.img.xz` 22,813,156 bytes; selftest 0 failures, 0 skipped; `os/build.sh test` 0 failures
  (judgement 8 above), run twice. Image 0.4-dev rebuilt, not written, not booted.
- Not covered: the kernel's own boot (amdgpu's probe included); until 2026-11-19 also the init's
  disk stage (the first boot's grow has no time bound), covered since PID 1 arms the watchdog
  before the bring-up. `PANIC_TIMEOUT` was 0 then; since 0.1.1 it is 10 (`os/kernel/arielos.fragment`),
  so a panic restarts the board after 10 s.
- On Bazzite, read 2026-11-13 (`docs/BOARD-FACTS/sound-titles-image.md`, "The image's hardware"): `sp5100_tco`
  **probes** on this FCH with the `sb800` layout (MMIO `0xfed80b00`, heartbeat 60 s), identity
  `SP5100 TCO timer` (the one judgement 11 expects), `bootstatus` 0; Bazzite's systemd does not
  arm it while running (`RuntimeWatchdogUSec=0`), only during its reboots (10 min), so an image
  reset cannot loop through Bazzite. Not judged yet: the image's own probe (judgement 11 at the
  next board boot), the reset itself and where the firmware boots after it: with the author, the
  hook on the image, then Bazzite's `bootstatus` = 32, and a plain `reboot` from the image as the
  control (`bootstatus` 0).
