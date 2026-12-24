# libSceRtc specification (Part III step 5, 2026-11-07)

Scope: the libSceRtc functions title A calls, as Ariel supplies them (`system/libs/rtc.c`).
Title A's modules import three: `sceRtcGetCurrentTick` (its Unity code `Il2cppUserAssemblies.prx`
and its `Share.prx` plug-in), `sceRtcFormatRFC3339` and `sceRtcParseRFC3339` (the system's
`libSceNpCppWebApi.prx`, not called yet). The NID `18B2NS1y9UU` was named by hashing AnyPS5's
identifiers (`tools/ps5scan` `nid()`).

Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: **AnyPS5** `6c1efc7`
(`core/libs/prx/libSceRtc/Export.cpp`, its note `docs/dev/debt/libSceRtc.md`, which records PS4
10.71 measurements and readings of the PS5 13.60 module). Kyty `4733b7e` has no libSceRtc tick
calls. Nothing here was measured on a PS5.

**The tick.** A `SceRtcTick` is one 64-bit count of microseconds since 0001-01-01 00:00:00 UTC
(AnyPS5: `TICKS_PER_SECOND` 1000000, the Unix epoch at day 719162, the proleptic Gregorian
calendar).

## sceRtcGetCurrentTick

- `int f(SceRtcTick *tick)`: the current UTC time. A null pointer answers `0x80B50002`
  (`SCE_RTC_ERROR_INVALID_POINTER`, AnyPS5). The console reads its kernel clock 0 (AnyPS5's note,
  from the 13.60 module); AnyPS5 and Ariel read the host's wall clock (`CLOCK_REALTIME`).
- **Title A**: from `Il2cppUserAssemblies.prx+0x299db0`, after it opens its Unity resources.

## Test (`system/test_rtc.c`, 5 checks, in `make -C system check`)

The null answer; 719162 counted day by day from year 1 (an independent check of AnyPS5's
constant); the tick between two wall-clock reads around the call. Control: the same bounds must
reject a tick counted from the Unix epoch.

## Lot 3, titles A and C (2026-11-09)

The eight libSceRtc functions nothing supplied (`private/coverage/unbound4.tsv`): title C's
`GetCurrentClockLocalTime` (its first stop, `eboot.bin+0x1afb4`), `GetDayOfWeek`, `GetTick`,
`GetTickResolution`, `IsLeapYear`, `SetTick`, and A and C's `FormatRFC3339`, `ParseRFC3339`.
Source: AnyPS5 `Export.cpp` (file:line in `rtc.c`) and its note `docs/dev/debt/libSceRtc.md`,
which records PS4 10.71 measurements and PS5 13.60 ones; level 3.

- **SceRtcDateTime** (AnyPS5 `SceTypes.hpp:386-394`): six u16 (year, month, day, hour, minute,
  second) and a u32 microsecond, 16 bytes. Proleptic Gregorian, day 0 = 0001-01-01, a Monday; the
  conversions are H. Hinnant's public-domain days-from-civil / civil-from-days algorithms, the
  ones AnyPS5 uses, shifted to day 0. The last valid tick is the end of 9999-12-31.
- **Checks** (`sceRtcCheckValid`'s order): year 1..9999, month, day in its month, hour 23,
  minute 59, second 59, microsecond below 1000000; codes `0x80B50008`-`0x80B5000E`; a null
  pointer `0x80B50002`.
- `IsLeapYear(year)`: 1 / 0, a year below 1 INVALID_YEAR. `GetDayOfWeek(y, m, d)`: 0 Sunday ..
  6 Saturday; the month checked before the year (1..9999), then the day: the order of a title built
  with SDK 0x03000000 or later (measured on PS4 10.71), which AnyPS5 applies to every PS5 title.
  `GetTickResolution()`: 1000000. `GetTick(time, tick)`: a null tick first, then the checks.
  `SetTick(time, tick)`: the date of any tick, unchecked.
- `GetCurrentClockLocalTime(time)`: the current UTC tick moved by the zone's offset at that
  instant, as a date; a tick past 9999, or moved out of range, INVALID_VALUE (`0x80B50003`). The
  zone is the one libkernel's local time uses (`kernel_tz.c`: glibc's TZ, else
  `/etc/localtime`, the board's): `tm_gmtoff` at the instant. The console reads its kernel's zone
  (the note); a system setting for it does not exist in Ariel yet.
- `ConvertUtcToLocalTime(utc, local)` (NID `M1TvFst-jrM`, named by hashing; title D's first Rtc
  import nothing provided, 2026-11-22) and `ConvertLocalTimeToUtc(local, utc)` (`8Yr143yEnRo`):
  ticks, not dates. To local: the tick plus the zone's offset at that instant (the zone of
  `GetCurrentClockLocalTime`). To UTC: the offset belongs to the UTC instant, the unknown, so a
  first guess takes the offset at the local tick read as UTC and the answer takes the offset at
  that guess; a local time a few hours after a daylight-saving change comes back to the instant
  it was made from. Either pointer null INVALID_POINTER; a tick past 9999, or moved out of
  1..9999, INVALID_VALUE with the output unwritten; input and output may be the same tick.
  Source: AnyPS5 `5e58891` `Export.cpp:550-570`, `:227-235`; its tests
  `core/libs/tests/GuestRtc.cpp:769-770`, `:845-866`. What the console does with a local time
  that exists twice (the hour repeated when daylight time ends) is not in the sources: Ariel
  answers as the source's two steps do.
- `GetTime_t(time, seconds)` (NID `BtqmpTRXHgk`, named by hashing; title E's `eboot.bin`,
  2026-11-25): the date's whole seconds since 1970-01-01 00:00:00 as a 64-bit `time_t`, the
  microseconds dropped. Either pointer null INVALID_POINTER, then the date's checks (nothing
  written on a failure); a valid date before 1970 writes 0 and answers INVALID_YEAR. Source:
  AnyPS5 `5e58891` `Export.cpp:573-587` (`6c1efc7` `:503-513`, the same answers), its tests
  `GuestRtc.cpp:175-190` (1970 0, 2000 946684800, 2106-02-07 06:28:16 2^32, 1969-12-31 23:59:59
  INVALID_YEAR with 0 written); level 3, not measured on a console. Test (`test_rtc`, 72 checks in all):
  those values, a date against the day-by-day count, the before-1970, check and null answers.
  Control: the 2106 answer cut to 32 bits fails its check. Not run on the board.
- Not supplied yet: `FormatRFC2822LocalTime` (`AxHBk3eat04`, title D imports it; named in
  `nid_names.tsv` so its trap carries the name) and the rest of the library.
- `FormatRFC3339(text, utc, zoneMinutes)`: `YYYY-MM-DDThh:mm:ss.ff` (hundredths, truncated) then
  `Z` or `+hh:mm`; a null tick the current one; zone outside -1439..1439 or a shift past 64 bits
  INVALID_VALUE (SDK 0x03000000 and later, measured on PS4 10.71); a shifted year outside 1..9999
  INVALID_YEAR. The console stores the year in 16 bits first, so past year 65535 it wraps (the
  note); Ariel checks the full year (the same below year 65536).
- `ParseRFC3339(utc, text)`: `YYYY-MM-DD`, `T` or `t`, `hh:mm:ss`, an optional fraction (digits past
  the sixth add nothing), then `Z`, `z` or `+hh:mm` / `-hh:mm`, else BAD_PARSE (`0x80B50007`);
  the date's checks; the tick is the date less the offset. A leap second (second 60) answers 0
  and leaves the tick unwritten but still less the offset: measured on PS5 13.60 (the note,
  "Functional"), kept.
- Test (`system/test_rtc.c`, 60 checks): leap years, days of the week (1970-01-01 a Thursday,
  0001-01-01 a Monday), the check order, GetTick against a day-by-day count and SetTick back, the
  local clock under `TZ` UTC+3 and UTC, the text both ways with a zone, the fraction, the leap
  second, the errors; the two tick conversions at UTC+3, UTC and half an hour after the United
  States' spring change (2024-03-10 07:30 UTC), their refusals. Controls: the local clock at
  UTC+3 is not UTC - 3 h (the sign), a one-step conversion to UTC is 3600 s off after the
  change, and the old epoch control.
- Board `20261109-215729-system` (run-c): title C reads the local clock three times and two ticks,
  then stops at libScePlayGo `scePlayGoInitialize` (`eboot.bin+0xeb3c`, class B: a title fully
  installed). run-a, run-b 45 s exit 0, run-h unchanged.

## sceRtcGetCurrentNetworkTick (title F, 2026-12-02)

`int f(SceRtcTick *tick)`, NID `zO9UL3qIINQ` (checked by hashing the name, `tools/ps5scan`
`nid()`). Class B: the console's own answer when it has no network clock.

- **Facts.** AnyPS5 `1891347` (GPL: facts only, no code taken):
  - `docs/dev/debt/libSceRtc.md:16-17`, read from firmware 13.60's `libSceRtc.sprx`: the network
    getters read kernel clocks (raw 0x13; ad 0x12 and debug 0x11 falling back to the network
    clock 0x10); errno 5, a clock the kernel does not support, becomes `0x80B50001`. That the plain
    getter reads clock 0x10 is inferred from "network clock 0x10"; the note does not say it of this
    function in so many words.
  - `docs/dev/debt/changes/e-docs-rtc-network-ticks-measured.md:3`, `:5`: `0x80B50001` is what a PS5
    on firmware 11.60 answered for `sceRtcGetCurrentNetworkTick` and for the ad and debug getters.
    Each was called 5 times and only the last code logged, from a payload that had set up no
    network; the note warns that a title's process might get something else. The network tick stayed
    constant and, judged against the current tick, is 0. A null pointer returned `0x80B50002`
    (stated for the raw, ad and debug getters). The successful path was not measured.
  - AnyPS5's own `Export.cpp:526-531` answers `0x80B50002` for a null pointer and otherwise the
    host clock (its debt note says the unsupported result is not modelled). `0x80B50001` has no
    name in any source: `Export.cpp:22-31` names `0x80B50002` onward only. Ariel calls it
    `RTC_ERROR_NETWORK_CLOCK_UNAVAILABLE`, its observed meaning; the name is Ariel's.
- **How the PS5 solves it / what Ariel lacks.** The console's clock 0x10 is set by its network
  time synchronisation (`sceRtcSetCurrentNetworkTick` sets it, the note `:18`); what sets it on a
  retail console is not in the sources. Ariel has no network time service and PSN is offline
  (`docs/PS5-ALIGNMENT.md`, "PSN is offline"), so it has no network clock, the measured state.
- **Ariel's answer** (`system/libs/rtc.c`): a null pointer `0x80B50002` (checked first), else
  `0x80B50001` with nothing written. Whether the console writes the tick on that error is not
  known: the measured "constant, 0" may be the probe's own zeroed buffer.
- **Title F** (`private/games/titleF-app/eboot.bin`, read statically): one caller,
  `eboot.bin` virtual address 0x704a085 (file offset 0x709e2f5), in a function reached only through a function-pointer table
  (`0xba2b230`, a relocation), with no direct callers. On 0 it stores the tick times 10 (100 ns
  units) in its output. On any non-zero answer it falls back: `sceRtcGetCurrentTick`,
  `sceRtcConvertUtcToLocalTime`, `sceRtcConvertLocalTimeToUtc` (all three supplied), and stores
  that current UTC time (times 10, two bits masked) instead. It returns whether the answer was 0
  (`sete`). The error is not fatal to the title: it gets the wall clock either way, and the
  buffer is only read on success, so writing or not writing it on the error makes no difference
  here.
- **Test** (`system/test_rtc.c`, 76 checks in all): null `0x80B50002`, `0x80B50001`, the output
  untouched. Control: a stand-in answering success with the current tick fails 2 of the 3
  checks. Not run on the board.
- **Open.** The answer in a title process (the measurement was a payload process); whether the
  console writes the output on `0x80B50001`; the null answer of this getter itself (measured for
  its three siblings). The other network getters and setters are not supplied.

## On the board

- `20261107-195359-system` (`run-a`): the title goes on, then stops at libkernel
  `sceKernelGetModuleInfoForUnwind` from `libc.prx+0x3715c` (a C++ exception being unwound).
