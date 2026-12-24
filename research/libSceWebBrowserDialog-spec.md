# libSceWebBrowserDialog specification (Part III, title E, 2026-11-24)

Scope: the 8 functions of libSceWebBrowserDialog title E imports. Code:
`system/libs/web_browser_dialog.c`; board-free checks in `system/test_web_browser_dialog.c`
(`make -C system check`).

| NID | Function |
|---|---|
| `jqb7HntFQFc` | `sceWebBrowserDialogInitialize` |
| `FraP7debcdg` | `sceWebBrowserDialogOpen` |
| `O7dIZQrwVFY` | `sceWebBrowserDialogOpenForPredeterminedContent` |
| `h1dR-t5ISgg` | `sceWebBrowserDialogUpdateStatus` |
| `CFTG6a8TjOU` | `sceWebBrowserDialogGetStatus` |
| `vCaW0fgVQmc` | `sceWebBrowserDialogGetResult` |
| `PSK+Eik919Q` | `sceWebBrowserDialogClose` |
| `ocHtyBwHfys` | `sceWebBrowserDialogTerminate` |

The NIDs: AnyPS5's `libSceWebBrowserDialog/include/InventoryExports.hpp` lists only the unnamed
export `8r4EJ3FiX4w`; AnyPS5 binds the named functions by the NID of their name. All 8 NIDs above
were recomputed from the names with `system/libs/nid.c`'s computation (SHA-1 with the 16-byte
suffix) and match title E's imports; 7 of them are also rows of `system/libs/nid_names.tsv`
(`GetStatus` is not in that file).

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceWebBrowserDialog/Export.cpp:45-116, :130-159`, its
  layouts in `core/libs/prx/libSceCommonDialog/CommonDialog.hpp:207-234`, its constants in
  `CommonDialog.hpp:252-267` and `Export.cpp:22`, its test
  `core/libs/tests/GuestWebBrowserDialog.cpp:51-211`, its note
  `docs/dev/debt/libSceWebBrowserDialog.md:3-19`.
- AnyPS5 `6c1efc7`, the same paths: the same machine with the constants local; it differs only in
  the guest-pointer probes ("Guest pointers" below).
- Kyty `4733b7e` and prosper `3ea5cb9`: nothing on the web browser dialog.

Which AnyPS5 is newer: `5e58891`, for the three reasons given in
`research/libSceSigninDialog-spec.md` (the references README, the latest `docs/` dates, the
library superset). Ariel follows `5e58891`.

## The model and the rule

The web browser dialog is system UI the console draws over the title to show a web page. Class C
(`research/import-coverage/table.md:118-123`, approved 2026-11-13): a dialog gets a deterministic
answer, no UI; the web browser answers "cancelled by the user". Nothing else answers success: the
result is always USER_CANCELED. A drawn browser is the system UI track's, later.

## Facts used

- Status values: NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3 (`CommonDialog.hpp:252-255`);
  USER_CANCELED 1 (`:257`).
- Errors: NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED
  `0x80B80005`, PARAMETER = INVALID_ARGUMENT `0x80B8000A`, NOT_RUNNING `0x80B8000B`, ARG_NULL
  `0x80B8000D` (`CommonDialog.hpp:260-267`); BUSY `0x80B80007` (`Export.cpp:22`).
- `WebBrowserDialogResult`, 256 bytes: `{ int32 result; u32 padding; ExtendedResult *extended;
  u8 reserved[240] }` (`CommonDialog.hpp:217-222, :226`).
- `WebBrowserDialogExtendedResult`, 2096 bytes: `{ u64 size; u32 type; char content[2048];
  u8 reserved0[4]; char *extendedContent; u32 extendedCapacity; u8 reserved1[20] }`,
  `extendedContent` at 2064 (`CommonDialog.hpp:207-215, :224-225`).
- `WebBrowserDialogAllowList`, 424 bytes: `{ u64 size; const char *addresses[20];
  u8 reserved[256] }` (`CommonDialog.hpp:228-234`).
- The open param's layout has no public source (`debt :6`); only its first byte is read.

All three layouts are `_Static_assert`ed in the library and the test.

## Per function

| Function | Behaviour, in check order | Source |
|---|---|---|
| `Initialize` | NONE -> INITIALIZED, 0; any other state: ALREADY_INITIALIZED | `Export.cpp:45-49` |
| `Terminate` | INITIALIZED or FINISHED -> NONE, 0; NONE: NOT_INITIALIZED; else (RUNNING): BUSY | `Export.cpp:51-64` |
| `Close` | NONE: NOT_INITIALIZED; not RUNNING: NOT_RUNNING; RUNNING -> FINISHED, 0 | `Export.cpp:66-73`, `test :127, :168, :173` |
| `GetResult(result)` | null: ARG_NULL; `reserved` not zero: PARAMETER; `extended` non-null and its size not 2096, or its `reserved0` / `reserved1` not zero: PARAMETER; then NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED; else writes `result->result = 1` and nothing else, 0 | `Export.cpp:75-93`, `test :69, :178-200` |
| `GetStatus` | the status | `Export.cpp:95-97` |
| `Open(param)` | NONE: NOT_INITIALIZED; RUNNING: BUSY; null: ARG_NULL; else FINISHED at once, 0 (also when already FINISHED) | `Export.cpp:99-110`, `test :67, :111-117` |
| `UpdateStatus` | the status | `Export.cpp:112-116` |
| `OpenForPredeterminedContent(param, allowList)` | NONE: NOT_INITIALIZED; `allowList` null: ARG_NULL; its size not 424: PARAMETER; each non-null address of 0 or 256+ characters: PARAMETER; no address at all, or `reserved` not zero: PARAMETER; `param` null: ARG_NULL; RUNNING: BUSY; else FINISHED at once, 0 | `Export.cpp:130-159`, `test :134-162` |

Two differences from the sign-in dialog, both from the reference: `Close` does not finish an
initialised or finished dialog (NOT_RUNNING, where sign-in answers 0), and `GetResult` validates
its argument before the status (a null result before Initialize is ARG_NULL, not
NOT_INITIALIZED).

RUNNING is never entered (both opens finish at once), so BUSY and Close's success path are not
reachable; they are kept as the reference has them, so the code matches the console's machine
once a drawn browser runs.

Not done, with the reason:

- **The open flag.** The reference keeps `g_open` (`Export.cpp:20`): set by the opens, cleared by
  Terminate, Close and an UpdateStatus that sees FINISHED (`:54, :59, :67, :114`). Only
  `SetCookie` and `ResetCookie` read it (`:120, :164`, INVALID_STATE `0x80B80006`); title E
  imports neither, so none of the 8 functions can observe it and it is not kept. It comes back
  with those two functions.
- **SetCookie, ResetCookie, GetEvent, Navigate, SetZoom, `8r4EJ3FiX4w`.** Not imported by title E;
  not implemented (`debt :15-27` records the last four as unknown signatures).
- **PsnDialogNotice.** The reference's opens offer a host notice that the feature is unavailable
  (`Export.cpp:108, :157`, `debt :5`, `test :13-47`): host UI of AnyPS5's own, not console
  behaviour. Class C has no UI.
- **The param's content.** Its layout and URL field have no public source (`debt :6`); nothing
  is read past its first byte and no URL is opened.
- **Address filtering.** The allow list is validated, not used: there is no browser (`debt :6`).

## Guest pointers

Ariel's convention (`random.c`, `kernel_process.c`, `kernel_tz.c`, `signin_dialog.c`): an
unmapped pointer is not detected; the title faults. A null pointer is ARG_NULL, as the reference
answers.

Where the two AnyPS5 trees differ (`diff` of the two `Export.cpp`):

| Point | `6c1efc7` | `5e58891` |
|---|---|---|
| `Open` | no read of the param | reads its first byte through a probe; unreadable: ARG_NULL (`:104-105`) |
| `GetResult` | reads `*result` and `*result->extended` directly; writes `result->result` directly | copies both in through probes, unreadable: ARG_NULL (`:78, :82`); writes the result word through a probe, unwritable: ARG_NULL (`:91`) |
| `OpenForPredeterminedContent` | reads the list directly; address length by `strnlen`-style loop on the pointer | copies the list in through a probe, unreadable: ARG_NULL (`:135`); each address byte through a probe, unreadable: PARAMETER (`:144`); reads the param's first byte, unreadable: ARG_NULL (`:152-153`) |

The machine, the order and the codes are otherwise the same. Ariel follows `5e58891`'s order and
reads (the param's first byte in both opens, the result and extended result, every address up to
256 bytes) without probes: an unreadable or unwritable pointer faults instead of answering. The
reference's own note calls its probe answers a host-safety fallback, unmeasured on the console
(`debt :11`). So in effect Ariel matches `6c1efc7` on unmapped pointers and `5e58891` on what is
read: an unmapped open param faults rather than succeeding silently.

## Tests and control

`system/test_web_browser_dialog.c`, 93 checks: `5e58891`'s `GuestWebBrowserDialog.cpp:51-208` in
its order for the 8 imported functions (before Initialize, double Initialize, GetResult before
finish leaving all 256 bytes untouched, Close answering NOT_RUNNING when initialised and when
finished, Terminate from INITIALIZED and from FINISHED, Open null and Open, the allow list's
size, empty, 256-character and 255-character addresses, reserved byte, no address, GetResult's
reserved and extended checks in NONE and FINISHED, the result word written with the padding, the
pointer and the extended result left as they were). Added where the reference test has no line,
from `Export.cpp`: GetResult with a bad reserved byte while INITIALIZED answers PARAMETER, not
NOT_FINISHED; OpenForPredeterminedContent with a bad list and a null param answers PARAMETER (the
list first); a good address followed by a 256-character one is refused; the refusals leave the
status INITIALIZED; both opens succeed again on a finished dialog; an extended size of 2097 is
refused.

Left out: the unmapped-pointer probes (`test :70, :112, :120-123, :138-142`), which would fault
under Ariel's convention; the cookie, GetEvent, Navigate and SetZoom lines; the notice checks.

- **Control 1**: a GetResult on an initialised, unfinished dialog must refuse with NOT_FINISHED and
  the result check must reject the unwritten buffer (`[web_browser_dialog] control (must fail):
  an unwritten result fails the check ...: seen`).
- **Control 2**: after a good GetResult, one padding bit is flipped; the result check must reject
  it (`... a write past the result word fails the check: seen`).
- **Mutations, run once by hand (2026-11-24)**, each on a copy of the library: the result written
  as 0: 3 bad; a 256-character address accepted: 3 bad; Close answering 0 when not running: 4
  bad; GetResult also writing the padding: 1 bad.

## Open

- No drawn browser: the system UI track's, later, per the class C rule.
- BUSY and Close's success path are unreachable until something enters RUNNING; untested.
- Title E's call sites were not read: which of the two opens it uses, and what it does with the
  cancelled answer.
- The console's answer for an unmapped param, result or address pointer (the reference's
  ARG_NULL / PARAMETER are a host fallback; Ariel faults).
- The open param's layout and any validation the console does on it (`debt :6`: incomplete in the
  reference too).
