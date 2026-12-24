# Proposal: the pad's family for the hint glyphs (2026-11-17)

Status: **approved 2026-11-17** ("prossiga": the recommended options 1A and 2A). **1A stays**
(`ariel_pad_get_device()`). **2A superseded 2026-12-22**: the hints show the PlayStation's labels on
every pad, with no family rule and no setting (`docs/DECISIONS.md`, 2026-12-22). The rest of this
file is the record of 2026-11-17.
**Steps 1 and 2 done on the CPU 2026-11-17** (`shell/README.md`, "The pad's family"):
`ariel_pad_get_device()` and `ariel_pad_device_fill()` in `sdk/`, `pad_test` 0 failures, 8/8
controls; `prompt_family()` in `shell/launcher/prompt.h`, `ui_layout_test` section 9, 10/10
controls. **Step 3 done on the CPU 2026-11-17** (`shell/README.md`, "Step 3: the Xbox
letters"): the launcher draws A B X Y for the Xbox family, `ui_layout_test` 12/12 controls. The
board check (`tests/plans/shell-pad.tests`, `pad-device`, and the kms run) is next.

## Why

The launcher's hint row draws the button's label by the pad's family (`DESIGN.md`, "Hints and
Button Prompts"): PlayStation shapes for a Sony pad, A B X Y for a Microsoft pad, the Nintendo
letters for a Nintendo pad, and the button's number for any other. The launcher cannot tell the
family today: `struct ariel_pad_info` (`sdk/include/ariel/pad.h`) holds only the dead zones,
`connected` and `connected_count`, so every pad gets the numbers (`shell/launcher/prompt.h`).
The board's Machenike G5 Pro is one of those pads. The author, 2026-11-17: the Machenike uses
the Xbox labels in this context.

Two questions: where the SDK hands the device's identity to the system (point 1), and the rule
that turns that identity into a family (point 2). Point 2 changes a rule in `DESIGN.md`.

## Facts

| Fact | Level, source |
|---|---|
| `EVIOCGID` fills `struct input_id { __u16 bustype, vendor, product, version; }`; `EVIOCGNAME(len)` gives the device's name | 1, kernel `include/uapi/linux/input.h` (kernel-headers 7.2.4 in `ariel-dev`) |
| The SDK already opens the node and reads its driver from `/sys/class/input/eventN/device/device/driver` during `scan()`, and accepts only `xpad` (`ARIEL_PAD_DEVICE_NO_TABLE` for any other driver). Every pad the SDK reads today is read through its one mapping table, xpad's Xbox layout by position | 1, `sdk/src/pad.c` `device_driver()`, `ariel_pad_classify()`, `scan()`; `sdk/PROPOSAL-input.md` point 3 |
| The board's pad: the dongle first offers a fake Switch Pro mode (`057e:2009`), a local udev rule rebinds it as `2345:e02f` under `xpad`, name "Generic X-Box pad". Its face buttons are printed with Nintendo labels (A right, B bottom, X top, Y left) | 1, `docs/BOARD-FACTS/input-and-display.md`, "Input devices" (2026-11-05) |
| USB vendor ids: `054c` Sony, `045e` Microsoft, `057e` Nintendo | 1, the USB ID registry (linux-usb.org `usb.ids`); the same ids in the kernel's `drivers/hid/hid-ids.h` (`USB_VENDOR_ID_SONY`, `USB_VENDOR_ID_MICROSOFT`, `USB_VENDOR_ID_NINTENDO`) |
| The PS5's `ScePadControllerInformation` (28 bytes) holds touch pad info, dead zones, connection type, connected count, `connected` and `deviceClass`; no vendor, product or name. The title does not learn which maker built the pad | 3, AnyPS5 `SceTypes.hpp:1091-1110`, Kyty `Controller.cpp:62-73` (`research/libScePad-spec.md`, "scePadGetControllerInformation") |
| The PS5's control center has an Accessories entry (battery levels, controller settings): the system, not the title, deals with the controllers themselves | 3, Sony support (`docs/PS5-ALIGNMENT.md`, the control center row) |
| Ariel's Part III shim fills `ScePadControllerInformation` from `ariel_pad_get_info()` field by field (`system/libs/pad.c` `scePadGetControllerInformation`) | 1, the code |
| `DESIGN.md` today: "the driver's name never picks a family", Settings > Controllers > Button labels overrides | 1, `DESIGN.md` lines 538-556 |

## Options

### 1. Where the device's identity comes from

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | A new call for the system, `ariel_pad_get_device(pad, struct ariel_pad_device *)`: `bustype`, `vendor`, `product`, `version` (from `EVIOCGID`), `name[64]` (`EVIOCGNAME`) and `driver[16]` (the sysfs link `scan()` already reads), read once when the device is accepted, zeroed when none is connected. `ariel_pad_info` stays as it is | `ariel_pad_info` keeps mirroring `ScePadControllerInformation`, which has no vendor: the title's view stays the PS5's, and only the system asks who made the pad, as on the PS5 | One more call in `pad.h` |
| B | The same fields added to `ariel_pad_info` | One call | The title's record grows fields the PS5's record does not have; the Part III shim ignores them |
| C | The launcher reads `/sys` and `/dev/input` itself | No SDK change | A second scan that can pick a different node than the SDK's pad 0; the launcher would know Linux devices, which the SDK hides |

### 2. The family rule (the launcher's, `shell/launcher/prompt.h`)

| | Rule | The Machenike gets | Cons |
|---|---|---|---|
| **A** (recommended) | The vendor first (`054c` Sony, `045e` Microsoft, `057e` Nintendo); otherwise the layout of the SDK's mapping table for its driver (`xpad`: Xbox); otherwise the numbers. Settings > Button labels overrides (later, step (f)) | Xbox | A clone whose print differs from the table's layout shows labels that differ from its print (the Machenike: on screen A is the bottom button, the print says B there). The author accepted this for the Machenike |
| B | The vendor only, plus a table of known clones by `vendor:product` (`2345:e02f` -> Xbox) | Xbox | A list to keep; every other unknown xpad pad stays on the numbers |
| C | The vendor only (today's `DESIGN.md` rule) | The numbers | Not what the author asked |

2A rests on a fact the SDK guarantees: the glyph names the position the SDK reads the button
from. Every pad the SDK accepts today goes through the xpad table, whose positions are Xbox's.
When the SDK gains a second table (a DualSense under `hid-playstation`, for one), that table
names its own layout, and the vendor still comes first.

## Recommendation

**1A, 2A.** 1A keeps the title's record identical in content to the PS5's and puts the maker's
identity on the system's side, where the PS5 keeps it. 2A gives the Machenike the Xbox labels
the author asked for, without a list of products, and keeps the vendor as the first word. The
`DESIGN.md` sentence "the driver's name never picks a family" becomes "the vendor picks the
family; without a known vendor, the layout of the SDK's mapping table does; the numbers when
neither does". A deviation to record in `docs/PS5-ALIGNMENT.md`: none for 1A (the PS5 has no
title-side call for this either); 2A is a system UI rule for non-Sony pads, which the PS5 never
shows.

## Steps and checks

1. **The SDK** (`sdk/`; the SDK track's folder, coordinated: the UI track does not commit to
   `sdk/src` while the SDK track has it open): `struct ariel_pad_device`,
   `ariel_pad_get_device()`, filled in `scan()` beside `device_driver()` and zeroed in
   `disconnect()`. CPU test in `pad_test` (no device): null arguments answer `-EINVAL`, a pad
   with nothing connected answers a zeroed record. Control: the same check on a record filled
   by hand must fail. Board (gfx-ok, no screen; the author says when the board is free):
   `pad_dump --device` prints `2345:e02f`, bus 3 (`BUS_USB`), driver `xpad` and the name; with
   the dongle unplugged and replugged (the author, in their window) the record goes to zero and
   back.
2. **The rule** (`shell/launcher/prompt.h`): a pure `prompt_family(vendor, driver)`; a table
   test in `ui_layout_test` (the three vendors, `2345` + `xpad` -> Xbox, `2345` + another driver
   -> numbers, `045e` + `xpad` -> Xbox), with a control (the rule with the driver step removed
   puts the Machenike on the numbers, and the test must see it).
3. **The Xbox glyphs** (a UI step after this): A B X Y as Label letters in the circle, the
   prototype's `PADSET.xbox` (`shell/design/home.html`), measured against Edge like the numbers.
   The PlayStation shapes and the Nintendo letters come when a pad of those families can be
   read (none on the board; the SDK accepts xpad only).
4. **Docs:** `DESIGN.md` (the rule), `PRODUCT.md`, `shell/README.md`, `sdk/README.md` (the
   call), `docs/PS5-ALIGNMENT.md` (the API row: `ariel_pad_get_device()` has no title-side
   counterpart), `TODO.md`, this status.

## To decide

1. The identity by **a system call of its own, `ariel_pad_get_device()`** (**A**), in
   `ariel_pad_info` (B), or read by the launcher (C)?
2. The family by **vendor, then the SDK table's layout** (**A**), vendor plus a clone list (B),
   or vendor only (C)?
