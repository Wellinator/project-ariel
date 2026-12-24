# libSceContentExport specification (Part III, title F, 2026-12-03)

Scope: the 2 libSceContentExport functions title F imports, as Ariel supplies them
(`system/libs/content_export.c`): `sceContentExportInit2` (`0GnN4QCgIfs`) and
`sceContentExportTerm` (`+KDWny9Y-6k`); each NID checked against its name by
`system/check_nids.py`. The library lets a title hand a file it made (a picture, a clip, a
replay) to the console's media library, through export sessions (Start, From / FromData,
Finish). Class B (`docs/DECISIONS.md` 2026-12-03): Ariel has no media library and supplies no
session function, so the library is set up and nothing is ever exported.

## Sources

Evidence levels per `docs/PS5-ALIGNMENT.md`, "When the sources disagree".

- **AnyPS5** `1891347` `docs/dev/debt/libSceContentExport.md`, `core/libs/prx/libSceContentExport/
  Export.cpp`, `core/libs/SceTypes.hpp`: the 0x30-byte `ContentExportInitParam2` (malloc function
  0, free function 8, user data 0x10, buffer size 0x18, reserved 0x20 and 0x28); `0x809D3004`
  "not initialized", read in the 4.03 firmware module, where FromData tests it on entry (rank 4);
  Term answers it before
  Init and `0x809D3003` (busy) while sessions are open. Its Init2 throws, rather than answering,
  for no block, a missing allocator, a reserved word set and a second Init, and does not check the
  buffer size. GPL-2.0: read, no code copied.
- **shadPS4** `8317cf4` `src/core/libraries/content_export/` (PS4, emulator code): the same 0x30
  layout; Term before Init `0x809D3004`; Init2 answers `0x809D3005` to a second Init and
  `0x809D3016` to no block, a missing allocator, a reserved word set or a buffer size from 1 to
  0xff. A PS4 emulator's choice, not a reading of the PS5's module.
- **Title F's eboot.bin** (read statically, 2026-12-03; rank 2): see below.

## Title F's calls

- **Init2**, one site in its share object's init (`eboot.bin+0x65adf30`, after a system module
  load of 0xa6): a 0x30-byte stack block, the malloc and free function pointers at 0 and 8 (title
  functions `+0x65adcf0`, `+0x65add80`), the rest 0 (no user data, buffer size 0, reserved 0); the
  result is ignored.
- **Term**, two sites (the object's teardown `+0x65ae140` and the global teardown `+0x6567880`),
  first in each teardown sequence, no argument, the result ignored. Title F imports no session
  function.

### What each answer rests on (review 2026-12-03)

- The meaning of `0x809D3004` ("not initialized"): rank 4, AnyPS5's reading of the firmware
  module's preamble (FromData).
- That **Term** answers it before Init, and that **Init2** answers 0 to title F's block: AnyPS5's
  code (its note lists Term among "Silent stubs") and shadPS4's PS4 code agree. Whether the two
  are independent is not known (AnyPS5 cites shadPS4 elsewhere), so this is rank 6 (one emulator
  in effect), rank 5 only if they are independent. Title F ignores both results, so neither
  answer changes its path.

## The functions

- **Init2** `(block)`: title F's block, or any with both allocators, reserved words 0 and a buffer
  size 0 or from 0x100 (where both sources accept) -> 0, set up; the block is kept
  (allocator and user data), never called (Ariel allocates on the host). **Stops, named**: no
  block, a missing allocator, a reserved word set, a second Init (AnyPS5 throws: no PS5 answer;
  only shadPS4's PS4 code answers), a buffer size from 1 to 0xff (the sources disagree).
- **Term** `()`: set up -> 0 (no session ever exists, so never busy); not set up -> `0x809D3004`.

## Deviation from the console

Ariel has no media library: nothing a title exports reaches one, and the library's allocator
callbacks are never called (the console's module allocates its session state through them).
Recorded in `docs/PS5-ALIGNMENT.md`.

## Test

`system/test_content_export.c` (`make -C system check`): the 7 stops (each in a child), a buffer of
0x100 and user data taken, title F's life (Init2 with its block, Term), Term before Init2 and
twice, a new life after Term; 18 checks. Controls: a run without a stop told apart from one that
stops, Term ending the set-up state. Mutants (the reserved check removed, every non-zero buffer
stopping, Term answering 0 always, the repeat check removed) fail 2, 1, 3 and 2 checks.
