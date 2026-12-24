# Ariel's brand arts

The name and the mark are one drawing (the author's choice, 2026-11-06; `PRODUCT.md`, Brand
Commitments). The name comes from the board's codename. Ariel is also a moon of Uranus, and the
mark draws that:

- the **a** is Uranus: the orbit is a circle centred on the a's bowl;
- the orbit's right side, where it crosses the letters' height, is the **i's stem**. With a
  radius of 50 units against a 24-unit x-height, the stem bows 1.46 units, so it reads as
  straight. It ends at the x-height and at the baseline, with the wordmark's own 4-unit gap at
  each end, so the i stays whole and the orbit passes behind it;
- the **i's dot is the moon**, set on the orbit at the wordmark's i spacing (stem cap, a 4-unit
  gap, the dot), measured along the curve. The curve puts it 5.3 units left of the stem's axis;
- the letters are one rounded 5.5-unit stroke; the orbit is lighter, at 3.5, so the name leads.

| File | What | Use |
|---|---|---|
| `ariel-lockup.svg` | name and orbit | boot, the about screen |
| `ariel-mark.svg` | the a, the moon and the orbit as one continuous line, broken only around the moon (no letters to complete, so no i stem; author, 2026-11-06) | icon, loading |
| `ariel-mark-small.svg` | the mark's small cut, for 24 to 48 px (the author's choice S3 of four, 2026-11-06): orbit radius 42 at an 8-unit stroke, the a at 10, the moon 8.5 at the same angle, a 7-unit gap each side of it | icons: Settings, System, the Ariel layer at 44 px |
| `ariel-name.svg` | the name alone, straight stem and the dot above it (the prototype's wordmark) | the top bar |

Colours: the Aurora ink (`#EAF7F5`) and the focus colour (`#5EE1C9`) as fallbacks of the CSS
variables `--ariel-ink` and `--ariel-moon`, so a page can repaint them per theme. For the
renderer each art is one fixed coverage shape baked into the atlas, as the glyphs are.

Sizes: the mark is drawn above 48 px; below that its 3.5-unit orbit falls under 1.6 px (0.8 px
at 24 px) and the small cut takes over. With no i stem to meet, the small cut's orbit radius is
free, so it tightens from 50 to 42 and gives the a more of the square; its thinnest line, the
orbit, is 8 / 94 of the width: 2.0 px at 24 px, 4.1 px at 48 px. Below 24 px nothing is drawn
yet.

Rebuild (Python 3, no packages): `python brand.py .`. These are this project's own work and are
committed.
