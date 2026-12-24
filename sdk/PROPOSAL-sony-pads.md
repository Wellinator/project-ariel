# Proposal: Sony pads over USB (DualSense, DualShock 4) (2026-12-19)

Status: **approved 2026-12-19** ("Prossiga": the recommended options 1A, 2A, 3A with the click
only for the release, 4A; point 5 after the release, each part with its own proposal or
amendment; point 6 measured before step 2 closes). The author tests with a DualShock 4.
**Step 1 done on the CPU 2026-12-19** (review PASS; `shell/README.md`, "Sony
pads"): `pad_sony_test` 0 failures, 9/9 controls. **Step 2 done on the board 2026-12-19** (the author's
DS4 054c:09cc; `docs/BOARD-FACTS/input-and-display.md`, "A DualShock 4 over USB"): every `sony-*`
case passes, up and left = 0, the L2 / R2 bits on at analog 2..13, dead zones measured 8 / 10 and
reported (2026-12-19), the Machenike unchanged. Step 3 (docs) done. It amends point 3 of
`sdk/PROPOSAL-input.md` (approved 2026-11-05: "Its driver must be one with a table; for now only
`xpad`") with a second table, for the kernel's `hid-playstation` driver. The second item of
`main`'s order for the first public release, after the error report (`docs/ROADMAP.md`, "Main's
order for the release"). The SDL pads, the order's last item, get their own proposal.

## What is needed

The PS5's own pad is the DualSense. Ariel reads only pads under `xpad` today: any other driver is
refused with "no mapping table for its driver" (`sdk/src/pad.c:218`, `ariel_pad_classify`). The
image's kernel already binds Sony pads (`CONFIG_HID_PLAYSTATION=y`,
`os/kernel/arielos.fragment:111-114`). What is missing is the SDK's table for that driver, the
touch pad's click (on another node), the Create button's owner, and the per-device values (stick
direction, dead zone) measured on a real pad.

## Facts from the sources

`HP` is Linux 6.18.62 `drivers/hid/hid-playstation.c` (the image's kernel tree, the build volume
`ariel-os-build`, `/build/arielos/build/linux-6.18.62`); `iec` is
`include/uapi/linux/input-event-codes.h` of the same tree. Level 1 unless marked.

| Fact | Source |
|---|---|
| The driver binds Sony `054c`: DualShock 4 v1 `05c4`, v2 `09cc`, its wireless dongle `0ba0` (USB only), DualSense `0ce6`, DualSense Edge `0df2`, the pads over USB and Bluetooth. Its name in sysfs is `playstation` (`.name = "playstation"`), so `scan()`'s driver link reads `playstation`. The DualShock 4 is in this driver in 6.18, not in `hid-sony` (`docs/ROADMAP.md`, "Native controllers", says `hid-sony`: to correct) | HP:2908-2926, 2933; `hid-ids.h`:1283, 1288-1292 |
| Each controller gives separate evdev nodes, all children of the same HID device (`devm_input_allocate_device(&hdev->dev)`), with the HID device's bus, vendor, product and version (version `\| 0x8000`): the **gamepad** (the HID name, no suffix, no `INPUT_PROP_*`), **"... Motion Sensors"** (`INPUT_PROP_ACCELEROMETER`), **"... Touchpad"** (`INPUT_PROP_BUTTONPAD`), and on a USB DualSense **"... Headset Jack"** (`EV_SW` only) | HP:30, 630-657, 752, 907-913, 944-955, 971-976, 1744, 1798-1826, 2727, 2777-2796 |
| Gamepad keys, the same list for both pads: `BTN_WEST` Square, `BTN_NORTH` Triangle, `BTN_EAST` Circle, `BTN_SOUTH` Cross, `BTN_TL`/`BTN_TR` L1/R1, `BTN_TL2`/`BTN_TR2` L2/R2 (digital, the controller's own report bit), `BTN_SELECT` Create (PS5) / Share (PS4), `BTN_START` Options, `BTN_THUMBL`/`BTN_THUMBR` L3/R3, `BTN_MODE` the PS button | HP:551-567, 1476-1488, 2441-2453 |
| `BTN_NORTH` is Triangle (top) here, where `xpad` sends `BTN_NORTH` for X (left) (`sdk/src/pad.c:27-28`, `sdk/PROPOSAL-input.md` point 3). The two tables differ in these two rows | HP:556, 1479, 2444; `iec`:387-389 |
| The touch pad's click is **not** on the gamepad node: it is `BTN_LEFT` on the Touchpad node | HP:551-552 (comment), 949, 1586, 2516 |
| The DualSense's mute button gives no key event: the driver toggles the mic mute and its LED itself | HP:1403-1420, 1492-1500 |
| Gamepad axes: `ABS_X`, `ABS_Y`, `ABS_RX`, `ABS_RY` 0..255, initial 128; `ABS_Z`, `ABS_RZ` 0..255 (the report's `z`, `rz`; that they are L2 and R2 is **not shown by the source**); `ABS_HAT0X`, `ABS_HAT0Y` -1..1 (hat value 0 gives `{0, -1}`; that 0 is up is **not shown by the source**). Fuzz and flat 0. The stick bytes are the report's bytes, passed as they are (no inversion in the driver): whether up is 0 is the controller's convention, **not shown by the source** (a board check) | HP:239, 464, 570-573, 757-769, 1463-1468, 2428-2433 |
| Touchpad node: `ABS_MT_POSITION_X/Y` 0..width-1 / height-1, DualSense 1920 x 1080, DualShock 4 1920 x 942, 2 contacts (`input_mt_init_slots(2, INPUT_MT_POINTER)`), `MT_TOOL_FINGER`, no resolution set | HP:171-172, 391-392, 952-955, 1576, 1815, 2504, 2792 |
| Motion node: accelerometer `ABS_X/Y/Z` at 8192 units per g, range 4 g; gyroscope `ABS_RX/RY/RZ` at 1024 units per deg/s, range 2048 deg/s; fuzz 16; `MSC_TIMESTAMP` in microseconds (a running u32, HP:191, 419). The same constants for the DualShock 4 | HP:167-170, 386-389, 916-929, 1553-1568, 2478-2493; `include/uapi/linux/input.h`:88-91 |
| Rumble: `FF_RUMBLE` only (strong / weak magnitude to the two motors), and only with `CONFIG_PLAYSTATION_FF`, which is **not set** in the image's kernel (`.config`:3765, `# CONFIG_PLAYSTATION_FF is not set`; not in `os/kernel/arielos.fragment`) | HP:774-779, 1633-1640, 2627-2634; `drivers/hid/Kconfig`:1001-1007 |
| Light: DualSense one multicolor LED `<inputN>:rgb:indicator` (max 255) and five `<inputN>:white:player-1..5`; DualShock 4 `<inputN>:red`, `:green`, `:blue`, `:global`. Written through sysfs `brightness` / `multi_intensity` (who may write them on the image is **not shown by the source**: a board check). Adaptive triggers: no user-space interface in the driver | HP:832-840, 876-889, 1723-1733, 1843, 2708-2716 |
| The PS5 pad state carries touch data (up to 2 contacts, `uint16 x, y; uint8 id`) and motion (orientation quaternion, acceleration in g, angular velocity in rad/s); the PS5 reports a 1920 x 1080 touch pad at 44.86 px/cm to a retail title. Level 3-2 | `research/libScePad-spec.md:55-57, 213-216` |
| The PS5's button bits have no bit for the PS button (the system keeps it), and none for Create; `TOUCH_PAD` 0x100000 is the touch pad's click. Level 3 | `sdk/PROPOSAL-input.md`, facts (Kyty `Controller.h`); `sdk/include/ariel/pad.h:45-61` |
| On the PS5 the Create button belongs to the system: "Press the create button on your DualSense wireless controller to open the create menu" (save recent gameplay, take a screenshot, start a recording); its function is set in the system's Settings, Captures and Broadcasts. Level 4 | Sony support, `playstation.com/en-us/support/games/capture-ps5-gameplay-screenshots/` (read 2026-12-19); a row for `docs/PS5-ALIGNMENT.md` in step 3 |
| Part III today: light bar, vibration and trigger effects keep the argument checks and answer 0 with no output; touch data is zero; motion is a fixed rest (identity orientation, 1 g down Y, no rotation); the controller information reports a 0 x 0 touch pad and dead zones 13 / 13 | `system/libs/pad.c:12-14, 73, 81-82, 567, 569-603, 617-747` |
| The launcher reads the pad only through the SDK (`ariel_pad_open/read/read_state/get_device`), never `/dev/input` itself. Its family rule already maps `054c` to the PlayStation family, but `prompt_labels()` still gives that family the numbers: the PlayStation shapes are the UI track's drawing (2026-12-19; since 2026-12-22 every pad gets the PlayStation's labels and there is no family rule, `docs/DECISIONS.md`) | `shell/launcher/launcher.c:3067, 3266-3267`; `shell/launcher/pad_ctl.h:160, 326, 368`; `shell/launcher/prompt.h:52-93` |

## Options

### 1. The table for `playstation`

**A** (recommended, the only one that follows the source): a second table in `sdk/src/pad.c`,
chosen by the driver name at `scan()`, by the codes above. Cross `BTN_SOUTH`, Circle `BTN_EAST`,
Triangle `BTN_NORTH`, Square `BTN_WEST`, L1/R1, L3/R3, Options `BTN_START`, the PS button
`BTN_MODE` to `ARIEL_PAD_SYSTEM_HOME` (as for `xpad`). Sticks 0..255 taken as they are (no shift,
rest 128 already); triggers 0..255 as they are; the hat as for `xpad`. `ariel_pad_classify` answers
OK for `xpad` and `playstation`. The translator (`struct ariel_pad_xlat`, public in `pad.h` for
the CPU tests) gains a pointer to its table; `xpad` stays the default so its tests do not change.

### 2. The L2 / R2 bits

| | Rule | Note |
|---|---|---|
| **A** (recommended) | From the controller's own bits, `BTN_TL2` / `BTN_TR2` | The PS5 reads the same report from the same controller; the digital bit is the controller's, not a value Ariel computes. Which the PS5's library uses is not known (no source): the board step records the analog value at which the bit turns on |
| B | Above 0 on the analog value, as for `xpad` (`sdk/PROPOSAL-input.md` 5A, Kyty) | One rule for every table, but ignores a bit the controller sends |

### 3. The touch pad's click (and later the touch pad itself)

| | Model | Note |
|---|---|---|
| **A** (recommended) | The pad also opens its gamepad's **sibling** Touchpad node (same HID parent in sysfs, `INPUT_PROP_BUTTONPAD`) and reads its `BTN_LEFT` into `TOUCH_PAD`. For the release only the click; the contacts come with point 5 | The PS5's bit from the PS5's button. A second fd per pad; a disconnect of either closes both |
| B | Gamepad node only; `TOUCH_PAD` never set on a Sony pad | A title that opens its map with the touch pad cannot. Worse than the `xpad` pad, where View gives it |
| C | Create (`BTN_SELECT`) to `TOUCH_PAD`, as View on `xpad` | A button the PS5 never gives the title, standing in for one the pad has |

### 4. The Create button

**A** (recommended): a new system bit `ARIEL_PAD_SYSTEM_CREATE` in `ariel_pad_system_buttons()`,
never in the title's state, as the PS button. The launcher ignores it until the screenshots and
clips (`docs/ROADMAP.md`, planned 2026-12-03) give it a use. **B**: drop it (no bit anywhere): a
later screenshot feature would need this change anyway.

### 5. What the release leaves for later (not stubs: Part III keeps its current answers, listed in the facts)

- **Touch contacts and motion** in `struct ariel_pad_data` (the PS5's fields after `r2`), filled
  from the Touchpad and Motion nodes, and the touch pad's size in `ariel_pad_info`. This grows the
  SDK's records: its own amendment, after the release.
- **Rumble**: `CONFIG_PLAYSTATION_FF=y` in the fragment, `EVIOCSFF` + `FF_RUMBLE` on the gamepad
  node (`sdk/PROPOSAL-input.md` point 6, "later"). One proposal for every pad (`xpad` has it too).
- **Light bar and player LEDs**: sysfs, root-owned; needs the image's device rules. Later.
- **Adaptive triggers and haptics**: no kernel interface (`hidraw` / the pad's audio device,
  `docs/ROADMAP.md`, "Native controllers"). Their own proposal.

### 6. The values a real pad must give (no value without a measurement)

The stick direction (up = 0 expected, not shown by the source), that `ABS_Z` / `ABS_RZ` are L2 /
R2 and that hat value 0 is up (both not shown by the source), the settled dead zone (the `xpad`
value 0 is the Machenike's, `sdk/src/pad.c:43-44, 480-487`: a Sony pad gets its own, measured as in
`sdk/PROPOSAL-input.md` step 2, 20 releases per stick), the L2 / R2 bit's threshold. Until the
board step measures them, the table's dead zone is not filled and the step is not done.

## Recommendation

**1A, 2A, 3A (click only for the release), 4A**; point 5 after the release, each part with its own
proposal or amendment; point 6 measured before the step closes. It is the PS5's own pad read the
PS5's way: the title gets the same bits from the same buttons, the PS and Create buttons stay the
system's. Deviation to record in `docs/PS5-ALIGNMENT.md` until point 5: a Sony pad gives no touch
contacts, motion, light or rumble, though it has them.

## Steps and checks

1. **CPU** (`sdk/`, `shell/pad_test`): the `playstation` table, the classification, the sibling
   search on a fake sysfs tree (the search takes the sysfs root as an argument for the test), the
   Create bit. Event sequences written from the codes above. Controls, each seen failing: North /
   West swapped (`xpad`'s rows copied), Create reaching the title's bits, `TOUCH_PAD` lost when the
   sibling is not found, a Motion node (has `ABS_X`, no `BTN_SOUTH`) taken as the pad, the sticks
   shifted as `xpad`'s, a `hid-generic` pad accepted.
2. **The board, with the author and a DualSense or DualShock 4** (no screen, no sudo; `pad_dump`,
   `tests/plans/shell-pad.tests`): `pad_dump --device` gives `054c:0ce6` (or the DS4's id), bus 3,
   driver `playstation`; every bit set and cleared once, the touch pad's click, Create only in the
   system bits, the PS button as Home, the stick ends (up = 0?) and rest 128, the L2 / R2 bit's
   threshold, 20 releases per stick for the dead zone, unplug and replug (`connected_count` + 1).
   The `xpad` pad's run again, unchanged.
3. **Docs**: `docs/PS5-ALIGNMENT.md` (the deviation of point 5, the Create row with its source),
   `docs/BOARD-FACTS/input-and-display.md` (the measured values), `docs/ROADMAP.md` (the DS4's
   driver, `hid-playstation`), `sdk/README.md`, `shell/README.md`, `TODO.md`. A note to the UI
   track: a Sony pad is now read, so the PlayStation shapes (`prompt_labels()`) can be drawn, and
   the comments saying the SDK takes `xpad` only (`shell/launcher/prompt.h:52-54, 66, 87-89`) are
   stale. (Settled 2026-12-22: the PlayStation's labels on every pad, `docs/DECISIONS.md`.)

## To decide

1. The `playstation` table by the kernel's codes (**A**)?
2. L2 / R2 bits from the controller's own bits (**A**) or above 0 on the analog value (B)?
3. The touch pad's click from the sibling Touchpad node (**A**), none (B), or Create as the click (C)?
4. Create as a system bit (**A**) or dropped (B)?
5. Touch contacts, motion, rumble, light and adaptive triggers after the release, each with its
   own proposal or amendment?
6. A DualSense or DualShock 4 for step 2: which one does the author have?
