/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's layout constants against DESIGN.md and the prototype (shell/README.md,
 * "The system UI in the launcher", step 2). CPU only, run from the repository root.
 *
 *   1. Tokens: every role of launcher/layout.h's three themes equals its token in DESIGN.md's front
 *      matter (26 values; Art-led has no focus token).
 *   2. Advances: every glyph of the four styles in shell/font/ui.afn against the advance Edge gives
 *      the prototype's Noto Sans (shell/design/measure/home-1920.txt). Tolerance 0.5 + 2/64 px: the
 *      table rounds each advance to a whole pixel (0.5), and the browser's width is two LayoutUnit
 *      (1/64 px) measurements. The soft hyphen U+00AD is the one known difference (CSS draws it only
 *      at a line break); it is counted, not judged.
 *   3. Strings: the launcher's width of each measured string against the browser's without kerning,
 *      within n x (0.5 + 2/64) for n glyphs; the kerned width only reported (the atlas has no kerning,
 *      PRODUCT.md).
 *   4. Anchors: the Home's line-box tops equal the prototype's, and ui_baseline() gives the baseline
 *      Edge drew for each, exactly.
 *   5. The scene: launcher/home.h's Home at 2560 x 1080 draws each text as ui_text() at those
 *      baselines, quad for quad, and the wordmark as two image quads in the prototype's box.
 *   6. The wordmark (launcher/brand.h): its path strings are the prototype's top bar's, character for
 *      character (shell/design/home.html and the reference page measure/brand.html), and its coverage
 *      baked at 1080 lines judged twice:
 *      - the sampling: the atlas's 4 x 4 bake against the same shape at 16 x 16, per pixel within
 *        32 + 8 + 1 of 255: samples 1/4 px apart let an edge move up to 1/8 of a pixel's coverage with
 *        no sample changing (32), 1/32 for the 16 x 16 one (8), 1 for the two 8-bit roundings;
 *      - the geometry: against Edge's rendering of the markup (measure/brand-1920.png, white on black,
 *        scale 1): the area (total coverage) within 1 %, the judged number; nothing of Edge's in a 4 px
 *        frame around the box; per pixel within 96 of 255, NOT derived: Edge draws the strokes with
 *        eight coverage levels (observed, every stroke pixel is k x 255 / 8; the dot comes out
 *        analytic) from a sample pattern this test does not know, so 96 is our 1/8 plus two of its
 *        levels, wide enough for what was seen (80) and narrow enough to catch a one-pixel shift.
 *
 *   7. The pad's prompt (launcher/prompt.h): the CSS rules it reads are in the prototype (and the circle's
 *      rule, `.gb`, verbatim, in the reference page measure/prompt.html); its two layers and the four shapes baked at 1080
 *      lines judged against Edge's rendering of each alone (measure/prompt-1920.png; the shapes also 16 times as
 *      large): by their exact area (1 %), 4 x 4 against 16 x 16 and per pixel against Edge (a shape against the large one;
 *      at 24 px its place, on the pixels it covers whole or not at all, within 1; tolerances derived
 *      where the section says so; the border's 96 is not); then the three quads composed in each theme against Edge's prompt
 *      with the cross, on the pixels where every region agrees exactly, within 3. The verb "Play" and the
 *      prompt's circle (section 4) sit at the prototype's x, right-aligned, the shape 12 px in from its box.
 *
 *   8. The top bar (launcher/home.h bar_pos / bar_draw, launcher/pill.h): the rules read are the prototype's
 *      (the boxes' also in the reference page measure/pill.html); the tabs' and the status's text tops and
 *      baselines exactly Edge's, their x and the boxes within the widths' tolerance (text_tol); each pill's
 *      shape against Edge's alone (measure/pill-1920.png row 1, the prompt disc's tolerances); the bar composed
 *      in each theme against Edge's on the pixels 4 px or more from our edges, within 3.
 *
 *   9. The actions' shapes (launcher/prompt.h prompt_shapes), PlayStation's for every pad: each action's shape
 *      against a table written by hand and against the prototype's markup (ACTS, then PADSET); the regions' row in
 *      the atlas's tile 2, clear of the wordmark above and the pill ends below, at 720 to 2160 lines. In every scene
 *      whose hints are judged (Home, the bar, the title page, the sheet, Settings, Settings > Power's question, the notice) each
 *      drawn hint has the shape of its verb's role, written by hand, in its circle (hints_ok).
 *
 * Controls (each must be seen): a token changed by one in the last channel; the next style's advances;
 * the baseline without the half-leading; the scene's text searched one pixel lower; the wordmark baked
 * with a 5.0-unit stroke instead of 5.5 (its area must leave the 1 %) and compared one pixel right (its
 * pixels must leave the 96); the prompt's layers and shapes baked one unit lower and right (each must leave its
 * tolerance), each shape against Edge's next one (every one must leave its tolerance) and the disc's and border's tokens swapped (the composed colour must leave the 3 in every theme);
 * the shape at its circle's left edge instead of centred (must leave its tolerance); the scene searched for the
 * circle's shape in the cross's place (must not find it). The pill ends baked one unit lower and right (each kind must leave the per-pixel tolerance); the glass's and
 * the line's tokens swapped in the composed bar (every theme). The actions' table with
 * the cross and the circle swapped (must differ from the prototype); every drawn hint with the other role's shape
 * wanted, and looked for one pixel right (each must fail).
 *
 *  11. The backdrop (launcher/backdrop.h, step (c2)): the framing equals CSS's object-fit cover into the
 *      116 % box, centred, cut to the window (a box drawn whole and cropped, pixel for pixel, width- and
 *      height-deciding); the scene with a backdrop draws it first over the whole window: on the Home the slot's
 *      blurred frame, opaque, with no rectangle over the whole window, the composite equal to that frame within 1;
 *      on the title page the sharp frame under the page's scrim; without one nothing is drawn behind;
 *      backdrop_load reads a pic0.png the test
 *      writes and gives the framed picture, opaque, and nothing for a folder without one; the worker hands
 *      over only the newest request's result.
 *      Controls: the framing with no inset (must differ from the box), the composite with the sharp frame drawn
 *      instead and with the old flat scrim (ground at 40 %) kept over it (each must leave the 1), the worker's older
 *      answer finished and waiting when the newer is asked (must be seen waiting, and not handed).
 *  13. The backdrop's cache (backdrop.h back_cache_*, home.h ui_neighbours): pure, steps worked out by hand.
 *      Controls: plan-ignored, focus-not-first, busy-ignored.
 *  14. The cross-fade (backdrop.h back_ease, back_fade_*): the curve against CSS's cubic-bezier definition;
 *      the machine on a scripted clock, frame by frame by hand; the scene at half time against the sum by hand.
 *      Controls: fade-linear, no-settle (the focus taken as always still), slots-swapped.
 *  16. The title page (home.h page_pos, page_scrim, page_scene; page_shapes.h; step (e1)): the rules read are the
 *      prototype's; the crumb, the logo box, the facts, Play's text, icon, pill and ring against Edge's
 *      (measure.mjs with the page open), the tops, baselines and fixed boxes exactly, the widths within text_tol;
 *      the shapes 4 x 4 against 16 x 16 (the pill ends' tolerance), the triangle's area, points by hand; the
 *      scrim's gradients at points by hand and in the scene line by line and column by column; the scene's
 *      text, icon and hints, no tabs. Controls: page-skipped (section 12's navigation), shapes-moved,
 *      scrim-flipped, page-tabs.
 *  17. Information (home.h page_pos, sheet_pos, sheet_rows, size_text, path_wrap, sheet_scene; dirsize.h; param.h
 *      contentVersion; step (e2)): the rules read are the prototype's; the round button, its icon, label and ring,
 *      the sheet's box, title, name, rows and close hint against Edge's (measure.mjs with Information focused and
 *      the sheet open), exactly but for the column's x (it holds Play's width: text_tol); the new shapes' points by
 *      hand and the icon's area; the scene with Information focused and with the sheet open; the sizes' text, a
 *      path's wrap, a folder's size against lstat's blocks with a hard link once and the folder reached through a
 *      link. Controls: info-skipped (section 12's navigation), sheet-status (the closed sheet's scene draws the
 *      status pill the open one covers), links-twice (a sum over every name counts the hard link again).
 *  15. The backdrop's copy on disk (backdrop.h backdrop_get, back_copy_*): the path from the title's folder;
 *      the first read writes it, the second takes it, byte for byte the framed picture; the pic0's mtime alone
 *      changed, another pic0, another screen size, a flipped byte and a short file each framed again; copies off
 *      write nothing; no pic0, no picture.
 *      The copy is the frame (the screen and the box's margin, backdrop_frame); no blurred copy is written
 *      (since 2026-11-19 the GPU makes the blurred picture).
 *      Controls: stale-copy (a reader trusting the copy's own header), unchecked-copy (the flipped stream
 *      inflated with no check).
 *  19. The blurred backdrop (backdrop.h; the blur step, on the GPU since 2026-11-19): the frame's centre
 *      (backdrop_frame) is backdrop_cover's picture byte for byte; the kernel (back_geom_of) sums to 1, symmetric, 23
 *      taps at 1080 lines; back_look_aurora against home.html's Aurora
 *      tokens and measure/backdrop.html's rules against home.html's (copied verbatim); backdrop_soft (the frame, then
 *      back_blur_ref: the GPU's two passes on the CPU) of the synthetic
 *      measure/backdrop-src.png against Edge's rendering of the same stack (measure/backdrop-1920.png) and of the
 *      blur alone (measure/blur-1920.png, the art's full range). Tolerances from the measurement (2026-11-18, blur
 *      8 px, brightness .75, opacity .9, the author's choice: the stack within 6, mean 0.51; the blur alone within
 *      10, mean 0.24: Skia's blur and the spec's three boxes on a copy at half size are two approximations of the
 *      same Gaussian, the worst pixels on the test picture's hard edges), plus two levels a channel: the stack
 *      within 8, mean 0.65; the blur within 12, mean 0.4.
 *      The scratch copy (2026-11-19, one copy of 16 bits a channel, cut to what the screen reads): its place and
 *      size at 1920 x 1080 and the bytes back_scratch_bytes gives at 1920 / 2560 x 1080 and 3840 x 2160 (by hand,
 *      below); the picture with it against the same passes with the copy kept in floats (the first form's four
 *      passes, value for value): every byte within 1 (a value moves by at most 1 / 131070 a channel, the picture by
 *      far less than a level, so only a value within that of a half level rounds the other way).
 *      Controls: radius-off (blur 7 for 8: must leave the blur's tolerance), hue-missing (hue-rotate left out: must
 *      leave the stack's), margin-shifted (the frame's centre read a pixel off: not backdrop_cover's picture),
 *      crop-short (the scratch copy's first and last r rows left unmade: must leave the tolerance of 1).
 *  23. The Home row's eased move (launcher/move.h, home.h row_retarget, ui.h ui_move_*): the prototype's two moves
 *      to the right (measure/move-1920.txt: Edge's transitions paused every 10 ms, measure.ps1 -Script move.mjs),
 *      each card's and the ring's box between where it began and its place at move_factor(t) within MOVE_EDGE_TOL
 *      of Edge's left and left + width (Edge holds them in LayoutUnit, 1/64 px); each edge snapped as Chromium
 *      paints the box (to the nearest pixel; an edge within 1/32 px of a half not judged); the first card's nine
 *      parts at each step are the shape drawn at rest in its snapped box (joined, corners unscaled); ui_texel on a
 *      texel's edge; the factor 0, 1, increasing.
 *      Controls: ease-off (the progress without the curve), snap-floor (each edge to the pixel below),
 *      anchor-wrong (every edge on the box's left / top: the parts carried, not stretched).
 *  24. The Library's focus along a row (home.h lib_retarget, library_scene; ui.h ui_move_colour, shell/ui_move.vert's
 *      colour): one move to the right in the grid (measure/lib-move-1920.txt, measure.ps1 -Script lib-move.mjs: the
 *      covers' transform and filter and the ring's left, paused every 10 ms), the drawn scene at move_factor(t):
 *      how lifted each cover is (from Edge's painted width) within 1e-3, its brightness (the art's colour at e)
 *      within 3e-4, its painted box within the error at rest plus half a pixel, the ring within half a pixel.
 *      Controls: lib-ease-off (the progress without the curve), colour-jump (the colour at rest from the start),
 *      ring-stays (the ring at its place from the start).
 *  25. The Library's grid scrolled by a row (home.h lib_retarget's offset, library_scene's window; ui.h ui_clip,
 *      ui_runs): one move down in the grid (measure/lib-scroll-1920.txt, measure.ps1 -Script lib-scroll.mjs: the
 *      grid's translateY, the covers' transform and filter, the ring's top, paused every 10 ms), the drawn scene at
 *      move_factor(t): covers 0, 6 and 12 (the row leaving, the focus's row, the row coming in) as painted within the
 *      error at rest plus half a pixel, the ring (still on the screen) within half a pixel, the brightness within
 *      3e-4; every cover's art clipped to the window, and on the pixels nothing drawn outside it.
 *      Controls: scroll-off (no scroll), ring-scrolls (the ring carried with the grid), clip-off (no clip).
 *  26. The mask of the Library grid's window (home.h library_scene; ui.h ui_mask, ui_mask_at; shell/ui_move.frag,
 *      ui_move_img.frag): two columns, opaque white and grey 128, under the window's mask against Edge
 *      (measure/mask-1920.png, brand.ps1 -Page mask: .gridwrap's rule verbatim), every pixel exact; at rest every
 *      quad of the grid masked and no other, its move vertices carrying the mask.
 *      Controls: mask-off (no mask), fade-wrong (a 24 px top fade), unrounded (the mask not rounded to 8 bits
 *      before the colour, against Edge's grey), mask-unset (a clipped quad left unmasked).
 *  27. The change of screens (launcher/move.h view_factor; home.h view_mark; ui.h ui_view, ui_list_v,
 *      ui_quad_rgba_at's v; shell/ui_move.vert): Home to Library and Library to Settings (measure/view-1920.txt,
 *      measure.ps1 -Script view.mjs: each view's opacity and visibility, paused every 10 ms) against view_factor, the
 *      view shown visible and the one left hidden at once; in each section the view's quads marked and the
 *      wordmark's and the bar's not, the alpha times v, the move vertices and the uniform buffer carrying it.
 *      Controls: view-ms-off (the move's 260 ms), no-fade (opaque at once), bar-fades (the bar marked with the view).
 *  28. The title page's opening and closing (launcher/move.h rise_factor, view_factor; home.h page_scene's rise,
 *      view_mark on the page, bar_draw's view_tabs): against Edge (measure/page-1920.txt, measure.ps1 -Script page.mjs:
 *      paused every 10 ms) the page's opacity and each .rise's translation opening, the Library's and the tabs'
 *      opacity closing, the one left hidden at once; every quad of the page marked with the view, the logo's, the
 *      facts' and the action row's (only theirs) risen by RISE_PX (1 - e) within half a pixel on whole pixels, the
 *      move vertices from RISE_PX lower; closing, the tabs' quads faded in and the wordmark's and the status pill's
 *      not. Controls: rise-no-delay, rise-ms-off (the move's 260 ms), tabs-at-once, all-rise (the crumb and the
 *      hints risen too), tabs-unmarked (view_tabs unset).
 *
 *  29. The backdrop under the title page (launcher/backdrop.h back_look_page, back_sweep; home.h scene_ui's .pscrim;
 *      shafts.h shafts_opacity): home.html's --page-filter and transitions in its text; against Edge
 *      (measure/page-back-1920.txt, measure.ps1 -Script page-back.mjs: paused every 10 ms, the page opened, then
 *      closed) each filter function, the art's opacity, .scrim's, #shafts' and .pscrim's at every step; a close from
 *      the middle starting where the open stood; the look at f = o = 0 the Home's, picture for picture; at f = o = 1
 *      the frame's centre unblurred at brightness .9 with .depth and no .scrim; the scene's .pscrim at the factor.
 *      Controls: art-ms-off (the art's opacity over 420 ms), scrim-stays (.scrim not cleared), shafts-of-shafts
 *      (the page's shafts at .3 of .9, as before).
 *
 *  30. The boot screen (launcher/boot.h; home.h boot_scene, scene_boot): the lockup's paths, box, strokes and the
 *      boot's time in home.html's text (the paths and strokes also in the reference page measure/boot.html); its box
 *      against Edge's (measure/boot-1920.txt, measure.ps1 -Script boot.mjs); its coverage at 1080 lines, the ink and
 *      the moon each against Edge's rendering in its own channel (measure/boot-1920.png, brand.ps1 -Page boot), with
 *      section 6's tolerances; the bake composed opaque with a deep corner; off by itself at BOOT_END_MS and at once on
 *      a key, the fade's opacity against boot_alpha every 10 ms; the scene alone (five parts, every pixel once,
 *      nothing under it) and fading (the screen under it, the parts at the alpha), at 1920 and 2560 x 1080.
 *      Controls: boot-orbit-wide (the orbit at 5.5), boot-right (one pixel right), boot-fade-in-ms (300 ms, the
 *      layer's coming on), boot-linear (no --ease).
 *  31. Why a title ended (home.h note_layout, notice_scene; DESIGN.md "Why a title ended"): against Edge
 *      (measure/te-1920.txt, measure.ps1 -Script te.mjs: Close focused, Details shown, a long summary, subject and log)
 *      the top line, each line of the summary, the subject and the log (the texts equal, the log cut at 10 lines),
 *      the code, the rows' boxes exactly and their labels, the focus, the hints; the scene draws each text there, the
 *      veil first over the whole screen and none of Home's words. The prototype has two rows, Close and Details; the
 *      launcher three (sdk/PROPOSAL-error-reports.md option 7, step 4b: Save report between them, a stand-in until
 *      the UI track measures it): Edge's Close is row 0, its Details row 2 and its log one row step (a row and
 *      SET_GAP) lower, Save report row 1 one step under Close; Edge's focus on Details is the launcher's row 2.
 *      The Save's status line (step 4b, no Edge measure): under the rows by NOTE_COL_GAP, the log under it by
 *      NOTE_COL_GAP, drawn by the scene; the log never past the hint row's top (Edge's lines, as many as fit).
 *      The Save's phase (home.h note_at_of) against main's sentence (report_status_text) for every run state, and its
 *      look per phase (the author's design of 2026-12-19, no Edge measure): the row "Report saved" once saved, Back
 *      alone on that row, the line in ink for the result (saved, failed) and dim otherwise, the USB sign's dot only
 *      while saving (in the column's padding, centred on the line, the focus colour at its pulse).
 *      Controls: notice-moved (every Edge box 8 px down), notice-uncut (the log wrapped to 12 lines, not cut at
 *      360 px), notice-no-status (the scene drawn without its status line), notice-over-hints (the log cut at 360 px
 *      only, the status line shown: past the hint row), notice-busy-as-none (note_at_of reads an older notice's save
 *      as no status), notice-dot-always, notice-result-dim, notice-row-kept, notice-hint-kept (home.h NOTE_CTL_*).
 *  34b. Options' frame-rate cap (home.h page_opts, popt_box_lay, page_menu_draw; launcher/rate_cap_text.h): the items
 *      after the storage actions (the 1 px rule only after them), the values from the mode's refresh, the Options
 *      button for every library game with a title id, Confirm stepping with the wrap and the menu open, the layout's
 *      room for the rule and the foot, the note wrapped to the foot and drawn only while the item is focused, inside
 *      the box. Controls: cap-old-button, cap-menu-closes, cap-no-room, cap-foot-shown, cap-rule-title1.
 *  34c. a title that cannot start (home.h title_cannot_run, page_cannot, page_focus, title_facts), a PS4 game: Play drawn dim
 *      and never focused, the reason and the facts under it, no confirm on it. Controls: tcr_ctl's TCR_CTL_*.
 *  35. The power button and its menu (home.h bar_pos, pwr_layout, power_scene; launcher/power.h; ui.h ui_cut;
 *      DESIGN.md "Power"): against Edge (measure/pwr-1920.txt, measure.ps1 -Script pwr.mjs, 10 states) the pill 8 px
 *      left of the button, the button's and its icon's boxes, which of the button and the tabs is the focused one,
 *      the menu's box, each item's box, label, baseline and focus, the value of an item that is off, the question's
 *      lines (the texts equal: the same wrap) and first baseline, the words (launcher/power.h's); the scene draws each
 *      text there and nothing of the section inside the menu's box; ui_cut on made-up quads against every pixel; the
 *      icon's shape against its 16 x 16 bake; the navigation by hand (the button reached past Settings with and
 *      without titles, the menu, the question, NAV_POWER once). Controls: power-old-corner (the pill still at the
 *      right margin), power-ask-on-act (launcher/power.h POWER_CTL_ASK_ON_ACT: the question's action row focused),
 *      power-uncut (the same count on the scene with the menu closed: the section's quads are in the box),
 *      power-menu-moved (every Edge box 8 px down).
 *  35b. Nothing under the two menus over a view (home.h page_menu_draw, gcr_list_draw; ui.h ui_cut_from, ui_still): at
 *      1920 x 1080 and 2560 x 1080, every pixel inside Options' box is drawn by the menu's own quads over the page's
 *      scrim alone (a long name with and without an icon, and with the frame-rate cap as Options' only item; at rest
 *      and in the page's rise: 24 scenes), that scrim drawn apart, whole, where the menu's cut cannot reach it; inside
 *      the GPU clock list's box by the list's own alone (also with the rows under it drawn: 4 scenes); every pixel
 *      outside as with nothing cut. Controls: options-uncut, options-scrim-cut (the scrim cut with the page),
 *      options-rise-moves (the rise's moving quads cut whole: gone outside the box too), gclk-uncut (the rows under
 *      the list drawn, not cut). --png DIR: both menus before and after, no test run.
 *  36. Settings > Power (settings.h settings_build, set_power_panel; home.h nav_settings, set_pw_layout,
 *      settings_scene; launcher/power.h's rules and words; DESIGN.md "Power", Settings): against Edge
 *      (measure/spw-1920.txt, measure.ps1 -Script spw.mjs, 12 states) the category the rail's last, its two rows
 *      (boxes, labels, the chevron, or off with why as the value and no chevron), the question's lines in the rows'
 *      place (the texts equal: the same wrap) and its two answers, the one line once sent, the panel's heading,
 *      note and source line, which hints show and the confirm hint's word; the scene draws each text there, no row
 *      under the question, the hint row's verbs where hint_row puts them; the navigation by hand (the rows, the
 *      question, the safe answer and Back return to the row asked about, NAV_POWER once, then nothing; off: no
 *      focus, no question). Controls: spw-moved (every Edge box 8 px down), spw-ask-on-act (POWER_CTL_ASK_ON_ACT
 *      through ui_nav against Edge's question), spw-no-ask (POWER_CTL_NO_ASK) and spw-off-runs (POWER_CTL_OFF_RUNS)
 *      against the navigation by hand.
 *  37. The design grid on a screen narrower than 16:9 (layout.h ui_grid_h, ui_grid_ox, ui_grid_oy; DESIGN.md
 *      "Layout"): on 1920 x 1200, 1280 x 800 and 1280 x 1024 the grid fitted to the width and centred, every quad of
 *      eight states (Home with one title, the Library, Settings, the power menu, the bell's panel, the Information
 *      sheet, the banner, the launch screen) inside the screen, the OSK's panel and the Home menu over a title the
 *      same as on the grid's own W x he screen moved down by the band (the menu's veil over both bands, pixel for
 *      pixel), and so the message dialog (msg_draw) and the save dialog's list (save_draw, 20 saves scrolled to
 *      the 12th, its panel), every pixel off their veil inside the grid; on 1280 x 720, 1366 x 768, 1920 x 1080,
 *      2560 x 1080, 2560 x 1440, 3440 x 1440 and 3840 x 2160 the grid's geometry the old grid's (he = h, oy 0, ox
 *      (w - floor(1920 h / 1080)) / 2), and on 1360 x 768 he 765, ox 0, oy 1 (fit_geom). That the drawing itself is
 *      unchanged at 16:9 rests on the other sections' pinned values at 1920 x 1080, not on this one. Controls:
 *      grid-by-height (UI_GRID_CTL_BY_H: the old grid on 1920 x 1200 fails the first part, both dialogs included,
 *      and the 1360 x 768 geometry), grid-by-width (UI_GRID_CTL_BY_W: the grid scaled by the width alone fails the
 *      geometry on 2560 x 1080 and 3440 x 1440).
 *
 * Exit 0 = all right and every control seen; 3 otherwise; 1 setup.
 */
#define _GNU_SOURCE     /* nftw (launcher/dirsize.h) */
#define NCONTROLS 132   /* the controls below, each must be seen */
#define BOOT_BOX_TOL         0.02   /* section 30: Edge's width in 1/64 px (0.008) and its scale from it (0.006 over the box) */
#define BOOT_LATE_MS         21     /* section 30: Edge's timers: the orbit's end on a frame (16.7 ms), setTimeout (4) */
#define SHAFTS_EDGE_MAX_BODY 5     /* section 21: within 3, mean 0.17 measured (2026-11-18), plus two levels */
#define SHAFTS_EDGE_MEAN     0.3
#define SHAFTS_EDGE_IN       18     /* px: the blur's reach (3 sigma of 6 px) from the window's edges */
#define DUST_EDGE_MAX        16     /* section 22: within 14, mean 0.16 measured (2026-11-18), plus two levels: the */
#define MOVE_EDGE_TOL        0.02   /* section 23: Edge's LayoutUnit (1/64 px) and float rounding */
#define VIEW_EDGE_TOL        2e-6   /* section 27: Edge's 6 decimals (5e-7), the opacity in float (6e-8), its curve's solve */
#define SWEEP_EDGE_TOL       1e-5   /* section 29: the factor (each number over its range): Edge's 6 significant digits
                                       * (hue-rotate(-10.8479deg): 5e-5 of 12, 4e-6), its curve's solve (2e-6) */
#define RISE_EDGE_TOL        8.2e-5 /* section 28: Edge's matrix in 6 significant digits (14.2062: 5e-5 from 10 px), 16 px x VIEW_EDGE_TOL */
#define DUST_EDGE_MEAN       0.3    /* 14 at a sub-pixel square, which Edge lights ~1.8 x its area (the launcher: the area) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "launcher/home.h"
#include "launcher/home_menu_draw.h"     /* section 37: the Home menu over a title */
#include "launcher/osk_draw.h"           /* section 37: the OSK's panel */
#include "launcher/save_draw.h"          /* section 37: the message and save dialogs (msg_draw.h with it) */
#include "about_samples.h"
#include "launcher/dirsize.h"
#include "launcher/png.h"
#include "launcher/shafts.h"
#include "launcher/dust.h"
#include "launcher/move.h"
#define BOOT_FADE_TOL        (0.5 / 2048 + VIEW_EDGE_TOL)   /* section 30: boot_alpha in k / 2048, rounded */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

/* A w x h 8-bit RGB PNG of rgba (alpha dropped), filter None, for backdrop_load (section 11). 0 or -1. */
static int write_png_rgb(const char *path, const uint8_t *rgba, unsigned w, unsigned h)
{
	const size_t raw_n = (size_t)h * (1 + 3 * (size_t)w);
	uint8_t *raw = malloc(raw_n);
	uLongf zn = compressBound(raw_n);
	uint8_t *z = malloc(zn);
	if (!raw || !z)
		return -1;
	for (unsigned y = 0; y < h; y++) {
		uint8_t *r = raw + (size_t)y * (1 + 3 * (size_t)w);
		r[0] = 0;
		for (unsigned x = 0; x < w; x++)
			memcpy(r + 1 + 3 * x, rgba + ((size_t)y * w + x) * 4, 3);
	}
	if (compress(z, &zn, raw, raw_n) != Z_OK)
		return -1;
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	fwrite(sig, 1, 8, f);
	const uint8_t ihdr[13] = { w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0 };
	const struct { const char *type; const uint8_t *d; uint32_t n; } ch[3] = {
		{ "IHDR", ihdr, 13 }, { "IDAT", z, (uint32_t)zn }, { "IEND", NULL, 0 } };
	for (unsigned k = 0; k < 3; k++) {
		const uint8_t len[4] = { ch[k].n >> 24, ch[k].n >> 16, ch[k].n >> 8, ch[k].n };
		fwrite(len, 1, 4, f);
		fwrite(ch[k].type, 1, 4, f);
		if (ch[k].n)
			fwrite(ch[k].d, 1, ch[k].n, f);
		uLong c = crc32(0, (const Bytef *)ch[k].type, 4);
		if (ch[k].n)
			c = crc32(c, ch[k].d, ch[k].n);
		const uint8_t cb[4] = { c >> 24, c >> 16, c >> 8, c };
		fwrite(cb, 1, 4, f);
	}
	fclose(f);
	free(raw);
	free(z);
	return 0;
}

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

#define ADV_TOL (0.5 + 2.0 / 64.0)

static char *read_text(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *p = malloc((size_t)n + 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (p) {
		p[n] = 0;
		if (len)
			*len = (size_t)n;
	}
	return p;
}

/* ---- 1. DESIGN.md's colour tokens ---- */

struct token { char name[48]; struct ui_tok v; };

/* The front matter's "colors:" block: "  name: \"#RRGGBB\"" or "  name: \"rgba(r, g, b, .50)\"". */
static int parse_tokens(const char *md, struct token *t, int max)
{
	const char *p = strstr(md, "\ncolors:\n");
	if (!p)
		return -1;
	p += 9;
	int n = 0;
	while (*p == ' ' && n < max) {
		char name[48], val[64];
		const char *eol = strchr(p, '\n');
		if (!eol)
			break;
		if (sscanf(p, " %47[a-z-]: \"%63[^\"]\"", name, val) == 2) {
			unsigned r, g, b, a = 100;
			float af;
			if (val[0] == '#' && sscanf(val + 1, "%06x", &r) == 1) {
				snprintf(t[n].name, sizeof t[n].name, "%s", name);
				t[n++].v = (struct ui_tok){ r, 100 };
			} else if (sscanf(val, "rgba(%u, %u, %u, %f)", &r, &g, &b, &af) == 4) {
				a = (unsigned)lroundf(af * 100.0f);
				snprintf(t[n].name, sizeof t[n].name, "%s", name);
				t[n++].v = (struct ui_tok){ r << 16 | g << 8 | b, a };
			}
		}
		p = eol + 1;
	}
	return n;
}

static const struct token *find_token(const struct token *t, int n, const char *name)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(t[i].name, name))
			return &t[i];
	return NULL;
}

/* The roles of a theme and their DESIGN.md names. Returns the mismatches (printed when loud). */
static int check_theme(const struct ui_theme *th, const char *const names[9], const struct token *t, int nt,
                       int *checked, bool loud)
{
	const struct ui_tok *v[9] = { &th->ground, &th->deep, &th->ink, &th->dim, &th->glass, &th->glass_strong,
	                              &th->line, &th->empty, &th->focus };
	static const char *const role[9] = { "ground", "deep", "ink", "dim", "glass", "glass-strong", "line", "empty",
	                                     "focus" };
	int bad = 0;
	for (int i = 0; i < 9; i++) {
		const struct token *k = find_token(t, nt, names[i]);
		if (i == 8 && !th->has_focus) {         /* no token, and none in DESIGN.md */
			if (k) {
				bad++;
				if (loud)
					printf("FAIL: %s has no focus colour here but DESIGN.md has %s\n", th->name, names[i]);
			}
			continue;
		}
		(*checked)++;
		if (!k || k->v.rgb != v[i]->rgb || k->v.a100 != v[i]->a100) {
			bad++;
			if (loud)
				printf("FAIL: %s %s is %06X/%u, DESIGN.md %s is %s%06X/%u\n", th->name, role[i], v[i]->rgb,
				       v[i]->a100, names[i], k ? "" : "(missing) ", k ? k->v.rgb : 0, k ? k->v.a100 : 0);
		}
	}
	return bad;
}

static const char *const theme_names[UI_NTHEMES][9] = {
	[UI_AURORA] = { "abyss-ground", "deep-trench", "foam-ink", "tide-dim", "sea-glass", "sea-glass-strong",
	                "surface-line", "empty-card", "mint-focus" },
	[UI_MONO] = { "mono-ground", "mono-deep", "mono-ink", "mono-dim", "mono-glass", "mono-glass-strong", "mono-line",
	              "mono-empty", "mono-focus" },
	[UI_ART] = { "art-ground", "art-deep", "art-ink", "art-dim", "art-glass", "art-glass-strong", "art-line",
	             "art-empty", "art-focus" },
};

/* ---- the prototype's measurements ---- */

struct m_elem { char name[16]; unsigned size, weight, line; double top, left, base, w; char text[160]; };
struct m_str { unsigned style; double kern, nokern; char text[160]; };
struct m_box { char name[16]; double x, y, w, h, bright; };
struct meas {
	struct m_elem e[48]; int ne;
	struct m_box b[64]; int nb;
	double adv[UI_NSTYLES][256]; bool has[UI_NSTYLES][256]; int nadv;
	struct m_str s[64]; int ns;
};

static int style_of(const char *n)
{
	static const char *const k[UI_NSTYLES] = { "HEADLINE", "TITLE", "BODY", "LABEL" };
	for (int i = 0; i < UI_NSTYLES; i++)
		if (!strcmp(n, k[i]))
			return i;
	return -1;
}

/* The quoted tail of a line: the text between the first '"' and the last one. */
static void quoted(const char *line, char *out, size_t outsz)
{
	const char *a = strchr(line, '"'), *b = strrchr(line, '"');
	out[0] = 0;
	if (a && b > a)
		snprintf(out, outsz, "%.*s", (int)(b - a - 1), a + 1);
}

static int parse_meas(char *txt, struct meas *m)
{
	memset(m, 0, sizeof(*m));
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		char st[16];
		unsigned cp;
		double a, b;
		if (!strncmp(line, "box ", 4) && m->nb < 64) {
			struct m_box *b = &m->b[m->nb];
			b->bright = 1;
			if (sscanf(line + 4, "%15s %lf %lf %lf %lf %lf", b->name, &b->x, &b->y, &b->w, &b->h, &b->bright) >= 5)
				m->nb++;
		} else if (!strncmp(line, "elem ", 5) && m->ne < 48) {
			struct m_elem *e = &m->e[m->ne];
			if (sscanf(line + 5, "%15s %u %u %u %lf %lf %lf %lf", e->name, &e->size, &e->weight, &e->line, &e->top,
			           &e->left, &e->base, &e->w) == 8) {
				quoted(line, e->text, sizeof e->text);
				m->ne++;
			}
		} else if (!strncmp(line, "adv ", 4) && sscanf(line + 4, "%15s %u %lf", st, &cp, &a) == 3) {
			const int s = style_of(st);
			if (s >= 0 && cp < 256) {
				m->adv[s][cp] = a;
				m->has[s][cp] = true;
				m->nadv++;
			}
		} else if (!strncmp(line, "str ", 4) && m->ns < 64 && sscanf(line + 4, "%15s %lf %lf", st, &a, &b) == 3) {
			const int s = style_of(st);
			if (s >= 0) {
				m->s[m->ns] = (struct m_str){ (unsigned)s, a, b, "" };
				quoted(line, m->s[m->ns].text, sizeof m->s[m->ns].text);
				m->ns++;
			}
		}
	}
	return m->ne && m->nadv && m->ns ? 0 : -1;
}

static const struct m_elem *find_elem(const struct meas *m, const char *name)
{
	for (int i = 0; i < m->ne; i++)
		if (!strcmp(m->e[i].name, name))
			return &m->e[i];
	return NULL;
}

/* Edge's coverage (0 to 255) of a prompt's shape at pixel (x, y) of its 24 px svg, from measure/prompt.html's row 3: the svg
 * 16 times as large at x 96 + 400 shape, y 500, averaged; 0 outside. */
static int big_cover(const struct png_image *ref, unsigned shape, int x, int y)
{
	unsigned sum = 0;
	if (x < 0 || y < 0 || x >= PROMPT_VIEW || y >= PROMPT_VIEW)
		return 0;
	for (int j = 0; j < 16; j++)
		for (int i = 0; i < 16; i++)
			sum += ref->rgba[((size_t)(500 + 16 * y + j) * ref->w + 96 + 400 * shape + (unsigned)(16 * x + i)) * 4];
	return (int)((sum + 128) / 256);
}

static const struct m_box *find_box(const struct meas *m, const char *name)
{
	for (int i = 0; i < m->nb; i++)
		if (!strcmp(m->b[i].name, name))
			return &m->b[i];
	return NULL;
}

/* A measured text's tolerance against the launcher's width of it: n glyphs x ADV_TOL (the table's whole-pixel
 * advances) plus the prototype's kerning (its kerned width against the sum of its unkerned advances). */
static double text_tol(const struct meas *m, unsigned style, const struct m_elem *e)
{
	double nokern = 0;
	int n = 0;
	for (const char *c = e->text; *c;) {
		const unsigned cp = ui_utf8_next(&c);
		nokern += cp < 256 ? m->adv[style][cp] : 0;
		n++;
	}
	return n * ADV_TOL + fabs(e->w - nokern);
}

/* ---- 8. the top bar's pills ---- */

/* The coverage (of 255) at pixel (x, y) of a pill of kind k drawn at (X, Y) W wide at 1080 lines, from the baked
 * ends b (pitch px): what launcher/home.h's pill_draw() lays there. */
static int pill_cov(const uint8_t *b, unsigned pitch, unsigned k, int X, int Y, int W, int x, int y)
{
	const int cw = (int)pill_cap_px(k, 1080), ch = (int)pill_h_px(k, 1080);
	if (y < Y || y >= Y + ch || x < X || x >= X + W)
		return 0;
	if (x < X + cw)
		return b[((size_t)(y - Y) * pitch + pill_end_x(k, PILL_LEFT, 1080) + (unsigned)(x - X)) * 4 + 3];
	if (x >= X + W - cw)
		return b[((size_t)(y - Y) * pitch + pill_end_x(k, PILL_RIGHT, 1080) + (unsigned)(x - (X + W - cw))) * 4 + 3];
	return y < Y + (int)pill_d[k] ? 255 : 0;
}

/* ---- 2. advances ---- */

/* Glyphs of style `ours` beyond the tolerance against the browser's style `theirs`; *shy: U+00AD's. */
static int adv_beyond(const struct ui_font *f, const struct meas *m, unsigned ours, unsigned theirs, int *judged,
                      double *maxd, bool loud)
{
	int bad = 0;
	*judged = 0;
	*maxd = 0;
	for (unsigned cp = 0; cp < 256; cp++) {
		if (!m->has[theirs][cp] || cp == 0xad)
			continue;
		const struct afn_glyph *g = ui_glyph(f, ours, cp);
		const double d = g ? fabs(g->advance - m->adv[theirs][cp]) : 1e9;
		(*judged)++;
		if (d > *maxd)
			*maxd = d;
		if (d > ADV_TOL) {
			bad++;
			if (loud && bad <= 8)
				printf("FAIL: %s U+%04X: table %d, prototype %.3f\n", ui_styles[ours].name, cp, g ? g->advance : -1,
				       m->adv[theirs][cp]);
		}
	}
	return bad;
}

/* ---- 5. the scene ---- */

/* The quads ui_text() makes for (style, x, base, s) appear in a run in the list. */
static bool has_text(const struct ui_list *l, const struct ui_font *f, unsigned style, int x, int base, const char *s)
{
	struct ui_quad q[256];
	struct ui_list want = { q, 0, 256, false, 0, 0 };
	ui_text(&want, f, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == q[k].x && l->q[i + k].y == q[k].y && l->q[i + k].w == q[k].w &&
		       l->q[i + k].h == q[k].h && l->q[i + k].u == q[k].u && l->q[i + k].v == q[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}

/* A hint as the design has it, written by hand where a scene is judged: its verb, and the shape of the button of the
 * verb's role: circle for the one that goes back (Back, the notice's Close), cross for the one that confirms (which may
 * say Close too, the focused row's name). Never read from home.h's rows nor from prompt_shapes. */
struct want_hint { const char *verb; enum prompt_shape shape; };

/* Is the shape of the prompt whose box's corner is at the screen's (x, y) the atlas's region of `shape`, once, the box's
 * size, with no other shape's region there? */
static bool shape_quad(const struct ui_list *img, const struct lib_geom *g, int x, int y, enum prompt_shape shape)
{
	const int pp = (int)prompt_px(g->lines);
	unsigned px, py, n = 0, right = 0;
	lib_prompt_xy(g, &px, &py);
	for (unsigned i = 0; i < img->n; i++) {
		const struct ui_quad *q = &img->q[i];
		if (q->v != py || q->u < px + PROMPT_NLAYERS * (unsigned)(pp + 1) || q->u >= px + prompt_row_w(g->lines) || q->x != x || q->y != y)
			continue;
		n++;
		right += q->w == pp && q->h == pp && q->u == px + (PROMPT_NLAYERS + (unsigned)shape) * (unsigned)(pp + 1);
	}
	return n == 1 && right == 1;
}

/* The controls of every hint judged right: how many, and how many of them fail with the other role's shape wanted and
 * with the shape looked for one pixel to the right. */
static int hint_n, hint_swap_seen, hint_moved_seen;

static bool hint_shape_ok(const struct ui_list *img, const struct lib_geom *g, int x, int y, enum prompt_shape shape)
{
	if (!shape_quad(img, g, x, y, shape))
		return false;
	hint_n++;
	hint_swap_seen += !shape_quad(img, g, x, y, shape == PROMPT_CROSS ? PROMPT_CIRCLE : PROMPT_CROSS);
	hint_moved_seen += !shape_quad(img, g, x + 1, y, shape);
	return true;
}

/* The scene's hint row (1080 lines, the grid's left at ox): exactly these n hints, laid out by hand from the right margin
 * (home.html .hints: right 96, gap 40; .hint: gap 14, the 48 px circle): each verb at its place, its shape in its circle;
 * no other shape on the row. */
static bool hints_ok(const struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox,
                     const struct want_hint *w, unsigned n)
{
	unsigned px, py, shapes = 0;
	lib_prompt_xy(g, &px, &py);
	for (unsigned i = 0; i < L->img.n; i++) {
		const struct ui_quad *q = &L->img.q[i];
		shapes += q->y == 964 && q->v == py && q->u >= px + PROMPT_NLAYERS * (prompt_px(g->lines) + 1) &&
		          q->u < px + prompt_row_w(g->lines);
	}
	bool ok = shapes == n;
	int x = 1920 - 96;
	for (unsigned i = n; i-- > 0;) {
		x -= ui_text_width(f, UI_LABEL, w[i].verb);
		ok &= has_text(&L->over, f, UI_LABEL, ox + x, hint_base(f), w[i].verb);
		x -= 14 + 48;
		ok &= hint_shape_ok(&L->img, g, ox + x, 964, w[i].shape);
		x -= 40;
	}
	return ok;
}

/* ---- 34c. a title that cannot start (launcher/home.h title_cannot_run; captures/pkg p20) ---- */

/* Title 0 a PS4 game with storage actions (size on a drive), 1 a game that runs, 2 a PS4 game on no listed storage. The page: the focus never on Play
 * and Play never answered, its pill off and its text dim, the two parts of the line at p20's places, Select; the same facts on Home and in the Library,
 * with no "Play" beside Cross. First what is wrong, "" none. */
static const char *cannot_wrong(const struct ui_font *f)
{
	static struct settings CS;
	static struct sys_facts CF;
	static struct title t[3];
	static struct ui_quad q[4][8192];
	static char line[200];
	const struct lib_geom g = lib_geom_for(1080);
	const struct ui_theme *const th = &ui_themes[UI_AURORA];
	memset(&CF, 0, sizeof CF);
	CF.disk_free = CF.disk_total = 300000000000ull;
	CF.ssd = true;
	CF.ssd_at.free = CF.ssd_at.total = 500000000000ull;
	CF.ngames = 1;
	CF.game[0].store = SET_SSD;
	CF.game[0].slot = -1;
	settings_build(&CF, &CS);
	memset(t, 0, sizeof t);
	for (unsigned i = 0; i < 3; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", i ? "Sample" : "Cinder");
		snprintf(t[i].facts, sizeof t[i].facts, "Ready");
		t[i].tile = -1;
		t[i].game = true;
		t[i].ps4 = i != 1;
	}
	t[0].size_state = SIZE_DONE;
	t[0].size = 21600000000ull;
	struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page_f = 1, .page_o = 1, .set = &CS, .lib = t };
	title_facts(&s, t, 0, line, sizeof line);
	if (strcmp(line, "PS4 game \xc2\xb7 21.6 GB on the internal SSD"))
		return line;
	title_facts(&s, t, 2, line, sizeof line);
	if (strcmp(line, "PS4 game"))
		return "the facts with nothing known";
	title_facts(&s, t, 1, line, sizeof line);
	if (strcmp(line, "Ready"))
		return "the facts of a game that runs";
	/* opened as a press opens it, then every way to Play */
	if (ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_MOVED || !s.page || page_focus(&s, 3) != PACT_OPT)
		return "the page opens on another action than Options";
	if (ui_nav(&s, 3, -1, 0, 0, false, false) != NAV_NONE || page_focus(&s, 3) != PACT_OPT)
		return "left of Options";
	struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { q[3], 0, 8192, false, 0, 0 } };
	scene(&L, f, &g, 1920, 1080, t, 3, &s, th);
	const struct page_pos p = page_pos(f, false, true);
	float dim[4], ink[4], glass[4], focus[4];
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->focus, focus);
	const int x2 = UI_EDGE + ui_text_width(f, UI_LABEL, "Ariel cannot run PS4 games yet.") + 24;
	if (!has_text(&L.over, f, UI_LABEL, UI_EDGE, p.facts_base, "Ariel cannot run PS4 games yet.") ||
	    !has_text(&L.over, f, UI_LABEL, x2, p.facts_base, "PS4 game \xc2\xb7 21.6 GB on the internal SSD") || has_text(&L.over, f, UI_LABEL, UI_EDGE, p.facts_base, "Ready"))
		return "the line over the actions";
	bool play_dim = false, play_pill = false, play_lit = false;
	for (unsigned i = 0; i < L.over.n; i++) {
		const struct ui_quad *const u = &L.over.q[i];
		if (u->solid || u->y < PAGE_ACTS_Y || u->y >= PAGE_ACTS_Y + PS_PLAY_D || u->x < UI_EDGE || u->x >= UI_EDGE + p.play_w)
			continue;
		play_dim |= !memcmp(u->rgba, dim, sizeof dim);
		play_lit |= !memcmp(u->rgba, ink, sizeof ink);
	}
	for (unsigned i = 0; i < L.img.n; i++) {
		const struct ui_quad *const u = &L.img.q[i];
		if (u->x == UI_EDGE && u->y == PAGE_ACTS_Y && u->h == PS_PLAY_D) {
			play_pill |= u->rgba[3] > .5f * glass[3] && u->rgba[3] < .6f * glass[3];
			play_lit |= !memcmp(u->rgba, focus, sizeof focus);
		}
	}
	if (!play_dim || play_lit || !play_pill)
		return "Play does not look off";
	if (ui_nav(&s, 3, 1, 0, 0, false, false) != NAV_MOVED || page_focus(&s, 3) != PACT_INFO)
		return "right of Options";
	s.page = false;
	s.lsel = 2;
	if (ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_MOVED || page_focus(&s, 3) != PACT_INFO || ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_MOVED || !s.info)
		return "with no Options, Information";
	s.page = s.info = false;
	s.lsel = 1;
	if (ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_MOVED || page_focus(&s, 3) != PACT_PLAY || ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_PLAY)
		return "a game that runs is not played";
	/* Home: no word beside Cross for the one, "Play" for the other; its facts */
	struct hint_pos hp[HINT_MAX];
	hint_row(f, home_hints, HOME_NHINTS, hp);
	s = (struct state){ .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .set = &CS, .lib = t };
	for (unsigned k = 0; k < 2; k++) {
		s.sel = k;
		L.under.n = L.img.n = L.over.n = L.back.n = 0;
		scene(&L, f, &g, 1920, 1080, t, 3, &s, th);
		if (has_text(&L.over, f, UI_LABEL, hp[0].verb_x, hint_base(f), "Play") != (k == 1))
			return k ? "Home: no Play for a game that runs" : "Home: Play for one that cannot";
		title_line(&s, t, k, line, sizeof line);
		if (strcmp(line, k ? "Ready" : "Ariel cannot run PS4 games yet."))
			return "the line under a name on Home and in the Library";
		if (!has_text(&L.over, f, UI_LABEL, UI_EDGE, home_text_pos(f).facts_base, line))
			return "Home does not draw that line";
	}
	return "";
}

/* ---- 34b. Options' frame-rate cap (launcher/home.h page_opts, popt_box_lay, page_menu_draw) ---- */

/* The Options button's rule: Play, Options, Information for a library game with a title id (storage actions or
 * not), Play and Information for a titles.conf entry. old: the control, the rule before the cap (Options only with a
 * storage action). */
static bool cap_button_ok(struct state *s, bool old)
{
	bool ok = true;
	for (unsigned ti = 0; ti < 3; ti++) {
		s->lsel = ti;
		unsigned a[PACT_N];
		struct set_opt o[SET_OPTS];
		const unsigned na = old ? 2u + (set_opts(s->set, (int)ti, o) > 0) : page_acts(s, 3, a);
		ok &= na == (ti < 2 ? 3u : 2u);
	}
	s->lsel = 0;
	return ok;
}

/* Confirm on the cap item: NAV_RATE_CAP with the next value (Off -> 30 -> 20 -> Off), the menu open on the item; the
 * owner stores it (here the state's array, as launcher.c rate_caps_fill). close: the control, a nav that closes the
 * menu after a pick. */
static enum ui_nav_res cap_nav(struct state *s, int dy, bool back, bool ok, bool close)
{
	const enum ui_nav_res r = ui_nav(s, 3, 0, dy, 0, back, ok);
	if (close && r == NAV_RATE_CAP)
		s->pmenu = false;       /* the defect: the menu closes after a pick */
	return r;
}
static bool cap_nav_ok(struct state *s, unsigned char *caps, bool close)
{
	int nb = 0;
	caps[0] = 0;
	s->lsel = 0;
	s->page = true;
	s->pact = PACT_OPT;
	s->pmenu = false;
	s->pmsel = 0;
	nb += cap_nav(s, 0, false, true, close) != NAV_MOVED || !s->pmenu || s->pmsel != 0;
	nb += cap_nav(s, 1, false, false, close) != NAV_MOVED || s->pmsel != 1;
	nb += cap_nav(s, 1, false, false, close) != NAV_MOVED || s->pmsel != 2;
	nb += cap_nav(s, 1, false, false, close) != NAV_NONE || s->pmsel != 2;
	for (unsigned v = 1; v <= 3; v++) {
		nb += cap_nav(s, 0, false, true, close) != NAV_RATE_CAP || s->rate_pick != v % RCAP_N || !s->pmenu ||
		      s->pmsel != 2 || s->pask != SET_ACT_NONE;
		caps[0] = (unsigned char)s->rate_pick;
		s->rate_gen++;
	}
	nb += cap_nav(s, 0, true, false, close) != NAV_MOVED || s->pmenu || !s->page;
	s->pmenu = false;
	return !nb && caps[0] == 0;
}

/* The menu's layout for the focused title (1080 lines): its items in order with the rule's room, the foot's lines
 * the note wrapped to the foot's width (their words the note's), the foot under the last item (no overlap) inside the
 * box, the box's foot at POPT_MENU_FOOT and its top under the page's logo top. noroom: the control, the box of the
 * storage actions' rule (popt_box: no room for the rule and the foot) with the foot where popt_box_lay puts it. */
static bool cap_layout_ok(const struct ui_font *f, const struct state *s, bool noroom, char *why, size_t n)
{
	struct set_opt o[PAGE_OPTS];
	const unsigned no = page_opts(s, 3, o);
	char foot[POPT_FOOT_LINES][200];
	const unsigned nf = popt_foot_wrap(f, 1080, foot);
	const struct page_pos p = page_pos(f, false, no > 0);
	const struct popt_box full = popt_box_lay(&p, o, no, nf);
	struct popt_box b = noroom ? popt_box(&p, no) : full;
	b.sep_k = full.sep_k;
	char joined[POPT_FOOT_LINES * 201] = "";
	int widest = 0;
	for (unsigned k = 0; k < nf; k++) {
		snprintf(joined + strlen(joined), sizeof joined - strlen(joined), "%s%s", k ? " " : "", foot[k]);
		const int w = ui_text_width(f, UI_LABEL, foot[k]);
		widest = w > widest ? w : widest;
	}
	const int foot_w = POPT_MENU_W - 2 * (PS_EDGE_W + POPT_MENU_PAD) - 2 * POPT_FOOT_PX;
	const int last_bot = popt_item_y(&b, no - 1) + b.it_h, text_top = full.foot_y + POPT_SEP_H + POPT_FOOT_PT;
	const int text_bot = text_top + (int)nf * (int)ui_styles[UI_LABEL].line;
	const int sep = o[no - 1].sep ? 2 * POPT_SEP_MY + POPT_SEP_H : 0;
	bool ok = no >= 1 && o[no - 1].k == SET_ACT_RATE_CAP && full.cap_k == (int)no - 1 && nf >= 1 && nf <= POPT_FOOT_LINES;
	ok &= !strcmp(joined, RCAP_NOTE) && widest <= foot_w;
	ok &= popt_item_y(&b, no - 1) == popt_item_y(&b, 0) + (int)(no - 1) * b.it_h + sep;
	ok &= last_bot + POPT_FOOT_MT <= full.foot_y && text_bot + POPT_FOOT_PB + PS_EDGE_W + POPT_MENU_PAD <= b.y + b.h;
	ok &= b.y + b.h == POPT_MENU_FOOT && b.y >= PAGE_LOGO_Y;
	snprintf(why, n, "%u items, %u foot lines (widest %d of %d), the box %d..%d, the last item's foot %d, the note "
	         "%d..%d", no, nf, widest, foot_w, b.y, b.y + b.h, last_bot, text_top, text_bot);
	return ok;
}

/* The scene of the page with Options open on item sel: the foot's note at its lines (has_text) only while the cap
 * item is focused, nothing else in the foot's band; the storage actions' rule (a solid 1 px quad on the text layer at
 * the rule's place, inset 20) only with storage actions. Returns the problems' count; *foot: the note's lines found. */
static int cap_scene(const struct ui_font *f, const struct title *t, struct state *s, unsigned ti, unsigned sel,
                     unsigned *foot_found, unsigned *band_quads, bool *rule)
{
	static struct ui_quad q[3][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
	const struct lib_geom g = lib_geom_for(1080);
	s->lsel = ti;
	s->page = true;
	s->pact = PACT_OPT;
	s->pmenu = true;
	s->pmsel = sel;
	scene(&L, f, &g, 1920, 1080, t, 3, s, &ui_themes[UI_AURORA]);
	struct set_opt o[PAGE_OPTS];
	const unsigned no = page_opts(s, 3, o);
	char foot[POPT_FOOT_LINES][200];
	const unsigned nf = popt_foot_wrap(f, 1080, foot);
	const struct page_pos pp = page_pos(f, false, no > 0);
	const struct popt_box b = popt_box_lay(&pp, o, no, nf);
	const int ix = b.x + PS_EDGE_W + POPT_MENU_PAD, iw = b.w - 2 * (PS_EDGE_W + POPT_MENU_PAD);
	const int top = b.foot_y + POPT_SEP_H + POPT_FOOT_PT;
	*foot_found = 0;
	for (unsigned k = 0; k < nf; k++)
		*foot_found += has_text(&L.over, f, UI_LABEL, ix + POPT_FOOT_PX,
		                        ui_baseline(f, UI_LABEL, top + (int)k * (int)ui_styles[UI_LABEL].line), foot[k]);
	*band_quads = 0;
	int bad = 0;
	for (unsigned i = 0; i < L.over.n; i++) {
		const struct ui_quad *u = &L.over.q[i];
		if (u->x >= b.x && u->x < b.x + b.w && u->y >= b.foot_y && u->y < b.y + b.h) {
			(*band_quads)++;
			bad += u->x + u->w > ix + iw || u->y + u->h > b.y + b.h - PS_EDGE_W;  /* inside the menu's box */
		}
	}
	*rule = false;
	if (b.sep_k >= 0) {
		const int ry = popt_item_y(&b, (unsigned)b.sep_k) - POPT_SEP_MY - POPT_SEP_H;
		for (unsigned i = 0; i < L.over.n; i++)
			*rule |= L.over.q[i].solid && L.over.q[i].h == 1 && L.over.q[i].y == ry && L.over.q[i].x == ix + POPT_SEP_MX &&
			         L.over.q[i].w == iw - 2 * POPT_SEP_MX;
	}
	for (unsigned i = 0; !*rule && i < L.over.n; i++)       /* no storage action: no rule anywhere above the cap */
		*rule |= L.over.q[i].solid && L.over.q[i].h == 1 && L.over.q[i].x == ix + POPT_SEP_MX &&
		         L.over.q[i].y < (b.cap_k >= 0 ? popt_item_y(&b, (unsigned)b.cap_k) : 0) && L.over.q[i].y > b.y;
	bad += L.over.overflow || L.under.overflow || L.img.overflow;
	s->pmenu = false;
	return bad;
}

/* The cap's values in the menu at the mode's refresh hz: title 1's item (its cap 1). */
static bool cap_value_is(struct state *s, double hz, const char *want)
{
	struct set_opt o[PAGE_OPTS];
	s->rate_hz = hz;
	s->lsel = 1;
	const unsigned no = page_opts(s, 3, o);
	s->lsel = 0;
	s->rate_hz = 60.0;
	return no == 1 && !strcmp(o[0].value, want);
}

/* Section 13's driver: one state of the navigation on the backdrop's cache, as the launcher and its worker do with no
 * time between them: the plan (ui_neighbours; folders named "t<title>"), the focused title's take, then the worker's
 * reads until the plan is in the cache, then the take if it missed. The folders read and those evicted go
 * space-separated into reads / evicted. Controls: hide_plan, a victim that ignores the plan (plain LRU); reverse, the
 * plan with the focused title last. True when the focused title was in the cache before any read. */
static bool cache_step(struct back_cache *c, const struct state *s, unsigned nt, bool hide_plan, bool reverse,
                       char *reads, char *evicted, size_t sz)
{
	unsigned nb[BACK_SLOTS_MAX];
	char names[BACK_SLOTS_MAX][16], focus[16];
	const char *nd[BACK_SLOTS_MAX];
	const unsigned n = ui_neighbours(s, nt, nb, BACK_SLOTS_MAX);
	for (unsigned i = 0; i < n; i++) {
		snprintf(names[i], sizeof names[i], "t%u", nb[reverse ? n - 1 - i : i]);
		nd[i] = names[i];
	}
	back_cache_plan(c, nd, n);
	reads[0] = evicted[0] = 0;
	snprintf(focus, sizeof focus, "t%u", ui_focused(s));
	int f = back_cache_find(c, focus);
	const bool hit = f >= 0;
	if (hit) {
		c->held = f;
		c->e[f].use = ++c->tick;
	}
	const char *nx;
	for (unsigned k = 0; k < 8 && (nx = back_cache_next(c)); k++) {
		char d[BACK_DIR];
		snprintf(d, sizeof d, "%s", nx);
		snprintf(reads + strlen(reads), sz - strlen(reads), "%s%s", reads[0] ? " " : "", d);
		const unsigned pn = c->plan_n;
		if (hide_plan)
			c->plan_n = 0;
		const int v = back_cache_victim(c);
		if (v >= 0 && c->e[v].used)
			snprintf(evicted + strlen(evicted), sz - strlen(evicted), "%s%s", evicted[0] ? " " : "", c->e[v].dir);
		uint8_t *old;
		back_cache_put(c, d, malloc(1), "", &old);
		c->plan_n = pn;
		free(old);
	}
	if (!hit && (f = back_cache_find(c, focus)) >= 0) {
		c->held = f;
		c->e[f].use = ++c->tick;
	}
	return hit;
}

/* ---- 31. why a title ended ---- */

#define TE_STATES 3
#define TE_GEOM   0.01  /* Edge's boxes in 1/64 px, printed to 2 decimals: the boxes here are whole */
struct te_box { double x, y, w, h; char text[256]; };
struct te_state {
	char name[16];
	struct home_notice n; unsigned sel, det;
	struct te_box from, text[8], code, row[2], label[2], log[16], verb[2], prompt[2];
	unsigned ntext, nsum, nlog, nrow, nhint; bool focused[2]; char act[2][8]; double unkerned[2];
};

static int te_box_of(const char *s, struct te_box *b)
{
	quoted(s, b->text, sizeof b->text);
	return sscanf(s, "%lf %lf %lf %lf", &b->x, &b->y, &b->w, &b->h) == 4 ? 0 : -1;
}

/* te-1920.txt (measure.ps1 -Script te.mjs): the states, their inputs and boxes. Returns the states read. */
static int te_parse(char *txt, struct te_state *ts)
{
	int k = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "state ", 6) && k + 1 < TE_STATES) {
			memset(&ts[++k], 0, sizeof ts[k]);
			snprintf(ts[k].name, sizeof ts[k].name, "%s", line + 6);
			continue;
		}
		if (k < 0)
			continue;
		struct te_state *t = &ts[k];
		char q[1024], a[16];
		if (!strncmp(line, "input ", 6)) {
			quoted(line, q, sizeof q);
			if (!strncmp(line + 6, "title ", 6))
				snprintf(t->n.title, sizeof t->n.title, "%.*s", (int)sizeof t->n.title - 1, q);
			else if (!strncmp(line + 6, "summary ", 8))
				snprintf(t->n.summary, sizeof t->n.summary, "%.*s", (int)sizeof t->n.summary - 1, q);
			else if (!strncmp(line + 6, "subject ", 8))
				snprintf(t->n.subject, sizeof t->n.subject, "%.*s", (int)sizeof t->n.subject - 1, q);
			else if (!strncmp(line + 6, "detail ", 7))
				snprintf(t->n.detail, sizeof t->n.detail, "%.*s", (int)sizeof t->n.detail - 1, q);
			else if (!strncmp(line + 6, "code ", 5))
				snprintf(t->n.code, sizeof t->n.code, "%.*s", (int)sizeof t->n.code - 1, q);
			else
				sscanf(line + 6, "sel %u det %u", &t->sel, &t->det);
		} else if (!strncmp(line, "from ", 5)) {
			te_box_of(line + 5, &t->from);
		} else if (!strncmp(line, "text sum ", 9) && t->ntext < 8) {
			te_box_of(line + 9, &t->text[t->ntext++]);
			t->nsum = t->ntext;
		} else if (!strncmp(line, "text sub ", 9) && t->ntext < 8) {
			te_box_of(line + 9, &t->text[t->ntext++]);
		} else if (!strncmp(line, "code ", 5)) {
			te_box_of(line + 5, &t->code);
		} else if (!strncmp(line, "row ", 4) && t->nrow < 2) {
			unsigned i;
			char *lb = strstr(line, " label ");
			struct te_box *b = &t->row[t->nrow];
			if (sscanf(line + 4, "%u %15s %lf %lf %lf %lf", &i, a, &b->x, &b->y, &b->w, &b->h) == 6 && i == t->nrow && lb) {
				t->focused[i] = !strcmp(a, "focused");
				te_box_of(lb + 7, &t->label[i]);
				t->nrow++;
			}
		} else if (!strncmp(line, "log ", 4) && t->nlog < 16) {
			te_box_of(line + 4, &t->log[t->nlog++]);
		} else if (!strncmp(line, "hint ", 5) && t->nhint < 2) {
			char *p = strstr(line, " prompt "), *v = strstr(line, " verb "), *u = strstr(line, " unkerned ");
			if (p && v && u && sscanf(line + 5, "%7s", t->act[t->nhint]) == 1) {
				te_box_of(p + 8, &t->prompt[t->nhint]);
				te_box_of(v + 6, &t->verb[t->nhint]);
				t->unkerned[t->nhint] = atof(u + 10);
				t->nhint++;
			}
		}
	}
	return k + 1;
}

/* One state judged: dy moves every Edge box (0; the control, 8). The layout (note_layout) against Edge: each text's
 * string and its line box (the Range's top: line top + floor_half(line - (ascent + descent))), each row's box exactly,
 * the focus, the hints' verbs and prompts (a verb's width within its glyphs' ADV_TOL and Edge's kerning); then the
 * scene (scene_ui with the notice) draws every one of those texts where the layout puts it, and none of Home's.
 * Returns the checks failed; *judged counts the checks. */
static int te_judge(const struct ui_font *f, const struct lib_geom *g, const struct te_state *t, double dy, bool quiet,
                    int *judged)
{
	int bad = 0, nj = 0;
#define J(c, ...) do { nj++; if (!(c)) { bad++; if (!quiet) { printf("FAIL: notice [%s] ", t->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
#define NEAR(a, b) (fabs((a) - (b)) <= TE_GEOM)
#define TOPX(st, b, line_top, X) (NEAR((b).x, (X)) && NEAR((b).y + dy, (line_top) + \
	ui_floor_half((int)ui_styles[st].line - (f->size[st]->ascent - f->size[st]->descent))))
	struct note_lay p;
	note_layout(f, 1080, &t->n, t->det, NULL, &p);
	const int tx = NOTE_COL_X + NOTE_PAD_X, body = (int)ui_styles[UI_BODY].line, label = (int)ui_styles[UI_LABEL].line;
	const int row_h = 2 * SET_ROW_PAD_Y + body;
	/* Edge's two rows are the launcher's 0 and 2; what is under Edge's Details sits one row step lower here */
	const int step = row_h + SET_GAP;
	static const unsigned er[2] = { 0, 2 };
	const unsigned fs = t->sel ? 2 : 0;     /* Edge's focus on Details: the launcher's row 2 */
	J(!strcmp(p.from, t->from.text) && TOPX(UI_LABEL, t->from, NOTE_FROM_Y, NOTE_FROM_X), "the top line \"%s\", Edge's "
	  "\"%s\" at (%.2f, %.2f)", p.from, t->from.text, t->from.x, t->from.y);
	J(p.ntext == t->ntext && p.nsum == t->nsum, "%u text lines (%u of the summary), Edge's %u (%u)", p.ntext, p.nsum,
	  t->ntext, t->nsum);
	for (unsigned i = 0; i < p.ntext && i < t->ntext; i++)
		J(!strcmp(p.text[i], t->text[i].text) && TOPX(UI_BODY, t->text[i], p.text_y + (int)i * body, tx),
		  "text line %u \"%s\", Edge's \"%s\" at (%.2f, %.2f)", i, p.text[i], t->text[i].text, t->text[i].x, t->text[i].y);
	J(!strcmp(p.code, t->code.text) && TOPX(UI_LABEL, t->code, p.code_y, tx), "the code \"%s\" at %d, Edge's \"%s\" at "
	  "%.2f", p.code, p.code_y, t->code.text, t->code.y);
	const char *rows[NOTE_ROWS] = { NOTE_CLOSE, NOTE_SAVE, t->det ? NOTE_HIDE : NOTE_DETAILS };
	J(t->nrow == 2, "two rows measured");
	for (unsigned i = 0; i < t->nrow && i < 2; i++) {
		const struct te_box *b = &t->row[i];
		const unsigned k = er[i];
		const int edy = k == 2 ? step : 0;
		J(NEAR(b->x, NOTE_COL_X) && NEAR(b->y + dy + edy, p.row_y[k]) && NEAR(b->w, NOTE_ROW_W) && NEAR(b->h, row_h),
		  "row %u at (%d, %d) %d x %d, Edge's (%.2f, %.2f) %.2f x %.2f", k, NOTE_COL_X, p.row_y[k], NOTE_ROW_W, row_h,
		  b->x, b->y + edy, b->w, b->h);
		J(!strcmp(rows[k], t->label[i].text) &&
		  TOPX(UI_BODY, t->label[i], p.row_y[k] - edy + SET_ROW_PAD_Y, NOTE_COL_X + SET_ROW_PAD_X), "row %u's label \"%s\"",
		  k, rows[k]);
		J(t->focused[i] == (k == fs), "row %u's focus", k);
	}
	J(p.row_y[1] == p.row_y[0] + step && p.row_y[2] == p.row_y[1] + step, "Save report one row step under Close, "
	  "Details one under it (rows at %d, %d, %d)", p.row_y[0], p.row_y[1], p.row_y[2]);
	/* the log: Edge's lines, as many as fit above the hint row's top now that it sits one row step lower */
	const int fit = (UI_HINT_Y - p.log_y) / label;
	const unsigned want = fit <= 0 ? 0 : (unsigned)fit < t->nlog ? (unsigned)fit : t->nlog;
	J(p.nlog == want, "%u log lines, Edge's %u, %d fit above the hints", p.nlog, t->nlog, fit);
	J(p.log_y + (int)p.nlog * label <= UI_HINT_Y, "the log ends at %d, the hint row's top %d", p.log_y + (int)p.nlog * label,
	  UI_HINT_Y);
	for (unsigned i = 0; i < p.nlog && i < t->nlog; i++)
		J(!strcmp(p.log[i], t->log[i].text) && TOPX(UI_LABEL, t->log[i], p.log_y - step + (int)i * label, tx),
		  "log line %u \"%s\", Edge's \"%s\" at %.2f", i, p.log[i], t->log[i].text, t->log[i].y);
	/* the hints: Back "Close", then the confirm action with the focused row's name */
	const struct hint hs[2] = { { PROMPT_BACK, NOTE_CLOSE }, { PROMPT_OK, rows[fs] } };
	struct hint_pos hp[2];
	hint_row(f, hs, 2, hp);
	J(t->nhint == 2, "two hints measured");
	double tol = 0;
	for (unsigned i = 2; i-- > 0 && t->nhint == 2;) {
		tol += (double)strlen(hs[i].verb) * ADV_TOL + fabs(t->verb[i].w - t->unkerned[i]);
		J(!strcmp(t->verb[i].text, hs[i].verb) && !strcmp(t->act[i], i ? "ok" : "back"), "hint %u \"%s\", Edge's %s "
		  "\"%s\"", i, hs[i].verb, t->act[i], t->verb[i].text);
		J(fabs(t->prompt[i].x - hp[i].box_x) <= tol && NEAR(t->prompt[i].y + dy, UI_HINT_Y), "hint %u's prompt at x %d, "
		  "Edge's %.2f (tolerance %.3f)", i, hp[i].box_x, t->prompt[i].x, tol);
	}
	/* the scene: the notice's texts where the layout puts them, Home's row label not drawn */
	static struct ui_quad q[4][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 },
	                    { q[3], 0, 4096, false, 0, 0 } };
	struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .open = -1 };
	st.note = &t->n;
	st.note_focus = (int)fs;
	st.note_details = t->det;
	snprintf(st.clock, sizeof st.clock, "21:40");
	scene_ui(&L, f, g, 1920, 1080, NULL, 0, &st, &ui_themes[UI_AURORA]);
	J(!L.over.overflow && !L.under.overflow && !L.img.overflow, "the lists overflowed");
	J(has_text(&L.over, f, UI_LABEL, NOTE_FROM_X, ui_baseline(f, UI_LABEL, NOTE_FROM_Y), p.from), "the scene's top line");
	const struct want_hint wants[2] = { { NOTE_CLOSE, PROMPT_CIRCLE }, { rows[fs], PROMPT_CROSS } };
	J(hints_ok(&L, f, g, 0, wants, 2), "the scene's hints: \"%s\" with the circle, \"%s\" with the cross", NOTE_CLOSE, rows[fs]);
	for (unsigned i = 0; i < p.ntext; i++)
		J(has_text(&L.over, f, UI_BODY, tx, ui_baseline(f, UI_BODY, p.text_y + (int)i * body), p.text[i]),
		  "the scene's text line %u", i);
	J(has_text(&L.over, f, UI_LABEL, tx, ui_baseline(f, UI_LABEL, p.code_y), p.code), "the scene's code");
	for (unsigned i = 0; i < NOTE_ROWS; i++)
		J(has_text(&L.over, f, UI_BODY, NOTE_COL_X + SET_ROW_PAD_X, ui_baseline(f, UI_BODY, p.row_y[i] + SET_ROW_PAD_Y),
		           rows[i]), "the scene's row %u label", i);
	for (unsigned i = 0; i < p.nlog; i++)
		J(has_text(&L.over, f, UI_LABEL, tx, ui_baseline(f, UI_LABEL, p.log_y + (int)i * label), p.log[i]),
		  "the scene's log line %u", i);
	J(!has_text(&L.over, f, UI_BODY, UI_EDGE, ui_baseline(f, UI_BODY, UI_HOME_LABEL_Y), HOME_ROW_LABEL) && L.under.n && L.under.q[0].w == 1920 && L.under.q[0].h == 1080,
	  "the veil first over the whole screen, Home's row label not drawn");
#undef TOPX
#undef NEAR
#undef J
	if (judged)
		*judged += nj;
	return bad;
}

/* The Save's status line (step 4b; no Edge measure): with a status, the layout puts it NOTE_COL_GAP under the
 * last row and the log NOTE_COL_GAP under it; the scene draws it there (Label) and the log's first line under it.
 * drawn: the status handed to the scene (false: the control notice-no-status, the scene without it). Returns the
 * checks failed. */
static int te_status(const struct ui_font *f, const struct lib_geom *g, const struct te_state *t, bool drawn, bool quiet,
                     int *judged)
{
	int bad = 0, nj = 0;
#define J(c, ...) do { nj++; if (!(c)) { bad++; if (!quiet) { printf("FAIL: notice status [%s] ", t->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
	const char *status = NOTE_SAVED REPORT_GAMES "\\" REPORT_DIR "\\AR-201_PPSA01234_20261219-101112.zip";
	struct note_lay p;
	note_layout(f, 1080, &t->n, true, status, &p);
	const int body = (int)ui_styles[UI_BODY].line, label = (int)ui_styles[UI_LABEL].line, row_h = 2 * SET_ROW_PAD_Y + body;
	const int tx = NOTE_COL_X + NOTE_PAD_X;
	J(!strcmp(p.status, status), "the status line \"%s\" kept whole", p.status);
	J(p.status_y == p.row_y[NOTE_ROWS - 1] + row_h + NOTE_COL_GAP && p.log_y == p.status_y + label + NOTE_COL_GAP,
	  "the status at %d under the rows, the log at %d under it", p.status_y, p.log_y);
	J(p.log_y + (int)p.nlog * label <= UI_HINT_Y, "with the status line the log ends at %d, the hint row's top %d",
	  p.log_y + (int)p.nlog * label, UI_HINT_Y);
	static struct ui_quad q[4][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 },
	                    { q[3], 0, 4096, false, 0, 0 } };
	struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .open = -1 };
	st.note = &t->n;
	st.note_focus = 1;
	st.note_details = true;
	st.note_status = drawn ? status : NULL;
	snprintf(st.clock, sizeof st.clock, "21:40");
	scene_ui(&L, f, g, 1920, 1080, NULL, 0, &st, &ui_themes[UI_AURORA]);
	J(has_text(&L.over, f, UI_LABEL, tx, ui_baseline(f, UI_LABEL, p.status_y), p.status), "the scene's status line");
	J(!p.nlog || has_text(&L.over, f, UI_LABEL, tx, ui_baseline(f, UI_LABEL, p.log_y), p.log[0]),
	  "the scene's first log line under the status");
	J(has_text(&L.over, f, UI_BODY, NOTE_COL_X + SET_ROW_PAD_X, ui_baseline(f, UI_BODY, p.row_y[1] + SET_ROW_PAD_Y),
	           NOTE_SAVE), "the scene's Save report row");
#undef J
	if (judged)
		*judged += nj;
	return bad;
}

/* s drawn in style at pen (x, base): true with *col its first quad's colour. */
static bool te_text_col(const struct ui_list *l, const struct ui_font *f, unsigned style, int x, int base, const char *s,
                        float col[4])
{
	struct ui_quad q[256];
	struct ui_list want = { q, 0, 256, false, 0, 0 };
	ui_text(&want, f, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == q[k].x && l->q[i + k].y == q[k].y && l->q[i + k].w == q[k].w &&
		       l->q[i + k].h == q[k].h && l->q[i + k].u == q[k].u && l->q[i + k].v == q[k].v)
			k++;
		if (k == want.n) {
			memcpy(col, l->q[i].rgba, 4 * sizeof(float));
			return true;
		}
	}
	return false;
}

/* The phase of the Save (home.h note_at_of) against main's sentence (launcher/report_run.h report_status_text) for
 * every run state: at (idle, saving, saved to ARIEL-GAMES or a USB drive, failed with and without a reason, no drive, a
 * drive being written by ariel_copy),
 * the run's gen and busy_gen this notice's (5) or another's (4, 0), and ctl 0 or REPORT_CTL_STALE_GEN. NONE exactly
 * when there is no sentence; each phase with its sentence (SAVING NOTE_SAVING, SAVED a NOTE_SAVED line, FAILED a
 * NOTE_SAVE_FAIL line, NO_DRIVE NOTE_NO_DRIVE, BUSY NOTE_SAVE_BUSY or NOTE_COPY_BUSY). Returns the states that disagree; *judged
 * counts them. */
static int te_phase_agree(bool quiet, int *judged)
{
	int bad = 0, nj = 0;
	static const unsigned gens[3] = { 5, 4, 0 }, ctls[2] = { 0, REPORT_CTL_STALE_GEN };
	for (unsigned v = 0; v < 8; v++)
		for (unsigned gi = 0; gi < 3; gi++)
			for (unsigned bi = 0; bi < 3; bi++)
				for (unsigned ci = 0; ci < 2; ci++) {
					struct report_run r;
					report_init(&r);
					static const enum report_at ats[8] = { REPORT_IDLE, REPORT_RUNNING, REPORT_SAVED, REPORT_SAVED,
					                                       REPORT_FAILED, REPORT_FAILED, REPORT_NO_DRIVE, REPORT_COPY_BUSY };
					r.at = ats[v];
					r.gen = gens[gi];
					r.busy_gen = gens[bi];
					r.tgt.games = v == 2;
					r.tgt.drive = v == 3 ? 1 : -1;
					snprintf(r.file, sizeof r.file, "AR-201_PPSA01234_20261219-101112.zip");
					if (v == 4)
						snprintf(r.reason, sizeof r.reason, "the drive is full");
					char line[320];
					const bool on = report_status_text(&r, 5, line, sizeof line, ctls[ci]);
					const enum note_at a = note_at_of(&r, 5, ctls[ci]);
					const bool ok = !on ? a == NOTE_AT_NONE :
					                a == NOTE_AT_SAVING ? !strcmp(line, NOTE_SAVING) :
					                a == NOTE_AT_SAVED ? !strncmp(line, NOTE_SAVED, strlen(NOTE_SAVED)) :
					                a == NOTE_AT_FAILED ? !strncmp(line, NOTE_SAVE_FAIL, strlen(NOTE_SAVE_FAIL)) :
					                a == NOTE_AT_NO_DRIVE ? !strcmp(line, NOTE_NO_DRIVE) :
					                a == NOTE_AT_BUSY ? !strcmp(line, r.at == REPORT_COPY_BUSY ? NOTE_COPY_BUSY : NOTE_SAVE_BUSY) : false;
					nj++;
					if (!ok) {
						bad++;
						if (!quiet)
							printf("FAIL: notice phase: at %s gen %u busy_gen %u ctl %u: phase %d, sentence \"%s\"\n",
							       report_at_word[r.at], r.gen, r.busy_gen, ctls[ci], (int)a, on ? line : "(none)");
					}
				}
	if (judged)
		*judged += nj;
	return bad;
}

/* The Save's look per phase (the author's design, 2026-12-19; no Edge measure): Save report focused, the run of each
 * phase made as the launcher would leave it, the line and the phase from it. The row's label ("Report saved" once
 * saved, else "Save report"); the hints (Back alone on the saved row, both otherwise, and both on Close with the report
 * saved); the status line at x NOTE_COL_X + NOTE_PAD_X whatever the phase, in ink for the result (saved, failed), dim
 * otherwise; the USB sign's dot (its atlas shape, the focus colour at note_dot_a) only while saving, centred in the
 * column's padding and on the line's Label box, never otherwise. ctl: note_ctl for the scene (a control). Returns the
 * checks failed. */
static int te_look(const struct ui_font *f, const struct lib_geom *g, const struct home_notice *n, unsigned ctl,
                   bool quiet, int *judged)
{
	int bad = 0, nj = 0;
	const char *pname[] = { "none", "saving", "saved", "failed", "no drive", "busy", "saved, Close focused" };
#define J(c, ...) do { nj++; if (!(c)) { bad++; if (!quiet) { printf("FAIL: notice look [%s] ", pname[k]); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	float ink[4], dim[4], focus[4];
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	const unsigned dot_a = 1331;    /* a pulse's mid value (not 2048: the alpha must follow it) */
	unsigned ux, uy;
	lib_usb_xy(g, &ux, &uy);
	const unsigned du = ux + usb_x(USB_K_DOT, 1080), dc = usb_px(USB_K_DOT, 1080);
	unsigned px, py;
	lib_prompt_xy(g, &px, &py);
	const int pp = (int)prompt_px(g->lines);
	for (unsigned k = 0; k < 7; k++) {
		struct report_run r;
		report_init(&r);
		r.gen = 5;
		static const enum report_at ats[7] = { REPORT_IDLE, REPORT_RUNNING, REPORT_SAVED, REPORT_FAILED,
		                                       REPORT_NO_DRIVE, REPORT_RUNNING, REPORT_SAVED };
		r.at = ats[k];
		if (k == 5) {           /* an older notice's save going */
			r.gen = 4;
			r.busy_gen = 5;
		}
		r.tgt.games = true;
		snprintf(r.file, sizeof r.file, "AR-201_PPSA01234_20261219-101112.zip");
		snprintf(r.reason, sizeof r.reason, "the drive is full");
		char line[320];
		const bool on = report_status_text(&r, 5, line, sizeof line, 0);
		const enum note_at at = note_at_of(&r, 5, 0);
		const bool saved = at == NOTE_AT_SAVED, focus_save = k != 6;
		static struct ui_quad q[4][4096];
		struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 },
		                    { q[2], 0, 4096, false, 0, 0 }, { q[3], 0, 4096, false, 0, 0 } };
		struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .open = -1 };
		st.note = n;
		st.note_focus = focus_save ? 1 : 0;
		st.note_status = on ? line : NULL;
		st.note_at = at;
		st.note_dot_a = dot_a;
		snprintf(st.clock, sizeof st.clock, "21:40");
		note_ctl = ctl;
		scene_ui(&L, f, g, 1920, 1080, NULL, 0, &st, th);
		note_ctl = 0;
		struct note_lay p;
		note_layout(f, 1080, n, false, st.note_status, &p);
		const char *want = saved ? NOTE_SAVED_ROW : NOTE_SAVE, *other = saved ? NOTE_SAVE : NOTE_SAVED_ROW;
		const int rx = NOTE_COL_X + SET_ROW_PAD_X, rb = ui_baseline(f, UI_BODY, p.row_y[1] + SET_ROW_PAD_Y);
		J(has_text(&L.over, f, UI_BODY, rx, rb, want) && !has_text(&L.over, f, UI_BODY, rx, rb, other),
		  "the third row \"%s\"", want);
		/* the hints: the prompts' discs on the hint row, and the confirm verb with the focused row's name */
		unsigned nh = 0;
		for (unsigned i = 0; i < L.img.n; i++)
			nh += L.img.q[i].y == UI_HINT_Y && L.img.q[i].w == pp && L.img.q[i].u == px && L.img.q[i].v == py;
		const unsigned wh = saved && focus_save ? 1 : 2;
		struct hint hs[2] = { { PROMPT_BACK, NOTE_CLOSE }, { PROMPT_OK, focus_save ? want : NOTE_CLOSE } };
		struct hint_pos hp[2];
		hint_row(f, hs, wh, hp);
		J(nh == wh && has_text(&L.over, f, UI_LABEL, hp[wh - 1].verb_x, hint_base(f), hs[wh - 1].verb),
		  "%u hint(s), the last \"%s\" (%u drawn)", wh, hs[wh - 1].verb, nh);
		const struct want_hint wants[2] = { { NOTE_CLOSE, PROMPT_CIRCLE }, { focus_save ? want : NOTE_CLOSE, PROMPT_CROSS } };
		J(hints_ok(&L, f, g, 0, wants, wh), "the hints' shapes: the circle beside Close, the cross beside the confirm verb");
		/* the status line: main's sentence at the text's x, its colour */
		float col[4] = { 0, 0, 0, 0 };
		const bool drawn = on && te_text_col(&L.over, f, UI_LABEL, NOTE_COL_X + NOTE_PAD_X,
		                                    ui_baseline(f, UI_LABEL, p.status_y), p.status, col);
		const float *wc = saved || at == NOTE_AT_FAILED ? ink : dim;
		J(on == (at != NOTE_AT_NONE) && (!on || (drawn && !memcmp(col, wc, sizeof col))),
		  "the status line \"%s\" at x %d in %s", on ? line : "(none)", NOTE_COL_X + NOTE_PAD_X,
		  wc == ink ? "ink" : "dim");
		/* the dot: only while saving, at (106, the Label box's middle less 4), 8 px, the focus colour at dot_a */
		unsigned nd = 0;
		bool place = true;
		for (unsigned i = 0; i < L.img.n; i++) {
			const struct ui_quad *d = &L.img.q[i];
			if (d->u != du || d->v != uy)
				continue;
			nd++;
			const float a = focus[3] * (float)dot_a / 2048.0f;
			place &= d->x == NOTE_COL_X + (NOTE_PAD_X - (int)dc) / 2 && d->w == (int)dc && d->h == (int)dc &&
			         d->y * 2 + (int)dc == 2 * p.status_y + (int)ui_styles[UI_LABEL].line && d->rgba[0] == focus[0] &&
			         d->rgba[1] == focus[1] && d->rgba[2] == focus[2] && d->rgba[3] == a;
		}
		J(at == NOTE_AT_SAVING ? nd == 1 && place : nd == 0, "the dot %s (%u drawn%s)",
		  at == NOTE_AT_SAVING ? "once, in the padding, centred on the line, at its pulse" : "not drawn", nd,
		  place ? "" : ", misplaced or wrong colour");
		J(!L.over.overflow && !L.under.overflow && !L.img.overflow, "the lists overflowed");
	}
#undef J
	if (judged)
		*judged += nj;
	return bad;
}

/* store-1920.txt (measure.ps1 -Script store.mjs): Settings > Storage's panel in four states. */
#define ST_STATES 4
struct st_text { double x, y, w, h, unk; char text[64]; };
struct st_state {
	char name[16], note[320], fs[16];
	double total, used, other, free;
	unsigned titles, ro, nnote, css[2];
	double vis_y, bar[4], part[2][4];
	struct st_text note_l[8], word[2], label[SET_FACTS], value[SET_FACTS];
	double dot[2][4];
	unsigned nkey, nfact;
};
/* "L T W H "text" [unkerned U]" at s: the box, the text, the unkerned width (else the box's) */
static void st_text_of(const char *s, struct st_text *t)
{
	int n = 0;
	memset(t, 0, sizeof *t);
	if (sscanf(s, "%lf %lf %lf %lf %n", &t->x, &t->y, &t->w, &t->h, &n) != 4 || s[n] != '"')
		return;
	const char *a = s + n + 1, *b = strchr(a, '"');
	if (!b)
		return;
	snprintf(t->text, sizeof t->text, "%.*s", (int)(b - a), a);
	t->unk = t->w;
	sscanf(b + 1, " unkerned %lf", &t->unk);
}
static int st_parse(char *txt, struct st_state *ts)
{
	int k = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "state ", 6) && k + 1 < ST_STATES) {
			memset(&ts[++k], 0, sizeof ts[k]);
			snprintf(ts[k].name, sizeof ts[k].name, "%.15s", line + 6);
			continue;
		}
		if (k < 0)
			continue;
		struct st_state *t = &ts[k];
		if (!strncmp(line, "input total ", 12)) {
			char *q = strchr(line, '"');
			sscanf(line, "input total %lf titles %u used %lf other %lf free %lf", &t->total, &t->titles, &t->used,
			       &t->other, &t->free);
			if (q) {
				sscanf(q + 1, "%15[^\"]", t->fs);
				char *r = strstr(q, " ro ");
				if (r)
					t->ro = (unsigned)atoi(r + 4);
			}
		} else if (!strncmp(line, "input note ", 11))
			quoted(line, t->note, sizeof t->note);
		else if (!strncmp(line, "note ", 5) && t->nnote < 8)
			st_text_of(line + 5, &t->note_l[t->nnote++]);
		else if (!strncmp(line, "vis ", 4))
			sscanf(line + 4, "%*f %lf", &t->vis_y);
		else if (!strncmp(line, "bar ", 4))
			sscanf(line + 4, "%lf %lf %lf %lf", &t->bar[0], &t->bar[1], &t->bar[2], &t->bar[3]);
		else if (!strncmp(line, "part ", 5)) {
			const unsigned i = !strncmp(line + 5, "ti ", 3) ? 0 : 1;
			double pc = 0;
			char *c = strstr(line, " css ");
			sscanf(line + 8, "%lf %lf %lf %lf", &t->part[i][0], &t->part[i][1], &t->part[i][2], &t->part[i][3]);
			if (c)
				sscanf(c + 5, "%lf", &pc);
			t->css[i] = (unsigned)llround(pc * 100);
		} else if (!strncmp(line, "key dot ", 8) && t->nkey < 2) {
			double *d = t->dot[t->nkey];
			char *x = strstr(line, " text ");
			sscanf(line + 8, "%lf %lf %lf %lf", &d[0], &d[1], &d[2], &d[3]);
			if (x)
				st_text_of(x + 6, &t->word[t->nkey]);
			t->nkey++;
		} else if (!strncmp(line, "fact ", 5) && t->nfact < SET_FACTS) {
			char *a = strstr(line, " label "), *v = strstr(line, "\" value ");
			if (a && v) {
				st_text_of(a + 7, &t->label[t->nfact]);
				st_text_of(v + 8, &t->value[t->nfact]);
				t->nfact++;
			}
		}
	}
	return k + 1;
}

/* One state against Edge's boxes: the facts from the inputs (bytes: GB x 10^9), the bar's CSS widths, the note's
 * lines, the layout. dy: added to every Edge box (the control); swap: the titles' bytes given as the other files'
 * (the control). Returns the checks that failed. A text's line box is its Range's top + 1 (Label: a 38 px Range in
 * a 36 px line, as section 31's); a value's right edge is its Range's left + its unkerned width (the atlas does not
 * kern), within 1 px; the key's second item follows the atlas's width of "Titles" (within 1 px of Edge's). */
static int st_judge(const struct ui_font *f, const struct st_state *t, double dy, bool swap, int *judged, bool say)
{
	int bad = 0, n = 0;
#define SJ(cond, ...) do { n++; if (!(cond)) { bad++; if (say) { printf("FAIL: storage %s: ", t->name); printf(__VA_ARGS__); printf("\n"); } } } while (0)
	const double G = 1e9;
	struct set_tsum ts = { .n = t->titles, .counting = 0,
	                       .bytes = (unsigned long long)llround((swap ? t->other : t->used) * G) };
	struct set_store so;
	set_store_make(&ts, (unsigned long long)llround(t->total * G), (unsigned long long)llround(t->free * G), t->fs,
	               t->ro != 0, &so);
	SJ(so.bar_ti == t->css[0] && so.bar_ot == t->css[1], "the bar's widths %u %u, Edge's CSS %u %u", so.bar_ti,
	   so.bar_ot, t->css[0], t->css[1]);
	for (unsigned i = 0; i < SET_FACTS && i < t->nfact; i++)
		SJ(!strcmp(so.fact[i][0], t->label[i].text) && !strcmp(so.fact[i][1], t->value[i].text),
		   "fact %u: \"%s\" \"%s\", Edge's \"%s\" \"%s\"", i, so.fact[i][0], so.fact[i][1], t->label[i].text,
		   t->value[i].text);
	char lines[SET_NOTE_LINES][200];
	const unsigned nl = notice_wrap(f, UI_LABEL, t->note, set_pos().note_w, lines, SET_NOTE_LINES);
	SJ(nl == t->nnote, "the note in %u lines, Edge's %u", nl, t->nnote);
	for (unsigned i = 0; i < nl && i < t->nnote; i++)
		SJ(!strcmp(lines[i], t->note_l[i].text), "note line %u \"%s\", Edge's \"%s\"", i, lines[i], t->note_l[i].text);
	struct set_store_lay sl;
	set_store_layout(f, t->nnote, &so, &sl);
	SJ(fabs(sl.vis_y - (t->vis_y + dy)) < 0.01 && fabs(sl.bar_x - t->bar[0]) < 0.01 &&
	           fabs(sl.bar_y - (t->bar[1] + dy)) < 0.01 && fabs(SET_BAR_W - t->bar[2]) < 0.01 &&
	           fabs(PS_BAR_D - t->bar[3]) < 0.01,
	   "the drawing at %d, the bar %d %d; Edge's %.2f, %.2f %.2f %.2f %.2f", sl.vis_y, sl.bar_x, sl.bar_y,
	   t->vis_y + dy, t->bar[0], t->bar[1] + dy, t->bar[2], t->bar[3]);
	SJ(fabs(sl.ti_x1 - (t->part[0][0] + t->part[0][2])) < 0.01 && fabs(sl.ti_x1 - t->part[1][0]) < 0.01 &&
	           fabs(sl.ot_x1 - (t->part[1][0] + t->part[1][2])) < 0.01,
	   "the parts end at %.2f and %.2f; Edge's %.2f and %.2f", sl.ti_x1, sl.ot_x1, t->part[0][0] + t->part[0][2],
	   t->part[1][0] + t->part[1][2]);
	int dx = sl.dot_x[0];
	for (unsigned k = 0; k < 2 && k < t->nkey; k++) {
		const int wx = dx + PS_DOT_D + SET_KEY_DOT_GAP;
		SJ(fabs(dx - t->dot[k][0]) <= 1.0 && fabs(sl.dot_y - (t->dot[k][1] + dy)) < 0.01 &&
		           fabs(wx - t->word[k].x) <= 1.0 && fabs(sl.key_top - (t->word[k].y + 1 + dy)) < 0.01 &&
		           !strcmp(set_key_words[k], t->word[k].text),
		   "key %u: dot %d %d, word %d (line %d); Edge's %.2f %.2f, %.2f (%.2f)", k, dx, sl.dot_y, wx, sl.key_top,
		   t->dot[k][0], t->dot[k][1] + dy, t->word[k].x, t->word[k].y + 1 + dy);
		dx = wx + ui_text_width(f, UI_LABEL, set_key_words[k]) + SET_KEY_GAP;
	}
	for (unsigned i = 0; i < SET_FACTS && i < t->nfact; i++) {
		const int vw = ui_text_width(f, UI_LABEL, so.fact[i][1]);
		SJ(fabs(sl.fact_top[i] - (t->label[i].y + 1 + dy)) < 0.01 &&
		           fabs(sl.fact_top[i] - (t->value[i].y + 1 + dy)) < 0.01 &&
		           fabs(set_pos().text_x - t->label[i].x) < 0.01 &&
		           fabs(sl.val_right - (t->value[i].x + t->value[i].unk)) <= 1.0 && fabs(vw - t->value[i].unk) <= 1.0,
		   "fact %u: line %d, value %d..%d; Edge's %.2f, %.2f..%.2f", i, sl.fact_top[i], sl.val_right - vw,
		   sl.val_right, t->label[i].y + 1 + dy, t->value[i].x, t->value[i].x + t->value[i].unk);
	}
#undef SJ
	if (judged)
		*judged += n;
	return bad;
}

/* pwr-1920.txt (measure.ps1 -Script pwr.mjs): the power button and its menu (section 35). */
#define PW_STATES 10
struct pw_item { char mode[12], label[64], value[64]; double b[4], lx, lw, lbase, ltop, vx, vw, vtop; bool has_v; };
struct pw_state {
	char name[40], pwr[12], tabs[40];
	double st[4], stx, stw, stbase, pb[4], ic[4], mb[4], qb[4], qbase, qx[UI_PMENU_Q_LINES], qw[UI_PMENU_Q_LINES];
	bool menu, hasq;
	unsigned nq, ni;
	char ql[UI_PMENU_Q_LINES][200];
	struct pw_item it[POWER_ASK_ROWS];
};

static int pw_parse(char *txt, struct pw_state *s)
{
	int n = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		char name[40];
		if (sscanf(line, "state %39[^\n]", name) == 1) {
			if (++n >= PW_STATES)
				return n + 1;
			memset(&s[n], 0, sizeof s[n]);
			snprintf(s[n].name, sizeof s[n].name, "%s", name);
			continue;
		}
		if (n < 0)
			continue;
		struct pw_state *p = &s[n];
		struct pw_item it = { 0 };
		unsigned k = 0;
		int off = 0;
		if (sscanf(line, "status %lf %lf %lf %lf text %lf %lf %lf", &p->st[0], &p->st[1], &p->st[2], &p->st[3], &p->stx,
		           &p->stw, &p->stbase) == 7)
			continue;
		if (sscanf(line, "pwr %11s %lf %lf %lf %lf icon %lf %lf %lf %lf", p->pwr, &p->pb[0], &p->pb[1], &p->pb[2], &p->pb[3],
		           &p->ic[0], &p->ic[1], &p->ic[2], &p->ic[3]) == 9)
			continue;
		if (!strncmp(line, "tab ", 4)) {
			snprintf(p->tabs, sizeof p->tabs, "%s", line + 4);
			continue;
		}
		if (sscanf(line, "menu %lf %lf %lf %lf", &p->mb[0], &p->mb[1], &p->mb[2], &p->mb[3]) == 4) {
			p->menu = true;
			continue;
		}
		if (sscanf(line, "q %lf %lf %lf %lf base %lf", &p->qb[0], &p->qb[1], &p->qb[2], &p->qb[3], &p->qbase) == 5) {
			p->hasq = true;
			continue;
		}
		if (p->nq < UI_PMENU_Q_LINES &&
		    sscanf(line, "qline %lf %lf \"%199[^\"]\"", &p->qx[p->nq], &p->qw[p->nq], p->ql[p->nq]) == 3) {
			p->nq++;
			continue;
		}
		if (sscanf(line, "item %u %11s %lf %lf %lf %lf label %lf %lf %lf \"%63[^\"]\" top %lf value %n", &k, it.mode, &it.b[0],
		           &it.b[1], &it.b[2], &it.b[3], &it.lx, &it.lw, &it.lbase, it.label, &it.ltop, &off) == 11 && off &&
		    k < POWER_ASK_ROWS) {
			it.has_v = sscanf(line + off, "%lf %lf %lf \"%63[^\"]\"", &it.vx, &it.vw, &it.vtop, it.value) == 4;
			p->it[k] = it;
			p->ni = k + 1 > p->ni ? k + 1 : p->ni;
		}
	}
	return n + 1;
}

/* The launcher's state for a measured state's name: Settings shown (its panel lies under the menu), the bar's focus on
 * the power button. */
static bool pw_state_of(const char *name, const struct settings *set, struct state *s)
{
	*s = (struct state){ .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR, .pwr_on = true, .pwr_can = true,
	                     .move_e = 1.0f, .set = set };
	snprintf(s->clock, sizeof s->clock, "21:40");
	if (!strcmp(name, "rest")) {
		s->zone = ZONE_CONTENT;
		s->pwr_on = false;
		return true;
	}
	if (!strcmp(name, "focus"))
		return true;
	power_open(&s->pwr);
	if (!strcmp(name, "menu"))
		return true;
	if (!strcmp(name, "menu sel 1")) {
		s->pwr.sel = 1;
		return true;
	}
	if (!strcmp(name, "menu off")) {
		s->pwr_can = false;
		return true;
	}
	s->pwr.at = POWER_ASK;
	s->pwr.sel = strstr(name, "sel 1") ? 1 : 0;
	s->pwr.act = strstr(name, "restart") ? POWER_RESTART : POWER_OFF;
	if (!strcmp(name, "ask off open"))
		s->open = 0;
	if (!strncmp(name, "ask ", 4))
		return true;
	s->pwr.at = POWER_SENT;
	return !strcmp(name, "sent off");
}

struct pw_ctx { const struct ui_font *f; const struct lib_geom *g; const struct title *t; unsigned nt; };

/* The quads of l the box (x0, y0)-(x1, y1) touches; *part: those of them not wholly inside it. */
static unsigned pw_in_box(const struct ui_list *l, int x0, int y0, int x1, int y1, unsigned *part)
{
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		if (q->x >= x1 || q->x + q->w <= x0 || q->y >= y1 || q->y + q->h <= y0)
			continue;
		n++;
		if (part && (q->x < x0 || q->y < y0 || q->x + q->w > x1 || q->y + q->h > y1))
			(*part)++;
	}
	return n;
}

/* A measured state against the launcher's layout and scene for state s; dy: added to every Edge y (the control's 8);
 * old: the pill judged at the right margin, where it was before the button (the control). *under (may be NULL): the
 * section's quads the menu's box touches in the same scene with the menu closed. Returns the checks failed. */
static int pw_judge(const struct pw_ctx *c, const struct pw_state *p, const struct state *s, double dy, bool old,
                    int *judged, bool loud, unsigned *under)
{
	int bad = 0;
#define PJ(cond, ...) do { if (judged) (*judged)++; if (!(cond)) { bad++; if (loud) { printf("FAIL: power, %s: ", p->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
#define PN(a, b) (fabs((double)(a) - (double)(b)) < 0.01)
	const struct ui_font *f = c->f;
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct bar_pos bp = bar_pos(f, s->clock);
	const int stx = old ? UI_GRID_W - UI_EDGE - bp.status_w : bp.status_x;
	PJ(PN(p->st[0] + p->st[2], stx + bp.status_w) && PN(p->st[1], UI_STATUS_Y + dy) && fabs(p->st[2] - bp.status_w) <= 1.0 &&
	   PN(p->st[3], pill_d[PILL_STATUS]) && PN(p->stbase, bp.status_base + dy) &&
	   fabs(p->stx - (stx + UI_STATUS_PAD_X)) <= 1.0,
	   "the pill %d %d %d, text %d baseline %d; Edge's %.3f %.3f %.3f, %.3f %.3f", stx, UI_STATUS_Y, bp.status_w,
	   stx + UI_STATUS_PAD_X, bp.status_base, p->st[0], p->st[1] + dy, p->st[2], p->stx, p->stbase + dy);
	PJ(PN(p->pb[0], bp.pwr_x) && PN(p->pb[1], UI_STATUS_Y + dy) && PN(p->pb[2], UI_PWR_D) && PN(p->pb[3], UI_PWR_D) &&
	   PN(p->ic[0], bp.pwr_icon_x) && PN(p->ic[1], bp.pwr_icon_y + dy) && PN(p->ic[2], PS_POWER_PX) &&
	   PN(p->ic[3], PS_POWER_PX) && PN(p->st[0] + p->st[2] + UI_PWR_GAP, p->pb[0]),
	   "the button %d %d, its icon %d %d; Edge's %.3f %.3f, %.3f %.3f", bp.pwr_x, UI_STATUS_Y, bp.pwr_icon_x, bp.pwr_icon_y,
	   p->pb[0], p->pb[1] + dy, p->ic[0], p->ic[1] + dy);
	const bool on = s->pwr.at != POWER_CLOSED || (s->zone == ZONE_BAR && s->pwr_on);
	PJ(!strcmp(p->pwr, on ? "focused" : "rest") && !strstr(p->tabs, "focused"),
	   "the button %s; Edge's %s, its tabs %s", on ? "focused" : "at rest", p->pwr, p->tabs);
	PJ(p->menu == (s->pwr.at != POWER_CLOSED), "the menu %s, Edge's %s", s->pwr.at != POWER_CLOSED ? "open" : "closed",
	   p->menu ? "open" : "closed");
	const char *open = s->open >= 0 && (unsigned)s->open < c->nt ? c->t[s->open].name : NULL;
	static struct pwr_lay l;
	const char *lab[POWER_ASK_ROWS] = { power_label[POWER_RESTART], power_label[POWER_OFF] };
	if (s->pwr.at == POWER_ASK) {
		lab[0] = open ? POWER_SAFE_OPEN : POWER_SAFE;
		lab[1] = power_label[s->pwr.act];
	}
	if (s->pwr.at != POWER_CLOSED && p->menu) {
		pwr_layout(f, &s->pwr, open, 1080, &l);
		PJ(PN(p->mb[0], l.x) && PN(p->mb[1], l.y + dy) && PN(p->mb[2], l.w) && PN(p->mb[3], l.h),
		   "the menu %d %d %d %d; Edge's %.3f %.3f %.3f %.3f", l.x, l.y, l.w, l.h, p->mb[0], p->mb[1] + dy, p->mb[2],
		   p->mb[3]);
		PJ(p->nq == l.nq && p->hasq == (l.nq > 0), "the question in %u lines; Edge's in %u", l.nq, p->nq);
		for (unsigned k = 0; k < l.nq && k < p->nq; k++)
			PJ(!strcmp(p->ql[k], l.ql[k]) && PN(p->qx[k], l.it_x + UI_PMENU_IT_PAD_X),
			   "the question's line %u \"%s\" at %d; Edge's \"%s\" at %.3f", k, l.ql[k], l.it_x + UI_PMENU_IT_PAD_X, p->ql[k],
			   p->qx[k]);
		if (p->hasq && l.nq)
			PJ(PN(p->qb[0], l.it_x) && PN(p->qb[1], l.q_y - UI_PMENU_Q_PAD_T + dy) && PN(p->qb[2], l.it_w) &&
			   PN(p->qb[3], UI_PMENU_Q_PAD_T + (int)l.nq * (int)ui_styles[UI_LABEL].line + UI_PMENU_Q_PAD_B) &&
			   PN(p->qbase, ui_baseline(f, UI_LABEL, l.q_y) + dy),
			   "the question's box from %d %d, baseline %d; Edge's %.3f %.3f, %.3f", l.it_x, l.q_y - UI_PMENU_Q_PAD_T,
			   ui_baseline(f, UI_LABEL, l.q_y), p->qb[0], p->qb[1] + dy, p->qbase + dy);
		PJ(p->ni == l.nit, "%u items; Edge's %u", l.nit, p->ni);
		for (unsigned k = 0; k < l.nit && k < p->ni; k++) {
			const struct pw_item *it = &p->it[k];
			const int base = ui_baseline(f, UI_BODY, l.it_y[k] + UI_PMENU_IT_PAD_Y);
			const char *mode = !s->pwr_can ? "off" : k == s->pwr.sel ? "focused" : "rest";
			PJ(PN(it->b[0], l.it_x) && PN(it->b[1], l.it_y[k] + dy) && PN(it->b[2], l.it_w) && PN(it->b[3], l.it_h) &&
			   !strcmp(it->label, lab[k]) && PN(it->lx, l.it_x + UI_PMENU_IT_PAD_X) && PN(it->lbase, base + dy) &&
			   !strcmp(it->mode, mode),
			   "item %u \"%s\" %s at %d %d %d %d, baseline %d; Edge's \"%s\" %s at %.3f %.3f %.3f %.3f, %.3f", k, lab[k],
			   mode, l.it_x, l.it_y[k], l.it_w, l.it_h, base, it->label, it->mode, it->b[0], it->b[1] + dy, it->b[2],
			   it->b[3], it->lbase + dy);
			if (!s->pwr_can)
				PJ(it->has_v && !strcmp(it->value, POWER_NOT_HERE) &&
				   /* the value on the label's line: the same font's area's top (the label's baseline is judged above) */
				   PN(it->vx + it->vw, l.it_x + l.it_w - UI_PMENU_IT_PAD_X) && PN(it->vtop, it->ltop),
				   "item %u's value \"%s\" ending at %d; Edge's \"%s\" at %.3f", k, POWER_NOT_HERE,
				   l.it_x + l.it_w - UI_PMENU_IT_PAD_X, it->has_v ? it->value : "(none)", it->vx + it->vw);
			else
				PJ(!it->has_v, "item %u has no value; Edge's \"%s\"", k, it->value);
		}
	}
	if (dy != 0 || old) {
#undef PJ
#undef PN
		return bad;
	}
#define PJ(cond, ...) do { if (judged) (*judged)++; if (!(cond)) { bad++; if (loud) { printf("FAIL: power, %s: ", p->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
	/* the scene at 1920 x 1080: the button's icon in its colour, the menu's texts at their pens, and inside the menu's
	 * box nothing but the menu's own quads */
	static struct ui_quad q[3][4096], qm[3][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
	scene(&L, f, c->g, 1920, 1080, c->t, c->nt, s, th);
	float ink[4], ground[4];
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->ground, ground);
	int icon = 0;
	for (unsigned i = 0; i < L.img.n; i++)
		icon += L.img.q[i].x == bp.pwr_icon_x && L.img.q[i].y == bp.pwr_icon_y && L.img.q[i].w == PS_POWER_PX &&
		        !memcmp(L.img.q[i].rgba, on ? ground : ink, sizeof ink);
	PJ(icon == 1 && !L.under.overflow && !L.img.overflow && !L.over.overflow, "the scene draws the icon %d times in %s",
	   icon, on ? "the ground's colour" : "ink");
	if (s->pwr.at != POWER_CLOSED) {
		int texts = 0;
		for (unsigned k = 0; k < l.nq; k++)
			texts += !has_text(&L.over, f, UI_LABEL, l.it_x + UI_PMENU_IT_PAD_X,
			                   ui_baseline(f, UI_LABEL, l.q_y + (int)k * (int)ui_styles[UI_LABEL].line), l.ql[k]);
		for (unsigned k = 0; k < l.nit; k++) {
			const int base = ui_baseline(f, UI_BODY, l.it_y[k] + UI_PMENU_IT_PAD_Y);
			texts += !has_text(&L.over, f, UI_BODY, l.it_x + UI_PMENU_IT_PAD_X, base, lab[k]);
			if (!s->pwr_can)
				texts += !has_text(&L.over, f, UI_BODY,
				                   l.it_x + l.it_w - UI_PMENU_IT_PAD_X - ui_text_width(f, UI_BODY, POWER_NOT_HERE), base,
				                   POWER_NOT_HERE);
		}
		PJ(!texts, "the scene: %d of the menu's texts not at their pens", texts);
		/* the menu's own quads: power_scene() on empty layers */
		struct layers M = { { qm[0], 0, 4096, false, 0, 0 }, { qm[1], 0, 4096, false, 0, 0 }, { qm[2], 0, 4096, false, 0, 0 },
		                    { 0 } };
		power_scene(&M, f, c->g, 1080, 0, c->t, c->nt, s, th);
		const struct ui_list *sl[3] = { &L.under, &L.img, &L.over }, *ml[3] = { &M.under, &M.img, &M.over };
		unsigned part = 0, in = 0, own = 0;
		for (unsigned i = 0; i < 3; i++) {
			in += pw_in_box(sl[i], l.x, l.y, l.x + l.w, l.y + l.h, &part);
			own += pw_in_box(ml[i], l.x, l.y, l.x + l.w, l.y + l.h, NULL);
		}
		PJ(in == own && !part && own > 0, "the menu's box holds %u quads, the menu's own are %u; %u cross its edge", in, own,
		   part);
		if (under) {            /* the same scene, the menu closed: what the section draws there */
			struct state sc = *s;
			sc.pwr.at = POWER_CLOSED;
			struct layers C = { { qm[0], 0, 4096, false, 0, 0 }, { qm[1], 0, 4096, false, 0, 0 },
			                    { qm[2], 0, 4096, false, 0, 0 }, { 0 } };
			scene(&C, f, c->g, 1920, 1080, c->t, c->nt, &sc, th);
			*under = pw_in_box(&C.under, l.x, l.y, l.x + l.w, l.y + l.h, NULL) +
			         pw_in_box(&C.img, l.x, l.y, l.x + l.w, l.y + l.h, NULL) +
			         pw_in_box(&C.over, l.x, l.y, l.x + l.w, l.y + l.h, NULL);
		}
	}
#undef PJ
	return bad;
}

/* ---- 35b. nothing under the menus over a view (launcher/home.h page_menu_draw, gcr_list_draw) ---- */

#define MU_W 2560
#define MU_H 1080
#define MU_QUADS 4096   /* launcher.c MAX_QUADS */
#define MU_TITLES 3     /* the last with no storage action: its Options has the frame-rate cap alone */
/* A scene's lists and its menu's box (px); scrim: the page's scrim drawn apart, under them (the menu alone's). */
struct mu_scene { struct layers L; struct ui_list scrim; int x, y, w, h; };
static struct ui_quad mu_q[4][4][MU_QUADS];
static struct settings mu_set;
static struct title mu_t[MU_TITLES];
static unsigned char mu_caps[MU_TITLES];

static struct layers mu_layers(unsigned k)
{
	return (struct layers){ { mu_q[k][0], 0, MU_QUADS, false, 0, 0 }, { mu_q[k][1], 0, MU_QUADS, false, 0, 0 },
	                        { mu_q[k][2], 0, MU_QUADS, false, 0, 0 }, { mu_q[k][3], 0, MU_QUADS, false, 0, 0 } };
}

/* Three made-up games with a name of three lines, the first with an icon; Settings' facts for the storage actions of
 * the first two (the third is on no storage) and for Advanced's rows. */
static void mu_init(void)
{
	static struct sys_facts F;
	memset(&F, 0, sizeof F);
	F.disk_free = 300000000000ull;
	F.disk_total = 1000000000000ull;
	F.ndrives = 1;
	snprintf(F.drive[0].fs, sizeof F.drive[0].fs, "exfat");
	F.drive[0].free = F.drive[0].total = 500000000000ull;
	F.ngames = 2;
	F.gcr.mhz = 1500;
	F.gcr.limit = 85;
	for (unsigned i = 0; i < MU_TITLES; i++) {
		snprintf(mu_t[i].name, sizeof mu_t[i].name, "The Long Voyage of the Quiet Lighthouse Keeper: Complete Harbour Edition");
		snprintf(mu_t[i].facts, sizeof mu_t[i].facts, "Version 1.00, on console storage, never played");
		mu_t[i].tile = i ? -1 : (int)LIB_TILE_COVER;
		mu_t[i].game = true;
		if (i >= F.ngames)
			continue;
		snprintf(F.game[i].name, sizeof F.game[i].name, "%.40s", mu_t[i].name);
		F.game[i].state = SET_SIZE_DONE;
		F.game[i].size = F.game[i].largest = 1000000000ull;
		F.game[i].slot = -1;
		F.game[i].title = (int)i;
	}
	settings_build(&F, &mu_set);
}

/* Title ti's page with Options open on item sel, the rise at e (1: at rest); or (gclk) the GPU clock's list open. */
static struct state mu_state(bool gclk, unsigned ti, unsigned sel, float e, unsigned ctl)
{
	struct state s = { .marked = -1, .open = -1, .zone = ZONE_CONTENT, .set = &mu_set, .move_e = 1.0f, .pwr_can = true,
	                   .back_n = 1, .rate_cap = mu_caps, .rate_n = MU_TITLES, .rate_hz = 60.0, .pad = true };
	s.back_a[0] = 2048;
	snprintf(s.clock, sizeof s.clock, "21:40");
	if (gclk) {
		s.sec = SEC_SETTINGS;
		s.scat = mu_set.adv_cat;
		s.srows = true;
		s.srow = mu_set.gclk_row;
		s.gcr.list = true;
		s.gcr.sel = sel;
		s.gcr.ctl = ctl;
		return s;
	}
	s.sec = SEC_LIBRARY;
	s.lsel = ti;
	s.page = s.pmenu = true;
	s.page_f = s.page_o = 1.0f;
	s.pact = PACT_OPT;
	s.pmsel = sel;
	s.rise_in = e < 1.0f;
	s.rise_e = e;
	return s;
}

/* s's scene, w px wide, into lists k; own: the menu alone, on empty lists, and the page's whole scrim in a list of its
 * own (lists 3), where no cut of the menu's can reach it. The menu's box in it. */
static struct mu_scene mu_draw(const struct ui_font *f, const struct lib_geom *g, unsigned w, const struct state *s,
                               unsigned k, bool own)
{
	struct mu_scene m = { .L = mu_layers(k) };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const int ox = grid_ox(w, MU_H);
	struct layers *L = &m.L;
	if (!own)
		scene(L, f, g, w, MU_H, mu_t, MU_TITLES, s, th);
	if (s->page) {
		struct set_opt o[PAGE_OPTS];
		const unsigned no = page_opts(s, MU_TITLES, o);
		char foot[POPT_FOOT_LINES][200];
		const struct page_pos p = page_pos(f, mu_t[s->lsel].tile >= 0, no > 0);
		const struct popt_box b = popt_box_lay(&p, o, no, popt_foot_wrap(f, MU_H, foot));
		m.x = ox + b.x, m.y = b.y, m.w = b.w, m.h = b.h;
		if (own) {
			page_menu_draw(L, f, g, MU_H, ox, (const unsigned[3]){ 0, 0, 0 }, &b, o, no, s->pmsel, foot, th);
			struct layers sc = mu_layers(3);
			float ground[4];
			ui_tok_rgba(th->ground, ground);
			page_scrim(&sc, f, w, MU_H, ground);
			m.scrim = sc.under;
		}
	} else {
		const int ry = set_row_y(mu_set.gclk_row);
		m.x = ox + SET_ROWS_X, m.y = gcr_menu_y(ry), m.w = SET_ROW_W, m.h = gcr_menu_h();
		if (own)
			gcr_list_draw(L, f, g, MU_H, ox, (const unsigned[3]){ 0, 0, 0 }, ry, s->gcr.sel, 1500, 0, th);
	}
	return m;
}

/* What draws each pixel of m's lists, in order (a scrim apart first, as in a scene's solid list): the quads' texels
 * and colours, moving quads where the GPU puts them, mixed into one number a pixel. */
static void mu_cover(const struct mu_scene *m, unsigned w, uint64_t *px)
{
	const struct ui_list *ls[4] = { &m->scrim, &m->L.under, &m->L.img, &m->L.over };
	memset(px, 0, (size_t)w * MU_H * sizeof *px);
	for (unsigned j = 0; j < 4; j++)
		for (unsigned i = 0; i < ls[j]->n; i++) {
			const struct ui_quad *q = &ls[j]->q[i];
			int r[4];
			ui_quad_at(q, ls[j]->e, r);
			uint32_t c[4];
			memcpy(c, q->rgba, sizeof c);
			uint64_t base = j ? j : 1;    /* the scrim apart counts as the solid list */
			for (unsigned k = 0; k < 4; k++)
				base = (base ^ c[k]) * 0x100000001B3ull;
			for (int y = r[2] < 0 ? 0 : r[2]; y < r[3] && y < MU_H; y++)
				for (int x = r[0] < 0 ? 0 : r[0]; x < r[1] && x < (int)w; x++) {
					const uint64_t u = q->solid ? q->u : q->u + (unsigned)(x - r[0]),
					               v = q->solid ? q->v : q->v + (unsigned)(y - r[2]);
					uint64_t *p = &px[(size_t)y * w + (unsigned)x];
					*p = (*p ^ base ^ (u << 20) ^ v) * 0x9E3779B97F4A7C15ull;
				}
		}
}

/* s's scene judged: *in, the pixels of the menu's box not drawn by the menu alone (over the scrim); *out, those outside
 * it not drawn as in the scene with nothing cut (ref: that scene's state). popt: the scene's popt_ctl. */
static bool mu_judge(const struct ui_font *f, const struct lib_geom *g, unsigned w, const struct state *s,
                     const struct state *ref, unsigned popt, unsigned *in, unsigned *out)
{
	static uint64_t a[MU_W * MU_H], b[MU_W * MU_H], c[MU_W * MU_H];
	popt_ctl = popt;
	const struct mu_scene m = mu_draw(f, g, w, s, 0, false);
	popt_ctl = POPT_CTL_NO_CUT | POPT_CTL_RISE_MOVES;
	const struct mu_scene r = mu_draw(f, g, w, ref, 1, false);
	popt_ctl = 0;
	const struct mu_scene o = mu_draw(f, g, w, s, 2, true);
	mu_cover(&m, w, a);
	mu_cover(&r, w, b);
	mu_cover(&o, w, c);
	*in = *out = 0;
	for (int y = 0; y < MU_H; y++)
		for (int x = 0; x < (int)w; x++) {
			const size_t i = (size_t)y * w + (unsigned)x;
			if (x >= m.x && x < m.x + m.w && y >= m.y && y < m.y + m.h)
				*in += a[i] != c[i];
			else
				*out += a[i] != b[i];
		}
	return !m.L.under.overflow && !m.L.img.overflow && !m.L.over.overflow && !o.scrim.overflow &&
	       o.L.over.n > 0 && (!s->page || o.scrim.n > 0);
}

/* --png DIR: Options open on a long name and the GPU clock's list open, before (nothing cut) and after, at both widths,
 * over a made-up picture (a gradient with soft bands, not blurred by the launcher's shader). */
static int mu_previews(const struct ui_font *f0, const char *dir)
{
	struct ui_font f = *f0;
	size_t n = 0;
	char *r8 = read_text("shell/font/ui.r8", &n);
	const struct lib_geom g = lib_geom_for(MU_H);
	static struct lib_title lt[1];
	const unsigned side[LIB_NCARDS] = { g.small, g.large, g.grid, g.lift, g.page, g.store };
	uint8_t **dst[LIB_NCARDS] = { &lt[0].cover, &lt[0].large, &lt[0].grid, &lt[0].lift, &lt[0].page, &lt[0].store };
	for (unsigned c = 0; c < LIB_NCARDS; c++) {
		uint8_t *p = *dst[c] = malloc((size_t)side[c] * side[c] * 4);
		if (!p)
			return 1;
		for (unsigned i = 0; i < side[c] * side[c]; i++) {
			const unsigned x = i % side[c], y = i / side[c];
			p[4 * i] = (uint8_t)(230 - 120 * y / side[c]);
			p[4 * i + 1] = (uint8_t)(120 + 90 * x / side[c]);
			p[4 * i + 2] = 90;
			p[4 * i + 3] = 255;
		}
	}
	lib_cover_finish(&lt[0], &g);
	static struct lib_atlas at;
	uint32_t *px = malloc((size_t)MU_W * MU_H * 4);
	uint8_t *rgb = malloc((size_t)MU_W * MU_H * 4);
	if (!r8 || !px || !rgb || lib_atlas_build(&at, &g, lt, 1)) {
		fprintf(stderr, "[error] shell/font/ui.r8 or the atlas\n");
		return 1;
	}
	f.atlas = (void *)r8;
	const struct ui_image im = { at.rgba, at.w, at.h };
	int bad = 0;
	for (unsigned k = 0; k < 8; k++) {
		const bool gclk = k & 1, after = k & 2;
		const unsigned w = k & 4 ? 2560 : 1920;
		const struct state s = mu_state(gclk, 0, gclk ? 2 : 0, 1.0f, after ? 0 : GCR_CTL_NO_CUT);
		popt_ctl = after ? 0 : POPT_CTL_NO_CUT;
		const struct mu_scene m = mu_draw(&f, &g, w, &s, 0, false);
		popt_ctl = 0;
		for (unsigned y = 0; y < MU_H; y++)
			for (unsigned x = 0; x < w; x++) {
				const double t = 0.5 + 0.5 * sin(x * 6.0 / w + y * 3.0 / MU_H), v = 1.0 - 0.6 * y / MU_H;
				px[(size_t)y * w + x] = 0xFF000000u | (unsigned)(v * (40 + 120 * t)) << 16 | (unsigned)(v * 130) << 8 |
				                        (unsigned)(v * (180 - 70 * t));
			}
		bad |= ui_reference_any(&m.L.under, &f, NULL, 0x65010504u, px, w, MU_H, w, NULL, NULL) != 0;
		bad |= ui_reference_any(&m.L.img, NULL, &im, 0x65010504u, px, w, MU_H, w, NULL, NULL) != 0;
		bad |= ui_reference_any(&m.L.over, &f, NULL, 0x65010504u, px, w, MU_H, w, NULL, NULL) != 0;
		for (size_t i = 0; i < (size_t)w * MU_H; i++) {
			rgb[4 * i] = (uint8_t)(px[i] >> 16);
			rgb[4 * i + 1] = (uint8_t)(px[i] >> 8);
			rgb[4 * i + 2] = (uint8_t)px[i];
		}
		char path[512];
		snprintf(path, sizeof path, "%s/%s-%s-%ux%u.png", dir, gclk ? "gpu-clock-list" : "options", after ? "after" : "before",
		         w, MU_H);
		bad |= write_png_rgb(path, rgb, w, MU_H) != 0;
		printf("%s\n", path);
	}
	return bad;
}

/* tpask-1920.txt (measure.ps1 -Script tpask.mjs): the title page's Options, its menu and its questions. */
#define TA_STATES 7
#define TA_ROWS   8
struct ta_text { double x, y, w, h, unk; char text[160]; };
struct ta_row { double x, y, w, h; char kind[12]; struct ta_text label, value; bool has_value; };
struct ta_store { char id[8], label[48], fs[8]; double free; unsigned ro; };
struct ta_state {
	char name[32]; unsigned sel;
	double tsize; char tname[128], ton[8];
	unsigned nstore; struct ta_store store[4];
	double play[4], ocol[4], oround[4], oicon[4], icol[4], iround[4], ring[4], menu[4], box[4], sq[4], sub[4];
	struct ta_text olabel, ilabel, hint;
	bool acts_hidden;
	unsigned nitem, nq, ns, nrow;
	struct ta_row item[TA_ROWS], row[TA_ROWS];
	struct ta_text q[4], sl[4];
};
static void ta_text_of(const char *s, struct ta_text *t)
{
	int n = 0;
	memset(t, 0, sizeof *t);
	if (sscanf(s, "%lf %lf %lf %lf %n", &t->x, &t->y, &t->w, &t->h, &n) != 4 || s[n] != '"')
		return;
	const char *a = s + n + 1, *b = strchr(a, '"');
	if (!b)
		return;
	snprintf(t->text, sizeof t->text, "%.*s", (int)(b - a), a);
	const char *u = strstr(b, " unkerned ");
	t->unk = u ? atof(u + 10) : t->w;
}
static void ta_box(const char *s, double b[4]) { sscanf(s, "%lf %lf %lf %lf", &b[0], &b[1], &b[2], &b[3]); }
static void ta_row_of(const char *s, struct ta_row *r)
{
	unsigned i;
	memset(r, 0, sizeof *r);
	if (sscanf(s, "%u %11s %lf %lf %lf %lf", &i, r->kind, &r->x, &r->y, &r->w, &r->h) != 6)
		return;
	const char *a = strstr(s, " label "), *v = strstr(a ? a + 7 : s, " value ");
	if (a)
		ta_text_of(a + 7, &r->label);
	if (v && strncmp(v + 7, "none", 4)) {
		ta_text_of(v + 7, &r->value);
		r->has_value = true;
	}
}
static int ta_parse(char *txt, struct ta_state *ts)
{
	int k = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "state ", 6) && k + 1 < TA_STATES) {
			memset(&ts[++k], 0, sizeof ts[k]);
			snprintf(ts[k].name, sizeof ts[k].name, "%.31s", line + 6);
			const char *sl = strstr(line, " sel ");
			if (sl)
				ts[k].sel = (unsigned)atoi(sl + 5);
			continue;
		}
		if (k < 0)
			continue;
		struct ta_state *t = &ts[k];
		const char *x;
		if (!strncmp(line, "input title ", 12)) {
			sscanf(line + 12, "%lf", &t->tsize);
			const char *a = strchr(line, '"'), *b = a ? strrchr(line, '"') : NULL;
			if (a && b > a) {
				snprintf(t->tname, sizeof t->tname, "%.*s", (int)(b - a - 1), a + 1);
				sscanf(b + 1, " on %7s", t->ton);
			}
		} else if (!strncmp(line, "input store ", 12) && t->nstore < 4) {
			struct ta_store *st = &t->store[t->nstore++];
			sscanf(line + 12, "%7s", st->id);
			const char *a = strchr(line, '"'), *b = a ? strchr(a + 1, '"') : NULL;
			if (a && b) {
				snprintf(st->label, sizeof st->label, "%.*s", (int)(b - a - 1), a + 1);
				sscanf(b + 1, " fs %7s free %lf ro %u", st->fs, &st->free, &st->ro);
			}
		} else if (!strncmp(line, "play ", 5))
			ta_box(line + 5, t->play);
		else if (!strncmp(line, "options col ", 12) || !strncmp(line, "info col ", 9)) {
			const bool o = line[0] == 'o';
			ta_box(line + (o ? 12 : 9), o ? t->ocol : t->icol);
			if ((x = strstr(line, " round ")))
				ta_box(x + 7, o ? t->oround : t->iround);
			if (o && (x = strstr(line, " icon ")))
				ta_box(x + 6, t->oicon);
			if ((x = strstr(line, " label ")))
				ta_text_of(x + 7, o ? &t->olabel : &t->ilabel);
		} else if (!strncmp(line, "ring ", 5))
			ta_box(line + 5, t->ring);
		else if (!strncmp(line, "hint ", 5)) {
			char tmp[200];
			snprintf(tmp, sizeof tmp, "0 0 0 0 %s", line + 5);
			ta_text_of(tmp, &t->hint);
		} else if (!strncmp(line, "menu ", 5))
			ta_box(line + 5, t->menu);
		else if (!strncmp(line, "item ", 5) && t->nitem < TA_ROWS)
			ta_row_of(line + 5, &t->item[t->nitem++]);
		else if (!strncmp(line, "store ", 6)) {
			ta_box(line + 6, t->box);
			t->acts_hidden = strstr(line, " acts hidden") != NULL;
		} else if (!strncmp(line, "sq ", 3))
			ta_box(line + 3, t->sq);
		else if (!strncmp(line, "qline ", 6) && t->nq < 4)
			ta_text_of(line + 6, &t->q[t->nq++]);
		else if (!strncmp(line, "sub ", 4))
			ta_box(line + 4, t->sub);
		else if (!strncmp(line, "subline ", 8) && t->ns < 4)
			ta_text_of(line + 8, &t->sl[t->ns++]);
		else if (!strncmp(line, "row ", 4) && t->nrow < TA_ROWS)
			ta_row_of(line + 4, &t->row[t->nrow++]);
	}
	return k + 1;
}

/* The settings for a state's inputs: the console's free space, each drive (exFAT, NTFS, FAT32 as the kernel's exfat,
 * ntfs3, vfat; slot from its id usbN), the title (one file its whole size: the prototype's "a file is over 4 GB" is
 * its size over 4 GB) on its storage, library index 0. fat: the FAT rule kept (false: the control). */
static void ta_settings(const struct ta_state *t, struct settings *S, bool fat)
{
	static struct sys_facts F;
	memset(&F, 0, sizeof F);
	for (unsigned k = 0; k < t->nstore; k++) {
		const struct ta_store *st = &t->store[k];
		const unsigned long long fr = (unsigned long long)llround(st->free * 1e9);
		if (!strcmp(st->id, "console")) {
			F.disk_free = fr;
			F.disk_total = fr + 100000000000ull;
			continue;
		}
		struct set_drive *d = &F.drive[F.ndrives++];
		d->slot = (unsigned)atoi(st->id + 3);
		snprintf(d->fs, sizeof d->fs, "%s", !strcmp(st->fs, "NTFS") ? "ntfs3" : !strncmp(st->fs, "FAT", 3) ? "vfat" : "exfat");
		d->free = fr;
		d->total = fr + 100000000000ull;
	}
	struct set_game *gm = &F.game[F.ngames++];
	snprintf(gm->name, sizeof gm->name, "%s", t->tname);
	gm->store = !strcmp(t->ton, "console") ? 0 : 1 + (unsigned)atoi(t->ton + 3);
	gm->slot = -1;
	gm->state = SET_SIZE_DONE;
	gm->size = gm->largest = (unsigned long long)llround(t->tsize * 1e9);
	gm->title = 0;
	F.nest.at = NEST_READY;         /* the title's folder ("" here) listed, nothing else in it: Delete can run */
	settings_build(&F, S);
	if (!fat)
		memset(S->store_fat, 0, sizeof S->store_fat);
}

/* Edge's text with FAT32 as the launcher writes it, FAT (the mount does not say 12, 16 or 32). */
static void ta_fat(const char *in, char *out, size_t n)
{
	const char *p = strstr(in, "FAT32");
	if (p)
		snprintf(out, n, "%.*sFAT%s", (int)(p - in), in, p + 5);
	else
		snprintf(out, n, "%s", in);
}

/* One state against Edge's boxes (dy added to Edge's y, the control; fat: see ta_settings). The texts' widths are
 * the atlas's (the tolerance: our advance against Edge's unkerned width, plus 1 px of rounding), a Body text's line
 * its Range's top + 2, a Label's + 1. */
static int ta_judge(const struct ui_font *f, const struct ta_state *t, double dy, bool fat, int *judged, bool say)
{
	int bad = 0, n = 0;
#define TJ(cond, ...) do { n++; if (!(cond)) { bad++; if (say) { printf("FAIL: options %s: ", t->name); printf(__VA_ARGS__); printf("\n"); } } } while (0)
	static struct settings S;
	ta_settings(t, &S, fat);
	struct set_opt o[SET_OPTS];
	const unsigned no = set_opts(&S, 0, o);
	TJ(no > 0, "the title has no Options");
	const struct page_pos p = page_pos(f, true, no > 0);
	const int ow = ui_text_width(f, UI_LABEL, PAGE_OPTIONS);
	if (!strcmp(t->name, "acts")) {
		const double tol = fabs(p.play_w - t->play[2]) + fabs(ow - t->olabel.unk) + 1;
		TJ(fabs(t->play[2] - p.play_w) <= 1 && fabs(t->ocol[0] - p.opt_col_x) <= fabs(p.play_w - t->play[2]) + 0.01 &&
		           fabs(t->oround[0] - p.opt_x) <= tol && fabs(t->oround[1] + dy - PAGE_ACTS_Y) < 0.01 &&
		           t->oround[2] == PS_PLAY_D && t->oround[3] == PS_PLAY_D,
		   "Options' button at %d (column %d); Edge's %.2f %.2f (column %.2f; tolerance %.2f)", p.opt_x, p.opt_col_x,
		   t->oround[0], t->oround[1] + dy, t->ocol[0], tol);
		TJ(fabs((t->oicon[0] - t->oround[0]) - (p.opt_icon_x - p.opt_x)) < 0.01 && fabs(t->oicon[1] + dy - p.info_icon_y) < 0.01 &&
		           t->oicon[2] == PS_INFO_PX,
		   "Options' icon +%d %d; Edge's +%.2f %.2f", p.opt_icon_x - p.opt_x, p.info_icon_y, t->oicon[0] - t->oround[0],
		   t->oicon[1] + dy);
		TJ(!strcmp(t->olabel.text, PAGE_OPTIONS) && fabs(t->olabel.x - p.opt_label_x) <= tol &&
		           fabs(t->olabel.y + 1 + dy - (PAGE_ACTS_Y + PS_PLAY_D + PAGE_B_GAP)) < 0.01,
		   "Options' label at %d; Edge's \"%s\" %.2f %.2f", p.opt_label_x, t->olabel.text, t->olabel.x, t->olabel.y + 1 + dy);
		const double itol = tol + fabs(ui_text_width(f, UI_LABEL, PAGE_INFO) - t->ilabel.unk);
		TJ(fabs(t->iround[0] - p.info_x) <= itol && fabs(t->icol[0] - p.info_col_x) <= itol,
		   "Information's button at %d (column %d); Edge's %.2f (%.2f; tolerance %.2f)", p.info_x, p.info_col_x,
		   t->iround[0], t->icol[0], itol);
		TJ(fabs(t->ring[0] - p.opt_ring_x) <= tol && fabs(t->ring[1] + dy - p.ring_y) < 0.01 && t->ring[2] == PS_RING_D,
		   "the ring at %d %d; Edge's %.2f %.2f", p.opt_ring_x, p.ring_y, t->ring[0], t->ring[1] + dy);
		TJ(!strcmp(t->hint.text, PAGE_SELECT), "the hint \"%s\"; Edge's \"%s\"", PAGE_SELECT, t->hint.text);
	} else if (!strncmp(t->name, "menu ", 5)) {
		const struct popt_box b = popt_box(&p, no);
		const double tol = fabs(p.play_w - t->play[2]) + 1;
		/* home.html's menu of a drive's title has Copy alone; Delete is under it here (DESIGN/screens.md "Storage", 2026-12-23),
		 * so the box, which stands on its foot, begins one item higher: judged against Edge's moved by that item */
		const unsigned more = !strcmp(t->name, "menu drive") ? 1 : 0;
		const double up = more * b.it_h;
		TJ(no == t->nitem + more, "%u items; Edge's %u and %u more", no, t->nitem, more);
		TJ(!more || (o[1].k == SET_ACT_DELETE && o[1].off && !strcmp(o[1].value, "Read only")),
		   "no Delete, off and \"Read only\", under Copy (the state's drive is NTFS)");
		TJ(fabs(t->menu[0] - b.x) <= tol && fabs(t->menu[1] - up + dy - b.y) < 0.01 && fabs(t->menu[2] - b.w) < 0.01 &&
		           fabs(t->menu[3] + up - b.h) < 0.01,
		   "the menu %d %d %d %d; Edge's %.2f %.2f %.2f %.2f", b.x, b.y, b.w, b.h, t->menu[0], t->menu[1] + dy, t->menu[2],
		   t->menu[3]);
		unsigned sel = 0;
		while (sel + 1 < no && o[sel].off)
			sel++;
		for (unsigned k = 0; k < no && k < t->nitem; k++) {
			const struct ta_row *r = &t->item[k];
			const int iy = b.y + PS_EDGE_W + POPT_MENU_PAD + (int)k * b.it_h, ix = b.x + PS_EDGE_W + POPT_MENU_PAD;
			const int iw = b.w - 2 * (PS_EDGE_W + POPT_MENU_PAD);
			const char *kind = k == sel ? "focused" : o[k].off ? "off" : "rest";
			TJ(!strcmp(r->label.text, o[k].label) && !strcmp(r->kind, kind) && fabs(r->y - up + dy - iy) < 0.01 &&
			           fabs(r->x - t->menu[0] - (ix - b.x)) < 0.01 && fabs(r->w - iw) < 0.01 && fabs(r->h - b.it_h) < 0.01 &&
			           fabs(r->label.x - r->x - POPT_IT_PAD_X) < 0.01 && fabs(r->label.y - up + 1 + dy - (iy + POPT_IT_PAD_Y)) < 0.01,
			   "item %u \"%s\" (%s) at %d; Edge's \"%s\" (%s) %.2f", k, o[k].label, kind, iy, r->label.text, r->kind, r->y + dy);
			TJ(r->has_value == (o[k].value[0] != 0) &&
			           (!r->has_value || (!strcmp(r->value.text, o[k].value) &&
			                              fabs(r->value.x + r->value.unk - (r->x + iw - POPT_IT_PAD_X)) <= 1.0)),
			   "item %u's value \"%s\"; Edge's \"%s\"", k, o[k].value, r->value.text);
		}
		TJ(!strcmp(t->hint.text, PAGE_CHOOSE), "the hint \"%s\"; Edge's \"%s\"", PAGE_CHOOSE, t->hint.text);
	} else {
		const enum set_act k = strstr(t->name, "copy") ? SET_ACT_COPY : strstr(t->name, "move") ? SET_ACT_MOVE : SET_ACT_DELETE;
		static struct set_ask a;
		static struct pask_lay l;
		TJ(set_ask_make(&S, 0, k, &a), "no question");
		pask_layout(f, &a, 1080, &l);
		TJ(t->acts_hidden && fabs(t->box[0] - PASK_X) < 0.01 && fabs(t->box[1] + dy - PASK_Y) < 0.01 &&
		           fabs(t->box[2] - PASK_W) < 0.01,
		   "the block at %d %d %d, the row hidden; Edge's %.2f %.2f %.2f (%s)", PASK_X, PASK_Y, PASK_W, t->box[0],
		   t->box[1] + dy, t->box[2], t->acts_hidden ? "hidden" : "shown");
		TJ(l.nq == t->nq, "the question in %u lines; Edge's %u", l.nq, t->nq);
		for (unsigned i = 0; i < l.nq && i < t->nq; i++)
			TJ(!strcmp(l.ql[i], t->q[i].text) && fabs(t->q[i].y + 2 + dy - (PASK_Y + (int)i * 40)) < 0.01 &&
			           fabs(t->q[i].x - (PASK_X + PASK_PAD_X)) < 0.01,
			   "question line %u \"%s\" at %d; Edge's \"%s\" %.2f", i, l.ql[i], PASK_Y + (int)i * 40, t->q[i].text,
			   t->q[i].y + 2 + dy);
		TJ(l.ns == t->ns && fabs(t->sub[1] + dy - l.sub_y) < 0.01 &&
		           fabs(t->sub[3] - (l.ns * ui_styles[UI_LABEL].line + PASK_SUB_PAD_B)) < 0.01,
		   "the sizes in %u lines at %d; Edge's %u at %.2f", l.ns, l.sub_y, t->ns, t->sub[1] + dy);
		for (unsigned i = 0; i < l.ns && i < t->ns; i++)
			TJ(!strcmp(l.sl[i], t->sl[i].text) && fabs(t->sl[i].y + 1 + dy - (l.sub_y + (int)i * 36)) < 0.01,
			   "sizes line %u \"%s\"; Edge's \"%s\" %.2f", i, l.sl[i], t->sl[i].text, t->sl[i].y + 1 + dy);
		TJ(a.n == t->nrow, "%u rows; Edge's %u", a.n, t->nrow);
		const struct set_pos sp = set_pos();
		for (unsigned i = 0; i < a.n && i < t->nrow; i++) {
			const struct ta_row *r = &t->row[i];
			const int y = l.row_y + (int)i * (sp.row_h + PASK_GAP);
			const char *kind = i == t->sel ? "focused" : a.row[i].off ? "off" : "rest";
			char el[64], ev[64];
			ta_fat(r->label.text, el, sizeof el);
			ta_fat(r->value.text, ev, sizeof ev);
			TJ(!strcmp(a.row[i].label, el) && !strcmp(r->kind, kind) && fabs(r->y + dy - y) < 0.01 &&
			           fabs(r->x - PASK_X) < 0.01 && fabs(r->w - PASK_W) < 0.01 && fabs(r->h - sp.row_h) < 0.01 &&
			           fabs(r->label.x - (PASK_X + SET_ROW_PAD_X)) < 0.01,
			   "row %u \"%s\" (%s) at %d; Edge's \"%s\" (%s) %.2f", i, a.row[i].label, kind, y, r->label.text, r->kind,
			   r->y + dy);
			TJ(r->has_value == (a.row[i].value[0] != 0) &&
			           (!r->has_value || (!strcmp(a.row[i].value, ev) &&
			                              fabs(r->value.x + r->value.unk - (PASK_X + PASK_W - SET_ROW_PAD_X)) <= 1.0)),
			   "row %u's value \"%s\"; Edge's \"%s\"", i, a.row[i].value, r->value.text);
		}
		const unsigned hs = t->sel < a.n ? t->sel : 0;
		TJ(!strcmp(t->hint.text, a.row[hs].hint), "the hint \"%s\"; Edge's \"%s\"", a.row[hs].hint, t->hint.text);
	}
#undef TJ
	if (judged)
		*judged += n;
	return bad;
}

/* stlist-1920.txt (measure.ps1 -Script stlist.mjs): Storage's rows with their chevrons, then four storages' titles. */
#define SL_STATES 5
#define SL_ROWS   12
struct sl_row { double x, y, w, h, chev[4]; bool chev_on; char kind[12]; struct st_text label, value; };
struct sl_state {
	char name[32], store[48], sname[32];
	unsigned ro, sel, ntitle, nrow, nhead, nnote, nfact;
	double tsize[SL_ROWS]; char tname[SL_ROWS][128];
	struct st_text sq; bool has_sq;
	struct sl_row row[SL_ROWS];
	struct st_text head[4], note[8], label[2], value[2];
	double vis_y, cover[4]; bool has_cover;
};
static int sl_parse(char *txt, struct sl_state *ts)
{
	int k = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "state ", 6) && k + 1 < SL_STATES) {
			memset(&ts[++k], 0, sizeof ts[k]);
			snprintf(ts[k].name, sizeof ts[k].name, "%.31s", line + 6);
			const char *sl = strstr(line, " sel ");
			if (sl)
				ts[k].sel = (unsigned)atoi(sl + 5);
			continue;
		}
		if (k < 0)
			continue;
		struct sl_state *t = &ts[k];
		if (!strncmp(line, "input store ", 12)) {
			const char *a = strchr(line, '"'), *b = a ? strchr(a + 1, '"') : NULL;
			if (a && b) {
				snprintf(t->store, sizeof t->store, "%.*s", (int)(b - a - 1), a + 1);
				const char *c = strchr(b + 1, '"'), *d = c ? strchr(c + 1, '"') : NULL;
				if (c && d)
					snprintf(t->sname, sizeof t->sname, "%.*s", (int)(d - c - 1), c + 1);
				const char *r = strstr(line, " ro ");
				if (r)
					t->ro = (unsigned)atoi(r + 4);
			}
		} else if (!strncmp(line, "input title ", 12) && t->ntitle < SL_ROWS) {
			sscanf(line + 12, "%lf", &t->tsize[t->ntitle]);
			quoted(line, t->tname[t->ntitle], sizeof t->tname[0]);
			t->ntitle++;
		} else if (!strncmp(line, "sq ", 3)) {
			const char *x = strstr(line, " text ");
			if (x) {
				st_text_of(x + 6, &t->sq);
				t->has_sq = true;
			}
		} else if (!strncmp(line, "row ", 4) && t->nrow < SL_ROWS) {
			struct sl_row *r = &t->row[t->nrow];
			unsigned i;
			if (sscanf(line + 4, "%u %11s %lf %lf %lf %lf", &i, r->kind, &r->x, &r->y, &r->w, &r->h) != 6)
				continue;
			const char *a = strstr(line, " label "), *v = strstr(line, " value "), *c = strstr(line, " chevron ");
			if (a)
				st_text_of(a + 7, &r->label);
			if (v && strncmp(v + 7, "none", 4))
				st_text_of(v + 7, &r->value);
			if (c && strncmp(c + 9, "none", 4)) {
				sscanf(c + 9, "%lf %lf %lf %lf", &r->chev[0], &r->chev[1], &r->chev[2], &r->chev[3]);
				r->chev_on = true;
			}
			t->nrow++;
		} else if (!strncmp(line, "head ", 5) && t->nhead < 4)
			st_text_of(line + 5, &t->head[t->nhead++]);
		else if (!strncmp(line, "note ", 5) && t->nnote < 8)
			st_text_of(line + 5, &t->note[t->nnote++]);
		else if (!strncmp(line, "vis ", 4))
			sscanf(line + 4, "%*f %lf", &t->vis_y);
		else if (!strncmp(line, "cover ", 6)) {
			sscanf(line + 6, "%lf %lf %lf %lf", &t->cover[0], &t->cover[1], &t->cover[2], &t->cover[3]);
			t->has_cover = true;
		} else if (!strncmp(line, "fact ", 5) && t->nfact < 2) {
			char *a = strstr(line, " label "), *v = strstr(line, "\" value ");
			if (a && v) {
				st_text_of(a + 7, &t->label[t->nfact]);
				st_text_of(v + 8, &t->value[t->nfact]);
				t->nfact++;
			}
		}
	}
	return k + 1;
}

/* One state against Edge's boxes (dy added to Edge's, the control; reverse: the titles given in the reverse of
 * Edge's order, the order then the launcher's own, the control). A Body text's line box is its Range's top + 2 (a 43 px
 * Range in a 40 px line, as the rows' labels), a Label's + 1; a right-aligned text's right edge is its Range's left +
 * its unkerned width, within 1 px. */
static int sl_judge(const struct ui_font *f, const struct sl_state *t, double dy, bool reverse, int *judged, bool say)
{
	int bad = 0, n = 0;
#define LJ(cond, ...) do { n++; if (!(cond)) { bad++; if (say) { printf("FAIL: storage list %s: ", t->name); printf(__VA_ARGS__); printf("\n"); } } } while (0)
	const struct set_pos p = set_pos();
	if (!strcmp(t->name, "rows")) {
		for (unsigned i = 0; i < t->nrow; i++) {
			const struct sl_row *r = &t->row[i];
			const int y = set_row_y(i), right = SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X - PS_CHEV_R_PX - SET_CHEV_GAP;
			LJ(fabs(r->y + dy - y) < 0.01 && r->chev_on && fabs(r->chev[0] - (SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X - PS_CHEV_R_PX)) < 0.01 &&
			           fabs(r->chev[1] + dy - (y + (p.row_h - PS_CHEV_R_PX) / 2)) < 0.01 && fabs(r->chev[2] - PS_CHEV_R_PX) < 0.01 &&
			           fabs(r->value.x + r->value.unk - right) <= 1.0,
			   "row %u: at %d, the chevron at %d %d, the value's right %d; Edge's %.2f, %.2f %.2f, %.2f", i, y,
			   SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X - PS_CHEV_R_PX, y + (p.row_h - PS_CHEV_R_PX) / 2, right, r->y + dy,
			   r->chev[0], r->chev[1] + dy, r->value.x + r->value.unk);
		}
		if (judged)
			*judged += n;
		return bad;
	}
	/* the list: the games by hand from the inputs (bytes: GB x 10^9), on storage 0, in Edge's order or its reverse */
	static struct settings S;
	memset(&S, 0, sizeof S);
	for (unsigned i = 0; i < t->ntitle; i++) {
		const unsigned j = reverse ? t->ntitle - 1 - i : i;
		struct set_game *gm = &S.game[S.ngames++];
		snprintf(gm->name, sizeof gm->name, "%s", t->tname[j]);
		gm->state = SET_SIZE_DONE;
		gm->size = (unsigned long long)llround(t->tsize[j] * 1e9);
		gm->slot = -1;
	}
	set_list_build(&S, 0, 0);
	LJ(S.nord[0] == t->ntitle, "%u titles listed, Edge's %u", S.nord[0], t->ntitle);
	for (unsigned i = 0; i < S.nord[0] && i < t->nrow; i++) {
		const struct set_game *gm = &S.game[S.ord[0][i]];
		char v[16];
		set_gb_short(gm->size, v, sizeof v);
		const int y = set_list_row_y(i, set_list_scroll(t->sel));
		LJ(!strcmp(gm->name, t->row[i].label.text) && !strcmp(v, t->row[i].value.text) && fabs(t->row[i].y + dy - y) < 0.01 &&
		           fabs(t->row[i].value.x + t->row[i].value.unk - (SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X)) <= 1.0 &&
		           !t->row[i].chev_on && !strcmp(t->row[i].kind, i == t->sel ? "focused" : "rest"),
		   "row %u: \"%s\" \"%s\" at %d; Edge's \"%s\" \"%s\" at %.2f (%s)", i, gm->name, v, y, t->row[i].label.text,
		   t->row[i].value.text, t->row[i].y + dy, t->row[i].kind);
	}
	if (!t->ntitle)
		LJ(t->nrow == 1 && !strcmp(t->row[0].kind, "off") && !strcmp(t->row[0].label.text, "No titles on this storage") &&
		           fabs(t->row[0].y + dy - set_list_row_y(0, 0)) < 0.01,
		   "the empty list's row: Edge's %u rows, \"%s\" (%s)", t->nrow, t->nrow ? t->row[0].label.text : "", t->nrow ? t->row[0].kind : "");
	LJ(t->has_sq && !strcmp(t->sq.text, t->store) && fabs(t->sq.y + 2 + dy - (SET_ROWS_Y + SET_SQ_PAD_TOP)) < 0.01 &&
	           fabs(t->sq.x - (SET_ROWS_X + SET_ROW_PAD_X)) < 0.01,
	   "the storage's line at %d; Edge's \"%s\" at %.2f", SET_ROWS_Y + SET_SQ_PAD_TOP, t->sq.text, t->sq.y + 2 + dy);
	/* the panel */
	const struct set_game *gm = S.nord[0] ? &S.game[S.ord[0][t->sel < S.nord[0] ? t->sel : 0]] : NULL;
	char head[4][200], lines[SET_NOTE_LINES][200];
	const unsigned nh = notice_wrap(f, UI_TITLE, gm ? gm->name : t->store, p.note_w, head, 4);
	LJ(nh == t->nhead, "the heading in %u lines, Edge's %u", nh, t->nhead);
	for (unsigned i = 0; i < nh && i < t->nhead; i++)
		LJ(!strcmp(head[i], t->head[i].text) && fabs(t->head[i].y + 2 + dy - (p.title_top + (int)i * 40)) < 0.01,
		   "heading line %u \"%s\" at %d; Edge's \"%s\" at %.2f", i, head[i], p.title_top + (int)i * 40, t->head[i].text,
		   t->head[i].y + 2 + dy);
	const char *note = set_list_note(t->ro != 0, !gm);
	const unsigned nl = notice_wrap(f, UI_LABEL, note, p.note_w, lines, SET_NOTE_LINES);
	struct set_list_lay ll;
	set_list_layout(nh, nl, 192, &ll);
	LJ(nl == t->nnote, "the note in %u lines, Edge's %u", nl, t->nnote);
	for (unsigned i = 0; i < nl && i < t->nnote; i++)
		LJ(!strcmp(lines[i], t->note[i].text) && fabs(t->note[i].y + 1 + dy - (ll.note_top + (int)i * 36)) < 0.01,
		   "note line %u \"%s\" at %d; Edge's \"%s\" at %.2f", i, lines[i], ll.note_top + (int)i * 36, t->note[i].text,
		   t->note[i].y + 1 + dy);
	LJ(fabs(ll.vis_y - (t->vis_y + dy)) < 0.01, "the drawing at %d, Edge's %.2f", ll.vis_y, t->vis_y + dy);
	if (gm) {
		LJ(t->has_cover && fabs(t->cover[0] - p.text_x) < 0.01 && fabs(t->cover[1] + dy - ll.vis_y) < 0.01 &&
		           fabs(t->cover[2] - 192) < 0.01 && fabs(t->cover[3] - 192) < 0.01 && lib_geom_for(1080).store == 192,
		   "the cover at %d %d, 192 (the card %u); Edge's %.2f %.2f %.2f %.2f", p.text_x, ll.vis_y, lib_geom_for(1080).store,
		   t->cover[0], t->cover[1] + dy, t->cover[2], t->cover[3]);
		char v[16];
		set_gb_short(gm->size, v, sizeof v);
		const char *fk[2] = { "Size", "Plays from" }, *fv[2] = { v, t->sname };
		for (unsigned i = 0; i < 2 && i < t->nfact; i++)
			LJ(!strcmp(fk[i], t->label[i].text) && !strcmp(fv[i], t->value[i].text) &&
			           fabs(ll.fact_top[i] - (t->label[i].y + 1 + dy)) < 0.01 &&
			           fabs(t->value[i].x + t->value[i].unk - (p.text_x + p.note_w)) <= 1.0,
			   "fact %u \"%s\" \"%s\" at %d; Edge's \"%s\" \"%s\" at %.2f", i, fk[i], fv[i], ll.fact_top[i], t->label[i].text,
			   t->value[i].text, t->label[i].y + 1 + dy);
	} else
		LJ(!t->has_cover && !t->nfact, "an empty storage draws nothing; Edge's cover %d facts %u", t->has_cover, t->nfact);
#undef LJ
	if (judged)
		*judged += n;
	return bad;
}

/* spw-1920.txt (measure.ps1 -Script spw.mjs): Settings > Power, its rows, its question and the line once sent
 * (section 36). */
#define SP_STATES 12
struct sp_state {
	char name[40], cat[12], cat_name[32], src[20], ok[32];
	unsigned nq, nrow, nhead, nnote;
	bool has_sq, back, has_ok;
	struct st_text ql[SET_PW_Q_LINES], head[4], note[8], srct;
	struct sl_row row[POWER_ASK_ROWS];
};
static int sp_parse(char *txt, struct sp_state *ts)
{
	int k = -1;
	for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "state ", 6)) {
			if (++k >= SP_STATES)
				return k + 1;
			memset(&ts[k], 0, sizeof ts[k]);
			snprintf(ts[k].name, sizeof ts[k].name, "%.39s", line + 6);
			continue;
		}
		if (k < 0)
			continue;
		struct sp_state *t = &ts[k];
		int b = 0;
		if (sscanf(line, "cat %11s \"%31[^\"]\"", t->cat, t->cat_name) == 2)
			continue;
		if (!strncmp(line, "sq ", 3))
			t->has_sq = true;
		else if (!strncmp(line, "sqline ", 7) && t->nq < SET_PW_Q_LINES)
			st_text_of(line + 7, &t->ql[t->nq++]);
		else if (!strncmp(line, "row ", 4) && t->nrow < POWER_ASK_ROWS) {
			struct sl_row *r = &t->row[t->nrow];
			unsigned i;
			if (sscanf(line + 4, "%u %11s %lf %lf %lf %lf", &i, r->kind, &r->x, &r->y, &r->w, &r->h) != 6)
				continue;
			const char *a = strstr(line, " label "), *v = strstr(line, " value "), *c = strstr(line, " chevron ");
			if (a)
				st_text_of(a + 7, &r->label);
			if (v && strncmp(v + 7, "none", 4))
				st_text_of(v + 7, &r->value);
			if (c && strncmp(c + 9, "none", 4)) {
				sscanf(c + 9, "%lf %lf %lf %lf", &r->chev[0], &r->chev[1], &r->chev[2], &r->chev[3]);
				r->chev_on = true;
			}
			t->nrow++;
		} else if (!strncmp(line, "head ", 5) && t->nhead < 4)
			st_text_of(line + 5, &t->head[t->nhead++]);
		else if (!strncmp(line, "note ", 5) && t->nnote < 8)
			st_text_of(line + 5, &t->note[t->nnote++]);
		else if (sscanf(line, "src %19s %n", t->src, &b) == 1 && b)
			st_text_of(line + b, &t->srct);
		else if (!strncmp(line, "hints ", 6)) {
			const char *bk = strstr(line, " back "), *ok = strstr(line, " ok ");
			t->back = bk && bk[6] == '1';
			t->has_ok = ok && ok[4] == '"';
			if (t->has_ok)
				quoted(ok, t->ok, sizeof t->ok);
		}
	}
	return k + 1;
}

/* The launcher's state for a measured state's name: Settings on its Power category; can: the settings built where
 * the system can be signalled, off: where it cannot. */
static bool sp_state_of(const char *name, const struct settings *can, const struct settings *off, struct state *s)
{
	*s = (struct state){ .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pwr_can = true,
	                     .move_e = 1.0f, .set = can, .scat = can->power_cat, .srows = true };
	snprintf(s->clock, sizeof s->clock, "21:40");
	if (!strcmp(name, "rail")) {
		s->srows = false;
		return true;
	}
	if (!strcmp(name, "rows 0"))
		return true;
	if (!strcmp(name, "rows 1")) {
		s->srow = 1;
		return true;
	}
	if (!strcmp(name, "off")) {
		s->set = off;
		s->pwr_can = false;
		s->srows = false;
		return true;
	}
	const bool ask = !strncmp(name, "ask ", 4), sent = !strncmp(name, "sent ", 5);
	if (!ask && !sent)
		return false;
	s->spw.at = ask ? POWER_ASK : POWER_SENT;
	s->spw.act = strstr(name, "restart") ? POWER_RESTART : POWER_OFF;
	s->spw.sel = sent || strstr(name, "sel 1") ? 1 : 0;
	s->srow = s->spw.act;
	if (strstr(name, " open"))
		s->open = 0;
	return true;
}

/* A measured state against the launcher's layout for state s, and (dy 0) its scene; dy: added to every Edge y (the
 * control's 8). A Title or Body text's line box is its Range's top + 2 (a 43 px Range in a 40 px line), a Label's
 * + 1; a right-aligned text's right edge is its Range's left + its unkerned width, within 1 px. Returns the checks
 * failed. */
static int sp_judge(const struct pw_ctx *c, const struct sp_state *t, const struct state *s, double dy, int *judged,
                    bool loud)
{
	int bad = 0;
#define SJ(cond, ...) do { if (judged) (*judged)++; if (!(cond)) { bad++; if (loud) { printf("FAIL: Settings > Power, %s: ", t->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
#define SN(a, b) (fabs((double)(a) - (double)(b)) < 0.01)
	const struct ui_font *f = c->f;
	const struct settings *st = s->set;
	const struct set_cat *cat = &st->cat[s->scat];
	const struct set_pos p = set_pos();
	const bool rows = s->srows, asking = rows && s->spw.at != POWER_CLOSED, off = !s->pwr_can;
	const char *open = s->open >= 0 && (unsigned)s->open < c->nt ? c->t[s->open].name : NULL;
	const int lx = SET_ROWS_X + SET_ROW_PAD_X, right = SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X;
	SJ(!strcmp(t->cat, rows ? "current" : "focused") && !strcmp(t->cat_name, cat->name) && s->scat == st->ncat - 1,
	   "the category \"%s\" %s, the rail's last; Edge's \"%s\" %s", cat->name, rows ? "current" : "focused", t->cat_name,
	   t->cat);
	static struct set_pw_lay pl;
	memset(&pl, 0, sizeof pl);
	if (asking) {
		set_pw_layout(f, &s->spw, open, 1080, &pl);
		SJ(t->has_sq && pl.nq == t->nq, "the question in %u lines; Edge's in %u", pl.nq, t->nq);
		for (unsigned k = 0; k < pl.nq && k < t->nq; k++)
			SJ(!strcmp(pl.ql[k], t->ql[k].text) && SN(t->ql[k].x, lx) && SN(t->ql[k].y + 2 + dy, pl.q_top + (int)k * 40),
			   "the question's line %u \"%s\" at %d %d; Edge's \"%s\" at %.2f %.2f", k, pl.ql[k], lx, pl.q_top + (int)k * 40,
			   t->ql[k].text, t->ql[k].x, t->ql[k].y + 2 + dy);
		SJ(pl.nrow == t->nrow, "%u answers; Edge's %u rows", pl.nrow, t->nrow);
		for (unsigned k = 0; k < pl.nrow && k < t->nrow; k++) {
			const struct sl_row *r = &t->row[k];
			const char *mode = k == s->spw.sel ? "focused" : "rest";
			SJ(SN(r->x, SET_ROWS_X) && SN(r->y + dy, pl.row_y[k]) && SN(r->w, SET_ROW_W) && SN(r->h, p.row_h) &&
			   !strcmp(r->label.text, pl.lab[k]) && SN(r->label.x, lx) && SN(r->label.y + 2 + dy, pl.row_y[k] + SET_ROW_PAD_Y) &&
			   !strcmp(r->kind, mode) && !r->chev_on && !r->value.text[0],
			   "answer %u \"%s\" %s at %d; Edge's \"%s\" %s at %.2f, value \"%s\", chevron %d", k, pl.lab[k], mode, pl.row_y[k],
			   r->label.text, r->kind, r->y + dy, r->value.text, r->chev_on);
		}
	} else {
		SJ(!t->has_sq && t->nrow == cat->n && cat->n == POWER_NACTS, "%u rows and no question; Edge's %u rows, question %d",
		   cat->n, t->nrow, t->has_sq);
		for (unsigned i = 0; i < cat->n && i < t->nrow; i++) {
			const struct sl_row *r = &t->row[i];
			const int y = set_row_y(i);
			const char *mode = off ? "off" : rows && i == s->srow ? "focused" : "rest";
			SJ(SN(r->x, SET_ROWS_X) && SN(r->y + dy, y) && SN(r->w, SET_ROW_W) && SN(r->h, p.row_h) &&
			   !strcmp(r->label.text, cat->row[i].label) && !strcmp(cat->row[i].label, power_label[i]) && SN(r->label.x, lx) &&
			   SN(r->label.y + 2 + dy, y + SET_ROW_PAD_Y) && !strcmp(r->kind, mode) && !strcmp(r->value.text, cat->row[i].value),
			   "row %u \"%s\" = \"%s\" %s at %d; Edge's \"%s\" = \"%s\" %s at %.2f", i, cat->row[i].label, cat->row[i].value, mode,
			   y, r->label.text, r->value.text, r->kind, r->y + dy);
			if (off)
				SJ(!r->chev_on && !strcmp(r->value.text, POWER_NOT_HERE) && fabs(r->value.x + r->value.unk - right) <= 1.0,
				   "row %u off: \"%s\" ending at %d, no chevron; Edge's \"%s\" at %.2f, chevron %d", i, POWER_NOT_HERE, right,
				   r->value.text, r->value.x + r->value.unk, r->chev_on);
			else
				SJ(r->chev_on && SN(r->chev[0], right - PS_CHEV_R_PX) && SN(r->chev[1] + dy, y + (p.row_h - PS_CHEV_R_PX) / 2) &&
				   SN(r->chev[2], PS_CHEV_R_PX),
				   "row %u's chevron at %d %d; Edge's %d at %.2f %.2f", i, right - PS_CHEV_R_PX, y + (p.row_h - PS_CHEV_R_PX) / 2,
				   r->chev_on, r->chev[0], r->chev[1] + dy);
		}
	}
	/* the panel: the focused row's (on the rail the first), or the question's focused answer's */
	const struct set_row *fr = &cat->row[rows && s->srow < cat->n ? s->srow : 0];
	char head[4][200], lines[SET_NOTE_LINES][200];
	const unsigned nh = notice_wrap(f, UI_TITLE, asking ? pl.head : fr->label, p.note_w, head, 4);
	const unsigned nl = notice_wrap(f, UI_LABEL, asking ? pl.note : fr->note, p.note_w, lines, SET_NOTE_LINES);
	struct set_list_lay ll;
	set_list_layout(nh, nl, 0, &ll);
	SJ(nh == t->nhead && nl == t->nnote, "the heading in %u lines and the note in %u; Edge's %u and %u", nh, nl, t->nhead,
	   t->nnote);
	for (unsigned i = 0; i < nh && i < t->nhead; i++)
		SJ(!strcmp(head[i], t->head[i].text) && SN(t->head[i].x, p.text_x) && SN(t->head[i].y + 2 + dy, p.title_top + (int)i * 40),
		   "heading line %u \"%s\" at %d; Edge's \"%s\" at %.2f", i, head[i], p.title_top + (int)i * 40, t->head[i].text,
		   t->head[i].y + 2 + dy);
	for (unsigned i = 0; i < nl && i < t->nnote; i++)
		SJ(!strcmp(lines[i], t->note[i].text) && SN(t->note[i].x, p.text_x) && SN(t->note[i].y + 1 + dy, ll.note_top + (int)i * 36),
		   "note line %u \"%s\" at %d; Edge's \"%s\" at %.2f", i, lines[i], ll.note_top + (int)i * 36, t->note[i].text,
		   t->note[i].y + 1 + dy);
	SJ(fr->src == SET_SRC_SYSTEM && !strcmp(t->src, "src-system") && !strcmp(t->srct.text, set_src_text[SET_SRC_SYSTEM]) &&
	   SN(t->srct.x, p.src_x) && SN(t->srct.y + 1 + dy, p.src_top),
	   "the source \"%s\" at %d %d; Edge's %s \"%s\" at %.2f %.2f", set_src_text[SET_SRC_SYSTEM], p.src_x, p.src_top, t->src,
	   t->srct.text, t->srct.x, t->srct.y + 1 + dy);
	/* the hints: Back but once sent; ok with "Select" on the rail and the rows, the focused answer's word on the
	 * question, none where the rows are off or once sent */
	const bool sent = asking && s->spw.at == POWER_SENT;
	const char *okw = sent || off ? NULL : asking ? pl.lab[s->spw.sel < POWER_ASK_ROWS ? s->spw.sel : 0] : "Select";
	SJ(t->back == !sent && t->has_ok == (okw != NULL) && (!okw || !strcmp(okw, t->ok)),
	   "the hints: Back %d, ok \"%s\"; Edge's Back %d, ok \"%s\"", !sent, okw ? okw : "(none)", t->back,
	   t->has_ok ? t->ok : "(none)");
	if (dy != 0) {
#undef SJ
#undef SN
		return bad;
	}
#define SJ(cond, ...) do { if (judged) (*judged)++; if (!(cond)) { bad++; if (loud) { printf("FAIL: Settings > Power, %s: ", t->name); \
	printf(__VA_ARGS__); printf("\n"); } } } while (0)
	/* the scene at 1920 x 1080: each text of the layout at its pen, the rows not drawn under the question, the hint
	 * row's verbs where hint_row puts them */
	static struct ui_quad q[3][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
	scene(&L, f, c->g, 1920, 1080, c->t, c->nt, s, &ui_themes[UI_AURORA]);
	int miss = 0, extra = 0;
	for (unsigned k = 0; k < pl.nq; k++)
		miss += !has_text(&L.over, f, UI_TITLE, lx, ui_baseline(f, UI_TITLE, pl.q_top + (int)k * 40), pl.ql[k]);
	for (unsigned k = 0; k < pl.nrow; k++)
		miss += !has_text(&L.over, f, UI_BODY, lx, ui_baseline(f, UI_BODY, pl.row_y[k] + SET_ROW_PAD_Y), pl.lab[k]);
	for (unsigned i = 0; i < cat->n; i++) {
		const int base = ui_baseline(f, UI_BODY, set_row_y(i) + SET_ROW_PAD_Y);
		const bool there = has_text(&L.over, f, UI_BODY, lx, base, cat->row[i].label);
		if (asking)
			extra += there;
		else
			miss += !there || (off && !has_text(&L.over, f, UI_BODY, right - ui_text_width(f, UI_BODY, POWER_NOT_HERE), base,
			                                    POWER_NOT_HERE));
	}
	for (unsigned i = 0; i < nh; i++)
		miss += !has_text(&L.over, f, UI_TITLE, p.text_x, ui_baseline(f, UI_TITLE, p.title_top + (int)i * 40), head[i]);
	for (unsigned i = 0; i < nl; i++)
		miss += !has_text(&L.over, f, UI_LABEL, p.text_x, ui_baseline(f, UI_LABEL, ll.note_top + (int)i * 36), lines[i]);
	miss += !has_text(&L.over, f, UI_LABEL, p.src_x, ui_baseline(f, UI_LABEL, p.src_top), set_src_text[SET_SRC_SYSTEM]);
	SJ(!miss && !extra && !L.under.overflow && !L.img.overflow && !L.over.overflow,
	   "the scene: %d of the layout's texts not at their pens, %d of the rows drawn under the question", miss, extra);
	/* the hint row as Edge has it; once sent neither Back's place alone nor beside a verb holds a "Back" */
	const struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, okw ? okw : "Select" } };
	const unsigned nhint = sent ? 0 : okw ? 2 : 1;
	struct hint_pos hp[2];
	int hbad = 0;
	if (nhint) {
		hint_row(f, hs, nhint, hp);
		for (unsigned i = 0; i < nhint; i++)
			hbad += !has_text(&L.over, f, UI_LABEL, hp[i].verb_x, hint_base(f), hs[i].verb);
	}
	for (unsigned n = nhint + 1; n <= 2; n++) {     /* a longer row is not there */
		hint_row(f, hs, n, hp);
		hbad += has_text(&L.over, f, UI_LABEL, hp[0].verb_x, hint_base(f), hs[0].verb) &&
		        (n < 2 || has_text(&L.over, f, UI_LABEL, hp[1].verb_x, hint_base(f), hs[1].verb));
	}
	SJ(!hbad, "the scene's hint row: %d wrong (%u hints wanted, ok \"%s\")", hbad, nhint, okw ? okw : "(none)");
	const struct want_hint wants[2] = { { "Back", PROMPT_CIRCLE }, { okw ? okw : "Select", PROMPT_CROSS } };
	SJ(hints_ok(&L, f, c->g, 0, wants, nhint), "the scene's hints' shapes: the circle beside Back, the cross beside \"%s\"",
	   okw ? okw : "(none)");
#undef SJ
#undef SN
	return bad;
}

/* Settings > Power's navigation by hand, under launcher/power.h's control ctl (POWER_CTL_NONE: the rules as they
 * are): from the rail on Power right enters its rows; down; ok asks about Power off, the safe answer focused; the
 * shoulders and left / right do nothing under the question; ok (the safe answer) returns to the rows on Power off,
 * nothing sent; ok, back: the same; up, ok asks about Restart; down, down (the end), ok: NAV_POWER once with
 * Restart, the bar's own menu untouched; then nothing answers. Where the system cannot be signalled: right and ok
 * on the rail do not enter the rows, and ok on a row (the focus put there) asks nothing. Returns the steps wrong. */
static int sp_nav_bad(const struct settings *can, const struct settings *off, int ctl)
{
	int nb = 0;
	power_ctl = ctl;
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .set = can,
	                   .scat = can->power_cat, .pwr_can = true };
	nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_MOVED || !s.srows || s.srow != 0;
	nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.srow != 1;
	nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_NONE || s.srow != 1;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.spw.at != POWER_ASK || s.spw.act != POWER_OFF ||
	      s.spw.sel != 0;
	nb += ui_nav(&s, 2, 0, 0, 1, false, false) != NAV_NONE || ui_nav(&s, 2, 0, 0, -1, false, false) != NAV_NONE ||
	      ui_nav(&s, 2, -1, 0, 0, false, false) != NAV_NONE || ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_NONE ||
	      s.sec != SEC_SETTINGS || s.spw.at != POWER_ASK;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.spw.at != POWER_CLOSED || !s.srows || s.srow != 1 ||
	      s.zone != ZONE_CONTENT;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.spw.at != POWER_ASK;
	nb += ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_MOVED || s.spw.at != POWER_CLOSED || !s.srows || s.srow != 1;
	nb += ui_nav(&s, 2, 0, -1, 0, false, false) != NAV_MOVED || s.srow != 0;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.spw.at != POWER_ASK || s.spw.act != POWER_RESTART ||
	      s.spw.sel != 0;
	nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.spw.sel != 1;
	nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_NONE || s.spw.sel != 1;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_POWER || s.spw.at != POWER_SENT || s.spw.act != POWER_RESTART ||
	      s.pwr.at != POWER_CLOSED;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_NONE || ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_NONE ||
	      ui_nav(&s, 2, 0, -1, 0, false, false) != NAV_NONE || ui_nav(&s, 2, 0, 0, -1, false, false) != NAV_NONE ||
	      s.spw.at != POWER_SENT || s.sec != SEC_SETTINGS;
	struct state n = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .set = off,
	                   .scat = off->power_cat };
	nb += ui_nav(&n, 2, 1, 0, 0, false, false) != NAV_NONE || ui_nav(&n, 2, 0, 0, 0, false, true) != NAV_NONE || n.srows;
	n.srows = true;
	nb += ui_nav(&n, 2, 0, 0, 0, false, true) != NAV_NONE || n.spw.at != POWER_CLOSED;
	power_ctl = POWER_CTL_NONE;
	return nb;
}

/* ---- 37. The design grid on a screen narrower than 16:9 (layout.h ui_grid_h, ui_grid_ox, ui_grid_oy) ----
 * The launcher's screens in eight states (Home with one title: more cards run past the right edge, DESIGN.md "The
 * Edge Cuts the Row Rule"; the Library; Settings; the power menu; the bell's panel; the title page's Information
 * sheet; the banner; the launch screen), drawn by scene_boot on a W x H screen into L and top. */
#define FIT_NST 8
static const char *const fit_names[FIT_NST] = { "Home", "the Library", "Settings", "the power menu",
                                                "the bell's panel", "the Information sheet", "the banner",
                                                "the launch screen" };
static bool fit_scene(struct layers *L, struct ui_list *top, const struct ui_font *f, unsigned k, unsigned W,
                      unsigned H)
{
	static struct sys_facts F;
	static struct settings S;
	static struct notif_store st;
	static struct nb_box b;
	static struct title t[3];
	memset(t, 0, sizeof t);
	for (unsigned i = 0; i < 3; i++) {
		snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
		t[i].tile = (int)(LIB_TILE_COVER + i);
	}
	memset(&F, 0, sizeof F);
	settings_build(&F, &S);
	notif_init(&st, NOTIF_DISPLAY_MS);
	(void)notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 0, NULL, notif_type_name(NOTIF_T_STORAGE), "A notification",
	                 1000000000ull);
	const struct lib_geom g = lib_geom_for(ui_grid_h(W, H));
	struct state s = { .marked = -1, .open = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .pad = true, .set = &S,
	                   .move_e = 1.0f, .pwr_can = true, .nstore = &st };
	snprintf(s.clock, sizeof s.clock, "21:40");
	unsigned nt = 3;
	switch (k) {
	case 0: nt = 1; break;
	case 1: s.sec = SEC_LIBRARY; break;
	case 2: s.sec = SEC_SETTINGS; break;
	case 3: nt = 1; s.zone = ZONE_BAR; s.pwr_on = true; s.pwr.at = POWER_MENU; break;
	case 4: nt = 1; s.zone = ZONE_BAR; s.bell_on = true; (void)ui_nav(&s, nt, 0, 0, 0, false, true); break;
	case 5: s.sec = SEC_LIBRARY; s.page = true; s.info = true; break;
	case 6:
		nt = 1;
		if (nb_layout_system(f, W, H, &st, t, nt, &b)) {
			s.nb = &b;
			s.nb_a = 2048u;
			s.nb_cue = true;
		}
		break;
	default: s.launch = 0; s.launch_a = 2048u; break;
	}
	L->under.n = L->img.n = L->over.n = L->back.n = top->n = 0;
	L->under.overflow = L->img.overflow = L->over.overflow = L->back.overflow = top->overflow = false;
	scene_boot(L, top, f, &g, W, H, t, nt, &s, &ui_themes[UI_AURORA]);
	/* the state is the one named: the panel open, the banner up, the sheet open */
	return L->over.n && (k != 4 || s.nlp) && (k != 6 || s.nb) && (k != 5 || (s.page && s.info));
}
/* The quads of l outside the W x H screen (a clipped quad: its lines inside the clip); *x1 the rightmost edge */
static int fit_out(const struct ui_list *l, unsigned W, unsigned H, int *x1)
{
	int n = l->overflow;
	for (unsigned i = 0; i < l->n; i++) {
		const struct ui_quad *q = &l->q[i];
		const int y0 = q->clip && q->cy0 > q->y ? q->cy0 : q->y, y1 = q->clip && q->cy1 < q->y + q->h ? q->cy1 : q->y + q->h;
		if (y1 <= y0)
			continue;
		*x1 = q->x + q->w > *x1 ? q->x + q->w : *x1;
		n += q->x < 0 || q->x + q->w > (int)W || y0 < 0 || y1 > (int)H;
	}
	return n;
}
/* The Home menu over a title (home_menu_draw, 8-bit, over a layer cleared to transparent) on a W x H screen into px */
static void fit_menu(uint32_t *px, const struct ui_font *f, unsigned W, unsigned H)
{
	struct home_menu m;
	hm_init(&m, "Title A", 0);
	m.view = HM_MENU;
	struct canvas c = { .px8 = px, .pitch8 = W, .w = W, .h = H, .font = f };
	memset(px, 0, (size_t)W * H * 4);
	cv_text_reset(&c);
	(void)home_menu_draw(&c, &m, &ui_themes[UI_AURORA], 0);
}
/* A title's dialog on a W x H screen into px (8-bit, over a layer cleared to transparent): which 0 the message
 * dialog (msg_draw: from, a three-line text, Yes / No), 1 the save dialog's list (save_draw: 20 saves, the 12th
 * focused, so the list scrolls and the panel shows it) */
static void fit_dialog(uint32_t *px, const struct ui_font *f, unsigned W, unsigned H, unsigned which)
{
	static struct dlg_host h;
	static struct save_info si[ARIEL_DIALOG_SAVES_MAX];
	struct canvas c = { .px8 = px, .pitch8 = W, .w = W, .h = H, .font = f };
	memset(px, 0, (size_t)W * H * 4);
	cv_text_reset(&c);
	dlg_host_init(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);
	h.seen = h.cur = 2;
	h.up = true;
	if (!which) {
		static const char text[] = "Overwrite the saved data?\nThe progress since the last save is lost. This "
		                           "cannot be undone once the new data is written.";
		h.kind = ARIEL_DLG_KIND_MESSAGE;
		h.mode = ARIEL_MSG_MODE_USER;
		h.button_type = ARIEL_MSG_BUTTONS_YES_NO;
		memcpy(h.msg, text, sizeof text - 1);
		h.msg_len = sizeof text - 1;
		dlg_host_buttons_(&h);
		const struct msg_view v = { "Title A \xc2\xb7 message", false, 0 };
		(void)msg_draw(&c, &h, &v, &ui_themes[UI_AURORA], 0);
		return;
	}
	h.kind = ARIEL_DLG_KIND_SAVE;
	h.mode = ARIEL_SAVE_MODE_LIST;
	h.user = 0x10000003;
	h.save_count = 20;
	memset(si, 0, sizeof si);
	for (unsigned i = 0; i < 20; i++) {
		snprintf(h.save_names[i], sizeof h.save_names[i], "SAVE%04u", 20 - i);
		si[i].has = true;
		snprintf(si[i].p.title, sizeof si[i].p.title, "Save point %u", 20 - i);
		snprintf(si[i].p.sub_title, sizeof si[i].p.sub_title, "Chapter %u", (21 - i) / 2);
		snprintf(si[i].p.detail, sizeof si[i].p.detail, "Level %u", 20 - i);
		si[i].p.mtime = 1794944400 - (int64_t)i * 86400;
	}
	dlg_host_save_rows_(&h);
	h.save_focus = 11;
	struct save_view v = { "Title A \xc2\xb7 saved data", false, 0, 0 };
	(void)save_draw(&c, &h, &v, si, &ui_themes[UI_AURORA], 0);
}
/* On W x H, narrower than 16:9: the message and save dialogs the same as on the W x he screen of the grid alone
 * (he = ui_grid_h, the true grid even under the control), moved down by ui_grid_oy, the veil over both bands, and
 * every pixel off the veil inside the grid (ox .. ox + gw, oy .. oy + he). Returns the failures. */
static int fit_dlg_bad(const struct ui_font *f, unsigned W, unsigned H, bool loud)
{
	static const char *const nm[2] = { "the message dialog", "the save dialog's list" };
	const unsigned ctl = ui_grid_ctl;
	ui_grid_ctl = 0;
	const unsigned he = ui_grid_h(W, H);
	const int ox = ui_grid_ox(W, H), oy = ui_grid_oy(W, H), gw = (int)((long)UI_GRID_W * he / UI_GRID_H);
	uint32_t *a = malloc((size_t)W * H * 4), *b = malloc((size_t)W * he * 4);
	int bad = 0;
	for (unsigned d = 0; a && b && d < 2; d++) {
		ui_grid_ctl = 0;
		fit_dialog(b, f, W, he, d);
		ui_grid_ctl = ctl;
		fit_dialog(a, f, W, H, d);
		ui_grid_ctl = 0;
		const uint32_t veil = b[0];
		long diff = 0;
		int x0 = (int)W, x1 = -1, y0 = (int)H, y1 = -1;
		for (unsigned y = 0; y < H; y++)
			for (unsigned x = 0; x < W; x++) {
				const int gy = (int)y - oy;
				const uint32_t p = a[(size_t)y * W + x], want = gy >= 0 && gy < (int)he ? b[(size_t)gy * W + x] : veil;
				diff += p != want;
				if (p != veil) {
					x0 = (int)x < x0 ? (int)x : x0;
					x1 = (int)x > x1 ? (int)x : x1;
					y0 = (int)y < y0 ? (int)y : y0;
					y1 = (int)y > y1 ? (int)y : y1;
				}
			}
		const bool in = x1 >= 0 && x0 >= ox && x1 < ox + gw && y0 >= oy && y1 < oy + (int)he;
		if (diff || !in) {
			bad++;
			if (loud)
				printf("FAIL: fit %ux%u, %s: %ld pixels differ from the grid's alone (%ux%u) moved %d down; drawn "
				       "x %d..%d y %d..%d, the grid x %d..%d y %d..%d\n", W, H, nm[d], diff, W, he, oy, x0, x1, y0, y1,
				       ox, ox + gw - 1, oy, oy + (int)he - 1);
		}
	}
	ui_grid_ctl = ctl;
	if (!a || !b)
		bad++;
	free(a);
	free(b);
	return bad;
}
/* On W x H, narrower than 16:9 (loud: the failures printed): every quad of the eight states inside the screen, the
 * grid centred (its left and top bands within a line of the right and bottom ones), the OSK's panel and the Home menu
 * the same as on the W x he screen of the grid alone (he = ui_grid_h), moved down by ui_grid_oy, the menu's veil over
 * both bands. Returns the failures. */
static int fit_bad(const struct ui_font *f, unsigned W, unsigned H, bool loud)
{
	static struct ui_quad q[5][16384];
	struct layers L = { { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                    { q[3], 0, 16384, false, 0, 0 } };
	struct ui_list top = { q[4], 0, 16384, false, 0, 0 };
	int bad = 0;
	const unsigned he = ui_grid_h(W, H);
	const int ox = ui_grid_ox(W, H), oy = ui_grid_oy(W, H), gw = (int)((long)UI_GRID_W * he / UI_GRID_H);
	if (abs((int)W - gw - 2 * ox) > 1 || abs((int)H - (int)he - 2 * oy) > 1 || gw > (int)W) {
		bad++;
		if (loud)
			printf("FAIL: fit %ux%u: the grid %d x %u at (%d, %d), not centred inside the screen\n", W, H, gw, he, ox, oy);
	}
	for (unsigned k = 0; k < FIT_NST; k++) {
		const bool ok = fit_scene(&L, &top, f, k, W, H);
		int x1 = 0;
		const int n = fit_out(&L.under, W, H, &x1) + fit_out(&L.img, W, H, &x1) + fit_out(&L.over, W, H, &x1) +
		              fit_out(&top, W, H, &x1);
		if (n || !ok) {
			bad++;
			if (loud)
				printf("FAIL: fit %ux%u, %s: %d quads outside the screen (the rightmost edge at %d)\n", W, H,
				       fit_names[k], n, x1);
		}
	}
	const struct oskd_rect r = oskd_rect(OSKD_FIELD, W, H, 0, 0), r0 = oskd_rect(OSKD_FIELD, W, he, 0, 0);
	if (r.x != r0.x || r.w != r0.w || r.h != r0.h || r.y != r0.y + oy || abs(2 * r.x + r.w - (int)W) > 1 ||
	    r.y + r.h > (int)H) {
		bad++;
		if (loud)
			printf("FAIL: fit %ux%u: the OSK's panel at (%d, %d) %d x %d, on the grid alone (%d, %d) %d x %d\n", W, H,
			       r.x, r.y, r.w, r.h, r0.x, r0.y, r0.w, r0.h);
	}
	uint32_t *a = malloc((size_t)W * H * 4), *b = malloc((size_t)W * he * 4);
	if (!a || !b) {
		free(a);
		free(b);
		return bad + 1;
	}
	fit_menu(a, f, W, H);
	fit_menu(b, f, W, he);
	const uint32_t veil = b[0];
	long diff = 0;
	for (unsigned y = 0; y < H; y++)
		for (unsigned x = 0; x < W; x++) {
			const int gy = (int)y - oy;
			const uint32_t want = gy >= 0 && gy < (int)he ? b[(size_t)gy * W + x] : veil;
			diff += a[(size_t)y * W + x] != want;
		}
	if (diff) {
		bad++;
		if (loud)
			printf("FAIL: fit %ux%u: the Home menu differs from the grid's alone (%ux%u) moved %d down: %ld pixels\n",
			       W, H, W, he, oy, diff);
	}
	free(a);
	free(b);
	return bad;
}
/* The grid's geometry (layout.h ui_grid_h, ui_grid_ox, ui_grid_oy) on screens 16:9 or wider, where the drawing is
 * meant to be what it was before the fit (the grid scaled by the height alone, centred across): he = h, no band top
 * or bottom, the side band the old formula's (w - floor(1920 h / 1080)) / 2. And on 1360 x 768, just narrower than
 * 16:9: he = floor(1360 * 1080 / 1920) = 765, the grid 1360 wide (ox 0), the bands 1 line on top and 2 below.
 * Returns the sizes that differ; loud prints them. */
static int fit_geom(bool loud)
{
	static const unsigned wide[][2] = { { 1280, 720 }, { 1366, 768 }, { 1920, 1080 }, { 2560, 1080 }, { 2560, 1440 },
	                                    { 3440, 1440 }, { 3840, 2160 } };
	int bad = 0;
	for (unsigned i = 0; i < sizeof wide / sizeof wide[0]; i++) {
		const unsigned w = wide[i][0], h = wide[i][1];
		const int ox = ((int)w - (int)(1920UL * h / 1080)) / 2;
		if (ui_grid_h(w, h) != h || ui_grid_oy(w, h) != 0 || ui_grid_ox(w, h) != ox) {
			bad++;
			if (loud)
				printf("FAIL: fit %ux%u: the grid %u lines tall, ox %d, oy %d (want %u, %d, 0)\n", w, h,
				       ui_grid_h(w, h), ui_grid_ox(w, h), ui_grid_oy(w, h), h, ox);
		}
	}
	if (ui_grid_h(1360, 768) != 765 || ui_grid_ox(1360, 768) != 0 || ui_grid_oy(1360, 768) != 1) {
		bad++;
		if (loud)
			printf("FAIL: fit 1360x768: the grid %u lines tall, ox %d, oy %d (want 765, 0, 1)\n",
			       ui_grid_h(1360, 768), ui_grid_ox(1360, 768), ui_grid_oy(1360, 768));
	}
	return bad;
}

int main(int argc, char **argv)
{
	size_t afn_len = 0;
	char err[256];
	char *afn = read_text("shell/font/ui.afn", &afn_len), *md = read_text("DESIGN.md", NULL);
	char *mt = read_text("shell/design/measure/home-1920.txt", NULL);
	if (!afn || !md || !mt) {
		fprintf(stderr, "[error] run from the repository root (shell/font/ui.afn, DESIGN.md, "
		                "shell/design/measure/home-1920.txt)\n");
		return 1;
	}
	struct ui_font f;
	if (ui_font_parse(&f, afn, afn_len, err, sizeof err) || ui_font_styles_ok(&f, err, sizeof err)) {
		fprintf(stderr, "[error] the table: %s\n", err);
		return 1;
	}
	mu_init();
	if (argc == 3 && !strcmp(argv[1], "--png"))
		return mu_previews(&f, argv[2]);
	static struct meas m;
	if (parse_meas(mt, &m)) {
		fprintf(stderr, "[error] home-1920.txt: no elements, advances or strings\n");
		return 1;
	}
	int seen = 0;

	/* 1. tokens */
	struct token tok[64];
	const int nt = parse_tokens(md, tok, 64);
	CHECK(nt >= 28, "DESIGN.md's colors: %d tokens parsed", nt);
	int checked = 0, bad = 0;
	for (int t = 0; t < UI_NTHEMES; t++)
		bad += check_theme(&ui_themes[t], theme_names[t], tok, nt, &checked, true);
	CHECK(!bad && checked == 26, "tokens: %d of %d differ", bad, checked);
	printf("tokens: %d roles of %d themes equal DESIGN.md's %d colour tokens\n", checked, UI_NTHEMES, nt);
	{
		struct ui_theme c = ui_themes[UI_AURORA];
		c.dim.rgb ^= 1;
		int ck = 0;
		const int s1 = check_theme(&c, theme_names[UI_AURORA], tok, nt, &ck, false) == 1;
		printf("control token-changed  %s\n", s1 ? "seen" : "NOT SEEN");
		seen += s1;
	}

	/* 2. advances */
	for (unsigned s = 0; s < UI_NSTYLES; s++) {
		int judged;
		double maxd;
		const int b = adv_beyond(&f, &m, s, s, &judged, &maxd, true);
		const struct afn_glyph *shy = ui_glyph(&f, s, 0xad);
		CHECK(!b && judged == 190, "%s: %d of %d advances beyond %.4f", ui_styles[s].name, b, judged, ADV_TOL);
		printf("advances %-8s %d glyphs, largest difference %.3f px (tolerance %.4f); U+00AD: table %d, "
		       "prototype %.3f (known)\n", ui_styles[s].name, judged, maxd, ADV_TOL, shy ? shy->advance : -1,
		       m.adv[s][0xad]);
	}
	{
		int bmin = 1 << 30;
		for (unsigned s = 0; s + 1 < UI_NSTYLES; s++) {
			int judged;
			double maxd;
			const int b = adv_beyond(&f, &m, s, s + 1, &judged, &maxd, false);
			if (b < bmin)
				bmin = b;
		}
		const int s2 = bmin > 0;
		printf("control next-style     %s (fewest glyphs beyond: %d of 190)\n", s2 ? "seen" : "NOT SEEN", bmin);
		seen += s2;
	}

	/* 3. strings */
	double kmax = 0;
	for (int i = 0; i < m.ns; i++) {
		const struct m_str *s = &m.s[i];
		int n = 0;
		for (const char *p = s->text; *p;) {
			ui_utf8_next(&p);
			n++;
		}
		const int ours = ui_text_width(&f, s->style, s->text);
		const double d = ours - s->nokern, k = s->nokern - s->kern;
		CHECK(fabs(d) <= n * ADV_TOL, "%s \"%s\": %d px, prototype %.2f unkerned (%d glyphs)", ui_styles[s->style].name,
		      s->text, ours, s->nokern, n);
		if (fabs(k) > fabs(kmax))
			kmax = k;
	}
	printf("strings: %d widths within n x %.4f of the unkerned prototype; kerning alone moves them by up to "
	       "%.2f px (not judged)\n", m.ns, ADV_TOL, kmax);

	/* 4. anchors */
	const struct home_text_pos p = home_text_pos(&f);
	const struct { const char *e; unsigned style; int top, base; } an[] = {
		{ "rowlabel", UI_BODY, UI_HOME_LABEL_Y, p.label_base },
		{ "name", UI_HEADLINE, UI_HOME_NAME_Y, p.name_base },
		{ "facts", UI_LABEL, UI_HOME_NAME_Y + (int)ui_styles[UI_HEADLINE].line + UI_HOME_META_GAP, p.facts_base },
		{ "hint", UI_LABEL, ui_centre_top(UI_LABEL, UI_HINT_Y, UI_PAD_PROMPT), p.hints_base },
	};
	double hint_tol = 0;
	int s7 = 0;
	int nohl = 0;
	for (unsigned i = 0; i < sizeof an / sizeof an[0]; i++) {
		const struct m_elem *e = find_elem(&m, an[i].e);
		CHECK(e, "home-1920.txt has no element %s", an[i].e);
		if (!e)
			continue;
		CHECK(e->size == ui_styles[an[i].style].px && e->weight == ui_styles[an[i].style].weight &&
		      e->line == ui_styles[an[i].style].line, "%s: the prototype's style %u/%u/%u is not %s", an[i].e,
		      e->size, e->weight, e->line, ui_styles[an[i].style].name);
		CHECK(fabs(e->top - an[i].top) < 0.01 && fabs(e->base - an[i].base) < 0.01,
		      "%s: top %d baseline %d, the prototype's %.3f %.3f", an[i].e, an[i].top, an[i].base, e->top, e->base);
		if (!strcmp(an[i].e, "hint")) {
			/* right-aligned: the verb's left edge moves with its width, so the tolerance is the strings' (4 glyphs
			 * x ADV_TOL) plus the prototype's kerning of the verb (its kerned width against the unkerned one) */
			double nokern = 0;
			for (const char *c = HOME_HINTS; *c; c++)
				nokern += m.adv[UI_LABEL][(unsigned char)*c];
			const double tol = 4 * ADV_TOL + fabs(e->w - nokern);
			CHECK(fabs(e->left - p.hints_x) <= tol, "hint: x %d, the prototype's %.3f (tolerance %.3f)", p.hints_x,
			      e->left, tol);
			hint_tol = tol;
		}
		printf("anchor %-8s %-8s top %4d baseline %4d (prototype %.0f, %.0f)\n", an[i].e, ui_styles[an[i].style].name,
		       an[i].top, an[i].base, e->top, e->base);
		nohl += fabs(e->base - (an[i].top + f.size[an[i].style]->ascent)) >= 0.01;
	}
	const int s3 = nohl > 0;
	printf("control no-half-leading %s (%d of %u baselines wrong)\n", s3 ? "seen" : "NOT SEEN", nohl,
	       (unsigned)(sizeof an / sizeof an[0]));
	seen += s3;
	{       /* the hint's prompt: its circle before the verb moves with the verb (its tolerance; the gap and the circle are
		 * whole pixels), the shape in it at a fixed place (.gb: the svg centred in the border's 46 px) */
		const struct m_box *bp = find_box(&m, "hintprompt"), *bs = find_box(&m, "hintshape");
		CHECK(bp && bs, "home-1920.txt has no box hintprompt or hintshape");
		if (bp && bs) {
			const double dx = bs->x - bp->x, dy = bs->y - bp->y;
			CHECK(fabs(bp->x - p.prompt_x) <= hint_tol && fabs(bp->y - UI_HINT_Y) < 0.01 && fabs(bp->w - PROMPT_SIZE) < 0.01 &&
			      fabs(bp->h - PROMPT_SIZE) < 0.01, "the prompt at (%d, %d), the prototype's %.3f, %.3f, %.3f x %.3f (tolerance %.3f)",
			      p.prompt_x, UI_HINT_Y, bp->x, bp->y, bp->w, bp->h, hint_tol);
			CHECK(fabs(dx - PROMPT_SHAPE_AT) < 0.01 && fabs(dy - PROMPT_SHAPE_AT) < 0.01 && fabs(bs->w - PROMPT_VIEW) < 0.01 &&
			      fabs(bs->h - PROMPT_VIEW) < 0.01, "the shape %d px in, the prototype's %.3f, %.3f, %.3f x %.3f", PROMPT_SHAPE_AT,
			      dx, dy, bs->w, bs->h);
			s7 = fabs(dx - 1) >= 0.01;
			printf("prompt x %d, the prototype's %.3f (tolerance %.3f); the shape %.3f, %.3f in, %.0f x %.0f\n", p.prompt_x, bp->x,
			       hint_tol, dx, dy, bs->w, bs->h);
		}
	}
	printf("control shape-at-left   %s (the shape at the circle's left edge + 1)\n", s7 ? "seen" : "NOT SEEN");
	seen += s7;

	/* 5. the scene */
	static struct ui_quad q[3][4096];
	struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
	const struct lib_geom g = lib_geom_for(1080);
	struct title t[2];
	memset(t, 0, sizeof t);
	snprintf(t[0].name, sizeof t[0].name, "Triangle");
	snprintf(t[1].name, sizeof t[1].name, "Cube");
	snprintf(t[0].facts, sizeof t[0].facts, "Test program");
	snprintf(t[1].facts, sizeof t[1].facts, "Test program");
	t[0].tile = t[1].tile = -1;
	const struct state st = { .sel = 0, .marked = 0, .pad = true, .clock = "21:40" };
	scene(&L, &f, &g, 2560, 1080, t, 2, &st, &ui_themes[UI_AURORA]);
	CHECK(!L.under.overflow && !L.img.overflow && !L.over.overflow, "the scene's lists overflowed");
	const int ox = (2560 - 1920) / 2, x = ox + UI_EDGE;
	const struct bar_pos bp = bar_pos(&f, "21:40");
	const struct { unsigned style; int x, base; const char *s; } tx[] = {
		{ UI_BODY, x, p.label_base, HOME_ROW_LABEL },
		{ UI_HEADLINE, x, p.name_base, "Triangle" },
		{ UI_LABEL, x, p.facts_base, "Test program" HOME_LAST },
		{ UI_LABEL, ox + p.hints_x, p.hints_base, HOME_HINTS },
		{ UI_BODY, ox + bp.text_x[0], bp.tab_base, "Home" },
		{ UI_BODY, ox + bp.text_x[1], bp.tab_base, "Library" },
		{ UI_BODY, ox + bp.text_x[2], bp.tab_base, "Settings" },
		{ UI_LABEL, ox + bp.status_text_x, bp.status_base, "21:40" },
	};
	int low = 0;
	for (unsigned i = 0; i < sizeof tx / sizeof tx[0]; i++) {
		CHECK(has_text(&L.over, &f, tx[i].style, tx[i].x, tx[i].base, tx[i].s), "the scene has no \"%s\" at (%d, %d)",
		      tx[i].s, tx[i].x, tx[i].base);
		low += !has_text(&L.over, &f, tx[i].style, tx[i].x, tx[i].base + 1, tx[i].s);
	}
	printf("scene: %u text quads; the row label, name, facts, the hint, the tabs and the status at their "
	       "anchors\n", L.over.n);
	const int s4 = low == (int)(sizeof tx / sizeof tx[0]);
	printf("control text-one-lower %s (%d of %u not found)\n", s4 ? "seen" : "NOT SEEN", low,
	       (unsigned)(sizeof tx / sizeof tx[0]));
	seen += s4;
	{       /* the status pill: the clock alone, the same with and without a pad (home.html statusText()); no clock,
		 * no pill. Control: the old text with the pad's name ("Pad 1 · 21:40") gives a wider pill */
		struct state sn = st;
		char a[64], b[64], c[64];
		status_text(&st, a, sizeof a);
		sn.pad = false;
		status_text(&sn, b, sizeof b);
		sn.clock[0] = 0;
		status_text(&sn, c, sizeof c);
		const struct bar_pos pa = bar_pos(&f, a), pc = bar_pos(&f, c), po = bar_pos(&f, "Pad 1" BAR_SEP "21:40");
		CHECK(!strcmp(a, "21:40") && !strcmp(b, "21:40") && !c[0] && pc.status_w == 0,
		      "status: \"%s\" with a pad, \"%s\" without, \"%s\" (w %d) without a clock", a, b, c, pc.status_w);
		const int s5 = po.status_w > pa.status_w;
		printf("status \"%s\" with and without a pad, w %d; no clock: no pill; control old-pad-text %s (w %d)\n", a,
		       pa.status_w, s5 ? "seen" : "NOT SEEN", po.status_w);
		seen += s5;
	}
	{       /* the hint's prompt: the disc, the border and the cross at the circle's place, in their tokens and order, whatever
		 * pad is connected. Control: the circle's shape is not there */
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		const struct { unsigned region; struct ui_tok tok; } want[3] = {
			{ PROMPT_DISC, th->glass_strong }, { PROMPT_BORDER, th->line }, { PROMPT_NLAYERS + PROMPT_CROSS, th->ink } };
		const int pp = (int)prompt_px(1080);
		unsigned px, py, n = 0, other = 0;
		bool same = true;
		lib_prompt_xy(&g, &px, &py);
		for (unsigned i = 0; i < L.img.n; i++) {
			const struct ui_quad *qq = &L.img.q[i];
			if (qq->x != ox + p.prompt_x || qq->y != UI_HINT_Y || qq->w != pp || qq->h != pp || qq->v != py)
				continue;
			float col[4] = { 0 };
			if (n < 3)
				ui_tok_rgba(want[n].tok, col);
			same &= n < 3 && qq->u == px + want[n].region * (unsigned)(pp + 1) && !memcmp(qq->rgba, col, sizeof col);
			other += qq->u == px + (PROMPT_NLAYERS + PROMPT_CIRCLE) * (unsigned)(pp + 1);
			n++;
		}
		CHECK(n == 3 && same, "the scene's prompt at (%d, %d): %u of 3 quads, %s", ox + p.prompt_x, UI_HINT_Y, n,
		      same ? "as wanted" : "a region, colour or order wrong");
		const int s12 = n == 3 && !other;
		printf("scene: the prompt's disc, border and cross at (%d, %d)\n", ox + p.prompt_x, UI_HINT_Y);
		printf("control circle-shape   %s (the circle's shape is not in the cross's place)\n", s12 ? "seen" : "NOT SEEN");
		seen += s12;
		CHECK(hints_ok(&L, &f, &g, ox, &(struct want_hint){ HOME_HINTS, PROMPT_CROSS }, 1), "the Home's hint: the cross beside Play");
	}

	/* the wordmark's two quads: the strokes in ink, the dot in focus, both in the box */
	{
		unsigned wx, wy;
		lib_tile_xy(&g, LIB_TILE_WORDMARK, &wx, &wy);
		float ink[4], foc[4];
		ui_tok_rgba(ui_themes[UI_AURORA].ink, ink);
		ui_tok_rgba(ui_themes[UI_AURORA].focus, foc);
		int found = 0;
		for (unsigned i = 0; i < L.img.n; i++) {
			const struct ui_quad *qq = &L.img.q[i];
			if (qq->x != ox + BRAND_BOX_X || qq->y != BRAND_BOX_Y || qq->w != 126 || qq->h != 46 || qq->u != wx)
				continue;
			found |= qq->v == wy && !memcmp(qq->rgba, ink, sizeof ink) ? 1 : 0;
			found |= qq->v == wy + 47 && !memcmp(qq->rgba, foc, sizeof foc) ? 2 : 0;
		}
		CHECK(found == 3, "the scene's wordmark quads at (%d, %d): %d of 3", ox + BRAND_BOX_X, BRAND_BOX_Y, found);
		CHECK(!has_text(&L.over, &f, UI_HEADLINE, x, 96, "Ariel"), "the scene still writes \"Ariel\" as text");
		printf("scene: the wordmark's strokes (ink) and dot (focus) as two image quads at (%d, %d)\n",
		       ox + BRAND_BOX_X, BRAND_BOX_Y);
	}

	/* 6. the wordmark */
	{
		char *home = read_text("shell/design/home.html", NULL), *bref = read_text("shell/design/measure/brand.html", NULL);
		size_t plen = 0;
		char *pbuf = read_text("shell/design/measure/brand-1920.png", &plen);
		struct png_image ref = { 0 };
		if (!home || !bref || !pbuf || png_decode(pbuf, plen, &ref, err, sizeof err) || ref.w != 1920 || ref.h != 1080) {
			fprintf(stderr, "[error] shell/design/home.html, measure/brand.html or brand-1920.png (1920 x 1080)\n");
			return 1;
		}
		free(pbuf);
		/* the markup: the top bar's svg in home.html (its first wordmark) and the reference page */
		const char *bar = strstr(home, "<div class=\"abs brand\"");
		const char *bar_end = bar ? strstr(bar, "</svg>") : NULL;
		CHECK(bar && bar_end && strstr(bar, "viewBox=\"-2 -2 126 46\"") < bar_end, "home.html: no top bar wordmark");
		CHECK(strstr(home, ".brand { left: 96px; top: 52px; width: 126px; height: 46px; }") != NULL,
		      "home.html: the wordmark's box is not (96, 52) 126 x 46");
		CHECK(strstr(home, "stroke-width: 5.5; stroke-linecap: round; stroke-linejoin: round;") != NULL,
		      "home.html: the wordmark's stroke is not 5.5, round");
		int marked = 0;
		for (unsigned k = 0; k < BRAND_NSTROKES; k++) {
			char d[96];
			snprintf(d, sizeof d, "d=\"%s\"", brand_strokes[k]);
			const char *at = bar ? strstr(bar, d) : NULL;
			marked += at && at < bar_end && strstr(bref, d);
		}
		char dot[96];
		snprintf(dot, sizeof dot, "cx=\"%g\" cy=\"%g\" r=\"%g\"", brand_dot[0], brand_dot[1], brand_dot[2]);
		const char *at = bar ? strstr(bar, dot) : NULL;
		marked += at && at < bar_end && strstr(bref, dot);
		CHECK(marked == (int)BRAND_NSTROKES + 1, "the wordmark's markup: %d of %u strings in both pages", marked,
		      (unsigned)BRAND_NSTROKES + 1);

		/* the coverage at 1080 lines: the atlas's 4 x 4 bake, the same shape at 16 x 16, the control at a
		 * 5.0 stroke; each against Edge's (strokes at the box, the dot 100 px lower in brand.html) */
		const unsigned bw = brand_w(1080), bh = brand_h(1080), pitch = bw;
		const size_t sz = (size_t)pitch * (2 * bh + 1) * 4;
		uint8_t *mine = calloc(sz, 1), *fine = calloc(sz, 1), *thin = calloc(sz, 1);
		if (!mine || !fine || !thin || brand_bake(mine, pitch, 0, 0, 1080, BRAND_STROKE / 2) ||
		    brand_bake_n(fine, pitch, 0, 0, 1080, BRAND_STROKE / 2, 16) || brand_bake(thin, pitch, 0, 0, 1080, 2.5)) {
			fprintf(stderr, "[error] brand_bake\n");
			return 1;
		}
		const int TOL_S = 32 + 8 + 1, TOL_E = 96;
		int ctl_area = 0, ctl_shift = 0;
		for (unsigned r = 0; r < 2; r++) {
			const unsigned top = BRAND_BOX_Y + 100 * r;
			int s_bad = 0, s_max = 0, e_bad = 0, e_max = 0, sh_bad = 0;
			double a_mine = 0, a_edge = 0, a_thin = 0;
#define AL(b, x, y) ((int)(b)[((size_t)(r * (bh + 1) + (y)) * pitch + (x)) * 4 + 3])
#define ED(x, y) ((int)ref.rgba[((size_t)(top + (y)) * 1920 + BRAND_BOX_X + (x)) * 4])
			for (unsigned y = 0; y < bh; y++)
				for (unsigned x = 0; x < bw; x++) {
					const int m = AL(mine, x, y), e = ED(x, y);
					const int ds = abs(m - AL(fine, x, y)), de = abs(m - e);
					s_max = ds > s_max ? ds : s_max;
					s_bad += ds > TOL_S;
					e_max = de > e_max ? de : e_max;
					e_bad += de > TOL_E;
					sh_bad += abs((x ? AL(mine, x - 1, y) : 0) - e) > TOL_E;   /* the bake one pixel right */
					a_mine += m / 255.0;
					a_thin += AL(thin, x, y) / 255.0;
					a_edge += e / 255.0;
				}
#undef AL
#undef ED
#undef ED_R
			/* nothing of Edge's in a 4 px frame around the box (the reference is black there) */
			int outside = 0;
			for (unsigned y = top - 4; y < top + bh + 4; y++)
				for (unsigned x = BRAND_BOX_X - 4; x < BRAND_BOX_X + bw + 4; x++)
					if ((x < BRAND_BOX_X || y < top || x >= BRAND_BOX_X + bw || y >= top + bh) &&
					    ref.rgba[((size_t)y * 1920 + x) * 4])
						outside++;
			const double rel = a_edge > 0 ? fabs(a_mine - a_edge) / a_edge : 1;
			const double rel_thin = a_edge > 0 ? fabs(a_thin - a_edge) / a_edge : 1;
			const char *nm = r ? "dot" : "strokes";
			printf("wordmark %-7s %u x %u px: 4x4 against 16x16 largest %d/255 (tolerance %d), %d beyond\n", nm, bw, bh,
			       s_max, TOL_S, s_bad);
			printf("wordmark %-7s against Edge: area %.2f px, Edge %.2f (%.3f %%, tolerance 1 %%); largest %d/255 "
			       "(tolerance %d), %d beyond; %d px of Edge's outside the box\n", nm, a_mine, a_edge, 100 * rel, e_max,
			       TOL_E, e_bad, outside);
			printf("wordmark %-7s controls: 5.0 stroke area %.2f px (%.2f %%); one pixel right: %d beyond\n", nm, a_thin,
			       100 * rel_thin, sh_bad);
			CHECK(!s_bad, "the wordmark's %s: 4 x 4 against 16 x 16", nm);
			CHECK(!e_bad && !outside && rel <= 0.01, "the wordmark's %s against Edge", nm);
			if (!r) {
				ctl_area = rel_thin > 0.01;
				ctl_shift = sh_bad > 0;
			}
		}
		const int s5 = ctl_area && ctl_shift;
		printf("control wordmark       %s (5.0 stroke: area %s; one pixel right: %s)\n", s5 ? "seen" : "NOT SEEN",
		       ctl_area ? "beyond 1 %" : "within", ctl_shift ? "pixels beyond" : "none beyond");
		seen += s5;
		free(mine);
		free(fine);
		free(thin);
		png_free(&ref);
		free(home);
		free(bref);
	}

	/* 7. the pad's prompt */
	{
		char *home = read_text("shell/design/home.html", NULL), *pref = read_text("shell/design/measure/prompt.html", NULL);
		size_t plen = 0;
		char *pbuf = read_text("shell/design/measure/prompt-1920.png", &plen);
		struct png_image ref = { 0 };
		if (!home || !pref || !pbuf || png_decode(pbuf, plen, &ref, err, sizeof err) || ref.w != 1920 || ref.h != 1080) {
			fprintf(stderr, "[error] shell/design/home.html, measure/prompt.html or prompt-1920.png (1920 x 1080)\n");
			return 1;
		}
		free(pbuf);
		/* the rules prompt.h reads, in the prototype and (rules 4 to 9: the circle's, its svg's and the shapes) in the reference
		 * page; the last is the actions' buttons (prompt_shapes) */
		static const char *const rules[] = {
			"* { margin: 0; padding: 0; box-sizing: border-box; }",
			".hints { position: absolute; right: 96px; top: 964px; display: flex; gap: 40px; align-items: center; color: var(--ink); }",
			".hint { display: flex; align-items: center; gap: 14px; }",
			"<div class=\"hint hint-play\" data-a=\"ok\"><span class=\"g\"></span><span id=\"home-hint\">Play</span></div>",
			".gb { width: 48px; height: 48px; border-radius: 50%; flex: none; display: flex; align-items: center; justify-content: center;\n"
			"  background: var(--glass-strong); border: 1px solid var(--line); color: var(--ink); }",
			".gb svg { width: 24px; height: 24px; fill: none; stroke: var(--ink); stroke-width: 3; stroke-linejoin: round; }",
			"<path d=\"M5 5 19 19M19 5 5 19\"/>", "<circle cx=\"12\" cy=\"12\" r=\"7.5\"/>",
			"<rect x=\"5\" y=\"5\" width=\"14\" height=\"14\" rx=\"1\"/>", "<path d=\"M12 4.5 20 18.5H4z\"/>",
			"ok: [\"south\", [\"Enter\"]], back: [\"east\", [\"Esc\"]], fav: [\"north\", [\"F\"]], space: [\"north\", [\"Space\"]],\n"
			"  del: [\"west\", [\"Backspace\"]],",
		};
		int found = 0;
		for (unsigned i = 0; i < sizeof rules / sizeof rules[0]; i++) {
			const bool ok = strstr(home, rules[i]) && (i < 4 || i > 9 || strstr(pref, rules[i]));
			CHECK(ok, "the prompt's rule %u is not in home.html%s", i, i < 4 || i > 9 ? "" : " and prompt.html");
			found += ok;
		}
		printf("prompt: %d of %u rules in the prototype (and the reference page)\n", found,
		       (unsigned)(sizeof rules / sizeof rules[0]));

		/* the regions at 1080 lines: 4 x 4, 16 x 16, and the control shifted by one unit; each against Edge's
		 * (row 1 of prompt.html: region L at x 96 + 100 L, y 100). Tolerances (of 255):
		 * - 4 x 4 against 16 x 16: 32 + 8 + 1, as the wordmark's;
		 * - against Edge, per pixel (and Edge's pixels in a 4 px frame, ours 0 there): 32 (our 4 x 4:
		 *   an edge moves up to 1/8 of a pixel with no sample changing) + 11 (ASSUMED, not read in Skia's
		 *   source: Edge's analytic coverage is a ramp over the distance to the edge, clamp(0.5 - d); for a
		 *   straight edge at 45 degrees it differs from the area by at most (sqrt(2)/2 - 1/2)^2 = 0.043) + 2
		 *   (two 8-bit roundings);
		 * - the area against the circle's exact area: 1 %, the judged number (Edge's own area is
		 *   reported);
		 * - the border against Edge, per pixel: 96, NOT derived. Edge draws the prototype's border (translucent,
		 *   over a background) by another path than an opaque one, with 8.8 % more coverage than the ring's
		 *   exact area (observed; the path is not known here), so the shape is judged by the exact area and
		 *   per pixel only within the wordmark's bound (seen: 80); at the line token's 12 % that is at most
		 *   0.12 x 96 = 12 of 255 in the composed colour, before the contrast;
		 * - a shape against Edge, per pixel: the same 32 + 11 + 2, against Edge's shape drawn 16 times as large (row 3) and
		 *   averaged 16 x 16: there Edge's own error is at most half of a small pixel at an edge, 1/32 of ours, across a
		 *   45 degree edge sqrt(2) / 32 = 0.044, the 11. This judges the shape;
		 * - a shape's place in the circle, against Edge at 24 px (row 1): 1, one 8-bit rounding, on the pixels the geometry
		 *   covers whole or not at all (its 256 samples of a pixel all in or all out; the 4 px frame too). There Edge draws a
		 *   path from few samples (observed: the cross and the triangle in quarters, the cross's 576 px as Direct3D's four
		 *   standard positions give, compared apart from this test; six px at the triangle's corners not), so on an edge it is up to half a pixel's coverage
		 *   off and no small bound holds; but a whole or an empty pixel comes out 255 or 0 from any samples inside it,
		 *   whatever their number and place. Sees a shape a unit away in x and y (the control), not one a quarter away;
		 * - a shape's area: 1 % of the exact for its geometry at 64 x 64 samples a unit and for Edge's row 3. Not for the
		 *   bakes: the cross's edges lie along the diagonals of the samples, sqrt(2) / 2n apart, and a whole edge counts in
		 *   or out at once (observed: 1.02 % at n 4, 1.03 % at 16); at 64 its four edges of 14 sqrt(2) move the area by at
		 *   most 0.88 of 110, 0.8 %. The 4 x 4 is judged by the pixels, against the 16 x 16 and Edge. */
		const unsigned pp = prompt_px(1080), pitch = prompt_row_w(1080);
		const size_t sz = (size_t)pitch * pp * 4;
		uint8_t *mine = calloc(sz, 1), *fine = calloc(sz, 1), *moved = calloc(sz, 1), *fmoved = calloc(sz, 1);
		if (!mine || !fine || !moved || !fmoved)
			return 1;
		prompt_bake(mine, pitch, 0, 0, 1080);
		prompt_bake_n(fine, pitch, 0, 0, 1080, 0, 16);
		prompt_bake_n(moved, pitch, 0, 0, 1080, 1, 4);
		prompt_bake_n(fmoved, pitch, 0, 0, 1080, 1, 16);
		/* the shapes' areas by hand (stroke 3, half 1.5): the cross's two bars 14 sqrt 2 long less their common 3 x 3; the
		 * ring 6 to 9; the 17 x 17 square with corners of radius 2.5 less the 11 x 11 inside; the triangle's perimeter P
		 * (sides 16 and twice sqrt(8^2 + 14^2)) x 3, plus the round joins (a disc's area), less the inside's corners,
		 * 1.5^2 (P / 2)^2 / A (the sum of cot(angle / 2)), A = 112 */
		const double tp = 16 + 2 * sqrt(8 * 8 + 14 * 14);
		const double exact[PROMPT_NREGIONS] = { M_PI * 24 * 24, M_PI * (24 * 24 - 23 * 23), 2 * 3 * 14 * M_SQRT2 - 9,
		                                        M_PI * (9 * 9 - 6 * 6), 17 * 17 - (4 - M_PI) * 2.5 * 2.5 - 11 * 11,
		                                        3 * tp + M_PI * 1.5 * 1.5 - 1.5 * 1.5 * (tp / 2) * (tp / 2) / 112 };
		const int TOL_PS = 32 + 8 + 1, TOL_PE = 32 + 11 + 2, TOL_BORDER = 96, TOL_FLAT = 1;
		int moved_layers = 0, swapped = 0;
#define AL(b, l, x, y) ((int)(b)[((size_t)(y) * pitch + (l) * (pp + 1) + (x)) * 4 + 3])
/* Edge's coverage of layer l; the border's is at half alpha (prompt.html): 2 x R, 127 read as 255 */
#define ED_R(l, x, y) ((int)ref.rgba[((size_t)(100 + (y)) * 1920 + 96 + 100 * (l) + (x)) * 4])
/* a shape's from row 3: the mean of its 16 x 16 pixels, 0 outside the svg */
#define ED(l, x, y) ((l) >= PROMPT_NLAYERS ? big_cover(&ref, (l) - PROMPT_NLAYERS, (x) - PROMPT_SHAPE_AT, (y) - PROMPT_SHAPE_AT) : (l) == PROMPT_BORDER ? (ED_R(l, x, y) >= 127 ? 255 : 2 * ED_R(l, x, y)) : ED_R(l, x, y))
		for (unsigned l = 0; l < PROMPT_NREGIONS; l++) {
			const int tol = l == PROMPT_BORDER ? TOL_BORDER : TOL_PE;
			int s_max = 0, e_max = 0, e_bad = 0, m_bad = 0, w_bad = 0, out_max = 0, r_max = 0, r_bad = 0, rm_bad = 0, whole = 0, empty = 0;
			/* a shape's control: Edge's next shape in its place */
			const unsigned wl = l < PROMPT_NLAYERS ? l : PROMPT_NLAYERS + (l - PROMPT_NLAYERS + 1) % PROMPT_NSHAPES;
			double a_mine = 0, a_geo = 0, a_edge = 0;
			for (int y = -4; y < (int)pp + 4; y++)
				for (int x = -4; x < (int)pp + 4; x++) {
					const bool in = x >= 0 && y >= 0 && x < (int)pp && y < (int)pp;
					const int e = ED(l, x, y), m = in ? AL(mine, l, x, y) : 0, mv = in ? AL(moved, l, x, y) : 0;
					const int de = abs(m - e);
					e_max = de > e_max ? de : e_max;
					e_bad += de > tol;
					m_bad += abs(mv - e) > tol;
					w_bad += abs(m - ED(wl, x, y)) > tol;
					if (l >= PROMPT_NLAYERS) {      /* at its own size, its place: the whole and the empty pixels */
						const int e24 = ED_R(l, x, y), g0 = in ? AL(fine, l, x, y) : 0, g1 = in ? AL(fmoved, l, x, y) : 0;
						const bool flat = g0 == 0 || g0 == 255;
						const int dr = flat ? abs(g0 - e24) : 0;
						whole += g0 == 255;
						empty += g0 == 0;
						r_max = dr > r_max ? dr : r_max;
						r_bad += dr > TOL_FLAT;
						rm_bad += (g1 == 0 || g1 == 255) && abs(g1 - e24) > TOL_FLAT;
					}
					if (!in) {
						out_max = e > out_max ? e : out_max;
						continue;
					}
					const int ds = abs(m - AL(fine, l, x, y));
					s_max = ds > s_max ? ds : s_max;
					a_mine += m / 255.0;
					a_edge += e / 255.0;
				}
			const bool shape = l >= PROMPT_NLAYERS;
			for (int y = 0; shape && y < 64 * PROMPT_VIEW; y++)
				for (int x = 0; x < 64 * PROMPT_VIEW; x++)
					a_geo += prompt_shape_inside(l - PROMPT_NLAYERS, (x + 0.5) / 64, (y + 0.5) / 64) / 4096.0;
			const double rel = fabs((shape ? a_geo : a_mine) - exact[l]) / exact[l];
			printf("prompt %-8s 4x4 against 16x16 largest %d/255 (tolerance %d); area %.2f px, exact %.2f "
				       "(%s %.3f %% off, tolerance 1 %%), Edge %.2f (%.2f %%); against Edge largest %d/255 (tolerance %d, %d beyond; "
				       "frame %d); moved one unit: %d beyond\n", prompt_region_names[l], s_max, TOL_PS, a_mine, exact[l],
				       shape ? "the geometry" : "the bake", 100 * rel, a_edge, 100 * (a_edge - exact[l]) / exact[l], e_max, tol, e_bad, out_max, m_bad);
			CHECK(s_max <= TOL_PS && !e_bad && rel <= 0.01, "the prompt's %s", prompt_region_names[l]);
			moved_layers += m_bad > 0 && (!shape || rm_bad > 0);
			if (shape) {
				printf("       %-8s its place at 24 px, %d whole and %d empty px against Edge: largest %d/255 (tolerance %d, %d beyond), "
				       "moved one unit: %d beyond; against Edge's %s: %d beyond\n", prompt_region_names[l], whole, empty, r_max,
				       TOL_FLAT, r_bad, rm_bad, prompt_region_names[wl], w_bad);
				CHECK(whole > 0 && !r_bad && fabs(a_edge - exact[l]) <= 0.01 * exact[l], "the prompt's %s: its place at 24 px, or Edge's area",
				      prompt_region_names[l]);
				swapped += w_bad > 0;
			}
		}

		/* the prompt with the cross in each theme (row 2: theme T at x 96 + 100 T, y 300 on its ground), composed as the GPU
		 * blends the three quads (source over, launcher/ui.h). Judged on the pixels where Edge's regions equal
		 * ours exactly (0 or 255), so the colours, alphas and order are what is judged, not the edges:
		 * tolerance 3 of 255 (three blends rounded to 8 bits by Edge, 1/2 each, and the tokens' k / 2048; kept
		 * from the five-layer prompt, three need less). Control: the disc's and the border's tokens
		 * swapped (no judged pixel holds the whole border, so the order alone is not seen). */
		const int TOL_C = 3;
		int c_bad = 0, order_seen = 0;
		for (unsigned t = 0; t < UI_NTHEMES; t++) {
			const struct ui_theme *th = &ui_themes[t];
			enum { NPART = 3 };
			static const unsigned part[NPART] = { PROMPT_DISC, PROMPT_BORDER, PROMPT_NLAYERS + PROMPT_CROSS };
			float c[NPART][4], gr[4];
			ui_tok_rgba(th->glass_strong, c[PROMPT_DISC]);
			ui_tok_rgba(th->line, c[PROMPT_BORDER]);
			ui_tok_rgba(th->ink, c[2]);
			ui_tok_rgba(th->ground, gr);
			int dmax[2] = { 0, 0 }, bad[2] = { 0, 0 }, flat = 0, inked = 0, all = 0;
			for (unsigned y = 0; y < pp; y++)
				for (unsigned x = 0; x < pp; x++) {
					bool same = true;
					for (unsigned k = 0; k < NPART; k++) {
						const int m = AL(mine, part[k], x, y), e = ED(part[k], x, y);
						same &= m == e && (m == 0 || m == 255);
					}
					all++;
					if (!same)
						continue;
					flat++;
					inked += AL(mine, part[2], x, y) == 255;
					for (unsigned o = 0; o < 2; o++) {
						int d = 0;
						for (unsigned ch = 0; ch < 3; ch++) {
							double v = gr[ch];
							for (unsigned k = 0; k < NPART; k++) {
								const unsigned l = part[k], cl = o && k < 2 ? 1 - k : k;   /* o 1: the tokens swapped */
								const double a = c[cl][3] * AL(mine, l, x, y) / 255.0;
								v = v * (1 - a) + c[cl][ch] * a;
							}
							const int dd = abs((int)lround(v * 255) - ref.rgba[((size_t)(300 + y) * 1920 + 96 + 100 * t + x) * 4 + ch]);
							d = dd > d ? dd : d;
						}
						dmax[o] = d > dmax[o] ? d : dmax[o];
						bad[o] += d > TOL_C;
					}
				}
			printf("prompt %-8s composed against Edge: %d of %d px judged (%d of the cross), largest %d/255 (tolerance %d), %d beyond; "
			       "tokens swapped: largest %d, %d beyond\n", th->name, flat, all, inked, dmax[0], TOL_C, bad[0], dmax[1], bad[1]);
			CHECK(inked > 0, "no pixel of the cross judged");
			c_bad += bad[0];
			order_seen += bad[1] > 0;
		}
#undef AL
#undef ED
#undef ED_R
		CHECK(!c_bad, "the prompt composed in the themes: %d px beyond %d", c_bad, TOL_C);
		const int s6 = moved_layers == PROMPT_NREGIONS && order_seen == UI_NTHEMES;
		printf("control prompt         %s (moved one unit: %d of %d regions beyond; tokens swapped: %d of %d themes beyond)\n",
		       s6 ? "seen" : "NOT SEEN", moved_layers, PROMPT_NREGIONS, order_seen, UI_NTHEMES);
		seen += s6;
		const int s11 = swapped == PROMPT_NSHAPES;
		printf("control prompt-swapped %s (against Edge's next shape: %d of %d beyond)\n", s11 ? "seen" : "NOT SEEN", swapped,
		       PROMPT_NSHAPES);
		seen += s11;
		free(mine);
		free(fine);
		free(moved);
		free(fmoved);
		png_free(&ref);
		free(home);
		free(pref);
	}

	/* 8. the top bar: the tabs and the status pill */
	{
		char *home = read_text("shell/design/home.html", NULL), *pref = read_text("shell/design/measure/pill.html", NULL);
		size_t plen = 0;
		char *pbuf = read_text("shell/design/measure/pill-1920.png", &plen);
		struct png_image ref = { 0 };
		if (!home || !pref || !pbuf || png_decode(pbuf, plen, &ref, err, sizeof err) || ref.w != 1920 || ref.h != 1080) {
			fprintf(stderr, "[error] shell/design/home.html, measure/pill.html or pill-1920.png (1920 x 1080)\n");
			return 1;
		}
		free(pbuf);
		/* the rules layout.h and home.h read, in the prototype; the box rules (0 to 3) also verbatim in the
		 * reference page */
		static const char *const rules[] = {
			".tabs { position: absolute; left: 360px; top: 48px; display: flex; gap: 8px; padding: 6px; border-radius: var(--r-pill); }",
			".tab { padding: 6px 28px; border-radius: var(--r-pill); color: var(--dim); transition: background 180ms, color 180ms; }",
			".tab.current { background: var(--line); color: var(--ink); }",
			".status { right: 96px; top: 50px; padding: 6px 24px; border-radius: var(--r-pill); display: flex; align-items: center; white-space: nowrap; }",
			"--r-pill: 999px;",
			"<div class=\"tabs glass t32\">",
			"<div class=\"abs status glass t28\" id=\"status\">",
			".glass { background: var(--glass);",
			"function statusText() { return new Date().toTimeString().slice(0, 5); }",
		};
		int found = 0;
		for (unsigned i = 0; i < sizeof rules / sizeof rules[0]; i++) {
			const bool ok = strstr(home, rules[i]) && (i > 4 || strstr(pref, rules[i]));
			CHECK(ok, "the bar's rule %u is not in home.html%s", i, i > 4 ? "" : " and pill.html");
			found += ok;
		}
		printf("bar: %d of %u rules in the prototype (and the reference page)\n", found,
		       (unsigned)(sizeof rules / sizeof rules[0]));

		/* the text: each tab's and the status's line top and baseline exactly the prototype's; x within the widths'
		 * tolerance (text_tol): a tab's x moves with the tabs before it, the status's with its own width (it is
		 * right-aligned) */
		const struct m_elem *es = find_elem(&m, "status");
		CHECK(es, "home-1920.txt has no element status");
		const struct bar_pos b = bar_pos(&f, es ? es->text : "");
		double acc = 0, tabs_tol = 0;
		const char *const tn[BAR_NTABS] = { "tab0", "tab1", "tab2" };
		for (unsigned i = 0; i < BAR_NTABS; i++) {
			const struct m_elem *e = find_elem(&m, tn[i]);
			const struct m_box *bx = find_box(&m, i == 0 ? "tabbox0" : i == 1 ? "tabbox1" : "tabbox2");
			CHECK(e && bx, "home-1920.txt has no %s or its box", tn[i]);
			if (!e || !bx)
				continue;
			const double own = text_tol(&m, UI_BODY, e);
			CHECK(!strcmp(e->text, bar_tabs[i]), "%s: the prototype says \"%s\", the launcher \"%s\"", tn[i], e->text,
			      bar_tabs[i]);
			CHECK(e->size == ui_styles[UI_BODY].px && e->weight == ui_styles[UI_BODY].weight &&
			      e->line == ui_styles[UI_BODY].line, "%s: not Body", tn[i]);
			CHECK(fabs(e->top - (UI_BAR_Y + UI_BAR_PAD + UI_TAB_PAD_Y)) < 0.01 && fabs(e->base - b.tab_base) < 0.01,
			      "%s: top %d baseline %d, the prototype's %.3f %.3f", tn[i], UI_BAR_Y + UI_BAR_PAD + UI_TAB_PAD_Y,
			      b.tab_base, e->top, e->base);
			CHECK(fabs(e->left - b.text_x[i]) <= acc, "%s: x %d, the prototype's %.3f (tolerance %.3f)", tn[i],
			      b.text_x[i], e->left, acc);
			CHECK(fabs(bx->x - b.tab_x[i]) <= acc && fabs(bx->w - b.tab_w[i]) <= own &&
			      fabs(bx->y - (UI_BAR_Y + UI_BAR_PAD)) < 0.01 && fabs(bx->h - pill_d[PILL_TAB]) < 0.01,
			      "%s's box: %d %d %d %u, the prototype's %.3f %.3f %.3f %.3f", tn[i], b.tab_x[i], UI_BAR_Y + UI_BAR_PAD,
			      b.tab_w[i], pill_d[PILL_TAB], bx->x, bx->y, bx->w, bx->h);
			printf("bar %-6s x %4d (prototype %8.3f, tolerance %.3f) baseline %d; box x %d w %d (prototype %.3f %.3f, "
			       "w tolerance %.3f)\n", e->text, b.text_x[i], e->left, acc, b.tab_base, b.tab_x[i], b.tab_w[i], bx->x,
			       bx->w, own);
			acc += own;
		}
		tabs_tol = acc;
		const struct m_box *bb = find_box(&m, "tabs"), *sb = find_box(&m, "statusbox");
		CHECK(bb && sb, "home-1920.txt has no tabs or statusbox box");
		if (bb) {
			CHECK(fabs(bb->x - UI_BAR_X) < 0.01 && fabs(bb->y - UI_BAR_Y) < 0.01 && fabs(bb->h - pill_d[PILL_BAR]) < 0.01 &&
			      fabs(bb->w - b.bar_w) <= tabs_tol, "the tabs' box: %d %d %d %u, the prototype's %.3f %.3f %.3f %.3f",
			      UI_BAR_X, UI_BAR_Y, b.bar_w, pill_d[PILL_BAR], bb->x, bb->y, bb->w, bb->h);
			printf("bar tabs box x %d y %d w %d h %u (prototype %.3f %.3f %.3f %.3f, w tolerance %.3f)\n", UI_BAR_X,
			       UI_BAR_Y, b.bar_w, pill_d[PILL_BAR], bb->x, bb->y, bb->w, bb->h, tabs_tol);
		}
		if (es && sb) {
			const double tol = text_tol(&m, UI_LABEL, es);
			CHECK(es->size == ui_styles[UI_LABEL].px && es->weight == ui_styles[UI_LABEL].weight &&
			      es->line == ui_styles[UI_LABEL].line, "status: not Label");
			CHECK(strlen(es->text) == 5 && es->text[2] == ':',
			      "status: the prototype shows \"%s\", not \"HH:MM\"", es->text);
			CHECK(fabs(es->top - (UI_STATUS_Y + UI_STATUS_PAD_Y)) < 0.01 && fabs(es->base - b.status_base) < 0.01,
			      "status: top %d baseline %d, the prototype's %.3f %.3f", UI_STATUS_Y + UI_STATUS_PAD_Y, b.status_base,
			      es->top, es->base);
			CHECK(fabs(es->left - b.status_text_x) <= tol, "status: x %d, the prototype's %.3f (tolerance %.3f)",
			      b.status_text_x, es->left, tol);
			CHECK(fabs(sb->x - b.status_x) <= tol && fabs(sb->w - b.status_w) <= tol && fabs(sb->y - UI_STATUS_Y) < 0.01 &&
			      fabs(sb->h - pill_d[PILL_STATUS]) < 0.01 && fabs(sb->x + sb->w - (UI_GRID_W - UI_EDGE - UI_PWR_D - UI_PWR_GAP)) < 0.01,
			      "the status box: %d %d %d %u, the prototype's %.3f %.3f %.3f %.3f", b.status_x, UI_STATUS_Y, b.status_w,
			      pill_d[PILL_STATUS], sb->x, sb->y, sb->w, sb->h);
			printf("bar status \"%s\" x %d (prototype %.3f, tolerance %.3f) baseline %d; box x %d w %d (prototype %.3f "
			       "%.3f)\n", es->text, b.status_text_x, es->left, tol, b.status_base, b.status_x, b.status_w, sb->x, sb->w);
		}

		/* the shapes (row 1 of pill.html: kind k alone, white on black, 200 px wide at x 96 + 300 k, y 100), as
		 * pill_draw() lays them: the two baked ends and the straight part. Tolerances (of 255), the prompt's
		 * disc's (section 7) and derived there: 4 x 4 against 16 x 16 within 32 + 8 + 1; against Edge per pixel
		 * within 32 + 11 + 2, nothing of Edge's in a 4 px frame; the area within 1 % of the exact one
		 * (pi r^2 + (200 - d) d). Control: the ends baked one unit lower and right (each kind must leave the
		 * per-pixel tolerance). */
		const unsigned pw = pill_row_w(1080), ph = pill_row_h(1080);
		const size_t psz = (size_t)pw * ph * 4;
		uint8_t *mine = calloc(psz, 1), *fine = calloc(psz, 1), *moved = calloc(psz, 1);
		if (!mine || !fine || !moved)
			return 1;
		pill_bake(mine, pw, 0, 0, 1080);
		pill_bake_n(fine, pw, 0, 0, 1080, 0, 16);
		pill_bake_n(moved, pw, 0, 0, 1080, 1, 4);
		const int TOL_PS = 32 + 8 + 1, TOL_PE = 32 + 11 + 2, PW = 200;
		int moved_kinds = 0;
#define EDGE(x, y, ch) ((int)ref.rgba[((size_t)(y) * 1920 + (x)) * 4 + (ch)])
		for (unsigned k = 0; k < PILL_NKINDS; k++) {
			const int X = 96 + 300 * (int)k, Y = 100, d = (int)pill_d[k];
			int s_max = 0, e_max = 0, e_bad = 0, m_bad = 0, out_max = 0;
			double a_mine = 0, a_edge = 0;
			for (int y = Y - 4; y < Y + d + 4; y++)
				for (int x = X - 4; x < X + PW + 4; x++) {
					const int m0 = pill_cov(mine, pw, k, X, Y, PW, x, y), e = EDGE(x, y, 0);
					const int mv = pill_cov(moved, pw, k, X, Y, PW, x, y), fn = pill_cov(fine, pw, k, X, Y, PW, x, y);
					const int de = abs(m0 - e), ds = abs(m0 - fn);
					e_max = de > e_max ? de : e_max;
					e_bad += de > TOL_PE;
					m_bad += abs(mv - e) > TOL_PE;
					s_max = ds > s_max ? ds : s_max;
					if (x < X || y < Y || x >= X + PW || y >= Y + d)
						out_max = e > out_max ? e : out_max;
					a_mine += m0 / 255.0;
					a_edge += e / 255.0;
				}
			const double exact = M_PI * d * d / 4.0 + (double)(PW - d) * d, rel = fabs(a_mine - exact) / exact;
			printf("pill %-6s 4x4 against 16x16 largest %d/255 (tolerance %d); area %.2f px, exact %.2f (%.3f %%, "
			       "tolerance 1 %%), Edge %.2f; against Edge largest %d/255 (tolerance %d, %d beyond; frame %d); moved one "
			       "unit: %d beyond\n", pill_names[k], s_max, TOL_PS, a_mine, exact, 100 * rel, a_edge, e_max, TOL_PE,
			       e_bad, out_max, m_bad);
			CHECK(s_max <= TOL_PS && !e_bad && !out_max && rel <= 0.01, "the %s pill's shape", pill_names[k]);
			moved_kinds += m_bad > 0;
		}

		/* the bar in each theme (rows 2 to 4 of pill.html: theme T's row from y 300 + 160 T on its ground), composed
		 * as the GPU blends the pieces (source over): the tabs' glass, the current tab's line, the status's glass.
		 * Judged on the pixels at least 4 px from every edge of ours (their 9 x 9 neighbourhood flat in all three
		 * pills), so the colours and the order are what is judged, not the edges, which the shapes above judge and
		 * whose x moves with the text (up to the widths' tolerance, under 4 px here). Tolerance 3 of 255, the
		 * prompt's (two or three blends rounded to 8 bits by Edge, and the tokens' k / 2048). Control: the glass's
		 * and the line's tokens swapped (must leave the 3 in every theme). */
		char st28[64];
		snprintf(st28, sizeof st28, "21:40");
		const struct bar_pos rb = bar_pos(&f, st28);
		const int TOL_C = 3;
		int c_bad = 0, swap_seen = 0;
		for (unsigned t = 0; t < UI_NTHEMES; t++) {
			const struct ui_theme *th = &ui_themes[t];
			const int Y0 = 300 + 160 * (int)t;
			float gl[4], ln[4], gr[4];
			ui_tok_rgba(th->glass, gl);
			ui_tok_rgba(th->line, ln);
			ui_tok_rgba(th->ground, gr);
			const struct { unsigned k; int x, y, w; } pc[3] = {
				{ PILL_BAR, UI_BAR_X, Y0 + UI_BAR_Y, rb.bar_w },
				{ PILL_TAB, rb.tab_x[0], Y0 + UI_BAR_Y + UI_BAR_PAD, rb.tab_w[0] },
				/* the reference page keeps the pill at the right margin (.status: right 96px; the prototype's
				 * #status moved left of the power button, section 35): its place there, the colours are judged */
				{ PILL_STATUS, UI_GRID_W - UI_EDGE - rb.status_w, Y0 + UI_STATUS_Y, rb.status_w },
			};
			int dmax[2] = { 0, 0 }, bad[2] = { 0, 0 }, judged = 0, inside = 0;
			for (int y = Y0 + 4; y < Y0 + 156; y++)
				for (int x = 4; x < 1916; x++) {
					int cov[3];
					bool flat = true;
					for (unsigned i = 0; i < 3 && flat; i++) {
						cov[i] = pill_cov(mine, pw, pc[i].k, pc[i].x, pc[i].y, pc[i].w, x, y);
						for (int dy = -4; dy <= 4 && flat; dy++)
							for (int dx = -4; dx <= 4 && flat; dx++)
								flat = pill_cov(mine, pw, pc[i].k, pc[i].x, pc[i].y, pc[i].w, x + dx, y + dy) == cov[i] &&
								       (cov[i] == 0 || cov[i] == 255);
					}
					if (!flat)
						continue;
					judged++;
					inside += cov[0] || cov[2];
					for (unsigned o = 0; o < 2; o++) {
						const float *cc[3] = { o ? ln : gl, o ? gl : ln, o ? ln : gl };   /* o 1: swapped */
						int dd = 0;
						for (unsigned ch = 0; ch < 3; ch++) {
							double v = gr[ch];
							for (unsigned i = 0; i < 3; i++) {
								const double a = cc[i][3] * cov[i] / 255.0;
								v = v * (1 - a) + cc[i][ch] * a;
							}
							const int di = abs((int)lround(v * 255) - EDGE(x, y, ch));
							dd = di > dd ? di : dd;
						}
						dmax[o] = dd > dmax[o] ? dd : dmax[o];
						bad[o] += dd > TOL_C;
					}
				}
			printf("bar %-8s composed against Edge: %d px judged (%d in a pill), largest %d/255 (tolerance %d), %d beyond; "
			       "tokens swapped: largest %d, %d beyond\n", th->name, judged, inside, dmax[0], TOL_C, bad[0], dmax[1],
			       bad[1]);
			c_bad += bad[0];
			swap_seen += bad[1] > 0;
		}
#undef EDGE
		CHECK(!c_bad, "the bar composed in the themes: %d px beyond %d", c_bad, TOL_C);
		const int s8 = moved_kinds == PILL_NKINDS;
		printf("control pill-moved     %s (moved one unit: %d of %d kinds beyond)\n", s8 ? "seen" : "NOT SEEN",
		       moved_kinds, PILL_NKINDS);
		seen += s8;
		const int s9 = swap_seen == UI_NTHEMES;
		printf("control bar-swapped    %s (glass and line swapped: %d of %d themes beyond)\n", s9 ? "seen" : "NOT SEEN",
		       swap_seen, UI_NTHEMES);
		seen += s9;
		free(mine);
		free(fine);
		free(moved);
		png_free(&ref);
		free(home);
		free(pref);
	}

	/* 9. the actions' shapes (launcher/prompt.h prompt_shapes): by hand, and read from the prototype: ACTS gives the
	 * action's button, PADSET the button's markup */
	{
		static const struct { const char *act; enum prompt_shape want; const char *svg; } acts[PROMPT_NACTS] = {
			[PROMPT_OK] = { "ok", PROMPT_CROSS, "<path d=\"M5 5 19 19" },
			[PROMPT_BACK] = { "back", PROMPT_CIRCLE, "<circle" },
			[PROMPT_FAV] = { "fav", PROMPT_TRIANGLE, "<path d=\"M12 4.5" },
			[PROMPT_SPACE] = { "space", PROMPT_TRIANGLE, "<path d=\"M12 4.5" },
			[PROMPT_DEL] = { "del", PROMPT_SQUARE, "<rect" },
		};
		static const char *const svgs[PROMPT_NSHAPES] = { "<path d=\"M5 5 19 19", "<circle", "<rect", "<path d=\"M12 4.5" };
		char *home = read_text("shell/design/home.html", NULL);
		const char *tab = home ? strstr(home, "const ACTS = {") : NULL, *set = home ? strstr(home, "const PADSET = {") : NULL;
		CHECK(tab && set, "home.html has no ACTS or PADSET");
		int bad = 0, swap = 0;
		for (unsigned i = 0; i < PROMPT_NACTS && tab && set; i++) {
			char key[32], btn[16] = "";
			snprintf(key, sizeof key, " %s: [\"", acts[i].act);
			const char *k = strstr(tab, key);
			if (k)
				sscanf(k + strlen(key), "%15[a-z0-9]", btn);
			snprintf(key, sizeof key, " %s: SVG('", btn);
			const char *v = strstr(set, key);
			v = v ? v + strlen(key) : "";
			const enum prompt_shape sh = prompt_shapes[i],
			                        sw = sh == PROMPT_CROSS ? PROMPT_CIRCLE : sh == PROMPT_CIRCLE ? PROMPT_CROSS : sh;
			const bool ok = sh == acts[i].want && !strncmp(v, acts[i].svg, strlen(acts[i].svg)) &&
			                !strncmp(v, svgs[sh], strlen(svgs[sh]));
			if (!ok)
				printf("FAIL: the action %s (%s): %s\n", acts[i].act, btn, prompt_region_names[PROMPT_NLAYERS + sh]);
			bad += !ok;
			swap += strncmp(v, svgs[sw], strlen(svgs[sw])) != 0;
		}
		CHECK(!bad, "the actions' shapes: %d of %d wrong", bad, PROMPT_NACTS);
		const int s10 = swap == 2;
		printf("shapes: %d actions, %d wrong\ncontrol shapes-swapped %s (the cross and the circle swapped: %d wrong)\n",
		       PROMPT_NACTS, bad, s10 ? "seen" : "NOT SEEN", swap);
		seen += s10;
		free(home);
		/* the regions' row: within the tile's width; the column's height is the title page's check at 1080, here at every
		 * height */
		static const unsigned hs[] = { 720, 1080, 1440, 2160 };
		for (unsigned i = 0; i < sizeof hs / sizeof hs[0]; i++) {
			const struct lib_geom gh = lib_geom_for(hs[i]);
			unsigned tx, ty, py, sy;
			lib_tile_xy(&gh, LIB_TILE_WORDMARK, &tx, &ty);
			lib_pill_xy(&gh, &tx, &py);
			lib_ps_xy(&gh, &tx, &sy);
			lib_prompt_xy(&gh, &tx, &ty);
			CHECK(prompt_row_w(hs[i]) <= gh.tile && ty + prompt_px(hs[i]) < py && sy + ps_rows_h(hs[i]) <= gh.tile,
			      "%u lines: the prompt's row %u wide of %u, y %u to %u, the pills at %u, the shapes to %u", hs[i],
			      prompt_row_w(hs[i]), gh.tile, ty, ty + prompt_px(hs[i]), py, sy + ps_rows_h(hs[i]));
			printf("atlas, %u lines: the prompt's row %u of %u px wide\n", hs[i], prompt_row_w(hs[i]), gh.tile);
		}
	}

	/* 10. the row (launcher/home.h row_box, nine_draw; step (c)) */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "shell/design/home.html");
		static const char *const rules[] = {
			".row { position: absolute; left: 0; top: 336px; width: 1920px; height: 384px; }",
			"position: absolute; top: 0; height: 384px; border-radius: var(--r-card); overflow: hidden;",
			"position: absolute; top: -10px; height: 404px; border-radius: var(--r-ring); border: 4px solid var(--accent);",
			"--r-card: 20px;", "--r-ring: 28px;",
			"const W_SMALL = 256, W_FOCUS = 384, GAP = 24, LEFT = 96;",
			"const first = Math.max(0, st.sel - 1);",
			"if (i < first) return { x: LEFT - (first - i) * (W_SMALL + GAP), w: W_SMALL };",
			"const w = i === st.sel ? W_FOCUS : W_SMALL, r = { x, w };",
			"el.style.left = tg[i].x + \"px\"; el.style.width = el.style.height = tg[i].w + \"px\";",
			"ring.style.left = tg[st.sel].x - 10 + \"px\"; ring.style.width = ring.style.height = tg[st.sel].w + 20 + \"px\";",
			".card.dim-card { filter: brightness(.82); }",
			"el.classList.toggle(\"dim-card\", i !== st.sel);",
			".card .noart { position: absolute; inset: 0; display: flex; align-items: flex-end; padding: 28px; font-weight: 600; }",
			".card.wide .noart { font-size: 48px; line-height: 56px; padding: 40px; }",
		};
		int rmiss = 0;
		for (unsigned i = 0; i < sizeof rules / sizeof rules[0]; i++)
			if (!home || !strstr(home, rules[i])) {
				rmiss++;
				printf("FAIL: home.html has no \"%s\"\n", rules[i]);
			}
		CHECK(!rmiss, "the row's rules: %d of %u missing", rmiss, (unsigned)(sizeof rules / sizeof rules[0]));
		CHECK(UI_HOME_ROW_Y == 336 && ROW_H == 384 && ROW_SMALL == 256 && ROW_FOCUS == 384 && UI_GUTTER == 24 &&
		      UI_EDGE == 96 && ROW_RING_OUT == 10 && ROW_NOART_PAD == 28 && ROW_NOART_WIDE == 40,
		      "the row's constants are not the rules'");
		free(home);

		/* the boxes and the filter against Edge's (home-1920.txt "box s<sel>card<i>", "s<sel>ring"), exactly: the
		 * layout is whole pixels. Brightness: ours ROW_DIM / 2048 within half a step of .82 */
		int bbad = 0, nb = 0, firstless = 0;
		for (unsigned sel = 0; sel <= 2; sel += 2)
			for (unsigned i = 0; i < 6; i++) {
				char nm[16];
				snprintf(nm, sizeof nm, "s%ucard%u", sel, i);
				const struct m_box *b = find_box(&m, nm);
				const struct row_box r = row_box(sel, i);
				const double want = i == sel ? 1.0 : ROW_DIM / 2048.0;
				nb++;
				if (!b || b->x != r.x || b->y != UI_HOME_ROW_Y || b->w != r.w || b->h != r.w ||
				    fabs(b->bright - want) > 0.5 / 2048) {
					bbad++;
					printf("FAIL: %s: ours %d %d %d %d %.4f, Edge's %s\n", nm, r.x, UI_HOME_ROW_Y, r.w, r.w, want,
					       b ? "differs" : "missing");
				}
				/* control: the row laid out from the first title always (no first = sel - 1) */
				const int fx = UI_EDGE + (int)i * (ROW_SMALL + UI_GUTTER) + (i > sel ? ROW_FOCUS - ROW_SMALL : 0);
				firstless += b && b->x != fx;
			}
		for (unsigned sel = 0; sel <= 2; sel += 2) {
			char nm[16];
			snprintf(nm, sizeof nm, "s%uring", sel);
			const struct m_box *b = find_box(&m, nm);
			const struct row_box r = row_box(sel, sel);
			nb++;
			if (!b || b->x != r.x - ROW_RING_OUT || b->y != UI_HOME_ROW_Y - ROW_RING_OUT || b->w != r.w + 2 * ROW_RING_OUT ||
			    b->h != r.w + 2 * ROW_RING_OUT) {
				bbad++;
				printf("FAIL: %s: not 10 px around card %u\n", nm, sel);
			}
		}
		CHECK(!bbad, "the row's boxes: %d of %d differ from Edge's", bbad, nb);
		printf("row: %d boxes (cards and ring, focus on 1 and 3) equal Edge's, the others at brightness %u / 2048\n", nb,
		       ROW_DIM);

		/* the scene at 1920 x 1080: six titles with art, the focus on the third. Each card one image quad of its own
		 * art (the large one for the focus), at its box, white or dimmed; the ring and, with no art, the empty card
		 * composed from their nine parts equal to the shape baked whole (same 4 x 4 samples): exactly */
		const struct lib_geom g = lib_geom_for(1080);
		struct lib_atlas at;
		CHECK(!lib_atlas_build(&at, &g, NULL, 0), "the atlas");
		static struct ui_quad q[3][4096];
		struct layers L = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
		struct title t[6];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < 6; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		const struct state s2 = { .sel = 2, .marked = -1 };
		scene(&L, &f, &g, 1920, 1080, t, 6, &s2, th);
		float white[4] = { 1, 1, 1, 1 }, dimw[4], focus[4];
		row_dim(white, dimw);
		ui_tok_rgba(th->focus, focus);
		int cbad = 0, nodim = 0;
		for (unsigned i = 0; i < 6; i++) {
			const struct row_box r = row_box(2, i);
			unsigned u, v;
			lib_card_xy(&g, i, i == 2, &u, &v);
			int found = 0;
			for (unsigned k = 0; k < L.img.n; k++) {
				const struct ui_quad *qq = &L.img.q[k];
				if (qq->x == r.x && qq->y == UI_HOME_ROW_Y && qq->w == r.w && qq->h == r.w && qq->u == u && qq->v == v) {
					found += !memcmp(qq->rgba, i == 2 ? white : dimw, sizeof white);
					nodim += i != 2 && !memcmp(qq->rgba, white, sizeof white);
				}
			}
			cbad += found != (r.x + r.w > 0 && r.x < 1920);
		}
		CHECK(!cbad, "the scene's cards: %d of 6 not one quad of their art at their box", cbad);
		/* compose the quads of one colour into coverage (image quads: the atlas's alpha; rectangles: full) */
		static uint8_t comp[1080][1920];
#define COMPOSE(lst, col, du0)                                                                                          \
	for (unsigned k = 0; k < (lst).n; k++) {                                                                        \
		const struct ui_quad *qq = &(lst).q[k];                                                                 \
		if (memcmp(qq->rgba, col, sizeof(float[4])))                                                           \
			continue;                                                                                       \
		for (int yy = 0; yy < qq->h; yy++)                                                                      \
			for (int xx = 0; xx < qq->w; xx++) {                                                            \
				const int X = qq->x + xx, Y = qq->y + yy;                                               \
				if (X < 0 || Y < 0 || X >= 1920 || Y >= 1080)                                           \
					continue;                                                                       \
				const unsigned su = qq->u + (unsigned)xx + (qq->solid || k != 0 ? 0 : (du0));            \
				comp[Y][X] = qq->solid ? 255 : at.rgba[((size_t)(qq->v + (unsigned)yy) * at.w + su) * 4 + 3]; \
			}                                                                                               \
	}
		/* the ring baked whole: inside the outer shape and outside the inner one, 4 x 4 samples */
		const struct row_box rr = row_box(2, 2);
		const int o = (int)(g.gap + g.ring_w), RX = rr.x - o, RY = UI_HOME_ROW_Y - o, RW = rr.w + 2 * o, RH = rr.w + 2 * o;
		const int kw = (int)g.ring_w, R = (int)g.ring_r;
		int ring_bad = 0, ring_ctl = 0;
		for (int pass = 0; pass < 2; pass++) {
			memset(comp, 0, sizeof comp);
			/* pass 1, the control: the ring's top-left corner read from the top-right one */
			for (unsigned k = 0; k < L.img.n; k++)
				if (!memcmp(L.img.q[k].rgba, focus, sizeof focus)) {
					struct ui_list one = { &L.img.q[k], 1, 1, false, 0, 0 };
					const bool tl = L.img.q[k].x == RX && L.img.q[k].y == RY;
					COMPOSE(one, focus, pass && tl ? (unsigned)(g.tile - (unsigned)R) : 0u)
				}
			COMPOSE(L.over, focus, 0u)
			int bad = 0;
			for (int y = RY - 2; y < RY + RH + 2; y++)
				for (int x = RX - 2; x < RX + RW + 2; x++) {
					unsigned kk = 0;
					for (unsigned j = 0; j < 4; j++)
						for (unsigned i = 0; i < 4; i++) {
							const long px8 = 8 * (long)(x - RX) + 2 * i + 1, py8 = 8 * (long)(y - RY) + 2 * j + 1;
							kk += lib_inside8(px8, py8, RW, RH, R) &&
							      !lib_inside8(px8 - 8 * kw, py8 - 8 * kw, RW - 2 * kw, RH - 2 * kw, R - kw);
						}
					bad += comp[y][x] != lib_scale16(255, kk);
				}
			if (pass)
				ring_ctl = bad > 0;
			else
				ring_bad = bad;
		}
		CHECK(!ring_bad, "the ring's nine parts: %d pixels differ from the %d x %d ring baked whole", ring_bad, RW, RH);
		printf("row: the ring %d x %d at (%d, %d) from nine parts = baked whole (%d pixels differ)\n", RW, RH, RX, RY,
		       ring_bad);

		/* no art: the focused title's large empty card and a dimmed small one, each against the card baked whole, and
		 * the names at their place (Headline, 40 px in; Title, 28 px in; at the card's foot) */
		struct layers L2 = { { q[0], 0, 4096, false, 0, 0 }, { q[1], 0, 4096, false, 0, 0 }, { q[2], 0, 4096, false, 0, 0 }, { 0 } };
		for (unsigned i = 0; i < 6; i++)
			t[i].tile = -1;
		const struct state s0 = { .sel = 0, .marked = -1 };
		scene(&L2, &f, &g, 1920, 1080, t, 6, &s0, th);
		float empty[4], dime[4];
		ui_tok_rgba(th->empty, empty);
		row_dim(empty, dime);
		int card_bad = 0;
		for (unsigned i = 0; i < 2; i++) {
			const struct row_box r = row_box(0, i);
			memset(comp, 0, sizeof comp);
			const float *col = i ? dime : empty;
			COMPOSE(L2.img, col, 0u)
			COMPOSE(L2.under, col, 0u)
			for (int y = UI_HOME_ROW_Y - 2; y < UI_HOME_ROW_Y + r.w + 2; y++)
				for (int x = r.x - 2; x < r.x + r.w + 2; x++)
					card_bad += comp[y][x] != lib_scale16(255, lib_cover16(x, y, r.x, UI_HOME_ROW_Y, r.w, r.w, (long)g.radius));
		}
#undef COMPOSE
		CHECK(!card_bad, "the empty cards' nine parts: %d pixels differ from the cards baked whole", card_bad);
		const struct row_box r1 = row_box(0, 1);
		CHECK(has_text(&L2.over, &f, UI_HEADLINE, UI_EDGE + ROW_NOART_WIDE,
		               ui_baseline(&f, UI_HEADLINE, UI_HOME_ROW_Y + ROW_FOCUS - ROW_NOART_WIDE - 56), "Title 0") &&
		      has_text(&L2.over, &f, UI_TITLE, r1.x + ROW_NOART_PAD,
		               ui_baseline(&f, UI_TITLE, UI_HOME_ROW_Y + ROW_SMALL - ROW_NOART_PAD - 40), "Title 1"),
		      "the empty cards' names are not at the card's foot");
		printf("row: the empty cards (384 focused, 256 dimmed) from nine parts = baked whole (%d pixels differ), names at "
		       "the foot\n", card_bad);
		free(at.rgba);

		const int s13 = firstless > 0, s14 = ring_ctl, s15 = nodim == 0;
		printf("control first-ignored  %s (%d of 12 cards elsewhere)\n", s13 ? "seen" : "NOT SEEN", firstless);
		printf("control ring-corner    %s (the top-left corner from the top-right one)\n", s14 ? "seen" : "NOT SEEN");
		printf("control dim-ignored    %s (the cards searched at full white: no narrow one found)\n", s15 ? "seen" : "NOT SEEN");
		seen += s13 + s14 + s15;
	}

	/* ---- 11. the backdrop ---- */
	{
		/* the framing: a pseudo-random 64 x 36 picture onto 100 x 50 (the width decides) and 100 x 75 (the height
		 * does); the box 116 % of each, drawn whole by png_cover, then its centre */
		enum { SW = 64, SH = 36 };
		static uint8_t src[SW * SH * 4];
		uint32_t rnd = 12345;
		for (unsigned i = 0; i < SW * SH * 4; i++) {
			rnd = rnd * 1103515245u + 12345u;
			src[i] = (i & 3) == 3 ? 255 : (uint8_t)(rnd >> 16);
		}
		static const unsigned dims[2][2] = { { 100, 50 }, { 100, 75 } };
		int frame_bad = 0, noinset = 0;
		for (unsigned k = 0; k < 2; k++) {
			const unsigned dw = dims[k][0], dh = dims[k][1], bw = dw * 116 / 100, bh = dh * 116 / 100;
			static uint8_t box[116 * 87 * 4], ours[100 * 75 * 4], plain[100 * 75 * 4];
			png_cover(src, SW, SH, box, bw, bh, 50, 50);
			backdrop_cover(src, SW, SH, ours, dw, dh);
			backdrop_cover_inset(src, SW, SH, plain, dw, dh, 0);
			const unsigned ox = (bw - dw) / 2, oy = (bh - dh) / 2;
			for (unsigned y = 0; y < dh; y++)
				for (unsigned x = 0; x < dw; x++) {
					const uint8_t *a = box + ((size_t)(y + oy) * bw + x + ox) * 4, *b = ours + ((size_t)y * dw + x) * 4,
					              *c = plain + ((size_t)y * dw + x) * 4;
					frame_bad += memcmp(a, b, 4) != 0;
					noinset += memcmp(a, c, 4) != 0;
				}
		}
		CHECK(!frame_bad, "the backdrop's framing: %d pixels differ from the 116 %% box cropped", frame_bad);
		printf("backdrop: the framing = object-fit cover into the 116 %% box, centred, cropped (%d pixels differ, "
		       "both axes)\n", frame_bad);

		/* the framing at the real sizes (a 3840 x 2160 pic0 to 1920 x 1080, the units' weights 3.2e14 a pixel): a
		 * picture of one bright colour comes out that colour in every pixel (the area filter's mean of one value).
		 * The 64-bit sums wrapped above ~227 (the author's green regions, 2026-11-17). Control: one pixel summed in 64
		 * bits as before, which must come out wrong */
		int wrap_bad = 0, wrap_ctl = 0;
		{
			enum { BW = 3840, BH = 2160, OW = 1920, OH = 1080 };
			static const uint8_t col[4] = { 253, 241, 230, 255 };
			uint8_t *bsrc = malloc((size_t)BW * BH * 4), *bout = malloc((size_t)OW * OH * 4);
			CHECK(bsrc && bout, "memory");
			for (size_t i = 0; i < (size_t)BW * BH; i++)
				memcpy(bsrc + i * 4, col, 4);
			backdrop_cover(bsrc, BW, BH, bout, OW, OH);
			for (size_t i = 0; i < (size_t)OW * OH; i++)
				wrap_bad += memcmp(bout + i * 4, col, 4) != 0;
			/* the control: destination pixel (0, 0) with the old 64-bit colour sum, the width deciding as in
			 * backdrop_cover_inset (B 116: x0n 8 sw, wn 100 sw, xden B; y0n B sh dw - 100 dh sw, hn 200 dh sw,
			 * yden 2 B dw) */
			const uint64_t B = 116, x0n = 8 * (uint64_t)BW, wn = 100 * (uint64_t)BW, xden = B;
			const uint64_t y0n = B * BH * OW - 100 * (uint64_t)OH * BW, hn = 2 * 100 * (uint64_t)OH * BW, yden = 2 * B * OW;
			const uint64_t ux = xden * OW, uy = yden * OH, x0 = x0n * OW, x1 = x0 + wn, y0 = y0n * OH, y1 = y0 + hn;
			uint64_t sa = 0, sr = 0;
			for (uint64_t sy = y0 / uy; sy * uy < y1; sy++) {
				const uint64_t a0 = sy * uy > y0 ? sy * uy : y0, a1 = (sy + 1) * uy < y1 ? (sy + 1) * uy : y1;
				for (uint64_t sx = x0 / ux; sx * ux < x1; sx++) {
					const uint64_t b0 = sx * ux > x0 ? sx * ux : x0, b1 = (sx + 1) * ux < x1 ? (sx + 1) * ux : x1;
					const uint64_t wa = (a1 - a0) * (b1 - b0) * col[3];
					sa += wa;
					sr += wa * col[0];
				}
			}
			const unsigned r64 = (unsigned)((sr + sa / 2) / sa) & 255u;
			wrap_ctl = r64 != col[0];
			printf("backdrop: a 3840 x 2160 picture of (%u, %u, %u) framed to 1920 x 1080: %d pixels off that colour; "
			       "summed in 64 bits pixel (0, 0)'s red is %u\n", col[0], col[1], col[2], wrap_bad, r64);
			free(bsrc);
			free(bout);
		}
		CHECK(!wrap_bad, "the backdrop at the real sizes: %d pixels off the picture's one colour", wrap_bad);

		/* the scene with a backdrop at 1920 x 1080: the texture's slot 0 (launcher/backdrop.h back_tex_w), the frame a
		 * gradient, the blurred picture after it another pattern; one title */
		const unsigned W = 1920, H = 1080, TW = back_tex_w(W), TH = back_tex_h(H), SY = back_soft_y(0, H);
		const struct lib_geom g = lib_geom_for(H);
		uint8_t *bk = calloc((size_t)TW * TH, 4);
		uint32_t *img = malloc((size_t)W * H * 4), *img2 = malloc((size_t)W * H * 4), *img3 = malloc((size_t)W * H * 4);
		CHECK(bk && img && img2 && img3, "memory");
		for (unsigned y = 0; y < SY + H; y++)
			for (unsigned x = 0; x < TW; x++) {
				uint8_t *p = bk + ((size_t)y * TW + x) * 4;
				const bool fr = y < SY;
				const unsigned yy = fr ? y : y - SY;
				p[0] = (uint8_t)(fr ? x * 255 / (TW - 1) : 255 - x * 255 / (W - 1));
				p[1] = (uint8_t)(fr ? yy * 255 / (SY - 1) : (x * 7 + yy * 3) & 255);
				p[2] = (uint8_t)(fr ? (x + yy) & 255 : yy * 255 / (H - 1));
				p[3] = 255;
			}
		const struct ui_image bim = { bk, TW, TH };
		static struct ui_quad qb[4][4096];
		struct layers L = { { qb[0], 0, 4096, false, 0, 0 }, { qb[1], 0, 4096, false, 0, 0 }, { qb[2], 0, 4096, false, 0, 0 },
		                    { qb[3], 0, 4096, false, 0, 0 } };
		struct title t1[1];
		memset(t1, 0, sizeof t1);
		snprintf(t1[0].name, sizeof t1[0].name, "A title");
		t1[0].tile = -1;
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		const struct state sb = { .sel = 0, .marked = -1, .back_n = 1, .back_a = { 2048 }, .back_title = { 0 } };
		scene(&L, &f, &g, W, H, t1, 1, &sb, th);
		int full_home = 0;
		for (unsigned i = 0; i < L.under.n; i++)
			full_home += L.under.q[i].w == (int)W && L.under.q[i].h == (int)H;
		CHECK(L.back.n == 1 && L.back.q[0].x == 0 && L.back.q[0].y == 0 && L.back.q[0].w == (int)W &&
		      L.back.q[0].h == (int)H && L.back.q[0].u == 0 && L.back.q[0].v == SY && L.back.q[0].rgba[0] == 1 &&
		      L.back.q[0].rgba[1] == 1 && L.back.q[0].rgba[2] == 1 && L.back.q[0].rgba[3] == 1,
		      "the Home's backdrop is not slot 0's blurred picture (back_soft_y), opaque, over the whole window");
		CHECK(!full_home, "the Home with a backdrop: %d full-window rectangles (the scrim is in the blurred frame)",
		      full_home);
		/* the title page at rest: slot 0's blurred picture (made at the page's look, launcher/backdrop.h
		 * back_look_page), opaque, under the page's own scrim at full opacity */
		struct layers LP = { { qb[0], 0, 4096, false, 0, 0 }, { qb[1], 0, 4096, false, 0, 0 }, { qb[2], 0, 4096, false, 0, 0 },
		                     { qb[3], 0, 4096, false, 0, 0 } };
		struct state sp = sb;
		sp.page = true;
		sp.page_f = sp.page_o = 1.0f;
		scene(&LP, &f, &g, W, H, t1, 1, &sp, th);
		CHECK(LP.back.n == 1 && LP.back.q[0].u == 0 && LP.back.q[0].v == SY && LP.back.q[0].rgba[0] == 1 &&
		      LP.back.q[0].rgba[3] == 1 && LP.under.n >= page_scrim_n(W, H) &&
		      (unsigned)(LP.under.q[0].rgba[3] * 2048.0f + 0.5f) == page_scrim_y((unsigned)LP.under.q[0].y, H),
		      "the title page's backdrop is not slot 0's blurred picture under its scrim");
		struct layers L2 = { { qb[0], 0, 4096, false, 0, 0 }, { qb[1], 0, 4096, false, 0, 0 }, { qb[2], 0, 4096, false, 0, 0 },
		                     { qb[3], 0, 4096, false, 0, 0 } };
		scene(&L2, &f, &g, W, H, t1, 1, &sb, th);      /* the Home again: LP shared the lists */
		const uint32_t cb = 0x65010504u;        /* straight alpha, the launcher's word (ui_cpu_test) */
		const uint32_t clear = 0xFF000000u | th->ground.rgb;
		/* the composite of the backdrop alone (the other layers draw nothing on the judged pixels): the blurred frame
		 * as it is. Controls: the sharp frame drawn instead (v 0), and the old flat scrim (ground at 40 %) kept over it */
		static struct ui_quad sq, scq;
		sq = L2.back.q[0];
		sq.u = back_margin(W);
		sq.v = back_sharp_y(0, H);
		struct ui_list sharp_l = { &sq, 1, 1, false, 0, 0 }, none = { NULL, 0, 0, false, 0, 0 };
		scq = (struct ui_quad){ 0 };
		float gr[4];
		ui_tok_rgba(th->ground, gr);
		ui_rect(&(struct ui_list){ &scq, 0, 1, false, 0, 0 }, &f, 0, 0, (int)W, (int)H, (const float[4]){ gr[0], gr[1], gr[2],
		        819 / 2048.0f });
		struct ui_list scrim_old = { &scq, 1, 1, false, 0, 0 };
		/* the scrim samples the font atlas's white block: the atlas for this section only */
		size_t r8_len = 0;
		char *r8 = read_text("shell/font/ui.r8", &r8_len);
		CHECK(r8 && r8_len == (size_t)f.h->atlas_w * f.h->atlas_h, "shell/font/ui.r8 (make it first)");
		if (!r8 || r8_len != (size_t)f.h->atlas_w * f.h->atlas_h)
			return 1;
		f.atlas = (const uint8_t *)r8;
		uint32_t *imgs[3] = { img, img2, img3 };
		const struct ui_list *backs[3] = { &L2.back, &sharp_l, &L2.back }, *scr[3] = { &none, &none, &scrim_old };
		for (unsigned v = 0; v < 3; v++) {
			for (size_t i = 0; i < (size_t)W * H; i++)
				imgs[v][i] = clear;
			CHECK(!ui_reference_img(backs[v], &bim, cb, imgs[v], W, H, W, NULL, NULL) &&
			      !ui_reference(scr[v], &f, cb, imgs[v], W, H, W, NULL), "the backdrop's reference");
		}
		int dmax[3] = { 0, 0, 0 };
		for (unsigned y = 0; y < H; y += 3)
			for (unsigned x = 0; x < W; x += 3) {
				const uint8_t *a = bk + ((size_t)(SY + y) * TW + x) * 4;
				for (unsigned c = 0; c < 3; c++)
					for (unsigned v = 0; v < 3; v++) {
						const int got = (int)(imgs[v][(size_t)y * W + x] >> (16 - 8 * c) & 0xff);
						const int d = abs(got - (int)a[c]);
						if (d > dmax[v])
							dmax[v] = d;
					}
			}
		f.atlas = NULL;
		free(r8);
		CHECK(dmax[0] <= 1, "the backdrop's composite: %d from the blurred frame (tolerance 1)", dmax[0]);
		printf("backdrop: the Home draws the blurred frame opaque, nothing over it: within %d of it (tolerance 1: one "
		       "8-bit rounding); the title page the sharp frame under its scrim\n", dmax[0]);

		/* without a backdrop: nothing behind, no scrim */
		struct layers L0 = { { qb[0], 0, 4096, false, 0, 0 }, { qb[1], 0, 4096, false, 0, 0 }, { qb[2], 0, 4096, false, 0, 0 },
		                     { qb[3], 0, 4096, false, 0, 0 } };
		const struct state s0 = { .sel = 0, .marked = -1 };
		scene(&L0, &f, &g, W, H, t1, 1, &s0, th);
		int full = 0;
		for (unsigned i = 0; i < L0.under.n; i++)
			full += L0.under.q[i].w == (int)W && L0.under.q[i].h == (int)H;
		CHECK(!L0.back.n && !full, "no backdrop: %u backdrop quads and %d full-window rectangles", L0.back.n, full);
		printf("backdrop: without one, nothing behind the row (the ground)\n");

		/* backdrop_load: a pic0.png written here (the 64 x 36 picture) and a folder without one */
		char dir[] = "/tmp/ariel_back_XXXXXX", sub[96], pic[128];
		CHECK(mkdtemp(dir) != NULL, "a temporary folder");
		snprintf(sub, sizeof sub, "%s/sce_sys", dir);
		snprintf(pic, sizeof pic, "%s/pic0.png", sub);
		CHECK(!mkdir(sub, 0700) && !write_png_rgb(pic, src, SW, SH), "writing pic0.png");
		char note[200];
		uint8_t *got = backdrop_load(dir, 100, 50, note, sizeof note);
		static uint8_t want[116 * 58 * 4];      /* the frame: the screen and the box's margin (8 and 4 px) */
		CHECK(back_frame_bytes(100, 50) == sizeof want && !backdrop_frame(src, SW, SH, want, 100, 50), "the frame");
		CHECK(got && !memcmp(got, want, sizeof want), "backdrop_load: not the framed picture (%s)", note);
		printf("backdrop: backdrop_load reads pic0.png and frames it (%s)\n", note);
		free(got);

		/* the worker: A (with pic0) then at once B (none): only B's answer is handed over */
		char empty_dir[] = "/tmp/ariel_noback_XXXXXX";
		CHECK(mkdtemp(empty_dir) != NULL, "a temporary folder");
		got = backdrop_load(empty_dir, 100, 50, note, sizeof note);
		CHECK(!got && strstr(note, "no readable"), "a folder without pic0.png: %s", note);
		/* the worker (the cache's thread): folder A planned, read once and taken; the same plan again reads nothing;
		 * then folder B (no pic0) planned first: its take answers none, never A's picture that is in the cache */
		static struct backdrop_worker bwk;
		CHECK(!backdrop_start(&bwk, 100, 50, NULL), "the worker");
		int older = 0;
		const uint8_t *wr = NULL;
		bool took = false;
		const char *pa[1] = { dir }, *pb[2] = { empty_dir, dir };
		backdrop_want(&bwk, pa, 1);
		for (unsigned i = 0; i < 2000 && !(took = backdrop_take(&bwk, dir, &wr, note, sizeof note)); i++)
			usleep(1000);
		CHECK(took && wr && !memcmp(wr, want, sizeof want), "the worker: folder A's backdrop");
		backdrop_want(&bwk, pa, 1);             /* the same plan again: no new read */
		usleep(20000);
		pthread_mutex_lock(&bwk.mu);
		const unsigned loads_a = bwk.loads;
		older = back_cache_find(&bwk.c, dir) >= 0;      /* A's picture there when B is asked (the control) */
		pthread_mutex_unlock(&bwk.mu);
		CHECK(loads_a == 1, "the worker: %u reads for one folder planned twice", loads_a);
		backdrop_want(&bwk, pb, 2);
		took = false;
		for (unsigned i = 0; i < 2000 && !(took = backdrop_take(&bwk, empty_dir, &wr, note, sizeof note)); i++)
			usleep(1000);
		CHECK(took && !wr && strstr(note, "no readable"), "the worker: folder B answered with a picture (%s)", note);
		pthread_mutex_lock(&bwk.mu);
		const unsigned loads_b = bwk.loads;
		pthread_mutex_unlock(&bwk.mu);
		CHECK(loads_b == 2, "the worker: %u reads for two folders (A read again?)", loads_b);
		CHECK(backdrop_take(&bwk, "", &wr, note, sizeof note) && !wr, "the worker: a title with no folder");
		backdrop_stop(&bwk);
		printf("backdrop: the worker reads each planned folder once and hands the one asked for (%u reads; %s)\n",
		       loads_b, note);
		unlink(pic);
		rmdir(sub);
		rmdir(dir);
		rmdir(empty_dir);
		free(bk);
		free(img);
		free(img2);
		free(img3);

		const int s16 = noinset > 0, s17 = dmax[1] > 1, s18 = dmax[2] > 1, s19 = older;
		printf("control inset-ignored  %s (%d pixels off the 116 %% box)\n", s16 ? "seen" : "NOT SEEN", noinset);
		printf("control sharp-frame    %s (%d from the blurred frame)\n", s17 ? "seen" : "NOT SEEN", dmax[1]);
		printf("control scrim-kept     %s (%d from the blurred frame)\n", s18 ? "seen" : "NOT SEEN", dmax[2]);
		printf("control older-waiting  %s (folder A's picture was in the cache when folder B was taken: a take that "
		       "ignored the folder asked for would have handed it)\n", s19 ? "seen" : "NOT SEEN");
		seen += s16 + s17 + s18 + s19;
		printf("control sums-64bit     %s (the old 64-bit sum of a bright pixel wrapped)\n", wrap_ctl ? "seen" : "NOT SEEN");
		seen += wrap_ctl;
	}

	/* ---- 12. the Library's grid and the navigation (launcher/home.h grid_box, library_scene, ui_nav; step (d)) ---- */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "shell/design/home.html");
		static const char *const rules[] = {
			".gridwrap { position: absolute; left: 0; top: 240px; width: 1920px; height: 620px; overflow: hidden;",
			".lgrid { position: absolute; left: 0; top: 24px; width: 1920px;",
			".lc { position: absolute; width: 268px; height: 268px; border-radius: var(--r-card); overflow: hidden;",
			".lc .noart { position: absolute; inset: 0; display: flex; align-items: flex-end; padding: 24px; font-weight: 600; }",
			".lc.focus { box-shadow: 0 24px 56px rgba(0,0,0,.55); transform: scale(1.04); z-index: 1; }",
			".lgrid:not(.unfocused) .lc:not(.focus) { filter: brightness(.82); }",
			".lring { position: absolute; width: 299px; height: 299px; border-radius: var(--r-ring); border: 4px solid var(--accent);",
			".footscrim { position: absolute; left: -400px; right: -400px; top: 740px; height: 340px; pointer-events: none;",
			"background: linear-gradient(180deg, transparent, color-mix(in srgb, var(--ground) 92%, transparent) 30%); }",
			".libinfo { left: 96px; top: 836px; width: 1200px; }",
			"<div class=\"t48\" id=\"lib-name\"></div>",
			"<div class=\"t28 dim\" id=\"lib-facts\" style=\"margin-top:6px\"></div>",
			".libempty { left: 96px; top: 320px; width: 1400px; display: none; }",
			"<div class=\"t32 dim\" id=\"libempty-p\" style=\"margin-top:16px\"></div>",
			"[\"No titles yet\", \"Titles listed in titles.conf appear here.\"],",
			"const COLS = 6, CW = 268, CH = 268, CG = 24;",
			"if (i >= 0) { el.style.left = 96 + (i % COLS) * (CW + CG) + \"px\"; el.style.top = Math.floor(i / COLS) * (CH + CG) + \"px\"; }",
			"lgrid.style.transform = `translateY(${-row * (CH + CG)}px)`;",
			"ring.style.left = 96 + (lib.sel % COLS) * (CW + CG) - 15 + \"px\";",
			"ring.style.top = row * (CH + CG) - 15 + \"px\";",
			"lgrid.classList.toggle(\"unfocused\", st.zone !== \"grid\" || !list.length);",
			".tab.current { background: var(--line); color: var(--ink); }",
			".tab.focused { background: var(--accent); color: var(--ground); }",
			".zone-bar .ring { opacity: 0; }",
			/* the navigation's rules ui_nav follows */
			"if (dy < 0 && st.zone === \"row\") { st.zone = \"bar\"; st.bar = st.sec; moved = true; }",
			"if (dy > 0 && st.bar !== st.sec) { switchSection(st.bar - st.sec); return; }",
			"if (dy < 0 && st.bar <= 2) { if (repeat) return; st.barFrom = st.bar; st.bar = 4; beep(); drawBar(); return; }",
			"if (repeat && st.bar <= 2 && n >= 3) return;",
			"el.classList.toggle(\"under\", st.zone === \"bar\" && st.bar <= 2 && !pm.open && !um.open && +el.dataset.sec === st.sec && st.bar !== st.sec));",
			".tab.under { text-decoration: underline; text-decoration-thickness: 2px; text-underline-offset: 6px; }",
			"const v = pm.open || um.open ? null : st.bar >= 3 ? \"Select\" : st.bar !== st.sec ? \"Open\" : hasContent ? \"Select\" : null;",
			".zone-bar .view .hints { display: none; }",
			"if (dy > 0 && st.bar >= 3) { st.bar = st.barFrom ?? st.sec; beep(); drawBar(); return; }",
			"else if (st.bar !== st.sec) switchSection(st.bar - st.sec);   // the focused tab becomes the section",
			"st.bar = n; beep(); drawBar();",
			"if (dy < 0 && lib.sel < COLS) { st.zone = \"tools\"; lib.tool = lib.filter; beep(); layoutLib(); return; }",
			"if (dx) { const c = (lib.sel % COLS) + dx; if (c < 0 || c >= COLS) return; n = lib.sel + dx; }",
			"if (Math.floor(lib.sel / COLS) === Math.floor((list.length - 1) / COLS)) return;",
			"n = list.length - 1;          // down into a shorter last row: its last title",
			"const n = Math.min(SECTIONS - 1, Math.max(0, st.sec + d));",
			"st.zone = n === 0 ? (titles.length ? \"row\" : \"bar\") : n === 2 ? \"rail\" : (libList().length ? \"grid\" : \"tools\");",
			"if (st.sec === 1 && st.zone === \"grid\") { st.zone = \"tools\"; lib.tool = lib.filter; beep(); layoutLib(); return; }",
			"if (st.zone === \"bar\") { st.bar = st.sec; enterContent(); }",
		};
		int rmiss = 0;
		for (unsigned i = 0; i < sizeof rules / sizeof rules[0]; i++)
			if (!home || !strstr(home, rules[i])) {
				rmiss++;
				printf("FAIL: home.html has no \"%s\"\n", rules[i]);
			}
		CHECK(!rmiss, "the grid's rules: %d of %u missing", rmiss, (unsigned)(sizeof rules / sizeof rules[0]));
		free(home);
		CHECK(GRID_COLS == 6 && GRID_SIDE == 268 && GRID_PITCH == 268 + 24 && GRID_WIN_Y == 240 && GRID_WIN_H == 620 &&
		      GRID_Y == 240 + 24 && GRID_NOART_PAD == 24 && LIB_NAME_Y == 836 && LIB_FACTS_GAP == 6 && LIB_EMPTY_Y == 320 &&
		      LIB_EMPTY_GAP == 16 && SCRIM_Y == 740 && SCRIM_RAMP == 340 * 30 / 100 && SCRIM_A100 == 92,
		      "the grid's constants are not the rules'");
		const struct lib_geom g = lib_geom_for(1080);
		const int lo = (int)(g.lift - g.grid) / 2, o = (int)(g.gap + g.ring_w);
		CHECK(g.grid == 268 && g.lift == 279 && lo == 5 && o == 10, "the grid's geometry at 1080: %u %u %d %d", g.grid,
		      g.lift, lo, o);

		/* the boxes against Edge's ("box l<sel>card<i>", "l<sel>ring", the focus on the first title and on the eighth):
		 * the covers not lifted and the ring exactly (whole pixels); the lifted one within 1 px an edge (Edge's
		 * 268 x 1.04 = 278.72 at 268 x .02 = 5.36 out, ours 279 at 5 out: its edges 0.36 and 0.64 off); the brightness
		 * as the row's (ROW_DIM / 2048 within half a step of .82) */
		int bbad = 0, nb = 0, unlifted_far = 0;
		double lmax = 0;
		for (unsigned sel = 0; sel <= 7; sel += 7) {
			for (unsigned i = 0; i < 8; i++) {
				char nm[16];
				snprintf(nm, sizeof nm, "l%ucard%u", sel, i);
				const struct m_box *b = find_box(&m, nm);
				const struct grid_box r = grid_box(sel, i);
				const bool lift = i == sel;
				const double x = r.x - (lift ? lo : 0), y = r.y - (lift ? lo : 0), s = lift ? g.lift : g.grid;
				const double want = lift ? 1.0 : ROW_DIM / 2048.0;
				nb++;
				if (!b) {
					bbad++;
					printf("FAIL: %s missing in home-1920.txt\n", nm);
					continue;
				}
				const double d = fmax(fmax(fabs(b->x - x), fabs(b->y - y)),
				                      fmax(fabs(b->x + b->w - x - s), fabs(b->y + b->h - y - s)));
				if (lift && d > lmax)
					lmax = d;
				if ((lift ? d > 1.0 : d != 0) || fabs(b->bright - want) > 0.5 / 2048) {
					bbad++;
					printf("FAIL: %s: ours %.0f %.0f %.0f %.4f, Edge's %.3f %.3f %.3f %.4f\n", nm, x, y, s, want, b->x,
					       b->y, b->w, b->bright);
				}
				/* control: the focused cover not lifted (at its grid box, 268) */
				if (lift)
					unlifted_far += fmax(fabs(b->x - r.x), fabs(b->x + b->w - r.x - GRID_SIDE)) > 1.0;
			}
			char nm[16];
			snprintf(nm, sizeof nm, "l%uring", sel);
			const struct m_box *b = find_box(&m, nm);
			const struct grid_box r = grid_box(sel, sel);
			nb++;
			if (!b || b->x != r.x - lo - o || b->y != r.y - lo - o || b->w != g.lift + 2 * o || b->h != g.lift + 2 * o) {
				bbad++;
				printf("FAIL: %s: not 10 px around the lifted cover\n", nm);
			}
		}
		const struct m_box *gw = find_box(&m, "gridwrap"), *fs = find_box(&m, "footscrim");
		nb += 2;
		bbad += !gw || gw->x != 0 || gw->y != GRID_WIN_Y || gw->w != 1920 || gw->h != GRID_WIN_H;
		/* the scrim reaches both sides of the widest screen drawn, 2560 x 1080 (320 px a side beyond the grid) */
		bbad += !fs || fs->y != SCRIM_Y || fs->h != 340 || fs->x > -320 || fs->x + fs->w < 1920 + 320;
		CHECK(!bbad, "the grid's boxes: %d of %d differ from Edge's", bbad, nb);
		printf("grid: %d boxes equal Edge's (the lifted cover within %.2f px, tolerance 1), the others at brightness "
		       "%u / 2048\n", nb, lmax, ROW_DIM);
		/* the name and the facts on Edge's baselines */
		const struct m_elem *en = find_elem(&m, "libname"), *ef = find_elem(&m, "libfacts");
		const int nbase = ui_baseline(&f, UI_HEADLINE, LIB_NAME_Y),
		          fbase = ui_baseline(&f, UI_LABEL, LIB_NAME_Y + (int)ui_styles[UI_HEADLINE].line + LIB_FACTS_GAP);
		CHECK(en && ef && en->top == LIB_NAME_Y && en->base == nbase && en->size == 48 && en->weight == 600 &&
		      ef->base == fbase && ef->size == 28 && ef->weight == 400,
		      "the Library's name and facts: ours %d and %d, Edge's %.3f and %.3f", nbase, fbase, en ? en->base : -1,
		      ef ? ef->base : -1);
		printf("grid: the name's baseline %d and the facts' %d = Edge's\n", nbase, fbase);

		/* the scene at 1920 x 1080: 14 titles with art, the focus on the eighth (the second row at the top). Rows 1
		 * and 2 drawn (8 covers), row 0 above the window not; each one quad of its own art, the focused one the lifted
		 * art at its lifted box, white, the others the grid's art dimmed; the ring from nine parts = baked whole */
		struct lib_atlas at;
		CHECK(!lib_atlas_build(&at, &g, NULL, 0), "the atlas");
		static struct ui_quad q[3][8192];
		struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { 0 } };
		enum { NT = 14 };
		struct title t[NT];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < NT; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			snprintf(t[i].facts, sizeof t[i].facts, "Facts %u", i);
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		struct state s7 = { .sel = 0, .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .lsel = 7 };
		scene(&L, &f, &g, 1920, 1080, t, NT, &s7, th);
		float white[4] = { 1, 1, 1, 1 }, dimw[4], focus[4], ground[4], ink[4];
		row_dim(white, dimw);
		ui_tok_rgba(th->focus, focus);
		ui_tok_rgba(th->ground, ground);
		ui_tok_rgba(th->ink, ink);
		int cbad = 0;
		for (unsigned i = 0; i < NT; i++) {
			const struct grid_box r = grid_box(7, i);
			const bool lift = i == 7;
			const int x = r.x - (lift ? lo : 0), y = r.y - (lift ? lo : 0), sd = (int)(lift ? g.lift : g.grid);
			unsigned u, v;
			lib_card_xy(&g, i, lift ? LIB_CARD_LIFT : LIB_CARD_GRID, &u, &v);
			int found = 0, any = 0;
			for (unsigned k = 0; k < L.img.n; k++) {
				const struct ui_quad *qq = &L.img.q[k];
				const unsigned ku = qq->u, kv = qq->v;
				unsigned gu, gv;
				lib_card_xy(&g, i, LIB_CARD_GRID, &gu, &gv);
				any += (ku == u && kv == v) || (ku == gu && kv == gv);
				found += qq->x == x && qq->y == y && qq->w == sd && qq->h == sd && ku == u && kv == v &&
				         !memcmp(qq->rgba, lift ? white : dimw, sizeof white);
			}
			const bool shown = i >= 6;
			cbad += shown ? found != 1 : any != 0;
		}
		CHECK(!cbad, "the grid's covers: %d of %d not as their box says (row 0 not drawn)", cbad, NT);
		/* the ring: its focus-coloured quads (corners in the image layer, the stroke in the text layer) composed */
		static uint8_t comp[1080][1920];
		memset(comp, 0, sizeof comp);
		const struct ui_list *rl[2] = { &L.img, &L.over };
		for (unsigned li = 0; li < 2; li++)
			for (unsigned k = 0; k < rl[li]->n; k++) {
				const struct ui_quad *qq = &rl[li]->q[k];
				if (memcmp(qq->rgba, focus, sizeof focus))
					continue;
				for (int yy = 0; yy < qq->h; yy++)
					for (int xx = 0; xx < qq->w; xx++) {
						const int X = qq->x + xx, Y = qq->y + yy;
						if (X >= 0 && Y >= 0 && X < 1920 && Y < 1080)
							comp[Y][X] = qq->solid ? 255
							                       : at.rgba[((size_t)(qq->v + (unsigned)yy) * at.w + qq->u + (unsigned)xx) * 4 + 3];
					}
			}
		const struct grid_box r7 = grid_box(7, 7);
		const int RX = r7.x - lo - o, RY = r7.y - lo - o, RW = (int)g.lift + 2 * o, kw = (int)g.ring_w, R = (int)g.ring_r;
		int ring_bad = 0;
		for (int y = RY - 2; y < RY + RW + 2; y++)
			for (int x = RX - 2; x < RX + RW + 2; x++) {
				unsigned kk = 0;
				for (unsigned j = 0; j < 4; j++)
					for (unsigned i = 0; i < 4; i++) {
						const long px8 = 8 * (long)(x - RX) + 2 * i + 1, py8 = 8 * (long)(y - RY) + 2 * j + 1;
						kk += lib_inside8(px8, py8, RW, RW, R) &&
						      !lib_inside8(px8 - 8 * kw, py8 - 8 * kw, RW - 2 * kw, RW - 2 * kw, R - kw);
					}
				ring_bad += comp[y][x] != lib_scale16(255, kk);
			}
		CHECK(!ring_bad, "the grid's ring: %d pixels differ from the %d x %d ring baked whole", ring_bad, RW, RW);
		CHECK(has_text(&L.over, &f, UI_HEADLINE, UI_EDGE, nbase, "Title 7") &&
		      has_text(&L.over, &f, UI_LABEL, UI_EDGE, fbase, "Facts 7"), "the Library's name and facts not drawn");
		printf("grid: 8 covers of 14 drawn (rows 1 and 2), each one quad at its box (the focused lifted, %u px, the others "
		       "dimmed); the ring %d x %d from nine parts = baked whole (%d pixels differ); name and facts drawn\n",
		       g.lift, RW, RW, ring_bad);

		/* the foot scrim: per screen line one ground rectangle the window's width, its alpha the gradient at the line's
		 * centre (0 to .92 over 740..842, then .92), in the text layer above the second row's foot (y 824) and in the
		 * solid layer under it; a line drawn twice or missed counts */
		int scrim_bad = 0, scrim_flat = 0;
		for (unsigned y = 0; y < 1080; y++) {
			double tt = ((double)y + 0.5 - 740.0) / (340 * 0.30);
			tt = tt < 0 ? 0 : tt > 1 ? 1 : tt;
			const unsigned want = (unsigned)(0.92 * tt * 2048.0 + 0.5), flat = y >= 740 ? (unsigned)(0.92 * 2048 + 0.5) : 0;
			unsigned got = 0, n = 0;
			const struct ui_list *lst = y < 824 ? &L.over : &L.under, *other = y < 824 ? &L.under : &L.over;
			for (unsigned k = 0; k < lst->n; k++) {
				const struct ui_quad *qq = &lst->q[k];
				if (qq->solid && qq->x == 0 && qq->w == 1920 && (int)y >= qq->y && (int)y < qq->y + qq->h &&
				    !memcmp(qq->rgba, ground, sizeof(float[3]))) {
					got = (unsigned)(qq->rgba[3] * 2048.0f + 0.5f);
					n++;
				}
			}
			for (unsigned k = 0; k < other->n; k++) {
				const struct ui_quad *qq = &other->q[k];
				n += qq->solid && qq->x == 0 && qq->w == 1920 && (int)y >= qq->y && (int)y < qq->y + qq->h &&
				     !memcmp(qq->rgba, ground, sizeof(float[3])) && qq->rgba[3] < 1.0f;
			}
			scrim_bad += want ? (n != 1 || got != want) : n != 0;
			scrim_flat += want != flat;
		}
		CHECK(!scrim_bad, "the foot scrim: %d lines differ from the gradient", scrim_bad);
		printf("grid: the foot scrim, 1080 lines = the gradient at each line's centre (%d differ)\n", scrim_bad);

		/* the bar has the focus: no cover lifted, ringed or dimmed (.lgrid.unfocused); the Library's tab in the focus
		 * token, its text in ground; Home's dim */
		struct layers LB = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { 0 } };
		struct state sb = s7;
		sb.zone = ZONE_BAR;
		scene(&LB, &f, &g, 1920, 1080, t, NT, &sb, th);
		int bar_bad = 0, bar_dimmed = 0;
		for (unsigned i = 6; i < NT; i++) {
			const struct grid_box r = grid_box(7, i);
			unsigned u, v;
			lib_card_xy(&g, i, LIB_CARD_GRID, &u, &v);
			int found = 0;
			for (unsigned k = 0; k < LB.img.n; k++) {
				const struct ui_quad *qq = &LB.img.q[k];
				if (qq->x == r.x && qq->y == r.y && qq->w == GRID_SIDE && qq->u == u && qq->v == v) {
					found += !memcmp(qq->rgba, white, sizeof white);
					bar_dimmed += !memcmp(qq->rgba, dimw, sizeof dimw);
				}
			}
			bar_bad += found != 1;
		}
		for (unsigned k = 0; k < LB.img.n + LB.over.n; k++) {     /* nothing in the focus colour but the tab */
			const struct ui_quad *qq = k < LB.img.n ? &LB.img.q[k] : &LB.over.q[k - LB.img.n];
			bar_bad += !memcmp(qq->rgba, focus, sizeof focus) && qq->y > UI_BAR_Y + 60;
		}
		char stx[64];
		status_text(&sb, stx, sizeof stx);
		const struct bar_pos bp = bar_pos(&f, stx);
		float dim[4];
		ui_tok_rgba(th->dim, dim);
		struct ui_quad tq[64];
		struct ui_list tl = { tq, 0, 64, false, 0, 0 };
		ui_text(&tl, &f, UI_BODY, bp.text_x[1], bp.tab_base, bar_tabs[1], ground);
		int tab_found = 0;
		for (unsigned k = 0; k < LB.img.n; k++)
			tab_found += LB.img.q[k].x == bp.tab_x[1] && LB.img.q[k].y == UI_BAR_Y + UI_BAR_PAD &&
			             !memcmp(LB.img.q[k].rgba, focus, sizeof focus);
		bool lib_ground = has_text(&LB.over, &f, UI_BODY, bp.text_x[1], bp.tab_base, bar_tabs[1]);
		for (unsigned k = 0; k < LB.over.n && lib_ground; k++)
			if (LB.over.q[k].x == tq[0].x && LB.over.q[k].y == tq[0].y && LB.over.q[k].u == tq[0].u)
				lib_ground = !memcmp(LB.over.q[k].rgba, ground, sizeof ground);
		CHECK(!bar_bad && !bar_dimmed && tab_found == 1 && lib_ground, "the bar focused: %d covers or marks wrong, the tab's pill %d, its "
		      "text in ground %d", bar_bad, tab_found, lib_ground);
		printf("grid: with the bar focused, 8 covers white, none lifted or ringed; the Library's tab in focus, its text "
		       "in ground\n");

		/* Home with the bar focused: the ring hidden */
		struct layers LH = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { 0 } };
		struct state sh = { .sel = 2, .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR };
		scene(&LH, &f, &g, 1920, 1080, t, NT, &sh, th);
		int home_focus = 0;
		for (unsigned k = 0; k < LH.img.n + LH.over.n; k++) {
			const struct ui_quad *qq = k < LH.img.n ? &LH.img.q[k] : &LH.over.q[k - LH.img.n];
			home_focus += !memcmp(qq->rgba, focus, sizeof focus) && qq->y > UI_BAR_Y + 60;
		}
		CHECK(!home_focus, "Home with the bar focused: %d quads in the ring's colour", home_focus);

		/* Home current, Settings' tab focused (the author, 2026-12-02: the directions move the bar's focus, the section
		 * stays): Home's tab in the line token with ink text, Settings' in the focus token with ground text, the
		 * Library's dim; one pill of each. Control: the focus drawn on the current tab (the rule before) */
		{
			float tl_line[4], tl_focus[4], tl_ink[4], tl_ground[4], tl_dim[4];
			ui_tok_rgba(th->line, tl_line);
			ui_tok_rgba(th->has_focus ? th->focus : th->ink, tl_focus);
			ui_tok_rgba(th->ink, tl_ink);
			ui_tok_rgba(th->ground, tl_ground);
			ui_tok_rgba(th->dim, tl_dim);
			struct layers LT = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 },
			                     { q[2], 0, 8192, false, 0, 0 }, { 0 } };
			struct state st2 = { .sel = 2, .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR, .bar_tab = SEC_SETTINGS + 1 };
			scene(&LT, &f, &g, 1920, 1080, t, NT, &st2, th);
			char stt[64];
			status_text(&st2, stt, sizeof stt);
			const struct bar_pos tp = bar_pos(&f, stt);
			int pill_at[BAR_NTABS][2] = { { 0 } };  /* [tab][0 line, 1 focus] */
			for (unsigned k = 0; k < LT.img.n; k++) {
				const struct ui_quad *qq = &LT.img.q[k];
				for (unsigned i = 0; i < BAR_NTABS; i++)
					if (qq->x == tp.tab_x[i] && qq->y == UI_BAR_Y + UI_BAR_PAD) {
						pill_at[i][0] += !memcmp(qq->rgba, tl_line, sizeof tl_line);
						pill_at[i][1] += !memcmp(qq->rgba, tl_focus, sizeof tl_focus);
					}
			}
			const float *want_txt[BAR_NTABS] = { tl_ink, tl_dim, tl_ground };
			int txt_bad = 0;
			for (unsigned i = 0; i < BAR_NTABS; i++) {
				struct ui_quad tq2[64];
				struct ui_list tl2 = { tq2, 0, 64, false, 0, 0 };
				ui_text(&tl2, &f, UI_BODY, tp.text_x[i], tp.tab_base, bar_tabs[i], tl_ink);
				int hit = 0;
				for (unsigned k = 0; k < LT.over.n; k++)
					if (LT.over.q[k].x == tq2[0].x && LT.over.q[k].y == tq2[0].y && LT.over.q[k].u == tq2[0].u)
						hit += !memcmp(LT.over.q[k].rgba, want_txt[i], 4 * sizeof(float));
				txt_bad += hit != 1;
			}
			const bool pills_ok = pill_at[0][0] == 1 && pill_at[0][1] == 0 && pill_at[1][0] == 0 && pill_at[1][1] == 0 &&
			                      pill_at[2][0] == 0 && pill_at[2][1] == 1;
			CHECK(pills_ok && !txt_bad, "the bar's focus on another tab: Home's pill line %d focus %d, Settings' line %d "
			      "focus %d, the Library's %d %d; %d texts in the wrong colour", pill_at[0][0], pill_at[0][1],
			      pill_at[2][0], pill_at[2][1], pill_at[1][0], pill_at[1][1], txt_bad);
			/* control: the same state with the focus on the current tab draws a different bar */
			struct layers LC = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 },
			                     { q[2], 0, 8192, false, 0, 0 }, { 0 } };
			struct state sc2 = st2;
			sc2.bar_tab = 0;
			scene(&LC, &f, &g, 1920, 1080, t, NT, &sc2, th);
			int cur_focus = 0, set_focus = 0;
			for (unsigned k = 0; k < LC.img.n; k++) {
				const struct ui_quad *qq = &LC.img.q[k];
				if (qq->y == UI_BAR_Y + UI_BAR_PAD && !memcmp(qq->rgba, tl_focus, sizeof tl_focus)) {
					cur_focus += qq->x == tp.tab_x[0];
					set_focus += qq->x == tp.tab_x[2];
				}
			}
			const int s_tabcur = cur_focus == 1 && set_focus == 0;
			printf("control focus-on-current %s (the focus on the current tab: Home's pill %d, Settings' %d in focus)\n",
			       s_tabcur ? "seen" : "NOT SEEN", cur_focus, set_focus);
			seen += s_tabcur;
			printf("bar: Settings' tab focused over Home: Home's pill current, Settings' focused, texts ink / dim / ground\n");
		}

		/* the review of 2026-12-02: the current tab underlined in ink under another's focus (2 px, 6 px below its
		 * baseline, its text's width); the bar's hint names the bottom button's action and the sections' own hints
		 * are not drawn under it. Controls: no underline with the focus on the current tab; Home's "Play" drawn with
		 * the focus in the row (has_text sees a hint) */
		{
			float ul_ink[4];
			ui_tok_rgba(th->ink, ul_ink);
			char stu[64];
			struct state su = { .sel = 2, .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR, .bar_tab = SEC_SETTINGS + 1 };
			status_text(&su, stu, sizeof stu);
			const struct bar_pos up = bar_pos(&f, stu);
			const int ul_w = ui_text_width(&f, UI_BODY, bar_tabs[0]);
			int ul_found[2] = { 0, 0 };
			for (unsigned pass = 0; pass < 2; pass++) {
				struct layers LU = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 },
				                     { q[2], 0, 8192, false, 0, 0 }, { 0 } };
				struct state sv = su;
				sv.bar_tab = pass ? 0 : SEC_SETTINGS + 1;
				scene(&LU, &f, &g, 1920, 1080, t, NT, &sv, th);
				for (unsigned k = 0; k < LU.over.n; k++) {
					const struct ui_quad *qq = &LU.over.q[k];
					ul_found[pass] += qq->solid && qq->x == up.text_x[0] && qq->y == up.tab_base + BAR_CUR_LINE_DY &&
					                  qq->w == ul_w && qq->h == BAR_CUR_LINE_H && !memcmp(qq->rgba, ul_ink, sizeof ul_ink);
				}
			}
			CHECK(ul_found[0] == 1, "the current tab's underline under another's focus: %d found", ul_found[0]);
			const int s_ul = ul_found[1] == 0;
			printf("control underline-always %s (with the focus on the current tab: %d underlines)\n",
			       s_ul ? "seen" : "NOT SEEN", ul_found[1]);
			seen += s_ul;

			/* the hint's verb in each state of the bar */
			struct state hv = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR };
			int hv_bad = 0;
			const char *v = bar_hint_verb(&hv, 2);
			hv_bad += !v || strcmp(v, BAR_HINT_SELECT);
			hv_bad += bar_hint_verb(&hv, 0) != NULL;        /* nothing to enter */
			hv.bar_tab = SEC_LIBRARY + 1;
			v = bar_hint_verb(&hv, 0);
			hv_bad += !v || strcmp(v, BAR_HINT_OPEN);
			hv.pwr_on = true;
			v = bar_hint_verb(&hv, 2);
			hv_bad += !v || strcmp(v, BAR_HINT_SELECT);
			power_open(&hv.pwr);
			hv_bad += bar_hint_verb(&hv, 2) != NULL;        /* the menu open: its own rows */
			struct state hc = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT };
			hv_bad += bar_hint_verb(&hc, 2) != NULL;
			CHECK(!hv_bad, "the bar's hint verbs: %d of 6 wrong", hv_bad);

			/* drawn: Home with Settings' tab focused shows "Open", not "Play"; the row focused shows "Play" */
			const struct home_text_pos hp = home_text_pos(&f);
			const struct hint oh[1] = { { PROMPT_OK, BAR_HINT_OPEN } };
			struct hint_pos ohp[1];
			hint_row(&f, oh, 1, ohp);
			struct layers LO = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 },
			                     { q[2], 0, 8192, false, 0, 0 }, { 0 } };
			scene(&LO, &f, &g, 1920, 1080, t, NT, &su, th);
			const bool open_on = has_text(&LO.over, &f, UI_LABEL, ohp[0].verb_x, hint_base(&f), BAR_HINT_OPEN);
			const bool open_look = hints_ok(&LO, &f, &g, 0, &(struct want_hint){ BAR_HINT_OPEN, PROMPT_CROSS }, 1);
			const bool play_on_bar = has_text(&LO.over, &f, UI_LABEL, hp.hints_x, hp.hints_base, HOME_HINTS);
			struct layers LP = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 },
			                     { q[2], 0, 8192, false, 0, 0 }, { 0 } };
			struct state sp = su;
			sp.zone = ZONE_CONTENT;
			sp.bar_tab = 0;
			scene(&LP, &f, &g, 1920, 1080, t, NT, &sp, th);
			const int s_play = has_text(&LP.over, &f, UI_LABEL, hp.hints_x, hp.hints_base, HOME_HINTS);
			CHECK(open_look && hints_ok(&LP, &f, &g, 0, &(struct want_hint){ HOME_HINTS, PROMPT_CROSS }, 1),
			      "the bar's and the row's hints: the cross beside Open (%d) and Play", open_look);
			CHECK(open_on && !play_on_bar, "the bar's hint drawn: Open %d, Home's Play under the bar %d", open_on,
			      play_on_bar);
			printf("control play-in-row    %s (Home's Play found with the focus in the row: has_text sees a hint)\n",
			       s_play ? "seen" : "NOT SEEN");
			seen += s_play;
			printf("bar: the current tab underlined under another's focus; hint verbs Open / Select / none (6 states)\n");
		}

		/* the review of 2026-12-02: a held direction's repeat never takes the focus from a tab to the power button
		 * (up from the row stops on the tab; right past Settings' tab), a fresh press does; repeats still move between
		 * tabs. Control: the same held sequence with the repeat flag ignored lands on the button */
		{
			int rp_bad = 0, rp_ctl = 0;
			for (unsigned pass = 0; pass < 2; pass++) {
				const bool rep = pass == 0;     /* pass 1: the control, repeats seen as presses */
				struct state r = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .nav_repeat = rep };
				struct state x = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR, .bar_tab = SEC_LIBRARY + 1,
				                   .nav_repeat = rep };
				const enum ui_nav_res r1 = ui_nav(&r, 2, 0, -1, 0, false, false);    /* row -> tab */
				const enum ui_nav_res r2 = ui_nav(&r, 2, 0, -1, 0, false, false);    /* tab -> button? */
				const enum ui_nav_res x1 = ui_nav(&x, 2, 1, 0, 0, false, false);     /* Library -> Settings */
				const enum ui_nav_res x2 = ui_nav(&x, 2, 1, 0, 0, false, false);     /* Settings -> button? */
				if (rep) {
					rp_bad += r1 != NAV_MOVED || r.zone != ZONE_BAR || r2 != NAV_NONE || r.pwr_on;
					rp_bad += x1 != NAV_MOVED || bar_focused(&x) != SEC_SETTINGS || x2 != NAV_NONE || x.pwr_on;
					r.nav_repeat = x.nav_repeat = false;            /* a fresh press does */
					rp_bad += ui_nav(&r, 2, 0, -1, 0, false, false) != NAV_MOVED || !r.pwr_on;
					rp_bad += ui_nav(&x, 2, 1, 0, 0, false, false) != NAV_MOVED || !x.pwr_on;
				} else {
					rp_ctl = r.pwr_on && x.pwr_on;
				}
			}
			/* up from the Library's tab (Home current), down: the Library's tab again; R1 from the bar with another tab
			 * focused: the next section after the current one, its content, the bar's focus reset */
			struct state ud = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR, .bar_tab = SEC_LIBRARY + 1 };
			rp_bad += ui_nav(&ud, 2, 0, -1, 0, false, false) != NAV_MOVED || !ud.pwr_on ||
			          ui_nav(&ud, 2, 0, 1, 0, false, false) != NAV_MOVED || ud.pwr_on || bar_focused(&ud) != SEC_LIBRARY ||
			          ud.sec != SEC_HOME;
			struct state sb2 = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_BAR, .bar_tab = SEC_SETTINGS + 1 };
			rp_bad += ui_nav(&sb2, 2, 0, 0, 1, false, false) != NAV_MOVED || sb2.sec != SEC_LIBRARY ||
			          sb2.zone != ZONE_CONTENT || sb2.bar_tab;
			CHECK(!rp_bad, "held directions stop before the power button: %d steps wrong", rp_bad);
			printf("control repeat-to-power %s (repeats taken as presses reach the button)\n", rp_ctl ? "seen" : "NOT SEEN");
			seen += rp_ctl;
		}

		/* the frame check's reference on its samples only (launcher.c ref_build, step GRID 40): the Library with a backdrop
		 * drawn in full and on the samples, all four layers in the launcher's order, must agree on every sample, value
		 * and exact flag, at 2560 x 1080. Control: the samples compared one pixel to the right (must differ somewhere,
		 * so the comparison sees a wrong pixel) */
		int grid_bad = 0, grid_shift = 0, grid_n = 0;
		double ms_full = 0, ms_grid = 0;
		{
			enum { GW = 2560, GH = 1080, STEP = 40 };
			const uint32_t cb = 0x65010504u;        /* straight alpha, the launcher's word (ui_cpu_test) */
			/* the solid rectangles and the text sample the font atlas: loaded for this block only, as section 11 */
			size_t r8_len = 0;
			char *r8 = read_text("shell/font/ui.r8", &r8_len);
			CHECK(r8 && r8_len == (size_t)f.h->atlas_w * f.h->atlas_h, "shell/font/ui.r8 (make it first)");
			if (!r8 || r8_len != (size_t)f.h->atlas_w * f.h->atlas_h)
				return 1;
			f.atlas = (const uint8_t *)r8;
			/* the backdrop texture (launcher/backdrop.h back_tex_w): a pattern over the whole of it */
			const unsigned BW = back_tex_w(GW), BH = back_tex_h(GH);
			uint8_t *bk = malloc((size_t)BW * BH * 4);
			uint32_t *full = malloc((size_t)GW * GH * 4), *samp = malloc((size_t)GW * GH * 4);
			bool *ef = malloc((size_t)GW * GH), *es = malloc((size_t)GW * GH);
			CHECK(bk && full && samp && ef && es, "memory");
			for (unsigned y = 0; y < BH; y++)
				for (unsigned x = 0; x < BW; x++) {
					uint8_t *pp = bk + ((size_t)y * BW + x) * 4;
					pp[0] = (uint8_t)(x * 7 + y), pp[1] = (uint8_t)(y * 3), pp[2] = (uint8_t)(x ^ y), pp[3] = 255;
				}
			const struct ui_image bim = { bk, BW, BH }, aim = { at.rgba, at.w, at.h };
			static struct ui_quad qback[16];
			struct layers LG = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
			                     { qback, 0, 16, false, 0, 0 } };
			struct state sg = s7;
			sg.back_n = 1;
			sg.back_slot[0] = 0;
			sg.back_a[0] = 2048;
			sg.back_title[0] = 7;
			/* this section's atlas has no title slots: the titles without art (the empty covers and the ring are in
			 * its first row), so every layer is drawn in full */
			struct title tn[NT];
			memcpy(tn, t, sizeof tn);
			for (unsigned i = 0; i < NT; i++)
				tn[i].tile = -1;
			scene(&LG, &f, &g, GW, GH, tn, NT, &sg, th);
			CHECK(LG.back.n == 1 && !LG.under.overflow && !LG.img.overflow && !LG.over.overflow, "the scene's lists");
			for (unsigned pass = 0; pass < 2; pass++) {
				const unsigned stp = pass ? STEP : 1;
				uint32_t *dst = pass ? samp : full;
				bool *ex = pass ? es : ef;
				for (size_t i = 0; i < (size_t)GW * GH; i++)
					dst[i] = 0xff07141cu, ex[i] = true;
				struct timespec t0, t1;
				clock_gettime(CLOCK_MONOTONIC, &t0);
				CHECK(!ui_reference_grid(&LG.back, NULL, &bim, cb, dst, GW, GH, GW, ex, NULL, stp) &&
				      !ui_reference_grid(&LG.under, &f, NULL, cb, dst, GW, GH, GW, ex, NULL, stp) &&
				      !ui_reference_grid(&LG.img, NULL, &aim, cb, dst, GW, GH, GW, ex, NULL, stp) &&
				      !ui_reference_grid(&LG.over, &f, NULL, cb, dst, GW, GH, GW, ex, NULL, stp), "the reference");
				clock_gettime(CLOCK_MONOTONIC, &t1);
				*(pass ? &ms_grid : &ms_full) = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
			}
			for (unsigned y = STEP / 2; y < GH; y += STEP)
				for (unsigned x = STEP / 2; x < GW; x += STEP) {
					const size_t i = (size_t)y * GW + x;
					grid_n++;
					grid_bad += samp[i] != full[i] || es[i] != ef[i];
					grid_shift += samp[i] != full[i + 1];
				}
			free(bk);
			free(full);
			free(samp);
			free(ef);
			free(es);
			f.atlas = NULL;
			free(r8);
		}
		CHECK(!grid_bad, "the reference on the samples: %d of %d samples differ from the full one", grid_bad, grid_n);
		printf("grid: the reference on the frame check's samples (step 40) = the full one on all %d samples, 2560 x 1080 "
		       "with a backdrop (full %.1f ms, the samples %.2f ms)\n", grid_n, ms_full, ms_grid);

		/* the empty Library: its heading and text */
		struct layers LE = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 }, { 0 } };
		struct state se = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_BAR };
		scene(&LE, &f, &g, 1920, 1080, t, 0, &se, th);
		CHECK(has_text(&LE.over, &f, UI_HEADLINE, UI_EDGE, ui_baseline(&f, UI_HEADLINE, LIB_EMPTY_Y), LIB_EMPTY_H) &&
		      has_text(&LE.over, &f, UI_BODY, UI_EDGE, ui_baseline(&f, UI_BODY, LIB_EMPTY_Y + 56 + LIB_EMPTY_GAP),
		               LIB_EMPTY_P), "the empty Library's text");
		free(at.rgba);

		/* the navigation: a sequence of inputs and the state after each, worked out by hand from the prototype's rules
		 * above (14 titles: the grid's rows 0..5, 6..11, 12..13) */
		struct step { int dx, dy, sh; bool back, ok; enum ui_nav_res r; enum ui_sec sec; enum ui_zone zone; unsigned sel, lsel;
		              bool page; unsigned pact; bool info; bool pwr; unsigned bt; };
		static const struct step seq[] = {
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_CONTENT, 1, 0, 0, 0, 0, 0, 0 },      /* Home: right */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_CONTENT, 0, 0, 0, 0, 0, 0, 0 },
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_CONTENT, 13, 0, 0, 0, 0, 0, 0 },    /* the row wraps (the launcher's) */
			{ 0, 1, 0, 0, 0, NAV_NONE, SEC_HOME, ZONE_CONTENT, 13, 0, 0, 0, 0, 0, 0 },      /* down: nothing */
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 0 },        /* up: the bar */
			{ -1, 0, 0, 0, 0, NAV_NONE, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 0 },         /* no tab left of Home */
			/* the author, 2026-12-02: left / right move the focus over the tabs, Home stays the section */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 2 },   /* the Library's tab focused */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 3 },   /* Settings' */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 1, 3 },   /* past it: the power button */
			{ 1, 0, 0, 0, 0, NAV_NONE, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 1, 3 },    /* nothing right of the button */
			{ 0, -1, 0, 0, 0, NAV_NONE, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 1, 3 },   /* nothing above it */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 3 },  /* left: Settings' tab again */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 2 },
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 1, 2 },  /* up from a tab: the power button */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 3 },  /* left from it: the last tab */
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 1, 3 },
			{ 0, 1, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 3 },   /* down: the tab it came from */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_HOME, ZONE_BAR, 13, 0, 0, 0, 0, 0, 2 },
			{ 0, 1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 0, 0, 0, 0, 0, 0 },  /* down on the Library's tab: as ok, the grid */
			{ -1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 0, 0, 0, 0, 0, 0 },  /* the row's left end */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 2, 0, 0, 0, 0, 0 },
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 3, 0, 0, 0, 0, 0 },
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 4, 0, 0, 0, 0, 0 },
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 5, 0, 0, 0, 0, 0 },
			{ 1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 5, 0, 0, 0, 0, 0 },   /* the row's right end */
			{ 0, 1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 11, 0, 0, 0, 0, 0 }, /* down a row */
			{ 0, 1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 13, 0, 0, 0, 0, 0 }, /* into the shorter last row: its last */
			{ 0, 1, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 13, 0, 0, 0, 0, 0 },  /* the last row */
			{ 1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 13, 0, 0, 0, 0, 0 },  /* no title right of the last */
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 },       /* ok on a title: its page */
			{ 0, 0, 0, 0, 1, NAV_PLAY, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 },        /* ok on the page: Play focused */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },  /* right: Information (e2) */
			{ 1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },   /* the row's right end */
			{ 0, 1, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },
			{ 0, 0, 1, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },   /* no section switch */
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 1, 0, 0 },  /* ok: the sheet opens */
			{ -1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 1, 0, 0 },  /* the sheet holds the pad */
			{ 0, 0, -1, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 1, 0, 0 },
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },  /* ok closes it */
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 1, 0, 0 },
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },  /* back closes it, the page stays */
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 }, /* left: Play */
			{ -1, 0, 0, 0, 0, NAV_NONE, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 },  /* the row's left end */
			{ 0, 0, 0, 0, 1, NAV_PLAY, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 },   /* ok on Play: play */
			{ 1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 1, 0, 0, 0 },
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },       /* back: the grid, 7 focused */
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 1, 0, 0, 0, 0 },       /* opened again: Play focused */
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 7, 0, 0, 0, 0, 0 },      /* back: the bar */
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },  /* back on the bar: the content */
			{ 0, 0, -1, 0, 0, NAV_MOVED, SEC_HOME, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },    /* L1: Home's row */
			{ 0, 0, -1, 0, 0, NAV_NONE, SEC_HOME, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },
			{ 0, 0, 1, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },  /* R1: the grid, its focus kept */
			{ 0, 0, 1, 0, 0, NAV_MOVED, SEC_SETTINGS, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 }, /* R1: Settings' rail */
			{ 0, 0, 1, 0, 0, NAV_NONE, SEC_SETTINGS, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },
			{ 0, 0, -1, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 7, 0, 0, 0, 0, 0 },
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 1, 0, 0, 0, 0, 0 },     /* up from the top row: the bar */
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },  /* ok on the bar: the content */
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 1, 0, 0, 0, 0, 0 },
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 1, 0, 0, 0, 0, 1 },     /* Home's tab focused */
			{ 0, 0, 0, 1, 0, NAV_MOVED, SEC_LIBRARY, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },  /* back: the current one's grid */
			{ 0, -1, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 1, 0, 0, 0, 0, 0 },
			{ -1, 0, 0, 0, 0, NAV_MOVED, SEC_LIBRARY, ZONE_BAR, 13, 1, 0, 0, 0, 0, 1 },
			{ 0, 0, 0, 0, 1, NAV_MOVED, SEC_HOME, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },     /* ok on Home's tab: Home's row */
			{ 0, 0, 0, 0, 1, NAV_PLAY, SEC_HOME, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },   /* ok on Home's row: play, no page */
			{ 0, 0, 0, 1, 0, NAV_NONE, SEC_HOME, ZONE_CONTENT, 13, 1, 0, 0, 0, 0, 0 },      /* back on Home's row: nothing */
		};
		static struct settings nav_set;
		const struct sys_facts nav_facts = { .mode_w = 0 };
		settings_build(&nav_facts, &nav_set);
		struct state ns = { .marked = -1, .set = &nav_set };
		int nav_bad = 0, wrapless = 0, pageless = 0, infoless = 0, landing = 0, upless = 0;
		for (unsigned i = 0; i < sizeof seq / sizeof seq[0]; i++) {
			const struct step *e = &seq[i];
			const struct state before = ns;
			const enum ui_nav_res r = ui_nav(&ns, NT, e->dx, e->dy, e->sh, e->back, e->ok);
			if (r != e->r || ns.sec != e->sec || ns.zone != e->zone || ns.sel != e->sel || ns.lsel != e->lsel ||
			    ns.page != e->page || ns.pact != e->pact || ns.info != e->info ||
			    (ns.zone == ZONE_BAR && (ns.pwr_on != e->pwr || ns.bar_tab != e->bt))) {
				nav_bad++;
				printf("FAIL: navigation step %u: got %d sec %d zone %d sel %u lsel %u page %d pact %u info %d "
				       "pwr %d bar_tab %u\n", i, r, ns.sec, ns.zone, ns.sel, ns.lsel, ns.page, ns.pact, ns.info,
				       ns.pwr_on, ns.bar_tab);
			}
			/* control: the bar before 2026-12-02, the section switched as the focus lands on a tab (left / right
			 * from a tab to a tab), and nothing above the tabs: differs where the focus moves alone or goes up */
			if (before.zone == ZONE_BAR && !before.pwr_on && !before.page && e->dx && !e->dy) {
				const int n = (int)bar_focused(&before) + e->dx;
				landing += n >= 0 && n < SEC_N && e->sec != (enum ui_sec)n;
			}
			if (before.zone == ZONE_BAR && !before.pwr_on && e->dy < 0)
				upless += e->r != NAV_NONE;
			/* control: the page of step (e1), where ok plays whatever is focused: differs where it opens the sheet */
			if (before.page && !before.info && e->ok)
				infoless += e->r != NAV_PLAY;
			/* control: a grid that runs on past the row's end (lsel + dx kept): differs where the row ends */
			if (before.sec == SEC_LIBRARY && before.zone == ZONE_CONTENT && e->dx) {
				const int n = (int)before.lsel + e->dx;
				wrapless += n >= 0 && n < NT && (unsigned)n != ns.lsel;
			}
			/* control: ok on any title plays it (the rule before step (e1)): differs where the Library's opens the page */
			if (!before.page && before.zone == ZONE_CONTENT && e->ok)
				pageless += e->r != NAV_PLAY;
		}
		CHECK(!nav_bad, "the navigation: %d of %u steps differ", nav_bad, (unsigned)(sizeof seq / sizeof seq[0]));
		/* the empty library: no content to enter, no title to play */
		struct state n0 = { .marked = -1, .zone = ZONE_BAR };
		CHECK(ui_nav(&n0, 0, 0, 1, 0, 0, 0) == NAV_NONE && ui_nav(&n0, 0, 0, 0, 0, 0, 1) == NAV_NONE &&
		      ui_nav(&n0, 0, 0, 0, 1, 0, 0) == NAV_MOVED && n0.sec == SEC_LIBRARY && n0.zone == ZONE_BAR,
		      "the navigation with no titles");
		printf("navigation: %u steps as the prototype's rules (the toolbar not reachable yet)\n",
		       (unsigned)(sizeof seq / sizeof seq[0]));

		const int s_land = landing > 0, s_up = upless > 0;
		printf("control tab-on-land    %s (%d moves differ from the section switched as the focus lands)\n",
		       s_land ? "seen" : "NOT SEEN", landing);
		printf("control no-up-to-power %s (%d ups from a tab differ from nothing above the tabs)\n",
		       s_up ? "seen" : "NOT SEEN", upless);
		seen += s_land + s_up;
		const int s20 = unlifted_far == 2, s21 = scrim_flat > 0, s22 = wrapless > 0;
		printf("control lift-ignored   %s (%d of 2 focused covers beyond 1 px of Edge's at the grid's 268)\n",
		       s20 ? "seen" : "NOT SEEN", unlifted_far);
		printf("control scrim-flat     %s (%d lines differ from a scrim at .92 from y 740)\n", s21 ? "seen" : "NOT SEEN",
		       scrim_flat);
		printf("control row-runs-on    %s (%d moves differ from a grid that runs past the row's end)\n",
		       s22 ? "seen" : "NOT SEEN", wrapless);
		const int s23 = grid_shift > 0;
		printf("control samples-shifted %s (%d of %d samples differ one pixel to the right)\n", s23 ? "seen" : "NOT SEEN",
		       grid_shift, grid_n);
		const int s24 = pageless > 0;
		printf("control page-skipped   %s (%d inputs differ from ok playing the title at once)\n", s24 ? "seen" : "NOT SEEN",
		       pageless);
		const int s35 = infoless > 0;
		printf("control info-skipped   %s (%d inputs differ from ok on the page always playing)\n", s35 ? "seen" : "NOT SEEN",
		       infoless);
		seen += s20 + s21 + s22 + s23 + s24 + s35;
	}

	/* ---- 13. the backdrop's cache (launcher/backdrop.h back_cache_*, home.h ui_neighbours; step (a) of the backdrop's
	 * series): pure, no files, no thread ---- */
	{
		/* ui_neighbours, worked out by hand from the navigation rules (GRID_COLS 6) */
		struct nbcase { struct state s; unsigned nt, n, want[6]; };
		const struct nbcase nbc[] = {
			{ { .marked = -1, .sel = 0 }, 10, 3, { 0, 1, 9 } },     /* Home: right, left (wraps); R1 lands on lsel 0 */
			{ { .marked = -1, .sec = SEC_LIBRARY, .lsel = 7, .sel = 4 }, 20, 6, { 7, 8, 6, 13, 1, 4 } },
			{ { .marked = -1, .sec = SEC_LIBRARY, .lsel = 0, .sel = 4 }, 20, 4, { 0, 1, 6, 4 } },   /* no left, up: bar */
			{ { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_BAR, .lsel = 3, .sel = 5 }, 20, 2, { 3, 5 } },
			{ { .marked = -1, .sec = SEC_LIBRARY, .lsel = 8, .sel = 9 }, 10, 4, { 8, 9, 7, 2 } },   /* no row below */
			{ { .marked = -1 }, 0, 0, { 0 } },
		};
		int nb_bad = 0;
		for (unsigned k = 0; k < sizeof nbc / sizeof nbc[0]; k++) {
			unsigned got[BACK_SLOTS_MAX];
			const unsigned n = ui_neighbours(&nbc[k].s, nbc[k].nt, got, BACK_SLOTS_MAX);
			bool ok = n == nbc[k].n;
			for (unsigned i = 0; ok && i < n; i++)
				ok = got[i] == nbc[k].want[i];
			nb_bad += !ok;
		}
		CHECK(!nb_bad, "ui_neighbours: %d of %u cases differ", nb_bad, (unsigned)(sizeof nbc / sizeof nbc[0]));
		CHECK(back_slots(1920, 1080) == 8 && back_slots(2560, 1080) == 8 && back_slots(3840, 2160) == 3,
		      "the slots: %u, %u, %u", back_slots(1920, 1080), back_slots(2560, 1080), back_slots(3840, 2160));
		printf("cache: ui_neighbours as the navigation in %u cases; slots 8 / 6 / 3 at 1080p / 2560 x 1080 / 2160p\n",
		       (unsigned)(sizeof nbc / sizeof nbc[0]));

		/* a sequence on a 4-slot cache (the plan 3), 10 titles, each step's reads and evictions worked out by hand from
		 * the rules (the focused first, then the neighbours; the victim the least recently used outside the plan and
		 * not on screen). Ticks: t0 1 t1 2 t9 3, take t0 4 | take t9 5, t8 6 | take t0 7, t6 8 | take t8 9, t9 10,
		 * t7 11 | t3 12 t4 13 t2 14 */
		struct cstep { struct state s; bool hit; const char *reads, *evicted; };
		const struct cstep cs[] = {
			{ { .marked = -1, .sel = 0 }, false, "t0 t1 t9", "" },
			{ { .marked = -1, .sel = 9 }, true, "t8", "" },                         /* left: ready */
			{ { .marked = -1, .sec = SEC_LIBRARY, .sel = 9, .lsel = 0 }, true, "t6", "t9" },  /* R1: ready */
			{ { .marked = -1, .sec = SEC_LIBRARY, .sel = 9, .lsel = 8 }, true, "t9 t7", "t1 t0" },
			{ { .marked = -1, .sec = SEC_LIBRARY, .sel = 9, .lsel = 3 }, false, "t3 t4 t2", "t6 t9 t7" },  /* a jump */
		};
		const unsigned ncs = sizeof cs / sizeof cs[0];
		int run_bad[3] = { 0, 0, 0 };   /* the policy; the controls plan-ignored, focus-not-first */
		bool held_kept = false;
		for (unsigned r = 0; r < 3; r++) {
			struct back_cache c;
			back_cache_init(&c, 4);
			for (unsigned k = 0; k < ncs; k++) {
				char rd[128], ev[128];
				const bool hit = cache_step(&c, &cs[k].s, 10, r == 1, r == 2, rd, ev, sizeof rd);
				const bool ok = hit == cs[k].hit && !strcmp(rd, cs[k].reads) && !strcmp(ev, cs[k].evicted);
				run_bad[r] += !ok;
				if (!r && !ok)
					printf("cache step %u: hit %d reads \"%s\" evicted \"%s\"\n", k, hit, rd, ev);
				if (!r && k == ncs - 1)
					held_kept = back_cache_find(&c, "t8") >= 0;     /* on screen through the jump's reads */
			}
			for (unsigned i = 0; i < c.slots; i++)
				free(c.e[i].rgba);
		}
		CHECK(!run_bad[0], "the cache: %d of %u steps differ from the rules", run_bad[0], ncs);
		CHECK(held_kept, "the cache: the picture on screen was evicted while the jump's plan was read");
		printf("cache: %u steps (moves one input away found ready, a jump reads the focused title first, the "
		       "picture on screen kept)\n", ncs);
		const int s24 = run_bad[1] > 0, s25 = run_bad[2] > 0;
		printf("control plan-ignored   %s (%d of %u steps differ with a plain LRU victim)\n", s24 ? "seen" : "NOT SEEN",
		       run_bad[1], ncs);
		printf("control focus-not-first %s (%d of %u steps differ with the focused title last in the plan)\n",
		       s25 ? "seen" : "NOT SEEN", run_bad[2], ncs);
		seen += s24 + s25;

		/* two readers: the second takes the plan's next folder, not the one the first is reading */
		struct back_cache c2;
		back_cache_init(&c2, 4);
		const char *pl[3] = { "t0", "t1", "t2" };
		back_cache_plan(&c2, pl, 3);
		snprintf(c2.busy[0], BACK_DIR, "t0");
		const char *n2 = back_cache_next(&c2);
		CHECK(n2 && !strcmp(n2, "t1"), "two readers: the second reads %s, not t1", n2 ? n2 : "nothing");
		c2.busy[0][0] = 0;                      /* the control: the first reader's folder not marked */
		const char *n2c = back_cache_next(&c2);
		const int s26 = n2c && strcmp(n2c, "t1");
		printf("cache: with t0 being read, the second reader takes %s\n", n2 ? n2 : "nothing");
		printf("control busy-ignored   %s (unmarked, the second reader would read %s again)\n",
		       s26 ? "seen" : "NOT SEEN", n2c ? n2c : "nothing");
		seen += s26;

		/* a delete on the internal SSD (launcher/ssd_guard.h): its folders are passed over while it goes */
		snprintf(c2.busy[0], BACK_DIR, "/mnt/ext1/b");
		const char *ps[4] = { "/mnt/ext1/a", "/mnt/ext10/c", "t2" };
		back_cache_plan(&c2, ps, 3);
		const bool reads = back_cache_hold(&c2, "/mnt/ext1");
		c2.busy[0][0] = 0;
		const bool rest = back_cache_hold(&c2, "/mnt/ext1");
		const char *n3 = back_cache_next(&c2);
		CHECK(reads && !rest && n3 && !strcmp(n3, "/mnt/ext10/c"), "the SSD held: read there %d, then %d; the next read is %s", reads,
		      rest, n3 ? n3 : "nothing");
		back_cache_hold(&c2, NULL);             /* the control: not held */
		const char *n4 = back_cache_next(&c2);
		const int s27 = n4 && !strcmp(n4, "/mnt/ext1/a");
		printf("control ssd-not-held   %s (not held, %s is read)\n", s27 ? "seen" : "NOT SEEN", n4 ? n4 : "nothing");
		seen += s27;
	}

	/* ---- 14. the backdrop's cross-fade (launcher/backdrop.h back_ease, back_fade_*; home.h scene; step (b)) ---- */
	{
		/* the curve: cubic-bezier(.2, .8, .2, 1) against CSS's definition, written here from the parameter t */
		double emax = 0, lmax = 0;
		for (unsigned i = 0; i <= 1000; i++) {
			const double t = i / 1000.0, u = 1 - t;
			const double x = 3 * u * u * t * .2 + 3 * u * t * t * .2 + t * t * t;
			const double y = 3 * u * u * t * .8 + 3 * u * t * t * 1 + t * t * t;
			emax = fmax(emax, fabs(back_ease(x) - y));
			lmax = fmax(lmax, fabs(x - y));         /* the control: a linear fade */
		}
		CHECK(emax < 1e-6 && back_ease(0) == 0 && back_ease(1) == 1, "the curve: %.2e from cubic-bezier(.2, .8, .2, 1)",
		      emax);
		printf("fade: the curve within %.1e of cubic-bezier(.2, .8, .2, 1) on 1001 points; at 200 of %u ms %.0f %% "
		       "of the change, at half time %.0f %%\n", emax, BACK_FADE_MS, 100 * back_ease(200.0 / BACK_FADE_MS),
		       100 * back_ease(0.5));
		const int s27 = lmax > 0.1;
		printf("control fade-linear    %s (a linear fade is %.2f from the curve)\n", s27 ? "seen" : "NOT SEEN", lmax);

		/* the machine on a scripted clock, each frame's result worked out by hand from the rules: title 0 (a picture)
		 * focused at 0; title 1 (a picture) at 700; title 2 (a picture) at 1000, during the fade to 1; title 3 (none)
		 * at 2000; then a held direction, titles 4, 5, 6 every 120 ms from 3000 (pictures), still on 6 */
		const unsigned mid = (unsigned)(back_ease(0.5) * 2048 + 0.5);
		struct fstep { double now; int focus; double since; bool pic; int start; unsigned n, s0, a0, s1, a1; };
		const struct fstep fs[] = {
			{ 0, 0, 0, true, -1, 0, 0, 0, 0, 0 },           /* not still for 150 ms yet */
			{ 149, 0, 0, true, -1, 0, 0, 0, 0, 0 },
			{ 150, 0, 0, true, 0, 0, 0, 0, 0, 0 },          /* slot 0 starts, at opacity 0 */
			{ 410, 0, 0, true, -1, 1, 0, mid, 0, 0 },       /* half time: over the ground */
			{ 670, 0, 0, true, -1, 1, 0, 2048, 0, 0 },      /* the end */
			{ 800, 1, 700, true, -1, 1, 0, 2048, 0, 0 },    /* still 100 ms */
			{ 850, 1, 700, true, 1, 1, 0, 2048, 0, 0 },     /* slot 1 starts */
			{ 1110, 1, 700, true, -1, 2, 0, 2048, 1, mid }, /* the old one opaque under the new */
			{ 1200, 2, 1000, true, -1, 2, 0, 2048, 1, (unsigned)(back_ease(350.0 / 520) * 2048 + 0.5) },  /* waits */
			{ 1370, 2, 1000, true, 0, 1, 1, 2048, 0, 0 },   /* the fade to 1 ended: 2 into slot 0 */
			{ 1890, 2, 1000, true, -1, 1, 0, 2048, 0, 0 },
			{ 2150, 3, 2000, false, 1, 1, 0, 2048, 0, 0 },  /* to a title with none */
			{ 2410, 3, 2000, false, -1, 1, 0, 2048 - mid, 0, 0 },   /* fading out to the ground */
			{ 2670, 3, 2000, false, -1, 0, 0, 0, 0, 0 },
			{ 3100, 4, 3000, true, -1, 0, 0, 0, 0, 0 },
			{ 3200, 5, 3120, true, -1, 0, 0, 0, 0, 0 },
			{ 3300, 6, 3240, true, -1, 0, 0, 0, 0, 0 },
			{ 3389, 6, 3240, true, -1, 0, 0, 0, 0, 0 },
			{ 3390, 6, 3240, true, 0, 0, 0, 0, 0, 0 },      /* the held direction stopped: one fade, into slot 0 */
		};
		const unsigned nfs = sizeof fs / sizeof fs[0];
		int fbad[2] = { 0, 0 };         /* the machine; the control no-settle (the focus always still) */
		for (unsigned r = 0; r < 2; r++) {
			struct back_fade bf;
			back_fade_init(&bf);
			for (unsigned k = 0; k < nfs; k++) {
				const struct fstep *e = &fs[k];
				const int st0 = back_fade_start(&bf, e->now, e->focus, r ? -1e9 : e->since, true, e->pic);
				unsigned sl[2] = { 0, 0 }, al[2] = { 0, 0 };
				int ti[2];
				const unsigned n = back_fade_draw(&bf, e->now, sl, al, ti);
				const bool ok = st0 == e->start && n == e->n && (n < 1 || (sl[0] == e->s0 && al[0] == e->a0)) &&
				                (n < 2 || (sl[1] == e->s1 && al[1] == e->a1));
				fbad[r] += !ok;
				if (!r && !ok)
					printf("fade step %u (%.0f ms): start %d n %u slot %u a %u, slot %u a %u\n", k, e->now, st0, n,
					       sl[0], al[0], sl[1], al[1]);
			}
		}
		CHECK(!fbad[0], "the fade: %d of %u frames differ from the rules", fbad[0], nfs);
		printf("fade: %u frames on a scripted clock as the rules (150 ms still, 520 ms, the old one under the new, a "
		       "move during a fade waits, a held direction fades once)\n", nfs);
		const int s28 = fbad[1] > 0;
		printf("control no-settle      %s (%d of %u frames differ with the focus taken as always still)\n",
		       s28 ? "seen" : "NOT SEEN", fbad[1], nfs);

		/* the scene in the middle of a cross-fade: two quads, slot 0's blurred frame opaque then slot 1's at half,
		 * from one texture of two slots of two frames (sharp, blurred); the composite equals the old blurred frame and
		 * the new at its opacity, by hand */
		const unsigned W = 384, H = 216;
		const struct lib_geom g = lib_geom_for(H);
		const unsigned TW = back_tex_w(W), TH = back_tex_h(H), S0 = back_soft_y(0, H), S1 = back_soft_y(1, H);
		uint8_t *two = malloc((size_t)TW * TH * 4);
		uint32_t *im[2] = { malloc((size_t)W * H * 4), malloc((size_t)W * H * 4) };
		CHECK(two && im[0] && im[1], "memory");
		for (unsigned y = 0; y < TH; y++)
			for (unsigned x = 0; x < TW; x++) {
				uint8_t *p = two + ((size_t)y * TW + x) * 4;
				/* the frames magenta; slot 0's blurred picture one pattern, slot 1's another */
				const bool soft0 = y >= S0 && y < S0 + H && x < W, soft1 = y >= S1 && y < S1 + H && x < W;
				const unsigned yy = soft0 ? y - S0 : soft1 ? y - S1 : 0;
				p[0] = (uint8_t)(!soft0 && !soft1 ? 255 : soft1 ? 255 - x * 255 / (W - 1) : x * 255 / (W - 1));
				p[1] = (uint8_t)(!soft0 && !soft1 ? 0 : soft1 ? 40 : yy * 255 / (H - 1));
				p[2] = (uint8_t)(!soft0 && !soft1 ? 255 : soft1 ? yy * 255 / (H - 1) : 200);
				p[3] = 255;
			}
		const struct ui_image tim = { two, TW, TH };
		static struct ui_quad qf[4][4096];
		struct layers LF = { { qf[0], 0, 4096, false, 0, 0 }, { qf[1], 0, 4096, false, 0, 0 }, { qf[2], 0, 4096, false, 0, 0 },
		                     { qf[3], 0, 4096, false, 0, 0 } };
		struct title t1[1];
		memset(t1, 0, sizeof t1);
		snprintf(t1[0].name, sizeof t1[0].name, "A title");
		t1[0].tile = -1;
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		const struct state sf = { .marked = -1, .back_n = 2, .back_slot = { 0, 1 }, .back_a = { 2048, mid },
		                          .back_title = { 0, 1 } };
		scene(&LF, &f, &g, W, H, t1, 1, &sf, th);
		CHECK(LF.back.n == 2 && LF.back.q[0].v == S0 && LF.back.q[1].v == S1 && LF.back.q[1].rgba[3] == mid / 2048.0f &&
		      LF.back.q[0].rgba[3] == 1.0f, "the cross-fade's quads: %u, v %u and %u", LF.back.n,
		      LF.back.n > 0 ? LF.back.q[0].v : 0, LF.back.n > 1 ? LF.back.q[1].v : 0);
		struct ui_list swapped = LF.back;       /* the control: the two slots' rows swapped */
		static struct ui_quad sq[2];
		if (LF.back.n == 2) {
			sq[0] = LF.back.q[0];
			sq[1] = LF.back.q[1];
			sq[0].v = S1;
			sq[1].v = S0;
			swapped.q = sq;
		}
		const unsigned full_fade = LF.under.n && LF.under.q[0].w == (int)W && LF.under.q[0].h == (int)H;
		CHECK(!full_fade, "the cross-fade: a rectangle over the whole window (the scrim is in the blurred frames)");
		struct ui_list scrim1 = { NULL, 0, 0, false, 0, 0 };
		size_t r8_len = 0;
		char *r8 = read_text("shell/font/ui.r8", &r8_len);
		CHECK(r8 && r8_len == (size_t)f.h->atlas_w * f.h->atlas_h, "shell/font/ui.r8 (make it first)");
		if (!r8 || r8_len != (size_t)f.h->atlas_w * f.h->atlas_h)
			return 1;
		f.atlas = (const uint8_t *)r8;
		const uint32_t cb = 0x65010504u, clear = 0xFF000000u | th->ground.rgb;
		const struct ui_list *bl[2] = { &LF.back, &swapped };
		for (unsigned v = 0; v < 2; v++) {
			for (size_t i = 0; i < (size_t)W * H; i++)
				im[v][i] = clear;
			CHECK(!ui_reference_img(bl[v], &tim, cb, im[v], W, H, W, NULL, NULL) &&
			      !ui_reference(&scrim1, &f, cb, im[v], W, H, W, NULL), "the cross-fade's reference");
		}
		f.atlas = NULL;
		free(r8);
		const double A = mid / 2048.0;
		int dm[2] = { 0, 0 };
		for (unsigned y = 0; y < H; y++)
			for (unsigned x = 0; x < W; x++) {
				const uint8_t *o = two + ((size_t)(y + S0) * TW + x) * 4, *nw = two + ((size_t)(y + S1) * TW + x) * 4;
				for (unsigned c = 0; c < 3; c++) {
					const double want = ((nw[c] / 255.0) * A + (o[c] / 255.0) * (1 - A)) * 255.0;
					for (unsigned v = 0; v < 2; v++) {
						const int d = abs((int)(im[v][(size_t)y * W + x] >> (16 - 8 * c) & 0xff) - (int)lround(want));
						if (d > dm[v])
							dm[v] = d;
					}
				}
			}
		CHECK(dm[0] <= 2, "the cross-fade's composite: %d from the sum by hand (tolerance 2)", dm[0]);
		printf("fade: the scene at half time (slot 0's blurred frame opaque, slot 1's at %u/2048) within %d of the sum "
		       "by hand (tolerance 2: one 8-bit rounding a blend)\n", mid, dm[0]);
		const int s29 = dm[1] > 2;
		printf("control slots-swapped  %s (%d from the sum with the two slots' rows swapped)\n", s29 ? "seen" : "NOT SEEN",
		       dm[1]);
		seen += s27 + s28 + s29;
		free(two);
		free(im[0]);
		free(im[1]);
	}

	/* 15. the backdrop's copy on disk (backdrop.h backdrop_get, back_copy_*): a title folder and an appmeta folder
	 * made here */
	{
		/* the frames (backdrop_frame: the screen and the box's margin) at 96 x 54 and 64 x 36 */
		enum { CW = 96, CH = 54, PW = 160, PH = 90, CFW = CW + 2 * (CW * BACK_INSET / 100),
		       CFH = CH + 2 * (CH * BACK_INSET / 100), SFW = 64 + 2 * (64 * BACK_INSET / 100),
		       SFH = 36 + 2 * (36 * BACK_INSET / 100) };
		static uint8_t pa[PW * PH * 4], pb[PW * PH * 4], wa[CFW * CFH * 4], wb[CFW * CFH * 4], ws[SFW * SFH * 4];
		for (unsigned y = 0; y < PH; y++)
			for (unsigned x = 0; x < PW; x++) {
				uint8_t *p = pa + ((size_t)y * PW + x) * 4, *q = pb + ((size_t)y * PW + x) * 4;
				p[0] = (uint8_t)(x * 255 / (PW - 1));
				p[1] = (uint8_t)(y * 255 / (PH - 1));
				p[2] = (uint8_t)((x ^ y) * 7);
				p[3] = 255;
				q[0] = (uint8_t)(255 - p[0]);
				q[1] = p[2];
				q[2] = p[1];
				q[3] = 255;
			}
		CHECK(!backdrop_frame(pa, PW, PH, wa, CW, CH) && !backdrop_frame(pb, PW, PH, wb, CW, CH) &&
		      !backdrop_frame(pb, PW, PH, ws, 64, 36), "the frames");
		char root[] = "/tmp/ariel_copy_XXXXXX", app[96], tdir[128], sys[160], pic[192], path[700];
		CHECK(mkdtemp(root) != NULL, "a temporary folder");
		snprintf(app, sizeof app, "%s/app", root);
		snprintf(tdir, sizeof tdir, "%s/PPSA00001", app);
		snprintf(sys, sizeof sys, "%s/sce_sys", tdir);
		snprintf(pic, sizeof pic, "%s/pic0.png", sys);
		CHECK(!mkdir(app, 0700) && !mkdir(tdir, 0700) && !mkdir(sys, 0700) && !write_png_rgb(pic, pa, PW, PH),
		      "the title's pic0.png");
		struct back_disk dk = { .meta = "" };
		snprintf(dk.meta, sizeof dk.meta, "%s/appmeta", root);
		CHECK(back_copy_path(dk.meta, tdir, path, sizeof path) && strstr(path, "/appmeta/PPSA00001/" BACK_COPY_NAME),
		      "the copy's path: %s", path);
		char tail[160];
		snprintf(tail, sizeof tail, "%s/", tdir);       /* a trailing '/' names the same title */
		char p2[700];
		CHECK(back_copy_path(dk.meta, tail, p2, sizeof p2) && !strcmp(p2, path), "the copy's path with a '/': %s", p2);
		CHECK(!back_copy_path("", tdir, p2, sizeof p2) && !back_copy_path(dk.meta, "/", p2, sizeof p2),
		      "no copy with the copies off or no folder name");
		char note[400];
		struct stat st;
		/* off: the pic0's path, nothing written */
		uint8_t *g = backdrop_get(&(struct back_disk){ .meta = "" }, tdir, CW, CH, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, wa, sizeof wa) && stat(dk.meta, &st), "copies off: the picture, and no appmeta folder");
		free(g);
		/* the first read: the pic0, and the copy written */
		g = backdrop_get(&dk, tdir, CW, CH, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, wa, sizeof wa) && strstr(note, "written,") && !stat(path, &st), "the first read: %s", note);
		char tmpn[720];
		snprintf(tmpn, sizeof tmpn, "%s.tmp", path);
		CHECK(stat(tmpn, &st), "the temporary file left behind");
		printf("copy: the first read frames pic0.png and writes the copy (%s)\n", note);
		free(g);
		/* the second: the copy, byte for byte the framed picture */
		g = backdrop_get(&dk, tdir, CW, CH, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, wa, sizeof wa) && !strncmp(note, "the copy ", 9), "the second read: %s", note);
		printf("copy: the second read takes the copy, byte for byte the framed picture (%s)\n", note);
		free(g);
		/* the same pic0 with only its mtime 1 s later (same byte size): the copy is not used, written again */
		CHECK(!stat(pic, &st), "the pic0's stat");
		const struct timespec old_m = st.st_mtim;
		const struct timespec tm1[2] = { old_m, { old_m.tv_sec + 1, old_m.tv_nsec } };
		CHECK(!utimensat(AT_FDCWD, pic, tm1, 0), "the pic0's mtime");
		g = backdrop_get(&dk, tdir, CW, CH, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, wa, sizeof wa) && strstr(note, "another pic0") && strstr(note, "written,"),
		      "the pic0's mtime alone changed: %s", note);
		free(g);
		printf("copy: the pic0's mtime alone changed: framed again and the copy rewritten\n");
		/* another picture (its mtime set 2 s after the first): the copy is not used */
		CHECK(!write_png_rgb(pic, pb, PW, PH), "the new pic0.png");
		const struct timespec tm2[2] = { old_m, { old_m.tv_sec + 2, old_m.tv_nsec } };
		CHECK(!utimensat(AT_FDCWD, pic, tm2, 0), "the new pic0's mtime");
		/* the control first: a reader that trusted the copy (its own header's pic0) would hand the old picture */
		int stale = 0;
		{
			FILE *f = fopen(path, "rb");
			struct back_copy_head hd;
			CHECK(f && fread(&hd, sizeof hd, 1, f) == 1, "the copy's header");
			if (f)
				fclose(f);
			char why[160];
			uint8_t *t = back_copy_read(path, CFW, CFH, hd.src_size, hd.src_mtime_ns, why, sizeof why);
			for (size_t i = 0; t && i < sizeof wb; i++)
				stale += t[i] != wb[i];
			free(t);
		}
		g = backdrop_get(&dk, tdir, CW, CH, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, wb, sizeof wb) && strstr(note, "another pic0") && strstr(note, "written,"),
		      "the changed pic0: %s", note);
		printf("copy: another pic0.png is framed again and the copy rewritten (%s)\n", note);
		free(g);
		/* another screen size: framed again at it, the copy replaced (one file) */
		g = backdrop_get(&dk, tdir, 64, 36, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, ws, sizeof ws) && strstr(note, "the copy is 110x62"), "another size: %s", note);
		free(g);
		g = backdrop_get(&dk, tdir, 64, 36, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, ws, sizeof ws) && !strncmp(note, "the copy 74x40", 14), "another size, again: %s", note);
		free(g);
		printf("copy: another screen size frames again and replaces the copy, then takes it (%s)\n", note);
		/* damaged: one byte of the stream flipped, then the file cut short: each refused, the picture framed again */
		int flipped = 0;
		{
			FILE *f = fopen(path, "r+b");
			struct back_copy_head hd;
			CHECK(f && fread(&hd, sizeof hd, 1, f) == 1, "the copy's header");
			const long at = (long)(sizeof hd + hd.zlen / 2);
			uint8_t *z = malloc(hd.zlen);
			CHECK(z && !fseek(f, (long)sizeof hd, SEEK_SET) && fread(z, 1, hd.zlen, f) == hd.zlen, "the copy's data");
			z[hd.zlen / 2] ^= 0x10;
			/* the control: the stream inflated with no check (raw deflate, the zlib wrapper's adler-32 skipped) hands
			 * a picture that differs from the framed one */
			static uint8_t raw[SFW * SFH * 4];
			z_stream zs = { 0 };
			if (inflateInit2(&zs, -15) == Z_OK) {
				zs.next_in = z + 2;
				zs.avail_in = (uInt)hd.zlen - 6;
				zs.next_out = raw;
				zs.avail_out = sizeof raw;
				inflate(&zs, Z_SYNC_FLUSH);
				inflateEnd(&zs);
				for (size_t i = 0; i < sizeof raw; i++)
					flipped += raw[i] != ws[i];
			}
			uint8_t c = z[hd.zlen / 2];
			CHECK(!fseek(f, at, SEEK_SET) && fwrite(&c, 1, 1, f) == 1 && !fclose(f), "flipping a byte");
			free(z);
		}
		g = backdrop_get(&dk, tdir, 64, 36, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, ws, sizeof ws) && strstr(note, "damaged") && strstr(note, "written,"),
		      "a flipped byte: %s", note);
		free(g);
		CHECK(!stat(path, &st) && !truncate(path, st.st_size - 1), "cutting the copy short");
		g = backdrop_get(&dk, tdir, 64, 36, note, sizeof note, NULL);
		CHECK(g && !memcmp(g, ws, sizeof ws) && strstr(note, "length is wrong"), "a short copy: %s", note);
		free(g);
		printf("copy: a flipped byte and a short file are refused and framed again (%s)\n", note);
		/* the worker: the copy removed; the picture handed, the copy written after it; a new worker takes the copy */
		unlink(path);
		for (unsigned run = 0; run < 2; run++) {
			static struct backdrop_worker bc;
			CHECK(!backdrop_start(&bc, 64, 36, &dk), "the worker with copies");
			const char *pl[1] = { tdir };
			const uint8_t *wr = NULL;
			bool took = false;
			backdrop_want(&bc, pl, 1);
			for (unsigned i = 0; i < 2000 && !(took = backdrop_take(&bc, tdir, &wr, note, sizeof note)); i++)
				usleep(1000);
			CHECK(took && wr && !memcmp(wr, ws, sizeof ws), "the worker with copies, run %u: the picture (%s)", run,
			      note);
			CHECK(run ? !strncmp(note, "the copy 74x40", 14) : strstr(note, "the copy written next") != NULL,
			      "the worker with copies, run %u: %s", run, note);
			bool there = false;
			for (unsigned i = 0; i < 2000 && !(there = !stat(path, &st)); i++)
				usleep(1000);
			backdrop_stop(&bc);
			CHECK(there, "the worker with copies, run %u: no copy written", run);
		}
		printf("copy: the worker hands the picture, then writes the copy; a new worker takes the copy (%s)\n", note);
		/* the blurred copy (pic0.ariel-blurred, 2026-11-18) is no longer written: the GPU makes the blurred picture */
		char spath[700];
		CHECK(back_copy_path_of(dk.meta, tdir, "pic0.ariel-blurred", spath, sizeof spath) && stat(spath, &st),
		      "a blurred copy written: %s", spath);
		printf("copy: no blurred copy beside the frame's (the GPU makes the blurred picture)\n");
		/* a title with no pic0: no copy, the ground */
		unlink(pic);
		g = backdrop_get(&dk, tdir, 64, 36, note, sizeof note, NULL);
		CHECK(!g && strstr(note, "no readable"), "no pic0 and a copy there: %s", note);
		unlink(path);
		char md2[600];
		snprintf(md2, sizeof md2, "%s/PPSA00001", dk.meta);
		rmdir(md2);
		rmdir(dk.meta);
		rmdir(sys);
		rmdir(tdir);
		rmdir(app);
		rmdir(root);
		const int s30 = stale > 0, s31 = flipped > 0;
		printf("control stale-copy     %s (a reader trusting the copy hands the old picture: %d bytes off)\n",
		       s30 ? "seen" : "NOT SEEN", stale);
		printf("control unchecked-copy %s (the flipped stream inflated with no check: %d bytes off)\n",
		       s31 ? "seen" : "NOT SEEN", flipped);
		seen += s30 + s31;
	}

	/* ---- 16. the title page (launcher/home.h page_pos, page_scrim, page_scene; launcher/page_shapes.h; step (e1)) ---- */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "shell/design/home.html");
		static const char *const rules[] = {
			".crumb { left: 360px; top: 56px; display: flex; align-items: center; gap: 8px; }",
			".crumb svg { width: 24px; height: 24px; }",
			"<path d=\"M15 6l-6 6 6 6\"/></svg>Library</div>",
			"stroke-width=\"2.5\" stroke-linecap=\"round\" stroke-linejoin=\"round\" aria-hidden=\"true\"><path d=\"M15 6l-6 6 6 6\"/>",
			".tp-logo { isolation: isolate; left: 96px; top: 300px; width: 600px; height: 200px; display: flex; align-items: flex-end; }",
			".tp-facts { left: 96px; top: 548px; width: 1400px; display: flex; gap: 12px; align-items: center; }",
			".tp-acts { position: absolute; left: 96px; top: 640px; display: flex; gap: 28px; align-items: flex-start; }",
			".tp-play { height: 72px; padding: 0 80px 0 64px; border-radius: var(--r-pill); display: flex; gap: 16px; align-items: center;",
			"background: var(--glass-strong); border: 1px solid var(--line); font-weight: 600;",
			".tp-play svg { width: 26px; height: 26px; fill: currentColor; }",
			"<div class=\"tp-play\" data-a=\"0\"><svg viewBox=\"0 0 24 24\" aria-hidden=\"true\"><path d=\"M7 4.5v15l12.5-7.5z\"/></svg>Play</div>",
			".tp-play.focused, .tp-b.focused .tp-round { background: var(--accent); color: var(--ground); border-color: transparent; }",
			".tp-ring { position: absolute; border: 4px solid var(--accent); border-radius: var(--r-pill); pointer-events: none;",
			"ring.style.left = x - 10 + \"px\"; ring.style.top = y - 10 + \"px\";",
			"ring.style.width = box.offsetWidth + 20 + \"px\"; ring.style.height = box.offsetHeight + 20 + \"px\";",
			"body.page .tabs { opacity: 0; visibility: hidden; }",
			"body.page .scrim { opacity: 0; }",
			"linear-gradient(90deg, color-mix(in srgb, var(--ground) 88%, transparent) 0%, color-mix(in srgb, var(--ground) 50%, transparent) 38%, transparent 66%),",
			"linear-gradient(180deg, color-mix(in srgb, var(--ground) 45%, transparent) 0, transparent 18%, transparent 66%, color-mix(in srgb, var(--ground) 92%, transparent) 100%); }",
			"<div class=\"hint\" data-a=\"back\"><span class=\"g\"></span><span>Back</span></div>",
			"<div class=\"hint\" data-a=\"ok\"><span class=\"g\"></span><span id=\"tp-hint\">Play</span></div>",
		};
		for (unsigned i = 0; home && i < sizeof rules / sizeof rules[0]; i++)
			CHECK(strstr(home, rules[i]), "home.html no longer has: %s", rules[i]);
		free(home);

		/* the boxes and pens against Edge's (home-1920.txt, measure.mjs with the page open on the Library's first
		 * title, the rise's transition off): the tops, the baselines and the fixed boxes exactly; the Play pill's and
		 * the ring's widths, which hold our text's advance, within the text's tolerance (text_tol). The facts' Edge
		 * baseline is the flex box's (its first item a star span), so only its top and left are read; ours is the
		 * Label's rule, the Home's facts' offset in Edge (base - top). */
		const struct page_pos pp = page_pos(&f, true, false), pn = page_pos(&f, false, false);
		const struct m_elem *ec = find_elem(&m, "crumb"), *ef = find_elem(&m, "tpfacts"), *ep = find_elem(&m, "tpplay"),
		                    *eh = find_elem(&m, "facts");
		const struct m_box *bci = find_box(&m, "crumbicon"), *blg = find_box(&m, "tplogo"), *bpl = find_box(&m, "tpplay"),
		                   *bpi = find_box(&m, "tpplayicon"), *brg = find_box(&m, "tpring");
		CHECK(ec && ef && ep && eh && bci && blg && bpl && bpi && brg, "home-1920.txt has no title page (measure.mjs)");
		if (ec && ef && ep && eh && bci && blg && bpl && bpi && brg) {
			const double tol = text_tol(&m, UI_TITLE, ep);
			CHECK(ec->top == PAGE_CRUMB_Y && ec->left == pp.crumb_x && ec->base == pp.crumb_base,
			      "crumb: ours x %d base %d, Edge's top %.3f x %.3f base %.3f", pp.crumb_x, pp.crumb_base, ec->top,
			      ec->left, ec->base);
			CHECK(bci->x == pp.crumb_icon_x && bci->y == pp.crumb_icon_y && bci->w == PS_CHEVRON_PX && bci->h == PS_CHEVRON_PX,
			      "crumb's arrow: ours %d %d, Edge's %.3f %.3f %.3f %.3f", pp.crumb_icon_x, pp.crumb_icon_y, bci->x,
			      bci->y, bci->w, bci->h);
			CHECK(blg->x == PAGE_LOGO_X && blg->y == PAGE_LOGO_Y && blg->w == PAGE_LOGO_W && blg->h == PAGE_LOGO_H,
			      "logo box: Edge's %.3f %.3f %.3f %.3f", blg->x, blg->y, blg->w, blg->h);
			CHECK(ef->top == PAGE_FACTS_Y && ef->left == UI_EDGE && pp.facts_base - PAGE_FACTS_Y == eh->base - eh->top,
			      "facts: ours base %d, Edge's top %.3f x %.3f (the Label's offset %.3f)", pp.facts_base, ef->top,
			      ef->left, eh->base - eh->top);
			CHECK(ep->left == pp.play_text_x && ep->base == pp.play_base && ep->top == 656,
			      "Play's text: ours x %d base %d, Edge's %.3f %.3f", pp.play_text_x, pp.play_base, ep->left, ep->base);
			CHECK(bpi->x == pp.play_icon_x && bpi->y == pp.play_icon_y && bpi->w == PS_TRI_PX && bpi->h == PS_TRI_PX,
			      "Play's icon: ours %d %d, Edge's %.3f %.3f %.3f %.3f", pp.play_icon_x, pp.play_icon_y, bpi->x, bpi->y,
			      bpi->w, bpi->h);
			CHECK(bpl->x == UI_EDGE && bpl->y == PAGE_ACTS_Y && bpl->h == PS_PLAY_D && fabs(bpl->w - pp.play_w) <= tol,
			      "Play's pill: ours w %d, Edge's %.3f %.3f %.3f %.3f (tolerance %.3f)", pp.play_w, bpl->x, bpl->y,
			      bpl->w, bpl->h, tol);
			CHECK(brg->x == pp.ring_x && brg->y == pp.ring_y && brg->h == pp.ring_h && brg->h == PS_RING_D &&
			              fabs(brg->w - pp.ring_w) <= tol,
			      "ring: ours %d %d %d %d, Edge's %.3f %.3f %.3f %.3f", pp.ring_x, pp.ring_y, pp.ring_w, pp.ring_h,
			      brg->x, brg->y, brg->w, brg->h);
			CHECK(pn.name_x == PAGE_LOGO_X && pn.name_w == PAGE_LOGO_W && pp.name_x == PAGE_LOGO_X + 228 &&
			              pp.name_w == 372,
			      "the name's column: with an icon %d %d, without %d %d", pp.name_x, pp.name_w, pn.name_x, pn.name_w);
			printf("page: crumb, logo box, facts, Play's text, icon, pill and ring at Edge's (Play %d wide, Edge's "
			       "%.3f, tolerance %.3f)\n", pp.play_w, bpl->w, tol);
		}

		/* the shapes: 4 x 4 against 16 x 16 within 32 + 8 + 1 of 255 (the pill ends' tolerance, section 8); the
		 * triangle's area at 16 x 16 within 1 % of 12.5 x 15 / 2 units of the 24 viewBox, scaled to 26 px (at 4 x 4 its
		 * vertical edge, at 7.58 px, is counted 1 / 12 px wide too much a line: 1.3 %); points by hand: the
		 * Play end solid at its disc's centre, the ring's strip solid and its hole empty. Control: baked one unit
		 * lower and right (each shape must leave the tolerance). */
		{
			const unsigned rw = ps_row_w(1080), rh = ps_rows_h(1080);
			const size_t sz = (size_t)rw * rh * 4;
			uint8_t *mine = calloc(sz, 1), *fine = calloc(sz, 1), *moved = calloc(sz, 1);
			if (!mine || !fine || !moved)
				return 1;
			ps_bake(mine, rw, 0, 0, 1080);
			ps_bake_n(fine, rw, 0, 0, 1080, 0, 16);
			ps_bake_n(moved, rw, 0, 0, 1080, 1, 4);
			const int TOL = 32 + 8 + 1;
			int worst = 0, moved_kinds = 0;
			double tri = 0;
#define PSA(img, k, x, y) ((int)(img)[((size_t)((y) + ps_y(k, 1080)) * rw + ps_x(k, 1080) + (x)) * 4 + 3])
			for (unsigned k = 0; k < PS_NKINDS; k++) {
				int mx = 0, mv = 0;
				for (unsigned y = 0; y < ps_h_px(k, 1080); y++)
					for (unsigned x = 0; x < ps_w_px(k, 1080); x++) {
						const int a = PSA(mine, k, x, y), d = abs(a - PSA(fine, k, x, y)), e = abs(PSA(moved, k, x, y) - PSA(fine, k, x, y));
						mx = d > mx ? d : mx;
						mv = e > mv ? e : mv;
						if (k == PS_TRI)
							tri += PSA(fine, k, x, y) / 255.0;
					}
				worst = mx > worst ? mx : worst;
				moved_kinds += mv > TOL;
				CHECK(mx <= TOL, "shape %s: 4x4 against 16x16 %d/255 (tolerance %d)", ps_names[k], mx, TOL);
			}
			const double tri_exact = 12.5 * 15 / 2 * (26.0 / 24) * (26.0 / 24);
			CHECK(fabs(tri - tri_exact) / tri_exact < 0.01, "Play's triangle: area %.2f px, exact %.2f", tri, tri_exact);
			CHECK(PSA(mine, PS_PLAY_L, 35, 36) == 255 && PSA(mine, PS_PLAY_R, 0, 36) == 255 && PSA(mine, PS_PLAY_L, 0, 0) == 0,
			      "Play's ends at points by hand");
			CHECK(PSA(mine, PS_RING_L, 40, 1) == 255 && PSA(mine, PS_RING_L, 1, 46) == 255 && PSA(mine, PS_RING_L, 40, 46) == 0 &&
			              PSA(mine, PS_RING_R, 5, 46) == 0 && PSA(mine, PS_RING_R, 44, 46) == 255,
			      "the ring's ends at points by hand");
#undef PSA
			free(mine);
			free(fine);
			free(moved);
			printf("page: shapes 4x4 against 16x16 largest %d/255 (tolerance %d); the triangle %.2f px, exact %.2f\n", worst,
			       TOL, tri, tri_exact);
			const int s32 = moved_kinds == PS_NKINDS;
			printf("control shapes-moved   %s (%d of %d shapes leave the tolerance baked one unit lower and right)\n",
			       s32 ? "seen" : "NOT SEEN", moved_kinds, PS_NKINDS);
			seen += s32;
		}

		/* the scrim: the gradients at pixel centres by hand (a window 100 x 100: x 0, 37, 65, 66 give .875, .505,
		 * .0089, 0 of the ground: 1792, 1034, 18, 0 in 2048ths; y 0, 17, 18, 99 give .4375, .0125, 0, .9065: 896, 26,
		 * 0, 1856). Control: the vertical one read bottom to top (must differ). */
		{
			static const unsigned hx[] = { 0, 37, 65, 66 }, ha[] = { 1792, 1034, 18, 0 };
			static const unsigned vy[] = { 0, 17, 18, 99 }, va[] = { 896, 26, 0, 1856 };
			int bad = 0, flipped = 0;
			for (unsigned i = 0; i < 4; i++) {
				bad += page_scrim_x(hx[i], 100) != ha[i];
				bad += page_scrim_y(vy[i], 100) != va[i];
				flipped += page_scrim_y(99 - vy[i], 100) != va[i];
			}
			CHECK(!bad, "the page's scrim: %d of 8 points differ from the gradients by hand", bad);
			printf("page: the scrim's two gradients at 8 points by hand\n");
			const int s33 = flipped > 0;
			printf("control scrim-flipped  %s (%d of 4 points differ read bottom to top)\n", s33 ? "seen" : "NOT SEEN", flipped);
			seen += s33;
		}

		/* the scene: 2560 x 1080 (a wider screen, the grid centred), the page open over the Library on a title with an
		 * icon, then on one without; a backdrop. The scrim: the first solid rectangles, every line's at the
		 * window's right edge (where the horizontal one is 0) and every column's on the middle line (where the vertical
		 * one is 0) at the gradient; no flat scrim. The text at its pens (crumb, name, facts, Play, the hints Back and
		 * Play), the icon's quad at the logo box's foot, no tab's text. Control: the same scene closed draws the tabs. */
		{
			const unsigned W = 2560, H = 1080;
			const struct lib_geom g = lib_geom_for(H);
			const struct ui_theme *th = &ui_themes[UI_AURORA];
			static struct ui_quad q[4][8192];
			struct title t[3];
			memset(t, 0, sizeof t);
			snprintf(t[0].name, sizeof t[0].name, "Cube");
			snprintf(t[1].name, sizeof t[1].name, "Marvel's Spider-Man 2");
			snprintf(t[1].facts, sizeof t[1].facts, "Ready");
			snprintf(t[2].name, sizeof t[2].name, "Triangle");
			t[0].tile = -1;
			t[1].tile = (int)LIB_TILE_COVER + 1;
			t[2].tile = -1;
			const int ox = (int)(W - 1920) / 2;
			int bad = 0, tabs_closed = 0;
			for (unsigned run = 0; run < 2; run++) {
				struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
				                    { q[3], 0, 8192, false, 0, 0 } };
				struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .page_f = 1, .page_o = 1,
				                   .lsel = run ? 2 : 1, .sel = 0, .pad = true, .back_n = 1,
				                   .back_a = { 2048 } };
				snprintf(s.clock, sizeof s.clock, "21:40");
				scene(&L, &f, &g, W, H, t, 3, &s, th);
				CHECK(!L.under.overflow && !L.img.overflow && !L.over.overflow, "the page's lists overflow");
				/* the scrim's lines, then its columns */
				unsigned i = 0, y = 0, x = 0;
				for (; i < L.under.n && L.under.q[i].x == 0 && L.under.q[i].w == (int)W && y < H; i++) {
					const struct ui_quad *r = &L.under.q[i];
					for (; y < (unsigned)r->y; y++)
						bad += page_scrim_y(y, H) != 0;
					for (; y < (unsigned)(r->y + r->h); y++)
						bad += (unsigned)(r->rgba[3] * 2048.0f + 0.5f) != page_scrim_y(y, H);
				}
				for (; y < H; y++)
					bad += page_scrim_y(y, H) != 0;
				for (; i < L.under.n && L.under.q[i].y == 0 && L.under.q[i].h == (int)H && x < W; i++) {
					const struct ui_quad *r = &L.under.q[i];
					for (; x < (unsigned)r->x; x++)
						bad += page_scrim_x(x, W) != 0;
					for (; x < (unsigned)(r->x + r->w); x++)
						bad += (unsigned)(r->rgba[3] * 2048.0f + 0.5f) != page_scrim_x(x, W);
				}
				for (; x < W; x++)
					bad += page_scrim_x(x, W) != 0;
				for (unsigned k = 0; k < L.under.n; k++)
					bad += L.under.q[k].w == (int)W && L.under.q[k].h == (int)H;      /* the flat scrim */
				const unsigned ti = s.lsel;
				const struct page_pos p = page_pos(&f, t[ti].tile >= 0, false);
				const int top = PAGE_LOGO_Y + PAGE_LOGO_H - (run ? 1 : 2) * 56;
				CHECK(has_text(&L.over, &f, UI_BODY, ox + p.crumb_x, p.crumb_base, "Library"),
				      "page %u: the crumb", run);
				if (!run)
					CHECK(has_text(&L.over, &f, UI_HEADLINE, ox + p.name_x, ui_baseline(&f, UI_HEADLINE, top), "Marvel's") &&
					              has_text(&L.over, &f, UI_HEADLINE, ox + p.name_x, ui_baseline(&f, UI_HEADLINE, top + 56),
					                       "Spider-Man 2"),
					      "page 0: the name in two lines beside the icon, the last ending at y 500");
				else
					CHECK(has_text(&L.over, &f, UI_HEADLINE, ox + PAGE_LOGO_X, ui_baseline(&f, UI_HEADLINE, top), "Triangle"),
					      "page 1: the name alone in the logo box");
				if (!run)
					CHECK(has_text(&L.over, &f, UI_LABEL, ox + UI_EDGE, p.facts_base, "Ready"), "page 0: the facts");
				CHECK(has_text(&L.over, &f, UI_TITLE, ox + p.play_text_x, p.play_base, PAGE_PLAY), "page %u: Play's text", run);
				struct hint_pos hp[PAGE_NHINTS];
				hint_row(&f, page_hints, PAGE_NHINTS, hp);
				CHECK(has_text(&L.over, &f, UI_LABEL, ox + hp[0].verb_x, hint_base(&f), "Back") &&
				              has_text(&L.over, &f, UI_LABEL, ox + hp[1].verb_x, hint_base(&f), PAGE_PLAY),
				      "page %u: the hints Back and Play", run);
				static const struct want_hint wants[2] = { { "Back", PROMPT_CIRCLE }, { PAGE_PLAY, PROMPT_CROSS } };
				CHECK(hints_ok(&L, &f, &g, ox, wants, 2), "page %u: the circle beside Back, the cross beside Play", run);
				const struct bar_pos bp = bar_pos(&f, "21:40");
				CHECK(!has_text(&L.over, &f, UI_BODY, ox + bp.text_x[0], bp.tab_base, "Home"), "page %u: a tab drawn", run);
				bool icon = false;
				unsigned tx, ty;
				lib_card_xy(&g, 1, LIB_CARD_PAGE, &tx, &ty);
				for (unsigned k = 0; k < L.img.n; k++)
					icon |= L.img.q[k].x == ox + PAGE_LOGO_X && L.img.q[k].y == PAGE_LOGO_Y && L.img.q[k].w == 200 &&
					        L.img.q[k].h == 200 && L.img.q[k].u == tx && L.img.q[k].v == ty;
				CHECK(icon == !run, "page %u: the icon's quad %s", run, run ? "drawn for a title without one" : "missing");
				/* control: closed, the same state draws the tabs */
				struct layers L2 = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
				                     { q[3], 0, 8192, false, 0, 0 } };
				s.page = false;
				scene(&L2, &f, &g, W, H, t, 3, &s, th);
				tabs_closed += has_text(&L2.over, &f, UI_BODY, ox + bp.text_x[0], bp.tab_base, "Home");
			}
			CHECK(!bad, "the page's scrim in the scene: %d lines, columns or a flat scrim differ", bad);
			printf("page: the scene at 2560 x 1080 on a title with an icon (two lines) and one without: the scrim's %u "
			       "lines and %u columns at the gradients, no flat scrim; crumb, name, facts, Play, hints, no tabs\n", H, W);
			const int s34 = tabs_closed == 2;
			printf("control page-tabs      %s (%d of 2 closed scenes draw the tabs the page hides)\n", s34 ? "seen" : "NOT SEEN",
			       tabs_closed);
			seen += s34;
		}
	}

	/* ---- 17. Information (launcher/home.h sheet_*, page_pos; launcher/dirsize.h; step (e2)) ---- */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "shell/design/home.html");
		static const char *const rules[] = {
			".tp-acts { position: absolute; left: 96px; top: 640px; display: flex; gap: 28px; align-items: flex-start; }",
			".tp-b { position: relative; display: flex; flex-direction: column; align-items: center; gap: 10px; min-width: 96px; color: var(--dim); }",
			".tp-round { width: 72px; height: 72px; border-radius: 50%; display: flex; align-items: center; justify-content: center;",
			"background: var(--glass-strong); border: 1px solid var(--line); color: var(--ink); transition: background 160ms, color 160ms; }",
			".tp-round svg { width: 30px; height: 30px; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; stroke-linejoin: round; }",
			".tp-b.focused { color: var(--ink); }",
			"<circle cx=\"12\" cy=\"12\" r=\"9\"/><path d=\"M12 11v6M12 7.5v.01\"/></svg></div><span class=\"t28\">Information</span></div>",
			".tp-sheet { position: absolute; right: 48px; top: 48px; bottom: 48px; width: 680px; padding: 48px; border-radius: var(--r-ring); z-index: 6;",
			"border: 1px solid var(--line); box-shadow: -24px 0 64px rgba(0,0,0,.4);",
			".tp-sheet dl { margin-top: 40px; display: flex; flex-direction: column; }",
			".tp-sheet dt { color: var(--dim); font-size: 28px; line-height: 36px; }",
			".tp-sheet dd { margin: 2px 0 22px; }",
			".tp-sheet .close { position: absolute; left: 48px; bottom: 44px; display: flex; gap: 14px; align-items: center; }",
			"<div class=\"tp-sheet t32\" id=\"tp-sheet\">",
			"<div class=\"t28 dim\" id=\"tp-sheet-name\" style=\"margin-top:8px\"></div>",
			"const ACT_HINT = [\"Play\", \"Select\", \"Select\", \"Select\"];",
			"if (page.info) { page.info = false; beep(); layoutPage(); return; }",
			"if (page.menu || page.info) { page.menu = page.info = false; beep(); layoutPage(); return; }",
			"--r-ring: 28px;",
		};
		for (unsigned i = 0; home && i < sizeof rules / sizeof rules[0]; i++)
			CHECK(strstr(home, rules[i]), "home.html no longer has: %s", rules[i]);
		free(home);

		/* against Edge's (home-1920.txt): Favorite and Options hidden, so Information follows Play */
		const struct page_pos pp = page_pos(&f, true, false);
		const struct sheet_pos sp = sheet_pos();
		const struct m_elem *el = find_elem(&m, "tpinfolabel"), *et = find_elem(&m, "sheettitle"),
		                    *en = find_elem(&m, "sheetname"), *d0 = find_elem(&m, "sheetdt0"), *v0 = find_elem(&m, "sheetdd0"),
		                    *d1 = find_elem(&m, "sheetdt1"), *eb = find_elem(&m, "sheetback"), *ep = find_elem(&m, "tpplay");
		const struct m_box *bi = find_box(&m, "tpinfo"), *bic = find_box(&m, "tpinfoicon"), *br = find_box(&m, "tpinforing"),
		                   *bs = find_box(&m, "tpsheet"), *bp = find_box(&m, "sheetprompt");
		const bool have = el && et && en && d0 && v0 && d1 && eb && ep && bi && bic && br && bs && bp;
		CHECK(have, "home-1920.txt has no Information (measure.mjs, step (e2))");
		if (have) {
			/* the column's x holds Play's width (our advance against Edge's): Play's tolerance, then the label's own
			 * centring (half its width's tolerance); the ring's x is Edge's offsetLeft, rounded */
			const double tp = text_tol(&m, UI_TITLE, ep), tl = text_tol(&m, UI_LABEL, el);
			CHECK(bi->y == PAGE_ACTS_Y && bi->w == PS_PLAY_D && bi->h == PS_PLAY_D && fabs(bi->x - pp.info_x) <= tp + tl / 2 + 1,
			      "Information's button: ours x %d, Edge's %.3f %.3f %.3f %.3f (tolerance %.3f)", pp.info_x, bi->x, bi->y,
			      bi->w, bi->h, tp + tl / 2 + 1);
			CHECK(bic->x - bi->x == pp.info_icon_x - pp.info_x && bic->y == pp.info_icon_y && bic->w == PS_INFO_PX &&
			              bic->h == PS_INFO_PX,
			      "Information's icon: ours +%d, %d; Edge's %.3f %.3f %.3f %.3f", pp.info_icon_x - pp.info_x, pp.info_icon_y,
			      bic->x, bic->y, bic->w, bic->h);
			CHECK(br->y == pp.info_ring_y && br->w == PS_RING_D && br->h == PS_RING_D && fabs(br->x - pp.info_ring_x) <= tp + tl / 2 + 1,
			      "Information's ring: ours %d %d, Edge's %.3f %.3f %.3f %.3f", pp.info_ring_x, pp.info_ring_y, br->x, br->y,
			      br->w, br->h);
			CHECK(el->top == PAGE_ACTS_Y + PS_PLAY_D + PAGE_B_GAP && el->base == pp.info_label_base &&
			              fabs(el->left - pp.info_label_x) <= tp + 1 && fabs(el->w - ui_text_width(&f, UI_LABEL, PAGE_INFO)) <= tl,
			      "Information's label: ours x %d base %d w %d, Edge's top %.3f x %.3f base %.3f w %.3f", pp.info_label_x,
			      pp.info_label_base, ui_text_width(&f, UI_LABEL, PAGE_INFO), el->top, el->left, el->base, el->w);
			CHECK(bs->x == sp.x && bs->y == sp.y && bs->w == sp.w && bs->h == sp.h,
			      "the sheet: ours %d %d %d %d, Edge's %.3f %.3f %.3f %.3f", sp.x, sp.y, sp.w, sp.h, bs->x, bs->y, bs->w, bs->h);
			CHECK(et->top == sp.title_top && et->left == sp.cx && et->base == ui_baseline(&f, UI_HEADLINE, sp.title_top) &&
			              et->size == 48 && et->weight == 600,
			      "the sheet's title: ours %d %d, Edge's top %.3f x %.3f base %.3f", sp.cx, sp.title_top, et->top, et->left,
			      et->base);
			CHECK(en->top == sp.name_top && en->left == sp.cx && en->base == ui_baseline(&f, UI_LABEL, sp.name_top),
			      "the sheet's name: ours top %d, Edge's %.3f %.3f %.3f", sp.name_top, en->top, en->left, en->base);
			const int dd_top = sp.row_top + (int)ui_styles[UI_LABEL].line + SHEET_DD_TOP;
			const int pitch = (int)ui_styles[UI_LABEL].line + SHEET_DD_TOP + (int)ui_styles[UI_BODY].line + SHEET_DD_BOTTOM;
			CHECK(d0->top == sp.row_top && d0->left == sp.cx && d0->base == ui_baseline(&f, UI_LABEL, sp.row_top) &&
			              v0->top == dd_top && v0->left == sp.cx && v0->base == ui_baseline(&f, UI_BODY, dd_top) &&
			              v0->size == 32 && v0->weight == 400 && d1->top == sp.row_top + pitch,
			      "the sheet's rows: ours dt %d dd %d next %d, Edge's %.3f %.3f %.3f", sp.row_top, dd_top, sp.row_top + pitch,
			      d0->top, v0->top, d1->top);
			const int back_base = ui_baseline(&f, UI_LABEL, ui_centre_top(UI_LABEL, sp.close_y, UI_PAD_PROMPT));
			CHECK(bp->x == sp.close_x && bp->y == sp.close_y && bp->w == UI_PAD_PROMPT && bp->h == UI_PAD_PROMPT &&
			              eb->left == sp.close_x + UI_PAD_PROMPT + PROMPT_GAP && eb->base == back_base,
			      "the sheet's Back: ours %d %d base %d, Edge's %.3f %.3f, %.3f %.3f", sp.close_x, sp.close_y, back_base,
			      bp->x, bp->y, eb->left, eb->base);
			printf("information: the button (x %d, Edge's %.3f), icon, ring, label; the sheet's box, title, name, rows and "
			       "Back at Edge's\n", pp.info_x, bi->x);
		}

		/* the new shapes at points by hand (1080 lines): the edge's top row solid, its inside empty; the sheet's disc
		 * full at its centre and empty in its corner, its edge solid at the top and empty inside; the icon's ring at
		 * its top, its stem, the gap between dot and stem; the icon's area at 16 x 16 within 1 % of the exact one */
		{
			const unsigned rw = ps_row_w(1080), rh = ps_rows_h(1080);
			uint8_t *mine = calloc((size_t)rw * rh * 4, 1), *fine = calloc((size_t)rw * rh * 4, 1);
			if (!mine || !fine)
				return 1;
			ps_bake(mine, rw, 0, 0, 1080);
			ps_bake_n(fine, rw, 0, 0, 1080, 0, 16);
#define PSA(img, k, x, y) ((int)(img)[((size_t)((y) + ps_y(k, 1080)) * rw + ps_x(k, 1080) + (x)) * 4 + 3])
			CHECK(PSA(mine, PS_EDGE_L, 35, 0) == 255 && PSA(mine, PS_EDGE_L, 35, 36) == 0 && PSA(mine, PS_EDGE_R, 0, 71) == 255 &&
			              PSA(mine, PS_EDGE_R, 0, 36) == 0 && PSA(mine, PS_EDGE_L, 0, 36) == 255,
			      "the edge's ends at points by hand");
			CHECK(PSA(mine, PS_SHEET, 28, 28) == 255 && PSA(mine, PS_SHEET, 0, 0) == 0 && PSA(mine, PS_SHEET_EDGE, 28, 0) == 255 &&
			              PSA(mine, PS_SHEET_EDGE, 28, 28) == 0 && PSA(mine, PS_SHEET_EDGE, 0, 0) == 0,
			      "the sheet's corners at points by hand");
			CHECK(PSA(mine, PS_INFO, 14, 3) == 255 && PSA(mine, PS_INFO, 14, 17) == 255 && PSA(mine, PS_INFO, 14, 11) == 0,
			      "the information icon at points by hand");
			double area = 0;
			for (unsigned y = 0; y < ps_h_px(PS_INFO, 1080); y++)
				for (unsigned x = 0; x < ps_w_px(PS_INFO, 1080); x++)
					area += PSA(fine, PS_INFO, x, y) / 255.0;
#undef PSA
			/* the ring (radius 8 to 10), the stem 6 long and 2 wide with two half-disc caps, the dot a disc of radius 1
			 * (its 0.01 length ignored): in the 24 viewBox, scaled to 30 px */
			const double exact = (M_PI * (100 - 64) + 6 * 2 + M_PI + M_PI) * (30.0 / 24) * (30.0 / 24);
			CHECK(fabs(area - exact) / exact < 0.01, "the information icon: area %.2f px, exact %.2f", area, exact);
			CHECK(ps_rows_h(1080) + lib_geom_for(1080).tile > 0 &&
			              2 * (brand_h(1080) + 1) + prompt_px(1080) + 1 + pill_row_h(1080) + 1 + ps_rows_h(1080) <=
			                      lib_geom_for(1080).tile &&
			              ps_row_w(1080) <= lib_geom_for(1080).tile,
			      "the page's shapes leave the atlas's tile 2 (%u x %u below the pills)", ps_row_w(1080), ps_rows_h(1080));
			printf("information: the new shapes at points by hand; the icon %.2f px, exact %.2f; tile 2 holds both rows\n",
			       area, exact);
			free(mine);
			free(fine);
		}

		/* the texts: sizes, rows, a path's wrap */
		{
			char b[32];
			int bad = 0;
			static const struct { unsigned long long v; const char *s; } sz[] = {
				{ 0, "0 bytes" }, { 999, "999 bytes" }, { 1000, "1.0 KB" }, { 85566464, "85.6 MB" },
				{ 12228413952ull, "12.2 GB" }, { 190841915904ull, "190.8 GB" } };
			for (unsigned i = 0; i < sizeof sz / sizeof sz[0]; i++) {
				size_text(sz[i].v, b, sizeof b);
				bad += strcmp(b, sz[i].s) != 0;
			}
			CHECK(!bad, "the sizes' text: %d of 6 differ", bad);
			struct title t;
			memset(&t, 0, sizeof t);
			const char *key[SHEET_ROWS];
			char val[SHEET_ROWS][520];
			sheet_rows(&t, key, val);
			CHECK(!strcmp(val[0], "None") && !strcmp(val[2], "None") && !strcmp(val[3], "None"),
			      "a titles.conf entry's rows: %s / %s / %s", val[0], val[2], val[3]);
			t.game = true;
			snprintf(t.id, sizeof t.id, "PPSA00001");
			snprintf(t.dir, sizeof t.dir, "/games/PPSA00001");
			sheet_rows(&t, key, val);
			CHECK(!strcmp(key[0], "Title ID") && !strcmp(val[0], "PPSA00001") && !strcmp(val[1], "None") &&
			              !strcmp(val[2], "Counting...") && !strcmp(val[3], "/games/PPSA00001"),
			      "a game's rows before the count: %s / %s / %s / %s", val[0], val[1], val[2], val[3]);
			t.size_state = SIZE_DONE;
			t.size = 12228413952ull;
			sheet_rows(&t, key, val);
			CHECK(!strcmp(val[2], "12.2 GB"), "a game's size once counted: %s", val[2]);
			char lines[2][200];
			const char *path = "/home/someone/ariel-lab/root/user/app/PPSA12345-app0";
			const int w = ui_text_width(&f, UI_BODY, "/home/someone/ariel-lab/root/user/") + 1;
			const unsigned n = path_wrap(&f, UI_BODY, path, w, lines, 2);
			CHECK(n == 2 && !strcmp(lines[0], "/home/someone/ariel-lab/root/user/") && !strcmp(lines[1], "app/PPSA12345-app0"),
			      "the path's wrap: %u lines, \"%s\" \"%s\"", n, n ? lines[0] : "", n > 1 ? lines[1] : "");
			const unsigned n1 = path_wrap(&f, UI_BODY, "/short", w, lines, 2);
			CHECK(n1 == 1 && !strcmp(lines[0], "/short"), "a short path: %u lines", n1);
			struct param_info pi;
			char err[160];
			static const char js[] = "{\"titleId\":\"PPSA00001\",\"contentVersion\":\"01.002.000\",\"x\":{\"contentVersion\":\"9\"}}";
			CHECK(!param_parse(js, sizeof js - 1, &pi, err, sizeof err) && !strcmp(pi.version, "01.002.000") &&
			              !strcmp(pi.title_id, "PPSA00001"),
			      "param.json's contentVersion: \"%s\"", pi.version);
			printf("information: 6 sizes, the rows of a titles.conf entry and of a game, a path wrapped after its '/', "
			       "contentVersion read at the top level only\n");
		}

		/* a folder's size: two files, a sub-folder, a hard link (once), read through a symbolic link to the folder;
		 * against the sum of lstat's blocks over the folder's inodes. Control: the sum over every name (the hard link
		 * counted twice) must differ. */
		{
			char root[] = "/tmp/ariel-dirsize-XXXXXX";
			CHECK(mkdtemp(root) != NULL, "mkdtemp");
			char d[100], a[200], b2[200], c[200], h[200], ln[100];
			snprintf(d, sizeof d, "%s/t", root);
			snprintf(a, sizeof a, "%s/a.bin", d);
			snprintf(c, sizeof c, "%s/sub", d);
			snprintf(b2, sizeof b2, "%s/sub/b.bin", d);
			snprintf(h, sizeof h, "%s/sub/a-again.bin", d);
			snprintf(ln, sizeof ln, "%s/link", root);
			mkdir(d, 0755);
			mkdir(c, 0755);
			static uint8_t buf[300000];
			memset(buf, 7, sizeof buf);
			FILE *fa = fopen(a, "wb"), *fb = fopen(b2, "wb");
			if (fa)
				fwrite(buf, 1, 200000, fa), fclose(fa);
			if (fb)
				fwrite(buf, 1, 300000, fb), fclose(fb);
			CHECK(!link(a, h) && !symlink(d, ln), "the hard link and the symbolic one");
			unsigned long long want = 0, twice = 0;
			const char *const each[] = { d, a, c, b2 };
			for (unsigned i = 0; i < 4; i++) {
				struct stat st;
				if (!lstat(each[i], &st))
					want += (unsigned long long)st.st_blocks * 512ull;
			}
			struct stat sa;
			twice = want + (!lstat(a, &sa) ? (unsigned long long)sa.st_blocks * 512ull : 0);
			unsigned long long got = 0, files = 0, big = 0;
			const int r = dirsize_walk(ln, &got, &files, &big);
			CHECK(!r && got == want && files == 2, "the folder's size: %llu bytes, %llu files (lstat's blocks: %llu)", got,
			      files, want);
			CHECK(big == 300000, "the largest file: %llu bytes (300000 written)", big);
			unsigned long long none = 0, nf = 0;
			char miss[640];
			snprintf(miss, sizeof miss, "%s/none", root);
			CHECK(dirsize_walk(miss, &none, &nf, NULL) == -1, "a missing folder");
			unlink(h);
			unlink(b2);
			unlink(a);
			unlink(ln);
			rmdir(c);
			rmdir(d);
			rmdir(root);
			printf("information: a folder's size through its link, %llu bytes on disk = lstat's blocks, the hard link once\n",
			       got);
			const int s36 = twice != got;
			printf("control links-twice    %s (every name summed: %llu bytes, the walk's %llu)\n", s36 ? "seen" : "NOT SEEN",
			       twice, got);
			seen += s36;
		}

		/* the scene, 2560 x 1080, the page on a game: Information focused (the disc in the focus colour at its x, the
		 * ring around it, the label in ink, the hint Select, Play's text in ink), then the sheet open (its title, the
		 * rows' keys and values at their pens, the close hint's Back; no status pill, no page hint row). Control: the
		 * same scene with the sheet closed draws the status pill. */
		{
			const unsigned W = 2560, H = 1080;
			const struct lib_geom g = lib_geom_for(H);
			const struct ui_theme *th = &ui_themes[UI_AURORA];
			static struct ui_quad q[4][8192];
			struct title t[1];
			memset(t, 0, sizeof t);
			snprintf(t[0].name, sizeof t[0].name, "Astro Bot");
			snprintf(t[0].id, sizeof t[0].id, "PPSA00001");
			snprintf(t[0].version, sizeof t[0].version, "01.002.000");
			snprintf(t[0].dir, sizeof t[0].dir, "/games/PPSA00001");
			t[0].game = true;
			t[0].tile = -1;
			t[0].size_state = SIZE_DONE;
			t[0].size = 85566464;
			const int ox = (int)(W - 1920) / 2;
			const struct page_pos p = page_pos(&f, false, false);
			const struct sheet_pos sp2 = sheet_pos();
			struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .page_f = 1, .page_o = 1, .pact = PACT_INFO,
			                   .pad = true };
			snprintf(s.clock, sizeof s.clock, "21:40");
			const struct bar_pos bp = bar_pos(&f, "21:40");
			float focus[4];
			ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
			int status_closed = 0;
			for (unsigned run = 0; run < 2; run++) {
				struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
				                    { q[3], 0, 8192, false, 0, 0 } };
				s.info = run == 1;
				scene(&L, &f, &g, W, H, t, 1, &s, th);
				CHECK(!L.under.overflow && !L.img.overflow && !L.over.overflow, "the sheet's lists overflow");
				const bool status = has_text(&L.over, &f, UI_LABEL, ox + bp.status_text_x, bp.status_base, "21:40");
				if (!run) {
					bool disc = false, ring = false;
					for (unsigned k = 0; k < L.img.n; k++) {
						const struct ui_quad *r = &L.img.q[k];
						disc |= r->x == ox + p.info_x && r->y == PAGE_ACTS_Y && r->w == 36 && r->h == 72 &&
						        !memcmp(r->rgba, focus, sizeof focus);
						ring |= r->x == ox + p.info_ring_x && r->y == p.info_ring_y && r->w == 46 && r->h == 92;
					}
					struct hint_pos hp[PAGE_NHINTS];
					hint_row(&f, page_hints_info, PAGE_NHINTS, hp);
					CHECK(disc && ring && has_text(&L.over, &f, UI_LABEL, ox + p.info_label_x, p.info_label_base, PAGE_INFO) &&
					              has_text(&L.over, &f, UI_TITLE, ox + p.play_text_x, p.play_base, PAGE_PLAY) &&
					              has_text(&L.over, &f, UI_LABEL, ox + hp[1].verb_x, hint_base(&f), PAGE_SELECT) && status,
					      "Information focused: disc %d ring %d, its label, Play, the hint Select, the status pill", disc, ring);
					static const struct want_hint wants[2] = { { "Back", PROMPT_CIRCLE }, { PAGE_SELECT, PROMPT_CROSS } };
					CHECK(hints_ok(&L, &f, &g, ox, wants, 2), "Information focused: the circle beside Back, the cross beside Select");
					status_closed = status;
				} else {
					static const char *const keys[] = { "Title ID", "Version", "Size on disk", "Folder" };
					static const char *const vals[] = { "PPSA00001", "01.002.000", "85.6 MB", "/games/PPSA00001" };
					int rows_bad = 0, top = sp2.row_top;
					for (unsigned r = 0; r < 4; r++) {
						rows_bad += !has_text(&L.over, &f, UI_LABEL, ox + sp2.cx, ui_baseline(&f, UI_LABEL, top), keys[r]);
						top += 36 + SHEET_DD_TOP;
						rows_bad += !has_text(&L.over, &f, UI_BODY, ox + sp2.cx, ui_baseline(&f, UI_BODY, top), vals[r]);
						top += 40 + SHEET_DD_BOTTOM;
					}
					struct hint_pos hp[PAGE_NHINTS];
					hint_row(&f, page_hints_info, PAGE_NHINTS, hp);
					CHECK(!rows_bad && has_text(&L.over, &f, UI_HEADLINE, ox + sp2.cx, ui_baseline(&f, UI_HEADLINE, sp2.title_top),
					                            SHEET_TITLE) &&
					              has_text(&L.over, &f, UI_LABEL, ox + sp2.cx, ui_baseline(&f, UI_LABEL, sp2.name_top), "Astro Bot") &&
					              has_text(&L.over, &f, UI_LABEL, ox + sp2.close_x + UI_PAD_PROMPT + PROMPT_GAP,
					                       ui_baseline(&f, UI_LABEL, ui_centre_top(UI_LABEL, sp2.close_y, UI_PAD_PROMPT)), "Back") &&
					              !status && !has_text(&L.over, &f, UI_LABEL, ox + hp[1].verb_x, hint_base(&f), PAGE_SELECT),
					      "the sheet open: %d of 8 row texts missing; its title, name, Back; no status pill, no hint row",
					      rows_bad);
					CHECK(hint_shape_ok(&L.img, &g, ox + sp2.close_x, sp2.close_y, PROMPT_CIRCLE) && hints_ok(&L, &f, &g, ox, NULL, 0),
					      "the sheet open: the circle beside its Back, no shape on the hint row");
				}
			}
			printf("information: the scene at 2560 x 1080 with Information focused and with the sheet open\n");
			const int s37 = status_closed;
			printf("control sheet-status   %s (the closed sheet's scene draws the status pill the open one covers)\n",
			       s37 ? "seen" : "NOT SEEN");
			seen += s37;
		}
	}

	/* ---- 18. Settings (launcher/settings.h settings_build; home.h set_pos, nav_settings, settings_scene; step (f)) ---- */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "shell/design/home.html");
		static const char *const rules[] = {
			".srail { position: absolute; left: 96px; top: 176px; width: 380px; display: flex; flex-direction: column; gap: 8px; }",
			".scat { padding: 14px 28px; border-radius: 18px; color: var(--dim); transition: background 160ms, color 160ms; }",
			".scat.current { background: var(--line); color: var(--ink); }",
			".scat.focused { background: var(--accent); color: var(--ground); }",
			".srows { position: absolute; left: 510px; top: 166px; width: 740px; height: 788px; padding: 10px; overflow: hidden;",
			".srow { padding: 16px 28px; border-radius: 18px; background: var(--glass); display: flex; justify-content: space-between; gap: 24px;",
			"outline: 4px solid transparent; outline-offset: 6px;",
			".srow.focused { background: var(--accent); color: var(--ground); outline-color: var(--accent); }",
			".srows.unfocused .srow { background: color-mix(in srgb, var(--glass) 70%, transparent); }",
			".sprev { position: absolute; left: 1288px; top: 176px; width: 536px; height: 640px; padding: 32px; border-radius: var(--r-ring);",
			".sprev h2 { font-size: 32px; line-height: 40px; font-weight: 600; }",
			".sprev .note { position: static; margin-top: 8px; text-align: left; }",
			".sprev .src { position: absolute; left: 32px; right: 32px; bottom: 28px; display: flex; gap: 12px; align-items: center; }",
			".sprev .src i { width: 12px; height: 12px; border-radius: 50%; flex: none; }",
			".src-board i { background: var(--accent); } .src-sdk i, .src-design i, .src-system i { background: var(--ink); }",
			"if (dx > 0) { if (CATS[set.cat].rows.every((r) => r.off)) return; st.zone = \"rows\"; set.row = 0; beep(); layoutSet(); return; }",
			"if (dy < 0 && set.cat === 0) { st.zone = \"bar\"; st.bar = 2; beep(); showSection(2); return; }",
			"if (dy && n !== set.cat) { set.cat = n; set.row = 0; beep(); layoutSet(); }",
			"if (dx < 0) { st.zone = \"rail\"; beep(); layoutSet(); return; }",
			"if (dy < 0 && set.row === 0) { st.zone = \"bar\"; st.bar = 2; beep(); showSection(2); return; }",
			"if (st.zone === \"rows\") { st.zone = \"rail\"; beep(); layoutSet(); return; }",
		};
		for (unsigned i = 0; home && i < sizeof rules / sizeof rules[0]; i++)
			CHECK(strstr(home, rules[i]), "home.html no longer has: %s", rules[i]);
		free(home);

		/* against Edge's (home-1920.txt, the prototype's Display: its first two categories, its first two rows, the
		 * preview): boxes exact (whole design px from the CSS), text pens within 0.5, the value's right end within
		 * its width's tolerance (text_tol) */
		const struct set_pos sp = set_pos();
		struct { const char *name; double x, y, w, h; } bx[] = {
			{ "scat0", SET_RAIL_X, set_cat_y(0), SET_RAIL_W, sp.cat_h },
			{ "scat1", SET_RAIL_X, set_cat_y(1), SET_RAIL_W, sp.cat_h },
			{ "srow0", SET_ROWS_X, set_row_y(0), SET_ROW_W, sp.row_h },
			{ "srow1", SET_ROWS_X, set_row_y(1), SET_ROW_W, sp.row_h },
			{ "sprev", SET_PREV_X, SET_PREV_Y, SET_PREV_W, SET_PREV_H },
			{ "spsrcdot", sp.dot_x, sp.dot_y, PS_DOT_D, PS_DOT_D },
		};
		for (unsigned i = 0; i < sizeof bx / sizeof bx[0]; i++) {
			const struct m_box *b = find_box(&m, bx[i].name);
			CHECK(b && fabs(b->x - bx[i].x) < 0.01 && fabs(b->y - bx[i].y) < 0.01 && fabs(b->w - bx[i].w) < 0.01 &&
			              fabs(b->h - bx[i].h) < 0.01,
			      "Settings' %s at %.0f %.0f %.0f x %.0f, Edge's %.3f %.3f %.3f x %.3f", bx[i].name, bx[i].x, bx[i].y,
			      bx[i].w, bx[i].h, b ? b->x : -1, b ? b->y : -1, b ? b->w : -1, b ? b->h : -1);
		}
		struct { const char *name; unsigned style; int x, top; } tx[] = {
			{ "scat1", UI_BODY, SET_RAIL_X + SET_CAT_PAD_X, set_cat_y(1) + SET_CAT_PAD_Y },
			{ "srow0label", UI_BODY, SET_ROWS_X + SET_ROW_PAD_X, set_row_y(0) + SET_ROW_PAD_Y },
			{ "sph", UI_TITLE, sp.text_x, sp.title_top },
			{ "spnote", UI_LABEL, sp.text_x, sp.note_top },
			{ "spsrc", UI_LABEL, sp.src_x, sp.src_top },
		};
		for (unsigned i = 0; i < sizeof tx / sizeof tx[0]; i++) {
			const struct m_elem *e = find_elem(&m, tx[i].name);
			const int base = ui_baseline(&f, tx[i].style, tx[i].top);
			CHECK(e && e->size == ui_styles[tx[i].style].px && e->weight == ui_styles[tx[i].style].weight &&
			              fabs(e->left - tx[i].x) <= 0.5 && fabs(e->base - base) <= 0.5 &&
			              /* scat1 is an inline span: its top is the font's content area, not the line box */
			              (i == 0 || fabs(e->top - tx[i].top) <= 0.5),
			      "Settings' %s at x %d top %d base %d, Edge's %.3f %.3f %.3f", tx[i].name, tx[i].x, tx[i].top, base,
			      e ? e->left : -1, e ? e->top : -1, e ? e->base : -1);
		}
		const struct m_elem *ev = find_elem(&m, "srow0value");
		const int vend = SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X;
		CHECK(ev && fabs(ev->left + ev->w - vend) <= 0.5 &&
		              fabs(ui_text_width(&f, UI_BODY, ev->text) - ev->w) <= text_tol(&m, UI_BODY, ev) &&
		              fabs(ev->base - ui_baseline(&f, UI_BODY, set_row_y(0) + SET_ROW_PAD_Y)) <= 0.5,
		      "Settings' value ends at %d, Edge's at %.3f (width ours %d, Edge's %.3f)", vend,
		      ev ? ev->left + ev->w : -1, ev ? ui_text_width(&f, UI_BODY, ev->text) : -1, ev ? ev->w : -1);
		printf("settings: rail, rows, preview and its source at Edge's (6 boxes, 6 texts)\n");

		/* settings_build on facts by hand: the board's (the BC-250's mode, its 2560 x 1080 at 60 Hz), and the empty
		 * ones (a dump: no display, no GPU, no pad) */
		struct sys_facts bf = { .conn = "DP-1", .mode_w = 2560, .mode_h = 1080, .mode_hz = 60.0, .audio_dev = "0,3",
		                        .beep = true, .pad = "Machenike G5 Pro", .hud = 2, .hud_opacity = 60,
		                        .hud_size = 60, .hud_position = HUD_BOTTOM_RIGHT,
		                        .gpu = "AMD BC-250",
		                        .cus = 24, .vram = 6442450944ull, .cpu = "AMD BC-250", .threads = 12,
		                        .ram = 10737418240ull, .os = "Bazzite 44", .kernel = "7.2.11",
		                        .disk_free = 412300000000ull, .disk_total = 999600000000ull, .power_can = true };
		/* the drives from a /proc/mounts text by hand: out of slot order, a slot 10, an ext4 at a slot and a second
		 * line at slot 0 refused (usb-mount mounts exfat, vfat or ntfs3 at /mnt/usb0..7) */
		static const char mounts[] =
			"/dev/sda2 / ext4 rw,relatime 0 0\n"
			"/dev/sdb1 /mnt/usb0 exfat ro,nosuid,nodev,iocharset=utf8 0 0\n"
			"/dev/sdc1 /mnt/usb2 ntfs3 ro,nosuid,nodev,iocharset=utf8 0 0\n"
			"/dev/sdd1 /mnt/usb1 vfat ro,nosuid,nodev,utf8 0 0\n"
			"/dev/sde1 /mnt/usb10 exfat ro 0 0\n"
			"/dev/sdf1 /mnt/usb3 ext4 ro 0 0\n"
			"/dev/sdg1 /mnt/usb0 vfat ro 0 0";
		set_drives_parse(mounts, &bf);
		const unsigned long long dfree[3] = { 862300000000ull, 60940000000ull, 228000000000ull };
		for (unsigned d = 0; d < bf.ndrives && d < 3; d++) {
			bf.drive[d].free = dfree[d];
			bf.drive[d].total = 1000000000000ull;
		}
		bf.gcr.mhz = 1500;              /* Advanced's GPU clock and limit (launcher/gclk_row.h; shell/gclk_row_test) */
		bf.gcr.limit = 85;
		static struct about_data bab;   /* System's About: the samples (shell/about_samples.h; shell/about_test) */
		about_data_samples(&bab);
		bf.about = &bab;
		static struct settings S1, S0;
		settings_build(&bf, &S1);
		const struct sys_facts ef = { 0 };
		settings_build(&ef, &S0);
		static const char *const want_cats[SET_CATS] = { "Display", "Sound", "Controllers", "Performance",
		                                                 "Notifications", "System", "Storage", "Advanced", "Debug Settings", "Power" };
		static const char *const want1[][2] = {
			{ "Output", "DP-1" }, { "Mode", "2560 \xc3\x97 1080 \xc2\xb7 60 Hz" }, { "Interface area", "16:9, centred" },
			{ "Output", "ALSA device 0,3" }, { "Format", "48 kHz \xc2\xb7 stereo \xc2\xb7 16-bit" }, { "Navigation sound", "On" },
			{ "Pad 1", "Machenike G5 Pro" }, { "Repeat", "400 ms, then every 120 ms" },
			{ "HUD over titles", "Frame rate and frame time" }, { "HUD opacity", "60 %" },
			{ "HUD size", "Small" }, { "HUD position", "Bottom right" },
			{ "Allow Pop-Up Notifications", "On" }, { "Show Preview", "On" }, { "Display Time", "4 s" },
			{ "Downloads and Copies", "Always" }, { "Storage", "Always" }, { "Reports", "Always" },
			{ "Settings", "Always" }, { "System", "Always" },
			{ "System Software", "ArielOS \xc2\xb7 0.4 (3a4b5c6d)" }, { "Contributors", "Wellinator" },
			{ "Source code", "github.com/Wellinator/project-ariel" },
			{ "Graphics", "AMD BC-250 \xc2\xb7 24 compute units" },
			{ "Processor", "AMD BC-250 \xc2\xb7 12 threads" }, { "Memory", "10.7 GB \xc2\xb7 6.4 GB for graphics" },
			{ "Base system", "Bazzite 44 \xc2\xb7 kernel 7.2.11" }, { "Open-source software", "5 projects" },
			{ "Console storage", "412 GB free" }, { "USB drive 1 \xc2\xb7 exFAT", "862 GB free" },
			{ "USB drive 2 \xc2\xb7 FAT", "60.9 GB free" }, { "USB drive 3 \xc2\xb7 NTFS", "Read only" },
			{ "WGP map", "Not known yet" },         /* no map read (launcher/wgp_screen.h; shell/wgp_screen_test) */
			{ "GPU clock", "1500 MHz" }, { "Temperature limit", "85 \xc2\xb0" "C" },
			{ "Game", "" },
			{ "Restart", "" }, { "Power off", "" },
		};
		static const char *const want0[] = { "None", "Not known", "16:9, centred", "The system's default",
		                                     "48 kHz \xc2\xb7 stereo \xc2\xb7 16-bit", "Off", "Not connected",
		                                     "400 ms, then every 120 ms", "Off", "100 %", "Medium", "Top left",
		                                     "On", "On", "4 s", "Always", "Always", "Always", "Always", "Always",
		                                     "Not known", "Not known", "Not known",
		                                     "Not opened", "Not known \xc2\xb7 0 threads", "0.0 GB",
		                                     "Linux \xc2\xb7 kernel not known", "Not known", "Not known", "", "", "",
		                                     "Not known yet", "Not known", "Not known", "", POWER_NOT_HERE, POWER_NOT_HERE };
		int build_bad = 0, k = 0, fit_bad = 0;
		CHECK(S1.ncat == SET_CATS && S0.ncat == SET_CATS, "Settings: %u categories", S1.ncat);
		for (unsigned c = 0; c < S1.ncat && c < SET_CATS; c++) {
			build_bad += strcmp(S1.cat[c].name, want_cats[c]) != 0 || S1.cat[c].n > SET_ROWS_MAX;
			for (unsigned r = 0; r < S1.cat[c].n; r++, k++) {
				const struct set_row *a = &S1.cat[c].row[r];
				if (k >= (int)(sizeof want1 / sizeof want1[0]) || strcmp(a->label, want1[k][0]) ||
				    strcmp(a->value, want1[k][1]) || strcmp(S0.cat[c].row[r].value, want0[k])) {
					build_bad++;
					printf("FAIL: Settings row %d: \"%s\" = \"%s\" (empty: \"%s\")\n", k, a->label, a->value,
					       S0.cat[c].row[r].value);
				}
				/* every note fits the panel (SET_NOTE_LINES lines of Label in its 470 px, above the source line) */
				char lines[SET_NOTE_LINES + 1][200];
				const unsigned n = notice_wrap(&f, UI_LABEL, a->note, sp.note_w, lines, SET_NOTE_LINES + 1);
				fit_bad += n > SET_NOTE_LINES || sp.note_top + (int)n * 36 > sp.src_top;
			}
		}
		CHECK(!build_bad && k == (int)(sizeof want1 / sizeof want1[0]) && !fit_bad,
		      "Settings' rows: %d differ, %d rows, %d notes do not fit", build_bad, k, fit_bad);
		char hz[16];
		set_hz(59.94, hz, sizeof hz);
		CHECK(!strcmp(hz, "59.94 Hz"), "set_hz(59.94): %s", hz);
		printf("settings: %d rows from facts by hand, and from none; every note fits the panel; 59.94 Hz\n", k);
		/* Storage's free space as home.html gb() writes it */
		static const struct { unsigned long long b; const char *t; } gbs[] = {
			{ 303400000000ull, "303 GB" }, { 99960000000ull, "100 GB" }, { 64000000000ull, "64 GB" },
			{ 60940000000ull, "60.9 GB" }, { 0, "0 GB" }, { 100000000000ull, "100 GB" }, { 99940000000ull, "99.9 GB" },
		};
		int gb_bad = 0;
		for (unsigned i = 0; i < sizeof gbs / sizeof gbs[0]; i++) {
			char t[32];
			set_gb_short(gbs[i].b, t, sizeof t);
			if (strcmp(t, gbs[i].t)) {
				gb_bad++;
				printf("FAIL: set_gb_short(%llu) = %s, home.html gb() %s\n", gbs[i].b, t, gbs[i].t);
			}
		}
		CHECK(!gb_bad && bf.ndrives == 3, "Storage: %d free-space texts differ, %u drives parsed", gb_bad, bf.ndrives);
		/* controls: the free space in the System row's old form (set_gb, one decimal always), and the drives in the
		 * text's order (not by slot): each makes Storage's rows differ from the ones above */
		int one_dec = 0, unsorted = 0;
		{
			char t[48];
			set_gb(bf.disk_free, t, sizeof t);
			strcat(t, " free");
			const struct set_cat *st6 = &S1.cat[S1.store_cat];
			one_dec = st6->n && strcmp(t, st6->row[0].value) != 0;
			struct sys_facts uf = bf;
			const struct set_drive t0 = uf.drive[1];
			uf.drive[1] = uf.drive[2];      /* the text's order: usb0, usb2, usb1 */
			uf.drive[2] = t0;
			static struct settings SU;
			settings_build(&uf, &SU);
			for (unsigned r = 0; r < SU.cat[SU.store_cat].n; r++)
				unsorted += strcmp(SU.cat[SU.store_cat].row[r].label, S1.cat[S1.store_cat].row[r].label) != 0;
		}
		printf("storage: the console and %u drives from a mounts text (3 lines refused), the free space as gb()\n",
		       bf.ndrives);
		printf("control storage-one-decimal %s (the old \"412.3 GB\")\n", one_dec ? "seen" : "NOT SEEN");
		seen += one_dec;
		printf("control storage-unsorted %s (the drives in the text's order: %d rows differ)\n",
		       unsorted ? "seen" : "NOT SEEN", unsorted);
		seen += unsorted > 0;

		/* the navigation in Settings, by hand from home.html setMove / setConfirm / setBack (read-only: ok on a row
		 * does nothing). Control row-kept: the rail's up / down keeping the row (the prototype resets it to 0) */
		struct sstep { int dx, dy, sh; bool back, ok; enum ui_nav_res r; enum ui_zone zone; unsigned scat, srow; bool srows; };
		static const struct sstep sq[] = {
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 0, 0, 0 },    /* down from the tab: the rail, Display */
			{ 0, -1, 0, 0, 0, NAV_MOVED, ZONE_BAR, 0, 0, 0 },       /* up from the first category: the bar */
			{ 0, 0, 0, 0, 1, NAV_MOVED, ZONE_CONTENT, 0, 0, 0 },
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 1, 0, 0 },    /* Sound */
			{ 1, 0, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 1, 0, 1 },    /* right: its rows */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 1, 1, 1 },
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 1, 2, 1 },
			{ 0, 1, 0, 0, 0, NAV_NONE, ZONE_CONTENT, 1, 2, 1 },     /* the last row */
			{ 0, 0, 0, 0, 1, NAV_NONE, ZONE_CONTENT, 1, 2, 1 },     /* ok on a fact: nothing */
			{ 1, 0, 0, 0, 0, NAV_NONE, ZONE_CONTENT, 1, 2, 1 },
			{ -1, 0, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 1, 2, 0 },   /* left: the rail (the row kept, as the prototype) */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 2, 0, 0 },    /* Controllers, its first row */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 3, 0, 0 },    /* Performance */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 4, 0, 0 },    /* Notifications */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 5, 0, 0 },    /* System */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 6, 0, 0 },    /* Storage */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 7, 0, 0 },    /* Advanced */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 8, 0, 0 },    /* Debug Settings */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 9, 0, 0 },    /* Power */
			{ 0, 1, 0, 0, 0, NAV_NONE, ZONE_CONTENT, 9, 0, 0 },     /* the last category */
			{ -1, 0, 0, 0, 0, NAV_NONE, ZONE_CONTENT, 9, 0, 0 },
			{ 0, 0, 0, 0, 1, NAV_NONE, ZONE_CONTENT, 9, 0, 0 },     /* its rows are off here (pwr_can unset): no focus */
			{ 1, 0, 0, 0, 0, NAV_NONE, ZONE_CONTENT, 9, 0, 0 },
			{ 0, -1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 8, 0, 0 },   /* Debug Settings */
			{ 0, -1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 7, 0, 0 },   /* Advanced */
			{ 0, -1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 6, 0, 0 },   /* Storage again */
			{ 0, 0, 0, 0, 1, NAV_MOVED, ZONE_CONTENT, 6, 0, 1 },    /* ok on the rail: the rows */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 6, 1, 1 },
			{ 0, 0, 0, 1, 0, NAV_MOVED, ZONE_CONTENT, 6, 1, 0 },    /* back: the rail */
			{ 1, 0, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 6, 0, 1 },    /* right: the first row again */
			{ 0, -1, 0, 0, 0, NAV_MOVED, ZONE_BAR, 6, 0, 0 },       /* up from the first row: the bar */
			{ 0, 1, 0, 0, 0, NAV_MOVED, ZONE_CONTENT, 6, 0, 0 },    /* down: the rail, the category kept */
			{ 0, 0, 0, 1, 0, NAV_MOVED, ZONE_BAR, 6, 0, 0 },        /* back on the rail: the bar */
		};
		struct state ss = { .marked = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR, .set = &S1 };
		int snav_bad = 0, kept = 0;
		for (unsigned i = 0; i < sizeof sq / sizeof sq[0]; i++) {
			const struct sstep *e = &sq[i];
			const struct state before = ss;
			const enum ui_nav_res r = ui_nav(&ss, 3, e->dx, e->dy, e->sh, e->back, e->ok);
			if (r != e->r || ss.sec != SEC_SETTINGS || ss.zone != e->zone || ss.scat != e->scat || ss.srow != e->srow ||
			    ss.srows != e->srows) {
				snav_bad++;
				printf("FAIL: Settings step %u: got %d zone %d cat %u row %u rows %d\n", i, r, ss.zone, ss.scat, ss.srow,
				       ss.srows);
			}
			kept += before.zone == ZONE_CONTENT && !before.srows && ss.scat != before.scat && before.srow != ss.srow;
		}
		struct state se = { .marked = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR };      /* no rows: nothing to enter */
		CHECK(!snav_bad && ui_nav(&se, 3, 0, 1, 0, 0, 0) == NAV_NONE && se.zone == ZONE_BAR,
		      "Settings' navigation: %d of %u steps differ", snav_bad, (unsigned)(sizeof sq / sizeof sq[0]));
		printf("settings: %u steps as the prototype's rules\n", (unsigned)(sizeof sq / sizeof sq[0]));
		const int s38 = kept > 0;
		printf("control row-kept       %s (%d category moves differ from a rail that keeps the row)\n",
		       s38 ? "seen" : "NOT SEEN", kept);
		seen += s38;

		/* the scene, 2560 x 1080, System: the rail focused (the categories' names, System's first row's preview, the
		 * hints Back and Select), then its fourth row, Graphics, focused (the ring round it, its label and right-aligned value in
		 * the ground's colour, its preview, the hint Back alone). Control ring-on-rail: the rail's scene has no ring
		 * where the row's has it */
		{
			const unsigned W = 2560, H = 1080;
			const struct lib_geom g = lib_geom_for(H);
			const struct ui_theme *th = &ui_themes[UI_AURORA];
			static struct ui_quad q[4][8192];
			const int ox = (int)(W - 1920) / 2;
			struct state s = { .marked = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .set = &S1, .scat = S1.sys_cat,
			                   .pad = true };
			snprintf(s.clock, sizeof s.clock, "21:40");
			int rings[2] = { 0, 0 };
			for (unsigned run = 0; run < 2; run++) {
				struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
				                    { q[3], 0, 8192, false, 0, 0 } };
				s.srows = run == 1;
				s.srow = run ? 3 : 0;
				scene(&L, &f, &g, W, H, NULL, 0, &s, th);
				CHECK(!L.under.overflow && !L.img.overflow && !L.over.overflow, "Settings' lists overflow");
				const unsigned ring_px = ps_w_px(PS_SROW_RING, H) / 2;
				const int o = SET_RING_OFF + PS_SROW_RING_W;
				for (unsigned j = 0; j < L.img.n; j++)
					rings[run] += L.img.q[j].x == ox + SET_ROWS_X - o && L.img.q[j].w == (int)ring_px &&
					              (L.img.q[j].y == set_row_y(3) - o ||
					               L.img.q[j].y == set_row_y(3) + sp.row_h + o - (int)ring_px);
				int names = 0;
				for (unsigned c = 0; c < S1.ncat; c++)
					names += has_text(&L.over, &f, UI_BODY, ox + SET_RAIL_X + SET_CAT_PAD_X,
					                  ui_baseline(&f, UI_BODY, set_cat_y(c) + SET_CAT_PAD_Y), S1.cat[c].name);
				const struct set_row *pr = &S1.cat[S1.sys_cat].row[s.srow];
				const char *v = pr->value;
				const bool row = has_text(&L.over, &f, UI_BODY, ox + SET_ROWS_X + SET_ROW_PAD_X,
				                          ui_baseline(&f, UI_BODY, set_row_y(s.srow) + SET_ROW_PAD_Y), pr->label) &&
				                 has_text(&L.over, &f, UI_BODY, ox + SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X -
				                          ui_text_width(&f, UI_BODY, v), ui_baseline(&f, UI_BODY, set_row_y(s.srow) + SET_ROW_PAD_Y), v);
				const bool prev = has_text(&L.over, &f, UI_TITLE, ox + sp.text_x, ui_baseline(&f, UI_TITLE, sp.title_top),
				                           pr->label) &&
				                  has_text(&L.over, &f, UI_LABEL, ox + sp.src_x, ui_baseline(&f, UI_LABEL, sp.src_top),
				                           set_src_text[pr->src]);
				struct hint_pos hp[2];
				const struct hint *hs = run ? set_hints_rows : set_hints_rail;
				hint_row(&f, hs, run ? 1 : 2, hp);
				const bool hints = has_text(&L.over, &f, UI_LABEL, ox + hp[0].verb_x, hint_base(&f), "Back") &&
				                   (run || has_text(&L.over, &f, UI_LABEL, ox + hp[1].verb_x, hint_base(&f), "Select"));
				CHECK(names == (int)S1.ncat && row && prev && hints && (run ? rings[1] == 2 : 1),
				      "Settings' scene (%s): %d of %u names, row %d, preview %d, hints %d, ring quads %d",
				      run ? "a row" : "the rail", names, S1.ncat, row, prev, hints, rings[run]);
				static const struct want_hint wants[2] = { { "Back", PROMPT_CIRCLE }, { "Select", PROMPT_CROSS } };
				CHECK(hints_ok(&L, &f, &g, ox, wants, run ? 1 : 2), "Settings' scene (%s): the circle beside Back%s",
				      run ? "a row" : "the rail", run ? "" : ", the cross beside Select");
			}
			printf("settings: the scene at 2560 x 1080 with the rail focused and with a row focused\n");
			const int s39 = rings[1] == 2 && rings[0] == 0;
			printf("control ring-on-rail   %s (the row's scene draws %d ring corners where the rail's draws %d)\n",
			       s39 ? "seen" : "NOT SEEN", rings[1], rings[0]);
			seen += s39;
		}
	}

	/* ---- 19. the blurred backdrop (launcher/backdrop.h backdrop_frame, back_blur_ref; the blur step) ---- */
	{
		/* the look against home.html's Aurora tokens, and measure/backdrop.html's rules against home.html's */
		size_t hl = 0, bl = 0;
		char *home = read_text("shell/design/home.html", &hl), *bh = read_text("shell/design/measure/backdrop.html", &bl);
		CHECK(home && bh, "shell/design/home.html, measure/backdrop.html");
		if (!home || !bh)
			return 1;
		const struct back_look *lk = &back_look_aurora;
		char want[6][200];
		/* CSS writes .5 for 0.5: %g without the leading zero */
		char nb[4][16];
		const double nv[4] = { lk->bright, lk->sat, lk->opacity, lk->water_a };
		for (unsigned i = 0; i < 4; i++) {
			snprintf(nb[i], sizeof nb[i], i == 3 ? "%.2f" : "%g", nv[i]);     /* .depth writes .10 */
			if (nb[i][0] == '0' && nb[i][1] == '.')
				memmove(nb[i], nb[i] + 1, strlen(nb[i]));
		}
		snprintf(want[0], sizeof want[0], "--bg-filter: blur(%gpx) brightness(%s) saturate(%s) hue-rotate(%gdeg);",
		         lk->blur, nb[0], nb[1], lk->hue_deg);
		snprintf(want[1], sizeof want[1], "--water: %u, %u, %u; --dust: 205, 245, 238; --art-opacity: %s; --deep: #%06X;",
		         lk->water >> 16 & 255, lk->water >> 8 & 255, lk->water & 255, nb[2], lk->deep);
		snprintf(want[2], sizeof want[2], "--ground: #%06X;", lk->ground);
		snprintf(want[3], sizeof want[3], "background: linear-gradient(180deg, rgba(var(--water), %s) 0%%, transparent 38%%, "
		         "color-mix(in srgb, var(--deep) %.0f%%, transparent) 100%%); }", nb[3], lk->deep_a * 100);
		snprintf(want[4], sizeof want[4], "    linear-gradient(180deg, color-mix(in srgb, var(--ground) 45%%, transparent) 0%%, "
		         "color-mix(in srgb, var(--ground) 25%%, transparent) 30%%,");
		snprintf(want[5], sizeof want[5], "                    color-mix(in srgb, var(--ground) 72%%, transparent) 72%%, "
		         "var(--ground) 100%%);");
		const char *aur = strstr(home, "[data-palette=\"aurora\"] {");
		const char *aend = aur ? strchr(aur, '}') : NULL;
		int look_bad = 0;
		for (unsigned i = 0; i < 6; i++) {
			const char *at = strstr(i < 3 ? aur ? aur : home : home, want[i]);
			const bool in_home = at && (i >= 3 || at < aend), in_ref = strstr(bh, want[i]) != NULL;
			if (!in_home || !in_ref) {
				look_bad++;
				printf("blur: not in %s: %s\n", !in_home ? "home.html" : "measure/backdrop.html", want[i]);
			}
		}
		CHECK(!look_bad, "back_look_aurora or measure/backdrop.html: %d rules differ from home.html", look_bad);
		printf("blur: back_look_aurora = home.html's Aurora (blur %gpx, brightness %g, saturate %g, hue-rotate %gdeg, "
		       "opacity %g, .depth, .scrim); measure/backdrop.html copies them\n", lk->blur, lk->bright, lk->sat,
		       lk->hue_deg, lk->opacity);
		free(home);
		free(bh);

		/* against Edge: the stack, and the blur alone */
		const char *files[3] = { "shell/design/measure/backdrop-src.png", "shell/design/measure/backdrop-1920.png",
		                         "shell/design/measure/blur-1920.png" };
		struct png_image im[3];
		for (unsigned i = 0; i < 3; i++) {
			size_t len = 0;
			char *buf = read_text(files[i], &len), err[160] = "";
			if (!buf || png_decode(buf, len, &im[i], err, sizeof err)) {
				fprintf(stderr, "[error] %s: %s\n", files[i], err);
				return 1;
			}
			free(buf);
		}
		const unsigned W = 1920, H = 1080;
		CHECK(im[1].w == W && im[1].h == H && im[2].w == W && im[2].h == H, "the references are 1920 x 1080");
		uint8_t *o = malloc((size_t)W * H * 4);
		CHECK(o != NULL, "memory");
		const struct back_look blur_only = { .blur = lk->blur, .bright = 1, .sat = 1, .hue_deg = 0, .opacity = 1,
		                                     .ground = lk->ground, .no_scrim = true };
		struct back_look radius_off = blur_only, no_hue = *lk;
		radius_off.blur = 7;
		no_hue.hue_deg = 0;
		struct { const char *what; const struct back_look *lk; unsigned ref; double mean; int max; } run[4] = {
			{ "the stack", lk, 1, 0, 0 }, { "the blur alone", &blur_only, 2, 0, 0 },
			{ "control radius-off", &radius_off, 2, 0, 0 }, { "control hue-missing", &no_hue, 1, 0, 0 },
		};
		/* the frame: its centre is backdrop_cover's picture; read a pixel off (the control), it is not */
		{
			struct back_geom bg;
			CHECK(!back_geom_of(&bg, W, H, lk), "the geometry");
			uint8_t *fr = malloc((size_t)bg.fw * bg.fh * 4), *cv = malloc((size_t)W * H * 4);
			CHECK(fr && cv && !backdrop_frame(im[0].rgba, im[0].w, im[0].h, fr, W, H), "the frame");
			backdrop_cover(im[0].rgba, im[0].w, im[0].h, cv, W, H);
			long diff[2] = { 0, 0 };
			for (unsigned k = 0; k < 2; k++)
				for (unsigned y = 0; y < H; y++)
					diff[k] += memcmp(fr + ((size_t)(y + bg.my) * bg.fw + bg.mx + k) * 4, cv + (size_t)y * W * 4,
					                  (size_t)W * 4) != 0;
			CHECK(!diff[0], "the frame's centre: %ld rows differ from backdrop_cover's", diff[0]);
			double ks = 0;
			bool sym = true;
			for (unsigned t = 0; t <= 2 * bg.r; t++) {
				ks += bg.k[t];
				sym &= bg.k[t] == bg.k[2 * bg.r - t];
			}
			CHECK(bg.fw == 2226 && bg.fh == 1252 && bg.step == 2 && bg.lw == 1113 && bg.lh == 626 && bg.r == 11 && sym &&
			      fabs(ks - 1) < 1e-6, "the geometry at 1920 x 1080: frame %ux%u, step %u, copy %ux%u, reach %u, "
			      "kernel sum %.9f%s", bg.fw, bg.fh, bg.step, bg.lw, bg.lh, bg.r, ks, sym ? "" : ", not symmetric");
			printf("blur: the frame %ux%u (margin %u, %u); its centre is backdrop_cover's picture; the copy %ux%u (a "
			       "reduction of %u), the kernel %u taps, sum %.9f\n", bg.fw, bg.fh, bg.mx, bg.my, bg.lw, bg.lh, bg.step,
			       2 * bg.r + 1, ks);
			const int s40 = diff[1] > 0;
			printf("control margin-shifted %s (the centre read a pixel off: %ld of %u rows differ)\n",
			       s40 ? "seen" : "NOT SEEN", diff[1], H);
			seen += s40;
			/* the scratch copy: where it is, its size; the bytes at three screens. By hand: at the look (1920 x 1080, a
			 * reduction of 2, reach 11) u from 76.25 to 1035.75, so columns 76 to 1036 (961), v from 42.75 to 582.25,
			 * so rows 42 - 11 = 31 to 583 + 11 = 594 (564). The largest: just under 8 px of the screen, a reduction of
			 * 1, d = 15, reach 21: at 1920 x 1080 columns 153 to 2073 (1921), rows 86 - 21 = 65 to 1166 + 21 = 1187
			 * (1123); at 2560 x 1080 2561 x 1123; at 3840 x 2160 (margins 307, 172) 3841 x (2332 + 21 - 151 + 1 =
			 * 2203); the looks above (a reduction of 2 or more) take less */
			const uint64_t sb[3] = { back_scratch_bytes(1920, 1080, lk), back_scratch_bytes(2560, 1080, lk),
			                         back_scratch_bytes(3840, 2160, lk) };
			const uint64_t sw[3] = { 1921ull * 1123 * 8, 2561ull * 1123 * 8, 3841ull * 2203 * 8 };
			CHECK(bg.cx == 76 && bg.cw == 961 && bg.cy == 31 && bg.ch == 564 && sb[0] == sw[0] && sb[1] == sw[1] &&
			      sb[2] == sw[2], "the scratch copy at 1920 x 1080: %ux%u from (%u, %u); the bytes %llu / %llu / %llu, "
			      "by hand %llu / %llu / %llu", bg.cw, bg.ch, bg.cx, bg.cy, (unsigned long long)sb[0],
			      (unsigned long long)sb[1], (unsigned long long)sb[2], (unsigned long long)sw[0],
			      (unsigned long long)sw[1], (unsigned long long)sw[2]);
			printf("blur: the scratch copy %ux%u from (%u, %u) of the reduced copy, 16 bits a channel; any deviation down "
			       "to 0 needs %.1f / %.1f / %.1f MB at 1920 / 2560 x 1080, 3840 x 2160\n", bg.cw, bg.ch, bg.cx, bg.cy,
			       sb[0] / 1e6, sb[1] / 1e6, sb[2] / 1e6);
			/* the picture with the 16 bits against the floats kept (the first form), and the control */
			uint8_t *pq = malloc((size_t)W * H * 4), *pf = malloc((size_t)W * H * 4), *pc = malloc((size_t)W * H * 4);
			struct back_blur_par bp;
			back_blur_par_of(&bp, &bg, lk);
			struct back_geom gs = bg;
			gs.cy += bg.r;
			gs.ch -= 2 * bg.r;
			uint16_t *scs = calloc((size_t)bg.cw * bg.ch * 4, sizeof(uint16_t));
			CHECK(pq && pf && pc && scs && !back_blur_ref_q(fr, &bg, lk, pq, true) &&
			      !back_blur_ref_q(fr, &bg, lk, pf, false), "the blur, 16 bits and floats");
			/* crop-short: the copy made for the shorter rows, read as the full one (its first r rows zero) */
			back_blur_across(fr, bg.fw, &gs, &bp, scs + (size_t)bg.r * bg.cw * 4, true);
			back_blur_comp(scs, &bg, &bp, pc, W, true);
			long off1 = 0, beyond = 0, cbeyond = 0;
			int mq = 0;
			for (size_t i = 0; i < (size_t)W * H * 4; i++) {
				const int dq = abs((int)pq[i] - (int)pf[i]), dc = abs((int)pc[i] - (int)pf[i]);
				mq = dq > mq ? dq : mq;
				off1 += dq == 1;
				beyond += dq > 1;
				cbeyond += dc > 1;
			}
			CHECK(!beyond, "the 16-bit scratch copy against the floats: %ld bytes beyond 1 (largest %d)", beyond, mq);
			printf("blur: the 16-bit scratch copy against the floats kept (the first form): largest %d, %ld of %u bytes "
			       "off by 1\n", mq, off1, W * H * 4);
			const int s77 = cbeyond > 0;
			printf("control crop-short     %s (the copy's first and last %u rows unmade: %ld bytes beyond 1)\n",
			       s77 ? "seen" : "NOT SEEN", bg.r, cbeyond);
			seen += s77;
			free(pq);
			free(pf);
			free(pc);
			free(scs);
			free(fr);
			free(cv);
		}
		for (unsigned r = 0; r < 4; r++) {
			const double t0 = backdrop_ms();
			CHECK(!backdrop_soft(im[0].rgba, im[0].w, im[0].h, o, W, H, run[r].lk), "backdrop_soft");
			const double ms = backdrop_ms() - t0;
			double sum = 0;
			int mx = 0;
			const uint8_t *e = im[run[r].ref].rgba;
			for (size_t i = 0; i < (size_t)W * H; i++)
				for (unsigned c = 0; c < 3; c++) {
					const int d = abs((int)o[i * 4 + c] - (int)e[i * 4 + c]);
					sum += d;
					if (d > mx)
						mx = d;
				}
			run[r].mean = sum / ((double)W * H * 3);
			run[r].max = mx;
			printf("blur: %s against Edge: within %d, mean %.2f a channel (%.0f ms)\n", run[r].what, mx, run[r].mean, ms);
		}
		CHECK(run[0].max <= 8 && run[0].mean <= 0.65, "the stack against Edge: within %d, mean %.2f (tolerance 8, 0.65)",
		      run[0].max, run[0].mean);
		CHECK(run[1].max <= 12 && run[1].mean <= 0.4, "the blur against Edge: within %d, mean %.2f (tolerance 12, 0.4)",
		      run[1].max, run[1].mean);
		free(o);
		for (unsigned i = 0; i < 3; i++)
			png_free(&im[i]);
		const int s41 = run[2].max > 12 || run[2].mean > 0.4, s42 = run[3].max > 8 || run[3].mean > 0.65;
		printf("control radius-off     %s (blur 7 for 8: within %d, mean %.2f of Edge's blur)\n", s41 ? "seen" : "NOT SEEN",
		       run[2].max, run[2].mean);
		printf("control hue-missing    %s (no hue-rotate: within %d, mean %.2f of Edge's stack)\n", s42 ? "seen" : "NOT SEEN",
		       run[3].max, run[3].mean);
		seen += s41 + s42;
	}

	/* ---- 20. the launch screen (launcher/home.h launch_bar, launch_scene, scene's fade; launcher/launch.h; the loading
	 * step) ---- 2560 x 1080, titles with and without an icon. The bar: on the facts' line under the logo box, its width,
	 * the segment's sweep at points by hand. The launch screen alone (launch_a 2048) of a title whose backdrop is in slot 1:
	 * one backdrop quad, slot 1's sharp frame as the page draws it, the page's scrim, the icon and the name where the page
	 * has them, the track in the line token, nothing else (no wordmark, tab, hint or row). Without its backdrop: the ground
	 * over the whole window first, no backdrop quad. Half faded (1024) over Home: every quad of the section, in order, its
	 * alpha halved; then the launch screen's, theirs halved; the backdrop's blurred quad kept, the sharp one over it.
	 * Controls: the title's backdrop taken from another slot (wrong-slot: the sharp quad must be missed); the section left
	 * at full alpha (fade-skipped: must differ from halved). */
	{
		const unsigned W = 2560, H = 1080;
		const struct lib_geom g = lib_geom_for(H);
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		static struct ui_quad q[4][8192], q2[4][8192];
		struct title t[3];
		memset(t, 0, sizeof t);
		snprintf(t[0].name, sizeof t[0].name, "Cube");
		snprintf(t[1].name, sizeof t[1].name, "Marvel's Spider-Man 2");
		snprintf(t[2].name, sizeof t[2].name, "Triangle");
		t[0].tile = -1;
		t[1].tile = (int)LIB_TILE_COVER + 1;
		t[2].tile = -1;
		const int ox = (int)(W - 1920) / 2;
		float ground[4], line[4], ink[4];
		ui_tok_rgba(th->ground, ground);
		ui_tok_rgba(th->line, line);
		ui_tok_rgba(th->ink, ink);

		const struct launch_box b = launch_bar(&f, H, ox);
		CHECK(LAUNCH_BAR_W == PAGE_LOGO_W && b.x == ox + PAGE_LOGO_X && b.w == PAGE_LOGO_W && b.h == LAUNCH_BAR_H &&
		              b.y == PAGE_FACTS_Y + ((int)ui_styles[UI_LABEL].line - LAUNCH_BAR_H) / 2,
		      "the bar: %d %d %d %d", b.x, b.y, b.w, b.h);
		/* the sweep by hand: 600 + 150 px in 1400 ms; at 0 ms all left of the track, at 700 ms its left at 375 - 150 =
		 * 225, at 1300 ms 696 - 150 = 546 (cut at 600), at 1400 ms the start again */
		int a0, a1, m0, m1, e0, e1, w0, w1;
		launch_seg(600, 150, 0, &a0, &a1);
		launch_seg(600, 150, 700, &m0, &m1);
		launch_seg(600, 150, 1300, &e0, &e1);
		launch_seg(600, 150, 1400, &w0, &w1);
		CHECK(a1 <= a0 && m0 == 225 && m1 == 375 && e0 == 546 && e1 == 600 && w1 <= w0,
		      "the segment's sweep: 0 ms [%d, %d), 700 ms [%d, %d), 1300 ms [%d, %d), 1400 ms [%d, %d)", a0, a1, m0, m1,
		      e0, e1, w0, w1);

		int bad = 0, wrong_slot = 0;
		for (unsigned run = 0; run < 3; run++) {        /* 0: the backdrop in slot 1; 1: none; 2: control, another's */
			struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
			                    { q[3], 0, 8192, false, 0, 0 } };
			struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .sel = 1, .pad = true,
			                    .back_n = run == 1 ? 0 : 1, .back_slot = { 1 },
			                    .back_a = { 2048 }, .back_title = { run == 2 ? 0 : 1 }, .launch_a = 2048, .launch = 1,
			                    .open = -1 };
			snprintf(st.clock, sizeof st.clock, "21:40");
			scene(&L, &f, &g, W, H, t, 3, &st, th);
			const bool sharp = L.back.n == 1 && L.back.q[0].u == back_margin(W) && L.back.q[0].v == back_sharp_y(1, H) &&
			                   L.back.q[0].w == (int)W &&
			                   L.back.q[0].rgba[3] == BACK_OPACITY / 2048.0f && L.back.q[0].rgba[0] == BACK_BRIGHT / 2048.0f;
			if (run == 2) {
				wrong_slot = !sharp;
				continue;
			}
			if (!run) {
				CHECK(sharp, "launch: slot 1's sharp frame (%u backdrop quads)", L.back.n);
				CHECK(L.under.n > 0 && L.under.q[0].x == 0 && L.under.q[0].w == (int)W &&
				              (unsigned)(L.under.q[0].rgba[3] * 2048.0f + 0.5f) == page_scrim_y(0, H),
				      "launch: the page's scrim first");
			} else {
				CHECK(L.back.n == 0 && L.under.n > 0 && L.under.q[0].w == (int)W && L.under.q[0].h == (int)H &&
				              !memcmp(L.under.q[0].rgba, ground, sizeof ground),
				      "launch without a backdrop: the ground over the window first (%u backdrop quads)", L.back.n);
			}
			const struct page_pos pp = page_pos(&f, true, false);
			const int top = PAGE_LOGO_Y + PAGE_LOGO_H - 2 * 56;
			CHECK(has_text(&L.over, &f, UI_HEADLINE, ox + pp.name_x, ui_baseline(&f, UI_HEADLINE, top), "Marvel's") &&
			              has_text(&L.over, &f, UI_HEADLINE, ox + pp.name_x, ui_baseline(&f, UI_HEADLINE, top + 56),
			                       "Spider-Man 2"),
			      "launch %u: the name beside the icon, as on the page", run);
			unsigned tx, ty;
			lib_card_xy(&g, 1, LIB_CARD_PAGE, &tx, &ty);
			CHECK(L.img.n == 1 && L.img.q[0].x == ox + PAGE_LOGO_X && L.img.q[0].y == PAGE_LOGO_Y &&
			              L.img.q[0].u == tx && L.img.q[0].v == ty,
			      "launch %u: the icon alone in the image layer (%u quads: no wordmark, no row)", run, L.img.n);
			const struct ui_quad *k = &L.under.q[L.under.n - 1];
			CHECK(k->x == b.x && k->y == b.y && k->w == b.w && k->h == b.h && !memcmp(k->rgba, line, sizeof line),
			      "launch %u: the track last in the solid layer, in the line token", run);
			const struct bar_pos bp = bar_pos(&f, "21:40");
			struct hint_pos hp[HOME_NHINTS];
			hint_row(&f, home_hints, HOME_NHINTS, hp);
			bad += has_text(&L.over, &f, UI_BODY, ox + bp.text_x[0], bp.tab_base, "Home");
			bad += has_text(&L.over, &f, UI_LABEL, ox + hp[0].verb_x, hint_base(&f), HOME_HINTS);
			for (unsigned i = 0; i < L.over.n; i++)     /* the name's glyphs only: ink, at the name's lines */
				bad += memcmp(L.over.q[i].rgba, ink, sizeof ink) != 0;
		}
		CHECK(!bad, "launch: %d tabs, hints or quads of another colour on the launch screen", bad);
		/* the launch screen that waits (launch_ms = 1 + ms): at 700 ms the segment over the track, 225 to 375 px in, in the
		 * focus colour; at 0 ms it is out of the track: the track is last */
		for (unsigned run = 0; run < 2; run++) {
			struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
			                    { q[3], 0, 8192, false, 0, 0 } };
			struct state st = { .marked = -1, .sec = SEC_HOME, .sel = 1, .launch_a = 2048, .launch = 1, .launch_ms = run ? 1 : 701,
			                    .open = -1 };
			float focus[4];
			ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
			scene(&L, &f, &g, W, H, t, 3, &st, th);
			const struct ui_quad *k = &L.under.q[L.under.n - 1];
			if (run)
				CHECK(k->x == b.x && k->w == b.w && !memcmp(k->rgba, line, sizeof line), "launch waits, 0 ms: the track last");
			else
				CHECK(k->x == b.x + 225 && k->w == 150 && k->y == b.y && k->h == b.h && !memcmp(k->rgba, focus, sizeof focus),
				      "launch waits, 700 ms: the segment at %d, %d px", k->x - b.x, k->w);
		}
		/* the same at 700 ms on 1920 x 1200 (section 37: the grid 1080 lines, its top 60 px down): the segment goes down with
		 * its track */
		{
			struct layers L = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
			                    { q[3], 0, 8192, false, 0, 0 } };
			struct state st = { .marked = -1, .sec = SEC_HOME, .sel = 1, .launch_a = 2048, .launch = 1, .launch_ms = 701,
			                    .open = -1 };
			const struct launch_box d = launch_bar(&f, 1080, 0);
			scene(&L, &f, &g, 1920, 1200, t, 3, &st, th);
			const struct ui_quad *k = &L.under.q[L.under.n - 1];
			CHECK(L.under.n > 1 && k[-1].x == d.x && k[-1].y == d.y + 60 && k->x == d.x + 225 && k->w == 150 && k->y == d.y + 60 &&
			              k->h == d.h,
			      "launch waits, 1920 x 1200: the segment at line %d, its track at %d, not %d", k->y, k[-1].y, d.y + 60);
		}

		/* half faded over Home: the section's quads, then the launch screen's, each alpha halved */
		struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .sel = 1, .pad = true,
		                    .back_n = 1, .back_slot = { 1 }, .back_a = { 2048 },
		                    .back_title = { 1 }, .launch = 1, .open = -1 };
		snprintf(st.clock, sizeof st.clock, "21:40");
		struct layers A = { { q[0], 0, 8192, false, 0, 0 }, { q[1], 0, 8192, false, 0, 0 }, { q[2], 0, 8192, false, 0, 0 },
		                    { q[3], 0, 8192, false, 0, 0 } };
		struct layers B = { { q2[0], 0, 8192, false, 0, 0 }, { q2[1], 0, 8192, false, 0, 0 }, { q2[2], 0, 8192, false, 0, 0 },
		                    { q2[3], 0, 8192, false, 0, 0 } };
		scene(&A, &f, &g, W, H, t, 3, &st, th);         /* the section alone */
		st.launch_a = 1024;
		scene(&B, &f, &g, W, H, t, 3, &st, th);
		int fbad = 0, skipped = 0;
		const struct ui_list *la[3] = { &A.under, &A.img, &A.over }, *lb[3] = { &B.under, &B.img, &B.over };
		for (unsigned k = 0; k < 3; k++) {
			fbad += lb[k]->n <= la[k]->n;
			for (unsigned i = 0; i < la[k]->n && i < lb[k]->n; i++) {
				const unsigned a = (unsigned)(la[k]->q[i].rgba[3] * 2048.0f + 0.5f);
				const unsigned want = (a * 1024u + 1024u) / 2048u;
				fbad += (unsigned)(lb[k]->q[i].rgba[3] * 2048.0f + 0.5f) != want ||
				        memcmp(lb[k]->q[i].rgba, la[k]->q[i].rgba, 3 * sizeof(float)) != 0 ||
				        lb[k]->q[i].x != la[k]->q[i].x || lb[k]->q[i].y != la[k]->q[i].y;
				skipped += a != want;   /* the control: the section's alpha left as it was */
			}
		}
		const struct ui_quad *tk = &B.under.q[B.under.n - 1];
		fbad += !(tk->x == b.x && tk->w == b.w && (unsigned)(tk->rgba[3] * 2048.0f + 0.5f) ==
		          ((unsigned)(line[3] * 2048.0f + 0.5f) * 1024u + 1024u) / 2048u);
		fbad += !(B.back.n == 2 && B.back.q[0].v == back_soft_y(1, H) && B.back.q[0].rgba[3] == 1.0f &&
		          B.back.q[1].v == back_sharp_y(1, H) &&
		          (unsigned)(B.back.q[1].rgba[3] * 2048.0f + 0.5f) == (BACK_OPACITY * 1024u + 1024u) / 2048u);
		CHECK(!fbad, "half faded: %d quads off (the section's alpha halved, the launch screen's halved over it)", fbad);
		/* from the title's own page, half faded, in the launcher's lists (4096 quads): no overflow, the page's scrim kept
		 * as it is and not drawn twice */
		{
			static struct ui_quad r[4][4096];
			struct layers P = { { r[0], 0, 4096, false, 0, 0 }, { r[1], 0, 4096, false, 0, 0 }, { r[2], 0, 4096, false, 0, 0 },
			                    { r[3], 0, 4096, false, 0, 0 } };
			struct state ps = st;
			ps.sec = SEC_LIBRARY;
			ps.lsel = 1;
			ps.page = true;
			ps.page_f = ps.page_o = 1.0f;
			ps.launch_a = 1024;
			scene(&P, &f, &g, W, H, t, 3, &ps, th);
			const unsigned ns = page_scrim_n(W, H);
			int scrim_bad = 0;
			unsigned i = 0;
			for (unsigned y = 0; y < H && i < ns;) {        /* the lines' runs at the gradient, full alpha */
				const struct ui_quad *k = &P.under.q[i];
				if (k->w != (int)W) break;
				scrim_bad += (unsigned)(k->rgba[3] * 2048.0f + 0.5f) != page_scrim_y((unsigned)k->y, H);
				y = (unsigned)(k->y + k->h);
				i++;
			}
			unsigned twice = 0;
			for (unsigned k = ns; k < P.under.n; k++)
				twice += P.under.q[k].w == (int)W && P.under.q[k].h < (int)H;  /* another scrim line */
			CHECK(!P.under.overflow && !P.img.overflow && !P.over.overflow && !scrim_bad && !twice && P.under.n < 4096,
			      "from its page, half faded: overflow %d, %d scrim lines off, %u drawn twice (%u solid quads of 4096)",
			      P.under.overflow, scrim_bad, twice, P.under.n);
			printf("launch: from its page, half faded: %u solid quads of 4096, the page's %u scrim rectangles kept\n",
			       P.under.n, ns);
		}
		printf("launch: the bar on the facts' line (%d, %d) %dx%d, the sweep by hand; the launch screen with slot 1's "
		       "sharp frame and without one; half faded over Home (%u, %u, %u section quads, then the launch screen's)\n",
		       b.x, b.y, b.w, b.h, A.under.n, A.img.n, A.over.n);
		const int s45 = wrong_slot, s46 = skipped > 0;
		printf("control wrong-slot     %s (another title's slot: the sharp frame %s)\n", s45 ? "seen" : "NOT SEEN",
		       s45 ? "missed" : "drawn");
		printf("control fade-skipped   %s (%d of the section's quads differ from halved when left as they were)\n",
		       s46 ? "seen" : "NOT SEEN", skipped);
		seen += s45 + s46;
	}

	/* ---- 21. the light shafts (launcher/shafts.h, shell/ui_shafts.frag; the shafts step) ---- */
	{
		/* the prototype's numbers: the shader's lines and the canvas's rule, in home.html and copied in
		 * measure/shafts.html, built here from shafts.h's table (the beams) and constants */
		size_t hl = 0, sl = 0;
		char *home = read_text("shell/design/home.html", &hl), *sh = read_text("shell/design/measure/shafts.html", &sl);
		CHECK(home && sh, "home.html, measure/shafts.html");
		if (!home || !sh)
			return 1;
		char num[4][5][16], want[8][320];
		for (unsigned i = 0; i < 4; i++) {
			const double v[5] = { shafts_beam[i].f, shafts_beam[i].ph, shafts_beam[i].w, shafts_beam[i].sharp,
			                      shafts_beam[i].weight };
			for (unsigned k = 0; k < 5; k++) {
				char b[16];
				snprintf(b, sizeof b, k < 2 ? "%.1f" : "%g", v[k]);
				snprintf(num[i][k], sizeof num[i][k], "%s", b[0] == '0' && b[1] == '.' && k >= 2 ? b + 1 : b);
			}
		}
		snprintf(want[0], sizeof want[0], "\"  float v = beam(x, %s, %s, %s, %s.) * %s + beam(x, %s, %s, %s, %s.) * %s\",",
		         num[0][0], num[0][1], num[0][2], num[0][3], num[0][4], num[1][0], num[1][1], num[1][2], num[1][3], num[1][4]);
		snprintf(want[1], sizeof want[1], "\"          + beam(x, %s, %s, %s, %s.) * %s + beam(x, %s, %s, %s, %s.) * %s;\",",
		         num[2][0], num[2][1], num[2][2], num[2][3], num[2][4], num[3][0], num[3][1], num[3][2], num[3][3], num[3][4]);
		snprintf(want[2], sizeof want[2], "\"  float x = uv.x * res.x / res.y + depth * .%02.0f;\",", SHAFTS_SLANT * 100);
		snprintf(want[3], sizeof want[3], "\"  float fall = exp(-depth * 2.8) * smoothstep(1.05, .2, depth);\",");
		snprintf(want[4], sizeof want[4], "\"  float surface = exp(-depth * 40.) * .35;\",");
		snprintf(want[5], sizeof want[5], "\"  gl_FragColor = vec4(tint * (v * fall * .42 + surface), 1.);\",");
		snprintf(want[6], sizeof want[6], "  filter: blur(6px); mix-blend-mode: screen; opacity: .%.0f; }", SHAFTS_OPACITY * 10);
		snprintf(want[7], sizeof want[7], "body.page #shafts { opacity: .%.0f; }", SHAFTS_PAGE * 10);
		int text_bad = 0;
		for (unsigned i = 0; i < 8; i++) {
			const bool in_home = strstr(home, want[i]) != NULL, in_ref = i == 7 || strstr(sh, want[i]) != NULL;
			if (!in_home || !in_ref) {
				text_bad++;
				printf("shafts: not in %s: %s\n", !in_home ? "home.html" : "measure/shafts.html", want[i]);
			}
		}
		const struct back_look *lk = &back_look_aurora;
		char water[64];
		snprintf(water, sizeof water, "--water: %u, %u, %u;", lk->water >> 16 & 255, lk->water >> 8 & 255, lk->water & 255);
		const char *aur = strstr(home, "[data-palette=\"aurora\"] {"), *aend = aur ? strchr(aur, '}') : NULL;
		const char *wat = aur ? strstr(aur, water) : NULL;
		text_bad += !(wat && wat < aend);
		CHECK(!text_bad, "shafts.h or measure/shafts.html: %d of the prototype's lines differ (water %s)", text_bad, water);
		CHECK(lk->ground == ui_themes[UI_AURORA].ground.rgb, "the scrim's ground = the launcher's clear (Aurora's ground)");
		printf("shafts: shafts.h = home.html's shader (four beams, slant %.2f, fall, surface), #shafts (blur 6px, screen, "
		       "opacity %.1f; the page's %.1f), Aurora's %s measure/shafts.html copies them\n", SHAFTS_SLANT,
		       SHAFTS_OPACITY, SHAFTS_PAGE, water);
		free(home);
		free(sh);

		/* the blend words (CB_BLEND0_CONTROL, [M-G10] gfx10.json): the launcher refuses an SDK word that differs */
		CHECK(shafts_word(0) == 0x40000300u && shafts_word(1) == 0x40000101u,
		      "the words 0x%08x, 0x%08x (ZERO / ONE_MINUS_SRC_COLOR, ONE / ONE, ENABLE)", shafts_word(0), shafts_word(1));

		/* the order: the two passes over the scrimmed frame = the prototype's screen under the scrim. Art values d over
		 * the depth's rows; the frame's byte d' = round(scrim over d) as backdrop_soft makes it; the want: round((1 -
		 * a)(d + s (1 - d)) + a g) in double. Tolerance 2: d' carries half a level, each pass rounds once. */
		float beam4[4];
		shafts_breath(4.0, beam4);
		struct shafts_ubo U, Unoscrim;
		shafts_ubo_make(&U, 1080, (float)SHAFTS_OPACITY, true, beam4, lk->water, lk->ground);
		Unoscrim = U;
		Unoscrim.tint[3] = 0.0f;
		int ord_max = 0, ord_off = 0;
		const double gr[3] = { (lk->ground >> 16 & 255) / 255.0, (lk->ground >> 8 & 255) / 255.0, (lk->ground & 255) / 255.0 };
		for (unsigned y = 0; y < 1080; y += 7)
			for (unsigned x = 0; x < 1920; x += 61)
				for (unsigned dv = 0; dv < 3; dv++) {
					const double d = dv * 0.45, t = (y + 0.5) / 1080.0;
					const double a = t < .30 ? .45 + (.25 - .45) * t / .30 : t < .72 ? .25 + (.72 - .25) * (t - .30) / .42
					                 : .72 + .28 * (t - .72) / .28;
					float s[3];
					shafts_px(&U, x, y, 0, s);
					uint8_t db[3];
					for (unsigned c = 0; c < 3; c++)
						db[c] = (uint8_t)((gr[c] * a + d * (1 - a)) * 255 + 0.5);
					const uint32_t px0 = 0xFF000000u | (uint32_t)db[0] << 16 | (uint32_t)db[1] << 8 | db[2];
					uint32_t img[1];
					for (unsigned k = 0; k < 2; k++) {     /* k 1: control order-wrong */
						img[0] = px0;
						const struct shafts_ubo *u = k ? &Unoscrim : &U;
						/* both passes at (x, y), as shafts_ref does them (it walks a whole image) */
						for (unsigned pass = 0; pass < 2; pass++) {
							float q[3];
							shafts_px(u, x, y, pass, q);
							struct blend_in in = { .word = shafts_word(pass), .mask = 0xF };
							for (unsigned c = 0; c < 3; c++)
								in.src[c] = shafts_fp16_rtz(q[c]);
							const uint8_t dst[4] = { (uint8_t)(img[0] >> 16), (uint8_t)(img[0] >> 8), (uint8_t)img[0], 255 };
							struct blend_out o;
							blend_ref(&in, dst, &o);
							img[0] = (uint32_t)o.byte[2] | (uint32_t)o.byte[1] << 8 | (uint32_t)o.byte[0] << 16 | 0xFF000000u;
						}
						for (unsigned c = 0; c < 3; c++) {
							const double sc = s[c];
							const double r = (1 - a) * (d + sc * (1 - d)) + a * gr[c];
							const int want_b = (int)(r * 255 + 0.5), got = (int)(img[0] >> (16 - 8 * c) & 255);
							const int e = abs(got - want_b);
							if (!k && e > ord_max)
								ord_max = e;
							if (k && e > ord_off)
								ord_off = e;
						}
					}
				}
		CHECK(ord_max <= 2, "the two passes against screen-then-scrim: within %d (tolerance 2)", ord_max);
		printf("shafts: the two passes over the scrimmed frame = screen under the scrim, within %d level\n", ord_max);

		/* against Edge: the shafts alone over black at t = 4 s (measure/shafts-1920.png): the launcher's function at
		 * every pixel at 1920 x 1080 against the prototype's 480 x 270 canvas, stretched, blurred 6 px */
		size_t len = 0;
		char *buf = read_text("shell/design/measure/shafts-1920.png", &len), err[160] = "";
		struct png_image ref;
		if (!buf || png_decode(buf, len, &ref, err, sizeof err)) {
			fprintf(stderr, "[error] measure/shafts-1920.png: %s\n", err);
			return 1;
		}
		free(buf);
		const unsigned W = 1920, H = 1080;
		CHECK(ref.w == W && ref.h == H, "shafts-1920.png is 1920 x 1080");
		uint32_t *o = malloc((size_t)W * H * 4);
		CHECK(o != NULL, "memory");
		struct { const char *what; float slant; double t; int max; double mean; int max_body; } run[3] = {
			{ "the shafts", SHAFTS_SLANT, 4.0, 0, 0, 0 }, { "control slant-off", .30f, 4.0, 0, 0, 0 },
			{ "control time-off", SHAFTS_SLANT, 6.0, 0, 0, 0 },
		};
		for (unsigned r = 0; r < 3; r++) {
			float b[4];
			shafts_breath(run[r].t, b);
			struct shafts_ubo u;
			shafts_ubo_make(&u, H, (float)SHAFTS_OPACITY, false, b, lk->water, lk->ground);
			u.res[2] = run[r].slant;
			for (size_t i = 0; i < (size_t)W * H; i++)
				o[i] = 0xFF000000u;
			CHECK(!shafts_ref(&u, o, W, H, W, NULL, NULL, 1), "shafts_ref");
			double sum = 0;
			int mx = 0, mxb = 0;
			for (unsigned y = 0; y < H; y++)
				for (unsigned x = 0; x < W; x++)
					for (unsigned c = 0; c < 3; c++) {
						const int got = (int)(o[(size_t)y * W + x] >> (16 - 8 * c) & 255);
						const int e = abs(got - (int)ref.rgba[((size_t)y * W + x) * 4 + c]);
						mx = e > mx ? e : mx;
						if (y >= SHAFTS_EDGE_IN && y < H - SHAFTS_EDGE_IN && x >= SHAFTS_EDGE_IN &&
						    x < W - SHAFTS_EDGE_IN) {   /* off the blur's transparent edge */
							mxb = e > mxb ? e : mxb;
							sum += e;
						}
					}
			run[r].max = mx;
			run[r].max_body = mxb;
			run[r].mean = sum / ((double)(W - 2 * SHAFTS_EDGE_IN) * (H - 2 * SHAFTS_EDGE_IN) * 3);
			printf("shafts: %s against Edge: within %d, mean %.2f a channel %d px in from the edges (within %d at "
			       "them)\n", run[r].what, mxb, run[r].mean, SHAFTS_EDGE_IN, mx);
		}
		free(o);
		png_free(&ref);
		CHECK(run[0].max_body <= SHAFTS_EDGE_MAX_BODY && run[0].mean <= SHAFTS_EDGE_MEAN,
		      "the shafts against Edge: within %d, mean %.2f off the edges (tolerance %d, %.2f)", run[0].max_body,
		      run[0].mean, SHAFTS_EDGE_MAX_BODY, SHAFTS_EDGE_MEAN);
		const int s47 = run[1].max_body > SHAFTS_EDGE_MAX_BODY || run[1].mean > SHAFTS_EDGE_MEAN;
		const int s48 = run[2].max_body > SHAFTS_EDGE_MAX_BODY || run[2].mean > SHAFTS_EDGE_MEAN;
		const int s49 = ord_off > 2;
		printf("control slant-off      %s (slant .30 for .32: within %d, mean %.2f of Edge's)\n", s47 ? "seen" : "NOT SEEN",
		       run[1].max_body, run[1].mean);
		printf("control time-off       %s (the breathing at 6 s for 4 s: within %d, mean %.2f of Edge's)\n",
		       s48 ? "seen" : "NOT SEEN", run[2].max_body, run[2].mean);
		printf("control order-wrong    %s (the shafts screened over the scrim, no correction: off by %d levels)\n",
		       s49 ? "seen" : "NOT SEEN", ord_off);
		seen += s47 + s48 + s49;
	}

	/* ---- 22. the marine dust (launcher/dust.h, shell/ui_dust.vert / .frag; the particles step) ---- */
	{
		/* the prototype's lines (sizeCanvas(), drawDust(), the sprite) in home.html, and in measure/dust.html with
		 * Math.random() replaced by the seeded generator */
		size_t hl = 0, dl = 0;
		char *home = read_text("shell/design/home.html", &hl), *dh = read_text("shell/design/measure/dust.html", &dl);
		CHECK(home && dh, "home.html, measure/dust.html");
		if (!home || !dh)
			return 1;
		static const char *const lines[] = {
			"r.addColorStop(0, \"rgba(255,255,255,1)\"); r.addColorStop(.35, \"rgba(255,255,255,.45)\"); "
			"r.addColorStop(1, \"rgba(255,255,255,0)\");",
			"const n = Math.round(innerWidth * innerHeight / 9000);",
			"const near = i % 25 === 0, z = near ? 1 : Math.random();",
			"x: Math.random() * innerWidth, y: Math.random() * innerHeight, z, near,",
			"r: near ? 10 + Math.random() * 22 : 0.5 + z * 1.6,",
			"a: near ? 0.05 + Math.random() * 0.06 : 0.10 + z * 0.38,",
			"vy: near ? 6 + Math.random() * 6 : 2 + z * 7, ph: Math.random() * 6.28, sw: 4 + Math.random() * 10,",
			"p.x += (3 + p.z * 6) * dt + Math.cos(now / 3000 + p.ph) * p.sw * dt;  // current and sway",
			"cx.globalAlpha = p.a * (0.8 + 0.2 * Math.sin(now / 900 + p.ph * 3));",
			"if (p.near || p.r > 1.4) { const s2 = p.r * (p.near ? 2 : 3); cx.drawImage(sprite, p.x - s2 / 2, "
			"p.y - s2 / 2, s2, s2); }",
			"else cx.fillRect(p.x, p.y, p.r, p.r);",
		};
		int text_bad = 0;
		for (unsigned i = 0; i < sizeof lines / sizeof lines[0]; i++) {
			char rl[400];
			const char *in = lines[i];
			size_t o = 0;
			while (*in && o + 8 < sizeof rl) {      /* Math.random() -> rnd() */
				if (!strncmp(in, "Math.random()", 13)) {
					memcpy(rl + o, "rnd()", 5);
					o += 5;
					in += 13;
				} else {
					rl[o++] = *in++;
				}
			}
			rl[o] = 0;
			const bool in_home = strstr(home, lines[i]) != NULL;
			const bool in_ref = i == 7 || strstr(dh, rl) != NULL;  /* the page places, it does not step */
			if (!in_home || !in_ref) {
				text_bad++;
				printf("dust: not in %s: %s\n", !in_home ? "home.html" : "measure/dust.html", in_home ? rl : lines[i]);
			}
		}
		char dc[64];
		snprintf(dc, sizeof dc, "--dust: %u, %u, %u;", DUST_AURORA >> 16 & 255, DUST_AURORA >> 8 & 255, DUST_AURORA & 255);
		const char *aur = strstr(home, "[data-palette=\"aurora\"] {"), *aend = aur ? strchr(aur, '}') : NULL;
		const char *dpos = aur ? strstr(aur, dc) : NULL;
		text_bad += !(dpos && dpos < aend);
		CHECK(!text_bad, "dust.h or measure/dust.html: %d of the prototype's lines differ (%s)", text_bad, dc);
		CHECK(dust_count(1920, 1080) == 230 && dust_count(2560, 1080) == 307 && dust_count(3840, 2160) == 230,
		      "the count: 230 at 1920 x 1080, 307 at 2560 x 1080, 230 at 3840 x 2160 (the stage's area / 9000)");
		printf("dust: dust.h = home.html's motes (n = area / 9000, every 25th near, the sizes, alphas, speeds, sway, "
		       "pulse, the two shapes), Aurora's %.*s; measure/dust.html copies them\n", (int)strlen(dc) - 1, dc);
		free(home);
		free(dh);
		CHECK(dust_word() == 0x61000501u, "the word 0x%08x (ONE / ONE_MINUS_SRC_ALPHA, alpha ZERO / ONE, SEPARATE, "
		      "ENABLE)", dust_word());

		/* the motion: dust_place's closed form against the prototype's per-frame steps (y += vy dt; x += (3 + 6 z) dt
		 * + cos(now / 3000 + ph) sw dt) over 4 s at 1 ms, for every mote that did not wrap. Tolerance .01 stage
		 * units: the steps' own error (midpoint rule, dt 1 ms: ~1e-7) and float's at x ~ 2000 (1.2e-4) */
		const unsigned W = 1920, H = 1080, N = dust_count(W, H);
		struct dust_mote *mo = malloc(N * sizeof *mo);
		CHECK(mo != NULL, "memory");
		dust_make(mo, N, dust_stage_w(W, H));
		struct dust_ubo U;
		dust_ubo_make(&U, W, H, dust_time(4.0), 1.0f, false, DUST_AURORA, back_look_aurora.ground);
		double mv_max = 0, mv_off = 0;
		unsigned mv_n = 0;
		for (unsigned i = 0; i < N; i++) {
			const double amp = mo[i].sway[0], ph = mo[i].look[3], sw = amp / 3.0;
			double x = (double)mo[i].move[0] + amp * sin(ph), y = mo[i].move[1];
			for (unsigned s = 0; s < 4000; s++) {
				const double now = (s + 0.5) * 1.0;    /* ms, the step's middle */
				y += mo[i].move[3] * 1e-3;
				x += mo[i].move[2] * 1e-3 + cos(now / 3000 + ph) * sw * 1e-3;
			}
			float p[2], size, al;
			dust_place(&U, &mo[i], p, &size, &al);
			if (y > H + mo[i].look[0] || x > W + mo[i].look[0])
				continue;       /* wrapped: placed elsewhere on purpose */
			mv_n++;
			const double e = fmax(fabs(p[0] - x), fabs(p[1] - y));
			mv_max = e > mv_max ? e : mv_max;
			struct dust_mote c = mo[i];
			c.sway[0] /= 3.0f;                      /* control: the sway not integrated (sw, not 3 sw) */
			c.move[0] = (float)((double)mo[i].move[0] + amp * sin(ph) - c.sway[0] * sinf((float)ph));
			dust_place(&U, &c, p, &size, &al);
			const double eo = fmax(fabs(p[0] - x), fabs(p[1] - y));
			mv_off = eo > mv_off ? eo : mv_off;
		}
		CHECK(mv_n > N / 2 && mv_max <= 0.01, "the motion against the prototype's steps: %u motes, within %.4f "
		      "(tolerance .01)", mv_n, mv_max);
		printf("dust: the motion = the prototype's steps integrated: %u motes within %.5f stage units at 4 s\n", mv_n,
		       mv_max);

		/* the order: one pass over the scrimmed frame = the prototype's dust under the scrim. The frame's byte d' =
		 * round(scrim over d); the want round((1 - a)(d (1 - al) + c al) + a g) in double; the got blend_ref of the
		 * shader's export over d'. Tolerance 1: d' carries half a level, the pass rounds once. */
		const struct back_look *lk = &back_look_aurora;
		const double gr[3] = { (lk->ground >> 16 & 255) / 255.0, (lk->ground >> 8 & 255) / 255.0,
		                       (lk->ground & 255) / 255.0 };
		struct dust_ubo Us;
		dust_ubo_make(&Us, W, H, 0.0f, 1.0f, true, DUST_AURORA, lk->ground);
		int ord_max = 0, ord_off = 0;
		for (unsigned y = 3; y < H; y += 37)
			for (unsigned dv = 0; dv < 256; dv += 17)
				for (unsigned ai = 1; ai <= 10; ai++)
					for (unsigned sq = 0; sq < 2; sq++) {
						const float al = 0.048f * (float)ai;
						const float cy = (float)y + 0.5f, a = shafts_scrim(cy * Us.tint[3]);
						for (unsigned wrong = 0; wrong < 2; wrong++) {
							struct blend_in in = { .word = dust_word(), .mask = 0xF };
							uint8_t dst[4];
							double want[3];
							for (unsigned c = 0; c < 3; c++) {
								const double d = dv / 255.0, col = sq ? Us.tint[c] : 1.0;
								dst[c] = (uint8_t)floor(255 * ((1 - a) * d + a * gr[c]) + 0.5);
								want[c] = 255 * ((1 - a) * (d * (1 - al) + col * al) + a * gr[c]);
								const float cf = sq ? Us.tint[c] : 1.0f;
								in.src[c] = shafts_fp16_rtz(wrong ? cf * al : (cf * (1.0f - a) + Us.ground[c] * a) * al);
							}
							dst[3] = 255;
							in.src[3] = shafts_fp16_rtz(al);
							struct blend_out o;
							CHECK(!blend_ref(&in, dst, &o), "blend_ref");
							for (unsigned c = 0; c < 3; c++) {
								const int e = abs((int)o.byte[c] - (int)floor(want[c] + 0.5));
								if (wrong)
									ord_off = e > ord_off ? e : ord_off;
								else
									ord_max = e > ord_max ? e : ord_max;
							}
							if (!wrong)
								CHECK(o.byte[3] == 255, "the alpha byte kept");
						}
					}
		CHECK(ord_max <= 1, "the pass over the scrimmed frame = dust under the scrim: within %d (tolerance 1)", ord_max);
		printf("dust: the pass over the scrimmed frame = the dust under the scrim, within %d level\n", ord_max);

		/* against Edge: the dust alone over black at t = 4 s (measure/dust-1920.png) */
		size_t len = 0;
		char *buf = read_text("shell/design/measure/dust-1920.png", &len), err[160] = "";
		struct png_image ref;
		if (!buf || png_decode(buf, len, &ref, err, sizeof err)) {
			fprintf(stderr, "[error] measure/dust-1920.png: %s\n", err);
			return 1;
		}
		free(buf);
		CHECK(ref.w == W && ref.h == H, "dust-1920.png is 1920 x 1080");
		uint32_t *o = malloc((size_t)W * H * 4);
		CHECK(o != NULL, "memory");
		struct { const char *what; double t; uint32_t seed; int max; double mean; unsigned lit; } run[3] = {
			{ "the dust", 4.0, DUST_SEED, 0, 0, 0 }, { "control time-off", 4.5, DUST_SEED, 0, 0, 0 },
			{ "control seed-off", 4.0, DUST_SEED + 1, 0, 0, 0 },
		};
		for (unsigned r = 0; r < 3; r++) {
			dust_make_seed(mo, N, dust_stage_w(W, H), run[r].seed);
			struct dust_ubo u;
			dust_ubo_make(&u, W, H, dust_time(run[r].t), 1.0f, false, DUST_AURORA, lk->ground);
			for (size_t i = 0; i < (size_t)W * H; i++)
				o[i] = 0xFF000000u;
			CHECK(!dust_ref(&u, mo, N, o, W, H, W, NULL, NULL, 1), "dust_ref");
			double sum = 0;
			int mx = 0;
			unsigned lit = 0;
			for (size_t i = 0; i < (size_t)W * H; i++) {
				bool any = false;
				for (unsigned c = 0; c < 3; c++) {
					const int got = (int)(o[i] >> (16 - 8 * c) & 255), e = abs(got - (int)ref.rgba[i * 4 + c]);
					any |= got || ref.rgba[i * 4 + c];
					mx = e > mx ? e : mx;
					sum += e;
				}
				lit += any;
			}
			run[r].max = mx;
			run[r].lit = lit;
			run[r].mean = lit ? sum / (3.0 * lit) : 0;
			printf("dust: %s against Edge: within %d, mean %.2f a channel over the %u pixels either lights\n", run[r].what,
			       mx, run[r].mean, lit);
		}
		free(o);
		free(mo);
		png_free(&ref);
		CHECK(run[0].max <= DUST_EDGE_MAX && run[0].mean <= DUST_EDGE_MEAN,
		      "the dust against Edge: within %d, mean %.2f (tolerance %d, %.2f)", run[0].max, run[0].mean, DUST_EDGE_MAX,
		      DUST_EDGE_MEAN);
		const int s50 = mv_off > 0.01, s51 = ord_off > 1;
		const int s52 = run[1].max > DUST_EDGE_MAX || run[1].mean > DUST_EDGE_MEAN;
		const int s53 = run[2].max > DUST_EDGE_MAX || run[2].mean > DUST_EDGE_MEAN;
		printf("control sway-off       %s (the sway's amplitude sw, not 3 sw: off by %.2f stage units)\n",
		       s50 ? "seen" : "NOT SEEN", mv_off);
		printf("control dust-order     %s (the dust over the scrim, no correction: off by %d levels)\n",
		       s51 ? "seen" : "NOT SEEN", ord_off);
		printf("control time-off       %s (the dust at 4.5 s for 4 s: within %d, mean %.2f of Edge's)\n",
		       s52 ? "seen" : "NOT SEEN", run[1].max, run[1].mean);
		printf("control seed-off       %s (another seed: within %d, mean %.2f of Edge's)\n", s53 ? "seen" : "NOT SEEN",
		       run[2].max, run[2].mean);
		seen += s50 + s51 + s52 + s53;
	}

	/* 23. The Home row's eased move (launcher/move.h, home.h row_px / row_retarget, ui.h ui_move_*) */
	{
		char *mvt = read_text("shell/design/measure/move-1920.txt", NULL);
		CHECK(mvt != NULL, "no shell/design/measure/move-1920.txt (measure.ps1 -Script move.mjs)");
		const struct lib_geom g = lib_geom_for(1080);
		enum { MV_NT = 13, MV_N = 2 * (MV_NT + 1) };
		/* run 0: the launcher's; 1: control ease-off (the progress itself, no curve); 2: control snap-floor (each edge
		 * to the pixel below, not the nearest) */
		double bmax[3] = { 0 };
		unsigned sbad[3] = { 0 }, sjudged = 0, srows = 0, ntrans = 0;
		static float from[MV_N];
		for (const char *p = mvt ? mvt : ""; (p = strstr(p, "\nt ")); p++) {
			int mvn, t, used, k = 0;
			double v[MV_N];
			const char *q = p + 3;
			if (sscanf(q, "%d %d%n", &mvn, &t, &used) != 2)
				break;
			q += used;
			while (k < MV_N && sscanf(q, "%lf%n", &v[k], &used) == 1) {
				q += used;
				k++;
			}
			CHECK(k == MV_N && (mvn == 1 || mvn == 2), "move-1920.txt: move %d, %d numbers (%d expected)", mvn, k, MV_N);
			if (k != MV_N || (mvn != 1 && mvn != 2))
				break;
			srows++;
			const unsigned s0 = (unsigned)mvn - 1, s1 = (unsigned)mvn;     /* the moves 0 -> 1 and 1 -> 2 */
			row_retarget(&g, 1920, 1080, MV_NT, s0, false, 1.0f, from);
			for (unsigned run = 0; run < 3; run++) {
				const float e = run == 1 ? (float)(t / MOVE_MS) : move_factor(t);
				for (unsigned i = 0; i <= MV_NT; i++) {
					int x, side;
					row_px(&g, 1920, 1080, s1, i < MV_NT ? i : s1, &x, &side);
					if (i == MV_NT) {
						const int o = (int)(g.gap + g.ring_w);
						x -= o;
						side += 2 * o;
					}
					const float fl = from[2 * i], fr = from[2 * i] + from[2 * i + 1];
					/* the box between from and its place, unsnapped, against Edge's left and left + width */
					const double l = fl + ((float)x - fl) * e, r = fr + ((float)(x + side) - fr) * e;
					const double el = v[2 * i], er = v[2 * i] + v[2 * i + 1];
					bmax[run] = fmax(bmax[run], fmax(fabs(l - el), fabs(r - er)));
					/* the pixels: Chromium paints the box from its left and right snapped to the nearest pixel;
					 * an edge within 1/32 px of a half is not judged (either pixel is right) */
					const int sl = run == 2 ? (int)floorf(fl + ((float)x - fl) * e) : ui_move_snap(fl, (float)x, e);
					const int sr = run == 2 ? (int)floorf(fr + ((float)(x + side) - fr) * e) :
					                          ui_move_snap(fr, (float)(x + side), e);
					const double ed[2] = { el, er };
					const int sg[2] = { sl, sr };
					for (unsigned j = 0; j < 2; j++) {
						if (fabs(ed[j] - floor(ed[j]) - 0.5) < 1.0 / 32)
							continue;
						sjudged += run == 0;
						sbad[run] += sg[j] != (int)floor(ed[j] + 0.5);
					}
				}
			}
			/* the shape's parts stay joined (move 1: the first card's empty fill shrinks 384 -> 256): its nine parts at
			 * e, each edge on its anchor (ui_move_quads), are the nine parts drawn at rest in the snapped box; control
			 * anchor-wrong: every edge on the left / top (carried, not stretched) */
			if (mvn == 1) {
				const float e = move_factor(t);
				int x, side;
				row_px(&g, 1920, 1080, s1, 0, &x, &side);
				const int y0 = UI_HOME_ROW_Y;
				const struct ui_mbox mb = { from[0], (float)y0, from[1], from[1], x, y0, side, side };
				const int bl = ui_move_snap(mb.fx, (float)x, e), br = ui_move_snap(mb.fx + mb.fw, (float)(x + side), e);
				const int bt = ui_move_snap(mb.fy, (float)y0, e), bb = ui_move_snap(mb.fy + mb.fh, (float)(y0 + side), e);
				const float c[4] = { 1, 1, 1, 1 };
				for (unsigned run = 0; run < 2; run++) {
					static struct ui_quad qa[2][32], qb[2][32];
					struct layers La = { { qa[0], 0, 32, false, 0, 0 }, { qa[1], 0, 32, false, 0, 0 }, { NULL, 0, 0, false, 0, 0 },
					                     { NULL, 0, 0, false, 0, 0 } };
					struct layers Lb = { { qb[0], 0, 32, false, 0, 0 }, { qb[1], 0, 32, false, 0, 0 }, { NULL, 0, 0, false, 0, 0 },
					                     { NULL, 0, 0, false, 0, 0 } };
					nine_draw(&La, &La.under, &f, &g, 1, g.cover, (int)g.radius, 0, x, y0, side, side, c);
					const enum ui_anchor an = run ? UI_ANCHOR_LOW : UI_ANCHOR_NEAR;
					ui_move_quads(&La.under, 0, &mb, an, an);
					ui_move_quads(&La.img, 0, &mb, an, an);
					nine_draw(&Lb, &Lb.under, &f, &g, 1, g.cover, (int)g.radius, 0, bl, bt, br - bl, bb - bt, c);
					bool same = La.under.n == Lb.under.n && La.img.n == Lb.img.n;
					for (unsigned l = 0; l < 2 && same; l++) {
						const struct ui_list *a = l ? &La.img : &La.under, *b = l ? &Lb.img : &Lb.under;
						for (unsigned k2 = 0; k2 < a->n && same; k2++) {
							int ra[4], rb[4];
							ui_quad_at(&a->q[k2], e, ra);
							ui_quad_at(&b->q[k2], 0.0f, rb);
							same = !memcmp(ra, rb, sizeof ra) && a->q[k2].u == b->q[k2].u && a->q[k2].v == b->q[k2].v;
						}
					}
					if (!run)
						CHECK(same, "move 1 at %d ms: the empty card's nine parts at e %.4f are not the shape drawn at "
						      "rest in (%d, %d) - (%d, %d)", t, (double)e, bl, bt, br, bb);
					else
						ntrans += !same;
				}
			}
		}
		for (const char *p = mvt ? mvt : ""; (p = strstr(p, "\nmove ")); p++) {
			int mvn, n;
			if (sscanf(p + 6, "%d %d", &mvn, &n) == 2)
				CHECK(n == (mvn == 1 ? 4 : 15), "move-1920.txt: move %d ran %d transitions (move 1: the two cards' "
				      "widths, the second's left, the ring's left; move 2: the 13 cards' left and two widths, the ring "
				      "staying)", mvn, n);
		}
		CHECK(srows == 54, "move-1920.txt: %u steps (2 moves of 27)", srows);
		CHECK(bmax[0] <= MOVE_EDGE_TOL, "the row's move against Edge: within %.4f px (tolerance %.4f)", bmax[0],
		      MOVE_EDGE_TOL);
		CHECK(!sbad[0], "the row's move: %u of %u edges snapped to another pixel than Chromium's", sbad[0], sjudged);
		printf("move: %u steps against Edge, the boxes within %.4f px (tolerance %.4f, LayoutUnit 1/64); %u edges "
		       "snapped, %u off\n", srows, bmax[0], MOVE_EDGE_TOL, sjudged, sbad[0]);
		/* the sampling of a scaled card (ui.h ui_texel): 1:1 is the texel itself; 384 texels over 300 pixels put
		 * pixel 12's centre on a texel's edge ((2 x 12 + 1) x 384 / 600 = 16) */
		bool n0, n1, n2;
		const unsigned t0 = ui_texel(100, 7, 256, 256, &n0), t1 = ui_texel(0, 12, 300, 384, &n1),
		               t2 = ui_texel(0, 13, 300, 384, &n2);
		CHECK(t0 == 107 && !n0 && t1 == 16 && n1 && t2 == 17 && !n2, "ui_texel: %u %d, %u %d, %u %d", t0, n0, t1, n1,
		      t2, n2);
		/* the factor: 0 at the start, 1 at 260 ms and after, increasing */
		bool inc = true;
		for (unsigned ms = 1; ms <= 260; ms++)
			inc &= move_factor(ms) >= move_factor(ms - 1);
		CHECK(move_factor(0) == 0.0f && move_factor(MOVE_MS) == 1.0f && move_factor(400) == 1.0f && inc,
		      "move_factor: %.6f at 0, %.6f at 260 ms, increasing %d", (double)move_factor(0),
		      (double)move_factor(MOVE_MS), inc);
		const int s54 = bmax[1] > MOVE_EDGE_TOL, s55 = sbad[2] > 0, s56 = ntrans > 0;
		printf("control ease-off       %s (the progress without the curve: within %.2f px of Edge's)\n",
		       s54 ? "seen" : "NOT SEEN", bmax[1]);
		printf("control snap-floor     %s (each edge to the pixel below: %u of %u edges off)\n", s55 ? "seen" : "NOT SEEN",
		       sbad[2], sjudged);
		printf("control anchor-wrong   %s (every edge on the left / top: the parts differ at %u steps)\n",
		       s56 ? "seen" : "NOT SEEN", ntrans);
		seen += s54 + s55 + s56;
		free(mvt);
	}

	/* 24. The Library's focus along a row (home.h grid_px / lib_retarget / library_scene, ui.h ui_move_colour) */
	{
		char *lmt = read_text("shell/design/measure/lib-move-1920.txt", NULL);
		CHECK(lmt != NULL, "no shell/design/measure/lib-move-1920.txt (measure.ps1 -Script lib-move.mjs)");
		const struct lib_geom g = lib_geom_for(1080);
		enum { LM_NT = 8 };
		struct title t[LM_NT];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < LM_NT; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		float focus[4];
		ui_tok_rgba(th->focus, focus);
		const double edge_lift = GRID_SIDE * 1.04;     /* .lc.focus: scale(1.04), unrounded in Edge's transform */
		/* Edge's grid on the screen, for the ring's left / top (in the grid's coordinates) */
		double glx = 0, gly = 0;
		const char *gp = lmt ? strstr(lmt, "\ngrid ") : NULL;
		CHECK(gp && sscanf(gp + 6, "%lf %lf", &glx, &gly) == 2, "lib-move-1920.txt: no grid line");
		/* the static part: our boxes at rest against Edge's (the lift whole pixels, 279 for 278.72, grown 5 px a side
		 * from the top-left); the painted box during the move may add the snapping's half pixel to it */
		double rest_err = 0;
		/* runs: 0 the launcher's; 1 control ease-off (the progress itself); 2 control colour-jump (the colour at rest
		 * from the start, not eased); 3 control ring-stays (the ring drawn at its place at rest from the start) */
		double kmax[2] = { 0 }, bmax[3] = { 0 }, pmax = 0, rmax[4] = { 0 };
		unsigned rows = 0;
		static float from[LM_NT + 3];
		static struct ui_quad q24[4][4096];
		for (unsigned pass = 0; pass < 2; pass++)
		for (const char *p = lmt ? lmt : ""; (p = strstr(p, "\nt ")); p++) {
			int tm, used, k = 0;
			double v[12];
			const char *q = p + 3;
			if (sscanf(q, "%d%n", &tm, &used) != 1)
				break;
			q += used;
			while (k < 12 && sscanf(q, "%lf%n", &v[k], &used) == 1) {
				q += used;
				k++;
			}
			if (k != 12)
				break;
			if (pass == 0) {        /* the rest frames: cover 0 lifted at 0 ms, cover 1 at 260 ms */
				if (tm == 0 || tm == 260) {
					for (unsigned c = 0; c < 2; c++) {
						int x0, y0;
						grid_px(1920, 1080, 0, c, &x0, &y0);
						const bool lifted = (tm == 0) == (c == 0);
						const int lo = (int)(g.lift - g.grid) / 2;
						const int bx = x0 - (lifted ? lo : 0), by = y0 - (lifted ? lo : 0),
						          bs = (int)(lifted ? g.lift : g.grid);
						const double *e5 = v + 5 * c;
						rest_err = fmax(rest_err, fmax(fmax(fabs(bx - e5[0]), fabs(by - e5[1])),
						                               fmax(fabs(bx + bs - e5[0] - e5[2]), fabs(by + bs - e5[1] - e5[3]))));
					}
				}
				continue;
			}
			rows++;
			for (unsigned run = 0; run < 4; run++) {
				const float e = run == 1 ? (float)(tm / MOVE_MS) : move_factor(tm);
				lib_retarget(&g, 1920, 1080, LM_NT, 0, 1, false, 1.0f, from);
				if (run == 3) {         /* the ring at its place for the focus on 1 from the start */
					int x1, y1;
					grid_px(1920, 1080, 1, 1, &x1, &y1);
					const int lo = (int)(g.lift - g.grid) / 2, o = (int)(g.gap + g.ring_w);
					from[LM_NT] = (float)(x1 - lo - o);
					from[LM_NT + 1] = (float)(y1 - lo - o);
				}
				struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .lsel = 1, .lib_from = from,
				                   .move_e = e };
				struct layers L = { { q24[0], 0, 4096, false, 0, 0 }, { q24[1], 0, 4096, false, 0, 0 },
				                    { q24[2], 0, 4096, false, 0, 0 }, { q24[3], 0, 4096, false, 0, 0 } };
				scene(&L, &f, &g, 1920, 1080, t, LM_NT, &s, th);
				for (unsigned c = 0; c < 2; c++) {
					/* cover c's art: the quad on its grid or lift tile */
					unsigned gu, gv, lu, lv;
					lib_card_xy(&g, c, LIB_CARD_GRID, &gu, &gv);
					lib_card_xy(&g, c, LIB_CARD_LIFT, &lu, &lv);
					const struct ui_quad *aq = NULL;
					for (unsigned j = 0; j < L.img.n && !aq; j++)
						if ((L.img.q[j].u == gu && L.img.q[j].v == gv) || (L.img.q[j].u == lu && L.img.q[j].v == lv))
							aq = &L.img.q[j];
					CHECK(aq != NULL, "lib move %d ms: cover %u's art not drawn", tm, c);
					if (!aq)
						continue;
					struct ui_quad qc = *aq;
					if (run == 2)
						qc.mc = false;
					int r[4];
					float rgba[4];
					ui_quad_at(&qc, L.img.e, r);
					ui_quad_rgba_at(&qc, L.img.e, ui_list_v(&L.img), rgba);
					const double *e5 = v + 5 * c;
					/* how lifted, from the painted width (ours unsnapped: the model's own fraction) */
					const double kE = (e5[2] - GRID_SIDE) / (edge_lift - GRID_SIDE);
					const double kO = c ? (double)e : 1.0 - (double)e;
					if (run < 2)
						kmax[run] = fmax(kmax[run], fabs(kO - kE));
					if (run != 1 && run != 3)
						bmax[run] = fmax(bmax[run], fabs((double)rgba[0] - e5[4]));
					if (!run) {
						const double d[4] = { r[0] - e5[0], r[1] - e5[0] - e5[2], r[2] - e5[1], r[3] - e5[1] - e5[3] };
						for (unsigned j = 0; j < 4; j++)
							pmax = fmax(pmax, fabs(d[j]));
					}
				}
				/* the ring: its corners in the image layer (tile 0, focus-coloured), the leftmost and topmost */
				int rl = INT_MAX, rt = INT_MAX;
				unsigned r0u, r0v;
				lib_tile_xy(&g, 0, &r0u, &r0v);
				for (unsigned j = 0; j < L.img.n; j++)
					if (!memcmp(L.img.q[j].rgba, focus, sizeof focus) && L.img.q[j].u >= r0u &&
					    L.img.q[j].u < r0u + g.tile && L.img.q[j].v >= r0v && L.img.q[j].v < r0v + g.tile) {
						int r[4];
						ui_quad_at(&L.img.q[j], L.img.e, r);
						rl = r[0] < rl ? r[0] : rl;
						rt = r[2] < rt ? r[2] : rt;
					}
				CHECK(rl != INT_MAX, "lib move %d ms: no ring", tm);
				rmax[run] = fmax(rmax[run], fmax(fabs(rl - (glx + v[10])), fabs(rt - (gly + v[11]))));
			}
		}
		CHECK(rows == 27, "lib-move-1920.txt: %u steps (27)", rows);
		const char *mv = lmt ? strstr(lmt, "\nmove ") : NULL;
		int ntr = 0;
		CHECK(mv && sscanf(mv + 6, "%d", &ntr) == 1 && ntr == 5, "lib-move-1920.txt: %d transitions (5: the two "
		      "covers' transform and filter, the ring's left)", ntr);
		/* tolerances: the fraction from Edge's width printed to 1e-4 px over 10.72 px of growth (1e-5) and float: 1e-3;
		 * the brightness: ours ends at 1679 / 2048 for .82 (1.8e-4) plus Edge's four decimals: 3e-4; the painted box: the
		 * rest error plus the snapping's half pixel; the ring: the snapping's half pixel */
		const double LM_K_TOL = 1e-3, LM_B_TOL = 3e-4, lm_p_tol = rest_err + 0.5 + 1e-3, LM_R_TOL = 0.5 + 1e-3;
		CHECK(kmax[0] <= LM_K_TOL, "the Library's lift against Edge: the fraction within %.5f (tolerance %.5f)", kmax[0],
		      LM_K_TOL);
		CHECK(bmax[0] <= LM_B_TOL, "the Library's brightness against Edge: within %.5f (tolerance %.5f)", bmax[0],
		      LM_B_TOL);
		CHECK(pmax <= lm_p_tol, "the Library's covers as painted against Edge: within %.3f px (tolerance %.3f: %.3f at "
		      "rest + 0.5)", pmax, lm_p_tol, rest_err);
		CHECK(rmax[0] <= LM_R_TOL, "the Library's ring against Edge: within %.3f px (tolerance %.3f)", rmax[0], LM_R_TOL);
		printf("lib move: %u steps against Edge; the lift's fraction within %.5f, the brightness within %.5f, the covers "
		       "within %.3f px (%.3f at rest), the ring within %.3f px\n", rows, kmax[0], bmax[0], pmax, rest_err, rmax[0]);
		const int s57 = kmax[1] > LM_K_TOL, s58 = bmax[2] > LM_B_TOL, s59 = rmax[3] > LM_R_TOL;
		printf("control lib-ease-off   %s (the progress without the curve: the fraction within %.4f)\n",
		       s57 ? "seen" : "NOT SEEN", kmax[1]);
		printf("control colour-jump    %s (the colour at rest from the start: the brightness within %.4f)\n",
		       s58 ? "seen" : "NOT SEEN", bmax[2]);
		printf("control ring-stays     %s (the ring at its place from the start: within %.1f px)\n",
		       s59 ? "seen" : "NOT SEEN", rmax[3]);
		seen += s57 + s58 + s59;
		free(lmt);
	}

	/* 25. The Library's grid scrolled by a row (home.h lib_retarget's offset, library_scene's window; ui.h ui_clip) */
	{
		char *lst = read_text("shell/design/measure/lib-scroll-1920.txt", NULL);
		CHECK(lst != NULL, "no shell/design/measure/lib-scroll-1920.txt (measure.ps1 -Script lib-scroll.mjs)");
		const struct lib_geom g = lib_geom_for(1080);
		enum { LS_NT = 13, LS_TO = 6 };
		static const unsigned cov[3] = { 0, 6, 12 };    /* the row leaving, the focus's new row, the row coming in */
		struct title t[LS_NT];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < LS_NT; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		float focus[4];
		ui_tok_rgba(th->focus, focus);
		int ntit = 0;
		const char *sp = lst ? strstr(lst, "\nstate ") : NULL;
		CHECK(sp && strstr(sp, "sel 0 titles ") && sscanf(strstr(sp, "titles ") + 7, "%d", &ntit) == 1 && ntit == LS_NT,
		      "lib-scroll-1920.txt: the move from title 0 with %d titles (%d)", ntit, LS_NT);
		double wl = 0, wt = 0, ww = 0, wh = 0;
		const char *wp = lst ? strstr(lst, "\nwindow ") : NULL;
		CHECK(wp && sscanf(wp + 8, "%lf %lf %lf %lf", &wl, &wt, &ww, &wh) == 4 && wt == GRID_WIN_Y && wh == GRID_WIN_H,
		      "lib-scroll-1920.txt: the window at %.0f, %.0f high (%d, %d)", wt, wh, GRID_WIN_Y, GRID_WIN_H);
		const int win0 = GRID_WIN_Y, win1 = GRID_Y + GRID_PITCH + GRID_SIDE;    /* our clip: down to the scrim's solid */
		/* runs: 0 the launcher's; 1 control scroll-off (the covers at their places at rest from the start: no
		 * scroll); 2 control ring-scrolls (the ring carried with the grid from where it was) */
		double pmax[3] = { 0 }, bmax = 0, rmax[3] = { 0 }, rest_err = 0;
		unsigned rows = 0, clip_bad = 0;
		static float from[LS_NT + 3];
		static struct ui_quad q25[4][4096];
		for (unsigned pass = 0; pass < 2; pass++)
		for (const char *p = lst ? lst : ""; (p = strstr(p, "\nt ")); p++) {
			int tm, used, k = 0;
			double v[18];
			const char *q = p + 3;
			if (sscanf(q, "%d%n", &tm, &used) != 1)
				break;
			q += used;
			while (k < 18 && sscanf(q, "%lf%n", &v[k], &used) == 1) {
				q += used;
				k++;
			}
			if (k != 18)
				break;
			if (pass == 0) {        /* the rest frames: focus on 0 at 0 ms, on 6 at 260 ms (our boxes, as section 24) */
				if (tm == 0 || tm == 260) {
					const unsigned ls = tm ? LS_TO : 0;
					for (unsigned c = 0; c < 3; c++) {
						int x0, y0;
						grid_px(1920, 1080, ls, cov[c], &x0, &y0);
						const bool lifted = cov[c] == ls;
						const int lo = (int)(g.lift - g.grid) / 2;
						const int bx = x0 - (lifted ? lo : 0), by = y0 - (lifted ? lo : 0),
						          bs = (int)(lifted ? g.lift : g.grid);
						const double *e5 = v + 5 * c;
						rest_err = fmax(rest_err, fmax(fmax(fabs(bx - e5[0]), fabs(by - e5[1])),
						                               fmax(fabs(bx + bs - e5[0] - e5[2]), fabs(by + bs - e5[1] - e5[3]))));
					}
				}
				continue;
			}
			rows++;
			for (unsigned run = 0; run < 3; run++) {
				const float e = move_factor(tm);
				lib_retarget(&g, 1920, 1080, LS_NT, 0, LS_TO, false, 1.0f, from);
				if (run == 1)
					from[LS_NT + 2] = 0.0f;
				if (run == 2)
					from[LS_NT + 1] += from[LS_NT + 2];
				struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .lsel = LS_TO,
				                   .lib_from = from, .move_e = e };
				struct layers L = { { q25[0], 0, 4096, false, 0, 0 }, { q25[1], 0, 4096, false, 0, 0 },
				                    { q25[2], 0, 4096, false, 0, 0 }, { q25[3], 0, 4096, false, 0, 0 } };
				scene(&L, &f, &g, 1920, 1080, t, LS_NT, &s, th);
				for (unsigned c = 0; c < 3; c++) {
					unsigned gu, gv, lu, lv;
					lib_card_xy(&g, cov[c], LIB_CARD_GRID, &gu, &gv);
					lib_card_xy(&g, cov[c], LIB_CARD_LIFT, &lu, &lv);
					const struct ui_quad *aq = NULL;
					for (unsigned j = 0; j < L.img.n && !aq; j++)
						if ((L.img.q[j].u == gu && L.img.q[j].v == gv) || (L.img.q[j].u == lu && L.img.q[j].v == lv))
							aq = &L.img.q[j];
					/* at 260 ms the move is over: cover 0's row is above the window, not drawn */
					const bool gone = tm == 260 && c == 0;
					CHECK((aq != NULL) != gone, "lib scroll %d ms: cover %u's art %s", tm, cov[c],
					      gone ? "drawn above the window" : "not drawn");
					if (!aq)
						continue;
					if (!run)
						clip_bad += !aq->clip || aq->cy0 != win0 || aq->cy1 != win1;
					int r[4];
					float rgba[4];
					ui_quad_at(aq, L.img.e, r);
					ui_quad_rgba_at(aq, L.img.e, ui_list_v(&L.img), rgba);
					const double *e5 = v + 5 * c;
					const double d[4] = { r[0] - e5[0], r[1] - e5[0] - e5[2], r[2] - e5[1], r[3] - e5[1] - e5[3] };
					for (unsigned j = 0; j < 4; j++)
						pmax[run] = fmax(pmax[run], fabs(d[j]));
					if (!run)
						bmax = fmax(bmax, fabs((double)rgba[0] - e5[4]));
				}
				/* the ring: its corners in the image layer (tile 0, focus-coloured), the leftmost and topmost */
				int rl = INT_MAX, rt = INT_MAX;
				unsigned r0u, r0v;
				lib_tile_xy(&g, 0, &r0u, &r0v);
				for (unsigned j = 0; j < L.img.n; j++)
					if (!memcmp(L.img.q[j].rgba, focus, sizeof focus) && L.img.q[j].u >= r0u &&
					    L.img.q[j].u < r0u + g.tile && L.img.q[j].v >= r0v && L.img.q[j].v < r0v + g.tile) {
						int r[4];
						ui_quad_at(&L.img.q[j], L.img.e, r);
						rl = r[0] < rl ? r[0] : rl;
						rt = r[2] < rt ? r[2] : rt;
					}
				CHECK(rl != INT_MAX, "lib scroll %d ms: no ring", tm);
				rmax[run] = fmax(rmax[run], fmax(fabs(rl - v[15]), fabs(rt - v[16])));
			}
		}
		CHECK(rows == 27, "lib-scroll-1920.txt: %u steps (27)", rows);
		const char *mv = lst ? strstr(lst, "\nmove ") : NULL;
		int ntr = 0;
		CHECK(mv && sscanf(mv + 6, "%d", &ntr) == 1 && ntr == 6, "lib-scroll-1920.txt: %d transitions (6: the grid's "
		      "transform, the two covers' transform and filter, the ring's top)", ntr);
		CHECK(clip_bad == 0, "the Library's covers: %u art quads not clipped to the window %d..%d", clip_bad, win0, win1);
		/* the clip on the pixels: the image layer 100 ms into the move (cover 0 then crosses the window's top) drawn
		 * on black with an opaque white atlas; nothing outside the window, something inside; control clip-off: the
		 * same quads unclipped */
		unsigned out_px[2] = { 0 }, in_px = 0;
		{
			lib_retarget(&g, 1920, 1080, LS_NT, 0, LS_TO, false, 1.0f, from);
			struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .lsel = LS_TO, .lib_from = from,
			                   .move_e = move_factor(100) };
			struct layers L = { { q25[0], 0, 4096, false, 0, 0 }, { q25[1], 0, 4096, false, 0, 0 },
			                    { q25[2], 0, 4096, false, 0, 0 }, { q25[3], 0, 4096, false, 0, 0 } };
			scene(&L, &f, &g, 1920, 1080, t, LS_NT, &s, th);
			unsigned aw = 1, ah = 1;
			for (unsigned j = 0; j < L.img.n; j++) {
				const struct ui_quad *qq = &L.img.q[j];
				const unsigned ew = qq->u + (qq->tw ? qq->tw : (unsigned)qq->w) + 1,
				               eh = qq->v + (qq->th ? qq->th : (unsigned)qq->h) + 1;
				aw = ew > aw ? ew : aw;
				ah = eh > ah ? eh : ah;
			}
			uint8_t *white = malloc((size_t)aw * ah * 4);
			uint32_t *px = malloc((size_t)1920 * 1080 * 4);
			CHECK(white && px, "memory");
			if (white && px) {
				memset(white, 255, (size_t)aw * ah * 4);
				const struct ui_image wim = { white, aw, ah };
				/* the grid's quads alone (the clipped ones; the bar's and the hint's images are not the grid's) */
				static struct ui_quad gq[4096];
				struct ui_list G = { gq, 0, 4096, false, L.img.e, 0 };
				for (unsigned j = 0; j < L.img.n; j++)
					if (L.img.q[j].clip)
						G.q[G.n++] = L.img.q[j];
				CHECK(G.n > 0, "the Library's clip: no clipped quad");
				for (unsigned run = 0; run < 2; run++) {
					if (run)
						for (unsigned j = 0; j < G.n; j++)
							G.q[j].clip = false;
					for (size_t i = 0; i < (size_t)1920 * 1080; i++)
						px[i] = 0xff000000u;
					CHECK(!ui_reference_move(&G, NULL, &wim, 0x65010504u, px, 1920, 1080, 1920, NULL, NULL, 1, NULL),
					      "the clip's reference");
					for (unsigned y = 0; y < 1080; y++)
						for (unsigned x = 0; x < 1920; x++) {
							if (px[(size_t)y * 1920 + x] == 0xff000000u)
								continue;
							if ((int)y < win0 || (int)y >= win1)
								out_px[run]++;
							else if (!run && (int)y < win0 + 20)
								in_px++;
						}
				}
			}
			free(white);
			free(px);
		}
		CHECK(out_px[0] == 0 && in_px > 0, "the Library's clip: %u pixels drawn outside the window, %u in its top 20 "
		      "lines", out_px[0], in_px);
		/* tolerances: as section 24, the covers within the rest error plus the snapping's half pixel, the ring within
		 * the snapping's half pixel plus Edge's own wobble (its top and the grid's translate are two transitions:
		 * 248.985..249 painted, 0.016) and the brightness within 3e-4 */
		const double ls_p_tol = rest_err + 0.5 + 1e-3, LS_R_TOL = 0.5 + 0.02, LS_B_TOL = 3e-4;
		CHECK(pmax[0] <= ls_p_tol, "the Library's scroll against Edge: the covers within %.3f px (tolerance %.3f: %.3f "
		      "at rest + 0.5)", pmax[0], ls_p_tol, rest_err);
		CHECK(rmax[0] <= LS_R_TOL, "the Library's scroll against Edge: the ring within %.3f px (tolerance %.3f)", rmax[0],
		      LS_R_TOL);
		CHECK(bmax <= LS_B_TOL, "the Library's scroll against Edge: the brightness within %.5f (tolerance %.5f)", bmax,
		      LS_B_TOL);
		printf("lib scroll: %u steps against Edge; the covers within %.3f px (%.3f at rest), the ring within %.3f px, the "
		       "brightness within %.5f; clipped to %d..%d (%u pixels outside, %u in its top 20 lines)\n", rows, pmax[0],
		       rest_err, rmax[0], bmax, win0, win1, out_px[0], in_px);
		const int s60 = pmax[1] > ls_p_tol, s61 = rmax[2] > LS_R_TOL, s62 = out_px[1] > 0;
		printf("control scroll-off     %s (no scroll: the covers within %.1f px)\n", s60 ? "seen" : "NOT SEEN", pmax[1]);
		printf("control ring-scrolls   %s (the ring carried with the grid: within %.1f px)\n", s61 ? "seen" : "NOT SEEN",
		       rmax[2]);
		printf("control clip-off       %s (unclipped: %u pixels outside the window)\n", s62 ? "seen" : "NOT SEEN",
		       out_px[1]);
		seen += s60 + s61 + s62;
		free(lst);
	}

	/* 26. The mask of the Library grid's window (.gridwrap mask-image; ui.h ui_mask, ui_mask_at; shell/ui_move.frag) */
	{
		size_t len = 0;
		char *buf = read_text("shell/design/measure/mask-1920.png", &len), err[160] = "";
		struct png_image ref;
		if (!buf || png_decode(buf, len, &ref, err, sizeof err)) {
			fprintf(stderr, "[error] measure/mask-1920.png: %s\n", err);
			return 1;
		}
		free(buf);
		const unsigned W = 1920, H = 1080;
		CHECK(ref.w == W && ref.h == H, "mask-1920.png is 1920 x 1080");
		/* mask.html's two columns, 400 px wide from x 96 and 596, the window's whole height: opaque white and opaque
		 * #808080, here white quads over a 2 x 1 image of white and grey 128 (the colour's 128 / 255 exactly), clipped
		 * to the window and masked as library_scene() masks the grid. Runs: 0 ours; 1 control mask-off (no mask);
		 * 2 control fade-wrong (the top fade 24 px, not 20) */
		static const uint8_t two[8] = { 255, 255, 255, 255, 128, 128, 128, 255 };
		const struct ui_image tim = { (uint8_t *)two, 2, 1 };
		uint32_t *o = malloc((size_t)W * H * 4);
		bool *sk = calloc((size_t)W * H, 1);
		CHECK(o && sk, "memory");
		unsigned bad[3] = { 0 }, judged = 0, skipped = 0, tie_px = 0;
		for (unsigned run = 0; o && sk && run < 3; run++) {
			struct ui_quad mq[2];
			struct ui_list M = { mq, 0, 2, false, 0, 0 };
			for (unsigned c = 0; c < 2; c++)
				ui_push(&M, (struct ui_quad){ .x = 96 + 500 * (int)c, .y = GRID_WIN_Y, .w = 400, .h = GRID_WIN_H,
				                              .u = c, .v = 0, .solid = true, .rgba = { 1, 1, 1, 1 } });
			ui_clip(&M, 0, GRID_WIN_Y, GRID_WIN_Y + GRID_WIN_H);
			if (run != 1)
				ui_mask(&M, 0, GRID_WIN_Y, run == 2 ? 24 : GRID_FADE_TOP, GRID_WIN_Y + GRID_WIN_H, GRID_FADE_FOOT);
			for (size_t i = 0; i < (size_t)W * H; i++)
				o[i] = 0xFF000000u;
			memset(sk, 0, (size_t)W * H);
			CHECK(!ui_reference_move(&M, NULL, &tim, 0x65010504u, o, W, H, W, NULL, NULL, 1, sk), "the mask's reference");
			for (size_t i = 0; i < (size_t)W * H; i++) {
				if (sk[i]) {
					skipped += !run;
					continue;
				}
				uint8_t px[4];
				ui_unpack_bgra(o[i], px);
				const uint8_t *e = ref.rgba + i * 4;
				if (px[0] == e[0] && px[1] == e[1] && px[2] == e[2]) {
					judged += !run;
					continue;
				}
				/* Edge's mask byte is one off round(m 255) on a few lines where m 255 lies 1/16 from a tie (its
				 * gradient's evaluation is not exact there: 783, 791, 799 at 162.5625, 145.5625, 128.5625, one
				 * below; the same fraction on 775 and 807 matches): there one level either way is accepted */
				const double cy = (double)(i / W) + 0.5;
				const double v = fmin(1.0, fmax(0.0, fmin((cy - GRID_WIN_Y) / GRID_FADE_TOP,
				                                          (GRID_WIN_Y + GRID_WIN_H - cy) / GRID_FADE_FOOT))) * 255.0;
				const bool by_tie = fabs(v - floor(v) - 0.5) <= 1.0 / 16 + 1e-9 &&
				                    abs(px[0] - e[0]) <= 1 && abs(px[1] - e[1]) <= 1 && abs(px[2] - e[2]) <= 1;
				if (by_tie) {
					tie_px += !run;
					judged += !run;
					continue;
				}
				bad[run]++;
				judged += !run;
			}
		}
		/* control unrounded: the mask unrounded (grey = round(128 m) at each line's centre, the white column as m 255
		 * rounds once anyway) against Edge's grey column, which rounds the mask to 8 bits first */
		unsigned unr = 0;
		for (unsigned y = GRID_WIN_Y; y < GRID_WIN_Y + GRID_WIN_H; y++) {
			const double c = y + 0.5, mt = (c - GRID_WIN_Y) / GRID_FADE_TOP,
			             mb = (GRID_WIN_Y + GRID_WIN_H - c) / GRID_FADE_FOOT;
			const double m = fmin(1.0, fmin(mt, mb));
			unr += (int)floor(128.0 * m + 0.5) != ref.rgba[((size_t)y * W + 796) * 4];
		}
		free(o);
		free(sk);
		png_free(&ref);
		CHECK(bad[0] == 0 && judged > 0, "the grid's mask against Edge: %u of %u pixels differ", bad[0], judged);
		CHECK(tie_px <= 3 * 800, "the grid's mask against Edge: %u pixels one level off by a tie (3 lines seen)", tie_px);
		CHECK(skipped == 0, "the grid's mask: %u pixels near a rounding tie at 1080 lines (none expected)", skipped);

		/* in the Library at rest: every quad clipped to the window is masked by it (the grid's), no other quad is,
		 * and its vertices carry the mask (ui_vertices_move); control mask-unset: the same count with the mask left
		 * off the first clipped quad */
		struct title t[8];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < 8; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			t[i].tile = i % 2 ? -1 : (int)(LIB_TILE_COVER + i);     /* covers and empty covers with their names */
		}
		const struct lib_geom g = lib_geom_for(1080);
		static struct ui_quad q26[4][4096];
		struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .lsel = 1 };
		struct layers L = { { q26[0], 0, 4096, false, 0, 0 }, { q26[1], 0, 4096, false, 0, 0 },
		                    { q26[2], 0, 4096, false, 0, 0 }, { q26[3], 0, 4096, false, 0, 0 } };
		scene(&L, &f, &g, 1920, 1080, t, 8, &s, &ui_themes[UI_AURORA]);
		struct ui_list *ls[3] = { &L.under, &L.img, &L.over };
		unsigned mbad[2] = { 0 }, nclip = 0, vbad = 0;
		static struct ui_mvtx mv26[4096 * 6];
		for (unsigned run = 0; run < 2; run++)
			for (unsigned k = 0; k < 3; k++) {
				bool first = run == 1;
				for (unsigned j = 0; j < ls[k]->n; j++) {
					struct ui_quad q = ls[k]->q[j];
					if (q.clip && first) {
						q.mk = false;
						first = false;
					}
					const bool ok = q.clip ? q.mk && q.mt0 == GRID_WIN_Y && q.mti == 1.0f / GRID_FADE_TOP &&
					                         q.mb1 == GRID_WIN_Y + GRID_WIN_H && q.mbi == 1.0f / GRID_FADE_FOOT
					                       : !q.mk;
					mbad[run] += !ok;
					nclip += !run && q.clip;
				}
				if (!run) {
					const unsigned nv = ui_vertices_move(ls[k], 4096, 4096, mv26, 0, 0);
					for (unsigned j = 0; j < nv; j++) {
						const struct ui_quad *q = &ls[k]->q[j / 6];
						const float *m = mv26[j].mask;
						vbad += q->mk ? m[0] != q->mt0 || m[1] != q->mti || m[2] != q->mb1 || m[3] != q->mbi
						              : m[0] > -16384.0f || m[2] < 16384.0f;
					}
				}
			}
		CHECK(nclip > 0 && mbad[0] == 0, "the Library: %u of its quads masked wrongly (%u clipped)", mbad[0], nclip);
		CHECK(vbad == 0, "the Library: %u move vertices with a wrong mask", vbad);
		printf("grid mask: %u pixels against Edge (mask-1920.png), %u differ, %u one level off 1/16 from a tie, %u "
		       "skipped; the Library's %u clipped quads all masked\n", judged, bad[0], tie_px, skipped, nclip);
		const int s63 = bad[1] > 0, s64 = bad[2] > 0, s65 = unr > 0, s66 = mbad[1] > 0;
		printf("control mask-off       %s (no mask: %u pixels differ)\n", s63 ? "seen" : "NOT SEEN", bad[1]);
		printf("control fade-wrong     %s (a 24 px top fade: %u pixels differ)\n", s64 ? "seen" : "NOT SEEN", bad[2]);
		printf("control unrounded      %s (the mask not rounded to 8 bits: %u grey lines differ)\n",
		       s65 ? "seen" : "NOT SEEN", unr);
		printf("control mask-unset     %s (a clipped quad without the mask: %u counted)\n", s66 ? "seen" : "NOT SEEN",
		       mbad[1]);
		seen += s63 + s64 + s65 + s66;
	}

	/* 27. The change of screens (move.h view_factor; home.h view_mark; ui.h ui_view, ui_list_v, ui_quad_rgba_at's v,
	 * ui_vertices_move's view, ui_move_ubo_make; shell/ui_move.vert) */
	{
		char *vt = read_text("shell/design/measure/view-1920.txt", NULL);
		CHECK(vt != NULL, "no shell/design/measure/view-1920.txt (measure.ps1 -Script view.mjs)");
		/* the curve: each step of Home to Library and Library to Settings, the view shown against view_factor.
		 * Runs: 0 ours; 1 control view-ms-off (the move's 260 ms, not 220); 2 control no-fade (opaque at once) */
		double cmax[3] = { 0 };
		unsigned rows = 0, vis_bad = 0;
		for (const char *p = vt ? vt : ""; (p = strstr(p, "\nt ")); p++) {
			char tag[8], vis[3][16];
			int tm;
			double op[3];
			if (sscanf(p + 3, "%7s %d %lf %15s %lf %15s %lf %15s", tag, &tm, &op[0], vis[0], &op[1], vis[1], &op[2],
			           vis[2]) != 8)
				break;
			const int in = !strcmp(tag, "lib") ? 1 : !strcmp(tag, "set") ? 2 : -1;
			CHECK(in > 0, "view-1920.txt: a change \"%s\"", tag);
			if (in < 0)
				break;
			rows++;
			for (int k = 0; k < 3; k++)     /* the view shown visible, the others (the one left too) hidden at once */
				vis_bad += strcmp(vis[k], k == in ? "visible" : "hidden") != 0;
			const double got[3] = { view_factor(tm), move_factor(tm), 1.0 };
			for (unsigned run = 0; run < 3; run++)
				cmax[run] = fmax(cmax[run], fabs(got[run] - op[in]));
		}
		free(vt);
		CHECK(rows == 46 && vis_bad == 0, "view-1920.txt: %u steps (46), %u views not as shown / hidden", rows, vis_bad);
		CHECK(cmax[0] <= VIEW_EDGE_TOL, "the change of screens: the opacity within %.7f of Edge's (tolerance %.7f)",
		      cmax[0], VIEW_EDGE_TOL);
		/* the quads: in each section, at the start of its fade (v 0) and halfway, the view's quads marked and the
		 * wordmark's and the bar's not (all above the view's first line), their alpha times v and the others' kept,
		 * their move vertices carrying the mark and the uniform buffer v. Run 1: control bar-fades (the bar marked
		 * with the view) */
		const struct lib_geom g = lib_geom_for(1080);
		enum { VW_NT = 13 };
		struct title t[VW_NT];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < VW_NT; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		static struct settings S27;     /* Settings with its rows (facts by hand, a pad) */
		const struct sys_facts f27 = { .conn = "DP-1", .mode_w = 1920, .mode_h = 1080, .mode_hz = 60.0, .pad = "A pad" };
		settings_build(&f27, &S27);
		static struct ui_quad q27[3][4096];
		static struct ui_mvtx mv27[4096 * 6];
		unsigned split_bad[2] = { 0 }, abad = 0, vxbad = 0, nview[SEC_N] = { 0 }, nkept[SEC_N] = { 0 };
		int kept_foot = 0, view_top = 1080;
		for (unsigned run = 0; run < 2; run++)
			for (unsigned sec = 0; sec < SEC_N; sec++)
				for (unsigned half = 0; half < 2; half++) {
					struct state s = { .marked = -1, .sec = (enum ui_sec)sec, .zone = ZONE_CONTENT, .move_e = 1.0f,
					                   .set = &S27, .view_in = true, .view_v = half ? view_factor(60) : 0.0f };
					struct layers L = { { q27[0], 0, 4096, false, 0, 0 }, { q27[1], 0, 4096, false, 0, 0 },
					                    { q27[2], 0, 4096, false, 0, 0 }, { 0 } };
					scene(&L, &f, &g, 1920, 1080, t, VW_NT, &s, th);
					struct ui_list *ls[3] = { &L.under, &L.img, &L.over };
					unsigned nv = 0, nk = 0;
					int foot = 0, top = 1080;
					for (unsigned k = 0; k < 3; k++) {
						if (run == 1)
							ui_view(ls[k], 0);
						const float v = ui_list_v(ls[k]);
						CHECK(v == s.view_v, "the lists' v (%f) is the state's (%f)", (double)v, (double)s.view_v);
						for (unsigned j = 0; j < ls[k]->n; j++) {
							const struct ui_quad *q = &ls[k]->q[j];
							if (q->vw) {
								nv++;
								top = q->y < top ? q->y : top;
							} else {
								nk++;
								foot = q->y + q->h > foot ? q->y + q->h : foot;
							}
							float c[4];
							ui_quad_rgba_at(q, ls[k]->e, v, c);
							abad += run == 0 && c[3] != (q->vw ? q->rgba[3] * v : q->rgba[3]);
						}
						if (run == 0) {
							const unsigned n = ui_vertices_move(ls[k], 1024, 1024, mv27, 0, 0);
							for (unsigned j = 0; j < n; j++)
								vxbad += mv27[j].view != (ls[k]->q[j / 6].vw ? 1.0f : 0.0f);
							struct ui_move_ubo u;
							ui_move_ubo_make(&u, 1920, 1080, ls[k]->e, v);
							vxbad += u.res[3] != s.view_v;
						}
					}
					split_bad[run] += !nv || !nk || foot > top;
					if (run == 0) {
						nview[sec] = nv;
						nkept[sec] = nk;
						kept_foot = foot > kept_foot ? foot : kept_foot;
						view_top = top < view_top ? top : view_top;
					}
				}
		/* at rest (view_in false) the view is opaque whatever view_v holds */
		{
			struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .move_e = 1.0f, .view_v = 0.25f };
			struct layers L = { { q27[0], 0, 4096, false, 0, 0 }, { q27[1], 0, 4096, false, 0, 0 },
			                    { q27[2], 0, 4096, false, 0, 0 }, { 0 } };
			scene(&L, &f, &g, 1920, 1080, t, VW_NT, &s, th);
			CHECK(ui_list_v(&L.under) == 1.0f && ui_list_v(&L.img) == 1.0f && ui_list_v(&L.over) == 1.0f,
			      "at rest the view's factor is 1");
		}
		CHECK(split_bad[0] == 0, "the change of screens: %u scenes with the view and the bar not apart", split_bad[0]);
		CHECK(abad == 0 && vxbad == 0, "the change of screens: %u alphas, %u vertices / buffers wrong", abad, vxbad);
		printf("view: %u steps against Edge, the opacity within %.7f (tolerance %.7f); the view shown visible and the "
		       "one left hidden at once; quads of the view %u / %u / %u (Home / Library / Settings), kept %u / %u / %u, "
		       "the kept down to line %d, the view from line %d\n", rows, cmax[0], VIEW_EDGE_TOL, nview[0], nview[1],
		       nview[2], nkept[0], nkept[1], nkept[2], kept_foot, view_top);
		const int s67 = cmax[1] > VIEW_EDGE_TOL, s68 = cmax[2] > VIEW_EDGE_TOL, s69 = split_bad[1] > 0;
		printf("control view-ms-off    %s (the move's 260 ms: within %.4f of Edge's)\n", s67 ? "seen" : "NOT SEEN",
		       cmax[1]);
		printf("control no-fade        %s (opaque at once: within %.4f of Edge's)\n", s68 ? "seen" : "NOT SEEN",
		       cmax[2]);
		printf("control bar-fades      %s (the bar faded with the view: %u scenes)\n", s69 ? "seen" : "NOT SEEN",
		       split_bad[1]);
		seen += s67 + s68 + s69;
	}

	/* 28. The title page's opening and closing (move.h view_factor, rise_factor; home.h page_scene's rise, view_mark on
	 * the page, bar_draw's view_tabs; ui.h ui_move_quads, ui_move_snap) */
	{
		char *pt = read_text("shell/design/measure/page-1920.txt", NULL);
		CHECK(pt != NULL, "no shell/design/measure/page-1920.txt (measure.ps1 -Script page.mjs)");
		/* the curves, each step against Edge: opening, the page's opacity (view_factor) and each .rise's translation
		 * (RISE_PX (1 - rise_factor)), the Library and the tabs hidden at once; closing, the Library's and the tabs'
		 * opacity, the page hidden at once. Opacity runs: 0 ours; 1 control tabs-at-once (the tabs opaque at once on
		 * closing). Rise runs: 0 ours; 1 control rise-no-delay (no 100 ms delay); 2 control rise-ms-off (the move's
		 * 260 ms) */
		double omax[2] = { 0 }, rmax[3] = { 0 };
		unsigned rows[2] = { 0 }, vis_bad = 0;
		for (const char *p = pt ? pt : ""; (p = strstr(p, "\nt ")); p++) {
			char tag[8], vis[3][16];
			int tm;
			double op[3], ty[3], top[3];
			if (sscanf(p + 3, "%7s %d lib %lf %15s title %lf %15s tabs %lf %15s rise tp-logo %lf %lf tp-facts %lf %lf "
			           "tp-acts %lf %lf", tag, &tm, &op[0], vis[0], &op[1], vis[1], &op[2], vis[2], &ty[0], &top[0],
			           &ty[1], &top[1], &ty[2], &top[2]) != 14)
				break;
			const int open = !strcmp(tag, "open") ? 1 : !strcmp(tag, "close") ? 0 : -1;
			CHECK(open >= 0, "page-1920.txt: a change \"%s\"", tag);
			if (open < 0)
				break;
			rows[open]++;
			vis_bad += strcmp(vis[0], open ? "hidden" : "visible") != 0;     /* the Library */
			vis_bad += strcmp(vis[1], open ? "visible" : "hidden") != 0;     /* the page */
			vis_bad += strcmp(vis[2], open ? "hidden" : "visible") != 0;     /* the tabs */
			const double v = view_factor(tm);
			if (open) {
				omax[0] = fmax(omax[0], fabs(v - op[1]));
				omax[1] = fmax(omax[1], fabs(v - op[1]));
				const double got[3] = { RISE_PX * (1.0 - rise_factor(tm)), RISE_PX * (1.0 - move_ease(tm / RISE_MS)),
				                        RISE_PX * (1.0 - move_ease((tm - RISE_DELAY_MS) / MOVE_MS)) };
				for (unsigned run = 0; run < 3; run++)
					for (unsigned k = 0; k < 3; k++)
						rmax[run] = fmax(rmax[run], fabs(got[run] - ty[k]));
			} else {
				omax[0] = fmax(omax[0], fmax(fabs(v - op[0]), fabs(v - op[2])));
				omax[1] = fmax(omax[1], fmax(fabs(v - op[0]), fabs(1.0 - op[2])));
			}
		}
		free(pt);
		CHECK(rows[1] == 47 && rows[0] == 23 && vis_bad == 0,
		      "page-1920.txt: %u opening steps (47), %u closing (23), %u not as shown / hidden", rows[1], rows[0], vis_bad);
		CHECK(omax[0] <= VIEW_EDGE_TOL, "the page's change: the opacity within %.7f of Edge's (tolerance %.7f)",
		      omax[0], VIEW_EDGE_TOL);
		CHECK(rmax[0] <= RISE_EDGE_TOL, "the page's rise: within %.7f px of Edge's (tolerance %.7f)", rmax[0],
		      RISE_EDGE_TOL);
		/* the quads, opening, at four times: every quad of the page marked with the view (the wordmark's and the status
		 * pill's not); the logo's, the facts' and the action row's, and only theirs, risen: each at its place plus
		 * RISE_PX (1 - e) within half a pixel on whole pixels, x kept, its move vertices from RISE_PX lower, the lists'
		 * e the state's. Run 1: control all-rise (every quad of the page risen, the crumb and the hints too) */
		const struct lib_geom g = lib_geom_for(1080);
		enum { PG_NT = 3 };
		struct title t[PG_NT];
		memset(t, 0, sizeof t);
		for (unsigned i = 0; i < PG_NT; i++) {
			snprintf(t[i].name, sizeof t[i].name, "Title %u", i);
			snprintf(t[i].facts, sizeof t[i].facts, "Sample title");
			t[i].tile = (int)(LIB_TILE_COVER + i);
		}
		const struct ui_theme *th = &ui_themes[UI_AURORA];
		static struct ui_quad q28[3][4096];
		static struct ui_mvtx mv28[4096 * 6];
		const double times[4] = { 0, 110, 200, 400 };
		unsigned rbad[2] = { 0 }, nrise[3] = { 0 }, nview = 0, nkept = 0, vxbad = 0, ebad = 0;
		double dmax = 0;
		for (unsigned run = 0; run < 2; run++)
			for (unsigned ti = 0; ti < 4; ti++) {
				struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .move_e = 1.0f, .page = true, .page_f = 1, .page_o = 1,
				                   .view_in = true, .view_v = view_factor(times[ti]), .rise_in = true,
				                   .rise_e = rise_factor(times[ti]) };
				struct layers L = { { q28[0], 0, 4096, false, 0, 0 }, { q28[1], 0, 4096, false, 0, 0 },
				                    { q28[2], 0, 4096, false, 0, 0 }, { 0 } };
				scene(&L, &f, &g, 1920, 1080, t, PG_NT, &s, th);
				struct ui_list *ls[3] = { &L.under, &L.img, &L.over };
				for (unsigned k = 0; k < 3; k++) {
					ebad += ls[k]->e != s.rise_e;
					if (run == 1) {
						const struct ui_mbox rb = { 0, (float)RISE_PX, 0, 0, 0, 0, 0, 0 };
						unsigned first = 0;
						while (first < ls[k]->n && !ls[k]->q[first].vw)
							first++;
						ui_move_quads(ls[k], first, &rb, UI_ANCHOR_LOW, UI_ANCHOR_LOW);
					}
					for (unsigned j = 0; j < ls[k]->n; j++) {
						const struct ui_quad *q = &ls[k]->q[j];
						/* the rise's rows at rest: the logo box's top (300) to the round button's label under it
						 * (.tp-b: 72 + gap 10 + a Label line from 640, foot 758); the crumb above, the hints below */
						const bool band = q->y >= 290 && q->y + q->h <= 770;
						rbad[run] += q->mv != (q->vw && band);
						if (run == 1)
							continue;
						if (q->vw)
							nview += ti == 0;
						else
							nkept += ti == 0;
						if (!q->mv)
							continue;
						nrise[k] += ti == 0;
						const int y = ui_move_snap(q->fa[2], (float)q->ta[2], ls[k]->e) + (q->y - q->ta[2]);
						const int x = ui_move_snap(q->fa[0], (float)q->ta[0], ls[k]->e) + (q->x - q->ta[0]);
						const double want = RISE_PX * (1.0 - (double)s.rise_e);
						dmax = fmax(dmax, fabs((double)(y - q->y) - want));
						rbad[0] += x != q->x;
					}
					if (run == 0) {
						const unsigned n = ui_vertices_move(ls[k], 1024, 1024, mv28, 0, 0);
						for (unsigned j = 0; j < n; j++)
							vxbad += mv28[j].fy - mv28[j].ty != (ls[k]->q[j / 6].mv ? (float)RISE_PX : 0.0f) ||
							         mv28[j].view != (ls[k]->q[j / 6].vw ? 1.0f : 0.0f);
					}
				}
			}
		CHECK(rbad[0] == 0 && ebad == 0 && vxbad == 0 && dmax <= 0.5 && nrise[0] && nrise[1] && nrise[2],
		      "the page's rise: %u quads risen wrong, %u lists' e, %u vertices, %.4f px off (0.5), risen %u / %u / %u",
		      rbad[0], ebad, vxbad, dmax, nrise[0], nrise[1], nrise[2]);
		/* closing: the tabs' quads (the bar's glass, the current tab, the names) marked with the view, the wordmark's
		 * and the status pill's not. Run 1: control tabs-unmarked (view_tabs not set) */
		unsigned ntabs[2] = { 0 }, tbad = 0;
		char stt[64];
		for (unsigned run = 0; run < 2; run++) {
			struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .move_e = 1.0f, .view_in = true,
			                   .view_v = view_factor(60), .view_tabs = run == 0 };
			status_text(&s, stt, sizeof stt);
			const struct bar_pos bp = bar_pos(&f, stt);
			struct layers L = { { q28[0], 0, 4096, false, 0, 0 }, { q28[1], 0, 4096, false, 0, 0 },
			                    { q28[2], 0, 4096, false, 0, 0 }, { 0 } };
			scene(&L, &f, &g, 1920, 1080, t, PG_NT, &s, th);
			struct ui_list *ls[3] = { &L.under, &L.img, &L.over };
			for (unsigned k = 0; k < 3; k++)
				for (unsigned j = 0; j < ls[k]->n; j++) {
					const struct ui_quad *q = &ls[k]->q[j];
					if (q->y >= 150)
						continue;
					const bool in_bar = q->x >= UI_BAR_X && q->x + q->w <= UI_BAR_X + bp.bar_w;
					ntabs[run] += q->vw;
					tbad += run == 0 && q->vw != in_bar;
				}
		}
		CHECK(ntabs[0] > 0 && tbad == 0, "closing the page: %u tab quads faded, %u quads at the top marked wrong",
		      ntabs[0], tbad);
		printf("page: %u + %u steps against Edge, the opacity within %.7f (tolerance %.7f), the rise within %.7f px "
		       "(tolerance %.7f); the Library and the tabs hidden at once opening, the page closing; quads of the page "
		       "%u, kept %u, risen %u / %u / %u (under / img / over), on whole pixels within %.4f px of the rise; "
		       "closing, %u tab quads faded in\n", rows[1], rows[0], omax[0], VIEW_EDGE_TOL, rmax[0], RISE_EDGE_TOL,
		       nview, nkept, nrise[0], nrise[1], nrise[2], dmax, ntabs[0]);
		const int s70 = rmax[1] > RISE_EDGE_TOL, s71 = rmax[2] > RISE_EDGE_TOL, s72 = omax[1] > VIEW_EDGE_TOL,
		          s73 = rbad[1] > 0, s74 = ntabs[1] == 0;
		printf("control rise-no-delay  %s (no 100 ms delay: within %.4f px of Edge's)\n", s70 ? "seen" : "NOT SEEN",
		       rmax[1]);
		printf("control rise-ms-off    %s (the move's 260 ms: within %.4f px of Edge's)\n", s71 ? "seen" : "NOT SEEN",
		       rmax[2]);
		printf("control tabs-at-once   %s (the tabs opaque at once: within %.4f of Edge's)\n", s72 ? "seen" : "NOT SEEN",
		       omax[1]);
		printf("control all-rise       %s (the crumb and the hints risen too: %u quads)\n", s73 ? "seen" : "NOT SEEN",
		       rbad[1]);
		printf("control tabs-unmarked  %s (view_tabs unset: %u tab quads faded)\n", s74 ? "seen" : "NOT SEEN",
		       ntabs[1]);
		seen += s70 + s71 + s72 + s73 + s74;
		/* the frame's data (ui.h UI_SLOT_BYTES, ui_frame_bytes): the title page with art (its .pscrim, the largest
		 * frame) at 1920 x 1080, 2560 x 1080 (the board's) and 3840 x 2160 within the slot's data half. Run 1: control
		 * slot-1mib (the 1 MiB slot before, which failed the page's first frame on the board) */
		unsigned long fbytes[3] = { 0 };
		const unsigned fsz[3][2] = { { 1920, 1080 }, { 2560, 1080 }, { 3840, 2160 } };
		for (unsigned i = 0; i < 3; i++) {
			const struct lib_geom gg = lib_geom_for(fsz[i][1]);
			static struct ui_quad q29[4][4096];
			struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .move_e = 1.0f, .page = true, .page_f = 1, .page_o = 1,
			                   .view_in = true, .view_v = 0.5f, .rise_in = true, .rise_e = 0.5f, .back_n = 1,
			                   .back_a = { 2048 } };
			struct layers L = { { q29[0], 0, 4096, false, 0, 0 }, { q29[1], 0, 4096, false, 0, 0 },
			                    { q29[2], 0, 4096, false, 0, 0 }, { q29[3], 0, 4096, false, 0, 0 } };
			scene(&L, &f, &gg, fsz[i][0], fsz[i][1], t, PG_NT, &s, th);
			CHECK(!L.under.overflow && !L.img.overflow && !L.over.overflow && !L.back.overflow,
			      "the page at %ux%u: a layer full", fsz[i][0], fsz[i][1]);
			const unsigned nm[4] = { L.under.n, L.img.n, L.over.n, 0 };
			fbytes[i] = ui_frame_bytes(nm, L.back.n);
		}
		const unsigned long fmax = fbytes[0] > fbytes[1] ? (fbytes[0] > fbytes[2] ? fbytes[0] : fbytes[2])
		                                                 : (fbytes[1] > fbytes[2] ? fbytes[1] : fbytes[2]);
		CHECK(fmax <= UI_SLOT_BYTES / 2u, "the title page's frame: %lu bytes of data, the slot holds %u", fmax,
		      UI_SLOT_BYTES / 2u);
		printf("frame data: the title page %lu / %lu / %lu bytes (1920 x 1080, 2560 x 1080, 3840 x 2160) of %u\n",
		       fbytes[0], fbytes[1], fbytes[2], UI_SLOT_BYTES / 2u);
		const int s75 = fbytes[1] > (1u << 20) / 2u;
		printf("control slot-1mib      %s (the 1 MiB slot: the page at 2560 x 1080 needs %lu of %u)\n",
		       s75 ? "seen" : "NOT SEEN", fbytes[1], (1u << 20) / 2u);
		seen += s75;
	}

	/* 29. The backdrop under the title page (backdrop.h back_look_page, back_sweep; home.h scene_ui; shafts.h) */
	{
		char *home = read_text("shell/design/home.html", NULL);
		CHECK(home != NULL, "no shell/design/home.html");
		char want[3][160];
		const struct back_look *hl = &back_look_aurora, *pl = &back_page_aurora;
		snprintf(want[0], sizeof want[0], "[data-palette=\"aurora\"] { --page-filter: blur(%gpx) brightness(%g) "
		         "saturate(%g) hue-rotate(%gdeg); }", pl->blur, pl->bright, pl->sat, pl->hue_deg);
		snprintf(want[1], sizeof want[1], ".bg img { transition: opacity %ums var(--ease), filter %ums var(--ease); }",
		         BACK_PAGE_ART_MS, BACK_PAGE_MS);
		snprintf(want[2], sizeof want[2], ".scrim, #shafts { transition: opacity %ums var(--ease); }", BACK_PAGE_MS);
		for (unsigned i = 0; i < 2; i++) {      /* "brightness(.9)": CSS's leading zero left out */
			char *z = strstr(want[0], "(0.");
			if (z)
				memmove(z + 1, z + 2, strlen(z + 2) + 1);
		}
		int text_bad = 0;
		for (unsigned i = 0; i < 3; i++)
			text_bad += !home || !strstr(home, want[i]);
		CHECK(!text_bad && pl->opacity == 1 && home && strstr(home, "body.page .bg img.on { opacity: 1; }") &&
		      strstr(home, "body.page .scrim { opacity: 0; }") &&
		      strstr(home, ".pscrim { position: fixed; inset: 0; pointer-events: none; opacity: 0; transition: opacity 420ms"),
		      "back_page_aurora or BACK_PAGE_MS: %d of home.html's rules differ (%s)", text_bad, want[0]);
		free(home);
		/* each step against Edge: runs 0 ours; 1 control art-ms-off (the art's opacity over 420 ms); 2 control
		 * scrim-stays (.scrim at 1); 3 control shafts-of-shafts (the page's #shafts .3 of .9) */
		char *pt = read_text("shell/design/measure/page-back-1920.txt", NULL);
		CHECK(pt != NULL, "no shell/design/measure/page-back-1920.txt (measure.ps1 -Script page-back.mjs)");
		double emax[4] = { 0 };
		unsigned rows[2] = { 0 };
		double mid[2][7], at200[7];
		int have_mid = 0;
		for (const char *q = pt ? pt : ""; (q = strstr(q, "\nt ")); q++) {
			char tag[12];
			int tm;
			double m[9];
			if (sscanf(q + 3, "%11s %d img %lf filter blur(%lfpx) brightness(%lf) saturate(%lf) hue-rotate(%lfdeg) scrim %lf "
			           "shafts %lf pscrim %lf", tag, &tm, &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7]) != 10)
				break;
			if (!strcmp(tag, "open2") && tm == 200)
				memcpy(at200, m, sizeof at200), have_mid |= 1;
			if (!strcmp(tag, "midclose") && tm == 0)
				memcpy(mid[0], m, sizeof mid[0]), have_mid |= 2;
			const int open = !strcmp(tag, "open") ? 1 : !strcmp(tag, "close") ? 0 : -1;
			if (open < 0)
				continue;
			rows[open]++;
			struct back_sweep sw;
			back_sweep_go(&sw, open, 0, open ? 0.0f : 1.0f, open ? 0.0f : 1.0f, false);
			float f, o;
			back_sweep_at(&sw, tm, &f, &o);
			for (unsigned run = 0; run < 4; run++) {
				float oo = o;
				if (run == 1)
					oo = (float)(open ? back_ease(tm / (double)BACK_PAGE_MS) : 1 - back_ease(tm / (double)BACK_PAGE_MS));
				struct back_look lk;
				back_look_page(hl, pl, f, oo, &lk);
				const double scrim = run == 2 ? 1.0 : 1.0 - lk.scrim_off;
				const double sh = run == 3 ? SHAFTS_OPACITY * (1 + (SHAFTS_PAGE - 1) * f) : shafts_opacity(f, 0);
				/* each number over its range (the factor's error) */
				const double d[8] = { (lk.opacity - m[0]) / (pl->opacity - hl->opacity), (lk.blur - m[1]) / hl->blur,
				                      (lk.bright - m[2]) / (pl->bright - hl->bright), (lk.sat - m[3]) / (pl->sat - hl->sat),
				                      (lk.hue_deg - m[4]) / hl->hue_deg, scrim - m[5],
				                      (sh - m[6]) / (SHAFTS_OPACITY - SHAFTS_PAGE), (double)f - m[7] };
				for (unsigned k = 0; k < 8; k++)
					emax[run] = fmax(emax[run], fabs(d[k]));
			}
		}
		free(pt);
		CHECK(rows[1] == 53 && rows[0] == 53, "page-back-1920.txt: %u opening steps (53), %u closing (53)", rows[1], rows[0]);
		CHECK(emax[0] <= SWEEP_EDGE_TOL, "the page's backdrop: within %.7f of Edge's (tolerance %.7f)", emax[0],
		      SWEEP_EDGE_TOL);
		/* a close from the middle starts where the open stood (Edge's 200 ms into the open = the close's first step);
		 * ours from the factors as they stand */
		bool mid_ok = have_mid == 3;
		for (unsigned k = 0; mid_ok && k < 7; k++)
			mid_ok = mid[0][k] == at200[k];
		{
			struct back_sweep sw;
			float f1, o1, f2, o2;
			back_sweep_go(&sw, true, 0, 0.0f, 0.0f, false);
			back_sweep_at(&sw, 200, &f1, &o1);
			back_sweep_go(&sw, false, 200, f1, o1, false);
			back_sweep_at(&sw, 200, &f2, &o2);
			mid_ok &= f1 == f2 && o1 == o2;
			back_sweep_at(&sw, 200 + BACK_PAGE_ART_MS, &f2, &o2);
			mid_ok &= f2 == 0 && o2 == 0 && back_sweep_done(&sw, 200 + BACK_PAGE_ART_MS);
			back_sweep_go(&sw, true, 0, 0.0f, 0.0f, true);      /* --no-move: the end at once */
			back_sweep_at(&sw, 0, &f2, &o2);
			mid_ok &= f2 == 1 && o2 == 1;
		}
		CHECK(mid_ok, "the page's backdrop: a close from the middle does not start where the open stood");
		/* the pictures, on a small screen (192 x 108: the deviation 0.8 px there, the same code): f = o = 0 is the
		 * Home's look, picture for picture; f = o = 1 the frame's centre at brightness .9 with .depth, no .scrim,
		 * within one level of the formula */
		const unsigned PW = 192, PH = 108;
		struct back_geom g0, g1, gh;
		struct back_look l0, l1;
		back_look_page(hl, pl, 0, 0, &l0);
		back_look_page(hl, pl, 1, 1, &l1);
		int pic_bad = back_geom_of(&g0, PW, PH, &l0) || back_geom_of(&g1, PW, PH, &l1) || back_geom_of(&gh, PW, PH, hl);
		uint8_t *fr = malloc(back_frame_bytes(PW, PH)), *a = malloc((size_t)PW * PH * 4), *b = malloc((size_t)PW * PH * 4);
		unsigned home_diff = 0, page_off = 0;
		if (!pic_bad && fr && a && b) {
			for (unsigned i = 0; i < g1.fw * g1.fh; i++) {
				fr[i * 4 + 0] = (uint8_t)(i * 7);
				fr[i * 4 + 1] = (uint8_t)(i * 13 + (i / g1.fw) * 5);
				fr[i * 4 + 2] = (uint8_t)((i / g1.fw) * 3);
				fr[i * 4 + 3] = 255;
			}
			pic_bad |= back_blur_ref(fr, &g0, &l0, a) || back_blur_ref(fr, &gh, hl, b);
			home_diff = (unsigned)(memcmp(a, b, (size_t)PW * PH * 4) != 0);
			pic_bad |= back_blur_ref(fr, &g1, &l1, a);
			pic_bad |= g1.step != 1 || g1.r != 0;
			for (unsigned y = 0; y < PH; y++) {
				const double ty = (y + 0.5) / PH;
				double da, dc[3];
				const uint32_t wc = ty < 0.38 ? hl->water : hl->deep;
				da = ty < 0.38 ? hl->water_a * (1 - ty / 0.38) : hl->deep_a * fmin(1, (ty - 0.38) / 0.62);
				for (unsigned c = 0; c < 3; c++)
					dc[c] = (wc >> (16 - 8 * c) & 255) / 255.0 * da;
				for (unsigned x = 0; x < PW; x++) {
					const uint8_t *s0 = fr + ((size_t)(y + g1.my) * g1.fw + x + g1.mx) * 4, *o = a + ((size_t)y * PW + x) * 4;
					for (unsigned c = 0; c < 3; c++) {
						const double v = dc[c] + fmin(1, s0[c] / 255.0 * pl->bright) * (1 - da);
						page_off += abs((int)(v * 255 + 0.5) - (int)o[c]) > 1;
					}
				}
			}
		}
		free(fr);
		free(a);
		free(b);
		CHECK(!pic_bad && !home_diff && !page_off, "the page's pictures: %s; f = o = 0 %s the Home's; at rest %u values off "
		      "the frame at brightness .9 with .depth", pic_bad ? "not made" : "made", home_diff ? "is not" : "is", page_off);
		/* the scene: .pscrim at page_f (each rectangle's alpha times it), drawn on the page and while it closes, not
		 * on the Library at rest */
		const struct lib_geom gg = lib_geom_for(1080);
		struct title t1[1];
		memset(t1, 0, sizeof t1);
		snprintf(t1[0].name, sizeof t1[0].name, "A title");
		t1[0].tile = -1;
		static struct ui_quad q30[4][4096];
		unsigned n_at[3] = { 0 }, a_bad = 0;
		const float fs[3] = { 1.0f, 0.5f, 0.0f };
		for (unsigned r = 0; r < 3; r++) {
			struct state st = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .move_e = 1.0f, .page = r == 0,
			                    .page_f = fs[r], .page_o = fs[r], .back_n = 1, .back_a = { 2048 } };
			struct layers L = { { q30[0], 0, 4096, false, 0, 0 }, { q30[1], 0, 4096, false, 0, 0 },
			                    { q30[2], 0, 4096, false, 0, 0 }, { q30[3], 0, 4096, false, 0, 0 } };
			scene(&L, &f, &gg, 1920, 1080, t1, 1, &st, &ui_themes[UI_AURORA]);
			const struct ui_quad *k = &L.under.q[0];
			n_at[r] = L.under.n;
			if (r < 2) {
				const unsigned full = page_scrim_y((unsigned)k->y, 1080);
				a_bad += (unsigned)(k->rgba[3] * 2048.0f + 0.5f) != (full * (unsigned)(fs[r] * 2048) + 1024u) / 2048u;
			}
		}
		const unsigned ns = page_scrim_n(1920, 1080);
		CHECK(!a_bad && n_at[1] - n_at[2] == ns && n_at[0] >= ns, "the scene's .pscrim: %u alphas off; %u, %u, %u "
		      "quads under (page, closing at .5, the Library)", a_bad, n_at[0], n_at[1], n_at[2]);
		printf("page backdrop: %u + %u steps against Edge, each number within %.7f of its range (tolerance %.7f); a close "
		       "from the middle where the open stood; f = o = 0 the Home's picture; at rest the frame at .9 with .depth; "
		       ".pscrim at the factor (%u rectangles)\n", rows[1], rows[0], emax[0], SWEEP_EDGE_TOL, ns);
		const int s78 = emax[1] > 100 * SWEEP_EDGE_TOL, s79 = emax[2] > 100 * SWEEP_EDGE_TOL,
		          s80 = emax[3] > 100 * SWEEP_EDGE_TOL;
		printf("control art-ms-off     %s (the art's opacity over 420 ms: within %.4f of Edge's)\n", s78 ? "seen" : "NOT SEEN",
		       emax[1]);
		printf("control scrim-stays    %s (.scrim not cleared: within %.4f of Edge's)\n", s79 ? "seen" : "NOT SEEN",
		       emax[2]);
		printf("control shafts-of-shafts %s (the page's shafts at .3 of .9: within %.4f of Edge's)\n",
		       s80 ? "seen" : "NOT SEEN", emax[3]);
		seen += s78 + s79 + s80;
	}

	/* 30. The boot screen (launcher/boot.h; home.h boot_scene, scene_boot) */
	{
		char *home = read_text("shell/design/home.html", NULL), *bref = read_text("shell/design/measure/boot.html", NULL);
		char *bt = read_text("shell/design/measure/boot-1920.txt", NULL);
		size_t plen = 0;
		char *pbuf = read_text("shell/design/measure/boot-1920.png", &plen);
		struct png_image ref = { 0 };
		if (!home || !bref || !bt || !pbuf || png_decode(pbuf, plen, &ref, err, sizeof err) || ref.w != 1920 ||
		    ref.h != 1080) {
			fprintf(stderr, "[error] home.html, measure/boot.html, boot-1920.txt or boot-1920.png (1920 x 1080)\n");
			return 1;
		}
		free(pbuf);
		/* the markup and the rules: the lockup's paths in the boot's svg and in the reference page, its box, the
		 * strokes, the time (startBoot's orbit delay, ORB.dur, the hold, the fade) */
		const char *bx = strstr(home, "<div class=\"boot\" id=\"boot\">");
		const char *bx_end = bx ? strstr(bx, "</svg>") : NULL;
		int marked = 0;
		char d[128];
		for (unsigned k = 0; k < BOOT_NWIDE + 2; k++) {
			if (k < BOOT_NWIDE)
				snprintf(d, sizeof d, "<path class=\"bw\" d=\"%s\"/>", boot_wide[k]);
			else if (k == BOOT_NWIDE)
				snprintf(d, sizeof d, "<path class=\"bo\" d=\"%s\"/>", boot_thin[0]);
			else
				snprintf(d, sizeof d, "<circle class=\"bm\" cx=\"%.2f\" cy=\"%.2f\" r=\"%.2f\"/>", boot_moon[0],
				         boot_moon[1], boot_moon[2]);
			const char *at = bx ? strstr(bx, d) : NULL;
			marked += at && at < bx_end && strstr(bref, d);
		}
		CHECK(marked == (int)BOOT_NWIDE + 2, "the lockup's markup: %d of %u strings in both pages", marked,
		      (unsigned)BOOT_NWIDE + 2);
		char want[6][192];
		snprintf(want[0], sizeof want[0], "viewBox=\"%g %g %g %g\"", BOOT_VB_X, BOOT_VB_Y, BOOT_VB_W, BOOT_VB_H);
		snprintf(want[1], sizeof want[1], ".boot .lockup { position: absolute; left: %dpx; top: %dpx; height: %dpx; "
		         "transform: translate(-50%%, -50%%);", BOOT_CX, BOOT_CY, BOOT_BOX_H);
		snprintf(want[2], sizeof want[2], ".bw { stroke-width: %g; } .bo { stroke-width: %g; }", BOOT_WIDE, BOOT_THIN);
		snprintf(want[3], sizeof want[3], "orbit(\"boot-moon\", \"boot-stem\", %d, () => boot.on, () => { boot.timer = "
		         "setTimeout(endBoot, %d); });", BOOT_ORBIT_DELAY_MS, BOOT_HOLD_MS);
		snprintf(want[4], sizeof want[4], "dur: %d };", BOOT_ORBIT_MS);
		snprintf(want[5], sizeof want[5], "transition: opacity %dms var(--ease), visibility 0s %dms; }", BOOT_FADE_MS,
		         BOOT_FADE_MS);
		int text_bad = 0;
		for (unsigned i = 0; i < 6; i++)
			text_bad += !strstr(home, want[i]) || ((i == 0 || i == 2) && !strstr(bref, want[i]));
		text_bad += !strstr(bref, want[1] + strlen(".boot "));
		CHECK(!text_bad, "boot.h: %d of home.html's (and boot.html's) rules differ", text_bad);
		/* the box: Edge's against boot_box_for(1080) (BOOT_BOX_TOL: Edge's width in 1/64 px and its scale from it) */
		const struct boot_box bb = boot_box_for(1080);
		double el = 0, et = 0, ew = 0, eh = 0;
		const char *lk = strstr(bt, "\nlockup ");
		CHECK(lk && sscanf(lk, "\nlockup %lf %lf %lf %lf", &el, &et, &ew, &eh) == 4, "boot-1920.txt: no lockup line");
		const double box_err = fmax(fmax(fabs(el - bb.l), fabs(et - bb.t)),
		                            fmax(fabs(ew - BOOT_VB_W * bb.s), fabs(eh - BOOT_VB_H * bb.s)));
		CHECK(box_err <= BOOT_BOX_TOL && strstr(bt, "background rgb(2, 10, 16)") &&
		      ui_themes[UI_AURORA].deep.rgb == 0x020A10, "the lockup's box %.4f px from Edge's (tolerance %.4f), or "
		      "the layer's colour not deep-trench", box_err, BOOT_BOX_TOL);
		/* the coverage at 1080 lines: the atlas's 4 x 4, 16 x 16, and the controls (the orbit at the letters' 5.5;
		 * the bake one pixel right), each against Edge's: the ink in its red channel, the moon in its green */
		const size_t n = (size_t)bb.w * bb.h;
		uint8_t *cv[6];
		for (unsigned i = 0; i < 6; i++)
			cv[i] = malloc(n);
		if (!cv[0] || !cv[1] || !cv[2] || !cv[3] || !cv[4] || !cv[5] ||
		    boot_cover_n(cv[0], cv[1], 1080, 4, BOOT_WIDE / 2, BOOT_THIN / 2) ||
		    boot_cover_n(cv[2], cv[3], 1080, 16, BOOT_WIDE / 2, BOOT_THIN / 2) ||
		    boot_cover_n(cv[4], cv[5], 1080, 4, BOOT_WIDE / 2, BOOT_WIDE / 2)) {
			fprintf(stderr, "[error] boot_cover_n\n");
			return 1;
		}
		const int TOL_S = 32 + 8 + 1, TOL_E = 96;      /* section 6's (the wordmark's), derived there */
		int ctl_area = 0, ctl_shift = 0;
		for (unsigned r = 0; r < 2; r++) {
			int s_bad = 0, s_max = 0, e_bad = 0, e_max = 0, sh_bad = 0;
			double a_mine = 0, a_edge = 0, a_wide = 0;
			for (unsigned y = 0; y < bb.h; y++)
				for (unsigned x = 0; x < bb.w; x++) {
					const size_t i = (size_t)y * bb.w + x;
					const int m = cv[r][i];
					const int e = ref.rgba[((size_t)(bb.y + (int)y) * 1920 + (size_t)(bb.x + (int)x)) * 4 + r];
					const int ds = abs(m - cv[2 + r][i]), de = abs(m - e);
					s_max = ds > s_max ? ds : s_max;
					s_bad += ds > TOL_S;
					e_max = de > e_max ? de : e_max;
					e_bad += de > TOL_E;
					sh_bad += abs((x ? cv[r][i - 1] : 0) - e) > TOL_E;
					a_mine += m / 255.0;
					a_wide += cv[4 + r][i] / 255.0;
					a_edge += e / 255.0;
				}
			int outside = 0;        /* nothing of Edge's beyond the baked pixels, 4 px around */
			for (int y = bb.y - 4; y < bb.y + (int)bb.h + 4; y++)
				for (int x = bb.x - 4; x < bb.x + (int)bb.w + 4; x++)
					if ((x < bb.x || y < bb.y || x >= bb.x + (int)bb.w || y >= bb.y + (int)bb.h) &&
					    ref.rgba[((size_t)y * 1920 + (size_t)x) * 4 + r])
						outside++;
			const double rel = a_edge > 0 ? fabs(a_mine - a_edge) / a_edge : 1;
			const double rel_wide = a_edge > 0 ? fabs(a_wide - a_edge) / a_edge : 1;
			const char *nm = r ? "moon" : "ink";
			printf("boot lockup %-4s %u x %u px at (%d, %d): 4x4 against 16x16 largest %d/255 (tolerance %d), %d beyond\n",
			       nm, bb.w, bb.h, bb.x, bb.y, s_max, TOL_S, s_bad);
			printf("boot lockup %-4s against Edge: area %.2f px, Edge %.2f (%.3f %%, tolerance 1 %%); largest %d/255 "
			       "(tolerance %d), %d beyond; %d px of Edge's outside\n", nm, a_mine, a_edge, 100 * rel, e_max, TOL_E,
			       e_bad, outside);
			CHECK(!s_bad, "the lockup's %s: 4 x 4 against 16 x 16", nm);
			CHECK(!e_bad && !outside && rel <= 0.01, "the lockup's %s against Edge", nm);
			if (!r) {
				ctl_area = rel_wide > 0.01;
				ctl_shift = sh_bad > 0;
				printf("boot lockup ink  controls: the orbit at 5.5 area %.2f px (%.2f %%); one pixel right: %d beyond\n",
				       a_wide, 100 * rel_wide, sh_bad);
			}
		}
		for (unsigned i = 0; i < 6; i++)
			free(cv[i]);
		/* the bake composed: opaque, its corner deep alone (the rectangles' texel), the ink and the moon where full */
		{
			uint8_t *rgba = calloc(n * 4, 1);
			const struct ui_theme *th = &ui_themes[UI_AURORA];
			unsigned opaque_bad = 0, inks = 0, moons = 0;
			CHECK(rgba && !boot_bake(rgba, bb.w, 0, 0, 1080, th), "boot_bake");
			for (size_t i = 0; rgba && i < n; i++) {
				const uint32_t c = (uint32_t)rgba[4 * i] << 16 | (uint32_t)rgba[4 * i + 1] << 8 | rgba[4 * i + 2];
				opaque_bad += rgba[4 * i + 3] != 255;
				inks += c == th->ink.rgb;
				moons += c == th->focus.rgb;
			}
			const uint32_t c0 = rgba ? (uint32_t)rgba[0] << 16 | (uint32_t)rgba[1] << 8 | rgba[2] : 0;
			CHECK(!opaque_bad && c0 == th->deep.rgb && inks > 1000 && moons > 100, "the lockup composed: %u not opaque, "
			      "corner 0x%06x, %u ink and %u moon pixels", opaque_bad, c0, inks, moons);
			free(rgba);
		}
		/* the time: off by itself at BOOT_END_MS (Edge's timers: the orbit's end on a frame, up to one late, then the
		 * hold's setTimeout: BOOT_LATE_MS), a key ends it at once, the fade's opacity against boot_alpha at each step.
		 * Runs: 0 ours; 1 control boot-fade-in-ms (300 ms, the layer's coming on); 2 control boot-linear (no --ease) */
		double t_off = -1, t_key = -1;
		const char *o = strstr(bt, "\noff by itself ");
		CHECK(o && sscanf(o, "\noff by itself %lf", &t_off) == 1 && t_off >= BOOT_END_MS &&
		      t_off <= BOOT_END_MS + BOOT_LATE_MS, "the boot off by itself %.1f ms in (%d to %d)", t_off, BOOT_END_MS,
		      BOOT_END_MS + BOOT_LATE_MS);
		const char *kk = strstr(bt, "\nkey at ");
		const char *ko = kk ? strstr(kk, ": off ") : NULL;
		CHECK(ko && sscanf(ko, ": off %lf", &t_key) == 1 && t_key >= 0 && t_key < BOOT_LATE_MS,
		      "a key: the boot off %.1f ms after it", t_key);
		snprintf(d, sizeof d, "end 2 transitions: opacity %d+0 cubic-bezier(0.2, 0.8, 0.2, 1)", BOOT_FADE_MS);
		char dk[160];
		snprintf(dk, sizeof dk, "\nkey %s", d);
		CHECK(strstr(bt, d) && strstr(bt, dk), "boot-1920.txt: the fade is not %d ms --ease, or not after a key",
		      BOOT_FADE_MS);
		double cmax[3] = { 0 };
		unsigned rows = 0;
		for (const char *p = bt; (p = strstr(p, "\nt end ")); p++) {
			int tm;
			double op;
			if (sscanf(p, "\nt end %d %lf", &tm, &op) != 2)
				break;
			rows++;
			const double got[3] = { boot_alpha(tm, 0) / 2048.0, tm >= 300 ? 0 : 1 - move_ease(tm / 300.0),
			                        tm >= BOOT_FADE_MS ? 0 : 1 - tm / (double)BOOT_FADE_MS };
			for (unsigned run = 0; run < 3; run++)
				cmax[run] = fmax(cmax[run], fabs(got[run] - op));
		}
		CHECK(rows == 41 && cmax[0] <= BOOT_FADE_TOL, "the boot's fade: %u steps (41), within %.7f of Edge's "
		      "(tolerance %.7f)", rows, cmax[0], BOOT_FADE_TOL);
		CHECK(boot_alpha(1999, -1) == 2048 && boot_alpha(5000, -1) == 2048 && boot_alpha(BOOT_END_MS, BOOT_END_MS) == 2048 &&
		      boot_alpha(BOOT_END_MS + BOOT_FADE_MS, BOOT_END_MS) == 0 && boot_alpha(700, 500) < 2048,
		      "boot_alpha: opaque until its fade, gone at its end, from a press");
		/* the scene: alone, nothing under it and its five parts covering every pixel once (the box opaque); fading,
		 * the screen under it and each part at the alpha; at 1920 and the board's 2560 x 1080 */
		{
			struct title t[1];
			memset(t, 0, sizeof t);
			snprintf(t[0].name, sizeof t[0].name, "Title 0");
			t[0].tile = (int)LIB_TILE_COVER;
			const struct lib_geom gg = lib_geom_for(1080);
			unsigned lx, ly;
			lib_boot_xy(&gg, &lx, &ly);
			static struct ui_quad q30b[5][4096];
			const unsigned ws[2] = { 1920, 2560 };
			int scene_bad = 0;
			for (unsigned i = 0; i < 2; i++)
				for (unsigned a = 2048; a >= 1024; a -= 1024) {
					struct state st = { .marked = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .move_e = 1.0f, .boot_a = a };
					struct layers L = { { q30b[0], 0, 4096, false, 0, 0 }, { q30b[1], 0, 4096, false, 0, 0 },
					                    { q30b[2], 0, 4096, false, 0, 0 }, { q30b[3], 0, 4096, false, 0, 0 } };
					struct ui_list top = { q30b[4], 0, 4096, false, 0, 0 };
					scene_boot(&L, &top, &f, &gg, ws[i], 1080, t, 1, &st, &ui_themes[UI_AURORA]);
					const unsigned under = L.under.n + L.img.n + L.over.n + L.back.n;
					long area = 0;
					for (unsigned k = 0; k < top.n; k++) {
						const struct ui_quad *qq = &top.q[k];
						area += (long)qq->w * qq->h;
						scene_bad += (unsigned)(qq->rgba[3] * 2048.0f + 0.5f) != a || qq->u != lx || qq->v != ly ||
						             qq->x < 0 || qq->y < 0 || qq->x + qq->w > (int)ws[i] || qq->y + qq->h > 1080;
					}
					scene_bad += top.n != 5 || area != (long)ws[i] * 1080 || (a == 2048) != (under == 0) ||
					             top.q[4].solid || top.q[4].x != grid_ox(ws[i], 1080) + bb.x || top.q[4].y != bb.y;
				}
			CHECK(!scene_bad, "the boot's scene: %d parts wrong (five, every pixel once, the alpha, nothing under it "
			      "alone)", scene_bad);
		}
		printf("boot: the markup and rules home.html's; the box within %.4f px of Edge's; off by itself %.1f ms in, %.1f ms "
		       "after a key; the fade %u steps within %.7f of Edge's (tolerance %.7f)\n", box_err, t_off, t_key, rows,
		       cmax[0], BOOT_FADE_TOL);
		const int s81 = ctl_area, s82 = ctl_shift, s83 = cmax[1] > 100 * BOOT_FADE_TOL,
		          s84 = cmax[2] > 100 * BOOT_FADE_TOL;
		printf("control boot-orbit-wide %s (the orbit at 5.5: area %s)\n", s81 ? "seen" : "NOT SEEN",
		       s81 ? "beyond 1 %" : "within");
		printf("control boot-right     %s (the lockup one pixel right: %s)\n", s82 ? "seen" : "NOT SEEN",
		       s82 ? "pixels beyond" : "none beyond");
		printf("control boot-fade-in-ms %s (the fade over 300 ms: within %.4f of Edge's)\n", s83 ? "seen" : "NOT SEEN",
		       cmax[1]);
		printf("control boot-linear    %s (the fade linear: within %.4f of Edge's)\n", s84 ? "seen" : "NOT SEEN",
		       cmax[2]);
		seen += s81 + s82 + s83 + s84;
		png_free(&ref);
		free(home);
		free(bref);
		free(bt);
	}

	/* 31. why a title ended: the notice's layout and lines against Edge, the scene drawing them */
	{
		char *tt = read_text("shell/design/measure/te-1920.txt", NULL);
		CHECK(tt, "shell/design/measure/te-1920.txt (measure.ps1 -Script te.mjs)");
		static struct te_state ts[TE_STATES];
		const int ns = tt ? te_parse(tt, ts) : 0;
		CHECK(ns == TE_STATES, "te-1920.txt: %d states, %d expected", ns, TE_STATES);
		const struct lib_geom g = lib_geom_for(1080);
		int bad = 0, moved = 0, uncut = 0, judged = 0, sbad = 0, sjudged = 0, nostatus = 0, over = 0;
		for (int k = 0; k < ns; k++) {
			bad += te_judge(&f, &g, &ts[k], 0, false, &judged);
			moved += te_judge(&f, &g, &ts[k], 8, true, NULL) > 0;
			sbad += te_status(&f, &g, &ts[k], true, false, &sjudged);
			nostatus += te_status(&f, &g, &ts[k], false, true, NULL) > 0;
			/* the control: the log cut at 360 px only, not at the hint row (the status line shown) */
			{
				struct note_lay q;
				note_layout(&f, 1080, &ts[k].n, true, "Saving the report", &q);
				char lines[NOTE_DETAIL_MAX][200];
				const unsigned nl = note_wrap(&f, UI_LABEL, ts[k].n.detail, NOTE_COL_W - 2 * NOTE_PAD_X, lines,
				                              NOTE_LOG_H / (int)ui_styles[UI_LABEL].line);
				over += q.log_y + (int)nl * (int)ui_styles[UI_LABEL].line > UI_HINT_Y;
			}
			/* the control: the log wrapped without the 360 px cut (12 lines, the stand-in's old count) */
			if (ts[k].nlog) {
				char lines[12][200];
				uncut += note_wrap(&f, UI_LABEL, ts[k].n.detail, NOTE_COL_W - 2 * NOTE_PAD_X, lines, 12) !=
				         ts[k].nlog;
			}
		}
		CHECK(!bad, "the notice against Edge: %d checks failed", bad);
		printf("notice: %d states, %d checks against Edge (the boxes exact, the lines' texts equal), %d failed; the "
		       "scene draws each text there, no Home under it\n", ns, judged, bad);
		printf("control notice-moved   %s (every Edge box 8 px down: %d of %d states fail)\n",
		       moved == ns && ns ? "seen" : "NOT SEEN", moved, ns);
		seen += moved == ns && ns;
		printf("control notice-uncut   %s (the log not cut at 360 px: %d state(s) differ)\n", uncut ? "seen" : "NOT SEEN",
		       uncut);
		seen += uncut > 0;
		CHECK(!sbad, "the notice's Save status line: %d checks failed", sbad);
		printf("notice status: %d states, %d checks (the line under the three rows, the log under it, drawn), %d failed\n",
		       ns, sjudged, sbad);
		printf("control notice-no-status %s (the scene without its status line: %d of %d states fail)\n",
		       nostatus == ns && ns ? "seen" : "NOT SEEN", nostatus, ns);
		seen += nostatus == ns && ns;
		printf("control notice-over-hints %s (the log cut at 360 px only: %d state(s) past the hint row's top)\n",
		       over ? "seen" : "NOT SEEN", over);
		seen += over > 0;
		/* the Save's phase against main's sentence, and its look per phase (no Edge measure: the author's design) */
		int pjudged = 0, ljudged = 0;
		const int pbad = te_phase_agree(false, &pjudged);
		CHECK(!pbad, "the notice's Save phase against report_status_text: %d states disagree", pbad);
		note_ctl = NOTE_CTL_BUSY_AS_NONE;
		const int pctl = te_phase_agree(true, NULL);
		note_ctl = 0;
		const int lbad = ns ? te_look(&f, &g, &ts[0].n, 0, false, &ljudged) : 1;
		CHECK(!lbad, "the notice's Save look: %d checks failed", lbad);
		printf("notice save: %d run states, the phase agreeing with main's sentence, %d disagree; the look in 7 states, "
		       "%d checks (the row's label, the hints, the line's colour, the dot), %d failed\n", pjudged, pbad, ljudged,
		       lbad);
		printf("control notice-busy-as-none %s (an older notice's save read as no status: %d state(s) disagree)\n",
		       pctl ? "seen" : "NOT SEEN", pctl);
		seen += pctl > 0;
		static const struct { unsigned ctl; const char *name, *what; } lc[4] = {
			{ NOTE_CTL_DOT_ALWAYS, "notice-dot-always", "the dot before every status line" },
			{ NOTE_CTL_RESULT_DIM, "notice-result-dim", "the result dim" },
			{ NOTE_CTL_ROW_KEPT, "notice-row-kept", "the row still \"Save report\" once saved" },
			{ NOTE_CTL_HINT_KEPT, "notice-hint-kept", "the confirm hint kept on the saved row" },
		};
		for (unsigned i = 0; i < 4; i++) {
			const int c = ns ? te_look(&f, &g, &ts[0].n, lc[i].ctl, true, NULL) : 0;
			printf("control %-17s %s (%s: %d check(s) fail)\n", lc[i].name, c ? "seen" : "NOT SEEN", lc[i].what, c);
			seen += c > 0;
		}
		free(tt);
	}

	/* 32. Settings > Storage's panel against Edge (store-1920.txt): the bar's CSS widths and the facts from the
	 * prototype's inputs, the note's lines, the drawing's layout. Controls: every Edge box 8 px down; the titles'
	 * bytes given as the other files' (usb0 has no other files and usb2 no titles: every state changes) */
	{
		char *tt = read_text("shell/design/measure/store-1920.txt", NULL);
		CHECK(tt, "shell/design/measure/store-1920.txt (measure.ps1 -Script store.mjs)");
		static struct st_state ss[ST_STATES];
		const int ns = tt ? st_parse(tt, ss) : 0;
		CHECK(ns == ST_STATES, "store-1920.txt: %d states, %d expected", ns, ST_STATES);
		int bad = 0, moved = 0, swapped = 0, judged = 0;
		for (int k = 0; k < ns; k++) {
			bad += st_judge(&f, &ss[k], 0, false, &judged, true);
			moved += st_judge(&f, &ss[k], 8, false, NULL, false) > 0;
			swapped += st_judge(&f, &ss[k], 0, true, NULL, false) > 0;
		}
		CHECK(!bad, "Storage's panel against Edge: %d checks failed", bad);
		/* by hand: the console's type is the longest mount point over the folder (at a '/'), the newer of two; a
		 * size still counted says so */
		{
			static const char mt[] = "/dev/sda3 / btrfs rw 0 0\n/dev/sda4 /var ext4 rw 0 0\n"
			                         "/dev/sda5 /var/home xfs rw 0 0\n/dev/sda6 /var/home ext4 rw 0 0\n"
			                         "/dev/sda7 /var/homes vfat rw 0 0";
			char a1[16], a2[16], a3[16];
			set_mount_type(mt, "/var/home/me/ariel-lab/root/user/app", a1, sizeof a1);
			set_mount_type(mt, "/var/homesick", a2, sizeof a2);
			set_mount_type(mt, "/usr/lib", a3, sizeof a3);
			CHECK(!strcmp(a1, "ext4") && !strcmp(a2, "ext4") && !strcmp(a3, "btrfs"),
			      "the console's file system by hand: %s %s %s (ext4 ext4 btrfs)", a1, a2, a3);
			const struct set_tsum tc = { .n = 3, .counting = 1, .bytes = 70300000000ull };
			struct set_store sc;
			set_store_make(&tc, 1000000000000ull, 500000000000ull, "ext4", false, &sc);
			CHECK(!strcmp(sc.fact[1][1], "3 titles, counting") && !strcmp(sc.fact[2][1], "Counting") &&
			              sc.bar_ti == 703 && sc.bar_ot == 4297,
			      "a size still counted: \"%s\" \"%s\", the bar %u %u", sc.fact[1][1], sc.fact[2][1], sc.bar_ti, sc.bar_ot);
		}
		printf("storage: %d states, %d checks against Edge (bar, key, facts, note), %d failed\n", ns, judged, bad);
		printf("control storage-moved  %s (every Edge box 8 px down: %d of %d states fail)\n",
		       moved == ns && ns ? "seen" : "NOT SEEN", moved, ns);
		seen += moved == ns && ns;
		printf("control storage-swapped %s (the titles' bytes given as the other files': %d of %d states fail)\n",
		       swapped == ns && ns ? "seen" : "NOT SEEN", swapped, ns);
		seen += swapped == ns && ns;
		free(tt);
	}

	/* 33. Settings > Storage: a storage's titles against Edge (stlist-1920.txt): the storages' rows' chevrons, each
	 * list's order, rows, storage line and panel (heading, note, cover, Size, Plays from); the scroll and the fades'
	 * conditions by hand from the prototype's rule; the navigation in and out. Controls: every Edge box 8 px down; the
	 * titles given in reverse (the launcher must sort them) */
	{
		char *tt = read_text("shell/design/measure/stlist-1920.txt", NULL);
		CHECK(tt, "shell/design/measure/stlist-1920.txt (measure.ps1 -Script stlist.mjs)");
		static struct sl_state ls[SL_STATES];
		const int ns = tt ? sl_parse(tt, ls) : 0;
		CHECK(ns == SL_STATES, "stlist-1920.txt: %d states, %d expected", ns, SL_STATES);
		int bad = 0, moved = 0, rev = 0, nlist = 0, judged = 0;
		for (int k = 0; k < ns; k++) {
			bad += sl_judge(&f, &ls[k], 0, false, &judged, true);
			moved += sl_judge(&f, &ls[k], 8, false, NULL, false) > 0;
			if (ls[k].ntitle > 1) {
				nlist++;
				struct sl_state r = ls[k];
				rev += sl_judge(&f, &r, 0, true, NULL, false) == 0;   /* sorted again: the same rows */
			}
		}
		CHECK(!bad, "Storage's titles against Edge: %d checks failed", bad);
		CHECK(rev == nlist, "the titles given in reverse sort to Edge's order in %d of %d lists", rev, nlist);
		/* the scroll (home.html layoutSet: max(0, the focused row's foot + 10 - 788)) and the fades by hand: eight
		 * titles fit (the eighth's foot at 10 + 68 + 7 x 80 + 72 = 710); the ninth scrolls 12 */
		CHECK(set_list_scroll(7) == 0 && set_list_scroll(8) == 12 && set_list_scroll(20) == 972 && !set_list_more(8, 0) &&
		              set_list_more(9, 0) && !set_list_more(9, 12),
		      "the list's scroll %d %d %d, more %d %d %d", set_list_scroll(7), set_list_scroll(8), set_list_scroll(20),
		      set_list_more(8, 0), set_list_more(9, 0), set_list_more(9, 12));
		/* control: the order unsorted (the library's, Edge's reversed) differs from Edge's */
		int unsorted = 0;
		for (int k = 0; k < ns; k++)
			if (ls[k].ntitle > 1) {
				static struct settings U;
				memset(&U, 0, sizeof U);
				for (unsigned i = 0; i < ls[k].ntitle; i++) {
					struct set_game *gm = &U.game[U.ngames++];
					snprintf(gm->name, sizeof gm->name, "%s", ls[k].tname[ls[k].ntitle - 1 - i]);
					gm->state = SET_SIZE_DONE;
					gm->size = (unsigned long long)llround(ls[k].tsize[ls[k].ntitle - 1 - i] * 1e9);
				}
				unsorted += strcmp(U.game[0].name, ls[k].tname[0]) != 0;
			}
		/* the navigation: ok on a storage opens its titles (the first focused), down / up move, the ends stop, left
		 * and back return to the storages' rows; ok on a title asks Delete (copy_store_test judges the rest) */
		{
			static struct sys_facts nf;
			memset(&nf, 0, sizeof nf);
			nf.disk_total = 1000000000000ull;
			nf.disk_free = 500000000000ull;
			static const char *const nm[3] = { "Alpha", "Bravo", "Charlie" };
			for (unsigned i = 0; i < 3; i++) {
				struct set_game *gm = &nf.game[nf.ngames++];
				snprintf(gm->name, sizeof gm->name, "%s", nm[i]);
				gm->state = SET_SIZE_DONE;
				gm->size = (unsigned long long)(i + 1) * 10000000000ull;   /* Charlie the largest: first */
				gm->title = (int)i;     /* each game its own library title and folder (the Delete question's identity) */
				snprintf(gm->dir, sizeof gm->dir, "/user/app/%s", nm[i]);
				gm->slot = -1;
			}
			static struct settings NS;
			settings_build(&nf, &NS);
			struct state ns2 = { .marked = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .set = &NS,
			                     .scat = NS.store_cat, .srows = true, .srow = 0 };
			const enum ui_nav_res r1 = ui_nav(&ns2, 0, 0, 0, 0, false, true);
			const bool open = ns2.slist && ns2.slgame == 2;
			const enum ui_nav_res r2 = ui_nav(&ns2, 0, 0, 1, 0, false, false);
			const bool down = ns2.slgame == 1;
			ui_nav(&ns2, 0, 0, 1, 0, false, false);
			const enum ui_nav_res r3 = ui_nav(&ns2, 0, 0, 1, 0, false, false);       /* the end */
			const enum ui_nav_res r4 = ui_nav(&ns2, 0, 0, 0, 0, false, true);        /* ok: asks Delete, Keep focused */
			const bool asks = r4 == NAV_MOVED && ns2.sdel_on && ns2.sdel_sel == 0;
			ui_nav(&ns2, 0, 0, 0, 0, true, false);                                   /* back: the question closes */
			const bool end = ns2.slgame == 0 && r3 == NAV_NONE && asks && !ns2.sdel_on && ns2.slist;
			const enum ui_nav_res r5 = ui_nav(&ns2, 0, -1, 0, 0, false, false);      /* left: the storages */
			const bool left = !ns2.slist && ns2.srows && ns2.srow == 0;
			ui_nav(&ns2, 0, 0, 0, 0, false, true);
			ui_nav(&ns2, 0, 0, 0, 0, true, false);                                   /* back: the storages */
			const bool bk = !ns2.slist && ns2.srows;
			CHECK(r1 == NAV_MOVED && open && r2 == NAV_MOVED && down && end && r5 == NAV_MOVED && left && bk,
			      "a storage's titles' navigation: open %d down %d end %d left %d back %d", open, down, end, left, bk);
		}
		printf("storage list: %d states, %d checks against Edge (chevrons, order, rows, panel), %d failed; the scroll "
		       "and the navigation by hand\n", ns, judged, bad);
		printf("control list-moved     %s (every Edge box 8 px down: %d of %d states fail)\n",
		       moved == ns && ns ? "seen" : "NOT SEEN", moved, ns);
		seen += moved == ns && ns;
		printf("control list-unsorted  %s (the library's order kept: %d of %d lists differ)\n",
		       unsorted == nlist && nlist ? "seen" : "NOT SEEN", unsorted, nlist);
		seen += unsorted == nlist && nlist;
		free(tt);
	}

	/* 34. The title page's Options against Edge (tpask-1920.txt): the button between Play and Information, the menu
	 * (a console title's, a drive title's, with no drive) and the questions (copy, move with each drive's free space or
	 * why not, delete); the navigation by hand. Controls: every Edge box 8 px down; the FAT rule left out (the FAT32
	 * drive then offered) */
	{
		char *tt = read_text("shell/design/measure/tpask-1920.txt", NULL);
		CHECK(tt, "shell/design/measure/tpask-1920.txt (measure.ps1 -Script tpask.mjs)");
		static struct ta_state ts[TA_STATES];
		const int ns = tt ? ta_parse(tt, ts) : 0;
		CHECK(ns == TA_STATES, "tpask-1920.txt: %d states, %d expected", ns, TA_STATES);
		int bad = 0, moved = 0, nofat = 0, judged = 0;
		for (int k = 0; k < ns; k++) {
			bad += ta_judge(&f, &ts[k], 0, true, &judged, true);
			moved += ta_judge(&f, &ts[k], 8, true, NULL, false) > 0;
			if (strstr(ts[k].name, "move"))
				nofat += ta_judge(&f, &ts[k], 0, false, NULL, false) > 0;
		}
		CHECK(!bad, "Options against Edge: %d checks failed", bad);
		/* the navigation: a game on the console with one exFAT drive; Play, Options, Information; the menu opens on
		 * Move; down to Delete and no further; ok asks, Keep focused; down to Delete; ok closes it, answering Delete (NAV_COPY);
		 * back closes the menu; a titles.conf entry (no game) goes from Play to Information */
		static struct settings NS;
		static struct sys_facts NF;
		memset(&NF, 0, sizeof NF);
		NF.disk_free = 300000000000ull;
		NF.disk_total = 1000000000000ull;
		NF.ndrives = 1;
		NF.drive[0].slot = 0;
		snprintf(NF.drive[0].fs, sizeof NF.drive[0].fs, "exfat");
		NF.drive[0].free = NF.drive[0].total = 500000000000ull;
		NF.ngames = 1;
		snprintf(NF.game[0].name, sizeof NF.game[0].name, "Sample");
		NF.game[0].state = SET_SIZE_DONE;
		NF.game[0].size = NF.game[0].largest = 1000000000ull;
		NF.game[0].slot = -1;
		NF.game[0].title = 0;
		NF.nest.at = NEST_READY;        /* its folder ("") listed: Delete's row can be taken */
		settings_build(&NF, &NS);
		struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .set = &NS };
		int nb = 0;
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_MOVED || s.pact != PACT_OPT;
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_MOVED || s.pact != PACT_INFO;
		nb += ui_nav(&s, 2, -1, 0, 0, false, false) != NAV_MOVED || s.pact != PACT_OPT;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || !s.pmenu || s.pmsel != 0;
		nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.pmsel != 1;
		nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_NONE || s.pmsel != 1;
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_NONE || s.pact != PACT_OPT;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pmenu || s.pask != SET_ACT_DELETE || s.pasel != 0;
		nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.pasel != 1;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_COPY || s.copy_act != SET_ACT_DELETE || s.copy_row != 1 ||
		      s.pask != SET_ACT_NONE || !s.page || s.pmenu;   /* the answer: ariel_copy delete (launcher/copy_run.h) */
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || !s.pmenu;
		nb += ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_MOVED || s.pmenu || !s.page;
		nb += ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_MOVED || s.page;
		s.page = true;
		s.pact = PACT_PLAY;
		s.lsel = 1;                     /* library index 1: not a game */
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_MOVED || s.pact != PACT_INFO;
		/* a drive's title: Copy, then Delete; the copy's answer off while the size is counted */
		NF.game[0].store = 1;
		NF.game[0].state = SET_SIZE_COUNTING;
		settings_build(&NF, &NS);
		struct set_opt o[SET_OPTS];
		static struct set_ask a;
		nb += set_opts(&NS, 0, o) != 2 || o[0].k != SET_ACT_COPY || o[1].k != SET_ACT_DELETE || o[1].off || !set_ask_make(&NS, 0, SET_ACT_COPY, &a) ||
		      a.n != 2 || !a.row[1].off || strcmp(a.row[1].value, "Counting") || strncmp(a.sub, "Size counting", 13);
		CHECK(!nb, "Options' navigation and the counting size by hand: %d steps wrong", nb);
		printf("options: %d states of tpask-1920.txt, %d checks against Edge, the navigation by hand\n", ns, judged);
		const int c1 = moved == ns, c2 = nofat > 0;
		printf("control options-moved  %s (%d of %d states fail with Edge's boxes 8 px down)\n", c1 ? "seen" : "NOT SEEN",
		       moved, ns);
		printf("control options-no-fat %s (the move question without the FAT rule fails)\n", c2 ? "seen" : "NOT SEEN");
		seen += c1 + c2;
		free(tt);
	}

	/* 34c. a title that cannot start */
	{
		const char *const bad = cannot_wrong(&f);
		CHECK(!bad[0], "a PS4 game: %s", bad);
		static const struct { unsigned c; const char *n; } cc[] = { { TCR_CTL_BLIND, "cannot-blind (a PS4 game as any other)" },
			{ TCR_CTL_FOCUS, "cannot-focus (Play takes the focus)" }, { TCR_CTL_FACTS, "cannot-facts (\"Ready\")" } };
		for (unsigned i = 0; i < 3; i++) {
			tcr_ctl = cc[i].c;
			const char *const w = cannot_wrong(&f);
			tcr_ctl = 0;
			printf("control %s %s (%s)\n", cc[i].n, w[0] ? "seen" : "NOT SEEN", w);
			seen += w[0] != 0;
		}
	}

	/* 34b. Options' frame-rate cap (sdk/PROPOSAL-frame-rate-cap.md Amendment 1; DESIGN/screens.md "Options"): title 0
	 * a game on the console with storage actions (cap Off), title 1 a game with a title id on no listed storage (no
	 * storage action, cap 1), title 2 a titles.conf entry (no setting). The items and their values (60, 120, 59.94 Hz),
	 * the Options button's rule, Confirm stepping with the wrap and the menu open, the layout (the rule's and the foot's
	 * room, the note wrapped to the foot), and the scene: the note only while the cap is focused, inside the box; the
	 * rule only after storage actions. Controls: the old button rule; a nav that closes the menu after a pick; the box
	 * with no room for the foot; the note drawn whatever is focused; the rule with no storage action (popt_ctl). */
	{
		static struct settings CS;
		static struct sys_facts CF;
		memset(&CF, 0, sizeof CF);
		CF.disk_free = 300000000000ull;
		CF.disk_total = 1000000000000ull;
		CF.ndrives = 1;
		CF.drive[0].slot = 0;
		snprintf(CF.drive[0].fs, sizeof CF.drive[0].fs, "exfat");
		CF.drive[0].free = CF.drive[0].total = 500000000000ull;
		CF.ngames = 1;
		snprintf(CF.game[0].name, sizeof CF.game[0].name, "Sample");
		CF.game[0].state = SET_SIZE_DONE;
		CF.game[0].size = CF.game[0].largest = 1000000000ull;
		CF.game[0].slot = -1;
		CF.game[0].title = 0;
		settings_build(&CF, &CS);
		static unsigned char caps[3] = { 0, 1, PAGE_CAP_NONE };
		struct state s = { .marked = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .set = &CS,
		                   .rate_cap = caps, .rate_n = 3, .rate_hz = 60.0 };
		struct title ct[3];
		memset(ct, 0, sizeof ct);
		for (unsigned i = 0; i < 3; i++) {
			snprintf(ct[i].name, sizeof ct[i].name, "Sample %u", i);
			snprintf(ct[i].facts, sizeof ct[i].facts, "Test program");
			ct[i].tile = -1;
			ct[i].game = i < 2;
		}
		struct set_opt o[PAGE_OPTS];
		unsigned no = page_opts(&s, 3, o);
		CHECK(no == 3 && o[0].k == SET_ACT_MOVE && o[1].k == SET_ACT_DELETE && o[2].k == SET_ACT_RATE_CAP &&
		      !strcmp(o[2].label, "Frame rate cap") && !strcmp(o[2].value, "Off") && o[2].sep && !o[0].sep && !o[1].sep,
		      "Options of a console game: Move, Delete, then Frame rate cap (Off) after the rule; %u items", no);
		s.lsel = 2;
		no = page_opts(&s, 3, o);
		CHECK(no == 0, "a titles.conf entry: no Options items (%u)", no);
		s.lsel = 0;
		CHECK(cap_value_is(&s, 60.0, "30 fps") && cap_value_is(&s, 120.0, "60 fps") && cap_value_is(&s, 59.94, "30 fps") &&
		      cap_value_is(&s, 0.0, "30 fps"),
		      "a game with no storage action: Frame rate cap alone, no rule, its value from the refresh (30 fps at 60, "
		      "60 fps at 120, 30 fps at 59.94 and when not known)");
		CHECK(cap_button_ok(&s, false), "the Options button for every library game with a title id, none for a "
		      "titles.conf entry");
		const int c1 = !cap_button_ok(&s, true);
		CHECK(cap_nav_ok(&s, caps, false), "Confirm on Frame rate cap: NAV_RATE_CAP with Off -> 30 -> 20 -> Off, the "
		      "menu open on it; down stops on it; back closes the menu");
		const int c2 = !cap_nav_ok(&s, caps, true);
		caps[0] = 0;
		char why[256];
		bool lay = true;
		for (unsigned ti = 0; ti < 2; ti++) {
			s.lsel = ti;
			const bool one = cap_layout_ok(&f, &s, false, why, sizeof why);
			printf("options cap layout, title %u: %s\n", ti, why);
			lay &= one;
		}
		CHECK(lay, "Options' layout: the rule's room, the note wrapped to the foot (its words), under the last item, "
		      "inside the box, the box's foot at %d", POPT_MENU_FOOT);
		s.lsel = 0;
		const int c3 = !cap_layout_ok(&f, &s, true, why, sizeof why);
		unsigned found = 0, band = 0, found0 = 0, band0 = 0, found1 = 0, band1 = 0;
		bool rule = false, rule0 = false, rule1 = false;
		int bad = cap_scene(&f, ct, &s, 0, 2, &found, &band, &rule);
		bad += cap_scene(&f, ct, &s, 0, 0, &found0, &band0, &rule0);
		bad += cap_scene(&f, ct, &s, 1, 0, &found1, &band1, &rule1);
		char fl[POPT_FOOT_LINES][200];
		const unsigned nf = popt_foot_wrap(&f, 1080, fl);
		printf("options cap scene: focused %u of %u note lines, %u quads in the foot; Move focused %u quads; rule %d, "
		       "with no storage action %d\n", found, nf, band, band0, rule0, rule1);
		CHECK(!bad && found == nf && band > 0, "the cap focused: the note in the foot, every line where the layout puts "
		      "it, inside the menu's box");
		CHECK(band0 == 0 && found0 == 0, "another item focused: nothing in the foot");
		CHECK(rule && rule0 && !rule1, "the 1 px rule after the storage actions; none with no storage action");
		/* the controls of the foot's and the rule's checks: each defect injected, the same check made again */
		unsigned fx = 0, bx = 0, fy = 0, by = 0;
		bool rx = false, ry = false;
		popt_ctl = POPT_CTL_FOOT_ALWAYS;
		(void)cap_scene(&f, ct, &s, 0, 0, &fx, &bx, &rx);
		popt_ctl = POPT_CTL_RULE_ALWAYS;
		(void)cap_scene(&f, ct, &s, 1, 0, &fy, &by, &ry);
		popt_ctl = 0;
		const int c4 = !(bx == 0 && fx == 0), c6 = !(rule && rule0 && !ry);
		printf("control cap-old-button %s (Options only with a storage action)\n", c1 ? "seen" : "NOT SEEN");
		printf("control cap-menu-closes %s (the menu closed after a pick)\n", c2 ? "seen" : "NOT SEEN");
		printf("control cap-no-room %s (the box with no room for the rule and the foot)\n", c3 ? "seen" : "NOT SEEN");
		printf("control cap-foot-shown %s (the note drawn whatever is focused: the \"nothing in the foot\" check fails)\n",
		       c4 ? "seen" : "NOT SEEN");
		printf("control cap-rule-title1 %s (the rule drawn with no storage action: the rule's check fails)\n",
		       c6 ? "seen" : "NOT SEEN");
		seen += c1 + c2 + c3 + c4 + c6;
	}

	/* 35. The power button and its menu against Edge (pwr-1920.txt), ui_cut, the navigation by hand */
	{
		char *pt = read_text("shell/design/measure/pwr-1920.txt", NULL);
		CHECK(pt, "shell/design/measure/pwr-1920.txt (measure.ps1 -Script pwr.mjs)");
		static struct pw_state ps[PW_STATES];
		const int ns = pt ? pw_parse(pt, ps) : 0;
		CHECK(ns == PW_STATES, "pwr-1920.txt: %d states, %d expected", ns, PW_STATES);
		const struct lib_geom g = lib_geom_for(1080);
		static struct settings PS;
		const struct sys_facts pf = { .mode_w = 0 };
		settings_build(&pf, &PS);
		struct title t[2];
		memset(t, 0, sizeof t);
		snprintf(t[0].name, sizeof t[0].name, "Ghost of Tsushima Director's Cut");     /* the prototype's first title */
		snprintf(t[1].name, sizeof t[1].name, "Title 1");
		t[0].tile = t[1].tile = -1;
		const struct pw_ctx ctx = { &f, &g, t, 2 };
		int bad = 0, judged = 0, moved = 0, oldc = 0, unknown = 0, menus = 0, uncut = 0;
		for (int k = 0; k < ns; k++) {
			struct state s;
			if (!pw_state_of(ps[k].name, &PS, &s)) {
				unknown++;
				continue;
			}
			unsigned under = 0;
			bad += pw_judge(&ctx, &ps[k], &s, 0, false, &judged, true, &under);
			moved += pw_judge(&ctx, &ps[k], &s, 8, false, NULL, false, NULL) > 0;
			oldc += pw_judge(&ctx, &ps[k], &s, 0, true, NULL, false, NULL) > 0;
			menus += s.pwr.at != POWER_CLOSED;
			uncut += under > 0;
		}
		CHECK(!bad && !unknown, "the power button against Edge: %d checks failed, %d states not known", bad, unknown);
		/* the words are launcher/power.h's (the prototype's PM, PMASK) */
		char *home = read_text("shell/design/home.html", NULL);
		static const char *const words[] = {
			"{ k: \"restart\", label: \"Restart\" }, { k: \"off\", label: \"Power off\" }",
			"\"Restart the console?\") + \" " POWER_RESTART_NOTE "\"", "\"Turn the console off?\"",
			"`Close ${t.name} and restart?`", "`Close ${t.name} and turn the console off?`", "\"" POWER_SAFE_OPEN "\" : \"" POWER_SAFE "\"",
			"\"" POWER_NOT_HERE "\"", "sent: \"Restarting...\"", "sent: \"Turning off...\"",
			"#status { right: 152px; }",
			".pwr { right: 96px; top: 50px; width: 48px; height: 48px; border-radius: 50%;",
			".pwr svg { width: 24px; height: 24px; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; }",
			"<path d=\"M12 3v9\"/><path d=\"M17.142 6.872a8 8 0 1 1-10.284 0\"/>",
			".smenu.umenu { right: 96px; top: 124px; width: 600px; }", ".umenu .uq { padding: 8px 20px 12px; color: var(--dim); }",
			".smenu .it { padding: 8px 20px; border-radius: 14px;",
		};
		int wfound = 0;
		for (unsigned i = 0; home && i < sizeof words / sizeof words[0]; i++) {
			const bool ok = strstr(home, words[i]) != NULL;
			CHECK(ok, "the power menu's rule %u is not in home.html: %s", i, words[i]);
			wfound += ok;
		}
		free(home);
		/* the icon's arc as the path says: its ends at 12 +- 8 sin 40, 13 - 8 cos 40 (17.142, 6.872) */
		CHECK(fabs(12 + PS_POWER_R * sin(PS_POWER_GAP * M_PI / 180) - 17.142) < 0.001 &&
		      fabs(13 - PS_POWER_R * cos(PS_POWER_GAP * M_PI / 180) - 6.872) < 0.001 &&
		      ps_inside(PS_POWER, 0, 12, 7) && !ps_inside(PS_POWER, 0, 12, 15) && ps_inside(PS_POWER, 0, 12, 21) &&
		      !ps_inside(PS_POWER, 0, 15, 5.5) && ps_inside(PS_POWER, 0, 4, 13),
		      "the power icon: the arc's ends, the line, the gap, the foot");

		/* ui_cut on made-up quads, every pixel of a 96 x 96 field: outside the box each pixel is covered by the same
		 * quads' texels in the same order as before, inside by none; a moving quad the box touches goes whole */
		{
			static struct ui_quad a[64], b[64];
			struct ui_list la = { a, 0, 64, false, 0, 0 }, lb = { b, 0, 64, false, 0, 0 };
			static const int qs[][6] = {    /* x, y, w, h, solid, moving */
				{ 0, 0, 96, 96, 1, 0 },         /* covers the box */
				{ 30, 30, 20, 20, 0, 0 },       /* inside it */
				{ 10, 10, 30, 30, 0, 0 },       /* its top left corner */
				{ 50, 50, 40, 40, 1, 0 },       /* its bottom right corner */
				{ 4, 40, 88, 6, 0, 0 },         /* across it, left to right */
				{ 44, 2, 5, 90, 0, 0 },         /* across it, top to bottom */
				{ 70, 4, 20, 12, 0, 0 },        /* clear of it */
				{ 20, 60, 40, 3, 0, 1 },        /* moving, touching it */
				{ 2, 80, 10, 10, 0, 1 },        /* moving, clear of it */
			};
			const int bx0 = 24, by0 = 24, bx1 = 64, by1 = 66;
			for (unsigned i = 0; i < sizeof qs / sizeof qs[0]; i++) {
				struct ui_quad q = { .x = qs[i][0], .y = qs[i][1], .w = qs[i][2], .h = qs[i][3], .u = 100 * (i + 1),
				                     .v = 7 * (i + 1), .solid = qs[i][4], .mv = qs[i][5] };
				ui_push(&la, q);
				ui_push(&lb, q);
			}
			ui_cut(&lb, bx0, by0, bx1, by1);
			int cut_bad = 0;
			for (int y = 0; y < 96; y++)
				for (int x = 0; x < 96; x++) {
					/* the texels drawn on this pixel, in order: before (less the moving quad that goes) and after */
					unsigned ta[64][2], tb[64][2], na = 0, nb2 = 0;
					for (unsigned i = 0; i < la.n; i++) {
						const struct ui_quad *q = &la.q[i];
						if (x < q->x || y < q->y || x >= q->x + q->w || y >= q->y + q->h || i == 7)
							continue;
						ta[na][0] = q->solid ? q->u : q->u + (unsigned)(x - q->x);
						ta[na++][1] = q->solid ? q->v : q->v + (unsigned)(y - q->y);
					}
					for (unsigned i = 0; i < lb.n; i++) {
						const struct ui_quad *q = &lb.q[i];
						if (x < q->x || y < q->y || x >= q->x + q->w || y >= q->y + q->h)
							continue;
						tb[nb2][0] = q->solid ? q->u : q->u + (unsigned)(x - q->x);
						tb[nb2++][1] = q->solid ? q->v : q->v + (unsigned)(y - q->y);
					}
					const bool in = x >= bx0 && x < bx1 && y >= by0 && y < by1;
					cut_bad += in ? nb2 != 0 : na != nb2 || memcmp(ta, tb, (size_t)na * sizeof ta[0]) != 0;
				}
			CHECK(!cut_bad && !lb.overflow && lb.n > la.n, "ui_cut: %d of 9216 pixels differ (%u quads from %u)", cut_bad,
			      lb.n, la.n);
			printf("power: ui_cut on %u quads gives %u, every pixel outside the box as before, none inside\n", la.n, lb.n);
		}

		/* the navigation by hand: the button past Settings' tab; ok opens the menu; left, right and the shoulders do
		 * nothing there; down, ok asks about Power off, the safe answer focused; ok closes with the focus still on
		 * the button; again ok, ok (Restart's question), down, ok: NAV_POWER once with Restart, then nothing answers;
		 * with no titles and no Settings rows the button is reached all the same, the section unchanged (the author,
		 * 2026-12-02: the directions move the bar's focus, never the section); down from it comes back on the tab it
		 * came from, down again enters the content; up from a tab reaches it; a shoulder leaves it; not signallable:
		 * ok does nothing, back closes */
		struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR, .set = &PS, .pwr_can = true };
		int nb = 0;
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_MOVED || !s.pwr_on || s.sec != SEC_SETTINGS;
		nb += ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_NONE || !s.pwr_on;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_MENU || s.pwr.sel != POWER_RESTART;
		nb += ui_nav(&s, 2, -1, 0, 0, false, false) != NAV_NONE || ui_nav(&s, 2, 1, 0, 0, false, false) != NAV_NONE ||
		      ui_nav(&s, 2, 0, 0, 1, false, false) != NAV_NONE || s.pwr.at != POWER_MENU || s.sec != SEC_SETTINGS;
		nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.pwr.sel != POWER_OFF;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_ASK || s.pwr.act != POWER_OFF ||
		      s.pwr.sel != 0;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_CLOSED || !s.pwr_on ||
		      s.zone != ZONE_BAR;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_MENU;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_ASK || s.pwr.act != POWER_RESTART;
		nb += ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_MOVED || s.pwr.at != POWER_MENU || s.pwr.sel != POWER_RESTART;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pwr.at != POWER_ASK;
		nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.pwr.sel != 1;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_POWER || s.pwr.at != POWER_SENT || s.pwr.act != POWER_RESTART;
		nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_NONE || ui_nav(&s, 2, 0, 0, 0, true, false) != NAV_NONE ||
		      ui_nav(&s, 2, 0, -1, 0, false, false) != NAV_NONE || s.pwr.at != POWER_SENT;
		struct state e = { .marked = -1, .open = -1, .zone = ZONE_BAR, .pwr_can = true };       /* no titles, no rows */
		nb += ui_nav(&e, 0, 1, 0, 0, false, false) != NAV_MOVED || ui_nav(&e, 0, 1, 0, 0, false, false) != NAV_MOVED ||
		      e.sec != SEC_HOME || e.pwr_on || bar_focused(&e) != SEC_SETTINGS;
		nb += ui_nav(&e, 0, 1, 0, 0, false, false) != NAV_MOVED || !e.pwr_on || e.sec != SEC_HOME;
		nb += ui_nav(&e, 0, 0, 0, 0, false, true) != NAV_MOVED || e.pwr.at != POWER_MENU;
		nb += ui_nav(&e, 0, 0, 0, 0, true, false) != NAV_MOVED || e.pwr.at != POWER_CLOSED || !e.pwr_on;
		nb += ui_nav(&e, 0, -1, 0, 0, false, false) != NAV_MOVED || e.pwr_on || e.sec != SEC_HOME ||
		      bar_focused(&e) != SEC_SETTINGS;
		/* Home's tab, up: the button; back from it: Home's tab with nothing to enter (no titles) */
		struct state u = { .marked = -1, .open = -1, .zone = ZONE_BAR, .pwr_can = true };
		nb += ui_nav(&u, 0, 0, -1, 0, false, false) != NAV_MOVED || !u.pwr_on || u.sec != SEC_HOME;
		nb += ui_nav(&u, 0, 0, -1, 0, false, false) != NAV_NONE || !u.pwr_on;
		nb += ui_nav(&u, 0, 0, 0, 0, true, false) != NAV_MOVED || u.pwr_on || u.zone != ZONE_BAR || u.bar_tab;
		nb += ui_nav(&u, 0, 1, 0, 0, false, false) != NAV_MOVED || bar_focused(&u) != SEC_LIBRARY ||
		      ui_nav(&u, 0, 0, 0, 0, true, false) != NAV_MOVED || bar_focused(&u) != SEC_HOME ||
		      ui_nav(&u, 0, 0, 0, 0, true, false) != NAV_NONE;
		/* ok on another tab with nothing in it: that section, the focus on its tab */
		nb += ui_nav(&u, 0, 1, 0, 0, false, false) != NAV_MOVED || ui_nav(&u, 0, 0, 0, 0, false, true) != NAV_MOVED ||
		      u.sec != SEC_LIBRARY || u.zone != ZONE_BAR || u.bar_tab || bar_focused(&u) != SEC_LIBRARY;
		struct state d = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR, .set = &PS, .pwr_on = true };
		nb += ui_nav(&d, 2, 0, 1, 0, false, false) != NAV_MOVED || d.zone != ZONE_BAR || d.pwr_on ||
		      bar_focused(&d) != SEC_SETTINGS;
		nb += ui_nav(&d, 2, 0, 1, 0, false, false) != NAV_MOVED || d.zone != ZONE_CONTENT || d.pwr_on;
		nb += ui_nav(&d, 2, 0, -1, 0, false, false) != NAV_MOVED || d.zone != ZONE_BAR || d.pwr_on;
		nb += ui_nav(&d, 2, 0, -1, 0, false, false) != NAV_MOVED || d.zone != ZONE_BAR || !d.pwr_on;
		nb += ui_nav(&d, 2, 0, 0, -1, false, false) != NAV_MOVED || d.sec != SEC_LIBRARY || d.pwr_on;
		struct state n = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_BAR, .set = &PS, .pwr_on = true };
		nb += ui_nav(&n, 2, 0, 0, 0, false, true) != NAV_MOVED || n.pwr.at != POWER_MENU;
		nb += ui_nav(&n, 2, 0, 0, 0, false, true) != NAV_NONE || ui_nav(&n, 2, 0, 1, 0, false, false) != NAV_NONE ||
		      n.pwr.at != POWER_MENU;
		nb += ui_nav(&n, 2, 0, 0, 0, true, false) != NAV_MOVED || n.pwr.at != POWER_CLOSED;
		CHECK(!nb, "the power button's navigation by hand: %d steps wrong", nb);
		printf("power: %d states of pwr-1920.txt, %d checks against Edge and the scene, %d of %u rules in the prototype, "
		       "the navigation by hand\n", ns, judged, wfound, (unsigned)(sizeof words / sizeof words[0]));

		/* control: the question as POWER_CTL_ASK_ON_ACT leaves it (reached by the rules: open, ok), against Edge's */
		int onact = 0;
		for (int k = 0; k < ns; k++)
			if (!strcmp(ps[k].name, "ask restart")) {
				struct state c0, c1;
				pw_state_of(ps[k].name, &PS, &c0);
				c1 = c0;
				power_open(&c0.pwr);
				power_nav(&c0.pwr, true, 0, false, true);
				CHECK(!pw_judge(&ctx, &ps[k], &c0, 0, false, NULL, true, NULL), "the question reached by the rules");
				power_ctl = POWER_CTL_ASK_ON_ACT;
				power_open(&c1.pwr);
				power_nav(&c1.pwr, true, 0, false, true);
				power_ctl = POWER_CTL_NONE;
				onact = pw_judge(&ctx, &ps[k], &c1, 0, false, NULL, false, NULL) > 0;
			}
		const int c1 = oldc == ns && ns > 0, c2 = onact, c3 = uncut == menus && menus > 0, c4 = moved == ns && ns > 0;
		printf("control power-old-corner  %s (%d of %d states fail with the pill at the right margin)\n",
		       c1 ? "seen" : "NOT SEEN", oldc, ns);
		printf("control power-ask-on-act  %s (the question opened on its action row fails against Edge's)\n",
		       c2 ? "seen" : "NOT SEEN");
		printf("control power-uncut       %s (%d of %d menus: the closed scene has the section's quads in the box)\n",
		       c3 ? "seen" : "NOT SEEN", uncut, menus);
		printf("control power-menu-moved  %s (%d of %d states fail with Edge's boxes 8 px down)\n", c4 ? "seen" : "NOT SEEN",
		       moved, ns);
		seen += c1 + c2 + c3 + c4;
		free(pt);
	}

	/* 35b. Nothing of the view under Options' menu nor the GPU clock's list */
	{
		const struct lib_geom g = lib_geom_for(1080);
		static const unsigned ws[2] = { 1920, 2560 };
		static const float es[4] = { 1.0f, 0.0f, 0.4f, 0.9f };
		unsigned scenes = 0, bad = 0, uncut = 0, scut = 0, moves = 0, nmoves = 0, lists = 0, luncut = 0, lplain = 0, in, out;
		struct set_opt o[PAGE_OPTS];
		const struct state cap = mu_state(false, MU_TITLES - 1, 0, 1.0f, 0);
		CHECK(page_opts(&cap, MU_TITLES, o) == 1 && o[0].k == SET_ACT_RATE_CAP,
		      "Options over title %u: not the frame-rate cap alone", MU_TITLES - 1);
		for (unsigned k = 0; k < 2 * MU_TITLES * 4; k++) {
			const unsigned w = ws[k & 1], ti = (k >> 1) % MU_TITLES, r = k / (2 * MU_TITLES);
			const float e = es[r];
			const struct state s = mu_state(false, ti, ti == MU_TITLES - 1 ? 0 : (k + r) % 3, e, 0);
			const bool ok = mu_judge(&f, &g, w, &s, &s, 0, &in, &out);
			CHECK(ok && !in && !out, "Options over title %u, %u wide, the rise at %.1f: %u pixels in its box not the menu's "
			      "alone, %u outside changed", ti, w, (double)e, in, out);
			bad += !ok || in || out;
			scenes++;
			mu_judge(&f, &g, w, &s, &s, POPT_CTL_NO_CUT, &in, &out);
			uncut += in > 0;
			mu_judge(&f, &g, w, &s, &s, POPT_CTL_CUT_SCRIM, &in, &out);
			scut += in > 0;
			if (e < 1.0f && ti != MU_TITLES - 1) {   /* the lower box of the cap alone may have no glyph across its edge */
				mu_judge(&f, &g, w, &s, &s, POPT_CTL_RISE_MOVES, &in, &out);
				moves += out > 0;
				nmoves++;
			}
		}
		for (unsigned k = 0; k < 4; k++) {
			const unsigned w = ws[k & 1], rows = k & 2 ? GCR_CTL_ROWS_UNDER : 0;
			const struct state s = mu_state(true, 0, k, 1.0f, rows), u = mu_state(true, 0, k, 1.0f, rows | GCR_CTL_NO_CUT);
			const bool ok = mu_judge(&f, &g, w, &s, &u, 0, &in, &out);
			CHECK(ok && !in && !out, "the GPU clock's list, %u wide%s: %u pixels in its box not the list's alone, %u outside "
			      "changed", w, rows ? ", the rows under it drawn" : "", in, out);
			bad += !ok || in || out;
			mu_judge(&f, &g, w, &u, &u, 0, &in, &out);
			if (rows) {
				lists++;
				luncut += in > 0;
			} else {
				lplain += in > 0;
			}
		}
		printf("menus over a view: %u scenes of Options and 4 of the GPU clock's list, %u wrong; as Settings draws it (no "
		       "rows under the list), %u of 2 have something there to cut\n", scenes, bad, lplain);
		const int c1 = uncut == scenes, c2 = nmoves && moves == nmoves, c3 = luncut == lists,
		          c4 = scut == scenes;
		printf("control options-uncut      %s (%u of %u scenes: the page in the menu's box)\n", c1 ? "seen" : "NOT SEEN",
		       uncut, scenes);
		printf("control options-rise-moves %s (%u of %u scenes in the rise: the page gone outside the box)\n",
		       c2 ? "seen" : "NOT SEEN", moves, nmoves);
		printf("control gclk-uncut         %s (%u of %u scenes: the rows in the list's box)\n", c3 ? "seen" : "NOT SEEN",
		       luncut, lists);
		printf("control options-scrim-cut  %s (%u of %u scenes: the page's scrim gone from the menu's box)\n",
		       c4 ? "seen" : "NOT SEEN", scut, scenes);
		seen += c1 + c2 + c3 + c4;
	}

	/* 36. Settings > Power against Edge (spw-1920.txt): the rows, the question in their place, the line once sent,
	 * the panel and the hints; the scene; the navigation by hand */
	{
		char *pt = read_text("shell/design/measure/spw-1920.txt", NULL);
		CHECK(pt, "shell/design/measure/spw-1920.txt (measure.ps1 -Script spw.mjs)");
		static struct sp_state ss[SP_STATES];
		const int ns = pt ? sp_parse(pt, ss) : 0;
		CHECK(ns == SP_STATES, "spw-1920.txt: %d states, %d expected", ns, SP_STATES);
		const struct lib_geom g = lib_geom_for(1080);
		static struct settings CAN, OFF;
		const struct sys_facts cf = { .power_can = true }, of = { .power_can = false };
		settings_build(&cf, &CAN);
		settings_build(&of, &OFF);
		struct title t[2];
		memset(t, 0, sizeof t);
		snprintf(t[0].name, sizeof t[0].name, "Ghost of Tsushima Director's Cut");     /* the prototype's first title */
		snprintf(t[1].name, sizeof t[1].name, "Title 1");
		t[0].tile = t[1].tile = -1;
		const struct pw_ctx ctx = { &f, &g, t, 2 };
		int bad = 0, judged = 0, moved = 0, unknown = 0;
		for (int k = 0; k < ns; k++) {
			struct state s;
			if (!sp_state_of(ss[k].name, &CAN, &OFF, &s)) {
				unknown++;
				continue;
			}
			bad += sp_judge(&ctx, &ss[k], &s, 0, &judged, true);
			moved += sp_judge(&ctx, &ss[k], &s, 8, NULL, false) > 0;
		}
		CHECK(!bad && !unknown, "Settings > Power against Edge: %d checks failed, %d states not known", bad, unknown);
		/* the rows are the power menu's items in its order, the rail's last category, each note within the panel */
		CHECK(CAN.power_cat == CAN.ncat - 1 && CAN.cat[CAN.power_cat].n == POWER_NACTS && OFF.power_cat == CAN.power_cat &&
		      !strcmp(CAN.cat[CAN.power_cat].row[POWER_OFF].label, power_label[POWER_OFF]) &&
		      !strcmp(OFF.cat[OFF.power_cat].row[POWER_RESTART].value, POWER_NOT_HERE),
		      "Power's category: the last of %u, %u rows", CAN.ncat, CAN.cat[CAN.power_cat].n);
		const int nav = sp_nav_bad(&CAN, &OFF, POWER_CTL_NONE);
		CHECK(!nav, "Settings > Power's navigation by hand: %d steps wrong", nav);
		printf("settings power: %d states of spw-1920.txt, %d checks against Edge and the scene, the navigation by hand\n",
		       ns, judged);

		/* controls: Edge's boxes 8 px down; the question reached by the rules (ok on Restart's row) with the action
		 * focused (POWER_CTL_ASK_ON_ACT) against Edge's; the rules without the question (POWER_CTL_NO_ASK) and with
		 * the rows running where nothing can be signalled (POWER_CTL_OFF_RUNS) against the navigation by hand */
		int onact = 0;
		for (int k = 0; k < ns; k++)
			if (!strcmp(ss[k].name, "ask restart")) {
				struct state c0, c1;
				sp_state_of("rows 0", &CAN, &OFF, &c0);
				c1 = c0;
				ui_nav(&c0, 2, 0, 0, 0, false, true);
				CHECK(!sp_judge(&ctx, &ss[k], &c0, 0, NULL, true), "Settings > Power's question reached by the rules");
				power_ctl = POWER_CTL_ASK_ON_ACT;
				ui_nav(&c1, 2, 0, 0, 0, false, true);
				power_ctl = POWER_CTL_NONE;
				onact = sp_judge(&ctx, &ss[k], &c1, 0, NULL, false) > 0;
			}
		const int c1 = moved == ns && ns > 0, c2 = onact, c3 = sp_nav_bad(&CAN, &OFF, POWER_CTL_NO_ASK) > 0,
		          c4 = sp_nav_bad(&CAN, &OFF, POWER_CTL_OFF_RUNS) > 0;
		printf("control spw-moved         %s (%d of %d states fail with Edge's boxes 8 px down)\n", c1 ? "seen" : "NOT SEEN",
		       moved, ns);
		printf("control spw-ask-on-act    %s (the question opened on its action row fails against Edge's)\n",
		       c2 ? "seen" : "NOT SEEN");
		printf("control spw-no-ask        %s (ok on a row acting at once fails the navigation by hand)\n",
		       c3 ? "seen" : "NOT SEEN");
		printf("control spw-off-runs      %s (a row asking where nothing can be signalled fails the navigation by hand)\n",
		       c4 ? "seen" : "NOT SEEN");
		seen += c1 + c2 + c3 + c4;
		free(pt);
	}

	/* 37. The design grid on a screen narrower than 16:9 (layout.h ui_grid_h): fitted and centred on 16:10 and 5:4;
	 * on 16:9 and wider the grid's geometry the old one's (fit_geom; the drawing there is pinned by the sections
	 * above at 1920 x 1080 and their unedited expected values, not here) */
	{
		const unsigned narrow[3][2] = { { 1920, 1200 }, { 1280, 800 }, { 1280, 1024 } };
		size_t rlen = 0;
		char *raw = read_text("shell/font/ui.r8", &rlen);       /* the canvas draws from the font's atlas */
		struct ui_font fa = f;
		fa.atlas = (const void *)raw;
		int nbad = 0;
		const int gbad = fit_geom(true);
		if (!raw || rlen != (size_t)f.h->atlas_w * f.h->atlas_h) {
			nbad++;
			printf("FAIL: fit: shell/font/ui.r8 (make -C shell first)\n");
		} else {
			for (unsigned i = 0; i < 3; i++) {
				nbad += fit_bad(&fa, narrow[i][0], narrow[i][1], true) +
				        fit_dlg_bad(&fa, narrow[i][0], narrow[i][1], true);
			}
		}
		CHECK(!nbad, "fit: %d failures on 1920x1200, 1280x800 and 1280x1024", nbad);
		CHECK(!gbad, "fit: %d sizes with the grid's geometry off (7 sizes 16:9 and wider, and 1360x768)", gbad);
		printf("fit: %d states, the OSK's panel, the Home menu, the message and save dialogs inside 1920x1200, "
		       "1280x800 and 1280x1024, centred; the grid as tall as the screen with the old side bands on 1280x720, "
		       "1366x768, 1920x1080, 2560x1080, 2560x1440, 3440x1440, 3840x2160; 765 lines, bands 1 and 2, on "
		       "1360x768\n", FIT_NST);
		ui_grid_ctl = UI_GRID_CTL_BY_H;
		const int cb = raw ? fit_bad(&fa, 1920, 1200, false) : 0, cd = raw ? fit_dlg_bad(&fa, 1920, 1200, false) : 0,
		          cg = fit_geom(false);
		ui_grid_ctl = UI_GRID_CTL_BY_W;
		const int cw = fit_geom(false);
		ui_grid_ctl = 0;
		free(raw);
		printf("control grid-by-height   %s (the grid scaled by the height alone on 1920x1200: %d failures, and "
		       "%d of the 2 dialogs; %d of 1 geometry, 1360x768)\n", cb > 0 && cd == 2 && cg == 1 ? "seen" : "NOT SEEN",
		       cb, cd, cg);
		seen += cb > 0 && cd == 2 && cg == 1;
		printf("control grid-by-width    %s (the grid scaled by the width alone: %d of the 2 geometries wider than "
		       "16:9, 2560x1080 and 3440x1440)\n", cw == 2 ? "seen" : "NOT SEEN", cw);
		seen += cw == 2;
	}

	/* the hints of the scenes above (hints_ok, hint_shape_ok) */
	const int s_hr = hint_n > 0 && hint_swap_seen == hint_n, s_hm = hint_n > 0 && hint_moved_seen == hint_n;
	printf("hints: %d drawn hints with their role's shape in place\n", hint_n);
	printf("control hint-roles     %s (the circle and the cross wanted in each other's place: %d of %d fail)\n",
	       s_hr ? "seen" : "NOT SEEN", hint_swap_seen, hint_n);
	printf("control hint-moved     %s (each shape looked for one pixel right: %d of %d fail)\n", s_hm ? "seen" : "NOT SEEN",
	       hint_moved_seen, hint_n);
	seen += s_hr + s_hm;
	printf("ui_layout_test: %d check failures, %d/%d controls seen\n", fails, seen, NCONTROLS);
	free(afn);
	free(md);
	free(mt);
	return fails || seen != NCONTROLS ? 3 : 0;
}
