/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-input.md step 2 (the board, no screen, no sudo; the author presses):
 * reads pad 0 through the SDK and prints one line per state. It waits up to --wait seconds
 * (default 240) for the first new state (the author's first press or the unplug), then
 * records for --seconds from there.
 *
 *   --expect all        every PS5 bit of the xpad table and Home seen set and then cleared,
 *                       each stick axis at 0 and at 255 at least once (+-2: xpad's maxima seen
 *                       in the survey were 32256 .. 32767 -> 254 .. 255), and the first state
 *                       at rest (sticks 128, nothing pressed)
 *   --expect reconnect  connected seen false, then true again with connected_count + 1
 *   --expect deadzone   records where each stick settles after each release (a release = the
 *                       state the stick rests in, no new state for 250 ms, after it went beyond
 *                       100 from 128); prints the largest settled offset per stick and needs at
 *                       least 20 releases per stick
 *   --expect device     no wait: the device record (sdk/PROPOSAL-pad-family.md) names a pad
 *                       (vendor and driver set); the record is printed on every run, with
 *                       the SDL database entry's name for a pad read through it
 *                       (sdk/PROPOSAL-sdl-pads.md)
 * For a Sony pad (sdk/PROPOSAL-sony-pads.md step 2; driver 'playstation'), 'all' also needs the
 * touch pad's click (TOUCH_PAD) and Create (a system bit) seen set and cleared, and:
 *   --expect upleft     the author pushes only up and left (each stick, then the D-pad): every
 *                       stick axis reaches 0 and never goes past 200; UP and LEFT only
 *   --expect triggers   the author squeezes L2 slowly to its end, then R2: each analog reaches
 *                       253+, the other stays at 0..2 meanwhile (the axes are L2 / R2), and the
 *                       analog values where each bit turned on are printed (the threshold)
 * Exit 0 = the expectation met; 1 = setup error; 3 = not met (what is missing is printed).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ariel/pad.h"

static const struct { uint32_t bit; const char *name; } bits[] = {
	{ ARIEL_PAD_BUTTON_CROSS, "CROSS" },     { ARIEL_PAD_BUTTON_CIRCLE, "CIRCLE" },
	{ ARIEL_PAD_BUTTON_SQUARE, "SQUARE" },   { ARIEL_PAD_BUTTON_TRIANGLE, "TRIANGLE" },
	{ ARIEL_PAD_BUTTON_L1, "L1" },           { ARIEL_PAD_BUTTON_R1, "R1" },
	{ ARIEL_PAD_BUTTON_L2, "L2" },           { ARIEL_PAD_BUTTON_R2, "R2" },
	{ ARIEL_PAD_BUTTON_TOUCH_PAD, "TOUCH_PAD" }, { ARIEL_PAD_BUTTON_OPTIONS, "OPTIONS" },
	{ ARIEL_PAD_BUTTON_L3, "L3" },           { ARIEL_PAD_BUTTON_R3, "R3" },
	{ ARIEL_PAD_BUTTON_UP, "UP" },           { ARIEL_PAD_BUTTON_DOWN, "DOWN" },
	{ ARIEL_PAD_BUTTON_LEFT, "LEFT" },       { ARIEL_PAD_BUTTON_RIGHT, "RIGHT" },
};
#define NBITS (sizeof(bits) / sizeof(bits[0]))

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void print_state(const struct ariel_pad_data *s, uint32_t sys)
{
	char names[256] = "";
	for (unsigned i = 0; i < NBITS; i++)
		if (s->buttons & bits[i].bit) {
			strcat(names, " ");
			strcat(names, bits[i].name);
		}
	if (sys & ARIEL_PAD_SYSTEM_HOME)
		strcat(names, " [HOME]");
	if (sys & ARIEL_PAD_SYSTEM_CREATE)
		strcat(names, " [CREATE]");
	printf("%14.6f conn=%d cnt=%u btn=0x%08x L=(%3u,%3u) R=(%3u,%3u) L2=%3u R2=%3u%s\n",
	       s->timestamp / 1e6, s->connected, s->connected_count, s->buttons, s->left_x,
	       s->left_y, s->right_x, s->right_y, s->l2, s->r2, names);
}

/* Dead zone: per stick, where it settles after a release. A state is settled when no new
 * state follows for SETTLE_GAP_US (the node sends nothing while a stick rests); a release is a
 * settled state after the stick went beyond 100 from 128 on either axis. The first metric
 * (the last value within 64 of rest before the next excursion) caught the stick on its way out
 * again and reported 57..63 in run 20261105-204643, where every settled state was 128. */
#define SETTLE_GAP_US 250000u
/* A pad that reports all the time (the DualShock 4 under hid-playstation, run
 * 20261219-222144-shell-pad: a state every 4 ms at rest, each axis trembling by 1 or 2) never
 * leaves that gap. For it a state is also settled when, for SETTLE_GAP_US, neither axis has
 * spread wider than SETTLE_SPAN around it; the offset is then the window's largest. */
#define SETTLE_SPAN 4

struct settle {
	bool moved;        /* beyond 100 on x or y since the last settled state */
	int max_off;       /* the largest settled offset, max of |x - 128| and |y - 128| */
	int releases;
	/* the still window (a streaming pad): since when, its bounds, its largest offset */
	uint64_t w_ts;
	int w_lo[2], w_hi[2], w_off;
	bool w_on;
};

static void settle_move(struct settle *st, int x, int y)
{
	if (abs(x - 128) > 100 || abs(y - 128) > 100)
		st->moved = true;
}

static void settle_at(struct settle *st, int x, int y)
{
	if (!st->moved)
		return;
	int o = abs(x - 128) > abs(y - 128) ? abs(x - 128) : abs(y - 128);
	if (o > st->max_off)
		st->max_off = o;
	st->releases++;
	st->moved = false;
}

/* A streaming pad's release: the stick held within SETTLE_SPAN on both axes for SETTLE_GAP_US,
 * within 64 of rest, after an excursion beyond 100. Counted once per excursion, as settle_at. */
static void settle_window(struct settle *st, uint64_t ts, int x, int y)
{
	const int v[2] = { x, y };
	bool fits = st->w_on;
	for (int k = 0; fits && k < 2; k++) {
		int lo = v[k] < st->w_lo[k] ? v[k] : st->w_lo[k], hi = v[k] > st->w_hi[k] ? v[k] : st->w_hi[k];
		fits = hi - lo <= SETTLE_SPAN;
	}
	if (!fits) {   /* a new window starts here */
		st->w_on = true;
		st->w_ts = ts;
		st->w_lo[0] = st->w_hi[0] = x;
		st->w_lo[1] = st->w_hi[1] = y;
		st->w_off = 0;
	}
	for (int k = 0; k < 2; k++) {
		if (v[k] < st->w_lo[k]) st->w_lo[k] = v[k];
		if (v[k] > st->w_hi[k]) st->w_hi[k] = v[k];
		if (abs(v[k] - 128) > st->w_off) st->w_off = abs(v[k] - 128);
	}
	/* within 64 of rest: a stick held still at its edge is not a release */
	if (st->moved && st->w_off < 64 && ts - st->w_ts >= SETTLE_GAP_US) {
		if (st->w_off > st->max_off)
			st->max_off = st->w_off;
		st->releases++;
		st->moved = false;
	}
}

int main(int argc, char **argv)
{
	double seconds = 30, wait = 240;
	const char *expect = "";

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--seconds") && i + 1 < argc)
			seconds = atof(argv[++i]);
		else if (!strcmp(argv[i], "--wait") && i + 1 < argc)
			wait = atof(argv[++i]);
		else if (!strcmp(argv[i], "--expect") && i + 1 < argc)
			expect = argv[++i];
		else {
			fprintf(stderr, "usage: pad_dump [--seconds N] [--wait N] [--expect all|reconnect|deadzone|device|upleft|triggers]\n");
			return 1;
		}
	}

	struct ariel_pad *pad = ariel_pad_open(0);
	if (!pad) {
		fprintf(stderr, "ariel_pad_open failed\n");
		return 1;
	}
	struct ariel_pad_data first;
	ariel_pad_read_state(pad, &first);
	printf("open: ");
	print_state(&first, ariel_pad_system_buttons(pad));
	struct ariel_pad_device dev;
	ariel_pad_get_device(pad, &dev);
	printf("device: bus %u %04x:%04x version %04x driver '%s' name '%s'\n", dev.bustype,
	       dev.vendor, dev.product, dev.version, dev.driver, dev.name);
	/* a pad read through SDL's database (sdk/PROPOSAL-sdl-pads.md): its entry's name */
	if (dev.mapping[0])
		printf("device: mapping '%s' (SDL's gamecontrollerdb)\n", dev.mapping);
	/* The SDK's dead zones: a stick at rest is within them of 128 (the DualShock 4 rests off 128,
	 * run 20261219-221756-shell-pad; the Machenike at 128 exactly, dead zone 0) */
	struct ariel_pad_info info;
	memset(&info, 0, sizeof info);
	ariel_pad_get_info(pad, &info);
	printf("dead zones: left %u right %u\n", info.dead_zone_left, info.dead_zone_right);
	if (!strcmp(expect, "device")) {
		bool ok = first.connected && dev.vendor != 0 && dev.driver[0] != 0;
		printf("device: %s\n", ok ? "named" : "NOT named");
		ariel_pad_close(pad);
		return ok ? 0 : 3;
	}
	if (!first.connected && strcmp(expect, "reconnect") != 0) {
		fprintf(stderr, "no pad connected\n");
		ariel_pad_close(pad);
		return 1;
	}

	uint32_t seen_set = 0, seen_clear = 0, prev = first.buttons;
	bool home_set = false, home_clear = false, prev_home = false;
	bool create_set = false, create_clear = false, prev_create = false;
	/* the triggers (sdk/PROPOSAL-sony-pads.md point 6): each analog's top, the other trigger's
	 * largest value while one is at its top, the analog value where each bit turned on */
	int trig_hi[2] = { 0, 0 }, trig_other[2] = { 0, 0 }, trig_on_lo[2] = { 256, 256 };
	int trig_on_hi[2] = { -1, -1 };
	int lo[4] = { 255, 255, 255, 255 }, hi[4] = { 0, 0, 0, 0 };
	bool went_off = false, came_back = false;
	uint8_t count0 = first.connected_count, count_back = 0;
	struct settle st[2];               /* left, right */
	memset(st, 0, sizeof(st));
	struct ariel_pad_data prev_state = first;
	bool have_prev = false;

	/* The window starts at the first new state, so the author can start when ready. The state
	 * read at open (still queued) is not new: run 20261105-203909 started on it. */
	uint64_t last_ts = first.timestamp;
	bool last_conn = first.connected;
	double end = now_s() + wait;
	bool started = false;
	printf("waiting up to %.0f s for the first press, then recording %.0f s\n", wait, seconds);
	fflush(stdout);
	while (now_s() < end) {
		struct ariel_pad_data s[ARIEL_PAD_QUEUE_MAX];
		int n = ariel_pad_read(pad, s, ARIEL_PAD_QUEUE_MAX);
		uint32_t sys = ariel_pad_system_buttons(pad);
		bool home = (sys & ARIEL_PAD_SYSTEM_HOME) != 0;
		if (home && !prev_home) home_set = true;
		if (!home && prev_home && home_set) home_clear = true;
		prev_home = home;
		bool create = (sys & ARIEL_PAD_SYSTEM_CREATE) != 0;
		if (create && !prev_create) create_set = true;
		if (!create && prev_create && create_set) create_clear = true;
		prev_create = create;

		for (int i = 0; i < n; i++) {
			if (s[i].timestamp == last_ts && s[i].connected == last_conn)
				continue;   /* the latest state given again: nothing new */
			last_ts = s[i].timestamp;
			last_conn = s[i].connected;
			if (!started) {
				started = true;
				end = now_s() + seconds;
			}
			print_state(&s[i], sys);

			static const uint32_t tbit[2] = { ARIEL_PAD_BUTTON_L2, ARIEL_PAD_BUTTON_R2 };
			const int tv[2] = { s[i].l2, s[i].r2 };
			for (int k = 0; k < 2; k++) {
				if (tv[k] > trig_hi[k]) trig_hi[k] = tv[k];
				if (tv[k] >= 253 && tv[1 - k] > trig_other[1 - k]) trig_other[1 - k] = tv[1 - k];
				if ((s[i].buttons & tbit[k]) && !(prev & tbit[k])) {
					if (tv[k] < trig_on_lo[k]) trig_on_lo[k] = tv[k];
					if (tv[k] > trig_on_hi[k]) trig_on_hi[k] = tv[k];
				}
			}
			seen_set |= s[i].buttons & ~prev;
			seen_clear |= prev & ~s[i].buttons & seen_set;
			prev = s[i].buttons;
			uint8_t ax[4] = { s[i].left_x, s[i].left_y, s[i].right_x, s[i].right_y };
			for (int k = 0; k < 4; k++) {
				if (ax[k] < lo[k]) lo[k] = ax[k];
				if (ax[k] > hi[k]) hi[k] = ax[k];
			}
			if (have_prev && s[i].timestamp - prev_state.timestamp >= SETTLE_GAP_US) {
				settle_at(&st[0], prev_state.left_x, prev_state.left_y);
				settle_at(&st[1], prev_state.right_x, prev_state.right_y);
			}
			settle_move(&st[0], s[i].left_x, s[i].left_y);
			settle_move(&st[1], s[i].right_x, s[i].right_y);
			if (s[i].connected) {
				settle_window(&st[0], s[i].timestamp, s[i].left_x, s[i].left_y);
				settle_window(&st[1], s[i].timestamp, s[i].right_x, s[i].right_y);
			}
			prev_state = s[i];
			have_prev = s[i].connected;
			if (!s[i].connected) went_off = true;
			if (went_off && s[i].connected && !came_back) {
				came_back = true;
				count_back = s[i].connected_count;
			}
		}
		struct timespec nap = { 0, 4 * 1000 * 1000 };   /* 4 ms: poll at 250 Hz */
		nanosleep(&nap, NULL);
	}
	ariel_pad_close(pad);
	if (have_prev) {   /* the last state: nothing followed it */
		settle_at(&st[0], prev_state.left_x, prev_state.left_y);
		settle_at(&st[1], prev_state.right_x, prev_state.right_y);
	}

	static const char *axn[4] = { "left_x", "left_y", "right_x", "right_y" };
	int missing = 0;
	if (!strcmp(expect, "all")) {
		const int dl = info.dead_zone_left, dr = info.dead_zone_right;
		if (!(first.buttons == 0 && abs(first.left_x - 128) <= dl && abs(first.left_y - 128) <= dl &&
		      abs(first.right_x - 128) <= dr && abs(first.right_y - 128) <= dr)) {
			printf("MISSING: the first state is not at rest (within the dead zones %d / %d of 128)\n", dl, dr);
			missing++;
		}
		for (unsigned i = 0; i < NBITS; i++)
			if (!(seen_set & seen_clear & bits[i].bit)) {
				printf("MISSING: %s not seen set and cleared\n", bits[i].name);
				missing++;
			}
		if (!(home_set && home_clear)) {
			printf("MISSING: HOME not seen set and cleared\n");
			missing++;
		}
		if (!strcmp(dev.driver, "playstation") && !(create_set && create_clear)) {
			printf("MISSING: CREATE not seen set and cleared\n");
			missing++;
		}
		for (int k = 0; k < 4; k++) {
			printf("%-7s range %3d .. %3d\n", axn[k], lo[k], hi[k]);
			if (lo[k] > 2 || hi[k] < 253) {
				printf("MISSING: %s did not reach both ends\n", axn[k]);
				missing++;
			}
		}
	} else if (!strcmp(expect, "reconnect")) {
		printf("count at open %u, after the reconnection %u\n", count0, count_back);
		if (!went_off) { printf("MISSING: connected never false\n"); missing++; }
		if (!came_back) { printf("MISSING: never connected again\n"); missing++; }
		else if (count_back != (uint8_t)(count0 + 1)) {
			printf("MISSING: connected_count did not go up by 1\n");
			missing++;
		}
	} else if (!strcmp(expect, "deadzone")) {
		static const char *stn[2] = { "left", "right" };
		for (int k = 0; k < 2; k++)
			printf("%-5s stick: releases %2d, largest settled offset %d (of 128)\n", stn[k],
			       st[k].releases, st[k].max_off);
		int left = st[0].releases, right = st[1].releases;
		if (left < 20 || right < 20) {
			printf("MISSING: fewer than 20 releases per stick (left %d, right %d)\n", left, right);
			missing++;
		}
	} else if (!strcmp(expect, "upleft")) {
		/* the author pushes only up and left: each stick fully up, then fully left, then the
		 * D-pad up, then left. The PS5 layout: up and left read 0; never past 200 the other
		 * way; the hat gives UP and LEFT, never DOWN or RIGHT */
		for (int k = 0; k < 4; k++)
			printf("%-7s range %3d .. %3d\n", axn[k], lo[k], hi[k]);
		for (int k = 0; k < 4; k++) {
			if (lo[k] > 2) {
				printf("MISSING: %s did not read 0 (%s)\n", axn[k], k & 1 ? "up" : "left");
				missing++;
			}
			if (hi[k] > 200) {
				printf("MISSING: %s went to %d the other way: %s is not 0\n", axn[k], hi[k],
				       k & 1 ? "up" : "left");
				missing++;
			}
		}
		if (!(seen_set & ARIEL_PAD_BUTTON_UP) || !(seen_set & ARIEL_PAD_BUTTON_LEFT) ||
		    (seen_set & (ARIEL_PAD_BUTTON_DOWN | ARIEL_PAD_BUTTON_RIGHT))) {
			printf("MISSING: the D-pad did not give UP and LEFT only (seen 0x%08x)\n", seen_set);
			missing++;
		}
	} else if (!strcmp(expect, "triggers")) {
		/* the author squeezes L2 slowly to its end and lets go, then R2 the same */
		static const char *tn[2] = { "L2", "R2" };
		for (int k = 0; k < 2; k++) {
			printf("%s: analog top %d, the other trigger at most %d while this one is at its top, "
			       "bit on at analog %d .. %d\n", tn[k], trig_hi[k], trig_other[1 - k],
			       trig_on_lo[k] > 255 ? -1 : trig_on_lo[k], trig_on_hi[k]);
			if (trig_hi[k] < 253) {
				printf("MISSING: %s's analog did not reach its top\n", tn[k]);
				missing++;
			}
			if (trig_other[1 - k] > 2) {
				printf("MISSING: the other trigger moved with %s: the axes are not L2 / R2\n", tn[k]);
				missing++;
			}
			if (trig_on_hi[k] < 0) {
				printf("MISSING: %s's bit never turned on\n", tn[k]);
				missing++;
			}
		}
	}
	printf("pad_dump: %s\n", missing ? "NOT MET" : "ok");
	return missing ? 3 : 0;
}
