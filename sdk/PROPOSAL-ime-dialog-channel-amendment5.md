# Proposal: how a title's text field reaches the launcher, amendment 5 (2026-12-09)

Split from `sdk/PROPOSAL-ime-dialog-channel.md` (at most 500 lines, `docs/DOC-RULES.md`); its Facts,
options 1 to 10 and Amendment 2 (the save data dialog, kind 5, 6A and 7A) are there; Amendment 3 is
`sdk/PROPOSAL-ime-dialog-channel-amendment3.md`, Amendment 4 (mode 3, options 13 to 18)
`sdk/PROPOSAL-ime-dialog-channel-amendment4.md`.

## Amendment 5: the save data list and bar as titles build them (modes 1 and 5), 2026-12-09

Status: **Approved 2026-12-09 by the author ("Prossiga": the recommended 19A, 20A, 21A, 22A, 23A, 24A, 25A and option 26's stand-in words). UI side built 2026-12-09 (ui, with amendment 4's), review PASS; library side built 2026-12-09 (title-f, the commit "libSceSaveDataDialog: amendments 4 and 5, library side"); the launcher's disp_type 0 interim removed after it (ui, 2026-12-09).** Written by the title F track, which holds the
libSceSaveDataDialog claim. The page's header and the drawing are the UI track's; this amendment
says what the UI track must add (beyond amendment 4) and changes no UI-owned file. Nothing is
implemented before the approval (`CLAUDE.md` rule 4).

### Why

Amendment 4 (16A) accepted title F's sub-parameters on mode 3 only; modes 1 and 5 keep every stop
(`dispType`, `animParam`, `optionParam`, `progBarParam`, `titleId`, `itemStyle`, a result's `param`).
F's save, load and delete each open a list (mode 1) and a bar (mode 5) built by the same
constructor, so F's first save, load or delete stops there. Reading F's requests also showed two
things amendment 4's library refuses on mode 3: type 3 OVERWRITE and a `newItem` pointer.

### Facts

Detail and sources: `research/libSceSaveDataDialog-spec/modes15-facts.md` (2026-12-09);
`research/libSceSaveDataDialog-spec/mode3-facts.md`. **T-F** title F's call sites, read in
`private/` (rank 2); **H** `PSTools/ps4_unjail` `SaveDataDialog.h` (names, values, layouts only,
nothing copied); **S** shadPS4 8317cf4 `savedatadialog_ui.{h,cpp}`, `savedatadialog.cpp` (GPL-2.0:
facts restated, nothing copied; rank 6); **A** AnyPS5 (GPL-2.0; rank 6). No console measured.

- **Layouts** (H and S agree). Items (0x60): `userId` @0, `titleId` @8, `dirName` @0x10,
  `dirNameNum` @0x18, `newItem` @0x20, `focusPos` i32 @0x28, `focusPosDirName` @0x30, `itemStyle`
  i32 @0x38, reserved. NewItem (0x38): `title` @0, `iconBuf` @8, `iconSize` @0x10, 32 reserved.
  ProgressBarParam (0x30): `barType` @0 (PERCENTAGE 0 only), `msg` @8, `sysMsgType` @0x10 (INVALID
  0, PROGRESS 1, RESTORE 2), 28 reserved. FocusPos LISTHEAD 0 .. DATAOLDEST 5, DIRNAME 6.
  ItemStyle 0..2 (S: 0 title/date-size/subtitle, 1 title/subtitle/date-size, 2 title/date-size).
- **F's list** (T-F): `dispType` 1, 2 or 3; `optionParam.back` **0 (ENABLE)** (the bar and the
  messages keep 1); `dirName`/`dirNameNum` the result of its `sceSaveDataDirNameSearch` (up to
  1024 names), sometimes with one more name it formats put first (whether that save exists is not
  read); `newItem` set **only on `dispType` 1** under a flag of its own, `title` NULL, `iconBuf`
  and `iconSize` a PNG of its own package when that file opens, else NULL and 0; `focusPos` 0, or
  6 with `focusPosDirName` the name it last used; `itemStyle` 1; `animParam` zero; `titleId` its
  own; `optionParam` @4 as in amendment 4. A load or delete list is never empty (F does not open it).
- **What F reads back from the list:** `result` (1 = its cancel); the `dirName` buffer's first byte
  (empty = a new save, it picks a slot); for a named save **`param`'s `user_param` @0x500**
  (`savedata_param.h`). Not `buttonId`. Then mode 3: OVERWRITE (3) when saving over a save, CONFIRM
  (2) otherwise; YES proceeds, anything else reopens the list.
- **F's bar:** `dispType` 1, 2, 3; `progBarParam` `barType` 0, `msg` NULL, `sysMsgType` 1; items as
  the list's constructor (`itemStyle` 1, `titleId`, `newItem` when the icon loaded) with the slot's
  save name, or **`dirName` NULL and `dirNameNum` 1** for a save not yet written; `back` 1.
  SetValue (target 0) 0, 1, 50, 50..75, 75, 100 on a save; 0 or 1 then 100 on a load; none on a
  delete. Its end: Close, UpdateStatus until not 2, Terminate (no GetResult). An error message
  opened while a bar runs is preceded by that same Close and Terminate.
- **Imports:** F imports ProgressBarSetValue, not Inc nor GetStatus.
- **S's list** (rank 6, alone): rows only for names whose save exists; the new item row first,
  only on SAVE; `itemStyle` picks the row's lines; initial focus per `focusPos`; a choice answers
  `result` 0, `buttonId` 0 (A: 1), `dirName` and `param` of the save; the new item `dirName` empty,
  `param` untouched; Back (hidden when `back` is DISABLE) `result` 1, `buttonId` 0. S's bar shows
  the first existing save, else the new item; `dirNameNum` 1 with `dirName` NULL is no names; words
  from `msg`, else PROGRESS per `dispType`. `animParam` read nowhere.
- **Today's library and launcher:** modes 1 and 5 stop on every field above but `userId`,
  `dirName`, `dirNameNum`; GetResult stops on a list's `param` pointer. The launcher's list has no
  `dispType` heading, no new item row, no initial focus but the first row, one row style (title and
  date), every non-empty name a row (a missing `.param` = a row with no details); the bar's words
  are "saving" whatever the operation (`shell/launcher/save_draw.h`).

### Options

**19. The sub-parameters on modes 1 and 5** (each accepted with its meaning and source, or a stop)

| Field | Proposed | Source / reason |
|---|---|---|
| `dispType` 1..3 | accepted on modes 1 and 5, carried as amendment 4's `disp_type`; 0 or > 3 stop | H, S; T-F |
| `animParam` all zero | accepted, no effect (amendment 4's rule; a non-zero byte stop) | S (read nowhere); T-F |
| `optionParam.back` | list: 0 accepted (today's Back); **1 on a list: stop** (S hides Back; no title read asks it). Bar: 0 or 1, no effect (no button on a bar) | H, S; T-F list 0, bar 1 |
| `optionParam` @4, other bytes | stop, as amendment 4 | reserved in H and S |
| `titleId` | the running title's: accepted; another's: stop | amendment 4's rule |
| `itemStyle` 0..2 | accepted on the list, carried (22); on the bar no effect; > 2 stop | H, S; T-F 1 |
| `newItem` | 20 | |
| `focusPos`, `focusPosDirName` | 21 | |
| items' other bytes | zero, else stop (`focusPos` on the bar and on mode 3: 0 only) | as today |
| `progBarParam` (mode 5) | `barType` 0, `msg` NULL, `sysMsgType` 1 (PROGRESS), reserved zero: accepted, nothing carried (the words follow `disp_type`); `msg` set, `sysMsgType` 0 or 2, a reserved byte: stop | H, S; T-F |
| `progBarParam` on mode 1 or 3; `userMsgParam`, `errorCodeParam`, `wizardParam` | stop | no title read sets them there |
| `dirNameNum` with `dirName` NULL | **mode 5: no names** (`save_count` 0), as S; modes 1, 3: the stop of today | S; T-F (a save not yet written) |

- **19A.** As the table, modes 1 and 5. **19B** (accept the fields silently): a value with no
  source (`docs/SESSION-CONTROL.md` G3); not offered further.

**20. `newItem`, the "new saved data" row**

- **20A. A flag on the page, the row drawn by the launcher, no icon.** `new_item` (u32, 0 or 1)
  appended; accepted with `title` NULL and its 32 reserved bytes zero, on a list only with
  `dispType` 1 (F's list; S draws the row on SAVE only), on a bar or a message with any `dispType`
  (F's common fill sets it whenever its icon loaded; the launcher uses it only with `disp_type` 1); `iconBuf`/`iconSize` accepted (both set, or NULL and 0) and not carried: the
  launcher draws no save icon today, for any row (`save_draw.h`), so the title's icon waits for
  the step that draws the saves' icons. The row is the list's first (S); chosen, it answers end
  OK, `ans_button` 1, `ans_dir` empty. `title` set, `newItem` on a list of `dispType` 2 or 3, `iconBuf` with
  `iconSize` 0 (or the reverse), a reserved byte: stop. On mode 3: accepted the same way (a message
  draws no rows; the flag lets the UI show the new save as S does).
- **20B. 20A and the icon:** the PNG copied into a page block (a new bound of Ariel's own: no
  source gives a size; F's file size not read) and decoded by the launcher. More page and a PNG
  decoder in the launcher for one row, before the saves' own icons are drawn.
- **20C. Stop on `newItem`:** F cannot create a save (the row is its only way to a new slot).

**21. The initial focus**

- **21A. `focusPos` 0 (LISTHEAD) and 6 (DIRNAME) carried**, the others stop (no title read): two
  fields appended, `focus_pos` (u32) and `focus_name` (32 bytes, `focusPosDirName`'s name, which
  must follow libSceSaveData's name rule, else stop). The launcher focuses the first row on 0 (the
  new item row when there is one) and on 6 the row of that name, the first row when none matches
  (S). 6 with a NULL name: stop.
- **21B. All seven values** carried with S's rules (LISTTAIL, DATAHEAD..DATAOLDEST): rules no
  title read needs, from one emulator (S's DATAOLDEST does not work as named).

**22. `itemStyle`, the row's lines**

- **22A. Carried (`item_style`, u32) and drawn**: style 0 title, date and size, subtitle; 1 title,
  subtitle, date and size; 2 title, date and size (S's reading of H's names; the console's layout
  unknown). The size: the save's folder, as the UI track measures it (S: the folder's total).
- **22B. Accepted, no effect** (today's row, title and date, for every style): no page change; F's
  style 1 asks for a subtitle and a size the row does not show.

**23. Names with no save on disk**

- **23A. Not rows** (S, the only source): the launcher shows a name only when its `.param` is
  whole (save_list's `has`), the new item row aside; the focus by name looks among the shown rows.
  F's extra first name, if it has no save, is not shown.
- **23B. Rows as today** (a row with no details): a row the player can choose for a load that
  would fail; no source.

**24. GetResult on the list**

- **24A.** `result`, `buttonId` and `dirName` as today (OK 0 and 1; Back 1 and 0, `dirName`
  zeroed); **`param` filled from the chosen save's `<name>.param`**, read whole as amendment 4's
  16A does on mode 3 (`<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>.param`); the
  new item or Back: `param` left as the title gave it (S); a chosen name with no whole `.param`: a
  stop (23A shows no such row, so only a broken launcher reaches it). `buttonId` on a choice stays
  1 (A's, approved in Amendment 2; S answers 0; F does not read it: the disagreement recorded).
- **24B.** Leave `param` untouched: F reads `user_param` @0x500 of it, so it would load slot 0 or
  garbage (no source).

**25. Mode 3, what F also asks** (amendment 4's library)

- **25A.** Type **3 OVERWRITE** accepted with YES/NO (`button_type` 1; S), answered as CONFIRM
  (14A); `newItem` accepted on mode 3 as 20A. The launcher's mode 3 rules accept `sys_type` 3.
- **25B.** Keep both stops: F's save over an existing save, and every F message but NODATA,
  FILE_CORRUPTED, when its icon loads, stop.

**26. The words** (the UI track's; neutral stand-ins, Ariel's own, not S's, not the console's)

| Where | dispType 1 (save) | 2 (load) | 3 (delete) |
|---|---|---|---|
| list heading | Choose where to save. | Choose saved data to load. | Choose saved data to delete. |
| new item row | New saved data | - | - |
| bar | Saving. Do not turn off the console. | Loading. | Deleting. |
| mode 3 type 3 | Overwrite this saved data? | - | - |

### Concretely (19A, 20A, 21A, 22A, 23A, 24A, 25A)

- **The page** (UI track): after amendment 4's `sys_type` @27032, `disp_type` @27036, `sys_value`
  @27040: `new_item` u32 @27048, `focus_pos` u32 @27052, `item_style` u32 @27056, `focus_name`
  char[32] @27060; the fields end at 27092, the struct 27096 with the u64's alignment (the UI
  track's asserts decide). Written by the save request inside `req_seq`'s count on every kind 5
  request (modes 1, 3, 5; `disp_type` now on all three); cleared by every other request.
- **The library** (title track): 19A's checks; the request with `disp_type`, `new_item`,
  `focus_pos`, `focus_name`, `item_style`; the bar's `save_count` 0 for `dirNameNum` with a NULL
  `dirName`; SetValue as today (F's values are 0..100); GetResult per 24A; mode 3 per 25A.
- **The launcher's rules** (`dialog_host.h`): kind 5 mode 1 accepts `disp_type` 1..3, `new_item`
  0 or 1 (1 only with `disp_type` 1), `focus_pos` 0 or 6, `item_style` 0..2; refuses the rest
  (end 3). Rows: the new item row first, then the names with a whole `.param` (23A); the initial
  focus per 21A; the new item row's answer end OK, `ans_button` 1, `ans_dir` empty; Back as today.
  Mode 5 accepts `disp_type` 1..3, `new_item` 0 or 1; its panel the first shown save, else the new
  item when `disp_type` is 1. Mode 3 adds `sys_type` 3 with `button_type` 1, and `new_item`.
- **No interim:** today's launcher accepts modes 1 and 5 and would draw F's list without its new
  item row or focus; so the library's step lands **after** the UI's (it needs the fields), and until
  then modes 1 and 5 keep today's stops. Mode 3's two additions (25A) land with it.

### Tests and controls (planned, library side)

`system/test_savedata_dialog.c`, the launcher played by `dialog_host.h` on a second mapping:
- F's list replayed byte for byte for each `dispType` (1 with `newItem` and its icon fields set, 1
  with `iconBuf` NULL, 2 and 3 without; `focusPos` 0 and 6 with a name; `itemStyle` 1; `back` 0):
  the page's fields; a save chosen -> `result` 0, `buttonId` 1, `dirName`, `param` filled from a
  `.param` fixture whose `user_param` the test checks @0x500; the new item chosen -> `dirName`
  zeroed, `param` untouched (a canary); Back -> 1, 0; a launcher control showing names with no
  `.param` (23A's rule seen by the test).
- F's bar replayed (`progBarParam` as F's, `dirName` NULL with `dirNameNum` 1 -> `save_count` 0;
  and with one name); SetValue 0, 1, 50, 62, 75, 100 on the bar block; F's end (Close, UpdateStatus
  answering 3, Terminate) and a mode 3 message opened right after that end, as F's show routine does.
- Mode 3: OVERWRITE with YES and NO; CONFIRM, NOSPACE and FINISHED with `newItem` set.
- Each new stop with its words: `dispType` 0 and 4 on modes 1 and 5; `back` 1 on a list;
  `newItem` with a title, on a list of `dispType` 2, with `iconSize` 0 and `iconBuf` set, a reserved byte;
  `focusPos` 1..5, 6 with a NULL name or a bad name; `itemStyle` 3; `progBarParam` `msg` set,
  `sysMsgType` 0 and 2, `barType` 1, a reserved byte; `progBarParam` on a list; `dirNameNum` 1 with
  `dirName` NULL on a list; a list's chosen name with no `.param`.
- `SAVEDATA_DIALOG_MUTATION` from 74, one per new rule (the `param` fill, the new item's empty
  `dirName`, the bar's `save_count` 0 among them), each required to fail by `make -C system check`.
- **Launcher** (UI track): the rules above with controls in its own test; the drawing previewed to
  the author before its commit. **Board** (after both land on `main`): title F's save, load and
  delete each once (list, confirm, bar, finished), the kernel log read after each.

### Who builds what

- **The UI track, beyond amendment 4's list** (both lists can go to one UI session):
  1. `struct ariel_dialog_page` (`system/libs/dialog_page.h`): `new_item`, `focus_pos`,
     `item_style`, `focus_name[32]` appended after amendment 4's `sys_value` (offsets above, the
     asserts, the size checks, the doc comment); the kind 5 request helper writing them and
     `disp_type` on modes 1, 3 and 5; every other request helper clearing them.
  2. `shell/launcher/dialog_host.h`: kind 5 mode 1's new rules (`disp_type`, `new_item`,
     `focus_pos`/`focus_name`, `item_style`), the new item row first and its answer (`ans_dir`
     empty), rows only for names with a whole `.param` (23A, with `save_list.h`'s `has`), the
     initial focus; mode 5's `disp_type` and `new_item`; mode 3's `sys_type` 3 (YES/NO) and
     `new_item`.
  3. `shell/launcher/save_draw.h`: the list's heading per `disp_type`, the new item row (no icon),
     the rows per `item_style` (subtitle, date and size), the bar's words per `disp_type`, the bar's
     panel falling back to the new item, mode 3 type 3's words; previews to the author.
  4. `shell/launcher/save_list.h`: the save's size for 22A (the folder's total, the UI track's
     measure), if 22A is chosen.
  5. Tests with controls for each rule; one step, landed on `main` after its review.
- **The title F track** (its claim): 19A's checks, the request through the UI's helper, 24A's
  `param`, 25A on mode 3, the spec, the test and its mutants; landed after the UI step and its own
  review. Titles A and C (modes 1 and 5, not read) take the change from `main`.

### To decide

19. The sub-parameters on modes 1 and 5: **19A** recommended (`back` 1 on a list a stop).
20. The new saved data row: **20A** recommended (a flag, no icon until saves' icons are drawn).
21. The initial focus: **21A** recommended (0 and 6, the others stop).
22. The row's lines: **22A** recommended (carried and drawn; the size the UI track's).
23. Names with no save: **23A** recommended (not rows, S).
24. The list's `param`: **24A** recommended (filled from the chosen `.param`).
25. Mode 3: **25A** recommended (OVERWRITE with YES/NO, `newItem` accepted).
26. The words: the table above as stand-ins, the final words the UI track's.
- Out of scope: mode 4 (F's error code dialog, 0x7888ba8) stays a stop; a separate request.
