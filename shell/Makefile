# SPDX-License-Identifier: MIT
# Project Ariel - Phase 7: the console shell (README.md). The MVP slice on the current Bazzite
# (docs/ROADMAP.md, section 2a).
#
# Input (sdk/PROPOSAL-input.md):
#   pad_test      CPU, no device: the evdev -> pad state translator with the press order recorded
#                 on the board, and its controls
#   pad_sony_test CPU, no device: the playstation table, the touch pad click from the sibling
#                 Touchpad node, Create as a system button (sdk/PROPOSAL-sony-pads.md), its controls
#   pad_sdl_test  CPU, no device: a pad of no driver table read through SDL's controller database
#                 (sdk/PROPOSAL-sdl-pads.md): CRC, GUID, matching, index lists, the PS5 bits; its
#                 controls are builds of sdk/src/pad.c with ARIEL_PAD_SDL_MUTATION 1..10 (check-pad-sdl)
#   pad_dump      the board: reads pad 0 through the SDK (tests/plans/shell-pad.tests)
# The launcher's 2D layer (sdk/PROPOSAL-launcher.md):
#   ui_cpu_test   CPU: layout, vertices and the reference by hand, and its controls
#   ui_layout_test  CPU: launcher/layout.h's tokens and anchors against DESIGN.md and the prototype's
#                 measured text (design/measure/home-1920.txt), the Home scene, and its controls
#   ui_test       the board, offscreen: the scene judged per pixel (tests/plans/shell.tests)
#   ariel_launcher  the launcher on screen (launcher/launcher.c, tests/plans/shell-kms.tests)
#   pad_ctl_test  CPU: launcher/pad_ctl.h, the launcher's remote control channel (--pad-control or
#                 /run/ariel/launcher-control) over system/libs/pad_control.c: every pad read through its
#                 wrapper, the opt-in file, press / not-read / idle, the real pad OR the injected one,
#                 status, frame (the overlay plane composed), end; with controls (PAD_CTL_MUTATION 1..4,
#                 6..9, a read around the wrapper)
# The library (sdk/PROPOSAL-game-library.md): the titles of a folder with their covers
#   png_test      CPU: launcher/png.h against PNGs the test writes (every colour type and filter),
#                 the area resample, and its controls
#   param_test    CPU: launcher/param.h on param.json documents, and its controls
#   played_test   CPU: launcher/played.h, the record of the last time each title was played and the Home row's
#                 order made from it, on files under /tmp, with controls
#   title_opts_test CPU: launcher/title_options.h, the per-title options the user chose (the frame-rate cap,
#                 sdk/PROPOSAL-frame-rate-cap.md 2A, 3A): the file under /tmp, its safe write, the status page's
#                 word and a library title's command line, with controls (mutations by hand)
#   on_screen_test CPU: launcher/on_screen.h, what PID 1 is told (no monitor, the first frame), with controls
#   picture_test  CPU: launcher/picture.h on sdk/src/display.c, the picture for each mode, a refused scaling, with controls
#   patches_tune_test CPU: launcher/patches_tune.h, the Patches screen over title_tune.h's real functions and files;
#                 check-patches-tune runs it and its controls
#   title_tune_test CPU: launcher/title_tune.h and title_tune_look.h, a title's Patches (sdk/PROPOSAL-title-speed-options.md
#                 step 4): the rows, the choices, the look on its job, the hashes kept, the start's words, the answer to it; check-title-tune
#                 runs it and its controls; check-title-answer the launcher's code against a real ariel-run
#   appdb_test    CPU: launcher/appdb.h, the launcher's reader and writer of the PS5's app.db and appinfo.db
#                 (SQLite, sdk/PROPOSAL-appdb.md), on files under /tmp, with controls
#   ui_img_fs.asb the covers' pixel shader (shell/ui_img.frag, aco/ui_img_fs.*)
#   ui_shafts_fs.asb the light shafts' pixel shader (shell/ui_shafts.frag, aco/ui_shafts_fs.*, launcher/shafts.h)
#   ui_dust_vs.asb, ui_dust_fs.asb the marine dust's shaders (shell/ui_dust.vert / .frag, aco/ui_dust_*, launcher/dust.h)
#   ui_move_vs.asb the eased move's VS for the launcher's quads (shell/ui_move.vert, aco/ui_move_vs.*, launcher/move.h)
#   ui_move_fs.asb, ui_move_img_fs.asb its pixel shaders with a window's mask (shell/ui_move.frag / ui_move_img.frag,
#                 aco/ui_move_*fs.*; the Library grid's .gridwrap mask-image)
#   ui_blur_across.asb, ui_blur_comp.asb the blurred backdrop's two compute passes (shell/ui_blur_*.comp,
#                 aco/ui_blur_*; launcher/backdrop.h back_blur_ref the CPU's, launcher/ui_gpu.h ui_gpu_record_blur)
#   blur_test     the board, offscreen: the two passes in both slots judged per byte against back_blur_ref
#                 (tests/plans/shell.tests)
# The title launch (sdk/PROPOSAL-title-launch.md):
#   title_image_test CPU: a title installed as a disk image (launcher/title_exe.h, title_image.h): listed by the
#                 library, registered, not called damaged, mounted for its run by a stand-in, with controls
#   pkg_list_test CPU: launcher/pkg_list.h, the Package Installer's list, on packages of pkg-make through the real pkg-check and
#                 one that lies, with controls
#   pkg_queue_test CPU: launcher/pkg_queue.h, the Package Installer's queue, on a stand-in of ariel_copy (the test itself), and
#                 on the real one with a package of pkg-make, with controls
#   pkg_place_test CPU: launcher/pkg_place.h, Settings' Installation Location, on drives said by a file, and handed to the queue and the real
#                 ariel_copy, with controls; on FAT volumes on loop devices where they can be mounted (docker run --privileged)
#   pkg_wire_test CPU: launcher/pkg_wire.h, the three of them as the launcher turns them and the page asks, on a stand-in of ariel_copy (the
#                 test itself), its texts against the contract's file, and the order of launcher.c's calls, with controls
#   pkg_screen_test CPU: launcher/pkg_screen.h, the words and the rules of the installer's page and of the Installation Location's, on
#                 made views, the real queue's own refusals and random input, with controls
#   title_test    CPU: launcher/title.h with stand-in children and a scripted clock,
#                 ARIEL_DISPLAY_FD in the SDK, and their controls
# The Home menu over a title (sdk/PROPOSAL-home-menu-over-title.md):
#   lease_test    CPU: launcher/lease.h's lease objects against a model of the kernel's lease
#                 rules and of amdgpu's planes (the overlay stays the launcher's), and its controls
#   hud_test      CPU: launcher/hud.h, the performance HUD's model from a scripted title's frame
#                 records (sdk/PROPOSAL-frame-telemetry.md 3A), launcher/hud_draw.h's drawing of
#                 it, launcher/hud_live.h's step (the launcher's HUD thread, the Home menu's layer and a title's keyboard, message and save data dialogs it writes, the machine's readings: temperature, clock, CUs), GPU %, and their controls (--png <dir>:
#                 the levels over a stand-in picture, the keyboard and the menu over it at 1920 and 2560 x 1080)
#   menu_test     CPU: launcher/home_menu.h, the menu's rules and the status page it writes (the
#                 frame-rate cap row's store and publish too), and the drawing's contract of
#                 launcher/home_menu_draw.h (the UI track's), with controls
#   osk_test      CPU: launcher/osk.h, the on-screen keyboard's rules (DESIGN.md "On-screen
#                 keyboard", the prototype's key test), with controls
#   osk_pad_test  CPU: launcher/osk_pad.h, the pad onto a title's text field (launcher/osk.h,
#                 launcher/dialog_host.h), and the overlaid bit's union of the menu and the dialog, with controls
#   osk_move_test CPU: launcher/osk_move.h, the right stick moving a title's keyboard, with controls
#   osk_draw_test CPU: launcher/osk_draw.h, the on-screen keyboard's drawing (the UI track's) over
#                 the states osk.h reaches, with controls (--png <dir>: previews over a stand-in picture)
#   msg_draw_test CPU: launcher/msg_draw.h, a title's message and error dialogs' drawing (the UI
#                 track's) over launcher/dialog_host.h's states, with controls (--png <dir>: previews)
#   save_draw_test CPU: launcher/save_draw.h, a title's save data dialog's drawing (the UI track's),
#                 and launcher/save_list.h, the saves' details read on a tree under /tmp, with
#                 controls (--png <dir>: previews)
#   msg_pad_test  CPU: launcher/msg_pad.h, the pad onto a title's message and error dialogs (built on
#                 launcher/osk_pad.h, through launcher/dialog_host.h), with controls
#   hold_test     CPU: launcher/hold.h, the order of the screen hand-over with a title kept open
#                 behind Home against a model of the runtime's flip worker, with controls
#   power_test    CPU: launcher/power.h, Restart and Power off: the menu's rules, the guard on PID 1
#                 and the signals, against a made-up system and a recording kill(), with controls
#   home_open_test CPU: launcher/home_open.h, the launcher's frame on Home with the title kept
#                 open (the pad through the menu's rules, Options, the mark), with controls
#   reg_sched_test CPU: launcher/register.h's scheduler (changes, the wait, the full scan suspended
#                 while a title runs) on a made-up clock, against a plain model, and on real folders
#                 under /tmp (inotify), with controls and its mutants (REG_SCHED_MUTATION 1..6)
#   reg_usb_test  CPU: launcher/register.h's USB and /mnt/ext1 roots (ShadowMountPlus's defaults,
#                 /mnt/ext0 left out) and its lost-source rule, on folders under /tmp, with controls
#   copy_run_test CPU: launcher/copy_run.h, the launcher's side of ariel_copy (its pipe, its lines, its end, the
#                 cancel) against a fake helper (the test itself), and launcher/copy_wait.h (the wait for the error
#                 report, the failed runs' log), a delete's question (launcher/copy_nested.h) and the damaged titles
#                 (launcher/damaged.h), with controls; its last check runs the real ariel_copy
#   copy_draw_test CPU: the title page while its title copies (launcher/home.h page_copy_draw, the nav), pixel and
#                 quad checks, with controls (--png <dir>: previews)
#   copy_show_test CPU: the copy outside its page (Home's card chip, the Library cover's bar, the end's notification
#                 banner and its time, launcher/copy_shapes.h), pixel and quad checks, with controls (--png <dir>: previews)
#   copy_store_test CPU: Settings > Storage's titles and their Delete (the question, the greyed cover, the folder
#                 passed, the run's value) and Delete on every storage, pixel and quad checks, with controls (--png <dir>: previews)
#   wgp_screen_test CPU: Settings > Advanced, the WGP map (launcher/wgp_screen.h, launcher/wgp_draw.h) on states read
#                 from files under /tmp through system/libs/wgp_map.h, pixel and quad checks, with controls (--png <dir>:
#                 previews)
#   report_run_test CPU: launcher/report_run.h, the launcher's side of ariel_report (the target, the command line,
#                 the result, Save's decisions, the cancel, the exit) against a fake helper and the real program,
#                 with controls
#   ariel_report  the error report's zip (sdk/PROPOSAL-error-reports.md, zipw.h); report_test.sh its CPU test on
#                 a tree under /tmp, with controls (ariel_report_ctl: ARIEL_REPORT_TEST_FAULT crc, cdir, ldate, month, cap, bin;
#                 the privacy rules off: noipv4, noipv6, nomac, nouniq, noserial, nopass, nokey; precut; openend;
#                 the reports folder, step 4a: oldsig, nosweep, mtime, namesort, nokeep, nosuffix, nousbcheck)
#   ariel-system-update  a new ArielOS version found and fetched from the GitHub releases or a USB drive (sdk/PROPOSAL-system-update*.md;
#                 needs libcurl and libcrypto); update_manifest_test: its manifest's reader (update_manifest.h);
#                 system_update_test.py: the program against HTTPS servers on 127.0.0.1, certificates by update_certs,
#                 no internet, and on folders in place of the drives, with controls (check-system-update)
#   update_run_test CPU: launcher/update_run.h and system/libs/update_state.h, the launcher's side of it (the state, the
#                 failures, the check at start, "the previous system came back"), against a stand-in; each check has a control
#   gclk_row_test  CPU: Settings > Advanced, the GPU clock and the temperature limit (launcher/gclk_row.h) from files
#                  in a folder under /tmp, the launcher's path, with controls (--png <dir>: previews)
#   update_screen_test CPU: Settings > System > System Software (launcher/update_screen.h rules, launcher/update_draw.h drawing)
#   pkg_draw_test  CPU: Settings' Package Installer and Installation Location drawn (launcher/pkg_draw.h, pkg_shapes.h) on the sample
#                  states of launcher/pkg_sample.h; their words and rules: pkg_screen_test
#   about_test     CPU: Settings > System's About rows, the open-source list and the licence reader (launcher/about_screen.h,
#                  launcher/about_draw.h, fed by about_samples.h: the stand-in's samples in main's struct), quad
#                  checks, with controls (--png <dir>: previews)
#   about_data_test CPU: launcher/about.h, the About data read from the image (sdk/PROPOSAL-about-data.md step 2) on
#                  fake roots under /tmp: the version and commit, the contributors, the list, its 64 cap, malformed lines,
#                  the licence name cut with an ellipsis; its controls built with -DABOUT_DATA_CTL=1 .. 1024 (check-about-data)
#   notify_test    CPU: launcher/notify.h, the system's notifications: the store and the pop-up queue
#                  (sdk/PROPOSAL-notifications.md step 1), on a made-up clock, with controls (NOTIF_CTL_*)
#   notif_draw_test CPU: launcher/notif_draw.h, the notification banner, the corner card (step 2): the place apart
#                  from the HUD's corners, the lines in the plate, Show Preview off, the motion, each type's icon, the
#                  shadow and its reach, the Home cue, the message's two lines and "...", the source's icon, with
#                  controls (NB_CTL_*; --png <dir>: previews; --wired <dir>: the banner as the launcher draws it,
#                  through scene_boot; --ref <dir>: the same after the console's capture of 2026-12-22)
#   notif_set_test CPU: Settings > Notifications (launcher/notif_set.h): the rows from the user's files, the
#                  adjustment and its write, the one-press toggle, Allow Pop-Up, Show Preview and Display Time in the
#                  store and the banner, the per-type "during games" rows, with controls (--png <dir>: previews)
#   notif_list_test CPU: the notification list (step 5): launcher/notif_list.h's rules, Do Not Disturb, Square, Delete
#                  All, the bar's bell (its counter, its focus, its panel: launcher/notif_list_draw.h, GPU quads) and the
#                  Home menu's bell over a title (launcher/home_menu_draw.h, the CPU), with controls (--png <dir>: previews)
#   notif_live_test CPU: the banner over a running title (step 4): launcher/notif_live.h, the store's quiet types and the
#                  HUD thread's layer (launcher/hud_live.h, launcher/notif_draw8.h): drawn there, the per-type gate,
#                  Allow Pop-Up, apart from the HUD at every corner, size and mode, the order with the Home menu and a
#                  title's keyboard, a pop-up crossing the title's start and `seen`, the pace and the writes, no wait,
#                  a title's own icon (the launcher's scaled card) and a system post's type icon, with controls (run from shell/; --png <dir>: previews)
#   icons_test     CPU: launcher/icons.h, the system's icon set (DESIGN/icons.md): each icon in its box, every pair
#                  distinct, the stroke weight within the set's rule, the gallery lists them, with controls
#                  (ICON_CTL_*; --png <dir>: the gallery sheet and one image per icon)
#   usb_sign_test  CPU: the status pill's USB sign and its result toasts (launcher/usb_sign.h, on states it fills in
#                  launcher/usb_state.h's struct), pixel and quad checks, with controls (--png <dir>: previews)
#   usb_state_test CPU: launcher/usb_state.h, the drives' reading state (sdk/PROPOSAL-usb-state.md step 1) from
#                  usb-mount's slot files in a folder under /tmp (inotify), SCANNING to DONE, the count by drive, the
#                  immediate scan on register.h's scheduler, with controls (USB_STATE_CTL_*)
#   slow_drive_test CPU: drives whose calls do not return, return late or fail (docs/slow-drives.md), held by a seccomp
#                  supervisor, through the launcher's jobs (launcher/slow_io.h): the menu loop's turn time, with controls;
#                  menu_calls.py: the source check of the file calls against that document's table
#   usb_reg_test   CPU: launcher/usb_reg.h, the launcher's wiring of that state (step 2) in launcher.c's order on a root
#                  under /tmp with register.h's real scheduler and watches and usb_sign.h's toasts: boot, plug, replug,
#                  a plug under a title, with controls (USB_REG_CTL_*, 2B)
# Audio out (sdk/PROPOSAL-audio.md):
#   audio_test    CPU, no device: the port against a fake PCM device, and its controls
#   tone          the board: a tone through the port, rate / interval / underruns
#                 (tests/plans/shell-audio.tests, with with_audio_device.sh)
#   ui_vs.asb / ui_fs.asb  from the versioned ACO outputs in aco/ (tools/shaderc, ariel-mesa)
#   font/ui.r8    the linear atlas rebuilt with tools/fontc from the image's font (the reference's
#                 texels); font/ui.afn and font/ui.atx are versioned (tools/fontc/README.md)
#   font/hud.r8   the performance HUD's linear atlas (its own 11 styles, drawn on the CPU only),
#                 from the same fontc run; font/hud.afn is versioned
#
#   make            programs, blobs, the linear atlas
#   make check      CPU only: pad_test, pad_sony_test, pad_sdl_test and its controls, ui_cpu_test, ui_layout_test, ui_test --ref-only, the rebuilt table = the
#                   versioned one, title_test, lease_test, hud_test, menu_test, osk_test, osk_draw_test, msg_draw_test, save_draw_test, dialog_test, osk_pad_test, osk_move_test, msg_pad_test, hold_test, home_open_test,
#                   audio_test, png_test,
#                   param_test, played_test, title_opts_test, title_tune_test, patches_tune_test and their controls, appdb_test, dialog_host_run_test, pad_ctl_test and its controls

CC      ?= gcc
SDK     := ../sdk
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -I$(SDK)/include -I.
PKGS    := libdrm libdrm_amdgpu
LDLIBS  += $(SDK)/build/libariel.a $(shell pkg-config --libs $(PKGS)) -lm
PACK    := python3 ../tools/asb_pack.py
FONTC   := ../tools/fontc

PROGS   := patches_test patches_tune_test slow_drive_test notify_test notif_draw_test notif_set_test notif_live_test notif_list_test icons_test pad_ctl_test about_test update_screen_test about_data_test usb_sign_test usb_state_test usb_reg_test ariel_copy ariel_report ariel_report_ctl ariel-system-update update_manifest_test update_certs update_run_test report_run_test copy_run_test copy_draw_test copy_show_test copy_store_test wgp_screen_test gclk_row_test pad_test pad_sony_test pad_sdl_test pad_dump ui_cpu_test ui_layout_test ui_test blur_test ariel_launcher title_test title_image_test pkg_list_test pkg_queue_test pkg_place_test pkg_wire_test pkg_screen_test pkg_draw_test lease_test hud_test menu_test osk_test osk_draw_test msg_draw_test save_draw_test dialog_test osk_pad_test osk_move_test msg_pad_test hold_test home_open_test audio_test tone png_test param_test reg_sched_test reg_usb_test run_end_test on_screen_test picture_test power_test played_test title_opts_test title_tune_test appdb_test ariel-dialog-host dialog_host_run_test
BLOBS   := ui_vs.asb ui_fs.asb ui_img_fs.asb ui_shafts_fs.asb ui_dust_vs.asb ui_dust_fs.asb ui_move_vs.asb \
          ui_move_fs.asb ui_move_img_fs.asb ui_blur_across.asb ui_blur_comp.asb
UI_H    := launcher/ui.h launcher/ui_gpu.h launcher/backdrop.h launcher/shafts.h launcher/dust.h launcher/move.h launcher/afn.h launcher/patches.h launcher/patches_sample.h ../tests/graphics/blend_ref.h
LIB_H   := launcher/library.h launcher/pkg_shapes.h launcher/shadow.h launcher/place.h launcher/slow_at.h launcher/title_exe.h launcher/slow_io.h launcher/copy_shapes.h launcher/icons.h launcher/usb_sign.h launcher/usb_state.h launcher/brand.h launcher/prompt.h launcher/pill.h launcher/png.h launcher/param.h ../system/libs/title_id_rule.h
HOME_H  := launcher/home.h launcher/patches_draw.h launcher/rate_cap_text.h launcher/layout.h launcher/backdrop.h launcher/page_shapes.h launcher/dirsize.h launcher/settings.h launcher/nest_view.h launcher/copy_run.h launcher/report_run.h \
          launcher/wgp_screen.h launcher/wgp_draw.h ../system/libs/wgp_map.h ../system/libs/wgp_var.h ../system/libs/wgp_file.h \
          launcher/gclk_row.h ../system/libs/gpu_clock.h launcher/about_screen.h launcher/about_draw.h launcher/about.h \
          launcher/update_screen.h launcher/update_draw.h launcher/pkg_draw.h launcher/pkg_screen.h launcher/pkg_place.h launcher/pkg_queue.h launcher/pkg_list.h \
          launcher/pkg_look.h launcher/pkg_sample.h launcher/drive_space.h ../system/libs/pkg_check.h launcher/update_run.h launcher/usb_state.h ../system/libs/update_state.h net_address.h \
          launcher/notif_draw.h launcher/notif_box.h launcher/notify.h launcher/notif_set.h launcher/notif_list.h launcher/notif_list_draw.h launcher/notif_panel.h launcher/hud_draw.h launcher/hud.h launcher/hud_opacity.h launcher/canvas.h \
          ../system/libs/frame_ring.h

all: $(PROGS) $(BLOBS) font/ui.r8 font/hud.r8 titles

# The launcher's titles (titles.conf): the KMS programs of tests/graphics, built against the same SDK, and
# system/ariel-run, the command of every folder of --games (sdk/PROPOSAL-game-library.md).
titles: $(SDK)/build/libariel.a
	$(MAKE) -C ../tests/graphics
	$(MAKE) -C ../system ariel-run

$(SDK)/build/libariel.a: FORCE
	$(MAKE) -C $(SDK)

%.asb: aco/%.bin aco/%.json ../tools/asb_pack.py
	$(PACK) --code aco/$*.bin --meta aco/$*.json --out $@

# The linear atlas: tools/fontc in this image, its table compared with the versioned one.
font/ui.r8: $(FONTC)/fontc.c $(FONTC)/stb_truetype.h launcher/afn.h font/ui.afn
	$(MAKE) -C $(FONTC) atlas
	cmp $(FONTC)/out/ui.afn font/ui.afn
	cp $(FONTC)/out/ui.r8 $@

# The performance HUD's linear atlas (its 11 styles, CPU only: no .atx), made by the same run.
font/hud.r8: font/ui.r8 font/hud.afn
	cmp $(FONTC)/out/hud.afn font/hud.afn
	cp $(FONTC)/out/hud.r8 $@

pad_test: pad_test.c $(SDK)/include/ariel/pad.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

pad_sony_test: pad_sony_test.c $(SDK)/include/ariel/pad.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# the test on the library, and its controls: sdk/src/pad.c built in with ARIEL_PAD_SDL_MUTATION 1 (the GUID
# big-endian), 2 (no version-0 fallback), 3 (keys below BTN_JOYSTICK first), 4 (an analog hat pair a hat),
# 5 ('~' ignored), 6 (a half-axis read whole), 7 (no entry accepted), 8 (xpad / playstation sent to the
# database), 9 (another platform's line taken), 10 (an input the node lacks read as 0, SDL's way);
# check-pad-sdl requires each to fail its own key
PAD_SDL_MUTS := 1:guid 2:version 3:buttons 4:hat 5:invert 6:halfaxis 7:nomap 8:table 9:platform 10:absent
pad_sdl_test: pad_sdl_test.c $(SDK)/include/ariel/pad.h $(SDK)/src/pad.c $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)
	for m in 1 2 3 4 5 6 7 8 9 10; do $(CC) $(CFLAGS) -DARIEL_PAD_SDL_MUTATION=$$m -o pad_sdl_test_m$$m $< \
		$(SDK)/src/pad.c || exit 1; done

pad_dump: pad_dump.c $(SDK)/include/ariel/pad.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

ui_cpu_test: ui_cpu_test.c $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

ui_layout_test: ui_layout_test.c launcher/home_menu_draw.h launcher/home_menu.h launcher/osk_draw.h launcher/osk.h launcher/save_draw.h launcher/save_list.h launcher/msg_draw.h launcher/dialog_host.h ../system/libs/dialog_page.h ../system/libs/savedata_param.h ../system/libs/frame_ring.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -pthread -o $@ $< -lz -lm

ui_test: ui_test.c $(UI_H) $(LIB_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -lz

blur_test: blur_test.c launcher/backdrop.h $(UI_H) $(LIB_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -lz

PAD_CTL_SRC := ../system/libs/pad_control.c
PAD_CTL_H   := launcher/pad_ctl.h ../system/libs/pad_control.h launcher/home_menu.h launcher/dialog_host.h

# a title's option file is read by the runtime's own reader (system/loader/option_file.c); OpenSSL's SHA-256, as the runtime's
TUNE_SRC := ../system/loader/option_file.c ../system/libs/json_read.c
TUNE_INC := -I../system/libs
TUNE_H   := launcher/title_tune.h launcher/title_tune_look.h ../system/loader/option_file.h ../system/libs/json_read.h ../system/libs/title_id_rule.h

ariel_launcher: launcher/launcher.c launcher/title_image.h launcher/update_run.h ../system/libs/update_state.h net_address.h launcher/lib_look.h launcher/drive_space.h launcher/place_look.h launcher/title_follow.h launcher/copy_wait.h launcher/copy_nested.h launcher/damaged.h launcher/ssd_guard.h launcher/pkg_wire.h launcher/pkg_place.h launcher/pkg_queue.h launcher/pkg_list.h launcher/pkg_look.h ../system/libs/pkg_check.h $(PAD_CTL_SRC) $(PAD_CTL_H) launcher/title.h launcher/notify.h ../system/libs/gpu_clock.h ../system/libs/wgp_file.h ../system/libs/wgp_var.h launcher/dialog_host.h launcher/osk.h launcher/osk_pad.h launcher/osk_move.h launcher/msg_pad.h launcher/msg_draw.h launcher/save_draw.h launcher/save_list.h ../system/libs/savedata_param.h ../system/libs/dialog_page.h launcher/lease.h launcher/overlay_probe.h launcher/hud.h launcher/hud_draw.h launcher/hud_live.h launcher/notif_live.h launcher/notif_draw8.h launcher/home_menu.h launcher/notif_list.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/hold.h launcher/home_open.h launcher/canvas.h ../system/libs/frame_ring.h launcher/sound.h launcher/register.h launcher/usb_reg.h launcher/run_end.h launcher/on_screen.h launcher/picture.h ../system/libs/launcher_start.h launcher/played.h launcher/appdb.h launcher/title_options.h launcher/patches_tune.h $(TUNE_H) $(TUNE_SRC) ../system/libs/process.h ../system/libs/root_rule.h $(HOME_H) $(UI_H) $(LIB_H) $(SDK)/include/ariel/pad.h $(SDK)/include/ariel/audio.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(TUNE_INC) -pthread $(shell pkg-config --cflags $(PKGS) sqlite3 libcrypto) -o $@ $< $(PAD_CTL_SRC) $(TUNE_SRC) $(LDLIBS) -lz $(shell pkg-config --libs sqlite3 libcrypto)

# the test and its controls: PAD_CTL_MUTATION 1 (no injection), 2 (the merge drops the real pad), 3 (the file
# not looked for), 4 (the injected Home dropped), 6 (the overlay ignored in `frame`), 7 (its colour taken as not
# premultiplied), 8 (its offset ignored), 9 (the bell and its panel not named in status); `check` requires each to fail its own checks
pad_ctl_test: pad_ctl_test.c $(PAD_CTL_SRC) $(PAD_CTL_H) $(HOME_H) $(UI_H) $(LIB_H) $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread -Wno-format-truncation -o $@ $< $(PAD_CTL_SRC) $(LDLIBS) -lz
	for m in 1 2 3 4 6 7 8 9; do $(CC) $(CFLAGS) -pthread -Wno-format-truncation -DPAD_CTL_MUTATION=$$m -o pad_ctl_test_m$$m $< \
		$(PAD_CTL_SRC) $(LDLIBS) -lz || exit 1; done

copy_run_test: copy_run_test.c launcher/copy_run.h launcher/copy_wait.h launcher/report_run.h launcher/nest_view.h launcher/copy_nested.h launcher/damaged.h launcher/dirsize.h launcher/ssd_guard.h launcher/backdrop.h launcher/register.h $(LIB_H) ariel_copy
	$(CC) $(CFLAGS) -pthread -Wno-format-truncation -o $@ $< -lz -lm

# The error report's launcher side (sdk/PROPOSAL-error-reports.md step 4b): its last check runs the real ariel_report
report_run_test: report_run_test.c launcher/report_run.h launcher/copy_run.h launcher/nest_view.h ariel_report
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $<

copy_draw_test: copy_draw_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

copy_show_test: copy_show_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

copy_store_test: copy_store_test.c launcher/copy_wait.h launcher/copy_nested.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

wgp_screen_test: wgp_screen_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

gclk_row_test: gclk_row_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

notify_test: notify_test.c launcher/notify.h
	$(CC) $(CFLAGS) -o $@ notify_test.c

icons_test: icons_test.c launcher/icons.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

notif_draw_test: notif_draw_test.c launcher/icons.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

notif_set_test: notif_set_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

notif_list_test: notif_list_test.c launcher/notif_list.h launcher/notif_list_draw.h launcher/notify.h launcher/home_menu.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/canvas.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

notif_live_test: notif_live_test.c launcher/notif_live.h launcher/notif_draw8.h launcher/notif_box.h launcher/hud_live.h launcher/hud_draw.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/osk_draw.h launcher/msg_draw.h launcher/save_draw.h launcher/canvas.h ../system/libs/frame_ring.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -pthread -o $@ $< -lz -lm

usb_sign_test: usb_sign_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

usb_state_test: usb_state_test.c launcher/usb_state.h launcher/register.h launcher/slow_at.h launcher/title_exe.h launcher/place.h launcher/param.h
	$(CC) $(CFLAGS) -o $@ $<

slow_drive_test: slow_drive_test.c launcher/lib_look.h launcher/drive_space.h launcher/place_look.h launcher/title_follow.h launcher/damaged.h launcher/register.h launcher/usb_reg.h launcher/home_open.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -pthread -Wno-format-truncation -o $@ $< -lz -lm

usb_reg_test: usb_reg_test.c launcher/usb_reg.h launcher/usb_state.h launcher/register.h launcher/param.h $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

update_screen_test: update_screen_test.c about_samples.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

pkg_draw_test: pkg_draw_test.c $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

about_test: about_test.c about_samples.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

# the test and its controls (launcher/about.h ABOUT_DATA_CTL_*): check-about-data requires each to fail its own key
ABOUT_CTLS := 1 2 4 8 16 32 64 128 256 512 1024
about_data_test: about_data_test.c launcher/about.h
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $<
	for c in $(ABOUT_CTLS); do $(CC) $(CFLAGS) -Wno-format-truncation -DABOUT_DATA_CTL=$$c -o about_data_test_c$$c $< || exit 1; done

# -Wno-format-truncation: its paths are bounded at its start (the root and the title folder, main())
ariel_copy: ariel_copy.c ../system/libs/pkg_check.h launcher/register.h launcher/slow_at.h launcher/title_exe.h launcher/place.h launcher/param.h
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $<

# copy_test.sh section 13 and pkg_list_test: the packages (os/image/pkg-make.c), and pkg-check, which ariel_copy and the launcher run
PKG_MAKE_SRC := ../os/image/pkg-make.c ../system/test_kraken.c ../system/libs/pkg_files.c ../system/libs/pkg_image.c ../system/libs/kraken.c
pkg-make: $(PKG_MAKE_SRC) ../system/test_pkg_files.c ../system/test_pkg_writer.h $(wildcard ../system/libs/pkg_*.h) ../system/libs/kraken.h
	$(CC) -O2 -std=gnu11 -DPKGF_CONTROLS -DKRAKEN_CONTROLS -DTEST_KRAKEN_ENCODER -I../system -I../system/libs -o $@ $(PKG_MAKE_SRC) $(shell pkg-config --libs libcrypto) -lz -lpthread
# and two the test alone runs: a pkg-check that lies, and the program that tries system calls in the real one's place
pkg-check-fake: pkg_check_fake.c ../system/libs/pkg_check.h
	$(CC) $(CFLAGS) -o $@ $<
pkg-try: ../os/image/pkg-try.c
	$(CC) -O2 -std=gnu11 -Wall -Wextra -o $@ $< -lpthread
../system/pkg-check: FORCE
	$(MAKE) --no-print-directory -C ../system pkg-check

# The error report (sdk/PROPOSAL-error-reports.md step 1): the program, and its test build with the
# controls of report_test.sh compiled in (ARIEL_REPORT_TEST_FAULT, never in the image's program).
# -Wno-format-truncation: its paths are bounded at its start (the root and --out, main())
ariel_report: ariel_report.c zipw.h launcher/param.h ../system/libs/title_id_rule.h
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz

ariel_report_ctl: ariel_report.c zipw.h launcher/param.h ../system/libs/title_id_rule.h
	$(CC) $(CFLAGS) -Wno-format-truncation -DARIEL_REPORT_CONTROLS -DZIPW_CONTROLS -o $@ $< -lz

ariel-system-update: ariel_system_update.c update_manifest.h net_address.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags libcurl libcrypto) -o $@ $< $(shell pkg-config --libs libcurl libcrypto)

update_manifest_test: update_manifest_test.c update_manifest.h
	$(CC) $(CFLAGS) -o $@ $<

# The update's launcher side (sdk/PROPOSAL-system-update.md step 5), against a stand-in for the program
update_run_test: update_run_test.c launcher/update_run.h launcher/usb_state.h ../system/libs/update_state.h ../system/libs/wgp_file.h net_address.h launcher/hud_opacity.h launcher/notify.h launcher/report_run.h launcher/copy_run.h launcher/nest_view.h
	$(CC) $(CFLAGS) -Wno-format-truncation -pthread -o $@ $<

update_certs: update_certs.c
	$(CC) $(CFLAGS) -o $@ $< $(shell pkg-config --libs libcrypto)

png_test: png_test.c launcher/png.h
	$(CC) $(CFLAGS) -o $@ $< -lz

param_test: param_test.c launcher/param.h ../system/libs/title_id_rule.h
	$(CC) $(CFLAGS) -o $@ $<

run_end_test: run_end_test.c launcher/run_end.h
	$(CC) $(CFLAGS) -o $@ $<

on_screen_test: on_screen_test.c launcher/on_screen.h ../system/libs/launcher_start.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags libdrm) -o $@ $<

# sdk/src/display.c itself, its commits taken by a made-up display
picture_test: picture_test.c launcher/picture.h launcher/backdrop.h launcher/layout.h $(LIB_H) ../system/libs/launcher_start.h $(SDK)/src/display.c $(SDK)/include/ariel/display.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS) -lz

reg_usb_test: reg_usb_test.c launcher/register.h launcher/slow_at.h launcher/title_exe.h launcher/place.h launcher/param.h
	$(CC) $(CFLAGS) -o $@ $<

played_test: played_test.c launcher/played.h
	$(CC) $(CFLAGS) -o $@ $<

title_opts_test: title_opts_test.c launcher/title_options.h launcher/title.h ../system/libs/frame_ring.h $(SDK)/include/ariel/device.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

# TITLE_TUNE_MUTATION 1..12 and 14..43 (the list in launcher/title_tune.h); 13: the choices' file at its old 64 KiB
TUNE_MUTS := 1:default 2:migrate 3:changed 4:kept 5:hash 6:words 7:other 8:vanished 9:running 10:told 11:thread 12:game 13:grow 14:held 15:nul 16:texts 17:open 18:choices \
             19:folder 20:written 21:retry 22:lost 23:revised 24:content 25:fsync 26:title 27:half 28:start 29:late \
             30:common 31:applies 32:two 33:unread 34:memory 35:range 36:unread \
             37:value 38:gone 39:index 40:value 41:value 42:two 43:order
TUNE_FLAG = $$(case $$m in 13) echo -DTOPTS_CAP=65536u;; 15) echo -DTITLE_OPTIONS_MUTATION=22;; 25) echo "-DTOPTS_SYNC(f)=0";; esac)
title_tune_test: title_tune_test.c $(TUNE_H) $(TUNE_SRC) launcher/title_options.h launcher/slow_io.h launcher/slow_at.h launcher/title.h ../system/libs/frame_ring.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(TUNE_INC) -pthread $(shell pkg-config --cflags $(PKGS) libcrypto) -o $@ $< $(TUNE_SRC) $(LDLIBS) $(shell pkg-config --libs libcrypto)
	for m in $(foreach m,$(TUNE_MUTS),$(firstword $(subst :, ,$(m)))); do $(CC) $(CFLAGS) $(TUNE_INC) -pthread -DTITLE_TUNE_MUTATION=$$m $(TUNE_FLAG) \
		$(shell pkg-config --cflags $(PKGS) libcrypto) -o title_tune_test_m$$m $< $(TUNE_SRC) $(LDLIBS) $(shell pkg-config --libs libcrypto) || exit 1; done

appdb_test: appdb_test.c launcher/appdb.h launcher/played.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags sqlite3) -o $@ $< $(shell pkg-config --libs sqlite3)

# the test and its mutants: REG_SCHED_MUTATION (launcher/register.h) breaks one rule of the scheduler;
# check-reg-sched requires each to fail the checks of that rule (6 breaks two)
REG_SCHED_MUTS := 1:postpone 2:immediate 3:full-clears 4:title-end 5:oldest 6:root-again 6:full-again
reg_sched_test: reg_sched_test.c launcher/register.h launcher/slow_at.h launcher/title_exe.h launcher/place.h launcher/param.h
	$(CC) $(CFLAGS) -o $@ $<
	for m in 1 2 3 4 5 6; do $(CC) $(CFLAGS) -DREG_SCHED_MUTATION=$$m -o reg_sched_test_m$$m $< || exit 1; done

# The programs read their files relative to the repository root, as on the board.
check: all pkg-make pkg-check-fake pkg-try ../system/pkg-check
	./pad_test
	./pad_sony_test
	$(MAKE) --no-print-directory check-pad-sdl
	cd .. && ./shell/ui_cpu_test
	cd .. && ./shell/ui_layout_test
	cd .. && ./shell/ui_test --ref-only
	cd .. && ./shell/ariel_launcher --no-games --dump /tmp/ariel_launcher.ppm
	cd .. && ./shell/ariel_launcher --no-games --seconds 0 --dump /tmp/ariel_launcher.ppm
	cd .. && ! ./shell/ariel_launcher --no-games --seconds -1 --dump /tmp/ariel_launcher.ppm 2>/dev/null
	./run_end_test
	./on_screen_test
	./picture_test
	bash library_default_test.sh
	bash register_test.sh
	bash copy_test.sh
	bash report_test.sh
	./report_run_test ./ariel_report
	$(MAKE) --no-print-directory check-system-update
	./update_run_test
	./copy_run_test
	cd .. && ./shell/copy_draw_test
	cd .. && ./shell/copy_show_test
	cd .. && ./shell/copy_store_test
	cd .. && ./shell/wgp_screen_test
	cd .. && ./shell/gclk_row_test
	./notify_test
	cd .. && ./shell/notif_draw_test
	cd .. && ./shell/notif_set_test
	./notif_live_test
	cd .. && ./shell/notif_list_test
	cd .. && ./shell/icons_test
	cd .. && ./shell/usb_sign_test
	./usb_state_test
	./usb_reg_test
	./slow_drive_test
	python3 -I menu_calls.py
	cd .. && ./shell/about_test
	cd .. && ./shell/update_screen_test
	cd .. && ./shell/pkg_draw_test
	$(MAKE) --no-print-directory check-about-data
	$(MAKE) --no-print-directory check-reg-sched
	./reg_usb_test
	./title_test
	./title_image_test
	./pkg_list_test
	./pkg_queue_test
	./pkg_place_test
	./pkg_wire_test
	./pkg_screen_test
	./lease_test
	./hud_test
	./menu_test
	./patches_test
	./osk_test
	./osk_draw_test
	./msg_draw_test
	./save_draw_test
	./dialog_test
	./osk_pad_test
	./osk_move_test
	./msg_pad_test
	./hold_test
	./power_test
	./home_open_test
	./audio_test
	./png_test
	./param_test
	./played_test
	./title_opts_test
	$(MAKE) --no-print-directory check-title-tune
	$(MAKE) --no-print-directory check-title-answer
	$(MAKE) --no-print-directory check-patches-tune
	./appdb_test
	./dialog_host_run_test
	$(MAKE) --no-print-directory check-pad-ctl

# The system update's helper: the manifest's reader, then the program against local HTTPS servers
check-system-update: ariel-system-update update_manifest_test update_certs
	./update_manifest_test
	python3 -I system_update_test.py

# The SDL database path (sdk/PROPOSAL-sdl-pads.md step 1): the test, then each control, which must fail its own key
check-pad-sdl: pad_sdl_test
	./pad_sdl_test
	@for m in $(PAD_SDL_MUTS); do n=$${m%%:*}; k=$${m#*:}; \
	./pad_sdl_test_m$$n > /tmp/pad_sdl_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c "^FAIL \[$$k\]" /tmp/pad_sdl_test_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad_sdl control $$n ($$k): not seen"; \
	cat /tmp/pad_sdl_test_m.log; exit 1; fi; \
	echo "[ok] pad_sdl control $$n ($$k): $$bad failed $$k check(s), as it must"; done; \
	rm -f /tmp/pad_sdl_test_m.log

# The scan scheduler (launcher/register.h): the test, then each mutant on the made-up clock, which must fail its own rule
check-reg-sched: reg_sched_test
	./reg_sched_test
	@for m in $(REG_SCHED_MUTS); do n=$${m%%:*}; k=$${m#*:}; \
	./reg_sched_test_m$$n clock > /tmp/reg_sched_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c "^FAIL \[$$k\]" /tmp/reg_sched_test_m.log); \
	if [ $$status -ne 1 ] || [ $$bad -eq 0 ]; then echo "[bad] reg_sched mutant $$n ($$k): not seen"; \
	cat /tmp/reg_sched_test_m.log; exit 1; fi; \
	echo "[ok] reg_sched mutant $$n: $$bad failed $$k check(s), as it must"; done; \
	rm -f /tmp/reg_sched_test_m.log

# A title's Patches (launcher/title_tune.h): the test, then each control, which must fail its own key
check-patches-tune: patches_tune_test
	./patches_tune_test
	@for m in $(PTU_MUTS); do n=$${m%%:*}; k=$${m#*:}; \
	./patches_tune_test_m$$n > /tmp/patches_tune_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c "^FAIL \[$$k\]" /tmp/patches_tune_test_m.log); \
	if [ $$status -ne 3 ] || [ $$bad -eq 0 ]; then echo "[bad] patches_tune control $$n ($$k): not seen"; \
	cat /tmp/patches_tune_test_m.log; exit 1; fi; \
	echo "[ok] patches_tune control $$n ($$k): $$bad failed $$k check(s), as it must"; done; \
	rm -f /tmp/patches_tune_test_m.log

check-title-tune: title_tune_test
	./title_tune_test
	@for m in $(TUNE_MUTS); do n=$${m%%:*}; k=$${m#*:}; \
	./title_tune_test_m$$n > /tmp/title_tune_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c "^FAIL \[$$k\]" /tmp/title_tune_test_m.log); \
	if [ $$status -ne 3 ] || [ $$bad -eq 0 ]; then echo "[bad] title_tune control $$n ($$k): not seen"; \
	cat /tmp/title_tune_test_m.log; exit 1; fi; \
	echo "[ok] title_tune control $$n ($$k): $$bad failed $$k check(s), as it must"; done; \
	rm -f /tmp/title_tune_test_m.log

# What became of a title's Patches at a start, end to end: the launcher's code (title_tune_test --start) and a real ariel-run
check-title-answer: title_tune_test titles
	python3 -I ../tools/title_option_answer_test.py ./title_tune_test ../system/ariel-run

# The launcher's remote control channel (launcher/pad_ctl.h): the test on the launcher's sources, then each
# control, which must fail its own checks
check-pad-ctl: pad_ctl_test
	cd .. && ./shell/pad_ctl_test shell/launcher/launcher.c shell/launcher/*.h
	@for m in 1:press 2:merge 3:optin 4:home 6:overlay 7:overlay 8:overlay 9:bell; do n=$${m%%:*}; k=$${m#*:}; \
	(cd .. && ./shell/pad_ctl_test_m$$n shell/launcher/launcher.c) > /tmp/pad_ctl_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c "^\[bad\] $$k" /tmp/pad_ctl_test_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad_ctl control $$n ($$k): not seen"; \
	cat /tmp/pad_ctl_test_m.log; exit 1; fi; \
	echo "[ok] pad_ctl control $$n: $$bad bad $$k check(s), failed as it must"; done
	@sed '0,/pad_ctl_read(pad, s, /s//ariel_pad_read(pad, s, /' launcher/launcher.c > /tmp/pad_ctl_bypass.c; \
	./pad_ctl_test /tmp/pad_ctl_bypass.c > /tmp/pad_ctl_test_m.log 2>&1; status=$$?; \
	bad=$$(grep -c '^\[bad\] source' /tmp/pad_ctl_test_m.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] pad_ctl control 5 (a read around the wrapper): not seen"; \
	cat /tmp/pad_ctl_test_m.log; exit 1; fi; \
	echo "[ok] pad_ctl control 5 (a read around the wrapper): $$bad bad source check(s), failed as it must"; \
	rm -f /tmp/pad_ctl_bypass.c /tmp/pad_ctl_test_m.log

# launcher/about.h: the test, then each control, which must exit 1 with its own key failing
check-about-data: about_data_test
	./about_data_test
	@for m in 1:licence 2:licence 4:cap 8:sample 16:utf8 32:paren 64:nul 128:licence 256:contrib 512:contrib 1024:contrib; do n=$${m%%:*}; k=$${m#*:}; \
	./about_data_test_c$$n > /tmp/about_data_test_c.log 2>&1; status=$$?; \
	bad=$$(grep -c "^\[FAIL\] $$k:" /tmp/about_data_test_c.log); \
	if [ $$status -eq 0 ] || [ $$bad -eq 0 ]; then echo "[bad] about_data control $$n ($$k): not seen"; \
	cat /tmp/about_data_test_c.log; exit 1; fi; \
	echo "[ok] about_data control $$n: $$bad failed $$k check(s), as it must"; done; \
	rm -f /tmp/about_data_test_c.log

# ariel-dialog-host: a development aid, the launcher's dialog page and answers for a title run with no
# launcher (ariel_dialog_host.c; research/libSceCommonDialog-spec.md, "ariel-dialog-host"). CPU only,
# no device; built for ArielOS by `ariel test` (tests/plans/shell-dialog-host.tests).
ariel-dialog-host: ariel_dialog_host.c launcher/dialog_host.h launcher/osk.h launcher/save_list.h ../system/libs/dialog_page.h ../system/libs/savedata_param.h ../system/libs/root_rule.h ../system/libs/title_id_rule.h
	$(CC) $(CFLAGS) -pthread -o $@ $<

dialog_host_run_test: dialog_host_run_test.c ../system/libs/dialog_page.h ../system/libs/savedata_param.h
	$(CC) $(CFLAGS) -o $@ $<

audio_test: audio_test.c launcher/sound.h $(SDK)/include/ariel/audio.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -pthread -o $@ $< $(LDLIBS)

tone: tone.c $(SDK)/include/ariel/audio.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

title_image_test: title_image_test.c launcher/title_image.h launcher/damaged.h launcher/register.h $(LIB_H)
	$(CC) $(CFLAGS) -Wno-format-truncation -o $@ $< -lz -lm

pkg_list_test: pkg_list_test.c launcher/pkg_list.h launcher/pkg_look.h launcher/slow_io.h launcher/slow_at.h launcher/param.h launcher/png.h ../system/libs/pkg_check.h
	$(CC) $(CFLAGS) -o $@ $< -lz -lpthread

pkg_queue_test: pkg_queue_test.c launcher/pkg_queue.h launcher/pkg_list.h launcher/pkg_look.h launcher/slow_io.h launcher/slow_at.h launcher/copy_run.h launcher/nest_view.h launcher/param.h launcher/png.h ../system/libs/pkg_check.h ariel_copy
	$(CC) $(CFLAGS) -o $@ $< -lz -lpthread

pkg_place_test: pkg_place_test.c launcher/pkg_place.h launcher/pkg_queue.h launcher/pkg_list.h launcher/pkg_look.h launcher/drive_space.h launcher/report_run.h ../system/libs/wgp_file.h ../system/libs/pkg_check.h $(HOME_H) $(LIB_H) ariel_copy
	$(CC) $(CFLAGS) -o $@ $< -lz -lm -lpthread

pkg_wire_test: pkg_wire_test.c launcher/launcher.c ../sdk/CONTRACT-package-installer.md launcher/pkg_wire.h launcher/pkg_place.h launcher/pkg_queue.h launcher/pkg_list.h launcher/pkg_look.h launcher/ssd_guard.h launcher/copy_wait.h launcher/copy_nested.h launcher/damaged.h launcher/drive_space.h launcher/register.h ../system/libs/pkg_check.h $(HOME_H) $(LIB_H)
	$(CC) $(CFLAGS) -pthread -Wno-format-truncation -o $@ $< -lz -lm

pkg_screen_test: pkg_screen_test.c launcher/pkg_screen.h launcher/pkg_place.h launcher/pkg_queue.h launcher/pkg_list.h launcher/pkg_look.h launcher/copy_run.h launcher/drive_space.h launcher/report_run.h ../system/libs/pkg_check.h $(HOME_H) $(LIB_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm -lpthread

title_test: title_test.c launcher/title.h ../system/libs/frame_ring.h ../system/libs/dialog_page.h $(SDK)/include/ariel/device.h $(SDK)/include/ariel/title_end.h $(SDK)/build/libariel.a
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(LDLIBS)

lease_test: lease_test.c launcher/lease.h
	$(CC) $(CFLAGS) $(shell pkg-config --cflags libdrm) -o $@ $< $(shell pkg-config --libs libdrm)

hud_test: hud_test.c launcher/hud.h launcher/hud_draw.h launcher/hud_live.h launcher/notif_draw8.h launcher/notif_box.h launcher/notify.h launcher/icons.h launcher/usb_sign.h launcher/page_shapes.h launcher/home_menu.h launcher/notif_list.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/osk.h launcher/osk_draw.h launcher/msg_draw.h launcher/save_draw.h launcher/save_list.h ../system/libs/savedata_param.h launcher/dialog_host.h ../system/libs/dialog_page.h launcher/layout.h launcher/canvas.h ../system/libs/frame_ring.h ../system/libs/gpu_clock.h ../system/libs/wgp_file.h ../system/libs/wgp_var.h $(UI_H)
	$(CC) $(CFLAGS) -pthread -o $@ $< -lz -lm

hold_test: hold_test.c launcher/hold.h launcher/home_menu.h launcher/notif_list.h ../system/libs/frame_ring.h $(SDK)/include/ariel/pad.h
	$(CC) $(CFLAGS) -pthread -o $@ $<

power_test: power_test.c launcher/power.h
	$(CC) $(CFLAGS) -o $@ $<

home_open_test: home_open_test.c launcher/home_open.h launcher/home_menu.h launcher/notif_list.h launcher/notify.h ../system/libs/frame_ring.h $(SDK)/include/ariel/pad.h
	$(CC) $(CFLAGS) -o $@ $<

osk_test: osk_test.c launcher/osk.h
	$(CC) $(CFLAGS) -o $@ $<

dialog_test: dialog_test.c launcher/dialog_host.h launcher/osk.h ../system/libs/dialog_page.h
	$(CC) $(CFLAGS) -o $@ $<

osk_pad_test: osk_pad_test.c launcher/osk_pad.h launcher/osk.h launcher/dialog_host.h launcher/home_menu.h launcher/notif_list.h ../system/libs/dialog_page.h ../system/libs/frame_ring.h $(SDK)/include/ariel/pad.h
	$(CC) $(CFLAGS) -o $@ $<

osk_move_test: osk_move_test.c launcher/osk_move.h launcher/osk_pad.h launcher/osk.h launcher/osk_draw.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/home_menu.h launcher/notif_list.h launcher/canvas.h launcher/layout.h $(UI_H) $(SDK)/include/ariel/pad.h
	$(CC) $(CFLAGS) -o $@ $< -lm

msg_pad_test: msg_pad_test.c launcher/msg_pad.h launcher/osk_pad.h launcher/osk.h launcher/dialog_host.h launcher/home_menu.h launcher/notif_list.h ../system/libs/dialog_page.h ../system/libs/frame_ring.h $(SDK)/include/ariel/pad.h
	$(CC) $(CFLAGS) -o $@ $<

msg_draw_test: msg_draw_test.c hint_judge.h launcher/msg_draw.h launcher/dialog_host.h launcher/osk.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/home_menu.h launcher/notif_list.h launcher/rate_cap_text.h launcher/title_options.h launcher/canvas.h launcher/layout.h launcher/prompt.h launcher/brand.h ../system/libs/dialog_page.h ../system/libs/frame_ring.h $(UI_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

save_draw_test: save_draw_test.c hint_judge.h launcher/save_draw.h launcher/save_list.h launcher/msg_draw.h launcher/dialog_host.h launcher/osk.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/home_menu.h launcher/notif_list.h launcher/rate_cap_text.h launcher/title_options.h launcher/canvas.h launcher/layout.h launcher/prompt.h launcher/brand.h ../system/libs/dialog_page.h ../system/libs/savedata_param.h ../system/libs/frame_ring.h $(UI_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

# PATCHES_TUNE_MUTATION (the list in launcher/patches_tune.h) and the check that must fail
PTU_MUTS := 1:gen 2:range 3:value 4:memory 5:close 6:wrap 7:last 8:tried 9:told 10:updated
patches_tune_test: patches_tune_test.c launcher/patches_tune.h launcher/layout.h launcher/osk_move.h $(TUNE_H) $(TUNE_SRC) launcher/title_options.h launcher/slow_io.h launcher/slow_at.h ../system/libs/frame_ring.h $(UI_H) $(SDK)/build/libariel.a
	for m in "" 1 2 3 4 5 6 7 8 9 10; do $(CC) $(CFLAGS) $(TUNE_INC) -pthread $${m:+-DPATCHES_TUNE_MUTATION=$$m} $(shell pkg-config --cflags $(PKGS) libcrypto) \
		-o $@$${m:+_m$$m} $< $(TUNE_SRC) $(LDLIBS) $(shell pkg-config --libs libcrypto) -lz -lm || exit 1; done

osk_draw_test: osk_draw_test.c launcher/osk_draw.h launcher/osk.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/home_menu.h launcher/notif_list.h launcher/rate_cap_text.h launcher/title_options.h launcher/canvas.h launcher/layout.h launcher/prompt.h launcher/brand.h ../system/libs/frame_ring.h $(UI_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

patches_test: patches_test.c launcher/home_menu.h launcher/home_menu_draw.h launcher/home_open.h launcher/osk_pad.h $(HOME_H) $(UI_H) $(LIB_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

menu_test: menu_test.c hint_judge.h launcher/home_menu.h launcher/notif_list.h launcher/home_menu_draw.h launcher/notif_panel.h launcher/icons.h launcher/rate_cap_text.h launcher/title_options.h launcher/canvas.h launcher/layout.h ../system/libs/frame_ring.h $(SDK)/include/ariel/pad.h $(UI_H)
	$(CC) $(CFLAGS) -o $@ $< -lz -lm

clean:
	$(RM) $(PROGS) pkg-make pkg-check-fake pkg-try patches_tune_test_m[0-9] patches_tune_test_m10 $(foreach m,$(TUNE_MUTS),title_tune_test_m$(firstword $(subst :, ,$(m)))) reg_sched_test_m1 reg_sched_test_m2 reg_sched_test_m3 reg_sched_test_m4 reg_sched_test_m5 reg_sched_test_m6 about_data_test_c1 about_data_test_c2 about_data_test_c4 about_data_test_c8 about_data_test_c16 about_data_test_c32 about_data_test_c64 about_data_test_c128 about_data_test_c256 about_data_test_c512 about_data_test_c1024 pad_ctl_test_m1 pad_ctl_test_m2 pad_ctl_test_m3 pad_ctl_test_m4 pad_ctl_test_m6 pad_ctl_test_m7 pad_ctl_test_m8 pad_ctl_test_m9 pad_sdl_test_m1 pad_sdl_test_m2 pad_sdl_test_m3 pad_sdl_test_m4 pad_sdl_test_m5 pad_sdl_test_m6 pad_sdl_test_m7 pad_sdl_test_m8 pad_sdl_test_m9 pad_sdl_test_m10 $(BLOBS) font/ui.r8 font/hud.r8

FORCE:

.PHONY: all check check-system-update check-pad-sdl check-pad-ctl check-about-data check-reg-sched check-title-tune check-title-answer check-patches-tune clean titles FORCE
