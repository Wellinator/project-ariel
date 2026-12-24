# libSceNpEntitlementAccess specification (Part III step 5, 2026-11-07)

Scope: the libSceNpEntitlementAccess functions title A's `PSN.prx` imports (19), as Ariel supplies
them (`system/libs/np_entitlement_access.c`): what the title owns (its SKU, its installed add-ons)
and the PSN server's entitlement records (info, consumption, transaction ids).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 6, AnyPS5
alone, for every answer here, the SKU flag 3 ("full game") and the 0 of Abort and Delete included.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpEntitlementAccess/Export.cpp`). Kyty `4733b7e` has none of these
functions. Nothing here was measured on a PS5, by this project or (as far as AnyPS5 records) by
AnyPS5: no note exists for this library.

The NP is offline (the author's decision, 2026-11-07). AnyPS5's model, kept: the local questions
answer from the console's own state; every request that needs the server answers `0x80550006`
(`SCE_NP_ERROR_SIGNED_OUT`).

Error codes (Export.cpp:22-24 and GetEntitlementKey's own constants): `0x80558003` parameter,
`0x80558007` not found, `0x80550006` signed out; GetEntitlementKey uses `0x817D0002` (parameter)
and `0x817D0007` (no entitlement). The two families come from AnyPS5 as written; which one the
console uses for each call is not established.

## Functions

- `Initialize(initParam, bootParam)`: answers 0; nothing is checked or written (the boot
  parameter's layout is not known).
- `GetSkuFlag(uint32_t *)`: null `0x80558003`; else 3, a full game.
- `GetAddcontEntitlementInfo(serviceLabel, label, info)`: null `0x80558003`; Ariel installs no
  add-on, so every label answers `0x80558007` with the info untouched (the asked label is logged).
- `GetAddcontEntitlementInfoList(serviceLabel, list, num, hits)`: a null hit count, or a null list
  with a capacity, `0x80558003`; else zero hits, nothing written to the list.
- `GetEntitlementKey(serviceLabel, label, key)`: null `0x817D0002`, else `0x817D0007`.
- `GenerateTransactionId(id)`: null `0x80558003`, else signed out.
- `AbortRequest(id)` / `DeleteRequest(id)`: 0. No request id is ever handed out offline.
- The server requests and their polls (service / unified entitlement info and lists, consumption,
  11 functions): signed out, arguments not checked.

## Test (`system/test_np_entitlement_access.c`, 20 checks, in `make -C system check`)

Initialize; the SKU flag; an add-on not installed with its info untouched; the list's argument
checks and zero hits; the key; the transaction id; a server request and a poll signed out; Abort
and Delete. Control: a refused list call must leave the title's hit count, which the zero-hits
check must see.

## On the board

- `20261107-205016-system` (`run-a`): PSN.prx initialises the library and stops at
  libSceNpSessionSignaling `ysmw6J-P8Ak` (name not known) from `PSN.prx+0x1edd2`.
