# Session signaling, the sign-in dialog, two keycode rules and three copied test blocks: clean-room specification

Status: written 2026-12-22 on `cr-lot4`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of what the audit of 2026-12-22 found still derived from a GPL-2.0-only emulator and in no earlier
spec, libScePad apart (`research/clean-room/pad.md`). It is the whole input of the implementer for
these files. It holds facts only. Section 7 waits for the main session's decision; sections 2 to 5
are written as if every recommendation is taken, and name the item where one applies.

## 0. Rules for the implementer

- Run the cut first, from the repository root, once, **without opening the script**:
  `bash research/clean-room/cuts/lot4.sh` (it serves `pad.md` too). It prints file names and counts
  only and refuses (exit 1, nothing changed) when a file changed since this spec. Tried on a copy
  2026-12-22: exit 0, a second run refused.
- Read: this file; `research/clean-room/README.md`; `research/clean-room/http.md` 3.5 (URI escape);
  what remains of the files after the cut; `system/libs/process.h`, `system/libs/nid_table.c`,
  `system/libs/http2.c`'s section "WebSocket requests", `system/libs/net.c`'s byte-order calls,
  `system/libs/http.c`'s URI escape; `system/test_np_session_signaling.c`,
  `system/test_convert_keycode.c`; `system/Makefile`; RFC 3986; POSIX `htonl`.
- Do **not** read: `private/references/`; `private/license-audit*`; the removed code in any form
  (`git log -p`, `git show`, `git blame`, `git diff` across the cut, an old checkout, another
  worktree's copy); the older notes that describe it step by step:
  `research/libSceNpSessionSignaling-spec.md`, `research/libSceSigninDialog-spec.md`,
  `research/libSceConvertKeycode-spec.md`, `research/libSceHttp2-spec/websocket.md` and
  `tests-and-board.md`, `research/libSceNet-spec/class-b-steps-4-6.md`.
- **Choose a structure, an order and fixtures of your own on purpose** (README, "Lessons").
- Ranks: `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 a title's own calls; 4 a third
  party's console measurement or firmware reading, as an emulator's note reports it; 5 two emulators
  that agree; 6 one alone. Nothing here was measured on a PS5 by the project.
- Every export begins with `ARIEL_CALL` (`ARIEL_CALL_HOT` where named). A null pointer gets the answer
  stated; an unmapped one faults (Ariel's convention).

## 1. The cut

| File | What goes | Lines |
|---|---|---|
| `system/libs/np_session_signaling.c` | the whole file, but its licence line | 190 to 1 |
| `system/libs/signin_dialog.c` | the same | 131 to 1 |
| `system/test_signin_dialog.c` | the same | 152 to 1 |
| `system/libs/convert_keycode.c` | the availability rule and its two uses; the letter exchange | 23, in 4 ranges |
| `system/test_http2.c` | the WebSocket checks' helpers, one case of the fork harness, the checks but the stops | 145, in 5 ranges |
| `system/test_http.c` | the URI escape checks | 44 |
| `system/test_net.c` | the byte-order checks and their helpers | 36 |

Ariel's own and kept: in `test_http2.c` the codes and prototypes, the fork harness and the stop
checks; everything else outside the markers.

## 2. libSceNpSessionSignaling (`system/libs/np_session_signaling.c`; titles A and F)

The model: the NP is offline (the author's decision, 2026-11-07). Contexts exist; no session or
connection ever activates. No callback is ever called.

Codes: NOT_INITIALIZED `0x80553301`, ALREADY_INITIALIZED `0x80553302`, INVALID_ARGUMENT `0x80553303`,
CONTEXT_NOT_FOUND `0x80553308`, GROUP_NOT_FOUND `0x8055330A`, CONNECTION_NOT_FOUND `0x8055330C` (rank 4:
the 13.60 module's checks, disassembly); CONTEXT_LIMIT `0x80553307`, UNAVAILABLE `0x80552D06` (rank 6).

Layouts (x86-64 natural alignment): the init parameter, 40 bytes: user id int32 +0, pool size u64 +8,
affinity u64 +16, priority int32 +24, stack size u64 +32 (rank 4). The context parameter, 56 bytes:
user id int32 +0, then three callback / user-data pointer pairs from +8 (rank 4 for the sizes); only
the user id is read. The session parameter: mode u32 +0, option u32 +4 (rank 6).

Functions (NIDs as bound in `nid_table.c`; the names start with `sceNpSessionSignaling`). "The common
checks" are, in this order (rank 4): before Initialize NOT_INITIALIZED; a null pointer among those
named INVALID_ARGUMENT; a context id that is not live CONTEXT_NOT_FOUND. No output is ever written
except CreateContext2's id.

| Function | Behaviour |
|---|---|
| `Initialize(const void *param)` | already initialised: ALREADY_INITIALIZED; `param` null or its pool size 0: INVALID_ARGUMENT; else initialised with no context, 0. No pool is allocated |
| `Terminate(void)` | before Initialize NOT_INITIALIZED; else every context ends, 0. Initialize works again after it |
| `CreateContext2(const void *param, uint32_t *id)` | before Initialize; either pointer null: INVALID_ARGUMENT; the user already has a live context, or ten contexts are live: CONTEXT_LIMIT, `*id` untouched; else a new id in `*id`, 0 (rank 6; S1, S2). The user id is not validated |
| `DestroyContext(uint32_t id)` | the common checks (no pointer); the context ends, 0 |
| `ActivateSession(uint32_t id, const char *session, uint32_t type, const void *param, uint32_t *group)` | the common checks on `session`, `param`, `group`; then mode 1 with an option not 0, or mode 2 with option 0: INVALID_ARGUMENT (rank 6); else UNAVAILABLE |
| `ActivateUser(uint32_t id, const void *peer, uint32_t *connection)` | the common checks on both pointers; UNAVAILABLE |
| `RequestPrepare(uint32_t id, uint32_t *request)` | the common checks; UNAVAILABLE |
| `Deactivate(uint32_t id, uint32_t group)` | the common checks (no pointer); GROUP_NOT_FOUND |
| `GetConnectionInfo(uint32_t id, uint32_t connection, uint32_t code, void *info)` | the common checks on `info`; CONNECTION_NOT_FOUND. `ARIEL_CALL_HOT` |
| `GetConnectionStatus(uint32_t id, uint32_t connection, int32_t *status, uint32_t *address, uint16_t *port)` | the common checks on `status` only; CONNECTION_NOT_FOUND. `ARIEL_CALL_HOT` |
| `GetLocalNetInfo(uint32_t id, void *info)` | initialisation, `info` null; then UNAVAILABLE **without looking at the id** (rank 6) |

Ids (S1): a counter for the whole run, starting at 1, a value never given twice, also across
Terminate. Any id that is not live is not found: 0, a destroyed one, one from before Terminate. The
calls may come from several threads.

Titles: title A's `PSN.prx` initialises it with a pool of `0x80000` (145 calls in 144
logs) and has never called another function of it on the board; title F imports two.

**Tests** (`system/test_np_session_signaling.c`, Ariel's own, kept): replace the two literal ids and
the literal "unknown" id by the rule (not 0; the second id different from the first; an id never
given). Add: the output untouched on CONTEXT_LIMIT; the eleventh user; an id from before Terminate;
each function's null pointer with a dead id (the pointer first); mode 2 with option 0 and modes 0 and
3; GetConnectionStatus with null address and port. Real mutants, built like the other libraries'
(`-D<NAME>_MUTATION=n`, each required to fail): an id given again after a destroy; the context checked
before the pointers; a second context for one user; Terminate leaving a context live. The file's
present control only repeats a check: drop it.

## 3. libSceSigninDialog (`system/libs/signin_dialog.c`, `system/test_signin_dialog.c`; titles E and F)

The model: class C (`research/import-coverage/table.md`, approved 2026-11-13): no dialog is drawn;
Open finishes at once and the result is "cancelled by the user".

Facts. Status values NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3 (rank 5). The result record is 16
bytes: an int32 result and 12 reserved bytes (rank 5); 1 means cancelled by the user: three retail
titles zero 16 bytes before GetResult and compare the first word with 1 after it (rank 2 through
AnyPS5's note). No source reports a console measurement of this library.

**The codes disagree** (S3). The common dialog's: `0x80B80003` not initialised, `0x80B80004` already
initialised, `0x80B80005` not finished, `0x80B8000D` null argument (AnyPS5, rank 6). The library's own:
`0x81350001` not initialised, `0x81350002` already initialised, `0x81350003` invalid parameter,
`0x81350005` invalid state (shadPS4, for the PS4; KytyPS5 uses the same family, AnyPS5's note says so:
rank 5). Below, NOT_INITIALIZED, ALREADY_INITIALIZED, PARAM_INVALID and INVALID_STATE are the
library's own.

One library-wide status, starting at NONE, safe to read and change from several threads. In every
function the status is checked before the argument (rank 6).

| Function (NID) | Behaviour (rank 6 unless noted) |
|---|---|
| `int sceSigninDialogInitialize(void)` (`mlYGfmqE3fQ`) | NONE becomes INITIALIZED, 0; else ALREADY_INITIALIZED. It does not depend on sceCommonDialogInitialize (no source) |
| `int sceSigninDialogOpen(const void *param)` (`JlpJVoRWv7U`) | NONE: NOT_INITIALIZED; `param` null: PARAM_INVALID, the status unchanged; else the first byte of `param` is read (an unmapped one faults), the status becomes FINISHED, 0; also when it was FINISHED. The parameter's layout is not checked |
| `int sceSigninDialogGetStatus(void)` (`2m077aeC+PA`), `int sceSigninDialogUpdateStatus(void)` (`Bw31liTFT3A`) | the status, NONE before Initialize. `ARIEL_CALL_HOT` |
| `int sceSigninDialogGetResult(void *result)` (`nqG7rqnYw1U`) | NONE: NOT_INITIALIZED; not FINISHED: INVALID_STATE, also with a null `result`; null: PARAM_INVALID; else 16 bytes written, the int32 1 and zeros, 0 |
| `int sceSigninDialogClose(void)` (`M3OkENHcyiU`) | NONE: NOT_INITIALIZED; else the status becomes FINISHED, 0, also without an Open (S4) |
| `int sceSigninDialogTerminate(void)` (`LXlmS6PvJdU`) | NONE: NOT_INITIALIZED; else NONE, 0 |

RUNNING is never entered, so an Open during it has no answer to give.

Titles (the logs): F makes Initialize, Open, UpdateStatus, Terminate (27 runs) and goes on; E makes
Initialize, UpdateStatus, Open, UpdateStatus, GetResult, Terminate (1 run) and goes on. Neither gets an
error code.

**Test, written from nothing.** The old one repeated a GPL test in its order. Use none of its
sequence, fill values, buffer shape or message texts; derive the cases from the table, for example as
one check per function and status (NONE, INITIALIZED, FINISHED by Open, FINISHED by Close) with the
status read after each. It must cover: every cell of that grid, the null argument in each status,
the 16 bytes and guards on both sides, nothing written on a refusal, two full cycles, titles E's and
F's sequences, two threads racing Initialize (one 0, one ALREADY_INITIALIZED). Real mutants: the
result 0; GetResult writing 4 bytes only; the argument checked before the status; Terminate leaving
FINISHED; Open leaving INITIALIZED. `system/Makefile` builds the test from the two files and `check`
runs it.

## 4. libSceConvertKeycode: the availability of keyboard types (`system/libs/convert_keycode.c`; titles E and F)

Only this part is written again; the rest of the file stays.

Facts (rank 4: firmware 13.42's module run natively, not a console; AnyPS5's note). Types 1 to 39
exist, but some depend on what the title is and on the SDK version it was built with:

| Type | PS5 title | PS4 title |
|---|---|---|
| 1 to 30 | always | always |
| 31 to 37 | always | SDK `0x05000000` or later |
| 38 | SDK `0x06000000` or later | SDK `0x10000000` or later |
| 39 | SDK `0x08000000` or later | never |

A type not available answers INVALID_KEYBOARD_TYPE `0x80BC001D`, nothing written. The check comes after
the null output and the range of types, before anything that depends on the key code, in both
`sceConvertKeycodeGetVirtualKeycode` and `sceConvertKeycodeGetCharacter` (the two places where a
marker stands inside a function). In a payload process on a PS5 (firmware 11.60) GetCharacter
answered for types 31, 38 and 39 too (rank 4): whether a title differs is not measured; the table
stays, as the tests require.

The kept functions beside the first marker give both inputs: whether the title is a PS4 one, and its
SDK version from the right field (0 when there is none).

**The letter exchange** (S5). The module exchanges Y and Z on types 2, 3 and 12 for a PS5 SDK below
`0x04000000` or a PS4 SDK below `0x09000000` (rank 4). In Ariel those three types are named stops
before that point, so the old lines could never run. Recommended: write no code there; one comment
where the marker stands states this fact for whoever sources one of those layouts.

**Tests**: `system/test_convert_keycode.c` stands unchanged, its three defective stand-ins included.
Title F passes the type GetImeKeyboardType gives it, 4, always available; title E's call has not been
reached on the board.

## 5. The copied test blocks

For each: no sequence, fixture, literal, sentinel, helper or message of the removed block may be
reused on purpose; the implementer has not seen it, so choose values by the conditions given and say
in a comment why each was chosen. The reviewer compares with the emulator's tests. The functions
`main` calls keep their names and signatures, and each block ends with its real mutants.

### 5.1 `system/test_http2.c`: the WebSocket checks (title E's four calls)

`main` calls `static void ws_checks(int ctx)`, with a context, twice: alone (`test_http2 ws`, for
the five mutants) and at the end of the full run. The kept statements between the last two markers
belong inside it: they use an `int ws` (a live WebSocket request) and an `int plain` (a plain request
of the same template, not sent). Before them the helpers are written again; the fork harness kept
above them needs its case `W_NOSCHEME` back (the marker inside its switch): a create on the template
it is given, valid but for a URL without a scheme.

What the calls do (rank 4 where marked, a PS5 on 13.40: m measured, d read from the module; else
rank 6). VALUE is `0x817B11FE`, ID `0x817B1100`, NOT_CONNECTED `0x817B1065`, SCHEME `0x817B1061`, URL
`0x80433060`:

- `sceHttp2WebSocketCreateRequest(template, url, text, data, close, error, buffer, size, user,
  option)`: any of the four callbacks null, `buffer` null, `size` 0 or `option` not null: VALUE,
  whatever the template and URL, the buffer untouched. Past that the whole buffer is zeroed, also
  when a later check refuses. Then the template (d: before the URL): anything not a live template
  is ID. Then the URL: null URL; empty, or a scheme that is not `ws` or `wss` in any letter case (d)
  SCHEME; no scheme at all, a named stop (exit 7 in the harness). Only the scheme is looked at. Else a
  request id, the next value of the counter every handle shares.
- `...SendTextMessageAsync(id, text, flags, async, option)` and `...SendDataMessageAsync(id, data,
  size, flags, async, option)`: `option` not null or a null message VALUE, before the id (m for the
  null message); then an id that is not a live WebSocket request ID; else NOT_CONNECTED (m). Flags,
  size and `async` are not looked at (d).
- `...CloseAsync(id, status, reason, flags, async, option)`: `option` not null, or a reason with no
  status, VALUE, before the id; then as above.
- A WebSocket request takes settings and headers and is deleted like any request, alone or with its
  template.

The checks must cover: each invalid argument alone, and one together with a bad template; the buffer
in every outcome, over its whole size and with a guard past it, at a size that is not a power of two;
the template before the URL; every scheme class (the two accepted in mixed case, a longer and a
shorter near miss, the HTTP pair); the shared counter with plain requests before and after; the three
message calls on each kind of wrong id (another kind of handle, never given, 0, deleted, owner
deleted) and the arguments before the id for each; flags, size and `async` ignored; a create on a
deleted template. A table of cases is one natural form.

The five mutants of `HTTP2_WS_MUTATION` (`system/libs/http2.c`, kept) must each fail: 1 the buffer not
zeroed, 2 the URL before the template, 3 a message call answering 0, 4 `http` accepted, 5 a
synchronous send not stopped (the kept stop checks see it).

### 5.2 `system/test_http.c`: sceHttpUriEscape

`main` calls `static void uri_escape_tests(void)`: alone (`test_http escape`, for the mutants, before
any context exists) and in the full run. The behaviour is `http.md` 3.5 with its decision D11.

It must cover: every byte value 1 to 255, each expectation derived from the rule in RFC 3986 2.3 and
2.1 (not from a table of characters copied from the library); bytes in a run and between other
characters, not only alone; the count in `require` for each; a room one short and exact, with the
output untouched or a guard past it; a room larger than needed; the size query; an empty text; a
multi-byte UTF-8 text; a null input; `out` and `require` both null; no context needed; an input that
already holds a percent escape (its `%` is escaped again). Do not use the example text of `http.md`
3.5: it is the emulator's test fixture.

The two mutants of `HTTP_URI_MUTATION` (`system/libs/http.c`, kept) must each fail: 1 `/` left as it is, 2
lower-case hexadecimal digits.

### 5.3 `system/test_net.c`: the byte order

`main` calls `static void check_net_byteorder(void)`. The four prototypes above the marker are kept.

`sceNetHtonl`, `sceNetHtons`, `sceNetNtohl`, `sceNetNtohs`: the argument with its bytes reversed (4 or
2 of them), what POSIX's `htonl` family does on a little-endian machine (rank 5). The 16-bit pair
looks only at the low 16 bits of its argument and answers zero-extended (Ariel's choice where the
psABI leaves those bits open). The libSceNet errno cell (`*sceNetErrnoLoc()`) is not touched.

It must cover: agreement with the host's own `htonl` / `htons` / `ntohl` / `ntohs` on values that
together exercise every byte position (one non-zero byte at a time, all bytes different, a pseudo-
random run with a fixed seed); the result's bytes in memory; upper bits set in a 16-bit argument; the
errno cell with a value of your own before and after. Agreement with the host is the oracle, so
expected values need not be written out. Real mutants: `net.c` has none for these calls; add two
builds (no reversal; the upper 16 bits kept) or, if a full extra build of `test_net` is too heavy,
the same two defects as functions passed to the same checker, required to fail. The second form is
accepted here because the checker takes the function under test as its argument.

## 6. Internal contract

- Exports, all bound by name in `nid_table.c` and used by no other file: the 11 functions of section
  2 and the 7 of section 3. `convert_keycode.c` keeps its three exports.
- `np_session_signaling.c` and `signin_dialog.c` need only `process.h`; their tests define `g_ariel`,
  `ariel_thread` and `ariel_stop` themselves, as `test_np_session_signaling.c` shows.
- `system/Makefile` changes only to add mutant builds, their `check` lines and their names in `clean`.
- After the review the main session brings the older notes named in section 0 up to date (they cite
  the removed code and, for S1 and S3, its answers).

## 7. To decide (recommendation first)

- **S1. Context ids.** The old file numbered them by slot: the slot's index over a base, raised by the
  number of slots at each destroy, with a wrap. That is AnyPS5's scheme (rank 6; its note does not say
  whether the module does the same). **Recommend a run-wide counter from 1.** A title passes the id
  back; none of ours has created a context on the board. If a source ever shows the module's values,
  they replace it.
- **S2. The limits** (one context per user, ten in all, `0x80553307`; rank 6). **Recommend keeping
  both**, cited rank 6: Ariel has one user, so the second is never reached and the first refuses only
  a repeated create.
- **S3. The sign-in codes.** `0x80B8xxxx` (one emulator, today's answers) or `0x8135xxxx` (two others).
  By the rank order **recommend `0x8135xxxx`**; "not finished" as INVALID_STATE is an inference from
  the name, said so in a comment. Titles E and F: no code reaches them in their known sequences. The
  three titles of the note compare the result, not a code. If the main session prefers no change,
  only the four values differ.
- **S4. Close without a running dialog.** Today it finishes the dialog and answers 0 (rank 6,
  unmeasured); shadPS4 also answers 0. The web browser dialog refuses instead (`misc.md` 3.2, another
  library). **Recommend keeping 0.** No title in the logs calls it.
- **S5. The Y / Z exchange.** Dead code today. **Recommend leaving it out**, the fact kept in a
  comment. No behaviour changes: types 2, 3 and 12 stop before and after.
- **S6 (outside this cut, for the main session).** `http2.c`'s WebSocket functions, `net.c`'s
  comments and the kept comments in `test_convert_keycode.c` still cite AnyPS5 by line. The audit did
  not rate that code; the citations are true and stay unless the main session wants them reworded.

**Decided 2026-12-22 (main session, under the author's "Prossiga" for approach A):** S1 to S5 as recommended; the commit lists S1 and S3 as visible changes. S6: the kept code's citations are left to the final sweep.
