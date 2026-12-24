# fontc: the launcher's glyph atlas, offline

`fontc` rasterizes the launcher's glyphs into one 8-bit coverage atlas and writes the glyph table
(`.afn`, `shell/launcher/afn.h`). `tools/texc` then turns the atlas into an R8 `.atx` in the
hardware's layout. This is point 3 of `sdk/PROPOSAL-launcher.md`: text is a fixed asset made
offline, as textures are (`sdk/PROPOSAL-mips-tiling.md`, 1A), with no font engine at run time.

| Input | Value |
|---|---|
| Fonts | Noto Sans Regular (400) and SemiBold (600), static (`/usr/share/fonts/google-noto/NotoSans-Regular.ttf`, `NotoSans-SemiBold.ttf` in `ariel-dev`, package `google-noto-sans-fonts` 20251201-2.fc44, the same release as the variable font used before 2026-11-11), pinned by SHA-256 `478c558e…3823` and `a4e91fd5…92d0`; SIL Open Font License 1.1 (`shell/font/OFL.txt`) |
| Rasterizer | `stb_truetype.h` v1.26 (public domain or MIT), from `github.com/nothings/stb` commit `6e9f34d` (2024-07-15), SHA-256 `ecd30b05e0dd4fea3a13c26810dd9e1992dc379049482c393d5a19e6b5090aab` |
| Glyphs | U+0020..U+007E and U+00A0..U+00FF; anything else is drawn as `?` |
| Styles | `DESIGN.md`'s four, in this order: Headline 48 px / 600, Title 32 / 600, Body 32 / 400, Label 28 / 400 (em size, `stbtt_ScaleForMappingEmToPixels`); the launcher's `UI_HEADLINE`..`UI_LABEL` (`shell/launcher/ui.h`) |
| The HUD's table | A second atlas and table (`out/hud.r8`, `out/hud.afn`; `HUD_STYLES`, 2026-11-18) for the performance HUD, drawn on the CPU only: Large's Lead 40 / 600, Value 24 / 600, Unit 24 / 400, Group 18 / 600 (the three-column HUD, 2026-12-18), then Medium's 32 / 600, 20 / 600, 20 / 400, 14 / 600 and Small's 16 / 600, 16 / 400, 12 / 600 (its Lead is Large's Value, 24 / 600: one style), 11 in this order (the HUD's sizes, 2026-12-19; `shell/launcher/hud_draw.h` `hud_styles`, `hud_font_ok`); 512 px wide; `shell/font/hud.afn` is versioned, `hud.r8` is rebuilt by `make -C shell`, there is no `.atx` |
| Layout | 1024 px wide, a 4x4 block of 255 first (solid rectangles), then each style's glyphs in code point order on shelves, one empty pixel around each bitmap; height rounded up to 8 |
| Metrics | bearing, advance, ascent, descent, line gap rounded to whole pixels; no kerning |

Each style is `--style PX:WEIGHT:FILE:SHA256`. `WEIGHT` must be the file's own OS/2
`usWeightClass` (OpenType specification, the OS/2 table, offset 4); `fontc` refuses a file whose
weight is not the one the style claims. The table (`AFN2`, version 2) records each style's size,
weight and font hash; version 1 had one font hash in the header and no weight, so two styles of
one size could not be told apart.

**Why static files.** Until 2026-11-11 the atlas came from the variable `NotoSans[wght].ttf`.
`stb_truetype` draws a variable font's default instance only (it applies no variation data), so
the 600 weight `DESIGN.md` asks for cannot come from that file. The static SemiBold is the
foundry's own instance, not an interpolation of ours.

The proposal named FreeType. `stb_truetype` was used because FreeType's headers are in neither
build image and a single vendored header needs no image change. Rasterizers differ in hinting and
antialiasing, not in what the checks judge: the board draws exactly the atlas it is given.

## Where the outputs live

The fonts are in `ariel-dev` (`docker/Dockerfile`, a layer of its own) and `texc` is in
`ariel-mesa`, which was built on an earlier `ariel-dev` without them. So the atlas is made in two
steps through the mounted tree: the linear atlas and the table in `ariel-dev`, the tiled `.atx`
from that linear atlas in `ariel-mesa` (it needs no font). The board is built in `ariel-dev`,
which cannot rebuild the `.atx`, so as for the other outputs `ariel-dev` cannot rebuild
(`docs/WORKFLOW/machine-traps.md`), `shell/font/ui.atx` and `ui.afn` are versioned, with the font's license
next to them. `make -C shell` rebuilds the linear atlas and compares its table with the versioned
one byte for byte.

```sh
# inside ariel-dev:f44, working directory the repository
make -C tools/fontc update && make -C tools/fontc test
# then inside ariel-mesa:26.2.6-f44, working directory tools
make -C texc texc && make -C fontc atx && make -C fontc atx-test && make -C texc clean
```

## Checks (`make test`, `make atx-test`)

| Check | Result (2026-11-11) |
|---|---|
| Two runs give the same atlas and table | equal |
| `--check`: every glyph of both ranges in each style, in order, inside the atlas; no two bitmaps overlap; no two styles of one size and weight; the white block all 255; the atlas CRC = the table's | 1024x536, 4 styles x 191 glyphs, 757 rectangles, 0 failures |
| A style whose weight is not its file's `usWeightClass` | refused by `fontc` |
| The table = the versioned `shell/font/ui.afn` | equal (`ariel-dev`) |
| `texc`'s `.atx` = the versioned `shell/font/ui.atx` | equal (`ariel-mesa`) |
| The weights in the atlas (`shell/ui_cpu_test`) | the 32 px "o" covers 1.35 times more in 600 than in 400 (39 827 against 29 405) |
