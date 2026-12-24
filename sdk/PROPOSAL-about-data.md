# Proposal: the About page's data and the licence texts in the image (2026-12-19)

Status: **approved 2026-12-19** ("Prossiga": 1A, 2A, 3A, 4A, 5A; point 6: main swaps the include in `shell/launcher/about_screen.h`, with a note to the UI track). **Step 1 (the build side) done 2026-12-19** (review PASS, its minors fixed): `make legal-info` before the image, `about-licences.sh` installs 29 entries (7 of Ariel's: three more than point 2 listed, OpenAGC Apache-2.0, Chromium and libopus BSD-3), 754,214 bytes of text (762,880 in the initramfs), selftest 26 with its controls; the font's OFL text from notofonts (the Noto Sans rpm carries only the Apache file). **Step 2 (the header) done on the CPU 2026-12-19, review pending**: `shell/launcher/about.h`, the include swapped, `about_data_test` with 5 controls (`shell/README.md`, "The About data from the image"); a licence over 31 bytes cut at the last whole ", " item with "…" (DECISIONS 2026-12-19). Step 3 (the board) is next. The fourth item of `main`'s order for the
first public release (`docs/ROADMAP.md`, "Main's order for the release"); it blocks the public
release, because the image carries GPL software and the notices must ship with it. The UI track
drew the page from a stand-in (`shell/launcher/about_standin.h`); this proposal is the data behind
it. No SDK API changes: the data is the launcher's and the image's.

## What is needed

Settings > System shows "Software" = "ArielOS · <version>", "Contributors", "Source code" and an
"Open-source software" list whose rows open a licence text (`TODO/part1-phase7-ui-design-b.md:261-295`,
the author's choices of 2026-12-19). The UI reads `struct about_data` once at the start through
`about_data_read()`: `version`, the contributors (`contrib`, `ncontrib`: a name and a role each; until
2026-12-22 one name, `created_by`, point 6), `repo`, and up to 64 entries of `name`, `licence` (a short
name, SPDX where one exists) and `path` (an absolute plain-text file in the image). Today those texts
exist only on the build side.

## Facts from the sources

Level 1 (the project's own files) unless marked.

| Fact | Source |
|---|---|
| The image's version is a file in the overlay, `0.4-dev`; the commit it was built from is stamped at build time in `/etc/arielos-commit` (`git describe --always --dirty`, never empty: the build fails without it) | `os/br2-external/board/arielos/rootfs-overlay/etc/arielos-version`; `os/br2-external/board/arielos/commit-stamp.sh:1-23` |
| The whole user space is the kernel's initramfs, so every file in the image is held in RAM | `os/br2-external/configs/arielos_defconfig:63-64` |
| Every Buildroot package declares `<PKG>_LICENSE` and `<PKG>_LICENSE_FILES`; Ariel's own packages too (MIT; FFmpeg LGPL-2.1+ built with `--disable-gpl`; eSpeak NG GPL-3.0+; the firmware's AMD and Realtek licences; the font OFL-1.1) | `os/br2-external/package/ariel-*/ariel-*.mk` (e.g. `ariel-ffmpeg.mk:17-18, 28`, `ariel-espeak-ng.mk:23-24`, `ariel-firmware.mk:14-16`, `ariel-font.mk:16`) |
| Buildroot's `make legal-info` writes, for every package, a manifest row (package, version, licence, licence files) and copies its licence files into `legal-info/licenses/<package>-<version>/`; it also collects the sources. It does not put anything in the target | Buildroot manual, "Legal notice and licensing" (level 2: the tool's own documentation; checked against the build volume's `/opt/buildroot` in step 1) |
| Already decided: "Each release carries, next to the image, the corresponding source and licence texts that Buildroot's `make legal-info` collects" | `THIRD-PARTY.md`, "The system image" |
| Material copied into the repository that ships inside Ariel's own programs: LibAtrac9 (`system/libs/libatrac9/LICENSE`), vgmstream's ATRAC9 decoder (`system/libs/vgm_atrac9/COPYING`), the atlases rendered from Noto Sans (OFL-1.1); Ariel itself is MIT (`LICENSE`) | `THIRD-PARTY.md:9-16` |
| `shell/font/OFL.txt`, installed by the launcher's package as the font's licence, holds the **Apache License 2.0** text: `tools/fontc/Makefile:29, 84` copies `/usr/share/licenses/google-noto-fonts-common/LICENSE` into it. The font package says OFL-1.1 | `shell/font/OFL.txt:1-3`; `os/br2-external/package/ariel-font/ariel-font.mk:16`; found by the UI track |
| The repository is `github.com/Wellinator/project-ariel`; "Created by" = "Wellinator" | the author's answers of 2026-12-19, `TODO/part1-phase7-ui-design-b.md:270-272` |

## Options

### 1. Where the Buildroot packages' licence texts come from

| | Model | Note |
|---|---|---|
| **A** (recommended) | `os/build.sh` runs `make legal-info` before the image's own `make`; `post-build.sh` copies each **target** package's licence files from `legal-info/licenses/` into `/usr/share/licenses/<package>/` and writes the list (`/usr/share/arielos/about/projects`, one line per package: name, licence, path). Host packages are left out (they are not in the image) | Buildroot's own data, the same that ships next to the image, so the two cannot disagree; a package added later is listed without anyone editing a list |
| B | A list kept by hand in the repository, with the texts copied into it | Drifts from the image at the first package change; texts copied into an MIT repository |

### 2. Ariel's own entries

**A** (recommended): a short versioned list in the overlay (Ariel itself MIT; LibAtrac9; vgmstream's
ATRAC9 decoder; Noto Sans), its texts installed from the repository's own files
(`LICENSE`, `system/libs/libatrac9/LICENSE`, `system/libs/vgm_atrac9/COPYING`, the font's OFL text),
first in the list, Ariel itself at the top. A check fails the build when a `THIRD-PARTY.md` row
whose files ship in the image has no entry. **B**: Ariel's own entries left out: the page would not
credit the decoders Ariel's runtime carries.

### 3. A row's name

**A** (recommended): the Buildroot package name and version as the manifest gives them
(`busybox 1.37.0`, `linux 6.18.62`): what the source next to the image is called, no hand table.
**B**: a hand table of display names ("Linux kernel", "BusyBox"): friendlier, one more list to keep.

### 4. Size in RAM

The texts are held in RAM (initramfs). **A** (recommended): one copy of each distinct text (a text
identical to an earlier one becomes a hard link; each entry still has its own path), the total
measured in step 1 and recorded. **B**: every file as copied.

### 5. The font's licence file

**A** (recommended): `OFL.txt` takes the OFL-1.1 text from the Noto Sans package itself
(`ariel-font`'s source; which file in it is checked in step 1), not Fedora's common Apache file.
The Apache text is kept only if step 1 finds the font package names Apache too.

### 6. The header

Main ships `shell/launcher/about.h` with the stand-in's names, `sample` false; `version` =
`<arielos-version> (<arielos-commit>)`, the contributors and `repo` as constants (the author's answers).
As approved on 2026-12-19 this was a single name, `created_by` (the row "Created by"). Since 2026-12-22 (the
author, `docs/DECISIONS.md` of that date) it is a list, `ABOUT_DATA_CONTRIBUTORS` in `about.h`: one
`{ name, role }` line each, the creator first, at most 64; the row is "Contributors".
Swapping the include in `shell/launcher/about_screen.h:25` (UI-owned) is one line: main's, with a
note to the UI track, as for the USB state.

## Recommendation

1A, 2A, 3A, 4A, 5A, header as in point 6. No PS5 counterpart applies (a console's own licence page
is not in any source in the project); the requirement here is the licences', not the console's.

## Steps

1. **The build side.** `make legal-info` in `os/build.sh`; `post-build.sh` installs the texts and
   writes the list; the Ariel entries and the font's OFL text (5A). Checks in the selftest: every
   target package in the manifest has its entry and a readable file; the `THIRD-PARTY.md` check
   (2A); the size. Controls: a package's licence file removed fails the first; an Ariel entry
   removed fails the second. The size in RAM recorded.
2. **The header**, `about_test` against a fake root (the list read, a missing file, a long list
   cut at 64 with a line in the log), the include swapped, `make -C shell check`.
3. **The board** (the author's batch, a new image): the page with the image's data, a GPL text
   opened.

## To decide

1. The packages' texts: **A** from `make legal-info` at build time; B a list kept by hand.
2. Ariel's own entries: **A** listed, with a check against `THIRD-PARTY.md`; B left out.
3. Row names: **A** package and version as Buildroot names them; B display names.
4. Size: **A** identical texts stored once; B every file.
5. The font's licence: **A** the OFL text from the font package.
6. The include swap in `about_screen.h`: main, with a note to the UI track.
