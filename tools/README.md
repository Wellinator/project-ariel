# The command line and the LAN test bench

`ariel` is the project's one command line, on Windows, Linux and macOS (Python 3.8+, standard
library only; `tools/ariel.py`, the plan in `tools/PROPOSAL-cli.md`). Run it from the repository
root: `.\ariel` on Windows (PowerShell or cmd), `./ariel` on Linux and macOS. With no argument
in a terminal it shows a numbered menu.

The development machine builds, uploads, runs and collects. The BC-250 runs the tests and makes
the report.

```
PC (Windows, Linux, macOS)                   BC-250 (Bazzite)
ariel test hello
  ├─ build   (container ariel-dev:f<board Fedora version>)
  ├─ upload  (tar + scp → ~/ariel-lab/src, without .git/private/captures/PROJECT.md/.env)
  ├─ ssh -t ──────────────────────────────▶ tools/remote/ariel-run.sh hello
  │                                           ├─ sudo -v (once, only if the plan needs it)
  │                                           ├─ environment → env.md
  │                                           ├─ per test: output, dmesg, sensors, visual question
  │                                           ├─ stops/restores the graphical session ("kms" tests)
  │                                           └─ ariel-report.py → report.md + summary.json
  └─ fetch → captures\<run_id>\  + colour summary + junit.xml + report.md on the clipboard
```

**The board booted in ArielOS** (the project's Buildroot image, `os/`; SSH user `ariel`, which is
root). `ariel test` reads the board's system once (`/etc/os-release` `ID=buildroot` and
`/etc/arielos-login`) and takes this path instead. On Bazzite the build, the upload and the
runner are unchanged; the only additions are that one read-only probe before each `test` and,
when `tar -czf` fails on a download, a `tar -cf - | gzip` retry:

```
ariel test core-ctxstate readback
  ├─ refused by name first: a kms case, a command with sudo or bash/python3, #!clock (a later step)
  ├─ build   (container ariel-os-builder:2025.02.19, volumes ariel-os-build:/build read only and
  │           the tree at /src read only: sdk/ and the plan's area copied into the container's
  │           /tmp, every ./<area>/<program> the cases run remade (make -B) with the image's cross
  │           gcc and pkg-config; each checked x86-64 ELF needing no newer GLIBC_ symbol version
  │           than the image's libc.so.6; sdk/build and the area's ariel-dev binaries untouched)
  ├─ upload  (only the programs, the plan, tools/remote/ariel-run-os.sh, .ariel-commit
  │           → ~/ariel-lab/src, replaced whole)
  ├─ ssh -t ──────────────────────────────▶ sh tools/remote/ariel-run-os.sh core-ctxstate --only readback
  │                                           (busybox sh: the same plan semantics, timeouts
  │                                           124/137 and exit codes as ariel-run.sh; per case
  │                                           the dmesg lines new since it started)
  └─ fetch → captures\<run_id>\ ; report.md + summary.json made here (ariel-report.py, python -I -B)
```

The cases named after the plan (`--only` on the board) run in the **plan file's order**, not in
the order they are named: a plan whose header states runs orders its case lines to match, and
`tests/perf/plan_order.py` checks it (in `make -C tests/perf check` for the power plans).

ArielOS has no `timeout` applet, so the runner gives each case its own process group (`setsid`)
and a watchdog sends SIGTERM at the timeout and SIGKILL 5 s later, as GNU `timeout --kill-after=5`
(exit 124, or 137 when SIGKILL was needed). The home folder is in RAM: `~/ariel-lab` is gone after
a reboot. `ariel status` reads ArielOS's commit stamps (the image's, `ariel hot`'s, the launcher swap's,
`ariel-lab`'s; 2026-12-17); its other rows, `logs`, `desktop` and `off` still speak Bazzite only.
Its test, `tools/remote/ariel-run-os-test.sh` (run by `ariel check` when the image
`ariel-os-builder` exists), runs the runner under the image's own busybox in a chroot of the built
target on a synthetic plan (PASS, FAIL 3, TIMEOUT 124 and 137, a timed-out case's child killed,
UNVERIFIED, a malformed line, SKIP, `--only`, the kernel-log slice and its wrapped buffer,
`meta.env`, the refusals, a `mount` case not refused); `--control` plants three defects (the 124 mapping, the kernel-log
slice, the skip after a failure) and each must be seen.

## Commands

```
ariel                      a numbered menu of the actions below

Use the console
  ariel run                the console: the launcher with your titles
  ariel run demo           the launcher with the Triangle and the Cube only
  ariel run <sample>       one sample alone on screen: hello, triangle, cube, cubes

Develop
  ariel build [area]       build in the container (every area with no argument)
  ariel check              every CPU check, no board
  ariel test               list the plans: "runs on its own" and "needs you"
  ariel test <plan> [case ...]   run a plan, or only these cases
  ariel test --auto        every plan that runs on its own
  ariel report [run]       the latest report: colour summary, clipboard, junit.xml
  ariel dev [command]      a shell or a command in the container (--mesa: ariel-mesa)

The board
  ariel status [--wait]    connection, versions, sudo, image, the commits on the board; --wait: until it answers
  ariel ssh                a terminal on the board
  ariel desktop            give the board its graphical session back
  ariel logs               the kernel log of the boot that froze, and the devcoredump
  ariel off                power off and confirm it stopped
  ariel sync [file]        ArielOS on the pendrive replaced by the last system built; --reboot, --force
  ariel update             build ArielOS from this folder, then sync it; --reboot, --force
  ariel hot                ariel-run from this folder swapped on the running ArielOS, no image,
                           until its next boot; --no-build, --restore
  ariel hot --launcher     the launcher instead (os/build.sh hot-launcher), then ended so PID 1
                           starts the new one; refused while a title runs; --no-build, --restore
  ariel frame <sock>       the shown frame of a running ariel-run --pad-control, to a PNG
  ariel frames <dir>       the frames an ariel-run --pad-script run kept in /tmp/ariel-script-<pid>/,
                           to PNGs; the board's directory removed; --run, --scale
```

Options (before or after the command): `--board user@host`, `--no-upload` (run what is already
on the board), `--keep-going`, `--no-visual`, `--lead N` (the shared-monitor countdown, default
`ARIEL_KMS_LEAD`), `--ci`, `--no-clipboard`, `--no-color`. `ariel <command> --help` for one.

- **`ariel run`** names existing plan cases (`RUN_SHORTCUTS` in `tools/ariel.py`): the console is
  `shell-kms` / `launcher-play`, the demo `shell-kms` / `launcher`, `hello` is `hello` / `full`,
  `triangle` and `cube` are `graphics-kms`, `cubes` is `perf-kms` / `cubes-kms-4096`. All use the
  screen and sudo: run them in your own window, with no pipe.
- **"Needs you"** is read from the plan: a `kms` line, a command with `sudo`, `#!clock`, or
  `#!attended <why>` (no screen and no sudo, yet someone must be at the board: the titles, the
  compute queues, audio, the pad). `--auto` and `--ci` never run those.
- **Exit codes:** 0 passed (PARTIAL included), 1 a test, check or build failed, 2 usage or
  configuration, 3 the board does not answer, 4 the board stopped answering during a run.
- **`--ci`** (or `CI=true`): no menu, no question, no clipboard, no colour; the visual questions
  are skipped and those cases are UNVERIFIED, not PASS. For GitHub Actions later: `ariel check`
  on a hosted runner; the board only from a self-hosted runner the author sets up.
- **`tools/claims.py`**: which track is implementing which library (`docs/WORKFLOW/parallel-tracks.md`, "Parallel
  tracks", "Claims"); its claims file is `private/coverage/claims.tsv`, shared by the worktrees.
  `tools/claims_test.py` (14 checks on a temporary file) and its `--control`, which accepts an
  overlapping claim and must make the checks fail.
- **`tools/shader_bvh_scan.py`**: counts the hardware ray tracing instructions
  (`image_bvh_intersect_ray` / `image_bvh64_intersect_ray`, MIMG 0xe6 / 0xe7) in every shader
  program a title's files hold (AMDGPU ELFs, or Agc headers with the code beside them), by
  disassembly (llvm-mc gfx1013) and by a raw dword scan; counts only, never code. Run in
  `ariel-mesa:26.2.6-f44`; `--control` plants one instruction per file and both counts must see it.
- **`ariel check`**: `plan_lint` and its self-test, `tools/ariel_test.py`, `tools/claims_test.py`
  and `tools/pkg/pkgread_test.py` (the package reader, `tools/pkg/README.md`), each with its control, `tools/remote/ariel-run-os-test.sh` and its control (when the image
  `ariel-os-builder` exists), a build of every area,
  `make check` in `sdk`, `system`, `shell`, `tests/{agc,graphics,loader,perf}`,
  `tools/radv-compare`, `make test` in `tools/fontc` (ariel-dev); `make test` and `make radv-cmp`
  in `tools/shaderc`, `make test` in `tools/texc` (ariel-mesa, built on first use, ~6 min).

**If the board freezes** (SSH drops in the middle of a test; exit 4):

```
# reset the BC-250 if it does not come back by itself
ariel status --wait     # wait for SSH to come back
ariel logs              # kernel log of the boot that froze + devcoredump
ariel desktop           # if the graphical session did not come back
```

**To power the board off** (busybox `poweroff` over SSH as the image's login, no sudo; PID 1 stops the launcher, SSH and the mounts first; the command then confirms
the board stops answering, or fails after 60 s): `ariel off`.

**To try a `system/` change on the board** (`ariel hot`, the development default since
2026-11-24; `os/README/board.md`, "Hot swap of ariel-run"): `os/build.sh hot` builds only
`ariel-run`, `nid_names.tsv` and the titles' option files by the image's own recipe into `os/out/hot/` (with `SHA256SUMS`,
`captures/os-hot.log`), then one SSH session swaps them on the board; no image, no reboot.
`--no-build` sends the last build, `--restore` puts the image's files back (each step checked; the board names the commit swapped in before, and its final SHA-256 are compared with what was sent). A title running on the
board: exit 2, nothing swapped. Checks: `tools/ariel_test.py` `test_hot` runs the board's script
in a real `sh` on a fake tree (a title running, a wrong hash, a second swap, the restore). The
launcher's program is swapped the same way by `ariel hot --launcher` (`os/README/board.md`, "Hot
swap of the launcher"; checks: `test_hot_launcher`, PID 1 simulated).

**To update ArielOS on the pendrive** (the board booted from it; `os/README/boot-system.md`,
"Updating the system without writing the pendrive"): `ariel sync` sends a system already built,
`ariel update` builds this folder and then syncs. They are the commands that talk to the image
and not to Bazzite.

- **What it sends** (`ariel sync`): with no argument, the last system built: the newest
  `os/out/arielos-*.efi` (by its write time) of this folder and of the repository's other
  worktrees (`git worktree list`), since the image is built in one folder and the command may run
  in another. It builds nothing, and prints the file's path, size, write time, SHA-256 and commit
  before sending. `ariel sync <file>` sends that file as it is (after the forward check). The CJK fonts are inside it.
- **`ariel update`** runs `os/build.sh build` on this folder (Docker; Git Bash on Windows), then
  syncs `os/out/arielos-<version>.efi` of this folder; a `-dirty` folder is refused before the
  build. It takes no file. A failed build exits 1 and the board is not touched.
- **The board only moves forward** (`docs/DECISIONS.md` 2026-12-17, step B). The board's script
  first prints the board's `/etc/arielos-commit`, then waits for `go` before the file (anything
  else: exit 94, nothing received). Refused, exit 1, nothing sent: an image with no stamp beside
  it (`arielos-<version>.commit`, `os/build.sh`), a `-dirty` one, or one lacking a non-merge commit
  the board ran that landed on `main` (`git merge-base --is-ancestor`, else any commit of `git log
  --no-merges <board> --not <image>` reachable from `main`, in the image's repository; no `main`
  branch or a commit unknown there: refused). The others, never landed (a batch track that failed),
  are dropped with a warning naming them. The same commit is accepted. The refusal names both
  commits, why (up to 5 landed commits), and the way on: build from current `main`, or `--force`
  (said in one line). A board with no stamp (before 2026-12-17) is accepted with a warning.
- **Progress**: the build shows a spinner, the time and Buildroot's last `>>> ` line (whole output
  in `captures/os-build.log`; a failure prints its last 30 lines). The transfer's bar (%, MB,
  MB/s) starts once the board's script is ready, never over a password prompt; it counts bytes
  handed to `ssh`, `ariel-update`'s lines confirm. Not a terminal, or `--ci`: no redraw, one line
  at 25/50/75/100 %.
- **Before any SSH**: the file must start with `MZ` and hash to the build's `.sha256` when one is
  beside it; that SHA-256 is the one `ariel-update` checks on the board (it covers the transfer).
- **The address**: `ARIEL_BC_HOST` of this folder's `.env` (else the first other worktree's).
- **The login**: the image's user (`etc/arielos-login`) on `ARIEL_BC_HOST`, by `ARIEL_BC_KEY` when
  the pendrive's `ARIEL/authorized_keys` holds it (the board's case since 2026-11-28, `ssh -v`: no
  prompt), else the default password, asked once here (`--ci` never asks). Host key entry
  `<host>.ariel` (`HostKeyAlias`), accepted at first contact; a pendrive written again: `ssh-keygen -R <host>.ariel`.
- **One SSH session**: the file goes on its standard input to the board's `/tmp` (RAM), then
  `ariel-update` runs there and its lines show here. The verdict is `ariel-update`'s own last line
  (`done:`, or `nothing to do:` when the pendrive already holds that system), not only its exit
  code: a session cut after `done:` (by `--reboot`, or lost) is still a swap. Exit 0 swapped or
  nothing to do; 1 refused (the old system in place; also in a new system's first minute, before it is
  marked good), a board with no `ariel-update` (Bazzite,
  or an image older than 2026-11-22) or the board's script not started (nothing sent); 2 a bad
  file or nothing built; 3 no SSH session (nothing sent); 4 the session lost during the transfer
  or the swap, before `done:` (run `sync` again: a cut update leaves the running system as the one that starts).
- **The new system starts at the next boot from the pendrive.** `--reboot` reboots the board
  after the swap; the pendrive is first in the firmware's boot order (set in the BIOS by the
  author, 2026-11-28), so a reboot, a power-on or a smart-plug power cycle boots it with no
  menu.
- CPU checks in `tools/ariel_test.py` (`test_update` with ssh and the build replaced, the forward
  check on a temporary repository; `test_update_script_sh`; `test_progress`), each with a control.

The old entry point, `.\tools\ariel.ps1 <old command>`, still works: it maps the old names
(`check`, `fetch`, `wait`, `postmortem`, `restore`, `shell`, `poweroff`, `-Only`, `-NoDeploy`) to
the new ones and prints the new form.

## Prerequisites

- **Python 3.8+**: Windows `py` or `python`, Linux and macOS `python3`.
- **OpenSSH** (`ssh`, `scp`): built into Windows 10+, Linux and macOS.
- **A container engine**: Docker Desktop on Windows and macOS, podman or docker on Linux. The
  images are Fedora x86_64; on an Apple Silicon Mac they run emulated (slower), with
  `--platform linux/amd64` added by `ariel`. The image for the board's Fedora version is created
  on the first build.
- **The board's address in `.env`** (never versioned, never uploaded):
  ```
  cp .env.example .env     # then fill in ARIEL_BC_HOST, ARIEL_BC_USER (and PORT / KEY if needed)
  ```
  Precedence: `--board user@ip` > process environment variables > `.env` > the `bc250` alias in
  `~/.ssh/config`. `ariel status` prints which one was used.
- **Key** authentication (the commands that read the board use BatchMode, so password logins
  fail by design).
- Persistent journal on the board, for `ariel logs` (the Fedora default).
- Optional, the clipboard: Windows `clip`, macOS `pbcopy`, Linux `wl-copy`, `xclip` or `xsel`.
- Optional, `ariel` by name from any folder (it always works on its own repository, wherever it
  is called from):
  - Windows: put the repository root on the user `PATH` (PowerShell, once, then open a new
    terminal): `[Environment]::SetEnvironmentVariable("Path", [Environment]::GetEnvironmentVariable("Path", "User") + ";<repository root>", "User")`.
    `ariel` then runs `ariel.cmd`.
  - Linux and macOS: a link in a `PATH` folder, from the repository root:
    `mkdir -p ~/.local/bin && ln -s "$PWD/ariel" ~/.local/bin/ariel`. `./ariel` follows the
    link. If `~/.local/bin` is not on `PATH` (macOS by default), add
    `export PATH="$HOME/.local/bin:$PATH"` to `~/.zshrc` or `~/.bashrc`.

## What to send for analysis

The run's `report.md`, copied to the clipboard at the end of every test. It contains the
summary, the automatic diagnosis (hang, VM fault with the address compared to the program's VAs,
DRM master, readback, etc.), the extracted facts (`[gpu]`, `[kms]`, `[time]`...), the environment
and, per test, the filtered output and dmesg. The full files stay in `captures\<run_id>\tests\`;
`captures\<run_id>\junit.xml` is the same run as JUnit.

## Test plans

`tests/plans/<area>.tests`, one line per test. An area may have extra plans named
`tests/plans/<area>-<variant>.tests` (e.g. `core-kms`, the tests that need the screen). A plan
builds its area's folder before the run (`PLAN_DIRS` in `tools/ariel.py`):

| Area | Folder | Area | Folder |
|---|---|---|---|
| `hello` | `samples/hello/` | `agc` | `tests/agc/` |
| `core` | `tests/core/` | `loader` | `tests/loader/` |
| `compute` | `tests/compute/` | `radv` | `tools/radv-compare/` |
| `graphics` | `tests/graphics/` | `shell` | `shell/` |
| `perf` | `tests/perf/` | `system`, `tools` | `system/`, `tools/` |

```
name | mode | timeout_s | command | visual question (optional)
#!exit 2 = meaning of the exit code (shown in the report)
#!attended why someone must be at the board (no screen, no sudo; ariel test lists it as "needs you")
```

- `gfx-ok`: runs with the graphical session active.
- `kms`: the runner runs `systemctl isolate multi-user.target` first and restores
  the session at the end, even if a test fails or is interrupted.
- A visual answer of "n" fails the test and asks you to describe what you saw; "u" (unsure) and
  a question nobody was asked (`--no-visual`, `--ci`) make the test UNVERIFIED.
- `#!clock MHZ`: the runner locks the GPU clock before the first test and restores it on every
  exit (`tools/remote/ariel-clock.sh`, sudo; `tests/perf/README/timestamps-telemetry-clock.md`).
- Each command sees `ARIEL_TESTS_DIR`, the run's `tests/` folder: a test writes its own files
  there (a CSV: `"$ARIEL_TESTS_DIR/<test>.csv"`) and they come back with the run.

`tools/remote/storage-move.sh` moves the board's title folders into the system root once
(`sdk/PROPOSAL-storage-layout.md`, point 6): a dry run by default, `--apply` to do it, no sudo,
nothing deleted, every destination checked before the first move. Run by the author on the board.
Its test, `bash tools/remote/storage-move-test.sh` (in `ariel-dev` or on the board), builds a
synthetic tree of the board's shape and checks the dry run, the move, the links, a second run and
a `/data` name clash (the controls).

For new areas, print tagged lines (`[gpu]`, `[time]`, ...) from the program:
they automatically show up under "Facts extracted from the output".

## The GPU's metrics table (`pm_metrics_read.py`)

`python3 -I tools/pm_metrics_read.py [PATH]` reads the firmware's whole metrics table from the
`pm_metrics` sysfs file (the first `/sys/class/drm/card*/device/pm_metrics`, or PATH, a file or
a saved copy) and prints every field of both halves (`Current`, `Average`) with the unit the
kernel's header gives, and the sample window (`SampleStartTime`, `SampleStopTime`, `Accnt`, raw).
Read only, no root. The file exists only on an image built with the kernel patch
`os/br2-external/patches/linux/0001-*.patch` (`sdk/PROPOSAL-power-telemetry.md`, 1A;
`os/README/kernel-image/kernel-patches.md`, "The kernel patches"); each read is one firmware transfer and may
close the `Average` window for every other reader. The layout and its sources are in the
script's docstring (`amdgpu_pmmetrics_header`, `include/kgd_pp_interface.h` lines 1596-1602;
`SmuMetrics_t`, `smu11_driver_if_cyan_skillfish.h` lines 39-77). Refused with exit 2: a short
read, an MP1 version other than 11.0.8 (another chip, or a byte-swapped header), a
`structure_size` other than 260, bytes past it.

`--selftest` (run by `make -C tests/perf check`): the offsets against the header's (`Power` at
96, `CurrentSocketPower` at 104, `Average` at 116, the window at 232), a synthetic table parsed
against bytes poked at those offsets, and seven controls, each refused for its own reason; each
check was removed once by hand (2026-11-27) and its control then failed. Not run on the board.

## The virtual clock for board-free tests (`system/libs/vclock.c`)

A library whose logic is judged by time (`system/libs/videoout.c`, `kernel_equeue.c`) reads,
sleeps, waits, wakes and starts threads only through `system/libs/clock_seam.h`. In every real
build those calls are the POSIX ones. A test built with `-DARIEL_VCLOCK` links `libs/vclock.c`
and, after `vclock_install(start_ns)`, runs them on virtual time, so a host scheduler stall can
no longer fail a timing check (`system/test_vclock` and, since step S3, `system/test_videoout`;
before the install the calls stay real).

- Every thread the clock counts is registered: the installing thread and each one started by
  `clk_thread_create`. A registered thread holds the baton, waits for it in a ready queue, or is
  parked (a `clk_sleep_*`, a `clk_cond_*wait`, a `clk_thread_join`).
- The baton: at most one registered thread runs its own code at a time. It gives the baton up
  only in a park or by ending (a signal, a broadcast or a thread start does not yield). The baton
  goes to the head of the ready queue, a FIFO of wake events: a new thread at its creation, a
  broadcast's wakees in their park order, a join's waiters when the thread ends, a deadline's
  waiter when it fires. A woken condition wait takes its mutex back after the baton. A signal
  wakes every waiter (every waiter re-checks its predicate). A wake that bypasses the seam (a raw
  `pthread_cond_signal`) wakes nobody.
- Time moves only when the baton is free and nobody is ready: to the earliest deadline (ties by
  park order), and that one waiter gets the baton. A thread blocked in anything real (a mutex,
  I/O, a stall) keeps the baton, so nothing else runs and time does not move.
- What is guaranteed: when registered threads interact only through the seam and through mutexes
  not held across a park, and no unregistered thread wakes a registered one, every run gives the
  same order of seam calls at the same virtual times. Not ordered: wakes and thread starts from
  unregistered threads, what real I/O returns.
- So a registered thread never waits for real for another registered thread (a raw `usleep` or
  real-clock poll, a spin on a flag, a pipe read, a raw condition variable or join): with the
  baton held the other cannot run, a deadlock ended by the "stuck" abort. Fakes a library calls
  wait through the seam too. An unregistered thread is never the only source of a wake: all
  registered threads parked with no deadline aborts at once as "virtual deadlock".
- A mutex held across a park freezes the clock: the holder of the baton blocks on it for real
  and the run ends as "stuck". `vclock_watch_mutex` catches it at the park instead (also a mutex
  locked before a `fork` by the forking thread). A test on the virtual clock watches every mutex
  of the library it judges: `test_videoout` watches `videoout.c`'s `g_lock` and `g_held_mu`
  (`ariel_videoout_vclock_watch()`), `kernel_equeue.c`'s `g_reg` and each queue's own mutex
  (`ariel_equeue_vclock_watch()`; a watched queue is never deleted), hooks built under
  `ARIEL_VCLOCK` only.
- It aborts, printing every registered thread with its state, call site and deadline: every
  thread parked with no deadline (virtual deadlock); no seam call for 30 real seconds while a
  thread runs or waits for the baton (stuck); a deadline more than 300 virtual seconds after the
  install (runaway); a park from a thread the clock does not know; a park holding a watched mutex;
  a count below zero. `vclock_limits` shortens the two limits for a test. The abort is made with
  the clock's lock held. A parked thread cannot be cancelled.
- `fork`: the child keeps the virtual time and only the forking thread; the ready queue is
  emptied. `clk_tsc()` is the virtual time at `CLK_VTSC_HZ`.

`system/test_vclock` (in `make -C system check`) checks it, each check with a control: the same
event log with and without 300 + 200 ms real stalls (on the real clock the log differs), six
wakees of one broadcast fired in their park order with and without a real stall, a timed wait's
timeout and wake at exact virtual times, the deadlock, stuck, runaway, unregistered and
watched-mutex aborts (one across a fork), the fork, 1000 sleeps with no leak, the virtual counter;
and `VCLOCK_MUTATION` 1 to 5 (a wakee queued after its mutex, equal deadlines fired together, no
fork reset, wakees without the baton, sleeps rounded to microseconds) must each fail their check.

`system/test_videoout` runs on it: `vclock_install()` first in `main`, every wait of the test and
of its fake display (the modeset's time, the EBUSY flip's timeout, a dispatch's timeout) through
the seam, the process time and its counter (`CLK_VTSC_HZ`) the virtual clock. The fake's page
flip lands at the next 60 Hz vblank after its commit (an event at once cost no virtual time, and
the loops bounded by time never ended). A parent blocked in `read()` / `waitpid()` on a child
holds its baton for real, which is allowed: the child is another process with its own clock (from
the parent's time) and a `SIGALRM` backstop (60 s) until its watchdog starts. In the test,
`stall_checks()` stalls the flip worker for real for 300 ms (a raw `nanosleep` syscall in the fake
flip op) and the ebusy case's whole log must stay byte-identical; the control makes the same stall
through the seam and must change it. `make -C system check` runs the test twice and diffs the
two logs after removing the `[call]` lines with a stack pointer (`0x7f...`, ASLR) and the frame
dump's two lines (a `mkdtemp` directory); a difference fails the check (its control: one
timing line changed must be seen). Real timing is judged on the board only.

## The direct-memory tables (`system/libs/kd_rbtree.h`, `kd_blocks.h`, `kd_maps.h`)

The ordered tree under `kernel_direct.c`'s allocations and mapping records, with its tests, costs and
controls: [README/direct-memory-tables.md](README/direct-memory-tables.md).

## A title's option file (`title_options.py`)

How patches work and how to make one: [`docs/TITLE-PATCHES.md`](../docs/TITLE-PATCHES.md).

`sdk/PROPOSAL-title-speed-options.md`. Checks a file of `system/title-options/` with the same rules as the runtime's reader
(`system/loader/option_file.c`):

    python -I tools/title_options.py check system/title-options/<title id>.json --title-dir <the title's folder>

With `--title-dir` it also compares the hashes and the title's version (`game`, param.json's `contentVersion`), checks that each address is inside a module loaded at the
start and not on a relocation, the loader's tables or the process parameters, and prints the bytes there now (do not
publish them). `migrate` brings files to the current format. Tests: `make -C system check-title-options`; the
writes in memory (`system/loader/option_load.c`): `tools/title_option_load_test.py`, `make -C system check-option-load`;
what the launcher is told of them, with the launcher's own code: `tools/title_option_answer_test.py`, `make -C shell check-title-answer`.
