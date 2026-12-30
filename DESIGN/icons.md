# Design system icons: the rules, the set, where each icon is drawn and used

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

## Icons

Ariel draws its own icons from simple geometry: segments, circular arcs, a filled polygon. Nothing is
copied or traced: no third-party icon set (Lucide, Material, Phosphor or any other), no Sony asset, and
never the PlayStation logo (the author's decision, 2026-12-22). No public source describes the PS5's own
icon style (`docs/PS5-ALIGNMENT.md` "The system's icons"), so the rules below are Ariel's, taken from the
icons the prototype already drew (`shell/design/home.html`).

### Rules
- **Grid:** 24 x 24 units (`viewBox 0 0 24 24`), the icon inside it with at least 1.5 units clear at
  every edge for the stroke.
- **Stroke:** 2 units, round caps and round joins, no fill. The chevrons and the check are drawn at 2.5
  (small marks that need the weight). Filled only in a filled form (the filled star, the play triangle,
  the options dots), whose edge is the outline form's.
- **Colour:** one colour from the quad: ink on glass, ground on a mint focus fill, tide-dim for a
  secondary mark. Mint never colours an icon by itself (the One Mint Rule).
- **Sizes:** 24 px in the bar, the banner and the set's atlas row; 30 px inside the 72 px round buttons
  (`.tp-round svg`, the same 24-unit paths scaled); 22 px on a Settings row's chevron. The on-screen
  keyboard's three key icons are their own variant: a 36 x 36 grid, stroke 3 (`home.html` KICON), as
  they are.
- **How they are drawn:** baked once per image atlas on the CPU, white with alpha = coverage (4 x 4
  samples a pixel), and drawn by the GPU as one image quad each, coloured by the quad. No icon font, no
  sprite file, no library; the UI font's atlas holds no icons (`tools/fontc/fontc.c`).
- **One place per new icon:** new icons join `shell/launcher/icons.h` (the set); the icons drawn before
  it stay where they are. `shell/design/icons.html` draws every icon with the same paths;
  `shell/icons_test` checks the set (in its box, distinct, the stroke within the rule) and writes the
  gallery (`--png`: `icons-gallery.png`, `icon-<name>.png`).

### The set (`shell/launcher/icons.h`, the atlas row `library.h lib_icon_xy`)

The banner's type icons (the "banner's ... type" rows below) mark the **system's** notifications only
(source ""): since 2026-12-22 a title's notification shows that title's own icon instead (the author:
"restrict the icons to system notifications"; DESIGN/components.md "Notification banner").

| Name | Drawn (file:line) | Where used |
|---|---|---|
| download | `shell/launcher/icons.h:140` | the banner's Downloads and Copies type |
| gear | `shell/launcher/icons.h:146` | the banner's Settings type |
| trophy | `shell/launcher/icons.h:157` | the banner's Trophies type |
| document | `shell/launcher/icons.h:167` | the banner's Reports type |
| bell | `shell/launcher/icons.h:176` | the notification bell beside the power button (`home.h` `bell_draw` in `notif_list_draw.h`; over a title `home_menu_draw.h` `hmd_bell`, sampled there on the CPU) |
| star | `shell/launcher/icons.h:186` (`home.html` STAR_LINE :1434) | none in C yet (prototype: the title page's Favorite button) |
| star-filled | `shell/launcher/icons.h:187` (`home.html` STAR :1264) | none in C yet (prototype: a favourite's card and facts) |
| warning | `shell/launcher/icons.h:190` (`home.html` WG_WARN :1950, 2.2 there) | the banner of an installation that failed (DESIGN/package-installer.md); the prototype: the WGP map's uneven note |
| check | `shell/launcher/icons.h:197` (`home.html` CHECK :3642) | none in C yet (prototype: First run's done steps) |
| home | `shell/launcher/icons.h:201` (`home.html` HOMEG :3209, 3 in the `.gb` prompt) | the banner's Home cue (on since step 5) |
| chevron-down | `shell/launcher/icons.h:208` (`home.html` :777) | none in C yet (prototype: the Library's sort pill) |

### Drawn elsewhere, kept as they are

| Name | Drawn (file:line) | Where used |
|---|---|---|
| power | `shell/launcher/page_shapes.h:252` (`home.html` :747) | the bar's power button (`home.h:802`); the banner's System type |
| play | `shell/launcher/page_shapes.h:201` (`home.html` :819) | the title page's Play (`home.h:2633`); the banner's Title type |
| options | `shell/launcher/page_shapes.h:216` (`home.html` :821) | the title page's Options (`home.h:2645`) |
| info | `shell/launcher/page_shapes.h:209` (`home.html` :822) | the title page's Information (`home.h:2645`) |
| chevron-left (crumb) | `shell/launcher/page_shapes.h:197` (`home.html` :815) | the title page's crumb (`home.h:2606`) |
| chevron-left | `shell/launcher/page_shapes.h:248` | a Settings slider while it adjusts (`home.h:3146`) |
| chevron-right | `shell/launcher/page_shapes.h:244` (`home.html` CHEV :2140) | Settings rows (`home.h:2946`, `:3143`) |
| usb | `shell/launcher/usb_sign.h:89` | the status pill's USB sign; the banner's Storage type |
| key-delete, key-shift, key-space | `shell/launcher/osk_draw.h:282-288`, drawn by `oskd_icon` `:258` (`home.html` KICON :3450-3453) | the on-screen keyboard's keys |
| pad glyphs | `home.html` PADSET :3199-3201 | the prototype's hints only; the launcher's prompts are letters and baked circles (`shell/launcher/prompt.h`) |

The banner's use of the set (its type icons and the Home cue): the banner was approved by the author on
2026-12-22 and committed in the 2026-12-22 commit (`shell/launcher/notif_draw.h`, DESIGN/components.md "Notification
banner"); wired into the launcher's screens on 2026-12-22 (the old toast removed).
