/* SPDX-License-Identifier: MIT */
/*
 * sdk/PROPOSAL-sony-pads.md step 1 (CPU, no device): the playstation table, the touch pad's
 * click from the sibling Touchpad node, Create as a system button, the classification.
 *
 * The expected values are written by hand from Linux 6.18.62 drivers/hid/hid-playstation.c (HP):
 * ps_gamepad_buttons[] (HP:555-567: BTN_WEST Square, BTN_NORTH Triangle, BTN_EAST Circle,
 * BTN_SOUTH Cross, BTN_TL2 / BTN_TR2 the L2 / R2 bits, BTN_SELECT Create, BTN_MODE PS), the axes
 * 0..255 rest 128 (HP:757-769), the click as BTN_LEFT on the Touchpad node (HP:949, 1586), and the
 * PS5 bits (sdk/include/ariel/pad.h). Not computed by the code under test.
 *
 * The sibling search runs on a fake sysfs tree made under a temporary folder: one DualShock 4
 * (gamepad event5, Motion Sensors event6, Touchpad event7, one HID parent), a second controller's
 * Touchpad (event9, another parent) and the board's xpad pad (event3).
 *
 * Each control plants a defect the checks must see:
 *   ns-swap       xpad's rows (BTN_NORTH Square, BTN_WEST Triangle) on a Sony pad: must fail
 *   create-leak   Create in the title's buttons instead of the system's: must fail
 *   l2-analog     the L2 bit from the analog value (xpad's rule) where the pad's bit is off
 *   stick-shift   the sticks through xpad's conversion: the end 0 is not 0 any more
 *   half-commit   a touch commit from the gamepad state being built: carries a half report
 *   no-sibling    the search with the Touchpad's properties lacking BUTTONPAD: must find none
 *   other-parent  the search taking a Touchpad of another controller: must be refused
 *   motion-pad    the Motion node (ABS_X, no BTN_SOUTH) taken as a pad: must be refused
 *   generic-pad   a hid-generic gamepad accepted: must be refused
 *   uhid          a build with ARIEL_PAD_UHID_MUTATION=1 refuses every /devices/virtual node:
 *                 the uhid-playstation case must fail (check-pad-sony)
 * Exit 0 = all checks right and every control seen; 3 = a check or a control failed.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ariel/pad.h"

static int fails;

#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static unsigned long t_us = 1000000;

static struct input_event ev(unsigned type, unsigned code, int value)
{
	struct input_event e;
	memset(&e, 0, sizeof(e));
	e.input_event_sec = (long)(t_us / 1000000u);
	e.input_event_usec = (long)(t_us % 1000000u);
	e.type = (unsigned short)type;
	e.code = (unsigned short)code;
	e.value = value;
	return e;
}

/* One gamepad report: one value, then SYN_REPORT. */
static int report(struct ariel_pad_xlat *x, unsigned type, unsigned code, int value)
{
	struct input_event e = ev(type, code, value);
	ariel_pad_xlat_event(x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0);
	t_us += 4000;
	return ariel_pad_xlat_event(x, &e);
}

/* One Touchpad report: the click, then its SYN_REPORT. */
static int touch_report(struct ariel_pad_xlat *x, int down)
{
	struct input_event e = ev(EV_KEY, BTN_LEFT, down);
	ariel_pad_xlat_touch_event(x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0);
	t_us += 4000;
	return ariel_pad_xlat_touch_event(x, &e);
}

static void ps_xlat(struct ariel_pad_xlat *x)
{
	memset(x, 0, sizeof(*x));
	x->table = ARIEL_PAD_TABLE_PLAYSTATION;
	ariel_pad_xlat_reset(x);
}

static bool at_rest(const struct ariel_pad_data *s)
{
	return s->buttons == 0 && s->left_x == 128 && s->left_y == 128 && s->right_x == 128 &&
	       s->right_y == 128 && s->l2 == 0 && s->r2 == 0;
}

/* A press and a release must give exactly 'bit' in the title's state and no system bit. */
static bool press_gives(struct ariel_pad_xlat *x, unsigned code, uint32_t bit)
{
	report(x, EV_KEY, code, 1);
	bool ok = x->last.buttons == bit && x->system == 0;
	report(x, EV_KEY, code, 0);
	return ok && x->last.buttons == 0;
}

/* A press must give only 'sys' on the system side and nothing in the title's state. */
static bool system_only(struct ariel_pad_xlat *x, unsigned code, uint32_t sys)
{
	report(x, EV_KEY, code, 1);
	bool ok = x->last.buttons == 0 && x->system == sys;
	report(x, EV_KEY, code, 0);
	return ok && x->system == 0;
}

struct key_case { const char *name; unsigned code; uint32_t bit; };

static const struct key_case keys[] = {
	{ "Cross BTN_SOUTH",     BTN_SOUTH,  ARIEL_PAD_BUTTON_CROSS },
	{ "Circle BTN_EAST",     BTN_EAST,   ARIEL_PAD_BUTTON_CIRCLE },
	{ "Triangle BTN_NORTH",  BTN_NORTH,  ARIEL_PAD_BUTTON_TRIANGLE },
	{ "Square BTN_WEST",     BTN_WEST,   ARIEL_PAD_BUTTON_SQUARE },
	{ "L1 BTN_TL",           BTN_TL,     ARIEL_PAD_BUTTON_L1 },
	{ "R1 BTN_TR",           BTN_TR,     ARIEL_PAD_BUTTON_R1 },
	{ "L2 BTN_TL2",          BTN_TL2,    ARIEL_PAD_BUTTON_L2 },
	{ "R2 BTN_TR2",          BTN_TR2,    ARIEL_PAD_BUTTON_R2 },
	{ "Options BTN_START",   BTN_START,  ARIEL_PAD_BUTTON_OPTIONS },
	{ "L3 BTN_THUMBL",       BTN_THUMBL, ARIEL_PAD_BUTTON_L3 },
	{ "R3 BTN_THUMBR",       BTN_THUMBR, ARIEL_PAD_BUTTON_R3 },
};

static void test_table(void)
{
	struct ariel_pad_xlat x;

	CHECK(ariel_pad_table_for_driver("playstation") == ARIEL_PAD_TABLE_PLAYSTATION,
	      "the playstation driver has no table");
	CHECK(ariel_pad_table_for_driver("xpad") == ARIEL_PAD_TABLE_XPAD, "xpad lost its table");
	CHECK(ariel_pad_table_for_driver("hid-generic") < 0, "hid-generic got a table");
	CHECK(ariel_pad_table_for_driver(NULL) < 0, "a null driver got a table");

	ps_xlat(&x);
	CHECK(at_rest(&x.last), "a new playstation translator is not at rest");
	for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		CHECK(press_gives(&x, keys[i].code, keys[i].bit), "%s: not exactly its bit",
		      keys[i].name);
	CHECK(system_only(&x, BTN_MODE, ARIEL_PAD_SYSTEM_HOME), "PS: not only Home on the system side");
	CHECK(system_only(&x, BTN_SELECT, ARIEL_PAD_SYSTEM_CREATE),
	      "Create: not only the system's Create bit");
	CHECK(x.unmapped == 0, "%u events not mapped", x.unmapped);

	/* the sticks: the driver's byte as it is (rest 128, ends 0 and 255) */
	report(&x, EV_ABS, ABS_X, 0);
	CHECK(x.last.left_x == 0, "left x 0 -> %u", x.last.left_x);
	report(&x, EV_ABS, ABS_Y, 255);
	CHECK(x.last.left_y == 255, "left y 255 -> %u", x.last.left_y);
	report(&x, EV_ABS, ABS_RX, 128);
	CHECK(x.last.right_x == 128, "right x 128 -> %u", x.last.right_x);
	report(&x, EV_ABS, ABS_RY, 300);
	CHECK(x.last.right_y == 255, "right y 300 not clamped: %u", x.last.right_y);
	report(&x, EV_ABS, ABS_X, 128);
	report(&x, EV_ABS, ABS_Y, 128);
	report(&x, EV_ABS, ABS_RY, 128);

	/* the triggers: the analog value only; the bits are the controller's (2A) */
	report(&x, EV_ABS, ABS_Z, 40);
	CHECK(x.last.l2 == 40 && !(x.last.buttons & ARIEL_PAD_BUTTON_L2),
	      "L2 analog 40 without the pad's bit: l2 %u buttons 0x%x", x.last.l2, x.last.buttons);
	report(&x, EV_KEY, BTN_TL2, 1);
	CHECK(x.last.l2 == 40 && (x.last.buttons & ARIEL_PAD_BUTTON_L2), "L2 bit with BTN_TL2");
	report(&x, EV_KEY, BTN_TL2, 0);
	report(&x, EV_ABS, ABS_Z, 0);
	report(&x, EV_ABS, ABS_RZ, 255);
	CHECK(x.last.r2 == 255 && !(x.last.buttons & ARIEL_PAD_BUTTON_R2), "R2 analog 255");
	report(&x, EV_ABS, ABS_RZ, 0);

	/* the hat, as xpad's (HP:570-573; up -1) */
	report(&x, EV_ABS, ABS_HAT0Y, -1);
	CHECK(x.last.buttons == ARIEL_PAD_BUTTON_UP, "hat up: 0x%x", x.last.buttons);
	report(&x, EV_ABS, ABS_HAT0Y, 0);
	CHECK(at_rest(&x.last), "not at rest after the sequence");

	/* the reset (a reconnection) keeps the table */
	ariel_pad_xlat_reset(&x);
	CHECK(x.table == ARIEL_PAD_TABLE_PLAYSTATION, "the reset lost the table");

	/* a zeroed translator is xpad's: BTN_NORTH is Square there, Create is View = TOUCH_PAD */
	struct ariel_pad_xlat xp;
	memset(&xp, 0, sizeof(xp));
	ariel_pad_xlat_reset(&xp);
	CHECK(press_gives(&xp, BTN_NORTH, ARIEL_PAD_BUTTON_SQUARE), "xpad BTN_NORTH changed");
	CHECK(press_gives(&xp, BTN_SELECT, ARIEL_PAD_BUTTON_TOUCH_PAD), "xpad View changed");
}

static void test_touch(void)
{
	struct ariel_pad_xlat x;
	struct ariel_pad_data out[8];

	ps_xlat(&x);
	CHECK(touch_report(&x, 1) == ARIEL_PAD_XLAT_STATE, "the click gave no state");
	CHECK(x.last.buttons == ARIEL_PAD_BUTTON_TOUCH_PAD, "click: 0x%x", x.last.buttons);
	CHECK(touch_report(&x, 1) == ARIEL_PAD_XLAT_NONE, "the click held gave a new state");
	/* a gamepad report while the click is held carries it */
	report(&x, EV_KEY, BTN_SOUTH, 1);
	CHECK(x.last.buttons == (ARIEL_PAD_BUTTON_TOUCH_PAD | ARIEL_PAD_BUTTON_CROSS),
	      "Cross with the click held: 0x%x", x.last.buttons);
	report(&x, EV_KEY, BTN_SOUTH, 0);
	touch_report(&x, 0);
	CHECK(x.last.buttons == 0, "the click released: 0x%x", x.last.buttons);
	ariel_pad_xlat_pop(&x, out, 8);

	/* a gamepad report half read (no SYN_REPORT yet) when the click arrives: the touch state
	 * must not carry the half report */
	struct input_event e = ev(EV_KEY, BTN_EAST, 1);
	ariel_pad_xlat_event(&x, &e);
	touch_report(&x, 1);
	CHECK(x.last.buttons == ARIEL_PAD_BUTTON_TOUCH_PAD,
	      "a touch state carried a half gamepad report: 0x%x", x.last.buttons);
	e = ev(EV_SYN, SYN_REPORT, 0);
	ariel_pad_xlat_event(&x, &e);
	CHECK(x.last.buttons == (ARIEL_PAD_BUTTON_TOUCH_PAD | ARIEL_PAD_BUTTON_CIRCLE),
	      "the gamepad report after the click: 0x%x", x.last.buttons);
	int n = ariel_pad_xlat_pop(&x, out, 8);
	CHECK(n == 2 && out[0].buttons == ARIEL_PAD_BUTTON_TOUCH_PAD &&
	      out[1].buttons == (ARIEL_PAD_BUTTON_TOUCH_PAD | ARIEL_PAD_BUTTON_CIRCLE),
	      "the queue: %d states", n);

	/* SYN_DROPPED on the Touchpad node: events ignored, then a reread */
	e = ev(EV_SYN, SYN_DROPPED, 0);
	ariel_pad_xlat_touch_event(&x, &e);
	e = ev(EV_KEY, BTN_LEFT, 0);
	ariel_pad_xlat_touch_event(&x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0);
	CHECK(ariel_pad_xlat_touch_event(&x, &e) == ARIEL_PAD_XLAT_RESYNC, "no resync after a drop");
	CHECK(x.last.buttons & ARIEL_PAD_BUTTON_TOUCH_PAD, "a dropped event was applied");
	ariel_pad_xlat_touch_set(&x, false, t_us);
	CHECK(!(x.last.buttons & ARIEL_PAD_BUTTON_TOUCH_PAD), "the reread did not clear the click");
	CHECK(x.system == 0, "the click reached the system side");
}

/* ---- The fake sysfs tree ---- */

static char root[64];

static void mk(const char *rel)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/%s", root, rel);
	for (char *c = p + strlen(root) + 1; *c; c++) {
		if (*c == '/') {
			*c = 0;
			mkdir(p, 0755);
			*c = '/';
		}
	}
	mkdir(p, 0755);
}

static void put(const char *rel, const char *text)
{
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/%s", root, rel);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void link_to(const char *target_rel, const char *rel)
{
	char t[PATH_MAX], p[PATH_MAX];
	snprintf(t, sizeof(t), "%s/%s", root, target_rel);
	snprintf(p, sizeof(p), "%s/%s", root, rel);
	unlink(p);
	if (symlink(t, p) != 0)
		printf("symlink %s: %s\n", p, strerror(errno));
}

/* eventN under input dev 'in' of HID device 'hid', with its properties text. */
static void node(int n, const char *hid, int in, const char *props)
{
	char d[160], r[192], c[64];
	snprintf(d, sizeof(d), "sys/devices/usb/%s/input/input%d", hid, in);
	mk(d);
	snprintf(r, sizeof(r), "%s/properties", d);
	put(r, props);
	snprintf(r, sizeof(r), "%s/device", d);
	snprintf(c, sizeof(c), "sys/devices/usb/%s", hid);
	link_to(c, r);
	snprintf(c, sizeof(c), "sys/class/input/event%d", n);
	mk(c);
	snprintf(r, sizeof(r), "%s/device", c);
	link_to(d, r);
	snprintf(c, sizeof(c), "dev/input/event%d", n);
	put(c, "");
}

static void make_tree(void)
{
	snprintf(root, sizeof(root), "/tmp/pad_sony_test.XXXXXX");
	if (!mkdtemp(root)) {
		printf("mkdtemp: %s\n", strerror(errno));
		exit(3);
	}
	mk("dev/input");
	/* a DualShock 4 v2: gamepad (no properties), Motion Sensors (ACCELEROMETER 0x06: bit 6 ->
	 * 0x40), Touchpad (BUTTONPAD 0x02: bit 2 -> 0x4), one HID parent (HP:630-657, 907-955) */
	node(5, "0003:054C:09CC.0004", 20, "0\n");
	node(6, "0003:054C:09CC.0004", 21, "40\n");
	node(7, "0003:054C:09CC.0004", 22, "4\n");
	/* another controller's Touchpad */
	node(9, "0003:054C:0CE6.0005", 30, "4\n");
	/* the board's xpad pad, nothing beside it */
	node(3, "1-2:1.0", 10, "0\n");
}

static int find(void)
{
	char s[PATH_MAX], d[PATH_MAX];
	snprintf(s, sizeof(s), "%s/sys", root);
	snprintf(d, sizeof(d), "%s/dev/input", root);
	return ariel_pad_find_touchpad(s, d, 5);
}

static int find_for(int pad)
{
	char s[PATH_MAX], d[PATH_MAX];
	snprintf(s, sizeof(s), "%s/sys", root);
	snprintf(d, sizeof(d), "%s/dev/input", root);
	return ariel_pad_find_touchpad(s, d, pad);
}

static void test_sibling(void)
{
	CHECK(find() == 7, "the DS4's Touchpad: event%d, not event7", find());
	CHECK(find_for(3) == -1, "the xpad pad got a Touchpad: event%d", find_for(3));
	CHECK(find_for(42) == -1, "a missing pad got a Touchpad");
	CHECK(ariel_pad_find_touchpad(NULL, "/dev/input", 5) == -1, "null sysroot");
	/* a bitmap of several words: the property is in the last one */
	put("sys/devices/usb/0003:054C:09CC.0004/input/input22/properties", "1 4\n");
	CHECK(find() == 7, "a two-word bitmap: event%d", find());
	put("sys/devices/usb/0003:054C:09CC.0004/input/input22/properties", "4\n");
}

/* ---- The classification ---- */

static void set_bit_ul(unsigned long *b, unsigned n)
{
	b[n / (8 * sizeof(unsigned long))] |= 1ul << (n % (8 * sizeof(unsigned long)));
}

static void test_classify(void)
{
	unsigned long evb[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long keyb[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	unsigned long absb[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	const char *real = "/sys/devices/pci0000:00/usb1/1-3/0003:054C:09CC.0004/input/input20";

	set_bit_ul(evb, EV_KEY);
	set_bit_ul(evb, EV_ABS);
	set_bit_ul(keyb, BTN_SOUTH);
	set_bit_ul(absb, ABS_X);
	CHECK(ariel_pad_classify(evb, keyb, absb, real, "playstation") == ARIEL_PAD_DEVICE_OK,
	      "the Sony gamepad node refused");
	CHECK(ariel_pad_classify(evb, keyb, absb, real, "xpad") == ARIEL_PAD_DEVICE_OK,
	      "the xpad pad refused");
	CHECK(ariel_pad_classify(evb, keyb, absb, real, "hid-generic") == ARIEL_PAD_DEVICE_NO_TABLE,
	      "a hid-generic pad accepted");

	/* the Motion Sensors node: ABS_X, no BTN_SOUTH (HP:907-929) */
	unsigned long mkey[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	CHECK(ariel_pad_classify(evb, mkey, absb, real, "playstation") == ARIEL_PAD_DEVICE_NOT_A_PAD,
	      "the Motion node taken as a pad");
	/* the Touchpad node: BTN_LEFT, no BTN_SOUTH (HP:949) */
	unsigned long tkey[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	set_bit_ul(tkey, BTN_LEFT);
	CHECK(ariel_pad_classify(evb, tkey, absb, real, "playstation") == ARIEL_PAD_DEVICE_NOT_A_PAD,
	      "the Touchpad node taken as a pad");

	/* a Bluetooth controller: a HID device over uhid under /devices/virtual is accepted with a
	 * known driver table only; a virtual input node stays refused */
	const char *uhid = "/sys/devices/virtual/misc/uhid/0005:054C:0CE6.0001/input/input24";
	CHECK(ariel_pad_classify(evb, keyb, absb, uhid, "playstation") == ARIEL_PAD_DEVICE_OK,
	      "uhid-playstation: a Bluetooth HID gamepad with the playstation driver refused");
	CHECK(ariel_pad_classify(evb, keyb, absb, uhid, "hid-generic") == ARIEL_PAD_DEVICE_VIRTUAL,
	      "uhid-unknown: a uhid node without a known driver table accepted");
	CHECK(ariel_pad_classify(evb, keyb, absb, "/sys/devices/virtual/input/input16", "playstation") ==
	      ARIEL_PAD_DEVICE_VIRTUAL, "virtual-input: a virtual input node accepted");
}

/* ---- Controls ---- */

static int controls_seen, controls;

static void control(const char *name, bool seen)
{
	controls++;
	if (seen)
		controls_seen++;
	printf("control %-13s %s\n", name, seen ? "seen" : "NOT SEEN");
}

static void run_controls(void)
{
	struct ariel_pad_xlat x;

	/* ns-swap: expecting xpad's rows on a Sony pad must fail */
	ps_xlat(&x);
	control("ns-swap", !press_gives(&x, BTN_NORTH, ARIEL_PAD_BUTTON_SQUARE) &&
	                   !press_gives(&x, BTN_WEST, ARIEL_PAD_BUTTON_TRIANGLE));

	/* create-leak: a translator on xpad's table puts BTN_SELECT in the title's state */
	struct ariel_pad_xlat xp;
	memset(&xp, 0, sizeof(xp));
	ariel_pad_xlat_reset(&xp);
	control("create-leak", !system_only(&xp, BTN_SELECT, ARIEL_PAD_SYSTEM_CREATE));

	/* l2-analog: xpad's rule sets the bit on an analog value the Sony check says is bit-less */
	memset(&xp, 0, sizeof(xp));
	ariel_pad_xlat_reset(&xp);
	report(&xp, EV_ABS, ABS_Z, 40);
	control("l2-analog", (xp.last.buttons & ARIEL_PAD_BUTTON_L2) != 0);

	/* stick-shift: xpad's conversion of the driver's end byte 0 (the check "left x 0 -> 0") */
	control("stick-shift", ariel_pad_stick_from_xpad(0) != 0 &&
	                       ariel_pad_byte_from_playstation(0) == 0);

	/* half-commit: committing the gamepad state being built carries the half report */
	ps_xlat(&x);
	struct input_event e = ev(EV_KEY, BTN_EAST, 1);
	ariel_pad_xlat_event(&x, &e);
	ariel_pad_xlat_commit(&x, t_us);   /* the defect: commit from cur */
	control("half-commit", x.last.buttons != 0);

	/* no-sibling: the Touchpad's properties without BUTTONPAD */
	put("sys/devices/usb/0003:054C:09CC.0004/input/input22/properties", "0\n");
	control("no-sibling", find() == -1);
	put("sys/devices/usb/0003:054C:09CC.0004/input/input22/properties", "4\n");

	/* other-parent: the DS4's own Touchpad removed; the other controller's must not be taken */
	char p[PATH_MAX];
	snprintf(p, sizeof(p), "%s/dev/input/event7", root);
	unlink(p);
	control("other-parent", find() == -1);
	put("dev/input/event7", "");

	/* motion-pad: a classifier without the BTN_SOUTH test would take the Motion node */
	unsigned long evb[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long keyb[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	unsigned long absb[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	set_bit_ul(evb, EV_KEY);
	set_bit_ul(evb, EV_ABS);
	set_bit_ul(absb, ABS_X);
	control("motion-pad", ariel_pad_classify(evb, keyb, absb, "/sys/devices/x", "playstation") !=
	                      ARIEL_PAD_DEVICE_OK);

	/* generic-pad: a full gamepad under hid-generic */
	set_bit_ul(keyb, BTN_SOUTH);
	control("generic-pad", ariel_pad_classify(evb, keyb, absb, "/sys/devices/x", "hid-generic") !=
	                       ARIEL_PAD_DEVICE_OK);
}

int main(void)
{
	make_tree();
	test_table();
	test_touch();
	test_sibling();
	test_classify();
	run_controls();
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	if (system(cmd) != 0)
		printf("could not remove %s\n", root);
	printf("pad_sony_test: %d check failures, %d/%d controls seen\n", fails, controls_seen,
	       controls);
	return (fails == 0 && controls_seen == controls) ? 0 : 3;
}
