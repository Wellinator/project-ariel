# Proposal: how a title's text field reaches the launcher, amendment 4 (2026-12-08)

Split from `sdk/PROPOSAL-ime-dialog-channel.md` (at most 500 lines, `docs/DOC-RULES.md`); its Facts,
options 1 to 10 and Amendment 2 (the save data dialog, kind 5, 6A and 7A) are there; Amendment 3
(options 11 and 12) is `sdk/PROPOSAL-ime-dialog-channel-amendment3.md`.

## Amendment 4: the save data dialog's system messages (mode 3), 2026-12-08

Status: **Approved 2026-12-08 by the author ("Prossiga": the recommended 13A, 14A, 15A, 16A, 17A and the table of 18 as stand-in words). Library side built 2026-12-08 (title-f, the commit "libSceSaveDataDialog: mode 3, the system message, library side"; the interim: the request without the three fields, refused by today's launcher); UI side built 2026-12-09 (ui, with amendment 5's: the page's fields, dialog_host.h's mode 3, save_draw.h's words), review PASS; the library writes the fields since 2026-12-09 (title-f, with amendment 5's library side; the interim record removed).** Written by the title F track, which holds the
libSceSaveDataDialog claim. The page's header and the drawing are the UI track's (section 4 of the
proposal); this amendment says what the UI track must add and changes no UI-owned file. Nothing is
implemented before the approval (`CLAUDE.md` rule 4).

### Why

Titles D, E and F stop at `sceSaveDataDialogOpen` mode 3 (a system message): D after a mount
answered NO_SPACE_FS, E at its one Open site, F at its first boot (run seventeenth: `Mount3` RDONLY
answered NOT_FOUND 0x809F0008, then mode 3, type 1 NODATA). Amendment 2 left mode 3 stopped (D4c:
"its types and their words are in no source read"). Two sources now name the types and their
buttons; the titles' own call sites say which types they use and what they read back.

### Facts

Detail and sources: `research/libSceSaveDataDialog-spec/mode3-facts.md` (2026-12-08) and
`research/libSceSaveDataDialog-spec.md` ("How the titles call it"). Ranks are those of
`docs/PS5-ALIGNMENT.md`, "When the sources disagree". Sources: **T-D, T-E, T-F** the titles' own
call sites, read in `private/` (rank 2); **H** `PSTools/ps4_unjail` `SaveDataDialog.h` (952fff7, a
reverse-engineered PS4 header, no licence: names and values only, nothing copied); **S** shadPS4
8317cf4 `src/core/libraries/save_data/dialog/savedatadialog_ui.{h,cpp}` (GPL-2.0: facts restated,
nothing copied; rank 6); **A** AnyPS5 1891347 `libSceSaveDataDialog.native/Export.cpp` (GPL-2.0;
rank 6). H and S are not claimed independent (whether S read H is not known). No console was
measured; no Sony material was used.

- **The parameter.** `sysMsgParam` (@0x58 of the 0x98-byte parameter) points to a 0x30-byte block:
  `sysMsgType` i32 @0, `value` u64 @8, 32 reserved bytes (H and S agree; T-D, T-E, T-F allocate
  0x30 bytes and write @0 and @8 only).
- **Types, buttons, `value`** (names and values: H and S agree; buttons and `value`: S alone, rank 6;
  use: rank 2):

| Type | Name | Buttons (S) | `value` @8 (S) | Asked by |
|---|---|---|---|---|
| 1 | NODATA | one OK | not read | F (load, after NOT_FOUND), dispType 2 |
| 2 | CONFIRM | YES, NO | not read | F (after a choice in its list), dispType 1, 2 or 3 |
| 4 | NOSPACE | one OK | blocks needed | D (dispType 1, value 0); E (its caller's type, read in GetResult); F (dispType 1, value 0) |
| 6 | FILE_CORRUPTED | one OK | not read | E (read in GetResult); F (after a failed rename), dispType 1 |
| 7 | FINISHED | one OK | not read | F (end of a save, load, delete), dispType 1, 2, 3 |
| 8 | NOSPACE_CONTINUABLE | one OK | blocks needed | F (same site as 4, by a flag); one more title (value from its own record) |
| 3, 5, 10, 11, 13, 14 | OVERWRITE, PROGRESS, CORRUPTED_AND_DELETED / _CREATED / _RESTORE, TOTAL_SIZE_EXCEEDED | various | - | no title read |

  0 is INVALID (H); 9 and 12 are named by neither source.
- **Other enums** (H and S agree): `dispType` SAVE 1, LOAD 2, DELETE 3 (H: INVALID 0); button type
  OK 0, YESNO 1, NONE 2, OKCANCEL 3; button id INVALID 0, OK 1, YES 1, NO 2; `optionParam.back`
  ENABLE 0, DISABLE 1; item style 0..2. Common result OK 0, USER_CANCELED 1 (Amendment 2, Facts).
- **The result of a press** (S alone, rank 6, keyed on the title's PS4 SDK version): one-button
  types (1, 4, 6, 7, 8): OK answers `result` 0, `buttonId` 1 for SDK >= 4.50, `result` 1
  (USER_CANCELED), `buttonId` 0 below. CONFIRM: YES `result` 0, `buttonId` 1; NO `result` 0,
  `buttonId` 2 for >= 4.50, `result` 1, `buttonId` 0 below. What a PS5 title gets: no source.
- **Back** (S): taken only where a Cancel is shown (types 10, 11, 13 with `back` ENABLE); on the
  types above it does nothing. A has mode 3 finish at Open with `result` 0, `buttonId` 1 and nothing
  shown (its stub, not the console).
- **The words** the console shows: in no source. S's sentences are its own (not a source, GPL).
- **The status sequence** (the common dialog's, as kind 5 today): Initialize -> 1, Open -> 2, the
  answer -> 3, GetResult, Terminate -> 0. T-F polls UpdateStatus every 1 ms until 3; T-D loops on
  UpdateStatus until 3 and never calls GetResult.
- **What the titles read back** (rank 2): F reads `buttonId` @8 and `result` @4 only after CONFIRM
  (button 1 and result 0 proceed; anything else reopens its list); after 1, 4, 6, 7, 8 it checks
  GetResult's return for < 0 only. D reads nothing. E, for types 4 and 6, branches on `result` 0
  against any other value (the meaning of each branch inferred, not traced).
- **Title F's sub-parameters** (T-F, one constructor for every dialog of its save system):
  `dispType` 1..3; `animParam` -> a 0x28-byte block, all zero; `items` -> 0x60 bytes: `userId`,
  `titleId` -> the title's own id string, `dirName` NULL for types 1, 6 and 14 (a mask 0x4042 in
  its code) else one name it formats, `dirNameNum` 0 or 1, `focusPosDirName` 0, `itemStyle` 1
  (@0x38, H's order); `optionParam` -> 0x24 bytes, `back` @0 = 1 (DISABLE), @4 = 1 when a value of
  the title's own lies in 100..108 (@4 is reserved in H and S: meaning unknown); the GetResult
  record with `dirName` and `param` (a 0x530-byte buffer, the size of `struct sd_param`,
  `system/libs/savedata_param.h`) pointers set. Title D: a zeroed 0x28-byte block @0x40. The other
  title: `optionParam` with @0 = 1, `dirName` one name.
- **Today's library** (`system/libs/savedata_dialog.c`, `sceSaveDataDialogOpen`): mode 3 is a named
  stop; so are `dispType` != 0, any sub-parameter pointer set, items' `titleId` set or a non-zero
  byte in items @0x1c..0x5f, GetResult's `param` set. No page (no launcher, a headless run): the
  stop "no launcher draws the save data dialog" (the message, error and text dialogs the same).
  The launcher refuses (end 3) a kind 5 mode other than 1 and 5 (`shell/launcher/dialog_host.h`),
  and the library stops on a refusal.

### Options

**13. Where mode 3 goes on the page**

- **13A. Kind 5, mode 3, three fields appended** (the PS5's one save data dialog with a mode, as
  kind 5 already carries modes 1 and 5): `sys_type` (u32), `disp_type` (u32), `sys_value` (u64),
  the runtime's, written inside `req_seq`'s count, cleared by every other request; appended after
  `btn_label`, so no earlier offset moves (27032 -> 27048, the u64 at 27040, 8-aligned). The buttons
  go in the existing common `button_type` with the same meaning it has for kind 3 (0 OK, 1 YES/NO:
  the message dialog's values equal H's and S's save dialog button types); the library chooses them
  from the type (the logic is the title track's), the launcher draws them. The items' names go in
  the existing save block as for mode 1 (`save_count`, `save_names`).
- **13B. A kind of its own** (6, "save system message"), the same fields: a second kind for one
  library's one dialog, no source saying the PS5 has two.
- **13C. Kind 3 (the message dialog) with a text the library composes**: the library would write
  words, which are the UI track's and in no source; and it mixes two libraries' dialogs.

**14. The result of a press** (the only source is S, rank 6)

- **14A. S's recent-SDK reading:** OK -> `result` 0, `buttonId` 1; YES -> 0, 1; NO -> 0, 2. Every
  PS5 SDK postdates PS4 SDK 4.50 (inferred), so if the PS5 kept one of S's two behaviours, the
  recent one is the plausible one. One constant in the library, a test and a control pinned on it.
- **14B. S's old-SDK reading:** OK on a one-button type -> `result` 1, `buttonId` 0; NO -> 1, 0.
- How to settle it: (1) **on a PS5** (rank 1, no console in the project; a measurement must pass
  the project's legal limits first, `README.md`, "What Ariel is not"): a program opening mode 3 types 1 and 2, printing `result` and
  `buttonId` after OK, YES and NO. (2) **On the board, the title arbitrates**
  (`docs/PS5-ALIGNMENT.md`): F does not depend on it (a one-button type is checked for < 0 only;
  CONFIRM's NO reopens its list under both); D never reads it; **E does**, for types 4 and 6
  (`result` 0 against other). A run of E reaching a NOSPACE or FILE_CORRUPTED message under 14A,
  recorded with what E does next (retries, continues, traps, loops), and if it misbehaves the same
  run under 14B; recorded in `research/libSceSaveDataDialog-spec.md` as the open question it is.

**15. Back on these types**

- **15A. Back does nothing** on types 1, 2, 4, 6, 7, 8, whatever `back` says: S, the only source on
  this library (rank 6), takes Back only where a Cancel is shown, and none of these shows one. So
  `optionParam.back` (ENABLE or DISABLE) changes nothing for them; it is accepted, not ignored.
- **15B. Amendment 2's 10A by analogy**: Back answers OK on one OK and NO on YES/NO (AnyPS5's
  message dialog, another library), with `back` DISABLE turning it off.

**16. Title F's sub-parameters** (each: accepted with its meaning and source, or a stop)

| Field | Proposed | Source / reason |
|---|---|---|
| `dispType` 1, 2, 3 | accepted on mode 3, carried as `disp_type` (the words of 2 and 7 depend on it) | H, S names; T-F passes the operation it was doing |
| `dispType` 0 or > 3 on mode 3 | stop | 0 is H's INVALID; > 3 named by none |
| `sysMsgParam` | read (type, value); a non-zero reserved byte @0x10..0x2f: stop | H, S layout; T-D, T-E, T-F write @0 and @8 only |
| `animParam` all 0x28 bytes zero | accepted, no effect (no animation requested; the drawing is the launcher's) | the name (H, S); the layout in S (`savedatadialog_ui.h:35-38, 109-113`, facts only): `userOK` u32 @0, `userCancel` u32 @4, ON 0 / OFF 1, 32 reserved bytes, so zero is both animations on; T-D, T-F zero it. Any non-zero byte (an animation OFF or a reserved byte): stop, no title read sets one (note of 2026-12-08, after the approval) |
| `optionParam.back` 0 or 1 | accepted; no effect on these types (15A) | H, S values |
| `optionParam` @4 non-zero, or any other non-zero byte of its 0x24 | **stop** | reserved in H and S; F's condition (a value in 100..108) not traced to the NODATA path |
| items' `titleId` = the running title's id | accepted (the title's own saves) | the name; compared as `savedata.c:1063` does for delete (`ariel_title_id()`, 10 bytes) |
| items' `titleId` another title's | stop | another title's saves: not implemented |
| items' `itemStyle` 0..2 | accepted, no effect on mode 3 (it styles a list's rows; mode 3 draws no list) | H, S values; > 2 stop |
| items' other bytes @0x1c..0x5f but `itemStyle` | zero required, else stop (`focusPosDirName` 0 at F) | as today |
| GetResult `dirName` buffer | the first item's name when the message carries one, else zeroed | S fills it from the first item (rank 6); zeroed as the list's empty answer today |
| GetResult `param` buffer (0x530) | the named save's `<name>.param`, read whole (`savedata_param.h`); no name: left as the title gave it; a name with no `.param`: stop | 7A's record; F reads neither after a one-button type |

- **16A.** As the table. **The minimum for F's NODATA path** (the run-seventeenth stop): mode 3,
  `dispType` 2, type 1, value 0, reserved zero; `animParam` zero; `titleId` the title's own,
  `itemStyle` 1, no name; `optionParam` `back` 1 with @4 zero (if F sets @4 = 1 on this path, the
  run stops there with the field's name, and that is the next question); GetResult `dirName`
  zeroed, `param` untouched. These acceptances hold for mode 3 only; modes 1 and 5 keep today's
  stops until a title's request there is read (F's constructor sets the same fields for its list
  and bar: likely the next stop, a separate request).
- **16B.** Accept the zeroed or reserved fields silently whatever their content: a value accepted
  with no source (`docs/SESSION-CONTROL.md` G3). Not offered further.

**17. Headless runs** (no launcher, no page)

- **17A. As kind 5 today:** Open stops, "no launcher draws the save data dialog (<why>)". A run with
  the launcher but no monitor has the page and gets its answer as with one (the launcher's rules
  run without a screen); that the player cannot see it is the run's choice, not the library's.
- **17B. Finish at Open with OK, unseen** (A's stub): the player never sees "no saved data" or "not
  enough space", and CONFIRM would proceed without the player (G3). Not recommended.

### Concretely (13A, 14A, 15A, 16A, 17A)

| Kind | Library, mode | Request (runtime) | While up | Answer (launcher) |
|---|---|---|---|---|
| 5 save data | SaveDataDialog, mode 3, types 1, 4, 6, 7, 8 | `user`, `mode` 3, `button_type` 0 (OK), `sys_type`, `disp_type`, `sys_value`, the names as given | nothing | `end` OK, `ans_button` 1; Back: nothing |
| 5 save data | SaveDataDialog, mode 3, type 2 | the same, `button_type` 1 (YES/NO) | nothing | `end` OK, `ans_button` 1 (YES) or 2 (NO), the first focused as the message dialog's type 1 (no source gives the focus); Back: nothing |

- **The library** (title track): the checks of 16A, then the request; the next UpdateStatus or
  GetStatus takes the answer: FINISHED. GetResult: `mode` 3, `result` 0, `buttonId` =
  `ans_button` (14A), `dirName` and `param` per 16A, `userData`. Close while up: `abort_seq`,
  FINISHED, and GetResult after it stays the existing stop. A type other than 1, 2, 4, 6, 7, 8: a
  stop naming it ("system message type N: no title read asks it; its buttons only in one emulator"
  for the named ones, "named by no source" for the rest). The launcher's refusal (end 3): the
  existing stop "the launcher cannot show this save data dialog (end 3, refused; mode 3)"; an
  `ans_button` other than 1, or 2 for type 2, or an end CANCELED on mode 3: "a broken launcher".
- **The launcher's rules** (UI track, `dialog_host.h`): accept kind 5 mode 3 when `sys_type` is 1,
  2, 4, 6, 7 or 8, `disp_type` 1..3 and `button_type` 0, or 1 with type 2; refuse (end 3) anything
  else. No rows; the first name, if any, may be shown above the message with its `.param` title
  (S does so, rank 6; the UI track's choice, 7A's reading); `sys_value` is carried, not drawn in
  this amendment (D and F pass 0; S's size conversion uses a block size this amendment does not
  source).
- **The words** are the UI track's (DESIGN.md, `PRODUCT.md`): the console's are unknown. The contract
  is the meaning; neutral stand-ins, Ariel's own (not S's, not the console's):

| Type | dispType 1 (save) | 2 (load) | 3 (delete) |
|---|---|---|---|
| 1 NODATA | There is no saved data. | (same) | (same) |
| 2 CONFIRM | Save this data? | Load this data? | Delete this data? |
| 4, 8 NOSPACE, NOSPACE_CONTINUABLE | Not enough free space to save. | (same) | (same) |
| 6 FILE_CORRUPTED | The saved data is corrupted. | (same) | (same) |
| 7 FINISHED | Saved. | Loaded. | Deleted. |

- **Until the launcher draws mode 3**, it refuses it and the library stops on the refusal, as kind
  5 did before its drawing landed: the library's step can land first without a false success.

### Tests and controls (planned)

- **Library** (`system/test_savedata_dialog.c`, the launcher played by `dialog_host.h` on a second
  mapping, raw answers where a case needs one): the request's fields per type (`sys_type`,
  `disp_type`, `sys_value`, `button_type`, the names); OK on each one-button type -> 0, 1; YES ->
  0, 1; NO -> 0, 2; the status sequence 1, 2, 3, 0 (and D's way: UpdateStatus only, no GetResult);
  F's NODATA parameter replayed byte for byte as T-F builds it, D's and E's and the other title's
  requests; GetResult's `dirName` (with and without a name) and `param` (filled from a `.param`
  fixture, untouched with no name, the stop with a missing `.param`); each named stop with its
  words: types 0, 3, 5, 9..14, 15; `dispType` 0 and 4; a non-zero reserved byte of `sysMsgParam`,
  of `animParam`, `optionParam` @4 and its other bytes, `back` 2, another title's `titleId`,
  `itemStyle` 3, a non-zero items byte beside `itemStyle`; the refusal; a broken answer; no page
  (17A). New `SAVEDATA_DIALOG_MUTATION` values from 47, one per new rule (14A's constant among
  them: a mutant answering 1, 0 must fail), each required to fail by `make -C system check`.
- **Launcher** (UI track): `dialog_host.h`'s rules for mode 3 (accept and refuse, `ans_button` per
  button type, Back ignored) with controls in its own test; the drawing previewed to the author
  before its commit.
- **Board** (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions"; after both land on `main`): title F's first
  boot past the NODATA message (what it does next: new game, or a save that creates the folder,
  `research/libSceSaveDataDialog-spec/mode3-facts.md` section 4), then D's NOSPACE, then E's
  (14's arbitration); one run at a time, the kernel log read after each.

### Who builds what

- **The UI track:** `sys_type`, `disp_type`, `sys_value` appended to `struct ariel_dialog_page` in
  `system/libs/dialog_page.h` (size 27048, the offset asserts, the size checks, the doc comment),
  a request helper for kind 5 mode 3 (or the existing save helper with these fields) writing
  `button_type` and the three fields inside `req_seq`'s count, every other request helper
  (`ariel_dialog_request`, `_msg_labels_`, `_save`) clearing the three fields, mode 3 in
  `dialog_host.h`'s rules (and kind 5's refusal comment), the drawing in `save_draw.h` with the
  words, tests with controls; one step, landed on `main` after its review.
- **The title F track** (its claim on libSceSaveDataDialog): 16A's checks, the request through
  the UI track's helper, 14A's answers, GetResult's fill, the spec, the test and its mutants;
  landed after its review. If the UI step has not landed, the library's step waits for the header
  (it does not edit `dialog_page.h`).
- Titles D and E take the change from `main`; no title-specific path.

### To decide

13. Where mode 3 goes: **13A** recommended (kind 5, three fields appended, the buttons in
    `button_type`).
14. The result of a press for PS5 titles: **14A** recommended (OK and YES `result` 0 `buttonId` 1,
    NO 0 and 2; rank 6 alone, an open question until E arbitrates or a PS5 is measured).
15. Back on these types: **15A** recommended (nothing; S, the only source on this library).
16. Title F's sub-parameters: **16A** recommended, mode 3 only (`optionParam` @4 stays a stop).
17. Headless runs: **17A** recommended (the stop, as kind 5 today).
18. The neutral words: the table above as stand-ins, the final words the UI track's.
