# libSceNpManager state callbacks, libSceNpCommerce, libSceNpAuth and libSceNpAuthAuthorizedAppDialog: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of four NP files: `system/libs/np_manager.c` (the three state-callback functions only),
`system/libs/np_commerce.c` (the dialog's Open and its parameter rules),
`system/libs/np_auth_authorized_app_dialog.c` (Open and its login check) and `system/libs/np_auth.c`
(the whole file), with the three tests that were ported from the emulator's own tests
(`system/test_np_auth.c`, `test_np_commerce.c`, `test_np_auth_authorized_app_dialog.c`). The audit
of 2026-12-08 rates these H or M (close paraphrase of a GPL-2.0-only emulator; the tests follow its
tests block by block). libSceNpTrophy2 and libSceNpUniversalDataSystem are in
`research/clean-room/np.md`; one cut script serves both. Nothing here describes how another
implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; what remains of the four library files after
  the cut; `system/libs/np_commerce.h`, `system/libs/process.h`, `system/libs/user_service.c`
  (`sceUserServiceGetLoginUserIdList`), `system/libs/app_content.c` (how it reads the SDK version
  from `PT_SCE_PROCPARAM`); `system/test_user.c`, `system/Makefile`, `system/libs/nid_table.c`.
- Do **not** read: `private/references/`; the removed code and the removed tests in any form
  (`git log -p`, `git show`, `git blame`, `git diff`, an old checkout); `private/license-audit-20261208/`;
  `research/libSceNpManager-spec.md`, `research/libSceNpCommerce-spec.md`,
  `research/libSceNpAuth-spec.md`, `research/libSceNpAuthAuthorizedAppDialog-spec.md` (they describe
  the old code and the old tests step by step).
- Run the cut with `bash research/clean-room/cuts/np.sh` from the repository root **without opening
  the script**, once for the lot (it also cuts the files of `np.md`). It prints only line counts and
  refuses (exit 1, nothing changed) if a file changed since this spec; then ask the main session.
- Ranks as in `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 a title's own call site;
  4 a third party's firmware reading as an emulator's note reports it; 5 two emulators that agree;
  6 one emulator alone. Facts cited to an emulator are restated so the source is not needed. Nothing
  here was measured on a PS5.
- **Offline is the rule** (`docs/DECISIONS.md`, the author 2026-11-07; class B for libSceNpAuth,
  class C for the two dialogs, approved 2026-11-13 / 2026-11-24): the user has no PSN account and is
  signed out. Every call that would reach PSN answers `SCE_NP_ERROR_SIGNED_OUT` `0x80550006`; a dialog
  finishes at once with "cancelled by the user". Nothing ever answers success with data: no code,
  token, issuer id or purchase is written.
- **Guest pointers** (Ariel's convention, as in `random.c`, `signin_dialog.c`): an unmapped pointer is
  not detected and the title faults; a null pointer answers as stated below.
- **Order of checks.** Only the order between checks that give *different* answers is observable;
  it is stated per function. Checks that give the same answer may be made in any order.

## 1. The cut

`bash research/clean-room/cuts/np.sh` (tried on a copy 2026-12-21: exit 0, every marker in place, a
second run refused). In the files of this spec:

- `np_manager.c`: `sceNpRegisterStateCallbackA`, `sceNpUnregisterStateCallbackA`,
  `sceNpCheckCallback` and their storage. Everything else stays (the getters, the reachability
  callback, the request pool, PollAsync's stop, SetNpTitleId, the premium calls, HasSignedUp); do
  not change it. The constants at the top stay (their values are facts, section 4).
- `np_commerce.c`: the header comment, the parameter rules and `sceNpCommerceDialogOpen`. What stays:
  the constants and layouts, the status, Initialize, UpdateStatus, GetStatus, GetResult, Close,
  Terminate, the two PS Store icon calls and `ariel_np_commerce_ps_store_icon`; do not change their
  behaviour (their test-only mutation hooks may be renumbered to match the new test).
- `np_auth_authorized_app_dialog.c`: the header comment, the login check and
  `sceNpAuthAuthorizedAppDialogOpen`. The rest stays (constants, layouts, Initialize, UpdateStatus,
  GetStatus, GetResult, Close, Terminate).
- `np_auth.c`: emptied to its SPDX line; write the whole file (section 3.3).
- `test_np_auth.c`, `test_np_commerce.c`, `test_np_auth_authorized_app_dialog.c`: emptied to their
  SPDX line; write them from section 6.
- Write a new header comment where one was cut (sources as cited here, ranks, the offline rule).

## 2. Common facts

- SysV x86-64; every function is reached through `system/libs/nid_table.c` and returns `int` unless
  stated.
- **Users.** `ARIEL_INITIAL_USER` `0x10000000` (`process.h`) is the one logged-in user;
  `sceUserServiceGetLoginUserIdList(list)` (Ariel's `user_service.c`) fills `{ int32 user_id[4] }`
  and answers 0 once the user service is initialised. -1 is the invalid user id (the SDK's
  `SCE_USER_SERVICE_USER_ID_INVALID`). "Logged in" below means: the list call answers 0 and one of
  the four entries equals the id, and the id is not -1.
- **NP codes:** INVALID_ARGUMENT `0x80550003`, SIGNED_OUT `0x80550006`, CALLBACK_ALREADY_REGISTERED
  `0x80550008`, CALLBACK_NOT_REGISTERED `0x80550009`, INVALID_ID `0x80550015`, CALLBACK_MAX
  `0x8055001D` (shadPS4 `np_error.h` and AnyPS5 agree, rank 5).
- **Common dialog** (shared by the two dialogs; AnyPS5, rank 6, the same values Ariel's other
  dialogs use): statuses NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3; result USER_CANCELED 1; codes
  NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED `0x80B80005`, BUSY
  `0x80B80007`, INVALID_ARGUMENT `0x80B8000A`, NOT_RUNNING `0x80B8000B`, ARG_NULL `0x80B8000D`.
- **The common dialog base param**, 48 bytes at the start of each dialog's param: `uint64 size` 0
  (must be 48), `uint8 reserved[36]` 8 (must be zero), `uint32 magic` 44. The magic must equal the
  low 32 bits of the param's own address minus 1060003575 (AnyPS5, rank 6, which applies one shared
  common-dialog check to both dialogs). "The base is valid" below means all three hold.

## 3. The functions

### 3.1 libSceNpManager: the state callbacks

`typedef void (*SceNpStateCallbackA)(int32_t userId, uint32_t state, void *userdata)` (shadPS4 and
AnyPS5 call it with these three arguments, rank 5). State SIGNED_OUT is 1 (AnyPS5 and Kyty, rank 5).

**sceNpRegisterStateCallbackA(SceNpStateCallbackA callback, void *userdata)** (`qQJfO8HAiaY`)

- `callback` null: `0x80550003`.
- The same function pointer already registered (whatever its userdata): `0x80550008`.
- Eight callbacks already registered: `0x8055001D`.
- Else the callback is registered with its userdata and the answer is its id, a positive number
  1..8: the lowest id not in use. A duplicate is reported before the full table (a duplicate when
  eight are registered answers `0x80550008`).
- Sources: prosper's reading of `libSceNpManager.sprx` (firmware not recorded) as AnyPS5's note
  reports it, rank 4; shadPS4 the same rules, rank 5.

**sceNpUnregisterStateCallbackA(int callbackId)** (`M3wFXbYQtAA`)

- An id outside 1..8 (0 and negative ids included): `0x80550015` INVALID_ID (prosper's reading, rank
  4; shadPS4 answers INVALID_ARGUMENT there, rank 6: rank 4 decides).
- An id with no callback: `0x80550009`.
- Else 0; the id is free again (a later Register may hand it out).

**sceNpCheckCallback(void)** (`3Zl8BePTh9Y`)

- Always 0.
- On the calling thread, before it returns, each callback registered since the previous
  `sceNpCheckCallback` (and still registered) is called once, with `(0x10000000, 1 SIGNED_OUT, its
  userdata)`, in ascending id (the order is Ariel's choice). A callback is told the state once: later
  calls do not call it again, since offline the state never changes. A callback unregistered before
  the call is not called. A callback may call Register, Unregister or CheckCallback itself without
  a deadlock (no library lock is held while it runs).
- Source: AnyPS5 following KytyPS5 (rank 6; AnyPS5 is not independent of KytyPS5 there); shadPS4
  instead delivers SIGNED_OUT on the user service's login events (rank 6). Section 7, M1.
- Title A's `PSN.prx` registers a callback and calls `sceNpCheckCallback` (board run 2026-11-07,
  rank 2).

### 3.2 libSceNpCommerce: Open

**Layouts** (AnyPS5 asserts the size and two offsets, rank 6): `SceNpCommerceDialogParam`, 128
bytes: base (0), `uint32 size` 48, `int32 userId` 52, `uint32 mode` 56, `uint32 option` 60,
`const char *const *products` 64, `uint32 productCount` 72, `uint32 padding` 76, `uint64 argument`
80, `uint64 userData` 88, `uint8 reserved[32]` 96. The result record stays in the kept code.

**The SDK version** used by the rules: the 32-bit field at `PT_SCE_PROCPARAM` +0x14 of the
executable (the PS5 SDK version), as `app_content.c` reads it; 0 when there is no `PT_SCE_PROCPARAM`.
AnyPS5 reads +0x10, the PS4 SDK version: Ariel's decision of 2026-11-24 (section 7, C2). Title E's
`eboot.bin` has +0x10 `0x11090001` and +0x14 `0x08000041` (rank 2), above both gates below.

**sceNpCommerceDialogOpen(const SceNpCommerceDialogParam *param)** (`DfSCDRA3EjY`), the answers in
order of precedence (AnyPS5, rank 6):

1. `param` null: `0x80B8000D` ARG_NULL.
2. The base is not valid: `0x80B8000A` INVALID_ARGUMENT.
3. The status is NONE: `0x80B80003` NOT_INITIALIZED.
4. The param breaks a rule below: `0x80B8000A`.
5. Else: the dialog keeps `userData` (GetResult returns it), the status becomes FINISHED, 0. This
   holds from INITIALIZED and from FINISHED (no BUSY answer; RUNNING never occurs, as no dialog runs).

**The rules** (v the SDK version; n = `productCount`; "a list" = `products` not null):

- When v >= `0x01700000`: `size` must be 128, the 32 reserved bytes zero, `userId` logged in, and
  `option` at most 7. When v is below, none of these four is checked.
- By `mode`:

| mode | accepted when |
|---|---|
| 0 | n is 0 or 1, and a list is given exactly when n is 1 |
| 1 | n is 1 and a list is given |
| 2 | n is 0 or 1; n = 1 needs a list; n = 0 with a list is accepted only when v < `0x01700000` |
| 3 | n from 1 to 10 and a list is given |
| 4 | n at most 10; n >= 1 needs a list; n = 0 with a list is accepted only when v < `0x01700000` |
| 5 | n is 0, and: when v >= `0x03500000`, `argument` is exactly 1; when v is below, `argument` has bit 0 or bit 1 set, and also `argument` < 4 when v >= `0x01700000` |
| any other | refused |

- The products themselves, `padding` and the bytes of the list are never read (only the pointer).

### 3.3 libSceNpAuth and libSceNpAuthAuthorizedApp (the whole file)

| Library | NID | Function | Titles (rank 2: their import tables) |
|---|---|---|---|
| libSceNpAuth | `6bwFkosYRQg` | `int sceNpAuthCreateRequest(void)` | E |
| libSceNpAuth | `N+mr7GjTvr8` | `int sceNpAuthCreateAsyncRequest(const SceNpAuthCreateAsyncRequestParameter *param)` | A, C |
| libSceNpAuth | `H8wG9Bk-nPc` | `int sceNpAuthDeleteRequest(int reqId)` | A, C, E |
| libSceNpAuth | `KI4dHLlTNl0` | `int sceNpAuthGetAuthorizationCodeV3(int reqId, const void *param, void *authCode, int *issuerId)` | A, C, E |
| libSceNpAuth | `RdsFVsgSpZY` | `int sceNpAuthGetIdTokenV3(int reqId, const void *param, void *idToken)` | A, C |
| libSceNpAuth | `gjSyfzSsDcE` | `int sceNpAuthPollAsync(int reqId, int *result)` | C |
| libSceNpAuth | `SK-S7daqJSE` | `int sceNpAuthWaitAsync(int reqId, int *result)` | A |
| libSceNpAuthAuthorizedApp | `IDX0S5EsEh4` | `int sceNpAuthGetAuthorizedAppCode(int32_t reqId, const SceNpAuthAuthorizedAppCodeParameter *parameter, char *code, int32_t *issuerId, bool *authorizationRequired)` | E |

Both libraries are in one file: GetAuthorizedAppCode looks its request id up among libSceNpAuth's
requests.

**Codes** (shadPS4 `np_error.h` and AnyPS5 agree, rank 5): NP_AUTH INVALID_ARGUMENT `0x80550301`,
INVALID_SIZE `0x80550302`, REQUEST_NOT_FOUND `0x80550306`, INVALID_ID `0x80550307`; NP SIGNED_OUT
`0x80550006`. The poll answers FINISHED 0 and RUNNING 1 (rank 5).

**SceNpAuthAuthorizedAppCodeParameter**, 40 bytes (AnyPS5, "recovered" from the module per its
note, rank 6): `uint64 size` 0, `int32 userId` 8, `const void *clientId` 16 (an opaque 136-byte
record the firmware copies, never read by Ariel), `const char *scope` 24, `uint32 option` 32.

**Requests.** A request is created synchronous or asynchronous; it is **started** by its first
successful GetAuthorizationCodeV3 or GetIdTokenV3. Ids are positive `int`s; a new id is the one after
the last one handed out, starting at 1, never reused while the program runs (AnyPS5, rank 6;
section 7, A2). There is no bound on live requests. Passing `INT_MAX` ids: stop (the console's answer
is not known). Requests are shared by all threads (the title's threads may create and delete at
once: every id handed out is unique).

- **CreateRequest()**: a new synchronous request; its id.
- **CreateAsyncRequest(param)**: a new asynchronous request; its id. `param` is not read (AnyPS5;
  section 7, A3).
- **DeleteRequest(reqId)**: the request is gone; 0. An id that is not a live request also answers 0
  (AnyPS5, rank 6; section 7, A4).
- **GetAuthorizationCodeV3(reqId, param, authCode, issuerId)** and **GetIdTokenV3(reqId, param,
  idToken)**, in order of precedence: `param` or the output (`authCode`, `idToken`) null: `0x80550301`;
  no such request: `0x80550306`; the request already started: `0x80550301`. Else the request is
  started with the result SIGNED_OUT: a synchronous one answers `0x80550006`, an asynchronous one
  answers 0 and delivers `0x80550006` through PollAsync / WaitAsync. `issuerId` may be null. No
  output is ever written. (AnyPS5 and shadPS4 agree on this offline answer and these codes, rank 5;
  shadPS4's PS4 parameter checks are not taken.)
- **PollAsync(reqId, result)**, in order of precedence: `result` null: `0x80550301`; no such request:
  `0x80550306`; a synchronous request, or an asynchronous one not started: `0x80550307`. A started
  asynchronous request: the first PollAsync after it started answers 1 RUNNING and writes nothing;
  every later one writes `0x80550006` to `*result` and answers 0 FINISHED (AnyPS5, rank 6; section 7,
  A1). A WaitAsync does not count as that first poll.
- **WaitAsync(reqId, result)**: the same three checks in the same order; a started asynchronous
  request: writes `0x80550006`, answers 0 (rank 5). It never waits offline (the result is there).
- **GetAuthorizedAppCode(reqId, parameter, code, issuerId, authorizationRequired)**, in order of
  precedence (AnyPS5 5e58891, rank 6): `parameter`, `code` or `authorizationRequired` null:
  `0x80550301`; `size` not 40: `0x80550302`; `userId` -1, `clientId` null, `scope` null, or `option`
  above 1: `0x80550301`; no such request: `0x80550306`; else `0x80550006`. `issuerId` may be null.
  Nothing is written, and the request is not started (a later GetAuthorizationCodeV3 on it still
  answers as for a fresh request). Only -1 is refused as a user: the user service is not asked.
- Not supplied (no title imports them): AbortRequest, SetTimeout, the non-V3 and `A` getters.
- Logging: PollAsync is a hot call (a title polls in a loop): `ARIEL_CALL_HOT`.

### 3.4 libSceNpAuthAuthorizedAppDialog: Open

**SceNpAuthAuthorizedAppDialogParam**, 120 bytes (AnyPS5, rank 6; the layout stays in the kept
code): base (0), `uint64 size` 48, `int32 userId` 56, padding 60, `const char *application` 64,
`const char *text` 72, `uint32 mode` 80, padding 84, `uint8 reserved[32]` 88.

**sceNpAuthAuthorizedAppDialogOpen(const SceNpAuthAuthorizedAppDialogParam *param)**
(`cTvSsJRn30w`), in order of precedence (AnyPS5, rank 6; its own note says that checking the
arguments before the status is the emulator's behaviour, not measured: section 7, D1):

1. `param` null: `0x80B8000D` ARG_NULL.
2. Any of these: `0x80B8000A` INVALID_ARGUMENT: the base is not valid; `size` not 120; `userId` -1 or
   not logged in; `application` null or its first byte 0; `text` null, empty, or with no NUL in its
   first 1025 bytes (more than 1024 characters); `mode` above 1; a reserved byte not zero.
3. The status is NONE: `0x80B80003` NOT_INITIALIZED.
4. The status is RUNNING: `0x80B80007` BUSY (unreachable today: nothing makes it RUNNING).
5. Else the status becomes FINISHED and the answer is 0 (also from FINISHED). GetResult (kept) then
   answers USER_CANCELED.

Of `application` only the first byte is read; of `text` at most 1025 bytes. The title's text is not
shown (class C: no UI; a drawn dialog is the UI track's, later). A title that has not initialised
the user service gets INVALID_ARGUMENT for any user (the list call fails).

## 4. Constants and their status

| Constant | Value | Source, rank | Status |
|---|---|---|---|
| State callbacks | 8 | prosper's reading (AnyPS5 note) rank 4; shadPS4 8, rank 5 | fact |
| Commerce SDK gate for size / reserved / user / option and the mode 2, 4, 5 rules | `0x01700000` | AnyPS5 alone; its note gives no firmware reading | **needs a source**: C1 |
| Commerce SDK gate for mode 5's argument 1 | `0x03500000` | AnyPS5 alone | **needs a source**: C1 |
| Commerce option maximum; products maximum | 7; 10 | AnyPS5 alone | **needs a source**: C1 |
| Commerce SDK version field | `PT_SCE_PROCPARAM` +0x14 | Ariel's decision 2026-11-24 | kept: C2 |
| NpAuth option maximum in GetAuthorizedAppCode | 1 | AnyPS5 alone ("recovered") | **needs a source**: A5 |
| NpAuth INVALID_SIZE | `0x80550302` | AnyPS5 and shadPS4 | fact, rank 5 |
| NpAuth request ids | from 1, never reused, unbounded | AnyPS5; shadPS4 differs | **Ariel's choice**: A2 |
| Authorised-app dialog text maximum; mode maximum | 1024; 1 | AnyPS5 alone | **needs a source**: D2 |
| Common dialog magic bias | 1060003575 | AnyPS5's shared common-dialog check | fact of the interface, rank 6 |

## 5. Internal contract

- **Exported symbols:** the functions of section 3 with their signatures (the `nid_table.c`
  prototypes are `void f(void)`). `bool ariel_np_commerce_ps_store_icon(int32_t *pos)`
  (`np_commerce.h`, kept, read by the UI track) does not change. Nothing else of these files is used
  elsewhere.
- **Build:** `system/Makefile` builds `test_np_commerce` with `NP_COMMERCE_MUTATION` 1..8 and
  `test_np_auth` with `NP_AUTH_MUTATION` 1..5, and `check` requires every mutant to fail with at
  least one `[bad]` line. Update the two lists (and add an `NP_AAD_MUTATION` list for the dialog test,
  section 7, D3) to match the mutants the new tests define; the macro stays 0 in every real build.
- `test_user.c` links the real `np_manager.c` and `user_service.c`.

## 6. Tests

- **`system/test_user.c`** (clean): its NpManager block stands as a requirement: a null callback,
  id 1 for the first, a duplicate refused, nothing delivered before CheckCallback, one delivery
  with the initial user, SIGNED_OUT and the userdata, no second delivery, unregister of id 0 and of
  an empty id, a good unregister. **Add** (each with a real mutant seen failing): a ninth
  registration answers CALLBACK_MAX; an id freed by Unregister is handed out again; a callback
  unregistered before CheckCallback is not called; a callback that registers another one from
  inside CheckCallback does not deadlock, and the new one is called at the next CheckCallback.
- **`system/test_np_commerce.c`, `test_np_auth.c`, `test_np_auth_authorized_app_dialog.c`**:
  written anew from sections 2 and 3, in an order and with fixtures of your own (the old tests
  copied the emulator's tests' sequence, fixtures and sentinel values: none of them is to be
  recreated, and you never saw them). Each covers every numbered answer and every row of the rule
  tables above with at least one accepted and one refused case, the precedence between answers that
  differ (for example a null `param` before an uninitialised status; a bad base before NOT_INITIALIZED
  in Commerce Open; a bad argument before NOT_INITIALIZED in the dialog's Open), the SDK gates at
  both sides of each boundary (`0x016FFFFF` / `0x01700000`, `0x034FFFFF` / `0x03500000`) by giving
  the test executable a procparam of its own, what is never written (outputs, padding, issuer id),
  and the many-thread request case (unique ids). Each file has **library controls**: mutants built
  by the Makefile that break one answer each (for example: a synchronous getter answering 0, a
  started request started again, the first poll not RUNNING, Open accepting a mode-3 list of 11,
  the 0x01700000 gate ignored, the dialog finishing before Initialize), each seen failing.

## 7. To decide (recommendation first; the main session decides)

**M1. When the state callbacks are called.** (a) **Keep: each newly registered callback once, at the
next CheckCallback** (title A runs with it; AnyPS5 and KytyPS5); (b) shadPS4's model, SIGNED_OUT
delivered for the user service's login event to the callbacks registered at that time (a callback
registered after the login hears nothing). **Recommend (a)**: no console source either way, and a
title registering late still learns the state.

**C1. Commerce's SDK gates and limits** (`0x01700000`, `0x03500000`, option 7, products 10): AnyPS5
alone, no firmware reading cited. (a) **Keep them as rank-6 facts** (title E's executable is above
both gates, so its answers do not depend on them); (b) drop the gates and check every rule always.
**Recommend (a)**, recorded in `docs/PS5-ALIGNMENT.md` as rank 6.

**C2. The SDK version field**: keep +0x14 (the PS5 SDK version, as `app_content.c`). **Recommend.**

**A1. The first PollAsync of a started request.** (a) **Keep one RUNNING answer, then FINISHED**
(AnyPS5; a console's request runs on a thread of its own, so an immediate poll seeing it unfinished
is plausible, and it is today's behaviour); (b) FINISHED at the first poll (shadPS4 offline sets the
result at the start). Both are rank 6. **Recommend (a)**, recorded as Ariel's choice.

**A2. Request ids.** (a) **Keep from 1, never reused, no bound** (AnyPS5); (b) shadPS4's newer model:
from `0x10000001`, the lowest free id, at most 16 live requests (PS4). **Recommend (a)**: titles treat
ids as opaque, and no PS5 source gives either.

**A3. CreateAsyncRequest's parameter.** (a) **Not read** (AnyPS5; titles pass a 0x18-byte block whose
first word is its size, per AnyPS5's note); (b) shadPS4's PS4 checks: null `0x80550301`, size not
0x18 `0x80550302`. **Recommend (a)** until a PS5 source speaks.

**A4. Ids that are not live.** (a) **Keep: Delete answers 0, every other call REQUEST_NOT_FOUND,
whatever the id** (AnyPS5); (b) shadPS4 (PS4): an id of 0 or less answers INVALID_ARGUMENT in every
call, and Delete of an unknown id REQUEST_NOT_FOUND. **Recommend (a).**

**A5. GetAuthorizedAppCode's option maximum 1**: AnyPS5 alone. **Recommend keeping it** (rank 6).

**D1. The dialog's order: arguments before the status.** (a) **Keep** (the only source; Commerce's
Open differs, as its source has it); (b) the status first, as Ariel's `msg_dialog.c` answers.
**Recommend (a)**: each dialog is its own module on the console, and no source contradicts it.

**D2. The dialog's text maximum 1024 and mode maximum 1**: AnyPS5 alone. **Recommend keeping them**
(rank 6).

**D3. Controls for the dialog's test.** The Makefile builds no mutants for it today. **Recommend
adding** an `NP_AAD_MUTATION` list (as for Commerce), so the rewritten test shows it sees a broken
Open.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written (today's behaviour kept where the sources disagree: request ids, the first poll answering RUNNING, the dialog's check order; the AnyPS5-only limits kept as rank-6 facts). Queued outside this step: json_read.h's 64-level / 2^20-value limits, the 13.42 module's before-Initialize and initialised-twice codes, the dialog test's mutation controls (D3).
