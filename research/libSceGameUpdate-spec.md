# libSceGameUpdate specification (Part III step 5, 2026-11-07)

Scope: the libSceGameUpdate functions title A calls, as Ariel supplies them
(`system/libs/game_update.c`): whether a newer patch or add-on version exists. Title A's
`PSN.prx` imports six: Initialize, Terminate, CreateRequest, DeleteRequest, Check and
GetAddcontLatestVersion.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceGameUpdate/Export.cpp`, read from the module with prosper's reading of the
request slots; its note `docs/dev/debt/libSceGameUpdate.md`; the structures in
`core/libs/SceTypes.hpp:1629-1650`). Kyty `4733b7e` has none of these functions. Nothing here was
measured on a PS5 by this project.

The NP is offline (the author's decision, 2026-11-07), so no update is ever found. A check then
answers as the module does for the service code `0x80412883` (AnyPS5's note): "no update".

Error codes (Export.cpp:10-16): `0x80412801` not initialised, `0x80412802` already initialised,
`0x80412803` invalid argument, `0x80412804` invalid size, `0x80412805` request not found,
`0x80412806` too many requests, `0x80412807` aborted.

Structures (0x30 bytes each, a 64-bit size word first): the check parameter (option +8, nine
reserved words); the check result (`found` +8, `addcont_found` +9, `content_version[11]` +0xc,
reserved); the add-on version info (`found` +8, `content_version[11]` +9, reserved).

## Functions

- `Initialize()` / `Terminate()`: `0x80412802` when already initialised, `0x80412801` when not;
  Terminate drops every request.
- `CreateRequest()`: 8 slots; ids from `0x20000000`, each the next id not in use, wrapping after
  `0x2FFFFFFF`; a ninth answers `0x80412806`; before Initialize `0x80412801`.
- `DeleteRequest(id)`, and the request lookup of the others: a non-positive id answers `0x80412805`
  before the initialisation check, an unknown one `0x80412805`.
- `Check(id, param, result)`, in the module's order: a non-positive id, null pointers (`0x80412803`),
  either size word not 0x30 (`0x80412804`), an option other than 0 or a nonzero reserved word
  (`0x80412803`), the request lookup, an aborted request (`0x80412807`). Then `found` and
  `addcont_found` are cleared and the rest of the result is left alone; the answer is 0. Option 1
  (accepted by the module on one kernel platform) is refused, as in AnyPS5.
- `GetAddcontLatestVersion(serviceLabel, label, info)`: null pointers `0x80412803` before the
  initialisation check, then `found` is cleared; the answer is 0.

## Test (`system/test_game_update.c`, 29 checks, in `make -C system check`)

Every call before Initialize; a double Initialize; the first request id; Check's checks in order
and its answer (found and addcont_found 0, content_version untouched); eight slots, the ninth
refused; a freed slot takes the next id; the add-on answer; Terminate drops requests. Control: a
result with size word 0x2f must be refused.

## On the board

- `20261107-204729-system` (`run-a`): PSN.prx initialises the library and stops at
  libSceNpEntitlementAccess `sceNpEntitlementAccessInitialize` from `PSN.prx+0x5832`.
