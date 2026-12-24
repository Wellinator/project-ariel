# libSceGameLiveStreaming specification (Part III, title F, 2026-12-03)

Scope: the 2 libSceGameLiveStreaming functions title F imports, as Ariel supplies them
(`system/libs/game_live_streaming.c`): `sceGameLiveStreamingInitialize` (`kvYEw2lBndk`, title
F's third board run's stop) and `sceGameLiveStreamingTerminate` (`9yK6Fk8mKOQ`); each NID checked
against its name by `system/check_nids.py`. The library is the title's side of the console's live
broadcast: the player streams the game to an online service from the system's menu, and the
title can read the broadcast's state, set what it permits and react to viewers. Class B of the
coverage table (`docs/DECISIONS.md` 2026-11-09): broadcasting needs PSN, refused by decision
(2026-11-10), so on Ariel nothing is ever on air. The library's other functions (about 50, among
them `GetCurrentStatus2` and `GetProgramInfo` that other titles import) are not part of this step.

## Sources

Evidence levels per `docs/PS5-ALIGNMENT.md`, "When the sources disagree".

- **AnyPS5** `1891347` `docs/dev/debt/libSceGameLiveStreaming.md` and
  `core/libs/prx/libSceGameLiveStreaming/Export.cpp`: a reading of the firmware module (rank 4, a
  third party's firmware disassembly). Initialize takes a heap size of 0x4000 and no other, and a
  wrong size is reported even when the library is already initialized; the error values `0x80A00002`
  (invalid argument), `0x80A00003` (already initialized), `0x80A00004` (not initialized; the note
  gives it as Terminate's answer before Initialize and as the answer of every function that needs
  the module's service client, which only Initialize creates). GPL-2.0: read, no code copied; the
  values are facts.
- **shadPS4** `8317cf4` `src/core/libraries/game_live_streaming/`: the PS4 library, every
  function a logged stub; no answer to compare.
- **Title F's eboot.bin** (read statically, 2026-12-03: stubs from DT_JMPREL with `tools/ps5scan`,
  the code with objdump). Rank 2 for what the title passes and does with the answer.

What no source gives: the console's broadcast service itself (registration, the heap's use,
asynchronous readiness). Nothing in title F's two calls depends on it.

## Title F's calls

- **Initialize**, one site `eboot.bin+0x65adfe9`, in its share object's init `+0x65adf30` (reached
  once, from the owner's construction): `heap size = 0x4000`; **the result is ignored**. Before it,
  in order: four system module loads (0x10f, 0x85, 0x81, 0xd3), `sceShareInitialize(0x20000, 700,
  0x1fff)`, `sceShareRegisterContentEventCallback`; after it: libSceSharePlay
  `sceSharePlayInitialize(0, 0x1800)`, module load 0xa6, libSceContentExport
  `sceContentExportInit2` with a 0x30-byte block (two function pointers at 0 and 8, the rest 0);
  every result ignored.
- **Terminate**, two sites (`+0x65ae14e` in the share object's teardown `+0x65ae140`, vtable slot
  `+0x18`; `+0x6567891` in a global teardown `+0x6567880`), no argument, **the result ignored**,
  no guard before either: ContentExport Term, SharePlay Terminate, GameLiveStreaming Terminate,
  Share Unregister, Share Terminate. Whether both teardowns can run for one object was not
  established (no caller of slot `+0x18` found in the code read).

## The functions

- **Initialize** `(heap size)`: a size other than `0x4000` -> `0x80A00002`, checked first; set up
  already -> `0x80A00003`; else 0, the library is set up (`ariel_gls_initialized()`). Ariel makes
  no heap and registers with no service: nothing is ever on air.
- **Terminate** `()`: set up -> 0, the library is down; not set up -> `0x80A00004`.

No path stops the run: both functions' answers on every path come from the module's reading.

## Deviation from the console

Ariel has no broadcast service: Initialize registers with nothing and allocates no heap; a title
sees a library set up with no broadcast, ever. Recorded in `docs/PS5-ALIGNMENT.md`.

## Test

`system/test_game_live_streaming.c` (`make -C system check`): Terminate before Initialize, sizes 0,
0x3fff, 0x8000 refused (and the size's error even while set up), title F's life (Initialize
0x4000, Terminate), a second Initialize and a second Terminate, a new life after Terminate; 16
checks. Controls: the three answers told apart, Terminate ending the set-up state. Mutants (the
size check removed, the repeat check removed, Terminate answering 0 always) fail 7, 2 and 3
checks.
