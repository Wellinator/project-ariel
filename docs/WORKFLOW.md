# Workflow: how work is done and checked in this project

Rules of conduct are in `CLAUDE.md`. This document is the how-to: where values come from, how a
result is compared with RADV, the tests and commands, the traps of the development machine, which
documents a step updates, and how parallel tracks share `main` and the board. It lives in the
parts below (split by subject, `docs/DOC-RULES.md`).

- [`docs/WORKFLOW/sources-and-radv-reference.md`](WORKFLOW/sources-and-radv-reference.md): Where values come from (the source of each register, packet, IOCTL), the reference is RADV itself (the comparison tools and the rules learned).
- [`docs/WORKFLOW/tests-and-commands.md`](WORKFLOW/tests-and-commands.md): Tests (plan modes, honest numbers, the shared monitor), Commands (the build, "The system check", coverage, the drm-shim, the board's `ariel` commands, booted in ArielOS).
- [`docs/WORKFLOW/development-aids.md`](WORKFLOW/development-aids.md): Development aids on the board: dumps, the pad channel, diagnosis switches.
- [`docs/WORKFLOW/machine-traps.md`](WORKFLOW/machine-traps.md): Traps of the development machine (Docker's memory and VM, Buildroot, PowerShell and Bash quoting, host python, the `ariel-dev` image's layers, plan lines).
- [`docs/WORKFLOW/keeping-documents-current.md`](WORKFLOW/keeping-documents-current.md): Keeping the documents current: the table of what each kind of change updates, then the hand-off.
- [`docs/WORKFLOW/parallel-tracks.md`](WORKFLOW/parallel-tracks.md): Parallel tracks (the table of tracks), "Rules for every track", landing on `main`, "Board sessions" (unattended runs, the author's batches, the board only moves forward), "Claims", local files, "A further track".
