# libSceNpAuth and libSceNpAuthAuthorizedApp specification (Part III, titles A, C, E, 2026-11-24)

Scope: the 7 functions of libSceNpAuth titles A, C and E import, and libSceNpAuthAuthorizedApp's
one function title E imports. Code: `system/libs/np_auth.c` (one file: GetAuthorizedAppCode looks
its request id up in libSceNpAuth's request table, so the table is shared); board-free checks in
`system/test_np_auth.c` (`make -C system check`).

| Library | NID | Function | Titles |
|---|---|---|---|
| libSceNpAuth | `6bwFkosYRQg` | `sceNpAuthCreateRequest` | E |
| libSceNpAuth | `N+mr7GjTvr8` | `sceNpAuthCreateAsyncRequest` | A, C |
| libSceNpAuth | `H8wG9Bk-nPc` | `sceNpAuthDeleteRequest` | A, C, E |
| libSceNpAuth | `KI4dHLlTNl0` | `sceNpAuthGetAuthorizationCodeV3` | A, C, E |
| libSceNpAuth | `RdsFVsgSpZY` | `sceNpAuthGetIdTokenV3` | A, C |
| libSceNpAuth | `gjSyfzSsDcE` | `sceNpAuthPollAsync` | C |
| libSceNpAuth | `SK-S7daqJSE` | `sceNpAuthWaitAsync` | A |
| libSceNpAuthAuthorizedApp | `IDX0S5EsEh4` | `sceNpAuthGetAuthorizedAppCode` | E |

The NIDs: all 8 are rows of `system/libs/nid_names.tsv` (6 were there; `6bwFkosYRQg` and
`IDX0S5EsEh4` were added), where `test_nid` recomputes each from its name with
`system/libs/nid.c`'s computation: 1626 rows, 0 wrong; `check_nids.py` checks the 8
`nid_table.c` rows the same way. The NID / name / title triples are the rows of
`private/coverage/unbound-titleE.tsv:41-44` and `private/coverage/unbound.tsv:297-302`.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceNpAuth/Export.cpp:14-176`, its declarations
  `core/libs/prx/libSceNpAuth/include/Api.hpp:7-20`, the parameter layout in
  `core/libs/SceTypes.hpp:1061-1074`, its tests `core/libs/tests/GuestNpAuth.cpp:1-203` and
  `core/libs/tests/GuestNpAuthAuthorizedAppCode.cpp:1-73`, its note
  `docs/dev/debt/libSceNpAuth.md:5-13`.
- AnyPS5 `6c1efc7`, the same paths ("6c1efc7" below).
- Ariel's offline state: `system/libs/np_manager.c:3-12` (no PSN account, signed out, the author,
  2026-11-07), NP_ERROR_SIGNED_OUT `0x80550006` (`:20`).

Which AnyPS5 is newer: `5e58891` (`research/libSceSigninDialog-spec.md`). Ariel follows it.

## The model and the rule

NP authentication asks PSN, for a signed-in user, for an authorization code or an ID token that a
title hands to its own or a partner's server. A request is a handle the title creates, uses once,
and deletes; asynchronous requests are polled or waited on.

Class B (`research/import-coverage/table.md:38`, `functions-class-b.md:81-83`; for
GetAuthorizedAppCode, the author on 2026-11-24, `research/import-coverage/status.md:9-11`): the
user has no PSN account and is signed out, as libSceNpManager already tells the title. Every call
that would reach PSN answers SCE_NP_ERROR_SIGNED_OUT `0x80550006`, the code the references give for that
state (`Export.cpp:15`, `np_manager.c:20`; evidence level 3, unmeasured on the console). Nothing answers success: no code, token or issuer id is
ever written. There is no "connected" mode.

## Facts used

- Errors: NP_AUTH INVALID_ARGUMENT `0x80550301`, ABORTED `0x80550304`, REQUEST_NOT_FOUND
  `0x80550306`, INVALID_ID `0x80550307`, NP SIGNED_OUT `0x80550006` (`Export.cpp:14-18`); the poll
  answers FINISHED 0, RUNNING 1 (`:19-20`). `0x80550302` for a wrong parameter size is a bare
  literal at `Export.cpp:80`; the test names it `invalidSize`
  (`GuestNpAuthAuthorizedAppCode.cpp:14`).
- The request record: `isAsync`, `processed`, `aborted`, `polled`, `result` (SIGNED_OUT at
  creation), retry and timeouts (`Export.cpp:24-32`).
- The table: ids from 1, one more per request (`:36`, `:39`), never reused; a map from id to
  record under one mutex (`:34-35`).
- `NpAuthAuthorizedAppCodeParameter`, 40 bytes: `{ u64 size; i32 userId; const NpAuthClientId
  *clientId; const char *scope; u32 option }`, `clientId` at 16, `scope` at 24, `option` at 32
  (`SceTypes.hpp:1063-1074`; the same lines in `6c1efc7`). The client id is an opaque record the
  firmware copies as 136 bytes (`debt :13`); Ariel does not read it.

The parameter layout is `_Static_assert`ed in the library; the test asserts its size.

## Per function

| Function | Behaviour, in check order | Source |
|---|---|---|
| `CreateRequest()` | a new synchronous record; its id | `Export.cpp:38-43, :62-64` |
| `CreateAsyncRequest(param)` | a new asynchronous record; its id; `param` is not read | `:57-60` |
| `DeleteRequest(id)` | the record removed; an unknown id is 0 too | `:66-70` |
| `GetAuthorizationCodeV3(id, param, code, issuerId)` | param or code null: INVALID_ARGUMENT; unknown id: REQUEST_NOT_FOUND; already processed: INVALID_ARGUMENT; then processed; asynchronous: the result SIGNED_OUT stored, 0; synchronous: SIGNED_OUT. `issuerId` may be null and is never written | `:88-104` |
| `GetIdTokenV3(id, param, token)` | the same, without an issuer id | `:106-121` |
| `PollAsync(id, result)` | result null: INVALID_ARGUMENT; unknown id: REQUEST_NOT_FOUND; synchronous or unprocessed: INVALID_ID; the first poll of a processed request: RUNNING (1), the result not written; every later one: the stored result written, 0 | `:131-147` |
| `WaitAsync(id, result)` | as PollAsync, without the first RUNNING: the stored result written, 0 | `:164-176` |
| `GetAuthorizedAppCode(id, param, code, issuerId, authorizationRequired)` | param, code or authorizationRequired null: INVALID_ARGUMENT; size not 40: `0x80550302`; userId -1, clientId null, scope null, or option above 1: INVALID_ARGUMENT; unknown id: REQUEST_NOT_FOUND; then SIGNED_OUT with no output written; the record is not touched (not marked processed) | `:72-86` (offline at `:84`), `debt :13` |

The userId: GetAuthorizedAppCode refuses only -1 (`:81`), as the reference does; it does not ask
the user service. The request ids are 32-bit `int`; the reference's atomic counter wraps to
negative ids after `INT_MAX` requests. Ariel stops there with a named stop (`[stop] libSceNpAuth:
request ids past INT_MAX ...`): the console's answer is not known.

Storage: the reference keeps an `unordered_map`; Ariel keeps a growable array sorted by id (ids are
taken under the lock, so appends stay sorted), found by binary search, deleted by moving the tail.
No capacity bound: the reference has none. Out of host memory is a named stop. One mutex guards
the table, as the reference's (`:34`); the poll is logged as a hot call (a title polls in a loop,
`debt :5`).

## Unreachable branches

`sceNpAuthAbortRequest` (`Export.cpp:49-55`) is imported by no title Ariel has (neither coverage
table lists it), so no request can be aborted. The record's `aborted` flag (`:27`) and the getters'
ABORTED branches (`:95-97`, `:112-114`) would be dead code: they are left out and come with
AbortRequest when a title imports it (the reference's note, `debt :5`, says a title calls it after
its 41st poll still answers RUNNING). Likewise
`sceNpAuthSetTimeout` and the record's retry and timeouts (`:30-31`, `:149-162`), and the non-V3
and A getters (`:123-129`, `:178-184`), which forward to V3.

## Guest pointers

Ariel's convention (`random.c`, `kernel_process.c`, `signin_dialog.c`,
`np_auth_authorized_app_dialog.c`): an unmapped pointer is not detected; the title faults. A null
pointer answers as the reference answers (INVALID_ARGUMENT everywhere here). The reference's
probes (`Export.cpp:77`, `:145`, `:174`) are its host-safety fallback (`debt :7`, `:13`).

## 6c1efc7

`diff` of the two trees: `Api.hpp`, `GuestNpAuth.cpp` and `SceTypes.hpp:1061-1074` are identical;
`Export.cpp` differs only in GetAuthorizedAppCode.

| Point | `6c1efc7` | `5e58891` | Why it changed, and what Ariel takes |
|---|---|---|---|
| The parameter | read in place (`Export.cpp:73-74`) | copied in through a probe, unreadable: INVALID_ARGUMENT, `errno` kept (`:75-79`) | a host-safety change (`debt :13`, "defensive host-safety fallback, console unmeasured"). Ariel reads in place (an unmapped one faults); the same checks in the same order |
| A valid call | throws "authorization backend is not implemented" (`:76`) | with the host marked disconnected: SIGNED_OUT, nothing written (`:84`); otherwise the same throw (`:85`) | `5e58891` adds the offline answer, "matching the earlier offline result in #4218" (`debt :13`). Ariel is always offline: SIGNED_OUT |
| The test | no unmapped probe, no offline block | adds the `0x10` probe with `errno` (`GuestNpAuthAuthorizedAppCode.cpp:23-25`) and the offline block (`:59-72`) | Ariel mirrors the offline block, not the probe |
| The note | valid calls throw (`debt :13`) | the offline answer and the probe fallback (`debt :13`) | follows the code |

## Tests

`system/test_np_auth.c` follows the two reference tests in their order.

From `GuestNpAuth.cpp`: an unstarted request (sync and async) answers INVALID_ID to Poll and Wait
three times and leaves the result alone (`:14-24`, without the abort); ids increase (`:58-66`);
Poll and Wait on an unprocessed async request (`:86-89`); GetAuthorizedAppCode with every pointer
null (`:91`); the IdTokenV3 null cases, SIGNED_OUT, then INVALID_ARGUMENT a second time
(`:96-101`); the same for AuthorizationCodeV3 (`:105-109`); an async IdTokenV3 answering 0, the
first poll RUNNING with the result untouched, later polls and waits SIGNED_OUT (`:111-127`); an
async AuthorizationCodeV3 then Wait (`:129-133`); unknown ids (`:135-143`); null result pointers
and INVALID_ID for a sync request (`:146-151`); a deleted request is not found (`:197-199`).

From `GuestNpAuthAuthorizedAppCode.cpp`: param null (`:22`); size 39 (`:26-27`); code null and
authorizationRequired null (`:29-30`); option 2, userId -1 (`:31-35`); request 0 not found
(`:36-37`); a valid call on a live request answers as the offline block, with every output
untouched (`:38-47` as `:70-71`); clientId null, scope null (`:48-52`); delete, not found, delete
again, delete -1 (`:54-57`); the offline block (`:65-72`).

Added from `Export.cpp`: the first id is 1 and a deleted id is not reused (`:36`, `:39`); the code,
token and issuer id are never written (`:88-121`); a null issuer id is accepted (`:89`); a null
check comes before the lookup (`:90-93`); Wait does not count as the first poll (`:139`); deleting
one request leaves the others; in GetAuthorizedAppCode the size comes before the userId and the
null outputs before the size (`:74-81`), option 1 and any userId but -1 are accepted (`:81`), and
the request is still unprocessed afterwards (`:72-86`); 8 threads create 500 requests each at once
(every id unique, above the last, contiguous), then 8 threads delete them all (none left, the one
before them stays).

Left out, with the reason: the unmapped-pointer probes (`GuestNpAuth.cpp:123-124`,
`GuestNpAuthAuthorizedAppCode.cpp:23-25`), which fault under Ariel's convention; every line that
uses AbortRequest, SetTimeout or the non-V3 / A getters, which no title imports (`GuestNpAuth.cpp:26-47`,
`:73-84`, `:93-95`, `:103-104`, `:136`, `:138`, `:144`, `:153-195`, `:200`); where those getters'
lines carry a case of their own (a second call refused, issuer null accepted), it is checked
through V3, which they forward to. The "backend not implemented" throw
(`GuestNpAuthAuthorizedAppCode.cpp:38-47`) has no counterpart: Ariel is always offline.
113 checks, 0 bad.

Controls:

- **The checker** (in the test): one byte of the code buffer changed must fail the "untouched"
  check (`[np_auth] control (must fail): ... seen`).
- **The library** (in `make -C system check`): the test is built again against `np_auth.c` with
  `NP_AUTH_MUTATION` 1..5 (`test_np_auth_m1..5`), each breaking one answer; the check requires each
  to exit non-zero with at least one `[bad]` line. 1: a synchronous getter returns 0 instead of
  SIGNED_OUT (the false-positive stub): 3 bad. 2: GetAuthorizedAppCode writes the code and
  authorizationRequired: 2 bad. 3: DeleteRequest keeps the record: 4 bad. 4: a processed request
  is processed again: 4 bad. 5: the first poll does not answer RUNNING: 4 bad.
- Not controlled: the mutex. Removing it would make the many-thread case fail only sometimes, so
  no mutation stands for it.

## Open questions

- The console's answers are unmeasured; the reference's are emulator behaviour copied from a PS4
  emulator (`debt :5`, `:7`).
- Whether the console's CreateAsyncRequest checks its parameter's size (0x18 in the titles the
  reference read, `debt :5`); neither tree reads it.
- The console's answer once request ids pass `INT_MAX` (Ariel stops).
- The console's answer for an unmapped param, code, token or result pointer (the reference's
  INVALID_ARGUMENT is a host fallback; Ariel faults).
- Titles A, C and E's call sites were not read: what each does with SIGNED_OUT (the reference's
  note says three other titles treat any negative result as a failure, `debt :5`).
- AbortRequest, SetTimeout and the non-V3 / A getters, when a title imports them.
