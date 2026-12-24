# Proposal: generic USB pads through SDL's controller database (2026-12-20)

Status: **approved 2026-12-20** ("Prossiga e aplique as recomendações": 1A, 2A, 3A, point 4's
table, 5A; point 6, the board's pad, open until the board step). **Step 1 done on the CPU
2026-12-20** (`pad_sdl_test` 0 failures, 10/10 controls; one deviation from SDL
added in review: an input the node lacks gives nothing). **Step 2 done 2026-12-20** (the
package `ariel-gamecontrollerdb`, 581 lines, the About list 30 entries; its review fixed the filter to the bus word `0300`: 582 lines, one with the name's CRC in its GUID). Step 3, the board,
in the author's single batch. The last item of `main`'s order for the
first public release (`docs/ROADMAP.md`, "The first public release": "Known generic pads through
SDL's `gamecontrollerdb`"). It amends point 3 of `sdk/PROPOSAL-input.md` again, after
`sdk/PROPOSAL-sony-pads.md` (the `playstation` table): a third way to map a pad, for the drivers
that have no table of their own.

## What is needed

Ariel reads a pad only under a driver it has a table for, `xpad` and `playstation`; any other
gamepad is refused with "no mapping table for its driver" (`sdk/src/pad.c`, `ariel_pad_classify`,
`ARIEL_PAD_DEVICE_NO_TABLE`). A plain USB HID pad binds to the kernel's `hid-generic`
(`CONFIG_HID_GENERIC=y`, `os/kernel/arielos.fragment:110`), whose buttons and axes come in the
order of the pad's own HID report: no fixed table can name them. SDL's community database gives,
per device, which button and axis is which. The PS5 has no such list (it reads its own pads); this
is an addition of the author's release scope (2026-12-18), not a PS5 behaviour.

## Facts from the sources

`S2` is SDL `release-2.32.10` (`5d249570`), `S3` SDL `release-3.4.22` (`4efb4a0d`), `DB`
`mdqinc/SDL_GameControllerDB` at `3fcd764d` (2026-12-17), `HI` Linux 6.18.62
`drivers/hid/hid-input.c`. Level 1 (the source code) unless marked.

| Fact | Source |
|---|---|
| The DB's licence is the zlib text, "Copyright (C) 1997-2025 Sam Lantinga" (the file never names it "zlib"); sha256 of `LICENSE` `97f35b30...`, of `gamecontrollerdb.txt` `701c4f7e...` | DB `LICENSE` |
| `gamecontrollerdb.txt`: 619,151 bytes, 2,310 entries; Linux 758 (208,551 bytes); of those 582 lines whose bus is USB (the GUID starts `0300`), one with the name's CRC in its GUID (PS5 Access Controller, `0300004b...`; the other 581 start `03000000`), 159,169 bytes. None carries a `crc:` field or `hint:`; no Linux GUID repeats | DB, counted at the pin |
| An entry is `GUID,name,key:value,...,platform:Linux,`; a file's line is taken only when `platform:` is the running one. Output keys: `a b x y back guide start leftstick rightstick leftshoulder rightshoulder dpup dpdown dpleft dpright misc1 paddle1-4 touchpad` and the axes `leftx lefty rightx righty lefttrigger righttrigger`; inputs `bN`, `aN`, `hN.M`; `+`/`-` half-axes on either side, a trailing `~` inverts | S2 `src/joystick/SDL_gamecontroller.c:833-841, 877-899, 942-1015, 1545-1559`; S3 `SDL_gamepad.c:1537-1608, 1673-1790` |
| The keys are positions: `a` bottom, `b` right, `x` left, `y` top ("mappings match on position per Xbox") | S3 `include/SDL3/SDL_gamepad.h:156-159`; DB `README.md:33` |
| The Linux GUID: eight little-endian u16, bus, CRC-16/ARC of the kernel name, vendor, 0, product, 0, version, then two driver bytes (0 on evdev); read from `EVIOCGID` and `EVIOCGNAME` | S2 `src/joystick/SDL_joystick.c:2477-2519`, `linux/SDL_sysjoystick.c:306-335`; `src/stdlib/SDL_crc16.c:36-55` |
| Matching: the device's CRC is cleared before comparing; the same GUID with its version first, then with the version 0 on both sides (vendor and product non-zero); an entry with `crc:` needs the CRC to match (none in the DB) | S3 `SDL_gamepad.c:1383-1465`; S2 `SDL_gamecontroller.c:698-766` |
| Button indices: every key the node has from `BTN_JOYSTICK` (0x120) up to `KEY_MAX`, then from 0 up to `BTN_JOYSTICK`; `bN` is the place in that list | S2 `linux/SDL_sysjoystick.c:1279-1297`; S3 `:1244-1262` |
| Hats: each `ABS_HAT0X..ABS_HAT3Y` pair that looks digital (both min -1 and max 1, or fuzz, flat and resolution all 0) is the next `hN`; up 1, right 2, down 4, left 8. Axis indices: every other ABS code from 0 up, an analog hat pair staying an axis | S2 `:1228-1257, 1299-1380, 1785-1830`; `include/SDL_joystick.h:874-877` |
| An axis is scaled from the node's min..max to -32768..32767 (`flat` ignored by default); a trigger's output is 0..32767; an axis read as a button is pressed past the middle of its range; a button read as an axis gives the range's end | S2 `:1841-1874`; `SDL_gamecontroller.c:233-264, 968-970` |
| With no entry SDL builds a mapping of its own from the codes (a pad with `BTN_GAMEPAD`) | S2 `SDL_gamecontroller.c:1468-1496`, `linux/SDL_sysjoystick.c:2373` |
| `hid-generic`'s axes on a gamepad or joystick application: `flat = (max - min) >> 4` (15 on a 0..255 axis), the kernel's generic value, not the pad's; its hats -1..1 | HI:1450-1452, 1466 |
| `hid-input` numbers a HID pad's buttons by its report's application: a Gamepad from `BTN_GAMEPAD` (`BTN_SOUTH`, 0x130), a Joystick from `BTN_JOYSTICK` (`BTN_TRIGGER`, 0x120), the 17th on from `BTN_TRIGGER_HAPPY`. A pad that calls itself a joystick has no `BTN_SOUTH`, and today's test (`sdk/src/pad.c:335-337`, `BTN_SOUTH` and `ABS_X`) calls it "not a pad" before its driver is looked at | HI:767-784 |
| The author's Machenike in its plain HID mode (`2345:e02e`, `os/kernel/arielos.fragment:20-21`) is **not** in the DB (no `23450000` GUID) | DB, searched at the pin |

## Options

### 1. Which pads take the database

**A** (recommended): only a node whose driver has no table of Ariel's, and only when the DB has its
GUID. Such a node needs `EV_KEY`, `EV_ABS` and `ABS_X` and a key in `BTN_JOYSTICK..BTN_JOYSTICK+15`
or `BTN_GAMEPAD..BTN_GAMEPAD+15` (a Joystick-application pad has no `BTN_SOUTH`); the DB entry is
what makes it a pad. `xpad` and `playstation` keep their own tables and today's test
(measured on the board, Sony's buttons by Sony's codes); a pad with no entry is still refused, with
a new reason, "no mapping for its USB id". **B**: also SDL's own guess for a pad with no entry: a
layout guessed from the codes is a pad whose buttons may be wrong with no one told.

### 2. The data in the image

| | Form | Note |
|---|---|---|
| **A** (recommended) | A Buildroot package, the DB pinned by commit and sha256, installing only the Linux USB lines (582 lines whose bus is USB, one with the name's CRC in its GUID; 159,169 bytes) as `/usr/share/arielos/pads/gamecontrollerdb.txt`, text as upstream | The source's own form, read only when an unknown pad is plugged. `make legal-info` then carries its licence into the About list by itself (`sdk/PROPOSAL-about-data.md`). The image's RAM: about 159 KB |
| B | Converted at build to a binary table (about 60 bytes an entry, about 35 KB) | 124 KB less, and a converter of our own to test, for a file read once per plug |
| C | Compiled into `libariel` | Every title's binary carries it, and an update of the list needs a rebuilt SDK |

### 3. The matching and the indices

**A** (the only one that gives SDL's answer): SDL's rules above, exactly: the GUID from `EVIOCGID`
and the full kernel name (`EVIOCGNAME`, not the 64-byte cut of `ariel_pad_device.name`), the
version, then version 0; the button and axis indices and the digital-hat test by SDL's order.

### 4. The PS5 bits from SDL's keys

| SDL key | Ariel | Note |
|---|---|---|
| `a` `b` `x` `y` | CROSS, CIRCLE, SQUARE, TRIANGLE | Positions, as the PS5's buttons |
| `leftshoulder` `rightshoulder`, `leftstick` `rightstick`, `start` | L1, R1, L3, R3, OPTIONS | |
| `dpup` ... `dpright` | the D-pad bits | from `bN`, `hN.M` or a half-axis |
| `lefttrigger` `righttrigger` | `l2` / `r2` 0..255, and the L2 / R2 bits above 0 | `sdk/PROPOSAL-input.md` 5A, as `xpad`; a trigger given as `bN` is 0 or 255 |
| `leftx` ... `righty` | the sticks 0..255, rest 128, up 0 | SDL's -32768..32767 then `xpad`'s byte rule (`ariel_pad_stick_from_xpad`); SDL's down is positive, so up is 0 |
| `guide` | `ARIEL_PAD_SYSTEM_HOME` | as `xpad`'s and Sony's |
| `touchpad` | TOUCH_PAD | a PlayStation-style pad |
| `back` | TOUCH_PAD when the entry has no `touchpad` (as `xpad`'s View, Kyty's choice); else `ARIEL_PAD_SYSTEM_CREATE` (Share, as Sony's) | |
| `misc1` | `ARIEL_PAD_SYSTEM_CREATE` (Xbox Share and the like) | |
| `paddle1-4`, `misc2-6` | nothing | no PS5 bit; the DualSense Edge's back buttons are the system's assignment |

### 5. The dead zone reported by `ariel_pad_get_info`

**A** (recommended): the node's own `flat` on the 0..255 scale (for `hid-generic` the kernel's
range / 16, so 15 on a 0..255 axis): a value from the device's driver, not a measurement, recorded
as such in `docs/PS5-ALIGNMENT.md`. **B**: a value per entry, measured on the board: only for
the pads the author owns.

## Recommendation

**1A, 2A, 3A, 4 as in the table, 5A.** It gives a listed generic pad SDL's own layout, read into
the PS5's bits the way the two tables already do, with nothing guessed for a pad the list does not
know. Deviations for `docs/PS5-ALIGNMENT.md`: a generic pad is read at all (the PS5 reads its own);
its dead zone is the driver's generic value.

## Steps and checks

1. **CPU** (`sdk/`, `shell/pad_sdl_test`): the parser, the GUID and CRC, the index lists, the
   matcher and the translation, on event sequences written from the facts and on the pinned DB's
   lines. Controls, each seen failing: the GUID's u16 big-endian; the version fallback missing; keys
   below `BTN_JOYSTICK` counted first; an analog hat pair taken as a hat; `~` ignored; a half-axis
   D-pad (`dpup:-a1`) read as a whole axis; a pad with no entry accepted; an `xpad` or
   `playstation` pad sent to the DB; a non-Linux line taken.
2. **The image** (`os/`): the package, its hash, the subset's line count (582) as a build check, the
   About list's new entry (`os/image/about-licences-test.sh`).
3. **The board, with the author and a listed generic USB pad** (no screen, no sudo; `pad_dump`,
   `tests/plans/shell-pad.tests`, as the Sony cases): driver `hid-generic`, the entry's name
   printed, every bit once, the stick ends and rest, the triggers, replug; the Machenike and the DS4
   again, unchanged. Folded into the single board batch the author asked for (2026-12-20).
4. **Docs**: `docs/PS5-ALIGNMENT.md`, `docs/BOARD-FACTS/input-and-display.md`, `THIRD-PARTY.md`,
   `os/README/packages.md`, `sdk/README.md`, `shell/README.md`, `TODO.md`, `docs/ROADMAP.md`.
   Nothing for the hints: every pad shows the PlayStation's labels by position (`docs/DECISIONS.md`,
   2026-12-22).

## To decide

1. The DB only for drivers with no table and only for listed pads (**A**), or also SDL's guess (B)?
2. The Linux USB lines as text in the image (**A**), a binary table (B) or inside `libariel` (C)?
3. SDL's matching and indices exactly (**A**)?
4. The PS5 bits as in point 4's table?
5. The dead zone from the node's `flat` (**A**) or measured per pad (B)?
6. Which generic USB pad does the author have for step 3? Its USB id must be in the list (the
   Machenike's HID mode is not).
