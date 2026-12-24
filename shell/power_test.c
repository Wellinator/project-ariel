/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Restart and Power off, on the CPU (shell/launcher/power.h).
 *
 * No device and no signal to any process here: the "system" is a directory this test makes (a version file and a
 * symbolic link standing for /proc/1/exe) and a kill() that only records what it was asked.
 *
 * Checks:
 *   the rules   the menu opens on Restart; up / down stop at the ends; ok asks, the safe answer focused; the safe
 *               answer closes with nothing sent; back climbs one level; the action row sends the action asked
 *               about, once, and nothing answers after it; with the system not signallable nothing moves or asks;
 *               every sequence of up to 7 inputs: an action needs at least three (ok, down, ok), never comes
 *               from ok alone, never when the system cannot be signalled, and at most once.
 *   the guard   true only with the version file there and the link reading exactly /init; false without the
 *               file, with systemd's path, with "/init (deleted)", with no link.
 *   the action  Power off is kill(1, SIGUSR2), Restart kill(1, SIGTERM) (os/init/init.c); refused by the guard:
 *               -1 and kill never called; a failing kill: -2.
 *   the words   the questions, with and without a title open; Restart's says the firmware picks the system.
 * Controls, each must be seen failing its check: POWER_CTL_NO_ASK, POWER_CTL_ASK_ON_ACT, POWER_CTL_OFF_RUNS,
 * POWER_CTL_NO_GUARD (systemd as PID 1 is signalled), POWER_CTL_SWAPPED.
 *
 * Exit: 0 every check and every control as expected, 1 otherwise.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "launcher/power.h"

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void control(bool check, const char *what)
{
	printf("%s control: %s\n", !check ? "[ok]   " : "[FAIL] ", what);
	fails += check;
}

/* the recorder standing for kill(2) */
static struct { unsigned n; pid_t pid; int sig; int fail; } rec;
static int rec_kill(pid_t pid, int sig)
{
	rec.n++;
	rec.pid = pid;
	rec.sig = sig;
	if (rec.fail) {
		errno = EPERM;
		return -1;
	}
	return 0;
}

/* a made-up system in dir: the version file when ver, the link reading exe (NULL: no link) */
static char g_ver[300], g_link[300];
static struct power_sys sys_make(const char *dir, bool ver, const char *exe)
{
	snprintf(g_ver, sizeof g_ver, "%s/arielos-version", dir);
	snprintf(g_link, sizeof g_link, "%s/exe", dir);
	unlink(g_ver);
	unlink(g_link);
	if (ver) {
		FILE *f = fopen(g_ver, "w");
		if (f) {
			fputs("0.4-dev\n", f);
			fclose(f);
		}
	}
	if (exe && symlink(exe, g_link))
		perror("symlink");
	return (struct power_sys){ g_ver, g_link, rec_kill };
}

enum in { IN_UP, IN_DOWN, IN_BACK, IN_OK, IN_N };
static enum power_ev feed(struct power *p, bool can, enum in i)
{
	return power_nav(p, can, i == IN_UP ? -1 : i == IN_DOWN ? 1 : 0, i == IN_BACK, i == IN_OK);
}

/* Every sequence of up to `depth` inputs from the open menu: the rules that must hold for all of them. Returns
 * true when they do. min_len: the shortest sequence that acted (0: none did). */
static bool sweep(bool can, unsigned depth, unsigned *acted, unsigned *min_len)
{
	bool good = true;
	unsigned long total = 1;
	*acted = 0;
	*min_len = 0;
	for (unsigned len = 1; len <= depth; len++) {
		total *= IN_N;
		for (unsigned long code = 0; code < total; code++) {
			struct power p = { 0 };
			power_open(&p);
			unsigned long c = code;
			unsigned acts = 0, others = 0, act_at = 0;
			for (unsigned k = 0; k < len; k++, c /= IN_N) {
				const enum in i = (enum in)(c % IN_N);
				const struct power before = p;
				const enum power_ev e = feed(&p, can, i);
				if (e == POWER_EV_ACT) {
					acts++;
					act_at = k + 1;
					/* only from the question's action row, by ok, and it is the action asked about */
					good &= before.at == POWER_ASK && before.sel == 1 && i == IN_OK && p.at == POWER_SENT &&
					        p.act == before.act;
				}
				if (!acts)
					others += i != IN_OK;
				if (e == POWER_EV_NONE)         /* nothing happened: nothing changed */
					good &= !memcmp(&before, &p, sizeof p);
				if (before.at == POWER_SENT || before.at == POWER_CLOSED)
					good &= e == POWER_EV_NONE;
			}
			good &= acts <= 1;
			if (acts) {
				(*acted)++;
				good &= can && act_at >= 3 && others > 0;      /* never by ok alone, never in under three */
				if (!*min_len || act_at < *min_len)
					*min_len = act_at;
			}
		}
	}
	return good;
}

int main(void)
{
	/* ---- the rules ---- */
	struct power p = { 0 };
	expect(feed(&p, true, IN_OK) == POWER_EV_NONE && p.at == POWER_CLOSED, "closed: an input does nothing");
	power_open(&p);
	expect(p.at == POWER_MENU && p.sel == POWER_RESTART, "the menu opens on Restart");
	expect(feed(&p, true, IN_UP) == POWER_EV_NONE && p.sel == POWER_RESTART, "up from Restart stays");
	expect(feed(&p, true, IN_DOWN) == POWER_EV_MOVED && p.sel == POWER_OFF, "down: Power off");
	expect(feed(&p, true, IN_DOWN) == POWER_EV_NONE && p.sel == POWER_OFF, "down from Power off stays");
	expect(feed(&p, true, IN_OK) == POWER_EV_MOVED && p.at == POWER_ASK && p.act == POWER_OFF && p.sel == 0,
	       "ok on Power off asks, the safe answer focused");
	expect(feed(&p, true, IN_OK) == POWER_EV_MOVED && p.at == POWER_CLOSED, "the safe answer closes, nothing sent");
	power_open(&p);
	feed(&p, true, IN_DOWN);
	feed(&p, true, IN_OK);
	expect(feed(&p, true, IN_BACK) == POWER_EV_MOVED && p.at == POWER_MENU && p.sel == POWER_OFF,
	       "back in the question: the menu, on the item asked about");
	expect(feed(&p, true, IN_BACK) == POWER_EV_MOVED && p.at == POWER_CLOSED, "back in the menu closes it");
	for (unsigned a = 0; a < POWER_NACTS; a++) {
		char what[120];
		power_open(&p);
		if (a == POWER_OFF)
			feed(&p, true, IN_DOWN);
		feed(&p, true, IN_OK);
		const bool down = feed(&p, true, IN_DOWN) == POWER_EV_MOVED && p.sel == 1;
		const bool act = feed(&p, true, IN_OK) == POWER_EV_ACT && p.at == POWER_SENT && p.act == a;
		bool dead = true;
		for (unsigned i = 0; i < IN_N; i++)
			dead &= feed(&p, true, (enum in)i) == POWER_EV_NONE && p.at == POWER_SENT;
		snprintf(what, sizeof what, "%s: the action row sends it once, then nothing answers", power_label[a]);
		expect(down && act && dead, what);
	}
	power_open(&p);
	expect(feed(&p, false, IN_DOWN) == POWER_EV_NONE && feed(&p, false, IN_OK) == POWER_EV_NONE && p.at == POWER_MENU &&
	       feed(&p, false, IN_BACK) == POWER_EV_MOVED && p.at == POWER_CLOSED,
	       "not signallable: nothing moves or asks, back closes");

	unsigned acted, min_len;
	const bool s_can = sweep(true, 7, &acted, &min_len);
	printf("        (every sequence of up to 7 inputs: %u act, the shortest in %u)\n", acted, min_len);
	expect(s_can && acted > 0 && min_len == 3, "all sequences: an action only from the question's action row, in "
	       "three inputs at least, never by ok alone, once");
	const bool s_cannot = sweep(false, 7, &acted, &min_len);
	expect(s_cannot && !acted, "all sequences, not signallable: no action ever");

	/* ---- the guard and the action ---- */
	char dir[] = "/tmp/ariel-power-XXXXXX", why[300];
	if (!mkdtemp(dir)) {
		perror("mkdtemp");
		return 1;
	}
	struct power_sys s = sys_make(dir, true, "/init");
	expect(power_guard(&s, why, sizeof why), "the guard: the version file and /init as PID 1: ArielOS");
	printf("        (%s)\n", why);
	rec.n = 0;
	expect(power_do(&s, POWER_OFF) == 0 && rec.n == 1 && rec.pid == 1 && rec.sig == SIGUSR2,
	       "Power off: kill(1, SIGUSR2), once");
	rec.n = 0;
	expect(power_do(&s, POWER_RESTART) == 0 && rec.n == 1 && rec.pid == 1 && rec.sig == SIGTERM,
	       "Restart: kill(1, SIGTERM), once");
	rec.n = 0;
	expect(power_do(&s, POWER_NACTS) == -1 && rec.n == 0, "no such action: refused");
	rec.n = 0;
	rec.fail = 1;
	expect(power_do(&s, POWER_OFF) == -2 && rec.n == 1, "a failing kill: -2");
	rec.fail = 0;

	static const struct { bool ver; const char *exe, *what; } no[] = {
		{ true, "/usr/lib/systemd/systemd", "systemd as PID 1 (Bazzite), even with a version file" },
		{ false, "/init", "/init as PID 1 but no version file" },
		{ true, "/init (deleted)", "\"/init (deleted)\"" },
		{ true, "/sbin/init", "/sbin/init" },
		{ true, NULL, "no link to read" },
	};
	for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) {
		char what[200];
		s = sys_make(dir, no[i].ver, no[i].exe);
		rec.n = 0;
		const bool g = power_guard(&s, why, sizeof why);
		const int r0 = power_do(&s, POWER_OFF), r1 = power_do(&s, POWER_RESTART);
		snprintf(what, sizeof what, "the guard refuses %s: -1, kill never called", no[i].what);
		expect(!g && r0 == -1 && r1 == -1 && rec.n == 0, what);
		printf("        (%s)\n", why);
	}
	/* this machine, the real paths: a line for the log, no check (the test may run anywhere), no signal */
	printf("        (here: %s: %s)\n", power_guard(&power_sys_real, why, sizeof why) ? "ArielOS's init" : "refused", why);

	/* ---- the words ---- */
	char q[300];
	power_question(POWER_RESTART, NULL, q, sizeof q);
	expect(!strcmp(q, "Restart the console? " POWER_RESTART_NOTE), "Restart's question says the firmware picks");
	power_question(POWER_OFF, "", q, sizeof q);
	expect(!strcmp(q, "Turn the console off?"), "Power off's question");
	power_question(POWER_OFF, "Astro Bot", q, sizeof q);
	expect(!strcmp(q, "Close Astro Bot and turn the console off?"), "Power off's question with a title open");
	power_question(POWER_RESTART, "Astro Bot", q, sizeof q);
	expect(!strcmp(q, "Close Astro Bot and restart? " POWER_RESTART_NOTE), "Restart's question with a title open");

	/* ---- the controls: the same checks, each rule broken in turn ---- */
	power_ctl = POWER_CTL_NO_ASK;
	control(sweep(true, 7, &acted, &min_len) && min_len == 3, "NO_ASK: ok on the menu acts at once (seen by the sweep)");
	power_ctl = POWER_CTL_ASK_ON_ACT;
	power_open(&p);
	feed(&p, true, IN_OK);
	control(p.sel == 0 && sweep(true, 7, &acted, &min_len), "ASK_ON_ACT: the question opens on the action (ok, ok acts)");
	power_ctl = POWER_CTL_OFF_RUNS;
	control(sweep(false, 7, &acted, &min_len) && !acted, "OFF_RUNS: the menu acts on a system that cannot be signalled");
	power_ctl = POWER_CTL_NO_GUARD;
	s = sys_make(dir, false, "/usr/lib/systemd/systemd");
	rec.n = 0;
	const int r = power_do(&s, POWER_RESTART);
	control(r == -1 && rec.n == 0, "NO_GUARD: systemd as PID 1 is sent SIGTERM (the recorder saw the call)");
	power_ctl = POWER_CTL_SWAPPED;
	s = sys_make(dir, true, "/init");
	rec.n = 0;
	power_do(&s, POWER_OFF);
	control(rec.sig == SIGUSR2, "SWAPPED: Power off sends SIGTERM, the reboot");
	power_ctl = POWER_CTL_NONE;

	unlink(g_ver);
	unlink(g_link);
	rmdir(dir);
	printf("power_test: %d failure%s\n", fails, fails == 1 ? "" : "s");
	return fails ? 1 : 0;
}
