# The mini system (Phase 6): preliminary analysis

Status: **preliminary, 2026-11-09.** Since 2026-11-10 Phase 6 is the `os` track's
(`docs/DECISIONS.md`); its first task turns this analysis into the image's proposal, with the
author's terms of that day: built in Docker, an image file as the only output (the user writes
it to a disk with their own program), the system apart from the data so the system can be
replaced as an update. That proposal is `sdk/PROPOSAL-system-image.md` (2026-11-10, waiting for
the author); it supersedes the open points below where they meet. Until then nothing here is decided except the
memory plan (`docs/DECISIONS.md`, 2026-11-09). When the phase starts, the choices below become a
proposal (`CLAUDE.md` rule 4). The phase's goal and order are in `docs/ROADMAP.md` (Phase 6) and
the local `PROJECT.md`.

The working name for the image is **ArielOS**.

## Where the image comes from

No distribution is the base. The image is built from source with Buildroot.

| Layer | Origin | Notes |
|---|---|---|
| Board firmware (UEFI) | The board's BIOS in SPI flash: the author's modified P3.00 (`docs/BOARD-FACTS/community-and-milestones.md`, "What the community documents") | The image does not touch it. The UMA carve-out lives in CMOS, apart from it |
| Boot loader | **Open**: direct EFI stub, systemd-boot or syslinux | |
| Kernel | Mainline Linux with PREEMPT_RT (mainline on x86 since 6.12) | Our configuration: `isolcpus` / `nohz_full`, IRQs pinned to the system core |
| GPU driver | The kernel's own amdgpu | Small patches possible: the 40 CU registers (`PROJECT.md` Phase 6), later GPU interrupts to user space |
| GPU firmware | `linux-firmware`, the Cyan Skillfish blobs, built into the kernel | AMD's binaries; not changed |
| User space base | Buildroot: toolchain, libc, busybox, libdrm, zlib | No systemd, no desktop, no Mesa at run time (shaders are compiled offline) |
| Init | Ariel's own | Brings the system up, checks the carve-out (`mem_info_vram_total`), applies the clock profile, starts the launcher |
| The Ariel system | This repository | The launcher as DRM master, the video / audio / input services, `ariel-run` and the PS5 libraries |
| Medium | A USB stick | Bazzite stays on the NVMe; the author picks at boot |

The phase is done when the same binary runs on stock Bazzite, isolated Bazzite and the RT image,
and the three results are compared (`PROJECT.md` Phase 6).

### Open points

- **Buildroot is a plan, not a decision.** The alternatives are Yocto (heavier) or a minimal
  Alpine / Arch install (a distribution again).
- **libc: glibc recommended.** `ariel-run` was built and measured on Fedora's glibc: the loader's
  single static TLS block (`20261107-134034-part3`) and the FFmpeg that libSceAvPlayer links.
  musl would change behaviour that is measured today.
- **FFmpeg is in the image**: libSceAvPlayer decodes in software (`docs/DECISIONS.md`, 2026-11-08).
  The community reports the chip's VCN disabled, its firmware blocked; not checked on this board,
  so the VA-API research item needs a board test before any work.
- **The boot loader** (above).

## The direct memory limit

A title is told 9,459 MiB today, the PS5 13,824 MiB. The image removes the limit with a small,
measured carve-out and `ttm.pages_limit`. The five steps and the budget (about 500 MiB for the
whole system if the PS5's figure is the target) are in `docs/ROADMAP.md`, Phase 6.

**The launcher log's fixed cost** (`sdk/PROPOSAL-launcher-log.md` 5A, 2026-12-02): at most
129 MiB of RAM: the two log files on the `/run` tmpfs (32 MiB each), ariel-logd's network ring
(64 MiB, resident only as it fills) and the pipe (1 MiB). It is counted inside the 512 MiB
`ARIEL_RAM_FLOOR` (`system/libs/process.h`) the direct pool leaves free, not added to it. Before
it the log had no bound: 569 MB of RAM in run `h1`, which ended in an OOM kill.

**The submission's pending-buffer tables** (`system/libs/agc_submit.c`, 2026-12-18, the cut limit
raised to 256 per buffer): one `struct job` is 60,144 bytes (gdb, the test build), 8 per queue and
58 queues (graphics and 57 compute), about 27.9 MB of `ariel-run`'s BSS, up from about 3.8 MB.
Only the pages a queued buffer writes become resident (its cuts and runs, copied up to their
count); the resident cost on the board is not measured.

## How close to ProsperoOS

- **As the title sees it: close.** A title meets the system only through the libraries bound by
  NID, libkernel's calls and the private packets in its command buffers. Each of them can match
  the console's observable behaviour (addresses, memory, events, error codes). That is
  `ariel-run`'s model already.
- **Inside: not, and not checkable.** ProsperoOS's internals are not documented; what the project
  knows of them comes from emulators (level 3, `docs/PS5-ALIGNMENT.md`). The kernel stays Linux
  and the GPU driver amdgpu.

### The layers that remain on the image

| Layer | PS5 | ArielOS | Can it go? |
|---|---|---|---|
| libkernel over Linux | Native syscalls of a FreeBSD-derived kernel | mmap, futex, epoll and friends standing in for kqueue / umtx / dmem | No; only smaller on a FreeBSD base (whose amdgpu, drm-kmod, may not support gfx1013: unchecked) |
| Submission through amdgpu | The system's driver submits | One CS ioctl per buffer, cut at the private packets, a BO list, the whole GDS | The ioctl stays. The CPU worker that carries out flips, rendering waits and eq events by polling (50 / 100 us steps) can become interrupt-driven with a small kernel module |
| Memory as TTM buffer objects | Physical direct memory, the GPU's page tables | GTT / VRAM BOs and userptr, the carve-out split | Stays; stops being a limit (above) |
| Video through KMS / DRM | The system's video out | A DRM lease; the title commits its own flips (since 2026-11-30 its first flip plane-only, the mode the system's: `sdk/PROPOSAL-display-hotplug.md` amendment 1) | Becomes a system video port (`SCM_RIGHTS`, registered buffers). The DCC decompress before each flip stays: the board's DCN 2.0.1 cannot read the title's DCC |
| Audio through ALSA | The system's mixer | One port per process | A mixer service, still on ALSA |
| Input through evdev | A system service | Each process reads evdev | A service; the title stops seeing Home |
| Linux scheduler | The title's fixed cores | CFS / RT | PREEMPT_RT and `isolcpus` come close |

What no system removes: 24 CUs where the PS5 has 36 (the 40 CU unlock is the only way, each
board tested), the DCN 2.0.1, VCN disabled.

## Why ArielOS instead of Bazzite / CachyOS

In order of impact, with what the board measured:

1. **Memory for the title**: from 9,459 to up to about 13,800 MiB (above).
2. **The GPU to itself**: Bazzite's Steam session takes 1.26-1.43 ms of every 16.6 ms frame on the
   gfx ring, about 8 % (`20261106-115538-phase4-cubes-floor`); with it stopped the period p99 is
   within 1 us of the p50 (`20261106-120100-phase4-cubes-quiet`).
3. **Determinism**: isolated cores, an RT kernel, the clock profile applied by the system at title
   launch (today a test tool, `tools/remote/ariel-clock.sh`).
4. **The system owns the devices**: no PipeWire (`pw-reserve`), no Steam reading the pad nor its
   virtual pad, no gamescope as DRM master, no logind ACLs; the launcher is master from boot and
   the title runs unprivileged.
5. **The kernel under control**: small patches carried and the version pinned; on Bazzite
   (rpm-ostree) a kernel module cannot even be built (community docs), and updates change
   behaviour under the measurements.
6. **A small, reproducible image**: no Mesa at run time, only libdrm; boot straight to the launcher.

Costs: maintaining Buildroot and firmware, debugging only over SSH / serial, no desktop on the
image. CachyOS is a better development base than Bazzite (kernel modules can be built), but as a
product it is still a desktop with a compositor and systemd.

## Hardware control from the system's interface (a requirement, 2026-11-09)

The author: ArielOS takes over the BC-250 Control Center's features (CU count, CPU cores, clock
profiles, fans, sensors) so the hardware is controlled from Ariel's own interface, natively or as
plugins the community can extend. Tests later. Constraints already in force: the system owns
the governor range and applies it at title launch, the title never touches it (`docs/ROADMAP.md`,
the console contract); the thermal cutoff stays (`tests/perf/telemetry.h`). Voltage changes are never
made by the project's sessions; whether a plugin may offer them, with the user's consent, is open.

## What could still be removed, by impact (preliminary, 2026-11-09)

After the 1.0 release the community may maintain the project, so each item carries what it costs
to keep alive. The rule that follows: prefer what survives a kernel update (user space,
configuration, upstream kernel), keep any kernel module small with a narrow interface, pin an
LTS kernel.

| # | Item | Impact | How it goes | Maintenance |
|---|---|---|---|---|
| 1 | **24 CUs** | the largest: 36 / 24 = 1.5x shader throughput at the same clock (graphics gained far less in the community's benchmark: measure) | the 40 CU registers (`docs/BOARD-FACTS.md`), set to the PS5's 36 or to 40; this board passed the unlock tests (author-reported) | the out-of-tree amdgpu patch's repository is archived (2026-09-17): prefer the register write from user space at boot (the `bc250-cu-live-manager` route), which needs no kernel rebuild |
| 2 | **The direct memory limit** | whether a title runs at all | configuration (`docs/ROADMAP.md`, Phase 6) | none: kernel arguments and CMOS |
| 3 | **The GPU reading GTT** | unknown, possibly the largest system cost | measure first; if it costs, place GPU-only memory differently. Whether amdgpu's scatter-gather display (off on Cyan Skillfish) can be enabled, which would also shrink the carve-out: to check in the kernel source and on the board | depends on the answer |
| 4 | **The CPU worker for flips, rendering waits and eq events** (polling in 50 / 100 us steps) | latency (about 0.2 ms per flip), frame pacing, a CPU thread the title does not have on the PS5 (its CPU use not measured) | a small kernel module: the GPU's end-of-pipe interrupt to user space, and a label the kernel writes at flip completion that the CP waits on (WAIT_REG_MEM), so the rendering wait becomes the GPU's own | small, but in the kernel: the part the community maintains worst. amdgpu's user-mode queues target chips with MES; whether gfx1013 can use them: to check |
| 5 | **Jitter from the Linux scheduler** | frame-time tails | PREEMPT_RT and `isolcpus` (planned); a console-style fixed core assignment as a `sched_ext` BPF scheduler (mainline since 6.12), a natural community project | low: BPF schedulers load from user space |
| 6 | **Video decoded on the CPU** | CPU cores during videos only | none while VCN is disabled (to test on the board) | |
| 7 | **libkernel over Linux** | small (expected, not measured) | only by a FreeBSD base | very high: not worth it |
| 8 | **The DCC decompress pass** | 0.16-0.22 % of a frame | cannot: the DCN 2.0.1 reads no title DCC | |

## Performance: ArielOS against ProsperoOS (an estimate, not a measurement)

No PS5 is available to measure against, so this separates what the system costs from what the
hardware differs, and states the source of every number.

### The system's own costs, on the same chip, per 60 fps frame (16.67 ms)

The title's CPU code runs natively and its GPU work is its own PM4 and shaders, unchanged: the
core of a frame costs the same. What the system adds:

| Cost | Value | Share of a 16.67 ms frame | Source |
|---|---|---|---|
| The DCC decompress pass before each flip (1920x1080) | 25.9 us headless, 36.5 us on screen (GPU time) | 0.16-0.22 % of the GPU | `20261108-121132-system`, `20261108-131556-system-kms` |
| The rendering-wait gate opened from the CPU | up to 100 us later than the buffer's release | up to 0.6 % of the GPU, only when the GPU is the limit and reaches the wait | `system/libs/agc_submit.c` (the poll step) |
| The flip carried out by the CPU worker | about 0.2 ms later than the GPU reaches it | latency, not throughput | `docs/PS5-ALIGNMENT.md` |
| Bazzite's session on the gfx ring | 0 on ArielOS (about 8 % on Bazzite) | 0 | above |
| Submission (one CS ioctl per cut, BO list) | **not measured** | ? (CPU) | |
| The GPU reading GTT on the texture and render-target paths | **not measured** (CP DMA: no loss) | ? (GPU), the largest unknown | `sdk/PROPOSAL-direct-memory-placement.md` |
| libkernel through Linux syscalls | **not measured** | ? (CPU) | |
| Video decoded in software (libSceAvPlayer) | **not measured** | CPU cores during videos only | `docs/DECISIONS.md`, 2026-11-08 |

The measured part sums to **under 1 %** of a GPU-bound frame. The total is not known until the
three unmeasured rows are measured; the expectation (not a measurement) is a few percent if the
GTT path costs little.

### The hardware differences, which dominate

| Item | BC-250 | PS5 | Effect | Source |
|---|---|---|---|---|
| GPU CUs x clock | 24 x 2.0 GHz = 48 | 36 x up to 2.23 GHz = 80.3 | about **-40 %** when bound by shader throughput; less where the PS5's variable clock drops | this board (`docs/BOARD-FACTS.md`), the community's specification page |
| Same, 40 CU unlock set to 36 | 36 x 2.0 = 72 | 80.3 | about -10 % | the unlock is untested on this board |
| Memory bandwidth | 448 GB/s (GDDR6, 14 Gbps, 256 bits) | the same | 0 | community specification page |
| Fill rate (ROPs) | **not known** from the project's sources | | not estimated; the community saw +4.4 % in a graphics benchmark with 40 CUs, so rasterization is bound elsewhere | |
| CPU | 8 Zen 2 cores, `lscpu` max 3.2 GHz | 8 Zen 2 cores, up to 3.5 GHz | up to about -9 % when CPU-bound; the community page says 3.5 GHz, a disagreement to check | `lscpu`, `20261104-140648-phase2` |

### To measure

Title A on the board already gives the GPU time of each command buffer and of the decompress
pass. Measure next: the CPU time of each submission, title A with its direct memory in GTT
against VRAM at the same frame (the GTT row), and libkernel's call counts and times per frame.
