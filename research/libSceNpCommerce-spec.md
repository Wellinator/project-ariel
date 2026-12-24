# libSceNpCommerce specification (Part III, title E, 2026-11-24)

Scope: the 9 functions of libSceNpCommerce title E imports. Code: `system/libs/np_commerce.c`,
the icon getter in `system/libs/np_commerce.h`; board-free checks in `system/test_np_commerce.c`
with 8 library mutations (`make -C system check`). Not implemented: `sceNpCommerceDialogOpen2`,
`sceNpCommerceSetPsStoreIconLayout`, `sceNpCommerceDialogInitializeInternal` (title E does not
import them).

| NID | Function |
|---|---|
| `0aR2aWmQal4` | `sceNpCommerceDialogInitialize` |
| `DfSCDRA3EjY` | `sceNpCommerceDialogOpen` |
| `LR5cwFMMCVE` | `sceNpCommerceDialogUpdateStatus` |
| `CCbC+lqqvF0` | `sceNpCommerceDialogGetStatus` |
| `r42bWcQbtZY` | `sceNpCommerceDialogGetResult` |
| `NU3ckGHMFXo` | `sceNpCommerceDialogClose` |
| `m-I92Ab50W8` | `sceNpCommerceDialogTerminate` |
| `dsqCVsNM0Zg` | `sceNpCommerceHidePsStoreIcon` |
| `DHmwsa6S8Tc` | `sceNpCommerceShowPsStoreIcon` |

The NIDs: all 9 are rows of `system/libs/nid_names.tsv` (`NU3ckGHMFXo` added in this step), where
`test_nid` recomputes each from its name with `system/libs/nid.c`'s computation: 1631 rows,
0 wrong. The same 9 NID / name pairs are title E's imports from `eboot.bin`
(`private/coverage/unbound-titleE.tsv:37-45`). Bound in `system/libs/nid_table.c` after the
authorised-app dialog.

Sources, evidence level 3 (`docs/PS5-ALIGNMENT.md`), read, not copied:

- AnyPS5 `5e58891` `core/libs/prx/libSceNpCommerce/Export.cpp:16-50` (state, SDK version,
  login, `validateParam`) and `:89-165` (the 9 functions); the layouts in
  `core/libs/prx/libSceCommonDialog/CommonDialog.hpp:9-13` (base param), `:158-167` (result),
  `:169-185` (param), `:241` (base size); the constants in `CommonDialog.hpp:252-267`; its test
  `core/libs/tests/GuestNpCommerceDialog.cpp:1-287`; its note `docs/dev/debt/libSceNpCommerce.md:1-18`.
- AnyPS5 `6c1efc7` `core/libs/prx/libSceNpCommerce/Export.cpp` (compared below).

Ariel follows `5e58891`, the newer tree (the reasons in `research/libSceSigninDialog-spec.md`).

## The model and the author's decisions (2026-11-24)

On the console the PS Store dialog is system UI drawn inside the title (the store page of a
product, a category, a download list); the PS Store icon is a small system overlay drawn in a
corner while the title asks for it. The title draws neither.

- **The dialog: class C "cancelled"**, like Ariel's other dialogs
  (`research/import-coverage/table.md:118-123`, approved 2026-11-13; for this library, the author
  on 2026-11-24). Open runs the source's full parameter validation, then the dialog finishes at
  once (FINISHED) and GetResult answers USER_CANCELED with authorized 0 and the caller's userData.
  The drawing belongs to the system UI track, later.
- **The PS Store icon: the state is kept.** Show and Hide answer 0, as the source does, and the
  library records whether the icon is shown and the position the last Show was given. The drawing
  is a system UI track item; it reads the state through an internal getter (below), not an SDK or
  game API. No value check on `pos` is invented: the source checks none (`Export.cpp:162-165`).

## Facts used

- Status values: NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3 (`CommonDialog.hpp:252-255`);
  USER_CANCELED 1 (`:257`).
- Errors: NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED
  `0x80B80005`, INVALID_ARGUMENT `0x80B8000A`, NOT_RUNNING `0x80B8000B`, ARG_NULL `0x80B8000D`
  (`CommonDialog.hpp:260-267`; the same values in `6c1efc7 Export.cpp:16-27`, which has no
  ALREADY_INITIALIZED line of its own).
- `CommonDialogBaseParam`, 48 bytes: `{ u64 size; u8 reserved[36]; u32 magic }`
  (`CommonDialog.hpp:9-13, :241`). Its magic is the low 32 bits of the param's own address minus
  1060003575 (`Export.cpp:102`).
- `NpCommerceDialogParam`, 128 bytes (`CommonDialog.hpp:169-185`): base (0), `u32 size` (48),
  `i32 userId` (52), `u32 mode` (56), `u32 option` (60), `const char *const *products` (64),
  `u32 productCount` (72), `u32 padding` (76), `u64 argument` (80), `u64 userData` (88),
  `u8 reserved[32]` (96). The size, `products` at 64 and `userData` at 88 are asserted by the
  source; Ariel also asserts `reserved` at 96.
- `NpCommerceDialogResult`, 48 bytes (`CommonDialog.hpp:158-167`): `i32 result` (0),
  `u8 authorized` (4), `u8 padding[3]` (5), `u64 userData` (8), `u8 reserved[32]` (16).
- The login list: `sceUserServiceGetLoginUserIdList` (Ariel's `user_service.c`, one user
  `ARIEL_INITIAL_USER`); a user is logged in when the call returns 0, the id is not -1 and a slot
  holds it (`Export.cpp:26-29`).
- The SDK version gates: `0x01700000` (`Export.cpp:33, :40, :44, :46, :134`) and `0x03500000`
  (`:46`).

## The SDK version

The source reads the executable's `PT_SCE_PROCPARAM` +0x10 (`Export.cpp:19-24`), which
`research/libkernel-spec/time_process.md` names the PS4 SDK version. Ariel reads +0x14, the PS5
(Prospero) SDK version, as `system/libs/app_content.c` does (`research/libSceAppContent-spec.md`,
"The SDK gate"). Title E's `eboot.bin` has +0x10 `0x11090001` and +0x14 `0x08000041`: both are
above both gates, so the choice does not change title E's answers. With no `PT_SCE_PROCPARAM` the
version reads 0 (below both gates), as in `app_content.c`.

## Per function

| Function | Behaviour, in check order | Source |
|---|---|---|
| `Initialize` | NONE -> INITIALIZED, 0; any other state: ALREADY_INITIALIZED | `Export.cpp:89-93` |
| `Open(param)` | null: ARG_NULL; base size not 48, base magic wrong or base reserved not zero: INVALID_ARGUMENT; NONE: NOT_INITIALIZED; `validateParam` fails: INVALID_ARGUMENT; else userData kept, FINISHED, 0 (from INITIALIZED or FINISHED: no BUSY check) | `Export.cpp:95-109` |
| `UpdateStatus` | the status | `Export.cpp:111-113` |
| `GetStatus` | the status | `Export.cpp:115-117` |
| `GetResult(result)` | null: ARG_NULL; NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED; else writes result USER_CANCELED, authorized 0, userData from the last good Open; from SDK `0x01700000` zeroes `reserved[32]`; never writes `padding[3]`; **returns USER_CANCELED (1)** | `Export.cpp:119-143`, `test :28-38` |
| `Close` | NONE: NOT_INITIALIZED; not RUNNING: NOT_RUNNING; RUNNING -> FINISHED, 0 | `Export.cpp:145-150` |
| `Terminate` | any state -> NONE; it was NONE: NOT_INITIALIZED, else 0 | `Export.cpp:152-156` |
| `HidePsStoreIcon` | 0; Ariel records "hidden", keeps the last position | `Export.cpp:158-160` |
| `ShowPsStoreIcon(pos)` | 0, `pos` not checked; Ariel records "shown at pos" | `Export.cpp:162-165` |

`validateParam` (`Export.cpp:31-50`), with `sdk` the version above:

1. From `0x01700000` (`:33`): size not 128, a reserved byte set, the user not logged in (or -1),
   or option above 7: refused. Below it none of these four is read.
2. By mode (`:34-49`), `n` = productCount, "list" = products not null:

| Mode | Accepted | Line |
|---|---|---|
| 0 | `n <= 1` and list given exactly when `n != 0` | `:35-36` |
| 1 | `n == 1` and a list | `:37-38` |
| 2 | `n <= 1`; `n == 1` needs a list; `n == 0` with a list is accepted only below `0x01700000` | `:39-40` |
| 3 | `1 <= n <= 10` and a list | `:41-42` |
| 4 | `n <= 10`; `n != 0` needs a list; `n == 0` with a list accepted only below `0x01700000` | `:43-44` |
| 5 | `n == 0`, and from `0x03500000` argument `== 1`; below it `(argument & 3) != 0`, and from `0x01700000` also `argument < 4` | `:45-46` |
| other | refused | `:47-48` |

The base param check has no SDK gate (`:102`). The products list is not read, only its pointer
(the source does not copy the product labels: `debt :18`). The padding word is not read.

RUNNING is never entered (Open finishes at once), so Close's success path is unreachable; it is
kept as the source has it, so the code matches the console's machine once a drawn dialog runs.

## The PS Store icon getter

`bool ariel_np_commerce_ps_store_icon(int32_t *pos)` (`system/libs/np_commerce.h`): true from a
`sceNpCommerceShowPsStoreIcon` until the next `sceNpCommerceHidePsStoreIcon`, false before any
Show. When `pos` is not null it receives the position the last Show was given (0 before any Show),
left unchanged by Hide, not range-checked. The state and the position are one atomic 64-bit word
(bit 32 shown, bits 0-31 the position), so a reader on any thread sees a consistent pair with no
lock and no wait (the HUD rule: the overlay never costs the title). The icon state is independent
of the dialog's status. Internal to Ariel: no PS5 library exports it, and the SDK does not
declare it.

What the source's note records of real titles (`debt :11`): four of its 38 relinked titles call
Show and Hide; one sets layout 2 first and shows at position 0, three pass a position read from a
structure; each calls Hide once. The values of `SceNpCommercePsStoreIconPos` are not in the
named sources, so the getter returns the raw value.

## The two AnyPS5 trees

`diff` of `6c1efc7` and `5e58891` `Export.cpp`, every difference:

| Point | `6c1efc7` | `5e58891` | Ariel |
|---|---|---|---|
| Constants | status, result and error values local (`:16-27`) | from `CommonDialog.hpp:252-267` | the same values |
| Open, the param | read in place; base checked by `ValidateCommonDialogBaseParam(param->base)` (`:109`), whose magic is taken against `&param->base`, the same address as `param` | copied in through a probe first, unreadable: ARG_NULL with errno kept (`:97-101`); the base checked inline against the guest address `param` (`:102`) | read in place, checked against `param`; unreadable faults |
| Open, the rest | NOT_INITIALIZED (`:110`), `validateParam(*param)` (`:111`), userData from the guest (`:112`) | NOT_INITIALIZED (`:103`), `validateParam(localParam)` (`:104`), userData from the copy (`:105`) | as both |
| Open2 | the same change (`:181-184` vs `:173-182`) | | not implemented |

`validateParam`, `validateParam2`, GetResult, Close, Terminate and the icon functions are
identical (offset by 12 lines). Both trees check the base param before NOT_INITIALIZED
(`6c1efc7 :109` then `:110`; `5e58891 :102` then `:103`).
The only change in behaviour is the copy-in probe, a host-safety fallback (`debt :5`), which
Ariel does not take (its convention below). Following `5e58891` therefore changes no answer Ariel
gives; it is followed for the line numbers and because it is the newer tree.

## Guest pointers

Ariel's convention (`random.c`, `signin_dialog.c`, `np_auth_authorized_app_dialog.c`): an
unmapped pointer is not detected; the title faults. A null pointer answers as the source answers
(ARG_NULL for the param and the result). In firmware 13.42 GetResult tests the pointer for null and
nothing else, then uses it (`debt :9`: seen in the disassembly, no measurement), which is what
Ariel does; the source's INVALID_ARGUMENT on an unwritable result
(`Export.cpp:127-139`) is its host fallback.

## Not done, with the reason

- **PsnDialogNotice.** The source's Open offers AnyPS5's own host notice that the feature needs
  PlayStation Network (`Export.cpp:107`, `debt :10`): not console behaviour. Class C has no UI.
- **The product labels and the argument's meaning** are validated, not used: no store is drawn
  (`debt :16, :18`).

## Tests

`system/test_np_commerce.c` follows `GuestNpCommerceDialog.cpp` for `sceNpCommerceDialogOpen`, in
its order: the user service initialised (`:101`); the state before Initialize, ARG_NULL,
NOT_INITIALIZED (`:108-128`); Initialize, again (ALREADY_INITIALIZED), Terminate, Close
NOT_RUNNING, GetResult NOT_FINISHED and null (`:130-146`); Open, status FINISHED, the cancelled
result with userData (`:154-157`, done with Open instead of Open2); Close NOT_RUNNING leaving
FINISHED (`:159-160`); the base size, size, option 8, reserved, userId -1 refusals (`:176-190`);
the mode sweep, modes 0-6 by 0-11 products by list or none (`:191-210`); modes 1000 and 1001
(`:243-248`); mode 5 arguments 0-4 at `0x03500000` (`:249-255`); `0x01700000` argument 3 with the
reserved bytes zeroed (`:256-261`); below the gate (`0x016FFFFF`, the reference uses `0x01600000`) Open with size 0, option 100, userId -1,
reserved set and argument 7 accepted, the reserved bytes kept (`:262-270`); Terminate twice and
every call after (`:274-283`); the user service terminated (`:285`).

Added, from `Export.cpp`: the order before Initialize (a bad base is INVALID_ARGUMENT, a bad size
or mode with a good base is NOT_INITIALIZED: `:102-104`); a copy of a good param at another
address keeps a stale magic (`:102`); size 127, reserved[0], userId 42; refusals leave the status;
option 7 and a set padding word accepted; Open again on a finished dialog; the mode sweep also
with argument 1 at `0x03500000` and at `0x016FFFFF` (mode 2 and 4 with no products and a list:
accepted below the gate, refused at it; mode 5 below `0x01700000`); mode 5 arguments 0-7 at
`0x034FFFFF` (1, 2, 3 accepted); mode 5 arguments 4 and 5 below `0x01700000`; the gate inclusive
at `0x01700000` (size 0, option 8 refused); the base still checked below the gate; no procparam;
one whole NONE -> INITIALIZED -> FINISHED -> NONE cycle; the user not logged in, refused at
`0x03500000` and accepted at `0x016FFFFF`; the icon state through the getter (before any Show,
Hide first, Show 2, Show -5, Show 0, Hide keeping the position, the null-`pos` form, independent
of the dialog). 627 checks, 0 bad.

Left out: the unmapped-pointer probes (`test :31, :111-116, :147-152, :163-168`), which would
fault under Ariel's convention; the notice checks (`:41-93`); Open2 and InitializeInternal lines.

- **Control 1**: after a good GetResult, one bit of the userData is flipped; the result check must
  reject it (`[np_commerce] control (must fail): a changed userData fails the result check: seen`).
- **Control 2**: one reserved byte left at the 0x33 fill; the result check must reject it.
- **Library mutations** (`NP_COMMERCE_MUTATION`, `system/Makefile`, run by `check`; each must make
  the test fail): 1 GetResult answering 0 (9 bad); 2 userData not returned (5); 3 mode 3 accepting
  11 products (3); 4 Show not recording the state (7); 5 Initialize twice accepted (1); 6 the
  result's reserved bytes not zeroed from `0x01700000` (4); 7 NOT_INITIALIZED checked before the
  base param (4); 8 the `0x01700000` gate ignored, its checks applied below it (5).

## Deviations

- The SDK version field: +0x14, not the source's +0x10 (above; no change for title E).
- Unmapped pointers fault instead of the source's host fallbacks (above).
- The icon state is recorded (the source discards it); the answers are the same.

## Open

- **GetResult's return value.** The source returns USER_CANCELED (1) on success (`Export.cpp:142`,
  `test :32`), as for the authorised-app dialog; the console's value is unmeasured.
- **Validation order.** The base param before the status and the rest after it is the source's
  order; not measured on the console.
- Which SDK version field the console's library reads for these gates is not known from the named
  sources.
- The meaning of the `pos` values, and how the console draws the icon: the system UI track's,
  with `SetPsStoreIconLayout` if a title imports it.
- Title E's call sites were not read: whether it opens the store, and with which mode.
- Close's success path is unreachable until something enters RUNNING; untested.
