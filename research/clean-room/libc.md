<!-- SPDX-License-Identifier: MIT -->
# libSceLibcInternal: ctype, wide and multibyte, locale, mspaces, small string calls, getifaddrs, basename, strerror (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`);
step 2 (the implementation from this file) committed 2026-12-21 on an implementer's branch, awaiting
its review (step 3). The rewrite is
of parts of `system/libs/libc_core.c`, `libc_internal.c` and `libc_stdio.c`. The 2026-12-08 audit
rates the ctype, rune, multibyte and getifaddrs groups H (translations of a GPL-2.0-only
emulator), the locale data, the mspace checks and strerror M or M-H, `basename` L-M, several small
calls L (literal). This file is the whole input of the implementer of step 2: facts with sources
and ranks, Ariel's internal contract, the tests. **Implementer's choice** marks what no source
fixes. Nothing here describes how another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; `system/libs/process.h`; what remains of the three files after the
  cut (the heap allocator of `libc_core.c` above the mspace calls, its `wcrtomb`, `wcschr`, `wmemmove`, `setlocale`,
  `wcscoll`; the rest of `libc_internal.c` and of `libc_stdio.c`, including its per-thread record);
  `system/libs/kernel_file.c` (`bsd_errno`); `system/test_libc_core.c`, `system/test_libc_internal.c`,
  `system/test_stdio.c`, `system/Makefile`, `system/libs/nid_table.c`; FreeBSD 11.0 source and manual pages (each file
  cited below), C11, POSIX, Linux's `getifaddrs(3)`, `netdevice(7)` and `Documentation/ABI/testing/sysfs-class-net*`:
  BSD / public, their behaviour usable, your own code.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are evidence for the spec
  writer only); `private/license-audit-20261208/`; the removed code in any form (`git log -p`, `git show`, `git blame`,
  `git diff`, an old checkout of the three files); `research/libkernel-spec/libc-hb1.md`, `libc-hb6.md`, `libc-hb7.md`,
  the mspace part of `libc1.md`, the `strerror` row of `libc2.md` and the `basename` and `getifaddrs` rows of
  `batch3.md` (they describe the old design).
- **Run the cut without opening it:** `bash research/clean-room/cuts/libc.sh` from the repository root, once. It prints
  one count per file and nothing else; on a failure it changes nothing in that file and you hand the failure back,
  without looking into the file. The markers it leaves name only title-visible functions or a line range.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 Sony's code in the author's dump; 3
  FreeBSD's source; 4 a third party's measurement on a PS5; 5 two emulators that agree; 6 one emulator alone. "Standard"
  marks C11 / POSIX. A rank-6 fact is a statement about the console, restated here so its source is not needed.
- Nothing here was measured on a PS5 by the project, nor run by a title on the board: these rows are bound only for a
  title whose own `libc.prx` is a stub (homebrew apps, `nid_table.c`).

## 1. What is cut

`research/clean-room/cuts/libc.sh` (tried on a copy of `system/libs` and `tools` at the 2026-12-21 commit,
2026-12-21: exit 0; every marker checked, nothing outside the items went; no remaining line names a
removed item). `libc_core.c` (63 items): every function of sections 3-8 with its private
tables, state formats, per-thread own states, records and constants, and `ariel_heap_stats`.
`libc_internal.c` (3 items): `basename` with its buffer; the whole `getifaddrs` / `freeifaddrs`
group (header comment, layouts, constants, the two test inputs). `libc_stdio.c` (3 items): the
strerror section, its two tables, `strerror`, `strerror_r`.

Kept (not audited or audited clean, read them freely, do not change their behaviour): the heap
allocator and `malloc` family, the `strto*` / `wcsto*` wrappers, `strdup`, `strndup`, the
`__is*` float classifiers, `wcrtomb`, `wcschr`, `wmemmove`, `setlocale`, `wcscoll` (it calls
`ariel_wcscmp`: declare that before it), `BSD_EILSEQ` (86); in `libc_internal.c` everything
else; in `libc_stdio.c` the per-thread record with its 128-byte `err` buffer.

## 2. Common facts

- **Calling convention** SysV x86-64; every function below is reached through
  `system/libs/nid_table.c`, library `libSceLibcInternal`.
- **errno** is the title's: `ariel_thread()->errno_bsd`, FreeBSD numbers (`sys/sys/errno.h`,
  rank 3): ENOMEM 12, EFAULT 14, ENFILE 23, EMFILE 24, ERANGE 34, ENOBUFS 55, ENAMETOOLONG 63,
  EILSEQ 86, EINVAL 22. The host's `errno` is never the title's and must be left as it was.
- **wchar_t is 16 bits** on the PS5 (rank 6; Ariel's existing wide calls already take 16-bit
  units): every wide character below is a `uint16_t` unit; an argument passed as a wider integer
  is reduced to its low 16 bits where stated.
- **Only the "C" locale exists** (rank 6, `setlocale`, kept): no call below depends on a locale.
- **No `__thread` / `_Thread_local`** in these files (`system/Makefile` line 5: Ariel's static TLS
  block is the title's); per-thread data goes under a pthread key, as the kept code does.
- **Stops.** `ariel_stop(why)` ends the run with a line naming the call; used where the console's
  answer is a fault or is unknown, never as a stand-in for an answer.

## 3. The narrow class calls (C locale)

`int isalnum(int c)`, `isalpha`, `iscntrl`, `islower`, `isprint`, `ispunct`, `isspace`,
`isupper`, `isxdigit`; `int tolower(int c)`, `int toupper(int c)`. NIDs: `4uJJNi+C9wk`,
`+xU0WKT8mDc`, `akpGErA1zdg`, `KqYTqtSfGos`, `eGkOpTojJl4`, `I6Z-684E2C4`, `wazw2x2m3DQ`,
`GcFKlTJEMkI`, `srzSVSbKn7M`, `PqF+kHW-2WQ`, `TYE4irxSmko`.

- The console's libc answers a class call with the **class bits of the character ANDed with the
  call's mask**, not with 0 / 1 (rank 6; `test_libc_core` control 4 shows glibc differs). The bits
  (rank 6): 0x01 hexadecimal digit, 0x02 upper case, 0x04 the space character `' '` only, 0x08
  punctuation, 0x10 lower case, 0x20 decimal digit, 0x40 the five characters `'\t'`..`'\r'`,
  0x80 control, 0x400 `'\t'` only. Membership is the "C" locale's (C11 7.4, standard): upper
  `A`-`Z`, lower `a`-`z`, digit `0`-`9`, hex `0`-`9` `A`-`F` `a`-`f`, control 0..31 and 127,
  punctuation every printing character 33..126 that is not a letter or digit; bytes 128..255 have
  no class.
- Masks per call (rank 6): `isalnum` 0x32, `isalpha` 0x12, `iscntrl` 0x80, `islower` 0x10,
  `isprint` 0x3e, `ispunct` 0x08, `isspace` 0x44, `isupper` 0x02, `isxdigit` 0x01. So
  `isalpha('a')` is 0x10, `isspace('\t')` 0x40, `isprint('\t')` 0.
- `c` is EOF (-1): 0. `c` in -128..-2: the class of the byte `c + 256` (none in the C locale, so 0).
  `c` below -128 or above 255: the console indexes its table out of range (undefined); Ariel stops
  the run naming the call (**Ariel's choice**, tested).
- `tolower` / `toupper`: the same range rule (stop outside -128..255); `A`-`Z` / `a`-`z` folded,
  every other value returned unchanged, negatives included (`tolower(-23)` is -23).
- None of these touches errno.

## 4. The rune data and the wide class calls

**`_DefaultRuneLocale`** (data, NID `lWGF8NHv880`), FreeBSD's `_RuneLocale` (`include/runetype.h`,
rank 3), 4224 bytes, read directly by a title's inline macros (rank 6), so its layout is ABI:

| Offset | Field | Value |
|---|---|---|
| 0 | magic, 8 chars | `"RuneMagi"` (`_RUNE_MAGIC_1`) |
| 8 | encoding, 32 chars | `"NONE"`, the rest zero |
| 40, 48 | two function pointers | null |
| 56 | invalid rune (int32) | 0xFFFD |
| 64 | type of each byte, 256 x uint64 | below |
| 2112 | lower-case map, 256 x int32 | `A`-`Z` to `a`-`z`, every other byte itself |
| 3136 | upper-case map, 256 x int32 | `a`-`z` to `A`-`Z`, every other byte itself |
| 4160..4223 | three range tables (count + pointer, 16 bytes each), variable pointer and length | all zero |

The 256 types are exactly FreeBSD 11.0's `lib/libc/locale/table.c` `_DefaultRuneLocale` (rank 3;
AnyPS5 reports the same values, rank 6): bytes 0..127 as listed there, 128..255 zero. The bits
are `include/_ctype.h`'s: A 0x100, C 0x200, D 0x400, G 0x800, L 0x1000, P 0x2000, S 0x4000,
U 0x8000, X 0x10000, B 0x20000, R 0x40000, I 0x80000, T 0x100000, Q 0x200000, N 0x400000; a
digit carries its value in the low byte, and so do `A`-`F` / `a`-`f` (10..15). Pinned by the test:
`'7'` is 0x450C07, `'b'` is 0x5190B, 0x80 is 0. The two pointers at 40 / 48 are null in FreeBSD's
table too.

**`_CurrentRuneLocale`** (data, NID `chlN6g6UbGo`): a pointer object whose value is the address of
`_DefaultRuneLocale` (FreeBSD `table.c`, rank 3). **`__mb_cur_max`** (`77pL1FoD4I4`): int 1
(rank 6). **`__mb_sb_limit`** (`fGYLBr2COwA`): int 256 (rank 6). The data must be filled before the
title's first instruction (a constant initialiser or a constructor, **implementer's choice**).

**Wide class calls** (each takes the character as a 32-bit unsigned value): `iswalnum`
(`wDmL2EH0CBs`), `iswalpha` (`D-qDARDb1aM`), `iswblank` (`p6DbM0OAHNo`), `iswcntrl`
(`6A+1YZ79qFk`), `iswdigit` (`n0kT+8Eeizs`), `iswgraph` (`wjG0GyCyaP0`), `iswlower`
(`Ok8KPy3nFls`), `iswprint` (`U7IhU4VEB-0`), `iswpunct` (`AEPvEZkaLsU`), `iswspace`
(`vqtytrxgLMs`), `iswupper` (`1QcrrL9UDRQ`), `iswxdigit` (`cjmSjRlnMAs`):
`int iswX(uint32_t c)`; `int iswctype(uint32_t c, uint64_t mask)` (`45E7omS0vvc`).

- A character below 256: non-zero when its type in the table the current-locale pointer names has
  any bit of the class mask, else 0 (FreeBSD's `__istype`, rank 3; 1 / 0 recommended, the tests
  accept any non-zero). From 256 up (WEOF included): 0 (no range tables, rank 6).
- Class masks (FreeBSD `wctype.c`, rank 3): alnum A|N, alpha A, blank B, cntrl C, digit D, graph
  G, lower L, print R, punct P, space S, upper U, xdigit X. `iswctype(c, 0)` is 0.
- `uint64_t wctype(const char *name)` (`+3PtYiUxl-U`): FreeBSD's seventeen names and masks
  (`wctype.c`, rank 3): the twelve above, `ideogram` I, `special` T, `phonogram` Q, `number` N,
  `rune` 0xFFFFFF00; exact, case-sensitive match; any other name (`""`, `"Alpha"`) 0.
- `uint32_t towlower(uint32_t c)` (`J3J1T9fjUik`), `towupper` (`1uf1SQsj5go`): below 256 the map
  of the table; any other value returned unchanged (0x10061 stays, WEOF stays).
- `uint32_t btowc(int c)` (`LEvm25Sxi7I`, rank 6): `c` EOF (-1) gives WEOF (0xFFFFFFFF). Otherwise
  only the low byte of `c` counts (`btowc(0x141)` is `'A'`): below 0x80 that byte; 0xC0..0xEF
  (a lead byte, which starts a sequence and is not one character) WEOF with errno untouched;
  0x80..0xBF and 0xF0..0xFF WEOF with errno EILSEQ (86).
- `int wctob(uint32_t c)` (`CL7VJxznu6g`, rank 6): the low 16 bits of `c`; below 0x80 that value
  (`wctob(0x10041)` is `'A'`, `wctob(0x80000000)` is 0), anything else -1.

## 5. Multibyte conversion (UTF-8 to and from 16-bit units)

**The decoder** (rank 6 unless marked): UTF-8 of one to three bytes, giving one 16-bit unit. A
lead byte 0x00..0x7F is a one-byte character; 0xC0..0xDF starts a two-byte, 0xE0..0xEF a
three-byte sequence; 0x80..0xBF as a lead, 0xF0..0xFF, or a byte inside a sequence that is not
0x80..0xBF is invalid: answer `(size_t)-1` and errno EILSEQ. Every two- or three-byte sequence of
that shape is accepted whatever value it gives (overlong forms and surrogate values included, as
reported; see section 12 item 4). The decoded null character answers 0; any other character
answers the number of bytes used **by this call**. A sequence not finished within the bytes given
answers `(size_t)-2`, all of those bytes consumed into the state; the next call continues it.

**The state** (`mbstate_t *` from the title): its content is private to the library. Facts a title
relies on: a state filled with zeros is the initial state (POSIX, standard); the console's
`mbstate_t` size is not known from a permissive source (FreeBSD's is 128 bytes,
`sys/sys/_types.h`, rank 3), so Ariel reads and writes **at most its first 16 bytes** (a 16-byte
buffer is what `test_libc_core` passes). The layout inside those 16 bytes is **Ariel's own
choice** (section 12 item 4). After `(size_t)-1` the state is unspecified (POSIX); **implementer's choice**.

**Own states.** Each of `mbrtowc`, `mbtowc`, `mbrlen` and `mbsrtowcs` keeps its own internal state,
used when the title passes none (C11 7.29.6.3, 7.22.7, standard); the four never share one
(`test_libc_core` "mbrlen: not mbrtowc's state", "mbtowc: not mbrtowc's state"). Per thread
(rank 6), under a pthread key.

- `size_t mbrtowc(uint16_t *dst, const char *src, size_t n, void *state)` (`qVHpv0PxouI`): the
  decoder on `state` (its own when null), the unit stored at `*dst` when `dst` is not null and a
  character was completed; one unit written, never a 32-bit one (`test_libc_core` control 3).
  `n` 0: `(size_t)-2`. A null `src` acts as `mbrtowc(NULL, "", 1, state)` (standard): 0 from the
  initial state, `(size_t)-1` EILSEQ when a sequence is pending.
- `int mbtowc(uint16_t *dst, const char *src, size_t n)` (`6eU9xX9oEdQ`): its own state. A null
  `src` resets that state to initial and answers 0 (no shift states). `n` above 3 is treated as 3
  (rank 6). An invalid sequence: -1, errno EILSEQ; an unfinished one: -1 with errno untouched, the
  partial sequence kept in its state until a null-`src` call (rank 6). Otherwise as `mbrtowc`.
- `size_t mbrlen(const char *src, size_t n, void *state)` (`j6OnScWpu7k`): `mbrtowc` without a
  destination, on `state` or its own; **a null `src` resets the state (given or own) to initial and
  answers 0** (rank 6; differs from `mbrtowc`'s null rule).
- `size_t mbsrtowcs(uint16_t *dst, const char **src, size_t cap, void *state)` (`8hygs6D9KBY`),
  rank 6 throughout, on `state` or its own:
  - with a destination, its first unit is 0 on return even when `cap` is 0 and nothing was
    converted (pinned: "capacity 0 zeroes the first unit");
  - characters are decoded from `*src` one after another; each is limited to its at most three
    bytes, so a sequence cut by the string's terminator is invalid, not unfinished;
  - the terminator ends the call: the answer is the number of units before it, the 0 unit is
    stored when there is room, and `*src` becomes null when there is a destination;
  - with a destination, after `cap` units the call ends with `*src` at the next character;
  - an invalid or cut sequence: `(size_t)-1`, errno EILSEQ; with a destination, `*src` points at
    the first byte of that character and the units before it are stored;
  - with no destination `cap` is ignored and `*src` never changes.
- `size_t wcstombs(char *dst, const uint16_t *src, size_t cap)` (`v7S7LhP2OJc`), rank 6: each
  unit is encoded as the kept `ariel_wcrtomb` encodes it (1 to 3 bytes, the low 16 bits, a
  surrogate as is); the answer is the byte count before the terminator; the terminator is stored
  when it fits. With a destination the call stops when `cap` bytes are written, **even inside a
  character** (pinned: capacity 2 leaves `'A'` and the first byte of e-acute); with none, `cap` is
  ignored. It touches no state.

## 6. The locale data and the collation calls

**`localeconv`** (`0hlfW1O4Aa4`): `void *localeconv(void)` returns the same object every call,
filled before the title runs. The console's libc is Dinkumware's and its `lconv` is Dinkumware's
layout, not POSIX's (rank 6; `test_libc_core` control 6 shows glibc's differs). 0x90 bytes:

| Offset | Content | Value |
|---|---|---|
| 0x00..0x37 | seven `char *` (the monetary strings) | each `""` |
| 0x38..0x45 | fourteen `char` (the monetary and sign fields) | each `CHAR_MAX` (127) |
| 0x46, 0x47 | padding | 0 |
| 0x48 | `decimal_point` | `"."` |
| 0x50, 0x58 | `grouping`, `thousands_sep` | `""` |
| 0x60, 0x68 | Dinkumware's fractional grouping and separator | `""` |
| 0x70, 0x78 | Dinkumware's false and true names | `"false"`, `"true"` |
| 0x80, 0x88 | Dinkumware's no and yes names | `""` |

The "C" locale values of the C standard fields are C11 7.11.2.1 (standard); the offsets and the
four Dinkumware name strings are rank 6. The strings must stay valid for the run.

- `int strcoll(const char *a, const char *b)` (`gjbmYpP-XJQ`, rank 6): byte order as unsigned
  char; the answer is the **difference of the first differing bytes** (`strcoll("\xe9", "a")`
  0x88, `strcoll("ab", "a")` `'b'`), 0 when equal.
- `size_t strxfrm(char *dst, const char *src, size_t count)` (`zogPrkd46DY`, rank 6): answers
  `strlen(src)`; `count` 0 writes nothing (`dst` may be null); otherwise the string with its
  terminator when the length is below `count`, else exactly `count` bytes, no terminator.
- `int wcscmp(const uint16_t *a, const uint16_t *b)` (`pNtJdE3x49E`, rank 6): units compared
  unsigned (0x8000 above `'A'`), answer -1, 0 or 1; a string that continues past the other's end
  is the greater (1).
- `size_t wcsxfrm(uint16_t *dst, const uint16_t *src, size_t count)` (`VuMMb5CfpEw`, rank 6):
  `strxfrm` in 16-bit units (`count` in units).

## 7. Small string and number calls

- `int strncasecmp(const char *a, const char *b, size_t n)` (`pXvbDfchu6k`, rank 6): compares at
  most `n` bytes, folding only `A`-`Z`; stops at a terminator; answers -1, 0 or 1 (not a
  difference: FreeBSD's answers the difference, the console reportedly the sign); bytes compared
  as unsigned (`"\xc9"` before `"\xe9"`, no fold above ASCII).
- `size_t strlcpy(char *dst, const char *src, size_t size)` (`SfQIZcqvvms`) and
  `size_t strlcat(char *dst, const char *src, size_t size)` (`ByfjUZsWiyg`): FreeBSD's
  (`strlcpy(3)`, rank 3): the answer is the length the call tried to make; the result is cut to
  `size - 1` and terminated when `size` > 0; `size` 0 writes nothing; a `strlcat` destination with
  no terminator within `size` gets nothing and the answer is `size + strlen(src)`.
- `lldiv_t lldiv(long long num, long long den)` (`iVhJZvAO2aQ`), result `{ long long quot, rem; }`
  returned in registers as the SysV ABI returns a 16-byte struct: the quotient toward zero (C11);
  `den` -1 gives `{ -num with wrap-around, 0 }` so `LLONG_MIN / -1` is `{ LLONG_MIN, 0 }` (rank 6);
  `den` 0 faults on the console as any x86 `idiv` does: Ariel stops the run naming the call
  (**Ariel's choice**, tested).
- `int rand(void)` (`cpCOXWMgha0`), `void srand(unsigned seed)` (`VPbJwTCgME0`), rank 6 only (see
  section 12 item 11): one 64-bit state for the process, 1 at start; each `rand` first sets
  `state = state * 0x5851F42D4C957F2D + 1` (mod 2^64), then answers bits 32..61 of the new state
  (0..0x3FFFFFFF). `srand(seed)` sets the state to `seed` zero-extended (so `srand(1)` restarts the
  start sequence and `srand(0)` makes the next value 0). Safe to call from several threads
  (**implementer's choice** how).

## 8. sceLibcMspace*

The title hands a region of its own memory; the mspace serves blocks from it with the heap
allocator that stays in `libc_core.c` (read it: its pool, region and block calls, its ownership
check). Common: a block pointer not given by the mspace it is passed to (or already freed) stops
the run naming the call (**Ariel's choice**; the console's libc aborts, not measured; tested with
a block of another mspace). Unknown handle: errno EINVAL.

- `void *sceLibcMspaceCreate(const char *name, void *base, size_t capacity, unsigned flags)`
  (`-hn1tcVHq5Q`): the handle **is `base`** (AnyPS5 rank 6; Kyty and shadPS4 also hand back a
  pointer, rank 5 for "a pointer"). Refused with NULL and errno EINVAL: a null `base`; a `base`
  not aligned to 16; a `capacity` too small for the reserved header plus the allocator's smallest
  region (a 64-byte region must fail, tested); `base + capacity` past the address space; `flags`
  with any bit other than bit 0 (bit 0 = the caller promises single-threaded use; Kyty and
  AnyPS5 accept only 0 and 1, rank 5); a region that overlaps a live mspace's region, unless it
  lies wholly inside it (a block of that mspace turned into a nested mspace is allowed, tested).
  More than 64 live mspaces: NULL, ENOMEM (64 **Ariel's choice**). The first bytes of the region
  are reserved (section 12 item 5), the rest serves blocks. One log line naming the mspace, its
  base and size (wording **implementer's choice**).
- `int sceLibcMspaceDestroy(void *h)`: 0, the handle no longer known (its region is the title's
  again, nothing written); an unknown handle -1 (rank 6; shadPS4 answers 1). Not bound in
  `nid_table.c` (its NID is not in the table); the test calls it.
- `void *sceLibcMspaceMalloc(void *h, size_t n)` (`OJjm-QOIHlI`): a block of at least `n` bytes
  inside the region; none: NULL, ENOMEM.
- `void sceLibcMspaceFree(void *h, void *p)` (`Vla-Z+eXlxo`): a null `p` does nothing.
- `void *sceLibcMspaceCalloc(void *h, size_t n, size_t size)` (`LYo3GhIlB38`): `n * size`
  overflowing: NULL, ENOMEM; else a zeroed block, or NULL, ENOMEM.
- `void *sceLibcMspaceRealloc(void *h, void *p, size_t n)` (`gigoVHZvVPE`): null `p` is Malloc;
  `n` 0 frees `p` and answers NULL (rank 6); otherwise the block resized, the contents kept up to
  the smaller size; on failure NULL, ENOMEM, `p` still valid.
- `int sceLibcMspacePosixMemalign(void *h, void **out, size_t align, size_t n)` (`qWESlyXMI3E`):
  answers the error, as `posix_memalign` (POSIX): EINVAL for a null `out`, `align` below 8 or not
  a power of two, an unknown handle; ENOMEM when no block; else 0 and `*out` aligned to `align`.
  errno: see section 12 item 6.
- `size_t sceLibcMspaceMallocUsableSize(const void *p)` (`fEoW6BJsPt4`): no handle (rank 6); a
  null `p` 0; otherwise the usable bytes of a block of any live mspace (the allocator's own
  rounding: 1000 gives 1024, tested).
- Every call is logged with `ARIEL_CALL` (Create) or `ARIEL_CALL_HOT` (the rest).

## 9. getifaddrs / freeifaddrs

`int getifaddrs(struct ifaddrs **list)` (`j-gWL6wDros`), `void freeifaddrs(struct ifaddrs *)`
(`N2OjwJJGjeQ`). The network is real (`docs/DECISIONS.md` 2026-11-10): the list describes the
board's interfaces in FreeBSD's layouts. **Deviation (recorded):** the board's interface names, not
a console's (no source names the console's).

Layouts a title reads (FreeBSD 11.0, rank 3, little-endian, LP64):

- `struct ifaddrs` (`include/ifaddrs.h`), 56 bytes: next 0, name 8, flags (u32) 16, addr 24,
  netmask 32, dstaddr / broadaddr 40, data 48.
- `sockaddr_in` (`netinet/in.h`) 16 bytes: len 16, family 2 (AF_INET), port 0, address at 4.
- `sockaddr_in6` (`netinet6/in6.h`) 28 bytes: len 28, family 28 (AF_INET6), address at 8, scope
  id (u32) at 24, the rest 0.
- `sockaddr_dl` (`net/if_dl.h`): len, family 18 (AF_LINK), index (u16) at 2, type at 4, name
  length at 5, address length at 6, selector length 0 at 7, then the name (no terminator) and the
  hardware address right after it. Its length is FreeBSD's rule for an interface's link address
  (`sys/net/if.c` lines 720-724): 8 + `IFNAMSIZ` (16) + address length, at least 54 (the struct's
  size), rounded up to 8 (56 for `lo` and `eth0`, tested).
- `struct if_data` (`net/if.h`), 152 bytes: type 0, physical 1, address length 2, header length 3,
  link state 4, vhid 5, data length (u16) 6, MTU (u32) 8, metric 12, baud rate (u64) 16, then u64
  counters: in packets 24, in errors 32, out packets 40, out errors 48, collisions 56, in bytes 64,
  out bytes 72, in multicasts 80, out multicasts 88, in drops 96, out drops 104, no-protocol 112,
  hwassist 120, epoch 128, last change 136.

Content (Ariel's mapping of the Linux host onto these layouts; facts on each side cited):

- One entry per interface for its link level, followed by one per address of that interface:
  FreeBSD's order (the link entry first, then its addresses; `lib/libc/net/getifaddrs.c`, rank 3).
  Interfaces in the order the host lists them first; addresses (IPv4, IPv6) in the host's order.
  Host entries of any other family are skipped.
- `name`: the host's. `flags`: the host's IFF_UP 0x1, BROADCAST 0x2, LOOPBACK 0x8, POINTOPOINT
  0x10, RUNNING 0x40, NOARP 0x80, PROMISC 0x100, ALLMULTI 0x200 kept (the same values on Linux
  and FreeBSD); Linux's MULTICAST 0x1000 given as FreeBSD's 0x8000; every other bit dropped
  (Linux `include/uapi/linux/if.h`, FreeBSD `net/if.h`; tested: `lo` 0x49, `eth0` 0x8043).
- Link entry: `addr` a `sockaddr_dl` with the host's interface index, the type (Ethernet
  `IFT_ETHER` 0x6, loopback `IFT_LOOP` 0x18, PPP `IFT_PPP` 0x17, anything else `IFT_OTHER` 0x1;
  values FreeBSD `net/if_types.h`), the name, and the hardware address (none for loopback, as
  FreeBSD's loopback has none; else the host's, at most the 8 bytes Linux's `sockaddr_ll` holds);
  no netmask, no dstaddr; `data` an `if_data`: type as above, address length as in the
  `sockaddr_dl`, header length 14 for Ethernet (`ETHER_HDR_LEN`) and 0 otherwise, link state
  `LINK_STATE_UP` 2 or `LINK_STATE_DOWN` 1 (section 12 item 7), data length 152, the MTU (the
  host's `<sysfs>/<name>/mtu`, the same value as `SIOCGIFMTU`), baud rate the host's link speed
  in Mb/s times 10^6 when the host reports one above 0, else 0; the counters in section 12 item 8;
  every other field 0.
- Address entries: `addr` the address as `sockaddr_in` / `sockaddr_in6`; `netmask` the same family;
  `dstaddr` for a point-to-point interface the peer address of the same family, for an IPv4
  broadcast interface the host's broadcast address, or when the host gives none the address with
  every host bit of the mask set (FreeBSD's default broadcast, `sys/netinet/in.c` lines
  424-436); else null. `data` null (section 12
  item 9).
- Nothing listed: `*list` null, answer 0. A null `list`: -1, errno EFAULT.
- The host's enumeration failing: -1 with errno (section 12 item 10).
- Memory: one block holding the entries and everything they point to, so `freeifaddrs` releases
  it with one free (FreeBSD's `getifaddrs.c` does the same, rank 3); Ariel's own host heap, since
  only `freeifaddrs` frees it. Every pointed-to item aligned to 8.
- Host names of 16 bytes or more, an address with no netmask, a link entry whose index does not
  fit 16 bits, two link entries for one name, or no MTU: stop the run naming the cause (these
  cannot occur on Linux, whose names are at most 15 bytes; **Ariel's choice**, the first two
  tested).
- Test inputs (internal contract, section 11): a host list and a sysfs root replace the host's.

## 10. basename, strerror, strerror_r

- `char *basename(const char *path)` (`rg5JEBlKCuo`): FreeBSD 11.0's `basename(3)` result
  (`lib/libc/gen/basename.c`, rank 3): a null or empty path `"."`; trailing slashes ignored; a
  path of only slashes `"/"`; otherwise the part after the last slash; a result of 1024 bytes
  (`MAXPATHLEN`) or more: NULL, errno ENAMETOOLONG. The result is in a buffer of 1024 bytes that
  the call owns: **one per thread** (rank 6 reports a thread-local buffer; FreeBSD has one per
  process; per thread is safe for both); allocation failure NULL, ENOMEM.
- `char *strerror(int e)` (`RIa6GnWp+iU`) answers a per-thread buffer of 128 bytes (the kept
  per-thread record's `err`); `int strerror_r(int e, char *buf, size_t len)` (`RBcs3uut1TA`).
  The text of `e` (the console's, rank 6 unless marked):
  - 0: `"No error"` (FreeBSD's is `"No error: 0"`);
  - 1..94: FreeBSD 11.0's `lib/libc/gen/errlst.c` string for that number (rank 3 for the text;
    credit FreeBSD in the file), except 30 `"Read-only filesystem"` (section 12 item 2);
  - 95 and 96 are not named (FreeBSD names them): they take the last rule;
  - a few larger numbers have texts of their own (section 12 item 1);
  - any other value: `"error_code=0x%08x"` of `e` as unsigned (95 gives `"error_code=0x0000005f"`).
  - `strerror` sets no errno.
  - `strerror_r`: `len` below 23: answers ERANGE (34), writes nothing; a null `buf` with `len` 23 or
    more: stop the run naming the call (the console writes through it); otherwise the text cut to
    `len - 1` bytes and terminated, answer 0 **even when cut** (tested: 84 in 23 bytes gives
    `"Value too large to be "`); the title's errno is never changed.

## 11. Ariel's internal contract

- **Exports, unchanged names and signatures** (non-static; `nid_table.c` declares the functions
  `void name(void)` at lines 54-57, 67-68, 73-88, 574-576 and binds the rows given above;
  everything else in the new code `static`):
  - `libc_core.c`: the eight `sceLibcMspace*` of section 8 under their own names; every other
    function of sections 3-7 as `ariel_<name>` with the section's signature (`ariel_lldiv` with a
    result type of two `long long`); `void ariel_heap_stats(void *mspace, size_t *in_use,
    size_t *system)` (test only: a null `mspace` the heap's figures, a live handle that mspace's,
    an unknown one 0 and 0, from the allocator's counters); data `ariel_DefaultRuneLocale` (4224
    bytes; `nid_table.c` declares `char[4224]`, the test `unsigned char[4224]`),
    `ariel_CurrentRuneLocale` (a pointer object; the test compares its value with
    `ariel_DefaultRuneLocale`'s address), `int ariel_mb_cur_max`, `int ariel_mb_sb_limit`.
  - `libc_internal.c`: `char *ariel_basename(const char *)`, `int ariel_getifaddrs(...)`,
    `void ariel_freeifaddrs(...)` (the FreeBSD `ifaddrs` layout of section 9 as their pointee),
    and the two test inputs `const struct ifaddrs *ariel_libc_ifaddrs;` (Linux's `struct ifaddrs`;
    null = ask the host with `getifaddrs(3)`) and `const char *ariel_libc_sysfs = "/sys/class/net";`
    (the sysfs root read for `<name>/mtu`, `<name>/speed`, `<name>/statistics/<counter>`).
  - `libc_stdio.c`: `char *ariel_strerror(int)`, `int ariel_strerror_r(int, char *, size_t)`.
- **Used from the kept code.** `set_errno` (each file), `ariel_heap_malloc` and the allocator,
  `ariel_wcrtomb`, `BSD_*` defines, `PATH_MAX_PS5` (1024), the per-thread record of
  `libc_stdio.c`; `int bsd_errno(int linux_errno)` from `kernel_file.c` (linked into
  `test_libc_internal` through `LIBCI`, `system/Makefile` line 421, and into the loader).
- **Build.** The three files are in `LOADER` (`system/Makefile` line 27); `test_libc_core` links
  `libc_core.c` alone, `test_stdio` links `libc_stdio.c` with `libc_core.c` (lines 424-427).
  Warnings are errors.
- **Logging.** `ARIEL_CALL` / `ARIEL_CALL_HOT` where the old calls had them (`basename`,
  `getifaddrs`, `freeifaddrs`, the mspace calls); the class calls and conversions are not logged.

## 12. Needs a source or Ariel's own choice

AnyPS5-only figures (no permissive or console source), with the recommendation:

1. **strerror above 94.** Two rank-6 facts: the texts stop at 94, and a number without a text gives
   `"error_code=0x%08x"`. AnyPS5 also has texts for a few larger numbers, 152 among them.
   **Recommend:** keep both facts (observable, pinned by the test); no text above 94 until a dump of
   a title's own `libc.prx` (rank 2) shows the console's list; `test_stdio` "strerror 152" changes
   to `"error_code=0x00000098"`.
2. **EROFS 30 "Read-only filesystem"** against FreeBSD 11.0's "Read-only file system" (checked
   in 9.0, 10.0, 10.3 and 11.0: all "file system"). **Recommend:** keep the rank-6 text (one
   string, a fact claim; the `test_stdio` control relies on it), to be checked first in a rank-2
   read of `libc.prx`.
3. **The 23-byte floor of `strerror_r`**, and the answer 0 for a cut text (FreeBSD answers
   ERANGE). **Recommend:** keep (rank 6, tested).
4. **The mbstate layout** inside the title's object (the old code's own offsets). **Recommend:**
   Ariel's own layout within the first 16 bytes; `test_libc_core` "mbrtowc: state keeps the
   pending count" (which reads a byte at offset 0xA) is replaced by a behaviour check (a pending
   sequence resumed through a copy of the state). Overlong and surrogate acceptance: keep (rank 6;
   FreeBSD's `utf8.c` refuses both, but it is not the console's libc).
5. **The mspace header and minimum.** AnyPS5 reserves 64 bytes and needs 64 + 32; shadPS4 needs
   more than 0x580; the console's own mspace keeps a control block at its handle with the name at
   +0x3B0 and a number at +0x3F4 (`research/libkernel-spec/libc-ext.md`, rank 2). **Recommend:**
   reserve 64 bytes, **Ariel's choice**, recorded as such (the tests "past its 64-byte header" and
   "one block of the whole region" keep passing); the console-like 0x400-byte control block with
   the name at +0x3B0 is a later option, not this step.
6. **`sceLibcMspacePosixMemalign` and errno.** **Recommend:** errno untouched (POSIX
   `posix_memalign`); the old code wrote EINVAL to errno for an unknown handle.
7. **Link state.** AnyPS5 decides loopback by IFF_UP and the rest by Linux's IFF_LOWER_UP.
   **Recommend:** Linux's IFF_LOWER_UP (0x10000, the carrier) for every interface (Linux sets it
   on an up `lo`; FreeBSD's loopback reports up); the tests' `lo` carries it already.
8. **Counters.** AnyPS5 reads ten sysfs files and falls back to the host list's
   `rtnl_link_stats` when one is missing. **Recommend:** one source, sysfs (64-bit counters,
   `Documentation/ABI/testing/sysfs-class-net-statistics`): `rx_packets` in packets, `rx_errors`
   in errors, `tx_packets` out packets, `tx_errors` out errors, `collisions`, `rx_bytes` in bytes,
   `tx_bytes` out bytes, `multicast` in multicasts, `rx_dropped` in drops, `tx_dropped` out drops;
   a missing file gives 0 for that counter; out multicasts 0 (Linux has no such counter). The
   tests "lo's counters ... rtnl_link_stats" and "control: a missing counter file" are rewritten.
9. **Per-address `if_data`.** FreeBSD gives address entries an `if_data` too (rank 3); Linux has
   no per-address counters. **Recommend:** null, a recorded deviation (tested today).
10. **Host failure.** AnyPS5 maps four host errnos and stops on the rest. **Recommend:**
    `bsd_errno()` for every host errno, no stop.
11. **`rand` constants** (multiplier, increment, bits 32..61, `srand` = whole state). The only
    source is AnyPS5; the sequence is observable. **Recommend:** keep as a rank-6 fact (tested),
    to be checked against a rank-2 read of `libc.prx` when one is made.
12. **`basename` buffer per thread** (rank 6) and **`btowc` lead bytes without errno** (rank 6):
    keep.

## 13. Tests

`system/test_libc_core.c`:

- Stand as requirements: the heap checks and both heap controls (not part of this step, must still
  pass); the mspace checks (section 12 items 5 and 6 decide the two header checks); `rand` / `srand`
  and its control; `strncasecmp`, `strlcpy` / `strlcat` and the `strncpy` control; every
  `mbrtowc` and `mbtowc` check except the offset-0xA one (section 12 item 4) and control 3; `wcrtomb`,
  `wcschr`, `wmemmove` (kept code); `lldiv`; the narrow masks, EOF, signed bytes, the two stops and
  control 4; the rune table field checks (magic, encoding, pointers, invalid rune, `'7'`, `'b'`,
  0x80, the empty tail, the case maps), `__mb_cur_max`, `__mb_sb_limit`; `wctype`, the `isw*`,
  `towlower` / `towupper`, `btowc` / `wctob` and control 5; `setlocale`; `localeconv` field by
  field and control 6; `strcoll`, `strxfrm`, `wcscmp`, `wcscoll`, `wcsxfrm`; `mbrlen`,
  `mbsrtowcs`, `wcstombs`.
- Copied design, rewrite from this spec (assertions may stay as facts): the rune block (the audit's
  lines 537-566: its sequence of checks and the 256-byte agreement loop follow the emulator's own
  test). Rewrite it as checks of section 4's table against FreeBSD's `table.c` classes and of
  section 3's masks, in an order and shape of your own; add a control that a table with one wrong
  bit (a mutant copy) fails it.
- Pin AnyPS5-only behaviour: "mbrtowc: state keeps the pending count" (item 4).
- Worth adding: `btowc(0xC3)` leaves errno untouched while `btowc(0xBF)` sets 86; `mbrtowc` with a
  null `src` after a pending lead answers -1 with EILSEQ; `wctype("number")` 0x400000.

`system/test_libc_internal.c`: `basename` cases (all stand); `getifaddrs`: the order, both
`sockaddr_dl`, both `if_data` headers, the flags, the broadcast (given and computed), the IPv6
layout and netmask, the two stops, nothing listed, EFAULT, the host's own `lo` stand; "lo's
counters ... rtnl_link_stats" and "control: a missing counter file" pin the old counter design
(item 8); "control: eth0 without LOWER_UP is seen down" stands.

`system/test_stdio.c`: `strerror` 2, 0, 30, 84, 95 and every `strerror_r` check and the null-buffer
stop stand; "strerror 152" depends on item 1; the glibc `strerror(30)` control stands with item 2.

Every new check needs a real mutant seen failing (README "Lessons"), not an inverse assertion.

## 14. To decide

Items 1-12 of section 12, each with its recommendation; and 13: the L items (`strncasecmp`,
`strlcpy`, `strlcat`, `strcoll`, `strxfrm`, `wcscmp`, `wcsxfrm`, `lldiv`, `rand`, `srand`,
`basename`) are in the cut although the audit rates them low, as their text is literal: keep them.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** items 1-11 of section 12 as recommended; the low-rated items (strncasecmp, strlcpy / strlcat, strcoll / strxfrm, wcscmp / wcsxfrm, lldiv, rand / srand, basename) are cut too, since their text was copied literally; the tests named change with them (the mbstate offset check becomes a behaviour check, the two getifaddrs counter checks, "strerror 152", the rune block of test_libc_core.c rewritten).
