# Design system overlays over a title: the on-screen keyboard, the Home menu, Power, the message dialog, why a title ended, the performance HUD and the notification banner

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

### On-screen keyboard
Typing with the pad: a user's name (U4, 2026-11-14) and a title's text field. Pad first: aligned
columns, never a PC keyboard's stagger. The grid and the button on each key follow the PS5's
keyboard (the author's picture of the PS5's and the PS4's, 2026-12-22, level 3); the colours, the
type and the focus are Ariel's. The author approved the prototype's previews on 2026-12-22.
- **Keys:** 11 columns, 6 rows. Four rows of characters, the digits always there:
  `1`..`0` `@`; `q`..`p` `#`; `a`..`l` `"` `/`; `z`..`m` `-` `_` `?` `!`. Two of functions: Shift (2 wide),
  `ABC` (2), `@#:` (2), `à` (1), Space (2), Delete (2); left (2), right (2), Close (3), Done (4).
  Not there, having nothing behind them: the microphone, the motion pointer, the options. Enter
  and the up / down arrows come with multiline text (D5b).
- **Two sizes of the one grid** (the prototype's `kGeo`; everything is placed from the panel's
  origin, so moving the panel changes the origin only):

  | | A name (the launcher) | Over a title |
  |---|---|---|
  | Panel | 1760 x 514 at (80, 504) | 793 x 408, 96 more with the text field's head; bottom centre, 48 from the edge |
  | Keys | 148 x 72, 10 apart, 16 inside the panel | 65 x 60, 6 apart, 9 inside |
  | Letters | Body | Label |
  | Plate | `sea-glass-strong` | `deep` at 90 %: no veil under it |

  793 x 408 is libSceIme's own panel size (`research/libSceIme-spec.md`, GetPanelSize, level 3).
  Both plates: 22 px radius, 1 px line.
- **A name's head:** the wordmark; the avatar's circle (192 px) at x 96, y 196; from x 336 "Your
  name" (Label, dim, y 220) and the name in Headline (y 264) with a 3 px ink caret (it blinks;
  reduced motion holds it), no form box: a 2 px `surface-line` rule at y 340 and under it a Label
  line, the help or the refusal in ink at left, the count ("6 / 16") at right. A scrim darkens the
  water from y 430 down.
- **Over a title:** the panel and nothing else, so the title stays in view: no veil, no scrim, no
  hint row, no avatar, no title's name ("Text field" below).
- **Moving it** (over a title only; the author, 2026-12-22, `sdk/PROPOSAL-osk-move.md` 1A to 4A): the
  right stick pushes the panel off what the title shows under it. Nothing within the still zone, the
  larger of the pad's dead zone and 34 of 127 (XInput's right-stick dead zone, so a pad that reports 0
  neither creeps nor loses R3 to a nudge); past it the speed grows with the tilt, to 1200 px a second at full tilt, a diagonal no faster. It
  stops 48 px from each edge of the screen. The place is kept until the title closes, for its next
  keyboards too; a new title starts at the bottom centre. Everything of the panel moves with it, the
  strip too. R3 pressed while the stick is out of the still zone does nothing (no accents), nor when the stick comes
  back with R3 held. A name's keyboard never moves. Speed and memory are Ariel's own (no source for
  a PS5's). The rules in C: `shell/launcher/osk_move.h`. On a PC, the prototype: Shift and the arrows.
- **A key** is a faint tile of the key cap's shape (10 px radius, the theme's `surface-line` at
  37.5 % with a 1 px line at 58 % on its top edge), so the grid reads without 54 glass boxes. The
  function keys are Label `tide-dim` with drawn icons for Shift, Space, Delete, left and right;
  Done is Label SemiBold ink. Shift turns `mint-focus` (locked fills its arrow). The layer in use
  (`ABC`, `@#:` or `à`) is underlined, 3 px of the focus colour, as the PS5's ABC tab.
- **The button on the key:** its top right corner (8 px, 6 px in) carries the PlayStation's label
  for it on every pad: L2 Shift, R3 accents, a triangle Space, a square Delete, L1 / R1 the cursor,
  a circle Close, R2 Done; the PC's key when a PC keyboard was used last. Text in 18/600 (the HUD
  table's `hud-group`), a shape 18 px; dim, no disc. Under the 28 Pixel Floor on purpose: a reminder for the hands, never
  the only name of a key. There is no hint row.
- **Focus:** the small-target rule: the focused key fills mint with abyss-ground text, no ring.
  It starts on `q`. Left and right wrap within the row; up and down keep the column (a wide key
  keeps the column it was entered from, so down then up returns to the same key).
  A held direction (the D-pad or the left stick) repeats as in Navigation: after 400 ms, then
  every 120 ms, until released (the author, 2026-11-24; the PS5's own timings have no source).
  The action buttons act once per press.
- **Buttons by position** (the consoles' own where a source says so; sources below): bottom
  types the focused key; left deletes before the cursor; top is a space; right closes without
  saving, back to the avatar choice (the name stays as it was); L1 / R1 move the cursor; R2 is
  Done; L2 is a capital; R3 is the accents (`à`). Keyboard keys: Enter, Backspace, Space, Esc,
  Q / E, R, Z, A.
- **Capitals:** once = the next letter, twice = locked, again = off (the PlayStation's rule);
  the first letter of a name is a capital by itself, on any layer (`É` from `à` too); a title's
  text field has none. ÿ, ß and µ have no Latin-1 capital and stay small.
- **Layers (Latin-1 only, the atlas):** the digits' row never changes. `à` or R3 swaps the letters
  for every accented one of Latin-1 and `ß` (the last key empty) for one character typed (a space
  or a sign too), then back; `@#:` holds the signs (`.` `,` `'` on its first row; the picture does
  not show the PS5's, the order is Ariel's) until `ABC` or `@#:` again. The PS5's ABC has no `.`,
  `,` or `'`: followed (the author, 2026-12-22).
- **Variants:** the bottom button held 400 ms (the repeat's delay) on a letter opens a strip of its
  accents over the key: the ground at 97 % (keys lie under it), 22 px radius, 8 px padding, 64 px
  items 8 apart (48 and 6 over a title), kept inside the panel's edges; left and right choose (the ends
  stop), bottom types on its release, right or left (Close, Delete) closes it. The key it came
  from keeps the 22 % accent tint (chosen, not focused). A tap on a letter
  with variants types it on release, every other key acts on the press; a press that the keyboard
  closes under (Close, Done) types nothing later, and one a refused Done leaves still types on
  release. The rules in C: `shell/launcher/osk.h` (K1, 2026-11-24).
- **Limits:** 16 characters ("16 characters at most"); Done with no letter (empty, spaces,
  or signs and digits alone) says "A name needs one letter". Bytes or characters is still
  open (`PRODUCT.md`).
- **Sources** (level 1 = the maker's own document): PlayStation Vita TV manual, "Entering
  text" (L1 / R1 cursor; Square deletes before the cursor; Cross types; Circle closes; Shift
  once / twice), level 1; PS4 manual, "Entering text" (R2 confirms; Circle closes without
  confirming), level 1; Windows Insider build 26120.2130 (gamepad layout: X backspace, Y space,
  keys aligned in columns for the controller), level 1; the author's picture (above) shows on the
  PS5's keys L2 Shift, R3 accents, Triangle space, Square delete, L1 / R1 the arrows and R2 Done
  (level 3; it shows no button for typing or closing). No PS5, Xbox console or Switch page was
  found. Valve's
  Daisywheel is not used. The comparison: `.impeccable/mocks/decision/keyboard.html` (local).
- **Cost in the renderer:** 1 plate + 54 key tiles (rounded shapes, four widths a size) + atlas
  glyphs + 5 icons.

### Home menu
- **Opening:** a Home press while a title runs (the PS5's model: a press opens the menu, held
  1.0 s goes to Home with the title still open). The veil (`deep` at 80 %, so the rail's dim words read over a white
  picture; the dialogs' stay at 72 %; the author, 2026-12-29) fades in and the columns rise 16 px
  into place (260 ms, `ease`; the launcher switches at once so far); Resume, a second press, or Back in Game or on the rail reverse it, so the
  game comes back from under the glass. Reduced motion switches at once. The running screen's
  own stand-in text fades out under the menu.
- **Head:** the wordmark and, on its line, the title's own name in Headline at (276, 46), cut with
  "..." 24 px before the bell; no "This title", no time played, no status pill (the author, 2026-12-29).
- **Groups** (the author, 2026-12-28; the look, 2026-12-29): the rail (x 96, y 176) names **Game**,
  **Performance**, **HUD** and **Patches**, and the rows are the current one's alone. A group with no
  row is not there. The focus in the rows: the current group has the quiet fill (`surface-line`,
  ink). In the rail: the focus fill, no ring; no row is focused and the rows' glass is at 70 %, as
  Settings'. On the bell: the current group keeps the quiet fill and no row is focused. Left on a row
  with no value, or Back in any group but Game, goes to
  the rail; Up / Down there show each group's rows, Right or confirm enters them on the first.
  L1 / R1 go to the previous / next group, stopping at the ends as the sections do: from the rows or the
  bell its first row, from the rail its name; no hint, as on the launcher's screens (the author, 2026-12-29).
- **Rows:** a resting row has the panel's 1 px `line` edge, the focused one not. The focused row is drawn
  last: its ring reaches 2 px into the next row and stays whole.
- **Words:** the menu says "game", never "title" (the author, 2026-12-29); its panels say what a row does in
  one or two short sentences, and for how long a choice is kept.
- **Game:** Resume, focused on every opening, so a blind press returns; Close game 24 px apart ("Asks
  first"). It asks in place of the rows: the question in Body 600 ("Close <name>?"; a long name is cut,
  "Close <cut name>...?", never the "?") over two rows, Keep playing (focused) and Close game, each one's panel saying
  that progress not saved is lost; Back leaves the question, on Close game; Keep playing
  returns to the game.
- **Performance:** Frame rate cap, the running title's own: "Off", "30 fps", "20 fps" at 60 Hz (the
  mode's refresh / 2 and / 3 to the nearest whole number, a half up; 60 Hz's words when the refresh is
  not known). Left / right a value, stopping at the ends, confirm the next, wrapping. It opens on the
  value live for the title (the title page's Options do not change that while it runs), is stored for
  the title and applied at its next picture. Only for a library title with a title id and a status
  page. No warning in its panel: that is the Options foot's (the author, 2026-12-19;
  `sdk/PROPOSAL-frame-rate-cap.md` Amendment 1).
- **HUD:** Performance HUD (its level: left / right, confirm the next, Graph wrapping to Off), HUD
  opacity ("80 %": confirm the next step down, 20 wrapping to 100), HUD size ("Medium": confirm the next
  smaller, Small wrapping to Large) and HUD position ("Top left": confirm the next corner, wrapping);
  each seen on the HUD at once (the author, 2026-12-18 and 2026-12-19).
- **Patches** (only for a title that has some; `DESIGN/screens.md` "Patches"): with two categories or
  more, a row for each: its name, cut before the count, how many patches it holds and, 12 px on, a chevron;
  the panel says "10 patches, all at their default." or "10 patches, 2 changed." ("1 patch, ...").
  Confirm opens the Patches screen on that category's first patch, its categories in the rail's place; Back
  goes to the categories, then to the row of the category it was left on. The rail on Patches: the panel says
  what they are. With one category its patches are the rows,
  from the column's top with no heading, and there is no other screen.
- **With no title running (U7d, 2026-11-17, the author: on Home too):** past Settings the
  tab bar's focus lands on the status pill (the accent fill of a focused tab), only while a
  user is logged in; Select opens Settings' menu under it, right-aligned at x 1824, 600 px:
  Switch user (the user's name as its value) and Log out. Settings > Users ends with the
  same two rows (after Log in automatically). With no title open neither asks: nothing ends,
  Who is playing opens at once. With a title open behind Home both ask in the Home menu's
  words ("Close <name> and switch user?"), "Keep the title" focused; Back returns to the
  menu or the rows. All Ariel's (no source read).
- **Panel:** Settings' own box: the focused row's name and what it does; with the focus in the rail the
  first row's (Patches': the group's own), with it on the bell the bell's, in every group. No picture and no source line.
- **Home with a title open:** the title leads the row, its chip reads "Open", its facts say
  "open now", and the confirm verb reads "Resume". Another title is refused with a toast until
  this one is closed. A Home press on the system's screens returns to the open title; Home held
  1 s goes to Home from anywhere. Leaving the system's screens for a title closes what was open
  on them (a menu, a sheet, the button test, the slider), and the Library keeps its focused cover
  when the open title moves to the front.
- **Without art** (a title with no art file): the prototype's running screen takes the title's
  colour and its name, as its card does, and no art note is shown.
- **Hints:** Circle, then Cross at the edge. Circle is "Back to game" in Game, in the rail and on
  the bell, where it closes the menu, else "Back" (over Home always "Back"). Cross is Resume,
  Change or Select by the row, Select in the rail and on the bell, the answer's own words in the question.
- **The notification bell** (step 5, 2026-12-23; the author asked for a bell beside the power
  button instead of a menu row, so the rows did not grow): this menu has no power button, so the
  bell takes the place it has on the launcher's screens, the top right (x 1720, y 50), with the
  same counter (`DESIGN/components.md` "Notification bell"). Ariel's: Up on the first
  row of any group, or on the rail's first, focuses it, the row losing its focus and the side panel
  naming it ("Notifications", what the bell holds); Down returns to where the focus was; Cross opens its panel, the same layout, items, foot,
  Options, question and keys as on the launcher's screens (one layout, `notif_panel.h`, painted
  on the CPU by the HUD's thread from the menu's copy: the title never waits on it); while it is
  open the rows and the side panel are not drawn under it (the CPU's flat glass would show them
  through), the head, the rail and the bell stay. Circle on its list closes it, the focus on the
  bell; Circle on the bell closes the menu as on a row; Home closes the menu from the panel too.
  It opens at once, as the rest of this menu (no motion yet). Home on a banner the HUD's thread
  drew opens the menu straight on the panel, that notification opened.

### Power
Restart and Power off from the pad alone (the author, 2026-11-22: "a small power button by the
clock that opens the two options and a confirmation; the same in Settings"; this revokes
Settings without them, 2026-11-18, and the hidden Power, 2026-11-19). All Ariel's: no source
read for the PS5's power menu.
- **The button:** a 48 px `sea-glass` circle in the top right corner (right 96, top 50: the
  status pill's height and line), its icon the standby mark (a line in a broken circle, 24 px,
  2 px stroke, round caps, ink; drawn for Ariel, no file copied). The status pill moves 8 px
  to its left. It is the bar's last stop: right from Settings' tab, past the pill when a user
  is logged in, or up from any tab as a shortcut (2026-12-02, a fresh press), and **always
  focusable**, nobody logged in too. Focused, or with its menu open:
  the focus fill, the icon in ground (a small target: no ring), the tab only current.
- **The menu:** Select opens it under the button, the pill's menu (U7d): right-aligned at
  x 1824, top 124, 600 px, items in Body: **Restart**, **Power off**, Restart focused. Left,
  right and the shoulders do nothing while it is open; Back closes it, the focus stays on the
  button.
- **The question:** each item asks first, in the menu (U7d's grammar): the question in dim
  Label over two items, the safe answer first and focused, so a blind second press never acts:
  "Turn the console off?" over **Cancel** / **Power off**; "Restart the console? The firmware
  decides which system starts next." over **Cancel** / **Restart**. With a title open behind
  Home the question names it and the safe answer is U7d's: "Close <name> and turn the console
  off?", "Close <name> and restart? ...", **Keep the title**. The safe answer closes the menu;
  Back returns to the two items, on the one asked about.
- **What Restart cannot promise:** the image writes no EFI variable, so the firmware's own
  boot order picks the system that starts; where another system comes first (the author's
  board: Bazzite on the NVMe before the pendrive), Restart leaves Ariel. The question says so
  in its second sentence; nothing is done about it (no BootNext).
- **After the answer:** the menu holds one dim line, "Restarting..." or "Turning off...", and
  nothing answers any more: the system stops the launcher (which ends its title) and goes.
- **Not on ArielOS** (PID 1 is not Ariel's init: Bazzite, the dev PC): the button and the
  menu are there, both items dim with "Not on this system" as their value, no focus, no
  question; only Back, which closes it. Nothing is ever signalled there.
- **Under the menu:** flat glass has no blur, so what the section draws under the menu's box
  is cut, not seen through it; the backdrop shows. The prototype's blur, shadow and 160 ms
  opening are polish, later.
- **Hints:** Back, then the confirm action with the focused item's own word ("Choose" on the
  two items; "Cancel", "Restart", "Power off" on the question); none once the signal went.
- **Settings > Power:** the same two items as rows, in a category of their own, the rail's
  last (after Storage). Each row carries the
  chevron and the hint "Select"; the panel says what it does ("Restarts the console, after a
  question. The firmware decides which system starts next.", "Turns the console off, after a
  question.") over the source line "Done by ArielOS" (an ink dot). Confirm asks **in the
  rows' place**, as "Delete <name>?" does: the same question (the power menu's words) in
  Title, wrapped to the rows' text width, over two rows, the safe answer first and focused
  (**Cancel**, or **Keep the title** with a title open behind Home), then the action. The
  panel follows the focused answer: "Back to Settings, nothing done." ("Back to Settings;
  <name> stays open."), "The console restarts now." / "The console turns off now." ("<name>
  closes, then the console restarts."). The safe answer and Back both return to the rows, on
  the one asked about; left, right and the shoulders do nothing under the question. After
  the action the rows' place holds the one line ("Restarting...", "Turning off..."), the
  panel says "The system is stopping.", no hint is left and nothing answers. **Not on
  ArielOS:** both rows are off (dim, "Not on this system" as the value, no chevron), the
  focus does not enter them (right and confirm on the rail do nothing, the confirm hint is
  gone) and the panel says "This system is not ArielOS: the launcher does not restart it or
  turn it off." One set of rules and words for the menu and for Settings
  (`shell/launcher/power.h`).

### Message dialog
- **What it is:** a title's own message (libSceMsgDialog, user message mode), drawn by the
  system over the title's picture (D1, 2026-11-15). It belongs to the title: it sits under the
  Home menu, waits while the menu or Home is over the title, and ends with the title.
  Illustrative, as the Home menu: the launcher cannot draw over a title yet.
- **Layout:** the Home menu's veil over the title (`deep` at 72 %), no brand, no rail, no
  panel and no centred card: who asks at the top left in Label, dim ("<title> · message"),
  then the column at x 96, 1154 px wide: the message in Body (32/40, pre-wrapped, at most
  560 px, then cut), 32 px below it the buttons as Settings rows (740 px, 8 px apart, the
  system's focus). Hints: Move (two buttons), Enter with the focused button's name, Esc with
  the cancel button's name (the second, or OK itself with OK alone and on the error dialog:
  10A), H for the menu.
- **Buttons** (AnyPS5 `6c1efc7`, `MsgDialogParam.hpp`, level 3): OK; Yes / No; None; OK /
  Cancel; Yes / No with No focused. A button's id is its place plus 1 (`MsgDialogRequest.hpp`).
  The first is focused, except Yes / No with No focused. Back answers the type's cancel button:
  the second, or OK itself with OK alone (`MsgDialogRequest.hpp:17-35`, AnyPS5's
  `ModalDialog.cpp:63-65`; `sdk/PROPOSAL-ime-dialog-channel.md` 10A, 2026-11-25, replacing D1's
  "Back does nothing"). With None no hints, and the title closes it (Ariel's, not measured on a
  PS5). The focus stops at the first and the last button (Ariel's). Type 9 (no source names it;
  `sdk/PROPOSAL-ime-dialog-channel-amendment3.md`, 11A, 12A, 2026-11-30): two rows with the
  title's own labels (UTF-8, drawn as the message), the first focused, Back answers the second; a
  label wider than its row's text (684 px) is cut with "...", and its hint to the same width.
- **The message:** at most 1024 bytes, written as text (never markup). The title's own words:
  the system adds nothing but who asks.
- **Progress bar** (mode 2, D2, 2026-11-15): the title's message, then in the buttons' place
  one 740 px line: the bar (the `.fbar` track and fill, 6 px, ink on line) and the rate at the
  right in Body, tabular ("40%"), 24 px apart. No buttons and no hints but H: the title moves
  the bar and closes it. The title's calls (AnyPS5 `6c1efc7`, `libSceMsgDialog/Export.cpp`,
  level 3): SetValue (a rate up to 100, more is refused), Inc (a delta), SetMsg (new text,
  still text), all on target 0 and only while a progress bar runs. Inc stopping at 100 and the
  240 ms ease-out of the fill (none with reduced motion) are Ariel's. The bar keeps moving
  under the Home menu: the title runs on. The parameter's own layout for this mode is not read.
- **System message** (mode 3, AR-203; the look approved by the author 2026-12-22):
  the user message's layout with one OK row, focused; Back and OK both answer it. The text is
  Ariel's words by the system message type, never the title's: type 6 (titles E and F open it,
  `research/libSceMsgDialog-spec.md`; no source gives its meaning or a PS5's words) reads "Online
  features aren't available. Ariel doesn't connect to PlayStation Network." (the author,
  2026-12-22). Other types are refused by the launcher, so they have no words.
- **Error dialog** (libSceErrorDialog, D3a, 2026-11-15): the same layout, "<title> · error" at
  the top; the text, then 16 px under it the code in Label, dim, tabular ("Error code
  0x80ED0003"), then one OK row. Facts (AnyPS5 `6c1efc7`, `libSceErrorDialog/Export.cpp`,
  level 3): a 16-byte parameter with its size, the error code and the user; one at a time; no
  result, only the status (finished); the title may close it. The words, the single OK and the
  code as 0x and eight hex digits are Ariel's: no source gives a PS5's wording, a text per code,
  or how a PS5 writes the code.
- **Save data list** (libSceSaveDataDialog, mode 1, D4a, 2026-11-15): the same veil and column,
  "<title> · saved data" at the top, the heading ("Choose saved data."), then the saves as
  Settings rows (740 px: the save's title, its date as the value), scrolled inside 560 px so
  the focus stays in view; the Settings preview panel's place (x 1288, 536 x 640, glass) shows
  the focused save: its title, sub-title (Label, dim), detail and date, and its directory
  name at the bottom. Hints: Move, Enter "Choose", Esc "Cancel", H. No saves: "There is no
  saved data." and one OK row. Facts (AnyPS5 `6c1efc7`, level 3): the parameter's items (the
  user, the title id, directory names of 32 bytes and their count) and the result (mode,
  result 0, button 1, the chosen directory) from `libSceSaveDataDialog.native/
  SaveDataDialog.hpp`; mode 1 named the selection dialog in AnyPS5's own test; a save's title,
  sub-title, detail and mtime from `libSceSaveData.native/SaveData.hpp`. Ariel's: the words,
  the date's writing ("14 Nov 2026 · 21:40"), an empty list as one OK, Back as a cancel (a
  PS5's result value for it is not read), no icon, and the display types (save / load /
  delete) not drawn.
- **Save progress** (libSceSaveDataDialog, mode 5, D4b, 2026-11-15): the progress bar's line
  (as in the message dialog's mode 2) under Ariel's words ("Saving. Do not turn off the
  console."), "<title> · saved data" at the top, and the save being written in the preview
  panel. No buttons, no hints but H. Facts (AnyPS5 `6c1efc7`, `tests/GuestSaveDataDialog.cpp`,
  level 3): the same items as the list; it runs until the title closes it, at 100 % too; a
  second dialog is refused; SetValue / Inc on target 0, a rate up to 100; no SetMsg in this
  library; after the close the result carries mode 5, result 0 and the first directory named.
  The words are Ariel's: `prog_bar_param`'s layout is not read.
- **Save data, amendments 4 and 5** (2026-12-09; `sdk/PROPOSAL-ime-dialog-channel-amendment4.md`,
  `-amendment5.md`, approved; drawn by `shell/launcher/save_draw.h`). The display type
  (save / load / delete) now picks the words: the list's heading "Choose where to save." /
  "Choose saved data to load." / "Choose saved data to delete.", the bar's "Saving. Do not turn
  off the console." / "Loading." / "Deleting.". A save list may start with a "New saved data"
  row (no value; focused, the panel shows "New saved data" alone); only saves with a whole
  record are rows. The row's lines follow the title's item style: style 2 one line (title,
  "date · size" at the right); styles 0 and 1 two lines, the sub-title (Label, dim) under the
  title, "date · size" on the first line (0) or the second (1, Label); the size is the save
  folder's, written as Settings writes sizes ("1.2 MB"). **Save message** (mode 3): the
  message in the heading's place, then the message dialog's rows ("OK", or "Yes" and "No",
  the first focused); the hint OK with the focused label, no Back hint (Back does nothing);
  the panel the first save named, if any. Its words (stand-ins, Ariel's; the console's are in
  no source): "There is no saved data.", "Save / Load / Delete this data?", "Overwrite this
  saved data?", "Not enough free space to save.", "The saved data is corrupted.", "Saved." /
  "Loaded." / "Deleted.". Not drawn: the title's icon for the new item (20A), the value the
  title passes with "not enough space".
- **Text field** (libSceImeDialog, D5, 2026-11-17; the panel, 2026-12-22): the on-screen keyboard's
  compact panel over the running title. Its head, 24 px in: the field's label (Label, dim) or the
  refusal in its place (ink), "n / max" at right, the text under them in Title (32/600) on one
  line, the caret always in view; the Done key carries the title's enter label. libSceIme's panel
  is the keys alone: the title gets every change and draws the text itself. The text starts as
  the title's, the caret at its end, the letters small. Done (Enter on the key, R, R2) gives the
  text back as typed,
  empty too; Close (Esc, the right button) cancels. Facts (AnyPS5 `6c1efc7`,
  `libSceImeDialog/Export.cpp`, `src/PadKeyboard.cpp`, `tests/GuestImeDialog.cpp`, level 3):
  a size of 1 to 2048 UTF-16 units; typing stops at the size; line breaks are dropped; a
  second field while one runs is busy; end statuses OK 0, canceled 1, aborted 2 (the title's
  Abort); a cancel or an abort leaves the title's buffer as it was; enter labels 1 Send,
  2 Search, 3 Go, otherwise Done; the keyboard starts small. Ariel's: the look, the label and
  the placeholder ("Type here": AnyPS5's Param carries neither), the other dialogs refused
  while it is up, Home doing nothing over it (as over the system's own keyboards). A field the
  title opens while the Home menu is already up waits under the menu, which keeps the pad until
  it closes (Ariel's). The performance HUD is hidden while the keyboard is up and back when it
  closes (the author, 2026-11-24: the keyboard is the system's modal layer).

### Why a title ended
- **What it is:** the system's own notice when a title ends abnormally
  (`sdk/PROPOSAL-title-end-notice.md`, decided 2026-11-13; the codes in `docs/ERROR-CODES.md`): the
  launcher comes back to Home with it. A close from the Home menu, Home held and a normal quit show
  nothing, as the PS5 shows nothing for a game the user closed. The look is Ariel's: no source
  gives the PS5's crash dialog.
- **Layout:** the message dialog's grammar over Home: the veil (`deep` at 72 %) over the backdrop,
  which is the ended title's (it leads the row); Home's own words, brand, tabs and pill hidden
  under it. No brand, no rail, no panel, no centred card. At the top left in Label, dim, who it is
  about: "<title> · stopped". The column at x 96, 1154 px wide: the code's summary in Body, ink,
  with a full stop (the table's first line), under it the subject in Body, dim (the second line:
  "libSceNet sceNetSocket"), both at most 160 px; 16 px under them "Error code AR-201" in Label,
  dim, tabular (the error dialog's line); 32 px below, the actions as Settings rows (740 px, 8 px
  apart, the system's focus).
- **Actions:** Close (focused on opening, so a blind press dismisses) and Details, which shows the
  log's line 32 px under the rows in Label, ink, pre-wrapped, at most 10 lines (360 px), then cut,
  and becomes "Hide details"; the focus stays on it. Back closes. Home does nothing over it (it is
  on Home already). A new launch drops it. Since the error report (`sdk/PROPOSAL-error-reports.md`
  step 4b) a third row, "Save report", sits between them: it writes the report to ARIEL-GAMES or a
  USB drive. Once this notice's report is saved the row reads "Report saved" and Enter's hint
  goes (pressing again would only fill the folder with copies); after a failure or with no drive
  it stays "Save report" and tries again. Sending the log to Ariel's server is not designed.
- **The save's status line** (the author, 2026-12-19): one line, 32 px under the rows, in Label,
  the sentences the system gives unchanged. While saving, "Saving the report" in dim with the
  USB sign's dot (the focus token, 8 px, pulsing 100 to 30 % every 1400 ms) in the column's left
  padding, centred on the line, so the text never moves. The result, "Saved to ..." or "Report
  not saved: <reason>", in ink: it is what the user came for. "Plug in a USB drive to save the
  report" and "A report is still being saved" in dim. No error colour: the system has none.
- **Hints:** Back "Close", then Enter with the focused row's name; none for Enter on "Report
  saved".
- **Motion:** none: it is there when Home comes back, as the message dialog appears at once.
  The one exception is the save's dot, which pulses while the report is written.

### Performance HUD
- **What it is:** the system's frame-pacing and machine readout over a running title
  (TODO/now.md T3; `shell/launcher/hud_draw.h`, the model `shell/launcher/hud.h`), drawn on the
  CPU into the launcher's overlay plane. Levels: Off, 1 FPS, 2 the three columns, 3 the columns
  with more rows and the trace. "Three columns" is the author's choice of 2026-12-18 in an
  impeccable round (`.impeccable/surfaces/shell-launcher-hud-draw-h.md`). History: the
  MangoHud-style panel (2026-11-17/18) and the top bar "C · the edges" (2026-12-18) were both
  rejected by the author on 2026-12-18 as monochrome, overloaded, badly placed and with type out
  of harmony.
- **Type:** the HUD's own table (`shell/font/hud.afn`, `tools/fontc` `HUD_STYLES`), the one
  exception to the 28 Pixel Floor and Four Entries rules: `hud-lead` 40/600 (48 px line) for
  each column's lead value, `hud-value` 24/600 (32) for every other number, `hud-unit` 24/400
  (32) for units, inline labels and the trace's caption (one size beside the numbers),
  `hud-group` 18/600 (24) for the column names in capitals. The atlas's digits are tabular.
  These are Large's; each size has its own four, so text is never resampled (the author,
  2026-12-19): Medium 32/600 (38), 20/600 (27), 20/400 (27), 14/600 (19); Small 24/600 (29),
  16/600 (21), 16/400 (21), 12/600 (16; 12 px is the floor). The line heights keep Large's
  ratios to the size, rounded: 1.2 for the lead, 4/3 for the others.
- **Size:** Large / Medium / Small = 100 / 80 / 60 %, Medium by default. Every other measure
  below (the padding, the columns and their gap, the rule and its gap, the line gaps, the
  trace's height and line, the radius) is Large's times the percent, rounded to whole pixels;
  plates 780 / 624 / 468 px wide at levels 2 and 3. Large is drawn bit for bit as before the
  sizes.
- **Plate:** one, in a corner of the screen, Top left by default ((96, 64), where it always
  was): its side edge 96 px from the screen's side, its top or bottom edge 64 px from the top or
  bottom, at every size and level (the author, 2026-12-19; level 1, narrower, anchors to the
  same corner). `hud-plate`, `drawing-panel` radius (16 px at Large), no edge; 28 px at the
  sides, 20 at the top, 22 at the bottom (Large). Level 1 as wide as its one line (90 px high
  at Large); levels 2 and 3 780 px wide, 197 and 345 px high (Large; Medium 624 x 161 / 283,
  Small 468 x 123 / 215).
- **Level 1:** one line: the FPS in `hud-lead` with "fps", then, 32 px after the widest
  "000 fps", the temperature in `hud-value` with "°C" (the author kept the temperature here).
- **Columns (levels 2 and 3):** FRAME | GPU | HEAT, read across like a table, 220 px wide and
  32 px apart. Each is headed by a 3 px rule in its group's hue (`hud-frame`, `hud-gpu-hue`,
  `hud-heat`) and, 10 px under it, its name in `hud-group` in that hue; then its lead value in
  `hud-lead` with its unit; then rows in `hud-value` with the unit in `hud-unit` after them and,
  where the unit does not name the number, a label in `hud-unit` before it. FRAME: the FPS; the
  last screen time (ms); "1% low" (fps); level 3 "p99" (ms). GPU: GPU % (GPU time over screen
  time); the applied clock (MHz, then "limited" in tide-dim while the temperature limit holds
  it); the CUs ("CU"); level 3 "latency" (ms, submission to the screen, p50). HEAT: the
  temperature (°C); "limit" (the user's limit, °C).
- **Fixed places:** every item starts at a fixed x (a column's edge, or after its fixed
  label); numbers are left-aligned there, so only a value's own unit moves when its digit count
  changes.
- **Trace (level 3):** under the columns across the plate (724 x 64). Its caption above it, in
  `hud-unit`: "frame time, last 200" at the left, "N vbl late · max X ms" right-aligned, the
  words tide-dim, the numbers foam-ink. The last 200 screen times, oldest at the left, sample s
  at s / 200 of the width; 0 at the bottom, the top at the largest sample and never under 50 ms
  (2026-11-17: a stall rises to the top instead of MangoHud's 49.9 ms plateau). A 2 px line in
  `hud-frame` over the GPU time per frame as an area in `hud-gpu` (a gap at a sample of unknown
  GPU time; the author's option A of 2026-11-19); one 1 px reference at 33.3 ms (two vblanks at
  60 Hz) in foam-ink at .18; no axes. A picture enters at the right once the next is shown.
- **States:** values are the ones at the last picture shown. Heat near the limit (within 5 °C
  of the user's limit): the temperature's lead value (and level 1's temperature) in
  `hud-held-2`. The picture on the screen late (held past the recent median of vblanks plus half
  a period): the last screen time counts its time on the screen, the trace ends in a live
  sample of that time, and the last screen time, the live segment, the caption's late count and
  its max (when the live sample is the max) are in `hud-held-3`; the rightmost position is the
  cue for an eye that does not tell the hue. When the next picture comes the sample is finished
  at the value it reached and returns to `hud-frame`. No data yet: "--" in tide-dim, its unit
  kept. A value past its cap: ">999" / ">9999".
- **Opacity:** one choice for the whole HUD, plate and text together: 100 / 80 / 60 / 40 /
  20 %, 100 by default (`shell/launcher/hud_opacity.h`; the author, 2026-12-18, who accepted
  that the low steps are hard to read over a bright picture). Chosen in the Home menu's "HUD
  opacity" row and in Settings > Performance ("HUD opacity", a slider: confirm adjusts, left /
  right a step); one value, kept in `<root>/system_data/priv/arielos/hud-opacity` ("opacity
  <N>") for the next titles and across a restart, and passed to the HUD through the title's
  status page (`system/libs/frame_ring.h` `hud_opacity`). Every premultiplied pixel is scaled
  once the drawing is in 8 bits; at 100 the HUD is unchanged bit for bit.
- **Size and position:** chosen the same way, right under "HUD opacity" in the Home menu and in
  Settings > Performance ("HUD size", "HUD position"; no source line), seen on the HUD at once,
  kept in `hud-size` ("size large|medium|small") and `hud-position` ("position
  top-left|top-right|bottom-left|bottom-right") beside the opacity's file (a missing or unknown
  value reads as Medium and Top left), passed through the status page (`hud_size`,
  `hud_corner`).
- **Not used:** mint (focus only), blur, motion, edges, axes.

### Notification banner over a title
The system's pop-up over a running title (`sdk/PROPOSAL-notifications.md` step 4, option 5A;
the card itself: `DESIGN/components.md` "Notification banner"). Drawn on the CPU by the HUD's
thread in the overlay plane's layer (`shell/launcher/notif_draw8.h`, `hud_live.h`), the same box
the launcher's screens draw (`notif_box.h`): the same card, place rules, motion and Display Time.
The decisions below are Ariel's (2026-12-23, no source gives the console's).
- **What pops up:** the console's settings. Allow Pop-Up off, none. Each type set "Not during
  games" (Settings > Notifications) does not pop up while a title is on the screen; it is kept,
  unseen, for the list, and it does not pop up later when the title ends. Do Not Disturb (the
  list's head) mutes every one. With no layer for the banner (the HUD's thread not running) none
  pops up over that title, so none runs out unseen.
- **A pop-up up when the title starts** goes on over the title from where it was (no second
  slide-in) and ends at its own time, unless its type is Not during games: then it ends at the
  title's start, unseen.
- **Place against the HUD:** the HUD's corner wins. The banner keeps its place rule (top right,
  moved to the bottom right when it would meet the HUD), judged against the HUD's whole rectangle
  (its largest size, every level) at the HUD's corner, whatever the HUD's level: the rectangle is
  the HUD's at every level, so turning the HUD on never covers the banner and the banner never
  jumps. With the HUD at the top right the banner sits at the bottom right; at any other corner,
  the top right. Checked apart at every corner on 1024 x 600 to 3840 x 2160. A corner changed in
  the Home menu moves the banner at the next turn.
- **Order, bottom to top:** the title's picture, the HUD, a title's dialog (the keyboard, a
  message, saved data), the banner, the Home menu. The banner is the system's, so it stays over
  the title's dialog; the Home menu is the system's modal layer and veils it as it veils the HUD
  (the console's control center covers the screen; whether its pop-ups show over it has no
  source). Under a dialog the HUD is hidden as before; the banner is not.
- **Motion:** as on the system's screens (in: 24 px slide with a fade, 200 ms; out: 160 ms fade),
  drawn once per vblank period while it moves, nothing while it stands; the card is drawn once
  and moved and faded as one picture. No reduced-motion setting yet.
- **A title's own icon:** as on the launcher's screens, the title's Storage card scaled to the
  64 px column (nearest), the same pixels. The loop copies them out of the launcher's atlas (its
  CPU copy, in RAM for the launcher's life) once per hand-over and passes them with the box; the
  HUD's thread draws them and never reads the atlas or GPU memory. A title the library lacks, or
  one with no icon0, or above 2160 lines (the column past 128 px): the empty square, as on the
  launcher. System posts: the type's icon.
- **Memory held under a title:** the banner's picture (`hud_live.h` `nb_pic`, 1600 x 640
  ARGB8888: 3.9 MiB) and the icon's three 128 px buffers (192 KiB), static in the launcher for its
  whole life, a banner up or not. A box past the picture (from about 2400 lines at 16:9) is not
  drawn, and its pop-up is not marked seen.
- **Seen:** over a title a pop-up is marked seen at its end only if the HUD's thread drew it.
- **The Home cue** is drawn over a title too (since step 5), the same ring and house as on the
  launcher's screens (the prompt's disc and 1 px ring from `prompt.h`'s geometry, baked on the
  CPU), and a system post's line that only repeats its type's name is left out here too (the
  same box): Home while a banner the HUD's thread drew is up opens the Home menu on its bell's
  panel, that notification opened.
- **Not judged yet:** the banner on the board (the author's batch: a title that posts, the HUD on,
  the banner and the HUD apart, no change in the title's frame times beyond the HUD's noise).
