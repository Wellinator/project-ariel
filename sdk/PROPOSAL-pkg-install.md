# Proposal: Debug Settings and the Package Installer (2026-12-28)

Status: **approved 2026-12-28**, point by point ("To decide"). Implemented so far: the reader on the PC (P2, 2026-12-28). Track `pkg` (`TODO/pkg.md`), version 0.2.0 or
later, after titles I and D. **Point 1 decided 2026-12-28: 1C** (the author: "Os meus PKGs não são cifrados pela
sony, mas pela comunidade, esses são liberados!"): P3 is in, for community packages only. Decided the same day: 4A as
the PS5 does it, 5A, 7. Decided last: 2C, 3A, 6A ("Vamos seguir os
caminhos conforme o PS5"). No point is open.

## What is needed

A Debug Settings page in the launcher with a Package Installer, as on a PS5 with debug settings
enabled: list the packages on a drive, install the chosen ones, see them in the library
(the author, 2026-12-28). Which packages: option 1C below; the condition of use is
copies of games one owns.

## Main finding

**None of the ten packages found on the author's disks has a decrypted image.** Their metadata and art are
in clear; every game file is inside the encrypted image. Installing them needs plan P3.

**Who encrypted them is not settled.** The author says the community's tools did, not Sony. The six PS5 files are
not marked as store packages; a PS4 header cannot show it. The sources differ: one says a community package's
image is in clear and an encrypted one comes from Sony's publishing tools, another that community packages are
encrypted with a key made from a passcode (`research/pkg-install.md`, section 3.1). P3 settles it first.

The author does hold PS5 titles in a form Ariel may be able to read with no decryption: **three
exFAT disk images**. Only their boot sector was read (`EXFAT` in clear); their files were not listed.

## Facts

Rank = `docs/PS5-ALIGNMENT.md`, "Evidence levels". "Observed" = read on the author's files on
2026-12-28 with `tools/pkg/pkgread.py` and, for content types, flags and entropy, `private/work/pkg/*.py`: headers, entry tables and image superblocks of all ten, plus the whole
contents of the six small PS5 files for entropy; nothing extracted or decrypted.

### The author's files

| Files | Kind | Header | Image |
|---|---|---|---|
| 1 | PS4 base title (`CATEGORY` gd), 1.00 | `\x7FCNT`, content type `0x1A` | encrypted |
| 1 | PS4 update (`CATEGORY` gp) | `\x7FCNT`, `0x1A`, flags `0x62300000` | encrypted |
| 2 | PS4 add-ons (`CATEGORY` ac) | `\x7FCNT`, `0x1B` | encrypted, 640 KiB |
| 6, about 1 MB each | PS5 add-ons of one title | `\x7FFIH`, byte `0x05` = 0; `\x7FCNT` at `0x80000`, `0x21` | encrypted (mode `0x0D` and near-8-bit entropy in all 6) |
| 3 | PS5 titles as disk images | `EXFAT` boot sector | no container encryption at the boot sector |

- "Encrypted": the image superblock's mode word (image + `0x1C`) is `0x0D`. Bit `0x4` is
  "encrypted" (level 3: shadPS4 `8317cf4`, `src/core/file_format/pfs.h:16-22`, GPL-2.0, fact only). A PS5 image
  can be in clear with that same mode word, marked by a text in its superblock (LibProsperoPKG, not seen on a file).
- `research/pkg-install.md` section 1 said the author holds PS5 homebrew packages. None was found in the
  folders searched; the PS5 ones found are add-ons (corrected there on 2026-12-28).

### The formats

| Fact | Source |
|---|---|
| PS4: big-endian `\x7FCNT` header; the offsets of `research/pkg-install.md` section 3 agree with an independent reader (except the name of `0x0C`) | docs.rs `orbis-pkg` 0.1.0 `header.rs` (MIT OR Apache-2.0); observed |
| PS5: a 64 KiB little-endian `\x7FFIH` block, the image, a big-endian `\x7FCNT` container, then install data; entry `0x2000` = `param.json` | LibProsperoPKG `docs/ps5-pkg-format.md` (GPL-3.0, fact only); magics, container and `0x2000` observed on the six |
| PS5 byte `0x05`: `0x80` store, `0x00` debug or fake-signed | same document, single source; the six have `0x00`, no store package was seen |
| PS5 content types: `0x20` application, `0x21` add-on, `0x22` add-on without data | same; `0x21` observed |
| PS4: no simple header test tells store from fake | ps5upload FAQ (GPL-3.0) |
| A delta update can start with `\x7FLIH`; a large package can be split in `_0`, `_1`, `_sc` files | amithm3 README (MIT, single source); LibProsperoPKG document |

psdevwiki could not be read (HTTP 403): no fact here rests on it.

### What the PS5 does

No official document describes this menu. "4" = reverse engineering or user guides from modified consoles, read on
2026-12-28 at the head of: amithm3 `github.com/amithm3/ps5-fpkg-update-rebuild` (`fb5cc83`), ps5upload
`github.com/phantomptr/ps5upload`, etaHEN `github.com/etaHEN/etaHEN`, PS5-Cleanup
`github.com/xXBneutzerNameXx/PS5-Cleanup`, GoldHEN `github.com/GoldHEN/GoldHEN` (addresses added after the
reading, commits not recorded except amithm3's; ps5upload's FAQ was read again at `dcecf33`). The addresses of ShadowMountPlus and the ps5-payload-dev list were not recorded.

| Point | PS5 | Level |
|---|---|---|
| Way in | Settings > Debug Settings > Game > Package Installer (ps5upload `FAQ.md` at `dcecf33`), or Settings > System > Debug Settings > Game (amithm3 README section 5; ps5upload `CHANGELOG.md:8514`, same commit). **The sources differ, one of them with itself** | 4: both |
| Sources | USB. Network only through homebrew (etaHEN: port 9090, web page on 12800, both off by default). An internal `/data/pkg` is documented for the PS4 (GoldHEN) | 4. Folders scanned on USB: **not known** |
| Destination | The drive of Settings > Storage > Installation Location | 4: ps5upload FAQ |
| Installed as | `/user/app/<id>/app.pkg`, updates in `/user/patch/<id>/`, add-ons in `/user/addcont/<id>` | 4: ps5upload FAQ; PS5-Cleanup (add-ons: a comment only). **Sources differ on updates**: amithm3 says a changed-blocks (`\x7FLIH`) update is merged into the installed `app.pkg`, with no `/user/patch` folder |
| Progress | A queue, one package at a time, a bar; the system does the work and the menu polls it | 4: etaHEN `pkg-writeup.md` |
| Errors | A code. Official: CE-107527-2 "Installation failed", CE-100028-1 not enough SSD space. Internal: `0x80A3xxxx` | official: playstation.com error list; internal, 4: ps5upload `hints.c` |
| Install, step by step | The package is copied whole to the Installation Location as `app.pkg` (without its install-metadata ZIP), not unpacked; space needed: about 1.2 times the package. The installed copy does not need the source drive. While the title runs its image is mounted, at `/mnt/sandbox/pfsmnt/<id>-app0`, seen as `/app0` | 4: ps5upload `FAQ.md` at `dcecf33` (Restore; `0x80B21104`); amithm3 README sections 1, 5; the mount: PS-Mac-Tools (`research/storage-layout-spec.md`, section 2) |
| Order | Base, update, add-ons | 4: ps5upload FAQ |
| Cancel, end notice, deleting the package file | The library exports `CancelInstall`; what the menu offers is **not known** | 4: ps5-payload-dev stub list |
| Uninstall | Deleting the package file does not remove the title, nor the reverse | 4: ShadowMountPlus README |

### Ariel today

| Fact | Source |
|---|---|
| `ariel_copy` has most of an install's machinery: staging folder and rename, space check, progress lines, cancel by SIGTERM, sweep after a power loss, targets `console`, `usb<N>`, `ext1` | `shell/ariel_copy.c` header |
| On a live disk `ARIEL-DATA` is at most 4 GiB; titles belong on exFAT `ARIEL-GAMES` | `sdk/PROPOSAL-ssd-install.md`, point 1 |
| No add-on is ever reported as installed | `docs/PS5-ALIGNMENT.md`, "Known deviations" |
| The image's kernel has the loop device (`CONFIG_BLK_DEV_LOOP=y`, in the final config; stated in the fragment since 2026-12-28) and exFAT | `os/kernel/arielos.fragment:151, 156` |

## Options

### 1. What can be installed

- 1A: what needs no decryption. Packages whose image is not flagged encrypted, and
  exFAT disk images holding a PS5 title. Everything else is listed with its reason and refused.
  Install from a disk image is an addition: the PS5's menu takes only packages. On modified consoles
  ShadowMountPlus mounts such images.
- 1B: only packages with a clear image. Faithful to the name, but no such file is in hand, so
  nothing could be tested except on a package made for the test.
- **1C (decided): 1A plus P3**, opening images packed by the community's tools. Never store packages: no Sony
  key is used, searched for or accepted. A PS5 store package is refused by its header byte; a PS4 one because
  its image does not open. `PROJECT.md` "Limits" ("does not obtain, decrypt or distribute games") has
  a "Packages" item saying this since 2026-12-28, translated from the text the author approved. The owner's-own-copies rule does not change.

### 2. How a title is installed

Corrected 2026-12-28, after the author asked which is closest to the PS5: **2C is**. 2B, as first written here, plays
from the source drive, which is what ShadowMountPlus does, not the PS5's installer.

- **2C (decided 2026-12-28, for images and packages alike): copy the package whole to the Installation Location, mount its image when the
  title runs.** The PS5's model. An exFAT image needs only a loop device, which the image's kernel has. A package needs a
  reader of its own under `/app0`: Linux has no driver for its file system, and a PS5 image can be packed in Kraken
  blocks (LibProsperoPKG section 3.3), which the CPU unpacks while the title runs. Since 2026-12-29 that reader is a real
  mount at the PS5's place, `pkg-mount` (P4b), so `/app0` and every library see a folder: `os/README/storage/disk-images.md`.
- 2A (not taken; it was proposed as a first step for packages): unpack into a title folder, through `ariel_copy`'s machinery. Works with the
  library, Delete and Storage as they are, and is the deviation already accepted for installed titles
  (`docs/PS5-ALIGNMENT.md`, "plain folders where the console mounts images"): a title sees only `/app0`. It uses the
  same reading code 2C needs (P3, P4b). Limit: a changed-blocks (`\x7FLIH`) update replaces 64 KiB blocks of the base's
  image and fits only the exact base it was made for (amithm3 README, sections 1, 2), so it cannot be applied to an
  unpacked folder once the base package is gone (our inference). Such updates need 2C, or the base package kept.
- 2B: mount it on the source drive, with no copy. Fast, but the title stops when the drive is pulled; not the
  PS5's installer.

### 3. Where it is installed

- **3A (decided): the storage set as Installation Location**, a new setting, as on the PS5. Default: the
  installed system's console storage; `ARIEL-GAMES` on a live disk.
- 3B: ask at each install. Fewer settings, not what the sources describe.

### 4. Sources

- **4A (decided, "conforme o PS5, pasta raiz e demais"): the root of each USB drive and an internal `/data/pkg`**,
  chosen by a source setting. Level 4: a user guide has "Package Source" (USB or HDD) and packages in the drive's
  root, not in a folder (`sozai.app/transcript/run-ps4-content-games-updates-jailbroken-ps5`, seen through a search
  summary); `/data/pkg` is GoldHEN's, on the PS4. Whether the PS5 also looks in subfolders is not known. SFTP already reaches `/data`.
- 4B: 4A plus a network installer. Later and separate: it opens a port that takes files from the LAN.

### 5. Where the menu is

- **5A (decided, corrected by the author 2026-12-28: "O debug settings deve ser um item parecido com o desbloqueio do
  PS5, não um menu escondido"): Settings > Debug Settings > Game > Package Installer.** Debug Settings is an item of its
  own that is always there; nothing has to be enabled. The exact place, the first Settings list and not System, is our
  reading of his words: the sources differ on the PS5's.
- 5B: hidden until enabled. The PS5 shows it only on enabled consoles, but Ariel has no locked state.

Only Package Installer is in the first version. The other stock entries of the PS5's page are not known.

### 6. Updates, add-ons and PS4

- **6A (decided): base titles first,** then updates, then add-ons: the PS5's order. Updates and add-ons are recognised and refused with their own reason.
  Each then gets its own step: an update needs `/user/patch` over the base, or merging into it (the sources differ, "What the PS5 does"); an add-on needs
  `/user/addcont` and `libSceAppContent`.
- 6B: all at once.
- PS4 (decided 2026-12-15): installed and listed, marked "cannot run yet", when its image is readable.

## The state contract (this track gives it, the UI track draws it)

- **List order and label** (decided 2026-12-28): by the name in the package's metadata; the file's name when it cannot
  be read.
- **Package row**: file, storage, size, name, version, icon, platform (PS5 / PS4), kind (base / update / add-on /
  disk image), verdict (`ready`, or a reason below).
  `ariel_copy install` ends with `unknown-format`, `damaged`, `no-space`, `source-gone`, `cancelled`, `io`, and `exists` for
  `already-installed`; also `not-a-title`, `busy`, `outside`, `read-only`, `too-large-for-fat32` (`shell/README.md`).
  Since P4c also the five of a package below. A file that changes while it is copied: `io 116`.
  In the PC reader a disk image has its own verdict `contents-not-read`.
- **Locked** (decided 2026-12-29): a row whose verdict is `encrypted-store` or `encrypted-image` carries `locked`; the UI
  draws a padlock in the corner of its icon. The row stays in the list, with its name and icon when they can be read, and gives its
  reason when chosen. No other refusal (damaged, update, add-on) has the padlock.
- **Job**: `queued`, `checking`, `installing` (bytes done / total, file), `finishing`, `done`, `cancelled`,
  `failed <reason>`. One job at a time, paused while a title runs, as the copy (`sdk/PROPOSAL-title-copy.md` 3A).
- **Reasons**: `encrypted-store`, `encrypted-image`, `damaged`, `incomplete-split`, `unknown-format`, `update-not-supported`,
  `add-on-not-supported`, `already-installed`, `no-space`, `source-gone`, `io <errno>`. No CE or `0x80A3` code is shown: these are Ariel's own.
- **Messages**: `encrypted-store`: "This is a PlayStation Store package. Ariel cannot install it." `encrypted-image`:
  "Ariel cannot open this package. It may be a store package or be damaged." PS4 store packages get the
  second: their header does not tell store from fake.
- **Cancel** removes the staging folder. **Delete** of the title is the existing one. The package file
  stays unless the person deletes it: its own action, with a confirmation.
- A damaged file never leaves a partial title in the library.

## Steps and checks

| Step | What | Check and control |
|---|---|---|
| P0 | Worktree, branch `track/pkg`, hand-off, table row | done 2026-12-28 |
| P1 | Cite the formats, licences included; list the files of one disk image, read only | every field used has a source or is marked observed |
| P2 | The reader on the PC (`tools/pkg/`): header, kind, name, icon, verdict | the ten files give the table above; controls: wrong magic, cut table, entry past the end, each refused |
| P3 | (the outer image: `system/libs/pkg_image.c`, 2026-12-29, `tools/pkg/README.md`; open: what `pfs_image.dat` holds) Open the image of a community package, PS4 and PS5 | the opened image has a valid file table; controls: a wrong key and a store-marked header, each refused |
| P4a | (P4a-1, `image-mount`, P4a-2, the shutdown unmounts them, and P4a-3, `ariel_copy install` and the title's start and end: 2026-12-28; open: the screen, the Installation Location setting and the board; `os/README/storage/disk-images.md`) An exFAT disk image: copied whole, mounted read only when the title runs (loop device) | an image made for the test: the mounted tree equals its listing and sizes; control: a cut image refused |
| P4b | (the files listed and read, `system/libs/pkg_files.c`, and mounted while the title runs, `system/pkg_mount.c`, and installed, `ariel_copy install`, P4c: 2026-12-29; open: `pkg-mount` with a passcode of the package's own, the board, a real title) The package image (clear, or opened by P3): walk and read in place, under `/app0` | a package made for the test; control: a damaged inode refused |
| P5 | This proposal approved | the author |
| P6 | The board: install, list, start, cancel, delete, pulled drive | the author, one test at a time |
| later | updates; add-ons; mounting on the source drive (2B); network | own proposals |

## Deviations to record

Ariel's own error reasons; disk images accepted; the package image mounted by a program of Ariel's own, its blocks
unpacked by the CPU; the container's files shown in `sce_sys`; a PS4 title's `param.json`, made from its `param.sfo`; the folders scanned.

## To decide (all decided)

1. ~~What can be installed~~: **1C**, decided 2026-12-28.
2. ~~How a title is installed~~: **2C**, the PS5's way, decided 2026-12-28. Unpacking is not shipped.
3. ~~Where~~: **3A**, the Installation Location setting, decided 2026-12-28.
4. ~~Sources~~: **4A**, the drive's root and `/data/pkg` (our reading of "pasta raiz e demais"), decided 2026-12-28.
5. ~~Debug Settings~~: **5A**, an item of its own in Settings, always visible, decided 2026-12-28.
6. ~~Order~~: **6A**, base titles first, decided 2026-12-28; add-ons before updates since 2026-12-29.
7. ~~Disk images~~: exFAT images are installable too, decided 2026-12-28 (an addition to the PS5's menu).
8. ~~Where the files came from~~: closed 2026-12-28. The author: some packages were made with homebrew tools from his
   backups, others by the community; he does not say which and supplies no backups. Community packages are supported as a format; Ariel cannot tell
   who made a package and does not ask; whoever installs one answers for it. The project's rule (copies of games one
   owns) stays as the stated condition of use. Our consequence: P3 and P4 are built and
   tested on packages and images made for the test from homebrew content, with the community's tools.
