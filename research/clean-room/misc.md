# Small libraries (gesture, web browser dialog, app content, audio in, game update, keyboard, mouse, system service's registry values): the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of the files the read-only audit of 2026-12-08 rates in its rows 8, 26, 27, 34, 35, 36 and 41 and
its data item on `system_service.c` (a close paraphrase of, or data taken from, a GPL-2.0-only
emulator). libSceIme (row 8) is specified in `research/clean-room/misc-ime.md`; sections 0 and 1
here apply to it too. This file is the whole input of the implementer of step 2 for the other
libraries. It holds facts only: the title-visible interface, observed behaviour with its source and
rank, Ariel's internal contract, and the requirements in the tests. Nothing here describes how
another implementation is built.

## 0. Rules for the implementer

- Run the cut first, from the repository root, **without opening the script**:
  `bash research/clean-room/cuts/misc.sh`. It prints only file names and line counts. It refuses
  (exit 1, nothing changed) when any of its ten files changed since this spec was written; then ask
  the main session. Tried on a copy 2026-12-21: exit 0, a second run refused.
- Read: this file and `research/clean-room/misc-ime.md`; `research/clean-room/README.md`; Ariel's own
  headers (`system/libs/process.h`, `system/libs/pad_ps5.h`, `system/libs/dialog_page.h`,
  `system/libs/dialog_share.h`); what remains of `system/libs/app_content.c` and
  `system/libs/system_service.c` after the cut; `system/libs/ime_dialog.c` (the dialog page's
  runtime side); `sdk/PROPOSAL-ime-dialog-channel.md` (Ariel's own channel); `shell/launcher/dialog_host.h`
  (the launcher's side, read only); `system/libs/nid_table.c`; `system/Makefile`; the tests named in
  section 6 (for `system/test_ime_panel.c`, see misc-ime.md section 7, I4); Unicode's definition of
  UTF-16; POSIX `clock_nanosleep`.
- Do **not** read: `private/references/` (AnyPS5 and shadPS4 are GPL-2.0; Kyty and prosper are
  evidence for the spec writer only); `private/license-audit-20261208/`; the removed code in any
  form (`git log -p`, `git show`, `git blame`, `git diff` or an old checkout of any of the ten files
  the cut touches); and Ariel's older notes that describe the old code step by step:
  `research/libSceIme-spec.md`, `research/libSceSystemGesture-spec.md`,
  `research/libSceWebBrowserDialog-spec.md`, `research/libSceAppContent-spec.md`,
  `research/libSceAudioIn-spec.md`, `research/libSceGameUpdate-spec.md`,
  `research/libSceMouse-stub.md`.
- Where a fact below is cited to an emulator or a third party, it is restated here so the source
  is not needed. Ranks are those of `docs/PS5-ALIGNMENT.md`, "When the sources disagree": 4 a third
  party's measurement on a PS5 or reading of PS5 firmware, as an emulator's notes report it; 5 two
  emulators that agree (AnyPS5 with shadPS4, a PS4 emulator with the same library names and NIDs),
  or an emulator and a title's own code that agree; 6 one emulator alone.
- Nothing in this file was measured by the project on a PS5 or on the board.
- Every export begins with `ARIEL_CALL`, or `ARIEL_CALL_HOT` for calls a title makes every frame
  (named below). A null pointer gets the answer stated; a non-null unmapped pointer is used as is
  and the title faults (Ariel's convention; the emulators' answers for unreadable memory are their
  host-safety fallbacks). State shared between threads is protected (implementer's choice how).
- A behaviour changed from the old file is listed in the step's commit, with the decision of
  section 7 that changed it.

## 1. The cut (`research/clean-room/cuts/misc.sh`)

| File | What goes | Then |
|---|---|---|
| `system/libs/ime.c` | the whole file (772 lines) | written again from misc-ime.md |
| `system/libs/system_gesture.c` | the whole file (236) | section 3.1 |
| `system/libs/web_browser_dialog.c` | the whole file (238) | section 3.2 |
| `system/test_web_browser_dialog.c` | the whole file (296) | written again from section 3.2 and section 6 |
| `system/libs/audio_in.c` | the whole file (168) | section 3.4 |
| `system/libs/game_update.c` | the whole file (166) | section 3.5 |
| `system/libs/keyboard.c` | the whole file (122) | section 3.6 |
| `system/libs/mouse.c` | the whole file (116) | section 3.7 |
| `system/libs/app_content.c` | `sceAppContentInitialize` (23 lines; one marker line stays) | section 3.3 |
| `system/libs/system_service.c` | the registry-value table and its comment (8 lines; one marker line stays) | section 3.8 |

An emptied file is written from scratch, keeping its name and the first line
`// SPDX-License-Identifier: MIT`. In the two partly cut files, nothing outside the marker line
and the places named in section 3 changes.

## 2. Common facts

- **Calling convention.** SysV x86-64; every function is reached from title code through
  `system/libs/nid_table.c` (declared there as `void name(void)`; names and NIDs must not change).
- **Initial user.** Ariel's one user is `ARIEL_INITIAL_USER` (`process.h`, `0x10000000`).

## 3. The libraries

### 3.1 libSceSystemGesture (`system_gesture.c`; title F)

Functions and NIDs: `sceSystemGestureInitializePrimitiveTouchRecognizer` `3pcAvmwKCvM`,
`FinalizePrimitiveTouchRecognizer` `3QYCmMlOlCY`, `Open` `qpo-mEOwje0`, `Close` `j4yXIA2jJ68`,
`CreateTouchRecognizer` `FWF8zkhr854`, `UpdatePrimitiveTouchRecognizer` `GgFMb22sbbI`,
`GetPrimitiveTouchEvents` `L8YmemOeSNY`, `UpdateTouchRecognizer` `j4h82CQWENo`, `GetTouchEvents`
`fLTseA7XiWY` (each NID is its name hashed, `system/check_nids.py`). `ARIEL_CALL_HOT` for the four
Update / Get calls.

Facts. Codes: INVALID_ARGUMENT `0x80890001`, NOT_INITIALIZED `0x80890003`, INVALID_HANDLE
`0x80890006`; a library-wide initialized flag; a table of **8** open handles (rank 4: firmware
11.00's `libSceSystemGesture.sprx` read statically for one function, as AnyPS5's note reports;
their use in these nine functions is rank 6). The table full: `0x8089000A` (rank 6, section 7 G2).
Ariel's pad reports no touch pad (`touch_num` always 0, `research/libScePad-spec.md`), so no
touch ever reaches the library. **Title F** (its `eboot.bin`, read statically 2026-12-05): calls
Initialize with one argument, 0; `Open(0, NULL)`, tolerating a negative result; eight
`CreateTouchRecognizer` on 2888-byte buffers with types 1, 1, 1, 2, 4, 8, 0x10, 0x20, a null
rectangle and sometimes a small parameter block; each frame a 24-byte TouchPadData with report
number 1 to UpdatePrimitive, `GetPrimitiveTouchEvents(h, buf, 4, &n)` (80-byte events),
`UpdateTouchRecognizer` and `GetTouchEvents(h, rec, buf, 16, &n)` (168-byte events); it tests each
result only for `< 0` and presets each count to 0.

Layouts: **SceSystemGestureTouchPadData**, 24 bytes: pad handle int32 +0, report number int32 +4,
a pointer to the title's ScePadData (`struct ps5_pad_data`, 120 bytes, `pad_ps5.h`) +8, 8 reserved
bytes +16 (AnyPS5 and title F's frame agree, rank 5). **The recognizer**: a 2888-byte buffer of the
title's (AnyPS5's size and title F's stride, rank 5); the console's contents have no source and the
title never reads them.

Behaviour (rank 6 for every order below; AnyPS5 alone):

- `int InitializePrimitiveTouchRecognizer(const void *param)`: a non-null `param` is a named stop
  (no source gives its type). Else the flag is set; 0, also when already set.
- `int FinalizePrimitiveTouchRecognizer(void)`: the flag is cleared; 0, also before Initialize. Open
  handles stay open and work again after the next Initialize.
- `int Open(int32_t input_type, const void *param)`: flag clear: NOT_INITIALIZED; `input_type` not 0
  or `param` not null: INVALID_ARGUMENT; all 8 open: `0x8089000A`; else a new **positive** handle
  (section 7 G1), returned.
- `int Close(int32_t handle)`: flag clear: NOT_INITIALIZED; `handle` not open: INVALID_HANDLE
  (0, -1, 9, a closed handle and any other value); else closed, 0.
- `int CreateTouchRecognizer(int32_t handle, void *rec, int32_t type, const void *rect, const void *param)`:
  flag clear; then the handle; then `rec` null: INVALID_ARGUMENT; then a `type` that is not one of
  the single bits 0x1, 0x2, 0x4, 0x8, 0x10, 0x20 is a named stop (no source names the types; AnyPS5
  does not check them). Else the 2888 bytes are written: Ariel's own state in at most the first 12
  bytes, every other byte 0, nothing past byte 2887; 0. `rect` and `param` are not read or kept.
- `int UpdatePrimitiveTouchRecognizer(int32_t handle, const SceSystemGestureTouchPadData *in)`: flag
  clear; then `in` null or its pad data pointer null: INVALID_ARGUMENT (before the handle); then
  the handle; then a report number outside 0..1: INVALID_ARGUMENT. Report number 0: nothing is
  read from the pad data. Report number 1 with a touch count (`touch_num`) above 0 is a named stop
  (no touch can arrive from Ariel's pad; the tracking has no adopted source). The pad handle and
  the reserved bytes are not read. 0.
- `int GetPrimitiveTouchEvents(int32_t handle, void *buf, uint32_t capacity, uint32_t *count)`: flag
  clear; then `buf` null, `capacity` 0 or `count` null: INVALID_ARGUMENT (before the handle); then
  the handle. Else `*count` = 0, `buf` not written, 0. On every error `*count` is untouched.
- `int UpdateTouchRecognizer(int32_t handle, void *rec)`: flag clear; the handle; `rec` null:
  INVALID_ARGUMENT; else 0.
- `int GetTouchEvents(int32_t handle, const void *rec, void *buf, uint32_t capacity, uint32_t *count)`:
  flag clear; the handle; `count` null: INVALID_ARGUMENT; then `rec` null, `buf` null or
  `capacity` 0 is a named stop (AnyPS5 does not check them: silence). Else `*count` = 0, `buf` not
  written, 0.

### 3.2 libSceWebBrowserDialog (`web_browser_dialog.c`; title E)

Functions and NIDs: `sceWebBrowserDialogInitialize` `jqb7HntFQFc`, `Open` `FraP7debcdg`,
`OpenForPredeterminedContent` `O7dIZQrwVFY`, `UpdateStatus` `h1dR-t5ISgg`, `GetStatus`
`CFTG6a8TjOU`, `GetResult` `vCaW0fgVQmc`, `Close` `PSK+Eik919Q`, `Terminate` `ocHtyBwHfys`.
`ARIEL_CALL_HOT` for the two status calls.

The model: class C (`research/import-coverage/table.md`, approved 2026-11-13): no browser is drawn;
every dialog the title opens finishes at once and its result is "cancelled by the user". Nothing
answers success with a page shown.

Facts. Status values NONE 0, INITIALIZED 1, RUNNING 2, FINISHED 3; result USER_CANCELED 1. Codes:
NOT_INITIALIZED `0x80B80003`, ALREADY_INITIALIZED `0x80B80004`, NOT_FINISHED `0x80B80005`,
PARAMETER `0x80B8000A`, NOT_RUNNING `0x80B8000B`, ARG_NULL `0x80B8000D` (rank 5: AnyPS5 and
shadPS4's common dialog codes agree); BUSY `0x80B80007` (rank 6; section 7 W3). Every behaviour
below: rank 6 (AnyPS5 alone; shadPS4's functions take no arguments and check nothing).

Layouts (rank 6): **SceWebBrowserDialogResult**, 256 bytes: `result` int32 +0, 4 padding bytes,
`extended` pointer +8, 240 reserved bytes +16. **ExtendedResult**, 2096 bytes: `size` u64 +0, `type`
u32 +8, `content` 2048 bytes +12, `reserved0` 4 bytes +2060, `extended_content` pointer +2064,
`extended_capacity` u32 +2072, `reserved1` 20 bytes +2076. **AllowList**, 424 bytes: `size` u64 +0,
20 address pointers +8, 256 reserved bytes +168. The open parameter's layout has no public source.

One library-wide status, starting at NONE, changed atomically:

- `int Initialize(void)`: NONE becomes INITIALIZED, 0; any other status: ALREADY_INITIALIZED.
- `int Terminate(void)`: INITIALIZED or FINISHED becomes NONE, 0; NONE: NOT_INITIALIZED; RUNNING:
  BUSY.
- `int Close(void)`: NONE: NOT_INITIALIZED; any status but RUNNING: NOT_RUNNING; RUNNING becomes
  FINISHED, 0.
- `int GetStatus(void)` and `int UpdateStatus(void)`: the status.
- `int Open(const void *param)`: NONE: NOT_INITIALIZED; RUNNING: BUSY; `param` null: ARG_NULL. Else
  the first byte of `param` is read (an unmapped parameter faults rather than succeeding), the
  status becomes FINISHED, 0, also when it already was FINISHED.
- `int OpenForPredeterminedContent(const void *param, const void *allow_list)`, in this order:
  NONE: NOT_INITIALIZED; `allow_list` null: ARG_NULL; its `size` not 424: PARAMETER; any non-null
  address among the 20 that is empty or 256 characters or longer (at most 256 bytes are looked at):
  PARAMETER; no non-null address at all, or any reserved byte not 0: PARAMETER; `param` null:
  ARG_NULL. Else the first byte of `param` is read and, the status being FINISHED or INITIALIZED,
  it becomes FINISHED, 0. RUNNING answers BUSY (where in this order: section 7 W1). The addresses
  are only checked, never used.
- `int GetResult(void *result)`: the argument before the status: `result` null: ARG_NULL; a reserved
  byte not 0: PARAMETER; `extended` not null and its `size` not 2096, or a byte of its `reserved0`
  or `reserved1` not 0: PARAMETER; then NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED. Else only
  the 4 bytes of `result` are written, with USER_CANCELED (not the padding, not `extended`, not the
  extended result), 0.

Not modelled (title E imports neither): the open flag that only SetCookie / ResetCookie read.

### 3.3 libSceAppContent: `sceAppContentInitialize` only (`app_content.c`)

`int sceAppContentInitialize(const SceAppContentInitParam *init, SceAppContentBootParam *boot)`,
NID `R9lA82OraNs`. Records (in the file, kept): the init parameter, 32 reserved bytes; the boot
parameter, 40 bytes: 4 reserved +0, `attr` u32 +4, 32 reserved +8. Codes (in the file): PARAMETER
`0x80D90002`, BUSY `0x80D90003`.

- **The SDK gate.** When the title's PS5 SDK version is `0x01500000` or above, in this order:
  already initialized: BUSY; `init` or `boot` null: PARAMETER; a byte of `init`'s 32 reserved bytes,
  of `boot`'s first 4 or of its last 32 not 0: PARAMETER. (Rank 5 for BUSY from SDK 1.50: AnyPS5 and
  shadPS4 agree; rank 6 for the rest, AnyPS5 alone, described by its note as recovered from the
  module.) Ariel reads the version at `PT_SCE_PROCPARAM` +0x14, the PS5 SDK version
  (`research/libkernel-spec/time_process.md`); AnyPS5 reads the PS4 field at +0x10; for both
  reference titles both fields are above the gate. The file keeps its function that reads it.
- At any SDK: `boot` null: PARAMETER (also below the gate, where `init` may be null and a second
  call succeeds again).
- Success: the 40 bytes of `boot` are zeroed (no boot attribute is modelled), the library is
  initialized, 0. The other functions of the file read the same initialized flag under the file's
  existing lock: set it under that lock.

### 3.4 libSceAudioIn (`audio_in.c`; titles H and E)

Functions and NIDs: `sceAudioInOpen` `5NE8Sjc7VC8`, `sceAudioInInput` `LozEOU8+anM`,
`sceAudioInGetSilentState` `BohEAQ7DlUE`, `sceAudioInClose` `Jh6WbHhnI68`, `sceAudioInAsyncOpen`
`3YQ1qY5ePUk`. `ARIEL_CALL_HOT` for Input and GetSilentState.

The model: the board has no microphone (a known deviation, `docs/PS5-ALIGNMENT.md`). A port opens as
on a console with none plugged in: its silent state reads 1 (no device), each input waits one
block of time and hands back silence. Class B.

Codes (rank 5: AnyPS5 and shadPS4 agree): INVALID_HANDLE `0x80260101`, INVALID_SIZE `0x80260102`,
INVALID_FREQ `0x80260103`, INVALID_TYPE `0x80260104`, INVALID_PARAM `0x80260106`, PORT_FULL
`0x80260107`, `0x80260109` (shadPS4's NOT_OPENED, AnyPS5's INVALID_STATE), BUSY `0x8026010A`;
silent state DEVICE_NONE 1 (rank 6).

The answers below follow the recommendation of section 7 AI1 (the 4.03 module as AnyPS5's later
note reads it, rank 4); AI1 also describes the old answers, which the main session may keep.

- **Ports**: 8. A port's handle is `0x30000000` plus its index 0..7 (rank 4). Which free index a new
  port takes: implementer's choice (no source states the console's).
- `int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param)`,
  in this order (rank 4): `len` not 128 or 256: INVALID_SIZE; `freq` not 48000 or 16000:
  INVALID_FREQ; `type` above 5: INVALID_TYPE; `index` not 0: INVALID_PARAM; the format `param`
  invalid: INVALID_PARAM; no free port: PORT_FULL. The user is not checked. The format: its low 4
  bits are the channels code (0 and 1 mono, 2 stereo, above 2 invalid), its bits 4..7 the encoding
  (0 signed 16-bit, 0x10 32-bit float, anything else invalid); higher bits are not looked at
  (rank 4). Bytes per frame: 2 for 16-bit mono, 4 for 16-bit stereo and float mono, 8 for float
  stereo. On success the port's handle.
- `int sceAudioInAsyncOpen(...)`, the same arguments: `freq` not 48000: INVALID_FREQ; then `len` not
  128: INVALID_SIZE (rank 4, "the PS5 wrapper validation"); then Open's rules and one of the same 8
  ports. Nothing asynchronous is modelled (no microphone, nothing to capture). Title E's
  `libfmod.prx` calls it with type 0 or 1, index 0, 128, 48000, format 2 and treats a negative
  result as FMOD's own error (static read, rank 5 with AnyPS5's note on another title's libfmod).
- **The handle rule** (Input, GetSilentState, Close; rank 4): a handle whose bits 24..30 are not
  `0x30`, or whose low byte is 8 or more: INVALID_HANDLE; a well-formed handle of a port that is not
  open: `0x80260109`.
- `int sceAudioInInput(int handle, void *dest)`: the handle rule; a port already inside an Input
  (another thread): BUSY; `dest` null: 0, and the port's pacing starts over (rank 6). Else the call
  returns at the port's next block time, `dest` receives `len` frames of zeros (`len` x bytes per
  frame), and the answer is `len`. Block times: one block lasts `len / freq` seconds; a block
  starts when the previous one ended, or now if that time is past (rank 6, AnyPS5's model of a
  capture device's pace; how the wait is done is the implementer's choice, the lock not held while
  waiting).
- `int sceAudioInGetSilentState(int handle)`: the handle rule; else 1.
- `int sceAudioInClose(int handle)`: the handle rule; a port inside an Input: BUSY; else the port is
  freed, 0.

### 3.5 libSceGameUpdate (`game_update.c`; title A's `PSN.prx`)

Functions and NIDs: `sceGameUpdateInitialize` `YJtKLttI9fM`, `Terminate` `NSH-C-OmoNI`,
`CreateRequest` `UvcvKaFvupA`, `DeleteRequest` `bcCyjHN5sn0`, `Check` `LYVV9z8+owM`,
`GetAddcontLatestVersion` `0g0+Oq9xcI0`.

The model: the NP is offline (the author's decision, 2026-11-07), so no update is ever found. A
check then answers as the module does for the service code `0x80412883` (rank 6, AnyPS5's note):
"no update".

Codes (rank 6): NOT_INITIALIZED `0x80412801`, ALREADY_INITIALIZED `0x80412802`, INVALID_ARGUMENT
`0x80412803`, INVALID_SIZE `0x80412804`, REQUEST_NOT_FOUND `0x80412805`, TOO_MANY_REQUESTS
`0x80412806`, ABORTED `0x80412807`. **Requests**: 8 slots, ids from `0x20000000`, a ninth refused
with `0x80412806` (rank 4: prosper's reading of the PS5 3.20 `libSceGameUpdate.sprx`, as AnyPS5's
note reports). Layouts (rank 6), each 0x30 bytes with a 64-bit `size` first: the check parameter
(`option` u32 +8, nine reserved u32 +12); the check result (`found` u8 +8, `addcont_found` u8 +9,
`content_version` 11 chars +12, reserved); the add-on version info (`found` u8 +8,
`content_version` 11 chars +9, reserved). Three disassembled titles fill parameter and result with
`size` 0x30, option 0 and zeros, and read only `found` (AnyPS5's note, rank 4 as a title report).

- `int Initialize(void)`: already initialized: ALREADY_INITIALIZED (the library stays initialized);
  else 0.
- `int Terminate(void)`: not initialized: NOT_INITIALIZED; else every request is dropped and the
  library is no longer initialized, 0.
- `int CreateRequest(void)`: not initialized: NOT_INITIALIZED; all 8 slots used:
  TOO_MANY_REQUESTS; else a new id, returned. Ids: each new id is the one after the last id handed
  out, skipping ids still in use, wrapping from `0x2FFFFFFF` back to `0x20000000` (the wrap: rank 6;
  a freed id is not handed out again at once: the eight ids `0x20000000..0x20000007`, then one
  deleted, the next is `0x20000008`).
- **Request lookup** (DeleteRequest and Check): an id 0 or negative: REQUEST_NOT_FOUND, before the
  initialization check; then not initialized: NOT_INITIALIZED; then an id not in use:
  REQUEST_NOT_FOUND.
- `int DeleteRequest(int id)`: the lookup; else the slot is freed, 0.
- `int Check(int id, const void *param, void *result)`, in this order: an id 0 or negative:
  REQUEST_NOT_FOUND; `param` or `result` null: INVALID_ARGUMENT; either `size` not 0x30:
  INVALID_SIZE; `option` not 0 or a reserved word not 0: INVALID_ARGUMENT (option 1 is refused:
  its condition on the console is a kernel platform test not modelled); then the rest of the
  lookup. Else `found` and `addcont_found` are set to 0, nothing else of `result` is written, 0.
  ABORTED is unreachable (no abort function is supplied).
- `int GetAddcontLatestVersion(uint32_t service_label, const void *label, void *info)`: `info` or
  `label` null: INVALID_ARGUMENT, before the initialization check; not initialized:
  NOT_INITIALIZED; else `found` = 0, nothing else written, 0. The label (20 bytes) and the service
  label are not read.

### 3.6 libSceKeyboard (`keyboard.c`; title H): a stub, "no keyboard connected"

Functions and NIDs: `sceKeyboardInit` `wadT3QBCGY0`, `Open` `HJ+KnEHcaxI`, `Close` `0LWei+c7RNc`,
`Read` `xybbGMCr738`. `ARIEL_CALL_HOT` for Read.

Codes (rank 5): INVALID_ARG `0x80DA0001`, INVALID_HANDLE `0x80DA0003`, ALREADY_OPENED `0x80DA0004`,
NOT_INITIALIZED `0x80DA0005`. One keyboard, handle 1; Read takes 1..16 records (rank 6). The record,
96 bytes (rank 6): timestamp u64 +0 (process time, microseconds, `sceKernelGetProcessTime`), a
byte +8, `connected` u8 +16, `length` int32 +20, `led` u32 +24, `modifier_key` u32 +28, `key_code`
16 x u16 +32, 32 reserved +64. Ariel has no keyboard for a title (a USB keyboard through evdev is
later work).

- `int sceKeyboardInit(void)`: initialized, 0; prints one line saying the keyboard is a stub.
- Every other call before Init: NOT_INITIALIZED, first.
- `int sceKeyboardOpen(int user, int32_t type, int32_t index, const void *param)`: the user rule
  (section 7 K2); `type` not 0 or `index` not 0: INVALID_ARG; already open: ALREADY_OPENED. Else
  handle 1, and one record is queued, stamped with the time of the open, `connected` 0, every
  other byte 0. `param` is not read.
- `int sceKeyboardClose(int32_t h)`: `h` not 1 or not open: INVALID_HANDLE; else closed (the
  queued record dropped), 0.
- `int sceKeyboardRead(int32_t h, void *data, int32_t num)`: `h` not 1 or not open:
  INVALID_HANDLE; `data` null or `num` outside 1..16: INVALID_ARG. Else the queued record, if any,
  is written to `data[0]` (96 bytes, nothing more) and the answer is 1; later reads answer 0 and
  write nothing.

### 3.7 libSceMouse (`mouse.c`; title A): a stub, "no mouse connected" (the author, 2026-11-07)

Functions and NIDs: `sceMouseInit` `Qs0wWulgl7U`, `Open` `RaqxZIf6DvE`, `Close` `cAnT0Rw-IwU`,
`Read` `x8qnXqh-tiM`. `ARIEL_CALL_HOT` for Read.

Codes (rank 5): INVALID_ARG `0x80DF0001`, INVALID_HANDLE `0x80DF0003`, ALREADY_OPENED `0x80DF0004`,
NOT_INITIALIZED `0x80DF0005`. Read takes 1..64 records (rank 5). The record, 40 bytes (rank 5):
timestamp u64 +0 (process time, microseconds), `connected` u8 +8, `buttons` u32 +12, `x`, `y`,
`wheel`, `tilt` int32 +16..+31, 8 reserved +32. The open parameter: 8 bytes, its first byte a
behaviour flag whose only valid bit is 0x1, merged (rank 5 for the value; rank 6 for refusing other
bits). One mouse, handle 1 (rank 6; shadPS4 differs). The board has no mouse for a title (the
"Mouse" event node belongs to the gamepad dongle, `docs/BOARD-FACTS/input-and-display.md`).

The same answers as the keyboard (3.6), with these differences: Open refuses with INVALID_ARG a
negative `user`, `type` not 0, `index` not 0, or a non-null parameter whose flag byte has a bit
other than 0x1 (all in one check, rank 6); the record is the 40-byte one with `connected` 0; Read's
limit is 64. Init prints one line saying the mouse is a stub.

### 3.8 libSceSystemService: the registry parameters of `sceSystemServiceParamGetInt` (`system_service.c`)

`int sceSystemServiceParamGetInt(int id, int32_t *value)`, NID as bound in `nid_table.c`. Only the
table goes; the function stays and its last lookup (the ids not handled by its switch) is rewritten
to Ariel's own form.

Facts (rank 4: a retail PS5 on firmware 13.40, measured inside a retail title by remote calls
on 2026-10-19 and in a sweep of ids 0..2048 on 2026-10-23, as AnyPS5's note reports): the ids **100
to 111, 200 to 213 and 300** answer 0 and write 4 bytes. What they mean is unknown; Ariel gives
every title the values of the console measured. Those that are not 0:

| Value | Ids |
|---|---|
| 1 | 101, 209 |
| 2 | 102 |
| 71 | 210 |
| 100 | 103, 107, 109 |
| `0x20202` | 104, 110 |

Every other id outside 1..5 and
400 answers PARAMETER `0x80A10003` without writing (the function's existing rule, kept). Ariel's
form: implementer's choice (for example the three ranges with a default of 0 and the listed
exceptions), cited to this paragraph; no table in the order of the old one.

## 4. Constants

**From the console or a measurement (rank 4)**: the 8 gesture handles and the three gesture codes;
the audio-in handle form `0x30000000` + index, the check order, the format rule and `0x80260109`
(AI1); AsyncOpen's 48000 / 128; the game-update 8 slots, base id `0x20000000` and ninth refusal; the
registry values of 3.8; the keyboard user codes of K2; the IME measurements (misc-ime.md).

**Two sources agree (rank 5)**: the error codes of 3.2 (but BUSY), 3.4, 3.6, 3.7; the mouse record and
its 64 limit; the merged flag 0x1; the 2888-byte recognizer and the 24-byte TouchPadData; the
AppContent BUSY gate at SDK 1.50.

**Needs a source or Ariel's own choice** (the main session decides; recommendation first, section 7):

1. The gesture handle values (G1). Recommend Ariel's own, as stated there.
2. `0x8089000A` for a full gesture table (G2). Recommend keeping it, cited rank 6.
3. The web browser's 256-character address limit (rank 6). Recommend keeping it, cited rank 6.
4. The web browser's BUSY `0x80B80007` against shadPS4's `0x80B80008` (W3). Recommend keeping it.
5. The game-update wrap at `0x2FFFFFFF` (rank 6). Recommend keeping it; never reached in a run.
6. The keyboard's handle 1 and 16-record limit, the mouse's handle 1 (rank 6). Recommend keeping
   them (unchanged; tests pin them).
7. The audio-in pace (one block per `len / freq`, rank 6). Recommend keeping it (`test_audio_out`
   requires it).

## 5. Internal contract

- Exported symbols: the functions named in section 3 and in misc-ime.md section 1, with the
  signatures given; nothing else is exported by these files (no other file calls into them; the
  tests declare the functions they call). `nid_table.c` binds them by name.
- `app_content.c` and `system_service.c` keep every other export and their behaviour; `kernel_file.c`
  and the tests that link `app_content.c` (`test_files`, `test_ksocket`, the network tests) are
  unaffected.
- `keyboard.c` and `mouse.c` stamp the open record with `uint64_t sceKernelGetProcessTime(void)`
  (`kernel_time.c`; `test_pad.c` supplies a stand-in answering 777).
- `system_gesture.c` reads the pad data through `struct ps5_pad_data` (`pad_ps5.h`).
- Build (`system/Makefile`, unchanged): `test_system_gesture` (the gesture file alone),
  `test_web_browser_dialog`, `test_audio_in` and `test_audio_out` (which links `audio_in.c`),
  `test_game_update`, `test_pad` (links `mouse.c` and `keyboard.c`), `test_files` (links
  `app_content.c`), `test_system_service`, `test_ime`, `test_ime_panel` with its 16 mutants. The nine
  library files are in `ariel-run`'s loader list.

## 6. Tests

Stand as requirements (audited clean, unchanged unless a decision of section 7 changes an answer):

- `system/test_system_gesture.c` (189 checks). **Rewrite two checks** that pin the old handle
  formula (near its lines 171-177: "handle form 0x47gggg00 + slot" and the reused slot's
  "same low byte"): keep "positive", "distinct", "the old handle refused", "the new one closes".
- `system/test_game_update.c` (29 checks and a control).
- `system/test_pad.c`'s mouse and keyboard section (changes with K2: "keyboard open user -1").
- `system/test_files.c`'s appcontent section (Initialize's null boot, reserved byte, zeroed record,
  BUSY).
- `system/test_system_service.c` (the measured 104 and 210 included).
- `system/test_audio_in.c` and `system/test_audio_out.c`'s audio-in lines: they pin the old model
  (handles 1..8, type 2 refused, a closed port `0x80260101`, format checks before the length). With
  AI1-A, rewrite those expectations from section 3.4 and keep their controls (AsyncOpen as plain
  Open, the length checked first, a ninth port of its own) and the timing check (two 256-frame
  blocks at 16 kHz take at least 15.5 ms).
- The IME tests: misc-ime.md section 6.

**Rewritten from this spec**: `system/test_web_browser_dialog.c` (emptied by the cut; it repeated a
GPL test's fixtures, sentinel and order). Write it from section 3.2 with fixtures and an order of
its own: every function before Initialize; a double Initialize; each status path of Terminate,
Close, Open and OpenForPredeterminedContent; GetResult's argument checks before and after
Initialize, while INITIALIZED (PARAMETER, not NOT_FINISHED) and when FINISHED; the result word
written and every other byte of the 256-byte result and of a 2096-byte extended result left as it
was; the allow list's size, an empty, a 255- and a 256-character address, a good address followed by
a 256-character one, no address, a reserved byte, a bad list with a null `param` (the list first);
refusals leaving the status as it was; both opens succeeding again on a finished dialog. Controls:
each check must be seen failing against a real mutant on a copy (for example the result written
as 0, a 256-character address accepted, Close answering 0 when not running, GetResult also writing
the padding), recorded in the commit.

## 7. To decide (recommendation first)

- **G1. Gesture handle values.** The old values were AnyPS5's private formula (base, a counter and
  the slot); the firmware read gives only a table of 8 stored handles. **Recommend Ariel's own
  rule**: positive values of the implementer's choice, distinct among open handles, and a closed
  handle not accepted again in the same run (title F tests only the sign).
- **G2. All 8 gesture handles open.** `0x8089000A` (rank 6) or a named stop. **Recommend keeping
  `0x8089000A`** cited rank 6, as the json2 lot kept single-emulator constants: title F tolerates a
  negative Open, and a stop would end a run over a resource limit.
- **W1. Where BUSY falls in OpenForPredeterminedContent.** Unobservable on Ariel (RUNNING is never
  entered); the old order put it after the arguments (AnyPS5's own). **Recommend checking it with
  NONE, before the arguments**, as Open does; the implementer may choose otherwise.
- **W3. The common dialog BUSY code.** AnyPS5 `0x80B80007`, shadPS4 `0x80B80008` (it names
  `0x80B80007` RESULT_NONE). Unreachable here. **Recommend `0x80B80007`**, as Ariel's other
  dialogs (`msg_dialog.c`, `signin_dialog.c`) answer; record the disagreement.
- **AI1. The audio-in model.** (A) The firmware 4.03 module as AnyPS5's later note reads it
  (rank 4): section 3.4. (B) The old answers (AnyPS5's earlier revision, rank 6): ports numbered
  1..8 (lowest free first); Open checks `type` above 1 (INVALID_TYPE), then `index`, then `len`, then
  `freq`; formats 1, 2, 0x10, 0x11, 0x12 only (0 refused); any handle that is not an open port:
  INVALID_HANDLE. **Recommend A** (higher rank, closest to the PS5); title E's FMOD and title H
  only test the sign. Changes the handles every title sees and the tests of section 6.
- **K2. sceKeyboardOpen's user.** Two users who are not logged in were tried on a PS5 (12.40, the
  library initialized, good type and index; rank 4, AnyPS5's later note): -1 is `0x809B0001`, 0 is
  `0x809B0081`. Nobody tried them together with a bad type or index. The old answer was
  INVALID_ARG for any negative user. **Recommend following the measurement**, checked first after
  NOT_INITIALIZED: user -1 `0x809B0001`; a user that is not `ARIEL_INITIAL_USER` `0x809B0081`; then
  type and index INVALID_ARG; `test_pad`'s "keyboard open user -1" expectation changes. The mouse
  keeps its old rule (nothing measured).
- **AC1. The AppContent SDK field.** Keep +0x14, the PS5 SDK (unchanged); AnyPS5's +0x10 is the PS4
  field. **Recommend keeping it.**
- **SS1 (outside this cut, noted for the main session).** `system_service.c` also carries two
  low-rated AnyPS5 choices the audit lists: the time zone answered as the offset less a fixed 60
  minutes in summer time, and the 100-nit SDR luminance. Not touched here.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation of the "To decide" section is taken as written (AI1 audio-in handles 0x30000000 + index after firmware 4.03; K2 keyboard codes 0x809B0001 / 0x809B0081; G1 Ariel's own gesture handle rule; G2 keep 0x8089000A; W1 the status check first; W3 keep 0x80B80007). The registry table of system_service.c is cut and restated as facts; the table's values stay pending the author's decision on g_measured, recorded in next_prompt.md.

**Visible to a title (step 2, G1):** the gesture handle title F logged, `0x47000000`, is now `1`, `2` and so on (a run-wide counter); title F only tests its sign and passes it back; title F was not rerun after the change.
