/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's remote control channel: the same channel ariel-run --pad-control gives a title
 * (system/libs/pad_control.h, sdk/PROPOSAL-scripted-input.md), opened in the launcher so an agent over ssh can press
 * its buttons, read its state as text and fetch the shown frame, with nobody at the board. A development aid, off by
 * default; no PS5 source describes it (docs/PS5-ALIGNMENT.md).
 *
 * Header only, included by exactly one translation unit of a program (launcher.c; pad_ctl_test.c): it defines the
 * functions system/libs/pad_control.c calls (ariel_pad_inject_*, ariel_pad_reads), which ariel-run takes from
 * system/libs/pad.c. pad_control.c itself is linked unchanged: the socket /tmp/ariel-ctl-<pid>/sock in its 0700
 * directory, the parser, "held until read", the 30 s idle timeout, `frame`'s wait.
 *
 * On:      --pad-control, or the file PAD_CTL_FILE (/run/ariel/launcher-control) present: looked for at the first
 *          turn and then about once a second (pad_ctl_turn), so `touch` over ssh opens it with no restart. Once open
 *          it stays open until the launcher exits (the directory removed at exit). A failed open is printed once and
 *          not tried again until the launcher starts again.
 * Reads:   every pad read of the launcher goes through pad_ctl_read / pad_ctl_read_state / pad_ctl_system_buttons
 *          (the menus, the Home menu over a title, the title's dialogs). Closed: they are the SDK's reads, nothing added. Open: unlike ariel-run
 *          the real controller stays live: a record's buttons are the real ones OR the injected ones; a stick is the
 *          injected one while it is off rest (either axis not 128), else the real one; the triggers the larger of the
 *          two; connected and its count the real pad's (Settings' pad row stays true). The queue's records of both
 *          sources are merged in time order, each record the latest of each source at that time. Every record given
 *          counts as one read (ariel_pad_reads; a press is held until one is read, pad_control.c).
 * Home:    `home` (press / hold / release, alone or with buttons) is taken here only (ops.system_buttons; a title
 *          run's channel refuses it): kept in the injected state as ARIEL_PAD_CONTROL_HOME (pad_control.h), never in
 *          a record (pc_merge masks it), and given as ARIEL_PAD_SYSTEM_HOME by pad_ctl_system_buttons, the place of
 *          every ariel_pad_system_buttons call of the launcher: real Home OR injected Home. A change of Home alone
 *          queues no record; a press that changes Home counts as read at the next system-buttons read (its reply's
 *          record: the reads counted then), one that also changes buttons or sticks needs a record read as well.
 * status:  "t=<s> flips=<n> screen=<s> zone=<s> layer=<s> focus=<i> item=\"<name>\" menu=<s> dialog=<s>
 *          title=<pid>:\"<name>\"|- pad=connected|none real=<hex>", the state the launcher drew last (pad_ctl_turn,
 *          from the loop's own state: struct state, the Home menu, the title's dialog host); pad_control.c adds
 *          reads, the injected buttons and sticks and last=- (no file is tracked here).
 * frame:   the launcher's next flipped scanout buffer (complete: its frame check already read it) copied by the main
 *          loop just before its flip (pad_ctl_frame_copy; CPU memcpy, no GPU work), then written by a writer thread as
 *          frame-<n>.bin and frame-<n>.txt in the channel's directory, the format ariel-run's frame has
 *          (system/libs/videoout.c frame_fields; tools/ariel.py parse_frame_reply / parse_frame_txt): linear, the
 *          scanout's pitch, pixel format PAD_CTL_PF. The overlay plane (the Home menu over Home; transparent before a
 *          title's lease) is in it as on the screen: the plane's state as that flip shows it taken with the copy,
 *          its front buffer read by the writer thread and composed over the copy with the plane's blend
 *          (pc_blend: premultiplied, plane alpha opaque), clipped to the primary's size; a buffer the launcher
 *          draws into while the writer reads it (pad_ctl_overlay_drawing) has its read retaken from the next flip.
 *          The reply keeps its 10 fields (tools/ariel.py parse_frame_reply); the overlay's state is in the
 *          writer's one log line. While a title is on the screen its buffers are in its own process: refused,
 *          "title on screen: not available" (the overlay alone, with no title under it, would mislead).
 * end:     the launcher stops as on SIGTERM (its normal end); under ArielOS's PID 1 it is started again 1 s later.
 */
#ifndef ARIEL_LAUNCHER_PAD_CTL_H
#define ARIEL_LAUNCHER_PAD_CTL_H

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/pad.h"
#include "home.h"
#include "home_menu.h"
#include "dialog_host.h"
#include "../../system/libs/pad_control.h"

#define PAD_CTL_FILE     "/run/ariel/launcher-control"
#define PAD_CTL_CHECK_NS 1000000000ull          /* the file looked for about once a second (Ariel's choice) */
/* The scanout's pixel format as the frame files name it: texc's B8G8R8A8, blue in byte 0 (tools/texc/texc.c
 * detile(), the PS5 code 0x8000000000000000 as videoout.c reads it). The launcher's buffers are DRM_FORMAT_XRGB8888,
 * DRM_FORMAT_MOD_LINEAR (sdk/src/display.c drmModeAddFB2WithModifiers): a little-endian dword A R G B, blue in byte 0
 * (launcher.c CLEAR) */
#define PAD_CTL_PF       0x8000000000000000ull

/* The overlay plane for `frame` (launcher.c pad_ctl_overlay_of), as the commit that flips the copied buffer shows
 * it (sdk/src/display.c overlay_props: the front buffer at (x, y), 1:1, or the plane off). Its buffers are
 * DRM_FORMAT_ARGB8888 linear (sdk/src/display.c ariel_display_overlay, drmModeAddFB2WithModifiers), drawn
 * premultiplied (sdk/include/ariel/display.h struct ariel_overlay; launcher/canvas.h). */
struct pad_ctl_plane {
	const uint32_t *px;             /* the front buffer (NULL: no overlay plane made) */
	unsigned w, h, pitch_px;
	int x, y;                       /* its top-left in the copied primary buffer's pixels */
	bool visible;                   /* the commit shows it; false: the plane off */
	const char *skip;               /* not NULL: shown but not composed, why (the primary not placed 1:1) */
};

/* What the launcher shows, for `status` (pad_ctl_turn). st NULL: a title on the screen (title_loop). */
struct pad_ctl_view {
	const struct state *st;
	const struct title *titles;
	unsigned nt;
	const char *screen;             /* NULL: from st; "title" while a title is on the screen */
	const struct home_menu *menu;   /* the Home menu (over the title, or over Home); NULL or HM_CLOSED: none */
	const struct dlg_host *dlg;     /* the title's dialog host; NULL: none */
	int title_pid;                  /* the open title (0: none) */
	const char *title_name;
	unsigned long long flips;       /* the launcher's flips completed (ariel_display flips_completed) */
};

enum { PC_FR_IDLE, PC_FR_ASKED, PC_FR_COPIED, PC_FR_DONE, PC_FR_FAILED };
#define PC_FR_OV_TRIES 3u               /* the overlay's read retaken at most 3 times (Ariel's bound) */

static struct {
	pthread_mutex_t mu;
	/* the injected state (pad_control.c's side), as system/libs/pad.c's g_inj */
	bool active;
	struct ariel_pad_data cur;
	uint64_t cur_seq, seq;
	struct ariel_pad_data queue[ARIEL_PAD_QUEUE_MAX];
	uint64_t qseq[ARIEL_PAD_QUEUE_MAX];
	unsigned head, count;
	bool watching, hit;
	uint64_t watch_seq;
	uint64_t rec_seq, watch_rec_seq;        /* the last change queued as a record; the one a record read must reach */
	bool need_rec, need_sys;        /* the watched change: a record read needed, a system-buttons read needed */
	bool seen_rec, seen_sys;
	unsigned hit_record;
	double hit_t;
	unsigned reads;                 /* records the launcher read through the wrapper since the channel opened */
	/* the merge: each source's latest state given (the injected one with its sequence) */
	struct ariel_pad_data real_last, inj_last;
	uint64_t inj_last_seq;
	/* the opt-in */
	bool want;                      /* --pad-control */
	const char *file;               /* PAD_CTL_FILE (the test's own) */
	unsigned idle_ms;               /* ARIEL_PAD_CONTROL_IDLE_MS (the test's shorter one) */
	bool open, tried;
	uint64_t next_check, t0;
	char sock[128];
	/* the SDK's reads (the test's stand-ins) and `end` (NULL: SIGTERM to the launcher) */
	int (*real_read)(struct ariel_pad *, struct ariel_pad_data *, int);
	int (*real_state)(struct ariel_pad *, struct ariel_pad_data *);
	uint32_t (*real_system)(struct ariel_pad *);
	void (*end)(void);
	/* `status` */
	char status[640];
	bool title_screen;
	/* `frame` */
	pthread_cond_t cv;
	int fr_state;                   /* PC_FR_*, read by the main loop without mu (atomic) */
	bool writer;
	unsigned fr_n;
	char fr_dir[96];
	uint8_t *fr_buf;
	uint64_t fr_cap, fr_len, fr_copy_ns, fr_ms;
	unsigned fr_w, fr_h, fr_pitch;
	char fr_result[512];
	/* `frame`'s overlay: the plane as the copy's flip shows it; its buffer read by the writer into fr_ovbuf. A
	 * buffer the launcher is about to draw into (pad_ctl_overlay_drawing) while the writer may still read it sets
	 * fr_ov_moved: the read is retaken from the next flip, at most PC_FR_OV_TRIES times */
	struct pad_ctl_plane fr_ov;
	bool fr_ov_moved;               /* atomic */
	unsigned fr_ov_tries;
	uint32_t *fr_ovbuf;
	uint64_t fr_ovcap;
} g_pc = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .file = PAD_CTL_FILE,
           .idle_ms = ARIEL_PAD_CONTROL_IDLE_MS, .real_read = ariel_pad_read, .real_state = ariel_pad_read_state,
           .real_system = ariel_pad_system_buttons };

static inline uint64_t pc_mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static inline void pc_rest(struct ariel_pad_data *d)
{
	memset(d, 0, sizeof *d);
	d->left_x = d->left_y = d->right_x = d->right_y = ARIEL_PAD_STICK_REST;
}

/* the hook: the injected state reaches the reads (PAD_CTL_MUTATION 1, a control of pad_ctl_test: never) */
static inline bool pc_inject_on(void)
{
#if PAD_CTL_MUTATION == 1
	return false;
#else
	return g_pc.active;
#endif
}

/* ---- the injected state: the functions pad_control.c calls (system/libs/pad_control.h) ---- */

void ariel_pad_inject_begin(void)
{
	pthread_mutex_lock(&g_pc.mu);
	g_pc.head = g_pc.count = 0;
	pc_rest(&g_pc.cur);
	g_pc.cur.timestamp = pc_mono_ns() / 1000u;
	g_pc.cur_seq = g_pc.seq = g_pc.rec_seq = 1;
	g_pc.watching = g_pc.hit = false;
	g_pc.reads = 0;
	pc_rest(&g_pc.real_last);
	g_pc.inj_last = g_pc.cur;
	g_pc.inj_last_seq = g_pc.cur_seq;
	g_pc.active = true;
	pthread_mutex_unlock(&g_pc.mu);
}

bool ariel_pad_inject_active(void)
{
	pthread_mutex_lock(&g_pc.mu);
	const bool a = g_pc.active;
	pthread_mutex_unlock(&g_pc.mu);
	return a;
}

uint64_t ariel_pad_inject_set(uint32_t buttons, const uint8_t sticks[4], bool watch)
{
	pthread_mutex_lock(&g_pc.mu);
	struct ariel_pad_data *c = &g_pc.cur;
	/* Home (ARIEL_PAD_CONTROL_HOME) apart: not a record's button, read by pad_ctl_system_buttons */
	const bool home_changed = ((c->buttons ^ buttons) & ARIEL_PAD_CONTROL_HOME) != 0;
	const bool rec_changed = ((c->buttons ^ buttons) & ~ARIEL_PAD_CONTROL_HOME) || c->left_x != sticks[0] ||
	                         c->left_y != sticks[1] || c->right_x != sticks[2] || c->right_y != sticks[3];
	if (home_changed && !rec_changed) {     /* Home alone: a new state, no record queued */
		c->buttons = buttons;
		g_pc.cur_seq = ++g_pc.seq;
	} else if (rec_changed) {
		c->buttons = buttons;
		c->left_x = sticks[0], c->left_y = sticks[1], c->right_x = sticks[2], c->right_y = sticks[3];
		c->l2 = buttons & ARIEL_PAD_BUTTON_L2 ? 255 : 0;        /* pad.h: the bit set when the value is above 0 */
		c->r2 = buttons & ARIEL_PAD_BUTTON_R2 ? 255 : 0;
		c->timestamp = pc_mono_ns() / 1000u;
		g_pc.cur_seq = g_pc.rec_seq = ++g_pc.seq;
		if (g_pc.count == ARIEL_PAD_QUEUE_MAX) {        /* full: the oldest dropped, as the SDK queue */
			g_pc.head = (g_pc.head + 1) % ARIEL_PAD_QUEUE_MAX;
			g_pc.count--;
		}
		const unsigned i = (g_pc.head + g_pc.count++) % ARIEL_PAD_QUEUE_MAX;
		g_pc.queue[i] = *c;
		g_pc.qseq[i] = g_pc.cur_seq;
	}
	const uint64_t seq = g_pc.cur_seq;
	if (watch) {
		g_pc.watching = true;
		g_pc.hit = false;
		g_pc.watch_seq = seq;
		g_pc.watch_rec_seq = g_pc.rec_seq;
		/* nothing changed: as before, a record read, and the system read too while Home is held */
		g_pc.need_sys = home_changed || (!rec_changed && (buttons & ARIEL_PAD_CONTROL_HOME));
		g_pc.need_rec = rec_changed || !home_changed;
		g_pc.seen_rec = g_pc.seen_sys = false;
	}
	pthread_mutex_unlock(&g_pc.mu);
	return seq;
}

void ariel_pad_inject_get(uint32_t *buttons, uint8_t sticks[4])
{
	pthread_mutex_lock(&g_pc.mu);
	*buttons = g_pc.cur.buttons;
	sticks[0] = g_pc.cur.left_x, sticks[1] = g_pc.cur.left_y;
	sticks[2] = g_pc.cur.right_x, sticks[3] = g_pc.cur.right_y;
	pthread_mutex_unlock(&g_pc.mu);
}

bool ariel_pad_inject_seen(unsigned *record, double *t)
{
	pthread_mutex_lock(&g_pc.mu);
	const bool hit = g_pc.hit;
	if (hit) {
		*record = g_pc.hit_record;
		*t = g_pc.hit_t;
	}
	pthread_mutex_unlock(&g_pc.mu);
	return hit;
}

unsigned ariel_pad_reads(void)
{
	pthread_mutex_lock(&g_pc.mu);
	const unsigned n = g_pc.reads;
	pthread_mutex_unlock(&g_pc.mu);
	return n;
}

/* ---- the wrapper: every launcher pad read ---- */

/* one record given: the real state r and the injected state i at time ts (microseconds) */
static inline struct ariel_pad_data pc_merge(const struct ariel_pad_data *r, const struct ariel_pad_data *i,
                                             uint64_t ts)
{
	struct ariel_pad_data o = *r;
#if PAD_CTL_MUTATION == 2       /* control: the merge drops the real pad */
	o = *i;
	o.connected = r->connected;
	o.connected_count = r->connected_count;
#else
	o.buttons = r->buttons | (i->buttons & ~ARIEL_PAD_CONTROL_HOME);       /* Home is no record's button */
	if (i->left_x != ARIEL_PAD_STICK_REST || i->left_y != ARIEL_PAD_STICK_REST)
		o.left_x = i->left_x, o.left_y = i->left_y;
	if (i->right_x != ARIEL_PAD_STICK_REST || i->right_y != ARIEL_PAD_STICK_REST)
		o.right_x = i->right_x, o.right_y = i->right_y;
	o.l2 = r->l2 > i->l2 ? r->l2 : i->l2;
	o.r2 = r->r2 > i->r2 ? r->r2 : i->r2;
#endif
	o.timestamp = ts;
	return o;
}

/* the press's watch met once every read it needs happened (under mu) */
static inline void pc_hit_check(void)
{
	if (g_pc.watching && !g_pc.hit && (!g_pc.need_rec || g_pc.seen_rec) && (!g_pc.need_sys || g_pc.seen_sys)) {
		g_pc.hit = true;
		g_pc.hit_record = g_pc.reads;
		g_pc.hit_t = (double)pc_mono_ns() / 1e9;
	}
}

/* a record of the channel read (under mu): the press's watch, the reads' count */
static inline void pc_note(uint64_t seq)
{
	g_pc.reads++;
	if (g_pc.watching && !g_pc.hit && g_pc.need_rec && seq >= g_pc.watch_rec_seq)
		g_pc.seen_rec = true;
	pc_hit_check();
}

/* ariel_pad_read's place: up to num records, oldest first */
static inline int pad_ctl_read(struct ariel_pad *pad, struct ariel_pad_data *d, int num)
{
	struct ariel_pad_data real[ARIEL_PAD_QUEUE_MAX];
	const int cap = num < (int)ARIEL_PAD_QUEUE_MAX ? num : (int)ARIEL_PAD_QUEUE_MAX;
	pthread_mutex_lock(&g_pc.mu);
	const bool on = pc_inject_on();
	pthread_mutex_unlock(&g_pc.mu);
	if (!on || cap < 1)
		return g_pc.real_read(pad, d, num);
	int rn = g_pc.real_read(pad, real, cap);
	if (rn < 0)
		rn = 0;                 /* no pad: the injected records alone, over the last real state */
	pthread_mutex_lock(&g_pc.mu);
	int n = 0, i = 0;
	while (n < cap && (i < rn || g_pc.count)) {
		/* the earlier of the two sources' next records; the queue's injected changes left for the next read
		 * when the record array is full */
		const bool take_real = i < rn && (!g_pc.count || real[i].timestamp <= g_pc.queue[g_pc.head].timestamp);
		uint64_t ts;
		if (take_real) {
			g_pc.real_last = real[i++];
			ts = g_pc.real_last.timestamp;
		} else {
			g_pc.inj_last = g_pc.queue[g_pc.head];
			g_pc.inj_last_seq = g_pc.qseq[g_pc.head];
			g_pc.head = (g_pc.head + 1) % ARIEL_PAD_QUEUE_MAX;
			g_pc.count--;
			ts = g_pc.inj_last.timestamp;
		}
		d[n++] = pc_merge(&g_pc.real_last, &g_pc.inj_last, ts);
		pc_note(g_pc.inj_last_seq);
	}
	if (!n) {                       /* nothing from either: the latest state, as the SDK gives */
		d[n++] = pc_merge(&g_pc.real_last, &g_pc.inj_last, g_pc.real_last.timestamp);
		pc_note(g_pc.inj_last_seq);
	}
	pthread_mutex_unlock(&g_pc.mu);
	return n;
}

/* ariel_pad_read_state's place: the latest state (the injected one: its current state, as pad.c's
 * scePadReadState; the queue is left to the queue's reads) */
static inline int pad_ctl_read_state(struct ariel_pad *pad, struct ariel_pad_data *d)
{
	pthread_mutex_lock(&g_pc.mu);
	const bool on = pc_inject_on();
	pthread_mutex_unlock(&g_pc.mu);
	if (!on)
		return g_pc.real_state(pad, d);
	struct ariel_pad_data r;
	if (g_pc.real_state(pad, &r))
		pc_rest(&r);            /* no pad: rest, not connected */
	pthread_mutex_lock(&g_pc.mu);
	g_pc.real_last = r;
	const uint64_t ts = r.timestamp > g_pc.cur.timestamp ? r.timestamp : g_pc.cur.timestamp;
	*d = pc_merge(&r, &g_pc.cur, ts);
	pc_note(g_pc.cur_seq);
	pthread_mutex_unlock(&g_pc.mu);
	return 0;
}

/* ariel_pad_system_buttons' place: the real system buttons OR the injected Home (the current injected state, as
 * read_state gives it). Not a record: the reads' count does not move */
static inline uint32_t pad_ctl_system_buttons(struct ariel_pad *pad)
{
	uint32_t sys = g_pc.real_system(pad);
	pthread_mutex_lock(&g_pc.mu);
	if (pc_inject_on()) {
#if PAD_CTL_MUTATION != 4       /* control: the injected Home dropped */
		if (g_pc.cur.buttons & ARIEL_PAD_CONTROL_HOME)
			sys |= ARIEL_PAD_SYSTEM_HOME;
#endif
		if (g_pc.watching && !g_pc.hit && g_pc.need_sys && g_pc.cur_seq >= g_pc.watch_seq)
			g_pc.seen_sys = true;
		pc_hit_check();
	}
	pthread_mutex_unlock(&g_pc.mu);
	return sys;
}

/* ---- `status` ---- */

/* a name for the status line: quotes and control characters replaced, so the line stays one line and its
 * quoted fields stay quoted */
static inline void pc_name(char *o, size_t n, const char *s)
{
	size_t k = 0;
	for (; s && *s && k + 1 < n; s++)
		o[k++] = (*s == '"' || (unsigned char)*s < 0x20) ? '\'' : *s;
	o[k] = 0;
}

static inline const char *pc_sec_name(enum ui_sec s)
{
	return s == SEC_HOME ? "home" : s == SEC_LIBRARY ? "library" : s == SEC_SETTINGS ? "settings" : "?";
}

static inline const char *pc_power_name(enum power_at a)
{
	return a == POWER_MENU ? "power-menu" : a == POWER_ASK ? "power-ask" : a == POWER_SENT ? "power-sent" : "-";
}

static inline const char *pc_act_name(unsigned a)
{
	return a == SET_ACT_MOVE ? "move" : a == SET_ACT_DELETE ? "delete" : a == SET_ACT_COPY ? "copy" :
	       a == SET_ACT_CANCEL ? "cancel" : "-";
}

/* the bell and its panel named in status (PAD_CTL_MUTATION 9, a control of pad_ctl_test: as before step 5, never) */
#if PAD_CTL_MUTATION == 9
#define PC_BELL_NAMED 0
#else
#define PC_BELL_NAMED 1
#endif

/* the launcher's screen: its layer (the innermost thing open), the focus's index and its name */
static inline void pc_screen(const struct pad_ctl_view *v, const char **screen, const char **zone, char *layer,
                             size_t ln, int *focus, char *item, size_t in)
{
	const struct state *s = v->st;
	snprintf(layer, ln, "-");
	*focus = -1;
	item[0] = 0;
	*zone = "-";
	if (!s) {
		*screen = v->screen ? v->screen : "title";
		return;
	}
	*screen = v->screen ? v->screen : s->boot_a ? "boot" : s->launch_a ? "launch" : pc_sec_name(s->sec);
	*zone = s->zone == ZONE_BAR ? "bar" : "content";
	const unsigned ft = s->sec == SEC_LIBRARY ? s->lsel : (s->sel < v->nt ? home_title(s, s->sel) : s->sel);
	const char *tname = v->titles && ft < v->nt ? v->titles[ft].name : "";
	if (s->note) {
		snprintf(layer, ln, "notice");
		*focus = s->note_focus;
		pc_name(item, in, s->note_focus == 2 ? NOTE_DETAILS : s->note_focus == 1 ? NOTE_SAVE : NOTE_CLOSE);
	} else if (s->nlp && PC_BELL_NAMED) {
		/* the bell's panel (launcher/notif_list.h): its place, the focused row (0 Do Not Disturb), the focused or
		 * opened notification's message */
		static const char *const at[4] = { "notif-list", "notif-open", "notif-options", "notif-delete-all" };
		const unsigned a = s->nl.at & 3u;
		const struct notif *n = s->nstore ? notif_find(s->nstore, a == NL_OPEN ? s->nl.open_id : s->nl.sel_id) : NULL;
		snprintf(layer, ln, "%s", at[a]);
		*focus = a == NL_ASK ? (int)s->nl.asel : a == NL_MENU ? 0 : (int)s->nl.sel;
		pc_name(item, in, a == NL_ASK ? (s->nl.asel ? NL_DEL_ANSWER : NL_KEEP) : a == NL_MENU ? NL_DEL_ALL :
		                  n ? n->text : NL_DND_LABEL);
	} else if (s->pwr.at != POWER_CLOSED) {
		snprintf(layer, ln, "%s", pc_power_name(s->pwr.at));
		*focus = (int)s->pwr.sel;
		pc_name(item, in, power_label[(s->pwr.at == POWER_MENU ? s->pwr.sel : s->pwr.act) % POWER_NACTS]);
	} else if (s->zone == ZONE_BAR) {
		if (s->pwr_on) {
			*focus = BAR_NTABS;
			pc_name(item, in, "Power");
		} else if (s->bell_on && PC_BELL_NAMED) {        /* the bell (step 5): after the power button's index, so Power keeps 3 */
			*focus = BAR_NTABS + 1;
			pc_name(item, in, NLP_BELL_NAME);
		} else {
			const unsigned t = s->bar_tab ? s->bar_tab - 1 : (unsigned)s->sec;
			*focus = (int)t;
			pc_name(item, in, t < BAR_NTABS ? bar_tabs[t] : "?");
		}
	} else if (s->sec == SEC_SETTINGS) {
		const struct settings *set = s->set;
		const char *cat = set && s->scat < set->ncat ? set->cat[s->scat].name : "";
		if (s->wgp && s->wgp->open) {
			snprintf(layer, ln, "wgp");
			*focus = (int)s->srow;
			pc_name(item, in, cat);
		} else if (s->slist && s->sdel_on) {
			snprintf(layer, ln, "storage-delete");
			*focus = (int)s->sdel_sel;
			pc_name(item, in, s->sdel_sel ? "Delete" : "Keep");
		} else if (s->slist) {
			snprintf(layer, ln, "storage-titles");
			*focus = s->slgame;
			pc_name(item, in, set && s->slgame >= 0 && (unsigned)s->slgame < set->ngames ? set->game[s->slgame].name
			                                                                              : "");
		} else if (s->spw.at != POWER_CLOSED) {
			snprintf(layer, ln, "settings-%s", pc_power_name(s->spw.at));
			*focus = (int)s->spw.sel;
			pc_name(item, in, power_label[s->spw.act % POWER_NACTS]);
		} else if (s->srows) {
			snprintf(layer, ln, "rows");
			*focus = (int)s->srow;
			char both[200];
			snprintf(both, sizeof both, "%s / %s", cat,
			         set && s->scat < set->ncat && s->srow < set->cat[s->scat].n ? set->cat[s->scat].row[s->srow].label
			                                                                       : "");
			pc_name(item, in, both);
		} else {
			snprintf(layer, ln, "rail");
			*focus = (int)s->scat;
			pc_name(item, in, cat);
		}
	} else if (s->page) {
		if (s->pask != SET_ACT_NONE) {
			snprintf(layer, ln, "page-ask:%s:%u", pc_act_name(s->pask), ft);
			*focus = (int)s->pasel;
			pc_name(item, in, tname);
		} else if (s->ptop && s->pt) {
			snprintf(layer, ln, "page-patches%s:%u", s->pt->rail ? "-categories" : "", ft);
			*focus = (int)(s->pt->rail ? s->pt->cat : s->pt->at);
			pc_name(item, in, s->pt->v.head[0]);
		} else if (s->pmenu) {
			struct set_opt o[PAGE_OPTS];
			const unsigned no = page_opts(s, v->nt, o);
			snprintf(layer, ln, "page-options:%u", ft);
			*focus = (int)s->pmsel;
			pc_name(item, in, s->pmsel < no && o[s->pmsel].label ? o[s->pmsel].label : "");
		} else {
			snprintf(layer, ln, "%s:%u", s->info ? "page-info" : "page", ft);
			const unsigned fa = page_focus(s, v->nt);
			*focus = (int)fa;
			pc_name(item, in, fa == PACT_PLAY ? PAGE_PLAY : fa == PACT_INFO ? PAGE_INFO : PAGE_OPTIONS);
		}
	} else {
		*focus = (int)(s->sec == SEC_LIBRARY ? s->lsel : s->sel);
		pc_name(item, in, tname);
	}
}

static inline void pc_status_text(char *o, size_t n, const struct pad_ctl_view *v, double t)
{
	const char *screen, *zone;
	char layer[64], item[200], tname[160], menu[32] = "-";
	int focus;
	pc_screen(v, &screen, &zone, layer, sizeof layer, &focus, item, sizeof item);
	if (v->menu && v->menu->view != HM_CLOSED) {
		static const char *const rows[HM_ROWS] = { "resume", "hud", "hud-opacity", "hud-size", "hud-position",
		                                           "rate-cap", "patches", "close" };
		static const char *const groups[HM_GROUPS] = { "game", "performance", "hud", "patches" };
		static const char *const answers[HM_ANSWERS] = { "keep", "close" };
		static const char *const lists[4] = { "list", "open", "options", "delete-all" };
		if (v->menu->view == HM_LIST && PC_BELL_NAMED)   /* the bell's panel (launcher/notif_list.h): its place and focused row */
			snprintf(menu, sizeof menu, "notif-%s:%u", lists[v->menu->nlv.at & 3u],
			         v->menu->nlv.at == NL_ASK ? v->menu->nlv.asel : v->menu->nlv.sel);
		else if (v->menu->view == HM_MENU && v->menu->bell && PC_BELL_NAMED)
			snprintf(menu, sizeof menu, "menu:bell");
		else if (v->menu->view == HM_PATCHES)
			snprintf(menu, sizeof menu, "patches%s", v->menu->ptv.rail ? "-categories" : "");
		else if (v->menu->view == HM_MENU && v->menu->rail)
			snprintf(menu, sizeof menu, "rail:%s", v->menu->group < HM_GROUPS ? groups[v->menu->group] : "?");
		else if (v->menu->view == HM_MENU)
			snprintf(menu, sizeof menu, "menu:%s", v->menu->focus < HM_ROWS ? rows[v->menu->focus] : "?");
		else
			snprintf(menu, sizeof menu, "ask:%s", v->menu->answer < HM_ANSWERS ? answers[v->menu->answer] : "?");
	}
	const char *dlg = !v->dlg ? "-" : dlg_host_keyboard(v->dlg) ? "keyboard" : dlg_host_message(v->dlg) ? "message" :
	                  dlg_host_save(v->dlg) ? "save" : "-";
	char title[200] = "-";
	if (v->title_pid > 0) {
		pc_name(tname, sizeof tname, v->title_name);
		snprintf(title, sizeof title, "%d:\"%s\"", v->title_pid, tname);
	}
	char fs[16] = "-";
	if (focus >= 0)
		snprintf(fs, sizeof fs, "%d", focus);
	snprintf(o, n, "t=%.2f flips=%llu screen=%s zone=%s layer=%s focus=%s item=\"%s\" menu=%s dialog=%s title=%s "
	         "pad=%s real=%#x", t, v->flips, screen, zone, layer, fs, item, menu, dlg, title,
	         g_pc.real_last.connected ? "connected" : "none", g_pc.real_last.buttons);
}

static void pc_ops_status(char *out, size_t n, char *last, size_t last_n)
{
	pthread_mutex_lock(&g_pc.mu);
	snprintf(out, n, "%s", g_pc.status[0] ? g_pc.status : "-");
	pthread_mutex_unlock(&g_pc.mu);
	(void)last;
	(void)last_n;               /* no file is opened by a title here: last=- */
}

static void pc_ops_end(void)
{
	if (g_pc.end)
		g_pc.end();
	else
		kill(getpid(), SIGTERM);        /* the launcher's own end (launcher.c on_signal), as PID 1's stop */
}

/* ---- `frame` ---- */

/* One overlay pixel fg (ARGB8888, premultiplied) over one primary pixel bg (XRGB8888), as the display composes
 * them. The overlay plane's blend: Ariel never sets its "pixel blend mode" or "alpha" property, so each keeps the
 * value every plane state is reset to, DRM_MODE_BLEND_PREMULTI and DRM_BLEND_ALPHA_OPAQUE (linux v6.18
 * drm_atomic_state_helper.c:254-255 __drm_atomic_helper_plane_state_reset; the property's default
 * drm_blend.c:618, "Current DRM assumption is that alpha is premultiplied", :551-554). Pre-multiplied with plane
 * alpha 1 is out.rgb = fg.rgb + (1 - fg.alpha) * bg.rgb (drm_blend.c:162-168); amdgpu takes the pixel's alpha for
 * an ARGB8888 plane in that mode, pre_multiplied_alpha true (amdgpu_dm_plane.c:100-138, v6.18). Per channel in
 * 8 bits, (1 - a) * bg rounded to the nearest; the hardware's own rounding is not known. The primary's X byte is
 * kept (XRGB8888 has no alpha; the scanout ignores it) */
static inline uint32_t pc_blend(uint32_t bg, uint32_t fg)
{
	const uint32_t a = fg >> 24;
	uint32_t o = bg & 0xff000000u;
	for (unsigned s = 0; s < 24; s += 8) {
		const uint32_t f = fg >> s & 0xffu, b = bg >> s & 0xffu;
#if PAD_CTL_MUTATION == 7       /* control: the colour taken as not premultiplied ("Coverage", drm_blend.c:170-175) */
		uint32_t c = (f * a + 127u) / 255u + (b * (255u - a) + 127u) / 255u;
#else
		uint32_t c = f + (b * (255u - a) + 127u) / 255u;
#endif
		o |= (c > 255u ? 255u : c) << s;
	}
	return o;
}

/* the overlay's ow x oh pixels (pitch opitch) composed over the primary copy buf (w x h, pitch pitch pixels) with
 * its top-left at (x, y) in the primary's pixels; the parts outside the primary's w x h are not on the copy (the
 * pitch's padding is left as copied) */
static inline void pc_compose(uint32_t *buf, unsigned w, unsigned h, unsigned pitch, const uint32_t *ov, unsigned ow,
                              unsigned oh, unsigned opitch, int x, int y)
{
#if PAD_CTL_MUTATION == 6       /* control: the overlay ignored */
	return;
#endif
#if PAD_CTL_MUTATION == 8       /* control: the overlay's place ignored */
	x = y = 0;
#endif
	for (unsigned oy = 0; oy < oh; oy++) {
		const long py = (long)y + (long)oy;
		if (py < 0 || py >= (long)h)
			continue;
		for (unsigned ox = 0; ox < ow; ox++) {
			const long px = (long)x + (long)ox;
			if (px < 0 || px >= (long)w)
				continue;
			uint32_t *d = buf + (size_t)py * pitch + (size_t)px;
			*d = pc_blend(*d, ov[(size_t)oy * opitch + ox]);
		}
	}
}

/* the launcher is about to draw into overlay buffer px (launcher.c, overlay_probe.h: after every
 * ariel_display_overlay_back): while a frame's overlay may still be read from it, that read is retaken */
static inline void pad_ctl_overlay_drawing(const void *px)
{
	if (px && __atomic_load_n(&g_pc.fr_state, __ATOMIC_ACQUIRE) == PC_FR_COPIED) {
		pthread_mutex_lock(&g_pc.mu);
		if (g_pc.fr_state == PC_FR_COPIED && g_pc.fr_ov.px == px)
			__atomic_store_n(&g_pc.fr_ov_moved, true, __ATOMIC_RELEASE);
		pthread_mutex_unlock(&g_pc.mu);
	}
}

static void *pc_frame_writer(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_pc.mu);
	for (;;) {
		while (g_pc.fr_state != PC_FR_COPIED)
			pthread_cond_wait(&g_pc.cv, &g_pc.mu);
		/* the staging copy is the writer's until the state moves on: the main loop copies only into an asked request */
		const unsigned n = g_pc.fr_n, w = g_pc.fr_w, h = g_pc.fr_h, pitch = g_pc.fr_pitch;
		const uint64_t len = g_pc.fr_len, copy_ns = g_pc.fr_copy_ns, ms = g_pc.fr_ms;
		uint8_t *buf = g_pc.fr_buf;
		const struct pad_ctl_plane ov = g_pc.fr_ov;
		char dir[sizeof g_pc.fr_dir];
		snprintf(dir, sizeof dir, "%s", g_pc.fr_dir);
		/* the overlay as the flip shows it: its front buffer read here, in the writer, then composed over the
		 * primary's copy (the draw path copies the primary only) */
		char ovs[160];
		bool compose = false;
		if (!ov.px || !ov.visible) {
			snprintf(ovs, sizeof ovs, "overlay off");
		} else if (ov.skip) {
			snprintf(ovs, sizeof ovs, "overlay %ux%u at (%d, %d) on but not composed (%s)", ov.w, ov.h, ov.x, ov.y,
			         ov.skip);
		} else {
			const uint64_t olen = (uint64_t)ov.w * ov.h * 4u;
			if (g_pc.fr_ovcap < olen) {
				free(g_pc.fr_ovbuf);
				g_pc.fr_ovbuf = malloc(olen);
				g_pc.fr_ovcap = g_pc.fr_ovbuf ? olen : 0;
			}
			compose = g_pc.fr_ovbuf != NULL;
			snprintf(ovs, sizeof ovs, compose ? "overlay %ux%u at (%d, %d) composed (premultiplied)" :
			         "overlay %ux%u at (%d, %d) on but not composed (no memory)", ov.w, ov.h, ov.x, ov.y);
		}
		uint32_t *const ovbuf = g_pc.fr_ovbuf;
		pthread_mutex_unlock(&g_pc.mu);
		if (compose) {
			for (unsigned y = 0; y < ov.h; y++)
				memcpy(ovbuf + (size_t)y * ov.w, ov.px + (size_t)y * ov.pitch_px, (size_t)ov.w * 4u);
#ifdef PAD_CTL_TEST_AFTER_OV_READ
			PAD_CTL_TEST_AFTER_OV_READ(ov.px);      /* pad_ctl_test: the launcher drawing into it during the read */
#endif
			pthread_mutex_lock(&g_pc.mu);
			const bool moved = __atomic_load_n(&g_pc.fr_ov_moved, __ATOMIC_ACQUIRE);
			if (moved && g_pc.fr_ov_tries < PC_FR_OV_TRIES) {
				/* the launcher drew into the buffer while it was read: the copy and the read retaken at the next flip */
				g_pc.fr_ov_tries++;
				__atomic_store_n(&g_pc.fr_state, PC_FR_ASKED, __ATOMIC_RELEASE);
				continue;
			}
			if (moved) {
				snprintf(g_pc.fr_result, sizeof g_pc.fr_result, "frame-%u: the overlay was drawn into while it was "
				         "read, %u times", n, PC_FR_OV_TRIES + 1u);
				__atomic_store_n(&g_pc.fr_state, PC_FR_FAILED, __ATOMIC_RELEASE);
				printf("[pad-control] frame-%u: not written, the overlay was drawn into while it was read (%u tries)\n",
				       n, PC_FR_OV_TRIES + 1u);
				fflush(stdout);
				continue;
			}
			pthread_mutex_unlock(&g_pc.mu);
			pc_compose((uint32_t *)buf, w, h, pitch, ovbuf, ov.w, ov.h, ov.w, ov.x, ov.y);
		}
		char path[sizeof dir + 32], txt[sizeof dir + 32], line[256];
		snprintf(path, sizeof path, "%s/frame-%u.bin", dir, n);
		snprintf(txt, sizeof txt, "%s/frame-%u.txt", dir, n);
		/* system/libs/videoout.c frame_fields: <file> <w> <h> <tiled|linear> <pitch px> <pixel format> <bytes> <ms> */
		snprintf(line, sizeof line, "frame-%u.bin %u %u linear %u %#llx %" PRIu64 " %" PRIu64 "\n", n, w, h, pitch,
		         PAD_CTL_PF, len, ms);
		bool ok = true;
		for (int f = 0; f < 2 && ok; f++) {
			const char *p = f ? txt : path;
			const uint8_t *src = f ? (const uint8_t *)line : buf;
			const uint64_t want = f ? strlen(line) : len;
			const int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
			uint64_t done = 0;
			while (fd >= 0 && done < want) {
				const ssize_t k = write(fd, src + done, want - done > (1u << 24) ? (1u << 24) : (size_t)(want - done));
				if (k <= 0)
					break;
				done += (uint64_t)k;
			}
			if (fd >= 0)
				close(fd);
			ok = fd >= 0 && done == want;
		}
		printf("[pad-control] frame-%u: %ux%u linear, %" PRIu64 " bytes copied by the launcher's loop in %.3f ms; %s; "
		       "%s\n", n, w, h, len, (double)copy_ns / 1e6, ovs, ok ? "written" : "not written");
		fflush(stdout);
		pthread_mutex_lock(&g_pc.mu);
		if (ok)
			snprintf(g_pc.fr_result, sizeof g_pc.fr_result, "%s %u %u linear %u %#llx %" PRIu64 " %" PRIu64
			         " copy_ms=%.3f", path, w, h, pitch, PAD_CTL_PF, len, ms, (double)copy_ns / 1e6);
		else
			snprintf(g_pc.fr_result, sizeof g_pc.fr_result, "frame-%u not written in %s", n, dir);
		__atomic_store_n(&g_pc.fr_state, ok ? PC_FR_DONE : PC_FR_FAILED, __ATOMIC_RELEASE);
	}
	return NULL;
}

static int pc_ops_frame_ask(const char *dir, unsigned *n, char *why, size_t why_n)
{
	pthread_mutex_lock(&g_pc.mu);
	int r = -1;
	if (g_pc.title_screen) {
		snprintf(why, why_n, "title on screen: not available");
	} else if (!dir || strlen(dir) >= sizeof g_pc.fr_dir) {
		snprintf(why, why_n, "no directory for the frame");
	} else if (g_pc.fr_state == PC_FR_ASKED || g_pc.fr_state == PC_FR_COPIED) {
		snprintf(why, why_n, "frame-%u still pending (%s)", g_pc.fr_n,
		         g_pc.fr_state == PC_FR_ASKED ? "no flip of the launcher since it was asked" : "being written");
	} else {
		pthread_t t;
		if (!g_pc.writer && !pthread_create(&t, NULL, pc_frame_writer, NULL)) {
			pthread_detach(t);
			g_pc.writer = true;
		}
		if (!g_pc.writer) {
			snprintf(why, why_n, "the frame writer thread cannot be started");
		} else {
			snprintf(g_pc.fr_dir, sizeof g_pc.fr_dir, "%s", dir);
			*n = ++g_pc.fr_n;
			g_pc.fr_result[0] = 0;
			g_pc.fr_ov_tries = 0;
			__atomic_store_n(&g_pc.fr_state, PC_FR_ASKED, __ATOMIC_RELEASE);
			r = 0;
		}
	}
	pthread_mutex_unlock(&g_pc.mu);
	return r;
}

static int pc_ops_frame_poll(unsigned n, char *out, size_t out_n)
{
	pthread_mutex_lock(&g_pc.mu);
	int r;
	if (!n || n != g_pc.fr_n) {
		snprintf(out, out_n, "frame-%u is not the last request", n);
		r = -1;
	} else if (g_pc.fr_state == PC_FR_ASKED || g_pc.fr_state == PC_FR_COPIED) {
		r = 0;
	} else {
		snprintf(out, out_n, "%s", g_pc.fr_result);
		r = g_pc.fr_state == PC_FR_DONE ? 1 : -1;
	}
	pthread_mutex_unlock(&g_pc.mu);
	return r;
}

/* the main loop, just before it flips buffer px (complete: drawn and checked): an asked request's copy, w x h at
 * pitch_px pixels a row, 4 bytes a pixel, and the overlay plane as that flip shows it (ov; NULL: none), read and
 * composed later by the writer. Nothing when no request is asked (one atomic load) */
static inline void pad_ctl_frame_copy(const void *px, unsigned w, unsigned h, unsigned pitch_px,
                                      const struct pad_ctl_plane *ov)
{
	if (__atomic_load_n(&g_pc.fr_state, __ATOMIC_ACQUIRE) != PC_FR_ASKED || !px || !w || !h || pitch_px < w)
		return;
	const uint64_t len = (uint64_t)pitch_px * 4u * h;
	pthread_mutex_lock(&g_pc.mu);
	if (g_pc.fr_state == PC_FR_ASKED) {
		if (g_pc.fr_cap < len) {
			free(g_pc.fr_buf);
			g_pc.fr_buf = malloc(len);
			g_pc.fr_cap = g_pc.fr_buf ? len : 0;
		}
		if (!g_pc.fr_buf) {
			snprintf(g_pc.fr_result, sizeof g_pc.fr_result, "frame-%u: no memory for a %" PRIu64 "-byte copy",
			         g_pc.fr_n, len);
			__atomic_store_n(&g_pc.fr_state, PC_FR_FAILED, __ATOMIC_RELEASE);
		} else {
			const uint64_t t0 = pc_mono_ns();
			memcpy(g_pc.fr_buf, px, len);
			g_pc.fr_copy_ns = pc_mono_ns() - t0;
			g_pc.fr_len = len;
			g_pc.fr_w = w, g_pc.fr_h = h, g_pc.fr_pitch = pitch_px;
			g_pc.fr_ms = (pc_mono_ns() - g_pc.t0) / 1000000ull;
			g_pc.fr_ov = ov ? *ov : (struct pad_ctl_plane){ .px = NULL };
			__atomic_store_n(&g_pc.fr_ov_moved, false, __ATOMIC_RELEASE);
			__atomic_store_n(&g_pc.fr_state, PC_FR_COPIED, __ATOMIC_RELEASE);
			pthread_cond_signal(&g_pc.cv);
		}
	}
	pthread_mutex_unlock(&g_pc.mu);
}

/* ---- the opt-in and the turn ---- */

static void pc_atexit(void)
{
	ariel_pad_control_cleanup();
}

/* --pad-control */
static inline void pad_ctl_want(void)
{
	g_pc.want = true;
}

static inline bool pad_ctl_open(void)
{
	return g_pc.open;
}

/* once a turn of the launcher's loops (the menu loop, title_loop): the opt-in, then the state for `status`, and a
 * frame asked while a title is on the screen refused */
static inline void pad_ctl_turn(const struct pad_ctl_view *v, uint64_t now_ns)
{
	if (!g_pc.t0)
		g_pc.t0 = now_ns ? now_ns : 1;
	if (!g_pc.open && !g_pc.tried && now_ns >= g_pc.next_check) {
		g_pc.next_check = now_ns + PAD_CTL_CHECK_NS;
#if PAD_CTL_MUTATION == 3       /* control: the file is not looked for */
		const bool file = false;
#else
		const bool file = !access(g_pc.file, F_OK);
#endif
		if (g_pc.want || file) {
			/* one line names the socket and why it opened: pad_control.c's "listening on" line with ops.opened */
			static char opened[200];
			snprintf(opened, sizeof opened, "%s (the launcher's channel; the real pad stays live: buttons OR'd, a "
			         "stick off rest wins)", g_pc.want ? "--pad-control" : g_pc.file);
			static const struct ariel_pad_control_ops ops = {
				.status = pc_ops_status, .end = pc_ops_end, .frame_ask = pc_ops_frame_ask,
				.frame_poll = pc_ops_frame_poll, .system_buttons = true, .reader = "the launcher",
				.opened = opened,
			};
			g_pc.tried = true;
			if (!ariel_pad_control_start(&ops, g_pc.idle_ms, g_pc.sock, sizeof g_pc.sock)) {
				g_pc.open = true;
				atexit(pc_atexit);
			} else {
				printf("[pad-control] the launcher's channel, asked by %s, not opened; not tried again until the "
				       "launcher starts again\n", g_pc.want ? "--pad-control" : g_pc.file);
			}
			fflush(stdout);
		}
	}
	if (!g_pc.open)
		return;
	char text[sizeof g_pc.status];
	pthread_mutex_lock(&g_pc.mu);
	pc_status_text(text, sizeof text, v, (double)(now_ns - g_pc.t0) / 1e9);
	memcpy(g_pc.status, text, sizeof text);
	g_pc.title_screen = !v->st;
	if (g_pc.title_screen && g_pc.fr_state == PC_FR_ASKED) {
		snprintf(g_pc.fr_result, sizeof g_pc.fr_result, "title on screen: not available");
		__atomic_store_n(&g_pc.fr_state, PC_FR_FAILED, __ATOMIC_RELEASE);
	}
	pthread_mutex_unlock(&g_pc.mu);
}

#endif
