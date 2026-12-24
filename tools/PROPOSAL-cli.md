# Proposal: one cross-platform command line, `ariel`

Status: **approved 2026-11-16** (the author: the vocabulary below, Python, the CI points; "Prossiga
com a documentação e criação da CLI com python, implemente o plano primeiro e a implementação
depois"). Not an SDK API change: the test bench only.

## Facts

- The bench is `tools/ariel.ps1` (350 lines, Windows PowerShell 5.1) plus `scripts/dev.ps1` /
  `scripts/dev.sh` (the container) and `scripts/load-env.ps1` (`.env`). The board side is bash and
  Python (`tools/remote/ariel-run.sh`, `ariel-report.py`) and does not change its interface.
- Running something means knowing a plan and a case: the console is
  `test shell-kms -Only launcher-play`. Internal steps (`deploy`, `fetch`) and jargon
  (`postmortem`, `restore`) are commands of their own.
- The repository already needs Python 3 (`tools/plan_lint.py`, `tools/shaderc/radv_cmp.py`,
  `tools/shaderc/board_cmp.py`, the board's `ariel-report.py`). `ssh`, `scp` and `tar` ship with
  Windows 10+, Linux and macOS; Docker Desktop runs on Windows and macOS, podman or docker on Linux.
- The containers are Fedora x86_64 (`docker/Dockerfile`, `docker/mesa/`). On an Apple Silicon Mac
  Docker emulates them (`--platform linux/amd64`): it works, slower.
- With no terminal or with `--no-visual`, `ariel-run.sh` marks a test with a visual question
  PASS although nobody looked (`tools/remote/ariel-run.sh`, the answer loop). The report already
  has the status for it, UNVERIFIED ("program OK, nobody confirmed the screen"; `ariel-report.py`
  counts it as PARTIAL).

## Options

1. **Python 3, standard library only** (recommended): one program on every system, no new
   dependency; the model of `idf.py` (ESP-IDF) and `west` (Zephyr), board tools in Python.
2. PowerShell 7 on every system: rarely installed on Linux and macOS.
3. bash: Windows needs Git Bash or WSL; macOS ships bash 3.2.
4. A compiled binary (Go, Rust): a toolchain for ~600 lines.

## The command line (option 1)

```
ariel                      a numbered menu of the actions below (an interactive terminal only)

Use the console
  ariel run                the console: the launcher with your titles
  ariel run demo           the launcher with the Triangle and the Cube only
  ariel run <sample>       one sample alone on screen: hello, triangle, cube, cubes

Develop
  ariel build [area]       build in the container (every area with no argument)
  ariel check              every CPU check, no board (the CI job)
  ariel test               list the plans: "runs on its own" and "needs you"
  ariel test <plan> [case ...]   run a plan, or only these cases
  ariel test --auto        every plan that runs on its own
  ariel report [run]       the latest report: colour summary, clipboard, junit.xml
  ariel dev [command]      a shell or a command in the container (--mesa: ariel-mesa)

The board
  ariel status [--wait]    connection, versions, sudo, image; --wait: until it answers
  ariel ssh                a terminal on the board
  ariel desktop            give the board its graphical session back
  ariel logs               the kernel log of the boot that froze, and the devcoredump
  ariel off                power off and confirm it stopped
```

Options: `--board user@host`, `--no-upload` (rerun what is on the board), `--keep-going`,
`--no-visual`, `--lead N` (the shared-monitor countdown, default `ARIEL_KMS_LEAD`), `--ci`,
`--no-clipboard`, `--no-color`.

- **"Needs you"** is read from the plan: a `kms` line, a command with `sudo`, or `#!clock`. Every
  other plan runs on its own. `ariel run` and a plan that needs the author say so before they
  start ("stops the board's graphical session and asks for sudo") and never filter the output.
- **The `run` shortcuts** are one table in the program that names existing plan cases; the plans
  stay the only source of the commands.
- **The area → folder table** (`$PlanDirs`) moves into the program unchanged.

## Automation (GitHub Actions later)

- `--ci`, or `CI=true` in the environment: no menu, no question, no clipboard, no colour; the
  visual questions are skipped and those tests are UNVERIFIED, not PASS; a plan that needs the
  author is refused (exit 2).
- The runner change this needs: with the questions off or no terminal, a test that has a visual
  question is UNVERIFIED (today PASS). An honest number, the status the report already knows.
- Exit codes: 0 passed (PARTIAL included, with a warning), 1 a test, check or build failed,
  2 usage or configuration, 3 the board does not answer, 4 the board stopped answering during a
  run (it probably froze).
- Every fetched run gets `captures/<run>/junit.xml` from its `summary.json` (GitHub shows JUnit as
  a test list).
- Not in this step: the workflow file. Level 1 (`ariel check` on `ubuntu-latest`, the images on
  GHCR) can come with the publication; a self-hosted runner for the board needs the author's
  decisions (fork PRs never, a reset path, passwordless sudo) and never touches `private/`.

## Files

| File | What |
|---|---|
| `tools/ariel.py` | the program |
| `tools/ariel_test.py` | its CPU tests (arguments, `.env`, plan classes, shortcuts, junit, exit codes) |
| `ariel`, `ariel.cmd` | launchers at the root: `./ariel` (Linux, macOS), `ariel` / `.\ariel` (Windows) |
| `tools/ariel.ps1` | kept as a shim: the old names call the new program and print the new form |
| `scripts/dev.ps1`, `scripts/dev.sh` | kept; `ariel dev` does the same |
| `tools/remote/ariel-run.sh` | the UNVERIFIED change above |

## Old → new

| Before | Now |
|---|---|
| `test shell-kms -Only launcher-play` | `ariel run` |
| `test shell-kms -Only launcher` | `ariel run demo` |
| `test graphics -Only a,b` | `ariel test graphics a b` |
| `test X -NoDeploy` | `ariel test X --no-upload` |
| `check` | `ariel status` |
| `wait` | `ariel status --wait` |
| `fetch` | `ariel report` |
| `postmortem` | `ariel logs` |
| `restore` | `ariel desktop` |
| `shell` | `ariel ssh` |
| `poweroff` | `ariel off` |
| `build X`, `deploy` | `ariel build X`; uploading is part of `test` and `run` |
| `scripts\dev.ps1 ...` | `ariel dev ...` |

## Tests

- `tools/ariel_test.py` on the CPU (Windows, and Linux in `ariel-dev`), with controls: a plan with
  a `kms` line must class "needs you", an unknown command must exit 2.
- On the board (gfx-ok, run directly): `ariel status`, `ariel test core`, `ariel report`,
  `ariel test core --no-upload` and one case; the old `ariel.ps1 test core` through the shim.
- Linux end to end: the program on the board itself against `localhost` is not the target use;
  inside `ariel-dev`, `ariel check` and `ariel test` (listing) run.
- macOS: written for it, not run here; the first use on a Mac is its test.
- The author (screen, sudo): `ariel run demo` and `ariel run`.
