# The PS5's storage layout (Part III, 2026-11-10)

Scope: where the console keeps what is on its disk (installed titles, per-user save data,
download and temporary data, system data, removable storage), and what a title sees of it. It is
the fact base of `sdk/PROPOSAL-storage-layout.md`. Nothing here is taken from memory: each path
has its source and its rank in the order of `docs/PS5-ALIGNMENT.md`, "When the sources disagree"
(1 measured by us, 2 Sony's code in the dump, 3 FreeBSD, 4 a third party's measurement or
firmware disassembly, 5 two emulators that agree, 6 one emulator).

## Sources

| Source | Rank | What it is |
|---|---|---|
| The four titles of the dump (`private/games/`, labels A, B, C, H): `strings` of each `eboot.bin` and each module of `sce_module/` | 2 (A, B, C: Sony's SDK code linked into retail titles); H is a homebrew title written by third parties for jailbroken consoles, so its paths rank 4 (they reflect what its authors saw on a console) | Paths the code itself names. H's own data paths and strings stay out of this file (`next_prompt` rule); only the console paths it agrees with are counted |
| AnyPS5 commit `6c1efc7`, notes `docs/dev/debt/*.md` marked "firmware 13.60" / "payload process on a PS5" | 4 ("(AnyPS5 note)", kind given per row) | Firmware disassembly and runs on a jailbroken PS5 |
| AnyPS5 code (`core/libs/prx/...`) and Kyty commit `4733b7e` | 5 / 6 | Emulator mount tables |
| `github.com/itsPLK/ps5-pkg-manager`, `ARCHITECTURE.md`, commit `914311f` (2026-10-10), read 2026-11-10 | 4 (a package manager for jailbroken consoles; the paths are what it checks on a console) | Installed-title, add-on and patch locations, the system's app database |
| `github.com/SvenGDK/PS-Mac-Tools`, `USERGUIDE.md`, commit `8d982e0` (2024-01-10), read 2026-11-10 | 4 (an FTP dump tool for jailbroken consoles) | The mounted title image, the metadata folders, trophy and UDS files |
| `psdevwiki.com/ps5/Save_Data`, read 2026-11-10 **only through a search engine's summary** (the page answers 403 to the fetcher) | 4, unconfirmed | Where save data lives and where it mounts. To be re-read in a browser by the author before the proposal is implemented |

Kyty and AnyPS5 keep save data in a host folder of their own (Kyty `_SaveData/<dir name>`,
`LibSaveData.cpp:21,134`; AnyPS5 a build-time `SAVE_DIR`, `libSceSaveData.native/Export.cpp:56`)
and the title's mounts next to the run folder (`app0/`, `data/`, `download0/`,
`AppMetadata.cpp:99-122`): neither models the console's tree, so their silence about it is no
evidence (rank 6 rule).

## 1. What a title sees (its sandbox)

| Path | What | Rank, source |
|---|---|---|
| `/app0/` | The title's package, read only | 2: all four executables open `/app0/...` (A, B, C, H) |
| `/download0/` | Download data, when `param.json` declares `downloadDataSize` | 2: title C's executable names `/download0` and `/download0/`; 5: AnyPS5 makes it only with a non-zero size (`AppMetadata.cpp:99-109`) |
| `/savedata<N>/` | A mounted save | 4, unconfirmed: psdevwiki (summary) gives `/mnt/sandbox/<title id>/savedataX` as the mounted save; 5: AnyPS5 `/savedata<slot>` (`Export.cpp:1162`), Kyty `/savedata0` (`LibSaveData.cpp:22`). The title gets the name from `sceSaveDataMount3`'s result, so the spelling is the library's, not the title's |
| `/temp0/` | Temporary data (`sceAppContentTemporaryDataMount2`) | 6: AnyPS5 alone; the firmware has a function named `sceFsUfsMkfsProsperoApplicationTemporaryData` (AnyPS5 `debt/libSceFsInternalForVsh.md:99`, an export inventory name, 4) |
| `/mnt/sandbox/<title id>_000/app0` | The same package under the sandbox's own name | 4: title H's code names this form for its own id; 5: AnyPS5 aliases it (`AppMetadata.cpp:64,92`). Ariel has the alias since 2026-11-16 for the own id only, with `/app0`'s rules; the folders above it are read-only folders for `stat` (`/app0`'s attributes, no source for their own); listings and other ids answer ENOENT (`sdk/PROPOSAL-install.md`, 1D corrected). Open: whether a retail title sees `/mnt/sandbox` at all (if it is confined to its own root, 1C, no alias, is the faithful answer) |
| `/data/` | A writable mount | 4: AnyPS5 note `debt/libkernel_sys.md:382` (measured, payload process, 13.60) lists `/data` among the console's mounts; title H keeps its files there. Whether a **retail** title's sandbox sees `/data` is not shown by any source: a gap. A Sony module shipped by titles A and C (`libSceNpCppWebApi.prx`) contains the strings `/data` and `/user`, not read in disassembly (what it does with them is open) |

## 2. The console's disk tree

Mount points (AnyPS5 note `debt/libkernel_sys.md:382`, 4, measured in a payload process on
firmware 13.60): `/`, `/system`, `/system_data` (UFS), `/user`, `/data`, `/hostapp`, `/update`,
plus tmpfs mounts. `/system_ex` is named by ps5-pkg-manager and by title H (4).

| Path | What | Rank, source |
|---|---|---|
| `/user/app/<title id>/` | An installed title (base application): `sce_sys/param.json` or `param.sfo`, `eboot.bin` are checked there | 4: ps5-pkg-manager. A dump tool's changelog names `/user/app/<title id>/app.pkg` (seen in a search summary only, not counted): whether the title's files sit there as files or inside a package image was **not settled** here; since 2026-12-28 two more sources (4) name an `app.pkg` there: `sdk/PROPOSAL-pkg-install.md`, "What the PS5 does" |
| `/system_ex/app/<title id>/` | Another place for installed applications | 4: ps5-pkg-manager; title H names it for its own id. Which titles go here (system apps, homebrew) is not stated |
| `/user/patch/`, `/user/patch0/` | Installed updates | 4: ps5-pkg-manager (scanned for orphans) |
| `/user/addcont/<title id>/` | Installed add-on content | 4: ps5-pkg-manager |
| `/user/appmeta/<title id>/`, `/system_data/priv/appmeta/<title id>/` | The system's copy of each title's metadata (`sce_sys` content); it outlives an uninstall | 4: ps5-pkg-manager, PS-Mac-Tools |
| `/system_data/priv/mms/app.db`, `/system_data/priv/mms/appinfo.db` (table `tbl_appinfo`), `/system_data/priv/mms/addcont.db` | The system's databases of installed titles and add-ons (SQLite); the tables and columns: `research/appdb-schema.md` | 4: `research/appdb-schema.md` (listings from consoles; `tbl_appinfo` is in `appinfo.db` on the PS5, in `app.db` on the PS4) |
| `/user/home/<user id as %08x>/` | A user's home | 4: AnyPS5 note `debt/libSceUserService.md:269` (firmware disassembly, 13.60: `libSceUserService.sprx` at `0x3b20` formats `/user/home/%08x`). Ariel's first user `0x10000000` gives `/user/home/10000000` |
| `/user/home/<user id>/savedata_prospero/` | PS5 save data of that user | 4, unconfirmed (psdevwiki summary). The same page puts PS4 saves in `/user/home/<user id>/savedata/` |
| `/system_data/priv/home/user_list.dat`, `.../user_list.dat.<n>`, `.../user_group_name.dat.<n>` | The user list and user groups | 4: AnyPS5 notes `debt/libSceUserService.md:166,203,230` (SceShellCore 13.60 handler logic) |
| `/user/trophy2/nobackup/conf/<NP comm id>/TROPHY.UCP`, `/user/np_uds/nobackup/conf/<NP comm id>/uds.ucp` | A title's trophy and UDS configuration as the system installed them | 4: PS-Mac-Tools. The folder name `nobackup` suggests these are left out of a backup: a hint, not a fact |
| `/mnt/sandbox/pfsmnt/<title id>-app0/` | Where the system mounts a title's package image | 4: PS-Mac-Tools ("full dump" of this folder) |
| `/system/common/lib/<name>.sprx`, `/system/common/cert/CA_LIST.cer` | System modules and the CA list | 4: title H names both; AnyPS5 (5/6) names the same two |
| `/mnt/usb0` ... `/mnt/usb7`, `/mnt/ext0` (with `/mnt/ext0/user/app/`), `/mnt/disc` | USB storage, extended storage (installed titles on it keep the `/user/app/` shape), the disc | 4: ps5-pkg-manager; title H names `/mnt/usb<N>` and `/mnt/ext<N>`; AnyPS5 tests `/mnt/usb0` |

Not found in any source read: where download data, temporary data and the save images are kept
on disk (only their mount names and the mkfs function names are known); the layout inside a
`savedata_prospero` folder; the user id's form for a second user.

## 3. Folder or image

- **Save data is an image on the console.** The firmware has
  `sceFsCreatePprPfsSaveDataImage` and `sceFsInitCreatePprPfsSaveDataOpt` (AnyPS5
  `debt/libSceFsInternalForVsh.md:47,67`, export names, 4), and the psdevwiki summary gives a mount
  point `/mnt/pfs/savedata<user id><name>` for a save during the run (4, unconfirmed); a PS4-era
  forum guide names the file `sdimg_<name>` (hint, PS4-era, not counted). The image's format
  (PFS, encrypted with the console's keys, PS5 SSD encrypted per the same page) is not something
  Ariel could produce or read compatibly, and no title can tell: it sees only the mounted folder.
- **Download and temporary data are file systems made per title**:
  `sceFsUfsMkfsProsperoDownloadData`, `sceFsUfsMkfsProsperoApplicationTemporaryData` (same file,
  :99-100, 4). Size limits follow from that (a full file system answers ENOSPC), not measured.
- **Installed titles are package images mounted at `/mnt/sandbox/pfsmnt/<title id>-app0/`**
  (PS-Mac-Tools, 4). The dump the author owns is the unpacked tree of that mount.

What a title observes (rank 2): only the mounted names of section 1. No title code in the dump
names `/user/home`, `savedata_prospero` or `/user/app`.

## 4. Ariel today (the "before")

- `system/libs/kernel_file.c:205-300`: the title's mounts are folders under one directory per
  title, `$XDG_DATA_HOME/ariel/<title id>/` (default `~/.local/share/ariel/<title id>/`):
  `data/`, `download0/` (only with `downloadDataSize`), `temp0/`; `/app0` is the dump's folder,
  read only. The design is the loader proposal's option 6 (`sdk/PROPOSAL-title-loader.md`) and
  `research/libkernel-spec/files-model.md:95-102`.
- `system/libs/savedata.c:417-423`: a save is `<title folder>/savedata/u<user id, decimal>/<dir
  name>/`, a plain folder, mounted as `/savedata<N>`.
- `system/libs/app_content.c:161-232`: `/download0`, `/temp0` resolve through
  `ariel_mount_host()`.
- The library: `~/ariel-lab/games/<folder>/`, one folder per title, each the title's `app0` root
  (`sdk/PROPOSAL-game-library.md`, facts). The plans' older paths
  `~/ariel-lab/private/<gameX>/title` are links to them.
- On the board (2026-11-09): titles A, B, C, H in `~/ariel-lab/games/`; their data under
  `~/.local/share/ariel/<title id>/`; title H's previous `/data` kept as
  `~/.local/share/ariel/<title id>/data.s20-before`.

## Disagreements and gaps

- `/savedata<N>` (AnyPS5, Kyty, the library's result) against `/mnt/sandbox/<title id>/savedataX`
  (psdevwiki summary): not a conflict for the title, which uses the name the mount returns; which
  spelling the console returns is open (`sceSaveDataMount3`'s `mount_point`, 16 bytes, AnyPS5
  note `debt/libSceSaveData.native.md:15`; a
  `/mnt/sandbox/...` path would not fit 16 bytes with a title id, a hint that the short form is
  the one returned).
- `/data` for retail titles: open (section 1).
- `/download0` for a title that declares no download data (title C, `downloadDataSize` 0 in its
  `param.json`, 1). Ariel gives it no mount, as AnyPS5 does (`AppMetadata.cpp:99-109`, 5), so
  every path under `/download0` answers ENOENT (`kernel_file.c`, "no mount for this path"). C, in
  `20261111-163027-system`: open `/download0/epic games/keyvaluestore.ini` (O_CREAT), mkdir
  `/download0/epic games`, mkdir `/download0`, stat `/download0`, the open again, then it goes on
  (`/temp0`, the user service) and stops later at an unrelated trap. For a folder that does not
  exist, ENOENT is the POSIX answer of the opens, the subfolder's mkdir (missing parent) and the
  stat. The one call with no source is `mkdir("/download0")` at the sandbox root: an error other
  than ENOENT (EROFS or EACCES, depending on the root's file system) is possible; any error leads C
  down the same path, only a success would change it, and no source says the console creates the
  folder. Kept as it is (2026-11-12, the offline queue's F4): no code change, the gap recorded; a
  board test cannot answer it (a console measurement can).
- The psdevwiki rows are unconfirmed until the page is read directly.
