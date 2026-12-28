/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 7: the title launch on the CPU (sdk/PROPOSAL-title-launch.md, step 1).
 *
 * 1. launcher/title.h with real stand-in children (/bin/true, /bin/false, /bin/sh) and a
 *    scripted clock: the reported result, Home held 1.0 s ending the title (the end callback
 *    before SIGTERM), a short Home doing nothing, SIGKILL only 2.0 s after SIGTERM.
 * 2. ARIEL_DISPLAY_FD in sdk/src/device.c: the parse, and that ariel_device_open() takes the
 *    variable's fd and never falls back to /dev/dri.
 *
 * Controls, each must be seen failing its check: the hold at 0.9 s, the SIGKILL step removed,
 * the reap removed; for 2, the same capture without the variable must show the /dev/dri path.
 * 3. The menu mode (sdk/PROPOSAL-home-menu-over-title.md 2A): a short press reported at its
 *    release, a hold reported once at 1.0 s and its release silent, the title never ended by
 *    Home; title_close() ends it (the callback once, SIGTERM, no code). Control: the same hold in
 *    legacy mode must end the title.
 * 4. ARIEL_PERF_FD, ARIEL_DIALOG_FD (system/libs/dialog_page.h) and ARIEL_OPTION_FD
 *    (system/loader/option_file.h; more in title_tune_test): each memfd inherited and named,
 *    the variable unset with none. Controls: a child given no memfd is seen.
 *
 * Exit: 0 every check and every control as expected, 1 otherwise.
 */
#define _GNU_SOURCE
#include <string.h>
#include <time.h>

#include <sys/mman.h>

#include "launcher/title.h"
#include "../system/libs/frame_ring.h"      /* ARIEL_PERF_FD_ENV */
#include "../system/libs/dialog_page.h"     /* ARIEL_DIALOG_FD_ENV */

#define S(x) ((uint64_t)((x) * 1e9))

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void real_sleep_ms(unsigned ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
	nanosleep(&t, NULL);
}

/* Polls at a fixed scripted time until the child is reaped or 'ms' of real time pass. */
static bool settle(struct title_run *r, uint64_t now, bool home, unsigned ms)
{
	for (unsigned i = 0; i < ms / 10; i++) {
		if (title_poll(r, now, home) == TITLE_EV_DONE || r->state == TITLE_DONE)
			return true;
		real_sleep_ms(10);
	}
	return r->state == TITLE_DONE;
}

static void cleanup(struct title_run *r)
{
	if (r->state == TITLE_RUNNING || r->state == TITLE_ENDING) {
		kill(-r->pid, SIGKILL);
		waitpid(r->pid, NULL, 0);
	}
}

#define WORDS 16
static bool spawn(struct title_run *r, const char *cmdline)
{
	static char buf[256];
	static char *argv[WORDS];
	title_init(r);
	snprintf(buf, sizeof buf, "%s", cmdline);
	return title_split(buf, argv, WORDS) > 0 && !title_spawn(r, argv, -1);
}

static bool spawn_sh(struct title_run *r, const char *script)
{
	char *argv[] = { "/bin/sh", "-c", (char *)script, NULL };
	title_init(r);
	return !title_spawn(r, argv, -1);
}

/* the same with the frame records' memfd (r->perf_fd; -1: none) */
static bool spawn_sh_perf(struct title_run *r, const char *script, int perf_fd)
{
	char *argv[] = { "/bin/sh", "-c", (char *)script, NULL };
	title_init(r);
	r->perf_fd = perf_fd;
	return !title_spawn(r, argv, -1);
}

static bool spawn_sh_dialog(struct title_run *r, const char *script, int dialog_fd)
{
	char *argv[] = { "/bin/sh", "-c", (char *)script, NULL };
	title_init(r);
	r->dialog_fd = dialog_fd;
	return !title_spawn(r, argv, -1);
}

static bool spawn_sh_option(struct title_run *r, const char *script, int option_fd)
{
	char *argv[] = { "/bin/sh", "-c", (char *)script, NULL };
	title_init(r);
	r->option_fd = option_fd;
	return !title_spawn(r, argv, -1);
}

static bool result_is(struct title_run *r, const char *want)
{
	char b[32];
	return r->state == TITLE_DONE && !strcmp(title_result(r, b, sizeof b), want);
}

/* ---- the checks; each returns whether it passed, with the defect given by the arguments ---- */

static int g_end_calls;
static pid_t g_end_pid;
static bool g_end_alive;
static void on_end(void *arg)
{
	struct title_run *r = arg;
	g_end_calls++;
	g_end_pid = r->pid;
	g_end_alive = kill(r->pid, 0) == 0;
}

/* Home held from t = 0: running at 0.999999999 s, the end at 1.0 s (callback once, the child
 * still alive at it), SIGTERM ends `sleep`: signal 15, no SIGKILL. */
static bool check_hold(uint64_t hold_ns)
{
	struct title_run r;
	if (!spawn(&r, "/bin/sleep 30"))
		return false;
	r.hold_ns = hold_ns;
	r.on_end = on_end;
	r.on_end_arg = &r;
	g_end_calls = 0;
	bool ok = true;
	ok &= title_poll(&r, S(0), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(0.5), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(0.9), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(1.0) - 1, true) == TITLE_EV_NONE && r.state == TITLE_RUNNING && !g_end_calls;
	if (ok)
		ok &= title_poll(&r, S(1.0), true) == TITLE_EV_ENDING && g_end_calls == 1 && g_end_alive &&
		      g_end_pid == r.pid && r.by_home;
	ok &= settle(&r, S(1.5), true, 2000) && result_is(&r, "signal 15") && !r.killed && g_end_calls == 1;
	cleanup(&r);
	return ok;
}

/* Menu mode: a press of 0.3 s, then a hold of 2.0 s; the title is running throughout and the
 * end callback never called. legacy: the control (menu off). */
static bool check_menu_home(bool legacy)
{
	struct title_run r;
	if (!spawn(&r, "/bin/sleep 30"))
		return false;
	r.menu = !legacy;
	r.on_end = on_end;
	r.on_end_arg = &r;
	g_end_calls = 0;
	bool ok = title_poll(&r, S(0), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(0.3), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(0.31), false) == TITLE_EV_HOME_PRESS;
	ok &= title_poll(&r, S(0.4), false) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(1.0), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(2.0) - 1, true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(2.0), true) == TITLE_EV_HOME_HOLD;
	ok &= title_poll(&r, S(2.5), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(3.0), false) == TITLE_EV_NONE;       /* a hold's release: silent */
	ok &= title_poll(&r, S(3.1), true) == TITLE_EV_NONE && title_poll(&r, S(3.2), false) == TITLE_EV_HOME_PRESS;
	real_sleep_ms(50);
	ok &= title_poll(&r, S(3.3), false) == TITLE_EV_NONE && r.state == TITLE_RUNNING && !g_end_calls && !r.by_home;
	cleanup(&r);
	return ok;
}

/* title_close(): the callback once with the title alive, SIGTERM (signal 15), no code; a second
 * call does nothing. */
static bool check_close(void)
{
	struct title_run r;
	struct ariel_end e;
	if (!spawn(&r, "/bin/sleep 30"))
		return false;
	r.menu = true;
	r.on_end = on_end;
	r.on_end_arg = &r;
	g_end_calls = 0;
	bool ok = title_close(&r, S(5.0)) == TITLE_EV_ENDING && g_end_calls == 1 && g_end_alive && r.by_home;
	ok &= title_close(&r, S(5.1)) == TITLE_EV_NONE && g_end_calls == 1;
	ok &= settle(&r, S(5.5), false, 2000) && result_is(&r, "signal 15") && !r.killed && title_end_of(&r, &e) == 0;
	cleanup(&r);
	return ok;
}

/* A child that ignores SIGTERM: still alive just before 3.0 s, SIGKILL at 3.0 s, signal 9. */
static bool check_kill(bool no_kill)
{
	struct title_run r;
	if (!spawn_sh(&r, "trap '' TERM; exec /bin/sleep 30"))
		return false;
	r.ctl_no_kill = no_kill;
	real_sleep_ms(100);                     /* let the shell set the trap and exec */
	bool ok = title_poll(&r, S(0), true) == TITLE_EV_NONE;
	ok &= title_poll(&r, S(1.0), true) == TITLE_EV_ENDING;
	ok &= !settle(&r, S(2.0), true, 300);   /* ignored: alive */
	ok &= !settle(&r, S(3.0) - 1, false, 100) && !r.killed;
	if (ok) {
		title_poll(&r, S(3.0), false);
		ok &= settle(&r, S(3.0), false, 2000) && r.killed && result_is(&r, "signal 9");
	}
	cleanup(&r);
	return ok;
}

/* A child that exits: reaped, DONE, exit 0. */
static bool check_reap(bool no_reap)
{
	struct title_run r;
	if (!spawn(&r, "/bin/true"))
		return false;
	r.ctl_no_reap = no_reap;
	const bool ok = settle(&r, S(0), false, 2000) && result_is(&r, "exit 0");
	if (no_reap)
		waitpid(r.pid, NULL, 0);
	r.state = TITLE_DONE;
	return ok;
}

/* on_reaped: called once, after the child is gone (the GPU clock goes back to 1000 there:
 * system/libs/gpu_clock.h); no_hook: the control, the call left out. */
static int g_reaped_calls;
static bool g_reaped_gone;
static void on_reaped(void *arg)
{
	struct title_run *r = arg;
	g_reaped_calls++;
	g_reaped_gone = kill(r->pid, 0) != 0 && r->state == TITLE_DONE;
}

static bool check_reaped(bool no_hook)
{
	struct title_run r;
	if (!spawn(&r, "/bin/true"))
		return false;
	r.on_reaped = on_reaped;
	r.on_reaped_arg = &r;
	r.ctl_no_reaped = no_hook;
	g_reaped_calls = 0;
	g_reaped_gone = false;
	bool ok = settle(&r, S(0), false, 2000) && result_is(&r, "exit 0");
	title_poll(&r, S(1), false);            /* a poll after the end calls nothing again */
	return ok && g_reaped_calls == 1 && g_reaped_gone;
}

/* ---- ARIEL_DISPLAY_FD ---- */

static bool parse_is(const char *v, int want)
{
	if (v)
		setenv(ARIEL_DISPLAY_FD_ENV, v, 1);
	else
		unsetenv(ARIEL_DISPLAY_FD_ENV);
	const int got = ariel_display_fd_from_env();
	if (got != want)
		printf("        %s=%s%s%s: %d, expected %d\n", ARIEL_DISPLAY_FD_ENV, v ? "\"" : "", v ? v : "(unset)",
		       v ? "\"" : "", got, want);
	return got == want;
}

/* ariel_device_open(NULL, false) with stderr captured: returns the result and the text. */
static int open_captured(char *text, size_t n)
{
	fflush(stderr);
	char path[] = "/tmp/title_test_XXXXXX";
	const int tmp = mkstemp(path);
	const int saved = dup(2);
	dup2(tmp, 2);
	struct ariel_device d;
	const int r = ariel_device_open(&d, NULL, false);
	if (!r)
		ariel_device_close(&d);
	fflush(stderr);
	dup2(saved, 2);
	close(saved);
	lseek(tmp, 0, SEEK_SET);
	const ssize_t got = read(tmp, text, n - 1);
	text[got > 0 ? got : 0] = 0;
	close(tmp);
	unlink(path);
	return r;
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	printf("== title.h: the command split\n");
	{
		char a[] = "./tests/graphics/cube_kms --seconds 30", b[] = "  ./x   a  ", c[] = "   ", d[64];
		char *v[WORDS];
		expect(title_split(a, v, WORDS) == 3 && !strcmp(v[0], "./tests/graphics/cube_kms") && !strcmp(v[1], "--seconds") &&
		       !strcmp(v[2], "30") && !v[3], "\"./tests/graphics/cube_kms --seconds 30\" -> 3 words");
		expect(title_split(b, v, WORDS) == 2 && !strcmp(v[0], "./x") && !strcmp(v[1], "a"), "extra spaces");
		expect(title_split(c, v, WORDS) == -1, "blank -> -1");
		snprintf(d, sizeof d, "a b c d");
		expect(title_split(d, v, 4) == -1, "more words than the table -> -1");
	}

	printf("== title.h: results\n");
	{
		struct title_run r;
		expect(spawn(&r, "/bin/true") && settle(&r, 0, false, 2000) && result_is(&r, "exit 0"), "/bin/true: exit 0");
		expect(spawn(&r, "/bin/false") && settle(&r, 0, false, 2000) && result_is(&r, "exit 1"), "/bin/false: exit 1");
		expect(spawn(&r, "/nonexistent/title") && settle(&r, 0, false, 2000) && result_is(&r, "exit 127"),
		       "a missing program: exit 127 (execv failed in the child)");
		expect(spawn_sh(&r, "kill -SEGV $$") && settle(&r, 0, false, 2000) && result_is(&r, "signal 11"),
		       "a crash (SIGSEGV): signal 11");
		/* the group: a grandchild dies with the title */
		expect(spawn_sh(&r, "/bin/sleep 30 & wait"), "a title with a grandchild");
		real_sleep_ms(100);
		title_poll(&r, 0, true);
		title_poll(&r, S(1.0), true);
		expect(settle(&r, S(1.0), true, 2000) && result_is(&r, "signal 15"), "Home held: the title ends (signal 15)");
		real_sleep_ms(100);
		expect(kill(-r.pid, 0) < 0 && errno == ESRCH, "and its process group is empty (the grandchild got it too)");
	}

	printf("== title.h: Home\n");
	expect(check_hold(TITLE_HOME_HOLD_NS), "Home held: running until 1.0 s, then the lease callback once (the "
	       "title still alive), SIGTERM: signal 15, no SIGKILL");
	{
		struct title_run r;
		bool ok = spawn(&r, "/bin/sleep 30");
		/* 0.5 s held, released, 0.9 s held: never 1.0 s in one press */
		ok &= title_poll(&r, S(0), true) == TITLE_EV_NONE && title_poll(&r, S(0.5), true) == TITLE_EV_NONE;
		ok &= title_poll(&r, S(0.55), false) == TITLE_EV_NONE;
		ok &= title_poll(&r, S(0.6), true) == TITLE_EV_NONE && title_poll(&r, S(1.2), true) == TITLE_EV_NONE &&
		      title_poll(&r, S(1.5), true) == TITLE_EV_NONE;
		ok &= title_poll(&r, S(1.6), false) == TITLE_EV_NONE && r.state == TITLE_RUNNING;
		expect(ok, "short Home presses (0.5 s, then 0.9 s) do nothing");
		cleanup(&r);
	}
	expect(check_kill(false), "a title ignoring SIGTERM: alive until 3.0 s, SIGKILL then: signal 9");
	expect(check_reap(false), "an exited title is reaped");
	expect(check_reaped(false), "on_reaped once, after the child is gone (the GPU clock's way back to 1000)");

	printf("== title.h: the menu mode (sdk/PROPOSAL-home-menu-over-title.md 2A)\n");
	expect(check_menu_home(false), "a press (0.3 s) reported at its release, a hold reported once at 1.0 s, its "
	       "release silent; the title runs on, the callback never called");
	expect(check_close(), "title_close: the callback once (the title alive), SIGTERM: signal 15, no code; again: "
	       "nothing");

	printf("== title.h: controls (each check must fail)\n");
	expect(!check_menu_home(true), "control: legacy mode (Home held closes) is seen");
	expect(!check_hold(S(0.9)), "control: the hold at 0.9 s is seen");
	expect(!check_kill(true), "control: the SIGKILL step removed is seen");
	expect(!check_reap(true), "control: the reap removed is seen");
	expect(!check_reaped(true), "control: on_reaped left out is seen");

	printf("== the end record (ARIEL_END_FD, sdk/PROPOSAL-title-end-notice.md)\n");
	{
		struct title_run r;
		struct ariel_end e;
		const char *rec201 = "printf 'AR-201\\tlibSceNet sceNetSocket\\t[trap] the title called libSceNet\\n' "
		                     ">&$ARIEL_END_FD; exit 0";
		expect(spawn_sh(&r, rec201) && settle(&r, 0, false, 2000) && title_end_of(&r, &e) == 201 &&
		       !strcmp(e.subject, "libSceNet sceNetSocket") && !strncmp(e.detail, "[trap] ", 7) &&
		       result_is(&r, "exit 0"), "a record and exit 0 (ariel-run's trap): AR-201, its subject and detail");
		expect(spawn_sh(&r, "test -n \"$ARIEL_END_FD\" && test -w /dev/fd/$ARIEL_END_FD") &&
		       settle(&r, 0, false, 2000) && result_is(&r, "exit 0"), "the child has the variable and can write it");
		expect(spawn(&r, "/bin/true") && settle(&r, 0, false, 2000) && title_end_of(&r, &e) == 0,
		       "no record, exit 0: a normal end, no code");
		expect(spawn(&r, "/bin/false") && settle(&r, 0, false, 2000) && title_end_of(&r, &e) == 304 &&
		       !strcmp(e.subject, "exit 1"), "no record, exit 1: AR-304, \"exit 1\"");
		expect(spawn_sh(&r, "kill -SEGV $$") && settle(&r, 0, false, 2000) && title_end_of(&r, &e) == 303 &&
		       !strcmp(e.subject, "signal 11"), "no record, SIGSEGV: AR-303, \"signal 11\"");
		bool ok = spawn_sh(&r, "printf 'AR-203\\tx\\ty\\n' >&$ARIEL_END_FD; exec /bin/sleep 30");
		real_sleep_ms(100);
		title_poll(&r, 0, true);
		title_poll(&r, S(1.0), true);
		ok &= settle(&r, S(1.0), true, 2000) && result_is(&r, "signal 15") && r.end_rec[0] &&
		      title_end_of(&r, &e) == 0;
		expect(ok, "a record, then Home held: Home wins, no code (the user closed it)");
		expect(spawn_sh(&r, "printf '[trap] a log line\\n' >&$ARIEL_END_FD; exit 0") && settle(&r, 0, false, 2000) &&
		       title_end_of(&r, &e) == 0, "a line that is not a record: ignored, the status decides (exit 0: none)");
		/* control: the same record with the read taken away must lose the code */
		ok = spawn_sh(&r, rec201) && settle(&r, 0, false, 2000);
		r.end_rec[0] = 0;
		expect(ok && title_end_of(&r, &e) != 201, "control: the record not read is seen (no AR-201)");
	}

	printf("== the frame records' block (ARIEL_PERF_FD, sdk/PROPOSAL-frame-telemetry.md 2A)\n");
	{
		struct title_run r;
		expect(!strcmp(TITLE_PERF_FD_ENV, ARIEL_PERF_FD_ENV), "title.h names frame_ring.h's variable");
		const int fd = memfd_create("ariel-perf-test", MFD_CLOEXEC);
		const char *has = "test -n \"$ARIEL_PERF_FD\" && test -r /dev/fd/$ARIEL_PERF_FD && "
		                  "printf AFR >&$ARIEL_PERF_FD";
		char got[4] = { 0 };
		expect(fd >= 0 && spawn_sh_perf(&r, has, fd) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0") &&
		       pread(fd, got, 3, 0) == 3 && !strcmp(got, "AFR"),
		       "the child has the variable, and its writes land in the launcher's memfd");
		setenv(ARIEL_PERF_FD_ENV, "99", 1);     /* the launcher's own environment must not leak */
		expect(spawn_sh_perf(&r, "test -z \"$ARIEL_PERF_FD\"", -1) && settle(&r, 0, false, 2000) &&
		       result_is(&r, "exit 0"), "no block: the variable unset in the child");
		unsetenv(ARIEL_PERF_FD_ENV);
		/* control: the same check with no block must fail */
		expect(!(spawn_sh_perf(&r, has, -1) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0")),
		       "control: a child given no block is seen (the check fails)");
		if (fd >= 0)
			close(fd);
	}

	printf("== the dialog page (ARIEL_DIALOG_FD, sdk/PROPOSAL-ime-dialog-channel.md 1A)\n");
	{
		struct title_run r;
		expect(!strcmp(TITLE_DIALOG_FD_ENV, ARIEL_DIALOG_FD_ENV), "title.h names dialog_page.h's variable");
		const int fd = memfd_create("ariel-dialog-test", MFD_CLOEXEC);
		const char *has = "test -n \"$ARIEL_DIALOG_FD\" && test -z \"$ARIEL_PERF_FD\" && "
		                  "test -r /dev/fd/$ARIEL_DIALOG_FD && printf ADP >&$ARIEL_DIALOG_FD";
		char got[4] = { 0 };
		expect(fd >= 0 && spawn_sh_dialog(&r, has, fd) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0") &&
		       pread(fd, got, 3, 0) == 3 && !strcmp(got, "ADP"),
		       "the child has the variable (and not the block's), its writes land in the launcher's memfd");
		setenv(ARIEL_DIALOG_FD_ENV, "99", 1);   /* the launcher's own environment must not leak */
		expect(spawn_sh_dialog(&r, "test -z \"$ARIEL_DIALOG_FD\"", -1) && settle(&r, 0, false, 2000) &&
		       result_is(&r, "exit 0"), "no page: the variable unset in the child");
		unsetenv(ARIEL_DIALOG_FD_ENV);
		expect(!(spawn_sh_dialog(&r, has, -1) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0")),
		       "control: a child given no page is seen (the check fails)");
		if (fd >= 0)
			close(fd);
	}

	printf("== what became of a title's Patches (ARIEL_OPTION_FD, sdk/PROPOSAL-title-speed-options.md, step 4b)\n");
	{
		struct title_run r;
		const int fd = memfd_create("ariel-option-test", MFD_CLOEXEC);
		const char *has = "test -n \"$ARIEL_OPTION_FD\" && test -z \"$ARIEL_DIALOG_FD\" && "
		                  "test -r /dev/fd/$ARIEL_OPTION_FD && printf AOP >&$ARIEL_OPTION_FD";
		char got[4] = { 0 };
		expect(fd >= 0 && spawn_sh_option(&r, has, fd) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0") &&
		       pread(fd, got, 3, 0) == 3 && !strcmp(got, "AOP"),
		       "the child has the variable (and not the page's), its writes land in the launcher's memfd");
		setenv(TITLE_OPTION_FD_ENV, "99", 1);   /* the launcher's own environment must not leak */
		expect(spawn_sh_option(&r, "test -z \"$ARIEL_OPTION_FD\"", -1) && settle(&r, 0, false, 2000) &&
		       result_is(&r, "exit 0"), "nothing asked for: the variable unset in the child");
		unsetenv(TITLE_OPTION_FD_ENV);
		expect(!(spawn_sh_option(&r, has, -1) && settle(&r, 0, false, 2000) && result_is(&r, "exit 0")),
		       "control: a child given no file is seen (the check fails)");
		if (fd >= 0)
			close(fd);
	}

	printf("== ARIEL_DISPLAY_FD\n");
	{
		const int nul = open("/dev/null", O_RDWR | O_CLOEXEC);
		char v[16];
		snprintf(v, sizeof v, "%d", nul);
		bool ok = parse_is(NULL, -2) && parse_is("", -1) && parse_is("abc", -1) && parse_is("3x", -1) &&
		          parse_is("-4", -1) && parse_is("2", -1) && parse_is(" 5", -1) && parse_is("999", -1) &&
		          parse_is("1234567890", -1) && parse_is(v, nul);
		expect(ok, "the parse: unset -2; empty, not decimal, below 3, a closed fd, too long: -1; an open fd: itself");

		char text[1024];
		setenv(ARIEL_DISPLAY_FD_ENV, "abc", 1);
		int r = open_captured(text, sizeof text);
		expect(r && strstr(text, "ARIEL_DISPLAY_FD") && !strstr(text, "/dev/dri"),
		       "an invalid value: open fails on the variable, /dev/dri not tried");
		setenv(ARIEL_DISPLAY_FD_ENV, v, 1);
		r = open_captured(text, sizeof text);
		expect(r && strstr(text, "is not an amdgpu device") && !strstr(text, "/dev/dri"),
		       "the fd of /dev/null: taken from the variable, refused as not amdgpu, /dev/dri not tried");
		expect(!getenv(ARIEL_DISPLAY_FD_ENV), "the variable is unset once taken");
		unsetenv(ARIEL_DISPLAY_FD_ENV);
		r = open_captured(text, sizeof text);
		expect(r && strstr(text, "/dev/dri") && !strstr(text, "ARIEL_DISPLAY_FD"),
		       "control: without the variable the same capture shows the /dev/dri path");
		const int fd2 = open("/dev/null", O_RDWR);      /* no close-on-exec */
		snprintf(v, sizeof v, "%d", fd2);
		setenv(ARIEL_DISPLAY_FD_ENV, v, 1);
		open_captured(text, sizeof text);
		/* refused and closed: the fd number is free again */
		expect(fcntl(fd2, F_GETFD) < 0, "a refused fd is closed");
	}
	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
