# libScePad: the behaviour a title sees (clean-room specification)

Status: written 2026-12-22 on `cr-lot4`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of the parts of `system/libs/pad.c` that the audit of 2026-12-22 rates High (derived from a
GPL-2.0-only emulator). This file is the whole input of the implementer of step 2 for that file. It
holds facts only: the interface, observed behaviour with its source and rank, Ariel's internal
contract and the test requirements. Section 7 waits for the main session's decision; sections 3 to 6
are written as if every recommendation of section 7 is taken, and name the item where one applies.

## 0. Rules for the implementer

- Run the cut first, from the repository root, **without opening the script**:
  `bash research/clean-room/cuts/lot4.sh` (it also serves `research/clean-room/lot4.md`; run it once
  for both). It prints file names and counts only and refuses (exit 1, nothing changed) when a file
  is not the one this spec was written for. Tried on a copy 2026-12-22: exit 0, a second run refused.
- Read: this file; `research/clean-room/README.md`; what remains of `system/libs/pad.c`;
  `system/libs/pad_ps5.h`, `pad_control.h`, `process.h`, `frame_ring.h`; `sdk/include/ariel/pad.h`;
  `system/libs/nid_table.c`; `system/test_pad.c`; `system/Makefile`.
- Do **not** read: `private/references/`; `private/license-audit*`; the removed code in any form
  (`git log -p`, `git show`, `git blame`, `git diff` across the cut, an old checkout, another
  worktree's `pad.c`); `research/libScePad-spec.md`, which describes the old code step by step.
- **Choose a structure of your own on purpose.** A rewrite can match the removed code without its
  author having seen it (README, "Lessons"). The reviewer compares shape. The behaviour below is one
  table of open ports plus rules about it; how the table is stored, looked up and split into helpers
  is yours.
- Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 2 a title's own code or
  its calls; 4 a third party's measurement on a console or reading of its firmware, as an emulator's
  notes report it (the console and firmware are named); 5 two emulators that agree (AnyPS5 and
  shadPS4, the latter for the PS4); 6 one emulator alone. "Title runs" are Ariel's own logs of
  titles on the board (484 logs, 2026-11-07 to 2026-12-20): they show what a title passes and that
  it goes on, not what a PS5 answers.
- Nothing here was measured on a PS5 by the project.

## 1. The cut

| Part of `system/libs/pad.c` (lines before the cut) | Lines | State |
|---|---|---|
| port types, special user ids, handle values (40-52) and the library's state but two variables (54, 56-60) | 19 | cut |
| the rest record, the handle rules, Init, Open, Close, GetHandle (116-254) | 139 | cut |
| ReadState, Read (494-559) | 66 | cut |
| controller information (569-603) | 35 | cut |
| motion, light bar, vibration, trigger effect, remote query, device class, the test reset (605-805) | 201 | cut |

460 lines go, 7 marker lines stay. **Kept, Ariel's own**: the error code macros; `g_lock` and
`g_pad`; `ONCE`; `ariel_pad_widen`; the intercepted record; the log of what the title read; the
injected input of `--pad-control`; `ariel_pad_home`, `ariel_pad_report`; `PS5_PAD_DEAD_ZONE`. Nothing
kept changes, except the file's head comment, which must cite this file instead of its old sources.

## 2. Common facts

- **Calls.** SysV x86-64. `ARIEL_CALL` opens every export; `ARIEL_CALL_HOT` for `scePadRead`,
  `scePadReadState`, `scePadSetVibration`, `scePadSetTriggerEffect`, `scePadGetTriggerEffectState`
  and `scePadDeviceClassParseData` (called every frame).
- **Pointers.** A null pointer gets the answer stated; an unmapped one is used as is and the title
  faults (Ariel's convention).
- **Codes** (rank 5 but where noted): INVALID_ARG `0x80920001`, INVALID_HANDLE `0x80920003`,
  ALREADY_OPENED `0x80920004`, NOT_INITIALIZED `0x80920005`, DEVICE_NO_HANDLE `0x80920008`; from the
  user checks INVALID_USER_ID `0x809b0001`, INVALID_PORT_INDEX `0x809b0003` (rank 4, below),
  UNKNOWN_USER `0x809b0081` (a user who is not logged in). Success is 0; Open and GetHandle answer a
  handle, Read a count.
- **Port types** (rank 4 for which are accepted, below): 0 standard; 2 special (an extra
  controller class of the user; Ariel never has one connected); 3 and 4 VR controllers; 16 the
  remote control, for the system user `0xff` only.
- **Users.** Ariel has one user, `ARIEL_INITIAL_USER` (`process.h`, `0x10000000`), the one
  libSceUserService gives titles. Its standard port is the SDK's pad 0.
- **Controller.** No motion sensor, light bar or adaptive trigger output, and the touch pad is not
  reported; vibration has no output yet.

## 3. Handles

What is known:

- A handle is an int32; negative values are errors. A PS4 Pro (firmware 10.71) gives fresh values
  per open; the values themselves are not recorded (rank 4, AnyPS5's note). No PS5 value is known.
- Firmware 13.42's module keeps a table of slots, each with its handle and its port type; a handle
  is valid only while a slot holds it (rank 4, disassembly and a native run, AnyPS5's note on
  `scePadIsValidHandle`).
- On the PS4 Pro (rank 4): a second open of a port that is open answers ALREADY_OPENED, special
  ports included; two logged-in users get independent handles.
- **Every title run by Ariel passes back exactly the handle it was given** (rank 2, the logs): title
  A its standard and its special handle, titles B, D, E and F their standard one. Title A also calls
  `scePadSetVibrationMode(-1, 1)` and goes on after INVALID_HANDLE. None calls anything after
  `scePadClose`.

The rule Ariel implements:

- Each successful Open gives a new positive handle, never given before in this run (P1).
- A handle belongs to one user and one port type until it is closed. After Close every call with it
  answers INVALID_HANDLE, for a standard port too (P2).
- "An accepted handle" below means an open standard or special one. The remote control's handle is
  accepted only by Read, ReadState and Close; every other call answers INVALID_HANDLE for it (rank
  6; no title of the logs opens one).

## 4. The functions

NIDs (unchanged, `nid_table.c`): Init `hv1luiJrqQM`, Open `xk0AcarP3V4`, Close `6ncge5+l5Qs`,
GetHandle `u1GRHp+oWoY`, ReadState `YndgXqQVV7c`, Read `q1cHNfGycLI`, GetControllerInformation
`gjP9-KQzoUk`, SetMotionSensorState `clVvL4ZDntw`, SetTiltCorrectionState `vDLMoJLde8I`,
SetAngularVelocityDeadbandState `r44mAxdSG+U`, SetAngularVelocityBiasCorrectionState `KLmYx9ij2h0`,
ResetOrientation `rIZnR6eSpvk`, SetLightBar `RR4novUEENY`, ResetLightBar `DscD1i9HX1w`, SetVibration
`yFVnOdGxvZY`, SetVibrationMode `W2G-yoyMF5U`, SetTriggerEffect `2JgFB2n9oUM`, GetTriggerEffectState
`znaWI0gpuo8`, IsRemoteController `fCWdlnmB1Ks`, DeviceClassGetExtendedInformation `AcslpN1jHR8`,
DeviceClassParseData `IHPqcbc0zCA` (each name with the prefix `scePad`).

### 4.1 `int scePadInit(void)`

Marks the library initialised; 0, also when called again (rank 5). No device is opened here. Every
title of the logs calls it before its first Open.

### 4.2 `int scePadOpen(int user, int type, int index, const void *param)`

`param` is not read (null in every known call). Whether the console checks initialisation here is
not known (shadPS4 does, AnyPS5 does not); Ariel does not (P5).

What a PS5 answered (rank 4, payloads and a title, AnyPS5's note):

- Firmware 13.60: types 1, 5, 6, 255 and -1, and type 16 for a user other than `0xff`, are refused
  before the user is looked at. User -1: `0x809b0001`, also with index 1. A valid user with index 1:
  `0x809b0003`.
- Firmware 13.40: in an application not entitled to VR controllers, types 3 and 4 answer INVALID_ARG
  before the user and the index are checked.
- Firmware 11.60: type 16 for the system user opens, and closes with 0.

Ariel's rule, in the order a title can observe:

1. A type that is not 0, 2 or (16 with user `0xff`): INVALID_ARG. Types 3 and 4 are among the
   refused, as in an application without VR (P4).
2. User -1: INVALID_USER_ID.
3. `index` not 0: INVALID_PORT_INDEX.
4. For types 0 and 2, a user other than `ARIEL_INITIAL_USER`: UNKNOWN_USER (P3).
5. That user's port of that type already open: ALREADY_OPENED (rank 4, PS4 Pro, types 0 and 2; rank 6
   for type 16, P7).
6. Else the port is open and its new handle is the answer.

The order of 3 and 4 against each other is not measured (Ariel's choice). The first successful
standard Open also opens the SDK's pad with `ariel_pad_open(0)`, once per process, kept in `g_pad`
through Close and later opens; with no controller connected it still succeeds, and one line says
whether one is connected. A null result there (no memory) answers `0x809200ff` (rank 6, shadPS4's
name FATAL; never seen).

Titles: A and F open types 0 then 2; F also 3 and 4, and goes on after both refusals; D and E open
type 0. **Title B opens type 0 again thousands of times in a run** (up to 16,095), is answered
ALREADY_OPENED, then calls `scePadGetHandle` and reads: it plays normally. So the answer stays, and
the log must not take a line per refusal (P8).

### 4.3 `int scePadClose(int handle)`

An open handle of any of the three kinds: its port is closed, 0. Anything else, a second Close
included: INVALID_HANDLE (rank 5). The SDK's pad stays open.

### 4.4 `int scePadGetHandle(int user, int type, int index)`

The handle of that user's open port of that type (the value Open gave). DEVICE_NO_HANDLE when it is
not open, was closed, or the arguments name no port (another user, -1, another type, `index` not 0):
rank 4 (PS4 Pro) and rank 5. Title B calls it after each refused Open.

### 4.5 `int scePadReadState(int handle, struct ps5_pad_data *data)`

Order (rank 4: firmware 13.42's module, disassembly, AnyPS5's note; P6):

1. `data` null: INVALID_ARG.
2. The whole 120-byte record is set to the **default record**: zero, but the four sticks `0x80`,
   orientation w 1.0 and acceleration y 1.0. The errors of steps 3 and 4 leave it so.
3. Before Init: NOT_INITIALIZED.
4. A handle that is not open (standard, special or remote): INVALID_HANDLE.
5. Else the record of the port, and 0:
   - **standard**: the latest state (4.7);
   - **special**: the default record, `connected` false (rank 4, PS4 Pro with no special controller);
   - **remote**: every byte 0 (rank 6).

### 4.6 `int scePadRead(int handle, struct ps5_pad_data *data, int num)`

Order (the arguments before the handle and the limit 64: rank 5; initialisation first: rank 6; P6):
before Init NOT_INITIALIZED; `data` null, `num` below 1 or above 64 INVALID_ARG; a handle that is
not open INVALID_HANDLE. Nothing is written on an error.

- Standard: up to `num` records not read yet, oldest first; the latest state as one record when none
  is queued. The count is the answer, so it is at least 1. Records past the count are not touched.
- Special and remote: one record as in 4.5; the answer is 1.

- Standard, `num` 1 (2026-12-28): the **newest** record not read yet, and the older ones are used up.
  **Deduced, not measured on a console.** The sources differ: shadPS4 (`4788f0b` and `8317cf4`,
  `GameController::ReadStates`) answers a `num` of 1 with the latest state, but keeps its queue and
  says that a mix of the two kinds of read is not tested; AnyPS5 and Kyty give the oldest. What title D
  does (rank 2): it reads one record at a steady 39.9 a second, whatever its frame rate (records 1 to
  23652 over 592.8 s of one play). From that: oldest first puts it up to 64 records, 1.6 s, behind any
  controller that reports faster, and it would be so on a console that answered the oldest. On the
  board a stick's turn reached it stretched over seconds, and the author felt commands about 1 s late.
  Using up the older ones is Ariel's choice: a later read must not go back in time.
  The cost: a press and its release that both fall between two reads (25 ms for title D, more if its
  reads pause) are never seen; oldest first gave them late. The same holds for --pad-control's
  `hold` / `release` and `stick` changes shorter than that; `press` waits for its read.

Titles pass 64 (A and others) or 1 (D); none passes more.

### 4.7 The standard port's records (Ariel's internal contract with the kept code)

All of it under `g_lock`:

- The SDK's pad is always read (`ariel_pad_read_state`, or `ariel_pad_read` with at most
  `ARIEL_PAD_QUEUE_MAX` records), even when its result is then replaced: that drains the device and
  keeps its PS button reaching `ariel_pad_home`.
- When `inject_on()`, the injected input replaces the result: `g_inj.cur` with its sequence number
  `g_inj.cur_seq` for ReadState, `inject_pop` for Read.
- Each record goes through `ariel_pad_widen` with `ariel_process_start_us()`.
- While `intercepted()`, each widened record goes through `intercept` and is **not** noted: it does
  not count as read by the title.
- Otherwise each record is given to `note`, and then, when it was injected, its sequence number to
  `inject_read`, in that order (`inject_read` stores the count `note` just advanced).
- A disconnected controller: the SDK's rest values with `connected` false. What the console returns
  there is not measured.

### 4.8 `int scePadGetControllerInformation(int handle, struct ps5_pad_controller_info *info)`

Not an accepted handle: INVALID_HANDLE; then `info` null: INVALID_ARG (rank 6 for the order). Else
all 28 bytes are written (title A keeps the next record 28 bytes later, rank 2) and 0:

- special: every byte 0 (rank 4, PS4 Pro);
- standard: `connected` and `connected_count` from `ariel_pad_get_info`, or true and 1 while
  `inject_on()`; both dead zones `PS5_PAD_DEAD_ZONE` (13, rank 4, a PS5 on 13.40; title E divides by
  it, see the kept comment); connection type 0 (local); device class 0 (standard); touch pad
  density and resolution 0 (P9); the 8 reserved bytes 0.

A test build with `PAD_CONTROL_MUTATION == 6` gives the SDK's own dead zones instead: `system/Makefile`
builds it and requires `test_pad` to fail on it. **Write it again**; without it that control passes
unseen.

### 4.9 The settings with no device behind them

- `scePadSetMotionSensorState(int, bool)`, `scePadSetTiltCorrectionState(int, bool)`,
  `scePadSetAngularVelocityDeadbandState(int, bool)`,
  `scePadSetAngularVelocityBiasCorrectionState(int, bool)` (the last one's arguments are inferred; title
  C passes a handle and a bool), `scePadResetOrientation(int)`, `scePadResetLightBar(int)`: not an
  accepted handle INVALID_HANDLE, else 0 with no effect.
- `scePadSetLightBar(int handle, const uint8_t *rgb)`: the handle, then null INVALID_ARG (rank 5);
  0. shadPS4 also refuses a colour with all three parts below 13 (`0x80920006`, PS4, rank 6): not
  taken, the PS5 has no source for it.
- `scePadSetVibration(int handle, const uint8_t *motors)` (`motors[0]` large, `motors[1]` small): the
  handle, then null INVALID_ARG (rank 5); 0. No output exists and nothing reads the values, so they
  need not be kept.

Each of these prints its `ONCE` line on the first success **on a standard handle**. The old file
also printed "kept" for a vibration on a special handle, which was not true
(`docs/REVIEW-2026-11-12/audits-c4-c6.md`).

### 4.10 `int scePadSetVibrationMode(int handle, int mode)`

Measured on a PS5, firmware 13.60 (rank 4): before Init NOT_INITIALIZED; then a mode of 0 or below
INVALID_ARG, before the handle; then a bad handle INVALID_HANDLE for any higher mode. On an accepted
handle modes 1 to 5 answer 0 and above 5 INVALID_ARG (rank 6; not measured). Titles pass 1
(A), 1 and 3 (B) and 5 (D). No effect.

### 4.11 `int scePadSetTriggerEffect(int handle, const uint8_t *param)`

`param` is 120 bytes: a mask byte at 0 (`0x1` left, `0x2` right), the left command at 8 and the right
one at 64, 56 bytes each, each starting with a 32-bit mode. All of it rank 6. The handle; `param`
null INVALID_ARG; on a special handle 0 without looking further; a mask bit other than those two
INVALID_ARG; a command **the mask selects** with a mode above 6 INVALID_ARG; else 0, no effect
(`ONCE`). A command the mask does not select may hold anything: two retail titles leave it
uninitialised (rank 2 through AnyPS5's note).

### 4.12 The queries

- `scePadGetTriggerEffectState(int handle, int32_t *state)`: before Init NOT_INITIALIZED; the handle;
  null INVALID_ARG; else two int32 of 0, and 0 (rank 6). Title F calls it.
- `scePadIsRemoteController(int handle, bool *remote)`: the handle; null INVALID_ARG; else false, 0
  (rank 6; the signature from a title's call).
- `scePadDeviceClassGetExtendedInformation(int handle, struct ps5_pad_device_class_ext_info *info)`:
  the handle; null INVALID_ARG; else the 20 bytes zeroed, the class 0 for a standard handle and -1
  for a special one (rank 4, PS4 Pro), 0. Title A calls it on both.
- `scePadDeviceClassParseData(int handle, const struct ps5_pad_data *data, struct
  ps5_pad_device_class_data *out)`: the handle; either pointer null INVALID_ARG; else the 24 bytes
  zeroed and, for a standard handle, `data_valid` equal to `data->connected`; 0 (rank 6).

## 5. Constants and internal contract

**From a console or two sources**: the codes, the port types, the user `0xff`, the 64 records, the
layouts of `pad_ps5.h`, the dead zone 13.

**The emulator's own choices in the old file, dropped or decided in section 7**: the standard
handle equal to 1 plus a port number, the special handles counted from a base, a fixed remote
handle, sixteen special slots (P1); a closed standard handle that setters still accept (P2);
INVALID_ARG for another user's standard port, and a special port for any user id (P3); a remote port
that opens again while open (P7).

**Contract with other files**

- Exports: the 21 `scePad*` functions, bound by name in `nid_table.c`; `ariel_pad_widen` and
  `void ariel_pad_lib_reset(void)` (`pad_ps5.h`); the calls of `pad_control.h` that `pad_control.c`
  makes, all in the kept part. `ariel_pad_lib_reset` was cut and must exist: back to the state before
  `scePadInit` with no port open, the SDK's pad kept. Nothing calls it today.
- `g_pad` is null until the first standard Open: the kept `ariel_pad_home` tests it. `g_lock`
  protects it, the library's state and the kept `g_seen` / `g_inj`.
- `mouse.c`, `keyboard.c` and `system_gesture.c` share no state with `pad.c`; they keep their own
  handles. The launcher uses the SDK's pad directly, not this file.
- Log lines other tools or people read, kept in form: `[pad] SDK pad open: ...` and
  `[pad] open user <hex> type <n> -> <hex>`.
- Build: `test_pad` links `pad.c`, `pad_control.c`, `mouse.c`, `keyboard.c` and the SDK; ten builds
  with `PAD_CONTROL_MUTATION` 1 to 10 (6 is in the part to write). New controls take new numbers.

## 6. Tests (`system/test_pad.c`)

The `pc_*` and `--pad-script` groups, the widening, the overlay and the mouse / keyboard checks stand
unchanged. In the group `api`, these checks pin the old choices and are rewritten:

- the literal handles of the standard, special and remote ports: positive, all different, equal to
  what GetHandle answers;
- another user's Open: UNKNOWN_USER;
- "a closed handle stays known": INVALID_HANDLE for the setters, both reads and a second Close;
- the reopen: a handle different from the first. `PC_H`, a literal used by the later groups, becomes
  the handle that reopen gave; run alone, those groups still take `api` first (`system/Makefile`);
- its comments that cite another project's order.

To add:

- ReadState: null before everything; before Init and on a bad handle the code **and** the default
  record left in the 120 bytes; a guard after byte 119.
- Read: before Init; null data, 0, -1 and 65 with a bad handle all INVALID_ARG; 64 accepted; nothing
  written on an error.
- Open: each refused type with user -1 (the type first), types 3 and 4 with user -1 and index 1;
  user -1 with index 1 (the user first); a special port of another user; each port opened twice;
  reopened after Close; the remote port's second Open.
- GetHandle before Open, after Close, with another user, type and index.
- The special handle on every function; the remote handle refused by every function but three.
- The 28, 20 and 24 byte records with a guard after each; `data_valid` with `connected` true and
  false.
- SetVibrationMode's three measured steps, modes 1 to 5 and 6; the trigger mask with garbage in the
  unselected command on each side, a selected mode 6 and 7.
- The log: many refused opens give a bounded number of `[pad] open` lines for each error code.

**Real mutants** (a build of the library with one defect, required to fail by name, as the existing
ones; an assertion that fails whenever the main check passes is not a control): a closed handle
still accepted; a handle value given twice; ReadState checking the handle before writing the
defaults; Read checking the handle before its arguments; ALREADY_OPENED not answered; the trigger
check reading an unselected command. Mutant 6 must still fail.

## 7. To decide (recommendation first)

- **P1. Handle values.** No console value is known; the PS4 Pro gives fresh values. **Recommend a
  counter for the whole run, starting at 1**, never reused, for all port types. The first standard
  handle stays 1 in every known title (each opens type 0 first). Changes: titles A and F see 2 for
  the special port instead of `0x20`; a reopen gives a new value. A only passes it back; F never
  uses it. Risk low; one short run of A settles it.
- **P2. A closed standard handle.** The old file kept it valid for everything (rank 6). Firmware
  13.42's slot table and shadPS4 say it is not. **Recommend INVALID_HANDLE.** No title in the logs
  uses a handle after Close.
- **P3. Another user.** The old file: INVALID_ARG for the standard port, a working special port for
  any user id. shadPS4 answers `0x809b0081` for both, and a PS5 (12.40) answers it in sceKeyboardOpen
  for a user not logged in (`misc.md` K2, already taken). **Recommend `0x809b0081` for both.** No
  title in the logs asks for another user.
- **P4. Types 3 and 4.** Two PS5 readings: refused before the user check (13.40, an application
  without VR), or after it (13.60, a payload). **Recommend the first**: Ariel has no VR and its
  titles are applications. Only user -1 with type 3 or 4 changes. Title F gets INVALID_ARG as
  before.
- **P5. Initialisation in Open and GetHandle.** shadPS4 checks it first, AnyPS5 does not, no
  console source. **Recommend no check**, as today, recorded as open. Every title calls Init first.
- **P6. The order in the two reads.** The old file checked the handle first, had no initialisation
  check, and cut a `num` above 64 to 64. **Recommend the orders of 4.5 and 4.6** (rank 4 for
  ReadState, rank 5 / 6 for Read). Visible only on errors; an error of ReadState now leaves the
  default record. No title in the logs makes one of these errors.
- **P7. The remote port opened twice.** **Recommend ALREADY_OPENED**, as the other ports (shadPS4,
  rank 6). No title in the logs opens it.
- **P8. The log of refused opens.** **One line per successful Open and only the first 8 refusals with
  each error code**, the eighth saying that the later ones with that code are not logged. Title B
  wrote up to 16,095 lines in a run. The bound is per code (changed 2026-12-22 after the review; it
  was one for all refusals) because title B's ALREADY_OPENED used the whole of it at once, and a
  later refusal for another reason was then never seen. Not visible to a title.
- **P9. The touch pad in the controller information.** A PS5 reports 1920 x 1080 at 44.86 (rank 4,
  13.40, the same measurement as the dead zones); Ariel reports 0. Title F divides 1 by it,
  harmlessly today. **Recommend keeping 0 in this step** and treating the change as its own small
  step afterwards: it is not derived code, and it needs title A's and F's use checked.

**Decided 2026-12-22 (main session, under the author's "Prossiga" for approach A):** P1 to P9 as recommended. The commit lists every one a title can see (P1, P2, P3, P6, P7). P1 waits for one short run of title A, and the whole file for the author's pad batch on the board, before the release.
