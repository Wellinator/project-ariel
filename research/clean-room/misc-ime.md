# libSceIme, the IME panel and the IME keyboard: the behaviour a title sees (clean-room specification)

Status: written 2026-12-21 on `main`, step 1 of the clean-room rewrite (`research/clean-room/README.md`)
of `system/libs/ime.c` (the whole file). The read-only audit of 2026-12-08 rates the panel's
argument checks, text rules, caret rule, buffer and event rules H and the edit, SetText, SetCaret
and Open paths M (a close paraphrase of a GPL-2.0-only emulator). This file is part of the input of
the implementer of step 2; `research/clean-room/misc.md` is the other part: its section 0 (the
rules for the implementer) and section 1 (the cut, run by `bash research/clean-room/cuts/misc.sh`)
apply here. It holds facts only: the title-visible interface, observed behaviour with its source
and rank, Ariel's own rules for the dialog page, and the requirements in the tests. Nothing here
describes how another implementation is built.

Ranks (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"): 4 a third party's measurement on a
PS5 as an emulator's notes report it (here AnyPS5's note on libSceIme: obSCEne's title on system
software 12.40; payload processes on firmware 11.60); 5 two emulators that agree (AnyPS5 and
shadPS4, a PS4 emulator with the same libSceIme names, NIDs and layouts; AnyPS5's note says its
event ids, error codes and text payload follow shadPS4); 6 one emulator alone. Nothing here was
measured by the project on a PS5 or on the board.

## 1. What the file supplies

The twelve title-visible functions bound in `system/libs/nid_table.c` (library libSceIme): five for
the hardware keyboard (title A's `eboot.bin`) and seven for the on-screen panel (title E), plus
`sceImeUpdate`, which serves both:

| Function | NID |
|---|---|
| `sceImeKeyboardOpen` | `eaFXjfJv3xs` |
| `sceImeKeyboardClose` | `PMVehSlfZ94` |
| `sceImeKeyboardGetResourceId` | `dKadqZFgKKQ` |
| `sceImeKeyboardGetInfo` | `VkqLPArfFdc` |
| `sceImeUpdate` | `-4GCfYdNF1s` |
| `sceImeOpen` | `RPydv-Jr1bc` |
| `sceImeClose` | `TmVP8LzcFcY` |
| `sceImeGetPanelSize` | `ziPDcIjO0Vk` |
| `sceImeParamInit` | `WmYDzdC4EHI` |
| `sceImeSetCaret` | `WLxUN2WMim8` |
| `sceImeSetText` | `ieCNrVrzKd4` |
| `sceImeSetTextGeometry` | `TXYHFRuL8UY` |

Ariel has no keyboard device: an IME keyboard opens per user, reports no device and delivers no
event. The panel is drawn by the launcher through the dialog page (section 5).

## 2. Common facts

- **Calling convention.** SysV x86-64, called directly by title code. The title's filter and event
  handler are the title's own functions, called as plain C function pointers (SysV), on the thread
  that called `sceImeUpdate`.
- **Error codes** (rank 5; AnyPS5 and shadPS4 agree; PS4 values, two of them measured on a PS5,
  marked below): BUSY `0x80BC0001`, NOT_OPENED `0x80BC0002`, CONNECTION_FAILED `0x80BC0004`,
  INVALID_TEXT `0x80BC0006`, INVALID_USER_ID `0x80BC0010`, INVALID_TYPE `0x80BC0011`,
  INVALID_ENTER_LABEL `0x80BC0013`, INVALID_INPUT_METHOD `0x80BC0014`, INVALID_OPTION `0x80BC0015`,
  INVALID_MAX_TEXT_LENGTH `0x80BC0016`, INVALID_INPUT_TEXT_BUFFER `0x80BC0017`, INVALID_POSX
  `0x80BC0018`, INVALID_POSY `0x80BC0019`, INVALID_HORIZONTAL_ALIGNMENT `0x80BC001A`,
  INVALID_VERTICAL_ALIGNMENT `0x80BC001B`, INVALID_EXTENDED `0x80BC001C`, INVALID_WORK `0x80BC0020`,
  INVALID_HANDLER `0x80BC0022`, NO_RESOURCE_ID `0x80BC0023`, INVALID_PARAM `0x80BC0030`,
  INVALID_ADDRESS `0x80BC0031`, INVALID_RESERVED `0x80BC0032`.
- **Guest pointers** (Ariel's convention, as in `ime_dialog.c`): a null pointer gets the answer
  below; a non-null unmapped pointer is used as is and the title faults (the emulators' answers
  for unreadable memory are their host-safety fallbacks, AnyPS5's note).
- **Threads.** Every function may be called from any thread. The library's state is protected by
  a lock of the implementer's choice, which is **never held while the title's filter or handler
  runs**: either may call any `sceIme*` function (rank 6, AnyPS5's note, "so that a callback
  calling back into sceIme* cannot deadlock"; `test_ime_panel` has a handler that calls back).
- **No call waits** for the launcher.
- **Logging.** Every export begins with `ARIEL_CALL` (`process.h`); `ARIEL_CALL_HOT` for the calls a
  title makes every frame: `sceImeUpdate`, `sceImeKeyboardGetResourceId`, `sceImeKeyboardGetInfo`.
- **UTF-16 text.** A unit is 16 bits. A high surrogate is `0xD800..0xDBFF`, a low one
  `0xDC00..0xDFFF` (Unicode). A **valid text** has no low surrogate that does not follow a high one
  and no high surrogate that is not followed by a low one; without the multiline option it also
  has no line feed `0x0A` and no carriage return `0x0D` (rank 5 for the surrogate rule and the
  break rule at Open; AnyPS5's note, shadPS4's text check).
- **The text of a buffer, at most n units**: the units before the first 0, but no more than n.

## 3. Layouts (rank 5: AnyPS5's `SceTypes.hpp` and shadPS4's `ime_common.h` agree)

- **SceImeParam**, 96 bytes: `user_id` int32 +0; `type` u32 +4; `supported_languages` u64 +8;
  `enter_label` u32 +16; `input_method` u32 +20; `filter` pointer +24; `option` u32 +32;
  `max_text_length` u32 +36; `input_text_buffer` pointer (UTF-16) +40; `posx` float +48; `posy`
  float +52; `horizontal_alignment` u32 +56; `vertical_alignment` u32 +60; `work` pointer +64; `arg`
  pointer +72; `handler` pointer +80; `reserved` 8 bytes +88.
- **SceImeParamExtended**: `option` u32 +0; nine 4-byte colours +4; `priority` u32 +40;
  `additional_dictionary_path` pointer +48; `ext_keyboard_filter` pointer +56; `disable_device` u32
  +64; `ext_keyboard_mode` u32 +68; `reserved` 60 bytes +72.
- **The filter**: `int32_t filter(uint16_t *out, uint32_t *out_len, const uint16_t *src, uint32_t src_len)`.
- **The handler**: `void handler(void *arg, const SceImeEvent *event)`.
- **SceImeEvent**: `id` u32 +0; the payload at +8 (a union, 64 bytes): for Open a rectangle
  (`x` float +8, `y` float +12, `width` u32 +16, `height` u32 +20); for UpdateCaret a direction u32
  at +8; for the text events an **SceImeEditText** (64 bytes): `str` pointer +0, `caret_index` u32
  +8, `area_num` u32 +12, `text_area[4]` +16, each 12 bytes: `mode` u32, `index` u32, `length` int32.
- **SceImeCaret**, 16 bytes: `x` float, `y` float, `height` u32, `index` u32 at +12.
- **The keyboard's resource id array**: the user id (4 bytes) and five resource ids (4 bytes
  each), 24 bytes (rank 6). The keyboard's open parameter: 32 bytes (option, arg, handler), not read.
- Constants (rank 5): types 0..4, NUMBER = 4; enter labels 0..3; alignments 0..2; panel priority
  0..3; input method 0 only; options valid mask `0x7BFF`, MULTILINE `0x1`, USE_OVER_2K `0x4000`
  (shadPS4's SDK-dependent mask for current SDKs gives the same valid bits); maximum text 2048
  units; event ids OPEN 0, UPDATE_TEXT 1, UPDATE_CARET 2, PRESS_CLOSE 4, PRESS_ENTER 5; caret
  directions LEFT 1, RIGHT 2; text area mode EDIT 1.

`_Static_assert`s of the 96-byte param, the 64-byte edit text and the event payload offset at 8 are
recommended.

## 4. The functions

### sceImeParamInit(void *param) (rank 5)

Null: nothing. Else the 96 bytes are zeroed and `user_id` becomes -1. No return value.

### int sceImeGetPanelSize(const void *param, uint32_t *width, uint32_t *height) (rank 5)

No panel needs to be open; nothing else changes. In this order: any of the three pointers null:
INVALID_ADDRESS; `type` above 4: INVALID_TYPE; an option bit outside `0x7BFF`: INVALID_OPTION. Else
0, with 370 x 402 for type 4 (number) and 793 x 408 for the other types, both doubled when the
option has USE_OVER_2K (1586 x 816). Neither output is written on an error.

### int sceImeOpen(const void *param, const void *extended)

One panel at a time. While a panel is open (until `sceImeClose`, even after the launcher ended it):
BUSY, before anything else is looked at. Otherwise the first failing rule answers, in this order
(rank 5: AnyPS5 and shadPS4 agree on this order; shadPS4's extra checks for SDK-dependent
languages, the multiline / password / type combinations, the extended option, keyboard mode and
devices, and work overlapping the buffer are not applied, AnyPS5 does not apply them either):

1. `param` null: INVALID_ADDRESS.
2. `user_id` -1: INVALID_USER_ID. (Other ids are not checked.)
3. `type` above 4: INVALID_TYPE.
4. `enter_label` above 3: INVALID_ENTER_LABEL.
5. `input_method` not 0: INVALID_INPUT_METHOD.
6. an option bit outside `0x7BFF`: INVALID_OPTION.
7. `max_text_length` 0 or above 2048: INVALID_MAX_TEXT_LENGTH.
8. `input_text_buffer` null: INVALID_INPUT_TEXT_BUFFER.
9. `posx` not in [0, 1920) (with USE_OVER_2K: [0, 3840)): INVALID_POSX. A NaN is refused.
10. `posy` not in [0, 1080) (with USE_OVER_2K: [0, 2160)): INVALID_POSY. A NaN is refused.
11. `horizontal_alignment` above 2, then `vertical_alignment` above 2: the matching code.
12. `extended` not null and its `priority` above 3, or any of its 60 reserved bytes not 0:
    INVALID_EXTENDED. A null `extended` is allowed. Its other fields are not checked.
13. `work` null or not 4-byte aligned: INVALID_WORK.
14. `handler` null: INVALID_HANDLER.
15. any of `param`'s 8 reserved bytes not 0: INVALID_RESERVED.
16. the initial text (the buffer's text, at most `max_text_length` units) not valid, with the
    multiline rule of the option: INVALID_TEXT.

A refused Open changes nothing (no request on the page, nothing queued, no buffer written).

Then, Ariel's rules (no console source, section 5): the **multiline option is a named stop**
(`ariel_stop`, a message naming `sceImeOpen` and the multiline option), because the launcher's
keyboard has no multiline mode and the page carries no multiline flag (TODO item D5b); it is
taken after every check above passed and before the page is looked at. **No dialog page** (no
launcher): a named stop naming `sceImeOpen` and the reason the page lookup gives.

On success (0):

- The panel is open with a copy of `param` (later changes to the title's structure have no effect,
  Ariel's rule): its text is the initial text, its caret at the end of the text.
- The text and a terminating 0 are written into `input_text_buffer` and into `work` (rank 6:
  AnyPS5 writes only the text copy into `work`; shadPS4 clears 0x5000 bytes of it, its PS4 model).
- One OPEN event is queued: rectangle `x` = `posx`, `y` = `posy`, width and height = what
  `sceImeGetPanelSize` answers for that type and option (rank 6).
- One UPDATE_TEXT event is queued after it (amended 2026-12-22, from a title's own code:
  `research/libSceIme-spec.md`, "The first UpdateText"). Its values are Ariel's (the console's are
  unmeasured): the text and caret as opened, `text_area[0]` with `index` = the caret and `length` 0.
- The request is put on the page (section 5).

### int sceImeClose(void)

No panel open: NOT_OPENED (rank 5). Else 0: the panel is closed and its queued events are dropped
(none is delivered afterwards, rank 6). If the panel has not **ended** (section 5: no Update has
taken the launcher's answer yet), the request is aborted on the page; an ended panel's Close
writes nothing to the page.

### int sceImeSetText(const uint16_t *text, uint32_t length)

In this order: no panel open: NOT_OPENED; `text` null: INVALID_ADDRESS; the new text (the units of
`text` before its first 0, at most min(`length`, `max_text_length`)) not valid: INVALID_TEXT (rank
6). Else 0: the panel's text becomes the new text; the caret is kept unless the text became
shorter than it, then it moves to the end; it is then normalized (below); the text and a 0 go into
both buffers as at Open; **no event** (rank 6; AnyPS5's note says both: only a shorter text moves
the caret, and the call queues no event). While the launcher has not ended the panel, the set
block is written (section 5) when the text differs from the panel's (amended 2026-12-22, Ariel's
rule: a set that changes nothing would replace a letter the launcher took meanwhile).

### int sceImeSetCaret(const void *caret)

In this order: no panel open: NOT_OPENED; `caret` null: INVALID_ADDRESS (rank 5, shadPS4 for
current SDKs); its `index` above the text's length: INVALID_PARAM (rank 5). Else 0: the caret
becomes `index`, normalized; no event; no buffer written; the set block is written while the
launcher has not ended the panel, when the caret changed (amended 2026-12-22, as SetText). The other
fields of the caret are not used.

**Caret normalization** (rank 6; the console's answer for a caret inside a pair is unmeasured,
AnyPS5's note): a caret past the end is clamped to the end; a caret between a high and a low
surrogate moves one unit forward, past the pair.

### int sceImeSetTextGeometry(uint32_t mode, const void *geometry)

No panel open: NOT_OPENED; `geometry` null: INVALID_ADDRESS; else 0, nothing else (rank 6). The
geometry is not carried: the launcher places its own keyboard.

### int sceImeKeyboardOpen(int32_t user, const void *param)

In this order: `param` null: INVALID_ADDRESS (rank 5); `user` -1: INVALID_USER_ID (rank 4: measured
on a PS5, 12.40); that user's keyboard already open: BUSY (rank 6, after KytyPS5 as AnyPS5's note
reports). Else 0: a keyboard is open for that user. The parameter's content is not read (no event
is ever delivered). Keyboards are kept per user id; Ariel keeps up to 8 open at once and a ninth
user is a named stop (Ariel's own bound).

### int sceImeKeyboardClose(int32_t user)

That user's keyboard open: closed, 0. Else NOT_OPENED (rank 4 for nothing open, user ids -1 and
0x12345678, firmware 11.60 payload process; rank 6 otherwise). No other check.

### int sceImeKeyboardGetResourceId(int32_t user, uint32_t *ids)

- **No keyboard open for `user`** (any user id, -1 included, and a null `ids`): NOT_OPENED and
  nothing written (rank 4: tried in a payload process on firmware 11.60 with a null `ids` and with
  the users 0, -1 and 0x12345678; see section 7, I1).
- **A keyboard open for `user`**: `ids` null: INVALID_ADDRESS (rank 6); else the 24 bytes are
  written (the user id, then five zero resource ids; nothing past them) and the answer is
  CONNECTION_FAILED, no device connected (rank 6, as shadPS4 answers; unmeasured on a PS5).

### int sceImeKeyboardGetInfo(uint32_t resource, void *info)

`info` null: INVALID_ADDRESS; no keyboard open for any user: NOT_OPENED; else NO_RESOURCE_ID for
every resource id (rank 6). `info` is never written.

### int sceImeUpdate(void *handler)

In this order:

1. Nothing open (no keyboard and no panel): NOT_OPENED, before the handler is looked at, a null one
   included (rank 4: measured on a PS5, 12.40).
2. `handler` null: INVALID_HANDLER (rank 6).
3. No panel open (keyboards only), or `handler` not the one the open panel was opened with: 0,
   nothing delivered, nothing taken from the page; the panel's queued events stay for its own
   handler (rank 6, AnyPS5's note).
4. Else: the page is read once (section 5) unless the launcher already ended the panel; then every
   queued event is delivered in queue order, one call `handler(arg, &event)` per event, `arg` being
   Open's `arg`, with the library's lock released during each call. Delivery stops when the panel
   is closed (or closed and reopened) by a call the handler makes. 0.

The event pointer is valid during the call only.

## 5. The panel on the dialog page (Ariel's own rules; `sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 1, option 5A)

The page and its helpers are `system/libs/dialog_page.h` (the launcher's and the runtime's shared
layout and functions; a UI-owned header, never edited by this work) and
`system/libs/dialog_share.h` (the runtime's access, implemented in `ime_dialog.c`). The launcher
side is `shell/launcher/dialog_host.h` (read only).

- **The request.** Open takes the shared page (`ariel_dialog_page_shared`; null: the named stop of
  section 4) and puts its request with `ariel_dialog_page_take`: the function name
  `"sceImeOpen"`, kind `ARIEL_DLG_KIND_PANEL`, max = `max_text_length`, enter = `enter_label` as
  given, the initial text and its length. That call is itself the named stop when the page still
  carries another unanswered request (a libSceImeDialog text field, a message dialog): one request
  at a time. Its result is the request's count, kept to recognise this panel's blocks and answer.
- **The live block** (the launcher's field after each edit): read with `ariel_dialog_edit_read`. A
  block being written or torn (the read answers false) is skipped until a later Update. A block
  whose count was already taken is not taken again. A block of another request (its request
  count differs) is ignored (its count is still taken). A new block of this panel is a
  **snapshot**: the launcher's whole text and its caret.
- **A snapshot** gives these rules (rank 6, AnyPS5's note on typed text, except where marked):
  1. Without the multiline option every LF and CR unit is dropped from the text.
  2. A text longer than `max_text_length` is cut to it; when the cut leaves a high surrogate last,
     that unit goes too (no pair is split).
  3. The launcher's caret is clamped to the resulting length.
  4. **Text unchanged** (equal to the panel's text): a caret move. The caret takes the clamped
     value, normalized. One UPDATE_CARET event per UTF-16 unit moved, LEFT when the caret went back,
     RIGHT when it went forward, none when it did not move (rank 5: shadPS4 sends one per unit and
     AnyPS5 follows it). No buffer is written.
  5. **Text changed**, and the title gave a filter: the filter is called with the lock released:
     `out` a buffer of `max_text_length + 1` units, all 0; `*out_len` = `max_text_length`; `src` the
     new text with a 0 after it; `src_len` its length. The output is taken when the filter returns
     0, `*out_len` is at most `max_text_length` and the output's first `*out_len` units are a valid
     text; then the new text is those units. Otherwise the edit goes on unfiltered (rank 6,
     AnyPS5's note following KytyPS5). If, while the filter ran, the panel was closed, closed and
     reopened, or the title changed the text or the caret with a successful `sceImeSetText` or
     `sceImeSetCaret`, the edit is **dropped**: nothing changes, no event (rank 6, KytyPS5's
     revision rule as AnyPS5's note reports; the title's own setting wins). If the panel is still
     open the set block is written, so the launcher's field drops the edit too (amended 2026-12-22:
     the title's call no longer writes it when it changed nothing).
  6. The panel's text becomes the new text; the caret takes the launcher's caret, clamped to the
     new text and normalized. If the new text differs from the panel's old text, both buffers get
     the text and a 0, and **one UPDATE_TEXT** event is queued. If the filter turned the edit back
     into the old text: no event, no buffer written.
  7. Whatever the path: when the panel's text or caret now differ from the snapshot as the
     launcher sent it (its text before rule 1, its caret before rule 3), the set block is written
     with the panel's text and caret, so the launcher's field follows the title's text. When they
     are equal, nothing is written.
- **A text event** (UPDATE_TEXT, PRESS_ENTER, PRESS_CLOSE; rank 5 for the layout, rank 6 for the
  values): `str` = `work` (which holds the text and a 0); `caret_index` = the caret after the event;
  `area_num` 1; `text_area[0]`: mode EDIT, and for UPDATE_TEXT `index` = the number of leading units
  the old and the new text share and `length` = the new length minus the old length (signed); for
  PRESS_ENTER and PRESS_CLOSE `index` = the caret and `length` 0. The other three areas are 0.
- **The answer** (`ariel_dialog_answered` for this request), read after the live block in the same
  Update:
  - end OK (Done): the panel is marked ended; the answer's text is applied as a snapshot whose
    caret is the panel's current caret (so the caret is kept, as SetText keeps it; unmeasured);
    then, if the same panel is still open, one PRESS_ENTER event. Done always sends PRESS_ENTER
    (AnyPS5 inserts a break for Enter with the multiline option, which Ariel stops at Open).
  - end CANCELED (Close): the panel is marked ended and one PRESS_CLOSE event is queued; the text
    stays.
  - end REFUSED (3): a named stop naming `sceImeUpdate` (the launcher cannot show the panel; no
    console event says so).
  - any other end: a named stop naming `sceImeUpdate` and the end value.
  The panel stays open after the end until the title calls `sceImeClose`, as on AnyPS5.
- **Ended** means an Update has taken this panel's answer (any end). **After the end** the live
  block is not read any more and the set block is never written (the
  launcher closed its keyboard). Queued events are still delivered.
- **The set block**: `ariel_dialog_set_write` with this panel's request count, the panel's text, its
  length and its caret. Written by a SetText or SetCaret that changed the panel, by the dropped edit
  of rule 5 and by rule 7, only while the panel has not ended.
- **Abort**: `ariel_dialog_abort` with this panel's request count, by Close when no answer came.
- **The event queue** is Ariel's own: FIFO, per panel. Its capacity is the implementer's choice,
  but one snapshot's caret move of any length (up to 2048 units) must fit, and an overflow is a
  named stop naming `sceImeUpdate`, never a silent drop.

Known differences from the console model, kept (Ariel's rules, recorded 2026-11-25): several edits
between two Updates arrive as one UPDATE_TEXT (the page holds the last field only); the delta is
computed for every edit from the whole texts; the cut at the maximum applies to the whole snapshot.
The type, the position and the extended colours are not carried to the launcher.

## 6. Tests

- **`system/test_ime.c`** (the keyboard, 18 checks, audited clean): stands. Its checks hold under
  the rules above. Add (from I1, rank 4): with no keyboard open for the user, GetResourceId with
  user -1 and with a null array answers NOT_OPENED, and an array given for an unopened user is left
  as it was.
- **`system/test_ime_panel.c`** (the panel, about 274 checks, audited clean): stands as the
  requirement, unchanged, built by `system/Makefile` with `IME_MUTATION` 0 and 1..16. The new
  `ime.c` must read a compile-time macro `IME_MUTATION` (default 0; every real build 0) and, for
  each value, break exactly this rule, so that `test_ime_panel_m<N>` fails (the Makefile requires
  every one to fail; a deadlocked mutant is ended by the test's alarm):
  1 the work alignment check skipped; 2 GetPanelSize and the OPEN rectangle ignore USE_OVER_2K;
  3 UPDATE_TEXT's index always 0; 4 the live block read with no seqcount check (a torn copy
  taken); 5 a filter's output taken whatever it returned (only its length checked); 6 the set
  block never written; 7 Done sends PRESS_CLOSE instead of PRESS_ENTER; 8 Close writes no abort;
  9 no page answers 0 instead of stopping; 10 the request written over another unanswered one (the
  one-request rule skipped: `ariel_dialog_request` instead of `ariel_dialog_page_take`); 11 events
  delivered to any handler passed to Update; 12 a caret move of n units sends one event; 13 line
  breaks kept without the multiline option; 14 the handler called with the lock held; 15 `work`
  not written (only `input_text_buffer`); 16 the multiline stop skipped.
- Mutants must be real code changes behind the macro, each seen failing in `make -C system check`.

## 7. To decide (recommendation first)

- **I1. GetResourceId with no keyboard open.** The old answers checked the null array and user -1
  first and wrote the array before looking for the keyboard; the PS5 measurement of section 4 (rank
  4, AnyPS5's later note) has NOT_OPENED and no write in all these cases. **Recommend following the
  measurement** (section 4); with a keyboard open, keep INVALID_ADDRESS for a null array (rank 6). A
  changed answer: list it in the step's commit.
- **I2. The panel sizes** 370 / 793 x 402 / 408: the audit marked them AnyPS5's own, but shadPS4's
  `sceImeGetPanelSize` gives the same four values for current SDKs (rank 5, PS4 values; shadPS4
  gives smaller heights only for old PS4 SDKs). **Recommend keeping them, cited rank 5.** The
  alternative, the size Ariel's launcher actually draws (its keyboard plate is 1756 x 432 on the
  1920 x 1080 grid, `shell/launcher/osk_draw.h`), would tell a title about a panel it does not
  place (posx / posy are not carried, D5b).
- **I3. libSceImeDialog's GetPanelSizeExtended answers 1920 x 1080** (`system/libs/ime_dialog.c`,
  not part of this cut; AnyPS5's unmeasured constant). shadPS4 computes PS4 dialog sizes (793 x
  528 and others, rank 6). **Recommend re-citing it as Ariel's own fact**: the launcher draws a
  title's text field as a veil over the whole 1920 x 1080 design grid (`shell/launcher/osk_draw.h`,
  its header), so the dialog covers the whole screen. Only `ime_dialog.c`'s comment and
  `research/libSceImeDialog-spec.md` change (main session).
- **I4. `system/test_ime_panel.c` names AnyPS5's internal functions in five comments** (near its
  lines 363, 439, 516, 529, 652 on 2026-12-21), which is what the README's first lesson warns
  about. **Recommend that the main session rewords those comments neutrally (by what they check)
  and commits before the implementer starts**; the checks do not change. Otherwise the implementer
  reads only the `expect` lines and the stop children.
- **I5. The `work` buffer at Open**: only the text and a 0 written (rank 6) versus shadPS4's clear
  of 0x5000 bytes (PS4). **Recommend the text only** (unchanged): the size of the title's `work`
  is not known to Ariel, and writing 20 KiB into it could corrupt the title.

**Decided 2026-12-21 (main session, under the author's "Prossiga" for approach A):** every recommendation is taken as written (I1 GetResourceId answers NOT_OPENED with no keyboard open; I2 keep the panel sizes; I3 1920x1080 cited as Ariel's own fact in ime_dialog.c; I4 done by the main session before the implementer starts: system/test_ime_panel.c now cites this spec, with no file, line or helper name of the other project).
