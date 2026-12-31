# TODO: Part I: Phase 6, the mini system image

Part of the TODO index: [`TODO.md`](../TODO.md). Part I, Phase 6: the mini system image (PREEMPT_RT, init, Buildroot, USB stick; track `os`).

- [~] **Phase 6:** mini system (PREEMPT_RT, custom init, Buildroot, USB stick). Track `os` since 2026-11-10
      (`D:\BC-250\Project Ariel-os`; `docs/DECISIONS.md`, 2026-11-10)
  - [~] The image (`sdk/PROPOSAL-system-image.md`, approved 2026-11-10, "prossiga": all recommended options;
        the real-time tuning after Phase 5). Small steps, one per session (the author)
    - [x] Step 1, the builder: `os/docker/Dockerfile` (Buildroot's recipe, base pinned by digest, Buildroot
          2025.02.19 checked by SHA256, its signature checked once), `os/build.ps1` / `os/build.sh`
          `image` / `selftest` / `shell`, volumes `ariel-os-build` / `ariel-os-dl`; selftest 0 failures, the
          wrong-hash control stops the build
    - [x] Step 2, the kernel (2026-11-10): `os/br2-external` (`arielos_defconfig`, glibc, the kernel's own
          headers, hashes forced), Linux 6.18.62 pinned (kernel.org `sha256sums.asc`, signature checked),
          `os/kernel/arielos.fragment` over `x86_64_defconfig`, `check-config.sh` after every kernel
          configure (it caught `HID_PLAYSTATION` dropped for its unmet `LEDS_CLASS_MULTICOLOR`), the
          package `ariel-firmware` (`amdgpu-firmware.sh`: the nine names from the kernel, eight copied from
          linux-firmware 20250211, `gpu_info` allowed absent), `os/build.sh kernel`; selftest with five
          kernel/firmware checks and their controls. Every builder container under a memory limit
          (`ARIEL_OS_MEM`, 8 GiB): without it the WSL2 VM kept 15 GB of file cache
    - [x] Step 3, the first image (2026-11-10): `os/out/arielos-0.1.img` (769 MiB) + `.sha256`, `os/build.sh
          build`. GPT: ESP FAT32 `ARIELBOOT` 512 MiB (`BOOTX64.EFI` = the kernel, 22.7 MB, the 13.9 MiB
          `rootfs.cpio` inside), ext4 `ARIEL-DATA` 256 MiB (4 KiB blocks), grown on the first boot. Ariel's
          init as a busybox script (`BR2_INIT_NONE`), dropbear by key only (`ARIEL/authorized_keys` on the ESP),
          markers `ARIEL-INIT:`. `os/image/check-image.py` (30 checks) and two controls in selftest; caught
          a kernel left without its initramfs (tree configured in step 2) and 1 KiB ext4 blocks. Not booted
    - [ ] Follow-up: the image is not reproducible bit for bit (genimage's random UUIDs, file times)
    - [ ] A live system and an installed one: ArielOS on the SSD, the live disk's games partition, backup
          and restore (`sdk/PROPOSAL-ssd-install.md`, **approved 2026-12-16, every point decided**; moved
          into the first release by the author 2026-12-15, was V2 on 2026-12-11). Layouts: live = ESP
          256 MiB + `ARIEL-DATA` (1/16 of the disk, 256 MiB to 4 GiB) + exFAT `ARIEL-GAMES`; installed =
          ESP 256 MiB + `ARIEL-DATA` (all ext4). The booted disk is the system; the installer lists the
          internal SSD only; a backup holds data only; save sizes the PS5's way. **Paused 2026-12-18 after step 2b and B0** (the author): steps 3-11 resume after the first
          public release (`docs/ROADMAP.md`, "The first public release"); the live disk ships as it is
      - [x] Step 1: tools and facts (2026-12-16, review PASS):
        - [x] the EFI stub read; patch 0006 appends `ariel.bootpart=<ESP GUID>` (QEMU judgement 22 +
              control); the fallback rule stays for a disk with no GPT node
        - [x] `mke2fs`, `mkfs.fat` / `mkfs.vfat`, `mkfs.exfat`, `wipefs` in the image (check-image +
              control 12i; judgement 23 runs them in the guest); `wipefs` was not in the image before
        - [x] busybox `tar` keeps owners, modes, symbolic and hard links, long names (judgement 23);
              exfatprogs has no resize tool: `ARIEL-GAMES` is made once at its final size
        - [x] `nvme-disk.py` layouts ariel / blank / windows / bazzite / bazzite-free, read back by
              `partx` (selftest check 21, two controls)
        - [x] the Windows PC question (the author, 2026-12-16, from a handheld's SD card of the
              same pattern): every partition gets a letter, only the readable one opens, Windows
              asks to format the others; `ARIEL-DATA`'s "format?" is weighed in steps 2 and 11
              (`sdk/PROPOSAL-ssd-install.md`, "On a Windows PC")
        - Found: disks written from one image share partition GUIDs (two live disks both match
          `ariel.bootpart`): settled in step 2
      - [ ] Step 2: the live layout (QEMU): ESP 256 MiB, the size rule, `ARIEL-GAMES` on the first boot.
            Split on 2026-12-16 (too large for one session):
        - [x] 2a (2026-12-16, review PASS on the
              fourth pass): the image (ESP 256 MiB, check-image's two-copies rule + control 12j),
              the first boot's layout (`usr/lib/arielos/live-layout`: `ARIEL-DATA` 1/16, 256 MiB
              to 4 GiB; exFAT `ARIEL-GAMES`, basic data type; `ARIEL/grown` last; resumable;
              partition 3 appended wiped and formatted only while `wipefs` lists nothing, an exFAT
              `ARIEL-GAMES` kept, anything else refused), the system disk's `ARIEL-GAMES` mounted
              at `/mnt/usb7` by `usb-mount`; selftest 13c (42 checks, 14 controls), QEMU 228 PASS
              (judgements 2 and 24). Reviews 1-3 found real defects (a reformat when the marker
              was lost; then any non-exFAT-ARIEL-GAMES content; then blkid's TYPE as the
              emptiness test), each fixed with a test and control.
              Open from the last review (non-blocking): partitions 4 and up are not checked
              against the planned area (real sfdisk should refuse an overlap: not tested; the
              host test's p13 fixture lies inside the planned partition 3, which only the fake
              sfdisk accepts): refuse any partition other than 1-3 before writing, move p13;
              the exact 64 MiB edge (`-ge`) has no case; a power cut inside mkfs.exfat leaves
              partition 3 refused until emptied on a PC (safe, documented, not run in QEMU)
        - [x] 2b (2026-12-18, review PASS): `ariel.bootpart` picks the system disk
              (`find-label --partuuid`, ARIEL-DATA on that disk only with `--disk`), the
              presence rule otherwise, `ARIEL-SYSTEM-DISK` names the rule; the first boot gives
              the disk its own GUIDs (`ll_new_guids`). Selftest 0 failures; QEMU 239 PASS
              (judgements 22 and 25, a control with no `ariel.bootpart` via `-kernel`).
              `os/README/storage/games-and-live-disk.md` "Which disk is the system".
              Open (non-blocking, the review): an ambiguous GUID (two never-booted disks of one
              image) falls back to presence over every Ariel disk, so a third, older pendrive
              could be taken: narrow it to the GUID's own devices; two such disks that enumerate
              one after the other are not seen as ambiguous (the first is taken); the exit-3 path
              (`ariel.bootpart` only on an NVMe disk) has no QEMU case; a power cut inside the
              renewal is reasoned, not cut-tested; the "no GUID filter" control of
              `disk-guard-test.sh` expects empty output (weak). A disk that already has
              `ARIEL/grown` (the board's current pendrive) keeps the image's GUIDs.
              **B0, 2026-12-18** (the author, a new 7.45 GiB pendrive written from the image of
              the 2026-12-18 commit): the first boot laid the disk out and the
              board was used from it; on the author's Windows PC (Disk Management) the ESP
              256 MB and `ARIEL-DATA` 477 MB (1/16 of the disk) had no letter, `ARIEL-GAMES`
              6.74 GB exFAT got one, and Windows offered to format nothing. A title folder the
              PC copied into `ARIEL-GAMES` was listed by the launcher at the next boot
              (`/mnt/usb7`); the title itself stopped on a missing instruction (a title's
              compatibility, not the disk's). With it the SSD's title (`/mnt/ext1`, played at
              60 fps) and every title of a USB hard disk were listed and played: the system
              disk picked by `ariel.bootpart` left the other disks to their own mounts.
              Still open: whether the AMI firmware's own entry booted the pendrive after the
              GUID renewal or the boot menu was used (to ask the author).
      - [ ] Step 3: homebrew, copies and captures on `ARIEL-GAMES` (an amendment to
            `sdk/PROPOSAL-homebrew-install.md` first: not designed); the log caps
      - [ ] Step 4: the data version (`system/libs/data_version.h`, host tests)
      - [ ] Step 5: backup and restore (`ariel-backup`, QEMU)
      - [ ] Step 6: save sizes (`libSceSaveData`: claim first; the limit, NO_SPACE_FS, `required_blocks`)
      - [ ] Step 7: `ssd_state.h` and format as M.2 storage (QEMU)
      - [ ] Step 8: the install (`ariel-install`, QEMU)
      - [ ] Step 9: `ariel-update` on the SSD (QEMU)
      - [ ] Step 10: the board, with the author (B0-B5; the SSD may be erased; the Bazzite boot of
            `PROPOSAL-nvme-games.md` step 3c dropped by the author 2026-12-16)
      - [ ] Step 11: the UI track's screens (the stepper, Repair / Reinstall, the formatting guide, Format
            as M.2 SSD storage, Back Up and Restore, the save list, the notices)
      - [ ] Next version: saves as image files on the games partition (one shared space on a live disk,
            the PS5's own form; the author, 2026-12-16), to be measured before it is proposed; A/B slots
    - [ ] Research (offline, next): how ProsperoOS installs and updates its own system software (the update
          file, Safe Mode's reinstall, the SSD's system reserve), with sources and evidence levels, into
          `docs/PS5-ALIGNMENT.md`; today the project has no source (`sdk/PROPOSAL-system-image.md`, Facts)
    - [ ] Candidate, with the UI's disk management (the author, 2026-11-10): the system makes its own
          partitions on the first boot, as the console's Safe Mode reinstall does; until then the image
          carries both partitions and grows the data one. Proposal first
    - [ ] Candidate: a PUP-like update, one signed system file the system checks and puts in the A/B slot,
          from a USB stick or the network. Proposal first
    - The image stays uncompressed for now (the author, 2026-11-10): 769 MiB, mostly empty; 7z by the author
      gives just under 22 MB
    - [x] Step 4, the QEMU + OVMF test (2026-11-10): `os/build.sh test` (`os/image/qemu-test.sh`), the image
          as a USB disk on xHCI, TCG (no KVM in Docker Desktop). All nine init steps ok, `ready` at 16-19 s
          (timeout 120 s); partition 2 grown to the disk's last usable LBA and the ext4 with it; SSH by the
          test key = 6.18.62; a second boot not grown again, the same host key. Controls: no disk, `MZ`
          zeroed (OVMF refuses), a foreign key. Found: multi-threaded TCG panics the kernel 2 in 14
          (`Oops: int3` at the sched_clock static key), so TCG single-threaded; `build.ps1` reached WSL's
          bash instead of Git Bash (fixed)
    - [ ] Follow-up: watch the board's first boot log for an `int3` Oops at a static key (seen only under
          multi-threaded TCG; not expected on hardware, not proven); `first-boot-check.py` judges any `Oops:`
    - [x] Step 5, the board survey (2026-11-10, `gfx-ok`, read only, one ssh connection; `docs/BOARD-FACTS/sound-titles-image.md`,
          "The image's hardware"): UEFI 2.6 (AMI), no Secure Boot support, NIC Realtek RTL8168h on `r8169`,
          the same eight `cyan_skillfish2_*` files as the image, no `gpu_info` request and no failed firmware
          load. The fragment keeps `R8169` only (`IGB`, `IGC` out, `E1000E` off; author's yes); the build now
          reconfigures a kernel tree that does not match the fragment; `kernel/board-config-diff.sh`
    - [x] Step 6, the boot on the board (done 2026-11-13 with 0.3 from a pendrive: first-boot check 0 failures).
          Ready (2026-11-10): the user's steps in `os/README/board.md`, "Booting the board"; the first-boot check
          `os/image/first-boot-check.py --target board` over SSH (`gfx-ok`), its `--target qemu` run and two
          controls in `os/build.sh test`
      - [x] First try, 0.1 (2026-11-10; read back 2026-11-12, `docs/BOARD-FACTS/sound-titles-image.md`, "The image's first board
            boot"): the firmware took the EFI stub, the grow (1 TB, about 31 s) and `data` ok; no DHCP lease; the
            `ssh` stage's writes never reached the disk and no `boot.log`. The kernel log is lost
      - [x] 0.2 for the next try: `[t=<s>s]` on every marker, `ARIEL/boot.log` saved after `data`, `network`
            and `ssh`, a udhcpc hook that shows a late lease on the screen; `build.sh test` judges the saves
            (control: one removed) and the hook
      - [x] Second try, 0.2 from a pendrive (2026-11-12, `docs/BOARD-FACTS/sound-titles-image.md`, "The image's second board
            boot"): to `ready`, amdgpu up (`card0`, 6144 MiB), 8 hpd(rx) + 2 WARNINGs, 0 sdma0 fallback, no
            `int3`; DHCP asked on `sit0`; each init line cost ~30 s (ttyS0 `closing_wait`, probable)
      - [x] 0.3: `net-pick` (physical Ethernet only; test on a fake sysfs, control: the old rule takes `sit0`);
            the serial write in the background
      - [x] Third try, 0.3 (2026-11-13): `ready` at 13.9 s, the lease on `eth0`, SSH by key; `first-boot-check
            --target board` 0 failures; `ttyS0` sent 225 bytes of ~1.2 KB (17 IRQs): the serial cause confirmed
      - [x] `rtl_nic/rtl8168h-2.fw` in the image (0.4-dev, 2026-11-13): `os/kernel/nic-firmware.sh` finds the
            board chip's firmware in r8169's `rtl_chip_infos[]` and copies it from the pinned linux-firmware
            (controls: invented chip, chip without firmware); `check-image.py` looks for it (control 12d);
            `first-boot-check.py` judgement 3 now also matches r8169's "Unable to load firmware" (the loader's
            line is suppressed by `firmware_request_nowarn()`; control in `build.sh test`). On the board: the
            next boot's judgement 3
    - [ ] **Image 0.4: the launcher can run** (asked by the author 2026-11-13; the order below; the first GPU work
          on the image only with the author at the board: nobody resets it remotely)
      - [ ] The board's gamepad on the image (2026-11-22: the first boot with the launcher had no pad, the
            Machenike's dongle in its plain HID mode `2345:e02e`, refused by the SDK). The image's command
            line now has Bazzite's two settings (`usbhid.quirks` for the fake Switch mode, `usbcore.quirks`;
            `os/README/hardware.md`, "The board's gamepad"; `docs/BOARD-FACTS/input-and-display.md`, "Input devices"). Proven on the
            running image after a replug (pad under `xpad`, taken by the launcher). **Open: a cold boot of
            the rebuilt image** (the pad there with no replug?). If not: find what moves the dongle to the
            HID mode before the kernel, or propose an SDK table for that mode (`hid-generic`)
      - [ ] The GPU clock on the image (open, a proposal first): Bazzite's clock comes from `oberon-governor`
            (`docs/BOARD-FACTS/machine-and-clock.md`, "GPU clock": 1000-2000 MHz at 1000 mV); the image has none, the GPU at
            `auto` with 899 mV read. Read how the governor sets the clock (its source and licence), then the
            options: package it, an Ariel equivalent in the init, or a fixed state; the clock then checked by a
            timed calibration kernel (the method of "GPU clock"), never by a sensor. **Proposed 2026-11-13**
            (`sdk/PROPOSAL-gpu-clock.md`, waiting for the author): the governor (MIT) writes `vc 0 MHz mV` + `c`
            to `pp_od_clk_voltage` (SMU `RequestGfxclk` + `ForceGfxVid`; overdrive bit `0x4000` of
            `ppfeaturemask` needed); recommended: the init writes one fixed state, 1000 MHz at the board's own
            1000 mV, no daemon. The plan (difficulties, unknowns, two tracks: the known clock for image
            0.4 and the PS5-like policy as research): `research/bc250-gpu-clock-plan.md`. **Approved 2026-11-13**
            (1A, 2A, 3A, the board's own 1000 mV within the voltage rule). **A3 done 2026-11-13** (image
            0.4-dev): `amdgpu.ppfeaturemask=0xfff7ffff` on the command line (dropped by amendment 1), the init's step 3b
            (`usr/lib/arielos/gpu-clock-set`: refusals, `vc` + `c` once, `OD_VDDC` read back), selftest
            check 13 with its controls, QEMU "skipped: no amdgpu" (`os/README/hardware.md`, "The GPU clock"). Left:
            the board's proof (plan A5, after the libraries and `alu_test` are in the image). **Plan A1 done
            2026-11-13** (offline): the overdrive bit is not needed on this chip, mainline included
            (`cyan_skillfish_ppt.c` sets `smu->is_apu`, the file's check is `od_enabled || is_apu`); the
            `ogc` kernel has no `amd/pm` patches. Proposal amendment 1 **approved and done 2026-11-13**: the bit dropped,
            the mask reported and judged `0xfff7bfff` (QEMU test + control). **Board read 2026-11-24**
            (image of the 2026-11-24 commit, read only over SSH): `ppfeaturemask` `0xfff7bfff`; `init.log` "gpuclock ok
            card0: vc 0 1000 1000 ok, c ok; read back OD_VDDC 993 mV"; `pp_dpm_sclk` lists 1000 / 2000 MHz,
            level `auto`. The clock itself is still unproven (A5: the timed kernel, author present). **Plan B1
            done 2026-11-13** (offline, `research/bc250-power-management.md`, "The metrics layout"): the
            interface version matches (0x8); `gpu_metrics` stores the mW power in `uint16` fields (wraps above
            65.535 W); the `power1_average` zero fits an `Average` window closed by each fetch (hypothesis);
            board check ready, not run: `tools/smu_metrics_check.py` (read only; selftest 11/11). **Plan B2 done 2026-11-13** (offline): `tools/smu_mailbox_read.py`, the read messages (0x37, 0x0F, 0x38) through amdgpu's debugfs `amdgpu_regs` in the kernel's order, refusals with controls (selftest 27/27); for B3 only, the author present, after A5; not run
      - [ ] A safety net for unattended runs: the FCH's hardware watchdog (`SP5100_TCO`, off in the image;
            `CONFIG_WATCHDOG=y`) fed by the init, so a frozen board reboots, and the firmware's default order
            boots Bazzite. First check on Bazzite (`gfx-ok`) that the board has it (`sp5100_tco` in the kernel log).
            **Proposed 2026-11-13** (`sdk/PROPOSAL-watchdog.md`, waiting for the author): the board's SMBus is
            `1022:780b` rev `0x16`, so the driver takes its old `sb800` layout (whether it probes: a Bazzite
            check); recommended: PID 1 feeds `/dev/watchdog` with `nowayout`, armed before the clock stage,
            60 s, no `panic=`; proof by QEMU's `i6300esb` (a hook that stops feeding must reset) and on the
            board by Bazzite's `bootstatus` after the hook, a plain `reboot` as the control. **Approved and
            done offline 2026-11-13** (image 0.4-dev, `os/README/hardware.md` "The hardware watchdog"): fragment, the
            init's step 3a, first-boot-check judgement 11, QEMU's boots 2 and 3. Bazzite read-only check done
            2026-11-13: it probes (MMIO `0xfed80b00`, 60 s), `bootstatus` 0, systemd does not arm it while
            running. **ArielOS read 2026-11-24** (read only): `init.log` "watchdog ok SP5100 TCO timer,
            timeout 60 s, nowayout 1, bootstatus 0"; `/sys/class/watchdog/watchdog0` state `active`.
            Armed, not yet proven to reboot a frozen board (the 2026-11-23 freeze was ended by the author's
            reset; whether that image had it armed was not read). Left: the hook on the board with the author
      - [ ] The launcher's libraries in the image: `BR2_PACKAGE_LIBDRM` + `BR2_PACKAGE_LIBDRM_AMDGPU` (libdrm
            2.4.124 in Buildroot 2025.02.19) and `BR2_PACKAGE_ZLIB`; glibc 2.41 already covers the launcher's
            `GLIBC_2.38` (2026-11-13: `shell/ariel_launcher` NEEDS `libdrm_amdgpu.so.1`, `libdrm.so.2`,
            `libz.so.1`, `libm`, `libc`). **Done 2026-11-13** (image 0.4-dev): the three in `/usr/lib`,
            checked by `check-image.py` (soname, links, `readelf` SONAME) with its control, selftest 12b
            (`os/README/packages.md`, "The launcher's libraries")
      - [ ] `libariel.a` and the launcher built by the Buildroot toolchain (a br2-external package from the
            tree's `sdk/` and `shell/`, after `git merge main` into `os`), with its files (`font/ui.afn`,
            `ui.atx`, the `.asb` blobs, `titles.conf`) at the PS5 paths of point 5A. **4a done 2026-11-13**
            (`main` merged into `os`): the package `ariel-sdk` builds `libariel.a` from `sdk/` against the
            image's libdrm 2.4.124 (staging only); selftest check 14 links it whole, looks up its 52 libdrm
            names, runs `test_display_flip` under the target's loader, two controls (`os/README/packages.md`, "The SDK
            on the image's toolchain"). **4b done 2026-11-13**: the package `ariel-launcher` builds
            `ariel_launcher`, the Triangle and the Cube (`tests/graphics/tri_kms`, `cube_kms`) and `tests/perf/alu_test` with
            their files under `/system/ariel` (the console's `/system` mount, the name under it Ariel's), the
            image's own `titles.conf`; the atlas `ui.r8` made in the build by `tools/fontc` from Fedora 44's
            Noto Sans RPM (host package `ariel-font`, SHA-256 checked); `check-image.py` (ELF, interpreter,
            `NEEDED` in the image) with control 12c, selftest check 15 (`--dump`, `fontc --check`,
            `alu_test --check-only`, two controls) (`os/README/packages.md`, "The launcher on the image").
            **Synced with `main` 2026-11-18** (its layout: `shell/`, `tests/graphics/`, `tests/perf/`): the
            build mounts those and `system/libs/` (the launcher's headers), installs the HUD's `hud.afn` /
            `hud.r8` (the launcher refuses to start without them), and the image's checks and plan run the
            launcher with `--no-games`
      - The `os` track landed on `main` and closed on 2026-11-19 (the author). Image work continues on
        `main`, without a branch, in the order below, one step at a time: each step built and tested
        with `os/build.sh build`, `selftest`, `test` and `bash os/image/board-plan-smoke.sh`, all at
        0 failures. Goal: the image ready to carry the whole launcher.
      - [x] `ariel-run`'s libraries (`sdk/PROPOSAL-image-libraries.md`, approved 2026-11-19, point 4
            withdrawn: x86 reads the CMOS clock at boot). **Done 2026-11-19**:
            - FFmpeg 8.1.3, the board's version, as the package `ariel-ffmpeg` (signature checked;
              trimmed to the player, LGPL only);
            - Buildroot's OpenSSL 3.5.9 and ca-certificates (120 certificates);
            - checks: check-image 51 checks with control 12e; QEMU judgement 9 (the wall clock 0-2 s
              off, control at 1970);
            - cost: cpio 34.8 MB.

            See `os/README/packages.md`, "`ariel-run`'s libraries".
      - [x] 1. `ariel-run` and `libs/nid_names.tsv` on the image. **Done 2026-11-19** (package
            `ariel-run`, `/system/ariel/system/`; `check-image.py` 53 checks with controls 12f;
            selftest check 16, 7 checks with 3 controls; `test` 35 PASS, `board-plan-smoke` 16 PASS,
            0 failures each; `os/README/packages.md`, "`ariel-run` on the image"). Left for `main`: GCC 14's 4
            `-Wmaybe-uninitialized` warnings in `system/libs/http.c` / `http_xfer.c`. The plan was:
            - a package built by the image's toolchain (from `system/`, its `NEEDED` checked by
              `check-image.py`);
            - a `game =` line in the image's `titles.conf`;
            - a CPU selftest with a fake title folder that is listed, with a control: without the
              `game =` line it is not listed;
            - nothing from `private/` in the builder.
      - [x] 2. The library on the image. **Done 2026-11-19** (offline): the init exports
            `ARIEL_ROOT=/` and starts dropbear with `-e` under `env -i ARIEL_ROOT=/` (dropbear
            clears a session's environment otherwise); `/user/app` and `/data/homebrew` made
            after the data partition is bound (root owns them, the launcher runs as root);
            `os/README/storage/games-and-live-disk.md` "Where your games go"; QEMU judgement 10 (3 checks, control: without
            `ARIEL_ROOT` 0 titles from `/root/ariel-lab/root/user/app`); `test` 38 PASS, 0
            failures. The plan was that the init:
            - exports `ARIEL_ROOT=/` before the launcher (else the launcher falls back to
              `$HOME/ariel-lab/root`);
            - makes `/user/app` writable by the launcher (homebrew links,
              `sdk/PROPOSAL-homebrew-install.md`);
            - makes `/data/homebrew`.

            `os/README/storage.md` gains a section for the user: dumps go in
            `<data partition>/user/app/<titleId>/` (`eboot.bin` + `sce_sys/param.json`).
      - [~] Games from the board's NVMe SSD, read only beside Bazzite (a first-release item, the author
            2026-11-25; `sdk/PROPOSAL-nvme-games.md`, 1A 2D 3A, Amendment 1 E1: copies from ArielOS)
        - [x] Step 1: the NVMe and btrfs drivers and the guards: offline done (2026-11-25, review PASS);
              the board read done 2026-11-25 (nothing mounted, Bazzite one btrfs volume)
        - [x] Step 2 (replaced by E1, 2026-11-25): no folder made from Bazzite; the copy from
              ArielOS (3b) makes `/home/ariel`
        - [x] Step 3: Bazzite's `home/ariel` read only (2026-11-25, review PASS after the
              documents; at `/mnt/ext0` then, `/mnt/ext1` since Amendment 2): `ext1-mount`, QEMU
              judgement 16 on real btrfs, selftest 19. Open: not run on the board's volume yet
        - [x] Step 3b: `ext1-write` and `ariel_copy ... ext1` (commit of 2026-11-25; fixes of 2026-11-25 and 2026-12-01
              after three reviews; review PASS 2026-12-01). Review notes, not blocking:
              no control for the refusals of a missing magic, MIXED_BACKREF missing, the device
              mounted elsewhere, a copy already open, a failed unmount of HOME_MP; balance paused,
              devid 0 and the generations proven on planted inputs only; the stand-ins lack
              block_group_tree (read on the board in 3c); `shell/ariel_copy.c:790` says
              "usb-write end" on an ext1 move's failed end (cosmetic)
        - [x] Amendment 2: the SSD at `/mnt/ext1`, the PS5's M.2 path (2026-11-25, review PASS)
        - [x] Step 3c: on the board with the author: one game copied from USB to the SSD, then one
              Bazzite boot to see it starts normally. **First half done 2026-12-03** (the author's
              authorisation): superblock read first (magic, `log_root` 0, `compat_ro` 0x0b with
              block_group_tree, `incompat` 0x371); `ariel_copy copy ... ext1` made `ariel` (1000:1000)
              and copied 1.1 GB / 22 323 files in 120 s, `end ok`, `ext1-write end` exit 0;
              `/mnt/ext1/<title id>` read only. btrfs's `state E` on the `rescue=` mounts is
              `fs_error = -EROFS` (disk-io.c:3430-3432), not damage. The per-file fsync wrote 13.4 GB
              to the NVMe for it (`sdk/PROPOSAL-title-copy.md` Amendment 1). The Bazzite boot was
              dropped by the author on 2026-12-16 (their files are saved).
        - [x] Step 4: the launcher's SSD roots (2026-11-25, review PASS; `/mnt/ext1` since the 2026-11-25 commit, sm_paths.h:33, :44)
        - [ ] Step 5: USB against SSD load times on the board
        - [ ] Optional: `ariel-update` refuses an nvme* ESP itself (today it trusts `/run/ariel/esp-dev`)
      - [x] 3. Loading games from USB drives (exFAT, FAT32, NTFS) and an SFTP option, for the first
            release (the author, 2026-11-19: `main`'s features; the author writes the file manager).
            The data partition is ext4, which Windows cannot write.
            - A proposal first on `main`'s behaviour: mount points, read only or not, NTFS writes,
              the scan roots in `shell/launcher/register.h`, SFTP on or off.
            - Then its image parts: `EXFAT_FS` and `NTFS3_FS` in the kernel fragment; OpenSSH's
              `sftp-server` at `/usr/libexec/sftp-server` (dropbear already calls it); the init's
              `mdev` hotplug calling what `main` ships.
            - A QEMU test with exFAT and NTFS disks hot-added.

            Material: `sdk/PROPOSAL-title-transfer.md` (the facts and the image parts; its options
            are not decided). **Approved 2026-11-19** (`sdk/PROPOSAL-usb-sftp.md`, "Prossiga"; steps 1 (the launcher's USB roots) and 2 (the image's mounts, QEMU judgement 11), 3 (SFTP, QEMU judgement 12) and 4 (`os/README/storage.md`) done 2026-11-19 offline; left: step 5, the board with the author (a real drive; a safe-mode run over SSH is possible once the author boots the new image with a test drive plugged in; the pull and plug by software, `authorized` 0 / 1, proved in QEMU judgement 11 on 2026-11-19);
            the options as recommended): 1A (USB in place + SFTP), 2A (hotplug, always read only, `/mnt/usb0..7`,
            NTFS never written), 3A (ShadowMountPlus's roots + its lost-source rule), 4A (SFTP on).
      - [ ] 4. Power on -> the launcher: the init starts it after `ready` and supervises it (restart,
            **Approved 2026-11-19** (`sdk/PROPOSAL-boot-to-launcher.md`, "Prossiga", the options as recommended); step 1 (`--seconds 0`) done 2026-11-19, CPU; step 2 (PID 1 in C, the bring-up script, the watchdog armed first) done 2026-11-19 offline, QEMU 60 PASS unchanged; step 3 (the supervision: restart, give-up, the launcher's log, the shutdown stops it first, `ARIEL/no-launcher`) done 2026-11-21 offline, QEMU 74 PASS (judgement 13); step 4 (the power button: PID 1 reads the ACPI `Power Button` input device, a press is the clean power off) done 2026-11-22 offline, QEMU 77 PASS (judgement 14, `system_powerdown`); next step 5 (docs), then step 6, the board (not seen there: which power button devices the BC-250 has). Beside it, 2026-11-22: the default login (`ariel`, a public password, off once `ARIEL/authorized_keys` has a key; the author's decision, `docs/DECISIONS.md`; `os/README/boot-system.md`, "Logging in"), QEMU 83 PASS (judgement 15). Before the board run (step 6): `os/board-plan.sh` item 6 starts a second launcher by hand, which the supervised one now blocks (DRM master): rewrite it, or use `ARIEL/no-launcher` for safe-mode runs.
            the screen given back, power off / reboot); SSH stays as the way out. A proposal first
            (the init's comment: it becomes a C program then)
      - [x] 5. The new UI in the image (the `ui` track landed on `main` 2026-11-22):
            done 2026-11-22 offline: the launcher's eleven shader blobs built and installed by
            `os/br2-external/package/ariel-launcher` (were three) and held by `check-image.py`'s
            `SYSTEM_FILES`; selftest 0/0, QEMU 83 PASS (`os/README/packages.md`, "The launcher on the
            image"). Not judged offline: that the eight new blobs load and draw (the board).
            `os/board-plan.sh` rewritten the same day for the launcher at power on (item 6 judges
            the supervised launcher; `safe-on` / `safe-off`; the login `ariel@` by key or by the
            default password), smoke 21 of 21
      - [ ] 6. On the board, the author present (see "The first launcher run over SSH" below):
            - the session plan `os/board-plan.sh`;
            - then power on -> the launcher, and a title from the data partition and from a USB drive;
            - whether the board's RTC holds UTC (`date -u` against `hwclock -r` on Bazzite).
      - [ ] 7. Updating the system without writing the pendrive again (the author, 2026-11-22: the
            safe update over SSH / SFTP now; by a file on a USB drive and online later). Writing the
            image again erases the data partition (the titles, the saves); the whole system is one
            file, `EFI/BOOT/BOOTX64.EFI` on the ESP (the kernel with its initramfs).
            - `ariel-update <file>` on the image: the new file sent by SFTP / scp, written beside
              the old one on the ESP, its SHA-256 checked against the one given, synced, and only
              then swapped in; the old one kept until the swap; the launcher stopped first, a
              reboot after. `os/build.sh build` also leaves that one file and its `.sha256` in
              `os/out/`.
              **Written 2026-11-22** (`usr/bin/ariel-update`, `os/README/boot-system.md`, "Updating the system
              without writing the pendrive"): the checks, the read-back after an unmount / mount,
              the swap; the build leaves `arielos-<version>.efi` + `.sha256`; selftest check 17 on
              a fake boot partition with its controls. The swap does not stop the launcher (the
              running system reads neither file); the reboot does, through PID 1.
              **`ariel update` written 2026-11-22** (`tools/ariel.py`, `tools/README.md`): the last
              system built (or `--build`) sent and `ariel-update` run in one command from the PC,
              one SSH session. CPU checks with controls (`tools/ariel_test.py`). 2026-11-23: split
              into `ariel sync` (the last system built) and `ariel update` (build, then sync),
              with progress display; the verdict read from `ariel-update`'s own `done:` /
              `nothing to do:` lines. Review gate passed 2026-11-23 (third round). On the board:
              tested, as the author reported 2026-11-24 (no log kept in the UI track). Was owed: (the password prompt with a piped stdin on Windows OpenSSH, the real
              ready line, ssh's exit code when `--reboot` cuts the session). Minor, from the
              review: Ctrl-C during the transfer says nothing of the state; a local read error
              mid-transfer leaves ssh's stdin open; `nothing to do:` then 255 reports "not
              known"; a first `sync` against Bazzite stores its host key as
              the `<host>.ariel` entry (exit 3 then says `ssh-keygen -R <host>.ariel`).
            - [x] A QEMU judgement: an update to a second build boots with the new version, the planted
              files unchanged (2026-12-27, `os/build.sh test-update`, cases 1 and 3). The controls, a wrong
              hash and a cut file refused, are selftest check 17's: on a folder, not in QEMU.
            - [x] Online from Settings, the previous version kept as a fallback: decided 2026-12-26, in
              0.1.1 (`sdk/PROPOSAL-system-update.md`).
            - [ ] From a file on a USB drive (`sdk/PROPOSAL-system-update-usb.md`, track `usb-update`): the program and the
              launcher's state done 2026-12-29, reviewed (PASS), offline only. Left: the screen (track `usb-update-ui`, from
              `shell/UPDATE-USB-UI.md`), then on the board: an update from a drive with no network, a drive pulled out in the copy.
      - [~] Image releases by GitHub Actions (the author, 2026-12-22; `docs/RELEASE.md`,
            `.github/workflows/release.yml`): written 2026-12-23 and checked on the PC; `os/release-publish.sh` tried
            against the real GitHub the same day (`docs/RELEASE.md`), the workflow itself never run there.
            To close: one rehearsal ("Run workflow") passes, its time and disk recorded in `docs/RELEASE.md`
            - [ ] Whether the boot test gets KVM on the hosted runner: `os/build.sh test` uses `/dev/kvm` only
                  if the container's uid 1000 may write it, and falls back to TCG (1747 s on the PC). The
                  rehearsal's log tells; the device's permissions are left as they are
      - [x] Each image release on GitHub carries Buildroot's GPL source bundle (`make legal-info`): the kernel and
            the packages are GPL; the website reads the latest release through GitHub's API. Made by
            `os/release.sh sources` (1.41 GB from main's build of 2026-12-23); closed by 0.1.0, published with it.
            The notes: `docs/RELEASE-NOTES-0.1.0.md`, `docs/RELEASE-NOTES-0.1.1.md`
      - [ ] After 0.1.0: a pull request workflow, build and tests without a board (the author, 2026-12-22)
      - [x] Audio through the screen: `SND_HDA_CODEC_HDMI_ATI` (6.18: `sound/hda/codecs/hdmi/Kconfig`; the boot
            says "No soundcards found"). **Done 2026-11-13** offline: the menu, the ATI codec and the generic
            HDMI code built in, the other vendors off; the init reports `snd`; `first-boot-check.py` judgement
            10 (board: `/dev/snd/pcmC0D3p`, no `Cannot probe codecs`) with three QEMU-test controls
            (`os/README/hardware.md`, "Audio through the screen"). On the board: the next boot's judgement 10
      - [x] The sound output switch (2026-11-24): 0.4-dev on the board had the card and the launcher's port
            running but no sound, both "IEC958 Playback Switch" at 0 (the converter's digital output off;
            PipeWire sets it on Bazzite). **Done offline**: `os/init/sound-out.c` (`/usr/lib/arielos/sound-out`,
            package `ariel-init`), the bring-up's step 3c `sound`, first-boot-check judgement 12, selftest
            check 18 (7/7, 5 controls), two QEMU-test controls; run by hand on the board: switch on,
            `Digital: Enabled` (`os/README/hardware.md`, "The sound output switch"). **On the board
            2026-11-24** (image built from the 2026-11-24 commit): `sound ok` at boot, judgement 12 PASS, 0 failures; the
            author heard a title through the monitor
      - [x] Hot swap of ariel-run (2026-11-24, the author: the development default): `ariel hot`,
            `os/build.sh hot` (`os/README/board.md`, "Hot swap of ariel-run"); `tools/ariel_test.py`
            `test_hot` with controls; on the board 44 s, the swap confirmed by its SHA-256. Review FAIL of
            the 2026-11-24 14:02 commit fixed in the 2026-11-24 14:07 commit (review PASS): every step checked, staged on the root file system,
            hashes compared, the commit swapped in named. Open (the 2026-11-24 14:07 commit's review): the board's swap,
            restore, swap not saved in a log; tests run in bash, not busybox ash; the two files not
            swapped as a unit (a failed second rename is reported); the pidof-to-rename window; two
            tracks on one board overwrite each other's swap (now named). First use:
            title A's start (2026-11-24, the unwind lookups walked once per module; review PASS;
            `docs/BOARD-FACTS/sound-titles-image.md`, "Title A's start on ArielOS"). Open from the
            review: titles B-E not rerun after the 2026-11-24 13:39 commit; the two cache controls run by hand, not built
            into test_unwind; no concurrent-call test. A's ~10 s left at the start: the main menu, held while the author chose (the 2026-11-24 14:59 commit + next commit)
      - [ ] The titles' option files and the system's fonts in the image, the CJK fonts on the boot partition, both with their
            update (`sdk/PROPOSAL-font.md`, Amendment 1; `os/README/packages.md`). Built 2026-12-28, checked in QEMU. Reviewed.
            Left: a QEMU case for the launcher's log not saved while an update holds the boot partition (`os/init/init.c`,
            `UPDATE_LOCK`). The CJK fonts: tested and approved by the author (told on 2026-12-31).
      - [x] The CJK fonts inside the `.efi`, so that every update brings them (`sdk/PROPOSAL-font.md`, Amendment 2; `os/README/boot-fonts.md`).
            Built 2026-12-28, checked in QEMU, from 0.1.1 too. Reviewed the same day (PASS). On
            the board, 2026-12-29, over the published 0.1.1: started, written in 21 s, marked good (`os/README/boot-fonts.md`).
            Not measured: the firmware's time to read the bigger file
      - [ ] Before a CJK font changes: remove from the boot partition the fonts neither installed system lists (another set does not fit)
      - [ ] A power off asked while the first start writes the fonts waits for them (about 24 s by estimate, system on trial): PID 1
            should end `boot-fonts` then; the next start writes them again
      - [ ] `fsck.fat` at the start for the boot partition: a power cut can leave clusters taken by no file, and with 76.8 MB systems
            one such loss refuses the next update until a PC repairs it
      - [ ] The first launcher run over SSH, the author at the board: the clock state known first, then the
            launcher; `reboot` over SSH returns to Bazzite (seen 2026-11-13, 20 s). **The session's plan ready 2026-11-13** (`os/board-plan.sh`, `os/README/board.md` "The board session"): Bazzite baseline and B1's check, the 4th image boot judged (1-11), A5 with its R / 2 control, the launcher, the watchdog hook (control reboot 0, hook 32), B3's `--probe`; smoke test 16/16 with controls; waiting for the author
    - [x] Audio through the screen: the image has `SND_HDA_INTEL` but not the AMD HDMI/DP codec
          (`SND_HDA_CODEC_HDMI_ATI`, off in the final `.config`); with the audio step. In the 0.4-dev
          image (item 5 above); seen on the board 2026-11-24 (card 0, both nodes), silent until the
          output switch (item above); **heard** 2026-11-24 (a title through the monitor, the author)
    - [ ] **The user space in a squashfs beside the kernel (`sdk/PROPOSAL-system-image.md` option B), the
          definitive form for the initramfs size** (noted 2026-12-15). Point 4 of that proposal moves the image to B
          once the resident cpio passes 64 MiB. Since amdgpu became a module (2026-12-14) `rootfs.cpio` is 71.5 MiB;
          the stopgap chosen by the author on 2026-12-15 (`docs/DECISIONS.md`) deletes `amdgpu.ko` (22.1 MB) once
          it is loaded, leaving ~51 MB resident after the bring-up, so about 13 MiB of headroom; the 71.5 MiB peak
          stays until the load. Open B as a proposal before the resident size nears 64 MiB again (FFmpeg,
          libraries, fonts): what B costs at boot, the mount step, two files per system version, the update path
    - [ ] Wi-Fi only by a USB adapter (the board has none): pick a chip with an upstream driver first, then its
          driver, its firmware (named by the kernel), `wpa_supplicant` or `iwd`, a UI screen
  - [x] Check in the BIOS whether the 6 GiB VRAM carve-out (UMA) is adjustable: yes (community docs, 2026-11-09:
        `bc250memcfg UMA_SIZE`, CMOS-stored; GTT ceiling by `ttm.pages_limit`; `docs/BOARD-FACTS/community-and-milestones.md`,
        "What the community documents")
  - [x] **Remove the direct memory limit** (the author, 2026-11-09; the plan: `docs/ROADMAP.md`, Phase 6). **Done
        2026-11-25** (`sdk/PROPOSAL-direct-memory-pool.md`, S1-S4): the 512 MB carve-out, `ttm.pages_limit=3670016`
        (14,336 MiB), the direct memory one cached pool, the title told min(13,824 MiB, what the board backs):
        13,697 MiB under title A, 13,324 under title D; T1-T6 passed
    - [x] `kernel_memory.c`: the GTT figure bounded by `MemAvailable` (possible now)
    - [x] Board test (sudo): the figure with a raised `ttm.pages_limit`, the RAM left with a title holding all of
          it, the GPU's cost of reading GTT through the texture and render-target paths. **Prepared 2026-11-23
          as one author-run step with the carve-out** (`sdk/PROPOSAL-direct-memory-placement.md`, "Step 2: the
          raised limit and the small carve-out, author-run": what changes, the candidate values with their
          derivation, measurements M1 and M2 before choosing, tests T1 to T6 one at a time, the way back);
          nothing under `os/` is changed yet. Title D needs it: with the 6 GiB carve-out 1,961 MiB of its
          direct memory are in VRAM, read uncached by its CPU
    - [x] The image: the carve-out measured and checked at boot (`mem_info_vram_total`), `ttm.pages_limit` from
          the image's own footprint, 13,824 MiB if it fits
  - [ ] Board test: is VCN really disabled on this board (the community says so) before any VA-API work
  - [ ] Measure the system's own costs against the PS5 (`docs/MINI-SYSTEM.md`, "To measure"): the CPU time per
        submission, title A's frame with direct memory in GTT against VRAM, libkernel's calls per frame
