# libScePlayGo specification (Part III, task 3, 2026-11-11)

Scope: the 15 libScePlayGo functions title C imports, `GetToDoList` (title D) and `SetToDoList`
(title F), as Ariel supplies them
(`system/libs/playgo.c`): the title's view of its own installation (which chunks of the package
are on the disk, how far a download is, how fast it runs). Class B of the coverage table
(`docs/DECISIONS.md`, 2026-11-09): the answer of a console where the title is **fully
installed**. Every chunk is local and fast, nothing is pending, the ETA is 0. Nothing is
downloaded and nothing is queued. libScePlayGoDialog (class C, 5 functions) is not here; title C
has not reached it.

## Sources

None of them was measured on a PS5 by this project. Evidence levels per `docs/PS5-ALIGNMENT.md`,
"When the sources disagree".

- **pgo_stub** `c95dec777563` (github.com/drakmor/pgo_stub, `library.h`, `library.cpp`,
  README): a replacement libScePlayGo module built for PS5 targets. It gives every error code,
  the constants and the order of the checks. Its README says that "the local original PS5 PlayGo
  reference checks pointers before the count and rejects counts outside 1..1000", and that its
  own acceptance of empty lists is an extension. Where it states its own extension, Ariel follows
  the original it describes. Level 4 (third-party reading, source not named).
- **AnyPS5** `6c1efc7` (`core/libs/prx/libScePlayGo/Export.cpp`, its tests
  `core/libs/tests/GuestPlayGo.cpp`, its note `docs/dev/debt/libScePlayGo.md`). The note gives
  the chunk count of `sce_sys/playgo-chunk.dat`, identified on four dumps. It also says that
  pgo_stub and a third project (rps5e) check initialisation and the Initialize buffer where
  AnyPS5 itself does not. Level 5. GPL-2.0: read, no code copied.
- **Kyty** `4733b7e` (`Emulator/Libs/Errno.h`, `Libs/LibPlayGo.cpp`): PS4. The same codes
  0x80B20001-0x80B20011, and the same handle 1 and locus 3 for an installed chunk.
- **Title C's eboot.bin**: the call sites, read statically (below).

## Values

Error codes (pgo_stub `library.h`; Kyty has the first seventeen with the same values):
`0x80B20004` invalid argument, `0x80B20005` not initialised, `0x80B20006` already initialised,
`0x80B20009` bad handle, `0x80B2000A` bad pointer, `0x80B2000B` bad size, `0x80B2000C` bad chunk
id, `0x80B2000D` bad speed, `0x80B20010` bad locus, `0x80B20024` bad optional type,
`0x80B20026` bad scenario configuration.

Constants (pgo_stub `library.h`): heap size 2 MiB (`SCE_PLAYGO_HEAP_SIZE`; title C passes
exactly 0x200000). Locus 0 not downloaded, 2 local slow, 3 local fast. Install speed 0
suspended, 1 trickle, 2 full. Optional chunk types 0 language, 1 scenario, 2 reserved. At most
5 scenarios and 64 languages. The handle is 1 in all three sources.

Structures (pgo_stub and AnyPS5 agree): the init parameters `{const void *buf; u32 size; u32
reserved}` (16 bytes), the progress `{u64 progress; u64 total}`, the optional chunk mask a single
`u64`.

## The chunk table

`sce_sys/playgo-chunk.dat` starts with `plgx` (AnyPS5 also accepts `plgo`). Its 16-bit value at
+0x0A is the chunk count, and the ids run from 0 to count - 1 (AnyPS5's note, identified on four
dumps; it does not explain the other fields). Title C's table says 1 chunk.

**Without a chunk table**: no source says what a console answers. With a replacement module in
`fakelib/` the module's answer is taken (below). With neither (title F's dump, 2026-12-07: its
`sce_sys/` holds no `playgo-*` file and it has no `fakelib/`), the package is **taken as fully
installed with chunk 0 only**: one chunk, id 0, locus 3; id 1 and up `0x80B2000C`. Both AnyPS5
versions list chunk 0 alone for a dump with no PlayGo files (`6c1efc7` `Export.cpp:49`,
`:189-205`; `1891347` `:53`, `:216-231`); they differ on other ids: `6c1efc7` stops at any
other id unless the user's `APS5_PLAYGO_UNLISTED_CHUNKS` answers (`:135-160`; Ariel's refusal
is that variable's "absent"), `1891347` accepts ids below 1000 as installed (`:169`, `:182`).
No console run (a known deviation, `docs/PS5-ALIGNMENT.md`). The author's decisions of
2026-12-07 (`docs/DECISIONS.md`): until then the run stopped there, named (title F's run ended
at that stop before its first flip); then "fully installed" with 1000 chunks listed (ids 0 to
999, pgo_stub's default; misattributed then to AnyPS5 `1891347`, which only accepts those ids),
which title F could not take: it opened
`re_chunk_000.pak` to `re_chunk_160.pak` (its package has `re_chunk_000.pak` alone) and then
overwrote one of its own rwlocks, Ariel faulting in `rw_lock` (`run-20261207-ninth`, private);
with chunk 0 only it went on past PlayGo (`run-20261207-tenth`). `test_playgo`: chunk 0 listed
in title F's call (size 1000), its locus 3, id 1 refused by GetLocus and SetToDoList; mutants
(1000 chunks, 0 chunks, the stop kept, the configuration file read for any module) each fail.

### A package with the pgo_stub stand-in (title D, 2026-11-22)

Title D's dump had libraries replaced. Its `sce_sys/` has no `playgo-*` file, and its `fakelib/` holds
eight replacement system libraries that a loader on a PS5 puts in place of the
console's. One is `libScePlayGo.sprx` (14390 bytes). Read statically, never loaded or run:

- A fake-signed SELF (magic `4f 15 3d 1d`, plaintext segments), 24 exports under libScePlayGo
  and 15 imports (14 of libSceLibcInternal: `fopen`, `fclose`, `fprintf`, `strtoull`, `strchr`,
  `strstr`..., 1 of libkernel: `__error`). It talks to no system service.
- Its strings: `PlayGo PRX stub`, version `0.5`, `/app0/playgo_stub.dat`,
  `/app0/playgo_snapshot.txt` and the 30 language names of pgo_stub's README. It is a build of
  **pgo_stub 0.5** (`b26083f`; the spec's other pgo_stub citations are the later `c95dec7`,
  0.6).
- `scePlayGoGetChunkId` disassembled (+0xe40) is the source's `pg_copy_chunk_ids` behind the
  lifecycle checks: `0x80B20005`, `0x80B20009`, a null count `0x80B2000A`, a null list writes the
  count, a size outside 1..65000 `0x80B2000B`, then min(count, size) ids.
- Source (`b26083f` `library.cpp:15`, `:341-346`, `:365-380`): without `/app0/playgo_stub.dat`
  the layout is `kDefaultChunkCount` = 1000 chunks, ids 0 to 999, five scenarios, every
  language, all installed. The dump has no `playgo_stub.dat` (the local copy of its small
  files; not listed again on the drive).

So on a PS5 this dump is answered by that module, and to the call where Ariel stopped,
`scePlayGoGetChunkId(1, list, 64, &n)`, it answers ids 0 to 63 and n = 64. Ariel answers the
same: a package with no chunk table whose `fakelib/libScePlayGo.sprx` holds the string
`/app0/playgo_stub.dat` has 1000 chunks, all installed. Evidence level 4: this is what a
third-party stand-in answers on the console, not what the console's own library answers (the
package's real chunk count is gone with the table). It is the answer this package runs with on a
PS5. Limits, all stops by name, none guessed:

- A `playgo_stub.dat` in the package stops the run (its three lines are not read yet).
- A package with neither a table nor that module has chunk 0 only, installed (since
  2026-12-07, "Without a chunk table" above; it stopped the run before). AnyPS5 `6c1efc7` takes
  ids 0 to 999 only for a dump with `playgo-scenario.json` (its note
  `docs/dev/debt/libScePlayGo.md`). It does not read `fakelib/`.
- With a table the table wins, although on a PS5 the stand-in would answer 1000 for such a
  dump too (no such package here).
- The rest stays Ariel's reading of the original (list sizes 1..1000, where the stand-in takes
  up to 65000; install speed 2, where the stand-in starts at 1). Title D asks for 64.

The other seven modules of `fakelib/` are not read yet.

## Functions

All functions but Initialize, Terminate and Open check, in this order, that the library is
initialised (`0x80B20005`) and that the handle is 1 with an open count above 0 (`0x80B20009`).
This is pgo_stub's order. A chunk list is checked null (`0x80B2000A`), then count 0 or above
1000 (`0x80B2000B`), then each id outside the table (`0x80B2000C`).

- `Initialize(params)`: `0x80B20006` when already initialised, checked first. Then a null
  pointer, a null buffer, a nonzero reserved word or a buffer under 2 MiB gives `0x80B20004`.
  AnyPS5 answers only null, with `0x80B2000A`. Ariel follows pgo_stub, which AnyPS5's note says
  rps5e agrees with.
- `Terminate()`: `0x80B20005` when not initialised; it closes the handle.
- `Open(out, param)`: not initialised, then a null `out` (`0x80B2000A`). `param` is not read
  (title C passes NULL). Every open answers handle 1 and counts.
- `Close(handle)`: the open count goes down.
- `GetChunkId` / `GetInstallChunkId(handle, list, n, out_n)`: a null `out_n` gives
  `0x80B2000A`. A null list writes the count. Otherwise n of 0 or above 1000 gives `0x80B2000B`,
  and the first min(count, n) ids are written. With every chunk installed, both list the same
  ids.
- `GetLocus(handle, ids, n, loci)`: 3 (local fast) for each id. A null `loci` gives
  `0x80B2000A`, then the list is checked.
- `GetProgress(handle, ids, n, out)`: progress = total = 1. The byte sizes are not known.
  pgo_stub writes 100 / 100 and AnyPS5 1 / 1. Title C only adds both up over its chunks
  (eboot.bin+0x11c6c), so any equal pair reads as complete.
- `GetEta(handle, ids, n, eta)`: 0.
- `Prefetch(handle, ids, n, minimum_locus)`: the list, then the locus (0, 2 or 3, else
  `0x80B20010`). Nothing is queued.
- `GetInstallSpeed` / `SetInstallSpeed`: the speed starts at 2 (full), as in AnyPS5. pgo_stub
  starts at 1 (trickle); no source measures a console. A speed outside 0..2 gives `0x80B2000D`
  (pgo_stub; AnyPS5 accepts any value).
- `GetOptionalChunk` / `GetSupportedOptionalChunk(handle, type, mask)`: a null mask gives
  `0x80B2000A`, a type above 2 gives `0x80B20024`. The answer is 0x1F for scenarios (the five of
  `SCE_PLAYGO_MAX_SCENARIO`) and every bit for languages and the reserved type: every optional
  chunk is supported and installed. pgo_stub sets the low bits of its configured scenario
  count. The count in title C's table is not decoded, so Ariel uses the maximum, as AnyPS5 does.
- `PrefetchOptionalChunk(handle, type, mask)`: a null mask, then the type, then scenario bits
  above 4 (`0x80B20026`). Every language is available, so there is no language error. Nothing is
  queued.

- `GetToDoList(handle, list, n, out_n)` (title D, 2026-11-22; `Nn7zKwnA5q0`, the name found by
  hashing pgo_stub's `library.h`): the chunks still to fetch. A null `list` or `out_n` gives
  `0x80B2000A`, then n of 0 or above 1000 gives `0x80B2000B` (pointers before the count: the
  original as pgo_stub's README describes it; pgo_stub `b26083f` itself does the same here).
  Then `*out_n` = 0 and the list is not written. AnyPS5 `6c1efc7` (`Export.cpp:275-282`)
  checks only the handle and `out_n`. An entry is 4 bytes: u16 chunk id, s8 locus, s8 reserved
  (pgo_stub `library.h`).
- `SetToDoList(handle, list, n)` (title F, 2026-12-05; `gUPGiOQ1tmQ`): the chunks the title wants
  first. Every chunk is installed, so the list is checked and dropped, and `GetToDoList` still
  answers no entry. In order: the library and the handle (`0x80B20005`, `0x80B20009`), a null list
  (`0x80B2000A`), n of 0 or above 1000 (`0x80B2000B`), then entry by entry its chunk id outside the
  table (`0x80B2000C`), then its locus not 0, 2 or 3 (`0x80B20010`). Sources, read 2026-12-05:
  pgo_stub `c95dec7` `library.cpp` (level 4 for the original's pointer-before-count and 1..1000,
  its README; its own code takes 0 entries and up to 65000, both named in its comments as its
  extensions), rps5e `7028192` `crates/ps5hle/src/playgo.rs`, AnyPS5 `1891347` `Export.cpp`
  (level 5; GPL, read, no code copied) and shadPS4 `8317cf4` (PS4: handle, pointer, size, no
  entry check). All four answer 0 to title F's list; pgo_stub, rps5e and AnyPS5 agree on the
  handle, pointer, chunk id and locus checks and on their order inside an entry. Two cases only
  pgo_stub refuses (a chunk id listed twice: `0x80B2000C`; a nonzero reserved byte:
  `0x80B20004`) and the other two take: no answer, so each **stops the run, named**. rps5e and
  AnyPS5 take them only by not checking, which is silence, not evidence (rank 6), and AnyPS5's
  own note says it and rps5e "may not be independent"; pgo_stub's refusal is its own code, not
  its README's statement about the original. So neither side decides. pgo_stub's
  `0x80B20023` (prohibited id) has no meaning with every chunk of the table installed.

Not followed in the chunk-id list functions (`GetLocus`, `GetProgress`, `GetEta`, `Prefetch`; no
source for the console): pgo_stub's `0x80B20023` (prohibited chunk id) and its duplicate-id check.
A repeated id there is taken silently, where `SetToDoList` stops on one: those functions came
first (2026-11-11) under the earlier rule, and titles C and D pass lists from `GetChunkId`, which
hold no repeat. Aligning them (a stop on a repeated id) is left to the step that next changes them.

## Title C's call sites (eboot.bin, read statically)

- +0xeb37: `Initialize` with a 2 MiB heap from the title's allocator. The result is not read.
  +0xeb4c: `Open(&handle, NULL)`. On a failure (+0xeb6f) the title terminates the library,
  unloads the module (sysmodule 0x83) and frees the heap.
- +0xec78: `GetChunkId(handle, list[1000], 1000, &n)`, a nonzero result ends the walk. Then
  +0xecbc `GetLocus(handle, list, n, loci)`.
- +0xaab / +0xabf: `GetSupportedOptionalChunk` with types 1 and 0. +0x2798 / +0x27e7:
  `GetInstallChunkId`, first the count, then the list.
- +0x11c63 / +0x11db4 / +0x3867e: `GetProgress` for one id. +0x38661: `GetEta`, compared against
  INT64_MAX (+0x386ae). +0x385a5: `GetLocus` for one id, compared against 3.
- +0x37b76 / +0x37bb4: `Prefetch` with minimum locus 3. +0x37b27: `SetInstallSpeed`. +0x386d4:
  `GetInstallSpeed`. +0x35ffc / +0x36069: `PrefetchOptionalChunk` with types 1 and 0.
  +0x3628b / +0x3641e: `GetOptionalChunk`. +0xf41f / +0xf43e: `Close`, `Terminate`.

## Title F's call sites (eboot.bin, read statically 2026-12-05)

The engine's task StartResourceManager (main thread) loads sysmodule 0x83, calls `Initialize`
with a 2 MiB heap (+0x6661838) and starts a thread named `PlayGo` (+0x6661880). That thread calls
`Open(&handle, NULL)` (+0x66619ae); on 0, `GetChunkId` for the count (+0x6661a76) and the list
(+0x6661a9f); with a count above 0 it fills a 1000-entry buffer (pre-set to 0xffff) with
`{id, locus 3, 0}` and calls `SetToDoList(handle, list, n)` (+0x6661b24). A nonzero answer skips
`GetToDoList(handle, list, 1000, &n)` (+0x6661b57); either way the thread then waits on an event
flag for later requests. Any error is tolerated by the title.

**Title F's package has no chunk table and no `fakelib/`** (TODO/part3-title-f.md, read
2026-11-24), so on Ariel its first `GetChunkId` stops the run, named (above, "Without a chunk
table"), before `SetToDoList`. What the console answers such a package is the open question; title
F skips `SetToDoList` when the count is 0.

**Decided 2026-12-05 (the author approved the recommendation, "Siga com as recomendações"):** the
named stop stays. No source gives the console's answer for a package with no chunk table; answering
0 chunks would be Ariel's own choice, and ids 0-999 installed is AnyPS5's heuristic, which AnyPS5
itself does not present as a console value. Revisit only with a source.

## Test (`system/test_playgo.c`, 106 checks, in `make -C system check`)

Since 2026-12-05, SetToDoList: before Initialize and Open, title F's list (every id, locus 3, the
buffer's 0xffff past it not read, the list not written, GetToDoList still empty after it), loci 0
/ 2 / 3, one entry, the handle, the pointer before the count (a null list with 0 entries), sizes 0
and 1001, an id past the table, loci 1, -1 and 4, the entries in order (entry 0's locus before
entry 1's id) and the id before the locus within one; a repeated id and a reserved byte stop the
run (in a child); with the stand-in's 1000 chunks, 1000 entries are taken (the upper bound).
Control: one entry past the title's (an id 0xffff) is refused. Mutants (by hand, not in `make
check`; review 1 added the bound at 999): the locus check removed, the chunk id check removed, the count before the
pointer, the repeated-id stop removed, the reserved stop removed, the handle check removed, 0
entries taken, 65000 taken, the locus before the id, locus 2 refused: each fails 1 to 4 checks.


Since 2026-11-22: a package with no table and a module holding the stand-in's configuration path
answers 1000 chunks (the count, title D's list of 64, the locus of id 999, id 1000 refused); the
same package with a `playgo_stub.dat` stops the run. Control: a module whose string is one byte
short is not followed (the run stops).


The table parser (a short header, count 0, a bad magic). Every call before Initialize.
Initialize's checks (a heap 1 byte short). Open, the handle, and every function's argument
checks in order. Title C's sequence: the count, the list of up to 1000, the locus of each id,
progress, ETA, prefetch, the install speed, the optional chunks. Close and Terminate twice. A
package without a table stops the run (in a child). Controls: the id one past the table is
refused, and a test table with 7 at +0x08 and 3 at +0x0A must give 3, so a reader of the wrong
field is seen.

## On the board

- `20261111-103403-system` (`run-c`, headless): C calls Initialize, Open, GetChunkId ("the
  package has 1 chunk, all installed") and GetLocus. Later it calls GetSupportedOptionalChunk 1
  and 0, then GetInstallChunkId for the count and for the list. It goes on through its engine
  start (net pool, SSL, Http2) and stops at libSceHttp2 `sceHttp2CreateTemplate`, 1 s in.
- Title D, headless, `ariel-run` of the 2026-11-22 commit: Initialize, Open,
  `GetChunkId(1, list, 64, &n)` ("no chunk table; the package's replacement module ... answers
  1000 chunks"), `GetLocus` of 64 ids, then it stops at `Nn7zKwnA5q0`, which is
  `scePlayGoGetToDoList` (hashed from pgo_stub's names) and is not supplied yet.
