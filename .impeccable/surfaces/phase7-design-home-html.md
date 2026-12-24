---
version: 1
slug: "phase7-design-home-html"
primary_target: "shell/design/home.html"
related_targets: []
---

Scope: the system UI's home screen (the launcher's first screen), mode Operate. A static HTML
prototype at 1920x1080 of the TARGET UI (PRODUCT.md, "The prototype's rule", revised
2026-11-06). Audience and task: the player at a TV with a gamepad picks a title to continue or
start; the keyboard stands in for the pad. Content: sample Steam library art of PS5 / PC
titles from private/covers/ (labeled on screen); Cube and Triangle are real and carry a frame of
their own render (shell/design/art/, painted from each sample's CPU reference).

## Direction contract

THESIS: Revision 2 (author's review, 2026-11-06): the approved arrangement of Field Grid (one wide focused item in a row that the screen edge cuts) carried into a title-art world. Refuses flat colour fields and square corners.

OWN-WORLD: The focused title's hero art, blurred, fills the screen as ambient light; light shafts and slow marine dust in the theme's colours drift over it; glass pills and panels (backdrop blur) carry the chrome. Cards 20 px radius, focus ring 4 px with 6 px gap, 28 px radius, a plain stroke in the focus colour (no glow: the author, 2026-11-06, after the review). Noto Sans 400 / 600. Palette under review (keys 1 / 2 / 3): art-led (focus colour from each title's art, neutral cool dark glass), mono (graphite, white focus, desaturated art), aurora (deep sea-blue, mint focus).

STORY: The player sees the title they last played, large, with its art and logo, the rest as covers in one row; moves; starts one; Home held always leaves a title and brings it to the front.

FIRST VIEWPORT: Top bar at y 48: "Ariel" 600, a glass pill of tabs Home / Library / Settings, the input and clock in a glass pill on the right. "Your titles" at y 276. The row at y 336, 384 px tall: the focused card 760 px showing the hero art with the logo and a glass "played" chip, the others 2:3 covers 256 px; the edge cuts the row. Name 48 / 600 and facts at y 752; hints with key caps or a pad glyph at y 964.

FORM: Field Grid's arrangement, re-skinned on the author's review; position 5 of the ordered list for the arrangement. seed:69f0ea9b45724d78

Signature interaction: the focus card grows from cover to wide hero art while the ring slides to it (260 ms ease-out), and the whole backdrop cross-fades to the new title's art and colour.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## Library (structure round 2026-11-06, seed:dd205700457fac91, "Toolbar and grid")

Task: browse every title, filter it (All / Played / Not played / Favorites), sort it (Last
played / A–Z / Time played), mark favorites (F or the top button), open a title page
(confirm; the title page is the next screen, a notice stands in for it now). Six 2:3 covers
per row (268 x 402), a glass toolbar of filter tabs with counts at y 168, the count and a sort
menu on the right; the focused row scrolls to the top and the grid fades at both edges; the
focused title's name and facts at the foot over the hints. Filters apply as the focus lands on
them; re-sorting keeps the focused title focused, and every cover glides to its new place.
Navigation: tabs, toolbar, grid, one axis at a time; back climbs grid, toolbar, tabs; Q / E or
the shoulder buttons switch sections. The backdrop and light follow the focused title, as on
Home.

## Title page (structure round 2026-11-06, seed:323f956b6e956416, "Hero with an action row")

Task: the page a title opens to from the Library (confirm on a cover); Home's confirm still
starts the title directly (author's answer). Actions: Play, Favorite, Options, Information
(author's answers). Details show only what the system knows: play time, last played, favorite,
source (titles.conf command for the SDK titles; "sample entry" for the art samples).

THESIS: one full-bleed screen of the title's own art, the logo and one row of actions; nothing
else competes with Play. Refuses the store-style detail page of tabs, descriptions and panels.

OWN-WORLD: the established Aurora world (glass, mint focus, Noto Sans 400 / 600, 20 / 28 px
radii). The hero art is shown sharp here, the only screen where it is not blurred; a left and
foot scrim carries the text; the light shafts dim, the dust keeps sinking.

STORY: the player confirms a cover; the blurred backdrop clears into the title's art; they
press confirm again to play, or move right to favorite, open the options or read the details;
back returns to the Library with the same cover focused.

FIRST VIEWPORT: brand at x 96, y 52 and "Library" beside it as the place; the status pill
right. Logo box 600 x 200 bottom-aligned at y 500 (no-art titles: the name 48 / 600). Facts
28 px at y 548. Action row at y 640: Play a wide pill, then Favorite, Options, Information as
72 px round glass buttons labeled under; the focused one fills mint inside the 4 px ring.
Hints at y 964; the sample-art note bottom right.

FORM: position 1 of 3 dealt (the lead was "Hero and shelf"). Options open a glass menu over the
row (illustrative values, said so in the menu); Information opens a glass sheet from the right.

Signature interaction: the Library's blurred backdrop un-blurs into the sharp hero art
(420 ms ease-out) as the grid fades and the logo and row rise 16 px into place; back reverses
it. Reduced motion: an instant switch.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## Settings (structure round 2026-11-06, seed:f45342252c8b2eeb, "Rail, list and preview")

Task: the Settings tab (third section; Q / E reach it). Categories Appearance (theme, reduce
motion), Display, Sound, Controllers, System (author's answers); Users added before System on
2026-11-14 (U6a, `DESIGN.md` "Settings, Users"). Values are real where the
board or the SDK has them (docs/BOARD-FACTS.md: DP-1 LG ULTRAWIDE 2560 x 1080 at 60 Hz, audio
device 0,3 at 48 kHz stereo, the Machenike pad, the machine table) and marked illustrative
where no system call exists (volume, restart, power off). The theme previews as the focus lands
on each choice (author's answer).

THESIS: three columns that read left to right as where, what, and what it does: the category
rail, the rows with their values, and a preview panel that shows the focused row's effect.
Refuses a bare list of switches with the explanation hidden.

OWN-WORLD: the established Aurora world; the preview draws with the theme's own tokens, so a
miniature Home with real cover art repaints as the theme changes; Display draws the real screen
geometry (the 16:9 interface inside the 21:9 monitor).

STORY: the player opens Settings, moves down the rail (the rows follow the focus), steps right
into the rows, and sees in the preview what each row does and where its value comes from.

FIRST VIEWPORT: the top bar with Settings current; rail of 5 categories at x 96, 380 wide,
from y 176; rows at x 520, 720 wide, 72 tall, value on the right; preview panel at x 1288,
536 wide, 640 tall: the row's name, one line of explanation, a visual, the value's source at
its foot. Hints at y 964.

FORM: the dealt lead (position 5 of 7 on the grounded list). Choices open a small glass list
under the row; a slider adjusts with left / right after confirm; Test buttons lights a pad
drawing.

Signature interaction: focusing Aurora, Art-led or Mono in the theme list repaints the whole
screen and the miniature Home at once; back or confirm keeps the one in focus.

Display, Mode (2026-11-07, the author's request): a choice row like Theme; its list holds the
monitor's modes, the detected one tagged. Another mode is tried as in the first run: the screen
blanks, then "Keep this resolution?" replaces the rows (Keep / Revert, Revert focused) and the
panel counts 15 s down; Revert, Back, the timeout or leaving the screen restore the old mode.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## First run (structure round 2026-11-06, seed:45d38d4688204711; "One card", replaced by the Settings columns the same evening)

Task: the setup the console shows once, after the boot on its first power-on. Two steps
(author's answers; revised 2026-11-06 evening): Language (six Latin-1 languages, English the
default and focused), Screen (the monitor's modes, the detected one chosen, any other tried
under a 15 s keep-or-revert confirmation); then the welcome, which leads to Home. The first
version's Screen drawing and its Sound and name step were dropped by the author: the drawing
read as confusing, and sound has no choice to make (one output). Language is also a
row of Settings, System (the same list, illustrative: only English has text yet).

THESIS (revised 2026-11-06 evening; the author found the centred card generic and out of line
with the other screens): setup in Settings' own three columns, the steps where the categories
are, one question and its rows in the middle, a preview of the focused choice on the right. The
first run reads as the same system the player meets next. Refuses a centred onboarding card,
a wizard of dense forms and a progress bar.

OWN-WORLD: the established Aurora world (glass, mint focus, Noto Sans 400 / 600, 18 / 28 px
radii, the light shafts and dust over the plain depth gradient: no title art behind setup).

STORY: the boot's lockup fades into setup; the player moves through the languages, and the
panel shows each one's tab names and question as the focus lands; confirm continues to the
resolution list, the panel drawing the board's monitor as Settings does (another mode is not
drawn); a different mode blanks the
screen, then asks to be kept (Revert focused) before the count runs out; then setup leaves and
the welcome plays: the boot's lockup over the water, its moon coming round the orbit, one word,
"Welcome", and Home by itself (author's request 2026-11-06: a minimal, comfortable welcome with
the animation before Home, no summary). Back steps back inside setup; there is nothing to go
back to from the first step or from the welcome.

FIRST VIEWPORT: the wordmark at x 96, y 52; the steps as rail items at x 96, y 176 (the current
one filled with the line colour, done ones in ink with a check); the question 48 / 600 at x 520,
y 176, its choices as 72 px settings rows; the preview panel at x 1288, y 176 (536 x 640) with the
source line at its foot; hints at y 964.

FORM: the first version was position 2 of the dealt three (the lead was "Steps on a track");
the author then asked for the other screens' grammar. Steps change with a 260 ms cross-fade
and a 16 px slide; reduced motion switches at once.

Signature interaction: focusing a language shows in the panel what it would change: the tab
names in that language, and the question in it ("Escolha um idioma", "Elige un idioma", ...),
while the rest stays English and the panel says so (illustrative, as in Settings).

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance

## Home menu (structure round 2026-11-07, seed:dfdf3f18cd72fcb5, "Settings columns over the title")

Task: the menu Home opens while a title runs (PS5 model, `docs/PS5-ALIGNMENT.md`, "The system
over a running title"; author's answers 2026-11-07): a press opens it, the title keeps running
behind it, dimmed; holding Home 1.0 s goes to Home with the title still open; the title is closed
from the menu, after a question. Contents (author's answers): This title (Resume, Go to Home,
Settings, Close title), Sound (volume, illustrative; the output, from the board), Controller (the
pad, from the board), Power (restart, power off, illustrative). The whole menu is illustrative:
the launcher cannot draw over a title yet (PRODUCT.md), the prototype says so in the panel.

THESIS: the menu is Settings' own three columns laid over the running title: what to do on the
left, its choices in the middle, what each does on the right. Refuses a centred pop-up card and a
dock of unlabeled icons.

OWN-WORLD: the established Aurora world (glass, mint focus ring, Noto Sans 400 / 600, 18 / 28 px
radii). The title's picture stays the ground, dimmed to 72 % black-blue; no light shafts or dust
over a title (they belong to the system's own screens).

STORY: the player presses Home mid-game; the title dims and the columns rise; Resume is focused,
so a second press or confirm returns at once; they turn the volume, check the pad, or close the
title after a question; holding Home leaves for Home, where the title's card says it is open.

FIRST VIEWPORT: wordmark at x 96, y 52, the title's name 32 and "playing N min" beside it, the
status pill right; rail at x 96, y 176 (This title, Sound, Controller, Power); rows at x 520, 720
wide, 72 tall (Resume focused, Go to Home, Settings, then Close title set apart by 24 px); preview
panel at x 1288, 536 x 640, with the source line at its foot; hints at y 964 (Back to the title,
Hold: Home).

FORM: the dealt lead, position 6 of 6 on the grounded list (title-page row, bottom dock, left
column, right sheet, top bar, Settings columns). Close title asks with two rows (Close / Keep
playing, Keep playing focused), the Settings confirmation's grammar.

Signature interaction: the press dims the running title as the three columns rise 16 px into
place (260 ms ease-out); Resume reverses it, so the game comes back from under the glass rather
than a screen switching. Reduced motion: an instant switch.

FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
