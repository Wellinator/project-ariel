/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - pad: gamepad state in the PS5's pad model, read from evdev.
 * The model, the sources and the mapping: include/ariel/pad.h, sdk/PROPOSAL-input.md.
 */
#define _GNU_SOURCE
#include "ariel/pad.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ARIEL_PAD_SDL_MUTATION (test builds only: shell/Makefile, pad_sdl_test_mN): 0 in every real build;
 * 1..10 each plant one defect of the SDL database path that shell/pad_sdl_test.c must see. */
#ifndef ARIEL_PAD_SDL_MUTATION
#define ARIEL_PAD_SDL_MUTATION 0
#endif
#define SDL_MUT(k) (ARIEL_PAD_SDL_MUTATION == (k))

/* ARIEL_PAD_UHID_MUTATION (test builds only: shell/Makefile, pad_sony_test_bt_m1): 1 refuses every
 * node under /devices/virtual, as before Bluetooth HID pads were accepted. */
#ifndef ARIEL_PAD_UHID_MUTATION
#define ARIEL_PAD_UHID_MUTATION 0
#endif
#define UHID_MUT(k) (ARIEL_PAD_UHID_MUTATION == (k))

/* ---- The xpad table (sdk/PROPOSAL-input.md point 3; codes: input-event-codes.h) ---- */

struct key_map { uint16_t code; uint32_t bit; };

static const struct key_map xpad_keys[] = {
	{ BTN_SOUTH,  ARIEL_PAD_BUTTON_CROSS },     /* A, bottom */
	{ BTN_EAST,   ARIEL_PAD_BUTTON_CIRCLE },    /* B, right */
	{ BTN_NORTH,  ARIEL_PAD_BUTTON_SQUARE },    /* = BTN_X: X, left (xpad) */
	{ BTN_WEST,   ARIEL_PAD_BUTTON_TRIANGLE },  /* = BTN_Y: Y, top (xpad) */
	{ BTN_TL,     ARIEL_PAD_BUTTON_L1 },
	{ BTN_TR,     ARIEL_PAD_BUTTON_R1 },
	{ BTN_SELECT, ARIEL_PAD_BUTTON_TOUCH_PAD }, /* View (Kyty's choice) */
	{ BTN_START,  ARIEL_PAD_BUTTON_OPTIONS },   /* Menu */
	{ BTN_THUMBL, ARIEL_PAD_BUTTON_L3 },
	{ BTN_THUMBR, ARIEL_PAD_BUTTON_R3 },
};

/* ---- The playstation table (sdk/PROPOSAL-sony-pads.md 1A, 2A, 4A). Codes: Linux 6.18.62
 * drivers/hid/hid-playstation.c (HP) ps_gamepad_buttons[], HP:555-567, reported for the DualSense
 * at HP:1476-1488 and the DualShock 4 at HP:2441-2453. ---- */

static const struct key_map playstation_keys[] = {
	{ BTN_SOUTH,  ARIEL_PAD_BUTTON_CROSS },
	{ BTN_EAST,   ARIEL_PAD_BUTTON_CIRCLE },
	{ BTN_NORTH,  ARIEL_PAD_BUTTON_TRIANGLE },  /* the top: HP:556, unlike xpad */
	{ BTN_WEST,   ARIEL_PAD_BUTTON_SQUARE },    /* the left: HP:555 */
	{ BTN_TL,     ARIEL_PAD_BUTTON_L1 },
	{ BTN_TR,     ARIEL_PAD_BUTTON_R1 },
	{ BTN_TL2,    ARIEL_PAD_BUTTON_L2 },        /* the controller's own bit (2A) */
	{ BTN_TR2,    ARIEL_PAD_BUTTON_R2 },
	{ BTN_START,  ARIEL_PAD_BUTTON_OPTIONS },
	{ BTN_THUMBL, ARIEL_PAD_BUTTON_L3 },
	{ BTN_THUMBR, ARIEL_PAD_BUTTON_R3 },
};

/* The system's buttons, never in the title's state. */
static const struct key_map xpad_system[] = {
	{ BTN_MODE,   ARIEL_PAD_SYSTEM_HOME },
};

static const struct key_map playstation_system[] = {
	{ BTN_MODE,   ARIEL_PAD_SYSTEM_HOME },      /* PS */
	{ BTN_SELECT, ARIEL_PAD_SYSTEM_CREATE },    /* Create / Share (4A) */
};

/* The same axes on both drivers' gamepad nodes (HP:757-769). */
static const uint16_t pad_axes[] = {
	ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y,
};

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

struct pad_table {
	const char *driver;
	const struct key_map *keys;
	unsigned nkeys;
	const struct key_map *system;
	unsigned nsystem;
};

static const struct pad_table tables[] = {
	[ARIEL_PAD_TABLE_XPAD] = { "xpad", xpad_keys, ARRAY_LEN(xpad_keys),
	                           xpad_system, ARRAY_LEN(xpad_system) },
	[ARIEL_PAD_TABLE_PLAYSTATION] = { "playstation", playstation_keys,
	                                  ARRAY_LEN(playstation_keys), playstation_system,
	                                  ARRAY_LEN(playstation_system) },
};

int ariel_pad_table_for_driver(const char *driver)
{
	for (unsigned i = 0; driver && i < ARRAY_LEN(tables); i++)
		if (strcmp(driver, tables[i].driver) == 0)
			return (int)i;
	return -1;
}

static const struct pad_table *table_of(const struct ariel_pad_xlat *x)
{
	return (unsigned)x->table < ARRAY_LEN(tables) ? &tables[x->table] : &tables[0];
}

static void sdl_apply(struct ariel_pad_xlat *x, unsigned type, unsigned code, int32_t value);
static void sdl_fill(struct ariel_pad_xlat *x);
static void copy_cut(char *out, size_t len, const char *in);
static void sdl_clear_state(struct ariel_pad_sdl *m);

uint8_t ariel_pad_byte_from_playstation(int32_t v)
{
	return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* The settled offset of the board's Machenike G5 Pro, 0..255 scale (see ariel_pad_get_info). */
#define XPAD_G5_DEAD_ZONE 0u
/* The author's DualShock 4 (054c:09cc), the largest settled offset over 20 releases per stick in
 * run 20261219-222553-shell-pad (left 8, right 10; see ariel_pad_get_info). */
#define DS4_DEAD_ZONE_LEFT 8u
#define DS4_DEAD_ZONE_RIGHT 10u

uint8_t ariel_pad_stick_from_xpad(int32_t v)
{
	if (v < -32768) v = -32768;
	if (v > 32767) v = 32767;
	return (uint8_t)((v + 32768) >> 8);
}

/* xpad reports Y as the bitwise NOT of the controller's value, ~raw = -raw - 1 (Linux
 * drivers/input/joystick/xpad.c, xpad360_process_packet(), v6.12): rest 0 arrives as -1 (seen
 * on the board, docs/BOARD-FACTS/input-and-display.md). Adding 1 undoes the NOT into a plain negation, so rest
 * maps to 128 as on X, up to 0, down to 255. */
uint8_t ariel_pad_stick_y_from_xpad(int32_t v)
{
	return ariel_pad_stick_from_xpad(v >= 32767 ? 32767 : v + 1);
}

static uint8_t trigger_from_xpad(int32_t v)
{
	return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static int sign3(int32_t v)
{
	return v < 0 ? -1 : v > 0 ? 1 : 0;
}

static void set_bit_if(uint32_t *mask, uint32_t bit, bool on)
{
	if (on)
		*mask |= bit;
	else
		*mask &= ~bit;
}

/* ---- The translator ---- */

void ariel_pad_xlat_reset(struct ariel_pad_xlat *x)
{
	bool connected = x->cur.connected;
	uint8_t count = x->cur.connected_count;
	enum ariel_pad_table table = x->table;
	struct ariel_pad_sdl sdl = x->sdl;

	memset(x, 0, sizeof(*x));
	x->table = table;
	x->sdl = sdl;
	sdl_clear_state(&x->sdl);
	x->cur.left_x = x->cur.left_y = ARIEL_PAD_STICK_REST;
	x->cur.right_x = x->cur.right_y = ARIEL_PAD_STICK_REST;
	x->cur.connected = connected;
	x->cur.connected_count = count;
	x->last = x->cur;
}

void ariel_pad_xlat_set_sdl(struct ariel_pad_xlat *x, const struct ariel_pad_sdl *m)
{
	x->table = ARIEL_PAD_TABLE_SDL;
	x->sdl = *m;
	ariel_pad_xlat_reset(x);
}

void ariel_pad_xlat_apply(struct ariel_pad_xlat *x, unsigned type, unsigned code, int32_t value)
{
	struct ariel_pad_data *s = &x->cur;
	const struct pad_table *t = table_of(x);
	bool ps = x->table == ARIEL_PAD_TABLE_PLAYSTATION;

	if (x->table == ARIEL_PAD_TABLE_SDL) {
		sdl_apply(x, type, code, value);
		return;
	}
	if (type == EV_KEY) {
		for (unsigned i = 0; i < t->nsystem; i++) {
			if (t->system[i].code == code) {
				set_bit_if(&x->system_cur, t->system[i].bit, value != 0);
				return;
			}
		}
		for (unsigned i = 0; i < t->nkeys; i++) {
			if (t->keys[i].code == code) {
				set_bit_if(&s->buttons, t->keys[i].bit, value != 0);
				return;
			}
		}
		x->unmapped++;
		return;
	}
	if (type != EV_ABS)
		return;
	switch (code) {
	case ABS_X:  s->left_x  = ps ? ariel_pad_byte_from_playstation(value) : ariel_pad_stick_from_xpad(value); break;
	case ABS_Y:  s->left_y  = ps ? ariel_pad_byte_from_playstation(value) : ariel_pad_stick_y_from_xpad(value); break;
	case ABS_RX: s->right_x = ps ? ariel_pad_byte_from_playstation(value) : ariel_pad_stick_from_xpad(value); break;
	case ABS_RY: s->right_y = ps ? ariel_pad_byte_from_playstation(value) : ariel_pad_stick_y_from_xpad(value); break;
	case ABS_Z:
		/* playstation: the analog value only; the L2 bit is the controller's BTN_TL2 (2A) */
		s->l2 = ps ? ariel_pad_byte_from_playstation(value) : trigger_from_xpad(value);
		if (!ps)
			set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_L2, s->l2 > 0);
		break;
	case ABS_RZ:
		s->r2 = ps ? ariel_pad_byte_from_playstation(value) : trigger_from_xpad(value);
		if (!ps)
			set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_R2, s->r2 > 0);
		break;
	case ABS_HAT0X:
		x->hat_x = sign3(value);
		set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_LEFT, x->hat_x < 0);
		set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_RIGHT, x->hat_x > 0);
		break;
	case ABS_HAT0Y:
		x->hat_y = sign3(value);
		set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_UP, x->hat_y < 0);
		set_bit_if(&s->buttons, ARIEL_PAD_BUTTON_DOWN, x->hat_y > 0);
		break;
	default:
		x->unmapped++;
		break;
	}
}

static uint64_t event_us(const struct input_event *ev);

static void push(struct ariel_pad_xlat *x, const struct ariel_pad_data *s)
{
	if (x->count == ARIEL_PAD_QUEUE_MAX) {   /* full: drop the oldest */
		x->head = (x->head + 1) % ARIEL_PAD_QUEUE_MAX;
		x->count--;
	}
	x->queue[(x->head + x->count) % ARIEL_PAD_QUEUE_MAX] = *s;
	x->count++;
	x->last = *s;
}

void ariel_pad_xlat_commit(struct ariel_pad_xlat *x, uint64_t timestamp_us)
{
	if (x->table == ARIEL_PAD_TABLE_SDL)
		sdl_fill(x);   /* the PS5 state from SDL's outputs, once per report */
	x->cur.timestamp = timestamp_us;
	x->system = x->system_cur;
	push(x, &x->cur);
}

void ariel_pad_xlat_touch_set(struct ariel_pad_xlat *x, bool down, uint64_t timestamp_us)
{
	x->touch_down = down;
	/* the gamepad's next state carries the click too */
	set_bit_if(&x->cur.buttons, ARIEL_PAD_BUTTON_TOUCH_PAD, down);
	if (((x->last.buttons & ARIEL_PAD_BUTTON_TOUCH_PAD) != 0) == down)
		return;
	/* the last committed state with the click changed: a gamepad state half built (its
	 * SYN_REPORT not read yet) is never committed from here */
	struct ariel_pad_data s = x->last;
	set_bit_if(&s.buttons, ARIEL_PAD_BUTTON_TOUCH_PAD, down);
	s.timestamp = timestamp_us;
	push(x, &s);
}

int ariel_pad_xlat_touch_event(struct ariel_pad_xlat *x, const struct input_event *ev)
{
	if (ev->type == EV_SYN) {
		if (ev->code == SYN_DROPPED) {
			x->touch_dropping = true;
			return ARIEL_PAD_XLAT_NONE;
		}
		if (ev->code != SYN_REPORT)
			return ARIEL_PAD_XLAT_NONE;
		if (x->touch_dropping) {
			x->touch_dropping = false;
			return ARIEL_PAD_XLAT_RESYNC;
		}
		unsigned before = x->count;
		uint32_t was = x->last.buttons;
		ariel_pad_xlat_touch_set(x, x->touch_down, event_us(ev));
		return (x->count != before || x->last.buttons != was) ? ARIEL_PAD_XLAT_STATE
		                                                      : ARIEL_PAD_XLAT_NONE;
	}
	/* only the click for now; the contacts (ABS_MT_*) come with point 5 */
	if (!x->touch_dropping && ev->type == EV_KEY && ev->code == BTN_LEFT)
		x->touch_down = ev->value != 0;
	return ARIEL_PAD_XLAT_NONE;
}

static uint64_t event_us(const struct input_event *ev)
{
	return (uint64_t)ev->input_event_sec * 1000000u + (uint64_t)ev->input_event_usec;
}

int ariel_pad_xlat_event(struct ariel_pad_xlat *x, const struct input_event *ev)
{
	if (ev->type == EV_SYN) {
		if (ev->code == SYN_DROPPED) {
			x->dropping = true;
			return ARIEL_PAD_XLAT_NONE;
		}
		if (ev->code != SYN_REPORT)
			return ARIEL_PAD_XLAT_NONE;
		if (x->dropping) {
			x->dropping = false;
			return ARIEL_PAD_XLAT_RESYNC;
		}
		ariel_pad_xlat_commit(x, event_us(ev));
		return ARIEL_PAD_XLAT_STATE;
	}
	if (!x->dropping)
		ariel_pad_xlat_apply(x, ev->type, ev->code, ev->value);
	return ARIEL_PAD_XLAT_NONE;
}

int ariel_pad_xlat_pop(struct ariel_pad_xlat *x, struct ariel_pad_data *data, int num)
{
	if (num < 1)
		return 0;
	if (x->count == 0) {
		data[0] = x->last;
		return 1;
	}
	int n = 0;
	while (n < num && x->count > 0) {
		data[n++] = x->queue[x->head];
		x->head = (x->head + 1) % ARIEL_PAD_QUEUE_MAX;
		x->count--;
	}
	return n;
}

/* ---- The device check ---- */

static bool test_bit_ul(const unsigned long *bits, unsigned n)
{
	const unsigned w = 8 * sizeof(unsigned long);
	return (bits[n / w] >> (n % w)) & 1ul;
}

enum ariel_pad_device_class ariel_pad_classify(const unsigned long *evbits,
                                               const unsigned long *keybits,
                                               const unsigned long *absbits,
                                               const char *sysfs, const char *driver)
{
	if (!test_bit_ul(evbits, EV_KEY) || !test_bit_ul(evbits, EV_ABS) ||
	    !test_bit_ul(absbits, ABS_X))
		return ARIEL_PAD_DEVICE_NOT_A_PAD;
	const int table = ariel_pad_table_for_driver(driver);
	if (table >= 0) {
		/* a driver with a table: its own gamepad node has BTN_SOUTH (the Motion and Touchpad
		 * nodes do not, HP:907-955) */
		if (!test_bit_ul(keybits, BTN_SOUTH))
			return ARIEL_PAD_DEVICE_NOT_A_PAD;
	} else {
		/* any other (sdk/PROPOSAL-sdl-pads.md 1A): hid-input numbers a Joystick application's
		 * buttons from BTN_JOYSTICK, a Gamepad's from BTN_GAMEPAD (Linux 6.18.62
		 * drivers/hid/hid-input.c:767-784; the 16 codes of each block, input-event-codes.h) */
		bool key = false;
		for (unsigned i = 0; i < 16 && !key; i++)
			key = test_bit_ul(keybits, BTN_JOYSTICK + i) || test_bit_ul(keybits, BTN_GAMEPAD + i);
		if (!key)
			return ARIEL_PAD_DEVICE_NOT_A_PAD;
	}
	/* Virtual nodes are refused (uinput test pads, Steam's virtual pad), except a real HID device
	 * created by a kernel driver over Bluetooth's uhid (sysfs /devices/virtual/misc/uhid/... with a
	 * known driver table, such as the DualSense playstation driver). */
	if (strstr(sysfs, "/devices/virtual/") &&
	    (UHID_MUT(1) || !(table >= 0 && strstr(sysfs, "/misc/uhid/"))))
		return ARIEL_PAD_DEVICE_VIRTUAL;
	if (table < 0)
		return ARIEL_PAD_DEVICE_NO_TABLE;
	return ARIEL_PAD_DEVICE_OK;
}

/* The one decision point for which nodes go to the database (1A): only those of no driver table.
 * ariel_pad_classify_sdl and scan() both ask it (mutation 8 sends a table's pad too). */
static bool sdl_wants_db(enum ariel_pad_device_class c)
{
	return c == ARIEL_PAD_DEVICE_NO_TABLE || (SDL_MUT(8) && c == ARIEL_PAD_DEVICE_OK);
}

enum ariel_pad_device_class ariel_pad_classify_sdl(enum ariel_pad_device_class c, const char *db,
                                                   size_t len,
                                                   const struct ariel_pad_sdl_node *n,
                                                   struct ariel_pad_sdl *m)
{
	memset(m, 0, sizeof(*m));
	if (!sdl_wants_db(c))
		return c;   /* xpad and playstation keep their tables; the rest is refused as it was */
	if (!db)
		return ARIEL_PAD_DEVICE_NO_DATABASE;
	if (ariel_pad_sdl_match(m, db, len, n) == 0)
		return ARIEL_PAD_DEVICE_OK;
	return SDL_MUT(7) ? ARIEL_PAD_DEVICE_OK : ARIEL_PAD_DEVICE_NO_MAPPING;
}

const char *ariel_pad_device_class_name(enum ariel_pad_device_class c)
{
	switch (c) {
	case ARIEL_PAD_DEVICE_OK:         return "ok";
	case ARIEL_PAD_DEVICE_NOT_A_PAD:  return "not a pad";
	case ARIEL_PAD_DEVICE_VIRTUAL:    return "virtual";
	case ARIEL_PAD_DEVICE_NO_TABLE:   return "no mapping table for its driver";
	case ARIEL_PAD_DEVICE_NO_MAPPING: return "no mapping for its USB id";
	case ARIEL_PAD_DEVICE_NO_DATABASE: return "the pad database cannot be read";
	}
	return "?";
}

/* ---- SDL's controller database (sdk/PROPOSAL-sdl-pads.md; sources in include/ariel/pad.h).
 * S2 = SDL release-2.32.10 (5d249570) src/; the line numbers are its files'. An altered version of
 * SDL's code, not the original: its notice (zlib) is at the end of this file. ---- */

#define SDL_AXIS_MIN   (-32768)   /* S2 include/SDL_joystick.h SDL_JOYSTICK_AXIS_MIN / MAX */
#define SDL_AXIS_MAX   32767
#define SDL_BUS_VIRTUAL 0xFF      /* S2 joystick/SDL_sysjoystick.h:141 */

/* SDL's gamepad keys: the buttons in S3 SDL_gamepad.c:1581-1608's order (S2's 21 then SDL3's
 * misc2-6), the axes in S2 SDL_gamecontroller.c:833-841's. */
static const char *const sdl_buttons[] = {
	"a", "b", "x", "y", "back", "guide", "start", "leftstick", "rightstick", "leftshoulder",
	"rightshoulder", "dpup", "dpdown", "dpleft", "dpright", "misc1", "paddle1", "paddle2",
	"paddle3", "paddle4", "touchpad", "misc2", "misc3", "misc4", "misc5", "misc6",
};
enum { SDL_B_A, SDL_B_B, SDL_B_X, SDL_B_Y, SDL_B_BACK, SDL_B_GUIDE, SDL_B_START, SDL_B_LSTICK,
       SDL_B_RSTICK, SDL_B_LSHOULDER, SDL_B_RSHOULDER, SDL_B_DPUP, SDL_B_DPDOWN, SDL_B_DPLEFT,
       SDL_B_DPRIGHT, SDL_B_MISC1, SDL_B_TOUCHPAD = 20, SDL_B_COUNT = 26 };
static const char *const sdl_axes[] = {
	"leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger",
};
enum { SDL_A_LEFTX, SDL_A_LEFTY, SDL_A_RIGHTX, SDL_A_RIGHTY, SDL_A_LTRIGGER, SDL_A_RTRIGGER,
       SDL_A_COUNT };

/* Point 4's table (sdk/PROPOSAL-sdl-pads.md): SDL's button -> the PS5's bit. back, guide and
 * misc1 are handled in sdl_fill (the system side); paddle1-4 and misc2-6 give nothing. */
static const uint32_t sdl_button_bit[SDL_B_COUNT] = {
	[SDL_B_A] = ARIEL_PAD_BUTTON_CROSS,       [SDL_B_B] = ARIEL_PAD_BUTTON_CIRCLE,
	[SDL_B_X] = ARIEL_PAD_BUTTON_SQUARE,      [SDL_B_Y] = ARIEL_PAD_BUTTON_TRIANGLE,
	[SDL_B_START] = ARIEL_PAD_BUTTON_OPTIONS,
	[SDL_B_LSTICK] = ARIEL_PAD_BUTTON_L3,     [SDL_B_RSTICK] = ARIEL_PAD_BUTTON_R3,
	[SDL_B_LSHOULDER] = ARIEL_PAD_BUTTON_L1,  [SDL_B_RSHOULDER] = ARIEL_PAD_BUTTON_R1,
	[SDL_B_DPUP] = ARIEL_PAD_BUTTON_UP,       [SDL_B_DPDOWN] = ARIEL_PAD_BUTTON_DOWN,
	[SDL_B_DPLEFT] = ARIEL_PAD_BUTTON_LEFT,   [SDL_B_DPRIGHT] = ARIEL_PAD_BUTTON_RIGHT,
	[SDL_B_TOUCHPAD] = ARIEL_PAD_BUTTON_TOUCH_PAD,
};

uint16_t ariel_pad_sdl_crc16(uint16_t crc, const void *data, size_t len)
{
	/* S2 src/stdlib/SDL_crc16.c:36-55, as written there */
	const uint8_t *p = data;
	for (size_t i = 0; i < len; i++) {
		uint8_t r = (uint8_t)crc ^ p[i];
		uint16_t c = 0;
		for (int b = 0; b < 8; b++) {
			c = (uint16_t)((((c ^ r) & 1) ? 0xA001 : 0) ^ (c >> 1));
			r >>= 1;
		}
		crc = (uint16_t)(c ^ (crc >> 8));
	}
	return crc;
}

static void guid_put16(uint8_t *g, unsigned i, uint16_t v)
{
	if (SDL_MUT(1)) {   /* the defect: big-endian */
		g[2 * i] = (uint8_t)(v >> 8);
		g[2 * i + 1] = (uint8_t)v;
		return;
	}
	g[2 * i] = (uint8_t)v;   /* SDL_SwapLE16 into memory: little-endian */
	g[2 * i + 1] = (uint8_t)(v >> 8);
}

static uint16_t guid_get16(const uint8_t *g, unsigned i)
{
	return (uint16_t)(g[2 * i] | (g[2 * i + 1] << 8));
}

void ariel_pad_sdl_guid(const struct ariel_pad_sdl_node *n, uint8_t guid[16])
{
	uint16_t version = n->version;

	/* FixupDeviceInfoForMapping (S2 linux/SDL_sysjoystick.c:190-210) */
	if (n->vendor == 0x045e && n->product == 0x0b05 && n->version == 0x0903 &&
	    test_bit_ul(n->keybits, 0x2c0))
		version = 0x0902;   /* an Xbox Elite Series 2's first firmware */
	if (n->vendor == 0x3250 && (n->product == 0x1001 || n->product == 0x1002))
		version = 0;        /* Atari VCS controllers */

	/* SDL_CreateJoystickGUID (S2 SDL_joystick.c:2477-2519), vendor_name NULL, the product name
	 * EVIOCGNAME's whole string (linux/SDL_sysjoystick.c:313, 331) */
	memset(guid, 0, 16);
	const size_t len = strnlen(n->name, sizeof(n->name));
	const uint16_t crc = ariel_pad_sdl_crc16(0, n->name, len);
	guid_put16(guid, 0, n->bustype);
	guid_put16(guid, 1, crc);
	if (n->vendor) {
		guid_put16(guid, 2, n->vendor);
		guid_put16(guid, 4, n->product);
		guid_put16(guid, 6, version);   /* bytes 14, 15: the driver signature and data, 0 */
	} else {
		/* SDL_strlcpy(guid16, product_name, 12): 11 characters and a NUL */
		memcpy(guid + 4, n->name, len < 11 ? len : 11);
	}
}

/* SDL_GetJoystickGUIDInfo (S2 SDL_joystick.c:2260-2310): vendor, product, CRC of a GUID. */
static void guid_info(const uint8_t *g, uint16_t *vendor, uint16_t *product, uint16_t *crc)
{
	const uint16_t bus = guid_get16(g, 0);

	*vendor = *product = *crc = 0;
	if (bus < ' ' || bus == SDL_BUS_VIRTUAL) {
		*crc = guid_get16(g, 1);
		if (guid_get16(g, 3) == 0 && guid_get16(g, 5) == 0) {
			*vendor = guid_get16(g, 2);
			*product = guid_get16(g, 4);
		}
	}
}

/* One database entry: the stored GUID (CRC cleared) and its line, as SDL_PrivateAddMappingForGUID
 * keeps it (S2 SDL_gamecontroller.c:1252-1345). */
struct sdl_entry {
	uint8_t     guid[16];
	bool        has_crc;    /* the mapping carries 'crc:' */
	uint16_t    crc;
	const char *name;       /* NUL-terminated in the copied text */
	const char *mapping;    /* everything after the second comma */
};

/* SDL_PrivateMatchControllerMappingForGUID (S2 SDL_gamecontroller.c:691-741). */
static int sdl_find(const struct sdl_entry *e, int count, const uint8_t *guid_in,
                    bool match_version, bool exact_match_crc)
{
	static const uint8_t zero[16];
	uint8_t guid[16];
	uint16_t vendor, product, crc;
	int best = -1;

	memcpy(guid, guid_in, 16);
	guid_info(guid, &vendor, &product, &crc);
	guid[2] = guid[3] = 0;               /* SDL_SetJoystickGUIDCRC(&guid, 0) */
	if (!match_version)
		guid[12] = guid[13] = 0;         /* SDL_SetJoystickGUIDVersion(&guid, 0) */
	for (int i = 0; i < count; i++) {
		uint8_t mg[16];
		if (memcmp(e[i].guid, zero, 16) == 0)
			continue;
		memcpy(mg, e[i].guid, 16);
		if (!match_version)
			mg[12] = mg[13] = 0;
		if (memcmp(guid, mg, 16) != 0)
			continue;
		if (e[i].has_crc) {
			if (e[i].crc != crc)
				continue;                 /* the entry names another CRC */
			return i;                     /* an exact match, CRC included */
		} else if (crc && exact_match_crc) {
			return -1;
		}
		if (best < 0)
			best = i;
	}
	return best;
}

static unsigned hex_nibble(unsigned char c)
{
	/* S2 SDL_guid.c:52-70: an invalid character reads as 0 */
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return 0;
}

/* Whether a line is taken (S2 SDL_gamecontroller.c:1545-1559 the platform, the file's loader;
 * :1590-1623 the hint field, with no SDL hint set: its ':=' default, negated by '!'). */
static bool sdl_line_taken(const char *line)
{
	const char *tmp = strstr(line, "platform:");
	if (!tmp)
		return false;
	tmp += strlen("platform:");
	const char *comma = strchr(tmp, ',');
	if (!comma)
		return false;
	const size_t platform_len = (size_t)(comma - tmp) + 1;   /* the field and its NUL */
	if (platform_len + 1 >= 64)                               /* line_platform[64] */
		return false;
	if (!SDL_MUT(9) && (platform_len - 1 != strlen("Linux") ||
	                    strncasecmp(tmp, "Linux", platform_len - 1) != 0))
		return false;

	tmp = strstr(line, "hint:");
	if (tmp) {
		tmp += strlen("hint:");
		bool negate = false;
		if (*tmp == '!') {
			negate = true;
			tmp++;
		}
		while (*tmp && *tmp != ',' && *tmp != ':')
			tmp++;
		bool value = (tmp[0] == ':' && tmp[1] == '=') ? atoi(tmp + 2) != 0 : false;
		if (negate)
			value = !value;
		if (!value)
			return false;
	}
	return true;
}

/* One "key:value" of a mapping (S2 SDL_gamecontroller.c:938-1025), into m->bind with SDL's
 * indices; the indices are resolved to evdev codes by the caller. */
static void sdl_parse_element(struct ariel_pad_sdl *m, const char *key, const char *val)
{
	struct ariel_pad_sdl_bind b;
	char half_out = 0, half_in = 0;
	bool invert = false;
	int button = -1, axis = -1;

	memset(&b, 0, sizeof(b));
	if (*key == '+' || *key == '-')
		half_out = *key++;
	/* SDL_GameControllerGetAxisFromString skips one more sign (:848-850) */
	const char *akey = (*key == '+' || *key == '-') ? key + 1 : key;
	for (int i = 0; i < SDL_A_COUNT; i++)
		if (strcasecmp(akey, sdl_axes[i]) == 0)
			axis = i;
	for (int i = 0; i < SDL_B_COUNT && axis < 0; i++)
		if (strcasecmp(key, sdl_buttons[i]) == 0)
			button = i;
	if (axis >= 0) {
		b.out = (uint8_t)(ARIEL_PAD_SDL_OUT_AXIS + axis);
		if (axis == SDL_A_LTRIGGER || axis == SDL_A_RTRIGGER || half_out == '+') {
			b.out_min = 0;
			b.out_max = SDL_AXIS_MAX;
		} else if (half_out == '-') {
			b.out_min = 0;
			b.out_max = SDL_AXIS_MIN;
		} else {
			b.out_min = SDL_AXIS_MIN;
			b.out_max = SDL_AXIS_MAX;
		}
	} else if (button >= 0) {
		b.out = (uint8_t)button;
	} else {
		return;   /* "Unexpected controller element": platform, crc, type, ... */
	}

	if (*val == '+' || *val == '-')
		half_in = *val++;
	if (SDL_MUT(6))
		half_in = 0;   /* the defect: a half-axis read whole */
	const size_t vlen = strlen(val);
	if (vlen && val[vlen - 1] == '~' && !SDL_MUT(5))
		invert = true;
	if (val[0] == 'a' && val[1] >= '0' && val[1] <= '9') {
		b.in = ARIEL_PAD_SDL_IN_AXIS;
		b.code = (uint16_t)atoi(val + 1);   /* the index, resolved later */
		if (half_in == '+') {
			b.in_min = 0;
			b.in_max = SDL_AXIS_MAX;
		} else if (half_in == '-') {
			b.in_min = 0;
			b.in_max = SDL_AXIS_MIN;
		} else {
			b.in_min = SDL_AXIS_MIN;
			b.in_max = SDL_AXIS_MAX;
		}
		if (invert) {
			int32_t t = b.in_min;
			b.in_min = b.in_max;
			b.in_max = t;
		}
	} else if (val[0] == 'b' && val[1] >= '0' && val[1] <= '9') {
		b.in = ARIEL_PAD_SDL_IN_BUTTON;
		b.code = (uint16_t)atoi(val + 1);
	} else if (val[0] == 'h' && val[1] >= '0' && val[1] <= '9' && val[2] == '.' &&
	           val[3] >= '0' && val[3] <= '9') {
		b.in = ARIEL_PAD_SDL_IN_HAT;
		b.code = (uint16_t)atoi(val + 1);
		b.hat_mask = (uint8_t)atoi(val + 3);
	} else {
		return;   /* "Unexpected joystick element" */
	}
	if (b.out == SDL_B_TOUCHPAD)
		m->has_touchpad = true;
	if (m->nbinds < ARIEL_PAD_SDL_BINDS)
		m->bind[m->nbinds++] = b;
}

/* SDL_PrivateGameControllerParseControllerConfigString (S2 SDL_gamecontroller.c:1030-1078). */
static void sdl_parse_mapping(struct ariel_pad_sdl *m, const char *s)
{
	char key[20] = "", val[20] = "";
	bool in_key = true;
	unsigned i = 0;

	for (; *s; s++) {
		if (*s == ':') {
			i = 0;
			in_key = false;
		} else if (*s == ' ') {
		} else if (*s == ',') {
			i = 0;
			in_key = true;
			sdl_parse_element(m, key, val);
			memset(key, 0, sizeof(key));
			memset(val, 0, sizeof(val));
		} else {
			char *dst = in_key ? key : val;
			if (i >= sizeof(key) - 1)
				return;   /* "name too large": SDL stops the parse */
			dst[i++] = *s;
		}
	}
	if (key[0] || val[0])
		sdl_parse_element(m, key, val);
}

/* SDL's joystick layer on the node (S2 linux/SDL_sysjoystick.c:1228-1380): the button, hat and
 * axis index lists, and each pair's index resolved to its evdev code. */
static void sdl_resolve(struct ariel_pad_sdl *m, const struct ariel_pad_sdl_node *n)
{
	uint16_t buttons[KEY_CNT], hats[ARIEL_PAD_SDL_HATS], axes[ABS_CNT];
	unsigned nb = 0, nh = 0, na = 0;

	/* buttons: BTN_JOYSTICK..KEY_MAX - 1, then 0..BTN_JOYSTICK - 1 (:1279-1297) */
	if (SDL_MUT(3)) {   /* the defect: the keys below BTN_JOYSTICK first */
		for (unsigned c = 0; c < KEY_MAX; c++)
			if (test_bit_ul(n->keybits, c))
				buttons[nb++] = (uint16_t)c;
	} else {
		for (unsigned c = BTN_JOYSTICK; c < KEY_MAX; c++)
			if (test_bit_ul(n->keybits, c))
				buttons[nb++] = (uint16_t)c;
		for (unsigned c = 0; c < BTN_JOYSTICK; c++)
			if (test_bit_ul(n->keybits, c))
				buttons[nb++] = (uint16_t)c;
	}

	/* hats: each ABS_HAT pair that looks digital (GuessIfAxesAreDigitalHat :1228-1257, the
	 * SDL_HINT_LINUX_DIGITAL_HATS hint unset) */
	for (unsigned h = 0; h < ARIEL_PAD_SDL_HATS; h++) {
		const unsigned cx = ABS_HAT0X + 2 * h, cy = cx + 1;
		const struct input_absinfo *ax = test_bit_ul(n->absbits, cx) ? &n->abs[cx] : NULL;
		const struct input_absinfo *ay = test_bit_ul(n->absbits, cy) ? &n->abs[cy] : NULL;
		bool digital;
		if (!ax && !ay)
			digital = false;
		else if (SDL_MUT(4))
			digital = true;   /* the defect: any hat pair a hat */
		else if ((!ax || (ax->minimum == -1 && ax->maximum == 1)) &&
		         (!ay || (ay->minimum == -1 && ay->maximum == 1)))
			digital = true;
		else if ((!ax || (!ax->fuzz && !ax->flat && !ax->resolution)) &&
		         (!ay || (!ay->fuzz && !ay->flat && !ay->resolution)))
			digital = true;
		else
			digital = false;
		if (!digital)
			continue;
		m->hat_digital |= (uint8_t)(1u << h);
		hats[nh++] = (uint16_t)h;
		/* hat_correct (:1323-1327): the node's range, -1..1 for a missing axis */
		m->hat_min[h][0] = ax ? ax->minimum : -1;
		m->hat_max[h][0] = ax ? ax->maximum : 1;
		m->hat_min[h][1] = ay ? ay->minimum : -1;
		m->hat_max[h][1] = ay ? ay->maximum : 1;
	}

	/* axes: every other ABS code from 0 up to ABS_MAX - 1 (:1331-1371) */
	for (unsigned c = 0; c < ABS_MAX; c++) {
		if (c >= ABS_HAT0X && c <= ABS_HAT3Y && (m->hat_digital & (1u << ((c - ABS_HAT0X) / 2))))
			continue;
		if (!test_bit_ul(n->absbits, c))
			continue;
		axes[na++] = (uint16_t)c;
		m->axis_bits[c / (8 * sizeof(unsigned long))] |= 1ul << (c % (8 * sizeof(unsigned long)));
		m->abs_min[c] = n->abs[c].minimum;
		m->abs_max[c] = n->abs[c].maximum;
	}

	for (unsigned i = 0; i < m->nbinds; i++) {
		struct ariel_pad_sdl_bind *b = &m->bind[i];
		const unsigned idx = b->code;
		if (b->in == ARIEL_PAD_SDL_IN_BUTTON)
			b->code = idx < nb ? buttons[idx] : ARIEL_PAD_SDL_NO_INPUT;
		else if (b->in == ARIEL_PAD_SDL_IN_HAT)
			b->code = idx < nh ? hats[idx] : ARIEL_PAD_SDL_NO_INPUT;
		else
			b->code = idx < na ? axes[idx] : ARIEL_PAD_SDL_NO_INPUT;
	}

	/* 5A: the dead zone reported, the stick axes' flat on the 0..255 scale (flat * 255 / range,
	 * rounded; hid-generic's flat is range >> 4, hid-input.c:1450-1452, so 15 on 0..255) */
	for (unsigned i = 0; i < m->nbinds; i++) {
		const struct ariel_pad_sdl_bind *b = &m->bind[i];
		const int a = b->out - ARIEL_PAD_SDL_OUT_AXIS;
		if (b->in != ARIEL_PAD_SDL_IN_AXIS || b->code == ARIEL_PAD_SDL_NO_INPUT ||
		    a < SDL_A_LEFTX || a > SDL_A_RIGHTY)
			continue;
		const int64_t range = (int64_t)n->abs[b->code].maximum - n->abs[b->code].minimum;
		const int64_t flat = n->abs[b->code].flat;
		if (range <= 0 || flat <= 0)
			continue;
		int64_t dz = (flat * 255 * 2 + range) / (2 * range);
		if (dz > 255)
			dz = 255;
		uint8_t *out = a <= SDL_A_LEFTY ? &m->dead_zone_left : &m->dead_zone_right;
		if (dz > *out)
			*out = (uint8_t)dz;
	}
	sdl_clear_state(m);
}

int ariel_pad_sdl_match(struct ariel_pad_sdl *m, const char *db, size_t len,
                        const struct ariel_pad_sdl_node *n)
{
	memset(m, 0, sizeof(*m));
	if (!db || !n)
		return -ENOENT;
	char *text = malloc(len + 1);
	if (!text)
		return -ENOMEM;
	memcpy(text, db, len);
	text[len] = '\0';
	int lines = 1;
	for (size_t i = 0; i < len; i++)
		lines += text[i] == '\n';
	struct sdl_entry *e = calloc((size_t)lines, sizeof(*e));
	if (!e) {
		free(text);
		return -ENOMEM;
	}

	/* the file's lines in order, each added as SDL adds it */
	int count = 0;
	for (char *line = text; line < text + len;) {
		char *end = strchr(line, '\n');
		if (end)
			*end = '\0';
		else
			end = text + len;
		char *next = end + 1;
		if (!sdl_line_taken(line))
			goto next_line;
		char *c1 = strchr(line, ',');
		char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
		if (!c2)
			goto next_line;
		*c1 = '\0';
		if (!strcasecmp(line, "default") || !strcasecmp(line, "xinput"))
			goto next_line;   /* not a device's GUID; SDL's guesses are not used (1A) */
		struct sdl_entry ne;
		memset(&ne, 0, sizeof(ne));
		/* SDL_GUIDFromString (S2 SDL_guid.c:72-91) */
		size_t gl = strlen(line) & ~(size_t)1;
		for (size_t k = 0; k < gl && k / 2 < 16; k += 2)
			ne.guid[k / 2] = (uint8_t)(hex_nibble((unsigned char)line[k]) << 4 |
			                           hex_nibble((unsigned char)line[k + 1]));
		*c2 = '\0';
		ne.name = c1 + 1;
		ne.mapping = c2 + 1;
		/* the CRC into the mapping, cleared from the GUID (:1274-1304, 1331-1334) */
		uint16_t v, p, gcrc;
		guid_info(ne.guid, &v, &p, &gcrc);
		const char *cf = strstr(ne.mapping, "crc:");
		uint8_t lookup[16];
		memcpy(lookup, ne.guid, 16);
		if (gcrc) {
			ne.has_crc = true;
			ne.crc = gcrc;
		} else if (cf) {
			ne.has_crc = true;
			ne.crc = (uint16_t)strtol(cf + 4, NULL, 16);
			if (ne.crc) {
				lookup[2] = (uint8_t)ne.crc;
				lookup[3] = (uint8_t)(ne.crc >> 8);
			}
		}
		ne.guid[2] = ne.guid[3] = 0;
		/* the same GUID already added: its name and mapping replaced (:1306-1321) */
		int old = sdl_find(e, count, lookup, true, true);
		if (old >= 0) {
			e[old].name = ne.name;
			e[old].mapping = ne.mapping;
			e[old].has_crc = ne.has_crc;
			e[old].crc = ne.crc;
		} else {
			e[count++] = ne;
		}
next_line:
		line = next;
	}

	/* SDL_PrivateGetControllerMappingForGUID (:746-766): with the version, then without it when
	 * the GUID uses one (vendor and product non-zero, SDL_joystick.c:2670-2684) */
	uint8_t guid[16];
	uint16_t vendor, product, crc;
	ariel_pad_sdl_guid(n, guid);
	int found = sdl_find(e, count, guid, true, false);
	guid_info(guid, &vendor, &product, &crc);
	if (found < 0 && vendor && product && !SDL_MUT(2))
		found = sdl_find(e, count, guid, false, false);
	int ret = -ENOENT;
	if (found >= 0) {
		m->found = true;
		copy_cut(m->name, sizeof(m->name), e[found].name);
		sdl_parse_mapping(m, e[found].mapping);
		sdl_resolve(m, n);
		ret = 0;
	}
	free(e);
	free(text);
	return ret;
}

char *ariel_pad_sdl_read_db(const char *path, size_t *len)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return NULL;
	struct stat st;
	if (fstat(fd, &st) < 0) {
		const int e = errno;
		close(fd);
		errno = e;
		return NULL;
	}
	if (st.st_size < 0 || st.st_size > (16 << 20)) {   /* the image's file is ~159 KB */
		close(fd);
		errno = EFBIG;
		return NULL;
	}
	char *buf = malloc((size_t)st.st_size + 1);
	if (!buf) {
		close(fd);
		errno = ENOMEM;
		return NULL;
	}
	size_t got = 0;
	while (got < (size_t)st.st_size) {
		ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0) {
			/* a read error, or the file shorter than fstat said: no truncated list */
			const int e = r < 0 ? errno : EIO;
			free(buf);
			close(fd);
			errno = e;
			return NULL;
		}
		got += (size_t)r;
	}
	close(fd);
	buf[got] = '\0';
	*len = got;
	return buf;
}

/* AxisCorrect without SDL's dead-zone hint (S2 linux/SDL_sysjoystick.c:1351-1355, 1841-1874):
 * SDL's float arithmetic, then the floor. */
static int16_t sdl_axis_correct(int32_t min, int32_t max, int32_t value)
{
	int v = value;
	if (min != max) {
		const float scale = (float)(SDL_AXIS_MAX - SDL_AXIS_MIN) / (float)(max - min);
		const float f = (float)(value - min) * scale + (float)SDL_AXIS_MIN + 0.5f;
		v = (int)f;
		if ((float)v > f)
			v--;   /* floorf, without libm */
	}
	if (v < SDL_AXIS_MIN)
		return SDL_AXIS_MIN;
	if (v > SDL_AXIS_MAX)
		return SDL_AXIS_MAX;
	return (int16_t)v;
}

static void sdl_clear_state(struct ariel_pad_sdl *m)
{
	memset(m->keys, 0, sizeof(m->keys));
	memset(m->axis, 0, sizeof(m->axis));
	memset(m->hat, 0, sizeof(m->hat));
	memset(m->hat_pos, 1, sizeof(m->hat_pos));   /* centred (allocate_hatdata, :1202-1205) */
}

void ariel_pad_sdl_input(struct ariel_pad_sdl *m, unsigned type, unsigned code, int32_t value)
{
	const unsigned w = 8 * sizeof(unsigned long);

	if (type == EV_KEY && code < KEY_CNT) {
		if (value)
			m->keys[code / w] |= 1ul << (code % w);
		else
			m->keys[code / w] &= ~(1ul << (code % w));
		return;
	}
	if (type != EV_ABS || code >= ABS_CNT)
		return;
	if (code >= ABS_HAT0X && code <= ABS_HAT3Y &&
	    (m->hat_digital & (1u << ((code - ABS_HAT0X) / 2)))) {
		/* HandleHat with SDL_HINT_LINUX_HAT_DEADZONES' default, on (S2 :1785-1830, :1239) */
		static const uint8_t position_map[3][3] = {
			{ 0x09, 0x01, 0x03 },   /* LEFTUP, UP, RIGHTUP (S2 include/SDL_joystick.h:874-882) */
			{ 0x08, 0x00, 0x02 },   /* LEFT, CENTERED, RIGHT */
			{ 0x0c, 0x04, 0x06 },   /* LEFTDOWN, DOWN, RIGHTDOWN */
		};
		const unsigned h = (code - ABS_HAT0X) / 2, axis = code % 2;
		int v;
		if (value < 0) {
			if (value <= m->hat_min[h][axis]) {
				m->hat_min[h][axis] = value;
				v = 0;
			} else {
				v = value < m->hat_min[h][axis] / 3 ? 0 : 1;
			}
		} else if (value > 0) {
			if (value >= m->hat_max[h][axis]) {
				m->hat_max[h][axis] = value;
				v = 2;
			} else {
				v = value > m->hat_max[h][axis] / 3 ? 2 : 1;
			}
		} else {
			v = 1;
		}
		if (v != m->hat_pos[h][axis]) {
			m->hat_pos[h][axis] = (uint8_t)v;
			m->hat[h] = position_map[m->hat_pos[h][1]][m->hat_pos[h][0]];
		}
		return;
	}
	if (test_bit_ul(m->axis_bits, code))
		m->axis[code] = sdl_axis_correct(m->abs_min[code], m->abs_max[code], value);
}

static int32_t sdl_bind_axis_in(const struct ariel_pad_sdl *m, const struct ariel_pad_sdl_bind *b)
{
	return b->code == ARIEL_PAD_SDL_NO_INPUT ? 0 : m->axis[b->code];   /* SDL_JoystickGetAxis */
}

static bool sdl_bind_pressed(const struct ariel_pad_sdl *m, const struct ariel_pad_sdl_bind *b)
{
	if (b->code == ARIEL_PAD_SDL_NO_INPUT)
		return false;
	if (b->in == ARIEL_PAD_SDL_IN_BUTTON)
		return test_bit_ul(m->keys, b->code);
	return (m->hat[b->code] & b->hat_mask) != 0;
}

bool ariel_pad_sdl_button(const struct ariel_pad_sdl *m, unsigned button)
{
	/* SDL_GameControllerGetButton (S2 SDL_gamecontroller.c:2373-2400) */
	bool r = false;
	for (unsigned i = 0; i < m->nbinds; i++) {
		const struct ariel_pad_sdl_bind *b = &m->bind[i];
		if (b->out != button || (b->code == ARIEL_PAD_SDL_NO_INPUT && !SDL_MUT(10)))
			continue;   /* an input the node lacks gives nothing (SDL reads it as 0: a full-range
			             * axis at 0 is past its midpoint, a button held for good; mutation 10
			             * restores that) */
		if (b->in == ARIEL_PAD_SDL_IN_AXIS) {
			const int32_t value = sdl_bind_axis_in(m, b);
			const int32_t threshold = b->in_min + (b->in_max - b->in_min) / 2;
			if (b->in_min < b->in_max) {
				if (value >= b->in_min && value <= b->in_max)
					r |= value >= threshold;
			} else if (value >= b->in_max && value <= b->in_min) {
				r |= value <= threshold;
			}
		} else {
			r |= sdl_bind_pressed(m, b);
		}
	}
	return r;
}

int16_t ariel_pad_sdl_axis(const struct ariel_pad_sdl *m, unsigned axis)
{
	/* SDL_GameControllerGetAxis (S2 SDL_gamecontroller.c:2276-2333) */
	for (unsigned i = 0; i < m->nbinds; i++) {
		const struct ariel_pad_sdl_bind *b = &m->bind[i];
		if (b->out != ARIEL_PAD_SDL_OUT_AXIS + axis ||
		    (b->code == ARIEL_PAD_SDL_NO_INPUT && !SDL_MUT(10)))
			continue;   /* an input the node lacks gives nothing (SDL reads it as 0: a trigger
			             * half pressed, its L2 / R2 bit held; mutation 10 restores that) */
		int32_t value = 0;
		if (b->in == ARIEL_PAD_SDL_IN_AXIS) {
			value = sdl_bind_axis_in(m, b);
			const bool valid = b->in_min < b->in_max
			                   ? (value >= b->in_min && value <= b->in_max)
			                   : (value >= b->in_max && value <= b->in_min);
			if (!valid) {
				value = 0;
			} else if (b->in_min != b->out_min || b->in_max != b->out_max) {
				const float nv = (float)(value - b->in_min) / (float)(b->in_max - b->in_min);
				value = b->out_min + (int32_t)(nv * (float)(b->out_max - b->out_min));
			}
		} else if (sdl_bind_pressed(m, b)) {
			value = b->out_max;
		}
		const bool out_ok = b->out_min < b->out_max
		                    ? (value >= b->out_min && value <= b->out_max)
		                    : (value >= b->out_max && value <= b->out_min);
		if (value != 0 && out_ok)
			return (int16_t)value;   /* a zero lets another pair give a value */
	}
	return 0;
}

static void sdl_apply(struct ariel_pad_xlat *x, unsigned type, unsigned code, int32_t value)
{
	struct ariel_pad_sdl *m = &x->sdl;

	if (type != EV_KEY && type != EV_ABS)
		return;
	ariel_pad_sdl_input(m, type, code, value);
	for (unsigned i = 0; i < m->nbinds; i++) {
		const struct ariel_pad_sdl_bind *b = &m->bind[i];
		if (b->code == ARIEL_PAD_SDL_NO_INPUT)
			continue;
		if (type == EV_KEY ? (b->in == ARIEL_PAD_SDL_IN_BUTTON && b->code == code)
		                   : ((b->in == ARIEL_PAD_SDL_IN_AXIS && b->code == code) ||
		                      (b->in == ARIEL_PAD_SDL_IN_HAT && code >= ABS_HAT0X &&
		                       code <= ABS_HAT3Y && b->code == (code - ABS_HAT0X) / 2)))
			return;
	}
	x->unmapped++;
}

/* The PS5 state from SDL's outputs (point 4's table). */
static void sdl_fill(struct ariel_pad_xlat *x)
{
	const struct ariel_pad_sdl *m = &x->sdl;
	struct ariel_pad_data *s = &x->cur;
	uint32_t buttons = 0, system = 0;

	for (unsigned i = 0; i < SDL_B_COUNT; i++) {
		if (!ariel_pad_sdl_button(m, i))
			continue;
		buttons |= sdl_button_bit[i];
		if (i == SDL_B_GUIDE)
			system |= ARIEL_PAD_SYSTEM_HOME;
		else if (i == SDL_B_MISC1)
			system |= ARIEL_PAD_SYSTEM_CREATE;
		else if (i == SDL_B_BACK) {
			/* xpad's View (Kyty's choice) unless the pad has its own touch pad: then
			 * Share, as a Sony pad's Create */
			if (m->has_touchpad)
				system |= ARIEL_PAD_SYSTEM_CREATE;
			else
				buttons |= ARIEL_PAD_BUTTON_TOUCH_PAD;
		}
	}
	/* sticks: SDL's -32768..32767 (down and right positive) through xpad's byte rule; up 0 */
	s->left_x = ariel_pad_stick_from_xpad(ariel_pad_sdl_axis(m, SDL_A_LEFTX));
	s->left_y = ariel_pad_stick_from_xpad(ariel_pad_sdl_axis(m, SDL_A_LEFTY));
	s->right_x = ariel_pad_stick_from_xpad(ariel_pad_sdl_axis(m, SDL_A_RIGHTX));
	s->right_y = ariel_pad_stick_from_xpad(ariel_pad_sdl_axis(m, SDL_A_RIGHTY));
	/* triggers: SDL's 0..32767 to 0..255 (>> 7: 32767 -> 255), the bits above 0 as xpad's */
	const int16_t lt = ariel_pad_sdl_axis(m, SDL_A_LTRIGGER);
	const int16_t rt = ariel_pad_sdl_axis(m, SDL_A_RTRIGGER);
	s->l2 = (uint8_t)(lt > 0 ? lt >> 7 : 0);
	s->r2 = (uint8_t)(rt > 0 ? rt >> 7 : 0);
	if (s->l2)
		buttons |= ARIEL_PAD_BUTTON_L2;
	if (s->r2)
		buttons |= ARIEL_PAD_BUTTON_R2;
	s->buttons = buttons;
	x->system_cur = system;
}

/* ---- The device ---- */

#define RESCAN_US   1000000u
#define MAX_EVENT   256

struct ariel_pad {
	int      index;
	int      fd;
	int      event_num;            /* N of /dev/input/eventN, -1 when none */
	int      tfd;                  /* the sibling Touchpad node (playstation), -1 when none */
	uint64_t last_scan_us;
	bool     scanned;
	bool     warned[MAX_EVENT];    /* one message per refused gamepad */
	struct sdl_seen {              /* the database's last word on a no-table node, so the file
	                                * is not read again each rescan for the same device */
		bool     valid, listed;
		uint8_t  guid[16];
	} sdl_seen[MAX_EVENT];
	struct ariel_pad_device device; /* zero while fd < 0 */
	struct ariel_pad_xlat x;
};

static uint64_t now_us(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int cmp_int(const void *a, const void *b)
{
	return *(const int *)a - *(const int *)b;
}

static void copy_cut(char *out, size_t len, const char *in)
{
	size_t l = in ? strnlen(in, len - 1) : 0;
	memcpy(out, in ? in : "", l);
	memset(out + l, 0, len - l);
}

void ariel_pad_device_fill(struct ariel_pad_device *d, uint16_t bustype, uint16_t vendor,
                           uint16_t product, uint16_t version, const char *name,
                           const char *driver)
{
	memset(d, 0, sizeof(*d));
	d->bustype = bustype;
	d->vendor = vendor;
	d->product = product;
	d->version = version;
	copy_cut(d->name, sizeof(d->name), name);
	copy_cut(d->driver, sizeof(d->driver), driver);
}

static void device_driver(int n, char *out, size_t len)
{
	char path[96], link[PATH_MAX];

	out[0] = '\0';
	snprintf(path, sizeof(path), "/sys/class/input/event%d/device/device/driver", n);
	ssize_t r = readlink(path, link, sizeof(link) - 1);
	if (r <= 0)
		return;
	link[r] = '\0';
	const char *base = strrchr(link, '/');
	base = base ? base + 1 : link;
	size_t l = strlen(base);
	if (l >= len)
		l = len - 1;   /* driver names are short; a longer one cannot match a table */
	memcpy(out, base, l);
	out[l] = '\0';
}

/* The whole state from the device: after opening and after SYN_DROPPED. */
static void resync(struct ariel_pad *p, uint64_t timestamp_us)
{
	unsigned long keys[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	struct ariel_pad_xlat *x = &p->x;
	const struct pad_table *t = table_of(x);

	if (x->table == ARIEL_PAD_TABLE_SDL) {
		/* PollAllValues (S2 linux/SDL_sysjoystick.c:1876-1930): the axes, the digital hats, the
		 * keys; only the keys a pair reads matter to the state */
		const struct ariel_pad_sdl *m = &x->sdl;
		for (unsigned c = 0; c < ABS_MAX; c++) {
			const bool hat = c >= ABS_HAT0X && c <= ABS_HAT3Y &&
			                 (m->hat_digital & (1u << ((c - ABS_HAT0X) / 2)));
			struct input_absinfo ai;
			if ((hat || test_bit_ul(m->axis_bits, c)) && ioctl(p->fd, EVIOCGABS(c), &ai) >= 0)
				ariel_pad_xlat_apply(x, EV_ABS, c, ai.value);
		}
		if (ioctl(p->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0)
			for (unsigned i = 0; i < m->nbinds; i++)
				if (m->bind[i].in == ARIEL_PAD_SDL_IN_BUTTON &&
				    m->bind[i].code != ARIEL_PAD_SDL_NO_INPUT)
					ariel_pad_xlat_apply(x, EV_KEY, m->bind[i].code,
					                     test_bit_ul(keys, m->bind[i].code));
		ariel_pad_xlat_commit(x, timestamp_us);
		return;
	}
	if (ioctl(p->fd, EVIOCGKEY(sizeof(keys)), keys) >= 0) {
		for (unsigned i = 0; i < t->nkeys; i++)
			ariel_pad_xlat_apply(x, EV_KEY, t->keys[i].code,
			                     test_bit_ul(keys, t->keys[i].code));
		for (unsigned i = 0; i < t->nsystem; i++)
			ariel_pad_xlat_apply(x, EV_KEY, t->system[i].code,
			                     test_bit_ul(keys, t->system[i].code));
	}
	for (unsigned i = 0; i < ARRAY_LEN(pad_axes); i++) {
		struct input_absinfo ai;
		if (ioctl(p->fd, EVIOCGABS(pad_axes[i]), &ai) >= 0)
			ariel_pad_xlat_apply(x, EV_ABS, pad_axes[i], ai.value);
	}
	ariel_pad_xlat_commit(x, timestamp_us);
}

/* The Touchpad node's click again: after opening it and after its SYN_DROPPED. */
static void touch_resync(struct ariel_pad *p, uint64_t timestamp_us)
{
	unsigned long keys[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };

	if (ioctl(p->tfd, EVIOCGKEY(sizeof(keys)), keys) >= 0)
		ariel_pad_xlat_touch_set(&p->x, test_bit_ul(keys, BTN_LEFT), timestamp_us);
}

/* Whether a sysfs bitmap text (input_print_bitmap: hex words, highest first, space separated)
 * has bit n set, n < the bits of one word (the properties bitmap: INPUT_PROP_CNT 0x20). */
static bool sysfs_bitmap_low_bit(const char *text, unsigned n)
{
	const char *last = text, *c;

	for (c = text; *c; c++)
		if (*c == ' ' && c[1] && c[1] != '\n')
			last = c + 1;
	char *end;
	errno = 0;
	unsigned long w = strtoul(last, &end, 16);
	if (errno || end == last)
		return false;
	return (w >> n) & 1ul;
}

static bool read_small(const char *path, char *out, size_t len)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	ssize_t r = read(fd, out, len - 1);
	close(fd);
	if (r <= 0)
		return false;
	out[r] = '\0';
	return true;
}

int ariel_pad_find_touchpad(const char *sysroot, const char *devroot, int pad_event)
{
	char path[PATH_MAX], parent[PATH_MAX], other[PATH_MAX], text[256];
	int best = -1;

	if (!sysroot || !devroot || pad_event < 0)
		return -1;
	snprintf(path, sizeof(path), "%s/class/input/event%d/device/device", sysroot, pad_event);
	if (!realpath(path, parent))
		return -1;
	DIR *d = opendir(devroot);
	if (!d)
		return -1;
	for (struct dirent *e; (e = readdir(d)) != NULL;) {
		int n;
		char tail;
		if (sscanf(e->d_name, "event%d%c", &n, &tail) != 1 || n < 0 || n == pad_event)
			continue;
		snprintf(path, sizeof(path), "%s/class/input/event%d/device/device", sysroot, n);
		if (!realpath(path, other) || strcmp(other, parent) != 0)
			continue;
		snprintf(path, sizeof(path), "%s/class/input/event%d/device/properties", sysroot, n);
		if (!read_small(path, text, sizeof(text)) ||
		    !sysfs_bitmap_low_bit(text, INPUT_PROP_BUTTONPAD))
			continue;
		if (best < 0 || n < best)   /* one Touchpad per controller (HP:944-955); lowest if not */
			best = n;
	}
	closedir(d);
	return best;
}

/* What SDL reads of a no-table node (S2 linux/SDL_sysjoystick.c:300-335, 1260-1380). */
static void sdl_node_read(int fd, struct ariel_pad_sdl_node *node, const unsigned long *key,
                          const unsigned long *abs)
{
	struct input_id id = { 0 };

	memset(node, 0, sizeof(*node));
	if (ioctl(fd, EVIOCGID, &id) >= 0) {
		node->bustype = id.bustype;
		node->vendor = id.vendor;
		node->product = id.product;
		node->version = id.version;
	}
	if (ioctl(fd, EVIOCGNAME(ARIEL_PAD_SDL_NAME_MAX), node->name) < 0)
		node->name[0] = '\0';
	node->name[ARIEL_PAD_SDL_NAME_MAX] = '\0';
	memcpy(node->keybits, key, sizeof(node->keybits));
	memcpy(node->absbits, abs, sizeof(node->absbits));
	for (unsigned c = 0; c < ABS_CNT; c++) {
		if (test_bit_ul(abs, c) && ioctl(fd, EVIOCGABS(c), &node->abs[c]) < 0) {
			/* SDL leaves out an axis it cannot read (:1342-1344) */
			node->absbits[c / (8 * sizeof(unsigned long))] &= ~(1ul << (c % (8 * sizeof(unsigned long))));
		}
	}
}

/* The database's word on a node sdl_wants_db sends to it (1A). The file is read only when the
 * node is new or it is the pad being taken ('want'); 'm' is filled only then. The answer is kept
 * per event number and GUID; a database that cannot be read is not kept (the next scan tries
 * again). A different device on event number n may be warned about again. */
static enum ariel_pad_device_class sdl_decide(struct ariel_pad *p, int n, const char *path,
                                              enum ariel_pad_device_class c,
                                              const struct ariel_pad_sdl_node *node,
                                              bool want, struct ariel_pad_sdl *m, int *err)
{
	struct sdl_seen *seen = &p->sdl_seen[n];
	uint8_t guid[16];

	memset(m, 0, sizeof(*m));
	*err = 0;
	ariel_pad_sdl_guid(node, guid);
	if (memcmp(seen->guid, guid, 16) != 0) {
		p->warned[n] = false;   /* another device than the one last seen on event n */
		seen->valid = false;
		memcpy(seen->guid, guid, 16);
	}
	if (seen->valid && (!seen->listed || !want))
		return seen->listed ? ARIEL_PAD_DEVICE_OK : ARIEL_PAD_DEVICE_NO_MAPPING;
	size_t len = 0;
	char *db = ariel_pad_sdl_read_db(path, &len);
	if (!db)
		*err = errno;
	c = ariel_pad_classify_sdl(c, db, len, node, m);
	free(db);
	if (c == ARIEL_PAD_DEVICE_OK || c == ARIEL_PAD_DEVICE_NO_MAPPING) {
		seen->valid = true;
		seen->listed = c == ARIEL_PAD_DEVICE_OK;
	}
	return c;
}

static void scan(struct ariel_pad *p)
{
	int nums[MAX_EVENT], count = 0, found = 0;
	DIR *d = opendir("/dev/input");

	p->scanned = true;
	p->last_scan_us = now_us();
	if (!d)
		return;
	for (struct dirent *e; (e = readdir(d)) != NULL;) {
		int n;
		char tail;
		if (sscanf(e->d_name, "event%d%c", &n, &tail) == 1 && n >= 0 && n < MAX_EVENT &&
		    count < MAX_EVENT)
			nums[count++] = n;
	}
	closedir(d);
	qsort(nums, (size_t)count, sizeof(nums[0]), cmp_int);

	for (int i = 0; i < count; i++) {
		char path[64], sys[96], real[PATH_MAX], driver[64];
		unsigned long ev[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
		unsigned long key[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
		unsigned long abs[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
		int n = nums[i];

		snprintf(path, sizeof(path), "/dev/input/event%d", n);
		int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;   /* not ours to read (no uaccess ACL): not a candidate */
		if (ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev) < 0 ||
		    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key)), key) < 0 ||
		    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs) < 0) {
			close(fd);
			continue;
		}
		snprintf(sys, sizeof(sys), "/sys/class/input/event%d/device", n);
		if (!realpath(sys, real))
			real[0] = '\0';
		device_driver(n, driver, sizeof(driver));

		enum ariel_pad_device_class c = ariel_pad_classify(ev, key, abs, real, driver);
		/* a driver with no table: SDL's database decides (sdk/PROPOSAL-sdl-pads.md 1A) */
		struct ariel_pad_sdl_node node;
		struct ariel_pad_sdl m;
		int db_err = 0;
		m.found = false;
		node.vendor = node.product = 0;
		if (sdl_wants_db(c)) {
			sdl_node_read(fd, &node, key, abs);
			c = sdl_decide(p, n, ARIEL_PAD_SDL_DB_PATH, c, &node, found == p->index, &m,
			               &db_err);
		}
		if ((c == ARIEL_PAD_DEVICE_NO_TABLE || c == ARIEL_PAD_DEVICE_NO_MAPPING ||
		     c == ARIEL_PAD_DEVICE_NO_DATABASE) && !p->warned[n]) {
			fprintf(stderr, "ariel_pad: %s (driver '%s', %04x:%04x) refused: %s%s%s%s%s\n", path,
			        driver, node.vendor, node.product, ariel_pad_device_class_name(c),
			        db_err ? " (" : "", db_err ? ARIEL_PAD_SDL_DB_PATH ": " : "",
			        db_err ? strerror(db_err) : "", db_err ? ")" : "");
			p->warned[n] = true;
		}
		if (c != ARIEL_PAD_DEVICE_OK || found++ != p->index) {
			close(fd);
			continue;
		}

		int clk = CLOCK_MONOTONIC;
		if (ioctl(fd, EVIOCSCLOCKID, &clk) < 0)
			fprintf(stderr, "ariel_pad: %s: EVIOCSCLOCKID: %s\n", path, strerror(errno));
		struct input_id id = { 0 };
		char name[sizeof(p->device.name)] = "";
		if (ioctl(fd, EVIOCGID, &id) < 0)
			fprintf(stderr, "ariel_pad: %s: EVIOCGID: %s\n", path, strerror(errno));
		if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0)
			name[0] = 0;
		ariel_pad_device_fill(&p->device, id.bustype, id.vendor, id.product, id.version, name,
		                      driver);
		p->fd = fd;
		p->event_num = n;
		if (m.found) {
			copy_cut(p->device.mapping, sizeof(p->device.mapping), m.name);
			ariel_pad_xlat_set_sdl(&p->x, &m);
		} else {
			p->x.table = (enum ariel_pad_table)ariel_pad_table_for_driver(driver);
			ariel_pad_xlat_reset(&p->x);
		}
		p->x.cur.connected = true;
		if (p->x.cur.connected_count < UINT8_MAX)
			p->x.cur.connected_count++;
		resync(p, now_us());
		if (p->x.table == ARIEL_PAD_TABLE_PLAYSTATION) {
			/* the touch pad's click lives on the sibling Touchpad node (3A) */
			int tn = ariel_pad_find_touchpad("/sys", "/dev/input", n);
			if (tn >= 0) {
				snprintf(path, sizeof(path), "/dev/input/event%d", tn);
				p->tfd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
				if (p->tfd >= 0 && ioctl(p->tfd, EVIOCSCLOCKID, &clk) < 0)
					fprintf(stderr, "ariel_pad: %s: EVIOCSCLOCKID: %s\n", path,
					        strerror(errno));
			}
			if (p->tfd < 0)
				fprintf(stderr, "ariel_pad: event%d: no Touchpad node read (%s): the "
				        "touch pad's click is not seen\n", n,
				        tn < 0 ? "none found" : strerror(errno));
			else
				touch_resync(p, now_us());
		}
		return;
	}
}

static void disconnect(struct ariel_pad *p)
{
	close(p->fd);
	if (p->tfd >= 0)
		close(p->tfd);
	p->tfd = -1;
	p->fd = -1;
	p->event_num = -1;
	memset(&p->device, 0, sizeof(p->device));
	p->x.cur.connected = false;
	ariel_pad_xlat_reset(&p->x);
	p->last_scan_us = now_us();
}

/* Reads one node until it is empty; false when the device is gone (the pad is disconnected). */
static bool drain_fd(struct ariel_pad *p, bool touch)
{
	struct input_event evs[64];

	for (;;) {
		ssize_t r = read(touch ? p->tfd : p->fd, evs, sizeof(evs));
		if (r < 0) {
			if (errno == EINTR)
				continue;
			if (errno != EAGAIN) {
				disconnect(p);   /* ENODEV: unplugged */
				return false;
			}
			return true;
		}
		if (r == 0)
			return true;
		for (size_t i = 0; i < (size_t)r / sizeof(evs[0]); i++) {
			if (touch) {
				if (ariel_pad_xlat_touch_event(&p->x, &evs[i]) == ARIEL_PAD_XLAT_RESYNC)
					touch_resync(p, event_us(&evs[i]));
			} else if (ariel_pad_xlat_event(&p->x, &evs[i]) == ARIEL_PAD_XLAT_RESYNC) {
				resync(p, event_us(&evs[i]));
			}
		}
	}
}

static void drain(struct ariel_pad *p)
{
	if (p->fd < 0) {
		if (p->scanned && now_us() - p->last_scan_us < RESCAN_US)
			return;
		scan(p);
		if (p->fd < 0)
			return;
	}
	if (drain_fd(p, false) && p->tfd >= 0)
		drain_fd(p, true);
}

struct ariel_pad *ariel_pad_open(int index)
{
	if (index < 0)
		return NULL;
	struct ariel_pad *p = calloc(1, sizeof(*p));
	if (!p)
		return NULL;
	p->index = index;
	p->fd = -1;
	p->tfd = -1;
	p->event_num = -1;
	ariel_pad_xlat_reset(&p->x);
	drain(p);
	return p;
}

void ariel_pad_close(struct ariel_pad *pad)
{
	if (!pad)
		return;
	if (pad->fd >= 0)
		close(pad->fd);
	if (pad->tfd >= 0)
		close(pad->tfd);
	free(pad);
}

int ariel_pad_read_state(struct ariel_pad *pad, struct ariel_pad_data *data)
{
	if (!pad || !data)
		return -EINVAL;
	drain(pad);
	*data = pad->x.last;
	return 0;
}

int ariel_pad_read(struct ariel_pad *pad, struct ariel_pad_data *data, int num)
{
	if (!pad || !data || num < 1 || num > (int)ARIEL_PAD_QUEUE_MAX)
		return -EINVAL;
	drain(pad);
	return ariel_pad_xlat_pop(&pad->x, data, num);
}

int ariel_pad_get_info(struct ariel_pad *pad, struct ariel_pad_info *info)
{
	if (!pad || !info)
		return -EINVAL;
	drain(pad);
	memset(info, 0, sizeof(*info));
	/* Measured on the board's controller (sdk/PROPOSAL-input.md step 2, docs/BOARD-FACTS/input-and-display.md):
	 * after every release (20 + 23 in run 20261105-205056, 45 more in the runs before) each
	 * stick settled at exactly 128 on the 0..255 scale, so the settled offset to cover is 0.
	 * It is this controller's value, not xpad's: another device needs its own measurement.
	 * A Sony pad (the playstation table, sdk/PROPOSAL-sony-pads.md point 6): the author's DualShock 4
	 * reports all the time and trembles by 1 or 2 at rest; over 20 releases per stick (run
	 * 20261219-222553-shell-pad, pad_dump --expect deadzone) the largest settled offset was 8 on
	 * the left stick and 10 on the right (offsets 3..8 and 5..10). One controller's values: a
	 * worn or another pad may settle further. */
	const bool ps = pad->x.table == ARIEL_PAD_TABLE_PLAYSTATION;
	info->dead_zone_left = ps ? DS4_DEAD_ZONE_LEFT : XPAD_G5_DEAD_ZONE;
	info->dead_zone_right = ps ? DS4_DEAD_ZONE_RIGHT : XPAD_G5_DEAD_ZONE;
	/* A pad read through SDL's database (sdk/PROPOSAL-sdl-pads.md 5A): its stick axes' own
	 * 'flat' on the 0..255 scale, the driver's value (hid-generic: range / 16), not a
	 * measurement of the pad */
	if (pad->x.table == ARIEL_PAD_TABLE_SDL) {
		info->dead_zone_left = pad->x.sdl.dead_zone_left;
		info->dead_zone_right = pad->x.sdl.dead_zone_right;
	}
	info->connected = pad->x.last.connected;
	info->connected_count = pad->x.last.connected_count;
	return 0;
}

int ariel_pad_get_device(struct ariel_pad *pad, struct ariel_pad_device *device)
{
	if (!pad || !device)
		return -EINVAL;
	drain(pad);
	*device = pad->device;
	return 0;
}

uint32_t ariel_pad_system_buttons(struct ariel_pad *pad)
{
	if (!pad)
		return 0;
	drain(pad);
	return pad->x.system;
}

/*
 * The section "SDL's controller database" follows SDL 2.32.10 (github.com/libsdl-org/SDL, tag
 * release-2.32.10: src/joystick/SDL_gamecontroller.c, src/joystick/SDL_joystick.c,
 * src/joystick/linux/SDL_sysjoystick.c, src/stdlib/SDL_crc16.c, src/SDL_guid.c). It is an altered
 * version, written for Ariel's pad model, and is not the original software. The names misc2 to misc6
 * are from SDL 3.4.22's SDL_gamepad.c (the same licence, Copyright (C) 1997-2026). SDL's licence:
 *
 * Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
