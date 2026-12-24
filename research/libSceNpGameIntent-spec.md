# libSceNpGameIntent specification (Part III step 5, 2026-11-07)

Scope: the libSceNpGameIntent functions title A calls, as Ariel supplies them
(`system/libs/np_game_intent.c`). A game intent is how the system hands a title an activity to
launch into or a session to join. Title A's `PSN.prx` imports four: `sceNpGameIntentInitialize`
(`PSN.prx+0x5fec`), `sceNpGameIntentTerminate` (NID `0HBYxYAjmf0`, named by hash),
`sceNpGameIntentReceiveIntent` (`+0x639b`, only on the system event `0x10000017`) and
`sceNpGameIntentGetPropertyValueString` (six calls reading the received intent).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 4 for what
the 13.42 traces show; rank 6, AnyPS5 alone, for Initialize not being checked.

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceNpGameIntent/Export.cpp`, its note `docs/dev/debt/libSceNpGameIntent.md`,
which records firmware 13.42 traces). Kyty `4733b7e` has none of these functions. Nothing here was
measured on a PS5 by this project.

The NP is offline (the author's decision, 2026-11-07): no intent ever arrives.

Error codes (Export.cpp:11-14): `0x80553802` not initialised, `0x80553804` invalid argument,
`0x80553806` intent not found, `0x80553807` value not found.

## Functions

- `int sceNpGameIntentInitialize(const SceNpGameIntentInitParam *)`: marks the library initialised;
  the parameter is not checked (AnyPS5). Title A passes 0x28 bytes, the first word its size, the
  rest zero.
- `int sceNpGameIntentTerminate(void)`: clears the mark.
- `int sceNpGameIntentReceiveIntent(SceNpGameIntentInfo *info)`: before Initialize `0x80553802`,
  ahead of any argument check (13.42 trace); a null info or a size word other than `0x4140`
  `0x80553804` (13.42 trace; title A sets `0x4140` at +0 and clears the 0x4138 bytes after it).
  Offline no intent waits: the user id at +8 becomes -1 and the answer is `0x80553806`. AnyPS5
  also clears its own intent fields, laid out for a 0x560-byte structure that does not match the
  receiver's size; the PS5's layout past +0xc is not known, so Ariel leaves those bytes as the
  title set them.
- `int sceNpGameIntentGetPropertyValueString(const SceNpGameIntentData *, const char *key, char
  *value, size_t size)`: before Initialize `0x80553802`; a null data, key or value, an empty key or
  a size of 0 `0x80553804` (13.42 trace); else the value becomes `""` and the answer is `0x80553807`.

## Test (`system/test_np_game_intent.c`, 17 checks, in `make -C system check`)

Both calls refused before Initialize, even with null arguments; title A's parameter; the size
checks (null, AnyPS5's 0x560); no intent, user id -1 at +8, bytes at +0xc and past 0x4140
untouched; the property's argument checks and the emptied value; refused again after Terminate.
Control: the size the title clears, 0x4138, must be refused.

## On the board

- `20261107-204445-system` (`run-a`): PSN.prx initialises the library, loads system module 0xcc
  and stops at libSceGameUpdate `YJtKLttI9fM` (name not known) from `PSN.prx+0xc3ec`.
