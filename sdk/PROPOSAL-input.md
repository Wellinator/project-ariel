# Proposal: gamepad input in the PS5's pad model, on `evdev` (2026-11-05)

Status: **approved 2026-11-05** ("prossiga": the recommended options 1A, 2A, the `xpad` table of
point 3, point 4 as written, 5A with the dead zone measured in step 2, 6A). The author added that
the controller carries Nintendo Switch labels and that the Xbox positions are what counts: the
table is by position, so the labels play no part. It is the first API of the MVP slice of Phase 7
(`docs/ROADMAP.md`, section 2a).

**Step 1 done 2026-11-05** (`shell/README.md`): `sdk/include/ariel/pad.h`, `sdk/src/pad.c`;
`pad_test` 0 failures, 6/6 controls seen (the Y conversion corrected after the first board run). The launcher's view of Home is
`ariel_pad_system_buttons()`, the system side of point 2.

**Step 2 done 2026-11-05** (`tests/plans/shell-pad.tests`, 3/3: `20261105-204239`, `-204500`,
`-205056-phase7-pad`): every bit, Home, the stick ends, two reconnection cycles, the dead zone
measured as 0 (20 + 23 releases, all at 128). **The proposal is done.**

## What is needed

The launcher and every title read the gamepad. On the PS5 a title does not see a device. It
opens a pad for a user and reads a snapshot of that pad's state, in one fixed layout, whatever
controller is connected. Ariel needs the same call shape on Linux's `evdev`, with the board's
controller (`docs/BOARD-FACTS/input-and-display.md`, "Input devices") as the first device.

## Facts from the sources

| Fact | Level, source |
|---|---|
| The pad library's calls: `scePadInit()`; `scePadOpen(user_id, type, index, param)` returns a handle; `scePadReadState(handle, data)` fills the latest state; `scePadRead(handle, data, num)` returns up to `num` (1..64) queued states that were not read yet, oldest first, and the latest state when nothing is queued; `scePadGetControllerInformation(handle, info)`; `scePadSetVibration(handle, {large_motor, small_motor})`; `scePadSetLightBar` / `scePadResetLightBar`; `scePadSetMotionSensorState` | 3, Kyty `4733b7e`, `source/emulator/src/Libs/LibPad.cpp` (the entry points and their NIDs), `source/emulator/src/Controller.cpp`. Kyty runs PS4 and PS5 titles; which titles import which call was not checked |
| The state (`PadData`): `uint32 buttons`, then four `uint8` stick values (left x, y, right x, y), two `uint8` analog triggers (L2, R2), then orientation, acceleration, angular velocity, touch data, `bool connected`, `uint64 timestamp`, extension unit data, `uint8 connected_count`, device-unique data. Sticks are 0..255 with the center at 128 (Kyty's state at rest); up is 0 on Y (Kyty passes SDL's Y, negative up, scaled to 0..255) | 3, Kyty `Controller.cpp` `struct PadData`, `ControllerState`, `controller_get_axis()` |
| Button bits: L3 0x2, R3 0x4, OPTIONS 0x8, UP 0x10, RIGHT 0x20, DOWN 0x40, LEFT 0x80, L2 0x100, R2 0x200, L1 0x400, R1 0x800, TRIANGLE 0x1000, CIRCLE 0x2000, CROSS 0x4000, SQUARE 0x8000, TOUCH_PAD 0x100000. There is no bit for the PS button: the system keeps it | 3, Kyty `include/Emulator/Controller.h`; the PS button has no `PAD_BUTTON_*` and Kyty drops `SDL_CONTROLLER_BUTTON_GUIDE` (`Graphics/Window.cpp`) |
| The L2 / R2 bits follow the analog triggers (set when the value is above 0) | 3, Kyty `GameController::Axis()` |
| The library does not apply a dead zone. It reports one per stick in the controller information (`stick_dead_zone_left` / `_right`, on the 0..255 scale) and the title applies it. Kyty reports 8000 / 32768 of the half range | 3, Kyty `PadGetControllerInformation()` |
| `connected_count` goes up each time a controller (re)connects. On a reconnect the queue empties and the state resets to rest | 3, Kyty `GameController::CheckActive()` |
| `evdev`: a stream of `struct input_event` (`EV_KEY`, `EV_ABS`, `EV_SYN`). `SYN_DROPPED` means the queue overflowed and the reader must read the current state again with `EVIOCGKEY` / `EVIOCGABS`. `EVIOCSCLOCKID` chooses the clock of the event times. `EVIOCGRAB` makes the reader the only one. `EVIOCSFF` with `FF_RUMBLE` (strong / weak magnitude) gives vibration | 1, kernel `include/uapi/linux/input.h`, `input-event-codes.h` (kernel-headers 7.2.4 in `ariel-dev`); `Documentation/input/event-codes.rst` (`SYN_DROPPED`) |
| The board's controller under `xpad`: the codes, the ranges, X arriving as `BTN_NORTH` and Y as `BTN_WEST`, Home as `BTN_MODE`, the uaccess ACL, Steam reading the same node without a grab and adding a virtual pad `28de:11ff` | 1, `docs/BOARD-FACTS/input-and-display.md`, "Input devices" (2026-11-05) |

## Ariel call to the PS5 counterpart (level 3 names)

| Ariel (`sdk/include/ariel/pad.h`, new) | Counterpart |
|---|---|
| `ariel_pad_open(index)` -> handle, `ariel_pad_close()` | `scePadOpen(user, type, index, param)` (no users on Ariel yet: index 0 is the first pad) |
| `ariel_pad_read_state(pad, struct ariel_pad_data *)` | `scePadReadState()` |
| `ariel_pad_read(pad, data, num)` | `scePadRead()` |
| `ariel_pad_get_info(pad, struct ariel_pad_info *)` | `scePadGetControllerInformation()` (dead zones, connected, count) |
| `ARIEL_PAD_BUTTON_*` | `SCE_PAD_BUTTON_*`, the same bit values |

## Options

### 1. The shape of the API

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The PS5's: open a pad, read a state snapshot (`read_state`) or the queued states (`read`). `struct ariel_pad_data` holds the PS5 layout's first fields with the same types and order (buttons, sticks, triggers, `connected`, `timestamp`, `connected_count`); no motion, touch or extension data, since the board's controller has none | A converted title's pad calls map one to one, and the button bits are the same numbers. The title never sees `evdev`, the driver or the Xbox layout | Ariel translates `evdev` itself: a mapping table per driver (point 3) |
| B | Hand `evdev` events to the title (a thin `struct input_event` reader) | Less code | Every title decodes Linux codes and xpad's quirks; a PS5 title would need a translation layer: the abstraction the design criterion refuses |
| C | SDL2 or libinput | Many controllers mapped | A large dependency on the title's side, a different model, and not the PS5's; refused like B |

### 2. Who reads the device

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended for the MVP) | The library in each process opens the `evdev` node itself, with no grab, and drains it at each `read` / `read_state` call (non-blocking, no thread). The launcher keeps its own handle while a title runs and watches only Home (`BTN_MODE`): the system button, never given to the title | Small, no IPC; Home stays the system's, as the PS button. The API does not change if B comes later | Two processes read the same node. While Steam's session is running it reads it too (the launcher's case is after the session is stopped) |
| B | A system service owns the device and publishes the state in shared memory; titles map it read-only | The PS5's structure: the system owns the devices and the title gets a state | A daemon and a protocol before there is anything to share it with; better on the Phase 6 image |

### 3. The mapping from the board's controller to the PS5 bits

By position (A / B / X / Y are the Xbox positions; the board's controller prints Nintendo
labels on the same buttons), as Kyty maps an Xbox layout through SDL (level 3, `Graphics/Window.cpp`), keyed by
`evdev` code for the `xpad` driver:

| `evdev` (xpad) | Button | PS5 bit |
|---|---|---|
| `BTN_SOUTH` 0x130 | A (bottom) | CROSS |
| `BTN_EAST` 0x131 | B (right) | CIRCLE |
| `BTN_NORTH` 0x133 (= `BTN_X`) | X (left) | SQUARE |
| `BTN_WEST` 0x134 (= `BTN_Y`) | Y (top) | TRIANGLE |
| `BTN_TL` / `BTN_TR` | LB / RB | L1 / R1 |
| `ABS_Z` / `ABS_RZ` 0..255 | LT / RT | L2 / R2 analog, as is; the L2 / R2 bit above a threshold (point 5) |
| `BTN_SELECT` | View | TOUCH_PAD (Kyty's choice; the PS5 has no other bit for it) |
| `BTN_START` | Menu | OPTIONS |
| `BTN_THUMBL` / `BTN_THUMBR` | L3 / R3 | L3 / R3 |
| `ABS_HAT0X` / `ABS_HAT0Y` -1..1 | D-pad | LEFT / RIGHT / UP / DOWN (up is -1) |
| `ABS_X`, `ABS_Y`, `ABS_RX`, `ABS_RY` -32768..32767 | sticks | `(v + 32768) >> 8`: -32768 -> 0, 0 -> 128, 32767 -> 255, up -> 0, as the PS5 layout |
| `BTN_MODE` | Home | none: the system button (point 2) |

A device is taken when it has `EV_KEY` with `BTN_SOUTH` and `EV_ABS` with `ABS_X`, and its sysfs
path is not under `/devices/virtual` (this leaves out Steam's virtual pad). Its driver must be
one with a table; for now only `xpad`. Any other device is refused with a message, not guessed.
A Bluetooth HID controller that the kernel exposes as a HID device over `uhid`
(`/devices/virtual/misc/uhid/...`, e.g. the DualSense `playstation` driver) is the exception: it
is accepted when its driver has a known table (`sdk/src/pad.c` `ariel_pad_classify`).

**Correction from the board (2026-11-05, run `20261105-203909-phase7-pad`):** xpad reports Y as
the bitwise NOT of the controller's value (rest -1, `xpad.c` `xpad360_process_packet()`), so the
Y axes are converted as `stick(v + 1)`: -1 -> 128, -32768 -> 0, 32767 -> 255. X as above.

The stick conversion differs from Kyty's `255 * (v - min) / (max - min)`, which puts rest at
127: shifting puts rest at the PS5's 128 and is exact for this driver's range.

### 4. Timestamps, overflow, reconnection

- `timestamp`: the `evdev` event time on `CLOCK_MONOTONIC` (`EVIOCSCLOCKID`), in microseconds.
  Kyty uses the process time; the PS5's clock base is not known (level 3 only), so the field's
  unit is microseconds and its base is stated in `pad.h`.
- The queue for `ariel_pad_read`: 64 states (Kyty's maximum `num`), one state per `SYN_REPORT`.
  When it is full the oldest state is dropped. On `SYN_DROPPED` the library reads the whole state
  again with `EVIOCGKEY` / `EVIOCGABS`, as the kernel documentation requires.
- Disconnection (`ENODEV` on read): `connected` false, state at rest. The library looks for the
  device again at most once a second. A reconnection adds 1 to `connected_count`, as in Kyty.

### 5. The trigger threshold and the dead zone

- The L2 / R2 bit: Kyty sets it above 0. The board's triggers rest at 0 (no event in 6 s), so
  **above 0** as Kyty (A); or a fixed threshold, for example 30 of 255, against wear (B).
- The dead zone is reported, not applied (the PS5's model). Its value is still to be measured on
  the board: after a stick is released, the value it settles on is the offset to cover. Step 2
  measures it (20 releases per stick) and the value goes into `ariel_pad_info`, with its
  derivation in `docs/BOARD-FACTS/input-and-display.md`.

### 6. Vibration

`scePadSetVibration(large, small)` maps onto `FF_RUMBLE` (strong, weak magnitude) through
`EVIOCSFF`, and the board's pad has `FF_RUMBLE`. **Later** (A): the launcher does not need it.
Or now (B): one call, one board check.

## Steps and checks

1. **CPU** (`make -C sdk`, a new `shell/pad_test` in `ariel-dev`): the translator is a function
   from a list of `struct input_event` to states, so it is tested without a device. The input is
   the press sequence recorded on the board on 2026-11-05 (the codes and values written into the
   test). Expected: each state's bits and values from the table above. Controls, each seen
   failing: X and Y swapped (the compass-name trap), the stick's rest at 127, a dropped
   `SYN_REPORT` merging two states, a `SYN_DROPPED` without the reread, a state from the virtual
   pad.
2. **The board, no screen, no sudo** (`gfx-ok`; the author presses, as in the survey):
   `pad_dump` prints one line per state. Plan: the same press order as the survey, every bit
   seen set and cleared once, the sticks' extremes 0 and 255, rest 128 when untouched, and the
   unplug / replug of the dongle giving `connected` false, then `connected_count` + 1. Then 20
   releases per stick for the dead zone (point 5).
3. **Docs:** `docs/PS5-ALIGNMENT.md` (the rows above in the call table; option 2A as a known
   deviation until B), `docs/BOARD-FACTS/input-and-display.md` (the dead zone and its derivation).

## To decide

1. API shape: **A** (the PS5's pad model and bit values)?
2. Who reads the device: **A** for the MVP (each process, no grab; Home kept by the launcher),
   B on the Phase 6 image?
3. The mapping table for `xpad` above, with View -> TOUCH_PAD (Kyty's choice)?
4. Timestamps on `CLOCK_MONOTONIC` in microseconds, a queue of 64, the reread on `SYN_DROPPED`,
   a rescan once a second?
5. The L2 / R2 bit above 0 (**A**, as Kyty) or above a threshold (B)? The dead zone measured in
   step 2?
6. Vibration later (**A**) or now (B)?
