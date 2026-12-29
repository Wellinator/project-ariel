# Workflow: tests, the build and the board commands, the system check

Part of [Workflow](../WORKFLOW.md), the how-to of the project.

## Tests

- CPU tests run in the container (`make -C <folder> check`; all of them: `ariel check`). Board
  plans are `tests/plans/<area>[-variant].tests`; the test bench is `ariel` (`tools/ariel.py`,
  `tools/README.md`).
- Plan modes: `gfx-ok` runs with the desktop active (no screen, no sudo); `kms` needs the
  screen and sudo (the runner isolates `multi-user.target` first). A `gfx-ok` plan can still
  bring the board down: `tests/plans/system-kfd.tests` (KFD compute queues) hung it once
  (`20261112-091725-system`, power cycle needed), so it runs only with the author at the board,
  and lives apart so that no run of `tests/plans/system.tests` reaches it. The same holds for
  `tests/plans/system-cq.tests` (`system/cq_probe.c`, 1B's probe, and title C, `run-c`) and
  `tests/plans/system-cuts.tests` (the same probe, `--cuts`): they submit
  on compute queues, which with option 1B are amdgpu's kernel compute queues, the ones Mesa turns
  off on this board.
- Numbers are honest: a result states what was judged, what was not, and the tolerance with its
  derivation. Objective checks (scanout through `drmModeGetCrtc`, readback) come before visual
  answers.
- One monitor is shared between the dev PC and the board and switched by hand: on-screen tests
  with a visual question use a countdown (`ARIEL_KMS_LEAD=10` in `.env`) and long holds; a `kms`
  test without a question (judged by readback or timestamps) starts at once.
- Interactive steps (sudo password, visual prompts, key passphrases) are run by the author in
  their own PowerShell window. Ask whether the board is available before planning tests on it.
- Two board runs are compared image by image with `python tools/hash_cmp.py captures/RUN_A
  captures/RUN_B`: the `[hash]` lines (CRC-32 of the whole color image, and of the depth surface)
  of every case present in both must be equal. For a change that must not alter any image.
- A plan line is checked on the CPU where the test can do it: `tools/plan_lint.py` (the runner's
  five fields) and `tools/plan_blend_ref.py` (every `tri_blend_test` command with `--ref-only`),
  both in `make -C tests/graphics check`.

## Commands

Build and CPU checks (Windows host; in Git Bash put `MSYS_NO_PATHCONV=1` before `docker run`):

```
docker run --rm -v "D:/BC-250/Project Ariel:/work" -w /work ariel-dev:f44 make -C tests/graphics check
```

**The system check** is `make -j8 -k -C system check` while working (cached), and `make -j8 -k -C
system check CHECK_FORCE=1` (every group runs) for landing, the end of the day and an image batch.
A group `check-<name>` is the alias of a stamp `system/.check/<name>.ok`, written only when its whole
recipe passed (`system/check_cache.mk`); after the build it runs only if the stamp is missing or older
than an input: each file its expanded recipe names, each file its test's source names in a string,
`CHECK_IN_<name>`, the recipe and its input list (an input deleted reruns it), the container's
fingerprint (`.check/toolchain`), and through each program its headers, from the compiler (`depcc.mk`).
A skipped group prints `[cached] <name>: ...`; the last lines count ran / cached / failed / not run.
`check-<name>` always runs; `check-cache` holds the controls. 2026-12-17: forced 492 s (pad, kmem cut), unchanged 15.6 s, `libs/clock_seam.h` touched 382 s (12 programs, 13 groups). `-k` runs every group after a failure (make exits non-zero); `--output-sync=target`
keeps each group's lines together; GNU make 4.4+ (4.3 ignores `.NOTPARALLEL`'s list). `CHECK_SERIAL`,
one group at a time beside the parallel ones, holds every test with a wall-clock window, a sleep or a
measure. A new test: a `.check/<name>.ok` rule (recipe between `@$(check_begin)` and `@$(check_end)`),
`check-<name>` in `CHECK_SERIAL` (when unsure) or `CHECK_PARALLEL`, files only under its own names
(`test_<name>*.log`, `mkstemp`); a mutant of a test with case groups runs only the groups its greps
read and those whose state they need (`CASE_ONLY`); a long control may run beside its test (`kd-maps`).

Import coverage of the titles (Part III, `research/import-coverage.md`), in the same image after
`make -C system ariel-run`: `python3 -I tools/coverage.py --candidates private/references --tsv
private/coverage/unbound5.tsv A=<folder> B=<folder> C=<folder> H=<folder>` (the folders under
`/work/private/games`; the labels, never the IDs, go in the output); control:
`./system/ariel-run --coverage --control hide-ariel <folder>` must print `listed`.

References and compiler, image `ariel-mesa:26.2.6-f44`:

| Working directory | Command | Effect |
|---|---|---|
| `/work/tools/radv_draw_ref` | `make update` | regenerates `tests/graphics/radv_ref/` (reproducible). Needs the `.spv` files of `tools/shaderc` (`make -C ../shaderc <name>.spv` if missing) |
| `/work/tools/shaderc` | `make`, `make test`, `make update`, `make radv-cmp` | build, regression suite, regenerate `tests/graphics/aco/` and the golds, compare with RADV |
| `/work` | `make -C tools/radv_desc_ref update` | regenerates `tests/graphics/desc_ref/` (except `radv_hic_tex.txt`) |
| `/work/tools/texc` | `make`, `make test`, `make update` | build `texc`; check it against RADV (layouts, host-image-copy bytes, controls, refusals, fixtures); regenerate `tests/graphics/desc_ref/radv_hic_tex.txt` and `tests/graphics/atx/`. In `ariel-mesa:26.2.4-f44` add `MESA=/opt/src/mesa-26.2.4` |

The system image (Phase 6, `os/README.md`; built on `main` since the `os` track closed on 2026-11-19), image `ariel-os-builder:2025.02.19`,
from the repository root on the host:

| Command | Effect |
|---|---|
| `os\build.ps1 image` / `os/build.sh image` | builds the builder (Buildroot's own recipe, the release checked by SHA256) |
| `os\build.ps1 selftest` / `os/build.sh selftest` | the builder's checks with their controls (a wrong tarball hash must stop the build; with a kernel tree: the fragment check, an invented and an unmet symbol must fail, the firmware list, an invented firmware name must fail, the NIC's firmware from r8169's chip table, an invented chip and a chip without firmware must fail; with an image: `os/image/check-image.py` (GPT, ESP, `BOOTX64.EFI`, data partition, the initramfs inside the kernel, the ESP's room for a second system file and the logs), a `BOOTX64.EFI` without `MZ`, a changed `rootfs.cpio` and a system file 100 MiB larger (12j) must fail; `libariel.a` from Buildroot's toolchain linked whole against the image's libdrm and `test_display_flip` under the target's loader, a name no library defines must fail; the launcher's programs under `/system/ariel` (ELF, `NEEDED` in the image; an invented `NEEDED` must fail; the NIC firmware in the initramfs, an extra name must fail), `ariel_launcher --dump`, `fontc --check` and `alu_test --check-only` under the target's loader, a titles file with no titles and a cut blob must be refused; always: the init's GPU clock stage on fake `/sys` trees, refused pairs and a refused write must leave the file unchanged; the live disk's layout (`os/image/live-layout-test.sh`, check 13c: the size rule, the first-boot paths, a partition 3 that is not empty (wipefs) and not an exFAT `ARIEL-GAMES` refused, fourteen controls); the init's sound output stage (`os/init/sound-out.c`) on fake control devices, a write the device did not take, no card, no switch, a non-boolean switch and an unreadable folder as controls; the kernel patch state on fake trees (`os/kernel/patch-state-test.sh`), an extra, changed or removed patch and no fingerprint must clean the tree, an applied list missing or adding a name must fail; with a kernel tree, its `.applied_patches_list` names the patch dir's files) |
| `os\build.ps1 build` / `os/build.sh build` | the whole image: the kernel with the user space as its initramfs, the disk image by genimage, copied with its `.sha256` to `os/out/` and checked there |
| `os\build.ps1 kernel` / `os/build.sh kernel` | `arielos_defconfig`, then the toolchain, the pinned kernel (the fragment checked after configure; a tree whose kernel patch set changed, or that has no recorded one, is removed by `linux-dirclean` and patched again, its `.applied_patches_list` checked after the build, `os/README/kernel-image/kernel-patches.md` "The kernel patches"; `build` does the same) and the amdgpu firmware, in `/build/arielos`; the first run builds the toolchain (long, run it in the background) |
| `os\build.ps1 test` / `os/build.sh test` | the offline boot test: copies of the image booted in QEMU + OVMF (USB disk, TCG), every init marker, the first boot's live layout (`ARIEL-DATA` 1/16 of the disk, the exFAT `ARIEL-GAMES` mounted read only at `/mnt/usb7`, a title written into it by another guest and played from it; judgement 2), SSH by key, a second boot, the live layout cut after the table and resumed, a disk grown by the old bring-up left byte for byte, an `ARIEL-GAMES` whose marker was lost kept (judgement 24), the ESP's boot log by `first-boot-check.py --target qemu`; controls: no disk, `BOOTX64.EFI` without `MZ`, a foreign SSH key, the board's GPU and sound judgements on QEMU's log, the board's playback nodes passing and the codec failure failing the sound judgement, the board's sound output line passing and a `sound FAIL` failing judgement 12, a missing amdgpu firmware, r8169's missing-firmware line (`os/README/kernel-image/firmware-and-release.md`, "The firmware"). ~29 min (TCG); skipped when nothing it exercises changed since its last PASS, `test --force` runs it (`os/README/build.md`, "The boot test's skip") |
| `os/build.sh test-update OLD.img.xz` | the boot partition's two systems in QEMU (`os/image/update-boot-test.sh`): the published 0.1.0 (only read) updated by its own `ariel-update` and moved to the new layout, that move cut, a good update, one that panics, one whose launcher never starts, the safe mode, the variable store, a 512 MiB boot partition, no monitor or one the launcher cannot use, no first frame, a restart in the first minute, two entries of one system, a launcher that failed before the restart, a restart before the launcher, and an update made with the pad in the launcher's own screen from a local server that answers as GitHub (case 15, on a graphics card that draws nothing); planted saves and a game hashed throughout. Groups of cases run two QEMUs at a time (`os/image/update-lanes.sh`), logs in `os/out/update-boot-test/<group>/`; `ARIEL_UPDATE_CASES="9 10"` runs those groups only and does not count as a whole run. Not skipped by a stamp: run it when the update, the loader, PID 1 or the bring-up change |
| `python -I os/image/first-boot-check.py --target board LOG` | the board's first boot judged from its log (`init.log` + `dmesg` over SSH, or `ARIEL\boot.log`): init steps, kernel, firmware (the loader's and r8169's lines), no Oops, amdgpu, `/dev/dri/card*`, VRAM 6144 MiB, the playback node `/dev/snd/pcmC0D3p`, the sound output switch on (`os/README/board.md`, "Booting the board") |
| `os\build.ps1 shell` / `os/build.sh shell` | a shell in the builder; the build tree in the worktree's volume (`ariel-os-build` for `main`, `ariel-os-build-<branch>` otherwise), downloads in `ariel-os-dl`, ccache in `ariel-os-ccache`; one build or boot test at a time on the PC (`os/README/build.md`) |

Experiments on the drm-shim: `RADV_DEBUG=... LD_PRELOAD=$ARIEL_DRM_SHIM AMDGPU_GPU_ID=gfx1013
./radv_draw_ref ...`, output to a mounted scratchpad volume.

Board (from the repository root, `.\ariel` on Windows, `./ariel` on Linux and macOS; host, user
and key come from the local `.env`):

```
ariel status [--wait]
ariel test <plan> [case ...] [--no-upload]
ariel report | logs | desktop
ariel sync [file] [--reboot] [--force]  # the last system built (or the file), to ArielOS on the pendrive
ariel update [--reboot] [--force]  # build from this folder, then sync; both refuse going backwards
ariel hot [--no-build | --restore] # ariel-run from this folder swapped on the running ArielOS (no image)
ariel hot --launcher [--no-build | --restore] # the launcher instead, restarted by PID 1
```

- **Booted in ArielOS** (`ARIEL_BC_USER=ariel`): `ariel test <plan> [case ...]` reads the system
  once and builds the cases' programs in `ariel-os-builder` with the image's toolchain (out of
  tree, the image's glibc checked), uploads only them, the plan and
  `tools/remote/ariel-run-os.sh`, runs that busybox runner and makes the report on the PC.
  `gfx-ok` cases only: kms, sudo, bash/python3 commands and `#!clock` are refused by name
  (`tools/README.md`, "The board booted in ArielOS"). `status`, `logs`, `desktop`, `off`: Bazzite
  only.

- To see the tail of a run use `| Select-Object -Last N`, **never `-First`**: it ends the
  pipeline early and kills the ssh session in the middle of the plan. A plan that needs the
  author (`ariel test` lists them) is run with no pipe at all: the sudo prompt and the
  countdown must show.
- There is no `bc250` alias in `~/.ssh/config`: direct ssh needs `-i` with the dedicated key
  and the host from `.env` (`-t` for sudo).
- Stopping and starting the desktop (`sudo systemctl stop sddm` / `start sddm`) is done by the
  author.
- Development aids (`ARIEL_SUBMIT_DUMP`, `ARIEL_FRAME_DUMP`, `--pad-control` for a title and the
  launcher, `ariel.py frame`, the `ARIEL_DIAG_HTILE`, `ARIEL_AUDIO_TRACE` and `ARIEL_MEMORY_LOG`
  switches, the `[gpu-alloc]` lines, an unfinished buffer's log): `docs/WORKFLOW/development-aids.md`.
