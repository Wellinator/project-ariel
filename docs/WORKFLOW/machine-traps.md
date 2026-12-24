# Workflow: traps of the development machine

Part of [Workflow](../WORKFLOW.md), the how-to of the project.

## Traps of the development machine

- Docker Desktop's WSL2 VM grows to half the PC's RAM with file cache during a long build and
  keeps it (2026-11-10: VM 15.1 GB, Windows 1.8 GB free, the build itself 4.1 GiB). Long builds
  run under `docker run --memory` (the `os/` wrappers: `ARIEL_OS_MEM`, 8 GiB). To give the cache
  back at once: `docker run --rm --privileged debian:bookworm-20250203 sh -c 'sync; echo 3 >
  /proc/sys/vm/drop_caches'` (measured: VM 15.1 to 1.4 GB).
- Buildroot applies a kernel option it owns (`CONFIG_INITRAMFS_SOURCE` for
  `BR2_TARGET_ROOTFS_INITRAMFS`) only when it configures the kernel: a kernel tree configured
  before the option was chosen keeps building without it, silently (2026-11-10: an image whose
  kernel had no `/init`). `os/build.sh build` reconfigures in that case; `check-image.py` finds
  the cpio inside the kernel or fails.
- Never edit a bash script while it runs (a background `os/build.sh build`): bash reads the file
  as it goes, and after the running function returns it reads garbage at the old offset
  (2026-11-10: `syntax error`, `ly: command not found`, exit 2 after a good build). The same
  holds for `os/image/qemu-test.sh` while `os/build.sh test` runs: `os/` is mounted live.
- Docker Desktop's VM has no `/dev/kvm` (not even `--privileged`): QEMU there is TCG. QEMU 7.2's
  multi-threaded TCG panicked the image's kernel in 2 of 14 boots (`Oops: int3` at a static key
  being rewritten); `os/image/qemu-test.sh` runs TCG single-threaded (`os/README/kernel-image/image-and-boot-test.md`).
- From PowerShell, a bare `bash` can be WSL's `System32\bash.exe` (`execvpe(/bin/bash) failed`),
  not Git Bash: `os/build.ps1` finds Git Bash from `git`'s own path.
- `docker run` without `-i` gives a script piped to `bash -s` no stdin: it runs nothing and exits 0.

- Host python defaults to cp1252 and CRLF: always `open(p, encoding='utf-8', newline='')`, or
  use the editor tools. `.gitattributes` is LF everywhere except `*.ps1`.
- In a Bash heredoc a double backslash arrives as a single one, including `\n` inside Python
  and C strings and Windows paths in documents. Write any text containing a backslash with the
  file-editing tools only.
- PowerShell 5.1 strips inner double quotes when calling `ssh`: run ssh from Bash and feed the
  script through `bash -s`.
- A shell command with `rm` inside `bash -c` in docker, or one that rewrites a Makefile
  containing `rm -rf`, can be blocked by the safety check: avoid `rm` there and edit Makefiles
  with the editor tools.
- New binaries: add them to `.gitignore` **before** `git add -A`.
- Compiler outputs and references that the `ariel-dev` image cannot rebuild stay versioned:
  `tests/compute/aco/`, `tests/graphics/aco/`, `tests/graphics/radv_ref/`, `tests/graphics/desc_ref/`, `tests/perf/aco/`,
  `tools/shaderc/tests/gold/`, `shell/aco/`, `shell/font/` (the launcher's atlas: texc runs
  only in `ariel-mesa`, the fonts only in `ariel-dev`, so the atlas is made in two steps,
  `tools/fontc/README.md`; the HUD's table `hud.afn` needs `ariel-dev` only).
- `docker build` of `ariel-dev` reran its whole first `dnf` layer on 2026-11-11 (no cache): the
  packages can move to newer Fedora 44 updates. Compare `rpm -q gcc glibc libdrm llvm` with
  `ariel-mesa`'s base after a rebuild (equal that day).
- `system/libs/ssl.c` needs OpenSSL's headers: an `ariel-dev` image built before 2026-11-13 lacks
  them (`openssl/ssl.h: No such file`); rebuild it, the `openssl-devel` layer is the last one,
  so the ones above stay cached (they did on 2026-11-13: gcc, glibc, libdrm unchanged). Its
  `openssl-libs` must match the board's (3.5.9 both, 2026-11-13).
- `system/libs/http_xfer.c` needs nghttp2's headers (`nghttp2/nghttp2.h`, 2026-11-22): an
  `ariel-dev` image built before lacks them; rebuild it (`docker build -t ariel-dev:f44 --build-arg
  FEDORA_VERSION=44 docker/`), the `libnghttp2-devel` layer is the last one. On 2026-11-22 the
  rebuild pulled a newer `fedora:44` base, so no earlier layer was cached and the first `dnf` layer
  began again; the comparison two points above applies after such a rebuild.
- `espeak-ng`, libSceTextToSpeech2's engine (2026-12-01): an `ariel-dev` image built before lacks
  it; rebuild it as above, the `espeak-ng` layer is the last one (Fedora's 1.52.0-3.fc44, the
  version the system image builds; the Dockerfile installs `espeak-ng` without a version, so the
  match holds as checked on 2026-12-01 and a later `fedora:44` update can break it). The rebuild of 2026-12-01 pulled a newer `fedora:44` base again
  (every layer ran); `gcc`, `glibc`, `libdrm` and `llvm` unchanged (16.2.1-3, 2.43-9, 2.4.134-1,
  22.1.8-4). The same for `sqlite-devel` (the launcher's app.db, 2026-12-10, the last layer; the
  rebuild that day again ran every layer, the four packages unchanged).
- `python -I` importing `tools/asb_pack.py` creates `tools/__pycache__`: delete it before a
  commit.
- C: `printf` with a struct field initialized in the same expression has an undefined order;
  initialize first.
- Plan lines: the board runner splits them with `IFS='|' read`, so no `|` may appear inside a
  command (no pipe, no `||`): the rest of the command becomes the visual question and the runner
  waits at the board's keyboard. Use `if ...; then exit 3; fi`. `tools/plan_lint.py` checks every
  plan in `make -C tests/graphics check`.
