# Lot hb7: the locale group of Hb and Hc (2026-11-19)

The locale rows both homebrew apps Hb and Hc import (the coverage table
`private/games/homebrew/cov2.tsv`, titles "GD,DK"), none reached on the board yet (Hb ends by
itself without its APK, Hc stops without its owner's ROM). Each NID is the hash of its name
(`tools/ps5scan/ps5scan.py`), checked by `system/test_nid.c` and `system/check_nids.py`:

| Row | NID |
|---|---|
| `setlocale` | `PtsB1Q9wsFA` |
| `localeconv` | `0hlfW1O4Aa4` |
| `strcoll` | `gjbmYpP-XJQ` |
| `strxfrm` | `zogPrkd46DY` |
| `wcscmp` | `pNtJdE3x49E` |
| `wcscoll` | `fV2xHER+bKE` |
| `wcsxfrm` | `VuMMb5CfpEw` |
| `mbrlen` | `j6OnScWpu7k` |
| `mbsrtowcs` | `8hygs6D9KBY` |
| `wcstombs` | `v7S7LhP2OJc` |

## No proposal: the "C" locale only

As lot hb6 (`libc-hb6.md`): only the "C" locale exists on the reference (AnyPS5 5e58891
`core/libs/prx/libc/src/StdioExtras.cpp:97-101`, level 3). These rows are libSceLibcInternal
behaviour under the approved `sdk/PROPOSAL-libc-internal.md` (A, 2026-11-09), not SDK API, so they
follow the source directly. All wide rows use the PS5's 16-bit `wchar_t`. Code:
`system/libs/libc_core.c`, "lot hb7".

## The rows

**`setlocale`** (`StdioExtras.cpp:97-101`): "C" for a null, empty or "C" name, null for any other
(including "POSIX"); the category is not read.

**`localeconv`**: the console's libc is Dinkumware's, and its `lconv` is Dinkumware's layout, not
POSIX's (AnyPS5 `core/libs/SceTypes.hpp:19-33`, with `static_assert`s: `decimal_point` at 0x48,
0x90 bytes). Values from `SonyCrt.cpp:45-63`:

| Offset | Field | Value |
|---|---|---|
| 0x00..0x37 | seven monetary strings | "" |
| 0x38..0x45 | fourteen char fields | `CHAR_MAX` (127) |
| 0x46, 0x47 | padding | 0 |
| 0x48 | `decimal_point` | "." |
| 0x50, 0x58 | `grouping`, `thousands_sep` | "" |
| 0x60, 0x68 | Dinkumware's fractional grouping and separator | "" |
| 0x70, 0x78 | Dinkumware's false / true names | "false", "true" |
| 0x80, 0x88 | Dinkumware's no / yes names | "" |

One object for the run, filled by a constructor before the title's first instruction.

**`strcoll`** (`Strings.cpp:862-868`): unsigned byte order; the answer is the difference of the
first differing bytes (`strcoll("\xe9", "a")` is 0x88), not -1 / 1. **`strxfrm`**
(`Strings.cpp:1244-1248`): answers the source's length; a non-zero count copies the string with
its terminator when the length is below the count, else exactly `count` bytes with no terminator.

**`wcscmp`** (`Strings.cpp:26-28, 955-964`): 16-bit units compared unsigned, answering -1, 0 or 1
(not a difference). **`wcscoll`** is `wcscmp` (`:1234-1236`). **`wcsxfrm`** (`:1238-1242`) is
`strxfrm` in 16-bit units.

**`mbrlen`** (`Multibyte.cpp:62-66, 143-146`): `mbrtowc` with no destination, on the same UTF-8
decoder as lot hb1 (up to three bytes; a lead byte 0xf0 or above, a stray or missing continuation
byte is (size_t)-1 with errno 86, FreeBSD EILSEQ), but with its own per-thread state when the
title passes none: not `mbrtowc`'s, not `mbtowc`'s. A null source clears the state (the given one
or its own) and answers 0.

**`mbsrtowcs`** (`Multibyte.cpp:88-112, 390-394`), its own per-thread state too:

- with a destination, its first unit is set to 0 before anything else, even at capacity 0;
- each character is decoded from up to three bytes at the cursor; the terminator ends the call
  with the count of units before it (the terminator itself is stored), and `*src` becomes null;
- a full destination ends the call with `*src` at the next character;
- an invalid or cut sequence answers (size_t)-1 with errno 86; with a destination `*src` is left
  at that character;
- with no destination the capacity is not read and `*src` is never moved.

**`wcstombs`** (`WideConversion.cpp:22-34`): each 16-bit unit is encoded by `wcrtomb` (lot hb1,
1 to 3 bytes) and stored byte by byte; the answer is the count of bytes before the terminator,
which is stored when it fits. A full destination ends the call at that byte, even inside a
character. With no destination the capacity is not read.

The per-thread states: `mbrtowc`, `mbtowc`, `mbrlen` and `mbsrtowcs` each keep 16 bytes of their
own (AnyPS5 has a `thread_local` per function, `Multibyte.cpp:134, 143, 148, 390`), one block of
four under a pthread key (lot hb1 had two).

Recorded, not judged (the reference's own behaviour, followed; the console's is not known):
`mbsrtowcs` writes one unit into a destination of capacity 0, and `wcstombs` can leave the first
bytes of a character that did not fit. A title that relies on the C standard's "no partial
character" or on a zero capacity writing nothing would see the difference only if the console
does not do the same.

## Tests

`system/test_libc_core.c` (300 checks, 63 new): `setlocale` names; the `lconv` field by field at
Dinkumware's offsets; `strcoll` signs and the byte difference; `strxfrm` / `wcsxfrm` copy, cut
and exact count, the null destination at count 0; `wcscmp` order of 16-bit units (0x8000 above
'A', a longer string 1), `wcscoll`; `mbrlen` on its own state, kept apart from `mbrtowc`'s
(`mbrtowc`'s state left holding 0xe2 by an earlier check continues with 0xac to -2, where
`mbrlen`'s pending euro would end), the null source's clear, the title's state, EILSEQ;
`mbsrtowcs` full, capacity 2, no destination, capacity 0, invalid and cut; `wcstombs` count,
terminator, the cut inside a character and the exact fit. Control 6: glibc's `localeconv` lays out
POSIX's `lconv` (`decimal_point` first), so the pointer at 0x48 is not "." there: the layout
checks see a glibc stand-in. `make -C system check` green (NID table 1447 rows, 0 wrong; name
table 1481). Board, load only (deployed the 2026-11-19 commit by `20261119-123935-system`, load-a pass; Hb
and Hc `--load-only`, nothing of them ran): the 10 rows bound in both; unbound left Hb 71
functions + 2 data, Hc 22 functions (from 81 + 2 and 32). No row of this lot has run yet.
