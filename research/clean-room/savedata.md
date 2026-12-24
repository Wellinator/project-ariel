# libSceSaveData: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`) of
`system/libs/savedata.c`, the whole file (audit of 2026-12-08: H, functions and on-disk formats derived from a
GPL-2.0-only emulator). It is the whole input of the implementer of step 2: facts with source and rank, the internal
contract, the tests, the open decisions. Where nothing but an implementation says how, it says **implementer's choice**.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; `system/libs/process.h` (the helpers listed in section 5);
  `system/libs/savedata_param.h` (the parameter record's layout; its header comment speaks of the old storage and is
  rewritten in your step); `system/libs/kernel_file.c` (only `ariel_save_mount`, `ariel_save_umount` and their
  comments); `system/libs/nid_table.c` (the 28 rows of section 3); `system/test_savedata.c`; `system/Makefile`; the
  readers of a save's parameters named in section 5 (`system/libs/savedata_dialog.c` `param_read`,
  `shell/launcher/save_list.h`) and their tests; `sdk/PROPOSAL-storage-layout.md` (where saves live); POSIX and Linux
  manual pages.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are evidence for the spec
  writer only); the removed code in any form (`git log -p`, `git show`, `git blame`, `git diff` or an old checkout of
  `system/libs/savedata.c`); `private/license-audit-20261208/`; `research/libSceSaveData-spec.md` (it restates the old
  design step by step; every fact you need from it is restated here); `tools/remote/storage-move*.sh` and
  `tools/remote/sudo-tree-move*.sh` (they name the old files).
- **Run the cut without opening it:** `bash research/clean-room/cuts/savedata.sh` from the repository root. Do not open
  the script or the file before it has run; it prints only counts. Then write the file from scratch, keeping its name
  and its first line `// SPDX-License-Identifier: MIT`.
- A fact cited to an emulator is restated here as a fact about the console's interface; you do not need the source.
  Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): 2 a title's own code or run (Ariel's board logs under
  `captures/`, call sites recorded in `research/`); 4 a third party's measurement or firmware disassembly as an
  emulator's notes report it; 5 two emulators that agree (AnyPS5 6c1efc7 / 1891347 and shadPS4 8317cf4, a PS4 emulator
  with the same names and NIDs; independence not known); 6 one emulator alone. Leaked SDK documents are never a source.
  Nothing here was measured on a PS5 by the project; titles are named by letter.

## 1. The cut

The whole file goes: `bash research/clean-room/cuts/savedata.sh` (tried on a copy 2026-12-21:
exit 0, only the SPDX line left; a second run is harmless; from another folder it exits 2 and
changes nothing). Cut, by what a title sees: all 28 functions of section 3, the test-only counter
`ariel_savedata_inits`, and the on-disk form of a save's metadata and of the save-data memory.
Not cut: `nid_table.c`, `savedata_param.h`, `process.h`, `kernel_file.c`.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function is reached from title code through
  `system/libs/nid_table.c`, library `libSceSaveData_native`. All return `int` (0 or an error).
- **Error codes** (AnyPS5 and shadPS4 agree, rank 5): PARAMETER `0x809F0000`, NOT_INITIALIZED
  `0x809F0001`, OUT_OF_MEMORY `0x809F0002`, BUSY `0x809F0003`, NOT_MOUNTED `0x809F0004`, EXISTS
  `0x809F0007`, NOT_FOUND `0x809F0008`, NO_SPACE_FS `0x809F000A`, INTERNAL `0x809F000B`,
  MOUNT_FULL `0x809F000C`, BROKEN `0x809F000F`, INVALID_LOGIN_USER `0x809F0011`, MEMORY_NOT_READY
  `0x809F0012`, BACKUP_BUSY `0x809F0013`, EVENT_BUSY `0x809F0018`. Titles confirm the meanings they
  act on (rank 2): D, E and F treat NO_SPACE_FS as "no room" (the save dialog's NOSPACE message,
  `research/libSceSaveDataDialog-spec/mode3-facts.md`), D retries only that code; F shows "no
  data" after NOT_FOUND from a read-only mount; C treats `0x809F0018` from the event poll as "not
  yet"; C also takes `0x809F001E` from a conversion as "go on" (its name is not known).
  A host failure (a folder that cannot be made, a write that fails) answers INTERNAL (rank 6:
  only one emulator states a policy; **implementer's choice** of which host errors map there).
- **Initialisation.** The console's library refuses calls before an initialise: a terminate before
  any initialise answers NOT_INITIALIZED (measured, firmware 11.60, payload process, rank 4); a
  sibling call with no library context answers it too (firmware 13.42 disassembly, rank 4). Which
  of the functions below check it is per function (as stated); section 7 item 1.
- **User id.** A 32-bit signed value; the titles pass the initial user `0x10000000` (every log).
  Each user has their own saves (`sdk/PROPOSAL-storage-layout.md` 4A; a save of user `0x10000000`
  is not found by user `0x10000001`, `test_savedata`).
- **Title id.** The running title's id is `ariel_title_id()`. Records that name a title carry a
  pointer to a title-id block: 10 characters, NUL-padded, then pad (16 bytes in the event record,
  below). Compare at most 10 characters.
- **Names.** A save's directory name (`SceSaveDataDirName`) is a 32-byte block holding a
  NUL-terminated name. A mount point (`SceSaveDataMountPoint`) is a 16-byte block holding a
  NUL-terminated name. A name is refused (PARAMETER) when it has no NUL in its 32 bytes, is empty,
  is `.` or `..`, or holds `/`, `\` or `:` (AnyPS5 with KytyPS5 as its note reports, rank 5). The
  console's own rule (letters, digits, `-`, `.`, `@`, maybe `_`) is not measured; do not enforce
  more than the list above (titles use `savedata1`, `restorePoints1`, `SAVEDATA00`, `slot0`).
- **Where saves live** (Ariel's decision, `sdk/PROPOSAL-storage-layout.md` option 4A, the folder
  name rank 4 unconfirmed): a save is the folder
  `<root>/user/home/<user id as %08x>/savedata_prospero/<title id>/<dir name>/` (`ariel_root_path`
  of the console path); the save-data memory lives under
  `<root>/user/home/<user id as %08x>/savedata_prospero_memory/<title id>/` (the area's name is
  Ariel's). These two places stay. Everything inside them besides the title's own files (how a
  save's parameters, declared size and icon are kept, how the memory's bytes are stored) is the
  format of section 7 item F.
- **Durability.** What a call reports done must be on disk when it returns, and a crash during a
  write must leave the old content or the new, never a mix (**implementer's choice** how).
- **Threads.** Titles call from several threads (A's executable and its Unity plugin); every call
  is safe against every other.
- **Logging.** `ARIEL_CALL` on entry (`ARIEL_CALL_HOT` for the memory Set and Sync,
  GetEventResult and the progress, called often), and one `[savedata]` line per Mount3 with every
  field and the answer, as `docs/BOARD-FACTS` quotes them. Wording **implementer's choice**.

### Records a title shares (offsets in bytes; AnyPS5 and shadPS4 agree, rank 5, unless noted)

| Record | Size | Fields |
|---|---|---|
| Param (`struct sd_param`, `savedata_param.h`) | 0x530 | title[128] @0, subTitle[128] @0x80, detail[1024] @0x100, userParam u32 @0x500, pad @0x504, mtime i64 (seconds since 1970) @0x508, reserved[32] @0x510. Title F allocates 0x530 per entry (rank 2) |
| Icon | 0x38 | buf @0, bufSize u64 @8, dataSize u64 @0x10, reserved[32] @0x18 |
| MemoryData | 0x40 | buf @0, bufSize u64 @8, offset i64 @0x10, reserved[40] |
| MemoryGet2 | 0x40 | userId @0, data* @8, param* @0x10, icon* @0x18, slotId u32 @0x20, reserved |
| MemorySet2 | 0x40 or more | userId @0, data* @8, param* @0x10, icon* @0x18, dataNum u32 @0x20, slotId u32 @0x24, reserved (the tail is not read) |
| MemorySetup2 | 0x40 | option u32 @0 (bit 0 SET_PARAM; bit 1 DOUBLE_BUFFER, bit 2 UNLOCK_LIMITATIONS named by shadPS4 alone), userId @4, memorySize u64 @8, iconMemorySize u64 @0x10, initParam* @0x18, initIcon* @0x20, slotId u32 @0x28, reserved |
| MemorySetupResult | 0x18 | existedMemorySize u64 @0, reserved[16] |
| MemorySync | 0x28 | userId @0, slotId u32 @4, option u32 @8 (BLOCKING 1, shadPS4 alone), reserved |
| Mount3 | 0x50 | userId @0, dirName* @8, blocks u64 @0x10, systemBlocks u64 @0x18, mountMode u32 @0x20, resource i32 @0x28, reserved[32] @0x2C (AnyPS5 alone; title A's logged values decode sensibly through it: blocks 208, systemBlocks `UINT64_MAX`, resource -1 or the number CreateTransactionResource gave, rank 2) |
| MountResult | 0x40 | mountPoint[16] @0, requiredBlocks u64 @0x10, unused u32 @0x18, mountStatus u32 @0x1C (CREATED 1, else 0), reserved |
| MountInfo = SearchInfo | 0x30 | blocks u64 @0, freeBlocks u64 @8, reserved[32] |
| PrepareParam, CommitParam | 0x28 | resource i32 @0, mode u32 @4, reserved[32] (E passes 40 bytes, rank 2) |
| DirNameSearchCond | 0x40 | userId @0, titleId* @8, dirName* (a pattern, may be null) @0x10, key u32 @0x18, order u32 @0x1C, reserved |
| DirNameSearchResult | 0x38 | hitNum u32 @0, dirNames* @8, dirNamesNum u32 @0x10, setNum u32 @0x14, params* @0x18, infos* @0x20, reserved (a title clears 56 bytes for it, rank 4 call-site report) |
| Delete | 0x40 | userId @0, titleId* @8, dirName* @0x10, unused u32 @0x18, reserved |
| Backup | 0x40 | userId @0, titleId* @8, dirName* @0x10, fingerprint* @0x18, reserved (A zeroes 64 bytes and leaves titleId null, rank 2) |
| TransferringMount (also the PS4 one) | 0x40 | userId @0, titleId* @8, dirName* @0x10, fingerprint* @0x18, reserved (A and E set all four, rank 2) |
| Convert | 0x40 | userId @0, dirName* @8, 48 bytes not read (read at title C's call site: C zeroes 56 bytes and sets the two, rank 2; one emulator, rank 6) |
| Event | 0x68 | type u32 @0, errorCode i32 @4, userId @8, pad @0xC, titleId[16] @0x10, dirName[32] @0x20, reserved[40] @0x40 (C zeroes 104 bytes for it, rank 2, which rules out a 12-byte title id) |

Mount modes (bits; AnyPS5 and shadPS4 agree, rank 5): RDONLY 0x1, RDWR 0x2, CREATE 0x4,
DESTRUCT_OFF 0x8, COPY_ICON 0x10, CREATE2 0x20. Parameter types: ALL 0, TITLE 1, SUB_TITLE 2,
DETAIL 3, USER_PARAM 4, MTIME 5. Search keys: DIRNAME 0, USER_PARAM 1, BLOCKS 2, MTIME 3,
FREE_BLOCKS 5 (no source names 4); orders ASCENT 0, DESCENT 1. Event types: UMOUNT_BACKUP 1,
BACKUP 2, SAVE_DATA_MEMORY_SYNC 3 (shadPS4 alone), CONVERT 5 (one emulator; title C waits for 5,
rank 2).

## 3. The functions (every libSceSaveData row of `nid_table.c`)

### 3.1 Lifetime

**sceSaveDataInitialize3** (`TywrFKCoLGY`) `int (const void *init)`. Answers 0, every time, also
when repeated: title A's executable and its Unity plugin each call it once with NULL and the
plugin fails on any error (rank 2: A's runs, 390 calls with NULL in the logs; AnyPS5's note on the
same title, rank 4). The argument is not read. Initialisations are counted (each terminate undoes
one; 17 of 28 titles that import Terminate call both once, 10 twice, rank 4 call-site report).

**sceSaveDataTerminate** (`yKDy8S5yLA0`) `int (void)`. NOT_INITIALIZED with no initialise left
(rank 4, above). Rank 6 for the rest: BUSY when it would end the last initialise while a save is
mounted (nothing changes); else one initialise fewer, and when none is left the conversion
progress (3.8) returns to 0.

### 3.2 Save-data memory (one byte area per user and slot)

A title asks for a byte area of a size, keeps it across runs, reads and writes ranges of it.
Title A's executable (rank 2, `20261107-183724-system` and later runs): Get first (answered
MEMORY_NOT_READY on its first run), then Setup of 4,096,000 bytes for user `0x10000000`, slot 0
(existed 0, treated as a new save), Get again; on later runs Get succeeds at once and A skips
Setup (Setup logged 3 times in all the runs); every Set is followed by a Sync (159 each).

**sceSaveDataSetupSaveDataMemory2** (`oQySEUfgXRA`) `int (const MemorySetup2 *s, MemorySetupResult *r)`.
- PARAMETER: `s` null; `memorySize` 0. NOT_INITIALIZED before an initialise. Order of these two
  checks: section 7 item 1.
- The area of (user, slot) is made at `memorySize` bytes, all zero, when there is none. When one
  exists, its bytes are kept; when it is smaller than `memorySize` it grows to it, the new bytes
  zero (rank 6; shadPS4 keeps the bytes too). Never shrinks.
- `r` (may be null): `existedMemorySize` is the area's size before the call, 0 when it was made
  now (rank 5; title A treats 0 as a new save, rank 2). The reserved bytes are zero.
- Initial parameters: when `initParam` is set and the area is new, they become its parameters
  (shadPS4 writes them when the area is new; AnyPS5 when option bit 0 is set and none exist:
  section 7 item 7). `initIcon`: section 7 item 8.
- An upper bound on `memorySize`: section 4.

**sceSaveDataGetSaveDataMemory2** (`QwOO7vegnV8`) `int (MemoryGet2 *g)`.
- PARAMETER `g` null; NOT_INITIALIZED; MEMORY_NOT_READY when (user, slot) has no area (rank 5).
  Whether an area set up in an earlier run is "ready" before this run's Setup: section 7 item 6.
- `data` (may be null; when non-null, one record): `bufSize` bytes from `offset` into `buf`.
  `bufSize` 0 reads nothing. A range not inside the area, or a null `buf` with `bufSize` > 0:
  PARAMETER, nothing copied (AnyPS5, rank 6; shadPS4 clips the read: section 7 item 5).
- `param` (may be null): the area's parameters; all zero when none were ever given.
- `icon` (may be null): see section 7 item 8 (old answer: `dataSize` 0, nothing copied).

**sceSaveDataSetSaveDataMemory2** (`cduy9v4YmT4`) `int (const MemorySet2 *s)`.
- PARAMETER, NOT_INITIALIZED, MEMORY_NOT_READY as Get.
- `data` (may be null) points to `dataNum` records; `dataNum` 0 counts as 1 (rank 5). Each record
  with `bufSize` > 0 writes `buf` at `offset`. Every range is checked before anything is written:
  one bad range answers PARAMETER and writes nothing (`test_savedata`; rank 6, section 7 item 5).
- `param` (may be null): replaces the area's parameters, all 0x530 bytes.
- `icon` (may be null): section 7 item 8.
- The writes are durable when the call returns (section 2).

**sceSaveDataSyncSaveDataMemory** (`wiT9jeC7xPw`) `int (const MemorySync *s)`. PARAMETER null;
NOT_INITIALIZED; MEMORY_NOT_READY without an area for (user at +0, slot at +4); else 0. Set is
already durable, so nothing else is required (rank 5 for the checks). shadPS4 also queues a type-3
event: section 7 item 9.

### 3.3 Mounting

A mounted save is a writable folder the title opens files in through `/savedata<N>/...`
(`kernel_file.c` serves it once `ariel_save_mount(N, folder)` has run).

**sceSaveDataMount3** (`ZP4e7rlzOUk`) `int (const Mount3 *m, MountResult *r)`.
- PARAMETER: `m`, `r` or `dirName` null; a refused name (section 2). Rank 6 for the null cases.
- Mode (rank 5): with CREATE, a new save is made; EXISTS when it exists. With CREATE2 (and not
  CREATE), an existing save is opened or a new one made. With neither, RDONLY or RDWR open an
  existing save; NOT_FOUND when there is none (titles A, B, F probe absent saves this way and go
  on, rank 2). DESTRUCT_OFF and COPY_ICON are accepted and not acted on (a title mounts 0x31,
  RDONLY|COPY_ICON|CREATE2, then prepares, rank 4 report). A mode with none of RDONLY, RDWR,
  CREATE, CREATE2: section 7 item 2. CREATE with CREATE2: item 3.
- RDONLY is **not enforced**: title A mounts with 0x21 (RDONLY|CREATE2) and writes its progress
  through that mount, twelve times in one session, and loads it later (`20261113-134716-phase7-kms`,
  `20261111-135530-phase7-kms`, rank 2). Writes through any mount reach the disk.
- BUSY: the same (user, name) is already mounted (rank 5; title D keeps a mount open and treats a
  later BUSY as a failure, rank 2). MOUNT_FULL: 16 saves already mounted (rank 5).
- Observable order (rank 5 for BUSY first; the rest section 7 item 4): BUSY, then EXISTS /
  NOT_FOUND, then MOUNT_FULL.
- Success: the mount point is `/savedata<N>`, N the lowest free of 0..15 (spelling rank 5; the
  title takes it from the result, `research/storage-layout-spec.md`). `r` is set whole:
  mountPoint, requiredBlocks 0, mountStatus 1 when this call made the save, else 0, all other
  bytes zero. A new save's folder exists (empty but for Ariel's metadata) before the call returns.
- Failure: `r` is left exactly as the title gave it (rank 5; one title relies on it: it mounts
  twice and keeps using the first result after BUSY, rank 4 report).
- `blocks` is the save's declared size in blocks, kept when the call makes the save (and, for a
  save with none kept, from a later mount that names one: rank 6). Titles declare 208 (A) and 48
  (B); the board's 8 saves of 5 titles declare 48 to 1535 (`sdk/PROPOSAL-ssd-install.md`). No
  size limit and no free-space check now: the save-size step of the SSD plan
  (`sdk/PROPOSAL-ssd-install.md` section 7, step 6, paused) adds them. `systemBlocks` and
  `resource` are logged, not used.
- Not checked before an initialise in the old answer: section 7 item 1. User ids: item 10.

**sceSaveDataUmount2** (`uW4vfTwMQVo`) `int (uint32_t mode, const MountPoint *mp)`. PARAMETER for a
null `mp` or one with no NUL in 16 bytes; NOT_MOUNTED for a mount point not mounted (AnyPS5;
Kyty answers NOT_FOUND: section 7 item 11); else 0, the mount gone (`ariel_save_umount`), files the
title still holds open stay usable. `mode` is not read: titles pass 0, 0x1 and 0x10001 (A's and
B's runs, rank 2); its meaning has no source.

**sceSaveDataPrepare** (`sDCBrmc61XU`) `int (const MountPoint *mp, const PrepareParam *p)`. Answers
0; nothing observable. What preparing does on the console is not known (rank 6); six titles call
it, some take an error path on a negative answer (rank 4 call-site report), so 0 keeps them on the
normal path. Log the mount point, resource and mode.

**sceSaveDataCommit** (`ie7qhZ4X0Cc`) `int (const CommitParam *p)`. Answers 0 (writes are already
durable); some titles check its sign (rank 4 call-site report). Log resource and mode.

**sceSaveDataCreateTransactionResource** (`gjRZNnw0JPE`) `int (uint32_t size)`. NOT_INITIALIZED
before an initialise; else a new non-negative resource number, different from every live one.
Titles pass 0xC0000 or 0 (A's runs; 10 of 15 call sites in a 10-title survey pass 0xC0000, rank 4
report); the size is not read. A passes the number to Mount3's `resource`, to Prepare / Commit,
and to DeleteTransactionResource, and uses -1 for "none" (rank 2). Numbering **implementer's
choice** (the old one counted up from 0).

**sceSaveDataDeleteTransactionResource** (`lJUQuaKqoKY`) `int (int32_t resource)`.
NOT_INITIALIZED before an initialise; else 0 (rank 6; A deletes numbers it was given).

### 3.4 A mounted save's parameters, icon and size

In each, the mount point must be a 16-byte block with a NUL and a currently mounted one:
PARAMETER for null or no NUL, NOT_MOUNTED for one not mounted (rank 5). Order (rank 6): the null
and NUL checks of the pointers, then NOT_MOUNTED, then the checks of type and size.

**sceSaveDataSetParam** (`85zul--eGXs`) `int (const MountPoint *mp, uint32_t type, const void *buf, size_t size)`.
- PARAMETER: `buf` null; `size` 0; an unknown type; for USER_PARAM a `size` below 4, for ALL below
  0x530 (rank 6). Title A calls it with type ALL, size 1328 (rank 2, title "Slot #1").
- ALL replaces title, subTitle, detail and userParam from the record. TITLE / SUB_TITLE / DETAIL
  take the text up to its NUL or `size`, cut to the field's size less one, the rest of the field
  zero (a 200-byte text with no NUL keeps 127 bytes, `test_savedata`; rank 5 for the cut).
  USER_PARAM takes a u32.
- mtime becomes the time of this call (rank 5: both emulators make it the time of the last
  parameter write). Setting MTIME itself: section 7 item 12.
- The parameters persist with the save (they are listed by the launcher and the save dialog).

**sceSaveDataGetParam** (`XgvSuIdnMlw`) `int (const MountPoint *mp, uint32_t type, void *buf, size_t size, size_t *got)`.
- PARAMETER: `buf` null; an unknown type; `size` smaller than the field (ALL 0x530, texts
  128 / 128 / 1024, USER_PARAM 4, MTIME 8) (rank 6; section 7 item 13).
- Copies the field (ALL: the whole record, reserved bytes zero); `*got` (when `got` is non-null)
  the field's size. A save never given parameters answers zeros, and its mtime is the save's
  last-modified time when none was kept (rank 5).

**sceSaveDataSaveIcon** (`c88Yy54Mx0w`) `int (const MountPoint *mp, const Icon *icon)`. PARAMETER
for a null `icon` or `icon->buf`; NOT_MOUNTED; else the first min(bufSize, dataSize) bytes become
the save's icon, replacing any (rank 5). No size or format check: A saves 8,352,741 bytes (rank 2).
The icon lives in the save at `sce_sys/icon0.png` (AnyPS5 and shadPS4, rank 5; the console's
saves carry `sce_sys/`), so the title sees it in its mount.

**sceSaveDataSaveIconByPath** (`Z7z6HXWORJY`) `int (const MountPoint *mp, const char *path)`.
PARAMETER for a null `mp` or one with no NUL; else 0, nothing written, also for a mount point not
mounted and a null path (one emulator, rank 6; title D calls it while writing its first save).
Log the path. Section 7 item 14.

**sceSaveDataLoadIcon** (`cGjO3wM3V28`) `int (const MountPoint *mp, Icon *icon)`. PARAMETER as
SaveIcon; NOT_MOUNTED; NOT_FOUND when the save has no icon (rank 6); else up to `bufSize` bytes
copied and `dataSize` = the whole icon's size (rank 5).

**sceSaveDataGetMountInfo** (`65VH0Qaaz6s`) `int (const MountPoint *mp, MountInfo *info)`.
PARAMETER for a null `info`; NOT_MOUNTED; else `blocks` the save's declared size (a default when
none is kept: section 4) and `freeBlocks` the declared size less the blocks its content takes,
never below 0 (rank 5 for the meaning; how content is counted is **implementer's choice**: whole
64 KiB blocks of the bytes in the save, metadata counted or not, must be stated in the file's
comment). Reserved bytes zero.

### 3.5 Search and delete

**sceSaveDataDirNameSearch** (`dyIhnXq-0SM`) `int (const DirNameSearchCond *c, DirNameSearchResult *r)`.
- PARAMETER: `c` or `r` null; a key not in {0, 1, 2, 3, 5}; an order above 1; a pattern with no
  NUL in 32 bytes. With `c` and `r` non-null, `hitNum` and `setNum` read 0 after a PARAMETER
  answer and after a search of another title (rank 6).
- A `titleId` naming another title: 0 hits, answer 0 (rank 5).
- The pattern (null or empty: every name): `%` matches any run of characters, none included; `_`
  exactly one character; any other character itself, case-sensitive (rank 5 for `%` and `_`;
  case: section 7 item 15). The whole name must match.
- The hits are the saves of `c->userId` for this title. Order: by the key (DIRNAME by name; the
  numeric keys by userParam, declared blocks, mtime or free blocks, ascending), equal keys by
  name ascending; DESCENT reverses the whole list (rank 5).
- `hitNum` = all hits; `setNum` = min(`dirNamesNum`, hits) when `dirNames` is non-null, else 0;
  the first `setNum` entries of `dirNames` (each 32 bytes, NUL-padded), and of `params` and
  `infos` when those are non-null, filled in that order. Title F passes 1024 entries and 1024
  0x530-byte params (rank 2).

**sceSaveDataDirNameSearchPs4** (`X4MYzukPc3g`) the same arguments. PARAMETER for a null `c` or
`r`; else 0 with `hitNum` and `setNum` 0: Ariel keeps no PS4 saves (rank 6; title F calls it
instead of the search under a condition of its own, rank 2).

**sceSaveDataDelete** (`S1GkePI17zQ`) `int (const Delete *d)`. PARAMETER for a null `d` or
`dirName`, or a refused name; BUSY while that (user, name) is mounted (rank 5); else the save and
everything kept for it (folder, parameters, declared size, icon) are gone, answer 0, also when
there was no such save (rank 5). A `titleId` naming another title **stops the run** with
`ariel_stop` naming the call (Ariel's decision of 2026-11-13, "C5": the console's answer is not
known; `test_savedata` checks it and that this title's save of that name survives). Title A
deletes `savedata1` and makes it again when a new game is chosen (rank 2).

### 3.6 Events, backup, conversion

**sceSaveDataGetEventResult** (`j8xKtiFj0SY`) `int (const void *param, Event *ev)`. Titles pass a
null `param` (every log). PARAMETER for a null `ev`. Events are queued by Backup and Convert (and
see item 9) and taken oldest first; with one, `ev` is written whole (104 bytes, reserved zero)
and the event is removed; with none, NOT_FOUND (rank 5; title B polls and goes on). EVENT_BUSY is
the console's answer while an operation is still running (title C, rank 2); Ariel's operations
finish within their call, so it is never given. Queue bound **implementer's choice** (titles queue
at most one per call; a dropped event is logged).

**sceSaveDataBackup** (`z1JA8-iJt3k`) `int (const Backup *b)`. PARAMETER for a null `b` or
`dirName` or a name with no NUL in 32 bytes (rank 6); else a BACKUP event (type 2, error 0, the
user, the title id when given else zeros, the name) is queued and 0 returned. Nothing is copied:
where the console keeps a backup is not known and no title imports a restore; a deviation, logged.
A calls it (`SaveData.prx`) and returns on any non-negative answer (rank 2).

**sceSaveDataConvert** (`2mfSRGdshtk`) `int (const Convert *c)`. PARAMETER for a null `c` or
`dirName` or a refused name. The progress (below) becomes 0. NOT_FOUND when the user has no such
save (no event). Else the save is left as it is, the progress becomes 1 and a CONVERT event (type
5, error 0, user, name) is queued; 0 (rank 6). Title C: NOT_FOUND means "go on without
converting"; on 0 it runs its own screen that polls GetEventResult until a type-5 event and then
the progress dialog (rank 2).

**sceSaveDataGetConvertProgress** (`8EA5OMIL1lQ`) `int (float *p)`. PARAMETER for null;
NOT_INITIALIZED with no initialise; else the last conversion's progress (0.0 before any, after a
failed one and after the last terminate; 1.0 after a successful one) (rank 6).

### 3.7 PS4 and transfer entries

**sceSaveDataTransferringMountPs4** (`RjMlsR8EXrw`) and **sceSaveDataTransferringMount**
(`WAzWTZm1H+I`) `int (const TransferringMount *m, MountResult *r)`. NOT_FOUND always (no PS4 or
transfer data exists on Ariel; rank 6), also for a null `m`; `r`, when non-null, zeroed whole;
nothing mounted. Title E calls TransferringMount instead of Mount3 when its request names a title
id and takes any non-zero answer as a failed mount (rank 2).

**sceSaveDataPrepareForTransferring** (`RvID8BVeg+g`) `int (const MountPoint *mp, const PrepareParam *p)`.
**Stops the run** with `ariel_stop`, naming the call and the mount point, whatever the arguments
(a transferring mount can never exist in Ariel and no source gives the console's answer; Ariel's
decision of 2026-11-25). Title E calls it in place of Prepare when a flag of its own is set.

## 4. Constants and limits

Sourced (ranks above): the error values; the record layouts; the mode, type, key, order and event
values; 16 mount points spelled `/savedata<N>`; the 32-byte name and 16-byte mount point; the
0x530-byte parameter record and its 128 / 128 / 1024-byte texts.

**Implementer's choice** (any answer is acceptable): resource numbers; the event-queue bound;
the order in which a search reads the folder; how durability is achieved; log wording; the host
errors that map to INTERNAL; the internal data structures.

**Needs a source or Ariel's own choice** (the main session decides; recommendation first):

- **The block size, 64 KiB.** Two emulators beyond the references (KytyPS5, SharpEmu, as AnyPS5's
  note reports) use 64 KiB and 48..16384 blocks; shadPS4 32 KiB and 96..32768 (a PS4 Pro measured
  a CREATE below 96 blocks refused on the PS4's Mount2, rank 4 for the PS4). Title B declares
  exactly 48 (rank 2), the 64 KiB minimum and the same 3 MiB as the PS4's 96 x 32 KiB. Recommend
  64 KiB for the free-block figures (rank 5 plus title B); the range checks wait for the SSD
  plan's step 6.
- **The declared size of a save that has none** (made with `blocks` 0, or before sizes were
  kept). AnyPS5 reports 16384 (the 1 GiB maximum). The SSD plan warns that counting such saves at
  16384 would fill a live disk. Recommend reporting 16384 in GetMountInfo / the search for now
  (title-visible only there) and leaving the space rule to step 6.
- **The upper bound of a save-data memory area.** Only AnyPS5 sets one (32 MiB, PARAMETER above);
  shadPS4 has none; no console source. Recommend no fixed bound: a size the storage cannot hold
  answers NO_SPACE_FS (its name), and the area is stored without holding it whole in memory.
  Title A asks for 4,096,000 bytes. Changes `test_savedata` "setup above 32 MiB".

## 5. Internal contract

- **Exported symbols:** the 28 `sceSaveData*` functions with the signatures above (the prototypes
  in `nid_table.c` are `void f(void)`, used only for the address); and
  `unsigned ariel_savedata_inits(void)` (the number of live initialisations; `test_savedata`
  only). Nothing else of the file is used elsewhere (no other `.c` calls into it).
- **Helpers it may use** (`process.h`; `test_savedata.c` stubs exactly these, so a new one needs a
  stub there): `ariel_title_id`, `ariel_param_string`, `ariel_root_path`, `ariel_mkdir_p`,
  `ariel_root_own_fd` (give each file or folder Ariel creates in the tree to the owner under
  sudo), `ariel_save_mount` / `ariel_save_umount` with `ARIEL_SAVE_MOUNTS` (16), `ariel_stop`,
  `ARIEL_CALL` / `ARIEL_CALL_HOT`.
- **`ariel_save_mount(slot, folder)`** needs the folder to exist and answers -1 for a slot out of
  range, already mounted, or a folder it cannot open; `ariel_save_umount(slot)` never fails.
- **Readers of a save's parameters outside this file** (they must follow the format of section 7
  item F, in the same step): `system/libs/savedata_dialog.c` `param_read` (the dialog's GetResult
  returns a named save's whole 0x530-byte record; a missing record is a stop there); the
  launcher's save list `shell/launcher/save_list.h` (lists a title's saves with their records for
  the save dialog; UI-track file: its change is agreed with the UI session, or done through a
  shared reader, item F); their tests `system/test_savedata_dialog.c`,
  `shell/dialog_host_run_test.c`, `shell/save_draw_test.c` (fixtures written in the old form);
  `shell/README.md` and `system/libs/dialog_page.h` comments. `savedata_param.h` keeps
  `struct sd_param` (the console's layout, 0x530) and gets a new header comment.
- **The board's data** is in the old form: section 7 item M.

## 6. Tests

`system/test_savedata.c` (board-free, `make -C system check`; clean as code, its expectations
follow the old behaviour). Every check stands as a requirement, its four **controls** included
(the event queue's order, TransferringMount against two defective stand-ins, PrepareForTransferring
against Prepare, the memory byte that must be seen wrong), except those listed next; where a
check looks at files on disk, it follows the new format (item F).

- **Pin AnyPS5-only behaviour or the old format** (change with the decision): "setup above
  32 MiB" (section 4); "transaction resources count up" by exactly 1 (keep only "different and
  non-negative"); "free blocks 199 (the icon takes one)" (rewrite as: free blocks below the
  declared 200 after the icon, and no more than 200); "its parameters gone" (it looks for the old
  file: rewrite as GetParam of a fresh save of that name answering zeros); "getParam TITLE ... its
  size 128" (item 13); the SaveIconByPath cases (item 14).
- **Worth adding:** NOT_INITIALIZED for Mount3 and the others if item 1 decides so; a Set with
  `dataNum` 0 and one record writes it; Get with a null `data` answers 0; a CREATE2 mount of an
  existing save answers status 0 and keeps its files; the search's set entries are the first
  `dirNamesNum` in order and `hitNum` counts all; Convert of a missing save queues no event;
  durability: a file written through a mount is on disk before Umount2 returns. Each new check
  with a real mutant seen failing (README "Lessons").

`system/test_savedata_dialog.c` and the shell tests named in section 5 must pass with their
fixtures written in the new format; their checks stand.

## 7. To decide (recommendation first; the main session decides)

**F. The on-disk format** (the old one is the emulator's and is not kept).
- F1, where a save's metadata lives: (a) **inside the save's folder, in `sce_sys/`**, beside the
  icon: the console's saves carry `sce_sys/` (icon0.png there, rank 5) and PS4 saves keep their
  parameters in `sce_sys/param.sfo` with keys MAINTITLE, SUBTITLE, DETAIL, SAVEDATA_LIST_PARAM,
  SAVEDATA_BLOCKS (shadPS4, rank 6; the PS5's save image is not documented in our sources);
  (b) beside the folder in a file of Ariel's own. **Recommend (a)**: the PS5's place, one folder
  per save holds everything (a copy, backup or delete of the folder takes all), and the launcher
  finds it by the save's path.
- F2, the encoding: (a) a PSF (`param.sfo`) with the PS4's keys, written from a permissive
  description of PSF (the pkg-install work, `research/pkg-install.md` P2, plans a reader); (b) a
  small text file of Ariel's own (one key per line). **Recommend (a) if a permissive PSF
  description is found before the step, else (b)**; either way the save's declared size is kept in
  the same file (SAVEDATA_BLOCKS in (a)).
- F3, the save-data memory: an area per (user, slot) kept as a folder of its own under the memory
  area (the PS4 keeps it as a save of its own, `sce_sdmemory`, shadPS4, rank 6), holding the bytes
  and the same metadata as a save. File names **implementer's choice**.
- F4, one reader: a small shared header in `system/libs/` that finds and reads a save's
  parameters for (root, user, title id, name), used by `savedata.c`, `savedata_dialog.c` and the
  launcher's save list, so the format is defined once. **Recommend**, agreed with the UI session
  for `save_list.h`.

**M. The saves already on the board** (8 saves of 5 titles, 18 MiB, with title A's real
progress; title A's memory area; `sdk/PROPOSAL-ssd-install.md`). The save folders themselves stay
where they are; only the metadata and the memory areas change form. Options: (a) **a one-time
migration script** run on the board in an author batch, written outside the clean room by the
main session (it may read the old form; it never enters `savedata.c`), converting each save's
parameters and declared size and each memory area, and keeping the old files in a dated folder
until the author confirms; (b) a fresh start (the saves are deleted; title A's progress is lost);
(c) the library reading the old form (rejected: it carries the old format into the new file).
**Recommend (a)**, run with the step's board check (one title A run: its save loads).

**Behaviour items** (emulators disagree or only one speaks):
1. NOT_INITIALIZED before an initialise for Mount3, Umount2, the parameter / icon / info calls,
   the search, Delete, Backup, Convert, GetEventResult: shadPS4 checks it in each and before the
   argument checks; AnyPS5 in only some. **Recommend checking it in every function but
   Initialize3, first** (the console gates calls on its library context, rank 4); no title calls
   before initialising.
2. Mount3 mode with none of RDONLY / RDWR / CREATE / CREATE2: **recommend PARAMETER for mode 0**
   (measured on a PS4's Mount2, rank 4 for the PS4) and a named stop for other such modes (no
   source).
3. CREATE with CREATE2: shadPS4 asserts, AnyPS5 behaves as CREATE. **Recommend as CREATE.**
4. MOUNT_FULL against EXISTS / NOT_FOUND: shadPS4 answers MOUNT_FULL first, AnyPS5 last. No title
   holds 16 mounts. **Recommend MOUNT_FULL last** (Ariel's answer so far; no reason to change).
5. Memory ranges outside the area: AnyPS5 PARAMETER, shadPS4 clips reads and grows on writes.
   **Recommend PARAMETER** (an area never changes size outside Setup; the tests stand).
6. A memory area set up in an earlier run: ready at once (the old answer; title A then skips
   Setup and its saves load across runs, rank 2) or only after this run's Setup (shadPS4).
   **Recommend ready at once.**
7. Initial parameters: written when the area is new (shadPS4) or when option bit 0 is set and
   none exist (AnyPS5). **Recommend: when the area is new and `initParam` is set** (bit 0's name
   SET_PARAM suggests both agree for real titles).
8. The memory's icon (Setup2 `initIcon`, Set2 `icon`, Get2 `icon`): the old answer dropped it and
   answered Get with dataSize 0; shadPS4 keeps it. **Recommend keeping it** in the area's
   metadata (F3) and answering Get as LoadIcon does.
9. Sync queuing a type-3 event (shadPS4 alone): **recommend not** (A and B go on without one).
10. User ids -1 and 0: INVALID_LOGIN_USER on a PS4's Mount2 (rank 4 for the PS4), shadPS4 for a
    negative id. **Recommend INVALID_LOGIN_USER for user ids <= 0 in Mount3**, others unchecked.
11. Umount2 of a mount point not mounted: NOT_MOUNTED (AnyPS5) or NOT_FOUND (Kyty). **Recommend
    NOT_MOUNTED** (its name; 40 of 53 titles import Umount2 and none is seen to depend on it).
12. SetParam with type MTIME: AnyPS5 sets it, shadPS4 refuses (PARAMETER). **Recommend PARAMETER**
    (mtime is the system's record of the last update).
13. GetParam of a text: AnyPS5 needs a buffer of the field's size and answers the field's size;
    shadPS4 copies up to the buffer less one and answers the text's length plus one. **Recommend
    the former** (the tests; no title seen reading a text).
14. SaveIconByPath: what the console copies from the path is not known. **Recommend keeping the
    old answer** (0, nothing written, logged) until a title's use shows the effect.
15. Search case: AnyPS5 case-sensitive, shadPS4 folds case. **Recommend case-sensitive** (Mount3
    names are exact).

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** section 4 as recommended (64 KiB blocks; 16384 declared for a save with none, the space rule left to the paused SSD step 6; no fixed memory-area cap, NO_SPACE_FS when storage cannot hold it); item F as recommended, with **Ariel's own small text file** for the metadata unless a permissively licensed PSF description is in the tree (none is: do not go looking); item M: a one-time migration script written by the main session outside the clean room, run by the author in a board batch, old files kept until he confirms; the 15 behaviour items as recommended. **The reader interface stays in `system/libs/savedata_param.h`** (main-owned): `shell/launcher/save_list.h` (the UI track's) is not edited by the implementer; if its calls must change, the implementer keeps them source-compatible or lists exactly what the UI track must change, and the main session tells the UI track.

**Item M done 2026-12-21 (main session, outside the clean room):** `system/savedata_migrate.c`, installed by the image as `/system/ariel/system/ariel-savedata-migrate` (`[--dry-run] [root]`, root defaults to `$ARIEL_ROOT`, then `/`). It moves `<name>.param` / `<name>.blocks` into `<name>/sce_sys/param.txt` and `slot<N>.bin` / `.param` into `slot<N>/`. Whatever the new library already wrote wins, a second run changes nothing, and the old files are kept until the author confirms. Test: `check-savedata-migrate` (27 checks and 5 mutants). On the board, 2026-12-23: 7 saves and 1 memory area converted, 0 errors, the old files unchanged; the author confirmed that the saves load.
