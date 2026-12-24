/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-input.md step 1 (CPU, no device): the evdev -> pad state translator.
 *
 * The input is the press order the author used on the board on 2026-11-05
 * (docs/BOARD-FACTS/input-and-display.md, "Input devices"), with the codes and values recorded there. The
 * expected bits are written by hand from the PS5 table (level 3: Kyty Controller.h), not
 * computed by the code under test. Each control plants a defect the checks must see:
 *   xy-swap     X and Y taken by their compass names (BTN_NORTH = top): must fail
 *   rest-127    Kyty's 255 * (v - min) / (max - min): rest 127, must fail the rest check
 *   y-as-x      Y converted as X, ignoring xpad's bitwise NOT: rest -1 -> 127, must fail
 *   merged-syn  two presses with one SYN_REPORT: one state, not two, must fail
 *   no-resync   SYN_DROPPED handled by keeping the old state: stale, must fail
 *   virtual     Steam's virtual pad (a uinput copy under /devices/virtual): must be refused
 *   stale-dev   the device record of the board's Machenike (2345:e02f) left after the pad
 *               is gone: must fail the "no pad, zero record" check
 *   uncut-name  a name with no NUL in its 64 bytes: must fail the terminated check
 * The device record (sdk/PROPOSAL-pad-family.md, 1A): no device in the container, so
 * ariel_pad_get_device answers the zero record; the fill is checked with the board's ids.
 * Exit 0 = all checks right and every control seen; 3 = a check or a control failed.
 */
#include <errno.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "ariel/pad.h"

static int fails;

#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static struct input_event ev(unsigned type, unsigned code, int value, unsigned long usec)
{
	struct input_event e;
	memset(&e, 0, sizeof(e));
	e.input_event_sec = (long)(usec / 1000000u);
	e.input_event_usec = (long)(usec % 1000000u);
	e.type = (unsigned short)type;
	e.code = (unsigned short)code;
	e.value = value;
	return e;
}

static unsigned long t_us = 1000000;

/* One evdev report: one value, then SYN_REPORT. Returns what the SYN_REPORT gave. */
static int report(struct ariel_pad_xlat *x, unsigned type, unsigned code, int value)
{
	struct input_event e = ev(type, code, value, t_us);
	ariel_pad_xlat_event(x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0, t_us);
	t_us += 10000;
	return ariel_pad_xlat_event(x, &e);
}

static bool at_rest(const struct ariel_pad_data *s)
{
	return s->buttons == 0 && s->left_x == 128 && s->left_y == 128 && s->right_x == 128 &&
	       s->right_y == 128 && s->l2 == 0 && s->r2 == 0;
}

/* A press and a release must give exactly 'bit' and then nothing. */
static bool press_gives(struct ariel_pad_xlat *x, unsigned type, unsigned code, int on, uint32_t bit)
{
	report(x, type, code, on);
	bool ok = x->last.buttons == bit;
	report(x, type, code, 0);
	return ok && x->last.buttons == 0;
}

struct key_case { const char *name; unsigned code; uint32_t bit; };

/* Recorded order (BOARD-FACTS/input-and-display): A, B, X, Y by Xbox position, then the rest. */
static const struct key_case keys[] = {
	{ "A (bottom) BTN_SOUTH",    BTN_SOUTH,  ARIEL_PAD_BUTTON_CROSS },
	{ "B (right) BTN_EAST",      BTN_EAST,   ARIEL_PAD_BUTTON_CIRCLE },
	{ "X (left) BTN_NORTH",      BTN_NORTH,  ARIEL_PAD_BUTTON_SQUARE },
	{ "Y (top) BTN_WEST",        BTN_WEST,   ARIEL_PAD_BUTTON_TRIANGLE },
	{ "LB BTN_TL",               BTN_TL,     ARIEL_PAD_BUTTON_L1 },
	{ "RB BTN_TR",               BTN_TR,     ARIEL_PAD_BUTTON_R1 },
	{ "View BTN_SELECT",         BTN_SELECT, ARIEL_PAD_BUTTON_TOUCH_PAD },
	{ "Menu BTN_START",          BTN_START,  ARIEL_PAD_BUTTON_OPTIONS },
	{ "L3 BTN_THUMBL",           BTN_THUMBL, ARIEL_PAD_BUTTON_L3 },
	{ "R3 BTN_THUMBR",           BTN_THUMBR, ARIEL_PAD_BUTTON_R3 },
};

static int test_layout(void)
{
	/* The PS5 layout's first fields (Kyty struct PadData): buttons at 0, the four stick bytes
	 * at 4..7, L2 / R2 at 8 / 9. Ariel's struct stops sharing offsets after them. */
	CHECK(offsetof(struct ariel_pad_data, buttons) == 0, "buttons offset");
	CHECK(offsetof(struct ariel_pad_data, left_x) == 4, "left_x offset");
	CHECK(offsetof(struct ariel_pad_data, right_y) == 7, "right_y offset");
	CHECK(offsetof(struct ariel_pad_data, l2) == 8, "l2 offset");
	CHECK(offsetof(struct ariel_pad_data, r2) == 9, "r2 offset");
	return 0;
}

static void test_sequence(void)
{
	struct ariel_pad_xlat x;
	memset(&x, 0, sizeof(x));
	ariel_pad_xlat_reset(&x);
	CHECK(at_rest(&x.last), "reset is not the rest state");

	for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
		CHECK(press_gives(&x, EV_KEY, keys[i].code, 1, keys[i].bit), "%s", keys[i].name);

	/* Triggers: the recorded peaks 219 and 255; the bit above 0, the value as is. */
	report(&x, EV_ABS, ABS_Z, 219);
	CHECK(x.last.l2 == 219 && x.last.buttons == ARIEL_PAD_BUTTON_L2, "LT 219");
	report(&x, EV_ABS, ABS_Z, 1);
	CHECK(x.last.l2 == 1 && x.last.buttons == ARIEL_PAD_BUTTON_L2, "LT 1 (above 0)");
	report(&x, EV_ABS, ABS_Z, 0);
	CHECK(x.last.l2 == 0 && x.last.buttons == 0, "LT released");
	report(&x, EV_ABS, ABS_RZ, 255);
	CHECK(x.last.r2 == 255 && x.last.buttons == ARIEL_PAD_BUTTON_R2, "RT 255");
	report(&x, EV_ABS, ABS_RZ, 0);
	CHECK(x.last.r2 == 0 && x.last.buttons == 0, "RT released");

	/* D-pad in the recorded order: up (-1), down, left (-1), right. */
	CHECK(press_gives(&x, EV_ABS, ABS_HAT0Y, -1, ARIEL_PAD_BUTTON_UP), "D-pad up");
	CHECK(press_gives(&x, EV_ABS, ABS_HAT0Y, 1, ARIEL_PAD_BUTTON_DOWN), "D-pad down");
	CHECK(press_gives(&x, EV_ABS, ABS_HAT0X, -1, ARIEL_PAD_BUTTON_LEFT), "D-pad left");
	CHECK(press_gives(&x, EV_ABS, ABS_HAT0X, 1, ARIEL_PAD_BUTTON_RIGHT), "D-pad right");
	report(&x, EV_ABS, ABS_HAT0X, -1);
	report(&x, EV_ABS, ABS_HAT0Y, -1);
	CHECK(x.last.buttons == (ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_UP), "D-pad diagonal");
	report(&x, EV_ABS, ABS_HAT0X, 0);
	report(&x, EV_ABS, ABS_HAT0Y, 0);

	/* Sticks: the extremes recorded (-32768 / 32767), a recorded peak, up = 0. */
	report(&x, EV_ABS, ABS_Y, -32768);
	CHECK(x.last.left_y == 0, "left stick up -> 0, got %u", x.last.left_y);
	report(&x, EV_ABS, ABS_Y, 32767);
	CHECK(x.last.left_y == 255, "left stick down -> 255, got %u", x.last.left_y);
	report(&x, EV_ABS, ABS_X, -26240);
	CHECK(x.last.left_x == 25, "left stick -26240 -> 25, got %u", x.last.left_x);
	report(&x, EV_ABS, ABS_RX, 32767);
	report(&x, EV_ABS, ABS_RY, -32768);
	CHECK(x.last.right_x == 255 && x.last.right_y == 0, "right stick right / up");
	/* Rest as the board reports it: X 0, Y -1 (xpad's ~0; board run 20261105-203909). */
	report(&x, EV_ABS, ABS_X, 0);
	report(&x, EV_ABS, ABS_Y, -1);
	report(&x, EV_ABS, ABS_RX, 0);
	report(&x, EV_ABS, ABS_RY, -1);
	CHECK(at_rest(&x.last), "sticks back at 128 (Y rest -1)");
	CHECK(ariel_pad_stick_y_from_xpad(-1) == 128 && ariel_pad_stick_y_from_xpad(0) == 128 &&
	      ariel_pad_stick_y_from_xpad(-32768) == 0 && ariel_pad_stick_y_from_xpad(32767) == 255,
	      "Y conversion ends and rest");
	CHECK(x.last.buttons == 0, "sticks set no button");

	/* Home: the system's, never in the title's state. */
	report(&x, EV_KEY, BTN_MODE, 1);
	CHECK(x.last.buttons == 0 && x.system == ARIEL_PAD_SYSTEM_HOME, "Home is a system button");
	report(&x, EV_KEY, BTN_MODE, 0);
	CHECK(x.system == 0, "Home released");

	/* Key autorepeat (value 2) is still pressed. */
	report(&x, EV_KEY, BTN_SOUTH, 2);
	CHECK(x.last.buttons == ARIEL_PAD_BUTTON_CROSS, "value 2 = pressed");
	report(&x, EV_KEY, BTN_SOUTH, 0);

	CHECK(x.unmapped == 0, "unmapped events: %u", x.unmapped);
	report(&x, EV_KEY, BTN_C, 1);
	CHECK(x.unmapped == 1 && x.last.buttons == 0, "an unknown key is counted and ignored");

	/* Timestamps: the event time in microseconds. */
	unsigned long t = t_us;
	report(&x, EV_KEY, BTN_SOUTH, 1);
	CHECK(x.last.timestamp == t, "timestamp %llu != %lu", (unsigned long long)x.last.timestamp, t);
}

static void test_queue(void)
{
	struct ariel_pad_xlat x;
	struct ariel_pad_data out[ARIEL_PAD_QUEUE_MAX];
	memset(&x, 0, sizeof(x));
	ariel_pad_xlat_reset(&x);

	CHECK(ariel_pad_xlat_pop(&x, out, 64) == 1 && at_rest(&out[0]), "empty queue gives the latest");
	report(&x, EV_KEY, BTN_SOUTH, 1);
	report(&x, EV_KEY, BTN_EAST, 1);
	report(&x, EV_KEY, BTN_SOUTH, 0);
	int n = ariel_pad_xlat_pop(&x, out, 64);
	CHECK(n == 3, "3 states queued, got %d", n);
	CHECK(n == 3 && out[0].buttons == ARIEL_PAD_BUTTON_CROSS &&
	      out[1].buttons == (ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_CIRCLE) &&
	      out[2].buttons == ARIEL_PAD_BUTTON_CIRCLE, "queue order, oldest first");
	n = ariel_pad_xlat_pop(&x, out, 64);
	CHECK(n == 1 && out[0].buttons == ARIEL_PAD_BUTTON_CIRCLE, "drained queue gives the latest");

	/* num smaller than the queue: the rest stays. */
	report(&x, EV_ABS, ABS_Z, 10);
	report(&x, EV_ABS, ABS_Z, 20);
	CHECK(ariel_pad_xlat_pop(&x, out, 1) == 1 && out[0].l2 == 10, "pop 1 gives the oldest");
	CHECK(ariel_pad_xlat_pop(&x, out, 64) == 1 && out[0].l2 == 20, "then the next");

	/* Overflow: 70 states, the 64 newest stay. */
	for (int i = 1; i <= 70; i++)
		report(&x, EV_ABS, ABS_RZ, i);
	n = ariel_pad_xlat_pop(&x, out, 64);
	CHECK(n == 64 && out[0].r2 == 7 && out[63].r2 == 70, "overflow drops the oldest (n %d first %u)",
	      n, out[0].r2);
}

static void test_dropped(void)
{
	struct ariel_pad_xlat x;
	memset(&x, 0, sizeof(x));
	ariel_pad_xlat_reset(&x);

	struct input_event e = ev(EV_SYN, SYN_DROPPED, 0, t_us);
	CHECK(ariel_pad_xlat_event(&x, &e) == ARIEL_PAD_XLAT_NONE, "SYN_DROPPED commits nothing");
	e = ev(EV_KEY, BTN_EAST, 1, t_us);
	ariel_pad_xlat_event(&x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0, t_us);
	CHECK(ariel_pad_xlat_event(&x, &e) == ARIEL_PAD_XLAT_RESYNC, "the next SYN_REPORT asks for a reread");
	CHECK(x.cur.buttons == 0 && x.count == 0, "events inside the drop are ignored");

	/* The reread (as resync() does from EVIOCGKEY / EVIOCGABS): the device says A held, LT 40. */
	ariel_pad_xlat_apply(&x, EV_KEY, BTN_SOUTH, 1);
	ariel_pad_xlat_apply(&x, EV_KEY, BTN_EAST, 0);
	ariel_pad_xlat_apply(&x, EV_ABS, ABS_Z, 40);
	ariel_pad_xlat_commit(&x, t_us);
	CHECK(x.last.buttons == (ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_L2) && x.last.l2 == 40,
	      "the reread state");
	CHECK(report(&x, EV_KEY, BTN_SOUTH, 0) == ARIEL_PAD_XLAT_STATE, "normal again after the reread");
}

static bool device_is_zero(const struct ariel_pad_device *d)
{
	static const struct ariel_pad_device zero;
	return memcmp(d, &zero, sizeof(zero)) == 0;
}

static bool terminated(const char *s, size_t len)
{
	return memchr(s, 0, len) != NULL;
}

static void test_device(void)
{
	struct ariel_pad_device d;
	char long_name[100], long_driver[40];

	CHECK(ariel_pad_get_device(NULL, &d) == -EINVAL, "get_device(NULL pad) is not -EINVAL");
	struct ariel_pad *p = ariel_pad_open(0);
	CHECK(p != NULL, "ariel_pad_open(0) failed");
	if (p) {
		CHECK(ariel_pad_get_device(p, NULL) == -EINVAL, "get_device(NULL record) is not -EINVAL");
		memset(&d, 0xaa, sizeof(d));
		CHECK(ariel_pad_get_device(p, &d) == 0, "get_device with no pad did not answer 0");
		CHECK(device_is_zero(&d), "no pad: the device record is not all zero");
		ariel_pad_close(p);
	}

	/* The board's pad (docs/BOARD-FACTS/input-and-display.md, "Input devices"): 2345:e02f on USB, bcdDevice 1.10. */
	ariel_pad_device_fill(&d, BUS_USB, 0x2345, 0xe02f, 0x0110, "Generic X-Box pad", "xpad");
	CHECK(d.bustype == 3 && d.vendor == 0x2345 && d.product == 0xe02f && d.version == 0x0110,
	      "fill: ids %04x %04x:%04x %04x", d.bustype, d.vendor, d.product, d.version);
	CHECK(!strcmp(d.name, "Generic X-Box pad") && !strcmp(d.driver, "xpad"),
	      "fill: name '%s' driver '%s'", d.name, d.driver);

	memset(long_name, 'n', sizeof(long_name) - 1);
	long_name[sizeof(long_name) - 1] = 0;
	memset(long_driver, 'd', sizeof(long_driver) - 1);
	long_driver[sizeof(long_driver) - 1] = 0;
	ariel_pad_device_fill(&d, 0, 0, 0, 0, long_name, long_driver);
	CHECK(terminated(d.name, sizeof(d.name)) && strlen(d.name) == sizeof(d.name) - 1,
	      "fill: a long name is not cut to %zu", sizeof(d.name) - 1);
	CHECK(terminated(d.driver, sizeof(d.driver)) && strlen(d.driver) == sizeof(d.driver) - 1,
	      "fill: a long driver is not cut to %zu", sizeof(d.driver) - 1);

	ariel_pad_device_fill(&d, 0, 0, 0, 0, NULL, NULL);
	CHECK(device_is_zero(&d), "fill: zero ids and null strings do not give the zero record");
}

static void test_classify(void)
{
	unsigned long evb[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long keyb[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	unsigned long absb[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	const unsigned w = 8 * sizeof(unsigned long);
#define SETB(a, n) ((a)[(n) / w] |= 1ul << ((n) % w))
	/* The board's event4 (BOARD-FACTS/input-and-display): EV=20000b, BTN_SOUTH.., ABS_X.. */
	SETB(evb, EV_SYN); SETB(evb, EV_KEY); SETB(evb, EV_ABS); SETB(evb, EV_FF);
	SETB(keyb, BTN_SOUTH); SETB(keyb, BTN_MODE);
	SETB(absb, ABS_X); SETB(absb, ABS_HAT0Y);

	const char *pad = "/sys/devices/pci0000:00/0000:00:10.0/usb6/6-2/6-2:1.0/input/input15";
	const char *virt = "/sys/devices/virtual/input/input16";
	CHECK(ariel_pad_classify(evb, keyb, absb, pad, "xpad") == ARIEL_PAD_DEVICE_OK, "event4 (xpad)");
	CHECK(ariel_pad_classify(evb, keyb, absb, pad, "hid-generic") == ARIEL_PAD_DEVICE_NO_TABLE,
	      "a pad with no table");

	/* The dongle's mouse (event2): EV_KEY + EV_REL, no BTN_SOUTH, no ABS_X. */
	unsigned long evm[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long keym[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	unsigned long absm[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	SETB(evm, EV_KEY); SETB(evm, EV_REL); SETB(keym, BTN_LEFT);
	CHECK(ariel_pad_classify(evm, keym, absm, pad, "hid-generic") == ARIEL_PAD_DEVICE_NOT_A_PAD,
	      "the dongle's mouse");
	CHECK(ariel_pad_classify(evb, keyb, absb, virt, "") == ARIEL_PAD_DEVICE_VIRTUAL,
	      "Steam's virtual pad (event5, no driver)");
#undef SETB
}

/* ---- Controls: the same checks against a planted defect must fail. ---- */

static int controls_seen, controls;

static void control(const char *name, bool seen)
{
	controls++;
	if (seen)
		controls_seen++;
	printf("control %-11s %s\n", name, seen ? "seen" : "NOT SEEN");
}

static void run_controls(void)
{
	struct ariel_pad_xlat x;
	memset(&x, 0, sizeof(x));
	ariel_pad_xlat_reset(&x);

	/* xy-swap: X by its compass name would be TRIANGLE; the check must reject that. */
	control("xy-swap", !press_gives(&x, EV_KEY, BTN_NORTH, 1, ARIEL_PAD_BUTTON_TRIANGLE) &&
	                   !press_gives(&x, EV_KEY, BTN_WEST, 1, ARIEL_PAD_BUTTON_SQUARE));

	/* rest-127: Kyty's formula at rest, against the rest check. */
	int kyty_rest = (255 * (0 - -32768)) / (32767 - -32768);
	struct ariel_pad_data s = x.last;
	s.left_x = (uint8_t)kyty_rest;
	control("rest-127", kyty_rest == 127 && !at_rest(&s));

	/* y-as-x: Y converted like X (xpad's NOT not undone): the board's rest -1 gives 127. */
	s = x.last;
	s.left_y = ariel_pad_stick_from_xpad(-1);
	control("y-as-x", !at_rest(&s));

	/* merged-syn: two presses, one SYN_REPORT: one state where two are expected. */
	struct ariel_pad_data out[ARIEL_PAD_QUEUE_MAX];
	ariel_pad_xlat_reset(&x);
	struct input_event e = ev(EV_KEY, BTN_SOUTH, 1, t_us);
	ariel_pad_xlat_event(&x, &e);
	e = ev(EV_KEY, BTN_EAST, 1, t_us);
	ariel_pad_xlat_event(&x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0, t_us);
	ariel_pad_xlat_event(&x, &e);
	int n = ariel_pad_xlat_pop(&x, out, 64);
	control("merged-syn", n != 2);

	/* no-resync: a reader that ignores ARIEL_PAD_XLAT_RESYNC keeps the old state while the
	 * device holds A; the reread check (buttons == CROSS) must fail on it. */
	ariel_pad_xlat_reset(&x);
	e = ev(EV_SYN, SYN_DROPPED, 0, t_us);
	ariel_pad_xlat_event(&x, &e);
	e = ev(EV_KEY, BTN_SOUTH, 1, t_us);
	ariel_pad_xlat_event(&x, &e);
	e = ev(EV_SYN, SYN_REPORT, 0, t_us);
	ariel_pad_xlat_event(&x, &e);   /* RESYNC returned and ignored */
	control("no-resync", x.last.buttons != ARIEL_PAD_BUTTON_CROSS);

	/* virtual: Steam's pad has the same bits and no driver; it must not be taken. */
	unsigned long evb[ARIEL_PAD_BITS_LONGS(EV_CNT)] = { 0 };
	unsigned long keyb[ARIEL_PAD_BITS_LONGS(KEY_CNT)] = { 0 };
	unsigned long absb[ARIEL_PAD_BITS_LONGS(ABS_CNT)] = { 0 };
	const unsigned w = 8 * sizeof(unsigned long);
	evb[EV_KEY / w] |= 1ul << (EV_KEY % w);
	evb[EV_ABS / w] |= 1ul << (EV_ABS % w);
	keyb[BTN_SOUTH / w] |= 1ul << (BTN_SOUTH % w);
	absb[ABS_X / w] |= 1ul << (ABS_X % w);
	control("virtual", ariel_pad_classify(evb, keyb, absb, "/sys/devices/virtual/input/input16",
	                                      "xpad") == ARIEL_PAD_DEVICE_VIRTUAL);

	struct ariel_pad_device d;
	ariel_pad_device_fill(&d, BUS_USB, 0x2345, 0xe02f, 0x0110, "Generic X-Box pad", "xpad");
	control("stale-dev", !device_is_zero(&d));
	memset(d.name, 'x', sizeof(d.name));
	control("uncut-name", !terminated(d.name, sizeof(d.name)));
}

int main(void)
{
	test_layout();
	test_sequence();
	test_queue();
	test_dropped();
	test_classify();
	test_device();
	run_controls();
	printf("pad_test: %d check failures, %d/%d controls seen\n", fails, controls_seen, controls);
	return (fails == 0 && controls_seen == controls) ? 0 : 3;
}
