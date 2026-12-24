# Proposal: how a title's text field reaches the launcher (2026-11-24)

Status: **approved 2026-11-24** (the author: "Prossiga"): 1A, 2A, 3A and 4 as recommended. Keyboard step K3
(`TODO/part1-phase7-ui-design-a.md`); K1 (the rules, `shell/launcher/osk.h`) and K2 (the drawing,
`shell/launcher/osk_draw.h`) are done.

## Why

libSceImeDialog lets a title ask the system for a line of text: the title hands over a buffer and
its size, the system shows its keyboard over the title, and the title polls until it ends, then
reads the result. In Ariel the library runs inside the title's process (`ariel-run`), but the
keyboard is drawn and driven by the launcher, a separate process. There is no channel today that
carries a request from the title to the launcher and an answer back. By `CLAUDE.md` rule 10 the
library's logic is the title track's and the drawing and input are the UI track's; the channel
between them must be agreed first.

## Facts

What exists between a running title and the launcher (all read 2026-11-24):

- **The status page** (`system/libs/frame_ring.h:90-103`): a memfd the launcher makes
  (`shell/launcher/launcher.c:775-788`), inherited by the title as `ARIEL_PERF_FD`
  (`shell/launcher/title.h:149-155`), mapped shared read / write by the runtime and unset from the
  title's environment (`system/loader/ariel_run.c:318-344`). One writer per word
  (`frame_ring.h:76-79`): the launcher writes `system` (`ARIEL_SYS_UI_OVERLAID`,
  `ARIEL_SYS_DISPLAY_HELD`), `hud` and `hold`; the runtime writes `held_ack` and the frame records.
  Signalled by polling only (acquire / release loads, `frame_ring.h:105-121`). `size` must equal
  `sizeof` (`:164-168`): the header has no spare room, a new field breaks the pair.
- **Other channels:** `ARIEL_DISPLAY_FD` (the DRM lease), `ARIEL_END_FD` (a pipe, one record at an
  abnormal end only, `sdk/include/ariel/title_end.h:7-30`), signals. No request channel from the
  title to the launcher exists (`title.h:109-162`).
- **The pad:** both processes read it; nothing is grabbed (`sdk/PROPOSAL-home-menu-over-title.md:56`,
  3B rejected). While `ARIEL_SYS_UI_OVERLAID` is set the runtime gives the title an intercepted
  record (buttons 0x80000000, sticks at rest) and consumes the events, so a press made over the
  menu never reaches the title later (`system/libs/pad.c:87-112`; shadPS4's PS4 behaviour,
  level 3, `PROPOSAL-home-menu-over-title.md:208-214`). `sceSystemServiceGetStatus` reports
  `is_system_ui_overlaid` from the same bit (`system/libs/system_service.c:96-107`).
- **The launcher while a title runs:** `title_loop` reads Home and, with the menu up, the pad queue
  every 10 ms (`launcher.c:1012-1031, 1102-1103`); the HUD thread draws the menu on the CPU into a
  full-screen layer and copies it into the overlay's buffer, no commit (`shell/launcher/hud_live.h:8-37,
  286-307`); it redraws on a generation count (`hud_live_menu_set`) or a due time the drawing returns.
- **libSceCommonDialog:** only `sceCommonDialogInitialize`, a once-per-process flag
  (`system/libs/common_dialog.c:19-28`). The dialogs that landed (Signin, WebBrowser, NpAuth) are
  class C: a fixed answer, no screen (`system/libs/signin_dialog.c:5-7`).
- **The library's behaviour** (DESIGN.md "Text field", AnyPS5 `6c1efc7`, level 3): a size of 1 to
  2048 UTF-16 units (else 0x80bc0016); a second Init while one runs is busy (0x80bc0001); statuses
  none 0, running 1, finished 2; end statuses OK 0, canceled 1, aborted 2; the text starts as the
  title's, the caret at its end; line breaks dropped; Done writes the text back (empty too), a
  cancel or an abort leaves the buffer as it was; enter labels 1 Send, 2 Search, 3 Go, else Done.
- **The PS5:** how the system draws over a game is not known (`docs/PS5-ALIGNMENT.md:233`). Homebrew
  injects into SceShellUI, which suggests a system process of its own drawing over games (press /
  homebrew, not a Sony statement; `sdk/PROPOSAL-home-with-title-open.md:81`). On the PS4 the shell
  is SceShellCore / SceShellUI (level 4-5, `PS5-ALIGNMENT.md:391`). No source says how the title's
  dialog library talks to it. The launcher already plays SceShellUI's part in one process
  (`PROPOSAL-home-menu-over-title.md:41`, 1A).

## Options

### 1. The channel

- **1A. A dialog page of its own**: a second memfd made by the launcher next to the status page,
  inherited as `ARIEL_DIALOG_FD` and unset by the runtime as `ARIEL_PERF_FD` is. One slot, one
  dialog at a time (the library's own "busy" rule). The runtime writes the request and the
  abort; the launcher writes the answer; one writer per word, polling, as the status page. Any
  later system dialog that gets a screen (message, save data, error) uses the same slot with
  its own kind. Closest to the PS5's split as far as it is known: the title's library asks, a
  system process draws and answers.
- **1B. Grow the status page** (a new version, the request and the answer after `held_ack`):
  one fd fewer, but it mixes the per-frame telemetry with dialogs, moves every record, and
  breaks every mismatched launcher / runtime pair at once.
- **1C. A socketpair with messages**: an event instead of polling, but the library must never
  block the title, so the runtime would still poll it; and a second style of channel beside the
  page's.

### 2. The text on the channel and in the keyboard

The title's buffer is UTF-16; the launcher's font and `osk.h` are Latin-1 (DESIGN.md "Accents").

- **2A. UTF-16 on the channel, copied as the title gave it; the keyboard keeps 16-bit units**
  (`osk.h`'s text widened to `uint16_t`): a unit beyond Latin-1 in the opening text stays in the
  text and goes back untouched; the drawing shows it as the atlas's replacement (`?`, as
  `ui_utf8_next` does) and the keys still type Latin-1 only. Nothing the title wrote is changed
  behind its back (G1, G3).
- **2B. UTF-16 on the channel, Latin-1 in the keyboard**: units beyond Latin-1 become `?` at open,
  and Done writes the `?` back into the title's buffer: a silent change of the title's text.
- **2C. Latin-1 on the channel** (the runtime converts): the same loss as 2B, in the title track.

### 3. The pad while the keyboard is up

- **3A. The same rule as the Home menu**: the launcher sets `ARIEL_SYS_UI_OVERLAID` while the
  keyboard is up, so the runtime's existing interception gives the title a neutral pad and
  `is_system_ui_overlaid` reads 1. Whether a PS5 sets this flag for its keyboard is not known
  (no source); it is the one rule Ariel has for "the system is over the title".
- **3B. A new flag** for "a dialog is up", the pad still intercepted: one more state to keep in
  step with no source saying the PS5 has two.

### 4. Who builds what

- **The page's header** (`system/libs/dialog_page.h`, both sides include it): written with this
  proposal's step 1 by the UI track, with a CPU test of the two sides' rules.
- **The launcher's side** (UI track): read a request, open the keyboard (`osk_open`, max and text
  from the request), draw it with `osk_draw` on the HUD thread's layer, map the pad to `osk_act`,
  write the answer, set and clear the overlaid bit; Home does nothing over it (DESIGN.md).
- **The library** (title track, claimed by it): `sceImeDialogInit / GetStatus / GetResult / Abort /
  Term`, the parameter checks and error codes, the request, reading the answer, writing the
  title's buffer on OK only.

## Concretely (1A, 2A, 3A)

The dialog page, one 8 KiB block (sizes Ariel's own; `magic` "ADP1", `size` = `sizeof`, as the
status page):

| Field | Writer | Meaning |
|---|---|---|
| `magic`, `size` | launcher | made once with the memfd |
| `req_seq` | runtime | raised by one per request, written last (release) |
| `kind` | runtime | 1 = text field (other dialogs later) |
| `max` | runtime | 1..2048 UTF-16 units, already checked by the library |
| `enter` | runtime | the title's enter label value, passed as given |
| `text_len`, `text[2048]` | runtime | the title's buffer, UTF-16, as given |
| `abort_seq` | runtime | = `req_seq` when the title aborts or terms it |
| `ans_seq` | launcher | = `req_seq` once answered, written last (release) |
| `end` | launcher | 0 OK, 1 canceled (2, aborted, is the library's own) |
| `ans_len`, `ans[2048]` | launcher | the text as typed, UTF-16, on OK |

- The runtime: Init checks, then fills the request and raises `req_seq`; GetStatus reads
  `ans_seq` (running until it equals `req_seq`, then finished); Abort / Term write `abort_seq`.
  It never waits.
- The launcher: `title_loop` (every 10 ms, as for Home) sees a new `req_seq`, opens the keyboard,
  sets the overlaid bit, hands the state to the HUD thread as the menu's (a generation count);
  on Done / Close it writes the answer, then `ans_seq`, and clears the bit; a matching
  `abort_seq` closes the keyboard with no answer.
- The title's name for "<title> · text": the launcher already knows which title it started.

### Refined in step 1 (2026-11-24, the UI track; within the approved options)

- **The size.** The two texts alone take 8 KiB, so the page is `sizeof(struct
  ariel_dialog_page)`, a little over 8 KiB, and `size` must equal it (as the status page).
- **`req_seq` is a sequence lock.** It is odd while the runtime writes a request, then even:
  raised by 2 per request, the first is 2. The launcher copies a request, then reads `req_seq`
  again and drops the copy if it changed. Without this, a request written right after an abort
  could reach the launcher torn. The scheme follows Linux's seqcount
  (`include/linux/seqlock.h`); its use here is Ariel's rule.
- **`end` 3, refused.** The launcher writes it when it cannot show a request (an unknown kind, a
  `max` out of 1..2048, `text_len` over `max`). This is Ariel's own value, so the library makes a
  named stop instead of waiting forever. It never reaches the title as a status.
- Step 1 is split in three parts: (a) the keyboard's text in UTF-16 units (`osk.h`, done
  2026-11-24); (b) `dialog_page.h` and the launcher's rules (`shell/launcher/dialog_host.h`)
  with a CPU test; (c) the launcher's wiring (the memfd, `ARIEL_DIALOG_FD`, `title_loop`, the
  HUD thread's drawing).

## Steps (one per session)

1. UI: `system/libs/dialog_page.h` and the launcher's side, CPU only: a test that plays the
   runtime (requests, aborts, a second request) against the launcher's rules, with controls.
2. Title track: the library on the page (its own spec and test against the header).
3. The board, with the author: a title's text field on the screen (which title asks for one is
   the title track's to say).

## To decide

1. The channel: **1A** recommended.
2. The text: **2A** recommended (it changes `osk.h` and `osk_draw.h`, the UI track's, in step 1).
3. The pad: **3A** recommended.
4. Who builds what: as in 4.

## Amendment 1: the IME panel (libSceIme), 2026-11-24

Status: **approved 2026-11-24** (the author: "Sim" to 5A). Written by the title E track, which holds the
libSceIme claim (title E imports `sceImeOpen`, `Close`, `ParamInit`, `GetPanelSize`, `SetText`,
`SetCaret`, `SetTextGeometry`; `private/coverage/unbound-titleE.tsv`).

### Facts

- libSceIme is not a dialog. The title draws its own text field. `sceImeOpen` puts the system's
  keyboard panel over it, and every edit reaches the title as an event it pulls with
  `sceImeUpdate(handler)`: 0 Open, 1 UpdateText, 2 UpdateCaret, 4 PressClose, 5 PressEnter
  (AnyPS5 `5e58891` `core/libs/prx/libSceIme/Export.cpp:66-70`; the ids are shadPS4's PS4 ones,
  level 3, none measured on a PS5: `docs/dev/debt/libSceIme.md`, "Unknown function info").
- One edit sends one UpdateText. The event carries the edit position, the change in UTF-16
  units and the caret, and the text is copied into the title's `inputTextBuffer` and `work`
  (Export.cpp:140-158, 175-186). The title's optional text filter runs on each edit
  (debt note, "Functional", sceImeOpen text filter). `sceImeSetText` and `sceImeSetCaret` let the
  title change the text or the caret while the panel is up (Export.cpp:562-590).
- The page above is one request and one answer (`req_seq` / `ans_seq`, `end`, `ans`). It has no
  room for edits while the keyboard is up (`system/libs/dialog_page.h:66-83`, 8236 bytes, `size`
  checked).
- The launcher's keyboard (`shell/launcher/osk.h`, `osk_draw.h`) already holds the text, the
  caret and the maximum, and draws its own field ("<title> · text").
- The parts the keyboard does not apply yet (number, password, URL and mail types, multiline,
  the panel's size and position) are the open item D5b in `TODO/part1-phase7-ui-design-a.md`.

### Options

- **5A. A live text on the page (kind 2, "panel").** The request is the same, with kind 2. The
  launcher keeps one more block that it rewrites after every edit: `edit_seq` (a seqcount, as
  `req_seq`), `edit_len`, `edit[2048]`, `edit_caret`. The runtime compares it with its own copy on
  each `sceImeUpdate` and sends UpdateText or UpdateCaret, then runs the title's filter. Done ends
  with PressEnter and Close with PressClose, both through `end`. `sceImeSetText` / `SetCaret`
  write a `set_seq` block the launcher applies to its field. The title sees the same events, in
  the same order, as on a PS5. Cost: the page grows by about 8 KiB and changes `size` (launcher
  and runtime come from one tree, so a mismatched pair is refused by the existing check), and the
  launcher writes the block on each edit (UI track).
- **5B. The answer only.** Kind 2 with the page as it is. Done turns into one UpdateText (the
  whole change) and PressEnter, Close into PressClose. Smaller, but the title's field does not
  follow the typing, a filter sees one edit instead of each, and `SetText` / `SetCaret` while the
  panel is up do not reach the keyboard. That is a declared deviation from G1.
- **5C. A second page for the panel.** The same contents as 5A in a memfd of its own. It adds a
  second channel beside the first, with no source saying the PS5 has two.

Either way, until the launcher handles kind 2 it answers `end` 3 (refused,
`dialog_page.h:60`), and the library makes a named stop. No answer is made up.

### Who builds what

- **The page's header (`system/libs/dialog_page.h`) stays the UI track's**, as section 4 says
  (corrected by the author on 2026-11-25: a title track implements only logic and backend). The
  title E track added the two blocks and kind 2 in the 2026-11-24 commit without the UI track. That layout is
  handed to the UI track as a draft: it may keep it or change it in a step of its own, and the
  title E track then adapts the library to it.
- The launcher side (kind 2, writing the live block, applying the set block, ending with OK or
  CANCELED): the UI track, in a step of its own after K3 1c.
- The library on the page (`system/libs/ime.c`, `system/test_ime_panel.c`): the title E track.

### To decide

5. The IME panel: **5A** recommended (the PS5's event model, edit by edit).

## Amendment 2: the message, error and save data dialogs, 2026-11-25

Status: **approved 2026-11-25** (the author: "Aprovado, prossiga"): 6A, 7A, 8A, the order in 9, 10A, as
recommended. Written by the UI track (the page's header
is the UI track's, section 4). Nothing is implemented before the approval (`CLAUDE.md` rule 4).

### Why

The author's priority (2026-11-25) is the keyboard and the dialogs. The other system dialogs a
title asks for exist only in the web prototype (D1, D2, D3a, D4a, D4b in
`TODO/part1-phase7-ui-design-a.md`, "Dialogs"; `DESIGN.md`, "Message dialog"): no library in C, no
drawing in the launcher, no kind on the page, no claim. The titles import them
(`private/coverage/unbound*.tsv`, read 2026-11-25): libSceMsgDialog in A, C, E and F
(Initialize, Open, UpdateStatus, GetResult, Terminate in all four; Close in A, E, F; GetStatus in
E; ProgressBarSetValue in A and F, Inc in A and F, SetMsg in A); libSceSaveDataDialog in A, B, C,
E and F (Initialize, Open, UpdateStatus, Terminate in all five; GetResult and Close in A, C, E, F;
ProgressBarSetValue in A, C, F; Inc in A; IsReadyToDisplay in A, C; GetStatus in A, E);
libSceErrorDialog in A and F (Initialize, Open, UpdateStatus, Terminate; Close in F).

### Facts

All from AnyPS5, GPL-2.0, read only, evidence level 3 (an emulator, nothing measured on a PS5).
`6c1` is `private/references/AnyPS5-6c1efc7`, `5e5` is `AnyPS5-5e58891` (newer); paths under
`core/libs/prx/` unless written otherwise.

**libSceMsgDialog**

- **Which module.** The four titles import `libSceMsgDialog.native` (`unbound*.tsv`, column 2).
  AnyPS5 has two implementations that disagree; the `.native` one (`libSceMsgDialog.native/Export.cpp`)
  is the one that applies, and the parameter parsing and button rules are shared by both
  (`libSceMsgDialog/include/`). Where they differ, the `.native` behaviour is given below and the
  other is named as such.
- The parameter (`libSceMsgDialog/include/MsgDialogParam.hpp`, the same in both trees): AnyPS5
  checks that 0x60 bytes are readable (:28, :55); `mode` int32 at +0x38 (:57), a value outside 1..3
  taken as 1 (:58); `userMsgParam` pointer at +0x40 (:61), read only in mode 1 (:59); in it
  `buttonType` int32 at +0 (:64) and the message, a UTF-8 `const char *`, at +8 (:66), at most 1024
  bytes, cut at its NUL (:29, :71). AnyPS5's notes say titles write 0x88 at +0x30
  (`docs/dev/debt/libSceMsgDialog.md:11`); that it is a size is a guess, not a source.
- **Not in any source read:** the progress bar parameter (its type and opening text), the system
  message parameter (mode 3, D3b), custom button labels, a user id.
- Modes (:15-17): user message 1, progress bar 2, system message 3. Button types (:19-23): OK 0,
  Yes / No 1, None 2, OK / Cancel 3, Yes / No with No focused 4. A button's id is its place + 1
  (`MsgDialogRequest.hpp:42-44`; OK 1, Yes 1, No 2, Cancel 2); type 4 focuses the second (:16-35).
- Back: each type names a cancel button (`MsgDialogRequest.hpp:17-35`): the second for types 1, 3
  and 4, and **OK itself for type 0**, which Back then chooses (`libSceIme/src/ModalDialog.cpp:63-65`;
  the error dialog's one OK the same, `libSceErrorDialog/include/ErrorDialogRequest.hpp:19`).
  DESIGN.md's rule "with OK alone Back does nothing" (D1, Ariel's) departs from this.
- Result (`core/libs/SceTypes.hpp:1400-1405`): `mode` int32 @0, `result` int32 @4, `button_id`
  int32 @8, 32 bytes reserved @12. Result values (`5e5` `libSceCommonDialog/CommonDialog.hpp:256-257`):
  OK 0, user canceled 1.
- Statuses (`libSceMsgDialog/Export.cpp:18-21`): none 0, initialized 1, running 2, finished 3.
- Errors. `.native` (`6c1` `libSceMsgDialog.native/Export.cpp:15-21`): not initialized 0x80B80003,
  already initialized 0x80B80004 (a second Initialize, :65-69), not finished 0x80B80005, not
  running 0x80B8000B, null argument 0x80B8000D; it returns no parameter error. The non-`.native`
  module's Initialize never fails (`libSceMsgDialog/Export.cpp:78-83`) and it names 0x80B80001
  "param" (:23-28). **The sources disagree on 0x80B80001:** `5e5`'s common table names it "not
  system initialized" and gives the parameter error as 0x80B8000A
  (`libSceCommonDialog/CommonDialog.hpp:258, 264-265`). Which one a PS5 returns is not known.
- **A second Open** (`6c1` `.native` :71-84): Open needs Initialize first, closes a dialog still
  up and shows the new one; no busy error. (The non-`.native` module answers busy 0x80B80007
  instead, `libSceMsgDialog/Export.cpp:92-104`.) The page already handles this: a new request
  replaces the old one (`shell/launcher/dialog_host.h:23-25, 207-211`).
- **What `.native` cannot show** (a mode 2 or 3 dialog, button type 2): it finishes at Open with
  button 1 and no screen (`.native` :71-84; `docs/dev/debt/libSceMsgDialog.native.md`, "Silent
  stubs"). That is AnyPS5 having no drawing for them, not a PS5's behaviour; DESIGN.md's rule
  (a bar or a None dialog stays up until the title closes it) is Ariel's.
- While it runs: ProgressBarSetValue(target, rate), Inc(target, delta), SetMsg(target, text).
  `.native` (:97-113) checks only that a dialog runs and stores nothing. The non-`.native` module
  also refuses a target other than 0 and a rate over 100 (param), and only in mode 2
  (`libSceMsgDialog/Export.cpp:118-137`). What a PS5 checks is not known.
- GetResult (`6c1` `.native` :53-63; in `5e5` it moved to `libSceMsgDialog.native/Result.cpp:4-18`,
  the same rules): result 0 and the button id the player chose. Open resets the button id to 1
  (:80), so a dialog the title closed reports 1 (`docs/dev/debt/libSceMsgDialog.native.md`,
  "Unknown function info", has no PS5 measurement of a dialog closed or cancelled). The
  non-`.native` module sets 2 at Open for type 4 (`libSceMsgDialog/Export.cpp:45-46`), so it would
  report 2 there.

**libSceErrorDialog** (`libSceErrorDialog/Export.cpp`, the same in both)

- The parameter (:26, :53-59): 16 bytes, `size` int32 @0 (must be 16, else param), `errorCode`
  int32 @4, `userId` int32 @8, 4 bytes not read.
- Statuses 0..3 as above (:14-17). Errors (:20-24): not initialized 0x80ED0001, already initialized
  0x80ED0002, param 0x80ED0003, unexpected fatal 0x80ED0004, invalid state 0x80ED0005. Open from
  initialized or finished only (:48-66); Close only while running (:81-87); no result at all.
- The words AnyPS5 shows are its own (`include/ErrorDialogRequest.hpp:12-21`): no text per code.

**libSceSaveDataDialog** (`libSceSaveDataDialog.native/SaveDataDialog.hpp`, `Export.cpp`, `6c1`)

- The parameter (`SaveDataDialog.hpp:38-54`; offsets computed for x64, the header gives none):
  48 bytes of the common dialog's base, then `size`, `mode` (read), `dispType` (not read), the
  pointers `animParam`, `items` (read), `userMsgParam`, `sysMsgParam`, `errorCodeParam`,
  `progBarParam` (none read), `userData` (read), `optionParam`, `wizardParam`; 152 bytes (120 in an
  older SDK, `5e5` `core/libs/tests/GuestSaveDataDialog.cpp:49`).
- The items (:30-36): `userId`, `titleId` pointer (not read), `dirName` pointer to an array of
  32-byte names (:26-28, the NUL inside), `dirNameNum`. No focus position or new-item field in the
  source.
- Modes: only progress bar 5 is named (:21); AnyPS5's test uses 1 as the list
  (`core/libs/tests/GuestSaveDataDialog.cpp:109-122`). Result OK 0 and button OK 1 are its only
  values (:23-24). The result (:56-65): `mode`, `result`, `buttonId`, a `dirName` buffer the title
  gives, `param`, `userData`.
- Errors (:7-14): param 0x80B80001, not initialized 0x80B80003, already initialized 0x80B80004,
  not finished 0x80B80005, invalid state 0x80B80006, not running 0x80B8000B, null argument
  0x80B8000D. (0x80B80001 as "param": the same disagreement as for the message dialog above.)
- AnyPS5 draws nothing: every mode but 5 finishes at once with the first non-empty name
  (`Export.cpp:69-93`, :84);
  mode 5 runs until the title's Close (:95-102). SetValue / Inc on target 0, a rate up to 100, only
  while running (:119-138); no SetMsg in this library. `IsReadyToDisplay` is always 1 (:104-106).
- What the list shows comes from libSceSaveData: a save's `SaveDataParam` (`core/libs/SceTypes.hpp:1654-1662`,
  1328 bytes: title 128, sub-title 128, detail 1024, user param, mtime). Ariel keeps it beside the
  save as `<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>.param`
  (`system/libs/savedata.c:131-141` the path, :633 the `.param` beside it; `load_param` :721;
  written whole through `write_replace`, :738).

**The page today** (`system/libs/dialog_page.h`): 16460 bytes, kind 1's request and answer (8236)
then kind 2's live and set blocks. The request's `text` is UTF-16 and `ans` the typed text; none of
the new dialogs fits these fields without changing what they mean.

**The PS5:** as for the keyboard, how a title's dialog library reaches the system's drawing is
not known (section "Facts" above). The launcher plays the system's part.

### Options

**6. Where the new requests go**

- **6A. Blocks of their own, appended, one channel.** New kinds on the same slot (one dialog at a
  time, the same `req_seq`, `abort_seq`, `ans_seq`, `end`), and new blocks after kind 2's:
  - a common request block (runtime's, written inside the `req_seq` seqcount): `user`, `mode`,
    `button_type`, `code`, `msg_len`, `msg[1024]` (UTF-8 bytes, as the title gave them);
  - a bar block (runtime's): `bar_seq` (a seqcount as `set_seq`), `bar_req`, `bar_rate` (0..100),
    `bar_msg_len`, `bar_msg[1024]`;
  - a save block (runtime's, inside the `req_seq` seqcount): `save_count`, `save_names[N][32]`;
  - two answer fields (launcher's, written before `ans_seq`): `ans_button`, `ans_dir[32]`.
  About 10 KiB more with N = 256 (the exact size in the step's header, `size` checked as now).
- **6B. Reuse kind 1's fields**: the message as UTF-8 bytes inside `text`, the chosen name inside
  `ans`. No growth, but one field means two things by kind, and kind 1's rules (UTF-16, `max`) no
  longer hold for every request.
- **6C. A page per dialog**: a channel per library, with no source saying the PS5 has several
  (as 5C).

**7. Where the list's save details come from** (title, sub-title, detail, date of each save)

- **7A. The launcher reads them.** Ariel's reading of the split in "Facts" above (a system process
  draws over the title, as SceShellUI is thought to; no source says who reads the saves on a PS5):
  the request carries the user and the names; the launcher reads `<name>.param` from the storage
  tree it already knows (`<root>` by `system/libs/root_rule.h`, the running title's id). The
  record's layout moves from `savedata.c` into a shared header (`system/libs/savedata_param.h`,
  `struct sd_param` unchanged) so both sides use one definition. A save written while the list is
  up is seen whole or as before (`write_replace`).
- **7B. The runtime copies them into the page**: 1288 bytes per save (N = 256: 322 KiB more), and
  file work inside `sceSaveDataDialogOpen`.

**8. The text of a message**

- **8A. UTF-8 on the page as the title gave it**, at most 1024 bytes (the source's maximum); the
  launcher decodes it as `ui_utf8_next` does: what is beyond Latin-1 is drawn as the atlas's
  replacement, nothing is changed (as 2A).
- **8B. Converted to Latin-1 by the runtime**: a silent loss, as 2B was.

**10. Back on a dialog with one OK** (message type 0, the error dialog)

- **10A. Back answers OK**, as AnyPS5 does (Facts, "Back"; level 3). DESIGN.md's line is corrected
  in the same step.
- **10B. Back does nothing** (DESIGN.md today, D1, Ariel's, no source): a declared deviation.

### Concretely (6A, 7A, 8A, 10A)

| Kind | Library, mode | Request (runtime) | While up | Answer (launcher) |
|---|---|---|---|---|
| 3 message | MsgDialog, mode 1, types 0, 1, 3, 4 | `mode`, `button_type`, `msg` | nothing | `end` OK, `ans_button` (place + 1); Back = the second button; with OK alone, OK (10A) |
| 3 message | MsgDialog, mode 1, type 2 (None) | `mode`, `button_type`, `msg` | nothing | none: the title closes it (`abort_seq`; DESIGN.md "Buttons", Ariel's) |
| 3 message | MsgDialog, mode 2 | `mode`, `msg` (the bar's text) | bar block: rate, new text | none: the title closes it (`abort_seq`; Ariel's, DESIGN.md) |
| 4 error | ErrorDialog | `code`, `user` | nothing | `end` OK (one OK) |
| 5 save data | SaveDataDialog, mode 1 | `user`, `save_count`, `save_names` | nothing | `end` OK + `ans_dir` (empty on an empty list), or `end` CANCELED (Back) |
| 5 save data | SaveDataDialog, mode 5 | `user`, `save_count`, `save_names` | bar block: rate | none: the title closes it |

- The kind values 3, 4, 5 are Ariel's own, as 1 and 2.
- The library keeps the bar's rate itself (Inc adds and stops at 100, DESIGN.md, Ariel's) and
  writes the whole value; the launcher only draws what the block holds.
- The launcher answers `end` 3 (refused) for what it cannot show: message mode 3 (D3b), a button
  type above 4, a save mode other than 1 and 5 (D4c), more than N names, `msg_len` over 1024. The
  library then makes a named stop.
- How `end` CANCELED and `ans_button` become the title's result (`result` 0 or 1, the button id)
  is the library's, from its sources.
- `dispType`, the other sub-parameters and `titleId` are not on the page: no source gives their
  layout or meaning. A request that sets them is the library's to stop.
- **A gap for the library, not for the page:** mode 2's opening text sits in the progress bar
  parameter, whose layout no source read gives. The library must find it at a title's own call
  site (`docs/SESSION-CONTROL.md` 2.3; A and F import the bar calls) or stop on mode 2.
- N = 256 names is Ariel's own bound (no source gives a PS5's): more is refused, not cut.

### Who builds what

- **The UI track:** the page's header (the new kinds and blocks), the launcher's rules for them
  (`shell/launcher/dialog_host.h`), the drawing in C from the approved prototype (previews to the
  author before commit), the wiring in `title_loop` and the HUD thread; `savedata_param.h` taken
  out of `savedata.c` with no change of layout (7A).
- **A title track, with a claim** (`tools/claims.py`): libSceMsgDialog, libSceErrorDialog,
  libSceSaveDataDialog on the page, each with its spec, test and control against the header.
- The order: **MsgDialog first** (four titles, the drawing approved in D1 / D2), with the error
  dialog in the same steps (DESIGN.md: the same layout); then the save data dialog (7A's header,
  the list, the bar). Each in steps: the page and rules (CPU test), the drawing with previews, the
  wiring. D3b and D4c stay stopped (no source for their values).

### To decide

6. Where the requests go: **6A** recommended.
7. The save details: **7A** recommended.
8. The message's text: **8A** recommended.
9. The order: MsgDialog with ErrorDialog, then SaveDataDialog, as above.
10. Back on a dialog with one OK: **10A** recommended (the only sourced answer).

## Amendment 3: the title's own button labels (message type 9), 2026-11-30

In its own file: `sdk/PROPOSAL-ime-dialog-channel-amendment3.md` (approved 2026-11-30: 11A, 12A).

## Amendment 4: the save data dialog's system messages (mode 3), 2026-12-08

In its own file: `sdk/PROPOSAL-ime-dialog-channel-amendment4.md` (approved 2026-12-08: 13A to 17A, 18's words as stand-ins).

## Amendment 5: the save data list and bar as titles build them (modes 1 and 5), 2026-12-09

In its own file: `sdk/PROPOSAL-ime-dialog-channel-amendment5.md` (approved 2026-12-09: 19A to 25A, 26 stand-in words).

## Amendment 6: a system message, type 6 (kind 3, mode 3), 2026-12-22

Status: **approved 2026-12-22** (the author: "aprovado").
Built the same day (the drawing by the UI track, `shell/launcher/msg_draw.h`; the page, the rules and
the library by main); the board owed.

- **Why.** Title E asks a system message of type 6 when the player enters its Friends tab; Ariel
  stopped the title there (AR-203, item D3b).
- **Facts** (`research/libSceMsgDialog-spec.md`, "Mode 3"): the block @0x50 is an int32 type and 32
  reserved bytes; no text comes from the title. That 6 is the PSN communication restriction is
  inferred; no source gives the number or the console's words.
- **The request** (runtime): kind 3, `mode` 3, `button_type` 0, `msg_len` 0, `user`, and `sys_type`,
  the field kind 5 already has, now kind 3's too in this mode (`ariel_dialog_request_msg_system`).
  Every other kind 3 or 4 request leaves it 0. No field added: size and offsets stay.
- **The launcher**: shows type 6 with Ariel's words, "Online features aren't available. Ariel doesn't
  connect to PlayStation Network.", and one OK; OK and Back answer `end` OK, `ans_button` 1 (10A).
  Another type, or a `button_type` other than 0, is refused (`end` 3).
- **The library**: takes type 6 only; every other type stays a stop by name. The answer is `result` 0,
  button 1. The words are Ariel's, not the console's (`docs/PS5-ALIGNMENT.md`).
