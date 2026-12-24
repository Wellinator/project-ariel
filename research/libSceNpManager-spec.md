# libSceNpManager specification: offline (Part III, 2026-11-07)

Status: **offline**, by the author's decision (2026-11-07: "the closest to the PS5, answer as
offline"). The console has this state itself: a user who never signed up for PSN, or a console
with no network. A title sees what such a console shows it: signed out, PSN unreachable, no
account id, no country. Code: `system/libs/np_manager.c`; board-free checks in
`system/test_user` (the NP section).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, one
emulator alone (AnyPS5), for every answer here but `sceNpGetState`, where Kyty agrees (rank 5), and
the request rules of 2026-12-03 (title F, below: rank 4 where so marked); that
includes the `PSN.prx` answers, `sceNpNotifyPremiumFeature` 0 and the Premium callback never called.
Open: none is measured; a console's answers to the same calls signed out would settle them.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied: AnyPS5 `6c1efc7`
`core/libs/prx/libSceNpManager/Export.cpp:18-37` (error codes, state values) and `:932-968` (the
four functions below), `docs/dev/debt/libSceNpManager.md` (no console measurement for these four);
Kyty `4733b7e` `source/emulator/src/Network.cpp:1658-1669` (`sceNpGetState` writes 1, "signed
out"). Nothing here was run on a PS5.

## What the titles import

- **Title A's executable, 4 functions, implemented now:**

| Function | NID | Ariel (offline) |
|---|---|---|
| sceNpGetState | `eQH7nWPcAgc` | null -> INVALID_ARGUMENT; `*state = 1` (SIGNED_OUT); 0 |
| sceNpGetNpReachabilityState | `e-ZuhGEoeC4` | null -> INVALID_ARGUMENT; `*state = 0` (UNAVAILABLE); 0 |
| sceNpGetAccountIdA | `rbknaUjpqWo` | SIGNED_OUT, nothing written (AnyPS5 checks no argument) |
| sceNpGetAccountCountryA | `JT+t00a3TxA` | null -> INVALID_ARGUMENT; else SIGNED_OUT, nothing written |

- **Title A's `Media/Plugins/PSN.prx`** (Unity's PSN plugin), 13 functions, all named by
  `ps5scan names` against AnyPS5's identifiers: `sceNpGetAccountIdA` and `sceNpCheckCallback`,
  `sceNpCheckPremium`, `sceNpCreateRequest`, `sceNpDeleteRequest`, `sceNpHasSignedUp`,
  `sceNpNotifyPremiumFeature`, `sceNpRegisterNpReachabilityStateCallback`,
  `sceNpRegisterPremiumEventCallback`, `sceNpRegisterStateCallbackA`,
  `sceNpUnregisterNpReachabilityStateCallback`, `sceNpUnregisterPremiumEventCallback`,
  `sceNpUnregisterStateCallbackA`. Implemented since 2026-11-07 (`np_manager.c`, the
  test in `test_user.c`), AnyPS5's offline model (its notes cite shadPS4 and a disassembly reading
  for the callback rules, none measured on a console):

| Function | Answer |
|---|---|
| sceNpRegisterStateCallbackA | null -> INVALID_ARGUMENT; the same callback twice -> CALLBACK_ALREADY_REGISTERED; 8 slots (CALLBACK_MAX); the id is slot + 1; the callback becomes pending |
| sceNpUnregisterStateCallbackA | an id outside 1..8 -> INVALID_ID; an empty slot -> CALLBACK_NOT_REGISTERED |
| sceNpCheckCallback | each pending state callback is called once, on the caller's thread, with the initial user `0x10000000` and SIGNED_OUT; 0 |
| sceNpRegister / UnregisterNpReachabilityStateCallback | one at a time (ALREADY / NOT_REGISTERED); never called, reachability stays UNAVAILABLE |
| sceNpCreateRequest / DeleteRequest | since 2026-12-03 (title F, below): one pool with the async requests, ids from `0x20000001`, a 33rd live request REQUEST_MAX, Delete of id 0 or less INVALID_ARGUMENT; an unknown id -> REQUEST_NOT_FOUND (until then: ids from 1, a stop past 64 live) |
| sceNpCheckPremium | SIGNED_OUT |
| sceNpSetNpTitleId (title D, 2026-11-22; `Ec63y59l9tw`, named in Kyty `LibNet.cpp:152`) | 0. The title passes its NP title id (16 bytes) and the 128-byte secret of `sce_sys/nptitle.dat`; nothing is sent, and signed out nothing uses them, so they are not kept (AnyPS5 `6c1efc7` `Export.cpp:1076-1080`, Kyty `Network.cpp:1510-1521`). A null pointer stops the run: no source gives its code |
| sceNpNotifyPremiumFeature | 0 |
| sceNpRegisterPremiumEventCallback | null -> INVALID_ARGUMENT, else 0, never called; Unregister 0 |
| sceNpHasSignedUp | null -> INVALID_ARGUMENT; `false`; 0 |

- **Title B:** none.
- **Title E** (2026-11-25), one more row, NID `KfGZg2y73oM`:

| Function | Answer |
|---|---|
| sceNpCheckNpReachability(int request, user) | SIGNED_OUT `0x80550006`; neither the request nor the user is read, so an unknown or deleted request answers the same |

  Source: AnyPS5 `5e58891` `Export.cpp:907-911` (`6c1efc7` `:837-841`, the same code) and its
  note `docs/dev/debt/libSceNpManager.md:208` (`6c1efc7` `:183`): the calls give the answers of a
  user without a PSN sign-in, and no console was measured. Rank 6. The note records that shadPS4
  (PS4) and KytyPS5 look the request up first, and fpPS4 (PS4) answers 0; neither is followed:
  AnyPS5's answer is the one consistent with this library's offline model (`sceNpCheckPremium`
  answers SIGNED_OUT without reading its request either). Whether a console checks the request
  before the account is not known.
  Title E's call (`eboot.bin+0x49946a0`, read statically): `sceNpCheckNpReachability(request,
  user)` with a request it created; it stores "reachable" as the answer being 0 and goes on
  either way (`+0x49946a5`), so it sees PSN unreachable. Test (`system/test_user.c`): signed
  out for a created and an unknown request; the same checks as one fault count (a created, a
  never-created, 0 and a deleted request, another user; the expected answer taken from
  `GetState` and `GetNpReachabilityState`) run on `sceNpCheckNpReachability` (0 faults) and, as
  the control, on two defective stand-ins, "reachable" (0) and "the request looked up first"
  (both must show faults).

- **Title F** (2026-12-03), four rows: `sceNpGetOnlineId` (`XDncXQIJUSk`, the fourth run's stop),
  `sceNpCreateAsyncRequest` (`eiqMCt9UshI`), `sceNpPollAsync` (`uqcPJLWL08M`),
  `sceNpAbortRequest` (`OzKvTvg3ZYU`); and `sceNpCreateRequest` / `sceNpDeleteRequest` changed to
  share their request pool.

| Function | Answer | Rank |
|---|---|---|
| sceNpGetOnlineId(user, SceNpOnlineId *) | the invalid user (-1) or a null pointer -> INVALID_ARGUMENT; any other user SIGNED_OUT, not looked up, nothing written | 6 |
| sceNpCreateRequest() | the lowest id from `0x20000001` not live; a 33rd live request -> REQUEST_MAX `0x80550013` (was: ids from 1, a stop past 64) | 4 |
| sceNpCreateAsyncRequest(param) | null -> INVALID_ARGUMENT; a 64-bit size at +0 other than 0x18 -> INVALID_SIZE `0x80550011`; else an id from the same pool | 4 |
| sceNpDeleteRequest(id) | id 0 or less -> INVALID_ARGUMENT (was REQUEST_NOT_FOUND); unknown -> REQUEST_NOT_FOUND; live -> removed, 0 | 4 for id <= 0, 6 otherwise |
| sceNpAbortRequest(id) | id 0 or less -> INVALID_ARGUMENT; unknown -> REQUEST_NOT_FOUND; live -> 0, the request stays live | 4 for id <= 0, 6 otherwise |
| sceNpPollAsync(id, int *result) | a null result -> INVALID_ARGUMENT, before the id; id 0 or less -> INVALID_ARGUMENT; unknown -> REQUEST_NOT_FOUND, nothing written; **a live request stops the run, named** | 4 / 6; the stop: no source |

  Sources (read, not copied): AnyPS5 `1891347` `core/libs/prx/libSceNpManager/Export.cpp:22-47`
  (codes, the id base `0x20000001`, 32 live, the 0x18 size), `:118-125` (the pool), `:936-940`
  (Abort), `:994-1015` (CreateAsync, Create, Delete), `:1115-1118` (GetOnlineId), `:1136-1143`
  (Poll). Its `docs/dev/debt/changes/fix-npmanager-request-ids.md` records the id numbering, the
  limit, the size check and the id <= 0 refusals as what firmware 13.42's module answers **run in
  an emulator, not on a console**: Sony's code executed by a third party, rank 4. Its
  `docs/dev/debt/libSceNpManager.md:225,234` says Abort's and Delete's NOT_FOUND / 0 and Poll's
  SIGNED_OUT completion follow shadPS4: rank 6 (one emulator in effect). shadPS4 `8317cf4`
  `src/core/libraries/np/np_manager.cpp` (PS4) has the same base, limit and size (`np_manager.h:
  19-20, 100-105`), answers SIGNED_OUT for GetOnlineId offline (`:618-639`; the invalid user is
  USER_NOT_FOUND for a title built below PS4 SDK 9.00, INVALID_ARGUMENT from it, `:620-624`), and
  refuses id 0 or less with REQUEST_NOT_FOUND instead (not followed: below rank 4). Kyty answers
  as if signed in: GetOnlineId writes "Kyty" and returns 0 (`Network.cpp:1585-1600`), PollAsync
  writes 0 and returns 0 for request 1 only (`:1644-1656`); not followed (no offline model).
  The 32-request limit may be the NP service's rather than the library's (the emulator run stands
  in for the service); shadPS4 has the same limit.
  - **Poll on a live request has no answer:** AnyPS5 writes SIGNED_OUT and returns 0 (taken from
    shadPS4, and it records that the console answers an async request by the title's SDK
    version, unmodelled); shadPS4 refuses a request never given work, or a non-async one, with
    INVALID_ID `0x80550015`. In Ariel no work ever runs on a request (every check answers
    SIGNED_OUT at once), so every live request is one never given work: a named stop.
  - **Abort's effect** on a pending request is not known (shadPS4 keeps an aborted state that a
    later work call answers `0x80550012`; AnyPS5 keeps none). Ariel keeps none: no work runs.
  - The async block's words at 8 and 0x10 (title F: CPU mask 0x1fff, priority 700; the names
    from shadPS4's and Kyty's PS4 layout) set the console's request thread; Ariel runs none.
  - Not modelled (as in AnyPS5): the console's "library not initialized" `0x80550002`, which
    BunnyFl measured on the internal functions before the NP service client exists.

  Title F's calls (eboot.bin, read statically 2026-12-03, rank 2 for what it passes and reads):
  - **GetOnlineId at start-up** (`+0x65cf4a0`, the user-service event pump, on a login event,
    after `sceUserServiceGetUserName`): a 0x18-byte stack buffer; on 0 it copies the
    NUL-terminated string at offset 0, on **any non-zero answer it keeps an empty online id and
    goes on** (no retry, no fallback, no abort). It then records the user (slot, id, name, online
    id). Who reads the empty online id later is not known.
  - **GetOnlineId in the sign-in flow** (`+0x704a995`, state 6 of a state machine that also drives
    the sign-in and message dialogs, after `sceNpGetState`): a negative answer is its error state
    (0x21). Then `GetAccountIdA` and `GetAccountCountryA` the same way. Not on the start-up path.
  - **The PS Plus check** (an update function at `+0x6f969a0`, started by `+0x6f963b0` from two
    script-binding callers whose trigger is not known): `CreateAsyncRequest` with the block
    {0x18, 0x1fff, 700} (`+0x6f9705f`), then `sceNpCheckPremium` (`+0x6f9712e`; a negative answer
    -> `DeleteRequest` and its error state 7, the poll never reached); then once per update
    `PollAsync` (`+0x6f971ba`: negative = error, positive = still running, 0 = done, the written
    result read), `AbortRequest` after 20 000 000 clock units (`+0x6f9718f`, result ignored).
    With `CheckPremium` answering SIGNED_OUT, title F never polls or aborts.

  Test (`system/test_user.c`, the title F section): GetOnlineId signed out with nothing written,
  for an unknown user too, the invalid user and null refused, title F's reading keeping an empty
  id; CreateAsync's null and size checks, title F's block, the shared pool (0x20000001, 0x20000002
  from CreateRequest, the lowest free id reused, the 32nd live id 0x20000020, a 33rd refused,
  async too); Poll's null result refused before an unknown id is looked up, id 0 and -1, an unknown id with nothing written; Abort and
  Delete's id <= 0, unknown and live answers; a live Poll stopping (in a child). Control: title
  F's reading tells a signed-in answer and a 0 with nothing written apart from "no online id".
  Mutants by hand (ids from 1, a limit of 64, the invalid user unchecked, Poll's id unchecked,
  Abort always 0, a live Poll answering 0, the size unchecked, Delete's id unchecked, and after
  review 1 Poll's null result unchecked): each fails at least one check (how many depends on how the mutant is written). Review 1 (FAIL): the null-result
  check had been tested only with id 0, which hid it; fixed with an unknown id. Review 2 (FAIL):
  the new ids had left title E's control stand-in "the request looked up first" keyed on id 1,
  so it faulted on every request and still passed with title E's three discriminating checks
  removed; the stand-in now looks the request up in the library's own pool (3 faults, and the
  control fails when those checks are removed). Added after it: Abort with id -1, a 64-bit size
  `0x100000018` refused (a 32-bit read of the size is seen); 127 checks.

## Facts used

- **Error codes** (`Export.cpp:19-29`): INVALID_ARGUMENT `0x80550003`, SIGNED_OUT `0x80550006`,
  USER_NOT_FOUND `0x80550007`, CALLBACK_ALREADY_REGISTERED `0x80550008`,
  CALLBACK_NOT_REGISTERED `0x80550009`, REQUEST_NOT_FOUND `0x80550014`, INVALID_ID `0x80550015`,
  CALLBACK_MAX `0x8055001D` (the last six for the PSN.prx functions).
- **States** (`Export.cpp:35-37`): NP state SIGNED_OUT = 1 (Kyty agrees), reachability
  UNAVAILABLE = 0.
- The user id is not checked by these four in AnyPS5: every user is signed out.

## Open

- What a PS5 returns for these four for a user with no PSN account is not measured in either
  source; the answers are AnyPS5's offline model, which Kyty matches for `sceNpGetState`.
- The PSN.prx functions' answers on a console for a user with no PSN account (not measured).
- Title F's rows: no console measurement of any of them offline; whether GetOnlineId writes
  anything on error; what the console's PollAsync answers for a request never given work (a
  stop in Ariel); the effect of an abort.
- Board: `20261107-210910-system`, PSN.prx's C# side calls `sceNpCheckCallback`; the title goes on
  to create its shaders and stops at libSceAgc `sceAgcCreateInterpolantMapping_10000`.
