# Product

<!-- impeccable:product-schema 1 -->

The product record for **Ariel's system UI** (the launcher and the screens around it), read by
the design tooling (the `impeccable` plugin) and by whoever designs a screen. The SDK, the
board and the PS5 model are documented elsewhere (`CLAUDE.md`, `docs/`); this file only holds
what the UI's design must respect. Facts carry their source; open items are marked **Open**.

## Platform

web

The prototypes are static web pages. The shipping UI is not web: it is the launcher
(`shell/launcher/`), a native program that draws with the SDK on the console's own renderer.
A prototype is a design reference to be rebuilt by hand in that renderer, so it may only use
what "Capabilities and Constraints" below allows.

## Stack

Static HTML/CSS, one page per prototype, with a small script for focus navigation. No
framework, no build step. Chosen in the plan the author approved on 2026-11-06 ("step 1",
then a prototype published as a private artifact).

## Users

- **The player at a TV or monitor**, seated a few metres away, holding a gamepad. They want to
  pick a title and play, change a setting, or leave a title, without a mouse and without
  reading small text. This is the primary user.
- **The person setting the console up** on first power-on: pairing a pad, checking the
  display and the sound.
- **The author** while the system is built: the same screens must stay usable for board tests
  (the launcher is judged pixel by pixel against a CPU reference, `shell/README.md`).

## Product Purpose

Ariel turns the AMD BC-250 into a small console: power on, a launcher, pick a title with the
gamepad, play, press Home to come back (`docs/ROADMAP.md`). The system UI is everything the
player sees when no title owns the screen: the home screen and title library, the menu
reached with Home, the settings, and the first-run setup. Success: a player who has used any
current console finds every action where they expect it, at couch distance, with the pad
alone.

## Positioning

A console system that is a separate program from the titles, as on the PS5: the launcher owns
the display and the pad, hands the display to a title through a DRM lease and takes it back
when the title ends, crashes or is closed with Home (`sdk/PROPOSAL-title-launch.md`, board
4/4). The UI is drawn with the same SDK calls a title uses, with no toolkit and no web
engine (`sdk/PROPOSAL-launcher.md`, 1A).

## Operating Context

- **Screens:** TVs and monitors. Designed on a **16:9, 1920x1080 grid** (the TV case); a
  wider screen keeps the content in a centered 16:9 area and grows the side margins (author's
  answer, 2026-11-06). The board's own monitor is 21:9: DP-1, 2560x1080 at 60 Hz
  (`docs/BOARD-FACTS/machine-and-clock.md`, "The machine").
- **Input:** the gamepad first. Every action reachable with the D-pad or left stick plus the
  face buttons; the keyboard as a basic fallback (arrows, Enter, Escape).
- **Distance:** the "10-foot" case: text and focus judged at couch distance, not at a desk.
- **The performance HUD over a title** is the player's to fit to their screen: its level, its
  opacity (100 to 20 %), its size (Large, Medium, Small: 100 / 80 / 60 %, Medium by default) and
  its position (the screen's four corners, Top left by default), in the Home menu and in
  Settings > Performance (the author, 2026-12-18 and 2026-12-19; `DESIGN/overlays.md`
  "Performance HUD").
- **Notifications** are the player's to quiet: Settings > Notifications turns the pop-ups off,
  hides their message (Show Preview), sets how long one stays (Display Time) and, per type, keeps
  it off during games (the console's rows; `DESIGN/screens.md` "Settings, Notifications"). Over a
  game the banner pops up in the system's overlay, clear of the HUD's corner and under the Home
  menu (`DESIGN/overlays.md` "Notification banner over a title"). Every notification, popped
  up or not, waits in the notification list behind the bell beside the power button (on the
  launcher's screens and in the Home menu over a game; its counter shows how many are not seen
  yet): the newest first, the unseen marked, one opened or deleted, all deleted after a question,
  and Do Not Disturb at its head, muting every pop-up until it is turned off or the console
  restarts; Home on a banner opens it there (`DESIGN/screens.md` "The notification list",
  `DESIGN/components.md` "Notification bell").
- **A title's own settings** live in its Options on the title page, after the storage actions:
  so far its frame rate cap (Off, or a picture every 2nd or 3rd refresh, named in fps: Off / 30 /
  20 at 60 Hz), also in the Home menu over the running title (the author, 2026-12-19;
  `DESIGN/screens.md` "Storage", `DESIGN/overlays.md` "Home menu"). A title with tested patches also has
  **Patches** there and in the Home menu: a screen of its own, by category, with no limit on how
  many (the author, 2026-12-27; `DESIGN/screens.md` "Patches"; the rows' source not connected yet).
- **About the console** is in Settings > System: the software's version, who made it, and the
  open-source projects it stands on, each licence readable in full (the author, 2026-12-19;
  `DESIGN/screens.md` "Settings, System (About)").
- **One monitor** is shared between the board and the dev PC during development
  (`CLAUDE.md`, rule 8).

## Capabilities and Constraints

### What the renderer draws today (`shell/README.md`, `shell/launcher/ui.h`, `shell/ui.frag`)

- **Axis-aligned quads on whole pixels**, each one flat color (the color is `flat`, nothing
  is interpolated across a quad), with an alpha. Straight-alpha blending
  (`CB_BLEND0_CONTROL` 0x65010504). That gives solid and translucent rectangles, and lines
  as thin rectangles.
- **Text from one R8 coverage atlas**, made offline by `tools/fontc`: **Noto Sans**, static
  Regular and SemiBold (SIL OFL 1.1), **`DESIGN.md`'s four styles: 48 px / 600, 32 / 600,
  32 / 400, 28 / 400** (since 2026-11-11; 56 and 32 px in one weight before), glyphs
  **U+0020..U+007E and U+00A0..U+00FF** (Latin-1: Portuguese letters are covered, anything else
  draws as `?`). Whole-pixel pen, sampled 1:1 with a nearest sampler, **no kerning**. The table
  allows at most 12 styles (`UI_MAX_SIZES`, raised from 4 on 2026-12-19 for the HUD's sizes); the launcher's
  uses its four. Checked on the CPU and on the board
  offscreen (`20261111-174528-phase7`, 7/7); on screen pending (`shell/README.md`, "The system
  UI in the launcher").
- **RGBA images from one image atlas** (`sdk/PROPOSAL-game-library.md`, `shell/ui_img.frag`,
  `launcher/library.h`): each title's `sce_sys/icon0.png` decoded and resampled once at start to
  each drawn size (Home's 256 and 384, the Library's 268 and its lifted 279 px at 1080 lines),
  with rounded corners cut into its alpha (20 px), and
  coverage shapes made on the CPU (the 4 px focus ring at 28 px radius, the empty card, the
  wordmark, the prompt's circle, the top bar's pill ends). Drawn
  1:1 on whole pixels, tinted by the quad's color; no scaling at draw time.
- **Every frame is redrawn** at 60 Hz with two scanout buffers, so motion is possible as
  quads that move or change alpha from frame to frame. Up to 4096 quads per layer and frame
  (`MAX_QUADS` in `launcher.c`; three layers: rectangles, images, text); each glyph is one quad.
- **A beep** (880 Hz, 80 ms) on a menu move, from the launcher's audio thread
  (`shell/launcher/sound.h`).

### What it does not draw, and what each would cost

None of these is in the renderer now. Each is a launcher change (not an SDK API change)
unless marked; each needs its own board test before the UI relies on it.

| Not available | Cost to add |
|---|---|
| Gradients | Interpolated vertex color: a change to `ui.vert` / `ui.frag` and to the CPU reference |
| Rounded corners, circles, icons, pictograms | Coverage shapes made on the CPU into the image atlas (as the ring and the card are), or baked into the font atlas by `fontc` |
| Other images (logos) | More tiles in the image atlas (a CPU resample per size). The `pic0` backdrop has its own texture since step (c2), two screen-sized slots since the cross-fade (w x 2h, 2 x 8.3 MB at 1080p), read by worker threads (0.4 to 0.7 s a title on the dev PC) into a cache that pre-loads the titles one input away (3 to 8 screen-sized copies, 64 MB budget); a copy framed at the screen's size is kept on disk at the first read (`<root>/user/appmeta/<title id>/`, zlib level 1, 3 to 8.4 MB a title at 2560 x 1080), read afterwards in 24 to 43 ms |
| Shadows, blur, glow, any filter | Not planned: drawn shapes only (a soft shadow could be an atlas shape) |
| Rotation, scaling, sub-pixel motion | Breaks the whole-pixel model the board checks rely on |
| Other text sizes or weights | A `fontc` rebuild (atlas space; at most 12 sizes per table). The performance HUD, drawn on the CPU, has a second table of its own, four styles for each of its three sizes (Large 40/600, 24/600, 24/400, 18/600, 2026-12-18; Medium 32/600, 20/600, 20/400, 14/600 and Small 24/600, 16/600, 16/400, 12/600, 2026-12-19: 11 entries, Small's lead being Large's value; `shell/font/hud.afn`) |
| A second typeface | A `fontc` change and a licence check |

### The prototype's rule (revised by the author, 2026-11-06)

A prototype shows **the target UI**, the one the launcher is meant to reach, not what the
renderer draws today: "we are prototyping something real that will be the final goal of the
UI". It may use rounded shapes, images (title art), translucency with background blur,
gradients, particles and eased motion. Each of those is renderer work from the table above,
plus the rows below; the launcher adopts them one at a time, each with its own board test,
and the prototype is not a claim that any of it runs today.

| Also not available | Cost to add |
|---|---|
| Background blur under translucent panels | The scene behind drawn to a texture first, a blur pass over it (compute, or two separable draws), then sampled under each panel |
| ~~Particles~~ | Done 2026-11-18 (`shell/ui_dust.vert`, `shell/ui_dust.frag`, `launcher/dust.h`): one instanced draw, the motes made once in VRAM, each placed by the VS from the time alone |
| ~~Screen blending (the light shafts)~~ | Done 2026-11-18 (`shell/ui_shafts.frag`, `launcher/shafts.h`): a full-screen pixel shader over the backdrop, two passes of fixed blending (ZERO / ONE_MINUS_SRC_COLOR, then ONE / ONE) that give screen under the blurred frame's scrim exactly |
| ~~Eased motion~~ (Home's row) | Done 2026-11-18 (`shell/ui_move.vert`, `launcher/move.h`): each corner placed by the VS from the eased factor, its anchor snapped to a whole pixel as Chromium paints, so the frame check stays exact; a scaled art's texel edges are not judged. Still to do: the Library, sheets and menus |

The text stays Noto Sans (the atlas's family), now in more than one weight and size: each is a
`fontc` rebuild, at most 12 sizes per table today (the launcher's four; the performance HUD's
11 in a table of its own, its three sizes' styles, CPU-drawn, so no `.atx`).

### Product facts the UI must follow

- **Button prompts: the PlayStation's labels on every pad.** The pad state follows the PS5's
  button model (`sdk/PROPOSAL-input.md`): the bottom face button confirms, the right one goes
  back. The hints and the on-screen keyboard's keys always show cross, circle, square, triangle
  and L1 R1 L2 R2 R3, by the button's place (the author, 2026-12-22: the BC-250 works as a
  PlayStation; where a button physically sits is up to the user). On a pad with other printed
  letters, as the board's (`docs/BOARD-FACTS/input-and-display.md`, "Input devices"), the label
  is the place's, not the print's. There is no setting for it (`DESIGN/components.md`, "Hints and
  Button Prompts"). A PC keyboard shows its key caps. The SDK reports the pad's name
  (`ariel_pad_get_device()`), and Settings shows it.
- **Home is the system's button.** A title never sees it; holding it 1.0 s ends the title
  (`shell/launcher/title.h`). The target, prototyped (author's answer, 2026-11-07): the PS5's
  model (`docs/PS5-ALIGNMENT.md`, "The system over a running title"): a press opens the Home
  menu over the running title, holding goes to Home with the title still open, and the title is
  closed from the menu after a question. Both the overlay and keeping a title open behind Home
  are system work the launcher does not do yet (below).
- **Navigation:** the selection repeats after 400 ms held, then every 120 ms
  (`shell/README.md`, step 3).
- **A USB drive being read is shown** (the author, 2026-12-19): a USB icon with a pulsing dot
  in the status pill while any drive is seen, mounted or scanned, and a toast with its result
  (`DESIGN/components.md`, "Navigation"); the drives' state is the main track's to ship.
- **UI language:** English for now (program output is EN-US, `CLAUDE.md` rule 1). The first run
  and Settings, System offer the six languages the atlas's Latin-1 glyphs cover (English,
  Português (Brasil), Español, Français, Deutsch, Italiano; English the default; author's
  answer, 2026-11-06); only English has text, so the choice is illustrative. **Open:** the
  translations, and where the choice persists (no system storage yet).

### Users on the console (the author's answers, 2026-11-13)

The PS5's model, as the titles see it (`research/libSceUserService-spec.md`, level 3): the
console owns the users; a title asks which user launched it (the initial user), which users are
logged in (at most 4: `SceUserServiceLoginUserIdList` holds 4 ids), and reads each one's name
and settings; login and logout reach it as events. Each pad belongs to a user: libScePad maps
the user to a pad port (`research/libScePad-spec.md`). Today `system/libs/user_service.c`
answers with one user only, always logged in, "Player" (`docs/PS5-ALIGNMENT.md`, a known
deviation whose fix is this work).

- **Avatars are pre-baked pictures**, never the name's initial: a fixed set made offline and
  baked into the image atlas like the title art. The first set is **three generic avatars**,
  original, on the sea motif (no character, mermaid or Disney imagery, `Brand Commitments`).
  More come later; a user's own picture is not planned. The first three, a nautilus, a
  jellyfish and a manta: `shell/design/avatars/` (approved by the author, 2026-11-13), shown
  in a circle.
- **No guest user and no passcode** for now.
- **Log in automatically:** on by default when the console has one user, so the boot goes
  straight to Home; it can be turned off in Settings. With it off, or with more than one user,
  the boot asks who is playing.
- **A user has** a name and one avatar of the set. The name is at most 16 bytes as a title
  reads it (`sceUserServiceGetUserName` refuses a buffer under 17 bytes,
  `research/libSceUserService-spec.md`), in the atlas's Latin-1 glyphs. **Open:** whether the
  console counts bytes (UTF-8) or characters; prototypes assume 16 characters of ASCII and mark
  it.
- **Typing a name** uses an on-screen keyboard designed for the gamepad first (intuitive and
  ergonomic with a pad, not a PC keyboard copied onto the screen). Prototyped in U4 (2026-11-14,
  the author's choice; `DESIGN.md`, "On-screen keyboard"): the avatar and the name on top, QWERTY
  in aligned columns on one plate, the buttons by position as the consoles document them. Since
  2026-12-22 the grid is the PS5's (11 columns, the digits always there, each key showing its
  button), and over a title it is a compact panel that leaves the title in view.
- **Creating a user** asks the avatar first, then the name (the author's order, 2026-11-14; no
  source found for the PS5's), from "Add user" and as the first run's third step, User (a
  first run is a new console with no users; its first user logs in by itself).
- **In Settings:** a Users category of its own (the author's choice, 2026-11-14): the users and
  the log-in-automatically switch (U6a); a user's list with Change avatar and Rename (U6b, the
  avatar row and the keyboard reused); delete asking first with Keep focused (U6c): the user
  playing can be deleted (the console asks who is playing next), the last user cannot.
- **The user playing** is in the status pill, avatar and name, on Home and in the Home menu
  (U7a); switching user and logging out are in the Home menu's User category (U7b): both
  close the title first (it is the leaving user's) and the console asks who is playing. With
  no title running (U7d) both are on the status pill, past Settings in the tab bar, and in
  Settings > Users; with a title open behind Home they ask first, with none they go at once.
- **Where a user lives:** `user/home/<user id %08x>/` in the storage tree (saves under it,
  `sdk/PROPOSAL-storage-layout.md`). **Open:** how the console numbers users after the initial
  `0x10000000`, and how many users it keeps (no source read yet); prototypes show up to 4 and
  say so.
- **What the system must give later** (the SDK track, a proposal before any API change): the
  user list, names, login and logout events, and the pad-to-user assignment the screens choose.

### Open: what the screens in scope need from the system

The author's scope for this round is the home screen and library, the Home menu over a
title, settings, and boot / first run (answer of 2026-11-06). Several of them depend on
system parts that do not exist yet; the prototype can show them, but building them is
separate work.

- **The Home menu over a running title is not drawable today.** While a title runs it holds
  the display lease, and the launcher makes no KMS call (`shell/README.md`, "Launching a
  title"). Drawing over a title needs either a display plane of the system's own or the
  display taken back while the title is paused. Neither is designed (`TODO/part1-phase7-shell.md` has "System
  overlay on a KMS plane" as a Phase 7 item). What is public about the PS5's (what the player
  sees, and the status a title reads) is now in `docs/PS5-ALIGNMENT.md`; how its system draws
  over a game is not public. The prototype draws the menu (2026-11-07) and marks it
  illustrative.
- **Dialogs a title asks for** (the author, 2026-11-15): the common dialogs (message, save
  data, error, keyboard) are system UI drawn over the title. D1 draws the message dialog in the
  prototype, D2 its progress bar, D3a the error dialog,
  D4a the save data list, D4b its save progress, D5 the text field (`DESIGN.md`, "Message dialog"); the launcher cannot draw over a title yet, as for
  the Home menu, and the title's libraries are the SDK track's.
- **Keyboard input** is not in the SDK: the pad module reads gamepads only
  (`sdk/include/ariel/pad.h`). Adding it changes the SDK's API, so it needs a proposal
  (`CLAUDE.md`, rule 4).
- **Settings and first run** (display mode, volume, pairing, language) have no system calls
  behind them yet. The prototype may show them; the values it shows are illustrative.
- **A 4K TV:** the system's screens are drawn at 1080 design lines and the display hardware scales them to
  the mode (2026-12-27, `sdk/PROPOSAL-display-plane.md`, amendment 1), so text keeps its size on a 4K,
  1440p or 720p screen; not seen on the board yet. Open: what is drawn over a running title (HUD, Home
  menu, dialogs, keyboard, pop-ups) is in the screen's own pixels, its text half as tall at 3840x2160.
  A 2x atlas (sharper text at 4K) is not planned.

## Brand Commitments

- **The name is "Ariel"**, shown on screen as the console's name (author's answer,
  2026-11-06). It comes from the board's codename, the name the PS5-family APU was reported
  under, not from the character (author, 2026-11-06). Ariel is also a moon of Uranus (as is
  Oberon, the PS5 chip's other reported codename); that AMD named them after the moons is
  public reporting, not an AMD statement. The water theme came from the character's name,
  as a mood only: the mark and the UI carry no imagery of her.
- **The wordmark** (author's choice, 2026-11-06): its own lettering, lowercase "ariel" drawn as
  one rounded stroke, the i's dot in the focus colour (`shell/design/home.html`, `.brand`).
  For the renderer it is one fixed shape baked into the atlas, as the glyphs are (in the
  launcher since 2026-11-11: `shell/launcher/brand.h`, baked at the screen's scale).
- **The name and the mark are one drawing** (author's choice, 2026-11-06, from the decision
  sketches in `.impeccable/mocks/decision/`): the a is Uranus at the centre of a circular
  orbit, the orbit's right side is the i's stem, and the i's dot is Ariel, the moon, on the
  orbit. Three arts from one geometry: name and mark, the mark alone, the name alone
  (`shell/design/brand/`, with how each is built), plus a small cut of the mark for 24 to
  48 px, heavier and with a tighter orbit (author's choice, 2026-11-06). The mark moves once,
  at boot and at the end of the first run: the i starts upside down and the moon comes round
  its orbit to become its dot while the stem settles (the author's design, 2026-11-06).
- **An original identity on familiar conventions** (author's brief, 2026-11-06): the
  interaction patterns of established console UIs (PS4 / PS5, Xbox Series, Steam Deck's Big
  Picture / gaming mode) are the reference for where things are and how they behave. "Do not
  reinvent the wheel." Their look is not copied: no other console's logos, color schemes,
  typography, sounds or recognizable screen layouts. Ariel's mechanics may be familiar; its
  appearance is its own. The one exception (the author, 2026-12-22): a hint names a button
  with the PlayStation's label, monochrome, on every pad.
- **Gamepad first, keyboard as a basic fallback** (author's brief, 2026-11-06).
- **Shapes and look** (author's review of the first prototype, 2026-11-06): the arrangement of
  the home screen was approved; its colours and its square corners were not. Rounded shapes,
  blur and particles are wanted.
- **Theme and motif** (author's choices, 2026-11-06): the "Aurora" palette (deep sea-blue
  ground, mint focus) is the default. "Art-led" (the focus colour from each title's art) and
  "Mono" (graphite, white focus) are kept for a future theme setting. The backdrop is light
  through water: straight, parallel shafts from the surface over the blurred title art,
  brightest under the surface and fading with depth, only their strength breathing slowly
  (the shafts never bend or flow), with marine dust drifting; all subtle. The motif is the sea in general; the UI uses no character,
  mermaid or other imagery from Disney's "Ariel".
- **Real title art in prototypes** (author's request, 2026-11-06): the Steam library art of
  PS5 / PC titles (cover, wide hero, logo) shows how real games will look. It is the
  publishers' material: kept in `private/covers/` (never committed), used only in private
  prototypes, and labeled as sample art on screen.

## Evidence on Hand

- The current launcher screen: `shell/launcher/launcher.c`, `scene()` (a title line, a list
  of titles with a highlight, a footer of button hints, on a 2560x1080 design). `launcher
  --dump FILE.ppm` writes it as an image without a device.
- The titles that exist: `Triangle` and `Cube` (`shell/titles.conf`), both test programs.
  **No game titles, no user accounts and no store exist** (users are designed now, "Users on
  the console"). A prototype that shows richer content labels it as illustrative.
- Sample title art: `private/covers/` (local only), the Steam library art of 11 PS5 / PC
  titles, `<appid>_library_600x900.jpg`, `_library_hero.jpg` and `_logo.png`.
- The font and its licence: `shell/font/` (`OFL.txt`).

## Product Principles

1. **The pad decides the layout.** Every screen is designed by its focus path first; a
   screen that needs a pointer is wrong.
2. **Familiar before clever.** Where the established consoles agree on a convention, follow
   it; spend originality on the identity, not on where things are.
3. **The target, with its cost.** The prototype is the UI the console is meant to ship; every
   capability beyond today's renderer is listed above with the work it takes.
4. **The system gets out of the way.** The UI exists to start a title and to come back from
   it; speed and clarity over ornament.

## Accessibility & Inclusion

- Readable at couch distance: 28 px at 1080p is the smallest text (secondary lines only).
- Text over title art always sits on a scrim or a blurred panel, never on the raw image.
- Particles, light shafts and eased motion stop when the console's own reduced-motion setting is
  on (a future Settings entry; the prototype simulates it with M, not the PC's setting).
- The focused element is always visible and unambiguous without color alone (the
  highlight changes shape or contrast, not only hue).
- No information carried only by sound; the beep doubles a visible change.
