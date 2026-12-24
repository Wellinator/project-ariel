# libSceConvertKeycode specification (Part III; titles E and F)

First written 2026-11-25 and 2026-12-02; reduced on 2026-12-22 to the current behaviour and Ariel's own
conclusions, after the licence sweep (`research/clean-room/final-sweep.md` 3.1 and its "Decided" note;
`docs/DECISIONS.md`, 2026-12-22).

Scope: three of the library's four functions, as `system/libs/convert_keycode.c` supplies them:
`sceConvertKeycodeGetVirtualKeycode` (`vIsoJsLvvlM`), the one row title E's executable imports,
and `sceConvertKeycodeGetCharacter` (`QjGCaJbRib4`) and `sceConvertKeycodeGetImeKeyboardType`
(`mUuUOWI-C+0`), title F's. The fourth, `GetCharacterFromKeyboardData`, is imported by no title here
and is left out.

## The model

A pure translation of a USB keyboard's key code (the HID usage id, keyboard page 0x07) to a
virtual-key code or a character, per IME keyboard type (1-39). No device is involved, so it is class
A: the answer is the same on a board with no keyboard. Ariel delivers no key event yet
(`system/libs/ime.c:6`, `system/libs/keyboard.c:4`), which decides whether the functions are reached,
not what they answer. Nothing here was measured on a console.

A keyboard type is a number here: no layout has a name, and only type 4 has a table.

## Sources and provenance

- **The functions' rules** (error codes, the order of the checks, the state word's bits, what the
  locks and the keypad do): rank 6, AnyPS5 alone (`docs/PS5-ALIGNMENT.md`, "When the sources
  disagree"), evidence level 3: 6c1efc7 and 1891347
  `core/libs/prx/libSceConvertKeycode/Export.cpp`. AnyPS5 is GPL-2.0-only: read for these facts,
  nothing copied or translated. Kyty 4733b7e has no libSceConvertKeycode.
- **Which types a title has**, and the Y / Z exchange: rank 4, firmware 13.42's module run natively,
  not a console (`research/clean-room/lot4.md` 4).
- **The tables**: Chromium's US layout, BSD-3-Clause ("How the tables were generated").
- **The US 104-key keyboard**, as ranges of usages: USB-IF, HID Usage Tables 1.5, "Keyboard/Keypad
  Page" (0x07). Chromium's `dom_code_data.inc` gives the same numbers.

That the console's virtual keys are Windows's is an inference: the module's Y / Z exchange works on 89
and 90, Windows's `'Y'` and `'Z'`.

## How the tables were generated

Both tables are in `system/libs/convert_keycode_base.h`, which carries the Chromium notice and licence
text. Source: Chromium src commit `dd0eee7fe1fcf304f8243580158fdd2b47ca615e`.

| Table | Rows taken |
|---|---|
| `ck_base[]`, key code to Windows virtual key | `ui/events/keycodes/dom_us_layout_data.h` `kDomCodeToKeyboardCodeMap[]` (`:413-649`): the 135 rows of USB page 7 outside its `IS_POSIX` / `IS_CHROMEOS` blocks |
| `ck_chars[]`, key code to { normal, shifted } character | the same file's `kPrintableCodeMap[]` (`:21-90`): all 70 rows |

Key names and usage numbers: `ui/events/keycodes/dom/dom_code_data.inc` (same commit). Virtual-key
numbers: learn.microsoft.com, "Virtual-Key Codes" (`win32/inputdev/virtual-key-codes`); Chromium's
`keyboard_codes_posix.h` has the same ones.

Each table was made once by a script: it parsed the rows above, mapped each key name to its USB usage
and wrote one C entry per row, with the source line in its comment. The scripts were not kept; the
file is the record. In `ck_base[]` 0 means no row. No other file of the library carries
Chromium-derived data; the test includes the header for one stand-in and has its own lists of expected
answers.

Microsoft's layout samples (MS-PL) are not accepted as a source for other types (`docs/DECISIONS.md`,
2026-11-25, D1).

## Checks common to GetVirtualKeycode and GetCharacter

In this order, nothing written on an error:

1. null output: INVALID_ADDRESS `0x80BC0031`;
2. type 0 or above 39: INVALID_KEYBOARD_TYPE `0x80BC001D`;
3. a type the title does not have: INVALID_KEYBOARD_TYPE.

A title has a type from this SDK version on. A PS4 title is one whose title id starts with `CUSA`.

| Types | PS5 title | PS4 title |
|---|---|---|
| 1 to 30 | any | any |
| 31 to 37 | any | `0x05000000` |
| 38 | `0x06000000` | `0x10000000` |
| 39 | `0x08000000` | never |

**Ariel's choice: which SDK field.** AnyPS5 reads `PT_SCE_PROCPARAM` +0x10, the PS4 field, for both
kinds of title (`research/libkernel-spec/time_process.md`). Ariel reads +0x14 (the Prospero SDK
version, as `app_content.c` does) for a PS5 title and +0x10 for a PS4 one; 0 when the executable has
no process parameters. For title E both fields are at or above every threshold (+0x10 `0x11090001`,
+0x14 `0x08000041`), so its answers are the same either way. The test pins the choice.

## GetVirtualKeycode

`int sceConvertKeycodeGetVirtualKeycode(uint16 keycode, uint32 type, uint16 *vk)`. After the checks:

| Case | Answer |
|---|---|
| key code 0x100 or more, any type | 255 |
| any type but 4 | stop: `sceConvertKeycodeGetVirtualKeycode: keyboard type N: no source for its layout yet` |
| type 4, a key code Chromium maps, on the US 104-key keyboard or not | `ck_base[]`'s value |
| type 4, a key code with no row | stop: `sceConvertKeycodeGetVirtualKeycode: key code 0xNN has no virtual key in the US table: no source for its value` |

The key codes with no row are listed in the header's comment; 0x00-0x03 and 0x32 (Non-US #) are among
them.

The module exchanges Y and Z on types 2, 3 and 12 for a PS5 SDK below `0x04000000` or a PS4 SDK below
`0x09000000`. Those types stop first, so Ariel has no code for it; whoever sources one of them adds it.

### Title E's call (`eboot.bin`, read statically)

Two call sites, `eboot.bin+0x3e2615e` and `+0x3e261ad`, in one function that switches on an
event's id: for ids 0x101 and 0x102 it passes the key code (a 16-bit word at event +8) and the
keyboard type (a 32-bit word at event +0x10) with a zeroed output, and reads the output only when
the result is 0. The record at event +8 matches AnyPS5's `ImeKeycode` (`SceTypes.hpp:1260-1268`), so
these are libSceIme keyboard events delivered through `sceImeUpdate`; the ids are not named by the
references used here. Ariel's `sceImeUpdate` delivers no keyboard event, so in a normal run on the
board **the function is not reached**. When a keyboard exists, the type comes from the event, so any of
the 39 types can be asked.

## GetCharacter

`int sceConvertKeycodeGetCharacter(uint16 keycode, uint32 state, uint32 type, uint16 *character)`:
the UTF-16 character a key types on `type` in modifier / LED `state`.

The state word (rank 6): the HID modifier byte << 8 (Shift = `state & 0x2200`, right Alt / AltGr
`0x4000`), the LED byte << 16 (Num Lock `0x10000`, Caps Lock `0x20000`), IME mode `0x4000000`,
alternate mode `0x10000000`. On type 4 Ariel ignores the last two, Ctrl, left Alt and GUI.

After the common checks, in this order:

| Case | Answer |
|---|---|
| Num Lock 0x53, the modifiers 0xE0-0xE7, a key code of 0x100 or more; any type and state | 0 |
| any type but 4 | stop: `sceConvertKeycodeGetCharacter: keyboard type N: no source for its layout yet` |
| AltGr held | stop: `sceConvertKeycodeGetCharacter: keyboard type 4, AltGr (state 0x...): no source for the layout's AltGr layer yet` |
| a key code outside the US 104-key keyboard (0x04-0x31, 0x33-0x63, 0x65, 0xE0-0xE7) | stop: `sceConvertKeycodeGetCharacter: key code 0xNN is not on the US 104-key keyboard: no source for its value` |
| Enter 0x28, Escape 0x29, Backspace 0x2A, Tab 0x2B, Delete Forward 0x4C, Keypad Enter 0x58 | stop: `sceConvertKeycodeGetCharacter: key code 0xNN types a control code: no source for what the console returns` |
| any other key of the 104 | `ck_chars[]`'s character, 0 when it has none |

- **Shift** takes the shifted column.
- **Caps Lock** takes the other column only for a letter (Chromium `keyboard_code_conversion.cc:57-60`,
  `DomCodeToUsLayoutDomKey`). That code also ORs 0x20 into every character under Caps Lock before the
  letter test, which would turn `[`, `\`, `]`, `@` and `^` into `{`, `|`, `}`, a backquote and `~`, and
  Shift + Minus's `_` into 0x7F (DEL). Ariel does not take that side effect: it is an artefact of a
  fallback, not a layout rule.
- **Keypad 1-9, 0 and decimal** (0x59-0x63) give 0 with Num Lock off and their digit or point with it
  on, shifted or not (rank 6; the HID Usage Tables name them "Keypad 1 and End" ... "Keypad . and
  Delete", navigation keys without Num Lock).

### Title F's call

Title F's executable (read statically) calls GetCharacter in a loop over key codes 0-0x8F (those its
own table marks, 110 of the 144) with state `0x4000000` (IME mode alone) and the type
GetImeKeyboardType returned (4). On Ariel that answers as state 0. Among the marked keys are 0x28, 0x2A,
0x2B, 0x58 and 0x89, all stops now, so the loop stops at 0x28 (Enter) at the latest whenever it runs.
The function holding the loop is reached through a data pointer (a callback), so whether a normal run
reaches it is not known statically.

## GetImeKeyboardType

`int sceConvertKeycodeGetImeKeyboardType(int32 user, uint32 *type)`: the IME keyboard type of a
user's keyboard setting.

- Null output: INVALID_ADDRESS (rank 6), before the user is looked at.
- Ariel's one user, `ARIEL_INITIAL_USER` (`process.h`): writes 4 and answers 0, whatever the title's
  SDK. The 4 is Ariel's own fact: the user is set to US English (`system_service.c`), 4 is the type
  titles themselves pass, and it is the only type with a table.
- Any other user: stop, `sceConvertKeycodeGetImeKeyboardType: user 0xNN is not Ariel's user: the error
  code has no source`.

## To decide again before Ariel delivers keyboard events

Two groups of stops are safe only while no key event is delivered (`system/libs/ime.c:6`,
`system/libs/keyboard.c:4`): no title can reach them through an event today. No console measurement was
found for either.

- **Key codes 0x00-0x03** (0x00 is an empty key slot, 0x01-0x03 the keyboard's error codes): both
  functions stop. A title that converts every slot of a keyboard report would pass 0x00 for each key
  not held, so the stop would end an ordinary run.
- **Escape 0x29 and Delete Forward 0x4C in GetCharacter**: both stop with the other control-code keys.
  They are ordinary keys to press, and whether the console returns the control code or 0 has no
  source. (GetVirtualKeycode answers both, from the table.)

Title F's loop is not driven by events. If it runs it stops at 0x28, before 0x29 and 0x4C; whether its
table marks any of 0x00-0x03 is not recorded here.

## Test

`system/test_convert_keycode` runs every call in a child process, reads the stop line from a pipe and
compares it whole. It prints its own counts.

- **GetVirtualKeycode** (`vk_faults`): the order of the checks, nothing written on an error; all 256 key
  codes of type 4 against a list taken from Chromium's files and not from the library's header, the
  stops included; past the table; the stop of each of the other 38 types; types 2, 3 and 12 still
  stopping at an old SDK and type 4 not exchanged; every availability rule for a PS5 and a PS4 title;
  the SDK field choice both ways; `cusa` in lower case is a PS5 title; no process parameters.
- **GetCharacter** (`ch_faults`): the order of the checks; letters, digits and punctuation with Shift
  and Caps Lock; the keypad with and without Num Lock; Num Lock and past the table on all 39 types, the
  modifiers; all 256 key codes against a list written by hand, each stop in two states; key codes
  0-0x8F at state `0x4000000` against state 0; AltGr; the other 38 types; availability.
- **GetImeKeyboardType** (`ime_faults`): null output first, Ariel's user at three SDK settings, five
  other users.
- **Control**: 14 defective stand-ins, each of which must show faults. GetVirtualKeycode 5: the US table
  for every type, no availability rule, a key code with no row answered 255, a row outside the 104
  stopped, type 37 with type 38's limits. GetCharacter 8: Caps Lock on every key, the keypad ignoring
  Num Lock, a key outside the 104 answered, a control-code key answered 0, 0x65 taken as outside, 0x32
  taken as inside, AltGr ignored, type 37 with type 38's limits. GetImeKeyboardType 1: every user
  answered 4.

The Y / Z exchange has no check: no type it applies to answers.

## Open

- The console's answers: not measured, for any key code, type or state.
- 38 of 39 types stop: each needs an independent source of its layout under a licence Ariel accepts.
- Type 4's stops (a key code with no row, a key outside the 104, a control-code key, the AltGr layer): a
  console measurement or an independent source decides each.
- The error code for a user other than Ariel's.
- An unmapped output pointer is not detected (Ariel's convention); AnyPS5 5e58891 answers
  INVALID_ADDRESS.
- The event ids 0x101 / 0x102 and their meaning: inferred from the payload's layout, not named by a
  source.
