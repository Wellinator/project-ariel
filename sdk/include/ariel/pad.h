/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - pad: gamepad state in the PS5's pad model, read from evdev.
 *
 * The console model (libScePad, sdk/PROPOSAL-input.md): a title opens a pad and reads a
 * snapshot of its state in one fixed layout, whatever controller is connected. It never sees
 * the device, the driver or the controller's layout. The PS button is the system's and never
 * reaches the title.
 *
 * Here:
 *   ariel_pad_open()          - a handle for pad 'index' (0 = the first gamepad found). It
 *                               succeeds with no controller connected: the state then reads
 *                               connected = false, and the library looks for one at most once
 *                               a second.
 *   ariel_pad_read_state()    - the latest state (scePadReadState).
 *   ariel_pad_read()          - up to 'num' queued states not read yet, oldest first; the
 *                               latest state when none is queued (scePadRead).
 *   ariel_pad_get_info()      - dead zones, connection (scePadGetControllerInformation).
 *   ariel_pad_system_buttons() - the system side, for the launcher only: the Home (PS) button
 *                               and a Sony pad's Create button.
 *
 * Both reads drain the device first (non-blocking, no thread). Several processes may read
 * the same device: nothing is grabbed (decision 2A).
 *
 * State values (the PS5 layout, level 3: Kyty 4733b7e Controller.cpp / Controller.h):
 *   buttons     ARIEL_PAD_BUTTON_* bits, the same values as the PS5's
 *   sticks      0..255, rest 128, up / left 0
 *   l2, r2      analog triggers 0..255; the L2 / R2 bits: xpad and an SDL-mapped pad above 0 on
 *               the analog value, a Sony pad its own digital bits (sdk/PROPOSAL-sony-pads.md, 2A)
 *   timestamp   microseconds on CLOCK_MONOTONIC (the evdev event time, EVIOCSCLOCKID)
 *   connected_count  + 1 at every (re)connection
 * The dead zone is reported, not applied: the title applies it, as on the PS5.
 *
 * Translation from evdev (Linux include/uapi/linux/input.h, input-event-codes.h): one state
 * per SYN_REPORT; after SYN_DROPPED the events up to the next SYN_REPORT are ignored and the
 * whole state is read again with EVIOCGKEY / EVIOCGABS (Documentation/input/event-codes.rst).
 * Mapping by position, one table per driver (enum ariel_pad_table):
 *   xpad         (docs/BOARD-FACTS/input-and-display.md, "Input devices"): BTN_X arrives as
 *                BTN_NORTH (the left button) and BTN_Y as BTN_WEST (the top).
 *   playstation  (Linux 6.18.62 drivers/hid/hid-playstation.c, sdk/PROPOSAL-sony-pads.md): the
 *                DualSense and DualShock 4. BTN_NORTH is Triangle (the top), BTN_WEST Square;
 *                Create (BTN_SELECT) and PS (BTN_MODE) are system buttons; the touch pad's click
 *                is BTN_LEFT on the pad's sibling Touchpad node (ariel_pad_find_touchpad), fed
 *                through ariel_pad_xlat_touch_event.
 *   any other driver (sdk/PROPOSAL-sdl-pads.md 1A, 3A): only when SDL's controller database has the
 *                device (ARIEL_PAD_TABLE_SDL, struct ariel_pad_sdl): its entry names each button,
 *                axis and hat by SDL's own index rules, read into the PS5's bits by point 4's table.
 */
#ifndef ARIEL_PAD_H
#define ARIEL_PAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <linux/input.h>

/* Button bits: the PS5's values (level 3, Kyty Controller.h PAD_BUTTON_*). */
#define ARIEL_PAD_BUTTON_L3         0x00000002u
#define ARIEL_PAD_BUTTON_R3         0x00000004u
#define ARIEL_PAD_BUTTON_OPTIONS    0x00000008u
#define ARIEL_PAD_BUTTON_UP         0x00000010u
#define ARIEL_PAD_BUTTON_RIGHT      0x00000020u
#define ARIEL_PAD_BUTTON_DOWN       0x00000040u
#define ARIEL_PAD_BUTTON_LEFT       0x00000080u
#define ARIEL_PAD_BUTTON_L2         0x00000100u
#define ARIEL_PAD_BUTTON_R2         0x00000200u
#define ARIEL_PAD_BUTTON_L1         0x00000400u
#define ARIEL_PAD_BUTTON_R1         0x00000800u
#define ARIEL_PAD_BUTTON_TRIANGLE   0x00001000u
#define ARIEL_PAD_BUTTON_CIRCLE     0x00002000u
#define ARIEL_PAD_BUTTON_CROSS      0x00004000u
#define ARIEL_PAD_BUTTON_SQUARE     0x00008000u
#define ARIEL_PAD_BUTTON_TOUCH_PAD  0x00100000u

/* System buttons (ariel_pad_system_buttons), never in a title's state. */
#define ARIEL_PAD_SYSTEM_HOME       0x00000001u
#define ARIEL_PAD_SYSTEM_CREATE     0x00000002u   /* a Sony pad's Create / Share (4A) */

#define ARIEL_PAD_BITS_LONGS(n)  (((n) + 8 * sizeof(unsigned long) - 1) / (8 * sizeof(unsigned long)))

#define ARIEL_PAD_STICK_REST        128u
#define ARIEL_PAD_QUEUE_MAX         64u     /* scePadRead's largest num (Kyty) */

/* The first fields of the PS5's pad data, same types and order. No motion, touch or
 * extension data: the board's controller has none. */
struct ariel_pad_data {
	uint32_t buttons;
	uint8_t  left_x, left_y;
	uint8_t  right_x, right_y;
	uint8_t  l2, r2;
	uint8_t  reserved[2];
	bool     connected;
	uint64_t timestamp;            /* microseconds, CLOCK_MONOTONIC */
	uint8_t  connected_count;
};

struct ariel_pad_info {
	uint8_t dead_zone_left;        /* on the 0..255 stick scale, from the rest value 128 */
	uint8_t dead_zone_right;
	bool    connected;
	uint8_t connected_count;
};

/* Who made the connected pad: for the system (the launcher's hint glyphs), not the title. The PS5's
 * ScePadControllerInformation has no vendor, so ariel_pad_info keeps none (sdk/PROPOSAL-pad-family.md,
 * 1A). From EVIOCGID / EVIOCGNAME (linux/input.h) and the driver's sysfs link, read when the device is
 * taken; all zero while no device is connected. */
struct ariel_pad_device {
	uint16_t bustype;              /* BUS_USB 3, ... */
	uint16_t vendor;
	uint16_t product;
	uint16_t version;
	char     name[64];             /* NUL-terminated, cut to fit */
	char     driver[32];           /* NUL-terminated, cut to fit; "xpad", "playstation" */
	char     mapping[64];          /* SDL's entry name for a pad read through the database
	                                * (ARIEL_PAD_TABLE_SDL), cut to fit; empty otherwise */
};

struct ariel_pad;

struct ariel_pad *ariel_pad_open(int index);
void ariel_pad_close(struct ariel_pad *pad);
int  ariel_pad_read_state(struct ariel_pad *pad, struct ariel_pad_data *data);
int  ariel_pad_read(struct ariel_pad *pad, struct ariel_pad_data *data, int num);
int  ariel_pad_get_info(struct ariel_pad *pad, struct ariel_pad_info *info);
int  ariel_pad_get_device(struct ariel_pad *pad, struct ariel_pad_device *device);
uint32_t ariel_pad_system_buttons(struct ariel_pad *pad);

/* ---- The translator and the device check, public for tests and tools. ---- */

/* The mapping tables, by the device's driver (its sysfs driver link). */
enum ariel_pad_table {
	ARIEL_PAD_TABLE_XPAD = 0,      /* "xpad": the default of a zeroed translator */
	ARIEL_PAD_TABLE_PLAYSTATION,   /* "playstation": hid-playstation's .name (HP:2933) */
	ARIEL_PAD_TABLE_SDL,           /* no driver table: the device's SDL database entry
	                                * (struct ariel_pad_sdl); never returned for a driver name */
};
/* The table for a driver name; -1 when none has one. */
int ariel_pad_table_for_driver(const char *driver);

/* ---- SDL's controller database (sdk/PROPOSAL-sdl-pads.md, approved 2026-12-20) ----
 * Sources: S2 SDL release-2.32.10 (5d249570) src/joystick/, S3 SDL release-3.4.22 (4efb4a0d); the
 * file is mdqinc/SDL_GameControllerDB's gamecontrollerdb.txt (zlib licence text, Sam Lantinga).
 * Read only for a node whose driver has no table (1A), from ARIEL_PAD_SDL_DB_PATH (the image's
 * Linux lines, 2A), when such a pad appears; the device's entry is parsed once into
 * struct ariel_pad_sdl and the text freed. */
#define ARIEL_PAD_SDL_DB_PATH   "/usr/share/arielos/pads/gamecontrollerdb.txt"
#define ARIEL_PAD_SDL_NAME_MAX  128   /* SDL's EVIOCGNAME buffer (S2 linux/SDL_sysjoystick.c:280) */
#define ARIEL_PAD_SDL_BINDS     48    /* an entry's pairs kept (more are dropped) */
#define ARIEL_PAD_SDL_HATS      4     /* ABS_HAT0X..ABS_HAT3Y */
#define ARIEL_PAD_SDL_NO_INPUT  0xffffu  /* a pair naming an index the node does not have */

/* What SDL reads of a node to name it and number its inputs (S2 linux/SDL_sysjoystick.c:300-335,
 * 1260-1380). No device: the tests fill it. */
struct ariel_pad_sdl_node {
	uint16_t bustype, vendor, product, version;           /* EVIOCGID */
	char     name[ARIEL_PAD_SDL_NAME_MAX + 1];              /* EVIOCGNAME, whole, NUL-terminated */
	unsigned long keybits[ARIEL_PAD_BITS_LONGS(KEY_CNT)];   /* EVIOCGBIT(EV_KEY) */
	unsigned long absbits[ARIEL_PAD_BITS_LONGS(ABS_CNT)];   /* EVIOCGBIT(EV_ABS) */
	struct input_absinfo abs[ABS_CNT];                      /* EVIOCGABS of each code in absbits */
};

/* One "output:input" pair of an entry, resolved to the node's evdev codes. */
struct ariel_pad_sdl_bind {
	uint8_t  out;        /* SDL's button 0..25 (S3 SDL_gamepad.c:1581-1608 order), or
	                      * ARIEL_PAD_SDL_OUT_AXIS + SDL's axis 0..5 (leftx lefty rightx righty
	                      * lefttrigger righttrigger, S2 SDL_gamecontroller.c:833-841) */
	uint8_t  in;         /* ARIEL_PAD_SDL_IN_* */
	uint8_t  hat_mask;   /* a hat input: SDL_HAT_* bits (up 1, right 2, down 4, left 8) */
	uint8_t  reserved;
	uint16_t code;       /* EV_KEY code, EV_ABS code, or the hat 0..3 (the pair ABS_HAT0X + 2 h);
	                      * ARIEL_PAD_SDL_NO_INPUT when the node has no such index */
	int32_t  in_min, in_max;    /* an axis input's range, SDL's: half-axis and ~ applied */
	int32_t  out_min, out_max;  /* an axis output's range */
};
#define ARIEL_PAD_SDL_OUT_AXIS  32
#define ARIEL_PAD_SDL_IN_AXIS   1
#define ARIEL_PAD_SDL_IN_BUTTON 2
#define ARIEL_PAD_SDL_IN_HAT    3

/* A device's mapping (its entry parsed once, at the match) and SDL's joystick layer on it. */
struct ariel_pad_sdl {
	bool     found;
	bool     has_touchpad;        /* the entry names 'touchpad' (point 4: then back is Create) */
	uint8_t  nbinds;
	uint8_t  hat_digital;         /* bit h: the pair ABS_HAT0X + 2 h is a digital hat */
	char     name[64];            /* the entry's name, cut */
	struct ariel_pad_sdl_bind bind[ARIEL_PAD_SDL_BINDS];
	unsigned long axis_bits[ARIEL_PAD_BITS_LONGS(ABS_CNT)];  /* the ABS codes SDL counts as axes */
	int32_t  abs_min[ABS_CNT], abs_max[ABS_CNT];             /* their EVIOCGABS range */
	uint8_t  dead_zone_left, dead_zone_right;                /* 5A: the sticks' flat, 0..255 */
	/* the joystick state, cleared by ariel_pad_xlat_reset */
	unsigned long keys[ARIEL_PAD_BITS_LONGS(KEY_CNT)];       /* pressed */
	int16_t  axis[ABS_CNT];                                  /* SDL's value -32768..32767 */
	int32_t  hat_min[ARIEL_PAD_SDL_HATS][2], hat_max[ARIEL_PAD_SDL_HATS][2];
	uint8_t  hat_pos[ARIEL_PAD_SDL_HATS][2];                 /* 0 negative, 1 centre, 2 positive */
	uint8_t  hat[ARIEL_PAD_SDL_HATS];                        /* SDL_HAT_* of each hat */
};

/* CRC-16/ARC as SDL's (S2 src/stdlib/SDL_crc16.c:36-55): poly 0xA001 reflected, from 'crc'. */
uint16_t ariel_pad_sdl_crc16(uint16_t crc, const void *data, size_t len);
/* The node's Linux GUID (S2 SDL_joystick.c:2477-2519, vendor_name NULL, as
 * linux/SDL_sysjoystick.c:331; SDL's version fix-ups :190-210): eight little-endian u16, bus, the
 * CRC of the name, vendor, 0, product, 0, version, 0. */
void ariel_pad_sdl_guid(const struct ariel_pad_sdl_node *n, uint8_t guid[16]);
/* Looks the node up in a database text of len bytes (only 'platform:Linux' lines, S2
 * SDL_gamecontroller.c:1536-1559) by SDL's rules (:691-766: the version, then the version 0 on
 * both sides, a 'crc:' field honoured) and fills 'm' with its mapping. 0, or -ENOENT ('m' cleared). */
int  ariel_pad_sdl_match(struct ariel_pad_sdl *m, const char *db, size_t len,
                         const struct ariel_pad_sdl_node *n);
/* Reads a database file whole (malloc'd, NUL-terminated; free() it); NULL with errno set. */
char *ariel_pad_sdl_read_db(const char *path, size_t *len);
/* One EV_KEY / EV_ABS value into SDL's joystick state (an axis scaled, a hat by SDL's rule). */
void ariel_pad_sdl_input(struct ariel_pad_sdl *m, unsigned type, unsigned code, int32_t value);
/* SDL's gamepad outputs read from that state (S2 SDL_gamecontroller.c:2276-2333, 2373-2400): a
 * button 0..25 pressed, an axis 0..5's value. */
bool    ariel_pad_sdl_button(const struct ariel_pad_sdl *m, unsigned button);
int16_t ariel_pad_sdl_axis(const struct ariel_pad_sdl *m, unsigned axis);

/* evdev -> pad state. No device: fed one struct input_event at a time. */
struct ariel_pad_xlat {
	enum ariel_pad_table table;    /* kept by ariel_pad_xlat_reset */
	struct ariel_pad_sdl sdl;      /* ARIEL_PAD_TABLE_SDL's mapping, kept by the reset (its
	                                * joystick state cleared) */
	bool     touch_down;           /* the touch pad's click (playstation), cur and last */
	bool     touch_dropping;       /* after SYN_DROPPED on the Touchpad node */
	struct ariel_pad_data cur;     /* being built since the last SYN_REPORT */
	struct ariel_pad_data last;    /* the latest committed state */
	struct ariel_pad_data queue[ARIEL_PAD_QUEUE_MAX];
	unsigned head, count;          /* the queue: oldest at head */
	int      hat_x, hat_y;         /* -1..1 */
	uint32_t system_cur, system;   /* ARIEL_PAD_SYSTEM_* */
	bool     dropping;             /* after SYN_DROPPED, until the next SYN_REPORT */
	unsigned unmapped;             /* events with a code the table does not know */
};

#define ARIEL_PAD_XLAT_NONE     0  /* event taken in, nothing committed */
#define ARIEL_PAD_XLAT_STATE    1  /* SYN_REPORT: a state was committed */
#define ARIEL_PAD_XLAT_RESYNC   2  /* the SYN_REPORT that ends a drop: read the device's state
                                    * (ariel_pad_xlat_apply each key and axis, then commit) */

/* The device record from what the kernel answered (no device: for tests). Strings are cut to fit
 * and always NUL-terminated; null strings read as empty. */
void ariel_pad_device_fill(struct ariel_pad_device *d, uint16_t bustype, uint16_t vendor,
                           uint16_t product, uint16_t version, const char *name,
                           const char *driver);

/* Rest state, empty queue; keeps connected / connected_count, the table and the SDL mapping. */
void ariel_pad_xlat_reset(struct ariel_pad_xlat *x);
/* The SDL table with the mapping 'm', then a reset. */
void ariel_pad_xlat_set_sdl(struct ariel_pad_xlat *x, const struct ariel_pad_sdl *m);
int  ariel_pad_xlat_event(struct ariel_pad_xlat *x, const struct input_event *ev);
/* One EV_KEY / EV_ABS value into the state being built (events and rereads alike). */
void ariel_pad_xlat_apply(struct ariel_pad_xlat *x, unsigned type, unsigned code, int32_t value);
void ariel_pad_xlat_commit(struct ariel_pad_xlat *x, uint64_t timestamp_us);
/* Pops up to num queued states; with none queued, the latest one (count 1). */
int  ariel_pad_xlat_pop(struct ariel_pad_xlat *x, struct ariel_pad_data *data, int num);

/* The Touchpad node's stream (playstation; sdk/PROPOSAL-sony-pads.md, 3A). Only its BTN_LEFT is
 * read (the click, ARIEL_PAD_BUTTON_TOUCH_PAD); contacts come later (point 5). Its own
 * SYN_REPORT commits the last committed state with the click changed, never the gamepad state
 * being built. Returns ARIEL_PAD_XLAT_*; RESYNC: read BTN_LEFT (EVIOCGKEY), then
 * ariel_pad_xlat_touch_set. */
int  ariel_pad_xlat_touch_event(struct ariel_pad_xlat *x, const struct input_event *ev);
/* The click's value now (a reread or a new device); commits a state if it changed. */
void ariel_pad_xlat_touch_set(struct ariel_pad_xlat *x, bool down, uint64_t timestamp_us);

/* The pad's sibling Touchpad node (3A): the eventM, M != pad_event, whose
 * <sysroot>/class/input/eventM/device/device is the same HID device as the pad's (realpath) and
 * whose <sysroot>/class/input/eventM/device/properties has INPUT_PROP_BUTTONPAD (the input core's
 * bitmap text, highest word first: Linux drivers/input/input.c input_print_bitmap). eventM is
 * looked up in <devroot>. Returns M, or -1 when there is none. sysroot "/sys", devroot
 * "/dev/input" on a device; a fake tree in the tests. */
int  ariel_pad_find_touchpad(const char *sysroot, const char *devroot, int pad_event);

/* The playstation stick and trigger values: 0..255 as the driver reports them (HP:757-769,
 * 1463-1468), clamped. */
uint8_t ariel_pad_byte_from_playstation(int32_t v);

/* The xpad stick conversion: -32768..32767 -> 0..255, rest 0 -> 128 (X axes). Y axes arrive
 * as xpad's bitwise NOT of the controller's value (rest -1): the _y form adds 1 first, so rest
 * -1 -> 128, up -32768 -> 0, down 32767 -> 255. */
uint8_t ariel_pad_stick_from_xpad(int32_t v);
uint8_t ariel_pad_stick_y_from_xpad(int32_t v);

/* Whether a device can be pad: evbits / keybits / absbits are its EVIOCGBIT arrays, sysfs the
 * real path of /sys/class/input/eventN/device, driver the name of its parent's driver ("" if
 * none). */
enum ariel_pad_device_class {
	ARIEL_PAD_DEVICE_OK = 0,
	ARIEL_PAD_DEVICE_NOT_A_PAD,    /* no EV_KEY, EV_ABS or ABS_X; under a driver with a table no
	                                * BTN_SOUTH; under any other no key in BTN_JOYSTICK..+15 or
	                                * BTN_GAMEPAD..+15 (sdk/PROPOSAL-sdl-pads.md 1A) */
	ARIEL_PAD_DEVICE_VIRTUAL,      /* under /devices/virtual: a uinput copy (Steam's pad) or another
	                                * virtual node; a HID device under /devices/virtual/misc/uhid with
	                                * a known driver table (a Bluetooth controller) is not virtual */
	ARIEL_PAD_DEVICE_NO_TABLE,     /* a pad whose driver has no mapping table (not xpad, not
	                                * playstation): ariel_pad_classify_sdl decides it */
	ARIEL_PAD_DEVICE_NO_MAPPING,   /* such a pad that SDL's database does not list */
	ARIEL_PAD_DEVICE_NO_DATABASE,  /* such a pad while the database cannot be read (not kept:
	                                * the next scan tries again) */
};
enum ariel_pad_device_class ariel_pad_classify(const unsigned long *evbits,
                                               const unsigned long *keybits,
                                               const unsigned long *absbits,
                                               const char *sysfs, const char *driver);
/* The database's word on a node (1A): NO_TABLE becomes OK with 'm' filled when the database text
 * has the node, else NO_MAPPING; NO_DATABASE when db is NULL (the file could not be read). Any other
 * class is returned as it is, the database not looked at, 'm' cleared (xpad and playstation keep
 * their own tables). scan() sends a node to the database by the same rule. */
enum ariel_pad_device_class ariel_pad_classify_sdl(enum ariel_pad_device_class c, const char *db,
                                                   size_t len,
                                                   const struct ariel_pad_sdl_node *n,
                                                   struct ariel_pad_sdl *m);
const char *ariel_pad_device_class_name(enum ariel_pad_device_class c);

#endif /* ARIEL_PAD_H */
