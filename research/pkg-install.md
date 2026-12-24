# Installing packages (PKG / FPKG): what is known and the plan

The plan of the package track (`TODO/pkg.md`; the author, 2026-12-15: "Essa feature tornar-se-á
uma trilha específica"). Installing a package means unpacking it into a folder of the launcher's
library, where it is a title like any other (`docs/ROADMAP.md`, "Installing PKG files"). Running a
PS4 title is a later stage, outside this track (section 5).

## 1. Scope and legal limit

- Only packages **not encrypted with the console's keys**: homebrew packages and community "fake"
  packages (FPKG), built from the owner's own dumps. Retail store packages need Sony's keys and
  stay outside the project's legal limits (`README.md`, "What Ariel is not").
- Both package kinds the author holds are in scope for **install**: PS5 packages (homebrew) and
  PS4 packages (FPKG of a backwards-compatible title). Only PS5 titles **run** on Ariel today.
- The package file and anything extracted from it stay in `private/` and on the board. This file
  names no title id and no content id (title labels only, `CONTRIBUTING.md`, "The limits that never move").

## 2. Sources and their licence

- The PS4 package container is documented by the community; the field layout used in section 3
  is the one the PS4 developer wiki gives for "PKG files" (psdevwiki.com/ps4), **taken from memory
  in the session of 2026-12-15, not re-read**. Task P1 reads and cites it (page, date); until then
  section 3's offsets count only as what was observed to be consistent (rank 4, not a source).
- The PS5 package and its PFS image: not checked yet (`docs/ROADMAP.md`).
- **Licence trap:** most package tools of the scene are GPL (`research/appdb-spec.md` lists
  several, `ps5-pkg-manager` among them). The rule of the GPL rewrite applies
  (`docs/DECISIONS.md`, 2026-12-08): facts only, no code and no tables from a GPL source; every
  source's licence is checked and written in this file before its facts are used.

## 3. Observed on the author's PS4 package (title P, 2026-12-15)

Title P: a PS4 open-world title, the author's own dump as an FPKG, version 1.00, 85.3 GB
(79.4 GiB). Read only (header, entry table, 8 bytes of each entry, 1 MiB samples of the image);
nothing extracted or decrypted. Script outside the repository; to be rewritten as a tool at P2.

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

What this means for the plan: the library entry (name, icon, background, sound) can be built
from the clear entries alone, without the image; the install proper needs the image's
decryption (P3) and its file system (P4).

## 4. The plan (each task its own step, done when its check and control pass)

| Task | What | Done when |
|---|---|---|
| P0 | Open the track (`docs/WORKFLOW/parallel-tracks.md`, "A further track"); claims are not needed (no PS5 library) | worktree, table row, hand-off |
| P1 | Research: the PS4 package container and PFS (cited, licence of each source), then the PS5's; what an FPKG's key entries hold and how its image key is derived without console keys; PFS inodes, directories and compressed blocks (PFSC) | `research/pkg-install.md` sections 2-3 rewritten with citations; every row of section 3 cited or marked observed |
| P2 | A reader on the PC (`tools/`): header, entries, names, `param.sfo`; refuses a damaged package | test on a built sample package + control (a corrupted magic, a truncated entry table, an entry past the end: each refused) |
| P3 | Image decryption for packages not bound to console keys | a known block decrypts to a valid PFS structure; control: a wrong key gives a refused superblock / inode table |
| P4 | The PFS file system: walk and extract | the extracted tree's file list and sizes equal the image's directory; control: a damaged inode is refused |
| P5 | `sdk/PROPOSAL-pkg-install.md` (rule 4): where install runs (PC tool vs. on the board, closest to the PS5: the console installs on itself), space checks, the library entry (`/user/app/<id>`, `appmeta`, `app.db`, as `ariel_copy` does), PS4 metadata (`param.sfo`) in the library | approved by the author |
| P6 | Install on the board into the library; a PS5 homebrew package first, then title P | the title is listed with its art; a PS5 package's title starts; title P is listed and marked "PS4, cannot run yet" |
| P7 | Mounting the image in place instead of unpacking (the PS5's own model) | a later option, after P6 (`docs/ROADMAP.md`) |

Space: title P unpacked is about 80 GB; the board's USB disk had 643 GB free on 2026-12-15.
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
