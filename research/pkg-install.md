# Installing packages (PKG / FPKG): what is known and the plan

The plan of the package track (`TODO/pkg.md`; the author, 2026-12-15: "Essa feature tornar-se-á
uma trilha específica"). Installing a package means copying it whole to
the Installation Location and mounting its image when the title runs, the PS5's way (decided 2026-12-28,
`sdk/PROPOSAL-pkg-install.md` 2C; until then the plan was to unpack it into a folder). Running a
PS4 title is a later stage, outside this track (section 5).

## 1. Scope and legal limit

- Only packages **not encrypted with the console's keys**: homebrew packages and community "fake"
  packages (FPKG). The condition of use is copies of games one owns; Ariel cannot check who made a
  package (`sdk/PROPOSAL-pkg-install.md`, "To decide" 8). Retail store packages need Sony's keys and
  stay outside the project's legal limits (`README.md`, "What Ariel is not").
- Both package kinds the author holds are in scope for **install**: PS5 packages (add-ons; corrected
  2026-12-28, this line said homebrew) and PS4 packages (of a backwards-compatible title). Only PS5 titles **run** on Ariel today.
- The package file and anything extracted from it stay in `private/` and on the board. This file
  names no title id and no content id (title labels only, `CONTRIBUTING.md`, "The limits that never move").

## 2. Sources and their licence

- Section 3's offsets were first taken from memory of the PS4 developer wiki (2026-12-15), which could not be
  read since (HTTP 403, 2026-12-28). They now rest on the sources below and on what was observed, not on it.
- **The sources P2 uses** (read 2026-12-28; `tools/pkg/pkgread.py` is Ariel's own code):

| Short name | What | Licence |
|---|---|---|
| OP | crate `orbis-pkg` 0.1.0, `src/header.rs`, `src/entry.rs` (repository commit `2b12e72`) | MIT OR Apache-2.0 (its `Cargo.toml`) |
| PI | crate `ps4-pkg-info` 0.1.2, `src/lib.rs` (repository commit `8ca7002`) | MIT (its `Cargo.toml`) |
| LP | LibProsperoPKG, `docs/ps5-pkg-format.md`, commit `f495686` (2026-12-27) | GPL-3.0: facts only |
| SP | shadPS4 `8317cf4`, `src/core/file_format/pfs.h` | GPL-2.0-or-later: facts only |
| AM | `github.com/amithm3/ps5-fpkg-update-rebuild`, `README.md`, commit `fb5cc83` | MIT |
| MS | Microsoft, "exFAT file system specification", section 3.1 (`learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification`, the three fields checked through a search summary 2026-12-28; they agree with the three images held) | public specification |

- **Licence trap:** most package tools of the scene are GPL (`research/appdb-spec.md` lists
  several, `ps5-pkg-manager` among them). The rule of the GPL rewrite applies
  (`docs/DECISIONS.md`, 2026-12-08): facts only, no code and no tables from a GPL source; every
  source's licence is checked and written in this file before its facts are used.

## 3. Observed on the author's PS4 package (title P, 2026-12-15)

Title P: a PS4 open-world title as a package, version 1.00 (the author does not say which packages are from his backups), 85.3 GB
(79.4 GiB). Read only (header, entry table, 8 bytes of each entry, 1 MiB samples of the image);
nothing extracted or decrypted. The tool since 2026-12-28: `tools/pkg/pkgread.py`.

Fields P2 reads. "Observed" = consistent on the files held (four PS4, six PS5).

| Field | Place | Source |
|---|---|---|
| Container magic, type | `0x00`, `0x04` (1 on PS4, `0x20001` on PS5) | OP, LP; observed |
| Entry count, repeated in 2 bytes; table; area of the entries (place, size) | `0x10`, `0x16`; `0x18`; `0x20`, `0x28` | OP, LP; observed: the two counts agree, no entry passes the area's end |
| Content id; content type | `0x40` (36 bytes); `0x74` | OP, LP; observed |
| Image place, size; package size | `0x410`, `0x418`; `0x430` | OP, LP; observed: `0x430` is the file's size (PS4), or the size without the installation data (PS5) |
| Entry row: id, name, flags 1 (bit 31 = encrypted), flags 2, place, size; 32 bytes | the table | OP, LP; observed |
| Entries `0x1000` `param.sfo`, `0x1200` `icon0.png`, `0x2000` `param.json` | the table | OP and PI (PS4), LP (PS5); observed |
| `param.sfo` keys `TITLE`, `TITLE_ID`, `VERSION`, `APP_VER` | `param.sfo` | PI; observed. The update's new version is in `APP_VER`; an add-on has only `VERSION` |
| PS4 container: the image is after the entries' area | `0x410` | observed (four files) |
| PNG: signature; `IHDR` first, width and height at 16 and 20 | `icon0.png` | W3C, "Portable Network Graphics (PNG) Specification", the signature and the `IHDR` chunk; observed |
| `param.sfo`: key table, value table, count; 16-byte rows | `0x08`, `0x0C`, `0x10`; from `0x14` | PI; observed |
| The number format `0x0404` in a row (2 bytes at `+2`) | row | observed (PI reads its high byte only) |
| `CATEGORY`: `gd` application, `gp` its patch, `ac` additional content | `param.sfo` | PI; observed on one, one and two files |
| PS5 content types `0x20` application, `0x21`, `0x22` add-on | `0x74` | LP; `0x21` observed |
| PS5 update: a container flag bit, `0x40000000` subsequent patch, `0x00100000` first patch | `0x78` | AM (PS5, the first bit), OP (both names, PS4); observed set on the PS4 update, clear on the other nine; no PS5 base title or update seen |
| PS5 update of changed blocks: magic `\x7FLIH`, total size (little-endian) | `0x00`, `0x18` | AM, single source; not observed |
| PS5 first block (little-endian): byte `0x05`, image's place (always `0x10000`) and size `0x10`, `0x18`, superblock's place `0x20`, container's place `0x58` | first block | LP; observed, except `0x80` (store) |
| Image superblock (little-endian): magic, mode, bit `0x4` = encrypted | `+0x08`, `+0x1C` | SP (the places and the bit); version at `+0x00`: 1 on PS4 (observed), 2 on PS5 (LP; observed); the magic's value `0x01332A0B` and `0x0D`: observed on all ten |
| A PS5 image left in clear although its mode is `0x0D`: a fixed 16-byte text in the seed's place | superblock `+0x370` | LP section 4.1, single source; **not observed** |
| A split PS5 package: `_0`, `_1`, ... hold the first block and the image, `_sc` the container | file names | LP section 10, single source; not observed |
| exFAT boot sector: name, volume length in sectors, sector size as a power of two (9 to 12), signature `55 AA` | 3, 72, 108, 510 (decimal) | MS; observed on three images |
| `param.json`: `titleId`, `contentVersion`, `localizedParameters`, its `defaultLanguage` and `titleName` | entry `0x2000` | `shell/launcher/param.h`; observed |

Consistency checks (what makes the layout below believable before P1 cites it): every entry's
offset lands on data of the kind its name says (PNG signature, `\0PSF`, XML, `RIFF`, `DDS `); the
image's size (header `0x418`) equals the file's size minus the image offset to within the
header region; the image's superblock carries the PFS magic at the expected place.

| Field (big-endian unless noted) | Offset | Value on title P |
|---|---|---|
| magic | `0x00` | `7F 43 4E 54` (`\x7FCNT`) |
| type | `0x04` | 1 |
| file count / entry count | `0x0C` / `0x10` | 15 / 28 |
| entry table offset | `0x18` | `0x2A80` (32-byte entries: id, name offset, flags 1, flags 2, offset, size) |
| body offset / size | `0x20` / `0x28` | `0x2000` / `0xF7E000` |
| content id | `0x40` (0x24 bytes) | present (a store-style id; not written here) |
| DRM type / content type / content flags | `0x70` / `0x74` / `0x78` | `0xF` / `0x1A` / `0x0A000000` (meaning not checked) |
| PFS image offset / size | `0x410` / `0x418` | `0xF80000` / `0x13DAC20000` (79.4 GiB) |

The entries:

- **In clear (flags 1 bit 31 clear)**: `param.sfo` (starts `\0PSF`: the PS4 metadata format, not
  the PS5's `param.json`), `icon0.png`, `pic0.png`, `pic1.png`, `save_data.png`, `icon0.dds`,
  `pic0.dds`, `pic1.dds`, `snd0.at9` (RIFF), `trophy/trophy00.trp`, `changeinfo/changeinfo.xml`,
  `shareparam.json`, `pronunciation.xml` / `.sig`, and PlayGo's `playgo-chunk.dat` (`plgo`),
  `playgo-chunk.sha`, `playgo-manifest.xml`. Entry names come from entry `0x200` (a name table).
- **Encrypted (bit 31 set)**: ids `0x20` and `0x400` to `0x403`, small (0x100 to 0x400 bytes):
  the package's key and licence entries (their meaning per id is P1's to cite).
- **The PFS image**: superblock in clear, `01 00 00 00 00 00 00 00` (version 1, little-endian
  u64) then `0B 2A 33 01` (`0x01332A0B` = 20130315, the PFS magic). The data is **encrypted**:
  entropy 7.817 bits/byte at the start of the data, 8.000 at 10 %, 50 % and 90 %. The
  executable (`eboot.bin`) and every asset are inside, so nothing of the title's code can be read
  before the image is decrypted.

**The container's own files: names and digests** (observed on 2026-12-29 on the two public packages of
`research/pkg-image-format.md` section 3, F4 and F5; no source read says it, no other package was looked at):

| What | Where | Seen |
|---|---|---|
| A file's name | row `+0x04`: its place in entry `0x200`, a table of names ending in a zero byte; 0 = no name | F4: `param.sfo`, `icon0.png`, `save_data.png`, three PlayGo files. F5: `param.json`, `playgo-chunk.dat`, `playgo-hash-table.dat`, `playgo-ficm.dat` |
| A digest for each entry | entry `0x1`: 32 bytes a row, in the table's order; its own row's are zeros | SHA-256 on F4 (14 of 14 rows match), SHA3-256 on F5 (10 of 10) |

So the ids of `pic0.png` and `pic1.png` are not needed: the name says it. `system/libs/pkg_entries.c` reads both tables.

What this means for the plan: the library entry (name, icon, background, sound) can be built
from the clear entries alone, without the image; the install proper needs the image's
decryption (P3) and its file system (P4).

### 3.1 Observed on six PS5 packages (add-ons, 2026-12-28)

Headers, entry tables and image superblocks of all six. Nothing extracted or decrypted.

| What | Value |
|---|---|
| First block | `7F 46 49 48` (`\x7FFIH`) at 0; byte `0x05` = 0 |
| Image superblock | at `0x30000`: version 2, the PFS magic; mode word (`+0x1C`) `0x0D`, encrypted; the seed (`+0x370`) is not the clear-image text |
| Container | `\x7FCNT` at `0x80000`, big-endian, type `0x20001`, 15 entries, DRM type `0x10`, content type `0x21` |
| In clear | `0x2000` `param.json`, `0x1200` PNG, `0x1280` DDS, `0x1001` `plgx` |
| Flags 1 bit 31 set | ids `0x0400`, `0x0401` |
| After the container | a ZIP archive with an XML of the package's configuration and digests |

**Settled as a format on 2026-12-29** (`research/pkg-image-format.md`, section 7): community tools make both kinds,
encrypted and clear. Which tool made these six is still not known. As written on 2026-12-28, the sources differ. LP: a fake-signed package's image is in clear;
"packages of the publishing tools are encrypted" (sections 3.5, 4.1). AM: "Fake packages derive the key from
the passcode", so an encrypted fake package exists too (section 4). Byte `0x05` = 0 covers both. The files
do not say which tool made them; P3 has to settle it before any image is opened.

The four PS4 packages held (title P, its update, two add-ons) have the mode word `0x0D` too.

## 4. The plan (each task its own step, done when its check and control pass)

| Task | What | Done when |
|---|---|---|
| P0 | Open the track (`docs/WORKFLOW/parallel-tracks.md`, "A further track"); claims are not needed (no PS5 library) | worktree, table row, hand-off |
| P1 | Research: the PS4 package container and PFS (cited, licence of each source), then the PS5's; what an FPKG's key entries hold and how its image key is derived without console keys; PFS inodes, directories and compressed blocks (PFSC) | `research/pkg-install.md` sections 2-3 rewritten with citations; every row of section 3 cited or marked observed |
| P2 | A reader on the PC (`tools/`): header, entries, names, `param.sfo`; refuses a damaged package | test on a built sample package + control (a corrupted magic, a truncated entry table, an entry past the end: each refused) |
| P3 | Image decryption for packages not bound to console keys | a known block decrypts to a valid PFS structure; control: a wrong key gives a refused superblock / inode table |
| P4 | P4a: an exFAT disk image copied whole and mounted. P4b: the PFS file system of a package, walked and read in place | `sdk/PROPOSAL-pkg-install.md`, "Steps and checks" |
| P5 | `sdk/PROPOSAL-pkg-install.md` (rule 4): where install runs (PC tool vs. on the board, closest to the PS5: the console installs on itself), space checks, the library entry (`/user/app/<id>`, `appmeta`, `app.db`, as `ariel_copy` does), PS4 metadata (`param.sfo`) in the library | approved by the author |
| P6 | Install on the board into the library; homebrew packages made for the test, a PS5 one and a PS4 one | the title is listed with its art; the PS5 title starts; the PS4 one is listed and marked "PS4, cannot run yet" |

Space: title P's package is 85.3 GB; the board's USB disk had 643 GB free on 2026-12-15.
The PC's C: drive is not a place for packages (it filled during the download of 2026-12-15).

## 5. Running a PS4 title: a later stage, not this track

What stands between an installed PS4 title and a running one (analysis of 2026-12-15):

1. **The executable**: the loader reads a SELF with the PS4 magic (title A's dump tool writes
   one, `research/A-report.md:114`), but a real PS4 title's metadata never went through it.
2. **The libraries**: PS4 graphics is `libSceGnmDriver`, not the PS5's `libSceAgc`; the other
   libraries' overlap with Ariel's is not measured. First measurement after P4: the import
   coverage (`tools/coverage.py`) of title P's `eboot.bin`.
3. **The GPU, the real blocker**: a PS4 title's command buffers and shaders are GCN code; the
   RDNA instruction encoding differs, so they do not run as they are on gfx1013. The PS5 runs
   them through backwards compatibility modes kept in its GPU (Mark Cerny, "The Road to PS5",
   2020: the logic and feature set PS4 titles rely on "is still available in backwards
   compatibility modes"). Whether gfx1013 kept that logic, and how it is enabled, is stated by
   no source known to the project (Mesa, the kernel, LLVM): to be researched and observed on the
   board, never assumed (`CLAUDE.md` rule 2). The other way, translating GCN shaders and the PS4's
   state to RDNA, is an emulator-sized project and not the PS5's model.

The author's decision (2026-12-15): this stage is future work; PS4 titles are installed and
listed by this track but not run.
