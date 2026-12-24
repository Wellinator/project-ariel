# Proposal: one system root with the PS5's storage tree (2026-11-10)

Status: **approved 2026-11-10** ("Prossiga": options 1A to 7A as recommended; point 8 stays open
for the author and does not block, the area's name is one constant if it changes). Step 1, the
runtime: `kernel_file.c` / `savedata.c` resolve into the root, `make -C system check` green
(`test_files` 252, `test_savedata` 105, `test_libc_internal` 86, each with its control). The
save-data memory blobs, not covered by the options, go to
`user/home/<%08x>/savedata_prospero_memory/<title id>/` (Ariel's name); the trophy records
(2026-11-13) to `user/trophy2/nobackup/<title id>/<%08x>_<service label>.txt` (the prefix rank 4,
below; the names Ariel's). Step 1, the library and
the move: the plans' `--games` is `~/ariel-lab/root/user/app`, the launcher's `--auto` takes a
path (the plans name `~/ariel-lab/private/gameX/title`, never a title id),
`tools/remote/storage-move.sh` and its test (`storage-move-test.sh`, synthetic tree: dry run,
move, links, second run, a `/data` clash; 0 bad). **Step 2 done 2026-11-10** (the author on the
board: the move, then the headless plan `20261110-123906-system`; the merge of the sudo runs' trees
the same day): **the proposal is done**; point 8 (the area's name) stays open. Asked by the author on 2026-11-10
("for familiarity, keep the PS5's structure"; `TODO/part3-storage-coverage-title-e.md` Part III, "The PS5's storage layout on
disk"). The file manager of Part I (saves and titles, USB, network) builds on it. Facts:
`research/storage-layout-spec.md`. Fix of 1A (2026-11-10, no new option): under sudo the default
root is the home of SUDO_UID, not root's `$HOME`, and what Ariel makes there is the owner's
(`tools/remote/sudo-tree-move.sh` merges the trees the sudo runs made; `docs/BOARD-FACTS.md`).
Gap closed 2026-11-17: 3A's "the launcher's default library becomes `<root>/user/app/`" had been
done only in the plans (`--games`); the launcher now takes it with no argument, by the same rule
(`system/libs/root_rule.h`), `--games` kept for tests and `--no-games` added (`shell/README.md`).

## What is needed

Today the title sees the PS5's mount names (`/app0`, `/data`, `/download0`, `/temp0`,
`/savedata<N>`), but the host keeps one folder per title (`$XDG_DATA_HOME/ariel/<title id>/`,
saves in `savedata/u<user, decimal>/<name>/`) and runs titles from `~/ariel-lab/games/<folder>/`
(`docs/PS5-ALIGNMENT.md`, "Known deviations"). Wanted: one root on the board that holds the
console's own tree, every piece of the system resolving into it, the existing folders moved once
with nothing lost, and a backup unit the file manager can copy.

## Facts from the sources

Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree"; details and every
citation in the spec.

| Fact | Rank, source |
|---|---|
| Installed titles live at `/user/app/<title id>/` (on extended storage `/mnt/ext0/user/app/`); updates in `/user/patch/`, add-ons in `/user/addcont/<title id>/`; the system's list of them is `/system_data/priv/mms/app.db` | 4: ps5-pkg-manager `914311f` |
| The console keeps a title as a package image, mounted at `/mnt/sandbox/pfsmnt/<title id>-app0/` while it runs; the author's dumps are the unpacked tree of that mount | 4: PS-Mac-Tools `8d982e0` |
| A user's home is `/user/home/<user id as %08x>/` | 4: firmware disassembly, 13.60 (AnyPS5 note `debt/libSceUserService.md:269`) |
| PS5 saves are under `/user/home/<user id>/savedata_prospero/`, PS4 saves under `.../savedata/` | 4, **unconfirmed**: psdevwiki read through a search summary only (the page refuses the fetcher) |
| A save is an image the system makes (`sceFsCreatePprPfsSaveDataImage`) and mounts for the run; download and temporary data are UFS file systems made per title (`sceFsUfsMkfsProspero{DownloadData,ApplicationTemporaryData}`) | 4: export names (AnyPS5 note `debt/libSceFsInternalForVsh.md:47,67,99,100`) |
| Where download data, temporary data and the save images sit on the console's disk | none: a gap |
| The console has a writable `/data` mount (homebrew keeps its files there); whether a retail title's sandbox sees it | 4: measured (AnyPS5 note `debt/libkernel_sys.md:382`); for retail titles a gap |
| System data: `/system_data/priv/home/user_list.dat` (users), `/system_data/priv/appmeta/<title id>/` and `/user/appmeta/<title id>/` (metadata copies), `/user/trophy2/nobackup/...` | 4: AnyPS5 notes, ps5-pkg-manager, PS-Mac-Tools |
| No title code in the dump names `/user/home`, `savedata_prospero` or `/user/app`: titles see only their mounts | 2: `strings` of the four executables and their modules |
| Ariel's first user is `0x10000000` (`system/libs/process.h:153`), so its home is `/user/home/10000000` | 1 |

## Options

### 1. The root

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One folder, `$ARIEL_ROOT`, default `~/ariel-lab/root/`, holding the console's top level**: `user/`, `system_data/`, `data/` (and later `system/`, `mnt/`). On the Phase 6 image the same tree is the data partition (`docs/MINI-SYSTEM.md`) | The console's paths 1:1 under one prefix; no sudo; the file manager and backups see one tree; tests point it at a temporary folder | A prefix the console does not have (its tree is at `/`) |
| B | The tree at the board's real `/user`, `/system_data`, `/data` | Paths identical to the console's | Needs root to make and to write; mixes with Fedora's `/`; tests cannot isolate it |

### 2. Who resolves paths into it

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One resolver in the runtime**, `ariel_root_path(char *out, size_t n, const char *console_path)`: `"/user/home/10000000/..."` -> `<root>/user/home/10000000/...` (`process.h`, used by `kernel_file.c`, `savedata.c`, `app_content.c`); the launcher reads `$ARIEL_ROOT` the same way | One place knows the root; every caller writes the console's own path, so the code reads like the console | One more helper |
| B | Each file keeps building its own host path | No change in shape | Four copies of the layout, which is how it drifted per title today |

### 3. Installed titles

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **`<root>/user/app/<title id>/` holds the title's unpacked `app0` tree** (the dump as it is); the folder name is the `titleId` of its `param.json`. The launcher's default library becomes `<root>/user/app/` (`--games` stays for tests). `/app0` stays read only | The console's place and name; the launcher's model (the folder is the library) unchanged | The console keeps an image there, Ariel the unpacked tree (a deviation, recorded): the image is encrypted and not Ariel's to make |
| B | Keep `~/ariel-lab/games/<folder>/` | Nothing moves | What the author asked against |

`/user/appmeta/` and `app.db` are not made: the launcher reads `sce_sys/` in place. (Since 2026-11-17 the
launcher keeps one file of its own in `/user/appmeta/<title id>/`, the backdrop's framed copy,
`shell/README.md` "(c): the copy on disk"; the console's own copies are still not made. Since 2026-12-10 it also
keeps one file in `app.db`'s folder, `/system_data/priv/mms/ariel-played`, the last time each title was played for
Home's row order; Ariel's name and form, not `app.db`: `shell/launcher/played.h`.) They come
with installing from packages, if ever.

### 4. Save data

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A plain folder per save at `<root>/user/home/<user %08x>/savedata_prospero/<title id>/<dir name>/`**, mounted as today at `/savedata<N>`. The layout below `savedata_prospero/` is not in the sources: `<title id>/<dir name>/` is Ariel's choice, marked as such | The console's place for each user's saves; a title cannot tell a folder from an image (it sees the mount); backup = a copy; the tests read the files | Not an image: the size limit of `sceSaveDataMount3`'s blocks is still not enforced (as today) |
| B | One image file per save (a loop-mounted file system sized from the blocks) | The console's form; the size limit would be the file system's | Root for every mount; nothing a title observes changes; the console's image format is not ours to make anyway |

### 5. The title's other mounts

The console's places for these are a gap, so the names are Ariel's, kept under the tree they
belong to and marked "Ariel's name" in the spec:

| Mount | **Recommended** (A) | Alternative (B) |
|---|---|---|
| `/download0` | `<root>/user/download/<title id>/` | beside the save data in the user's home (wrong: download data is per title, not per user) |
| `/temp0` | `<root>/user/temp/<title id>/`, emptied when the title starts (temporary data, as `app_content.c` makes it today) | under `/tmp` (lost on reboot: what "temporary" may mean on the console is not measured) |
| `/data` | **`<root>/data/`, one mount shared by all titles**, as the console's measured `/data` is one mount (homebrew titles address `/data/<their own folder>/`) | `<root>/data/<title id>/`, private per title (today's behaviour; not the console's: title H's own paths under `/data` would then sit one level deeper than on a console, unseen by it but different) |

### 6. The one-time move on the board

A script `tools/storage-move.sh` (bash, no sudo, run by the author: it moves their files):

1. A dry run by default: prints each move, touches nothing. `--apply` does it.
2. `~/ariel-lab/games/<folder>/` -> `<root>/user/app/<titleId>/` (a `mv` on the same file
   system, instant); the old folder name becomes a link to the new place, so the existing plans
   (`~/ariel-lab/private/<gameX>/title` -> `games/<folder>`) keep working until they are updated
   in the same commit as the code.
3. Per `~/.local/share/ariel/<title id>/`: `savedata/u<decimal>/<name>/` ->
   `user/home/<%08x>/savedata_prospero/<title id>/<name>/`; `download0/` ->
   `user/download/<title id>/`; `data/` -> merged into `<root>/data/` (refuses on any name clash
   and stops); `data.s20-before` -> `<root>/data.s20-before/<title id>/` kept as it is; `temp0/`
   dropped (temporary).
4. Nothing is deleted: the emptied `~/.local/share/ariel/` stays until the author removes it; the
   script ends with a listing of the new tree and a byte count per title before and after.

### 7. The backup unit (for the file manager, Part I)

| | Model |
|---|---|
| **A** (recommended) | **One user's saves of one title**: `user/home/<user>/savedata_prospero/<title id>/`, copied whole. The save data API addresses one save by user, title and dir name (`sceSaveDataBackup`'s record: user id, title id, dir name, fingerprint; AnyPS5 `SceTypes.hpp:1825-1832`, rank 6), so a title's folder is the union of its saves; the shape of the console's own backup file is a gap. A whole-user backup is the union. `nobackup/` folders (trophy, UDS) are left out, as their name says. Titles themselves are not backed up (they come from the owner's dumps) |
| B | The whole root as one archive | Simple, but mixes titles, saves and system data |

## Steps and checks

1. **CPU, no board** (`make -C system check` in `ariel-dev:f44`):
   - `test_files`: with `ARIEL_ROOT` set to a temporary folder, `/data`, `/download0`, `/temp0`
     land at the paths of options 5A, made at the first call; `/temp0` emptied at start.
     Controls: the old `$XDG_DATA_HOME/ariel/<id>/data` path must not appear; a second title id
     sees the same `/data` files (shared) but its own `/download0`.
   - `test_savedata`: a save of user `0x10000000` lands at
     `user/home/10000000/savedata_prospero/<id>/<name>/`. Controls: user `0x10000001` does not
     see it; the decimal `u268435456` folder must not exist.
   - `storage-move.sh` on a synthetic tree (the board's shape, small files): the dry run touches
     nothing (byte-identical before and after), `--apply` gives the new tree with the same bytes;
     controls: a `/data` name clash stops it, a second run is a no-op.
   - The launcher's `param_test` / `--dump` with `--games <root>/user/app`.
2. **The board, no screen** (`gfx-ok`, after the author ran the move): `run-a,run-b,run-c,run-h`
   as before, each run's `[file]` lines showing the new paths; title H finds its old `/data`; the
   saves of A and B still there (their `sceSaveDataDirNameSearch` hits, in the log).
3. **On screen** (the author): `launcher-play` from `<root>/user/app/`.
4. Documents: `research/libkernel-spec/files-model.md` ("Ariel"), `research/libSceSaveData-spec.md`
   (policy line), `docs/PS5-ALIGNMENT.md` (the "Known deviations" row becomes the folder-vs-image
   deviation only), `sdk/PROPOSAL-game-library.md` (status line: the library moved),
   `shell/README.md`, `tests/plans/*.tests`, `docs/WORKFLOW.md`, `TODO.md`.

## To decide

1. One root `$ARIEL_ROOT`, default `~/ariel-lab/root/`, with the console's top level inside (**A**)?
2. One resolver taking the console's own paths (**A**)?
3. Installed titles at `<root>/user/app/<title id>/`, unpacked, the launcher's default library
   (**A**)?
4. Saves as plain folders at `user/home/<%08x>/savedata_prospero/<title id>/<dir name>/` (**A**)?
5. `/download0` and `/temp0` per title under `user/`, `/data` one shared mount (**A**)? (B keeps
   `/data` private per title.)
6. The move script as in point 6, dry run first, run by the author?
7. The backup unit = one user's saves of one title (**A**)?
8. Before implementing: the author reads `psdevwiki.com/ps5/Save_Data` in a browser and confirms
   `savedata_prospero` (the one rank-4 row read only through a summary)?
