# libSceIme specification (Part III step 5, 2026-11-07)

Scope: the libSceIme functions titles A and E call, as Ariel supplies them (`system/libs/ime.c`):
the five hardware (USB) keyboard calls title A's `eboot.bin` imports (KeyboardOpen, KeyboardClose,
KeyboardGetResourceId, KeyboardGetInfo, Update) and the seven on-screen panel calls title E imports
(Open, Close, ParamInit, GetPanelSize, SetText, SetCaret, SetTextGeometry; added 2026-11-24, "The
IME panel" below).

Rank (`docs/PS5-ALIGNMENT.md`, "When the sources disagree"; stated 2026-11-13, C5): rank 4 for the
two measured answers (marked below); rank 6, AnyPS5 alone, for the rest, a keyboard opened with no
device included.

Sources: **AnyPS5** `6c1efc7` (`core/libs/prx/libSceIme/Export.cpp`: error codes :31-64, keyboard
:529-564, `sceImeUpdate` :622; its note `docs/dev/debt/libSceIme.md`). Evidence level 3, except two
answers that obSCEne measured from its own title on a PS5 with 12.40 (the note):
`0x80BC0002` from `sceImeUpdate` while nothing is open, whatever the handler, and `0x80BC0010` from
`sceImeKeyboardOpen` for user -1. Kyty `4733b7e` has none of these functions.

Error codes (Export.cpp:31-54): `0x80BC0001` busy, `0x80BC0002` not opened, `0x80BC0004` connection
failed, `0x80BC0010` invalid user id, `0x80BC0022` invalid handler, `0x80BC0023` no resource id,
`0x80BC0031` invalid address.

Ariel has no keyboard device yet: a keyboard opens per user, reports no resource and delivers no
events.

## Functions

- `KeyboardOpen(user, param)`: a null parameter `0x80BC0031`, user -1 `0x80BC0010` (measured), a
  user already open `0x80BC0001`; else 0. The parameter (option, arg, handler; 32 bytes,
  SceTypes.hpp) is not used, as no event is delivered.
- `KeyboardClose(user)`: a user not open `0x80BC0002`.
- `KeyboardGetResourceId(user, ids)`: a null array `0x80BC0031`, user -1 `0x80BC0010`; the array
  (user id, five resource ids: 24 bytes) is written with the user and zeros; an open keyboard
  answers `0x80BC0004` (no device connected), a closed one `0x80BC0002`.
- `KeyboardGetInfo(resource, info)`: a null info `0x80BC0031`; nothing open `0x80BC0002`, else
  `0x80BC0023` (no such resource).
- `Update(handler)`: nothing open `0x80BC0002` before the handler is checked (measured); a null
  handler `0x80BC0022`; with only a keyboard open there is no event: 0.

## Test (`system/test_ime.c`, 18 checks, in `make -C system check`)

Every answer above, the array written only over its 24 bytes, Update before and after close.
Control: with a keyboard open, Update must not answer not opened.

## The IME panel (2026-11-24, title E)

The runtime side of `sdk/PROPOSAL-ime-dialog-channel.md`, Amendment 1, option 5A (approved
2026-11-24): the panel goes through the dialog page (`system/libs/dialog_page.h`, kind 2), which the
launcher draws. The launcher's side (kind 2, the live block, applying the set block) is the UI
track's and not built yet: until then the launcher refuses kind 2 (end 3) and the library stops.

Sources: **AnyPS5** `5e58891` `core/libs/prx/libSceIme/Export.cpp` (constants :31-71, PanelSize
:105-109, ValidText / TextLength :111-131, SyncBuffers :140-147, QueueText / QueueCaretSteps
:149-168, ComputeEditDelta :175-186, NormalizeCaret :188-194, RunTextFilter / CommitFilteredEdit
:196-219, Insert's line-break and max rules :234-240, ValidateOpen :332-361, Open :449-468, Close
:470-475, GetPanelSize :493-505, ParamInit :555-560, SetCaret :562-571, SetText :578-590,
SetTextGeometry :592-598, Update :600-665); the layouts `core/libs/SceTypes.hpp:1270-1372` (Param,
96 bytes; ImeExtendedParam: priority at 40, reserved[60] at 72; ImeEvent: id, the param at 8;
ImeEditText, 64 bytes; ImeCaret: the index at 12); its note `docs/dev/debt/libSceIme.md`. Evidence
level 3, rank 6 (AnyPS5 alone). By the note, part of it is the PS4's as shadPS4 has it, with no PS5
measurement ("Unknown function info"): the text payload, the error codes, the caret directions
(1 left, 2 right) and the event ids (0 Open, 1 UpdateText, 2 UpdateCaret, 4 PressClose,
5 PressEnter). The text filter's rules follow KytyPS5, not confirmed on a PS5 ("Functional").

Error codes added (Export.cpp:31-53): `0x80BC0006` invalid text, `0x80BC0011` type, `0x80BC0013`
enter label, `0x80BC0014` input method, `0x80BC0015` option, `0x80BC0016` max text length,
`0x80BC0017` input text buffer, `0x80BC0018` posx, `0x80BC0019` posy, `0x80BC001A` / `0x80BC001B`
alignments, `0x80BC001C` extended, `0x80BC0020` work, `0x80BC0030` invalid param, `0x80BC0032`
reserved.

- `ParamInit(param)` (:555-560): null does nothing; else the 96 bytes zeroed, `user_id` -1.
- `GetPanelSize(param, w, h)` (:493-505): any null pointer `0x80BC0031`; type above 4
  `0x80BC0011`; option bits outside `0x7bff` `0x80BC0015`; else 793 x 408 (370 x 402 for type 4,
  number), doubled with the over-2K option `0x4000` (:105-109). No panel needs to be open.
- `Open(param, extended)` (:449-468): a panel open `0x80BC0001`; then ValidateOpen in its order
  (:332-361): null `0x80BC0031`, user -1, type above 4, enter label above 3, input method not 0,
  option bits, max 0 or above 2048, no buffer, posx / posy outside [0, 1920) x [0, 1080) ([0, 3840)
  x [0, 2160) with over-2K), alignments above 2, the extended priority above 3 or a reserved byte
  set, work null or not 4-aligned, no handler, a reserved byte set, an initial text (up to its NUL,
  at most max units) that holds half a surrogate pair, or a line break when option `1` (multiline)
  is not set. Else the session: the text, the caret at its end, the buffers synced, and the Open
  event queued (rect: posx, posy, PanelSize). Ariel then writes the request (kind 2, max, the enter
  label as given, the text). The extended param's colours, dictionary and keyboard filter are not
  carried (the page has no field for them).
- `Close()` (:470-475): no panel `0x80BC0002`; else closed, its queued events dropped. Ariel writes
  `abort_seq` when the launcher has not ended the panel yet.
- `SetCaret(caret)` (:562-571): no panel `0x80BC0002`; null `0x80BC0031`; an index past the text
  `0x80BC0030`; else the caret, moved past a surrogate pair it would split; no event.
- `SetText(text, length)` (:578-590): no panel `0x80BC0002`; null `0x80BC0031`; the text up to
  its NUL, at most min(length, max) units; not valid (as Open's text) `0x80BC0006`; else the text,
  the caret kept (clamped, normalized), the buffers synced; no event.
- `SetTextGeometry(mode, geometry)` (:592-598): no panel `0x80BC0002`; null `0x80BC0031`; else 0.
  The geometry is not carried: the launcher places its own keyboard.
- `Update(handler)` (:600-665): nothing open (no keyboard, no panel) `0x80BC0002` before the
  handler (measured, kept); null `0x80BC0022`; a handler other than Open's: nothing delivered, 0
  (:625). Else the page is read once, then every queued event goes to the handler with Open's
  `arg`, one at a time, the library lock released around each call (:648-663).

What one Update takes from the page, in order:

1. **The live block**, if whole (an odd or moved count is skipped until the next Update), new, and
   of this panel's request. It is first made to fit the panel (:234-240): only a
   multiline panel keeps line breaks, the length stops at max and never between the two halves of a
   surrogate pair, and the caret lies inside the text. If the text is then the session's, only the
   caret moved: the title gets an UpdateCaret for every UTF-16 unit it passed, left or right. If
   not, the title's filter, when it has one, is called with the lock released. It gets the text
   NUL-terminated and a zeroed buffer of max + 1 units with the length max; the edit stays as typed
   when the filter answers non-zero, returns more than max or returns invalid text. A text that
   still differs from the session's goes to the title's buffers and is reported by one UpdateText
   (`str` = work, `caret_index`, one Edit area with the index and length of the change).
2. **The answer**: Done (end OK) applies `ans` as a live snapshot (the caret kept), then sends
   PressEnter (index = caret, length 0); Close (end CANCELED) sends PressClose; the panel stays open
   until `sceImeClose`, as on AnyPS5.

### The first UpdateText (2026-12-22)

Open queues Open and then one UpdateText, before the player types anything. The source is a title's
own code (title E, `eboot.bin`, read offline; its handler is at `0x9756df0`, passed in the
parameter at `0x974f696`):

- Open (0) only sets a flag (`0x9756e34`). It does so for every panel, an empty field included.
- UpdateText (1) with the flag set (`0x9756e48`): the handler asks its own text box for the caret,
  calls `sceImeSetCaret` with it, clears the flag and returns. **It does not read the event**: neither
  the text nor the caret is taken.
- A later UpdateText (`0x9757083`): the whole `str` replaces the title's text, the title's caret
  becomes `caret_index` (less the tabs it removed), and `sceImeSetCaret` is called with that.
- UpdateCaret (2, `0x9756f00`): the title's caret moves by one (values 1 and 2; it also handles 3 to 10),
  then `sceImeSetCaret` with it.

So the title relies on one UpdateText between Open and the first letter (an inference about the console
from the title's code, not a measurement). Without it the first letter's event was the one it does not
read: it set its own caret, still 0, so the cursor went before the letter and the next letter landed
there. The index 0 is deduced from the title's code and the symptom the author saw on the board; the
board log (`board-20261222-keyboard`) shows only the address of the caret struct, never the index. The
new `[ime]` log lines will confirm it on the board. What the log does show: in the panels where
something was typed, the first SetCaret after Open comes from the flag's branch, the later ones from
the other (the two stack addresses differ by 0x60, as the code's two frames do).

**Not known**: what the console puts in that event, and whether it follows Open at once or comes with
a later Update. Ariel sends the text and caret as opened, one Edit area, index = the caret, length 0.
Title F (handler `0x6c258a0`) copies `caret_index`, the length of `str` and the areas of
modes 2 and 3 from every UpdateText: that event gives it the values it already has if its initial caret
is at the end of the text (assumed, not read).

Ariel's own rules (no source; the proposal's 5A):

- The seqcounts (`edit_seq`, `set_seq`) and their torn-copy rule, as `req_seq`'s.
- The set block: written by a SetText or SetCaret that changes the panel (2026-12-22: one that changes
  nothing wrote it too, and could replace a letter typed while the title handled the one before; the
  title above calls SetCaret after every event), and by a commit whose text or caret differs from the
  launcher's field (the filter changed it, a break was dropped, the text was cut), so the launcher's
  field follows the title's text. Not written once the panel ended.
- Known narrow case: if an earlier set block is still unread when the library takes a newer letter, an
  unchanged SetCaret does not replace that old block. The launcher (it polls about every 10 ms) then
  applies it and that letter is lost; it writes its field back to the live block, so both sides agree
  again.
- A filter during which the title called SetText or SetCaret, or closed the panel, drops the edit
  (the note: the title's own setting wins, KytyPS5's revision rule); the set block then takes it back
  from the launcher's field.
- The log: `[ime]` lines for the first 48 SetText / SetCaret calls of open panels in a run (the length
  or index given, the panel's length and caret before it; never the text).
- **Named stops**: no dialog page (`sceImeOpen: no launcher draws the IME panel`); end 3, refused,
  and an unknown end (`sceImeUpdate`); more than 2112 queued events (Ariel's queue,
  `IME_QUEUE`: 2048 + 64). **One request
  at a time on the page**: `sceImeOpen` while libSceImeDialog's request is up, or
  `sceImeDialogInit` while the panel's is up, is a named stop (`ariel_dialog_page_take`,
  `system/libs/ime_dialog.c`): AnyPS5 has no answer for both at once (libSceImeDialog's Init checks
  only its own dialog, its Export.cpp:284-286; libSceIme's Open only its own session, :451).
- **The multiline option is a named stop** (`sceImeOpen: the multiline option (0x1)`), taken after
  every ValidateOpen check passed (an invalid text still answers INVALID_TEXT first, the option's
  line-break rule kept), where the no-page stop is taken. The reason: the launcher's keyboard has
  no multiline mode and the dialog page carries no multiline flag (TODO item D5b), so a multiline
  panel would lose its line breaks silently on the first edit. The stop lifts when D5b lands.

Unmeasured or not modelled:

- Every event id, payload and error code above (level 3, shadPS4's PS4 values).
- ComputeEditDelta is applied to every edit, filtered or not: AnyPS5 uses the typed edit's own
  index for an unfiltered key (:221-228), which the page cannot carry (it holds whole snapshots).
  The two differ only where the edit touches equal neighbouring units (typing `a` before an
  `a`: AnyPS5's index is the caret, Ariel's the end of the equal run).
- Several edits between two Updates arrive as one UpdateText (the page holds the last field only).
- The type (number, URL, mail, password), the panel's position and the over-2K option are not
  applied by the launcher's keyboard (TODO item D5b): it draws 793 x 408 on the 1920 x 1080 grid at
  the bottom centre, also where `GetPanelSize` answers 370 x 402 (a number) or the doubled size; no preedit, no external keyboard filter.
- Done's final text keeps the session's caret (as SetText keeps it, :587): unmeasured.

### Ariel's own rules named in review (2026-11-25)

- Done always sends PressEnter. AnyPS5's Enter with the multiline option inserts a line break
  instead (Export.cpp:316-319); the launcher's keyboard has no Enter key of its own, so a
  multiline field cannot get a typed break in Ariel yet.
- After Done or Close the runtime stops reading the live block; AnyPS5 keeps taking input until
  `sceImeClose`. The launcher closes its keyboard on Done or Close, so no input can follow.
- The cut at the maximum is applied to the whole snapshot; AnyPS5 cuts only the inserted text to
  the room left (Export.cpp:238-240). They differ only if a launcher sends more than the maximum.
- Open (review): `poll_page`'s copies are static, and the set-block sync reads them after the
  filter ran with the lock released; a second thread calling `sceImeUpdate` at that moment could
  cause one missing or one extra set-block write.

## Test (`system/test_ime_panel.c`, 316 checks, in `make -C system check`)

A fake launcher on a second mapping of the same memfd: ParamInit; GetPanelSize's errors and sizes;
every call with nothing open; every Open error in ValidateOpen's order (all fields bad, each fixed
in turn); the request on the page; BUSY; the Open event (rect, arg) and a foreign handler; live
edits (insertion, deletion, replacement: index, length, caret, `str`, both buffers); a stale
request's block; caret moves (one event per unit); a live block being written (odd count) skipped,
then taken; a dropped line break and the cut at max (with a surrogate pair) written back to the set
block; SetText / SetCaret / SetTextGeometry errors and the set block; Done (UpdateText, PressEnter),
Close (PressClose), sceImeClose (`abort_seq`); filters accepting, refusing and calling SetCaret
meanwhile; a handler that calls back into the library. The stops in forked children: no page,
end 3, an unknown end, a text field then a panel, a panel then a text field, the multiline option
(after an invalid text answered INVALID_TEXT). The two sides joined: the launcher's own
`dialog_host.h` and `osk.h`, and a title that handles the events as title E does: two letters in an
empty field, a letter after a cursor move, one after given text, and one typed inside the title's handler.

Controls: `IME_MUTATION` 1..19 (`system/libs/ime.c`), each required by the Makefile to fail: the
work alignment check skipped, PanelSize without over-2K, the delta's index 0, a torn live copy
taken, a refused filter's output used, SetText writing no set block, Done sending PressClose, Close
writing no `abort_seq`, no page answering 0, the page's one-request rule skipped, another handler
served, one caret event per move, line breaks kept, the handler called with the lock held (an
alarm reports the deadlock), work not synced, the multiline stop skipped, no first UpdateText, a set that changes nothing written,
a dropped edit left in the launcher's field. `system/test_ime.c` (the keyboard, 18 checks) is
unchanged; it now links `ime_dialog.c` for the shared page.

## On the board

- `20261107-210449-system` (`run-a`): the title opens the keyboard of user `0x10000000`, asks its
  resource ids, calls `sceImeUpdate` and reads the pads and mouse each frame; it reads its
  Addressables `settings.json` and `catalog.bin`, looks up `PSN_PrxUpdate`, and stops at
  libSceNpManager `3Zl8BePTh9Y` (`sceNpCheckCallback`, named by hash) from
  `Il2cppUserAssemblies.prx+0x2ea019c`.
