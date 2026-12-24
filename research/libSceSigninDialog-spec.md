# libSceSigninDialog specification (Part III, title E, 2026-11-23)

Scope: the 7 functions of libSceSigninDialog title E imports. Code: `system/libs/signin_dialog.c`;
board-free checks in `system/test_signin_dialog.c` (`make -C system check`).

| NID | Function |
|---|---|
| `mlYGfmqE3fQ` | `sceSigninDialogInitialize` |
| `JlpJVoRWv7U` | `sceSigninDialogOpen` |
| `Bw31liTFT3A` | `sceSigninDialogUpdateStatus` |
| `2m077aeC+PA` | `sceSigninDialogGetStatus` |
| `nqG7rqnYw1U` | `sceSigninDialogGetResult` |
| `M3OkENHcyiU` | `sceSigninDialogClose` |
| `LXlmS6PvJdU` | `sceSigninDialogTerminate` |

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceSigninDialog/Export.cpp:13-76`, its constants in
  `core/libs/prx/libSceCommonDialog/CommonDialog.hpp:252-267`, its test
  `core/libs/tests/GuestSigninDialog.cpp:27-106`, its note `docs/dev/debt/libSceSigninDialog.md:3-15`.
- AnyPS5 `6c1efc7` `core/libs/prx/libSceSigninDialog/Export.cpp:12-79` and
  `core/libs/tests/GuestSigninDialog.cpp:27-102`: the same machine with the constants local; its
  `Open` has no readability probe of the param.
- Kyty `4733b7e` and prosper `3ea5cb9`: nothing on the sign-in dialog.

**Which AnyPS5 is newer: `5e58891`.** The tarballs carry no git history. Three facts agree:
`private/references/README.txt` records `5e58891` as fetched on 2026-11-13 and the tree new
citations use, `6c1efc7` as the earlier one; the latest date in `5e58891`'s `docs/` is 2026-11-12,
in `6c1efc7`'s 2026-10-29; `5e58891`'s `core/libs/prx` is a superset (413 libraries against 407,
e.g. `libSceFace`, `libSceImeDialogVoiceDictation` added). Ariel follows `5e58891`.

## The model and the rule

The sign-in dialog is system UI the console draws over the title to sign a user in to PSN. Class
C (`research/import-coverage/table.md:118-123`, approved 2026-11-13): a dialog gets a
deterministic answer, no UI; sign-in answers "cancelled by the user". The NP is offline (the
author's decision, 2026-11-07), so that is the only end the console's dialog could have here. A
drawn dialog is the system UI track's, later.

## Facts used

- Status values: NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3 (`CommonDialog.hpp:252-255`).
- Errors: NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED
  `0x80B80005`, ARG_NULL `0x80B8000D` (`CommonDialog.hpp:260-267`); BUSY `0x80B80007`
  (`Export.cpp:13`).
- `SceSigninDialogResult` is 16 bytes, `{ int32 result; int32 reserved[3] }`; result
  USER_CANCELED 1 (`CommonDialog.hpp:257`, `Export.cpp:15-18`). The note (`debt :11`) gives the
  layout's sources (KytyPS5, SharpProspero) and three titles (PPSA01494, PPSA30839, PPSA31162)
  that zero 16 bytes before their one GetResult call and compare the first word with 1 after it.

## Per function

| Function | Behaviour | Source |
|---|---|---|
| `Initialize` | NONE -> INITIALIZED, 0; any other state: ALREADY_INITIALIZED | `Export.cpp:49-53` |
| `Open(param)` | NONE: NOT_INITIALIZED; RUNNING: BUSY; null: ARG_NULL; else FINISHED at once, 0 (a second Open on a finished dialog also 0). The state is checked before the argument (`test :28-29`). | `Export.cpp:55-67` |
| `UpdateStatus` | the status | `Export.cpp:74-76` |
| `GetStatus` | the status | `Export.cpp:45-47` |
| `GetResult(result)` | NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED (also for a null result, nothing written); null: ARG_NULL; else writes `{ 1, 0, 0, 0 }` (16 bytes, nothing past them), 0 | `Export.cpp:32-43`, `test :45-54, :67-79` |
| `Close` | NONE: NOT_INITIALIZED; else FINISHED, 0 (also without Open, and while finished) | `Export.cpp:26-30`, `test :92-101` |
| `Terminate` | -> NONE, 0; NOT_INITIALIZED if it already was | `Export.cpp:69-72` |

RUNNING is never entered (Open finishes at once); BUSY is kept as the reference has it.

Not done, with the reason:

- **No dependency on `sceCommonDialogInitialize`.** No source makes sign-in's Initialize check it:
  the reference's Initialize only moves its own status (`Export.cpp:49-53`); NOT_SYSTEM_INITIALIZED
  (`CommonDialog.hpp:258`) is used by `libSceInvitationDialog`, not by this library.
- **No param header or size check in Open.** `CommonDialog.hpp:246-248` has a base-param
  validator (size, magic), but the sign-in Open does not call it (`Export.cpp:55-67`); only
  `libSceUsbStorageDialog` and `AdditionalExports.cpp:78` do. No source says the PS5's sign-in Open
  checks it.

## Guest pointers

Ariel's convention (`random.c`, `kernel_process.c`, `kernel_tz.c`): an unmapped pointer is not
detected; the title faults. `5e58891`'s Open reads the param's first byte (`Export.cpp:60-64`) and
both versions' GetResult copy out through a probe, answering ARG_NULL for an unmapped pointer;
the reference's own note calls both a host-safety fallback, unmeasured on the console
(`debt :7, :15`). Ariel reads the param's first byte too, so an unmapped param faults instead of
succeeding silently, and writes the result directly, so an unwritable one faults.

## Tests and control

`system/test_signin_dialog.c`, 58 checks: `5e58891`'s `GuestSigninDialog.cpp:27-106` in its order
(before Initialize, double Initialize, Open null, GetResult before finish leaves all 8 words
untouched, Open, reopen, Close, the result `{ 1, 0, 0, 0 }` with the 4 words past it untouched,
Terminate twice, the second cycle where Close without Open finishes). Left out: its two
unmapped-pointer probes (`:42-44`, `:69-71`), which would fault under Ariel's convention.

- **Control**: a GetResult on an initialised, unfinished dialog must refuse and leave its 0x5a
  fill, and the result check must reject that unwritten buffer (`[signin_dialog] control (must
  fail): ... seen`).
- **Mutation, run once by hand (2026-11-23)**: the library writing result 0 instead of 1 makes
  the test report 2 bad checks.

## Open

- No drawn dialog: the system UI track's, later, per the class C rule.
- Title E's call site was not read: whether it opens the dialog, and what it does with the
  cancelled answer.
- The console's answer for an unmapped param or result pointer (the reference's ARG_NULL is a
  host fallback; Ariel faults).
- The finished-state reopen and close (Open and Close answering 0 while FINISHED) is the
  reference's behaviour, unmeasured on hardware (`debt :6`).
