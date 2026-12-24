# The pad drawing

The pad in the prototype (`home.html`, `padSvg`: Settings, Controllers and the Home menu's
Controller) is the DualShock 4 drawing from TheHoodieGuy02's "8th Gen Console Vector Gamepad
Collection" on OpenGameArt, reduced to its shapes:

- Source: https://opengameart.org/content/8th-gen-console-vector-gamepad-collection
  (`VectorGamepad.zip`, `Dualshock 4.svg`, CorelDRAW 2017, 2048 x 2048).
- License: CC0. The author's readme: "I applied CC0 license to those assets. Feel free to use
  this in your project, either with or without crediting me." Credit is given here anyway.
- Kept: the body outline, both shoulder pairs, both sticks, the d-pad, the touchpad outline,
  the four face buttons, the Home button, the two small buttons beside the touchpad.
- Dropped: every colour, the face buttons' symbols, the SHARE / OPTIONS labels, the light bar,
  the touchpad texture, the speaker grille and the d-pad arrows. CC0 waives the drawing's
  author's rights only; Sony's symbols and names are trademarks, so none of them is drawn.
  The face buttons are plain and light by position, as the prompts go.
- Styled by the prototype: the outline in `dim`, the parts in `sea-glass-strong` with a
  `surface-line` edge, non-scaling 2 px strokes, viewBox `180 465 1688 1108` (the drawing's
  bounds, about 1.5 : 1).

The source file is not committed (it carries the symbols). Rebuild the shapes, then paste them
into `padSvg` (the `@{id}` classes become the button test's `L("id")`, `@{home}` the Home
button's highlight):

```sh
python ds4conv.py "Dualshock 4.svg" ds4-shapes.txt
```
