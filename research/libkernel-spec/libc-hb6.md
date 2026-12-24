# Lot hb6: ctype, wctype and the rune data of Hb and Hc (2026-11-19)

The class and case rows that both homebrew apps Hb and Hc import (the coverage table
`private/games/homebrew/cov2.tsv`, titles "GD,DK"), none reached on the board yet (Hb ends by
itself without its APK, Hc stops without its owner's ROM). Each NID is the hash of its name
(`tools/ps5scan/ps5scan.py`), checked by `system/test_nid.c` against `system/libs/nid_names.tsv`.

- narrow, new: `isalpha`, `iscntrl`, `islower`, `isprint`, `ispunct`;
- narrow, moved off glibc to the same table: `isalnum`, `isspace`, `isupper`, `isxdigit`,
  `tolower`, `toupper` (batch libc 1 bound them to glibc's);
- wide: `iswalnum`, `iswalpha`, `iswblank`, `iswcntrl`, `iswdigit`, `iswgraph`, `iswlower`,
  `iswprint`, `iswpunct`, `iswspace`, `iswupper`, `iswxdigit`, `iswctype`, `wctype`, `towlower`,
  `towupper`, `btowc`, `wctob`;
- data: the four unnamed libSceLibcInternal data imports of the coverage table are, by hash,
  `_DefaultRuneLocale` (`lWGF8NHv880`), `_CurrentRuneLocale` (`chlN6g6UbGo`), `__mb_cur_max`
  (`77pL1FoD4I4`) and `__mb_sb_limit` (`fGYLBr2COwA`).

## No proposal: the "C" locale only

Only the "C" locale exists on the reference: AnyPS5 5e58891 `core/libs/prx/libc/src/
StdioExtras.cpp:97-101` (level 3) answers `setlocale` with "C" for a null, empty or "C" name and
null for any other. These rows are libSceLibcInternal behaviour under the approved
`sdk/PROPOSAL-libc-internal.md` (A, 2026-11-09), not SDK API, so they follow the source directly.
`setlocale` and the rest of the locale group (`localeconv`, `strcoll`, `strxfrm`, `wcscoll`,
`wcsxfrm`, `wcscmp`, `mbrlen`, `mbsrtowcs`, `wcstombs`) are the next lot, on the same model.

## Two tables, as on the console

**The narrow class table** (AnyPS5 `LocaleSupport.cpp:536-588, 639-662`): Dinkumware's bits,
0x01 hex digit, 0x02 upper, 0x04 the space character, 0x08 punctuation (33..126 that is not a
letter or digit), 0x10 lower, 0x20 digit, 0x40 `'\t'`..`'\r'`, 0x80 control (below 32 and 127),
0x400 `'\t'`. A call answers the class bits ANDed with its mask, not 0 / 1: `isalpha` 0x12,
`isalnum` 0x32, `isspace` 0x44, `isprint` 0x3e, `iscntrl` 0x80, `islower` 0x10, `isupper` 0x02,
`ispunct` 0x08, `isxdigit` 0x01. EOF (-1) is 0; a negative value is read as its byte (the
"C" locale has no class above 127). `tolower` / `toupper` fold ASCII only and give a negative value
back as it is.

A value outside -128..255 stops the run naming the call. AnyPS5 throws there
(`LocaleSupport.cpp:570-572`); the console's Dinkumware macro indexes its table out of range,
which is undefined. Stopping names the defect instead of answering from memory past the table.

**The rune table** (AnyPS5 `RuneLocale.cpp:13-85`): FreeBSD's `_RuneLocale` (runetype.h), 4224
bytes, exported because a title's inline macros (`__sbistype`, `__istype`) read it directly:

| Offset | Field | Value |
|---|---|---|
| 0 | magic | "RuneMagi" |
| 8 | encoding | "NONE" |
| 40, 48 | sgetrune, sputrune | null |
| 56 | invalid rune | 0xfffd |
| 64 | types[256] (uint64) | FreeBSD's `_CTYPE_*`: A 0x100, C 0x200, D 0x400, G 0x800, L 0x1000, P 0x2000, S 0x4000, U 0x8000, X 0x10000, B 0x20000, R 0x40000, N 0x400000; a digit or hex letter carries its value in the low byte; 128..255 are 0 |
| 2112 | lower[256] (int32) | ASCII fold |
| 3136 | upper[256] (int32) | ASCII fold |
| 4160..4223 | the three range tables, variable | empty, zero |

`_CurrentRuneLocale` points at `_DefaultRuneLocale`; `__mb_sb_limit` is 256 (`RuneLocale.cpp:85`);
`__mb_cur_max` is 1 (`Multibyte.cpp:119`, the "C" locale). The isw* rows answer from these types
for a character below 256 and 0 above (no range tables); `iswalnum` is A | N; `towlower` /
`towupper` map below 256 and give the rest back. `wctype` knows FreeBSD's names (`alnum` ..
`xdigit`, plus `ideogram` 0x80000, `special` 0x100000, `phonogram` 0x200000, `number`, `rune`
0xffffff00; `RuneLocale.cpp:126-142`), case-sensitive, 0 otherwise.

`btowc` (`RuneLocale.cpp:152-158`): a byte below 0x80 is itself; EOF, a UTF-8 lead byte 0xc0..0xef
(a sequence, not one character) or an invalid byte gives WEOF (0xffffffff), the invalid ones
(0x80..0xbf, 0xf0 up) with errno 86 (FreeBSD EILSEQ). `wctob` (`:160-163`): the low 16 bits below
0x80 are themselves, anything else -1.

Recorded, not judged: `__mb_cur_max` 1 beside a `mbrtowc` / `mbtowc` that decode UTF-8 up to three
bytes (lot hb1) is the reference's own pairing; a title that sizes a buffer by `MB_CUR_MAX` for
`wcrtomb` would be short on the console too, if the console pairs them so.

## Tests

`system/test_libc_core.c` (237 checks): the narrow mask values, EOF, signed bytes, the stop for
256 and -129; the rune table field by field (magic, encoding, invalid rune, `'7'` = 0x450c07,
`'b'` = 0x5190b, the empty tail, the case maps), `__mb_cur_max` and `__mb_sb_limit`; all 256 bytes
with the narrow answers agreeing with the rune bits; `wctype` names; the isw* classes, 256 and
WEOF; `btowc` / `wctob` with errno. Controls: 4, glibc's `isalpha('a')` (the binding before this
lot) is 0x400, not the console's 0x10; 5, glibc's `wctype("alpha")` is not FreeBSD's 0x100.
`make -C system check` green (NID table 1437, 0 wrong). Board: not run.
