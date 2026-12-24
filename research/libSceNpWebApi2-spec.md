# libSceNpWebApi2 specification (Part III step 5, 2026-11-07)

Scope: the libSceNpWebApi2 functions title A calls, as Ariel supplies them
(`system/libs/np_web_api2.c`). Title A's `PSN.prx` imports 14 libSceNpWebApi2 functions (user
contexts, push events, requests); it calls `sceNpWebApi2Initialize` in its initialisation
(`PSN.prx+0x2ed4d`).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for Initialize and CreateUserContext; the push-event lot has two emulators, AnyPS5 and
shadPS4 (a PS4 emulator), and where they disagree the run stops ("Push events").

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpWebApi2/Export.cpp`, its note `docs/dev/debt/libSceNpWebApi2.md`). Kyty
`4733b7e` has none of these functions. For the push-event lot (below) also **shadPS4** `4788f0b`
(a PS4 emulator: `src/core/libraries/np/np_web_api2/`, the error names in
`src/core/libraries/np/np_error.h:546-574`). Nothing here was measured on a PS5 by this project.

The NP is offline and the user signed out (the author's decisions, 2026-11-07 and 2026-11-10):
what a title creates locally works; nothing reaches a network, and no push event ever arrives.

## sceNpWebApi2Initialize

- `int f(int libHttpCtxId, size_t poolSize)`: a web API library context with a memory pool over a
  libSceHttp2 context. Ids count up from 1, shared with the library's other handles (Export.cpp:20,
  :29-34, :118-121); nothing is checked. Ariel keeps the number, the pool size and the HTTP/2
  context; a 17th live library context stops the run (until 2026-11-13 the bound counted every id
  of the shared counter, so a library context made after 16 ids of any kind stopped: C5).
  Requests will answer as offline when the title
  reaches them.

## sceNpWebApi2CreateUserContext

- NID `sk54bi6FtYM`. `int f(int libCtxId, SceUserServiceUserId userId)`: a user context on a
  library context (AnyPS5 Export.cpp:87-91): the next id of the same counter; AnyPS5 checks
  nothing. Ariel keeps the library context and the user; an unknown library context (or an id
  that is not a library context) stops the run, since the console's answer is not known.
- **Title A** (`PSN.prx+0x2ef57`, in its main loop): `(1, 0x10000000)`, its library context and
  its initial user.

## Push events, user context and library teardown (2026-11-11, title C)

Title C's online module creates a push handle right after its library context
(`eboot.bin+0x67f9a5a..0x67f9a6c`: `Initialize`, then `PushEventCreateHandle(libCtxId)`); it
stores the result without checking it. Its other push-event calls (filters, callbacks, the push
context path at `+0x67be831..0x67be879`: register the push context callback, create the push
context, start it, a negative result logged) and its teardown (`+0x67fa34d` delete the user
context, `+0x67fa428` terminate) are read from the call sites, not yet reached on the board.

The error codes, by shadPS4's names (the values AnyPS5 uses agree; AnyPS5 calls 0x80553404
`INVALID_CONTEXT` and 0x8055340D `INVALID_HANDLE`): 0x80553402 `INVALID_ARGUMENT`, 0x80553404
`LIB_CONTEXT_NOT_FOUND`, 0x8055340D `HANDLE_NOT_FOUND`. AnyPS5's `UNAVAILABLE` 0x80553406 is
`REQUEST_NOT_FOUND` in shadPS4's table and in title E's (since 2026-12-01 Ariel answers it for an
unknown request: "Requests and push contexts").

Every object takes the next id of the library's one counter (AnyPS5 Export.cpp:20). shadPS4
counts each kind on its own and packs the library context into a user context id
(`id << 16`, PS4); not followed (the PS5 emulator's way, as for the other WebApi2 ids).

| Function (NID) | Ariel | Sources |
|---|---|---|
| `PushEventCreateHandle(lib)` (`WV1GwM32NgY`) | an unknown library context: 0x80553404; else a new id | both check the context |
| `PushEventDeleteHandle(lib, handle)` (`fIATVMo4Y1w`) | 0x80553404 for an unknown context, 0x8055340D for a handle that is not that context's; else 0. Its filters stay | both |
| `PushEventCreateFilter(lib, handle, service, label, params, count)` (`MsaFhR+lPE4`) | a new id; parameters not kept. A null / empty parameter list, an unknown context or a handle not of that context: stop | AnyPS5 checks nothing; shadPS4 refuses them (0x80553402, 0x8055340D) |
| `PushEventDeleteFilter(lib, filter)` (`KJdPcOGmK58`) | 0; an unknown pair: stop | AnyPS5 0 for any; shadPS4 0x8055340B |
| `PushEventRegisterCallback(user, filter, cb, arg)` (`fY3QqeNkF8k`), `...RegisterPushContextCallback` (`lxtHJMwBsaU`) | a null callback: 0x80553402 before any id is looked at; else a new id, the callback kept and never called. A filter of another library context, or an unknown user context or filter: stop | null check in both (AnyPS5's note: firmware 13.42's module in an emulator); shadPS4 checks the ids |
| `PushEventUnregisterCallback(user, cb)` (`hOnIlcGrO6g`), `...UnregisterPushContextCallback` (`PmyrbbJSFz0`) | 0; an unknown pair, or a callback of the other kind: stop | AnyPS5 0 for any; shadPS4 0x8055340C |
| `DeleteUserContext(user)` (`9X9+cneTGUU`) | 0, its callbacks with it; an unknown id: stop | AnyPS5 0 for any; shadPS4 0x80553405 |
| `Terminate(lib)` (`bEvXpcEk200`) | an unknown context: 0x80553404; else 0, with every user context, callback, handle and filter it owns | both check; both drop the handles, shadPS4 also the user contexts and filters |

The push context functions (`PushEventCreatePushContext`, `PushEventStartPushContextCallback`,
`PushEventDeletePushContext`), left in the trap until 2026-12-01, are in "Requests and push
contexts" below: the create answers `NOT_SIGNED_IN` (the user is signed out), and Start / Delete
of a non-null id stop, since no push context can exist. The callbacks' prototypes are not known;
none is ever called.

## Requests and push contexts (2026-12-01, title E)

Title E imports the request lot and the push-context lot. The model is the author's: the user has
no PSN account and is signed out, and nothing reaches a network. What a title creates locally (a
request) works; anything that would reach PSN (a send, a push context) answers `NOT_SIGNED_IN`.

Sources: **title E's own error-name table** (rank 2, Sony's code in the author's dump: its
`eboot.bin` logs every 0x80553401..0x8055341c result by SCE name through a jump table at
`0xda91d2c`, checker at `0xb64a6e0`), its call sites, and its shipped `libSceNpCppWebApi.prx`
(Sony's wrapper; shipped, not loaded by title E). **shadPS4** `8317cf4` (a PS4 emulator, level
3: `np_error.h`, `np_web_api2_internal.cpp`) and **AnyPS5** `1891347` (a PS5 emulator, level 3,
the newest: `core/libs/prx/libSceNpWebApi2/Export.cpp`; its ids from one counter as in
`6c1efc7` and `5e58891`, `Export.cpp:93` in `5e58891`). Where AnyPS5 cites its note ("firmware
13.42's module read in disassembly", rank 4) it is said.

Error codes (title E's names; shadPS4 `np_error.h:552-553` uses the same): 0x80553402
`INVALID_ARGUMENT`, 0x80553405 `USER_CONTEXT_NOT_FOUND`, 0x80553406 `REQUEST_NOT_FOUND`,
0x80553407 `NOT_SIGNED_IN`, 0x80553408 `INVALID_CONTENT_PARAMETER`. Title E's table also names
01 `OUT_OF_MEMORY`, 03 `INVALID_LIB_CONTEXT_ID`, 04 `LIB_CONTEXT_NOT_FOUND`, 09 `ABORTED`, 0a
`USER_CONTEXT_ALREADY_EXIST`, 0d `HANDLE_NOT_FOUND`, 1a `AFTER_SEND`, 1b `TIMEOUT`, 1c
`PUSH_CONTEXT_NOT_FOUND`; Ariel answers none of these from this lot.

**Disagreement, recorded** (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): what a send
of a signed-out user answers.

| Reading | Source | Value |
|---|---|---|
| `NOT_SIGNED_IN` when not signed in | shadPS4 `8317cf4` `np_web_api2_internal.cpp:716-771` (sendRequest) | 0x80553407 |
| "UNAVAILABLE" from SendRequest, ReadData, GetHttpResponseHeaderValue(Length), PushEventCreatePushContext | AnyPS5 `1891347` `Export.cpp:22`, `:269-281`, `:353-365`, `:376-379` | 0x80553406 |
| 0x80553406 is `REQUEST_NOT_FOUND`, 0x80553407 `NOT_SIGNED_IN` | title E's error-name table (rank 2); AnyPS5's own table (`Export.cpp:25`) names 0x80553406 the same | |

Rank 2 decided: AnyPS5's 0x80553406 is, by Sony's name, "request not found", which is not what
happens to a request a signed-out user sends; Ariel answers `NOT_SIGNED_IN` 0x80553407 in
shadPS4's place. Title E (`eboot.bin 0xb624a24`) logs any negative send result other than the
0x82xxxxxx class by name and turns it into a generic failure, no retry, so either value takes
the same path in title E.

Requests live in Ariel's own table of 64 live slots, keyed by their 64-bit id; the id is the
next value of the library's one shared counter. A request does not use the per-id table of the
other objects (1024 ids for the whole run), so a title that creates one request per web call
does not run out; once requests push the counter past 1024, a new object of another kind
(library or user context, handle, filter, callback) stops the run naming Ariel's limit, and up
to that point it takes its in-range id as before. A 65th live request stops the run naming
Ariel's limit (the console's is not known); a deleted request frees its slot.

| Function (NID) | Ariel, checks in order | Sources |
|---|---|---|
| `CreateRequest(user, apiGroup, path, method, contentParameter, *requestId)` (`3EI-OSJ65Xc`) | a null `apiGroup`, `path` or `method`: 0x80553402; a `contentParameter` (`{u64 contentLength @0; const char *contentType @8}`) with a length and a null type: 0x80553408; a null `requestId`: stop; a user context that is not a live user context of Ariel's: 0x80553405; else the next id of the counter written as int64, 0. The strings are not kept | both emulators for the first two (AnyPS5's note: firmware 13.42, rank 4) and the user context (AnyPS5 `Export.cpp:88-90`, shadPS4 `np_web_api2_internal.cpp:583-596`); a null `requestId`: AnyPS5 0x80553402, shadPS4 succeeds without writing (disagree; title E never passes null) |
| `AddHttpRequestHeader(req, name, value)` (`egOOvrnF6mI`) | a null `name` or `value`: 0x80553402; an unknown request: 0x80553406; a request already sent: stop; else 0, the header not kept | both for the first two; after a send shadPS4 `AFTER_SEND` 0x8055341a, AnyPS5 accepts (disagree) |
| `SendRequest(req, data, size, responseInfoOption)` (`lQOCF84lvzw`) | an unknown request: 0x80553406; else the request marked sent, 0x80553407; `responseInfoOption` not written | shadPS4 for the unknown request; the answer: the disagreement above |
| `ReadData(req, data, size)` (`OOY9+ObfKec`) | a null `data` or size 0: 0x80553402; an unknown request: 0x80553406; a known one (it has no response): stop | argument checks as shadPS4; a request with no response: AnyPS5 0x80553406, shadPS4 reads its own state (disagree) |
| `GetHttpResponseHeaderValueLength(req, name, *len)` (`HwP3aM+c85c`) | a null `name` or `len`: 0x80553402; unknown: 0x80553406; known: stop | as ReadData |
| `GetHttpResponseHeaderValue(req, name, value, size)` (`hksbskNToEA`) | a null `name` or `value`, or size 0: 0x80553402; unknown: 0x80553406; known: stop | as ReadData |
| `AbortRequest(req)` (`zpiPsH7dbFQ`) | unknown: 0x80553406; else 0, the request marked aborted and kept until deleted | both; title E's `libSceNpCppWebApi.prx` compares Abort's result with 0x80553406 at 55 sites and maps it to success (the request is already gone) |
| `DeleteRequest(req)` (`vvzWO-DvG1s`) | unknown: 0x80553406; else the request freed, 0 | AnyPS5 `1891347` `Export.cpp:250-258`, shadPS4 |
| `PushEventCreatePushContext(user, *pushCtxId)` (`NNVf18SlbT8`) | a null id: 0x80553402; an unknown user context: 0x80553405; else 0x80553407, the 37 bytes not written | both for null; shadPS4 `np_web_api2_internal.cpp:353-370` for the user context; then AnyPS5 0x80553406, shadPS4 succeeds with a local id (disagree). Neither source answers 0x80553407 here: rank 2 (title E's table) gives the code's name, and Ariel's reading picks it because a push context is a PSN registration, which a signed-out user cannot make; title E accepts any negative (`0xb64b71f`) |
| `PushEventStartPushContextCallback(user, pushCtxId)` (`AAj9X+4aGYA`), `PushEventDeletePushContext(user, pushCtxId)` (`QafxeZM3WK4`) | a null id: 0x80553402; any other: stop (no push context can exist, every create refuses) | both for null; then shadPS4 `PUSH_CONTEXT_NOT_FOUND` 0x8055341c, AnyPS5 0 (disagree) |

`DeleteUserContext` now also frees the requests of the user context, and `Terminate` those of
every user context of the library context it ends.

**Title E** (its call sites, read in disassembly): `CreateRequest` with
`&{len, "application/json; charset=utf-8"}` (`eboot.bin 0xb624896` and 10 copies); an id is
valid only when > 0, signed (`0xb623da8`, `0xb623f63`); headers added in a loop (`0xb6249d4`);
`SendRequest` with `responseInfoOption` 0 (`0xb624a24`); `ReadData` only after a send >= 0 and
the response header pair only after a 0x82xxxxxx send error, so offline it never reaches them.
Its push context (`0xb64b71f`): 37 bytes zeroed first, `Start` skipped on any negative create,
the empty id kept, `Delete` only when the id's first byte is non-zero, so offline it calls
neither `Start` nor `Delete`.

## Test (`system/test_net.c`, 21 checks for the network initialisers, in `make -C system check`)

The first library context is 1, the next 2; a user context takes the next id of the same
counter (3), a library context after it 4. A user context on an unknown id or on a user context
stops; the control, library context 2, does not. Control: a refused call's answer must not pass
a check that wants an id.

Push-event lot (+40, `test_net` 131): handle, filter and callback ids follow the counter (6, 7,
8, 9: refused calls use none); a null callback is refused before an unknown id is looked at;
delete-handle answers for another context, an unknown context, a filter id and a second delete;
filters with no parameter, on another context's handle or on a deleted handle stop; unregistering
the wrong kind, on another user context or twice stops; terminating context 4 takes its handle,
user context and callback, and leaves context 1's. Controls: the same calls on the right ids do
not stop (a filter on its own handle, a callback with its own filter, an unregister of the right
kind, delete of a live user context, context 1's callback after context 4 went).

Requests and push contexts (+78, `test_net` 702 to 780; also run alone as `test_net webapi2`):
request ids follow the shared counter and are > 0; CreateRequest's order (a null string before
a bad content parameter before an unknown user context; a library context id is not a user
context; refusals write and use no id); a length with no type is refused, length 0 with no type
is not (control); a null `requestId` stops (control: a pointer does not); header null checks
before the id, a header after the send stops (control: on an unsent request it does not); send
answers 0x80553407, an unknown or deleted request 0x80553406; abort keeps the request, a second
delete answers 0x80553406; the response calls refuse null arguments, answer 0x80553406 for an
unknown request and stop on a known one (control: an unknown one in a fork does not stop); the
push context create (null, unknown user, then 0x80553407 with 40 bytes untouched), Start and
Delete (null 0x80553402, else stop; control: null in a fork does not stop); a deleted user
context and a terminated library context take their requests (controls: live before, a request
of library context 1 outlives them); 64 live requests do not stop, a 65th does, a deleted slot
is taken again; requests made and deleted past id 1024 work, a user context takes 1024 and the
next one (after request 1025) stops naming Ariel's limit. Library controls in `make -C system
check` (`WEBAPI2_MUTATION` 1..4, each must fail): a send answers 0x80553406 (3 bad);
CreateRequest skips the user-context check (6 bad); a deleted user context keeps its requests
(5 bad); DeleteRequest does not free its slot (6 bad).

## On the board

- `20261107-203606-system` (`run-a`): PSN.prx creates pool 1 (`"WebApiUserProfile"`, 0x4000 bytes),
  SSL context 1 (0x60000), HTTP/2 context 1 (0x80000, one request) and web API library context 1
  (0x80000); its `libSceNpCppWebApi.prx` maps 0x80000 bytes of flexible memory and initialises
  libSceJson2, then the title stops at libSceNpGameIntent `sceNpGameIntentInitialize` from
  `PSN.prx+0x5ff1`.
- `20261108-081035-system` (`run-a`): user context 2 on library context 1 for user `0x10000000`;
  the title reads its account id, creates its Universal Data System and Trophy2 contexts and
  handles, reads the pad and the mouse, and stops at libSceNpTrophy2 `sceNpTrophy2GetTrophyInfo`
  (Ariel does not read the title's trophy data yet).
- `20261111-115305-system` (`run-c`, 1 s): title C's library context 1 (pool 0x100000, HTTP/2
  context 3) and push handle 2 on it. None of the lot's other nine functions was called; C goes
  on through its online module and stops at libSceVoiceQoS `sceVoiceQoSInit`
  (`eboot.bin+0x6802b05`).
