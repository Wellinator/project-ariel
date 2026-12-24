# libSceSystemGesture specification (Part III, title F, 2026-12-05)

Scope: the 9 libSceSystemGesture functions title F imports, as Ariel supplies them
(`system/libs/system_gesture.c`): `sceSystemGestureOpen` (`qpo-mEOwje0`), `Close`
(`j4yXIA2jJ68`), `InitializePrimitiveTouchRecognizer` (`3pcAvmwKCvM`),
`FinalizePrimitiveTouchRecognizer` (`3QYCmMlOlCY`), `UpdatePrimitiveTouchRecognizer`
(`GgFMb22sbbI`), `GetPrimitiveTouchEvents` (`L8YmemOeSNY`), `CreateTouchRecognizer`
(`FWF8zkhr854`), `UpdateTouchRecognizer` (`j4h82CQWENo`) and `GetTouchEvents` (`fLTseA7XiWY`);
each NID checked against its name by `system/check_nids.py`. The library turns the touch pad
reports a title reads from libScePad into primitive touches (begin, move, end) and into
gestures (taps, drags and the like). Class A (`docs/DECISIONS.md` 2026-12-03): a computation over
the pad data the title passes in. The library's other functions are not part of this step.

**Ariel's libScePad reports no touch pad**: `touch_num` is always 0 (`research/libScePad-spec.md`).
So on Ariel every update sees zero touches and every recognizer reports nothing; the gesture
logic itself is never reached, and it has no source (below).

## Sources

Evidence levels per `docs/PS5-ALIGNMENT.md`, "When the sources disagree".

- **The names**: the 9 names hash to the 9 NIDs (`system/check_nids.py`), so the mapping is
  certain.
- **AnyPS5** `1891347` (GPL-2.0: read, no code copied; values are facts):
  `core/libs/prx/libSceSystemGesture/Export.cpp`, `include/Api.hpp:7-30`,
  `core/libs/SceTypes.hpp:2229-2268`, `core/libs/tests/GuestSystemGesture.cpp`. A full model:
  the signatures, the struct sizes, the error codes and the order of the checks. It states no
  source for them: **rank 4**. Its `docs/dev/debt/libSceSystemGesture.md:14` reads firmware 11.00's
  `libSceSystemGesture.sprx` statically for `sceSystemGestureSetTouchAreaInformation` (not
  imported by title F) and finds a library-wide initialized flag, an **8-entry handle table**, and
  three codes: `0x80890001` (the structure is null), `0x80890003` (no primitive recognizer has been
  initialized) and `0x80890006` (the handle is in none of the 8 slots): **rank 3** for those facts (a
  firmware reading, for one function). The same note lists as unmeasured: the recognizers never
  fire in its model, the cancel state, thresholds and timing, and whether a buffer is written
  when the count is 0. The older snapshots 6c1efc7 and 5e58891 agree on every value used here.
- **shadPS4** `8317cf4` (and `4788f0b`, identical) `src/core/libraries/system_gesture/`: each
  export declared with no parameters, logs and returns 0, checking nothing: **rank 6**.
- **Title F's code** (`eboot.bin`, read statically 2026-12-05): the call sites, the arguments,
  the buffer strides and what it does with each result: **rank 5**, below.
- Kyty and prosper: nothing for this library.

## Title F's call sites (eboot.bin, read statically 2026-12-05)

All 30 call sites lie in one engine component (`+0x6c18d00`..`+0x6c1a220`).

1. Once, on the main thread: `sceSysmoduleLoadModule(0xce)`, then
   `InitializePrimitiveTouchRecognizer` with its first argument 0 (`+0x6c19d9e`, `xor edi, edi`;
   the run's trap `eboot.bin+0x6c19da5` is the call's return address). The result is ignored.
2. Per gesture object: `Open(0, NULL)`; a negative result is tolerated (gestures stay off).
   Then 8 `CreateTouchRecognizer(handle, &rec[k], type, NULL, param)` on 2888-byte buffers
   (stride 0xb48) with types 1, 1, 1, 2, 4, 8, 0x10, 0x20; two of the type-1 calls pass a stack
   block of at most 64 bytes with byte 0 = 2 and 3, the rest uninitialised. Results ignored; the
   buffers are not cleared by the title.
3. On each update of an object bound to a pad: `scePadReadState` into a 120-byte `ScePadData`;
   a 24-byte TouchPadData (`+0` pad handle, `+4` report count 1, `+8` the pad data pointer, the
   last 8 bytes uninitialised) to `UpdatePrimitiveTouchRecognizer`;
   `GetPrimitiveTouchEvents(handle, buf, 4, &n)` (80-byte events); then per recognizer
   `UpdateTouchRecognizer` and `GetTouchEvents(handle, &rec, buf, 16, &n)` (168-byte events).
   Each result is only tested for `< 0` (that step skipped) and each count is preset to 0.
4. `Close(handle)` when it is not negative, then `FinalizePrimitiveTouchRecognizer()` and the
   module's unload; results ignored.

When a pad connects, the title divides 1.0f by the touch pad resolution from
`scePadGetControllerInformation`; Ariel's 0 x 0 gives +inf, which only multiplies event
positions, so it is harmless while no event comes back (libScePad spec, open point 4).

## What Ariel answers

Codes: `0x80890001` invalid argument, `0x80890003` not initialized, `0x80890006` invalid
handle (rank 3 as values the firmware returns, rank 4 as used in these 9 functions),
`0x8089000A` no free handle (rank 4, AnyPS5 alone).

- **InitializePrimitiveTouchRecognizer(param)**: sets the library-wide flag, 0; a second call
  also 0 (rank 4). The title passes one argument, 0 (rank 5); AnyPS5 and shadPS4 declare none.
  A non-null parameter stops the run: no source gives its type.
- **FinalizePrimitiveTouchRecognizer()**: clears the flag, 0, even before Initialize; open
  handles stay open and work again after the next Initialize (rank 4).
- **Open(input_type, param)**: not initialized `0x80890003`; an input type other than 0 or a
  parameter `0x80890001`; the first free of **8** slots (rank 3), else `0x8089000A`. The handle is
  AnyPS5's form (rank 4, like its other values): `0x47000000` + a 16-bit generation counted per
  Open (0 skipped) shifted left by 8, + the slot. A closed handle stays invalid after its slot is
  reused. Positive, as title F tests it (the title only tests the sign).
- **Close(handle)**: not initialized, then a handle not open `0x80890006`; frees the slot.
- **CreateTouchRecognizer(handle, rec, type, rect, param)**: not initialized, the handle, a null
  recognizer `0x80890001` (rank 4). Ariel clears the 2888 bytes (AnyPS5's size, title F's stride:
  two independent sources) and keeps its own state in them; the console's contents have no
  source and the title never reads them. A type other than the six single bits title F creates
  (0x1..0x20) stops the run: AnyPS5 does not check the type (silence, rank 6) and no source names
  the types. The rectangle and the parameter are not kept: no source says what they do, and with
  no touch nothing is recognized.
- **UpdatePrimitiveTouchRecognizer(handle, input)**: not initialized; a null input or a null pad
  data pointer `0x80890001` (before the handle, rank 4); the handle; a report count outside 0..1
  `0x80890001` (rank 4). The pad handle in the input is not checked (rank 4). Report count 0 reads
  nothing; count 1 with `touch_num` 0 changes nothing, 0. **A touch reported stops the run**
  (unreachable on Ariel's pad): AnyPS5 models the primitive tracking (begin, active, end from
  the two touches and the timestamp), a rank-4 approximation by its own debt note, not adopted
  while no touch can arrive; the gesture recognizers have no source at all.
- **GetPrimitiveTouchEvents(handle, buf, capacity, count)**: not initialized; a null buffer,
  capacity 0 or a null count `0x80890001` (before the handle); the handle (count untouched on
  each error); else `*count = 0`, the buffer not written (rank 4; whether the console writes it
  is unmeasured, and the title does not read it with a count of 0).
- **UpdateTouchRecognizer(handle, rec)**: not initialized, the handle, a null recognizer
  `0x80890001`; else 0 (nothing to recognize with no touch).
- **GetTouchEvents(handle, rec, buf, capacity, count)**: not initialized, the handle, a null
  count `0x80890001` (rank 4); else `*count = 0`, the buffer not written. A null recognizer, a
  null buffer or capacity 0 stops the run: AnyPS5 does not check them (rank 6).

## Open points (no source; named stops where a path needs them)

1. Initialize's parameter: its type and what a non-null value means.
2. The struct layouts beyond the sizes and the fields title F reads; the 168-byte touch event's
   inner layout per gesture type.
3. `0x8089000A` and the order of the checks in the 9 functions (AnyPS5 alone).
4. The handle values a console returns (AnyPS5's form is used, rank 4).
5. Whether a console checks the pad handle in the input, or takes more than one report.
6. Whether the event buffers are written when the count is 0.
7. What Create writes into the recognizer and what it checks (types, parameter).
8. The gesture logic: tap counts, thresholds, timing, the meaning of the six type bits.

## Test (`system/test_system_gesture.c`, 189 checks, in `make -C system check`)

Every call before Initialize (`0x80890003`, counts untouched; Finalize 0); title F's sequence
(Initialize(NULL) twice, Open(0, NULL), the 8 recognizers with their types and parameter blocks,
each writing its 2888 bytes and no more, cleared past Ariel's 12-byte state, one with a
rectangle) and one tick of its update with no
touch (UpdatePrimitive 0, no primitive event, each recognizer updated with no event, no buffer
written, the TouchPadData's reserved bytes not read); Open's arguments, the 8 slots, the 9th
refused, a freed slot taken again; the handle's form, a reused slot's old handle refused and its
new one taken; Close of handles 0, -1, 9 and closed ones; Create's handle and
null recognizer; UpdatePrimitive's null input and null pad data each before the handle, report counts -1,
0 and 2, any pad handle; GetPrimitiveTouchEvents' null buffer, capacity 0 and null count each before the handle; UpdateTouch and
GetTouchEvents' checks and order; Finalize keeping handles open, calls after it refused, the tick
again after Initialize. The stops (in children): Initialize with a parameter; types 0, 3, 0x40,
-1 and 0x30 (0x20 taken); GetTouchEvents with no recognizer, buffer or capacity.
Control: one touch in title F's report count 1 stops the run (a touch in report 0 is not read).
Mutants (by hand, not in `make check`): Open without the initialized check, any input type taken,
9 slots, Close not freeing, a null recognizer taken, any type taken, the handle checked before
the input, 2 reports taken, a touch taken, the handle before GetPrimitive's arguments, the
primitive buffer written, GetTouchEvents' count not checked, Finalize closing the handles,
Create writing past 2888 bytes, UpdateTouch's null recognizer taken, report 0 read, a parameter
to Initialize taken, GetTouchEvents' null arguments taken: each fails 1 to 27 checks (one by a
crash). Review 1 added: the null pad data and GetPrimitive's capacity / count checked after the
handle, Create's clear removed, handles reused as slot + 1: each fails.
