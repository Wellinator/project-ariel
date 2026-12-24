/* SPDX-License-Identifier: MIT */
/*
 * sdk/PROPOSAL-sdl-pads.md step 1 (CPU, no device): a pad whose driver has no table, read through
 * SDL's controller database: the CRC and the GUID, the parser, the matcher, the index lists, the
 * translation into the PS5's bits (point 4's table) and the classification (1A).
 *
 * The expected values are written by hand from the sources the proposal lists (S2 = SDL
 * release-2.32.10, 5d249570; line numbers are its files'), not computed by the code under test:
 *   - CRC-16/ARC: the catalogue's check value, "123456789" -> 0xBB3D; the names' CRCs from an
 *     independent bit-by-bit implementation (reflected 0x8005, init 0): "DragonRise Inc.   Generic
 *     USB  Joystick  " 0x7e45, "Ariel Test Pad" 0x4979.
 *   - the GUID: eight little-endian u16 (S2 src/joystick/SDL_joystick.c:2477-2519).
 *   - the button list from BTN_JOYSTICK, then the keys below it (S2 linux/SDL_sysjoystick.c:
 *     1279-1297); digital hats (:1228-1257, 1299-1330); axes skipping them (:1331-1371); the axis
 *     scale (:1351-1355, 1863), 65535 / 255 = 257 per step on a 0..255 axis: 0 -> -32768, 128 ->
 *     128, 255 -> 32767; the hat rule with its one-third band (:1785-1830).
 *   - the gamepad layer (S2 SDL_gamecontroller.c:938-1025 the pairs, 2276-2333 an axis, 2373-2400
 *     a button): '-a1' is the range 0..-32768, pressed at or below -16384; a whole axis as a button
 *     is pressed from its middle, -1.
 *   - the PS5 bits: sdk/include/ariel/pad.h; point 4's table of the proposal.
 *
 * The database lines below are quoted verbatim from mdqinc/SDL_GameControllerDB at 3fcd764d
 * (2026-12-17), gamecontrollerdb.txt, the line number of each given beside it. That database is
 * under the zlib licence text, "Copyright (C) 1997-2025 Sam Lantinga" (its LICENSE file, the text at
 * the end of sdk/src/pad.c). The lines marked synthetic are this test's own, in the same format.
 *
 * Each control is a build of sdk/src/pad.c with ARIEL_PAD_SDL_MUTATION=N (shell/Makefile,
 * pad_sdl_test_mN); `make check` requires each to fail at least one check of its own key:
 *   1 guid       the GUID's u16 big-endian
 *   2 version    the fallback to the version 0 missing
 *   3 buttons    the keys below BTN_JOYSTICK counted first
 *   4 hat        an analog hat pair taken as a hat
 *   5 invert     '~' ignored
 *   6 halfaxis   a half-axis input ('dpup:-a1') read as the whole axis
 *   7 nomap      a pad with no entry accepted
 *   8 table      an xpad or playstation pad sent to the database (sdl_wants_db in pad.c: the one
 *                decision ariel_pad_classify_sdl and scan() both use; scan() itself runs only on
 *                the board)
 *   9 platform   a line of another platform taken
 *   10 absent    an input the node lacks read as 0, SDL's way (a trigger half pressed with its bit
 *                held, a whole axis as a button held); Ariel deliberately gives nothing there
 * Exit 0 = every check right; 3 = a check failed (each failure printed as "FAIL [key] ...").
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ariel/pad.h"

static int fails;

#define CHECK(key, cond, ...) do { if (!(cond)) { fails++; printf("FAIL [" key "] " __VA_ARGS__); \
	printf("\n"); } } while (0)

/* ---- The database text ---- */

static const char db[] =
	"# Game Controller DB for SDL in 2.0.16 format\n"
	/* 644 */
	"03000000790000001100000000000000,Retro Controller,a:b1,b:b2,back:b8,dpdown:+a4,dpleft:-a3,dpright:+a3,dpup:-a4,leftshoulder:b6,lefttrigger:b7,rightshoulder:b4,righttrigger:b5,start:b9,x:b0,y:b3,platform:Windows,\n"
	/* 1123 */
	"03000000790000001100000000000000,Retro Controller,a:b1,b:b2,back:b8,dpdown:+a4,dpleft:-a3,dpright:+a3,dpup:-a4,leftshoulder:b6,lefttrigger:b7,rightshoulder:b4,righttrigger:b5,start:b9,x:b0,y:b3,platform:Mac OS X,\n"
	/* 1273 */
	"03000000c82d00000160000000000000,8BitDo SN30 Pro,a:b1,b:b0,back:b10,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,leftshoulder:b6,leftstick:b13,lefttrigger:b8,leftx:a0,lefty:a1,rightshoulder:b7,rightstick:b14,righttrigger:b9,rightx:a3,righty:a4,start:b11,x:b4,y:b3,platform:Linux,\n"
	/* 1285 */
	"03000000c82d00001130000011010000,8BitDo Ultimate,a:b0,b:b1,back:b10,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b6,leftstick:b13,lefttrigger:a5,leftx:a0,lefty:a1,misc1:b26,paddle1:b24,paddle2:b25,rightshoulder:b7,rightstick:b14,righttrigger:a4,rightx:a2,righty:a3,start:b11,x:b3,y:b4,platform:Linux,\n"
	/* 1349 */
	"03000000d62000002a79000011010000,BDA PS4 Fightpad,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,righty:a5,start:b9,touchpad:b13,x:b0,y:b3,platform:Linux,\n"
	/* 1369 */
	"03000000260900008888000000010000,Cyber Gadget GameCube Controller,a:b0,b:b1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,lefttrigger:a4,leftx:a0,lefty:a1,rightshoulder:b6,righttrigger:a5,rightx:a2,righty:a3~,start:b7,x:b2,y:b3,platform:Linux,\n"
	/* 1440 */
	"03000000ad1b000003f5000033050000,Hori Fightstick VX,+leftx:h0.2,+lefty:h0.4,-leftx:h0.8,-lefty:h0.1,a:b0,b:b1,back:b8,guide:b10,leftshoulder:b4,lefttrigger:b6,rightshoulder:b5,righttrigger:b7,start:b9,x:b2,y:b3,platform:Linux,\n"
	/* 1706 */
	"030000004c050000cc09000011810000,PS4 Controller,a:b0,b:b1,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b10,leftshoulder:b4,leftstick:b11,lefttrigger:a2,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b12,righttrigger:a5,rightx:a3,righty:a4,start:b9,x:b3,y:b2,platform:Linux,\n"
	/* 1714: the name's CRC (0x4b00) in the GUID; 054c:0e5f is not in hid-playstation (6.18.62) */
	"0300004b4c0500005f0e000011010000,PS5 Access Controller,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,misc1:b14,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,righty:a5,start:b9,touchpad:b13,x:b0,y:b3,platform:Linux,\n"
	/* 1764 */
	"03000000790000001100000010010000,Retro Controller,a:b1,b:b2,back:b8,dpdown:+a1,dpleft:-a0,dpright:+a0,dpup:-a1,leftshoulder:b6,lefttrigger:b7,rightshoulder:b4,righttrigger:b5,start:b9,x:b0,y:b3,platform:Linux,\n"
	/* 1803 */
	"03000000790000001100000011010000,Sega Saturn,a:b1,b:b2,back:b8,dpdown:+a1,dpleft:-a0,dpright:+a0,dpup:-a1,leftshoulder:b6,lefttrigger:b7,rightshoulder:b5,righttrigger:b4,start:b9,x:b0,y:b3,platform:Linux,\n"
	/* 1882 */
	"03000000790000001100000000010000,USB Gamepad,a:b2,b:b1,back:b8,dpdown:a0,dpleft:a1,dpright:a2,dpup:a4,start:b9,platform:Linux,\n"
	/* 1906 */
	"030000005e0400008e02000010010000,Xbox 360 Controller,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b8,leftshoulder:b4,leftstick:b9,lefttrigger:a2,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b10,righttrigger:a5,rightx:a3,righty:a4,start:b7,x:b2,y:b3,platform:Linux,\n"
	/* synthetic: an analog hat pair before a digital one */
	"03000000341200007856000000010000,Ariel analog hat,a:b0,rightx:a2,righty:a3,dpup:h0.1,platform:Linux,\n"
	/* synthetic: a digital hat with a wide range (the one-third band) */
	"03000000341200007956000000010000,Ariel wide hat,a:b0,dpup:h0.1,dpdown:h0.4,platform:Linux,\n"
	/* synthetic: 'crc:' fields, one wrong, one right ("Ariel Test Pad" is 0x4979) */
	"03000000341200007a56000000010000,Ariel crc wrong,a:b0,crc:1111,platform:Linux,\n"
	"03000000341200007a56000000010000,Ariel crc right,a:b0,crc:4979,platform:Linux,\n"
	/* synthetic: the CRC in the GUID itself */
	"03007949341200007b56000000010000,Ariel crc in guid,a:b0,platform:Linux,\n"
	/* synthetic: triggers and a button on axis indices the node does not have */
	"03000000341200007e56000000010000,Ariel absent axes,a:b0,b:a9,lefttrigger:a7,righttrigger:a8,platform:Linux,\n"
	/* synthetic: a line of no known platform field and a hint that is off by default */
	"03000000341200007c56000000010000,Ariel no platform,a:b0,\n"
	"03000000341200007d56000000010000,Ariel hint off,a:b0,hint:!SDL_X:=1,platform:Linux,\n";

/* ---- Nodes ---- */

static void setb(unsigned long *b, unsigned n)
{
	b[n / (8 * sizeof(unsigned long))] |= 1ul << (n % (8 * sizeof(unsigned long)));
}

static void node_init(struct ariel_pad_sdl_node *n, uint16_t vendor, uint16_t product,
                      uint16_t version, const char *name)
{
	memset(n, 0, sizeof(*n));
	n->bustype = BUS_USB;
	n->vendor = vendor;
	n->product = product;
	n->version = version;
	snprintf(n->name, sizeof(n->name), "%s", name);
}

static void keys(struct ariel_pad_sdl_node *n, unsigned from, unsigned count)
{
	for (unsigned i = 0; i < count; i++)
		setb(n->keybits, from + i);
}

static void absax(struct ariel_pad_sdl_node *n, unsigned code, int min, int max, int fuzz,
                  int flat)
{
	setb(n->absbits, code);
	n->abs[code].minimum = min;
	n->abs[code].maximum = max;
	n->abs[code].fuzz = fuzz;
	n->abs[code].flat = flat;
	n->abs[code].value = min < 0 ? 0 : (min + max + 1) / 2;
}

/* hid-generic's axes on a 0..255 report: flat = range >> 4 = 15 (Linux 6.18.62 hid-input.c:1450) */
static void stick(struct ariel_pad_sdl_node *n, unsigned code)
{
	absax(n, code, 0, 255, 0, 15);
}

static void hat_pair(struct ariel_pad_sdl_node *n, unsigned h)
{
	absax(n, ABS_HAT0X + 2 * h, -1, 1, 0, 0);
	absax(n, ABS_HAT0Y + 2 * h, -1, 1, 0, 0);
}

/* A DragonRise 0079:0011 under hid-generic, a Joystick application: BTN_TRIGGER.. (0x120..0x129),
 * one key below BTN_JOYSTICK (KEY_HOMEPAGE), X and Y 0..255. */
static void retro(struct ariel_pad_sdl_node *n, uint16_t version)
{
	node_init(n, 0x0079, 0x0011, version, "DragonRise Inc.   Generic   USB  Joystick  ");
	keys(n, BTN_TRIGGER, 10);
	keys(n, KEY_HOMEPAGE, 1);
	stick(n, ABS_X);
	stick(n, ABS_Y);
}

/* A Gamepad application: BTN_SOUTH..BTN_THUMBR (15, b0..b14), then BTN_TRIGGER_HAPPY1..12
 * (b15..b26); X Y Z RX sticks 0..255, RY RZ 0..255 triggers, hat 0. */
static void ultimate(struct ariel_pad_sdl_node *n)
{
	node_init(n, 0x2dc8, 0x3011, 0x0111, "8BitDo Ultimate wired controller");
	keys(n, BTN_SOUTH, 15);
	keys(n, BTN_TRIGGER_HAPPY1, 12);
	stick(n, ABS_X);
	stick(n, ABS_Y);
	stick(n, ABS_Z);
	stick(n, ABS_RX);
	absax(n, ABS_RY, 0, 255, 0, 0);
	absax(n, ABS_RZ, 0, 255, 0, 0);
	n->abs[ABS_RY].value = n->abs[ABS_RZ].value = 0;   /* triggers rest at 0 */
	hat_pair(n, 0);
}

/* ---- The translator ---- */

static unsigned long t_us = 1000000;

static int report(struct ariel_pad_xlat *x, unsigned type, unsigned code, int value)
{
	struct input_event e;
	memset(&e, 0, sizeof(e));
	e.input_event_sec = (long)(t_us / 1000000u);
	e.input_event_usec = (long)(t_us % 1000000u);
	e.type = (unsigned short)type;
	e.code = (unsigned short)code;
	e.value = value;
	ariel_pad_xlat_event(x, &e);
	e.type = EV_SYN;
	e.code = SYN_REPORT;
	e.value = 0;
	t_us += 4000;
	return ariel_pad_xlat_event(x, &e);
}

/* Matches the node and sets a translator on its mapping, with the node's values at rest. */
static bool take(struct ariel_pad_xlat *x, const struct ariel_pad_sdl_node *n)
{
	struct ariel_pad_sdl m;
	memset(x, 0, sizeof(*x));
	if (ariel_pad_sdl_match(&m, db, sizeof(db) - 1, n) != 0)
		return false;
	ariel_pad_xlat_set_sdl(x, &m);
	for (unsigned c = 0; c < ABS_CNT; c++)
		if (n->absbits[c / (8 * sizeof(unsigned long))] >> (c % (8 * sizeof(unsigned long))) & 1)
			ariel_pad_xlat_apply(x, EV_ABS, c, n->abs[c].value);
	ariel_pad_xlat_commit(x, t_us);
	return true;
}

/* A press and release must give exactly 'bit' in the title's state and 'sys' on the system side. */
static bool press_gives(struct ariel_pad_xlat *x, unsigned code, uint32_t bit, uint32_t sys)
{
	report(x, EV_KEY, code, 1);
	bool ok = x->last.buttons == bit && x->system == sys;
	report(x, EV_KEY, code, 0);
	return ok && x->last.buttons == 0 && x->system == 0;
}

static bool at_rest(const struct ariel_pad_data *s)
{
	return s->buttons == 0 && s->left_x == 128 && s->left_y == 128 && s->right_x == 128 &&
	       s->right_y == 128 && s->l2 == 0 && s->r2 == 0;
}

/* ---- Tests ---- */

static void test_crc_guid(void)
{
	struct ariel_pad_sdl_node n;
	uint8_t g[16];

	CHECK("crc", ariel_pad_sdl_crc16(0, "123456789", 9) == 0xBB3D, "CRC-16/ARC check value: 0x%04x",
	      ariel_pad_sdl_crc16(0, "123456789", 9));
	retro(&n, 0x0110);
	CHECK("crc", ariel_pad_sdl_crc16(0, n.name, strlen(n.name)) == 0x7e45, "the DragonRise name's CRC");

	static const uint8_t want[16] = { 0x03, 0x00, 0x45, 0x7e, 0x79, 0x00, 0x00, 0x00,
	                                  0x11, 0x00, 0x00, 0x00, 0x10, 0x01, 0x00, 0x00 };
	ariel_pad_sdl_guid(&n, g);
	CHECK("guid", memcmp(g, want, 16) == 0, "the DragonRise GUID");

	/* vendor 0: bus, CRC, then 11 characters of the name and a NUL (S2 SDL_joystick.c:2507-2516) */
	node_init(&n, 0, 0, 0, "Ariel Test Pad");
	ariel_pad_sdl_guid(&n, g);
	CHECK("guid", g[0] == 3 && g[2] == 0x79 && g[3] == 0x49 && memcmp(g + 4, "Ariel Test ", 11) == 0 &&
	      g[15] == 0, "the no-vendor GUID form");

	/* the Atari VCS fix-up: the version not used (S2 linux/SDL_sysjoystick.c:205-209) */
	node_init(&n, 0x3250, 0x1001, 0x0123, "Atari Classic Controller");
	ariel_pad_sdl_guid(&n, g);
	CHECK("guid", g[12] == 0 && g[13] == 0, "the Atari version not cleared");
}

static void test_match(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_sdl m;

	retro(&n, 0x0110);
	CHECK("guid", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 && m.found &&
	      !strcmp(m.name, "Retro Controller"), "0079:0011 v0110: '%s'", m.name);
	retro(&n, 0x0111);
	CHECK("version", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "Sega Saturn"), "v0111 is Sega Saturn's line: '%s'", m.name);
	retro(&n, 0x0100);
	CHECK("version", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "USB Gamepad"), "v0100 is USB Gamepad's line: '%s'", m.name);
	/* no line of this version: the first Linux line of the same id, versions cleared */
	retro(&n, 0x0222);
	CHECK("version", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "Retro Controller"), "v0222 falls back to the first: '%s'", m.name);
	/* the SN30 Pro's line has version 0 */
	node_init(&n, 0x2dc8, 0x6001, 0x0111, "8BitDo SN30 Pro");
	CHECK("version", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "8BitDo SN30 Pro"), "the SN30 Pro by version 0: '%s'", m.name);

	/* the Machenike in its plain HID mode is not listed (sdk/PROPOSAL-sdl-pads.md) */
	node_init(&n, 0x2345, 0xe02e, 0x0110, "Machenike G5 Pro");
	CHECK("nomap", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT && !m.found,
	      "an unlisted pad matched");

	/* 'crc:' honoured; the CRC in a line's GUID too */
	node_init(&n, 0x1234, 0x567a, 0x0100, "Ariel Test Pad");
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "Ariel crc right"), "crc: '%s'", m.name);
	node_init(&n, 0x1234, 0x567a, 0x0100, "Another Name");
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT,
	      "a crc: line matched another name: '%s'", m.name);
	node_init(&n, 0x1234, 0x567b, 0x0100, "Ariel Test Pad");
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "Ariel crc in guid"), "the GUID's CRC: '%s'", m.name);
	node_init(&n, 0x1234, 0x567b, 0x0100, "Another Name");
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT,
	      "the GUID's CRC matched another name");

	/* the PS5 Access Controller's real line carries the CRC 0x4b00 in its GUID. "Sony Interactive
	 * Entertainment Access Controller" has that CRC (the independent implementation); that it is
	 * the kernel's name for the pad is inferred from the match, not read from a device */
	node_init(&n, 0x054c, 0x0e5f, 0x0111, "Sony Interactive Entertainment Access Controller");
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == 0 &&
	      !strcmp(m.name, "PS5 Access Controller"), "the Access Controller: '%s'", m.name);
	node_init(&n, 0x054c, 0x0e5f, 0x0111, "PS5 Access Controller");   /* CRC 0xc846 */
	CHECK("crc", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT,
	      "the Access Controller's line matched another name's CRC");

	/* a line without 'platform:' and a hint off by default are not taken */
	node_init(&n, 0x1234, 0x567c, 0x0100, "x");
	CHECK("platform", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT,
	      "a line with no platform taken");
	node_init(&n, 0x1234, 0x567d, 0x0100, "x");
	CHECK("platform", ariel_pad_sdl_match(&m, db, sizeof(db) - 1, &n) == -ENOENT,
	      "a line with a hint off taken");
}

static void test_retro(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	retro(&n, 0x0110);
	CHECK("guid", take(&x, &n), "Retro Controller not matched");
	/* rest: X and Y at 128 -> SDL 128; nothing pressed, the half-axes not past their middle */
	CHECK("halfaxis", at_rest(&x.last), "not at rest: buttons 0x%x", x.last.buttons);
	/* the buttons: b0 = BTN_TRIGGER (0x120) .. b9 = 0x129, b10 = KEY_HOMEPAGE */
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 1, ARIEL_PAD_BUTTON_CROSS, 0), "a:b1");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 2, ARIEL_PAD_BUTTON_CIRCLE, 0), "b:b2");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 0, ARIEL_PAD_BUTTON_SQUARE, 0), "x:b0");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 3, ARIEL_PAD_BUTTON_TRIANGLE, 0), "y:b3");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 6, ARIEL_PAD_BUTTON_L1, 0), "leftshoulder:b6");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 4, ARIEL_PAD_BUTTON_R1, 0), "rightshoulder:b4");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 9, ARIEL_PAD_BUTTON_OPTIONS, 0), "start:b9");
	/* back with no touchpad in the entry: TOUCH_PAD (as xpad's View) */
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 8, ARIEL_PAD_BUTTON_TOUCH_PAD, 0), "back:b8");
	/* a trigger given as a button: 0 or 255, its bit on */
	report(&x, EV_KEY, BTN_TRIGGER + 7, 1);
	CHECK("buttons", x.last.l2 == 255 && x.last.buttons == ARIEL_PAD_BUTTON_L2, "lefttrigger:b7: l2 %u",
	      x.last.l2);
	report(&x, EV_KEY, BTN_TRIGGER + 7, 0);
	report(&x, EV_KEY, BTN_TRIGGER + 5, 1);
	CHECK("buttons", x.last.r2 == 255 && x.last.buttons == ARIEL_PAD_BUTTON_R2, "righttrigger:b5");
	report(&x, EV_KEY, BTN_TRIGGER + 5, 0);
	unsigned before = x.unmapped;
	report(&x, EV_KEY, KEY_HOMEPAGE, 1);
	CHECK("buttons", x.last.buttons == 0 && x.unmapped == before + 1, "b10 (no pair) gave 0x%x",
	      x.last.buttons);
	report(&x, EV_KEY, KEY_HOMEPAGE, 0);

	/* the D-pad on half-axes: -a1 pressed at or below -16384 (ABS_Y <= 63: 63 -> -16577,
	 * 64 -> -16320) */
	report(&x, EV_ABS, ABS_Y, 0);
	CHECK("halfaxis", x.last.buttons == ARIEL_PAD_BUTTON_UP, "Y 0: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_Y, 63);
	CHECK("halfaxis", x.last.buttons == ARIEL_PAD_BUTTON_UP, "Y 63: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_Y, 64);
	CHECK("halfaxis", x.last.buttons == 0, "Y 64: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_Y, 255);
	CHECK("halfaxis", x.last.buttons == ARIEL_PAD_BUTTON_DOWN, "Y 255: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_Y, 128);
	report(&x, EV_ABS, ABS_X, 0);
	CHECK("halfaxis", x.last.buttons == ARIEL_PAD_BUTTON_LEFT, "X 0: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_X, 255);
	CHECK("halfaxis", x.last.buttons == ARIEL_PAD_BUTTON_RIGHT, "X 255: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_X, 128);
	CHECK("halfaxis", at_rest(&x.last), "not at rest after the D-pad");
	CHECK("halfaxis", x.sdl.dead_zone_left == 0 && x.sdl.dead_zone_right == 0,
	      "no stick pairs, yet dead zones %u %u", x.sdl.dead_zone_left, x.sdl.dead_zone_right);
	/* the reset keeps the table and the mapping, clears the joystick state */
	report(&x, EV_KEY, BTN_TRIGGER + 1, 1);
	ariel_pad_xlat_reset(&x);
	CHECK("buttons", x.table == ARIEL_PAD_TABLE_SDL && x.sdl.found && at_rest(&x.last),
	      "the reset lost the mapping or kept a key");
	CHECK("buttons", press_gives(&x, BTN_TRIGGER + 1, ARIEL_PAD_BUTTON_CROSS, 0), "a:b1 after reset");

	/* no line of version 0 for Linux: the version-0 device falls back to the first Linux line
	 * (Retro Controller, dpdown:+a1); the Windows and Mac lines (a4) are not taken */
	retro(&n, 0x0000);
	CHECK("version", take(&x, &n), "v0000 not matched");
	report(&x, EV_ABS, ABS_Y, 255);
	CHECK("platform", x.last.buttons == ARIEL_PAD_BUTTON_DOWN, "v0000 Y 255: 0x%x (not dpdown:+a1)",
	      x.last.buttons);
}

static void test_ultimate(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	ultimate(&n);
	CHECK("guid", take(&x, &n), "8BitDo Ultimate not matched");
	CHECK("buttons", at_rest(&x.last), "not at rest: 0x%x l %u,%u", x.last.buttons, x.last.left_x,
	      x.last.left_y);
	CHECK("buttons", press_gives(&x, BTN_SOUTH, ARIEL_PAD_BUTTON_CROSS, 0), "a:b0");
	CHECK("buttons", press_gives(&x, BTN_EAST, ARIEL_PAD_BUTTON_CIRCLE, 0), "b:b1");
	CHECK("buttons", press_gives(&x, BTN_NORTH, ARIEL_PAD_BUTTON_SQUARE, 0), "x:b3 (0x133)");
	CHECK("buttons", press_gives(&x, BTN_WEST, ARIEL_PAD_BUTTON_TRIANGLE, 0), "y:b4 (0x134)");
	CHECK("buttons", press_gives(&x, BTN_TL, ARIEL_PAD_BUTTON_L1, 0), "leftshoulder:b6");
	CHECK("buttons", press_gives(&x, BTN_TR, ARIEL_PAD_BUTTON_R1, 0), "rightshoulder:b7");
	CHECK("buttons", press_gives(&x, BTN_THUMBL, ARIEL_PAD_BUTTON_L3, 0), "leftstick:b13");
	CHECK("buttons", press_gives(&x, BTN_THUMBR, ARIEL_PAD_BUTTON_R3, 0), "rightstick:b14");
	CHECK("buttons", press_gives(&x, BTN_START, ARIEL_PAD_BUTTON_OPTIONS, 0), "start:b11");
	CHECK("buttons", press_gives(&x, BTN_SELECT, ARIEL_PAD_BUTTON_TOUCH_PAD, 0), "back:b10");
	CHECK("buttons", press_gives(&x, BTN_MODE, 0, ARIEL_PAD_SYSTEM_HOME), "guide:b12 -> Home only");
	/* b26 = the 12th BTN_TRIGGER_HAPPY: misc1 -> Create, on the system side only */
	CHECK("buttons", press_gives(&x, BTN_TRIGGER_HAPPY1 + 11, 0, ARIEL_PAD_SYSTEM_CREATE),
	      "misc1:b26 -> Create only");
	unsigned before = x.unmapped;
	CHECK("buttons", press_gives(&x, BTN_TRIGGER_HAPPY1 + 9, 0, 0) && x.unmapped == before,
	      "paddle1:b24 gave a bit, or counted as unmapped");

	/* the sticks: a0 X, a1 Y, a2 Z, a3 RX; 0 -> -32768 -> 0, 255 -> 32767 -> 255, up 0 */
	report(&x, EV_ABS, ABS_X, 0);
	CHECK("buttons", x.last.left_x == 0, "left x 0 -> %u", x.last.left_x);
	report(&x, EV_ABS, ABS_X, 255);
	CHECK("buttons", x.last.left_x == 255, "left x 255 -> %u", x.last.left_x);
	report(&x, EV_ABS, ABS_X, 128);
	report(&x, EV_ABS, ABS_Y, 0);
	CHECK("buttons", x.last.left_y == 0 && x.last.buttons == 0, "left y up -> %u", x.last.left_y);
	report(&x, EV_ABS, ABS_Y, 128);
	report(&x, EV_ABS, ABS_Z, 255);
	CHECK("buttons", x.last.right_x == 255, "right x (a2 = ABS_Z) -> %u", x.last.right_x);
	report(&x, EV_ABS, ABS_Z, 128);
	report(&x, EV_ABS, ABS_RX, 0);
	CHECK("buttons", x.last.right_y == 0, "right y (a3 = ABS_RX) -> %u", x.last.right_y);
	report(&x, EV_ABS, ABS_RX, 128);
	/* the triggers: a5 = RZ left, a4 = RY right; 0..255 -> 0..32767 -> >> 7; the bit above 0 */
	report(&x, EV_ABS, ABS_RZ, 255);
	CHECK("buttons", x.last.l2 == 255 && x.last.buttons == ARIEL_PAD_BUTTON_L2, "l2 255: %u", x.last.l2);
	report(&x, EV_ABS, ABS_RZ, 1);   /* -32511 -> 128 of 32767 -> 1 */
	CHECK("buttons", x.last.l2 == 1 && x.last.buttons == ARIEL_PAD_BUTTON_L2, "l2 1: %u", x.last.l2);
	report(&x, EV_ABS, ABS_RZ, 0);
	CHECK("buttons", x.last.l2 == 0 && x.last.buttons == 0, "l2 0: %u", x.last.l2);
	report(&x, EV_ABS, ABS_RY, 255);
	CHECK("buttons", x.last.r2 == 255 && x.last.buttons == ARIEL_PAD_BUTTON_R2, "r2 255");
	report(&x, EV_ABS, ABS_RY, 0);
	/* the hat */
	report(&x, EV_ABS, ABS_HAT0Y, -1);
	CHECK("hat", x.last.buttons == ARIEL_PAD_BUTTON_UP, "hat up: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_HAT0X, 1);
	CHECK("hat", x.last.buttons == (ARIEL_PAD_BUTTON_UP | ARIEL_PAD_BUTTON_RIGHT), "hat up-right");
	report(&x, EV_ABS, ABS_HAT0Y, 1);
	CHECK("hat", x.last.buttons == (ARIEL_PAD_BUTTON_DOWN | ARIEL_PAD_BUTTON_RIGHT), "hat down-right");
	report(&x, EV_ABS, ABS_HAT0X, 0);
	report(&x, EV_ABS, ABS_HAT0Y, 0);
	CHECK("hat", at_rest(&x.last), "not at rest after the sequence: 0x%x", x.last.buttons);
	/* 5A: hid-generic's flat 15 on 0..255 -> 15 */
	CHECK("buttons", x.sdl.dead_zone_left == 15 && x.sdl.dead_zone_right == 15, "dead zones %u %u",
	      x.sdl.dead_zone_left, x.sdl.dead_zone_right);
	CHECK("buttons", !strcmp(x.sdl.name, "8BitDo Ultimate"), "name '%s'", x.sdl.name);
}

static void test_touchpad_back(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	/* BDA PS4 Fightpad: b0..b13 = BTN_SOUTH..BTN_THUMBL; touchpad:b13, back:b8 */
	node_init(&n, 0x20d6, 0x792a, 0x0111, "BDA PS4 Fightpad");
	keys(&n, BTN_SOUTH, 14);
	stick(&n, ABS_X);
	stick(&n, ABS_Y);
	stick(&n, ABS_Z);
	absax(&n, ABS_RX, 0, 255, 0, 0);   /* lefttrigger:a3 */
	absax(&n, ABS_RY, 0, 255, 0, 0);   /* righttrigger:a4 */
	n.abs[ABS_RX].value = n.abs[ABS_RY].value = 0;
	stick(&n, ABS_RZ);
	hat_pair(&n, 0);
	CHECK("guid", take(&x, &n), "BDA PS4 Fightpad not matched");
	CHECK("buttons", x.sdl.has_touchpad, "touchpad not seen in the entry");
	CHECK("buttons", press_gives(&x, BTN_THUMBL, ARIEL_PAD_BUTTON_TOUCH_PAD, 0), "touchpad:b13");
	CHECK("buttons", press_gives(&x, BTN_TL2, 0, ARIEL_PAD_SYSTEM_CREATE),
	      "back:b8 with a touchpad -> Create only");
}

static void test_invert_and_triggers(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	/* Cyber Gadget GameCube: a0..a5 = X Y Z RX RY RZ; righty:a3~ (RX inverted), lefttrigger:a4
	 * (RY, a whole axis to 0..32767) */
	node_init(&n, 0x0926, 0x8888, 0x0100, "Cyber Gadget GameCube Controller");
	keys(&n, BTN_TRIGGER, 12);
	stick(&n, ABS_X);
	stick(&n, ABS_Y);
	stick(&n, ABS_Z);
	stick(&n, ABS_RX);
	absax(&n, ABS_RY, 0, 255, 0, 0);
	absax(&n, ABS_RZ, 0, 255, 0, 0);
	hat_pair(&n, 0);
	n.abs[ABS_RY].value = 0;
	n.abs[ABS_RZ].value = 0;
	CHECK("guid", take(&x, &n), "GameCube not matched");
	/* the inverted axis at its rest 128: SDL 128 -> (128 - 32767) / -65535 * 65535 - 32768, about
	 * -129 by float rounding -> 127 (a whole axis inverted is not centred on 128 exactly) */
	CHECK("invert", x.last.buttons == 0 && x.last.left_x == 128 && x.last.left_y == 128 &&
	      x.last.right_x == 128 && (x.last.right_y == 127 || x.last.right_y == 128) &&
	      x.last.l2 == 0 && x.last.r2 == 0, "not at rest: ry %u l2 %u", x.last.right_y, x.last.l2);
	report(&x, EV_ABS, ABS_RX, 255);
	CHECK("invert", x.last.right_y == 0, "righty:a3~ at 255 -> %u (0 expected)", x.last.right_y);
	report(&x, EV_ABS, ABS_RX, 0);
	CHECK("invert", x.last.right_y == 255, "righty:a3~ at 0 -> %u (255 expected)", x.last.right_y);
	report(&x, EV_ABS, ABS_RX, 128);
	report(&x, EV_ABS, ABS_RY, 255);
	CHECK("invert", x.last.l2 == 255 && (x.last.buttons & ARIEL_PAD_BUTTON_L2), "lefttrigger:a4 255");
	report(&x, EV_ABS, ABS_RY, 128);   /* 128 -> 16447 -> 128 */
	CHECK("invert", x.last.l2 == 128, "lefttrigger:a4 at 128 -> %u", x.last.l2);
}

static void test_hat_axes(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	/* Hori Fightstick VX: the left stick from the hat (+leftx:h0.2, -lefty:h0.1 ...) */
	node_init(&n, 0x1bad, 0xf503, 0x0533, "Hori Fightstick VX");
	keys(&n, BTN_SOUTH, 11);
	stick(&n, ABS_X);
	stick(&n, ABS_Y);
	hat_pair(&n, 0);
	CHECK("guid", take(&x, &n), "Hori not matched");
	report(&x, EV_ABS, ABS_HAT0X, 1);
	CHECK("hat", x.last.left_x == 255 && x.last.buttons == 0, "+leftx:h0.2 -> %u", x.last.left_x);
	report(&x, EV_ABS, ABS_HAT0X, -1);
	CHECK("hat", x.last.left_x == 0, "-leftx:h0.8 -> %u", x.last.left_x);
	report(&x, EV_ABS, ABS_HAT0X, 0);
	report(&x, EV_ABS, ABS_HAT0Y, -1);
	CHECK("hat", x.last.left_y == 0 && x.last.left_x == 128, "-lefty:h0.1 -> %u", x.last.left_y);
	report(&x, EV_ABS, ABS_HAT0Y, 0);
	CHECK("hat", at_rest(&x.last), "not at rest");
	CHECK("buttons", press_gives(&x, BTN_C, ARIEL_PAD_BUTTON_SQUARE, 0), "x:b2 (BTN_C)");

	/* an analog hat pair (0..255, flat 15) stays axes a2 a3; the digital HAT1 is h0 */
	node_init(&n, 0x1234, 0x5678, 0x0100, "Ariel Test Pad");
	keys(&n, BTN_SOUTH, 1);
	stick(&n, ABS_X);
	stick(&n, ABS_Y);
	stick(&n, ABS_HAT0X);
	stick(&n, ABS_HAT0Y);
	hat_pair(&n, 1);
	CHECK("guid", take(&x, &n), "the analog hat pad not matched");
	report(&x, EV_ABS, ABS_HAT0X, 255);
	CHECK("hat", x.last.right_x == 255, "rightx:a2 (ABS_HAT0X, analog) -> %u", x.last.right_x);
	report(&x, EV_ABS, ABS_HAT0Y, 0);
	CHECK("hat", x.last.right_y == 0 && !(x.last.buttons & ARIEL_PAD_BUTTON_UP),
	      "righty:a3 (ABS_HAT0Y) -> %u, buttons 0x%x", x.last.right_y, x.last.buttons);
	report(&x, EV_ABS, ABS_HAT1Y, -1);
	CHECK("hat", x.last.buttons == ARIEL_PAD_BUTTON_UP, "dpup:h0.1 (HAT1) -> 0x%x", x.last.buttons);

	/* a digital hat of a wide range (fuzz, flat, resolution 0): the one-third band, widened by
	 * a value past the range (S2 :1806-1824) */
	node_init(&n, 0x1234, 0x5679, 0x0100, "Ariel Test Pad");
	keys(&n, BTN_SOUTH, 1);
	stick(&n, ABS_X);
	absax(&n, ABS_HAT0X, -127, 127, 0, 0);
	absax(&n, ABS_HAT0Y, -127, 127, 0, 0);
	CHECK("guid", take(&x, &n), "the wide hat pad not matched");
	report(&x, EV_ABS, ABS_HAT0Y, -42);   /* -42 < -127 / 3 = -42: no */
	CHECK("hat", x.last.buttons == 0, "-42 is inside the band: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_HAT0Y, -43);
	CHECK("hat", x.last.buttons == ARIEL_PAD_BUTTON_UP, "-43 is up: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_HAT0Y, -200);   /* the minimum becomes -200: the band -66 */
	report(&x, EV_ABS, ABS_HAT0Y, -60);
	CHECK("hat", x.last.buttons == 0, "-60 after a -200: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_HAT0Y, 43);
	CHECK("hat", x.last.buttons == ARIEL_PAD_BUTTON_DOWN, "43 is down: 0x%x", x.last.buttons);
}

static void test_classify(void)
{
	unsigned long evb[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long absb[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	const char *real = "/sys/devices/pci0000:00/usb1/1-3/1-3:1.0/0003:0079:0011.0004/input/input20";

	setb(evb, EV_KEY);
	setb(evb, EV_ABS);
	setb(absb, ABS_X);
	struct { unsigned code; const char *driver; enum ariel_pad_device_class want; } cases[] = {
		{ BTN_TRIGGER, "hid-generic", ARIEL_PAD_DEVICE_NO_TABLE },          /* a Joystick app */
		{ BTN_JOYSTICK + 15, "hid-generic", ARIEL_PAD_DEVICE_NO_TABLE },
		{ BTN_GAMEPAD, "hid-generic", ARIEL_PAD_DEVICE_NO_TABLE },
		{ BTN_GAMEPAD + 15, "hid-generic", ARIEL_PAD_DEVICE_NO_TABLE },
		{ BTN_LEFT, "hid-generic", ARIEL_PAD_DEVICE_NOT_A_PAD },            /* a mouse's key */
		{ BTN_DIGI, "hid-generic", ARIEL_PAD_DEVICE_NOT_A_PAD },            /* 0x140, a pen */
		{ BTN_TRIGGER_HAPPY1, "hid-generic", ARIEL_PAD_DEVICE_NOT_A_PAD },
		{ BTN_TRIGGER, "playstation", ARIEL_PAD_DEVICE_NOT_A_PAD },         /* tables keep BTN_SOUTH */
		{ BTN_SOUTH, "playstation", ARIEL_PAD_DEVICE_OK },
		{ BTN_SOUTH, "xpad", ARIEL_PAD_DEVICE_OK },
	};
	for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		unsigned long keyb[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
		setb(keyb, cases[i].code);
		enum ariel_pad_device_class c = ariel_pad_classify(evb, keyb, absb, real, cases[i].driver);
		CHECK("nomap", c == cases[i].want, "key 0x%x driver %s: %s", cases[i].code, cases[i].driver,
		      ariel_pad_device_class_name(c));
	}

	struct ariel_pad_sdl_node n;
	struct ariel_pad_sdl m;
	retro(&n, 0x0110);
	CHECK("nomap", ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_NO_TABLE, db, sizeof(db) - 1, &n, &m) ==
	      ARIEL_PAD_DEVICE_OK && m.found, "a listed generic pad refused");
	node_init(&n, 0x2345, 0xe02e, 0x0110, "Machenike G5 Pro");
	enum ariel_pad_device_class c = ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_NO_TABLE, db, sizeof(db) - 1,
	                                                       &n, &m);
	CHECK("nomap", c == ARIEL_PAD_DEVICE_NO_MAPPING && !m.found, "an unlisted pad: %s",
	      ariel_pad_device_class_name(c));
	CHECK("nomap", !strcmp(ariel_pad_device_class_name(ARIEL_PAD_DEVICE_NO_MAPPING),
	                       "no mapping for its USB id"), "the reason's text");
	/* no database text (the file could not be read): its own reason, not "no mapping" */
	retro(&n, 0x0110);
	c = ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_NO_TABLE, NULL, 0, &n, &m);
	CHECK("nomap", c == ARIEL_PAD_DEVICE_NO_DATABASE && !m.found &&
	      !strcmp(ariel_pad_device_class_name(c), "the pad database cannot be read"),
	      "no database: %s", ariel_pad_device_class_name(c));
	/* xpad's and playstation's pads are listed in the database, yet keep their own tables */
	node_init(&n, 0x045e, 0x028e, 0x0110, "Microsoft X-Box 360 pad");
	keys(&n, BTN_SOUTH, 15);
	c = ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_OK, db, sizeof(db) - 1, &n, &m);
	CHECK("table", c == ARIEL_PAD_DEVICE_OK && !m.found, "the xpad pad sent to the database ('%s')",
	      m.name);
	node_init(&n, 0x054c, 0x09cc, 0x8111, "Sony Interactive Entertainment Wireless Controller");
	keys(&n, BTN_SOUTH, 15);
	c = ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_OK, db, sizeof(db) - 1, &n, &m);
	CHECK("table", c == ARIEL_PAD_DEVICE_OK && !m.found, "the playstation pad sent to the database");
	CHECK("table", ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_VIRTUAL, db, sizeof(db) - 1, &n, &m) ==
	      ARIEL_PAD_DEVICE_VIRTUAL && !m.found, "a virtual node sent to the database");
	CHECK("table", ariel_pad_classify_sdl(ARIEL_PAD_DEVICE_NOT_A_PAD, db, sizeof(db) - 1, &n, &m) ==
	      ARIEL_PAD_DEVICE_NOT_A_PAD, "not a pad changed");
}

/* Pairs naming axes the node lacks (a7, a8, a9 on a node with only X and Y): a deliberate
 * deviation from SDL, which reads such an input as 0 (a trigger half pressed, 16383 -> 127 with
 * its bit; a whole axis as a button pressed, 0 >= its middle -1). Ariel gives nothing. */
static void test_absent(void)
{
	struct ariel_pad_sdl_node n;
	struct ariel_pad_xlat x;

	node_init(&n, 0x1234, 0x567e, 0x0100, "Ariel Test Pad");
	keys(&n, BTN_SOUTH, 1);
	stick(&n, ABS_X);
	stick(&n, ABS_Y);
	CHECK("guid", take(&x, &n), "the absent-axes pad not matched");
	CHECK("absent", x.last.l2 == 0 && x.last.r2 == 0, "absent triggers: l2 %u r2 %u", x.last.l2,
	      x.last.r2);
	CHECK("absent", !(x.last.buttons & (ARIEL_PAD_BUTTON_L2 | ARIEL_PAD_BUTTON_R2)),
	      "absent triggers hold their bits: 0x%x", x.last.buttons);
	CHECK("absent", !(x.last.buttons & ARIEL_PAD_BUTTON_CIRCLE), "b:a9 (absent) pressed: 0x%x",
	      x.last.buttons);
	CHECK("absent", press_gives(&x, BTN_SOUTH, ARIEL_PAD_BUTTON_CROSS, 0), "a:b0 alone");
}

static void test_read_db(void)
{
	char path[] = "/tmp/pad_sdl_test.XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0) {
		CHECK("crc", 0, "mkstemp: %s", strerror(errno));
		return;
	}
	CHECK("crc", write(fd, db, sizeof(db) - 1) == (ssize_t)(sizeof(db) - 1), "write");
	close(fd);
	size_t len = 0;
	char *text = ariel_pad_sdl_read_db(path, &len);
	CHECK("crc", text && len == sizeof(db) - 1 && !memcmp(text, db, len) && text[len] == 0,
	      "the file read back");
	free(text);
	unlink(path);
	errno = 0;
	CHECK("crc", !ariel_pad_sdl_read_db("/nonexistent/gamecontrollerdb.txt", &len) && errno == ENOENT,
	      "a missing file");
	/* a read that fails after the open (a directory: read() gives EISDIR): no buffer */
	errno = 0;
	text = ariel_pad_sdl_read_db("/tmp", &len);
	CHECK("crc", !text && errno == EISDIR, "a failing read gave a buffer or errno %d", errno);
	free(text);
	/* larger than 16 MiB (a sparse file): EFBIG */
	char big[] = "/tmp/pad_sdl_test_big.XXXXXX";
	fd = mkstemp(big);
	if (fd >= 0) {
		CHECK("crc", ftruncate(fd, (off_t)17 << 20) == 0, "ftruncate");
		close(fd);
		errno = 0;
		text = ariel_pad_sdl_read_db(big, &len);
		CHECK("crc", !text && errno == EFBIG, "an oversize file: errno %d", errno);
		free(text);
		unlink(big);
	}
}

int main(void)
{
	test_crc_guid();
	test_match();
	test_retro();
	test_ultimate();
	test_touchpad_back();
	test_invert_and_triggers();
	test_hat_axes();
	test_classify();
	test_absent();
	test_read_db();
	printf("pad_sdl_test (mutation %d): %d check failures\n",
#ifdef ARIEL_PAD_SDL_MUTATION
	       ARIEL_PAD_SDL_MUTATION,
#else
	       0,
#endif
	       fails);
	return fails == 0 ? 0 : 3;
}
