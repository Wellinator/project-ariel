# Phase 7: the console shell

The launcher, gamepad input, title launch and audio: the last row of the console contract
(`docs/ROADMAP.md`). Since 2026-11-05 its MVP slice runs first, on the current Bazzite, before
Phases 4 to 6 (`docs/ROADMAP.md`, section 2a). Phase 7 is done only on the Phase 6 USB image.

## Input (`sdk/PROPOSAL-input.md`, approved 2026-11-05)

The PS5's pad model: a title opens pad 0 and reads a state in one fixed layout
(`ariel_pad_read_state`, `ariel_pad_read`), with the PS5's button bits, sticks 0..255 at rest
128, analog triggers 0..255. It never sees `evdev`, the driver or the controller's layout. Home
is the system's button (`ariel_pad_system_buttons`, for the launcher).

- `sdk/include/ariel/pad.h`, `sdk/src/pad.c`: the translator (one state per `SYN_REPORT`, the
  reread after `SYN_DROPPED`, a queue of 64) and the device side (each process opens the node,
  no grab; virtual devices refused; the `xpad` table only; a rescan once a second after an
  unplug).
- The board's controller (survey of 2026-11-05, `docs/BOARD-FACTS/input-and-display.md`): its buttons carry
  Nintendo labels, and the table is by Xbox position, so the labels play no part. xpad sends X
  (left) as `BTN_NORTH` and Y (top) as `BTN_WEST`; the table maps them by code.

### Step 1, CPU (`make -C shell check`)

`pad_test` feeds the translator the press order recorded on the board, with the values seen
there, and checks each state against bits written by hand from the PS5 table: each button
alone, the triggers (the bit above 0, the value as is), the D-pad and a diagonal, the stick
extremes and a recorded peak (-26240 -> 25), rest at 128, Home outside the title's state, key
repeat, an unknown key counted and ignored, the timestamp, the queue (order, `num` smaller than
the queue, overflow keeps the 64 newest), `SYN_DROPPED`, the device check on the board's three
nodes, and the first offsets of the PS5's state layout.

Controls, all seen: X / Y taken by their compass names, Kyty's stick formula (rest 127), Y
converted like X (xpad's bitwise NOT on Y left in: the board's rest -1 gives 127), two
presses under one `SYN_REPORT`, a reader that ignores the reread, Steam's virtual pad. A mutation
of the SDK itself (X and Y swapped in `pad.c`) makes the two X / Y checks fail.

Result 2026-11-05: 0 check failures, 6/6 controls seen.

### Step 2, the board (`tests/plans/shell-pad.tests`, no screen, no sudo, the author presses)

`pad-all`, `pad-reconnect`, `pad-deadzone`, one at a time. **Done 2026-11-05, 3/3.**

- `20261105-203909-phase7-pad` (`pad-all`): FAIL, two causes. `pad_dump` started its window on
  the state read at open, so it ended before the first press (fixed: the open state is not new).
  And the first state was not at rest: Y read 127 on both sticks. The cause is xpad's bitwise NOT
  on Y (`docs/BOARD-FACTS/input-and-display.md`, "Rest"); the Y conversion now undoes it, and the `y-as-x`
  control was added to `pad_test`.
- `20261105-204239-phase7-pad` (`pad-all`): PASS. The state at open at rest (128 on all four
  axes), 505 states, all 16 PS5 bits and Home seen set and cleared, every axis from 0 to 255
  (left X from 1, inside the +-2), the sticks back at exactly 128 after each release.
- `20261105-204500-phase7-pad` (`pad-reconnect`): PASS. One unplug gave two cycles, because the
  dongle disconnects once more by itself after it comes back (`docs/BOARD-FACTS/input-and-display.md`,
  "Reconnection"). Both were followed: rest state with `connected` false, the pad back within
  0.9 s of the kernel's input device, `connected_count` 1 -> 2 -> 3.
- `20261105-204643-phase7-pad` (`pad-deadzone`): PASS, but the tool's metric was wrong. It
  took the last value within 64 of rest before the next excursion, which is the stick on its way
  out again, and reported 57 to 63. Read again with "the state followed by 250 ms with no new
  state", the same log gives 18 left and 19 right releases, all at exactly 128. `pad_dump` now
  uses that rule.
- `20261105-205056-phase7-pad` (`pad-deadzone`, the corrected tool): PASS, 20 left and 23 right
  releases, the largest settled offset 0. `ariel_pad_get_info` reports a dead zone of 0 for
  this controller.

## Sony pads (`sdk/PROPOSAL-sony-pads.md`, approved 2026-12-19)

A DualSense or DualShock 4 under the kernel's `hid-playstation` (driver name `playstation`) is read
through a second table: Cross `BTN_SOUTH`, Circle `BTN_EAST`, Triangle `BTN_NORTH`, Square
`BTN_WEST` (unlike xpad, where `BTN_NORTH` is the left button), the L2 / R2 bits from the pad's own
`BTN_TL2` / `BTN_TR2` (the analog value carries no bit, 2A), the sticks and triggers as the
driver's bytes 0..255. PS is Home and Create is `ARIEL_PAD_SYSTEM_CREATE`, both only on the system
side (4A). The touch pad's click is `BTN_LEFT` on the pad's sibling Touchpad node
(`ariel_pad_find_touchpad`: the same HID parent in sysfs, `INPUT_PROP_BUTTONPAD`); its own
`SYN_REPORT` commits the last state with the click changed, never a gamepad report half read (3A).
`pad_dump` prints `[CREATE]` beside `[HOME]`.

### Step 1, CPU (`make -C shell check`)

`pad_sony_test`: every key of the table alone (its bit, nothing on the system side), PS and Create
only on the system side, the sticks' ends, rest and clamp, the triggers without bits and with the
pad's bits, the hat, the reset keeping the table, xpad's rows unchanged; the click (alone, held
with Cross, released, arriving between a gamepad event and its `SYN_REPORT`, the queue's two
states, a drop and the reread); the sibling search on a fake sysfs tree (a DualShock 4's three
nodes, another controller's Touchpad, the xpad pad, a two-word bitmap); the classification
(`playstation` and `xpad` accepted, `hid-generic` refused, the Motion and Touchpad nodes not pads).
Controls, all seen: xpad's North / West rows, Create in the title's state, the L2 bit from the
analog value, xpad's stick conversion, a touch commit from the state being built, no `BUTTONPAD`
on the Touchpad, another controller's Touchpad, the Motion node as a pad, a `hid-generic` pad.
Result 2026-12-19: 0 check failures, 9/9 controls seen; `pad_test` unchanged (0, 8/8).

Not proven on the CPU: that up and left are 0 on the sticks, that `ABS_Z` / `ABS_RZ` are L2 / R2,
that hat value 0 is up, the dead zone (0 reported until measured), the sysfs tree's real shape and
whether the launcher may open the Touchpad node on the image (if not, the click is missing and
stderr says "no Touchpad node read"): step 2, the board with the author's DualShock 4
(`tests/plans/shell-pad.tests`, `sony-*`). `scan()`, the two-node drain and the close are read,
not tested on the CPU.

A known limit (the review of 2026-12-19): each read drains the gamepad node first, then the
Touchpad node, so a click that came before gamepad reports read in the same drain is queued after
them, and the queue's timestamps can step back once. `ariel_pad_read_state` (the latest state) is
not affected.

Review gate 2026-12-19: PASS (a separate agent; 13 of 14 mutations of `pad.c` caught by
`pad_sony_test`, the 14th, the hat's X sign, by `pad_test`).

Step 2, the board, 2026-12-19 (the author's DualShock 4 by USB): every `sony-*` case passes, and
`pad-all` on the Machenike after it (`docs/BOARD-FACTS/input-and-display.md`, "A DualShock 4 over
USB"). The dead zones measured, 8 left and 10 right, are what `ariel_pad_get_info` reports for the
`playstation` table. `pad_dump` changed for a pad that reports at rest (2026-12-19): a release is
also settled when the stick stays within 4 for 0.25 s near rest, and `--expect all` takes rest
within the SDK's dead zones. Not checked: the launcher's own process opening the Touchpad node.

## SDL pads (`sdk/PROPOSAL-sdl-pads.md`, approved 2026-12-20)

A pad whose driver has no table (`hid-generic` and the like) needs `EV_KEY`, `EV_ABS`, `ABS_X` and
a key in `BTN_JOYSTICK..+15` or `BTN_GAMEPAD..+15` (a Joystick-application pad has no `BTN_SOUTH`),
then an entry in SDL's controller database (`/usr/share/arielos/pads/gamecontrollerdb.txt`, its
`platform:Linux` lines whose bus is USB: only those ship in the image, so a Bluetooth pad of no
table is refused), read only when such a pad appears; without one it is refused, "no mapping
for its USB id" (1A), and while the file cannot be read, "the pad database cannot be read" (not
kept: the next scan tries again). `xpad` and `playstation` pads keep their tables and never reach the
database. The match and the numbering are SDL's (3A, SDL release-2.32.10): the GUID from
`EVIOCGID` and the whole `EVIOCGNAME` (CRC-16/ARC), the version then the version 0, `crc:`
honoured; buttons from `BTN_JOYSTICK` up then the keys below it; digital hats; axes skipping
them; half-axes, `~`, SDL's axis scale and hat band. The PS5 bits by point 4's table: `a b x y`
Cross Circle Square Triangle by position, `guide` Home, `misc1` Create, `back` TOUCH_PAD (or
Create when the entry has `touchpad`); the sticks through xpad's byte rule, the triggers
SDL's 0..32767 `>> 7` with their bits above 0. `ariel_pad_get_info` reports the stick axes' `flat`
on the 0..255 scale (5A: 15 for `hid-generic`'s 0..255 axes). `pad_dump` prints the entry's name.
One deliberate deviation from SDL: a pair naming an input the node does not have gives nothing
(SDL reads it as 0: a trigger half pressed with its L2 / R2 bit held, a whole axis as a button
held).

### Step 1, CPU (`make -C shell check`, `check-pad-sdl`)

`pad_sdl_test` on database lines quoted verbatim from `mdqinc/SDL_GameControllerDB` at `3fcd764d`
(zlib licence, Sam Lantinga) and synthetic nodes: the CRC's check value and the GUID by hand, the
version choice and fallback, `crc:` (in the field and in the GUID), lines of other platforms and a
hint that is off, every bit of point 4's table, triggers as buttons and axes, half-axis D-pads,
sticks from a hat, `~`, an analog hat pair kept as axes, the hat's one-third band, dead zones, the
classification, pairs on absent axes giving nothing. Controls (builds of `sdk/src/pad.c` with
`ARIEL_PAD_SDL_MUTATION` 1..10, each must
fail its own checks): the GUID big-endian, no version fallback, the keys below `BTN_JOYSTICK`
first, an analog hat pair as a hat, `~` ignored, a half-axis D-pad read whole, a pad with no entry
accepted, an `xpad` / `playstation` pad sent to the database, a non-Linux line taken, an absent
input read as 0 (SDL's way). Result 2026-12-20: 0 check failures, 10/10 controls seen; `pad_test` (0, 8/8) and `pad_sony_test` (0, 9/9)
unchanged.

Not proven on the CPU: `scan()` reading a real node (the ioctls, the database file on the image,
the per-node cache of the database's answer) and a real pad's entry: step 3, the board with a
listed generic USB pad.

## The launcher's 2D layer (`sdk/PROPOSAL-launcher.md`, approved 2026-11-05)

No SDK API change: the launcher draws with the calls titles use. Every quad (a solid or
translucent rectangle, or one glyph) is 6 vertices of 32 bytes (`shell/ui.vert`: clip-space
position, atlas uv, a flat color) written by the CPU into the ring slot's scratch, one V# in that
slot's vertex buffer table, one `draw_auto` per frame. `shell/ui.frag`: the color from the quad,
alpha = the quad's alpha times the R8 atlas's coverage; solid rectangles sample the atlas's
block of 255. Straight alpha (`CB_BLEND0_CONTROL` 0x65010504, the font atlas test's word).

- `tools/fontc` (`tools/fontc/README.md`): Noto Sans, U+0020..U+007E and U+00A0..U+00FF, 56 and
  32 px, one 1024x440 atlas (since 2026-11-11 `DESIGN.md`'s four styles in two weights, 1024x536:
  "The system UI in the launcher" below); `texc` makes `shell/font/ui.atx` (R8, `SW_64KB_R_X`); the table is
  `shell/font/ui.afn` (`launcher/afn.h`). Both versioned (texc runs only in `ariel-mesa`).
- `launcher/ui.h`: the quad list (the one source of truth), the text layout (whole-pixel pen,
  1:1 atlas), the vertices, and the CPU reference: coverage times alpha in FP32, the FP16
  export rounded toward zero, `tests/graphics/blend_ref.h`.
- `launcher/ui_gpu.h`: the blobs, the atlas, the tables and the per-frame recording.

### Step 1, CPU (`make -C shell check`; the shaders in `ariel-mesa`)

- `tools/shaderc`: `ui_vs` / `ui_fs` compiled to RADV's code (`make radv-cmp`, every case equal,
  the `ui` case's five controls seen); `make test` reproduces `shell/aco/`.
- `tools/fontc`: deterministic, every glyph present, no overlap, the white block, the table and
  the `.atx` equal to the versioned ones.
- `ui_cpu_test`: the table parses and matches the linear atlas rebuilt in `ariel-dev`; UTF-8 to
  Latin-1; "Ação" laid out glyph by glyph against the table by hand; the vertices of a glyph and
  of a solid rectangle; the reference on an 8x4 image by hand (opaque white, half-transparent
  orange: 0xff885018). Controls seen: a glyph moved by one pixel in the table, a quad from the
  wrong glyph. Result: 0 failures, 2/2 controls.

### Step 2, the board offscreen (`tests/plans/shell.tests`, gfx-ok)

`ui_test` draws a 253-quad scene at 2560x1080 into a B8G8R8A8 target, two backgrounds, and judges
all 2 764 800 pixels: 0 difference where the model is exact, 1 where it rounds.

- `20261105-211218-phase7`: **4/4**. The scene within the tolerance in both iterations (largest
  difference 1), guards intact. Controls seen: blend off (44 853 px beyond the tolerance),
  uv + 1 texel, the other size's table (133 721 px).
- `20261105-211333-phase7` (`ui` again, with the tie statistics): about 374 000 pixels are off
  by exactly 1, all in R and all below the model. They are the translucent rectangle's exact
  rounding ties (R = 127.5 + dst / 2): of 473 361 tie pixels, 358 828 came out one lower and the
  rest as rounding up. The CB's internal blend precision decides a tie (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`,
  "Exact rounding ties"); the tolerance of 1 holds.

### Step 3, on screen (`tests/plans/shell-kms.tests`, kms, run by the author)

`ariel_launcher` (`launcher/launcher.c`): the titles of `shell/titles.conf`, the selection
moved by the pad (D-pad or left stick, repeat after 400 ms then every 120 ms), the bottom button
marked a title (since the title launch it starts it), Home counted. Two scanout buffers, every frame
redrawn. Checks as `cube_kms`: frame 0 and the last frame in every pixel against the reference
of the state they show, every frame sampled every 40th pixel before its flip, flips, scanout.
`--dump FILE.ppm` writes the first screen's reference without a device (`make check`).

`20261105-212128-phase7-kms` (run by the author): **3/3, visual answer yes**, no kernel message.

- `launcher`: frame 0 and the last frame right in every one of 2 764 800 pixels, the samples right
  on all 2329 frames before their flip (4 024 512 samples); the author's 18 moves (D-pad and
  stick, with repeat), 3 marks and 1 Home press in the log; 22 references built (one per state).
- `launcher-no-draw`: the missing UI seen on 471 of 471 frames and in both full checks.
- `pad-acl-no-session`: with the graphical session stopped the pad node has **no ACL for the
  user** (`root:input` 0660 only), so the launcher reads it as root here (`docs/BOARD-FACTS/input-and-display.md`).
- **Flips: 58.2 per second** (2329 in 40.02 s; the control 58.8), where `cube_kms` reached
  60.0. The control draws no UI, so the cost is on the CPU side of the frame, not the GPU's.
  Not measured; the likely part is the check itself (1728 scattered reads of write-combined
  VRAM per frame, against about 73 in `cube_kms`) and the reference rebuilt at each state change.
  To time the frame's stages before the launcher is the system's front end; the checks should
  then be optional.

## Launching a title (`sdk/PROPOSAL-title-launch.md`, approved 2026-11-05)

The launcher stays DRM master. For a title it waits for its pending flip, leases the CRTC, the
connector and the CRTC's primary and cursor planes, starts the command of
`titles.conf` with `fork` + `execv` in its own process group, the lessee fd inherited and named in
`ARIEL_DISPLAY_FD`, and closes its own copy so the lease ends when the title's file closes. The
SDK takes that fd in `ariel_device_open(d, NULL, false)` (close-on-exec, the variable unset; an
invalid value fails, never a fallback to `/dev/dri`), so `cube_kms` and `tri_kms` run unchanged.
While the title runs the launcher makes no KMS call and submits nothing; it reads the pad for
the Home menu (since 2026-11-18, M3: Home pressed opens it, `launcher/hud_live.h` draws
it; Close title revokes the lease, `SIGTERM` to the group, `SIGKILL` 2.0 s later). Home held
goes to the launcher's Home with the title kept open behind it (2026-11-18,
`sdk/PROPOSAL-home-with-title-open.md` step 2, `launcher/hold.h`, below). Without the
menu (no overlay plane, a probe) Home held 1.0 s closes the title the same way. After the
title the menu ignores the pad until every button is released, the launcher modesets the buffer
it showed last and checks the scanout, and prints the time from the title's end to that check.

- `launcher/lease.h` (2026-11-17, `sdk/PROPOSAL-home-menu-over-title.md` step 2): the launcher's
  file has `DRM_CLIENT_CAP_UNIVERSAL_PLANES` and `ATOMIC` (set after the display opens; since
  2026-11-18 its own modesets and flips are atomic commits too, the display placed for the HUD's
  overlay, `launcher/hud_live.h`), so the kernel adds no plane to a lease by itself
  (linux `drm_lease.c` `fill_object_idr()`) and refuses one that names none (`validate_lease()`).
  The lease names the CRTC's primary and cursor planes, the same set the lease held before the
  cap, and the overlay plane stays the launcher's. "The CRTC's" plane: of its type, the one whose
  `possible_crtcs` is exactly the CRTC's bit (amdgpu: primary `1 << i`, cursor the CRTC's mask,
  overlay `0xff`), else the one that includes it; two or more are refused. The `[title] ... lease`
  line prints the planes. `lease_test` (in `make check`): every CRTC of a model of amdgpu's planes,
  run through a model of the kernel's lease rules: accepted, primary and cursor held, the overlay
  not, the old set; odd devices (no cursor, a shared primary, two exact primaries, none). Controls:
  every plane that can show on the CRTC leases the overlay; the old list with the cap is refused.
  Not run on the board yet (a lease needs DRM master: the author's window); the title side is
  unchanged (it leased the same two planes before).
- `launcher/hud.h` (2026-11-17, `sdk/PROPOSAL-frame-telemetry.md` 3A, step 4's model): the
  performance HUD's numbers at a time `now` from a copy of the title's frame records. Level 1: the
  FPS sampled every 500 ms (MangoHud's default sampling); level 2: the last screen time, and p50 /
  p99 / max / 1% low over the last 200 pictures (MangoHud's history; `ariel_frame_stats`); level 3:
  the last 200 finished pictures as bars (the same window as level 2; screen time, vblanks held
  from the flip events' count, the title's own frame time from its submissions), vblanks held
  beyond the median and the latency p50; `hud_lines()` the text. GPU time per frame
  (2026-11-18, `sdk/PROPOSAL-gpu-frame-time.md` step 2, the model only; the drawing is the UI
  track's): level 2 also carries the GPU time p50 / p99 / max over its window and the picture on the
  screen's, each level-3 bar its picture's (`gpu_ns`, `gpu_known`); `hud_test` checks them against
  the script (control: the next picture's GPU time on a bar). Every value is taken at the last picture shown while the title is
  on time (MangoHud updates at a present); once the picture on the screen is late (on it longer
  than the recent median of vblanks held plus half a period) the stall is shown as it happens: the
  head time counts, the FPS is sampled at the HUD's clock and the graph ends in a live sample,
  finished at its own value when the next picture comes (no jump). `hud_test` (in `make check`):
  a scripted 60 Hz title with one frame in ten held 3 and a flip of the buffer already shown;
  every value from the script. Controls: the bars timed by the submissions (one picture off: 203
  of 240 bars wrong), live at all times (moves between two on-time pictures), never live (a stall
  leaves the model).
- `launcher/hud_draw.h` (2026-12-18, "Three columns", the author's choice on the impeccable decision
  page; the direction in `.impeccable/surfaces/shell-launcher-hud-draw-h.md`; it replaces the
  MangoHud-style panel of 2026-11-17/18 and the top bar of 2026-12-18, both rejected): the model
  drawn on the CPU into the overlay plane's premultiplied ARGB8888 buffer (780 x 345 at most, at
  (96, 64) by default; since 2026-12-19 at the user's corner and size, Large / Medium / Small, each
  with its own styles, `launcher/hud_opacity.h`) in the HUD's own type (`font/hud.afn`: Lead
  40/600, Value 24/600, Unit 24/400, Group 18/600 at Large, `hud_font_ok()`): a deep-trench plate at .80, 16 px radius, no edge; level 1 one line, the
  FPS and the temperature; levels 2-3 three columns, FRAME (FPS, last screen time, 1% low; level 3
  p99), GPU (GPU %, applied clock and "limited", CUs; level 3 latency), HEAT (temperature, the user's
  limit), each under a 3 px rule and its name in the group's hue (#7CC4F4, #B4A2F6, #E3CFA2); level
  3 the frame-time trace across the plate (the last 200 screen times in the frame hue over the GPU
  time's area in the GPU hue at .38, a 33.3 ms reference, the scale 0 to the largest sample and
  never under 50 ms) under "frame time, last 200" and "N vbl late · max X ms". States: amber on the
  temperature within 5 C of the user's limit (`hud.h` `hud_heat_warn`), coral while the picture on
  the screen is late (the last screen time, the caption's count and max, the live segment). Every
  value at a fixed x. `hud_test` checks the table, the plates' sizes and what is outside them, the
  text inside the padding, the heads' hues, the warning's threshold, "limited", the trace (line,
  area, reference, nothing else), the caption apart at its widest values, the values fixed as digits
  change, the title on time still, a stall live and finished, two long samples apart, "--" with no
  data, the caps; controls: the heads in one hue, the warning only at the limit, level 1's
  temperature following the FPS, the late state in plain inks, the area from the screen time or the
  next picture's GPU time, the fixed 0..50 ms scale, live at all times, never live. `hud_test --png
  <dir>` writes the levels and the states over a stand-in title at 1920 and 2560 x 1080.
  `hud_draw8()` (2026-11-17) is what the launcher runs per picture: the plate drawn once and kept,
  the rest blended in 8 bits (`launcher/canvas.h`'s 8-bit mode); `hud_test` compares it with
  `hud_draw()` at every level (every channel within 2 / 255) and prints its time (level 3: 0.51 ms
  against 4.4 ms on the test CPU, not judged); control: the kept plate not redrawn on a size change.
- `launcher/hud_live.h` (2026-11-18, T3; `PROPOSAL-home-menu-over-title.md` option C): the HUD
  over every title the launcher runs. The launcher is always placed 1:1 at the mode's size
  (`ariel_display_place`, its modesets and flips atomic commits) and makes its overlay plane at the
  mode's size at start (without one, or on a mode smaller than the HUD, the titles run without
  it, printed). Before each lease: the overlay cleared and turned on, one commit; a memfd for the
  frame records (`title_run.perf_fd`, `ARIEL_PERF_FD`) whose status page holds the level (`--hud
  0..3`, default 2, FPS + frame time: `sdk/PROPOSAL-frame-telemetry.md` point 5). While the title
  runs a thread at nice 10, pinned to the CPUs outside a PS5 title's 0x1FFF, draws the HUD into
  the buffer being scanned out (`ariel_display_overlay_front`) at (96, 96) with no commit: on each
  new record, on a change of level, and once per vblank period while there are records (the late
  state counts); nothing until the title has set up its block (a title that reports no frames
  gets no HUD); each drawing the whole 448 x 332 rectangle, so a smaller level leaves nothing
  behind. After the title the plane goes off with the launcher's modeset. Printed: "[hud] level N
  over the title" and "[hud] K drawings; the thread at nice 10, pinned ...". `hud_test` runs the
  thread's step, `hud_live_step()`, on a scripted ring into a stand-in buffer (12 checks: nothing
  before the block, "--" once, a redraw on records, none 1 ms later, one per period through a
  1.5 s hold, level up, down, off, a bad level; each drawing equal to `hud_draw8` of the ring's
  model, nothing past the rectangle); controls: no redraw without a record, only the panel copied.
  The `--probe` options keep their own thread and replace this one.
  The Home menu's layer (2026-11-18, M3): the same thread is the plane's one writer. The launcher's
  loop feeds every pad state and Home's press / hold to `launcher/home_menu.h`, writes the status
  page (`hm_publish`) and hands the state over (`hud_live_menu_set`, a copy under a mutex); the
  thread draws the menu (`home_menu_draw`, canvas 8-bit mode) into a full-screen layer in system
  memory and writes it into the shown buffer, the HUD composed under it (menu + HUD x (1 - menu
  alpha)), on every HUD drawing while the menu is up; closing draws the layer once more,
  transparent. Close game after its question calls `title_close()`; the HUD level chosen is kept
  for the next titles. `--auto-home` presses Home, then presses Down (0.5 s after the opening), Cross
  (2.5 s: the question), Down (3.0 s) and Cross (3.5 s: Close game). One Down is enough whatever rows exist:
  Close game is the other row of the Game group, where the menu opens (2026-12-29; `auto_menu` in `launcher.c`,
  a static assertion on the order). Printed: `[menu] opened / HUD level / asks / Close title at T s`,
  `[hud] the Home menu drawn N times, the longest drawing and writing of the screen X ms`.
  `hud_test`: six steps over a 1920 x 1080 stand-in screen, every pixel against the menu drawn
  alone with the ring's HUD under it (composition computed in doubles); controls: the HUD copied
  raw over the menu, the layer not written at the closing. The first opening took 32 ms on the
  dev PC's CPU in system memory (the stand-in's float blend of 2 M pixels); the board, writing
  write-combined VRAM, not measured.
  A title's text field (2026-11-24, K3 1c part c2): the same thread draws the on-screen keyboard
  into the same layer. The loop hands the keyboard over after each change (`hud_live_osk_set`:
  `osk.h`'s state, its form (the text field, or libSceIme's keys alone), the Done label from the title's enter value: 1 Send,
  2 Search, 3 Go, else Done; a generation count of its own); the thread draws the layer again on a
  new generation of the menu or the keyboard and when either drawing's time comes (the caret's
  blink). Bottom to top: the keyboard, the menu over it; both closed,
  the layer is written once more transparent. The author's rule (2026-11-24: "the keyboard is the
  system's modal layer; the HUD is hidden under it"): while the keyboard is up the HUD is not
  composed (its rectangle shows the layer alone, the menu over the keyboard too) and it comes back
  when the keyboard closes; the menu alone over a title keeps the HUD under it. The dialog page is made only when this thread runs
  with its layer (the thread now starts before the lease); else no `ARIEL_DIALOG_FD` and one
  `[dialog]` line. `hud_test`: eight steps over the 1920 x 1080 stand-in (open, quiet, the blink,
  a letter typed, the menu over it, Resume, closed, nothing after), every pixel against the
  keyboard (and menu) drawn alone, the HUD hidden; controls: the HUD raw, the menu under the
  keyboard, no blink, the HUD kept under the keyboard, the layer not written at the closing; and
  the HUD's rectangle checked hidden under the keyboard and back after it closes. `--png` adds the keyboard over a
  stand-in title with the HUD and the menu over it at 1920 and 2560 x 1080.
  A title's message and error dialogs (2026-11-29, D6 step 3; kinds 3 and 4): the same thread
  draws them in the keyboard's place (`hud_live_msg_set`: a copy of `dialog_host.h`'s state and
  "<title> · message" / "<title> · error", a generation count of its own; a closed state handed
  over while none is shown is no news), with `msg_draw.h`, under the Home menu (DESIGN.md "Message
  dialog"), the HUD hidden under it as under the keyboard. The launcher shows every kind
  (`DLG_SHOWS_ALL`); while a message is up and the menu is not, the pad goes to its buttons
  (`msg_pad.h`), and Home is Home as ever (a press the menu over it, a hold to Home with the title
  kept open; the dialog waits). It is drawn again on the poll's event, a pad action and a progress
  bar's change. `hud_test`: eleven steps (a Yes / No message opened with its veil, the HUD hidden,
  quiet, the focus moved, the menu over it, Resume, chosen, the HUD back, an error dialog opened
  and aborted, a closed state handed again drawing nothing), every pixel against the message (and
  menu) drawn alone; controls: the message over the menu, the HUD kept under it, the layer not
  written at the closing.
  A title's save data dialog (2026-11-29, D6 step 4c; kind 5): shown since this step
  (`DLG_SHOWS_ALL | DLG_SHOWS_SAVE`), drawn by the same thread in the message's place (one dialog
  at a time; `hud_live_msg_set` with "<title> · saved data"), with `save_draw.h`, under the Home
  menu, the HUD hidden under it. When a request opens, `title_loop` reads its saves' details
  (`save_list.h`, the root by the runtime's rule `root_rule.h`, the title id by the runtime's rule
  too, `../system/libs/title_id_rule.h` `ariel_title_id_dir` on the title's folder, shared with
  `kernel_file.c`: titleId, "unknown-title" when missing, holding a '/' or starting with '.', 63
  bytes at most, the library's `id` cut the same; no id, a `[dialog]` line says so, the details
  stay zero) and hands them over once per request (`hud_live_save_infos`: copied under the mutex
  into the struct's own buffer with a generation of their own, then into the thread's copy; a focus
  change hands the host's state alone). The details live in three static buffers of 256 `struct
  save_info` (1336 bytes each, about 334 KiB a buffer, about 1 MiB in all): `g_open.save_infos`
  (the loop's), `g_hud.sinfo_in` and `g_hud.sinfo` (the thread's), held for as long as the launcher
  runs, under a title too. The list's scroll is the thread's, kept across the layer's reset back
  from Home, 0 for another request or a new title (`hud_live_save_forget`). The pad is the message's (`msg_pad.h` onto `dlg_host_save_act`: Up / Down, Cross
  chooses, Circle cancels), Home as over a message; `[dialog]` lines at the opening (mode, rows, the
  records read) and the answer ("OK, <dir>" / "canceled"). `hud_test`: sixteen steps (a list of 12
  saves opened with its details, the HUD hidden, quiet, the focus moved with no new copy and the
  panel moved, scrolled to the tenth, the scroll kept back on the sixth, the scroll kept across the
  layer's reset as back from Home, the menu over it, Resume, chosen, the HUD back, a mode 5 bar
  opened, its rate 40 then 70 % drawn with the longer fill, aborted, a closed state again drawing
  nothing), every pixel against the list (and menu) drawn alone with the same details; controls:
  the list over the menu (`HUD_LIVE_CTL_SAVE_OVER_MENU`), the HUD kept under it, the layer not
  written at the closing, the scroll dropped at the reset (`HUD_LIVE_CTL_SCROLL_RESET`), the details
  never handed over. `param_test`: the title id's rule (normal, missing, empty, '/', ".", "..",
  ".x", the 63-byte cut equal to the library's, no param.json, the folder with neither file /
  param.sfo only / param.json); control: an id starting with '.' kept.
- `launcher/overlay_probe.h` (2026-11-17, `--probe overlay` with `--auto`; the proposal's step 3,
  `tests/plans/shell-kms.tests` `overlay-probe-a` / `-b`): the overlay plane made 512 x 128 at
  (96, 96) on the placed display (the launcher's own HUD plane is not made with a probe). Part 1,
  judged (exit 3): before the title, the
  CRTC's debugfs CRC of the launcher's still picture with the overlay off, transparent (equal),
  coloured (different, the control) and off again (equal). Part 2, printed: the title's frame
  records reach the launcher through a memfd (`title_run.perf_fd`, `ARIEL_PERF_FD`); from 10 s
  after the launch four phases of 5 s (off, transparent, coloured, off again), the transparent and
  coloured ones with one overlay-only commit right after each title flip; per phase the title's
  pictures, vblanks held and frame times, and the launcher's commits (count, failures, blocking
  time). Expected from the source, to be measured: the overlay commit carries the CRTC, so a title
  flip meeting it gets `EBUSY` (`drm_atomic_helper.c` `stall_checks`) and may be held a vblank.
  A probe not finished (the title ended first, or no frames in 60 s): exit 5.
  `--probe overlay-hud-on` (2026-11-17, `overlay-hud-on-a` / `-b`): the HUD drawn in place for the
  whole title (no phase without writes) with a clock of the seconds after the launch under it, so
  the author can name the second a freeze was seen and whether the clock stopped too. The HUD
  thread runs at nice 10, pinned to the CPUs outside a PS5 title's mask 0x1FFF (13 to 15 on the
  board), and redraws on every new record or, with none, once per vblank period of the ring (the
  100 ms wait of before let B's loading hold it up to 105 ms). Printed after the title: per phase
  the gaps between draws (histogram, the longest and when) and the longest time the HUD picture
  stayed byte for byte the same; then the events by time (draw gaps >= 50 ms, the same HUD picture
  >= 1 s, a title picture on the screen >= 150 ms).
- `launcher/title.h`: the process side (split, spawn, the Home-hold state machine, the result).
  `title_run.perf_fd` (2026-11-17): a memfd the child inherits, named in `ARIEL_PERF_FD`
  (`system/libs/frame_ring.h`), else that variable unset in the child; `title_test` checks both
  and that the child's writes land in the launcher's memfd (control: no block, the check fails).
  The menu mode (`title_run.menu`, 2026-11-17, `sdk/PROPOSAL-home-menu-over-title.md` step 4):
  Home is reported and never ends the title, a press at its release (`TITLE_EV_HOME_PRESS`), a
  hold once at 1.0 s (`TITLE_EV_HOME_HOLD`); `title_close()` is Close title (the lease callback,
  `SIGTERM`, `SIGKILL` 2.0 s later). The launcher runs the menu mode whenever the HUD's thread and
  the menu's layer are up (2026-11-18), the legacy mode (Home held closes) otherwise;
  `title_test` checks the menu mode and the close, with the legacy mode as the control.
- `launcher/hold.h` (2026-11-18, `sdk/PROPOSAL-home-with-title-open.md` step 2): the system
  holding the screen with a title kept open behind Home. `hold_take()`: the hold's number in the
  status page's `hold`, then `ARIEL_SYS_DISPLAY_HELD`; the title's flip worker stands aside and
  answers in `held_ack` (`system/libs/videoout.c` `held_watch()`); only then the launcher's
  commit (its modeset); no answer in 100 ms (a design value): `HOLD_NO_ANSWER`, the launcher
  revokes the lease. `hold_back()`: the launcher's last commits (its flip landed, the overlay
  on again) with the bit still set, then the bit cleared. `hm_publish()` keeps the bit.
  `hold_test` (in `make check`) against a model of the runtime's flip worker (a thread that page
  flips while it has the screen and answers between flips): the take once, after the answer,
  never inside a flip (answered in 2.2 ms on the dev PC's container); the title flips no more
  while held; the give back's commits with the bit set, then the answer 0 and flips again; a
  second hold; a runtime that never answers: no take at 101 ms; the menu's flag kept beside the
  bit. Controls: the take with no wait (caught before the answer or inside a flip), the bit
  cleared before the give back's commits. `hold_title_answers()` (2026-11-18, after the board's
  `20261118-133735-shell-kms`): only a title whose runtime set up its block is asked; a program
  that drives the display through the SDK itself (Triangle, Cube) never answers, so the revoke
  failed its next flip and it ended with exit 9 and AR-304. The hold now closes such a title, as
  before (control `HOLD_CTL_ANY_TITLE`: a sample with no block asked). The launcher's use (`launcher.c` `title_go_home()`,
  `title_resume()`, `title_close_open()`): Home held in the menu's mode goes to Home, Cross on
  the open title brings it back, Cross on another closes it with no question and starts that
  one, its end behind Home is polled every frame. Step 2b (2026-11-18): on Home, Home pressed
  opens the Home menu over Home and Options on the open title's tile asks Close title (the rules:
  `home_menu.h`, `where` = `HM_OVER_HOME`); both hold the pad while up and are drawn by the same
  `home_menu_draw()` into the launcher's own overlay (its back buffer, riding on the launcher's
  next flip); Resume gives the screen back, Close title ends the title with no wait (its end
  polled, Home stays). The open title for the UI track: `struct state`'s `open` and
  `open_resumable` (`launcher/home.h`, not drawn yet). `--auto-home-open T` (plan cases
  `home-open-a` / `-b`, and `home-open-load`: the hold while B loads; on Home it opens and dismisses the menu, then the question). Not run on
  the board.
- `launcher/home_open.h` (2026-11-18, `sdk/PROPOSAL-home-with-title-open.md` step 2b): the
  launcher's frame on Home with the title kept open, no device: `ho_home_edge()` / `ho_home_arm()`
  (the hold that went to Home is no press there until released), `ho_step()` (every pad state of
  the frame through the menu's rules, then Home, then Options only on the open title in the
  content and while it runs; the answer: the event, `busy` while the menu or the question holds
  the pad, `HO_RESUME` / `HO_CLOSE`), `ho_mark()` (`struct state` `open`, `open_resumable`),
  `ho_play_waits()` (Cross on a closing title waits). `launcher.c` calls them. `home_open_test`
  (in `make check`): the button, one session frame by frame, two presses in one frame, the
  notice, a scripted press, the title on the screen, the mark; controls: the hold counted on
  arrival, Options on any tile, the navigation under the menu, Cross resuming a closing title.
- `launcher/home_menu.h` (2026-11-17, step 4): the Home menu's state and rules, no drawing: the
  view (closed, the rows, the question "Close <title>?"), the focus (Resume at every opening, Keep
  playing in the question), the HUD level; Home press / hold, Cross, Circle and the D-pad on their
  presses (a button held when the menu opened does nothing); `hm_publish()` writes
  `ARIEL_SYS_UI_OVERLAID` and the HUD level on the title's status page. Over Home (2026-11-18,
  `sdk/PROPOSAL-home-with-title-open.md` step 2b): `where` (`hm_where_set()`, the launcher's, when
  the screen changes hands), `hm_ask()` (Options on the open title: the question at once, `direct`),
  `HM_EV_DISMISS` (Circle, Home again or Keep playing: Home stays) beside `HM_EV_RESUME` (Resume:
  the title back), and the page overlaid for as long as the title is behind Home. The left stick
  (2026-11-18, the author found the menu answered only the D-pad): `hm_stick_dirs()` folds it into
  the D-pad bits on both of the launcher's paths (over the title and over Home), pushed beyond 64
  from rest (the launcher's own threshold) on its dominant axis, released within 32 (hysteresis:
  one press per push); over the title, a read with no new state keeps what is held (it released
  everything before, so the stick's next jitter counted as a press). `menu_test` (in
  `make check`): one scripted session through every rule, the same over Home, the stick (control:
  no hysteresis, the jitter counted again), the page, and the
  drawing's contract over a 1920 x 1080 layer in the canvas' 8-bit mode, as its callers draw it,
  for every place and view the rules reach (closed over the title or over Home draws nothing; the
  menu, the question from the rows and the direct question, over the title or over Home, cover
  the screen with their text inside the margins; no transition reported; the state left byte for
  byte); controls: Cross on Keep playing closing the title, a held Cross counted again, the page
  not told, Home's rules taken as the title's (`HM_CTL_NO_WHERE`: a dismissal resumes, the title
  behind Home not told), the closed check on an open menu, the state check on a moved focus.
- `launcher/osk.h` (2026-11-24): the on-screen keyboard's rules (users U4), no drawing, no device,
  no clock: abstract actions with a monotonic ms time, the text in UTF-16 units with the caller's
  maximum in units (`sdk/PROPOSAL-ime-dialog-channel.md`, 2A: a unit beyond Latin-1 given at open
  is kept and goes back untouched, the keys type Latin-1 only; a surrogate pair is one character
  for the cursor and Delete, Ariel's rule so Delete never leaves half a pair), the
  text and caret given at open (a name: max 16, the first letter a capital by itself,
  `osk_name_done()`'s one-letter check; a title's libSceImeDialog field: up to 2048, small first
  letter, Done ends with the text as typed). Sources: `DESIGN.md` "On-screen keyboard" and the
  prototype (`design/home.html`, "The on-screen keyboard (users U4)"); where they differ the
  prototype is followed: a title's field has no automatic capital, a strip's choice types on the release,
  only the letters with variants type on release (every other key on the press), and Space or a
  digit also ends a one-letter Shift and the accent layer. The launcher uses it for a title's fields.
  `osk_test` (in `make check`): one scripted session, the prototype's key test
  (`.impeccable/review/tests/kbtest.mjs`, local) at the rule level plus the hold's 400 ms edge,
  the strip's ends, the limit, the layers, a title's field and its UTF-16 text (0x4E2D and the
  pair 0xD83D 0xDE00 back unchanged after typing, moving and deleting elsewhere; the cursor over
  the pair and Delete after it take 2 units (a caret inside it, given at open or left by a Delete that joined two halves, goes after it); a lone surrogate is one; units count against the
  maximum and the cut); controls: Shift not locking, the pending press kept after Close, a wide
  key losing its column, the accent layer kept, the limit not enforced, the units narrowed to `?`
  at open (option 2B), a pair moved and deleted one unit at a time.
- `launcher/osk_draw.h` (2026-11-24, K2; the PS5's grid and the panel 2026-12-22, K5): **the UI
  track's file**: the keyboard's drawing on the CPU canvas from `osk.h`'s state (read only) and the
  caller's view, in three forms: a name (the full-width panel, the wordmark and the help line), a
  title's text field (libSceImeDialog: a compact panel with the text on it) and a title's panel of
  keys (libSceIme: 793 x 408, the title draws the text). Over a title nothing is drawn outside the
  panel. Each key shows its button by the PlayStation's labels on every pad (`prompt.h`'s shapes at
  18 px; L1 R1 L2 R2 R3 in the HUD font's 18/600 style; since 2026-12-22). Returns the ns
  until the caret's next blink. A neutral disc stands for the avatar (no users in C yet); a text
  wider than the line scrolls to keep the caret on it (Ariel's rule). The text is walked by
  character (a surrogate pair one step); a character beyond Latin-1 is drawn and measured as `?`.
  Not drawn: the strip's shadow, Label SemiBold for Done (not in the atlas), the 260 ms fade.
  `osk_draw_test` (in `make check`): 15 states reached through the rules (closed draws nothing;
  nothing outside a title's panel, a name's margins as the empty name's; the state untouched; the
  focused key's fill; the blink and reduced motion; the buttons on their eight keys and clear of
  the labels; every letter's strip inside the panel and opaque; 2048 characters; 2560 wide; a
  UTF-16 text as the Latin-1 text with one `?` for each), with a control for each check but the
  strips' and the long text's own. `--png DIR`: previews.
- `launcher/msg_draw.h` (2026-11-25, D6 step 2): **the UI track's file**: a title's message and
  error dialogs (dialog page kinds 3 and 4) drawn from `dialog_host.h`'s state (DESIGN.md "Message
  dialog"; home.html `.mdlg`): the veil (deep 72 %), "<title> · message" / "· error" at (96, 56),
  the text in Body from x 124 (pre-wrap, cut at 14 lines / 560 px), the buttons as 740 px Settings
  rows with the focus ring, mode 2's bar (6 px track, the rate at its right), the error code 16 px
  under the text, the Back / OK hints (Back named OK with OK alone and on the error dialog, 10A).
  Not drawn: the Menu and Move hints (no glyphs yet), the fill's 240 ms ease. Wired since D6
  step 3 (2026-11-29): drawn by the HUD thread (`hud_live.h` `hud_live_msg_set`). `msg_draw_test` (in `make check`): 46 checks; controls: '
' ignored, no cut, a long
  word not broken, D1's old Back rule, the fill ignoring the rate, a type 9 label drawn whole (not
  cut), a label decoded byte by byte, a system message's words cut (`MSGD_CTL_SYS_SHORT`) and its
  rows and labels by the request's button type (`MSGD_CTL_SYS_BY_TYPE`), each at 1920 and 2560. Since
  2026-12-22 (AR-203) mode 3 type 6: one OK row, Ariel's words (`msgd_sys_text`). `--png DIR [PREFIX]`: previews at 1920 and 2560 x 1080 (approved by the
  author, 2026-11-25), and since D6 step 5 (2026-12-01) `msg-type9` and `msg-type9-long`: message
  type 9 with the title's labels (amendment 3), a label wider than its row (684 px) cut with "...",
  its hint to the same width; `msg-system-6` and `msg-system-6-2560` (PREFIX `msg-system`).
- `launcher/save_draw.h` (2026-11-29, D6 step 4b): **the UI track's file**: a title's save data
  dialog (dialog page kind 5) drawn from `dialog_host.h`'s state, built on `msg_draw.h` (DESIGN.md
  "Save data list", "Save progress"; home.html `.md-rows.list`, `.md-pv`, `mdLayout`): the veil and
  "<title> · saved data"; the heading in the text's place ("Choose saved data.", "There is no saved
  data.", "Saving. Do not turn off the console."); mode 1's rows (740 px Settings rows, each save's
  title with its date, "14 Nov 2026 · 21:40" in local time, at the right) inside a 560 px box
  scrolled so the focus stays in view (`save_draw_scroll`, scrollIntoView "nearest"; the scroll kept
  by the caller in the view, with a 10 px scroll-margin), the box with 10 px of padding round the
  rows so the focus ring shows whole (the author, 2026-11-29; home.html's `.md-rows.list` changed to
  match, it had `padding: 4px 0`); the empty list's one OK row; mode 5's bar; the preview panel (1288, 176) with the
  focused save's (mode 5: the first named) title, sub-title, detail and date, its directory name at
  the foot; the hints Cancel / Choose (empty list Cancel / OK, mode 5 none). Wired since D6 step
  4c (2026-11-29): drawn by the HUD thread (`hud_live.h`). `launcher/save_list.h`: the saves' details (`struct sd_param`) read from
  `<root>/user/home/<user %08x>/savedata_prospero/<title id>/<name>/sce_sys/param.txt` through
  `../system/libs/savedata_param.h` (`sd_save_dir`, `sd_meta_read`, `sd_save_has`): a save is whole
  only when its file holds all five parameters, else its record is zero; mtime 0: the save folder's
  (since the clean-room savedata of 2026-12-22; before it the record was `<name>.param` beside the
  folder, 1328 bytes), the 7A split. `save_draw_test` (in `make check`; 37 checks and 16 controls
  since 2026-12-22, 28 checks at first)
  (the heading, the rows' count, place and focus colour, the panel the focused save's pixel for
  pixel, the scroll to the 12th of 20 and back, the empty list, mode 5's bar at 0 / 40 / 100 % and
  its panel, the hints, the host untouched, 2560 x 1080 centred, the date, save_list on a tree
  under /tmp, the ring whole); controls: the empty name drawn as a row, the panel showing the first
  save, the old 4 px box clipping the ring, no scroll, a metadata file with a parameter missing taken, no fallback to
  the folder's mtime. `--png DIR`: previews at 1920 and 2560 x 1080 (approved by the author,
  2026-11-29, with the ring's padding).
  Amendments 4 and 5 (2026-12-09, `sdk/PROPOSAL-ime-dialog-channel-amendment4.md`, `-amendment5.md`):
  the page's kind 5 fields (`sys_type`, `disp_type`, `sys_value`, `new_item`, `focus_pos`,
  `item_style`, `focus_name`; 27096 bytes; `ariel_dialog_request_save_fields`, every other request
  clears them); `dialog_host.h` takes modes 1, 3 and 5 with their rules (the new item row first,
  rows only for names whose parameters are whole through the caller's `dlg_host_save_has`, the focus
  by `focus_pos` 0 or 6, mode 3's OK or Yes / No answered 1 or 2 with `ans_dir` empty, Back nothing;
  `disp_type` 0 refused on every mode since the library's step of amendment 5, which ended the
  interim that took it on modes 1 and 5; `ariel_dialog_request_save`, the helper without fields, is
  gone); `save_draw.h` draws the words by display type,
  the new item row, the rows' lines by item style with the date and the folder's size, mode 3's
  message and buttons; `save_list.h` measures each save folder (regular files, links not
  followed, at most 8 levels and 4096 entries; since 2026-12-22 its `sce_sys/param.txt` not
  counted, its `sce_sys/icon0.png` counted) and gives the record test (`save_list_has`).
  2026-12-22, the new savedata format: `save_draw_test` 13 and 20 write `sce_sys/param.txt` with
  `sd_meta_format` and judge no file, another first line, a parameter missing and SD_META_MAX + 1
  bytes (each with its pair read whole), names with `\`, a title id starting `.`; controls
  `SAVEL_CTL_ANY_META` (13, 20) and `SAVEL_CTL_META_SIZE` (20) replace `SAVEL_CTL_ANY_SIZE`.
  `dialog_test` case 21 (10 controls in `h->ctl2`, one of the test's own), `save_draw_test` checks
  15 to 20 (5 more controls). `--png DIR` writes `a4-*` and `a5-*` previews of title F's requests.
- `launcher/dialog_host.h` (2026-11-24): **the UI track's file**: the launcher's rules
  for a title's dialogs on the dialog page (`../system/libs/dialog_page.h`, the memfd in
  `ARIEL_DIALOG_FD`; `sdk/PROPOSAL-ime-dialog-channel.md`, 1A, 2A, 3A). Polled every 10 ms: a new
  whole request (`req_seq` even and new, the copy checked against a second read of it, a sequence
  count after Linux's seqcount, Ariel's rule) opens the keyboard (`osk.h`) with the title's text,
  the caret at its end and its max; one aborted already never opens; one the launcher cannot show
  (unknown kind, max out of 1..2048, `text_len` > max) is answered `ARIEL_DLG_END_REFUSED` (Ariel's
  own value); a new request replaces the one up with no answer; a matching `abort_seq` or the
  title's end closes it with no answer; Done answers OK with the text as typed, Close CANCELED, the
  answer whole before `ans_seq`. Used by the launcher since K3 1c1 (2026-11-24): a page per title,
  `title_loop` polls it each turn; the HUD thread draws it (part c2, above).
  Kind 2, the IME panel (libSceIme; the proposal's Amendment 1, 5A; 2026-11-25): the same keyboard
  with the request's text, max and enter label, the caret at the end, nothing written at open (the
  library's session holds the same text and caret); each poll the runtime's set block, if whole,
  new and of the panel up (`set_req`), is put in the field (breaks dropped and cut to max as at
  open, the caret clamped and moved out of a pair; another request's is dropped, a torn one looked
  at again next poll); after each turn `dlg_host_live` writes the field whole to the live block
  (`edit_req` = the panel's `req_seq`) when its text or caret changed, a set that changed it
  included; Done, Close and `abort_seq` as for a text field.
  Kind 5, the save data dialog (libSceSaveDataDialog; the proposal's Amendment 2, 6A, 7A;
  2026-11-29, D6 step 4, rules only; `DLG_SHOWS_ALL` means kinds 1 to 4, the launcher shows kind 5
  with `DLG_SHOWS_SAVE` since D6 step 4c): the page grows to 26776 bytes (the save block, `save_count` and 256 names of
  32 bytes, and `ans_dir`); 27032 since D6 step 5 (2026-11-30, amendment 3, 11A: `btn_label[2][128]`, message
  type 9's two labels, written by `ariel_dialog_request_msg_labels` and cleared by every other request).
  Type 9: two buttons with the title's labels, the first focused, Back answers the second (12A); an empty
  label or one with no NUL in its 128 bytes refused; types 5 to 8 and 10 still refused. Mode 1, the list: the rows are the non-empty names in the order given,
  the focus on the first, Prev / Next stopping at the ends (`dlg_host_save_act`); Choose answers OK
  with `ans_dir` the focused name and `ans_button` 1, Back CANCELED; no rows: one OK row, Choose
  answers OK with `ans_dir` empty and `ans_button` 1, Back CANCELED (since D6 step 4b, 2026-11-29: a
  save list's Back is always a cancel, home.html `mdBack` / `sdEnd`). Mode 5, the bar: no buttons, the bar block's rate as for
  kind 3 mode 2, closed only by `abort_seq`. Refused: a mode other than 1 and 5, more than 256
  names (not cut), a name with no NUL in its 32 bytes. A save's details for the drawing come from
  `../system/libs/savedata_param.h` (`struct sd_param`, shared with `savedata.c`).
  `dialog_test` (in `make check`, 204 checks): the test plays the runtime with `dialog_page.h`'s helpers on one
  mapping of a memfd and the launcher on a second (one thread, the interleavings stepped in through
  `ARIEL_DIALOG_HOOK`): the page's map and ready, open (UTF-16 text with 0x4E2D), Done, Close, an
  abort while up and before the first poll, a replacing request, a poll from inside
  `ariel_dialog_request` (the count odd, nothing opened) and a request written during the launcher's
  copy, the four refusals, the title's end, an empty field without the automatic capital (q typed
  small), and after every store of an answer the runtime seeing either nothing or the whole answer;
  the panel (case 14: open writing nothing, a typed letter and a caret move in the live block with
  `edit_req`, a set applied, written back and taken once, a set's break, cut, caret clamp and pair,
  an older request's set ignored, a set being written not taken then taken, Done, a set made before
  the first poll, Close, `abort_seq`, a text field touching no block); the message, bar and error
  dialogs (cases 15 to 18); the save data dialog (case 19: rows skipping empty names, the focus's
  ends, Choose's `ans_dir` before `ans_seq`, Back, the empty list, 256 names open and 257 refused, a
  name with no NUL and modes 0 and 2 refused, a request being written, mode 5's bar and abort, kind 5
  refused by `DLG_SHOWS_ALL`); message type 9 (case 20: the labels on the page and in the host, UTF-8
  kept, Back 2, Choose 1 and 2, a later type 9's own labels, a request being written, the labels
  cleared by a type 3, a text and a save request, an empty label and one with no NUL refused, types
  5 to 8 and 10 refused);
  controls: `req_seq` not read again after the copy, an odd `req_seq` taken as a request,
  `abort_seq` ignored while up, `ans_seq` written before the answer's text, the automatic capital
  on, kind 2 refused, no live block, `edit_req` 0, a caret-only change not written, the set block
  never read, `set_req` not matched, a set taken as given, the set block read without its count, a
  set's change not written back, a set taken again each poll, a text field using the blocks, the
  seven of kinds 3 and 4, kind 5's (empty names kept as rows, 257 names cut, a name without NUL
  accepted, `ans_dir` written after `ans_seq`, any save mode opened), type 9's (a bad label accepted,
  a later request's labels not taken, Back on type 9 doing nothing), and the test's own:
  `ariel_dialog_request` without its odd count, a type 3 request leaving type 9's labels on the page.
- `launcher/osk_pad.h` (2026-11-24): **the UI track's file**: the pad onto the keyboard's actions
  while a title's dialog is up (DESIGN.md "On-screen keyboard", "Buttons by position"): Cross types
  (press and release, for the 400 ms hold), Square deletes, Triangle a space, Circle closes, L1 / R1
  the cursor, R2 Done, L2 a capital, R3 the accents, the D-pad and the left stick (`hm_stick_dirs`)
  the focus. A held direction steps on its press, 400 ms later, then every 120 ms until released
  (DESIGN.md "On-screen keyboard", Focus, the author 2026-11-24; the same values as Home's
  `REPEAT_*`, asserted in `launcher.c`); `title_loop` calls the map every 10 ms turn with the state
  last read, so it repeats with no new record. Ariel's rules (no source): the action buttons on
  their edge; each direction its own hold; a button already down when the keyboard takes the pad
  does nothing (a direction does not repeat either); in one state the Cross release first, Done
  and Close last. The overlaid bit is the union of the menu and the dialog (`home_menu.h`,
  `hm_system_flags`). `osk_pad_test` (in `make check`, 55 checks, 10 controls each seen failing).
- `launcher/osk_move.h` (2026-12-22, `sdk/PROPOSAL-osk-move.md` step 1): **the UI track's file**: the
  right stick moves a title's keyboard (DESIGN.md "On-screen keyboard", "Moving it"): the stick into
  a place (px from the form's default, `osk_draw.h` `osk_view.dx` / `dy`), the edges, R3 held back
  while the stick is tilted, the place kept until the title closes. `title_loop` gives it every pad
  state, `dialog_turn` one turn each loop; `hud_live_osk_move` hands a new whole-px place to the HUD
  thread (the same place: no drawing). Ariel's own: the still zone is the larger of the pad's dead zone and
  34 of 127 (`OSKM_DEAD`: XInput.h's `XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE`, 8689 of 32767), since the board's
  pad reports 0; full tilt is 127 from rest; one turn moves for 50 ms at most. `osk_move_test` (in
  `make check`, 36 checks, 13 controls each seen failing).
  - **A move draws nothing** (`hud_live.h` `hud_live_osk_slide`): when the place is all that changed, the
    panel's pixels are copied within the layer, what is left of the old place is cleared, and only the
    rectangle around both places (`osk_draw.h` `oskd_rect`: the plate, nothing is drawn outside it) goes
    to the shown buffer. No buffer of its own. The panel is laid out at its default place and moved by whole
    screen px (`canvas.h` `ox`, `oy`), so a scaled grid rounds its keys the same at every place. A key
    press or the caret's blink (every 530 ms) during a move is still a whole drawing.
  - `osk_draw_test` 11 (the moved panel is the default translated, 720 to 2160 lines, 3 controls);
    `hud_test` (places in a chain, each bit for bit a whole drawing there at 720, 1080, 1440 and 2160 lines,
    nothing written outside the rectangle, no drawing counted, a press and a blink in a move; 10 controls).
  - One step at 1920 x 1080 on the dev PC (container, the launcher's flags, system memory, 60 steps of
    (12, 5) px a run, 8 runs, the PC's load varying): a whole drawing, as before, median 24 to 55 ms (22 to 110);
    copied, median 0.4 to 1.2 ms (0.3 to 5.6). An indication only: **the board is not measured**, nor has the author tried it there.
- `launcher/msg_pad.h` (2026-11-29, D6 step 3): **the UI track's file**: the pad onto a title's
  message and error dialogs' buttons (`dialog_host.h` `dlg_host_msg_act`), built on `osk_pad.h`'s
  map, so the edges, the held-button rule and the 400 / 120 ms direction repeat are the same: Up /
  Down (D-pad or the left stick) the focus (the buttons are Settings rows stacked vertically,
  DESIGN.md "Message dialog"), Cross's press chooses, Circle the type's cancel button; everything
  else nothing. `title_loop` keeps one map for the keyboard and one for the message, both fed every
  state, the owner's alone acting. `msg_pad_test` (in `make check`, 20 checks: the map, the edges,
  a button held at the take, the repeat, four dialogs answered through the host; 3 controls each
  seen failing: Cross's release a second choose, left / right as prev / next, Circle ignored).
- `launcher/canvas.h` (2026-11-17): the CPU drawing into the overlay's premultiplied ARGB8888
  buffer (blend, fill, rounded panel, the launcher's font atlas, store), any size; the HUD's
  drawing now uses it (its `hud_test --png` previews byte for byte the same as before).
- `launcher/home_menu_draw.h` (2026-11-17): **the UI track's file**: the drawing's contract (a
  full-screen canvas at the mode's size, since 2026-11-18 in the 8-bit mode over the layer in
  system memory, the menu's state read only, the theme, the ns until a running transition needs
  another draw) and a stand-in (the veil and plain rows) to replace.
- `launcher/launcher.c`: the lease, `run_title()`, and `--auto NAME [--auto-count N]
  [--auto-signal SEGV@T|STOP@T] [--auto-home T] [--control no-modeset]` for the plans.
- `titles-test.conf`: `Cube5` (5 s) and `Cube30` (30 s) for `tests/plans/shell-kms.tests`.
- `make` here also builds `phase3` (the titles, against the same SDK).

### Step 1, CPU (`make -C shell check`)

`title_test`: 0 failures. Stand-in children and a scripted clock: `/bin/true` exit 0,
`/bin/false` exit 1, a missing program exit 127, `SIGSEGV` signal 11; Home held ends a title and
its grandchild (the group); the end callback (the lease revoke) runs once, before `SIGTERM`, the
title still alive; running at 0.999999999 s, ending at 1.0 s; short presses (0.5 s, then 0.9 s)
do nothing; a title ignoring `SIGTERM` alive until 3.0 s, then `SIGKILL`, signal 9. Controls,
each seen failing its check: the hold at 0.9 s, the `SIGKILL` step removed, the reap removed.
`ARIEL_DISPLAY_FD`: the parse (unset, empty, not decimal, below 3, a closed fd, too long, an open
fd); an invalid value and the fd of `/dev/null` fail on the variable with `/dev/dri` not tried
(stderr captured), the variable unset once taken, a refused fd closed; the control: without the
variable the same capture shows the `/dev/dri` path.

### Step 2, the board (`tests/plans/shell-kms.tests`, `title-*`, kms, run by the author)

`20261105-215244-phase7-kms` (commit of 2026-11-05, run by the author): **4/4, visual answer yes**,
no kernel message but the known "DTM TA" line at modesets. Details in `docs/BOARD-FACTS/input-and-display.md`,
"Display handover by a DRM lease".

- `title-exit`: `cube_kms` twice on the lease (`[dev] fd 6 from ARIEL_DISPLAY_FD`): each run
  301 flips in 5.02 s (60.0 per second), frame 0 and the last frame right in every judged pixel,
  the spot check right on all 301 frames, exit 0. The launcher back 9.6 and 6.1 ms after each
  end, scanout check right; its own last frame right in every pixel, 352 frames sampled.
- `title-crash`: `SIGSEGV` at 3.0 s, signal 11 at 3.24 s; the launcher back in 39.1 ms.
- `title-hang`: `SIGSTOP` at 3.0 s, Home held from 3.0 s: the lease revoked (0) and `SIGTERM`
  at 4.01 s, `SIGKILL` 2.0 s later, signal 9 at 6.10 s; the launcher back in 39.1 ms.
- `title-no-modeset` (the control): after the crash the CRTC shows fb 0, `mode_valid` 0: the
  check sees the launcher's buffer missing.
- The revoke after a title's end prints "already ended" (`ENOENT`): the lease ends with the
  lessee's file, as the kernel source says.
- The launcher's flip rate printed in this run (20.2, 31.8, 22.9 per second) counted the
  titles' time as the menu's; fixed after the run (`[flip] ... of menu time`), not a measurement
  of the launcher.

### Step 3, with the pad (`title-pad`, kms, run by the author)

`20261105-215940-phase7-kms` (commit of 2026-11-05): **1/1, visual answer yes**. Down to Cube, the
bottom button: `cube_kms` on the lease; Home held: the lease revoked at 4.59 s, and `cube_kms`'s
next flip failed with `ENOENT`, so it ended itself (its exit 9) before the `SIGTERM`; the
launcher back in 38.6 ms. Up to Triangle: `tri_kms` ran its 30 s on the lease (1801 flips at
60.0 per second, every check right, exit 0), the launcher back in 8.2 ms. The menu did not move
after either return. The launcher: 2383 frames right before their flip, 59.5 flips per second
over its 40.03 s of menu time. One Home press counted in the menu: the Home still held when the
launcher came back (Home has no menu action).

A title cannot tell the system's revoke from a display failure: the SDK reports the failed flip
as an error. Recorded as a deviation (`docs/PS5-ALIGNMENT.md`) and a follow-up in `TODO/part1-phase7-shell.md`.

**The proposal is done.**

### Why a title ended (`sdk/PROPOSAL-title-end-notice.md`, decided 2026-11-13)

The launcher gives the title a pipe in `ARIEL_END_FD` beside the lease; at an abnormal end
`ariel-run` writes one end record with Ariel's error code (`docs/ERROR-CODES.md`,
`sdk/include/ariel/title_end.h`). `title_end_of()` (`launcher/title.h`) reads it, or makes AR-303
from a signal and AR-304 from a nonzero exit with no record; Home held wins (no code). The
launcher logs `[title] <name>: AR-201 libSceNet sceNetSocket (...)` and comes back with a notice
over Home in the design of `DESIGN.md`, "Why a title ended" (2026-11-19; `launcher/home.h`
`note_layout()` places it, `notice_scene()` draws it): the veil over the ended title's backdrop,
Home's own words not drawn under it; "<title> · stopped" at the top; the summary and the subject,
"Error code AR-xxx", then two Settings rows, **Close** (focused) and **Details**, up / down between
them. Details shows the log's line under the rows (wrapped as the prototype wraps, at most 10
lines) and becomes "Hide details"; Close or Back dismisses. A new launch drops the notice. Later: a
third action to send the error log to Ariel's server.

CPU (`make -C shell check`): `title_test`'s "the end record" block, 8 checks (AR-201 from a
record, AR-304 and AR-303 from the status, Home winning over a record, a non-record line
ignored; control: the record not read loses the code). The frame checks judge the notice as any
state (the reference is built from the same scene). `ui_layout_test` section 31 judges it against
Edge (`design/measure/te-1920.txt`, `measure.ps1 -Script te.mjs`: Close focused, Details shown, a long
summary, subject and log): every text's line and box, the rows' boxes exactly, the hints; the scene
draws each text there with the veil first and none of Home's words. Controls: every Edge box 8 px
down (notice-moved), the log not cut at 10 lines (notice-uncut). `ariel_launcher --dump F.ppm --dump-notice
close|save|details|saving|saved|failed|nodrive|busy` writes the reference with a sample AR-201 (`save` and
`saving`: Save report focused, "Saving the report" with the dot at full opacity; the others the save's other
states, each from a `struct report_run` through `report_status_text` and `note_at_of`). Since step 4b of `sdk/PROPOSAL-error-reports.md` the notice has three rows, Close, Save report
and Details, and the Save's status line (the error report, below); section 31 judges Edge's two rows as the
launcher's rows 0 and 2 (Details and the log one row step lower) and the status line by the layout's own rule
(control notice-no-status). The save's look (DESIGN/overlays.md "Why a title ended", the author,
2026-12-19): `note_at_of` (home.h) gives the phase with `report_status_text`'s own branches, checked over
126 run states (control notice-busy-as-none); per phase the row's label ("Report saved" once saved), the
hints (Enter's gone on the saved row), the line's colour (the result in ink, the rest dim) and the dot
(only while saving, at x 106, centred on the line, its alpha the pulse's); controls notice-dot-always,
notice-result-dim, notice-row-kept, notice-hint-kept. Board: `launcher-games` with a title
that stops (H at `sceNetSocket`), not run yet.

## Audio out (`sdk/PROPOSAL-audio.md`, approved 2026-11-06)

The PS5's audio out port (`sceAudioOut*`, level 3) on the kernel's ALSA PCM, with no
`alsa-lib` and no sound server: `sdk/include/ariel/audio.h`, `sdk/src/audio.c`. A port is
opened with a block length, 48000 Hz and a format (the PS5's numbers 0..7; S16 / float, mono /
stereo taken), and `ariel_audio_out_output()` hands one block and returns when the device took
it: with the device buffer full, a blocking `WRITEI_FRAMES` returns at the device's clock, so
the call is the title's audio clock. The device runs S16_LE, 2 channels, 48000 Hz, period =
the port's length, `ARIEL_AUDIO_PERIODS` periods (default 4), every value pinned in
`HW_PARAMS` and checked in the reply. The device is the system's choice (`ARIEL_AUDIO_DEVICE`,
`0,3` on the board, the monitor on DP-1).

One fact from the kernel fixed the open sequence: the substream keeps the `O_NONBLOCK` it was
opened with (`pcm_native.c` sets `substream->f_flags` at open, `pcm_lib.c` reads it on each
write), so an `fcntl` alone does not make the writes block. The library opens with
`O_NONBLOCK` (a busy node is `ARIEL_AUDIO_OUT_ERROR_BUSY`, not a wait), clears it, and then
`PREPARE` copies the file's flags into the substream (`snd_pcm_prepare()` ->
`snd_pcm_pre_prepare()`).

### Step 1, CPU (`make -C shell check`)

`audio_test`: the port against a fake PCM device that records every call and follows the
kernel's rules (the substream's flag refreshed at `PREPARE`, `XRUN` refusing writes with
`-EPIPE` until `PREPARE`, the start at `start_threshold`). Checked with values written by hand:
the refused opens (type, index, length, rate, the 8-channel formats, before init) touch no
device; the `HW_PARAMS` request (access mask bit 3, format bit 2, channels 2, rate 48000,
period 256, periods 4, the buffer size left to the kernel); `SW_PARAMS` (start and stop at the
buffer size, wake at one block); the order HW_PARAMS, SW_PARAMS, clear `O_NONBLOCK`, PREPARE;
the conversions (unity exact, 16384 halving with half up, per-channel volume, mono to both,
float clamped and scaled by 32767); six blocks with an underrun and a partial write giving every
frame in order, one `PREPARE` right after the underrun and the counter at 1; busy, the second
port, device names, `ARIEL_AUDIO_PERIODS`; the port state's PS5 offsets. **0 failures, 6/6
controls seen** (L/R swapped, float not clamped, a period size left open, an underrun without
`PREPARE`, the library flow with `O_NONBLOCK` never cleared, the device replying with another
rate). Five defects planted in a copy of `audio.c` (no `PREPARE` after `-EPIPE`, L/R swapped,
truncating rounding, start threshold 1, no clamp) were each caught.

### Step 2, the board (`tests/plans/shell-audio.tests`, gfx-ok, the author listens)

`tone` plays through the port and measures the device's rate (`hw_ptr` in
`/proc/asound/card0/pcm3p/sub0/status` over the window, judged within 0.1 % when no underrun
happened; derivation in `tone.c`), the time between `output` returns, and the underruns. Each
case runs under `with_audio_device.sh`, which takes the node from PipeWire with `pw-reserve -n
Audio0 -r` and gives it back after.

- `20261106-070930-phase7-audio` (`audio-mute` alone, remote, `-NoVisual`, volume 0: nothing
  audible): **rate 47999.91 Hz over 9.96 s (-0.0002 %)**, output interval mean 5.330 ms
  (expected 5.333), largest 10.624 ms, **0 underruns** at 4 periods, 480000 frames. The SDK's
  path works on the real device; the heard cases are for the author's run.
- `20261106-072208-phase7-audio` (the author's run, listening at the monitor; commit of 2026-11-06):
  **5/5, yes to all four questions.**

  | Case | Rate (Hz) | Window | Output interval mean / largest | Underruns |
  |---|---|---|---|---|
  | `audio-lr`, 4 periods, S16 stereo: left, right, then 60 s both | 47999.89 (-0.0002 %) | 59.97 s | 5.333 / 9.697 ms | 0 |
  | `audio-n2`, 2 periods (10.7 ms buffer) | 47999.77 (-0.0005 %) | 59.97 s | 5.333 / 8.628 ms | 0 |
  | `audio-float`, float mono, 660 Hz | 47999.85 (-0.0003 %) | 9.96 s | 5.330 / 9.603 ms | 0 |
  | `audio-stall`, 100 ms stall at 10 s (control) | 23859.66, not judged | 20.05 s | 5.331 / 9.660 ms | 1 (expected >= 1) |
  | `audio-mute`, volume 0 (control) | 47999.97 (-0.0001 %) | 9.97 s | 5.332 / 9.524 ms | 0 |

  Read: the device's clock is 48 kHz within a few ppm against `CLOCK_MONOTONIC` (the 60 s
  windows' reading error is 0.018 % by `tone.c`'s rule, so the ppm figure is below what the
  test can judge; it is printed, not claimed). The blocking `output` is the clock: its mean
  interval is the block time. 2 periods had no underrun in 60 s, the largest gap between
  returns (8.6 ms) staying under its 10.7 ms buffer, **on an idle Bazzite session**: it does
  not show that 2 periods are safe under load (a game frame, the launcher drawing), so the
  default stays 4. The stall's -50 % is the PREPARE setting `hw_ptr` back to 0 on the stopped
  stream (`pcm_lib.c` `snd_pcm_lib_ioctl_reset()`): the window counted only the frames after
  the underrun, which is why the rate is not judged then. The kernel lines in four of the five
  cases (`Unsupported clock type` x16, `HDR SB`, `DTM TA is not initialized`) are a DP link
  (re)enable; the same lines are in runs since Phase 0 without any sound, so they are not from
  the audio path (probably the shared monitor's input switched between cases; not checked).

### Step 3, the launcher's sound (`tests/plans/shell-kms.tests`, `audio-*` / `launcher-audio*`, kms, run by the author)

`launcher/sound.h`: the launcher's audio out port, fed by its own thread as a PS5 title feeds
`sceAudioOutOutput` from an audio thread. The thread writes silence block after block and a
beep (880 Hz, 80 ms, 5 ms raised-cosine ramps, 0.2 of full scale) when the render loop asks for
one on a menu move, so the flips and the audio never wait on each other. Before a title starts
the thread ends and the port closes (`DRAIN`), and after the return it opens again (decision
3A). `titles.conf`'s `audio = 0,3` names the device; the launcher exports it as
`ARIEL_AUDIO_DEVICE`, which the titles inherit through `execv` (5A). Without a device the
launcher runs silent and says why; `--audio required` makes that exit 6, with any underrun or a
beep asked and not begun; `--audio mute` is the ear's control. On the CPU `audio_test` checks
the beep (first sample 0, last within 2 of 0, peak 6400-6554, 3840 frames; control: the beep
without ramps), **0 failures, 7/7 controls**.

`20261106-080348-phase7-kms` (commit of 2026-11-06, the author with the pad, switching the one
monitor by hand): **3/3, yes to both questions.**

- `audio-holder` (a record): with the graphical session stopped, PipeWire, pipewire-pulse and
  WirePlumber still run and nothing holds `hw:0,3`.
- `launcher-audio`, `--audio required`: a beep on every move, Cube and Triangle each started and
  left with Home, the beeps back after each return. **3 opens (0 failed), 1929728 frames, 0
  underruns; 30 beeps asked while open, 30 begun, 30 played to the end.** The DP audio plays
  after the launcher's own modeset. Pixels as before: frame 0 and the last frame right in every
  pixel, every sample right on 2255 frames; back 39.2 and 38.9 ms after the titles.
- `launcher-audio-mute`: the same port at volume 0, 29 beeps begun and played, nothing heard.

Flips: 56.3 and 55.1 per second, lower than the earlier runs (58.2, 59.5). Counting the frames
lost after the first ~10 against the references built (one per state change, on the CPU):
about 2.9 per rebuild without audio (`20261105-212128-phase7-kms`), 2.8 with the muted audio
thread, 4.2 with sound and two title returns. The loss follows the reference rebuilds, not the
audio thread; not measured directly (the `TODO/part1-phase7-shell.md` item on the frame stages).

**The proposal is done, and with it the MVP slice of Phase 7** (`docs/ROADMAP.md`, section 2a).

## The library: the titles of a folder with their covers (`sdk/PROPOSAL-game-library.md`, approved 2026-11-09)

`ariel_launcher` lists every sub-folder of its games folder holding `eboot.bin` and
`sce_sys/param.json` as a title (sorted by name), before the lines of `titles.conf`. **The games
folder is `<root>/user/app/` with no argument** (since 2026-11-17; `sdk/PROPOSAL-storage-layout.md`,
option 3A: the console's place for installed titles, one folder per title named by its `titleId`,
each its `app0` root). `<root>` follows the runtime's rule (`system/libs/root_rule.h`, shared with
`kernel_file.c`): `$ARIEL_ROOT` when absolute, else `~/ariel-lab/root`, the home being SUDO_UID's
under sudo, so a dump copied to `~/ariel-lab/root/user/app/<folder>/` is listed as it is.
A missing default folder lists nothing; a default folder with titles but no `game =` line in
`titles.conf` lists nothing and says so (the ArielOS image's case until `ariel-run` is on it).
`--games DIR` takes another folder (tests; there a missing `game =` line is an error);
`--no-games` shows the `titles.conf` lines only (the demo and the title-launch plans). Checked by
`shell/library_default_test.sh` (`make -C shell check`: 11 cases on synthetic roots; the launcher
of before, with no default, fails 7 of them). Before 2026-11-10 the folder was
`~/ariel-lab/games/`, whose names are now links to the new folders, as are the plans'
`~/ariel-lab/private/gameX/title`.

**Apps a homebrew store installs** (since 2026-11-17, `sdk/PROPOSAL-homebrew-install.md` 2A;
`launcher/register.h`): with the default library, the launcher plays the role ShadowMountPlus plays
on a jailbroken console. It reads ShadowMountPlus's `/data/shadowmount/config.ini` (`scanpath`,
`scan_depth`, `recursive_scan`, `scan_interval_seconds`, `stability_wait_seconds`) and
`manual.lst`, else its default roots: ShadowMountPlus's 29, in its order (`include/sm_paths.h:25-45`:
`/data/homebrew`, `/data/etaHEN/games`, the M.2 drive's `/mnt/ext1/homebrew` and
`/mnt/ext1/etaHEN/games`, the USB drives' `/mnt/usb0..7/homebrew`, `/mnt/usb0..7/etaHEN/games`, then
`/mnt/usb0..7` and `/mnt/ext1` themselves, titles directly inside; the USB roots since 2026-11-19,
`sdk/PROPOSAL-usb-sftp.md` 3A; `/mnt/ext1` since 2026-11-25, `sdk/PROPOSAL-nvme-games.md` step 4 and Amendment 2,
where ArielOS shows the `ariel` folder of Bazzite's btrfs volume read only). `/mnt/ext0` is left
out (the PS5's USB extended storage; the image's USB drives are `/mnt/usb<N>`), and a path
outside `/data`, `/mnt/usb0..7` and `/mnt/ext1` (`/mnt/ext0`, `/mnt/ext1x`) is skipped, said. Registering writes only the link: a drive and
`/mnt/ext1` are never written. An app
folder (`sce_sys/param.json` with a title id, `eboot.bin`) whose `sce_sys` has been quiet for 10 s
is registered as a link `<root>/user/app/<titleId>` -> the folder; a dump at that name is never
replaced. Before each scan, ShadowMountPlus's lost-source rule drops a registration whose folder
is gone or has lost its `eboot.bin` (a drive pulled), so a drive plugged in again as another
`/mnt/usb<N>` registers its titles there; a dump or a link pointing elsewhere is never touched. When the scan
runs is ShadowMountPlus's scheduler (since 2026-11-18, the proposal's amendment, A1 A2 A3): at
start; each root and its folders to the scan depth watched with inotify (its kqueue vnode filter
there), a change making its root ready 10 s after the latest change (the folder's own removal or
move at once), a ready root scanned alone and, with a folder still changing, again 10 s later;
these root scans go on while a title runs (the link only, the store still open); the full resync
every 15 s, suspended while a title runs (on the screen or behind Home) and run at once when it
ends. Each registration is the "installed" event (`[register] installed: <id>`, `struct state`
`installed` / `installed_ns`, for the UI track's notification; not drawn). The library is read
again after each scan while the launcher shows its screen, and on every return from a title, when its
folder changed (`lib_signature`), the image atlas rewritten into the texture, which is made once
at its largest (`LIB_MAX_TITLES` covers), the selection kept on its title. Not under `--auto` (a
plan's index must not move), never for `--games` or `--no-games`. A store's uninstall calls
`sceAppInstUtilAppUnInstall`, which removes the link (`research/libSceAppInstUtil-spec.md`).
Checked by `shell/register_test.sh` (`make -C shell check`, 28 cases; it waits 11 s, as the rule
reads `max(ctime, mtime)`): planted defects (no stability rule, no `eboot.bin` check, depth ignored,
a `scanpath` adding instead of replacing) and the launcher of before are each seen. The USB roots
and the lost-source rule by `shell/reg_usb_test` (`make -C shell check`): the 29 roots in order, a
drive's app linked, the drive moved from `usb0` to `usb1` relinked (full resync, and root scans);
`/mnt/ext1`'s titles (directly inside and in `homebrew/`) linked with nothing under it written, a
`scanpath` `/mnt/ext0` or `/mnt/ext1x` refused, a fresh title waiting for its quiet, a deleted one
dropped; controls: the `/data`-only rule of before, the rule removed, the rule of before step 4
(`/mnt/ext1` refused), a `/mnt/ext` prefix rule, a write under `/mnt/ext1`, no stability wait,
each seen. The scheduler
by `shell/reg_sched_test` (`make -C shell check`): a scripted clock (the wait, a later change
pushing it, a removal at once, the retry after 10 s, the full resync suspended with a title and
due at its end, a root scanned with a title running) and real folders under `/tmp` (with
`stability_wait_seconds=1`, an app written while a title runs is linked about 2 s after the write;
a root made after the start is seen through its parent); controls: the changes ignored, no retry,
the full resync not suspended, each seen.

`--auto` takes a title's name, its folder's name,
or a path that resolves to its folder (so a plan names `~/ariel-lab/private/gameA/title`, never a
title id). A title's name is
`localizedParameters[defaultLanguage].titleName` of its `param.json`, else `en-US`'s, else the
folder's (`launcher/param.h`, a JSON reader that checks the whole RFC 8259 grammar). Its cover is
`sce_sys/icon0.png` (`launcher/png.h`: 8-bit gray, RGB, palette, gray + alpha and RGBA, not
interlaced, every CRC checked, on zlib), resampled once on the CPU by an area filter to the drawn
size and given the card's rounded corners in its alpha (`launcher/library.h`). The covers, the
focus ring and the empty card's shape are tiles of one linear RGBA8 image atlas (no SDK change:
`ariel_desc_image()` with `sw_mode` 0), drawn 1:1 with a nearest sampler by a second pixel shader,
`shell/ui_img.frag` (`out = color * texel`, the same VS and blend). A frame is three draws:
rectangles, images, text (`launcher/ui_gpu.h`, `ui_gpu_record_draw()`, each draw its own vertex
buffer table). Cross runs `titles.conf`'s `game = <command>` with the folder as its last argument
(`./system/ariel-run --until-trap --display --names system/libs/nid_names.tsv`), through the lease
as any title.

The screen (`DESIGN.md`'s grid, centred on the 2560-wide display): the wordmark, "Your titles",
one row of 384 px square covers at y 336 (the PS5 icons are square), a 4 px mint ring outside a
6 px gap around the selected one, its name at 56 px under the row and its folder and state at
32 px (since 2026-11-11 Headline 48 and Label 28), the hints at y 964. A title with no readable icon (and Triangle, Cube) is the empty card
with its name. Left / Right (and Up / Down) move; the row scrolls to keep the selection in view.

**A title's frame-rate cap** (`sdk/PROPOSAL-frame-rate-cap.md`, power track S12, 2026-12-19): the
user's per-title cap is kept in `<root>/system_data/priv/mms/ariel-title-options`, one line
`<titleId> flip_rate_cap <0|1|2>` (a missing file or line, or another value, is 0; other lines are kept
when the file is written again, whole to `.tmp`, fsync, rename, as `played.h`). `launcher/title_options.h`
reads it once at the start (`title_opts_load`; memory only under `--games` / `--no-games`) and gives the UI
track `title_opts_rate_cap`, `title_opts_set_rate_cap` (store and save) and `title_opts_publish_rate_cap`
(the running title's status-page word `rate_cap`, read by its flip worker at each flip). A library title
with a stored cap starts as `game = ... --flip-rate-cap N <folder>`, and the launcher writes the same value
into `rate_cap` before the lease; a `titles.conf` test program gets nothing. Checked by `title_opts_test`
(`make -C shell check`). The menu row and the title's Options row are the UI track's (below, "The
frame-rate cap's rows").

**A title's Patches** (`sdk/PROPOSAL-title-speed-options.md`, step 4, 2026-12-27): `launcher/title_tune.h` gives the UI track the
rows of a title's option file with the user's choices, kept in the same file as the cap (`<titleId> <option id> <value>`, the
default has no line), and the `--title-option` words of a start. `launcher/title_tune_look.h` finds the entry for the title's
version off the menu thread and keeps the executables' SHA-256 in `<root>/system_data/priv/mms/ariel-title-hashes`. The rows
themselves are the UI track's (`sdk/CONTRACT-title-options-ui.md`). Checked by `make -C shell check-title-tune` with its controls.
Since step 4b (2026-12-27) a start also gives the title a memory file (`title_run.option_fd`, `ARIEL_OPTION_FD`,
`system/loader/option_file.h`) where the runtime says what became of each option; `title_tune_turn` reads it for the rows' `last`.
`make -C shell check-title-answer` runs that with a real `ariel-run`. Two more lines of a title in the choices' file are Ariel's own:
`patches_for` (what the title was when a choice last applied) and `patches_told` (the update the user was told of).

### Step 1, CPU (`make -C shell check`; the shader in `ariel-mesa`)

- `png_test`: 30 round trips (5 colour types x the 5 filters and a filter per row, IDAT split
  over 3 chunks, an ancillary chunk skipped) equal to the source; the area resample against 4
  cases worked by hand; 7 controls refused (a CRC byte, filter 5, the stream cut, Adam7, 16-bit,
  an unknown critical chunk, a palette index beyond the palette).
- `param_test`: 9 name checks (default language, `en-US` fallback, none, escapes and a surrogate
  pair, a nested `titleName` ignored, every value kind, a byte order mark), 7 controls refused.
- `ui_cpu_test`: the shapes at 1080 lines (ring and card alpha at points worked by hand), one
  image quad through the reference by hand (texel 128 -> 0.501953 after FP16 -> byte 128).
- Local only (the files are private): `png_test --decode` of the three titles' `icon0.png`
  (512 x 512 RGB) equal to Pillow 12.2.0 in all 262 144 pixels of each.
- `tools/shaderc`: `ui_img_fs` = RADV's code (`make radv-cmp`: 23 instructions, same order,
  modifiers and memory offsets; all 107 checks of every case). `radv_cmp.py`'s "another VS"
  control now takes two cases with different vertex shaders (`ui` and `ui_img` share `ui.vert`).

### Step 2, the board offscreen (`tests/plans/shell.tests`, gfx-ok)

`20261109-102448-phase7`, 7/7. `ui_test` draws, after its old scene, the image layer (two
synthetic gradient covers, the ring, the empty card, a cover at half alpha over the translucent
rectangle, one cut by the right edge, text over a cover): in both iterations every pixel within
the tolerance, the largest difference 1 (957 711 pixels judged with tolerance 1 since a texel's
`t / 255` is rarely exact in FP16), guards intact. Controls seen in both iterations:
`img-as-atlas` (the images by the font PS) and `img-uv-off` (one texel right). `library-dump`:
the launcher on `~/ariel-lab/games` with no device found the three titles with their names and
covers (512 x 512 RGB -> 384 px).

### Step 3, on screen (`tests/plans/shell-kms.tests`, `launcher-games`, kms, run by the author)

**Done: `20261109-123313-phase7-kms`, `launcher-games` PASS** (the author answered "y"; 467 s).
The launcher listed the three PS5 titles and the two SDK titles, the selection followed the pad,
Cross started title A on the lease: `ariel-run` placed its 1920x1080 buffers on the leased primary
plane at (320, 0) with atomic commits, and the author played 372 s, past the checkpoint where
`sceKernelUuidCreate` had stopped the previous session (`20261108-212001-system-kms`), with the
title writing its save and checkpoints. Home held 1.0 s ended it (signal 15); the launcher was
back on the display 38.7 ms later, the scanout check right. Menu time: 3534 flips in 60.02 s, every
frame's samples right before its flip, frame 0 and the last frame right in every pixel; audio 2
opens, 0 underruns, 6 beeps played. No trap, no amdgpu kernel message. `launcher-game-auto` was not
run: this case took the same path with the pad.

The plan as written before the run: `launcher-game-auto` first, with no pad: title A started by `--auto gameA`
(`--auto` also takes a `--games` folder's name, so a plan never names a PS5 title), Home held
for it 30 s later. It is the first PS5 title on the lease, and `ariel-run`'s display takes the
leased primary plane with atomic commits (`ariel_display_place()`), a path no lease run has
taken yet (`cube_kms` uses the legacy `SetCrtc`). Then `launcher-games`: 60 s of menu time on the
board's folder, with the pad and the sound, the per-frame checks as `launcher`. Title C starts in `ariel-run` and stops at its first missing
import in about a second (`libkernel` `n1-v6FgU7MQ`, name unknown, `eboot.bin+0xae2e`; a
headless run on 2026-11-09), so from the launcher it returns at once. Under the launcher a title
has no `--fps` (the overlay plane is not in the lease).

## The system UI's design (`PRODUCT.md`)

The launcher's look is designed as static HTML prototypes of the target UI (since the author's
review of 2026-11-06 they may use title art, rounded shapes, blur and particles, each listed in
`PRODUCT.md` with its renderer cost), then rebuilt in `launcher/` one capability at a time. The tooling is the `impeccable` plugin; the chosen direction and
its contract live in `.impeccable/surfaces/`.

- `design/home.html` (2026-11-06): the home screen. Revision 2: the "Field Grid" arrangement
  (one wide focused item in a row) with title art (`private/covers/`, local only; the page
  falls back to colour cards without it), a blurred art backdrop, particles, glass chrome and
  rounded cards. Theme "Aurora" by default, "Art-led" and "Mono" kept for a theme setting
  (keys 1 / 2 / 3, `?palette=`). The backdrop is light through water: straight parallel shafts
  from the surface, brightest under it and fading with depth (only their strength changes over
  time), and marine dust; M (or `?motion=reduced`) simulates the console's
  reduced-motion setting. Motion measured in headless Edge over the DevTools protocol: the
  dust moved 24 px down and 35 px across in 2 s, the caustics' clock advanced. Keyboard (arrows; Enter or Space;
  Escape or Backspace; H held as Home) or a gamepad through the browser; the hints show keys
  or the pad glyph after the last input used. In a frame (the artifact) it takes keys after a
  click, and says so. Checked with real key events over the DevTools protocol: moves, the
  400 / 120 ms repeat, the top bar and back, Enter into a title, H held 1.2 s back to the row. Review states: `?sel=N`, `?zone=bar`,
  `?run=1`, `?end=1`, `?state=empty`. Not judged yet: string widths against the atlas.
- The Library, in the same file (the Library tab, Q / E, or `?sec=library`): a toolbar of filter
  tabs (All, Played, Not played, Favorites, with counts) and a sort menu (Last played, A–Z,
  Time played) over a grid of six covers a row; F or the top button marks a favorite; confirm
  opens the title page. Checked with real key events: 20 steps from Home through the grid, a
  favorite, every filter, the sort menu and back, each state as expected, no page exception.
  Review hooks: `?lzone=tools ?filter=N ?sort=N ?lsel=N ?menu=1`.
- The title page, in the same file (confirm on a cover in the Library; Home's confirm still
  starts the title directly, the author's answer): the structure "Hero with an action row"
  chosen on the decision page. The blurred backdrop clears into the title's sharp hero art
  (the only screen where it is not blurred), the logo (the name for titles without art), one
  facts line and one row of actions: Play, Favorite, Options, Information. Options is a menu
  (Reset play time works in the prototype; resolution and frame rate are illustrative and say
  so); Information is a sheet with only what the system knows (play time, last played,
  favorite, source: the `titles.conf` command for Cube and Triangle, "sample entry" for the
  art samples). Play runs the title; Home held brings the page back with the new facts; back
  returns to the Library with the same cover focused. Checked with real key events: 23 steps
  (Library, page, favorite, the menu, the sheet, play, Home held, back, Home's direct start),
  each state as expected, no page exception. Review hooks (with `?sec=library&lsel=N`):
  `?page=1 ?act=0..3 ?opts=1 ?info=1`.
- Settings, in the same file (the Settings tab, Q / E, or `?sec=settings`): the structure "Rail,
  list and preview" chosen on the decision page. A rail of categories (Appearance, Display,
  Sound, Controllers, System; the rows follow the focus), the rows with their values, and a
  preview panel with what the focused row does and where its value comes from: read from the
  board (`docs/BOARD-FACTS.md`: DP-1 LG ULTRAWIDE 2560 x 1080 at 60 Hz, ALSA device 0,3, the
  Machenike pad, the machine table), set by the SDK or the design, working in the prototype,
  or illustrative (volume, restart, power off: no system call yet). Theme opens a list whose
  focus repaints the whole screen and a miniature Home at once (back keeps it); reduce motion
  and the navigation sound work; Display draws the 16:9 interface inside the 21:9 monitor to
  scale; Test buttons lights a pad drawing. Checked with real key events: 34 steps (every
  category, the theme list, both switches, the volume, the button test, the illustrative
  actions, back to the tab bar, Q / E), each state as expected, no page exception; the title
  page's 23 steps still pass. Review hooks: `?cat=0..5 (Users is 4 since U6a) ?szone=rail|rows ?srow=N ?smenu=1
  ?test=1 ?umenu=1 [&usel=0..2]` (a user's list, U6b) `?udel=1 [&dsel=1]` (Delete <name>?, U6c).
  Display, Mode became a list on 2026-11-07: the monitor's modes (the detected 2560 x 1080 at
  60 Hz is the board's, the rest illustrative until the connector's list is read), and another
  mode is tried under the first run's "Keep this resolution?" question with its 15 s count,
  one implementation for both places. Checked with real key events: 16 steps (the list, a try,
  the blank holding input, Keep, Revert, Back, the timeout, Q / E waiting, Home reverting);
  the previous version fails 14 of them (the two it passes are the start and the timeout,
  where nothing was tried). The first run's 35, Settings' 39, the title page's 23 and the Home
  menu's 47 steps still pass. Hooks: `?sec=settings&smode=1` (the list), `&sconf=1` (the
  question), each with `fsel=N` and `ftimeout=N`.
- The finish review (2026-11-06): an independent reviewer (the plugin's finish reviewer, no
  share in the build's framing) judged the four screens against the contract from 37 settled
  captures (over the DevTools protocol with focus emulation, 1920 x 1080 and the board's
  2560 x 1080). Four rounds, verdict "ship". What changed:
  - Cube and Triangle carry art instead of a colour field: a cover and a hero each, painted on
    the CPU from the sample's own reference (`design/art/`, renderer and provenance in its
    `README.md`; committed, unlike `private/covers/`). The wide card shows the name where a
    logo would be; no logo is invented.
  - The art note follows the focused title on every screen (Steam art or own render).
  - Logos with dark ink (one title, measured: 47 % of opaque pixels below relative
    luminance 0.05) sit on a light glass plate on the title page; the others
    read on the art untreated.
  - Settings previews draw diagrams from the rows' own facts: the audio route, the chip and
    its one memory pool to scale, the layer stack, the repeat timeline. The described part
    takes a 22 % accent tint and stroke, never the solid fill that means focus.
  - Reduce motion also stops the menus, sheets, toast and cards from sliding.
  - The theme list opens full width under its row; the hint row sits at y 964 on every screen;
    the Library's foot scrim reaches solid ground under the title.
  Real key events after the last change: Settings 34 / 34, title page 23 / 23, no page
  exception; the detector is clean. Not judged: string widths against the atlas.
  A fifth round took the reviewer's ceiling notes, verdict "ship":
  - In the Library the focused cover lifts (1.04) and the others dim, as on Home.
  - The pad prompts, captured for the first time (`?input=pad`), were redrawn: the old dot did
    not read at 10 feet. Each prompt is now the four face buttons as a diamond, with the meant
    one large.
  - Home no longer shows "Hold Home to leave a title" while nothing runs.
  - The brand is a wordmark of its own (the author's choice): lowercase "ariel" as one rounded
    stroke, the i's dot in the focus colour.
- The brand arts in the prototype (2026-11-06; the arts and their geometry: `design/brand/`):
  - A boot screen, the lockup on the deep ground. It plays on a plain load: the i starts
    upside down (its stem raised, the moon at its foot); the moon comes nearly all the way
    round its orbit into its place as the i's dot while the stem settles on the same curve,
    then the screen fades into Home (the author's design, 2026-11-06; the first version came
    round three quarters of the orbit from an arbitrary point). Any key or button ends it (the
    mark still completes its orbit as the screen fades); under reduced motion the mark starts in
    place.
    Hooks: `?boot=1` holds it, `?boot=play` plays it with other hooks.
  - The top bar keeps the name alone (the same drawing).
  - In Settings, System: Console name previews the lockup.
  - The mark alone was not placed at first: at 54 px in the System stack the reviewer found its
    orbit a hairline and its moon lost. A small cut now covers 24 to 48 px (the author's choice
    of four candidates): the orbit tightens from radius 50 to 42 and every stroke grows, so the
    orbit is 2.0 px at 24 px. It sits at 44 px on the Ariel layer of the System stack.
- The first run (2026-11-06): after the boot on the first power-on, setup asks one thing at a
  time in Settings' three columns (the steps on the left, the question and its rows in the
  middle, a preview on the right; the first version's centred card was dropped the same evening
  as generic and out of line with the other screens). Language lists
  the six languages the atlas's Latin-1 glyphs cover, English the default; the card's heading
  speaks the focused language ("Escolha um idioma", ...) while the rest stays English, and the
  foot says so. Screen lists the monitor's modes with the detected one (2560x1080 at 60 Hz, the
  board's) chosen; the rest are illustrative until the system reads the connector's mode list.
  Trying another mode blanks the screen for a moment, then asks "Keep this resolution?" with
  Revert focused; Revert, Back or 15 s without an answer go back to the old mode. Setup then ends with a
  welcome: the boot's lockup over the water, the moon coming round its orbit, "Welcome", and
  Home by itself after about 7.7 s (any button sooner, once the mark is in). (The
  first version drew the 16:9 interface inside the monitor and had a Sound and name step; the
  author dropped both the same evening: the drawing was confusing, and sound has no choice.) Back steps back. Language is also a row of Settings, System, which made System ten
  rows long: Settings rows now scroll to keep the focus in view, with a fade where rows are
  hidden. Hooks: `?first=1&fstep=0..3` (2 = the User step added on 2026-11-14, 3 = the welcome, held; it was 0..2 before), `?first=1&fstep=1&fconf=1` (the confirmation, of `fsel` or the
  second mode), `?ftimeout=N`, `?first=play`
  (the boot first).
- The Home menu over a title (2026-11-07): the PS5's model (`docs/PS5-ALIGNMENT.md`, "The
  system over a running title"; the author's answers): a Home press while a title runs opens
  the menu over it, the title kept running and dimmed behind; holding Home 1 s goes to Home
  with the title still open (its card leads the row, "Open"; confirm or a Home press resumes
  it; another title waits until it is closed); the title is closed from the menu after a
  question, Keep playing focused. The menu is Settings' three columns over the title (the
  author's choice of three structures); since 2026-12-29 the prototype has the groups the launcher
  draws ("The Home menu's groups" below): Game, Performance, HUD, Patches.
  The running screen now stands in with the title's art, drifting slowly. Hooks:
  `?run=1&hmenu=1` (`hcat`, `hrow`, `hzone=rail`, `hask=1&hsel`, `hlite=1` no frame rate cap; `tune=16` for patches; the hook logs the first user in),
  `?run=1&hhome=1`.
- A title's message dialog (D1, 2026-11-15; `DESIGN.md`, "Message dialog"): libSceMsgDialog's
  user message over the running title, under the Home menu, in the column at x 96; illustrative
  like the Home menu. D on the running title opens a Yes / No one. Hook:
  `?run=1&dlg=ok|yesno|none|okcancel|yesnono` (`dsel=0|1`, `dtext=TEXT`, `dhold=1` keeps the one
  with no buttons, which the stand-in otherwise closes after 4 s).
  The progress bar (D2, 2026-11-15): P on the running title opens one that the stand-in title
  fills in 5 s (a new message at 50 %) and closes 500 ms after 100 %. Hook:
  `?run=1&dlg=progress` (`dbar=0..100` sets the rate, `dhold=1` keeps it still).
  The error dialog (D3a, 2026-11-15): R on the running title opens one with the code 0x80ED0003.
  Hook: `?run=1&dlg=error` (`dcode=HEX`).
  The save data list (D4a, 2026-11-15): S on the running title opens one with three sample
  saves. Hook: `?run=1&dlg=save` (`dsel=0..2` focuses one, `dempty=1` opens it with no saves).
  Choosing one there (D4b) opens the save progress, which the stand-in title fills in 5 s and
  closes. Hook: `?run=1&dlg=saving` (`dbar=0..100`, `dhold=1`).
  T on the running title (D5) opens its text field: the compact keyboard panel over it, "Name" with
  the title's text; Done gives the text back, Close cancels. Hook: `?run=1&dlg=ime`
  (`dtext=TEXT`, `dmax=1..2048`, `denter=0..3`: Done, Send, Search, Go); `dlg=imelive` is
  libSceIme's panel, the keys alone.
- Switch user / Log out with no title running (U7d, 2026-11-17): Right past Settings in the
  tab bar focuses the status pill, Select opens its menu; Settings > Users has the same two
  rows. With a title open behind Home they ask first.
- The design system (2026-11-06): `DESIGN.md` at the repository root, recorded from the
  reviewed prototype (tokens for the three themes, four type styles that fit the atlas table,
  radii, spacing, components, ten named rules), with its sidecar `.impeccable/design.json`.
  A screen designed next starts from it; a change to the look updates it in the same commit.

## The system UI in the launcher (from the prototype, since 2026-11-11)

The reviewed prototype (`design/home.html`, `DESIGN.md`) is rebuilt in `launcher/` one renderer
capability at a time, each with its CPU reference and control, then the board offscreen
(`tests/plans/shell.tests`, gfx-ok), then on screen (kms, run by the author). The order: the type
styles and the layout constants; gradients and drawn shapes (the wordmark, the mark, the ring);
the title art; the Library, the title page and Settings; then blur, particles with the shafts,
and eased motion (each listed with its cost in `PRODUCT.md`). Nothing here changes the SDK's API.

### Step 1: `DESIGN.md`'s four type styles (2026-11-11)

The atlas held Noto Sans at 56 and 32 px in one weight. It now holds the four styles of
`DESIGN.md`, Typography: Headline 48 px / 600, Title 32 / 600, Body 32 / 400, Label 28 / 400,
the table's limit of four. The 600 weight comes from Noto Sans's static SemiBold
(`tools/fontc/README.md`: `stb_truetype` draws a variable font's default instance only), so
`ariel-dev` gained the package `google-noto-sans-fonts` (`docker/Dockerfile`, its own layer; the
rebuild kept gcc 16.2.1, glibc 2.43, libdrm 2.4.134 and LLVM 22.1.8, the versions in
`ariel-mesa`'s base). The table is version 2 (`launcher/afn.h`): each style records its size,
weight and font hash. `launcher/ui.h` names the styles (`UI_HEADLINE`..`UI_LABEL`, with their
line heights) and `ui_font_styles_ok()` refuses a table that is not those four in order; the
launcher, `ui_test` and `ui_cpu_test` check it at start. The launcher's text now uses them: the
selected title's name in Headline, an empty card's name in Title, "Your titles" in Body, the
facts and the hints in Label (the "Ariel" text stays in Headline until the wordmark is a drawn
shape). Positions were unchanged in this step (step 2 below).

- CPU (`make -C shell check`, `tools/fontc` `test` / `atx-test`): **all pass**. `fontc`:
  1024x536, 4 styles x 191 glyphs, 757 rectangles, 0 failures, two runs equal, the `.atx` equal;
  a style claiming a weight its file does not have is refused (SemiBold as 400: "OS/2
  usWeightClass is 600"), and so are two styles of one size and weight. `ui_cpu_test`: 0
  failures, 3/3 controls (new: the Title style declared 400 is refused); the 32 px "o" covers
  1.35 times more in 600 than in 400 (39 827 against 29 405), so the weights differ in the
  atlas itself. `ui_test --ref-only`: the scene now draws all four styles (both Latin-1 halves
  in Body and in Label, one line in Title and Body side by side); 477 quads, 989 562 pixels
  changed, 979 686 judged with tolerance 1.
- The board offscreen (`tests/plans/shell.tests`, gfx-ok, run remotely): **`20261111-174528-phase7`,
  7/7**, no kernel message. The scene of 477 quads within the tolerance in every pixel of both
  iterations (largest difference 1), guards intact. Each control seen, pixels beyond the
  tolerance in iteration 0: blend off 696 754, glyph uv + 1 texel 69 726, the next style's table
  157 932 (`wrong-table` lays each style out from the next one's, so Title from Body's is the same
  size in the other weight), the images by the font PS 489 313, image uv + 1 texel 238 960. The
  library dump on the board's folder: four titles, their covers decoded.
- On screen (`tests/plans/shell-kms.tests`, `launcher`, kms, the author): with step 2, below.

### Step 2: the layout constants (2026-11-11)

`launcher/layout.h` holds `DESIGN.md`'s tokens and the Home's anchors as the launcher's constants:
the three themes role for role (ground, deep, ink, dim, glass, glass-strong, line, empty, focus;
Art-led has no focus token), the grid, `edge`, `gutter`, and the anchors in the prototype's terms,
the top of a text's line box: the row label at y 276, the row at 336, the focused name at 752, the
facts 8 px under the name's line box (816), the hint row at 964 with its text centred beside a
48 px pad prompt (970). `ui_baseline()` turns a line-box top into the pen's baseline by CSS's
half-leading model as Edge applies it: the leading `line - (ascent + descent)`, with the table's
rounded ascent and descent, split with its floor above the text. That rule is observed, not
documented: it gives Edge's baseline for all four of the Home's texts, three styles, leadings
-3, -9 and -2. The Home's scene moved from `launcher.c` to `launcher/home.h` (shared with the
test) and draws in a theme; the launcher passes Aurora. The text now sits at the prototype's
baselines: "Your titles" 308 (was 304), the name 798 (800), the facts 845 (852), the hints 999
(994). The wordmark stayed text until step 3 drew it as a shape; the pad prompts are not drawn yet, so
the hints' text starts at x 96 where the prototype's starts at 158, after the prompt.

The prototype is measured by `design/measure/measure.ps1` (headless Edge at 1920 x 1080, device
scale 1, `?input=pad` since the launcher has only the pad; `measure.mjs` over the DevTools
protocol) into `design/measure/home-1920.txt`, versioned: the Home's text elements (style, box top,
baseline, width), the advance of each of the atlas's 191 glyphs in each style (between two "H"s,
without kerning), and 14 strings with and without kerning. Edge 157.0.4341.46, Noto Sans 400 and
600 from the web font service (a variable font; the atlas uses the static Regular and SemiBold).

- CPU (`make -C shell check`, `ui_layout_test` new): **all pass**, 0 failures, 4/4 controls.
  Tokens: the 26 values equal `DESIGN.md`'s front matter. Advances: 190 glyphs per style within
  0.5 + 2/64 px of Edge's (the table's whole-pixel rounding plus two LayoutUnit measurements);
  the largest differences 0.500, 0.500, 0.484, 0.500. The one known difference is U+00AD, the
  soft hyphen: CSS draws it only at a line break (width 0), the table gives it the hyphen's
  advance (15, 10, 10, 9), so a name holding one shows a hyphen in the launcher (TODO). Strings:
  56 widths within n x (0.5 + 2/64) of Edge's unkerned width; kerning alone moves them by up to
  20.16 px (Headline "AVATAR WATER Tokyo Wave"), not judged: the atlas has no kerning
  (`PRODUCT.md`). Anchors: the four tops and baselines equal Edge's exactly. The scene at
  2560 x 1080 holds each text as `ui_text()` makes it at those baselines, quad for quad.
  Controls seen: one token's last channel changed by one (1 mismatch); the next style's advances
  (at least 95 of 190 glyphs beyond); the baseline without the half-leading (4 of 4 wrong); the
  scene's text searched 1 px lower (4 of 4 not found).
- The board offscreen: not run for this step. `ui_test`'s scene does not use the Home's layout,
  and the launcher's quads go through the same path step 1 judged (`20261111-174528-phase7`).
- On screen, steps 1 and 2 together (`tests/plans/shell-kms.tests`, kms, run by the author):
  **`20261111-201245-phase7-kms`, 2/2, visual answer yes**, no kernel message beyond the usual
  display lines. `launcher`: frame 0 and the last frame right in every one of 2 764 800 pixels
  (314 837 drawn on), the samples right on all 2150 frames before their flip (3 715 200 samples);
  60 moves, 2 Home presses, 62 references built. The author also started Cube once and held Home
  to leave it: the launcher back in 39.2 ms, scanout check ok. `launcher-no-draw`: the missing UI
  seen on 469 of 469 frames and in both full checks. Flips: 53.7 per second over the 40.02 s of
  menu time (2150), where step 3's run had 58.2; not judged and not measured further (the
  launcher's frame stages are still to be timed, step 3 above). The run before it
  (`20261111-200118-phase7-kms`, `launcher-games`, interrupted) had frame 0 right in every pixel
  with this layout; its GPU hang was `ariel-run`'s (title B), not the launcher's.

### Step 3: the wordmark as a baked shape (2026-11-11)

The top bar's "Ariel" was Headline text; it is now the prototype's wordmark, lowercase "ariel" in
one rounded 5.5-unit stroke with the i's dot in the focus colour (`PRODUCT.md`, "The wordmark").
Decided at the start of the step: bake the shape into the image atlas, not draw it per quad with
analytic coverage, so no shader, blob or API changes. It is baked the way the focus ring already
is (`launcher/library.h`): on the CPU, at the screen's scale (h / 1080 px per unit), when the atlas
is built, rather than offline at one size. `launcher/brand.h` holds the geometry as the
prototype's markup, character for character: the five `d` strings and the dot's circle of
`design/home.html`'s top bar (`viewBox="-2 -2 126 46"`, a 126 x 46 px box at x 96, y 52). A stroke
with round caps and joins covers the points within half its width of the centre line, so a
sample is inside when its distance to the flattened centre line is at most 2.75 units (lines
exact; arcs by SVG 1.1's endpoint-to-centre conversion, appendix F.6.5, and cubics, each in 64
pieces). Coverage: 4 x 4 samples per pixel, k of 16, white with alpha = coverage, as the ring.
The atlas's tile 2 holds two regions, the strokes and, one row below them, the dot; the Home
draws both at the box's position, the strokes in `ink`, the dot in `focus` (`ink` in a theme
without focus, as the ring). The covers moved to tile 3 + k (`LIB_TILE_COVER`).

The objective reference is Edge's own rendering of the same markup: `design/measure/brand.html`
(the strokes in the box, the dot alone 100 px lower, white on black), captured by
`design/measure/brand.ps1` (headless, 1920 x 1080, `--force-device-scale-factor=1`) into
`design/measure/brand-1920.png`, versioned. Observed there: Edge draws the strokes with eight
coverage levels (every stroke pixel is k x 255 / 8), the dot with analytic coverage. Its sample
pattern is not known here, so a per-pixel bound against Edge cannot be derived; the sampling and
the geometry are judged separately.

- CPU (`make -C shell check`): **all pass**. `ui_layout_test`, 0 failures, 5/5 controls: the six
  strings are in both pages, the box and the stroke are the prototype's CSS; the sampling, the
  4 x 4 bake against the same shape at 16 x 16, largest 24 of 255 for the strokes and 10 for the
  dot, tolerance 41 (samples 1/4 px apart let an edge move 1/8 of a pixel's coverage with no
  sample changing, 32; 1/32 for the 16 x 16 one, 8; 1 for rounding); the geometry against Edge,
  the area (the judged number, tolerance 1 %) 1611.25 px against 1611.47 (0.013 %) for the
  strokes and 57.02 against 56.99 (0.055 %) for the dot, nothing of Edge's in a 4 px frame
  around the box, per pixel largest 80 and 7 of 255 within 96 (not derived: our 1/8 plus two of
  Edge's levels); the scene's two quads at (416, 52) on a 2560 x 1080 screen in Aurora's ink and
  focus, and no "Ariel" text left. New control, seen: the bake with a 5.0 stroke (area 9.38 % off)
  and the bake one pixel to the right (397 pixels beyond 96). `ui_cpu_test` 0 failures, 3/3, with
  new hand checks of the tile (the a's stem 255, a pixel 2.125 to 2.875 units from it 191, the
  dot's centre 255 and 5 px beyond it 0). `ui_test --ref-only`: the image scene also draws the
  wordmark (7 image quads).
- The board offscreen (`tests/plans/shell.tests`, gfx-ok, run remotely): **`20261111-203734-phase7`,
  7/7**, no kernel message. The scene, now with the wordmark's two quads, within the tolerance
  in every pixel of both iterations (largest difference 1), guards intact. Controls, pixels
  beyond the tolerance in iteration 0: blend off 700 490, glyph uv + 1 texel 69 726, the next
  style's table 157 932, the images by the font PS 493 482, image uv + 1 texel 239 922. The
  library dump: four titles, atlas 2828 x 404 (7 tiles).
- On screen (`tests/plans/shell-kms.tests`, kms, the author, deployed the 2026-11-11 commit, which holds this
  step): **`20261111-231831-phase7-kms`, 2/2, visual answer yes**, no kernel message beyond the
  usual. `launcher`: frame 0 and the last frame right in every one of 2 764 800 pixels (315 086
  drawn on), the samples right on all 2316 frames before their flip (4 002 048 samples); 19 moves,
  2 launches (the slowest return 38.7 ms, scanout check ok), 2 Home presses, 22 references built.
  `launcher-no-draw`: the missing UI seen on 469 of 469 frames and in both full checks. Flips:
  57.9 per second over 40.03 s of menu time, not judged. The visual question's text still says
  "the heading Ariel"; the author's yes covers the wordmark in its place.

### Step 4: the pad's prompt beside the hint (2026-11-12)

The hint row drew "Left / Right: move · Bottom button: play · Home held: leave a title" as text at
x 96; it is now the prototype's hint row with the pad (`design/home.html?input=pad`): the bottom
button's prompt, a 48 px circle at (96, 964) with the four face buttons as a diamond and the bottom
one large and in ink, then "Play" in ink at x 158 (`.hint`'s 14 px gap), centred on the prompt
(the baseline 999 the step-2 anchor already gave). As in the prototype, the row is empty when
there are no titles. Baked the same way as the wordmark: `launcher/prompt.h` holds the prototype's
`.btn` and `.btn::after` rules as geometry in the 48 x 48 border box (`box-sizing: border-box`),
painted in CSS's order as five layers, each a white-with-coverage region coloured by its quad:
the disc (the background, r 24, `glass-strong`), the border (the ring 23..24, `line`), the four
dots (the `radial-gradient()`s, `dim` to 4 px, transparent at 4.5 px, placed in the padding box
1 px in; a gradient is a colour per point, so it is evaluated once at the pixel's centre), the
halo (the ::after's `box-shadow: 0 0 0 2px`, drawn only outside its box, CSS Backgrounds 3: the
ring 8..10, `glass-strong` again) and the press (the ::after, r 8, `ink`). The five regions sit
in a row in tile 2, under the wordmark's dot; the Home draws them at one position in that order.

The reference is Edge's rendering, `design/measure/prompt.html` (the five layers alone, white on
black, then the prompt itself with the prototype's two rules copied verbatim in the three themes
on their grounds), captured into `design/measure/prompt-1920.png` by `design/measure/brand.ps1
-Page prompt` (the script now takes the page; the wordmark's capture is unchanged, bit for bit).
Found on the way: Edge draws the prototype's border (translucent, over a background) by another
path than an opaque border alone; its coverage is 160.6 px against 150.1 for the opaque one and
147.7 for the ring's exact area (+8.8 %). The page therefore captures the border at half alpha
over a translucent background, and the test reads its coverage as 2 x R. The launcher keeps the
exact ring (the CSS geometry); which path Skia takes is not known here (`TODO/part1-phase7-ui-design-b.md`).

- CPU (`make -C shell check`): **all pass**. `ui_layout_test`, 0 failures, 6/6 controls: the six
  rules prompt.h reads are in the prototype (the two prompt rules also in the reference page);
  "Play" at the prototype's x 158. Circles, 4 x 4 against 16 x 16: largest 15 of 255 (tolerance
  41, as the wordmark's). Circles, the area against the exact one (the judged number, 1 %): disc
  0.054 %, border 0.234 %, halo 0.734 %, press 0.330 %; Edge's own: 0.10, 8.79, 0.03, -0.11 %.
  Per pixel against Edge: disc, halo and press largest 32, 23, 23 within 45 (32 for our 4 x 4,
  11 ASSUMED for Edge's coverage as a ramp over the distance to the edge, which differs from the
  area by at most 0.043 at 45 degrees, 2 for rounding; Edge's disc reaches 7 into the 4 px frame
  around the box, within the same 45); the border largest 80 within 96, NOT derived (the unknown
  path; at the line token's 12 % that is at most 12 of 255 of colour). The dots equal Edge's in
  every pixel (tolerance 1). Composed in Aurora, Mono and Art-led against Edge's prompt, on the
  1902 of 2304 pixels where every layer agrees exactly (so the colours, alphas and order are
  judged, not the edges): largest 1, 2 and 1 of 255 within 3 (five 8-bit blends, 1/2 each, and
  the tokens' k / 2048). New control, seen: every layer baked one unit lower and right leaves its
  tolerance (200, 206, 120, 144 and 70 pixels), and the dots blended last leave the 3 in every
  theme (60 pixels, largest 87). `ui_cpu_test` 0 failures, 3/3, with hand checks of the regions
  (disc corner 0 and centre 255, the border's pixel (0, 24) 255, a dot's centre 255, a pixel
  4.3012 from it 101, one 4.528 from it 0, the halo 255 at 9.1 to 9.9 and 0 at its centre, the
  press 255). `ui_test --ref-only`: the image scene also draws the prompt over the empty card
  (12 image quads).
- The board offscreen (`tests/plans/shell.tests`, gfx-ok, run remotely): **`20261112-081303-phase7`,
  7/7**, no kernel message. The scene, now with the prompt's five quads, within the tolerance in
  every pixel of both iterations (largest difference 1), guards intact. Controls, pixels beyond
  the tolerance in iteration 0: blend off 702 614, glyph uv + 1 texel 69 726, the next style's
  table 157 932, the images by the font PS 493 899, image uv + 1 texel 240 426.
- On screen: not run in this step. The `launcher` test's visual question now describes the
  wordmark and the prompt beside "Play".

### The hint row at the right edge (2026-11-17)

The prototype's hints were standardized (`DESIGN.md`, "Hints and Button Prompts"): one prompt
service, the row right-aligned and ending at x 1824, the confirm action last. The launcher's one
hint follows: "Play" ends at x 1824 (`home_text_pos()`: x = 1920 - 96 - its width in the atlas)
and the prompt sits 14 + 48 px before it. The prompt's five layers are unchanged (the `.btn`
rules are the prototype's generic glyph, kept verbatim). `design/measure/home-1920.txt` measured
again (Edge 157.0.4341.60): "Play" at x 1769.844, width 54.156. `ui_layout_test` compares the x
within 4 x ADV_TOL plus the verb's kerning in Edge (its kerned width against the sum of the
advances): 2.141 px. CPU: `make -C shell check` all pass, `ui_layout_test` 0 failures, 6/6
controls; control seen: the left-aligned x 158 fails it. Not run on the board.

### Step (a): the numbered glyph and the hint row by action (2026-11-17)

**Replaced 2026-12-22** (`docs/DECISIONS.md`): the numbers gave way to the PlayStation's shapes on every pad,
baked in `launcher/prompt.h` beside the circle. The circle and the row below stay. CPU: `ui_layout_test` 0
failures, 122/122 controls; against Edge's shapes drawn 16 times larger and averaged, the largest difference is
32 of 255 (the cross; tolerance 45). At 24 px, where Edge samples coarsely, only the placement is judged, on the
pixels a shape covers whole or not at all (76 to 108 whole ones a shape): any sampling gives them 255 or 0, so the
tolerance is 1, the rounding; the largest difference is 0. Every hint drawn in the judged scenes, and in the menu's
and the dialogs' drawings, has the shape of its verb's role in its place. Not run on the board.

The first step of the official UI's initial series (`TODO/part1-phase7-ui-design-b.md`: (a) to (f), then blur, particles and
motion, then the Boot and the first power-on's welcome). The prompt is now the prototype's `.gb`
(`DESIGN.md`, "Hints and Button Prompts"): the 48 px circle, `glass-strong` with a 1 px `line`
border, the button's label centred in it in Label type, in ink. `launcher/prompt.h` bakes only the
circle's two layers (disc, border: the same geometry the `.btn` had); the label is text from the
atlas, centred at the whole-pixel advance (`(48 - advance) / 2`, rounded down). The launcher does
not know the pad's USB vendor (the SDK's `ariel_pad_info` has none; a proposal first), so every pad
gets the numbers `DESIGN.md` gives a pad of an unknown vendor: 1 bottom, 2 right, 3 left, 4 top
(`prompt_generic`). The board's Machenike (2345:e02f) is of no known vendor either; the family rule
came after ("The pad's family", below).
`launcher/home.h` lays a row of hints, each an action and its verb, out from the right margin
(`hint_row`: 40 px between hints, 14 between the circle and the verb, the confirm action last;
`hint_draw`); the Home's row is the one hint "Play". The prototype dropped the `.btn` diamond rules
(and three unused variants); `design/measure/prompt.html` shows the two layers and the empty `.gb` in
the three themes, captured again into `prompt-1920.png`; `measure.mjs` also measures the label
("glyph" in `home-1920.txt`: x 1723.828, width 16.031, baseline 999).

- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, 7/7 controls. The rules
  read: `.gb` (also in the reference page), the generic labels and the actions' buttons. The
  label: "1", x 1724 against Edge's 1723.828, tolerance 2.907 (the verb's 2.141, + 0.5 for the
  halving, + ADV_TOL / 2), baseline 999 exact. The circle's layers as before (disc 0.054 %, border
  0.234 % of the exact area; per pixel within 45 and 96); composed in the three themes against
  Edge's empty `.gb` on 1997 of 2304 pixels, largest 0, 1 and 1 of 255 within 3. Controls seen:
  the label at the circle's left edge (leaves its tolerance); the disc's and border's tokens
  swapped (1577 pixels beyond in each theme; the earlier order control, the dots last, has no
  layer left, and the border under the disc is not seen on the judged pixels, none of which holds
  the whole border); the layers moved one unit (200 and 206 pixels beyond). `ui_cpu_test` 0
  failures, 3/3 (the hand checks of the two regions). `ui_test`'s scene now draws the two layers
  and the "1".
- The board: not run (in safe mode and shared with another session). `tests/plans/shell.tests`
  (gfx-ok) and the author's kms are owed.

### Step (b): the tab bar and the status pill (2026-11-17)

The top bar of the prototype (`DESIGN.md`, "Navigation"): the tabs Home / Library / Settings in a
`glass` pill (`.tabs`: x 360, y 48, padding 6, gap 8; `.tab`: padding 6 / 28, Body), Home the
current tab (`.tab.current`: the `line` token's fill, ink; the others dim), and the status pill at
the right margin (`.status`: y 50, padding 6 / 24, Label, ink) holding the clock alone, "21:40"
(`statusText()`; nobody is logged in, the launcher has no users, so no avatar or name). Until
2026-11-18 it was "Pad 1 · 21:40" (the input before the clock); the author asked for the time alone,
with or without a pad (the user's avatar and name come before it in a later step). No clock: no
text and no pill (`bar_pos` gives `status_w` 0). The clock is the board's local time, 24 h
(`%H:%M`); the launcher reads it each frame and builds the reference again when it changes.
`--dump` shows the fixed sample "21:40". `ui_layout_test` checks the text with and without a pad
and the pill gone without a clock (control: the old text's pill is wider).
The bar takes no focus yet (Library and Settings are steps (d) and (f)); the glass is flat (the
prototype's `backdrop-filter` blur and saturate come with the blur step).

`launcher/pill.h` is the pill shape (`border-radius: var(--r-pill)`): three heights, the bar 64,
the current tab 52, the status 48 (all measured). Each pill is three pieces of one colour that do
not overlap: its left and right ends, half discs baked into the image atlas below the prompt
(4 x 4 samples, `lib_pill_xy`), and the straight part between them, a solid rectangle. The ends are
in the image layer and the straight parts in the rectangle layer, so a piece of one pill never
overlaps a piece of another pill in the other layer: true at 1080 and 2160 lines (the tab's end
starts where the bar's ends: the bar's padding 6 = 32 - 26); at other scales one pixel may overlap.
`launcher/layout.h` holds the bar's constants, `home.h` lays it out (`bar_pos`) and draws it
(`pill_draw`, `bar_draw`). `measure.mjs` now measures the tabs' and the status's text (`tab0`..`tab2`,
`status`) and the boxes (`box` lines); `design/measure/pill.html` (captured by `brand.ps1 -Page pill`
into `pill-1920.png`) shows each pill alone, white on black, and the bar in the three themes with the
prototype's rules verbatim and the text transparent.

- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **9/9 controls**. Section 8:
  9 rules in the prototype (the box rules also in the reference page); the tabs' and the status's line
  tops and baselines exactly Edge's (60 / 92 Body, 56 / 85 Label); x within the widths' tolerance (n
  glyphs x ADV_TOL + the prototype's kerning; a tab's accumulates the tabs before it): Home 394 =
  394, Library 549 against 549.047 (2.141), Settings 718 against 717.828 (6.439), the status 1633
  against 1633.203 (6.908); the boxes' y and heights exact, widths within the same (the bar 515 against
  513.594, tolerance 10.735). The shapes against Edge: 4 x 4 against 16 x 16 at most 20/255 (41),
  per pixel at most 34/255 (45, the prompt disc's derivation), nothing in the 4 px frame, the area
  within 0.011 % of the exact one. The bar composed in the three themes on the 274408 pixels 4 px
  or more from our edges (32704 in a pill): largest 1/255 (tolerance 3). New controls, seen: the
  ends baked one unit lower and right (254, 222, 188 pixels beyond); the glass's and the line's
  tokens swapped (32704 beyond in each theme). `text-one-lower` now covers the 4 new texts (9 of 9).
  `ui_test`'s scene now draws the six pill ends in the glass colour.
- The board: not run (in safe mode, shared). `tests/plans/shell.tests` (gfx-ok) and the author's kms
  are owed, with step (a)'s.

### The pad's family (2026-11-17, `sdk/PROPOSAL-pad-family.md`)

**Replaced 2026-12-22** (`docs/DECISIONS.md`): the family rule (`prompt_family()`, step 3's Xbox letters,
`--dump-family`) is gone; every pad shows the PlayStation's labels. `ariel_pad_get_device()` stays:
Settings shows the pad's name and the log its ids (`[pad] device`). What follows is the record of
2026-11-17.

The SDK names the connected pad for the system: `ariel_pad_get_device()` (`ariel/pad.h`) gives the
bus, vendor, product and version (`EVIOCGID`), the name (`EVIOCGNAME`) and the driver (the sysfs
link `scan()` already read), filled when the device is taken and zeroed at the disconnect.
`ariel_pad_info` is unchanged: it mirrors `ScePadControllerInformation`, which has no vendor.
`launcher/prompt.h` `prompt_family(vendor, driver)`: the vendor first (054c PlayStation, 045e
Xbox, 057e Nintendo), then the layout of the SDK's table for the driver (`xpad`: Xbox), then the
numbers. The board's Machenike (2345 under xpad) is Xbox. Step 3 put the Xbox letters in the
launcher (below).

- CPU: `pad_test` 0 failures, 8/8 controls: with no device the call answers 0 and the zero record,
  null arguments `-EINVAL`, the fill copies the board's ids and cuts a long name and driver with
  their NUL; controls `stale-dev` (the Machenike's record must fail the zero check) and
  `uncut-name` (a 64-byte name with no NUL must fail the terminated check). `ui_layout_test`
  section 9: eight vendor / driver cases written by hand, 0 wrong, 10/10 controls; the new one
  takes out the driver step and the Machenike must leave Xbox.
- The board (not run; gfx-ok, no screen): `tests/plans/shell-pad.tests` `pad-device`,
  `pad_dump --expect device` prints the record and needs a vendor and a driver; expected
  `2345:e02f`, bus 3, driver `xpad`, "Generic X-Box pad". The zeroing at a disconnect is not
  checked on the board yet (`pad-reconnect` follows `connected` only).

#### Step 3: the Xbox letters (2026-11-17)

`launcher/prompt.h` `prompt_xbox` (the prototype's `PADSET.xbox`: A bottom, B right, X left, Y top)
and `prompt_labels(family)`: Xbox gets the letters; PlayStation, Nintendo and no family get the
numbers until a pad of those families can be read (the SDK takes xpad only). The letter is Label
text in the same circle, centred by its own advance as the number was. `launcher.c` reads
`ariel_pad_get_device()` each frame beside the pad's state; the family is part of `struct state`
(`home.h`), so a change rebuilds the reference, and the launcher prints `[pad] labels xbox
(2345:e02f xpad)` at start and at each change. `--dump` draws the Xbox family (the board's
Machenike); `--dump-family numbers` the numbers.

- Edge: `measure.mjs` measures the label a second time with the prototype's label choice set to
  Xbox (`glyphx`, "A": x 1722.891, width 17.906; the "1": 1723.828, 16.031).
- CPU: `ui_layout_test` 0 failures, 12/12 controls: the "A" at x 1723 against 1722.891 within the
  "1"'s tolerance (2.907, the verb's plus the half-pixel of the centring plus half an advance's
  difference); the scene for an Xbox pad has the "A" and "Play" at their anchors. Controls:
  `xbox-at-left` (the "A" at the circle's left edge + 1 must leave the tolerance),
  `family-ignored` (the numbers' scene searched for the "A" must not find it).
- The board (not run): the kms run shows the "A" with the Machenike, and the numbers with no pad;
  the launcher's `[pad] labels` line names the family.

### Step (c1): the row of square cards and the ring (2026-11-17)

The Home's row as the PS5's (observed by the author, 2026-11-17: the focused title larger, its
`icon0` only scaled to fill it, never cut, the others a little smaller; `pic0` behind): square
cards, the focused one 384 x 384 and the others 256 x 256, tops aligned at y 336, `gutter` 24
between, laid out as the prototype's `targets()` (from the title before the focus, at the left
margin; the ones before it further left, which a 21:9 screen shows in its left margin as the
prototype's unclipped stage does). The others go through `brightness(.82)` (the quad's colour,
1679 / 2048). The prototype changed with it (`W_SMALL = 256`, `W_FOCUS = 384`, the card's height
its width, no swap to the wide hero art on focus; the theme preview's mini Home the same); the
2:3 Steam sample art is cut to the square there, the launcher's `icon0` is square already. An
earlier draft of this step (the 256 x 384 / 760 x 384 cards of the old `DESIGN.md`, `icon0` cut
to them) was turned down by the author.

The image atlas: its first row the ring, the empty card and the wordmark's column (three tiles);
below, a slot a title with its small card and its focused card (`lib_card_xy`), each the
`icon0.png` through `png_cover()` (`launcher/png.h`: CSS's `object-fit: cover`, which for a square
picture is a plain area-filter scale; `png_resample_rect()` the area filter from a source
rectangle). The ring and the empty card are drawn in nine parts at any size (`nine_draw`): the four
corners from their tiles, the straight parts solid rectangles (the ring's in the text layer, above
the art). An empty card's name sits at its foot as the prototype's `.noart` (Title 28 px in;
Headline 40 px in when focused), on one line, cut with "..." (the prototype wraps). The atlas at
its largest (32 titles) is 1926 x 4639 at 1080 lines (about 34 MB; 26 MB with the square covers before). `--dump-sel N` dumps with the
focus on title N.

- Edge: `measure.mjs` measures the first six cards and the ring with the focus on the first title
  and on the third (`box s0card0`.. `s2ring`, with each card's filter brightness).
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **15/15 controls**.
  Section 10: 15 rules read in the prototype; the 14 boxes equal Edge's exactly (whole pixels) and
  the brightness 1679 / 2048 within half a step of .82; in the scene each card is one image quad of
  its own art at its box, white focused and dimmed otherwise; the 404 x 404 ring and the empty cards
  composed from their nine parts equal the shapes baked whole, pixel for pixel; the names at the
  cards' foot. New controls, seen: the row laid out from the first title always (6 of 12 cards
  elsewhere), the ring's top-left corner read from the top-right one, the cards searched at full
  white (no small one found). `png_test`: `object-fit: cover` in the cases that are whole-pixel
  copies (384 -> 256 x 384 centred, 760 -> 760 x 384 at 50 % and 25 %), the whole source rectangle =
  `png_resample` pixel for pixel; control `cover-at-left` (position 0 % must differ).
- The board: not run. `tests/plans/shell.tests` (gfx-ok) and the author's kms are owed.

### Fix: the menu stood still on every move (2026-11-17)

On the board the author found the menu "heavy": every move answered late. Each state change built
the frame check's CPU reference before the next frame, and since step (c2) a full reference costs
~0.55-0.65 s at 2560 x 1080 (every pixel of the full-screen backdrop and its scrim through
`blend_ref`; measured on the dev PC: 639 / 681 ms with the art, 60 / 145 ms without), twice a move
(the move, then the backdrop's arrival). The loop judges one pixel in 40 x 40 (`GRID`) a frame, so
`ref_build` now draws those samples only (`ui_reference_grid` in `launcher/ui.h`: each sampled pixel
gets the same quads in the same order as in the full drawing); frame 0 and the last frame keep the
full reference. A worker thread tried first (2026-11-17) hid the cost without removing it and left
frames unjudged; it was replaced (2026-11-17). `ui_layout_test` section 12: the Library with a backdrop
at 2560 x 1080, full and sampled, equal on all 1728 samples (0.38 ms against 542 ms); control
`samples-shifted`. 24/24 controls. The board (run `20261117-200023-shell-kms`, commit of 2026-11-17): the
samples' reference at most 2.2 ms a move, the selector answers at once (the author: "improved
drastically"); `launcher-no-draw`, the control, still sees the missing UI on 470 of 470 frames.
`launcher-library` was stopped by hand (exit 130) before its question. Left: the backdrop arrives a
moment after the focus (read, inflated and scaled when asked, ~0.4-0.7 s on the dev PC): next.

### The backdrop without the wait, (a): the cache and pre-loading (2026-11-17)

The first of three steps the author approved for the backdrop's delay (then (b) the cross-fade,
(c) a pre-scaled copy on disk). `launcher/backdrop.h` keeps a cache of framed backdrops keyed by
the title's folder (a library read again keeps what is still valid), and two worker threads
(`BACK_WORKERS`) read its plan in order: the focused title first, then each title one input away
(`ui_neighbours` in `launcher/home.h`, which runs `ui_nav` itself on a copy of the state: right,
left, down, up, R1, L1). The victim is the least recently used entry outside the plan and not on
screen; the plan holds at most slots - 1, so a planned picture always finds a slot. The slots come
from a 64 MB budget at the screen's size (`back_slots`): 8 at 1920 x 1080, 6 at 2560 x 1080, 3 at
3840 x 2160 (the minimum, 100 MB). A title with no `pic0` is kept as "none" so it is not read again.
The take hands the cache's own picture (held, never evicted while shown), so no copy is made besides
the texture's. The `[backdrop]` line now gives each stage's time and how long after the focus the
backdrop was shown. General practice (pre-loading the neighbours, an LRU of decoded images): no
written source for how the PS5's shell does it (`docs/PS5-ALIGNMENT.md`).

Measured on the dev PC (ariel-dev, 2560 x 1080, the five titles of `private/games`, three with a
`pic0`: read 17 to 143 ms, inflate 174 to 248 ms, scale 213 to 252 ms), Home's row, a move right
at a fixed period, the wait from each focus to its picture in the cache, first visit:

| A move every | Focused title only (before) | The plan and the cache |
|---|---|---|
| 400 ms | mean 147 ms, worst 504 ms | mean 30 ms, worst 138 ms |
| 150 ms (a held key repeats at 120 ms) | mean 150 ms, worst 529 ms | mean 89 ms, worst 326 ms |

After the first visit every move finds its picture ready (0 ms). One picture costs ~0.5 s of CPU,
so moves faster than two reads per move still outrun it on a first visit: that is what (c) removes.
`ui_layout_test` section 13 (pure, no files, no thread): `ui_neighbours` in six cases worked out by
hand; the slots at three sizes; five navigation steps on a 4-slot cache with each step's reads and
evictions by hand (moves found ready, a jump read focused first, the picture on screen kept through
the jump's reads); the second reader takes the plan's next folder. Controls: `plan-ignored` (a plain
LRU victim: 3 of 5 steps differ), `focus-not-first` (the plan reversed: 4 of 5), `busy-ignored`.
Section 11's worker check now plans, reads each folder once and takes by folder (`older-waiting`
kept: folder A's picture in the cache when B is taken). 27/27 controls.

The board (run `20261117-205617-shell-kms`, commit of 2026-11-17, 2560 x 1080, 7 titles): one `pic0` reads
in 7 to 36 ms, inflates in 157 to 213 ms and scales in 138 to 146 ms (faster than the dev PC's
container); of 46 backdrops shown, 44 came 0 to 2 ms after the focus, the first one 405 ms after
launch (the cold read). The author: "the backdrop's answer was instant". One line said 6618 ms:
the library was read again (a title registered), and the wait was counted from the old focus; it
now counts from the read (`back_focus` reset with `back_for`). `launcher-no-draw` PASS;
`launcher-library` stopped by hand again (exit 130), its question not asked.

### The backdrop without the wait, (b): the cross-fade (2026-11-17)

The second step: the backdrop no longer cuts to the new title, it cross-fades (`DESIGN.md`,
Backdrop) over `BACK_FADE_MS` 520 ms on the prototype's curve, CSS `cubic-bezier(.2, .8, .2, 1)`
(`back_bezier` solves it by bisection; 89 % of the change at 200 ms, 95 % at half time), once the
focus has stood still `BACK_SETTLE_MS` 150 ms (the author's choices: the prototype's curve, 150 ms),
so a held key changes the art once, where it stops. The backdrop texture holds two slots stacked
(w x 2h, `ui_gpu_init_back`, `ui_gpu_update_back(slot)`): the new title's picture goes into the free
slot and the scene draws the old one opaque, then the new one over it at the eased opacity, in the
draw it already had (no new draw, no new table). `struct back_fade` in `launcher/backdrop.h` is the
pure rule: a fade starts only when none is running, the picture is ready, the focus has settled and
differs from the one shown; a move during a fade waits for its end (at most 520 ms) rather than cut
either picture; a title with no `pic0` fades the old picture out to the ground. The author's
decisions recorded as the board showed them: the old picture opaque under the new one (a true
cross-fade, not the prototype's two CSS opacities, which dip toward the ground at half time); the
first backdrop fades in too, 150 ms after launch; after a library read the focused picture fades in
again over itself (invisible).

`ui_layout_test` section 14: the curve within 2.1e-12 of the bezier's definition on 1001 points; 19
frames on a scripted clock against each frame's slots, opacities and titles worked out by hand (the
settle, a move mid-fade waiting, the fade to no picture, the promotion at 520 ms); the scene at half
time composited at 384 x 216 within 1 of the sum by hand (tolerance 2: two 8-bit roundings).
Controls: `fade-linear` (the curve replaced by x), `no-settle` (the focus taken as always still), `slots-swapped`. 30/30 controls.
The board (kms, 2560 x 1080): the author saw the fade, "ficou ótimo" (2026-11-17).

### The backdrop without the wait, (c): the copy on disk (2026-11-17)

The third step: the first visit of a title no longer pays the pic0's inflate and scale. The worker's read
(`backdrop_get` in `launcher/backdrop.h`) takes `<root>/user/appmeta/<title id>/pic0.ariel-backdrop` when it is
the current copy, else reads `pic0.png` as before, hands the picture to the cache and only then writes the copy
(from a copy of the picture, the folder kept busy so no other thread writes it too; a temporary file renamed into
place). The author's choices (2026-11-17): the console's place for its copy of each title's metadata,
`/user/appmeta/<title id>/` (`research/storage-layout-spec.md`, rank 4; what the PS5 keeps there, and whether its
shell keeps a scaled pic0, is a gap: the file's name and form are Ariel's); written at the first read (no new pass
at the scan); zlib level 1. The file is a 40-byte header (`ARIELBK1`, w, h, the pic0's byte size and mtime, the
stream's length) and the zlib stream of the framed w x h RGBA rows: a changed pic0, another screen size, a damaged
or short file read as absent and are written again (one file a title, the current size). The title id is the
folder's name (`<root>/user/app/<title id>`, `sdk/PROPOSAL-storage-layout.md` 3A); only the default library keeps
copies (a `--games` folder, as the tests use, writes nothing); under sudo the folders and the file are the owner's.

Measured on the dev PC (ariel-dev, 2560 x 1080, the three `pic0` of `private/games`, one read each, the container's
page cache warm):

| Title | First read (pic0, then the copy written) | The copy | Its size |
|---|---|---|---|
| B | 478 ms (+ 75 ms writing, after the picture is handed) | 24 ms | 3.0 MB of 11.1 MB |
| D | 669 ms (+ 178 ms) | 38 ms | 7.1 MB |
| C | 702 ms (+ 207 ms) | 43 ms | 8.4 MB |

zlib level 6 saves at most a fifth more (2.4 MB for the first) at 1.3 to 1.8 times the deflate and the same
inflate. `ui_layout_test` section 15 (files in a temporary folder): the path from the title's folder (a trailing
`/`, no name, copies off); copies off write nothing; the first read writes the copy and the second takes it, byte
for byte the framed picture; the pic0's mtime alone changed, another pic0, another screen size, one byte of the
stream flipped and a file cut short each refused and framed again; the worker hands the picture, then writes the
copy, and a new worker takes it; no pic0, no picture. Controls: `stale-copy` (a reader trusting the copy's own
header hands the old picture), `unchecked-copy` (the flipped stream inflated without zlib's check differs). 32/32
controls. Owed: the board (a first launch writes the copies, the `[backdrop] ...: the copy ... written` lines; a
second launch shows `the copy 2560x1080` with its time).

### Fix: the backdrop's bright channels wrapped (2026-11-17)

The author saw green regions in the backdrop, on the dumps and on the board (the board drew the
CPU reference exactly, `captures/20261117-190125-shell-kms`). The decoding was right (equal to
PIL's, pixel for pixel, for the three `pic0.png`); the area filter's colour sums overflowed 64 bits:
the backdrop's framing (3840 x 2160 into the 116 % box at 1920 x 1080) gives a destination pixel
a weight of 3.2e14 units, times alpha and colour 255 past 2^64 for a channel above ~227, so those
channels wrapped (a red of 253 came out 26; 22 % of one title's backdrop). The sums are 128 bits
now (`png_resample`, `png_resample_rect`); the backdrop equals the exact area mean within 0.5 on
every pixel checked of the three titles. The covers' sizes never reached it. `ui_layout_test`
section 11 now frames a 3840 x 2160 picture of one bright colour to 1920 x 1080 (every pixel must
keep it; the 64 x 36 picture of the old check was too small to overflow); control `sums-64bit`:
one pixel summed in 64 bits as before wraps. 23/23 controls.

### The light shafts (2026-11-18)

The second of "blur, particles with the shafts, motion". The author's choices: the shafts first
(the particles next), a GPU shader animated from now on (as the prototype's), a new blend state.

- **What is drawn** (`launcher/shafts.h`, `shell/ui_shafts.frag`): home.html's `#shafts` function
  (four parallel beams at one slant, an exponential fall with depth, the surface's bright skin, in
  Aurora's water) at every pixel's centre, x in screen heights; only each beam's strength breathes.
  The CPU turns the launcher's clock into the four strengths each frame (the angles wrapped in
  double: hours lose nothing) and writes them with the height, slant, opacity, water and ground into
  a 64-byte uniform buffer in the frame's scratch (its V# in a per-slot TABLE32 of the tables heap).
  The PS reads its pixel position from the same VS's uv (the quad's corners in pixels) and the pass
  from its colour. ACO turns the integer `pow`s into multiplies and exports FP16 RTZ.
- **The order**: in the prototype the shafts are screened under `.scrim`, but the blurred frame
  already holds the scrim. Two passes give screen-then-scrim exactly: with d' the frame's pixel,
  `d' (1 - s) + s (1 - a (1 - g))`: pass 0 exports s with ZERO / ONE_MINUS_SRC_COLOR, pass 1 the
  corrected s with ONE / ONE (CB_BLEND0_CONTROL 0x40000300, 0x40000101, [M-G10] gfx10.json; both
  factors already probed on the board by blend_probe). The launcher refuses an SDK word that differs
  from the reference's. On the title page (its sharp frame has no scrim; `page_scrim` comes after)
  a = 0: the plain screen, at .3 of the opacity; the launch screen fades them out with the section.
- **Not drawn**: the prototype's 480 x 270 canvas and its blur(6px) (the function is smooth: below),
  the darkening the CSS blur gives the window's outer 18 px (it pulls transparency in from outside),
  the 420 ms opacity change to the page and reduced motion (the motion step).
- **The check**: the frame check's reference applies both passes (`shafts_ref`: the shader's float
  math, FP16 RTZ, `blend_ref`, each pass rounded to the byte); it is rebuilt every frame on the
  samples (the breathing), printed only when something else changed. Tolerance on shaft pixels 2:
  each pass rounds once and pass 1 carries pass 0's byte (an opaque later layer makes the pixel
  exact again). `state_eq` now compares `launch_a` too (it did not). New options: `--no-shafts`,
  `--dump-time T` (the breathing at T seconds for `--dump`).
- CPU (`make -C shell check`): **all pass**, `ui_layout_test` 49/49 controls. Section 21: the
  shader's lines and `#shafts`'s rule built from `shafts.h` and found in home.html and
  `measure/shafts.html` (the shader copied verbatim, t frozen at 4 s, over black; captured with
  `brand.ps1 -Page shafts` into `shafts-1920.png`); the two passes against screen-then-scrim in
  double within 1 level; against Edge within 3, mean 0.17 a channel 18 px in from the edges
  (tolerance 5, 0.3: the measure plus two levels; a model of the prototype, the canvas bilinear and
  a Gaussian of 6 px with a transparent edge, matches Edge within 2 everywhere, so the rest is the
  edge). Controls seen: slant-off (.30: mean 0.45), time-off (6 s: within 48), order-wrong (the
  shafts screened over the scrim with no correction: 90 levels). `tools/shaderc` `make test`:
  `ui_shafts_fs` reproducible.
- **Owed: the board** (kms, `shell-kms`): the frame check judges both passes on the GPU every
  frame; "0 wrong" on Home, Library, Settings and the page is the test.

### The marine dust (2026-11-18)

The third of "blur, particles with the shafts, motion". The author's direction: the GPU draws and
animates (the industry's pattern: the CPU does what is its own, the GPU the drawing); approved the
captures before the commit.

- **What is drawn** (`launcher/dust.h`, `shell/ui_dust.vert`, `shell/ui_dust.frag`): home.html's
  `#particles` (sizeCanvas(), drawDust()): n = the stage's area / 9000 motes (230 at 1920 x 1080,
  307 at 2560 x 1080), every 25th near; the sizes, alphas, speeds, sway and pulse of the prototype;
  a small mote (r <= 1.4) a square with the pixel's real coverage in `--dust`, the others the radial
  sprite (1, .45 at .35, 0 at the rim) computed at the pixel, in **white** as the prototype draws it
  (its `fillStyle` colours `fillRect` only; the sprite is white). Sizes and speeds in stage units
  (CSS px at 1080).
- **CPU / GPU**: the CPU makes the motes' fixed numbers once (a seeded xorshift32: the prototype's
  draws of Math.random in its order) into VRAM (binding 1, 48 bytes a mote at instance rate; the
  quad's six corners at binding 0); each frame it writes only a 64-byte uniform buffer (the time).
  One instanced draw (`NUM_INSTANCES` n, back to 1 after it: the count is command-buffer state;
  `START_INSTANCE` 0; sdk/PROPOSAL-instancing.md). The VS places each mote with no state: the
  prototype's steps integrated (x = x0 + vx t + 3 sw sin(t / 3 + ph), y = y0 + vy t), wrapped one
  margin out; at each wrap of the bottom x moves on by .618 of the width (the prototype's new random
  x). Its products are `precise` (no FMA: ACO emits v_mad, unfused), so the CPU's float mirrors it.
  The time is wrapped at 65536 s: the dust is laid out afresh once every 18 h.
- **The order**: under the blurred frame's scrim in one pass, d' (1 - al) + al (c (1 - a) + g a):
  colour ONE / ONE_MINUS_SRC_ALPHA, alpha ZERO / ONE (kept), separate (CB_BLEND0_CONTROL
  0x61000501, [M-G10] gfx10.json; the launcher refuses an SDK word that differs). The title page at
  full strength with a = 0 (its scrim comes after); the launch screen fades it out with the shafts.
- **Not drawn**: reduced motion (the motion step); Skia's extra light on sub-pixel squares (Edge
  lights a .9 px square ~1.8 x its area; the launcher the area: the small squares sum 21 % below
  Edge, 4 % of the dust's light).
- **The check**: the frame check's reference places every mote as the VS does and blends it
  (`dust_ref`), rebuilt each frame on the samples with the shafts; tolerance 2 on dust pixels.
  New option `--no-dust`; `--dump-time T` places the dust too.
- CPU (`make -C shell check`): **all pass**, `ui_layout_test` 53/53 controls. Section 22: the
  prototype's lines in home.html and `measure/dust.html` (the drawing verbatim, Math.random replaced
  by the generator, t = 4 s, over black; `brand.ps1 -Page dust`; headless Edge runs the script
  before its window has its size, so the page shadows innerWidth / innerHeight with 1920 x 1080);
  the motion against the prototype's steps at 1 ms over 4 s, 222 motes within 0.00011 units; the
  pass against dust-then-scrim in double within 1; against Edge within 14, mean 0.16 over the 18950
  lit pixels (tolerance 16, 0.3: the measure plus two levels), centres within 0.1 px. Controls seen:
  sway-off (33.6 units), dust-order (119 levels), time-off (4.5 s: within 102), seed-off (within
  107). `tools/shaderc` `make test`: `ui_dust_vs`, `ui_dust_fs` reproducible.
- **Owed: the board** (kms, `launcher-library`): the first instanced draw of the launcher; the
  frame check judges the dust every frame ("0 wrong"); `--no-dust` isolates it.

### The eased move of the Home row (2026-11-18)

The motion step's first part, the author's pick: the focus on Home's row slides instead of
jumping (DESIGN.md "Focus": the ring slides between targets with the move, 260 ms ease-out; the
prototype's `--move: 260ms` and `--ease: cubic-bezier(.2, .8, .2, 1)` on the cards' and the
ring's left, width and height). The author approved the captures, with the condition that the
move goes back out if it does not look right live.
- **Who does what** (the author's rule, the GPU draws): the CPU keeps the state, where each card
  and the ring began (`home.h` `row_retarget`, at a new focus: the place shown now, unsnapped, as
  CSS restarts a transition from its current value) and the eased factor of this frame
  (`launcher/move.h`: the cubic Bezier of CSS Easing Level 1 solved by bisection); one float a
  frame in a uniform buffer. The GPU places every corner (`shell/ui_move.vert`): each quad's edge
  follows one side of its shape's box (`ui.h` `ui_move_quads`: the nearer side for a nine-part
  shape, so it stretches with its corners unscaled; left and bottom for an empty card's name,
  which rides along), the anchor from where it began to its place at rest at the factor, snapped
  to the nearest whole pixel (Chromium paints the prototype's left / width boxes pixel-snapped),
  plus the edge's whole-pixel offset: a shape's parts never open a gap, every quad stays on whole
  pixels. All three layers go through this VS; a quad at rest has from = to, offset 0.
- **The art while moving:** the nearer of the card's two tiles in size (256 or 384), scaled to the
  box with the nearest sampler (`ui.h` `ui_texel`); at rest the tile of its size, 1:1. The art's
  corner radius scales a little during the 260 ms (the prototype keeps 20 px).
- **The check:** the reference resolves each moving quad at the frame's factor with the VS's
  float operations in its order (`ui_move_snap`; ACO emits `v_sub`, `v_mac` (not fused), `+0.5`,
  `v_floor`, as the disassembly shows); a reference each frame while a move lasts (the samples
  only). Pixels of a scaled art within 1/64 texel of a texel's edge are not judged (the
  interpolated uv's last bits may pick the neighbour); the rest exact as before.
- **Not done:** the Library's grid (done since: the next section, along a row); the ring's 160 ms fade to the bar (it goes at once);
  Chromium's shortening of a transition reversed to its start; reduced motion. Leaving the row
  (a tab, the page) during a move ends it at rest. New options `--no-move` (the focus jumps) and
  `--dump-move N:MS` (a capture of the move from title N to `--dump-sel`, MS ms in).
- **CPU:** `make check` all pass; `ui_layout_test` section 23 (56/56): the prototype's two moves
  to the right (`measure/move-1920.txt`: Edge's transitions paused every 10 ms,
  `measure.ps1 -Script move.mjs`), 54 steps, every card's and the ring's box within 0.016 px of
  Edge's (LayoutUnit 1/64 px; tolerance 0.02); 1475 edges snapped, 0 on another pixel than
  Chromium's; the empty card's nine parts at each step = the shape drawn at rest in its snapped
  box. Controls: ease-off (no curve: within 215 px), snap-floor (313 edges off), anchor-wrong
  (22 steps differ). `tools/shaderc` `make update`: `ui_move_vs` (the other blobs unchanged).
- **The board, 2026-11-18** (kms, `launcher-library`, run by the author at the 2026-11-18 commit): every move as expected (the author's words; the report's lines were not kept): Home's row slides. Before: owed, the first VS with anchors; the frame check judges
  every frame of a move ("0 wrong"). The plan's case has no `--no-move` line yet (to isolate it,
  add one to `tests/plans/shell-kms.tests`).

### The Library's focus along a row (2026-11-18)

The motion step's second part, the author's pick: in the Library's grid, left / right slide the
ring and ease each cover's lift and brightness instead of jumping (home.html `.lc`:
`transform: scale(1.04)` and `filter: brightness(.82)` with `--move` / `--ease`; `.lring`: left /
top with `--move`). The author approved the captures.
- **Who does what:** the CPU keeps how lifted each cover was shown when the move began and where
  the ring was (`home.h` `lib_retarget`, `state.lib_from`; at a new focus the values shown now),
  and the same eased factor as Home's (`move_e`, one float in the uniform buffer). The GPU places
  the corners as for Home and now also eases the colour: `shell/ui_move.vert` takes a second colour
  per vertex, the one the quad was shown in when the move began (`struct ui_mvtx` 48 -> 64 bytes;
  `ui.h` `ui_move_colour`, `ui_quad_rgba_at`), `from + (to - from) e`, `precise` (ACO: `v_sub`,
  `v_mac` not fused, as the disassembly shows). Edge's brightness is linear in the eased factor
  (measured), so the two colours are the colours at rest at the two ends. A quad at rest has the
  two colours equal: Home and every other screen draw as before.
- **The lift:** the cover's box from its grid box to the lifted one (whole pixels, 279 for Edge's
  278.72, grown 5 px a side), snapped to whole pixels as the row's; Edge paints the transform
  sub-pixel, so a cover may stand up to ~1 px off during the move (0.64 px already at rest). The
  art is the nearer of the two tiles (268 or 279), scaled, nearest; an empty cover's name rides
  its foot, not scaled.
- **Not done:** up / down (done next, "The Library's grid scrolls a row"); the ring's 160 ms fade
  between the bar and the grid; the mask's fades at the window's edges. `--dump-move N:MS` with
  `--dump-tab library` captures the move from title N to `--dump-sel`; `--no-move` covers it too.
- **CPU:** `make check` all pass; `ui_layout_test` section 24 (60/60): one move to the right
  against Edge (`measure/lib-move-1920.txt`, `measure.ps1 -Script lib-move.mjs`: the five
  transitions paused every 10 ms, 27 steps), the drawn scene: the lift's fraction within 1e-5
  (tolerance 1e-3), the brightness within 2.2e-4 (tolerance 3e-4: ours ends at 1679 / 2048 for
  .82), the covers as painted within 1.003 px (tolerance 1.14: 0.64 at rest + the half pixel of
  the snapping), the ring within 0.48 px. Controls: lib-ease-off, colour-jump, ring-stays.
  `tools/shaderc` `make test`: `ui_move_vs` reproducible.
- **The board, 2026-11-18** (kms, `launcher-library`, run by the author at the 2026-11-18 commit): every move as expected (the author's words; the report's lines were not kept): the ring slides, the covers' lift and brightness ease (the VS's second colour).

### The grid window's mask (2026-11-18)

The motion series' fourth part, the author's pick: the Library grid's window fades as the
prototype's `.gridwrap` `mask-image` (`linear-gradient(180deg, transparent 0, #000 20px, #000
calc(100% - 120px), transparent 100%)`, the window 240..860), so the row leaving at the top no
longer cuts sharp at 240 and the second row fades from 740.

- **Per quad** (the author's choice over an offscreen layer): each quad's alpha times the mask. Equal
  to Edge's masked layer except where two quads overlap inside a fade (the ring over a cover leaving
  at the top during the scroll; an empty cover's name over its fill at the foot): there the ground
  shows through by up to ~25 % at mid-fade. A layer is a later step if it shows.
- **The GPU draws** (`ui.h` `ui_mask`, the CPU only sets the window): `shell/ui_move.vert` takes a
  fourth vec4 per vertex (stride 80: the window's top, 1 / the top fade, its foot, 1 / the foot fade)
  and gives the two ramps, linear in y; the move path's PSs `shell/ui_move.frag` and
  `ui_move_img.frag` (blobs `aco/ui_move_fs.*`, `aco/ui_move_img_fs.*`, `ui_gpu_init_move` loads
  them, the tables of `ui_fs` / `ui_img_fs`, `ui_gpu_same_table`) take the smaller at the pixel's
  centre, clamp to 0..1, round to 8 bits (`floor(m 255 + .5) / 255`) and multiply the alpha. A
  quad without a mask carries a window far off the screen: its alpha is unchanged. The ramps come
  through the VS and not `gl_FragCoord` (refused by `ariel_shaderc`, the SDK's); at 1080 lines no
  line's m 255 comes nearer than 1/16 to a rounding tie, so the interpolation never picks another
  byte (`ui_mask_at` flags pixels within 1/64, the frame check does not judge them).
  ACO: `v_min_f32 ... clamp`, `v_mad_f32` (not fused), `v_floor_f32`, `v_mul_f32` by 1/255; the
  font PS exports with `v_cvt_pkrtz`, the image PS's alpha `v_fma_mix` (modelled as the colour
  already is: an FP32 product rounded toward zero).
- **The window's foot stays at 824** (the scissor): below it the foot scrim is in the solid layer,
  under the images (the hint's prompts stay above it); the mask still runs to 860.
- **Edge, measured** (`measure/mask.html`, `brand.ps1 -Page mask` into `mask-1920.png`: the rule
  verbatim over two columns, opaque white and #808080, on black): the mask is rounded to 8 bits
  before the colour (line 243: white 45, grey 23 = round(45 x 128 / 255), not round(22.4)), at
  each line's centre. On three lines (783, 791, 799, where m 255 is 162.5625, 145.5625,
  128.5625) Edge's byte is one below; the same fraction on 775 and 807 matches: its gradient's
  evaluation is not exact there.
- **CPU:** `make check` all pass; `ui_layout_test` section 26 (67/67): every pixel of the two
  columns against Edge, 0 differ, 2000 one level off on those three lines (accepted only within
  1/16 of a tie, one level), none near a tie at 1080; at rest every clipped quad of the Library
  masked by the window and no other, its move vertices carrying it. Controls: mask-off, fade-wrong
  (a 24 px top fade), unrounded (Edge's grey disagrees with an unrounded mask on 16 lines),
  mask-unset. `tools/shaderc` `make test`: the three move blobs reproducible, the others unchanged.
- **The board, 2026-11-18** (kms, `launcher-library`, run by the author on the working tree of
  that evening, `20261118-200246-shell-kms`): frame 0 every pixel 0 wrong, no wrong sample in 1273
  references (the moves included); "tudo OK" (the author). The run was stopped at 51 s (exit 130),
  so its summary line is missing. The default library has one row: only the ring's top fades there.

### The change of screens (2026-11-18)

The motion series' fifth part, the author's pick: the section shown through the bar (Home, Library,
Settings) fades in as the prototype's `.view` (`transition: opacity 220ms var(--ease)`; `.view.off`:
opacity 0, visibility hidden). The author approved the captures before the commit.

- **Edge, measured** (`measure/view.mjs`, `measure.ps1 -Script view.mjs` into `view-1920.txt`: Home
  to Library and Library to Settings, the views' transitions paused every 10 ms): the view left is
  `hidden` at once (its visibility is not in the transition), so nothing fades out; only the view
  shown goes from 0 to 1 over 220 ms on `--ease`. A crossfade is not what the prototype does.
- **The GPU draws** (`ui.h` `ui_view`, the CPU only gives the factor): `shell/ui_move.vert` takes
  one float per vertex more (stride 84: 1 for a quad of the view, 0 otherwise) and the factor v in
  the uniform buffer's fourth float; a quad of the view has its alpha times v (`v_cndmask` then one
  `v_mul_f32`), any other keeps it. The PSs are unchanged. `launcher/move.h` `view_factor` (`VIEW_MS`
  220, the move's curve) once a frame; `home.h` `view_mark` marks every quad after the wordmark and
  the bar (the backdrop, the shafts and the dust are outside the views too); the notice over Home is
  not part of the view. `ui_list.vh` holds 1 - v, so a list made without it draws as before.
- **Per quad**, as the mask and the launch fade: where two quads of the view overlap, the lower one
  shows through a little more mid-fade than under Edge's group opacity.
- **A section shown again mid-fade** starts from 0 with the full 220 ms (Chromium starts it from
  where the hidden view's fade-out stands: about 0.07 at 100 ms; not measured: pausing the old
  transitions spoiled the measure). `--no-move` turns the fade off as well. Not done then: the title
  page's opening (done next, "The title page's opening"), the ring's 160 ms fade in the bar.
  `--dump-view MS` captures the section MS ms into its fade.
- **CPU:** `make check` all pass; `ui_layout_test` section 27 (70/70): 46 steps against Edge, the
  opacity within 4e-7 (tolerance 2e-6: Edge's 6 decimals, float, its curve's solve); the view
  shown visible and the one left hidden at every step; in each section the view's quads marked
  (38 / 136 / 239) and the wordmark's and the bar's (27, down to line 112) not, the view from line
  176; the alpha times v, the move vertices and the uniform buffer carrying it. Controls:
  view-ms-off (the move's 260 ms: 0.071 off), no-fade, bar-fades. `tools/shaderc` `make test`:
  `ui_move_vs` reproducible.
- **The board, 2026-11-18** (kms, `launcher-library`, run by the author at the 2026-11-18 commit,
  `20261118-204415-shell-kms`): frame 0 every pixel 0 wrong; Home, Library and Settings changed
  through the bar and L1 / R1 many times, every fade's frames judged (178 sample references), no
  wrong sample; the first run with the stride of 84. "Testado e aprovado" (the author). The run was
  stopped at 51 s (exit 130, reported as FAIL by the bench), so its summary line is missing.

### The title page's opening (2026-11-18)

The motion series' sixth part, the author's pick: opening a title's page from the Library and
closing it change views as the prototype does. The author approved the captures before the commit.

- **Edge, measured** (`measure/page.mjs`, `measure.ps1 -Script page.mjs` into `page-1920.txt`: the
  Library's first cover opened, then the page closed, every transition paused every 10 ms, 0 to 460
  ms opening and 0 to 220 closing): opening, `v-lib` and the tabs are `hidden` at once and
  `#v-title` goes from 0 to 1 over 220 ms on `--ease`; `#tp-logo`, `#tp-facts` and `#tp-acts`
  (`.rise`) come up from `translateY(16px)` over 360 ms after a 100 ms delay, the three together.
  Closing, the page is hidden at once and `v-lib` and the tabs (`body.page .tabs`, opacity 220 ms)
  fade in from 0.
- **The GPU draws, no new shader:** the page is a view (`home.h` `view_mark` after `page_scene`),
  so its alpha is times v as the sections'. The rise is the move's (`shell/ui_move.vert`'s e, which
  the page did not use): `page_scene` carries the logo's, the facts' and the action row's quads
  (the round button's label and the ring included; not the crumb, the hints, the sheet) with
  `ui_move_quads` from `RISE_PX` (scaled to the lines) lower to their place, anchored at a corner,
  so every quad lands on whole pixels; the CPU gives `launcher/move.h` `rise_factor` (`RISE_MS` 360,
  `RISE_DELAY_MS` 100) once a frame as `state.rise_e`. Back from the page, `state.view_tabs` marks
  the bar's tabs (its glass, the current tab, the names) with the view; the wordmark and the status
  pill stay out, as in the prototype.
- **Whole pixels:** Chromium composites the transform at a fraction of a pixel; here the nearest
  whole one, within half a pixel. **A change mid-way** starts from 0 with the full time, as the
  change of screens; leaving the page ends its rise. `--no-move` turns both off; `--dump-view MS`
  on the page (`--dump-page`) captures it MS ms after it opened, the rise with it.
- **Not done:** the page's backdrop (`.scrim` opacity 0, `#shafts` .9 to .3, `.pscrim`, `.pcolor`,
  the art's `filter` from `--bg-filter` to `--page-filter`, all 420 ms): it still changes at once.
  The filter sweeps the blur's radius from 64 px to 0, which needs the blur on the GPU; a
  crossfade of the blurred and the sharp copies would not be the prototype's.
- **CPU:** `make check` all pass; `ui_layout_test` section 28 (75/75): 47 + 23 steps against Edge,
  the opacity within 4e-7 (tolerance 2e-6, as section 27), the rise within 4.4e-5 px (tolerance
  8.2e-5: Edge serialises the matrix to 6 significant digits, 5e-5 from 10 px, plus 16 px times
  2e-6); the Library, the page and the tabs shown or hidden as Edge at every step; at four times
  every quad of the page marked with the view and the wordmark's and the status pill's not, the
  risen ones (3 / 11 / 32 under / img / over) and only they in the rise's rows, on whole pixels
  within 0.21 px of the rise, x kept, the move vertices from 16 px lower; closing, 25 tab quads
  faded in. Controls: rise-no-delay (12.9 px off), rise-ms-off (the move's 260 ms: 2.2 px off),
  tabs-at-once, all-rise (the crumb and the hints risen too), tabs-unmarked.
- **The board, 2026-11-18, first run** (kms, `launcher-library`, the author at the 2026-11-18 commit,
  `20261118-213139-shell-kms`): frame 0 every pixel 0 wrong, Home, Library and Settings as before;
  opening a title's page ended the launcher at once with `[error] recording or submit failed`
  (exit 1, no kernel line). The cause is older than this step: the frame's data is the second half
  of the frame slot (sdk `ring.h`), 512 KiB with the launcher's 1 MiB slot, and the page's `.pscrim`
  is one rectangle per change of alpha (2056 at 2560 x 1080), 6 vertices of 84 bytes each since the
  three layers go through `ui_move.vert`: the page's frame needs 1 073 920 bytes. No run since
  3ad7382 (the last with 32-byte vertices) had opened a page. Fixed: `launcher/ui.h` `UI_SLOT_BYTES`
  8 MiB (4 MiB of data: the page at 3840 x 2160 takes 1.5 MB) and `ui_frame_bytes`; the error now
  names the part that failed (the recording, a layer full, the submit) with the frame's data and
  the quads. `ui_layout_test` section 28 (76/76): the page with art at 1920 x 1080, 2560 x 1080 and
  3840 x 2160 (958 976, 1 073 920 and 1 511 936 bytes) within the data half; control slot-1mib (the
  1 MiB slot). Drawing the `.pscrim` as a gradient on the GPU (two quads) is part of the page's
  backdrop step.
- **The board, 2026-11-18, second run** (kms, `launcher-library`, the author at the 2026-11-18 commit,
  `20261118-221934-shell-kms`, answer y): frame 0 every pixel 0 wrong; the title page opened and
  closed 17 times over six titles, no sample wrong in 2062 menu frames (3 562 225 samples); the page's
  opening and closing seen live. The run FAILED on the runner's 300 s timeout, outside this step:
  the author played title B for minutes (the Home menu over it opened at 16.72 s and resumed at
  19.04 s, play went on) until the runner stopped the group at 250.47 s of the title (SIGTERM); the
  launcher revoked the lease and the title's next flip was refused (`[error] the atomic flip: No
  such file or directory`, a `[videoout]` trap), as it should once the lease is gone. The title's
  lines reach the log when it ends (its pipe is buffered), so that error is printed above the
  launcher's earlier lines. The launcher's last frame, judged in that forced stop, had 2 749 548 of
  2 764 800 pixels wrong: not a fair judgement of the open item first seen after the DOOM port's
  return (`TODO/part3-title-h-installs.md`). Next time: a run shorter than the runner's 300 s.

### The Library's grid scrolls a row (2026-11-18)

The motion step's third part, the author's pick: up / down in the Library's grid scroll it by a
row with the same 260 ms curve (home.html `.lgrid`: `transform: translateY` with `--move` /
`--ease`, inside the window `.gridwrap`, overflow hidden), the covers' lift and brightness easing
as along a row. The ring stays where it is on the screen (`.lring`'s top and the grid's
translate move by the same amount the other way; Edge paints it at 248.985..249). The author
approved the captures.
- **Who does what:** the CPU keeps where the grid was shown when the move began
  (`state.lib_from[nt + 2]`: its offset below its place at rest, screen px; `home.h`
  `lib_retarget` now takes the new focus: the offset shown now plus the rows between the two
  foci, a pitch each, scaled h / 1080 in float). Every cover's box goes from there, carried with
  the grid, through the same VS (`shell/ui_move.vert`, unchanged).
- **The clip:** a quad may carry a window (`ui.h` `struct ui_quad` `clip`, `cy0`, `cy1`;
  `ui_clip`): the reference draws only those lines, and the GPU draws each layer as runs of
  quads with the same clip (`ui_runs`, at most `UI_GPU_MAX_RUNS` 8), each run one draw with its
  scissor from its first vertex (`ui_gpu_record_move`: `ariel_cmd_set_scissor`,
  `ariel_cmd_set_vertex_offset` = the VS's base vertex, `ariel_cmd_draw_auto`). Every quad of the
  grid (covers, empty covers, names, ring) is clipped, at rest too (nothing changes there).
- **The window:** from the grid's top (240) down to the second row's foot (824), not to 860:
  below 824 the foot scrim is in the solid layer, under the images, so a cover there would be
  drawn over it; in the prototype what shows there is under the scrim and the mask, at most ~7 %
  of the cover. A cover is drawn if the window shows it at rest or where the move began (a row
  cut by the window included, clipped). The mask's fades (20 px at the top, 120 px at the foot):
  the next step, "The grid window's mask".
- **CPU:** `make check` all pass; `ui_layout_test` section 25 (63/63): one move down against Edge
  (`measure/lib-scroll-1920.txt`, `measure.ps1 -Script lib-scroll.mjs`: the six transitions
  paused every 10 ms, 27 steps, 13 titles), covers 0, 6 and 12 (the row leaving, the focus's
  row, the row coming in) within 1.059 px (tolerance 1.141: 0.64 at rest + the snapping's half
  pixel), the ring within 0.016 px (tolerance 0.52: the half pixel + Edge's wobble), the
  brightness within 2.2e-4; every cover's art clipped to 240..824 and, drawn on black with a
  white atlas 100 ms in, 0 pixels outside the window. Controls: scroll-off (no scroll),
  ring-scrolls (the ring carried with the grid), clip-off (no clip: 390148 pixels outside).
- **The board, 2026-11-18** (kms, `launcher-library`, run by the author at the 2026-11-18 commit): every move as expected (the author's words; the report's lines were not kept): the grid scrolls, the ring still, nothing outside the window (the first scissor
  and base vertex per run).

### The launch screen: loading until the title's first picture (2026-11-18)

The author's complaint: Play on Home showed the new HUD over the Home's last frame, and the
screen looked frozen while the title loaded (on the board title A's start opens dozens
of asset bundles before its first picture). The author's choices: a loading screen with no
progress (the title reports none); the title's art when it has one, the ground when not (not
Ariel's mark: the title starting leads); the icon and name where the page has them.

- **The fade** (`launcher.c`): Play (or `--auto`) on a new title sets `st.launch` and fades
  `st.launch_a` from 0 to 2048 over `LAUNCH_FADE_MS` (200) while the pad waits; the title
  starts once the frame with the launch screen alone was drawn, so that frame is on the
  primary plane under the title's lease. The open title coming back (Home with the title
  open) skips it.
- **The scene** (`home.h` `scene`, `launch_scene`): at 2048 the launch screen alone: the
  title's slot's sharp frame and the page's scrim (or the ground over the window), the page's
  logo box (`page_logo`, now shared with `page_scene`), the track (`launch_bar`: 600 x 4 on
  the facts' line, the `line` token). Between, every quad of the section has its alpha times
  (2048 - a) / 2048 and the launch screen's times a / 2048 (to the nearest 1 / 2048, exact in
  FP16): a cross-dissolve quad by quad. From the title's own page the page's scrim is kept as
  it is, not faded and not drawn twice: twice passed the launcher's 4096 quads (seen in the
  `--dump-launch` capture from the page, which failed before the fix).
- **The moving segment** (`hud_live.h` `hud_live_loading`; `launch.h`): the HUD's thread,
  the overlay's one writer, draws the segment (a quarter of the track, the focus colour,
  `launch_seg`: one linear sweep every 1.4 s) into the bar's box on the overlay, once per
  vblank period, from the turn the title's block is set up until its first frame record (its
  first picture), when the box is written transparent once. A title that reports no frames
  (the `titles.conf` test programs) gets no segment: nothing would take it away; the static
  launch screen stays until its own first flip. Not drawn while the Home menu's layer holds
  pixels.
- **Before the title runs** (2026-12-23, `docs/slow-drives.md`): while its drive answers (15 s at most) or
  the title open before it closes, `launch_scene` draws the same segment (`st.launch_ms`).
- **The HUD waits for the first picture** (`hud_live.h`, a change to the main track's file):
  before, it showed "--" as soon as the title's block was set up, and that was the frozen
  look. `hud_test` updated (LV_NODATA: nothing written) with a control (`HUD_LIVE_CTL_EARLY`).
- **CPU** (`make -C shell check`, all pass): `ui_layout_test` section 20 (46/46 controls): the
  bar's box, the sweep at points by hand, the launch screen with and without the title's
  slot (one backdrop quad, the icon alone in the image layer, no tab, hint or row, the track
  last), half faded over Home (every section quad halved, then the launch screen's), from its
  page within 4096 quads with the scrim kept; controls wrong-slot, fade-skipped. `hud_test`:
  the bar not before the block, written each period and equal to `launch_seg` (empty at the
  start, inside the track half a sweep later), not 1 ms later, cleared at the first record and
  never again, nothing outside its box; control the bar kept (`HUD_LIVE_CTL_LOAD_KEPT`).
- `--dump-launch K` dumps the focused title starting, faded in K of 2048 (the captures shown
  to the author: from Home half way, alone with and without art, from the page half way).
- Not in the prototype (`home.html`) yet and not measured against Edge: the positions are the
  page's, already measured; the bar is new.
- **Owed: the board** (kms, `launcher-library`): the fade, the launch screen, the segment
  moving until the first picture, gone with it; the HUD only after it; the line `[launch] the
  loading bar's segment on the overlay at (416, 564) 600x4`.

### The blur: the blurred backdrop (2026-11-18)

(Since 2026-11-19 the GPU makes the blurred picture and no blurred file is kept: "The blur on the
GPU", below. What follows is the first form.)

The first of "blur, particles with the shafts, motion". The author's choices (2026-11-18, asked
before building): the backdrop only (the glass stays flat: its `backdrop-filter` is a later step);
the blurred picture replaces the sharp one and its flat scrim (variant D's ground at 40 % is gone);
a second file on disk next to the sharp copy. Then, on captures with the real titles: the prototype's
64 px blur left the art "almost unrecognisable": of 8, 16, 24 and 32 px the author chose **8 px**;
and of four lighter variants (brightness / opacity .5 / .65, .5 / .9, .75 / .9, 1 / 1) **brightness
.75, opacity .9**. `shell/design/home.html`'s Aurora was changed to match (`--bg-filter: blur(8px)
brightness(.75) saturate(.8) hue-rotate(-12deg)`, `--art-opacity: .9`); Mono and Art-led keep theirs.

`launcher/backdrop.h` `backdrop_soft()`: the prototype's whole stack, once a title on the CPU, into
one opaque picture: `.bg`'s ground, `.bg img` framed in the 116 % box, blurred (Filter Effects 1:
the Gaussian approximated by the spec's three box blurs, on premultiplied colour, zero outside the
box), brightness, saturate and hue-rotate (the spec's matrices, each clamped), at opacity .9 over the
ground, then `.depth` and `.scrim` (CSS Images 3 gradients, premultiplied). The blur runs on a copy
made smaller so the deviation stays at least 4 px of it (a reduction of 2 at 1080 lines; at 4 the
boxes' whole-pixel sizes made 8 and 9 px the same picture). Each cache slot holds two frames (sharp,
blurred: the budget doubled to 128 MB so the slots stayed 8 / 6 / 3); the backdrop texture is 4
frames (w x 4h, 44 MB at 2560 x 1080). The Home, Library and Settings draw the blurred frame opaque
with nothing over it; the title page the sharp frame under its own scrim, as before. The copy on disk:
`<root>/user/appmeta/<id>/pic0.ariel-blurred` (magic `ARIELBB1`, the same header as the sharp one; the
look is in its pixels, so a change of the look changes the magic); each of the two files is checked
and written again on its own.

Cost, dev PC (ariel-dev, -O2, the three `pic0.png`, 3840 x 2160 to 2560 x 1080): the blur 375 to
560 ms a title, on the worker, on a title's first visit only (then the copy on disk). Not measured on
the board.

- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **44/44 controls**.
  New section 19: `back_look_aurora` against `home.html`'s Aurora text, `measure/backdrop.html`'s
  rules against `home.html`'s; `backdrop_soft()` of the synthetic `measure/backdrop-src.png` against
  Edge's capture of the same stack (`backdrop-1920.png`): within 6, mean 0.51 a channel (tolerance 8,
  0.65), and of the blur alone at full range (`blur.html`, `blur-1920.png`): within 10, mean 0.24
  (tolerance 12, 0.4). The tolerances are the measurement plus two levels (Skia's blur and the
  spec's boxes are two approximations of one Gaussian; the worst pixels on the picture's hard
  edges), not derived. Section 11 (the Home draws the blurred frame, the page the sharp one),
  14 (the cross-fade between blurred frames) and 15 (the blurred copy, damaged alone) updated.
  New controls, seen: radius-off (7 px for 8), hue-missing, soft-ignored; section 11's controls are
  now sharp-frame and scrim-kept. Fixed: since step (f) `ui_layout_test` printed 41/41 but exited 3
  (its return still counted 39); the count is one constant now (`NCONTROLS`).
- **Owed: the board**: offscreen and kms (`launcher-library`, `launcher-settings`, `shell-kms`):
  the first launch writes both copies (`[backdrop] ...: the copy (no copy) written, both, N MB`), the
  second reads them (`the copy 2560x1080 and its blur`); the blur's time on the board's CPU.
- **The board's first run (20261118-134607-shell-kms, interrupted)**: the blurred copies written
  for the three titles with a pic0 (1.2 to 2.0 MB, 27 to 47 ms), owned by the user; the blur 349 to
  359 ms on the board's CPU. On screen the backdrop was broken and showed the other title's art,
  and the frame check saw it (`[ERROR] frame 39: first wrong sample at (20, 20)`): the GPU's
  vertices still divided the texels by the old texture's height (2h) while the texture is 4h, so
  slot 0's blurred frame sampled slot 1's sharp one, squeezed. The CPU reference used the right
  height, which is why the PC's dumps (the CPU path) were right. Fixed: the vertices take the
  texture's own size (`u.bdesc`). Owed: the board again.

### The blur on the GPU (2026-11-19)

(Later the same day the four passes became two with one scratch copy of 16 bits, in a heap released while a
title runs: "The blur's scratch copy", below. What follows is the first form.)

The author's direction (2026-11-18, "CPU processes, GPU draws": what is not the CPU's job leaves it)
and choices (2026-11-19, asked before building): the GPU makes the blurred backdrop; the CPU keeps
the art's framing, now with the 116 % box's margin, so the blur reads real art past the screen's
edges as Edge's does; no blurred file on disk any more.

- **The CPU's part** (`launcher/backdrop.h` `backdrop_frame`): the pic0 framed as `.bg img` is, one
  area filter as before, but over the screen and the box's whole pixels beyond it (8 % of each side,
  rounded down: 2968 x 1252 at 2560 x 1080). Its centre is the old sharp picture byte for byte (the
  same source rectangles: `ui_layout_test` section 19, and the title page's dumps of the three titles
  equal the old ones exactly). The cache holds one frame a slot (14.9 MB at 2560 x 1080; the slots 8 /
  8 / 3 at 1920 / 2560 x 1080 / 3840 x 2160 within the same 128 MB). The copy on disk is that frame
  (`pic0.ariel-backdrop`, magic `ARIELBK2`: an `ARIELBK1` copy reads as unreadable and is written
  again); `pic0.ariel-blurred` is no longer read or written (a file left from before stays).
- **The GPU's part** (`shell/ui_blur_down.comp`, `ui_blur_line.comp`, `ui_blur_comp.comp`, ACO through
  `tools/shaderc`, each a table of three storage buffers: in, out, the parameters; `launcher/ui_gpu.h`
  `ui_gpu_init_blur`, `ui_gpu_record_blur`): four compute dispatches on the graphics ring, once a title,
  in the frame after its frame enters a slot of the texture, before anything samples it:
  1. down: the frame reduced 2 x 2 (the deviation kept at 4 px or more of the copy, as before),
     premultiplied floats;
  2. and 3. the spec's three box blurs as one 23-tap kernel (their convolution) along the rows, then the
     columns (the same as the three in turn wherever the screen sees: the kernel reaches 11 px of the copy,
     the margin is 43);
  4. compose: each screen pixel bilinear from the copy, unpremultiplied, brightness / saturate /
     hue-rotate (each clamped), opacity .9 over the ground, `.depth`, `.scrim`, into the slot's blurred
     picture in the texture.
  After each, the barrier RADV records between a compute write and a later shader read
  (`CS_PARTIAL_FLUSH`, then `ACQUIRE_MEM` with `GLV_INV | GL1_INV`: `radv_cmd_buffer.c`
  `RADV_CMD_FLAG_INV_VCACHE`, written by `gfx10_cs_emit_cache_flush`). Memory: two copies of floats
  (1484 x 626 x 16 B = 14.9 MB each at 2560 x 1080) and 432 B of parameters, made once. The texture is
  two slots of a frame and its blurred picture (`back_tex_w` x `back_tex_h`, 2968 x 4664 at 2560 x 1080,
  56 MB).
- **The reference** (`back_blur_ref`): the same four passes on the CPU in the same float operations; the
  `--dump` path draws it, the board judges the GPU against it. Against Edge (`ui_layout_test` section
  19, the old tolerances): the stack **within 5, mean 0.52** a channel (it was 6, 0.51), the blur alone
  **within 9, mean 0.26** (it was 10, 0.24). Against the old CPU picture, the three titles' Home at
  2560 x 1080: within 2, mean 0.02 to 0.03 (the box's fraction of a pixel and the float arithmetic).
- **The launcher**: the judge's texture copy (`bimg`) takes the GPU's blurred picture read back once a
  title after its frame (`[backdrop] slot N: blurred on the GPU in frame F (... read back for the judge
  in X ms)`); the frame check then judges the drawing of it, and `blur_test` judges the blur itself.
- **Cost on the CPU, dev PC** (2560 x 1080, the three `pic0.png`): the old path framed (215 to 238 ms)
  and blurred (350 to 356 ms) a title; now it frames once with the margin (306 to 342 ms) and the blur
  is the GPU's. The rest (reading, inflating) is unchanged.
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **76/76 controls**: section 19
  new checks (the frame's centre is `backdrop_cover`'s picture; the geometry at 1920 x 1080: the frame
  2226 x 1252, the copy 1113 x 626, the kernel 23 taps, symmetric, sum 1) and control
  **margin-shifted** (the centre read a pixel off) in place of soft-ignored (the blurred file is gone);
  sections 11, 13, 14, 15 and 20 on the new texture. `tools/shaderc` `make test`: the three blobs
  reproducible, LLVM decodes them.
- **Owed: the board.** Offscreen, gfx-ok (`tests/plans/shell.tests`): `blur-ctl-skip-across` (the pass
  along the rows left out: must be seen) and `blur` (`shell/blur_test`: the frame of
  `backdrop-src.png` in both slots, the four passes, each picture judged per byte against
  `back_blur_ref`, tolerance 1 (a last-bit difference of the GPU's float operations moves a byte only
  near a half level); nothing outside the pictures may change; the passes' time, submit to fence).
  Then kms (`launcher-library`): the `[backdrop] slot N: blurred on the GPU` lines, 0 wrong samples, the
  art as on the PC.

### The backdrop under the title page (2026-11-19)

Step (1b) of the title page's backdrop, the author's choice (2026-11-19, option (1)): the page's filter sweep of
the prototype, on top of step (1a)'s scratch copy.

- **Measured first** (`shell/design/measure/page-back.mjs`, `page-back-1920.txt`; `measure.ps1 -Script
  page-back.mjs`: the page opened, closed, opened and closed 200 ms in, paused every 10 ms). Edge interpolates
  the filter **function by function** (`blur(8px) brightness(.75) saturate(.8) hue-rotate(-12deg)` to
  `blur(0px) brightness(.9) saturate(1) hue-rotate(0deg)`), each at the same eased factor f of 420 ms as the
  opacities of `.scrim` (1 to 0), `#shafts` (.9 to .3) and `.pscrim` (0 to 1); the art's opacity (.9 to 1) at its
  own factor o of 520 ms. A close in the middle starts where the open stood; Edge also shortens its time (394 ms
  from 200 ms in).
- **The look of a frame** (`launcher/backdrop.h` `back_look_page`, `back_page_aurora`, `back_sweep`): the
  Home's look moved number by number toward the page's at f, the opacity at o, `.scrim` times 1 - f (a new
  `scrim_off` in `back_look`, carried in the parameters' existing `scrim` word); `.depth` stays. f = o = 0 is
  the Home's look exactly, f = o = 1 the page's: no blur (a reduction of 1, one tap), brightness .9, `.depth`, no
  `.scrim`.
- **The GPU makes it** (`launcher/ui_gpu.h` `ui_gpu_blur_look`; `launcher.c`): every frame in which the factors
  change, the two passes of each slot drawn run again at that frame's look into the slot's blurred picture (the
  geometry by push constants, the 432-byte parameters rewritten by the CPU before the submit: the launcher
  waits for each frame). No new texture: at the end of a close the picture is the Home's again. The page at rest
  now draws that picture (it drew the sharp frame at brightness 1 without `.depth`; the prototype has both).
  Under the sweep the blur runs at a reduction of 1, where the bilinear's weights are 0: pass 2 no longer reads
  a position weighted 0 (`ui_blur_comp.comp`, `back_blur_comp`: the same result, a quarter of the reads there).
- **Shafts, dust, `.pscrim`**: `shafts_opacity` takes f (.9 to .3). The page's shafts were at .27 before (.3 of
  .9); Edge measures .3, so that is fixed. The shafts' and the dust's scrim correction is 1 - f (a float, was a
  bool). The page's scrim rectangles are drawn on the page and while it closes, each alpha times f
  (`ui_list_fade`).
- **The judge**: the frame check reads the blurred picture back from VRAM once a picture **at rest** (the
  Home's or the page's: `[backdrop] slot N: blurred on the GPU in frame F at the page's f = 0|1 (... read back
  for the judge in X ms)`). The frames of the sweep (about 31 at 60 Hz) are not judged on the screen (11 MB a
  frame from VRAM); the end line counts them (`[backdrop] the page's sweep: N frames not judged ...`). The passes
  at the sweep's looks are judged offscreen by `blur_test --page F`.
- **Chosen by me, said to the author**: a change in the middle runs the whole time from where it stands (as the
  row's move; not Edge's shortened time). `.pscrim` faded rectangle by rectangle: where its two gradients
  overlap (the top-left corner), the alpha mid-sweep is up to f (1 - f) a1 a2 above the element's opacity (at most
  .10 at f = .5 in the corner); exact at rest. `launch_scene` (the launch screen) keeps the sharp frame at
  brightness 1, without `.depth`. Below a deviation of 2 px (the sweep's last ~25 %) the blur is still the three
  boxes; Skia uses a true Gaussian there. Not compared against Edge at an intermediate radius.
- **CPU** (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **80/80 controls**. Section 29 is
  new: home.html's `--page-filter` and transitions in its text; 53 + 53 steps against Edge, **each number within
  0.0000044 of its range** (tolerance 0.00001: Edge's 6 digits, its curve's solve); a close from the middle
  starts where the open stood; at f = o = 0 the Home's picture byte for byte; at rest the frame at .9 with
  `.depth` within 1; `.pscrim` at the factor. Controls **art-ms-off** (the opacity over 420 ms: 0.091),
  **scrim-stays** (1.0), **shafts-of-shafts** (the old .27: 0.05). Sections 10 and 15 (the scene, the page, the
  launch from the page) now expect the blurred picture on the page at rest. `tools/shaderc` `make update`: only `ui_blur_comp.bin` changed.
- **The board, offscreen, 2026-11-19** (gfx-ok, run by me with the board free, at the 2026-11-19 commit, 2560 x 1080;
  `tests/plans/shell.tests`, `blur_test --page F`). All PASS; each slot is every byte within 1 and nothing outside
  the pictures changed:
  - `blur-page-half` (f = 0.5, a 4 px blur; `20261119-125338-shell`): 5 bytes off by 1 a slot. The two passes
    take 4.8 / 4.2 ms.
  - `blur-page-rest` (f = 1, no blur; `20261119-125416-shell`): exact. 0.71 / 0.68 ms.
  - `blur-page-wide` (f = 0.02, a 7.84 px blur at a reduction of 1, the sweep's widest kernel;
    `20261119-125451-shell`): exact. **7.9 / 7.6 ms**, the sweep's slowest frame. Two slots in one frame would
    take about 15.5 ms of a 16.7 ms frame; whether the sweep drops frames is for the kms run.
- **The board, kms, 2026-11-19** (`launcher-library`, the author, `20261119-130201-shell-kms`): no sample wrong. Each slot's
  picture at f = 0 is read back for the judge in 80 to 87 ms. The run printed no picture made at f = 1 and was
  interrupted before its summary (no "the page's sweep" count, no fps).
- **Owed: the board, kms**: the page opened and closed with its readback at f = 1, the sweep's count and fps.

### The blur's scratch copy (2026-11-19)

Step (1a) of the title page's backdrop, the author's choice (2026-11-19, asked before building). The page's
filter sweeps the blur from 8 px to 0, and below 8 px of the screen the blur runs with no reduction, so the
scratch copies would grow to the frame's full size: 2 x 59.5 MB of floats at 2560 x 1080, held even under a
running title. The author asked for the correct, final form instead: the scratch memory made as small as the
screen needs, in one copy, and released while a title runs. This step changes no picture; the sweep itself is
step (1b).

- **Two passes, one copy** (`shell/ui_blur_across.comp`, `shell/ui_blur_comp.comp`; `launcher/backdrop.h`
  `back_blur_across`, `back_blur_comp`; `ui_blur_down` and `ui_blur_line` are gone). Pass 1 is the old down
  and across: each value sums the kernel over the frame's blocks. Pass 2 is the old columns and compose: each
  screen pixel sums the kernel down the copy at the four positions its bilinear reads. Every value is made by
  the old operations in the old order.
- **The copy is cut** (`back_geom_of`: `cx`, `cy`, `cw`, `ch`) to the reduced copy's columns the screen's
  pixels reach and to those rows plus the kernel's reach. The rest of the 116 % box's margin was never seen.
  It holds **16 bits a channel** (unorm, `v 65535 + 0.5` truncated, read as `q / 65535`, the same float
  operations on the CPU and the GPU).
- **Its size** (`back_scratch_bytes`) is the largest any deviation from the look's down to 0 needs: the step
  (1b) sweep, a reduction of 1 just under 8 px of the screen (d = 15, reach 21). That is 17.3 / 23.0 / 67.7 MB at
  1920 / 2560 x 1080 and 3840 x 2160. The first form held 2 x 15 MB at 2560 x 1080 and would have needed 2 x 59.5
  for the sweep. At rest (1920 x 1080) the copy is 961 x 564 from (76, 31) of the reduced copy.
- **Its own heap** (`launcher/ui_gpu.h` `ui_gpu_blur_scratch_off` / `_on`). The SDK's heaps never free a
  sub-allocation (`sdk/include/ariel/heap.h`: the console model), so the copy lives in a VRAM heap of its own,
  `blur-scratch`. The launcher destroys it (back to the kernel) just before a title runs in front and makes it
  again when the launcher draws, pointing the two passes' tables at its new address:
  `[backdrop] the blur's scratch copy made again (N MB)`. If it cannot be made, a blur waits for it, tried
  once a frame (the slot keeps its old picture on the screen and in the judge's copy alike). The main `vram`
  heap no longer holds any copy.
- **CPU** (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **77/77 controls**. Section 19
  is new: the copy's place and size at 1920 x 1080 and the bytes at the three screens, each against a value
  computed by hand. The picture with the 16 bits against the same passes with the copy kept in floats is
  **within 1, 300 of 8 294 400 bytes off by 1**. The tolerance of 1 holds because a value moves by at most
  1 / 131 070 a channel, so only a value that close to a half level rounds the other way. The float form is
  the first form's four passes **byte for byte** at 1920 x 1080 and 2560 x 1080: a scratch program built
  against HEAD's `backdrop.h` and the new one, `cmp` equal. Against Edge the numbers are unchanged: the stack
  within 5, mean 0.52; the blur alone within 9, mean 0.26. New control **crop-short**: the copy's first and
  last r rows left unmade, 48 193 bytes beyond 1, seen. `tools/shaderc` `make test`: both blobs reproducible,
  LLVM decodes them; 13 and 14 user SGPRs (the limit is 16).
- **The CPU's reference costs more**: 1.8 s a title on the dev PC (the columns are summed at four positions a
  pixel). It is only the `--dump` path's picture and `blur_test`'s judge; the launcher's blur is the GPU's.
- **The board, 2026-11-19, offscreen** (gfx-ok, run remotely with the author near the board, 2560 x 1080).
  - First runs at the 2026-11-19 commit (`20261119-104152-shell`, `20261119-104226-shell`), both PASS:
    - `blur-ctl-skip-across`: the control was seen, with 7 553 043 bytes beyond the tolerance in each slot.
    - `blur`: in each slot, 1 byte off by 1 and none beyond; nothing outside the pictures changed.
    - The scratch copy is 1282 x 564 from (101, 31), 23 008 024 B. The two passes take **5.9 ms** from submit to
      fence.
  - What those runs did not prove: the kernel gave the remade heap **the same address** (0x104400000), so the
    tables were never repointed to a new one. `blur_test` now holds the freed address with a 2 MiB heap while
    the copy is made again; the same address is an error, exit 1.
  - Runs again (`20261119-104331-shell`, `20261119-104403-shell`), both PASS: the copy remade at 0x104600000,
    slot 1 still within 1 (1 byte off by 1), the control seen.
- **The board, kms, 2026-11-19** (`launcher-library`, the author, `20261119-130201-shell-kms`): two titles (the
  apps Hc and Hb) launched and returned; `[backdrop] the blur's scratch copy made again (23.0 MB)` each time, no sample wrong.

### Step (i): the Home menu over a title, in Settings' grammar (2026-11-19)

The stand-in in `launcher/home_menu_draw.h` (the UI track's file; `DESIGN.md` "Home menu") is replaced by the
prototype's `.hmenu` (`design/home.html ?run=1&hmenu=1`, `hmLayout()`). The rules, the HUD's thread and the
overlay are the system track's and do not change. The head, the rail and the panel's source line below are
2026-11-19's: "The Home menu's groups" (2026-12-29) has what is drawn now. The menu is still drawn on the CPU (`launcher/canvas.h`), into
the overlay plane over the title's own picture: the title keeps running under the veil.

- **The layout**: Settings' three columns at Settings' own sizes. The `SET_*` constants moved from
  `launcher/home.h` to `launcher/layout.h`, so `settings_scene` and the menu draw with the same numbers.
  - The veil: deep at 72 % over the whole screen.
  - The wordmark at (96, 52), baked on the CPU with `launcher/brand.h` (4 x 4 samples) on each drawing, and the
    title's name at (268, 56) in Body, cut to 1180 px.
  - The rail holds one category, "This title", current. The system has only the M3 actions, so Sound,
    Controller, User and Power are not shown (the author's choice, 2026-11-19).
  - The rows from (520, 176), 720 x 72, radius 18, glass, 8 apart: Resume, Performance HUD (its level as the
    value), Close title ("Asks first", 24 px further). The focused row is in the focus colour with the ring
    (4 px, 6 px out).
  - The question replaces the rows: "Close <name>?" in Title at (548, 182), then Keep playing and Close title
    from y 244.
  - The panel at (1288, 176), 536 x 640, radius 28, glass with a 1 px line edge: the row's name, what it does,
    and the source line ("Set by the SDK and the launcher").
  - The hint row at y 964: Back, then the confirm action (Resume, Change, Select; in the question Keep playing
    or Close), with the launcher's prompts.
- **The contract gains `fam`** (`home_menu_draw(c, m, th, fam, now)`): the pad's family for the hints' labels
  (removed 2026-12-22 with the families: `home_menu_draw(c, m, th, now)`).
  `launcher.c` kept it in `g_fam` from the loop's `st.fam`, and `hud_live.h` took it under its mutex
  (`hud_live_fam_set`, copied with the menu); both went with it.
- **My choices, shown to the author** (the previews approved, 2026-11-19: "Isso ficou ótimo"):
  - The Performance HUD row's note and the verb "Change" are mine; the prototype has no such row.
- **Not drawn yet**:
  - the status pill and the time played;
  - the panel's picture of the title (the HUD's thread has no title art);
  - the Home hint (no Home glyph in the launcher yet);
  - the glass's blur;
  - the 260 ms opening (the menu switches at once, as with reduced motion).
- **Measured in Edge** (157.0.4341.60; `design/measure/hmenu.mjs` into `hmenu-1920.txt`, run by `measure.ps1
  -Script hmenu.mjs -Query "?input=pad&run=1&hmenu=1"`). Four states: the rows on Resume, the rows on Close
  title, the question on Keep playing, the question on Close title. For each: the boxes of the wordmark, the
  name, the category, every row, the question, the panel, its heading, note, dot and source, and each hint's
  prompt and verb (with its width unkerned). The screenshots `hmenu-1920.png` and `hmenu-ask-1920.png` go
  beside it for comparison, local only: they show game covers and are not in the repository.
- **CPU** (`make -C shell check`): **all pass**. `menu_test` judges the drawing against the measurements
  (`against_prototype`):
  - Every box and every text's line box is exact (Edge prints 1/64 px to two decimals; tolerance 0.01). The
    prototype's four rows are checked against the rule, and the drawing's three rows against the same rule.
  - The hints' verbs match. Each prompt's x is within the glyphs to its right x 0.53 px (`ui_layout_test`'s
    `ADV_TOL`: the atlas's whole-pixel advances) plus the kerning.
  - Pixels inside and just outside each box: the fills, the ring, the veil between row and ring, the panel's
    edge, the dot, the prompts' discs. Each matches the tokens composed over the veil within 1 / 255 a blend;
    the largest difference was 1.
  - Control: every measured box moved 8 px down is seen in all four states.
  - `menu_test --png DIR` writes previews over a stand-in picture (1920 and 2560 x 1080). `hud_test` (the HUD
    composed under the menu, every pixel against the drawing) still passes.
- **The board**: not run yet. On screen: `home-menu` (`tests/plans/shell-kms.tests`, kms, run by the author).

### The boot screen, (g1): the mark at rest and the fade to Home (2026-11-19)

Step (g) of the initial series (`DESIGN.md` "Boot"), split in two because it was too large for one session:
(g1), this step, is the screen with the lockup at rest and its fade to Home; (g2) is the moon's orbit on the GPU.
The author's scope: no reduced-motion path (it is polish) and no first run (that is (h)).

- **Measured in Edge** (157.0.4341.60; `design/measure/boot.mjs` into `boot-1920.txt`, run by `measure.ps1
  -Script boot.mjs`):
  - The lockup's box is at (684.4609, 340), 551.0781 x 360. The layer is `rgb(2, 10, 16)` (`deep-trench`).
  - The boot goes off by itself 2007.8 ms after `startBoot`: the orbit's 250 ms wait, 1.3 s, then 450 ms.
  - The layer's opacity goes 1 -> 0 over 400 ms with `--ease`, sampled every 10 ms.
  - A key 500 ms in ends it 0.7 ms later, with the same fade.
- **The coverage reference**: `design/measure/boot.html` holds the same markup on black, the ink in red and the
  moon in green, so each shape's coverage is its own channel. `brand.ps1 -Page boot` captures it into
  `boot-1920.png`.
- **`launcher/boot.h`** holds the lockup's paths verbatim: the orbit at 3.5, the stem and letters at 5.5, the
  moon. `launcher/brand.h` `brand_flatten_of` now flattens any list of paths. The lockup is baked as the
  wordmark is (4 x 4 samples), but **composed**: deep-trench, the ink over it, the moon over that, opaque. It sits
  in the image atlas right of the first row's tiles (`library.h` `lib_boot_xy`): 552 x 360 px at 1080 lines.
- **One layer over everything** (`launcher/boot_scene.h` `boot_scene`; `home.h` `scene_boot`). The lockup's box
  and four deep rectangles around it sample the box's corner texel, which the bake checks is deep alone. None of
  them overlap, so fading each part by the same alpha gives exactly the prototype's `.boot` opacity over the
  composed Home. The launcher records this list last, as draw 6 (`UI_GPU_MAX_DRAWS` 7), from the image atlas.
- **The time** (`boot_alpha`, `state.boot_a` in k / 2048):
  - The launcher's first frame is the boot, opaque. The prototype also fades the layer in over 300 ms, over a
    Home that is already there; the console has no picture before its first one.
  - While the boot is opaque, nothing is drawn under it: no Home, no shafts, no dust.
  - At 2000 ms, or at the first button or Home press, the 400 ms fade starts.
  - No press reaches the menus during the boot. The buttons pressed do nothing until they are released.
  - `--auto` waits until the boot is gone. `--no-boot` starts on Home. `--dump-boot K` dumps the layer at
    K / 2048.
  - The launcher prints `[boot] the fade to Home starts N ms in (by itself | a press)` and `[boot] gone N ms in`.
  - Frame 0's every-pixel check now judges the boot screen, not Home.
- **CPU** (`make -C shell check`): **all pass**. `ui_layout_test` has 0 failures and **84/84 controls**.
  Section 30 is new:
  - The paths, box, strokes and times are checked in `home.html`'s text, and the paths in `boot.html`.
  - The box is within 0.012 px of Edge's (tolerance 0.02: Edge's width in 1/64 px and its scale from it).
  - The ink against Edge: area within 0.25 %, the largest pixel **95/255 against 96**. That is section 6's
    tolerance, which is not derived, and this is close to it. The moon: 0.07 %, 27/255.
  - The 4 x 4 bake is within 32 of 16 x 16 (tolerance 41). Nothing of Edge's falls outside the baked pixels.
  - The fade's 41 steps are within 0.00024 of Edge's (tolerance 0.5 / 2048 plus section 27's).
  - The scene, alone and at half, at 1920 and 2560 x 1080: five parts covering every pixel once, nothing under
    the boot alone.
  - Controls seen: **boot-orbit-wide** (the orbit at 5.5, area 21 % off), **boot-right** (one pixel right, 2739
    pixels beyond), **boot-fade-in-ms** (300 ms) and **boot-linear** (no `--ease`).
  - `ui_cpu_test`'s atlas size now includes the lockup.
- **The board, offscreen, 2026-11-19** (gfx-ok, run by me with the board free; working tree on the 2026-11-19 commit, 2560 x
  1080). `ui_test --boot K` draws the layer over its images with `ui_img_fs` and judges every pixel; new cases in
  `tests/plans/shell.tests`. All PASS:
  - `ui-boot` (2048; `20261119-121625-shell`): 0 beyond the tolerance, 0 off by 1.
  - `ui-boot-half` (1024): 0 beyond; up to 520 772 pixels off by 1, the half alpha's rounding, within the
    tolerance of 1.
  - `ui-ctl-boot-uv-off`: the control was seen, 51 269 pixels beyond, the largest 199.
  - `ui` itself is unchanged: 0 beyond.
- **The board, kms, 2026-11-19** (`launcher-library`, the author, `20261119-130201-shell-kms`; approved: "Testado e
  aprovado"): frame 0, the boot, every pixel judged, 0 wrong; `[boot] the fade to Home starts 2000 ms in (by
  itself)`, `[boot] gone 2387 ms in: Home`; no wrong sample after it. The run was interrupted before its summary
  (exit 130). A press during the boot is not in this log.

### Step (f): Settings with real values only (2026-11-18)

The author's choices (2026-11-18, asked before drawing): Settings is reached from the bar (the
third tab; the status pill past it stays U7d's); five categories, Display, Sound, Controllers,
Performance and System, every row a value the system has; everything read-only (no place on disk
keeps a setting yet); no Restart / Power off (the system's, not the launcher's). The prototype's
Appearance (theme, reduce motion), Users and Language are not drawn: the launcher has none of them.

- The rows (`launcher/settings.h`, `settings_build`, pure): Display: Output (the connector as the
  kernel names it, libdrm `drmModeGetConnectorTypeName` and the type's index, "DP-1"), Mode (the
  mode driven, "2560 × 1080 · 60 Hz"), Interface area (16:9, centred: the design). Sound: Output
  (titles.conf's `audio =` device), Format (48 kHz · stereo · 16-bit), Navigation sound (on unless
  `--audio mute | off`). Controllers: Pad 1 (`EVIOCGNAME`), Button labels (the family the hints
  use; the row removed 2026-12-22), Repeat (400 ms, then every 120 ms). Performance: HUD over titles
  (the level a title starts with: `--hud`, or the Home menu's choice). System: Software
  (Development build), Graphics (libdrm's marketing name and the active CUs), Processor
  (`/proc/cpuinfo` model name and the online threads), Memory (`sysinfo` total and
  `AMDGPU_INFO_MEMORY`'s VRAM heap "for graphics"), Base system (`/etc/os-release` PRETTY_NAME and
  `uname` release). Storage (since 2026-11-21, `DESIGN.md` "Storage"): Console storage (`statvfs` of
  the titles' folder) and one row per USB drive at `/mnt/usb0..7` (`/proc/mounts`, the types usb-mount
  mounts: exfat, vfat, ntfs3; "USB drive N · exFAT"), the value "303 GB free" (`set_gb_short`, as
  home.html `gb()`), NTFS "Read only". Each row's note and source ("Read
  from the board", "Set by the SDK and the launcher", "Set by the design", the prototype's words).
  The board's facts are read once at the start (`[settings] ...` in the log); pad 0's name, the
  labels and the HUD's level with every poll (a change of text bumps `state.set_gen`, so the
  reference is built again). A dump has no display, GPU or pad: those rows say None, Not known,
  Not opened, Not connected.
- The screen (`home.h` `set_pos`, `settings_scene`): the rail at x 96 from y 176, 380 wide, each
  category 68 tall (14 px padding, Body), 8 apart: the current one in `line` and ink, focused (the
  rail has the focus) in the focus colour and the ground's ink, the others dim with no fill. The
  rows at x 520 from y 176, 720 x 72, 8 apart, radius 18: glass (at 70 % while the rail has the
  focus, `.srows.unfocused`), the label at 28 px, the value right-aligned 28 px from the end in dim
  (cut to what the label leaves); the focused row in the focus colour, its text in the ground's,
  the ring 6 px outside it (4 px, outer radius 28: Chromium grows an outline's radius by its offset
  and width). The preview at (1288, 176), 536 x 640, glass with a 1 px `line` edge, radius 28: the
  row's label (Title) at 1 + 32 px in, its note (Label, dim, 8 px under, wrapped in 470 px), the
  source at the foot (a 12 px dot, mint for the board, ink for the SDK and the design, then the
  words, Label dim, 28 px from the foot). Flat glass; the preview's drawings (the miniature Home,
  the monitor's geometry, the pad, the chip) are not drawn yet. Hints: Back and Select on the
  rail, Back alone on the rows (ok on a fact does nothing); the prototype's Sections hint has no
  shoulder glyph yet. No category has more than nine rows, so no scrolling and no edge fades.
- The shapes (`page_shapes.h`, the second row): the rows' disc (d 36), the focused row's ring (d 56,
  4 thick), the source's dot (d 12) and Storage's bar's ends (d 16).
- Storage's panel (2026-11-21; `home.h` `set_store_layout`, `set_bar_part`; `settings.h` `set_store_make`):
  under the note (28 px), the bar 472 x 16 (the `line` track; the titles' part in ink, the other
  files' in dim, each CSS's `toFixed(2)` % cut to Chromium's 1/64 px layout unit; a part inside an end
  is the baked end cut to it), the key 16 px under it (dot, 10 px, word, 28 px apart), the facts 32 px
  under the key (Total, Titles "N titles, X GB", Other files, Free, File system, rows 36 + 10). The
  titles: the library's games whose folder is on the storage (by the text of its link, no `stat`:
  `docs/slow-drives.md`); their sizes are counted while Storage is shown, one `dirsize` walk at a time ("N titles,
  counting" and "Counting" until done). Other files = total - free (`f_bavail`) - titles: the system,
  saves and, on the console, the blocks kept for root. The drives and the console's space are read
  again once a second.
- A storage's titles (2026-11-21; `home.h` `set_list_*`, `set_row_draw`; `settings.h` `set_list_build`): a
  storage's row carries the chevron (22 px, 12 px after the value; `page_shapes.h` `chev-r`) and Select;
  ok opens its titles in place of the rows: the storage's label as a question's line (Title, 60 tall),
  then its games as rows, the largest first (sizes not known after, then by name), the size as the
  value; "No titles on this storage" (dim, glass at 55 %) when none. The list scrolls the focused row
  into view (the prototype's `max(0, foot + 10 - 788)`), clipped to the rows' box (166 to 954) and
  faded past its ends (6 % / 12 %, `ui_mask`). Up / down move, the ends stop, left and Back return,
  ok does nothing yet (Delete is a later step); hints Back alone. The panel: the title's name
  (wrapped), "Plays from here." (NTFS: "... cannot be deleted here."), its 192 px cover (a new atlas
  card, `LIB_CARD_STORE`, +147 KB a title at 1080 in the atlas's VRAM), Size and Plays from. The focus
  follows the title when a size arrives; a library reload closes the list. `--dump-slist N` dumps it.
  Edge: `measure/stlist.mjs` -> `stlist-1920.txt` (the rows' chevrons; the console's, USB drive 1's,
  NTFS's and the empty FAT32's lists); `ui_layout_test` section 33 (51 checks; controls list-moved,
  list-unsorted; the scroll and the navigation by hand).
  Edge: `measure/store.mjs` -> `store-1920.txt` (four states: console ext4, exFAT, NTFS, FAT32);
  `ui_layout_test` section 32 (35 checks; controls storage-moved, storage-swapped).
- Options on the title page (2026-11-21; `home.h` `page_menu_draw`, `page_ask_draw`, `pask_layout`,
  `nav_options`; `settings.h` `set_opts`, `set_ask_make`, `set_why`): a game's page gets the round Options
  button between Play and Information (`page_shapes.h` `dots`; a titles.conf entry has no storage, so no
  Options, and Information stays beside Play). Ok opens the menu (glass 600 wide, its foot at 628,
  `menu`, `menu-edge`, `menu-it`) with the storage actions only (the prototype's title settings are
  illustrative: the system has none): "Move to USB drive" (dim, "No USB drive", without one) and
  "Delete" on the console, "Copy to console storage" on a drive; up / down skip what cannot run.
  Ok on an action asks its question in the action row's place (the facts, the row and the ring
  hidden): the question (Title), the sizes (Label, dim), Keep (focused) and the answers as Settings'
  rows 740 wide, one that cannot run dim with why: "Read only" (NTFS), "A file is over 4 GB" (FAT,
  the largest file's length now counted by `dirsize.h` with the size), "Not enough space", and while
  the size is counted "Counting" ("Size counting" in the sizes). Ok on any row or Back closes it: the
  answers start nothing until `main`'s `ariel-copy` (`sdk/PROPOSAL-title-copy.md` step 1). The
  folder's size is counted when the menu opens. Flat for now: the menu's blur, shadow and 160 ms
  opening are polish. `--dump-opt menu|move|delete|copy [--dump-asel N]` dumps it.
  Edge: `measure/tpask.mjs` -> `tpask-1920.txt` (Favorite hidden and the menu cut to the storage
  actions, as the launcher draws them: the row, three menus, three questions); `ui_layout_test`
  section 34 (73 checks; controls options-moved, options-no-fat; the navigation by hand).
- The navigation (`ui_nav`, `nav_settings`): the bar reaches Settings (Right from Library, R1);
  Down, ok or back from its tab enter the rail; on the rail Up / Down change the category (its
  first row), Right or ok enter the rows, Up from the first category and back go to the bar; on the
  rows Up / Down move, Left and back go to the rail, Up from the first row goes to the bar. The
  backdrop stays the Home's focused title's (the prototype's Settings shows its first title's).
  `--dump-tab settings [--dump-scat N] [--dump-srow N]` dumps it (the rail focused unless a row is
  given).

- Edge: `measure.mjs` shows the prototype's Display with the focus on the rail, then on its first
  row: `elem scat1`, `srow0label`, `srow0value`, `sph`, `spnote`, `spsrc`, `box scat0`, `scat1`,
  `srow0`, `srow1`, `sprev`, `spsrcdot`. The earlier lines of `home-1920.txt` are unchanged.
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **41/41 controls**.
  Section 18: 21 rules read in the prototype; the six boxes exactly, the texts' pens within 0.5
  (the rail's span top not judged: an inline span's top is its font's content area), the value's
  right end at 1212; 16 rows from facts by hand and from none, every note within the panel;
  Settings' navigation, 23 steps; the scene at 2560 x 1080 with the rail and with a row focused.
  Section 12's navigation, 58 steps (Settings now reachable). New controls, seen: row-kept (the
  rail's moves keeping the row), ring-on-rail (the rail's scene draws no ring).
- **Owed: the board**: offscreen (`shell.tests`) and on screen (`shell-kms.tests`
  `launcher-settings`): the board's own values.

### Step (e2): the title page's Information (2026-11-18)

The author's choices (2026-11-18, asked before drawing): the sheet shows only what the system
knows of a title: its Title ID and Version (`param.json`'s `titleId` and `contentVersion`), its
size on disk and its folder (the prototype's play time, last played, favourite, source, command
and art are not recorded); no footer line; the page opens with Play focused, every time.

- The action row (`home.h` `page_pos`, `page_scene`): Information's column 28 px right of Play
  (`.tp-acts` gap), as wide as its label (at least 96), the 72 px round button centred in it (whole
  pixels), the 30 px "i" (a circle of radius 9, the stem and the dot, stroke 2) centred in the
  button, the label "Information" (Label) 10 px under it. The focused button takes the focus
  colour, its icon and text the ground's, the ring 10 px outside it (round on Information); the
  other is strong glass with a 1 px `line` edge, its icon and text in ink, Information's label
  dim. The ok hint reads Play, or Select on Information (`ACT_HINT`).
- The sheet (`sheet_pos`, `sheet_rows`, `sheet_scene`): strong glass with a 1 px `line` edge,
  680 wide, 48 px from the right, top and foot of the stage (x 1192, 984 tall), radius 28, flat
  (no blur, no shadow: later steps); inside 1 + 48 px: "Information" (Headline), the name (Label,
  dim, 8 px below), then 40 px below the rows Title ID, Version, Size on disk, Folder: each key
  Label dim, the value Body ink 2 px under it, 22 px to the next (a 100 px pitch); the folder
  wrapped after a '/' in at most two lines (the last cut); "Counting..." until the size is in; a
  titles.conf entry shows "None". The Back hint at the sheet's foot (44 px up). While it is open
  the status pill and the page's hint row (both under it in the prototype, blurred) are not drawn,
  and the facts stop 48 px short of it.
- The size (`launcher/dirsize.h`): what `du -s -B1` reports, the blocks of the folder's files and
  folders (`st_blocks` x 512), a hard link once, links not followed (the folder resolved first: a
  registered app is a link), other file systems not entered; walked on a detached thread the first
  time the sheet opens on a title, kept with the title until the library is read again; the
  launcher logs `[info] <folder>: N bytes on disk in M files (T ms)`. Shown in decimal units, one
  decimal (`12.2 GB`).
- The shapes (`page_shapes.h`): a second row under the first in the atlas (one row no longer fits
  the tile): the 1 px edge's ends (d 72), the "i", the sheet's disc (d 56, its quarters the
  corners) and its 1 px edge. Two Play ends side by side are the round button.
- The navigation (`ui_nav`): on the page left / right move between Play and Information, ok runs
  the focused one (Information opens the sheet), back closes the page; with the sheet open ok
  and back close it, nothing else moves. `--dump-info focus | open` dumps the page with
  Information focused, or its sheet open (the size counted first).

- Edge: `measure.mjs` hides Favorite and Options (the launcher has neither), focuses Information
  and opens the sheet: `elem tpinfolabel`, `sheettitle`, `sheetname`, `sheetdt0`, `sheetdd0`,
  `sheetdt1`, `sheetback`, `box tpinfo`, `tpinfoicon`, `tpinforing`, `tpsheet`, `sheetprompt`.
  The earlier lines of `home-1920.txt` are unchanged.
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **39/39 controls**.
  Section 17: 19 rules read in the prototype; the button at Edge's but for its x (ours 421,
  Edge's 420.203: it holds Play's text width, within Play's and the label's text tolerances), its
  icon, ring and label, the sheet's box, title, name, rows and Back exactly; the new shapes at
  points by hand, the icon's area at 16 x 16 205.37 px against 205.28; tile 2 holds both rows; six
  sizes' text, the rows of a titles.conf entry and of a game, a path's wrap, `contentVersion` at
  the top level only; a folder's size through a link = `lstat`'s blocks with a hard link once; the
  scene at 2560 x 1080 with Information focused and with the sheet open. Section 12's navigation,
  54 steps. Section 16's shapes check covers the new kinds (4 x 4 against 16 x 16). New controls,
  seen: info-skipped (ok on the page always playing), links-twice (every name summed), sheet-status
  (the closed sheet's scene draws the status pill).
- **Owed: the board**: offscreen (`shell.tests`) and on screen (`shell-kms.tests`
  `launcher-library`): Information, the sheet, the size against `du -s -B1` of the same folder.

### Step (e1): the title page with Play (2026-11-17)

The author's choices (2026-11-17, asked before drawing): the title's `icon0` and its name where the
prototype has a logo (a PS5 title carries no separate logo the launcher reads); Play and
Information as the actions, Information and its sheet a step of their own, (e2); the bottom button
on a Library cover opens the page, the right button closes it; a plain cut, the un-blur and the
rise wait for the motion step. Home's bottom button plays at once, as the prototype's `confirm()`
(the author on the board, 2026-11-17: the page from Home was wrong; the PS5's Home starts a game
from its tile, recalled, no source read).

- The page (`home.h` `page_pos`, `page_scene`): the tabs give way to the crumb ("Library", Body,
  dim, after the 24 px arrow at x 360, y 64); the logo box 600 x 200 at (96, 300): the icon, a
  200 px card with its corners cut, at the box's foot, the name (Headline, ink) 28 px right of it
  in up to three lines of the box's width (372 px), the last line box ending at y 500; with no
  icon the name alone in the box's 600 px. The facts (Label, ink, y 548, the Home's text). Play:
  the 72 px pill at (96, 640), its padding 64 / 80, the 26 px triangle and "Play" (Title) 16 px
  apart, always focused (only one action): the focus fill, the ground's ink, the ring 10 px
  outside it (4 px). The hints Back and Play. The wordmark and the status pill stay.
- The scrim (`page_scrim`): the prototype's `.pscrim` in place of the flat 40 % ground: the
  ground from the left (.88 at 0, .50 at 38 %, 0 from 66 % of the window) over one from the top
  (.45 to 0 at 18 %) and the foot (0 at 66 % to .92), each a run of screen lines or columns of
  one alpha, the gradient at the pixel's centre.
- The shapes (`launcher/page_shapes.h`, baked into the atlas under the pill ends, `lib_ps_xy`):
  the Play pill's ends (d 72), the ring's (d 92, 4 thick), the crumb's chevron (stroke 2.5, round)
  and the Play triangle, each from the prototype's SVG, 4 x 4 samples a pixel. Kept apart from
  `pill.h`, whose kinds are checked one for one against Edge's `pill.html`.
- The atlas: a fifth square a title, the page's 200 px icon (`LIB_CARD_PAGE`); at 1080 lines and
  32 titles it is 4176 x 4639 (about 77 MB; 66 MB before).
- The navigation: on the page the directions and the shoulders do nothing, ok is `NAV_PLAY`, back
  closes it; a title started from it returns to the grid with its cover focused (the page
  closed, so the end notice draws where it always has). `--dump-page` (with `--dump-tab library`)
  dumps the page.

- Edge: `measure.mjs` opens the page on the Library's first title (the rise's transition off):
  `elem crumb`, `tpfacts`, `tpplay`, `box crumbicon`, `tplogo`, `tpplay`, `tpplayicon`, `tpring`.
  The earlier lines of `home-1920.txt` are unchanged.
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **36/36 controls**.
  Section 16: 23 rules read in the prototype; the crumb, the logo box, the facts' top, Play's
  text, icon, pill and ring at Edge's (tops, baselines and fixed boxes exactly; Play 254 wide,
  Edge's 253, within the text's 2.13); the shapes 4 x 4 against 16 x 16 at most 24/255
  (tolerance 41), the triangle's area at 16 x 16 110.53 px against 110.03; the scrim at 8 points
  by hand; the scene at 2560 x 1080 with and without an icon: every line and column of the scrim
  at the gradient, no flat scrim, the text at its pens, the icon's quad, no tab. Section 12's
  navigation, 41 steps (ok on a cover opens the page, the page ignores the directions and the
  shoulders, plays, closes; Home's ok plays). New controls, seen: page-skipped (ok always
  playing), shapes-moved, scrim-flipped, page-tabs (the closed scene draws the tabs).
- The board offscreen (2026-11-17, run `20261117-231624-shell`, deployed `g5a25557-dirty`, this
  step's code; the page then also opened from Home): `tests/plans/shell.tests` **all pass**
  (`library-dump` with the five card sizes, atlas 4176 x 1174 for 8 titles). On screen the
  author saw the page open from Home and asked for the Library only (fixed above). **Owed: the
  board**, `shell-kms.tests` `launcher-library` with the fixed rule, run twice (also the
  backdrop's copy, (c)); the author chose to go on and run it later.

### Step (d): the Library as a grid, and the bar's focus (2026-11-17)

The author's choices (2026-11-17, asked before drawing): six square covers a row, 268 x 268 (the
prototype's column width, so `6 x 268 + 5 x 24 = 1728`, the content width exactly), each the
title's `icon0` as the Home's cards; the toolbar of filters a step of its own (it needs play data
the launcher does not keep); L1 / R1 and up to the bar to reach the Library; the prototype's lift
and dim, and the focused title's `pic0` as the backdrop. The prototype changed with it (`.lc`
268 x 268, `.lring` 299 x 299 at 15 px out; the 2:3 sample art is cut to the square there only).

- The grid (`home.h` `grid_box`, `library_scene`): the covers from the left margin, `GRID_PITCH`
  292 apart, the focused row at y 264 (the window `.gridwrap`, y 240 to 860; since the scroll,
  "The Library's grid scrolls a row", clipped to 240..824; since "The grid window's mask", faded
  in over 240..260 and out over 740..860). While the grid
  has the focus, the focused cover lifts: 279 x 279 (`scale(1.04)` of 268 is 278.72, to the nearest
  pixel; 5 px out a side), its art the atlas's own 279 px copy; the ring 10 px outside it
  (299 x 299); the others at brightness .82. With the focus on the bar none (`.lgrid.unfocused`).
  An empty cover has the title's name at its foot (Title, 24 px in).
- The foot scrim: the ground, its alpha the gradient at each screen line's centre (0 at y 740,
  .92 from y 842); above the second row's foot (y 824) in the text layer, over the covers, and
  under it in the solid layer, so the hint's prompts (images) stay above it as in the prototype.
- The name (Headline, y 836) and the facts (Label, 6 px under the name's line box); the empty
  Library's "No titles yet" (Headline, y 320) and its line (Body, dim, 16 px under).
- The atlas: each title's slot holds four squares in a row (`enum lib_card`: Home's 256 and 384,
  the Library's 268 and 279). At 1080 lines and 32 titles it is 3573 x 4639 (about 66 MB; 34 MB
  before).
- The navigation (`home.h` `ui_nav`, pure, tested on the CPU): the prototype's `move()`,
  `barMove()`, `enterContent()`, `switchSection()`, `back()` and `libMove()`; L1 / R1 switch the
  section (`ARIEL_PAD_BUTTON_L1` / `R1`), the right button (`CIRCLE`) is back. Differences, until
  their steps: Settings not reachable, no toolbar (up from the top row and back go to the bar),
  the bottom button on a cover runs the title (the title page is step (e); the hint says "Play",
  the prototype's "Open"), Home's row wraps at its ends as before. `launcher.c` `nav_update`
  now reads four directions and the presses of the bottom, right and shoulder buttons.
- `--dump-tab home | library` and `--dump-zone content | bar` (with `--dump-sel N`).

- Edge: `measure.mjs` measures the first eight covers and the ring with the focus on the first
  title and on the eighth (scrolled), each cover's filter, the window, the scrim, the name and the
  facts (`box l0card0`.. `l7ring`, `gridwrap`, `footscrim`, `elem libname`, `libfacts`).
- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **22/22 controls**.
  Section 12: 34 rules read in the prototype; 20 boxes equal Edge's, the covers not lifted and
  the ring exactly, the lifted one within 0.64 px (tolerance 1: Edge's 278.72 at 5.36 out against
  our whole pixels); the name's and facts' baselines (882, 927) Edge's; the scene with 14 titles,
  the focus on the eighth: rows 1 and 2 drawn, each cover one quad of its art at its box, the ring
  from nine parts = the ring baked whole (0 pixels); the scrim's 1080 lines = the gradient; with the
  bar focused no cover lifted, ringed or dimmed, the Library's tab in the focus colour with its
  text in ground, and Home's ring hidden; the empty Library's text; 36 navigation steps worked out
  by hand from the prototype's rules. New controls, seen: the focused cover not lifted (both beyond
  1 px of Edge's), a scrim flat at .92 from y 740 (102 lines differ), a grid that runs past the
  row's end (differs).
- The board offscreen (2026-11-17, after the backdrop's fix, run `20261117-191933-shell`):
  `tests/plans/shell.tests` **all pass** (the five GPU controls, `ui`, `library-dump` with the
  four card sizes, atlas 3573 x 1174 for 6 titles); `shell-pad.tests` `pad-device` pass (bus 3
  2345:e02f, xpad, "Generic X-Box pad"). On screen: `shell-kms.tests` `launcher-library` (new: the
  Home's row and `pic0`, the bar's focus, L1 / R1, the grid), run by the author.

### Step (c2): `pic0` as the Home's backdrop (2026-11-17)

Behind the row, the focused title's `sce_sys/pic0.png` (the PS5's wide key art, 3840 x 2160 in
every title seen; observed by the author on the PS5: "the pic0 is placed in the background").
`launcher/backdrop.h`: the prototype's framing (`.bg img`, `inset: -8%`, so `object-fit: cover` into
a box 116 % of the window, centred, cut to the window: `backdrop_cover()`, the area filter from a
source rectangle), drawn opaque over the whole window, then one flat rectangle of ground at 40 %.
A title without `pic0.png` (ProsperoStore has only `.dds`; the titles.conf programs have no folder)
shows the ground, no art invented.

The brightness is the author's (variant D of four shown, 2026-11-17). The prototype's numbers
(`--bg-filter` brightness(.5), `--art-opacity` .42, the `.scrim` gradient whose mean over the height
is 54.95 %) leave 9 % of the art's light, which is right for a blurred art and read as "extremely
dark" sharp. Not drawn: the blur, saturate and hue-rotate (no filters), the `.depth` gradient (no
gradients), the 520 ms cross-fade (the motion step). The art is sharp until the blur's step, against
`DESIGN.md`'s "Don't show the full-screen backdrop art sharp" (written down there as interim).

The cost, measured on the dev PC (ariel-dev, -O2, the three `pic0.png` of `private/games`): reading
2.7 to 19.5 MB 25 to 194 ms, inflating 205 to 329 ms, the area filter to 1920 x 1080 118 to 132 ms
(to 3840 x 2160 356 to 417 ms). Too slow for a frame, so one worker thread (`backdrop_worker`) reads
only the focused title's, the newest request winning, and the screen keeps the backdrop it has until
the new one is ready (the prototype's `#bgA` / `#bgB`). Memory: the decoded `pic0` (33 MB) while the
worker runs and two screen-sized copies (8.3 MB each at 1080 lines). Every title's read at the scan
would hold one a title (265 MB at 1080 lines for 32).

The GPU: a second linear RGBA8 texture the screen's size with its own PS table for the image PS
(`ui_gpu_init_back`, `UI_SRC_BACK`), written between frames (the launcher waits for each frame);
the frame's draws are the backdrop, the solid rectangles (the scrim first), the images, the text.
The reference is built again when the backdrop changes (`state.has_back`, `state.back`); a library
read again drops it until asked again. `--dump` reads the focused title's at once.

- CPU (`make -C shell check`): **all pass**. `ui_layout_test` 0 failures, **19/19 controls**.
  Section 11: the framing equals `png_cover()` into the 116 % box drawn whole and cropped, pixel for
  pixel (the width deciding and the height deciding); the scene draws one backdrop quad over the
  window and the scrim as the first solid rectangle; the composite equals the sum by hand within 0
  (tolerance 2: one 8-bit rounding a blend); without a backdrop nothing is behind the row;
  `backdrop_load()` reads a `pic0.png` the test writes, and nothing for a folder without one; the
  worker hands over the newest request only. New controls, seen: the framing with no inset (12444
  pixels off), no scrim (99 off), the art at half its light (77 off), an older answer finished and
  waiting when the newer request came (not handed).
- The board: not run. The offscreen plan and the author's kms are owed.

### Power: restart and power off (2026-11-22, step (a))

Asked by the author on 2026-11-22 as a release blocker: until now only the physical button or SSH
turned the board off. The design is `DESIGN.md` "Power"; this is what was built and how it was
checked. Step (b) is the same two rows in Settings, step (c) a new image and the board.

- **The rules, `launcher/power.h`** (no drawing): closed; the menu (Restart, Power off; Restart
  focused); the question of one of them, the safe answer focused; sent. `power_nav()` takes one
  input and returns `POWER_EV_ACT` only from the question's action row. `ui_nav()` gives the menu
  every input while it is open and returns `NAV_POWER` for the launcher.
- **The guard, `power_guard()`**: PID 1 is signalled only when it is ArielOS's init: the image's
  version file is there (`/etc/arielos-version`, `os/br2-external/board/arielos/rootfs-overlay`)
  and `/proc/1/exe` reads `/init` (the image's PID 1 is the C program at `/init`,
  `sdk/PROPOSAL-boot-to-launcher.md` 1A; proc(5): the link names the executed command's path).
  On Bazzite PID 1 is systemd, never signalled; a link that cannot be read (not root) refuses.
  The launcher reads it once for the menu's look (`[power] ...` in its log, with what it read) and
  `power_do()` checks it again at the moment of sending.
- **The action, `power_do()`**: the contract of ArielOS's PID 1
  (`sdk/PROPOSAL-boot-to-launcher.md` point 5; `os/init/init.c` header item 5): `kill(1, SIGUSR2)`
  powers off, `kill(1, SIGTERM)` restarts; PID 1 stops the launcher first, which ends its title.
  Refused or failed: the menu closes and `[error] power: ...` is logged.
- **The button and the menu, `launcher/home.h`**: `bar_pos` puts the button in the corner and the
  pill `UI_PWR_GAP` to its left (`layout.h`); `bar_draw` draws it with the status pill's two ends
  (a 48 px disc) and the icon `PS_POWER` (`page_shapes.h`, baked in the atlas as the other
  shapes); `state.pwr_on` is the bar's focus on it (right from Settings' tab, with or without
  titles), `state.pwr` the menu, `state.pwr_can` the guard's answer. `pwr_layout` and
  `power_scene` lay out and draw the menu with the shapes of Options' menu (`PS_MENU`,
  `PS_MENU_EDGE`, `PS_MENU_IT`); nothing new on the GPU: the same three lists.
- **Under the menu, `launcher/ui.h` `ui_cut`**: the three lists draw rectangles, then images, then
  text, so a menu's glass cannot simply go over a section's images and text. `power_scene` first
  cuts every quad of the section out of the menu's box (a quad the box crosses becomes the up to
  four parts outside it, each sampling the texels it did), then draws the menu: under the glass
  only the backdrop shows. Flat glass has no blur to soften what would show through; the proper
  overlay (its own lists, the blur) is polish.
  Since 2026-12-23 Options' menu (`page_menu_draw`) and the GPU clock's list (`gcr_list_draw`) cut the same
  way, only the page's own quads (`ui_cut_from`: the title page's scrim stays whole under Options' glass). Options
  opened before the page's rise ends: `ui_still` first puts the rising quads where they are that frame, since a
  moving quad is cut whole. The clock's list had nothing under it already (the rows below are not drawn, their
  edge would show above the list). `ui_layout_test` 35b, pixel by pixel: 24 scenes of Options (a
  title with the frame-rate cap alone among them) and 4 of the clock's list, 4 controls, one of them the scrim
  cut with the page (126 in the whole test); its `--png DIR` draws both menus.
- **The prototype** (`design/home.html`): `.pwr`, `#status { right: 152px }`, `#pmenu`, `pm`,
  `PM`, `PMASK`, `pmLayout()`; the bar's focus index 4; `?pwr=focus|menu|restart|off|sent-restart|
  sent-off`, `&psel=0|1`, `&pcan=0`. Measured in Edge: `measure/pwr.mjs` -> `pwr-1920.txt` (10
  states, the clock held at 21:40) and `pwr-1920.png` (not versioned: it may show covers from
  `private/covers`); `home-1920.txt`'s two status lines moved 56
  px left (the whole file measured again: nothing else changed).
- **Dumps** (no input, nothing sent): `--dump-power focus|menu|restart|off|sent-restart|sent-off`,
  `--dump-psel N` (the focused item or row), `--dump-pcan 0` (the items off, as on Bazzite).

CPU (`make -C shell check`, green 2026-11-22):
- `power_test`: the rules step by step; every sequence of up to 7 inputs from the open menu
  (21 844 sequences: an action only from the question's action row, in three inputs at least,
  never by the confirm button alone, at most once; none when the system cannot be signalled); the
  guard against a made-up system (a directory with the version file and a link standing for
  `/proc/1/exe`: `/init` accepted; systemd's path, no version file, `/init (deleted)`,
  `/sbin/init`, no link refused, `kill` never called); the signals through a recording `kill`
  (no real signal is sent by the test); the words. Controls, each seen: `POWER_CTL_NO_ASK`,
  `POWER_CTL_ASK_ON_ACT`, `POWER_CTL_OFF_RUNS`, `POWER_CTL_NO_GUARD` (systemd as PID 1 gets the
  signal), `POWER_CTL_SWAPPED`.
- `ui_layout_test` section 35: 131 checks against Edge and the scene over the 10 states (the
  pill's, the button's, the icon's, the menu's and each item's boxes exactly; the question's lines
  equal, the same wrap; baselines; the focus; the off items' value), 16 rules and words read in
  the prototype, `ui_cut` on made-up quads against every pixel of a 96 x 96 field, the navigation
  by hand. Controls: `power-old-corner`, `power-ask-on-act`, `power-uncut`, `power-menu-moved`;
  `NCONTROLS` 98. Section 8's composed bar keeps the reference page's pill at the right margin
  (`pill.html` was not captured again: the colours are judged there); the navigation table gained
  the button's steps.
- The prototype's own tests (local, `.impeccable/review/tests`): `u7dtest` updated for the button
  past the pill, 28 pass; `usertest` 2 and `pagetest` 1 fail the same on the commit before this
  one (not this step's); `modetest` 1 as before.

Not judged here: the look on the board (kms), and three facts only the image can show: that
`/proc/1/exe` reads `/init` there, that Power off leaves the file systems clean, and where Restart
lands (the firmware's order; on the author's board Bazzite).

#### Step (b), 2026-11-22: the same two rows in Settings

The author's "the same in Settings" (`DESIGN.md` "Power", Settings > Power). No new rule and no
new word for the question: the rows stand for the power menu's two items and `power_nav()` answers.

- **The category, `launcher/settings.h`**: `settings_build` ends with "Power" (`SET_CATS` 7,
  `settings.power_cat`), its rows `power_label[]` in `power_act`'s order, source `SET_SRC_SYSTEM`
  ("Done by ArielOS"). `sys_facts.power_can` is the guard's answer as the launcher read it: off,
  the rows' value is `POWER_NOT_HERE` and their note `SET_PW_NOT_HERE`. `set_power_panel` gives
  the panel's heading and note for the question's focused answer, and once sent.
- **The rules, `launcher/home.h` `nav_settings`**: `state.spw` is a second `struct power`, closed
  but while Settings asks (`POWER_ASK`) and once its signal went (`POWER_SENT`). Ok on a row puts
  it at `POWER_MENU` on that item and gives `power_nav()` the ok, so the question opens as the
  menu's does, the safe answer focused; under the question `power_nav()` takes up / down, back
  and ok, and both ways back (`POWER_MENU`, `POWER_CLOSED`) become the rows again, the focus on
  the row asked about. `ui_nav` gives the question every input (left, right and the shoulders:
  none) and returns `NAV_POWER` from its action row; the launcher sends whichever of `pwr` and
  `spw` is at `POWER_SENT` through the same `power_do()`. Where the system cannot be signalled
  the rail does not hand the focus to the rows.
- **The layout and the scene**: `set_pw_layout` wraps the question in Title to the rows' text
  width (664 px at 1080) from `SET_ROWS_Y + SET_SQ_PAD_TOP`, the two answers as Settings rows
  under it; `settings_scene` draws it in the rows' place, the rows' chevron (`PS_CHEV_R`), the off
  look (dim label and value, no chevron), the panel, and the hints (Back and the focused answer's
  word; none once sent; Back alone where the rows are off). Nothing new on the GPU.
- **The prototype** (`design/home.html`): the category `Power` (its two illustrative rows left
  System), `SPW` (the panel's words), `set.pw`, `SRC.system`; `?sec=settings&cat=7[&srow=0|1]`,
  `&spw=restart|off|sent-restart|sent-off`, `&psel=0|1`, `&pcan=0`. Measured in Edge:
  `measure/spw.mjs` -> `spw-1920.txt` (12 states) and `spw-1920.png` (not versioned, as
  `pwr-1920.png`).
- **Dumps**: `--dump-tab settings --dump-scat 8 [--dump-srow 0|1]`,
  `--dump-spw restart|off|sent-restart|sent-off [--dump-psel 1]`, `--dump-pcan 0` (the rows off).
  A dump now draws Restart and Power off as on ArielOS unless `--dump-pcan 0` says otherwise (the
  machine it runs on is not one); the launcher itself still asks the guard.

CPU (`make -C shell check`, green 2026-11-22): `ui_layout_test` section 36, 166 checks against Edge
and the scene over the 12 states (the rows' and the answers' boxes exactly, the labels, the
chevron or the off value, the question's lines equal with the same wrap, the panel's heading, note
and source line, which hints show and the confirm hint's word; in the scene each text at its pen,
no row under the question, the hint row's verbs where `hint_row` puts them) and the navigation by
hand. Controls, each seen: `spw-moved` (Edge's boxes 8 px down), `spw-ask-on-act`
(`POWER_CTL_ASK_ON_ACT` through `ui_nav` against Edge's question), `spw-no-ask`
(`POWER_CTL_NO_ASK`) and `spw-off-runs` (`POWER_CTL_OFF_RUNS`) against the navigation by hand;
`NCONTROLS` 102. Section 12's tables and Settings' navigation steps gained the seventh category.
The prototype's own tests (local): `settest` updated for the category (43 pass); `usertest` 2,
`pagetest` 1 and `modetest` 1 fail as before this step.

Not judged: colours and the rows' fills against Edge's pixels (the boxes, texts and states are;
the fills are the ones Settings' rows already use), the hint row's boxes against Edge (only which
hints show and their words), and nothing on the board: this step did not run there.
- **Owed: the board** (step (c), a new image and `ariel-update`): the `[power]` line at the
  launcher's start says PID 1 is ArielOS's init; Power off from the pad turns the board off and
  the next boot's log shows no dirty file system; Restart restarts.

### `--seconds 0`: no end (2026-11-19, `sdk/PROPOSAL-boot-to-launcher.md` 2A)

The form PID 1 starts on the image: `./shell/ariel_launcher --seconds 0` runs until `SIGTERM` /
`SIGINT` (the `[cfg]` line says `0 s (no end: until SIGTERM)`). Any other value is unchanged: the
menu's time, 30 s by default, at most 3600, the titles' time not counted. The rule is
`launcher/run_end.h`: "no end" is `UINT64_MAX`, and a title's time is added to the end with a
saturating add, because the plain add (`t_end += title time`) would wrap "no end" to an end a
couple of minutes into the clock and quit the menu right after a title.

CPU (`make -C shell check`): `run_end_test` 7 checks (0 accepted and no end, kept after a title;
30, 3600, 0.5 accepted, the end and its move; -1, 3600.5, NaN refused) plus its control (the plain
add on no end gives a past end at the next frame after a 120 s title; the saturating one does not);
`ariel_launcher --seconds 0 --dump` accepted, `--seconds -1 --dump` refused. Control of the
argument check: the launcher before the change refused `--seconds 0 --dump` (exit 1), seen
2026-11-19. Not run on the board (the board sees it with the proposal's step 6).

What the launcher tells PID 1 of its start (`launcher/on_screen.h`, 2026-12-27; what PID 1 does with it:
`os/README/boot-system.md`, "A start on trial"): its pid in `/run/ariel/launcher-shown` once its first flip
was delivered, exit status 20 when every connector says disconnected (PID 1 starts it again every 3 s), and 21 when the
display refuses the picture scaled to a mode too small for it unscaled, and only that (below). `on_screen_test` 13 checks, on a made-up card; not run
on the board.

### The picture on any screen mode (2026-12-27, `sdk/PROPOSAL-display-plane.md`, amendment 1)

Before, the covers were made for 2560x1080 before the display was opened, and a screen whose grid is not 1080
lines (4K, 1440p, 720p; 0.1.0 too) got no launcher. Now the display is opened first, its mode is kept, and
`launcher/picture.h` gives the picture's size: 1080 design lines at the mode's aspect. Everything is made for the
picture (covers, buffers, backdrop, blur); the primary plane scales it to the mode.

| Mode | Picture | On the screen |
|---|---|---|
| 2560x1080, 1920x1080, 1920x1200 | the mode's own size | 1:1, as before |
| 3840x2160 / 2560x1440 / 1280x720 | 1920x1080 | 2x / 1.33x / 0.67x |
| 3440x1440 | 2580x1080 | 1.33x |
| 2560x1600 | 1920x1200 | 1.33x |

- **The log:** `[screen] the mode WxH kept; the picture WxH, scaled by the plane | 1:1`.
- **The display refuses the scaling:** `[warn]`, and the picture is shown unscaled in the middle of the mode; on a mode
  smaller than the picture, `[error]` and exit status 21 if the display's check (`DRM_MODE_ATOMIC_TEST_ONLY`) refuses the
  scaled modeset and takes the same one with the picture cut to the mode, 1:1; else 1, a failure of the system.
- **`--size WxH` without `--dump`** draws that picture instead, scaled to the mode: how the scaling is tried on a
  1080-line monitor (`tests/plans/shell-kms.tests`, `picture-up`, `picture-down`).
- **Over a title** the overlay plane is the mode's size and is not scaled. Places and boxes follow the mode; text is
  drawn one font pixel per screen pixel, so at 3840x2160 it is half as tall as at 1080 lines, and at 1280x720 it is
  1.5 times too large for its boxes (from `canvas.h` `cv_text` and `home_menu_draw.h` `hmd_s`; how it looks is not
  judged). The launch bar's moving segment is mapped to where the plane shows the bar (`picture_box`).
- **`frame`** (`launcher/pad_ctl.h`) gives the picture, not the scaled screen, and leaves the overlay out when scaled.

CPU: `picture_test` 15 checks, 4 of them controls: `sdk/src/display.c` itself, its commits taken by a made-up display;
16 modes by table, 17 888 swept (640x480 to 7680x4320), degenerate ones; the launcher of before fails at 4K, 1440p and
720p. On the board, 2026-12-28 (image 70b9014, 2560x1080 monitor; the author): 1280x540
shown 2x and 3840x1620 shown at 2/3 filled the screen, steady; with the first, Cube was started and ended twice, it and the
launcher full screen each time. The text did not fit at 1280x540, as expected: no screen gets that picture. **Not seen: a 4K, 1440p or 720p screen.**

### `ariel_copy`: a title copied, moved or deleted (2026-11-22, `sdk/PROPOSAL-title-copy.md` step 1a)

The system's helper behind the title page's Options and Settings > Storage (proposal 2A): a
separate program the launcher starts, one at a time. The launcher only starts it, reads its lines
and signals it; the files, the drive's write window and the cleanup are the helper's.

```
ariel_copy [--root R] [--usb-write P] [--ext1-write E] copy   <title folder> console|usb<N>|ext1
ariel_copy [--root R] [--usb-write P] [--ext1-write E] move   <title folder> console|usb<N>|ext1
ariel_copy [--root R] [--usb-write P] [--ext1-write E] delete <title folder>
ariel_copy [--root R] nested <title folder>
ariel_copy [--root R] [--usb-write P] [--ext1-write E] [--image-mount M] [--pkg-check C] [--passcode W] [--to <mount>:<file system>] [--is <file>] install <image or package file> console|usb<N>|ext1
ariel_copy [--root R] [--usb-write P] [--image-mount M] --is <mount>:<inode>:<size>:<seconds>.<nanoseconds> delete-package <file>
ariel_copy [--root R] [--usb-write P] [--ext1-write E] sweep
```

- **Where things are:** console storage is `R/user/app`, drive N `R/mnt/usb<N>` (R: `--root`,
  else `$ARIEL_ROOT`, else `/`). The title folder may be given by its link in `/user/app`: it is
  resolved, and the storage it is on found from the resolved path.
- **The target's name** is the title's `titleId` (`sce_sys/param.json`, the launcher's own parser
  `launcher/param.h`), whatever the source folder is called; on a drive, at its top level.
- **`install`** (since 2026-12-28, `sdk/PROPOSAL-pkg-install.md` P4a-3): an exFAT disk image with a title, from a
  drive's top folder or `R/data/pkg` (else `outside`), installed whole: `<titleId>/app.exfat` and the files directly in its
  `sce_sys`. Same staging, checks, flushes, cancel and end as a copy; the source is kept, and may be on the target's own
  storage. `app.exfat` stands for `eboot.bin` wherever this program and the launcher look for one
  (`launcher/title_exe.h`). What is around it: `os/README/storage/disk-images.md`.
- **`delete-package`** (since 2026-12-29, `sdk/CONTRACT-package-installer.md` section 5): the `*.pkg` or `*.exfat` file directly in a
  drive's top folder or in `R/data/pkg`; what was installed from it stays. `--is` is the file the question was on: another one there, or none, ends
  `changed`; its drive gone or another, `source-gone`; NTFS and a read-only device, `read-only`; any other path, a link or a folder, `usage`.
  `install` takes the same `--is` (since 2026-12-30; the launcher gives it): compared before a byte is read, and a disk image's again once mounted.
- **`install` of a package** (since 2026-12-29, P4c): the same with a community `.pkg`, PS4 or PS5, kept whole as `app.pkg`.
  In a folder with more than one of them the order is `eboot.bin`, `app.pkg`, `app.exfat`. This program is root and
  never looks inside a package: `pkg-check` (`system/pkg_check.c`) does, with no rights. It opens both of the package's images before
  anything is written, gives the files directly in `sce_sys` (the image's, then the container's; a PS4 title gets a
  `param.json` made from its `param.sfo`), checks each 64 KiB block of the image against its digest from the memory the copy
  goes through, and at the end opens the copy, which must have the same digests and metadata. A PS4 image's superblock (it
  has its own digest) and the blocks no file uses have none and are not checked, nor are bytes outside the image that no one reads.
  A PS4 title is listed with `lib_title.ps4` set and its start is refused with "Ariel cannot run PS4 titles yet", in the launcher's notice.
- **`--passcode`** (32 ASCII characters, `install` only): tried when the community's own does not open the package, and then
  kept beside it as `app.passcode`, mode 0600 (a FAT or exFAT drive keeps no modes). **`pkg-mount` does not read it yet**,
  so such a title is installed and its start is refused (`encrypted-image`). It is an argument, so any process of the system can
  read it (`/proc/<pid>/cmdline`) while the copy runs: a community passcode guards nothing of the user's, but do not give it another secret.
- **`pkg-check` is not trusted** (since 2026-12-29): a package could have taken it over. Refused, with `io 0 pkg-check stopped` and the reason in
  `why`: a name that is not a plain one or that comes twice (case ignored, as a drive does), more than 256 files, a file of `sce_sys` over 32 MiB. The
  sums of the sizes stop at 2^63 - 1 and never wrap, for every operation. Its stderr is kept in memory, 64 KiB at most, and printed like a
  helper's: control characters as `?`, its last line in `why` when it failed.
- **`--to`** (`install` only, since 2026-12-29): the very drive it was asked for, by its mount (`usb-write`'s remount keeps it) or, for `ext1`, which
  its helper mounts anew, by its file system (`statfs` `f_fsid`; both as `launcher/place.h` reads them; 0: not compared). Compared once the target's folder is open,
  once its drive is, and right before the swap. Another drive there, or none, ends `target-gone`: nothing is written on it.
- **The target's folder is opened once** (since 2026-12-29, every operation that writes one) and all that is made, renamed or removed there goes by that
  descriptor, so a drive changed in its slot while a copy is paused gets none of it. It is closed before the drive's `end`.
- **How it copies:** into `.copy-<titleId>` on the target (the library and the scanner skip names
  starting with `.`), each file's length compared with the source's right after it is written
  (`fstat`), then one `rename` to the final name. On console storage a link of that name (the title
  registered from a drive) is removed first; any other name already there is refused. `copy`
  keeps the source, `move` deletes it after the target's drive is read only again.
- **How it flushes** (since 2026-12-03, `sdk/PROPOSAL-title-copy.md` Amendment 1, C1A and C2A; it
  was one `fsync` per file): no `fsync` per file; a `syncfs` of the target, through the staging
  folder's descriptor opened once when the copy starts, each 64 MiB written (`FLUSH_BYTES`, the
  budget measured on the board), counted after every 1 MiB chunk so inside a large file too, and
  one more before the swap. Opened once, the descriptor reports a write-back error from any moment of the copy
  (`fs/sync.c:149-166`, `fs/open.c:914`, Linux 6.18.62). A failing `syncfs` ends `io <errno> sync`
  (the staging removed, the drive closed). A file's error no longer names the file. A drive
  (`usb<N>`) also gets one `fsync` of the staging folder after the final `syncfs`, before the swap:
  FAT's and exFAT's `syncfs` sends no device cache flush, their directory `fsync` does
  (`fs/fat/file.c:199`, `fs/exfat/file.c:587`); a failure ends `io <errno> fsync`. The staging
  folder's descriptor is closed first on every way out, before the cleanup and the helper's `end`
  (held open it would keep the drive's read-only remount or `ext1`'s unmount busy).
- **The SSD's copy becomes the installed one** (since 2026-12-03, Amendment 2, step 2b): a copy or
  move onto `ext1` that ends `ok` points `R/user/app/<titleId>` at `R/mnt/ext1/<titleId>` when that
  name is absent or a link (to anything); a real folder there (a console copy) is left alone. A move
  points it **before** its source is deleted (2026-12-11): from a drive, the link first, then the
  source's links and files; from console storage (the source is `R/user/app/<titleId>` itself), the
  folder renamed aside, the link made, the folder removed. The link is made as
  `.copy-<titleId>.link` beside it and renamed over the name (`rename(2)` replaces the link itself),
  so the name never goes missing. On a copy a failure there does not fail the copy, which stands: it
  is said on stderr (`ariel_copy: the link user/app/<titleId> not pointed at ext1: <why>`) and the end
  stays `end ok`. On a move it stops the move before anything is deleted: `end io <errno> link
  user/app/<titleId> (the source kept)` (the console folder renamed back; the copy stays on the SSD;
  version 1 of the protocol unchanged).
- **How it deletes** (by descriptor since 2026-12-23): the folder is renamed to `.copy-<token>.del`
  (16 random hex digits, so a title's name of any length deletes), then the links in `/user/app` that lead
  to it go, then the files; a power loss never leaves half a title under its name, and a rename that fails
  leaves the title in the library. On a drive and on `ext1` that name is made in the storage's top folder,
  on console storage beside the title. The folder and its parent are opened name by name with
  `O_NOFOLLOW` and must be the inodes seen before the checks (else `io 116`, or `io 20` for a link on the
  way, nothing touched). Every tree the program removes (this one, a staging folder, a leftover, a move's
  source) goes by `openat` / `unlinkat`, never through a link, onto another device or onto another mount of
  the same one (`statx` `STATX_MNT_ID`), with at most 24 levels open (a deeper folder is moved up first).
- **The records** (since 2026-12-23): before a staging folder or a delete's rename, a link
  `/user/app/.copy.rec-<token>` is made and synced; its text (never followed) says what is made and where.
  A move's also names its copy: target, `titleId`, files and bytes. Without room for that record a move stops
  with the source kept (`io 28 record`).
  A staging folder keeps its name and has the empty folder `.copy-<token>.mark` beside it until the
  swap. The record goes once the rest is gone and synced. With console storage too full for a record a
  delete goes on without one (said on stderr).
- **What a delete takes** (since 2026-12-23, the author: any user content can be removed after a
  confirmation, which is the launcher's; `docs/DECISIONS.md`):
  - **The title's places:** a direct child of `/user/app`, and every place the registration takes a
    title from, read by the registration's own reader (`launcher/register.h` `reg_config`): the 29
    default roots, whatever the configuration, and the `scanpath` roots of `config.ini`, one folder
    down (two for the configured roots with `scan_depth=2`, but never inside a title), and the folders
    of `manual.lst`. A dot name is no place, and no link below `/data`, `/mnt/usb<N>` or `/mnt/ext1`
    is followed to get to one.
  - **The evidence.** In a place, the folder's files must say it is a title: an `eboot.bin` and a `sce_sys`
    folder. One of the two is enough directly in `/user/app`, directly in a `homebrew` or `etaHEN/games` folder
    of `/data`, a drive or `ext1`, and for a `manual.lst` folder, but never a `sce_sys` with a `param.sfo` and no
    `param.json` (a save). Its `param.json` may be missing or damaged: the first line then has `-` for the
    `titleId`. Else it ends `not-a-title`. Elsewhere on a drive or on `ext1`, at any depth, it needs an
    `eboot.bin` and a readable `titleId`.
  - **A link in `/user/app`** (any name but a dot name) is evidence and place at once: what it leads to on
    console storage, under `/data`, on a drive or on `ext1` can be deleted, except what "Never" below names. A
    title that holds other games, or is itself a registration root, needs `--with-nested`: the launcher passes it for
    a delete whose question named them ("Delete on every storage" below), not for a move, which is refused.
  - **Other games inside** (since the third review, 2026-12-23: a delete never removes a game the confirmation did
    not name): a folder inside, at any depth, with both an `eboot.bin` and a `sce_sys` folder stops a delete and a
    move before anything is touched, `nested <the first one>`. `--with-nested N` says the user was told of N of
    them: they go with the title, and more than N still stop it. A folder with only one of the two, and one of
    `manual.lst` that is not both, is the title's content and goes with it.
  - **A registration root that is itself a title** (a game unzipped straight into `/mnt/usb0/homebrew`, which a link
    in `/user/app` leads to): all the folder holds would go, so without that option it is refused, `scan-root
    <path>`; with it (N may be 0) it goes. The registration drops the title, and links it again when the folder
    comes back (`reg_usb_test`).
  - **`nested <title folder>`** is what a question needs before it: read only, no lock, no drive opened. It is refused
    as the delete would be (`outside`, `outside holds`, `outside system`, `not-a-title`, `unsupported`); else it
    prints `root <path>` when the folder is a registration root, one `nested <titleId or -> <path>` line for each
    game inside (64 at most; `-`: no readable `titleId`, the folder's name is the path's last), and `end ok <lines
    printed> <games found>`. The second number is the N to give back.
  - **Whatever it contains:** links, pipes and devices inside are removed themselves, never what a
    link leads to. They are not counted in `total`. `copy` and `move` still refuse such a folder.
  - **The same place** (since the second review, 2026-12-23): whether a folder is a root, is in one or holds
    another is asked by device and inode, going up the parents with both folders held open, never by
    comparing the paths' text. FAT and exFAT ignore case and `realpath` keeps the caller's spelling, so
    `/mnt/usb0/Homebrew` is the root `/mnt/usb0/homebrew`. Their inode numbers are made up when an inode is
    read and stay while it is in memory (`fs/fat/inode.c:600-608`, `fs/exfat/inode.c:680-688`, an open folder
    holding its parents, `fs/dcache.c:1779`, Linux 6.18.62). If a link of `/user/app` or a root cannot be
    followed (a drive that fails), the delete ends `io`, nothing touched.
  - **Never**, `--with-nested` or not: anything outside the places (`outside`); a storage's top folder,
    `/user/app`, `/data`, `/data/homebrew` and `/data/etaHEN/games`, even when a link in `/user/app` leads to one, and
    a folder that is, holds or is in `/data/shadowmount` (`outside system <path>`); a folder that holds a
    registration root, that is one and is no title of the library, or that holds a folder a link in `/user/app` leads
    to, which is deleted by itself first (`outside holds <path>`); a folder that is or holds a mount point
    (`unsupported <path>`, read from `/proc/self/mounts`, so a bind mount of the same file system too). Each is refused
    before anything is touched, the links in `/user/app` included. A move is refused for the same reasons, since it
    deletes its source.
  - `copy` and `move` of a title under `/data` are refused (`outside`, nothing written), as before.
- **A drive is written only inside `P <N> begin` ... `P <N> end`** (`--usb-write`, default
  `/usr/lib/arielos/usb-write`, the image's helper, step 1b); every way out calls `end`. NTFS is
  never written (`read-only`).
- **`ext1`, the board's SSD** (the PS5's M.2 expansion SSD path, since 2026-11-25,
  `sdk/PROPOSAL-nvme-games.md` Amendment 1, step 3b): read at `R/mnt/ext1` (always read only),
  written only at `R/run/ariel/ext1-rw`, which exists between `E begin` and `E end`
  (`--ext1-write`, default `/usr/lib/arielos/ext1-write`, the image's helper: Bazzite's
  `home/ariel` bound there read-write, then the copied folders given to Bazzite's user and the
  volume read only again; `os/README/storage/ssd.md`, "Copying a game onto the SSD"). For a copy onto
  it the helper is opened before the free space is read (the folder does not exist before). A
  title on it is moved or deleted through the same path. A helper that refuses gives
  `end io 0 ext1-write begin: exit <code>`, its reason on stderr (a log to replay: boot Bazzite
  once). The protocol's lines are unchanged (version 1); `ext1` is a new target word.
- **Only data and permission bits are copied:** no owner, no extended attribute (so no
  `btrfs.*` property reaches the SSD).
- **`sweep`** finishes what an interrupted run left (the launcher runs it at its start), and takes only
  what is known to be this program's:
  - a move's source set aside, by its record: removed only when its copy is found on the target (a drive in
    any slot) and whole (every file left of the source there with its length, and at least the files and
    bytes copied), and, onto `ext1`, after the link in `/user/app` is made. Else the source gets its name back,
    and a drive's its link when `/user/app/<titleId>` is free. With part of the source removed already, or its
    name taken, it waits with its record. Both are said on stderr;
  - what a record names: a delete's folder, with the links its title still has in `/user/app`, and a
    staging folder with its mark. The token is on the storage, so a drive is known in any slot and whenever
    it comes back (its record waits; those of drives that are not here are said in one line a sweep, and never
    expire), and a root since dropped from `config.ini` does not matter;
  - from the versions before the records: a real folder `.copy-<title id>` or `.copy-<title id>.del` (the
    exact `AAAA00000` form) that is empty, or has an `eboot.bin` or a `sce_sys` and no other `titleId`, in a
    storage's top folder (`.del` also in the registration roots of a drive and of `ext1`), and
    `/user/app/.copy-<id>.link` when it leads to `/mnt/ext1/<id>`.

  Any other `.copy-*` in those folders is left and named on stderr: a user's, a drive's cut on another
  console, or an old leftover with only a title's data folders. One that cannot be removed does not stop
  the others; the end is then `io <errno> sweep <path>`, the first. Never through a link. A copy clears its
  own staging name first by the same rule; if a folder not known to be ours has it, the staging folder is
  `.copy-<token>`.
- **Signals:** `SIGTERM` / `SIGINT` / `SIGHUP` cancel (the staging folder removed, the drive
  closed, `end cancelled`); `SIGSTOP` / `SIGCONT` pause and resume (proposal 3A, "paused while
  playing"). A closed pipe does not stop it: the launcher's end does not break a copy.

**The lines it prints** (stdout, protocol version 1; one space between fields, a path always last, a newline in a name printed as `?`):

| Line | When |
|---|---|
| `ariel-copy 1 <op> <titleId or -> <resolved source or ->` | first |
| `total <bytes> <files>` | the regular files' lengths, before any writing |
| `blocks <image blocks> <with no digest>` | `install` of a package, after `total` (since 2026-12-29): the 64 KiB blocks of its image, and those it has no digest for, which the copy cannot check (0 for PS5). A kind added to version 1: a reader that does not know it ignores it |
| `state copying` / `syncing` / `swapping` / `deleting` / `closing` / `sweeping` | at each phase; `closing` (since 2026-12-23): the last file of a delete, or of a move's delete, is gone, and what is left is the drive's sync and close. An `install`'s (since 2026-12-29): the title is in its place and on the disk, whatever comes after |
| `removed <files gone> <files>` | since 2026-12-23, after `state deleting`: 0 first, then at most one each 100 ms, the last one where the removal stopped (all of them before `closing`). A sweep prints none |
| `progress <bytes done> <bytes total> <file, relative to the title folder>` | at most one each 100 ms while copying, and `progress <total> <total> -` at its end |
| `swept <path>` | a leftover removed |
| `root <path>`, `nested <titleId or -> <path>` | `nested` only: the folder is a registration root; a game inside |
| `why <text>` | a helper (`usb-write`, `ext1-write`, `image-mount`, `pkg-check`) refused or failed: its last stderr line, or what was wrong in `pkg-check`'s answer, before the end line (since 2026-12-23) |
| `end <status> [detail]` | last, always |

| Status | Exit | Meaning |
|---|---|---|
| `ok <bytes> <files>` | 0 | done |
| `usage <what>` | 2 | the command line |
| `busy` | 1 | another `ariel_copy` holds `R/user/app/.copy.lock` |
| `not-a-title <why>` | 1 | no `eboot.bin`, or no readable `titleId` (`param.json` is opened only as a regular file of at most 1 MiB, never waited for); a delete in a title's place: nothing says it is a title |
| `outside` | 1 | the folder is on neither console storage nor a drive (nor, for a delete, in a title's place under `/data`) |
| `outside holds <path>` | 1 | a delete or a move: the folder holds a registration root (or is one and no title), or a title of the library |
| `outside system <path>` | 1 | a delete or a move: the folder is one the console keeps |
| `nested <path>` | 1 | a delete or a move: a game inside that `--with-nested` did not count; the first one found |
| `scan-root <path>` | 1 | a delete or a move with no `--with-nested`: the title is itself a registration root |
| `same-storage` | 1 | source and target are one storage |
| `exists <path>` | 1 | the target name is taken |
| `read-only <fs>` | 1 | the storage to write is NTFS |
| `too-large-for-fat32 <file>` | 1 | a file of 4 GiB or more for a FAT target (`fs/fat/inode.c:1663`, `s_maxbytes = 0xffffffff`, Linux 6.18.62) |
| `no-space <needed> <free> [console]` | 1 | bytes, the files rounded up to the target's block size; with `console`, it is console storage that has no room for the record, whatever the target (the launcher's toast names it) |
| `unsupported <file>` | 1 | a copy or a move: not a regular file or a directory (a link, a device); a delete or a move: a mount point at or inside the folder |
| `unknown-format` | 1 | `install`: neither an exFAT image nor a package Ariel knows |
| `damaged` | 1 | `install`: the image or package is cut, the kernel refuses its file system, or a block of the package is not what its digest says, before the copy or in its middle (the reason in `why`) |
| `encrypted-store`, `encrypted-image`, `incomplete-split`, `update-not-supported`, `add-on-not-supported` | 1 | `install`: a package Ariel does not install, before anything is written (`sdk/PROPOSAL-pkg-install.md`, "The state contract") |
| `target-gone` | 1 | `install` with `--to`: that storage is not there any more, or another is in its place |
| `source-gone` | 1 | `install`: no such file; a read failed and the title's `eboot.bin` (an install's file) is no longer there (a drive pulled). An install from a USB drive whose read fails with `EIO` looks for the drive's device too, `/sys/dev/block/<major>:<minor>`, for up to 2 s: the reads fail before the kernel takes it away (100 ms on the board, 2026-12-30). Still there: `io` |
| `cancelled` | 1 | a signal |
| `io <errno> <what>` | 1 | anything else |

On every status but `ok` the source is untouched and no staging folder is left, except a delete (or a
move's delete) ending `io` after `state deleting`: part of the title may be gone. One `io` end leaves
the copy in place: `io <errno> fsync <target folder> (the source kept)`, a move whose target
folder could not be synced after the swap (its new entry not durable), so the source was not
deleted (since 2026-12-03).

Check (`copy_test.sh`, in `make check`; a fake tree, the file system types given by
`ARIEL_COPY_FS`, a `usb-write` that logs its calls): a copy in over a link from a folder of
another name (equal to the source by `diff -r`, the drive never opened), a clash, a move out (the
drive opened and closed once), NTFS, a 4 GiB file for FAT (and one byte under it not refused for
its size), no space, a link inside the title, a folder that is not a title, one outside the
storages, the same storage, a second run while the lock is held, a `SIGTERM` mid-copy (the
staging folder seen there, then gone, the drive closed), the source removed mid-copy, the sweep
(NTFS left alone), the three deletes; `ext1` on a fake helper that keeps the writable folder
aside and moves it to `R/run/ariel/ext1-rw` only between `begin` and `end` (a copy from a drive,
equal by `diff -r`, written inside that window; a clash; the helper refusing, nothing written; the
sweep of an `ext1` leftover, and no call with none; a move from `ext1` to console storage over its
link; a delete). Step 2b (2026-12-03): the link made where the name was absent, a link to a
drive's folder repointed, a move from console storage ending with the link, a real folder left
alone, the link refused (its dot name taken by a folder: `end ok`, the stderr line, the old link
kept), its rename failing (`fail-link`: no `.copy-<id>.link` left), a move ending `read-only
ntfs3` after the copy stood (the link to the drive kept: no link on a failed end), a copy onto
`ext1` failing on `syncfs` (the link kept). The flush (2026-12-03, `ARIEL_COPY_CTL` `count-sync`,
`fail-sync`, `no-app-link`, `fail-link`, `fail-fsync`, `fail-dirsync`, `sync-every=<KiB>` (judgement 17 of the image test: the budget lowered so its kill mid-copy finds the staging folder on disk; `copy_test` checks 9 syncfs with 32 MiB against 5 with 64 MiB), documented in `ariel_copy.c`'s header): a 261 MiB tree in
whole MiB (one 200 MiB file) copied to console storage with 5 `syncfs` calls (4 each 64 MiB + the
final) and no `fsync`, equal by `diff -r`; moved to a drive with 5 and one `fsync`; onto `ext1`
with no `fsync`; a file one byte short still caught with no `fsync` per file; an injected `syncfs`
error inside the copy ends `end io 5 sync` before `state syncing` (no staging, the source kept,
the drive closed), and at the final one. The fake `usb-write` and `ext1-write` fail their `end`
while `ariel_copy` still holds a descriptor under a `.copy-*` folder (`/proc/<parent>/fd`), seen by
the cancel's, the `syncfs` error's and the `ext1` failure's checks. A drive's `fsync` failing
(`fail-fsync`) ends `io 5 fsync` before the swap; the target folder's `fsync` failing after it
(`fail-dirsync`) ends a move `io 5 fsync <folder> (the source kept)` with both copies there, and a
plain copy `ok`. A move onto `ext1` whose link fails (`fail-link`, 2026-12-11), from a drive and from
console storage: `end io 5 link user/app/<id> (the source kept)`, the source intact and still the
one `/user/app/<id>` resolves to (the console folder back as a real folder), the SSD's copy there, no
`.link` or `.del` left; the same moves without the hook end `ok` with the link at `ext1` and the
source gone. The console's homebrew folders (2026-12-23): a delete in each of the two (the title and its
link gone, every other entry of the tree the same); nine refusals and the six copies and moves
(`outside`, the tree the same); a delete killed right after its rename (`kill-aside`) in `/data` and
deep in a drive, then swept, with leftovers made by hand in a drive's and `ext1`'s homebrew folders;
another `.copy-` name, a link and a linked homebrew folder left alone. Any title folder (2026-12-23, on a
tree of its own, every other entry compared): links and a fifo inside, with what the links lead to
unchanged; `scanpath` roots one and two deep, a `manual.lst` folder and a default root the
configuration leaves out; an interrupted delete in each configured place, swept; six kinds of missing
or damaged title files, and a damaged `param.json` in each kind of place (`ext1` too; NTFS still `read-only`);
16 refusals of roots, storages, their parents and the ways there by a link; a registered and an
unregistered title inside; a mount point inside or at the folder (a made-up mount table,
`ARIEL_COPY_MOUNTS`). The review's fixes (2026-12-23), each check with its control: the parent swapped for a link after
the checks and a folder inside swapped during the removal (the program stopped by its own `SIGSTOP`, never
raced), another folder put in the title's place by the fake drive helper, another mount met on the way,
300 levels with 64 open files; a failed rename, names of 250 bytes and of 84 Japanese characters, a kill
between the rename and the links; a user's `.copy-*` names, a drive back in another slot beside a drive
with a folder of the same name, a dropped root, a leftover that cannot be removed; one mark, a save, a
folder of several games; a link's folder out of every place; a newline in a name. Every `fsync` and `fdatasync` is counted by an `LD_PRELOAD` shim (`shell/fsync_count.c`): a copy to a drive fsyncs folders only, no file (a copy with a per-file `fsync` put back fails it: 4 files). The second review's fixes
(2026-12-23): a root and a library title's parent given by another spelling on a drive that ignores case
(`shell/casefold.c`, an `LD_PRELOAD` stand-in), its links, a sweep and a mount point the same (`text-paths`);
one mark inside; a move cut after its rename for seven pairs of storages, its copy whole, gone and short
(`trust-copy`); a pipe as `param.json` in a delete and a sweep (`open-any`). The third review's fixes
(2026-12-23): a game inside a title with a readable and an unreadable `titleId`, deleted and moved, two inside with
one told of, the listing with a newline in a name and with 70 games, a title of the library inside with the option;
a root that is itself a title, with nothing, a game, a title of the library and another root in it; links to the six
folders the console keeps and one in `/data/shadowmount` (`skip-roots`). `--with-nested` is the control of the
refusals it lifts. A pipe as `config.ini` and as `manual.lst`, each alone (`open-any`); a link that cannot be followed
(`io 36`; control: a link to nowhere); the parent's own error when it is swapped on a drive; the line on the records of
absent drives (control: the drive back). 289 passed, of them 64
controls, each seen: the configuration not read (`no-config`, three places), a link refused
(`refuse-links`), a readable `titleId` needed (`need-param`), any folder taken (`any-folder`), a folder
inside a title taken (`in-title`), a root's parent and a registered title's parent
taken (`skip-roots`, `skip-links`), mount points not looked for (`skip-mounts`), the
top folders alone swept in the configured places; the homebrew folders not known (`no-data-roots`), any depth taken (`deep-data`), a
copy taken (`copy-data`), only the top folders swept (`top-sweep`), a drive's title renamed beside
itself (`aside-beside`); a file written one byte short is caught by the
length check (`ARIEL_COPY_CTL`); with the check off the copy "succeeds" and the test's own
comparison sees the short file; the swap with the link left in place fails; `ext1` with no helper
(`--ext1-write none`) cannot land (`end io 2 R/run/ariel/ext1-rw`); the flush tree's count per chunk
(5) differs from a per-file count (2) and an end-only count (1); the `syncfs` error's predicate is
false for the same move with no error; step 2b skipped (`no-app-link`) is seen; the real folder's
predicate is false for a link; the drive `fsync` error's and the folder `fsync` error's predicates are false for the same move with no error; the `fsync` counter sees `dd conv=fsync` of a file. Each new check was also seen failing on a mutated build (flush per
file only, at the end only, a `syncfs` error ignored inside the copy, no step 2b, a real folder
replaced, the staging descriptor left open on a failure, no drive `fsync`, the dot-named link left
after a failed rename, the link made on a failed end, either `fsync` error ignored), not kept in the tree. The
eleventh control, `link-after-delete` (the old order: the source deleted, then the link), makes the
failed-link move's predicate false. Not checked: that the
link is replaced by one `rename` rather than an unlink and a new link (no window a shell test can
observe; read in the code); the `fsync` counter sees libc's `fsync` and `fdatasync` only, not an
`O_SYNC`/`O_DSYNC` open, `sync_file_range` or a raw system call (a `syncfs` per file is the
`count-sync` check's); a failed rename back of the console folder after a failed link (the move
then ends `io <errno> rename <id> back`, the folder left as `.copy-<token>.del` with its record, which the next sweep takes up: not injected).

Seen once, not kept (2026-12-23): on two loop-mounted vfat images in a privileged container (Linux 6.6.87),
20 checks: the root by three spellings and by its link, a move of it, a title's parent by another case and by
its 8.3 name, a cut delete and cut moves swept after the drive was mounted again, a real mount inside, the root
also bind-mounted; with `text-paths` the root and its titles are taken. exFAT was not run (no driver in that
kernel; read in its source). A build whose removal follows links fails the links' check; with
real mounts in a container (a tmpfs and a bind mount of the same file system inside a title) the
delete is refused and the mounted files stay; a bind mount of the same device put inside during the
removal ends it `io 18`, its files kept.

Not judged here: real exFAT / NTFS file systems (FAT once, above) and the remount (the image's `usb-write`
and QEMU, step 1b), the real `ext1` helper on btrfs (QEMU judgement 17, `os/image/qemu-test.sh`), a real drive pulled (a removed folder stands for it), a power loss (only its
leftovers, by the sweep), and the time a copy takes. Delete as a mode of this helper: the proposal
did not say who deletes; the session's choice, confirmed by the author on 2026-11-22
(`docs/DECISIONS.md`).

### The title copy in the launcher, (1): the run and the page's progress (2026-12-01, `sdk/PROPOSAL-title-copy.md` step 3)

The launcher's side of `ariel_copy` (above), the first of the UI's steps; the end's toast, the
Library cover's bar and Home's chip came in step 2, the pause while a title plays in step 3 (below);
Delete in Settings > Storage came in step 4 (section (4)).

- **`launcher/copy_run.h`** (header-only, CPU): `copy_start` forks and execs `ariel_copy --root R
  <op> <title folder> [<target>]` with its stdout on a pipe whose read end is non-blocking (the
  write end stays blocking: while a title runs the launcher reads nothing and the helper waits at
  its next line, losing none), its stderr the launcher's, every other fd closed and the signal mask
  and dispositions reset; `copy_poll`, once a turn of the menu loop, reads what the pipe holds (16
  reads at most, never a wait), cuts it into lines (a partial line kept, an over-long one
  dropped, an unknown kind ignored), then `waitpid(WNOHANG)`; `copy_cancel` sends `SIGTERM` (and
  `SIGCONT`). A first line of another version (or none) ends the run `protocol` and stops the
  helper; an exit with no `end` line ends it `lost` (`exit N` / `signal N`). The run is over once the
  child is reaped and its pipe read out.
- **Where the helper and the root come from:** `ariel_copy` beside the launcher's own program
  (`/proc/self/exe`'s folder: `shell/` in the repository, `/system/ariel/shell` on the image,
  `ariel-launcher.mk`); `--root` is the default library's root, the runtime's rule
  (`system/libs/root_rule.h`, the same one `<root>/user/app` comes from). A `--games` or
  `--no-games` library has no console storage: an answer starts nothing (printed).
- **The answers:** Options' question answered with Copy (`console`), a drive's row of Move
  (`usb<slot>`, Storage's row) or Delete starts the matching operation (`settings.h`
  `set_ask_target`, `ui_nav` NAV_COPY); one at a time: while it runs every other title's actions
  are off with "<title> is copying" (Delete too: `ariel_copy` holds one lock and refuses a second
  run, `busy`; the prototype dims only the copy and the move).
- **The page while its title copies** (`home.h` `page_copy_draw`, `pcopy_layout`; DESIGN.md
  "Storage", Progress; the prototype's `.tp-store` rules, read, not measured in Edge): the state
  line at 548 ("Copying to console storage", "Moving to USB drive 1"), the row at 596 with the
  6 px `.fbar` track (two new page shapes, `fbar-left` / `fbar-right`) from x 124, its fill in ink
  at done / total, and the rate ("33%", Body, right-aligned at 808, its box at least 96 wide, 24
  px from the track), the amount at 644 ("23.3 of 70.3 GB", a move adds " · USB drive 1: do not
  remove it"), then the focused row "Cancel copy" at 702. No Play, Options, Information or facts.
  Ok asks "Cancel copying <title>?" (Keep copying focused; its second row sends `SIGTERM`); back
  closes the page. The fill stands at the latest line (no 240 ms ease: the launcher draws no motion
  there, as the message dialog's bar). A delete showed its line alone until 2026-12-23 ("A delete's
  progress", below).
- **The end:** `[copy]` lines for the start, the header, the total, each state, every tenth of the
  bytes and the end (status, detail, time); a cancel question open closes; on `ok` the homebrew
  roots are scanned at once and the library read again (a copy in replaced a link by a folder; a
  move's folder on its drive registered; an empty library accepted then, the focus on the bar,
  nothing to play), a deleted title's page closes. Any other end only leaves the progress; every
  end but the sweep's shows its toast (section (2) below). These decisions are `copy_run.h`'s (`copy_root_of`, `copy_refusal`,
  `copy_end_plan_of`, `copy_lib_keep_old`; the answer's operation is `home.h` `copy_op_of`), so
  the tests reach them; the launcher's reload is driven by the plan's own fields (`reload`,
  `accept_empty`), under `--auto` too.
- **A refused protocol:** the helper gets `SIGTERM`, and `SIGKILL` 2 s later if it is still there
  (`COPY_REFUSE_KILL_MS`); reaped either way.
- **The start's sweep:** once at start, when there is a root, `ariel_copy --root R sweep` through
  the same machinery (its lines as `[copy]` lines) removes what an interrupted run left (a
  `.copy-*` staging folder after a power loss or a `SIGKILL`); an answer while it runs is refused
  with that reason (`copy_refusal`).
- **The launcher's exit** (the normal end, `SIGTERM` / `SIGINT`, an error): ArielOS's PID 1 gives
  the launcher 5 s (`STOP_MS`, `os/init/init.c:74`) before it kills its whole process group, the
  helper included. So the helper gets `SIGTERM` at the first place the launcher sees the stop
  (`copy_stop_begin`: the title loop before a running title closes, the menu loop's end before a
  kept title closes and before the last checks, the exit), then the titles close (up to ~2 s),
  then the helper is waited for until `COPY_EXIT_BUDGET_MS` (2.5 s, half of `STOP_MS`) after its
  `SIGTERM` on the monotonic clock, then `SIGKILL` and its reap waited for at most
  `COPY_KILL_WAIT_MS` (0.5 s; a helper stuck in an uninterruptible flush dies on its pending
  `SIGKILL` when the flush returns and PID 1 reaps the orphan), with a `[copy]` line (`copy_shutdown_begin` / `copy_shutdown_finish`).
- **Low fds:** the pipe's two ends are kept above fd 2 (a launcher started with stdin or stdout
  closed would get them there, and the helper would start with no stdout).

Check (`make check`). Every check is a predicate of a control word, and each control feeds its
defect into the same predicate, which must fail. `copy_run_test` (the test is its own fake helper:
started as `... --root R ...` it prints a scripted run 20 ms a piece, lines cut across writes): every
line kind with a source and a file holding spaces (control: whole reads); lines of other kinds
ignored (a kind's word without its space); an error end (its detail dropped); no end line (no
`lost`); version 2 (any version); no header (a first line of another kind ignored); a cancel
mid-run (no `SIGTERM`) and after the end (one claimed); an over-long line dropped (cut and taken)
and a last line with no newline taken (dropped); no zombie (no reaping); never blocking (a blocking
pipe); a program that cannot run (started anyway); the `--root` and the command lines (`/` fixed);
the refusals: no root, a copy going, the sweep going (each rule removed); the end's plan (every end
reloading); the empty library kept or taken by the plan (never taken); the child's fds and signal
mask (kept); the exit's begin / finish pair and its budget, with a 1.5 s stand-in for the title's close (the budget counted from the wait: 4.0 s instead of 2.5);
a 4000-byte source (2048-byte lines); `ariel-copy 2` alone (any version); a refused helper ignoring
`SIGTERM` (never killed); the header's fields (`sscanf` widths, no space required); stdin and
stdout closed (the pipe left low). 25 checks, 27 controls. `copy_draw_test` (1920 x 1080 through
`scene()` and `launcher/ui.h`'s reference): the progress's texts at their pens (the page with no
copy), the bar's middle row against the 0 % and 100 % drawings, the edge at x 310, 186 of 564 px
(the fill drawn full), the move's lines (a move drawn as a copy), the cancel question with Keep
copying focused (Cancel copy focused), Cancel asking first (ok cancelling at once), the answers'
targets (the Storage id taken for the slot), another title's actions off (no copy running), the
answers' operations (copy and move swapped), `copy_view_make` (a delete given a bar), an empty
library (a navigation that enters and plays an empty section). 10 checks, 10 controls. `--png DIR`
writes `page-copy-0`, `page-copy-33`, `page-move-33`, `page-cancel`.

Not judged here: the launcher with a real `ariel_copy` on the board (the author's step 4), the
order of the exit in `launcher.c`'s `main()` (where `copy_stop_begin` is called: read, not run by a
CPU test), the whole exit's time against `STOP_MS`, the reap bound after `SIGKILL` (a helper in an uninterruptible flush cannot be made on the CPU), the fill's ease, and Edge's measurements of
`.tp-store`'s progress (the rules read only).

### The title copy in the launcher, (2): the copy shown elsewhere (2026-12-01, `sdk/PROPOSAL-title-copy.md` step 3)

The second of the UI's steps: DESIGN.md "Storage", "Progress elsewhere" and "The end"; the prototype's `.card .chip`,
`.lc .cbar`, `.toast` and `CEND` (`shell/design/home.html`; `?cend=STATUS`, `?sec=library&cpct=N`). The pause while a
title plays is section (3); Delete in Settings > Storage is section (4).

- **The end's toast** (`launcher/copy_run.h`, CPU): `copy_toast_text` gives one line per `ariel_copy` status, the
  prototype's: "<title> copied to console storage", "<title> moved to USB drive 1", "<title> deleted from <storage>"
  (`titleDelete`), "Not enough space on <storage>: nothing was copied", "<drive> was removed: the copy stopped" (the
  USB side: a move's target, a copy's source), "<drive> is FAT32: a file is over 4 GB", "<title> is already on
  <storage>", "Copy cancelled: nothing was kept", "The copy stopped: a read or write error (io <errno>)" (the
  detail's first word). The statuses the design has no line for are said in words since 2026-12-24
  (`copy_move_fail_text`; before, "The copy stopped: outside" on the board): "<title> cannot be moved from its folder" (or
  "copied") for `outside`, "<title> was not moved: <reason>" for `not-a-title`, `busy`, `usage`, `same-storage`,
  `unsupported` and `read-only`, "Moving <title> did not finish: <reason>" (or "Copying") for `lost`, `protocol` and any other.
  Kept short: the banner has two lines of 456 px. A delete that does not end `ok` has its own lines (`copy_delete_fail_text`, 2026-12-23), never a
  copy's: "<title> was not deleted: <reason>" for the ends that come before anything is removed (`outside`, `not-a-title`, `busy`, `unsupported`, `cancelled`, `read-only`, `source-gone`), and "Deleting <title> did not
  finish: <reason>" for `io`, `lost`, `protocol` and any other, where part of the title may be gone. `copy_end_toast` decides: the toast only on the turn whose events hold `COPY_EV_END` (once a run),
  never for the start's sweep. `launcher.c` `copy_turn` polls while the run goes, then passes 0, and calls it every
  turn; the storages' names are `copy_target_name`'s (the target) and the page's `g_copy_from` (the source).
- **A refused answer** (no storage named, a `--games` library, the start's sweep going, a copy going): its log line as
  before and a toast (`copy_refusal_of` gives the code, `copy_refusal` the log's words, `copy_refusal_toast` the
  screen's, the UI track's lines, none in the design): "That storage is not there any more", "This library has no
  console storage to copy to", "An interrupted copy is being cleared: try again in a moment", "<title> is copying: one
  copy at a time".
- **What stops a delete or a move** (`copy_held_why`, 2026-12-23), before anything is touched: "<title> was not deleted:
  <reason>", or "moved": "its folder holds games that are not in the library" (`nested`; a delete, whose question named
  them: "the games in its folder changed"), "its folder is also a folder
  for games" (`scan-root`), "its folder holds another game or a folder for games" (`outside holds`), "its folder is one
  the console keeps" (`outside system`). The words are the UI track's to change.
- **The toast** (gone since 2026-12-22: the notification banner replaced it, "Notifications, step 2: the banner wired
  in" below; what follows is how it was) (`launcher/home.h` `struct toast`, `toast_post`, `toast_up`, `toast_layout`, `toast_scene`): one line,
  gone `TOAST_MS` (2400 ms, `toast()`'s timer) after it pops up; the state holds its text (`toast`, `toast_gen`, in
  `state_eq`), the menu loop drops it (`launcher.c` `toast_turn`). Until 2026-12-22 the latest post replaced the one
  shown; since then the launcher posts through `launcher/notify.h` and a post waits for the one up (below,
  "Notifications, step 1"). Drawn by
  `scene_boot` after the screen, over everything: `.toast`'s rules (left 50% with `translate(-50%)`, top 776, padding
  10 32, border 1 in the line token, `glass-strong`, Label in ink, no wrap; a line wider than the grid less its margins
  is cut with "..."), its pill ends in the top list (the image list drawn last), its straight parts and text at the end
  of the text list. Faded with the section while a title starts; not on the launch screen alone. Flat: the
  `blur(24px)`, the 180 ms fade and the 8 px rise are not drawn (it shows and goes at once).
- **The Library cover's bar** (`home.h` `cbar_box`, in `library_scene`): on the cover of the title copying or moving
  (not a delete), `.lc .cbar`: 16 px in from the cover's sides and foot, 6 px (the page's `.fbar` ends), its track
  `glass-strong` (DESIGN.md's `sea-glass-strong` in Aurora), its fill ink at done / total cut down to the pixel. The
  focused cover's `scale(1.04)` carries the inset (17 px at 1080 lines; the height stays the baked 6 px); dimmed with
  the cover (`brightness(.82)`) and riding its foot through the focus's move. Its straight parts are in the text list
  (over the cover's art, which is in the image list).
- **Home's card chip** (`home.h` `chip_box`, `chip_draw`; `copy_view.chip` from `copy_view_make`): "Copying 33%",
  "Moving 33%" (the page's rate), on the focused card only (`.card.wide .chip`): right 20, top 20, padding 2 16, Label
  in ink on `glass` (flat), a pill. The launcher draws no other chip ("New", "<time> played", "Open" are not drawn
  yet). Not drawn during the row's 260 ms move (the prototype fades it in over 220 ms). "Paused" came in step 3
  (section (3)): written into `copy_view.chip` by `copy_view_pause`.
- **The pills' shapes** (`launcher/copy_shapes.h`): the chip's ends (d 40), the toast's (d 58) and its 1 px edge's,
  baked as the page's pill ends; a row of their own in the atlas right of the boot's lockup (`library.h` `lib_cs_xy`:
  tile 2 below the pills is full, 373 of 404 rows at 1080 lines). The atlas is 162 px wider at 1080 lines
  (`ui_cpu_test`'s width check follows).

Check (`make check`). Every check is a predicate; each control feeds its defect into the same predicate, which must
fail. `copy_run_test` adds: 21. every status's toast line (19 lines; `COPY_CTL_TOAST_SWAP`: no-space given exists'
line); 21b. (2026-12-23) a failed delete's 15 lines, none with "copy" (the same control: a copy's lines); 22. the end's toast once a run, on the end's turn, none for the start's sweep, real runs of the fake helper
polled as `copy_turn` does with 30 turns after the end (`TOAST_EVERY`: a toast on every turn after the end;
`TOAST_SWEEP`: the sweep given one); 23. a refused answer's toast for each refusal and none for a start
(`REFUSE_SILENT`): 28 checks, 31 controls in all. `copy_show_test` (new; 1920 x 1080 through `scene_boot()` and
`launcher/ui.h`'s reference, the places worked out from the prototype's rules): 1. the shapes, 4 x 4 against 16 x 16
within 41/255 and points by hand (baked one unit off); 2. Home's chip: "Copying 33%" at its pen, its ends 20 x 40 at
(259, 356) and (440, 356), its straight part; "Moving 33%"; none for a delete or another title (the chip's quads 8 px
left); 3. the cover's bar, pixels on its middle row (track 112..348 at 510, fill to 190 = floor(236 x 23.3 / 70.3)):
the 100 % drawing's inside the fill, the 0 % drawing's past it, the screen with no copy left and right of the track and
on the lines above and below it (the fill drawn full; the bar's quads 4 px right); 4. the toast: its line at its pen,
its two left and two right ends in the top list, its straight parts, its pixel differing from the screen with no
toast and the one above it not (the toast's quads 6 px higher); 5. the toast's time, up until 2400 ms and gone at it, a
second post replacing it (a post kept 24 s): 5 checks, 6 controls. `--png DIR` writes `cover-bar-33`, `home-chip-33`,
`toast-ok`, `toast-no-space`, `toast-cancelled`.

Not judged here: the launcher with a real `ariel_copy` on the board (the author's step 4); `toast_show` / `toast_turn`
themselves (two lines each in `launcher.c`, read: they post through `toast_post` and drop through `toast_up`, both
checked; since 2026-12-22 `notif_show` / `toast_turn` over `launcher/notify.h`, "Notifications, step 1" below); the toast over a title's launch fade and over the boot (read); the bar during the Library's eased move and
on the focused (lifted) cover (drawn in the preview, not checked); the chip and the toast at other screen heights;
Edge's measurements of `.card .chip`, `.lc .cbar` and `.toast` (the rules read only); the toast's blur, fade and rise
(not drawn).

### The title copy in the launcher, (3): the pause while a title plays (2026-12-01, `sdk/PROPOSAL-title-copy.md` step 3, option 3A)

The third of the UI's steps: the proposal's 3A ("The copy pauses while a title runs (SIGSTOP when the title starts,
SIGCONT when it ends)"), DESIGN.md "Storage" (Progress: "Paused while playing"; Progress elsewhere: Home's chip
"Paused"; "Home's card still plays it, and the copy pauses (3A)"), the prototype's `st.open` in `pageStore`, `copyChip`
and `copyTick` (`shell/design/home.html`; `?cpct=33&cplay=1`), and `ariel_copy.c`'s header ("SIGSTOP and SIGCONT pause
and resume it").

- **The decision** (`launcher/copy_run.h` `copy_pause_plan`, CPU, pure): one per title event, `COPY_PEV_SPAWN` (a
  title about to be spawned), `SPAWN_FAILED`, `END` (the title ended, by any path), `HOME` (Home with the title kept
  open), `RUN_START` (a run started, with whether a title is open): SIGSTOP when a title runs or is about to and the
  helper runs; SIGCONT when none runs and the helper is stopped; nothing otherwise. Never a signal to a helper not
  running or already reaped (its pid may be another process's by then). A helper told to end (SIGTERM sent: a cancel, a
  refused protocol, the launcher's exit) is never stopped, and `copy_cancel` resumes a stopped one with its SIGTERM:
  it runs to its end (the staging folder removed). `copy_pause` applies the plan and keeps `stopped`; `copy_paused`
  is what the screen reads.
- **Where `launcher.c` calls it** (`copy_pause_at`, a `[copy] SIGSTOP|SIGCONT to <pid> ...` line for each signal):
  `title_start` just before `title_spawn` (after every check there that can fail with no child, so those failures
  leave no stop; before the title's process exists, so its first reads of its folder never meet the copy's writes);
  after a failed `title_spawn`; `title_finish` (every end of a title passes there: its exit or crash, Close title from
  the Home menu or from Home, another title chosen on Home, Home held with no runtime block, the launcher stopping,
  an end behind Home; `--auto` runs the same functions); `title_run_open` when Home takes the screen with the title
  kept open (`HOME`: nothing sent, it stays stopped); `copy_begin` and the start's sweep (`RUN_START` with
  `title_is_open()`). One title at a time, so the end of one and the start of the next (another title chosen on Home)
  resume it for the few ms between them.
- **A title kept open behind Home** keeps the copy stopped until it is closed: the title still runs there (its process,
  its memory, its reads the moment it is brought back), and the prototype's `st.open`, the open title, pauses the copy
  on Home too. The page and the chip say so there, where they are seen.
- **The start's sweep** is stopped as any run (it removes folders: the disk's work); an answer while it is stopped is
  refused as before ("An interrupted copy is being cleared: try again in a moment").
- **While stopped** the protocol is unchanged: the helper writes nothing, `copy_poll` reads nothing and
  `waitpid(WNOHANG)` reports nothing (no `WUNTRACED`); nothing in the launcher times the helper's lines, so the silence
  is never taken for a hang or an end, and its lines after SIGCONT are read as before. A SIGSTOP lands when the
  helper's current system call returns (the write of a chunk, a `fsync` or `syncfs` in progress): that one call ends
  beside the title's start, nothing new begins.
- **The launcher's exit** with the helper stopped: `copy_stop_begin` -> `copy_shutdown_begin` -> `copy_cancel` sends
  SIGTERM then SIGCONT, so the helper ends "cancelled" by itself inside `COPY_EXIT_BUDGET_MS` (checked: 27); the
  title's later `title_finish` then sends nothing (not stopped any more). No stop is left behind at any end.
- **What shows "paused"** (`launcher/home.h` `copy_view_pause`, from `copy_turn` with `copy_paused(&g_copy)`): the
  title page's state line "Paused while playing" (the bar, the rate, the amount and Cancel copy stand where the helper
  stopped, as the prototype keeps them), Home's card chip "Paused". During play the launcher draws neither (the title
  is on the screen; the Home menu over it is the HUD thread's): they are seen on Home with the title kept open. A
  paused delete says it on its line and has no chip (none for a delete in step 2). **The Home menu has no storage line**
  in DESIGN.md or the prototype (`HM`: Game, Performance, HUD, Patches): none is drawn. Settings > Storage's
  preview note "Paused while playing." (`slPreview`) belongs to the next step's Settings > Storage work.
- **Cancel while paused** (the page on Home with a title kept open): the cancel's SIGTERM comes with SIGCONT, so the
  helper runs to remove its staging folder while the title stays open (a decision DESIGN.md does not fix: the user asked
  for it to stop; holding the cancel until the title closes would keep the lock and the progress up for the whole play).
- **Playing the title being moved or deleted** (DESIGN.md: "Home's card still plays it"): a copy and a move write only
  a staging folder on the target until the copy stands (`ariel_copy.c`: copying, syncing, swapping), and a move deletes
  the source only after that (`delete_title`, "state deleting"); with the helper stopped while the title runs, the
  source is not touched during the play. A delete, and a move once it reached "deleting", rename the folder aside first
  (`.copy-<token>.del`): so Play of THAT title (Home's card, the Library page, `--auto`) starts nothing while the run is
  a delete of it or its move at `state deleting`, and shows the toast "<title> is being deleted" (`copy_run.h`
  `copy_play_refused`, the author's choice of 2026-12-01; `launcher.c` asks it where the launch screen would start and
  again when it has faded in; `--auto` tries again after its 2 s wait). A copy, and a move before "deleting", still
  play. A title already open behind Home is brought back, not started: not refused.

Check (`make check`). Every check is a predicate; each control feeds its defect into that same predicate, which must
fail. `copy_run_test` adds (the pause's controls are a word of their own, `COPY_PCTL_*` in `copy_run.pctl`): 24. the
fake really stops and resumes: `COPY_PEV_SPAWN` sends SIGSTOP and `/proc/<pid>/stat` says `T`, 300 ms of turns read no
line and no event with the run still going, `COPY_PEV_END` sends SIGCONT, the state leaves `T`, progress lines come
again and a cancel ends it "cancelled" (`NEVER_STOP`, `NEVER_CONT`); 25. every title event's decision: the spawn stops,
Home leaves it stopped, the end and a failed spawn resume, a run started with a title open is stopped and with none is
not, a helper told to end is not stopped (`HOME_RESUMES`, `NEVER_CONT`); 26. nothing for a helper never started or
reaped, at every event, stopped or not, planned or sent (`ANY_PID`); 27. the launcher's exit with the helper stopped:
"cancelled" by itself in 26 ms here, reaped (`CANCEL_NO_CONT`: killed at the 2.5 s budget); 28. Play refused for a
delete of the title and its move at "deleting" with "<title> is being deleted", not for another title, a copy, a move
while copying, syncing or swapping, an ended delete nor the sweep (`PLAY_ANY`: never refused): 33 checks, 38 controls
in all. `copy_draw_test` adds 8. the page paused: "Paused while playing" at the state line's pen, no "Copying to console
storage", the rate, the amount and Cancel copy at their places; a paused delete's line with no bar and no chip
(`VIEW_RUNNING`): 11 checks, 11 controls. `copy_show_test` adds 7. (2026-12-23) a pipe as a title's `icon0.png` or
`pic0.png` is not waited for (`library.h` `lib_read`; the control opens it with `fopen`), and 6. Home's chip "Paused" at the rules' place (x 332..460
at 356 for this card), its ends, no rate chip (`VIEW_RUNNING`): 6 checks, 7 controls. `--png DIR` writes
`page-paused-33` and `home-chip-paused`.

Not judged here (review notes, 2026-12-01): a move that turns to `deleting` in the few frames
between Play's check and the SIGSTOP before `title_spawn` leaves the title to fail at its start (an
error, not the toast); a child the helper already forked (its drive's write helper, `usb-write`)
when a title starts finishes beside the title (SIGSTOP goes to the helper's pid only); `--auto`
retrying a refused title every 2 s while a delete runs.
Not judged here: `launcher.c`'s call sites (`copy_pause_at` in `title_start`, `title_finish`, `title_run_open`,
`copy_begin`, the sweep's start; read, not run by a CPU test: `main()`'s title paths need a display, a lease and a
title); that every end of a title passes through `title_finish` (read); the play points' use of `copy_play_refused`
(read); a real `ariel_copy` stopped mid-chunk or
mid-`syncfs` on the board (the author's step 4) and how long its last system call runs beside the title's start; the
title's own disk time with the copy stopped (not measured); the few ms the copy runs between one title's end and the
next one's spawn.

### The title copy in the launcher, (4): Delete in Settings > Storage (2026-12-01, `sdk/PROPOSAL-title-copy.md` step 3)

The fourth and last of the UI's steps: DESIGN.md "Storage", "A storage's titles" (the rows, the panel, "Confirm asks
"Delete <title>?" in place of the rows (Keep focused; the cover greys with Delete focused, as a deleted user's
avatar) ... NTFS titles and a title copying have no action: no confirm hint"), the prototype's `slPreview`,
`layoutSet` with `set.sl`, `setConfirm` and `titleDelete` (`shell/design/home.html`;
`?sec=settings&cat=6&srow=N&store=1&stsel=N`, `&stdel=1&dsel=0|1`).

- **The question** (`launcher/home.h` `nav_settings`, `set_del_layout`; state `sdel_on`, `sdel_sel`, `sdel_title`,
  `sdel_store`): ok on a title of a storage's list asks "Delete <title>?" in the rows' place, laid out as Settings >
  Power's question (the `.sq` line in Title, then the rows Keep and Delete, Keep focused); up and down move, back and
  Keep close it to the list as it was, left and the shoulders do nothing (`ui_nav`). The panel: "Keep" / "Back to
  <storage's row>, nothing deleted.", or "Delete <title>" / "<size> freed on console storage. Its saves stay; this
  cannot be undone." (`settings.h` `set_del_panel`), the cover and no facts. The hint: Back and the focused answer.
- **What Delete deletes** (`home.h` `copy_list_dir`, `set_del_index`, `set_del_sync`, `launcher.c` `copy_begin`,
  `settings_refresh`): the question keeps the title's identity from when it opened, its library folder (`sdel_dir`,
  the Storage model's `set_game.dir`) and its storage's id, with its library index (`sdel_title`); it is drawn,
  answered and greyed by that folder, never by an index: not the list's focus index (`slgame` indexes `set->game`, which
  `storage_refresh` rebuilds every second from the folders' file systems, with no library read: a drive pulled moves
  the indices under an open question; the review of 2026-12-01 found the question naming one title while Delete
  removed another), nor the library index alone (a library read again moves it: the second review found "Delete A?"
  deleting B in the second the model still had the old library's indices). `copy_list_dir` passes a folder only when
  the title at that library index still has the folder asked about, in the library and in the model. After every
  library read that changed the library the model is rebuilt at once (`storage_refresh`, `settings_refresh`, before
  any input of that turn), so Options' `set_opts`, Storage's list and `copy_begin` never read the old library's
  indices. After every rebuild of the settings (`settings_refresh`) and before it answers (`nav_settings`)
  `set_del_sync` re-finds that folder on its storage (its library index updated) and puts the list's focus back on it, or closes the question when
  the title is no longer listed there (a drive pulled, the list emptied) or the list is not shown (Settings left: the
  prototype clears `set.sl` there too). A library read closes the list and the question (the library's indices
  move). Delete gives `NAV_COPY` with `copy_list`; `copy_begin` takes that title's library folder, and only
  while the Storage model still puts it on the storage asked about (else no folder: refused, "That storage is not
  there any more"). A drive's title has its link in `user/app` as its folder; `ariel_copy delete` follows it to the
  folder on the drive and removes the links to it, so the copy on the storage asked about goes, and only it. From
  there it is steps 1-2's run: one at a time (another run refuses it with "<title> is copying: one copy at a time"),
  its end's toast "<title> deleted from <storage>", the library read again on `ok`. The last copy of a title leaves the
  library with that read; a title whose drive copy stays (after a copy in) comes back from it at the same read (the
  homebrew roots are scanned on `ok`).
- **Deviation: the drive's copy left after a copy in is not listed** (recorded in DESIGN.md "Storage"): the library
  holds one folder per titleId and the console's real folder takes the link's place, so the drive's copy is registered
  nowhere and cannot be deleted from Settings. The prototype lists it on its drive as "a second copy" (and deletes it
  alone). Deleting the console's copy brings the drive's back at the next read.
- **While a run goes** (`home.h` `copy_list_text`, filled by `copy_turn` into the facts' `copy_value`, `copy_note`;
  `settings.h` `set_list_value`, `set_list_can`; `home.h` `set_list_game_note`): the row of the title `ariel_copy`
  works on says "Copying 33%", "Moving 33%", "Paused" (a title plays) or "Deleting 43%" in its size's place; its panel
  "Copying to console storage: 33%.", "Moving to USB drive 1: 33%.", "Paused while playing." or "Deleting from
  console storage: 43%."; ok on it does nothing and the hint has no ok. NTFS titles likewise (their note says why).
- **The greyed cover** (`launcher/library.h` `lib_gone_xy`, `lib_gone_px`): `.uav.gone` is `grayscale(1)
  brightness(.45)`; the launcher's image shader only multiplies, so the greyed card is baked once with the atlas
  (CPU data made once, the GPU draws it): the Filter Effects grayscale row (0.2126, 0.7152, 0.0722) then x 0.45 on the
  Storage card's sRGB values, alpha kept. It lies under the Storage card in the title's slot (2 x 192 + 1 = 385 =
  the slot's row at 1080 lines, and fits at every height), so the atlas does not grow.
- **Play of the title being deleted** is refused as in step 3 (`copy_play_refused` compares the run's folder,
  `g_copy_dir`, with the folder Play would start): a delete started here sets `g_copy_dir` to `copy_list_dir`'s
  folder, so it is covered (checked: 6).

Decisions DESIGN.md and the prototype do not fix (the UI track's, 2026-12-01): a delete under way says "Deleting" as
its row's value (the prototype deletes at once); the panel names the storage in lower case mid-sentence ("freed on
console storage", as the toasts), the prototype "Console storage"; a size not counted says "Deleted from <storage>."
in place of the freed amount; the prototype's "It plays on from <other>." and "Plays from <other>; this is a second
copy." are never drawn (the deviation above: no second copy is listed); after the end's library read the
list closes back to the storage's row (the launcher's rule for any read: the games' indices moved, and the sizes are
counted again, so the prototype's "the next title, or the one before" cannot be kept by place); the tabs stay drawn
under the question, as under Power's (the prototype hides `set-secs`).

Check (`make check`). Every check is a predicate; each control feeds its defect into that same predicate, which must
fail. `copy_store_test` (new; 1920 x 1080 through `scene()` and `launcher/ui.h`'s reference; five games with covers:
Astro Bot on console storage and another Astro Bot on USB drive 1, Sample, Ratchet copying in at 33 %, Gran Turismo on
an NTFS drive): 1. the list while Ratchet copies: "Copying 33%" at its value's pen, no "33 GB" row value, the note,
no ok hint on it, "Delete" on Astro Bot (control: `SET_CTL_SIZE_VALUE`, the run's value never drawn); 2. the
question: "Delete Sample?" at its pen, Keep focused (its label in the ground's ink) and Delete at their places, no title
row left, both panels and hints (control: a navigation opening the question on Delete); 3. the greyed cover: the cover's quad samples
`lib_gone_xy`, every texel of that card is `lib_gone_px` of the Storage card's, the drawn middle pixel within 1 of it,
the fit at 720, 1080, 1440 and 2160 lines (control: `SET_CTL_NO_GONE`, the scene drawing the Storage card); 4. the folder: from USB drive 1's
list the drive's Astro Bot, from console storage's the console's, a storage not holding the title none (control:
`COPY_LCTL_BY_NAME`, the first title of that name); 5a, 5b, 5c. ok asks nothing on NTFS, on the title copying, in an
empty list (each with its own control: a navigation that asks on any title); 5d. back and Keep close to the list, left
and the shoulders held (control: back leaving the question open); 6. Play refused for the drive's Astro Bot being deleted, not for the console's (control: `BY_NAME`); 7.
`copy_list_text` for a copy, a move, paused, a delete and a paused delete (control: `COPY_PCTL_VIEW_RUNNING`); 8. the
review's case: D on USB drive 1, Alpha and Charlie on console storage, the question open on Alpha, the settings
rebuilt in place without the drive (Alpha's old index is Charlie's): the question still names Alpha ("Delete
Charlie?" never drawn) and its answer deletes Alpha's folder; the list emptied under it: the question closes (controls:
`COPY_LCTL_FROM_SLGAME | COPY_LCTL_NO_SYNC`, the title named by the focus index as before the fix; `COPY_LCTL_NO_SYNC`
alone, the emptied list); 9. leaving Settings closes it (control: `COPY_LCTL_NO_SYNC`); 10. the second review's
probe: the model built from the old library (X, A, B), the library now (A, B), the question opened on A (old index 1,
B's now): it names A, its answer deletes nothing (the folder differs), and after the model's rebuild it is re-found on
A and deletes `/user/app/A` (control: `COPY_LCTL_NO_IDENTITY`, the index trusted: "Delete A?" deletes
`/user/app/B`): 13 checks, 14 controls. `ui_layout_test` 33's navigation now has ok on a title ask (Keep focused) and back close it.
`--png DIR` writes `store-list`, `store-list-copying-33`, `store-delete-keep`, `store-delete-delete`.

Not judged here: `copy_begin`'s branch and `copy_turn`'s filling of `copy_value` / `copy_note` (read: they call
`copy_list_dir`, `copy_list_text`, both checked); `settings_refresh` calling `set_del_sync` after each rebuild and the model rebuilt right after each library read
(`launcher.c`, read; the identity check that makes a stale model harmless is checked: 10; the sync: 8, 9); the list closing at the library's read (`launcher.c`, read); the question left open
by the navigation itself when Settings is left (`ui_nav` holds the shoulders and left under it and the bar cannot be
reached from it, so only the launcher's other screens leave it: covered by the sync, 9); a real
`ariel_copy delete` of a drive's title through its link on the board (the author's step 4; `usb-write` is `main`'s step
1b); Edge's measurements of the question (none taken: laid out by Power's measured rules, read from the prototype's
`layoutSet`); whether Chromium applies `grayscale` / `brightness` to sRGB values (assumed, not measured); the greyed
card at heights other than 1080 drawn (its fit checked only).

### Copy, Move and Delete beside the error report (2026-12-23)

`usb-write` opens a drive for one writer on the whole board. A delete confirmed while "Save report" wrote to a drive was
refused by it ("The copy stopped: ..." on the screen of that evening; reproduced in QEMU, its likely cause: that run's
log is lost).

- **The wait** (`launcher/copy_wait.h`, `launcher.c` `copy_begin`, `copy_wait_go`): an answer given while `ariel_report`
  runs is kept, and started on the first turn after it ended, whatever its result. The report's own limit bounds the
  wait (SIGTERM at 60 s, SIGKILL 20 s later). The page says "Waiting for the report" in the paused copy's grammar,
  Home's chip and Storage's list "Waiting", with "Cancel copy" (a delete: "Cancel delete"), which acts at once with no
  question, since nothing was started. At the start the title must still be the library's, in that folder, with that
  title id, the very folder the question was on (below, "The same folder"), and the target the same mount (`statx`'s unique
  mount id, so another drive in the same slot never passes); else a toast says so and nothing starts.
- **The reverse:** Save report while `ariel_copy` writes a drive used to fail with `usb-write`'s raw line, or could take
  the window first and make the copy fail. It now starts nothing and says "A drive is being written: save the report when
  that ends"; the line goes when the run ends. A copy to console storage and a delete there open no drive and do not
  stop it (`copy_writes_drive`).
- **The start's sweep** starts only with no report and no waiting answer (`copy_sweep_due`), and counts as a run that
  writes a drive for a Save pressed while it goes.
- **The reason:** `ariel_copy` prints the last stderr line of a helper that refused as `why <text>` before its end line,
  which is unchanged. `copy_window_of` reads the kind: another write in progress, a drive marked damaged, any other
  refusal. `copy_test.sh` checks that the words it looks for are still in `usb-write` and `ext1-write`.
- **The internal SSD not shut down cleanly** (2026-12-24): `ext1-write` refuses to write while the SSD's file system has
  a log to replay: its other system (Bazzite) was not shut down cleanly. The rule stays. On the board the notice said "the
  drive could not be opened for writing", which hid the way out; it is now "<title> not deleted: start Bazzite and shut
  it down" (`COPY_WIN_UNCLEAN`; "copied" and "moved" the same). Measured with the banner's own `nb_wrap` and `ui.afn` at
  456 px: with a 14-character title ("Fourteen Chars") the two lines take 421 and 446 px and nothing is cut; with "was not
  deleted" or "start Bazzite once, then shut it down" the end was cut. A longer title can still be cut. `copy_run_test`
  31, control `COPY_WCTL_NO_UNCLEAN`. The new line has not been seen on the board.
- **The work done, the drive not closed** (a file of it still open): the toast says the title was deleted, copied or
  moved and that the drive is still open, and the library is read again as after an ok. The drive goes read only at the
  next `usb-write begin` on the board (a dead owner's window is closed first), or when the console is turned off (PID 1
  unmounts every drive), which is what the toast asks for. A drive pulled before its close is told as not finished.
- **The log:** `/system_data/priv/arielos/copy-errors.log`, under the library's root, one line for each failed run:
  `<UTC date> <operation> <title id or -> | <end line> | <usb-write's reason or ->`. At most 16384 bytes, the oldest lines
  dropped, each write synced and renamed over the old file. An ok run and the user's cancel are not logged unless the
  helper refused something. It is not in the error report: that needs an entry, its redaction and its tests.

Check: `copy_run_test` 29 to 34 (`COPY_WCTL_*`), `report_run_test` 7b (`REPORT_CTL_OVER_COPY`), `copy_draw_test` 9 and
`copy_show_test` 8 (`COPY_WCTL_VIEW_RUNNING`), `copy_test.sh`'s refused begin and end (`no-why`), `ui_layout_test` 31 with
the new state. `copy_draw_test --png DIR` also writes `page-delete-waiting`. Not judged: `launcher.c`'s own wiring (read),
the real `usb-write` with these programs (QEMU or the board), the log across a real reboot.

### A delete's progress (2026-12-23)

The screens: `DESIGN/screens.md`, "A delete's progress". The lines: `removed` and `state closing`, above; a reader that does
not know them skips them.

- **The measure is files**, not bytes: removing costs by the entry. A title with a few very large files moves in steps.
- **The cost:** 40,002 files in 40 folders, six runs each of the helper before and after, in the build container: on its
  overlay disk 1.69 to 2.43 s before (mean 1.93), 1.64 to 2.38 s after (mean 1.99); on tmpfs 0.51 to 0.58 s (mean 0.55)
  and 0.51 to 0.65 s (mean 0.57). The difference is inside the spread. Not measured on exFAT or on the board.
- **The views** (`home.h` `copy_view_removal`, `copy_view_done`, `copy_view_silent`; `copy_sweep_seg` for the segment).
- **The hold** (`copy_run.h` `COPY_HOLD_MS`, 1000 ms): after an ok delete, on the title's page only; the toast and the
  library's read come after it. Any press, Home or a direction ends it and is not lost.
- **The library is not read while a title is being deleted** (`launcher.c` `copy_keeps_library`): a read would drop the
  title, and its page and cover with it, before the delete ended. It is read after the end; a drive that stopped
  answering lifts this.

Check: `copy_test.sh` 11, `copy_run_test` 28 and 61 to 63, `copy_draw_test` 6, 8 and 10 to 12, `copy_show_test` 9,
`copy_store_test` 7. Not judged: `launcher.c`'s own wiring (read), a real drive.

### Delete on every storage (2026-12-23; pictures approved by the author the same day)

The screens: `DESIGN/screens.md` "Storage". Where an earlier section says that a drive's title has Copy alone, this one
holds. `ariel_copy` gained `--at` and the `name` line of `nested` (its header's contract), nothing else.

- **The storages** (`settings.h`): an id is 0 for the console, 1 + slot for a USB drive, `SET_SSD` for `/mnt/ext1`; a row is
  only its place on the screen now. Move's rows are found by `set_move_row`, the focus and an open question follow
  their storage when rows come and go (`home.h` `set_store_follow`, `set_ask_follow`).
- **The question's folder** (`copy_nested.h`): while a Delete question is open, `ariel_copy nested` lists its folder;
  the row Delete is off until the list of that very folder ended. The count goes back as `--with-nested`. The end
  `nested` or `scan-root` asks again (`copy_end_reask`, `set_reask`), if the user is still on that title.
- **The same folder** (`place.h` `copy_place`): the resolved path, the mount's unique id and the inode (not on exFAT and
  FAT, which make them up) are taken as the title's name is read (below), kept with the answer, and compared at the answer and again
  at the start, however long it waited. `ariel_copy` is given that folder, never the library's link, for a delete, a move
  and a copy, with `--at <mount>:<inode>`, which it compares once more as it takes hold of the folder: a difference ends
  `changed`, nothing touched. The defect this closes (the review of 2026-12-23): the link's mount alone was compared, so
  while a delete waited the title id could be linked to another copy, and that copy was deleted.
- **The folder whose name is shown**: `lib_scan` takes each title's place before it reads its name and looks again after it
  (`library.h`; a change between the two leaves no place, and no answer passes), and `damaged.h` does the same on its
  thread. A question is on that place, never on the folder there as it opens (`copy_nested.h` `copy_quest_turn`): another
  one ends its list `changed`, refuses its answer with the toast "it was removed or changed", and has the library read
  again on the first turn the SSD is free (`launcher.c` `quest_turn`), which closes the question and shows the name of
  now; for a damaged title in Settings > Storage the question stays open instead, with Delete off and its reason, and
  opening it again works. The library is also read again after any scan that finds a title on another mount (`library_moved`): a drive put
  back, or one whose files look the same to `lib_signature`, changes nothing else. The defect this closes (2026-12-23): a
  drive swapped before the question opened showed the first one's name and lost the second one's title. The looks (at most
  32 titles, a `realpath`, `statx`, `statfs` and `stat` each) run on the menu's thread with the library's read and
  after a scan, beside the three `stat` of `lib_signature`, never at each frame, and hold nothing open.
- **The internal SSD's own mount** (`place.h` `place_kept`): `ext1-write` gives the SSD a new mount at each write, so a
  title there is the same one by its path, inode and file system (`f_fsid`, from the UUID on btrfs and ext4). A question
  on one is not looked at while the SSD is busy, and takes its mount afterwards; any other folder on another mount is
  never accepted (the second review of 2026-12-23: a USB drive swapped while the SSD was busy lost the other drive's
  title). Not told apart: a block by block clone of the SSD; on FAT and exFAT, a folder replaced at the same path of the
  same mount (no inode to compare).
- **What holds an answer** (`copy_wait_turn`): the error report's save, an open title (or its launch screen), the internal
  SSD still being read, and for good the launcher's stop. The pause does not make a start under a title right: SIGSTOP can
  reach `ariel_copy` before it holds its folder, and never reaches the write helper it runs. Held by a title, the page
  says "Paused while playing". Until it starts it can be cancelled, on the page or in Storage's list
  (`set_list_cancel`; the only way for a damaged title); a delete that runs cannot (`copy_user_cancel`).
- **Damaged titles** (`damaged.h`): `ariel_copy`'s places and evidence, walked on a thread of its own only while Settings >
  Storage is shown, with no title open and no `ariel_copy` at work; a title's start stops the walk. At most 32. A whole
  title the library does not show (a second copy, or one past its 32) is not damaged and is not listed.
- **The internal SSD** (`ssd_guard.h`): `ext1-write` unmounts `/mnt/ext1` for a moment at a delete's begin and end. A file
  open there refuses the begin; at the end it leaves the SSD locked until a restart (then the toast says to restart the
  console). So the walks are stopped first and the run starts on the first turn that none is left, with no blocking wait:
  the sizes, the damaged titles, the question's listing (`ariel_copy nested`, killed and reaped) and the pictures behind
  the titles. From then to its end none of them starts, the registration, the library and Storage's facts are not read
  (they are at its end), a title on the SSD does not start (a toast says why), the report of a title that ran from it is
  not saved, and an open question says "Waiting" and lists its folder afterwards. The start's sweep counts as such a
  delete when an SSD is mounted. The other readers cannot meet it: the covers are read only with the library; the report's
  facts of a title only as it starts; `/proc/mounts` and the folders' watches (inotify) hold no file of a mount.
- **Off the menu's thread:** the games' names come from `ariel_copy nested`, and the failed runs' log is written by a
  thread of its own (`copy_log_post`; the exit waits for it, 500 ms at most): the console's storage can be a USB stick.

Check, each with its control: `copy_run_test` 43 to 60 (45 to 47 run the real `ariel_copy` on two copies of one title; 52 to
57 swap a drive and the SSD under an open question, 58 to 60 before it opens, with `usb-write`'s remounts, the same storage
put back and a title added as cases that must pass, on tmpfs mounts of their own where the kernel lets them, else by
changing the ids kept, and the line says which; FAT is tmpfs with its inode number not read),
`ui_layout_test` 13 (the pictures), `copy_test.sh` (`--at`, the names); `copy_store_test` 11 to 21 (Options, the busy words, Move beside the SSD, the row, the wait for
the list, the names in the lines, the focus, the damaged titles, asking again, the folder each Delete starts
`ariel_copy` on, also after the drive changed, and the cancel in the list), `copy_run_test` 35 to 42 (42 runs the real `ariel_copy` on a scratch tree on
console storage), `ui_layout_test` 34 (Edge's menu of a drive's title has Copy alone: judged one item higher).
`copy_store_test --png DIR` writes the previews. Not judged: `launcher.c`'s wiring (read), the prototype and Edge's
measurements (not updated), `ext1-write` and `usb-write` with this launcher (the board or QEMU), the SSD's `f_fsid`
across a real `ext1-write` (read in the kernel's source), a real FAT or exFAT drive swapped.

### Home's row by the last time played (2026-12-10)

Home's row lists the titles by the last time each was played, the latest first, the titles never played after them
in the library's order (`DESIGN.md`: "a row of titles with the last played first"; `design/home.html`: "ordered by
the last time played (never played last)", `titleEnded()`: closed, a title becomes first in the row and Home's focus
goes to it). The Library's grid keeps the library's order (by name, then `titles.conf`).

Since step 2 of `sdk/PROPOSAL-appdb.md` (below, "The record in the PS5's app.db") the record is the PS5's `app.db`;
this text file is only read once, imported and renamed. What follows is the record as it was until then.

The record is one system file, `<root>/system_data/priv/mms/ariel-played` (the author's decision, 2026-12-10): the
PS5 keeps its list of apps in one database in that folder, `/system_data/priv/mms/app.db` (rank 4,
`sdk/PROPOSAL-storage-layout.md`); the file's name and form are Ariel's (`launcher/played.h`). Text, one line per
title, `<seconds> <key>`: the wall clock (`time()`) when the title ended; the key is the title id for a library
title, `conf:<name>` for a `titles.conf` line. The lines are in the order the titles ended, the last line the latest
end, and that order makes the row, not the times: two ends in the same second, or a wall clock set back between two
ends, still put the title that ended last first (the review of 2026-12-10 found the order by times wrong there).
Titles not in the library now (a drive pulled) keep their line; at most 256 lines, the earliest ends dropped past
them; a file too large for the reader (only by hand) is cut at its last whole line and the cut printed. A malformed line is skipped and counted, a missing file is an empty record
(one `[played]` line at start). Read once at start; written again, whole (a `.tmp` renamed over it, its folders made,
owned by the user under sudo, an owner not set said in the note, flushed with `fsync` before the rename), at each end of a title that ran (`title_finish`: it quit, it was closed from Home or
the menu, or closed for another title). Only the default library reads or writes it: under `--games` / `--no-games`
the record is empty and the row keeps the library's order.

`state.sel` is now Home's row position, `state.hord[pos]` the title there (`home.h home_title`); `ui_focused`, the
row's drawing and facts line, `--auto` and the last log line map through it; `lsel`, `marked` ("Last played"),
`launch`, `open` stay titles. The order is made again at start (focus on the first card), after each title's end (the
title that ended focused, first), and after each library read (the focus on the same title).

- CPU (`make -C shell check`): `played_test` 46 checks, 0 failed, **5/5 controls seen**: the parse (malformed lines
  counted, spaces in a `conf:` name, a key seen twice keeps its later line, no final newline, a key too long), the
  order (the latest end first, never played in the library's order, ends in the same second, the clock set back, an
  empty record), a file larger than the reader's buffer, the cap, the keys, save and load
  on a tree under `/tmp` (folders made, the text, no `.tmp` left, the file renamed over, a save refused), the focus
  kept on its title after the order changes. Controls: `PLAYED_CTL_ASCENDING`, `PLAYED_CTL_IGNORE`,
  `PLAYED_CTL_NO_CAP`, `PLAYED_CTL_LOOSE`, `PLAYED_CTL_BY_TIME` (the order by times: the same-second and clock checks
  fail).
- Not judged here: `launcher.c`'s calls (`home_reorder` at start, after a run and in `library_adopt`; the record in
  `title_finish`), read, not run. A dump with a record under `ARIEL_ROOT` (three titles, a record of two and Cube)
  read it and focused the latest at start; the previews of the row with and without a record were seen by the author
  (2026-12-10). The board: not run.

### The record in the PS5's app.db (2026-12-10; the console's own schema 2026-12-11)

`sdk/PROPOSAL-appdb.md` (approved 2026-12-10, 1A to 7A; Amendment 1 of 2026-12-11, A1 to A8): the launcher keeps
each title's starts and plays and reads the Home row's order in the PS5's own files,
`<root>/system_data/priv/mms/app.db` and `appinfo.db` (SQLite, `launcher/appdb.h`; the facts, rank 4:
`research/appdb-schema.md` for the schema and the behaviour, `research/appdb-spec.md` before it), instead of
`ariel-played`. The launcher links `libsqlite3` (`shell/Makefile`, `pkg-config sqlite3`; the image's package
`sqlite`, `os/image/check-image.py` holds `libsqlite3.so.0`).

- At start, the default library only, under a root that exists (a missing `<HOME>/ariel-lab/root` is not made):
  `appdb_open` for the launcher's user (`ARIEL_INITIAL_USER`, `system/libs/process.h`: the table
  `tbl_iconinfo_0268435456`, the user id in ten decimal digits, A1), as the user under sudo; a file that exists is
  opened with its schema unchanged, a new one gets `tbl_contentinfo` (60 columns) and the user's table (88 columns)
  with the console's column names, order, declared types and primary key `titleId` (A2), and `tbl_appinfo`. Then the
  text record of before, `ariel-played`, is imported once (`appdb_import`: each title id as a start and an end in
  its line order, `conf:` lines dropped) and renamed `ariel-played.imported`. `played.h` stays only as that file's
  parser (and `played_pos`).
- After every library read (start, `library_adopt`): `appdb_rebuild` with the titles that have a title id (the
  missing rows made, a changed name set again; `titles.conf` lines have none and are left out). A new row carries
  the values seen on consoles (A6): `localConceptId` `cid:local:<title id>`, `dispLocation` 138, `viewCategory`
  `game`, `installStatus` 0 in `tbl_contentinfo` and 2 in the user's table, `visible` 1; its other columns are NULL
  (a PS5 game's values are not sourced).
- At a title's start (`title_start`): `appdb_start`: the user's row gets `lastAccessIndex` = the table's largest + 1
  and `lastAccessTime` = now (A3).
- The Home row (`home_reorder`): `appdb_order` on each title's id: by `lastAccessIndex`, the largest first, the rest
  (never started, `titles.conf` lines) in the library's order (A4, the PS5's order); a user table without that
  column is ordered by its last-play date.
- At a title's end (`title_finish`): `appdb_end` with its id (taken at its start), the wall clock in ms
  (`CLOCK_REALTIME`) and the run's **foreground** seconds: `CLOCK_MONOTONIC` from the title's start to
  `title_finish`, less the time it was kept open behind Home (`open_title.home_ns`), rounded to whole seconds.
  `lastPlayedDateOnConsole` and `lastPlayedDate` get `YYYY-MM-DD HH:MM:SS.fff` UTC; `playedTimeOnConsole` grows by
  the seconds (A5).
- Each step prints one `[appdb]` line (what was opened, made, imported or written, the columns used) and every
  error; an error never stops the launcher: the row falls back to the library's order. `--games` / `--no-games`
  open, read and write nothing. The files are closed at exit.

A start on a root with an old record prints (`shell/library_default_test.sh`):

```
[appdb] <root>/system_data/priv/mms/app.db: app.db made, appinfo.db made, 3 tables made; tbl_iconinfo_0268435456: the order by lastAccessIndex, the last play in lastPlayedDateOnConsole, lastPlayedDate
[appdb] the record of before: <root>/system_data/priv/mms/ariel-played: 1 titles imported in its order, 1 conf: entries dropped, 0 malformed lines; renamed .imported
[appdb] the library's rows: 2 titles, 5 rows added, 1 names set again, 2 without a title id left out
```

- CPU (`make -C shell check`): `appdb_test` (the header: 280 checks, 28 controls); `library_default_test.sh` on a
  `--dump` with a temporary root: the files made with A2's tables, columns and key, the old record imported and
  renamed, the library's rows with A6's values and the imported index and dates read back with python3's `sqlite3`,
  a second start that opens the files unchanged and adds nothing. Controls: a column added to the user's table and
  a last play not written are seen by the rows' check; `--no-games` and `--games` print no `[appdb]` line, make no
  file and leave `ariel-played`.
- Not judged here: a title's start and end in the launcher itself, and the time behind Home (no title runs in a
  `--dump` and no script hook ends one; `appdb_start`, `appdb_end`, `appdb_fg_secs` and the order are
  `appdb_test`'s). The board: not run (step 3 of the proposal, the next batch).

### Settings > Advanced: the WGP map, version 1 (2026-12-15)

Which of the graphics chip's WGPs are on (DESIGN.md "Settings, Advanced (the WGP map)"; the contract:
`research/bc250-cu-count-control.md`, "Version 1: what the UI track builds now"; the request: `TODO/power.md`). A
category of its own, Advanced, between Storage and Power (`SET_CATS` 8), one row "WGP map" with the shown map's compute
units or "Not known yet". Confirm opens the map in the rows' place: four lanes (SE0 · SA0 .. SE1 · SA1, 24 px between
the SEs), five slots each, the key, Apply / Restart now / Cancel the new map / Restore factory, the panel and the
questions. The launcher reads and writes only through `system/libs/wgp_map.h` (the power track's): `wgpm_load` when
the map opens and after every action; the draft is the screen's and nothing is written before Apply, Cancel or Restore
factory. Restart now is Settings > Power's restart question. Files: `launcher/wgp_screen.h` (state, words, pad),
`launcher/wgp_draw.h` (drawing; the declared deviations in its header). Since this step every toast is opaque
(`sea-glass-strong` over the ground, `toast_fill` in `launcher/home.h`; the prototype's `.toast` the same).

Check (`make check`): `wgp_screen_test`, states built from files under /tmp as `system/test_wgp_map.c` builds them
(factory, validated, pending, restored, factory map not known, override by the boot drive's file and by the command line, not applied), 15 checks with 22 controls
(`WGS_CTL_*` in `launcher/wgp_screen.h`, each must make its check fail); `--png DIR` writes 22 previews (approved by the
author 2026-12-15, after two fixes: the opaque toast and 24 px between the key and the rows). Check 15 walks the
launcher's own path (R1, R1, down to Advanced, X, X) with the loop's frame after each input: Settings' rows refreshed and
the backdrop's plan (`ui_neighbours` in `launcher/home.h`, `ui_nav` on copies of the state). On the board (2026-12-16) X
on the row did not open the map: those copies shared `struct state`'s `wgp`, the launcher's one view, and the probes
moved and closed the real map in the frame it opened. `ui_neighbours` now probes with no map (it moves no title's
focus); control `WGS_CTL_NEIGH_SHARED`. Seen on the board 2026-12-17 through the launcher channel (`ariel hot
--launcher`): X opens the map, right moves its focus, back closes it. The author's batch, 2026-12-18: every WGP switched
on, Apply, Restart now; the next start was `pending` with masks 0x1f x 4 and 40 CUs (40 expected), `wgp-check` passed at
1000 and 2000 MHz (20 passed, 0 failed) and promoted the map; the launcher then read it as validated.

### Settings > Advanced: the GPU clock and the temperature limit (2026-12-18)

The clock every title starts at and the limit above which the board runs at 1000 MHz (DESIGN.md "Settings, Advanced
(the GPU clock)"; the contract and the rules are the power track's: `TODO/power.md` "For the UI track: the GPU clock
row", `sdk/PROPOSAL-manual-gpu-clock.md`, `system/libs/gpu_clock.h`, not changed here). Two rows under the WGP map. GPU
clock is a choice: confirm opens the five points under the row, confirm saves through `gclk_choice_save` (the file
`<root>/system_data/priv/arielos/gpu-clock`, read at the next title's start). Temperature limit is a slider: confirm
adjusts one degree with left / right in 65..100, confirm or back saves through `gclk_limit_save` (`gpu-clock-limit`,
read by the watcher within a second). The limit's value is coloured by its risk (neutral to 85, `hud-held-2` at 86 to
`hud-held-3` at 100). The clock's panel shows the launcher's running state (`g_gclk`, copied under `g_gclk_mu` by a
trylock once a second, never waited for): limited by temperature, a failed write's answer, not managed, or the clock
now. The navigation only asks (`NAV_GCLK`, `st.gcr.save`): `launcher.c` `gcr_save` writes, so the copies of the state
`ui_neighbours` probes every frame never write. Files: `launcher/gclk_row.h` (words, risk colour, pad), `settings.h`
(the rows), `home.h` (the list, the adjusted row, the limit's scale), a new atlas shape `chev-left` (`page_shapes.h`).

Check (`make check`): `gclk_row_test`, files in a folder under /tmp read through `gpu_clock.h`, 5 checks with 7 controls
(`GCR_CTL_*`): the rows and their values (missing and refused files), the clock's list on the launcher's path (the loop's
frame after each input; the file unchanged until the pick, then `fixed 2000`), the limit's adjustment (`limit 91`, the
ends, back keeps the value shown), the risk colour at every value, the clock's status from the launcher's state.
`--png DIR` writes 9 previews.

### The status pill's USB sign and its result toasts (2026-12-19)

DESIGN/components.md "Navigation", USB drive being read. `launcher/usb_sign.h`: the icon and the dot (atlas shapes in
a row of their own right of the copy's pills, `library.h` `lib_usb_xy`), their place in the pill (`home.h`
`bar_pos_usb`, drawn by `bar_draw`), the dot's pulse (`usb_dot_a`: the quad's alpha from the frame's time, 1400 ms,
100 to 30 %), the result's line and the turn that holds results under a title and posts each once (`usb_sign_turn`; a result already there at its first turn posts none).
Fed by `launcher/usb_state.h` since 2026-12-19 (below; the stand-in `launcher/usb_state_standin.h` before it, now
included by nothing). No reduced-motion setting
exists yet: the launcher passes the pulse. Check (`make check`): `usb_sign_test`, 9 checks with 9 controls
(`USB_CTL_*`); `--png DIR` writes 10 previews (Home with the sign at the dot's brightest and dimmest, three toasts, at
1920 and 2560 x 1080).

### Notifications, step 1 (2026-12-22, `sdk/PROPOSAL-notifications.md` step 1, options 1A, 2A, 4A)

`launcher/notify.h` (CPU, no drawing): the system's notifications in one keyed store, in memory for the session (2A),
and the pop-up queue (4A: one pop-up at a time, the others waiting behind it, oldest first, none replaced). The
console's model (Sony support, `docs/PS5-ALIGNMENT.md` "Notifications"): the system keeps the notifications and pops
each one up for its display time; the bound, the kinds, the keys and the default time are Ariel's own.

- **The store** (`struct notif_store`, `notif_init`, `notif_post`, `notif_turn`, `notif_shown`, `notif_busy`,
  `notif_count`, `notif_at`, `notif_shown_entry`): at most `NOTIF_MAX` 64 entries; past it the oldest entry by its
  post or last update (ties by id, the list's order) not popped up now is dropped, from the queue too (a seen keyed
  entry posted again keeps its low id but is new by time, so it is not the one dropped). A text is cut to
  `NOTIF_TEXT_MAX` - 1 bytes (200 with the NUL, `TOAST_MAX`). Each entry has a source (`""` the system, else the title
  id that posted it, `NOTIF_SOURCE_MAX` 16), a title line (may be empty, `NOTIF_TITLE_MAX` 64), a type (`NOTIF_T_SYSTEM`, `COPIES`, `STORAGE`, `REPORTS`, `SETTINGS`, `TITLE`, `TROPHIES`: the console's per-type
  settings, Downloads and Copies its name, Storage, Reports and Settings Ariel's for its own events), a kind
  (`NOTIF_INFO`, `RESULT`, `ERROR`, `PROGRESS`), its time and whether it was seen (popped up for its whole time).
  `notif_at(s, 0)` is the newest (the list's order, for step 5).
- **Keys**: a post with a non-zero key of an entry still kept updates that entry in place (text, kind, time): the one
  up now is redrawn with its time started again, one waiting keeps its place, one already seen waits again at the
  end. The store has them; no poster uses one yet (every post in `launcher.c` passes 0).
- **The launcher** (`launcher.c`): `g_toast` / `toast_show` became `g_notifs` / `notif_show(st, type, kind, text)`,
  which posts as the system (source `""`) with the type's name as the title line (`notif_type_name`: "Downloads and
  Copies" the console's name, "Storage", "Reports", "Settings", "System" Ariel's; the toast draws the text only);
  `notif_sync` sets `st->toast` from `notif_shown` and bumps `toast_gen` on a change; `toast_turn` calls `notif_turn`.
  The posters: the GPU clock and limit, the HUD's opacity, size and position and the frame-rate cap not saved, the WGP
  map's toast (`SETTINGS`); the copy's end and refusals and Play of a title being deleted (`COPIES`); the USB reading
  results (`STORAGE`; `usb_sign_turn` now holds a result while a pop-up is up or waiting, `notif_busy`); the report's
  result after its notice closed (`REPORTS`). A `_Static_assert` (gone with step 2's wiring) tied `NOTIF_DISPLAY_MS` to `TOAST_MS` (2400) and
  `NOTIF_TEXT_MAX` to `TOAST_MAX`. The pop-up is drawn as the toast (`home.h` `toast_scene`), its look unchanged. The
  behaviour change: a toast posted while another is up now waits for it (2400 ms each) instead of replacing it.

Check (`make check`): `notify_test`, on a made-up clock: 1. two posts 1 s apart both pop up, one after the other, for
2400 ms each, both kept; 2. a key: one entry updated in place and redrawn with its time again, a seen one pops up again
at the end, a waiting one keeps its place; 3. the bound: 65 posts keep 64, the oldest gone, never the one up, newest
first; 4. seen only after its whole time; 5. the bound drops by time: a seen keyed entry posted again into a full store
is kept and still waits, the oldest by time not up goes; 6. an entry dropped while it waits leaves the queue (a full
store's queue run out: 64 pop-ups, none blank, then idle); 7. the source and title lines kept as posted, cut to their
bounds, replaced by a keyed update in place. Controls (`s->ctl`), each failing its check: `NOTIF_CTL_REPLACE` (the toast
before) 1, `NOTIF_CTL_NO_KEY` 2, `NOTIF_CTL_DROP_NEW` 3, `NOTIF_CTL_NO_SEEN` 4, `NOTIF_CTL_DROP_BY_ID` (the lowest id
dropped) 5, `NOTIF_CTL_KEEP_QUEUED` (the drop not unqueued: a blank pop-up) 6, `NOTIF_CTL_KEEP_LINES` (an update keeps
the old lines) 7: 7 checks, 7 controls. The review's fixes of 2026-12-22 (5, 6, 7) came after the step's commit.

Not done in this step: no banner (step 2 drew it and wired it in since, below), no list (step 5), nothing over a title (step 4) and no title's notification (step 3, main). A pop-up up just before a title starts may run out its time unseen
during the title (the clock runs on); step 4 holds it. Not judged here: the launcher on the board with the queue (read
only: `notif_show` and `toast_turn` are a few lines over the checked header).

### Notifications, step 2: the banner and the icon set (2026-12-22, commit of the same day, review fixes after it)

`launcher/notif_draw.h` is the banner (option 4A, the author's choices of 2026-12-22; the component in
`DESIGN/components.md` "Notification banner"): the corner card at the top right under the status pill, moved to the
bottom right when it or its shadow would meet the HUD's rectangle, a type icon, the title, the text, "+N", the
Floating glass shadow as stepped layers, Show Preview off, the motion, Display Time (4 s by default, 2.4 / 4 / 8 /
12 s) and the Home cue behind `nb_show_cue` (off until step 5). `nb_layout` has no "HUD off" input: the caller decides
what corner to pass when the HUD is off (decided when the banner is wired over a title, step 4). `launcher/icons.h` is
the system's own icon set (`DESIGN/icons.md`), baked into the image atlas. Both were wired into the launcher since
(below).

Check (`make check`): `notif_draw_test`, CPU, at 1920 and 2560 x 1080, each check a predicate its controls (`nb_ctl`,
`NB_CTL_*`) must fail: 1. the place: every HUD corner, 0 to 2 waiting, Show Preview on and off, the card and its
shadow's outer box on the screen and clear of the HUD's whole rectangle (`HUD_BLIND`); 2. every card quad inside the
plate, every shadow quad inside its box, with a 120-character title and a 199-character text (`NO_CUT`); 3. Show
Preview off draws the type's name, never the text (`PREVIEW_LEAK`); 4. the motion at each Display Time choice and from
both sides: reduced motion whole at once, otherwise alpha 0 and the whole 24 px slide-in at the start, whole and in
place at 1 s, fading in the last 50 ms (`MOTION_ALWAYS`, `NO_SLIDE`); 5. each of the seven types' icons drawn and all
seven distinct, on rasterized pixels (`NO_MARK`, `ONE_MARK`); 6. the band under the card darker than without the banner,
no pixel brighter (`NO_SHADOW`); 7. no pixel of the banner inside the HUD's rectangle, none outside the shadow's box
(`HUD_BLIND`); 8. the Home cue inside the card, no text or "+N" quad over it, drawn on pixels, nothing there when off
(`CUE_OVER_TEXT`, `CUE_OUT`, `CUE_ALWAYS`); 9. no quad of the title line meets "+N"'s box, cue on and off, 1 and 2
waiting (`COUNT_OVER_TITLE`, the title cut to the whole text width). Printed: 10 checks (the nine and "every control
seen"), 13 of 13 controls seen. `--png DIR` writes the previews (Home, the Library and Settings with 1 to 3
notifications, Show Preview off, each HUD corner, each type's icon).

`icons_test`, CPU, each check with its controls (`icon_ctl`, `ICON_CTL_*`): 1. each icon non-empty in its 24 x 24 box
(at least 24 pixels of alpha 128 at 24 px), no sample inside it on a 16-a-unit grid in a 4-unit band around the box,
and none in the 1.5-unit clear band inside the box (`EMPTY`, the bell draws nothing; `SHIFT`, every icon 3 units right
and down; `NUDGE`, 1 unit right and down: still inside the box, into the clear band); 2. every pair distinct at 24 px
(`SAME`, the trophy drawn as the download); 3. each stroke 2 or 2.5 units as declared, measured on a distance
transform within 0.25 unit (`HEAVY`, the gear's stroke 3 units); 4. `shell/design/icons.html` has an entry for every
icon's name (the paths are not compared) (a name the set lacks, looked for the same way). Printed: 5 checks (the four
and "every control seen"), 6 of 6 controls seen. `--png DIR` writes the gallery and one image per icon.

Not judged here: the banner on the board (not wired in), its look (the author judged the previews on 2026-12-22).

### Notifications, step 2: the banner wired in (2026-12-22)

The launcher's screens draw every pop-up of the store as the banner; the old toast's drawing is gone.

- **Display Time**: `launcher/notify.h` `NOTIF_DISPLAY_MS` is 4000 (Display Time's default, the author's of
  2026-12-22), the one number: `notif_draw.h` `NB_DISPLAY_MS_DEFAULT` is defined as it (a `_Static_assert` keeps it 4 s).
  No Settings > Notifications row yet, so the store always runs at the default. `notify_test` runs its store at 2400 ms
  (Display Time's shortest choice), its timings unchanged.
- **The state** (`home.h` `struct state`): `toast` / `toast_gen` became `nb` (the laid-out `struct nb_box`, NULL none),
  `nb_gen`, `nb_a` (alpha, k / 2048) and `nb_dx` (the slide, px); `state_eq` compares `nb_a` / `nb_dx` only while a
  banner is up. `scene_boot` draws it with `nb_scene` where `toast_scene` was (after the screen, before the boot's
  layer), at `nb_a` times the launch fade, so it still fades with the section while a title starts.
- **The launcher** (`launcher.c`): `notif_sync` marks a change; `banner_turn` (each frame, beside `slide_turn`) lays
  the banner out once per change (`nb_layout_system`: the store's pop-up, "+N" its queue's length, Show Preview on, no
  setting yet) and gives its motion at the frame's time (`nb_live_turn`: from the entry's first pop-up, so a keyed
  update in place does not slide in again; reduced motion off, no setting yet). The quads are built each frame as
  every other part of the screen; the alpha is a per-quad fade (`ui_list_fade`), as the launch fade is.
- **The HUD's corner**: the launcher's screens never draw the HUD (the HUD thread draws it only over a title), so
  `nb_layout_system` passes `NB_HUD_NONE` (new in `nb_layout`: no HUD, the default place): the banner is always at the
  top right there, whatever the user's HUD corner. Over a title is step 4.
- **The Home cue** stays off (`nb_show_cue`, step 5).
- **Removed**: `home.h` `struct toast`, `toast_post`, `toast_up`, `TOAST_MS`, `TOAST_MAX`, `toast_layout`, `struct
  toast_box`, `TOAST_Y` / `TOAST_PAD_*`, `toast_scene`; `launcher.c`'s `_Static_assert` tying the store to the toast.
  Kept: `toast_fill` (the banner's opaque glass) and `toast_ctl` (`wgp_screen_test`'s control); the toast's pill shapes
  in the atlas (`copy_shapes.h` `CS_TOAST_*`, `CS_TEDGE_*`: nothing draws them now; removing them moves the atlas,
  left for its own step). `notif_draw.h` no longer includes `home.h`: `home.h` includes it before `scene_boot` (as
  `wgp_draw.h` and `about_draw.h`), and `HOME_H` in the Makefile lists it and its headers.

Check: `copy_show_test` 4. the end's banner as the launcher lays it out (a post, `nb_layout_system`, `state.nb`), its
place worked out from the rules (560 x 114 at x 1264..1824, y 128..242; corners, the Downloads and Copies icon, the
title and the text at their pens, the text cut to its 464 px), its pixels against the screen with none, the old
toast's place untouched (the banner's quads 6 px higher); 5. the time and motion through the launcher's path: alpha 0
and 24 px right at the post, whole at 1 s, fading at 3.9 s, up at 3.999 s, gone at 4 s, a keyed update whole at once
and up to 6 s (the store at the old 2400 ms): 6 checks, 7 of 7 controls. `wgp_screen_test` 12. the banner opaque over
two screens (`TOAST_CTL_GLASS`) and 14. the restored message drawn as the banner (cut to its 464 px): 15 checks, 22
controls. `usb_sign_test`'s previews draw the results as the banner (`banner-*`). `notif_draw_test --wired DIR`: the
banner through `scene_boot` over Home at 1920 and 2560, one post and three (`wired-home-one-<w>`,
`wired-home-more-<w>`).

Not judged here: the launcher on the board (`banner_turn` and `notif_sync` read only, a few lines over checked
headers); the motion's look in motion (checked by numbers, previews at rest); every poster's line in the card's
464 px (a long line is cut: "Astro Bot copied to console storage" does not fit, `copy_show_test` 4 failed until it
cut the expected line too; fixed after the console's capture, below).

### Notifications, step 2: the banner after the console's capture (2026-12-22)

The author gave a console home-screen capture and decided "restrict the icons to system notifications and apply the
reference's learnings" (the facts, measured by eye: `docs/PS5-ALIGNMENT.md` "The pop-up's layout (observed
2026-12-22)"; the component: `DESIGN/components.md` "Notification banner").

- **Place and size** (`notif_draw.h`): 650 wide (`NB_CARD_W`), 30 px from the grid's top and right edges (`NB_EDGE`;
  over the bar's status pill, as the console's covers its clock and profile), 118 tall with one line of message and
  158 with two. The bottom-right place for the HUD (y 932) and `NB_HUD_NONE` in the launcher are unchanged. The
  shadow is cut at the screen's edges (its right layers pass the 1920 screen's edge) and its box kept to the screen.
- **Text**: the source line in Label, tide-dim (`NB_SRC_STYLE`): a title's name, else the post's own title line
  (`n->title`), else its id; the system's: its title line, else the type's name. The message in Body, ink (`NB_MSG_STYLE`), wrapped at spaces onto at most `NB_MSG_LINES`
  (2) lines (`nb_wrap` over `home.h` `notice_wrap`), "..." at the second's end when it goes on. "Astro Bot copied to
  console storage" now wraps onto two lines instead of being cut.
- **Icon**: a 64 px column (`NB_MARK`). A title's notification (source = a title id, looked up in the launcher's
  titles, `nb_title_of`) draws that title's Settings > Storage card from the atlas scaled to 64 px (`NB_MARK_CARD`; no
  new loading path, no atlas change), or an empty square in the `line` colour when it has no icon or the library
  lacks it; the system's draw the type icon, 24 px centred in the column.
- **API**: `nb_layout` and `nb_layout_system` take the titles (`t`, `nt`; NULL, 0 none); `struct nb_box` holds the
  message as `l2[2]`, `l2n`, `l2_base[2]` and the card's `tile`; `launcher.c` `banner_turn` passes the titles, and a
  library read again lays the banner out again (`g_nb_dirty`, the title's slot may move).

Check: `notif_draw_test` gains 10. a two-line message split at a space, inside the plate, the card one Body line
taller (`NB_CTL_NO_GROW`, `NB_CTL_WRAP_ANY`); 11. a longer message on two lines ending "..." (`NB_CTL_NO_ELLIPSIS`);
12. the icon of the source: Astro Bot's stand-in icon (a scaled quad of its Storage card, its pixels drawn), Sample's
(no icon) and an unknown id's empty square, the system's type icon (`NB_CTL_SOURCE_BLIND`, `NB_CTL_CARD_ALWAYS`); 5.
now runs every type as a system notification: 13 checks, 18 of 18 controls. Its titles: Astro Bot (PPSA00001) with a
stand-in icon (a gradient, no icon0 is in the repository), Sample (PPSA00002) with none. `notif_draw_test --ref DIR`:
`ref-system-one`, `ref-system-two`, `ref-title`, `ref-more` at 1920 and 2560. `copy_show_test` 4 works the place out
from the new rules (x 1240..1890, y from 30; the line wrapped in Body to 520 px): 6 checks, 7 of 7 controls.
`wgp_screen_test` 14 looks for the message's wrapped lines in Body; 12 moves the banner down to y 128 (at y 30 it is
over the bar, the same on both screens, and its control `TOAST_CTL_GLASS` was not seen): 15 checks, 22 controls.
Review fixes for the 2026-12-22 commit: `notif_draw_test` 11 gains a multi-byte message past two lines (no character split at the
wrap or before "...": controls `NB_CTL_ELLIPSIS_BYTE`, the "..." cut one byte inside a character, and `NB_CTL_WRAP_ANY`),
a word wider than a line (the current behaviour asserted: `fit_text` cuts the word with "..." on line 1 and the rest
goes on on line 2; control `NB_CTL_WRAP_ANY`) and an empty message (no message line, the card 118 px; control
`NB_CTL_ROWS_BY_LINES`); 12 gains a title the library lacks with its own title line (the source line `n->title`;
control `NB_CTL_TITLE_BLIND`): 16 checks, 23 of 23 controls. `wgp_screen_test` 14 reads the message's width from the
laid-out `nb_box` (it was a hard-coded 520).

A word wider than a line (the author, 2026-12-22): `nb_wrap` now wraps over `home.h` `note_wrap` (the same word-wise
wrapping as `notice_wrap`, and a word wider than a whole line broken after its last whole UTF-8 character that fits, the
rest starting the next line), "..." only at line 2's end, joined with no space when line 2 ends inside a word
(`nb_breaks_word`). `notice_wrap` and its other callers are unchanged. `notif_draw_test` 11's long-word check now
asserts that: an ASCII word and one of 48 two-byte characters, line 1 a whole part of the word with no "...", full (the
next character would not fit), line 2 from that next character on, to the end or "..." (control
`NB_CTL_WORD_ELLIPSIS`, the old cut, in place of `NB_CTL_WRAP_ANY` there, which now breaks the same way): 16 checks, 23
of 23 controls. `--ref DIR` adds `long-word-<w>.png` (a Reports message opening with a path).
Review fix for the 2026-12-22 commit: `notif_draw_test` 11 gains a direct check of `nb_breaks_word` (true for a line ending inside a
word, false at a word's end, a space or the text's end, six cases; control `NB_CTL_SPLIT_BLIND`, `nb_breaks_word`
always false, which the long-word check alone did not see): 17 checks, 24 of 24 controls.

Not judged here: the launcher on the board; a title's notification posted by the launcher (none is yet: step 3, main);
the scaled icon's look on real icon art (nearest sampling, 192 to 64 px; the previews use a gradient stand-in).

### The USB drives' reading state behind the sign (`sdk/PROPOSAL-usb-state.md`, 2026-12-19)

Step 1: `usb-mount` writes `/run/ariel/usb/slot<N>` (phase SEEN, MOUNTING, MOUNTED or FAILED, the name, the reason, a
per-arrival token; `os/README/storage/usb.md`), and `launcher/usb_state.h` reads them (inotify on the folder): MOUNTED is
SCANNING until every root under `/mnt/usb<N>` was scanned after the mount was read and the library's count by drive came
after those scans, then DONE with it (2A); a slot newly MOUNTED is "fresh" once (3A); another token is another drive.
Step 2: `launcher/usb_reg.h` wires it in `launcher.c`: the tracker opened and read before the start's scan, that scan
told after it, the first Storage count (so ARIEL-GAMES is DONE at the first turn, no toast); each turn `usb_turn` reads
before the scheduler's step and makes a fresh drive's roots due at once (`reg_sched_change` immediate), every scan
(`reg_live_step` through `usb_reg_step`, the copy's reload, a title in front's `reg_title_turn`) is told with its count,
and `storage_refresh` hands its count per slot to the tracker (run at once when a drive awaits it). Under a title
no read runs: a drive plugged then is first read back on the system screens, fresh, and its result is posted once.
`register.h`'s `reg_live` keeps the root its last step scanned (`root`).
What the CPU proved (`make check`): `usb_state_test` (the tracker on slot files: phases, SCANNING to DONE, the count by
drive, a swap between reads, the timing with register.h's scheduler; 5 controls) and `usb_reg_test` (the wiring's calls
in launcher.c's order on a root under /tmp with register.h's real scheduler and watches and `usb_sign_turn`: boot with
ARIEL-GAMES DONE and no toast, a plug DONE in 0.3 s with one toast, a replug whose scans register nothing still "1 title",
a plug under a title DONE 0.1 s after the return with one toast; 3 controls: 3A not wired and the root scans not told
both give 14 s, the newly registered count gives "No titles"). Not proved on the CPU: `launcher.c`'s own lines (the
test calls the same `usb_reg.h` functions in the same order, it does not run `launcher.c`), the launcher's own count (the test
counts by path), the real mount and `mdev`. The board (step 3, a new image): a drive with titles, one with none, one ext4;
the sign, the toasts, the time from the plug to the titles (about 10 s before).

### Settings > System's About: the open-source list and the licence reader (2026-12-19)

DESIGN/screens.md "Settings, System (About)". `launcher/about_screen.h` (state, words, `about_nav`, the bar's place),
`launcher/about_draw.h` (the list and the reader; the text read and wrapped once when it opens, `about_text_sync`, with
`home.h` `note_wrap`), `settings.h` (Software, Contributors, Source code: the data's full `repo`, which slides when focused: `launcher/slide.h` offset from the frame's time in
`launcher.c` `slide_turn`, `home.h` `set_row_at` clipping and fading it with `ui.h` `ui_hclip`, Open-source software), `home.h` (`nav_about`). Fed by
a stand-in of the main track's About data until 2026-12-19 (samples; its `sample` flag makes the rows' source line say
"Sample data"), now `launcher/about.h` (below). Check (`make check`): `about_test`, 21
checks with 27 controls (the total printed, counted since 2026-12-22's review; it printed 16 for 17 before) (`ABOUT_CTL_*`, `SLIDE_CTL_*`, the data left out, a too-wide line, motion asked); `--png DIR`
writes 32 previews (System's rows, the list, a text at its top, middle and end; c1..c6 the contributors, below; at
1920 and 2560 x 1080).

**Contributors (2026-12-22, the author: list the contributors, today one, marked as the creator).** The row "Created
by" became "Contributors": its value the first contributor's name ("Wellinator"), "<first> and <n> more" with several
(`ABOUT_BY_MORE`), a chevron; no source line (a fact of the project). Confirm opens their list in the rows' place, the
open-source list's grammar (`about_ui.list` `ABOUT_PEOPLE`, `about_list_draw` with the header "Contributors", one
Settings row each: the name as the label, the role as the value, none with no role); the panel the name and "Role:
<role>." ("A contributor to Project Ariel." with none); the hint Back alone (a contributor opens nothing); back
returns to the row. The data: `launcher/about.h` `ABOUT_DATA_CONTRIBUTORS`, one `{ name, role }` line each, today `{
"Wellinator", "Creator" }`: adding a contributor is adding a line there, no drawing change (at most
`ABOUT_CONTRIB_MAX` 64, a `_Static_assert`). `about_test` 8 (the list, the panel, the hints, X doing nothing, back;
controls `ABOUT_CTL_PEOPLE_AS_OSS`, `ABOUT_CTL_PEOPLE_OPEN`, `ABOUT_CTL_BACK_RESETS`) and 9 (12 made-up names at 1920
and 2560: the value "Wellinator and 11 more", the list moved to the last, "Contributor 11" seen and nothing seen past
the rows' box; controls `ABOUT_CTL_BY_COUNT_ALL`, `ABOUT_CTL_LIST_STILL`). After the review (2026-12-22), four more
in 9: "Contributor 2" (no role) focused through the scene, its name on its row and no value after it, the panel's head
its name and its note "A contributor to Project Ariel." (controls `ABOUT_CTL_NONE_NOTE`, the panel "Role: .";
`ABOUT_CTL_NONE_VALUE`, the row drawing "None"); two names "Wellinator and 1 more" (control `ABOUT_CTL_BY_COUNT_ALL`);
no names and an empty first name both "Not known" (control `ABOUT_CTL_BY_NO_UNKNOWN`); a first name of 61 and 63
bytes (two-byte characters), alone and with one more, cut to 59 bytes at a character's start (`ABOUT_BY_NAME_MAX` 60,
`about_utf8_fit`; control `ABOUT_CTL_BY_CUT_BYTE`, a byte cut). Printed: `about_test: 21 checks, 0 failed, 27 of 27
controls seen` (`captures/about-review-fixes.log`). Not judged: the look on the board (the
author's previews, `captures/about-contributors/c1..c6`).

Fed by `launcher/about.h` since 2026-12-19 (below; the stand-in before it, deleted on 2026-12-20). `about_test` and `ui_layout_test` draw the stand-in's samples, put
into main's struct by `about_samples.h` (`sample` true, so the sample line is still checked).

### The About data from the image (`sdk/PROPOSAL-about-data.md` step 2, 2026-12-19)

`launcher/about.h`, main's header with the stand-in's names (`struct about_data`, `struct about_project`, the
`ABOUT_*` sizes, `about_data_read()`), read once at the launcher's start. `about_data_read_at(d, root, log)` reads under
`root` ("/" on the board): `version` = `<etc/arielos-version> (<etc/arielos-commit>)` (one missing: the other alone;
both: ""), `sample` false, `contrib` (`ABOUT_DATA_CONTRIBUTORS`, since 2026-12-22 in place of `created_by`) and
`repo` constants (the author's answers), the list
`usr/share/arielos/about/projects` (`NAME<TAB>LICENCE<TAB>PATH`, `os/README/packages.md` "The licence texts and the
About list"): at most 64 entries (more cut, one log line), a malformed line skipped (one log line each), name and path
cut at a character's start. A licence over 31 bytes is cut after the last whole `, ` item that fits with "…" (the
author, 2026-12-19; a `, ` inside parentheses counts too), else its first item cut and "…"; the full text is the file.

- **The CPU proved** (`about_data_test`, in `make check` through `check-about-data`): the version's four forms and a
  64-character commit cut to 63 bytes, the constants and `sample` false, the list read in order (CR LF dropped), a
  missing list (one log line), an empty one (none), 65 entries cut at 64 with one log line, six malformed lines,
  Buildroot's licence strings from the step-1 build's `legal-info/manifest.csv` (util-linux's 148 bytes to
  "GPL-2.0+, BSD-4-Clause…", glibc's to "GPL-2.0+ (programs)…", e2fsprogs' to "GPL-2.0…"), 31 bytes kept, 32 cut, a
  single long item, two-byte characters in a licence, a name and a path. Controls, each built with
  `-DABOUT_DATA_CTL=<n>` and required to fail its own checks: 1 a byte cut instead of an item (4 licence checks), 2 no
  ellipsis (4), 4 the 64 cap removed (1), 8 `sample` left true (1), 16 name and path cut at a byte (1). After the
  review (same day): a version and commit over 63 bytes keep the commit's END (git describe's `-g<hash>` and
  `-dirty`), "…" before it and the ")" whole (`0.4-dev (…<last 50 bytes>)`, from a character's start; the commit
  alone `…<last 60>`; no room for it: the version alone), a line with a NUL byte is malformed, and an item
  ending at 28 bytes (31 with "…") is kept, its 29-byte neighbour not; controls 32 the joined text cut as a whole
  (5 paren checks), 64 the NUL not refused (1), 128 `<` for `<=` at the room (1 licence check); since 2026-12-22
  the contributors (one, "Wellinator" with "Creator", the same on a second read), control 256 the roles not copied
  (2 contrib checks); after the review (2026-12-22) the second read checks the name too, control 512 a read appending
  to the contributors already there (2 contrib checks, the second read's among them) and 1024 the names not copied
  (2). Read once
  by hand on the step-1 build's target tree (`ariel-os-build` volume, not a check): `0.4-dev`
  with its commit, 29 entries, Ariel's 7 first; eight licences cut (glibc, e2fsprogs, util-linux,
  ca-certificates, dropbear, openssh, ariel-espeak-ng, ariel-firmware); the longest name is glibc's
  (`glibc 2.41-167-g<40 hex>`, 56 bytes, whole).
- **Only the board proves** (step 3, the author's batch, a new image): the page with the image's own data, the source
  line "Read from the board", a GPL text opened from its absolute path.

### The error report: `ariel_report` (2026-12-19, `sdk/PROPOSAL-error-reports.md` steps 1-3, 4a and 4b)

A separate program, as `ariel_copy` is (option 1A): the launcher will start it when the error screen's Save report is
chosen (step 4); it runs the same from SSH. It writes one zip (option 2A, `zipw.h`: local headers, the central
directory and its end record, raw deflate through zlib, no Zip64; APPNOTE.TXT 4.3.7, 4.3.12, 4.3.16):

    ariel_report [--root R] (--out-dir <dir> | --out <dir>/<name>.zip) --code AR-201 --title-id PPSA00001
        [--summary S] [--subject S] [--detail S] [--title-dir <title folder>] [--log <launcher.log>]
        [--log-offset N] [--pid P] [--ran-from /mnt/usb0] [--usb N [--usb-write P]]

Inside, one folder named as the zip: `report.txt` (the screen's code, summary, subject and detail; the title's id,
name, version and content id from its `param.json`; the image's commit, ariel-run's build from the run's first line, the
uptime, the UTC time, where it ran from, and what each file holds or why it is missing), `run.log` (the launcher log
from `--log-offset`, through a rotation to `.1`; the last 8 MiB), `init.log` and `kernel.log` (`/dev/kmsg` in dmesg's
form, else the ESP's `ARIEL/boot.log` kernel part, else left out and said; the last 1 MiB each), `system.txt` (the
`ARIEL-REPORT:` lines, meminfo, the GPU's temperature, the clock, the mounts, the input devices) and `stop/` (the
pid's newest stop dump, `<pid>-YYYYMMDDTHHMMSSZ[-k]`: `stop.txt` and `dcb-*.txt` only, never a `.bin`, 16 MiB in
all; option 4A). A deviation from point 3 of the proposal: the clock is the pair last written through
`gpu-clock-set` (`/run/ariel/gpu-clock-pair`), not a clock read at save time (the launcher reads none from sysfs).
The zip's names follow APPNOTE 4.4.17.1 and the writer's rule (`zipw.h` `zipw_name_bad`: no leading `/`, no
backslash, no `:`, no empty, `.` or `..` part, no control character); a folder name from `--out` is also refused
with a leading `.`, a `/` or a character Windows refuses (exit 2). The title id is never refused (it is how a
problem is replicated): `--out-dir` names the zip `<code>_<safe id>_<UTC yyyymmdd-hhmmss>.zip` (option 6A), the
safe id each byte outside `[A-Za-z0-9_-]` as `_`, an empty or dots-only id `unknown-title`, at most 63 bytes;
`report.txt`'s `title id` is the safe form, and `title id (as given)` the bytes as given (control characters as
`\xNN`) when they differ. Nothing else is added. Written to `<out>.tmp`, fsynced, renamed, the folder fsynced; a failure leaves no file and exits 1 with one stderr line. The 4A check: `dcb-*.txt` and `stop.txt` hold no program bytes (their lines are kinds,
positions, addresses, sizes and label values; `ariel_report.c`'s header cites the lines of `system/libs/agc_dump.c`),
so nothing is dropped from them. The fallback drive is the launcher's choice (step 4b, below).

The drive's write window (step 3): with `--usb N` the zip goes to `/mnt/usb<N>`, mounted read only (the launcher's
call: `--usb 7 --out-dir /mnt/usb7/ARIEL-REPORTS`, `ARIEL-GAMES`), and `ariel_report` brackets its writes with
`usb-write N begin` and `end` itself, as `ariel_copy` does (`usb_write()`, the same fork and exec, its stdout to
`/dev/null`): `usb-write` records its caller's pid as the window's owner, and it accepts a living `ariel_report` as an
owner beside `ariel_copy` (os/README/storage/usb.md, "Writing to a drive"). If the launcher called `usb-write` itself,
the owner would be the launcher, never a writer that can die mid-save. `--usb-write P` names the helper (default
`/usr/lib/arielos/usb-write`; `none` calls nothing). Order: `begin` before anything is made (refused: exit 1,
`ariel_report: usb-write N begin: exit k`, nothing written), the folder made when missing (one level, 0755), the zip,
and `end` only once every file is closed (the zip's descriptor closed, renamed, the folder fsynced and closed: a file
open for writing makes the remount read only fail, EBUSY); a failure after `begin` closes and removes the tmp, then
calls `end`; an `end` refused exits 1 naming the zip, with no `saved` line. The image installs it at
`/system/ariel/shell/ariel_report` (package `ariel-launcher`, linked with the image's zlib; `check-image.py`).

The reports folder (step 4a, all with `--usb N`, inside the window):
- **The folder's place.** The zip's folder must be `R/mnt/usb<N>` or under it, compared after `realpath(3)` (links and
  `..` followed); one that does not exist yet (the one level `--usb` makes) is judged by its parent, resolved, with its
  own name appended; a parent that does not exist either is refused. Refused: exit 2, one stderr line, before `begin`,
  nothing written.
- **Signals.** SIGTERM, SIGINT or SIGHUP inside the window (from just before `begin` until `end` ran) only set a flag,
  as `ariel_copy`'s handler does; at the next safe point (after `begin`, after the folder is made, in the sweep, after
  the tmp is opened, before each file of the zip, before the zip is finished, before the rename) the zip is closed,
  the tmp removed, `end` run, exit 1 (`ariel_report: cancelled (signal <s>): nothing saved`). A signal past the rename
  lets the save finish (the prune, `end`) and exits 1 (`cancelled (signal <s>) after the save: <out> kept`, no `saved`
  line). Outside the window (no `--usb`, before `begin`, after `end`) a signal removes the tmp and exits 1 at once, as
  before. SIGKILL cannot be caught: it leaves the window to the next `begin` (which takes a dead owner's window over)
  and `<name>.zip.tmp` in the folder, removed by the next save's sweep. A Ctrl-C from a terminal (SSH) also reaches
  the `usb-write` child running `begin` or `end` (the same process group); the launcher signals `ariel_report`'s pid only.
- **The sweep.** Before the zip is written, the folder's regular files named as a report's tmp,
  `AR-<NNN>_<safe id>_<yyyymmdd-hhmmss>[-<k>].zip.tmp` (the report form below, then `.tmp`), are removed; nothing else
  is touched (a user's `backup.zip.tmp`, a folder or a link of that name).
- **The newest 20.** After the save, at most 20 reports are kept in the folder, the oldest removed first. A report is
  a regular file named `AR-<NNN>_<safe id>_<yyyymmdd-hhmmss>.zip` or with `-<k>` before `.zip` (k 1-9999, no leading
  zero), parsed from the end (the stamp is fixed-width); any other file is neither counted nor removed. The age is the
  name's UTC stamp, then the suffix as a number (none, `-1`, `-2`, ..., `-10`), then the name's bytes; never the
  mtime. The save just made is never removed (a clock set back would make it the oldest). A file that cannot be
  removed (here or in the sweep) is said on stderr and left; the save stands.
- **The same second.** With `--out-dir`, a name already taken gets `-1`, `-2`, ... (up to `-99`) before `.zip`, the
  zip's folder too (`AR-201_PPSA00001_20261219-120000-1.zip`); `--out`'s name is the caller's and still replaces a file
  of that name. Inside the window no other `ariel_report` writes the drive (`usb-write`'s one owner); without `--usb`
  two runs at once could pick the same name (not guarded).

The privacy pass (step 2, option 5A): every text file passes `privacy_pass()` before it is added; plain scanners, no
regex; each rule puts a fixed marker in place of the private text and keeps the rest of the line:

| Rule | What | Marker |
|---|---|---|
| `ipv4` | a dotted quad, four parts of 1-3 digits, each 0-255, nothing alphanumeric or `.` before (but a `.` or `_` whose own predecessor is not a digit: `src.192.168.1.5`, `ip_192.168.1.5`), nothing alphanumeric nor `.<digit>` after (`udhcpc`'s lines, `network ok`, `ARIEL-LEASE: bound <iface> <ip>`, the address line) | `<ip>` |
| `ipv6` | RFC 4291 2.2: eight hex groups of 1-4 digits, or at most seven with one `::`, an IPv4 tail allowed, a `%zone` taken with it; a decimal digit somewhere; nothing alphanumeric or `.` before, nor a `:` unless the character before that `:` is neither hex nor `:` (`addr:fe80::1` taken, the middle of a hex chain not); nothing alphanumeric nor `.<digit>` after; a last part of five or more decimal digits after one `:` is a port, the address before it taken (`<ip>:51413`) | `<ip>` |
| `mac` | six groups of two hex digits joined by `:` (the kernel's `%pM`) or all by `-`, either case; nothing word-like or that separator around it, a separator before it allowed when its own predecessor is not hex (`ether:aa:bb:...`); seven groups are a longer chain, kept (a NIC's line, a Bluetooth address, `P: Phys=`) | `<mac>` |
| `uniq` | `/proc/bus/input/devices`' `U: Uniq=<v>` (`drivers/input/input.c`), a non-empty value | `<mac>` if a MAC, else `<removed>` |
| `serial` | the rest of the line after `SerialNumber: ` (`drivers/usb/core/hub.c` `announce_device`) | `<serial>` |
| `pass` | the default login's password in the image's two forms: bringup's ssh mark `(password <p>)` and `login-hint`'s `   password <p>` (bringup's last say line, the `ariel-lease` hook); `password logins off` is kept | `<removed>` |
| `key` | `dropbearkey`'s output in init.log (bringup: `dropbearkey ... >> $LOG`): the `Public key portion is:` line, the key line after it and a `Fingerprint:` line after that, each line; and any line that starts with a public key (`ssh-ed25519 AAAA`, `ssh-rsa AAAA`, `ecdsa-sha2-... AAAA`: a block whose head the cut dropped) | `<removed>` |

Kept, on purpose: the title id, the codes, library and function names, the module+offset of a fault, GPU addresses
(`0x...`), kernel and package versions of three parts (`6.18.62`), times (`12:34:56`), uptimes, PCI addresses
(`0000:03:00.0`), HID ids (`0003:054C:0CE6.0001`), names with `::` and no digit (`Bad::Fade`). A bare four-part
version (`0.4.0.1`) cannot be told from an address and becomes `<ip>` (none is written by the image or the SDK
today; privacy first); with a letter before it (`v0.4.0.1`) it is kept. Not removed, judged not private: the hostname
(`arielos` for every board, `BR2_TARGET_GENERIC_HOSTNAME` and bringup's `udhcpc -x hostname:arielos`), the login's
user name (public, `etc/arielos-login`), interface names and the drives' folder paths (the title's folder is how a
problem is replicated). Folder names and drive labels the user chose can appear in the report: in `system.txt`'s
mounts and in `report.txt`'s "ran from" (and the run log's start line). The caps are met by what is written: each
capped file is read as a window of twice its cap (the memory bound), redacted, then cut at a line's start to its cap
(a line longer than the cap is cut inside it, past any marker it would split); a stop dump file is judged against the
16 MiB once redacted. Markers can be longer than their match (`::1` to `<ip>`, a one-byte Uniq to `<removed>`), so
a file that shrinks by less than half when redacted is cut harder than its source; one that shrinks more holds less
than its cap. Known limits: the forms of `udhcpc`, the kernel's USB and input lines and `dropbearkey` are
upstream's (dropbear's `dropbearkey.c` `printpubkey()` as remembered), with no sample in the repository (only in
`captures/`): not checked against a board's log; a `::` name of hex letters with a digit (`A1::B2`) would read as an address; an interface name ending in a hex
digit right before `:` and an address (`eth0:fe80::1`, `wlan0:aa:bb:cc:dd:ee:ff`) is not taken. Known limit: a log rotation after which the new log already grew past the offset is not seen (the length is
the only mark), so `run.log` would start past the run's start.

Check (`make check`): `report_test.sh`, a fake tree under /tmp, 92 checks as root (93 otherwise: an unwritable
folder), each zip read back by Python's `zipfile` and walked by hand (every field of each local header against the
central one, the DOS date and time against the run's UTC within 5 minutes, the end record's offset, the CRCs); a
check passes only on the reader's exit 0 with no `[bad]` line. `ariel-dev:f44` has no `unzip` (the zips were tested
once with the host's `unzip -t`, the `crc` and `cdir` controls' zips refused by it). The cases: the full report at
every cap, a rotation (`run.log` byte for byte), a start lost to two rotations, the ESP's kernel log and none, a
`/dev/kmsg` with no newline, the stop dump's cap and the newest of two dumps in one second, the rename refused and no
folder (no tmp left), the usage errors, each kind of bad folder name from `--out` (exit 2), title ids with `..\`, `/`, a
control character, dots only, none and 70 bytes (each a valid zip with the safe name and the id as given), and the
writer's own name check through `ARIEL_REPORT_TEST_NAME` (exit 1). Controls (`ariel_report_ctl`, `ARIEL_REPORT_TEST_FAULT`, compiled in only there):
`crc`, `cdir` (the central directory one byte off), `ldate` (the local date one day on), `month` (every header's month
one on), `cap`, `bin`, each seen failing its own check; a good name through the hook is taken. The privacy pass
(case 9): a second tree whose init.log, `/dev/kmsg`, input devices, run log and stop dump hold samples of each rule
and the negatives above (the run log and the stop dump compared byte for byte); each rule's group of checks passes
with the image's build, and each control `noipv4`, `noipv6`, `nomac`, `nouniq`, `noserial`, `nopass`, `nokey` (the
test build only) fails its own group (10, 9, 10, 2, 2, 3 and 7 checks seen failing) while every other group, the
negatives' included, stays clean; the samples include `ether:<mac>`, `addr:fe80::1`, `inet6 addr:2001:db8::5/64`,
`src.` and `ip_` addresses, `-` MACs, an address with a port, a bare public key line and a seven-group chain (kept).
Case 10: files whose every line grows when redacted (`::1` lines in run.log, init.log and the kernel log, one-byte
Uniq values) each meet their cap, every line after the cut marker whole; control `precut` (the cut before the pass,
step 1's order) puts all four past their caps. Case 11 (step 3): the write window through a stand-in helper that logs
each call, its caller's comm and, at `end`, the folder's files and the caller's descriptors open on it: begin then end,
the caller `ariel_report`, at end the zip alone and nothing open; a begin refused (no end, nothing made); the rename
refused after begin (the tmp gone before end); an end refused; control `openend` (the zip held open for writing
across end) seen by the helper. Cases 12-16 (step 4a; the folders under the tree's `mnt/usb7`): a SIGTERM sent while
the tmp is on the drive (exit 1, begin then end, no tmp at end, nothing left; control `oldsig`, step 3's handler,
leaves end uncalled); the sweep (two stale report tmps gone, one suffixed; `backup.zip.tmp`, `other.zip.tmp`, a short
stamp, a dot file, a folder and a link of a report tmp's name kept; control `nosweep`); the newest 20 (21 reports whose
mtimes run against their stamps, plus 12 foreign entries: the save makes 22 and exactly the two oldest by stamp,
`<s>.zip` and `<s>-1.zip`, go while `<s>-2` and `<s>-10` stay; controls `mtime` and `namesort` remove other files);
the save never pruned (21 reports stamped 2099, so the save is the oldest: it stays, the two oldest of 2099 go, 20 in
all; control `nokeep` prunes the save); the same second (placeholders `<s>.zip` and
`<s>-1.zip` for six seconds: the save is `<s>-2.zip`, its folder too; control `nosuffix` replaces one); `--usb 7`'s
folder (outside the root, `usb6`, a link out of the drive, `..` to `usb6`, `usb70`, a missing parent: each exit 2 with
no helper call; a link that stays on the drive taken; control `nousbcheck` writes through the link out). Each control
was seen failing its case. The real `usb-write` on `ARIEL-GAMES`: the QEMU test's judgement 26
(os/README/kernel-image/image-and-boot-test.md). The fsyncs are not judged (no cheap test; read in the code).

The launcher's side (step 4b, `launcher/report_run.h`, `launcher.c` `report_save`, `report_turn`): the notice's rows
are Close, **Save report** and Details (`note_focus` 0, 1, 2; up and down move one row; Back closes). Save starts
`ariel_report`, found beside the launcher as `ariel_copy` is (`/proc/self/exe`'s folder), with `--root` the runtime's
root (`g_save_root`, `/` on the image), the notice's code, summary, subject and detail, and the facts the notice
lacks, taken by `title_start` (`report_src_take`): the title id (`""` for a titles.conf line: the zip is named
`unknown-title`), its folder (`--title-dir`), where it ran from (`--ran-from`: the folder resolved, `/user/app`,
`/mnt/usb<N>` or `/mnt/ext1` under the root, else the folder itself), the length of `<root>/run/ariel/launcher.log`
just before the spawn, stdout flushed first (`--log-offset`; `ariel_report` follows a rotation to `.1`), and the
title's pid after it (`--pid`, the stop dump's folder). The target (option 6A, `report_target_of`, from
`<root>/proc/mounts` and `<root>/run/ariel/system-disk`): `/mnt/usb7` when its source is a partition of the system
disk (only `ARIEL-GAMES` of that disk is ever mounted, at `usb7`: `usb-mount` lines 54-75; the disk's name from
bringup:269), else the first `/mnt/usb0..7` mounted `exfat` or `vfat` (the only types `usb-write` writes,
usb-write:132-135), each mount point's last `/proc/mounts` entry (usb-write:73); `--usb <N> --out-dir
<root>/mnt/usb<N>/ARIEL-REPORTS`. No such drive: nothing is started or written, the status says "Plug in a USB drive
to save the report". The helper's stdout and stderr are one non-blocking pipe, read every turn (never a wait); each
line is logged as `[report] <line>`, then `[report] end saved: <path>` or `[report] end failed: <reason>`. The
result: exit 0 with `saved <out> <bytes>` is saved ("Saved to ARIEL-GAMES\ARIEL-REPORTS\<file>" on `usb7`, "Saved to
USB drive <N + 1>: ARIEL-REPORTS\<file>" on another drive, the drive named as Settings > Storage names it: the
launcher reads no label); anything else failed, its reason `usb-write`'s own line when there is one (a dirty drive,
another copy open), else `ariel_report`'s last line, else the exit code or signal ("Report not saved: <reason>", 120
bytes at most). Save while `ariel_copy` writes a drive starts nothing and says so (`NOTE_COPY_BUSY`, "Copy, Move and
Delete beside the error report" above). Save while saving does nothing (one at a time; `usb-write` also allows one window); Save after this
notice's Saved does nothing (the report of that end is on the drive already; a second would only fill the 20 kept
with copies); after a failure or "no drive" it tries again. Close while saving leaves the helper to finish (it owns
its window); its end is then shown once as a toast. A new notice (another title's end) never shows an older save's
state; Save on it while that older save still runs starts nothing and says "A report is still being saved"
(`NOTE_SAVE_BUSY`) until it ends, then the older result arrives as a toast and the line goes (Save works again). The
time limit (`report_watch`, at each poll): a save still going 60 s after its start (`REPORT_TIMEOUT_MS`) is sent
SIGTERM (`ariel_report` closes its window at its next cancel point), then SIGKILL 20 s later
(`REPORT_TIMEOUT_KILL_MS`: its `usb-write end` syncs what it wrote); its end is "Report not saved: timed out after 60
s". The limit is a budget, not a board measurement (`report_run.h`, at `REPORT_TIMEOUT_MS`): about 55 MiB read and
redacted, about 27 MiB deflated by zlib level 6 at no less than 10 MB/s, written at no less than 2 MB/s, begin and
end 5 s each, about 35 s, with a margin. At the launcher's exit the helper gets SIGTERM, to its pid only, at the same
place and with the same budget as `ariel_copy`'s (`copy_stop_begin`), and the two helpers are waited for together
(`helpers_shutdown_finish`: polled until both end or `COPY_EXIT_BUDGET_MS` after the SIGTERMs, then each one left
SIGKILLed at once and the reaps waited for in one 0.5 s window): 3.0 s at most for both, as `copy_run.h` counts it,
about 2 s left under PID 1's STOP_MS. Not paused while a title plays (a few MB written in seconds; the copy's 3A pause
is for runs of minutes): not judged on the board. The row and the status line are neutral stand-ins (Settings' row;
the line in Label, dim, `NOTE_COL_GAP` under the rows, the log under it, its lines cut so it ends above the hint row's
top, `UI_HINT_Y`); the words are `NOTE_SAVE`, `NOTE_SAVING`, `NOTE_SAVED`, `NOTE_SAVED_USB`, `NOTE_SAVE_FAIL`,
`NOTE_NO_DRIVE`, `NOTE_SAVE_BUSY` (`launcher/report_run.h`); the look is the UI
track's (`TODO/part1-phase7-shell.md`, "Why a title ended").

Check (`make check`): `report_run_test ./ariel_report`, against a fake helper (the test itself) and the real program;
18 checks with 18 controls, each control seen failing its own check (`REPORT_CTL_*`): the target from fake mounts
(ARIEL-GAMES first over a drive at `usb0`; a `usb7` of another disk a plain drive: `ANY_USB7`; NTFS passed over, NTFS
or `/mnt/ext1` alone no drive: `ANY_FS`; a mount point's last entry: `FIRST_ENTRY`), the partition rule (`sda3`,
`nvme0n1p3`; not `sda`, `sdab1`), the command line word for word with and without the run's facts (`NO_USB`), where
the title ran from and the log's length (`RAN_RAW`), a save (the file, both status lines, the fake got exactly that
command line; an exit 0 with no line failed: `OK_EXIT_ONLY`), a refusal's reason (`usb-write`'s line: `REASON_FIRST`,
`NO_STDERR`), a usage error and a signal, Save's decisions (`BUSY_START`, `RESAVE`; beside a copy: `OVER_COPY`), the status line's notice
and the "still being saved" line of a newer notice (`STALE_GEN`), the cancel to the pid only (the fake a group leader with a child: the fake ends "cancelled", its child
alive; `KILL_GROUP` kills the child), no zombie (`NO_REAP`), the exit (an answering helper ends by itself, a stubborn
one SIGKILLed at a 300 ms budget and reaped: `NO_KILL`), both helpers left unreaped after the budget
(`COPY_CTL_NO_KILL`, `REPORT_CTL_NO_KILL`, as helpers stuck in a flush) given up on within one 0.5 s window
(`SERIAL_EXIT`: two windows, past the bound), the time limit cut to 200 ms (a helper that answers SIGTERM and one that
ignores it and is SIGKILLed both end "timed out after 1 s": `NO_TIMEOUT`), and the real `ariel_report` (`--usb-write none`, a fake root:
saved under `<root>/mnt/usb7/ARIEL-REPORTS` as `AR-201_<id>_<stamp>.zip`; `NO_USB` leaves the folder unmade). Not
judged on the CPU: the pad's navigation and the confirm in `launcher.c` (read in the code; the board), the toast after
a closed notice, the exit's order in `main()` (as for the copy).

### The frame-rate cap's rows: the Home menu and the title's Options (2026-12-19, `sdk/PROPOSAL-frame-rate-cap.md` Amendment 1)

The words and the two stepping rules: `launcher/rate_cap_text.h` ("Frame rate cap"; "Off", "<R> fps", "<R'> fps", R the
mode's refresh / 2 and / 3 to the nearest whole number, a half up, 60 Hz's words with the refresh not known; `rcap_step`
stops at the ends, `rcap_next` wraps; the Options foot's note `RCAP_NOTE`). The Home menu (`launcher/home_menu.h`):
`HM_ROW_RATE_CAP` after HUD position, `rate_cap` and `cap_row` beside `hud`; `hm_rate_cap_load` at every opening (the
row only with a status page and a title id; the value the live one, the page's `rate_cap` word, the stored one,
`title_opts_rate_cap`, only with no page: Options stores without publishing), `hm_row_on` (the focus skips an
absent row), `HM_EV_RATE_CAP` on each change, `hm_rate_cap_apply` (store and publish, `title_opts_set_rate_cap` and
`title_opts_publish_rate_cap`); `launcher.c` `menu_rate_cap` calls it over the title and over Home (`home_open.h`
`ho_out.rate_cap`: any such event in the frame), a value not saved said in the log only. The drawing
(`launcher/home_menu_draw.h`): `hmd_row_top` (an absent row takes no place), `hmd_row_value`, the labels' refresh from
`home_menu_draw_hz` (set by the launcher with its mode), no source line in the row's panel. The title's Options
(`launcher/home.h`): `page_opts` (`set_opts`'s storage actions, then the cap with `sep`, the 1 px rule, when there were
any), so every library game with a title id has Options (`page_acts`); the state's `rate_cap` / `rate_n` / `rate_hz` /
`rate_gen` (`launcher.c` `rate_caps_fill`, with the library, after a Home menu change and after a title
returns); Confirm gives `NAV_RATE_CAP` with `rate_pick`, the menu
open, `launcher.c` storing it (`title_opts_set_rate_cap` only, never published; a failure in a toast, "The frame rate
cap was not saved", none under `--games`, memory only on purpose); `popt_box_lay` keeps the rule's room and, whenever the cap is an item, the foot's (`.foot`), drawn
by `page_menu_draw` only while it is focused, the note wrapped to the foot's width (`popt_foot_wrap`). `pad_ctl.h`'s
menu row names now cover every row (`menu:hud-opacity` ... `menu:rate-cap`; before, three names for six rows).

Dumps: `--dump-osel N` focuses Options' item N, `--dump-cap 0|1|2` shows the focused title's value (the page's only,
nothing stored), `--dump-hz HZ` the refresh for the labels (a dump has no display). The Home menu's previews come from
`menu_test --png DIR` (`menu-rate-cap-30-1920x1080`, `menu-rate-cap-30-2560x1440`).

Check (`make check`, 2026-12-19, rc 0, no FAIL): `menu_test` 14 new checks with 14 new controls (no row without a page
or an id, the order, Left / Right stop, Cross wraps, the event, store and publish, the live value read at each opening
(2 stored, 1 published: 1), `--auto-home`'s Downs with and without the row; the
words at 60, 59.94, 120, 144, 75 Hz and unknown, the value drawn from the state alone, the hint Change, the rows'
places with and without the row, no source line; controls `HM_CTL_CAP_*` (`HM_CTL_CAP_STORED` too), the old script's two fixed Downs, a label truncated, a label at a fixed 60 Hz,
a change outside the value box, the order check on a menu with no row, the HUD row's source dot); `ui_layout_test`
section 34b, 9 checks with 5 controls (120 in all: the items and their values, the Options button's rule, Confirm's
wrap with the menu open, the layout's room and the note's wrap, the note only while focused and inside the box, the
rule only after storage actions; the last two controls inject the defect through `home.h` `popt_ctl`: the note
drawn whatever is focused, the rule with no storage action). Not judged on the CPU: `launcher.c`'s own calls (read in the code) and the change in
play on the board (the author's batch).

### Notifications: Settings > Notifications (2026-12-22, the previews approved by the author)

A category after Performance (`launcher/notif_set.h`, `settings.h`): Allow Pop-Up Notifications (On / Off), Show
Preview (On / Off), Display Time (2.4 / 4 / 8 / 12 s, 4 s by default; `nset_defs[NSET_TIME]` is the one list,
`notif_draw.h` `nb_display_ms_choices` names it), and one row per type (Downloads and Copies, Storage, Reports,
Settings, System: Always / Not during games). A two-valued row flips on one press of confirm and is saved at once
(the console's toggles; the author, 2026-12-22; `notif_set.h` `nset_nav`); Display Time is a slider in the HUD rows'
grammar (`home.h` `state.nset`, a `struct hudo_ui`; `uset_nav`); either pick is `NAV_NOTIF_SET`, written by `launcher.c` beside the HUD's files (one file and
line each, `uset_save`). `hud_opacity.h`'s rules now work on a list (`uset_*`, `struct hudset_def`); the HUD's
`hudset_*` call them, unchanged. The store (`notify.h` `notif_settings`, through `nset_apply`): Allow Pop-Up off keeps
each post unseen and pops none up (the one up and the queue end at once); Display Time is the store's time from the
next pop-up; Show Preview is the store's `no_preview`, read by `nb_layout_system`. The per-type rows are kept for the
banner over a title (step 4, `nset_games_shows`), read since step 4 (`nset_title_quiet`, below). Play Sound and
Haptic Feedback are not offered.

A focused two-valued row's hints are Back and "Change" (`nset_ok_verb`, the Home menu's verb for its value rows:
`home_menu_draw.h` `hmd_hint_verbs`); Display Time's are Back alone until confirm opens its slider (then Done).

Check: `notif_set_test`, 9 checks with 9 controls (the rows from the files, a refused one: `HUDO_CTL_ANY`; the
adjustment and its write: `HUDO_UI_CTL_SAVE_IN_NAV`; each row its own setting: `NSET_UI_CTL_ROW_BLIND`; Allow Pop-Up:
`NOTIF_CTL_POPUP_ALWAYS`; Show Preview: `NB_CTL_PREVIEW_FIXED`; Display Time: `NOTIF_CTL_TIME_FIXED`; one press flips a two-valued row, Display Time
still adjusts: `NSET_UI_CTL_TOGGLE_SLIDER`; the answer to the user's own action seen with pop-ups off:
`NOTIF_CTL_ANSWER_OBEYS`; a two-valued row's "Change" hint: `NSET_UI_CTL_NO_TOGGLE_HINT`), rc 0;
`ui_layout_test` and `wgp_screen_test` follow the new category (its rows, the notes' fit, the rail's order). Run once
on the final tree, rc 0: notif_set_test, notify_test, notif_draw_test, gclk_row_test, ui_layout_test,
wgp_screen_test, hud_test, menu_test, about_test, copy_show_test, copy_store_test, copy_draw_test, usb_sign_test;
`ariel_launcher` builds; after the toggle, notif_set_test and ui_layout_test again, rc 0. Not judged: the launcher's own calls on the board. `notif_set_test --png DIR`: the previews
(`captures/notif-settings/`).

### Notifications, step 4: the banner over a running title (2026-12-23, the previews approved by the author)

`sdk/PROPOSAL-notifications.md` step 4, option 5A; the rules in `DESIGN/overlays.md` "Notification banner over a title".
- **The box** (`launcher/notif_box.h`, new): `struct nb_box`, `nb_motion`, `nb_ctl` and the shared constants moved out
  of `notif_draw.h` unchanged, so the launcher's GPU drawing and the CPU one share one box; `nb_live_t_in` (the pop-up's
  first time, kept across the title's start) is `nb_live_turn`'s.
- **The store** (`notify.h`): `notif_quiet(s, types)`, the types that pop up never now (a bit per type,
  `NOTIF_QUIET_ALL`): a post of a quiet type is kept, unseen, never queued; setting it ends the one up now of a quiet
  type and takes those types out of the queue, none marked seen; lifting it pops none up later. Controls
  `NOTIF_CTL_QUIET_BLIND`, `NOTIF_CTL_QUIET_KEEPS` (step 2's gap: the pop-up runs out and is called seen).
- **The settings** (`notif_set.h`): `nset_title_quiet(v, drawn)`, each type set Not during games, every type when the
  banner has no layer over the title (Do Not Disturb, step 5, is the store's own flag instead, `notif_dnd`). The rows' notes now say what they do.
- **The loop** (`launcher.c`, `launcher/notif_live.h` new): `title_run_open` sets the quiet types around each
  `title_loop` (`notif_title_on` / `notif_title_off`); each turn of `title_loop` runs the store (`notif_turn`) and
  `nb_title_turn` lays the banner out once per change (`nb_layout` at the status page's `hud_corner`, whatever the
  HUD's level) and hands it over (`hud_live_nb_set`). The launcher's screens lay it out again when the title ends.
- **The thread** (`hud_live.h`; `launcher/notif_draw8.h` new): the box drawn once on the CPU into a picture
  (`nb8_render`: the layered shadow, the opaque glass card and its edge, the type icon baked from `icons.h` /
  `usb_sign.h` / `page_shapes.h` geometry, the lines in the launcher's atlas; at most 1600 x 640, the box at 2160
  lines), then each turn's alpha and slide (`nb_motion`) blitted over the layer (`nb8_blit`), once per vblank period
  while it moves, none at rest, taken away at its end by the thread itself. Order in the layer: dialog, banner, Home
  menu; the HUD composed under the layer. With nothing else on the layer only the rectangle around the banner's old
  and new places is cleared and written (`h->slid`, as the keyboard's move); the HUD is composed there only where that
  rectangle meets it. Every hand-over (the menu, the keyboard, the message, the saves, the banner) is now taken with
  `pthread_mutex_trylock`: a busy mutex leaves it for the next turn (`mu_busy`), so the thread never waits for the
  loop. The log line at the title's end adds the banner's pictures and drawings and the busy count.
- **A title's own icon** (2026-12-23, after the previews): a title's post carries its icon's pixels with the box
  (`notif_draw8.h` `struct nb8_icon`, straight RGBA8, `mark_px` square). `nb_title_turn` copies them once per
  hand-over (`notif_live.h` `nb_title_icon`): the title's Storage card (`lib_card_xy` `LIB_CARD_STORE`, 192 px at 1080
  lines) out of the launcher's atlas, its CPU copy (`launcher.c` `uimg`, `g_nb_art`: in RAM from the start to the
  end, under a title too), each pixel the texel its centre falls in (`ui_texel`, as the launcher's quad is sampled).
  `hud_live_nb_set` copies them under the mutex with the box; the thread takes them with the box (trylock) and
  `nb8_render` blends each texel at its alpha over the glass. No GPU read, no file read, no wait on the title's side;
  the thread never reads the atlas. Held under a title: three static `NB8_ICON_MAX` (128 px) square buffers, the
  loop's `nb_title.icon` and the thread's `nb_icon_in` / `nb_icon`, 64 KiB each (192 KiB), 16 KiB of each written at
  1080 lines. A title the library lacks, one with no icon0, or a column over 128 px (above 2160 lines): the empty
  square, as before.
- **The banner's picture** (`hud_live.h` `nb_pic`): `NB8_PIC_W` x `NB8_PIC_H` (1800 x 720) premultiplied ARGB8888
  pixels, 5 184 000 bytes (4.9 MiB), inside `struct hud_live` (the launcher's static `g_hud`, BSS): allocated for the
  launcher's life, held under a title too, whether a banner is up or not (only `pw` x `ph` of it written per box, at
  most 1508 x 532 at 3840 x 2160, 1608 x 567 at 4096 x 2304). With the HUD thread's shadow table (`notif_draw8.h`
  `nb8_sh`, static, (`NB8_SH_KMAX` + 1)^2 = 160 801 bytes) and the icon's 192 KiB, about 5.3 MiB held under a title.
- **The Home cue** was not drawn over a title in step 4; since step 5 it is (below).
  A box past the picture's bound (from about 2580 lines at 16:9: a two-line pop-up is 2010 x 559 at 5120 x 2880) is
  not drawn, and the pop-up is not marked seen (below; not judged on the board: no such mode there).
- **Review fixes** (2026-12-23): `seen` over a title only if the HUD thread drew it: the loop's store turn is
  `nb_title_store_turn` (`notif_live.h`), `notify.h` `notif_turn_drawn` with `hud_live_nb_drawn`, so a pop-up the
  thread never drew (no picture for its box) ends unseen, kept (control `NOTIF_CTL_SEEN_UNDRAWN`). New checks for what
  was claimed and not checked: one hand-over per change (`NB_CTL_HAND_EVERY`), the HUD's corner with the HUD off
  (`NB_CTL_HUD_OFF_NONE`), the empty square above 2160 lines (`NB_CTL_NO_MARK`). Seen here, fixed since
  (2026-12-23): at 16:10 (1920 x 1200, 3840 x 2400) `nb_place` put the card past the screen's right edge
  (card 1378..2100 on 1920 x 1200), as the grid was scaled by height only; `layout.h`'s `ui_grid_h` / `ui_grid_ox` /
  `ui_grid_oy` now fit the grid to a screen narrower than 16:9 and centre it.

Check: `notif_live_test` (new; run from `shell/`), 15 checks with 18 controls since the review fixes (17 with 21 since
the Home cue and the shadow, checks 15 and 16), rc 0: 1. drawn in the layer over the
title (the test's own control: nothing handed); 2. the per-type gate (`NOTIF_CTL_QUIET_BLIND`); 3. Allow Pop-Up off
(`NOTIF_CTL_POPUP_ALWAYS`); 4. apart from the HUD, 32 layouts (four corners at eight modes, 1024 x 600 to
3840 x 2160) and 72 drawings (four corners x three sizes x three modes, at level 3 and with the HUD off), the HUD's
rectangle the HUD alone bit for bit (off: transparent), the box with the HUD off the level 3 one (`NB_CTL_HUD_BLIND`;
`NB_CTL_HUD_OFF_NONE`, 12 of 36 off boxes moved); 5. the Home menu over the banner (`HUD_LIVE_CTL_NB_OVER_MENU`); 6. the banner over a
title's keyboard, the HUD hidden (`HUD_LIVE_CTL_NB_UNDER_DLG`); 7. a pop-up crossing the title's start: whole and in
place at the first turn, gone at its own end with no hand-over, seen (the test's own control: handed anew;
`HUD_LIVE_CTL_NB_STAYS`); 8a / 8b. `seen` honest for a quiet type and with no layer (`NOTIF_CTL_QUIET_KEEPS`; the
test's own: no quiet types); 9. 13 drawings in the slide-in, none at rest, nothing written outside the banner's reach
(`HUD_LIVE_CTL_NB_EVERY`, `HUD_LIVE_CTL_NB_WHOLE`); 10. the turn returns at once with the mutex held
(`HUD_LIVE_CTL_MU_LOCK`); 11 (2026-12-23, the title's icon): a title's post hands the thread its 64 px icon, every
texel the one the launcher's own quad (`nb_mark_draw`) samples, every opaque texel's colour exact on the screen, the
whole screen the reference; a system post its type icon, no title icon (`NB_CTL_ICON_DROP`: the icon not handed,
the empty square: 4048 of 4048 opaque texels wrong); 12. one hand-over per change, 4 in about 7 s of 1 ms turns
(start, post, corner, end), none at rest (`NB_CTL_HAND_EVERY`: 6120); 13. on 4096 x 2304 a title's post (column
136 px, over 128) has no icon handed and the thread's picture is the empty square's bit for bit (`NB_CTL_NO_MARK`);
14. on 5120 x 2880 the box (2010 x 559) is never drawn and its pop-up ends unseen, kept (`NOTIF_CTL_SEEN_UNDRAWN`).
Run once on the final tree, rc 0: notif_live_test, notify_test, notif_draw_test,
notif_set_test, hud_test, ui_layout_test, wgp_screen_test; `ariel_launcher` builds. `notif_live_test --png DIR`: the
previews (`captures/notif-over-title/`; since the icon also `banner-title-icon-1920.png`, a title's post). Not judged: the board (the author's batch), the previews' look (the author's).

### Notifications, step 5: the notification list behind the bell (2026-12-23, the previews approved by the author)

`sdk/PROPOSAL-notifications.md` step 5, option 6A as amended 2026-12-23: the list is behind a bell button beside the
power button, with an unseen counter, that expands a panel (the author's place: no Settings category and no Home menu
row, so the primary menus do not grow). The rules in `DESIGN/screens.md` "The notification list", the look in
`DESIGN/components.md` "Notification bell" and `DESIGN/overlays.md` "Home menu" (every look Ariel's).
- **The store** (`notify.h`): `notif_dnd(s, on)` (Do Not Disturb, `s->dnd`, not kept: a new store starts off; on, the
  one up ends unseen and the queue empties; a post is kept unseen and never queued; a dialog's answer,
  `notif_post_answer`, still pops up), `notif_find`, `notif_open` (marks it seen), `notif_delete` (the one up ends at
  once, out of the queue), `notif_clear`, `notif_unseen`. Controls `NOTIF_CTL_DND_BLIND`, `NOTIF_CTL_DELETE_UP`.
- **The rules** (`launcher/notif_list.h`, new): `struct nl_ui` (the place: list, opened, Options, the question; the
  focus kept by id, `sel_id`, so it follows its notification when others come or go; a window of `NL_SHOWN` 7),
  `nl_nav` (one press: up / down, confirm, back, Square, Options), `nl_cue_open` (the Home cue), `nl_view` (what both
  drawings read: the rows newest first, the source line, the unseen count), `nl_unseen` (the counter's number).
  Controls `NL_CTL_*`.
- **The layout** (`launcher/notif_panel.h`, new): the counter (`nlp_badge_text`: "1" to "9", then "9+", none at 0;
  `nlp_badge` / `nlp_badge_rows`: its box, 28 px tall, on the disc's rim above the icon, its right edge the bell's,
  its bottom on the icon's top, y 34 to 62 at 1080 lines; `nlp_badge_ink` / `nlp_badge_pen`: the digits' ink centred
  both ways, 7 px beside the ink, so "3" is a 28 px circle and "9+" 44 px wide) and the panel (`nlp_layout`: its box,
  items, the question's or note's lines, the opened notification, the foot), made once for both painters so the two
  places match. `layout.h` holds `UI_BELL_X`, `UI_BADGE_H` / `_PAD_X` / `_DY`, `UI_NLP_W`. Controls
  `NLP_CTL_BADGE_ZERO`, `NLP_CTL_NO_CAP`, `NLP_CTL_ON_ICON`.
- **On the launcher's screens** (`home.h`, `launcher/notif_list_draw.h` new): `struct state` gains `bell_on` (the
  bar's focus on the bell), `nlp` (its panel open), `nlp_in` / `nlp_e` (the opening); `bar_pos_bell` puts the bell
  `UI_PWR_GAP` left of the power button and the status pill left of the bell (only with a store, `nstore`, so states
  without one lay out as before); `bar_draw` calls `bell_draw` (the disc, `ICON_BELL` from the set's atlas row, the
  counter: corners in the image list after the icon, the rest in the text list, above the icon); the bar's
  moves (`ui_nav`): past Settings' tab the bell, right the power button, left back, down the tab, Select
  `nav_panel_open`; `nav_panel` takes every input while the panel is open (`NAV_NOTIF_LIST` when the store changed;
  back on the list closes it, the focus on the bell); `nlp_scene` (from `scene`, after the power menu) cuts what is
  under the box and draws the menu glass, the items, the `PS_DOT` unseen mark, the foot and the hints; while
  `nlp_in`, its quads move 8 px down and fade in from alpha 0 at the factor (`ui_move_quads`, `mc`, the lists' `e`;
  only when every list's `e` is 0). `ui_open_notif` (the Home cue) opens the panel on the notification, the section
  kept. `launcher.c`: Square and Options reach the panel only (`nl_keys` while `st.nlp`), the opening's factor
  (`move_factor` from the frame the panel opened; `--no-move`: at once), `state_eq` and the reference's copy know
  the new fields, `nb_show_cue` on. Settings keeps its nine categories.
- **The Home menu** (`home_menu.h`, `home_menu_draw.h`): its seven rows unchanged; `bell` (the focus on the bell): Up
  from Resume, Down back, Cross opens `HM_LIST` (the panel), Circle on the list returns to the bell; `hm_home_notif`
  opens the menu straight on the panel with the banner's notification opened. Over a title it does so when the HUD's
  thread drew the banner; over Home with a title kept open, when the launcher drew it (`home_open.h` `ho_step`,
  `in.notif`; the review fix of 2026-12-23: before it Home there opened the menu on Resume). `hmd_bell` (the disc,
  the icon sampled 4 x 4 a pixel with `icon_inside`, the counter) and `hmd_nlp` (the same layout) draw on the CPU in
  the HUD thread's layer from the menu's copy (the copy's `nstore` only tested against NULL): the same trylock
  hand-overs as the rest of the menu, the title never waits. While the panel is open the rows and the side panel are
  not drawn under it. No motion there (the menu has none yet).
- **pad_ctl** (`pad_ctl.h`): the bar's `focus=4 item="Notifications"` on the bell (the power button keeps 3); the
  layers `notif-list|notif-open|notif-options|notif-delete-all` while the panel is open, with the focused row and its
  name; over a title `menu=menu:bell`, `menu=rail:<group>` (the focus on a group's name:
  `game`, `performance`, `hud`, `patches`; 2026-12-29) and `menu=notif-<list|open|options|delete-all>:<focus>`.

Check: `notif_list_test` (run from the repository root), 15 checks with 15 controls, rc 0 (the list in its header):
Do Not Disturb, newest first, the focus by id, Square deletes one, a deleted pop-up ends, Delete All asks first,
opening marks seen, the unseen mark in both drawings, the Home cue opens it, the counter counts and hides at 0, its
"9+" cap, the bell opens the panel (with its opening's moving quads), back gives the focus back to the bell, the
removed entries are gone, the counter clears the icon (no ink in the icon's box with the bell focused, both drawings).
`home_open_test`: Home with the banner drawn over Home (a title kept open) opens the menu on the bell's panel with
that notification opened and seen; with no banner the menu on Resume, the notification unseen (control
`HO_CTL_NO_CUE`: the menu on Resume). `pad_ctl_test`: the bell on the bar, the panel's four places, over a title the
menu's bell and its panel (control `PAD_CTL_MUTATION 9`: none of them named, `make check-pad-ctl`).
`--png DIR`: the previews (`captures/notif-list/`: bell-badge, bell-focused, bell-no-badge, bell-badge-9plus, panel, panel-2560, panel-empty, panel-options, panel-delete-all, panel-opened, panel-dnd, over-title-menu,
over-title-bell, over-title-panel; the bell's and the over-title menu's with a `-zoom` crop, three times over). Not judged: the board (the author's batch), the previews' look (the author's), the
prototype (`shell/design/home.html` has no bell yet, so `ui_layout_test`'s prototype checks do not cover it).

### Notifications: the banner's shadow as one smooth profile (2026-12-23)

The banner's Floating glass shadow (`0 24px 56px rgba(0, 0, 0, .45)`) was 8 stacked rounded layers, 8 hard steps of
about 18/255 each (Mach bands on the dark ground). It is now one profile, `launcher/shadow.h`: the CSS blur (a
Gaussian of sigma = blur / 2, 28 px at 1080 lines) of the card's rounded rectangle (radius 22, the menu's), one
corner as a quadrant, A0 (Phi(px / sigma) Phi(py / sigma) - M), M the round corner's part integrated row by row, each
texel round(255 A) at its pixel's centre; its reach e = 74 px at 1080 lines (the least where it rounds to 0), a
region of 2k + 1 = 297 px (k = 2e) square: the four corners and the straight edge's profile in the middle row and
column. It is made at the grid's height (`ui_grid_h`, the atlas's own: no sample scaling), on the CPU, once:
`lib_atlas_build` bakes it right of the icon set (`lib_sh_xy`, 7 ms at 1080 lines, 47 ms at 2160), white at its
alpha; there is no checked-in file and no build step. The GPU draws it as nine quads of that region over the
shadow's box, the card grown by e and moved 24 px down (`notif_draw.h nb_sh_quads`: the corners 1:1, each cut to the
box's half when the box is under 2k, the edges one texel stretched, the middle), then cut under the card as before
(`ui_cut` now cuts a quad whose scaled axis is one texel stretched across); 14 quads after the cut for a 122 px card,
61 before. Over a title the HUD thread makes the same bytes once per height (`notif_draw8.h nb8_sh_table`) and reads,
per pixel, the texel the nine quads give it (`shadow.h nb_sh_map`). The box grew from 39 to 74 px past the card; the
HUD thread's picture bound is now 1800 x 720 (it was 1600 x 640), so the box still fits up to about 2580 lines. Left
out against CSS: where the card is shorter than the blur, the far edge's part, at most about 4/255 beside an 82 px
card (as the layers left out). The old layers stay as the control `NB_CTL_SHADOW_STEPS`.

Check: `notif_live_test` check 16, three card heights (82, 122, 158 at 1080), the HUD at all four corners, on
1280 x 720, 1920 x 1080, 2560 x 1080, 1920 x 1200 (grid 1080), 2560 x 1440 and 4096 x 2304 (the atlas baked per grid),
over white: along five lines from the card outward never darker and no step between neighbours over
floor(slope + 1) + 1, slope = 255 x .45 / (sigma sqrt (2 pi)), sigma = 28 gh / 1080 (one rounding of the texel, one of
the drawing): 4/255 at 720 lines, 3 at 1080 and 1440, 2 at 2304 (largest seen 3, 2, 2, 1), on the launcher's
drawing (the GPU's reference) and the HUD thread's; over white and the ground the two within 1/255 outside the card
(seen: 0). Controls: `NB_CTL_SHADOW_STEPS` on both (steps of 18: fails), on the HUD thread's alone (not alike: fails).
`ui_cpu_test`'s atlas width counts the region. Not judged: the board (the author's batch), the look (the author's).

### The system update: `ariel-system-update` (2026-12-26, `sdk/PROPOSAL-system-update.md` steps 4 and 5)

A separate program, as `ariel_copy` is: the launcher starts it, and it runs the same from SSH. `check`
asks the latest GitHub release for `arielos-update.txt` and compares its version with `/etc/arielos-version`;
`download` asks again, then fetches the system file into `/run/ariel/update/` (RAM), checked by size, SHA-256 and its
`MZ` before it gets its name, and leaves the manifest beside it. `install` checks that file again against that manifest,
without the network, and runs `/usr/bin/ariel-update FILE SHA256` (`os/README/boot-system.md`); it never restarts the
board, and nothing stops it after its line "state installing". The manifest's reader is `update_manifest.h` (no I/O; the
format: `os/release.sh`, above `cmd_manifest`). The protocol, the statuses, what is trusted and why the test options
are safe are in `ariel_system_update.c`'s header. For example:

    ariel-system-update 1 check 0.1.1          ariel-system-update 1 download 0.1.1
    state checking                             state checking
    end update 0.1.2 41116672                  update 0.1.2 41116672
                                               state downloading
                                               progress 0 41116672
                                               progress 41116672 41116672
                                               end ready 0.1.2 41116672 /run/ariel/update/arielos-0.1.2.efi

    ariel-system-update 1 install 0.1.1        ariel-system-update 1 install 0.1.1
    state installing                           state installing
    end installed 0.1.2                        end refused the running system ... is not marked good yet (...)

Check (`make check-system-update`, part of `make check`; about 30 s): `update_manifest_test`, each refusal of the format with
samples that must be refused for it and near ones that must be taken, each rule turned off in turn as its control;
`system_update_test.py`, 55 cases, against HTTPS servers on 127.0.0.1 with certificates made at the start, no internet
needed, and with folders as USB drives, and 65 controls (a copy of the source with one check broken, which its case must see); one that cannot run here is
said and counted as not run. The container needs
`libcurl-devel`. `install` runs a stand-in for `ariel-update`, and in one case the overlay's own on a folder in place of the
boot partition. Not judged: the image (not built), the board, GitHub's own two redirects.

**The launcher's side** (`launcher/update_run.h`, `system/libs/update_state.h`): one state for a screen
(`enum upd_at`), the figures, every failure with a sentence for the user and whether trying again makes sense, no install
with a title open. The version and the bytes shown are always those of what the state names. While a file is in RAM, a
cancel and a dismissed failure (`upd_dismiss`) lead back to it, whatever a later check found; a check that finds another
version still shows that one. When the program dies while `ariel-update` writes, the result is not known and is said so;
trying again finds it out, or asks for a new download when the file was already removed (after a restart of the launcher, for a new check); a restart shows it too. Until nothing
of an install that failed writes any more (also when `ariel-update` was killed and the `cp` it started goes on), no
title starts and Restart and Power off stay off: who writes keeps the download folder's lock, which the launcher looks at
when the install ends, then once a second (`upd_look`), and once when it starts, for an install begun before PID 1 started
it again (`upd_found`).
An update can also come from a USB drive (`sdk/PROPOSAL-system-update-usb.md`): a check or a download is given its source, and the
source, the drive's slot and its name (`upd_run.from`) stay with the version, the file in RAM or the failure they gave; `upd_fail_text`
words a failure by its source. The page does not offer it yet: the contract for the UI track is `UPDATE-USB-UI.md`.
`launcher.c` does what needs no screen: once per start of the board, when the launcher is up and the network has had an address for 5 s, it asks for a new version (Settings' value `update-check`, on by default); a new one
gives one notification, any failure is silent. When the previous system came back (`/run/ariel/system-returned`), it says
so once per event. 
**The page** (`launcher/update_screen.h`, `launcher/update_draw.h`; `DESIGN/screens.md` "Settings, System Software"): Settings >
System > System Software. The navigation only asks (`NAV_UPDATE`), `launcher.c` `update_act` does it, and `update_page_turn` draws
again what changed. While `upd_holds` says so, `play_refused` starts no title and Restart and Power off are off (`home.h` `ui_power_rule`).
Check: `update_screen_test`, 18 checks, 16 controls: the rules and the drawing at 1920 and 2560, on states set by hand.
`--dump-update STATE[:ROW]` draws each state. In QEMU the image's launcher made a whole update through the page,
by its buttons (2026-12-27, `os/image/update-screen-test.sh`), on a card that draws nothing. On the board
(2026-12-28) the page asked the real GitHub twice and said that the server does not have the update (404: 0.1.0 has no manifest), and the
setting was saved. Not judged: an update through the page on the board, and in `launcher.c` what is held during an install.

Check of the state: `update_run_test`, 37 checks, 53 controls: against a stand-in (also killed, it or the process it started, while a child holds the lock), and every sequence of up to 4 operations with no process. Not judged: `launcher.c`'s loop (it needs the screen).

### A title's Patches: the title page and the Home menu (2026-12-27, the previews approved by the author)

One screen in two places (`DESIGN/screens.md` "Patches"): the title page's Options and the Home menu over a title. A row
is an optional change to a title, from the title track's option files.

- `launcher/patches.h`: the state, the rules and every string, no drawing. The rows come from a source (`struct
  patch_src`: count, gen, row, value, step); no title, patch or number of rows is fixed in the code.
- `launcher/patches_draw.h` (GPU quads, the page) and `home_menu_draw.h` `hmd_patches` (CPU canvas, over a title) draw the
  same `struct patch_view`. The HUD's thread reads its copy only, never the source.
- The right stick reads a long note (`patches_stick`, `hm_stick`), with the on-screen keyboard's still zone
  (`osk_move.h`). Over a title the stick does not reach the title: `system/libs/pad.c` `intercept()` answers a neutral
  record while the menu is up.
- `launcher/patches_tune.h` connects it (2026-12-27): the source over the title track's `title_tune.h`. The launcher has a
  title's files looked at again when its page opens, writes the choices when the screen closes in either place, and tells
  of a save that failed in a pop-up ("The titles' options were not saved": the frame-rate caps are in the file too;
  once, until a save succeeds),
  over a title too. A step with no room for it (memory, or the file at its cap) changes nothing, and the panel says so. The save is the whole
  file's, so the panel's sentence is about "the last changes", on every row, until a save succeeds. A choices' file that could not be read
  at the start is never written: a choice made then is said the same way (not under `--games`, memory only on purpose). Why a
  patch was left out at the last start (`last`) is said of the value the title was started with, not of one chosen since;
  after the title's end, that value is not known when its rows were read again (its files changed) or when it is the first one, and nothing is said.
- A title updated since its patches last applied, with none for what it is now: "Patches are off: this version was not
  tested", once for each version, with the title's name and icon, on the launcher's screens (`patches_updated_turn`).
- The made-up rows (`launcher/patches_sample.h`) are for `patches_test` and `--dump-patches N[:cAT|:rAT[:LINE]]` only.

Both screens follow the source's `gen` each turn, so a value changed in one shows in the other, and a save that fails
later is said. An input looks at it first, and does nothing in the turn the focused row or category goes: the new focus is
drawn before anything can act on it (over a title, by the HUD's thread: `hud_live_menu_drawn`). A library read again
closes the page's screen, and that turn's input does nothing. In the Home menu a direction held since before
the loss was found, or pressed in that turn, is pressed again to count: it was meant for the old focus. On the page a change always counts
from the next start, also for a patch that the Home menu can change at once.

`patches_test` (from `shell/`): 30 checks, 31 controls; `--png DIR` writes the Home menu's previews.
`make -C shell check-patches-tune`: the screen over the real functions, option file and choices' file, 10 controls. Its
launcher hooks (the page's look, the pop-ups) are only compiled, not judged by a test. Not run on the board:
the stick's speed and the drawing's cost over a running title.

### The Home menu's groups (2026-12-29, the look approved by the author)

The rows of the Home menu over a title stand in groups, named in the rail: Game (Resume, Close game), Performance (the
frame rate cap), HUD (level, opacity, size, position), Patches. A group with no row is not there. The look is
`DESIGN/overlays.md` "Home menu"; the prototype's own menu (`design/home.html`) is the approved one.

- **The rules** (`launcher/home_menu.h`): `group`, `rail` (the focus on the group's name), `HM_GROUP_OF`, `hm_group_on`.
  Every opening is on Resume in Game. With one category of patches they are the Patches group's rows; with more, each
  category is a row (`patches.h` `patch_view.g`) that opens the Patches screen on its first patch; Circle there goes to
  the categories, then to the menu. `hm_shoulder`: L1 / R1 to the group before / after, as the launcher's sections; both
  of the launcher's paths hand every pad state over whole (`launcher.c` `menu_pad`, `nav.seen`). The launcher has no keyboard input.
- **The drawing** (`launcher/home_menu_draw.h`): the title's name in Headline at (276, 46), cut 24 px before the bell; the
  rail's fill quiet or focused; the rows' glass at 70 % while the focus is in the rail; the bell's text in the panel in
  every group. No source line in any panel. `patch_view.headed`: the heading "Patches" and its room, on the Patches
  screens only, so the one category's rows start at the column's top and scroll from there (`pt_row_y`, `pt_window`).
  The veil is 80 % (`HMD_VEIL`), a resting row has a 1 px edge, a list's focused row is drawn last (its ring whole), the
  question cuts the name alone (`hmd_question`), the words say "game" (the critique of 2026-12-29, the author's choice).
  `patches.h` says "title" on the page and "game" here (`from_page`). L1 / R1 have no hint: no launcher screen draws one.
  A still menu asks for no drawing (`home_menu_draw` returns 0).
- **Pad control**: `menu=rail:<group>` while the focus is in the rail, `menu=menu:<row>` in the rows.
- **Checks**: `menu_test` (the head, the rail's three states, the hints, no source line, the edges and the veil, the ring,
  the question, L1 / R1, every string drawn; the prototype measured again,
  `design/measure/hmenu-1920.txt`) and `patches_test` (the categories' rows, one category's rows, the panels,
  a category opened on its first patch, the three lists' edges and ring, the strings), a control each. Not judged: the board.

### The Package Installer's list (2026-12-29, `sdk/PROPOSAL-pkg-install.md` 4A, `sdk/CONTRACT-package-installer.md`)

`launcher/pkg_list.h`, the state only: no drawing, no queue, no Installation Location. In the launcher: `launcher/pkg_wire.h`, below.

- **For the page:** once a turn, after `slow_turn`, `pkg_list_turn` gives a `struct pkg_view`: the sources, the shown one, its rows in
  order. `pkg_list_show` changes the source, `pkg_list_icon` gives a row's picture (RGBA, the side in `cfg.side`, 256 at most), `pkg_focus_set` and
  `pkg_focus_turn` keep the focus on its file, `pkg_list_stop` is the page's end, `pkg_list_free` gives the memory back before a title starts.
- **Sources:** each USB drive's top folder, then `/data/pkg`. Regular files named `*.pkg` or `*.exfat`, no links, no hidden ones, 256 at most.
- **Icons:** only the shown source's are held (64 MiB at most), none with the page closed. Shown again, each package is looked at again for its
  icon alone; the row does not change meanwhile.
- **Another source** waits for the job under way, which is told to end: up to 15 s when it is stuck in the kernel. `known` is false meanwhile
  when that source was never read.
- **The menu's thread touches no file:** one job at a time (`docs/slow-drives.md`) reads the folder every 2 s or looks at one file. A file is
  looked at once, and again only when its size, time or inode changes and then stands still for one read of the folder.
- **`launcher/pkg_look.h`** looks at one: an exFAT image by its first bytes; anything else by `pkg-check --list`, the program that
  `ariel_copy` runs, without what only a copy needs. It also gives the kind, and what a refused package has in clear: `param.json`, `icon0.png`.
- **`pkg-check` is not trusted:** 10 s for a package, `param.json` 1 MiB, the icon 4 MiB and 1024 px a side. One that hangs, ends or
  says what cannot be costs its own row: `refused`, `io`. It ends with the launcher, even in a loop, and has 10 s of CPU.
- **A file that cannot be opened** is `refused`, `io`, with its errno in `pkg_row.io`, and is looked at again once each time the page opens,
  after the files that did not fail. So is one whose look did not end in the drive's 15 s (`io` 0), and an icon that could not be read again (its row stays).
- **One damaged file** (its `fstatat` fails, another's does not) does not stop the list: its row stays as it was, or, with none, it is left out,
  because neither its size nor that it is a file is known. A folder that cannot be read, or whose every file fails, keeps the rows of the last read, and
  the drive is tried (`slow_ask`).
- **Names** go up to 765 bytes: vfat, exFAT and NTFS give 255 UTF-16 units. A longer one is left out.
- **Which file a row is** (`pkg_row.was`): its folder's mount, its inode (not on FAT and exFAT), its size and time, for its deletion. The file of a deletion that runs is not looked at.
- `not-a-title` is told in the list for a package: `pkg-check` knows it. For an exFAT image only the install does.

`pkg_list_test`: 35 tests, 34 controls and no descriptor or icon left after each, packages of `os/image/pkg-make.c` through the real `pkg-check`, and `pkg_check_fake.c` for the lies.
A drive that stops while a file is opened is imitated (an `open` that does not return). Not judged: a real one (state D), the board.

### The Package Installer's queue (2026-12-29, `sdk/CONTRACT-package-installer.md` sections 5, 6 and 9)

`launcher/pkg_queue.h`, the state only: no drawing and no text. In the launcher: `launcher/pkg_wire.h`, below. `launcher/copy_run.h` runs
`ariel_copy install <file> <storage>` as it runs a copy, and reads its `blocks` line; an install shows no toast of a copy.

- **Ask:** `pkg_queue_add` with a row of the list, its source and the location (`struct pkg_place`): 0, or the reason (`enum pkg_reason`). It
  looks at no file. A location or a source that does not answer is `location-missing` or `source-gone`. The room compared is the location's now, without what
  the jobs before it will take: `ariel_copy` looks again at the job's turn.
- **Asked for twice:** a file or a title id that is in the queue is `busy`, and the job there stays as it was. So is a full queue (64), and a row still `reading`.
- **Turn:** `pkg_queue_turn`, after `slow_turn` and right after the `copy_poll` of the launcher's one `struct copy_run`, before Storage can start one there. It starts the next job when nothing
  runs there and the caller does not `hold` it (a title open, the report being saved, the start's sweep, an answer of Storage that waits, a delete's end held
  on the screen for a second, the launcher's stop, the library being read again), one turn after the last run ended, so that the mounts are read in between. It returns each job that ended, once.
  Two things do not depend on the caller: a run that is not the job's is never read or signalled, and nothing starts for a second after a delete that ended ok.
- **What is drawn:** `job[0 .. n - 1]`, the running one first; `pkg_queue_mark` gives a row its `queued` (with its place) or `installing`.
- **Cancel:** `pkg_queue_cancel`, by source and file. No for a job that is `finishing`, unless it is paused. The end comes from a turn. A cancel that comes before
  `ariel_copy` takes signals is `cancelled` too (`copy_run.h`, for a copy as well).
- **A drive changed in its slot** is not the one the job was given: `location-missing` at its turn, `source-gone` at once. The internal SSD is only looked for,
  because each write there mounts it anew. While the job runs or is paused that is `ariel_copy`'s to see: it is given `pkg_place.id` as `--to`. A location with no `id` is refused.
- **A disk image's title id** is known only once it is mounted. When the library has it, on any storage, the install is stopped before its copy: `already-installed`.
- **The title in its place** is `done`, whatever came after `state closing`: `ariel_copy` killed, its drive not closed, or pulled. Cut between `state swapping` and
  that line, or its end not seen, the job is `failed`, `io 0`, with `maybe`: the title may be there, and the text may not say that nothing was installed.
- **A package's file deleted:** `pkg_queue_delete`, on a row of any state: a job with `remove`, before the installs that wait. Refused, `busy`, while the shared run goes or the
  file is in the queue. It begins once the list's look at that file ended (`pkg_queue.list`): a deleted file that is still open would keep its drive from being closed.
- **A drive that stops answering under the running job:** `pkg_queue_stores` gives the job's drives, for the launcher's probes (`slow_ask_all`). The queue times nothing.

`pkg_queue_test`: 42 tests and 65 controls, no child or descriptor left after each. 31 use a stand-in of `ariel_copy` (the test itself); eleven the real one with the
real `pkg-check`: a package installed, one cancelled in the middle and as it starts, one with a damaged block, the target changed before it is opened and in the middle
(another folder on another mount: no drive is mounted), the SSD by its file system, and one cut after its swap; a file deleted, one changed since, a drive not closed after it. Not judged: an exFAT image through the real `ariel_copy`, the board.

### The Installation Location (2026-12-29, `sdk/CONTRACT-package-installer.md` section 4)

`launcher/pkg_place.h`, the state only: no drawing. In the launcher: `launcher/pkg_wire.h`, below. It gives the `struct pkg_place` that the queue takes.

- **For the page:** `pkg_loc_turn`, once a turn after `slow_turn`, keeps `pkg_loc.view`: the choices, which one is the location (`at`, -1 when it is not there), which one
  is `ARIEL-GAMES` (`games`), and the location itself (`now`). `known` is false until every storage there was read: `missing` is not to be shown then.
- **Choices**, in Storage's order and with its names: Console storage, the internal SSD when mounted, each USB drive by its slot. `ARIEL-GAMES` is `USB drive 8`, as in Storage.
  NTFS is never one. `can` is `read-only` for a drive marked as not closed or a read-only device (`usb-write` refuses it), and for the SSD after `ext1-write` left its BLOCKED file.
- **Setting:** `pkg_loc_set` with a choice as it was drawn: 0, or `location-missing`, `read-only`, `io` (not written), and then nothing changed. It is `install-location` beside the HUD's files, one line,
  written as they are, on the menu's thread too (two `fsync`s on the system's disk; a power cut leaves the old line or the new one). No file, or one that is not one of its lines, whole, is the
  default. One that is there and cannot be read chooses nothing: `missing`, named "The chosen location", until one is chosen; the same after a write that failed (`io`) when the file cannot be read then.
- **Which drive:** a USB drive is its file system and its volume's serial, the UUID `blkid` shows, read from the device's first sector once for each mount, and once more when a write there is over
  (it may have left the drive marked). Not every second, so that a hard disk can sleep, nor while it is written: the mark is then the write's own. A drive replaced with no change in mountinfo's id
  and device is told by the mount's own identity, and a serial is kept only with the identity it was read under. Console storage and the internal SSD are remembered as places (`console`, `ext1`),
  whichever disk is in the console.
- **Default:** `ARIEL-GAMES` when `/mnt/usb7` is a partition of the disk in `/run/ariel/system-disk`, else Console storage: an installed system, and a live disk too small or too old to have it.
- **Not there:** `missing`, or `not-answering`; the setting stays and nothing takes its place. The same volume in another slot is found again.
- **Two volumes with one serial** (a disk copied block by block): the one chosen since the launcher started, while it is mounted. One only found by its serial is the location while it is alone;
  once two were seen none is, `missing`, until one is chosen again.
  A FAT volume with no serial is the location until it is unmounted.
- **The internal SSD while it is written:** `ext1-write` takes it off and puts it back at both ends of a write. While a delete works there or the launcher's `ariel_copy` goes (`pkg_loc_open` is given
  its `struct copy_run`), the SSD stays as it was.
- **The menu's thread touches no drive:** one job a second (`docs/slow-drives.md`), for the room and the identity.

`pkg_place_test`: 28 tests and 40 controls, no descriptor left after each. Drives said by a file, one that does not return, the setting's write cut at each step, the place handed to the queue and installed by the real
`ariel_copy`, on the SSD too, taken off and put back by a stand-in of `ext1-write`; the first sectors read are counted. Two tests mount FAT volumes from loop devices, one compares the serial with `blkid`'s; they need
`docker run --privileged` and say `[not run]` without it. Not judged: a mounted exFAT volume (the
PC's kernel has no exFAT; the serial's place was compared once with `blkid` on an image of `mkfs.exfat`), the board.

### The Package Installer in the launcher (2026-12-29, `sdk/CONTRACT-package-installer.md` sections 5, 6 and 9)

`launcher/pkg_wire.h`: the list, the queue and the location as one thing that `launcher.c` turns and the page asks. No drawing and no input: the page is `launcher/pkg_draw.h`, below. Its first
comment says when each call is made.

- **Opened** with the default library alone, after `slow_open`. Without it (`--games`, `--no-games`) every call does nothing.
- **One turn:** `slow_turn`, `pkg_wire_drives` (the location, then the list), `copy_turn` (the shared run's poll), `pkg_wire_turn` (the queue), then what else can start a run there: Storage's answer, the
  start's sweep. With the queue after them, a job's end would be read from another's run.
- **What holds the queue** (`struct pkg_wire_now`): the launcher's stop, a title open or its launch screen, the report being saved, an answer of Storage, its end still on the screen, the start's sweep not done,
  the system update, the library being read after a run. Only a new job waits; the one that runs goes on.
- **A run of the queue is not a title's copy:** Storage's bar, the title's page and its Options show nothing for it. Its lines, its refusals and the failed runs' log name the job: the package's name, a deletion's
  file. A job that never started has its own line there, "not started: <reason>".
- **The internal SSD:** an install there is a guarded run (`launcher/ssd_guard.h`), as a delete, because `ext1-write` takes the SSD off at both ends of it. Its readers go first, and for the whole install, minutes, the
  library is not read again, the SSD's pictures and sizes wait, and a title kept there does not start: it says why.
- **A title starts:** the list's memory is given back and its jobs end; none begins until the title is over, with Home in front too. The run is paused and goes on as a copy. The sources still follow the mounts.
- **An end** is told once by a notification (`pkg_screen.h` `pks_note_end`, below); this file's own line, in the contract's words, goes to the log. A long name is cut, never the words after it.

`pkg_wire_test`: 15 tests, 26 controls, no child, job or descriptor left after each, on a stand-in of `ariel_copy` (the test itself). Its texts are looked for in the contract's file, and the order of the calls in
`launcher.c`'s text. Not judged: `launcher.c`'s loop itself (it needs the screen), the board.

### The Package Installer's screens (2026-12-29, `DESIGN/package-installer.md`)

`launcher/pkg_screen.h` holds the words and the rules, `launcher/pkg_draw.h` the drawing, `launcher/pkg_shapes.h` its baked shapes. The state comes from `pkg_wire.h`, above, and is only read.

- **Notifications:** `pks_note_end` makes a job's end and `pks_note_post` posts it with its mark (`launcher/notify.h` `enum notif_mark`: the type's icon, the warning triangle, the game's picture, a drive's count
  first). No file is read for the picture: the end of an installation waits up to 3 s for the library's own read (`launcher.c` `PKG_TOLD_NS`).
- **A drive plugged in:** `launcher/usb_sign.h` `usb_sign_turn_packs` holds a drive's result until its packages are counted, 5 s of the system screens' turns at most (`USB_PACKS_NS`), so that one banner says both.
- **A title that cannot run:** `launcher/home.h` `title_cannot_run`, true for a library entry whose package is a PS4 one (`launcher/title_exe.h` `title_is_ps4`). `launcher.c` `play_refused` asks it first, for every
  way to start. A PS4 game not recognised would open the launch screen and end there with `title_image.h`'s notice; a PS5 game taken for one could not be started at all.
- **Previews:** `--dump-note NAME` with `--dump` (`launcher/pkg_sample.h`, invented packages) draws one of those notifications, or `list`, all of them in the bell's panel.

| Check | What it covers | Result |
|---|---|---|
| `pkg_screen_test` | words, rules, the notes and their marks, random states and inputs | 54 checks, 54 controls |
| `pkg_draw_test` | the page's drawing: cuts, fades, bars, pictures, signature | 28 checks, 28 controls |
| `usb_sign_test` 8, 9 | one banner for a drive, and the longest wait | 11 checks, 12 controls in all |
| `notif_draw_test` 15, `notif_live_test` 17, `notif_list_test` 18 | the marks in the launcher's banner, over a title, and in the bell's panel | all pass |
| `ui_layout_test` 34c | a PS4 game's page: Play, the focus, the reason, the facts | 3 controls, of 132 in all |

Not judged: the board (`tests/plans/shell-kms.tests`, the `pkg-` cases).
