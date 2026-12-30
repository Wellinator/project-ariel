---
name: Ariel system UI
description: The console's launcher and the screens around it, seen at couch distance and driven by the pad alone.
colors:
  mint-focus: "#5EE1C9"
  abyss-ground: "#07141C"
  deep-trench: "#020A10"
  foam-ink: "#EAF7F5"
  tide-dim: "#93B7BA"
  sea-glass: "rgba(10, 36, 48, .50)"
  sea-glass-strong: "rgba(10, 36, 48, .74)"
  surface-line: "rgba(160, 255, 235, .12)"
  empty-card: "#0F2430"
  logo-plate: "rgba(232, 238, 236, .74)"
  card-shade: "rgba(0, 0, 0, .62)"
  mono-ground: "#101113"
  mono-deep: "#070708"
  mono-ink: "#F5F5F6"
  mono-dim: "#A6A7AD"
  mono-focus: "#FFFFFF"
  mono-glass: "rgba(32, 33, 37, .55)"
  mono-glass-strong: "rgba(32, 33, 37, .78)"
  mono-line: "rgba(255, 255, 255, .10)"
  mono-empty: "#1C1D21"
  art-ground: "#0C0F14"
  art-deep: "#05080D"
  art-ink: "#F3F5F8"
  art-dim: "#A9B2C0"
  art-glass: "rgba(20, 25, 34, .52)"
  art-glass-strong: "rgba(20, 25, 34, .74)"
  art-line: "rgba(255, 255, 255, .10)"
  art-empty: "#1A1F28"
  hud-plate: "rgba(2, 10, 16, .80)"
  hud-frame: "#7CC4F4"
  hud-gpu-hue: "#B4A2F6"
  hud-heat: "#E3CFA2"
  hud-gpu: "rgba(180, 162, 246, .38)"
  hud-held-2: "#F2B84B"
  hud-held-3: "#F2726B"
typography:
  headline:
    fontFamily: "Noto Sans"
    fontSize: "48px"
    fontWeight: 600
    lineHeight: "56px"
  title:
    fontFamily: "Noto Sans"
    fontSize: "32px"
    fontWeight: 600
    lineHeight: "40px"
  body:
    fontFamily: "Noto Sans"
    fontSize: "32px"
    fontWeight: 400
    lineHeight: "40px"
  label:
    fontFamily: "Noto Sans"
    fontSize: "28px"
    fontWeight: 400
    lineHeight: "36px"
  hud-lead:
    fontFamily: "Noto Sans"
    fontSize: "40px"
    fontWeight: 600
    lineHeight: "48px"
  hud-value:
    fontFamily: "Noto Sans"
    fontSize: "24px"
    fontWeight: 600
    lineHeight: "32px"
  hud-unit:
    fontFamily: "Noto Sans"
    fontSize: "24px"
    fontWeight: 400
    lineHeight: "32px"
  hud-group:
    fontFamily: "Noto Sans"
    fontSize: "18px"
    fontWeight: 600
    lineHeight: "24px"
  hud-lead-medium:
    fontFamily: "Noto Sans"
    fontSize: "32px"
    fontWeight: 600
    lineHeight: "38px"
  hud-value-medium:
    fontFamily: "Noto Sans"
    fontSize: "20px"
    fontWeight: 600
    lineHeight: "27px"
  hud-unit-medium:
    fontFamily: "Noto Sans"
    fontSize: "20px"
    fontWeight: 400
    lineHeight: "27px"
  hud-group-medium:
    fontFamily: "Noto Sans"
    fontSize: "14px"
    fontWeight: 600
    lineHeight: "19px"
  hud-lead-small:
    fontFamily: "Noto Sans"
    fontSize: "24px"
    fontWeight: 600
    lineHeight: "29px"
  hud-value-small:
    fontFamily: "Noto Sans"
    fontSize: "16px"
    fontWeight: 600
    lineHeight: "21px"
  hud-unit-small:
    fontFamily: "Noto Sans"
    fontSize: "16px"
    fontWeight: 400
    lineHeight: "21px"
  hud-group-small:
    fontFamily: "Noto Sans"
    fontSize: "12px"
    fontWeight: 600
    lineHeight: "16px"
rounded:
  key: "10px"
  item: "14px"
  row: "18px"
  card: "20px"
  menu: "22px"
  ring: "28px"
  pill: "999px"
  drawing-bar: "4px"
  drawing-card: "6px"
  drawing-frame: "8px"
  drawing-ring: "9px"
  pictogram: "12px"
  drawing-panel: "16px"
spacing:
  hairline: "8px"
  gutter: "24px"
  cluster: "28px"
  panel: "32px"
  hint-gap: "40px"
  sheet: "48px"
  edge: "96px"
components:
  tab:
    textColor: "{colors.tide-dim}"
    typography: "{typography.body}"
    rounded: "{rounded.pill}"
    padding: "6px 28px"
  tab-current:
    backgroundColor: "{colors.surface-line}"
    textColor: "{colors.foam-ink}"
  tab-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  tab-bar:
    backgroundColor: "{colors.sea-glass}"
    rounded: "{rounded.pill}"
    padding: "6px"
  status-pill:
    backgroundColor: "{colors.sea-glass}"
    textColor: "{colors.foam-ink}"
    typography: "{typography.label}"
    rounded: "{rounded.pill}"
    padding: "6px 24px"
  status-usb-icon:
    textColor: "{colors.foam-ink}"
    size: "24px"
  status-usb-dot:
    backgroundColor: "{colors.mint-focus}"
    rounded: "{rounded.pill}"
    size: "8px"
  power-button:
    backgroundColor: "{colors.sea-glass}"
    textColor: "{colors.foam-ink}"
    rounded: "{rounded.pill}"
    size: "48px"
  power-button-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  title-card:
    rounded: "{rounded.card}"
    height: "256px"
    width: "256px"
  title-card-focused:
    rounded: "{rounded.card}"
    height: "384px"
    width: "384px"
  library-cover:
    rounded: "{rounded.card}"
    width: "268px"
    height: "268px"
  button-play:
    backgroundColor: "{colors.sea-glass-strong}"
    textColor: "{colors.foam-ink}"
    typography: "{typography.title}"
    rounded: "{rounded.pill}"
    padding: "0 80px 0 64px"
    height: "72px"
  button-play-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  button-round:
    backgroundColor: "{colors.sea-glass-strong}"
    textColor: "{colors.foam-ink}"
    rounded: "{rounded.pill}"
    size: "72px"
  button-round-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  settings-category:
    textColor: "{colors.tide-dim}"
    typography: "{typography.body}"
    rounded: "{rounded.row}"
    padding: "14px 28px"
  settings-category-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  settings-row:
    backgroundColor: "{colors.sea-glass}"
    textColor: "{colors.foam-ink}"
    typography: "{typography.body}"
    rounded: "{rounded.row}"
    padding: "16px 28px"
    width: "720px"
  settings-row-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  menu:
    backgroundColor: "{colors.sea-glass-strong}"
    rounded: "{rounded.menu}"
    padding: "8px"
  menu-item:
    rounded: "{rounded.item}"
    padding: "8px 20px"
  menu-item-focused:
    backgroundColor: "{colors.mint-focus}"
    textColor: "{colors.abyss-ground}"
  preview-panel:
    backgroundColor: "{colors.sea-glass}"
    rounded: "{rounded.ring}"
    padding: "32px"
    width: "536px"
    height: "640px"
  key-cap:
    backgroundColor: "{colors.sea-glass-strong}"
    textColor: "{colors.foam-ink}"
    typography: "{typography.label}"
    rounded: "{rounded.key}"
    padding: "0 14px"
    height: "44px"
  pad-prompt:
    backgroundColor: "{colors.sea-glass-strong}"
    rounded: "{rounded.pill}"
    size: "48px"
  shoulder-prompt:
    backgroundColor: "{colors.sea-glass-strong}"
    textColor: "{colors.foam-ink}"
    typography: "{typography.label}"
    padding: "0 10px"
    height: "40px"
---

# Design System: Ariel system UI

Recorded on 2026-11-06 from the reviewed prototype `shell/design/home.html` (Home, Library,
the title page, Settings, the boot screen) and its final review captures
(`.impeccable/review/final/`). The prototype shows the **target** UI. Every rounded shape,
image, blur, gradient, particle, soft shadow and eased move below is renderer work that the
launcher does not do yet; what each one costs is listed once, in `PRODUCT.md`, "Capabilities
and Constraints", and is not repeated here. Where a token depends on one of those
capabilities, the section says so in one line.

The design system lives in the parts below, split by subject (`docs/DOC-RULES.md`); the tokens
stay in this file's front matter, where the tools read them. Each line lists a part's sections
by the names other files cite (`DESIGN.md "Section"`).

- [`DESIGN/foundations.md`](DESIGN/foundations.md): Overview (the water: the backdrop, shafts,
  dust; a row of titles with the last played first); Colors (Primary, Neutral, Theme: Mono,
  Theme: Art-led, The performance HUD's colours, Named Rules); Typography (Hierarchy); Layout (The Edge Cuts the Row Rule); Elevation & Depth
  (Shadow Vocabulary); Shapes (Drawings: Brand, the brand's arts, the wordmark).
- [`DESIGN/components.md`](DESIGN/components.md): Components: Focus, Buttons, Chips, Cards /
  Containers, Menus, Notification banner, Notification bell, Trying a display mode, Navigation (Repeat), Hints and
  Button Prompts, Backdrop, Launch screen, Boot, First run.
- [`DESIGN/icons.md`](DESIGN/icons.md): Icons (Rules; the set, `shell/launcher/icons.h`; drawn
  elsewhere, kept as they are).
- [`DESIGN/screens.md`](DESIGN/screens.md): Who is playing; Settings, Users; Settings, System
  (About: the open-source list and the licence reader); Storage (Not drawn,
  Home's card still plays it); Settings, Advanced (the WGP map); Settings, Advanced (the GPU
  clock).
- [`DESIGN/overlays.md`](DESIGN/overlays.md): over a running title: On-screen keyboard (Buttons
  by position, Layers, Variants), Home menu, Power, Message dialog (Save data list, Text field), Why a
  title ended, Performance HUD.
- [`DESIGN/package-installer.md`](DESIGN/package-installer.md): the Package Installer and Installation Location: layout,
  components (Package row, Position bar, Padlock disc), states, notifications, a game Ariel cannot run.
- [`DESIGN/dos-and-donts.md`](DESIGN/dos-and-donts.md): Do's and Don'ts (Do:, Don't:).
