# TODO: Part I: Phase 7, system UI design, second half and the rest

Part of the TODO index: [`TODO.md`](../TODO.md). Part I, Phase 7: the system UI's design item, second half (mark, finish review, DESIGN.md, button prompts, network, steps 3-4), restart / power off, file manager, first titles.

    - [x] The mark's orbit (the author's design, 2026-11-06), at boot and in the welcome: the
          i starts upside down (the static i mirrored in the ring's opening, every gap kept),
          and the moon comes nearly all the way round while the stem settles on the same
          curve, landing together (1.3 s). Finish review: geometry and timing verified by
          computation; a skip no longer freezes the mark half-formed
      - [ ] The translations behind the language choice, and a place to persist it
      - [ ] The real mode list (the connector's modes, libdrm `drmModeGetConnector`) and a
            system call to set a mode; only the detected 2560x1080 at 60 Hz is the board's
      - [ ] Time the launcher's modeset on the board (`sdk/src/display.c`): the prototype's
            450 ms blank before the keep-or-revert count is a stand-in
    - [x] The finish review of the current prototype (2026-11-06; Home, Library, the title
          page, Settings): an independent reviewer, four rounds (8 fixes, then 3 open items and
          2 regressions, all closed), verdict "ship"; Cube and Triangle got art painted from
          their own CPU references (`shell/design/art/`)
      - [x] The reviewer's ceiling notes (2026-11-06): the Library's focus lifts, pad prompts
            by position redrawn (the four face buttons as a diamond), no "Hold Home" hint while
            nothing runs, an own wordmark (the author's choice)
      - [x] The brand arts (2026-11-06): the name and the mark as one drawing (the a is
            Uranus, the orbit is the i's stem, the moon is the i's dot); lockup, mark alone,
            name alone in `shell/design/brand/`
      - [x] The arts in the prototype (2026-11-06): a boot screen with the lockup (the moon
            comes round its orbit into place), the name in the top bar, the lockup in Settings,
            System; the mark alone waited for its small-size cut (below)
      - [x] A small-size cut of the mark (2026-11-06, the author's choice S3 of four): orbit
            radius 42 at an 8-unit stroke, 2.0 px at 24 px; placed at 44 px on the Ariel layer
            of Settings, System (`shell/design/brand/ariel-mark-small.svg`)
      - [x] Small: one word per button per screen (2026-11-06): the right button reads "Back"
            on the whole title page, the information sheet included; while the sheet is open the
            hint row drops the bottom button's hint, which closed it too
    - [x] `DESIGN.md` from the reviewed prototype (2026-11-06; the FINISH line of the
          contract): tokens, components, ten named rules, the sidecar `.impeccable/design.json`;
          its descriptive language approved by the author. Drift it found, fixed in the docs:
          the ring has no glow (the author kept it so), hints at y 964 on every screen, dust in
          the theme's colour, screen blending listed in `PRODUCT.md`
      - [x] Small: the two theme-blind colours are theme roles (2026-11-06): `--empty` per
            theme (`empty-card` in `DESIGN.md`), the no-art gradient fades into the theme's ground
      - [x] Small: the 52 review captures in `.impeccable/review/final/` retaken (2026-11-06)
      - [x] Small: the detector's 7 advisories once `DESIGN.md` existed (2026-11-06): the radii
            belong to drawings (the miniature Home at a third of its size, the screen geometry,
            the shoulder pictogram) and are `drawing-*` / `pictogram` tokens that never shape
            chrome; the shade is the wide card's `card-shade`. Detector clean
    - [x] Button prompts standardized (2026-11-17, the author: the rows differed and read as
          generic): one prompt service (`ACTS`, `promptGlyph`), the row right-aligned at x 1824,
          confirm last, Back before it, Home first, no "Move", every verb in ink; glyphs by the
          pad's family (replaced 2026-12-22: the PlayStation's on every pad). The launcher's "Play"
          moved to the right edge. `prompttest.mjs` on ten screens, all pass; the page before
          fails 18 to 39 per screen. Regressions
          green (kbtest and firsttest updated: no "Move", the new order); modetest 15/16, the
          known timing step
      - [x] The launcher's hint glyphs, the numbered circle (2026-11-17, step (a) below)
      - [x] The glyphs' labels decided (the author, 2026-12-22, `docs/DECISIONS.md`): the
            PlayStation's on every pad; no families, no Button labels row
      - [ ] The Home glyph and the shoulder tab in the launcher's hint rows
    - [ ] Network settings (the author, 2026-11-10): a Settings section to see and set up the
          connection (wired and Wi-Fi if the board has it, IP by DHCP or manual, DNS, a
          connection test), also a step of the first run; PS5's own network settings researched
          first (`docs/PS5-ALIGNMENT.md`). The system side behind it (which Linux network
          service the Phase 6 image runs) is a proposal of the SDK / system track
    - [ ] Settings in the launcher: the theme and reduce-motion values need a place to persist
          (no system storage exists yet)
      - [ ] Measure the prototype's string widths against `launcher --dump` (the browser's
            Noto Sans against the atlas's default instance; not compared yet)
    - [x] Step 3: critique and polish; then `DESIGN.md` from the approved prototype
    - [ ] Step 4: the approved values as the launcher's constants (a launcher change; an SDK
          proposal only if it touches the API: keyboard input, the overlay). The order
          (`shell/README.md`, "The system UI in the launcher"): type styles, layout constants,
          gradients and drawn shapes, title art, the other screens, then blur, particles and
          shafts, eased motion
      - The official UI, the initial series (the author, 2026-11-17; one step a session, each with
        its CPU reference and control, the board offscreen and the author's kms): (a) the numbered
        glyphs and the hint row by action; (b) the tab bar Home / Library / Settings and the status
        pill; (c) the Home's row of covers with the focused card and the ring; (d) the Library as a
        grid; (e) the title page; (f) Settings with real values only; then blur, particles with
        the shafts, eased motion; then (g) the Boot on every power-on (the lockup and the moon's
        orbit, the fade to Home; DESIGN.md "Boot"); (h) the welcome alone on the first power-on
        (the lockup, "Welcome", the dissolve to Home; DESIGN.md "First run", "Welcome"), which
        needs a first-power-on mark kept on disk: what it holds and where is written up before
        it is built; (i) the Home menu over a title (added 2026-11-17, the author: the SDK /
        system track now provides what it needs). Out of the series: the dialogs over a title,
        users and the first run's steps (no storage, the keyboard), translations, network
      - [x] (g1) The Boot, the mark at rest and the fade to Home (2026-11-19, `shell/README.md` "The boot
            screen, (g1)"): the lockup composed in the image atlas, one layer over everything, 2.0 s then a
            400 ms fade with --ease, any button sooner. CPU all pass (84/84), the board offscreen pass
            (`ui-boot`, `ui-boot-half`, the control); on screen 2026-11-19 (`launcher-library`, the author
            approved: 0 wrong, off by itself at 2000 ms, gone at 2387 ms).
      - [ ] (g2) The Boot's orbit on the GPU: the stem raised 14.3 degrees and the moon 321.3 degrees back,
            both on one ease-out (1.3 s after 250 ms), the time from the CPU.
      - [x] (e1) The title page with Play (2026-11-17, `shell/README.md` step (e1)): opened by
            the bottom button on a Library cover (Home's plays), the crumb, `icon0` and the name in
            the logo box, the facts, the Play pill with its ring, the page's scrim, Back / Play.
            CPU all pass (36/36), the board offscreen pass. Owed: the board on screen,
            `launcher-library` twice (with the backdrop's copy (c)); the author chose to run it
            later
      - [x] (e2) The title page's Information (2026-11-18, `shell/README.md` step (e2)): the
            round button beside Play (left / right), its sheet (strong glass, flat) with Title ID,
            Version, Size on disk (counted on a thread, `launcher/dirsize.h`) and Folder; ok and
            back close it. CPU all pass (39/39). Owed: the board (offscreen, kms; the size against
            `du -s -B1`)
      - [x] The blur, the blurred backdrop (2026-11-18, `shell/README.md` "The blur"): the
            prototype's backdrop stack once a title on the CPU (`backdrop_soft`), drawn on Home,
            Library and Settings; the title page stays sharp. The author chose blur 8 px (of 64,
            the prototype's), brightness .75, opacity .9 (home.html's Aurora changed to match); a
            second copy on disk, `pic0.ariel-blurred`. Against Edge within 6 (the stack) and 10
            (the blur alone). CPU all pass (44/44). Owed: the board (offscreen, kms; the blur's
            time there). Not yet: the glass's backdrop blur, the shafts and particles, the page's
            un-blur
      - [x] The blur on the GPU (2026-11-19, `shell/README.md` "The blur on the GPU"): the CPU
            frames the art once with the 116 % box's margin (`backdrop_frame`; its centre the old
            sharp picture byte for byte); four compute passes (`shell/ui_blur_*.comp`: down 2 x 2,
            the three boxes as one 23-tap kernel across and down, compose) make the blurred picture
            once a title; no `pic0.ariel-blurred` any more (the copy is the frame, `ARIELBK2`).
            `back_blur_ref` the same passes on the CPU: against Edge within 5 (the stack) and 9 (the
            blur alone); the old picture within 2. CPU all pass (76/76). Owed: the board, offscreen
            (`blur-ctl-skip-across`, `blur`: `shell/blur_test`, per byte against the reference,
            tolerance 1), then kms (`launcher-library`)
      - [x] The blur's scratch copy (2026-11-19, `shell/README.md` "The blur's scratch copy"; step (1a)
            of the page's backdrop): two passes (`ui_blur_across`, `ui_blur_comp`: the columns summed
            where the compose reads), one copy of 16 bits a channel cut to what the screen reads,
            sized for the sweep down to blur(0) (23.0 MB at 2560 x 1080, not 2 x 59.5 of floats), in
            a VRAM heap of its own released while a title runs. No picture changes: the float form
            is the first form byte for byte, the 16 bits within 1. CPU all pass (77/77, control
            crop-short). The board offscreen 2026-11-19: `blur` and its control PASS, within 1, the
            two passes 5.9 ms, the copy remade at a new address (`20261119-104403-shell`). Owed: kms
            with a title launched and returned. Next: (1b) the page's sweep on top of it
      - [x] The backdrop under the title page (2026-11-19, `shell/README.md` "The backdrop under the
            title page"; step (1b)): measured in Edge (`page-back-1920.txt`: the filter function by
            function at 420 ms, the art's opacity at 520), the GPU's two passes run again at each
            frame's look while the page opens or closes (`back_look_page`, `ui_gpu_blur_look`); the
            page at rest is the frame at brightness .9 with `.depth`, no `.scrim`; shafts .9 to .3
            (were .27), `.pscrim` at the factor. Sweep frames not judged on screen. CPU all pass
            (80/80). The board offscreen PASS 2026-11-19 (`blur-page-half`, `-rest`, `-wide`: within 1;
            the widest kernel 7.9 ms for two passes). Owed: kms (`launcher-library`, the page opened and closed)
      - [x] The launch screen (2026-11-18, `shell/README.md` "The launch screen"): Play fades the
            section (200 ms) into the title's art (sharp, the page's scrim; the ground without
            art), its icon and name, and a 600 x 4 bar whose mint segment sweeps (no progress) on
            the overlay, drawn by the HUD's thread until the title's first picture; the HUD waits
            for that picture too. CPU all pass (46/46). Owed: the board (kms)
      - [x] The light shafts (2026-11-18, `shell/README.md` "The light shafts"): the prototype's
            #shafts shader on the GPU over the whole screen after the backdrop, breathing from the
            launcher's clock (the CPU gives the four strengths), screen under the blurred frame's
            scrim in two blend passes; the page at .3, gone on the launch screen. The author's
            choices: the shafts before the particles, a GPU shader animated now, a new blend state.
            Against Edge within 3, mean 0.17 off the edges. CPU all pass (49/49). Owed: the board
            (kms: the frame check judges both passes on the GPU). Not yet: the particles, the
            420 ms opacity transition and reduced motion (the motion step)
      - [x] The marine dust (2026-11-18, `shell/README.md` "The marine dust"): the prototype's
            #particles on the GPU, one instanced draw (a mote an instance), the VS placing each
            mote from the time with no state (the CPU makes the motes once, seeded, and writes the
            time); squares in --dust, sprites white as the prototype's; under the scrim in one
            premultiplied pass. Against Edge within 14, mean 0.16; the motion = the prototype's
            steps within 0.00011. CPU all pass (53/53). Owed: the board (kms `launcher-library`).
            Not yet: reduced motion (the motion step)
      - [x] The eased move of the Home row (2026-11-18, `shell/README.md` "The eased move of the
            Home row"): the cards and the ring slide and resize in 260 ms on the prototype's curve;
            the CPU writes the eased factor, the VS places each corner (anchors snapped to whole
            pixels as Chromium paints). Against Edge within 0.016 px, 0 of 1475 edges off. CPU all
            pass (56/56). The board: kms `launcher-library` as expected (the author, 2026-11-18); the author may take it back
            out after seeing it live. Not yet: the Library's ring and grid, the ring's fade to
            the bar, reduced motion
      - [x] The Library's focus along a row (2026-11-18, `shell/README.md` "The Library's focus
            along a row"): the ring slides, the covers' lift and brightness ease (the colour eased
            in `ui_move.vert`, a second colour per vertex). Against Edge: lift 1e-5, brightness
            2.2e-4, covers 1.003 px, ring 0.48 px. CPU all pass (60/60). The board: below. Next:
            up / down (the grid's scroll, clipped to its window)
      - [x] The Library's grid scrolls a row (2026-11-18, `shell/README.md` "The Library's grid
            scrolls a row"): up / down ease the grid's scroll, the ring still on the screen; the
            grid clipped to its window 240..824 (a scissor and base vertex per run of quads,
            `ui.h` `ui_clip` / `ui_runs`). Against Edge: covers 1.059 px, ring 0.016 px. CPU all
            pass (63/63). The board: kms `launcher-library` as expected (the author, 2026-11-18, also
            the row's focus above). Next: the window's mask
            (fades of 20 and 120 px)
      - [x] The grid window's mask (2026-11-18, `shell/README.md` "The grid window's mask"): the
            grid's quads fade in over the window's top 20 px and out over 740..860, on the GPU
            (`ui_move.vert` gives each corner's ramps, `ui_move.frag` / `ui_move_img.frag` round
            the mask to 8 bits as Edge does and multiply the alpha). Against Edge
            (`measure/mask-1920.png`): 0 pixels differ (3 lines one level off where Edge's own
            gradient is inexact). CPU all pass (67/67). The board: kms `launcher-library`, 0 wrong
            (the author, 2026-11-18; stopped at 51 s). Per quad, not a layer: where two quads
            overlap in a fade the result differs from Edge's (the author's choice)
      - [x] The change of screens (2026-11-18, `shell/README.md` "The change of screens"): the
            section shown through the bar fades in over 220 ms (`.view`), the one left hidden at
            once (Edge, `measure/view-1920.txt`); on the GPU (`ui_move.vert`: a view mark per
            vertex, the factor in the uniform buffer). Against Edge: within 4e-7. CPU all pass
            (70/70). The board: kms `launcher-library`, 0 wrong (the author, 2026-11-18; stopped
            at 51 s). Next: the title page's opening
            (`.scrim` / `#shafts` 420 ms, `#v-title .rise` 360 ms + 100 ms), the ring's 160 ms fade
      - [x] The title page's opening, its views (2026-11-18, `shell/README.md` "The title page's
            opening"): the page fades in as a view over 220 ms and the Library and the tabs are
            hidden at once; the logo, the facts and the action row rise 16 px over 360 ms after
            100 ms (`#v-title .rise`); closing, the Library and the tabs fade in. On the GPU with
            the move's e (no new shader). Against Edge (`measure/page-1920.txt`): the opacity within
            4e-7, the rise within 4.4e-5 px, drawn on whole pixels (within half a pixel). CPU all
            pass (76/76). The board's first run (2026-11-18): the page's first frame failed, the
            frame slot's data (512 KiB) smaller than the page's .pscrim in 84-byte vertices
            (1.07 MB at 2560 x 1080, broken since the layers went through ui_move.vert); fixed,
            UI_SLOT_BYTES 8 MiB, checked in ui_layout_test. The board's second run (2026-11-18,
            `20261118-221934-shell-kms`, answer y): 17 page openings, 0 wrong samples in 2062 frames;
            the run failed on the runner's 300 s timeout (the author played title B for minutes),
            not on the page. Next: the page's backdrop
            (`.scrim`, `#shafts` .9 to .3, `.pscrim`, `.pcolor`, the art's filter, 420 ms), which
            waited for the blur on the GPU (the filter sweeps the blur's radius; the blur is on the
            GPU since 2026-11-19)
      - [x] For the SDK / system track (note from the UI track, 2026-11-18, the author on the board,
            `20261118-221934-shell-kms`, title B played for minutes from the launcher): after its
            one `scePadOpen(0x10000000, 0, 0)` that returned handle 1 (log line 4911), the title
            called it again 13 911 times, each answered ALREADY_OPENED `0x80920004`
            (`system/libs/pad.c` `PAD_ERROR_ALREADY_OPENED`, the PS4 Pro measurement), each one a
            `[pad] open` log line. The pad worked in play. This is `research/libScePad-spec.md` open
            point 2 (whether the PS5 answers a second standard open with ALREADY_OPENED or, as
            AnyPS5 models it, with the same handle): a title that keeps asking may be one that
            expects the handle back. Not decided here; the log line per call also floods the log.
            Closed 2026-12-22 (`research/clean-room/pad.md` 4.2, P8): the answer stays ALREADY_OPENED
            (the PS4 Pro's; no PS5 measurement is known), since the title then asks scePadGetHandle and
            plays; the log keeps the first 8 refusals of each error code
      - [ ] For the SDK / system track (note from the UI track, 2026-11-18, the author on the board):
            the Home menu moves with the D-pad only, not the left stick (over the title and over
            Home). `launcher/home_menu.h` `hm_buttons` reads the buttons word alone, while the
            launcher's own navigation (`launcher.c` `nav_update`) also takes the left stick beyond
            64 from rest. The rules are the system track's: fixed there (the UI track's try,
            2026-11-18, reverted in the 2026-11-18 commit at the author's request)
      - [x] For the UI track (note from the main track, 2026-12-18, the author on the board, B0,
            image of the 2026-12-18 commit): the three-column HUD (N1-N3) is seen working but **too large** on
            the author's screen; the author asks for a setting of its scale (the steps, where it
            sits beside the opacity row and how the columns scale are the UI track's design; the
            setting's storage follows the opacity's); the same day the author asked for a **position**
            setting too (where the HUD sits on the screen; the choices are the UI track's design)
            Done 2026-12-19 (landed at the 2026-12-19 commit): "HUD size" Large / Medium /
            Small (100 / 80 / 60 %, each its own styles in shell/font/hud.afn, Medium by default)
            and "HUD position" (the screen's four corners, 96 / 64 px margins, Top left by
            default) under "HUD opacity" in the Home menu and Settings > Performance; stored in
            hud-size / hud-position (DESIGN/overlays.md "Performance HUD"). Owed: the board, in
            the author's next batch
      - [ ] For the UI track and the SDK / system track (note from the main track, 2026-12-18,
            the author on the board, B0): plugging a USB drive shows **nothing until its titles
            appear** (about 10 s, `os/README/storage/usb.md` "Games on a USB drive"); the author asks
            for a loading sign while the drive's data is read. Main ships the state (a drive
            seen and being mounted or scanned, from `usb-mount` and the launcher's scan, and
            its end, failure included); the UI track draws the sign. Designed 2026-12-19 (the
            author's choice): a USB icon in the status pill with a pulsing mint dot while any drive
            is read, then a toast with the result ("3 titles on <name>", "1 title on", "No titles
            on", "Couldn't read <name>: <reason>"); nothing over a title, shown once on return; no
            toast for a result already there when the launcher starts (the system disk's
            ARIEL-GAMES at boot). Drawn from a stand-in (shell/launcher/usb_state_standin.h,
            every slot NONE, so nothing shows on the board yet; shell/launcher/usb_sign.h draws).
            **The state's format, for main to ship in its own header** (the UI track's proposal,
            agreed with the author 2026-12-19: one struct per drive, the UI only reads):
            `USB_SLOTS` 8 (slot N = /mnt/usbN), `enum usb_phase { USB_PHASE_NONE, SEEN, MOUNTING,
            SCANNING, DONE, FAILED }` (the USB_PHASE_ prefix on each), `struct usb_drive { enum
            usb_phase phase; char name[64]; unsigned titles; char reason[64]; uint64_t change_ns;
            }` (name: the volume label or "USB drive N", main's choice of text; titles: the
            titles registered from it; reason: short, failure only; change_ns: CLOCK_MONOTONIC of
            the last phase change), `struct usb_state { struct usb_drive drive[USB_SLOTS]; }`,
            `void usb_state_read(struct usb_state *)` (a snapshot, cheap, called once per launcher
            turn). Main's header with these names replaces the stand-in's include; other names
            are fine with a note here, the UI adapts.
            **Main's state landed 2026-12-19** (`sdk/PROPOSAL-usb-state.md` steps 1 and 2: `usb-mount`'s
            slot files, `shell/launcher/usb_state.h`, the launcher's wiring `shell/launcher/usb_reg.h`).
            The include in `usb_sign.h` is swapped to `usb_state.h` (main did it, approved). **Note to
            the UI track:** the names are the agreed ones except `usb_state_read`, which now takes the
            tracker and the clock (`usb_state_read(struct usb_track *, uint64_t now, struct usb_state *)`;
            the launcher calls it through `usb_reg_read` in `usb_turn`); `usb_sign_test` builds against
            the real header (it fills `struct usb_state` itself) and passes. `usb_state_standin.h` is no
            longer included by anything: yours to keep or delete (`usb_sign_test.c`'s header line still
            names it). Owed: the board (step 3, the author's batch, a new image)
      - [ ] For the UI track and the SDK / system track (the author, 2026-12-18, approved): an
            **About** page in Settings > System: the system's name and version (the commit stamped
            in the image), "Created by" the author's nickname (to confirm with the author), the
            projects Ariel stands on credited by name (`THIRD-PARTY.md` and the image's packages),
            and the third-party licence texts, browsable. Main ships the data: the version, the
            credits list and the licence texts inside the image (today they are only collected
            on the build side by Buildroot's `legal-info`, `os/README/packages.md`; the image
            carries GPL software, the kernel and BusyBox among it, so shipping the notices with
            it blocks a public release); the UI track draws the page. Drawn 2026-12-19 (the author's
            choices): rows in Settings > System: "Software" = "ArielOS · <version>", "Created by"
            = "Wellinator" (the author's answer, 2026-12-19), "Source code" =
            "github.com/Wellinator/project-ariel" (the official repository, the author's request;
            the full address slides when focused), and "Open-source software" (last) opening the
            projects' list in the rows' place and a project's licence text in a scrolling reader.
            Drawn from a stand-in (shell/launcher/about_standin.h, sample = true: the rows' source
            line says "Sample data: the image does not carry it yet"). **The data's format, for
            main to ship in its own header** (the UI only reads; one call at the launcher's start):
            `struct about_project { char name[64]; char licence[32]; char path[256]; }` (licence:
            the short name shown as the row's value, e.g. "GPL-2.0"; path: a plain-text licence
            file in the image, absolute; a licence shared by several projects is one entry per
            project, each with the text that names that project's copyright), `struct about_data {
            bool sample; char version[64]; char created_by[64]; char repo[128]; unsigned nproj;
            struct about_project proj[64]; }` (sample false from main; version: what follows
            "ArielOS · ", e.g. the stamped commit; repo: "github.com/Wellinator/project-ariel"),
            `void about_data_read(struct about_data *)`. (Superseded 2026-12-22: the "Created by"
            row and `char created_by[64]` above became the contributors' list, `ncontrib` and
            `struct about_contributor contrib[64]` with a name and a role, the row "Contributors";
            see `docs/DECISIONS.md`, 2026-12-22.) An empty field shows "Not known"; an
            unreadable path shows "The licence text could not be read.". Other names are fine with
            a note here, the UI adapts. Also for main (found by the UI track, not changed):
            `shell/font/OFL.txt` holds the Apache License 2.0 text (tools/fontc/Makefile copies
            `/usr/share/licenses/google-noto-fonts-common/LICENSE` to it); the file's name or the
            licence copied is wrong, to settle with the licence data. Settled in About step 1
            (2026-12-19, sdk/PROPOSAL-about-data.md 5A): `OFL.txt` is now the OFL-1.1 text,
            `fonts/LICENSE` of the font package's source (os/README/packages.md, "The licence
            texts and the About list"); tools/fontc/Makefile pins it instead of copying.
            **Main's header landed** (About step 2, 2026-12-19, CPU; review pending):
            `shell/launcher/about.h` with the names above, `about_data_read()` reading the image
            (sample false; version "<arielos-version> (<arielos-commit>)"; licences over 31 bytes cut
            at the last whole ", " item with "…"); the include in `about_screen.h:25` swapped by main
            (that line only). `about_test` and `ui_layout_test` now take the samples from
            `shell/about_samples.h` (the same values, main's struct). **For the UI track:**
            `about_standin.h` is included nowhere now, yours to keep or delete; comments in
            `settings.h` and `about_screen.h` still name it (left for you). **Done** (UI track,
            2026-12-20): the file deleted, the comments name `about.h`. On `main`. Owed: the board (step 3)
      - [x] The HUD's GPU time (note from the main track, 2026-11-18; done 2026-11-19, CPU,
            the author's option A): level 2 gains the row gpu p50 / max (`m.times.gpu_*`), level 3
            an area in `hud-gpu` under the frametime line (`bar[i].gpu_ns`), on its scale, a gap
            at an unknown sample; the panel 448 x 176 / 448 x 332 (`DESIGN.md` "Performance
            HUD"; `hud_test`, controls: from the screen time, the next picture's). Owed: the
            board (kms, the author: launcher-library, a title with the HUD at level 3)
      - [x] (f) Settings with real values only (2026-11-18, `shell/README.md` step (f)): reached
            from the bar; Display, Sound, Controllers, Performance, System, every row read-only
            and a value the system has (DRM, evdev, amdgpu, /proc, sysinfo, os-release, statvfs,
            the SDK's constants), the rail, the rows with the focused one's ring, the preview
            panel with the row's note and source. CPU all pass (41/41). Owed: the board
            (offscreen, kms `launcher-settings`). Not yet: the preview's drawings, editing (needs
            a place on disk for settings), the Sections hint's shoulder glyph
      - [x] (d) The Library as a grid (2026-11-17, `shell/README.md` step (d)): six square covers
            a row, the lift, the ring, the dim, the foot scrim, the name and facts, `pic0` behind;
            the bar takes the focus, L1 / R1 switch sections. Owed: the board (offscreen, kms)
      - [x] The backdrop without the wait, (a) the cache and pre-loading (2026-11-17,
            `shell/README.md`): the focused title's `pic0` and those one input away read ahead by
            two threads, an LRU of 3 to 8 screen-sized copies (64 MB budget). Dev PC, first visit,
            a move every 400 ms: mean 30 ms (147 before), worst 138 ms (504); after it 0 ms. CPU all
            pass, `ui_layout_test` 27/27 controls. The board `20261117-205617-shell-kms`: 44 of 46
            backdrops shown 0 to 2 ms after the focus (the first, cold, 405 ms); "instant"
      - [x] The backdrop, (b) the cross-fade (2026-11-17, `shell/README.md`): 520 ms on
            cubic-bezier(.2, .8, .2, 1) after the focus stands still 150 ms, two slots in one
            w x 2h texture; `ui_layout_test` section 14, 30/30 controls; the board: the author
            saw it, "ficou ótimo"
      - [x] The backdrop, (c) the copy on disk (2026-11-17, `shell/README.md`):
            `<root>/user/appmeta/<title id>/pic0.ariel-backdrop`, zlib level 1, written by the worker
            after its first read; dev PC at 2560 x 1080: 24 to 43 ms against 478 to 702 ms;
            `ui_layout_test` section 15, 32/32 controls. Owed: the board (two launches)
      - [ ] The Library's toolbar (filters, count, sort; needs play data kept), its Favorite and
            Sections hints (the shoulder prompts)
      - [x] (i) The Home menu over a title (2026-11-19, `shell/README.md` "Step (i)"): the stand-in in
            `shell/launcher/home_menu_draw.h` replaced by `DESIGN.md` "Home menu" in Settings' grammar and
            sizes (the `SET_*` constants now in `launcher/layout.h`): the veil, the wordmark and the title's
            name, the rail with "This title" alone (the author's choice: only the M3 actions exist), the
            rows Resume, Performance HUD, Close title, the "Close <title>?" question, the panel, the hint row.
            The contract gains `fam` (the hints' labels; `hud_live_fam_set`). CPU all pass: `menu_test`
            against Edge (`design/measure/hmenu-1920.txt`, four states: boxes exact, pixels within 1 / 255,
            control seen). The author approved the previews. Owed: the board on screen (`home-menu`, kms).
            Later: the status pill, the time played, the title's picture in the panel, the Home hint (no
            Home glyph yet), the glass's blur, the 260 ms opening
      - [x] (a) The numbered glyph and the hint row by action (2026-11-17): `launcher/prompt.h`
            is the prototype's `.gb`, two layers (disc, border) and the button's label as Label
            text (1 bottom, 2 right, 3 left, 4 top; the PlayStation's shapes since 2026-12-22); `launcher/home.h` lays a
            row of {action, verb} out from the right margin (`hint_row`, `hint_draw`). The
            prototype dropped the `.btn` diamond rules. CPU all pass, `ui_layout_test` 7/7
            controls (the "1" at x 1724 against Edge's 1723.828, tolerance 2.907; the circle
            composed within 1/255 of Edge's in the three themes; new control: the label at the
            circle's left edge). Not run on the board (in safe mode, shared)
      - [x] (b) The tab bar and the status pill (2026-11-17): `launcher/pill.h` (the pill's
            ends baked, the straight part a rectangle; heights 64 / 52 / 48), `home.h` `bar_pos`
            / `bar_draw`: Home / Library / Settings in glass, Home current (line, ink), the
            status "Pad 1 · HH:MM" at the right margin (the clock alone without a pad; since
            2026-11-18 the clock alone always, "HH:MM", the author's request). No bar
            focus yet, glass flat (no blur). CPU all pass, `ui_layout_test` 9/9 controls (text
            and boxes against Edge; the shapes per pixel within 45; the bar composed within
            1/255 in the three themes; new controls: the ends moved one unit, glass and line
            swapped). Not run on the board (in safe mode, shared)
      - [x] The pad's family (2026-11-17, `sdk/PROPOSAL-pad-family.md` 1A + 2A; 2A replaced 2026-12-22):
            `ariel_pad_get_device()` (vendor / product / name / driver; `ariel_pad_info` kept
            as the PS5's record), `prompt_family()` (vendor, then the SDK table's layout: the
            Machenike under xpad is Xbox). CPU: `pad_test` 8/8, `ui_layout_test` 10/10
            controls. The board's `pad-device` (gfx-ok) not run
      - [x] The Xbox letters in the launcher's circle (removed 2026-12-22; 2026-11-17, the proposal's step 3:
            A B X Y, `PADSET.xbox`, measured against Edge), chosen by `prompt_family()` from
            `ariel_pad_get_device()` each frame; `--dump` draws the Xbox family. CPU:
            `ui_layout_test` 12/12 controls ("A" x 1723 against Edge's 1722.891, tolerance
            2.907). Not run on the board
      - [x] (c1) The row of square cards and the ring (2026-11-17; the author: the PS5's Home,
            the focused title larger with `icon0` only scaled, never cut, the others smaller,
            `pic0` behind): focused 384 x 384, others 256 x 256 at brightness .82, the prototype's
            `targets()`; the ring and the empty card in nine parts; `DESIGN.md` and the prototype
            changed with it. CPU all pass, `ui_layout_test` 15/15 controls (14 boxes = Edge's; the
            nine parts = the shapes baked whole), `png_test` `object-fit: cover`. Not run on the
            board
      - [x] (c2) `pic0` as the Home's backdrop behind the row (2026-11-17): the focused title's
            `pic0.png`, framed as the prototype (`object-fit: cover`, 116 % box), opaque under ground
            at 40 % (the author's variant D; the prototype's numbers left 9 % of the light), read by
            a worker thread (0.4 to 0.7 s a title on the dev PC), a second texture. Sharp until the
            blur's step. CPU all pass, `ui_layout_test` 19/19 controls. Not run on the board
      - [x] The four type styles (2026-11-11): the atlas holds `DESIGN.md`'s 48/600, 32/600,
            32/400, 28/400 (static Noto Sans SemiBold and Regular, `.afn` version 2 with the
            weight); the launcher's text uses them. CPU all pass (`ui_cpu_test` 3/3 controls,
            600 against 400 coverage 1.35x); the board offscreen `20261111-174528-phase7` 7/7,
            every control seen; on screen with the layout `20261111-201245-phase7-kms` 2/2, yes
      - [x] Layout constants (2026-11-11): `launcher/layout.h` (the three themes' tokens, the
            Home's anchors as line-box tops, `ui_baseline()` by Edge's half-leading rule), the Home
            scene in `launcher/home.h`; the prototype measured in Edge (`shell/design/measure/`).
            CPU all pass, `ui_layout_test` 4/4 controls: 26 tokens = `DESIGN.md`, 190 advances per
            style within 0.5 + 2/64 px, the four baselines exact. On screen
            `20261111-201245-phase7-kms` 2/2 (every pixel of frame 0 and the last, 2150 frames
            sampled, control seen), visual answer yes
      - [x] The wordmark as a baked shape (2026-11-11): `launcher/brand.h` bakes the prototype's
            markup into the image atlas's tile 2 at the screen's scale (4 x 4 samples, as the
            ring), strokes in ink and the dot in focus; covers from tile 3. CPU all pass,
            `ui_layout_test` 5/5 controls (area against Edge's rendering 0.013 %, 4 x 4 against
            16 x 16 within 41/255); the board offscreen `20261111-203734-phase7` 7/7, every
            control seen; on screen `20261111-231831-phase7-kms` 2/2 (every pixel of frame 0 and
            the last, 2316 frames sampled, control seen), visual answer yes
      - [x] The pad's prompt beside the hint (2026-11-12): `launcher/prompt.h` bakes the
            prototype's `.btn` (the bottom button) as five layers in CSS's paint order into tile 2
            under the wordmark; the Home's hint row is now the prompt and "Play" in ink at x 158,
            as the prototype with the pad, none without titles. CPU all pass, `ui_layout_test`
            6/6 controls (circles' area against the exact one within 0.73 %, the dots equal to
            Edge's, the three themes composed within 2/255 of Edge's prompt); the board
            offscreen `20261112-081303-phase7` 7/7, every control seen; on screen: not yet run
      - [ ] Next drawn shapes: the lockup at boot, gradients (the depth gradient, the no-art
            card)
      - [ ] Edge draws a translucent border over a background with 8.8 % more coverage than the
            ring's exact area (`shell/README.md`, step 4); the launcher keeps the exact ring.
            Find the path in Skia's source if a finer border check is ever needed
      - [ ] The soft hyphen U+00AD: CSS draws it only at a line break, the atlas with the
            hyphen's advance and glyph (`shell/README.md`, step 2); make it zero width in
            `tools/fontc` or drop it in the layout
  - [x] Restart and Power off from the UI (asked by the author 2026-11-22, a release blocker: only
        the physical button or SSH turned the board off). Steps: (a) the rules, the guard on PID 1
        and the bar's power button with its menu and question, **done 2026-11-22** (CPU:
        `power_test`, `ui_layout_test` section 35; `shell/README.md`, "Power: restart and power
        off"; `DESIGN.md` "Power"); (b) the same two rows and the question in Settings, **done
        2026-11-22** (CPU: a category "Power", the rail's last, the question in the rows' place by
        the same `power_nav()`; `ui_layout_test` section 36; `shell/README.md`, "Step (b)"); (c) a new
        image, `ariel-update` on the board, the author with the pad: Power off turns off cleanly
        (the next boot shows no dirty file system), Restart restarts (on the author's board into
        Bazzite: the firmware's order, no BootNext written). (c) **done**: the author reported
        2026-11-24 that the bar's and Settings' Restart and Power off were tested on the board
        (no log kept in this track); the launcher's log on the board, read 2026-11-24 over SSH:
        `[power] PID 1 is ArielOS's init, Restart and Power off signal it: /etc/arielos-version
        is there and /proc/1/exe -> /init` (launcher built 2026-11-24 15:10).
        A later step, after (c) (asked by the author 2026-11-22, polish): the rest of the interface
        blurred while the menu is open. Today the content under the menu is cut (`ui_cut`); the blur
        needs the scene drawn to a texture and the menu on a layer above it, new GPU state (an
        offscreen test with a control, then kms). Proposed form: one frame taken when the menu
        opens, blurred once by the backdrop's passes, held while the menu is open
  - [x] The Home menu over a title in groups (2026-12-29, commits f0eb9f8, ac45706, 05ee553, 3e1bafe): Game, Performance,
        HUD and Patches with a rail, the title's name as the heading, L1 / R1 between groups, "game" for "title" in
        this menu, legible over a white picture (5.26:1). Rules, look and texts: `DESIGN/overlays.md` "Home menu". The
        design critique (impeccable, 27/40) and its fixes, then two reviews: the first and the second failed on texts
        only, corrected. Offline only. Left:
        - [ ] On the board, the author: `tests/plans/shell-kms.tests` `home-menu`, and a patch's choice kept after each way out
        - [ ] A sample of the HUD in the HUD group's panel, with no veil, while it is adjusted (previews first)
        - [ ] "Game" for "title" on the other screens
        - [ ] The HUD's level kept after a restart (today `g_hud_level`, memory only): to be asked
        - [ ] The focus ring's foot 3 % faded in a scrolled Patches list; a name over 127 bytes cut with no ellipsis
  - [ ] The Package Installer's screens: Debug Settings, the installer, Installation Location (previews approved by the
        author 2026-12-29 after their design critique; state and logic are the package track's). It lands with the Home menu
        - [x] The page's rules and words, with a test and its controls (`shell/pkg_screen_test`)
        - [x] The drawing in the launcher, approved on its real frames, after the design critique (`shell/pkg_draw_test`)
        - [x] Each job's end told, the packages' count in a drive's banner, the page of a PS4 game (`DESIGN/package-installer.md`)
        - [x] Those last ones approved by the author on their real frames, after the design critique (28/40)
        - [x] The independent review of all of it: passed (2026-12-29), nothing that loses data, hangs or crashes
        - [ ] From it, recorded ("Paused while a game is open" is done, the author's text): a drive pulled or swapped while its banner waits can be told all the same (`usb_sign.h`, the held result: drop it when the
              drive's phase is not done); a cancel question whose file left the list has the next row's panel (`pks_panel`: from `ask_row`).
              The package track's: an install does not check that its file is still the one shown, as a deletion does (`--is`):
              done there on 2026-12-30 (1d54ffe), and its end told here (`changed`)
        - [ ] From the critiques, left for later (the first version is closed): the bell's rows cut a failure's reason; the cancelled
              end has the download arrow; "(io 5)" in a banner; "Interrupted at its end" does not say what to look for
        - [ ] On the board, the author: `tests/plans/shell-kms.tests`, the `pkg-` cases
        - [ ] Glyphs for names outside Latin-1 (a step of its own; the file's name until then)
  - [ ] A file manager module (asked by the author 2026-11-10): the user manages their saves
        and titles and copies them from external devices: USB storage and the network
        (protocols to choose). Research the PS5's model first (its storage settings and the
        save data copy to USB / cloud, `docs/PS5-ALIGNMENT.md`), then a proposal; it needs the
        system storage the Settings items above also wait for, laid out as the PS5's tree (Part III,
        "The PS5's storage layout on disk"). Ties to SaveData's Backup calls
        (Part III, left to trap)
        - [ ] Titles between console storage and a USB drive, and their Delete:
              [`part1-phase7-ui-design-b/title-copy.md`](part1-phase7-ui-design-b/title-copy.md)
  - [ ] First titles: Phase 4 workloads, optional GPL engine port
  - [ ] Power on -> launcher on the Phase 6 image

