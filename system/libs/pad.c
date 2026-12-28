// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libScePad over the SDK's pad library (sdk/include/ariel/pad.h). What a title sees,
 * with its sources and their ranks: research/clean-room/pad.md (the section numbers below are its).
 *
 * One SDK pad per process, opened at the first standard scePadOpen of the initial user and kept.
 * This layer keeps what the SDK does not: which ports are open and under which handle, whether
 * scePadInit was called, and the widening of the SDK's state to the PS5's 120-byte record (the
 * PS5-ALIGNMENT deviation "the pad state has only the PS5 layout's first fields"). The board's
 * controller has no motion sensor, light bar or adaptive triggers and its vibration has no output
 * yet: those calls check their arguments and have no effect (logged once each).
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include <ariel/pad.h>

#include "frame_ring.h"
#include "process.h"
#include "pad_control.h"
#include "pad_ps5.h"

/* error codes (AnyPS5 Pad.hpp:7-10, Export.cpp:37-43) */
#define PAD_ERROR_INVALID_ARG           ((int)0x80920001u)
#define PAD_ERROR_INVALID_HANDLE        ((int)0x80920003u)
#define PAD_ERROR_ALREADY_OPENED        ((int)0x80920004u)
#define PAD_ERROR_NOT_INITIALIZED       ((int)0x80920005u)
#define PAD_ERROR_DEVICE_NO_HANDLE      ((int)0x80920008u)
#define PAD_ERROR_INVALID_USER_ID       ((int)0x809b0001u)
#define PAD_ERROR_INVALID_PORT_INDEX    ((int)0x809b0003u)
#define PAD_ERROR_UNKNOWN_USER          ((int)0x809b0081u)

#define PAD_ERROR_FATAL                 ((int)0x809200ffu)      /* pad.md 4.2: the SDK pad had no memory */

/* PAD_CONTROL_MUTATION (test builds only, system/Makefile): 0 in every real build. 1 to 10: system/test_pad.c's
 * head; 11 to 34 each break one rule of this file, and test_pad must fail against each:
 * 11 a closed handle still accepted, 12 a port's handle given again at its next open, 13 ReadState
 * checking the handle before it writes the default record, 14 Read checking the handle before its
 * arguments, 15 an open port opened again, 16 the trigger command the mask does not select read, 17
 * another user's port opened, 18 a num above 64 cut to 64, 19 the user checked before the port type,
 * 20 every refused open logged, 21 the remote control's handle taken by the settings, 22
 * SetVibrationMode checking the handle before the mode, 23 the index checked before the user, 24 a
 * call's pointer checked before its handle, 25 the reads before scePadInit let through, 26 a VR
 * controller's port opened, 27 the SDK's pad not read while input is injected, 28 the SDK's pad closed
 * by scePadClose, 29 the SDK's pad opened again at each open, 30 the process start left out of the
 * records' time, 31 a setting's "no effect" line for the special port too, 32 one bound for the
 * refused opens of every code together, 33 a one-record Read given the oldest record, 34 the older ones
 * left queued after it. */
#ifndef PAD_CONTROL_MUTATION
#define PAD_CONTROL_MUTATION 0
#endif

/* g_lock: g_pad and everything below that is not const, here and in the rest of the file */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_inited;                   /* scePadInit was called */
static struct ariel_pad *g_pad;         /* the SDK pad, opened once, kept for the process */

/* ---- the ports (pad.md 2, 3) ----
 * A port is one kind of controller of one user; Ariel has one user, so each kind is one port at most.
 * k_port says what a kind is, g_port_handle which of them are open. */
enum { PORT_STANDARD, PORT_SPECIAL, PORT_REMOTE, PORTS };

#define USER_NONE   (-1)
#define USER_SYSTEM 0xff                /* the system's own user: the remote control is its */

/* the record of a port with nothing connected (pad.md 4.5, "default record"), and the remote's */
static const struct ps5_pad_data k_rest_record = {
	.left_x = ARIEL_PAD_STICK_REST, .left_y = ARIEL_PAD_STICK_REST,
	.right_x = ARIEL_PAD_STICK_REST, .right_y = ARIEL_PAD_STICK_REST,
	.orientation = { 0.0f, 0.0f, 0.0f, 1.0f },
	.acceleration = { 0.0f, 1.0f, 0.0f },
};
static const struct ps5_pad_data k_zero_record;

static const struct {
	int type;                       /* scePadOpen's port type */
	int user;                       /* whose port it is */
	bool type_is_users;             /* for any other user the type itself is refused */
	bool reads_only;                /* its handle serves the two reads and Close, nothing else */
	int32_t ext_class;              /* the class in the extended information */
	const struct ps5_pad_data *fixed;       /* what it always reads; NULL: the SDK's pad */
} k_port[PORTS] = {
	[PORT_STANDARD] = { .type = 0, .user = ARIEL_INITIAL_USER },
	[PORT_SPECIAL] = { .type = 2, .user = ARIEL_INITIAL_USER, .ext_class = -1, .fixed = &k_rest_record },
	[PORT_REMOTE] = { .type = 16, .user = USER_SYSTEM, .type_is_users = true, .reads_only = true,
			  .fixed = &k_zero_record },
};

static int g_port_handle[PORTS];        /* the open port's handle, 0 while it is closed */
static int g_last_handle;               /* handles count up from 1 for the whole run, none given twice */

/* title B opens its open port thousands of times in a run and is refused each time (pad.md 4.2), so
 * only the first refusals are logged: of each code its own first ones, or that habit would hide a
 * later refusal for another reason (P8) */
#define REFUSALS_LOGGED 8
static const int k_refusal[] = {        /* every error scePadOpen answers */
	PAD_ERROR_INVALID_ARG, PAD_ERROR_INVALID_USER_ID, PAD_ERROR_INVALID_PORT_INDEX, PAD_ERROR_UNKNOWN_USER,
	PAD_ERROR_ALREADY_OPENED, PAD_ERROR_FATAL,
};
#define REFUSAL_CODES (sizeof(k_refusal) / sizeof(k_refusal[0]))
static unsigned g_refusals[REFUSAL_CODES];      /* each counted up to one past the bound */

#define ONCE(what) \
	do { \
		static int once_; \
		if (!__atomic_exchange_n(&once_, 1, __ATOMIC_RELAXED)) \
			printf("[pad] %s: no effect on this controller (logged once)\n", what); \
	} while (0)

/* ---- the widening (spec, "The data record"; "Rest values without motion") ---- */

void ariel_pad_widen(const struct ariel_pad_data *s, uint64_t start_us, struct ps5_pad_data *d)
{
	memset(d, 0, sizeof(*d));
	d->buttons = s->buttons;
	d->left_x = s->left_x;
	d->left_y = s->left_y;
	d->right_x = s->right_x;
	d->right_y = s->right_y;
	d->l2 = s->l2;
	d->r2 = s->r2;
	d->orientation[3] = 1.0f;       /* identity quaternion x, y, z, w */
	d->acceleration[1] = 1.0f;      /* at rest, in g */
	d->connected = s->connected;
	/* the SDK stamps CLOCK_MONOTONIC us; the title's clock is process time (sceKernelGetProcessTime) */
	d->timestamp = s->timestamp > start_us ? s->timestamp - start_us : 0;
	d->connected_count = s->connected_count;
}

/* While the system's menu is over the title (the launcher's status page, frame_ring.h;
 * sdk/PROPOSAL-home-menu-over-title.md 3A) the controller is the system's: a record read now is
 * replaced by shadPS4's intercepted one (9ac8b23 pad.cpp ProcessStates; the bit pad.h:149, PS4's
 * libScePad, level 3, not confirmed on the PS5): buttons 0x80000000, sticks 128, orientation
 * identity, connected / timestamp / connected count kept, everything else zero. The events are
 * still consumed, so a button pressed in the menu does not reach the title afterwards. */
#define PAD_BUTTON_INTERCEPTED 0x80000000u

static const struct ps5_pad_data k_menu_record = {
	.buttons = PAD_BUTTON_INTERCEPTED,
	.left_x = ARIEL_PAD_STICK_REST, .left_y = ARIEL_PAD_STICK_REST,
	.right_x = ARIEL_PAD_STICK_REST, .right_y = ARIEL_PAD_STICK_REST,
	.orientation = { 0.0f, 0.0f, 0.0f, 1.0f },
};

static bool intercepted(void)
{
	return (ariel_system_flags(g_ariel.system_page) & ARIEL_SYS_UI_OVERLAID) != 0;
}

static void intercept(struct ps5_pad_data *d)
{
	const struct ps5_pad_data read = *d;
	memcpy(d, &k_menu_record, sizeof(*d));
	d->connected = read.connected;
	d->timestamp = read.timestamp;
	d->connected_count = read.connected_count;
}

/* ---- which port a call means ---- */

/* the port that (user, type, index) names, or scePadOpen's error for arguments that name none
 * (pad.md 4.2, rules 1 to 4: the type, no user, the index, the user) */
static int named_port(int user, int type, int index)
{
	if (PAD_CONTROL_MUTATION == 19 && user == USER_NONE)
		return PAD_ERROR_INVALID_USER_ID;
	if (PAD_CONTROL_MUTATION == 26 && (type == 3 || type == 4))
		type = k_port[PORT_SPECIAL].type;
	int port = 0;
	while (port < PORTS && (k_port[port].type != type || (k_port[port].type_is_users && k_port[port].user != user)))
		port++;
	if (port == PORTS)
		return PAD_ERROR_INVALID_ARG;
	if (PAD_CONTROL_MUTATION == 23 && index != 0)
		return PAD_ERROR_INVALID_PORT_INDEX;
	if (user == USER_NONE)
		return PAD_ERROR_INVALID_USER_ID;
	if (index != 0)
		return PAD_ERROR_INVALID_PORT_INDEX;
	if (user != k_port[port].user && PAD_CONTROL_MUTATION != 17)
		return PAD_ERROR_UNKNOWN_USER;
	return port;
}

/* the open port with this handle, or INVALID_HANDLE; g_lock held */
static int port_of_handle(int handle)
{
	for (int port = 0; handle > 0 && port < PORTS; port++)
		if (g_port_handle[port] == handle)
			return port;
	if (PAD_CONTROL_MUTATION == 11 && handle > 0 && handle <= g_last_handle)
		return PORT_STANDARD;
	return PAD_ERROR_INVALID_HANDLE;
}

/* what every call but Open, GetHandle, Close and the reads begins with: the port of a handle that may
 * be configured and asked about, else INVALID_HANDLE; then INVALID_ARG when a pointer the call needs
 * is null */
static int device_port(int handle, bool pointers)
{
	if (PAD_CONTROL_MUTATION == 24 && !pointers)
		return PAD_ERROR_INVALID_ARG;
	pthread_mutex_lock(&g_lock);
	int port = port_of_handle(handle);
	pthread_mutex_unlock(&g_lock);
	if (port < 0)
		return port;
	if (k_port[port].reads_only && PAD_CONTROL_MUTATION != 21)
		return PAD_ERROR_INVALID_HANDLE;
	return pointers ? port : PAD_ERROR_INVALID_ARG;
}

static bool inited(void)
{
	pthread_mutex_lock(&g_lock);
	bool yes = g_inited;
	pthread_mutex_unlock(&g_lock);
	return yes;
}

/* ---- the library and its ports ---- */

/* int scePadInit(void): no device is opened here (pad.md 4.1) */
int scePadInit(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	g_inited = true;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the SDK's pad behind the standard port, from the first open on; g_lock held */
static bool have_sdk_pad(void)
{
	if (g_pad && PAD_CONTROL_MUTATION != 29)
		return true;
	g_pad = ariel_pad_open(0);
	if (!g_pad)
		return false;
	struct ariel_pad_info info = { 0 };
	ariel_pad_get_info(g_pad, &info);
	printf("[pad] SDK pad open: %s\n", info.connected ? "a controller is connected" : "no controller connected");
	return true;
}

/* a new handle for a closed port, the error, or 0 when no handle value is left; g_lock held */
static int open_port(int port)
{
	if (g_port_handle[port] && PAD_CONTROL_MUTATION != 15)
		return PAD_ERROR_ALREADY_OPENED;
	if (!k_port[port].fixed && !have_sdk_pad())
		return PAD_ERROR_FATAL;
	if (g_last_handle == INT32_MAX)
		return 0;
	g_last_handle++;
	g_port_handle[port] = PAD_CONTROL_MUTATION == 12 ? port + 1 : g_last_handle;
	return g_port_handle[port];
}

/* which refusal with this code it is, from 1; past the bound always the same number. g_lock held */
static unsigned refusal_number(int code)
{
	size_t i = 0;
	while (i < REFUSAL_CODES - 1 && k_refusal[i] != code && PAD_CONTROL_MUTATION != 32)
		i++;
	if (g_refusals[i] <= REFUSALS_LOGGED)
		g_refusals[i]++;
	return g_refusals[i];
}

/* int scePadOpen(int userId, int type, int index, const void *param) (pad.md 4.2). param is not read;
 * whether the console wants scePadInit first is not known, so it is not checked. */
int scePadOpen(int user, int type, int index, const void *param)
{
	ARIEL_CALL("%#x, %d, %d, %p", (unsigned)user, type, index, param);
	int ret = named_port(user, type, index);
	pthread_mutex_lock(&g_lock);
	if (ret >= 0)
		ret = open_port(ret);
	const unsigned nth = ret < 0 ? refusal_number(ret) : 0;
	if (nth <= REFUSALS_LOGGED || PAD_CONTROL_MUTATION == 20)
		printf("[pad] open user %#x type %d -> %#x%s\n", (unsigned)user, type, (unsigned)ret,
		       nth == REFUSALS_LOGGED ? "; the later refusals with this code are not logged" : "");
	pthread_mutex_unlock(&g_lock);
	if (!ret) {     /* with the lock free: the run's summary takes it */
		ariel_stop("scePadOpen: every handle up to INT32_MAX given in this run (the console's answer is not known)\n");
		return PAD_ERROR_FATAL;         /* not reached */
	}
	return ret;
}

/* int scePadClose(int handle): the port is closed, its handle never valid again; the SDK's pad stays
 * open for the next one and for ariel_pad_home (pad.md 4.3) */
int scePadClose(int handle)
{
	ARIEL_CALL("%d", handle);
	pthread_mutex_lock(&g_lock);
	int port = port_of_handle(handle);
	if (port >= 0)
		g_port_handle[port] = 0;
	if (PAD_CONTROL_MUTATION == 28 && port == PORT_STANDARD) {
		ariel_pad_close(g_pad);
		g_pad = NULL;
	}
	pthread_mutex_unlock(&g_lock);
	return port < 0 ? port : 0;
}

/* int scePadGetHandle(int userId, int type, int index): one answer for a closed port and for
 * arguments that name no port (pad.md 4.4) */
int scePadGetHandle(int user, int type, int index)
{
	ARIEL_CALL("%#x, %d, %d", (unsigned)user, type, index);
	int port = named_port(user, type, index);
	pthread_mutex_lock(&g_lock);
	int handle = port < 0 ? 0 : g_port_handle[port];
	pthread_mutex_unlock(&g_lock);
	return handle ? handle : PAD_ERROR_DEVICE_NO_HANDLE;
}

/* for tests: as before scePadInit, every port closed. The SDK's pad is kept, and so is the count of the
 * handles, which holds for the whole run. */
void ariel_pad_lib_reset(void)
{
	pthread_mutex_lock(&g_lock);
	g_inited = false;
	memset(g_port_handle, 0, sizeof(g_port_handle));
	memset(g_refusals, 0, sizeof(g_refusals));
	pthread_mutex_unlock(&g_lock);
}

/* what the title got from the controller (ariel-run --run-for's summary; a line at each button
 * bit seen for the first time, so a run that ends at a trap still shows the author's input) */
static struct {
	unsigned records, pressed, presses, stick_lines;
	uint32_t seen, last;
	bool sticks_known;
	uint8_t sticks[4];              /* left x, y, right x, y of the last record read */
} g_seen;

/* the first PRESSES_LOGGED presses (bits down in this record, up in the one before), with t=
 * CLOCK_MONOTONIC (the clock of /proc/uptime with no suspend, as agc_submit.c's heartbeat): a
 * screen that waits for the user's input is told from a wait for the system by the press that
 * ends it (title A's start, 2026-11-24) */
#define PRESSES_LOGGED 64

/* the first STICK_LINES_LOGGED changes of the sticks the title read (a line when any of the four
 * values differs from the record before; the first record always gives one), t= as the press
 * lines: a stick sent with --pad-control is told read or not, and a run's log shows what the title
 * was given while it seemed not to move (title E, 2026-12-04). A real controller's jitter ends the
 * lines early; the bound keeps a long run's log small */
#define STICK_LINES_LOGGED 256

static void note_sticks(const struct ps5_pad_data *d)
{
#if PAD_CONTROL_MUTATION == 5
	return;                         /* the control of test_pad: the stick lines disabled */
#endif
	uint8_t v[4] = { d->left_x, d->left_y, d->right_x, d->right_y };
	if (g_seen.sticks_known && !memcmp(v, g_seen.sticks, sizeof(v)))
		return;
	g_seen.sticks_known = true;
	memcpy(g_seen.sticks, v, sizeof(v));
	if (g_seen.stick_lines >= STICK_LINES_LOGGED)
		return;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	printf("[pad] sticks L %u,%u R %u,%u (record %u) t=%.2f%s\n", v[0], v[1], v[2], v[3], g_seen.records,
	       (double)t.tv_sec + t.tv_nsec / 1e9,
	       ++g_seen.stick_lines == STICK_LINES_LOGGED ? "; the later changes are not logged" : "");
}

static void note(const struct ps5_pad_data *d)
{
	g_seen.records++;
	note_sticks(d);
	uint32_t down = d->buttons & ~g_seen.last;
	g_seen.last = d->buttons;
	if (down && g_seen.presses < PRESSES_LOGGED) {
		struct timespec t;
		clock_gettime(CLOCK_MONOTONIC, &t);
		if (++g_seen.presses == PRESSES_LOGGED)
			printf("[pad] press %#x (record %u) t=%.2f; the later presses are not logged\n", down,
			       g_seen.records, (double)t.tv_sec + t.tv_nsec / 1e9);
		else
			printf("[pad] press %#x (record %u) t=%.2f\n", down, g_seen.records,
			       (double)t.tv_sec + t.tv_nsec / 1e9);
	}
	if (!d->buttons)
		return;
	g_seen.pressed++;
	uint32_t fresh = d->buttons & ~g_seen.seen;
	if (fresh) {
		g_seen.seen |= fresh;
		printf("[pad] the title read button bit(s) %#x for the first time (record %u)\n", fresh, g_seen.records);
	}
}

/* ---- ariel-run --pad-control (libs/pad_control.h; sdk/PROPOSAL-scripted-input.md 2, 4) ----
 * While the channel is open, the standard port's reads give the injected state in place of the SDK
 * pad's: the SDK read still runs (it drains the device, so the real controller's input is dropped,
 * and its PS button still reaches ariel_pad_home), then its result is replaced before
 * ariel_pad_widen. The records: buttons and sticks from the channel, the triggers 0 or 255 for a
 * pressed L2 / R2 (pad.h: the L2 / R2 bits are set when the value is above 0), connected true,
 * connected_count 1, CLOCK_MONOTONIC stamps (the SDK's clock). scePadRead gives each change since
 * the previous read as one record, oldest first (the newest alone when one is asked: take_records),
 * and the latest state when none is queued, as the SDK queue does (sdk/src/pad.c ariel_pad_xlat_pop).
 * intercept() still wins while the system UI is overlaid, and only a record note() sees counts as read
 * by the title. */
static struct {
	bool active;
	struct ariel_pad_data cur;
	uint64_t cur_seq, seq;
	struct ariel_pad_data queue[ARIEL_PAD_QUEUE_MAX];
	uint64_t qseq[ARIEL_PAD_QUEUE_MAX];
	unsigned head, count;
	bool watching, hit;
	uint64_t watch_seq;
	unsigned hit_record;
	double hit_t;
} g_inj;

static uint64_t mono_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

void ariel_pad_inject_begin(void)
{
	pthread_mutex_lock(&g_lock);
	memset(&g_inj, 0, sizeof(g_inj));
	g_inj.cur.left_x = g_inj.cur.left_y = g_inj.cur.right_x = g_inj.cur.right_y = ARIEL_PAD_STICK_REST;
	g_inj.cur.connected = true;
	g_inj.cur.connected_count = 1;
	g_inj.cur.timestamp = mono_us();
	g_inj.cur_seq = g_inj.seq = 1;
	g_inj.active = true;
	pthread_mutex_unlock(&g_lock);
	printf("[pad-control] injection on (the --pad-control channel or a --pad-script): the title's pad reads come "
	       "from it; the real controller's input is ignored (its PS button still ends the run)\n");
}

bool ariel_pad_inject_active(void)
{
	pthread_mutex_lock(&g_lock);
	bool a = g_inj.active;
	pthread_mutex_unlock(&g_lock);
	return a;
}

uint64_t ariel_pad_inject_set(uint32_t buttons, const uint8_t sticks[4], bool watch)
{
	pthread_mutex_lock(&g_lock);
	struct ariel_pad_data *c = &g_inj.cur;
	if (c->buttons != buttons || c->left_x != sticks[0] || c->left_y != sticks[1] || c->right_x != sticks[2] ||
	    c->right_y != sticks[3]) {
		c->buttons = buttons;
		c->left_x = sticks[0], c->left_y = sticks[1], c->right_x = sticks[2], c->right_y = sticks[3];
		c->l2 = buttons & ARIEL_PAD_BUTTON_L2 ? 255 : 0;
		c->r2 = buttons & ARIEL_PAD_BUTTON_R2 ? 255 : 0;
		c->timestamp = mono_us();
		g_inj.cur_seq = ++g_inj.seq;
		if (g_inj.count == ARIEL_PAD_QUEUE_MAX) {       /* full: drop the oldest, as the SDK queue */
			g_inj.head = (g_inj.head + 1) % ARIEL_PAD_QUEUE_MAX;
			g_inj.count--;
		}
		unsigned i = (g_inj.head + g_inj.count++) % ARIEL_PAD_QUEUE_MAX;
		g_inj.queue[i] = *c;
		g_inj.qseq[i] = g_inj.cur_seq;
	}
	uint64_t seq = g_inj.cur_seq;
	if (watch) {    /* armed under the same lock: a read right after the change is not missed */
		g_inj.watching = true;
		g_inj.hit = false;
		g_inj.watch_seq = seq;
	}
	pthread_mutex_unlock(&g_lock);
	return seq;
}

void ariel_pad_inject_get(uint32_t *buttons, uint8_t sticks[4])
{
	pthread_mutex_lock(&g_lock);
	*buttons = g_inj.cur.buttons;
	sticks[0] = g_inj.cur.left_x, sticks[1] = g_inj.cur.left_y;
	sticks[2] = g_inj.cur.right_x, sticks[3] = g_inj.cur.right_y;
	pthread_mutex_unlock(&g_lock);
}

bool ariel_pad_inject_seen(unsigned *record, double *t)
{
	pthread_mutex_lock(&g_lock);
	bool hit = g_inj.hit;
	if (hit) {
		*record = g_inj.hit_record;
		*t = g_inj.hit_t;
	}
	pthread_mutex_unlock(&g_lock);
	return hit;
}

/* the records of the channel for scePadRead (under g_lock) */
static int inject_pop(struct ariel_pad_data *s, uint64_t *seq, int num)
{
	if (!g_inj.count) {
		s[0] = g_inj.cur;
		seq[0] = g_inj.cur_seq;
		return 1;
	}
	int n = 0;
	while (n < num && g_inj.count) {
		s[n] = g_inj.queue[g_inj.head];
		seq[n++] = g_inj.qseq[g_inj.head];
		g_inj.head = (g_inj.head + 1) % ARIEL_PAD_QUEUE_MAX;
		g_inj.count--;
	}
	return n;
}

/* a record of the channel the title read (note() saw it; under g_lock) */
static void inject_read(uint64_t seq)
{
	if (!g_inj.watching || g_inj.hit || seq < g_inj.watch_seq)
		return;
	g_inj.hit = true;
	g_inj.hit_record = g_seen.records;
	g_inj.hit_t = (double)mono_us() / 1e6;
}

unsigned ariel_pad_reads(void)
{
	pthread_mutex_lock(&g_lock);
	unsigned n = g_seen.records;
	pthread_mutex_unlock(&g_lock);
	return n;
}

/* the hook: the channel's state replaces the SDK pad's (PAD_CONTROL_MUTATION 1, a control of
 * test_pad: the hook disabled) */
static bool inject_on(void)
{
#if PAD_CONTROL_MUTATION == 1
	return false;
#else
	return g_inj.active;
#endif
}

/* the system's side of the controller (ariel-run): the Home (PS) button, never in the title's state;
 * the title's bits seen so far */
bool ariel_pad_home(uint32_t *seen)
{
	pthread_mutex_lock(&g_lock);
	bool home = g_pad && (ariel_pad_system_buttons(g_pad) & ARIEL_PAD_SYSTEM_HOME);
	if (seen)
		*seen = g_seen.seen;
	pthread_mutex_unlock(&g_lock);
	return home;
}

void ariel_pad_report(void)
{
	pthread_mutex_lock(&g_lock);
	printf("[run] pad: %u record(s) of the controller read by the title, %u with a button held; bits seen %#x\n",
	       g_seen.records, g_seen.pressed, g_seen.seen);
	pthread_mutex_unlock(&g_lock);
}

/* ---- the reads (pad.md 4.5 to 4.7) ---- */

/* The records of a read of num: num of them at most, oldest first; for a num of 1 the newest alone, the
 * older ones used up (pad.md 4.6). A title that asks one record at its own pace (title D, 40 times a
 * second) reads slower than a controller reports: given the oldest, it runs up to 64 records behind,
 * 1.6 s there. The cost: a press and its release both between two such reads are not seen.
 * PAD_CONTROL_MUTATION 33, 34. */
static int take_records(struct ariel_pad_data *snap, uint64_t *seq, int num, bool injected)
{
	const bool newest = num == 1 && PAD_CONTROL_MUTATION != 33;
	const int most = newest ? (int)ARIEL_PAD_QUEUE_MAX : num;
	if (newest && PAD_CONTROL_MUTATION == 34) {
		ariel_pad_read_state(g_pad, snap);
		if (injected)
			snap[0] = g_inj.cur, seq[0] = g_inj.cur_seq;
		return 1;
	}
	int n = injected ? inject_pop(snap, seq, most) : ariel_pad_read(g_pad, snap, most);
	if (newest && n > 1) {
		snap[0] = snap[n - 1];
		if (injected)
			seq[0] = seq[n - 1];
		n = 1;
	}
	return n;
}

/* the standard port: the device's snapshots into the title's records, num of them at most, or the
 * latest state alone when num is 0; how many were written. The SDK's pad is read even when the
 * channel or the menu replaces what it says: that drains the device and keeps its PS button fresh for
 * ariel_pad_home. g_lock held; nothing here waits (the SDK reads the device non-blocking). */
static int read_device(struct ps5_pad_data *out, int num)
{
	struct ariel_pad_data snap[ARIEL_PAD_QUEUE_MAX];
	uint64_t seq[ARIEL_PAD_QUEUE_MAX];
	const bool injected = inject_on(), menu = intercepted();
	int n = 1;
	if (PAD_CONTROL_MUTATION == 27 && injected)
		;
	else if (num)
		n = take_records(snap, seq, num, false);
	else
		ariel_pad_read_state(g_pad, snap);
	if (injected && num) {
		n = take_records(snap, seq, num, true);
	} else if (injected) {
		snap[0] = g_inj.cur;
		seq[0] = g_inj.cur_seq;
	}
	const uint64_t start = PAD_CONTROL_MUTATION == 30 ? 0 : ariel_process_start_us();
	for (int i = 0; i < n; i++) {
		ariel_pad_widen(&snap[i], start, &out[i]);
		if (menu) {             /* the system's: not read by the title, so not counted */
			intercept(&out[i]);
			continue;
		}
		note(&out[i]);
		if (injected)           /* after note(): it keeps the record number note() just made */
			inject_read(seq[i]);
	}
	return n;
}

/* a handle's records (num as above), or INVALID_HANDLE with nothing written; g_lock held */
static int read_handle(int handle, struct ps5_pad_data *out, int num)
{
	int port = port_of_handle(handle);
	if (port < 0)
		return port;
	if (!k_port[port].fixed)
		return read_device(out, num);
	memcpy(out, k_port[port].fixed, sizeof(*out));
	return 1;
}

/* int scePadReadState(int handle, ScePadData *data): the record is at its default before anything but
 * the pointer is checked, so the errors leave it there (pad.md 4.5) */
int scePadReadState(int handle, struct ps5_pad_data *data)
{
	ARIEL_CALL_HOT("%d, %p", handle, (void *)data);
	if (!data)
		return PAD_ERROR_INVALID_ARG;
	if (PAD_CONTROL_MUTATION != 13)
		memcpy(data, &k_rest_record, sizeof(*data));
	pthread_mutex_lock(&g_lock);
	int ret = PAD_ERROR_NOT_INITIALIZED;
	if (g_inited || PAD_CONTROL_MUTATION == 25)
		ret = read_handle(handle, data, 0);
	pthread_mutex_unlock(&g_lock);
	return ret < 0 ? ret : 0;
}

/* int scePadRead(int handle, ScePadData *data, int num): the count of records written, at least 1 and
 * at most num, a num of 1 giving the newest; nothing is written on an error (pad.md 4.6) */
int scePadRead(int handle, struct ps5_pad_data *data, int num)
{
	ARIEL_CALL_HOT("%d, %p, %d", handle, (void *)data, num);
	if (PAD_CONTROL_MUTATION == 18 && num > (int)ARIEL_PAD_QUEUE_MAX)
		num = (int)ARIEL_PAD_QUEUE_MAX;
	const bool args = data && num >= 1 && num <= (int)ARIEL_PAD_QUEUE_MAX;
	int ret;
	pthread_mutex_lock(&g_lock);
	if (!g_inited && PAD_CONTROL_MUTATION != 25)
		ret = PAD_ERROR_NOT_INITIALIZED;
	else if (PAD_CONTROL_MUTATION == 14 && port_of_handle(handle) < 0)
		ret = PAD_ERROR_INVALID_HANDLE;
	else if (!args)
		ret = PAD_ERROR_INVALID_ARG;
	else
		ret = read_handle(handle, data, num);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* The dead zones the PS5 reports for its controller: 13 / 13, measured on a PS5, firmware 13.40, as
 * reported to a retail title (research/libScePad-spec.md, scePadGetControllerInformation). Not the
 * board's device value (0, docs/BOARD-FACTS/input-and-display.md): no PS5 title sees 0, and title E
 * divides by it (its per-axis left-stick dead zone, eboot.bin+0x9755560, turns a centred axis into
 * 0 / 0 when the dead zone is 0). The title applies the zone; 13 on a stick that rests at exactly 128
 * only widens the centre. */
#define PS5_PAD_DEAD_ZONE 13u

/* int scePadGetControllerInformation(int handle, ScePadControllerInformation *info) (pad.md 4.8): all
 * 28 bytes written; the special port's are all 0. The connection type 0 is local, the device class 0
 * the standard controller; the touch pad is 0, not reported (P9). */
int scePadGetControllerInformation(int handle, struct ps5_pad_controller_info *info)
{
	ARIEL_CALL("%d, %p", handle, (void *)info);
	int port = device_port(handle, info != NULL);
	if (port < 0)
		return port;
	memset(info, 0, sizeof(*info));
	if (port != PORT_STANDARD)
		return 0;
	struct ariel_pad_info sdk = { 0 };
	pthread_mutex_lock(&g_lock);
	ariel_pad_get_info(g_pad, &sdk);
	if (inject_on()) {
		sdk.connected = true;
		sdk.connected_count = 1;
	}
	pthread_mutex_unlock(&g_lock);
	info->connected = sdk.connected;
	info->connected_count = sdk.connected_count;
	info->dead_zone_left = PAD_CONTROL_MUTATION == 6 ? sdk.dead_zone_left : PS5_PAD_DEAD_ZONE;
	info->dead_zone_right = PAD_CONTROL_MUTATION == 6 ? sdk.dead_zone_right : PS5_PAD_DEAD_ZONE;
	return 0;
}

/* ---- the settings (pad.md 4.9 to 4.11): checked, with no device part to act on ---- */

/* the end of a setting on port (or device_port's error): its line at the first success on the
 * standard port; a special port has no controller to say anything about */
#define SETTING_DONE(port, what) \
	do { \
		if ((port) == PORT_STANDARD || (PAD_CONTROL_MUTATION == 31 && (port) == PORT_SPECIAL)) \
			ONCE(what); \
		return (port) < 0 ? (port) : 0; \
	} while (0)

int scePadSetMotionSensorState(int handle, bool enable)
{
	ARIEL_CALL("%d, %d", handle, enable);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadSetMotionSensorState");
}

int scePadSetTiltCorrectionState(int handle, bool enable)
{
	ARIEL_CALL("%d, %d", handle, enable);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadSetTiltCorrectionState");
}

int scePadSetAngularVelocityDeadbandState(int handle, bool enable)
{
	ARIEL_CALL("%d, %d", handle, enable);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadSetAngularVelocityDeadbandState");
}

/* the arguments inferred: title C passes a handle and a bool */
int scePadSetAngularVelocityBiasCorrectionState(int handle, bool enable)
{
	ARIEL_CALL("%d, %d", handle, enable);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadSetAngularVelocityBiasCorrectionState");
}

int scePadResetOrientation(int handle)
{
	ARIEL_CALL("%d", handle);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadResetOrientation");
}

/* rgb: red, green, blue, one byte each; any colour is taken (the PS4's refusal of a dark one has no
 * PS5 source) */
int scePadSetLightBar(int handle, const uint8_t *rgb)
{
	ARIEL_CALL("%d, %p", handle, (const void *)rgb);
	int port = device_port(handle, rgb != NULL);
	SETTING_DONE(port, "scePadSetLightBar");
}

int scePadResetLightBar(int handle)
{
	ARIEL_CALL("%d", handle);
	int port = device_port(handle, true);
	SETTING_DONE(port, "scePadResetLightBar");
}

/* motors: the large one, the small one, 0 to 255; not kept, nothing reads them */
int scePadSetVibration(int handle, const uint8_t *motors)
{
	ARIEL_CALL_HOT("%d, %p", handle, (const void *)motors);
	int port = device_port(handle, motors != NULL);
	SETTING_DONE(port, "scePadSetVibration");
}

/* pad.md 4.10: a PS5 looks at the mode's lower bound before the handle; the upper bound, after it, is
 * not measured */
#define VIBRATION_MODES 5
int scePadSetVibrationMode(int handle, int mode)
{
	ARIEL_CALL("%d, %d", handle, mode);
	if (!inited())
		return PAD_ERROR_NOT_INITIALIZED;
	int port = device_port(handle, true);
	if (PAD_CONTROL_MUTATION == 22 && port < 0)
		return port;
	if (mode < 1)
		return PAD_ERROR_INVALID_ARG;
	if (port >= 0 && mode > VIBRATION_MODES)
		return PAD_ERROR_INVALID_ARG;
	SETTING_DONE(port, "scePadSetVibrationMode");
}

/* param (120 bytes, pad.md 4.11): the mask at 0 selects the commands to apply, each beginning with a
 * 32-bit mode; a command that is not selected may hold anything and is not looked at */
#define TRIGGER_MODE_MAX 6u
int scePadSetTriggerEffect(int handle, const uint8_t *param)
{
	static const struct { uint8_t mask, offset; } k_command[] = { { 0x1, 8 }, { 0x2, 64 } };  /* left, right */
	ARIEL_CALL_HOT("%d, %p", handle, (const void *)param);
	int port = device_port(handle, param != NULL);
	if (port == PORT_STANDARD) {
		unsigned left_over = param[0];
		for (size_t i = 0; i < sizeof(k_command) / sizeof(k_command[0]); i++) {
			bool selected = left_over & k_command[i].mask;
			left_over &= ~(unsigned)k_command[i].mask;
			uint32_t mode = 0;
			if (selected || PAD_CONTROL_MUTATION == 16)
				memcpy(&mode, param + k_command[i].offset, sizeof(mode));
			if (mode > TRIGGER_MODE_MAX)
				return PAD_ERROR_INVALID_ARG;
		}
		if (left_over)
			return PAD_ERROR_INVALID_ARG;
	}
	SETTING_DONE(port, "scePadSetTriggerEffect");
}

/* ---- the queries (pad.md 4.12) ---- */

/* state: the left and the right trigger's, both 0 with no adaptive triggers */
int scePadGetTriggerEffectState(int handle, int32_t *state)
{
	ARIEL_CALL_HOT("%d, %p", handle, (void *)state);
	if (!inited())
		return PAD_ERROR_NOT_INITIALIZED;
	int port = device_port(handle, state != NULL);
	if (port < 0)
		return port;
	state[0] = state[1] = 0;
	return 0;
}

int scePadIsRemoteController(int handle, bool *remote)
{
	ARIEL_CALL("%d, %p", handle, (void *)remote);
	int port = device_port(handle, remote != NULL);
	if (port < 0)
		return port;
	*remote = false;
	return 0;
}

int scePadDeviceClassGetExtendedInformation(int handle, struct ps5_pad_device_class_ext_info *info)
{
	ARIEL_CALL("%d, %p", handle, (void *)info);
	int port = device_port(handle, info != NULL);
	if (port < 0)
		return port;
	memset(info, 0, sizeof(*info));
	info->device_class = k_port[port].ext_class;
	return 0;
}

/* the class's own part of a record already read: the standard controller has none, so only whether the
 * record is of a connected one */
int scePadDeviceClassParseData(int handle, const struct ps5_pad_data *data, struct ps5_pad_device_class_data *out)
{
	ARIEL_CALL_HOT("%d, %p, %p", handle, (const void *)data, (void *)out);
	int port = device_port(handle, data && out);
	if (port < 0)
		return port;
	const bool valid = port == PORT_STANDARD && data->connected;
	memset(out, 0, sizeof(*out));
	out->data_valid = valid;
	return 0;
}
