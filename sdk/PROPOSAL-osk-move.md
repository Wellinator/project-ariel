# Proposal: moving the on-screen keyboard with the right stick (2026-12-22)

Status: **approved 2026-12-22** ("Prossiga com as recomendações": 1A, 2A, 3A, 4A, 5A). Asked for by the author on 2026-12-22, to be done
after the keyboard's layout (step K5, `TODO/part1-phase7-ui-design-a.md`). Step 1 implemented 2026-12-22
(`shell/launcher/osk_move.h`, CPU tests); step 2 (the board: the cost, the author's try) and step 3 (5A)
are open. Of step 2, done the same day: the drawn panel is kept and copied to the new place (the dev PC took
about 30 ms a drawing). The dead zone of 2A and 3A is the larger of the pad's and 34 of 127, XInput's own for
the right stick (`XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE`, 8689 of 32767): the board's pad reports 0.

## Why

The compact keyboard over a title sits at the bottom centre. A title's text field can be there too,
and then the keyboard covers what is being typed. The player should be able to push it away.

## Facts

- The panel is already placed from one origin (`shell/launcher/osk_draw.h` `oskd_geo`, x and y), so
  moving it changes no other measure.
- The right stick does nothing on the keyboard today; its click (R3) turns the accents on
  (`shell/launcher/osk_pad.h`). The SDK gives the stick and its dead zone (`ariel/pad.h`
  `dead_zone_right`).
- libSceIme's param carries a place: `posx`, `posy` and two alignments, 0 to 2
  (`system/libs/ime.c` `struct ime_param`; the ranges: `research/libSceIme-spec.md`, "Open").
  libSceImeDialog's has the same four fields (`system/libs/ime_dialog.c`). Neither reaches the
  launcher: the dialog page has no field for them (`system/libs/dialog_page.h`; open item D5b).
- **No source we have read says** how a PS5 moves its keyboard, how fast, whether it remembers the
  place, or what the alignment values 0, 1 and 2 mean. Speed and memory below are Ariel's own.
- The keyboard is drawn by the CPU into the overlay's layer (`hud_live.h` `hud_live_osk_draw`).
  What one redraw costs on the board is **not measured**, and moving needs one per step.

## Options

**1. Which keyboards move**
- **1A (recommended).** The compact ones, over a title (`OSKD_FIELD`, `OSKD_PANEL`). The system's
  own full-width form (`OSKD_NAME`) stays: it is 1760 of 1920 wide and its page is laid around it.
- 1B. All of them.

**2. How it moves**
- **2A (recommended).** Smoothly, with the stick's tilt: nothing inside the dead zone, up to 1200
  grid px a second at full tilt (the screen's width in 1.6 s). It stops at the screen's edges with
  the 48 px margin it has at the bottom today.
- 2B. By jumps between fixed places (bottom, top, corners). One redraw a move, less freedom.

**3. The accents' click (R3) while moving**
- **3A (recommended).** Ignored while the stick is outside its dead zone, so pushing the stick hard
  does not open the accents. With the stick at rest it works as today.
- 3B. Accents move to another button.

**4. How long the place is kept**
- **4A (recommended).** Until the title closes: the next field of the same title opens where the
  player left the keyboard. A new title starts from the default place.
- 4B. One opening only.
- 4C. Saved for good, per title.

**5. The place the title asks for** (`posx`, `posy`, the alignments)
- **5A (recommended).** A second step, with its own amendment to the dialog channel (the fields
  appended to the page, no earlier offset moved). First we record what the titles really pass and
  find a source for the alignments' meaning. Until then the keyboard opens at the bottom centre.
- 5B. Both in one step. The meaning of the alignments would be a guess.

## Steps

1. The map and the move on the CPU: the stick into an origin, the edges, R3, the memory of 4A;
   tests with controls (no dead zone, no edge, R3 not ignored, place not kept).
2. The board: the cost of one redraw, measured while a title runs. If it does not fit the overlay's
   turn, the drawn panel is kept and only copied to the new place. The author then tries it with a
   title and judges the speed.
3. Option 5's amendment.

Steps 1 and 2 change no SDK API and no channel. They start after `main` has taken today's set, which
changes `shell/launcher/dialog_host.h` and `launcher.c`.

## To decide

1. Which keyboards move: **1A** recommended (the compact ones, over a title).
2. How: **2A** recommended (smooth, with the tilt).
3. R3: **3A** recommended (ignored while the stick is tilted).
4. The place kept: **4A** recommended (until the title closes).
5. The title's own place: **5A** recommended (a second step, after recording real values).
