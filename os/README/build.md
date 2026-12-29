# ArielOS image: Build and files

Part of [the ArielOS image document](../README.md): How the image is built: what you need, the commands, and the files of `os/`.

## What you need

Docker (Docker Desktop on Windows, with its WSL2 backend). On Linux, when your user
id is not 1000 (the builder's), first `mkdir -p os/out && chmod 0777 os/out`: the build writes there. On Windows, `selftest`, `build` and
`test` also use the bash of Git for Windows (`build.ps1` finds it from `git`: a bare `bash` can be
WSL's).

## Commands

| Windows | Linux / Git Bash | Effect |
|---|---|---|
| `os\build.ps1 image` | `os/build.sh image` | builds `ariel-os-builder:2025.02.19`: Buildroot's own builder recipe (Debian `bookworm-20250203`, pinned by digest, packages from the Debian snapshot of that date) and the Buildroot 2025.02.19 release, checked against the SHA256 of its signed `.sign` |
| `os\build.ps1 selftest` | `os/build.sh selftest` | the builder's checks: the pinned Buildroot in the image; the build volume takes symlinks and a Buildroot defconfig; **control**: a wrong tarball hash must stop the image build. With a kernel tree (after `kernel`): the fragment check on the final `.config`, and its controls (an unchanged copy passes, an invented symbol, an unmet one and a kernel without the NVMe and btrfs drivers fail); the firmware list, and its control (an invented name fails). With an image (after `build`): `check-image.py` and its controls (10-12b); the SDK built by Buildroot's toolchain and its two controls (14); the launcher (15); ariel-run and the `game =` line (16). Always: the GPU clock stage (13), the NVMe guards and `ext1-mount` (19), the NVMe stand-in layouts read back by `partx` (21, `image/nvme-disk-test.sh`). Since 2026-12-16 the image check also names the installer's formatters (`mke2fs`, `mkfs.fat` / `mkfs.vfat`, `mkfs.exfat`, `wipefs`), control 12i. Since 2026-12-17: the boot test's skip on a scratch git tree (22), the kernel fingerprint's early record on a fake output tree (23) and `build.sh`'s host side on the host (24: the volume name, the build lock, the ccache wrapper check, the boot test's stamp and inputs record; part 6 the commit stamp), and the image's commit stamp (25), each with its controls. Since 2026-12-19: the licence texts and the About page's list (26, `image/about-licences-test.sh`; on the image's target too after `build`), with its controls |
| `os\build.ps1 kernel` | `os/build.sh kernel` | `arielos_defconfig`, then the toolchain, the kernel and the amdgpu firmware in `/build/arielos` of the build volume; the fragment check runs after the kernel's configure and stops the build. The first run builds the whole toolchain (long) |
| `os\build.ps1 build` | `os/build.sh build` | the whole image ([kernel-image/image-and-boot-test.md](kernel-image/image-and-boot-test.md), "The image"): `arielos_defconfig`, the kernel, the user space packed as the kernel's initramfs, the disk image by genimage; into `os/out/` only `arielos-<version>.img.xz` (`xz -T0 -6` since 2026-12-17, below) and its `.sha256`, the system alone (`arielos-<version>.efi`, its `.sha256`) and the commit stamp (`arielos-<version>.commit`, below), the archive checked to decompress to the built image byte for byte (the raw image stays in the build volume, for `test`). Reconfigures the kernel if its tree was configured without the initramfs |
| `os\build.ps1 test` | `os/build.sh test` | the offline boot test ([kernel-image/image-and-boot-test.md](kernel-image/image-and-boot-test.md), "The offline boot test"): copies of the built image booted in QEMU + OVMF in the builder, the judgements and the controls; 1747 s on 2026-12-16 (TCG). Skipped when nothing it exercises changed since its last PASS (below); `test --force` always runs it |
| `os\build.ps1 shell` | `os/build.sh shell` | a shell in the builder; `os/` read only at `/work/os` |

The build tree, the download cache and the compiler cache are named Docker volumes, never the
host's disk: NTFS is slow and breaks Buildroot's symlinks.

- **The build tree, one volume per worktree** (`/build`; 2026-12-17): `ariel-os-build` for the
  branch `main`, `ariel-os-build-<branch>` for any other (lower case, other characters `-`; the
  batch branches `board/<date>` share `ariel-os-build-board`; a detached worktree is named
  `wt-<folder>`); `ARIEL_OS_BUILD_VOLUME` overrides it. `os/build.sh volume-name [DIR]` prints
  the name, and `tools/ariel.py` asks it (`ariel check`'s runner test, `ariel test`'s ArielOS
  build; a worktree without its volume is told to build). Until the review of the 2026-12-17 commit the rule
  failed on Git Bash (git got `/d/...` paths) and every worktree used `ariel-os-build`; no other
  build volume existed yet. Checks: selftest 24. The worktrees' kernel patch sets differ,
  and one shared volume cleaned and rebuilt the kernel (~600 s) at every switch. A new volume
  builds everything once, the toolchain included. Main's volume on 2026-12-17: 16.4 GB on disk
  (`du`: 15 GB of output tree, 1.4 GB of boot test copies; 43 GB apparent, the test's sparse disk
  copies, which `docker system df` shows as 45.7 GB). Each new worktree adds about as much.
  `docker volume rm <volume>` starts that worktree from nothing.
- **The downloads**: `ariel-os-dl` (`/dl`), shared.
- **The compiler cache**: `ariel-os-ccache` (`/ccache`), shared by every worktree
  (`BR2_CCACHE`, `arielos_defconfig`), capped at 20 GB (`ccache -M`). The toolchain wrapper
  makes paths under `/build/arielos` relative (`BR2_CCACHE_USE_BASEDIR`), the same in every
  volume, so one worktree reuses what another compiled; the target compiler's entries are keyed on
  gcc's configuration (`package/gcc/gcc.mk`, `BR_CCACHE_HASH`). A volume whose toolchain was built
  before the option has a wrapper without ccache: `build` and `kernel` see it (the wrapper lacks
  `BR2_USE_CCACHE`) and run `host-gcc-final-rebuild` once. A new ccache volume is given to
  `br-user` by `build.sh` (a named volume mounted where the image has no folder is root's).
  Measured 2026-12-17 on main's volume: the first `build` with the option 328 s (host-ccache and
  its libraries, the wrapper; no package rebuilt); after `linux-dirclean`, the kernel's compile
  943 s with the cache cold, 53 s warm (the whole `build` 293 s, against ~770 s before). `ariel-run`
  (~58 s) and the launcher (~22-28 s) gain nothing: each is one gcc call over all its sources,
  which ccache does not cache. The image's content with and without ccache was **not compared**:
  the image built before the option no longer exists, and the image is not byte-reproducible
  (below). ccache returns an earlier compile's output only for the same preprocessed source,
  compiler and options (its design); the boot test and the selftest judge the image built with it.

**The kernel tree's fingerprint is recorded as soon as the tree is patched** (2026-12-17), so a
build that fails later keeps its kernel ([kernel-image/kernel-patches.md](kernel-image/kernel-patches.md)).

**The commit stamp** (2026-12-17; the board only moves forward, `docs/DECISIONS.md`, step A).
`build`, `hot`, `hot-launcher` and `shell` read the tree's `git describe --always --dirty` on the
host (the builder has no `.git`) and pass it to the container as `ARIEL_COMMIT`; without one
nothing is built. `post-build.sh` runs `board/arielos/commit-stamp.sh`, which writes it to the
image's `/etc/arielos-commit` (0644, readable without sudo) and fails the build when it is
missing or not a describe name (`[0-9A-Za-z._-]{1,64}`). The image's file is copied to
`os/out/arielos-<version>.commit`, beside the `.efi` and `.img.xz`; `hot` and `hot-launcher` write
`os/out/hot/COMMIT` and `os/out/hot/launcher/COMMIT` with their files. Each stamp is removed
first, so a failed build leaves none, and removed again (said) when the tree's commit changed
during the build. On the board `ariel-run` prints the commits as its log's first line and
`stop.txt`'s second (`image <c>, ariel-run <r>`, `system/libs/build_stamp.h`) and `ariel status`
shows the image's, `ariel hot`'s, the launcher swap's and `ariel-lab`'s. Checks: selftest 24
(part 6) and 25 (`os/image/commit-stamp-test.sh`), each with its controls.

**The licence texts** (2026-12-19; `sdk/PROPOSAL-about-data.md` step 1). `build` runs Buildroot's
`make legal-info` after the packages built from the tree and before the image's own `make` (its
output in `$br_out/legal-info.log`); `post-build.sh` then runs `board/arielos/about-licences.sh`,
which installs the texts and the About page's list from it ([packages.md](packages.md), "The
licence texts and the About list"). `legal-info` removes and rewrites `/build/arielos/legal-info`
each time and needs no network when the download volume has every package's archive (it copies
them into `legal-info/sources/`, 939 MB on 2026-12-19). Its time, measured 2026-12-19 on main's
volume (an image already built): 26, 27 and 28 s for three runs of `make legal-info` alone, each a
fresh container with `arielos_defconfig` first, so the build's own step is a little shorter. The tree's `LICENSE` and `THIRD-PARTY.md`
are mounted read only at `/work/tree/` for that step. Checks: selftest 26.

**The boot test's skip** (2026-12-17; `os/image/test-stamp.sh`). `build` hashes, on the host
before it starts and again after it ends, every file the boot test exercises and records the hash
beside the image (`/build/arielos/images/<image>.inputs`) only when the two are equal: the build
copies the tree while it runs, so a file edited meanwhile may or may not be in the image (then
"the tree changed during the build", no record, and `test` runs; an edit undone before the end is
not seen). A failed build leaves none. The inputs: `os/` (its README files
excepted), `sdk/`, the launcher package's sources (`shell/`, `tests/graphics`, `tests/perf`,
`tests/compute`, `tools/fontc`, `tools/asb_pack.py`, `tools/texc/tex_pattern.h`, the
`system/libs` headers and the `system/libs` sources `shell/Makefile` names; `pkg-mount`'s and `pkg-check`'s sources and its test's writer), tracked and untracked
files git does not ignore, Markdown excluded, and the builder image's id. A PASS writes that hash to
`/build/arielos/ariel-test-pass` (any other result removes it). `test` is skipped, naming the stamp,
only when the tree's hash now, the image's and the stamp's are equal. Not in the hash: the rest of
`system/` (`ariel-run`: in the image, never run by the boot test; its file is judged by the
selftest, checks 10-12j and 16). The image is not byte-reproducible (the kernel's build time, the
file systems' ids), so the stamp holds the inputs, not the image's SHA256. Selftest check 22
(`os/image/test-stamp-test.sh`) holds the decision and its controls.

**xz level 6** (2026-12-17): `xz -T0 -9` makes 192 MiB blocks, so the 538 MB image used at most 3
threads (and xz cut them to 2 under the 8 GiB limit); `-6` makes 24 MiB blocks. Measured on the
0.4-dev image of 2026-12-16 in the builder: 40,371,148 bytes in 9.9 s against 40,367,960 bytes
in 19.1 s (+3,188 bytes).

**A changed option of a package already built is not applied by `build`.** Buildroot configures a
package once (its stamps); an option added to `arielos_defconfig` for a package the volume already
built (seen 2026-12-16: `BR2_PACKAGE_UTIL_LINUX_WIPEFS`, util-linux kept `--disable-wipefs`) needs
`make -C /build/arielos <pkg>-reconfigure` in the builder (`os/build.sh shell`) before `build`. A
new package is built by `build` itself. `check-image.py` names each program the system needs, so a
missing one fails the image check (it did here).

`ARIEL_OS_JOBS=N` limits a build to N compile jobs (unset: Buildroot's rule, one more than the
processors), for a PC that runs something else beside it.

Every builder container runs under a memory limit, page cache included: `ARIEL_OS_MEM`, default
`8g`. Docker Desktop's Linux VM (WSL2) may take up to half the PC's RAM and keeps the file cache
it fills during a build. Measured 2026-11-10 on a 32 GB PC with no limit: the build at 4.1 GiB, the
VM at 15.1 GB, 1.8 GB left to Windows. Under the limit, the whole toolchain build kept the VM at
5.3 GB at most and 11.5 GB free. The kernel build runs as the container `ariel-os-kernel` (for
`main`; `ariel-os-kernel-<branch>` for another worktree, and the boot test `ariel-os-test[-<branch>]`):
if its terminal is closed the container goes on (`docker logs -f <container>`). **One build or
boot test at a time on the PC**, whatever the worktree: every command but `image` and
`volume-name` takes the build lock, a folder made by `mkdir` (atomic) in git's common folder,
which every worktree shares (`.git/ariel-os-build.lock` of the main worktree), holding its owner
(pid, host, worktree, command, start); then it refuses while any of these containers runs (a
container whose terminal was closed outlives its lock). The lock goes when its owner exits (Ctrl-C
included) and is taken over when its owner's pid is gone, or, for an owner it cannot check (another
host, no owner record), after 12 h (`ARIEL_OS_LOCK_STALE`; far above the boot test, 1747 s, and
the cold kernel compile, 943 s; a first build in a new volume was not timed). `shell` holds it
while open. A refusal names the folder to remove if no build runs. Docker Desktop's VM had 12.5 GB on
2026-12-17 (`docker info`), and two containers at the 8 GiB limit could exhaust it.

## Files

| File | What |
|---|---|
| `docker/Dockerfile` | the builder; every difference from Buildroot's own recipe has its reason in the header |
| `docker/debian.sources` | Buildroot's snapshot sources, as shipped with 2025.02.19 |
| `build.sh`, `build.ps1` | the wrappers; the checks live once, in `build.sh` |
| `build-test.sh` | `build.sh`'s host side on the host, `build.sh` sourced with docker and the volume as stand-ins: the volume name on scratch worktrees, two concurrent lock takers (one wins), stale and live locks, the ccache wrapper check, the boot test's stamp and the inputs record after an edit during the build; a mutation of each as its control (selftest check 24; ~3 min on Git Bash) |
| `release.sh`, `image/gpl-sources.sh`, `release-publish.sh`, `release-test.sh` | a release's tag check, its update manifest, its GPL sources' tar and its notes, the GitHub release itself (`docs/RELEASE.md`), and their controls; run by `.github/workflows/release.yml` |
| `br2-external/` | the Buildroot external tree `ARIELOS`: `configs/arielos_defconfig` (Buildroot looks for an external's defconfigs in its `configs/`), the pinned kernel's hash in `patches/linux/` and `patches/linux-headers/` (`BR2_GLOBAL_PATCH_DIR`), the packages `ariel-firmware`, `ariel-sdk` (below, "The SDK on the image's toolchain" ([packages.md](packages.md))), `ariel-ffmpeg`, `ariel-font`, `ariel-launcher`, `ariel-run` (below, "`ariel-run` on the image" ([packages.md](packages.md))), `ariel-espeak-ng` ("The speech engine" ([packages.md](packages.md))) and `ariel-gamecontrollerdb` ("Generic pads' layouts" ([packages.md](packages.md))), and the hook that runs `check-config.sh` (`external.mk`) |
| `kernel/arielos.fragment` | the kernel settings over the kernel's own `x86_64_defconfig`, each with its reason |
| `kernel/check-config.sh` | every setting of the fragment must be in the final `.config` exactly |
| `init/wgp-boot.c`, `init/wgp_boot.h` | the bring-up's step 2w: amdgpu loaded with the user's WGP map, and the map's gates (package `ariel-init`, installed as `/usr/lib/arielos/wgp-boot`; [boot-system.md](boot-system.md), "amdgpu loaded by the bring-up"); host test `make -C system check-wgp-boot` |
| `br2-external/board/arielos/` | the image: `rootfs-overlay/usr/lib/arielos/bringup` (the boot's steps 2-7, run by PID 1, `os/init/init.c`, package `ariel-init`), `rootfs-overlay/etc/arielos-version` (the one place of Ariel's version, the image and the SDK together: Semantic Versioning, `<next>-dev` between releases, `docs/DECISIONS.md` 2026-12-20), `genimage.cfg`, `post-build.sh`, `post-image.sh`, `ARIEL-README.txt` (copied to the ESP) |
| `br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set`, `gpu-clock` | the init's GPU clock stage and its built-in pair (below, "The GPU clock" ([hardware.md](hardware.md))) |
| `image/gpu-clock-test.sh` | the clock stage on fake `/sys` trees, with its controls (selftest check 13) |
| `image/sdk-test.sh` | `libariel.a` linked whole against the image's libraries, `test_display_flip` under the target's loader, two controls (selftest check 14) |
| `image/run-test.sh` | ariel-run under the target's loader, its TLS symbol, the `game =` line's files, a fake title folder listed by the launcher; three controls; `--check-fonts` on the image's fonts, one control (selftest check 16) |
| `image/boot-fonts-test.sh` | in QEMU: the CJK fonts written from the system's own file at a start (cut, no room, a drive that takes no write, from an older image), and the partition used by a title and a writer at once (`boot-fonts.md`) |
| `image/qemu-test.sh` | the QEMU + OVMF boot test, run in the builder by `build.sh test` |
| `image/update-boot-test.sh`, `image/update-screen-test.sh` | `build.sh test-update`: the boot partition's two systems in QEMU, cases 1 to 14, and case 15, an update made in the launcher's own screen ([image-and-boot-test.md](kernel-image/image-and-boot-test.md) "The update test") |
| `image/update-lanes.sh`, `image/update-lanes-test.sh` | its driver: the groups of cases, two QEMUs at a time, one verdict; and the driver's controls (selftest check 29) |
| `image/made-up-card.c`, `image/release-server.py` | case 15's: a graphics card that draws nothing, preloaded under the launcher in the test's guest; GitHub's release downloads played on the test's own machine. Neither is in the image |
| `image/test-stamp.sh`, `image/test-stamp-test.sh` | the boot test's inputs hash and skip decision (above, "The boot test's skip"), and its controls (selftest check 22) |
| `kernel/early-record-test.sh` | `build`'s own steps on a fake output tree failing after the kernel; the fingerprint kept, and its control (selftest check 23) |
| `image/disk-guard-test.sh` | the NVMe guards of `find-label` and `usb-mount` on a fake `blkid` and `mount`, each of these two guards removed as a control; `ext1-mount` (step 3) on a fake btrfs `mount` and `umount`, with its `nvme*` filter widened and `ro` removed as controls; the bring-up's second-line `is_nvme` guards are not reachable while `find-label` holds and have no control of their own (selftest check 19, `sdk/PROPOSAL-nvme-games.md` step 1) |
| `init/trial.h`, `init/trial_test.c` | what a start proves about a new system and PID 1's wait in a shutdown, on a made-up clock (selftest check 28) |
| `image/usb-write-test.sh`, `init/in_time_test.c` | a drive that does not answer: `usb-write` on a fake mount, the shutdown's bounded waits, each with a control (selftest check 27) |
| `image/image-install-test.sh` | in QEMU, a disk image and a package installed by `ariel_copy` (and the power cut in each phase of it), started and ended as the launcher does (`storage/disk-images.md`) |
| `image/stuck-drive-test.sh` | in QEMU, a USB drive that stops answering (its I/O throttled to 1 byte a second): the restart keeps what is on `/user`, `ext1-write end` ends; two disk images left mounted do not keep `/user` or the drive busy (judgement 27; alone: `stuck-drive-test.sh IMAGE [DIR]` in the builder, DIR's files in place of the image's) |
| `image/image-mount-test.sh` | in QEMU, `image-mount` with the build's kernel and busybox: an exFAT disk image mounted read only and unmounted, the damaged ones refused, two controls (run by `test` after the boot test; alone: `image-mount-test.sh [OUT]` in the builder) |
| `image/pkg-mount-test.sh`, `image/pkg-make.c`, `image/pkg-try.c` | in QEMU, a community package mounted by `image-mount` and `pkg-mount` (built from this tree with the build's compiler), the server killed, damaged and refused packages, PID 1's unmount, three controls; the writer of its packages and the program that reads them as a title does (run by `test` after `image-mount-test.sh`; `IMAGE_KERNEL=<bzImage>` in the three tests: another kernel than the build's; `storage/disk-images.md`) |
| `br2-external/board/arielos/busybox.fragment` | busybox's settings over Buildroot's own: `sync -f` |
| `image/nvme-disk.py` | the GPT of the QEMU test's emulated NVMe disk (judgement 16) |
| `image/btrfs-subvol.c` | the QEMU test's subvolume maker (`BTRFS_IOC_SUBVOL_CREATE`), built static in the builder and run in the preparation boot's guest to shape the btrfs stand-ins like Bazzite's volume (judgement 16, `sdk/PROPOSAL-nvme-games.md` step 3); never in the image |
| `br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/ext1-write` | `ariel_copy`'s write window on the SSD (step 3b): `begin` checks the volume (no log to replay, step 3's mounts only) and binds only `home/ariel` read-write at `/run/ariel/ext1-rw`; `end` gives the copied folders to Bazzite's user and returns to step 3's read-only state, the features compared ([storage.md](storage.md), "Copying a game onto the SSD") |
| `image/ext1-guest.sh` | the guest's side of QEMU judgement 17 (step 3b): mounts, the volume's file list, features, superblock, the kernel's two refusals, byte comparisons |
| `br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/ext1-mount` | the bring-up's step 2b: the `ariel` folder of Bazzite's btrfs `home` subvolume read only at `/mnt/ext1` ([storage.md](storage.md), "Games on the board's SSD") |
| `image/disk-grown.py` | the GPT (partitions 2 and 3, its name and file system), the ext4 size of a booted copy (judgements 2 and 24) |
| `image/live-layout-test.sh` | the live layout's size rule and step paths on fake trees (selftest check 13c) |
| `image/check-image.py` | the built image checked against the design, reading the GPT and the FAT boot sector itself |
| `image/first-boot-check.py` | a boot log (`ARIEL/boot.log`, or `init.log` + `dmesg` over SSH) judged for the board or for QEMU (below, "Booting the board" ([board.md](board.md))) |
| `br2-external/board/arielos/about-licences.sh`, `about-ariel.list` | the image's licence texts and the About page's list, and Ariel's own entries with each `THIRD-PARTY.md` row's decision ([packages.md](packages.md), "The licence texts and the About list") |
| `image/about-licences-test.sh` | `about-licences.sh` on a fake legal-info, and on the image's target after `build`, with its controls (selftest check 26) |
| `kernel/board-config-diff.sh` | the fragment against a running kernel's config, one line per symbol (same, module, differs, unset, absent) |
| `kernel/amdgpu-firmware.sh` | the Cyan Skillfish firmware the kernel names, copied from linux-firmware; a missing file fails unless allowed (one, with its reason) |
| `kernel/nic-firmware.sh` | the firmware r8169 names for the board's NIC chip, found in the kernel's chip table and copied from linux-firmware (below, "The firmware" ([kernel-image/firmware-and-release.md](kernel-image/firmware-and-release.md))) |
