# Ariel's user avatars

Pre-baked pictures, never the name's initial (the author, 2026-11-13; `PRODUCT.md`, "Users on
the console"). This is the first set: three generic avatars, the project's own original
drawings on the sea motif (no character, mermaid or Disney imagery). Status: **waiting for the
author's review** (the review page was published privately on 2026-11-13).

| File | Creature | Ground | Why |
|---|---|---|---|
| `avatar-nautilus.svg` | a nautilus shell: a logarithmic spiral (3x per turn) with six chamber walls | teal | a spiral: the shell grows by one rule, chamber after chamber |
| `avatar-jelly.svg` | a jellyfish: a domed bell with a scalloped rim, four tentacles, two bubbles | indigo | a bell over lines: it drifts with the water |
| `avatar-manta.svg` | a manta ray seen from above: wide wings, the two head lobes, a long tail | coral | a wide wing: it glides near the surface, where the light comes in |

## The grammar

- **120 x 120 square**, full bleed: the ground is a radial gradient from the top (lighter under
  the surface, as the backdrop's water is) to a dark of the same hue.
- **One rounded line**, 4 units (the wordmark's stroke at this scale), round caps and joins, in a
  pale ink tinted toward the ground; a faint fill of the same ink (12 %) gives the body mass;
  secondary lines (the bell's inner wall, the manta's ridge, the bubbles) at 2.4 units.
- **Told apart by shape first, colour second** (`PRODUCT.md`, Accessibility: never by colour
  alone): a spiral, a bell over lines, a wide wing; teal, indigo, coral.
- **Fixed colours**, the same in every theme, as title art is: an avatar is a picture, not
  chrome. Mint is not used (it is the focus colour only).
- **The safe circle:** every drawn point, its stroke included, lies within radius 48 of the
  centre, so the art survives a circle or a rounded-square crop (the crop is chosen with
  "Who is playing?", U3). `avatars.py` asserts it for every point it draws; the check was seen
  to fail on its first build (a jellyfish bubble at 94.2, 26.8), which was then moved in.

## For the launcher

Each avatar becomes one RGBA tile of the image atlas, rasterised offline at the size the
screens draw it (U3 decides it; 160 px is the sketch on the review page). The crop is part of
the baked tile, not a renderer feature: rounded shapes are baked coverage, as the focus ring
and the wordmark are (`PRODUCT.md`, "What it does not draw").

Rebuild (Python 3, no packages): `python avatars.py .`. These are this project's own work and
are committed.
