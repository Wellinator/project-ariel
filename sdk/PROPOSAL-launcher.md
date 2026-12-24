# Proposal: the launcher's 2D drawing and text (2026-11-05)

Status: **approved 2026-11-05** ("prossiga": the recommended options 1A, 2A, 3A, points 4 and 5).
Two changes in the implementation of 3A, for the build images: the rasterizer is `stb_truetype`
(FreeType's headers are in neither image), and the atlas is versioned in `shell/font/` with the
font's license, because `texc` runs only in `ariel-mesa` and the board is built in `ariel-dev`
(`tools/fontc/README.md`). **Steps 1 and 2 done 2026-11-05** (`shell/README.md`): the CPU
checks, the shaders' code = RADV's, the scene on the board 4/4 (`20261105-211218-phase7`).
**Step 3 done 2026-11-05**: the launcher on screen, 3/3, visual answer yes
(`20261105-212128-phase7-kms`). **The proposal is done.**

The second part of the MVP slice of
Phase 7 (`docs/ROADMAP.md`, section 2a), after gamepad input (`sdk/PROPOSAL-input.md`, done).
Launching a title (handing over the DRM master, getting it back) is the next proposal; this one
draws the launcher and navigates it.

## What is needed

A full-screen launcher on the board's display: a background, a title line, a list of titles
with the selected one highlighted, a footer with hints, all moved by the pad. That takes
rectangles (solid and translucent), text in at least two sizes, and a frame loop with KMS flips.
Text must cover the titles' names in Portuguese (Latin-1 letters such as á, ç, õ).

## Facts from the sources

| Fact | Level, source |
|---|---|
| Every graphics piece the launcher needs is proven on the board: textured draws through a resource table, an R8 texture (`.atx` from `tools/texc`) whose red channel is the alpha of a straight-alpha blend, exact to 1 LSB (the "font atlas shape" test), vertex buffers through the vertex buffer table, `draw_auto`, KMS flips at 60 Hz with frame checks | 1, `tests/graphics/README/blend-mips.md` ("Step 4, test 3: the font atlas shape"), `tests/graphics/README/steps-4-5-cube.md` (step 5, `cube_kms`); runs `20261105-180233-phase3` (`tests/graphics/README/blend-mips.md`), `20261105-185358-phase3-kms` (`tests/graphics/README/canonical-va-ngg.md`) |
| Vertex attributes: 32-bit channels at vertex rate, one instance (`sdk/PROPOSAL-cube.md`). No instancing | 1, `sdk/include/ariel/draw.h`, `docs/DECISIONS.md` (step 5 API) |
| The display: DP-1, 2560x1080 at 60 Hz, XRGB8888 scanout used as a B8G8R8A8 color target | 1, `docs/BOARD-FACTS/machine-and-clock.md` ("The machine") |
| AGC / GNM have no 2D or text layer: the calls in `docs/PS5-ALIGNMENT.md` (level-2 names) are state objects, shaders and draws. A PS5 title brings its own UI drawing; the PS5's home screen is a system application separate from titles | 2, `docs/PS5-ALIGNMENT.md` ("Ariel call to GNM / AGC counterpart"); the separation is the console model of `docs/ROADMAP.md`, not a Sony document |
| Fonts in the build images (`ariel-dev:f44`, `ariel-mesa`): Noto Sans as a variable font (`google-noto-sans-vf-fonts` 20251201, SIL Open Font License 1.1) and Cantarell; the FreeType library 2.14.3 is installed, its headers (`freetype-devel`) are not | 1, `rpm -qa` and `/usr/share/fonts` in both images (2026-11-05) |
| The runner's `kms` mode stops the graphical session and runs the test with sudo. Without the session the pad node has no uaccess ACL for the user (`docs/BOARD-FACTS/input-and-display.md`, "Permissions"), so the launcher reads the pad as root in that mode | 1, `tests/plans/graphics-kms.tests` header; `tools/ariel.py` (`desktop`: `systemctl isolate graphical.target`) |

## Options

### 1. Where the 2D and text code lives

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | In the launcher (`shell/launcher/`): its own quad batch, text layout and shaders, built only on the SDK's existing calls. **No SDK API change** | The PS5 model: the graphics API has no UI layer, and the shell is a separate program. Nothing new for titles to depend on | A title that wants text writes its own (as on the PS5) |
| B | An SDK module (`ariel/ui2d.h`: rectangles, text) for the launcher and titles | Reuse | An abstraction AGC does not have; it would grow into a UI toolkit |

### 2. How quads are drawn

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | One pipeline for everything: each quad is 6 vertices (position in pixels, atlas UV, color, 32 bytes as `float2 + float2 + float4`, as the 32-bit channel rule requires) written by the CPU each frame into the ring slot's scratch; one `draw_auto` per frame. The PS: `rgb = color.rgb`, `a = color.a * atlas.r`, straight alpha. Solid rectangles sample a white block in the atlas, so they use the same draw. The VS turns pixels into clip space with the screen size from a constant buffer | One VS / PS pair, one texture, one draw; the exact shape the font atlas test already proved on the board | 6 vertices of 32 bytes per quad (about 200 KB per frame for 1000 quads: nothing at this size) |
| B | Instanced quads: one quad's 4 vertices, the rectangles as per-instance data | Less data | Instancing is not in the SDK: an API change for no need |
| C | A compute shader writing the UI into the scanout buffer | No raster state | Not the graphics path the titles use; blending by hand |

### 3. Where the glyphs come from

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Offline atlas**: a new tool `tools/fontc` rasterizes the glyphs with FreeType (Noto Sans from the build image) into an 8-bit coverage bitmap, `tools/texc` turns it into an R8 `.atx` (addrlib's preferred mode, one level), and fontc writes the glyph table (`.afn`: per glyph its code point, atlas rectangle, bearing and advance in whole pixels, plus the font file's SHA-256 and the pixel size). Glyphs: U+0020..U+007E and U+00A0..U+00FF. Two sizes: 56 px (titles) and 32 px (hints). The atlas is made by `make` in the image and never committed | The asset model decided for textures (pre-tiled offline, `sdk/PROPOSAL-mips-tiling.md` 1A); no font engine in the runtime or in the Phase 6 image | A new size or glyph means a rebuild; `freetype-devel` is added to `docker/Dockerfile` (the image is rebuilt) |
| B | FreeType at runtime in the launcher | Any size at any time | A font engine in the console image; text no longer a fixed asset that a test can compare byte for byte |
| C | A bitmap font in the source (for example a console font) | No tool | Fixed pixel size and look; the free console fonts are GPL data |

The Noto fonts are under the SIL OFL 1.1, which allows embedding and redistribution with the
license; since the atlas is generated in the image and not committed, nothing of the font is
published by the repository.

### 4. Exact text, so it can be judged per pixel

Glyph quads at whole-pixel positions, the atlas at 1:1 (one texel per pixel), nearest sampling,
no mips. Then every covered pixel samples one known texel and the image is computable on the CPU
from the atlas bytes and `blend_ref.h` (the blend model and tolerance of the font atlas test: 0 on
channels exact in UNORM8, 1 LSB on rounded ones). Text never scales or rotates in the launcher;
smooth scaling (bilinear, mips) is left for when something needs it.

### 5. The launcher program (MVP)

- The list of titles from `shell/titles.conf`: one line per title, `name | command`, with
  `tri_kms` and `cube_kms` as the first two. Launching is the next proposal: until then Cross
  only marks the item.
- Pad (`ariel_pad_*`): D-pad or left stick (beyond 64 from 128, with a repeat after 400 ms then
  every 120 ms) moves the selection; Cross selects; Home has no action yet (it is for leaving a
  title).
- Two scanout buffers, one frame per vblank, every frame redrawn (as `cube_kms`). `--seconds N`
  ends it for tests; the author's screen keeps working because the runner restores the session.
- The pad is read as root under the `kms` mode (the facts above). The uaccess question for the
  final image belongs to Phase 6.

## Steps and checks

1. **CPU** (`make -C shell check`, `tools/fontc`): fontc's output is the same on two runs (CRC of
   atlas and table); every glyph of both ranges is present and inside the atlas; glyphs do not
   overlap; the white block is all 255. The text layout (`"Ação"` and a line with every ASCII
   glyph) gives the quads written by hand from the table. The two new shaders (`ui.vert`,
   `ui.frag`) compile to RADV's code (`tools/shaderc`, `make radv-cmp`, every case).
   Controls: a glyph moved by one pixel in the table, a quad from the wrong glyph.
2. **The board, offscreen** (`gfx-ok`, no screen, no sudo; `tests/plans/shell.tests`): `ui_test` draws
   a fixed scene (background, solid and translucent rectangles, strings in both sizes, the
   accented letters) into a B8G8R8A8 target and judges every pixel against the CPU reference.
   Controls, each seen: blending off, the atlas UV off by one texel, the wrong glyph table.
3. **On screen** (`kms`, the author in their window): `launcher --seconds 30`: the first and last
   frames judged against the reference, each frame spot-checked before its flip, flips at 60 Hz,
   then the author moves the selection with the pad and answers the visual question.

## To decide

1. 2D and text inside the launcher, no SDK API change (**A**)?
2. One textured-quad pipeline, 6 vertices of 32 bytes per quad from the CPU, one draw per frame
   (**A**)?
3. An offline atlas from `tools/fontc` (FreeType, Noto Sans, Latin-1, 56 px and 32 px) through
   texc, generated at build time and not committed, `freetype-devel` added to the image (**A**)?
4. Exact text: whole-pixel positions, 1:1 atlas, nearest sampling, judged per pixel?
5. The launcher MVP as in point 5 (`titles.conf`, navigation, Cross marks until the launch
   proposal)?
