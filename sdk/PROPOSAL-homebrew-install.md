# Proposal: title H installs apps, by the homebrew console's own rules (2026-11-17)

Status: **approved 2026-11-17** ("Prossiga": 1A, 2A, 3A, 4A as recommended). **Step 1 done
2026-11-17** (CPU): 1A in `system/libs/kernel_file.c` (`homebrew_root_init`, `test_files` 3 new
checks); 2A in `shell/launcher/register.h` with the library read again after each title and every
scan interval (`shell/register_test.sh` 19/19; planted controls: no stability rule, no
`eboot.bin` check, depth ignored, `scanpath` adding instead of replacing, and the launcher of before,
each seen); 3A in `system/libs/app_inst_util.c` (`test_appinstutil` 19, both controls seen).
Steps 2 and 3 (the board) open. **Amended 2026-11-18** (the author: "Prossiga com a correção
recomendada e alinhada com o PS5", approving A1-A3 below as recommended): when the scan runs is
ShadowMountPlus's event-driven scheduler, not a fixed 15 s cadence; registering also while a
title runs; an "installed" event for the UI track (section "Amendment 2026-11-18"). **Amendment
done 2026-11-18** (CPU: `shell/launcher/register.h`, `shell/reg_sched_test`, 3 controls seen;
the board's step 3 still open). Asked by the author on 2026-11-17: "make
installing from the store possible; the app does not know it runs on the BC-250, so either
something real or a faithful simulation of the behaviour". This reopens option 2 of
`sdk/PROPOSAL-install.md` (2A approved 2026-11-16: "installing from H does not work on Ariel");
if approved, 2A is superseded by this proposal and `PROPOSAL-install.md` gets a status line
saying so. Part III, title H.

## Why

Title H (an open-source homebrew store, `PPSA99000`) answers every install with "The location
isn't available" (board run `20261116-224544-shell-kms`, `launcher-play.log:3776, 3920, 4268`).
`PROPOSAL-install.md` read H's binary and could not settle which check fails. H's source is
public, so that question can now be read rather than guessed, and the answer changes the plan: the
missing piece is a folder, not a jailbreak service.

## Sources

| Source | Rank | What it is |
|---|---|---|
| `github.com/darkxex/ProsperoStore`, tag `v1.000.116` (`22d5a44`, the version of the dump: `sce_sys/param.json` `contentVersion` 01.000.116), read 2026-11-17; the same lines checked at `v1.000.120` (`0e1f031`). GPL-3.0-or-later | **1 for what H does** (its own source at its own version); 4 for what it says about a console (a store for jailbroken consoles) | H's install transaction, its locations, its worker launch, its title registry |
| `github.com/drakmor/ShadowMountPlus`, commit `3530d8d` (2026-08-28), read 2026-11-17 | 4 (a jailbreak payload: what it does on a console) | The payload H names as the one that "puts installed apps on the home screen": its scan roots, its rules for a title folder, its registration |
| `github.com/ps5-payload-dev/elfldr`, branch master, read 2026-11-17 | 4 | The ELF loader on TCP port 9021 that H sends its worker to |
| H's binary, `private/games/PPSA99000/` (`strings`, the `lapy-manifest.json`, the symbol names of `store-worker.elf` and `lapy.elf`) | 2 for the dump's own files | Agreement between the binary and the source; what the helpers are |
| The board log above, and `20261115-175619-phase7-kms` | 1 | What H did on Ariel |

## Facts

| Fact | Source |
|---|---|
| A new install goes to `settings_.location`, whose default is `/data/homebrew` | H `src/app/store.hpp:102`, `src/app/store.cpp:2892`; `kInternalLocation = "/data/homebrew"`, `store.hpp:31` |
| The transaction answers "The location isn't available" when the store folder, the title id or the location string is bad (`transaction.cpp:45-48`), **or when the location is not an existing directory** (`transaction.cpp:573-574`), or when free space cannot be read (`transaction.cpp:624-625, 640-641`) | H `src/install/transaction.cpp` |
| On the board, H's store folder exists (`/data/prosperostore`, written all run), the title id is a catalog id (the app Hb), `/data/homebrew` is a clean absolute path and one of the default roots (`locations.cpp:149`), and **`<root>/data/homebrew` does not exist** on the board: `~/ariel-lab/root/data/` holds only `prosperostore` (`ls` on the board, 2026-11-17). So the check that fires is `transaction.cpp:574`, the missing folder. Strong inference: H's own trace of that line is compiled only with `STORE_DEBUG_TRACE` | the log; `ls -la ~/ariel-lab/root/data/` on the board |
| ShadowMountPlus does not create its scan roots. `/data/homebrew` is only a place it looks in (`include/sm_paths.h:29`), and none of the folders it makes is one of them (`src/main.c:429,479`, `src/sm_filesystem.c:635,792,891`, `src/sm_image.c:691-694`, `src/sm_install.c:166-239`). On a jailbroken console the user or another tool makes it | ShadowMountPlus |
| **The worker is optional.** When `environment.unpack` (the worker) is absent or fails, H extracts the ZIP itself (`transaction.cpp:650-658`, `extract_archive`, miniz linked into `eboot.bin`: 4 `mz_zip` strings); the result line says `worker=0` | H `src/install/transaction.cpp`; `strings eboot.bin` |
| The worker is sent raw, no header, to `127.0.0.1:9021`; the socket then carries the `PSW1` line protocol (`extract`, `store`, `remove`, `reclaim`, `unregister`) | H `src/system/worker_launch.cpp`, `src/install/worker.hpp:14-28` |
| `lapy.elf` is a privilege-escalation helper for a real console (its symbols swap process credentials and write kernel memory); H skips it when it already sees itself elevated (`[STORE] elevation status=0 path=existing`): Ariel's `geteuid()` answers 0 (`system/libs/kernel_sysinfo.c:117`) | H's binary; the log line 267 |
| A package is a ZIP whose root holds `sce_sys/param.json`; it is staged in `<drive>/prosperostore/staging`, then moved to `<location>/<title id>`, `param.json` last; files are made `0777` | H `transaction.cpp:59-82`, README |
| H finds installed apps by scanning its roots for `sce_sys/param.json` (not `eboot.bin`) and owns those with a receipt in `/data/prosperostore/receipts` | H `src/system/inventory.cpp` |
| H does not register a title itself; on a jailbroken console ShadowMountPlus does. A title folder is one under a scan root that has `sce_sys/param.json`, and it counts only once its `sce_sys` has been still for 10 s (`stability_wait_seconds`). The console then has the app's files at `/system_ex/app/<id>` (a null mount, nothing copied) and, at `/user/app/<id>/`, a copy of `sce_sys` and a `mount.lnk` that names the original folder; the title is installed by the system's own call, `sceAppInstUtilAppInstallTitleDir`, or `sceAppInstUtilAppInstallAll` from firmware 12 on. New folders are looked for every 15 s (`scan_interval_seconds`). **Corrected 2026-11-18:** the 15 s is only the full resync; the scans are driven by directory events (`src/sm_scanner.c`, see "Amendment 2026-11-18") | ShadowMountPlus `sm_scan.c`, `sm_stability.c`, `sm_filesystem.c:861-958`, `sm_install.c`, `include/sm_limits.h:6`, `config.ini.example` |
| H's uninstall removes the app's folder and then calls `sceAppInstUtilInitialize` + `sceAppInstUtilAppUnInstall(title id)` from `libSceAppInstUtil.sprx`, in the app (`title_registry.cpp:38-43`) or through the worker's `unregister`; Ariel has no such module today (`[load] ... libSceAppInstUtil.sprx: ... ENOENT`, H logs `title registry rc=0x80020002`) | H; the log line 86, 89 |
| What `sceAppInstUtilAppUnInstall` returns for a title that is not installed | **Not known** (no source) |

## What this means

On a jailbroken PS5 with ShadowMountPlus, three things make H's install work: a writable
`/data/homebrew`, H's own code (download, check, unpack, move), and ShadowMountPlus putting the
new folder on the home screen. The ELF loader and `lapy.elf` are not needed for that. On Ariel the
first is missing and the third has no counterpart. Ariel's library is already "the folder is the
library" (`<root>/user/app`, `sdk/PROPOSAL-storage-layout.md` 3A), which is the same idea as a
ShadowMountPlus scan root.

## Options

**1. The install folder `/data/homebrew`**

- **1A (recommended): the system makes `<root>/data/homebrew` when it sets up the root**, once,
  owner the root's owner (SUDO_UID under sudo, as the rest of the tree), mode `0777` as H makes
  its files. One folder, named by both H and ShadowMountPlus as the default; nothing else of the
  homebrew tree is made. Recorded as Ariel's (ShadowMountPlus does not make it).
- 1B: the author makes it by hand (as on a jailbroken console). Nothing in the system changes, but
  every new board or ArielOS image needs the step, against "no extra steps".

**2. Putting an installed app on the home screen (ShadowMountPlus's role)**

- **2A (recommended): the system registers the folders of the scan roots into `/user/app`.** The
  launcher, at start, after each title returns and every 15 s in the menu, scans the roots that
  ShadowMountPlus would scan and that exist in Ariel's tree: `scanpath=` lines of
  `/data/shadowmount/config.ini` and the folders of `manual.lst` when present, else
  `/data/homebrew` and `/data/etaHEN/games` (`/mnt/ext*`, `/mnt/usb*` are not part of Ariel's
  tree), depth 1 (`scan_depth` / `recursive_scan` honoured up to 2). A folder is registered when it
  holds `sce_sys/param.json` with a valid `titleId` and `eboot.bin`, and its `sce_sys` has not
  changed for 10 s. Registering is a symbolic link `<root>/user/app/<title id>` -> the folder: the
  counterpart of ShadowMountPlus's null mount (the app's files stay where H wrote them, the
  system sees them under its own app folder). A title id already in `/user/app` as a real folder
  (a dump) is not replaced: logged. A link whose folder is gone is skipped by the library
  (logged), as an app whose files were removed outside the system.
- 2B: ShadowMountPlus's own layout: `/user/app/<id>/` holds a copy of `sce_sys/` and a
  `mount.lnk` file naming the source, and the launcher follows `mount.lnk`. Closer to the files
  ShadowMountPlus writes, but Ariel's `/user/app/<id>` is already the whole `app0` tree (a
  recorded deviation), so this would give `/user/app` two shapes.
- 2C: no registration: the launcher lists the scan roots as a second library. Simplest, but the
  system would not know the app as installed (no `/user/app/<id>`), and an uninstall would have
  nothing to remove.

**3. `libSceAppInstUtil` (H's uninstall)**

- **3A (recommended): provide `sceAppInstUtilInitialize` and `sceAppInstUtilAppUnInstall`.**
  `Initialize` answers 0. `AppUnInstall(id)` removes the registration of option 2A (the link
  `<root>/user/app/<id>`) and answers 0; it never removes a real folder (a dump) nor the app's
  files (H removes those itself before the call). For an id that is not registered, the answer is
  not known: Ariel stops the run naming it (the rule of `no false-positive stubs`), until a source
  gives the code. `research/libSceAppInstUtil-spec.md` records the two functions and what is not
  known.
- 3B: keep it absent (`PROPOSAL-install.md` 3A). H's uninstall then removes the files and logs the
  module error; the link stays and the launcher skips it. Works, but leaves a dead entry until the
  next scan cleans it, which ShadowMountPlus does not do.

**4. The payload loader on port 9021 and H's helpers**

- **4A (recommended): not now.** H installs without its worker (fact above); the worker only makes
  unpacking faster and fixes ownership. A loader that runs any ELF sent to a socket is a code
  execution service, a deliberate deviation of its own, and would need a payload mode in the
  loader (`R_X86_64_RELATIVE` only, the payload's own import resolver). `lapy.elf` is never run in
  any option: Ariel gives no kernel memory access, and H does not ask for it while it sees
  itself elevated.
- 4B: a loader on `127.0.0.1:9021` only (never the LAN), running the payload as an Ariel process
  with the socket as its standard streams. Its own proposal, if H's worker is ever wanted.

## Deviation to record (`docs/PS5-ALIGNMENT.md`, "Known deviations")

"Folders under the homebrew scan roots (`/data/homebrew`, `/data/etaHEN/games`, ShadowMountPlus's
`scanpath`) become installed titles": a retail PS5 installs only packages through its own
installer. Ariel plays the role ShadowMountPlus plays on a jailbroken console, because the titles
that install this way (homebrew stores) are written for that console. What it costs later: a
second way into `/user/app` beside the dumps; a package installer, if ever written, is separate.

## Steps and checks

1. **CPU, no board.**
   - `make -C shell check`: a test of the registration on synthetic roots: a folder with
     `sce_sys/param.json` + `eboot.bin` older than 10 s is linked as `user/app/<id>` and listed
     by `--dump`; controls: a folder whose `sce_sys` changed 2 s ago is not linked; a folder
     without `eboot.bin` is not linked; a real `user/app/<id>` folder is not replaced; a
     `scanpath=` in `config.ini` replaces the defaults; a dead link is skipped with its line.
   - `make -C system check`: `test_appinstutil`: `AppUnInstall` of a registered id removes only
     the link (the folder's bytes unchanged) and answers 0; of a dump folder, the folder stays
     and the run stops naming it; of an unknown id, the run stops. Controls: an implementation
     that removes the folder fails the first check; one that answers 0 for an unknown id fails
     the last.
   - The root's setup makes `data/homebrew` (option 1A), with its owner under sudo (the case of
     `test_files`' ownership check).
2. **The board, no screen** (`gfx-ok`): `run-h` as before, its log showing `/data/homebrew`
   present; nothing else changes headless (an install needs the pad).
3. **On screen** (the author, `launcher-play`): in H, install one small app; H shows it
   installed; leave H; within 15 s the launcher lists the app with its cover; start it; back in
   H, uninstall it; the launcher no longer lists it. (Since the amendment of 2026-11-18: the
   `[register] installed: <id>` line about 10 s after H's last write, H still open, and the app
   listed as soon as the launcher shows its screen again.) The objective part, from the log: H's job line
   `operation=install ok=1 ... worker=0`, the launcher's `[library]` line with the new id, the
   `AppUnInstall` line.
4. Documents: `docs/PS5-ALIGNMENT.md` (the deviation), `PROPOSAL-install.md` (status: 2A
   superseded), `research/libSceAppInstUtil-spec.md`, `shell/README.md` ("The library"),
   `TODO.md` (title H), the ArielOS note in `next_prompt-os.md` (the image's root gets the same
   folder).

## Recommendation

1A, 2A, 3A, 4A. The install itself is H's own code, unchanged; Ariel only provides the folder a
jailbroken console has and does what ShadowMountPlus does with it, in the shape of Ariel's
existing library. No jailbreak helper runs and no kernel access is given.

## Amendment 2026-11-18: when the scan runs, and the "installed" event

**Why.** On the board (`20261117-200023-shell-kms`, `20261117-205617-shell-kms`) H installed
two homebrew apps; each was registered and listed 15 s after H returned, in the same session (the
second was then started from the launcher). The author saw the first one only after a new
session: nothing told them it had arrived, and the session ended about when it did. Reading
ShadowMountPlus again showed that this proposal described only half of its timing.

**Facts (ShadowMountPlus `3530d8d`, rank 4: what the payload does on a jailbroken console).**

| Fact | Source |
|---|---|
| It does not wait for the next scan to see a change: any change to a scan root, or to a folder in it down to the scan depth, is noticed when it happens (kqueue vnode events), and so is the creation of a root that was missing | `src/sm_scanner.c:389-394`, `589-601`, `1133-1150`; `src/sm_scan_tree.c:47-116` |
| The root is scanned once 10 s (`stability_wait_seconds`) have passed with no further change in it. There is no such wait when a watched folder is deleted, renamed or revoked | `sm_scanner.c:740-758`, `1224-1227` |
| That scan covers only the root that changed. If one of its folders is still changing, the root is scanned again 10 s later | `sm_scanner.c:1580-1640` |
| Besides, all roots and the manual folders are scanned together every 15 s (`scan_interval_seconds`), or 10 s after such a scan met a folder still changing. No such scan happens during a game (a process of a `PPSA`, `CUSA` or `FAKE` title); one happens as soon as the game is over | `sm_scanner.c:1426-1439`, `1541-1556`; `src/sm_game_lifecycle.c:47-52`, `79-83`, `425-436`, `647-649` |
| A changed root is scanned during a game too: an app that a store writes is registered about 10 s after its last write, the store still open | `sm_scanner.c:1580` (no game check on that path) |
| The stability rule is the same at a game's exit: a folder changed 10 s ago or less is not registered then | `sm_stability.c:14-35` |
| The user is told of each registration by a system notification; when the rich form cannot be sent it reads "Installed: <title id>" | `src/sm_install.c:361-362`, `src/sm_log.c:333-341` |
| A retail PS5's own installer shows a game on Home when its install ends | a third-party user guide only (macmyths.com, no rank in `docs/PS5-ALIGNMENT.md`: a pointer, not evidence); not the path H uses |

**Options.**

- **A1 (recommended): the launcher runs ShadowMountPlus's scheduler.** inotify (Linux's
  counterpart of the kqueue vnode filter) on each root and its folders to the scan depth, and on
  the parent of a missing root; a change makes its root ready 10 s after the latest change (a
  folder's own delete or move: at once); a ready root is scanned alone, an unstable folder re-arms
  it for 10 s; the full resync every 15 s, suspended while a title runs (open on the screen or
  behind Home) and run when it ends, 10 s again after an unstable folder. No new rule: the
  stability wait stays.
- A1': register at once when the title that wrote ends (no stability wait then). Faster than the
  reference and with no source: not recommended.
- **A2 (recommended): register while a title runs.** The dirty-root scans go on while the title
  is on the screen (the link only; the library is read again when the launcher shows it again),
  and on Home with the title kept open (the library read again there).
- **A3 (recommended): an "installed" event in the launcher's state** for the UI track: the
  latest registered app's title id and the time (`struct state` `installed`, `installed_ns`),
  logged as `[register] installed: <id>`. The drawing (where and how the PS5-like notification
  shows, over Home or over a title) is the UI track's; nothing is drawn by this track.

**Checks.** `shell/reg_sched_test` (CPU, `make -C shell check`): the scheduler on a scripted
clock (a change ready at +10 s and pushed by a later one; a delete at once; an unstable folder
re-armed at +10 s; the full resync suspended with a title and run at its end; a dirty root scanned
with a title running) and on a real folder (inotify events from writes in a temporary root; with
`stability_wait_seconds=1`, an app written while "a title runs" is linked at its stability time,
before the title ends). Controls: the fixed cadence of before (no events), no retry at +10 s,
the full resync not suspended, each seen failing its check. `register_test.sh` unchanged.

## To decide

1. `/data/homebrew` made by the system (**1A**) or by hand (1B)?
2. Registration by link into `/user/app` (**2A**), ShadowMountPlus's `mount.lnk` layout (2B), or
   a second library (2C)?
3. `sceAppInstUtilInitialize` / `AppUnInstall` provided (**3A**) or kept absent (3B)?
4. The port-9021 loader: not now (**4A**) or its own proposal (4B)?
5. (Amendment 2026-11-18) ShadowMountPlus's scheduler (**A1**) or a registration at the writer's
   exit (A1')? Registering while a title runs (**A2**)? The "installed" event for the UI track
   (**A3**)? Approved as recommended 2026-11-18.
