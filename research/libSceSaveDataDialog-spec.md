# libSceSaveDataDialog specification (titles D and E, 2026-12-01)

Scope: the `libSceSaveDataDialog.native` calls titles D and E import (seven between them:
Initialize, Open, UpdateStatus, Terminate in both; GetStatus, GetResult, Close in E alone), and the
two progress bar calls a mode 5 dialog needs (ProgressBarSetValue, ProgressBarInc: imported by
titles A and C; title F imports SetValue only, `modes15-facts.md` section 1; not by D or E). The runtime side of the dialog page's kind 5
(`sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 2, 6A and 7A, approved 2026-11-25; the page
`system/libs/dialog_page.h`, the launcher's rules `shell/launcher/dialog_host.h`). Claimed by title
E's track (2026-12-01). Not implemented: `IsReadyToDisplay` (titles A and C only; AnyPS5 answers a
constant 1, its own, not a console's behaviour), left as a trap.

## Sources

The proposal's Amendment 2, "Facts", libSceSaveDataDialog (AnyPS5, GPL-2.0, read by the proposal's
author only, evidence level 3: an emulator, nothing measured on a PS5). Nothing was copied; no file
of AnyPS5 was opened for this step.

- `6c1efc7` `libSceSaveDataDialog.native/SaveDataDialog.hpp`: the errors (:7-14) param 0x80B80001,
  not initialized 0x80B80003, already initialized 0x80B80004, not finished 0x80B80005, invalid
  state 0x80B80006, not running 0x80B8000B, null argument 0x80B8000D; mode 5 the progress bar
  (:21); result OK 0 and button OK 1, its only values (:23-24); a name 32 bytes, the NUL inside
  (:26-28); the items (:30-36) `userId`, `titleId` (not read), `dirName` (a pointer to 32-byte
  names), `dirNameNum`; the parameter (:38-54) the common base's 48 bytes, `size`, `mode` (read),
  `dispType` (not read), the pointers `animParam`, `items` (read), `userMsgParam`, `sysMsgParam`,
  `errorCodeParam`, `progBarParam` (none read), `userData` (read), `optionParam`, `wizardParam`,
  152 bytes; the result (:56-65) `mode`, `result`, `buttonId`, a `dirName` buffer the title gives,
  `param`, `userData`.
- `Export.cpp`: every mode but 5 finishes at once with the first non-empty name (:69-93, :84);
  mode 5 runs until the title's Close (:95-102); SetValue and Inc on target 0, a rate up to 100,
  only while running (:119-138); no SetMsg in this library.
- `core/libs/tests/GuestSaveDataDialog.cpp:109-122`: mode 1 as the list.
- `5e58891` `libSceCommonDialog/CommonDialog.hpp:256-257`: result OK 0, user canceled 1.
- The statuses none 0, initialized 1, running 2, finished 3: not relayed for this library; the
  common dialog's, as `libSceMsgDialog/Export.cpp:18-21` and `libSceErrorDialog/Export.cpp:14-17`
  name them, and title D waits for 3 (below).
- **0x80B80001** ("param" here, "not system initialized" in `5e58891`'s common table with the
  parameter error 0x80B8000A): in dispute, never answered (named stops instead). **0x80B80006**
  (invalid state): no source read says which call answers it; never answered.
- The NIDs are the hash of each name (`tools/ps5scan/ps5scan.py` `nid()`), each equal to the NID
  the titles import (`system/libs/nid_names.tsv`): Initialize `s9e3+YpRnzw`, Open `4tPhsP6FpDI`,
  UpdateStatus `KK3Bdg1RWK0`, GetStatus `ERKzksauAJA`, GetResult `yEiJ-qqr6Cg`, Close `fH46Lag88XY`,
  Terminate `YuH2FA7azqQ`, ProgressBarSetValue `hay1CfTmLyA`, ProgressBarInc `V-uEeFKARJU`.

## How the titles call it

Read 2026-12-01 from titles D's and E's `eboot.bin` (each import's GOT slot from its JUMP_SLOT
relocation, the stub that jumps through it, every direct call or jump to the stub; disassembled in
`private/` only, conclusions here, no code kept). Title E: 7 imports, each stub reached from one
thin wrapper (an indirection table of its platform layer); title D: 4 imports, all called from one
function. "Read" = read directly from the code; "inferred" = the meaning of a read value.

**The parameter, the same at both titles' one Open site (read; meanings from the source's order):**

| Offset | What the titles write |
|---|---|
| @0 (u64) | 0x30: the size of the 48-byte common base |
| @0x2c (u32) | the magic: 0xC0D1A109 + the low 32 bits of the parameter's address (as libSceMsgDialog) |
| @0x30 (i32) | 0x98: `size`, 152, the source's size (a u64 store of 0x0000000300000098 with the next field) |
| @0x34 (i32) | `mode`: **3** at both titles |
| @0x38 (i32) | `dispType`: 1 at both titles |
| @0x40 | `animParam`: D a 0x28-byte block, all zero; E 0 |
| @0x48 | `items`: a 0x60-byte block, zeroed, `userId` @0 set (titleId, dirName, dirNameNum 0) |
| @0x58 | `sysMsgParam`: a 0x30-byte block, zeroed; @0 (i32) a type, @8 (u64) a value |
| other | 0 (the whole 0x98 bytes zeroed first) |

Proven: the size 0x98 @0x30 (the source's 152), the 0x98 bytes zeroed, `items` @0x48 with the user
@0, a block @0x58. Inferred: the names of @0x34 and @0x38 (the source's order after `size`), that
@0x58 is `sysMsgParam` (its place in the order, x64 alignment) and @0x40 `animParam`.

| Title | What it does | How read |
|---|---|---|
| D | after `sceSaveDataMount3` answers 0x809F000A: Initialize; Open mode 3, dispType 1, sysMsgParam type 4 (the value @8 0), the user; UpdateStatus in a loop until 3; Terminate; then the mount again | read; Open's and Initialize's results only partly checked |
| D | never GetResult, Close or GetStatus | read |
| E | one Open site: mode 3, dispType 1, sysMsgParam type and value from its caller's object, the user from it; `sceSystemServiceHideSplashScreen` just before | read |
| E | GetResult into a 0x48-byte record it zeroes (dirName and param pointers 0); a negative answer is one outcome; with type 4 or 6 `result` (@4) 0 is a second, else a third | read; meanings inferred |
| E | Close with a 0x24-byte parameter it zeroes | read |
| E | Initialize, GetStatus, UpdateStatus, Terminate: tail calls, the result passed up | read |

**What the titles will meet:** both open mode 3 only (a system message). Since 2026-12-08 the
library takes it (amendment 4, below, "Mode 3"); since 2026-12-09 the launcher draws it (the UI
track's step of the same day) and the library writes its fields on the page. Title F's requests:
`research/libSceSaveDataDialog-spec/mode3-facts.md` section 3 (mode 3) and `modes15-facts.md`
(its list and bar, below, "Modes 1 and 5 as title F builds them").

**Which file is title D** (the review of 2026-12-01 read another one): title D's executable is the
one its runs load, recognized by its import tables: 924 JMPREL entries and 938 symbols, an image
span of about 0xc474000, as title D's own run log prints them; the file read above matches (4
SaveDataDialog imports, one call site each).

### Also read: one more title (not D nor E; 2026-12-01)

A smaller dump in `private/` (304 JMPREL entries, its letter not assigned on this track), read by
the review and checked here: one function, after a save data call answered an error (the mount, an unmount or a prepare call), has two Open sites.
- Mode 3 (after one error code): dispType 1, a zeroed 0x28-byte block @0x40, `items` with the user,
  `dirName` = one 32-byte name the title formats, `dirNameNum` 1; `sysMsgParam` @0x58 type **8**,
  the value @8 from a per-slot record the title keeps; and @0x78 (`optionParam` by the order) set, a block whose @0 is 1.
- Mode **4** (any other error): the same @0x40 block and items, and @0x60 (`errorCodeParam` by the
  order) pointing to a block whose @0 is the error code. Inferred: mode 4 is an error code dialog
  (the only sub-parameter set is the error code's).
Mode 3 is taken since 2026-12-08 (below); mode 4 stops at Open ("an error code dialog ... only 1, 3
and 5 are in a source").

## Ariel's states and values

How the PS5 solves it: the system draws the list or the bar over the title; the title polls the
status and reads the result. What Ariel lacks: the system messages' drawing (mode 3, the UI track) and the other modes'
words, the sub-parameters' layouts, any measurement of a PS5's answers; and today the launcher's
drawing of kind 5 (`DLG_SHOWS_ALL` does not yet include kind 5: a real launcher refuses it, and the
library stops on the refusal, until the UI track draws it).

| State | Initialize | Open | Update / GetStatus | GetResult | Close | Terminate | Bar calls |
|---|---|---|---|---|---|---|---|
| NONE 0 | -> INITIALIZED, 0 | NOT_INITIALIZED | 0 | NOT_INITIALIZED (NULL too) | NOT_RUNNING | NOT_INITIALIZED | NOT_RUNNING |
| INITIALIZED 1 | ALREADY_INITIALIZED | -> RUNNING, 0 | 1 | NOT_FINISHED (NULL: ARG_NULL) | NOT_RUNNING | -> NONE, 0 | NOT_RUNNING |
| RUNNING 2 | ALREADY_INITIALIZED | a stop | 2, or 3 once answered | NOT_FINISHED | abort_seq, -> FINISHED, 0 | abort_seq, -> NONE, 0 | mode 5: 0 |
| FINISHED 3 | ALREADY_INITIALIZED | -> RUNNING, 0 | 3 | the record, 0 | NOT_RUNNING | -> NONE, 0 | NOT_RUNNING |

Each condition follows the error's name in the source (level 3 for the name; the order of checks
is the message dialog's `.native` order, not read for this library).

- **Open** (modes 1, 3 and 5): kind 5 with `user` = the items' `userId`, the mode, `save_count` =
  `dirNameNum` as given (a bar's with a NULL `dirName`: 0), the names copied as given (at most 256;
  a larger count is refused by the launcher, not cut, and the next call stops on the refusal), and
  the fields of amendments 4 and 5 (`ariel_dialog_request_save_fields`, below). `userData` is kept
  for the result.
- **Mode 1, the list.** The launcher answers end OK, `ans_button` 1, `ans_dir` the chosen name
  (empty on an empty list), or end CANCELED (Back). The next call takes it: FINISHED. GetResult then
  writes `mode` (the dialog's, inferred from the field's name), `result` 0 and `buttonId` 1
  (`SaveDataDialog.hpp:23-24`), the 32-byte name into the title's `dirName` buffer when the pointer
  is not NULL, the chosen save's `.param` into its `param` buffer (24A, below), and `userData`
  (Open's, inferred: the only use of the source reading it); after Back `result` 1 (user canceled,
  `CommonDialog.hpp:257`), `buttonId` 0 (**Ariel's**: the page's `ans_button`; no source gives a
  button id for a cancel), the buffer zeroed and `param` untouched. The record's other bytes are left
  as the title gave them.
- **Mode 5, the bar.** No answer (`Export.cpp:95-102`); the library keeps the rate (0 at Open),
  SetValue(0, 0..100) sets it, Inc(0, 0..100) adds and stops at 100 (Ariel's, as DESIGN.md), and the
  whole value goes to the bar block (`ariel_dialog_bar_write`, `bar_req` = the request, no message).
  The title's Close: abort_seq, FINISHED.
- **Close** of a running dialog (either mode): abort_seq, FINISHED; its parameter is not read (no
  source gives its layout; title E passes 0x24 zeroed bytes). **Terminate** of a running dialog:
  abort_seq, NONE.
- No call waits: each takes an answer the launcher already wrote.

### Mode 3, the system message (built 2026-12-08)

`sdk/PROPOSAL-ime-dialog-channel-amendment4.md` (13A, 14A, 15A, 16A, 17A, approved 2026-12-08); the
facts and their ranks: `research/libSceSaveDataDialog-spec/mode3-facts.md` (H: PSTools/ps4_unjail
`SaveDataDialog.h` 952fff7, names and values; S: shadPS4 8317cf4, GPL-2.0, facts restated, rank 6;
T-D, T-E, T-F: the titles' call sites, rank 2).

- **The request** (13A): kind 5, `mode` 3, `user` the items' `userId`, the names as given (as
  mode 1), and the page's fields after `btn_label` (the UI track's, `dialog_page.h`, since
  2026-12-09): `sys_type` (the title's `sysMsgType`), `disp_type` (its `dispType`), `sys_value` (its
  u64 @8), `new_item` (25A); `button_type` 0 (OK) for types 1, 4, 6, 7, 8 and 1 (YES/NO) for types 2
  and 3 (S). Written through `ariel_dialog_request_save_fields` inside `req_seq`'s count (the
  interim of 2026-12-08, the library's own record and its accessor, removed). A launcher that does
  not show kind 5 refuses it (end 3) and the next call stops: "the launcher cannot show this save
  data dialog (end 3, refused; mode 3)".
- **Accepted on mode 3** (16A; on modes 1 and 5 since amendment 5, below): `dispType` 1..3;
  `sysMsgParam` (0x30 bytes, reserved @0x10..0x2f zero); `animParam` with its 0x28 bytes zero (S:
  `userOK` @0 and `userCancel` @4 ON 0 / OFF 1, 32 reserved bytes; no
  effect); `optionParam` (0x24 bytes) with `back` 0 or 1 (no effect, 15A), @4 and @8..0x23 zero; the
  items' `titleId` NULL or the running title's (`ariel_title_id()`, 10 bytes, as `savedata.c:1063`);
  the items' `itemStyle` @0x38 0..2 (no effect), every other byte of @0x1c..0x5f zero.
- **Types:** 1 NODATA, 2 CONFIRM, 3 OVERWRITE (amendment 5, 25A: title F saving over a save), 4
  NOSPACE, 6 FILE_CORRUPTED, 7 FINISHED, 8 NOSPACE_CONTINUABLE (the ones titles D, E, F ask). 5, 10,
  11, 13, 14 stop ("no title read asks it; its buttons only in one emulator"); 0 (INVALID in H), 9,
  12, above 14 and negative stop ("named by no source"). `newItem` accepted as on a bar (25A, 20A),
  carried as `new_item`; `focusPos` 0 only.
- **The answer** (14A, the one constant `SDD_SYS_MSG_RESULT`): end OK with `ans_button` 1 (OK, or
  YES on types 2 and 3) -> `result` 0, `buttonId` 1; 2 on types 2 and 3 (NO) -> `result` 0,
  `buttonId` 2. S's
  recent-SDK reading, rank 6 alone: an open question until title E arbitrates or a PS5 is measured
  (the proposal's 14). Back does nothing on these types (15A): a cancel is a broken launcher.
- **GetResult** (16A): `mode` 3, `result`, `buttonId`, `userData`; `dirName` the first item's name
  when the message carries one, else zeroed; `param` (0x530 bytes) the named save's `<name>.param`
  read whole (`<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>.param`, as
  `savedata.c` keeps it), left as the title gave it when the message names no save.
- **Status:** Initialize 1, Open 2, the answer 3 (taken by UpdateStatus or GetStatus), GetResult,
  Terminate 0; title D's way (UpdateStatus only, never GetResult) works the same. Close while up:
  abort_seq, FINISHED, and GetResult after it is the existing stop.
- **No page** (17A): the existing stop "no launcher draws the save data dialog (<why>)".

### Modes 1 and 5 as title F builds them (built 2026-12-09)

`sdk/PROPOSAL-ime-dialog-channel-amendment5.md` (19A to 25A, approved 2026-12-09); the facts:
`research/libSceSaveDataDialog-spec/modes15-facts.md` (T-F rank 2; H and S as above). The same
checks hold on every mode unless the mode is named.

- **`dispType`** 1..3 on modes 1 and 5 too, carried as `disp_type` (the list's heading, the bar's
  words); 0 or above 3: "dispType N on mode M". The library always sends 1..3, so the launcher's
  `disp_type` 0 interim (a library before amendment 5) is no longer reached from it.
- **The sub-parameters:** `animParam` (all zero) and `optionParam` (back 0 or 1, @4 and @8..0x23
  zero) on every mode; `optionParam.back` 1 (DISABLE) on a list: a stop (S hides Back; no title read
  asks it, F's list passes 0); on a bar or a message it changes nothing. `sysMsgParam` on mode 3
  only, `progBarParam` on mode 5 only (0x30 bytes: `barType` 0, its padding zero, `msg` NULL,
  `sysMsgType` 1 PROGRESS, @0x14..0x2f zero; nothing carried; NULL as before). `userMsgParam`,
  `errorCodeParam`, `wizardParam`: stops on every mode.
- **The items** (H's and S's order, F's writes): `titleId` NULL or the running title's; padding
  @0x1c and @0x2c zero; `newItem` @0x20 (below); `focusPos` @0x28; `focusPosDirName` @0x30;
  `itemStyle` @0x38 0..2, carried as `item_style` (22A); @0x3c..0x5f zero.
- **`newItem`** (20A; 0x38 bytes: `title` @0 NULL, `iconBuf` @8 and `iconSize` @0x10 both set or
  both not, 32 reserved bytes zero): `new_item` 1. On a list only with `dispType` 1 (S draws the row
  on SAVE only); on a bar or a message any `dispType`. The icon is not carried (the launcher draws
  no save icons yet). Its title set, a list of `dispType` 2 or 3, a size without a buffer (or the
  reverse), a reserved byte: stops.
- **`focusPos`** (21A): 0 (LISTHEAD) with `focusPosDirName` NULL; 6 (DIRNAME) on a list with
  `focusPosDirName` a save's name (libSceSaveData's rule) carried as `focus_pos` 6 and `focus_name`;
  6 with a NULL or bad name, 1..5 and others on a list, anything but 0 on a bar or a message, a name
  with `focusPos` 0: stops. The launcher focuses the row of that name, the first row when none.
- **Names:** a bar's `dirNameNum` with a NULL `dirName` is no names (`save_count` 0; S, F's bar for
  a save not yet written); on a list or a message the stop of before. A list's names go as given;
  the launcher shows a row only for a name whose `.param` is whole (23A, `save_list_has`), so F's
  extra first name with no save is not a row.
- **The list's answer** (20A, 24A): a save chosen -> end OK, `ans_button` 1, `ans_dir` its name:
  `result` 0, `buttonId` 1 (A's, Amendment 2; S answers 0, F does not read it), `dirName` the name,
  `param` (when given) its `<name>.param` read whole (the path of "Mode 3"; a name the launcher
  answers must pass libSceSaveData's rule first, else "a broken launcher"; one with no whole
  `.param`: a stop, only a broken launcher shows such a row). The new item row (and the empty list):
  `ans_dir` empty -> `dirName` zeroed, `param` untouched (S). Back as before, `param` untouched.
- **The bar:** SetValue and Inc as before (F's values 0, 1, 50, 50..75, 75, 100); F's end (Close,
  UpdateStatus until not 2, Terminate) and the message it opens next work as any Close and Open.

## The named stops

Each `ariel_stop` names its call and why:

- Open: a second Open while one runs (no source read says whether the console closes it or
  refuses); a parameter size other than 0x98; any mode other than 1, 3 and 5; in every mode:
  `dispType` 0 or above 3, `userMsgParam`, `errorCodeParam` or `wizardParam` set, `sysMsgParam` on
  modes 1 and 5, `progBarParam` on modes 1 and 3, a non-zero `animParam` byte, `optionParam`'s
  `back` above 1, its @4 non-zero (title F sets 1 under a condition of its own: meaning unknown),
  another of its bytes non-zero, another title's `titleId`, `itemStyle` above 2, a non-zero items
  padding or reserved byte, `newItem` with a title, a size without a buffer or the reverse, or a
  reserved byte, `focusPos` other than 0 (a list: 0 or 6), `focusPosDirName` set with `focusPos` 0,
  a non-zero byte in @0x88..0x97, a NULL items pointer, no page or no launcher's header, the page
  still carrying another library's request; on a list: `back` 1, `newItem` with `dispType` 2 or 3,
  `focusPos` 6 with a NULL name or one that breaks libSceSaveData's rule, `dirNameNum` with a NULL
  `dirName`; on a bar: `progBarParam`'s `barType` other than 0, `msg` set, `sysMsgType` other than
  1, a non-zero padding or reserved byte; on mode 3: a NULL `sysMsgParam`, a non-zero byte in its
  reserved @0x10..0x2f, the types above, `dirNameNum` with a NULL `dirName`, a given name that
  breaks libSceSaveData's rule (a NUL within 32 bytes, not empty, ".", "..", no '/', '\' or ':';
  `savedata.c` dir_name_ok), since GetResult reads the first one's `.param`.
- GetResult: a dialog the title closed (no source gives its result); a named save (mode 3's first
  item, a list's choice) with no `.param`, or one not 1328 bytes long.
- Close: a NULL parameter while running.
- The bar calls: on a mode 1 dialog; a target other than 0; a value above 100 (the source refuses
  it; the parameter error's code is in dispute).
- The launcher's answer, seen by whichever call takes it: end 3 (refused); any answer to a mode 5
  dialog, OK with a button other than 1 (on mode 3: other than 1, or 1 and 2 on types 2 and 3), a
  list's name that breaks libSceSaveData's rule, a cancel with a button, a cancel on mode 3, an end
  Ariel does not know ("a broken launcher").

## The test

`system/test_savedata_dialog.c`: the launcher played by `shell/launcher/dialog_host.h` (kinds 1 to 5
shown) on a second mapping of the page, with the launcher's own record test (`save_list.h`
`save_list_has` over `.param` fixtures under a temporary root, as `launcher.c` gives it), raw answers
where a case needs one the rules never write; every case in its own forked child; a stop counts only
at the call under test and with the words it must carry. Checked: the list (the request's fields,
the rows, the choice of the second row, the result record with and without a `dirName` buffer, a
second dialog from finished), Back, the empty list, the bar (SetValue, Inc to 80 and stopping at
100, the bar block's request, the launcher's view, Close through abort_seq, a new bar starting at 0,
Terminate aborting it), the title closing a list, every error code, and the named stops (the other
title's mode 4 among them). Mode 3: each one-button type with OK, CONFIRM with YES and NO on each
`dispType`, title F's OVERWRITE with YES and NO and its CONFIRM, NOSPACE and FINISHED with `newItem`,
the page's fields as the launcher took them; titles D's (UpdateStatus only), E's (types 4 and 6,
`result` @4 read from a zeroed 0x48 record), F's (NODATA; CONFIRM with a name, `param` filled from a
`.param` fixture) and the other title's (type 8, one name) requests replayed byte for byte and
passed by the launcher's real rules (since 2026-12-09 no case uses `DLG_CTL_SAVE_ANY_MODE`); a
launcher not showing kind 5 refusing F's NODATA; Close while up; every stop with its words. Modes 1
and 5 (2026-12-09): title F's list per `dispType` (newItem with and without its icon, focusPos 0 and
6, itemStyle 1, back 0, its extra name with no save not a row), a save chosen (`param` from its
fixture, `user_param` @0x500), the new item row (`dirName` zeroed, `param` a canary untouched), Back,
focus on a name with no save (the first row); title F's bar for a new save (no names, the new item
shown; SetValue 0, 1, 50, 62, 75, 100), a load and a delete, each with F's end and the FINISHED
message after it; each new stop with its words; a save chosen with no `.param` (the launcher's control
`DLG_CTL2_SAVE_NO_FILTER` shows it as a row) and a launcher answering `../ESC`. 1124 checks.
`SAVEDATA_DIALOG_MUTATION` 1..100 each break one rule (47..73 mode 3's; 74..100 amendment 5's; 17
restores the old mode 3 stop, 72 amendment 4's stops of animParam and optionParam on modes 1 and 5;
22 and 33 re-scoped on 2026-12-09: another title's titleId on modes 1 and 5, the list's `param`
fill); every rule and every stop but the NULL ones (items, dirName, sysMsgParam: the library
without them faults, which the test also counts) has its mutant; `make -C system check` requires
each mutant to fail. 73: the name rule dropped, so `../ESC` would read a `.param` above the title's
folder; 97 the same for a name the launcher answers.

## Open

- ~~Mode 3 (D4c)~~ **closed 2026-12-08 for the types 1, 2, 4, 6, 7, 8**, 3 since 2026-12-09
  (amendments 4 and 5; drawn by the launcher since the UI track's step of 2026-12-09). Still open:
  the result of a press for a PS5 title (14A, rank 6 alone; title E arbitrates on the board, the
  proposal's 14), the console's words, `optionParam` @4, the types no title asks.
- Modes 1 and 5 take title F's requests since 2026-12-09 (amendment 5). Every list and bar now
  needs `dispType` 1..3: a title that passes 0 (none read) stops by name.
- Not read: titles A's and C's call sites (modes 1 and 5, the bar calls, IsReadyToDisplay); they
  meet amendment 5's rules (and the launcher's 23A: names with no whole `.param` are not rows), not
  rerun on the board. Mode 4 (title F's error code dialog, 0x7888ba8; the other title's) stays a
  stop. F's list and bar do not set `sysMsgParam` (read statically in the review of the 2026-12-09 commit: only
  mode 3's set-mode, 0x788aa20, stores @0x58; mode3-facts.md section 3 corrected).
- Not on the board yet: title F's save, load and delete (list, confirm, bar, finished), then D's
  NOSPACE and E's (14's arbitration).
- Not measured: every answer above, the order of the checks, Back's `buttonId`, the result after
  Close, what a second Open answers.
