/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the performance HUD over a running title (TODO/now.md T3;
 * sdk/PROPOSAL-frame-telemetry.md step 4; sdk/PROPOSAL-home-menu-over-title.md "Step 3's answer",
 * option C, approved 2026-11-17). What overlay_probe.h measured on the board, made the launcher's
 * own: no probe phases, no clock, no measures.
 *
 * The launcher turns its overlay plane on, fully transparent, before each title's lease (one
 * commit) and makes no commit while the title runs. A thread draws the HUD straight into the
 * buffer the plane scans out (ariel_display_overlay_front), in the HUD's rectangle:
 *   - the level is the status page's (struct ariel_frame_ring.hud, written by the launcher: its
 *     --hud, later the Home menu, M3); outside 0..3 it is off; its opacity, size and corner too (hud_opacity,
 *     hud_size, hud_corner, the launcher's: the user's files, then the Home menu; launcher/hud_opacity.h), a change
 *     drawn at once. With the menu's layer the rectangle sits at the corner's place (hud_draw.h hud_box: Large's level
 *     3 rectangle, 96 px from the side, 64 from the top or bottom, the plate in its corner of it) and moves when the
 *     corner changes, its old place written back from the layer; with no layer it stays where the caller put it;
 *   - nothing is drawn until the title has set up its block (ariel_frame_ring_ready): a title that
 *     reports no frames (a test program of titles.conf) gets no HUD;
 *   - a drawing on every new frame record, on every change of level and, with records, once per
 *     vblank period of the ring (so the late state counts while the title holds a picture: the
 *     probe's rule since 20261117-223148-shell-kms, gaps <= 21 ms on the board);
 *   - every drawing writes the whole HUD_W x HUD_H rectangle (hud_draw8: transparent outside the
 *     panel), so a smaller level leaves nothing of a larger one; level off writes it transparent
 *     once and then stops.
 * The thread is pinned to the CPUs outside a PS5 title's mask 0x1FFF (CPUs 0..12,
 * system/libs/pthread_thread.c CPUMASK_AVAILABLE: the system's, as on the console) at nice 10: it
 * never runs before the title (the author's rule of 2026-11-17: the HUD only reads and never costs
 * the title; SCHED_IDLE starved it under title B, 20261117-195319-shell-kms).
 *
 * The Home menu's layer (TODO/now.md M3; sdk/PROPOSAL-home-menu-over-title.md step 4): this thread is
 * the plane's one writer, so the menu is drawn here too, never by the launcher's loop. The loop
 * runs the menu's rules (launcher/home_menu.h) and hands each new state over with
 * hud_live_menu_set() (a copy under a mutex and a generation count); at its next turn the thread
 *   - draws the menu (launcher/home_menu_draw.h, the UI track's) on the CPU into a full-screen
 *     ARGB8888 layer in system memory (canvas.h's 8-bit mode, cleared to transparent first); again
 *     when the drawing reported a running transition and its time has come;
 *   - writes the whole layer into the shown buffer, the HUD's rectangle composed in the same pass;
 *   - composes the HUD under the menu (the menu is the system's modal layer, the HUD part of what
 *     it veils: out = menu + hud * (1 - menu alpha), premultiplied, rounded once) on every HUD
 *     drawing while the layer holds anything. A closed menu is drawn once more (all transparent:
 *     the veil gone), and the HUD is then copied straight, as before the menu existed.
 * With no layer (hud_live_reset alone) the thread is the HUD alone.
 *
 * A title's text field (sdk/PROPOSAL-ime-dialog-channel.md, K3 1c part c2): the on-screen keyboard
 * is drawn into the same layer, the same way. The loop runs its rules (launcher/osk.h,
 * launcher/dialog_host.h) and hands each new state over with hud_live_osk_set() (the keyboard and
 * its view's strings copied under the same mutex, a generation count of its own); the thread draws
 * the layer again on a new generation of either, and when either drawing's returned time comes
 * (the menu's transition, the keyboard's caret blink). One drawing, bottom to top: the keyboard
 * (launcher/osk_draw.h, the UI track's), then the menu over it (DESIGN.md "Message dialog": a
 * title's dialog sits under the Home menu), the HUD composed under both as before. The layer holds
 * pixels while either is up; once both are closed it is written once more, all transparent.
 * The author's rule (2026-11-24: "the keyboard is the system's modal layer; the HUD is hidden under
 * it"): while the keyboard is up the HUD is not composed, its rectangle shows the layer alone (the
 * menu over the keyboard too); when the keyboard closes the HUD comes back as before. The menu alone
 * over a title keeps the HUD under it.
 *
 * The keyboard's place (sdk/PROPOSAL-osk-move.md; launcher/osk_move.h) is part of its state: hud_live_osk_set
 * takes it, and hud_live_osk_move hands a new one alone, under the same mutex and with no generation: the thread
 * compares it with the place drawn, so the same place handed again is no news (nothing drawn). When the place
 * is all that changed (no new state, no blink due, no menu, no message) the panel is not drawn: its pixels, alone
 * on the layer, are copied within it to the new place, what is left of the old one is cleared, and only the
 * rectangle around both places is written to the shown buffer, the HUD's rectangle composed as ever. osk_draw
 * moves by whole screen px, so the result is a whole drawing's, bit for bit, on any mode. Any other change, the
 * caret's blink during a move too, is a whole drawing at the new place. Not measured on the board.
 *
 * A title's message and error dialogs (kinds 3 and 4; sdk/PROPOSAL-ime-dialog-channel.md Amendment 2):
 * drawn the same way, in the keyboard's place. The loop hands the dialog host's state over with
 * hud_live_msg_set() (a copy of struct dlg_host and the "<title> · message" / "<title> · error" line
 * under the same mutex, a generation count of its own; a closed one handed over while none is shown
 * is no news). The thread draws it with launcher/msg_draw.h (the UI track's), under the Home menu
 * (DESIGN.md "Message dialog": the dialog belongs to the title and sits under the menu); only one of
 * the keyboard and the message is ever up (dialog_host.h: one dialog at a time). The HUD is hidden
 * under it as under the keyboard (both are the title's dialog in the system's modal layer).
 *
 * A title's save data dialog (kind 5; the proposal's Amendment 2, 6A, 7A): drawn in the message's
 * place (one dialog at a time), handed over the same way (hud_live_msg_set: the host's state with
 * "<title> · saved data"), drawn with launcher/save_draw.h (the UI track's), under the Home menu,
 * the HUD hidden under it. The saves' details (launcher/save_list.h, read by the loop when the
 * request opens, never by this thread: up to SAVEL_INFOS_MAX records (257: 256 names and the new item row) of 1344 bytes
 * (struct save_info), about 337 KiB) are handed over once per request with hud_live_save_infos(): copied into this struct's
 * sinfo_in under the mutex with a generation of their own, and into the thread's copy (sinfo) when
 * the thread takes that generation; a focus change or a bar's move hands the host's state alone.
 * The same request handed again (dialog_show after the layer was set up anew) is no news unless the
 * layer was reset since. The details live in three static buffers of SAVEL_INFOS_MAX
 * struct save_info (1344 bytes each: about 337 KiB a buffer, about 1 MiB in all): the launcher's
 * g_open.save_infos (launcher.c, read by the loop), this struct's sinfo_in and sinfo (g_hud); held
 * for as long as the launcher runs, under a title too (static, never freed).
 * The list's scroll (save_view.top) is the thread's, kept between drawings of one request, across a
 * layer reset too (back from Home: hud_live_reset_menu keeps it), and set to 0 when the request
 * drawn is another one, or by hud_live_save_forget (a new title: its requests count from the
 * start again).
 *
 * The system's notification banner (sdk/PROPOSAL-notifications.md step 4, option 5A): drawn in the same layer by this
 * thread, the plane's one writer, never by the loop. The loop keeps the store's rules (launcher/notify.h: the queue, the
 * Display Time, the quiet types of a title on the screen) and lays the banner out once per change (notif_draw.h
 * nb_layout, apart from the HUD's rectangle at the HUD's corner); it hands the box over with hud_live_nb_set() (a copy
 * under the same mutex with a generation of its own: the box, a title's icon, the entry's id, its first pop-up's time
 * and its end). A title's own notification carries its icon's pixels with it (notif_draw8.h struct nb8_icon: the
 * launcher's 64 px scaled Storage card, copied out of the atlas's CPU copy by the loop once per hand-over,
 * launcher/notif_live.h), so this thread never reads the launcher's atlas nor GPU memory. The icon's buffers are
 * static: nb_icon_in and nb_icon here and the loop's nb_title.icon, NB8_ICON_MAX square (64 KiB each, 192 KiB in all;
 * 16 KiB of each written at 1080 lines), held for as long as the launcher runs, under a title too.
 * At the thread's next turn the box is drawn once into a picture of its own (launcher/notif_draw8.h nb8_render, the
 * card and its shadow on the CPU), and the time moves it: nb_motion's alpha and slide at each turn, a turn per vblank
 * period while it moves (in, 200 ms; out, the last 160 ms), none while it stands; at its end the thread takes it away
 * itself (the loop's notif_turn hands the next one). Its place in the layer, bottom to top: the keyboard or the
 * message, the banner, the Home menu (the banner is the system's, over the title's dialog; the menu, the system's
 * modal layer, veils it as it veils the HUD); the HUD composed under the whole layer, apart from the banner by its
 * place. When nothing else is on the layer, a change of the banner clears and writes only the rectangle around its old
 * and new places (no whole-screen write; the loading bar and the HUD's rectangle untouched); with the menu, the keyboard
 * or a message up it is part of their whole drawing. hud_live_nb_drawn() is the id of the entry last drawn with
 * alpha > 0 (an atomic the loop may read; 0 none). Controls (shell/notif_live_test; in nb_ctl8): HUD_LIVE_CTL_NB_OVER_MENU (the
 * banner drawn over the menu), HUD_LIVE_CTL_NB_UNDER_DLG (the banner drawn under the keyboard and the message),
 * HUD_LIVE_CTL_NB_STAYS (the banner not taken away at its end), HUD_LIVE_CTL_NB_WHOLE (a banner's change alone writes
 * the whole screen), HUD_LIVE_CTL_NB_EVERY (the banner drawn again at every turn, not once per vblank period),
 * HUD_LIVE_CTL_MU_LOCK (the turn waits for the hand-overs' mutex). Since step 4 every hand-over (the menu, the keyboard,
 * the message, the saves' details, the banner) is taken with pthread_mutex_trylock: a busy mutex (the loop copying)
 * leaves it for the next turn, 1 ms later, and the turn goes on with the thread's own copies (mu_busy counts them).
 *
 * hud_live_step() is one turn of the thread at a given time, into a given rectangle, with no
 * display: hud_test runs it on a scripted ring. Controls (hud_test): HUD_LIVE_CTL_NO_IDLE (no
 * redraw without a new record: the late state would stand still), HUD_LIVE_CTL_PANEL_ONLY (only
 * the panel copied: a larger level's pixels left on the screen), HUD_LIVE_CTL_HUD_RAW (the HUD's
 * rectangle copied over the menu with no composition: a hole in the veil), HUD_LIVE_CTL_MENU_ONCE
 * (the layer not written when the menu closes: the veil left over the title), HUD_LIVE_CTL_MENU_UNDER
 * (the menu drawn first, the keyboard over it), HUD_LIVE_CTL_HUD_KEPT (the HUD composed under the
 * keyboard; the message too), HUD_LIVE_CTL_NO_BLINK (the keyboard's returned time
 * not kept: the caret stands still), HUD_LIVE_CTL_MSG_OVER_MENU (the message drawn over the menu),
 * HUD_LIVE_CTL_SAVE_OVER_MENU (the save data dialog drawn over the menu), HUD_LIVE_CTL_SCROLL_RESET
 * (the list's scroll dropped at a layer reset: back from Home the list from its top); HUD_LIVE_CTL_HUD_KEPT and
 * HUD_LIVE_CTL_MENU_ONCE hold for the save data dialog as for the message.
 *
 * The machine's readings (launcher/hud.h struct hud_machine; data only, the drawing is the next step).
 * The launcher hands their sources over once per title with hud_live_machine(), before
 * hud_live_start (the thread not running, so no lock): the AMD card's hwmon temp1_input path
 * (system/libs/gpu_clock.h gclk_find_temp, copied; "" none), the launcher's struct gclk and the mutex
 * its watcher thread holds while gpu-clock-set runs, and this boot's WGP masks (system/libs/wgp_map.h
 * wgpm_state now, NULL when not known), counted there once into CUs (WGPM_CU_PER_WGP per WGP: they
 * do not change until the next boot). While the HUD is on, a turn reads the rest at most once a
 * second of its `now` (the watcher's own pace, gclk_watch): the temperature by open / read / close of
 * the path (a failed read: not known), the clock (gclk applied, known only when managed and > 0) and
 * the limit (gclk latched) copied under pthread_mutex_trylock, then the user's limit read from its file
 * (gclk_limit_load, the folder copied at the hand-over; managed clocks only): the author's rule of 2026-11-17 (the
 * HUD only reads and never costs the title, never waits), so a busy mutex keeps the last copy until
 * the next second (launcher.c gcr_facts_refresh's way). A new reading is drawn with the next drawing
 * (a new record or the once-per-vblank idle redraw): it forces none. Controls (hud_test):
 * HUD_LIVE_CTL_MACH_EVERY (read at every turn), HUD_LIVE_CTL_TEMP_KEPT (a failed temperature read
 * keeps the last value), HUD_LIVE_CTL_CLK_LOCK (pthread_mutex_lock: the turn waits for the watcher),
 * HUD_LIVE_CTL_CLK_DROP (a busy mutex drops the clock to not known), HUD_LIVE_CTL_CLK_UNMANAGED (the
 * clock shown with no setter), HUD_LIVE_CTL_NO_LIMITED (the limit not copied), HUD_LIVE_CTL_CUS_WGPS
 * (the WGPs counted as the CUs), HUD_LIVE_CTL_LIMIT_FIXED (the user's limit read as 85 whatever its file),
 * HUD_LIVE_CTL_OPA_LATE (a change of the opacity, the size or the corner alone not drawn until the next record),
 * HUD_LIVE_CTL_NO_MOVE (a new corner drawn in the old rectangle), HUD_LIVE_CTL_OSK_TRAIL (the layer not cleared
 * before a drawing or after a copy: a moved keyboard leaves its old place behind), HUD_LIVE_CTL_OSK_FIXED (the
 * keyboard's place not taken), HUD_LIVE_CTL_OSK_EVERY (the same place handed again drawn again),
 * HUD_LIVE_CTL_OSK_REDRAW (a move is a whole drawing), HUD_LIVE_CTL_OSK_WHOLE (a move writes the whole screen),
 * HUD_LIVE_CTL_OSK_ORDER (the rows copied from the top whatever the direction), HUD_LIVE_CTL_OSK_STALE (a move
 * copies the panel though a blink is due or its state changed too).
 */
#ifndef ARIEL_LAUNCHER_HUD_LIVE_H
#define ARIEL_LAUNCHER_HUD_LIVE_H
/* needs _GNU_SOURCE before the first system header (sched_getaffinity, pthread_setaffinity_np) */

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sched.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include <pthread.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "../../system/libs/frame_ring.h"
#include "../../system/libs/gpu_clock.h"   /* struct gclk: the clock's state the HUD copies */
#include "home_menu_draw.h"
#include "launch.h"
#include "osk_draw.h"
#include "msg_draw.h"
#include "save_draw.h"
#include "hud_draw.h"
#include "notif_draw8.h"        /* the notification banner on the CPU (step 4) */

#define HUD_TITLE_CPUS  0x1FFFull       /* a PS5 title's CPUs, 0..12 (system/libs/pthread_thread.c
                                         * CPUMASK_AVAILABLE; research/III-libkernel-spec.md) */
#define HUD_LIVE_NICE   10
#define HUD_LIVE_PERIOD 16666667ull     /* the redraw period before the ring gives the mode's: 60 Hz */
#define HUD_LIVE_DEFAULT HUD_TIMES      /* on by default while Ariel is in development, FPS + frame time
                                         * (sdk/PROPOSAL-frame-telemetry.md 5, the author's change) */
#define HUD_MACH_PERIOD_NS 1000000000ull /* the machine read at most once a second (gclk_watch's pace) */

enum { HUD_LIVE_CTL_NO_IDLE = 1u << 0, HUD_LIVE_CTL_PANEL_ONLY = 1u << 1, HUD_LIVE_CTL_HUD_RAW = 1u << 2,
       HUD_LIVE_CTL_MENU_ONCE = 1u << 3, HUD_LIVE_CTL_EARLY = 1u << 4, HUD_LIVE_CTL_LOAD_KEPT = 1u << 5,
       HUD_LIVE_CTL_MENU_UNDER = 1u << 6, HUD_LIVE_CTL_NO_BLINK = 1u << 7,
       HUD_LIVE_CTL_HUD_KEPT = 1u << 8, HUD_LIVE_CTL_MSG_OVER_MENU = 1u << 9,
       HUD_LIVE_CTL_SAVE_OVER_MENU = 1u << 10, HUD_LIVE_CTL_SCROLL_RESET = 1u << 11,
       HUD_LIVE_CTL_MACH_EVERY = 1u << 12, HUD_LIVE_CTL_TEMP_KEPT = 1u << 13, HUD_LIVE_CTL_CLK_LOCK = 1u << 14,
       HUD_LIVE_CTL_CLK_DROP = 1u << 15, HUD_LIVE_CTL_CLK_UNMANAGED = 1u << 16, HUD_LIVE_CTL_NO_LIMITED = 1u << 17,
       HUD_LIVE_CTL_CUS_WGPS = 1u << 18, HUD_LIVE_CTL_LIMIT_FIXED = 1u << 19, HUD_LIVE_CTL_OPA_LATE = 1u << 20,
       HUD_LIVE_CTL_NO_MOVE = 1u << 21, HUD_LIVE_CTL_OSK_TRAIL = 1u << 22, HUD_LIVE_CTL_OSK_FIXED = 1u << 23,
       HUD_LIVE_CTL_OSK_EVERY = 1u << 24, HUD_LIVE_CTL_OSK_REDRAW = 1u << 25, HUD_LIVE_CTL_OSK_WHOLE = 1u << 26,
       HUD_LIVE_CTL_OSK_ORDER = 1u << 27, HUD_LIVE_CTL_OSK_STALE = 1u << 28 };
/* the banner's controls, in nb_ctl8 (shell/notif_live_test; 0 in the launcher) */
enum { HUD_LIVE_CTL_NB_OVER_MENU = 1u << 0, HUD_LIVE_CTL_NB_UNDER_DLG = 1u << 1, HUD_LIVE_CTL_NB_STAYS = 1u << 2,
       HUD_LIVE_CTL_NB_WHOLE = 1u << 3, HUD_LIVE_CTL_NB_EVERY = 1u << 4, HUD_LIVE_CTL_MU_LOCK = 1u << 5 };
enum { HUD_OSK_FROM_MAX = 192, HUD_OSK_ENTER_MAX = 32 };       /* the dialogs' first line and the Done label, bytes with the NUL */

struct hud_live {
	struct ariel_frame_ring *ring;  /* the title's block; the level in ring->hud */
	uint32_t *dst;                  /* the HUD's rectangle in the shown buffer (hud_box) */
	unsigned pitch;                 /* dst's pitch in pixels */
	unsigned ctl;
	/* the thread */
	pthread_t thr;
	bool thr_on, niced;
	int stop;                       /* atomic */
	uint64_t cpus;                  /* the CPUs it was pinned to (0: not pinned) */
	/* the step's state */
	uint64_t last_w, drawn_at;
	unsigned shown;                 /* the level on the screen (HUD_OFF: the rectangle transparent) */
	unsigned shown_opa;             /* the opacity on the screen, percent (0: none drawn yet) */
	unsigned shown_size, shown_corner;      /* the size (percent) and the corner on the screen (as drawn last) */
	unsigned moves;                 /* the rectangle moved to another corner (the old one written back from the layer) */
	unsigned draws;
	struct hud_canvas cv;           /* cv.cv.font: the HUD's table (font/hud.afn) */
	struct ariel_frame_rec rec[ARIEL_FRAME_RING_N];
	uint32_t img[HUD_H * HUD_W];
	/* the Home menu's layer (scr NULL: none) */
	uint32_t *scr;                  /* the whole shown buffer, scr_w x scr_h, scr_pitch pixels a row */
	unsigned scr_w, scr_h, scr_pitch;
	unsigned hud_x, hud_y;          /* the HUD's rectangle in it (dst = scr + hud_y * pitch + hud_x), at the status
	                                 * page's corner (hud_draw.h hud_box) */
	uint32_t *layer;                /* scr_w x scr_h, system memory: the menu as last drawn */
	const struct ui_font *ui_font;  /* the launcher's atlas (the menu's text) */
	const struct ui_theme *theme;
	pthread_mutex_t mu;             /* guards menu_in, menu_gen, the keyboard's _in, osk_gen, the
	                                 * message's _in, msg_gen, the saves' sinfo_*_in, sinfo_gen and the banner's nb_*_in, nb_gen */
	bool mu_made;
	struct home_menu menu_in;       /* the loop's latest state */
	unsigned menu_gen;
	struct home_menu menu;          /* the thread's copy, the one drawn */
	unsigned menu_seen;             /* menu_gen when it was taken */
	unsigned menu_drawn;            /* atomic: menu_seen as last written to the layer (hud_live_menu_drawn) */
	uint64_t menu_due;              /* a running transition's next drawing (0: none) */
	bool layer_on;                  /* the layer holds pixels: the HUD is composed under it */
	unsigned menu_draws;            /* the layer's drawings (the menu, the keyboard or both) */
	/* a title's text field: the on-screen keyboard under the menu (hud_live_osk_set) */
	struct osk osk_in, osk;         /* the loop's latest state; the thread's copy, the one drawn */
	enum oskd_form form_in, form;   /* the text field or the keys alone (osk_draw.h) */
	char enter_in[HUD_OSK_ENTER_MAX], enter[HUD_OSK_ENTER_MAX];     /* the Done label; "": "Done" */
	uint64_t since_in, since;       /* the caret blink's phase origin */
	int osk_dx_in, osk_dy_in, osk_dx, osk_dy;       /* the panel's place (osk_draw.h struct osk_view) */
	unsigned osk_gen, osk_seen;
	uint64_t osk_due;               /* the caret's next blink (0: none) */
	unsigned osk_draws;             /* its whole drawings */
	unsigned osk_slides;            /* its moves by a copy */
	struct oskd_rect slid;          /* this turn's move: the rectangle around both places (w 0: none) */
	/* a title's message, error or save data dialog: the dialog host's state, in the keyboard's place
	 * (hud_live_msg_set) */
	struct dlg_host msg_in, msg;    /* the loop's latest state; the thread's copy, the one drawn */
	char mfrom_in[HUD_OSK_FROM_MAX], mfrom[HUD_OSK_FROM_MAX];       /* "<title> · message" / "· error" / "· saved data" */
	unsigned msg_gen, msg_seen;
	unsigned msg_draws;
	/* the save data dialog's details (hud_live_save_infos), once per request: the loop's, the thread's */
	struct save_info sinfo_in[SAVEL_INFOS_MAX], sinfo[SAVEL_INFOS_MAX];
	unsigned sinfo_n_in, sinfo_n;   /* the records held */
	uint32_t sinfo_req_in, sinfo_req;       /* the request they belong to (0: none) */
	unsigned sinfo_gen, sinfo_seen;
	int save_top;                   /* the list's scroll (save_draw.h's view), the thread's */
	uint32_t save_top_req;          /* the request it belongs to (0: none) */
	unsigned save_draws;
	/* the notification banner (hud_live_nb_set): the loop's box, the thread's copy, its picture and its place drawn */
	struct nb_box nb_in, nb;
	struct nb8_icon nb_icon_in, nb_icon;    /* a title's icon handed with the box (px 0: none), the thread's copy */
	bool nb_up_in, nb_up;           /* a pop-up handed (false: none) */
	uint32_t nb_id_in, nb_id;       /* its entry's id (launcher/notify.h) */
	uint64_t nb_t0_in, nb_t0, nb_end_in, nb_end;    /* its first pop-up and its end (CLOCK_MONOTONIC ns) */
	unsigned nb_gen, nb_seen;
	unsigned nb_ctl8;               /* the banner's controls (HUD_LIVE_CTL_NB_*) */
	uint32_t nb_pic[NB8_PIC_W * NB8_PIC_H];         /* the box drawn whole (nb8_render), the thread's */
	int nb_pw, nb_ph;               /* its size (0: none) */
	unsigned nb_a, nb_dx_abs;       /* alpha (0..2048) and slide (|dx|) on the layer now; nb_a 0: not on it */
	int nb_dx;
	int nb_rect[4];                 /* its rectangle on the layer (x0, y0, x1, y1; empty: none) */
	uint64_t nb_at;                 /* its last drawing (the motion's pace) */
	uint32_t nb_drawn;              /* atomic: the id last drawn with alpha > 0 (hud_live_nb_drawn) */
	unsigned nb_pics, nb_draws;     /* pictures made, drawings on the layer */
	unsigned mu_busy;               /* turns that found the hand-overs' mutex busy (taken at the next turn) */
	uint64_t menu_max_ns;           /* the longest turn that drew and wrote the layer (CLOCK_MONOTONIC) */
	uint32_t comp[HUD_H * HUD_W];   /* the HUD's rectangle composed under the layer */
	/* the launch screen's loading bar (hud_live_loading; load_on false: none) */
	bool load_on;
	uint32_t *load_px;              /* the bar's top-left in the shown buffer */
	unsigned load_pitch, load_w, load_h, load_seg;
	uint32_t load_col;              /* the segment, premultiplied ARGB8888 */
	uint64_t load_t0, load_at;      /* its first drawing (the sweep's start), its last */
	unsigned load_draws;
	bool load_cleared;              /* taken away at the title's first picture */
	/* the machine's readings (hud_live_machine): their sources, the thread's copy, its counts */
	char temp_path[PATH_MAX];       /* hwmon temp1_input ("": none) */
	pthread_mutex_t *clk_mu;        /* the launcher's g_gclk_mu (NULL: no clock) */
	const struct gclk *clk;         /* the launcher's g_gclk, read only under clk_mu */
	char limit_dir[PATH_MAX];       /* clk's data_dir, copied at the hand-over: the user's limit file's folder */
	struct hud_machine mach;        /* the last readings, put into every model built */
	uint64_t mach_at;               /* the last read's `now` */
	bool mach_once;                 /* read at least once since the hand-over */
	unsigned mach_reads, clk_busy;  /* reads; of them, the clock's mutex found busy (the last copy kept) */
};

/* The CUs in this boot's WGP masks (wgp_map.h now: nsa masks, bit w of a mask = WGP w of that SA
 * runs, wgps bits each), cu_per_wgp a WGP (WGPM_CU_PER_WGP). */
static inline unsigned hud_cus_count(const uint8_t *masks, unsigned nsa, unsigned wgps, unsigned cu_per_wgp)
{
	unsigned n = 0;
	for (unsigned sa = 0; sa < nsa; sa++)
		for (unsigned w = 0; w < wgps && w < 8u; w++)
			n += masks[sa] >> w & 1u;
	return n * cu_per_wgp;
}

/* The machine's sources for one title (see the header), with the thread stopped: temp_path copied
 * (NULL or "": none), clk_mu / clk the launcher's (NULL: no clock), masks this boot's WGP masks
 * (NULL: not known). The readings start not known; the first turn with the HUD on reads them. */
static inline void hud_live_machine(struct hud_live *h, const char *temp_path, pthread_mutex_t *clk_mu,
                                    const struct gclk *clk, const uint8_t *masks, unsigned nsa, unsigned wgps,
                                    unsigned cu_per_wgp)
{
	snprintf(h->temp_path, sizeof h->temp_path, "%s", temp_path ? temp_path : "");
	h->clk_mu = clk && clk_mu ? clk_mu : NULL;
	h->clk = h->clk_mu ? clk : NULL;
	h->limit_dir[0] = 0;
	if (h->clk) {
		const size_t n = strnlen(h->clk->data_dir, sizeof h->limit_dir - 1u);
		memcpy(h->limit_dir, h->clk->data_dir, n);
		h->limit_dir[n] = 0;
	}
	memset(&h->mach, 0, sizeof h->mach);
	h->mach.cus_known = masks != NULL;
	if (masks)              /* control: the WGPs counted as the CUs */
		h->mach.cus = hud_cus_count(masks, nsa, wgps, (h->ctl & HUD_LIVE_CTL_CUS_WGPS) ? 1u : cu_per_wgp);
	h->mach_at = 0;
	h->mach_once = false;
	h->mach_reads = h->clk_busy = 0;
}

/* The temperature in path (hwmon temp1_input: m°C, one decimal line): true and *mc when read. */
static inline bool hud_read_mc(const char *path, int *mc)
{
	char buf[32], *end;
	if (!path[0])
		return false;
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	const ssize_t n = read(fd, buf, sizeof buf - 1u);
	close(fd);
	if (n <= 0)
		return false;
	buf[n] = 0;
	errno = 0;
	const long v = strtol(buf, &end, 10);
	if (end == buf || errno || (*end && *end != '\n') || v < -273000 || v > 1000000)
		return false;
	*mc = (int)v;
	return true;
}

/* The machine at `now`: at most once a second (see the header), never waiting. */
static inline void hud_live_machine_read(struct hud_live *h, uint64_t now)
{
	if (h->mach_once && now - h->mach_at < HUD_MACH_PERIOD_NS && !(h->ctl & HUD_LIVE_CTL_MACH_EVERY))
		return;
	h->mach_once = true;
	h->mach_at = now;
	h->mach_reads++;
	int mc;
	if (hud_read_mc(h->temp_path, &mc)) {
		h->mach.temp_known = true;
		h->mach.temp_mc = mc;
	} else if (!(h->ctl & HUD_LIVE_CTL_TEMP_KEPT)) {        /* control: the last value kept */
		h->mach.temp_known = false;
	}
	if (!h->clk_mu)
		return;
	/* control: the turn waits for the watcher's setter */
	const int busy = (h->ctl & HUD_LIVE_CTL_CLK_LOCK) ? pthread_mutex_lock(h->clk_mu) : pthread_mutex_trylock(h->clk_mu);
	if (busy) {
		h->clk_busy++;
		if (h->ctl & HUD_LIVE_CTL_CLK_DROP)     /* control: the last copy dropped */
			h->mach.clock_known = h->mach.limited = false;
		return;
	}
	const bool managed = h->clk->managed;
	const int applied = h->clk->applied;
	const bool latched = h->clk->latched;
	pthread_mutex_unlock(h->clk_mu);
	h->mach.clock_known = (managed || (h->ctl & HUD_LIVE_CTL_CLK_UNMANAGED)) && applied > 0;
	h->mach.clock_mhz = h->mach.clock_known ? applied : 0;
	h->mach.limited = managed && latched && !(h->ctl & HUD_LIVE_CTL_NO_LIMITED);
	/* the user's limit (gpu_clock.h gclk_limit_load: the file the watcher reads each second, 85 when
	 * missing or refused), outside the mutex: the folder was copied at the hand-over */
	char why[PATH_MAX + 96];
	int limit = GCLK_HOT_MC / 1000;
	h->mach.limit_known = managed && h->limit_dir[0];
	if (h->mach.limit_known && !(h->ctl & HUD_LIVE_CTL_LIMIT_FIXED))  /* control: 85 whatever the file says */
		gclk_limit_load(h->limit_dir, &limit, why, sizeof why);
	h->mach.limit_c = h->mach.limit_known ? limit : 0;
}

/* The CPUs of this process outside a title's mask (the system's, as on the PS5), as a mask; the
 * calling thread pinned to them. 0: none, not pinned. */
static inline uint64_t hud_pin_system(void)
{
	cpu_set_t all, sys;
	if (sched_getaffinity(0, sizeof all, &all))
		return 0;
	CPU_ZERO(&sys);
	uint64_t mask = 0;
	for (int i = 0; i < 64; i++)
		if (CPU_ISSET(i, &all) && !(HUD_TITLE_CPUS >> i & 1)) {
			CPU_SET(i, &sys);
			mask |= 1ull << i;
		}
	if (!mask || pthread_setaffinity_np(pthread_self(), sizeof sys, &sys))
		return 0;
	return mask;
}

/* Ready for a title: nothing on the screen yet (the plane is turned on transparent by the caller).
 * The HUD alone; hud_live_reset_menu() adds the menu's layer. */
static inline void hud_live_reset(struct hud_live *h, struct ariel_frame_ring *ring, uint32_t *dst, unsigned pitch)
{
	h->ring = ring;
	h->dst = dst;
	h->pitch = pitch;
	h->last_w = h->drawn_at = 0;
	h->shown = HUD_OFF;
	h->shown_opa = h->shown_size = 0;
	h->shown_corner = HUD_NCORNERS;
	h->moves = 0;
	h->draws = 0;
	h->cv.panel_w = h->cv.panel_h = 0;      /* the kept panel drawn again */
	h->scr = NULL;
	h->layer_on = false;
	h->menu_due = h->osk_due = 0;
	h->osk_in.on = h->osk.on = false;
	h->osk_dx_in = h->osk_dy_in = h->osk_dx = h->osk_dy = 0;
	h->osk_draws = h->osk_slides = 0;
	h->slid.w = 0;
	h->msg_in.up = h->msg.up = false;
	h->msg_draws = 0;
	h->sinfo_req_in = h->sinfo_req = 0;
	h->sinfo_n_in = h->sinfo_n = 0;
	if (h->ctl & HUD_LIVE_CTL_SCROLL_RESET)         /* control: the scroll dropped here */
		h->save_top = 0, h->save_top_req = 0;
	/* save_top, save_top_req kept: the same request after the reset keeps its scroll (hud_live_save_forget) */
	h->save_draws = 0;
	h->menu_draws = 0;
	h->menu_max_ns = 0;
	h->load_on = h->load_cleared = false;
	h->load_t0 = h->load_at = 0;
	h->load_draws = 0;
	h->nb_up_in = h->nb_up = false;
	h->nb_icon_in.px = h->nb_icon.px = 0;
	h->nb_pw = h->nb_ph = 0;
	h->nb_a = 0;
	h->nb_dx = 0;
	memset(h->nb_rect, 0, sizeof h->nb_rect);
	h->nb_at = 0;
	h->nb_pics = h->nb_draws = 0;
	h->mu_busy = 0;
	__atomic_store_n(&h->nb_drawn, 0u, __ATOMIC_RELEASE);
}

/* The launch screen's loading bar (launcher/home.h launch_bar, launch_seg): a w x hgt box at px (pitch pixels a row) in
 * the shown buffer, over the bar's track on the primary plane; the segment, seg pixels wide in colour argb
 * (premultiplied), sweeps it once every LAUNCH_SWEEP_MS, the rest of the box transparent. Drawn once per vblank
 * period from the turn the title's block is set up (a title that reports no frames gets none: nothing would take it
 * away) until its first frame record, the title's first picture, when the box is written transparent once. Not
 * while the Home menu's layer holds pixels (the menu's writing of the layer covers the box). After a reset. */
static inline void hud_live_loading(struct hud_live *h, uint32_t *px, unsigned pitch, unsigned w, unsigned hgt,
                                    unsigned seg, uint32_t argb)
{
	h->load_px = px;
	h->load_pitch = pitch;
	h->load_w = w;
	h->load_h = hgt;
	h->load_seg = seg;
	h->load_col = argb;
	h->load_on = px && w && hgt;
}

/* The bar's box at `now` (clear: all transparent). */
static inline void hud_live_load_write(struct hud_live *h, uint64_t now, bool clear)
{
	int x0 = 0, x1 = 0;
	if (!clear)
		launch_seg(h->load_w, h->load_seg, (now - h->load_t0) / 1000000ull, &x0, &x1);
	for (unsigned y = 0; y < h->load_h; y++) {
		uint32_t *row = h->load_px + (size_t)y * h->load_pitch;
		for (unsigned x = 0; x < h->load_w; x++)
			row[x] = (int)x >= x0 && (int)x < x1 ? h->load_col : 0u;
	}
}

/* The same with the Home menu's layer: scr the whole shown buffer (w x hgt, pitch pixels a row),
 * the HUD's rectangle in it at the status page's corner (hud_box; moved at a turn when the corner changes), layer
 * a w x hgt system-memory buffer the caller owns, the menu in `closed` (its view HM_CLOSED). false: the mutex could
 * not be made, or the screen is too small for the rectangle (the HUD alone then, the caller's rectangle). */
static inline bool hud_live_reset_menu(struct hud_live *h, struct ariel_frame_ring *ring, uint32_t *scr, unsigned w,
                                       unsigned hgt, unsigned pitch, uint32_t *layer, const struct home_menu *closed)
{
	unsigned x = 0, y = 0;
	const bool fits = hud_box(hudset_use(HUDSET_POSITION, __atomic_load_n(&ring->hud_corner, __ATOMIC_ACQUIRE)), w,
	                          hgt, &x, &y);
	hud_live_reset(h, ring, scr + (size_t)y * pitch + x, pitch);
	if (!h->mu_made)
		h->mu_made = !pthread_mutex_init(&h->mu, NULL);
	if (!h->mu_made || !layer || !fits)
		return false;
	h->scr = scr;
	h->scr_w = w;
	h->scr_h = hgt;
	h->scr_pitch = pitch;
	h->hud_x = x;
	h->hud_y = y;
	h->layer = layer;
	h->menu_in = h->menu = *closed;
	h->menu_gen = h->menu_seen = h->menu_drawn = 0;
	h->osk_gen = h->osk_seen = 0;   /* the keyboard closed: the loop hands its state over again */
	h->msg_gen = h->msg_seen = 0;   /* the message too */
	h->sinfo_gen = h->sinfo_seen = 0;       /* and the saves' details (sinfo_req_in 0: handed again) */
	h->nb_gen = h->nb_seen = 0;     /* and the banner (the loop hands it again) */
	return true;
}

/* The loop's side: the keyboard's new state (k; k->on false: closed) with its view, drawn by the
 * thread at its next turn: form OSKD_FIELD (libSceImeDialog) or OSKD_PANEL (libSceIme), enter
 * the Done key's label (NULL: "Done"), since the caret blink's phase origin (CLOCK_MONOTONIC ns), dx and dy
 * the panel's place from the form's default (grid px, osk_move_place). */
static inline void hud_live_osk_set(struct hud_live *h, const struct osk *k, enum oskd_form form, const char *enter,
                                    uint64_t since, int dx, int dy)
{
	if (!h->scr)
		return;
	pthread_mutex_lock(&h->mu);
	h->osk_in = *k;
	h->form_in = form;
	snprintf(h->enter_in, sizeof h->enter_in, "%s", enter ? enter : "");
	h->since_in = since;
	h->osk_dx_in = dx;
	h->osk_dy_in = dy;
	h->osk_gen++;
	pthread_mutex_unlock(&h->mu);
}

/* The loop's side: the open keyboard at a new place, nothing else of it changed; the same place, or no
 * keyboard up: no news. */
static inline void hud_live_osk_move(struct hud_live *h, int dx, int dy)
{
	if (!h->scr)
		return;
	pthread_mutex_lock(&h->mu);
	if (h->osk_in.on) {
		h->osk_dx_in = dx;
		h->osk_dy_in = dy;
		h->osk_gen += (h->ctl & HUD_LIVE_CTL_OSK_EVERY) != 0;
	}
	pthread_mutex_unlock(&h->mu);
}

/* a dialog of the message's place is up: a message or error dialog (kinds 3, 4) or a save data
 * dialog (kind 5) */
static inline bool hud_live_dlg_up(const struct dlg_host *d)
{
	return dlg_host_message(d) || dlg_host_save(d);
}

/* The loop's side: the message, error or save data dialog's new state (d: the dialog host;
 * !hud_live_dlg_up(d): closed), drawn by the thread at its next turn under the menu: from "<title> ·
 * message", "<title> · error" or "<title> · saved data" (UTF-8, cut to HUD_OSK_FROM_MAX - 1 bytes;
 * NULL: the drawing's own word). A closed state handed over while the last one handed was closed
 * too is no news (no generation, no drawing). A save data dialog's details: hud_live_save_infos,
 * before its first state. */
static inline void hud_live_msg_set(struct hud_live *h, const struct dlg_host *d, const char *from)
{
	if (!h->scr)
		return;
	pthread_mutex_lock(&h->mu);
	if (hud_live_dlg_up(d) || hud_live_dlg_up(&h->msg_in)) {
		h->msg_in = *d;
		snprintf(h->mfrom_in, sizeof h->mfrom_in, "%s", from ? from : "");
		h->msg_gen++;
	}
	pthread_mutex_unlock(&h->mu);
}

/* A new title (its dialog page fresh: its requests count from the start again): the list's scroll
 * forgotten. With the thread stopped (before hud_live_start). */
static inline void hud_live_save_forget(struct hud_live *h)
{
	h->save_top = 0;
	h->save_top_req = 0;
}

/* The loop's side: the save data dialog's details for request `req` (infos: n records, save_list_load's,
 * n at most SAVEL_INFOS_MAX), once per request: copied under the mutex, a generation of their
 * own; the same request handed again is no news (no copy) until the layer is set up anew
 * (hud_live_reset_menu). Handed before the request's first state (hud_live_msg_set), so the thread
 * never draws a request with another's details. */
static inline void hud_live_save_infos(struct hud_live *h, const struct save_info *infos, unsigned n, uint32_t req)
{
	if (!h->scr)
		return;
	if (n > SAVEL_INFOS_MAX)
		n = SAVEL_INFOS_MAX;
	pthread_mutex_lock(&h->mu);
	if (h->sinfo_req_in != req || !req) {
		memcpy(h->sinfo_in, infos, (size_t)n * sizeof *infos);
		h->sinfo_n_in = n;
		h->sinfo_req_in = req;
		h->sinfo_gen++;
	}
	pthread_mutex_unlock(&h->mu);
}

/* The loop's side: the menu's new state, drawn by the thread at its next turn. */
static inline void hud_live_menu_set(struct hud_live *h, const struct home_menu *m)
{
	if (!h->scr)
		return;
	pthread_mutex_lock(&h->mu);
	h->menu_in = *m;
	h->menu_gen++;
	pthread_mutex_unlock(&h->mu);
}

/* The loop's side: the number of the state last handed over (menu_gen changes on this side only), and of the last one the
 * thread wrote to the screen. */
static inline unsigned hud_live_menu_handed(const struct hud_live *h) { return h->menu_gen; }
static inline unsigned hud_live_menu_drawn(struct hud_live *h) { return __atomic_load_n(&h->menu_drawn, __ATOMIC_ACQUIRE); }

/* The loop's side: the banner's new box (b NULL: none up), a title's icon (ic NULL or ic->px 0: none), the store's entry id, its first pop-up t_in and its end
 * (CLOCK_MONOTONIC ns), drawn by the thread at its next turn; the box is copied. */
static inline void hud_live_nb_set(struct hud_live *h, const struct nb_box *b, const struct nb8_icon *ic, uint32_t id,
                                   uint64_t t_in, uint64_t end)
{
	if (!h->scr)
		return;
	const unsigned ipx = b && ic && ic->px <= NB8_ICON_MAX ? ic->px : 0;
	pthread_mutex_lock(&h->mu);
	h->nb_up_in = b != NULL;
	if (b)
		memcpy(&h->nb_in, b, sizeof h->nb_in);
	h->nb_icon_in.px = ipx;         /* its px x px texels only */
	if (ipx)
		memcpy(h->nb_icon_in.rgba, ic->rgba, (size_t)ipx * ipx * 4u);
	h->nb_id_in = b ? id : 0;
	h->nb_t0_in = t_in;
	h->nb_end_in = end;
	h->nb_gen++;
	pthread_mutex_unlock(&h->mu);
}

/* The id of the notification the thread last drew with alpha > 0 (0: none since the reset). */
static inline uint32_t hud_live_nb_drawn(struct hud_live *h)
{
	return __atomic_load_n(&h->nb_drawn, __ATOMIC_ACQUIRE);
}

/* The banner's alpha and slide at now (0: none, or past its end). */
static inline unsigned hud_live_nb_at(const struct hud_live *h, uint64_t now, int *dx)
{
	*dx = 0;
	if (!h->nb_up || !h->nb_pw || (now >= h->nb_end && !(h->nb_ctl8 & HUD_LIVE_CTL_NB_STAYS)))
		return 0;
	const uint64_t age = now > h->nb_t0 ? (now - h->nb_t0) / 1000000ull : 0,
	               left = now < h->nb_end ? (h->nb_end - now) / 1000000ull : (h->nb_ctl8 & HUD_LIVE_CTL_NB_STAYS) ? NB_OUT_MS : 0;
	unsigned a;
	int dy;
	nb_motion(age > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned)age, left > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned)left,
	          false, h->nb.side, ui_grid_h(h->scr_w, h->scr_h), &a, dx, &dy);
	return a;
}

/* The banner over the layer at alpha a, slide dx (its picture blitted over what is drawn), its rectangle kept. */
static inline void hud_live_nb_draw(struct hud_live *h, unsigned a, int dx)
{
	h->nb_a = a;
	h->nb_dx = dx;
	memset(h->nb_rect, 0, sizeof h->nb_rect);
	if (!a)
		return;
	nb8_blit(h->layer, h->scr_w, h->scr_w, h->scr_h, h->nb_pic, h->nb_pw, h->nb_ph, h->nb.sx0, h->nb.sy0, a, dx,
	         h->nb_rect);
	h->nb_draws++;
	__atomic_store_n(&h->nb_drawn, h->nb_id, __ATOMIC_RELEASE);
}

/* A premultiplied ARGB8888 pixel: the menu's over the HUD's, each channel rounded once. */
static inline uint32_t hud_under8(uint32_t menu, uint32_t hud)
{
	const uint32_t ia = 255u - (menu >> 24);
	uint32_t out = 0;
	for (unsigned sh = 0; sh < 32; sh += 8) {
		const uint32_t v = (menu >> sh & 0xffu) + ((hud >> sh & 0xffu) * ia + 127u) / 255u;
		out |= (v > 255u ? 255u : v) << sh;
	}
	return out;
}

/* The HUD's rectangle (img) under the layer, into comp; under the keyboard or a message the layer
 * alone (the author's rule: the HUD hidden under a title's dialog). */
static inline void hud_live_compose(struct hud_live *h)
{
	const bool hide = (h->osk.on || hud_live_dlg_up(&h->msg)) && !(h->ctl & HUD_LIVE_CTL_HUD_KEPT);
	for (unsigned y = 0; y < HUD_H; y++) {
		const uint32_t *l = h->layer + (size_t)(h->hud_y + y) * h->scr_w + h->hud_x;
		const uint32_t *s = h->img + (size_t)y * HUD_W;
		uint32_t *o = h->comp + (size_t)y * HUD_W;
		for (unsigned x = 0; x < HUD_W; x++)
			o[x] = (h->ctl & HUD_LIVE_CTL_HUD_RAW) ? s[x] : hide ? l[x] : hud_under8(l[x], s[x]);
	}
}

/* The keyboard into the layer (canvas c), its next blink kept. */
static inline void hud_live_osk_draw(struct hud_live *h, struct canvas *c, uint64_t now)
{
	const struct osk_view v = { .form = h->form, .enter = h->enter[0] ? h->enter : NULL, .corner = h->cv.cv.font,
	                            .since_ns = h->since, .dx = h->osk_dx, .dy = h->osk_dy };
	cv_text_reset(c);
	const uint64_t again = osk_draw(c, &h->osk, &v, h->theme, now);
	h->osk_due = again && !(h->ctl & HUD_LIVE_CTL_NO_BLINK) ? now + again : 0;
	h->osk_draws++;
}

/* The message, error or save data dialog into the layer (canvas c): each returns 0, nothing moves by
 * itself. A save list's scroll kept for its request (0 for a new one); its details the thread's copy,
 * all zero if they were another request's (never: the loop hands them first). */
static inline void hud_live_msg_draw(struct hud_live *h, struct canvas *c, uint64_t now)
{
	cv_text_reset(c);
	if (dlg_host_save(&h->msg)) {
		if (h->save_top_req != h->msg.cur) {
			h->save_top = 0;
			h->save_top_req = h->msg.cur;
		}
		if (h->sinfo_req != h->msg.cur) {
			memset(h->sinfo, 0, sizeof h->sinfo);
			h->sinfo_n = 0;
			h->sinfo_req = h->msg.cur;
		}
		struct save_view v = { .from = h->mfrom[0] ? h->mfrom : NULL, .top = h->save_top };
		save_draw(c, &h->msg, &v, h->sinfo, h->theme, now);
		h->save_top = v.top;
		h->save_draws++;
	} else {
		const struct msg_view v = { .from = h->mfrom[0] ? h->mfrom : NULL };
		msg_draw(c, &h->msg, &v, h->theme, now);
	}
	h->msg_draws++;
}

/* The keyboard, alone on the layer, from place a to place b (one size, both on the screen): its rows copied in the
 * order an overlap needs, then what b does not cover of a cleared; h->slid the rectangle around both. */
static inline void hud_live_osk_slide(struct hud_live *h, struct oskd_rect a, struct oskd_rect b)
{
	const bool down = b.y > a.y && !(h->ctl & HUD_LIVE_CTL_OSK_ORDER);
	for (int i = 0; i < a.h; i++) {
		const int r = down ? a.h - 1 - i : i;
		memmove(h->layer + (size_t)(b.y + r) * h->scr_w + b.x, h->layer + (size_t)(a.y + r) * h->scr_w + a.x,
		        (size_t)a.w * 4u);
	}
	const int ax1 = a.x + a.w, bx1 = b.x + b.w;
	for (int y = a.y; y < a.y + a.h && !(h->ctl & HUD_LIVE_CTL_OSK_TRAIL); y++) {
		uint32_t *row = h->layer + (size_t)y * h->scr_w;
		const bool in = y >= b.y && y < b.y + b.h;
		const int l = !in || b.x > ax1 ? ax1 : b.x < a.x ? a.x : b.x;           /* a's columns left of b: [a.x, l) */
		const int r = !in || bx1 > ax1 ? ax1 : bx1 < a.x ? a.x : bx1;           /* and right of it: [r, ax1) */
		memset(row + a.x, 0, (size_t)(l - a.x) * 4u);
		memset(row + r, 0, (size_t)(ax1 - r) * 4u);
	}
	const int x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
	h->slid = (struct oskd_rect){ x, y, (ax1 > bx1 ? ax1 : bx1) - x, (a.y > b.y ? a.y : b.y) + a.h - y };
	if (h->ctl & HUD_LIVE_CTL_OSK_WHOLE)
		h->slid = (struct oskd_rect){ 0, 0, (int)h->scr_w, (int)h->scr_h };
	h->osk_slides++;
}

/* The keyboard's rectangle at the place drawn last or taken now, and whether the screen holds all of it. */
static inline bool hud_live_osk_rect(const struct hud_live *h, struct oskd_rect *r)
{
	*r = oskd_rect(h->form, h->scr_w, h->scr_h, h->osk_dx, h->osk_dy);
	return r->x >= 0 && r->y >= 0 && r->x + r->w <= (int)h->scr_w && r->y + r->h <= (int)h->scr_h;
}

/* The layer's part of a turn (the menu, the keyboard and the message): true when the layer was drawn again (and
 * must be written); a keyboard only moved: false, h->slid the rectangle to write. */
static inline bool hud_live_menu_turn(struct hud_live *h, uint64_t now)
{
	if (!h->scr)
		return false;
	bool news = false, moved = false;
	struct oskd_rect from, to;
	const bool whole = hud_live_osk_rect(h, &from);
	h->slid.w = 0;
	/* the hand-overs taken without waiting (the author's rule: the thread never waits): with the loop's copy in progress
	 * (the mutex busy) they are taken at the next turn, 1 ms later, and this turn draws from the thread's own copies.
	 * HUD_LIVE_CTL_MU_LOCK (a control): the turn waits for the mutex. */
	bool nb_new = false, nb_same = false;
	const bool got = !((h->nb_ctl8 & HUD_LIVE_CTL_MU_LOCK) ? pthread_mutex_lock(&h->mu) : pthread_mutex_trylock(&h->mu));
	if (!got)
		h->mu_busy++;
	else {
		if (h->menu_gen != h->menu_seen) {
			h->menu = h->menu_in;
			h->menu_seen = h->menu_gen;
			news = true;
		}
		if (h->osk_gen != h->osk_seen) {
			h->osk = h->osk_in;
			h->form = h->form_in;
			memcpy(h->enter, h->enter_in, sizeof h->enter);
			h->since = h->since_in;
			h->osk_seen = h->osk_gen;
			news = true;
		}
		if ((h->osk_dx != h->osk_dx_in || h->osk_dy != h->osk_dy_in) &&
		    !(h->ctl & HUD_LIVE_CTL_OSK_FIXED)) {   /* control: the default place whatever is handed */
			h->osk_dx = h->osk_dx_in;
			h->osk_dy = h->osk_dy_in;
			moved = true;
		}
		if (h->msg_gen != h->msg_seen) {
			h->msg = h->msg_in;
			memcpy(h->mfrom, h->mfrom_in, sizeof h->mfrom);
			h->msg_seen = h->msg_gen;
			news = true;
		}
		if (h->sinfo_gen != h->sinfo_seen) {    /* once per request; drawn with its state, which follows */
			memcpy(h->sinfo, h->sinfo_in, (size_t)h->sinfo_n_in * sizeof h->sinfo[0]);
			h->sinfo_n = h->sinfo_n_in;
			h->sinfo_req = h->sinfo_req_in;
			h->sinfo_seen = h->sinfo_gen;
		}
		if (h->nb_gen != h->nb_seen) {          /* the banner: a new box, or none */
			const size_t ib = (size_t)h->nb_icon_in.px * h->nb_icon_in.px * 4u;
			nb_same = h->nb_up && h->nb_up_in && h->nb_pw && !memcmp(&h->nb, &h->nb_in, sizeof h->nb) &&
			          h->nb_icon.px == h->nb_icon_in.px && !memcmp(h->nb_icon.rgba, h->nb_icon_in.rgba, ib);
			h->nb_up = h->nb_up_in;
			if (h->nb_up && !nb_same) {
				memcpy(&h->nb, &h->nb_in, sizeof h->nb);
				h->nb_icon.px = h->nb_icon_in.px;
				memcpy(h->nb_icon.rgba, h->nb_icon_in.rgba, ib);
			}
			h->nb_id = h->nb_id_in;
			h->nb_t0 = h->nb_t0_in;
			h->nb_end = h->nb_end_in;
			h->nb_seen = h->nb_gen;
			nb_new = true;
		}
		pthread_mutex_unlock(&h->mu);
	}
	if (nb_new && !nb_same) {               /* drawn once per box, outside the mutex: the thread's copy */
		h->nb_pw = h->nb_ph = 0;
		if (h->nb_up && nb8_render(h->nb_pic, &h->nb_pw, &h->nb_ph, &h->nb, &h->nb_icon, h->ui_font, h->theme, ui_grid_h(h->scr_w, h->scr_h)))
			h->nb_pics++;
	}
	int nb_dx = 0;
	unsigned nb_a = hud_live_nb_at(h, now, &nb_dx);
	const uint64_t period = ariel_frame_ring_ready(h->ring) && h->ring->period_ns ? h->ring->period_ns : HUD_LIVE_PERIOD;
	if (h->nb_a && nb_a && !nb_new && now - h->nb_at < period && !(h->nb_ctl8 & HUD_LIVE_CTL_NB_EVERY)) {
		nb_a = h->nb_a;                 /* moving: once per vblank period, as the HUD's idle redraw */
		nb_dx = h->nb_dx;
	}
	const bool nb_change = (nb_new && !nb_same && (nb_a || h->nb_a)) || nb_a != h->nb_a || nb_dx != h->nb_dx;
	const bool msg = hud_live_dlg_up(&h->msg);
	const bool due = (h->menu_due && now >= h->menu_due) || (h->osk_due && now >= h->osk_due);
	if (moved && ((!news && !due) || (h->ctl & HUD_LIVE_CTL_OSK_STALE)) && h->osk.on && h->menu.view == HM_CLOSED && !msg &&
	    whole && hud_live_osk_rect(h, &to) && !(h->ctl & HUD_LIVE_CTL_OSK_REDRAW) && !nb_change && !h->nb_a) {
		hud_live_osk_slide(h, from, to);
		return false;
	}
	if (!news && !moved && !due && !nb_change)
		return false;
	if (h->menu.view == HM_CLOSED && !h->osk.on && !msg && !h->layer_on) {
		/* nothing of the menu, the keyboard or a dialog on the screen to take away: the banner alone, in its
		 * rectangle (its old place cleared, its new one drawn; the rectangle around both written by the step) */
		if (!nb_change)
			return false;
		const int o[4] = { h->nb_rect[0], h->nb_rect[1], h->nb_rect[2], h->nb_rect[3] };
		for (int y = o[1]; y < o[3]; y++)
			memset(h->layer + (size_t)y * h->scr_w + o[0], 0, (size_t)(o[2] - o[0]) * 4u);
		hud_live_nb_draw(h, nb_a, nb_dx);
		h->nb_at = now;
		const int *n = h->nb_rect;
		const bool oe = o[2] <= o[0] || o[3] <= o[1], ne = n[2] <= n[0] || n[3] <= n[1];
		if (oe && ne)
			return false;
		const int x0 = oe ? n[0] : ne ? o[0] : o[0] < n[0] ? o[0] : n[0], y0 = oe ? n[1] : ne ? o[1] : o[1] < n[1] ? o[1] : n[1],
		          x1 = oe ? n[2] : ne ? o[2] : o[2] > n[2] ? o[2] : n[2], y1 = oe ? n[3] : ne ? o[3] : o[3] > n[3] ? o[3] : n[3];
		h->slid = (struct oskd_rect){ x0, y0, x1 - x0, y1 - y0 };
		if (h->nb_ctl8 & HUD_LIVE_CTL_NB_WHOLE)         /* control: the whole screen written */
			h->slid = (struct oskd_rect){ 0, 0, (int)h->scr_w, (int)h->scr_h };
		return false;
	}
	if (!(h->ctl & HUD_LIVE_CTL_OSK_TRAIL))         /* control: the last drawing left under the new one */
		memset(h->layer, 0, (size_t)h->scr_w * h->scr_h * 4u);
	struct canvas c = { .px8 = h->layer, .pitch8 = h->scr_w, .w = h->scr_w, .h = h->scr_h, .font = h->ui_font };
	const bool under = h->ctl & HUD_LIVE_CTL_MENU_UNDER;     /* control: the menu first */
	h->osk_due = 0;
	/* controls: the message, or the save data dialog, over the menu */
	const bool msg_over = dlg_host_save(&h->msg) ? (h->ctl & HUD_LIVE_CTL_SAVE_OVER_MENU) != 0
	                                             : (h->ctl & HUD_LIVE_CTL_MSG_OVER_MENU) != 0;
	/* the banner over the title's dialog and under the menu; controls: under the dialog, over the menu */
	const bool nb_low = h->nb_ctl8 & HUD_LIVE_CTL_NB_UNDER_DLG, nb_high = h->nb_ctl8 & HUD_LIVE_CTL_NB_OVER_MENU;
	if (nb_low)
		hud_live_nb_draw(h, nb_a, nb_dx);
	if (h->osk.on && !under)
		hud_live_osk_draw(h, &c, now);
	if (msg && !under && !msg_over)
		hud_live_msg_draw(h, &c, now);
	if (!nb_low && !nb_high)
		hud_live_nb_draw(h, nb_a, nb_dx);
	h->nb_at = now;
	cv_text_reset(&c);
	const uint64_t again = home_menu_draw(&c, &h->menu, h->theme, now);
	h->menu_due = again ? now + again : 0;
	if (h->osk.on && under)
		hud_live_osk_draw(h, &c, now);
	if (msg && (under || msg_over))
		hud_live_msg_draw(h, &c, now);
	if (nb_high)
		hud_live_nb_draw(h, nb_a, nb_dx);
	h->menu_draws++;
	return true;
}

/* The layer's rectangle r into the shown buffer, what it has of the HUD's rectangle (comp) written in the same pass. */
static inline void hud_live_write_layer(struct hud_live *h, struct oskd_rect r)
{
	const int hx = (int)h->hud_x, hy = (int)h->hud_y, x1 = r.x + r.w;
	const int a = hx < r.x ? r.x : hx > x1 ? x1 : hx, e = hx + (int)HUD_W, b = e < r.x ? r.x : e > x1 ? x1 : e;
	for (int y = r.y; y < r.y + r.h; y++) {
		uint32_t *row = h->scr + (size_t)y * h->scr_pitch;
		const uint32_t *l = h->layer + (size_t)y * h->scr_w;
		if (y < hy || y >= hy + (int)HUD_H || a == b) {
			memcpy(row + r.x, l + r.x, (size_t)r.w * 4u);
			continue;
		}
		memcpy(row + r.x, l + r.x, (size_t)(a - r.x) * 4u);
		memcpy(row + a, h->comp + (size_t)(y - hy) * HUD_W + (a - hx), (size_t)(b - a) * 4u);
		memcpy(row + b, l + b, (size_t)(x1 - b) * 4u);
	}
}

/* The rectangle to the corner's place (with the layer only): its old place on the screen written from the layer (all
 * transparent when nothing is up, the menu's pixels when it is), the new one drawn by the turn. HUD_LIVE_CTL_NO_MOVE (a
 * control): the rectangle kept where it was. */
static inline bool hud_live_place(struct hud_live *h, unsigned corner)
{
	unsigned x, y;
	if (!h->scr || (h->ctl & HUD_LIVE_CTL_NO_MOVE) || !hud_box(corner, h->scr_w, h->scr_h, &x, &y) ||
	    (x == h->hud_x && y == h->hud_y))
		return false;
	for (unsigned r = 0; r < HUD_H; r++)
		memcpy(h->scr + (size_t)(h->hud_y + r) * h->scr_pitch + h->hud_x,
		       h->layer + (size_t)(h->hud_y + r) * h->scr_w + h->hud_x, HUD_W * 4u);
	h->hud_x = x;
	h->hud_y = y;
	h->dst = h->scr + (size_t)y * h->scr_pitch + x;
	h->moves++;
	return true;
}

/* Whether the rectangle (x0, y0)-(x1, y1) meets the HUD's (with the layer only). */
static inline bool hud_live_meets_hud(const struct hud_live *h, int x0, int y0, int x1, int y1)
{
	return h->scr && x0 < (int)(h->hud_x + HUD_W) && (int)h->hud_x < x1 && y0 < (int)(h->hud_y + HUD_H) &&
	       (int)h->hud_y < y1;
}

/* One turn at `now`: true when the HUD's rectangle (or, the menu's layer drawn again, the whole
 * screen; or a moved keyboard's rectangle) was written. */
static inline bool hud_live_step(struct hud_live *h, uint64_t now)
{
	const bool was_on = h->layer_on;
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	const bool menu = hud_live_menu_turn(h, now);
	const bool ready = ariel_frame_ring_ready(h->ring);
	const uint64_t w = ready ? __atomic_load_n(&h->ring->written, __ATOMIC_ACQUIRE) : 0;
	unsigned level = __atomic_load_n(&h->ring->hud, __ATOMIC_ACQUIRE);
	const unsigned opa = hudo_use(__atomic_load_n(&h->ring->hud_opacity, __ATOMIC_ACQUIRE));
	const unsigned size = hudset_use(HUDSET_SIZE, __atomic_load_n(&h->ring->hud_size, __ATOMIC_ACQUIRE));
	const unsigned corner = hudset_use(HUDSET_POSITION, __atomic_load_n(&h->ring->hud_corner, __ATOMIC_ACQUIRE));
	const bool moved = hud_live_place(h, corner);
	/* nothing before the title's first picture (the launch screen is loading): its block set up is not enough */
	if (!ready || (!w && !(h->ctl & HUD_LIVE_CTL_EARLY)) || level > HUD_GRAPH)
		level = HUD_OFF;
	const uint64_t period = ready && h->ring->period_ns ? h->ring->period_ns : HUD_LIVE_PERIOD;
	bool loaded = false;            /* the loading bar, or a moved keyboard, written this turn */
	if (h->slid.w) {        /* a moved keyboard's or the banner's rectangle: the HUD composed where it meets it */
		if (hud_live_meets_hud(h, h->slid.x, h->slid.y, h->slid.x + h->slid.w, h->slid.y + h->slid.h))
			hud_live_compose(h);
		hud_live_write_layer(h, h->slid);
		loaded = true;
	}
	if (h->load_on && ready && !menu && !h->layer_on) {
		if (w && !(h->ctl & HUD_LIVE_CTL_LOAD_KEPT)) {
			hud_live_load_write(h, now, true);
			h->load_on = false;
			h->load_cleared = loaded = true;
		} else if (!w && (!h->load_at || now - h->load_at >= period)) {
			if (!h->load_t0)
				h->load_t0 = now;
			hud_live_load_write(h, now, false);
			h->load_at = now;
			h->load_draws++;
			loaded = true;
		}
	}
	if (level != HUD_OFF)           /* the machine, only while the HUD is on */
		hud_live_machine_read(h, now);
	const bool change = level != h->shown || moved ||
	                    (level != HUD_OFF && !(h->ctl & HUD_LIVE_CTL_OPA_LATE) &&
	                     (opa != h->shown_opa || size != h->shown_size || corner != h->shown_corner)),
	           fresh = w != h->last_w;
	const bool idle = w && now - h->drawn_at >= period && !(h->ctl & HUD_LIVE_CTL_NO_IDLE);
	if (!menu && !change && (level == HUD_OFF || (!fresh && !idle)))
		return loaded;
	h->last_w = w;
	const unsigned n = level ? ariel_frame_copy(h->ring, h->rec, ARIEL_FRAME_RING_N) : 0;
	struct hud_model m;
	hud_model_build(&m, level, h->rec, n, ready ? h->ring->period_ns : 0, now, 0);
	hud_model_machine(&m, &h->mach);
	m.opacity = opa;
	m.size = size;
	m.corner = corner;
	hud_draw8(&h->cv, &m, h->img, HUD_W);
	h->shown_opa = opa;
	h->shown_size = size;
	h->shown_corner = corner;
	/* the banner on the layer over the HUD's rectangle (never by its place, nb_layout; a corner's change before the
	 * loop lays it out again): the HUD composed under it, as under the menu */
	const bool nb_hud = h->nb_a && hud_live_meets_hud(h, h->nb_rect[0], h->nb_rect[1], h->nb_rect[2], h->nb_rect[3]);
	if (menu || h->layer_on || nb_hud) {
		if (menu)
			h->layer_on = h->menu.view != HM_CLOSED || h->osk.on || hud_live_dlg_up(&h->msg);
		hud_live_compose(h);
		if (!menu)              /* the HUD alone, still under the menu */
			for (unsigned y = 0; y < HUD_H; y++)
				memcpy(h->dst + (size_t)y * h->pitch, h->comp + (size_t)y * HUD_W, HUD_W * 4u);
		else if (!(was_on && !h->layer_on && (h->ctl & HUD_LIVE_CTL_MENU_ONCE)))
			hud_live_write_layer(h, (struct oskd_rect){ 0, 0, (int)h->scr_w, (int)h->scr_h });
		else                    /* control: the HUD's rectangle only, the veil left around it */
			for (unsigned y = 0; y < HUD_H; y++)
				memcpy(h->dst + (size_t)y * h->pitch, h->comp + (size_t)y * HUD_W, HUD_W * 4u);
		if (menu) {
			__atomic_store_n(&h->menu_drawn, h->menu_seen, __ATOMIC_RELEASE);
			struct timespec t1;
			clock_gettime(CLOCK_MONOTONIC, &t1);
			const uint64_t d = (uint64_t)((int64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ll + t1.tv_nsec - t0.tv_nsec);
			if (d > h->menu_max_ns)
				h->menu_max_ns = d;
		}
		h->shown = level;
		h->drawn_at = now;
		h->draws++;
		return true;
	}
	const unsigned rw = (h->ctl & HUD_LIVE_CTL_PANEL_ONLY) ? h->cv.w : HUD_W;
	const unsigned rh = (h->ctl & HUD_LIVE_CTL_PANEL_ONLY) ? h->cv.h : HUD_H;
	for (unsigned y = 0; y < rh; y++)
		memcpy(h->dst + (size_t)y * h->pitch, h->img + (size_t)y * HUD_W, rw * 4u);
	h->shown = level;
	h->drawn_at = now;
	h->draws++;
	return true;
}

static void *hud_live_thread(void *arg)
{
	struct hud_live *h = arg;
	h->cpus = hud_pin_system();
	h->niced = !setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), HUD_LIVE_NICE);
	const struct timespec ms = { 0, 1000000L };
	while (!__atomic_load_n(&h->stop, __ATOMIC_ACQUIRE)) {
		struct timespec t;              /* CLOCK_MONOTONIC: the frame records' clock (ariel_now_ns) */
		clock_gettime(CLOCK_MONOTONIC, &t);
		hud_live_step(h, (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec);
		nanosleep(&ms, NULL);
	}
	return NULL;
}

static inline bool hud_live_start(struct hud_live *h)
{
	__atomic_store_n(&h->stop, 0, __ATOMIC_RELEASE);
	h->thr_on = !pthread_create(&h->thr, NULL, hud_live_thread, h);
	return h->thr_on;
}

static inline void hud_live_stop(struct hud_live *h)
{
	if (!h->thr_on)
		return;
	__atomic_store_n(&h->stop, 1, __ATOMIC_RELEASE);
	pthread_join(h->thr, NULL);
	h->thr_on = false;
}

#endif
