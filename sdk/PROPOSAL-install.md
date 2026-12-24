# Proposal: title H's installs, `/mnt/sandbox` and the console's installer (2026-11-15)

Status: **2A and 3A superseded 2026-11-17 by `sdk/PROPOSAL-homebrew-install.md`** (approved:
H's source showed its refusal is a missing `/data/homebrew`; H now installs, Ariel playing
ShadowMountPlus's role; 1D stays). Before that: **approved 2026-11-16, the recommended options** (the author: "Vamos implementar esse
plano em uma nova sessão": 1D, 2A, 3A, 4). Proposed 2026-11-15, corrected 2026-11-16. On the author's
question "is this aligned with how the PS5 works?", the recommendations changed: 1A rested on a
listing no source gives, so 1D (the alias only) is recommended now, and 2A replaces 2C.
**Implemented 2026-11-16**: 1D in `system/libs/kernel_file.c` (`sandbox_alias`, called from
`normalize`), the test of 4 in `system/test_files.c` (17 checks); both controls fail as they
must (no alias: the first 10 checks; any id accepted: only the last). 2A and 3A need no code.
**Corrected again 2026-11-16 after a review of that implementation** (the author: "Corrija a
proposta e siga com a implementação corrigida", which approves the corrected 1D below): the
first build answered `ENOENT` for `stat` of `/mnt/sandbox/<own id>_000`, while its `app0`
resolved. No FreeBSD kernel gives that answer, and it contradicted this proposal's own expected
outcome for H (its `lstat` answering 1 for its own id). The alias also missed the module loader's
path lookup (`ariel_app0_path`), and the logs showed only the rewritten path.
Part III, title H
(`TODO/now.md`, "Now": "an install answers H's own 'The location isn't available'").

## Why

From the launcher (`20261115-175619-phase7-kms`) H's interface and network work: 24 `https://`
requests answer 200, and its store lists and shows apps. Both install attempts fail at once with
H's own error, before any package is downloaded. The two things in the log that Ariel does not
have are `/mnt/sandbox` (opened before each attempt, `ENOENT`) and the console's installer module
(`/system/common/lib/libSceAppInstUtil.sprx`, `ENOENT` at start-up, H logs
`title registry rc=0x80020002`). Giving a title a new path or a new system module changes the
system, so it is proposed first (`CLAUDE.md`, rule 4).

## What title H does (read in its binary)

Method: the flat image of `eboot.bin` by its `PT_LOAD` segments (`tools/ps5scan/ps5scan.py`,
`Elf`); the GOT slots named through the JUMP_SLOT / GLOB_DAT relocations and
`system/libs/nid_table.c`; `objdump -D -b binary -m i386:x86-64`. Addresses are `eboot.bin+`
offsets. H is a homebrew store written by third parties for jailbroken consoles, so what it shows
ranks 4 at best (`research/storage-layout-spec.md`, "Sources"). Per the `next_prompt` rule, only
what it does with console paths is recorded here, not its own paths or text.

- **The installer module is used for uninstall only.** `+0xbba00` loads
  `libSceAppInstUtil.sprx` with `sceKernelLoadStartModule` and takes two symbols with
  `sceKernelDlsym`: `sceAppInstUtilInitialize` and `sceAppInstUtilAppUnInstall`. No other
  installer function is looked up. `+0xbbad0` checks a 9-character title id before an uninstall.
  When the module is missing, H keeps running (its own `rc` line, no trap).
- **`/mnt/sandbox` is H's "is this title installed" check.** `+0xcb3c0` takes a title id (which
  must be four capitals and five digits, and not `CUSA` or `NPXS`, checked at `+0x6b2d0`). It lists
  `/mnt/sandbox` through `opendir` / `readdir` (`+0xcafa0`) and looks for that id's entry. If the
  listing fails, it falls back to `lstat("/mnt/sandbox/<id>_000")`. It answers 1 when the id is
  there, 0 when it is not, and -1 when it cannot tell. The start of a job (`+0xa8d6`) lists the
  folder too and keeps whether the listing worked in the store's state (`+0x4e0` of that object).
- **The failing check.** The install job (`+0x9c250`) stats the destination
  (`<location>/<id>`, `+0x9a0f0`: a directory 1, missing 0, a file 2, anything else 3) and then calls
  the location check `+0x9f710`. That check answers "The location isn't available" in exactly
  four cases: its first string is empty, the title id fails `+0x6b2d0`, the location is not a
  clean absolute path (`+0xc8190`: a leading `/`, at most 1023 bytes, no control characters, no
  `.` or `..` part, no backslash), or the location is `/`. When asked, it also requires the
  location to be one of the roots its mount payload scans. The location comes from the job
  (`+0x318` of the job object). **Which of the four cases fired is not settled statically.** The
  log shows no failed `stat` before the error, so the destination's `stat` ran under a mounted
  path or was not made (Ariel logs a `stat` only when no mount matches,
  `system/libs/kernel_file.c:847`).
- **Where H installs.** By its messages and the paths it probes (`/mnt/ext0..1`, `/mnt/usb0..7`
  and `/data`), H installs an app as a plain folder in a root that a homebrew mount payload
  (ShadowMountPlus, by H's own messages) scans. On a jailbroken console that payload mounts the
  folder and registers the title. H also launches its helper executable through a local ELF
  loader socket; on Ariel that connect is refused (`[STORE] worker: the loader did not answer
  (0x8041013d)` in the same log).

## Facts

| Fact | Level, source |
|---|---|
| A title's own package is also visible as `/mnt/sandbox/<title id>_000/app0` | 4: title H names this form for its own id; AnyPS5 aliases it (`AppMetadata.cpp:62-65,85-97`), one emulator, so rank 6 by itself (`research/storage-layout-spec.md:35` labels the row 5); `research/libkernel-spec/files-model.md:80` |
| No retail title in the dump names `/mnt/sandbox` | 2: `strings` of the `eboot.bin` of every non-H title folder in `private/games/`, 0 matches, read 2026-11-15 |
| Ariel refuses a create, write or truncate under `/app0` with EROFS | 1: `system/libs/kernel_file.c:15,597-598,982-997` |
| Installed titles' package images are mounted at `/mnt/sandbox/pfsmnt/<title id>-app0/` | 4: PS-Mac-Tools (`research/storage-layout-spec.md:56,76`) |
| What a retail, sandboxed title gets from `opendir("/mnt/sandbox")` (which entries, or a refusal) | **Not known**: no source read lists it. H's `<id>_000` lookup is what a jailbroken process saw |
| AnyPS5 aliases `/mnt/sandbox/<id>_000/app0` but gives no listing of `/mnt/sandbox` itself | 5: AnyPS5 `AppMetadata.cpp:62-65` (a path alias only) |
| AnyPS5's `sceAppInstUtilAppUnInstall` and the other uninstall calls are "not implemented, return 0" | 6: AnyPS5 `5e58891` `core/libs/prx/libSceAppInstUtil/Export.cpp:97-117`. No usable source for what an uninstall does |
| Ariel answers `ENOENT` for any path outside its mounts | 1: `system/libs/kernel_file.c:593,847,1000,1344` |
| Ariel's `dlopen` of a module it does not provide answers NULL; `sceKernelLoadStartModule` answers `ENOENT` (`0x80020002`) | 1: `research/libkernel-spec/batch3.md`, "Modules"; the run's `[load]` line |
| H's install route (a folder in a homebrew mount root, then a payload that mounts and registers it) is not PS5 system software; the console's own install route is the system's package installer | 2/4: no retail title in the dump (A, B, C) names a homebrew root (their `strings`, `research/storage-layout-spec.md`, "Sources"); H's own messages name the payload |

## Options

**1. `/mnt/sandbox` for a title**

- **1D (recommended, corrected 2026-11-16): the alias, with its parent folders.**
  `/mnt/sandbox/<own title id>_000/app0` resolves to `/app0`, with the same read-only rules
  (EROFS for a write), in every call that takes a path: the file calls and the module loader's
  lookup (`sceKernelLoadStartModule`, which resolves through `ariel_app0_path`). The folders the
  path passes through (`/mnt`, `/mnt/sandbox`, `/mnt/sandbox/<own id>_000`) exist for `stat`,
  `lstat` and `access`: on FreeBSD a path resolves only when the kernel can look up each folder
  above it, and `stat` of a folder needs only that lookup (FreeBSD semantics, the same kind of
  reason as EROFS in `research/libkernel-spec/files-model.md`; not checked in a PS5 source). They
  answer a read-only folder with `/app0`'s attributes (mode `0555`, `/app0`'s times and inode):
  no source gives their own, so `/app0`'s are reused and this is said here. A write check on them
  (`access` W) is EROFS, as on `/app0`. What a title gets from **listing** them, or opening them,
  is not known: that stays `ENOENT` as before (the approved rule that a title sees only its
  mounts, `sdk/PROPOSAL-storage-layout.md`), an inconsistency recorded as open. Any other id,
  and any other name under `<own id>_000` (`data` and the rest), stay `ENOENT`. Each use of the
  alias is logged with the title's path and the `/app0` path it became. For H: its listing still
  fails, so its fallback `lstat` answers 1 for its own id and -1 ("can't tell") for any other.
  That is the same outcome for installs as today.
- 1A: a read-only folder that lists only the title's own `<title id>_000`. No source says what a
  retail title gets from listing `/mnt/sandbox`: H's lookup of other titles' ids shows what a
  jailbroken process saw, and AnyPS5 gives an alias, not a listing. The listing would be
  Ariel's invention, made only to change a homebrew title's answer (no retail title names the
  path).
- 1B: list every title in Ariel's library as `<id>_000`. This is what a jailbroken process sees,
  not a title's sandbox, so it is further from the PS5.
- 1C: keep `ENOENT` for all of it (today). This is the strictest choice. It costs nothing,
  because no retail title in the dump uses the alias either. It may also be the most faithful:
  the alias's only witnesses are a jailbroken process (H) and an emulator, and if a retail
  title's process is confined to its own root (the PS4's known model) it does not see
  `/mnt/sandbox` at all. No source read here says so for the PS5; finding one is open
  (`TODO/now.md`). Until then 1D stays.

**2. H's installs (what becomes of the folder H would write)**

- **2A (recommended, the closest to the PS5): the console's install route only.** Ariel gives
  what a PS5 system gives (the package installer, when a title calls it with a source for what it
  does). It does not play the jailbreak payload's role. H's refusal ("The location isn't
  available") is the faithful answer: a retail PS5 has no payload to mount the folder H writes,
  and would not run H at all. It is recorded as H's expected behaviour on a console, not as an
  Ariel defect (`TODO.md`, title H). H's store, browsing and downloads stay as they are. **What
  this means in practice: installing from H does not work on Ariel.**
- 2B: Ariel plays the mount payload's role. An app folder H writes into one of its roots inside
  H's `/data` becomes an entry in Ariel's library (`sdk/PROPOSAL-game-library.md`) that the
  launcher can start. This is the only option that would make H's installs work end to end. It
  adds a layer that no PS5 system has, so it is a deliberate deviation with its own row in
  `docs/PS5-ALIGNMENT.md`, "Known deviations". It also needs H's helper-loader socket (or proof
  that installs do not need the helper), a library change, and the exact failing case of
  `+0x9f710` found first. Each of those would be its own proposal.
- 2C: decide after a board run. That run depended on 1A, which has no source, so it is no longer
  proposed.

**3. `libSceAppInstUtil`**

- **3A (recommended): keep it absent.** H handles the missing module itself (no trap). The only
  calls H takes from it are `Initialize` and `AppUnInstall`, and the only source for the uninstall
  is a "not implemented, return 0" (rank 6). Returning 0 for an uninstall that removes nothing
  would be a false success (`no-false-positive stubs`). It is written when a title's
  install / uninstall is in scope, with a source for what it does.
- 3B: provide `Initialize` and `AppUnInstall` now, with the uninstall removing the library
  entry of option 2B. This only makes sense with 2B.

**4. Test and control (for 1D)**

`system/test_files`: a file under `/mnt/sandbox/<own id>_000/app0/` opens and reads the same
bytes as under `/app0/`, and `stat` gives the same size; `lstat` of the alias' `app0` is a
directory; a create under the alias is EROFS, as under `/app0`; `opendir("/mnt/sandbox")`,
`/mnt/sandbox/<own id>_000/data` and `/mnt/sandbox/<other id>_000/app0` stay `ENOENT`.
Added with the correction: `stat` / `lstat` of `/mnt`, `/mnt/sandbox` and
`/mnt/sandbox/<own id>_000` (with or without a trailing `/`) give a folder, mode `040555`;
`access` W on them is EROFS; `stat` of `/mnt/sandbox/<other id>_000` and of `/mnt/sandbox/x`
stay `ENOENT`; `ariel_app0_path` resolves a path under the alias to the same host file as under
`/app0`. Controls: today's build (`ENOENT` for the alias) must fail the first check, and an alias that
ignores the id (any `<id>_000` accepted) must fail the last one; a build without the parent
folders fails their checks, parent folders that accept any id fail the other-id check, and a
module lookup without the alias fails its check. No board run is needed for 1D. A
headless `run-h` (gfx-ok) only confirms that H starts as before.

## Recommendation

1D (corrected), 2A, 3A, 4 as written. 1D adds only the path the sources name and the parent
folders FreeBSD needs for it to resolve; their attributes are `/app0`'s, said as such, and their
listing stays unknown. 2A keeps Ariel a
console, not a jailbreak environment: H's install refusal is the answer a PS5 gives, and it is
recorded as such. 2B stays open as the one route that would make H install, as a deliberate
deviation, if the author wants it.

## To decide

1. `/mnt/sandbox`: 1D, 1A, 1B or 1C?
2. H's installs: 2A or 2B?
3. `libSceAppInstUtil`: 3A or 3B?
4. The test in 4: as written?
