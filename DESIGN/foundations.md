# Design system foundations: the overview, colours, typography, layout, elevation and shapes

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

## Overview

**Creative North Star: "Light Through Water"**

The screen is the sea seen from a little below the surface. The focused title's own art,
blurred and tinted, is the ambient light; straight, parallel shafts fall from the surface,
brightest just under it and fading with depth, and only their strength breathes; marine dust
sinks and drifts. Over that water the system's chrome is glass: translucent sea-blue pills and
panels with a faint mint edge. One colour, mint, means "this is where you are", and nothing
else on screen is allowed to compete with it.

Density is low on purpose. The player sits a few metres away with a pad, so the system shows
one row, one grid, one action row or one list at a time, with text no smaller than 28 px and a
focus that is unmistakable from the couch. The interaction patterns are the ones every current
console shares (tabs on top, a row of titles with the last played first, a title page with a
Play button, settings as a list); the look, the mark and the water are Ariel's own.

The system gets out of the way. Ornament lives in the backdrop, which belongs to the title;
the chrome itself is flat glass, one weight change and one colour. When the title page opens,
the water clears and the title's art fills the screen sharp: the only screen where the backdrop is not blurred (cards and covers are always sharp).

**Key Characteristics:**
- Deep sea-blue ground, glass chrome, a single mint focus colour.
- The focused title's art, blurred, is the backdrop; the system adds light shafts and dust over it, all subtle.
- Rounded everything: pills for controls, 20 px cards, a 28 px focus ring that clears the card by 6 px.
- One typeface, Noto Sans, embedded, two weights, three sizes; 28 px is the floor.
- Every screen reads on a 1920 x 1080 grid with 96 px side margins and the hint row at y 964.
- One hint row on every screen: the glyph, then the verb; right-aligned, confirm last. The glyph is the PlayStation's label for the button, monochrome, on every pad.

## Colors

A cold, nearly monochrome sea (blue-green ground, pale foam ink) with one saturated mint that
is reserved for focus. The default theme is **Aurora**; **Mono** and **Art-led** are kept for
a theme setting and use the same roles.

### Primary
- **Mint Focus** (`mint-focus`): the focus colour and nothing else. It fills the focused tab,
  row, menu item and button (with abyss-ground text on it), draws the focus ring, and dots the
  i of the wordmark (the moon). It also marks a favourite (the star) and the "read from the
  board" source dot, both of which are about the focused thing.

### Neutral
- **Abyss Ground** (`abyss-ground`): the page ground under everything, the text colour on a
  mint fill, and the solid end of every scrim.
- **Deep Trench** (`deep-trench`): the bottom of the depth gradient, and the boot screen's
  whole ground.
- **Foam Ink** (`foam-ink`): primary text, the wordmark's stroke, the selected-but-not-focused
  label.
- **Tide Dim** (`tide-dim`): secondary text (facts lines, unfocused tabs and categories,
  values on a row, hints' verbs, the art note).
- **Sea Glass** (`sea-glass`) and **Sea Glass Strong** (`sea-glass-strong`): the two glass
  densities. The lighter one carries resting chrome (tab bar, status pill, settings rows,
  preview panel); the stronger one carries anything that floats over content or must read on
  art (menus, sheets, toast, key caps, pad prompts, the Play pill and round buttons).
  Glass is translucent over a 24 px backdrop blur (32 px on the Information sheet): renderer
  cost in `PRODUCT.md`.
  The notification banner (the old toast's glass, `home.h` `toast_fill`) is the exception: its glass is painted opaque, `sea-glass-strong` composited once
  over the theme's ground (#09202B in the default theme), so a row under it never shows
  through (the author, 2026-12-15, over Settings > Advanced's rows).
- **Surface Line** (`surface-line`): the 1 px edge on glass, menu dividers, and the fill of the
  *current* tab or category (where you are, as opposed to where the focus is).
- **Empty Card** (`empty-card`): the surface of a card, a cover or a mini-Home card before
  its art is drawn; one step above the ground. A title with no art at all shows its own
  colour fading into the ground instead.
- **Card Shade** (`card-shade`): the dark end of a left shade over title art, which fades to
  clear by 80 % of its width, so a logo and a chip read on any art (the Home's former wide
  card; kept for art that carries text).
- **Logo Plate** (`logo-plate`): a light glass plate, used only behind a title's logo whose ink
  is dark (measured on one title: 47 % of opaque pixels below relative luminance 0.05),
  so it reads on the title page.

### Theme: Mono
Graphite in place of sea: `mono-ground`, `mono-deep`, `mono-ink`, `mono-dim`, the
`mono-glass` pair, `mono-line` and `mono-empty` take the Aurora roles one for one; `mono-focus` (white) is
the focus colour; the backdrop art is desaturated (saturate .25).

### Theme: Art-led
Neutral cool dark glass (`art-ground`, `art-deep`, `art-ink`, `art-dim`, the `art-glass`
pair, `art-line`, `art-empty`). The focus colour is not a token: it is picked by hand from each title's
art and applied when that title takes the focus.

### The performance HUD's colours
Used by the performance HUD only (Overlays, "Performance HUD"), in every theme: it is a
measuring tool drawn over a running title, not system chrome. The rule (the author,
2026-12-18, replacing "coral only on late" of 2026-11-18): a group's hue on its column's rule
and name and on the trace's series; amber only for heat near the limit; coral only for late;
mint never. Values stay foam-ink; units, labels and the trace's caption words tide-dim.
- **HUD Plate** (`hud-plate`): deep-trench at alpha .80, one plate with no edge. The overlay
  plane has no backdrop blur, so the plate is the colour alone; over a white frame it mixes
  to #353B40, where tide-dim keeps 5.2:1, the three hues 5.1:1 or more, amber 6.3:1
  and coral 4.0:1.
- **HUD Frame** (`hud-frame`, blue), **HUD GPU Hue** (`hud-gpu-hue`, lilac) and **HUD Heat**
  (`hud-heat`, sand): the three groups' names, FRAME, GPU and HEAT. They name a group, never a
  state, so none is amber, coral or mint. The frame time's 2 px line is in `hud-frame`.
- **HUD GPU** (`hud-gpu`): `hud-gpu-hue` at alpha .38, the area of the GPU time per frame under
  the frame time's line (2026-11-19; lilac since 2026-12-18). Never on text. The trace's
  33.3 ms reference is foam-ink at .18, 1 px.
- **HUD Held 2** (`hud-held-2`, amber) and **HUD Held 3** (`hud-held-3`, coral): the only warm
  colours in the system, never focus. In the HUD `hud-held-2` is the heat warning (the
  temperature's lead value while it is within 5 °C of the user's limit, `shell/launcher/hud.h`
  `HUD_WARN_C`) and `hud-held-3` the late state (while the picture on the screen is held past
  the recent median of vblanks: the last screen time, the trace's live segment, the caption's
  late count, and its max when the live sample is the max). In Settings the two mark the risk
  of a value past what was tested (the temperature limit, "Settings, Advanced (the GPU
  clock)"; the author, 2026-12-18). Nothing else is ever warm.

### Named Rules
**The One Mint Rule.** Mint means focus. A thing that is merely selected, current or
"on" uses `surface-line` fill or a small mint dot, never a mint fill. Settings diagrams show
"the part this row is about" with a 22 % mint tint and a mint stroke, never the solid fill
that means focus.

**The Two Densities Rule.** Glass comes in exactly two strengths. Resting chrome is
`sea-glass`; anything that floats over content or must read on title art is
`sea-glass-strong`. Do not invent a third.

**The Theme Is Roles Rule.** A theme swaps values, never roles. Every surface is drawn from
ground / deep / ink / dim / glass / glass-strong / line / empty / focus, so a new theme repaints the
whole system (and Settings' miniature Home) by replacing nine values.

## Typography

**Display Font:** Noto Sans (embedded)
**Body Font:** Noto Sans (embedded)

**Character:** one humanist sans in two weights. Hierarchy comes from size and weight alone,
never from a second family, letter-spacing or capitals. In the shipping UI the font is
embedded: an offline R8 coverage atlas built by `tools/fontc`, Latin-1 glyphs, whole-pixel
pen, no kerning, at most 4 sizes per table (`PRODUCT.md`). The prototype loads Noto Sans from
a web font service only as a stand-in for that atlas.

### Hierarchy
- **Headline** (600, 48 px, 56 px line): the focused title's name under the row and the grid,
  a title's name in place of a missing logo, the heading of a sheet or an empty state.
- **Title** (600, 32 px, 40 px line): the Play label, the preview panel's heading, a no-art
  cover's name.
- **Body** (400, 32 px, 40 px line): tabs, settings categories and rows, menu choices,
  the row label ("Your titles"), the crumb, empty-state explanations.
- **Label** (400, 28 px, 36 px line): every secondary line: facts ("32 h played · last
  played today"), hints, key caps, the status pill, chips, the art note, the preview's
  explanation and source, diagram text (600 for the diagram's highlighted part).

Three sizes, two weights: four atlas entries (48/600, 32/600, 32/400, 28/400), the table's
limit. The launcher's atlas holds exactly these four since 2026-11-11 (`tools/fontc`,
`UI_HEADLINE`..`UI_LABEL` in `shell/launcher/ui.h`).

### Named Rules
**The 28 Pixel Floor Rule.** 28 px at 1080p is the smallest text on any screen, and it is for
secondary lines only. Primary content is 32 px or larger; a compact on-screen keyboard's letters
are 28 (Overlays). Two exceptions. The button in an on-screen keyboard key's corner is 18 px (the
author, 2026-12-22): a reminder, never a key's only name. The other is the performance
HUD (Overlays, "Performance HUD"; the author, 2026-11-18, its table redrawn 2026-12-18): a
desk-scale measuring instrument, not system chrome, with text of its own down to 12 px at its
Small size (2026-12-19).

**The Four Entries Rule.** A new text style must reuse one of the four size-and-weight pairs
above. A fifth pair does not fit the atlas table. The performance HUD has a table of its own
(`shell/font/hud.afn`, `tools/fontc` `HUD_STYLES`, four roles at each of its three sizes:
`hud-lead` 40/600, `hud-value` 24/600, `hud-unit` 24/400, `hud-group` 18/600 at Large, 32/20/20/14
at Medium, 24/16/16/12 at Small, 11 entries since Small's lead is Large's value; drawn on the CPU
only), the same exception; its column names are the one place capitals are used (FRAME, GPU,
HEAT, untracked).

## Layout

The design grid is **1920 x 1080 (16:9)**. A wider screen (the board's own monitor is
2560 x 1080) keeps the 16:9 area centered and grows the side margins; the backdrop, shafts
and dust fill the whole screen behind it. A narrower screen (16:10, 5:4) fits the grid to its
width and centres it down, with equal bands top and bottom (the bottom one a line taller when
the difference is odd) behind which the backdrop, shafts and dust still fill the whole screen
(`launcher/layout.h` `ui_grid_h`). Content sits inside `edge` (96 px) left and right margins.

Fixed vertical anchors are shared by every screen, so moving between tabs never shifts the
frame: the top bar at y 48 (wordmark at x 96, the tab bar at x 360, the status pill
right-aligned at the edge), content from about y 168 to y 176 (Library toolbar, Settings
rail), and the **hint row at y 964** on every screen, right-aligned at the edge (it ends at
x 1824), `hint-gap` (40 px) between hints. The art note sits right-aligned above the hint row
and ends by y 944.

Every y here is the top of a line box, as CSS places it. The launcher keeps these anchors and
the themes' tokens in `shell/launcher/layout.h` and puts the baseline where the prototype's
browser does (CSS's half-leading, its floor above the text; checked by `ui_layout_test` against
the prototype measured in Edge, `shell/design/measure/`).

- **Home:** one row at y 336, 384 px tall, of square cards, tops aligned: the focused card
  384 x 384, the others 256 x 256, each the title's `icon0` scaled to the card and never cut
  (as the PS5's Home, observed by the author 2026-11-17); the focused title's wide art (`pic0`)
  is the backdrop, blurred (8 px, brightness .75, opacity .9, the author's choice 2026-11-18;
  sharp only on the title page); `gutter` (24 px) between; the row starts at the title before the focus; the right screen
  edge cuts the row. The row label ("Your titles", Body, dim) at y 276. The focused name
  (Headline) at y 752 and its facts (Label) 8 px under the name's line box.
- **Library:** a glass toolbar of filter tabs at y 168 with the count and sort on the right;
  six square covers a row, 268 x 268 (each the title's `icon0` scaled, never cut, as the Home's
  cards; step (d), the author 2026-11-17), with `gutter` gaps, in a window from y 240 to 860;
  the focused row scrolls to its top (y 264) and the grid fades out at both edges; the focused
  title's `pic0` is the backdrop, as on the Home; a foot scrim (ground, from transparent at
  y 740 to 92 % at y 842) reaches under the focused name (Headline at y 836, its facts in Label
  6 px under). The launcher draws the grid, the lift, the ring, the dim, the scrim, the name and
  the facts (step (d), `shell/launcher/home.h` `library_scene`); not yet the toolbar, the
  favourite's star, the grid's fades (only the rows wholly inside the window are drawn) and the
  hints Sections and Favorite.
- **Title page:** left column only. Logo box 600 x 200 bottom-aligned at y 500, facts at
  y 548, the action row at y 640 (`cluster`, 28 px, between actions). The right of the screen
  belongs to the art. Opened from the Library only (Home's confirm plays). With no logo the box
  holds the title's `icon0` (200 px, a card) and its name in Headline 28 px right of it, up to
  three lines (the author, 2026-11-17); with neither, the name alone. The launcher draws the
  crumb, the logo box, the facts, Play and Information (the focused one in the focus colour with
  the ring), the scrim and the hints (step (e1), (e2), `shell/launcher/home.h` `page_scene`); the
  Information sheet (strong glass at the right, 680 wide, 48 px in) lists only what the system
  knows: Title ID, Version, Size on disk, Folder (the author, 2026-11-18); flat, with no blur or
  shadow yet. Not yet Favorite, Options, the un-blur and the rise.
- **Settings:** three columns that read left to right as where, what, what it does: the
  category rail at x 96 (380 wide), the rows at x 520 (720 wide, 72 tall, `hairline` 8 px
  apart), the preview panel at x 1288 (536 x 640, `panel` 32 px padding). Nine rows fit above
  the hints; a longer category scrolls to keep the focused row in view, and a fade at the top or
  bottom edge says rows are hidden there. The launcher draws the rail, the rows (the focused one
  with its ring, 6 px out) and the preview's heading, note and source, flat, with only the values
  the system has, read-only: Display, Sound, Controllers, Performance, System (step (f),
  `shell/launcher/home.h` `settings_scene`, the author 2026-11-18), then Storage, Advanced
  (the WGP map, the GPU clock and the temperature limit: "Settings, Advanced", below) and, the one category of actions, Power ("Power",
  below). Notifications (between Performance and System) is the user's notification settings,
  all eight rows editable: Display Time is a slider, the other seven flip on one confirm press
  ("Settings, Notifications" in `DESIGN/screens.md`). Not yet the preview's
  drawings, the scroll and its fades (no category has more than nine rows).
- **First run:** Settings' three columns, so setup reads as the same system: the steps where
  the category rail is (x 96, y 176), the question (Headline) and its rows where the rows are
  (x 520), the preview panel at x 1288 showing what the focused choice means. The wordmark at
  x 96, the hints at y 964. No title art behind setup: the depth gradient, the shafts and the
  dust only. (The first version was a centred glass card; the author found it generic and
  out of line with the other screens, 2026-11-06.)
- **Home menu over a title:** Settings' three columns again, laid over the running title: the
  wordmark at x 96 with the title's name (Body) and "playing N min" (dim) beside it at x 268,
  the status pill right; the rail (This title, Sound, Controller, User, Power) at x 96, y 176; the
  rows at x 520; the preview panel at x 1288; the art note right-aligned at y 872; hints at
  y 964. The ground is the title's own picture under a `deep-trench` veil at 72 %, unblurred;
  no shafts or dust over a title (they belong to the system's own screens).

Spacing is coarse and repeated: 8 px between siblings in a list or pill group, 24 px between
cards, 28 px between actions, 40 px between hints, 48 px inside sheets, 96 px at the edges.

### Named Rules
**The Fixed Frame Rule.** Top bar at y 48, hint row at y 964, side margins of 96 px, on every
screen. A screen fills the space between; it does not move the frame.

**The Edge Cuts the Row Rule.** A horizontal row of titles runs off the right edge rather than
fitting a count, so it reads as more to come.

## Elevation & Depth

Depth is layered water, not stacked paper. From the back: the focused title's art, blurred
(8 px; the prototype had 64: the author chose 8 on the launcher's captures, 2026-11-18),
tinted toward the sea; a depth gradient (surface light at the top, deep trench at the bottom); the light shafts; the dust; a vertical scrim that grows to solid ground
at the foot; then the glass chrome. Soft drop shadows separate cards and floating glass from
that water, always dark and ambient, never coloured and never offset hard. The title page is
the one exception to the blur: the art clears to sharp, the shafts dim to 30 %, and a left and
foot scrim carry the text instead.

Blur, gradients, particles and the shafts are each renderer work (`PRODUCT.md`); soft shadows
are "not planned" there except as an atlas shape.

### Shadow Vocabulary
- **Card at rest** (`box-shadow: 0 16px 40px rgba(0, 0, 0, .35)`): every title card and cover,
  the logo plate.
- **Card in focus** (`box-shadow: 0 24px 56px rgba(0, 0, 0, .5)`; `.55` on the lifted
  Library cover): the focused card sits forward of its row.
- **Floating glass** (`box-shadow: 0 24px 56px rgba(0, 0, 0, .45)`): menus that open over
  content. Drawn so far by the notification banner alone, as an atlas shape: the blurred card's
  profile made once on the CPU (`shell/launcher/shadow.h`), never stepped layers.
- **Sheet** (`box-shadow: -24px 0 64px rgba(0, 0, 0, .4)`): the Information sheet, cast
  toward the content it covers.

### Named Rules
**The Text Never Touches Raw Art Rule.** Text over title art always sits on a scrim, a shade
gradient, or glass. Logos are the title's own art and may sit on it directly; a dark-ink logo
gets the light logo plate.

**The Subtle Water Rule.** The backdrop is atmosphere, not a show: art at 42 % opacity in
Aurora, shafts that never bend or flow, dust a few pixels across. If the water draws the eye
away from the focus, it is too strong.

## Shapes

Everything is rounded; nothing in the chrome has a square corner. Controls and short labels
are full pills (`pill`); round buttons and prompts are circles. Content is a gently rounded
rectangle: cards and covers at `card` (20 px), settings rows and categories at `row` (18 px),
floating menus at `menu` (22 px) with their items at `item` (14 px), key caps at `key`
(10 px). Large panels (the preview, the Information sheet) and the focus ring use `ring`
(28 px). Glass edges are a 1 px `surface-line`. Rounded shapes are an atlas-shape cost in
`PRODUCT.md`.

The brand's arts are one drawing from one geometry (`shell/design/brand/`): the lowercase
wordmark as one rounded 5.5-unit stroke with the i's dot as the moon in the focus colour; the
lockup that adds the orbit (3.5 units, lighter so the name leads) around the a; the mark
alone; and the mark's small cut for 24 to 48 px. Each is a fixed shape baked into the atlas,
used at the sizes its README gives, and painted with ink and focus colour only. The launcher
bakes the wordmark from the prototype's markup (`shell/launcher/brand.h`, its box at x 96,
y 52, 126 x 46); a change to the wordmark's markup changes that file in the same commit
(`ui_layout_test` refuses the two apart).

### Drawings
Drawings inside the chrome (the miniature Home in Settings' theme preview, the screen geometry
in Display, the shoulder-button pictogram in the pad prompts) are drawn to their own scale and
carry their own radii: the miniature is the Home at about a third of its size, so its card is
`drawing-card` (6 px, from 20) and its ring `drawing-ring` (9 px, from 28) inside a
`drawing-panel` (16 px) frame, with `drawing-bar` (4 px) placeholder bars; the geometry's
monitor is a `drawing-frame` (8 px) with the interface at `drawing-card`; a shoulder button
is `pictogram` (12 px) on top and `drawing-card` below. These radii never shape chrome.
The pad (Settings, Controllers; the Home menu's Controller) is a front view of a DualShock 4,
the closest free drawing to the PS5's pad: TheHoodieGuy02's CC0 vector from OpenGameArt,
reduced to its shapes (`shell/design/pad/README.md`): no Sony button symbols, labels, light
bar or textures; the face buttons are plain (the drawing goes by position). The outline is a
2 px `dim` stroke; buttons are `sea-glass-strong` with a `surface-line` edge, sticks sit in a
`surface-line` well; strokes do not scale with the drawing. A pressed button fills with the
focus colour, the part a row is about takes the diagram highlight. The board's pad today is an
Xbox-layout one (the Machenike); the drawing shows the console's layout, mapped by position.
(History, 2026-11-07: a flat generic shape, then two hand-drawn layouts, Xbox and PS; the author
found neither good and asked for a free ready-made drawing.)

### Named Rules
**The Concentric Ring Rule.** A focus ring follows its target's shape at a fixed distance: a
4 px stroke outside a 6 px gap, so its outer edge is 10 px from the target and its radius is
the target's plus the gap (20 px card, 28 px ring; pill target, pill ring).
