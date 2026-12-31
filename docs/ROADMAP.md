# Roadmap: from here to the mini console

Goal: the BC-250 becomes a small console. Power on, a launcher, pick a title with the gamepad,
play, return. The title gets a fixed slice of the machine and talks to the GPU through PM4 it
writes itself, as on the PS5, with no Vulkan. The last stage runs unmodified
PS5 titles on it (Part III).

The checklist is `TODO.md`. The full project definition is the local `PROJECT.md`. This file is
the line of the project: what the console contract needs, what is proven, and the order of
what comes next, with the reason for the order.

Last updated: 2026-12-28 (0.1.1); 2026-12-23 (the first public release's table); 2026-12-18 (its scope); 2026-12-03 (screenshots and video clips planned in section 6); before that 2026-11-12, after the course review (`docs/REVIEW-2026-11-12.md`). Phases 0 to 5
and the Phase 7 MVP slice are closed with tags (Phase 3 on 2026-11-05, Phases 4, 5 and the MVP on
2026-11-06); Part III runs since 2026-11-07, Phase 6 since 2026-11-10 on its own track. The two
contract rows still open both depend on Phase 6. The order of the correction sessions after the
review is the review's queue; the order of the work below is unchanged.

## The console contract

| Console property | Status | Evidence |
|---|---|---|
| The game owns its memory; no kernel allocation per frame | **proven** | Phase 1: fixed heaps, submissions with no BO list |
| The game writes the command buffer; the driver only schedules it | **proven** | Phase 1: PM4 recorder, ring, user fences |
| Fixed display buffers, flips on vblank | **proven** | Phase 1: 3600/3600 flips, 0 missed vblanks |
| Shaders compiled offline, loaded as data, never patched | **proven** for compute, legacy VS and PS; the NGG VS: code equal to RADV's, every Phase 3 draw right on the board | Phases 2 and 3: `.asb` blobs, ACO offline, code equal to RADV's |
| Draw calls with graphics state assembled by the game | **proven on the legacy VS path** up to an indexed, textured, depth-tested cube with vertex buffers and a constant buffer, offscreen and on screen. **The NGG path (the PS5's) is the default since 2026-11-05**: state equal to RADV's NGG passthrough on the CPU for the five draws; on the board every step 1-5 draw right, and a 192-triangle mesh across the subgroup boundaries with the same image at 64 / CU and 128 / WGP (`20261105-163749-phase3`, 137/137); on screen too (`20261105-185358-phase3-kms`, 4/4). Blending through the SDK's calls exact on the board | Phase 3 (tag `phase3-done`): state equal to RADV's register by register, the cube correct per pixel on the board and on screen; NGG: `tests/graphics/README/canonical-va-ngg.md`, "The NGG vertex stage" |
| A fixed clock for the title | **proven as a system tool** | Phase 4: `tools/remote/ariel-clock.sh` locks the governor's range for a plan (`#!clock`) and restores it byte for byte on every exit; every locked plan proves the state with a calibration case (`tests/perf/calib.h`); the title never touches it. On the Phase 6 image the system applies it at title launch |
| Telemetry and thermal cutoff | **proven in the workloads** | Phase 4: `tests/perf/telemetry.h` (temperature, PPT, throttle at 10 Hz; no sensor reads the clock) beside every workload, its CSV and the per-frame CSV (`frame_csv.h`); the cutoff (85 C, exit 7) stops a running workload (`od-cutoff`, `cu-cutoff`); a real trip at 85 C not reached (64 C at most under load) |
| Fixed CPU / GPU slice, RT kernel, no desktop | **started** 2026-11-10 on track `os`: the image boots in QEMU; its first boot on the board failed at DHCP (stopped since 2026-11-10; review R2) | Phase 6; `docs/MINI-SYSTEM.md` |
| Boot into a launcher, gamepad, audio, title launch | **the MVP slice done on Bazzite** (section 2a, 2026-11-06): gamepad input (the PS5 pad model, board 3/3); the launcher drawn with the SDK on screen (3/3); title launch by a DRM lease (4/4 and 1/1); audio out in the PS5's port model (a heard tone 5/5, the launcher's beep 3/3). Since 2026-11-09 the launcher lists and starts PS5 titles (Part III). Booting into it is the Phase 6 image | Phase 7; `shell/README.md`; `docs/BOARD-FACTS/input-and-display.md`, "Input devices"; `docs/BOARD-FACTS/sound-titles-image.md`, "Sound devices" |

## The first public release (scope decided by the author, 2026-12-18)

After the board batch B0 (`TODO/part1-phase6-image.md`, step 2b): the live USB disk as it ran
there (`sdk/PROPOSAL-ssd-install.md` steps 1-2b) is enough of a system for the first public
release. The table is what it needs beyond that, as of 2026-12-23: every item but the last (the release
itself) is on `main`. "To see on the board" means the author's tests by hand on the new image,
not done yet when the table was written. **0.1.0 is published** (tag `v0.1.0`, 2026-12-24); its notes:
`docs/RELEASE-NOTES-0.1.0.md`. The next version: "0.1.1", below.

| Item | Owner | Where |
|---|---|---|
| Saving an error report from the error screen (a zip on `ARIEL-GAMES`) | main (the report), UI track (the row) | `sdk/PROPOSAL-error-reports.md`, approved 2026-12-19; on `main`; saving passed on the board 2026-12-19; the row's final look to see on the board |
| The About page: the version, the author's credit, the projects Ariel stands on, and the third-party licence texts shipped inside the image (GPL software in it: the notices must travel with it) | main (the data, the notices, `sdk/PROPOSAL-about-data.md`, approved 2026-12-19), UI track (the page) | on `main` (commit of 2026-12-19; the contributors' list since 2026-12-22); to see on the board; `TODO/part1-phase7-ui-design-b.md` |
| Sony pads over USB (DualSense, DualShock 4), through the kernel's `hid-playstation` | main | `sdk/PROPOSAL-sony-pads.md`, approved 2026-12-19; **done**: the DualShock 4 passed on the board 2026-12-19; a DualSense never run |
| Known generic pads through SDL's `gamecontrollerdb` (zlib licence, entries matched by USB id) | main | `sdk/PROPOSAL-sdl-pads.md`, approved 2026-12-20; on `main`; to see on the board with a listed pad |
| The HUD's scale and position: settings beside its opacity (the three-column HUD is too large on the author's screen, B0; where it sits on the screen asked the same day) | UI track | on `main` (2026-12-19); seen on the board 2026-12-24 (the author); `TODO/part1-phase7-ui-design-b.md` |
| A loading sign while a plugged USB drive is read (it was about 10 s with nothing on screen) | main (the state, `sdk/PROPOSAL-usb-state.md`, approved 2026-12-19), UI track (the sign) | on `main` (2026-12-19); seen on the board 2026-12-24 (the author); `TODO/part1-phase7-ui-design-b.md` |
| The per-title frame-rate cap ("Frame Limiter": Off / 30 / 20 at 60 Hz, the console's `sceVideoOutSetFlipRate` rate forced by the system as a floor), in the overlay menu and the title's Options (added by the author, 2026-12-19) | power track (the mechanism, the stored setting, the menu's rules), UI track (the two rows) | `sdk/PROPOSAL-frame-rate-cap.md`, approved 2026-12-11; on `main`; the cap passed on the board 2026-12-19, headless (30 and 20 fps); the two rows seen on the board 2026-12-24 (the author); `TODO/power.md` S12 |
| The on-screen keyboard's cursor under a title: in title E, naming a new world, the cursor goes back to the left after the first letter and the next one lands before it (the author's test, 2026-12-22, image of 2026-12-20). Cause: the title does not read the first UpdateText after Open (it only answers it with its own caret), and Ariel sent none before the first letter (`research/libSceIme-spec.md`, "The first UpdateText") | main (`system/libs/ime.c`) | fixed in code 2026-12-22 (a CPU test joins the library and the launcher's rules); seen on the board 2026-12-24 (the author) |
| A system message asked by a title (`sceMsgDialogOpen` mode 3) stops the run (AR-203): title E, the friends tab of the create-world menu (the author's test, 2026-12-22) | main (the type, its source and the answer), UI track (the drawing) | fixed in code 2026-12-22 (type 6 only: a real dialog with one OK and Ariel's words, approved by the author; CPU tests); to see on the board before 0.1.0; item D3b, `TODO/part1-phase7-ui-design-a.md` |
| Notifications: the banner (over a title too), the list behind a bell, Settings > Notifications. Not in the scope of 2026-12-18; on `main`, so they ship with it. Trophies: the next version | UI track; main (a title's own request, step 3: not done, its text goes to the run's log) | on `main` 2026-12-23; seen on the board 2026-12-24 (the author); `sdk/PROPOSAL-notifications.md`, `TODO/part1-phase7-shell.md` |
| Delete for any user content on any storage, with its progress (the author, 2026-12-23) | main | on `main` 2026-12-23; deletes from the console's storage and from a real exFAT USB drive seen on the board 2026-12-24 (the author); from the internal SSD tried the same day and refused (a log to replay), still to see; `TODO/part1-phase7-ui-design-b/title-copy.md` |
| A USB drive that does not answer froze the launcher (seen on the board 2026-12-23) | main | the fix on `main` 2026-12-23, restart and power off included; PC and QEMU tests only, to see on the board; `shell/docs/slow-drives.md`, `TODO/part1-phase7-ui-design-b/title-copy.md` |
| Licences: the clean-room rewrite, the final sweep, `THIRD-PARTY.md` brought up to date | main | done, on `main` 2026-12-23; `research/clean-room/README.md` |
| The release itself: the sources archive (`make legal-info`) beside the image, the version set to `0.1.0`, the tag, the release notes | main, the author | done, tag `v0.1.0` of 2026-12-24; `docs/RELEASE-NOTES-0.1.0.md` |

Later, added over time: Bluetooth pads (no Bluetooth in the kernel or the image today), other
pad families (Nintendo: no `hid-nintendo`), remapping in Settings > Controllers.
Trophies on screen (a notice when one unlocks, then a trophies screen in the launcher): after the
release (the author, 2026-12-22); the runtime already keeps them, `TODO/part3-queue-history-optional.md`.

Paused until after the release (the author, 2026-12-18): the rest of the live and installed plan,
`sdk/PROPOSAL-ssd-install.md` steps 3-11 (the install on the internal SSD, backup and restore,
save sizes, the data version, `ariel-update` on the SSD and their screens). The work stopped after
step 2b and the board batch B0 (`TODO/part1-phase6-image.md`).

**No longer a blocker (2026-12-23):** the clean-room rewrite of the code the audits found derived
from AnyPS5 (GPL-2.0-only) is finished and on `main`; file by file, and what is left:
`research/clean-room/README.md`, "The state of each file" (`docs/DECISIONS.md` 2026-12-20).

Its number is **0.1.0** (Semantic Versioning, one version for the image and the SDK,
`docs/DECISIONS.md` 2026-12-20): the release commit set `0.1.0` in
`etc/arielos-version` and is tagged `v0.1.0` (annotated).

## 0.1.1

The system update and fixes only (the number: `docs/DECISIONS.md`, 2026-12-27). Its notes:
`docs/RELEASE-NOTES-0.1.1.md`.

| Item | State |
|---|---|
| The system updates itself, with a way back | in; the update from the published 0.1.0, one by the new updater (by hand) and the way back seen on the board 2026-12-28; `sdk/PROPOSAL-system-update.md` |
| The launcher on 4K, 1440p and 720p screens | in; the scaling seen on the board 2026-12-28, no such screen seen; `sdk/PROPOSAL-display-plane.md`, amendment 1 |
| A monitor that comes late; a restart after a kernel panic | in; the first tested in QEMU only; `os/README/boot-system.md` |
| libSceAcm's panner jobs | in; CPU tests only; `research/libSceAcm-spec.md` |

**Published on 2026-12-28.** The same day the board updated itself to it from the launcher's screen,
from the real GitHub. The next version's number is set when what goes into it is known (`docs/DECISIONS.md`, 2026-12-27).

## The next version

| Item | State |
|---|---|
| Patches: speed options per title, off by default | in; `docs/TITLE-PATCHES.md`, `sdk/PROPOSAL-title-speed-options.md` |
| The system's fonts (libSceFont), the CJK ones on the boot partition | in; every update brings them, inside the `.efi` (2026-12-28; tested and approved by the author (told on 2026-12-31)): `os/README/boot-fonts.md` |

## The order

### 1. Phase 3: done (tag `phase3-done`, 2026-11-05)

The textured cube with depth, offscreen per pixel and on screen. Its record: `tests/graphics/README/steps-4-5-cube.md`,
`docs/HISTORY/phase3.md`. Decided along the way (`docs/DECISIONS.md`): vertex input has the PS5 shape
(a table of strided vertex buffers plus an attribute layout fixed at compile time, the fetch
inside the vertex shader), and no call depends on legacy VS registers, so the vertex stage
becomes NGG without an API change.

### 2. After the cube (order approved 2026-11-05)

It replaces "NGG last, after HTILE".

| Order | Work | Why here |
|---|---|---|
| 1 | **NGG vertex stage**: passthrough, the PS5's subgroup size 64 and CU mode, `.asb` v6. **Done** 2026-11-05: steps 1 and 2 on the CPU (code and state = RADV's NGG passthrough); step 3, the board: the whole plan 137/137, the more-than-one-subgroup mesh included (the decision's condition met); `cube_kms` on screen with the NGG blob (`20261105-185358-phase3-kms`, 4/4) | It is the PS5's geometry path and RADV's default on this chip. Phase 4 / 5 numbers on the legacy path would measure a path no title uses |
| 2 | **Blending** (a blend control object). **Done** 2026-11-05 (`sdk/PROPOSAL-blend.md`, the PS5's one-word form, the default state's SX at 0 after the board probe showed the SX word is read): words = RADV's on the CPU; on the board the 27 cases exact and SX 0 changes no other image (`20261105-163749-phase3`) | The launcher needs it for text and UI; every title needs it |
| 3 | **Mip levels and non-linear color textures**. **Done** 2026-11-05 (the whole plan: see `TODO/part1-phases-0-5.md`): approved 2026-11-05 (`sdk/PROPOSAL-mips-tiling.md`: pre-tiled `.atx` files from an addrlib tool, as the PS5's assets); step 1 (the descriptors = RADV's, linear chains laid out by the SDK) and step 2 (`tools/texc`, the `.atx` loader) done; on the board the texture unit reads texc's layout, R8G8 in `SW_64KB_R_X` included, where RADV's host image copy is wrong (`20261105-173200-phase3-atxprobe`); step 3 (the implicit LOD's code = RADV's) done on the CPU; step 4 on the board (every level right at its rounded-down size, the implicit LOD exact, the font atlas shape blended as the model: `20261105-180233-phase3`); step 5, the `docs/PS5-ALIGNMENT.md` rows | Real texture data; until now images were 2D, one level, linear |
| 4 | **HTILE** (Hi-Z, compression, fast clear). **Done** 2026-11-05 (`sdk/PROPOSAL-htile.md`): state = RADV's on the CPU (both of RADV's modes, the fast clear, the gfx1013 Z-range workaround); on the board 22/22 (`20261105-195544-phase3-htile`): the same images as without HTILE, the fast clear writing only the metadata, Hi-Z rejecting tiles; on screen (`cube_kms --htile depth-only`, `20261105-201409-phase3-kms-htile`, 1801 frames right) | Performance: needed for a fair comparison with RADV, which uses it by default |
| 5 | Stencil, depth bias / bounds, the same-submission depth-to-texture barrier | When a workload needs them |

### 2a. The MVP slice of Phase 7 first (decided 2026-11-05)

After HTILE, the author moved the smallest working slice of Phase 7 ahead of Phases 4 to 6. It
runs on the current Bazzite, not on the USB image:

- a 2D launcher drawn with the SDK: quads, text from the R8 font atlas, blending, KMS flips;
- gamepad input through `evdev` (the board's controller was surveyed on 2026-11-05:
  `docs/BOARD-FACTS/input-and-display.md`, "Input devices");
- a title launched as its own process with the DRM master handed over (`cube_kms` / `tri_kms`
  are the first titles), and the launcher back on the display when the title exits or crashes;
- then audio through ALSA (a tone).

**Done 2026-11-06**: all four parts, each with its proposal and board runs (`shell/README.md`).
Next in the order: Phase 4.

The reason: every graphics feature the launcher needs is done (section 2), and the slice tests
the console contract's last row end to end before the work on performance (Phase 4), the
comparison with RADV (Phase 5) and the image (Phase 6). Nothing in those phases depends on the
slice, and the slice does not depend on them. Phase 7 is done only on the Phase 6 image, as
before. Each part that adds API starts with a proposal (`CLAUDE.md` rule 4).

### 3. Phase 4: workloads and telemetry: done (tag `phase4-done`, 2026-11-06)

Thousands of instanced cubes (draw-call cost), full-screen overdraw (fill rate), compute on
every CU; GPU timestamps, clock, temperature, a thermal cutoff. The system owns the governor
range (lock, run, restore). Each workload judges its output before it times, writes the frame
and telemetry CSVs and obeys the cutoff; the closing run `20261106-124222-phase4-final` (locked,
the session stopped): 43-44 ns per draw, 84.4 / 214.4 us per full-screen layer (opaque / MAX),
1889.9 GFLOP/s at 1000 MHz (`tests/perf/README/workloads.md`). Left as follow-ups: the share of the redundant
primitive registers in the draw cost, the CP DMA clear, two targets in the measured loops.

### 4. Phase 5: comparison with RADV

The same workloads in Vulkan on Bazzite. Compare like with like: RADV uses NGG and HTILE by
default, so either Ariel has them by then or the report states the difference. Checked
2026-11-05: ACO 26.2.4 (the board's) gives our versioned code byte for byte, and the board's own
RADV compiles our shaders to our code (`tools/shaderc/README.md`, "The board's Mesa").

Done 2026-11-06 (tag `phase5-done`, `tools/radv-compare/README.md`): RADV pays 37 % less per draw (Ariel rewrites
two registers before every draw); with linear targets on both sides Ariel fills a full-screen layer
3 % (opaque) and 18 % (MAX) faster; RADV's tiled target with DCC fills flat-color layers 2.6x / 6.7x
faster. Before Phase 6, two SDK proposals follow from it: the draw without the redundant writes,
and tiled (then DCC) color targets after a varying-color layer separates tiling from compression.

### 5. Phase 6: the mini system

Started 2026-11-10 on its own track (`os`, `docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks"), in parallel
with Part III and the UI, not after Phase 5: the image boots into what already runs on Bazzite,
and nothing in it waits for the RADV comparison. Built in Docker; its output is an image file
the user writes with their own program (`docs/DECISIONS.md`, 2026-11-10).

PREEMPT_RT kernel, custom init, Buildroot image on a USB stick, isolated cores, clock profile
locked, SSH and serial for debugging. The preliminary analysis (where the image comes from, the
layers that remain, why not Bazzite / CachyOS, a performance estimate against the PS5):
`docs/MINI-SYSTEM.md`.

**The image removes the direct memory limit** (the author, 2026-11-09). Today a title is told
9,459 MiB of direct memory where the PS5 tells it 13,824 MiB (level 3, AnyPS5
`DirectMemory.hpp`). Titles commonly reserve almost all of it at boot, so the difference can
decide whether a title runs. The figure comes from `system/libs/kernel_memory.c`: VRAM usable
6,120 + GTT usable 4,811 - the flexible budget 448 - Ariel's reserve 1,024. The limit is the
kernel's default GTT ceiling (half of the RAM outside the carve-out), not the hardware. The
community's sources are in `docs/BOARD-FACTS/community-and-milestones.md`, "What the community documents".

| Step | What | Where |
|---|---|---|
| 1 | `kernel_memory.c` bounds the GTT figure by the RAM really free (`MemAvailable`), so a raised ceiling never promises memory the system needs: the OOM killer otherwise, not a clean failure | Possible now, on Bazzite |
| 2 | Measure on the board: `ttm.pages_limit` raised (4 KiB pages, for example `2097152` = 8 GiB), the figure Ariel reads, the RAM left to the system with a title holding all of it; the GPU's cost of reading GTT on the texture and render-target paths (only CP DMA is measured: no loss) | A sudo plan for the author (kernel argument, reboot) |
| 3 | The image sets the carve-out (`bc250memcfg UMA_SIZE`, in CMOS, survives a reflash, lost on a CMOS clear: the image checks `mem_info_vram_total` at boot) small enough to hold only scanout buffers and fallback, since titles' memory is GTT first and scanout must be in the carve-out (no scatter-gather display on Cyan Skillfish). Not 2048 MB (reported not to boot). The size is measured, not guessed | The image's boot check |
| 4 | The image's kernel command line sets `ttm.pages_limit` to the RAM less the image's own measured footprint | The image |
| 5 | Target: 13,824 MiB, the PS5's figure. Budget: 15,792 MiB seen today (`MemTotal` 9,648 MiB + the 6,144 MiB carve-out) - 13,824 - 448 flexible = 1,520 MiB for Ariel's reserve (1,024) and the whole system (kernel, init, launcher, services): about 500 MiB. Feasible only on a minimal image, and to be measured, never on Bazzite with its session. If it does not fit, the figure stays "what the board can back" (`docs/DECISIONS.md`, 2026-11-07) | The image |

### 6. Phase 7: the console shell

Launcher drawn with the SDK; gamepad through `evdev`; audio through ALSA; a title is a process
started with the reserved slice and DRM master; the launcher gets the display back when it
exits or crashes; a system overlay on a KMS plane. First titles: the Phase 4 workloads and the
optional GPL engine port. Done when: power on, pick a title, play, return, on the USB image.

What the launcher needs from graphics beyond the cube: blending, text (a font atlas, so
single-channel texture formats), 2D quads with a constant buffer. All of it is covered by the
table in section 2.

**Native controllers (planned 2026-11-09, the author; a proposal first, an amendment to
`sdk/PROPOSAL-input.md` still to write).** Today the pad gives buttons, sticks and analogue triggers. To add, every controller
seen by the title as the PS5's pad (`ScePadData`, `scePad*`), the closest to the PS5:
- **DualSense, full**: motion (gyro, accelerometer) and touchpad, which Linux's `hid-playstation`
  already exposes; light bar, player LEDs, mic LED; rumble; adaptive triggers by HID output
  reports through `hidraw` (community-documented layout: to verify on the board); over USB the
  haptics, speaker and mic as the controller's 4-channel audio device (haptics on channels 3-4),
  routed as a pad audio port the way the PS5 sends haptics as audio; Bluetooth haptics last
  (encoded audio in HID reports, only partly reverse-engineered).
- **DualShock 4**: buttons, motion, touchpad, light bar, rumble (`hid-playstation` in 6.18, not `hid-sony`: `sdk/PROPOSAL-sony-pads.md`).
- **Xbox controllers** (`xpad` / `hid-microsoft`) and **generic pads** (any `evdev` gamepad,
  mapped through a per-device layout, SDL's controller database as the reference): buttons,
  sticks, triggers, rumble where the device has it; the missing PS5 features answer as a pad
  without them (no motion, no touchpad).
Every value cited from its source and checked on the board before it is relied on.

**Screenshots and video clips (planned 2026-12-03, the author; a proposal first,
`sdk/PROPOSAL-capture.md`, still to write).** On the PS5 capture is a system service: the player
asks for it with the Create button, the system takes the picture or the clip, and the title only
says what it permits (libSceShare). Ariel has no capture today (`docs/PS5-ALIGNMENT.md`, the
libSceShare row). The title's side is already kept (`system/libs/share.c`,
`research/libSceShare-spec.md`): the mask of prohibited features (`ariel_share_prohibited()`,
titles C and F), the content event callback (`ariel_share_event_callback()`) and the screenshot
overlay image with its placement (`ariel_share_overlay()`, title F). Ownership: the capture is
the system's (the `main` track); what it shows on screen (a notice, a gallery) is the UI
track's. Order: after the titles' start paths (the macro goal first, `docs/DECISIONS.md`
2026-11-07). Two items, in this order:
1. **Screenshots.** The system copies the buffer on screen (Ariel already owns the display
   buffers it flips through KMS) and writes an image file into the user's storage tree
   (`sdk/PROPOSAL-storage-layout.md`); no layer in between. It honours what the title said: no
   capture while the title prohibits it, the title's overlay image placed as it asked. A title's
   own request (`sceShareCaptureScreenshot`, a named stop today) is carried out the same way and
   its result reported to the title's callback (title F waits for event 2, read statically).
   Still to establish, with sources: the PS5's file format and naming, the Create button's
   gestures, the feature bits' meanings, and the callback's other arguments.
2. **Video clips.** The same service recording the screen, which needs a real-time encoder that
   does not take time from the title: the board's own video encoder (VCN), driven natively.
   Whether this board's kernel and firmware expose encoding, and at what cost, is not known: a
   board measurement first, then the proposal. Until then clips stay a deviation.
Live broadcast (streaming to an online service) is out of scope for now: it needs the encoder
above plus online accounts, which on the PS5 go through PSN, refused by decision
(`docs/DECISIONS.md` 2026-11-10); titles keep libSceGameLiveStreaming's class B answers.

### 7. Parts II and III: PS5 compatibility and AnyPS5

Part II (static analysis of an ELF the author owns; one extracted shader run on the board) can
start at any time and depends only on Phase 2. **Started 2026-11-07** (the macro goal first,
`docs/DECISIONS.md`): steps A and B have their first results (`tests/agc/README.md`,
`research/A-report.md`): a title's compute shader ran on the board through the SDK with its own
registers (`20261107-115550-part2`). Part III (course set 2026-11-07, `docs/DECISIONS.md`):
Ariel's own loader opens the title's executable and runs it natively, with Ariel's libraries
under it, as a title of the Phase 7 shell (`tests/loader/README/steps-1-3.md`). Its first board fact: CPU and GPU
share one address for the title's memory anywhere in the user space (`20261107-131942-part3`).
Where it stands (2026-11-12; `tests/loader/README.md`, `research/import-coverage.md`): steps 1 to 5
are done, title A's first frame reached the real display on 2026-11-08, and since 2026-11-09 the
work goes by library across all titles (import coverage) rather than one title's next trap. Title
A plays from the launcher with its save loaded; title B is in game with sound; title C's compute
buffers run on their own amdgpu context (`sdk/PROPOSAL-compute-queue/proposal.md` 1B,
kept 2026-11-13 after the probe's compared output, `20261113-133922-system-cq`; the
graphics-ring fallback removed, review R1 closed) and its graphics
buffers' `sceAgcDcbJump` is followed by the submission since 2026-11-13 (`sdk/PROPOSAL-dcb-jump.md`,
not seen on the board); title H reaches its store's server over `https://` on the board
(2026-11-15, `20261115-105001-system`, 45 s without a trap; `sdk/PROPOSAL-net.md` steps 1-4).

What Part III actually needed from the SDK turned out to be the compute half of the system
preamble (`ariel_cmd_compute_system_preamble`), the title's buffer placed on the monitor's own mode
(`sdk/PROPOSAL-display-plane.md`) and the overlay plane (`sdk/PROPOSAL-overlay-plane.md`); the
NGG stage on screen was done 2026-11-05. The title writes its own PM4, so the SDK's draw API
(runtime attribute tables, 64-bit user-data pointers, 32-byte image slots) is not on Part III's
path; those stay `docs/PS5-ALIGNMENT.md` deviations of the SDK's own titles.

**Title H, an open-source homebrew store (added 2026-11-09, the author).** A PS5 homebrew the
author placed in `private/games` (label H; never its folder ID in a versioned file). Why it
matters: once it runs, it brings the community's games and homebrew to test with, far more titles
than the dumps at hand, and it exercises parts the games barely touch (network, HTTP, TLS, the
keyboard, the IME dialog). What the coverage shows (`ariel-run --coverage`, CPU only): its `eboot.bin` loads and links;
the functions nothing supplies, by library and over time, are in `research/import-coverage.md`. It also ships plain
ELF payloads (`e_type` 3, `ET_DYN`), which the loader refuses today; the executable sends them
to the jailbreak's ELF loader on TCP port 9021 (batch 3b), so starting them is a system service
on loopback, after the sockets, with its own proposal. Its `sce_module/libc.prx` is a stub
(every function returns 0): Ariel supplies its libc (`sdk/PROPOSAL-libc-internal.md`, done
2026-11-09); H then runs its own GL on AGC (libSceAgc, libSceAgcDriver, libSceVideoOut, batch 3,
done 2026-11-09) and draws on the GPU up to its network (class B). Plan: H joins the coverage
runs (`tools/coverage.py H=...`) and
the batches; its network is real, not offline: a title under the store needs class B's network
answered by the board's actual network (sockets, DNS, HTTP, TLS), so the network family of
batch 4 is implemented as a working stack for H, still offline for the games' PSN calls; then
the ELF loader service for the payloads; the target is H on screen, browsing
and downloading. Installing what it downloads follows the launcher's library model (a title =
a folder, `sdk/PROPOSAL-game-library.md`).

**Installing PKG files (planned 2026-11-09, the author; a proposal first).** Only packages that
are not encrypted with the console's keys (homebrew and community "fake" packages); retail store
packages need Sony's keys and stay outside the project's legal limits (`README.md`, "What Ariel is not"). Install =
the package copied whole to the Installation Location, its image mounted when the title runs, the
PS5's way (decided 2026-12-28, `sdk/PROPOSAL-pkg-install.md` 2C; until then: unpack to a folder). First step: what the sources document of the PS4 and PS5 package and PFS
formats (the PS4's is community-documented; the PS5's not checked yet). With title H, it closes
the loop download, install, play. Since 2026-12-15 its own track (`pkg`, `TODO/pkg.md`), with
the plan and the facts read from the author's PS4 package in `research/pkg-install.md`; PS4
packages are installed and listed, and running a PS4 title is a later stage (the GPU's
backwards compatibility, same file, section 5).

## Risks that would change this order

- NGG on gfx1013 turns out to need state RADV does not expose through the drm-shim reference:
  then it becomes its own phase before Phase 4. Did not happen for the passthrough vertex
  stage: every Phase 3 draw is right on the board with the state compared on the CPU
  (`20261105-163749-phase3`). HTILE did not need it either (state = RADV's, board 22/22). It stays a risk for later stages.
- ~~The PS5's subgroup size (64) or CU mode gives a wrong image on the board once a draw fills
  more than one subgroup~~: closed 2026-11-05. A 192-triangle mesh across the subgroup
  boundaries gives the same image at 64 / CU and 128 / WGP (`20261105-163749-phase3`), so the
  PS5's values stay the default (`sdk/PROPOSAL-ngg.md`). Their time cost is a Phase 4 question.
- The clock cannot be owned from userspace on the RT image: Phase 6 decides.
- AnyPS5 or Kyty change: cite a pinned commit for every behaviour read from them (Part III).
