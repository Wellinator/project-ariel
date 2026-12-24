# libSceSystemService specification (Part III step 5, 2026-11-07)

Scope: the libSceSystemService functions title A imports (twenty, across its modules), as Ariel
supplies them (`system/libs/system_service.c`): the console's settings and state as a title sees
them. All twenty are implemented; `sceSystemServiceLoadExec` since lot 11 (2026-11-10, below).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 4 for the
`ParamGetInt` values one PS5 answered (notes :70, :74, :75); rank 6, AnyPS5 alone, for the rest: the
zeroed status, the safe-area ratio 1.0, the tone map, `GetNoticeScreenSkipFlag` false and the 0 of
the screens a title asks for (notes :49 and :54 are not marked as measured).

Sources, evidence level 3, read only: AnyPS5 commit `6c1efc7` (GPL-2.0-only, no code copied),
`core/libs/prx/libSceSystemService` (`Export.cpp`, `SystemService.hpp:16-43`), the records in
`core/libs/SceTypes.hpp:2186-2217`, and its notes `docs/dev/debt/libSceSystemService.md`, whose
line 74 has values taken on a PS5 (firmware 13.40, 2026-10-19 and 10-23) with a retail title
running.

Error codes (`SystemService.hpp:16-18`): PARAMETER `0x80a10003`, NO_EVENT `0x80a10004`.

## Ariel's console state

No system UI overlays the title, nothing runs in the background, no system event is pending, and
the output is SDR (`research/libSceVideoOut-spec.md`). The settings a person chooses are fixed until
the launcher's Settings carry them (`PRODUCT.md`): English (United States), month-day-year,
12-hour; the time zone and daylight saving are the board's. The system name is "Ariel" (AnyPS5
answers "PS5"; a title only shows it).

## The functions

| Function | Answer | Source |
|---|---|---|
| `GetHdrToneMapLuminance(l)` | full frame 100, peak 100, minimum 0 (nits: an SDR display); PARAMETER for null | `Export.cpp:405-415`, `ToneMapLuminance.hpp:6` |
| `GetStatus(s)` | 136 bytes zero: no event, no overlay, no background; PARAMETER for null | `Export.cpp:425-431`, `SceTypes.hpp:2186-2192` |
| `ReceiveEvent(ev)` | NO_EVENT; PARAMETER for null | `Export.cpp:585-590` |
| `GetDisplaySafeAreaInfo(i)` | ratio 1.0, the rest zero | `Export.cpp:392-399` |
| `ParamGetInt(id, v)` | 1 and 400 the language (1, English US); 2 the date format (0 YMD, 1 DMY, 2 MDY: 2); 3 the time format (0 12-hour: 0); 4 the time zone in minutes east of UTC without daylight saving; 5 daylight saving now (0 / 1); 100-111, 200-213, 300 the values one PS5 answered, meanings unknown; every other id and a null pointer PARAMETER without writing (measured: 0, 6, 7, 8-20, 401, 999, 1000-1008) | `Export.cpp:46-78, 550-568`; notes :70, :74, :75 |
| `ParamGetString(id, buf, n)` | id 6 (system name) into at least 65 bytes, else PARAMETER | `Export.cpp:570-579` |
| `GetNoticeScreenSkipFlag(v)` | false | `Export.cpp:417-423` |
| `InitializePlayerDialogParam(p)` | 64 bytes: size 64, user -1, the rest zero; null is thrown at there (unmeasured): the run stops | `Export.cpp:601-606`, `SceTypes.hpp:2204-2211` |
| `LaunchPlayerDialog(p)` | PARAMETER for null, else success with nothing shown | note :54 |
| `HideSplashScreen`, `PowerTick`, `DisableNoticeScreenSkipFlagAutoSet`, `SetNoticeScreenSkipFlag`, `DisableMusicPlayer`, `ReenableMusicPlayer`, `ShowControllerSettings`, `OpenChallengeActivity`, `OpenTournamentOccurrence`, `ReportAbnormalTermination` | success; nothing to show or change in Ariel yet (an abnormal termination is logged). `SetNoticeScreenSkipFlag` takes no argument (AnyPS5 `SystemService.hpp:164`) and is not kept: `GetNoticeScreenSkipFlag` stays false. The screens' 0 with nothing shown is a known deviation (`docs/PS5-ALIGNMENT.md`, 2026-11-13, C5) | `Export.cpp:388-390, 546-548, 581-599, 637-668`; notes :49, :54 |

## Lot 11: `sceSystemServiceLoadExec` (`JoBqSQt1yyA`, 2026-11-10)

`LoadExec(path, argv)` asks the console to end the title and start an executable in its place.
Read at each call site before deciding:

- Title H quits with `LoadExec("exit", NULL)` (`eboot.bin+0xbb9d3`, on its quit path);
  if the call returns, it prints the result and sleeps forever.
- Title A's engine function "ExitAndStartNewProject" (`eboot.bin+0x67f61a`) builds the path as
  `/app0/` + a name (or takes an absolute one), splits its arguments into a list of at most 63,
  logs them, calls, and logs "sceSystemServiceLoadExec returned %d".
- Title C passes the first entry of an argument list as the path and the whole list
  (`eboot.bin+0x18c48`), after converting wide strings to narrow ones.

AnyPS5 (`Export.cpp:374-386`, level 3): a null or empty path PARAMETER; `"exit"` ends the process
without the title's atexit handlers (its note `libSceSystemService.md:174`: the console's shell
closes the title); any other path under `/app0` is started in place of the title, and the list
holds only arguments (a RetroArch transcript on a PS5, level 4, shows a first entry becoming the
whole `argv`). What the console passes for a null list, its argument limits and error codes are
not known.

Ariel: PARAMETER for a null or empty path; `"exit"` writes `[exit] the title asked
LoadExec("exit"); the run ends` and ends the run with 0, with no atexit handler and no flush of
the title's streams; any other path **stops the run, named**, with the path and up to 8
arguments: starting another executable needs `ariel-run` to replace itself with a run of it,
which it cannot do yet (`TODO/part3-title-h-runs.md`). A and C reach their call sites only on a relaunch request.

Test (`system/test_system_service.c`, 39 checks): every answer above, the bytes written and no
more, the refused ids leave the value untouched; LoadExec in a child process: `"exit"` ends with
0 and its atexit handler (which would end with 9) does not run, another executable stops with the
trap code 7, with and without a list. Controls: a refused id expected to answer must be seen as
wrong; a child that calls `exit(0)` must be seen running the handler (9).

## On the board

- `20261107-184109-system`: title A reads the tone-map luminance (SDR), then sets up its graphics
  device: it creates the queue "Eop Event Queue GfxDeviceAgc" and asks for GPU end-of-pipe events,
  libSceAgcDriver `sceAgcDriverAddEqEvent` from `eboot.bin+0x11e57a7`.
