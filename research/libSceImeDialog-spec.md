# libSceImeDialog specification (Part III, title E track, 2026-11-24)

Scope: the 6 functions of libSceImeDialog titles E, D and F import, as the runtime side of the
approved dialog channel (`sdk/PROPOSAL-ime-dialog-channel.md`, 1A, 2A, 3A, and its step-1
refinements). Code: `system/libs/ime_dialog.c`; the page setup hook in
`system/loader/ariel_run.c` (`ariel_ime_dialog_page_setup`, next to `perf_init`); board-free
checks in `system/test_ime_dialog.c` with 12 library mutations (`make -C system check`). The page
itself is `system/libs/dialog_page.h` (the UI track's, used as it is). Not implemented: the other
exports of the library (`GetPanelSize`, `GetPanelPositionAndForm`, `ForceClose`, `InitInternal`,
`SetPanelPosition`, `GetCurrentStarState`, `ForTestFunction`, `InitInternalWithSubInfo`): no
title on the tracks imports them.

| NID | Function |
|---|---|
| `NUeBrN7hzf0` | `sceImeDialogInit` |
| `IADmD4tScBY` | `sceImeDialogGetStatus` |
| `x01jxu+vxlc` | `sceImeDialogGetResult` |
| `oBmw4xrmfKs` | `sceImeDialogAbort` |
| `gyTyVn+bXMw` | `sceImeDialogTerm` |
| `CRD+jSErEJQ` | `sceImeDialogGetPanelSizeExtended` |

The NIDs: all 6 were already rows of `system/libs/nid_names.tsv` (lines 313, 394, 718, 830, 980,
1222), where `test_nid` recomputes each from its name. Bound in `system/libs/nid_table.c` after
libSceNpCommerce.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceImeDialog/Export.cpp`: the constants `:18-32`; Done and
  Close `:119-127`; Abort `:235-241`; GetPanelSize and GetPanelSizeExtended `:255-265`; GetResult
  `:267-277`; GetStatus `:279-282`; Init `:284-313`; Term `:315-321`. The layouts
  `core/libs/SceTypes.hpp:1355-1373` (`Param`), `:1393-1396` (`ImeDialogResult`). Its tests
  `core/libs/tests/GuestImeDialog.cpp`, `GuestImeDialogInitPointers.cpp:1-75`; its note
  `docs/dev/debt/libSceImeDialog.md:1-29`. `src/PadKeyboard.cpp` and `include/PadKeyboard.hpp`
  are the source's keyboard (the launcher's part here, `osk.h`), not used by the library.
- AnyPS5 `6c1efc7` `core/libs/prx/libSceImeDialog/Export.cpp` (compared below).

## The model

On the console the text field is system UI drawn over the title: the title calls Init with its
buffer and polls GetStatus each frame until the user ends the field, then reads the end state with
GetResult and closes it with Term. The title draws nothing.

In Ariel the launcher draws it (the approved channel): Init checks the parameters and writes a
request on the dialog page (kind text, `max`, `enter`, the buffer's text as UTF-16); the launcher
opens its keyboard and, on Done or Close, writes the answer and then `ans_seq`. The library never
waits: every call of the title first takes the answer of its own request if the launcher wrote it
(`take_answer`). On AnyPS5 the keyboard's Done finishes the dialog at once on the input thread
(`Export.cpp:119-127`, `:137-142`); taking the answer at the title's next call into the library,
whichever it is, gives the title the same state the source's machine would show at that call
(Abort after an answered Done: NOT_OPENED, the text in the buffer).

## The decisions (the main session, 2026-11-24)

- **(a) No page: a named stop at Init.** `ARIEL_DIALOG_FD` unset, not an open descriptor, a page
  that cannot be mapped, or a page with no magic or the wrong size (`ariel_dialog_page_ready`): no
  launcher draws dialogs (a headless run). `sceImeDialogInit` runs every parameter check first (the
  errors answer as on the console), then stops the run with `ariel_stop` naming the reason, instead
  of answering for a field no one showed (G3).
- **(b) End 3 (refused): a named stop.** The launcher writes it for a request it cannot draw
  (`dialog_page.h`); it is Ariel's own value and has no PS5 status, so the call that takes the
  answer stops the run. The same for an end value Ariel does not know, and for an OK answer longer
  than the field's `max` (the source's text never exceeds `max`, `Export.cpp:86`): both a broken
  launcher, no value to invent.
- **(c) The page carries libSceIme's panel: a named stop at Init** (added 2026-11-24 with the panel,
  `research/libSceIme-spec.md`): one page carries one request at a time, and AnyPS5 has no answer
  for a text field and a panel at once (`ariel_dialog_page_take`).
- **(c) GetPanelSizeExtended answers Ariel's own layout grid**: 1920 x 1080
  (`research/clean-room/misc-ime.md` I3). Unmeasured (below).

## Facts used

- Status: NONE 0, RUNNING 1, FINISHED 2; end state: OK 0, USER_CANCELED 1, ABORTED 2
  (`Export.cpp:18-23`). The longest field: 2048 units (`:24`), equal to the page's
  `ARIEL_DIALOG_TEXT_MAX` (a static assertion).
- Errors: BUSY `0x80bc0001`, NOT_OPENED `0x80bc0002`, NOT_IN_USE `0x80bc0107`,
  INVALID_MAX_TEXT_LENGTH `0x80bc0016`, INVALID_INPUT_TEXT_BUFFER `0x80bc0017`, INVALID_ADDRESS
  `0x80bc0031` (`Export.cpp:25-31`). The note: the Init errors and states follow shadPS4, NOT_IN_USE
  for Abort, Term and GetResult with no dialog is measured on a PS5 by obSCEne (debt `:13`).
- `Param` (`SceTypes.hpp:1355-1373`, 96 bytes): `enter_label` at 16, `max_text_length` at 36,
  `input_text_buffer` at 40 are the fields read; the rest is not. `ImeDialogResult` (`:1393-1396`):
  `endstatus` and 12 reserved bytes, 16 bytes.

## Per function

- **Init(param, extended)** (`Export.cpp:284-313`), in the source's order: a dialog not closed
  (RUNNING or FINISHED): BUSY; `param` null: INVALID_ADDRESS; `max_text_length` 0 or above 2048:
  INVALID_MAX_TEXT_LENGTH; `input_text_buffer` null: INVALID_INPUT_TEXT_BUFFER. Then the buffer's
  text up to its NUL, at most `max_text_length` units (`:295-300`); no page: the stop (a); else the
  request (`ariel_dialog_request`: kind `ARIEL_DLG_KIND_TEXT`, `max`, `enter_label` as given, the
  text as given), RUNNING, end OK, 0. `extended` is not read (below).
- **GetStatus()** (`:279-282`): the answer taken, then the status. Never waits: RUNNING until
  `ans_seq` equals the request's seq. On OK the text and a NUL go into the title's buffer
  (`:119-123`); on CANCELED the buffer is left (`:126-127`) and the end is USER_CANCELED.
- **GetResult(result)** (`:267-277`): the answer taken; `result` not null with no dialog:
  NOT_IN_USE; `result` null or not FINISHED: NOT_OPENED; else the end state with the 12 reserved
  bytes zeroed (the source copies a zeroed result, `:268`, `:275`), 0.
- **Abort()** (`:235-241`): the answer taken; no dialog: NOT_IN_USE; not RUNNING: NOT_OPENED;
  else `abort_seq` = the request's seq (the launcher closes its keyboard), FINISHED, ABORTED, 0. A
  launcher answer after the abort is never read (the library's machine is no longer RUNNING).
- **Term()** (`:315-321`): the answer taken; no dialog: NOT_IN_USE; a RUNNING dialog's request
  gets `abort_seq`; then NONE, 0.
- **GetPanelSizeExtended(param, extended, width, height)** (Ariel's own answer): 1920 into
  `*width` and 1080 into `*height` where not null, 0, for any `param` and `extended`.

The rule of `dialog_page.h:36-37` (the library never asks again before reading the answer): a
new request is made only by Init, which needs NONE, reached only by Term; every read of the answer
is under the library's lock (`Export.cpp:51` has the same single lock).

## The page setup

`ariel_ime_dialog_page_setup()`, called by `ariel-run --until-trap` before `perf_init`, reads
`ARIEL_DIALOG_FD` once and unsets it (the title never sees it), checks it as `perf_init` checks
`ARIEL_PERF_FD` (a decimal 0..65535 that `fcntl(F_SETFD, FD_CLOEXEC)` accepts) and maps the page
with `ariel_dialog_page_map`. Whether the launcher's header is there is checked at each Init
(`ariel_dialog_page_ready`). The reason a page is missing is kept for the stop's message.

## The two AnyPS5 trees

`6c1efc7` differs from `5e58891` in: Term with no dialog answers NOT_OPENED (`5e58891`:
NOT_IN_USE, the value obSCEne measured, debt `:13`); Abort and GetResult with no dialog answer
NOT_OPENED (no NOT_IN_USE branch); Init and Done read and write the guest memory in place where
`5e58891` probes it first. Ariel follows `5e58891`, whose answers carry the PS5 measurement.

## Guest pointers

Ariel's convention (`np_commerce.c`, `random.c`): an unmapped pointer is not detected and the
title faults; a null pointer answers as the source answers. The source's probes (an unreadable
param or buffer: INVALID_ADDRESS or INVALID_INPUT_TEXT_BUFFER; an unwritable buffer ending the
field ABORTED) are its host-safety choice, unmeasured (debt `:23`), and not carried.

## Not implemented, with the reason

- **The extended param and the param's presentation fields** (`type`, `option` multiline,
  `supported_languages`, the position and alignment, the extended colours, `priority`,
  `disable_device`; the source uses some for its keyboard, `Export.cpp:218-229`): the approved page
  has no field for them, and the launcher's keyboard is the same for every field. A change needs a
  proposal amendment (the channel is an SDK-side contract).
- **The text filter** (`Param.filter`): the source never calls it either (debt `:25`).
- **The title's text written while typing**: the text reaches the buffer once, on Done, as in the
  source (debt `:25`; shadPS4 writes after every edit).

## Unmeasured

- **The panel size** 1920 x 1080 is the grid Ariel's launcher lays its keyboard out on
  (`shell/launcher/osk_draw.h`), not a console measurement; KytyPS5 and shadPS4 compute 793 x 528 for
  a one-line field (debt `:10`). Decision (c) keeps Ariel's value until a measurement exists.
- **Init's error codes and order**, the states and end states: shadPS4's, unmeasured on a PS5
  (debt `:13`); only NOT_IN_USE with no dialog is measured.
- **GetResult and Term while RUNNING**: NOT_OPENED, and Term closes the field (debt `:15`);
  shadPS4 answers DIALOG_NOT_FINISHED `0x80bc0106` to both. Abort on a finished field:
  NOT_OPENED, unmeasured (debt `:13`).
- **The NUL after the text** on Done: the source writes it (`Export.cpp:120-122`), so the buffer
  needs `max + 1` units; the console's rule is not measured.
- When the console's field finishes relative to the title's calls (the source: at once on the
  input thread; here: at the title's next call into the library).

## Tests

`system/test_ime_dialog.c` plays the launcher with `dialog_page.h`'s launcher helpers on a second
mapping of the same memfd. It follows `GuestImeDialog.cpp`: no dialog (`:107-118`); Init while
busy, RUNNING across polls, GetResult NOT_OPENED while running, Done writing the text, Abort and
Term after it (`:119-136`); an empty Done (`:160-162`); Close keeping the buffer (`:165-171`);
Abort keeping it (`:175-181`); GetPanelSizeExtended (`:224`); Init's errors (`:225-233`).
Added: `ARIEL_DIALOG_FD` unset after the setup; max 0 with a null buffer (the max first); no
request on the page after a refused Init; the request fields the launcher sees (req_seq 2, 4, ...,
kind 1, max, enter, text_len, text) for each Init; the initial text cut at max units; the buffer
untouched until the title's next call; nothing written past the NUL; abort_seq on Abort and on
Term of a running field, none on Term or Abort of a finished one; a late answer after Abort not
taken; an older request's answer not finishing the new one; the answer taken by GetResult, Abort
or Term when GetStatus was not called; max 2048 accepted with all 2048 units sent. The stops, each
in a forked child that must exit with the stand-in `ariel_stop`'s code 7: `ARIEL_DIALOG_FD` unset,
not a number, not open, a page with no magic (each after Init(NULL) still answered
INVALID_ADDRESS); end 3; an unknown end; an OK answer longer than max. 136 checks, 0 bad.

Left out: the keyboard, pad, view and host-input checks (the launcher's: `shell/dialog_test`), the
unmapped-pointer probes (`GuestImeDialogInitPointers.cpp`), and the functions not imported.

**Library mutations** (`IME_DIALOG_MUTATION`, `system/Makefile`, run by `check`; each must make the
test fail, the number of bad checks in brackets): 1 Done's text not written (4); 2 Close writing
the buffer (5); 3 max 2049 accepted (8); 4 FINISHED with no answer (27); 5 Abort not telling the
launcher (3); 6 Term of a running field not telling it (1); 7 `enter` not passed (4); 8 no page
answered 0 with no stop (4); 9 end 3 taken as a cancel (1); 10 GetResult with no dialog answering
NOT_OPENED (2); 11 no NUL after the text (5); 12 the initial text not cut at its NUL (4).

## Open

- The title's call sites (which field, which max and labels) were not read in this step.
- The board step with the author (the proposal's step 3): a title's field on the screen.
