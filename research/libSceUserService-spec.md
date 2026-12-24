# libSceUserService specification (Part III, 2026-11-07)

Scope: the 14 libSceUserService functions title A's executable imports (title B's executable
imports 3 of them, title A's `CommonDialog.prx` 1), as `system/libs/user_service.c` supplies
them. The author approved implementing it directly with the options closest to the PS5
(2026-11-07, "Prossiga ... aplique as abordagens recomendadas que mais se aproximam do PS5").

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`, read, not copied: AnyPS5 `6c1efc7`,
`core/libs/prx/libSceUserService/UserService.hpp:9-34` (records, codes, the initial user id),
`Export.cpp:30-80, 298-475` (the functions), `core/libs/SceTypes.hpp:2260-2279` (records),
`docs/dev/debt/libSceUserService.md:145-151` (values its authors **measured on a PS5**, firmware
13.60, or read from firmware 13.42 / 13.60 disassembly); Kyty `4733b7e`
`source/emulator/src/Libs/LibUserService.cpp` (initial user 1, one login event, name "Kyty").

## The model

The console owns the users: a title asks which user launched it (the initial user), which users
are logged in, and reads that user's name and settings. Ariel has no user accounts yet
(`PRODUCT.md`), so it has **exactly one user, the initial one, always logged in**:

- id **`0x10000000`** (`ARIEL_INITIAL_USER`, `system/libs/process.h`): AnyPS5's value. Kyty uses
  1; the console's value is not in either source. libScePad maps this id to pad port 0
  (`research/libScePad-spec.md`), so the two libraries must agree, and do through the macro.
- name **"Player"** (AnyPS5's initial user name; Ariel has no account name to report).
- every setting at the PS5's measured default (below).

## Facts used

- **Error codes** (`UserService.hpp:15-27`): NOT_INITIALIZED `0x80960002`, ALREADY_INITIALIZED
  `0x80960003`, INVALID_ARGUMENT `0x80960005`, NO_EVENT `0x80960007`, NOT_LOGGED_IN `0x80960009`,
  BUFFER_TOO_SHORT `0x8096000a` (the four last written there as negative decimals), and
  `0x80960105` for a user id the console does not know (measured on a PS5 13.60; its name is not
  known, AnyPS5 calls it UNKNOWN_USER).
- **Records:** `SceUserServiceInitParam` `{int32 priority}`, 4 bytes; `SceUserServiceEvent`
  `{uint32 eventType; int32 userId}`, 8 bytes, type 0 login, 1 logout;
  `SceUserServiceLoginUserIdList` `{int32 userId[4]}`, -1 for an empty slot;
  `SceUserServiceGamePresets`, 40 bytes: `uint64 thisSize` then 8 `uint32` (difficulty, priority,
  four view inversions, subtitles, audio language). Asserted in `user_service.c`.
- **Measured on a PS5 (13.60), per the AnyPS5 note:** `sceUserServiceGetAgeLevel` returns
  `0xFFFFFFFF` for a user with no parental restriction. The six accessibility getters report **0, 0,
  1, 1, 0, 1** (chat transcription, press-and-hold delay, trigger effect, vibration, zoom enabled,
  zoom follow focus) for a user with default settings. All seven answer NOT_LOGGED_IN when the user
  is not logged in; a null output pointer does not change that.
- **From firmware 13.42 disassembly (AnyPS5 note):** `sceUserServiceGetGamePresets` checks a null
  output (INVALID_ARGUMENT) before the user. All-zero presets mean "not specified" (the title
  uses its own defaults).
- **AnyPS5's model, not measured:** `sceUserServiceInitialize` takes a null param or a priority in
  `0x100..0x2FF` (else INVALID_ARGUMENT), ALREADY_INITIALIZED the second time, and queues one
  login event per logged-in user; `sceUserServiceGetEvent` pops one or returns NO_EVENT;
  `sceUserServiceGetLoginUserIdList` and `GetEvent` return NOT_INITIALIZED before it;
  `sceUserServiceGetInitialUser` and `GetUserName` do not check it. `GetUserName`: null ->
  INVALID_ARGUMENT, unknown user -> `0x80960105`, a buffer under 17 bytes is zeroed and gets
  BUFFER_TOO_SHORT. `sceUserServiceTerminate`: NOT_INITIALIZED if not initialised, else clears the
  queue. Titles drain events until a nonzero result (the AnyPS5 note, six titles disassembled).

## Functions

| Function | NID | Used by | Ariel |
|---|---|---|---|
| sceUserServiceInitialize | `j3YMu1MVNNo` | A, B | priority check; once; queue the initial user's login |
| sceUserServiceTerminate | `bwFjS+bX9mA` | A | NOT_INITIALIZED or clear |
| sceUserServiceGetInitialUser | `CdWp0oHWGr0` | A, B, A's CommonDialog.prx | `0x10000000` |
| sceUserServiceGetForegroundUser | `eNb53LQJmIM` | H (lot 11) | `0x10000000`, the only user; null INVALID_ARGUMENT; no Initialize check (AnyPS5 `Export.cpp:492-498`); H reads it at `eboot.bin+0xafa24` and `+0xb62d8` |
| sceUserServiceGetLoginUserIdList | `fPhymKNvK-A` | A, B | `{0x10000000, -1, -1, -1}` |
| sceUserServiceGetEvent | `yH17Q6NWtVg` | A | the login once, then NO_EVENT |
| sceUserServiceGetUserName | `1xxcMiGu2fo` | A | "Player" |
| sceUserServiceGetAgeLevel | `woNpu+45RLk` | A | `0xFFFFFFFF` (measured default) |
| sceUserServiceGetGamePresets | `-sD02mFDBh4` | A | all fields 0; `thisSize` left as the title wrote it |
| sceUserServiceGetAccessibilityChatTranscription | `rnEhHqG-4xo` | A | 0 (measured default) |
| sceUserServiceGetAccessibilityPressAndHoldDelay | `ZKJtxdgvzwg` | A | 0 (measured default) |
| sceUserServiceGetAccessibilityTriggerEffect | `-3Y5GO+-i78` | A | 1 (measured default) |
| sceUserServiceGetAccessibilityVibration | `qWYHOFwqCxY` | A | 1 (measured default) |
| sceUserServiceGetAccessibilityZoomEnabled | `hD-H81EN9Vg` | A | 0 (measured default) |
| sceUserServiceGetAccessibilityZoomFollowFocus | `O6IW1-Dwm-w` | A | 1 (measured default) |

Board-free test: `system/test_user`, 91 checks; a control sees Kyty's user id 1 as not the
foreground user; its first control asks for a second user's age level,
which must answer NOT_LOGGED_IN.

## Open

- The console's own initial user id (not in either source): Ariel keeps AnyPS5's `0x10000000`.
- When Ariel gets user accounts (the system UI track), the name, the settings and login /
  logout events come from the system instead of these constants; a pad disconnect does not log
  the user out (AnyPS5 models that only as an option; not measured).
- `GamePresets.thisSize` is not checked (AnyPS5 does not either); what the console does with a
  wrong size is unknown.
