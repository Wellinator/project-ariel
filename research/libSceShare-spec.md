# libSceShare specification (Part III, title C, 2026-11-11)

Scope: the 4 libSceShare functions title C imports, and title F's 4 more ("Title F's rows"), as Ariel supplies them
(`system/libs/share.c`): `sceShareInitialize`, `sceShareTerminate`, `sceShareFeaturePermit`,
`sceShareFeatureProhibit`. The library is the title's side of the console's capture and share
feature: screenshots, video clips and broadcasts the player starts with the Create button. The
capture itself is a system service; the title only sets the library up, says which share
features its content permits or prohibits at the moment (for example to keep a spoiler scene out
of screenshots), and tears it down. Class B of the coverage table (`docs/DECISIONS.md`,
2026-11-09).

Title A's `Share.prx` (16 imports of the library) is a game-engine plugin under its media
folder, not the console's module; its 12 other functions stay trapped until a title reaches
them.

## Sources

None of them was measured on a PS5 by this project. Evidence levels per `docs/PS5-ALIGNMENT.md`,
"When the sources disagree".

- **AnyPS5** `6c1efc7` `docs/dev/debt/libSceShare.md`: the arguments
  found in ten titles. `sceShareInitialize`: heap `0x20000` bytes and thread priority 700 in all
  nine calls; the affinity mask is `0x1FFF` in seven and computed in the other two. Permit and
  Prohibit: the flags are constants (`0xFFFFFFFF`, 4, 2, 1), or in three titles whatever their own
  caller gave. Level 4 for the arguments.
- **AnyPS5** `core/libs/prx/libSceShare/Export.cpp`: answers 0 to the four functions and keeps
  no state. Its own debt note lists them as **silent stubs** (they answer success, and no share or
  capture service is behind them), so this is not a reading of the console's module. Level 6 (one
  emulator) for the result 0. GPL-2.0: read, no code copied.
- **AnyPS5** `core/libs/prx/libSceSysmodule/ModuleTable.hpp:156`: system module id `0x10f` is
  `libSceShare`. Level 3, as the rest of Ariel's sysmodule table.
- **Kyty** `4733b7e`: no libSceShare. No second source.
- **Title C's eboot.bin**: the call sites, read statically (below).

What no source gives: the console's answer to a second Initialize, to any call before
Initialize, to other heap sizes or priorities, to flags 0, and the meaning of each flag bit.
Those paths stop the run with the call's name.

## Title C's calls

A small share wrapper object (vtable at `eboot.bin+0x8a2b348`, a flag byte at `+8`):

- constructor `eboot.bin+0x6882420` (called from four places in the engine start): loads system
  module `0x10f`; on an error it logs and returns with the flag 0. Then
  `sceShareInitialize(0x20000, 700, mask)`, the mask from a small engine function; an error is
  only logged (the flag stays 0), 0 sets the flag to 1.
- destructors `+0x68824b0` and `+0x6882530`: when the flag is 1, `sceShareTerminate` (an error
  is only logged), then `sceSysmoduleUnloadModule(0x10f)`, then the flag 0.
- two virtual methods `+0x68825c0` (Permit) and `+0x6882630` (Prohibit): flags 0 return at once
  without a call; with the flag 0 they log and do nothing; else the call, an error only logged.

So C goes on whatever the result; a failing Initialize only turns its share wrapper off. The
flags C passes are only known at run time (the methods are virtual).

## The functions

- **Initialize** `(heap size, thread priority, affinity mask)`: heap `0x20000` and priority 700
  (what every title seen passes) -> 0, the library is set up with nothing prohibited; any
  affinity is taken. On the console it also creates the library's heap and thread, which talk to
  the system's share service; Ariel creates neither (deviation below). A second Initialize, or
  another heap size or priority, stops the run.
- **Terminate** `()`: set up -> 0, the library is down again and the prohibited mask is cleared.
  Without Initialize it stops the run.
- **FeatureProhibit** `(flags)`: set up -> 0, the bits join the prohibited mask.
- **FeaturePermit** `(flags)`: set up -> 0, the bits leave the prohibited mask (a bit never
  prohibited stays permitted).
  Both: without Initialize, or flags 0, stop the run. The log prints the mask after each change.

`ariel_share_prohibited()` returns the mask: what a capture feature of Ariel's would honour.

## Title F's rows (2026-12-03)

Four more functions, title F's: `sceShareRegisterContentEventCallback` (`Sygnk9dr5WQ`, its second
board run's stop), `sceShareUnregisterContentEventCallback` (`KnsfHKmZqFA`),
`sceShareSetScreenshotOverlayImage` (`T64o-315wbg`) and `sceShareCaptureScreenshot`
(`ErH6tKS7fzE`); each NID checked against its name with the NID hash (`tools/ps5scan`).

### Sources

- **AnyPS5** `1891347` `docs/dev/debt/libSceShare.md` lists Register, Unregister and
  SetScreenshotOverlayImage among its **silent stubs** (answer 0, keep nothing) and
  CaptureScreenshot as answering NOT_SUPPORTED (`0x81960007`) with -1 written to the request id,
  "without capture". Both are that emulator's choices, not readings of the console's module:
  level 6. The prototypes it declares (callback and user data; callback; path, margin x, margin y,
  origin; param and request id pointer) agree with title F's call sites below. GPL-2.0: read, no
  code copied.
- No other source: Kyty `4733b7e` and shadPS4 `8317cf4` have no libSceShare.
- **Title F's eboot.bin** (read statically, 2026-12-03: its import stubs from DT_JMPREL with
  `tools/ps5scan`, the code with objdump). The four functions are methods of one share object
  (vtable at `eboot.bin+0xb9f51e0`).

### Title F's calls

- **Register**, one site `+0x65adfdf` in the object's init `+0x65adf30`, right after
  `sceShareInitialize(0x20000, 700, 0x1fff)`: the callback `+0x65ae110` and the object as user
  data; the result is ignored. The callback takes six integer arguments, the user data last: when
  its first argument equals the request id the object stored and the second is 2, it records the
  third as the capture's result (0 = success) and clears its "pending" flag. So the event the
  title handles is a screenshot's completion, reported by the console after a request.
- **Unregister**, two sites (`+0x65ae15a` in the object's teardown `+0x65ae140`, `+0x656789d` in a
  global teardown), both with the same callback, before `sceShareTerminate`; the result ignored.
- **SetScreenshotOverlayImage**, two sites in one method `+0x65ae4d0`: a first path
  `<root>/<name>/image<N>.png` and, only when the first answers non-zero, a second
  `<root>/package/<name>/image<N>.png` (the root a global filled at run time); margins and origin
  from a settings object. Non-zero on both: the method answers false, nothing is logged.
- **CaptureScreenshot**, one site `+0x65ae61b` in method `+0x65ae5d0`: an all-zero 32-byte
  parameter block on the stack and the object's request id field; the title marks the request
  pending first. Non-zero: the request is dropped (the method answers null), no error code is
  compared. Zero: the title waits for the callback's event 2 to learn the result.

### What Ariel does

- **Register** `(callback, user data)`: set up -> 0, the callback and its user data are kept
  (`ariel_share_event_callback()`), where a capture feature of Ariel's would report to. Nothing
  ever calls it: Ariel captures nothing. Without Initialize, a null callback, or a second callback
  while one is kept: stop (no source; whether the console keeps several is not known).
- **Unregister** `(callback)`: the kept callback -> 0, it is dropped. Without Initialize, or a
  callback that is not the kept one: stop.
- **SetScreenshotOverlayImage** `(path, margin x, margin y, origin)`: set up and the image opens
  read only through the title's mounts (`ariel_file_open_ro`, kernel_file.c) -> 0, the path and
  placement are kept (`ariel_share_overlay()`), a later call replaces them. Without Initialize, no
  path, an empty path, a path over 1023 bytes, or an image that does not open: stop. The console's
  answer for a missing image is not known; title F then tries its second path, so guessing an
  error code would choose which image a capture shows.
- **CaptureScreenshot** `(param, request id)`: **stop**, named. On the console the request is
  carried out and its result reported to the callback (event 2); Ariel has no capture feature, and
  answering an error code would mean taking AnyPS5's own choice (level 6) as the console's answer.
  Title F calls it only from its method `+0x65ae5d0` (vtable slot `+0x70`); when the title calls
  that method was not read. If a run reaches it, the author decides between a real capture (the display buffer to a file) and an error
  answer, with that run's evidence.
- **Open after the review (2026-12-03):**
  - the first path's folder (`screen_shot_overlay_images`) is not in title F's installed files
    (searched case-insensitively on the board, `/user/app/<id>`, 6 levels: none), so if the
    overlay method runs, Ariel stops where the console answers an error and the title's method
    answers false. Title F's init sets the byte the method checks first (`this+0x14`) to 1, and
    with it set the method returns at once. Read on 2026-12-03 (libSceGameLiveStreaming's step):
    no method of the object, nor its destructors, writes that byte back, so in title F the
    overlay method never calls SetScreenshotOverlayImage;
  - if both teardowns run (the object's `+0x65ae140` and the global `+0x6567880`), the second
    Unregister and Terminate would stop (no callback kept, not set up); whether one excludes the
    other was not read.
- **Terminate** now also stops when a callback is still kept (title F unregisters first; the
  console's answer otherwise is not known), and drops the overlay.

## Deviation from the console

Ariel has no capture or share feature: nothing is ever captured, so the permitted / prohibited
state has no visible effect yet, and no heap or thread of the library exists. The content event
callback is kept but never called, the overlay image kept but never drawn, and a screenshot
request stops the run. Recorded in
`docs/PS5-ALIGNMENT.md`.

## Test

`system/test_share.c` (`make -C system check`): the stops (8 paths, each in a child), title C's
whole life (Initialize, Prohibit, Permit, Terminate), the mask after each Permit / Prohibit, that
Terminate clears it and a new Initialize starts empty. Controls: a child that reaches no stop is
told apart from one that stops, and a Permit that set bits instead of clearing them would be
seen by the mask check. Title F's rows (2026-12-03): the 13 new stops, title F's whole life
(Initialize, Register, overlay, Unregister, Terminate), the callback, user data, overlay path and
placement kept and dropped; 67 checks. Controls: the overlay with an image that exists does not
stop while a missing one does, and an Unregister that kept the callback would be seen; mutants
(the open check removed, the second-callback check removed, Unregister keeping the callback)
each fail the test.
