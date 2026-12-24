# libSceMsgDialog specification (titles A, C, D, E and F, 2026-11-29; type 9 2026-12-01; mode 3 type 6 2026-12-22)

Scope: the ten `libSceMsgDialog.native` calls the titles import: Initialize, Open, UpdateStatus,
GetStatus (E), GetResult, Close (A, E, F), Terminate, ProgressBarSetValue (A, F), ProgressBarInc
(F, and title A's `PSN.prx`), ProgressBarSetMsg (A). The runtime side of the dialog page's kind 3
(`sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 2, 6A, 8A and 10A, approved 2026-11-25; button type 9
`sdk/PROPOSAL-ime-dialog-channel-amendment3.md`, 11A and 12A, approved 2026-11-30; the page
`system/libs/dialog_page.h`, the launcher's rules `shell/launcher/dialog_host.h`). Claimed by title
E's track for every title (2026-11-29).

## Sources

The proposal's Amendment 2, "Facts", libSceMsgDialog (AnyPS5, GPL-2.0, read by the proposal's
author only, evidence level 3: an emulator, nothing measured on a PS5). Nothing was copied; no file
of AnyPS5 was opened for this step. Where AnyPS5's two modules differ, the `.native` one is
followed (the titles import `.native`).

- `6c1efc7` `libSceMsgDialog/include/MsgDialogParam.hpp`: modes (:15-17) user message 1, progress
  bar 2, system message 3; button types (:19-23) OK 0, Yes / No 1, None 2, OK / Cancel 3, Yes / No
  with No focused 4; `mode` int32 @0x38 (:57), a value outside 1..3 taken as 1 (:58);
  `userMsgParam` @0x40 (:61), read only in mode 1 (:59); in it `buttonType` @0 (:64) and the UTF-8
  message @8 (:66), at most 1024 bytes, cut at its NUL (:29, :71).
- `MsgDialogRequest.hpp:16-35, :42-44`: a button's id is its place + 1; the cancel button is the
  second for types 1, 3, 4 and OK itself for type 0 (with `libSceIme/src/ModalDialog.cpp:63-65`:
  Back chooses it; the proposal's 10A).
- `core/libs/SceTypes.hpp:1400-1405`: the result, `mode` @0, `result` @4, `buttonId` @8, 32
  reserved @12. `5e58891` `libSceCommonDialog/CommonDialog.hpp:256-257`: result OK 0, user
  canceled 1.
- `libSceMsgDialog/Export.cpp:18-21`: statuses none 0, initialized 1, running 2, finished 3.
- **The review of 2026-11-29** read `6c1efc7` `libSceMsgDialog.native/Export.cpp` further (relayed
  in words, no code): Close answers not running whenever the status is not running, NONE included
  (:45-46); the bar calls the same (:97-113); Open (:73), GetResult (:55) and Terminate (:87) answer
  not initialized before Initialize; GetResult checks not initialized (:55), then a NULL result
  (:56), then not finished (:57) (`5e58891` `libSceMsgDialog.native/Result.cpp:11-13` the same),
  then fills a zeroed record with only `result` and `buttonId` and copies all 44 bytes out (:58-61).
- `6c1efc7` `libSceMsgDialog.native/Export.cpp`: errors (:15-21) not initialized 0x80B80003,
  already initialized 0x80B80004 (a second Initialize, :65-69), not finished 0x80B80005, not
  running 0x80B8000B, null argument 0x80B8000D, no parameter error; GetResult (:53-63) result 0 and
  the chosen button's id; Open (:71-84) needs Initialize, closes a dialog still up and shows the new
  one (no busy error), sets the button id to 1 (:80); the progress bar calls (:97-113) check only
  that a dialog runs.
- **The disagreement on 0x80B80001** (the non-`.native` module's "param"; `5e58891`'s common table
  "not system initialized", with the parameter error 0x80B8000A): not resolved, so no parameter
  error is answered (the named stops below).
- The NIDs are the hash of each name (`tools/ps5scan/ps5scan.py` `nid()`), each equal to the NID
  the titles import: Initialize `lDqxaY1UbEo`, Open `b06Hh0DPEaE`, UpdateStatus `6fIC3XKt2k0`,
  GetStatus `CWVW78Qc3fI`, GetResult `Lr8ovHH9l6A`, Close `HTrcDKlFKuM`, Terminate `ePw-kqZmelo`,
  ProgressBarSetValue `wTpfglkmv34`, ProgressBarInc `Gc5k1qcK4fs`, ProgressBarSetMsg `6H-71OdrpXM`.

## How the titles call it

Read 2026-11-29 from the titles' own code: title A's `CommonDialog.prx` plugin, titles D's, E's and
F's `eboot.bin` (call sites through their import stubs; conclusions only, no code or game data
kept). Not read: title A's `PSN.prx` module (it imports Initialize, GetResult, SetValue, SetMsg and
ProgressBarInc, the only importer of Inc in title A, `private/coverage/unbound.tsv`), and title C
(Initialize, Open, UpdateStatus, GetResult, Terminate).
"Read" = read directly from the code; "inferred" = the meaning of a read value.

**The parameter, the same at every Open site in A, D, E and F (read; each meaning inferred):**

| Offset | What the titles write |
|---|---|
| @0 (u64) | 0x30: the size of a 48-byte common dialog base |
| @0x2c (u32) | a magic: 0xC0D1A109 + the low 32 bits of the parameter's address |
| @0x30 (u64) | 0x88: the parameter's size (AnyPS5's notes saw "0x88 at +0x30"); the whole 0x88 bytes zeroed first |
| @0x38 | the mode |
| @0x40 | userMsgParam, mode 1 only |
| @0x48 | the progress bar parameter, mode 2 only |
| @0x50 | the system message parameter, mode 3 only |
| @0x58 (i32) | a user id: set by F in mode 2 and in mode 3 (two sites), by A and E in mode 3; else 0 |

Only the pointer of the mode is set. userMsgParam is 0x30 bytes: `buttonType` @0, the message @8,
and @0x10 a pointer to the title's own two button labels, set only with button type **9** (A, E,
F; a type no source names). The progress bar parameter is 0x50 bytes: a bar type int32 @0 (0 at
both titles) and the opening message @8, nothing else written (A, F; read directly, high
confidence). The system message parameter (A, E, F) is 0x24 bytes, its type @0 (values 0, 4, 6 seen).

| Title | What it does | How read |
|---|---|---|
| A | wrappers over the calls, driven from managed code; mode 1 (type from the caller; 9 with labels), mode 2 (opening text from the caller), mode 3 | read |
| A | `CommonDialog.prx`: SetValue(0, caller's value), SetMsg(0, caller's text), both only while its mode 2 dialog is open; this module does not import Inc (A's `PSN.prx` does; not read) | read |
| A | UpdateStatus: 2 with a pending close request: Close; 3: GetResult then Terminate | read |
| A | GetResult: result @4 1 = canceled, 0 = OK; buttonId compared with 1 by its own type | read; meanings inferred |
| A | Open: a negative result is logged, then Terminate; Initialize: any non-zero result a failure | read |
| D | one helper, ten callers: Initialize, Open mode 1 (type 0 for nine callers, 1 for one), UpdateStatus every 100 ms until it answers 3, GetResult, Terminate; returns 0 when result is 1, else the buttonId; the Yes / No caller compares with 1 | read |
| D | the message: built from two literals of the executable into a 0x2001-byte buffer | read; not localized, inferred |
| D | a non-zero Open returns at once with no Terminate; never Close or GetStatus | read |
| E | a dialog object: Initialize once (result ignored); then UpdateStatus about every tick: 1: Open (retried, gives up after 10 failures), 3: GetResult (retried while negative) then Terminate, 0: failure, 2: keep polling | read |
| E | Open mode 1: type 3 (OK / Cancel) by default, 9 with two labels; Open mode 3 (types 0, 4, 6 by a selector, the user id @0x58) | read |
| E | GetResult: result non-zero = "cancelled"; with type 9 buttonId 1 = the first label | read; meanings inferred |
| E | an abort path: GetStatus == 2: Close; else non-zero: Terminate | read |
| F | a dialog class: mode 1 with type 2 (None), 0 (OK) or 9 (two labels); Open's result: 0x80B80003, 0x80B8000A, 0x80B8000D, 0x80B80010, 0x80B8000E lead to Terminate | read |
| F | UpdateStatus: 3: GetResult (result 1 = canceled, else buttonId 1 / 2 by type), then Terminate; 0: done; 1, 2: still up. Close once on its own cancel request | read |
| F | an install bar: Open mode 2 (bar type 0, its text), UpdateStatus before each bar call (ignored), SetValue(0, one of 10, 21, 30, 31, 40, 41, 50, 81, 90, 91, 100), Inc(0, 1) while time passes, Close 1 s after the last change, UpdateStatus until 3 or 0, Terminate; no GetResult | read; the time unit inferred |
| F | two system messages (mode 3, type 6) | read |

### Type 9: the title's own two labels (read 2026-12-01)

Read at the Open and GetResult call sites of titles A (`CommonDialog.prx`), E and F (`eboot.bin`),
found through their import stubs (the stub's GOT slot from the import's relocation, then every
direct call to the stub; disassembled in `private/` only, conclusions here, no code kept).

| What | A | E | F |
|---|---|---|---|
| The block `userMsgParam` @0x10 points to, set only when the type is 9 | 0x30 bytes on the stack, zeroed | the same | the same |
| @0 (pointer) | the caller's first label argument | its own string's characters | a 64-byte buffer of its own |
| @8 (pointer) | the caller's second label argument | another string of its own | a second 64-byte buffer |
| @0x10..0x2f | never written (0) | never written (0) | never written (0) |
| When type 9 | the caller's type | both strings non-empty, else type 3 | one of its three dialog kinds |
| GetResult, type 9 | the branch of type 3: buttonId 1 one outcome, any other the second | buttonId 1 one outcome, any other the second | buttonId 1 one outcome, 2 another, any other a third |

- **Proven** (the same in the three titles): two pointers, @0 and @8, in a 0x30-byte block the
  title zeroes first; nothing else written in it; no size or count field; each pointer to a
  NUL-terminated byte string (E passes its strings' characters; F copies each label into a 64-byte
  buffer, at most 63 bytes and a NUL, its own bound). A, E and F read buttonId 1 apart from the
  rest, as they do for types 3 and 0 (A reads type 9 through its type-3 branch).
- **Inferred**: the encoding UTF-8 (as the message, 8A); @0 is the first button, the one buttonId
  1 answers (the order of the block, and every title's "buttonId 1" branch); @0x10..0x2f reserved.
- **No source** gives a label's maximum length or what a PS5 does with a longer one. A and E pass
  their strings unbounded; F's own cut is 63 bytes.

### Mode 3: a system message (read 2026-12-22)

- **Read** (title E's `eboot.bin`, conclusions only): one Open site for mode 3. The type @0 of the
  0x24-byte block comes from a table of the title's own: 0 for an empty store page, 6 for its
  selectors 1 and 2 both, 4 with no caller found; the rest of the block is 0. The user id @0x58 is
  set for type 6 only. The title asks for type 6 when the network is up and it could not read the
  user's communication permission, each time the player enters one tab, and again from the next tab.
- **Inferred** from that code: selectors 1 and 2 are "chat" and "user content" (the order of the
  PS4's enum, below; the code shows only that both map to 6); the two tabs are "Friends" and
  "Servers" (from the tab index); a permission it could not read means a signed-out user.
- **Read** (title F's `eboot.bin`): both mode 3 sites clear the whole 0x24-byte block, write only the
  type (6) and set the user id @0x58. So the 32 bytes after the type are 0 in titles E and F. That
  the helper F clears with is memset is inferred from its arguments.
- **Read**: afterwards title E takes `result` @4 only (0 one outcome, 1 another), calls Terminate and goes
  on; `buttonId` and `mode` are not read, and the tab does not look at the outcome. So the answer
  changes nothing for this title.
- **Sources, facts only.** mast1c0re `14a9276` `sdk/include/ps/sce/dialog/system-message.hpp` (MIT)
  and OpenOrbis `0a1aaf9` `include/orbis/_types/msg_dialog.h` (GPL-3.0): the PS4's block is an int32
  type and 32 reserved bytes, types 0 (empty store), 1 (chat restriction), 2 (user content
  restriction), 4 (camera not connected), 5 (a profile warning). None has 6. EA's DirtySDK
  15.1.6.0.5 (`source/misc/ps4/privilegeapips4.c:667-669`) names a "PSN communication restriction"
  message on the PS5, one message where its PS4 code shows types 1 and 2 in turn; it gives no number.
- **Inferred**: 6 is that PSN communication restriction: title E sends selectors 1 and 2 to 6, which
  would be the merge DirtySDK makes on the PS5. This is one inference supporting another: that the
  two selectors are the chat and user content restrictions is itself inferred (above). No source
  read prints the number.
- **Not known**: the console's words and buttons for type 6, above all for a user with no PSN
  account; its `buttonId` and `mode` in the result for mode 3.

## Ariel's states and values

How the PS5 solves it: the system draws the dialog over the title; the title polls the status and
reads the result. What Ariel lacks to do the same: nothing on the library's side for types 0..4,
type 9, the system message of type 6 and the bar (the launcher's own rules,
`shell/launcher/dialog_host.h`, decide what it shows;
its refusal becomes a named stop), the other system messages' words, and any measurement of a PS5's
answers.

| State | Initialize | Open | Update / GetStatus | GetResult | Close | Terminate | Bar calls |
|---|---|---|---|---|---|---|---|
| NONE 0 | -> INITIALIZED, 0 | NOT_INITIALIZED | 0 | NOT_INITIALIZED (NULL too) | NOT_RUNNING | NOT_INITIALIZED | NOT_RUNNING |
| INITIALIZED 1 | ALREADY_INITIALIZED | -> RUNNING, 0 | 1 | NOT_FINISHED | NOT_RUNNING | -> NONE, 0 | NOT_RUNNING |
| RUNNING 2 | ALREADY_INITIALIZED | old one aborted, -> RUNNING, 0 | 2, or 3 once answered | NOT_FINISHED | abort_seq, -> FINISHED, 0 | abort_seq, -> NONE, 0 | mode 2: 0 |
| FINISHED 3 | ALREADY_INITIALIZED | -> RUNNING, 0 | 3 | mode 0, result 0, button id, reserved 0; 0 | NOT_RUNNING | -> NONE, 0 | NOT_RUNNING |

- Open: NOT_INITIALIZED first, then ARG_NULL for a NULL parameter (both in the source), then the
  checks of "The named stops". Mode 1 writes kind 3 with the mode, the button type and the message
  (UTF-8 as given, up to its NUL, at most 1024 bytes: 8A); mode 2 the opening text of the progress
  bar parameter as the message. The user id @0x58 goes to the page's `user`. The button id is set
  to 1 (.native :80). A dialog still running is aborted first (abort_seq), so the launcher closes it
  and shows the new one.
- **Before Initialize** (the review's reading of the source): Open, GetResult and Terminate answer
  NOT_INITIALIZED; Close and the three bar calls answer NOT_RUNNING (their one check). UpdateStatus
  and GetStatus answer the status, never an error.
- **GetResult's order** (.native :55-57): NOT_INITIALIZED first, then a NULL result ARG_NULL, then
  NOT_FINISHED.
- **The answer.** The launcher answers end OK with `ans_button`, the chosen button's place + 1;
  Back answers the type's cancel button, OK itself for type 0 (10A). The next call into the library
  takes it: FINISHED, the button id = `ans_button`. GetResult writes the whole 44-byte record:
  `mode` 0, `result` 0, `buttonId`, the 32 reserved bytes 0 (.native :58-61: a zeroed record with
  only result and buttonId filled). So a Back on Yes / No reads as "No" (result 0, button 2), never as result 1: the
  titles' "result 1 = canceled" branches are not reached (the `.native` behaviour; what a PS5 gives
  for Back is not measured).
- **Close** of a running dialog: abort_seq (the launcher closes it with no answer), FINISHED, the
  button id kept at Open's 1 (.native :80; level 3, not measured). Terminate of a running dialog:
  abort_seq, NONE.
- **The progress bar** (mode 2, Ariel's rules within DESIGN.md): the library keeps the rate and the
  text and writes the whole state to the bar block after each call (dialog_page.h,
  `ariel_dialog_bar_write`, `bar_req` = the dialog's request). Open starts it at 0 with the opening
  text. SetValue(0, 0..100) sets the rate; Inc(0, d) adds d and stops at 100 (an overflow too);
  SetMsg(0, text) sets the text (as the message: up to its NUL, at most 1024 bytes) and keeps the
  rate. The launcher shows the request's message until it takes a bar block.
- **Type 9** (amendment 3, 11A, 12A): Open reads the block behind `userMsgParam` @0x10 (above) and
  writes kind 3 with type 9, the message and both labels (`btn_label`, written inside the same
  `req_seq` count: `ariel_dialog_request_msg_labels`). Two buttons: the launcher answers
  `ans_button` 1 (the first label, @0) or 2 (the second, @8), Back 2 (12A); GetResult gives it as
  the button id with result 0, as for types 1, 3 and 4. An empty label is passed as it is: the
  launcher refuses it (11A) and the next call stops on the refusal, as for any refused request.
- **Mode 3, type 6** (`sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 6, approved 2026-12-22): Open
  writes kind 3 with mode 3, the type in `sys_type` and the user id, no message, button type 0. The
  launcher shows Ariel's own words ("Online features aren't available. Ariel doesn't connect to
  PlayStation Network.") and one OK; OK and Back answer `ans_button` 1. The dialog stays RUNNING
  until then; GetResult gives `result` 0, `buttonId` 1 (the place + 1, as mode 1's type 0) and `mode`
  0 (the zeroed record of .native :58-61, as every mode here). `result` 0 is the OK of
  `CommonDialog.hpp:256`; the last two are not measured for mode 3, and title E reads neither.
- **A label longer than 127 bytes** (Ariel's rule, no source): cut to at most 127 bytes at a UTF-8
  character boundary (a character the cut would split is dropped whole: the bytes 10xxxxxx before
  the cut go with it). Why a cut and not a stop: the page's bound is Ariel's own (128 with the NUL,
  11A) and the launcher cuts a label wider than its row with "..." long before 127 bytes, so the cut
  changes nothing the player sees; no source gives an error code to answer instead.
- No call waits: each takes an answer the launcher already wrote.

## The named stops

Each `ariel_stop` names its call and why:

- Open: no page or no launcher's header ("no launcher draws the message dialog"); the page still
  carrying another library's request ("two system dialogs at once have no source answer"); a
  parameter size other than 0x88; mode 3 with a type other than 6 ("the others' words are in no
  source read", D3b), a NULL block @0x50 or a non-zero byte in its @4..0x23 (reserved in the PS4's
  headers, zero in titles E and F); a mode outside 1..3 (AnyPS5 takes it as 1, its own fallback; the parameter error's code is
  in dispute); a pointer of another mode set; a NULL userMsgParam, progress bar parameter or message;
  a button type above 4 other than 9; labels with a type of 0..4; a type 9 with a NULL labels
  pointer, a NULL label, or a non-zero byte in the block's @0x10..0x2f (every title read zeroes
  them; their meaning is in no source); a bar type other than 0.
- The bar calls: on a dialog of mode 1 (.native stores nothing, the other module refuses: what a
  PS5 does is not known); a target other than 0; SetValue above 100; SetMsg NULL.
- The launcher's answer, seen by whichever call takes it: end 3, refused ("the launcher cannot show
  this message dialog ... no PS5 status says so": whatever the launcher's own rules do not show); end
  1, canceled (no source gives its result); a button the dialog does not have, or any answer to a
  dialog with no buttons ("a broken launcher").

**What the titles will meet:** D's ten calls are mode 1 with types 0 and 1: they run as far as the
launcher shows kind 3. E's default OK / Cancel, its type 9 and its system message of type 6 (the
Friends tab) run; its types 0 and 4 stop. F's install bar, its type 9 and its two system messages
(type 6) run. A's mode 1 (types 0..4 and 9), its bar and SetMsg run; its mode 3 runs with type 6
only.

## The test

`system/test_msg_dialog.c`: the launcher played by `shell/launcher/dialog_host.h` (every kind shown)
on a second mapping of the page, raw answers where a case needs one the rules never write; every
case in its own forked child. The status machine and the request's fields, the eleven button / Back
combinations of types 0, 1, 3, 4 with their ids, None closed by the title, Close and Terminate
through abort_seq and Open's reset of the button id, a second Open while one runs, the message cut
at its NUL and at 1024 bytes, every error code, a progress bar (SetValue, Inc to 100 and past it,
SetMsg keeping the rate, the launcher's view, a new bar starting at 0) and title F's install
sequence, type 9 (both labels on the page in their order, kind 3, type 9, the message; the first
label, the second and Back with their ids; UTF-8 labels; a later type 3 clearing them; a label cut
before a split UTF-8 character, a 127-byte label whole, a 299-byte one cut to 127), mode 3 type 6 in
title E's order, twice (the type and user on the page, running until OK, result 0, button 1, then
Back; an ordinary message after it carries no type), and 40 named
stops, each of which must stop at the call under test (459 checks), among them type 9 with a NULL
labels pointer, a NULL label, a non-zero reserved byte, an empty label (the launcher refuses it),
and type 10. `MSG_DIALOG_MUTATION` 1..54 each break one rule: every value rule (Inc's clamp both at
100 and on a wrap-around included; type 9: the labels swapped 47, the cut inside a character 48,
one button 49, the reserved bytes unchecked 50, the labels not written 51; mode 3: any type taken 21, the
type not written 52, the reserved bytes unchecked 53, no button 54) and every named stop but
the NULL ones (a NULL userMsgParam, message, bar parameter, bar message, SetMsg text, labels
pointer, label, system message block) has its mutant. Those eight have none: a library without the
stop would read through the NULL and the forked child would crash (not exit 7), which the test also
counts as a failure. `make -C system check` requires each mutant to fail.

## Open

- What the launcher shows is its own rules' (the UI track): what it refuses stops at the next call.
- Mode 3's types other than 6 need their words and a title that asks one (D3b); type 6's meaning is
  inferred and its look on a PS5 is not known. Type 9 has no source for what it is: its layout
  is the titles' (above), its Back is 12A (Ariel's extension, `docs/PS5-ALIGNMENT.md`).
- Not measured: every answer above, Back's result (button 2 with result 0 here; the titles test
  result 1 as "canceled"), the result after Close, the order of Open's checks after its first two, the magic @0x2c
  (not checked: no source says what a wrong one answers). The codes titles F's Open handles
  (0x80B8000A, 0x80B8000E, 0x80B80010) are never answered by Ariel.
- Title C's calls were not read. Not measured: a type 9 label's maximum on a PS5 (Ariel cuts at
  127 bytes), which button is drawn first (Ariel: @0).
