// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the --pad-control channel (libs/pad_control.h; sdk/PROPOSAL-scripted-input.md,
 * approved 2026-12-02, step 1; step 2's `frame` asks libs/videoout.c through the ops and waits for
 * its file as a press waits for its read). A development aid: the PS5 has no such feature in any
 * source here.
 *
 * One listener thread serves one client at a time on an AF_UNIX SOCK_STREAM socket in a 0700
 * directory (local by construction, no network port; /tmp on ArielOS is a world-writable tmpfs,
 * os/init/init.c). A second connection while one is served gets `busy` and is closed. Each line is
 * one command and gets one reply line. A press is a small state machine advanced every 10 ms, so
 * the thread never blocks on the title: it only takes libs/pad.c's mutex for a moment.
 *
 * Ariel's own values (the proposal, "To decide" 5, kept): the idle timeout 30 s, the not-read
 * bound 2 s, press's default 100 ms; the longest ms taken, 10 s, bounds how long one command holds
 * the channel.
 *
 * --pad-script FILE (the proposal's section 2, "A script"; research/libScePad-spec.md): the same
 * parser and state machine, the lines read from a file validated whole before the title loads, the
 * replies logged instead of sent, no socket. Its own command `wait`, its stop on the first reply
 * that is not `ok`, its kept frame directory and no idle timeout are Ariel's choices.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <ariel/pad.h>

#include "pad_control.h"

#define LINE_MAX_BYTES 256

static const struct { const char *name; uint32_t bit; } g_names[] = {
	/* sdk/include/ariel/pad.h:46-61; `home` apart (home_taken: the launcher's host only) */
	{ "l3", ARIEL_PAD_BUTTON_L3 }, { "r3", ARIEL_PAD_BUTTON_R3 }, { "options", ARIEL_PAD_BUTTON_OPTIONS },
	{ "up", ARIEL_PAD_BUTTON_UP }, { "right", ARIEL_PAD_BUTTON_RIGHT }, { "down", ARIEL_PAD_BUTTON_DOWN },
	{ "left", ARIEL_PAD_BUTTON_LEFT }, { "l2", ARIEL_PAD_BUTTON_L2 }, { "r2", ARIEL_PAD_BUTTON_R2 },
	{ "l1", ARIEL_PAD_BUTTON_L1 }, { "r1", ARIEL_PAD_BUTTON_R1 }, { "triangle", ARIEL_PAD_BUTTON_TRIANGLE },
	{ "circle", ARIEL_PAD_BUTTON_CIRCLE }, { "cross", ARIEL_PAD_BUTTON_CROSS }, { "square", ARIEL_PAD_BUTTON_SQUARE },
	{ "touchpad", ARIEL_PAD_BUTTON_TOUCH_PAD },
};

static struct {
	const struct ariel_pad_control_ops *ops;
	unsigned idle_ms;
	char dir[64], sock[96];
	int lfd, cfd;                   /* the listening socket, the client (-1 none) */
	bool client_eof;
	char line[LINE_MAX_BYTES];
	size_t len;
	uint64_t last_ms;               /* the last command received or finished */
	bool at_rest;
	bool keep;                      /* --pad-script: the directory and its frames stay */
	int quit;                       /* ariel_pad_control_stop: the listener returns (atomic) */
	/* the press in progress */
	enum { OP_NONE, OP_DOWN, OP_UP, OP_FRAME, OP_WAIT } op;
	uint32_t bits;
	unsigned ms;
	uint64_t t0;
	unsigned record;
	double rt;
	unsigned frame;                 /* OP_FRAME: the request's number */
	char what[64];
	/* a stick with ms: back to rest at that time (0: none) */
	uint64_t stick_until[2];
	/* OP_WAIT: the signal, its value and bound, the counters when it started */
	int wsig;
	unsigned wvalue, wbound;
	struct ariel_pad_control_counters wbase;
	unsigned wreads, wchanges;
	bool whave;
	uint64_t wlast;
} g_c = { .lfd = -1, .cfd = -1 };

/* --pad-script: the file's command lines, the one in progress, how the script ended */
static struct {
	bool on;
	char file[256];
	char *buf;                      /* the file, each command line NUL-terminated in place */
	char **text;
	unsigned *lineno;               /* the file's line number of each command line */
	unsigned n, next, line;         /* lines, the next to run, the file line in progress */
	char cur[LINE_MAX_BYTES];       /* its text, as written */
	bool replied, ok, ended;
	enum { S_RUN, S_DONE, S_STOPPED, S_ENDED } state;
} g_s;

static pthread_mutex_t g_cleanup_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_made;
static int g_running;                   /* a listener thread runs (atomic) */

static const char *tag(void)
{
	return g_s.on ? "pad-script" : "pad-control";
}

/* the pad's reader as the log lines name it (ops->reader; ariel-run: "the title") */
static const char *reader(void)
{
	return g_c.ops && g_c.ops->reader ? g_c.ops->reader : "the title";
}

static uint64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static void reply(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void reply(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof buf - 1, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if ((size_t)n > sizeof buf - 2)
		n = (int)sizeof buf - 2;
	if (g_s.on) {   /* the script's sink: the run's log, and the verdict for the next line */
		buf[n] = 0;
		printf("[pad-script] line %u: %s -> %s\n", g_s.line, g_s.cur, buf);
		g_s.replied = true;
		g_s.ok = !strncmp(buf, "ok", 2);
		return;
	}
	buf[n++] = '\n';
	if (g_c.cfd >= 0 && !g_c.client_eof)
		(void)!send(g_c.cfd, buf, (size_t)n, MSG_NOSIGNAL);   /* a client gone does not kill the run */
}

static uint64_t state_set(uint32_t buttons, const uint8_t st[4], bool watch)
{
	uint64_t seq = ariel_pad_inject_set(buttons, st, watch);
	g_c.at_rest = !buttons && st[0] == ARIEL_PAD_STICK_REST && st[1] == ARIEL_PAD_STICK_REST &&
		      st[2] == ARIEL_PAD_STICK_REST && st[3] == ARIEL_PAD_STICK_REST;
	return seq;
}

/* `home` taken: only when the host reads the system buttons (the launcher); a title run's channel
 * and every --pad-script refuse it as an unknown button (pad_control.h ARIEL_PAD_CONTROL_HOME) */
static bool home_taken(bool script)
{
#if PAD_CONTROL_MUTATION == 10  /* control: `home` taken in a title run too */
	(void)script;
	return true;
#else
	return !script && g_c.ops && g_c.ops->system_buttons;
#endif
}

/* "cross+r1" -> bits; 0 with the bad name in *bad */
static uint32_t parse_buttons(char *s, bool script, const char **bad)
{
	uint32_t bits = 0;
	for (char *save = NULL, *tok = strtok_r(s, "+", &save); tok; tok = strtok_r(NULL, "+", &save)) {
		uint32_t b = 0;
		for (size_t i = 0; i < sizeof g_names / sizeof g_names[0]; i++)
			if (!strcasecmp(tok, g_names[i].name))
				b = g_names[i].bit;
		if (!strcasecmp(tok, "home") && home_taken(script))
			b = ARIEL_PAD_CONTROL_HOME;
		if (!b) {
			*bad = tok;
			return 0;
		}
		bits |= b;
	}
	if (!bits)
		*bad = "(none)";
	return bits;
}

/* a decimal in [lo, hi]; false otherwise */
static bool parse_uint(const char *s, unsigned lo, unsigned hi, unsigned *out)
{
	if (!s || !*s)
		return false;
	char *end;
	errno = 0;
	unsigned long v = strtoul(s, &end, 10);
	if (errno || *end || s[0] == '-' || v < lo || v > hi)
		return false;
	*out = (unsigned)v;
	return true;
}

static void press_done(bool read)
{
	g_c.op = OP_NONE;
	g_c.last_ms = now_ms();
	if (read)
		reply("ok read record %u t=%.2f", g_c.record, g_c.rt);
	else
		reply("not-read");
}

/* the press in progress, every tick: down at least ms AND until the title read a record with it
 * down; then up until it read one with it up (proposal 2, "Held until the title has read it") */
static void press_tick(void)
{
	uint64_t el = now_ms() - g_c.t0;
	uint32_t b;
	uint8_t st[4];
	if (g_c.op == OP_DOWN) {
		bool seen = ariel_pad_inject_seen(&g_c.record, &g_c.rt);
#if PAD_CONTROL_MUTATION == 3   /* control: the rule cut to time only */
		if (el >= g_c.ms) {
			ariel_pad_inject_get(&b, st);
			state_set(b & ~g_c.bits, st, false);
			if (!seen)
				g_c.record = ariel_pad_reads(), g_c.rt = (double)now_ms() / 1e3;
			press_done(true);
		}
		return;
#endif
		if (seen && el >= g_c.ms) {
			ariel_pad_inject_get(&b, st);
			state_set(b & ~g_c.bits, st, true);
			g_c.op = OP_UP;
			g_c.t0 = now_ms();
		} else if (!seen && el >= (g_c.ms > ARIEL_PAD_CONTROL_NOT_READ_MS ? g_c.ms : ARIEL_PAD_CONTROL_NOT_READ_MS)) {
			ariel_pad_inject_get(&b, st);
			state_set(b & ~g_c.bits, st, false);
			printf("[%s] press %s: not read by %s within %u ms; released\n", tag(), g_c.what, reader(),
			       el > ARIEL_PAD_CONTROL_NOT_READ_MS ? (unsigned)el : ARIEL_PAD_CONTROL_NOT_READ_MS);
			press_done(false);
		}
	} else if (g_c.op == OP_UP) {
		unsigned rec;
		double t;
		if (ariel_pad_inject_seen(&rec, &t)) {
			press_done(true);
		} else if (el >= ARIEL_PAD_CONTROL_NOT_READ_MS) {
			printf("[%s] press %s: read down (record %u), its release not read within %u ms\n", tag(), g_c.what,
			       g_c.record, ARIEL_PAD_CONTROL_NOT_READ_MS);
			press_done(true);
		}
	}
}

/* `frame` in progress, every tick: the file written, failed, or the bound reached (the request then
 * stays pending, and the next `frame` is refused naming it) */
static void frame_tick(void)
{
	char out[600];
	int r = g_c.ops->frame_poll(g_c.frame, out, sizeof out);
	unsigned bound = g_c.ops->frame_ms ? g_c.ops->frame_ms : ARIEL_PAD_CONTROL_FRAME_MS;
	if (!r && now_ms() - g_c.t0 < bound)
		return;
	g_c.op = OP_NONE;
	g_c.last_ms = now_ms();
	if (r > 0) {
		reply("ok %s", out);
	} else if (r < 0) {
		reply("error %s", out);
	} else {
		printf("[%s] frame-%u: not written within %u ms (no flip sampled?); the request stays pending\n",
		       tag(), g_c.frame, bound);
		reply("error frame-%u not written within %u ms (no flip sampled?); still pending", g_c.frame, bound);
	}
}

static void status_reply(void)
{
	char run[256] = "", last[256] = "";
	if (g_c.ops && g_c.ops->status)
		g_c.ops->status(run, sizeof run, last, sizeof last);
	uint32_t b;
	uint8_t st[4];
	ariel_pad_inject_get(&b, st);
	reply("ok %s reads=%u buttons=%#x left=%u,%u right=%u,%u last=%s", run[0] ? run : "-", ariel_pad_reads(), b,
	      st[0], st[1], st[2], st[3], last[0] ? last : "-");
}

static const char *const g_wait_names[] = { "flips", "opens", "reads", "lit", "signature-change" };
enum { W_FLIPS, W_OPENS, W_READS, W_LIT, W_SIG };

/* the quantity `wait` compares with its value: the growth since the wait started (flips, opens,
 * reads), the last sample's lit count (-1: no sample yet), the signature's changes since then */
static long long wait_now(void)
{
	struct ariel_pad_control_counters k = { 0 };
	if (g_c.wsig == W_READS)
		return (long long)(ariel_pad_reads() - g_c.wreads);
	g_c.ops->counters(&k);
	switch (g_c.wsig) {
	case W_FLIPS: return (long long)k.flips - g_c.wbase.flips;
	case W_OPENS: return (long long)k.opens - g_c.wbase.opens;
	case W_LIT: return k.lit;
	default:
		/* a change: a sample whose signature differs from the last one seen; the first sample
		 * after a start with none is not counted */
		if (k.lit >= 0) {
			if (g_c.whave && k.sig != g_c.wlast)
				g_c.wchanges++;
			g_c.wlast = k.sig;
			g_c.whave = true;
		}
		return g_c.wchanges;
	}
}

/* `wait` in progress, every tick: met, or the bound reached */
static void wait_tick(void)
{
	long long v = wait_now();
	bool met = g_c.wsig == W_LIT ? v >= 0 && v >= (long long)g_c.wvalue : v >= (long long)g_c.wvalue;
#if PAD_CONTROL_MUTATION == 7   /* control: every wait met at once */
	met = true;
#endif
	uint64_t el = now_ms() - g_c.t0;
	char now[24] = "-";
	if (v >= 0)
		snprintf(now, sizeof now, "%lld", v);
	const char *name = g_wait_names[g_c.wsig];
	if (met) {
		g_c.op = OP_NONE;
		g_c.last_ms = now_ms();
		reply("ok wait %s met t=%.2f now=%s", name, (double)el / 1e3, now);
	} else if (el >= (uint64_t)g_c.wbound * 1000u) {
		g_c.op = OP_NONE;
		g_c.last_ms = now_ms();
		reply("error wait %s not met within %u s (now=%s)", name, g_c.wbound, now);
	}
}

/* one parsed command line */
enum { C_PRESS, C_HOLD, C_RELEASE, C_STICK, C_FRAME, C_STATUS, C_REAL, C_END, C_WAIT };
struct cmd {
	int kind;
	uint32_t bits;
	unsigned ms, x, y, value, bound;
	int which;                      /* stick: 0 L, 1 R; wait: W_* */
	char what[64];                  /* press: the buttons as written */
};

/* a line to a command; -1 with the reply's text after "error " in why. script: `wait` taken (the
 * channel refuses it). Used by the channel, the script's run and its validation before the load */
static int parse(char *line, bool script, struct cmd *c, char *why, size_t wn)
{
	char *save = NULL, *args[6];
	int n = 0;
	const char *bad = NULL;
	memset(c, 0, sizeof *c);
	for (char *tok = strtok_r(line, " \t\r", &save); tok && n < 6; tok = strtok_r(NULL, " \t\r", &save))
		args[n++] = tok;
	if (!n) {
		snprintf(why, wn, "empty line");
		return -1;
	}
	if (!strcmp(args[0], "press")) {
		c->kind = C_PRESS;
		c->ms = ARIEL_PAD_CONTROL_PRESS_MS;
		if (n < 2 || n > 3) {
			snprintf(why, wn, "usage: press <buttons> [ms]");
			return -1;
		}
		snprintf(c->what, sizeof c->what, "%s", args[1]);
		if (!(c->bits = parse_buttons(args[1], script, &bad))) {
			snprintf(why, wn, "unknown button %s", bad);
			return -1;
		}
		if (n == 3 && !parse_uint(args[2], 1, ARIEL_PAD_CONTROL_MAX_MS, &c->ms)) {
			snprintf(why, wn, "ms must be 1..%u", ARIEL_PAD_CONTROL_MAX_MS);
			return -1;
		}
	} else if (!strcmp(args[0], "hold")) {
		c->kind = C_HOLD;
		if (n != 2) {
			snprintf(why, wn, "usage: hold <buttons>");
			return -1;
		}
		if (!(c->bits = parse_buttons(args[1], script, &bad))) {
			snprintf(why, wn, "unknown button %s", bad);
			return -1;
		}
	} else if (!strcmp(args[0], "release")) {
		c->kind = C_RELEASE;
		c->bits = ~0u;
		if (n > 2) {
			snprintf(why, wn, "usage: release [buttons]");
			return -1;
		}
		if (n == 2 && !(c->bits = parse_buttons(args[1], script, &bad))) {
			snprintf(why, wn, "unknown button %s", bad);
			return -1;
		}
	} else if (!strcmp(args[0], "stick")) {
		c->kind = C_STICK;
		c->which = n >= 2 ? (!strcasecmp(args[1], "L") ? 0 : !strcasecmp(args[1], "R") ? 1 : -1) : -1;
		if (n < 4 || n > 5 || c->which < 0) {
			snprintf(why, wn, "usage: stick L|R <x> <y> [ms]");
			return -1;
		}
		if (!parse_uint(args[2], 0, 255, &c->x) || !parse_uint(args[3], 0, 255, &c->y)) {
			snprintf(why, wn, "x and y must be 0..255");
			return -1;
		}
		if (n == 5 && !parse_uint(args[4], 1, ARIEL_PAD_CONTROL_MAX_MS, &c->ms)) {
			snprintf(why, wn, "ms must be 1..%u", ARIEL_PAD_CONTROL_MAX_MS);
			return -1;
		}
	} else if (!strcmp(args[0], "frame")) {
		c->kind = C_FRAME;
		if (n != 1) {
			snprintf(why, wn, "usage: frame");
			return -1;
		}
	} else if (!strcmp(args[0], "status")) {
		c->kind = C_STATUS;
	} else if (!strcmp(args[0], "real")) {
		c->kind = C_REAL;
		if (n != 1) {
			snprintf(why, wn, "usage: real");
			return -1;
		}
	} else if (!strcmp(args[0], "end")) {
		c->kind = C_END;
	} else if (!strcmp(args[0], "wait")) {
		c->kind = C_WAIT;
		if (!script) {
			snprintf(why, wn, "wait: --pad-script only");
			return -1;
		}
		c->which = -1;
		for (int i = 0; n >= 2 && i < (int)(sizeof g_wait_names / sizeof g_wait_names[0]); i++)
			if (!strcmp(args[1], g_wait_names[i]))
				c->which = i;
		if (n != 4 || c->which < 0) {
			snprintf(why, wn, "usage: wait flips|opens|reads|lit|signature-change <value> <bound_s>");
			return -1;
		}
		if (!parse_uint(args[2], c->which == W_LIT ? 0 : 1, 0xffffffffu, &c->value)) {
			snprintf(why, wn, "wait %s: value must be %u..4294967295", args[1], c->which == W_LIT ? 0 : 1);
			return -1;
		}
		if (!parse_uint(args[3], 1, ARIEL_PAD_SCRIPT_WAIT_MAX_S, &c->bound)) {
			snprintf(why, wn, "wait: bound_s must be 1..%u", ARIEL_PAD_SCRIPT_WAIT_MAX_S);
			return -1;
		}
	} else {
		snprintf(why, wn, "unknown command %.32s", args[0]);
		return -1;
	}
	return 0;
}

/* the channel's injection is off after `real`: the next input command begins it again from rest
 * (control 34: the command goes on with injection off, so its press is never read) */
static void injection_for_input(void)
{
#if PAD_CONTROL_MUTATION != 34
	if (!ariel_pad_inject_active())
		ariel_pad_inject_begin();
#endif
}

/* a parsed command carried out; the reply now, or when its press, frame or wait ends */
static void execute(const struct cmd *c)
{
	uint32_t b;
	uint8_t st[4];
	if (c->kind == C_PRESS || c->kind == C_HOLD || c->kind == C_RELEASE || c->kind == C_STICK)
		injection_for_input();
	ariel_pad_inject_get(&b, st);
	switch (c->kind) {
	case C_PRESS:
		snprintf(g_c.what, sizeof g_c.what, "%s", c->what);
		state_set(b | c->bits, st, true);
		g_c.op = OP_DOWN;
		g_c.bits = c->bits;
		g_c.ms = c->ms;
		g_c.t0 = now_ms();
		break;
	case C_HOLD:
		state_set(b | c->bits, st, false);
		reply("ok");
		break;
	case C_RELEASE:
		state_set(b & ~c->bits, st, false);
		reply("ok");
		break;
	case C_STICK:
		st[2 * c->which] = (uint8_t)c->x;
		st[2 * c->which + 1] = (uint8_t)c->y;
		state_set(b, st, false);
		g_c.stick_until[c->which] = c->ms ? now_ms() + c->ms : 0;
		reply("ok");
		break;
	case C_FRAME: {
		char why[300];
		if (!g_c.ops || !g_c.ops->frame_ask || !g_c.ops->frame_poll) {
			reply("error frame: not available in this run");
			return;
		}
		if (g_c.ops->frame_ask(g_c.dir, &g_c.frame, why, sizeof why)) {
			reply("error %s", why);
			return;
		}
		g_c.op = OP_FRAME;
		g_c.t0 = now_ms();
		break;
	}
	case C_STATUS:
		status_reply();
		break;
	case C_REAL:
#if PAD_CONTROL_MUTATION != 33   /* control: real does not turn injection off */
		ariel_pad_inject_end();
#endif
		reply("ok real");
		break;
	case C_END:
		g_s.ended = g_s.on;
		reply("ok end");
		printf("[%s] end: the run ends with its summary\n", tag());
		if (g_c.ops && g_c.ops->end)
			g_c.ops->end();
		break;
	case C_WAIT:
		if (!g_c.ops || !g_c.ops->counters) {
			reply("error wait: not available in this run");
			return;
		}
		g_c.wsig = c->which;
		g_c.wvalue = c->value;
		g_c.wbound = c->bound;
		g_c.ops->counters(&g_c.wbase);
		g_c.wreads = ariel_pad_reads();
		g_c.wchanges = 0;
		g_c.whave = g_c.wbase.lit >= 0;
		g_c.wlast = g_c.wbase.sig;
		g_c.op = OP_WAIT;
		g_c.t0 = now_ms();
		wait_tick();    /* met already: the reply at once */
		break;
	}
}

/* one command line (proposal 2); the reply now, or when the press ends */
static void command(char *line)
{
	g_c.last_ms = now_ms();
	struct cmd c;
	char why[160];
	if (parse(line, g_s.on, &c, why, sizeof why)) {
		reply("error %s", why);
		return;
	}
	execute(&c);
}

static const uint8_t g_rest[4] = { ARIEL_PAD_STICK_REST, ARIEL_PAD_STICK_REST, ARIEL_PAD_STICK_REST,
				   ARIEL_PAD_STICK_REST };

static void pad_rest(void)
{
	state_set(0, g_rest, false);
	g_c.stick_until[0] = g_c.stick_until[1] = 0;
}

/* --pad-script, every tick with nothing in progress: the last line's verdict, then the next line */
static void script_tick(void)
{
	while (g_c.op == OP_NONE && g_s.state == S_RUN) {
		if (g_s.replied) {
			g_s.replied = false;
			if (g_s.ended) {
				g_s.state = S_ENDED;
				break;
			}
#if PAD_CONTROL_MUTATION != 8   /* control: a failed line does not stop the script */
			if (!g_s.ok) {
				printf("[pad-script] line %u failed: the script stops; the pad is back at rest\n", g_s.line);
#if PAD_CONTROL_MUTATION != 9   /* control: the stop leaves the pad as the failed line found it */
				pad_rest();
#endif
				g_s.state = S_STOPPED;
				break;
			}
#endif
		}
		if (g_s.next == g_s.n) {
			printf("[pad-script] done: %u lines; the pad is back at rest\n", g_s.n);
			pad_rest();
			g_s.state = S_DONE;
			break;
		}
		char line[LINE_MAX_BYTES];
		g_s.line = g_s.lineno[g_s.next];
		snprintf(g_s.cur, sizeof g_s.cur, "%s", g_s.text[g_s.next]);
		snprintf(line, sizeof line, "%s", g_s.text[g_s.next]);
		g_s.next++;
		command(line);
	}
}

static void client_close(void)
{
	if (g_c.cfd >= 0)
		close(g_c.cfd);
	g_c.cfd = -1;
	g_c.client_eof = false;
	g_c.len = 0;
}

/* a second client: `busy`, then our side shut, then a short bounded drain of what it sends before
 * the close, so its command is not refused by the close (EPIPE) before it reads `busy`; the client
 * reads the reply after a failed send too (ariel_pad_control_exchange) */
#define BUSY_DRAIN_MS 50
static void busy_close(int fd)
{
	(void)!send(fd, "busy\n", 5, MSG_NOSIGNAL);
	shutdown(fd, SHUT_WR);
	uint64_t end = now_ms() + BUSY_DRAIN_MS;
	for (uint64_t t = now_ms(); t < end; t = now_ms()) {
		struct pollfd p = { fd, POLLIN, 0 };
		if (poll(&p, 1, (int)(end - t)) <= 0)
			break;
		char sink[LINE_MAX_BYTES];
		if (recv(fd, sink, sizeof sink, MSG_DONTWAIT) <= 0)
			break;  /* the client's end, or an error */
	}
	close(fd);
}

static void *listener(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&g_c.quit, __ATOMIC_ACQUIRE)) {
		struct pollfd p[2] = { { g_c.lfd, POLLIN, 0 }, { g_c.cfd, POLLIN, 0 } };
		/* the client is not polled while its line buffer is full (lines pipelined during a press):
		 * nothing could be read, and its POLLIN would spin the loop */
		int np = g_c.cfd >= 0 && !g_c.client_eof && g_c.len < sizeof g_c.line - 1 ? 2 : 1;
		int busy = g_c.op != OP_NONE || g_c.stick_until[0] || g_c.stick_until[1] || (g_s.on && g_s.state == S_RUN);
		if (poll(p, (nfds_t)np, busy ? 10 : 100) < 0 && errno != EINTR)
			continue;
		/* the client first: a client that closed after its reply is gone before the next one is
		 * taken, so clients one after another are not told busy */
		if (np == 2 && (p[1].revents & (POLLIN | POLLHUP | POLLERR)) && g_c.len < sizeof g_c.line - 1) {
			ssize_t r = recv(g_c.cfd, g_c.line + g_c.len, sizeof g_c.line - 1 - g_c.len, 0);
			if (r <= 0)
				g_c.client_eof = true;
			else
				g_c.len += (size_t)r;
		}
		if (g_c.op == OP_FRAME)
			frame_tick();
		else if (g_c.op == OP_WAIT)
			wait_tick();
		else if (g_c.op != OP_NONE)
			press_tick();
		uint64_t now = now_ms();
		for (int s = 0; s < 2; s++)
			if (g_c.stick_until[s] && now >= g_c.stick_until[s]) {
				uint32_t b;
				uint8_t st[4];
				ariel_pad_inject_get(&b, st);
				st[2 * s] = st[2 * s + 1] = ARIEL_PAD_STICK_REST;
				state_set(b, st, false);
				g_c.stick_until[s] = 0;
			}
		if (g_s.on)
			script_tick();
		/* the next whole line, once no press is in progress */
		while (g_c.op == OP_NONE && g_c.cfd >= 0) {
			char *nl = memchr(g_c.line, '\n', g_c.len);
			if (!nl) {
				if (g_c.len == sizeof g_c.line - 1) {
					reply("error line too long");
					g_c.len = 0;
				}
				break;
			}
			*nl = 0;
			char cmd[LINE_MAX_BYTES];
			snprintf(cmd, sizeof cmd, "%s", g_c.line);
			size_t used = (size_t)(nl - g_c.line) + 1;
			memmove(g_c.line, nl + 1, g_c.len - used);
			g_c.len -= used;
			command(cmd);
		}
		if (g_c.cfd >= 0 && g_c.client_eof && g_c.op == OP_NONE)
			client_close();
		if (p[0].revents & POLLIN) {    /* then a new client */
			int fd = accept4(g_c.lfd, NULL, NULL, SOCK_CLOEXEC);
			if (fd >= 0) {
				if (g_c.cfd >= 0) {     /* one client at a time */
					busy_close(fd);
				} else {
					g_c.cfd = fd;
					g_c.client_eof = false;
					g_c.len = 0;
				}
			}
		}
		/* the idle timeout (proposal 4): no command for idle_ms, the pad back at rest (none for a
		 * script, idle_ms 0: the script owns the timing, --run-for bounds the run) */
#if PAD_CONTROL_MUTATION != 2   /* control: the idle timeout disabled */
		if (g_c.idle_ms && g_c.op == OP_NONE && !g_c.at_rest && now_ms() - g_c.last_ms >= g_c.idle_ms) {
			pad_rest();
			printf("[pad-control] no command for %u ms: the pad is back at rest (buttons up, sticks 128, "
			       "connected)\n", g_c.idle_ms);
		}
#endif
	}
	client_close();
	if (g_c.lfd >= 0)
		close(g_c.lfd);
	g_c.lfd = -1;
	__atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
	return NULL;
}

/* a listener from an earlier start stopped (test_pad only starts twice), the state reset */
static void state_reset(const struct ariel_pad_control_ops *ops, unsigned idle_ms)
{
	ariel_pad_control_stop();
	g_c.ops = ops;
	g_c.idle_ms = idle_ms;
	g_c.lfd = g_c.cfd = -1;
	g_c.client_eof = false;
	g_c.len = 0;
	g_c.op = OP_NONE;
	g_c.stick_until[0] = g_c.stick_until[1] = 0;
	g_c.keep = false;
	__atomic_store_n(&g_c.quit, 0, __ATOMIC_RELEASE);
}

static int listener_start(void)
{
	pthread_t t;
	__atomic_store_n(&g_running, 1, __ATOMIC_RELEASE);
	if (pthread_create(&t, NULL, listener, NULL) || pthread_detach(t)) {
		__atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
		return -1;
	}
	return 0;
}

void ariel_pad_control_stop(void)
{
	__atomic_store_n(&g_c.quit, 1, __ATOMIC_RELEASE);
	for (int i = 0; i < 200 && __atomic_load_n(&g_running, __ATOMIC_ACQUIRE); i++)
		nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
}

int ariel_pad_control_start(const struct ariel_pad_control_ops *ops, unsigned idle_ms, char *path, size_t n)
{
	state_reset(ops, idle_ms);
	g_s.on = false;
	snprintf(g_c.dir, sizeof g_c.dir, "/tmp/ariel-ctl-%d", (int)getpid());
	snprintf(g_c.sock, sizeof g_c.sock, "%s/sock", g_c.dir);
	if (mkdir(g_c.dir, 0700) || chmod(g_c.dir, 0700)) {
		printf("[error] --pad-control: %s cannot be made (%s)\n", g_c.dir, strerror(errno));
		return -1;
	}
	pthread_mutex_lock(&g_cleanup_lock);
	g_made = true;
	pthread_mutex_unlock(&g_cleanup_lock);
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	snprintf(a.sun_path, sizeof a.sun_path, "%s", g_c.sock);
	g_c.lfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (g_c.lfd < 0 || bind(g_c.lfd, (struct sockaddr *)&a, sizeof a) || listen(g_c.lfd, 4)) {
		printf("[error] --pad-control: the socket %s cannot be made (%s)\n", g_c.sock, strerror(errno));
		ariel_pad_control_cleanup();
		return -1;
	}
	ariel_pad_inject_begin();
	g_c.at_rest = true;
	g_c.last_ms = now_ms();
	if (listener_start()) {
		printf("[error] --pad-control: the listener thread cannot be started\n");
		ariel_pad_control_cleanup();
		return -1;
	}
	snprintf(path, n, "%s", g_c.sock);
	printf("[pad-control] listening on %s (ariel-run --send %s '<command>'); idle timeout %u ms%s%s\n", g_c.sock,
	       g_c.sock, idle_ms, ops && ops->opened ? "; opened by " : "", ops && ops->opened ? ops->opened : "");
	return 0;
}

/* --pad-script: the file read whole and every command line parsed (a dry run: nothing carried
 * out), before the title loads */
int ariel_pad_script_load(const char *file, char *err, size_t n)
{
	ariel_pad_control_stop();       /* test_pad's second script: its listener gone first */
	free(g_s.buf);
	free(g_s.text);
	free(g_s.lineno);
	memset(&g_s, 0, sizeof g_s);
	snprintf(g_s.file, sizeof g_s.file, "%s", file);
	int fd = open(file, O_RDONLY | O_CLOEXEC);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		snprintf(err, n, "[error] --pad-script %s: %s", file, fd < 0 ? strerror(errno) : "not a regular file");
		if (fd >= 0)
			close(fd);
		return -1;
	}
	if (st.st_size > ARIEL_PAD_SCRIPT_MAX_BYTES) {
		snprintf(err, n, "[error] --pad-script %s: %lld bytes, more than the %u taken", file, (long long)st.st_size,
			 ARIEL_PAD_SCRIPT_MAX_BYTES);
		close(fd);
		return -1;
	}
	size_t len = 0, cap = (size_t)st.st_size;
	g_s.buf = malloc(cap + 1);
	while (g_s.buf && len < cap) {
		ssize_t r = read(fd, g_s.buf + len, cap - len);
		if (r <= 0)
			break;
		len += (size_t)r;
	}
	close(fd);
	if (!g_s.buf) {
		snprintf(err, n, "[error] --pad-script %s: no memory", file);
		return -1;
	}
	g_s.buf[len] = 0;
	unsigned lines = 1;
	for (size_t i = 0; i < len; i++)
		lines += g_s.buf[i] == '\n';
	g_s.text = calloc(lines, sizeof *g_s.text);
	g_s.lineno = calloc(lines, sizeof *g_s.lineno);
	if (!g_s.text || !g_s.lineno) {
		snprintf(err, n, "[error] --pad-script %s: no memory", file);
		return -1;
	}
	char *p = g_s.buf;
	for (unsigned ln = 1; p; ln++) {
		char *end = g_s.buf + len, *nl = memchr(p, '\n', (size_t)(end - p)), *next = nl ? nl + 1 : NULL;
		size_t l = (size_t)((nl ? nl : end) - p);
		if (nl)
			*nl = 0;
		if (strlen(p) != l) {
			snprintf(err, n, "[error] --pad-script %s:%u: a NUL byte in the line", file, ln);
			return -1;
		}
		if (l && p[l - 1] == '\r')
			p[--l] = 0;
		const char *q = p + strspn(p, " \t");
		if (*q && *q != '#') {
			struct cmd c;
			char why[160], tmp[LINE_MAX_BYTES];
			if (l >= LINE_MAX_BYTES - 1) {
				snprintf(err, n, "[error] --pad-script %s:%u: line too long (at most %u characters)", file, ln,
					 LINE_MAX_BYTES - 2);
				return -1;
			}
			snprintf(tmp, sizeof tmp, "%s", p);
			if (parse(tmp, true, &c, why, sizeof why)) {
				snprintf(err, n, "[error] --pad-script %s:%u: %s", file, ln, why);
				return -1;
			}
			g_s.text[g_s.n] = p;
			g_s.lineno[g_s.n++] = ln;
		}
		p = next;
	}
	return 0;
}

int ariel_pad_script_start(const struct ariel_pad_control_ops *ops, char *err, size_t n)
{
	state_reset(ops, 0);
	snprintf(g_c.dir, sizeof g_c.dir, "/tmp/ariel-script-%d", (int)getpid());
	g_c.sock[0] = 0;
	if (mkdir(g_c.dir, 0700) || chmod(g_c.dir, 0700)) {
		snprintf(err, n, "[error] --pad-script: %s cannot be made (%s%s)", g_c.dir, strerror(errno),
			 errno == EEXIST ? ": an earlier run's kept frames? fetch or delete them" : "");
		return -1;
	}
	g_c.keep = true;
	pthread_mutex_lock(&g_cleanup_lock);
	g_made = true;
	pthread_mutex_unlock(&g_cleanup_lock);
	printf("[pad-script] %s: %u lines; frames kept in %s/\n", g_s.file, g_s.n, g_c.dir);
	ariel_pad_inject_begin();
	g_c.at_rest = true;
	g_c.last_ms = now_ms();
	g_s.state = S_RUN;
	g_s.on = true;
	if (listener_start()) {
		g_s.on = false;
		snprintf(err, n, "[error] --pad-script: the thread cannot be started");
		return -1;
	}
	return 0;
}

/* test_pad's window (never set in a run): called after each pass's unlinks and before its rmdir,
 * where videoout.c's frame writer may still create a file */
void (*ariel_pad_control_cleanup_window)(const char *dir);

void ariel_pad_control_cleanup(void)
{
	pthread_mutex_lock(&g_cleanup_lock);
	if (g_made && g_c.keep) {
		g_made = false;         /* --pad-script: the directory and its frames are the author's */
	} else if (g_made) {
		unlink(g_c.sock);
		/* the frames `frame` wrote (frame-<n>.bin, frame-<n>.txt): nothing else is made here. The
		 * frame writer (videoout.c) is not stopped: one it is writing can land after a pass's
		 * readdir, and the rmdir then fails (ENOTEMPTY). A pass is repeated every 10 ms, up to 3 s
		 * (a frame is two files of about 9 MB in tmpfs, written in milliseconds), so no frame
		 * outlives the run; a directory still there after that is logged */
		for (int pass = 0;; pass++) {
			DIR *d = opendir(g_c.dir);
			for (struct dirent *e; d && (e = readdir(d));)
				if (!strncmp(e->d_name, "frame-", 6))
					unlinkat(dirfd(d), e->d_name, 0);
			if (d)
				closedir(d);
			if (ariel_pad_control_cleanup_window && pass == 0)
				ariel_pad_control_cleanup_window(g_c.dir);
			if (!rmdir(g_c.dir) || errno != ENOTEMPTY)
				break;
#if PAD_CONTROL_MUTATION == 4   /* control: no second pass (a frame written in the window stays) */
			break;
#endif
			if (pass == 300) {
				fprintf(stderr, "[pad-control] %s not removed: a file still being written after 3 s\n", g_c.dir);
				break;
			}
			nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
		}
		g_made = false;
	}
	pthread_mutex_unlock(&g_cleanup_lock);
}

int ariel_pad_control_request(const char *sock, const char *cmd, char *out, size_t n)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (strlen(sock) >= sizeof a.sun_path || strchr(cmd, '\n') || strlen(cmd) >= LINE_MAX_BYTES - 1) {
		snprintf(out, n, "the socket path or the command is too long, or the command holds a newline");
		return -1;
	}
	snprintf(a.sun_path, sizeof a.sun_path, "%s", sock);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) {
		snprintf(out, n, "%s: %s", sock, strerror(errno));
		if (fd >= 0)
			close(fd);
		return -1;
	}
	int r = ariel_pad_control_exchange(fd, cmd, out, n);
	close(fd);
	return r;
}

int ariel_pad_control_exchange(int fd, const char *cmd, char *out, size_t n)
{
	if (strchr(cmd, '\n') || strlen(cmd) >= LINE_MAX_BYTES - 1) {
		snprintf(out, n, "the command is too long or holds a newline");
		return -1;
	}
	char line[LINE_MAX_BYTES + 1];
	snprintf(line, sizeof line, "%s\n", cmd);
	/* a failed send is not the end: a server that was busy has written `busy` and closed before
	 * the command reached it (EPIPE), and that line is still to be read */
	int send_errno = send(fd, line, strlen(line), MSG_NOSIGNAL) < 0 ? errno : 0;
	/* the longest wait: a press of the longest ms, then its release's bound */
	struct timeval tv = { (ARIEL_PAD_CONTROL_MAX_MS + 2 * ARIEL_PAD_CONTROL_NOT_READ_MS) / 1000 + 5, 0 };
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	size_t got = 0;
	while (got + 1 < n) {
		ssize_t r = recv(fd, out + got, n - 1 - got, 0);
		if (r <= 0)
			break;
		got += (size_t)r;
		if (memchr(out, '\n', got))
			break;
	}
	out[got] = 0;
	char *nl = strchr(out, '\n');
	if (!nl || (send_errno && strncmp(out, "busy\n", 5))) {
		if (send_errno)
			snprintf(out, n, "send: %s", strerror(send_errno));
		else
			snprintf(out, n, "no reply");
		return -1;
	}
	*nl = 0;
	return 0;
}
