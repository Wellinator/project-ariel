/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher, MVP (sdk/PROPOSAL-launcher.md, point 5; step 3), and the title
 * launch (sdk/PROPOSAL-title-launch.md), and the library (sdk/PROPOSAL-game-library.md).
 *
 *   sudo launcher [--games DIR | --no-games] [--seconds S] [--titles FILE] [--control no-draw] [--hud 0..3]
 *   sudo launcher [--games DIR | --no-games] --auto NAME [--auto-count N] [--hud 0..3]
 *                 [--auto-signal SEGV@T | STOP@T] [--auto-home T] [--control no-modeset] [--seconds S]
 *                 [--probe overlay|overlay-still|overlay-hud|overlay-hud-on]
 *   (--seconds S: the menu's time, 30 by default, at most 3600; 0: no end, until SIGTERM / SIGINT,
 *   the form PID 1 starts on the image, launcher/run_end.h)
 *   launcher --dump FILE.ppm [--size WxH] [--games DIR | --no-games] [--dump-sel N]
 *                 [--dump-tab home | library | settings] [--dump-zone content | bar] [--dump-page]
 *                 [--dump-info focus | open] [--dump-opt menu | move | delete | copy] [--dump-asel N]
 *                 [--dump-osel N] [--dump-cap 0|1|2] [--dump-hz HZ]
 *                 [--dump-scat N] [--dump-srow N] [--dump-launch K] [--dump-boot K]
 *                 (no device: the first screen's reference; --dump-sel focuses place N in
 *                 the section --dump-tab shows, Home unless said (Home's row in its last-started order,
 *                 launcher/appdb.h; the Library's grid in its own); --dump-zone bar puts the focus on its tab;
 *                 --dump-page opens the Library's focused title's page; --dump-info opens it with Information
 *                 focused, open: its sheet too, the folder's size counted first; --dump-opt opens the page's
 *                 Options menu, or the question of one of its actions (row --dump-asel focused), the size
 *                 counted first; --dump-osel N focuses the menu's item N (else its first that can run);
 *                 --dump-patches N gives the focused title N made-up patches (launcher/patches_sample.h; in no
 *                 other run), N:cAT opens their screen on category AT, N:rAT[:LINE] on row AT, its note from line LINE;
 *                 --dump-cap shows the focused title's frame-rate cap as N (the page's value only: nothing
 *                 stored); --dump-hz sets the mode's refresh its labels come from (a dump has no display:
 *                 60 Hz's labels without it); --dump-scat shows Settings'
 *                 category N, --dump-srow focuses its row N, else the rail: the facts of the machine the dump
 *                 runs on, no display, GPU or pad; --dump-launch K: the focused title starting, the launch
 *                 screen faded in K of 2048, 2048 alone; --dump-boot K: the boot's layer at K of 2048 over
 *                 the screen, launcher/boot.h)
 *   --pad-control (or the file /run/ariel/launcher-control, looked for about once a second): the remote control
 *   channel of ariel-run --pad-control, opened in the launcher (launcher/pad_ctl.h; a development aid, off by
 *   default): /tmp/ariel-ctl-<pid>/sock takes press / hold / release / stick / status / frame / end; every pad read
 *   below goes through pad_ctl_read* (the system buttons, `home`, through pad_ctl_system_buttons), the real pad
 *   live with the injected one (buttons OR'd); `status` the screen,
 *   focus, menu, dialog and open title as text; `frame` the next flipped buffer with the overlay plane composed
 *   as it is shown (refused while a title is on the screen); `end` as SIGTERM.
 *   The boot screen (launcher/boot.h) shows from the first frame, 2.0 s then a 400 ms fade to Home, any button
 *   sooner; --no-boot: Home from the first frame.
 *
 * The library: every sub-folder of the games folder with eboot.bin and sce_sys/param.json is a
 * title, listed first with its name and its icon0.png cover (launcher/library.h); it runs
 * titles.conf's "game =" command with the folder as the last argument. The games folder is the
 * console's place for installed titles, <root>/user/app (sdk/PROPOSAL-storage-layout.md, option
 * 3A; <root> by the runtime's rule, system/libs/root_rule.h: $ARIEL_ROOT, else the owner's
 * ~/ariel-lab/root, the owner being SUDO_UID under sudo), so a title copied there is listed with no
 * argument. A missing default folder lists nothing; a default folder with titles but no "game ="
 * line lists nothing either (printed: there is nothing to run them with). --games DIR: another
 * folder (tests; a missing "game =" line is an error there). --no-games: the titles.conf lines only.
 *
 * The title copy (sdk/PROPOSAL-title-copy.md, DESIGN.md "Storage"; launcher/copy_run.h): an answer of the title
 * page's Options (Copy to console storage, Move to a drive, Delete) starts ariel_copy, beside this program, with the
 * default library's root as --root (none for --games or --no-games); its lines are read every turn of the menu loop
 * without waiting, the page shows the progress and Cancel copy (SIGTERM), [copy] lines are printed, and an ok end
 * scans the roots and reads the library again. One at a time. At start (with a root) one sweep removes what an
 * interrupted run left; at the exit a running helper gets SIGTERM before the open title closes, and SIGKILL once
 * COPY_EXIT_BUDGET_MS has passed (inside PID 1's STOP_MS). While a title is open (on the screen or kept behind Home)
 * the helper is stopped (SIGSTOP before the title's spawn, SIGCONT when it ends: proposal 3A, copy_pause_at), and the
 * page and Home's chip say "Paused while playing" and "Paused".
 *
 * Full screen on the board's display (DESIGN.md's grid): the wordmark, a row of covers (a title
 * without one, and every titles.conf line, an empty card with its name) with a ring around the
 * selected one, its name and facts under the row, the hints; behind them the focused title's
 * pic0.png (launcher/backdrop.h), read ahead with its neighbours' into a cache by worker threads and shown
 * once there, the ground until. The pad (ariel_pad_*) moves the
 * selection: D-pad left / right or up / down
 * or the left stick beyond 64 from rest, repeating after 400 ms and then every 120 ms; the bottom
 * button (CROSS) launches the selected title. Every frame is redrawn into one of two scanout
 * buffers and flipped at the next vblank, as cube_kms.
 *
 * A title (PROPOSAL-title-launch 1A, 3, 4): the launcher stays DRM master. It waits for its
 * pending flip, leases the CRTC, the connector and the CRTC's primary and cursor planes (the
 * launcher's file has universal planes, so the lease holds only what it names; the overlay plane
 * stays the launcher's: launcher/lease.h, PROPOSAL-home-menu-over-title 1 A), starts
 * the command (launcher/title.h) with the lessee fd in ARIEL_DISPLAY_FD and closes its own copy,
 * so the lease ends when the title's file closes. While the title runs the launcher makes no KMS
 * call and submits nothing; it reads only Home. Home held 1.0 s: the lease revoked, SIGTERM to
 * the title's group, SIGKILL 2.0 s later. After the title: the lease revoked if still there,
 * the menu ignores the pad until every button is released, the launcher modesets the buffer it
 * showed last and checks the scanout; the time from the title's end to that check is printed.
 *
 * --auto NAME: no pad needed. 2 s after start (and 2 s after each return) the title NAME (a title's name,
 * the folder of a library title, or a path that resolves to that folder, so a plan need not name a
 * PS5 title) is
 * launched, N times (--auto-count, 1); --auto-signal sends SIGSEGV or SIGSTOP to the title T s
 * after its launch (a crash, a hang); --auto-home presses Home T s after the launch (with the
 * Home menu, then closes the title through it: below; in the legacy mode it holds Home, the
 * close); --auto-home-open holds Home from T s (Home with the title kept open, below), the title
 * resumed 5 s later, then closed through the menu 5 s after that (not judged). The
 * launcher ends 2 s after the last return. The expected result of each run: "exit 0" with no
 * signal and no Home, "signal 11" with SEGV, "signal 9" with STOP and Home; other combinations
 * are printed, not judged.
 * --control no-modeset: no modeset after the title; passes if the scanout check after a return
 * sees that the launcher's buffer is not on the CRTC (meaningful after a crash: a title that
 * exits normally restores the CRTC it found, ariel_display_close()).
 *
 * Checks, against launcher/ui.h's reference of the frame's own state (computed again when the
 * state changes): frame 0 and the last frame in every pixel, every frame a grid of samples (every
 * 40th pixel both ways) before its flip; the tolerance of ui_test (0 where the model is exact, 1
 * where it rounds). Flips delivered and drmModeGetCrtc as cube_kms.
 * --control no-draw: the background only; passes if every frame's samples and both full checks
 * see the missing UI.
 *
 * Sound (sdk/PROPOSAL-audio.md, step 3; launcher/sound.h): an audio out port fed by its own
 * thread, a beep on each menu move; the port is closed before a title starts and opened again
 * when the launcher is back. titles.conf's "audio = C,D" line names the device
 * (ARIEL_AUDIO_DEVICE, inherited by the titles). Without a device the launcher runs silent.
 * --audio required: exit 6 unless every open worked, no underrun was counted and every beep
 * asked was begun; --audio mute: the same port at volume 0 (the ear's control); --audio off.
 *
 * The display keeps the connector's own mode. The picture is 1080 design lines at the mode's aspect
 * (launcher/picture.h; --size WxH: that size instead) and the primary plane scales it to the mode,
 * 1:1 on a 1080-line one (its modesets and flips are atomic commits, sdk/src/display.c
 * place_commit). The overlay plane is made at the mode's size, in the CRTC's pixels, not scaled
 * (sdk/PROPOSAL-overlay-plane.md); the launcher's own screens never turn it on.
 *
 * The performance HUD (TODO/now.md T3; sdk/PROPOSAL-frame-telemetry.md; launcher/hud_live.h): before
 * each title's lease the overlay is turned on fully transparent (one overlay commit), a memfd
 * with the frame records' block is made and named to the title (ARIEL_PERF_FD, frame_ring.h), its
 * status page given the HUD level (--hud, 2 = FPS + frame time by default while Ariel is in
 * development: proposal point 5; 0 off, 1 FPS, 3 the graph); while the title runs a thread draws
 * the HUD into the buffer the plane scans out, with no commit (option C of
 * PROPOSAL-home-menu-over-title, "Step 3's answer"); after the title the plane goes off with the
 * launcher's modeset. A title that writes no records gets no HUD. With no overlay plane, or a
 * failed overlay commit or memfd, the title runs without the HUD (printed).
 *
 * The Home menu over a title (TODO/now.md M3; sdk/PROPOSAL-home-menu-over-title.md, 2A, 3A, 4A): with
 * the HUD's thread running, Home pressed opens the menu (launcher/title.h menu mode); the
 * loop feeds every pad state to its rules (launcher/home_menu.h), writes the status page (the
 * title is told is_system_ui_overlaid and its pad reads intercepted while it is up; the HUD level)
 * and hands the state to the thread, which draws the menu on the same plane with no commit
 * (launcher/hud_live.h). Close title, after its question, closes the title (title_close). The
 * level chosen there is kept for the next titles. Without the thread (no overlay plane, a probe)
 * Home held 1.0 s closes the title, as before the menu. --auto-home in the menu's mode presses
 * Home, then makes a user's presses on the menu: Down (Close title), Cross (the question), Down, Cross
 * (Close title), at the times of auto_menu below.
 *
 * Home with the title kept open (sdk/PROPOSAL-home-with-title-open.md, 1A, 2A, 3A; step 2): in the
 * menu's mode Home held 1.0 s goes to the launcher's Home while the title runs on. The HUD's
 * thread stops, the title is told it is overlaid, and launcher/hold.h asks for the screen on the
 * status page: the title's flip worker stands aside (its flips on the vblank clock) and answers;
 * only then the launcher, the screen's owner, modesets its own picture (the lease stays the
 * title's). No answer in 100 ms: the lease revoked, and the title can then only be closed. On
 * Home the open title is polled every frame (its end: the result and the notice, the launcher
 * already on the screen). Cross on the open title gives the screen back (the launcher's last flip
 * landed, the overlay on again, transparent, then the hold cleared: the title's modeset of its
 * latest buffer) and the HUD's thread again; Cross on another title closes the open one with no
 * question (the PS5's model) and starts that one. A launcher stopping with a title open closes it.
 * Step 2b: Home pressed on Home opens the Home menu over Home (Resume gives the screen back,
 * Close title closes the title, Circle or Home again dismiss it); Options on the open title's tile
 * asks Close title at once (Keep playing focused: it dismisses, Home stays). Both run the menu's
 * rules (launcher/home_menu.h, where = HM_OVER_HOME) on every pad state and hold the pad while up;
 * the drawing is the same as over the title (launcher/home_menu_draw.h), into the launcher's own
 * overlay, riding on its next flip. Close title on Home ends the title with no wait (its end is
 * polled, Home stays on the screen; Cross on it waits). The open title for the UI track's drawing:
 * struct state's open and open_resumable (launcher/home.h). --auto-home-open also opens the menu
 * over Home at 1 s, dismisses it at 2 s, asks the question at 3 s and dismisses it at 4 s.
 *
 * A title's text field (libSceImeDialog; sdk/PROPOSAL-ime-dialog-channel.md 1A, 2A, 3A; step K3 1c,
 * parts c1 and c2): each title gets its own dialog page (a memfd, system/libs/dialog_page.h, named in
 * ARIEL_DIALOG_FD) when the keyboard can be drawn over it: the HUD thread running with its layer, the
 * Home menu's condition (none made: the variable unset, one [dialog] line, the title still runs).
 * The keyboard is drawn by the HUD thread under the Home menu (launcher/hud_live.h
 * hud_live_osk_set, after each change; osk_draw.h's look: a compact panel, the title in view), the Done
 * key carrying the title's enter label; a held direction repeats (osk_pad.h); the right stick moves the
 * panel, its place kept until the title closes (osk_move.h, sdk/PROPOSAL-osk-move.md). While the title
 * runs title_loop polls it every turn (launcher/dialog_host.h); a request opens the keyboard
 * (launcher/osk.h), which then has the pad (launcher/osk_pad.h) unless the Home menu is up (the
 * menu keeps the pad over a dialog that opened under it: Ariel's rule, as the message dialog sits
 * under the menu, DESIGN.md "Message dialog"). While the keyboard has the pad Home does nothing
 * (DESIGN.md "Text field": "Home doing nothing over it"). Done and Close answer the page; the
 * title's end closes the dialog with no answer. The title is told it is overlaid while the menu or
 * the dialog is up (home_menu.h, the union). One [dialog] line per open, answer, abort and refusal.
 * A title's message and error dialogs (libSceMsgDialog, libSceErrorDialog; kinds 3 and 4, the
 * proposal's Amendment 2) come through the same page: drawn by the HUD thread in the keyboard's
 * place, under the Home menu (hud_live_msg_set; msg_draw.h's look), "<title> · message" or
 * "<title> · error" at its head, again when the poll opened it, a pad action moved or chose, or the
 * title's progress bar changed. While it is up and the menu is not, the pad goes to its buttons
 * (launcher/msg_pad.h: Up / Down the focus, Cross chooses, Circle the cancel button), the keyboard's
 * map fed the same states as not its owner (and the message's while the keyboard is up), so a held
 * button acts on neither until pressed again. Home is not taken from it (DESIGN.md "Message dialog":
 * the dialog waits while the menu or Home is over the title): a press opens the menu over it, a hold
 * goes to Home with the title kept open, the dialog still up when the title comes back.
 * A title's save data dialog (libSceSaveDataDialog; kind 5, the proposal's Amendment 2, 6A, 7A)
 * comes the same way, in the message's place (save_draw.h's look), "<title> · saved data" at its
 * head. When a request opens the loop reads its saves' details (launcher/save_list.h: each
 * <root>/user/home/<user>/savedata_prospero/<title id>/<name>/sce_sys/param.txt through
 * system/libs/savedata_param.h, the root by the runtime's
 * rule, system/libs/root_rule.h, the title id by the runtime's rule too, system/libs/title_id_rule.h
 * ariel_title_id_dir on the title's folder: what its ariel_title_id() returns, "unknown-title" for
 * a titleId missing, holding a '/' or starting with '.'; a title with no id (a test program, or no
 * param.json nor param.sfo) reads nothing, one [dialog] line says so) and hands them to the HUD
 * thread once (hud_live_save_infos), never per focus change. The details live in three static
 * buffers of SAVEL_INFOS_MAX struct save_info (1344 bytes each, about 337 KiB each, about
 * 1 MiB in all): g_open.save_infos (the loop's, read here), g_hud.sinfo_in (handed over under the
 * mutex) and g_hud.sinfo (the HUD thread's copy, the one drawn); held for as long as the launcher
 * runs, under a title too (static, never freed). Its pad is the
 * message's (msg_pad.h: Up / Down the focus, Cross chooses, Circle cancels; dlg_host_save_act), Home
 * over it as over a message; drawn again on open, a pad action or the progress bar's change.
 *
 * --probe overlay (with --auto; sdk/PROPOSAL-home-menu-over-title.md step 3): before each title
 * the overlay judged by the CRTC's CRC, during it overlay-only commits beside the title's flips,
 * measured by phases (launcher/overlay_probe.h); the probes replace the HUD above.
 *
 * Exit: 0 ok (or the control seen); 1 setup; 2 GPU fence timeout; 3 pixels wrong (or the control
 * not seen, or the probe's CRC verdict failed); 4 scanout check failed (or the no-modeset control
 * not seen); 5 a title could not be launched, or an --auto title's result was not the expected
 * one, or the probe did not finish; 6 --audio required not met;
 * 9 a flip event never arrived.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ariel/cmdbuf.h"
#include "ariel/display.h"
#include "ariel/pad.h"
#include "dialog_host.h"
#include "hold.h"
#include "home_open.h"
#include "run_end.h"
#include "home.h"
#include "lease.h"
#include "osk_pad.h"
#include "osk_move.h"
#include "msg_pad.h"
#include "pad_ctl.h"
#include "overlay_probe.h"
#include "library.h"
#include "dirsize.h"
#include "copy_run.h"
#include "copy_wait.h"           /* an answer kept while the error report is saved; the failed runs' log */
#include "copy_nested.h"         /* what a title's folder holds besides it, for its Delete question */
#include "title_image.h"         /* a title installed as a disk image: mounted while it runs */
#include "damaged.h"             /* the titles that cannot be played, for Settings > Storage */
#include "patches_sample.h"      /* made-up patches, for --dump-patches only */
#include "ssd_guard.h"           /* nothing reads the internal SSD while a delete works there */
#include "pkg_sample.h"          /* invented packages, for --dump-pkg only */
#include "pkg_wire.h"            /* the Package Installer's list, queue and location */
#include "register.h"
#include "usb_reg.h"
#include "slow_io.h"           /* no file call on a drive or the internal SSD on this thread: shell/docs/slow-drives.md */
#include "lib_look.h"
#include "drive_space.h"
#include "place_look.h"
#include "title_follow.h"
#include "../../system/libs/root_rule.h"
#include "on_screen.h"           /* PID 1 told of the first frame, and of no monitor */
#include "picture.h"             /* the picture's size for the screen's mode, its first modeset */
#include "sound.h"
#include "title.h"
#include "ui_gpu.h"
#include "move.h"
#include "appdb.h"
#include "title_options.h"     /* the per-title options the user chose (the frame-rate cap) */
#include "title_tune_look.h"   /* and the titles' Patches: the rows, found by a job (title_tune.h) */
#include "patches_tune.h"      /* and those rows on the Patches screen (patches.h) */
#include "update_run.h"        /* the system update: the check at start, "the previous system came back" */
#include "notify.h"            /* the system's notifications: the store and the pop-up queue */
#include "hud_live.h"
#include "notif_live.h"        /* the banner over a running title, handed to the HUD thread (step 4) */
#include "../../system/libs/process.h"   /* ARIEL_INITIAL_USER: the user whose app.db table is kept */
#include <pthread.h>
#include "../../system/libs/gpu_clock.h"  /* the GPU clock chosen by the user (sdk/PROPOSAL-manual-gpu-clock.md) */

#define TIMEOUT_NS      3000000000ull
#define FLIP_TIMEOUT_MS 1000
#define NBUF            2u
#define SLOT_BYTES      UI_SLOT_BYTES   /* launcher/ui.h: the title page's .pscrim, the largest frame */
#define CLEAR           (0xFF000000u | ui_themes[UI_AURORA].ground.rgb)  /* B8G8R8A8 dword: A R G B; abyss-ground */
#define MAX_TITLES      (LIB_MAX_TITLES + 16)
#define MAX_QUADS       4096
#define GRID            40u
#define REPEAT_FIRST_NS 400000000ull
#define REPEAT_NEXT_NS  120000000ull
_Static_assert(REPEAT_FIRST_NS == OSKP_REPEAT_FIRST_MS * 1000000ull && REPEAT_NEXT_NS == OSKP_REPEAT_NEXT_MS * 1000000ull,
               "the keyboard's focus repeats as Home's (DESIGN.md \"On-screen keyboard\", Focus; launcher/osk_pad.h)");
#define AUTO_WAIT_NS    2000000000ull

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static struct probe g_probe = { .fd = -1 };    /* --probe overlay (launcher/overlay_probe.h) */
static struct launch_box g_launch_box;          /* the loading bar of the title starting (home.h launch_bar; w 0: none) */
static uint32_t g_launch_seg;                   /* its moving segment's colour, premultiplied ARGB8888 */
static struct hud_live g_hud;                   /* the performance HUD over a title (launcher/hud_live.h) */
static unsigned g_hud_level = HUD_LIVE_DEFAULT; /* --hud: the level each title starts with */
/* the per-title options (launcher/title_options.h): the default library's file, read once at the start; in memory
 * only under --games / --no-games */
static struct title_opts g_topts;
/* the titles' Patches over them (launcher/title_tune.h; the rows are the UI track's to show) */
static struct title_tune g_tune;
static struct tune_look g_tune_look;
/* Settings > Notifications' values (launcher/notif_set.h): the user's files, read at the start (nset_load_all, in
 * g_gclk.data_dir beside the HUD's), put into the store (nset_apply); the per-type "during games" ones are the store's
 * quiet types while a title is on the screen (nset_title_quiet, notif_title_on) */
static unsigned g_nset[NSET_N];
static unsigned g_hud_opacity = HUDO_DEFAULT;   /* the HUD's opacity each title starts with, percent: the user's file
                                                 * (launcher/hud_opacity.h hudo_load at the start, in g_gclk.data_dir) */
static unsigned g_hud_size = HUDS_DEFAULT;      /* its size, percent of Large, and its corner: the same (hudset_load) */
static unsigned g_hud_corner = HUDP_DEFAULT;
static bool g_overlay;                          /* the overlay plane made at the mode's size (the HUD's) */
static uint32_t *g_layer;                       /* the Home menu's layer, the mode's size (launcher/hud_live.h) */
_Static_assert(sizeof ((struct title *)0)->id == ARIEL_TITLE_ID_MAX, "a title's id: the runtime's buffer");
static char g_save_root[PATH_MAX];              /* the system root by the runtime's rule, "" for "/" (save_list.h) */

/* The GPU clock chosen by the user (system/libs/gpu_clock.h; sdk/PROPOSAL-manual-gpu-clock.md, 2A 4A):
 * 1000 at the launcher's start, the choice just before a title starts, 1000 when it is reaped or
 * did not start; a watcher thread reads the temperature once a second and latches 1000 at 85 C.
 * One lock: the watcher and the title's start / end never write at once. */
static struct gclk g_gclk;
static pthread_mutex_t g_gclk_mu = PTHREAD_MUTEX_INITIALIZER;

static void gclk_reaped(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_gclk_mu);
	gclk_title_end(&g_gclk, "the title ended");
	pthread_mutex_unlock(&g_gclk_mu);
}

static void *gclk_watcher(void *arg)
{
	(void)arg;
	for (;;) {
		sleep(1);
		pthread_mutex_lock(&g_gclk_mu);
		gclk_watch(&g_gclk);
		pthread_mutex_unlock(&g_gclk_mu);
	}
	return NULL;
}

/* --auto-home in the menu's mode: once the menu is open, Close title through its own rules (the
 * presses a user makes), each held AUTO_PRESS_S, at these times after the opening. The menu opens on Resume in the Game
 * group and Close title is that group's other row, whatever the other groups have: AUTO_DOWNS Down, then the question. */
#define AUTO_PRESS_S 0.1
enum { AUTO_DOWNS = 1 };
static const struct { double at; uint32_t b; } auto_menu[] = {
	{ 0.5, ARIEL_PAD_BUTTON_DOWN },                                 /* Close title */
	{ 2.5, ARIEL_PAD_BUTTON_CROSS },                                /* the question, Keep playing focused */
	{ 3.0, ARIEL_PAD_BUTTON_DOWN }, { 3.5, ARIEL_PAD_BUTTON_CROSS }, /* Close title */
};
_Static_assert(HM_GROUP_GAME == 0 && HM_IN_GAME_(HM_ROW_RESUME) && HM_IN_GAME_(HM_ROW_CLOSE) && HM_ROW_RESUME < HM_ROW_CLOSE &&
               HM_GAME_ROWS == AUTO_DOWNS + 1, "auto_menu: Close title is AUTO_DOWNS Down from Resume, in the group the menu opens in");
static char g_audio_dev[16];   /* titles.conf "audio = C,D" (the system's audio device) */
static char g_game_cmd[192];   /* titles.conf "game = <command>": what a folder of --games runs */
static struct home_notice g_note;      /* the last abnormal end, shown while st.note points here */

static int load_titles(const char *path, struct title *t, int max)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		fprintf(stderr, "[error] cannot open %s\n", path);
		return -1;
	}
	char line[320];
	int n = 0;
	while (fgets(line, sizeof line, f) && n < max) {
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		unsigned ac_, ad_;
		if (!strchr(line, '|') && sscanf(line, " audio = %u,%u", &ac_, &ad_) == 2) {
			snprintf(g_audio_dev, sizeof g_audio_dev, "%u,%u", ac_, ad_);
			continue;
		}
		const char *gc = line + strspn(line, " ");
		if (!strchr(line, '|') && !strncmp(gc, "game", 4) && strchr(gc, '=')) {
			gc = strchr(gc, '=') + 1;
			gc += strspn(gc, " ");
			snprintf(g_game_cmd, sizeof g_game_cmd, "%s", gc);
			continue;
		}
		char *bar = strchr(line, '|');
		if (!bar)
			continue;
		*bar = 0;
		char *name = line, *cmd = bar + 1;
		while (*name == ' ') name++;
		for (char *e = name + strlen(name); e > name && e[-1] == ' ';) *--e = 0;
		while (*cmd == ' ') cmd++;
		memset(&t[n], 0, sizeof(t[n]));
		snprintf(t[n].name, sizeof t[n].name, "%s", name);
		snprintf(t[n].cmd, sizeof t[n].cmd, "%s", cmd);
		snprintf(t[n].facts, sizeof t[n].facts, "Test program");
		t[n].tile = -1;
		n++;
	}
	fclose(f);
	return n;
}

static struct title g_conf[MAX_TITLES];        /* titles.conf's lines, after the library's titles */
static int g_nconf;

/* The storages' states and the jobs that touch them (launcher/slow_io.h); the library's (launcher/lib_look.h), the room
 * on each drive, and a title's folder looked at for an open question, for its answer and for a title's start. */
static struct slow_io g_io;
static struct look g_look;
static struct drive_space g_space;
static struct place_look g_qlook, g_alook, g_tlook;

/* A library read (l) into titles[], then titles.conf's lines. A title kept as it was read before (its storage does not
 * answer) is taken from old, with its cards from the atlas before. The library's count. */
static int library_fill(struct lib_look *l, struct title *titles, const struct title *old, const struct lib_atlas *was)
{
	const struct lib_title *lib = l->lib;
	const int ng = l->n;
	for (int i = 0; i < ng; i++) {
		struct title *x = &titles[i];
		if (lib[i].kept && old && was) {
			*x = old[lib[i].kept - 1];
			if (x->tile >= 0) {
				lib_slot_copy(&l->atlas, (unsigned)i, was, (unsigned)x->tile - LIB_TILE_COVER, &l->geom);
				x->tile = (int)(LIB_TILE_COVER + i);
			}
			continue;
		}
		memset(x, 0, sizeof(*x));
		memcpy(x->name, lib[i].name, sizeof x->name);
		_Static_assert(sizeof x->name == sizeof lib[i].name, "the name buffers");
		snprintf(x->cmd, sizeof x->cmd, "%s", g_game_cmd);
		snprintf(x->dir, sizeof x->dir, "%s", lib[i].dir);
		x->at = lib[i].at;
		snprintf(x->id, sizeof x->id, "%s", lib[i].id);
		snprintf(x->version, sizeof x->version, "%s", lib[i].version);
		snprintf(x->facts, sizeof x->facts, "%s   \xc2\xb7   %s", lib[i].folder,
		         lib[i].has_cover ? "Ready" : "Ready, no cover");
		x->game = true;
		x->ps4 = lib[i].ps4;
		x->tile = lib[i].has_cover ? (int)(LIB_TILE_COVER + i) : -1;
	}
	for (int i = 0; i < g_nconf; i++)
		titles[ng + i] = g_conf[i];
	return ng;
}

/* The record of each title's starts and plays, in the PS5's app.db (launcher/appdb.h; sdk/PROPOSAL-appdb.md, 1A to 7A
 * and Amendment 1): the default library's only (g_appdb_lib; under --games / --no-games nothing is opened, read or
 * written), opened once at start (g_appdb.app non-NULL when it opened; closed at exit), its rows made from the library
 * after every read (appdb_library), a title's start written when it starts (appdb_started, A3: the Home row's order),
 * the last play and its foreground seconds when it ends (appdb_ended, A5). g_hord: the Home row's order read
 * from it (struct state hord); the library's order when the file is not open or a read fails. An error is printed on
 * an "[appdb]" line and never stops the launcher. */
static struct appdb g_appdb;
static bool g_appdb_lib;
static unsigned g_hord[MAX_TITLES];

static void appdb_at_exit(void)
{
	appdb_close(&g_appdb);
}

/* The library's titles into app.db and appinfo.db after a read (appdb_rebuild, 4A): those with a title id (titles.conf
 * lines have none and are left out). */
static void appdb_library(const struct title *titles, int nt)
{
	if (!g_appdb.app)
		return;
	static struct appdb_title at[MAX_TITLES];
	const unsigned n = nt > 0 ? (unsigned)nt : 0;
	for (unsigned i = 0; i < n; i++)
		at[i] = (struct appdb_title){ titles[i].game && titles[i].id[0] ? titles[i].id : NULL, titles[i].name };
	char note[512];
	struct appdb_rebuild_info r;
	const int rc = appdb_rebuild(&g_appdb, at, n, &r, note, sizeof note);
	printf("[appdb] the library's rows: %s%s\n", rc ? "not written: " : "", note);
}

static void tunes_at_exit(void)
{
	title_tune_flush(&g_tune);      /* a choice made in the last second */
}

/* The library's titles looked at for Patches, after each read of it (launcher/title_tune_look.h: by a job, later). */
static void tunes_ask(const struct title *titles, int nt)
{
	for (int i = 0; i < nt; i++)
		if (titles[i].game)
			title_tune_ask(&g_tune, titles[i].id, titles[i].dir);
}

/* The title page's Options' frame-rate caps (state.rate_cap, launcher/home.h page_opts): each library title's stored
 * value (launcher/title_options.h), PAGE_CAP_NONE for a titles.conf entry and a game with no title id; read again
 * with the library (home_reorder) and after a change (rate_gen). */
static unsigned char g_rcap[MAX_TITLES];
static void rate_caps_fill(struct state *st, const struct title *titles, int nt)
{
	const unsigned n = nt > 0 ? (unsigned)nt : 0;
	for (unsigned i = 0; i < n && i < MAX_TITLES; i++)
		g_rcap[i] = titles[i].game && titles[i].id[0] ? (unsigned char)title_opts_rate_cap(&g_topts, titles[i].id)
		                                              : (unsigned char)PAGE_CAP_NONE;
	st->rate_cap = g_rcap;
	st->rate_n = n < MAX_TITLES ? n : MAX_TITLES;
	st->rate_gen++;
}

/* A title's Patches (launcher/patches.h; DESIGN/screens.md "Patches"): the rows' source, the title track's functions
 * over the option files (launcher/patches_tune.h; NULL until title_tune_open). g_page_pt, the title page's; g_menu_pt,
 * the Home menu's over the open title. */
static const struct patch_src *g_patch_src;
static struct patches g_page_pt, g_menu_pt;
static bool g_pt_shown;                 /* the screen is up, in either place (patches_closed) */
static void notif_show(struct state *st, unsigned type, unsigned kind, const char *text);

/* Once a turn, on the launcher's screens and over a title: the choices to their file when the screen closed (shown: it is
 * up), and a save that failed told of in a pop-up: the panel says it only while it is open. The
 * file has the frame-rate caps too, and either's failed save is tried again here: the words are for both,
 * once until a save succeeds. */
static void patches_save_turn(struct state *st, bool shown)
{
	static bool told;
	patches_closed(&g_tune, &g_pt_shown, shown);
	if (patches_told(&g_tune, &told))
		notif_show(st, NOTIF_T_SETTINGS, NOTIF_ERROR, "The titles' options were not saved");
}

/* The font both lay their strings out with, and its grid's lines: once, before either is used */
static void patches_font(const struct ui_font *f, unsigned h)
{
	g_page_pt.f = g_menu_pt.f = f;
	g_page_pt.h = g_menu_pt.h = h;
	g_page_pt.from_page = true;
}

/* The last step's line, if any, to the log */
static void patches_log(struct patches *p)
{
	if (p->log[0]) {
		printf("%s\n", p->log);
		fflush(stdout);
		p->log[0] = 0;
	}
}

/* The title page's Patches kept to the page's title, every frame (patches_sync: a count and the source's gen,
 * nothing read again unless they changed: a value stepped in the Home menu, a title started or ended). Off the page the
 * screen is closed. A page opened, or gone to another title: that title's files are looked at again (title_tune_ask). */
static void patches_page_turn(struct state *st, const struct title *titles, int nt)
{
	static char of[TUNE_ID];                /* the page's title; "": no page */
	if (!st->page || nt <= 0 || ui_focused(st) >= (unsigned)nt) {
		st->ptop = false;
		st->pt_lost = st->pt_up;        /* it closed under the input */
		of[0] = 0;
		return;
	}
	const struct title *t = &titles[ui_focused(st)];
	const char *id = t->game ? t->id : "";
	if (strcmp(of, id)) {
		snprintf(of, sizeof of, "%s", id);
		if (id[0])
			title_tune_ask(&g_tune, t->id, t->dir);
	}
	page_patches_turn(st, &g_page_pt, g_patch_src, t->game ? t->id : NULL, ui_focused(st));
	patches_log(&g_page_pt);
}

/* The Home row's order again from app.db (st->hord, g_hord; appdb_order, A4), its focus kept on title focus_ti (-1:
 * the title focused at the row now; with no title, position 0); the row's eased move at rest (the cards moved). The
 * title page's frame-rate caps with it (rate_caps_fill: the library may have changed). */
static void home_reorder(struct state *st, const struct title *titles, int nt, int focus_ti)
{
	rate_caps_fill(st, titles, nt);
	if (focus_ti < 0)
		focus_ti = nt > 0 && st->sel < (unsigned)nt ? (int)home_title(st, st->sel) : -1;
	static const char *kp[MAX_TITLES];
	const unsigned n = nt > 0 ? (unsigned)nt : 0;
	for (unsigned i = 0; i < n; i++)
		kp[i] = titles[i].game && titles[i].id[0] ? titles[i].id : NULL;
	char note[256];
	if (!g_appdb.app)
		for (unsigned i = 0; i < n; i++)
			g_hord[i] = i;
	else if (appdb_order(&g_appdb, kp, n, g_hord, note, sizeof note))
		printf("[appdb] the Home row's order not read (%s): the library's order\n", note);
	st->hord = g_hord;
	st->hord_gen++;
	st->sel = focus_ti >= 0 && (unsigned)focus_ti < n ? played_pos(g_hord, n, (unsigned)focus_ti) : 0;
	st->row_from = NULL;
	st->move_e = 1.0f;
}

/* The wall clock's now for app.db's dates (CLOCK_REALTIME, ms, kept across boots). */
static long long appdb_now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* A title started (title_start, when its process is running): its title id (struct open_title id; "": a titles.conf
 * line, not an app: nothing to record) started at the wall clock's now, in app.db (appdb_start, A3: its
 * lastAccessIndex above every other, so it is first in the Home row; its lastAccessTime). The default library only;
 * the row's order is read again by the caller when the launcher is back on the screen (home_reorder). */
static void appdb_started(const char *id, const char *name)
{
	if (!g_appdb_lib || !id[0])
		return;
	if (!g_appdb.app) {
		printf("[appdb] %s (%s): the start not recorded: app.db is not open\n", name, id);
		return;
	}
	char note[512];
	struct appdb_start_info s;
	appdb_start(&g_appdb, id, name, appdb_now_ms(), &s, note, sizeof note);
	printf("[appdb] %s: %s\n", name, note);
}

/* A title that really ran ended (quit by itself, closed from Home or the menu, or closed for another title; title_finish,
 * every end passes there): its title id (taken when it started, struct open_title id; "": a titles.conf line, not an
 * app) ended at the wall clock's now after ran_ns of the run (CLOCK_MONOTONIC, from its start to its end), home_ns of
 * them kept open behind Home: the foreground seconds (appdb_fg_secs: the time behind Home left out, rounded to whole
 * seconds), in app.db (appdb_end, A5). The default library only; the row's order is the caller's (home_reorder). */
static void appdb_ended(const char *id, const char *name, uint64_t ran_ns, uint64_t home_ns)
{
	if (!g_appdb_lib)
		return;
	if (!id[0]) {
		printf("[appdb] %s: no title id (a titles.conf line): not recorded\n", name);
		return;
	}
	if (!g_appdb.app) {
		printf("[appdb] %s (%s): not recorded: app.db is not open\n", name, id);
		return;
	}
	const long long now_ms = appdb_now_ms();
	const long long secs = appdb_fg_secs(ran_ns, home_ns);
	char note[512];
	struct appdb_end_info e;
	appdb_end(&g_appdb, id, name, now_ms, secs, &e, note, sizeof note);
	printf("[appdb] %s: %s\n", name, note);
}

/* The homebrew roots' scheduler (launcher/register.h; sdk/PROPOSAL-homebrew-install.md, amendment
 * of 2026-11-18): on in the default library outside --auto. The latest app it registered is the
 * "installed" event of struct state (A3). */
static struct reg_live g_reg;
static bool g_reg_on;
/* The USB drives' reading state for the sign (launcher/usb_reg.h, sdk/PROPOSAL-usb-state.md): with the scheduler only */
static struct usb_reg g_usbr;
static char g_installed[10];
static uint64_t g_installed_ns;

static void reg_installed(const struct reg_res *res, uint64_t now)
{
	if (!res->n)
		return;
	memcpy(g_installed, res->id, sizeof g_installed);
	g_installed_ns = now;
	printf("[register] installed: %s\n", g_installed);
}

static bool ssd_busy_now(void);
/* One turn of the library's job (launcher/lib_look.h), its registrations told: an app that a scan of the launcher's own
 * registered is the "installed" event, one that a copy's end found is not. front: a title is on the screen (links only;
 * the library is read when the launcher shows its screen again). The job, to be adopted and dropped, or NULL. */
static bool g_reg_copied;       /* the scan under way is a copy's end's */
static bool title_is_open(void);
static struct lib_look *library_turn(uint64_t now, bool front)
{
	struct lib_look *l = look_turn(&g_look, now, front, title_is_open(), ssd_busy_now());
	if (!l)
		return NULL;
	if (l->due != REG_DUE_NONE && !g_look.g_full)
		reg_installed(&l->res, now);
	else if (g_reg_copied && g_look.g_full) {
		g_reg_copied = false;
		printf("[copy] the library read again (%d registered by the scan)\n", l->res.n);
	}
	return l;
}
static void reg_title_turn(uint64_t now)
{
	slow_turn(&g_io, now);
	title_tune_turn(&g_tune, &g_tune_look, now);
	const bool copied = g_reg_copied;
	struct lib_look *l = g_reg_on ? library_turn(now, true) : NULL;
	if (!l)
		return;
	if (l->want) {                  /* begun on the launcher's screens: read again there; a copy's end is still owed its whole read */
		const bool owed = copied && !g_reg_copied;
		look_ask(&g_look, owed, l->read);
		g_reg_copied |= owed;
	}
	lib_look_drop(&l->j);
}

/* A library read again (launcher/lib_look.h: its folder changed, or a copy ended), adopted as a whole between two frames:
 * the selection, the "Last played" mark and the title open behind Home follow their titles, the texture gets the new
 * atlas (same size: made at its largest). true when the library changed (the caller rebuilds its reference).
 * accept_empty: an empty read is the library now (a copy's ok end, its plan's accept_empty; launcher/copy_run.h
 * copy_lib_keep_old, copy_run_test), else the old one is kept. */
static void open_title_follow(const struct title *titles, int nt);
static bool g_nb_dirty;         /* the banner to lay out again (banner_turn, below) */
static bool library_adopt(struct lib_look *l, bool accept_empty, struct title *titles, int *nt, struct lib_atlas *atlas,
                          struct state *st, struct ui_gpu *u, struct ui_image *uimg)
{
	if (!l->read)
		return false;
	static struct title old[MAX_TITLES];
	const int old_n = *nt;
	const unsigned old_hi = old_n > 0 && st->sel < (unsigned)old_n ? home_title(st, st->sel) : 0; /* Home's title */
	memcpy(old, titles, sizeof(struct title) * (size_t)old_n);
	const bool empty = !l->nomem && copy_lib_keep_old(l->n + g_nconf, accept_empty, 0);
	const bool size = !l->nomem && l->atlas.w == atlas->w && l->atlas.h == atlas->h;
	const int ng = size && !empty ? library_fill(l, titles, old, atlas) : -1;
	if (ng < 0 || ui_gpu_update_img(u, l->atlas.rgba, l->atlas.w, l->atlas.h)) {
		printf("[library] read again: failed (%s); the old library kept\n",
		       l->nomem ? "out of memory" : empty ? "no title left" : "atlas size");
		memcpy(titles, old, sizeof(struct title) * (size_t)old_n);
		look_adopted(&g_look, l, false);
		return false;
	}
	look_adopted(&g_look, l, true);
	const int nreg = l->res.n;
	free(atlas->rgba);
	*atlas = l->atlas;
	l->atlas.rgba = NULL;           /* the launcher's from here */
	*uimg = (struct ui_image){ atlas->rgba, atlas->w, atlas->h };
	*nt = ng + g_nconf;
	appdb_library(titles, *nt);     /* the titles read into app.db, before the row's order is read from it */
	tunes_ask(titles, *nt);
	/* the Home row in its order again, its focus on the same title (else at the same position) */
	const int hi = old_n > 0 ? title_find(titles, *nt, &old[old_hi]) : -1;
	const unsigned pos0 = st->sel;
	home_reorder(st, titles, *nt, hi);
	if (hi < 0)
		st->sel = pos0 < (unsigned)*nt ? pos0 : 0;
	const int lsel = st->lsel < (unsigned)old_n ? title_find(titles, *nt, &old[st->lsel]) : -1;
	st->lsel = lsel >= 0 ? (unsigned)lsel : (st->lsel < (unsigned)*nt ? st->lsel : 0);
	if (st->marked >= 0)
		st->marked = st->marked < old_n ? title_find(titles, *nt, &old[st->marked]) : -1;
	open_title_follow(titles, *nt);
	if (*nt <= 0)
		library_emptied(st);
	printf("[library] read again: %d titles from %s (%d before), %d registered now\n", ng, g_look.games, old_n - g_nconf, nreg);
	g_nb_dirty = true;              /* the banner laid out again: a title's slot in the atlas may have moved */
	return true;
}


/* The reference of a state: the full image and its exact flags. */
/* Two states draw the same screen (the fields scene() reads; the backdrop's pictures, slots and opacities only for
 * those drawn). */
static bool state_eq(const struct state *a, const struct state *b)
{
	bool back = a->back_n == b->back_n;
	for (unsigned i = 0; back && i < a->back_n && i < 2; i++)
		back = a->back_slot[i] == b->back_slot[i] && a->back_a[i] == b->back_a[i] &&
		       a->back_title[i] == b->back_title[i];
	/* the power button and its menu (launcher/power.h); the open title's name is in its question */
	const bool pwr = a->pwr_on == b->pwr_on && a->pwr_can == b->pwr_can && a->pwr_held == b->pwr_held && a->pwr.at == b->pwr.at &&
	                 a->pwr.sel == b->pwr.sel && a->pwr.act == b->pwr.act &&
	                 (a->pwr.at == POWER_CLOSED || a->open == b->open) && a->spw.at == b->spw.at &&
	                 a->spw.sel == b->spw.sel && a->spw.act == b->spw.act &&
	                 (a->spw.at == POWER_CLOSED || a->open == b->open) && a->bell_on == b->bell_on && a->nlp == b->nlp &&
	                 a->nlp_in == b->nlp_in && (!a->nlp_in || a->nlp_e == b->nlp_e);
	return pwr && a->sel == b->sel && a->hord == b->hord && a->hord_gen == b->hord_gen && a->marked == b->marked && a->note == b->note && a->sec == b->sec &&
	       a->zone == b->zone && a->bar_tab == b->bar_tab && a->lsel == b->lsel && a->note_focus == b->note_focus &&
	       a->note_details == b->note_details && a->note_status == b->note_status && a->note_status_gen == b->note_status_gen &&
	       a->note_at == b->note_at && (a->note_at != NOTE_AT_SAVING || a->note_dot_a == b->note_dot_a) && a->page == b->page && a->pact == b->pact && a->info == b->info && a->pmenu == b->pmenu && a->pmsel == b->pmsel &&
	       a->pask == b->pask && a->pasel == b->pasel && a->copy == b->copy && a->copy_gen == b->copy_gen && (!a->copy || !a->copy->sweep || a->copy_ms == b->copy_ms) && a->nb == b->nb && a->nb_gen == b->nb_gen && a->nb_cue == b->nb_cue && (!a->nb || (a->nb_a == b->nb_a && a->nb_dx == b->nb_dx)) && a->pad == b->pad && !strcmp(a->clock, b->clock) &&
	       a->usb_on == b->usb_on && (!a->usb_on || a->usb_a == b->usb_a) &&
	       a->set == b->set && a->set_gen == b->set_gen && a->scat == b->scat && a->srow == b->srow &&
	       a->srows == b->srows && a->slist == b->slist && a->slgame == b->slgame && a->sdel_on == b->sdel_on && a->sdel_sel == b->sdel_sel &&
	       a->wgp == b->wgp && a->wgp_gen == b->wgp_gen && a->gcr.list == b->gcr.list && a->gcr.adj == b->gcr.adj &&
	       a->gcr.sel == b->gcr.sel && a->gcr.lim == b->gcr.lim && a->hudo.adj == b->hudo.adj &&
	       a->hudo.kind == b->hudo.kind && a->hudo.val == b->hudo.val && a->nset.adj == b->nset.adj &&
	       a->nset.kind == b->nset.kind && a->nset.val == b->nset.val && a->about.at == b->about.at &&
	       a->about.sel == b->about.sel && a->about.top == b->about.top && a->nstore == b->nstore &&
	       a->upd == b->upd && a->upd_gen == b->upd_gen && a->upd_on == b->upd_on && a->upp.open == b->upp.open &&
	       a->upp.ask == b->upp.ask && a->upp.sel == b->upp.sel && a->upp.refused == b->upp.refused &&
	       a->pkg == b->pkg && a->sloc == b->sloc && a->pkg_game == b->pkg_game && a->pks.open == b->pks.open && a->pkl.open == b->pkl.open &&
	       a->pkg_sig == b->pkg_sig && a->pkg_ms == b->pkg_ms && a->open_any == b->open_any && (!a->upp.open || ui_title_open(a) == ui_title_open(b)) && a->upd_ms == b->upd_ms &&
	       a->nl.at == b->nl.at && a->nl.sel == b->nl.sel && a->nl.sel_id == b->nl.sel_id && a->nl.top == b->nl.top &&
	       a->nl.open_id == b->nl.open_id && a->nl.asel == b->nl.asel && a->nl_gen == b->nl_gen && a->slide == b->slide && a->launch_a == b->launch_a && a->launch == b->launch && a->launch_ms == b->launch_ms && a->boot_a == b->boot_a && a->shafts == b->shafts &&
	       !memcmp(a->shaft_beam, b->shaft_beam, sizeof a->shaft_beam) && a->dust == b->dust && a->dust_t == b->dust_t &&
	       a->move_e == b->move_e && a->move_gen == b->move_gen && a->view_in == b->view_in &&
	       (!a->view_in || (a->view_v == b->view_v && a->view_tabs == b->view_tabs)) && a->rise_in == b->rise_in &&
	       (!a->rise_in || a->rise_e == b->rise_e) && a->page_f == b->page_f && a->page_o == b->page_o &&
	       a->rate_cap == b->rate_cap && a->rate_n == b->rate_n && a->rate_gen == b->rate_gen && a->rate_hz == b->rate_hz &&
	       a->ptop == b->ptop && a->pt == b->pt && a->pt_title == b->pt_title && a->pt_gen == b->pt_gen &&
	       back;
}

/* Settings' facts (launcher/settings.h): the board's, read once at the start (the display, the GPU, the system, the
 * disk), and the ones that change while the launcher runs (pad 0, its labels, the HUD's level the Home menu sets),
 * refreshed with the pad's poll. A change of text bumps set_gen, so the reference is built again. */
static struct sys_facts g_facts;
static struct settings g_set;
/* Settings > Advanced's WGP map (launcher/wgp_screen.h): read through system/libs/wgp_map.h at the start (the row's
 * value), when the map opens and after every action; written only by its actions (Apply, Cancel the new map,
 * Restore factory) */
static struct wgp_view g_wgp;
/* Settings > System's About (launcher/about.h: the image's version, commit and open-source list): read once at the start */
static struct about_data g_about;
static const struct title *g_titles;    /* the library (main's), its count and folder, for Storage */
static const int *g_nt;
static const char *g_games;

/* The damaged titles Storage lists (launcher/damaged.h): the last whole walk's, their sizes counted as the games' are.
 * Stale: a walk is due the next time Storage is on the screen (dmg_due). */
static struct dmg_scan g_dmg;
static struct dmg_item g_bad[DMG_MAX];
static unsigned g_nbad;
static bool g_dmg_stale = true;
/* A title's folder being counted (one walk at a time: the Information sheet's, Options' and Storage's sizes) */
static struct dirsize dsz;

/* A run on the internal SSD (launcher/ssd_guard.h): from the turn its readers are told to stop to its end nothing in the
 * launcher looks at /mnt/ext1. */
static struct ssd_win g_ssd;

/* Storage's facts (DESIGN.md "Storage"): the drives and the internal SSD mounted and their room (launcher/drive_space.h),
 * the console's free space, and the library's games on each storage, by their folder's path or, a game on a drive being a
 * link under the titles' folder (launcher/register.h), by that link's text (space_store_of): no drive is looked at. A
 * game on a storage that is not mounted is not counted. Then the damaged titles, listed but in no count. Kept as they were
 * read while a delete works on the internal SSD, which is mounted and unmounted then. */
static void storage_refresh(void)
{
	if (ssd_busy_now())
		return;
	space_facts_now(&g_space, &g_io, &g_facts);
	sys_facts_read_console(&g_facts, g_games);
	memset(g_facts.tsum, 0, sizeof g_facts.tsum);
	static unsigned gen[SLOW_N];    /* each storage's mount at the last read: a drive swapped is seen */
	for (unsigned k = 0; k < SLOW_N; k++) {
		g_dmg_stale |= gen[k] != g_io.s[k].gen;
		gen[k] = g_io.s[k].gen;
	}
	g_facts.ngames = 0;
	for (int i = 0; g_titles && g_nt && i < *g_nt; i++) {
		const struct title *t = &g_titles[i];
		const unsigned k = t->game ? space_store_of(&g_io, t->dir) : SET_STORES;
		if (k == SET_STORES)
			continue;
		struct set_tsum *u = &g_facts.tsum[k];
		u->n++;
		if (t->size_state == SIZE_DONE)
			u->bytes += t->size;
		else if (t->size_state != SIZE_FAILED)
			u->counting++;
		/* the storage's list (Settings > Storage, a storage's titles), in the library's order */
		if (g_facts.ngames < SET_GAMES) {
			struct set_game *gm = &g_facts.game[g_facts.ngames++];
			memset(gm, 0, sizeof *gm);
			snprintf(gm->name, sizeof gm->name, "%s", t->name);
			snprintf(gm->dir, sizeof gm->dir, "%s", t->dir);
			gm->store = k;
			gm->slot = t->tile >= (int)LIB_TILE_COVER ? t->tile - (int)LIB_TILE_COVER : -1;
			gm->state = t->size_state == SIZE_DONE ? SET_SIZE_DONE
			            : t->size_state == SIZE_FAILED ? SET_SIZE_FAILED : SET_SIZE_COUNTING;
			gm->size = t->size;
			gm->largest = t->largest;
			gm->title = i;
		}
	}
	for (unsigned i = 0; i < g_nbad && g_facts.ngames < SET_GAMES; i++) {
		const struct dmg_item *t = &g_bad[i];
		const unsigned k = space_store_of(&g_io, t->dir);
		if (k == SET_STORES)
			continue;               /* gone, or its drive is */
		struct set_game *gm = &g_facts.game[g_facts.ngames++];
		memset(gm, 0, sizeof *gm);
		snprintf(gm->name, sizeof gm->name, "%.127s", strrchr(t->dir, '/') ? strrchr(t->dir, '/') + 1 : t->dir);
		snprintf(gm->dir, sizeof gm->dir, "%.511s", t->dir);
		snprintf(gm->bad, sizeof gm->bad, "%s", t->why);
		gm->store = k;
		gm->slot = gm->title = -1;
		gm->state = t->state == SIZE_DONE ? SET_SIZE_DONE : t->state == SIZE_FAILED ? SET_SIZE_FAILED : SET_SIZE_COUNTING;
		gm->size = t->size;
		gm->largest = t->largest;
	}
	/* the USB drives' reading state: each drive's titles, counted here, end its SCANNING (launcher/usb_reg.h) */
	unsigned per_slot[USB_SLOTS];
	for (unsigned k = 0; k < USB_SLOTS; k++)
		per_slot[k] = 1 + k < SET_STORES ? g_facts.tsum[1 + k].n : 0;
	usb_reg_counted(&g_usbr, per_slot);
}

/* Settings > Advanced's GPU clock and temperature limit (launcher/gclk_row.h): the user's files read again (files:
 * at the start and after a pick is written) and the clock's running state copied from g_gclk, never waited for: a
 * trylock (the watcher holds the lock while gpu-clock-set runs), the last copy kept while it is busy. */
static bool g_gclk_no_watch;            /* the watcher thread did not start (main): the limit never ends */
static void gcr_facts_refresh(bool files)
{
	if (files)
		sys_facts_read_gcr(&g_facts, g_gclk.data_dir);
	if (pthread_mutex_trylock(&g_gclk_mu))
		return;
	struct gcr_run *r = &g_facts.gcr.run;
	r->known = true;
	r->managed = g_gclk.managed;
	r->latched = g_gclk.latched;
	r->no_watch = g_gclk_no_watch;
	r->title_on = g_gclk.title_on;
	r->chosen = g_gclk.chosen;
	r->applied = g_gclk.applied;
	r->last_rc = g_gclk.last_rc;
	snprintf(r->last, sizeof r->last, "%s", g_gclk.last);
	pthread_mutex_unlock(&g_gclk_mu);
}

static void notif_show(struct state *st, unsigned type, unsigned kind, const char *text);
static void settings_refresh(struct state *st);

/* The HUD's opacity chosen (from the Home menu at a title's end, or Settings): kept for the next titles and written to
 * the user's file (launcher/hud_opacity.h); false when the write failed (the value is still used until a restart). */
static bool hud_opacity_keep(unsigned pct, const char *from)
{
	char why[PATH_MAX + 96];
	g_hud_opacity = hudo_use(pct);
	const int rc = hudo_save(g_gclk.data_dir, g_hud_opacity, why, sizeof why);
	printf("[hud] opacity %u %% from %s, %s%s%s\n", g_hud_opacity, from, rc ? "NOT saved" : "saved for the next titles",
	       rc ? ": " : "", rc ? why : "");
	fflush(stdout);
	return rc == 0;
}

/* The HUD's size or position chosen (the same places, the same rules; launcher/hud_opacity.h HUDSET_SIZE,
 * HUDSET_POSITION): kept for the next titles and written to its file; false when the write failed. */
static bool hud_place_keep(unsigned kind, unsigned v, const char *from)
{
	char why[PATH_MAX + 96], text[16];
	unsigned *g = kind == HUDSET_SIZE ? &g_hud_size : &g_hud_corner;
	*g = hudset_use(kind, v);
	const int rc = hudset_save(kind, g_gclk.data_dir, *g, why, sizeof why);
	hudset_text(kind, *g, text, sizeof text);
	printf("[hud] %s %s from %s, %s%s%s\n", hudset_defs[kind].word, text, from,
	       rc ? "NOT saved" : "saved for the next titles", rc ? ": " : "", rc ? why : "");
	fflush(stdout);
	return rc == 0;
}
/* A pick in Settings > Advanced (NAV_GCLK, st->gcr.save): written through system/libs/gpu_clock.h, the files read
 * again for the row; a refused write is said in a toast, the row keeps the saved value. */
static void gcr_save(struct state *st)
{
	char why[PATH_MAX + 96], line[200];
	const bool clock = st->gcr.save == GCR_SAVE_CLOCK;
	const int v = st->gcr.val, rc = clock ? gclk_choice_save(g_gclk.data_dir, v, why, sizeof why)
	                                      : gclk_limit_save(g_gclk.data_dir, v, why, sizeof why);
	st->gcr.save = GCR_SAVE_NONE;
	if (clock)
		printf("[clock] the choice: %d MHz %s, from the next title's start%s%s\n", v, rc ? "NOT saved" : "saved",
		       rc ? ": " : "", rc ? why : "");
	else
		printf("[clock] the temperature limit: %d C %s%s%s\n", v, rc ? "NOT saved" : "saved, within a second",
		       rc ? ": " : "", rc ? why : "");
	fflush(stdout);
	if (rc) {
		snprintf(line, sizeof line, clock ? "The GPU clock was not saved" : "The temperature limit was not saved");
		notif_show(st, NOTIF_T_SETTINGS, NOTIF_ERROR, line);
	}
	gcr_facts_refresh(true);
	settings_refresh(st);
}

static void settings_refresh(struct state *st)
{
	/* Storage: read again once a second, as a drive comes and goes (usb-mount, mdev) and titles are counted */
	static time_t drives_at;
	const time_t now = time(NULL);
	if (now != drives_at) {
		drives_at = now;
		storage_refresh();
		gcr_facts_refresh(false);       /* the clock's state, as the watcher's once a second */
	}
	g_facts.hud = g_hud_level;
	g_facts.hud_opacity = g_hud_opacity;
	g_facts.hud_size = g_hud_size;
	g_facts.hud_position = g_hud_corner;
	memcpy(g_facts.notif, g_nset, sizeof g_facts.notif);
	static struct settings n;
	settings_build(&g_facts, &n);
	if (st->set != &g_set || memcmp(&n, &g_set, sizeof n)) {
		const unsigned was = st->srow < SET_ROWS_MAX ? g_set.store_id[st->srow] : 0;
		const bool first = st->set != &g_set;
		g_set = n;
		st->set = &g_set;
		st->set_gen++;
		if (!first) {                   /* the focus and an open question stay on their storage (launcher/home.h) */
			set_store_follow(st, was, 0);
			set_ask_follow(st, 0);
		}
	}
	/* Settings > Storage's Delete question: closed when its title is no longer listed on its storage (a drive pulled:
	 * the games' indices moved) or the list is not shown; else the focus re-found on that title (launcher/home.h) */
	if (st->sdel_on && !set_del_sync(st, 0))
		printf("[settings] the Delete question closed: its title is no longer listed there, or the list is gone\n");
}

/* The title copy (sdk/PROPOSAL-title-copy.md; DESIGN.md "Storage"; launcher/copy_run.h): ariel_copy, installed beside
 * the launcher (os/br2-external/package/ariel-launcher/ariel-launcher.mk: .../shell/ariel_copy; in the repository
 * shell/ariel_copy beside shell/ariel_launcher), started by an Options answer with the default library's root (the
 * runtime's rule, system/libs/root_rule.h, as <root>/user/app) as --root; one at a time. Its pipe is polled every turn
 * of the menu loop (never waiting); while a title runs the launcher reads none of it, so the helper waits at its next
 * line. Without the default library (--games, --no-games) there is no console storage to copy to: no run. */
static struct copy_run g_copy;
static struct pkg_wire g_pkg;           /* its installs and deletions run there too, one at a time with Storage's */
/* The launcher's stop with a copy going (launcher/copy_run.h, the exit): SIGTERM to the helper once, at the first
 * of the places the stop is seen (the title loop before it closes a running title, the menu loop's end before it
 * closes a title kept open, the exit), so its COPY_EXIT_BUDGET_MS run alongside the title's close, never after it:
 * the whole exit stays inside PID 1's STOP_MS (os/init/init.c:74). */
static bool g_copy_stopping, g_copy_was_running;
/* The open question's title folder: what it holds besides the title ("ariel_copy nested"), and where it was as the
 * title's name was read (launcher/copy_nested.h; quest_turn). */
static struct copy_nest g_nest;
static struct copy_quest g_quest;
static uint64_t g_copy_deadline;
/* The error report's helper (launcher/report_run.h; report_save below): told to stop at the same place and with the
 * same budget as the copy's (both run beside the title's close, inside PID 1's STOP_MS) */
static struct report_run g_report;
static bool g_report_was_running;
static uint64_t g_report_deadline;
/* The system update (launcher/update_run.h; update_turn): the program beside the launcher, the user's setting, and what
 * the boot left when the previous system came back, until it is told */
static struct upd_run g_upd;
static char g_upd_prog[PATH_MAX];
static struct upd_auto g_upd_auto;
static unsigned g_upd_on = UPD_ON;
static struct ups_returned g_upd_back;
static bool g_upd_back_due;
static void copy_stop_begin(void)
{
	if (g_copy_stopping)
		return;
	g_copy_stopping = true;
	pkg_wire_stop(&g_pkg);
	copy_nest_stop(&g_nest);        /* a question's list: it changes nothing, so it just goes */
	dmg_stop(&g_dmg, 0);
	g_copy_was_running = g_copy.at == COPY_RUNNING;
	g_copy_deadline = copy_shutdown_begin(&g_copy, COPY_EXIT_BUDGET_MS);
	g_report_was_running = g_report.at == REPORT_RUNNING;
	g_report_deadline = report_shutdown_begin(&g_report, COPY_EXIT_BUDGET_MS);     /* SIGTERM to its pid only */
	upd_stop(&g_upd);               /* not waited for: nothing of it is on a disk; an install goes on by itself */
}
static struct copy_view g_copy_view;
static struct copy_hold g_hold;                 /* a delete's full bar, before its end is told (copy_run.h) */
static struct copy_sweep g_sweep;               /* the time of the bar's segment (home.h) */
static char g_copy_root[PATH_MAX];              /* the root passed as --root ("": none, a --games library) */
static char g_copy_dir[512], g_copy_name[128], g_copy_from[32];
static unsigned long long g_copy_hint;          /* the title's counted size (0: not known): the total until "total" */
static uint64_t g_copy_t0;
static unsigned g_copy_tenth;                   /* the last tenth of the total printed */
static struct copy_end_plan g_copy_plan;        /* the last end's plan, taken by the next turn (reload, accept_empty) */
static bool g_copy_sweep_done;                  /* the start's sweep was started (once) */
static bool g_copy_writes;                      /* the run opens a drive's write window (copy_writes_drive) */
static struct copy_ask g_ask;                   /* the last answer; on: not started, ask.hold says why (copy_wait.h) */
static struct copy_log g_copy_log = COPY_LOG_INIT;
static struct backdrop_worker *g_bw;            /* the pictures' threads, once started (main) */

static bool ssd_busy_now(void) { return ssd_busy(&g_ssd, &g_copy, 0); }
static struct copy_ssd ssd_now(void) { return (struct copy_ssd){ ssd_busy_now(), SET_SSD_MP }; }
/* The readers of the internal SSD told to stop; true once none is left. */
static bool ssd_clear_now(void)
{
	const struct ssd_readers r = { &dsz, &g_dmg, &g_nest, g_bw, &g_io };
	return ssd_clear(&g_ssd, &r, SET_SSD_MP, 0);
}

/* The pause while a title plays (sdk/PROPOSAL-title-copy.md 3A; launcher/copy_run.h copy_pause_plan decides, copy_pause
 * sends): called at each title event, title_start before title_spawn (COPY_PEV_SPAWN) and after a failed spawn,
 * title_finish (COPY_PEV_END: every end of a title passes there: its exit, Close title, another title chosen on Home,
 * the launcher stopping, an end behind Home), Home with the title kept open (COPY_PEV_HOME: it stays stopped), and a
 * run's start (COPY_PEV_RUN_START, the start's sweep only: an answer waits for the open title instead, copy_wait.h). A
 * [copy] line for each signal. */
static void copy_pause_at(enum copy_pause_ev ev, bool title_open, const char *why)
{
	const pid_t pid = g_copy.pid;
	if (ev == COPY_PEV_SPAWN) {
		dmg_stop(&g_dmg, 0);               /* Storage's look for damaged titles reads no drive under a title */
		pkg_wire_title(&g_pkg);            /* nor does the Package Installer's list */
	}
	const enum copy_pause_do d = copy_pause(&g_copy, ev, title_open);
	if (d != COPY_PAUSE_NONE) {
		printf("[copy] %s to %d (%s %s): %s\n", copy_pause_word[d], (int)pid, copy_op_word[g_copy.op], g_copy_name, why);
		fflush(stdout);
	}
}
static bool title_is_open(void);        /* a title open now, on the screen or kept behind Home (g_open, below) */

/* The system's notifications (launcher/notify.h; sdk/PROPOSAL-notifications.md steps 1 and 2): every post goes to the
 * store, one pops up at a time for the user's Display Time (Settings > Notifications, launcher/notif_set.h; 4 s by
 * default, NOTIF_DISPLAY_MS), none with Allow Pop-Up Notifications off (each still kept), the others wait
 * behind it, none replaced. The pop-up is drawn as the banner (launcher/notif_draw.h; home.h scene_boot draws st->nb):
 * a change marks it (notif_sync), banner_turn lays it out once before the next frame (nb_layout_system: NB_HUD_NONE,
 * the launcher's screens draw no HUD; a title's notification takes that title's name and icon from the titles then,
 * and a library read again lays it out again) and gives its motion at each frame's time (nb_live_turn; no reduced-motion
 * setting yet, launcher/dust.h: it slides and fades). The Home cue is on since step 5 (nb_show_cue, set in main): Home
 * while the banner is up opens it in the bell's panel, the notification list (launcher/notif_list.h; on these screens
 * home.h ui_open_notif; over a title the Home menu's bell, home_menu.h hm_home_notif). */
static struct notif_store g_notifs = { .next_id = 1, .display_ns = (uint64_t)NOTIF_DISPLAY_MS * 1000000ull };
static struct nb_box g_nb;
static struct nb_live g_nb_live;
static unsigned g_nb_gen;               /* bumped on every change of the store (the banner over a title, notif_live.h) */
static struct nb_title g_nb_title;      /* the banner handed to the HUD thread over a title */
static const struct ui_image *g_nb_art; /* the atlas's CPU copy (main's uimg, kept until the end): a title's icon */
static const struct lib_geom *g_nb_geom;
static void notif_sync(struct state *st)
{
	(void)st;
	g_nb_dirty = true;                       /* called on a change only: another pop-up, the one up redrawn, the queue */
	g_nb_gen++;
}
static void banner_turn(struct state *st, const struct ui_font *f, unsigned w, unsigned h, const struct title *titles,
                        int nt, uint64_t now)
{
	if (g_nb_dirty) {
		g_nb_dirty = false;
		st->nb = nb_layout_system(f, w, h, &g_notifs, titles, nt > 0 ? (unsigned)nt : 0u, &g_nb) ? &g_nb : NULL;
		st->nb_gen++;
	}
	if (!nb_live_turn(&g_nb_live, &g_notifs, now, false, g_nb.side, ui_grid_h(w, h), &st->nb_a, &st->nb_dx))
		st->nb = NULL;
}
static void notif_show(struct state *st, unsigned type, unsigned kind, const char *text)
{
	notif_post(&g_notifs, type, kind, 0, NULL, notif_type_name(type), text, ariel_now_ns());   /* the system's; its type's name */
	notif_sync(st);
	printf("[toast] %s\n", text);
}
/* a note of the Package Installer's (launcher/pkg_screen.h); log: the line of the launcher's log */
static void notif_note(struct state *st, unsigned type, const struct pks_note *o, const char *id, const char *log)
{
	pks_note_post(&g_notifs, o, type, id, ariel_now_ns());
	notif_sync(st);
	printf("[toast] %s\n", log);
}
/* a start refused, with play_refused's line: one that Ariel cannot run under its name and picture, one entry however often it is asked for */
#define NOTIF_KEY_CANNOT 1u
static void notif_refused(struct state *st, unsigned type, const struct title *t, const char *text)
{
	if (!title_cannot_run(t)) {
		notif_show(st, type, NOTIF_ERROR, text);
		return;
	}
	const uint32_t id = notif_post(&g_notifs, NOTIF_T_SYSTEM, NOTIF_ERROR, NOTIF_KEY_CANNOT, t->id, t->name, text, ariel_now_ns());
	notif_mark(&g_notifs, id, t->id[0] ? NOTIF_M_TYPE : NOTIF_M_WARN);
	notif_sync(st);
	printf("[toast] %s: %s\n", t->id, text);
}
/* Once a turn on the launcher's screens: a title updated since its patches last applied, none of them for what it is now, is
 * told of once for each version (the author's words). One title a turn: what was told is written to the disk. */
static void patches_updated_turn(struct state *st, const struct title *titles, int nt)
{
	static unsigned gen;                    /* title_tune_gen when no title was left to tell of */
	if (gen == title_tune_gen(&g_tune))
		return;
	for (int i = 0; i < nt; i++)
		if (titles[i].game && patches_updated(&g_tune, titles[i].id)) {
			notif_post(&g_notifs, NOTIF_T_SETTINGS, NOTIF_INFO, 0, titles[i].id, titles[i].name, PATCH_OFF, ariel_now_ns());
			notif_sync(st);
			printf("[toast] %s: %s\n", titles[i].id, PATCH_OFF);
			return;
		}
	gen = title_tune_gen(&g_tune);
}

/* the answer to the user's own action in Settings > Notifications: seen even with Allow Pop-Up off (notif_post_answer) */
static void notif_show_answer(struct state *st, unsigned type, unsigned kind, const char *text)
{
	notif_post_answer(&g_notifs, type, kind, NULL, notif_type_name(type), text, ariel_now_ns());
	notif_sync(st);
	printf("[toast] %s\n", text);
}
static void toast_turn(struct state *st, uint64_t now)
{
	if (notif_turn(&g_notifs, now))
		notif_sync(st);
}

/* A title on the screen (sdk/PROPOSAL-notifications.md step 4, 5A; title_run_open around each title_loop): the store's
 * quiet types are each type the user set Not during games, every type when the HUD thread has no layer to draw the
 * banner in (launcher/notif_set.h nset_title_quiet): a quiet pop-up up now ends unseen, the others go on over the
 * title, drawn by the HUD thread (notif_title_turn). Back on the system's screens none is quiet, and the banner is laid
 * out there again (NB_HUD_NONE). Do Not Disturb (step 5) is the store's own (notify.h notif_dnd): it holds on the
 * system's screens too, so it is not in this mask. */
static void notif_title_on(void)
{
	const bool drawn = g_hud.thr_on && g_hud.scr;
	const uint32_t q = nset_title_quiet(g_nset, drawn);
	notif_quiet(&g_notifs, q);
	notif_sync(NULL);
	g_nb_title.handed = false;      /* handed to the thread at the title loop's first turn */
	printf("[notify] over the title: %s, quiet types 0x%x\n", drawn ? "the banner in the HUD thread's layer"
	                                                                  : "no layer for the banner: none pops up", q);
}
static void notif_title_off(void)
{
	notif_quiet(&g_notifs, 0);
	notif_sync(NULL);
}
/* One turn of the title loop: the pop-up's end and the next one (the store's rules, as toast_turn), then the banner
 * handed to the HUD thread once per change (launcher/notif_live.h). t: the running title (a title's own notification's
 * name and icon); another title's, an installed package's that popped up before this start, are looked for in the library. */
static void notif_title_turn(const struct title *t, uint64_t now)
{
	if (nb_title_store_turn(&g_notifs, &g_hud, now))   /* seen at its end only if the HUD thread drew it */
		notif_sync(NULL);
	const struct notif *const n = notif_shown_entry(&g_notifs);
	const bool own = !n || !n->source[0] || (t && !strcmp(t->id, n->source)) || !g_titles || !g_nt || *g_nt <= 0;
	nb_title_turn(&g_nb_title, &g_hud, &g_notifs, &g_nb_live, g_hud.ui_font, own ? t : g_titles, own ? t ? 1u : 0u : (unsigned)*g_nt,
	              g_nb_art, g_nb_geom, g_nb_gen);
}

/* The status pill's USB sign and its result toasts (launcher/usb_sign.h), fed by the drives' reading state
 * (launcher/usb_state.h through launcher/usb_reg.h: usb-mount's slot files, SCANNING and DONE from the scans and the
 * Storage count; a drive newly mounted has its roots scanned at once). Called before the scheduler's step, so a scan
 * told after this read began after it. This loop runs on the system screens only (a title in front holds it in
 * title_run_open, where the scans go on but no read runs), so no title is in front here: a drive plugged under a title
 * is first read at the first turn back, fresh, and its result is posted once on the system screens. With the Package
 * Installer the result waits for the drive's packages to be counted, and one pop-up says its titles and them (usb_sign.h). */
static struct usb_sign g_usb;
static void usb_turn(struct state *st, uint64_t now)
{
	struct usb_state us;
	usb_reg_read(&g_usbr, g_reg_on ? &g_reg : NULL, now, &us);
	struct usb_packs packs = { 0 };
	struct pkg_count count[USB_SLOTS] = { 0 };
	const struct pkg_view *const v = pkg_wire_view(&g_pkg);
	for (unsigned i = 0; g_pkg.on && i < v->nsource; i++)
		if (v->at[i] < USB_SLOTS) {
			count[v->at[i]] = v->count[i];
			packs.s[v->at[i]].known = v->count[i].known;
			packs.s[v->at[i]].more = v->count[i].more;
			packs.s[v->at[i]].n = v->count[i].n;
		}
	char line[USB_TOAST_MAX];
	int slot;
	unsigned titles;
	struct pks_note o;
	if (usb_sign_turn_packs(&g_usb, &us, g_pkg.on ? &packs : NULL, false, notif_busy(&g_notifs), now, &slot, &titles, line, sizeof line)) {
		if (slot >= 0 && pks_note_drive(slot, titles, &count[slot], &o))
			notif_note(st, NOTIF_T_STORAGE, &o, "", o.head[0] ? o.head : o.text);
		else
			notif_show(st, NOTIF_T_STORAGE, NOTIF_RESULT, line);
	}
	st->usb_on = g_usb.on;
	/* no reduced-motion setting yet (launcher/dust.h): the dot pulses */
	st->usb_a = g_usb.on ? usb_dot_a(now, g_usb.on_ns, false) : 0;
}

/* The focused Settings row's value slide (launcher/slide.h): the time runs from when the focus took the row (its
 * category, row and the value's span: a new value starts over); st->slide changes only while the value moves, so a
 * still value builds no new reference (state_eq). No reduced-motion setting yet (launcher/dust.h): it slides. */
static void slide_turn(struct state *st, const struct ui_font *f, unsigned h, uint64_t now)
{
	static int key_cat = -1, key_row = -1, key_span = -1;
	static uint64_t t0;
	const int span = settings_slide_span(f, h, st);
	const int cat = span ? (int)st->scat : -1, row = span ? (int)st->srow : -1;
	if (cat != key_cat || row != key_row || span != key_span) {
		key_cat = cat;
		key_row = row;
		key_span = span;
		t0 = now;
	}
	st->slide = span ? slide_offset(now - t0, span, h, false) : 0;
}

/* The helper's path: beside the launcher's own program (/proc/self/exe). */
static void copy_prog(char *out, size_t n)
{
	char exe[PATH_MAX - 16];     /* room for "/ariel_copy" in a PATH_MAX out */
	const ssize_t l = readlink("/proc/self/exe", exe, sizeof exe - 1);
	exe[l > 0 ? l : 0] = 0;
	char *slash = strrchr(exe, '/');
	if (slash)
		*slash = 0;
	snprintf(out, n, "%s/ariel_copy", slash ? exe : ".");
}

/* ---- The error report (sdk/PROPOSAL-error-reports.md 1A, 6A, 7; launcher/report_run.h): "Save report" on the
 * notice starts ariel_report, installed beside the launcher as ariel_copy is (ariel-launcher.mk), with the notice's
 * texts and the run's facts the notice lacks (g_note_src, taken at the title's start: g_run_src). It opens and closes
 * the drive's write window itself. One at a time; the launcher keeps drawing ("Saving"), polls it every turn and
 * shows the end on the notice's status line, or as a toast when the notice was closed meanwhile. The root is the
 * runtime's (g_save_root; "/" on the image). ---- */
static struct report_src g_run_src, g_note_src;        /* the open title's facts; the notice's (copied when shown) */
static unsigned g_note_gen;                             /* bumped each time a notice is shown */
static char g_note_status[320];                         /* the notice's status line (st.note_status) */
static uint64_t g_report_t0;

static void report_log_line(const char *line, void *arg)
{
	(void)arg;
	printf("[report] %s\n", line);
}

/* The title's facts at its start (title_start, just before the spawn: the log's length then; the pid after it). */
static void report_src_take(const struct title *t)
{
	memset(&g_run_src, 0, sizeof g_run_src);
	snprintf(g_run_src.id, sizeof g_run_src.id, "%s", t->game ? t->id : "");
	snprintf(g_run_src.dir, sizeof g_run_src.dir, "%s", t->game ? t->dir : "");
	/* where it leads, as its start found it (g_tlook: launch_place) */
	if (t->game && g_tlook.have && g_tlook.at.real[0] && !strcmp(g_tlook.dir, t->dir))
		report_ran_from_of(g_save_root, g_tlook.at.real, g_run_src.ran_from, sizeof g_run_src.ran_from, 0);
	else if (t->game)
		report_ran_from_of(g_save_root, t->dir, g_run_src.ran_from, sizeof g_run_src.ran_from, 0);
	fflush(stdout);                 /* the lines before the start are the log's, not the run's */
	g_run_src.log_off = report_log_offset_of(g_save_root);
}

/* The status line as the state shows it: the notice's run's (report_status_text), NULL when none; its phase (home.h
 * note_at_of, the same branches) and, while this notice's save goes, the dot's pulse at this turn's time from the
 * save's start (the USB sign's: usb_dot_a; no reduced-motion setting yet, launcher/dust.h). */
static void report_status_sync(struct state *st)
{
	st->note_at = st->note ? note_at_of(&g_report, g_note_gen, 0) : NOTE_AT_NONE;
	st->note_dot_a = st->note_at == NOTE_AT_SAVING ? usb_dot_a(ariel_now_ns(), g_report_t0, false) : 0;
	char line[sizeof g_note_status];
	const bool on = st->note && report_status_text(&g_report, g_note_gen, line, sizeof line, 0);
	if (!on) {
		if (st->note_status) {
			st->note_status = NULL;
			st->note_status_gen++;
		}
		return;
	}
	if (!st->note_status || strcmp(line, g_note_status)) {
		snprintf(g_note_status, sizeof g_note_status, "%s", line);
		st->note_status = g_note_status;
		st->note_status_gen++;
	}
}

static void notif_show(struct state *st, unsigned type, unsigned kind, const char *text);

/* Save report chosen on the notice (launcher/report_run.h report_press_of): started, or nothing (one at a time; a
 * Save after this notice's Saved does nothing), or "no drive" or "a drive is being written" (nothing written). */
static void report_save(struct state *st)
{
	/* the report reads its title's param.json: on the internal SSD that would hold a delete's unmount up there */
	const bool on_ssd = ssd_busy_now() && back_on_mount(SET_SSD_MP, g_note_src.ran_from);
	const enum report_press why = report_press_beside(&g_report, g_note_gen,
	                                                  (g_copy.at == COPY_RUNNING && g_copy_writes) || on_ssd, 0);
	if (why == REPORT_PRESS_BUSY) {
		printf("[report] Save: a report is being saved (pid %d): nothing started\n", (int)g_report.pid);
		if (g_report.gen != g_note_gen) {       /* an older notice's save: this notice says so until it ends */
			g_report.busy_gen = g_note_gen;
			report_status_sync(st);
		}
		return;
	}
	if (why == REPORT_PRESS_DONE) {
		printf("[report] Save: this notice's report is saved already (%s): nothing started\n", g_report.path);
		return;
	}
	if (why == REPORT_PRESS_COPY) {         /* usb-write has one writer: it would refuse the report's */
		report_init(&g_report);
		g_report.at = REPORT_COPY_BUSY;
		g_report.gen = g_note_gen;
		printf("[report] Save: ariel_copy (pid %d, %s) writes a drive: nothing started\n", (int)g_copy.pid,
		       copy_op_word[g_copy.op]);
		report_status_sync(st);
		return;
	}
	struct report_target t;
	report_target_of(g_save_root, &t, 0);
	if (t.drive < 0) {
		report_init(&g_report);
		g_report.at = REPORT_NO_DRIVE;
		g_report.gen = g_note_gen;
		printf("[report] Save: no ARIEL-GAMES and no USB drive mounted exFAT or FAT: nothing written\n");
		report_status_sync(st);
		return;
	}
	if (slow_silent(&g_io, t.drive)) {
		char name[32];
		report_init(&g_report);
		g_report.at = REPORT_FAILED;
		g_report.gen = g_note_gen;
		snprintf(g_report.reason, sizeof g_report.reason, "%s is not answering", slow_name(t.drive, name, sizeof name));
		printf("[report] Save: %s: nothing started\n", g_report.reason);
		report_status_sync(st);
		return;
	}
	char prog[PATH_MAX];
	copy_prog(prog, sizeof prog);
	char *slash = strrchr(prog, '/');
	snprintf(slash ? slash + 1 : prog, sizeof prog - (size_t)(slash ? slash + 1 - prog : 0), "ariel_report");
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	report_argv_of(prog, g_save_root[0] ? g_save_root : "/", &t, g_note.code, g_note.summary, g_note.subject,
	               g_note.detail, &g_note_src, &nums, argv, 0);
	char err[PATH_MAX + 64];
	g_report.tgt = t;
	if (report_start(&g_report, argv, g_note_gen, 0, err, sizeof err)) {
		g_report.at = REPORT_FAILED;
		g_report.gen = g_note_gen;
		snprintf(g_report.reason, sizeof g_report.reason, "%.*s", REPORT_REASON, err);
		printf("[report] Save: not started: %s\n", err);
	} else {
		g_report_t0 = ariel_now_ns();
		printf("[report] Save: %s %s, %s (usb%d%s), title id %s, log offset %llu, pid %d, ran from %s; pid %d\n", prog,
		       g_note.code, t.dir, t.drive, t.games ? ", ARIEL-GAMES" : "", g_note_src.id[0] ? g_note_src.id : "-",
		       g_note_src.log_off, g_note_src.pid, g_note_src.ran_from[0] ? g_note_src.ran_from : "-", (int)g_report.pid);
	}
	fflush(stdout);
	report_status_sync(st);
}

/* One turn: the helper's lines ([report] lines), its end; the status line, or the toast when its notice is gone. */
static void report_turn(struct state *st)
{
	static pid_t timed_out_said;    /* the run whose time limit was logged */
	if (g_report.at == REPORT_COPY_BUSY && g_copy.at != COPY_RUNNING)
		report_init(&g_report);         /* the drive is free: Save report again, no line */
	if (g_report.at == REPORT_RUNNING && ariel_now_ns() - g_report_t0 > g_io.limit)
		slow_ask(&g_io, g_report.tgt.drive);    /* longer than a report takes: does its drive answer? */
	const bool ended = g_report.at == REPORT_RUNNING && report_poll(&g_report, report_log_line, NULL);
	if (g_report.timed_out && timed_out_said != g_report.pid) {
		timed_out_said = g_report.pid;
		printf("[report] ariel_report (pid %d) still going after %u s: SIGTERM (SIGKILL %u s later if it stays)\n",
		       (int)g_report.pid, g_report.timeout_ms / 1000, g_report.timeout_kill_ms / 1000);
	}
	if (ended) {
		printf("[report] end %s%s%s after %.2f s\n", report_at_word[g_report.at], g_report.at == REPORT_SAVED ? ": " : "",
		       g_report.at == REPORT_SAVED ? g_report.path : g_report.reason[0] ? g_report.reason : "",
		       (double)(ariel_now_ns() - g_report_t0) / 1e9);
		if (g_report.at == REPORT_FAILED)
			printf("[report] failed: %s\n", g_report.reason);
		fflush(stdout);
		char line[sizeof g_note_status];
		if (!(st->note && g_report.gen == g_note_gen) && report_status_text(&g_report, g_report.gen, line, sizeof line, 0))
			notif_show(st, NOTIF_T_REPORTS, NOTIF_RESULT, line);   /* its notice closed while it saved: the result once */
	}
	report_status_sync(st);
}

/* ---- The system update (sdk/PROPOSAL-system-update.md point 4; launcher/update_run.h): at the start, the setting and
 * whether the previous system came back; each turn, once the launcher is up, that message once per event, the check at
 * start and its one notification; and what its page asks for (launcher/update_screen.h; update_act), drawn again when
 * what it shows changes (update_page_turn). ---- */
static void update_log_line(const char *line) { printf("[update] %s\n", line); }
static void update_begin(void)
{
	char why[PATH_MAX + 96];
	upd_init(&g_upd);
	if (upd_found(&g_upd, UPD_FOLDER))      /* this launcher was started again while ariel-update writes */
		printf("[update] an install begun before this start still writes: games, Restart and Power off are held until it ends\n");
	copy_prog(g_upd_prog, sizeof g_upd_prog);
	char *slash = strrchr(g_upd_prog, '/');
	snprintf(slash ? slash + 1 : g_upd_prog, sizeof g_upd_prog - (size_t)(slash ? slash + 1 - g_upd_prog : 0), UPD_PROGRAM);
	const int rc = uset_load(&upd_set_def, g_gclk.data_dir, &g_upd_on, 0, why, sizeof why);
	printf("[update] the check at start: %s (%s)\n", upd_set_def.tok[g_upd_on == UPD_OFF], rc > 0 ? "no file: the default" : why);
	ups_returned_read(UPS_RETURNED, &g_upd_back);
	g_upd_back_due = ups_returned_due(&g_upd_back, g_gclk.data_dir, 0);
	if (g_upd_back.there)
		printf("[update] the previous system came back: %s failed (%s), %s\n", g_upd_back.system, ups_why_word[g_upd_back.why],
		       g_upd_back_due ? "to be told" : "told before");
	else
		ups_said_forget(g_gclk.data_dir);       /* here, not on a thread: before the loop, and nothing writes it yet */
}
/* The page and System's row follow the update: drawn again on a change of what they show; Restart and Power off are held
 * while the drive is written (home.h ui_power_rule), here for every place that offers them (state.pwr_can); the first row waits a moment
 * after it changed (update_screen.h). */
static bool g_pwr_guard;                /* PID 1 is ArielOS's init (launcher/power.h power_guard), as read at the start */
static void update_page_turn(struct state *st, uint64_t now)
{
	struct shown { enum upd_at at; enum upd_fail fail; unsigned pct, on; unsigned long long tenths; bool writing, stopping, quiet, held;
	               char version[32]; struct upd_from from; } s;
	static struct shown was;
	static uint64_t act_ns, bar_ns;
	static int act_was = -1;
	struct upp_row w[UPP_ROWS];
	memset(&s, 0, sizeof s);                /* compared as bytes */
	s.at = g_upd.at;
	s.fail = g_upd.fail;
	s.pct = upd_percent(&g_upd);
	s.on = g_upd_on;
	s.tenths = g_upd.done / 100000u;
	s.writing = g_upd.writing;
	s.stopping = upd_going(&g_upd) && g_upd.run.term;
	s.quiet = g_upd.quiet;
	s.held = upd_holds(&g_upd);
	s.from = g_upd.from;
	snprintf(s.version, sizeof s.version, "%s", g_upd.version);
	upp_rows(&g_upd, g_upd_on, "", g_pwr_guard, w);
	if ((int)w[0].act != act_was) {
		act_was = (int)w[0].act;
		act_ns = now;
	}
	st->open_any = title_is_open();
	st->upp.wait = now - act_ns < UPP_SETTLE_NS;
	if (st->upd != &g_upd || memcmp(&s, &was, sizeof s)) {
		if (s.at == UPD_INSTALLING && was.at != UPD_INSTALLING)
			bar_ns = now;
		if (s.at != was.at)
			st->upp.refused = UPD_F_NONE;
		was = s;
		st->upd = g_facts.upd = &g_upd;
		st->upd_on = g_upd_on;
		st->upd_gen++;
		ui_power_rule(st, &g_facts, &g_upd, g_pwr_guard);
		g_wgp.held = st->pwr_held;
		settings_refresh(st);
	}
	/* no reduced-motion setting yet (launcher/dust.h): the bar's segment moves */
	st->upd_ms = s.at == UPD_INSTALLING && upp_on(st) ? (unsigned)((now - bar_ns) / 1000000ull) : 0;
}

/* Settings' Package Installer and Installation Location (launcher/pkg_screen.h, pkg_draw.h). Their state's own turns are drives_turn's and
 * pkg_turn's; before the input, pkg_page_turn: the pages follow what those made; after it, pkg_page_after: the page's opening and closing told
 * (pkg_wire.h), the source it shows asked for, its pictures put in the atlas and what is drawn compared, for the reference. */
static struct pkd_pics g_pkg_pics;
static const uint8_t *pkg_page_icon(const void *list, int icon) { return pkg_list_icon(list, icon); }

static void pkg_page_turn(struct state *st, uint64_t now)
{
	static struct pks_in in;
	if (!g_pkg.on)
		return;
	if (!st->pkg) {
		in = (struct pks_in){ pkg_wire_view(&g_pkg), &g_pkg.q, &g_io, &g_copy, &g_pkg.loc.view };
		pkd_pics_drop(&g_pkg_pics);
		st->pkg_pics = &g_pkg_pics;
		st->pkg = &in;
	}
	st->pkg_now = now;
	pks_title = g_pkg.now.title;
	pks_turn(&st->pks, st->pkg, now);
	pkl_turn(&st->pkl, st->pkg->loc, now);
}

/* icon, ctx, side: the pictures' source. The parts of the atlas written go to the GPU, no frame being in flight here (ui_gpu.h). true: more
 * pictures are to come, the next turn */
static bool pkg_page_draw(struct state *st, const struct ui_font *f, const struct lib_geom *g, const struct lib_atlas *a, struct ui_gpu *u,
                          const uint8_t *(*icon)(const void *, int), const void *ctx, unsigned side, uint64_t now)
{
	static struct pkd_view v;
	static struct copy_sweep sweep;
	unsigned cell[PKX_ROWS + 1], x, y, cx, cy;
	bool more;
	if (!pkd_view_make(st, &v)) {
		st->pkg_sig = 0;
		st->pkg_ms = pkd_ms(&sweep, false, now);
		return false;
	}
	const unsigned n = pkd_pics_turn(&g_pkg_pics, &v, f, g, a->rgba, a->w, icon, ctx, side, cell, &more);
	lib_pkg_xy(g, &x, &y);
	for (unsigned i = 0; u && i < n; i++) {
		pkx_xy(cell[i], g->lines, &cx, &cy);
		ui_gpu_update_img_part(u, a->rgba, a->w, x + cx, y + cy, pkx_px(cell[i], g->lines), pkx_px(cell[i], g->lines));
	}
	st->pkg_sig = pkd_sig(&v, &g_pkg_pics);
	st->pkg_ms = pkd_ms(&sweep, v.moves, now);
	return more;
}

static void pkg_page_after(struct state *st, const struct ui_font *f, const struct lib_geom *g, const struct lib_atlas *a, struct ui_gpu *u, uint64_t now)
{
	if (!st->pkg)
		return;
	if (st->pks.open && !g_pkg.open) {
		pkg_wire_page_open(&g_pkg);
		printf("[packages] the page opened\n");
	} else if (!st->pks.open && g_pkg.open) {
		pkg_wire_page_close(&g_pkg);
		pkd_pics_drop(&g_pkg_pics);
		printf("[packages] the page closed\n");
	}
	const int show = pks_show(&st->pks, st->pkg);
	if (show >= 0)
		pkg_list_show(&g_pkg.list, (unsigned)show);
	pkg_page_draw(st, f, g, a, u, pkg_page_icon, &g_pkg.list, PKG_WIRE_ICON, now);
}

/* NAV_PKG: what a page asked for, and its answer */
static void pkg_page_act(struct state *st)
{
	static const char *const word[] = { "", "install", "cancel", "delete", "location" };
	struct pks_ui *const u = &st->pks;
	const bool stor = pkl_on(st);           /* the location's page, opened from Storage */
	const enum pks_act act = stor ? PKS_SET : u->act;
	const struct pkg_place p = stor ? st->pkl.pick : u->place.pick;
	enum pkg_reason r = PKG_R_BUSY;
	char name[PKG_WIRE_NAME];
	if (act == PKS_SET)
		r = pkg_wire_place(&g_pkg, &p);
	else if (act == PKS_ADD)
		r = pkg_wire_install(&g_pkg, &u->act_row, u->act_k);
	else if (act == PKS_DELETE)
		r = pkg_wire_delete(&g_pkg, &u->act_row, u->act_k);
	else if (act == PKS_CANCEL)
		r = pkg_wire_cancel(&g_pkg, u->act_k, u->act_row.file);
	if (stor)
		pkl_answer(&st->pkl, r);
	else
		pks_answer(u, st->pkg, r);
	pkg_text(name, sizeof name, act == PKS_SET ? p.target : u->act_row.file);
	printf("[packages] %s %s: %s\n", word[act], name, r == PKG_R_NONE ? "accepted" : pkg_reason_word[r]);
	fflush(stdout);
}

/* --dump-pkg STATE (launcher/pkg_sample.h): a page on sample values, its storages too; every picture put in the atlas first */
static bool pkg_dump(struct state *st, const char *name, const struct ui_font *f, const struct lib_geom *g, const struct lib_atlas *a)
{
	static struct pkg_sample m;
	g_facts.loc_row = true;
	g_facts.ndrives = 2;
	g_facts.drive[0] = (struct set_drive){ .slot = 0, .fs = "exFAT", .free = 612000000000ull, .total = 1000000000000ull };
	g_facts.drive[1] = (struct set_drive){ .slot = 1, .fs = "ntfs3", .free = 90000000000ull, .total = 500000000000ull };
	g_facts.ssd = true;
	g_facts.ssd_at = (struct set_drive){ .fs = "ext4", .free = 180400000000ull, .total = 500000000000ull };
	g_facts.disk_free = 303000000000ull;
	g_facts.disk_total = 480000000000ull;
	snprintf(g_facts.disk_fs, sizeof g_facts.disk_fs, "ext4");
	static struct settings set;
	settings_build(&g_facts, &set);
	g_set = set;
	if (!pkg_sample_set(&m, name, st))
		return false;
	pkd_pics_drop(&g_pkg_pics);
	st->pkg_pics = &g_pkg_pics;
	while (pkg_page_draw(st, f, g, a, NULL, psm_icon, &m, PSM_SIDE, 1))
		;
	st->pkg_ms = LAUNCH_SWEEP_MS / 2;
	return true;
}

/* --dump-note NAME (launcher/pkg_sample.h): that notification popped up; "list": every one of them in the bell's panel */
static bool note_dump(struct state *st, const char *name, const struct title *titles, int nt, const struct ui_font *f, unsigned w, unsigned h)
{
	const bool list = !strcmp(name, "list");
	bool any = false;
	for (unsigned i = 0; i < PKS_NNOTES; i++) {
		struct pks_note o;
		const char *id = "";
		if ((!list && strcmp(name, pks_note_names[i])) || !pkg_sample_note(pks_note_names[i], &o, &id))
			continue;
		const uint32_t e = pks_note_post(&g_notifs, &o, o.mark == PKS_MARK_USB ? NOTIF_T_STORAGE : NOTIF_T_COPIES, id, 1000000000ull * (i + 1));
		any = e != 0;
	}
	if (!strcmp(name, "p20"))
		for (int i = 0; i < nt && !any; i++)
			if (title_cannot_run(&titles[i]))
				notif_refused(st, NOTIF_T_COPIES, &titles[i], PKS_PS4), any = true;
	if (list)
		nav_panel_open(st);
	else if (any && nb_layout_system(f, w, h, &g_notifs, titles, nt > 0 ? (unsigned)nt : 0u, &g_nb))
		st->nb = &g_nb, st->nb_a = 2048, st->nb_cue = true;
	return any;
}

/* --dump-update STATE[:ROW]: the page (with ROW, that row focused) or System's row alone, on sample values, no program */
static bool update_dump(struct state *st, const char *arg)
{
	static const struct { const char *name; enum upd_at at; } of[] = {
		{ "idle", UPD_IDLE }, { "checking", UPD_CHECKING }, { "current", UPD_UP_TO_DATE }, { "available", UPD_AVAILABLE },
		{ "downloading", UPD_DOWNLOADING }, { "downloaded", UPD_DOWNLOADED }, { "ask", UPD_DOWNLOADED },
		{ "installing", UPD_INSTALLING }, { "installed", UPD_INSTALLED }, { "failed", UPD_FAILED } };
	char name[16];
	unsigned row = 0, k = 0;
	const int n = sscanf(arg, "%15[a-z]:%u", name, &row);
	while (k < sizeof of / sizeof of[0] && (n < 1 || strcmp(name, of[k].name)))
		k++;
	if (k == sizeof of / sizeof of[0])
		return false;
	upd_init(&g_upd);
	g_upd.at = of[k].at;
	g_upd.op = g_upd.at == UPD_CHECKING ? UPD_OP_CHECK : g_upd.at == UPD_DOWNLOADING ? UPD_OP_DOWNLOAD
	         : g_upd.at == UPD_INSTALLING ? UPD_OP_INSTALL : UPD_OP_NONE;
	g_upd.writing = g_upd.at == UPD_INSTALLING;
	upd_name(&g_upd, "9.9.9", 30100000);
	g_upd.done = 13800000;
	if (g_upd.at == UPD_FAILED) {
		g_upd.fail = UPD_F_SERVER;
		g_upd.fail_op = UPD_OP_DOWNLOAD;
		snprintf(g_upd.detail, sizeof g_upd.detail, "a sample of the program's own words");
	}
	g_pwr_guard = st->pwr_can;
	update_page_turn(st, 1);
	st->upd_ms = LAUNCH_SWEEP_MS / 2;
	if (n == 2) {
		st->srows = true;
		st->srow = g_set.sw_row;
		upp_open(&st->upp);
		st->upp.sel = row;
		st->upp.ask = !strcmp(name, "ask");
	}
	return true;
}

/* NAV_UPDATE: what the page asked for */
static void update_act(struct state *st)
{
	char err[PATH_MAX + 64] = "", why[PATH_MAX + 96] = "", said[320];
	enum upd_src src = g_upd.from.src;      /* a download and Try Again: where the version, or the failure, came from */
	enum upd_op op = UPD_OP_NONE;
	switch (st->upp.act) {
	case UPP_CHECK:    op = UPD_OP_CHECK; src = UPD_S_NETWORK; break;
	case UPP_DOWNLOAD: op = UPD_OP_DOWNLOAD; break;
	case UPP_START:    op = UPD_OP_INSTALL; break;
	case UPP_RETRY:    op = upd_retry(&g_upd); break;
	case UPP_CANCEL:
		printf("[update] cancel: %s\n", upd_cancel(&g_upd) ? "asked" : "nothing to stop now");
		return;
	case UPP_DISMISS:
		upd_dismiss(&g_upd);
		printf("[update] the failure closed: %s\n", upd_at_word[g_upd.at]);
		return;
	case UPP_SET: {
		g_upd_on = uset_next(&upd_set_def, g_upd_on);
		const int rc = uset_save(&upd_set_def, g_gclk.data_dir, g_upd_on, why, sizeof why);
		printf("[update] the check at start: %s, %s%s%s\n", upd_set_def.tok[g_upd_on == UPD_OFF], rc ? "NOT saved" : "saved",
		       rc ? ": " : "", rc ? why : "");
		if (rc)
			notif_show_answer(st, NOTIF_T_SETTINGS, NOTIF_ERROR, "The update setting was not saved");
		return;
	}
	default: break;
	}
	if (op == UPD_OP_NONE)
		return;
	st->upp.refused = upd_start(&g_upd, op, src, g_upd_prog, title_is_open(), 0, err, sizeof err);
	st->upd_gen++;
	if (st->upp.refused != UPD_F_NONE)
		printf("[update] %s not started: %s%s%s\n", upd_op_word[op], upd_fail_text(&g_upd, st->upp.refused, said, sizeof said), err[0] ? " " : "", err);
	else
		printf("[update] %s%s: %s, pid %d\n", upd_op_word[op], g_upd.from.src == UPD_S_USB ? " (USB)" : "", g_upd_prog, (int)g_upd.run.pid);
}
static void update_turn(struct state *st, bool up, uint64_t now)
{
	char line[NOTIF_TEXT_MAX];
	if (up && g_upd_back_due) {
		g_upd_back_due = false;
		ups_returned_text(&g_upd_back, line, sizeof line, 0);
		notif_show(st, NOTIF_T_SYSTEM, NOTIF_ERROR, line);
		upd_said_write(&g_upd_back, g_gclk.data_dir);
	}
	if (upd_auto_turn(&g_upd_auto, &g_upd, up, g_upd_on != UPD_OFF, has_address, UPD_MARK, g_upd_prog, now, 0))
		printf("[update] the check at start: %s, pid %d\n", g_upd_prog, (int)g_upd.run.pid);
	if (upd_look(&g_upd, UPD_FOLDER, now))
		printf("[update] the install that failed writes no more, or cannot be seen any more: nothing is held\n");
	if (!upd_poll(&g_upd, UPD_FOLDER, now, update_log_line))
		return;
	if (g_upd.lost)
		printf("[update] an install may still write: games, Restart and Power off are held until it ends\n");
	printf("[update] now %s%s%s\n", upd_at_word[g_upd.at], g_upd.version[0] ? " " : "", g_upd.version);
	if (g_upd.at == UPD_INSTALLED)
		upd_said_forget(g_gclk.data_dir);       /* the same version failing again is a new event */
	if (upd_notice(&g_upd, g_upd_back.there ? g_upd_back.version : "", line, sizeof line))
		notif_show(st, NOTIF_T_SYSTEM, NOTIF_INFO, line);
}

/* A failed run's line in the log kept across reboots (launcher/copy_wait.h), its end as ariel_copy gave it. */
static void copy_log_failed(enum copy_op op, const char *id, const char *end, const char *why)
{
	if (!copy_log_post(&g_copy_log, g_gclk.data_dir, time(NULL), op, id, end, why))
		printf("[copy] %s not written: too many lines wait\n", COPY_LOG_NAME);
}
static void copy_log_run(void)
{
	char end[400];
	if (!copy_log_wanted(&g_copy, 0))
		return;
	snprintf(end, sizeof end, "end %s%s%.300s", g_copy.status[0] ? g_copy.status : "none: killed at the launcher's end",
	         g_copy.detail[0] ? " " : "", g_copy.detail);
	copy_log_failed(g_copy.op, g_copy.id[0] ? g_copy.id : g_copy.op == COPY_OP_SWEEP ? ""
	                           : pkg_wire_run(&g_copy) ? pkg_wire_log_id(&g_pkg.q.job[0]) : g_ask.id, end, g_copy.why);
}

/* The storages the run works on (Settings' ids, a bit each). The start's sweep: any of them. */
static unsigned copy_stores(void)
{
	if (g_copy.op == COPY_OP_SWEEP && !g_ask.on)
		return ~0u;
	if (pkg_wire_run(&g_copy) && !g_ask.on)
		return pkg_queue_stores(&g_pkg.q) << 1;
	const char *t = g_ask.target;
	return 1u << (g_ask.store < SET_STORES ? g_ask.store : 0) |
	       (!strncmp(t, "usb", 3) && t[3] >= '0' && t[3] < '0' + SET_DRIVES ? 2u << (t[3] - '0') : 0);
}
/* The first of them that does not answer (slow_at.h's number), or SLOW_NONE. */
static int copy_silent_on(void)
{
	const unsigned m = copy_stores() >> 1;
	for (int k = 0; k < SLOW_N; k++)
		if ((m >> k & 1u) && slow_silent(&g_io, k))
			return k;
	return SLOW_NONE;
}
/* A run that says nothing for as long as a call may take: its drives are tried (launcher/slow_io.h), which tells a slow
 * one from one that does not answer. Not while it is paused. */
static uint64_t g_copy_heard;
static void copy_listen(unsigned ev, uint64_t now)
{
	if (ev || g_copy.at != COPY_RUNNING || copy_paused(&g_copy))
		g_copy_heard = now;
	else if (now - g_copy_heard > g_io.limit) {
		slow_ask_all(&g_io, copy_stores() >> 1);
		g_copy_heard = now;
	}
}

/* A title is being removed: the library is not read, so that its page and its cover stay until the end is told (its folder
 * is out of its place from the start). Read all the same while the storage does not answer: that may last, and the others
 * go on. The end asks for it (copy_turn). */
static bool copy_keeps_library(void)
{
	return g_hold.on || (copy_removing(&g_copy) && copy_silent_on() == SLOW_NONE);
}

/* The run, or the answer that waits, as the page and Storage's titles show it. */
static void copy_show(struct state *st, const struct title *titles, int nt)
{
	int idx = -1;
	for (int k = 0; k < nt; k++)
		if (titles[k].game && !strcmp(titles[k].dir, g_copy_dir)) {
			idx = k;
			break;
		}
	struct copy_view v;
	if (g_ask.on) {
		copy_view_make(&v, idx, copy_op_word[g_ask.op], g_ask.target, g_copy_from, 0, 0, g_copy_hint);
		if (g_ask.hold == COPY_HOLD_REPORT)
			copy_view_wait(&v, 0);         /* "Waiting for the report" */
		else if (g_ask.hold == COPY_HOLD_TITLE)
			copy_view_held(&v, 0);         /* "Paused while playing", and it can be cancelled */
		else if (g_ask.hold == COPY_HOLD_DRIVE) {
			char name[32];
			copy_view_drive(&v, slow_name(slow_key(&g_io.set, g_ask.dir), name, sizeof name));     /* and cancelled */
		}
	} else if (g_copy.at == COPY_ENDED) {
		copy_view_done(&v, idx, g_copy_from, g_copy.files);    /* a delete that ended ok (g_hold) */
	} else {
		copy_view_make(&v, idx, copy_op_word[g_copy.op], g_copy.target, g_copy_from, g_copy.done, g_copy.total, g_copy_hint);
		copy_view_removal(&v, &g_copy, g_copy_from);
		if (v.no_cancel && st->pask == SET_ACT_CANCEL) {        /* the question came too late */
			st->pask = SET_ACT_NONE;
			st->pasel = 0;
		}
		copy_view_pause(&v, copy_paused(&g_copy), 0);  /* "Paused while playing", the chip "Paused" (a title kept open) */
		const int no = copy_silent_on();
		char name[32];
		if (no != SLOW_NONE && !copy_paused(&g_copy))
			copy_view_silent(&v, slow_name(no, name, sizeof name));
	}
	if (!st->copy || memcmp(&v, &g_copy_view, sizeof v)) {
		g_copy_view = v;
		st->copy = &g_copy_view;
		st->copy_gen++;
	}
	g_facts.copy_on = true;
	g_facts.copy_title = idx;
	g_facts.copy_stores = copy_stores();
	const enum copy_op op = g_ask.on ? g_ask.op : g_copy.op;
	g_facts.copy_busy = v.waiting ? SET_BUSY_WAIT : op == COPY_OP_DELETE ? SET_BUSY_DELETE
	                    : op == COPY_OP_MOVE ? SET_BUSY_MOVE : SET_BUSY_COPY;
	snprintf(g_facts.copy_name, sizeof g_facts.copy_name, "%s", g_copy_name);
	snprintf(g_facts.copy_dir, sizeof g_facts.copy_dir, "%s", g_copy_dir);
	/* Settings > Storage's titles: the run's value and note (launcher/home.h copy_list_text) */
	copy_list_text(&v, g_facts.copy_value, sizeof g_facts.copy_value, g_facts.copy_note, sizeof g_facts.copy_note);
}

/* One turn: the helper's lines (printed as [copy] lines), the page's view, the facts Options reads (the others'
 * actions off while it runs). At the end: the cancel question closed, an ok end asks for the library again. */
static void copy_turn(struct state *st, const struct title *titles, int nt)
{
	const uint64_t now = ariel_now_ns();
	unsigned ev = g_copy.at == COPY_RUNNING ? copy_poll(&g_copy) : 0;
	copy_listen(ev, now);
	const double at = (double)(now - g_copy_t0) / 1e9;
	if (ev & COPY_EV_END) {
		printf("[copy] end %s%s%s at %.2f s: %s %s (%s)%s\n", g_copy.status, g_copy.detail[0] ? " " : "", g_copy.detail, at,
		       copy_op_word[g_copy.op], g_copy_name, g_copy_dir, g_copy.term ? ", SIGTERM sent" : "");
		if (g_copy.why[0])
			printf("[copy] the drive's helper: %s\n", g_copy.why);
		fflush(stdout);
		copy_log_run();
		if (g_copy.op == COPY_OP_DELETE && !strcmp(g_copy.status, "ok") && !g_ask.on) {
			copy_show(st, titles, nt);      /* the full bar, whatever was drawn before */
			copy_hold_start(&g_hold, &g_copy, page_copying(st), now, 0);
		}
	}
	if (g_hold.on) {                /* then the end, as if it came now */
		if (!copy_hold_over(&g_hold, page_copying(st), g_stop != 0, now, 0)) {
			copy_show(st, titles, nt);
			return;
		}
		g_hold.on = false;
		ev = COPY_EV_END;
	}
	/* the end's toast: copy_end_toast decides from this turn's events (once, on the end's turn; never the sweep's) */
	char to[32], line[NOTIF_TEXT_MAX];
	copy_target_name(g_copy.target, to, sizeof to);
	if (copy_end_toast(&g_copy, ev, g_copy_name, to, g_copy_from, line, sizeof line, 0))
		notif_show(st, NOTIF_T_COPIES, NOTIF_RESULT, line);
	if (g_ask.on && g_copy.at != COPY_RUNNING) {    /* an answer that waits: nothing runs */
		copy_show(st, titles, nt);
		return;
	}
	if (g_copy.at != COPY_RUNNING && !(ev & COPY_EV_END)) {
		if (st->copy) {
			st->copy = NULL;
			st->copy_gen++;
		}
		g_facts.copy_on = false;
		return;
	}
	if (ev & COPY_EV_HEAD)
		printf("[copy] ariel-copy %d: %s, title id %s, source %s\n", g_copy.version, copy_op_word[g_copy.op],
		       g_copy.id[0] ? g_copy.id : "-", g_copy.source[0] ? g_copy.source : "-");
	if (ev & COPY_EV_TOTAL)
		printf("[copy] total %llu bytes in %llu files\n", g_copy.total, g_copy.files);
	if (ev & COPY_EV_STATE)
		printf("[copy] state %s at %.2f s\n", g_copy.state, at);
	if ((ev & COPY_EV_PROGRESS) && g_copy.total && g_copy.done * 10 / g_copy.total > g_copy_tenth) {
		g_copy_tenth = (unsigned)(g_copy.done * 10 / g_copy.total);
		printf("[copy] %llu of %llu bytes at %.2f s\n", g_copy.done, g_copy.total, at);
	}
	static unsigned gone_tenth;
	const unsigned gt = g_copy.gone_of ? (unsigned)(g_copy.gone * 10 / g_copy.gone_of) : 0;
	if ((ev & COPY_EV_REMOVED) && gt != gone_tenth)
		printf("[copy] %llu of %llu files removed at %.2f s\n", g_copy.gone, g_copy.gone_of, at);
	gone_tenth = gt;
	if (ev & COPY_EV_SWEPT)
		printf("[copy] a leftover swept (%u)\n", g_copy.swept);
	if (ev & COPY_EV_END) {
		const struct copy_end_plan p = copy_end_plan_of(&g_copy, page_copying(st), 0);
		if (p.close_question && st->pask == SET_ACT_CANCEL) {
			st->pask = SET_ACT_NONE;
			st->pasel = 0;
		}
		if (!p.reload && (g_copy.op == COPY_OP_DELETE || g_copy.op == COPY_OP_MOVE))
			look_ask(&g_look, false, false);        /* what copy_keeps_library held back */
		g_copy_plan = p;                /* the next turn reads the library again by it (reload, accept_empty) */
		if (p.close_page)
			st->page = false;       /* the title deleted: back to the Library */
		st->copy = NULL;
		st->copy_gen++;
		g_facts.copy_on = false;
		if (g_copy.op != COPY_OP_SWEEP)
			g_dmg_stale = true;     /* a damaged title may be gone, or a move may have left one */
		if (copy_end_reask(&g_copy) && set_reask(st, g_copy_dir, titles, nt))
			printf("[copy] %s: what its folder holds changed since the question: asked again\n", g_copy_name);
		return;
	}
	if (g_copy.op == COPY_OP_SWEEP || pkg_wire_run(&g_copy))        /* the start's sweep, a package: no title, no progress drawn */
		return;
	copy_show(st, titles, nt);
}

/* The Package Installer's queue (launcher/pkg_wire.h), after copy_turn's poll of the run it shares: its next job started when
 * nothing holds it, under the names the lines, the refusals and the report's save go by; each job's end told once. */
#define PKG_TOLD_NS 3000000000ull       /* Ariel's: a library read that takes longer puts the picture in later (banner_turn lays it out again) */
static void pkg_turn(struct state *st)
{
	const struct pkg_wire_now is = { .stop = g_stop, .title = title_is_open() || st->launch_a, .report = g_report.at == REPORT_RUNNING,
		                         .ask = g_ask.on, .told = g_hold.on, .sweep = !g_copy_sweep_done, .update = upd_holds(&g_upd),
		                         .library = g_copy_plan.reload || g_reg_copied };
	const struct pkg_queue_job *const e = pkg_wire_turn(&g_pkg, &is), *const j = &g_pkg.q.job[0];
	/* an installed game's notification waits for the library's read after its end, for its picture, a moment at most */
	static struct { bool on; struct pks_note o; char id[sizeof ((struct pkg_queue_job *)0)->id], line[NOTIF_TEXT_MAX]; uint64_t until; } told;
	char line[NOTIF_TEXT_MAX];
	if (told.on && (e || !is.library || ariel_now_ns() >= told.until)) {
		told.on = false;
		notif_note(st, NOTIF_T_COPIES, &told.o, told.id, told.line);
	}
	if (g_pkg.clears || g_pkg.began) {
		pkg_wire_name(&g_pkg, g_copy_name, sizeof g_copy_name);
		pkg_text(g_copy_dir, sizeof g_copy_dir, j->file);
		g_copy_from[0] = 0;
	}
	if (g_pkg.began) {
		g_copy_writes = pkg_wire_writes(&g_pkg);
		g_copy_t0 = ariel_now_ns();
		g_copy_tenth = 0;
		printf("[copy] start: %s %s (%s)%s%s, root %s, pid %d\n", copy_op_word[g_copy.op], g_copy_name, g_copy_dir,
		       j->remove ? "" : " to ", j->target, g_copy_root, (int)g_copy.pid);
		fflush(stdout);
	}
	if (!e)
		return;
	if (e->state == PKG_JOB_FAILED && !e->ran) {    /* one that ran is in the log by copy_log_run */
		snprintf(line, sizeof line, "not started: %s", pkg_reason_word[e->reason]);
		copy_log_failed(e->remove ? COPY_OP_DELETE_PACKAGE : COPY_OP_INSTALL, pkg_wire_log_id(e), line, "");
	}
	pkg_end_text(e, line, sizeof line, 0);          /* the log's, whole: the notification has its name apart */
	struct pks_note o;
	if (!pks_note_end(e, &o))
		return;
	if (o.mark != PKS_MARK_ICON) {
		notif_note(st, NOTIF_T_COPIES, &o, "", line);
		return;
	}
	told.on = true;
	told.o = o;
	memcpy(told.id, e->id, sizeof told.id);
	memcpy(told.line, line, sizeof told.line);
	told.until = ariel_now_ns() + PKG_TOLD_NS;
}

/* The run g_ask starts: ariel_copy on the folder its question was on, its page from now. No title is open
 * (copy_wait_turn), so nothing pauses it here. */
static void copy_launch(struct state *st, const struct title *titles, int nt)
{
	char prog[PATH_MAX], err[PATH_MAX + 64], line[NOTIF_TEXT_MAX];
	const enum copy_op op = g_ask.op;
	g_ask.on = false;
	g_ssd.clearing = false;
	copy_prog(prog, sizeof prog);
	if (copy_ask_start(&g_copy, prog, g_copy_root, &g_ask, 0, err, sizeof err)) {
		printf("[copy] not started: %s\n", err);
		copy_init(&g_copy);
		copy_log_failed(op, g_ask.id, "not started: the helper could not run", err);
		snprintf(line, sizeof line, "%.100s was not %s: its helper could not start", g_copy_name, copy_done_word[op]);
		notif_show(st, NOTIF_T_COPIES, NOTIF_ERROR, line);
		return;
	}
	g_copy_t0 = ariel_now_ns();
	g_copy_tenth = 0;
	printf("[copy] start: %s %s (%s)%s%s%s, root %s, %s, pid %d\n", copy_op_word[op], g_copy_name, g_copy_dir,
	       op == COPY_OP_DELETE ? "" : " to ", g_ask.target, g_ask.list ? ", from Settings > Storage" : "", g_copy_root, prog,
	       (int)g_copy.pid);
	if (g_ask.with >= 0)
		printf("[copy] the question named %ld games inside\n", g_ask.with);
	fflush(stdout);
	copy_turn(st, titles, nt);      /* the page shows the progress from now */
}

/* The place of a title's folder as its name was read: the library's, or a damaged title's (NULL: neither has it). */
static const struct copy_place *read_place(const struct title *titles, int nt, const char *dir)
{
	for (int k = 0; dir && k < nt; k++)
		if (titles[k].game && !strcmp(titles[k].dir, dir))
			return &titles[k].at;
	for (unsigned k = 0; dir && k < g_nbad; k++)
		if (!strcmp(g_bad[k].dir, dir))
			return &g_bad[k].at;
	return NULL;
}

/* The question open now (launcher/home.h set_quest_dir), once a turn after the input: its title's folder as the library
 * read it, compared once with where it leads now (g_qlook; on the SSD when that is free), and for a Delete what the folder
 * holds besides the title. Another folder: the library is to be read again (launcher/lib_look.h). While its storage does
 * not answer nothing is asked there; it is once it does. */
static void quest_turn(struct state *st, const struct title *titles, int nt)
{
	char prog[PATH_MAX];
	bool del;
	const char *dir = set_quest_dir(st, titles, nt, &del);
	const struct copy_ssd ssd = ssd_now();
	const int key = dir ? slow_key(&g_io.set, dir) : SLOW_NONE;
	static bool compared;
	if (dir && (!g_quest.on || strcmp(g_quest.dir, dir))) {
		compared = false;
		place_look_again(&g_qlook);
	}
	copy_quest_step(&g_quest, dir, read_place(titles, nt, dir), &ssd, NULL, 0);
	const bool held = ssd.busy && g_quest.ssd;
	const enum place_state at = place_look_turn(&g_qlook, &g_io, dir && !held ? dir : NULL);
	if (held || at == PLACE_SILENT)
		compared = false;
	if (dir && at == PLACE_KNOWN && !compared) {
		compared = true;
		copy_quest_step(&g_quest, dir, NULL, &ssd, &g_qlook.at, 0);
		if (!copy_quest_is(&g_quest, dir, &g_qlook.at, 0)) {
			printf("[copy] %s: not the folder its name was read from: the library is to be read again\n", dir);
			look_ask(&g_look, false, true);
			g_dmg_stale = true;
		}
	}
	copy_nest_reap(&g_nest);
	if (g_nest.run.at == COPY_RUNNING && (at == PLACE_SILENT || (g_nest.drop && atomic_load(&g_io.set.silent))))
		copy_nest_leave(&g_nest);
	const char *want = dir && del && at != PLACE_SILENT && (compared || ssd.busy) ? dir : NULL;
	if (want && g_nest.run.at != COPY_RUNNING)
		g_nest.key = key;
	copy_prog(prog, sizeof prog);
	if (!copy_nest_turn(&g_nest, prog, g_copy_root, want, &g_quest.at, ssd.busy))
		return;
	const struct nest_view *v = &g_nest.v;
	if (v->at == NEST_READY || v->at == NEST_FAILED)
		printf("[copy] %s: %u games inside%s%s%s\n", v->dir, v->found, v->root ? ", a folder games are registered from" : "",
		       v->why[0] ? "; no delete: " : "", v->why);
	g_facts.nest = *v;
	settings_refresh(st);
}

/* The target's mount as the menu knows it (slow_store.gen: another number for each mount; 0: none, or not there). */
static uint64_t target_mount(const char *target)
{
	const int k = !strncmp(target, "usb", 3) ? target[3] - '0' : SLOW_NONE;
	return !target[0] ? 0 : k < 0 || k >= SLOW_SSD ? 1 : g_io.s[k].mounted ? 2ull + g_io.s[k].gen : 0;
}

/* An answer (NAV_COPY): launcher/home.h copy_answer_of says what it starts (an Options answer on the focused title, or
 * Settings > Storage's Delete on the title its question named), and a title or a storage no longer there is refused as
 * an answer naming no storage. So is one whose folder is not the one its name was read from (another drive in its slot).
 * Refused with its toast, or kept as g_ask, which copy_wait_go starts, now when nothing holds it. */
static void copy_wait_go(struct state *st, const struct title *titles, int nt);
static void copy_begin(struct state *st, const struct title *titles, int nt)
{
	struct copy_answer a;
	char line[NOTIF_TEXT_MAX];
	if (g_hold.on) {                /* the last delete's end first: it holds up nothing that is asked for */
		g_hold.over = true;
		copy_turn(st, titles, nt);
	}
	const bool target_ok = copy_answer_of(&g_set, st, titles, nt, &a);
	/* launcher/copy_run.h, copy_run_test: the refusal's code, its log line and its toast */
	const enum copy_refuse why = copy_ask_refusal(&g_ask, g_ssd.clearing && g_ssd.sweep, &g_copy, g_copy_root, target_ok, 0);
	if (why != COPY_REFUSE_NONE) {
		const bool other = g_ask.on || g_copy.at == COPY_RUNNING;
		printf("[copy] not started: %s%s%s\n", copy_refusal_word(why), other ? ": " : "", other ? g_copy_name : "");
		if (copy_refusal_toast(why, g_copy_name, g_ask.on ? g_ask.op : g_copy.op, line, sizeof line, 0))
			notif_show(st, NOTIF_T_COPIES, NOTIF_ERROR, line);
		return;
	}
	/* where the folder leads now is looked at before the start (copy_wait_go) */
	if (!g_quest.on || strcmp(g_quest.dir, a.dir) || (a.op == COPY_OP_DELETE && !nest_ready(&g_nest.v, a.dir))) {
		static const char what[] = "not started: the title's folder changed since the question";
		printf("[copy] %s: %s %s (%s)\n", what, copy_op_word[a.op], a.name, a.dir);
		copy_log_failed(a.op, a.id, what, "");
		copy_wait_lost_text(COPY_WAIT_TITLE, a.op, a.name, "", line, sizeof line);
		notif_show(st, NOTIF_T_COPIES, NOTIF_ERROR, line);
		return;
	}
	const char *dir = a.dir, *target = a.target;
	memset(&g_ask, 0, sizeof g_ask);
	g_ask.list = st->copy_list;
	g_ask.op = a.op;
	g_ask.store = a.store;
	g_ask.bad = a.title < 0;
	g_ask.with = a.op == COPY_OP_DELETE ? nest_with(&g_nest.v) : -1;
	snprintf(g_ask.dir, sizeof g_ask.dir, "%s", dir);
	snprintf(g_ask.id, sizeof g_ask.id, "%s", a.id);
	snprintf(g_ask.target, sizeof g_ask.target, "%s", target);
	snprintf(g_copy_dir, sizeof g_copy_dir, "%s", dir);
	snprintf(g_copy_name, sizeof g_copy_name, "%s", a.name);
	snprintf(g_copy_from, sizeof g_copy_from, "%s", a.from);
	g_copy_hint = a.size;
	g_copy_writes = copy_writes_drive(g_ask.op, target, set_is_usb(a.store));
	g_ssd = (struct ssd_win){ .on = a.op == COPY_OP_DELETE && a.store == SET_SSD };
	g_ask.at = g_quest.at;
	g_ask.late = g_quest.late;
	g_ask.dst_mnt = target_mount(target);
	g_ask.on = true;
	place_look_again(&g_alook);
	copy_wait_go(st, titles, nt);
}

#define COPY_DRIVE_MS 500       /* a look at the folder longer than this is shown as waiting for its drive */
/* One turn of an answer: started once nothing holds it (copy_wait_turn) and, for a delete on the internal SSD, nothing in
 * the launcher reads that any more, the title's folder and the target looked at again first; not there any more, or
 * another folder: its toast and its log line, nothing started. */
static void copy_wait_go(struct state *st, const struct title *titles, int nt)
{
	static const char *const word[] = { [COPY_HOLD_STOP] = "the launcher ends", [COPY_HOLD_RUN] = "ariel_copy runs",
		                            [COPY_HOLD_REPORT] = "the report is being saved", [COPY_HOLD_TITLE] = "a title is open",
		                            [COPY_HOLD_SSD] = "the internal SSD is still being read",
		                            [COPY_HOLD_DRIVE] = "its drive has not answered yet" };
	const struct copy_wait_now is = { .stop = g_stop, .report = g_report.at == REPORT_RUNNING, .run = g_copy.at == COPY_RUNNING,
		                          .title = title_is_open() || st->launch_a };
	enum copy_wait_do now = copy_wait_turn(&g_ask, &is, 0);
	if (now == COPY_WAIT_NONE)
		return;
	/* its folder looked at first, off this thread (a turn or two); nothing starts on a drive that does not answer */
	const enum place_state at = place_look_turn(&g_alook, &g_io, now == COPY_WAIT_START ? g_ask.dir : NULL);
	const int no = now != COPY_WAIT_START ? SLOW_NONE : at == PLACE_SILENT ? slow_key(&g_io.set, g_ask.dir) : copy_silent_on();
	const bool silent = now == COPY_WAIT_START && (at == PLACE_SILENT || no != SLOW_NONE);
	if (now != COPY_WAIT_START)
		g_ssd.clearing = false;
	else if (!silent && at != PLACE_KNOWN) {
		if (!g_alook.since || ariel_now_ns() - g_alook.since < COPY_DRIVE_MS * 1000000ull)
			return;
		now = COPY_HOLD_DRIVE;          /* a sleeping disk spins up: the page says so, and Cancel works */
	} else if (!silent && g_ssd.on && !ssd_clear_now())
		now = COPY_HOLD_SSD;
	if (now != COPY_WAIT_START) {
		if (now != g_ask.hold) {
			g_ask.hold = now;
			printf("[copy] %s %s (%s) waits: %s\n", copy_op_word[g_ask.op], g_copy_name, g_ask.dir, word[now]);
			fflush(stdout);
			copy_turn(st, titles, nt);      /* the page says so */
		}
		return;
	}
	bool listed = g_ask.bad && copy_list_dir(&g_set, -1, g_ask.store, g_ask.dir, titles, nt, 0);
	for (int k = 0; k < nt && !listed && !g_ask.bad; k++)
		listed = titles[k].game && !strcmp(titles[k].dir, g_ask.dir) && !strcmp(titles[k].id, g_ask.id);
	if (g_ask.late && !silent && place_kept(&g_ask.at, &g_alook.at, SET_SSD_MP))
		g_ask.at = g_alook.at;          /* the SSD was mounted again since the question: the same folder there */
	g_ask.late = false;
	const enum copy_wait_lost lost = silent ? COPY_WAIT_TITLE
	                                 : copy_wait_check(&g_ask, listed, &g_alook.at, target_mount(g_ask.target), 0);
	if (!silent && lost == COPY_WAIT_SAME) {
		copy_launch(st, titles, nt);
		return;
	}
	char to[32], line[NOTIF_TEXT_MAX];
	const char *what = silent ? "not started: its storage does not answer"
	                   : lost == COPY_WAIT_TITLE ? "not started: the title's folder changed since the question"
	                                             : "not started: the target changed since the question";
	g_ask.on = false;
	g_ssd.clearing = false;
	printf("[copy] %s: %s %s (%s)\n", what, copy_op_word[g_ask.op], g_copy_name, g_ask.dir);
	copy_log_failed(g_ask.op, g_ask.id, what, "");
	copy_target_name(g_ask.target, to, sizeof to);
	copy_wait_lost_text(lost, g_ask.op, g_copy_name, to, line, sizeof line);
	if (silent)
		snprintf(line, sizeof line, "%.100s was not %s: %s is not answering", g_copy_name, copy_done_word[g_ask.op],
		         slow_name(no, to, sizeof to));
	notif_show(st, NOTIF_T_COPIES, NOTIF_ERROR, line);
	copy_turn(st, titles, nt);      /* the page as it was */
}

/* The waiting answer dropped by the user (its page's row): nothing was started. true: one waited. */
static bool copy_wait_cancel(struct state *st, const struct title *titles, int nt)
{
	if (!g_ask.on)
		return false;
	char to[32], line[NOTIF_TEXT_MAX];
	g_ask.on = false;
	g_ssd.clearing = false;
	copy_target_name(g_ask.target, to, sizeof to);
	copy_toast_text(g_ask.op, "cancelled", "", g_copy_name, to, g_copy_from, line, sizeof line, 0);
	notif_show(st, NOTIF_T_COPIES, NOTIF_RESULT, line);
	printf("[copy] cancelled while it waited: %s %s\n", copy_op_word[g_ask.op], g_copy_name);
	copy_turn(st, titles, nt);
	return true;
}

/* Play of a title refused, with its toast's text: Ariel cannot run it (home.h title_cannot_run), it is being deleted (copy_run.h copy_play_refused), it is on the
 * internal SSD while a delete works there (ssd_guard.h), or its storage does not answer (drive_space.h). */
static bool play_refused(const struct title *t, char *out, size_t n)
{
	if (title_cannot_run(t)) {              /* whatever else holds: it is never to start */
		snprintf(out, n, "%s", PKS_PS4);
		return true;
	}
	if (upd_holds(&g_upd)) {                /* the system is being installed: nothing else starts (update_run.h) */
		snprintf(out, n, UPP_PLAY, t->name);
		return true;
	}
	return copy_play_refused(&g_copy, g_copy_dir, t->dir, t->name, out, n, 0) ||
	       (t->game && ssd_play_refused(&g_ssd, &g_copy, copy_paused(&g_copy), SET_SSD_MP, g_copy_name, t->dir, out, n, 0)) ||
	       (t->game && space_play_refused(&g_io, t->dir, t->name, out, n));
}

/* A title that starts: its folder resolved and its first 4 KiB read past every cache (g_tlook), while its launch screen
 * fades in, so that a drive that does not answer is found before the title is on the screen. true: it can start. The
 * launch screen stays until then, its bar moving; launch_refused says when the drive did not answer. */
static enum place_state launch_place(const struct title *t)
{
	if (!t->game)
		return PLACE_KNOWN;
	g_tlook.touch = true;
	return place_look_turn(&g_tlook, &g_io, t->dir);
}
static bool launch_refused(const struct title *t, enum place_state at, char *out, size_t n)
{
	if (play_refused(t, out, n))
		return true;
	if (at == PLACE_SILENT)         /* past the limit, on a storage with no name or by many short waits */
		space_play_text(slow_key(&g_io.set, t->dir), t->name, out, n);
	return at == PLACE_SILENT;
}

/* The reference of a state: the full image and its exact flags, or (step > 1) those of the pixels the frame check
 * samples only (x and y = step / 2 mod step), the others left unset. */
struct refimg { struct state s; bool valid; unsigned step; uint32_t *px; bool *exact; bool *loose; bool *skip; };

/* The light shafts' uniform buffer of a state (launcher/shafts.h): the prototype's opacity (.9 to the page's .3 at the
 * page's sweep factor, faded out with a starting title's launch screen), the scrim's correction at the share of .scrim
 * left in the blurred picture (1 - page_f: launcher/backdrop.h back_look_page), Aurora's water and ground. */
static void shafts_of(const struct state *s, unsigned h, struct shafts_ubo *u)
{
	shafts_ubo_make(u, h, shafts_opacity(s->page_f, s->launch_a), 1.0f - s->page_f, s->shaft_beam,
	                back_look_aurora.water, back_look_aurora.ground);
}

/* The marine dust's motes (launcher/dust.h), made once for the screen's size (dust_make), and the uniform buffer of a
 * state: the opacity faded out with a starting title's launch screen, the scrim's correction off the page only (as the
 * shafts'), Aurora's dust and ground. */
static struct dust_mote *dust_motes;
static unsigned dust_n;

static int dust_init(unsigned w, unsigned h)
{
	dust_n = dust_count(w, h);
	if (!(dust_motes = malloc((size_t)dust_n * sizeof *dust_motes)))
		return -1;
	dust_make(dust_motes, dust_n, dust_stage_w(w, h));
	return 0;
}

static void dust_of(const struct state *s, unsigned w, unsigned h, struct dust_ubo *u)
{
	dust_ubo_make(u, w, h, s->dust_t, dust_opacity(s->launch_a), 1.0f - s->page_f, DUST_AURORA, back_look_aurora.ground);
}

/* step 1: every pixel (frame 0, the last frame, --dump); GRID: the frame check's samples only. A reference with the
 * backdrop costs ~0.65 s at 2560 x 1080 in full (every pixel of the full-screen art and its scrim through blend_ref,
 * measured on the dev PC 2026-11-17); each move asked two (the move, the backdrop's arrival), and built in full in
 * the loop the menu stood still ~1.3 s a move (the author: "heavy"). The samples are 1 pixel in GRID x GRID. */
static int ref_build(struct refimg *r, const struct ui_font *f, const struct ui_image *im, const struct ui_image *back,
                     const struct lib_geom *g, uint32_t cbw, unsigned w, unsigned h, const struct title *t, unsigned nt,
                     const struct state *s, unsigned step)
{
	static struct ui_quad q[5][MAX_QUADS];
	struct layers L = { { q[0], 0, MAX_QUADS, false, 0, 0 }, { q[1], 0, MAX_QUADS, false, 0, 0 }, { q[2], 0, MAX_QUADS, false, 0, 0 },
	                    { q[3], 0, MAX_QUADS, false, 0, 0 } };
	struct ui_list top = { q[4], 0, MAX_QUADS, false, 0, 0 };
	scene_boot(&L, &top, f, g, w, h, t, nt, s, &ui_themes[UI_AURORA]);
	for (unsigned y = (unsigned)ui_grid_first(0, step); y < h; y += step)
		for (unsigned x = (unsigned)ui_grid_first(0, step); x < w; x += step) {
			r->px[(size_t)y * w + x] = CLEAR;
			r->exact[(size_t)y * w + x] = true;
			r->loose[(size_t)y * w + x] = false;
			r->skip[(size_t)y * w + x] = false;
		}
	r->valid = false;
	struct shafts_ubo su;
	shafts_of(s, h, &su);
	struct dust_ubo du;
	dust_of(s, w, h, &du);
	if (L.under.overflow || L.img.overflow || L.over.overflow || L.back.overflow || top.overflow ||
	    (L.back.n && !back->rgba) ||
	    (L.back.n && ui_reference_grid(&L.back, NULL, back, cbw, r->px, w, h, w, r->exact, NULL, step)) ||
	    (s->shafts && shafts_ref(&su, r->px, w, h, w, r->exact, r->loose, step)) ||
	    (s->dust && dust_ref(&du, dust_motes, dust_n, r->px, w, h, w, r->exact, r->loose, step)) ||
	    ui_reference_move(&L.under, f, NULL, cbw, r->px, w, h, w, r->exact, NULL, step, r->skip) ||
	    ui_reference_move(&L.img, NULL, im, cbw, r->px, w, h, w, r->exact, NULL, step, r->skip) ||
	    ui_reference_move(&L.over, f, NULL, cbw, r->px, w, h, w, r->exact, NULL, step, r->skip) ||
	    ui_reference_move(&top, NULL, im, cbw, r->px, w, h, w, r->exact, NULL, step, r->skip))
		return -1;
	/* a later layer that made the pixel exact again (an opaque one) ends the shafts' and dust's wider tolerance there */
	for (unsigned y = (unsigned)ui_grid_first(0, step); y < h; y += step)
		for (unsigned x = (unsigned)ui_grid_first(0, step); x < w; x += step)
			r->loose[(size_t)y * w + x] &= !r->exact[(size_t)y * w + x];
	r->s = *s;
	r->step = step;
	r->valid = true;
	return 0;
}

/* exact: 0; rounded: 1; loose (the shafts' two passes and the dust: launcher/shafts.h shafts_ref, dust.h dust_ref): 2 */
static bool px_ok(uint32_t got, uint32_t want, bool exact, bool loose)
{
	const int tol = exact ? 0 : loose ? 2 : 1;
	for (unsigned c = 0; c < 4; c++) {
		const int d = (int)(got >> (8 * c) & 0xff) - (int)(want >> (8 * c) & 0xff);
		if (d > tol || d < -tol)
			return false;
	}
	return true;
}

/* Every pixel (grid 1) or every GRID-th one. Returns the wrong count; drawn: pixels the UI changes. */
static uint64_t check(const struct refimg *r, const uint32_t *img, unsigned w, unsigned h, unsigned pitch_px,
                      unsigned step, uint64_t *judged, uint64_t *drawn, unsigned *fx, unsigned *fy, uint32_t *fgot)
{
	uint64_t wrong = 0;
	*judged = *drawn = 0;
	for (unsigned y = step / 2; y < h; y += step)
		for (unsigned x = step / 2; x < w; x += step) {
			const uint32_t got = img[(size_t)y * pitch_px + x], want = r->px[(size_t)y * w + x];
			if (r->skip[(size_t)y * w + x])        /* a scaled image's texel edge (launcher/ui.h ui_texel) */
				continue;
			(*judged)++;
			*drawn += want != CLEAR;
			if (!px_ok(got, want, r->exact[(size_t)y * w + x], r->loose[(size_t)y * w + x]) && !wrong++) {
				*fx = x;
				*fy = y;
				*fgot = got;
			}
		}
	return wrong;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "[error] cannot open %s\n", path);
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = n > 0 ? malloc((size_t)n) : NULL;
	if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) {
		fclose(f);
		free(p);
		fprintf(stderr, "[error] cannot read %s\n", path);
		return NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return p;
}

static uint32_t straight_alpha_word(void)
{
	struct ariel_blend_control bc;
	ariel_blend_control_init(&bc);
	ariel_blend_control_set_color(&bc, ARIEL_BLEND_SRC_ALPHA, ARIEL_BLEND_FUNC_ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
	ariel_blend_control_set_alpha(&bc, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
	ariel_blend_control_set_separate_alpha(&bc, true);
	ariel_blend_control_set_enable(&bc, true);
	return bc.cb_blend_control;
}

/* The pad: edges and repeats into moves. A direction held repeats (DESIGN.md "Repeat"); the bottom button, the right
 * one (back) and the shoulders (L1 / R1: the sections) act on their press. */
enum { DIR_NONE, DIR_LEFT, DIR_RIGHT, DIR_UP, DIR_DOWN };
struct nav {
	int held; uint64_t next_ns; uint32_t prev_buttons, prev_sys; unsigned home;
	bool cross_edge, back_edge; int shoulder;       /* this update's presses: the bottom, the right, L1 -1 / R1 +1 */
	bool opt_edge;                  /* Options pressed (the open title's question, Home with the title open) */
	bool sq_edge;                   /* Square pressed (the notification list's Delete) */
	bool block;
	uint8_t right_y, dead;          /* the right stick's last y (at rest until read), the pad's dead zone (patches_stick) */
	uint32_t stick;                 /* the left stick's direction folded into seen[] (hm_stick_dirs) */
	/* every state this update read, unblocked, the left stick folded in as D-pad bits (the Home menu
	 * over Home steps on each: launcher/home_menu.h) */
	uint32_t seen[ARIEL_PAD_QUEUE_MAX];
	int nseen;
};
struct move { int dx, dy; bool repeat; };   /* repeat: a held direction's, not a press */

static bool nav_edge(uint32_t b, uint32_t prev, uint32_t bit)
{
	return (b & bit) && !(prev & bit);
}

/* The right stick's dead zone of the pad in use now (it may be another than last turn's). */
static uint8_t pad_dead_right(struct ariel_pad *pad)
{
	struct ariel_pad_info info = { 0 };
	return ariel_pad_get_info(pad, &info) ? 0 : info.dead_zone_right;
}

static struct move nav_update(struct nav *n, struct ariel_pad *pad, uint64_t now)
{
	struct ariel_pad_data s[ARIEL_PAD_QUEUE_MAX];
	const int cnt = pad_ctl_read(pad, s, ARIEL_PAD_QUEUE_MAX);
	int move = DIR_NONE;
	n->cross_edge = n->back_edge = n->opt_edge = n->sq_edge = false;
	n->shoulder = 0;
	n->nseen = 0;
	for (int i = 0; i < cnt; i++) {
		const uint32_t b = s[i].buttons;
		if (n->block) {         /* after a title: nothing until every button is released */
			n->block = b != 0;
			n->prev_buttons = b;
			continue;
		}
		n->seen[n->nseen++] = b | hm_stick_dirs(&n->stick, s[i].left_x, s[i].left_y);
		n->cross_edge |= nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_CROSS);
		n->opt_edge |= nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_OPTIONS);
		n->sq_edge |= nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_SQUARE);
		n->back_edge |= nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_CIRCLE);
		if (nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_L1))
			n->shoulder = -1;
		if (nav_edge(b, n->prev_buttons, ARIEL_PAD_BUTTON_R1))
			n->shoulder = 1;
		n->prev_buttons = b;
	}
	const uint32_t sys = pad_ctl_system_buttons(pad);
	if (ho_home_edge(&n->prev_sys, sys))
		n->home++;
	/* the direction held now: D-pad, else the left stick beyond 64 from rest */
	const struct ariel_pad_data *last = cnt > 0 ? &s[cnt - 1] : NULL;
	if (last) {
		n->right_y = last->right_y;
		n->dead = pad_dead_right(pad);
	}
	int dir = DIR_NONE;
	if (last && !n->block) {
		if (last->buttons & ARIEL_PAD_BUTTON_LEFT) dir = DIR_LEFT;
		else if (last->buttons & ARIEL_PAD_BUTTON_RIGHT) dir = DIR_RIGHT;
		else if (last->buttons & ARIEL_PAD_BUTTON_UP) dir = DIR_UP;
		else if (last->buttons & ARIEL_PAD_BUTTON_DOWN) dir = DIR_DOWN;
		else if (last->left_x < 128 - 64) dir = DIR_LEFT;
		else if (last->left_x > 128 + 64) dir = DIR_RIGHT;
		else if (last->left_y < 128 - 64) dir = DIR_UP;
		else if (last->left_y > 128 + 64) dir = DIR_DOWN;
		if (dir != n->held) {
			n->held = dir;
			if (dir) {
				move = dir;
				n->next_ns = now + REPEAT_FIRST_NS;
			}
		}
	}
	bool repeat = false;
	if (!move && n->held && now >= n->next_ns) {
		move = n->held;
		n->next_ns = now + REPEAT_NEXT_NS;
		repeat = true;
	}
	const struct move m = { move == DIR_LEFT ? -1 : move == DIR_RIGHT ? 1 : 0,
	                        move == DIR_UP ? -1 : move == DIR_DOWN ? 1 : 0, repeat };
	return m;
}

/* ---- a title (sdk/PROPOSAL-title-launch.md) ---- */

struct lease { int fd; uint32_t lessee; bool live; };

static void lease_revoke(void *arg)
{
	struct ariel_display *ds = ((void **)arg)[0];
	struct lease *l = ((void **)arg)[1];
	if (!l->live)
		return;
	const int r = drmModeRevokeLease(ds->dev->fd, l->lessee);
	/* ENOENT: the lessee is already gone (its file closed when the title ended) */
	printf("[title] lease %u revoked: %s\n", l->lessee, !r ? "ok" : r == -ENOENT ? "already ended" : strerror(-r));
	l->live = false;
}

struct auto_cfg { const char *name; unsigned count; int sig; double sig_at, home_at, open_at; bool no_modeset; };

/* The overlay plane as the next commit shows it (sdk/src/display.c overlay_props: buf[front] at (x, y) in the CRTC,
 * 1:1, while visible), for `frame` (launcher/pad_ctl.h): its place in the primary buffer's pixels, the primary
 * being placed at (place.x, place.y) (place_commit's CRTC_X/Y). A primary placed at another size than its buffer
 * (a scaled picture) is not composed: the overlay's pixels would not map 1:1 */
static struct pad_ctl_plane pad_ctl_overlay_of(struct ariel_display *ds)
{
	const struct ariel_overlay *o = &ds->overlay;
	struct pad_ctl_plane p = { .px = NULL };
	if (!o->on)
		return p;
	unsigned pitch = 0;
	p.px = ariel_display_overlay_front(ds, &pitch);
	p.pitch_px = pitch;
	p.w = o->w, p.h = o->h;
	p.x = o->x - ds->place.x;
	p.y = o->y - ds->place.y;
	p.visible = o->visible;
	if (!ds->place.on || ds->place.w != ds->width || ds->place.h != ds->height)
		p.skip = "the primary is not placed 1:1";
	return p;
}

/* The overlay on, fully transparent (one commit): before each title's lease, and when the screen
 * is given back to a title kept open behind Home (its flips stand aside until the bit clears). */
static int hud_overlay_on(struct ariel_display *ds)
{
	unsigned pitch = 0;
	uint32_t *back = ariel_display_overlay_back(ds, &pitch);
	pad_ctl_overlay_drawing(back);                  /* a `frame` reading it retakes its read (launcher/pad_ctl.h) */
	for (unsigned y = 0; y < ds->overlay.h; y++)
		memset(back + (size_t)y * pitch, 0, (size_t)ds->overlay.w * 4u);
	ariel_display_overlay_show(ds, true, 0, 0);
	if (ariel_display_overlay_commit(ds, FLIP_TIMEOUT_MS)) {
		ariel_display_overlay_show(ds, false, 0, 0);
		return -1;
	}
	return 0;
}

/* the HUD's thread pointed at the buffer the plane now scans out (after hud_overlay_on) */
static void hud_attach(struct ariel_display *ds, struct ariel_frame_ring *ring, const struct home_menu *menu)
{
	unsigned pitch = 0;
	uint32_t *front = ariel_display_overlay_front(ds, &pitch);
	if (!hud_live_reset_menu(&g_hud, ring, front, ds->overlay.w, ds->overlay.h, pitch, g_layer, menu)) {
		/* the rectangle fixed at the corner the title starts with (the menu cannot change it) */
		unsigned x = HUD_X, y = HUD_Y;
		hud_box(hudset_use(HUDSET_POSITION, ring->hud_corner), ds->overlay.w, ds->overlay.h, &x, &y);
		hud_live_reset(&g_hud, ring, front + (size_t)y * pitch + x, pitch);
		printf("[hud] no layer for the Home menu: Home held %.1f s closes the title, as before the menu\n",
		       TITLE_HOME_HOLD_NS / 1e9);
	}
}

/* The HUD for one title (launcher/hud_live.h): the overlay on, fully transparent, before the lease
 * (one commit; none while the title runs) and the frame records' block for the title, its status
 * page given the HUD level. true: *perf_fd is the block's memfd, to be named to the title. */
static bool hud_begin(struct ariel_display *ds, int *perf_fd, const struct home_menu *menu, unsigned rate_cap)
{
	*perf_fd = -1;
	if (!g_overlay)
		return false;
	if (hud_overlay_on(ds)) {
		printf("[hud] the overlay commit failed: no HUD for this title\n");
		return false;
	}
	const int fd = memfd_create("ariel-perf", MFD_CLOEXEC);
	struct ariel_frame_ring *ring = fd < 0 ? NULL : ariel_frame_ring_map(fd);
	if (!ring) {
		printf("[hud] the frame records' block: %s: no HUD for this title\n", strerror(errno));
		if (fd >= 0)
			close(fd);
		ariel_display_overlay_show(ds, false, 0, 0);    /* off with the modeset after the title */
		return false;
	}
	__atomic_store_n(&ring->hud, g_hud_level, __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_opacity, g_hud_opacity, __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_size, (uint16_t)g_hud_size, __ATOMIC_RELEASE);
	__atomic_store_n(&ring->hud_corner, (uint16_t)g_hud_corner, __ATOMIC_RELEASE);
	title_opts_publish_rate_cap(ring, rate_cap);    /* the stored cap, the word that wins in the runtime (3A) */
	hud_attach(ds, ring, menu);
	printf("[hud] level %u over the title: the overlay on, transparent (one commit before the lease, none while "
	       "it runs)\n", g_hud_level);
	*perf_fd = fd;
	return true;
}

/* After the title: the thread joined, the plane off with the launcher's modeset, the block unmapped. */
static void hud_end(struct ariel_display *ds)
{
	const bool ran = g_hud.thr_on;
	hud_live_stop(&g_hud);
	if (ran)
		printf("[hud] %u drawings, the machine read %u times (the clock's mutex busy %u); the thread at %s, %s %#" PRIx64
		       "\n", g_hud.draws, g_hud.mach_reads, g_hud.clk_busy,
		       g_hud.niced ? "nice 10" : "nice 0 (setpriority refused)",
		       g_hud.cpus ? "pinned to the system's CPUs, mask" : "not pinned (no CPU outside the title's 0x1fff), mask",
		       g_hud.cpus);
	if (ran && g_hud.scr)
		printf("[hud] the Home menu drawn %u times, the longest drawing and writing of the screen %.1f ms; the banner "
		       "%u pictures, %u drawings; the hand-overs' mutex found busy %u times\n", g_hud.menu_draws,
		       g_hud.menu_max_ns / 1e6, g_hud.nb_pics, g_hud.nb_draws, g_hud.mu_busy);
	ariel_display_overlay_show(ds, false, 0, 0);
	if (g_hud.ring)
		munmap(g_hud.ring, sizeof *g_hud.ring);
	g_hud.ring = NULL;
}

/* The title open now (sdk/PROPOSAL-home-with-title-open.md): running on the screen, or behind
 * Home (on_home) with its flips standing aside (launcher/hold.h). One at a time (3A). */
static struct open_title {
	bool active, on_home, resumable, hud, autorun, sig_sent;
	unsigned idx;                   /* its index in the titles now (home_open.h HO_NOT_LISTED: none) */
	const struct title *t;          /* own: the library's array is filled again when it changes (title_follow.h) */
	struct title own;
	uint64_t stuck_at;              /* title_stuck: Home not asked for before this */
	char id[sizeof ((struct title *)0)->id];    /* its title id for app.db (launcher/appdb.h; "": a titles.conf
	                                             * line, not an app), taken at its start */
	struct title_run r;
	struct lease l;
	void *arg[2];                   /* lease_revoke's: the display and l */
	struct home_menu menu;
	uint32_t menu_stick;            /* the left stick's direction the menu sees (hm_stick_dirs) */
	uint32_t menu_pad;              /* the last state read (buttons and stick), held while none is new */
	unsigned menu_nl_gen;           /* the store's change count the menu's list was last made from (g_nb_gen) */
	struct hold hold;
	struct probe *pr;
	uint64_t t0;
	uint64_t home_since;            /* behind Home (on_home) from here */
	uint64_t home_ns;               /* the time it spent behind Home before that: not foreground (appdb_ended, A5) */
	/* the title's dialogs (launcher/dialog_host.h): its page (NULL: none), the keyboard, its pad */
	struct ariel_dialog_page *dlg_page;
	struct dlg_host dlg;
	struct osk osk;
	struct osk_pad osk_pad;
	struct osk_move osk_move;       /* the right stick moves the keyboard; its place, kept until the title closes */
	uint32_t osk_buttons;           /* menu_pad as the keyboard gets it (osk_move_state: an R3 held back) */
	struct osk_pad msg_pad;         /* the message, error and save data dialogs' pad (launcher/msg_pad.h) */
	/* a save data dialog's details, read when its request opens (launcher/save_list.h), save_n of them */
	struct save_info save_infos[SAVEL_INFOS_MAX];       /* the rows, the new item row's too */
	unsigned save_n;
	char save_id[ARIEL_TITLE_ID_MAX];       /* the title id its saves are under ("" none), set at dialog_begin */
	uint64_t osk_since;             /* the keyboard's last change: the caret blink's phase (osk_draw.h) */
	/* --auto: the scripted Home, absolute times (0: none) */
	uint64_t auto_open;             /* when the menu opened (its presses follow) */
	uint64_t auto_press_at;         /* Home pressed (the menu) from here, for AUTO_HOME_PRESS_NS */
	uint64_t auto_hold_at;          /* Home held (to Home) from here, for AUTO_HOME_HOLD_NS */
	uint64_t auto_resume_at;        /* on Home: the title resumed by the launcher at this time */
	uint64_t auto_home_t0;          /* on Home: the scripted presses of auto_on_home from here */
	unsigned auto_home_step;        /* the next of them */
} g_open;
static bool title_is_open(void)
{
	return g_open.active;
}
static void open_title_follow(const struct title *titles, int nt)
{
	if (g_open.active)
		g_open.idx = title_follow_open(&g_open.own, titles, nt);
}

/* --auto-home-open on Home (step 2b): the menu over Home and the Close title question, each opened
 * and dismissed through the rules (a press: down, then up), before the title is resumed at
 * AUTO_ON_HOME_NS. */
enum { AUTO_HOME_BTN, AUTO_HOME_HOME, AUTO_HOME_OPTIONS };
static const struct { double at; int kind; uint32_t b; } auto_on_home[] = {
	{ 1.0, AUTO_HOME_HOME, 0 },                             /* the menu over Home */
	{ 2.0, AUTO_HOME_BTN, ARIEL_PAD_BUTTON_CIRCLE },        /* dismissed: Home stays */
	{ 3.0, AUTO_HOME_OPTIONS, 0 },                          /* the question on the open title */
	{ 4.0, AUTO_HOME_BTN, ARIEL_PAD_BUTTON_CIRCLE },        /* dismissed */
};

/* The Home menu and the Close title question over Home (sdk/PROPOSAL-home-with-title-open.md 3A):
 * the same drawing as over the title (launcher/home_menu_draw.h, the UI track's; m->where tells it
 * where it is), on the launcher's own overlay plane. The launcher holds the screen then, so the
 * layer goes through the overlay's back buffer and rides on the launcher's next flip (no HUD
 * thread on Home: the loop draws it, on each change of the menu and when a transition is due). */
static uint64_t g_home_layer_due;       /* the drawing's next turn of a running transition (0: none) */

static void home_layer_show(struct ariel_display *ds, const struct home_menu *m, uint64_t now)
{
	g_home_layer_due = 0;
	if (!g_overlay || !g_layer || !g_hud.ui_font)
		return;
	if (m->view == HM_CLOSED) {
		ariel_display_overlay_show(ds, false, 0, 0);
		return;
	}
	const unsigned w = ds->overlay.w, h = ds->overlay.h;
	memset(g_layer, 0, (size_t)w * h * 4u);         /* system memory: the drawing reads what it blends over */
	struct canvas c = { .px8 = g_layer, .pitch8 = w, .w = w, .h = h, .font = g_hud.ui_font };
	cv_text_reset(&c);
	const uint64_t again = home_menu_draw(&c, m, &ui_themes[UI_AURORA], now);
	g_home_layer_due = again ? now + again : 0;
	while (ds->queued >= 0)                         /* the back buffer is not scanned out once the flip landed */
		if (ariel_display_dispatch(ds, FLIP_TIMEOUT_MS))
			return;
	unsigned pitch = 0;
	uint32_t *back = ariel_display_overlay_back(ds, &pitch);
	pad_ctl_overlay_drawing(back);                  /* a `frame` reading it retakes its read (launcher/pad_ctl.h) */
	for (unsigned y = 0; y < h; y++)
		memcpy(back + (size_t)y * pitch, g_layer + (size_t)y * w, (size_t)w * 4u);
	ariel_display_overlay_show(ds, true, 0, 0);
}

#define AUTO_HOME_PRESS_NS 300000000ull         /* a press: shorter than the 1.0 s hold */
#define AUTO_HOME_HOLD_NS  1300000000ull        /* a hold: past the 1.0 s */
#define AUTO_ON_HOME_NS    5000000000ull        /* --auto-home-open: on Home, then back to the title */

/* The title's dialog page (system/libs/dialog_page.h): a fresh memfd, mapped and set up before the
 * title starts, only when the keyboard can be drawn over it (layer: the HUD thread runs with the
 * layer, launcher/hud_live.h; the Home menu's own condition). The fd for the child (the launcher
 * keeps the mapping), or -1: no page, printed, the title runs without one (the runtime sees no
 * ARIEL_DIALOG_FD). */
/* dialog_host.h's test of a save's record (amendment 5, 23A): save_list.h's, under the title's id */
static bool dialog_save_has(void *ctx, int32_t user, const char *name, uint32_t len)
{
	const struct open_title *o = ctx;
	return save_list_has(g_save_root, user, o->save_id, name, len);
}

static int dialog_begin(struct open_title *o, bool layer)
{
	o->dlg_page = NULL;
	dlg_host_init(&o->dlg, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);      /* the keyboard, the message dialogs, the saves (1 to 5) */
	/* the title id by the runtime's rule from the title's folder (title_id_rule.h: its param.json read as
	 * the runtime reads it), so the folder is the one the title's saves were written in */
	snprintf(o->save_id, sizeof o->save_id, "%s", o->t->game && !strcmp(g_tlook.dir, o->t->dir) ? g_tlook.id : "");
	dlg_host_save_has(&o->dlg, dialog_save_has, o);
	o->osk.on = false;
	o->osk_pad = (struct osk_pad){ 0 };
	o->osk_buttons = 0;
	osk_move_title(&o->osk_move, g_hud.scr_w, g_hud.scr_h);         /* the bottom centre (PROPOSAL-osk-move.md 4A) */
	o->msg_pad = (struct osk_pad){ 0 };
	o->osk_since = 0;
	if (!layer) {
		printf("[dialog] no layer over the title (no overlay or no HUD thread): no dialog page, this title's "
		       "dialogs are not shown\n");
		return -1;
	}
	const int fd = memfd_create("ariel-dialog", MFD_CLOEXEC);
	struct ariel_dialog_page *p = fd < 0 ? NULL : ariel_dialog_page_map(fd);
	if (!p) {
		printf("[dialog] the dialog page: %s: this title's dialogs are not shown\n", strerror(errno));
		if (fd >= 0)
			close(fd);
		return -1;
	}
	ariel_dialog_page_init(p);
	o->dlg_page = p;
	return fd;
}

/* After the title: a dialog still up closed with no answer, the page unmapped. */
static void dialog_end(struct open_title *o)
{
	if (o->dlg.up)
		printf("[dialog] request %u closed with the title, no answer\n", o->dlg.cur);
	dlg_host_title_ended(&o->dlg, &o->osk);
	o->menu.dialog = false;
	if (o->dlg_page)
		munmap(o->dlg_page, sizeof *o->dlg_page);
	o->dlg_page = NULL;
}

/* The Done key's label from the title's enter label value (DESIGN.md "Text field": AnyPS5 6c1efc7,
 * level 3: 1 Send, 2 Search, 3 Go, otherwise Done); NULL: "Done" (osk_draw.h). */
static const char *dialog_enter_label(int32_t enter)
{
	return enter == 1 ? "Send" : enter == 2 ? "Search" : enter == 3 ? "Go" : NULL;
}

/* The compact form the title's keyboard has (DESIGN.md "Text field": libSceIme's panel is the keys alone, the title
 * draws the text), and its default box (launcher/osk_move.h). */
static enum oskd_form dialog_form(const struct open_title *o)
{
	return o->dlg.kind == ARIEL_DLG_KIND_PANEL ? OSKD_PANEL : OSKD_FIELD;
}

static struct osk_move_box dialog_box(const struct open_title *o)
{
	const struct oskd_geo g = oskd_geo(dialog_form(o));
	return (struct osk_move_box){ g.x, g.y, g.w, g.h };
}

/* The dialog's state handed to the HUD thread, which draws it under the Home menu (launcher/hud_live.h):
 * after each change, and again after the layer was set up anew (back from Home). The keyboard
 * (hud_live_osk_set) or the message or save data dialog (hud_live_msg_set, one place), the other
 * handed over closed; neither up: both closed. A save data dialog's details go first, once per
 * request (hud_live_save_infos: the same request again is no copy until the layer is set up anew). */
static void dialog_show(struct open_title *o)
{
	if (!o->dlg_page)
		return;
	char from[HUD_OSK_FROM_MAX];
	if (dlg_host_save(&o->dlg)) {
		/* DESIGN.md "Save data list" (home.html sdOpen's from): "<title> · saved data" */
		snprintf(from, sizeof from, "%s \xc2\xb7 saved data", o->t->name);
		hud_live_osk_set(&g_hud, &o->osk, OSKD_FIELD, NULL, o->osk_since, 0, 0);   /* closed: a save dialog up closed any keyboard */
		hud_live_save_infos(&g_hud, o->save_infos, o->save_n, o->dlg.cur);
		hud_live_msg_set(&g_hud, &o->dlg, from);
		return;
	}
	if (dlg_host_message(&o->dlg)) {
		/* DESIGN.md "Message dialog" (home.html .md-from): "<title> · message" / "<title> · error" */
		snprintf(from, sizeof from, "%s \xc2\xb7 %s", o->t->name,
		         o->dlg.kind == ARIEL_DLG_KIND_ERROR ? "error" : "message");
		hud_live_osk_set(&g_hud, &o->osk, OSKD_FIELD, NULL, o->osk_since, 0, 0);   /* closed: a message up closed any keyboard */
		hud_live_msg_set(&g_hud, &o->dlg, from);
		return;
	}
	hud_live_msg_set(&g_hud, &o->dlg, NULL);        /* no message up: closed (no news if it was) */
	const struct osk_move_box box = dialog_box(o);
	int dx, dy;
	osk_move_place(&o->osk_move, &box, &dx, &dy);   /* where the player left it, inside the edges for this form */
	hud_live_osk_set(&g_hud, &o->osk, dialog_form(o), dialog_enter_label(o->dlg.enter), o->osk_since, dx, dy);
}

/* One turn of the title's dialogs (title_loop, while the title runs): the page polled, the pad's
 * actions given to the keyboard (n of them, its hold timed) or to a message's buttons (nm); the
 * status page told when the dialog came or went; the dialog drawn again when it changed
 * (dialog_show): the poll's event, a pad action, a progress bar's change. The keyboard moved by the right
 * stick (osk_move.h) is drawn again at its new place, when that is another pixel. */
static void dialog_turn(struct open_title *o, const enum osk_act *acts, unsigned n, const enum dlg_msg_act *macts,
                        unsigned nm, uint64_t now)
{
	const double at = (now - o->t0) / 1e9;
	const uint32_t was = o->dlg.cur;
	const bool was_up = o->dlg.up;
	const uint32_t bar_seen = o->dlg.bar_seen;      /* a bar taken inside the poll moves this (DLG_EV_NONE) */
	const enum dlg_event dev = dlg_host_poll(&o->dlg, o->dlg_page, &o->osk);
	if (dev == DLG_EV_OPENED && dlg_host_save(&o->dlg)) {
		/* the saves' details read here, in the loop, once per request (never in the HUD thread); the
		 * title id set at dialog_begin (the rows' test, dialog_save_has, used the same) */
		const char *id = o->save_id;
		o->save_n = save_list_load(o->save_infos, &o->dlg, g_save_root, o->dlg.user, id, 0);
		unsigned read = 0;
		for (unsigned i = 0; i < o->save_n; i++)
			read += o->save_infos[i].has;
		printf("[dialog] request %u opened at %.2f s: save data dialog, mode %u (%s), disp type %u, %u name(s) "
		       "given, %u row(s)%s, %u of %u save record(s) read, item style %u, focus %u%s\n", o->dlg.cur, at,
		       o->dlg.mode,
		       o->dlg.mode == ARIEL_SAVE_MODE_LIST ? "list" : o->dlg.mode == ARIEL_SAVE_MODE_SYSMSG ? "system message"
		                                                                                         : "progress bar",
		       o->dlg.disp_type, o->dlg.save_count, o->dlg.save_rows, o->dlg.save_new_row ? " (the new item first)" : "",
		       read, o->save_n, o->dlg.item_style, o->dlg.save_focus, was_up ? " (the one up closed, no answer)" : "");
		if (o->dlg.mode == ARIEL_SAVE_MODE_SYSMSG)
			printf("[dialog] request %u: system message type %u, value %llu, %u button(s)\n", o->dlg.cur,
			       o->dlg.sys_type, (unsigned long long)o->dlg.sys_value, o->dlg.buttons);
		if (!id[0])
			printf("[dialog] request %u: the title has no title id (no sce_sys/param.json nor param.sfo, or not a "
			       "game): no save details read, the rows show their directory names\n", o->dlg.cur);
		else
			printf("[dialog] request %u: the saves of title id %s (the runtime's rule)\n", o->dlg.cur, id);
	} else if (dev == DLG_EV_OPENED && dlg_host_message(&o->dlg))
		printf("[dialog] request %u opened at %.2f s: %s, mode %u, button type %u, code 0x%08X, %u bytes of "
		       "message, %u button(s)%s\n", o->dlg.cur, at,
		       o->dlg.kind == ARIEL_DLG_KIND_ERROR ? "error dialog" : "message dialog", o->dlg.mode,
		       o->dlg.button_type, (unsigned)o->dlg.code, o->dlg.msg_len, o->dlg.buttons,
		       was_up ? " (the one up closed, no answer)" : "");
	else if (dev == DLG_EV_OPENED)
		printf("[dialog] request %u opened at %.2f s: %s, max %u, %u units given, enter label %d%s\n",
		       o->dlg.cur, at, o->dlg.kind == ARIEL_DLG_KIND_PANEL ? "IME panel" : "text field", o->dlg.max,
		       o->dlg.len, (int)o->dlg.enter,
		       was_up ? " (the one up closed, no answer)" : "");
	else if (dev == DLG_EV_CLOSED && o->dlg.seen == was)
		printf("[dialog] request %u aborted by the title at %.2f s: closed, no answer\n", was, at);
	else if (dev == DLG_EV_CLOSED)
		printf("[dialog] request %u closed at %.2f s, no answer: request %u, aborted already, took its place\n",
		       was, at, o->dlg.seen);
	else if (dev == DLG_EV_REFUSED)
		printf("[dialog] request %u refused at %.2f s: kind %u, max %u, %u units (not shown)%s\n", o->dlg.seen, at,
		       o->dlg.kind, o->dlg.max, o->dlg.len, was_up ? "; the one up closed, no answer" : "");
	const uint64_t ms = now / 1000000u;
	bool changed = dev != DLG_EV_NONE || o->dlg.bar_seen != bar_seen;
	if (dev != DLG_EV_NONE)         /* the presses were read before this request was up: dropped */
		n = nm = 0;
	if (!dlg_host_keyboard(&o->dlg))
		n = 0;
	for (unsigned i = 0; i < nm && dlg_host_message(&o->dlg); i++) {
		changed = true;
		const uint32_t cur = o->dlg.cur;
		const unsigned place = o->dlg.focus;
		const bool back = macts[i] == DLG_MSG_BACK;
		const int cancel = o->dlg.cancel;
		if (dlg_host_msg_act(&o->dlg, o->dlg_page, macts[i]))
			printf("[dialog] request %u answered at %.2f s: OK, button %u (%s)\n", cur, at,
			       (unsigned)(back ? cancel : (int)place) + 1u, back ? "Back" : "chosen");
	}
	for (unsigned i = 0; i < nm && dlg_host_save(&o->dlg); i++) {
		changed = true;
		const uint32_t cur = o->dlg.cur;
		uint32_t len = 0;
		const char *dir = dlg_host_save_name(&o->dlg, o->dlg.save_focus, &len);
		const unsigned place = o->dlg.focus;
		const bool sys = o->dlg.mode == ARIEL_SAVE_MODE_SYSMSG;
		if (!dlg_host_save_act(&o->dlg, o->dlg_page, macts[i]))
			continue;
		if (sys)
			printf("[dialog] request %u answered at %.2f s: OK, button %u\n", cur, at, place + 1u);
		else if (macts[i] == DLG_MSG_BACK)
			printf("[dialog] request %u answered at %.2f s: canceled\n", cur, at);
		else if (dir)
			printf("[dialog] request %u answered at %.2f s: OK, %.*s\n", cur, at, (int)len, dir);
		else
			printf("[dialog] request %u answered at %.2f s: OK, no directory (%s)\n", cur, at,
			       o->dlg.save_new_row && o->dlg.save_focus == 0 ? "the new item row" : "the empty list's OK row");
	}
	for (unsigned i = 0; i < n && o->dlg.up; i++) {
		changed = true;
		const enum osk_event e = osk_act(&o->osk, acts[i], ms);
		const uint32_t cur = o->dlg.cur;
		const unsigned len = o->osk.len;
		if (dlg_host_end(&o->dlg, o->dlg_page, &o->osk, e)) {
			if (e == OSK_EV_DONE)
				printf("[dialog] request %u answered at %.2f s: OK, %u units given back\n", cur, at, len);
			else
				printf("[dialog] request %u answered at %.2f s: canceled, no text\n", cur, at);
		}
	}
	if (dlg_host_keyboard(&o->dlg) && osk_tick(&o->osk, ms))
		changed = true;
	/* an IME panel: the field after this turn's presses and the title's set block, to the live block */
	if (dlg_host_live(&o->dlg, o->dlg_page, &o->osk))
		changed = true;
	/* the right stick's last state, a new record or not: a held stick goes on moving the keyboard */
	const struct osk_move_box box = dialog_box(o);
	const bool moved = osk_move_turn(&o->osk_move, dlg_host_keyboard(&o->dlg) && o->menu.view == HM_CLOSED, &box, now);
	if (moved && !changed) {
		int dx, dy;
		osk_move_place(&o->osk_move, &box, &dx, &dy);
		hud_live_osk_move(&g_hud, dx, dy);
	}
	if (changed) {
		/* the prototype draws the caret anew on each change, its blink starting shown (home.html renderKbd) */
		o->osk_since = now;
		dialog_show(o);
	}
	if (o->menu.dialog != o->dlg.up) {
		o->menu.dialog = o->dlg.up;
		hm_publish(&o->menu, g_hud.ring);
	}
}

static struct title_image g_image;      /* the open title's disk image, mounted (launcher/title_image.h) */

static void argv_free(char ***v)
{
	free(*v);
}

/* Starts title t (index idx) from the folder run (t's own, or its mounted disk image) on a lease, with the words of g_tune.run. 0, or 5 when
 * it could not be launched. */
static int title_start(struct ariel_display *ds, const struct title *t, unsigned idx, const struct auto_cfg *ac,
                       bool autorun, const char *run)
{
	char cmd[sizeof t->cmd], dir[sizeof t->dir];
	snprintf(cmd, sizeof cmd, "%s", t->cmd);
	snprintf(dir, sizeof dir, "%s", run);
	/* the user's frame-rate cap of a library title (launcher/title_options.h; 0: a titles.conf line, no id, none
	 * stored): --flip-rate-cap N before the folder, nothing for 0 (sdk/PROPOSAL-frame-rate-cap.md 3A); before it
	 * --title-option for each of its Patches not at the default (launcher/title_tune.h) */
	const unsigned rate_cap = title_opts_start_cap(&g_topts, t->game, t->id);
	int argc = 0;
	const unsigned extra = g_tune.run.nword + (t->game ? title_opts_game_words(rate_cap) : 0);
	char **argv __attribute__((cleanup(argv_free))) = title_argv(cmd, extra, &argc);
	if (!argv) {
		fprintf(stderr, "[error] title %s: an empty command, or out of memory\n", t->name);
		return 5;
	}
	if (t->game) {
		const int max = argc + (int)extra + 1;
		for (unsigned i = 0; i < g_tune.run.nword; i++)
			argv[argc++] = g_tune.run.word[i];
		if ((argc = title_opts_game_argv(argv, argc, max, rate_cap, dir)) < 0)  /* the folder, one word */
			return 5;
	}
	while (ds->queued >= 0)                 /* the launcher's last flip lands first */
		if (ariel_display_dispatch(ds, FLIP_TIMEOUT_MS))
			return 5;
	static struct lease_plane planes[LEASE_MAX_PLANES];
	unsigned crtc_index;
	uint32_t objs[LEASE_MAX_OBJS];
	char why[128];
	const int np = lease_read_planes(ds->dev->fd, ds->crtc_id, &crtc_index, planes, LEASE_MAX_PLANES);
	const int nobj = np < 0 ? -1 : lease_pick(ds->crtc_id, crtc_index, ds->conn_id, planes, (unsigned)np, objs, why,
	                                          sizeof why);
	if (nobj < 0) {
		fprintf(stderr, "[error] the lease's planes: %s\n", np < 0 ? "the planes could not be read" : why);
		return 5;
	}
	struct open_title *o = &g_open;
	*o = (struct open_title){ .idx = idx, .own = *t, .autorun = autorun, .resumable = true,
	                          .hold = { .seq = o->hold.seq } };      /* the hold's numbers go on across titles */
	o->t = &o->own;
	snprintf(o->id, sizeof o->id, "%s", t->game ? t->id : "");
	struct probe *const pr = g_probe.on ? &g_probe : NULL;
	o->pr = pr;
	if (pr) {                               /* launcher/overlay_probe.h: part 1, then the title's block */
		probe_before(ds, pr, crtc_index);
		if (pr->still)
			probe_still_on(ds, pr);
		else if (pr->hud)
			probe_hud_on(ds, pr);
		if (probe_open(pr))
			return 5;
		/* the probe's block is the title's status page too (ariel_run.c takes any ARIEL_PERF_FD block as
		 * the launcher's): its rate_cap carries the stored cap, else its 0 would override the option */
		title_opts_publish_rate_cap(pr->ring, rate_cap);
	}
	int perf_fd = -1;
	hm_init(&o->menu, t->name, g_hud_level);       /* the Home menu over this title (launcher/home_menu.h) */
	o->menu.nstore = &g_notifs;     /* its bell and list (step 5): a source line names this title */
	o->menu.nl_name = nld_title_name;
	o->menu.nl_titles = o->t;
	o->menu.nl_nt = 1;
	o->menu.opacity = g_hud_opacity;
	o->menu.size = g_hud_size;
	o->menu.corner = g_hud_corner;
	o->menu_stick = o->menu_pad = 0;
	hud_live_save_forget(&g_hud);   /* a new title: its save list's scroll from the top (the thread not running) */
	o->hud = !pr && hud_begin(ds, &perf_fd, &o->menu, rate_cap);
	if (o->hud && g_launch_box.w > 0) {     /* the launch screen's bar: its segment moves until the first picture */
		unsigned pitch = 0;
		uint32_t *front = ariel_display_overlay_front(ds, &pitch);
		struct launch_box b = g_launch_box;
		picture_box(ds, &b.x, &b.y, &b.w, &b.h);        /* the bar where the plane shows it: the overlay is not scaled */
		if (b.x >= 0 && b.y >= 0 && (unsigned)(b.x + b.w) <= ds->overlay.w && (unsigned)(b.y + b.h) <= ds->overlay.h) {
			hud_live_loading(&g_hud, front + (size_t)b.y * pitch + (unsigned)b.x, pitch, (unsigned)b.w, (unsigned)b.h,
			                 (unsigned)(b.w * LAUNCH_SEG_W / LAUNCH_BAR_W), g_launch_seg);
			printf("[launch] the loading bar's segment on the overlay at (%d, %d) %dx%d until the title's first "
			       "picture\n", b.x, b.y, b.w, b.h);
		}
	}
	/* the thread before the lease: the dialog page is made only when it runs with the layer (it draws
	 * nothing until the title sets up its block; hud_end stops it on every failure below) */
	/* the machine's readings for the HUD (launcher/hud_live.h hud_live_machine), with its thread stopped: the
	 * temperature's path (set once by gclk_init, before the watcher thread exists: read with no lock), the
	 * clock's state and the watcher's mutex (the thread only tries it), this boot's CUs from the WGP map */
	if (o->hud)
		hud_live_machine(&g_hud, g_gclk.temp_path, &g_gclk_mu, &g_gclk, g_wgp.s.now_known ? g_wgp.s.now : NULL,
		                 WGPV_NUM_SA, WGPM_WGPS, WGPM_CU_PER_WGP);
	if (o->hud && !hud_live_start(&g_hud))
		printf("[hud] the HUD thread could not start: no HUD for this title\n");
	const int dialog_fd = dialog_begin(o, o->hud && g_hud.thr_on && g_hud.scr);
	o->l = (struct lease){ .live = false };
	o->l.fd = drmModeCreateLease(ds->dev->fd, objs, nobj, O_CLOEXEC, &o->l.lessee);
	if (o->l.fd < 0) {
		fprintf(stderr, "[error] drmModeCreateLease(crtc %u, connector %u, planes %u %u): %s\n", ds->crtc_id,
		        ds->conn_id, objs[2], nobj > 3 ? objs[3] : 0, strerror(-o->l.fd));
		if (pr) {
			close(pr->fd);
			probe_close(ds, pr);
		}
		if (o->hud) {
			close(perf_fd);
			hud_end(ds);
		}
		if (dialog_fd >= 0)
			close(dialog_fd);
		dialog_end(o);
		return 5;
	}
	o->l.live = true;
	o->arg[0] = ds;
	o->arg[1] = &o->l;
	title_init(&o->r);
	o->r.on_end = lease_revoke;
	o->r.on_end_arg = o->arg;
	o->r.on_reaped = gclk_reaped;
	o->r.perf_fd = pr ? pr->fd : perf_fd;
	o->r.dialog_fd = dialog_fd;
	o->r.option_fd = title_tune_answer_fd(&g_tune); /* what becomes of its Patches; g_tune keeps and closes it */
	printf("[title] %s: lease %u (crtc %u, connector %u, primary plane %u, cursor plane %u) as fd %d; starting "
	       "\"%s%s%s%s\"\n", t->name, o->l.lessee, ds->crtc_id, ds->conn_id, objs[2], nobj > 3 ? objs[3] : 0, o->l.fd,
	       t->cmd, rate_cap == 1 ? " --flip-rate-cap 1" : rate_cap == 2 ? " --flip-rate-cap 2" : "", t->game ? " " : "",
	       t->game ? run : "");
	report_src_take(t);                     /* the error report's facts: the id, the folder, the log's length now */
	/* the copy stopped before the title's process exists (3A): every check above that fails returns with no stop sent */
	copy_pause_at(COPY_PEV_SPAWN, true, "a title starts");
	pthread_mutex_lock(&g_gclk_mu);         /* held over the spawn: the watcher's setter never forks beside it */
	gclk_title_start(&g_gclk);              /* the user's clock, just before the title exists (2A) */
	const int sp = title_spawn(&o->r, argv, o->l.fd);
	pthread_mutex_unlock(&g_gclk_mu);
	close(o->l.fd);                         /* the child's copy is the only one: the lease ends with it */
	if (pr) {
		close(pr->fd);                  /* the child's copy; the launcher keeps its mapping */
		pr->fd = -1;
	}
	if (o->hud)
		close(perf_fd);                 /* the child's copy; the launcher keeps its mapping */
	if (dialog_fd >= 0)
		close(dialog_fd);               /* the child's copy; the launcher keeps its mapping */
	if (sp) {
		pthread_mutex_lock(&g_gclk_mu);
		gclk_title_end(&g_gclk, "the title did not start");
		pthread_mutex_unlock(&g_gclk_mu);
		copy_pause_at(COPY_PEV_SPAWN_FAILED, false, "the title could not start");
		lease_revoke(o->arg);
		if (pr)
			probe_close(ds, pr);
		if (o->hud)
			hud_end(ds);
		dialog_end(o);
		return 5;
	}
	o->active = true;
	o->t0 = ariel_now_ns();
	g_run_src.pid = (int)o->r.pid;          /* its stop dump's folder is named by it (system/libs/agc_dump.c) */
	appdb_started(o->id, o->t->name);       /* its start in app.db (A3): first in the Home row from now */
	if (pr)
		pr->t0 = o->t0;
	if (pr && pr->hud)
		probe_hud_start(pr, ds);
	/* the Home menu's mode (sdk/PROPOSAL-home-menu-over-title.md 2A) when its layer is drawn by a
	 * running thread; else Home held closes the title, as before the menu */
	o->r.menu = o->hud && g_hud.thr_on && g_hud.scr;
	printf("[title] Home: %s\n", o->r.menu ? "a press opens the Home menu over the title, a hold goes to Home with "
	                                         "the title kept open" : "held 1.0 s closes the title (no Home menu)");
	if (autorun && ac->open_at >= 0)
		o->auto_hold_at = o->t0 + (uint64_t)(ac->open_at * 1e9);
	else if (autorun && ac->home_at >= 0)
		o->auto_press_at = o->t0 + (uint64_t)(ac->home_at * 1e9);
	return 0;
}

/* HM_EV_RATE_CAP from the Home menu (over the title or over Home): the value stored for the running title and
 * published into its page, applied at its next flip (home_menu.h hm_rate_cap_apply; sdk/PROPOSAL-frame-rate-cap.md
 * 4A). The menu shows no note: a value not saved is said in the log and in a pop-up; it still holds for this run. */
static void menu_rate_cap(const struct home_menu *m, const struct open_title *o, const char *where)
{
	char note[PATH_MAX + 128];
	const int rc = hm_rate_cap_apply(m, &g_topts, o->id, g_hud.ring, note, sizeof note);
	printf("[menu] frame-rate cap %u for %s %s, at its next flip; %s%s\n", m->rate_cap, o->id, where,
	       rc ? "NOT saved (held for this run): " : "", note);
	fflush(stdout);
	if (rc && g_topts.path[0])      /* as on the title's page; --games keeps it in memory on purpose */
		notif_show(NULL, NOTIF_T_SETTINGS, NOTIF_ERROR, "The frame rate cap was not saved");
}

enum { TL_DONE, TL_HOME };

/* The open title was killed and still does not end: a call of it on a drive that does not answer (state D). Nothing waits
 * for it: it stays behind Home, closing, and ends when the drive answers or is removed. */
#define TITLE_STUCK_NS 1000000000ull    /* after its SIGKILL; a killed process ends in milliseconds otherwise */
static bool title_stuck(const struct title_run *r, uint64_t now)
{
	return r->killed && now - r->term_ns > r->kill_ns + TITLE_STUCK_NS;
}

/* The open title on the screen until it ends (TL_DONE) or Home is held (TL_HOME: the caller takes
 * the screen, title_go_home). */
static int title_loop(struct ariel_display *ds, struct ariel_pad *pad, const struct auto_cfg *ac)
{
	struct open_title *o = &g_open;
	struct probe *const pr = o->pr;
	if (o->dlg_page) {      /* (back from Home too) what is held now does nothing until pressed again (osk_pad.h "held") */
		struct ariel_pad_data st;
		const bool got = !pad_ctl_read_state(pad, &st);
		if (got)
			o->osk_pad.prev = o->msg_pad.prev = st.buttons | hm_stick_dirs(&o->menu_stick, st.left_x, st.left_y);
		osk_move_enter(&o->osk_move, got ? st.buttons : 0, got ? st.right_x : ARIEL_PAD_STICK_REST,
		               got ? st.right_y : ARIEL_PAD_STICK_REST, pad_dead_right(pad));
		memset(o->osk_pad.next_ms, 0, sizeof o->osk_pad.next_ms);      /* nor does it repeat */
		memset(o->msg_pad.next_ms, 0, sizeof o->msg_pad.next_ms);
	} else
		o->osk_move.sx = o->osk_move.sy = ARIEL_PAD_STICK_REST;        /* until a state is read: not what it was before Home */
	patches_turn(&g_menu_pt);
	for (;;) {
		const uint64_t now = ariel_now_ns();
		patches_drawn(&g_menu_pt, hud_live_menu_drawn(&g_hud));         /* over a title the HUD's thread draws */
		pad_ctl_turn(&(struct pad_ctl_view){ .screen = "title", .menu = &o->menu, .dlg = o->dlg_page ? &o->dlg : NULL,
		                                     .title_pid = (int)o->r.pid, .title_name = o->t->name,
		                                     .flips = ds->flips_completed }, now);     /* launcher/pad_ctl.h */
		bool home = (pad_ctl_system_buttons(pad) & ARIEL_PAD_SYSTEM_HOME) != 0;
		uint32_t auto_b = 0;            /* --auto-home's scripted press, while it is held */
		if (o->r.menu && o->auto_open)
			for (size_t i = 0; i < sizeof auto_menu / sizeof auto_menu[0]; i++)
				if (now - o->auto_open >= (uint64_t)(auto_menu[i].at * 1e9) &&
				    now - o->auto_open < (uint64_t)((auto_menu[i].at + AUTO_PRESS_S) * 1e9))
					auto_b |= auto_menu[i].b;
		enum hm_event mev = HM_EV_NONE;
		bool cap_ev = false;            /* an HM_EV_RATE_CAP among this turn's events (mev keeps the last) */
		/* the keyboard of a title's dialog has the pad while it is up and the menu is not (osk_pad.h) */
		enum osk_act acts[ARIEL_PAD_QUEUE_MAX * OSKP_ACTS_MAX];
		unsigned nacts = 0;
		/* a message's buttons the same way (msg_pad.h); both maps fed every state, the owner's alone acting */
		enum dlg_msg_act macts[ARIEL_PAD_QUEUE_MAX * MSGP_ACTS_MAX];
		unsigned nm = 0;
		if ((o->r.menu || o->dlg_page) && o->r.state == TITLE_RUNNING) {        /* every state read: the edges */
			struct ariel_pad_data q[ARIEL_PAD_QUEUE_MAX];
			const int cnt = pad_ctl_read(pad, q, ARIEL_PAD_QUEUE_MAX);
			const uint8_t dead = cnt > 0 ? pad_dead_right(pad) : 0;
			for (int i = 0; i < cnt && mev != HM_EV_CLOSE_TITLE; i++) {
				o->menu_pad = q[i].buttons | hm_stick_dirs(&o->menu_stick, q[i].left_x, q[i].left_y);
				o->osk_buttons = osk_move_state(&o->osk_move, o->menu_pad, q[i].right_x, q[i].right_y, dead);
				const bool kb = dlg_host_keyboard(&o->dlg) && o->menu.view == HM_CLOSED;
				const bool mb = (dlg_host_message(&o->dlg) || dlg_host_save(&o->dlg)) && o->menu.view == HM_CLOSED;
				const enum hm_event e = hm_buttons(&o->menu, o->menu_pad | auto_b, now);
				if (e != HM_EV_NONE)
					mev = e;
				cap_ev |= e == HM_EV_RATE_CAP;
				nacts += osk_pad_acts(&o->osk_pad, o->osk_buttons, kb, now / 1000000u, acts + nacts);
				nm += msg_pad_acts(&o->msg_pad, o->menu_pad, mb, now / 1000000u, macts + nm);
			}
			if (cnt <= 0 && mev == HM_EV_NONE)     /* nothing new: what is held stays held (no new edge) */
				mev = hm_buttons(&o->menu, o->menu_pad | auto_b, now);
			if (hm_stick(&o->menu, o->osk_move.sy, o->osk_move.dead, now) && mev == HM_EV_NONE)
				mev = HM_EV_FOCUS;
			if (cnt <= 0) { /* the same for the dialog: a held direction still repeats (osk_pad.h) */
				const bool closed = o->menu.view == HM_CLOSED;
				nacts += osk_pad_acts(&o->osk_pad, o->osk_buttons, dlg_host_keyboard(&o->dlg) && closed,
				                      now / 1000000u, acts + nacts);
				nm += msg_pad_acts(&o->msg_pad, o->menu_pad, (dlg_host_message(&o->dlg) || dlg_host_save(&o->dlg)) && closed,
				                   now / 1000000u, macts + nm);
			}
		}
		if (o->r.state == TITLE_RUNNING)
			dialog_turn(o, acts, nacts, macts, nm, now);
		if (o->autorun && ac->sig && !o->sig_sent && now - o->t0 >= (uint64_t)(ac->sig_at * 1e9)) {
			printf("[title] --auto-signal: %s to %d at %.1f s\n", strsignal(ac->sig), (int)o->r.pid, ac->sig_at);
			kill(o->r.pid, ac->sig);
			o->sig_sent = true;
		}
		/* --auto-home: a press in the menu's mode (the menu), held in the legacy mode (the close);
		 * --auto-home-open: a hold (to Home) */
		if (o->auto_press_at && now >= o->auto_press_at &&
		    (!o->r.menu || now - o->auto_press_at < AUTO_HOME_PRESS_NS))
			home = true;
		if (o->auto_hold_at && now >= o->auto_hold_at && now - o->auto_hold_at < AUTO_HOME_HOLD_NS)
			home = true;
		/* DESIGN.md "Text field": Home does nothing over the keyboard; over a message or a save data
		 * dialog it is Home as ever (DESIGN.md "Message dialog": the dialog waits under the menu or behind Home) */
		if (dlg_host_keyboard(&o->dlg) && o->menu.view == HM_CLOSED)
			home = false;
		if (g_stop && o->r.state == TITLE_RUNNING) {    /* the launcher itself is asked to stop */
			copy_stop_begin();      /* the copy's SIGTERM first: its budget runs while the title closes */
			title_close(&o->r, now);
			printf("[title] the launcher is stopping at %.2f s: SIGTERM to the group\n", (now - o->t0) / 1e9);
		}
		const enum title_event ev = title_poll(&o->r, now, home);
		if (ev == TITLE_EV_HOME_HOLD && o->r.state == TITLE_RUNNING && !hold_title_answers(&o->hold, g_hud.ring)) {
			/* a program with no runtime block never answers a hold (launcher/hold.h): closed, as before */
			if (o->menu.view != HM_CLOSED) {
				hm_set_view(&o->menu, HM_CLOSED, now, HM_EV_RESUME);
				hm_publish(&o->menu, g_hud.ring);
				hud_live_menu_set(&g_hud, &o->menu);
			}
			o->auto_hold_at = 0;
			if (title_close(&o->r, now) == TITLE_EV_ENDING)
				printf("[title] Home held at %.2f s: no runtime block (it cannot stay open behind Home): "
				       "closed, SIGTERM to the group\n", (now - o->t0) / 1e9);
		}
		if (ev == TITLE_EV_HOME_HOLD && g_hud.ring && o->r.state == TITLE_RUNNING) {
			/* the PS5's hold: Home with the title kept open (3A); the menu, if up, goes */
			if (o->menu.view != HM_CLOSED) {
				hm_set_view(&o->menu, HM_CLOSED, now, HM_EV_RESUME);
				hm_publish(&o->menu, g_hud.ring);
				hud_live_menu_set(&g_hud, &o->menu);
			}
			o->auto_hold_at = 0;
			printf("[title] Home held at %.2f s: to Home with the title kept open\n", (now - o->t0) / 1e9);
			return TL_HOME;
		}
		if (ev == TITLE_EV_HOME_PRESS) {
			/* the banner's Home cue (step 5): with the menu closed and a pop-up the HUD thread drew, Home opens it in
			 * the menu's bell panel; else Home as ever */
			const uint32_t up = g_notifs.cur && hud_live_nb_drawn(&g_hud) == g_notifs.cur ? g_notifs.cur : 0;
			enum hm_event e = up ? hm_home_notif(&o->menu, up, now) : HM_EV_NONE;
			if (e != HM_EV_NONE) {
				printf("[notify] Home on the banner over the title: notification %u opened in the menu's bell panel\n", up);
				notif_sync(NULL);
			} else
				e = hm_home(&o->menu, false, now);
			if (e != HM_EV_NONE)
				mev = e;
			if (e == HM_EV_OPEN && o->autorun && o->auto_press_at && !o->auto_open)
				o->auto_open = now;
		}
		if (mev == HM_EV_OPEN)  /* the frame-rate cap row: a status page and a title id; the stored value */
			hm_rate_cap_load(&o->menu, g_hud.ring, o->id, title_opts_rate_cap(&g_topts, o->id));
		if (o->menu.view != HM_CLOSED && hm_patches_load(&o->menu, &g_menu_pt, g_patch_src, o->id) && mev == HM_EV_NONE)
			mev = HM_EV_FOCUS;      /* its rows became known, or went, under the open menu */
		patches_log(&g_menu_pt);
		patches_save_turn(NULL, hm_patches_up(&o->menu));
		if (cap_ev || mev == HM_EV_RATE_CAP)
			menu_rate_cap(&o->menu, o, "over the title");
		if (mev == HM_EV_NOTIF) {       /* the list changed the store: the banner told (notif_title_turn hands it) */
			printf("[notify] the list over the title: %u kept, %u unseen, Do Not Disturb %s\n", o->menu.nlv.n,
			       o->menu.nlv.unseen, g_notifs.dnd ? "on" : "off");
			notif_sync(NULL);
		}
		if (o->menu.view != HM_CLOSED && mev == HM_EV_NONE && o->menu_nl_gen != g_nb_gen) {
			hm_list_refresh(&o->menu);      /* the store changed under the open menu (a post, a pop-up seen) */
			mev = HM_EV_FOCUS;
		}
		o->menu_nl_gen = g_nb_gen;
		if (mev != HM_EV_NONE) {
			static const char *const names[] = { "", "opened", "resumed", "focus", "HUD level", "asks", "Close title" };
			if (mev == HM_EV_OPEN || mev == HM_EV_RESUME || mev == HM_EV_ASK || mev == HM_EV_CLOSE_TITLE)
				printf("[menu] %s at %.2f s\n", names[mev], (now - o->t0) / 1e9);
			else if (mev == HM_EV_HUD)
				printf("[menu] HUD level %u (%s), opacity %u %%, size %u %%, corner %u at %.2f s\n", o->menu.hud,
				       hm_hud_names[o->menu.hud], hudo_use(o->menu.opacity), hudset_use(HUDSET_SIZE, o->menu.size),
				       hudset_use(HUDSET_POSITION, o->menu.corner), (now - o->t0) / 1e9);
			hm_publish(&o->menu, g_hud.ring);
			hud_live_menu_set(&g_hud, &o->menu);
			patches_handed(&g_menu_pt, hud_live_menu_handed(&g_hud));
			if (mev == HM_EV_CLOSE_TITLE && title_close(&o->r, now) == TITLE_EV_ENDING)
				printf("[title] Close title at %.2f s: the lease revoked, SIGTERM to the group\n",
				       (now - o->t0) / 1e9);
		}
		if (ev == TITLE_EV_ENDING)
			printf("[title] Home held %.1f s at %.2f s: SIGTERM to the group\n", o->r.hold_ns / 1e9,
			       (now - o->t0) / 1e9);
		else if (ev == TITLE_EV_KILLED)
			printf("[title] still alive %.1f s after SIGTERM: SIGKILL\n", o->r.kill_ns / 1e9);
		else if (ev == TITLE_EV_DONE)
			return TL_DONE;
		if (title_stuck(&o->r, now) && g_hud.ring && now >= o->stuck_at) {
			o->stuck_at = now + TITLE_STUCK_NS;     /* Home refused (title_go_home): asked again later */
			printf("[title] killed, but a drive does not let it go: to Home, it ends once the drive answers\n");
			return TL_HOME;
		}
		if (pr && o->r.state == TITLE_RUNNING)
			probe_step(ds, pr, now);
		reg_title_turn(now);
		notif_title_turn(o->t, now);    /* the pop-ups over the title, drawn by the HUD thread (step 4) */
		struct timespec ts = { 0, pr ? 1000000L : 10000000L };   /* the probe commits after each title flip */
		nanosleep(&ts, NULL);
	}
}

/* launcher/hold.h's take: the launcher's own picture on the screen (its owner's commit) */
static int hold_take_screen(void *arg)
{
	struct ariel_display *ds = arg;
	ariel_display_overlay_show(ds, false, 0, 0);    /* the HUD's plane off with the modeset */
	return ariel_display_modeset(ds, (unsigned)(ds->shown >= 0 ? ds->shown : 0));
}

/* The screen taken from the open title for Home (sdk/PROPOSAL-home-with-title-open.md 1A): the
 * HUD's thread stopped (the plane's writer), the title told it is overlaid, the hold asked and
 * answered, then the launcher's modeset. No answer in 100 ms: the lease revoked (the title can
 * then only be closed). 0: the launcher on the screen; -1: it could not take it (the title goes
 * on, the screen given back). */
static int title_go_home(struct ariel_display *ds)
{
	struct open_title *o = &g_open;
	struct ariel_frame_ring *ring = g_hud.ring;
	if (!ring)                              /* no status page: no hold to ask (title_loop never asks) */
		return -1;
	hud_live_stop(&g_hud);
	ariel_system_set(ring, ariel_system_flags(ring) | (uint32_t)ARIEL_SYS_UI_OVERLAID);
	const enum hold_res r = hold_take(&o->hold, ring, HOLD_BOUND_NS, hold_take_screen, ds);
	if (r == HOLD_TAKE_FAILED) {
		printf("[home] hold %u answered in %.1f ms, but the launcher's modeset was refused: back to the title\n",
		       o->hold.seq, o->hold.answer_ns / 1e6);
		hold_back(&o->hold, ring, NULL, NULL);
		hm_publish(&o->menu, ring);
		hud_overlay_on(ds);
		hud_attach(ds, ring, &o->menu);
		dialog_show(o);         /* the layer set up anew: the dialog, if up, drawn again */
		hud_live_start(&g_hud);
		return -1;
	}
	if (r == HOLD_NO_ANSWER) {
		printf("[home] hold %u: no answer from the title in %.0f ms: its lease revoked; it can only be closed now\n",
		       o->hold.seq, HOLD_BOUND_NS / 1e6);
		lease_revoke(o->arg);
		o->resumable = false;
		if (hold_take_screen(ds)) {
			fprintf(stderr, "[error] the launcher's modeset after the revoke\n");
			return -1;
		}
	} else {
		printf("[home] hold %u answered in %.1f ms; the launcher on the screen, %s kept open behind Home\n",
		       o->hold.seq, o->hold.answer_ns / 1e6, o->t->name);
	}
	ariel_display_check_scanout(ds, "Home with the title open");
	o->on_home = true;
	o->home_since = ariel_now_ns();         /* not foreground from here (appdb_ended) */
	hm_where_set(&o->menu, HM_OVER_HOME, ariel_now_ns());  /* Home's rules (3A); the title told overlaid */
	hm_publish(&o->menu, ring);
	g_home_layer_due = 0;
	if (o->autorun && o->resumable) {
		o->auto_resume_at = ariel_now_ns() + AUTO_ON_HOME_NS;
		o->auto_home_t0 = ariel_now_ns();
		o->auto_home_step = 0;
	}
	return 0;
}

/* launcher/hold.h's give back: the launcher's last flip landed and the HUD's plane on again,
 * transparent (its last commits, the bit still set) */
static int hold_give_screen(void *arg)
{
	struct ariel_display *ds = arg;
	while (ds->queued >= 0)
		if (ariel_display_dispatch(ds, FLIP_TIMEOUT_MS))
			return -1;
	return hud_overlay_on(ds);
}

/* The open title back on the screen from Home. 0, or -1 when it cannot be (it stays behind Home). */
static int title_resume(struct ariel_display *ds, const struct auto_cfg *ac)
{
	struct open_title *o = &g_open;
	if (!o->resumable) {
		printf("[home] %s cannot come back (its lease was revoked): it can only be closed\n", o->t->name);
		return -1;
	}
	struct ariel_frame_ring *ring = g_hud.ring;
	if (!ring)
		return -1;
	const uint64_t t0 = ariel_now_ns();
	hm_where_set(&o->menu, HM_OVER_TITLE, t0);      /* the menu over Home closed with the screen's hand-over */
	const int r = hold_back(&o->hold, ring, hold_give_screen, ds);
	hm_publish(&o->menu, ring);             /* the menu closed: not overlaid any more */
	if (r)
		printf("[home] the overlay could not be put back: the title without its HUD\n");
	else {
		hud_attach(ds, ring, &o->menu);
		dialog_show(o);         /* the layer set up anew: the dialog, if up, drawn again */
		hud_live_start(&g_hud);
	}
	o->on_home = false;
	o->home_ns += ariel_now_ns() - o->home_since;   /* foreground again (appdb_ended) */
	o->auto_resume_at = 0;
	o->auto_home_t0 = 0;
	if (o->autorun && ac->open_at >= 0)     /* --auto-home-open: then closed through the menu */
		o->auto_press_at = ariel_now_ns() + AUTO_ON_HOME_NS;
	printf("[home] %s resumed: the screen given back in %.1f ms (hold %u)\n", o->t->name, (ariel_now_ns() - t0) / 1e6,
	       o->hold.seq);
	return 0;
}

/* After the open title's end: the lease revoked if still there, the HUD ended, the result; then,
 * unless the launcher is already on the screen (the title ended behind Home), the launcher's
 * modeset and the scanout check. Returns 0, 5 (the modeset failed), or -1 (a button is still
 * held: the menu waits for its release). */
static int title_finish(struct ariel_display *ds, struct ariel_pad *pad, const struct auto_cfg *ac, char *result,
                        size_t rn, struct ariel_end *end, bool *scan_ok, double *back_ms)
{
	struct open_title *o = &g_open;
	const uint64_t t_done = ariel_now_ns();
	const bool on_home = o->on_home;
	lease_revoke(o->arg);
	dialog_end(o);
	if (o->pr)
		probe_close(ds, o->pr);
	if (o->hud)
		hud_end(ds);
	title_image_down(&g_image);             /* before a waiting copy or delete goes on (o->active) */
	if (o->r.menu) {
		if (o->menu.hud != g_hud_level)
			printf("[menu] the HUD level %u kept for the next titles\n", o->menu.hud);
		g_hud_level = o->menu.hud;      /* the user's choice, as the PS5 keeps its settings */
		if (hudo_use(o->menu.opacity) != g_hud_opacity)
			hud_opacity_keep(hudo_use(o->menu.opacity), "the Home menu");
		if (hudset_use(HUDSET_SIZE, o->menu.size) != g_hud_size)
			hud_place_keep(HUDSET_SIZE, o->menu.size, "the Home menu");
		if (hudset_use(HUDSET_POSITION, o->menu.corner) != g_hud_corner)
			hud_place_keep(HUDSET_POSITION, o->menu.corner, "the Home menu");
	}
	title_result(&o->r, result, rn);
	printf("[title] %s ended after %.2f s: %s%s%s\n", o->t->name, (t_done - o->t0) / 1e9, result,
	       o->r.by_home ? " (Home)" : "", on_home ? " (behind Home)" : "");
	if (title_end_of(&o->r, end))
		printf("[title] %s: AR-%03u %s (%s)\n", o->t->name, end->code, end->subject,
		       ariel_end_lookup(end->code) ? ariel_end_lookup(end->code)->summary : "a code not in the table");
	o->active = false;
	o->on_home = false;
	title_tune_ended(&g_tune);
	copy_pause_at(COPY_PEV_END, false, "the title ended");     /* every end of a title passes here */
	/* it ran and ended: its last play and its foreground seconds (launcher/appdb.h, A5); an end behind Home: that
	 * time left out too */
	appdb_ended(o->id, o->t->name, t_done - o->t0, o->home_ns + (on_home ? t_done - o->home_since : 0));

	/* back: the pad first (the title's presses must not move the menu), then the display */
	struct ariel_pad_data q[ARIEL_PAD_QUEUE_MAX], now_st;
	while (pad_ctl_read(pad, q, ARIEL_PAD_QUEUE_MAX) == (int)ARIEL_PAD_QUEUE_MAX)
		;
	pad_ctl_read_state(pad, &now_st);
	if (on_home) {                          /* the launcher has been on the screen since the hold */
		*scan_ok = true;
		*back_ms = 0;
		return 0;
	}
	const int buf = ds->shown >= 0 ? ds->shown : 0;
	if (ac->no_modeset)
		printf("[title] CONTROL: no modeset after the title\n");
	else if (ariel_display_modeset(ds, (unsigned)buf))
		return 5;
	fflush(stdout);                         /* the check may print to stderr: keep the order */
	*scan_ok = ariel_display_check_scanout(ds, "after the title");
	*back_ms = (ariel_now_ns() - t_done) / 1e6;
	printf("[title] the launcher back on the display %.1f ms after the title ended (scanout check %s)\n", *back_ms,
	       *scan_ok ? "ok" : "FAILED");
	return now_st.buttons ? -1 : 0;         /* -1: a button is still held, the menu waits for its release */
}

/* The open title closed as the launcher ends: Close title, then polled to its end (SIGKILL 2.0 s after SIGTERM). Its result
 * is printed, not judged. One that does not end (title_stuck) is not waited for. Nothing is drawn here: another title
 * chosen from Home closes the open one in the menu's loop (close_next). */
static void title_close_open(struct ariel_display *ds, struct ariel_pad *pad, const struct auto_cfg *ac)
{
	struct open_title *o = &g_open;
	printf("[home] %s closed: the launcher ends\n", o->t->name);
	title_close(&o->r, ariel_now_ns());
	while (title_poll(&o->r, ariel_now_ns(), false) != TITLE_EV_DONE) {
		if (title_stuck(&o->r, ariel_now_ns())) {
			printf("[title] %s was killed, but a drive does not let it go: not waited for\n", o->t->name);
			return;
		}
		struct timespec ts = { 0, 10000000L };
		nanosleep(&ts, NULL);
	}
	char result[32];
	struct ariel_end end;
	bool scan_ok;
	double back_ms;
	title_finish(ds, pad, ac, result, sizeof result, &end, &scan_ok, &back_ms);
}

/* Runs the open title on the screen (just started, or resumed from Home) until it ends or Home is
 * held. Returns 0 / 5 / -1 as title_finish when it ended, 2 when the launcher is on the screen with
 * the title kept open behind Home (result left empty). */
static int title_run_open(struct ariel_display *ds, struct ariel_pad *pad, const struct auto_cfg *ac, char *result,
                          size_t rn, struct ariel_end *end, bool *scan_ok, double *back_ms)
{
	for (;;) {
		notif_title_on();               /* the pop-ups over the title (step 4): its quiet types */
		const int tl = title_loop(ds, pad, ac);
		notif_title_off();
		if (tl == TL_DONE)
			return title_finish(ds, pad, ac, result, rn, end, scan_ok, back_ms);
		if (!title_go_home(ds)) {
			copy_pause_at(COPY_PEV_HOME, true, "Home with the title kept open");   /* 3A: stays stopped */
			return 2;
		}
	}
}

/* Runs one title to its end, or to Home with it kept open (2). Returns 0, or 5 when it could not
 * be launched. *result gets "exit N" / "signal N"; *end why it ended (its code 0 for a normal end
 * or Home; launcher/title.h title_end_of); *back_ms the time from its end to the launcher's
 * scanout check. */
static int run_title(struct ariel_display *ds, struct ariel_pad *pad, const struct title *t, unsigned idx,
                     const struct auto_cfg *ac, bool autorun, char *result, size_t rn, struct ariel_end *end,
                     bool *scan_ok, double *back_ms)
{
	char run[sizeof t->dir], why[256] = "";
	if (t->game && !title_image_up(&g_image, t->dir, t->id, run, sizeof run, why, sizeof why)) {
		/* nothing was started: the notice of a title that could not be loaded, the launcher still on the screen */
		printf("[title] %s: not started, its %s: %s\n", t->name, title_file_word(t->dir), why);
		g_open.own = *t;
		report_src_take(t);
		end->code = ARIEL_END_LOAD_REFUSED;
		const bool ps4 = !strcmp(why, TITLE_PS4_WHY);   /* its state in the library: lib_title.ps4 */
		snprintf(end->subject, sizeof end->subject, "%s", ps4 ? why : title_exe_name(t->dir));
		if (ps4)
			snprintf(end->detail, sizeof end->detail, "%s", why);
		else
			snprintf(end->detail, sizeof end->detail, "the %s could not be mounted: %s", title_file_word(t->dir), why);
		snprintf(result, rn, "not started");
		*scan_ok = true;
		*back_ms = 0;
		return 0;
	}
	/* its Patches: the choices now, and its files looked at again for the rows over it */
	if (title_tune_start(&g_tune, t->game ? t->id : "") < 0)
		printf("[options] %s: out of memory: started without its patches\n", t->id);
	for (unsigned i = 1; i < g_tune.run.nword; i += 2)
		printf("[options] %s: started with %s\n", t->id, g_tune.run.word[i]);
	if (t->game)
		title_tune_ask(&g_tune, t->id, t->dir);
	const int s = title_start(ds, t, idx, ac, autorun, t->game ? run : t->dir);
	if (s) {
		title_image_down(&g_image);
		title_tune_ended(&g_tune);
		return s;
	}
	return title_run_open(ds, pad, ac, result, rn, end, scan_ok, back_ms);
}

static bool dir_silent(const char *dir)
{
	return atomic_load(&g_io.set.silent) && slow_silent(&g_io, slow_key(&g_io.set, dir));
}

/* The room on the drives there at the start: asked and waited for before there is a picture (a storage that does not answer
 * costs the limit once: launcher/slow_io.h). */
static void space_first(void)
{
	space_turn(&g_space, &g_io, slow_now());
	while (g_space.task.j) {
		nanosleep(&(struct timespec){ 0, 200000 }, NULL);
		slow_turn(&g_io, slow_now());
		struct slow_job *j = g_space.task.j;
		if (!j || atomic_load(&j->state) == SLOW_DONE) {
			space_turn(&g_space, &g_io, slow_now());
			break;
		}
	}
}

/* Once a turn of the menu: the storages (launcher/slow_io.h), and what follows a change: said once in a pop-up when one
 * stops answering, the library's and the pictures' work there done once it answers, Storage's rows made again. */
static void drives_turn(struct state *st, uint64_t now, struct back_fade *fade)
{
	slow_turn(&g_io, now);
	pkg_wire_drives(&g_pkg, now, title_is_open() || st->launch_a);
	title_tune_turn(&g_tune, &g_tune_look, now);
	const unsigned news = slow_news(&g_io), tell = slow_tell(&g_io);
	look_news(&g_look, news, now);
	if (g_bw)
		backdrop_turn(g_bw, news);
	for (int k = 0; k < SLOW_N; k++)
		if (tell >> k & 1u) {           /* once an episode: a drive that comes and goes is told of once */
			char line[NOTIF_TEXT_MAX];
			space_silent_text(k, line, sizeof line);
			notif_show(st, NOTIF_T_STORAGE, NOTIF_ERROR, line);
		}
	const bool fresh = space_turn(&g_space, &g_io, now);
	if (news)
		back_fade_forget(fade);         /* the focused title may have a picture now, or none */
	if (news || fresh) {
		storage_refresh();
		settings_refresh(st);
	}
}

/* The library now has a title of this id, on any storage (a storage that does not answer keeps its titles: lib_look.h). */
static bool pkg_installed(const void *ctx, const char *id)
{
	(void)ctx;
	for (int i = 0; g_titles && g_nt && i < *g_nt; i++)
		if (g_titles[i].game && !strcmp(g_titles[i].id, id))
			return true;
	return false;
}

int main(int argc, char **argv)
{
	double seconds = 30;
	bool no_draw = false, bad = false, no_games = false;
	const char *titles_path = "shell/titles.conf", *dump = NULL, *games = NULL;
	unsigned dw = 2560, dh = 1080;          /* the picture: a dump's, or --size's; else the screen's (launcher/picture.h) */
	bool sized = false;                     /* --size given */
	struct auto_cfg ac = { .count = 1, .home_at = -1, .open_at = -1 };
	char sig_name[8];
	enum { AUDIO_ON, AUDIO_REQUIRED, AUDIO_MUTE, AUDIO_OFF } audio = AUDIO_ON;
	static const struct option lo[] = {
		{ "seconds", required_argument, 0, 's' }, { "titles", required_argument, 0, 't' },
		{ "control", required_argument, 0, 'c' }, { "dump", required_argument, 0, 'd' },
		{ "size", required_argument, 0, 'z' }, { "auto", required_argument, 0, 'a' },
		{ "auto-count", required_argument, 0, 'n' }, { "auto-signal", required_argument, 0, 'g' },
		{ "auto-home", required_argument, 0, 'h' }, { "auto-home-open", required_argument, 0, 'O' },
		{ "audio", required_argument, 0, 'u' },
		{ "games", required_argument, 0, 'G' }, { "no-games", no_argument, 0, 'X' },
		{ "dump-notice", required_argument, 0, 'N' }, { "probe", required_argument, 0, 'P' },
		{ "dump-sel", required_argument, 0, 'S' },
		{ "dump-tab", required_argument, 0, 'T' }, { "dump-zone", required_argument, 0, 'Z' },
		{ "dump-page", no_argument, 0, 'Y' }, { "hud", required_argument, 0, 'H' },
		{ "dump-info", required_argument, 0, 'I' }, { "dump-scat", required_argument, 0, 1001 },
		{ "dump-srow", required_argument, 0, 1002 }, { "dump-launch", required_argument, 0, 1003 },
		{ "dump-time", required_argument, 0, 1004 }, { "no-shafts", no_argument, 0, 1005 },
		{ "no-dust", no_argument, 0, 1006 }, { "dump-move", required_argument, 0, 1007 },
		{ "no-move", no_argument, 0, 1008 }, { "dump-view", required_argument, 0, 1009 },
		{ "no-boot", no_argument, 0, 1010 }, { "dump-boot", required_argument, 0, 1011 },
		{ "dump-opt", required_argument, 0, 1013 }, { "dump-asel", required_argument, 0, 1014 },
		{ "dump-slist", required_argument, 0, 1012 },
		{ "dump-power", required_argument, 0, 1015 }, { "dump-psel", required_argument, 0, 1016 },
		{ "dump-update", required_argument, 0, 1024 }, { "dump-pcan", required_argument, 0, 1017 }, { "dump-spw", required_argument, 0, 1018 },
		{ "dump-bar-tab", required_argument, 0, 1019 }, { "pad-control", no_argument, 0, 1020 },
		{ "dump-osel", required_argument, 0, 1021 }, { "dump-cap", required_argument, 0, 1022 },
		{ "dump-hz", required_argument, 0, 1023 }, { "dump-patches", required_argument, 0, 1025 },
		{ "dump-pkg", required_argument, 0, 1026 }, { "dump-note", required_argument, 0, 1027 },
		{ 0, 0, 0, 0 } };
	int dump_power = -1;            /* --dump-power focus | menu | restart | off | sent-restart | sent-off: the bar's
	                                 * power button focused (0), its menu (1), a question (2, 3), the signal sent (4, 5);
	                                 * drawn only: a dump takes no input and sends nothing */
	unsigned dump_psel = 0;         /* --dump-psel N: the menu's item or the question's row N focused */
	const char *dump_pkg = NULL;    /* --dump-pkg STATE: a sample of the Package Installer's pages (pkg_dump) */
	const char *dump_note = NULL;   /* --dump-note NAME: a sample notification popped up, or the bell's panel with them (note_dump) */
	const char *dump_update = NULL; /* --dump-update STATE[:ROW]: a sample of the system update (update_dump) */
	int dump_pcan = 1;              /* --dump-pcan 0: the menu as on a system that is not ArielOS (the items off) */
	int dump_bar_tab = -1;          /* --dump-bar-tab home|library|settings: with --dump-zone bar, the focused tab */
	int dump_spw = -1;              /* --dump-spw restart | off | sent-restart | sent-off: Settings > Power's question
	                                 * (2, 3; --dump-psel its focused row) or the signal sent (4, 5); the category
	                                 * is Power whatever --dump-scat says */
	unsigned dump_scat = 0;         /* --dump-scat N: Settings' category N (from 0) */
	int dump_srow = -1;             /* --dump-srow N: the focus on its row N (else on the rail) */
	int dump_slist = -1;            /* --dump-slist N: a storage's titles open on row --dump-srow, its Nth focused */
	unsigned dump_launch = 0;       /* --dump-launch K: the launch screen faded in K / 2048 */
	unsigned dump_boot = 0;         /* --dump-boot K: the boot's layer at K / 2048 over the screen (2048: alone) */
	bool no_boot = false;           /* --no-boot: Home from the first frame (launcher/boot.h) */
	double dump_time = 0;           /* --dump-time T: the shafts' breathing and the dust at T seconds */
	bool no_shafts = false;         /* --no-shafts: no light shafts (launcher/shafts.h) */
	bool no_dust = false;           /* --no-dust: no marine dust (launcher/dust.h) */
	int dump_from = -1;             /* --dump-move N:MS: the move from place N to --dump-sel, MS ms into it (Home's
	                                 * row, in its own order, or the Library's grid) */
	double dump_ms = 0;
	bool no_move = false;           /* --no-move: the focus jumps and the screens change at once (launcher/move.h) */
	double dump_view = -1;          /* --dump-view MS: the section shown MS ms into its fade (the page: and its rise) */
	unsigned dump_sel = 0;          /* --dump-sel N: the dump with the focus on place N (from 0) of the section's order */
	enum ui_sec dump_tab = SEC_HOME;        /* --dump-tab: the section the dump shows */
	enum ui_zone dump_zone = ZONE_CONTENT;  /* --dump-zone bar: the focus on the section's tab */
	bool dump_page = false;                 /* --dump-page: the focused title's page open */
	int dump_info = 0;                      /* --dump-info focus | open: Information focused, or its sheet open */
	int dump_opt = -1;                      /* --dump-opt: 0 Options' menu, else the question of that set_act */
	unsigned dump_asel = 0;                 /* --dump-asel N: the question's row N focused */
	int dump_osel = -1;                     /* --dump-osel N: Options' menu's item N focused */
	int dump_cap = -1;                      /* --dump-cap N: the focused title's frame-rate cap shown as N (not stored) */
	unsigned dump_pt = 0, dump_pt_at = 0, dump_pt_line = 0; /* --dump-patches N[:c|:r AT[:LINE]]: N made-up patches */
	char dump_pt_on = 0;
	double dump_hz = 0;                     /* --dump-hz HZ: the mode's refresh for the cap's labels (0: not known) */
	int dump_notice = -1;           /* --dump-notice close | save | details: the dump with a sample notice, that row
	                                 * focused (save: with the status line "Saving the report"); the Save's stand-in
	                                 * states, Save report focused: saving (as save), saved, failed, nodrive, busy */
	for (int c; (c = getopt_long(argc, argv, "", lo, NULL)) != -1;) {
		switch (c) {
		case 's': seconds = atof(optarg); break;
		case 't': titles_path = optarg; break;
		case 'c':
			if (!strcmp(optarg, "no-draw")) no_draw = true;
			else if (!strcmp(optarg, "no-modeset")) ac.no_modeset = true;
			else bad = true;
			break;
		case 'a': ac.name = optarg; break;
		case 'H': bad |= sscanf(optarg, "%u", &g_hud_level) != 1 || g_hud_level > HUD_GRAPH; break;
		case 'n': ac.count = (unsigned)atoi(optarg); bad |= ac.count < 1 || ac.count > 10; break;
		case 'g':
			if (sscanf(optarg, "%7[A-Z]@%lf", sig_name, &ac.sig_at) != 2 || ac.sig_at < 0)
				bad = true;
			else if (!strcmp(sig_name, "SEGV"))
				ac.sig = SIGSEGV;
			else if (!strcmp(sig_name, "STOP"))
				ac.sig = SIGSTOP;
			else
				bad = true;
			break;
		case 'h': ac.home_at = atof(optarg); bad |= ac.home_at < 0; break;
		case 'O': ac.open_at = atof(optarg); bad |= ac.open_at < 0; break;
		case 'P':
			g_probe.still = !strcmp(optarg, "overlay-still");
			g_probe.hud_on = !strcmp(optarg, "overlay-hud-on");
			g_probe.hud = g_probe.hud_on || !strcmp(optarg, "overlay-hud");
			g_probe.on = g_probe.still || g_probe.hud || !strcmp(optarg, "overlay");
			bad |= !g_probe.on;
			break;
		case 'u':
			if (!strcmp(optarg, "required")) audio = AUDIO_REQUIRED;
			else if (!strcmp(optarg, "mute")) audio = AUDIO_MUTE;
			else if (!strcmp(optarg, "off")) audio = AUDIO_OFF;
			else if (!strcmp(optarg, "on")) audio = AUDIO_ON;
			else bad = true;
			break;
		case 'd': dump = optarg; break;
		case 'G': games = optarg; break;
		case 'X': no_games = true; break;
		case 'N':
			if (!strcmp(optarg, "close")) dump_notice = 0;
			else if (!strcmp(optarg, "save")) dump_notice = 1;
			else if (!strcmp(optarg, "details")) dump_notice = 2;
			else if (!strcmp(optarg, "saving")) dump_notice = 3;
			else if (!strcmp(optarg, "saved")) dump_notice = 4;
			else if (!strcmp(optarg, "failed")) dump_notice = 5;
			else if (!strcmp(optarg, "nodrive")) dump_notice = 6;
			else if (!strcmp(optarg, "busy")) dump_notice = 7;
			else bad = true;
			break;
		case 'S': bad |= sscanf(optarg, "%u", &dump_sel) != 1; break;
		case 'T':
			if (!strcmp(optarg, "home")) dump_tab = SEC_HOME;
			else if (!strcmp(optarg, "library")) dump_tab = SEC_LIBRARY;
			else if (!strcmp(optarg, "settings")) dump_tab = SEC_SETTINGS;
			else bad = true;
			break;
		case 1020: pad_ctl_want(); break;      /* launcher/pad_ctl.h */
		case 1001: bad |= sscanf(optarg, "%u", &dump_scat) != 1 || dump_scat >= SET_CATS; break;
		case 1002: bad |= sscanf(optarg, "%d", &dump_srow) != 1 || dump_srow < 0 || dump_srow >= SET_ROWS_MAX; break;
		case 1012: bad |= sscanf(optarg, "%d", &dump_slist) != 1 || dump_slist < 0 || dump_slist >= SET_GAMES; break;
		case 1003: bad |= sscanf(optarg, "%u", &dump_launch) != 1 || !dump_launch || dump_launch > 2048; break;
		case 1004: bad |= sscanf(optarg, "%lf", &dump_time) != 1 || dump_time < 0; break;
		case 1007: bad |= sscanf(optarg, "%d:%lf", &dump_from, &dump_ms) != 2 || dump_from < 0 || dump_ms < 0; break;
		case 1008: no_move = true; break;
		case 1010: no_boot = true; break;
		case 1011: bad |= sscanf(optarg, "%u", &dump_boot) != 1 || !dump_boot || dump_boot > 2048; break;
		case 1013:
			dump_opt = !strcmp(optarg, "menu") ? 0 : !strcmp(optarg, "move") ? SET_ACT_MOVE
			         : !strcmp(optarg, "delete") ? SET_ACT_DELETE : !strcmp(optarg, "copy") ? SET_ACT_COPY : -1;
			bad |= dump_opt < 0;
			break;
		case 1014: bad |= sscanf(optarg, "%u", &dump_asel) != 1 || dump_asel >= SET_ASK_ROWS; break;
		case 1021: bad |= sscanf(optarg, "%d", &dump_osel) != 1 || dump_osel < 0 || dump_osel >= PAGE_OPTS; break;
		case 1022: bad |= sscanf(optarg, "%d", &dump_cap) != 1 || dump_cap < 0 || dump_cap >= (int)RCAP_N; break;
		case 1023: bad |= sscanf(optarg, "%lf", &dump_hz) != 1 || !(dump_hz > 0 && dump_hz < 1000); break;
		case 1025: bad |= sscanf(optarg, "%u:%c%u:%u", &dump_pt, &dump_pt_on, &dump_pt_at, &dump_pt_line) < 1 ||
			                  (dump_pt_on && dump_pt_on != 'c' && dump_pt_on != 'r'); break;
		case 1015:
			dump_power = !strcmp(optarg, "focus") ? 0 : !strcmp(optarg, "menu") ? 1 : !strcmp(optarg, "restart") ? 2
			             : !strcmp(optarg, "off") ? 3 : !strcmp(optarg, "sent-restart") ? 4
			             : !strcmp(optarg, "sent-off") ? 5 : -1;
			bad |= dump_power < 0;
			break;
		case 1016: bad |= sscanf(optarg, "%u", &dump_psel) != 1 || dump_psel >= POWER_ASK_ROWS; break;
		case 1024: dump_update = optarg; break;
		case 1026: dump_pkg = optarg; dump_tab = SEC_SETTINGS; break;
		case 1027: dump_note = optarg; break;
		case 1017: bad |= sscanf(optarg, "%d", &dump_pcan) != 1 || dump_pcan < 0 || dump_pcan > 1; break;
		case 1018:
			dump_spw = !strcmp(optarg, "restart") ? 2 : !strcmp(optarg, "off") ? 3 : !strcmp(optarg, "sent-restart") ? 4
			           : !strcmp(optarg, "sent-off") ? 5 : -1;
			bad |= dump_spw < 0;
			break;
		case 1019:
			dump_bar_tab = !strcmp(optarg, "home") ? SEC_HOME : !strcmp(optarg, "library") ? SEC_LIBRARY
			               : !strcmp(optarg, "settings") ? SEC_SETTINGS : -1;
			bad |= dump_bar_tab < 0;
			break;
		case 1009: bad |= sscanf(optarg, "%lf", &dump_view) != 1 || dump_view < 0; break;
		case 1005: no_shafts = true; break;
		case 1006: no_dust = true; break;
		case 'Y': dump_page = true; break;
		case 'I':
			dump_page = true;
			dump_info = !strcmp(optarg, "open") ? 2 : !strcmp(optarg, "focus") ? 1 : -1;
			bad |= dump_info < 0;
			break;
		case 'Z':
			if (!strcmp(optarg, "content")) dump_zone = ZONE_CONTENT;
			else if (!strcmp(optarg, "bar")) dump_zone = ZONE_BAR;
			else bad = true;
			break;
		case 'z': sized = true; bad |= sscanf(optarg, "%ux%u", &dw, &dh) != 2 || dw < 640 || dh < 360 || dw > 8192 || dh > 8192; break;
		default: bad = true;
		}
	}
	if (bad || !run_seconds_ok(seconds) || (games && no_games) || (g_probe.on && !ac.name) ||
	    (ac.home_at >= 0 && ac.open_at >= 0)) {
		fprintf(stderr, "usage: launcher [--games DIR | --no-games] [--seconds S] [--titles FILE] [--control no-draw]\n"
		        "                [--audio on|required|mute|off] [--hud 0|1|2|3] [--size WxH]\n"
		        "       launcher --auto NAME [--auto-count N] [--auto-signal SEGV@T|STOP@T] [--auto-home T | --auto-home-open T]\n"
		        "                [--control no-modeset] [--seconds S]\n"
		        "                [--probe overlay|overlay-still|overlay-hud|overlay-hud-on]\n"
		        "       launcher --dump FILE.ppm [--size WxH] [--games DIR | --no-games]\n"
		        "                [--dump-notice close|save|details|saving|saved|failed|nodrive|busy]\n"
		        "                [--dump-sel N] [--dump-tab home|library|settings]\n"
		        "                [--dump-zone content|bar] [--dump-bar-tab home|library|settings] [--dump-page] [--dump-info focus|open]\n"
		        "                [--dump-opt menu|move|delete|copy] [--dump-asel N] [--dump-osel N] [--dump-cap 0|1|2] [--dump-hz HZ]\n"
		        "                [--dump-power focus|menu|restart|off|sent-restart|sent-off] [--dump-psel N] [--dump-pcan 0|1]\n"
		        "                [--dump-update idle|checking|current|available|downloading|downloaded|ask|installing|installed|failed[:ROW]]\n"
		        "                [--dump-pkg STATE (launcher/pkg_sample.h: p01 .. p28, z1 .. z12)]\n"
		        "                [--dump-note p19|p19b|p19c|p19d|p19e|p20|p22b|p23|p23b|list (the same file: a notification up; the bell's panel)]\n"
		        "                [--dump-spw restart|off|sent-restart|sent-off]\n"
		        "                [--dump-scat N] [--dump-srow N] [--dump-slist N] [--dump-launch K] [--dump-time T] [--dump-move N:MS] [--no-move] [--no-shafts]\n"
		        "                [--no-dust] [--dump-view MS]\n"
		        "The games folder is <root>/user/app unless --games or --no-games says otherwise.\n");
		return 1;
	}
	/* the default library: the console's folder of installed titles, <root>/user/app */
	char games_default[PATH_MAX], games_root[PATH_MAX] = "";
	const bool by_default = !games && !no_games;
	uid_t own_uid = 0;
	gid_t own_gid = 0;
	bool sudo = false;
	struct back_disk back_disk = { .meta = "" };
	{       /* the saves' root (save_list.h): the runtime's rule from the same environment, the title's */
		uid_t su;
		gid_t sg;
		char r[PATH_MAX];
		ariel_root_rule(getenv("ARIEL_ROOT"), getenv("HOME"), getenv("SUDO_UID"), getenv("SUDO_GID"), geteuid(), r,
		                sizeof r, &su, &sg);
		size_t rl = strlen(r);
		while (rl && r[rl - 1] == '/')  /* "/" (the ArielOS image's ARIEL_ROOT=/) gives "", no "//" */
			r[--rl] = 0;
		snprintf(g_save_root, sizeof g_save_root, "%s", r);
	}
	gclk_init(&g_gclk, g_save_root, GCLK_RUN_DIR, GCLK_SETTER, "");  /* 1000 at the launcher's start (2A) */
	{       /* the HUD's opacity: the user's file beside the clock's (launcher/hud_opacity.h) */
		char why[PATH_MAX + 96];
		const int rc = hudo_load(g_gclk.data_dir, &g_hud_opacity, 0, why, sizeof why);
		printf("[hud] opacity %u %% (%s)\n", g_hud_opacity, rc > 0 ? "no file: the default" : why);
		const int rs = hudset_load(HUDSET_SIZE, g_gclk.data_dir, &g_hud_size, 0, why, sizeof why);
		printf("[hud] size %u %% (%s)\n", g_hud_size, rs > 0 ? "no file: the default" : why);
		const int rp = hudset_load(HUDSET_POSITION, g_gclk.data_dir, &g_hud_corner, 0, why, sizeof why);
		printf("[hud] corner %u (%s)\n", g_hud_corner, rp > 0 ? "no file: the default" : why);
	}
	nset_load_all(g_gclk.data_dir, g_nset, 0, "[notify]");     /* Settings > Notifications: the user's files */
	nset_apply(&g_notifs, g_nset);
	if (g_gclk.managed) {
		pthread_t th;
		if (pthread_create(&th, NULL, gclk_watcher, NULL)) {
			g_gclk.latched = true;  /* no guard, no clock above 1000 */
			g_gclk_no_watch = true;
			printf("[clock] no watcher thread (no 85 C latch): titles stay at 1000 MHz\n");
		} else
			pthread_detach(th);
	}
	copy_init(&g_copy);
	if (by_default) {
		char root[PATH_MAX];
		sudo = ariel_root_rule(getenv("ARIEL_ROOT"), getenv("HOME"), getenv("SUDO_UID"), getenv("SUDO_GID"),
		                       geteuid(), root, sizeof root, &own_uid, &own_gid);
		/* a root with a trailing '/' (the ArielOS image's ARIEL_ROOT=/) gives no "//" */
		size_t rl = strlen(root);
		while (rl > 1 && root[rl - 1] == '/')
			root[--rl] = 0;
		snprintf(games_root, sizeof games_root, "%s", rl == 1 && root[0] == '/' ? "/" : root);
		copy_root_of(games_root, true, g_copy_root, sizeof g_copy_root);  /* ariel_copy's --root: the library's root */
		snprintf(games_default, sizeof games_default, "%s/user/app", rl == 1 && root[0] == '/' ? "" : root);
		games = games_default;
		/* the backdrops' copies on disk, <root>/user/appmeta/<title id>/ (launcher/backdrop.h); a --games folder
		 * keeps none, so a test writes nothing outside its own folder */
		snprintf(back_disk.meta, sizeof back_disk.meta, "%s/user/appmeta", rl == 1 && root[0] == '/' ? "" : root);
		back_disk.sudo = sudo;
		back_disk.uid = own_uid;
		back_disk.gid = own_gid;
		/* the record of plays in the PS5's app.db and appinfo.db (launcher/appdb.h), <root>/system_data/priv/mms,
		 * opened here for the launcher's user (ARIEL_INITIAL_USER, the title's user: its tbl_iconinfo_<u>); the text
		 * record of before (launcher/played.h, ariel-played) imported once. None for a --games folder or --no-games
		 * (nothing written outside a test's folder), nor for a root that is not there (its folders are made only
		 * under a root that exists: a missing home root, <HOME>/ariel-lab/root, is not made by the launcher) */
		{
			const char *r0 = rl == 1 && root[0] == '/' ? "" : root;
			char note[PATH_MAX + 256], old[PATH_MAX];
			struct stat rs;
			g_appdb_lib = true;
			/* the per-title options beside app.db (launcher/title_options.h), read once here; none (memory only) for a
			 * root that is not there, as app.db */
			const bool root_ok = !stat(r0[0] ? r0 : "/", &rs) && S_ISDIR(rs.st_mode);
			const int tr = title_opts_load(&g_topts, root_ok ? r0 : NULL, sudo, own_uid, own_gid, note, sizeof note);
			printf("[options] %s%s\n", tr ? "not read: " : "", note);
			if (!root_ok) {
				printf("[appdb] %s: no such folder: app.db not opened; the Home row in the library's order, no play "
				       "recorded\n", r0[0] ? r0 : "/");
			} else if (appdb_open(&g_appdb, r0, ARIEL_INITIAL_USER, sudo, own_uid, own_gid, note, sizeof note)) {
				printf("[appdb] %s" APPDB_APP_FILE " not opened: %s; the Home row in the library's order, no play "
				       "recorded\n", r0, note);
			} else {
				atexit(appdb_at_exit);
				printf("[appdb] %s: %s\n", g_appdb.app_path, note);
				played_path(old, sizeof old, r0);
				struct appdb_import_info im;
				const int ir = appdb_import(&g_appdb, old, &im, note, sizeof note);
				printf("[appdb] the record of before: %s%s\n", ir ? "not imported: " : "", note);
			}
		}
	}

	static struct title titles[MAX_TITLES];
	/* the screen first: its mode gives the picture's size (launcher/picture.h), and everything below is made for the
	 * picture, the covers' geometry by its design grid (layout.h ui_grid_h). A dump has no screen. */
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	if (!dump) {
		if (ariel_device_open(&d, NULL, false))         /* primary node: KMS needs DRM master */
			return 1;
		ariel_device_print(&d);
		int r;
		if (ariel_display_open(&ds, &d)) {
			r = on_screen_no_monitor(d.fd) ? LAUNCHER_NO_MONITOR : 1;
		} else {
			if (!sized)
				picture_for(ds.mode.hdisplay, ds.mode.vdisplay, &dw, &dh);
			/* placed even at 1:1, so the overlay plane can be made (ariel_display_overlay needs a placed
			 * display): the HUD's (launcher/hud_live.h), the probes' */
			r = ariel_display_place(&ds, dw, dh) ? 1 : 0;
		}
		if (r) {
			if (ds.dev)
				ariel_display_close(&ds);
			ariel_device_close(&d);
			printf("[end] exit code %d\n", r);
			return r;
		}
		printf("[screen] the mode %ux%u kept; the picture %ux%u%s, %s\n", ds.mode.hdisplay, ds.mode.vdisplay, dw, dh,
		       sized ? " (--size)" : "", picture_scaled(&ds) ? "scaled by the plane" : "1:1");
	}
	struct lib_geom geom = lib_geom_for(ui_grid_h(dw, dh));
	struct lib_atlas atlas = { 0 };
	g_nconf = load_titles(titles_path, g_conf, MAX_TITLES - LIB_MAX_TITLES);
	/* the homebrew scan roots registered into the default library first (register.h; the role
	 * ShadowMountPlus plays, sdk/PROPOSAL-homebrew-install.md 2A); never for a --games folder */
	static struct reg_cfg reg;
	const bool reload = by_default && !ac.name && !dump;    /* the library followed (not under --auto: a plan's index
	                                                         * must not move) */
	slow_open(&g_io, by_default ? games_root : "/", games, NULL, 0);
	if (by_default) {
		static char prog[PATH_MAX];
		copy_prog(prog, sizeof prog);
		pkg_wire_open(&g_pkg, &(struct pkg_wire_cfg){ .io = &g_io, .run = &g_copy, .prog = prog, .root = g_copy_root, .dir = g_gclk.data_dir,
		                                              .installed = pkg_installed, .ssd = &g_ssd, .clear = ssd_clear_now }, 0);
	}
	g_facts.loc_row = g_pkg.on;     /* Storage's "Installation Location" (launcher/pkg_screen.h) */
	/* the device's texture is made once at its largest, so the library can be read again */
	const unsigned min_tiles = dump ? 0 : LIB_TILE_COVER + LIB_MAX_TITLES;
	g_look = (struct look){ .io = &g_io, .geom = geom, .min_tiles = min_tiles, .games = games ? games : "",
	                        .ssd = SET_SSD_MP, .list = g_game_cmd[0] != 0 };
	if (by_default) {
		reg_config(&reg, games_root, sudo, own_uid, own_gid);
		g_look.c = &reg;
		if (reload) {
			reg_live_open(&g_reg, &reg, ariel_now_ns(), 0);
			g_look.live = &g_reg;
			g_reg_on = true;
		}
		/* the USB state read before the start's scan, the scan told after it, the first Storage count (settings_refresh
		 * before the loop) after the library: a drive mounted before the launcher (ARIEL-GAMES) is DONE at the first
		 * turn, posting nothing (launcher/usb_reg.h) */
		usb_reg_open(&g_usbr, &reg, games_root, ariel_now_ns(), 0, 0);
		g_look.usb = &g_usbr;
	}
	/* the scan and the library, before there is a picture: waited for, a storage that does not answer left out */
	look_ask(&g_look, by_default, true);
	struct lib_look *first = look_wait(&g_look);
	if (!first || first->nomem || !first->read) {
		if (games || !first || first->nomem) {
			fprintf(stderr, "[error] the library: %s\n", first && !first->nomem ? "not read" : "out of memory");
			return 1;
		}
	}
	if (first->found && !g_game_cmd[0]) {
		if (!by_default) {
			fprintf(stderr, "[error] --games needs a \"game = <command>\" line in %s\n", titles_path);
			return 1;
		}
		printf("[library] %d titles in %s not listed: no \"game = <command>\" line in %s to run them\n", first->found,
		       games, titles_path);
	}
	const int ng = library_fill(first, titles, NULL, NULL);
	look_adopted(&g_look, first, true);
	atlas = first->atlas;
	first->atlas.rgba = NULL;
	lib_look_drop(&first->j);
	space_first();
	int nt = g_nconf < 0 ? -1 : ng + g_nconf;
	appdb_library(titles, nt);      /* the default library's titles into app.db (none open under --games) */
	title_tune_open(&g_tune, &g_topts, g_game_cmd);
	static struct patch_src tune_src;
	tune_src = patches_tune_src(&g_tune);
	g_patch_src = &tune_src;
	g_tune_look.io = &g_io;
	atexit(tunes_at_exit);
	tunes_ask(titles, nt);
	g_titles = titles;
	g_nt = &nt;
	g_games = games;
	struct ui_image uimg = { atlas.rgba, atlas.w, atlas.h };
	g_nb_art = &uimg;               /* library_adopt keeps it current; read by the banner over a title (its icon) */
	g_nb_geom = &geom;
	printf("[library] %d titles from %s, %d from %s; image atlas %ux%u (%u tiles of %u px)\n", ng,
	       games ? games : "(--no-games)", g_nconf, titles_path, atlas.w, atlas.h, atlas.tiles, geom.tile);
	size_t afn_len, raw_len;
	void *afn = read_all("shell/font/ui.afn", &afn_len), *raw = read_all("shell/font/ui.r8", &raw_len);
	struct ui_font font;
	char err[256] = "";
	if (nt <= 0 || !afn || !raw || ui_font_parse(&font, afn, afn_len, err, sizeof err) ||
	    ui_font_styles_ok(&font, err, sizeof err)) {
		fprintf(stderr, "[error] titles (%d) or the font: %s\n", nt, err);
		return 1;
	}
	if (raw_len != (size_t)font.h->atlas_w * font.h->atlas_h) {
		fprintf(stderr, "[error] shell/font/ui.r8 does not match the table\n");
		return 1;
	}
	font.atlas = raw;
	patches_font(&font, ui_grid_h(dw, dh)); /* the screen's grid has these lines too, or the launcher stops (below) */
	/* the performance HUD's own table (hud_draw.h hud_font_ok), CPU only */
	size_t hafn_len, hraw_len;
	void *hafn = read_all("shell/font/hud.afn", &hafn_len), *hraw = read_all("shell/font/hud.r8", &hraw_len);
	struct ui_font hud_font;
	if (!hafn || !hraw || ui_font_parse(&hud_font, hafn, hafn_len, err, sizeof err) ||
	    hud_font_ok(&hud_font, err, sizeof err)) {
		fprintf(stderr, "[error] the HUD's font (shell/font/hud.afn, hud.r8): %s\n", err);
		return 1;
	}
	if (hraw_len != (size_t)hud_font.h->atlas_w * hud_font.h->atlas_h) {
		fprintf(stderr, "[error] shell/font/hud.r8 does not match the table\n");
		return 1;
	}
	hud_font.atlas = hraw;
	g_probe.font = &hud_font;
	g_hud.cv.cv.font = &hud_font;
	int auto_idx = -1;
	if (ac.name) {
		/* a NAME with a '/' is a path: the --games title whose folder it resolves to (a plan names
		 * a link, ~/ariel-lab/private/gameX/title, never the title id the folder is named after) */
		char want[PATH_MAX];
		const bool by_path = strchr(ac.name, '/') && realpath(ac.name, want);
		for (int i = 0; i < nt; i++)
			if (by_path ? titles[i].game && !strcmp(titles[i].at.real, want)
			            : !strcmp(titles[i].name, ac.name) || (titles[i].game && strrchr(titles[i].dir, '/') &&
			                                                   !strcmp(strrchr(titles[i].dir, '/') + 1, ac.name)))
				auto_idx = i;
		if (auto_idx < 0) {
			fprintf(stderr, "[error] --auto %s: no such title in %s\n", ac.name, titles_path);
			return 1;
		}
	}
	if ((ac.sig || ac.home_at >= 0 || ac.open_at >= 0 || ac.no_modeset) && auto_idx < 0) {
		fprintf(stderr, "[error] --auto-signal, --auto-home(-open) and --control no-modeset need --auto\n");
		return 1;
	}
	/* the expected result of each auto run; NULL: printed, not judged */
	const char *auto_expect = NULL;
	if (!ac.sig && ac.home_at < 0 && ac.open_at < 0)
		auto_expect = "exit 0";
	else if (ac.sig == SIGSEGV && ac.home_at < 0 && ac.open_at < 0)
		auto_expect = "signal 11";
	else if (ac.sig == SIGSTOP && ac.home_at >= 0)
		auto_expect = "signal 9";
	const uint32_t cbw = straight_alpha_word();
	struct state st = { .sel = 0, .marked = -1, .open = -1, .move_e = 1.0f, .nstore = &g_notifs, .lib = titles };
	nb_show_cue = true;     /* the banner's Home cue: Home opens the notification (step 5, the list) */
	home_reorder(&st, titles, nt, -1);      /* the Home row by the last start (A4); its focus on the first */
	st.sel = 0;
	static float row_from[2 * (MAX_TITLES + 1)];    /* the Home row's move (state.row_from, home.h row_retarget) */
	static float lib_from[MAX_TITLES + 3];          /* the Library's (state.lib_from, home.h lib_retarget) */
	uint64_t move_t0 = 0;                           /* when it began */
	enum ui_sec view_sec = SEC_HOME;                /* the section the change of screens last saw (state.view_in) */
	bool nlp_was = false;                           /* the bell's panel as its opening last saw it (state.nlp_in) */
	uint64_t nlp_t0 = 0;
	bool view_page = false;                         /* and whether the title page was open */
	bool view_pt = false;                           /* a title's Patches shown (st.ptop) */
	uint64_t view_t0 = 0;                           /* when the section shown came (the page: when it opened) */

	{       /* Restart and Power off (launcher/power.h): may PID 1 be signalled? Read once for the menu's look; the action
		 * checks again when it sends */
		char why[300];
		st.pwr_can = g_pwr_guard = power_guard(&power_sys_real, why, sizeof why);
		g_facts.power_can = st.pwr_can;         /* Settings > Power's rows say the same */
		printf("[power] %s: %s\n", st.pwr_can ? "PID 1 is ArielOS's init, Restart and Power off signal it"
		       : "PID 1 is not ArielOS's init, Restart and Power off are off", why);
	}
	{       /* Settings > Advanced's WGP map: the files of the board (wgp_map.h's defaults), read once for the row */
		wgpm_cfg_default(&g_wgp.cfg);
		wgs_load(&g_wgp);
		g_facts.wgp = &g_wgp;
		st.wgp = &g_wgp;
		printf("[wgp] the map: %s, %s\n", wgpm_status_name(g_wgp.s.status),
		       g_wgp.s.totals_known ? "its totals known" : "the factory map not recorded yet");
	}
	about_data_read(&g_about);      /* Settings > System's About: the version, who made it, the open-source projects */
	g_facts.about = &g_about;
	gcr_facts_refresh(true);        /* Settings > Advanced's GPU clock and limit: the user's files and the clock's state */
	if (dump) {             /* no device: the first screen's reference, as a PPM */
		st.pad = true;          /* a pad, and the status pill as the prototype's sample: 21:40 (the same every run) */
		snprintf(st.clock, sizeof st.clock, "21:40");
		st.sec = dump_tab;
		st.zone = nt > 0 || dump_tab == SEC_SETTINGS ? dump_zone : ZONE_BAR;
		if (st.zone == ZONE_BAR && dump_bar_tab >= 0)
			st.bar_tab = (unsigned)dump_bar_tab + 1;
		/* Settings: the facts of the machine the dump runs on, no display, GPU or pad (the rows say so) */
		sys_facts_read_os(&g_facts, games);
		g_facts.beep = audio == AUDIO_ON || audio == AUDIO_REQUIRED;
		snprintf(g_facts.audio_dev, sizeof g_facts.audio_dev, "%s", g_audio_dev);
		/* a dump draws Restart and Power off as on ArielOS (the machine it runs on is not one), or off: --dump-pcan 0 */
		st.pwr_can = g_facts.power_can = dump_pcan != 0;
		settings_refresh(&st);
		st.scat = dump_spw >= 0 ? g_set.power_cat : dump_scat < g_set.ncat ? dump_scat : 0;
		st.srows = dump_srow >= 0 && (unsigned)dump_srow < g_set.cat[st.scat].n &&
		           (st.scat != g_set.power_cat || st.pwr_can);
		st.srow = st.srows ? (unsigned)dump_srow : 0;
		if (dump_update && !update_dump(&st, dump_update)) {
			fprintf(stderr, "[error] --dump-update %s: not a state\n", dump_update);
			return 1;
		}
		if (dump_pkg && !pkg_dump(&st, dump_pkg, &font, &geom, &atlas)) {
			fprintf(stderr, "[error] --dump-pkg %s: not a state\n", dump_pkg);
			return 1;
		}
		if (dump_spw >= 0 && st.pwr_can && dump_tab == SEC_SETTINGS && dump_zone == ZONE_CONTENT) {
			st.srows = true;                /* Settings > Power's question, or its line once sent */
			st.spw.act = dump_spw % 2 ? POWER_OFF : POWER_RESTART;
			st.srow = st.spw.act;
			st.spw.at = dump_spw >= 4 ? POWER_SENT : POWER_ASK;
			st.spw.sel = dump_spw >= 4 ? 1 : dump_psel;
		}
		if (st.scat == g_set.store_cat && !dump_pkg) {      /* Storage: every game's size counted here and now */
			for (int k = 0; k < nt; k++)
				if (titles[k].game) {
					unsigned long long files = 0;
					titles[k].size_state = dirsize_walk(titles[k].dir, &titles[k].size, &files, &titles[k].largest) ? SIZE_FAILED : SIZE_DONE;
				}
			storage_refresh();
			settings_refresh(&st);
			for (unsigned k = 0; k < SET_STORES; k++)
				if (g_facts.tsum[k].n)
					printf("[settings] storage %u: %u titles, %llu bytes\n", k, g_facts.tsum[k].n, g_facts.tsum[k].bytes);
			if (st.srows && dump_slist >= 0 && st.srow < SET_ROWS_MAX) {   /* the row's titles, the Nth focused */
				st.slist = true;
				const unsigned n = g_set.nord[st.srow];
				st.slgame = n ? g_set.ord[st.srow][(unsigned)dump_slist < n ? (unsigned)dump_slist : n - 1] : -1;
			}
		}
		st.page = dump_page && nt > 0 && dump_zone == ZONE_CONTENT && dump_tab == SEC_LIBRARY;
		/* the backdrop under the page (launcher/backdrop.h back_look_page): at rest, or --dump-view MS into its open */
		st.page_f = st.page_o = st.page ? 1.0f : 0.0f;
		if (st.page && dump_view >= 0) {
			struct back_sweep sw;
			back_sweep_go(&sw, true, 0, 0.0f, 0.0f, false);
			back_sweep_at(&sw, dump_view, &st.page_f, &st.page_o);
		}
		*(dump_tab == SEC_LIBRARY ? &st.lsel : &st.sel) = nt > 0 && dump_sel < (unsigned)nt ? dump_sel : 0;
		if (st.page && dump_info > 0) {        /* Information focused; open: its sheet, the size counted here and now */
			st.pact = PACT_INFO;
			st.info = dump_info == 2;
			struct title *ft = &titles[ui_focused(&st)];
			unsigned long long files = 0;
			if (ft->game && st.info) {
				ft->size_state = dirsize_walk(ft->dir, &ft->size, &files, &ft->largest) ? SIZE_FAILED : SIZE_DONE;
				printf("[info] %s: %llu bytes on disk in %llu files\n", ft->dir, ft->size, files);
			}
		}
		if (st.page && page_cannot(&st, (unsigned)nt)) {       /* the facts of one that cannot start: its size, counted now */
			struct title *ft = &titles[ui_focused(&st)];
			unsigned long long files = 0;
			ft->size_state = dirsize_walk(ft->dir, &ft->size, &files, &ft->largest) ? SIZE_FAILED : SIZE_DONE;
			storage_refresh();
			settings_refresh(&st);
		}
		if (st.page && dump_opt >= 0) {        /* Options: its menu, or an action's question; the size counted now */
			struct title *ft = &titles[ui_focused(&st)];
			unsigned long long files = 0;
			if (ft->game)
				ft->size_state = dirsize_walk(ft->dir, &ft->size, &files, &ft->largest) ? SIZE_FAILED : SIZE_DONE;
			storage_refresh();
			settings_refresh(&st);
			st.rate_hz = dump_hz;           /* the cap's labels: --dump-hz, else 60 Hz's (a dump has no display) */
			if (dump_cap >= 0 && ui_focused(&st) < st.rate_n && g_rcap[ui_focused(&st)] != PAGE_CAP_NONE) {
				g_rcap[ui_focused(&st)] = (unsigned char)dump_cap;
				st.rate_gen++;
			}
			static struct psm made;
			static struct patch_src made_src;
			if (dump_pt && psm_make(&made, dump_pt, false)) {
				made_src = psm_src(&made);
				patches_sync(&g_page_pt, &made_src, "sample");
				st.pt = &g_page_pt;
				st.pt_title = ui_focused(&st);
				if (dump_pt_on) {
					g_page_pt.line = dump_pt_line;
					patches_focus(&g_page_pt, dump_pt_on == 'c', dump_pt_at);
					st.ptop = true;
					st.page_f = st.page_o = 0.0f;
				}
			}
			struct set_opt o[PAGE_OPTS];
			const unsigned no = page_opts(&st, (unsigned)nt, o);
			st.pact = no ? PACT_OPT : PACT_PLAY;
			if (no && !dump_opt) {
				st.pmenu = true;
				if (dump_osel >= 0 && (unsigned)dump_osel < no && !o[dump_osel].off)
					st.pmsel = (unsigned)dump_osel;
				else
					while (st.pmsel + 1 < no && o[st.pmsel].off)
						st.pmsel++;
			} else if (no && dump_opt < SET_ACT_RATE_CAP) {
				st.pask = (unsigned)dump_opt;
				st.pasel = dump_asel;
			}
			printf("[options] %s: %u items, %llu bytes, largest file %llu\n", ft->name, no, ft->size, ft->largest);
		}
		if (dump_power >= 0 && !st.page) {     /* the bar's power button: focused, its menu, a question, sent */
			st.zone = ZONE_BAR;
			st.pwr_on = true;
			if (dump_power >= 1) {
				power_open(&st.pwr);
				st.pwr.sel = dump_psel;
			}
			if (dump_power >= 2) {
				st.pwr.at = dump_power >= 4 ? POWER_SENT : POWER_ASK;
				st.pwr.act = dump_power % 2 ? POWER_OFF : POWER_RESTART;
			}
		}
		if (dump_notice >= 0) { /* a sample: the end record of a missing import (docs/ERROR-CODES.md) */
			snprintf(g_note.title, sizeof g_note.title, "%s", nt ? titles[0].name : "A title");
			snprintf(g_note.code, sizeof g_note.code, "AR-201");
			snprintf(g_note.summary, sizeof g_note.summary, "%s", ariel_end_lookup(201)->summary);
			snprintf(g_note.subject, sizeof g_note.subject, "libSceNet sceNetSocket");
			snprintf(g_note.detail, sizeof g_note.detail, "[trap] the title called libSceNet:Q4qBuN-c0ZM "
			         "sceNetSocket from eboot.bin+0xcdf40; nothing provides it yet (title thread \"main\")");
			st.note = &g_note;
			st.note_focus = dump_notice > 2 ? 1 : dump_notice;
			st.note_details = dump_notice == 2;
			if (dump_notice == 1 || dump_notice >= 3) {
				/* the Save's stand-in states, made as a run would leave them (this notice gen 1; busy: an older
				 * notice's save, gen 0, going), the line and the phase from them (report_status_text, note_at_of);
				 * the saving dot at its brightest (2048, the pulse's start) */
				struct report_run r;
				report_init(&r);
				r.gen = 1;
				if (dump_notice == 1 || dump_notice == 3) {
					r.at = REPORT_RUNNING;
				} else if (dump_notice == 4) {
					r.at = REPORT_SAVED;
					r.tgt.games = true;
					snprintf(r.file, sizeof r.file, "AR-201_PPSA01234_20261219-101112.zip");
				} else if (dump_notice == 5) {
					r.at = REPORT_FAILED;
					snprintf(r.reason, sizeof r.reason, "the drive is full");
				} else if (dump_notice == 6) {
					r.at = REPORT_NO_DRIVE;
				} else {
					r.at = REPORT_RUNNING;
					r.gen = 0;
					r.busy_gen = 1;
				}
				if (report_status_text(&r, 1, g_note_status, sizeof g_note_status, 0))
					st.note_status = g_note_status;
				st.note_at = note_at_of(&r, 1, 0);
				st.note_dot_a = 2048;
			}
		}
		/* the focused title's backdrop, read here and now (the screen shows it once the worker has it) */
		/* the texture's layout (launcher/backdrop.h back_tex_w): slot 0, the frame and its blurred picture, made here by
		 * the CPU's reference of the GPU's passes (back_blur_ref) */
		struct ui_image bimg = { NULL, back_tex_w(dw), back_tex_h(dh) };
		const unsigned fi = ui_focused(&st);
		if (nt > 0 && titles[fi].game) {
			char note[300];
			uint8_t *fr = backdrop_load(titles[fi].dir, dw, dh, note, sizeof note), *tex = NULL;
			struct back_geom bg;
			struct back_look lk;
			back_look_page(&back_look_aurora, &back_page_aurora, st.page_f, st.page_o, &lk);
			if (fr && !back_geom_of(&bg, dw, dh, &lk) && (tex = calloc((size_t)bimg.w * bimg.h, 4))) {
				memcpy(tex, fr, back_frame_bytes(dw, dh));
				uint8_t *soft = malloc((size_t)dw * dh * 4);
				const double t0 = backdrop_ms();
				if (!soft || back_blur_ref(fr, &bg, &lk, soft)) {
					free(tex);
					tex = NULL;
				} else {
					for (unsigned y = 0; y < dh; y++)
						memcpy(tex + ((size_t)(back_soft_y(0, dh) + y) * bimg.w) * 4, soft + (size_t)y * dw * 4,
						       (size_t)dw * 4);
					size_t l = strlen(note);
					snprintf(note + l, sizeof note - l, "; the blur on the CPU (the GPU's reference) %.0f ms",
					         backdrop_ms() - t0);
				}
				free(soft);
			}
			free(fr);
			bimg.rgba = tex;
			st.back_n = bimg.rgba != NULL;  /* slot 0, opaque: the screen once the fade has ended */
			st.back_slot[0] = 0;
			st.back_a[0] = 2048;
			st.back_title[0] = (int)fi;
			printf("[backdrop] %s: %s\n", titles[fi].name, note);
		}
		if (dump_note && !note_dump(&st, dump_note, titles, nt, &font, dw, dh)) {
			fprintf(stderr, "[error] --dump-note %s: not a notification\n", dump_note);
			return 1;
		}
		if (dump_launch && nt > 0) {    /* the focused title starting */
			st.launch = fi;
			st.launch_a = dump_launch;
		}
		st.boot_a = dump_boot;          /* the boot's layer (launcher/boot.h) */
		st.shafts = !no_shafts;
		shafts_breath(dump_time, st.shaft_beam);
		st.dust = !no_dust;
		st.dust_t = dust_time(dump_time);
		if (dump_from >= 0 && dump_from < nt && st.sec == SEC_HOME && st.sel < (unsigned)nt &&
		    (unsigned)dump_from != st.sel) {
			row_retarget(&geom, dw, dh, (unsigned)nt, (unsigned)dump_from, false, 1.0f, row_from);
			st.row_from = row_from;
			st.move_e = move_factor(dump_ms);
			printf("[dump] the move from title %d, %.0f ms in: e = %.6f\n", dump_from, dump_ms, (double)st.move_e);
		}
		if (dump_from >= 0 && dump_from < nt && st.sec == SEC_LIBRARY && st.zone == ZONE_CONTENT && !st.page &&
		    st.lsel < (unsigned)nt && (unsigned)dump_from != st.lsel) {
			lib_retarget(&geom, dw, dh, (unsigned)nt, (unsigned)dump_from, st.lsel, false, 1.0f, lib_from);
			st.lib_from = lib_from;
			st.move_e = move_factor(dump_ms);
			printf("[dump] the Library's move from title %d, %.0f ms in: e = %.6f\n", dump_from, dump_ms,
			       (double)st.move_e);
		}
		if (dump_view >= 0) {   /* the section shown fading in (launcher/move.h view_factor); the page with its rise */
			st.view_in = true;
			st.view_v = view_factor(dump_view);
			st.rise_in = st.page;
			st.rise_e = st.page ? rise_factor(dump_view) : 1.0f;
			printf("[dump] the change of screens, %.0f ms in: v = %.6f, the page's rise e = %.6f, its backdrop f = %.6f, "
			       "o = %.6f\n", dump_view, (double)st.view_v, (double)st.rise_e, (double)st.page_f, (double)st.page_o);
		}
		if (dust_init(dw, dh))
			return 1;
		struct refimg r = { .px = malloc((size_t)dw * dh * 4), .exact = malloc((size_t)dw * dh),
		                    .loose = malloc((size_t)dw * dh), .skip = malloc((size_t)dw * dh) };
		const uint64_t t_ref = ariel_now_ns();
		if (!r.px || !r.exact || !r.loose || !r.skip || ref_build(&r, &font, &uimg, &bimg, &geom, cbw, dw, dh, titles, (unsigned)nt, &st, 1))
			return 1;
		printf("[ui] reference built in %.1f ms\n", (double)(ariel_now_ns() - t_ref) / 1e6);
		free((void *)bimg.rgba);
		FILE *f = fopen(dump, "wb");
		if (!f)
			return 1;
		fprintf(f, "P6\n%u %u\n255\n", dw, dh);
		for (size_t i = 0; i < (size_t)dw * dh; i++) {
			const uint8_t rgb[3] = { (uint8_t)(r.px[i] >> 16), (uint8_t)(r.px[i] >> 8), (uint8_t)r.px[i] };
			fwrite(rgb, 1, 3, f);
		}
		fclose(f);
		printf("[dump] %s: %ux%u, %d titles\n", dump, dw, dh, nt);
		return 0;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	amdgpu_bo_list_handle list = NULL;
	struct ariel_pad *pad = NULL;
	static struct sound snd;
	sound_init(&snd, audio == AUDIO_MUTE ? 0 : ARIEL_AUDIO_OUT_VOLUME_UNITY);
	uint32_t *img = NULL;
	struct refimg ref = { 0 };
	static struct backdrop_worker bw;       /* the pic0 of the focused title and its neighbours (launcher/backdrop.h) */
	struct ui_image bimg = { NULL, 0, 0 };  /* the backdrop texture's CPU copy (launcher/backdrop.h back_tex_w) */
	int blur_slot = -1;                     /* the slot whose blurred picture the next frame makes on the GPU */
	/* the title page's sweep (launcher/backdrop.h back_sweep): the factors each slot's blurred picture was made at on
	 * the GPU, and those of its copy in bimg (the judge's: read back only at rest); -1: none */
	struct back_sweep sweep;
	back_sweep_go(&sweep, false, 0, 0.0f, 0.0f, true);
	bool sweep_page = false;
	float made_f[2] = { -1, -1 }, made_o[2] = { -1, -1 }, judge_f[2] = { -1, -1 }, judge_o[2] = { -1, -1 };
	unsigned sweep_frames = 0, sweep_made = 0;      /* frames not judged (a picture in the sweep); pictures made */
	struct ui_gpu *ugpu = NULL;             /* set once the GPU's UI is made: the blur's scratch heap freed at the end */
	struct back_fade fade;                  /* the cross-fade between the two slots (launcher/backdrop.h) */
	back_fade_init(&fade);
	int back_focus = -2;                    /* the focus last seen, and when it got there (the wait printed with */
	uint64_t back_t0 = 0;                   /* [backdrop]: the move to the backdrop on screen) */
	void *vs_blob, *ps_blob, *ips_blob, *sps_blob, *dvs_blob, *dps_blob, *mvs_blob, *mps_blob, *mips_blob, *atx;
	size_t vs_len, ps_len, ips_len, sps_len, dvs_len, dps_len, mvs_len, mps_len, mips_len, atx_len;
	void *blur_blob[2];             /* the blur's passes (shell/ui_blur_*.comp; launcher/ui_gpu.h ui_gpu_init_blur) */
	size_t blur_len[2];
	if (!(vs_blob = read_all("shell/ui_vs.asb", &vs_len)) || !(ps_blob = read_all("shell/ui_fs.asb", &ps_len)) ||
	    !(ips_blob = read_all("shell/ui_img_fs.asb", &ips_len)) ||
	    !(sps_blob = read_all("shell/ui_shafts_fs.asb", &sps_len)) ||
	    !(dvs_blob = read_all("shell/ui_dust_vs.asb", &dvs_len)) || !(dps_blob = read_all("shell/ui_dust_fs.asb", &dps_len)) ||
	    !(mvs_blob = read_all("shell/ui_move_vs.asb", &mvs_len)) ||
	    !(mps_blob = read_all("shell/ui_move_fs.asb", &mps_len)) ||
	    !(mips_blob = read_all("shell/ui_move_img_fs.asb", &mips_len)) || !(atx = read_all("shell/font/ui.atx", &atx_len)) ||
	    !(blur_blob[0] = read_all("shell/ui_blur_across.asb", &blur_len[0])) ||
	    !(blur_blob[1] = read_all("shell/ui_blur_comp.asb", &blur_len[1])))
		return 1;
	/* universal planes for the title's lease (launcher/lease.h); ariel_display_place has set
	 * them already, with ATOMIC (the launcher's modesets and flips are atomic commits) */
	const int cap = lease_caps(d.fd);
	if (cap) {
		fprintf(stderr, "[error] DRM_CLIENT_CAP_UNIVERSAL_PLANES / ATOMIC refused: %s\n", strerror(-cap));
		goto out;
	}
	const unsigned w = ds.width, h = ds.height;             /* the picture's (dw x dh), not the mode's */
	const unsigned mode_w = ds.mode.hdisplay, mode_h = ds.mode.vdisplay;    /* the CRTC's: the overlay's */
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	/* the atlas and the backdrop's texture (two frames and two blurred pictures); the blur's scratch copy is in a heap
	 * of its own (launcher/ui_gpu.h ui_gpu_blur_scratch_on: released while a title runs) */
	const uint64_t img_bytes = ((uint64_t)atlas.w * 4 + 255) / 256 * 256 * atlas.h +
	                           ((uint64_t)back_tex_w(w) * 4 + 255) / 256 * 256 * back_tex_h(h);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, (8u << 20) + ((img_bytes + (1u << 20)) & ~0xfffffull),
	                      true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 * SLOT_BYTES, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 1u << 20, true))
		goto out;
	struct ui_gpu u;
	memset(&u, 0, sizeof u);
	ugpu = &u;
	if (ui_gpu_init(&u, &d, &vram, &tables, 1, vs_blob, vs_len, ps_blob, ps_len, atx, atx_len, err, sizeof err) ||
	    ui_gpu_init_img(&u, &d, &vram, &tables, ips_blob, ips_len, atlas.rgba, atlas.w, atlas.h, err, sizeof err) ||
	    ui_gpu_init_move(&u, &d, &vram, &tables, mvs_blob, mvs_len, mps_blob, mps_len, mips_blob, mips_len, err,
	                     sizeof err) ||
	    ui_gpu_init_back(&u, &vram, &tables, w, h, err, sizeof err) ||
	    ui_gpu_init_blur(&u, &d, &vram, &tables, (const void *const *)blur_blob, blur_len, w, h, &back_look_aurora, err,
	                     sizeof err) ||
	    ui_gpu_init_shafts(&u, &d, &vram, &tables, sps_blob, sps_len, err, sizeof err) ||
	    (dust_init(w, h) && snprintf(err, sizeof err, "dust: memory")) ||
	    ui_gpu_init_dust(&u, &d, &vram, &tables, dvs_blob, dvs_len, dps_blob, dps_len, dust_motes, dust_n, err,
	                     sizeof err)) {
		fprintf(stderr, "[error] ui: %s\n", err);
		goto out;
	}
	bimg = (struct ui_image){ calloc((size_t)back_tex_w(w) * back_tex_h(h), 4), back_tex_w(w), back_tex_h(h) };
	if (!bimg.rgba) {
		fprintf(stderr, "[error] out of memory (the backdrop's CPU copy)\n");
		goto out;
	}
	if (ariel_display_buffers(&ds, NBUF, NULL) || ariel_display_bo_list(&ds, NULL, 0, &list))
		goto out;
	g_probe_full = g_probe.hud;             /* overlay-hud: the plane at the mode's size */
	if (g_probe.on && ariel_display_overlay(&ds, g_probe.hud ? mode_w : PROBE_W, g_probe.hud ? mode_h : PROBE_H))
		goto out;
	if (!g_probe.on) {                      /* the HUD's plane: without it the titles run with no HUD */
		g_overlay = !ariel_display_overlay(&ds, mode_w, mode_h);
		if (!g_overlay)
			printf("[hud] no overlay plane at the mode's size: the titles run without the HUD\n");
		else if (!hud_box(g_hud_corner, mode_w, mode_h, &(unsigned){ 0 }, &(unsigned){ 0 })) {
			/* the HUD's rectangle at the user's corner (hud_draw.h hud_box: every size's plate fits in it) */
			printf("[hud] a %ux%u mode is smaller than the HUD's %ux%u rectangle %d px from the side and %d from the "
			       "top or bottom: no HUD\n", mode_w, mode_h, HUD_W, HUD_H, HUD_X, HUD_Y);
			g_overlay = false;
		}
		if (g_overlay && !(g_layer = malloc((size_t)mode_w * mode_h * 4u)))
			printf("[hud] no memory for the Home menu's layer: Home held closes the titles\n");
		g_hud.ui_font = &font;          /* the menu's text: the launcher's atlas */
		g_hud.theme = &ui_themes[UI_AURORA];
	}
	struct ariel_color_target rt[NBUF];
	for (unsigned b = 0; b < NBUF; b++) {
		struct ariel_color_target_desc rd = { .va = ds.fb[b].mem.va, .width = w, .height = h,
		                                      .format = ARIEL_COLOR_B8G8R8A8_UNORM };
		if (ariel_color_target_init(&rt[b], &rd, err, sizeof err) || rt[b].pitch_bytes != ds.fb[b].pitch ||
		    rt[b].size_bytes > ds.fb[b].mem.size) {
			fprintf(stderr, "[error] scanout buffer %u as a color target: %s\n", b, err[0] ? err : "pitch / size");
			goto out;
		}
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, list))
		goto out;
	img = malloc(rt[0].size_bytes);
	ref.px = malloc((size_t)w * h * 4);
	ref.exact = malloc((size_t)w * h);
	ref.loose = malloc((size_t)w * h);
	ref.skip = malloc((size_t)w * h);
	if (!img || !ref.px || !ref.exact || !ref.loose || !ref.skip)
		goto out;
	if (backdrop_start_on(&bw, w, h, &back_disk, &g_io)) {
		fprintf(stderr, "[error] the backdrop's worker thread\n");
		goto out;
	}
	g_bw = &bw;
	pad = ariel_pad_open(0);
	struct ariel_pad_data pd;
	pad_ctl_read_state(pad, &pd);
	if (g_audio_dev[0])                     /* the system names the device; the titles inherit it */
		setenv("ARIEL_AUDIO_DEVICE", g_audio_dev, 1);
	printf("[audio] device %s (%s), mode %s\n", getenv("ARIEL_AUDIO_DEVICE") ? getenv("ARIEL_AUDIO_DEVICE") : "default",
	       g_audio_dev[0] ? titles_path : "not in the titles file",
	       audio == AUDIO_OFF ? "off" : audio == AUDIO_MUTE ? "mute" : audio == AUDIO_REQUIRED ? "required" : "on");
	if (audio != AUDIO_OFF)
		sound_start(&snd);
	/* Settings' facts read once (launcher/settings.h): the connector as the kernel names it (libdrm
	 * drmModeGetConnectorTypeName and the type's index, "DP-1"), the mode driven, the GPU (libdrm's name table,
	 * the active CUs, AMDGPU_INFO_MEMORY's VRAM heap), the system and the titles' disk */
	{
		drmModeConnector *conn = drmModeGetConnector(d.fd, ds.conn_id);
		const char *tn = conn ? drmModeGetConnectorTypeName(conn->connector_type) : NULL;
		if (conn)
			snprintf(g_facts.conn, sizeof g_facts.conn, "%s-%u", tn ? tn : "Unknown", conn->connector_type_id);
		drmModeFreeConnector(conn);
		g_facts.mode_w = mode_w;
		g_facts.mode_h = mode_h;
		g_facts.mode_hz = ds.refresh_hz;
		st.rate_hz = ds.refresh_hz;             /* the frame-rate cap's labels (Options, the Home menu) */
		home_menu_draw_hz(ds.refresh_hz);
		const char *gn = amdgpu_get_marketing_name(d.dev);
		snprintf(g_facts.gpu, sizeof g_facts.gpu, "%s", gn ? gn : "AMD GPU");
		g_facts.cus = d.info.cu_active_number;
		struct drm_amdgpu_memory_info mi;
		memset(&mi, 0, sizeof mi);
		if (!amdgpu_query_info(d.dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi))
			g_facts.vram = mi.vram.total_heap_size;
		sys_facts_read_os(&g_facts, games);
		g_facts.beep = audio == AUDIO_ON || audio == AUDIO_REQUIRED;
		snprintf(g_facts.audio_dev, sizeof g_facts.audio_dev, "%s", g_audio_dev);
		settings_refresh(&st);
		printf("[settings] %s %ux%u; %s, %u CUs, VRAM %llu MiB; %s, %u threads, %llu MiB; %s, kernel %s; disk %llu of "
		       "%llu MiB free\n", g_facts.conn, mode_w, mode_h, g_facts.gpu, g_facts.cus, g_facts.vram >> 20, g_facts.cpu,
		       g_facts.threads, g_facts.ram >> 20, g_facts.os, g_facts.kernel, g_facts.disk_free >> 20,
		       g_facts.disk_total >> 20);
		for (unsigned k = 0; k < g_facts.ndrives; k++)
			printf("[settings] USB drive %u: /mnt/usb%u %s, %llu of %llu MiB free\n", g_facts.drive[k].slot + 1,
			       g_facts.drive[k].slot, g_facts.drive[k].fs, g_facts.drive[k].free >> 20, g_facts.drive[k].total >> 20);
	}
	printf("[cfg] %ux%u @ %.3f Hz, %u scanout buffers B8G8R8A8; %d titles from %s; pad %s; %.0f s%s%s\n", w, h,
	       ds.refresh_hz, NBUF, nt, titles_path, pd.connected ? "connected" : "NOT connected", seconds,
	       seconds == 0 ? " (no end: until SIGTERM)" : "", no_draw ? "  CONTROL: no draw" : "");

	static struct ui_quad quads[5][MAX_QUADS];
	static struct ui_vtx vtx[4][MAX_QUADS * 6];
	static struct ui_mvtx mvtx[4][MAX_QUADS * 6];   /* the four layers through ui_move_vs (launcher/ui.h): under, img,
	                                                 * over, top */
	const unsigned pitch_px = rt[0].pitch_bytes / 4;
	struct nav nav = { .right_y = ARIEL_PAD_STICK_REST };
	unsigned home_seen = 0;         /* nav.home at the last frame (Home pressed on Home) */
	unsigned frames = 0, bad_frames = 0, scan_fail = 0, last_b = 0, ref_builds = 0, moves = 0, marks = 0;
	double ref_ms_max = 0;          /* the slowest reference after frame 0's (the samples') */
	uint64_t full0_wrong = 0, full0_drawn = 0, samples = 0;
	bool stale = false;             /* this frame's backdrop is not the judge's copy (the page's sweep): not judged */
	uint64_t t_start = ariel_now_ns(), t_end = run_end_ns(t_start, seconds), next_check = t_start + 10000000000ull;
	uint64_t flips0 = ds.flips_completed;
	bool shown_said = false;        /* PID 1 told that a frame reached the screen (launcher/on_screen.h) */
	unsigned launches = 0, title_bad = 0, back_fail = 0, auto_done = 0;
	uint64_t title_ns = 0;          /* the titles' time, launch to the launcher's return: not the menu's */
	uint64_t next_auto = auto_idx >= 0 ? t_start + AUTO_WAIT_NS : 0;
	uint64_t launch_t0 = 0;         /* a title starting: when its launch screen began to fade in (0: none) */
	bool close_next = false;        /* the title open behind Home closes for that one (3A, no question, the PS5's model) */
	/* the boot screen (launcher/boot.h): on from the first frame unless --no-boot; boot_t0 its first frame's time,
	 * boot_end_ms when its fade began (by itself at BOOT_END_MS, or a press; -1: not yet), boot_prev the buttons seen */
	st.boot_a = no_boot ? 0 : 2048u;
	uint64_t boot_t0 = 0;
	double boot_end_ms = -1;
	uint32_t boot_prev = 0;
	if (st.boot_a)
		printf("[boot] the boot screen: the lockup on deep-trench, %u ms, then a %u ms fade to Home (any button "
		       "sooner)\n", BOOT_END_MS, BOOT_FADE_MS);
	bool launch_auto = false;       /* that title is --auto's */
	{
		const struct ui_tok fc = ui_themes[UI_AURORA].has_focus ? ui_themes[UI_AURORA].focus : ui_themes[UI_AURORA].ink;
		const uint32_t a = (fc.a100 * 255u + 50u) / 100u;
		g_launch_seg = a << 24;
		for (unsigned sh = 0; sh < 24; sh += 8)
			g_launch_seg |= (((fc.rgb >> sh & 0xffu) * a + 127u) / 255u) << sh;
	}
	double back_max = 0;
	if (auto_idx >= 0) {
		st.sel = played_pos(g_hord, (unsigned)nt, (unsigned)auto_idx);  /* its place in the Home row */
		t_end = UINT64_MAX;             /* ends 2 s after the last return */
	}
	if (reload) {
		printf("[register] the homebrew roots followed by their changes (%u watches), a folder registered after %u s "
		       "of quiet, a full resync every %u s outside a title\n", g_reg.w.n, reg.wait_s, reg.interval_s);
	} else {
		usb_reg_close(&g_usbr);         /* no scheduler (--auto, --games): no drive's scan to follow, no sign */
	}
	if (reload) {
		update_begin();
		update_page_turn(&st, ariel_now_ns());
	}
	bool accept_empty = false;      /* the copy that ended says that an empty library is right (its plan) */
	while (!g_stop && ariel_now_ns() < t_end) {
		/* input -> state */
		const uint64_t now = ariel_now_ns();
		st.pt_up = st.ptop;             /* closed by this turn's work (the library read again): its input does nothing */
		pad_ctl_turn(&(struct pad_ctl_view){ .st = &st, .titles = titles, .nt = (unsigned)nt,
		                                     .menu = g_open.active && g_open.on_home ? &g_open.menu : NULL,
		                                     .title_pid = g_open.active ? (int)g_open.r.pid : 0,
		                                     .title_name = g_open.active ? g_open.t->name : NULL,
		                                     .flips = ds.flips_completed }, now);      /* launcher/pad_ctl.h */
		drives_turn(&st, now, &fade);   /* the drives that do not answer, the room on the others (launcher/slow_io.h) */
		copy_turn(&st, titles, nt);     /* the title copy's lines, never waiting (launcher/copy_run.h) */
		pkg_turn(&st);                  /* the packages' queue, on the same run: before anything else can start one there */
		pkg_page_turn(&st, now);        /* its page, on what those two made */
		report_turn(&st);               /* the error report's helper, never waiting (launcher/report_run.h) */
		if (reload) {
			update_turn(&st, shown_said && !st.boot_a, now);        /* the system update (launcher/update_run.h) */
			update_page_turn(&st, now);
		}
		copy_wait_go(&st, titles, nt);  /* an answer kept while that saved, started once it ended (copy_wait.h) */
		toast_turn(&st, now);           /* the pop-up gone NOTIF_DISPLAY_MS after it popped up, the next one up */
		usb_turn(&st, now);             /* the USB sign and its results (launcher/usb_sign.h), before the scans */
		/* the start's sweep of an interrupted run's leftovers (a .copy-* staging folder a power loss or a SIGKILL
		 * left): once, before any copy can start (copy_refusal refuses an answer while it runs), never beside a
		 * report's save (copy_sweep_due); a Save pressed while it goes is told so (report_press_beside) */
		const bool sweep_due = !g_stop && copy_sweep_due(g_copy_sweep_done, g_copy_root, g_copy.at == COPY_RUNNING,
		                                                 g_report.at == REPORT_RUNNING, g_ask.on, 0);
		if (sweep_due && !g_ssd.sweep)
			g_ssd = (struct ssd_win){ .on = g_facts.ssd, .sweep = true };
		else if (!sweep_due && g_ssd.sweep)
			g_ssd.clearing = false;         /* a report's save came first: later */
		if (sweep_due && (!g_ssd.on || ssd_clear_now())) {
			g_copy_sweep_done = true;
			g_copy_writes = true;
			g_ssd.clearing = false;
			char prog[PATH_MAX], err[PATH_MAX + 64];
			copy_prog(prog, sizeof prog);
			if (copy_start(&g_copy, prog, g_copy_root, COPY_OP_SWEEP, NULL, NULL, 0, err, sizeof err)) {
				printf("[copy] the start's sweep not started: %s\n", err);
				copy_init(&g_copy);
			} else {
				snprintf(g_copy_name, sizeof g_copy_name, "(the start's sweep)");
				snprintf(g_copy_dir, sizeof g_copy_dir, "-");
				g_copy_t0 = ariel_now_ns();
				printf("[copy] start: sweep, root %s, %s, pid %d\n", g_copy_root, prog, (int)g_copy.pid);
				copy_pause_at(COPY_PEV_RUN_START, title_is_open(), "a title is open");   /* none yet: no stop */
			}
		}
		if (!ssd_busy_now())
			backdrop_hold(&bw, NULL);      /* the SSD's pictures read again */
		if (!ssd_busy_now())
			slow_shut(&g_io, SLOW_SSD, false);      /* and its folders by the jobs */
		const struct copy_end_plan cplan = g_copy_plan;        /* a copy's end: its plan, taken once */
		memset(&g_copy_plan, 0, sizeof g_copy_plan);
		if (reload || by_default) {
			/* the library's job (launcher/lib_look.h): the scheduler's scans (a title kept open behind Home suspends
			 * the full resync only; none under --auto), and after a copy's ok end (--auto too) the roots scanned now (a
			 * moved title's folder on its drive registered: not an "installed" event) and the library read again
			 * whatever the scan found (a copy in replaced a link by a folder), an empty one accepted as the plan says.
			 * Its result is not taken while a title's launch screen fades in: the titles' indices stay */
			if (cplan.reload) {
				look_ask(&g_look, true, true);
				g_reg_copied = true;
				accept_empty |= cplan.accept_empty;
			}
			struct lib_look *l = launch_t0 ? NULL : library_turn(now, copy_keeps_library());
			if (l && l->read && !copy_keeps_library()) {    /* else one that began before: read again at the end */
				const bool changed = library_adopt(l, accept_empty && g_look.g_full, titles, &nt, &atlas, &st, &u, &uimg);
				pkd_pics_drop(&g_pkg_pics);     /* a new atlas has none of the packages' pictures */
				accept_empty &= !g_look.g_full; /* only the read asked for after the copy's end */
				if (changed) {
					g_dmg_stale = true;
					/* the Storage model rebuilt now, before any input of this turn: its titles' indices are
					 * the old library's until then (Options' set_opts, Storage's list, copy_begin read it) */
					storage_refresh();
					settings_refresh(&st);
					ref.valid = false;
					st.slist = st.sdel_on = false;  /* the games' indices moved: Storage's list closes, and Options */
					st.pmenu = st.ptop = false;
					st.pask = SET_ACT_NONE;
					back_fade_forget(&fade);        /* the indices moved: the focused one fades in again (the
					                                 * cache's key is the folder, so it is there) */
					back_focus = -2;        /* the wait counted from the library read, not the old focus */
					st.row_from = NULL;     /* and the moves, at rest at once */
					st.lib_from = NULL;
					st.move_e = 1.0f;
				}
			}
			if (l)
				lib_look_drop(&l->j);
			if (!look_busy(&g_look) && usb_reg_awaits_count(&g_usbr) && !copy_keeps_library()) {
				/* a drive's scans all ended, the library read again above when they registered anything: its
				 * titles counted now (Storage's count), not at the once-a-second refresh */
				storage_refresh();
				settings_refresh(&st);
			}
			memcpy(st.installed, g_installed, sizeof st.installed);
			st.installed_ns = g_installed_ns;
		}
		struct move mv = frames ? nav_update(&nav, pad, now) : (struct move){ 0, 0, false };
		g_hold.over |= mv.dx || mv.dy || nav.shoulder || nav.cross_edge || nav.back_edge || nav.opt_edge || nav.sq_edge ||
		               nav.home != home_seen;
		/* the boot (launcher/boot.h): any button or Home ends it (its fade starts at the press); no press reaches the
		 * menus while it shows, and the pressed buttons do nothing until they are released */
		if (st.boot_a) {
			if (!boot_t0)
				boot_t0 = now;
			const double ms = (double)(now - boot_t0) / 1e6;
			bool press = nav.home != home_seen;
			for (int k = 0; k < nav.nseen; k++) {
				press |= (nav.seen[k] & ~boot_prev) != 0;
				boot_prev = nav.seen[k];
			}
			if (boot_end_ms < 0 && (press || ms >= BOOT_END_MS)) {
				boot_end_ms = press ? ms : BOOT_END_MS;
				printf("[boot] the fade to Home starts %.0f ms in (%s)\n", boot_end_ms, press ? "a press" : "by itself");
			}
			if (press) {
				nav.block = true;
				nav.held = 0;
			}
			mv = (struct move){ 0, 0, false };
			nav.cross_edge = nav.back_edge = nav.opt_edge = nav.sq_edge = false;
			nav.shoulder = 0;
			nav.nseen = 0;
			home_seen = nav.home;
			st.boot_a = boot_alpha(ms, boot_end_ms);
			if (!st.boot_a)
				printf("[boot] gone %.0f ms in: Home\n", ms);
		}
		{       /* the pad, and the status pill's local time (DESIGN.md "Navigation"); the reference follows */
			struct ariel_pad_data ps;
			const time_t wall = time(NULL);
			struct tm lt;
			st.pad = !pad_ctl_read_state(pad, &ps) && ps.connected;
			if (localtime_r(&wall, &lt))
				strftime(st.clock, sizeof st.clock, "%H:%M", &lt);
			/* pad 0's device (zeroed without a pad): its ids in the log when it changes, its name in Settings */
			static uint16_t vendor, product;
			struct ariel_pad_device dev = { 0 };
			ariel_pad_get_device(pad, &dev);
			if (dev.vendor != vendor || dev.product != product || !frames)
				printf("[pad] device %04x:%04x %s\n", dev.vendor, dev.product, dev.driver[0] ? dev.driver : "-");
			vendor = dev.vendor;
			product = dev.product;
			/* Settings' pad row, and the HUD's level (the Home menu may have changed it) */
			snprintf(g_facts.pad, sizeof g_facts.pad, "%s", st.pad && dev.name[0] ? dev.name : "");
			settings_refresh(&st);
		}
		/* Home with the title kept open (sdk/PROPOSAL-home-with-title-open.md 3A, step 2b): Home pressed
		 * opens the Home menu over Home, Options on the open title asks Close title; both hold the pad
		 * while up (launcher/home_menu.h's rules, on every state read), drawn on the overlay */
		const bool home_edge = nav.home != home_seen;
		home_seen = nav.home;
		/* the banner's Home cue (step 5): Home while it is drawn (st.nb_cue, home_open.h ho_cue: not while a title
		 * launches nor while the notice is up), no title open, opens it in the bell's panel (with a title open behind
		 * Home, ho_step below opens the Home menu on its bell's panel with it opened, in.notif) */
		if (home_edge && st.nb_cue && !g_open.active) {    /* the cue drawn last frame (ho_cue, set before drawing) */
			const uint32_t id = st.nb_cue;
			if (ui_open_notif(&st, id)) {
				sound_beep(&snd);
				notif_sync(&st);
				printf("[notify] Home on the banner: notification %u opened in the bell's panel\n", id);
			}
		}
		const struct ho_title hot = { g_open.active, g_open.on_home, g_open.resumable, g_open.r.state == TITLE_RUNNING,
		                              g_open.idx };
		bool menu_busy = false, menu_resume = false;
		if (hot.active && hot.on_home) {      /* launcher/home_open.h: one frame of Home with the title open */
			struct open_title *o = &g_open;
			struct home_menu *m = &o->menu;
			patches_turn(&g_menu_pt);
			struct ho_in in = { nav.seen, nav.nseen, home_edge, nav.opt_edge,
			                    st.zone == ZONE_CONTENT && nt && ui_focused(&st) == o->idx, st.note != NULL, 0, 0,
			                    st.nb_cue };
			if (o->auto_home_t0 && o->auto_home_step < sizeof auto_on_home / sizeof auto_on_home[0] &&
			    now - o->auto_home_t0 >= (uint64_t)(auto_on_home[o->auto_home_step].at * 1e9)) {
				const int k = auto_on_home[o->auto_home_step].kind;
				if (k == AUTO_HOME_HOME)
					in.home = true;
				else if (k == AUTO_HOME_OPTIONS)
					in.options = in.focus_on_open = true;  /* --auto runs the open title: the focus is on it */
				else
					in.script = auto_on_home[o->auto_home_step].b;
				o->auto_home_step++;
			}
			const struct ho_out ho = ho_step(m, &hot, &in, now);
			if (ho.cue) {
				printf("[notify] Home on the banner over Home: notification %u opened in the menu's bell panel\n",
				       in.notif);
				notif_sync(&st);
			}
			if (ho.ev == HM_EV_OPEN)        /* the frame-rate cap row, as over the title */
				hm_rate_cap_load(m, g_hud.ring, o->id, title_opts_rate_cap(&g_topts, o->id));
			if (ho.rate_cap) {
				menu_rate_cap(m, o, "over Home");
				rate_caps_fill(&st, titles, nt);        /* the title page's Options shows the new value */
			}
			bool pt_new = m->view != HM_CLOSED && hm_patches_load(m, &g_menu_pt, g_patch_src, o->id);
			pt_new |= hm_stick(m, nav.right_y, nav.dead, now);
			patches_log(&g_menu_pt);
			menu_busy = ho.busy;
			menu_resume = ho.act == HO_RESUME;
			if (ho.ev != HM_EV_NONE) {
				static const char *const names[] = { "", "opened over Home", "resume", "focus", "HUD level",
				                                     "asks Close title", "Close title", "dismissed" };
				if (ho.ev == HM_EV_HUD)
					printf("[menu] HUD level %u (%s), opacity %u %%, size %u %%, corner %u, for the title when it "
					       "comes back\n", m->hud, hm_hud_names[m->hud], hudo_use(m->opacity),
					       hudset_use(HUDSET_SIZE, m->size), hudset_use(HUDSET_POSITION, m->corner));
				else if (ho.ev == HM_EV_NOTIF)  /* the list changed the store: the banner told */
					notif_sync(&st);
				else if (ho.ev != HM_EV_FOCUS && ho.ev != HM_EV_RATE_CAP)
					printf("[menu] %s%s at %.2f s on Home\n", names[ho.ev],
					       ho.ev == HM_EV_ASK && m->direct ? " (Options on the open title)" : "",
					       (now - o->t0) / 1e9);
				hm_publish(m, g_hud.ring);
				home_layer_show(&ds, m, now);
				if (ho.act == HO_CLOSE && title_close(&o->r, now) == TITLE_EV_ENDING) {
					o->resumable = false;   /* closing: its end is polled below, Home stays */
					printf("[title] Close title on Home at %.2f s: the lease revoked, SIGTERM to the group\n",
					       (now - o->t0) / 1e9);
				}
			} else if (pt_new) {
				home_layer_show(&ds, m, now);
			} else if (m->view != HM_CLOSED && o->menu_nl_gen != g_nb_gen) {
				hm_list_refresh(m);             /* the store changed under the open menu (step 5's list, its count) */
				home_layer_show(&ds, m, now);
			} else if (g_home_layer_due && now >= g_home_layer_due) {
				home_layer_show(&ds, m, now);   /* a running transition of the drawing */
			}
			o->menu_nl_gen = g_nb_gen;
		}
		ho_mark(&hot, &st.open, &st.open_resumable);
		patches_page_turn(&st, titles, nt);
		if (st.ptop && !menu_busy && !st.note && !st.nlp && st.pwr.at == POWER_CLOSED &&
		    patches_stick(&g_page_pt, nav.right_y, nav.dead, now))
			st.pt_gen = g_page_pt.gen;      /* drawn again */
		patches_updated_turn(&st, titles, nt);
		patches_save_turn(&st, st.ptop || (g_open.active && g_open.on_home && hm_patches_up(&g_open.menu)));
		bool play = false;
		if (menu_busy) {
			/* the menu or the question over Home holds the pad */
		} else if (launch_t0) {
			/* a title starting: the launch screen fading in holds the pad */
		} else if (st.note) {                  /* the notice holds the pad: up / down between its three rows */
			const int f0 = st.note_focus, f = mv.dy < 0 ? (f0 > 0 ? f0 - 1 : 0)
			                                            : mv.dy > 0 ? (f0 < NOTE_ROWS - 1 ? f0 + 1 : NOTE_ROWS - 1) : f0;
			if (f != st.note_focus) {
				st.note_focus = f;
				sound_beep(&snd);
				printf("[notice] focus %s\n", f == 2 ? NOTE_DETAILS : f == 1 ? NOTE_SAVE : NOTE_CLOSE);
			}
		} else if (frames && (mv.dx || mv.dy || nav.shoulder || nav.back_edge || nav.cross_edge ||
		                      (st.nlp && (nav.sq_edge || nav.opt_edge)) || (pkg_on(&st) && nav.opt_edge))) {
			/* Square and Options reach the bell's panel only (home.h nav_panel; st.nl_keys is input) */
			st.nl_keys = st.nlp && !mv.dx && !mv.dy && !nav.shoulder && !nav.back_edge && !nav.cross_edge
			             ? (nav.sq_edge ? NL_KEY_SQUARE : 0u) | (nav.opt_edge ? NL_KEY_OPTIONS : 0u) : 0u;
			/* one input a frame, in ui_nav's order */
			const unsigned sel0 = st.sel, lsel0 = st.lsel;
			const bool row0 = st.sec == SEC_HOME && st.zone == ZONE_CONTENT && !st.page;
			const bool grid0 = st.sec == SEC_LIBRARY && st.zone == ZONE_CONTENT && !st.page;
			st.pkg_opt = nav.opt_edge && !mv.dx && !mv.dy && !nav.shoulder && !nav.back_edge && !nav.cross_edge;    /* the packages' alone */
			st.nav_repeat = mv.repeat;
			const enum ui_nav_res r = ui_nav(&st, (unsigned)nt, nav.shoulder ? 0 : mv.dx, nav.shoulder ? 0 : mv.dy,
			                                 nav.shoulder, !nav.shoulder && nav.back_edge,
			                                 !nav.shoulder && !nav.back_edge && !mv.dx && !mv.dy && nav.cross_edge);
			st.nl_keys = 0;
			st.pkg_opt = false;
			play = r == NAV_PLAY && nt > 0;       /* an empty library (the last title deleted) plays nothing */
			if (r == NAV_NOTIF_LIST) {            /* the bell's panel changed the store */
				sound_beep(&snd);
				notif_sync(&st);
				printf("[notify] the list: %u kept, %u unseen, Do Not Disturb %s\n", notif_count(&g_notifs),
				       notif_unseen(&g_notifs), g_notifs.dnd ? "on" : "off");
			}
			if (g_wgp.log[0]) {                   /* Settings > Advanced's WGP map: an action's line */
				printf("%s\n", g_wgp.log);
				g_wgp.log[0] = 0;
			}
			if (g_wgp.toast[0]) {                 /* its toast (an action's, or a refused switch) */
				notif_show(&st, NOTIF_T_SETTINGS, NOTIF_INFO, g_wgp.toast);
				g_wgp.toast[0] = 0;
			}
			if (r == NAV_GCLK) {                  /* Settings > Advanced: a GPU clock or limit picked */
				sound_beep(&snd);
				gcr_save(&st);
			}
			if (r == NAV_HUD_OPACITY) {           /* Settings > Performance: the HUD's opacity picked */
				sound_beep(&snd);
				st.hudo.save = false;
				if (!hud_opacity_keep(st.hudo.val, "Settings"))
					notif_show(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, "The HUD opacity was not saved");
				if (g_open.active) {          /* a title open behind Home: its menu and its HUD take it at once */
					g_open.menu.opacity = g_hud_opacity;
					hm_publish(&g_open.menu, g_hud.ring);
				}
				settings_refresh(&st);
			}
			if (r == NAV_HUD_SIZE || r == NAV_HUD_POSITION) {       /* Settings > Performance: its size or corner */
				const unsigned kind = r == NAV_HUD_SIZE ? HUDSET_SIZE : HUDSET_POSITION;
				sound_beep(&snd);
				st.hudo.save = false;
				if (!hud_place_keep(kind, st.hudo.val, "Settings"))
					notif_show(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, kind == HUDSET_SIZE ? "The HUD size was not saved"
					                                                                   : "The HUD position was not saved");
				if (g_open.active) {          /* a title open behind Home: its menu and its HUD take it at once */
					g_open.menu.size = g_hud_size;
					g_open.menu.corner = g_hud_corner;
					hm_publish(&g_open.menu, g_hud.ring);
				}
				settings_refresh(&st);
			}
			if (r == NAV_NOTIF_SET) {             /* Settings > Notifications: a row's value picked */
				char why[PATH_MAX + 96], text[24];
				const unsigned k = st.nset.kind < NSET_N ? st.nset.kind : 0;
				sound_beep(&snd);
				st.nset.save = false;
				g_nset[k] = uset_use(&nset_defs[k], st.nset.val);
				const int rc = uset_save(&nset_defs[k], g_gclk.data_dir, g_nset[k], why, sizeof why);
				uset_text(&nset_defs[k], g_nset[k], text, sizeof text);
				printf("[notify] %s %s from Settings, %s%s%s\n", nset_defs[k].word, text, rc ? "NOT saved" : "saved",
				       rc ? ": " : "", rc ? why : "");
				fflush(stdout);
				nset_apply(&g_notifs, g_nset);  /* held now (the store's next pop-up, the banner's preview) */
				notif_sync(&st);
				if (rc)
					notif_show_answer(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, "The notification setting was not saved");
				settings_refresh(&st);
			}
			if (r == NAV_PKG) {                   /* the Package Installer, or the Installation Location (launcher/pkg_screen.h) */
				sound_beep(&snd);
				pkg_page_act(&st);
			}
			if (r == NAV_UPDATE) {                /* Settings > System > System Software (launcher/update_screen.h) */
				sound_beep(&snd);
				update_act(&st);
				update_page_turn(&st, now);
				fflush(stdout);
			}
			if (r == NAV_RATE_CAP && nt > 0 && ui_focused(&st) < (unsigned)nt) {  /* Options: the frame-rate cap stepped */
				const struct title *ft = &titles[ui_focused(&st)];
				char note[PATH_MAX + 128];
				sound_beep(&snd);
				/* stored only: a title open now takes it at its next start (the Home menu over it publishes) */
				const int rc = title_opts_set_rate_cap(&g_topts, ft->id, st.rate_pick, note, sizeof note);
				printf("[options] %s: frame-rate cap %u, %s%s\n", ft->id, st.rate_pick,
				       rc ? "NOT saved (held for this run): " : "", note);
				rate_caps_fill(&st, titles, nt);        /* the value in place, the menu open */
				if (rc && g_topts.path[0])      /* --games / --no-games keep it in memory on purpose: no toast */
					notif_show(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, "The frame rate cap was not saved");
			}
			if (r == NAV_COPY || r == NAV_COPY_CANCEL) {   /* an Options answer, or Cancel copy (launcher/copy_run.h) */
				sound_beep(&snd);
				if (r == NAV_COPY)
					copy_begin(&st, titles, nt);
				else if (!copy_wait_cancel(&st, titles, nt) && !pkg_wire_run(&g_copy) && !copy_user_cancel(&g_copy, 0))
					printf("[copy] cancel: SIGTERM sent to %d\n", (int)g_copy.pid);
				fflush(stdout);
			}
			if (r == NAV_POWER) {
				/* the question's action row: the signal to ArielOS's PID 1 (launcher/power.h power_do checks what
				 * PID 1 is again, now); it stops this launcher first, which ends its title (os/init/init.c) */
				/* asked from the bar's menu, or from Settings > Power's rows: the one whose answer was just given */
				struct power *pw = st.spw.at == POWER_SENT ? &st.spw : &st.pwr;
				const int pr = upd_holds(&g_upd) ? POWER_DO_HELD : power_do(&power_sys_real, pw->act);     /* never under an install */
				const int pe = errno;           /* of a signal that failed, before the calls below */
				sound_beep(&snd);
				printf("[power] %s: %s\n", power_label[pw->act < POWER_NACTS ? pw->act : 0],
				       !pr ? (pw->act == POWER_OFF ? "SIGUSR2 sent to PID 1" : "SIGTERM sent to PID 1")
				       : pr == POWER_DO_HELD ? "refused, the system is being installed" : pr == -1 ? "refused, PID 1 is not ArielOS's init: nothing sent" : "the signal failed");
				if (pr) {
					fprintf(stderr, "[error] power: %s\n", pr == POWER_DO_HELD ? "an install goes" : pr == -1 ? "refused by the guard" : strerror(pe));
					pw->at = POWER_CLOSED;
				}
				fflush(stdout);
			}
			if (r == NAV_MOVED && row0 && st.sec == SEC_HOME && st.zone == ZONE_CONTENT && st.sel != sel0 &&
			    sel0 < (unsigned)nt && !no_move) {        /* the Home row's eased move (launcher/move.h) */
				row_retarget(&geom, w, h, (unsigned)nt, sel0, st.row_from != NULL, st.move_e, row_from);
				st.row_from = row_from;
				st.move_gen++;
				move_t0 = now;
			}
			if (r == NAV_MOVED && grid0 && st.sec == SEC_LIBRARY && st.zone == ZONE_CONTENT && !st.page &&
			    st.lsel != lsel0 && lsel0 < (unsigned)nt) {
				if (!no_move) {
					/* the Library's focus: the same eased move, along a row or a row up or down (the
					 * grid's scroll) */
					lib_retarget(&geom, w, h, (unsigned)nt, lsel0, st.lsel, st.lib_from != NULL, st.move_e,
					             lib_from);
					st.lib_from = lib_from;
					st.move_gen++;
					move_t0 = now;
				} else {
					st.lib_from = NULL;
					st.move_e = 1.0f;
				}
			}
			if (r == NAV_MOVED) {
				moves++;
				sound_beep(&snd);
				if (st.pks.open || st.pkl.open || st.pkg_game || pkg_loc_sel(&st))
					printf("[pad] Settings page -> %s\n", st.pks.open ? PKS_LABEL : st.pkl.open || !st.pkg_game ? PKS_LOCATION : PKS_GAME);
				else if (st.sec == SEC_SETTINGS && st.zone == ZONE_CONTENT && st.set)
					printf("[pad] Settings %s -> %s%s%s\n", st.srows ? "row" : "category", st.set->cat[st.scat].name,
					       st.srows ? " / " : "", st.srows ? st.set->cat[st.scat].row[st.srow].label : "");
				else
					printf("[pad] %s %s -> %u (%s)\n", bar_tabs[st.sec],
					       st.page ? "page" : st.zone == ZONE_BAR ? "tab" : "content", ui_focused(&st),
					       nt > 0 ? titles[ui_focused(&st)].name : "-");
			}
		}
		if (frames && !menu_busy && st.note && (nav.cross_edge || nav.back_edge) && auto_idx < 0) {
			if (st.note_focus == 0 || nav.back_edge) {     /* Close, or Back (DESIGN.md "Why a title ended") */
				sound_beep(&snd);
				printf("[notice] %s closed%s\n", g_note.code, nav.back_edge ? " (Back)" : "");
				st.note = NULL;
				st.note_focus = 0;
				st.note_details = false;
				report_status_sync(&st);        /* a save going finishes on its own; its end is a toast */
			} else if (st.note_focus == 1) {        /* Save report (sdk/PROPOSAL-error-reports.md option 7) */
				sound_beep(&snd);
				report_save(&st);
			} else {
				sound_beep(&snd);
				st.note_details = !st.note_details;
				printf("[notice] details %s\n", st.note_details ? "shown" : "hidden");
			}
			nav.cross_edge = nav.back_edge = false;
		}
		/* the Information sheet's size: counted once a title, on its own thread (launcher/dirsize.h), when the sheet
		 * first opens on it; the reference follows the new text */
		if (dirsize_poll(&dsz)) {
			/* ended for a delete on the SSD, or its drive does not answer: counted again later */
			const bool cut = dirsize_stopped(&dsz) || dsz.silent;
			const enum title_size at = cut ? SIZE_NONE : dsz.rc ? SIZE_FAILED : SIZE_DONE;
			for (int k = 0; k < nt; k++)
				if (titles[k].game && titles[k].size_state == SIZE_COUNTING && !strcmp(titles[k].dir, dsz.dir)) {
					titles[k].size_state = at;
					titles[k].size = dsz.bytes;
					titles[k].largest = dsz.largest;
				}
			for (unsigned k = 0; k < g_nbad; k++)
				if (g_bad[k].state == SIZE_COUNTING && !strcmp(g_bad[k].dir, dsz.dir)) {
					g_bad[k].state = at;
					g_bad[k].size = dsz.bytes;
					g_bad[k].largest = dsz.largest;
				}
			printf("[info] %s: %llu bytes on disk in %llu files (%.0f ms)%s\n", dsz.dir, dsz.bytes, dsz.files, dsz.ms,
			       cut ? "; stopped" : dsz.rc ? "; not readable" : "");
			ref.valid = false;
		}
		pkg_page_after(&st, &font, &geom, &atlas, &u, now);     /* the packages' pages, after this turn's input */
		quest_turn(&st, titles, nt);    /* an open question's title folder (after this turn's input) */
		/* Settings > Storage on the screen: the damaged titles looked for, on their own thread (launcher/damaged.h) */
		const bool stor = st.sec == SEC_SETTINGS && st.set && st.scat == st.set->store_cat;
		static bool stor_was;
		if (stor && !stor_was)
			g_dmg_stale = true;
		stor_was = stor;
		bool whole;
		if (dmg_poll(&g_dmg, &whole)) {
			if (whole) {
				static struct dmg_item was[DMG_MAX];
				const unsigned nwas = g_nbad;
				memcpy(was, g_bad, sizeof was);
				g_nbad = g_dmg.n;
				memcpy(g_bad, g_dmg.item, sizeof g_bad);
				for (unsigned j = 0; j < nwas && g_nbad < DMG_MAX; j++) {       /* those of a drive that did not answer stay */
					const int k = slow_key(&g_io.set, was[j].dir);
					if (k >= 0 && (g_dmg.not_read >> k & 1u))
						g_bad[g_nbad++] = was[j];
				}
				for (unsigned k = 0; k < g_nbad; k++)
					for (unsigned j = 0; j < nwas; j++)
						if (!strcmp(g_bad[k].dir, was[j].dir) &&
						    place_kept(&was[j].at, &g_bad[k].at, SET_SSD_MP)) { /* its size stays, with this walk's reason */
							g_bad[k].state = was[j].state;
							g_bad[k].size = was[j].size;
							g_bad[k].largest = was[j].largest;
						}
				printf("[settings] damaged titles: %u\n", g_nbad);
				for (unsigned k = 0; k < g_nbad; k++)
					printf("[settings]   %s: %s\n", g_bad[k].dir, g_bad[k].why);
				storage_refresh();
				settings_refresh(&st);
			} else
				g_dmg_stale = true;
		}
		if (by_default && dmg_due(stor, g_dmg_stale, title_is_open(), g_copy.at == COPY_RUNNING || ssd_busy_now(), g_dmg.busy, 0)) {
			g_dmg.nlib = 0;
			for (int k = 0; k < nt && g_dmg.nlib < DMG_LIB; k++)
				if (titles[k].game)
					snprintf(g_dmg.lib[g_dmg.nlib++], sizeof g_dmg.lib[0], "%s", titles[k].dir);
			g_dmg_stale = !dmg_start(&g_io, &g_dmg, &reg);
		}
		if (st.page && nt > 0 && (st.info || st.pmenu || st.pask != SET_ACT_NONE || page_cannot(&st, (unsigned)nt))) {   /* the sheet's and Options' size; the facts' of
		                                                                                                                  * one that cannot start */
			struct title *ft = &titles[ui_focused(&st)];
			if (ft->game && ft->size_state == SIZE_NONE && !ssd_busy_now() && !dir_silent(ft->dir) &&
			    dirsize_start(&g_io, &dsz, ft->dir))
				ft->size_state = SIZE_COUNTING;
		}
		/* Settings > Storage shown: every game's size, one walk at a time (the titles' share of each storage) */
		if (stor && !ssd_busy_now() && !dsz.busy) {         /* a folder open on the SSD would refuse its delete */
			for (int k = 0; k < nt; k++)
				if (titles[k].game && titles[k].size_state == SIZE_NONE && !dir_silent(titles[k].dir)) {
					if (dirsize_start(&g_io, &dsz, titles[k].dir))
						titles[k].size_state = SIZE_COUNTING;
					break;
				}
			for (unsigned k = 0; k < g_nbad && !dsz.busy; k++)      /* then the damaged ones */
				if (g_bad[k].state == SIZE_NONE && !dir_silent(g_bad[k].dir) && dirsize_start(&g_io, &dsz, g_bad[k].dir))
					g_bad[k].state = SIZE_COUNTING;
		}
		bool auto_now = next_auto && now >= next_auto && !g_open.active && !st.boot_a;    /* after the boot */
		/* a title kept open behind Home (sdk/PROPOSAL-home-with-title-open.md): polled every frame (its
		 * end, the SIGKILL after a close); --auto-home-open brings it back after its time on Home */
		bool open_ended = false;
		if (g_open.active && g_open.on_home) {
			const enum title_event oe = title_poll(&g_open.r, now, false);
			if (oe == TITLE_EV_KILLED)
				printf("[title] still alive %.1f s after SIGTERM: SIGKILL\n", g_open.r.kill_ns / 1e9);
			open_ended = oe == TITLE_EV_DONE;
			if (open_ended && launch_t0 && (close_next || g_open.r.by_home)) {     /* closed: the start goes on, no notice */
				char result[32];
				struct ariel_end end;
				bool scan_ok;
				double back_ms;
				title_finish(&ds, pad, &ac, result, sizeof result, &end, &scan_ok, &back_ms);
				open_ended = false;
			}
		}
		const bool auto_resume = g_open.active && g_open.on_home && g_open.auto_resume_at &&
		                         now >= g_open.auto_resume_at;
		/* the open title closing (Close title on Home): Cross on it waits for its end */
		if (play && ho_play_waits(&hot, ui_focused(&st), 0)) {
			printf("[home] %s is closing: Cross waits for its end\n", g_open.t->name);
			play = false;
		}
		/* the launch screen (the loading step): a new title (not the open one coming back) starts only once the
		 * section has faded into its launch screen (LAUNCH_FADE_MS) and that screen's frame was drawn; the
		 * pad waits meanwhile. The launch screen stays on the primary plane under the title's lease until the
		 * title's first picture, the bar's segment moving on the overlay (hud_live_loading) */
		bool launch_go = false;
		char refuse[NOTIF_TEXT_MAX];
		const enum place_state at = launch_t0 ? launch_place(&titles[st.launch]) : PLACE_WAITS; /* its drive answers */
		if (launch_t0) {
			play = false;
			const bool full = st.launch_a >= 2048u, stuck = full && g_open.active && close_next && title_stuck(&g_open.r, now);
			if (stuck) {            /* one title at a time: the new one does not start */
				printf("[title] %s was killed, but a drive does not let it go: not waited for\n", g_open.t->name);
				snprintf(refuse, sizeof refuse, "%.90s is still closing: a drive is not answering", g_open.t->name);
				notif_show(&st, NOTIF_T_STORAGE, NOTIF_ERROR, refuse);
				launch_t0 = 0;
				st.launch_a = st.launch_ms = 0;
				auto_now = false;
			} else if (full && launch_refused(&titles[st.launch], at, refuse, sizeof refuse)) {
				/* its delete reached the folder while the launch screen faded in: nothing starts (copy_run.h) */
				printf("[launch] %s not started: %s\n", titles[st.launch].name, refuse);
				notif_refused(&st, NOTIF_T_COPIES, &titles[st.launch], refuse);
				launch_t0 = 0;
				st.launch_a = st.launch_ms = 0;
				auto_now = false;
				if (launch_auto)
					next_auto = ariel_now_ns() + AUTO_WAIT_NS;
			} else if (full && (at != PLACE_KNOWN || g_open.active)) {
				/* the launch screen stays, its bar moving, until the drive answers or is said not to, then until
				 * the open title has ended (SIGKILL 2.0 s after SIGTERM; polled above) */
				auto_now = false;
				st.launch_ms = 1u + (unsigned)((now - launch_t0) / 1000000ull);
				if (at == PLACE_KNOWN && !close_next) {
					printf("[home] %s closed: another title chosen\n", g_open.t->name);
					close_next = true;
					g_open.resumable = false;
					g_open.auto_resume_at = 0;
					title_close(&g_open.r, now);
				}
			} else if (full && st.launch_ms) {
				auto_now = false;       /* one frame without the segment: the overlay's takes its place */
				st.launch_ms = 0;
			} else if (full) {
				launch_go = true;       /* drawn in the last frame: on the screen once that flip lands */
				auto_now = launch_auto;
			} else {
				auto_now = false;
				const uint64_t e = (now - launch_t0) / 1000000ull;
				st.launch_a = e >= LAUNCH_FADE_MS ? 2048u : (unsigned)(e * 2048u / LAUNCH_FADE_MS);
				if (!st.launch_a)
					st.launch_a = 1;
			}
		} else if (frames && ((play && auto_idx < 0) || auto_now) && !open_ended && !auto_resume && !menu_resume) {
			const unsigned ri = auto_now ? home_title(&st, st.sel) : ui_focused(&st);
			if (!(g_open.active && ri == g_open.idx) && play_refused(&titles[ri], refuse, sizeof refuse)) {
				/* Play of a title being deleted (a delete, a move at "deleting"), or on an SSD being written */
				printf("[launch] %s not started: %s\n", titles[ri].name, refuse);
				notif_refused(&st, upd_holds(&g_upd) ? NOTIF_T_SYSTEM : NOTIF_T_COPIES, &titles[ri], refuse);
				if (auto_now)           /* --auto: tried again after its wait */
					next_auto = ariel_now_ns() + AUTO_WAIT_NS;
				play = auto_now = false;
			} else if (!(g_open.active && ri == g_open.idx)) {
				launch_t0 = now;
				close_next = false;
				place_look_again(&g_tlook);     /* its folder looked at now, whatever was known */
				launch_auto = auto_now;
				st.launch = ri;
				st.launch_a = 1;
				play = auto_now = false;
				printf("[launch] %s: the launch screen fades in (%u ms)\n", titles[ri].name, LAUNCH_FADE_MS);
			}
		}
		if (frames && ((play && auto_idx < 0) || auto_now || launch_go || open_ended || auto_resume || menu_resume)) {
			const unsigned run_i = open_ended || auto_resume || menu_resume ? g_open.idx
			                       : launch_go ? st.launch : auto_now ? home_title(&st, st.sel) : ui_focused(&st);
			/* 3A: Cross on the open title brings it back; on another closes it (above) and starts that one */
			const bool resume = !open_ended && g_open.active && run_i == g_open.idx;
			char result[32] = "";
			bool scan_ok = false;
			double back_ms = 0;
			struct ariel_end end = { 0 };
			const uint64_t t_launch = ariel_now_ns();
			int tr = 0;
			bool was_auto = auto_now, ran = true;
			/* the blur's scratch copy back to the kernel while the title runs in front (launcher/ui_gpu.h); made
			 * again when the launcher draws */
			ui_gpu_blur_scratch_off(&u);
			if (open_ended) {
				was_auto = g_open.autorun;
				tr = title_finish(&ds, pad, &ac, result, sizeof result, &end, &scan_ok, &back_ms);
			} else if (resume) {
				was_auto = g_open.autorun;
				if (title_resume(&ds, &ac))
					ran = false;    /* it cannot come back: Home stays */
				else
					tr = title_run_open(&ds, pad, &ac, result, sizeof result, &end, &scan_ok, &back_ms);
			} else {
				sound_stop(&snd, "a title starts");     /* the device is the title's (decision 3A) */
				st.marked = (int)run_i;
				marks++;
				launches++;
				st.note = NULL;                 /* a new title: the last one's notice goes */
				st.page = false;                /* and it returns to the section, its title focused (step (e1)) */
				st.pact = PACT_PLAY;
				st.info = false;
				st.note_focus = 0;
				st.note_details = false;
				g_launch_box = launch_go ? launch_bar(&font, ui_grid_h(w, h), grid_ox(w, h)) : (struct launch_box){ 0 };
				g_launch_box.y += launch_go ? ui_grid_oy(w, h) : 0;     /* the grid's place on the screen (layout.h) */
				tr = run_title(&ds, pad, &titles[run_i], run_i, &ac, auto_now, result, sizeof result, &end, &scan_ok,
				               &back_ms);
			}
			{
				char serr[160];
				if (ui_gpu_blur_scratch_on(&u, serr, sizeof serr))
					fprintf(stderr, "[error] blur: %s; the blur waits for it\n", serr);
				else
					printf("[backdrop] the blur's scratch copy made again (%.1f MB)\n", (double)u.sc_bytes / 1e6);
			}
			launch_t0 = 0;                  /* the launch screen gone with the title's first picture; back to the section */
			st.launch_a = st.launch_ms = 0;
			/* the Home row in its order again (a title that ended is the last one played, title_finish): the one that
			 * ended here first and focused (home.html titleEnded(): first in the row, goHome(0)); kept open behind
			 * Home, or one closed for it, the focus stays on its title. The default library only (the record) */
			if (g_appdb_lib)
				home_reorder(&st, titles, nt, ran && tr != 2 && run_i < (unsigned)nt ? (int)run_i : -1);
			else
				rate_caps_fill(&st, titles, nt);        /* a cap the Home menu set over the title (home_reorder does it) */
			if (ran && tr == 2) {           /* Home, the title kept open behind it: the launcher's frames go on */
				nav.block = true;       /* the hold's buttons released first */
				ho_home_arm(&nav.prev_sys, 0);  /* the hold that went to Home: no press on Home until released */
				nav.held = 0;
				title_ns += ariel_now_ns() - t_launch;
				next_check = ariel_now_ns() + 10000000000ull;
				fflush(stdout);
				continue;
			}
			if (ran) {
				if (!tr && end.code) {          /* an abnormal end: the notice over Home, Close focused */
					const struct ariel_end_info *ei = ariel_end_lookup(end.code);
					snprintf(g_note.title, sizeof g_note.title, "%s", g_open.own.name);
					snprintf(g_note.code, sizeof g_note.code, "AR-%03u", end.code % 1000u);
					snprintf(g_note.summary, sizeof g_note.summary, "%s",
					         ei ? ei->summary : "The title ended with an error");
					snprintf(g_note.subject, sizeof g_note.subject, "%s", end.subject);
					snprintf(g_note.detail, sizeof g_note.detail, "%s", end.detail);
					st.note = &g_note;
					g_note_src = g_run_src; /* the error report's facts of the title that ended */
					g_note_gen++;           /* a new notice: an older save's state is not its own */
					report_status_sync(&st);
					ref.valid = false;      /* the same pointer, new text: the reference is built again */
					printf("[notice] %s shown: %s\n", g_note.code, g_note.summary);
				}
				if (audio != AUDIO_OFF)
					sound_start(&snd);
				if (tr > 0) {
					rc = tr;
					goto out;
				}
				nav.block = tr < 0;
				nav.held = 0;
				back_fail += !scan_ok;
				title_ns += ariel_now_ns() - t_launch;
				if (back_ms > back_max)
					back_max = back_ms;
				if (was_auto) {
					const bool ok = !auto_expect || !strcmp(result, auto_expect);
					title_bad += !ok;
					printf("%s auto run %u of %u: %s (expected %s)\n", ok ? "[ok]" : "[ERROR]", auto_done + 1,
					       ac.count, result, auto_expect ? auto_expect : "not judged");
					next_auto = ++auto_done < ac.count ? ariel_now_ns() + AUTO_WAIT_NS : 0;
					if (!next_auto)
						t_end = ariel_now_ns() + AUTO_WAIT_NS;
				} else {
					t_end = run_end_later(t_end, ariel_now_ns() - t_launch);  /* --seconds counts the menu's time only */
				}
				/* a store may have installed or removed an app meanwhile: the library is looked at (and the full resync
				 * is due, as the title ended), off this thread, once the internal SSD is free */
				if (reload)
					look_ask(&g_look, false, false);
				next_check = ariel_now_ns() + 10000000000ull;
				fflush(stdout);
				if (ac.no_modeset)
					break;  /* the CRTC is off: no flip can follow */
				continue;       /* the next frame goes to the buffer not on screen */
			}
		}
		/* the backdrop: the cache's plan (the focused title, then those one input away); the focused title's picture
		 * into the free slot of the texture once the cache has it and the focus has stood still (no frame in
		 * flight), then the cross-fade's pictures and opacities for this frame (back_fade) */
		{
			unsigned nb[BACK_SLOTS_MAX];
			const char *nd[BACK_SLOTS_MAX];
			const unsigned nn = ui_neighbours(&st, (unsigned)nt, nb, BACK_SLOTS_MAX);
			for (unsigned i = 0; i < nn; i++)
				nd[i] = titles[nb[i]].game ? titles[nb[i]].dir : "";
			backdrop_want(&bw, nd, nn);
			const int f = nt ? (int)ui_focused(&st) : -1;
			if (f != back_focus) {
				back_focus = f;
				back_t0 = ariel_now_ns();
			}
			const uint8_t *rgba = NULL;
			char note[BACK_NOTE] = "";
			const double now_ms = (double)ariel_now_ns() / 1e6, since_ms = (double)back_t0 / 1e6;
			const bool wanted = f >= 0 && fade.next < 0 && (fade.cur < 0 || fade.title[fade.cur] != f);
			/* a title on a drive that does not answer has no picture for now, rather than the one before it */
			const bool ready = wanted && (backdrop_take(&bw, nd[0], &rgba, note, sizeof note) || (nd[0][0] && dir_silent(nd[0])));
			const int slot = back_fade_start(&fade, now_ms, f, since_ms, ready, rgba != NULL);
			if (slot >= 0) {
				if (rgba && ui_gpu_update_back(&u, (unsigned)slot, rgba, w, h)) {
					fade.pic[slot] = false;
					snprintf(note, sizeof note, "the texture refused it");
				} else if (rgba) {     /* the frame; its blurred picture the GPU's, in this frame (blur_slot) */
					memcpy((uint8_t *)bimg.rgba + (size_t)back_frame_y((unsigned)slot, h) * bimg.w * 4, rgba,
					       back_frame_bytes(w, h));
					blur_slot = slot;
				}
				printf("[backdrop] %s: %s; the fade into slot %d starts %.0f ms after the focus\n", titles[f].name,
				       note, slot, now_ms - since_ms);
			}
			st.back_n = back_fade_draw(&fade, now_ms, st.back_slot, st.back_a, st.back_title);
		}
		/* draw */
		const int b = frames ? ariel_display_acquire(&ds, FLIP_TIMEOUT_MS) : 0;
		if (b < 0) {
			rc = 9;
			goto out;
		}
		/* the shafts' breathing at this frame's time (launcher/shafts.h); off on the launch screen's last frames */
		st.shafts = !no_shafts && shafts_opacity(st.page && !st.ptop, st.launch_a) > 0.0f && st.boot_a < 2048u;
		const double t_now = (double)(ariel_now_ns() - t_start) / 1e9;
		shafts_breath(t_now, st.shaft_beam);
		/* the dust at the same time (launcher/dust.h); off with the shafts on the launch screen's last frames */
		st.dust = !no_dust && dust_opacity(st.launch_a) > 0.0f && st.boot_a < 2048u;   /* none under the boot alone */
		st.dust_t = dust_time(t_now);
		/* the change of screens (launcher/move.h view_factor): a new section shown, the title page opened or closed,
		 * fades in from this frame (back from the page the bar's tabs with it); the page's rise from the same frame
		 * (rise_factor); each at rest once it ends (the rise also when the page is left) */
		if (st.sec != view_sec || st.page != view_page || st.ptop != view_pt) {
			view_pt = st.ptop;      /* the title's Patches, a screen of its own: it fades in, and the page on the way back */
			st.view_tabs = view_page && !st.page;
			st.rise_in = st.page && !view_page && !no_move;
			st.rise_e = 1.0f;
			view_sec = st.sec;
			view_page = st.page;
			st.view_in = !no_move;
			view_t0 = ariel_now_ns();
		}
		/* the backdrop under the title page (launcher/backdrop.h back_sweep): opened or closed, from where its factors
		 * stand, over the whole time (--no-move: at once) */
		{
			const double now_ms = (double)ariel_now_ns() / 1e6;
			const bool clear = st.page && !st.ptop; /* the page's clear picture; under Patches the sections' */
			if (clear != sweep_page) {
				sweep_page = clear;
				back_sweep_go(&sweep, clear, now_ms, st.page_f, st.page_o, no_move);
			}
			back_sweep_at(&sweep, now_ms, &st.page_f, &st.page_o);
			if (back_sweep_done(&sweep, now_ms))
				sweep.t0 = -1;
		}
		/* the bell's panel (launcher/notif_list_draw.h): opened, it comes down and fades in over the move's time from
		 * this frame (launcher/move.h move_factor; --no-move: at once); closed at once */
		if (st.nlp != nlp_was) {
			nlp_was = st.nlp;
			st.nlp_in = st.nlp && !no_move;
			st.nlp_e = st.nlp_in ? 0.0f : 1.0f;
			nlp_t0 = ariel_now_ns();
		}
		if (st.nlp_in) {
			st.nlp_e = move_factor((double)(ariel_now_ns() - nlp_t0) / 1e6);
			if (st.nlp_e >= 1.0f || !st.nlp) {
				st.nlp_in = false;
				st.nlp_e = 1.0f;
			}
		}
		if (st.view_in || st.rise_in) {
			const double ms = (double)(ariel_now_ns() - view_t0) / 1e6;
			if (st.view_in) {
				st.view_v = view_factor(ms);
				if (st.view_v >= 1.0f) {
					st.view_in = st.view_tabs = false;
					st.view_v = 0.0f;
				}
			}
			if (st.rise_in) {
				st.rise_e = rise_factor(ms);
				if (st.rise_e >= 1.0f || !st.page) {
					st.rise_in = false;
					st.rise_e = 1.0f;
				}
			}
		}
		/* the row's eased move at this frame's time (launcher/move.h); at rest once it ends, or when the row is left */
		if (st.row_from || st.lib_from) {
			st.move_e = move_factor((double)(ariel_now_ns() - move_t0) / 1e6);
			if (st.move_e >= 1.0f || st.page || (st.row_from && st.sec != SEC_HOME) ||
			    (st.lib_from && (st.sec != SEC_LIBRARY || st.zone != ZONE_CONTENT))) {
				st.row_from = NULL;
				st.lib_from = NULL;
				st.move_e = 1.0f;
			}
		}
		st.copy_ms = copy_sweep_ms(&g_sweep, st.copy, ariel_now_ns());
		slide_turn(&st, &font, ui_grid_h(w, h), ariel_now_ns());   /* a focused Settings value too wide for its row (launcher/slide.h) */
		st.nl_gen = g_nb_gen;   /* the bell's counter and panel drawn again on a change of the store */
		banner_turn(&st, &font, w, h, titles, nt, ariel_now_ns());   /* the notification banner: laid out on a change
		                                                                 * (a title's name and icon by its id), its motion */
		st.nb_cue = ho_cue(st.nb != NULL, g_notifs.cur, st.note != NULL, launch_t0 != 0, 0);   /* its Home cue: only
		                                                  * where Home opens it (none while launching or a notice is up) */
		struct layers L = { { quads[0], 0, MAX_QUADS, false, 0, 0 }, { quads[1], 0, MAX_QUADS, false, 0, 0 },
		                    { quads[2], 0, MAX_QUADS, false, 0, 0 }, { quads[3], 0, MAX_QUADS, false, 0, 0 } };
		struct ui_list top = { quads[4], 0, MAX_QUADS, false, 0, 0 };    /* the boot's layer (launcher/boot.h) */
		scene_boot(&L, &top, &font, &geom, w, h, titles, (unsigned)nt, &st, &ui_themes[UI_AURORA]);
		const unsigned nv0 = ui_vertices_move(&L.under, font.h->atlas_w, font.h->atlas_h, mvtx[0], 0, 0);
		const unsigned nv1 = ui_vertices_move(&L.img, atlas.w, atlas.h, mvtx[1], 0, 0);
		const unsigned nv2 = ui_vertices_move(&L.over, font.h->atlas_w, font.h->atlas_h, mvtx[2], 0, 0);
		const unsigned nv4 = ui_vertices_move(&top, atlas.w, atlas.h, mvtx[3], 0, 0);
		struct ui_move_ubo mu;          /* the row's eased factor this frame (scene() put it in the lists) */
		ui_move_ubo_make(&mu, w, h, L.img.e, ui_list_v(&L.img));
		/* the backdrop's quads are in the texture's texels: its own height (w x 4h, ui_gpu_init_back), never a copy */
		const unsigned nv3 = ui_vertices_tex(&L.back, u.bdesc.width, u.bdesc.height, w, h, vtx[3], 0, 0);
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* the blurred pictures first (launcher/ui_gpu.h ui_gpu_record_blur), before anything samples them: a slot's new
		 * frame, and each slot drawn whose picture was made at other factors than this frame's (the page's sweep) */
		bool make[2] = { blur_slot == 0, blur_slot == 1 }, made_now[2] = { false, false };
		for (unsigned i = 0; i < st.back_n && i < 2; i++)
			if (made_f[st.back_slot[i]] != st.page_f || made_o[st.back_slot[i]] != st.page_o)
				make[st.back_slot[i]] = true;
		if ((make[0] || make[1]) && !u.has_sc) {      /* not made again after a title: tried once a frame until it is */
			char serr[160];
			if (ui_gpu_blur_scratch_on(&u, serr, sizeof serr))
				make[0] = make[1] = false;
		}
		bool ok = true;
		if (make[0] || make[1]) {
			struct back_look lk;
			back_look_page(&back_look_aurora, &back_page_aurora, st.page_f, st.page_o, &lk);
			ok = !ui_gpu_blur_look(&u, &lk);
			for (unsigned i = 0; ok && i < 2; i++)
				if (make[i]) {
					ok &= ui_gpu_record_blur(&u, &fr, i);
					made_f[i] = st.page_f;
					made_o[i] = st.page_o;
					made_now[i] = true;
					sweep_made++;
				}
			blur_slot = -1;
		}
		ok &= ariel_cmd_fill(&fr.cb, ds.fb[b].mem.va, rt[b].size_bytes, CLEAR, true);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt[b]);
		if (!no_draw) {
			ok &= ui_gpu_record_draw(&u, &fr, 3, vtx[3], nv3, w, h, true, UI_SRC_BACK);
			if (st.shafts) {        /* over the backdrop, under the rest (launcher/shafts.h) */
				struct shafts_ubo su;
				shafts_of(&st, h, &su);
				ok &= ui_gpu_record_shafts(&u, &fr, 4, &su, w, h);
			}
			if (st.dust) {          /* over the shafts, under the rest (launcher/dust.h) */
				struct dust_ubo du;
				dust_of(&st, w, h, &du);
				ok &= ui_gpu_record_dust(&u, &fr, &du, w, h);
			}
			ok &= ui_gpu_record_move(&u, &fr, 0, &L.under, mvtx[0], nv0, w, h, UI_SRC_FONT, &mu);
			ok &= ui_gpu_record_move(&u, &fr, 1, &L.img, mvtx[1], nv1, w, h, UI_SRC_ATLAS, &mu);
			ok &= ui_gpu_record_move(&u, &fr, 2, &L.over, mvtx[2], nv2, w, h, UI_SRC_FONT, &mu);
			if (nv4)        /* the boot's layer over everything (launcher/boot.h) */
				ok &= ui_gpu_record_move(&u, &fr, 6, &top, mvtx[3], nv4, w, h, UI_SRC_ATLAS, &mu);
		}
		const bool full = L.under.overflow || L.img.overflow || L.over.overflow || L.back.overflow || top.overflow;
		if (!ok || full || ariel_ring_submit(&ring, &fr)) {
			/* which part: the frame's data (launcher/ui.h UI_SLOT_BYTES, ui_frame_bytes), a layer's quads, the submit */
			const unsigned nm[4] = { L.under.n, L.img.n, L.over.n, top.n };
			fprintf(stderr, "[error] recording or submit failed: %s; the frame's data %lu of %u bytes, quads %u / %u / "
			        "%u / %u / %u (of %u)\n", !ok ? "recording" : full ? "a layer full" : "the submit",
			        ui_frame_bytes(nm, L.back.n), SLOT_BYTES / 2u, L.under.n, L.img.n, L.over.n, L.back.n,
			        top.n, MAX_QUADS);
			goto out;
		}
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] frame %u: the fence did not signal (GPU hang?)\n", frames);
			rc = 2;
			goto out;
		}
		/* the GPU's blurred picture into the CPU's copy, the judge's texture: read once a picture at rest (the Home's
		 * look, or the page's), not in the page's sweep (11 MB a frame from VRAM; those frames are not judged) */
		for (unsigned i = 0; i < 2; i++) {
			if (!made_now[i] || sweep.t0 >= 0)
				continue;
			const uint64_t t_rb = ariel_now_ns();
			const unsigned y0 = back_soft_y(i, h);
			for (unsigned y = 0; y < h; y++)
				memcpy((uint8_t *)bimg.rgba + ((size_t)(y0 + y) * bimg.w) * 4,
				       (const uint8_t *)u.btex.cpu + (size_t)(y0 + y) * u.bdesc.pitch_bytes, (size_t)w * 4);
			judge_f[i] = made_f[i];
			judge_o[i] = made_o[i];
			printf("[backdrop] slot %u: blurred on the GPU in frame %u at the page's f = %.0f (its picture read back for "
			       "the judge in %.1f ms)\n", i, frames, (double)made_f[i], (double)(ariel_now_ns() - t_rb) / 1e6);
		}
		stale = false;
		for (unsigned i = 0; i < st.back_n && i < 2; i++)
			stale |= judge_f[st.back_slot[i]] != st.page_f || judge_o[st.back_slot[i]] != st.page_o;
		if (stale && frames)
			sweep_frames++;
		/* check against this state's reference: in full for frame 0 (every pixel judged), the frame check's samples only
		 * for the others */
		const unsigned want_step = frames ? GRID : 1;
		if (!(stale && frames) && (!ref.valid || ref.step != want_step || !state_eq(&ref.s, &st))) {
			/* only the shafts' breathing and the dust's time changed: a rebuild every frame, counted, not printed */
			struct state sb = ref.s;
			memcpy(sb.shaft_beam, st.shaft_beam, sizeof sb.shaft_beam);
			sb.dust_t = st.dust_t;
			sb.usb_a = st.usb_a;            /* and the USB sign's pulse */
			sb.note_dot_a = st.note_dot_a;  /* and the notice's saving dot (the same pulse) */
			sb.copy_ms = st.copy_ms;        /* and the copy bar's segment */
			sb.upd_ms = st.upd_ms;          /* and the install bar's segment (launcher/update_screen.h) */
			sb.pkg_ms = st.pkg_ms;          /* and the packages' (launcher/pkg_draw.h) */
			sb.slide = st.slide;            /* and a row value's slide (launcher/slide.h) */
			sb.move_e = st.move_e;          /* and the row's move: one reference a frame while it lasts */
			sb.row_from = st.row_from;
			sb.lib_from = st.lib_from;
			sb.move_gen = st.move_gen;
			sb.view_in = st.view_in;        /* and the change of screens */
			sb.view_v = st.view_v;
			sb.view_tabs = st.view_tabs;
			sb.rise_in = st.rise_in;        /* and the page's rise */
			sb.rise_e = st.rise_e;
			sb.nlp_in = st.nlp_in;          /* and the bell's panel's opening */
			sb.nlp_e = st.nlp_e;
			const bool breath_only = ref.valid && ref.step == want_step && state_eq(&sb, &st);
			const uint64_t t_ref = ariel_now_ns();
			if (ref_build(&ref, &font, &uimg, &bimg, &geom, u.bc.cb_blend_control, w, h, titles, (unsigned)nt, &st,
			              want_step)) {
				fprintf(stderr, "[error] reference\n");
				goto out;
			}
			ref_builds++;
			const double ms = (double)(ariel_now_ns() - t_ref) / 1e6;
			if (frames)
				ref_ms_max = ms > ref_ms_max ? ms : ref_ms_max;
			if (!breath_only)
				printf("[ui] reference %u (%s) built in %.1f ms\n", ref_builds,
				       want_step == 1 ? "every pixel" : "the samples", ms);
		}
		uint64_t judged, drawn, wrong;
		unsigned fx = 0, fy = 0;
		uint32_t fgot = 0;
		if (!frames) {
			memcpy(img, ds.fb[0].mem.cpu, rt[0].size_bytes);
			wrong = check(&ref, img, w, h, pitch_px, 1, &judged, &drawn, &fx, &fy, &fgot);
			full0_wrong = wrong;
			full0_drawn = drawn;
			printf("[ui] frame 0, every pixel: %" PRIu64 " judged (%" PRIu64 " drawn on), %" PRIu64 " wrong\n", judged,
			       drawn, wrong);
			const int shown_rc = picture_modeset(&ds);      /* the scaling refused: unscaled, or said (picture.h) */
			if (shown_rc) {
				rc = shown_rc;
				goto out;
			}
			if (!ariel_display_check_scanout(&ds, "after modeset")) {
				rc = 4;
				goto out;
			}
		} else {
			/* a frame of the page's sweep: its backdrop is the GPU's alone, not judged (shell/blur_test judges the
			 * passes at the sweep's looks) */
			wrong = stale ? 0 : check(&ref, ds.fb[b].mem.cpu, w, h, pitch_px, GRID, &judged, &drawn, &fx, &fy, &fgot);
			samples += stale ? 0 : judged;
			if (wrong && !bad_frames++)
				printf("%s frame %u: first wrong sample at (%u, %u) = 0x%08x, expected 0x%08x\n",
				       no_draw ? "[info]" : "[ERROR]", frames, fx, fy, fgot, ref.px[(size_t)fy * w + fx]);
			const struct pad_ctl_plane ov = pad_ctl_overlay_of(&ds);   /* its state only, no pixel read */
			pad_ctl_frame_copy(ds.fb[b].mem.cpu, w, h, pitch_px, &ov);  /* a `frame` asked (launcher/pad_ctl.h) */
			if (ariel_display_flip(&ds, (unsigned)b, frames, FLIP_TIMEOUT_MS)) {
				rc = 9;
				goto out;
			}
			last_b = (unsigned)b;
		}
		on_screen_say(ds.flips_completed, &shown_said, LAUNCHER_SHOWN);
		frames++;
		if (ariel_now_ns() >= next_check) {
			next_check += 10000000000ull;
			scan_fail += !ariel_display_check_scanout(&ds, "periodic");
		}
		fflush(stdout);
	}
	copy_stop_begin();              /* the menu loop is over: the copy's SIGTERM before the title's close and checks */
	if (g_open.active) {             /* the launcher stops with a title open behind Home: closed */
		title_close_open(&ds, pad, &ac);
	}
	if (ac.no_modeset) {            /* the control ends at its first return */
		const bool seen = launches && back_fail == launches;
		printf("%s control (no modeset): the scanout check after the title saw the launcher's buffer missing on "
		       "%u of %u returns: %s\n", seen ? "[ok]" : "[ERROR]", back_fail, launches, seen ? "yes" : "NO");
		rc = seen ? 0 : 4;
		goto out;
	}
	while (ds.queued >= 0)
		if (ariel_display_dispatch(&ds, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
	scan_fail += !ariel_display_check_scanout(&ds, "end");
	const double wall = (ariel_now_ns() - t_start - title_ns) / 1e9;        /* the menu's time only */

	/* the last frame, on screen now: every pixel against the state it was drawn with (its reference in full); in the
	 * page's sweep, not judged (as the sweep's other frames) */
	if (!stale && (!ref.valid || ref.step != 1 || !state_eq(&ref.s, &st))) {
		if (ref_build(&ref, &font, &uimg, &bimg, &geom, u.bc.cb_blend_control, w, h, titles, (unsigned)nt, &st, 1)) {
			fprintf(stderr, "[error] reference\n");
			goto out;
		}
		ref_builds++;
	}
	memcpy(img, ds.fb[last_b].mem.cpu, rt[last_b].size_bytes);
	uint64_t judged1, drawn1, fxw;
	unsigned fx = 0, fy = 0;
	uint32_t fgot = 0;
	judged1 = drawn1 = fxw = 0;
	if (stale)
		printf("[ui] last frame (%u, buffer %u): in the page's sweep, not judged\n", frames - 1, last_b);
	else {
		fxw = check(&ref, img, w, h, pitch_px, 1, &judged1, &drawn1, &fx, &fy, &fgot);
		printf("[ui] last frame (%u, buffer %u), every pixel: %" PRIu64 " judged (%" PRIu64 " drawn on), %" PRIu64
		       " wrong\n", frames - 1, last_b, judged1, drawn1, fxw);
	}
	printf("[backdrop] the page's sweep: %u frames not judged (their backdrop the GPU's alone), %u blurred pictures "
	       "made on the GPU\n", sweep_frames, sweep_made);
	const uint64_t flips = ds.flips_completed - flips0;
	printf("[flip] %u frames, %" PRIu64 " flips delivered in %.2f s of menu time (%.1f per second; the mode allows %.1f); "
	       "samples wrong on %u of %u frames (%" PRIu64 " samples); scanout check failures: %u\n", frames, flips, wall,
	       wall > 0 ? flips / wall : 0.0, ds.refresh_hz, bad_frames, frames - 1, samples, scan_fail);
	printf("[pad] %u moves, %u launches, %u Home presses in the menu; %u references built (the slowest of the samples' "
	       "%.1f ms); the selection ends at %u (%s)\n", moves, marks, nav.home, ref_builds, ref_ms_max, st.sel,
	       nt > 0 ? titles[home_title(&st, st.sel)].name : "-");
	if (launches)
		printf("[title] %u launches: %u back with the scanout check failing, %u auto results not the expected; the "
		       "slowest return %.1f ms\n", launches, back_fail, title_bad, back_max);

	const bool full_ok = !full0_wrong && !fxw && full0_drawn && (drawn1 || stale);
	if (no_draw) {
		const bool seen = bad_frames == frames - 1 && full0_wrong && fxw;
		printf("%s control (no draw): the missing UI seen on %u of %u frames and in both full checks: %s\n",
		       seen ? "[ok]" : "[ERROR]", bad_frames, frames - 1, seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (!full_ok || bad_frames) {
		fprintf(stderr, "[ERROR] pixels wrong (full checks %s, %u frames with a wrong sample)\n",
		        full_ok ? "ok" : "FAILED", bad_frames);
		rc = 3;
	} else {
		printf("[ok] the launcher was on screen: frame 0 and the last frame right in every pixel, the samples right "
		       "on all %u frames before their flip\n", frames - 1);
		rc = 0;
	}
	if ((scan_fail || back_fail) && !rc)
		rc = 4;
	if (title_bad && !rc)
		rc = 5;
	if (g_probe.on) {
		printf("[probe] overlay: part 1 (CRC) %s; part 2 (the phases) %s\n",
		       !g_probe.crc_run ? "not run" : g_probe.crc_ok ? "ok" : "FAILED", probe_names(&g_probe)[g_probe.ph]);
		if ((!g_probe.crc_run || !g_probe.crc_ok) && !rc)
			rc = 3;
		if (g_probe.ph != PROBE_DONE && !rc)
			rc = 5;
	}
	sound_stop(&snd, "end");
	if (audio != AUDIO_OFF) {
		const bool sound_ok = snd.opens > 0 && !snd.open_fail && !snd.underruns && !snd.last_error &&
		                      snd.begun == snd.asked_open;
		printf("%s [audio] %u opens (%u failed), %llu frames, %u underruns; beeps: %u asked while open, %u begun, "
		       "%u played to the end\n", audio == AUDIO_REQUIRED ? (sound_ok ? "[ok]" : "[ERROR]") : "[info]",
		       snd.opens, snd.open_fail, (unsigned long long)snd.frames, snd.underruns, snd.asked_open, snd.begun,
		       snd.beeps_done);
		if (audio == AUDIO_REQUIRED && !sound_ok && !rc)
			rc = 6;
	}
out:
	{       /* a copy going: SIGTERM first (it removes its staging folder while the title closes), then the open title
		 * closed, then the helper waited for until COPY_EXIT_BUDGET_MS after its SIGTERM, SIGKILL and reaped: the
		 * exit stays inside PID 1's STOP_MS (launcher/copy_run.h, os/init/init.c:74) */
		copy_stop_begin();      /* already sent if a title was closed on the way out (copy_stop_begin) */
		if (g_open.active && ds.dev)    /* an error with a title open: closed before the display */
			title_close_open(&ds, pad, &ac);
		/* the copy's and the error report's helpers waited for together: one deadline, one SIGKILL window
		 * (launcher/report_run.h helpers_shutdown_finish), so both stay inside copy_run.h's 3.0 s */
		int kc = 0, kr = 0;
		if (g_copy_was_running || g_report_was_running)
			helpers_shutdown_finish(&g_copy, g_copy_was_running ? g_copy_deadline : 0, &g_report,
			                        g_report_was_running ? g_report_deadline : 0, COPY_EXIT_BUDGET_MS, report_log_line,
			                        NULL, &kc, &kr);
		if (g_copy_was_running) {
			const int k = kc;
			printf("[copy] the launcher ends: SIGTERM to %s %s; %s (end %s %s)\n", copy_op_word[g_copy.op], g_copy_name,
			       k == 1 ? "it ended by itself" : k == 2 ? "SIGKILL at the budget's end" :
			       "SIGKILL at the budget's end, not reaped: it dies on its SIGKILL, PID 1 reaps it", g_copy.status, g_copy.detail);
		}
		if (g_report_was_running) {     /* the error report's helper: its SIGTERM went with the copy's */
			const int k = kr;
			printf("[report] the launcher ends: SIGTERM to ariel_report; %s (end %s%s%s)\n",
			       k == 1 ? "it ended by itself" : k == 2 ? "SIGKILL at the budget's end" :
			       "SIGKILL at the budget's end, not reaped: it dies on its SIGKILL, PID 1 reaps it",
			       report_at_word[g_report.at], g_report.reason[0] ? ": " : "", g_report.reason);
		}
	}
	backdrop_stop(&bw);
	if (ugpu)
		ui_gpu_blur_scratch_off(ugpu);
	free((void *)bimg.rgba);
	sound_stop(&snd, "exit");
	ariel_pad_close(pad);
	if (ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	free(img);
	free(atlas.rgba);
	free(ref.px);
	free(ref.exact);
	free(ref.loose);
	free(ref.skip);
	free(dust_motes);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	/* last, the screen released: a write to a slow stick holds nothing else back */
	if (g_copy_was_running)
		copy_log_run();
	if (g_ask.on)
		copy_log_failed(g_ask.op, g_ask.id, "not started: the launcher ended while it waited", "");
	if (!copy_log_flush(&g_copy_log, 500))
		printf("[copy] %s: a line not written yet at the end\n", COPY_LOG_NAME);
	printf("[end] exit code %d\n", rc);
	return rc;
}
