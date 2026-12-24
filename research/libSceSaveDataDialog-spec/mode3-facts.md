# libSceSaveDataDialog mode 3 (system messages): facts, title requests, options (2026-12-08)

Research for the open point "Mode 3 ... D4c" of `research/libSceSaveDataDialog-spec.md`. Not
committed; no code changed. Three titles stop at `sceSaveDataDialogOpen` mode 3: D, E and F (run
seventeenth). Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree".

## Sources and their rank

| Id | Source | What it is | Rank |
|---|---|---|---|
| T-F | title F's executable, read in `private/` (disassembly kept in the scratchpad, deleted after) | the title's own call sites | 2 |
| T-D, T-E | titles D's and E's call sites, `research/libSceSaveDataDialog-spec.md` "How the titles call it" | the titles' own call sites | 2 |
| H | `PSTools/ps4_unjail` `ps4_unjail/SaveDataDialog.h` (commit 952fff7, 2021-11-17; marked "revesed" in the file, no licence: read only, nothing copied) | a reverse-engineered PS4 header | names and values only; not a behaviour source |
| S | shadPS4 8317cf4 `src/core/libraries/save_data/dialog/savedatadialog_ui.{h,cpp}` (GPL-2.0: facts only, restated) | one emulator's PS4 dialog, drawn by itself | 6 |
| A | AnyPS5 1891347 `libSceSaveDataDialog.native/Export.cpp` and its debt note (GPL-2.0: facts only) | one emulator, no dialog drawn | 6 |

H (2021) predates S's dialog (2024); whether S read H is not known, so they are not claimed
independent. No source measured a console. No Sony material was used.

## 1. The system message types (names and values)

`SceSaveDataDialogSystemMessageType`, the `sysMsgParam` @0 (i32); @8 a u64 `value`; then 32
reserved bytes (the block 0x30 bytes, as the titles allocate it). Names and values agree in H and S:

| Value | Name | Buttons and result in S (rank 6) | `value` @8 in S | Seen in a title (rank 2, the meaning inferred from the context) |
|---|---|---|---|---|
| 0 | INVALID (H only) | - | - | - |
| 1 | NODATA | one OK; "return cancel" kind (below) | not read | F: after `Mount3` RDONLY answers NOT_FOUND 0x809F0008 |
| 2 | CONFIRM | YES and NO | not read | F: after a choice in its list, YES checked (below) |
| 3 | OVERWRITE | YES and NO | not read | - |
| 4 | NOSPACE | one OK; "return cancel" kind | blocks needed (S multiplies by the block size to print a size) | D: after `Mount3` answers NO_SPACE_FS 0x809F000A, value 0; E: read in its GetResult; F: after a mount answers 0x809F000A, value 0 |
| 5 | PROGRESS | no OK; a Cancel only when `optionParam.back` enables it | not read | - |
| 6 | FILE_CORRUPTED | one OK; "return cancel" kind | not read | E (GetResult); F: after a failed `sceKernelRename` in its save path |
| 7 | FINISHED | one OK; "return cancel" kind | not read | F: at the end of a save (dispType 1), a load (2), a delete (3), when a flag of its own is set |
| 8 | NOSPACE_CONTINUABLE | one OK; "return cancel" kind | blocks needed | the other title (spec, "Also read"); F: the same site as its 4, chosen by a flag of its own (type = 4 + 4 x flag) |
| 10 | CORRUPTED_AND_DELETED (H: ..._DELETE) | OK and Cancel (Back enabled by default) | not read | - |
| 11 | CORRUPTED_AND_CREATED (H: ..._CREATE) | OK and Cancel | not read | - |
| 13 | CORRUPTED_AND_RESTORE | OK and Cancel | not read | - |
| 14 | TOTAL_SIZE_EXCEEDED | one OK | not read | - |

9 and 12 are named by neither source. Title F's own code groups 1, 6 and 14 apart (a bit mask
0x4042 in the method that fills `items`: for these three it fills no `dirName`; for the others it
formats the save's name), a rank-2 hint that those three are not about one named save.

Other enums (H and S agree): dialog mode LIST 1, USER_MSG 2, SYSTEM_MSG 3, ERROR_CODE 4,
PROGRESS_BAR 5; `dispType` SAVE 1, LOAD 2, DELETE 3 (H: INVALID 0); button type OK 0, YESNO 1, NONE
2, OKCANCEL 3; button id INVALID 0, OK 1, YES 1, NO 2; `optionParam.back` ENABLE 0, DISABLE 1;
progress `sysMsgType` INVALID 0, PROGRESS 1, RESTORE 2; item style 0..2. The common result
OK 0, USER_CANCELED 1 (`research/libSceSaveDataDialog-spec.md`).

## 2. What the console shows and answers

- **Measured:** nothing (no console). **The words:** unknown. S prints English sentences of its
  own per type and `dispType` (some marked unknown by S itself); they are not the console's text
  and are not a source. Ariel's UI track would draw neutral words.
- **Status sequence** (common dialog; titles D, E, F all poll it): Initialize -> 1, Open -> 2
  (running), the user's answer -> 3 (finished), GetResult, Terminate. Title F retries Initialize
  after BUSY 0x80B80008 (10 ms sleep) and accepts ALREADY_INITIALIZED 0x80B80004 (rank 2: what it
  tolerates, not what the console answers).
- **The result** (S, rank 6; layout also in H): `mode` (the dialog's), `result`, `buttonId`, the
  `dirName` buffer and the `param` (SaveDataParam, 0x530 bytes) when the title gives them,
  `userData`. In S a system message fills `dirName` from the first item when it has one.
- **Which result a one-button message gives** (S, rank 6, no other source): for the "return
  cancel" kinds (1, 4, 6, 7, 8) the OK press answers `result` USER_CANCELED with `buttonId` INVALID
  0 for titles built with a PS4 SDK below 4.50, else `result` OK 0 with `buttonId` 1. A YES/NO
  message: YES -> OK 0, button 1; NO -> before 4.50 USER_CANCELED + 0, else OK 0, button 2. A
  Cancel -> USER_CANCELED + 0. What a PS5-SDK title gets is not in any source.
- A has mode 3 finish at once with `result` 0, `buttonId` 1 and no dialog (its own stub; its debt
  note says the parameter layouts are not sourced): no evidence of the console.

## 3. Title F's requests (read 2026-12-08, rank 2)

One dialog class family in the save system, each dialog an object whose @8 is the 0x98-byte
parameter; one shared constructor zeroes it and sets: the common base (size 0x30, the magic
0xC0D1A109 + the low 32 bits of its address), `size` 0x98; `animParam` -> a 0x28-byte block, zero
(its layout in S, `savedatadialog_ui.h:35-38, 109-113`, facts only: `userOK` u32 @0 and `userCancel`
u32 @4, DialogAnimation ON 0 / OFF 1, then 32 reserved bytes; so zero = both animations on);
`items` -> a 0x60-byte block: `userId`, **`titleId` set** (a pointer to the title's own id
string), `dirName` NULL, `dirNameNum` 0, `focusPosDirName` 0, **`itemStyle` 1**; **`optionParam`
-> a 0x24-byte block, `back` 1 (DISABLE)**, and its @4 set to 1 when a value of the title's own lies
in 100..108 (@4 is reserved in H and S: its meaning is unknown). `sysMsgParam` is left NULL by the
constructor (corrected 2026-12-09, review of the 2026-12-09 commit: the constructor at 0x7889ec0 zeroes the object
and never stores @0x58; only mode 3's set-mode at 0x788aa20 points it at a 0x30-byte block, and
across 0x7883000..0x788e000 that is the only such store; modes 1 and 5 never set it). The result record it passes to GetResult has **`dirName` and `param` (a 0x530 buffer)
pointers set**. A generic "show" routine: UpdateStatus (closing a stale dialog), fill items, set
the mode, UpdateStatus, Initialize, Open (the run's log shows exactly this order); a generic wait:
UpdateStatus every 1 ms until 3, GetResult, Terminate.

| Site (`eboot.bin` text) | When | mode / dispType | sysMsgParam | What F does with the answer |
|---|---|---|---|---|
| 0x788717a (load) | `Mount3` mode 1 (RDONLY) answered 0x809F0008 | 3 / 2 (LOAD) | type 1, value 0 | GetResult checked for < 0 only; no field read; the load returns failure, the error 0x809F0008 kept |
| 0x7884b96 (list) | after its mode 1 list returns a choice | 3 / its dispType (1, 2, 3) | type 2, value 0 | reads `buttonId` @8 and `result` @4: button 1 and result 0 proceed; anything else re-opens the list |
| 0x7883ae9 (mount) | either of its mounts (mode 1, or 0x21) answered 0x809F000A | 3 / 1 | type 4 or 8, value 0 | GetResult < 0 only; the save fails |
| 0x78862a2 (save) | `sceKernelRename` failed | 3 / 1 | type 6, value 0 | GetResult < 0 only |
| 0x78863ae, 0x7887a9a, 0x7887ffa | end of a save / load / delete, if the title's flags say so | 3 / 1, 2, 3 | type 7, value 0 | wait only |
| 0x7888ba8 | other errors | 4 / given | `errorCodeParam` = the error | Open's 0x80B8000A tolerated |
| 0x78847e4; 0x7887064 (also 0x78856c1, not read) | list; progress | 1 / 1..3; 5 / 2 | `progBarParam` barType 0, sysMsgType 1 (PROGRESS) | - |

The run-seventeenth stop is the first row: mode 3, dispType 2, type 1 (NODATA), value 0.

**Gaps against today's library** (each a named stop in `system/libs/` today): mode 3 itself;
`dispType` non-zero; `animParam`, `optionParam`, `sysMsgParam`, `progBarParam`, `errorCodeParam`
set; items' `titleId` set and a non-zero byte in @0x1c..0x5f (`itemStyle` @0x38); GetResult's
`param` pointer set. Titles D and E set some of the same (D a 0x28 block @0x40). (2026-12-09: all
taken by amendments 4 and 5, but `errorCodeParam` (mode 4) and `optionParam` @4, which stay named
stops; the spec, "Mode 3" and "Modes 1 and 5 as title F builds them".)

## 4. Title F's first boot: is NOT_FOUND right, and what then

- **NOT_FOUND for RDONLY with no save:** A (AnyPS5 `Export.cpp`, as `research/libSceSaveData-spec.md`
  records) and S (`savedata.cpp`: no create flag and no save -> NOT_FOUND) agree, rank 5 if
  independent (not shown); Ariel answers the same. Title F's own code handles exactly this answer
  with a NODATA message (rank 2), which supports it.
- **On a console** (inferred from F's code, not measured): F would show "no saved data" (type 1,
  one OK), wait for it, and its load step returns failure with 0x809F0008 kept. What it does next
  is decided by its save thread's request machine (a 35-case dispatch in 0x7862xxx), not traced
  here.
- **Creating the save:** F's save path mounts with mode 0x21 (bit 0x20 CREATE2, which Ariel makes
  or opens, `research/libSceSaveData-spec.md`; bit 1 RDONLY with it, not interpreted), then
  `sceSaveDataPrepare`. So once the title asks to save, Ariel's library would create the folder.
  Whether F saves by itself after "no data" (new game) is not statically proven: a run past the
  dialog will show it.

## What is still unknown

- The console's words for every type; whether the console shows the save's icon/title above a
  message (S draws the first item); what NOSPACE shows with `value` 0 (D and F pass 0).
- The result of a one-button message for a PS5 title (OK 0 + button 1, or USER_CANCELED + 0): only
  S speaks, keyed on PS4 SDK versions; F ignores it for every one-button type, D never reads it, E
  reads `result` for types 4 and 6.
- `optionParam` @4 (F sets 1 under a condition): reserved in both headers.
- Whether the console refuses an unknown type (9, 12, > 14) and with which error.
- Back (Circle) on a message: S takes Cancel only where it shows one; with `back` DISABLE (F) none.

## Options for Ariel (closest to the PS5 first)

- **(a) Implement mode 3 as the console's system message** (recommended): accept the request as
  the titles build it (the sub-parameters above, `dispType` 1..3, items' `titleId` and
  `itemStyle`, `optionParam.back`, the result's `param`); pass the type, `value` and `dispType` to
  the dialog page as a new request (an amendment to `sdk/PROPOSAL-ime-dialog-channel.md`, since
  the page's kind 5 carries no type); the UI track draws neutral words per type and the buttons of
  the table (OK; YES/NO for 2 and 3; none for 5; OK/Cancel for 10, 11, 13 when Back is enabled).
  Result: YES/OK -> `result` 0, `buttonId` 1; NO -> 0 and 2; Cancel or Back -> 1 and 0 (the PS4
  >= 4.50 reading of S, the only one for a recent SDK; marked rank 6 and Ariel's choice for PS5).
  Unknown types stay named stops. Fill `param` from the save's parameters when the message names
  a save, else leave it. Unblocks D, E and F with no title-specific path.
- **(b) The same answers without drawing** (the library finishes the message with OK at once): no
  page change, but the user never sees "no data" or "not enough space"; it is A's stub, not the
  console; a CONFIRM would proceed without the user. Only as a stopgap the author approves.
- **(c) Keep the stop** (today): D, E and F cannot pass their first boot.

## To decide

1. (a), with a proposal amendment for the page request (type, value, dispType) and the UI
   track's drawing; or (b) as a stopgap until the UI draws it.
2. The one-button result for PS5 titles: OK 0 + button 1 (recommended, S's recent-SDK reading) or
   USER_CANCELED + 0.
