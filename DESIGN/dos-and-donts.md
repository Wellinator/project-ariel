# Design system do's and don'ts: the rules every screen keeps

Part of [Design System: Ariel system UI](../DESIGN.md), the index that also holds the design tokens (its front matter).

## Do's and Don'ts

### Do:
- **Do** keep mint for focus: a focused element fills mint with abyss-ground text, and a large
  target also gets the 4 px ring outside a 6 px gap.
- **Do** change shape or contrast on focus (a card grows or lifts, a row fills), so focus never
  rests on hue alone.
- **Do** keep every text at 32 px or more, secondary lines at 28 px, and only the four
  size-and-weight pairs in Typography.
- **Do** put every text over title art on a scrim, a shade or glass; give a dark-ink logo the
  light logo plate.
- **Do** draw every surface from the theme roles (ground, deep, ink, dim, glass, glass-strong,
  line, empty, focus), so a theme change repaints the whole system.
- **Do** keep the frame fixed: top bar at y 48, hint row at y 964, 96 px margins, on the
  1920 x 1080 grid, centred on wider screens.
- **Do** show every hint through the prompt service: the PlayStation's labels
  on every pad, key caps for a PC keyboard; confirm last, at the right edge.
- **Do** label sample title art on screen as publishers' material, and keep it in
  `private/covers/`.
- **Do** stop the shafts, the dust and all eased motion when reduced motion is on.

### Don't:
- **Don't** fill anything mint that is not focused; current tabs, selected options and
  diagram highlights use the line fill, a dot or a 22 % tint.
- **Don't** use any other console's logos, colour schemes, typography, sounds or recognisable
  screen layouts. The one exception: the PlayStation's button labels, monochrome, in the hint
  glyphs and on the keyboard's keys, to name a button by its place on every pad (the author,
  2026-12-22), never as decoration.
- **Don't** draw a square corner in the chrome.
- **Don't** show the full-screen backdrop art sharp anywhere but the title page.
- **Don't** add a second typeface, a third weight, letter-spacing or all-capital labels.
- **Don't** make the water compete with the focus: no bending or flowing shafts, no bright or
  fast particles, no art above the theme's opacity.
- **Don't** invent a logo or art for a title that has none; show its own render and its name.
- **Don't** use imagery of a character, mermaid or anything from Disney's "Ariel"; the motif is
  the sea in general.
