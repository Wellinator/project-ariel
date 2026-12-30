# Design system screens: who is playing, Settings (Users, Advanced) and Storage

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

### Who is playing
- **When:** after the boot, when the console has more than one user or log in automatically is
  off (`PRODUCT.md`, "Users on the console"); with one user and the setting on (the default) the
  boot goes straight to Home. The first run comes before it. No title art behind it (nobody's
  library is open yet): the water alone.
- **Layout:** the wordmark at its place; "Who is playing?" (Headline) at x 96, y 276; one row of
  users from x 96 at y 400: a **192 px avatar circle** (the avatar's baked picture,
  `shell/design/avatars/`) and the name under it (Body, 28 px below), tiles 48 px apart;
  "Add user" last, an `empty-card` circle with a 1 px `surface-line` edge and a drawn plus
  (56 px, 4 px lines, `tide-dim`, ink when focused). Under "Add user" a Label line says what it
  makes; the illustrative note at the note's place (right 96, y 832).
- **Focus:** the 4 px focus ring 6 px outside the circle, and the name turns ink and SemiBold
  (shape and contrast, not hue alone); the others' names stay `tide-dim`.
- **Keys:** left and right move (no wrap); confirm logs the focused user in ("Log in") and the
  layer fades to Home (400 ms; reduced motion switches at once); on "Add user" ("Add") it
  starts the new user: the avatar first, then the name (the author's order, 2026-11-14; no
  source found for the PS5's). Back, the section keys, the favourite and Home do nothing on
  the users: there is nothing behind the question.
- **Add user, the avatar (U5):** the same layer, the title "Choose an avatar" and the row of
  the set's avatars in the users' places (192 px circles, 48 px apart, the same focus ring; no
  names under them: they are pictures). Focus starts on the next of the set, so a console's
  users differ unless chosen otherwise. The Label line says "Then a name, with the on-screen
  keyboard."; the hints are "Choose" and "Back" (right button / Esc). Left and right move (no
  wrap); confirm opens the on-screen keyboard with that avatar; Back returns to the users with
  "Add user" focused. The keyboard's Close returns here, the same avatar focused; its Done adds
  the user and focuses it in the users' row. Hooks: `?who=1&pick=1&psel=0..2`.
- **Avatars** are pictures with their own fixed colours, never a theme role; mint is never in
  one (focus only). The crop is the circle (closest to the PS5; chosen under the author's
  "prossiga", 2026-11-13).

### Settings, Users
- **Where:** a category of its own on the Settings rail, "Users", after Controllers and before
  System (the author's choice, 2026-11-14; the PS5 has a top-level users category in its
  Settings, recalled, not read from a source). The rows follow the console's users, so one added
  on Who is playing shows here at once.
- **Rows (U6a):** one per user, the name as the label and "Playing" as the value of the one
  logged in; then "Log in automatically", a switch, On by default (`PRODUCT.md`). Source line:
  illustrative (the users are examples; nothing persists).
- **Panel:** a user row shows that user's avatar as a 192 px circle (the size of Who is playing)
  with the avatar's name under it in Label `tide-dim`; the switch shows every user as a 96 px
  circle with the name under it, 32 px apart, and a Label line saying what the boot does next
  ("After the boot: Home" with one user and the switch on, "After the boot: Who is playing?"
  otherwise).
- **A user's list (U6b):** confirm on a user (a chevron, hint "Select") opens a glass list under
  the row, the Theme's: "Change avatar" (focused), "Rename", "Delete" (the author's choice,
  2026-11-15); back closes it. **Change avatar** goes over Who is playing's avatar row ("Choose
  an avatar", the user's avatar focused, the line "The avatar of <name>, shown when the console
  asks who is playing."); Choose saves it and Back keeps it, both back on the user's row, nobody
  logs in or out. **Rename** opens the on-screen keyboard with the name and the caret at its end,
  the label "Name" instead of "Your name"; Close keeps the name, Done saves it. Settings is
  hidden under both layers. The row, the panel and "Playing" change at once.
- **Delete (U6c):** asks "Delete <name>?" in place of the rows, as "Close <title>?" does: two
  rows, Keep (focused, so a blind press deletes nothing) and Delete, no countdown, the sections
  hint hidden; back keeps the user (the author's choice, 2026-11-14). The panel says the user's
  saves go too and that it cannot be undone; with Delete focused the avatar fades as a closed
  title's picture does. The user playing can be deleted: the console then asks who is playing,
  or, with one user left and log in automatically on, logs that user in by itself, as after the
  boot. The last user cannot be deleted: a toast says the console keeps one user at least (both
  the author's choices, 2026-11-15; no source read for the PS5's rules). After a delete the focus
  is on the next user, or the one before.

### Settings, System (About)
What the console is, who made it and the open-source projects it stands on, each with its licence
(the author's choices, 2026-12-19). The data (the version stamped in the image, the name, the
projects and their licence texts) is the main track's, read from the image by
`shell/launcher/about.h` (since 2026-12-19; a stand-in with sample values before it).
- **Rows, in System:** "System Software" (its page: the next section), the value "ArielOS · <version>" (the commit stamped in the image,
  "ArielOS · 0.4 (3a4b5c6d)" in the stand-in); "Contributors" (since 2026-12-22, in place of "Created by"),
  the first contributor's name ("Wellinator"; "<first> and <n> more" with several), a chevron, no source
  line; "Source code", the official repository, in full
  ("github.com/Wellinator/project-ariel", shipped with the version and the credits; also in the panel's
  note); then Graphics,
  Processor, Memory, Base system; last
  "Open-source software", the value "<n> projects" and a chevron. Each row's note in the panel, as
  every Settings row. Not known data says "Not known". While the data is the stand-in's samples,
  the source line of System Software, Source code and Open-source software reads "Sample data: the image does not carry
  it yet" (no claim the board backs); main's data reads "Read from the board".
- **A value wider than its row** (any Settings row; only "Source code" today): unfocused, it starts
  after the label and is clipped at the right padding with a 32 px fade, never "…"; focused, it holds
  1.0 s, slides left at 60 px/s (200 ms eased start and stop) until its end meets the right edge, holds
  1.5 s, slides back, and repeats; the label stays, the value is clipped to its own box, faded on each
  side where text is hidden. Reduced motion: no slide (`shell/launcher/slide.h`).
- **The list, in the rows' place** (as Advanced's WGP map opens there): confirm on "Open-source
  software" shows the header "Open-source software" (Body semibold, a storage's titles' header) and
  one Settings row per project, the name as the label and its licence's short name as the value
  ("GPL-2.0", "MIT"), the first focused; it scrolls, clips and fades as a storage's titles. The panel:
  the project's name, "Licence: <short name>. Select to read its text.". Hints Back and Select.
- **The contributors' list, in the same place** (the author, 2026-12-22): confirm on "Contributors" shows
  the header "Contributors" and one Settings row each, in `launcher/about.h`'s order (the creator first),
  the name as the label and the role as the value ("Wellinator · Creator"; no role: no value); it scrolls,
  clips and fades as the projects' list. The panel: the name, "Role: <role>." ("A contributor to Project
  Ariel." with none). The hint Back alone: a contributor opens nothing. Back returns to "Contributors".
- **The reader, in the same place:** confirm on a project shows its name as the header and its
  licence text in Body `ink`, continuous: the file's paragraphs (lines between empty lines) joined
  and wrapped to the column (x 548, 664 wide, the rows' text), an empty line between paragraphs, 17
  lines from y 244 (40 px each, down to the rows' box's foot). The text is read and wrapped once when
  it opens, never per frame. Up / down scroll one line (a held direction repeats), the shoulders one
  page (17 lines); the scroll stops with the first line at the top and the last line at the foot.
  A thin position bar at the column's right edge (x 1236, 4 wide, the 680 px of the lines): the track
  in `surface-line`, the thumb in `tide-dim`, its height the shown share (at least 32 px), its place the
  scroll's share; no bar when the text fits. A text that cannot be read: one `tide-dim` line, "The
  licence text could not be read.". The panel: the project's name, "Licence: <short name>. Up and down
  scroll a line, the shoulder buttons a page."; the hint Back alone (no shoulder prompt in C yet).
  A licence shared by several projects is shown once per project, under each one's name.
- **Back** returns step by step: the text to the list (the same project focused), the list to
  System's rows ("Open-source software" focused). Leaving Settings' rows closes both.
- **In C (2026-12-19):** `shell/launcher/about_screen.h` (state, words, rules), `about_draw.h` (the
  list and the reader; deviation: the bar's ends are square), `settings.h` (the rows), `home.h`
  (`nav_about`, `settings_scene`); `shell/about_test`.

### Settings, System Software (the system update)
The system's version and its update (the author approved the screens on 2026-12-27). The state is
the main track's (`shell/launcher/update_run.h`); the screen only shows it and asks for its acts.
- **The row:** the first in System, "System Software", a chevron. Its value is the version, or what
  waits for the user: "Update available", "Downloading 45%", "Ready to install", "Installing...",
  "Restart to finish". Its panel gives the installed version and the other one.
- **The page, in the rows' place** (as About's lists): the header "System Software", then the one
  thing that can be done now, "Check for Updates at Start" (On / Off, confirm flips it) and
  "Installed version". The first row by state: Check for Updates; Cancel; Download Update (its
  size); Cancel Download (the percent); Install Update; Installing... (dim, the ring and no fill:
  nothing to confirm); Try Again, only when trying again can help, else Check for Updates. Once
  installed: Restart Now and Later alone.
- **The panel says the state** in one title and short sentences. Downloading: Storage's bar, filled in
  `ink`. Installing: no figure exists, so the launch screen's moving segment. "Do not turn the
  console off." and a reason why nothing starts are in `ink`, the rest dim. No source line.
- **The question:** Install Update asks "Install ArielOS <version>?" in the rows' place, Not Now
  focused; the panel says not to turn the console off. Try Again after an install that failed asks
  the same. No Cancel once the install writes.
- **Held meanwhile:** no title starts (a pop-up says why); Restart and Power off are off with the
  value "Installing an update", in Settings, the bar's menu and the WGP map. With a title open nothing is
  installed (the panel asks to close it), and Restart Now asks Power's question first. When an
  install fails and something of it still writes the drive, all this stays until the writing
  ended, and so does "Do not turn the console off yet." in the panel, in `ink`, whatever is done on the page.
- **A row that changed by itself** does nothing for 0.5 s (a choice), so that a confirm meant for
  "Cancel" never restarts the console.
- **Back** returns to the row and closes a failure; leaving the page stops nothing. The two pop-ups
  name the page and do not open it.
- **In C:** `shell/launcher/update_screen.h` (words, rules), `update_draw.h`; `--dump-update` draws
  each state on samples. Checked by `shell/update_screen_test`.

### Storage
Copying titles between the console's storage and a USB drive (`sdk/PROPOSAL-title-copy.md`,
approved 2026-11-19; design step 2). The PS5's flow (playstation.com, ps5-extended-storage,
level 4): moving and copying are actions on a title, in its Options; deleting by storage lives in
Settings > Storage. No file browser. Prototype: `shell/design/home.html` (the hooks in its header,
"storage"); every number in it is illustrative (the launcher reads `statvfs`, the library's
titles and `dirsize`).
- **Options (title page):** the storage actions that apply come first, a 1 px `line` rule under
  them, then the title's settings: "Copy to console storage" (a title on a drive), or "Move to USB
  drive" and "Delete" (a title on console storage). The SDK samples have none. An action that
  cannot run now stays in the list, dim, its value saying why ("No USB drive", "<title> is
  copying": one copy at a time), and the focus skips it. Opening focuses the first one that can.
  What the page draws under the menu's box is cut (flat glass: it would show through), as under the
  power button's menu; the backdrop and its scrim stay.
  The title's settings (the author, 2026-12-19): Frame rate cap ("Off", "30 fps", "20 fps" at
  60 Hz, the mode's refresh / 2 and / 3; `launcher/rate_cap_text.h`), for every library game with
  a title id, so each has an Options button even with no storage action (then no rule above it);
  a titles.conf entry (an SDK sample) has no setting and no Options button. Confirm steps the
  value (the last wrapping to Off); the menu stays open, the value changing in place; it is stored
  for the title's next start, not applied to a title already running (the Home menu over it does
  that). While it is focused the menu's foot (the prototype's `.foot`: a 1 px `line` rule, 12 px
  above and 8 px below the text, 20 px in) shows one note in Label `tide-dim`, wrapped to the foot's
  width: "A cap can slow a title that counts frames instead of time, or lower its resolution."
  The foot's room is kept whenever the menu holds the item, so moving the focus moves nothing (the
  menu grows up from its fixed foot; growing with the focus would move every item). A value not
  saved is said in a toast ("The frame rate cap was not saved"; it holds until the launcher
  restarts); a test library (`--games`), kept in memory on purpose, says nothing. A change in the
  Home menu shows in Options at once.
  Last, for a title that has some, "Patches": a chevron and no value, since it opens a screen of its
  own (hint "Open"; the author, 2026-12-27); its note in the foot: "Optional changes tested for this
  title: more speed, or another picture." See "Patches" below.
- **The question:** in the action row's place (the facts, the row and the art note hidden; the
  logo stays), at y 548, in the grammar of "Close title?" and "Delete <user>?": the question in
  Body semibold, under it one Label `tide-dim` line with the sizes, up to the message dialog's
  column (1154 px), then Settings rows (740 px): Keep (focused, so a blind press copies, moves and
  deletes nothing) and the answer. Copy: "70.3 GB · 303 GB free on console storage. The copy on
  USB drive 1 stays." Move: one row per drive, the label "USB drive 1 · exFAT" and its free space
  as the value; a drive that cannot take it is dim with why ("Read only" for NTFS, "A file is over
  4 GB" for FAT32, "Not enough space", "Already there") and skipped. Delete: "48.6 GB on console
  storage. Its saves stay; this cannot be undone." Back keeps the title where it is; the hint
  names the focused row ("Keep", "Copy", "Move", "Delete"). While the title's size is still counted
  (the launcher walks its folder when Options opens) the sizes line says "Size counting" in place of
  the size, and Copy and the drives' rows are dim with "Counting"; Delete names only the storage.
- **Progress (the title page):** the same place: the state in Body semibold ("Copying to console
  storage", "Moving to USB drive 1", "Paused while playing"), the message dialog's line (D2: the
  `.fbar` track and fill, the rate at its right in Body, tabular, 24 px apart; the fill eases
  240 ms between the helper's lines, none with reduced motion), the amount in Label `tide-dim`
  ("23.2 of 70.3 GB", a move adds "USB drive 1: do not remove it"), then one row, "Cancel copy",
  focused. Cancel asks first: "Cancel copying <title>?", Keep copying focused. No Play, Favorite
  or Options on the page while it copies; Home's card still plays it, and the copy pauses (3A).
- **A delete's progress (2026-12-23, the author's request):** the same page, bar, rate and amount
  row, counted in files, with no "Cancel copy" (a delete that runs cannot be cancelled): "Deleting
  from USB drive 1", "312 of 721 files". While there is no share to show, the launch screen's
  segment (a quarter of the track, mint, once in 1400 ms) sweeps the track and the amount says why:
  "Counting the files", "Preparing" (the drive is opened for writing), "Finishing" (the last file is
  gone, the drive is being closed). Never 100 % before the end's own line; then "Deleted from USB
  drive 1", "100%", for 1000 ms, the time to read two short lines, so a delete of one file is seen
  too. The hold is on the title's page only, and any press ends it and does what it does. The part
  of a move that deletes its source is the same: "Deleting from console storage: 312 of 721 files".
- **A drive that does not answer:** the line is "USB drive 1 is not answering", the amount "The
  delete ends when it answers or is removed." ("The move", "The copy"), and bar and segment stand
  still.
- **Progress elsewhere:** the Library cover carries the same bar, 6 px, 16 px in from the cover's
  sides and foot, on `sea-glass-strong`, a delete's too, with its segment; Home's card chip and the
  storage's list say "Copying 33%", "Moving 33%", "Deleting 43%" ("Deleting" with no share) or
  "Paused".
- **The end:** a toast: "<title> copied to console storage", "<title> moved to USB drive 1", or why
  it stopped, one per `ariel-copy` status: "Not enough space on <storage>: nothing was copied"
  (no-space), "<drive> was removed: the copy stopped" (source-gone), "<drive> is FAT32: a file is
  over 4 GB" (too-large-for-fat32), "<title> is already on <storage>" (exists), "Copy cancelled:
  nothing was kept" (cancelled), "The copy stopped: a read or write error (io 5)" (io, its errno).
  A copy in leaves the drive's copy (read only, the PS5's "Copy"); the title then plays from the
  console. A move ends with the title playing from the drive.
- **Settings > Storage:** a category after System. One row per storage, "Console storage" and
  "USB drive 1 · exFAT", the value its free space ("303 GB free"); NTFS says "Read only"; a drive
  being written says "Do not remove". The panel: the storage, one line on what it holds or why it
  can be pulled, the used share as one 16 px pill bar (titles `ink`, other files `tide-dim`, a copy
  coming in the focus colour, free the `line` track) with its key, then the facts in Label (Total,
  Titles "8 titles, 675 GB", Other files, Free, File system, "· read only" for NTFS). No "Safely
  Remove": a drive is read only except while a title moves onto it (a deviation from the PS5's
  row, recorded in the proposal). While the titles' sizes are still counted (the launcher
  walks each folder when Storage is shown) Titles reads "8 titles, counting" and Other files
  "Counting", and the titles' part of the bar grows as each size comes in.
- **A storage's titles:** confirm replaces the rows with the storage's name (as a question's line)
  and its titles as rows, the largest first, the size as the value ("Copying 33%" for the one
  copying); left or Back returns. The panel shows the cover (192 px, the card radius), the size
  and where it plays from. Confirm asks "Delete <title>?" in place of the rows (Keep focused; the
  cover greys with Delete focused, as a deleted user's avatar). A second copy (the drive's after a
  copy in) is deleted alone (**not done in the launcher**: that copy is not listed, so it cannot
  be deleted from Settings; the deviation below); the last copy takes the title out of the library. NTFS titles and a
  title copying have no action: no confirm hint.
  *Launcher deviation (2026-12-01, step 4):* the drive's copy left after a copy in is not listed
  in the launcher (the library holds one folder per titleId: the console's real folder takes the
  link's place, so the drive's copy is registered nowhere), so it cannot be deleted from
  Settings; the prototype lists it on its drive as "a second copy". Deleting the console's copy
  brings the drive's back at the library's next read.
- **Delete on every storage (2026-12-23; pictures approved by the author the same day).** The
  author's rule: any user content can be removed after a confirmation; NTFS stays as it is. Where it
  differs from the lines above, this is what the launcher does; the prototype does not have it yet.
  - *Options:* a title on a USB drive or on the internal SSD has "Copy to console storage", then
    "Delete", with the same question ("61.2 GB on the internal SSD. Its saves stay; this cannot be
    undone."). On NTFS Delete is dim, "Read only". While another title is worked on, the dim rows
    say what is done with it: "<title> is copying", "is moving", "is being deleted", "is waiting".
  - *The row "Internal SSD"*, when it is mounted, between "Console storage" and the USB drives, as a
    USB drive's: free space, panel, titles, Delete. In a sentence it is "the internal SSD". Moving
    or copying to it is not offered. Nine rows fit, so an eighth USB drive has no row beside it.
  - *Damaged titles* (a folder in a title's place that cannot be played) are listed on their storage
    only, after the games, by folder name, the reason as the value: "No eboot.bin", "No param.json",
    "Damaged param.json", "No title ID". The note: "<reason>: it cannot be played, so it is not in
    the Library." They are looked for only while Storage is shown, never under a title.
  - *What else goes:* the title's folder is listed first; until then the row Delete is dim,
    "Checking". Games inside are named after the sizes: "This folder also holds: <names>. Everything
    in it is deleted.", as many as the lines hold, then "and N more". A folder that games are
    registered from: "The whole games folder goes. Everything in it is deleted." In Settings the
    panel says it while Delete is focused. If the games changed since, nothing is deleted, a
    notification says "<title> was not deleted: the games in its folder changed", and the question
    is asked again. A folder that must stay: Delete "Not available", "It cannot be deleted: <why>."
    While a delete works on the internal SSD no folder is listed: Delete "Waiting", "Its folder is
    read when the internal SSD is free."
  - *An answer that waits* for the report or for the open title ("Paused while playing") is cancelled
    on its page or in its storage's list, where the hint is "Cancel delete" ("Cancel copy"); no
    question. A delete that runs cannot be cancelled, and there is no trash bin.
- **Not drawn (deferred by the author, 2026-11-19):** the same title on two drives. One copy is
  used, the first registered; the other is not listed anywhere (the proposal, "Not handled yet").

### Patches
- **What:** a title's own optional changes, from its option file (`sdk/CONTRACT-title-options-ui.md`).
  The name is the author's (2026-12-27). No title and no patch is known to the code by name, and
  **no number is a limit**: the lists grow with what the community adds (the author, 2026-12-27).
- **Where:** one screen in two places, the title page's Options and the Home menu over the title,
  the same rows, words and rules (`shell/launcher/patches.h`). A title with no patches, or whose
  rows are not known yet, has no entry in either and no message about it.
- **Layout:** Settings' three columns. On the page the crumb is the title's name, the logo, facts
  and actions are not drawn, and the picture behind is blurred as in the sections. With two
  categories or more they take the rail, each with its count; with one, the rail's place shows the
  title's cover and the rows are focused at once (in the Home menu they are the Patches
  group's own rows, under no heading: `DESIGN/overlays.md` "Home menu").
- **Categories:** the file's own word for each patch ("Shadows"); without one, Speed or Picture by
  its kind. They stand in the order they first appear in the file, their patches in its order.
- **Keys:** the categories are focused on opening from the page (from the Home menu, a category's first patch); right or confirm enters the rows; Back returns to
  the categories, then to the menu, on its item. In the rows left / right move one value and stop at
  the ends, confirm goes to the next and wraps. A held direction repeats, over a title too.
- **Rows:** the name, cut with "..." (whole in the panel), and the value, at most 380 px. A mark
  follows the value only when there is something to know: "1080p · next start" (stored, the open title
  runs another), "On · not applied". Both lists scroll in their box (y 166, 788 tall), the next row
  showing, faded past their ends as a storage's titles.
- **Panel:** the whole name (three lines at most), the note; at its foot under a `line` rule, "Choice 2 of
  3" or "Range 50 to 100", "Default", "Running now" (the title open), then one sentence in ink: "A
  change counts from the title's next start." (the Home menu's sentences say "game"), "A change counts at once." (in the Home menu
  only: from the page it is always the next start), "Not applied at the last
  start: it does not fit this title's files. The title ran without it." (or "another patch changes
  the same thing"), "The last changes could not be saved. They are kept
  until the console restarts." (the save is every patch's; a pop-up says it too:
  "The titles' options were not saved"), "The change could not be made: there is no room for it.". When the launcher does not
  know whether it was applied, nothing is said. A category: "12 patches, 2 changed."
- **The list may change while it is open** (an update of the title, its file): the focus stays on its row, or its
  category. When that is gone it goes to the start, and nothing pressed counts until the new focus has
  been drawn.
- **A long note** is read with the right stick, up / down (the author, 2026-12-27; the shoulders do
  nothing here): one line as the stick leaves its still zone, then up to 14 lines a second, by the
  tilt; whole lines, stopping at the ends, back at the top when the focus moves. The hint "More
  text", only when there is more, left of the hint row: an "R" between two small arrows in the
  48 px prompt circle. A 4 px bar at the note's right shows the place.
- **Notification (approved and built 2026-12-27):** "Patches are off: this version was not tested", with the
  title's name and icon; once per version, only to a user who had changed one, on the launcher's screens
  (found over a title, it waits for Home).
- **In C (2026-12-27):** `patches.h` (state, rules, strings), `patches_draw.h` (the page, GPU quads),
  `home_menu_draw.h` (over a title, CPU), `patches_tune.h` (the title track's rows), `patches_test`,
  `patches_tune_test`.

### Settings, Notifications
The console's Settings > Notifications, the rows the author agreed on 2026-12-22
(`sdk/PROPOSAL-notifications.md` 4A and 5A; Sony support, read 2026-12-22, level 4). A category
after Performance, eight rows, no source line (the user's own settings, as the HUD's and the GPU
clock's). A two-valued row (On / Off, Always / Not during games) flips on one press of confirm
and is saved at once, as the console's Settings toggles (the author, 2026-12-22); a failed save
shows the banner "The notification setting was not saved". Display Time is a slider in the HUD
rows' grammar (confirm adjusts, left / right a step, confirm or back keeps the value shown; the
hints Back and Done):
- **Allow Pop-Up Notifications:** On / Off, On. Off: no banner pops up, on the system's screens
  or over a title; each notification is still kept (the bell's list, below); turned off while one
  is up, it ends at once, unseen.
- **Show Preview:** On / Off, On. Off: the banner shows the type's name over the source, not the
  message (`DESIGN/components.md` "Notification banner").
- **Display Time:** 2.4 s / 4 s / 8 s / 12 s, 4 s (Ariel's values, the author's; no source gives
  the console's); right is longer; it holds from the next pop-up.
- **One row per type:** Downloads and Copies, Storage, Reports, Settings, System: Always / Not
  during games, Always (the console's per-type "turn off automatically while you're playing
  games"; the videos and broadcasts cases have no counterpart). Not during games: none of that
  type pops up while a title is on the screen; each is kept, unseen, for the list, and does not
  pop up after the title; one up when the title starts ends then, unseen (step 4,
  `DESIGN/overlays.md` "Notification banner over a title"). Each row's note says so.
- **Not offered:** Play Sound and Haptic Feedback (no notification sound and no pad vibration
  yet: no row that changes nothing); Do Not Disturb (the bell's list's head, below).
- **Kept:** one file each, one line, beside the HUD's in `<root>/system_data/priv/arielos/`
  (`notif-popups` "popups on|off", `notif-preview`, `notif-time` "time 2.4|4|8|12",
  `notif-games-<type>` "<type> always|not-in-games"); a missing or refused file reads as the
  default. In C: `shell/launcher/notif_set.h`, `settings.h`, `home.h`, `launcher.c`
  (`NAV_NOTIF_SET`); `shell/notif_set_test`.

### The notification list (the bell's panel)
The console's notification list (`sdk/PROPOSAL-notifications.md` step 5, option 6A, approved):
the newest first, one opens on confirm, Square deletes the focused one, Options then "Delete All
Notifications", Do Not Disturb at its head, the unseen marked. A notification that did not pop
up (Allow Pop-Up off, Not during games, Do Not Disturb) is still in it. It is not a screen of its
own: the bell beside the power button opens it as a panel hanging under the bell (the author,
2026-12-23, in place of a Settings category and a Home menu row: "the primary menu list is
growing too much"); its look, focus and motion are in `DESIGN/components.md` "Notification
bell", over a title in `DESIGN/overlays.md` "Home menu". The rules below are Ariel's where the
console's page says nothing (2026-12-23):
- **Order and window:** the newest first (a post or its last update), at most 7 shown under Do
  Not Disturb, the window following the focus; the focus keeps its notification when others
  come or go, and a deleted one leaves it at its place (the next, or the last).
- **Seen:** opening one marks it seen; focusing it does not. The bell's counter counts the rest.
- **Square** deletes the focused one at once, with no question (the console's page names
  none); its pop-up, if up, ends at once.
- **Delete All** (Options) asks first, Keep focused: the launcher's grammar (a delete asks,
  Settings > Storage). It keeps Do Not Disturb as it is.
- **Do Not Disturb:** mutes every pop-up, on the system's screens and over a title, until it is
  turned off or the console restarts (not kept in a file: off at every start); each
  notification is still kept, unseen. Turning it on ends the one up, unseen; turning it off
  pops none of them up later. A title's dialog answer still pops up (as with Allow Pop-Up off).
- **The banner's Home cue:** Home while a banner is up opens the bell's panel on that
  notification, opened: on a system screen with no title open the bar's; with a title kept open
  behind Home the Home menu over Home, opened on its bell's panel; over a title the Home menu's,
  the same way. While a title launches or a notice is up Home does not open it, and the cue is not drawn.
- In C: `shell/launcher/notif_list.h` (rules and view), `notif_panel.h` (the counter and the
  panel's layout), `notif_list_draw.h` (GPU), `home_menu_draw.h` (CPU), `notify.h` (`notif_dnd`,
  `notif_open`, `notif_delete`, `notif_clear`, `notif_unseen`), `home.h` (`nav_panel`,
  `ui_open_notif`), `home_menu.h` (`bell`, `HM_LIST`), `launcher.c` (`NAV_NOTIF_LIST`);
  `shell/notif_list_test`.

### Settings, Advanced (the WGP map)
Which of the graphics chip's WGPs are on, version 1 (the contract: `research/bc250-cu-count-control.md`,
"Version 1: what the UI track builds now"; the request: `TODO/power.md`). The launcher reads and
writes only through `system/libs/wgp_map.h`; the map applies at the next start (`wgp-boot`) and is
checked at its end (`wgp-check`). Prototype: `shell/design/home.html`, `?sec=settings&cat=advanced`
(the hooks in its header); the screen was shaped with the author over an impeccable critique
(2026-12-15).
- **Where:** a category of its own, "Advanced", after Storage and before Power. Its first row, "WGP map"
  (then the GPU clock and the temperature limit, below),
  the value the shown map's compute units ("36 compute units", "Not known yet"), a chevron. Its
  panel says what an SE and an SA are and that the positions are the hardware's switches, not
  places on the chip, then the status line; the SEs' bars and the key under it.
- **The map, in the rows' place:** confirm opens it. A header in Body semibold, "WGP map · <status>"
  (`wgpm_status_name`), and one Label `tide-dim` line: "<N> compute units · " then what is next
  ("switch WGPs, then Apply", "<n> changes, not applied", "at the next start, <m> now", "this start
  could not use the map", "this start ignored the map"). Four lanes, one per SA in mask order
  (SE0 · SA0, SE0 · SA1, SE1 · SA0, SE1 · SA1), each a Settings row (720 wide) with the SA's name, five
  slots and the SA's CUs as the value; a wider gap between the two SEs. No die picture: positions are
  mask bits, and where a WGP sits on the die is not known (the contract's research, point on the
  positions).
- **A slot (one WGP):** 72 x 36, radius 10, two 24 px chip glyphs side by side: one WGP is two CUs,
  switched together (the author's choice, 2026-12-15). On: an `ink` fill, the chips solid in the
  ground's colour. Off: a 2 px `tide-dim` outline, the chips in outline. On and not checked yet:
  `ink` at 45 % with an `ink` stroke. Failed the health check: a 3 px diagonal strike, on or off, no
  colour. Changed and not applied: a 24 x 4 bar under the slot. Focus: the mint fill, no ring (a
  small target, "Focus"); the chips keep saying on (solid) or off (outline). Not known: `empty`, the
  chips faint. The factory map has no mark of its own: the slot's panel says it, and Restore factory
  shows it in place (the author, 2026-12-15).
- **The key:** one Label line under the lanes with only the marks on screen: "On, 2 CUs", "Off",
  "Failed", "Unchecked", "Changed"; one line holds four, so with five "Changed" goes (the header's
  "<n> changes" names it).
- **Rows under the key:** Apply (shown with changes, or dim with why: "Not known yet", "Not on this
  start", "One column on in every row", from `wgpm_can_apply`/`wgpm_check_map`); Restart now (a
  pending map and no changes, the Power category's question); Cancel the new map (pending); Restore
  factory ("24 compute units", or dim "In use" / "At the next start"). Focus moves from the last lane
  down into them.
- **Panel:** a slot: "SEx · SAy · WGP w · 2 CUs", a note ("On" or "Off", "after Apply" when changed,
  "added to" / "removed from the factory map", the check's result at the run's clocks), the SEs'
  bars (each SE's CUs on 0..20, the other SE as a tick) with "Uneven: SEx is the slow half" when they
  differ, the contract's pairs sentence and "Switching only changes this draft; Apply saves it.".
  Apply: the contract's checked sentence, "Kept if it passes, dropped with one restart if not.
  Nothing restarts now.", the bars and the contract's power sentence. The contract's three sentences
  are `WGPM_TEXT_PAIRS`, `WGPM_TEXT_CHECKED`, `WGPM_TEXT_POWER`, word for word.
- **Questions, in the rows' place** (the grammar of "Delete <user>?"): switching on a WGP that failed
  ("Switch on WGP <w> of <SA>?", Keep it off focused, `wgpm_needs_confirm`); Restore factory
  ("Keep this map" focused); back with changes ("Discard <n> changes?"). Switching off a row's last WGP
  is refused with a toast, "Each row keeps one WGP at least" (`WGPM_E_EMPTY_SA`).
- **Override:** when the kernel command line or fused hardware sets the map, the header says the
  start ignored the map, the panel says why, and Apply saves for when the override is gone.
- **Under the key:** 24 px more before the first row (the author, 2026-12-15: the focused
  row's ring almost touched the key).
- **In C (2026-12-15):** `shell/launcher/wgp_screen.h` (state, words, pad) and
  `shell/launcher/wgp_draw.h` (drawing; its header lists the deviations: slot radius 14,
  square-cornered chips, the strike as 2 px steps, no warning triangle, no 28 px semibold);
  `shell/wgp_screen_test`.
- **Not in version 1:** a count per title (version 2).

### Settings, Advanced (the GPU clock)
The clock every title starts at and the temperature limit above which the board drops to 1000 MHz
(S13; the contract and the rules are the power track's: `TODO/power.md`, "For the UI track: the GPU
clock row", `sdk/PROPOSAL-manual-gpu-clock.md` "The contract for the UI track" and "Amendment 1",
`system/libs/gpu_clock.h`). Two rows under the WGP map; no row in the Home menu over a title. The
pad follows the prototype's row kinds (the author's choice, 2026-12-18).
- **GPU clock, a choice:** the value the saved point ("1500 MHz"), a chevron. Confirm opens a list
  under the row (`.smenu`: 720 wide at the rows' x, 12 px under the row, `sea-glass-strong`, 1 px
  `surface-line` edge, radius 22, padding 8; an item 8 px 20 px, Body, radius 14), the five points
  1000, 1250, 1500, 1750, 2000 MHz, the saved one's 12 px dot at the item's right, focus on it.
  Up / down move, confirm saves the focused point, back closes and keeps the saved one. The rows
  under the list are not drawn while it is open (flat glass: their text would show through). It
  takes effect at the next title's start, and the panel says so.
- **Its panel:** the note (every title starts at this clock from the next start; higher clocks use
  more power and heat the board more; above the limit it runs at 1000 MHz until it cools 10 °C
  below it), then 16 px under it one status line in `foam-ink`: "Limited by temperature now: 1000 MHz
  until the board cools to <limit − 10> °C."; "The last change failed: <the setter's answer as it
  came>"; "This system does not set the clock: the choice is kept, nothing is applied."; or "Now
  <MHz> MHz" (", the launcher's" with no title running). A refused file: "The saved choice could
  not be read, so 1000 MHz is used."
- **Temperature limit, a slider:** the value the saved limit ("85 °C"), no chevron. Confirm adjusts:
  the value between the prototype's two chevrons (`CHEV_L`, the value, `CHEV`, 12 px apart, 22 px),
  left / right one degree in 65..100 (a held direction repeats), confirm or back ends and keeps the
  value shown (one write); the hints Back and Done. It takes effect within a second.
- **Risk colour:** neutral from 65 to 85 (85 is the tested cutoff and the default), then rising one
  step a degree from `hud-held-2` at 86 to `hud-held-3` at 100 (the 15 values between in sRGB). It
  colours the row's value while the row is not focused (a focused row's text is always the
  ground's), and the panel's value.
- **Its panel:** the note (above it titles run at 1000 MHz until the board cools 10 °C below it; a
  change holds within a second), then by value: "The tested limit, and the default." (85), "Under
  the tested 85 °C." (65..84) or "Past every tested value: nothing says the board is safe above
  85 °C." (86..100); from 65 to 69 the neutral hint "Below 70 °C the clock may stay at 1000 MHz
  until the title ends." Under the note the value in Headline (its risk colour, `foam-ink` while
  neutral) and the scale: Storage's 16 px bar the panel's width, the `surface-line` track, 65 to
  the value filled (`tide-dim` up to 85, the value's risk colour past it), the tested value's tick
  (2 px `foam-ink`, 6 px past the bar), and 65, 85, 100 12 px under it (Label, `tide-dim`).
- **No source line** on the two panels (the author, 2026-12-18): no dot and no "Read from" / "Done by"
  words at the panel's foot.
- **In C (2026-12-18):** `shell/launcher/gclk_row.h` (words, risk colour, pad), `settings.h`
  (the rows), `home.h` (`gcr_list_draw`, `gcr_adj_row_draw`, `gcr_limit_vis`), `launcher.c`
  (`gcr_save`: the write, never inside the navigation, which runs on copies of the state);
  `shell/gclk_row_test`. Not drawn: the list's blur, shadow and 160 ms opening (as Options' menu).
