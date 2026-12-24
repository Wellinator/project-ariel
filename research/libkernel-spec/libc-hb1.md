# Lot hb1: libSceLibcInternal for the apps H installs, first part (2026-11-18)

Part III import coverage, class A (`research/import-coverage/functions-class-a.md`). The three apps title H
installed on the board (2026-11-18) each stop at their first unbound import, not at a CPU
instruction (`ariel-run --until-trap`, headless). Labels used here and in `TODO/part3-title-h-installs.md`: **Ha** a
DOOM port (15 unbound functions), **Hb** an Android / iOS app loader (166), **Hc** an N64
recompilation (121); union 198 (`tools/coverage.py`; 184 named by hashing the board's
glibc / libstdc++ / libc++ symbols, 11 more by the loader's own name table and the executables'
strings, 3 not named). All three ship a stub `libc.prx` (like H), so these rows are Ariel's.
Shared: 3 by all three (`strncasecmp`, `mbrtowc`, `wcrtomb`), 97 by Hb and Hc, 4 by Ha and Hc
(`sceImeDialog*`, class C), 4 by Ha and Hb.

This lot: Ha's eight class A functions (five shared with the others). Code:
`system/libs/libc_core.c`, `system/libs/libc_stdio.c`; eight rows in `nid_table.c` (each name
hashed with `tools/ps5scan/ps5scan.py nid`, equal to the import). Tests: `system/test_libc_core.c`
(136 checks, three controls), `system/test_stdio.c` (three controls).

## The PS5's wchar_t is 16 bits

AnyPS5 5e58891 (level 3, read, not copied): `core/libs/prx/libc/src/LocaleSupport.cpp:156`
(`GuestWideCharacterSize = 2`), `include/Api.hpp:452-466` (every wide function on `char16_t`),
`core/libs/tests/GuestWideStreamScan.cpp:101` (`fscanf %ls` gives a `u16string`). The wide
functions of this lot take and give 16-bit units. **Open defect found here, not fixed in this
lot:** the earlier batches bind `wcslen`, `wmemchr`, `wmemcmp`, `wcstol` ... `wcstold` and
`swprintf` to glibc's 32-bit ones (`nid_table.c`, batches libc 1 and 2). A title with a stub
`libc.prx` that calls them gets wrong lengths and writes; to be corrected as its own step.

## Functions

| Function | NID | Behaviour, source |
|---|---|---|
| `strncasecmp` | `pXvbDfchu6k` | ASCII folding (the C locale), the result -1 / 0 / 1, not a difference (AnyPS5 `libc/src/Strings.cpp:840-852`) |
| `mbrtowc` | `qVHpv0PxouI` | UTF-8 to one 16-bit unit, up to three bytes; the state is 16 bytes of the title's `mbstate_t`: the value so far in bytes 0-7, the continuation bytes due as an int16 at 0xa; a lead 0xf0 or above, a stray continuation or a broken sequence: (size_t)-1, errno 86 (FreeBSD EILSEQ), the state kept; `n` 0: (size_t)-2; an incomplete sequence: (size_t)-2 and the state saved; the NUL: 0; a null source: the empty string without a destination; a null state: one per thread (AnyPS5 `libc/src/Multibyte.cpp:14-87, 134-141`) |
| `wcrtomb` | `y9OoA+P5cjk` | one 16-bit unit (the low 16 bits of the argument) to UTF-8, 1 to 3 bytes, a surrogate encoded as it is; a null destination: 1; the state not read (`Multibyte.cpp:22-38, 153-156`) |
| `wcschr` | `Ezzq78ZgHPs` | the first equal 16-bit unit; for 0 the terminator (`Strings.cpp:998`) |
| `wmemmove` | `Noj9PsJrsa8` | `n` 16-bit units, overlap allowed (`Strings.cpp:819-822`) |
| `lldiv` | `iVhJZvAO2aQ` | quotient toward zero; a divisor of -1 wraps (`LLONG_MIN / -1` = `LLONG_MIN`, remainder 0; `Math.cpp:473-476`); a divisor of 0 stops the run naming the call (the console's `idiv` faults, as AnyPS5's `std::lldiv` does) |
| `fscanf` | `npLpPTaSuHg` | glibc's C99 scanner (`__isoc99_vfscanf`, as `sscanf` in batch libc 2) on the FILE's glibc stream; a stream without read access: EOF, EBADF, `__SERR` (FreeBSD `__srefill`; AnyPS5 `core/libs/tests/FileStreams.cpp:420-422`) |
| `setbuf` | `vZMcAfsA31I` | `setvbuf(f, buf, _IOFBF, 1024)` with a buffer (FreeBSD's `BUFSIZ`; glibc's 8192 would write past the title's buffer), `_IONBF` without (AnyPS5 `libc/src/StandardStreams.cpp:344-346`) |

**Wide conversions in the scanners.** A `%ls`, `%lc`, `%l[`, `%S` or `%C` in `fscanf` or
`sscanf` stops the run naming the call: glibc would store 32-bit units into the title's 16-bit
buffer. Recorded deviation until a 16-bit scanner exists (AnyPS5 has its own,
`libc/src/ScanningWide.cpp`).

**Added later for Hc (2026-11-19).** `strlcpy` (`SfQIZcqvvms`, AnyPS5 5e58891
`libc/src/Strings.cpp:696-704`) and `strlcat` (`ByfjUZsWiyg`, `StringExtensions.cpp:175-185`),
FreeBSD's: the result is the length it tried to make, the copy cut to size - 1 and terminated
when size > 0; a destination with no terminator within size gets nothing and the result is
size + strlen(src). Test in test_libc_core; control: `strncpy`'s cut copy is not terminated.
`mbtowc` (`6eU9xX9oEdQ`, Hb's first stop; AnyPS5 `Multibyte.cpp:62-66, 120-122, 148-151`): the
same decoder as `mbrtowc` on a per-thread state of its own (both live in one 32-byte block per
thread), a null source clears it and gives 0, the count is capped at 3, an incomplete sequence
or EILSEQ is -1 (errno 86 only for EILSEQ). Control: glibc's `mbtowc` in the C locale refuses
e-acute.

## Not in this lot

Ha's other seven: `libSceImeDialog` Init / Term / GetStatus / GetResult (class C: the author
decides the deterministic answer), `libSceHttp` `hPTXo3bICzI`, `yuO2H2Uvnos` and
`libSceLibcInternal` `U52BlHBvYvE` (not named: they stay traps). Then the 97 shared by Hb and Hc
(libm, ctype / wctype, locale with FreeBSD's `_CurrentRuneLocale` / `_DefaultRuneLocale` data
and `__mb_cur_max` / `__mb_sb_limit`, `pthread_attr_*`, `sem_*`, file calls).

## Tests and controls

- `test_libc_core`: every row above with its edge cases (incomplete and resumed sequences, the
  state's pending count at 0xa, EILSEQ 86, the 16-bit truncation of `wcrtomb` / `wcschr`, the
  `wmemmove` overlap, `lldiv` -1 and 0 in a child). Control 3: glibc's own `mbrtowc` into a
  16-bit buffer must overwrite the unit after it (seen).
- `test_stdio`: `fscanf` `%s %d` and a scan set on Ariel's FILE, EOF and `feof` at the end, EBADF
  and `ferror` on a write-only stream, `%ls` and `%S` stop the run (children); `setbuf` with a
  2048-byte buffer whose upper 1024 bytes are a sentinel: buffered, nothing written past 1024,
  every byte on disk after `fclose`; `setbuf(NULL)` unbuffered. Control 3: glibc's own `setbuf`
  on the same buffer must write past 1024 bytes (seen).

## Board

Not run yet: Ha headless (`ariel-run --until-trap`, the system plan is attended). Expected: Ha
gets past `strncasecmp` and stops at a later import (or ImeDialog / Http).
