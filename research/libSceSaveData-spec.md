# libSceSaveData specification (Part III step 5, 2026-11-07)

Scope: the libSceSaveData functions title A calls, in the order it calls them, as Ariel supplies
them (`system/libs/savedata.c`). Title A's modules import ten functions from
`libSceSaveData_native` (and four from `libSceSaveDataDialog.native`, not reached yet). The policy
is the storage layout's (`sdk/PROPOSAL-storage-layout.md`, 2026-11-10, option 4A): each save is a
plain folder in the user's home of the system root,
`<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>/` (the console mounts an image
there; the title sees only the mount), the save-data memory beside it in
`savedata_prospero_memory/<title id>/` (Ariel's name). Each section is added when the title
reaches the function.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for the answers not marked otherwise: a repeated `Initialize3` 0, the 32 MiB memory limit,
`Prepare` and `Commit` 0, `DirNameSearchPs4` with no hit; rank 4 for the storage paths
(`research/storage-layout-spec.md`).

Sources, evidence level 3, read only: AnyPS5 commit `6c1efc7` (GPL-2.0-only, no code copied),
`core/libs/prx/libSceSaveData.native` (`SaveData.hpp:9-23` error codes, `Export.cpp`), the records'
layouts in `core/libs/SceTypes.hpp:1654-1781`, and its notes
`docs/dev/debt/libSceSaveData.native.md` ("(AnyPS5 note)"). "(title A)" marks what title A's code
or run shows.

Error codes (AnyPS5 `SaveData.hpp:9-23`): PARAMETER `0x809f0000`, NOT_INITIALIZED `0x809f0001`,
OUT_OF_MEMORY `0x809f0002`, BUSY `0x809f0003`, NOT_MOUNTED `0x809f0004`, ALREADY_INITIALIZED
`0x809f0005`, EXISTS `0x809f0007`, NOT_FOUND `0x809f0008`, NO_SPACE_FS `0x809f000a`, INTERNAL
`0x809f000b`, MOUNT_FULL `0x809f000c`, INVALID_LOGIN_USER `0x809f0011`, MEMORY_NOT_READY
`0x809f0012`.

## sceSaveDataInitialize3

- `int sceSaveDataInitialize3(const void *init)`: 0 (AnyPS5 `Export.cpp:1065-1070`), also when
  repeated: title A's executable calls it once with 0, and its Unity save-data plugin initialises
  too and fails on any error (AnyPS5 note :22). The calls are counted, as AnyPS5 counts them;
  `sceSaveDataTerminate` is not imported by title A's executable.

## Save-data memory: Setup / Get / Set / Sync ...SaveDataMemory2

One blob per (user, slot), the size the title sets up, with its parameters (`SaveDataParam`, 1328
bytes: title, subtitle, detail, user parameter, mtime) beside it. Records (AnyPS5
`SceTypes.hpp:1694-1781`): `SaveDataMemoryData {buf, buf_size, offset, reserved[40]}` (64 bytes);
`Get2 {user, data*, param*, icon*, slot}`; `Setup2 {option, user, memory_size, icon_memory_size,
init_param*, init_icon*, slot}`; `SetupResult {existed_memory_size}`; `Set2 {user, data*, param*,
icon*, data_num, slot}`.

- **Setup** (AnyPS5 `Export.cpp:1341-1396`): PARAMETER for a null record or a size of 0 or above
  32 MiB; NOT_INITIALIZED before an initialize; the first time (no blob, or a smaller one) a
  zero-filled blob of that size is made, the bytes there were kept first; the initial parameters
  are written when option bit 0 asks and none exist; `existed_memory_size` = the size before (0 the
  first time, which tells the title that nothing was saved yet).
- **Get** (`Export.cpp:1016-1063`): PARAMETER, NOT_INITIALIZED as above; MEMORY_NOT_READY without a
  set-up blob; the range must lie inside the blob, else PARAMETER (whether the console answers so
  for these ranges is not measured, AnyPS5 note :55); the parameters copied when asked (zero when
  none were kept); an icon answered empty.
- **Set** (`Export.cpp:1278-1339`): the same checks; `data_num` records (0 counts as 1 when data is
  given), every range checked before anything is written; the parameters replaced when given. The
  icon is not kept: Setup's initial icon and Set's icon are dropped while the call answers 0, as
  AnyPS5 does (`:1278-1396` read no icon; rank 6; recorded 2026-11-13, C5), and Get answers it
  empty.
- **Sync** (`Export.cpp:1398-1415`): the record starts with the user id and the slot; every Set
  already wrote through, so it checks that the blob exists (AnyPS5 note :50).
- Ariel: `<root>/user/home/<user>/savedata_prospero_memory/<title id>/slot<N>.bin` and `.param`
  (the storage layout above; the first lot's `<title folder>/savedata-memory/` is gone).
  A Set rewrites the
  whole file to a temporary one, flushes it and renames it over the blob, so a crash leaves the old
  blob or the new one (AnyPS5 keeps a write journal for the same end). 
- **Title A** (`20261107-183724-system`): Get first (MEMORY_NOT_READY on a first run), then Setup of
  4,096,000 bytes for the initial user, slot 0 (new, 0 existed), then Get again.
- Test (`system/test_savedata.c`, 29 checks): the error answers in order, a new blob of zeros and
  the initial parameters, two ranges written and read back, a refused range writes nothing, a
  second setup keeps the blob and reports its size, a larger one keeps the bytes; control: a byte
  expected to hold a value never written must be seen as wrong.

## Mounted save data: Mount3 / Umount2 / Prepare / CreateTransactionResource / GetEventResult

Title A reached `sceSaveDataMount3` from its `SaveData.prx+0x24bd` after about 170 s on the
screen, its menu assets loaded (`20261108-134428-system-kms`, the author at the controller). The
other four import alongside it and are supplied with it, so that one screen run is not spent per
function.

- Records (AnyPS5 `SceTypes.hpp`): `SaveDataMount3` 80 bytes (user id, a pointer to the 32-byte
  `SceSaveDataDirName`, blocks, system blocks, mount mode, a transaction resource, 32 reserved),
  `SaveDataMountResult` 64 bytes (the 16-byte mount point, required blocks, mount status),
  `SaveDataPrepareParam` (resource, prepare mode), `SaveDataEvent`.
- `int sceSaveDataMount3(const SaveDataMount3 *m, SaveDataMountResult *r)` (AnyPS5 `Export.cpp:1099-1173`):
  PARAMETER for a null record, result or name, and for a name not NUL-terminated within 32 bytes,
  empty, `.`, `..` or holding `/`, `\` or `:` (AnyPS5 `Export.cpp:645-652`; its note 35: the SDK's
  letters, digits, `-`, `.`, `@` rule is not checked anywhere). Modes (AnyPS5 `SaveData.hpp`):
  RDONLY 1 or RDWR 2 alone open an existing save, else NOT_FOUND; CREATE 4 makes one, EXISTS if it
  is there; CREATE2 32 opens or makes. Other bits (8, 16) are not read; a mode with none of the four
  stops the run (AnyPS5 throws). BUSY for a save already mounted, MOUNT_FULL past 16 mounts. A failed
  mount leaves the result untouched (AnyPS5 note 34). On success: the save is
  `<root>/user/home/<user>/savedata_prospero/<title id>/<name>/` (the first lot's
  `<title folder>/savedata/u<user>/` is gone), mounted at `/savedata<N>`, N the first free of 16
  (Kyty `LibSaveData.cpp:22` names `/savedata0`), required blocks 0, mount status 1 when this call
  made it, else 0. Logged with every field, the title's call included.
  Not done: the size limit and the free-space check (the `.blocks` file is written since the
  parameters lot, below), RDONLY not enforced (AnyPS5 neither, note 48); the mount's `resource`
  and `system_blocks` are logged and not used.
  A save is per user here, where AnyPS5 keeps one folder for all users: the console keeps saves per
  user.
- `/savedata<N>` is a writable mount of the file layer (`kernel_file.c` `ariel_save_mount`), looked
  up like `/data`: openat2 beneath the save's folder, case-insensitive fallback.
- `int sceSaveDataUmount2(uint32_t mode, const SaveDataMountPoint *mp)` (AnyPS5 `Export.cpp:1455-1468`):
  PARAMETER for a null or unterminated mount point, NOT_MOUNTED for one not mounted (AnyPS5 note
  46: Kyty answers NOT_FOUND; not measured), else 0 and the mount gone. The mode is not read.
- `int sceSaveDataPrepare(mp, param)`: 0, nothing read (AnyPS5 `Export.cpp:1215-1219`; note 9: what
  it does on the console is not known). Logged with the resource and mode.
- `int sceSaveDataCreateTransactionResource(uint32_t size)`: NOT_INITIALIZED before an initialize,
  else 0, 1, 2 ... (AnyPS5 `Export.cpp:441-445`).
- `int sceSaveDataGetEventResult(param, event)`: PARAMETER for a null event, else NOT_FOUND with no
  event queued (since lot 8, below, backups and conversions queue them). The param is not read: no
  filter by user or type, the oldest event is taken (recorded 2026-11-13, C5).
- Test (`system/test_savedata.c`, now 55 checks): NOT_FOUND then the result untouched, the
  PARAMETER cases, CREATE2 makes the folder at `/savedata0` with status 1, BUSY, a second save at
  `/savedata1`, EXISTS, RDONLY of an existing save with status 0, prepare, resources counting up,
  NOT_FOUND event, umount and NOT_MOUNTED after it, an unterminated mount point, MOUNT_FULL at the
  17th mount; the control as before.

## Parameters, icon, size, search, delete: SetParam / GetParam / SaveIcon / LoadIcon / GetMountInfo / DirNameSearch(Ps4) / Delete / Commit / DeleteTransactionResource / Terminate

Title A's Unity plugin `SaveData.prx` called `sceSaveDataSetParam` (NID `85zul--eGXs`) from
`SaveData.prx+0x2c75` after its first mount3, when the author pressed X on the menu
(`20261108-143635-system-kms`). The plugin imports 19 functions of `libSceSaveData_native` and 10
of `libSceSaveDataDialog.native`; their names were all resolved by hash from the references
(`tools/ps5scan/ps5scan.py names`, `system/libs/nid_names.tsv`). The group below is supplied at
once; `sceSaveDataBackup`, `sceSaveDataTransferringMountPs4` and the dialog were left to trap
(the first two are supplied since lot 8, below; the dialog still traps).

- Kept: a save's parameters beside its folder as `<name>.param` (the 1328-byte `SaveDataParam`),
  its size as `<name>.blocks` (text, written when mount3 makes the save with blocks), its icon
  inside it as `sce_sys/icon0.png` (AnyPS5 `Export.cpp:333-396`, `:843-846`, `:1221-1233`).
- Parameter types (AnyPS5 `SaveData.hpp:32-37`): ALL 0, TITLE 1, SUB_TITLE 2, DETAIL 3,
  USER_PARAM 4, MTIME 5.
- `sceSaveDataSetParam(mp, type, buf, size)` (`Export.cpp:1243-1270`): PARAMETER for a bad mount
  point, a null buffer, an unknown type, a size of 0 or, for a number, smaller than the field;
  NOT_MOUNTED; a text copied up to its NUL or the field less one byte, the rest zero; mtime set
  to now unless MTIME itself is set.
- `sceSaveDataGetParam(mp, type, buf, size, got)` (`:989-1014`): PARAMETER also for a buffer
  smaller than the field; the field and its size. mtime, when never kept, is the folder's.
- `sceSaveDataSaveIcon` / `LoadIcon` (`:1221-1233`, `:1072-1097`): min(buf_size, data_size)
  bytes written; read up to buf_size with data_size the whole size; NOT_FOUND without an icon.
- `sceSaveDataSaveIconByPath(mp, path)` (`Z7z6HXWORJY`; AnyPS5 5e58891 `Export.cpp:1393-1400`, added
  2026-11-25 for title D, its trap while writing its first save): PARAMETER for a null mount point
  or one with no NUL (`copy_mount_point`, `:465-473`), else OK; the source reads neither the path
  nor the mount, so no icon is written (what the console copies is not in the sources). Title D's
  run that hit the trap left an empty `slot0` (created, never written); on the next boot the title
  mounted it read-only, found no `*.save`, kept it mounted (`eboot.bin` 0x4c6879e skips Umount2),
  and its later save mount got BUSY, which it treats as a failure (0x4c67afb retries only
  0x809F000A): the loading screen stayed. Ariel's BUSY matches AnyPS5 (`Export.cpp:1255`).
- `sceSaveDataGetMountInfo(mp, info)` (`:967-987`): blocks (kept, else 16384), free blocks =
  blocks less the 64 KiB blocks of the save's files.
- `sceSaveDataDirNameSearch(cond, result)` (`:873-951`): PARAMETER for a null cond or result, a
  key other than 0-3 and 5 (DIRNAME, USER_PARAM, BLOCKS, MTIME, FREE_BLOCKS), an order above 1, an
  unterminated pattern; another title's id finds nothing; the user's saves matching the pattern
  (`%` any run, `_` one character), sorted by the key with names breaking ties, reversed for
  DESCENT; set_num = min(dir_names_num, hits) with parameters and sizes when asked.
  `DirNameSearchPs4`: no PS4 save data, 0 hits.
- `sceSaveDataDelete(del)` (`:762-789`): PARAMETER, BUSY while mounted, else the folder,
  parameters and blocks removed (0 also when there was none). Another title's id stops the run
  (2026-11-13, C5): AnyPS5 does not read the id, so it would remove this title's save of that
  name, and the console's answer is not known (AnyPS5 stops a mount of another title's save,
  `:2094`). Check and control: `test_savedata` (the old code removed this title's save).
- `sceSaveDataCommit` 0 (writes already reach the disk; what a commit does on the console is not
  known); `sceSaveDataDeleteTransactionResource` NOT_INITIALIZED or 0; `sceSaveDataTerminate`
  NOT_INITIALIZED with none left, BUSY for the last while a save is mounted, else one fewer.
- Test (`system/test_savedata.c`, now 103 checks): the parameters set and read back (a long text
  cut to 127 bytes, a number too short, an unknown type, a size of 0, a small buffer, a mount
  point not mounted), the icon saved and read into a smaller buffer, the free blocks with the
  icon, the search by pattern (`PARAMS0_` finds it, `PARAMS0` does not) and by user parameter
  descending, an unknown key, delete BUSY then gone, terminate BUSY then NOT_INITIALIZED; the
  control as before.

## Lot 8: Backup / TransferringMountPs4 / Convert / GetConvertProgress, and the event queue

The last four class A rows of `libSceSaveData_native` (import coverage, 2026-11-10), read offline
at the titles' call sites, not yet reached on the board: title A's `SaveData.prx` calls
`sceSaveDataBackup` (`+0xe54`, `+0xf04`) and `sceSaveDataTransferringMountPs4` (`+0x2700`), title
C's executable `sceSaveDataConvert` (`eboot.bin+0x688233c`) and `sceSaveDataGetConvertProgress`
(`+0x688222d`). Sources: AnyPS5 `Export.cpp:415-434`, `:1440-1480`, `:1497-1541`, its notes 16-18
and 36; records `SceTypes.hpp:1783-1789`, `:1825-1832`, `:1868-1873`.

- Records, each as the titles build it: `SaveDataBackup` 64 bytes (user id +0, title id pointer +8,
  name pointer +0x10, fingerprint +0x18; A zeroes 64 bytes and leaves the title id null),
  `SaveDataTransferringMount` 64 bytes (user id, title id, name, fingerprint; A sets all four, its
  result a 64-byte `SaveDataMountResult`), `SaveDataConvert` 64 bytes (user id +0, name pointer +8,
  48 bytes not read; C zeroes 56 bytes before it sets the two).
- `SaveDataEvent` is 104 bytes: type, error, user id, 4 bytes, a 16-byte title id, the 32-byte
  name, 40 reserved. Title C zeroes 104 bytes for it (`eboot.bin+0x6882184`); AnyPS5's 12-byte
  title id would make it 100. Types (AnyPS5 `Export.cpp:63-65`): UMOUNT_BACKUP 1, BACKUP 2, CONVERT
  5.
- The queue: a backup and a conversion complete within their call and queue one event each;
  `GetEventResult` takes the oldest. 64 kept (AnyPS5's has no bound), one past them dropped and
  logged.
- `sceSaveDataBackup(backup)`: PARAMETER for a null record or name or a name not NUL-terminated
  within 32 bytes (AnyPS5 note 36); else a BACKUP event (error 0, the user, the title id when
  given, the name) and 0. Nothing is copied, as in AnyPS5; where the console keeps a backup is not
  known, and none of the four titles imports a restore. A returns on any non-negative answer.
- `sceSaveDataTransferringMountPs4(mount, result)`: no PS4 save data is kept, so NOT_FOUND, the
  result zeroed (AnyPS5 `:1440-1447`).
- `sceSaveDataConvert(param)`: PARAMETER for a null record or name or a bad name; the progress back
  to 0; NOT_FOUND without that save of the user; else the save left as it is, the progress 1 and a
  CONVERT event (error 0). What the console converts is not known (AnyPS5 note 17).
- `sceSaveDataGetConvertProgress(float *)`: PARAMETER for null, NOT_INITIALIZED with no initialize,
  else the last conversion's progress (0 or 1); the last terminate sets it back to 0.
- What title C does with them: NOT_FOUND from Convert, and `0x809f001e` (its name and meaning not
  known), mean "go on without converting" (`eboot.bin+0x6882343`); 0 runs C's own conversion screen
  (`+0x6882359`), whose loop calls `GetEventResult` until a type-5 event, reads its error, and on
  0 shows 100 % with `sceSaveDataDialogProgressBarSetValue` (`+0x68821e6`, the dialog: class C, so
  that path traps there). While waiting it treats `0x809f0018` from `GetEventResult` as "not yet"
  and polls the progress: the console's answer while a conversion runs, which Ariel never gives;
  any other error ends the conversion with that error.
- Test (`system/test_savedata.c`, now 131 checks): the PARAMETER cases, the progress 0 before any
  conversion, NOT_FOUND with no event for a missing save, a backup then a conversion of an
  existing save taken oldest first with every field, NOT_FOUND after them, the progress 1 then 0
  after a failed conversion, the PS4 mount NOT_FOUND with its result zeroed, the progress
  NOT_INITIALIZED after the last terminate. New control: expecting the conversion as the first
  event taken must be seen as wrong.

## Title E: TransferringMount / PrepareForTransferring (2026-11-25)

Two rows only title E imports, read offline at its call sites (`eboot.bin`, statically), not yet
reached on the board. Its save layer has one mount routine (`eboot.bin+0xb609740`) that calls
`sceSaveDataMount3` when its request names no title id, else `sceSaveDataTransferringMountPs4`
or, with a flag of the request clear, `sceSaveDataTransferringMount` (`+0xb6098ed`), each with a
64-byte record (user id, title id, name, fingerprint) and a 64-byte `SaveDataMountResult`; any
answer but 0 (and -1, its own retry code) is a failed mount. After a mount it calls
`sceSaveDataPrepareForTransferring` in place of `sceSaveDataPrepare` when a flag of its save
object is set (`+0xb6086fa`, `+0xb60870a`), with the mount point and a 40-byte
`SaveDataPrepareParam` (its transaction resource, mode 0); the answer is not read. Which
requests set that flag is not read. The review of 2026-11-25 found that a failed
`TransferringMount` skips this section (`+0xb608643`), but a successful `Mount3` reaches the flag
test (`+0xb6086f3`, a byte of the save object other than the title id), so an ordinary save could
reach the stop if the flag is set. Seven byte writes to that field were found (values 1, 0, and one
constructor argument); which one reaches the save object is not resolved. The board run shows it.

- `int sceSaveDataTransferringMount(const SaveDataTransferringMount *m, SaveDataMountResult *r)`
  (NID `WAzWTZm1H+I`): Ariel keeps no transfer data, so NOT_FOUND, the result zeroed when given,
  the record read only for the log line (as `TransferringMountPs4`), nothing mounted: AnyPS5 `5e58891` `Export.cpp:1609-1622` (`6c1efc7`
  `:1440-1453`, the same code), which likewise has no PS4 data to hand over. Level 3,
  rank 6. The same answer as `TransferringMountPs4` (lot 8). Title E takes it as a failed mount.
  What a console with transfer data mounts, and where it keeps it, is not in the sources: a
  console that holds some would mount it; Ariel's answer is the console's with none.
- `int sceSaveDataPrepareForTransferring(const SaveDataMountPoint *mp, const SaveDataPrepareParam
  *p)` (NID `RvID8BVeg+g`): **a named stop**, always. AnyPS5 does not implement it (`5e58891`
  `Export.cpp:1744-1747`, `6c1efc7` `:1557-1560`: it throws), its note
  (`docs/dev/debt/libSceSaveData.native.md:15`) confirms only the arguments (the 16-byte mount
  point and 40-byte parameter of `sceSaveDataPrepare`) and says the preparation needs the
  save-data service; no other source has it. A transferring mount cannot exist in Ariel (above),
  so no correct answer can be given: the run stops with
  `sceSaveDataPrepareForTransferring: mount point "<mp>"`. If title E sets its flag for a save it
  mounted with `Mount3`, the stop shows it.
- Test (`system/test_savedata.c`, 145 checks): TransferringMount of this title's existing
  `SAVEDATA00` answers NOT_FOUND with the result zeroed and nothing mounted, with no result and
  with no record too; one fault count of those checks run on the library (0 faults) and, as the
  control, on two defective stand-ins, one that mounts the save as `Mount3` would and one that
  leaves the result untouched (both must show faults). PrepareForTransferring stops in a fork
  for a mounted save's mount point and for none; control: `sceSaveDataPrepare`, the defect of
  answering it as Prepare, run the same way does not stop.

## On the board

- `20261107-183724-system`: the initialize and the memory blob run; title A reads its output status
  again and goes on to libSceSystemService `sceSystemServiceGetHdrToneMapLuminance` from
  `eboot.bin+0x1719f38`.
