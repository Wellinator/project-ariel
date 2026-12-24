# libSceNpSessionSignaling specification (Part III step 5, 2026-11-07)

Scope: the libSceNpSessionSignaling functions title A's `PSN.prx` imports (11), as Ariel supplies
them (`system/libs/np_session_signaling.c`): peer-to-peer connections between the players of a
session. NID `ysmw6J-P8Ak` (`sceNpSessionSignalingInitialize`) and the rest named by hash.

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 4 for the
initialisation, context lookup and output checks (AnyPS5's note reads them from the 13.60 module's
disassembly, `docs/dev/debt/libSceNpSessionSignaling.md` :15, :19); rank 6 for the rest (the values
a fresh context answers).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpSessionSignaling/Export.cpp`, layouts in `include/Api.hpp`; its note
`docs/dev/debt/libSceNpSessionSignaling.md` says the initialisation, context lookup and output
checks follow the system library's wrapper). Kyty `4733b7e` has none of these functions. Nothing
here was measured on a PS5 by this project.

The NP is offline (the author's decision, 2026-11-07): contexts exist; no session or connection
ever activates.

Error codes (Export.cpp:9-16): `0x80553301` not initialised, `0x80553302` already initialised,
`0x80553303` invalid argument, `0x80553307` context limit, `0x80553308` context not found,
`0x8055330A` group not found, `0x8055330C` connection not found, `0x80552D06` unavailable.

Layouts (Api.hpp, with AnyPS5's static_asserts): the init parameter is 40 bytes, pool size at +8;
the context parameters are 56 bytes, user id at +0; a session parameter is mode +0, option +4.

## Functions

- `Initialize(param)`: `0x80553302` when initialised; a null parameter or a pool of 0 `0x80553303`;
  the pool size is kept (Ariel allocates no pool). Ten context slots, slot *i*'s first id 1000 + *i*.
  `Terminate()`: `0x80553301` when not initialised; drops every context.
- `CreateContext2(param, id)`: one context per user (a second answers `0x80553307`); the first free
  slot's id. `DestroyContext(id)`: frees the slot; its next id is the old one + 10, back to
  1000 + *i* past 100000.
- The context calls check, in order, initialisation, their outputs (`0x80553303`) and the context
  (`0x80553308`), then answer offline: `ActivateSession` (mode 1 with an option or mode 2 without
  one `0x80553303`, else unavailable), `ActivateUser` unavailable, `RequestPrepare` unavailable,
  `Deactivate` group not found, `GetConnectionInfo` / `GetConnectionStatus` connection not found,
  outputs untouched.
- `GetLocalNetInfo(id, info)`: initialisation and a null info checked, then unavailable; the
  context is not looked up (AnyPS5).

## Test (`system/test_np_session_signaling.c`, 27 checks, in `make -C system check`)

Calls before Initialize; Initialize's checks; a context and the per-user limit; each offline
answer and the argument checks before it; destroy, the slot's next id 1010; Terminate. Control: a
destroyed context must answer not found, not the offline answer.

## On the board

- `20261107-205307-system` (`run-a`): PSN.prx initialises signaling with a 0x80000 pool; its
  `PSN_PrxInitialize` returns, and the title's Unity code goes on to look up and start its plug-ins'
  event handlers and save-data threads, then stops at libSceNpUniversalDataSystem
  `sceNpUniversalDataSystemInitialize` from `PSN.prx+0x28bac`.
