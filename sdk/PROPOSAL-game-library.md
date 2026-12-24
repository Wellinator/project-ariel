# Proposal: the launcher lists the titles of a folder, with their covers (2026-11-09)

Status: **approved 2026-11-09** ("Prossiga": the recommended options 1A, 2A, 3A, 4A, points 5
and 6). **Steps 1 and 2 done 2026-11-09** (`shell/README.md`, "The library"): the CPU checks
(`png_test`, `param_test`, `ui_cpu_test`, the three titles' `icon0.png` equal to Pillow's decode in
every pixel), `ui_img` = RADV's code, the board offscreen 7/7 (`20261109-102448-phase7`). **Step 3
done 2026-11-09** (`launcher-games` on screen, `20261109-123313-phase7-kms`, PASS: title A
started from the launcher and played 372 s): **the proposal is done**. Since 2026-11-10 the library folder is
`~/ariel-lab/root/user/app/` (`sdk/PROPOSAL-storage-layout.md`). The next step of Phase 7's shell
after the MVP slice
(`sdk/PROPOSAL-launcher.md`, `sdk/PROPOSAL-title-launch.md`, both done) and the item "The full
shell: launcher listing the titles found" of `TODO/part1-phase7-shell.md`. Asked by the author on 2026-11-09: a
minimal launcher that lists the games dynamically and shows at least each one's cover.

## What is needed

Today the launcher's list is fixed in `shell/titles.conf` (Triangle, Cube) and it draws only
solid rectangles and text (one R8 coverage atlas, `shell/ui.frag`). The PS5 titles run from a
terminal: `system/ariel-run --until-trap --display --names system/libs/nid_names.tsv <folder>`
(`tests/plans/system-kms.tests`, `run-a-play`). Needed: at start, read a folder of titles; per title
its name and its cover; draw the covers; Cross starts the chosen title through the existing
lease (the launcher back when it ends).

## Facts from the sources

| Fact | Level, source |
|---|---|
| The board's folder of titles, made on 2026-11-09: `~/ariel-lab/games/<folder>/`, one folder per title, each the title's `app0` root (`eboot.bin`, `sce_sys/`, `sce_module/`, data). Three titles: A (`gameA`, 7.9 GB), B (`gameB`, 2.1 GB), the third (`gameC`, 12 GB, copied this session, 66 files and the same byte count on both sides). The old paths `~/ariel-lab/private/gameA/title` and `.../gameB/title` are now links to them, so the plans did not change | 1, `ls`, `du -sb`, `find | wc -l` on the board and the PC |
| Each title's `sce_sys/param.json`: a JSON object with `titleId`, `contentId` and `localizedParameters`, which holds `defaultLanguage` (`en-US` in two titles, `en-GB` in one) and one object per language with `titleName` | 1, the three files in `private/games/` |
| Each title's `sce_sys/icon0.png`: 512 x 512, 8 bits per channel, RGB, not interlaced (the three files). Beside it `icon0.dds`: 262 292 bytes = the 128-byte DDS header, the 20-byte DX10 header with `dxgiFormat` 98 (`DXGI_FORMAT_BC7_UNORM`), dimension 3 (2D), and 512 x 512 x 1 byte (BC7 is 16 bytes per 4 x 4 block). `pic0.png` / `pic0.dds` (3840 x 2160, the wide art) in two of the three | 1, `file`, `od` of the files; DDS layout: Microsoft "DDS_HEADER_DXT10"; format number: `dxgiformat.h` |
| How the PS5's own shell reads these files (which one, at what size) is not documented in any source the project has | none: a gap, not a claim (`docs/PS5-ALIGNMENT.md` has no row for it) |
| The SDK already makes a linear texture the program writes itself: `ariel_desc_image()` with `sw_mode` 0 gives `pitch_bytes`, `size_bytes` and `level_offset` [M-LIN]; formats RGBA8, BGRA8, sRGB RGBA8, R8, R8G8. BC formats are not in `enum ariel_tex_format` | 1, `sdk/include/ariel/desc.h`, `texture.h` |
| Build image `ariel-dev:f44`: `zlib.h` present (`zlib-devel`, `docker/Dockerfile` line 24); `png.h` and the json-c headers absent. Board: `libz.so.1` (zlib-ng compat) and `libpng16.so.16` present | 1, `ls /usr/include` in the image, `ls /usr/lib64` on the board (2026-11-09) |
| The PNG format: signature, chunks with CRC-32, IHDR, PLTE, IDAT as one zlib stream, IEND; five filter types per scanline (None, Sub, Up, Average, Paeth); Adam7 interlace optional | 1, W3C "Portable Network Graphics (PNG) Specification (Third Edition)", sections 5, 7.3, 9, 11.2 |
| The design grammar of the shell: a 1920 x 1080 grid centred on wider screens, 96 px margins, the top bar at y 48, Home's row of title cards at y 336 (384 px tall, 24 px gutter, the right edge cuts the row), the focused title's name at y 752, the hint row at y 964; covers with 20 px radius; focus = a 4 px mint ring outside a 6 px gap; a title with no art shows an empty card with its name, never invented art | 1, `DESIGN.md` ("Layout", "Elevation", "Focus", "Do's and Don'ts") |
| A lessee's flips work through the SDK's display (legacy `SetCrtc` + flips, and atomic for the overlay plane). The lease names the CRTC and the connector; the kernel adds the primary and cursor planes only. The overlay plane (69) is not leased, so `ariel-run --fps` under the launcher would see its overlay commit refused and turn the counter off (`sdk/PROPOSAL-overlay-plane.md`: "the counter turns off and the title goes on") | 1, `sdk/PROPOSAL-title-launch.md` (implementation detail), `sdk/src/display.c` |

## Options

### 1. Where the list comes from

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The folder is the library.** `--games DIR` (default `$HOME/ariel-lab/games`, the path given by the plan because the launcher runs under sudo): every sub-folder holding `eboot.bin` and `sce_sys/param.json` is a title, sorted by name. `titles.conf` keeps its lines (Triangle, Cube) after the games, and gains one line `game = <command>`, the command a title runs with its folder appended as the last argument (`./system/ariel-run --until-trap --display --names system/libs/nid_names.tsv`) | The console model: the system lists what is installed from each app's own metadata; nothing to edit when a title is copied in | A folder without `param.json` is skipped (printed) |
| B | One line per game in `titles.conf`, by hand | No new reader | Not dynamic: what the author asked against |

### 2. The name

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | `localizedParameters[<defaultLanguage>].titleName`, else `en-US`, else the folder's name; read by a small JSON reader in the launcher (`launcher/param.h`: the full JSON grammar of RFC 8259 is walked, only these keys are kept; `\uXXXX` escapes to UTF-8; a name beyond Latin-1 draws `?` as today) | No library in the image (json-c has no headers there); the reader is small and tested | Own code to keep |
| B | json-c (`json-c-devel` added to the image) | A known library | An image rebuild for three strings |

The language the system shows comes from Settings later (`TODO/part3-queue-history-optional.md`, the system settings a title
reads); until then the title's default language.

### 3. The cover

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **`icon0.png`, decoded on the CPU by a PNG reader in the launcher on zlib** (`launcher/png.h`: 8-bit gray, gray + alpha, RGB, RGBA and palette, not interlaced; every chunk's CRC checked; anything else refused and the title gets the empty card). Resampled once at load to the drawn size by an area (box) filter, written into a linear RGBA8 texture of the SDK as it is (no SDK change) | Uses only what is in the image and on the board (zlib); every pixel the GPU draws is known on the CPU, so the launcher's per-pixel checks keep working | Own decoder (about 200 lines); 0.4 to 0.45 MB read and inflated per title at start |
| B | `icon0.dds` (BC7) uploaded as it is, the GPU decodes it | No decoder on the CPU at all; the asset form a console keeps | BC7 is not in `enum ariel_tex_format` (an SDK API change), and the reference would need a BC7 decoder on the CPU; how the PS5's shell uses it is unknown (facts) |
| C | libpng (`libpng-devel` added to the image; the board has the library) | The reference decoder | An image rebuild; libpng's error handling is `setjmp` |
| D | `stb_image.h` vendored (public domain / MIT) | One header, as `stb_truetype` | A third-party decoder for every format when one is needed |

### 4. How covers are drawn

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A second pixel shader**, `shell/ui_img.frag`: `out = color * texture(img, uv)` (RGBA, straight alpha, the same blend and the same VS `ui.vert`). All covers live in **one image atlas**, a linear RGBA8 texture the launcher fills at start (the covers side by side, plus the focus ring as an image: a rounded ring made on the CPU, so nothing has a square corner). Each frame three `draw_auto` calls over the same vertex format: the background quads (atlas PS), the cover quads (image PS), the text (atlas PS). The covers' 20 px corners are cut into their alpha on the CPU (exact coverage per pixel, the reference knows it) | One more shader pair only, one texture, three draws; 1:1 mapping and nearest sampling as the text, so the CPU reference stays exact | The ring and the corners are fixed shapes (a new radius means a rebuild, as the glyphs) |
| B | One texture per cover, a PS table per cover, a draw per cover | No packing | A table and a draw per title; nothing gained |
| C | Bilinear sampling of the 512 px icons at the drawn size | No CPU resample | The GPU's filter weights are not exact, so cover pixels could not be judged per pixel |

### 5. The screen (minimal, in the grammar of `DESIGN.md`)

On the 1920 x 1080 grid centred on the board's 2560 x 1080: the wordmark "Ariel" top left
(x 96, y 48), "Your titles" (Body) above the row, one row of square covers 384 x 384 at y 336
with 24 px gutters from x 96 (the right edge cuts the row; the row scrolls so the focused cover
stays in view), the focused cover with the mint ring, the focused title's name under the row at
y 752 (the 56 px size, the atlas's largest), its folder and "Ready" as a Label line, the hint
row at y 964 ("Left / Right: move · Cross: play · Home held: leave a title"). The PS5 icons are
square, so the covers are square, not Home's 2:3 Steam covers (which have no source here). A
title without a readable `icon0.png` shows the empty card with its name. Triangle and Cube stay
in the list as two empty cards (named) after the games. Not in this step: the backdrop art
(`pic0`), the blur, the 2:3 focused hero card, motion (all in `PRODUCT.md`'s costed list).

### 6. Launching and the root question

Cross runs `<game command> <folder>` exactly as the other titles (`launcher/title.h`: no shell,
own process group, the lease in `ARIEL_DISPLAY_FD`, `ARIEL_AUDIO_DEVICE` inherited); Home held
1.0 s ends it, as today. The launcher is started as root by the plan (it opens the pad as root
in the `kms` mode, `sdk/PROPOSAL-launcher.md` facts), so the title is root through it: no `sudo`
inside the launcher. Without root at all is Phase 6's question (uaccess, a system user). No
`--fps` under the launcher (the overlay plane is not leased, facts); leasing it is a follow-up.

## Steps and checks

1. **CPU, no board** (`make -C shell check`):
   - `png_test`: PNGs made by the test itself with zlib, in each colour type and each of the five
     filters, decoded equal to the source pixels; the box resample equal to a hand-computed case.
     Controls, each seen: one flipped CRC byte, a filter byte 5, a truncated IDAT, an interlaced
     file, each refused. Plus, local only (not versioned, the files are private): the three
     `icon0.png` decoded equal to Pillow's decode on the PC, every pixel.
   - `param_test`: a `param.json` written by the test, the name in the default language, the
     `en-US` fallback, the folder fallback, `ç` to UTF-8. Controls: a missing brace, a
     duplicate default without the language, each refused or falling back as stated.
   - `ui_cpu_test`: the image quads' vertices and the reference (corners, ring) for a fixed list.
   - `launcher --dump FILE.ppm --games DIR`: the first screen as an image without a device, with
     the three covers (made on the PC from `private/games/`; I look at it before the author does).
2. **The board, offscreen** (`gfx-ok`, no screen, no sudo; `tests/plans/shell.tests`): `ui_test` gains
   a scene with two synthetic covers (gradients, so every texel differs) and the ring, judged per
   pixel against the reference. Controls: the image PS swapped for the atlas PS, the cover's uv off
   by one texel, each seen.
3. **On screen** (the author, `tests/plans/shell-kms.tests`, `launcher-games`): the launcher on the
   board's folder for 60 s with the pad; the per-frame checks as today; the author moves along the
   row, starts a title with Cross, holds Home to leave, and answers the visual question (three
   covers, the names, the ring following the focus, the game starting and the launcher back).
4. Documents: `shell/README.md`, `PRODUCT.md` (what the renderer draws: RGBA images),
   `docs/PS5-ALIGNMENT.md` (a row: the library from each app's `param.json` / `icon0`; the shell's
   real reading of them is unknown), `TODO.md`.

## To decide

1. The folder is the library: `--games DIR`, a title = a sub-folder with `eboot.bin` and
   `sce_sys/param.json`, `titles.conf`'s `game = <command>` line (**A**)?
2. The name from `param.json` in its default language, a small JSON reader in the launcher (**A**)?
3. The cover from `icon0.png`, a PNG reader on zlib in the launcher, resampled once on the CPU into
   a linear RGBA8 texture, no SDK change (**A**)? (B, BC7 straight from `icon0.dds`, would be an
   SDK proposal of its own.)
4. A second pixel shader and one RGBA image atlas (covers + ring), three draws a frame, exact per
   pixel (**A**)?
5. The screen of point 5 (square covers in Home's row, the 56 px name, Triangle and Cube kept)?
6. Titles started as root through the launcher, no `--fps` under it for now?
