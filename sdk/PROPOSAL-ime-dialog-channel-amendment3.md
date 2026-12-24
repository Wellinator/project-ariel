# Proposal: how a title's text field reaches the launcher, amendment 3 (2026-11-30)

Split from `sdk/PROPOSAL-ime-dialog-channel.md` (at most 500 lines, `docs/DOC-RULES.md`); its Facts,
options 1 to 10 and Amendment 2 (the message, error and save data dialogs) are there.

## Amendment 3: the title's own button labels (message type 9), 2026-11-30

Status: **approved 2026-11-30** (the author: "Prossiga"): 11A and 12A, as recommended. Written by the UI track at the title E track's request
(`research/libSceMsgDialog-spec.md`, "Open", on `title-e`): "if the titles' type 9 is to run: the
page would need the two labels (UTF-8, the title's)". The author asked for it on 2026-11-30 ("A
trilha do titulo e havia pedido esse recurso", then "Prossiga" to write it). Nothing is implemented
before the approval (`CLAUDE.md` rule 4).

### Why

Titles A, E and F open their message dialogs with button type 9 and two labels of their own (read at
their Open call sites by the title E track; table in `research/libSceMsgDialog-spec.md`). The page
has no field for the labels and the launcher refuses a type above 4 (`dialog_host.h`), so the
library stops there (a named stop). Until a type 9 dialog can be shown, no real title reaches the
message dialog drawn by D6 on the board: title D's types 0 and 1 run, but where D opens one is not
known.

### Facts

- **The titles** (`research/libSceMsgDialog-spec.md` on `title-e`, read from the executables, the
  meanings inferred): `userMsgParam` is 0x30 bytes, `buttonType` @0, the message @8, and @0x10 a
  pointer to the title's two button labels, set only with type 9 (A, E, F). E reads buttonId 1 as
  the first label; A, E and F read result 1 as "canceled".
- **No source names type 9.** AnyPS5 knows types 0..4 only (`libSceMsgDialog/include/MsgDialogParam.hpp:19-23`,
  level 3) and has no labels; Kyty has no MsgDialog.
- **The nearest source is another platform**, PS Vita, not PS5: SDL 2's Vita backend (zlib licence,
  under `private/references/Kyty-4733b7e/source/3rdparty/sdl2/sdl2/src/video/vita/SDL_vitamessagebox.c:36-67`)
  sets the user message's `buttonParam` to a `SceMsgDialogButtonsParam` with `msg1`, `msg2`,
  `msg3` text pointers for its three-button type. That a PS5's type 9 is the same shape with two
  labels is a guess (level 1); the layout behind @0x10 is the library's to read at a title's own
  call site, not the page's.
- **Neither label's maximum length is in any source.**
- **Back.** `.native` makes Back choose each type's cancel button, the second for types 1, 3 and 4
  (Amendment 2, Facts, "Back", level 3). For type 9 nothing says which button cancels, or whether
  Back answers "canceled" instead.

### Options

**11. The labels on the page**

- **11A. Two UTF-8 fields appended to the page**, `btn_label[2][128]` after `ans_dir` (the
  runtime's, written inside the `req_seq` count with the rest of the request; cleared by every other
  request). The page grows by 256 bytes, 26776 to 27032; no offset before it moves, so kinds 1, 2
  and 5 and the title E track's offset checks stay as they are. 128 bytes each is Ariel's own bound
  (no source; the drawing cuts long before it, below). The launcher refuses (end 3) a type 9 whose
  label is empty or has no NUL in its 128 bytes, the same rule as a save name.
- **11B. The labels inside `msg`**, after the message's NUL: no growth, but one field with two
  meanings (as 6B).

**12. Back on type 9**

- **12A. Back answers the second button**, as for types 1, 3 and 4 (the nearest sourced rule:
  `.native`'s cancel button is the second wherever there are two). Ariel's extension to a type no
  source names; declared in `docs/PS5-ALIGNMENT.md`.
- **12B. Back answers "canceled"** (`end` CANCELED): what the titles' result 1 suggests, but no
  source says a PS5 gives it, and the library has no sourced result for it (it is a named stop
  today).
- **12C. Back does nothing**: the player must pick a label. No source either.

### Concretely (11A, 12A)

| Kind | Library, mode | Request (runtime) | While up | Answer (launcher) |
|---|---|---|---|---|
| 3 message | MsgDialog, mode 1, type 9 | `mode`, `button_type` 9, `msg`, `btn_label[0]`, `btn_label[1]` | nothing | `end` OK, `ans_button` 1 (first label) or 2 (second); Back = 2 (12A) |

- The drawing (UI track): two button rows as type 3's, the labels in place of "OK" and "Cancel", the
  first focused; a label wider than the row is cut with "...". Previews to the author before the
  commit. Label text decoded as the message (8A).
- What stays stopped: mode 3 (D3b, the system messages' words), a type above 4 other than 9, and
  any type 9 field no source explains. The library (title track) reads the two pointers behind
  @0x10 from a title's own call site, copies at most 127 bytes and a NUL into each label (a longer
  label: its own rule, a stop or a cut, from its sources), and drops type 9 from its stops.

### Who builds what

- **The UI track:** the two fields in `system/libs/dialog_page.h` (the size checks and the request
  helper), type 9 in `dialog_host.h`'s rules, the drawing in `msg_draw.h`, tests with controls; one
  step, landed on `main` after its review.
- **The title E track** (its claim on libSceMsgDialog, released 2026-11-29: claimed again): the
  labels read at the call site, the page's new helper, its test and control.
- Then the board, with the author: a type 9 dialog of title A, E or F over the title.

### To decide

11. The labels on the page: **11A** recommended.
12. Back on type 9: **12A** recommended (the nearest sourced rule).
