# Contributing to Ariel

Thank you for your interest in Ariel. This page explains how to report a problem, how to propose
a change, and the rules every change to this repository follows. Ariel has not had its first
public release yet, and it is kept by a small team on a single board, so please read the parts
that apply to you before you open an issue or a pull request.

## The limits that never move

These come before everything else. A contribution that breaks one is closed without review.

- **No game files, ever.** No dumps, executables, packages, keys, firmware, extracted shaders,
  title art or screenshots of a title, in a commit, an issue, a pull request or a linked
  archive. Ariel only runs games you own and dumped from your own console; what is published
  about titles is conclusions and statistics only (`docs/`, `research/`). The one exception is the
  author's (2026-12-20) and covers the project's website alone: pictures taken on the board, title
  art included ([`docs/SITE.md`](docs/SITE.md), "Images").
- **A commercial title is called by its letter.** Documents, code comments, paths under `private/`
  and commit messages say "title A", never the game's name or its id (`PPSA` or `CUSA` and five
  digits); a title with no letter is "a title", its id `<title id>`. Allowed: the four titles
  pictured on the website, named only there, in the site's documents and in `THIRD-PARTY.md`; an id
  that is part of a citation of another project's public note; made-up ids (`PPSA00001`) and the
  sample names that fill the launcher's tests and UI prototype; the title an issue is about.
- **No GPL code or data in the repository.** Ariel is MIT. Open-source emulators and other GPL
  projects may be read as evidence and cited (project, commit, file), but their code and their
  tables are never copied, ported or paraphrased line by line. Write it from the public sources
  instead. The system image bundles GPL programs (the kernel, some packages) as separate
  programs, which is a different case (`THIRD-PARTY.md`, "The system image").
- **Nothing invented.** Every register, PM4 packet, ioctl, field and layout comes from a public
  source, cited where it is used: Mesa (`src/amd`), the Linux kernel (`drivers/gpu/drm/amd`),
  LLVM, libdrm. When something is uncertain on the BC-250's GPU (gfx1013), say so in the code
  and leave a test ready for the board. Undocumented behaviour is observed and recorded, never
  assumed.

## Reporting a problem

A security problem is reported in private: [`SECURITY.md`](SECURITY.md).

1. When a title or the launcher stops on its error screen, choose **Save report**. The launcher
   writes a zip to `ARIEL-REPORTS` on the USB drive (`AR-<code>_<title id>_<time>.zip`). It holds
   the launcher's log, the boot and kernel logs and a short system summary. IP and MAC
   addresses, serial numbers and keys are removed before it is written; you can open the zip
   and read every file before you share it.
2. Open an issue on GitHub with one of its forms: **Problem report** (the launcher, the system,
   a pad, sound, the display, a USB drive) or **Title compatibility** (a title that does not
   start, stops or misbehaves). The form asks for:
   - what you did and what you expected;
   - the error code shown on screen (`AR-nnn`) and the report zip;
   - the image you run (Settings > System > About shows its commit);
   - your pad, display and USB drive, when the problem is about one of them.
3. Do not attach game files, frames of a title or anything taken out of a game (see above).

The meaning of each error code is in [`docs/ERROR-CODES.md`](docs/ERROR-CODES.md).

## Before you write code

- **Open an issue first** for anything larger than a small fix, so the work can be discussed
  before you spend time on it. Parts of the code are being worked on in parallel, and a library
  someone else is implementing is not touched until that work lands.
- **Read how the project decides things.** The order of the work and why:
  [`docs/ROADMAP.md`](docs/ROADMAP.md). What is open now: [`TODO.md`](TODO.md). What was decided:
  [`docs/DECISIONS.md`](docs/DECISIONS.md).
- **Closest to the PS5 wins.** When a design has options, the one closest to how the PS5 works
  comes first, with no extra abstraction or compatibility layer. That claim is checked against
  the evidence in [`docs/PS5-ALIGNMENT.md`](docs/PS5-ALIGNMENT.md), not asserted.

### Changes to the SDK's API go through a proposal

A change to a public header under `sdk/include/ariel/`, or to a contract between the runtime,
the launcher and the system, starts as a proposal: `sdk/PROPOSAL-<topic>.md`, in the format of
the approved ones in `sdk/`:

1. a title with the date, and a status line (`proposed`, later `approved <date>` with the
   options chosen);
2. **what is needed** and why;
3. **facts from the sources**, each one cited (file and line, commit, document);
4. **options**, numbered, each with its cost and how close it is to the PS5;
5. a **recommendation**;
6. **steps and checks**: each step buildable and testable on its own, each with its test and
   the control that proves the test sees the defect;
7. **to decide**: the questions left to the maintainer.

The code follows once the proposal is approved.

### PS5 libraries

Ariel answers a title's calls to the PS5's system libraries (`system/libs/`). Each library has
its specification in `research/<library>-spec.md`: its functions, the behaviour with its
sources, and its open points. When you implement a function:

- implement what the PS5 does, with a source for it; the import coverage table
  (`research/import-coverage.md`) classifies each function;
- **never stub a function just to get past it.** A function with no known behaviour keeps its
  named stop, so the gap stays visible. Where the console's answer offline is a known error
  code, return that code, with its source;
- update the library's `research/` specification in the same change.

## Setting up

You need Python 3.8+, OpenSSH, Git and Docker (or podman). From the repository root
(`.\ariel` on Windows, `./ariel` elsewhere):

```
ariel check     # every CPU-side check, in the project's container; no board needed
```

A board is not required to contribute: most of the code is checked on the PC. With a BC-250 of
your own, copy `.env.example` to `.env` (your board's address, user and key, which never leave
your machine) and see [`os/README/board.md`](os/README/board.md). Every command, the test plans
and the RADV reference tools are described in [`tools/README.md`](tools/README.md) and
[`docs/WORKFLOW/tests-and-commands.md`](docs/WORKFLOW/tests-and-commands.md).

## Rules for every change

### Code

- Each source file starts with its `SPDX-License-Identifier` line (`MIT` for Ariel's own code)
  and a short header saying what it is and which document or proposal it implements.
- Every value from a hardware or system source is cited at its use (`file:line` or the
  function, with the project and version).
- **RADV is the reference for the GPU.** What the SDK emits is compared with Mesa's RADV driver
  on the gfx1013 drm-shim: state register by register, descriptors bit for bit, shader code with
  its operands (`docs/WORKFLOW/sources-and-radv-reference.md`).
- Everything in the repository is in English (US): code, comments, program output, documents,
  commit messages.

### Tests

- Every change comes with a test, and every test has a **control**: a deliberate defect (a
  mutant, a wrong value) that the test is shown to catch. A test nobody has seen fail proves
  nothing.
- **Honest numbers.** A result states what was judged, what was not, and the tolerance with its
  derivation. Objective checks (readback, hashes, timestamps) come before visual answers.
- Before you open a pull request, run the full system check and say in the pull request that
  it passed:

  ```
  make -j8 -k -C system check CHECK_FORCE=1
  ```

  (inside the container; `ariel check` runs the rest).
- Board tests are optional for contributors. If your change affects what runs on the board and
  you could not test it there, say so; the maintainer runs it in the next board session.
  Never send a GPU test that could hang the board without saying so.

### Branches, tags and releases

- `main` is always stable. Work happens on a short branch named by its kind (`feat/<topic>`,
  `fix/<topic>`, `docs/<topic>`) and lands by pull request; long work uses `track/<name>`. A
  `release/<x.y>` branch exists only when an old version needs a fix. There is no `develop`.
- The maintainer makes the tags, after a test on the board: `v<version>` for a release,
  `daily-YYYY-MM-DD` for a daily build. A tag starts the build of the image
  ([`docs/RELEASE.md`](docs/RELEASE.md)); leave `etc/arielos-version` alone in a pull request.

### Commits and pull requests

- **Small steps.** Each commit builds and passes its tests on its own. One subject per pull
  request. The pull request's template carries the checklist of this section.
- **The message says what changed and what proved it**: the change, the test, its result and
  the controls seen.
- Fix review findings with new commits; do not force-push a branch under review.
- Keep the documents current **in the same change**: the table in
  [`docs/WORKFLOW/keeping-documents-current.md`](docs/WORKFLOW/keeping-documents-current.md)
  says which document follows which kind of change (a decision, a board fact, a deviation from
  the PS5, a library's behaviour).
- A document stays under 500 lines; a longer one is split by subject
  ([`docs/DOC-RULES.md`](docs/DOC-RULES.md)).

### Third-party material

Code or data from another project enters only under a permissive licence compatible with MIT
(MIT, BSD, ISC, zlib, Apache-2.0), copied unchanged or with each change marked, and with its
row in [`THIRD-PARTY.md`](THIRD-PARTY.md): the files, the source with its commit, and the
licence. Its licence text goes with it.

### The launcher's look

The system UI has its own design rules: [`PRODUCT.md`](PRODUCT.md) (users, screens, what the
renderer can draw, the brand) and [`DESIGN.md`](DESIGN.md) (tokens, components). New visual
effects are drawn on the GPU; the CPU only prepares data. A change to the look starts as an
issue with a picture of the proposed screen.

## License

Ariel is MIT-licensed ([`LICENSE`](LICENSE)). By contributing, you agree that your contribution
is licensed under the same terms. The name and the mark are the project's own
([`shell/design/brand/`](shell/design/brand/README.md)).
