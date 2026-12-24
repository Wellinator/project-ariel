# libSceErrorDialog specification (titles A and F, 2026-11-29)

Scope: the five libSceErrorDialog calls titles A (its `CommonDialog.prx` plugin) and F (its
`eboot.bin`) import: Initialize, Open, UpdateStatus, Close (F only), Terminate. The runtime side of
the dialog page's kind 4 (`sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 2, 6A and 10A, approved
2026-11-25; the page `system/libs/dialog_page.h`, the launcher's rules
`shell/launcher/dialog_host.h`). Claimed by title E's track for both titles (2026-11-29).

## Sources

All from the proposal's Amendment 2, "Facts", libSceErrorDialog (AnyPS5, GPL-2.0, read by the
proposal's author only, evidence level 3: an emulator, nothing measured on a PS5). Nothing was
copied; no file of AnyPS5 was opened for this step.

- `libSceErrorDialog/Export.cpp` (the same in `6c1efc7` and `5e58891`): the parameter (:26,
  :53-59): 16 bytes, `size` int32 @0 (must be 16, else the parameter error), `errorCode` int32 @4,
  `userId` int32 @8, 4 bytes not read. Statuses (:14-17): none 0, initialized 1, running 2,
  finished 3. Errors (:20-24): not initialized 0x80ED0001, already initialized 0x80ED0002, param
  0x80ED0003, unexpected fatal 0x80ED0004, invalid state 0x80ED0005. Open from initialized or
  finished only (:48-66); Close only while running (:81-87); no result call.
- **The review of 2026-11-29** read `Export.cpp` further (relayed in words, no code): Open answers
  invalid state for any status but initialized or finished, NONE included (:50), then the parameter
  error for a NULL parameter (:52); Close answers invalid state for any status but running, NONE
  included (:83); only Terminate answers not initialized (:91).
- Open and Close read the stored status as it is (:48-50, :81-83); only UpdateStatus takes the
  launcher's answer first (:70), as the review read it. Terminate does not poll either (Ariel's
  reading of "only UpdateStatus": an answer not yet polled is dropped with the dialog).
- `include/ErrorDialogRequest.hpp:12-21`: the words AnyPS5 shows are its own (none taken, no text
  per code); one OK, which Back chooses (:19; the proposal's 10A).
- The NIDs are the hash of each name (`tools/ps5scan/ps5scan.py` `nid()`), each equal to the NID
  the titles import: Initialize `I88KChlynSs`, Open `M2ZF-ClLhgY`, UpdateStatus `WWiGuh9XfgQ`,
  Close `ekXHb1kDBl0`, Terminate `9XAxK2PMwk8`.

## How the titles call it

Read 2026-11-29 from the titles' own code (call sites through their import stubs; conclusions only,
no code or game data kept). "Read" = read directly from the code; "inferred" = the meaning of a read
value.

| Title | Call | What it passes / does with the result | How read |
|---|---|---|---|
| A | Initialize | after loading the sysmodule (0xac); any non-zero result is a failure (no case for "already initialized") | read |
| A | Open | 16 bytes: `size` 16, `errorCode` the managed caller's value (not opened when it is 0), `userId` the caller's or the initial user when 0, @12 0; a negative result is logged, then Terminate | read |
| A | UpdateStatus | compared with 3 only (finished: then Terminate) | read; 3 = finished inferred from the status table |
| A | Terminate | after finished, after a failed Open, at teardown | read |
| F | Initialize | a result other than 0 leads to Terminate; 0x80B8000E (a message dialog code) is special-cased around both libraries | read |
| F | Open | `size` 16, `errorCode` from the dialog request object (its source not traced), `userId` the request's, or 0xFE when it holds -1 | read; 0xFE's meaning not known |
| F | Open's result | 0x80ED0001, 0x80ED0003, 0x80ED0004 or 0x80ED0007 lead to Terminate and "not shown"; other non-zero values to Terminate | read; 0x80ED0007 is in no source read |
| F | UpdateStatus | 3: Terminate; 0: done; other values: still up | read |
| F | Close | once, on the title's own cancel request; result ignored | read |

Neither title reads a result (the library has none).

## Ariel's states and values

How the PS5 solves it: the system draws the error dialog over the title; the title polls its status.
What Ariel lacks to do the same: the console's words per code. What the launcher shows is its own
rules' (`shell/launcher/dialog_host.h`, the UI track's); its refusal becomes a named stop.

| State | Initialize | Open | UpdateStatus | Close | Terminate |
|---|---|---|---|---|---|
| NONE 0 | -> INITIALIZED, 0 | INVALID_STATE | 0 | INVALID_STATE | NOT_INITIALIZED |
| INITIALIZED 1 | ALREADY_INITIALIZED | -> RUNNING, 0 (size 16), PARAM (NULL or another size) | 1 | INVALID_STATE | -> NONE, 0 |
| RUNNING 2 | ALREADY_INITIALIZED | INVALID_STATE | 2, or 3 once answered | abort_seq, -> FINISHED, 0 | abort_seq, -> NONE, 0 |
| FINISHED 3 | ALREADY_INITIALIZED | -> RUNNING, 0 | 3 | INVALID_STATE | -> NONE, 0 |

- **The order** (the source, as the review read it): Open checks the state first (INVALID_STATE
  for NONE and RUNNING), then the parameter (PARAM for NULL or a size other than 16); Close's one
  check is "running"; Terminate's "initialized". UpdateStatus before Initialize answers the status,
  0.
- Open writes kind 4 on the page with `code` = `errorCode` and `user` = `userId` as given; mode,
  button type and message empty. The launcher draws one OK; OK and Back both answer end OK with
  button 1 (10A), and the next call into the library sees FINISHED.
- Close and Terminate of a running dialog write abort_seq: the launcher closes it with no answer.
- UpdateStatus takes an answer the launcher wrote, never waiting; Open and Close do not: a dialog
  the launcher answered and the title has not polled is still RUNNING for them (Close answers 0,
  Open INVALID_STATE).

## The named stops

Each `ariel_stop` names its call and why:

- Open with no page, or a page with no launcher's header: "no launcher draws the error dialog".
- Open while the page still carries another library's request (a message or keyboard dialog not
  answered nor aborted): "two system dialogs at once have no source answer" (`ime_dialog.c`
  `ariel_dialog_page_take_msg`).
- The launcher's refusal (end 3), seen by UpdateStatus, the one call that takes the answer: "the launcher cannot show
  this error dialog (end 3, refused): no PS5 status says so", for whatever the launcher's own rules
  do not show.
- An answer other than end OK with button 1: "a broken launcher".

## The test

`system/test_error_dialog.c`: the launcher played by `shell/launcher/dialog_host.h` on a second
mapping of the page, every case in its own forked child. Titles A's and F's sequence with OK and with
Back, Close and Terminate through abort_seq, every state rule and error code above, the request's
fields, and 5 named stops, each of which must stop at the call under test (68 checks).
`ERROR_DIALOG_MUTATION` 1..19 each break one rule (a missing refusal, the code or the user not
passed, no abort_seq, the answer not taken, the refusal or a wrong answer not stopped, Open or Close
answering NOT_INITIALIZED before Initialize, Open before Initialize accepted, Terminate before
Initialize answering 0, Open(NULL) answering 0, Open from finished refused, Open and Close polling the launcher first, no page answered as
success); `make -C system check` requires each to fail.

## Open

- The console's words per code (the UI track; the proposal: no source gives a text per code).
- Not measured: every answer above (level 3); 0x80ED0004 (unexpected fatal) and
  title F's 0x80ED0007 are never answered by Ariel.
- Title F's `errorCode` source and the 0xFE user id were not traced.
