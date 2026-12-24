# libSceAppContent specification (Part III, 2026-11-07)

Scope: the 8 libSceAppContent functions title A's executable imports (its
`Il2cppUserAssemblies.prx` imports 2 of them, title B's executable 1), as
`system/libs/app_content.c` supplies them. The author's direction (2026-11-07): implement
directly with the options closest to the PS5, documented here.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for the answers here, the SKU flag 3 included.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied: AnyPS5 `6c1efc7`
`core/libs/prx/libSceAppContent/Export.cpp:18-30` (codes, constants), `:115-247` (the functions),
`core/libs/SceTypes.hpp:1521-1524, 1875-1883` (records), `docs/dev/debt/libSceAppContent.md`
(nothing here measured on a console; its error codes for `/temp0` follow fpPS4, its pointer ABI
SharpProspero). Kyty `4733b7e` has no libSceAppContent. Nothing here was run on a PS5.

## The model

The title's application-content service: boot parameters, the title's own `param.json` values,
its temporary-data area (`/temp0`), its download-data area (`/download0`) and its additional
content (add-ons, DLC). Ariel: **no add-on is installed**, `/download0` exists only when
`param.json` declares download data (`<root>/user/download/<title id>`), and `/temp0` is a
folder of the system root, `<root>/user/temp/<title id>` (`sdk/PROPOSAL-storage-layout.md`
option 5A, Ariel's names: where the console keeps them is a gap; `system/libs/kernel_file.c`),
resolved like the other mounts once it is mounted.

## Facts used

- **Error codes** (`Export.cpp:18-24`): NOT_INITIALIZED `0x80D90001`, PARAMETER `0x80D90002`,
  BUSY `0x80D90003`, NOT_MOUNTED `0x80D90004`, NOT_FOUND `0x80D90005`, DRM_NO_ENTITLEMENT
  `0x80D90007`.
- **Records** (`SceTypes.hpp`): `SceAppContentInitParam` 32 reserved bytes;
  `SceAppContentBootParam` 4 reserved, `uint32 attr`, 32 reserved (40 bytes);
  `SceAppContentMountPoint` `char data[16]`; `SceNpUnifiedEntitlementLabel` 17 characters and 3
  padding bytes (20).
- **The SDK gate.** From SDK `0x01500000` AnyPS5 refuses a second `Initialize` (BUSY), null
  records and nonzero reserved bytes (PARAMETER), and an entitlement label with nonzero padding
  (PARAMETER). AnyPS5 reads the version at `PT_SCE_PROCPARAM` +0x10, which
  `research/libkernel-spec/time_process.md` names the **PS4** SDK version; Ariel reads +0x14, the
  PS5 (Prospero) SDK version. Both reference titles are above the gate in both fields (A: +0x10
  `0x12590001`, +0x14 `0x11000040`, the same value as its `param.json` `sdkVersion`; B: `0x10090001`,
  `0x06000038`), so the choice does not change their answers.
- **`sceAppContentAppParamGetInt`:** id 0 is the SKU flag, 3 = the full game (AnyPS5); ids 1-4 are
  `param.json` `userDefinedParam1..4` (0 when absent); any other id PARAMETER.

## Functions

| Function | NID | Used by | Ariel |
|---|---|---|---|
| sceAppContentInitialize | `R9lA82OraNs` | A (exe, Il2cpp), B | the gate's checks; zeroed boot record (no boot attributes) |
| sceAppContentAppParamGetInt | `99b82IKXpH4` | A | SKU 3; `userDefinedParam1..4` from `param.json` |
| sceAppContentAddcontMount | `VANhIWcqYak` | A | PARAMETER for null or a padded label, else NOT_FOUND (not installed) |
| sceAppContentAddcontUnmount | `3rHWaV-1KC4` | A | PARAMETER for null, else NOT_FOUND |
| sceAppContentDownloadDataGetAvailableSpaceKb | `Gl6w5i0JokY` | A | NOT_MOUNTED unless `/download0..2`; the quota `downloadDataSize` MiB capped by free space; 0 KB without one |
| sceAppContentTemporaryDataMount2 | `buYbeLOGWmA` | A (exe, Il2cpp) | option above 1 PARAMETER; BUSY if mounted; make (option 1: empty) and mount `/temp0`; writes `"/temp0"` zero-filled |
| sceAppContentTemporaryDataFormat | `a5N7lAG0y2Q` | A | NOT_MOUNTED unless `/temp0` is mounted; empty it, keep the folder |
| sceAppContentTemporaryDataGetAvailableSpaceKb | `SaKib2Ug0yI` | A | NOT_MOUNTED unless mounted; the free space of its file system |
| sceAppContentTemporaryDataUnmount | `bcolXMmp6qQ` | E | PARAMETER for null; NOT_MOUNTED unless `/temp0` is mounted and named; the mount gone, its folder and files kept (below) |

Every call but `Initialize` returns NOT_INITIALIZED first. Board-free checks: `system/test_files`
(the appcontent section, 24 of its 81 expectations).

## Open

- The PS5's own answers: not measured in any source used here.
- `/download0`'s available space does not subtract what is already used (AnyPS5 does); no reference
  title declares download data.
- `/temp0` cannot be made without a `param.json` (no title folder): no source gives the PS5's
  answer, so Ariel stops the run there and says why.
- Unmount: the console's handling of files the title still has open across an unmount is not
  known (AnyPS5's note, line 37, "unverified"); Ariel keeps them usable, as AnyPS5 does.
- AnyPS5 5e58891 answers PARAMETER for an unreadable mount-point pointer (a guest copy); Ariel
  does not detect an unmapped pointer (the title faults), as in the rest of this library.

## Title E: sceAppContentTemporaryDataUnmount (2026-11-25, lot 3)

Class A (the title's own storage; nothing offline about it). Source: AnyPS5 5e58891
`core/libs/prx/libSceAppContent/Export.cpp:392-402` (6c1efc7 `:249-258`, the same answers), its
test `core/libs/tests/GuestAppContent.cpp:260-320`, its note `docs/dev/debt/libSceAppContent.md:37`.
Level 3, rank 6; nothing measured on a PS5.

- Order: NOT_INITIALIZED before an initialize; PARAMETER for a null mount point; NOT_MOUNTED when
  `/temp0` is not mounted or the record does not name `/temp0` (the 16 bytes compared as
  `strncmp`); else 0.
- Effect: the mount is gone (`kernel_file.c` `ariel_temp0_umount`, as `ariel_save_umount`): a path
  under `/temp0` answers ENOENT, `TemporaryDataFormat` and `GetAvailableSpaceKb` answer
  NOT_MOUNTED, and a later `TemporaryDataMount2` mounts it again with the files kept (option 0)
  or emptied (option 1). The folder and its files stay; descriptors already open stay usable.
- **Title E's call** (`eboot.bin`, read statically): one call site, `eboot.bin+0x9758a9a`, in a
  destructor (it sets the object's vtables first) that passes the record kept at the object's
  `+0x670`, then goes on to free the object's other members. So it runs when that object is
  destroyed, after its mount; every answer is reachable from the reference's model and none is a
  stop. The result is not read.
- Test: `system/test_files` (appcontent section): the checks of `unmount_faults` (null, another
  name, the unmount, ENOENT under `/temp0`, the file kept on disk, twice NOT_MOUNTED, space and
  format NOT_MOUNTED, the mount again with the file there) and a control that runs them on three
  defective stand-ins (success with nothing unmounted; an unmount that formats; one that ignores
  the name), each of which must show faults.
