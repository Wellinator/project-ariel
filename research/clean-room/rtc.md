# libSceRtc dates, ticks, local time and RFC 3339 text: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of `system/libs/rtc.c`, lot-3 body (every function after `sceRtcGetCurrentNetworkTick`). The
read-only audit of 2026-12-08 rates that body H (a C transliteration of a GPL-2.0-only emulator).
This file is the whole input of the implementer of step 2. It holds facts only: the title-visible
interface, observed behaviour with its source and rank, Ariel's internal contract, and the
requirements in the tests. Nothing here describes how another implementation is built.

## 0. Rules for the implementer

- Read: this file; `research/clean-room/README.md`; Ariel's own headers (`system/libs/process.h`);
  what remains of `system/libs/rtc.c` after the cut (the header comment, the tick constants,
  `ariel_rtc_current_tick`, `sceRtcGetCurrentTick`, `sceRtcGetCurrentNetworkTick`);
  `system/test_rtc.c`, `system/Makefile`, `system/libs/nid_table.c`; `research/clean-room/kernel_tz.md`
  and `system/libs/kernel_tz.c` (libkernel's local-time conversions, if section 7 R1 is decided
  that way); RFC 3339; H. Hinnant, "chrono-Compatible Low-Level Date Algorithms" (public domain),
  or any other public calendar source; glibc / POSIX documentation (`localtime_r`, `tm_gmtoff`,
  `tzset`).
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); the removed code in any form (`git log -p`, `git show`,
  `git blame`, `git diff` or an old checkout of `system/libs/rtc.c`); `private/license-audit-20261208/`;
  the "Lot 3" section of `research/libSceRtc-spec.md` (it cites the old code line by line).
- Run the cut with `bash research/clean-room/cuts/rtc.sh` from the repository root **without
  opening the script**. It prints only a line count. It refuses (exit 1) if `rtc.c` changed since
  this spec was written; then ask the main session.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 4 a third party's
  measurement or firmware reading as an emulator's notes report it (here AnyPS5's note
  `docs/dev/debt/libSceRtc.md`: PS4 10.71 processes, PS5 payload processes on firmware 11.60 and
  13.60, the 13.42 module run natively); 5 two emulators that agree (AnyPS5 and shadPS4, a PS4
  emulator with the same libSceRtc names and NIDs); 6 one emulator alone. Where a fact is cited to
  an emulator, it is restated here so the source is not needed.
- Nothing in this file was measured on a PS5 by the project, nor on the board.

## 1. The cut

`bash research/clean-room/cuts/rtc.sh` (tried on a copy 2026-12-21: exit 0, 345 lines removed,
the file then ends with `sceRtcGetCurrentNetworkTick` and one marker line). It removes every
definition of the lot-3 body: the eleven title-visible functions of section 3 and everything that
served them (the date structure, the error constants other than `0x80B50002`, all helpers). What
stays: lines 1-61 (the header comment, `RTC_ERROR_INVALID_POINTER`, `RTC_TICKS_PER_SECOND`,
`RTC_UNIX_EPOCH_DAYS`, `RTC_UNIX_EPOCH_TICK`, `ariel_rtc_current_tick`, `sceRtcGetCurrentTick`,
`RTC_ERROR_NETWORK_CLOCK_UNAVAILABLE`, `sceRtcGetCurrentNetworkTick`); the audit rated them clean.
Write the new functions below the marker. Do not change what stays.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function is reached from title code through
  `system/libs/nid_table.c`. Every function returns `int`: 0 or a value of section 4, or the
  value stated.
- **The tick** (`SceRtcTick`, an unsigned 64-bit integer passed by pointer): microseconds since
  0001-01-01 00:00:00 UTC in the proleptic Gregorian calendar. 1970-01-01 is day 719162 (AnyPS5
  and shadPS4 agree, rank 5; `test_rtc` counts it day by day). The last tick of year 9999 is
  3652059 days x 86400 x 10^6 - 1 = 315537897599999999 (3652059 = the days of years 1..9999,
  calendar arithmetic).
- **SceRtcDateTime**, 16 bytes, the title's memory: year u16 +0, month u16 +2, day u16 +4, hour u16
  +6, minute u16 +8, second u16 +10, microsecond u32 +12 (AnyPS5 and shadPS4 agree, rank 5).
- **The calendar.** Proleptic Gregorian: a year is a leap year when divisible by 4 and not by 100,
  or divisible by 400; February has 29 days in a leap year. 0001-01-01 is a Monday, 1970-01-01 a
  Thursday (calendar facts). Conversions between a date and a day count: any public algorithm
  (Hinnant's paper is the suggested one, cited by name in the code; its own variable names and
  shifts are free to use, it is public domain).
- **The date check** (the console's `sceRtcCheckValid`, not supplied by Ariel, AnyPS5 and shadPS4
  agree, rank 5): the first failing rule answers, in this order: year 1..9999 `0x80B50008`; month
  1..12 `0x80B50009`; day 1..days of that month `0x80B5000A`; hour <= 23 `0x80B5000B`; minute <= 59
  `0x80B5000C`; second <= 59 `0x80B5000D`; microsecond <= 999999 `0x80B5000E`.
- **Unmapped pointers.** A non-null pointer the title passes is used as is; a bad one faults as on
  the console (AnyPS5's `0x80B50002` for unreadable memory is its host-safety fallback, its note).
- **The zone** for local time: the one libkernel's local time uses in Ariel (`kernel_tz.md` 2.3:
  glibc's `TZ` if set, else `/etc/localtime`, the board's), its offset **at the instant** in
  question (standard offset plus daylight saving in effect). A `TZ` change during the run takes
  effect at the next call (`test_rtc` switches zones between calls). The console asks its kernel for
  the zone (AnyPS5's note, a firmware reading, rank 4); shadPS4 calls libkernel's conversion
  functions too (rank 6).
- **Logging.** Every export begins with `ARIEL_CALL` or `ARIEL_CALL_HOT` (`process.h`); use the
  latter for calls a title may make every frame (the tick and date conversions).

## 3. The functions (NIDs in `nid_table.c`, library libSceRtc)

### sceRtcIsLeapYear (`Ug8pCwQvh0c`)

`int sceRtcIsLeapYear(int year)`: 1 for a leap year, 0 otherwise; `year < 1` answers `0x80B50008`.
No upper bound (10000 and beyond are answered by the rule) (AnyPS5 and shadPS4 agree, rank 5).
Title C imports it.

### sceRtcGetDayOfWeek (`CyIK-i4XdgQ`)

`int sceRtcGetDayOfWeek(int year, int month, int day)`: 0 Sunday .. 6 Saturday. Checks, the first
failing answers: month 1..12 `0x80B50009`; year 1..9999 `0x80B50008`; day 1..days of that month
`0x80B5000A`. These codes, and the month coming before the year, were measured on a PS5 Pro
(firmware 13.60, a payload process) and on PS4 10.71 for a process built with SDK 0x03000000 or
later (rank 4). For a process of an older PS4 SDK the year comes first and has no maximum; a PS5
title always gets the rule above (the note). Title C imports it.

### sceRtcGetTickResolution (`jMNwqYr4R-k`)

`int sceRtcGetTickResolution(void)`: 1000000 (AnyPS5 and shadPS4 agree, rank 5).

### sceRtcGetTick (`8w-H19ip48I`)

`int sceRtcGetTick(const SceRtcDateTime *time, SceRtcTick *tick)`: the tick of the date. Either
pointer null `0x80B50002`, before any date check; then the date check (section 2); on any error
`*tick` is not written (AnyPS5, rank 6; shadPS4 returns the date check's error the same way, rank
5 for the check). Title C.

### sceRtcSetTick (`ueega6v3GUw`)

`int sceRtcSetTick(SceRtcDateTime *time, const SceRtcTick *tick)`: the date of any tick, no check:
year, month, day, hour, minute, second, microsecond of that instant. Either pointer null
`0x80B50002`. A tick past year 65535 stores the year in its 16-bit field (the low 16 bits), as the
console's own conversions do (rank 4 for the formatter, the note; for this function AnyPS5,
rank 6). Title C.

### sceRtcGetTime_t (`BtqmpTRXHgk`)

`int sceRtcGetTime_t(const SceRtcDateTime *time, int64_t *seconds)`: the date's whole seconds since
1970-01-01 00:00:00 as a 64-bit signed count, the microseconds dropped. Either pointer null
`0x80B50002`; then the date check (nothing written on its errors); a valid date before 1970: see
section 7 R3. Values (AnyPS5's tests, rank 6; arithmetic): 1970-01-01 00:00:00 gives 0;
2000-01-01 00:00:00.999999 gives 946684800; 2106-02-07 06:28:16 gives 4294967296 (2^32: the
answer is 64 bits). Title E's `eboot.bin`.

### sceRtcGetCurrentClockLocalTime (`ZPD1YOKI+Kw`)

`int sceRtcGetCurrentClockLocalTime(SceRtcDateTime *time)`: the current UTC tick (what
`ariel_rtc_current_tick` answers) moved by the zone's offset at that instant, as a date. A null
pointer `0x80B50002` (AnyPS5, rank 6; shadPS4 answers `0x7FFEF9FE` there, rank 6: section 7 R4).
`0x80B50003` with nothing written when the current tick is past year 9999 or the moved tick falls
outside 0 .. the last tick of 9999 (AnyPS5, rank 6; the note: not measured). Title C's first call
(`eboot.bin+0x1afb4`).

### sceRtcConvertUtcToLocalTime (`M1TvFst-jrM`) and sceRtcConvertLocalTimeToUtc (`8Yr143yEnRo`)

`int sceRtcConvertUtcToLocalTime(const SceRtcTick *utc, SceRtcTick *local)`,
`int sceRtcConvertLocalTimeToUtc(const SceRtcTick *local, SceRtcTick *utc)`: ticks, not dates.

- Either pointer null `0x80B50002`. An input tick past the last tick of 9999 `0x80B50003`; a
  result outside 0 .. the last tick of 9999 `0x80B50003`. On every error the output is not written.
  Input and output may be the same tick (AnyPS5 and its tests, rank 6).
- To local: the input plus the zone's offset at the input instant (whole seconds; the microseconds
  carried unchanged).
- To UTC: the input less the zone's offset **at the resulting UTC instant**. For a local time that
  occurs exactly once this is the exact inverse of "to local" (required: `test_rtc` converts
  2024-03-10 03:30 EDT, half an hour after the United States' spring change, back to 07:30 UTC;
  using the offset of the local tick read as UTC would give an instant 3600 s off, the test's
  control). A local time that occurs twice or never: section 7 R1.
- Title D calls "to local" right after `sceRtcGetCurrentTick` (`eboot.bin+0x2d1531c`); title F
  calls both in its fallback when the network clock is unavailable (`research/libSceRtc-spec.md`,
  "sceRtcGetCurrentNetworkTick").

### sceRtcFormatRFC3339 (`WJ3rqFwymew`)

`int sceRtcFormatRFC3339(char *text, const SceRtcTick *utc, int zone_minutes)`.

- Checks, the first failing answers, nothing written on any error: `text` null `0x80B50002`; a
  null `utc` means the current tick (the note, PS5 native formatting, rank 4); `zone_minutes`
  outside -1439..1439 `0x80B50003` (rank 4); the tick plus `zone_minutes` minutes overflows or
  underflows 64 bits unsigned `0x80B50003` (PS4 10.71 for SDK 0x03000000 and later, which a PS5
  title always gets; a PS5 payload process on 11.60: zone -720 at the start of year 1 answers
  `0x80B50003`, rank 4); the shifted tick's year outside 1..9999 `0x80B50008` (rank 4; the year
  rule is section 7 R2).
- The text, NUL-terminated, at most 29 bytes with the NUL:
  `YYYY-MM-DDThh:mm:ss.ff` of the shifted tick (four-digit zero-padded year, two digits each for
  the rest; `ff` the hundredths of a second, the microseconds truncated, not rounded: the note,
  rank 4, "RFC3339 uses two fractional digits" and the precise variant's measured truncation),
  then `Z` when `zone_minutes` is 0 (AnyPS5 and shadPS4 agree, rank 5), else the sign `+` or `-`
  and `hh:mm` of the zone's absolute value (840 gives `+14:00`, measured on 11.60, rank 4).
- Examples (`test_rtc`): tick of 2026-11-09 12:34:56.789012 with zone 0 gives
  `2026-11-09T12:34:56.78Z`; with -180 `2026-11-09T09:34:56.78-03:00`.
- Titles A and C (A's through Sony's `libSceNpCppWebApi.prx`).

### sceRtcParseRFC3339 (`99bMGglFW3I`)

`int sceRtcParseRFC3339(SceRtcTick *utc, const char *text)`.

- Either pointer null `0x80B50002`.
- The accepted text, read from the start (AnyPS5, rank 6; it is RFC 3339 section 5.6's
  `date-time` with the differences marked): four digits, `-`, two digits, `-`, two digits; `T` or
  `t`; two digits, `:`, two digits, `:`, two digits; optionally `.` followed by digits (RFC 3339
  wants at least one digit; zero digits are accepted: section 4 item 3); then `Z`, `z`, or `+` / `-`
  with two digits, `:`, two digits. Anything else where one of these is due answers `0x80B50007`;
  whatever follows a complete text is not read. The offset's hours and minutes are not range
  checked. Of the fraction's digits the first six are the microseconds (a missing digit counts as
  0: `.78` is 780000 us); digits past the sixth add nothing.
- Then the date check of section 2 on the parsed fields, with one exception: when the first
  failing rule is the second and the second is 60 (a leap second), the call answers 0, the date is
  **not** stored, and `*utc` is still reduced by the offset (measured on PS5 13.60, the note,
  "Functional", rank 4; `test_rtc`: `*utc` 5000000000 and `...23:59:60+00:01` gives 5000000000 -
  60000000).
- Otherwise `*utc` = the date's tick less the offset (`+hh:mm` east of UTC: `09:34:56.78-03:00` is
  12:34:56.78 UTC). The subtraction wraps modulo 2^64 when the result would be negative
  (AnyPS5, rank 6).
- Titles A and C.

## 4. Constants and choices

Sourced: error codes `0x80B50002` invalid pointer, `0x80B50003` invalid value, `0x80B50007` bad
parse, `0x80B50008`..`0x80B5000E` year, month, day, hour, minute, second, microsecond (AnyPS5 and
shadPS4 agree, rank 5); 10^6 ticks per second; day 719162 for 1970-01-01 (rank 5 and the test's
count); the zone limit +-1439 (rank 4); 29 bytes of RFC 3339 text (follows from the format).

**Implementer's choice:** the calendar algorithm; how the zone offset is read (subject to R1);
log wording; the internal structure.

**Needs a source or Ariel's own choice** (the main session decides; recommendation first):

1. The leap-second rule's scope: a leap second with an invalid microsecond cannot occur (6 digits
   at most); nothing to decide. Recorded so the implementer does not invent another case.
2. The fraction with zero digits (`12:34:56.Z`): accepted by AnyPS5 (rank 6), refused by RFC 3339.
   Recommend accepting (unchanged behaviour, no title text known to carry it).
3. Digits past the sixth adding nothing, and the unchecked offset range (`+99:99`): AnyPS5 (rank 6).
   Recommend keeping both (unchanged).

## 5. Internal contract

- Exported symbols bound in `system/libs/nid_table.c` (declared there as `void name(void)`, near
  line 297): the eleven functions of section 3 plus the two that stay. Names and NIDs must not
  change.
- `ariel_rtc_current_tick` (stays, not cut) is called by `system/libs/np_trophy2.c` and stubbed in
  `system/test_np_trophy2.c`; its signature `uint64_t ariel_rtc_current_tick(void)` must not change.
  The new local-time functions read the current time through it.
- No other file uses anything from `rtc.c` (searched 2026-12-21). No shared struct; the date
  structure is local to `rtc.c` (a `_Static_assert` of 16 bytes is recommended).
- Build: `test_rtc` is built from `test_rtc.c` and `libs/rtc.c` only (`system/Makefile`, the
  `test_rtc` rule). If R1 routes the local-time functions through `kernel_tz.c`, add
  `libs/kernel_tz.c libs/kernel_process.c` to that rule (the `test_tz` rule shows what
  `kernel_tz.c` needs). `rtc.c` and `kernel_tz.c` are both in `ariel-run`'s loader list.

## 6. Tests (`system/test_rtc.c`, board-free, `make -C system check`; audited clean as code)

- Stand as requirements: the null answers; 719162 counted day by day; the current tick between two
  wall-clock reads and its Unix-epoch control; leap years 2000 / 1900 / 2024 and year 0; days of the
  week (1970-01-01 Thursday, 2026-11-09 Monday, 0001-01-01 Monday) and the month-before-year and
  10000 / 2023-02-29 refusals; the resolution; GetTick against the long count, SetTick back, tick 0;
  GetTick hour 24; the local clock at UTC+3 and UTC and its sign control; both RFC 3339 formats,
  zone 1440, the 64-bit underflow at tick 0 with -1, the null text; the parses (`Z`, `t` with
  `-03:00`, the seventh digit, no zone, month 13, the leap second, null); GetTime_t 1970, 2000,
  2106 and the long count, hour 24 with nothing written, both nulls, the 32-bit control; the two
  tick conversions (UTC+3 both ways, in place, the four range refusals with the output untouched,
  the nulls, UTC, the daylight-time instant and its one-step control); the network tick and its
  control.
- Pin AnyPS5-only behaviour (change if section 7 decides so): "GetTime_t 1969-12-31: INVALID_YEAR"
  and "0 written" (R3); "parse a 7th fraction digit adds nothing" (item 3, kept if recommended).
- Worth adding from rank-4 facts: FormatRFC3339 with zone 840 at tick 0 gives
  `0001-01-01T14:00:00.00+14:00`; zone -720 at tick 0 `0x80B50003`; a tick in year 10000
  `0x80B50008`; GetDayOfWeek(10000, 13, 1) `0x80B50009` (month before year); nothing written by
  FormatRFC3339 on an error. From R2 if taken: a tick in year 65537 formats as year 0001.

## 7. To decide (recommendation first)

- **R1. Where the zone offset comes from, and a local time that occurs twice or never.** (A) Call
  libkernel's `sceKernelConvertUtcToLocaltime` / `sceKernelConvertLocaltimeToUtc` (Ariel's
  `kernel_tz.c`, seconds), as the console's libSceRtc reads its kernel's zone (rank 4) and
  shadPS4 calls the same libkernel functions (rank 6); the doubled and skipped hours then follow
  libkernel's decided rule (`kernel_tz.md` T3, RFC 5545 section 3.3.5: the first occurrence; a
  skipped time read with the offset before the gap: US Eastern 2026-03-08 02:30 local is 07:30
  UTC). (B) Read the host zone in `rtc.c` itself, as before; the old answers for those two cases
  were the first occurrence and, for a skipped time, the offset after the gap (06:30 UTC for the
  example), AnyPS5's (rank 6). **Recommend A**: one zone rule for the whole system, closest to the
  console's structure; `test_rtc` passes unchanged under both (its instant occurs once). Add a test
  for the skipped hour either way.
- **R2. FormatRFC3339's year check.** The console's check cannot see past 16 bits, the width of the
  year in the date it makes from the shifted tick. Years 10000, 65535 and 65536 answer `0x80B50008`,
  but 65537 passes and is written as year 0001 (measured, PS5 payload processes 11.60 and 13.60,
  rank 4). The old code checked the full year (the same answers below year 65536). **Recommend
  following the console** (rank 4; a tick that large is only a title's bug, but the measured answer
  is known).
- **R3. GetTime_t for a valid date before 1970.** AnyPS5 writes 0 and answers `0x80B50008` (rank
  6); shadPS4 writes 0 and answers 0 (rank 6). No measurement; the sibling `sceRtcGetDosTime`
  was measured on 13.60 doing the AnyPS5 pattern (a year before 1980 writes 0 and answers
  `0x80B50008`, rank 4). **Recommend AnyPS5's answer** (0 written, `0x80B50008`; unchanged
  behaviour, supported by the measured sibling).
- **R4. GetCurrentClockLocalTime with a null pointer.** AnyPS5 `0x80B50002` (rank 6), shadPS4
  `0x7FFEF9FE` (rank 6). **Recommend `0x80B50002`**, the family's answer for every other null
  pointer (unchanged).

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation of the "To decide" / "Needs a source" sections is taken as written (rtc: R1 local time through libkernel's conversions, R2, R3, R4, the lenient RFC 3339 parsing; json2: D1-D8 as recommended, the AnyPS5-only constants kept and cited as single-emulator facts, rank 6).
