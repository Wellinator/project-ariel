# libScePad specification (Part III, 2026-11-07)

Scope: the 20 libScePad functions that the two reference titles import, as the title loader of
`sdk/PROPOSAL-title-loader.md` (option 5A, the NID table) will have to supply them, mapped onto the
SDK's input library (`sdk/include/ariel/pad.h`, `sdk/PROPOSAL-input.md`). Title A's executable
imports 18 of them, title B's executable 9; 7 are shared. No `.prx` of either title imports
libScePad (`ps5scan.imported()` over every `.bin` / `.prx` / `.sprx` in both titles' folders).
Title A stops at `scePadInit` today (run `20261107-154533-system`, `eboot.bin+0x16a82eb`).

Sources, both read only and both evidence level 3 per `docs/PS5-ALIGNMENT.md`: AnyPS5 commit
`6c1efc7` (GPL-2.0-only; read as a reference, no code copied) and Kyty commit `4733b7e`. Paths are
relative to each tree's root. AnyPS5's `docs/dev/debt/libScePad.md` records a few values its
authors measured on a PS5 or a PS4 Pro, or read from a firmware module's disassembly; this page
marks those "measured (AnyPS5 note)" or "firmware disassembly (AnyPS5 note)", still level 3 here.
Nothing in this page was run on a PS5 or on the board.

## Cross-cutting facts

- **Names.** 19 of the 20 NIDs were named in `system/libs/nid_names.tsv`. The 20th,
  `6ncge5+l5Qs` (title A), is **`scePadClose`**: the name hashes to that NID with
  `ps5scan.nid()` (AnyPS5 `NidCompute.cpp` `ComputeNid`); AnyPS5 implements it as
  `scePadClose_nid_postfix` (`core/libs/prx/libScePad/Export.cpp:137-150`).
- **Error codes.** libScePad returns its own codes, not libkernel's `0x8002xxxx` (AnyPS5
  `core/libs/prx/libScePad/include/Pad.hpp:7-10`, `Export.cpp:37-43`): INVALID_ARG `0x80920001`,
  INVALID_HANDLE `0x80920003`, ALREADY_OPENED `0x80920004`, NOT_INITIALIZED `0x80920005`,
  DEVICE_NOT_CONNECTED `0x80920007`, DEVICE_NO_HANDLE `0x80920008`, NOT_PERMITTED `0x80920101`;
  and from the user-id checks INVALID_USER_ID `0x809b0001`, INVALID_PORT_INDEX `0x809b0003`,
  UNKNOWN_USER `0x809b0081`. `Pad.hpp` writes the first two as negative decimals
  (-2137915391 = `0x80920001`, -2137915389 = `0x80920003`). Success is 0, except the reads,
  which return a count (`scePadRead`) and `scePadGetHandle` / `scePadOpen`, which return the
  handle. Kyty aborts (`EXIT_NOT_IMPLEMENTED`) where AnyPS5 returns a code, so for errors AnyPS5
  is the only source.
- **Handles.** An `int`. AnyPS5 gives the standard port of user slot *n* the handle `1 + n`
  (`PAD_HANDLE_BASE`, `Pad.hpp:17`; `Export.cpp:334-340`), its special-port handles from `0x20`, its
  remote-control port `0x10`. Kyty's `PadOpen` always returns 1 (`source/emulator/src/
  Controller.cpp:396-408`). The console's own values are not known ("fresh per open", AnyPS5 note
  `docs/dev/debt/libScePad.md:54`, not measured). Ariel, since 2026-12-22: one count from 1 for every
  port type, no value given twice in a run (`research/clean-room/pad.md` 3, P1), none of the above.
- **User ids and ports.** `scePadOpen(userId, type, index, param)` names a *user*, not a device.
  AnyPS5 maps the standard port of user `0x10000000 + n` to pad slot `n` (`Export.cpp:113-120`),
  `0x10000000` being its `sceUserServiceGetInitialUser` answer
  (`core/libs/prx/libSceUserService/UserService.hpp:22`); Kyty's initial user is 1
  (`src/Libs/LibUserService.cpp:49`) and its `PadOpen` aborts for any other user. The id therefore
  comes from libSceUserService, which Ariel does not supply yet (title A imports 14 of its
  functions). The pad library and the user service must agree on it: Ariel's initial user gets
  pad slot 0, the first gamepad the SDK finds (`ariel_pad_open(0)`).
- **Port types** (`Pad.hpp:12-14`): 0 standard, 2 special (one per logged-in user, never a device),
  16 remote control (system user `0xff` only). Types 3 and 4 are VR controllers. In AnyPS5's survey
  of ten titles (note, `libScePad.md:56`), 15 of the 21 `scePadOpen` calls ask for the standard
  port, 3 for the special one and 3 take the type from a variable; index and `param` are always 0.
  Titles here are checked at their call sites when reached; only type 0 maps to a device in Ariel.
- **The data record** (`ScePadData`, 120 bytes; AnyPS5 `core/libs/SceTypes.hpp:1178-1218`, Kyty
  `Controller.cpp:19-57`, identical): offset 0 `uint32 buttons`; 4..7 sticks `lx, ly, rx, ry`
  (`uint8`); 8, 9 `l2, r2` analog; 10..11 padding; 12..27 orientation quaternion `x, y, z, w`
  (`float`); 28..39 acceleration `x, y, z` (`float`, in g); 40..51 angular velocity `x, y, z`
  (`float`, rad/s); 52 `touch_num`; 53..59 reserved; 60..67 touch 0 (`uint16 x, y; uint8 id;`
  3 reserved); 68..75 touch 1; 76 `bool connected`; 80 `uint64 timestamp`; 88 extension unit
  (`uint32 id`, 1 reserved, `uint8 length`, 10 data bytes); 104 `uint8 connected_count`; 105..106
  reserved; 107 `uint8 device_unique_data_len`; 108..119 `device_unique_data[12]`. Offsets by
  natural alignment of the declared fields (x86-64 SysV), the same in both sources.
- **The timestamp** is `sceKernelGetProcessTime()` at the input change, in microseconds since the
  process started (AnyPS5 `core/libs/prx/libScePad/src/PadState.cpp:591`; Kyty
  `Controller.cpp:239, 261`). The SDK stamps states with the evdev event time on
  `CLOCK_MONOTONIC` in microseconds (`pad.h`); Ariel's `sceKernelGetProcessTime` is
  `CLOCK_MONOTONIC` minus the process start (`system/libs/kernel_time.c:179-182`), so the
  conversion is one subtraction of the same start time.
- **Rest values without motion.** AnyPS5 reports a pad with no motion sensor as orientation
  identity (`w = 1`), acceleration `(0, 1, 0)` g, angular velocity 0 (`PadState.cpp:206-234`;
  the "special" record, `Export.cpp:90-96`). The board's controller has no motion sensor and no
  touch pad (`docs/BOARD-FACTS/input-and-display.md`, "Input devices"), so Ariel always reports these rest values,
  `touch_num` 0, and no extension or unique data.
- **Initialisation.** AnyPS5 checks `scePadInit` only in some calls (`scePadSetVibrationMode`,
  `scePadGetTriggerEffectState` and the queries added later); for `scePadSetVibrationMode` the
  `0x80920005` answer before `scePadInit` is measured on a PS5, firmware 13.60 (note,
  `libScePad.md:63`). The rest of AnyPS5's checks do not test it. Ariel follows AnyPS5 call by
  call; where a call has no check in AnyPS5, Ariel has none either (open: the console may check).
- **The board's controller** (`docs/BOARD-FACTS/input-and-display.md`, "Input devices"): an Xbox-layout pad on
  `xpad`, evdev, buttons, two sticks, two analog triggers, a d-pad, Home, and force feedback
  `FF_RUMBLE`. No light bar, no adaptive triggers, no motion, no touch pad, no speaker. The SDK
  (`pad.h`) reads buttons, sticks, triggers, connection and its count; it has no output
  (vibration) yet.

## Summary

Classes as in `research/III-libkernel-spec.md`: **ariel** = served from Ariel's own state (here,
the SDK's pad library); **stub** = a fixed answer after the same argument checks, logged once;
**unknown** = behaviour not established.

| Function | NID | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| scePadInit | `hv1luiJrqQM` | A, B | ariel | Mark the library initialised; return 0 (also when called again) |
| scePadOpen | `xk0AcarP3V4` | A, B | ariel | Check type / user / index; `ariel_pad_open(0)` once; return a new handle (`clean-room/pad.md` 3) |
| scePadClose | `6ncge5+l5Qs` | A | ariel | Mark the port closed (the SDK pad stays open); INVALID_HANDLE if never opened |
| scePadGetHandle | `u1GRHp+oWoY` | B | ariel | The open handle if that user's port is open, else DEVICE_NO_HANDLE |
| scePadReadState | `YndgXqQVV7c` | B | ariel | `ariel_pad_read_state` widened to the 120-byte record |
| scePadRead | `q1cHNfGycLI` | A | ariel | `ariel_pad_read(num)` widened; returns the count (at least 1) |
| scePadGetControllerInformation | `gjP9-KQzoUk` | A | ariel | Dead zones and connection from `ariel_pad_get_info`; no touch pad |
| scePadSetMotionSensorState | `clVvL4ZDntw` | A | stub | Handle check; no sensor, so no effect |
| scePadSetTiltCorrectionState | `vDLMoJLde8I` | A | stub | Handle check; no effect |
| scePadSetAngularVelocityDeadbandState | `r44mAxdSG+U` | A | stub | Handle check; no effect |
| scePadSetAngularVelocityBiasCorrectionState | `KLmYx9ij2h0` | C (lot 11) | stub | Handle check; no effect |
| scePadResetOrientation | `rIZnR6eSpvk` | A | stub | Handle check; orientation is always identity |
| scePadSetLightBar | `RR4novUEENY` | A, B | stub | Handle and null checks; no light bar |
| scePadResetLightBar | `DscD1i9HX1w` | A, B | stub | Handle check; no light bar |
| scePadSetVibration | `yFVnOdGxvZY` | A, B | stub | Handle and null checks; keep the two motor values (FF_RUMBLE later) |
| scePadSetVibrationMode | `W2G-yoyMF5U` | A, B | stub | Init, mode, handle checks in the measured order; store the mode |
| scePadSetTriggerEffect | `2JgFB2n9oUM` | A, B | stub | Handle, null, mask and mode checks; no adaptive triggers |
| scePadGetTriggerEffectState | `znaWI0gpuo8` | A | stub | Init, handle, null checks; both states 0 |
| scePadIsRemoteController | `fCWdlnmB1Ks` | A | stub | Handle and null checks; `*remote = false` |
| scePadDeviceClassGetExtendedInformation | `AcslpN1jHR8` | A | stub | Handle and null checks; zeroed record, class 0 (standard) |
| scePadDeviceClassParseData | `IHPqcbc0zCA` | A | stub | Handle and null checks; zeroed record, class 0, `dataValid = data->connected` |

Totals: 7 ariel, 13 stub, 0 unknown. Every stub keeps the argument checks AnyPS5 makes, so a
title that tests a return code sees the same answer.

## Functions

### scePadInit

- Signature: `int scePadInit(void)`.
- PS5 (as modelled): initialises the library's state; AnyPS5 allows a second call
  (`Export.cpp:308-312`, `PadState.cpp:163-183`: the slots are reset only the first time). Kyty
  returns OK (`Controller.cpp:389-394`).
- Errors: none modelled.
- Ariel: set the initialised flag (atomic); 0. No device is opened here: the SDK opens the
  gamepad at `scePadOpen`.
- Sources: AnyPS5 `Export.cpp:308-312`; Kyty `Controller.cpp:389-394`.

### scePadOpen

- Signature: `int scePadOpen(int userId, int type, int index, const ScePadOpenParam* param)`;
  `param` is reserved (null in every call AnyPS5 counted).
- PS5 (as modelled): opens the user's port of `type` and returns a handle. The checks, in AnyPS5's
  order (`Export.cpp:314-341`): a type that is not 0, 2, 3, 4 or (16 with user `0xff`) ->
  INVALID_ARG; user -1 -> INVALID_USER_ID; types 3, 4 -> INVALID_ARG (VR not modelled); index
  not 0 -> INVALID_PORT_INDEX; type 2 -> a per-user special handle (ALREADY_OPENED if that user
  has one); type 16 -> the remote handle; type 0 -> slot `userId - 0x10000000`, INVALID_ARG if
  out of 0..3. The early type checks, the user -1 and index-1 answers are measured on a PS5 (note,
  `libScePad.md:56-57`, firmware 13.40 / 13.60 payloads). Opening the same standard port again
  returns the same handle in AnyPS5; a PS4 Pro measured ALREADY_OPENED for a second open (note,
  `libScePad.md:54`), which AnyPS5 applies only to special ports.
- Errors: as above.
- Ariel: the same checks, the same order. Type 0, the initial user: the first time, open the SDK
  pad (`ariel_pad_open(0)`; it succeeds with no controller connected) and keep it for the
  process. Each open returns a new handle, never one given before. Type 2 (special) reads the
  rest record with `connected` false; type 16 (the remote, user `0xff`) one zeroed record. A
  second open of any open port: ALREADY_OPENED (the measured PS4 Pro answer; AnyPS5 returns the
  standard handle again). Another user: `0x809b0081`. The rules since 2026-12-22, in order:
  `research/clean-room/pad.md` 4.2.
- Sources: AnyPS5 `Export.cpp:113-126, 314-341`; Kyty `Controller.cpp:396-408`.
- Open: whether the PS5 returns ALREADY_OPENED for a second standard open (only the PS4 Pro
  measurement); whether `scePadOpen` before `scePadInit` returns NOT_INITIALIZED (no source
  checks it). The title's own call sites decide what matters: check them when it gets there.

### scePadClose

- Signature: `int scePadClose(int handle)`.
- PS5 (as modelled): closes the port; the handle stays "known" in AnyPS5 (`g_everOpened`), so
  later setters still accept it while reads of a closed port still work (`Export.cpp:65-84,
  137-150`).
- Errors: INVALID_HANDLE for a handle never opened.
- Ariel: mark the port closed; keep the SDK pad open (reopening is then cheap and the device
  scan is not repeated). The remote and special handles close as AnyPS5 does.
- Sources: AnyPS5 `Export.cpp:137-150`. Kyty: not implemented.

### scePadGetHandle

- Signature: `int scePadGetHandle(int userId, int type, int index)`.
- PS5 (as modelled): the handle of an already-open port, DEVICE_NO_HANDLE if it is not open or
  the arguments name no port (`Export.cpp:207-214`). Measured on a PS4 Pro (note,
  `libScePad.md:54`).
- Ariel: as modelled.
- Sources: AnyPS5 `Export.cpp:113-126, 207-214`.

### scePadReadState

- Signature: `int scePadReadState(int handle, ScePadData* data)`.
- PS5 (as modelled): the latest state of the port. Both sources fill the 120-byte record from
  the current state (AnyPS5 `Export.cpp:373-380`, `PadState.cpp:330-349`; Kyty
  `Controller.cpp:448-493`). Kyty returns OK; AnyPS5 returns 0.
- Errors: INVALID_HANDLE (unknown handle), INVALID_ARG (null `data`).
- Ariel: `ariel_pad_read_state()`, then widen: buttons, sticks, `l2` / `r2`, `connected`,
  `connected_count` copied; the timestamp converted to process time; the rest values above for
  motion, touch, extension and unique data; reserved bytes 0. AnyPS5 also ORs in buttons pressed
  and released since the previous read ("latch", `PadState.cpp:21-22, 340-345`): an emulator
  choice with no cited source, not done here (the SDK's `scePadRead` queue keeps such presses).
- Disconnected: the SDK reports its last state with `connected` false (sticks at rest 128).
  AnyPS5 under its "withdrawn port" mode zeroes the record (sticks 0, after shadPS4); what the
  console returns is not measured (note, `libScePad.md:53`). Ariel keeps the SDK's rest values.
- Sources: AnyPS5 `Export.cpp:373-380`, `PadState.cpp:191-291, 330-349`; Kyty
  `Controller.cpp:448-493`.

### scePadRead

- Signature: `int scePadRead(int handle, ScePadData* data, int num)`.
- PS5 (as modelled): up to `num` states not read yet, oldest first, returning the count; with
  none queued, the current state and 1 (AnyPS5 `PadState.cpp:351-377`, queue of 64,
  `PadState.cpp:36, 600`; Kyty `Controller.cpp:330-358, 495-549`, 64 states). Disconnected: one
  record, `connected` false (both).
- Errors: INVALID_HANDLE; INVALID_ARG for null `data` or `num <= 0` (AnyPS5).
- Ariel: `ariel_pad_read(pad, buf, min(num, 64))` (the SDK queue is the same 64-state model,
  `ARIEL_PAD_QUEUE_MAX`), each state widened as in `scePadReadState`; return the count.
- Sources: as above.

### scePadGetControllerInformation

- Signature: `int scePadGetControllerInformation(int handle, ScePadControllerInformation* info)`.
- Record: offset 0 `float touchPadInfo.pixelDensity`; 4 `uint16 resolution.x`; 6 `uint16
  resolution.y`; 8 `uint8 deadZoneLeft`; 9 `uint8 deadZoneRight`; 10 `uint8 connectionType`;
  11 `uint8 connectedCount`; 12 `bool connected`; 16 `int32 deviceClass`. AnyPS5 adds 8 reserved
  bytes (28 in all, `SceTypes.hpp:1091-1110`); Kyty, a PS4 emulator, ends at 20
  (`Controller.cpp:62-73`). Both agree on the first 20 bytes.
- PS5 (as modelled): a DualSense: touch pad 1920 x 1080 at 44.86 px/cm, dead zones 13 / 13,
  connection type 0 (local), class 0 (`Export.cpp:185-205`). 1920 x 1080, 44.86 and dead zones
  "13 to" are measured on a PS5, firmware 13.40, as reported to a retail title (note,
  `libScePad.md:98`).
- Errors: INVALID_HANDLE, INVALID_ARG (null `info`).
- Ariel: write all 28 bytes, the 8 reserved ones zeroed (settled 2026-11-07, below), with: `connected` and
  `connectedCount` from `ariel_pad_get_info()`, connection type 0, class 0, touch pad 0 x 0 at 0
  (the board's controller has none), and the dead zones the PS5 reports, 13 / 13 (since
  2026-12-04, `docs/DECISIONS.md`; level 3: the note above, whose wording, "13 to", is cut short,
  read as 13 for both sticks; not verified by Ariel on a PS5). Until then it gave the device's (the SDK measures 0 on the board,
  `docs/BOARD-FACTS/input-and-display.md`, and still reports 0); no PS5 title sees 0, and title E
  divides by it: its left stick goes through a per-axis dead zone, `(|v| >= dz ? (|v| - dz) * v / |v| :
  0) / (1 - dz)` with `v = raw / 128 - 1` (eboot.bin+0x9755560, the zone read at +0x9754c25, read
  statically), so a centred axis at dz 0 is 0 / 0, NaN; its right stick's radial zone returns 0 when
  the length is at most dz (+0x97555a0), so it worked (run nav8: R turned the view, L did nothing).
  The title applies the zone; 13 on a stick that rests at exactly 128 only widens the centre.
  Test: `system/test_pad` (info: dead zone, pc controller information), control `PAD_CONTROL_MUTATION 6`.
- Sources: AnyPS5 `SceTypes.hpp:1091-1110`, `Export.cpp:185-205`; Kyty `Controller.cpp:62-73,
  421-446`.
- Settled: the record is **28 bytes** on the PS5. Title A keeps two of them inside its own
  objects, each followed 0x1c bytes later by the `scePadDeviceClassGetExtendedInformation` record
  it reads next (run `20261107-162520-system`: info at `...d54`, extended information at
  `...d70` for handle 1; `...bb4` and `...bd0` for the special handle 0x20).
- Open: whether a title expects a nonzero touch pad resolution (it would divide by it):
  check title A's use.

### scePadSetMotionSensorState, scePadSetTiltCorrectionState, scePadSetAngularVelocityDeadbandState, scePadSetAngularVelocityBiasCorrectionState, scePadResetOrientation

- Signatures: `int scePadSetMotionSensorState(int handle, bool enable)`;
  `int scePadSetTiltCorrectionState(int handle, bool enable)`;
  `int scePadSetAngularVelocityDeadbandState(int handle, bool enable)`;
  `int scePadSetAngularVelocityBiasCorrectionState(int handle, bool enable)` (lot 11: AnyPS5
  infers it from the two before, note `libScePad.md:71`; title C passes its port handle and a
  bool and ignores the result, `eboot.bin+0x5136ac`; AnyPS5 throws on enable, bias correction
  not modelled);
  `int scePadResetOrientation(int handle)`.
- PS5 (as modelled): per-port motion settings: the sensor on or off, tilt correction, a
  deadband of 1 degree/s on each gyro axis (0.017453292 rad/s, from duaLib, a reimplementation
  of the PC `libScePad.dll`; not measured, note `libScePad.md:48`; `PadState.cpp:74`), and the
  orientation reset to identity (`Export.cpp:389-401, 417-429`).
- Errors: INVALID_HANDLE.
- Ariel: the handle check, then nothing: there is no sensor, the record always carries the rest
  motion values (no bias to correct). Logged once each. `test_pad`: bad handle, on and off.
- Sources: AnyPS5 `Export.cpp:389-401, 417-429`; Kyty `Controller.cpp:410-419`
  (`PadSetMotionSensorState`, OK).

### scePadSetLightBar, scePadResetLightBar

- Signatures: `int scePadSetLightBar(int handle, const ScePadLightBarParam* param)` (`uint8 r, g,
  b`, `SceTypes.hpp:1113`); `int scePadResetLightBar(int handle)`.
- PS5 (as modelled): sets or releases the port's light bar colour (`Export.cpp:382-387,
  409-415`).
- Errors: INVALID_HANDLE; INVALID_ARG for a null `param`.
- Ariel: the checks, then nothing (no light bar on the board's controller). The system could
  show the colour on screen later; not planned.
- Sources: AnyPS5 as above; Kyty `Controller.cpp:563-579` (OK).

### scePadSetVibration

- Signature: `int scePadSetVibration(int handle, const ScePadVibrationParam* param)`
  (`uint8 largeMotor, smallMotor`, `SceTypes.hpp:1112`).
- PS5 (as modelled): sets the two motors of the port until changed (`Export.cpp:452-458`).
- Errors: INVALID_HANDLE; INVALID_ARG for a null `param`.
- Ariel: the checks; keep the two values per port; no output yet. The board's controller
  supports evdev `FF_RUMBLE` (strong / weak magnitudes), a natural match for the two motors, but
  the SDK has no output side: adding it is an SDK API change and needs its own proposal.
- Sources: AnyPS5 `Export.cpp:452-458`; Kyty `Controller.cpp:551-561` (OK).

### scePadSetVibrationMode

- Signature: `int scePadSetVibrationMode(int handle, int mode)`.
- PS5: NOT_INITIALIZED before `scePadInit`; then a mode `<= 0` -> INVALID_ARG before the handle
  check; then INVALID_HANDLE for a bad handle (measured on a PS5, firmware 13.60, note
  `libScePad.md:63`). AnyPS5 accepts modes 1..5 (5 and 4 because titles pass them; meanings of 3
  and 5 unknown) and rejects above 5 (`Export.cpp:460-468`).
- Ariel: the same order; store the mode; no effect.
- Sources: AnyPS5 `Export.cpp:460-468`; note `libScePad.md:63`.

### scePadSetTriggerEffect

- Signature: `int scePadSetTriggerEffect(int handle, const ScePadTriggerEffectParam* param)`;
  AnyPS5 reads a mask byte at offset 0 and two 56-byte commands at offsets 8 and 64, each with a
  32-bit mode first (120 bytes in all; `Export.cpp:431-450`).
- PS5 (as modelled): INVALID_ARG for a mask above `0x3`, or for a mode past 6 in a command the mask
  names. A command whose bit is clear is never read, so it may hold garbage: titles that pass `0x2`
  alone do not initialise the left one (note, `libScePad.md:62`, not measured).
- Errors: INVALID_HANDLE, INVALID_ARG (null `param`, as above).
- Ariel: the same checks; no effect (no adaptive triggers).
- Sources: AnyPS5 `Export.cpp:431-450`.

### scePadGetTriggerEffectState

- Signature: `int scePadGetTriggerEffectState(int handle, ScePadTriggerEffectState* info)`
  (`int32 state[2]`, `SceTypes.hpp:1174-1176`).
- PS5 (as modelled): NOT_INITIALIZED before `scePadInit`, then INVALID_HANDLE, then INVALID_ARG
  for null; the per-trigger state the controller reported (`Export.cpp:240-250`).
- Ariel: the same checks; both states 0 (AnyPS5's answer for a pad with no effect running, and
  for a special handle).
- Sources: AnyPS5 `Export.cpp:240-250`.
- Open: the meaning of the state values beyond 0.

### scePadIsRemoteController

- Signature: `int scePadIsRemoteController(int handle, bool* remote)` (from a title's call
  site, note `libScePad.md:64`).
- PS5 (as modelled): whether the controller behind the handle is a Remote Play one; local here.
- Errors: INVALID_HANDLE; INVALID_ARG for null.
- Ariel: the checks; `*remote = false`; 0.
- Sources: AnyPS5 `Export.cpp:532-537`.

### scePadDeviceClassGetExtendedInformation

- Signature: `int scePadDeviceClassGetExtendedInformation(int handle,
  ScePadDeviceClassExtendedInformation* info)`; record: `int32 deviceClass`, 4 reserved, a
  12-byte union (steering wheel, guitar, drum), 20 bytes (`SceTypes.hpp:1152-1173`).
- PS5 (as modelled): the device class of the controller behind the handle; 0 = standard
  (`Pad.hpp:24`), a special handle -1.
- Errors: INVALID_HANDLE, INVALID_ARG.
- Ariel: zero the record; class 0.
- Sources: AnyPS5 `Export.cpp:167-173`.

### scePadDeviceClassParseData

- Signature: `int scePadDeviceClassParseData(int handle, const ScePadData* data,
  ScePadDeviceClassData* classData)`; record: `int32 deviceClass`, `bool dataValid`, 3 padding,
  a 16-byte union, 24 bytes (`SceTypes.hpp:1115-1150`).
- PS5 (as modelled): decodes a class-specific controller's extra data from a read record.
- Errors: INVALID_HANDLE, INVALID_ARG (either pointer null).
- Ariel: zero the record; class 0; `dataValid = data->connected` (AnyPS5).
- Sources: AnyPS5 `Export.cpp:175-183`.

## Mapping onto the SDK, and what it needs

- One SDK pad per process (`struct ariel_pad *`, slot 0), opened at the first standard
  `scePadOpen`; the libScePad layer keeps the handle table, the init flag and the per-port
  stored settings (vibration values and mode). No SDK API change is needed for the 20 functions:
  `ariel_pad_open / _read_state / _read / _get_info` cover them.
- The widening (`struct ariel_pad_data` -> the 120-byte record) is the shim the deviation in
  `docs/PS5-ALIGNMENT.md` ("The pad state has only the PS5 layout's first fields") names for
  Part III: it lives in `system/libs`, not in the SDK.
- Under ariel-run the title is not launched by the launcher, so the pad node's permissions are
  whatever the board's session grants (`docs/BOARD-FACTS/input-and-display.md`, the uaccess ACL); with no
  controller, every read returns `connected` false and the title goes on.
- Dependency: `sceUserServiceGetInitialUser` must return the id the pad library maps to slot 0.
  AnyPS5's value `0x10000000` is the one this page assumes; libSceUserService's own
  specification will fix it.

## `ariel-run --pad-control`: an Ariel development aid, not a console behaviour

`sdk/PROPOSAL-scripted-input.md` (approved 2026-12-02), steps 1 and 2 built (CPU only). No PS5 source in
the project describes scripted or remote-driven input; this is a test aid like `ARIEL_FRAME_DUMP`,
off by default (`docs/PS5-ALIGNMENT.md`). What the title reads stays the 120-byte record above.

- **The channel.** `ariel-run --until-trap --run-for SECONDS --pad-control` (refused without
  `--run-for`, so a forgotten run still ends) makes `/tmp/ariel-ctl-<pid>/` (mode 0700) and listens
  on `sock` in it (`AF_UNIX`, `SOCK_STREAM`), printed in the log and on the status terminal. One
  client at a time; a second connection gets `busy` and is closed. The client is the same binary:
  `ariel-run --send <sock> '<command>'` prints the reply line and exits 0 for `ok ...` /
  `not-read`, 1 for `error ...`, 2 for `busy`, 3 with no socket or no reply. The directory is
  removed on every end that prints the summary (and on the title's exit handler and the loader's
  early exits). Code: `system/libs/pad_control.c` (listener thread, parser, client),
  `system/libs/pad.c` (the injected state and the hook).
- **The commands** (one line, one reply line):

  | Command | What it does | Reply |
  |---|---|---|
  | `press <buttons> [ms]` | down at least `ms` (default 100, 1..10000) **and** until the title read a record with it down; then up until it read one with it up | `ok read record N t=<s>`: N is the record count `note()` keeps (the `[pad] press ... (record N)` line's), t its `CLOCK_MONOTONIC` time; `not-read` when no read came within 2 s (or `ms` if longer): the button goes up and the log says so |
  | `hold <buttons>` | down until `release` | `ok` |
  | `release [buttons]` | up; all buttons when none named | `ok` |
  | `stick L\|R <x> <y> [ms]` | 0..255, 128 rest (`pad.h`); for `ms`, else until the next `stick` | `ok` |
  | `frame` | the shown buffer written into the channel's directory (below, "The frame") | `ok <path> <w> <h> <tiled\|linear> <pitch> <pixel format> <bytes> <ms since the start> copy_ms=<ms>`; `error frame-<n> still pending (...)` while a request is pending; `error frame-<n> not written within 5000 ms (...)` when no flip was sampled in 5 s (the request stays pending) |
  | `status` | the run's state | `ok t=<run s> flips=<n> buffers=<n> opens=<n> lit=<n\|-> sig=<16 hex\|-> reads=<n> buttons=<hex> left=<x>,<y> right=<x>,<y> last=<file>`; `lit` is the non-black samples (of 4096) of the last sampled flip; `sig` the same samples' 64-bit FNV-1a over their colour bytes (alpha left out; step 3): a screen changing in one sampled pixel changes it, `-` before the first sample (once a second) |
  | `real` | injection off: the real controller's input reaches the title again from the next read; the channel stays open and the next input command (`press`, `hold`, `release`, `stick`) turns injection on again from rest | `ok real` |
  | `end` | the summary and exit 0, as `--run-for` | `ok end`, then the run ends |

  Buttons are `pad.h`'s names in lower case, joined by `+`: `l3 r3 options up right down left l2 r2 l1
  r1 triangle circle cross square touchpad`. Anything else gets `error <why>` and the run goes on;
  `home` (PS) too: it ends the run, never in a title's state; only the launcher's channel takes it
  (`shell/launcher/pad_ctl.h`, "Home"). A `press` of a button already down through `hold` is accepted:
  no new record is made for the down (the state does not change), the next read counts as the read, and
  the press's release takes the button up, which also ends the `hold`. `status`'s `last=` is the rest of
  the line, unquoted (a file name may hold spaces). The client reads the reply even when its send fails,
  so a `busy` written before the command arrived is still reported as `busy`.
- **The records.** While the channel is open the standard port's reads give the channel's state
  in place of the SDK pad's, before `ariel_pad_widen`: buttons and sticks from the commands, the
  triggers 0 or 255 for a pressed L2 / R2, `connected` true, `connected_count` 1 (also in
  `scePadGetControllerInformation`), `CLOCK_MONOTONIC` stamps. `scePadRead` gives each change since
  the previous read as one record (oldest first, at most 64 kept, the oldest dropped), and the
  latest state when none is queued, as the SDK queue does. `intercept()` still wins while the
  system UI is overlaid, and an intercepted read does not count as read. Each record `note()` sees also logs
  `[pad] sticks L <x>,<y> R <x>,<y> (record N) t=<s>` when one of the four stick values differs
  from the record read before (the first record always logs one; N and t as the press line's), at
  most 256 lines in a run (the last says the later changes are not logged; Ariel's bound, so a real
  controller's jitter cannot fill a long log): a `stick` command is seen read, or not, in the log. The SDK pad is still read
  and its records dropped: the real controller's input is ignored (one log line at the start),
  and its PS button still ends the run. After `real` the SDK pad's reads reach the title again until
  the next input command begins injection again (from rest) and logs another start line.
- **Safety.** With no command for 30 s (any command counts, `status` too: polling `status` keeps
  a held button held) the pad returns to rest (buttons up, sticks 128, still
  connected) and the log says so; a held button never outlives a lost ssh session. The values (30
  s, 2 s, 100 ms) are Ariel's own (the proposal, "To decide" 5, kept); 10 s is Ariel's bound on one
  command's `ms`.
- **The frame** (the proposal's section 3, step 2; source: `system/libs/videoout.c`, "ariel-run
  --pad-control's `frame`", and `pad_control.c` `frame_tick()`). `frame` asks the flip worker for
  its next sample of port 1: in that turn, after the flip is published and while the buffer is the
  one shown (the sampler's rule: the title does not render into it until it leaves the screen),
  the worker copies the buffer (the pointer, size and format `sample_target()` gives: tiled
  `SW_64KB_R_X` whole, padded to its 128 x 128 blocks, or linear pitch x height) through the
  title's CPU mapping into a staging copy in the process (kept for the next request). That copy is
  the worker's only extra work, timed with `CLOCK_MONOTONIC` (`copy_ms`). A writer thread writes
  `frame-<n>.bin` and `frame-<n>.txt` (its `frames.txt` line: the `ARIEL_FRAME_DUMP` format, so
  `tools/texc --detile` reads it), mode 0600, into the channel's 0700 directory, and logs `[videoout]
  pad-control frame-<n>: ... copied by the flip worker in <ms> ms; written`. No GPU work. The reply
  waits for the file (at most 5 s, Ariel's choice). One request at a time. The files go with the
  directory at the run's end. `tools/ariel.py frame <sock>` fetches and converts them (a 480x270
  PNG, box filter: `texc --scale`).
- **Test:** `system/test_pad.c`, a fake title loop on the real socket; controls
  `PAD_CONTROL_MUTATION` 1 (the hook disabled), 2 (no idle timeout), 3 ("until read" cut to time
  only), 4 (one cleanup pass), 5 (the `[pad] sticks` lines disabled: the test reads its own
  stdout for them), 10 (`home` taken), each failing its own checks in `make -C system check`. `frame` there against a stub of
  videoout.c's request (the reply, the bound, the pending refusal, the cleanup of the files);
  videoout.c's side in `system/test_videoout.c` (on the virtual clock, two fake tiled buffers: the
  file is the shown buffer byte for byte, its `.txt` line, the second request refused), with a
  control (the copy from the next slot's buffer) that must fail its byte checks; `texc --scale`
  in `tools/texc/detile_check.py` with a control that drops rows.
- **A headless run's system dialogs:** wrap the run in `shell/ariel-dialog-host --` (the launcher's
  page and answers; `research/libSceCommonDialog-spec.md`, "`ariel-dialog-host`").

## `ariel-run --pad-script FILE`: the channel's commands from a file

The proposal's derived mode (section 2, "A script"), built CPU only. Like `--pad-control`, a
development aid with no PS5 source; every value and rule below that is not the channel's is
Ariel's own choice: the relative counters, the kept frames, the stop on failure, no idle timeout.

- **The run.** `ariel-run --until-trap --run-for SECONDS --pad-script FILE`: refused without
  `--run-for`, and with `--pad-control` or `--send` (usage error, exit 1). No socket is opened.
- **The file.** One command per line, the channel's commands plus `wait`; blank lines and lines
  starting with `#` (after spaces) are skipped, a CR before the newline is dropped, a line is at
  most 254 characters (the channel's), the file at most 1 MiB. The whole file is read and every
  line parsed by the channel's own parser (`pad_control.c` `parse()`) before the title loads; a
  bad line prints `[error] --pad-script FILE:<line>: <why>` (the channel's error text) and exits 1.
- **The lines run in order** on the listener thread, through the same state machine as the
  channel: a line starts only after the last one's reply (a `press` waits for its read, `frame`
  for its file, `wait` for its signal). Each is logged `[pad-script] line <n>: <cmd> -> <reply>`
  (n the file's line number). The first log line is `[pad-script] FILE: <n> lines; frames kept in
  /tmp/ariel-script-<pid>/`. A `stick` with `ms` returns to rest on its own while later lines run.
- **`wait <signal> <value> <bound_s>`** (script only: the channel replies `error wait:
  --pad-script only`), `bound_s` 1..600, checked every 10 ms:

  | Signal | Met when | `now` |
  |---|---|---|
  | `flips` | port 1's flips grew by >= value since the wait started | the growth |
  | `opens` | the files the title opened grew by >= value | the growth |
  | `reads` | the pad records the title read (`note()`'s count) grew by >= value | the growth |
  | `lit` | the last sample's lit count (`status`'s `lit`) >= value (0 allowed); no sample yet: not met | the count, `-` with no sample |
  | `signature-change` | the last sample's signature changed value times since the wait started (a first sample after none is not counted) | the changes |

  Reply `ok wait <signal> met t=<s since the wait started> now=<n>` or `error wait <signal> not
  met within <bound> s (now=<n>)`. The counters are the ones `status` reads (`ariel_run.c`
  `control_counters`: three mutex reads a tick).
- **Failure.** Any reply that does not start with `ok` (`error ...`, `not-read`) stops the
  script: `[pad-script] line <n> failed: the script stops; the pad is back at rest`, the pad at
  rest (buttons up, sticks 128, connected), the run goes on until `--run-for`. After the last line:
  `[pad-script] done: <n> lines; the pad is back at rest`. `end` ends the run as in the channel.
- **No idle timeout**: the script owns the timing and `--run-for` bounds the run.
- **Frames** go to `/tmp/ariel-script-<pid>/` (mode 0700), which the run's cleanup keeps for the
  author; a directory already there (a recycled pid) refuses the start. `tools/ariel.py frames
  /tmp/ariel-script-<pid>/` fetches every `frame-<n>.bin` / `.txt` pair, reads each one's fields
  from its `.txt`, removes the board's directory once all are fetched, and makes each a PNG as
  `frame` does (`private/frames/nav/script-<pid>/` or `--run`).
- **Test:** `system/test_pad.c` `pad_script_tests` (stub ops and counters, a fake title loop):
  validation by line number, a script with press, stick with ms, `wait` of each signal, `frame`,
  `status`, `done`; a `wait` whose bound passes stops the script (the later line not run, the pad
  at rest); `wait` over the channel refused. Controls `PAD_CONTROL_MUTATION` 7 (every `wait` met at
  once: the `ps wait` checks fail) and 8 (a failed line does not stop: the `ps stop` checks fail);
  the `ariel-run` refusals in `make -C system check`; `ariel frames`' parsing in
  `tools/ariel_test.py` `test_frames`.
- **On the board.** run-20261204-script1 (title E headless 300 s, the title-e tree at the 2026-12-04 commit built and put on the board by drive-script.sh at 18:16-18:20, the deployed commit not printed in the log; the 24-line route script `private/work/titleE/route-world.pad` put as /tmp/route.pad): all 24 lines answered ok with no intervention, the four presses read once each (records 2800, 3117, 3393, 3672), `wait opens 7000` met 6.98 s after the last cross (the world loaded), the stick reads `L 128,0` (record 5439) and `L 0,128` (5762), `end -> ok end` at 113 s, exit 0, dmesg empty, the same refused / not-supported set as nav11 (the trophy2 statistics line only); six frames fetched by `ariel frames` (looked at for navigation only: the menu, the worlds list with the world focused, in the world, after the forward and the sideways stick).

## Open points (to settle at the call sites in title A)

1. ~~`ScePadControllerInformation` is 20 or 28 bytes~~: 28, settled at title A's call sites
   (`20261107-162520-system`); Ariel writes 28.
2. Whether a second standard `scePadOpen` returns ALREADY_OPENED on the PS5 (Ariel: yes, the
   PS4 Pro measurement) and whether `scePadOpen` checks `scePadInit`.
3. A disconnected pad's record: SDK rest values (Ariel) or zeroed (AnyPS5's withdrawn mode).
4. The touch pad resolution 0 x 0 in the controller information, if a title divides by it.
   Title F does (2026-12-05, read statically: 1.0f / resolution, +inf here) and uses the scale
   only on libSceSystemGesture's event positions, which never come with no touch pad: harmless
   for title F (`research/libSceSystemGesture-spec.md`).
