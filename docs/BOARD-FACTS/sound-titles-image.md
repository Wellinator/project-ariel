# Board facts: sound devices, the folder of titles, the image's hardware and board boots

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## Sound devices (observed 2026-11-06, over ssh, no screen, no sudo)

Survey for `sdk/PROPOSAL-audio.md` (step 0), kernel 7.2.11-ogc, the gamescope session active.

- **One card**, the GPU's HDA function: `01:00.1` `[1002:13ff]` (subsystem `1002:15de`),
  driver `snd_hda_intel`, card 0 "HD-Audio Generic", one codec "ATI R6xx HDMI" (vendor
  `0x1002aa01`, `snd_hda_codec_atihdmi`). No USB audio, no analog codec.
- **Two playback PCMs**, one per DP / HDMI pin: device 3 "HDMI 0" (pin 0x03, converter 0x02)
  and device 7 "HDMI 1" (pin 0x05, converter 0x04). Nodes `/dev/snd/pcmC0D3p`, `pcmC0D7p`,
  `controlC0`, `hwC0D0`, `seq`, `timer`, `root:audio` 0660 plus a uaccess ACL for the seat user
  (the user is not in `audio`).
- **The monitor takes audio over DP:** `eld#0.0` valid, `monitor_present 1`, "LG ULTRAWIDE",
  connection DisplayPort, speakers FL/FR, one SAD: LPCM, 2 channels, 32000 / 44100 / 48000 Hz,
  16 / 20 / 24 bits. `eld#0.1` (device 7): nothing present.
- **What the hardware refines to** (`aplay --dump-hw-params`; the format request was refused
  before any sample was played):
  - `hw:0,3` (restricted by the ELD, `hdmi_pcm_open()`): access MMAP or RW interleaved,
    S16_LE or S32_LE, **2 channels**, rate **32000-48000**, period 16-524288 frames, 2-32
    periods, buffer 32-1048576 frames.
  - `hw:0,7` (no ELD, so the converter's own range): S16_LE or S32_LE, 2-8 channels,
    32000-192000 Hz, period 4-524288, 2-32 periods.
- **PipeWire owns it in the session.** PipeWire 1.6.10 and WirePlumber run as user units; one
  sink, "HD-Audio Generic Estéreo digital (HDMI) [LG ULTRAWIDE]", volume 0.70. While the sink
  plays, PipeWire holds `pcmC0D3p` RUNNING at S32_LE, 2 channels, 48000 Hz, period 1024,
  buffer 32768 (MMAP). When the sink is idle it closes the node (status `closed`, no holder).
  WirePlumber owns the D-Bus name `org.freedesktop.ReserveDevice1.Audio0`, and `pw-reserve`
  (with `-r`, request release) is installed. The user has no linger.
- **Stopping PipeWire's user units is not clean:** stopped and started again for the
  `hw:0,3` dump, PipeWire came back with the sink and Steam reconnected, but gamescope's PipeWire
  client (and a Chromium input client) did not. The plans take the device with `pw-reserve`
  instead.
- **`pw-reserve -n Audio0 -r` hands the node over cleanly:** WirePlumber released `hw:0,3` on
  the request ("reserve acquired") and took it back when `pw-reserve` ended; its sink came back
  under a new id (54 -> 57), so WirePlumber recreates the device on the way back.
- **The device's clock through the SDK** (`20261106-070930-phase7-audio`, the silent case,
  S16 stereo, period 256, 4 periods): 47999.91 Hz over 9.96 s (-0.0002 %, `hw_ptr` against
  `CLOCK_MONOTONIC`; by `tone.c`'s rule of one period per reading, the reading error over a
  10 s window is up to 2 * 256 / 478080 = 0.11 %, so this short window is not a tight bound), `output`
  returning every 5.330 ms on average (5.333 expected), the largest gap 10.624 ms, 0
  underruns.
- **Over 60 s, heard** (`20261106-072208-phase7-audio`, 5/5, the author listening): 47999.89 Hz
  at 4 periods and 47999.77 Hz at 2 periods (-0.0002 / -0.0005 %; the window's reading error is
  0.018 %, so the ppm offset is not judged), the `output` interval 5.333 ms on average, **0
  underruns at 2 periods (10.7 ms of buffer)**, the largest gap 8.6 ms, on an idle session.
  Left and right reach the monitor's left and right. An underrun's `PREPARE` sets `hw_ptr` back to
  0 (`snd_pcm_lib_ioctl_reset()`, stream stopped): the stall control's window read -50 %.
- **Kernel lines not from audio:** a burst of `Unsupported clock type` (x16), `HDR SB` and
  `[drm] Failed to add display topology, DTM TA is not initialized` came in four of the five
  cases; the same burst is in runs since Phase 0 (`20261104-125203-phase0` on), with no sound.
  It looks like a DP link (re)enable, probably the shared monitor switching input; not checked.
- **The `kms` mode** (`20261106-080348-phase7-kms`, the graphical session stopped by
  `systemctl isolate multi-user.target`): PipeWire, pipewire-pulse and WirePlumber **still run**
  (the same pids as before the stop) and nothing holds `hw:0,3`; `pw-reserve` still works there
  (the user's D-Bus is up). **The DP audio plays after the launcher's own modeset** (the author
  heard every beep, before and after two titles' modesets), so gamescope is not needed for it.
  The launcher's port: 3 opens, 0 underruns over 40 s of menu with ~30 moves and two titles.
- **The display lines, more data:** the author switches the one monitor's input by hand between
  cases. In the `kms` mode the `Unsupported clock type` / `HDR SB` bursts did not come, even with
  the input switched; one `DTM TA is not initialized` line came per title launch (two per case,
  two launches each), so it goes with a stream enabled by a modeset. The bursts in the session's
  runs are then probably gamescope's own modeset answering the hotplug (`HDR SB` is an HDR
  infoframe); a correlation, not checked.
- **Silent on ArielOS: the digital output was off** (2026-11-24, ArielOS 0.4-dev, kernel
  6.18.62, over SSH, no screen; the author: titles heard on Bazzite, nothing on ArielOS). The
  card, codec and nodes as on Bazzite (card 0, "ATI R6xx HDMI", `pcmC0D3p`, `pcmC0D7p`),
  `snd_hda_intel` bound to amdgpu's audio component, `eld#0.0` "LG ULTRAWIDE" present; the
  launcher's port open on 0,3 (`[audio] port open`), `pcm3p` RUNNING with `hw_ptr` moving. But
  both "IEC958 Playback Switch" (index 0 and 1) read 0 and `codec#0` showed converter 0x02
  `Digital:` with no `Enabled` (`AC_DIG1_ENABLE`, `sound/hda/common/proc.c`). In Linux 6.18 the
  switch starts at the hardware's value (`snd_hda_create_dig_out_ctls()`), a PCM open only writes
  it back (`snd_hda_spdif_ctls_assign()`), and only a control write sets it
  (`sound/hda/common/codec.c`); on Bazzite PipeWire's ALSA profile writes it. Written on through
  `SNDRV_CTL_IOCTL_ELEM_WRITE` while the port ran: 0x02 `Digital: Enabled`, no kernel line. Then
  `os/init/sound-out.c` itself: `on: card0 IEC958 Playback Switch 0,1`, exit 0; converter 0x04
  stays without `Enabled` until its PCM opens (no stream: the kernel keeps the value for the
  open, `codec.c` `nid != -1`). The image's sound stage (`os/README/hardware.md`, "The sound
  output switch"), on the image built from the 2026-11-24 commit: `sound ok` at boot, judgement 12 PASS, and
  the author heard a title through the monitor (DP), "perfect" (2026-11-24).

## The folder of titles (set up 2026-11-09)

`~/ariel-lab/games/<folder>/`, one folder per title, each the title's `app0` root (`eboot.bin`,
`sce_sys/`, `sce_module/`, data), copied once from the PC (`scp -r`; 12 GB in about 2 minutes
over the LAN, 66 files and the same byte count on both sides). Titles A and B were moved there;
`~/ariel-lab/private/gameA/title` and `.../gameB/title` are links to them, so the plans' paths
did not change. 138 GB were free on the NVMe before the third title. The launcher lists the
folder (`shell/README.md`, "The library").

Moved to the PS5's layout on 2026-11-10 (`sdk/PROPOSAL-storage-layout.md`,
`tools/remote/storage-move.sh --apply`, run by the author, no sudo): titles now sit at
`~/ariel-lab/root/user/app/<title id>/`, with `games/<folder>` and `private/<x>/title` left as
links. `/data` is `root/data/` (one mount, shared), `/temp0` and `/download0` are
`root/user/temp/<id>` and `root/user/download/<id>`, saves are
`root/user/home/<%08x>/savedata_prospero/<id>/<name>/`. Run `20261110-123906-system` showed
every `[file]` mount under the new root. Title B mounted its existing save, title H found
the old `/data` (now under `root/data/`), and titles A and C behaved as in
`20261109-215729-system`. `20261110-124126-phase7` (library-dump) listed the same 4 titles
from `root/user/app`.

Runs under sudo had their own tree until 2026-11-10: sudo sets `$HOME` to root's (`/root` is
a link to `/var/roothome` on the board), so the launcher rounds `20261110-131859` and
`-134706-phase7-kms` showed `/data -> /root/ariel-lab/root/data` while headless runs showed the
author's home, and title A made a new empty save-data memory slot there. The 2026-11-08 screen
runs left A's slot in root's old layout (`/root/.local/share/ariel/<id>/savedata-memory/`),
which `storage-move.sh` (no sudo) did not see. The root now follows SUDO_UID
(`kernel_file.c`); `tools/remote/sudo-tree-move.sh` merged the two trees once (the author, sudo,
2026-11-10: 8 moves, 4 kept beside, nothing deleted). Title A's progress was a regular save,
`savedata1` with `restorePoints1`, last written 2026-11-09, found only in root's old tree.

## Title A's start on ArielOS (2026-11-24, the image built from the 2026-11-24 commit, from the launcher)

Three runs, the title's files in the page cache each time (`/proc/<pid>/io` `read_bytes` 0: no
disk read), sampled once a second (`rchar`, `syscr`, `utime`+`stime`) beside the run's own
summary (`[run]` lines at its end):

| | before the 2026-11-24 commit (2 runs: 229 s, 438 s) | after the 2026-11-24 commit (hot swap, 125 s) |
|---|---|---|
| Flips in each of the first 5 s windows | `1 0 0 155` / `1 0 19 227` | `228 299 269 177` |
| Most non-black pixels of 4096, per 5 s | `- - - 0 0 0 0 0 223` / `- - 0 217 3328` | `216 3328 3328` |
| The title's first 1.8 GB read (`rchar`) | by 18 s | by 2 s |
| `sceKernelGetModuleInfoForUnwind` | 27,951 / 28,261 calls, 551-555 us each, 15.5 s | out of the top 20 (each below 0.172 s) |
| `sceSysmoduleGetModuleInfoForUnwind` | 26,757 / 27,055 calls, 556-560 us each, 15.0 s | out of the top 20 |

- The two unwind lookups' call count did not grow with the run's length (54,708 in 229 s,
  55,316 in 438 s): they are made while the title starts (IL2CPP throws managed exceptions as
  C++ ones; `system/libs/kernel_unwind.c`). Each walked the module's whole `.eh_frame`; since
  the 2026-11-24 commit the size is walked once per module. The author: "the difference was brutal".
- Before, the first 13 s held one CPU busy with almost no read (the main thread `ariel-run`:
  22.4 s of CPU by 43 s). After, that phase is gone.
- **The ~10 s left after the 2026-11-24 commit is the main menu, not a wait** (closed 2026-11-24). The sampler
  shows about 10 s (3-13 s after the start; 19-29 s before the 2026-11-24 commit) at about 25 % of one CPU, no
  read, about 130 read calls a second with no bytes (not traced: about twice the flip rate). The
  driver's heartbeat (`[agcdriver] buffer #N done`, one line every 64 of the title's buffers; one
  buffer a frame: 7169 buffers, 7168 flips) places it in the log between the title loading
  `scenes_scenes_scenes/menu_title.bundle` and opening `resources.assets` again. Inside it: the
  heartbeat, `PSN.prx`'s `sceNpGetAccountIdA` poll (from one stack address since the run's line
  450, answered SIGNED_OUT as decided, `system/libs/np_manager.c`), 3 to 5 direct-memory maps
  (2 and 16 MiB), one APR resolve and, in the third run, the first read of Cross (record 114,
  just before buffer #128). Its length from the per-5 s flip counts: buffers #128 to #768 in the
  second and third runs (640 buffers over buckets of 227-300 flips: about 10.7 to 12 s), #1600
  to #1920 in the first (buckets of 299 and 185: about 5.3 to 7 s). The author (2026-11-24): the
  title shows its splashes, then the main menu; "New game" lists the saves; then a loading and a
  video (skipped); "at no moment was there a freeze of 10 s or more". The log follows that
  order in all three runs: `menu_title.bundle`, `resources.assets` and the menu's sounds, the
  four `sceSaveDataMount3` (a save list), `savedata1` made again, then `sceAvPlayerStart` /
  `Pause` / `JumpToTime` / `Stop`. That the window is the author's time on the menu, and what ends
  it, is the author's account, not read in the log: in the second run the title read no button
  at all before the save list and the delete (its first pad line, Cross, comes after the delete),
  so what left the menu is not seen there (another input path, an intercept, or the title moving
  on by itself). The `t=` press line (below) is meant to show it in the next run.
- The save: in each run the title mounted `savedata1`, deleted it (`sceSaveDataDelete` answered
  0) and made it again (`mode 0x21`, "made"); by the author's account, the new game chosen on
  that slot.
- Kept for later runs (2026-11-24): the heartbeat line ends with `t=` (CLOCK_MONOTONIC, the clock
  of `/proc/uptime` with no suspend) and the pad logs its first 64 presses with `t=` (no unit
  test: `test_pad`'s device has no buttons; first seen on the board; a title mixing
  `scePadReadState` and `scePadRead` shares one previous state, so a press may log twice or not).
  Full logs of the three runs: `private/work/titleA-loading/`.
- The same counts of `refused` (0), `not supported` (1), `[stop]` (1) and `[unwind]` lines (16)
  in each run; no kernel line beyond the earlier boot's `comp_1.1.0` reset (297 s, before these
  runs).

## The image's hardware (observed 2026-11-10, Phase 6 board survey, over ssh, no screen, no sudo)

One read-only script over one ssh connection, nothing written on the board (local run
`captures/20261110-os-survey/`: the script, its output, the config comparison). For the ArielOS
image (`sdk/PROPOSAL-system-image.md`, "The board survey"):

| Item | Value | Source in the run |
|---|---|---|
| Firmware | **UEFI**, 64-bit: "EFI v2.6 by American Megatrends"; `/sys/firmware/efi/fw_platform_size` = 64 | kernel log, sysfs |
| Secure Boot | **not supported by this firmware**: `mokutil --sb-state` "This system doesn't support Secure Boot", the kernel logs "Secure boot disabled", no `SecureBoot-*` variable in `efivars`. An unsigned EFI stub needs no BIOS change | `mokutil`, kernel log, `efivars` |
| Boot entries | `BootCurrent` 0009 "Fedora" (`\EFI\FEDORA\SHIM.EFI` on the NVMe's ESP), `Timeout` 1 s; 0002 "Bazzite" (`SHIMX64.EFI`); seven "Limine" and one "Fedora" `VenHw` entries left by earlier installs | `efibootmgr` (read only) |
| NIC | **Realtek RTL8168h/8111h**, `10ec:8168` rev 15 (subsystem ASRock `1849:8168`) at `04:00.0`, driver **`r8169`**, "Generic FE-GE Realtek PHY", link 1 Gbps full; the only network interface (`enp4s0`), no Wi-Fi | `lspci -nnk`, `/sys/class/net`, kernel log |
| USB | one xHCI (`1022:7814`, `xhci_hcd`), two EHCI (`1022:7808`) and three OHCI (`1022:7807`, `1022:7809`) controllers; which physical port is on which was not surveyed | `lspci -nnk`, `lsusb` |
| FCH SMBus / watchdog | **`1022:780b` rev `0x16`** at `00:14.0`, driver `piix4_smbus`, modules `i2c_piix4, sp5100_tco`; `sp5100_tco` loaded on Bazzite (0 users). For this ID and revision the 6.18 driver takes its old `sb800` layout (`tco_reg_layout()`). **It probes** (Bazzite, 2026-11-13, `captures/2026-11-13-bazzite-watchdog/`): "Using 0xfed80b00 for watchdog MMIO address" (the ACPI MMIO block `0xfed80000` + `0xb00`), "initialized. heartbeat=60 sec (nowayout=0)"; `watchdog0` identity `SP5100 TCO timer`, state inactive, timeout 60, options `0x8180`, **bootstatus 0** (never fired before that boot). Bazzite's systemd: `RuntimeWatchdogUSec=0` (not armed while running), `RebootWatchdogUSec=10min` (armed during its own reboots). The reset itself not yet seen (`sdk/PROPOSAL-watchdog.md`, with the author) | `lspci -nnk`, `lsmod` (survey 2026-11-10); kernel log, `/sys/class/watchdog`, `systemctl show` (2026-11-13, no sudo) |
| Storage | AHCI SATA (`1022:7801`, `ahci`); NVMe Silicon Motion SM2263 (`126f:2263`, `nvme`) with Bazzite | `lspci -nnk` |
| Audio | the GPU's HD-audio function `1002:13ff` at `01:00.1`, `snd_hda_intel`; Bazzite builds the AMD HDMI/DP codec (`SND_HDA_CODEC_HDMI_ATI=m`) | `lspci -nnk`, the kernel config |
| `amdgpu` firmware | the board's `/usr/lib/firmware/amdgpu/` holds eight `cyan_skillfish2_*` files (`ce`, `me`, `mec`, `mec2`, `pfp`, `rlc`, `sdma`, `sdma1`), the same eight names the image installs. The kernel log of the boot has **no "Direct firmware load ... failed" line and no `gpu_info` request**: the IP discovery path is taken (`amdgpu_device_parse_gpu_info_fw()` returns before the request) | `ls`, kernel log |
| `amdgpu` at boot | VBIOS from VFCT "113-AMDRBN-003", DCN 2.0.1, SMU fw 88.6.0, VRAM 6144M, GTT 4824M; seven `dal_irq_service_*` warnings ("Failed to clear hpd(rx) source=3..12 on init") and two "Fence fallback timer expired on ring sdma0" on Bazzite's 7.2.11; whether 6.18.62 shows the same is for the image's first boot | kernel log |
| Kernel config | `/usr/lib/modules/7.2.11-ogc4.1.fc44.x86_64/config` (no `/boot/config-*` on this ostree system), `PREEMPT_DYNAMIC`, `HZ=1000` | `ls`, the config |
| Kernel log | readable by the login user (group `wheel`) without sudo | `journalctl -k` rc 0 |

The fragment against Bazzite's config (`os/kernel/board-config-diff.sh`, control: an invented
symbol reads `absent`): 26 settings the same, 9 built in where Bazzite has modules, and the
deliberate differences: no `PREEMPT_RT` and no built-in command line on the board, NVMe and
`E1000E` off in the image (as of this survey; the NVMe driver is on since 2026-11-25, `sdk/PROPOSAL-nvme-games.md`).

## The image's first board boot (ArielOS 0.1, 2026-11-10; read back 2026-11-12)

From the 1 TB USB HDD (USB-attached, `USB_UAS=y` in the image), chosen in the firmware's boot
menu. Details and the read-only method: `os/README/board.md`, "The first board boot";
`captures/2026-11-10-os-firstboot/`.

| Item | Value | Source |
|---|---|---|
| The firmware takes the EFI stub | yes: `EFI\BOOT\BOOTX64.EFI` from the USB disk's ESP, the kernel and the init ran | the author, the screen |
| First-boot grow, 256 MiB to 1 TB | done; partition 2 = 1,952,474,510 sectors (999,666,949,120 bytes); `e2fsck -f` + `resize2fs` to the mount: about 31 s (the `sfdisk` before not timed) | `ARIEL/grown`, ext4 superblock times |
| DHCP | no lease within the init's 5 x 2 s on the RTL8168h (the cause not found: router, link and wait not checked) | the author, the screen |
| How far the init got | the `data` stage at 22:43:00Z; no write of the `ssh` stage reached the disk and no `boot.log` was written, although ext4 commits every 5 s and the board ran for minutes: the init stopped before that stage's `mkdir`, or the disk stopped taking writes. Not decided (the kernel log is lost) | the ext4 journal replayed on a copy, the ESP |
| amdgpu, hpd/sdma0 warnings, `int3` Oops | not known: no kernel log of the boot (answered by the second boot, below) | — |
| Why it seemed to stop | likeliest (second boot): each init line cost about 30 s on the serial port, so the `ssh` stage came minutes after `data` and the board was switched off first. Not proven for this boot | the second boot's timings |

## The image's second board boot (ArielOS 0.2, 2026-11-12)

From a 32 GB pendrive (SanDisk Cruzer Blade, USB 2 high speed on the xHCI). The init ran to
`ready`; `ARIEL/boot.log` kept the kernel log (`captures/2026-11-12-os-boot2/`; details in
`os/README/board.md`, "The second board boot").

| Item | Value | Source |
|---|---|---|
| amdgpu on 6.18.62 | `Initialized amdgpu 3.64.0 for 0000:01:00.0 on minor 0`, `/dev/dri/card0`, `mem_info_vram_total` 6442450944 (6144 MiB), no amdgpu firmware missing | boot log, `first-boot-check.py --target board` |
| hpd / sdma0 (against Bazzite 7.2.11's 7 / 2) | 8 `Failed to clear hpd(rx) source=3..6, 9..12 on init`, with 2 kernel `WARNING`s (`dal_irq_service_ack`, `dal_irq_service_set`, under `amdgpu_dm_hpd_init`); 0 `Fence fallback timer expired on ring sdma0` | boot log |
| `int3` Oops (seen only under multi-threaded TCG) | none; `sched_clock: Marking stable` at 6.13 s passed | boot log |
| `MemTotal` | 9,899,664 kB | `ARIEL-REPORT` |
| Serial port | `ttyS0 at I/O 0x3f8 (irq = 4) is a 16550A`; every open-write-close of `/dev/ttyS0` by the init took about 30 s (the tty `closing_wait`, `drivers/tty/tty_port.c`): its output did not drain. Probable, not confirmed; whether anything is wired to it is not known | boot log, marker timings |
| NIC | `eth0` RTL8168h at `04:00.0`, link up 1 Gbps full 3 s after brought up; `rtl_nic/rtl8168h-2.fw` missing (-2), the link works without it. DHCP was asked on `sit0` (the init's bug, fixed in 0.3), so the router's answer on `eth0` is still untested | boot log |
| Grow, 256 MiB to 30 GB on the pendrive | about 8 s (`sfdisk`, `e2fsck -f`, `resize2fs`), the serial wait taken out | marker timings |

## The image's third board boot (ArielOS 0.3, 2026-11-13)

The same pendrive. `first-boot-check.py --target board` over SSH: **0 failures** (details:
`os/README/board.md`, "The third board boot"; `captures/2026-11-13-os-boot3/`).

| Item | Value | Source |
|---|---|---|
| Boot time | `ready` at 13.88 s after the kernel started (the init from 6.69 s); the data partition already grown | markers |
| Network | DHCP on `eth0`: link up at 11.04 s (2.7 s after the interface was brought up), lease at 12.51 s; the router reserves this board's address by its MAC | markers, kernel log, the author |
| amdgpu, hpd, sdma0 | as the second boot: `Initialized amdgpu 3.64.0`, `card0`, 6144 MiB; 8 hpd(rx), 2 WARNINGs, 0 sdma0 fallback | `first-boot-check.py` |
| GPU clock without a governor (idle, 12 min up) | `power_dpm_force_performance_level` `auto`; `pp_dpm_sclk` lists `0: 1000Mhz`, `1: 2Mhz *`, `2: 2000Mhz` (the current level reads 2 MHz, not a real clock); hwmon `freq1_input` 2000000, `power1_average` 55.06 W (Bazzite idles at about 50 W: "GPU clock" above), `in0_input` 899 mV (the governor's range holds 1000 mV), `temp1_input` 46 °C; `gpu_busy_percent` not supported. Neither the middle `pp_dpm_sclk` line nor `freq1_input` is a clock ("GPU clock" above). The image has nothing in the place of Bazzite's `oberon-governor`, so the clock and voltage the GPU would run work at are not known; only a timed calibration kernel tells, with the author at the board. No GPU work on the image until then (`captures/2026-11-13-os-boot3/gpu-clock.txt`) | sysfs, read only |
| Serial port `ttyS0` | `/proc/tty/driver/serial`: `tx:225 rx:0`; IRQ 4: 17 interrupts; the init wrote about 1.2 KB to it: transmission stops after 225 bytes, so every later close waited the tty's 30 s `closing_wait`. Confirmed; the UART's own cause not known | `/proc/tty/driver/serial`, `/proc/interrupts` |

## The board boots ArielOS by itself (since 2026-11-25)

The author, 2026-11-25: the board starts ArielOS automatically; Bazzite is out of the workflow.
A power-on, a `reboot` over SSH and `ariel update --reboot` all come back to ArielOS, so nothing
is planned on Bazzite any more (earlier notes that a reboot "returns to Bazzite" or that the
pendrive is picked from the firmware's menu are superseded: `os/README/boot-system.md`).
Firmware-level changes (the CMOS carve-out, `bc250memcfg`) are made from ArielOS.

## The board's NVMe SSD as ArielOS sees it (2026-11-25, ArielOS 0.4-dev, kernel 6.18.62)

Read over SSH, read only (`lsblk`, `blkid -c /dev/null`, `/proc/mounts`), after `ariel update`
with the image of `sdk/PROPOSAL-nvme-games.md` step 1 (2026-11-25). The boot reported
`ARIEL-REPORT: nvme nvme0n1`; no NVMe device was mounted; `btrfs` is in `/proc/filesystems`.

| Device | Size | File system | Label / partition label | Mounted |
|---|---|---|---|---|
| `nvme0n1p1` | 600 MiB | vfat | PARTLABEL "EFI System Partition" | no |
| `nvme0n1p2` | 2 GiB | ext4 | `bazzite_xboot` | no |
| `nvme0n1p3` | 235.9 GiB | btrfs | `bazzite` | no |
| `sdb1` / `sdb2` (the system pendrive, 29.1 GiB) | 512 MiB / 28.6 GiB | vfat / ext4 | `ARIELBOOT` / `ARIEL-DATA` | `sdb2` at `/mnt/ariel` |
| `sda1` (the author's USB disk, 931.5 GiB) | 931.5 GiB | exfat | `ARIEL_USB` | `/mnt/usb0` |

Bazzite's storage is one btrfs volume (`nvme0n1p3`), which confirms the proposal's 2D
assumption. Its subvolumes, compression and free space are not read yet: they need a read-only
mount (step 3) or the author's look from Bazzite (step 2).

The same day, a read-only mount of `nvme0n1p3` from ArielOS (`ro,rescue=nologreplay`, at a
temporary folder, unmounted after; `/sys/block/nvme0n1/stat` sectors written 0 before and 0
after): the top level holds the subvolumes `root`, `home` and `var` (Fedora's ostree layout:
`root/ostree/deploy/default/deploy/<hash>.0/`, two deployments). Each deployment's `etc/fstab`
mounts `/` from `subvol=root` read only, `/home` from `subvol=home` and `/var` from `subvol=var`,
all with `compress=zstd:1`. One user (uid 1000, gid 1000) with its home in the `home` subvolume
(mode 0700), the home's owner the same uid. Volume features (`/sys/fs/btrfs/<uuid>/features`):
`block_group_tree compress_zstd extended_iref free_space_tree no_holes skinny_metadata`. The mount
showed `space_cache=v2`. Space: 235.9 GiB, 112.5 GiB used, 121.7 GiB free.

Note (2026-11-25, `sdk/PROPOSAL-nvme-games.md` Amendment 2): ArielOS shows this volume's
`home/ariel` at `/mnt/ext1` (the PS5's M.2 path), first planned at `/mnt/ext0`; the reads above are
unchanged.
- **Packages read on the board** (2026-12-29, over ssh, the image `v0.1.1-15-g4095911`, `pkg_outer` of `4839207` run from `/tmp`; no
  capture folder: the commands are `pkg_outer FILE --files` and `--read`). Eleven community packages in the root of a USB 3 hard disk
  (exFAT, mounted read only by the image): all open with the default passcode, in 0.01 to 0.41 s each (nine PS5, 1 MiB to 101 GiB, three
  of them games in clear and six add-ons encrypted; two PS4). Read whole, every block's digest checked, none bad, the package already in memory, **one
  thread**: a PS5 game nearly all Kraken (5.7 GB, 28.7 GB of files) 48.5 s, 591 MB/s of files; one mostly stored (6.9 GB) 18.0 s,
  383 MB/s. The disk itself gives 111 MB/s. The largest one (over 100 GB, 272.6 GB of files, read from the disk with the reader of
  `4325669`): 1582 s, 172 MB/s of files, 277 files, none bad. One run each. Not measured: the mount (this image's kernel has no FUSE), several
  threads, small reads, the SSD.
- **A package installed and mounted on the board** (2026-12-29, over ssh, the package track's test image `v0.1.1-87-g1f78760`, FUSE in the kernel, authorized for this
  test). A 4.8 MB package of `pkg-make`, on console storage (the system's USB drive): installed, mounted by `image-mount`, its six files equal to the
  source by SHA-256, read only, unmounted, deleted; no mount, process or file left. A PS5 game of 6.9 GB mounted from the USB hard disk, not installed: 0.92 s to mount, 1108 files
  seen, read for 62 s through the mount with no error, about 109 MB/s from the disk (6.7 GB since the start, the disk's own rate); the server used 14.7 MB of memory, with no
  capability and its seccomp filter on. **The internal SSD refused the write**: `ext1-write` found a log to replay in Bazzite's volume (its log_root is not 0), as it did on
  2026-12-24 and on 2026-12-28 local time for the deletes asked for on the screen; Bazzite must be started and shut down once.
- **A title started from its installed package** (the same day and image). The internal SSD had been erased at the author's request (one GPT partition, btrfs, label
  `ARIEL-SSD`, `home/ariel`), and `ext1-write` then accepted it. The 6.9 GB game installed from the USB hard disk onto it in 37.5 s (part of it was already in memory), nothing refused; mounted from the
  SSD in 0.16 s; all its files, 6.94 GB, read through the mount with `cat` in 46 s, 150 MB/s, no error (one run; not the SSD's limit). Started by the author from the launcher:
  the package was mounted, the executable and 5 modules loaded from it, the title ran 2.8 s and crashed in its own code (AR-301, `TODO/part3-title-j.md` on `main`), and the package was
  unmounted. The report could be saved. Afterwards the board went back to `v0.1.1-15-g4095911`, which does not list that title. Not measured: small random reads.
- **The Package Installer on the board, by the author with the pad** (2026-12-30, image `v0.1.1-133-gf07427f`, of `track/ui`; the launcher's log kept locally in `captures/`). All
  eight cases passed. A USB hard disk plugged again: one notification, 8 games and 12 packages, right. A PS5 package of 5.7 GB from it onto the internal SSD: 79 s, 72 MB/s, blocks checked.
  Cancelled at 32 %: ended in under 1 s, the SSD's free space as before. The disk pulled while a 108.7 GB one was copied: ended at once, `io 5 read app.pkg` (the kernel told of the
  disconnection 100 ms after the first read error; `a31dc4c` makes it `source-gone`; the pulled drive is tested and approved by the author (told on 2026-12-31), no capture), nothing left. A game played 58 s in the middle of an installation: paused, then went on
  to its end. A PS4 base installs and Play stays dim. **The deletion on a real exFAT drive**: 2.7 GB in 0.39 s, gone after the caches were dropped, the drive read only again, `vol_flags` 0.
  The Home menu in groups over a title, and Close game: right. `[error] the atomic flip: No such file or directory` was written once at each of the two titles' closes; the launcher came back.
