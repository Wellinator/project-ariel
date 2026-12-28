# Design system components: focus, controls, the notification banner, navigation, hints, the backdrop, the launch screen, the boot and the first run

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

## Components

### Focus (the system's one interaction state)
- **Large targets** (title cards, covers, settings rows, the action row): a 4 px mint ring
  outside a 6 px gap at 28 px radius, and the target itself changes: a card grows from cover
  to a larger square (its icon scaled, never cut); a Library cover lifts (scale 1.04) while the others dim (brightness .82);
  a row or button fills mint with abyss-ground text.
- **Small targets** (tabs, filter tabs, sort, categories, menu items): the mint fill with
  abyss-ground text, no ring.
- **Current, not focused** (the tab or category you are in): `surface-line` fill, ink text.
- The ring slides between targets with the move (260 ms ease-out); with reduced motion it
  jumps.
- The built ring is a plain stroke; it carries no glow.

### Buttons
- **Shape:** pills (Play) and 72 px circles (Favorite, Options, Information), labelled under
  in Label type.
- **Primary:** Play, a 72 px tall pill in `sea-glass-strong` with a 1 px line, Title type,
  a play glyph; focused, it fills mint inside the ring.
- **Round:** `sea-glass-strong` circle, a 30 px stroked icon in ink; focused, mint fill,
  abyss-ground icon, the label under it turns from dim to ink.

### Chips
- **Style:** a glass pill in Label type, 2 px x 16 px padding, top right of the focused card
  ("32 h played", "New"). Only on the focused card.

### Cards / Containers
- **Corner Style:** 20 px.
- **Background:** the title's art; a title with no published art shows a frame of its own
  render (`shell/design/art/`), never an invented logo, and its name in Headline where the
  logo would be.
- **Shadow Strategy:** card at rest, card in focus (Elevation & Depth).
- **Home card:** square, the title's icon scaled to it; with no art, its name at the foot
  (Title, 28 px in; Headline, 40 px in, when focused).
- **Former wide card (Home before 2026-11-17, not used):** the hero art with a left shade gradient, the logo bottom left (40 px inset,
  at most 400 x 150), the chip top right.
- **Panels:** the Settings preview (glass, 28 px radius, 32 px padding, heading, one line of
  explanation, a visual drawn with the theme's own tokens, the value's source at its foot);
  the Information sheet (strong glass, 28 px radius, 48 px padding, slides in from the right,
  48 px from the screen's edges).

### Menus
- **Style:** a `sea-glass-strong` panel, 22 px radius, 8 px padding, a 1 px line, the
  floating-glass shadow; items 14 px radius, 8 px x 20 px, value right-aligned in dim, the
  chosen one marked with a 12 px dot in the current text colour. An item may carry a dim tag
  before the dot (the detected mode's "Detected").
- **Placement:** under its control (sort, a settings row, full width) or above it (title page
  Options); opens with a 160 ms fade and an 8 px slide.

### Notification banner
The system's pop-up (`sdk/PROPOSAL-notifications.md` step 2, option 4A: one banner at a time, the
others waiting behind it), the author's choices of 2026-12-22, drawn by
`shell/launcher/notif_draw.h` (every number here is that file's). Wired into the launcher's
screens on 2026-12-22 in place of the old toast (removed): every pop-up of the system's store
(`launcher/notify.h`) is this banner. On the system screens no HUD is drawn (the HUD is only over
a title), so there the banner is always at the top right, whatever the HUD's corner. Over a title
(step 4, 2026-12-23) the HUD's thread draws the same box on the CPU, apart from the HUD's corner:
`DESIGN/overlays.md` "Notification banner over a title".
- **After the console (2026-12-22):** the author gave a console home-screen capture and decided
  "restrict the icons to system notifications and apply the reference's learnings"; the facts,
  measured by eye, are in `docs/PS5-ALIGNMENT.md` "The pop-up's layout (observed 2026-12-22)".
- **Card:** 650 wide at 1080 lines (the capture's), 118 tall with one line of message and 158
  with two (2 x 1 edge, 2 x 20 padding, the source's Label line 36, 40 a Body line: it grows
  only when a second line exists), 82 and 122 with no source line (below); the menu's shape (22 px radius, the 1 px line edge) in the
  toast's opaque glass, 24 px x 20 px padding.
- **Place:** top right, over the status pill as the console's covers its clock and profile: its
  right edge 30 px left of the grid's right edge, its top at y 30 (the capture's distances; on a
  wider screen the 1920 grid's edge, so it still covers the pill). When the card or its shadow
  would meet the HUD's rectangle (its largest size), it moves to the bottom right, the card's
  foot at y 932 (the hint row 964 less 32); the shadow's faint outer layers reach about y 995
  there. The shadow is cut at the screen's edges.
- **Icon:** a 64 px column at the left (the capture's), its top level with the text's top, 16 px
  gap to the text. A title's notification (its source a title id) shows that title's own icon:
  the Library's art, the title's Settings > Storage card in the atlas drawn scaled to 64 px (no
  new loading path); a title with no icon, or one the library does not hold, an empty square in
  the `line` colour with a 6 px corner (no invented art). The system's notifications alone carry
  the type icon (DESIGN/icons.md; 24 px centred in the column; ink, never mint).
- **Content:** the source line in Label, tide-dim: a title's name, else the post's own title
  line (`n->title`), else its id (the library does not hold it); the system's: its title line,
  else the type's name (Ariel's choice: the capture shows only a game's). No source line when it
  would only repeat the type's name (a system post through `notif_show`, whose title line is the
  type's name: the type icon already says it; the author, 2026-12-23, "the body looks
  cluttered"): the message moves up to the text's top and the card is 36 px shorter.
  Under it the message in Body, ink, wrapped at spaces onto at most two lines (the capture shows
  two; the console's most is not known), "..." at the end of the second when it still does not
  fit. A word wider than a whole line (a path, an id) is broken after its last whole character
  that fits, never inside a multi-byte character, and goes on on the next line, with no "..."
  on the first (the author, 2026-12-22); the other screens' wrapping keeps its "..." cut. At the
  card's right end one cluster, centred on the card's height: "+N" in tide-dim when N more wait,
  then the Home cue, 14 px apart (a hint's prompt-to-verb gap); every line ends 16 px left of
  the cluster, cut to fit. Show Preview off: no text, the type's name over the source ("System",
  the title's name or id).
- **Home cue:** the Home button drawn as the hint row draws a button (the 48 px pad prompt: its
  disc in glass-strong, its 1 px ring in `line`; the prototype's `.gb` with the house) with the
  Home house, 24 px in ink, centred in it; no verb (where the capture shows the PS button cue);
  the cluster's right end, "+N" left of it. Drawn when
  `nb_show_cue` is set: on in the launcher since the list (step 5). Home while it is up opens
  the notification: on a system screen with no title open the bar's bell panel on it; with a
  title kept open behind Home the Home menu over Home on its bell panel on it; over a title the
  Home menu's bell panel on it (when the HUD's thread drew it). On the system screens the cue is
  not drawn (its place kept) where Home does not open it: while a title launches or a notice is up.
- **Shadow:** Floating glass (`0 24px 56px rgba(0, 0, 0, .45)`, Elevation & Depth) as one smooth
  profile: the CSS blur (a Gaussian of sigma 28 px at 1080 lines) of the card's rounded rectangle,
  made once on the CPU into the image atlas (`shell/launcher/shadow.h`; the renderer has no blur for
  a shape) and drawn as nine quads of it (corners, stretched edges, middle) on the GPU; over a title
  the HUD thread reads the same bytes. It reaches 74 px past the card at 1080 lines, where it rounds
  to 0. The part under the opaque card is cut so it holds through a fade.
- **Motion:** in, a 24 px slide from the screen's side with a fade, 200 ms ease-out; out, a 160 ms
  fade. Reduced motion: no slide and no fade.
- **Display Time:** 4 s by default (the store's time, `NOTIF_DISPLAY_MS`, the one number); the
  choices 2.4, 4, 8 and 12 s, the user's in Settings > Notifications (`DESIGN/screens.md`
  "Settings, Notifications"; Ariel's values, no source gives the console's). Allow Pop-Up
  Notifications off: no banner (each notification still kept); Show Preview off: as above.

### Notification bell
The notification list's way in (`sdk/PROPOSAL-notifications.md` step 5; the author, 2026-12-23:
"a bell notification button next to the power button, with a counter, that expands the
notifications when pressed"). Every look below is Ariel's: no source gives the console's (its
list lives in a control center Ariel does not have).
- **Button:** the power button's twin, 8 px to its left (x 1720, y 50 at 1080 lines): a 48 px
  `sea-glass` circle, the set's 24 px bell (`DESIGN/icons.md`) in ink; focused, or with its panel
  open, the mint fill and the icon in the ground's colour. The status pill moves 8 px left of the
  bell. Shown only where the launcher keeps notifications (always, in the launcher).
- **Counter:** the notifications not seen yet, on the bell's rim at its top right, never over the
  icon: its right edge the bell's, its bottom the icon's top (16 px above the bell's top, y 34 to
  62 at 1080 lines). A 28 px ink pill (a Label digit's 22 px ink box and 3 px each side; at least
  a circle, 7 px beside the ink, so "9+" keeps a single digit's ends: 44 px) with the number in
  Label in the ground's colour, its ink centred both ways (not the pen's advance and the line's
  box: a digit's bearings and the leading set it off the middle); "1" to "9", then "9+"; none at
  0. Ink, not mint: mint is the focus's alone. The same in the Home menu over a title.
- **Focus:** on the bar left to right: the last tab, the bell, the power button (right past
  Settings' tab lands on the bell, right again on the power button, left back); up from a tab
  still lands on the power button; down from the bell returns to the tab. Select opens the
  panel. The hint row: **Select**.
- **Panel:** a Menu (below) hanging under the bell as the power menu hangs under its button:
  720 px wide, its right edge the bell's, its top y 124, `sea-glass-strong`, 22 px radius, 8 px
  padding, a 1 px line, what is under it cut. Items (8 px x 20 px padding, Body): Do Not Disturb
  with On / Off at the right, then up to 7 notifications, the newest first: a 12 px ink dot while
  unseen, the message cut, the source line in tide-dim at the right (at most 240 px); none kept:
  one dim item "No notifications". A foot in Label tide-dim: the focused one's type (left out
  when its row's source line already is the type's name, a system post), "k of n" and "not seen
  yet", then "Options: Delete All Notifications." (the one key the hint row has no prompt for),
  or what Do Not Disturb does. The keys the hint row shows are not written again in the foot
  (the author, 2026-12-23: "duplicated hints"). The focused item takes the mint fill with
  ground text.
- **Inside the panel:** confirm on Do Not Disturb flips it; on a notification it opens it in
  the panel (its source line, its type under it unless the line is the type's name, the whole
  message; no foot: Delete and Back are the hint row's) and marks it seen; Square
  deletes the focused one at once; Options shows the one item "Delete All Notifications", whose
  confirm asks "Delete all N notifications?" (Keep focused, then Delete All), as the power menu
  asks above its rows. Back steps out (opened, Options, the question: to the list; the list: the
  panel closes and the focus is on the bell). The hint row: Delete (on a notification), Back, the
  confirm's verb (Change, Open, Select, the answer).
- **Motion:** the panel comes down 8 px while it fades in, over the move's 260 ms and curve,
  drawn by the GPU from the factor alone; only when nothing else on the screen moves. It closes
  at once.
- **Over a title:** the Home menu has no power button, so the bell takes the same top-right
  place there (`DESIGN/overlays.md` "Home menu over a title").
- In C: `shell/launcher/layout.h` (`UI_BELL_X`, `UI_BADGE_*`, `UI_NLP_W`), `notif_panel.h` (the
  counter and the panel's layout, shared), `notif_list_draw.h` (GPU), `home_menu_draw.h` (CPU),
  `home.h` (`bell_on`, `nlp`, `nav_panel`); `shell/notif_list_test`.

### Trying a display mode
One behaviour in two places: the first run's Screen step and Settings, Display, Mode (a choice
row whose list holds the monitor's modes, the detected one tagged). Choosing another mode
blanks the screen (450 ms, a stand-in, input held through it and 250 ms after), then asks
"Keep this resolution?" over two rows, Keep (the new mode) and Revert (the old one), **Revert
focused**. The panel holds the count (the new mode as its title, "Back to <old mode> in", the
seconds in Headline over the 6 px draining bar, 15 s). Revert, Back (its hint reads "Revert",
hidden while Enter already says it) or the time running out restore the old mode. In Settings
the question takes the rows' place in the grammar of the Home menu's "Close <title>?" (Body
600 over the rows), the sections hint hides and Q / E wait for the answer; a revert says
"Went back to <mode>" in a toast once the picture is back, and leaving for Home or a title
reverts too. While the list is open, the panel shows the focused mode as the first run does.

### Navigation
- **Top bar:** the wordmark at left; a `sea-glass` pill holding the tabs Home / Library /
  Settings in Body type; the status pill at right: the user playing (avatar and name) and the
  clock, no input device (the author, 2026-11-18: the time alone, with or without a pad). The avatar is a 40 px circle inside the pill's left end, 4 px clear of its
  edge, so the pill keeps the tabs' 48 px height (U7a; the author chose avatar and name in the
  pill, 2026-11-15; the PS5 shows the user's avatar at Home's corner, recalled, no source read).
  With nobody logged in (Who is playing, the first run) the pill holds the clock alone. The Home menu's pill is the same. On the title page
  the tabs give way to a crumb ("< Library") in dim Body type.
  The launcher draws the bar (step (b), `shell/launcher/home.h` `bar_draw`, `pill.h`): the tabs
  with the section's tab current and the status pill with the clock alone ("21:40", with or
  without a pad; no clock, no pill), the glass flat until the blur step. Since step (d) the
  bar takes the focus: up from Home's row or the Library's top row, on the current tab, the
  focused tab filled mint with ground text. Since 2026-12-02 (the author; refined the same day
  after the design review) left / right move the focus over the tabs and never switch the
  section: the current tab keeps its `surface-line` fill under another tab's focus, and its text
  is underlined in ink (2 px, 6 px below the baseline) so the way back stays visible. The bottom
  button or down on a tab makes it the section and enters its content (on the current tab:
  its content, as before); back enters the current section's content. The hint row names the
  bottom button's action while the bar has the focus, in place of the section's hints: **Open**
  on another tab, **Select** on the current one (when it has content), on the pill and on the
  power button (a "Sections" hint for the shoulders waits for a shoulder prompt in the
  renderer). Right from Settings' tab the focus lands on the pill when a user is logged in,
  else on the power button; left from the button lands on the pill, or Settings' tab with
  nobody logged in (the launcher has no users yet: Settings' tab). Since 2026-11-22 the corner
  holds the power button ("Power", below) and the pill sits 8 px to its left; since step 5 of the
  notifications (2026-12-23) the bell sits between them ("Notification bell", above). A shortcut, never
  named in copy: up from any tab also reaches the power button (it sits on the bar's line, so
  nothing on screen says "up"), and down from it comes back to the tab it came from. Neither
  the step from Settings' tab to the right nor up from a tab is taken by a held direction's
  repeat: a held up from the content stops on the tab, a fresh press goes on. All Ariel's: no
  source read for the PS5's top bar (the PS5 keeps power in its Control Center, recalled; here
  the Home menu's Power rail is the console's own path while a title runs).
- **USB drive being read** (the author's design, 2026-12-19): while any USB drive is being read
  (seen, mounting or scanning), the status pill holds a 24 px USB icon in ink (a stick: its
  connector and body, stroked 2 px; drawn for Ariel, no file copied) and an 8 px dot 4 px right
  of it, both centred on the pill, 12 px before the clock; the pill grows to its left. The dot
  is `mint-focus` (ink in a theme without one): the One Mint Rule's "small mint dot" for a
  thing that is on, as the launch screen's bar shows activity in mint. It pulses from 100 %
  to 30 % and back once every 1.4 s (a raised cosine, brightest when the icon appears); with
  reduced motion it is steady. The icon leaves when no drive is being read. When a drive's
  reading ends, the notification banner says the result: "3 titles on <drive>", "1 title on <drive>",
  "No titles on <drive>", or "Couldn't read <drive>: <reason>" (<drive>: the volume label or
  "USB drive N"). Over a running title nothing is drawn; a result that ended under a title
  is shown once on the return to the system screens, the latest per drive, one pop-up at a
  time. A result already there when the launcher starts (a drive read before it, the system
  disk's ARIEL-GAMES on every boot) shows no toast. The launcher draws it (`shell/launcher/usb_sign.h`) from a stand-in state until the
  main track ships the drives' state: on the board nothing shows yet.
- **Sections:** the shoulder buttons (keyboard Q / E) switch tabs at once, from anywhere the
  bar can be reached; back climbs one zone at a time (grid, toolbar, tabs).
- **Repeat:** a held direction repeats after 400 ms, then every 120 ms.

### Hints and Button Prompts
The industry's pattern (PS4 / PS5, Xbox, Switch, Steam's Big Picture; recalled, no source
read): a glyph of the button, then the action's verb, in a footer row; navigation is never
hinted. Standardized on 2026-11-17 (the author: the earlier rows
differed screen to screen).
- **One component, one service.** A hint is an action, not markup: `<div class="hint"
  data-a="ok">` with an empty glyph slot and the verb. The prompt service (`home.html`,
  `ACTS`, `promptGlyph`, `paintPrompts`) fills every slot from the last input used, so a
  screen never draws a glyph itself. The actions: `ok` (bottom / Enter), `back` (right / Esc),
  `fav` and `space` (top / F, Space), `del` (left / Backspace), `secs` (both shoulders / Q E),
  `done` (right trigger / R), `read` (the right stick, up and down / Shift and the arrows),
  `home` (Home / H).
- **The row:** right-aligned, ending at x 1824, on the y 964 line, 48 px tall, `hint-gap`
  (40 px) between hints, 14 px between a glyph and its verb. Every verb in ink, Label type,
  one weight. **The order is by role, left to right:** Home, the secondary actions, Sections,
  Back, and the confirm action last, at the edge. "Move" is never shown.
- **One fixed set of glyphs: the PlayStation's, on every pad** (the author, 2026-12-22: the
  BC-250 works as a PlayStation, so its layout is the standard, and where a button physically
  sits is up to the user). By place: cross bottom, circle right, square left, triangle top, as
  strokes in ink on a 48 px `sea-glass-strong` circle (`pad-prompt`); L1 R1 L2 R2 as Label text
  in a 40 px tab (`shoulder-prompt`); R3 only on a keyboard key (`DESIGN/overlays.md`, "The
  button on the key"). Always monochrome, at one size. There is no set per maker and no setting
  to change it.
  On a pad with other printed letters the glyph names the button's place in PlayStation terms,
  not what is printed on it (the board's Machenike prints Nintendo's letters,
  `docs/BOARD-FACTS/input-and-display.md`). The bottom button confirms and the right one goes
  back on every pad. Settings > Controllers still shows the connected pad's name.
  Home is Ariel's own glyph, a small house in the circle: no console's logo.
  The launcher bakes the circle (`.gb`'s disc and border) and the four shapes in
  `shell/launcher/prompt.h`. The shoulder tab and the Home glyph are not in the launcher's hint
  rows yet.
- **Keyboard:** a key cap (44 px tall, 10 px radius, strong glass, 1 px line, Label type);
  two keys for one action (Q E) sit 8 px apart.
- The hint row shows the pad's glyphs or the key caps after the last input used, never both.

### Backdrop (signature)
- The focused title's art cross-fades (520 ms, cubic-bezier(.2, .8, .2, 1)) to the new title
  once the focus has stood still 150 ms (a held key changes it once, where it stops); on the
  title page it un-blurs into the sharp hero (420 ms) as the logo and action row rise 16 px
  into place, and reverses on back.
- Light shafts: straight, parallel, one slant, brightest under the surface, an exponential
  fade with depth; only each beam's strength breathes.
- Dust: small motes sinking and drifting with a slow sway, a few large soft ones near the
  glass.
- **Reduced motion** (the console's own setting) stops the shafts, the dust and every eased
  move: the backdrop, the ring and the cards switch instantly; menus, sheets and the
  notification banner appear without sliding (the banner without its fade too).

### Launch screen
- Between Play and the title's first picture (the author's design, 2026-11-18): the section
  fades out (200 ms) to the title page with nothing left but the title's own art (sharp,
  under the page's scrim; without art, the ground), the logo box (the icon and the name where
  the page has them) and a loading bar on the facts' line: a 600 x 4 track in `line` and a
  mint segment a quarter of it wide sweeping across it once every 1.4 s. No progress: the
  title reports none, so the bar never fills. The HUD waits for the first picture too.
- From the title's page the scrim stays as it is; the open title coming back skips the
  screen (it already has a picture). A title that never shows a picture keeps the bar
  moving; the Home menu still closes it.

### Boot
- The lockup centred on `deep-trench`, ink and mint only. The orbit (the author's design,
  2026-11-06): the i starts upside down, mirrored about the middle of the ring's opening so
  every gap keeps the lockup's 4 units (the stem raised 14.3 degrees along the ring, the moon
  under it); the moon comes clockwise nearly all the way round (321.3 degrees) to its place as the dot while the stem settles back, both on one
  ease-out curve (1.3 s, after 250 ms), so the stem makes room as the moon lands. The stem and
  the dot both lie on the ring's circle, so each moves by a rotation about its centre. Then the
  screen fades to Home (or, on the first power-on, to the first run). With reduced motion the
  mark is already in place.

### First run
- **Columns:** the step rail uses the category item (`scat`): the current step in
  `surface-line` fill, done steps in ink with a drawn check at the item's right end, where a
  row keeps its marker; labels start at the item's 28 px padding, as in Settings (no step
  numerals).
  The question is a Headline over settings rows (72 px); the preview panel is Settings' own
  (`sprev`: the focused choice as its title, a Label note, a drawing, the source line at its
  foot). Three steps, Language, Screen and User, then the welcome.
- **Welcome:** no summary, no button, an unhurried pace (the author asked for more time on
  the water). The columns, the wordmark and the hints fade out (600 ms); the water alone for
  600 ms; the boot's lockup (360 px, centred at y 480) fades in (800 ms from 1.2 s) and its
  moon comes round the orbit into place (the boot's orbit, the stem settling, 1.3 s, from 2.0 s);
  then one word, "Welcome" (Headline, ink, centred at y 708), fades in (600 ms); 3 s later the
  layer dissolves into Home (800 ms). About 7.7 s in all. Input waits until the orbit starts
  (2 s), so the press that ended setup, or a second blind one, cannot skip it; after that any
  button goes to Home at once, and there is no way back into setup (Settings changes all of
  it). With reduced motion the mark is in place and the word is there at once, input waits
  1.2 s, then the same hold; the fades stay, as fades are not movement. The first run ends where every later power-on begins:
  the mark, then Home.
- **Language:** the six languages the atlas's Latin-1 glyphs cover, each named in itself;
  English is the default. The panel shows what the language would change: a miniature of the
  tab bar in it (three Label pills, the first in `surface-line` fill, each kept on one line), and for any language but English the question in it too (Headline, with its
  `lang`); the rest of the screen stays English and the panel says so. Every language carries
  the illustrative source line, as in Settings, System: no system call stores the choice.
- **Screen:** the monitor's modes as choice rows, the detected (preferred) mode first, tagged
  "Detected" and chosen; the panel draws what Settings, Display draws: the board's 2560 x 1080
  panel to scale with the 16:9 interface inside for the detected mode, and for any other mode
  a line saying how the monitor fits that picture is not known, so it is not drawn. Enter on the current mode
  continues ("Continue"); on another one it tries it ("Try"): the screen blanks (450 ms, a
  prototype stand-in, not measured) with input held through it and 250 ms after, then the card
  asks "Keep this resolution?" over two rows; the panel holds the count: the new mode as its
  title, "Back to <old mode> in" (Label), the seconds (Headline) over a 6 px ink bar that
  drains over 15 s (in one-second steps with reduced motion). The rows are Keep (the new mode)
  and Revert (the old one), **Revert focused**: a blind press, Back (its hint reads "Revert",
  and hides while Enter already says it) or the time running out all restore the old mode, and
  a line under the list says so. The count starts when the picture is back. The timeout is
  the safety net for a mode the monitor cannot show.
- **User** (U5b; the author's choice of 2026-11-14: a third step, the avatar first, then the
  name): a first run is a new console with no users. "Choose an avatar" over a row of the
  set's avatars in Who is playing's tiles (192 px circles, 48 px apart, the same focus ring, no
  names), from the column's padding; left and right move (no wrap; up and down do nothing);
  focus starts on the next of the set. A Label line under the row, "Then a name, with the
  on-screen keyboard."; the panel "Your user" says the console logs its only user in by itself
  and that more come from Who is playing, Add user, with the illustrative source line. Confirm
  ("Choose") opens the on-screen keyboard over the first run with that avatar; its Close comes
  back here with the same avatar focused; its Done makes the first user, logs it in and starts
  the welcome. Back returns to Screen with the kept mode. A Screen confirmed or kept goes on to
  User, no longer to the welcome.
- **Step change:** a 260 ms cross-fade; the new step slides 16 px in from the side it comes
  from (forward from the right, back from the left). Reduced motion switches at once.
- The move hint shows only on steps with more than one control; Back is hidden on the first.
