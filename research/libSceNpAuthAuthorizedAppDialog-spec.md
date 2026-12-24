# libSceNpAuthAuthorizedAppDialog specification (Part III, title E, 2026-11-24)

Scope: the 7 functions of libSceNpAuthAuthorizedAppDialog title E imports. Code:
`system/libs/np_auth_authorized_app_dialog.c`; board-free checks in
`system/test_np_auth_authorized_app_dialog.c` (`make -C system check`).

| NID | Function |
|---|---|
| `9CiV7Shy6qQ` | `sceNpAuthAuthorizedAppDialogInitialize` |
| `cTvSsJRn30w` | `sceNpAuthAuthorizedAppDialogOpen` |
| `L5iGQ06WlTo` | `sceNpAuthAuthorizedAppDialogUpdateStatus` |
| `wQdH6qOwqhE` | `sceNpAuthAuthorizedAppDialogGetStatus` |
| `bZlJPa2hPWk` | `sceNpAuthAuthorizedAppDialogGetResult` |
| `umZaRUshsKc` | `sceNpAuthAuthorizedAppDialogClose` |
| `2SlriPR9TMc` | `sceNpAuthAuthorizedAppDialogTerminate` |

The NIDs: all 7 are rows of `system/libs/nid_names.tsv`, where `test_nid` recomputes each from
its name with `system/libs/nid.c`'s computation (SHA-1 with the 16-byte suffix): 1624 rows,
0 wrong. The same 7 NID / name pairs are title E's imports from `eboot.bin`
(`private/coverage/unbound-titleE.tsv`).

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceNpAuthAuthorizedAppDialog/Export.cpp:15-102`, the param
  layout in `core/libs/prx/libSceCommonDialog/CommonDialog.hpp:9-31` (base param size `:240`,
  the shared base validator `:246-249`), its constants in `CommonDialog.hpp:252-267` and
  `Export.cpp:15`, the login list in `core/libs/SceTypes.hpp:2268`, its test
  `core/libs/tests/GuestNpAuthAuthorizedAppDialog.cpp:1-212`, its note
  `docs/dev/debt/libSceNpAuthAuthorizedAppDialog.md:5-15`.
- AnyPS5 `6c1efc7`, the same paths: the same machine and order; it differs in the guest-pointer
  probes and in how the text length is measured ("Guest pointers" below).

Which AnyPS5 is newer: `5e58891`, for the three reasons given in
`research/libSceSigninDialog-spec.md` (the references README, the latest `docs/` dates, the
library superset). Ariel follows `5e58891`.

## The model and the rule

The authorised-app dialog is system UI the console draws over the title to ask the user to let
the application use their PSN account with an outside service (the reference's note, `debt :11`,
calls it the authorized-app dialog). Class C (`research/import-coverage/table.md:118-123`,
approved 2026-11-13; for this library, the author on 2026-11-24,
`research/import-coverage/status.md:9-11`): a dialog gets a deterministic answer, no UI; this one
answers "cancelled by the user". Nothing answers success: the result is always USER_CANCELED. A
drawn dialog is the system UI track's, later.

## Facts used

- Status values: NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3 (`CommonDialog.hpp:252-255`);
  USER_CANCELED 1 (`:257`).
- Errors: NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED
  `0x80B80005`, INVALID_ARGUMENT `0x80B8000A`, NOT_RUNNING `0x80B8000B`, ARG_NULL `0x80B8000D`
  (`CommonDialog.hpp:260-267`); BUSY `0x80B80007` (`Export.cpp:15`).
- `CommonDialogBaseParam`, 48 bytes: `{ u64 size; u8 reserved[36]; u32 magic }`
  (`CommonDialog.hpp:9-13, :240`). Its magic is the low 32 bits of the param's own address minus
  1060003575 (`Export.cpp:36`; `CommonDialog.hpp:248`).
- `NpAuthAuthorizedAppDialogParam`, 120 bytes: `{ CommonDialogBaseParam base; u64 size;
  i32 userId; u32 padding60; const char *application; const char *text; u32 mode;
  u32 padding84; u8 reserved[32] }`, `application` at 64, `text` at 72, `mode` at 80, `reserved` at
  88 (`CommonDialog.hpp:15-31`).
- `UserServiceLoginUserIdList`: `{ int user_id[4] }` (`SceTypes.hpp:2268`; Ariel's
  `user_service.c:43, :52`).
- The result: GetResult takes an `int32_t *` and writes one 4-byte word (`Export.cpp:79, :84-86`).

Both layouts are `_Static_assert`ed in the library; the test asserts the sizes.

## Per function

| Function | Behaviour, in check order | Source |
|---|---|---|
| `Initialize` | NONE -> INITIALIZED, 0; any other state: ALREADY_INITIALIZED | `Export.cpp:23-27` |
| `Open(param)` | null: ARG_NULL; base size not 48, base magic wrong, or base reserved not zero: INVALID_ARGUMENT; size not 120 or userId -1: INVALID_ARGUMENT; the login list call fails or does not hold userId: INVALID_ARGUMENT; application null or empty: INVALID_ARGUMENT; text null: INVALID_ARGUMENT; text empty or with no NUL in its first 1025 bytes (more than 1024 characters), mode above 1, or reserved not zero: INVALID_ARGUMENT; then NONE: NOT_INITIALIZED; RUNNING: BUSY; else FINISHED at once, 0 (also when already FINISHED) | `Export.cpp:29-69`, `test :79-178` |
| `UpdateStatus` | the status | `Export.cpp:71-73` |
| `GetStatus` | the status | `Export.cpp:75-77` |
| `GetResult(result)` | null: ARG_NULL; NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED; else writes the word USER_CANCELED and nothing past it, and **returns USER_CANCELED (1)** | `Export.cpp:79-90`, `test :182-186` |
| `Close` | NONE: NOT_INITIALIZED; not RUNNING: NOT_RUNNING; RUNNING -> FINISHED, 0 | `Export.cpp:92-97`, `test :188, :204` |
| `Terminate` | any state -> NONE; it was NONE: NOT_INITIALIZED, else 0 | `Export.cpp:99-102` |

Differences from the web browser dialog (`research/libSceWebBrowserDialog-spec.md`), all from the
reference: Open validates the whole param before the status (a good param before Initialize is
NOT_INITIALIZED, a bad one INVALID_ARGUMENT); Terminate has no BUSY; GetResult checks the status
right after the null pointer and returns 1, not 0.

RUNNING is never entered (Open finishes at once), so BUSY and Close's success path are not
reachable; they are kept as the reference has them, so the code matches the console's machine
once a drawn dialog runs.

The login user: Open calls `sceUserServiceGetLoginUserIdList` (Ariel's `user_service.c`, which
lists one user, `ARIEL_INITIAL_USER` 0x10000000) as the reference does (`Export.cpp:38-39`). A
title that has not initialised the user service gets INVALID_ARGUMENT, as there. The test links
the real `user_service.c`, not a stand-in.

Not done, with the reason:

- **PsnDialogNotice.** The reference's Open offers a host notice that the feature needs
  PlayStation Network (`Export.cpp:67`, `debt :10`, `test :26-62`): host UI of AnyPS5's own, not
  console behaviour. Class C has no UI.
- **The application record and the text.** Validated, not used: no dialog is drawn (`debt :11`:
  their service-side meaning is incomplete in the reference too). Only the application's first byte
  is read (`Export.cpp:42`), the text up to its NUL or 1025 bytes (`:49-61`).

## Guest pointers

Ariel's convention (`random.c`, `kernel_process.c`, `kernel_tz.c`, `signin_dialog.c`,
`web_browser_dialog.c`): an unmapped pointer is not detected; the title faults. A null pointer
answers as the reference answers (ARG_NULL for the param and the result, INVALID_ARGUMENT for the
application and the text).

Where the two AnyPS5 trees differ (`diff` of the two `Export.cpp`):

| Point | `6c1efc7` | `5e58891` | Why it changed, and what Ariel takes |
|---|---|---|---|
| Constants | status and error constants local to `Export.cpp:15-25` | taken from `CommonDialog.hpp:252-267`; only BUSY local (`:15`) | the same values; no behaviour change |
| The param | read in place; base checked by `ValidateCommonDialogBaseParam(param->base)` (`:41`), its magic against the address of `param->base`, which is `param` (base at offset 0) | copied in through a probe, unreadable: ARG_NULL (`:31-35`); the base checked inline against the guest address `param` (`:36`) | the copy needs the guest address passed explicitly, since a host copy has another address; the same check. Ariel reads in place and checks against `param` (unreadable faults) |
| application, text | read in place: `application[0]`, `text[0]`, `strlen(text) > 1024` (`:45-46`) | probes: application's first byte (`:40-44`), the text one byte at a time up to 1025 bytes (`:46-61`), unreadable: INVALID_ARGUMENT | a host-safety change (`debt :5`). The limit is the same: at most 1024 characters. `6c1efc7`'s `strlen` would read past 1025 bytes; `5e58891` stops at 1025, and so does Ariel, without probes |
| GetResult | identical in both (`6c1efc7 :63-74`, `5e58891 :79-90`): probe write, returns USER_CANCELED | | Ariel writes directly, returns USER_CANCELED |

The tests differ only in `5e58891`'s unmapped-pointer lines with `errno` checks (`test :84-86,
:108-111, :118-121, :143-145, :156-159, :161-164, :193-195`); `:183` (GetResult at 0x10:
INVALID_ARGUMENT) is in both. The machine, the order and the codes are otherwise the same. The
reference's own note calls its probe answers a host-safety fallback, unmeasured on the console
(`debt :5-6`).

## Tests

`system/test_np_auth_authorized_app_dialog.c` follows `GuestNpAuthAuthorizedAppDialog.cpp` in its
order: the user service initialised (`:67`); the state before Initialize (`:79-89`); every Open
refusal before Initialize, then a good param answering NOT_INITIALIZED (`:91-135`); Initialize,
again, the status, Open(null), GetResult not finished (`:137-146`); the refusals again while
initialised (`:148-177`); Open, the status FINISHED, GetResult(null), GetResult returning 1 with
the first word 1 and the second untouched (`:178-186`); Close, Terminate twice and every call
after (`:188-200`); the INITIALIZED round with Close NOT_RUNNING (`:202-208`); a 16-character
text opening (`:48, :55`, without the notice); the user service terminated (`:210`).

Added where the reference test has no line, from `Export.cpp`: Open before the user service is
initialised, and after it terminates: INVALID_ARGUMENT (`:38-39`); a base reserved byte set
(`:36`); a copy of a good param at another address keeps a stale magic: INVALID_ARGUMENT (`:36`);
the refusals leave the status as it was; non-zero padding words are accepted (`:36-62` read
neither); Open succeeds again on a finished dialog; Close on a finished dialog leaves it FINISHED.

Left out: the unmapped-pointer probes (`test :84-86, :108-111, :118-121, :143-145, :156-159,
:161-164, :183, :193-195`), which would fault under Ariel's convention; the notice checks
(`:26-62, :209`). 77 checks, 0 bad.

- **Control 1**: a GetResult on an initialised, unfinished dialog must refuse with NOT_FINISHED and
  the result check must reject the unwritten buffer (`[np_auth_authorized_app_dialog] control
  (must fail): an unwritten result fails the check ...: seen`).
- **Control 2**: after a good GetResult, one bit of the next word is flipped; the result check must
  reject it (`... a write past the result word fails the check: seen`).
- **Mutations, run once by hand (2026-11-24)**, each on a copy of the library: GetResult returning
  0: 2 bad; a 1025-character text accepted: 3 bad; no login check: 5 bad; GetResult also writing
  the next word: 1 bad; the magic not checked: 2 bad.

## libSceNpAuthAuthorizedApp

`sceNpAuthGetAuthorizedAppCode` (`IDX0S5EsEh4`, title E's one import of that library) checks the
request id against libSceNpAuth's request table (`5e58891`
`core/libs/prx/libSceNpAuth/Export.cpp:72-86`) and, offline, returns SCE_NP_ERROR_SIGNED_OUT
`0x80550006` (`:84`). It landed with libSceNpAuth's request table in `system/libs/np_auth.c`;
its specification is `research/libSceNpAuth-spec.md`.

## Open

- **GetResult's return value.** The reference returns USER_CANCELED (1) on success
  (`Export.cpp:89`, `test :184`, both trees), where the other common dialogs' GetResult returns 0
  and only writes the result. Kept as the reference has it; the console's return value is
  unmeasured, and whether the real `SceNpAuthAuthorizedAppDialogResult` is wider than one word is
  not known (the reference's signature is `int32_t *`).
- **Validation before the status.** Open validates its param before the initialisation check;
  the reference's note calls that order emulator behaviour, unmeasured on PS5 hardware
  (`debt :15`).
- No drawn dialog: the system UI track's, later, per the class C rule.
- BUSY and Close's success path are unreachable until something enters RUNNING; untested.
- Title E's call sites were not read: what it does with the cancelled answer and the return of 1.
- The console's answer for an unmapped param, application, text or result pointer (the reference's
  ARG_NULL / INVALID_ARGUMENT are a host fallback; Ariel faults).
