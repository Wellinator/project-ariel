# libSceSharePlay specification (Part III, title F, 2026-12-03)

Scope: the 3 libSceSharePlay functions title F imports, as Ariel supplies them
(`system/libs/share_play.c`): `sceSharePlayInitialize` (`isruqthpYcw`), `sceSharePlayTerminate`
(`UaLjloJinow`) and `sceSharePlayGetCurrentConnectionInfoA` (`+MCXJlWdi+s`); each NID checked
against its name by `system/check_nids.py`. Share Play lets a friend watch or play the game
remotely: the console streams it to them through PSN. Class B (`docs/DECISIONS.md` 2026-12-03):
PSN is refused by decision (2026-11-10), so on Ariel no one ever connects. The library's other
functions are not part of this step.

## Sources

Evidence levels per `docs/PS5-ALIGNMENT.md`, "When the sources disagree".

- **AnyPS5** `1891347` `docs/dev/debt/libSceSharePlay.md` (rank 4, a reading of the firmware
  module). Initialize: the size counts only when a heap is given, and must then be 0x1800 or more; a
  second Initialize is `0x810E0003`. Terminate with the library not initialized is `0x810E0004`.
  GetCurrentConnectionInfoA: an uninitialized library is reported before a bad pointer; the result
  is 72 bytes, at first all zero apart from the two user ids, which are -1. The error values
  (`0x810E0001` invalid arguments, `0x810E0003`, `0x810E0004`) and the 72-byte layout (status 0,
  mode 4, two 20-byte online ids, host and visitor account ids at 0x30 and 0x38, host and visitor
  user ids at 0x40 and 0x44) from its `Export.cpp` and `core/libs/SceTypes.hpp`. GPL-2.0: read, no
  code copied; values and offsets are facts. Its
  `docs/dev/debt/changes/docs-shareplay-connectioninfo-noinit.md` adds a **measurement on a PS5**
  (firmware 11.60, a payload process; "a title process may differ"): before Initialize,
  GetCurrentConnectionInfoA answered `0x810E0004` and wrote nothing, whatever the pointer (good,
  null and 0x10 were tried), so the state is checked before the pointer (a measurement on the
  console, by a third party, in a payload process). Its `0x810E0001` for an unwritable pointer after
  Initialize is, by its own note, a host-safety fallback with the console unmeasured: not used. The
  order of the two Initialize checks (repeat first, then the heap) is its code's, not stated by the
  note (level 6 for that order; title F's call meets neither).
- **shadPS4** `8317cf4` `src/core/libraries/share_play/shareplay.h` (PS4): the same two error
  values; a 0x48-byte ConnectionInfoA with the user ids at 0x18 and 0x2c (no account ids). Not
  used: title F's own code (below) reads the ids at AnyPS5's offsets.
- **Title F's eboot.bin** (read statically, 2026-12-03; rank 2 for what it passes and reads).

## Title F's calls

- **Initialize**, one site `eboot.bin+0x65adff8` in its share object's init (right after
  `sceGameLiveStreamingInitialize`): `heap NULL, size 0x1800`; the result is ignored.
- **Terminate**, two sites (`+0x65ae149` in the object's teardown, vtable slot `+0x18`;
  `+0x656788c` in a global teardown), no argument, the result ignored, no guard.
- **GetCurrentConnectionInfoA**, one site `+0x65ae2e4`, **polled every frame** from the object's
  update (vtable slot `+0x30`, gated by a byte init sets to 1) until Terminate: a 72-byte stack
  buffer (the size its frame leaves). Non-zero result: whatever the code, state and mode -2,
  the buffer not read. Zero: the user ids at **0x40 and 0x44** are compared with -1 and, when
  not -1, looked up in the game's user table; the status at 0 (0 = no session; 1 or 2 a
  session; else -2) and, only with a non-zero status, the mode at 4 (below 3, else -2). Offsets
  8 to 0x3f are never read. With status 0 the title passes mode -3 to its own mode setter.

## The functions

- **Initialize** `(heap, heap size)`: set up already -> `0x810E0003`; a heap with a size below
  `0x1800` -> `0x810E0001`; else 0, set up (`ariel_share_play_initialized()`). Ariel allocates
  nothing and connects to no service.
- **Terminate** `()`: set up -> 0, down; not set up -> `0x810E0004`.
- **GetCurrentConnectionInfoA** `(info)`: not set up -> `0x810E0004` (before the pointer, measured);
  a null pointer after Initialize **stops the run, named** (no PS5 answer); else the 72 bytes
  written: all zero, user ids at 0x40 and 0x44 = -1; 0. Title F then records no session and no
  users.

Every other answer on these paths comes from the module's reading or the measurement.

## Open (review 2 of 2026-12-03)

That GetCurrentConnectionInfoA answers 0 with the empty info after Initialize on a console with
no connection rests on AnyPS5's module reading alone (rank 4). The same note says the library's
other exports answer `0x810E0004` while the module's connection state is not 2; if this one did
too on a console, title F would set mode -2 instead of -3 (it reads nothing else then). Not
measured; a rank 1 or 2 finding reopens it.

## Deviation from the console

Ariel has no Share Play: no service, no heap, never a session. Recorded in
`docs/PS5-ALIGNMENT.md`.

## Test

`system/test_share_play.c` (`make -C system check`): the answers before Initialize (the buffer
untouched, the state's error before the pointer's), the heap rule (a heap below 0x1800 refused, a
null heap with any size taken), title F's life (Initialize(NULL, 0x1800), polls, Terminate), the
72 bytes exactly, a repeated Initialize and Terminate, the null pointer after Initialize
stopping (a buffer not); 28 checks (review fix 2026-12-03: that path answered AnyPS5's host
fallback 0x810E0001 before). Controls: title F's reading of
the answer tells the PS4 layout apart from "no session", and sees a session when the status is
not 0. Mutants (host user id not written, the PS4 offsets, the size checked with a null heap, the null-pointer stop removed,
the state not checked) fail 3, 5, 2, 1 and 4 checks.
