# libSceSaveDataDialog modes 1 (list) and 5 (progress bar): title F's requests, facts (2026-12-09)

Research for `sdk/PROPOSAL-ime-dialog-channel-amendment5.md`. No code changed. Ranks are those of
`docs/PS5-ALIGNMENT.md`, "When the sources disagree". Sources as in `mode3-facts.md`: **T-F** title
F's executable, read in `private/` (disassembly in the scratchpad, deleted after; rank 2); **H**
`PSTools/ps4_unjail` `ps4_unjail/SaveDataDialog.h` (master; a reverse-engineered PS4 header, no
licence: names, values and layouts only, nothing copied); **S** shadPS4 8317cf4 (full
8317cf44e0ac0a8f2bcde36f369ede568a1bc5a1) `src/core/libraries/save_data/dialog/savedatadialog_ui.{h,cpp}`
and `savedatadialog.cpp` (GPL-2.0: facts restated, nothing copied; rank 6; read through a fetch tool
that gave no line numbers: each fact is located by its struct or function name). H and S are not
claimed independent. No console was measured; no Sony material was used.

## 1. Title F's imports and the dialog objects (T-F)

- Imports of libSceSaveDataDialog: Initialize, Open, UpdateStatus, GetResult, Close, Terminate,
  **ProgressBarSetValue**. Not imported: GetStatus, **ProgressBarInc** (the spec's list "A, C and F"
  for Inc is wrong for F), IsReadyToDisplay. Open is called from two places only: the generic Open
  (0x788aa40, the classes' common one) and the error-code class's own (0x788db90, mode 4).
- Four dialog classes share one constructor (0x7889ec0, `mode3-facts.md` section 3); each has a
  virtual "set mode" and a virtual "fill items(slot)":

| vtable | Mode | Set mode | Fill items | Where built (site, the class's own id) |
|---|---|---|---|---|
| 0xba400f8 | 1 list | 0x788d2f0: mode 1 | 0x788d300 (its own, below) | 0x78847e4 (id 0x75) |
| 0xba3fe20 | 3 system message | 0x788aa20: mode 3, sysMsgParam | 0x788aa80 (the common one) | 0x7883ae9, 0x7884b96, 0x78862a2, 0x78863ae, 0x788717a, 0x7887a9a, 0x7887ffa (id 0x76) |
| 0xba400c0 | 5 progress bar | 0x788d210: mode 5, progBarParam | 0x788d2c0: the common one, then `dirNameNum` = 1 when `dirName` is NULL | 0x78856c1 save, 0x7887064 load, 0x7887d78 delete (id 0x77) |
| 0xba40130 | 4 error code | 0x788db80: mode 4 | 0x788aa80 | 0x7888ba8 (out of scope) |

- **The show routine** (0x78842f0, every dialog): writes `dispType` (@0x38) from its argument; if
  UpdateStatus is neither 0 nor 3, closes the stale dialog first (0x7886e20, below); fill items;
  set mode; Initialize (retried every 10 ms on BUSY 0x80B80008, ALREADY_INITIALIZED 0x80B80004
  tolerated); Open.
- **The close routine** (0x7886e20, used for every bar's end and for a stale dialog): a 0x24-byte
  parameter zeroed, Close; then UpdateStatus every 1 ms while it answers 2, up to a time limit of
  its own; Terminate. No GetResult after a Close.

## 2. The parameter the constructor builds (T-F; layouts: H and S)

Every dialog (the `mode3-facts.md` facts, completed): the 0x98-byte parameter, `size` 0x98, the magic;
`animParam` -> 0x28 bytes, all zero; `optionParam` -> 0x24 bytes, `back` 1 (DISABLE), @4 = 1 when a
value of the title's own lies in 100..108; `items` -> 0x60 bytes: `userId`, `titleId` -> the
title's own id (10 bytes copied into a 16-byte buffer, the rest zero), `focusPosDirName` NULL,
`itemStyle` 1; a 0x38-byte block for `newItem` (below); the GetResult record (0x48 bytes) with
`dirName` -> a 32-byte buffer and `param` -> a 0x530-byte buffer. The same value 100..108 also
makes F's name search call `sceSaveDataDirNameSearchPs4` instead of `sceSaveDataDirNameSearch`
(0x78855c3..0x78855e6): a hint that @4 concerns PS4 saves; its meaning stays unknown.

**The items, offsets** (H and S agree on the order; F writes exactly these places): `userId` i32
@0, `titleId` ptr @8, `dirName` ptr @0x10, `dirNameNum` u32 @0x18, pad @0x1c, `newItem` ptr @0x20,
`focusPos` i32 @0x28, pad @0x2c, `focusPosDirName` ptr @0x30, `itemStyle` i32 @0x38, reserved
(S 32 bytes, H 36) to 0x60.

**`newItem`** (H and S: `title` const char* @0, `iconBuf` ptr @8, `iconSize` size_t @0x10, 32
reserved bytes, 0x38 in all). F zeroes the block, then fills `iconBuf` and `iconSize` from a PNG
file of its own package (helper 0x78869a0: a path built from a number of its own, the file read
whole into a buffer it allocates) **when that file opens**; `title` stays NULL. Whether the file
exists was not checked (only the executable is in `private/`).

**`progBarParam`** (mode 5; H and S: `barType` u32 @0, pad, `msg` const char* @8, `sysMsgType`
@0x10, 28 reserved bytes, 0x30): F zeroes it, `barType` 0 (PERCENTAGE, the only value), `msg`
NULL, `sysMsgType` 1 (PROGRESS; H and S: INVALID 0, PROGRESS 1, RESTORE 2).

## 3. Mode 1, the list (T-F, 0x78847a0 and its fill 0x788d300)

Three entries of the save system's own table (0xba3fce8...): "choose to save" (dispType 1,
0x7884790), "to load" (2, 0x7884e70), "to delete" (3, 0x7884e80), each the same function with its
dispType. **What it sets beyond the constructor:**
- `optionParam.back` **0 (ENABLE)**: the list alone overrides the constructor's 1.
- `dispType` 1, 2 or 3 (the entry's).
- `dirName` -> an array of 32-byte names, `dirNameNum` their count: the result of F's
  `sceSaveDataDirNameSearch` with a name pattern of its own (capacity 0x400 = 1024 names, their
  params in a 1024 x 0x530 buffer). Under a condition of its own state (one flag per dispType),
  F inserts **one more name first**, a name it formats for its slot 0, and counts it; whether a
  save of that name exists on disk is not read. With no names and no such flag the list is not
  opened (F's own error 0x6b), so a load or delete list is never empty.
- `newItem` -> its block **only when `dispType` is 1 (save)**, the count is at most 0x3ff and a flag
  of its own is set (independent of the icon: `iconBuf` may be NULL); else NULL.
- `focusPos` **6 (DIRNAME)** with `focusPosDirName` -> a 32-byte name it formats from the slot it
  last used, when it has one and did not insert the extra name; else `focusPos` 0 (LISTHEAD) and
  NULL. (FocusPos, H and S: LISTHEAD 0, LISTTAIL 1, DATAHEAD 2, DATATAIL 3, DATALATEST 4,
  DATAOLDEST 5, DIRNAME 6.)
- `itemStyle` 1 (S: TITLE_SUBTITLE_DATESIZE; 0 TITLE_DATASIZE_SUBTITLE, 2 TITLE_DATESIZE; H names
  0 TITLE_DATESIZE_SUBTITLE, same values).

**What F reads back** (record @0x260 of the object): it waits (UpdateStatus every 1 ms until 3),
GetResult, Terminate; then `result` @4: **1 -> its "canceled" outcome**; otherwise the **first byte
of the `dirName` buffer**: empty -> a new save (it picks a free slot itself); not empty -> it reads
**`param`'s u32 @0x500** (`user_param` of `struct sd_param`, `system/libs/savedata_param.h`: the
slot number it stored when saving). `buttonId` is not read. Then the system message (mode 3):
`sysMsgType` **3 (OVERWRITE) when saving over an existing save**, 2 (CONFIRM) for a new save, a
load or a delete; YES (`buttonId` 1, `result` 0) returns the chosen slot to its request machine;
anything else reopens the list.

## 4. Mode 5, the bar (T-F, 0x7885640 save, 0x7886fe0 load, 0x7887c10 delete)

Each operation shows the bar only when a state value of its own lies in 2..4, with the slot it
works on and `dispType` 1, 2 or 3. **Items:** the common fill (0x788aa80): F searches the save of
that slot; found -> `dirName` -> its name(s), `dirNameNum` the count; not found (a new save) ->
**`dirName` NULL and, in the bar's fill, `dirNameNum` 1**; `newItem` set when the icon loaded.
`optionParam.back` 1. **SetValue** (target 0, always after an UpdateStatus whose answer is not
read): save 0, 1, 50, then 50 + 25 x written / total (50..75), 75, 100; load its current value
(0 or 1), then 100; delete none (the bar stays at 0). **The end:** the close routine (Close,
UpdateStatus until not 2, Terminate), then FINISHED (mode 3 type 7) when a flag of its own is set.
An error while the bar is up (NOSPACE 4/8 at 0x7883ae9, FILE_CORRUPTED 6 at 0x78862a2, NODATA 1 at
0x788717a) opens a mode 3 message through the show routine, which first closes the running bar.

**The flows**, as the code orders them (the order between a list and the operation is F's request
machine, 0x7862xxx, not traced): save: list (1) -> OVERWRITE (3) or CONFIRM (2) -> bar (5, 1) ->
[NOSPACE / FILE_CORRUPTED] -> close -> FINISHED (7, 1). Load: list (2) -> CONFIRM (2) -> bar (5,
2) -> mount -> [NODATA (1, 2)] -> SetValue 100 -> close -> FINISHED (7, 2). Delete: list (3) ->
CONFIRM (2) -> bar (5, 3) -> `sceSaveDataDelete` -> close -> FINISHED (7, 3). At first boot F loads
with no list (`mode3-facts.md` section 4).

## 5. Consequences for mode 3 (amendment 4's library)

- **Type 3 OVERWRITE** is asked by F (save over a save): amendment 4 stops it ("no title read asks
  it"). S: YES and NO, like CONFIRM.
- **`newItem` on mode 3:** the common fill sets it for every type but 1, 6 and 14 whenever the icon
  loaded: CONFIRM, OVERWRITE, NOSPACE, FINISHED would stop at "a non-zero byte in the items'
  @0x20". `dirNameNum` there is the search's count (normally one name, the slot's).
- Both taken since 2026-12-09 (amendment 5, 25A, the library's step): OVERWRITE with YES and NO,
  `newItem` carried as on a bar.

## 6. What S does with these fields (rank 6, one emulator, drawn by itself)

- **List rows:** from `dirName`, empty names skipped; a name whose save has no parameter file is
  **skipped silently**. Each row: title (or a word of S's own), subtitle, date and size (the
  folder's total), the save's icon; corrupted saves marked. `itemStyle`: 0 title, date-size,
  subtitle; 1 title, subtitle, date-size; 2 title, date-size (no subtitle).
- **New item row:** only with `dispType` SAVE and `newItem` set; always the first row; its title
  `newItem.title`, else S's own word; its icon from `iconBuf`/`iconSize` when both are set, else the
  title's own save icon file. Chosen: `result` OK, `buttonId` INVALID 0, `dirName` an empty
  string, `param` left as it was.
- **`dispType`** changes the list's header (save, load, delete words) and whether the new item
  exists. **Initial focus:** LISTHEAD / DATAHEAD the first row, LISTTAIL / DATATAIL the last,
  DATALATEST the newest; DIRNAME the row of that name (no match: no change, so the first row).
- **A save chosen:** `result` OK, `buttonId` **0**, `dirName` its name, `param` its parameters.
  (AnyPS5, rank 6, answers `buttonId` 1: the two emulators disagree; F does not read it.) **Back**
  (shown unless `back` is DISABLE): `result` USER_CANCELED, `buttonId` 0, `dirName` empty.
- **Bar:** shows the first existing save named, else the new item; `dirNameNum` 1 with `dirName`
  NULL gives no names (no fault). Its words: `msg` when set, else by `sysMsgType` PROGRESS per
  `dispType` (saving, loading, deleting), RESTORE its own; no buttons; Close answers OK.
  SetValue sets, Inc adds, target 0 only.
- `animParam` is read nowhere; `optionParam.back` is read on the list and on system messages only.
- Open validates the status, NULL and the two sizes only (no mode, `dispType` or items checks).

## What is still unknown

- The console's words, its rows' layout and whether it skips names without a save.
- `buttonId` after a list choice on a console (0 in S, 1 in AnyPS5).
- `optionParam` @4 (correlated with F's PS4-save search, meaning unknown).
- Whether F's icon file exists, so whether `newItem.iconBuf` is set on Ariel's runs.
- The flag conditions of F's own state (the inserted slot-0 name, `newItem`, the bar's 2..4).
