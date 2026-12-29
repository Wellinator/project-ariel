/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - launcher/copy_run.h, the launcher's side of ariel_copy, against a fake helper (CPU only).
 *
 *   ./copy_run_test             (make -C shell check)
 *
 * The fake is this program itself: started as "<self> --root R <op> ..." (copy_start's command line) it prints the
 * scripted run COPY_FAKE names, slowly (20 ms between pieces) and cut across writes in the middle of lines, and
 * writes its arguments to COPY_FAKE_ARGS when set. (The fake also reports its open fds and SigBlk for 14.)
 * Every check is a predicate of a control word (launcher/copy_run.h COPY_CTL_*): run with 0 it is the check; run with
 * its control's word the defect is fed into the same predicate, which must fail. The checks (and their controls):
 *   1. ok: every line kind (a source and a file holding spaces), the progress in order, "end ok 300 3", reaped
 *      (WHOLE_READS: a read's tail cut into a line)
 *  1b. lines of other kinds ignored, a kind's word only with its space (LOOSE_WORDS)
 *   2. an error end: "no-space", "100 50" (END_NO_DETAIL)
 *   3. no end line: "lost", "exit 3" (NO_LOST)
 *   4. version 2: "protocol", "version 2", SIGTERM, reaped, none of its later lines taken (ANY_VERSION)
 *   5. no header: "protocol", "no header" (NO_HEADER_CHECK)
 *   6. a cancel mid-run: SIGTERM, "cancelled" (NO_TERM)        6b. a cancel after the end sends nothing (CANCEL_ANY)
 *   7. a 6000-byte line dropped whole (KEEP_LONG)               7b. a last line with no newline taken (DROP_LAST)
 *   8. no zombie after a run: /proc/<pid> gone, ECHILD (NO_REAP)
 *   9. never blocking: a helper silent 400 ms, every turn under 5 ms (BLOCKING)
 *  10. a program that cannot run: refused, nothing started (NO_ACCESS_CHECK)
 *  11. the --root is the library's root (copy_root_of), and the move's and the delete's command lines (ROOT_FIXED)
 *  12. copy_refusal: no storage, no root, the start's sweep going, a copy going; all right, started (NO_ROOT_CHECK,
 *      NO_BUSY_CHECK, NO_SWEEP_CHECK: three controls of one check)
 *  13. copy_end_plan_of: ok reloads (empty accepted), a delete's ok closes its own page, no-space, cancelled and the
 *      sweep neither, the cancel question closes on every end (RELOAD_ANY)
 * 13b. copy_lib_keep_old fed by the plans: an empty read taken only after an ok end (EMPTY_NEVER)
 *  14. the child holds no fd >= 3 of the launcher's (fd 50 left open here) (KEEP_FDS)
 * 14b. the child's signal mask is empty (SIGUSR1 blocked here) (KEEP_MASK)
 *  15. the launcher's exit: SIGTERM first, the open title's close (1.5 s here), the wait until COPY_EXIT_BUDGET_MS
 *      after the SIGTERM, then SIGKILL; an answering helper ends "cancelled", a stubborn one is killed at the budget;
 *      both reaped (BUDGET_LATE: the budget counted from the wait, 4.0 s)
 *  16. a 4000-byte source in the header (SHORT_LINE)
 *  17. "ariel-copy 2" alone: "version 2" (ANY_VERSION)
 *  18. a refused helper ignoring SIGTERM: SIGKILL COPY_REFUSE_KILL_MS later, reaped (NO_ESCALATE)
 *  19. the header's fields: "ariel-copy1" no header, an op over 15 or an id over 63 bytes "a bad header" (LAX_HEADER)
 *  20. stdin and stdout closed: the pipe's ends kept above fd 2, the run reads its lines (LOW_FDS)
 *  21. the end's toast, one line per status (copy_toast_text; DESIGN.md "Storage", "The end"; home.html CEND): ok of a
 *      copy, a move and a delete, no-space, source-gone of a copy in and of a move out, too-large-for-fat32, exists,
 *      cancelled, io 5, and the generic line for read-only, the launcher's protocol and lost (TOAST_SWAP: no-space
 *      given exists' line)
 * 21b. a failed delete's toast, one line per status a delete ends with: it says it was a delete, never "copy", and
 *      only the ends before anything is removed say "was not deleted" (TOAST_SWAP: a copy's line)
 *  22. the end's toast shown once a run, on the end's turn, never for the start's sweep: real runs of the fake polled
 *      as launcher.c copy_turn does (copy_poll while running, then 0), 30 turns after the end (TOAST_EVERY: on
 *      every turn after the end; TOAST_SWEEP: the sweep given one; two controls of one check)
 *  23. a refused answer's toast: no storage, no root, the sweep going, a copy going (naming the title copying); none
 *      for an answer that starts (REFUSE_SILENT: the log line only)
 * The pause while a title plays (sdk/PROPOSAL-title-copy.md 3A; copy_pause_plan, copy_pause): its controls are the
 * pause's own word (COPY_PCTL_*, copy_run.pctl), the value in the table's ctl column for these checks:
 *  24. the fake really stops and resumes: a title's start (COPY_PEV_SPAWN) sends SIGSTOP, /proc/<pid>/stat says 'T',
 *      300 ms of turns read no line and no event, the run still going (the silence is not an end); the title's end
 *      (COPY_PEV_END) sends SIGCONT, the state is not 'T', progress lines come again, and a cancel then ends it
 *      "cancelled" (NEVER_STOP; NEVER_CONT: two controls of one check)
 *  25. every title event's decision on a running helper: the spawn stops it; Home with the title kept open leaves it
 *      stopped; the end, a failed spawn each resume it; a run started with a title open is stopped, with none it is
 *      not; a helper told to end (SIGTERM sent) is never stopped (HOME_RESUMES; NEVER_CONT: two controls)
 *  35 to 42, a delete's question (launcher/copy_nested.h, launcher/damaged.h; each says itself above its function): 42 runs
 *      the real ariel_copy beside this program on a scratch tree
 *  26. no signal to a helper not running or reaped: never started, and a real run's helper after its reaping (its
 *      stopped flag set by hand), at every event, plan nothing and copy_pause sends nothing (ANY_PID)
 *  27. the launcher's exit with the helper stopped: copy_shutdown_begin's cancel sends SIGTERM and SIGCONT, the helper
 *      ends "cancelled" by itself well inside COPY_EXIT_BUDGET_MS, reaped (CANCEL_NO_CONT: it stays stopped and is
 *      killed at the budget)
 *  28. Play of a title being deleted (copy_play_refused): a delete of it, and a move of it at "state deleting",
 *      refuse with "<title> is being deleted"; the same runs for another title, a copy of it, a move of it while
 *      copying, syncing or swapping, an ended delete and the sweep let it play (PLAY_ANY: never refused)
 *
 * The drive's write window, the wait for the error report and the failed runs' log (launcher/copy_run.h
 * copy_window_of, launcher/copy_wait.h); their controls are COPY_WCTL_*:
 *  29. an answer given while a report is saved (real children under report_run.h: one that ends "exit 1", one that
 *      exits 0, one that ignores SIGTERM with the limits cut to 200 ms): held on every turn until the report ended,
 *      started on the next, the last inside 2 s; with another run going it is held too (NO_WAIT)
 *  30. at the start: the same title and storage pass; a title not listed, its folder on another mount, elsewhere, another
 *      inode or gone, a target
 *      on another mount or gone each stop it, with its line; copy_mount_of tells /proc from /tmp (NO_RECHECK)
 *  31. a refused begin's toast by the helper's own words, read from a real run's "why" line and from a table: another
 *      write, a marked drive, anything else, of a delete, a copy and a move (ONE_REASON); the internal SSD whose other
 *      system was not shut down cleanly (NO_UNCLEAN)
 *  32. the work done and the drive not closed: the toast says so and what to do, and the plan is an ok end's; a move
 *      that stopped there, its source kept, and a drive pulled are no ok end (END_FAILED); 31 and 32: the internal
 *      SSD, whose helper refuses everything after a failed end, says to restart the console (NO_RESTART)
 *  33. the log: a line's form, control bytes replaced; 200 failures keep the file at COPY_LOG_MAX at most, whole
 *      lines, the newest last, the oldest gone (LOG_GROWS); ok and the user's cancel are not logged (LOG_ALL)
 *  34. the start's sweep: once, never beside a run, a report or a waiting answer (SWEEP_ANY)
 *  43 to 60, what holds an answer, the very folder it is about, the internal SSD kept free and the log's thread (each
 *      says itself above its function): 45 to 47 run the real ariel_copy on a scratch tree
 *  64. an install: its command line, its "blocks" line, the storage it writes, no toast of a copy at its end
 *      (NO_BLOCKS, INSTALL_TOAST)
 *  65. an install's --to on its command line, none when no drive is named (the option left out)
 *  66. a cancel right after the start, the launcher with a handler of its own: "cancelled" each time (TERM_LOST)
 *  67. whether an install's title is in its place, by its last state and its end, and the library read again then (PLACED_OK)
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* launcher/place.h: every file system taken for a FAT (52, 53: a test cannot always mount one) */
static bool g_fat;
#define COPY_PLACE_NO_INO(type) (g_fat || (type) == 0x4d44 || (type) == 0x2011BAB0)
#include "launcher/copy_run.h"
#include "launcher/copy_wait.h"
#include "launcher/report_run.h"
#include "launcher/copy_nested.h"
#include "launcher/damaged.h"
#include "launcher/dirsize.h"
#include "launcher/ssd_guard.h"

static struct slow_io t_io;             /* no root, nothing silent: the jobs of the walks run as they are */

/* ---- the fake helper ---- */

static volatile sig_atomic_t fake_term;
static void fake_on_term(int s) { (void)s; fake_term = 1; }

static void piece(const char *s)
{
	if (write(1, s, strlen(s)) < 0)
		_exit(9);
	usleep(20000);
}

static int fake(int argc, char **argv)
{
	const char *sc = getenv("COPY_FAKE"), *args = getenv("COPY_FAKE_ARGS");
	if (args) {
		FILE *f = fopen(args, "w");
		for (int i = 1; f && i < argc; i++)
			fprintf(f, "%s%s", i > 1 ? " " : "", argv[i]);
		if (f)
			fclose(f);
	}
	if (!sc)
		return 2;
	if (!strcmp(sc, "ok")) {
		piece("ariel-copy 1 copy PPSA00001 /R/mnt/usb0/home");
		piece("brew/Some Game\ntotal 300 3\nstate cop");
		piece("ying\nprogress 100 300 data/a b");
		piece(".bin\nhello there, a line of another kind\nprogress 200 3");
		piece("00 data/c.bin\n");
		piece("progress 300 300 -\nstate syncing\n");
		piece("state swapping\nend o");
		piece("k 300 3\n");
		return 0;
	}
	if (!strcmp(sc, "install")) {
		piece("ariel-copy 1 install PPSA00001 /R/mnt/usb0/a b.pkg\ntotal 900 4\nblocks 12 3\nstate copying\nprogress 900 900 -\n");
		piece("state syncing\nstate swapping\nstate closing\nend ok 900 4\n");
		return 0;
	}
	if (!strcmp(sc, "error")) {
		piece("ariel-copy 1 move PPSA00002 /R/user/app/PPSA00002\ntotal 100 1\n");
		piece("end no-space 100 50\n");
		return 1;
	}
	if (!strcmp(sc, "delete")) {    /* a count that goes back and one past its total: held to what is true */
		piece("ariel-copy 1 delete PPSA00001 /R/mnt/usb0/x\n");
		piece("total 900 721\nstate deleting\nremoved 0 721\nremoved 312 721\nremoved 300 721\nremoved x\n");
		piece("removed 900 721\nstate closing\n");
		usleep(60000);
		piece("end ok 900 721\n");
		return 0;
	}
	if (!strcmp(sc, "noend")) {
		piece("ariel-copy 1 copy PPSA00003 /R/x\ntotal 10 1\nprogress 5 10 a\n");
		return 3;
	}
	if (!strcmp(sc, "badver")) {
		piece("ariel-copy 2 copy PPSA00004 /R/x\n");
		for (unsigned k = 1; k < 500; k++) {
			char b[64];
			snprintf(b, sizeof b, "progress %u 1000 f\n", k);
			piece(b);
		}
		piece("end ok 1000 1\n");
		return 0;
	}
	if (!strcmp(sc, "noheader")) {
		piece("hello\nend ok 0 0\n");
		return 0;
	}
	if (!strcmp(sc, "cancel")) {
		struct sigaction sa = { .sa_handler = fake_on_term };
		sigaction(SIGTERM, &sa, NULL);
		piece("ariel-copy 1 copy PPSA00005 /R/x\ntotal 1000 1\nstate copying\n");
		for (unsigned k = 1; k < 300 && !fake_term; k++) {
			char b[64];
			snprintf(b, sizeof b, "progress %u 1000 f\n", k);
			piece(b);
		}
		if (fake_term) {
			piece("end cancelled\n");
			return 1;
		}
		piece("end ok 1000 1\n");
		return 0;
	}
	if (!strcmp(sc, "long")) {
		piece("ariel-copy 1 delete PPSA00006 /R/user/app/PPSA00006\n");
		static char big[6000];
		memset(big, 'x', sizeof big - 2);
		memcpy(big, "state ", 6);
		big[sizeof big - 2] = '\n';
		piece(big);
		piece("state deleting\nend ok 1 1");      /* no newline at the end */
		return 0;
	}
	if (!strcmp(sc, "fds")) {       /* the fds >= 3 it holds and its blocked signals, into COPY_FAKE_ARGS's file */
		char list[512] = "";
		DIR *d = opendir("/proc/self/fd");
		const int own = d ? dirfd(d) : -1;
		struct dirent *e;
		while (d && (e = readdir(d))) {
			const int fd = atoi(e->d_name);
			if (e->d_name[0] != '.' && fd >= 3 && fd != own)
				snprintf(list + strlen(list), sizeof list - strlen(list), "%d,", fd);
		}
		if (d)
			closedir(d);
		char mask[64] = "?", line[256];
		FILE *st = fopen("/proc/self/status", "r");
		while (st && fgets(line, sizeof line, st))
			if (sscanf(line, "SigBlk: %63s", mask) == 1)
				break;
		if (st)
			fclose(st);
		FILE *f = args ? fopen(args, "w") : NULL;
		if (f) {
			fprintf(f, "fds [%s] mask %s", list, mask);
			fclose(f);
		}
		piece("ariel-copy 1 copy PPSA00008 /R/x\nend ok 0 0\n");
		return 0;
	}
	if (!strcmp(sc, "stubborn")) {  /* ignores SIGTERM: only SIGKILL ends it */
		signal(SIGTERM, SIG_IGN);
		piece("ariel-copy 1 copy PPSA00009 /R/x\ntotal 1000 1\n");
		for (;;)
			piece("progress 1 1000 f\n");
	}
	if (!strcmp(sc, "longsrc")) {   /* a 4000-byte source path (realpath(3) gives up to PATH_MAX) */
		static char l[4200];
		int n = snprintf(l, sizeof l, "ariel-copy 1 copy PPSA00010 /R");
		const int head = (int)strlen("ariel-copy 1 copy PPSA00010 ");
		for (; n < head + 4000; n++)
			l[n] = n % 50 ? 'd' : '/';
		l[n] = 0;
		snprintf(l + n, sizeof l - (size_t)n, "\n");
		piece(l);
		piece("end ok 0 0\n");
		return 0;
	}
	if (!strcmp(sc, "shortv2")) {
		piece("ariel-copy 2\n");
		for (;;)
			piece("progress 1 2 f\n");
	}
	if (!strcmp(sc, "badver_stubborn")) {     /* another version, and SIGTERM ignored: only SIGKILL ends it */
		signal(SIGTERM, SIG_IGN);
		piece("ariel-copy 2 copy PPSA00011 /R/x\n");
		for (;;)
			piece("progress 1 2 f\n");
	}
	if (!strcmp(sc, "sweep")) {
		piece("ariel-copy 1 sweep - -\nstate sweeping\nswept /R/user/app/.copy-PPSA00001\nend ok 0 0\n");
		return 0;
	}
	if (!strcmp(sc, "refused")) {   /* the drive's window refused: the helper's words, then the end line as ever */
		piece("ariel-copy 1 delete PPSA00012 /R/mnt/usb7/x\ntotal 9 1\nwhy usb-write: a copy is already open on ");
		piece("/mnt/usb7 (ariel_report 812)\nwhy a second one\nend io 0 usb-write 7 begin: exit 1\n");
		return 1;
	}
	if (!strcmp(sc, "nested")) {    /* "nested <folder>": what it holds, by the folder's name */
		const char *f = argv[argc - 1], *b = strrchr(f, '/') + 1;
		char l[400];
		snprintf(l, sizeof l, "ariel-copy 1 nested - %s\n", f);
		piece(l);
		if (!strcmp(b, "Held")) {
			piece("end outside holds /R/data/homebrew/Held/x\n");
			return 1;
		}
		if (!strcmp(b, "Root")) {
			snprintf(l, sizeof l, "root %s\nend ok 0 0\n", f);
			piece(l);
			return 0;
		}
		if (!strcmp(b, "Many")) {
			for (unsigned k = 0; k < 64; k++) {     /* a name past the kept ones is no kept one's */
				snprintf(l, sizeof l, k == 40 ? "nested - %s/g%u\nname Late\n" : "nested - %s/g%u\n", f, k);
				if (write(1, l, strlen(l)) < 0)
					return 9;
			}
			piece("end ok 64 70\n");
			return 0;
		}
		if (!strcmp(b, "Slow"))
			usleep(600000);
		snprintf(l, sizeof l, "nested PPSA10001 %s/a\nname Harbour Lights\nnested - %s/b/Other Game\nend ok 2 2\n", f, f);
		piece(l);
		return 0;
	}
	if (!strcmp(sc, "slow")) {
		usleep(400000);
		piece("ariel-copy 1 copy PPSA00007 /R/x\nend ok 0 0\n");
		return 0;
	}
	return 2;
}

/* ---- the test ---- */

static int fails;
static char self[4096];
static const char *run_root = "/R";   /* the --root run() passes */

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* A run of scenario sc to its end (at most limit_ms): the progress values seen, in order, into prog (n of them), the
 * state words joined into states, the slowest turn. cancel_at_progress: copy_cancel after the first progress. true:
 * ended. */
struct seen {
	unsigned long long prog[64];
	unsigned n;
	char states[128];
	char files[256];
	double slowest_ms;
	unsigned evs;
	pid_t pid;
};
static bool run(struct copy_run *r, const char *sc, enum copy_op op, const char *folder, const char *target, unsigned ctl,
                bool cancel_at_progress, double limit_ms, struct seen *s, const char *args)
{
	memset(s, 0, sizeof *s);
	setenv("COPY_FAKE", sc, 1);
	if (args)
		setenv("COPY_FAKE_ARGS", args, 1);
	else
		unsetenv("COPY_FAKE_ARGS");
	char err[256];
	if (copy_start(r, self, run_root, op, folder, target, ctl, err, sizeof err)) {
		printf("        copy_start: %s\n", err);
		return false;
	}
	s->pid = r->pid;
	const double t0 = now_ms();
	while (now_ms() - t0 < limit_ms) {
		const double a = now_ms();
		const unsigned ev = copy_poll(r);
		const double d = now_ms() - a;
		s->slowest_ms = d > s->slowest_ms ? d : s->slowest_ms;
		s->evs |= ev;
		if (ev & COPY_EV_STATE)
			snprintf(s->states + strlen(s->states), sizeof s->states - strlen(s->states), "%s ", r->state);
		if ((ev & COPY_EV_PROGRESS) && s->n < 64) {
			s->prog[s->n++] = r->done;
			snprintf(s->files + strlen(s->files), sizeof s->files - strlen(s->files), "%s|", r->file);
			if (cancel_at_progress)
				copy_cancel(r);
		}
		if (ev & COPY_EV_END)
			return true;
		usleep(1000);
	}
	return false;
}

static bool gone(pid_t pid)
{
	char p[64];
	struct stat st;
	snprintf(p, sizeof p, "/proc/%d", (int)pid);
	if (!stat(p, &st))              /* alive, or a zombie (looked at first: waitpid would reap it) */
		return false;
	errno = 0;
	return waitpid(pid, NULL, WNOHANG) < 0 && errno == ECHILD;
}

/* After a control that leaves the helper: it is killed and reaped here. */
static void cleanup(struct copy_run *r)
{
	if (r->pid > 0 && !r->reaped) {
		kill(r->pid, SIGKILL);
		waitpid(r->pid, NULL, 0);
	}
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
}

/* ---- the checks: each a predicate of ctl (0: the check; its control's COPY_CTL_* feeds the defect into it) ---- */

static char args_path[64];

static bool read_args(char *a, size_t n)
{
	a[0] = 0;
	FILE *f = fopen(args_path, "r");
	if (!f)
		return false;
	if (!fgets(a, (int)n, f))
		a[0] = 0;
	fclose(f);
	return true;
}

/* 1. ok: every line kind taken (a source and a file holding spaces), the progress values in order, "end ok 300 3";
 * no zombie after it */
static bool c_ok(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "ok", COPY_OP_COPY, "/games/A B", "console", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "states \"%s\", progress %u values, files \"%s\", end %s %s, source \"%s\"", s.states, s.n, s.files,
	         r.status, r.detail, r.source);
	const bool ok = e && r.version == 1 && !strcmp(r.id, "PPSA00001") && !strcmp(r.source, "/R/mnt/usb0/homebrew/Some Game") &&
	                r.total == 300 && r.files == 3 && r.done == 300 && s.n == 3 && s.prog[0] == 100 && s.prog[1] == 200 &&
	                s.prog[2] == 300 && !strcmp(s.files, "data/a b.bin|data/c.bin|-|") &&
	                !strcmp(s.states, "copying syncing swapping ") && !strcmp(r.status, "ok") && !strcmp(r.detail, "300 3") &&
	                gone(s.pid);
	cleanup(&r);
	return ok;
}

/* 1b. lines of other kinds ignored, a kind's word only with its space: "hello there", "totally 5 5", "stated x",
 * "ending ok" change nothing */
static bool c_unknown(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	copy_init(&r);
	r.ctl = ctl;
	static const char lines[] = "ariel-copy 1 copy PPSA00001 /R/x\nhello there\ntotally 5 5\nstated x\nending ok\n";
	const unsigned ev = copy_feed(&r, lines, sizeof lines - 1);
	snprintf(why, n, "events 0x%x, state \"%s\", total %llu, end %d \"%s\"", ev, r.state, r.total, r.end_line, r.status);
	return ev == COPY_EV_HEAD && !r.state[0] && !r.total && !r.end_line;
}

/* 2. an error end: its status and detail */
static bool c_error(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "error", COPY_OP_MOVE, "/R/user/app/PPSA00002", "usb1", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "%s \"%s\"", r.status, r.detail);
	const bool ok = e && !strcmp(r.status, "no-space") && !strcmp(r.detail, "100 50") && r.total == 100;
	cleanup(&r);
	return ok;
}

/* 3. an exit (3) with no end line: "lost", "exit 3", the progress kept */
static bool c_noend(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "noend", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "%s \"%s\" (progress %llu of %llu)", r.status, r.detail, r.done, r.total);
	const bool ok = e && !strcmp(r.status, "lost") && !strcmp(r.detail, "exit 3") && r.done == 5;
	cleanup(&r);
	return ok;
}

/* 4. version 2: "protocol", "version 2", SIGTERM sent, reaped (signal 15), none of its later lines taken */
static bool c_badver(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "badver", COPY_OP_COPY, "/x", "console", ctl, false, 1500, &s, NULL);
	snprintf(why, n, "%s \"%s\", SIGTERM %d, %s, %u progress taken", r.status, r.detail, r.term,
	         WIFSIGNALED(r.wstatus) ? "killed by a signal" : "exited", s.n);
	const bool ok = e && !strcmp(r.status, "protocol") && !strcmp(r.detail, "version 2") && r.term && WIFSIGNALED(r.wstatus) &&
	                WTERMSIG(r.wstatus) == SIGTERM && s.n == 0 && gone(s.pid);
	cleanup(&r);
	return ok;
}

/* 5. no header ("hello"): "protocol", "no header" */
static bool c_noheader(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "noheader", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "%s \"%s\"", r.status, r.detail);
	const bool ok = e && !strcmp(r.status, "protocol") && !strcmp(r.detail, "no header");
	cleanup(&r);
	return ok;
}

/* 6. a cancel after the first progress: SIGTERM reaches the helper, which ends "end cancelled" (exit 1); reaped */
static bool c_cancel(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "cancel", COPY_OP_COPY, "/x", "console", ctl, true, 3000, &s, NULL);
	snprintf(why, n, "ended %d, SIGTERM %d, %s, %u progress lines", e, r.term, r.status, s.n);
	const bool ok = e && r.term && !strcmp(r.status, "cancelled") && WIFEXITED(r.wstatus) && WEXITSTATUS(r.wstatus) == 1 &&
	                s.n >= 1 && s.n < 10 && gone(s.pid);
	cleanup(&r);
	return ok;
}

/* 6b. a cancel after the end sends nothing and says so (-1) */
static bool c_cancel_after(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "error", COPY_OP_MOVE, "/x", "usb1", ctl, false, 3000, &s, NULL);
	const int rc = copy_cancel(&r);
	snprintf(why, n, "ended %d, the cancel after it %d", e, rc);
	cleanup(&r);
	return e && rc == -1;
}

/* 7. a line longer than the buffer (6000 bytes) dropped whole: the states seen "deleting" alone */
static bool c_long(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "long", COPY_OP_DELETE, "/R/user/app/PPSA00006", NULL, ctl, false, 3000, &s, NULL);
	snprintf(why, n, "states \"%.40s\"", s.states);
	cleanup(&r);
	return e && !strcmp(s.states, "deleting ");
}

/* 7b. the last line with no newline taken: "end ok 1 1" */
static bool c_nonl(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "long", COPY_OP_DELETE, "/R/user/app/PPSA00006", NULL, ctl, false, 3000, &s, NULL);
	snprintf(why, n, "%s \"%s\"", r.status, r.detail);
	cleanup(&r);
	return e && !strcmp(r.status, "ok") && !strcmp(r.detail, "1 1");
}

/* 8. no zombie: a run ends, and after it /proc/<pid> is gone and waitpid says ECHILD */
static bool c_zombie(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "error", COPY_OP_MOVE, "/x", "usb1", ctl, false, 1000, &s, NULL);
	usleep(100000);
	const bool g = gone(s.pid);
	snprintf(why, n, "ended %d, gone %d", e, g);
	cleanup(&r);
	return e && g;
}

/* 9. never blocking: a helper silent for 400 ms, every turn under 5 ms */
static bool c_nonblock(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "slow", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "the slowest turn %.2f ms, ended %s", s.slowest_ms, r.status);
	cleanup(&r);
	return e && s.slowest_ms < 5.0 && !strcmp(r.status, "ok");
}

/* 10. a program that cannot run: refused at the start, nothing started */
static bool c_cannot(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256] = "";
	const int rc = copy_start(&r, "/nonexistent/ariel_copy", "/R", COPY_OP_COPY, "/x", "console", ctl, err, sizeof err);
	snprintf(why, n, "copy_start %d (%s), at %d", rc, err, r.at);
	const bool ok = rc == -1 && r.at == COPY_IDLE && r.pid == -1;
	if (!ok) {              /* the control started a child that fails its exec: reaped here */
		struct seen s;
		memset(&s, 0, sizeof s);
		for (unsigned k = 0; k < 2000 && !(copy_poll(&r) & COPY_EV_END); k++)
			usleep(1000);
		cleanup(&r);
	}
	return ok;
}

/* 11. the --root: copy_root_of gives the library's root (trailing '/' dropped, "/" kept, "" without the default
 * library), and the helper's command line carries it (a move: root, op, folder, target; a delete: no target) */
static bool c_root(unsigned ctl, char *why, size_t n)
{
	char a[64], b[64], c[64], d[512], d2[512];
	copy_root_of("/home/u/ariel-lab/root/", true, a, sizeof a);
	copy_root_of("/", true, b, sizeof b);
	copy_root_of("/home/u/ariel-lab/root", false, c, sizeof c);
	static struct copy_run r;
	struct seen s;
	run_root = a;
	const bool e = run(&r, "error", COPY_OP_MOVE, "/home/u/ariel-lab/root/user/app/X B", "usb1", ctl, false, 3000, &s, args_path);
	read_args(d, sizeof d);
	cleanup(&r);
	const bool e2 = run(&r, "error", COPY_OP_DELETE, "/home/u/ariel-lab/root/user/app/X", NULL, ctl, false, 3000, &s, args_path);
	read_args(d2, sizeof d2);
	cleanup(&r);
	run_root = "/R";
	snprintf(why, n, "\"%s\", \"%s\", \"%s\"; the command lines \"%s\" and \"%s\"", a, b, c, d, d2);
	return e && e2 && !strcmp(a, "/home/u/ariel-lab/root") && !strcmp(b, "/") && !c[0] &&
	       !strcmp(d, "--root /home/u/ariel-lab/root move /home/u/ariel-lab/root/user/app/X B usb1") &&
	       !strcmp(d2, "--root /home/u/ariel-lab/root delete /home/u/ariel-lab/root/user/app/X");
}

/* 12. why an answer starts nothing: no storage named, no root, the start's sweep going, a copy going; all right,
 * started. The three parts are one predicate; each control removes one rule. */
static bool c_refusal(unsigned ctl, char *why, size_t n)
{
	struct copy_run idle, busy, sweep;
	copy_init(&idle);
	copy_init(&busy);
	copy_init(&sweep);
	busy.at = sweep.at = COPY_RUNNING;
	busy.op = COPY_OP_MOVE;
	sweep.op = COPY_OP_SWEEP;
	const char *a = copy_refusal(&idle, "/root", false, ctl), *b = copy_refusal(&idle, "", true, ctl),
	           *c = copy_refusal(&busy, "/root", true, ctl), *s = copy_refusal(&sweep, "/root", true, ctl),
	           *d = copy_refusal(&idle, "/root", true, ctl);
	snprintf(why, n, "no target: %s; no root: %s; a copy going: %s; the sweep going: %s; all right: %s", a ? a : "(start)",
	         b ? b : "(start)", c ? c : "(start)", s ? s : "(start)", d ? d : "(start)");
	return a && b && strstr(b, "--games") && c && strstr(c, "one at a time") && s && strstr(s, "sweep") && !d;
}

/* 13. an end's plan: ok reads the library again (empty accepted), a delete's ok closes its own page, no-space,
 * cancelled and the start's sweep neither; the cancel question closes on every end */
static bool c_plan(unsigned ctl, char *why, size_t n)
{
	struct copy_run r;
	copy_init(&r);
	r.op = COPY_OP_COPY;
	snprintf(r.status, sizeof r.status, "ok");
	const struct copy_end_plan ok = copy_end_plan_of(&r, true, ctl);
	r.op = COPY_OP_DELETE;
	const struct copy_end_plan del = copy_end_plan_of(&r, true, ctl), del_other = copy_end_plan_of(&r, false, ctl);
	r.op = COPY_OP_SWEEP;
	const struct copy_end_plan sw = copy_end_plan_of(&r, false, ctl);
	r.op = COPY_OP_COPY;
	snprintf(r.status, sizeof r.status, "no-space");
	const struct copy_end_plan bad = copy_end_plan_of(&r, true, ctl);
	snprintf(r.status, sizeof r.status, "cancelled");
	const struct copy_end_plan can = copy_end_plan_of(&r, true, ctl);
	snprintf(why, n, "ok %d%d%d%d, delete %d%d%d%d, delete elsewhere close %d, sweep %d%d, no-space %d%d%d%d, cancelled "
	         "%d%d%d%d (reload, empty, close page, close question)", ok.reload, ok.accept_empty, ok.close_page,
	         ok.close_question, del.reload, del.accept_empty, del.close_page, del.close_question, del_other.close_page,
	         sw.reload, sw.accept_empty, bad.reload, bad.accept_empty, bad.close_page, bad.close_question, can.reload,
	         can.accept_empty, can.close_page, can.close_question);
	return ok.reload && ok.accept_empty && !ok.close_page && ok.close_question && del.reload && del.close_page &&
	       !del_other.close_page && !sw.reload && !sw.accept_empty && !bad.reload && !bad.accept_empty && !bad.close_page &&
	       bad.close_question && !can.reload && !can.close_page && can.close_question;
}

/* 13b. library_adopt's rule, fed by the plans: an empty read after a copy's ok end is the library now; after any
 * other end, or with no end, the old one is kept; a library with titles is always taken */
static bool c_keep_old(unsigned ctl, char *why, size_t n)
{
	struct copy_run r;
	copy_init(&r);
	r.op = COPY_OP_DELETE;
	snprintf(r.status, sizeof r.status, "ok");
	const struct copy_end_plan ok = copy_end_plan_of(&r, true, 0);
	snprintf(r.status, sizeof r.status, "io");
	const struct copy_end_plan bad = copy_end_plan_of(&r, true, 0);
	const bool k_ok = copy_lib_keep_old(0, ok.accept_empty, ctl), k_bad = copy_lib_keep_old(0, bad.accept_empty, ctl),
	           k_none = copy_lib_keep_old(0, false, ctl), k_full = copy_lib_keep_old(3, false, ctl);
	snprintf(why, n, "keep the old: after ok %d, after io %d, with no end %d, 3 titles %d", k_ok, k_bad, k_none, k_full);
	return !k_ok && k_bad && k_none && !k_full;
}

/* 14. the child holds no fd >= 3 of the launcher's (fd 50 left open here, not close-on-exec) */
/* 14b. the child's signal mask is empty (SIGUSR1 blocked here) */
static bool child_saw(unsigned ctl, char *seen, size_t n)
{
	const int dn = open("/dev/null", O_RDONLY);
	if (dn < 0 || dup2(dn, 50) < 0)
		return false;
	close(dn);
	sigset_t u, old;
	sigemptyset(&u);
	sigaddset(&u, SIGUSR1);
	sigprocmask(SIG_BLOCK, &u, &old);
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "fds", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, args_path);
	sigprocmask(SIG_SETMASK, &old, NULL);
	close(50);
	read_args(seen, n);
	cleanup(&r);
	return e;
}
static bool c_fds(unsigned ctl, char *why, size_t n)
{
	char a[256];
	const bool e = child_saw(ctl, a, sizeof a);
	snprintf(why, n, "the helper saw \"%s\"", a);
	return e && !strncmp(a, "fds [] ", 7);
}
static bool c_mask(unsigned ctl, char *why, size_t n)
{
	char a[256];
	const bool e = child_saw(ctl, a, sizeof a);
	snprintf(why, n, "the helper saw \"%s\"", a);
	return e && strstr(a, " mask 0000000000000000");
}

/* 15. the launcher's exit: SIGTERM first, then the open title's close (1.5 s here), then the wait until the budget's
 * end counted from the SIGTERM: a helper that answers ends by itself ("cancelled"); one that ignores SIGTERM is
 * killed when the budget (COPY_EXIT_BUDGET_MS) has passed since its SIGTERM, not later; both reaped */
static bool c_exit(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256];
	setenv("COPY_FAKE", "cancel", 1);
	unsetenv("COPY_FAKE_ARGS");
	if (copy_start(&r, self, "/R", COPY_OP_COPY, "/x", "console", ctl, err, sizeof err))
		return false;
	for (unsigned k = 0; k < 300 && !(copy_poll(&r) & COPY_EV_PROGRESS); k++)
		usleep(1000);
	const pid_t p1 = r.pid;
	uint64_t d = copy_shutdown_begin(&r, COPY_EXIT_BUDGET_MS);
	const int k1 = copy_shutdown_finish(&r, d, COPY_EXIT_BUDGET_MS);
	char st1[32];
	snprintf(st1, sizeof st1, "%s", r.status);
	const bool g1 = gone(p1);
	setenv("COPY_FAKE", "stubborn", 1);
	if (copy_start(&r, self, "/R", COPY_OP_COPY, "/x", "console", ctl, err, sizeof err))
		return false;
	usleep(50000);
	const pid_t p2 = r.pid;
	const double t0 = now_ms();
	d = copy_shutdown_begin(&r, COPY_EXIT_BUDGET_MS);
	usleep(1500000);                /* the open title closing meanwhile */
	const int k2 = copy_shutdown_finish(&r, d, COPY_EXIT_BUDGET_MS);
	const double took = now_ms() - t0;
	const bool g2 = gone(p2);
	snprintf(why, n, "the answering helper: %d (%s), gone %d; the stubborn one: %d (%s %s) %.0f ms after its SIGTERM (budget "
	         "%d), gone %d", k1, st1, g1, k2, r.status, r.detail, took, COPY_EXIT_BUDGET_MS, g2);
	return k1 == 1 && !strcmp(st1, "cancelled") && g1 && k2 == 2 && !strcmp(r.status, "lost") && !strcmp(r.detail, "signal 9") &&
	       g2 && took >= COPY_EXIT_BUDGET_MS - 10 && took < COPY_EXIT_BUDGET_MS + 300 && copy_shutdown(&r, 10) == 0;
}

/* 16. a header with a 4000-byte source (realpath(3) gives up to PATH_MAX) taken whole */
static bool c_longsrc(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "longsrc", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, NULL);
	snprintf(why, n, "the source %zu bytes, end %s %s", strlen(r.source), r.status, r.detail);
	const bool ok = e && strlen(r.source) == 4000 && !strncmp(r.source, "/R", 2) && !strcmp(r.status, "ok");
	cleanup(&r);
	return ok;
}

/* 17. "ariel-copy 2" alone: "version 2", whatever fields are missing */
static bool c_shortv2(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "shortv2", COPY_OP_COPY, "/x", "console", ctl, false, 1500, &s, NULL);
	snprintf(why, n, "%s \"%s\"", r.status, r.detail);
	const bool ok = e && !strcmp(r.status, "protocol") && !strcmp(r.detail, "version 2");
	cleanup(&r);
	return ok;
}

/* 18. a refused helper that ignores SIGTERM: SIGKILL COPY_REFUSE_KILL_MS later, reaped, the run ended "protocol" */
static bool c_escalate(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	struct seen s;
	const double t0 = now_ms();
	const bool e = run(&r, "badver_stubborn", COPY_OP_COPY, "/x", "console", ctl, false, COPY_REFUSE_KILL_MS + 1500, &s, NULL);
	const double took = now_ms() - t0;
	snprintf(why, n, "ended %d after %.0f ms, %s \"%s\", %s %d", e, took, r.status, r.detail,
	         WIFSIGNALED(r.wstatus) ? "signal" : "exit", WIFSIGNALED(r.wstatus) ? WTERMSIG(r.wstatus) : -1);
	const bool ok = e && !strcmp(r.status, "protocol") && WIFSIGNALED(r.wstatus) && WTERMSIG(r.wstatus) == SIGKILL &&
	                took >= COPY_REFUSE_KILL_MS && gone(s.pid);
	cleanup(&r);
	return ok;
}

/* 19. the header's fields: "ariel-copy1 ..." (no space) is no header; an op over 15 bytes or an id over 63 is "a bad
 * header" (not split into the next field); a right one with spaces in its source taken */
static bool c_header(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	static const char *const lines[4] = {
		"ariel-copy1 copy PPSA00001 /R/x",
		"ariel-copy 1 copyxxxxxxxxxxxxxxx PPSA00001 /R/x",
		"ariel-copy 1 copy PPSA0000112345678901234567890123456789012345678901234567890123456789 /R/x",
		"ariel-copy 1 move PPSA00001 /R/a b c",
	};
	char got[4][64];
	for (unsigned k = 0; k < 4; k++) {
		copy_init(&r);
		r.ctl = ctl;
		copy_line(&r, lines[k]);
		snprintf(got[k], sizeof got[k], "%s/%.20s/%.20s", r.end_line ? r.status : "-", r.detail, r.id);
	}
	copy_init(&r);
	r.ctl = ctl;
	copy_line(&r, lines[3]);
	snprintf(why, n, "\"%s\", \"%s\", \"%s\", \"%s\" (status/detail/id)", got[0], got[1], got[2], got[3]);
	return !strncmp(got[0], "protocol/no header", 18) && !strncmp(got[1], "protocol/a bad header", 21) &&
	       !strncmp(got[2], "protocol/a bad header", 21) && !r.end_line && !strcmp(r.id, "PPSA00001") &&
	       !strcmp(r.source, "/R/a b c");
}

/* 20. a launcher started with stdin and stdout closed (the pipe's ends would be fds 0 and 1): the run still reads the
 * helper's lines, "end ok 300 3" */
static bool c_lowfds(unsigned ctl, char *why, size_t n)
{
	fflush(stdout);
	const int s0 = dup(0), s1 = dup(1);
	close(0);
	close(1);
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "ok", COPY_OP_COPY, "/x", "console", ctl, false, 3000, &s, NULL);
	dup2(s0, 0);
	dup2(s1, 1);
	close(s0);
	close(s1);
	snprintf(why, n, "ended %d, %s \"%s\"", e, r.status, r.detail);
	cleanup(&r);
	return e && !strcmp(r.status, "ok") && !strcmp(r.detail, "300 3");
}

/* 21. the end's toast, one line per status (DESIGN.md "Storage", "The end"; home.html CEND, titleDelete) */
static bool c_toast_text(unsigned ctl, char *why, size_t n)
{
	static const struct {
		enum copy_op op;
		const char *status, *detail, *to, *from, *want;
	} tab[] = {
		{ COPY_OP_COPY, "ok", "300 3", "console storage", "USB drive 1", "Astro Bot copied to console storage" },
		{ COPY_OP_MOVE, "ok", "300 3", "USB drive 1", "console storage", "Astro Bot moved to USB drive 1" },
		{ COPY_OP_DELETE, "ok", "0 0", "the internal SSD", "console storage", "Astro Bot deleted from console storage" },
		{ COPY_OP_COPY, "no-space", "100 50", "console storage", "USB drive 1",
		  "Not enough space on console storage: nothing was copied" },
		{ COPY_OP_MOVE, "no-space", "100 50", "USB drive 1", "console storage",
		  "Not enough space on USB drive 1: nothing was copied" },
		{ COPY_OP_MOVE, "no-space", "4096 0 console", "USB drive 1", "console storage",
		  "Not enough space on console storage: nothing was copied" },
		{ COPY_OP_COPY, "source-gone", "", "console storage", "USB drive 1", "USB drive 1 was removed: the copy stopped" },
		{ COPY_OP_MOVE, "source-gone", "", "USB drive 2", "console storage", "USB drive 2 was removed: the copy stopped" },
		{ COPY_OP_MOVE, "too-large-for-fat32", "data/big.bin", "USB drive 1", "console storage",
		  "USB drive 1 is FAT32: a file is over 4 GB" },
		{ COPY_OP_COPY, "exists", "/R/user/app/PPSA00001", "console storage", "USB drive 1",
		  "Astro Bot is already on console storage" },
		{ COPY_OP_COPY, "cancelled", "", "console storage", "USB drive 1", "Copy cancelled: nothing was kept" },
		{ COPY_OP_COPY, "io", "5 write data/a.bin", "console storage", "USB drive 1",
		  "The copy stopped: a read or write error (io 5)" },
		{ COPY_OP_MOVE, "read-only", "ntfs", "USB drive 1", "console storage",
		  "Astro Bot was not moved: USB drive 1 is read-only" },
		{ COPY_OP_MOVE, "outside", "", "USB drive 1", "console storage",
		  "Astro Bot cannot be moved from its folder" },
		{ COPY_OP_COPY, "outside", "", "the internal SSD", "console storage",
		  "Astro Bot cannot be copied from its folder" },
		{ COPY_OP_MOVE, "not-a-title", "no eboot.bin", "USB drive 1", "console storage",
		  "Astro Bot was not moved: no title in its folder" },
		{ COPY_OP_COPY, "busy", "", "console storage", "USB drive 1",
		  "Astro Bot was not copied: another task is running" },
		{ COPY_OP_COPY, "same-storage", "", "console storage", "console storage",
		  "Astro Bot was not copied: it is already there" },
		{ COPY_OP_COPY, "unsupported", "data/link", "console storage", "USB drive 1",
		  "Astro Bot was not copied: unsupported files inside" },
		{ COPY_OP_MOVE, "nested", "/R/mnt/usb0/A/B", "console storage", "USB drive 1",
		  "Astro Bot was not moved: its folder holds games that are not in the library" },
		{ COPY_OP_MOVE, "scan-root", "/R/mnt/usb0/homebrew", "console storage", "USB drive 1",
		  "Astro Bot was not moved: its folder is also a folder for games" },
		{ COPY_OP_MOVE, "outside", "holds /R/mnt/usb0/A/B", "console storage", "USB drive 1",
		  "Astro Bot was not moved: its folder holds another game or a folder for games" },
		{ COPY_OP_MOVE, "outside", "system /R/mnt/usb0", "console storage", "USB drive 1",
		  "Astro Bot was not moved: its folder is one the console keeps" },
		{ COPY_OP_COPY, "protocol", "version 2", "console storage", "USB drive 1",
		  "Copying Astro Bot did not finish: its helper was not understood" },
		{ COPY_OP_MOVE, "lost", "signal 9", "USB drive 1", "console storage",
		  "Moving Astro Bot did not finish: its helper stopped" },
		{ COPY_OP_COPY, "usage", "unknown option", "console storage", "USB drive 1",
		  "Astro Bot was not copied: an internal error" },
		{ COPY_OP_COPY, "a-later-status", "", "console storage", "USB drive 1",
		  "Copying Astro Bot did not finish: an error (a-later-status)" },
	};
	const size_t nt = sizeof tab / sizeof tab[0];
	unsigned bad = 0;
	why[0] = 0;
	for (size_t k = 0; k < nt; k++) {
		char line[256];
		copy_toast_text(tab[k].op, tab[k].status, tab[k].detail, "Astro Bot", tab[k].to, tab[k].from, line, sizeof line, ctl);
		if (strcmp(line, tab[k].want)) {
			if (!bad)
				snprintf(why, n, "%s: \"%s\", wanted \"%s\"; ", tab[k].status, line, tab[k].want);
			bad++;
		}
	}
	snprintf(why + strlen(why), n - strlen(why), "%u of %zu lines wrong", bad, nt);
	return !bad;
}

/* 21b. a failed or cancelled delete's toast: each status's line, none with a copy's words */
static bool c_toast_delete(unsigned ctl, char *why, size_t n)
{
	static const struct { const char *status, *detail, *from, *want; } tab[] = {
		{ "outside", "", "console storage", "Astro Bot was not deleted: its folder is outside the game folders" },
		{ "not-a-title", "no eboot.bin", "console storage", "Astro Bot was not deleted: its folder is missing or not a title" },
		{ "busy", "", "console storage", "Astro Bot was not deleted: another task is still running" },
		{ "outside", "holds /data/homebrew/PPSA00001/other", "console storage",
		  "Astro Bot was not deleted: its folder holds another game or a folder for games" },
		{ "outside", "system /data/homebrew", "console storage",
		  "Astro Bot was not deleted: its folder is one the console keeps" },
		{ "nested", "/mnt/usb0/MyGames/B", "USB drive 1", "Astro Bot was not deleted: the games in its folder changed" },
		{ "scan-root", "/mnt/usb0/homebrew", "USB drive 1",
		  "Astro Bot was not deleted: its folder is also a folder for games" },
		{ "unsupported", "/data/homebrew/PPSA00001/disc", "console storage",
		  "Astro Bot was not deleted: another drive is mounted inside it" },
		{ "cancelled", "", "console storage", "Astro Bot was not deleted: cancelled" },
		{ "read-only", "ntfs3", "USB drive 1", "Astro Bot was not deleted: USB drive 1 is read-only" },
		{ "source-gone", "", "USB drive 1", "Astro Bot was not deleted: USB drive 1 stopped answering" },
		{ "io", "5 remove PPSA00001", "console storage",
		  "Deleting Astro Bot did not finish: a read or write error (io 5)" },
		{ "lost", "signal 9", "console storage", "Deleting Astro Bot did not finish: its helper stopped" },
		{ "protocol", "version 2", "console storage", "Deleting Astro Bot did not finish: its helper was not understood" },
		{ "usage", "unknown option", "console storage", "Deleting Astro Bot did not finish: usage" },
	};
	const size_t nt = sizeof tab / sizeof tab[0];
	unsigned bad = 0;
	why[0] = 0;
	for (size_t k = 0; k < nt; k++) {
		char line[256];
		copy_toast_text(COPY_OP_DELETE, tab[k].status, tab[k].detail, "Astro Bot", "console storage", tab[k].from, line,
		                sizeof line, ctl);
		if (strcmp(line, tab[k].want) || strcasestr(line, "copy")) {
			if (!bad)
				snprintf(why, n, "%s: \"%s\", wanted \"%s\"; ", tab[k].status, line, tab[k].want);
			bad++;
		}
	}
	snprintf(why + strlen(why), n - strlen(why), "%u of %zu lines wrong", bad, nt);
	return !bad;
}

/* 22. the end's toast once a run, on the end's turn; none for the start's sweep. A run polled as launcher.c copy_turn
 * polls it (copy_poll while running, 0 once over, copy_end_toast every turn), then 30 more turns: the toasts counted. */
static unsigned toasts_of(const char *sc, enum copy_op op, const char *folder, const char *target, unsigned ctl,
                          char *last, size_t n)
{
	static struct copy_run r;
	setenv("COPY_FAKE", sc, 1);
	unsetenv("COPY_FAKE_ARGS");
	char err[256];
	last[0] = 0;
	if (copy_start(&r, self, run_root, op, folder, target, 0, err, sizeof err)) {
		snprintf(last, n, "not started: %s", err);
		return 99;
	}
	unsigned count = 0, after = 0;
	const double t0 = now_ms();
	while (now_ms() - t0 < 3000 && after < 30) {
		const unsigned ev = r.at == COPY_RUNNING ? copy_poll(&r) : 0;
		char line[256];
		if (copy_end_toast(&r, ev, "Astro Bot", "console storage", "USB drive 1", line, sizeof line, ctl)) {
			count++;
			snprintf(last, n, "%s", line);
		}
		if (r.at != COPY_RUNNING)
			after++;
		usleep(1000);
	}
	cleanup(&r);
	return count;
}
static bool c_toast_once(unsigned ctl, char *why, size_t n)
{
	char a[256], b[256];
	const unsigned ok = toasts_of("ok", COPY_OP_COPY, "/games/A B", "console", ctl, a, sizeof a),
	               sw = toasts_of("sweep", COPY_OP_SWEEP, NULL, NULL, ctl, b, sizeof b);
	snprintf(why, n, "a copy's run: %u toasts (the last \"%s\"); the start's sweep: %u", ok, a, sw);
	return ok == 1 && !strcmp(a, "Astro Bot copied to console storage") && sw == 0;
}

/* 23. a refused answer's toast (launcher.c copy_begin: copy_refusal_of, then copy_refusal_toast) */
static bool c_refuse_toast(unsigned ctl, char *why, size_t n)
{
	struct copy_run idle, busy, sweep;
	copy_init(&idle);
	copy_init(&busy);
	copy_init(&sweep);
	busy.at = sweep.at = COPY_RUNNING;
	busy.op = COPY_OP_COPY;
	sweep.op = COPY_OP_SWEEP;
	char t[4][256], d[256];
	const enum copy_refuse c[4] = { copy_refusal_of(&idle, "/root", false, 0), copy_refusal_of(&idle, "", true, 0),
		                        copy_refusal_of(&sweep, "/root", true, 0), copy_refusal_of(&busy, "/root", true, 0) };
	bool shown[4];
	for (unsigned k = 0; k < 4; k++)
		shown[k] = copy_refusal_toast(c[k], "Astro Bot", COPY_OP_COPY, t[k], sizeof t[k], ctl);
	const enum copy_refuse none = copy_refusal_of(&idle, "/root", true, 0);
	const bool dn = copy_refusal_toast(none, "Astro Bot", COPY_OP_COPY, d, sizeof d, ctl);
	snprintf(why, n, "no storage %d \"%s\"; no root %d \"%s\"; the sweep %d \"%s\"; busy %d \"%s\"; a start %d", shown[0],
	         t[0], shown[1], t[1], shown[2], t[2], shown[3], t[3], dn);
	return c[0] == COPY_REFUSE_TARGET && c[1] == COPY_REFUSE_ROOT && c[2] == COPY_REFUSE_SWEEP && c[3] == COPY_REFUSE_BUSY &&
	       shown[0] && shown[1] && shown[2] && shown[3] && !strcmp(t[0], "That storage is not there any more") &&
	       !strcmp(t[1], "This library has no console storage to copy to") &&
	       !strcmp(t[2], "An interrupted copy is being cleared: try again in a moment") &&
	       !strcmp(t[3], "Astro Bot is copying: one copy at a time") && none == COPY_REFUSE_NONE && !dn && !d[0];
}

/* ---- the pause while a title plays (3A): ctl is the pause's own control word (COPY_PCTL_*) ---- */

/* The process's state letter (/proc/<pid>/stat's third field; '?' when it cannot be read). */
static char proc_state(pid_t pid)
{
	char p[64], b[512];
	snprintf(p, sizeof p, "/proc/%d/stat", (int)pid);
	FILE *f = fopen(p, "r");
	if (!f)
		return '?';
	const size_t k = fread(b, 1, sizeof b - 1, f);
	fclose(f);
	b[k] = 0;
	const char *e = strrchr(b, ')');
	return e && e[1] == ' ' && e[2] ? e[2] : '?';
}
/* Waits up to ms for pid's state to be (want) or not be (!want) 'T'. The state seen. */
static char wait_state(pid_t pid, bool want, double ms)
{
	const double t0 = now_ms();
	char c = proc_state(pid);
	while (((c == 'T') != want) && now_ms() - t0 < ms) {
		usleep(2000);
		c = proc_state(pid);
	}
	return c;
}
/* A helper left by a control: resumed and killed, reaped. */
static void pause_cleanup(struct copy_run *r)
{
	if (r->pid > 0 && !r->reaped) {
		kill(r->pid, SIGCONT);
		kill(r->pid, SIGKILL);
		waitpid(r->pid, NULL, 0);
		r->reaped = true;
	}
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
}

/* 24. the fake stops at a title's start and resumes at its end; while stopped nothing is read and nothing ends */
static bool c_pause_real(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256];
	setenv("COPY_FAKE", "cancel", 1);
	unsetenv("COPY_FAKE_ARGS");
	if (copy_start(&r, self, "/R", COPY_OP_COPY, "/x", "console", 0, err, sizeof err))
		return false;
	r.pctl = ctl;
	unsigned k = 0;
	for (; k < 1000 && !(copy_poll(&r) & COPY_EV_PROGRESS); k++)
		usleep(1000);
	const enum copy_pause_do d1 = copy_pause(&r, COPY_PEV_SPAWN, true);
	const char st1 = wait_state(r.pid, true, 300);
	for (k = 0; k < 20; k++) {      /* what it wrote before it stopped, read out */
		copy_poll(&r);
		usleep(2000);
	}
	const unsigned long long done1 = r.done;
	unsigned ev = 0;
	for (k = 0; k < 150; k++) {     /* 300 ms of turns while stopped */
		ev |= copy_poll(&r);
		usleep(2000);
	}
	const bool paused = copy_paused(&r);
	const unsigned long long done_s = r.done;
	const bool silent = !ev && r.done == done1 && r.at == COPY_RUNNING && !r.end_line && paused;
	const enum copy_pause_do d2 = copy_pause(&r, COPY_PEV_END, false);
	const char st2 = wait_state(r.pid, false, 300);
	unsigned long long done2 = r.done;
	for (k = 0; k < 300 && done2 == done1; k++) {   /* progress again within 600 ms */
		copy_poll(&r);
		done2 = r.done;
		usleep(2000);
	}
	copy_cancel(&r);
	for (k = 0; k < 2000 && !(copy_poll(&r) & COPY_EV_END); k++)
		usleep(1000);
	snprintf(why, n, "at the start %s, state '%c'; stopped 300 ms: events %#x, done %llu -> %llu, paused %d; at the end %s, "
	         "state '%c', done %llu -> %llu; then %s", copy_pause_word[d1], st1, ev, done1, done_s, paused,
	         copy_pause_word[d2], st2, done1, done2, r.status);
	const bool ok = d1 == COPY_PAUSE_STOP && st1 == 'T' && silent && d2 == COPY_PAUSE_CONT && st2 != 'T' && st2 != '?' &&
	                done2 > done1 && r.at == COPY_ENDED && !strcmp(r.status, "cancelled");
	pause_cleanup(&r);
	return ok;
}

/* 25. each title event's decision on a running helper (a stand-in: the plan sends nothing) */
static bool c_pause_events(unsigned ctl, char *why, size_t n)
{
	struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.pid = 99999;
	const enum copy_pause_do spawn = copy_pause_plan(&r, COPY_PEV_SPAWN, false, ctl);
	r.stopped = true;
	const enum copy_pause_do home = copy_pause_plan(&r, COPY_PEV_HOME, true, ctl),
	                         end = copy_pause_plan(&r, COPY_PEV_END, false, ctl),
	                         failed = copy_pause_plan(&r, COPY_PEV_SPAWN_FAILED, false, ctl),
	                         again = copy_pause_plan(&r, COPY_PEV_SPAWN, true, ctl);
	r.stopped = false;
	const enum copy_pause_do run_open = copy_pause_plan(&r, COPY_PEV_RUN_START, true, ctl),
	                         run_none = copy_pause_plan(&r, COPY_PEV_RUN_START, false, ctl),
	                         end_running = copy_pause_plan(&r, COPY_PEV_END, false, ctl);
	r.term = true;
	const enum copy_pause_do ending = copy_pause_plan(&r, COPY_PEV_SPAWN, true, ctl);
	snprintf(why, n, "spawn %s, Home %s, end %s, failed spawn %s, spawn while stopped %s, a run started with a title %s / "
	         "none %s, an end with it running %s, spawn with SIGTERM sent %s", copy_pause_word[spawn], copy_pause_word[home],
	         copy_pause_word[end], copy_pause_word[failed], copy_pause_word[again], copy_pause_word[run_open],
	         copy_pause_word[run_none], copy_pause_word[end_running], copy_pause_word[ending]);
	return spawn == COPY_PAUSE_STOP && home == COPY_PAUSE_NONE && end == COPY_PAUSE_CONT && failed == COPY_PAUSE_CONT &&
	       again == COPY_PAUSE_NONE && run_open == COPY_PAUSE_STOP && run_none == COPY_PAUSE_NONE &&
	       end_running == COPY_PAUSE_NONE && ending == COPY_PAUSE_NONE;
}

/* 26. no signal to a helper never started, nor to one reaped (its pid may be another process's) */
static bool c_pause_reaped(unsigned ctl, char *why, size_t n)
{
	struct copy_run idle;
	copy_init(&idle);
	static struct copy_run r;
	struct seen s;
	const bool e = run(&r, "ok", COPY_OP_COPY, "/x", "console", 0, false, 3000, &s, NULL);
	unsigned plans = 0, sent = 0;
	for (int ev = 0; ev < COPY_PEV_N; ev++)
		for (int st = 0; st < 2; st++) {
			idle.stopped = r.stopped = st;
			plans += copy_pause_plan(&idle, (enum copy_pause_ev)ev, true, ctl) != COPY_PAUSE_NONE;
			plans += copy_pause_plan(&r, (enum copy_pause_ev)ev, true, ctl) != COPY_PAUSE_NONE;
			plans += copy_pause_plan(&r, (enum copy_pause_ev)ev, false, ctl) != COPY_PAUSE_NONE;
			if (!ctl)       /* applied only when the plan is the launcher's (the control's would signal a stranger) */
				sent += (copy_pause(&idle, (enum copy_pause_ev)ev, true) != COPY_PAUSE_NONE) +
				        (copy_pause(&r, (enum copy_pause_ev)ev, false) != COPY_PAUSE_NONE);
		}
	snprintf(why, n, "the run ended %d, reaped %d, pid %d; plans with a signal %u, signals sent %u", e, r.reaped, (int)s.pid,
	         plans, sent);
	cleanup(&r);
	return e && r.reaped && !plans && !sent;
}

/* 27. the launcher's exit with the helper stopped by a title: SIGTERM and SIGCONT, it ends by itself inside the budget */
static bool c_pause_exit(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256];
	setenv("COPY_FAKE", "cancel", 1);
	unsetenv("COPY_FAKE_ARGS");
	if (copy_start(&r, self, "/R", COPY_OP_COPY, "/x", "console", 0, err, sizeof err))
		return false;
	r.pctl = ctl;
	for (unsigned k = 0; k < 1000 && !(copy_poll(&r) & COPY_EV_PROGRESS); k++)
		usleep(1000);
	const pid_t pid = r.pid;
	const enum copy_pause_do d = copy_pause(&r, COPY_PEV_SPAWN, true);
	const char st = wait_state(pid, true, 300);
	const double t0 = now_ms();
	const uint64_t dl = copy_shutdown_begin(&r, COPY_EXIT_BUDGET_MS);
	const int k = copy_shutdown_finish(&r, dl, COPY_EXIT_BUDGET_MS);
	const double took = now_ms() - t0;
	const bool g = gone(pid);
	snprintf(why, n, "%s, state '%c'; the exit: %d (%s %s) %.0f ms after its SIGTERM (budget %d), gone %d",
	         copy_pause_word[d], st, k, r.status, r.detail, took, COPY_EXIT_BUDGET_MS, g);
	const bool ok = d == COPY_PAUSE_STOP && st == 'T' && k == 1 && !strcmp(r.status, "cancelled") && g &&
	                took < COPY_EXIT_BUDGET_MS / 2;
	pause_cleanup(&r);
	return ok;
}

/* 28. Play of a title whose folder is going: refused only for a delete of it or its move at "deleting" */
static bool c_play_refused(unsigned ctl, char *why, size_t n)
{
	static const char A[] = "/R/user/app/PPSA00001", B[] = "/R/user/app/PPSA00002";
	struct copy_run r;
	char t[256], del_line[256] = "", mv_line[256] = "";
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.pid = 99999;
	r.op = COPY_OP_DELETE;
	const bool del = copy_play_refused(&r, A, A, "Astro Bot", del_line, sizeof del_line, ctl),
	           del_other = copy_play_refused(&r, A, B, "Sample", t, sizeof t, ctl);
	r.op = COPY_OP_MOVE;
	unsigned lets = 0;
	static const char *const before[] = { "", "copying", "syncing", "swapping" };
	for (unsigned k = 0; k < 4; k++) {
		snprintf(r.state, sizeof r.state, "%s", before[k]);
		lets += !copy_play_refused(&r, A, A, "Astro Bot", t, sizeof t, ctl);
	}
	snprintf(r.state, sizeof r.state, "closing");
	const bool mv_close = copy_play_refused(&r, A, A, "Astro Bot", t, sizeof t, ctl);
	snprintf(r.state, sizeof r.state, "deleting");
	const bool mv = mv_close && copy_play_refused(&r, A, A, "Astro Bot", mv_line, sizeof mv_line, ctl),
	           mv_other = copy_play_refused(&r, A, B, "Sample", t, sizeof t, ctl);
	r.op = COPY_OP_COPY;
	const bool cp = copy_play_refused(&r, A, A, "Astro Bot", t, sizeof t, ctl);
	r.op = COPY_OP_DELETE;
	r.at = COPY_ENDED;
	const bool ended = copy_play_refused(&r, A, A, "Astro Bot", t, sizeof t, ctl);
	r.at = COPY_RUNNING;
	r.op = COPY_OP_SWEEP;
	const bool sw = copy_play_refused(&r, "-", "-", "x", t, sizeof t, ctl);
	snprintf(why, n, "a delete of it %d (\"%s\"), of another %d; a move of it before deleting: %u of 4 play; at deleting %d "
	         "(\"%s\"), another title %d; a copy %d; an ended delete %d; the sweep %d", del, del_line, del_other, lets, mv,
	         mv_line, mv_other, cp, ended, sw);
	return del && !strcmp(del_line, "Astro Bot is being deleted") && !del_other && lets == 4 && mv &&
	       !strcmp(mv_line, "Astro Bot is being deleted") && !mv_other && !cp && !ended && !sw;
}

/* ---- the write window, the wait and the log: ctl is COPY_WCTL_* ---- */

/* 61. a delete's count (ariel_copy's "removed"): read as it comes, never back nor past its files; a line with no count
 * ignored; the bytes of "total" untouched; "closing" seen before the end */
static bool c_removed(unsigned ctl, char *why, size_t n)
{
	struct copy_run r;
	char err[256];
	setenv("COPY_FAKE", "delete", 1);
	if (copy_start(&r, self, "/R", COPY_OP_DELETE, "/R/x", NULL, 0, err, sizeof err)) {
		snprintf(why, n, "start: %s", err);
		return false;
	}
	r.wctl = ctl;
	unsigned long long was = 0;
	bool back = false, closing = false;
	unsigned ev = 0;
	for (unsigned k = 0; k < 4000 && !(ev & COPY_EV_END); k++) {
		ev = copy_poll(&r);
		back |= r.gone < was;
		was = r.gone;
		closing |= r.at == COPY_RUNNING && !strcmp(r.state, "closing") && r.gone == 721;
		usleep(500);
	}
	snprintf(why, n, "gone %llu of %llu, back %d, seen closing at the total %d, total %llu bytes, end %s", r.gone, r.gone_of, back,
	         closing, r.total, r.status);
	return r.removing && r.gone == 721 && r.gone_of == 721 && !back && closing && r.total == 900 && r.counted && !strcmp(r.status, "ok");
}

/* 62. a delete's hold: its page stands COPY_HOLD_MS after an ok end, and gives way at once to a press, the page left or
 * the stop; none for another end, another run, or with the page elsewhere */
static bool c_hold(unsigned ctl, char *why, size_t n)
{
	const uint64_t T = 5000000000ull, ms = 1000000ull;
	struct copy_run r;
	struct copy_hold h = { 0 };
	copy_init(&r);
	r.at = COPY_ENDED;
	r.op = COPY_OP_DELETE;
	snprintf(r.status, sizeof r.status, "ok");
	const bool on = copy_hold_start(&h, &r, true, T, ctl), stands = on && !copy_hold_over(&h, true, false, T + 999 * ms, ctl),
	           ends = copy_hold_over(&h, true, false, T + 1000 * ms, ctl), left = copy_hold_over(&h, false, false, T + ms, ctl),
	           stop = copy_hold_over(&h, true, true, T + ms, ctl);
	h.over = true;
	const bool press = copy_hold_over(&h, true, false, T + ms, ctl);
	unsigned none = !copy_hold_start(&h, &r, false, T, ctl);
	r.op = COPY_OP_MOVE;
	none += !copy_hold_start(&h, &r, true, T, ctl);
	r.op = COPY_OP_DELETE;
	snprintf(r.status, sizeof r.status, "io");
	none += !copy_hold_start(&h, &r, true, T, ctl);
	snprintf(why, n, "held %d, stands at 999 ms %d, over at 1 s %d, at once: the page left %d, the stop %d, a press %d; none for 3 others: %u",
	         on, stands, ends, left, stop, press, none);
	return on && stands && ends && left && stop && press && none == 3;
}

/* 63. a run that removes takes no Cancel: a delete, a move from its "deleting" on; a copy and a move before it do */
static bool c_removing(unsigned ctl, char *why, size_t n)
{
	static const struct { enum copy_op op; const char *state; bool removing; } c[] = {
		{ COPY_OP_DELETE, "", true }, { COPY_OP_DELETE, "closing", true }, { COPY_OP_COPY, "copying", false },
		{ COPY_OP_MOVE, "copying", false }, { COPY_OP_MOVE, "swapping", false }, { COPY_OP_MOVE, "deleting", true },
		{ COPY_OP_MOVE, "closing", true },
	};
	unsigned good = 0, sent = 0;
	for (unsigned k = 0; k < sizeof c / sizeof c[0]; k++) {
		struct copy_run r;
		copy_init(&r);
		r.at = COPY_RUNNING;
		r.op = c[k].op;
		r.wctl = ctl;
		r.ctl = COPY_CTL_CANCEL_ANY;    /* no process: a cancel that would be sent answers 0 */
		snprintf(r.state, sizeof r.state, "%s", c[k].state);
		const bool cancel = !copy_user_cancel(&r, 0);
		sent += cancel;
		good += copy_removing(&r) == c[k].removing && cancel == !c[k].removing;
	}
	snprintf(why, n, "%u of 7 as they should be, %u cancels sent (3)", good, sent);
	return good == 7 && sent == 3;
}

static bool c_wait(unsigned ctl, char *why, size_t n)
{
	static const struct { const char *sh; unsigned limit; } rep[3] = {
		{ "sleep 0.2; exit 1", 0 }, { "sleep 0.2; echo saved /x/a.zip 5", 0 }, { "trap '' TERM; while :; do sleep 0.05; done", 200 },
	};
	bool good = true;
	why[0] = 0;
	for (unsigned k = 0; k < 3; k++) {
		static struct report_run r;
		const char *argv[] = { "/bin/sh", "-c", rep[k].sh, NULL };
		char err[256];
		report_init(&r);
		if (report_start(&r, argv, 1, 0, err, sizeof err)) {
			snprintf(why, n, "report_start: %s", err);
			return false;
		}
		if (rep[k].limit)
			r.timeout_ms = r.timeout_kill_ms = rep[k].limit;
		struct copy_ask a = { .on = true, .op = COPY_OP_DELETE };
		unsigned held = 0;
		bool started = false, over = false;
		const double t0 = now_ms();
		while (!started && now_ms() - t0 < 3000) {      /* launcher.c's turn: the report's, then the wait's */
			over = over || report_poll(&r, NULL, NULL);
			started = copy_wait_turn(&a, &(struct copy_wait_now){ .report = r.at == REPORT_RUNNING }, ctl) == COPY_WAIT_START;
			held += !started;
			usleep(2000);
		}
		const double ms = now_ms() - t0;
		good &= started && over && held > 10 && ms < 2000 &&
		        copy_wait_turn(&a, &(struct copy_wait_now){ .run = true }, ctl) == COPY_HOLD_RUN;
		a.on = false;
		good &= copy_wait_turn(&a, &(struct copy_wait_now){ .run = false }, ctl) == COPY_WAIT_NONE;
		snprintf(why + strlen(why), n - strlen(why), "report %u: held %u turns, started %d after its end %d (%s); ", k, held,
		         started, over, report_at_word[r.at]);
		if (!over) {
			kill(r.pid, SIGKILL);
			waitpid(r.pid, NULL, 0);
			close(r.fd);
		}
	}
	return good;
}

static bool c_recheck(unsigned ctl, char *why, size_t n)
{
	static const struct copy_place at = { 5, 9, 0, "/g/A" }, mnt = { 7, 9, 0, "/g/A" }, none_at = { 0, 0, 0, "" }, path = { 5, 9, 0, "/g/B" },
	                               ino = { 5, 8, 0, "/g/A" };
	static struct copy_ask d = { .op = COPY_OP_DELETE }, m = { .op = COPY_OP_MOVE, .target = "usb1", .dst_mnt = 6 };
	d.at = m.at = at;
	const enum copy_wait_lost same = copy_wait_check(&d, true, &at, 0, ctl), same2 = copy_wait_check(&m, true, &at, 6, ctl);
	const enum copy_wait_lost bad[7] = { copy_wait_check(&d, false, &at, 0, ctl), copy_wait_check(&d, true, &mnt, 0, ctl),
		                             copy_wait_check(&d, true, &none_at, 0, ctl), copy_wait_check(&m, true, &at, 9, ctl),
		                             copy_wait_check(&m, true, &at, 0, ctl), copy_wait_check(&d, true, &path, 0, ctl),
		                             copy_wait_check(&d, true, &ino, 0, ctl) };
	char a[256], b[256];
	copy_wait_lost_text(bad[0], COPY_OP_DELETE, "Astro Bot", "", a, sizeof a);
	copy_wait_lost_text(bad[3], COPY_OP_MOVE, "Astro Bot", "USB drive 2", b, sizeof b);
	const uint64_t t1 = copy_mount_of("/tmp"), t2 = copy_mount_of("/tmp/."), pr = copy_mount_of("/proc"),
	               no = copy_mount_of("/tmp/copy_run_test.none/x"), tg = copy_target_mount("/", "usb8"),
	               none = copy_target_mount("/", "");
	snprintf(why, n, "the same %d %d; not listed %d, moved %d, gone %d, elsewhere %d, another inode %d; the target changed %d, gone %d; "
	         "\"%s\"; \"%s\"; mounts /tmp %d, /proc another %d, a missing path %d, a missing drive %d", same, same2, bad[0], bad[1],
	         bad[2], bad[5], bad[6], bad[3], bad[4], a, b, t1 && t1 == t2, pr && pr != t1, (int)no, (int)tg);
	return same == COPY_WAIT_SAME && same2 == COPY_WAIT_SAME && bad[0] == COPY_WAIT_TITLE && bad[1] == COPY_WAIT_TITLE &&
	       bad[2] == COPY_WAIT_TITLE && bad[3] == COPY_WAIT_TARGET && bad[4] == COPY_WAIT_TARGET && bad[5] == COPY_WAIT_TITLE &&
	       bad[6] == COPY_WAIT_TITLE &&
	       !strcmp(a, "Astro Bot was not deleted: it was removed or changed") &&
	       !strcmp(b, "Astro Bot was not moved: USB drive 2 was removed or changed") && t1 && t1 == t2 && pr && pr != t1 && !no &&
	       !tg && !none;
}

/* A run ended "io <detail>", its helper saying said: its toast. */
static void ended(struct copy_run *r, enum copy_op op, const char *detail, const char *said, unsigned ctl)
{
	copy_init(r);
	r->at = COPY_ENDED;
	r->op = op;
	r->wctl = ctl;
	snprintf(r->status, sizeof r->status, "io");
	snprintf(r->detail, sizeof r->detail, "%s", detail);
	snprintf(r->why, sizeof r->why, "%s", said);
}
struct win_case { enum copy_op op; const char *detail, *said, *to, *from, *want; };
static unsigned win_wrong(const struct win_case *t, size_t nt, unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	unsigned bad = 0;
	why[0] = 0;
	for (size_t k = 0; k < nt; k++) {
		char line[200];
		ended(&r, t[k].op, t[k].detail, t[k].said, ctl);
		copy_end_toast(&r, COPY_EV_END, "Astro Bot", t[k].to, t[k].from, line, sizeof line, 0);
		if (strcmp(line, t[k].want) && !bad++)
			snprintf(why, n, "\"%s\", wanted \"%s\"; ", line, t[k].want);
	}
	snprintf(why + strlen(why), n - strlen(why), "%u of %zu lines wrong", bad, nt);
	return bad;
}

#define BUSY_SAID "usb-write: a copy is already open on /mnt/usb7 (ariel_report 812)"
#define BLOCKED_SAID "ext1-write: an earlier end failed (/run/ariel/ext1-write.blocked): reboot before another copy"
#define UNCLEAN_SAID "ext1-write: /dev/nvme0n1p3 has a log to replay (log_root bytes 00c0020200000000 at 0x10060): " \
	"Bazzite was not shut down cleanly; boot Bazzite once, then copy"
static bool c_begin(unsigned ctl, char *why, size_t n)
{
	static const struct win_case tab[] = {
		{ COPY_OP_DELETE, "0 usb-write 7 begin: exit 1", BUSY_SAID, "", "USB drive 8",
		  "Astro Bot was not deleted: another write is in progress, try again in a moment" },
		{ COPY_OP_COPY, "0 usb-write 0 begin: exit 1", "usb-write: a copy is being opened (/run/ariel/usb-write)",
		  "USB drive 1", "console storage", "Astro Bot was not copied: another write is in progress, try again in a moment" },
		{ COPY_OP_DELETE, "0 usb-write 3 begin: exit 1",
		  "usb-write: /mnt/usb3 (sdc1) is marked dirty: check the drive on a PC first", "", "USB drive 4",
		  "Astro Bot was not deleted: the drive is marked damaged, check it on a PC" },
		{ COPY_OP_MOVE, "0 usb-write 0 begin: exit 1", "usb-write: /mnt/usb0: the remount read-write failed", "USB drive 1",
		  "console storage", "Astro Bot was not moved: the drive could not be opened for writing" },
		{ COPY_OP_DELETE, "0 usb-write 0 begin: exit 127", "", "", "USB drive 1",
		  "Astro Bot was not deleted: the drive could not be opened for writing" },
		{ COPY_OP_DELETE, "0 ext1-write begin: exit 1", BLOCKED_SAID, "", "the internal SSD",
		  "Astro Bot was not deleted: the internal SSD is locked, restart the console" },
		{ COPY_OP_DELETE, "0 ext1-write begin: exit 1", UNCLEAN_SAID, "", "the internal SSD",
		  "Astro Bot not deleted: start Bazzite and shut it down" },
		{ COPY_OP_COPY, "0 ext1-write begin: exit 1", UNCLEAN_SAID, "the internal SSD", "console storage",
		  "Astro Bot not copied: start Bazzite and shut it down" },
		{ COPY_OP_MOVE, "0 ext1-write begin: exit 1", UNCLEAN_SAID, "the internal SSD", "console storage",
		  "Astro Bot not moved: start Bazzite and shut it down" },
		{ COPY_OP_DELETE, "0 ext1-write begin: exit 1", "ext1-write: umount /mnt/ext1: target is busy", "", "the internal SSD",
		  "Astro Bot was not deleted: the drive could not be opened for writing" },
		{ COPY_OP_DELETE, "5 remove PPSA00001", "", "", "USB drive 1",
		  "Deleting Astro Bot did not finish: a read or write error (io 5)" },
	};
	const unsigned bad = win_wrong(tab, sizeof tab / sizeof tab[0], ctl, why, n);
	static struct copy_run r;
	struct seen s;
	const bool ran = run(&r, "refused", COPY_OP_DELETE, "/R/mnt/usb7/x", NULL, 0, false, 3000, &s, NULL);
	cleanup(&r);
	snprintf(why + strlen(why), n - strlen(why), "; a run's: \"%s\" (end %s %s)", r.why, r.status, r.detail);
	return !bad && ran && !strcmp(r.why, BUSY_SAID) && !strcmp(r.status, "io") &&
	       !strcmp(r.detail, "0 usb-write 7 begin: exit 1");
}

static bool c_not_closed(unsigned ctl, char *why, size_t n)
{
	static const char open_said[] = "usb-write: FAIL /mnt/usb0 (sdb1) could not be made read only",
	                  mark_said[] = "usb-write: FAIL /mnt/usb0 (sdb1) read only, but its dirty mark is still set",
	                  gone_said[] = "usb-write: /mnt/usb0: the drive is gone (sdb1)",
	                  ssd_end[] = "0 ext1-write end: exit 1", end[] = "0 usb-write end: exit 1", kept[] = "0 usb-write end: exit 1 (the source kept)";
	static const struct win_case tab[] = {
		{ COPY_OP_DELETE, end, open_said, "", "USB drive 1",
		  "Astro Bot was deleted, but USB drive 1 is still open: turn the console off before removing it" },
		{ COPY_OP_COPY, end, open_said, "USB drive 1", "console storage",
		  "Astro Bot was copied, but USB drive 1 is still open: turn the console off before removing it" },
		{ COPY_OP_MOVE, end, open_said, "USB drive 2", "USB drive 1",
		  "Astro Bot was moved, but USB drive 1 is still open: turn the console off before removing it" },
		{ COPY_OP_MOVE, kept, open_said, "USB drive 1", "console storage",
		  "Astro Bot was copied, not moved, but USB drive 1 is still open: turn the console off before removing it" },
		{ COPY_OP_DELETE, end, mark_said, "", "USB drive 1", "Astro Bot was deleted, but USB drive 1 needs a check on a PC" },
		{ COPY_OP_DELETE, end, gone_said, "", "USB drive 1", "Deleting Astro Bot did not finish: USB drive 1 was removed" },
		{ COPY_OP_DELETE, ssd_end, "ext1-write: umount /run/ariel/ext1-rw: target is busy", "", "the internal SSD",
		  "Astro Bot was deleted, but the internal SSD is locked: restart the console" },
	};
	const unsigned bad = win_wrong(tab, sizeof tab / sizeof tab[0], ctl, why, n);
	static struct copy_run r;
	ended(&r, COPY_OP_DELETE, end, open_said, ctl);
	const struct copy_end_plan done = copy_end_plan_of(&r, true, 0);
	ended(&r, COPY_OP_DELETE, ssd_end, "", ctl);
	const struct copy_end_plan ssd_p = copy_end_plan_of(&r, true, 0);
	ended(&r, COPY_OP_DELETE, end, gone_said, ctl);
	const struct copy_end_plan gone_p = copy_end_plan_of(&r, true, 0);
	ended(&r, COPY_OP_MOVE, kept, open_said, ctl);
	const struct copy_end_plan kept_p = copy_end_plan_of(&r, true, 0);
	ended(&r, COPY_OP_DELETE, "0 usb-write 0 begin: exit 1", BUSY_SAID, ctl);
	const struct copy_end_plan begin = copy_end_plan_of(&r, true, 0);
	snprintf(why + strlen(why), n - strlen(why), "; the library read again: done %d (its page closed %d), pulled %d, kept %d, "
	         "refused %d", done.reload, done.close_page, gone_p.reload, kept_p.reload, begin.reload);
	return !bad && ssd_p.reload && ssd_p.close_page && done.reload && done.accept_empty && done.close_page && !gone_p.reload && !kept_p.reload && !begin.reload &&
	       !begin.close_page;
}

static bool c_log(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX", dir[128], p[256], q[300], err[512] = "";
	static char b[1 << 18];
	if (!mkdtemp(top))
		return false;
	snprintf(dir, sizeof dir, "%s/system_data/priv/arielos", top);  /* made by the first line */
	snprintf(p, sizeof p, "%s/%s", dir, COPY_LOG_NAME);
	bool wrote = true;
	size_t most = 0, len = 0;
	for (unsigned k = 0; k < 200; k++) {
		char id[16];
		struct stat st;
		snprintf(id, sizeof id, "PPSA%05u", k);
		wrote &= !copy_log_add(dir, 1787000000 + k, COPY_OP_DELETE, id, "end io 0 usb-write 7 begin: exit 1",
		                       k == 199 ? "usb-write: a\nb" : BUSY_SAID, ctl, err, sizeof err);
		if (!stat(p, &st) && (size_t)st.st_size > most)
			most = (size_t)st.st_size;
	}
	FILE *f = fopen(p, "r");
	if (f) {
		len = fread(b, 1, sizeof b - 1, f);
		fclose(f);
	}
	b[len] = 0;
	unsigned lines = 0, whole = 0;
	for (char *l = b, *e; (e = strchr(l, '\n')); l = e + 1) {
		lines++;
		whole += !strncmp(l, "2026-08-17T", 11) && e - l > 40;
	}
	static const char last[] = "2026-08-17T20:56:39Z delete PPSA00199 | end io 0 usb-write 7 begin: exit 1 | usb-write: a?b\n";
	const bool newest = len > sizeof last && !strcmp(b + len - (sizeof last - 1), last), oldest = strstr(b, "PPSA00000") != NULL;
	static struct copy_run r;
	copy_init(&r);
	snprintf(r.status, sizeof r.status, "ok");
	const bool ok = copy_log_wanted(&r, ctl);
	snprintf(r.status, sizeof r.status, "cancelled");
	const bool can = copy_log_wanted(&r, ctl);
	snprintf(r.why, sizeof r.why, "usb-write: FAIL x");
	const bool can_open = copy_log_wanted(&r, ctl);
	r.why[0] = 0;
	snprintf(r.status, sizeof r.status, "io");
	const bool io = copy_log_wanted(&r, ctl);
	const bool refused = copy_log_add("", 0, COPY_OP_COPY, "", "x", "", 0, err, sizeof err) == -1;
	snprintf(why, n, "written %d, at most %zu bytes (%u), %u lines, %u whole, the newest last %d, the oldest still there %d; "
	         "logged: ok %d, cancelled %d, cancelled with the drive open %d, io %d; no folder refused %d", wrote, most,
	         COPY_LOG_MAX, lines, whole, newest, oldest, ok, can, can_open, io, refused);
	unlink(p);
	snprintf(q, sizeof q, "%s/system_data/priv", top);
	rmdir(dir);
	rmdir(q);
	snprintf(q, sizeof q, "%s/system_data", top);
	rmdir(q);
	const bool clean = !rmdir(top);         /* no .tmp left either */
	return wrote && most <= COPY_LOG_MAX && most > COPY_LOG_MAX / 2 && lines > 50 && lines == whole && newest && !oldest && !ok &&
	       !can && can_open && io && refused && clean;
}

static bool c_sweep_due(unsigned ctl, char *why, size_t n)
{
	const bool due = copy_sweep_due(false, "/", false, false, false, ctl), done = copy_sweep_due(true, "/", false, false, false, ctl),
	           root = copy_sweep_due(false, "", false, false, false, ctl), run_on = copy_sweep_due(false, "/", true, false, false, ctl),
	           rep = copy_sweep_due(false, "/", false, true, false, ctl), wait = copy_sweep_due(false, "/", false, false, true, ctl);
	snprintf(why, n, "due %d; done %d, no root %d, a run %d, a report %d, an answer waiting %d", due, done, root, run_on, rep, wait);
	return due && !done && !root && !run_on && !rep && !wait;
}

/* ---- a delete's question (launcher/copy_nested.h), the damaged titles (launcher/damaged.h) ---- */

/* A scratch tree under /tmp: put makes a file with its folders (text NULL: a folder), scrap removes the tree. */
static void put(const char *top, const char *rel, const char *text)
{
	char p[600];
	snprintf(p, sizeof p, "%s/%s", top, rel);
	for (char *s = p + strlen(top) + 1; (s = strchr(s, '/')); *s++ = '/') {
		*s = 0;
		mkdir(p, 0755);
	}
	if (!text) {
		mkdir(p, 0755);
		return;
	}
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}
static int scrap_one(const char *p, const struct stat *st, int flag, struct FTW *w)
{
	(void)st;
	(void)flag;
	(void)w;
	return remove(p);
}
static void scrap(const char *top)
{
	if (!strncmp(top, "/tmp/copy_run_test.", 19))
		nftw(top, scrap_one, 16, FTW_DEPTH | FTW_PHYS);
}
static bool there(const char *top, const char *rel)
{
	char p[600];
	struct stat st;
	snprintf(p, sizeof p, "%s/%s", top, rel);
	return !lstat(p, &st);
}
#define PARAM(id, name) "{\"titleId\":\"" id "\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"" name "\"}}}"
static void put_title(const char *top, const char *rel, const char *param)
{
	char p[300];
	snprintf(p, sizeof p, "%s/eboot.bin", rel);
	put(top, p, "x");
	snprintf(p, sizeof p, "%s/sce_sys/param.json", rel);
	put(top, p, param);
}

/* 35. the toast of an answer refused while another title is worked on (ctl: every run called a copy) */
static bool c_refuse_op(unsigned ctl, char *why, size_t n)
{
	static const struct { enum copy_op op; const char *want; } tab[] = {
		{ COPY_OP_COPY, "Astro Bot is copying: one copy at a time" },
		{ COPY_OP_MOVE, "Astro Bot is moving: one at a time" },
		{ COPY_OP_DELETE, "Astro Bot is being deleted: one at a time" },
		{ COPY_OP_INSTALL, "Astro Bot is installing: one at a time" },
		{ COPY_OP_DELETE_PACKAGE, "Astro Bot is being deleted: one at a time" },
	};
	char t[256];
	for (unsigned k = 0; k < sizeof tab / sizeof *tab; k++) {
		copy_refusal_toast(COPY_REFUSE_BUSY, "Astro Bot", ctl ? COPY_OP_COPY : tab[k].op, t, sizeof t, 0);
		snprintf(why, n, "%s: \"%s\"", copy_op_word[tab[k].op], t);
		if (strcmp(t, tab[k].want))
			return false;
	}
	return true;
}

/* 36. the command line: the games named (2; 0 for a folder of games with none inside), no option with nothing to say */
static bool c_with(unsigned ctl, char *why, size_t n)
{
	static const struct { long with; const char *want; } tab[] = {
		{ 2, "--root /R --with-nested 2 delete /g/A B" },
		{ 0, "--root /R --with-nested 0 delete /g/A B" },
		{ -1, "--root /R delete /g/A B" },
	};
	static struct copy_run r;
	char err[256], got[300];
	setenv("COPY_FAKE", "long", 1);
	setenv("COPY_FAKE_ARGS", args_path, 1);
	for (unsigned k = 0; k < 3; k++) {
		if (copy_start_with(&r, self, "/R", COPY_OP_DELETE, "/g/A B", NULL, ctl ? -1 : tab[k].with, 0, err, sizeof err))
			return false;
		for (unsigned i = 0; i < 3000 && !(copy_poll(&r) & COPY_EV_END); i++)
			usleep(1000);
		cleanup(&r);
		FILE *f = fopen(args_path, "r");
		got[0] = 0;
		if (f) {
			if (!fgets(got, sizeof got, f))
				got[0] = 0;
			fclose(f);
		}
		snprintf(why, n, "%ld: \"%s\"", tab[k].with, got);
		if (strcmp(got, tab[k].want))
			return false;
	}
	return true;
}

/* 37. copy_nest_turn as launcher.c quest_turn calls it, on the fake: Delete's list goes READING, then READY with the
 * names (the helper's "name" line's, else the folder's) and the count; a folder of games; 70 games, 24 names kept; a folder
 * ariel_copy refuses; another question while one is listed (its lines never taken, its helper reaped); no question.
 * ctl: the list not given up when the question moves to another folder */
static bool nest_until(struct copy_nest *q, const char *want, unsigned ctl, unsigned ms)
{
	for (unsigned k = 0; k < ms; k++) {
		const char *w = ctl && q->v.at != NEST_NONE ? q->v.dir : want;
		copy_nest_turn(q, self, "/R", w, NULL, false);
		if (q->v.at == NEST_READY || q->v.at == NEST_FAILED || (!want && q->run.at != COPY_RUNNING))
			return true;
		usleep(1000);
	}
	return false;
}
static bool c_nest(unsigned ctl, char *why, size_t n)
{
	static struct copy_nest q;
	const struct nest_view *v = &q.v;
	copy_nest_init(&q);
	setenv("COPY_FAKE", "nested", 1);
	unsetenv("COPY_FAKE_ARGS");
	bool ok = copy_nest_turn(&q, self, "/R", "/R/g/Two", NULL, false) && v->at == NEST_READING && !nest_ready(v, "/R/g/Two");
	snprintf(why, n, "the first turn: at %d", v->at);
	if (ok) {
		ok = nest_until(&q, "/R/g/Two", ctl, 3000) && nest_ready(v, "/R/g/Two") && v->found == 2 && v->nname == 2 && !v->root &&
		     nest_with(v) == 2 && !strcmp(v->name[0], "Harbour Lights") && !strcmp(v->name[1], "Other Game");
		snprintf(why, n, "Two: at %d, %u games, \"%s\", \"%s\"", v->at, v->found, v->name[0], v->name[1]);
	}
	if (ok) {
		ok = nest_until(&q, "/R/g/Root", ctl, 3000) && nest_ready(v, "/R/g/Root") && v->root && !v->found && nest_with(v) == 0;
		snprintf(why, n, "Root: at %d for %s, root %d, with %ld", v->at, v->dir, v->root, nest_with(v));
	}
	if (ok) {
		ok = nest_until(&q, "/R/g/Many", ctl, 3000) && nest_ready(v, "/R/g/Many") && v->found == 70 && v->nname == NEST_NAMES &&
		     nest_with(v) == 70 && !strcmp(v->name[NEST_NAMES - 1], "g23");
		snprintf(why, n, "Many: at %d, %u found, %u named", v->at, v->found, v->nname);
	}
	if (ok) {
		ok = nest_until(&q, "/R/g/Held", ctl, 3000) && nest_failed(v, "/R/g/Held") && !nest_ready(v, "/R/g/Held") &&
		     !strcmp(v->why, "its folder holds another game or a folder for games");
		snprintf(why, n, "Held: at %d, \"%s\"", v->at, v->why);
	}
	if (ok) {               /* the question moves on while Slow is listed */
		copy_nest_turn(&q, self, "/R", "/R/g/Slow", NULL, false);
		const pid_t slow = q.run.pid;
		usleep(30000);
		ok = nest_until(&q, "/R/g/Two", ctl, 3000) && nest_ready(v, "/R/g/Two") && v->nname == 2 && gone(slow);
		snprintf(why, n, "Slow then Two: at %d for %s, %u named, Slow's helper gone %d", v->at, v->dir, v->nname, gone(slow));
	}
	if (ok) {
		ok = nest_until(&q, NULL, ctl, 3000) && v->at == NEST_NONE;
		snprintf(why, n, "two games named, a folder of games, 70 games, a refused folder, the question moved, none");
	}
	copy_nest_stop(&q);
	cleanup(&q.run);
	return ok;
}

/* 38. copy_quest: the title's link leads to usb0 when the library is read. The answer: the same (yes), the drive now in
 * another slot (the link to usb1's copy of the folder), the folder gone, then back (yes); another drive mounted at the
 * same place (another mount id: the pure rule, as a test cannot mount) */
static bool c_quest(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX", l[200], a[200], b[200];
	if (!mkdtemp(top))
		return false;
	put(top, "mnt/usb0/T/eboot.bin", "x");
	put(top, "mnt/usb1/T/eboot.bin", "x");
	put(top, "user/app", NULL);
	snprintf(l, sizeof l, "%s/user/app/PPSA10001", top);
	snprintf(a, sizeof a, "%s/mnt/usb0/T", top);
	snprintf(b, sizeof b, "%s/mnt/usb1/T", top);
	static struct copy_quest q;
	bool ok = !symlink(a, l);
	struct copy_place read;
	copy_place_of(l, &read);
	copy_quest_open(&q, l, &read);
	const bool same = copy_quest_same(&q, l, ctl);
	ok = ok && !unlink(l) && !symlink(b, l);
	const bool slot = copy_quest_same(&q, l, ctl);
	ok = ok && !unlink(l);
	const bool left = copy_quest_same(&q, l, ctl);
	ok = ok && !symlink(a, l);
	const bool back = copy_quest_same(&q, l, ctl);
	struct copy_place p1 = q.at, p2 = q.at;
	p1.mnt++;
	p2.mnt = 0;
	const bool mount = copy_quest_is(&q, l, &p1, ctl), nomnt = copy_quest_is(&q, l, &p2, ctl);
	scrap(top);
	snprintf(why, n, "the same %d, another slot %d, gone %d, back %d, another mount there %d, no mount %d", same, slot, left,
	         back, mount, nomnt);
	return ok && same && !slot && !left && back && !mount && !nomnt;
}

/* 39. dmg_start on a scratch tree: the four damaged folders and why, and none of: the library's titles (one whose
 * param.json broke since), a whole title it does not have, a save, a dot name, a link, a drive's top folder's child
 * with one mark, a folder that holds a root; a walk told to stop lists nothing more */
static bool c_damaged(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX", p[300], q[300], name[128] = "";
	if (!mkdtemp(top))
		return false;
	put_title(top, "user/app/PPSA10001", PARAM("PPSA10001", "Paper Comet"));
	put(top, "user/app/PPSA10002/sce_sys/param.json", PARAM("PPSA10002", "Slow Tide"));
	put(top, "user/app/PPSA10003/eboot.bin", "x");
	put_title(top, "user/app/PPSA10004", PARAM("PPSA10004", "Night Ferry"));
	put_title(top, "user/app/PPSA10005", "{ broken");
	put(top, "user/app/SAVE/sce_sys/param.sfo", "x");
	put(top, "user/app/.copy-X/eboot.bin", "x");
	put_title(top, "mnt/usb0/Broken", "{ broken");
	put(top, "mnt/usb0/OneMark/eboot.bin", "x");
	put_title(top, "mnt/usb0/homebrew/NoId", "{\"localizedParameters\":{}}");
	put(top, "mnt/usb0/etaHEN/games", NULL);
	put_title(top, "mnt/usb0/etaHEN", "{ broken");
	snprintf(p, sizeof p, "%s/mnt/usb0/Broken", top);
	snprintf(q, sizeof q, "%s/user/app/LINK", top);
	const bool linked = !symlink(p, q);
	static struct reg_cfg cfg;
	memset(&cfg, 0, sizeof cfg);
	snprintf(cfg.root, sizeof cfg.root, "%s", top);
	reg_default_roots(&cfg);
	cfg.depth = 1;
	static struct dmg_scan d;
	memset(&d, 0, sizeof d);
	d.ctl = ctl;
	d.nlib = 2;
	snprintf(d.lib[0], sizeof d.lib[0], "%s/user/app/PPSA10001", top);
	snprintf(d.lib[1], sizeof d.lib[1], "%s/user/app/PPSA10005", top);
	bool whole = false, ended = false;
	const bool started = dmg_start(&t_io, &d, &cfg), second = dmg_start(&t_io, &d, &cfg);
	for (unsigned k = 0; k < 3000 && !(ended = dmg_poll(&d, &whole)); k++)
		usleep(1000);
	static const struct { const char *dir, *why; } want[] = {
		{ "user/app/PPSA10002", "No eboot.bin" }, { "user/app/PPSA10003", "No param.json" },
		{ "mnt/usb0/Broken", "Damaged param.json" }, { "mnt/usb0/homebrew/NoId", "No title ID" },
	};
	unsigned hit = 0;
	for (unsigned k = 0; k < 4; k++)
		for (unsigned i = 0; i < d.n; i++) {
			snprintf(p, sizeof p, "%s/%s", top, want[k].dir);
			hit += !strcmp(d.item[i].dir, p) && !strcmp(d.item[i].why, want[k].why);
		}
	size_t l = (size_t)snprintf(why, n, "%u listed, %u of 4 as wanted:", d.n, hit);
	for (unsigned i = 0; i < d.n && l < n; i++)
		l += (size_t)snprintf(why + l, n - l, " %s (%s)", d.item[i].dir + strlen(top) + 1, d.item[i].why);
	const unsigned listed = d.n;
	snprintf(p, sizeof p, "%s/user/app/PPSA10002", top);
	const bool named = dmg_name_of(p, name, sizeof name) && !strcmp(name, "Slow Tide");
	atomic_store(&d.stop, true);            /* told to stop before its first folder */
	d.cfg = cfg;                            /* the walk itself, on this thread */
	dmg_walk(&d);
	if (l < n)
		snprintf(why + l, n - l, "; stopped: %u", d.n);
	const unsigned after = d.n;
	scrap(top);
	return linked && started && !second && ended && whole && listed == 4 && hit == 4 && named && !after;
}

/* 40. dmg_due: only with Settings > Storage on the screen and something changed, no title open, no ariel_copy, no walk */
static bool c_due(unsigned ctl, char *why, size_t n)
{
	const bool due = dmg_due(true, true, false, false, false, ctl), hidden = dmg_due(false, true, false, false, false, ctl),
	           fresh = dmg_due(true, false, false, false, false, ctl), title = dmg_due(true, true, true, false, false, ctl),
	           copy = dmg_due(true, true, false, true, false, ctl), busy = dmg_due(true, true, false, false, true, ctl);
	snprintf(why, n, "due %d; Storage not shown %d, nothing changed %d, a title open %d, ariel_copy %d, a walk %d", due, hidden,
	         fresh, title, copy, busy);
	return due && !hidden && !fresh && !title && !copy && !busy;
}

/* 41. dirsize: a walk whose stop flag is set gives no size, and says it was stopped; a new walk counts */
static bool c_walk_stop(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX";
	if (!mkdtemp(top))
		return false;
	put(top, "a/b.bin", "12345");
	static struct dirsize d;
	atomic_store(&d.stop, true);
	d.rc = dirsize_walk_until(top, &d.bytes, &d.files, &d.largest, ctl ? NULL : &d.stop);
	const bool cut = dirsize_stopped(&d);
	const bool started = dirsize_start(&t_io, &d, top);
	bool ended = false;
	for (unsigned k = 0; k < 3000 && !(ended = dirsize_poll(&d)); k++)
		usleep(1000);
	const bool idle = dirsize_stop(&d, 0);
	snprintf(why, n, "stopped %d; the next walk: %llu file of %llu bytes, stopped %d", cut, d.files, d.largest, dirsize_stopped(&d));
	scrap(top);
	return cut && started && ended && !d.rc && !dirsize_stopped(&d) && d.files == 1 && d.largest == 5 && idle;
}

/* 42. the real ariel_copy (beside this program), a scratch tree: a title with two games inside, listed and named; a third
 * put in after the question: the delete with 2 is refused, nothing gone, and the question is due again; listed again,
 * 3, the delete takes the folder and the title beside it stays. ctl: the new count passed without asking */
static bool real_run(struct copy_run *r, const char *prog, const char *top, const char *dir, long with)
{
	char err[256];
	if (copy_start_with(r, prog, top, COPY_OP_DELETE, dir, NULL, with, 0, err, sizeof err))
		return false;
	for (unsigned k = 0; k < 10000 && !(copy_poll(r) & COPY_EV_END); k++)
		usleep(1000);
	return r->at != COPY_RUNNING;
}
static bool real_list(struct copy_nest *q, const char *prog, const char *top, const char *dir)
{
	for (unsigned k = 0; k < 10000; k++) {
		struct copy_place at;
		copy_place_of(dir, &at);        /* as launcher.c quest_turn: that very folder */
		copy_nest_turn(q, prog, top, dir, &at, false);
		if (q->v.at == NEST_READY || q->v.at == NEST_FAILED)
			return true;
		usleep(1000);
	}
	return false;
}
static bool c_real(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX", prog[4200], dir[200];
	snprintf(prog, sizeof prog, "%s", self);
	snprintf(strrchr(prog, '/') + 1, 16, "ariel_copy");
	if (!mkdtemp(top))
		return false;
	put(top, "user/app", NULL);
	put_title(top, "data/homebrew/Set", PARAM("PPSA10001", "Paper Comet"));
	put_title(top, "data/homebrew/Set/one", PARAM("PPSA10002", "Slow Tide"));
	put_title(top, "data/homebrew/Set/two", "{ broken");
	put_title(top, "data/homebrew/Other", PARAM("PPSA10009", "Night Ferry"));
	snprintf(dir, sizeof dir, "%s/data/homebrew/Set", top);
	static struct copy_nest q;
	static struct copy_run r;
	copy_nest_init(&q);
	bool ok = real_list(&q, prog, top, dir) && nest_ready(&q.v, dir) && q.v.found == 2 && q.v.nname == 2;
	const bool a = !strcmp(q.v.name[0], "Slow Tide");
	ok = ok && !strcmp(q.v.name[a ? 0 : 1], "Slow Tide") && !strcmp(q.v.name[a ? 1 : 0], "two");
	size_t l = (size_t)snprintf(why, n, "listed: at %d, %u games (\"%s\", \"%s\") %s", q.v.at, q.v.found, q.v.name[0],
	                            q.v.name[1], q.v.why);
	if (ok) {
		put_title(top, "data/homebrew/Set/three", PARAM("PPSA10003", "Copper Valley"));
		ok = real_run(&r, prog, top, dir, nest_with(&q.v) + (ctl ? 1 : 0)) && !strcmp(r.status, "nested") && copy_end_reask(&r) &&
		     there(top, "data/homebrew/Set/eboot.bin") && there(top, "data/homebrew/Set/three/eboot.bin");
		l += (size_t)snprintf(why + l, n - l, "; a third put in: \"%s\"", r.status);
		cleanup(&r);
	}
	if (ok) {
		copy_nest_forget(&q);
		ok = real_list(&q, prog, top, dir) && q.v.found == 3 && real_run(&r, prog, top, dir, nest_with(&q.v)) &&
		     !strcmp(r.status, "ok") && !copy_end_reask(&r) && !there(top, "data/homebrew/Set") &&
		     there(top, "data/homebrew/Other/eboot.bin");
		snprintf(why + l, n - l, "; listed again %u: \"%s\", the folder there %d, the title beside it %d", q.v.found, r.status,
		         there(top, "data/homebrew/Set"), there(top, "data/homebrew/Other"));
		cleanup(&r);
	}
	copy_nest_stop(&q);
	cleanup(&q.run);
	scrap(top);
	return ok;
}

/* ---- an answer's folder and what holds its start (launcher/copy_wait.h), the internal SSD kept free (ssd_guard.h) ---- */

/* 43. held while a title is open and once the launcher is told to stop, then started; the report's hold comes first.
 * ctl: COPY_WCTL_NO_TITLE, COPY_WCTL_NO_STOP */
static bool c_holds(unsigned ctl, char *why, size_t n)
{
	const struct copy_ask a = { .on = true, .op = COPY_OP_DELETE };
	const struct copy_wait_now now[6] = { { .title = true }, { .stop = true }, { .stop = true, .run = true, .report = true, .title = true },
		                              { .report = true, .title = true }, { .run = true, .report = true }, { .run = false } };
	static const enum copy_wait_do want[6] = { COPY_HOLD_TITLE, COPY_HOLD_STOP, COPY_HOLD_STOP, COPY_HOLD_REPORT, COPY_HOLD_RUN,
		                                   COPY_WAIT_START };
	bool ok = true;
	why[0] = 0;
	for (unsigned k = 0; k < 6; k++) {
		const enum copy_wait_do d = copy_wait_turn(&a, &now[k], ctl);
		ok &= d == want[k];
		snprintf(why + strlen(why), n - strlen(why), "%d (%d) ", d, want[k]);
	}
	return ok;
}

/* 44. what an answer given while another waits is told; a Cancel never reaches a delete that runs, and reaches a copy.
 * ctl: COPY_WCTL_CANCEL_DELETE */
static bool c_second_answer(unsigned ctl, char *why, size_t n)
{
	struct copy_ask a = { .on = true, .op = COPY_OP_DELETE, .hold = COPY_HOLD_TITLE };
	static struct copy_run idle, r;
	char t[3][256];
	copy_init(&idle);
	bool ok = copy_refusal_toast(copy_ask_refusal(&a, false, &idle, "/", true, 0), "Astro Bot", a.op, t[0], sizeof t[0], 0);
	a.hold = COPY_HOLD_REPORT;
	ok &= copy_ask_refusal(&a, false, &idle, "/", true, 0) == COPY_REFUSE_WAITING;
	a.hold = COPY_HOLD_SSD;
	ok &= copy_refusal_toast(copy_ask_refusal(&a, false, &idle, "/", true, 0), "Astro Bot", a.op, t[1], sizeof t[1], 0);
	a.on = false;
	ok &= copy_refusal_toast(copy_ask_refusal(&a, true, &idle, "/", true, 0), "-", COPY_OP_SWEEP, t[2], sizeof t[2], 0) &&
	      copy_ask_refusal(&a, false, &idle, "/", true, 0) == COPY_REFUSE_NONE;
	ok = ok && !strcmp(t[0], "Astro Bot waits for the open title to close: one at a time") &&
	     !strcmp(t[1], "Astro Bot is being deleted: one at a time") && !strcmp(t[2], COPY_SWEEP_TOAST);
	int sent[2];
	for (unsigned k = 0; k < 2; k++) {
		char err[256];
		setenv("COPY_FAKE", "slow", 1);
		if (copy_start(&r, self, "/R", k ? COPY_OP_COPY : COPY_OP_DELETE, "/g/A", k ? "console" : NULL, 0, err, sizeof err))
			return false;
		sent[k] = copy_user_cancel(&r, ctl);
		cleanup(&r);
	}
	snprintf(why, n, "\"%s\", \"%s\", \"%s\"; Cancel: a delete %d, a copy %d", t[0], t[1], t[2], sent[0], sent[1]);
	return ok && sent[0] == -1 && sent[1] == 0;
}

/* A console with two copies of one title in /data/homebrew, First and Second, the library's link on First, and the answer
 * of the question that was on it. */
static struct two {
	char top[64], prog[4200], link[200], first[200], second[200];
	struct copy_ask a;
} two;
static bool two_make(void)
{
	snprintf(two.top, sizeof two.top, "/tmp/copy_run_test.XXXXXX");
	snprintf(two.prog, sizeof two.prog, "%s", self);
	snprintf(strrchr(two.prog, '/') + 1, 16, "ariel_copy");
	if (!mkdtemp(two.top))
		return false;
	put(two.top, "user/app", NULL);
	put_title(two.top, "data/homebrew/First", PARAM("PPSA10001", "Paper Comet"));
	put_title(two.top, "data/homebrew/Second", PARAM("PPSA10001", "Paper Comet"));
	snprintf(two.link, sizeof two.link, "%s/user/app/PPSA10001", two.top);
	snprintf(two.first, sizeof two.first, "%s/data/homebrew/First", two.top);
	snprintf(two.second, sizeof two.second, "%s/data/homebrew/Second", two.top);
	static struct copy_quest q;
	const bool ok = !symlink(two.first, two.link);
	const struct copy_ssd ssd = { false, "/none" };
	struct copy_place read;
	copy_place_of(two.link, &read);
	copy_quest_turn(&q, NULL, NULL, &ssd, 0);
	copy_quest_turn(&q, two.link, &read, &ssd, 0);
	memset(&two.a, 0, sizeof two.a);
	two.a.on = true;
	two.a.op = COPY_OP_DELETE;
	two.a.with = -1;
	snprintf(two.a.dir, sizeof two.a.dir, "%s", two.link);
	two.a.at = q.at;
	return ok && q.at.mnt && !strcmp(q.at.real, two.first);
}
static bool two_run(struct copy_run *r, unsigned ctl)
{
	char err[256];
	if (copy_ask_start(r, two.prog, two.top, &two.a, ctl, err, sizeof err))
		return false;
	for (unsigned k = 0; k < 10000 && !(copy_poll(r) & COPY_EV_END); k++)
		usleep(1000);
	cleanup(r);
	return true;
}
static bool relink(const char *to) { return !unlink(two.link) && !symlink(to, two.link); }

/* 45. the defect of 2026-12-23, with the real ariel_copy: while the answer waits First goes and the scan links the same
 * title id to Second. The answer is dropped, and Second stays. ctl: the mount alone compared and the link given, as
 * before: Second is deleted */
static bool c_other_copy(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	copy_init(&r);
	if (!two_make())
		return false;
	const enum copy_wait_lost before = copy_ask_check(&two.a, true, two.top, ctl);
	scrap(two.first);
	const bool ln = relink(two.second);
	const enum copy_wait_lost now = copy_ask_check(&two.a, true, two.top, ctl);
	if (now == COPY_WAIT_SAME)              /* launcher.c copy_wait_go: started */
		two_run(&r, ctl);
	const bool kept = there(two.top, "data/homebrew/Second/eboot.bin");
	snprintf(why, n, "before %d, relinked %d: %d, \"%s\", Second there %d", before, ln, now, r.status, kept);
	scrap(two.top);
	return ln && before == COPY_WAIT_SAME && now == COPY_WAIT_TITLE && kept;
}

/* 46. the same change after the last look, before ariel_copy holds the folder: it was given First, so First goes and
 * Second stays. ctl: COPY_WCTL_BY_LINK */
static bool c_start_gap(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	copy_init(&r);
	if (!two_make())
		return false;
	const bool same = copy_ask_check(&two.a, true, two.top, 0) == COPY_WAIT_SAME, ln = relink(two.second), ran = two_run(&r, ctl);
	const bool first = there(two.top, "data/homebrew/First/eboot.bin"), second = there(two.top, "data/homebrew/Second/eboot.bin"),
	           link = there(two.top, "user/app/PPSA10001/eboot.bin");
	snprintf(why, n, "the same %d, relinked %d; \"%s %s\"; First there %d, Second %d, its link %d", same, ln, r.status, r.detail, first,
	         second, link);
	scrap(two.top);
	return same && ln && ran && !strcmp(r.status, "ok") && !first && second && link;
}

/* 47. another folder put at the very path of the question's: the look sees its inode, and ariel_copy given it all the
 * same (the change after the look) ends "changed" for a delete and a move, with its toast, and leaves it.
 * ctl: COPY_WCTL_BY_LINK (no --at) */
static bool c_same_path(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char aside[220], t[2][200];
	bool ok = true;
	why[0] = 0;
	for (unsigned k = 0; k < 2 && ok; k++) {
		if (!two_make())
			return false;
		if (k) {
			two.a.op = COPY_OP_MOVE;
			snprintf(two.a.target, sizeof two.a.target, "console");
			two.a.dst_mnt = copy_target_mount(two.top, "console");
		}
		snprintf(aside, sizeof aside, "%s.old", two.first);
		ok = !rename(two.first, aside);
		put_title(two.top, "data/homebrew/First", PARAM("PPSA10001", "Paper Comet"));
		const enum copy_wait_lost now = copy_wait_check(&two.a, true, &two.a.at, two.a.dst_mnt, 0), look = copy_ask_check(&two.a, true, two.top, 0);
		copy_init(&r);
		ok = two_run(&r, ctl) && ok;
		const bool toast = copy_end_toast(&r, COPY_EV_END, "Paper Comet", "", "console storage", t[k], sizeof t[k], 0);
		const bool kept = there(two.top, "data/homebrew/First/eboot.bin");
		snprintf(why + strlen(why), n - strlen(why), "%s: the look %d (%d), \"%s\", there %d, \"%s\"; ", copy_op_word[two.a.op], look, now,
		         r.status, kept, t[k]);
		ok = ok && now == COPY_WAIT_SAME && look == COPY_WAIT_TITLE && !strcmp(r.status, "changed") && toast && kept &&
		     !strcmp(t[k], k ? "Paper Comet was not moved: it was removed or changed"
		                     : "Paper Comet was not deleted: it was removed or changed");
		scrap(two.top);
	}
	return ok;
}

/* 48. before a run on the SSD its readers are stopped: while the question's list still runs (a helper that takes 600 ms) or
 * a picture there is being read it does not start, the list is killed and reaped at once, never waited for; a picture on
 * another storage does not count. ctl: COPY_WCTL_SSD_READERS (the list left going) */
static bool c_ssd_clear(unsigned ctl, char *why, size_t n)
{
	static struct copy_nest q;
	static struct dirsize sz;
	static struct dmg_scan dm;
	static struct backdrop_worker bw;
	static struct copy_run r;
	const struct ssd_readers rd = { &sz, &dm, &q, &bw, &t_io };
	struct ssd_win w = { .on = true };
	copy_init(&r);
	copy_nest_init(&q);
	back_cache_init(&bw.c, 4);
	pthread_mutex_init(&bw.mu, NULL);
	pthread_cond_init(&bw.cv, NULL);
	setenv("COPY_FAKE", "nested", 1);
	const bool idle = !ssd_busy(&w, &r, ctl);
	copy_nest_turn(&q, self, "/R", "/R/g/Slow", NULL, false);
	const pid_t pid = q.run.pid;
	usleep(20000);
	snprintf(bw.c.busy[0], BACK_DIR, "/R/mnt/ext1/B");
	const double t0 = now_ms();
	bool early = false, alive = false;
	double slowest = 0;
	unsigned k = 0;
	for (; k < 2000; k++) {
		const double a = now_ms();
		const bool clear = ssd_clear(&w, &rd, "/R/mnt/ext1", ctl);
		slowest = now_ms() - a > slowest ? now_ms() - a : slowest;
		if (k < 30)
			early |= clear;         /* the picture is still being read */
		if (k == 30)
			snprintf(bw.c.busy[0], BACK_DIR, "/R/mnt/usb0/B");
		if (clear && k > 30) {
			alive = !gone(pid);
			break;
		}
		usleep(1000);
	}
	const double took = now_ms() - t0;
	const bool busy = ssd_busy(&w, &r, ctl);
	w.clearing = false;
	const bool over = !ssd_busy(&w, &r, ctl);
	r.at = COPY_RUNNING;
	const bool runs = ssd_busy(&w, &r, ctl);
	copy_nest_stop(&q);
	cleanup(&q.run);
	snprintf(why, n, "clear after %u turns, %.0f ms (slowest %.1f), with the picture read %d, the list's helper left %d; busy %d %d %d %d", k,
	         took, slowest, early, alive, idle, busy, over, runs);
	return idle && !early && !alive && took < 400 && slowest < 20 && busy && over && runs;
}

/* 49. a question while the SSD is busy: it says it waits, nothing is listed, and it is listed once the SSD is free, also
 * one that was listed before; its folder is taken then, or taken again on the SSD's new mount when it is the same one;
 * another folder there stays refused. ctl: the wait not told (listed at once) */
static bool c_ssd_quest(unsigned ctl, char *why, size_t n)
{
	static struct copy_nest q;
	static struct copy_quest a, b;
	const struct nest_view *v = &q.v;
	bool ok = two_make();
	copy_nest_init(&q);
	setenv("COPY_FAKE", "nested", 1);
	unsigned waits = 0;
	for (unsigned k = 0; k < 50; k++) {
		copy_nest_turn(&q, self, "/R", "/R/g/Two", NULL, !ctl);
		waits += nest_waits(v, "/R/g/Two") && q.run.at != COPY_RUNNING;
		usleep(1000);
	}
	const bool then = nest_until(&q, "/R/g/Two", 0, 3000) && nest_ready(v, "/R/g/Two");
	copy_nest_turn(&q, self, "/R", "/R/g/Two", NULL, true);
	const bool again = nest_waits(v, "/R/g/Two") && nest_until(&q, "/R/g/Two", 0, 3000) && nest_ready(v, "/R/g/Two");
	copy_nest_stop(&q);
	cleanup(&q.run);
	/* a: open before the window; b: opened in it. <top>/data is the SSD */
	char mp[100];
	snprintf(mp, sizeof mp, "%s/data", two.top);
	const struct copy_ssd open = { false, mp }, busy = { true, mp };
	struct copy_place read;
	copy_place_of(two.link, &read);
	copy_quest_turn(&a, two.link, &read, &open, 0);
	copy_quest_turn(&a, two.link, &read, &busy, 0);
	a.at.mnt += 1000;                       /* the mount of before: the SSD has another now */
	memset(&b, 0, sizeof b);
	copy_quest_turn(&b, two.link, &read, &busy, 0);
	const bool held = !copy_quest_same(&a, two.link, 0) && !copy_quest_same(&b, two.link, 0) && a.late && b.late;
	copy_quest_turn(&a, two.link, &read, &open, 0);
	copy_quest_turn(&b, two.link, &read, &open, 0);
	const bool free_now = copy_quest_same(&a, two.link, 0) && copy_quest_same(&b, two.link, 0);
	copy_quest_turn(&a, two.link, &read, &busy, 0);
	ok &= relink(two.second);
	copy_quest_turn(&a, two.link, &read, &open, 0);
	const bool other = copy_quest_same(&a, two.link, 0);
	copy_quest_turn(&a, NULL, NULL, &open, 0);
	scrap(two.top);
	snprintf(why, n, "waited %u of 50 turns, then listed %d, again %d; the folder: held %d, taken after %d, another there %d", waits, then,
	         again, held, free_now, other);
	return ok && waits == 50 && then && again && held && free_now && !other && !a.on;
}

/* 52 to 57: a Delete question on USB drive 1's title or on the internal SSD's, the SSD taken off and put back by a delete
 * under it, and the storage of the question swapped meanwhile for another with the same folder. Where this program may
 * mount (root with CAP_SYS_ADMIN, or a user namespace), in a child's own mount namespace: three tmpfs, d0 and d1 with the
 * same T made the same way (the same inode number), dS the other storage, bound at mnt/usb0 and mnt/ext1. The kernels
 * before 6.8 have only the mount ids that are used again after an unmount, which would hide a swap: a mount made
 * in between (hold<k>) keeps the freed one. Elsewhere nothing is mounted and the ids kept are changed instead; the
 * line says which. */
struct swap_in { bool ssd, before, swap, chain, fat; unsigned ctl; };
struct swap_out {
	bool set;                       /* every step of the test itself worked, the SSD's unmount with a question open too */
	bool mounts;                    /* with real mounts */
	bool ids, inos;                 /* the storage swapped or back: another mount id; the same inode number */
	bool looked;                    /* the folder is not put off while the SSD is busy */
	bool during, after;             /* the answer passes while the SSD is busy; and afterwards */
};
static bool ns_open(void)
{
	const uid_t u = getuid();
	const gid_t g = getgid();
	if (unshare(CLONE_NEWNS)) {
		if (unshare(CLONE_NEWUSER | CLONE_NEWNS))
			return false;
		const char *const file[3] = { "/proc/self/setgroups", "/proc/self/uid_map", "/proc/self/gid_map" };
		char text[3][64] = { "deny" };
		snprintf(text[1], sizeof text[1], "0 %u 1", (unsigned)u);
		snprintf(text[2], sizeof text[2], "0 %u 1", (unsigned)g);
		for (unsigned k = 0; k < 3; k++) {
			const int fd = open(file[k], O_WRONLY | O_CLOEXEC);
			const bool ok = fd >= 0 && write(fd, text[k], strlen(text[k])) > 0;
			if (fd >= 0)
				close(fd);
			if (!ok)
				return false;
		}
	}
	return !mount("none", "/", NULL, MS_REC | MS_PRIVATE, NULL);
}
static bool sw_mount(const char *top, const char *from, const char *at)
{
	char a[200], b[200];
	put(top, at, NULL);
	snprintf(a, sizeof a, "%s/%s", top, from ? from : "");
	snprintf(b, sizeof b, "%s/%s", top, at);
	return from ? !mount(a, b, NULL, MS_BIND, NULL) : !mount("tmpfs", b, "tmpfs", 0, NULL);
}
/* what is at a storage's place taken off, its mount id kept in use, and disk put there */
static bool sw_change(const char *top, const char *at, const char *disk, unsigned k)
{
	char p[200], hold[16];
	snprintf(p, sizeof p, "%s/%s", top, at);
	snprintf(hold, sizeof hold, "hold%u", k);
	return !umount(p) && sw_mount(top, NULL, hold) && sw_mount(top, disk, at);
}
static void swap_do(const char *top, const struct swap_in *in, struct swap_out *o)
{
	static struct copy_quest q;
	const char *const at = in->ssd ? "mnt/ext1" : "mnt/usb0";
	char link[200], to[200], mp[200], mid[200];
	g_fat = in->fat;
	o->mounts = ns_open();
	bool ok = true;
	if (o->mounts) {
		ok = sw_mount(top, NULL, "d0") && sw_mount(top, NULL, "d1") && sw_mount(top, NULL, "dS");
		put(top, "d0/T/eboot.bin", "x");
		put(top, "d1/T/eboot.bin", "y");
		ok = ok && sw_mount(top, in->ssd ? "dS" : "d0", "mnt/usb0") && sw_mount(top, in->ssd ? "d0" : "dS", "mnt/ext1");
	} else {
		put(top, "mnt/usb0/T/eboot.bin", "x");
		put(top, "mnt/ext1/T/eboot.bin", "x");
	}
	put(top, "user/app", NULL);
	snprintf(link, sizeof link, "%s/user/app/PPSA10001", top);
	snprintf(to, sizeof to, "%s/%s/T", top, at);
	snprintf(mid, sizeof mid, "%s/user/T", top);
	snprintf(mp, sizeof mp, "%s/mnt/ext1", top);
	ok = ok && !symlink(to, in->chain ? mid : link) && (!in->chain || !symlink(mid, link));
	struct copy_ssd s = { false, mp };
	struct copy_place was, now;             /* was: the library's */
	copy_place_of(link, &was);
	if (in->before)
		copy_quest_turn(&q, link, &was, &s, in->ctl);
	s.busy = true;
	copy_quest_turn(&q, link, &was, &s, in->ctl);
	o->looked = !q.late;
	o->during = copy_quest_same(&q, link, 0);
	if (o->mounts) {
		ok = ok && sw_change(top, "mnt/ext1", in->ssd ? in->swap ? "d1" : "d0" : "dS", 0);
		if (in->swap && !in->ssd)
			ok = ok && sw_change(top, at, "d1", 1);
		copy_place_of(link, &now);
		o->ids = now.mnt && now.mnt != was.mnt;
		o->inos = now.ino == was.ino && !now.ino == in->fat;
	} else {                        /* what was kept is of another mount, and of another file system */
		if (q.at.mnt && (in->ssd || in->swap))
			q.at.mnt += 1000;
		if (in->ssd && in->swap)
			q.at.fs ^= 1;
		o->ids = o->inos = true;
	}
	copy_quest_turn(&q, link, &was, &s, in->ctl);
	s.busy = false;
	copy_quest_turn(&q, link, &was, &s, in->ctl);
	o->after = copy_quest_same(&q, link, 0);
	o->set = ok && was.mnt;
}
static struct swap_out swap_run(const struct swap_in in)
{
	struct swap_out o = { .set = false };
	char top[] = "/tmp/copy_run_test.XXXXXX";
	int p[2];
	if (!mkdtemp(top) || pipe(p))
		return o;
	fflush(stdout);
	const pid_t pid = fork();
	if (!pid) {                     /* its mounts go with it */
		struct swap_out r = { .set = false };
		swap_do(top, &in, &r);
		_exit(write(p[1], &r, sizeof r) != sizeof r);
	}
	close(p[1]);
	if (pid < 0 || read(p[0], &o, sizeof o) != sizeof o)
		o.set = false;
	close(p[0]);
	if (pid > 0)
		waitpid(pid, NULL, 0);
	scrap(top);
	return o;
}
/* The storage not swapped: the answer passes; swapped: never. */
static bool swap_judge(struct swap_in in, char *why, size_t n)
{
	in.swap = false;
	const struct swap_out a = swap_run(in);
	in.swap = true;
	const struct swap_out b = swap_run(in);
	snprintf(why, n, "%s: the same storage %s, another %s (set %d %d, another mount id %d, the same inode %d)",
	         b.mounts ? "real mounts" : "no mounts here, the ids changed", a.after ? "passes" : "REFUSED", b.after ? "PASSES" : "refused",
	         a.set, b.set, b.ids, b.inos);
	return a.set && b.set && b.ids && b.inos && a.after && !b.after;
}
/* 52, 53. USB drive 1 swapped, the question open before the SSD's busy period; opened during it. On a FAT (inode 0) */
static bool c_swap_before_fat(unsigned ctl, char *why, size_t n) { return swap_judge((struct swap_in){ .before = true, .fat = true, .ctl = ctl }, why, n); }
static bool c_swap_in_fat(unsigned ctl, char *why, size_t n) { return swap_judge((struct swap_in){ .fat = true, .ctl = ctl }, why, n); }
/* 54, 55. the same with real inodes, equal on both drives */
static bool c_swap_before_ino(unsigned ctl, char *why, size_t n) { return swap_judge((struct swap_in){ .before = true, .ctl = ctl }, why, n); }
static bool c_swap_in_ino(unsigned ctl, char *why, size_t n) { return swap_judge((struct swap_in){ .ctl = ctl }, why, n); }
/* 56. the internal SSD's title: the same SSD back passes, another disk there does not; before and during, by a link to
 * a link too. Its folder is not looked at while the SSD is busy. ctl: COPY_WCTL_ANY_SSD */
static bool c_swap_ssd(unsigned ctl, char *why, size_t n)
{
	bool ok = true;
	why[0] = 0;
	for (unsigned k = 0; k < 3; k++) {
		char one[300];
		const struct swap_in in = { .ssd = true, .before = !k, .chain = k == 2, .ctl = ctl };
		const bool j = swap_judge(in, one, sizeof one);
		const struct swap_out o = swap_run(in);
		ok &= j && !o.looked && !o.during;
		snprintf(why + strlen(why), n - strlen(why), "%s%s: %s, looked at %d", k ? "; " : "", !k ? "before" : k == 1 ? "during" : "by two links",
		         one, o.looked);
	}
	return ok;
}
/* 57. a USB title's question works while the SSD is busy: taken as it opens, and the SSD still comes off under it (set).
 * ctl: COPY_WCTL_QUEST_RETAKE (it waits for the SSD) */
static bool c_swap_usb_busy(unsigned ctl, char *why, size_t n)
{
	bool ok = true;
	why[0] = 0;
	for (unsigned k = 0; k < 2; k++) {
		const struct swap_out o = swap_run((struct swap_in){ .before = !k, .ctl = ctl });
		ok &= o.set && o.looked && o.during && o.after;
		snprintf(why + strlen(why), n - strlen(why), "%s: the SSD off and back %d, taken %d, an answer then %d, afterwards %d%s",
		         k ? "opened during" : "open before", o.set, o.looked, o.during, o.after, k ? "" : "; ");
	}
	return ok;
}

/* 58 to 60: the storage changed BEFORE the question opens. The title's place is the one its name was read with: lib_scan on
 * a link in user/app, or dmg_walk on a damaged title's folder; the mounts are those above. d0 and d1 each hold T, with
 * another name. In order:
 *   same      nothing changed: the answer passes
 *   rw        the storage remounted read-write and read only, as usb-write does: the answer passes, nothing to read again
 *   back      the same storage taken off and put back. The SSD (ext1-write): the answer passes, nothing to read again. A
 *             drive: to be read again, refused until then, and it passes once it was read
 *   other     the other storage there: to be read again, and refused; read again, its own name, and it passes
 *   added     a title registered since does not touch the others' */
struct open_in { bool ssd, bad, fat; unsigned ctl; };
struct open_out { bool set, mounts, same, rw, back, other, added; char name[2][32]; };
static struct copy_place op_read;
static char op_name[32];
/* the title read as the launcher does: its place and its name */
static bool open_read(const char *top, const char *dir, bool bad)
{
	static struct lib_title lib[LIB_MAX_TITLES];
	static struct dmg_scan d;
	const struct lib_geom g = lib_geom_for(1080);
	char app[200];
	op_name[0] = 0;
	if (bad) {
		memset(&d, 0, sizeof d);
		snprintf(d.cfg.root, sizeof d.cfg.root, "%s", top);
		reg_default_roots(&d.cfg);
		d.cfg.depth = 1;
		dmg_walk(&d);
		for (unsigned k = 0; k < d.n; k++)
			if (!strcmp(d.item[k].dir, dir)) {
				op_read = d.item[k].at;
				snprintf(op_name, sizeof op_name, "%s", d.item[k].why);
			}
		return op_name[0];
	}
	snprintf(app, sizeof app, "%s/user/app", top);
	const int n = lib_scan(app, &g, lib, LIB_MAX_TITLES);
	for (int k = 0; k < n; k++) {
		if (!strcmp(lib[k].dir, dir)) {
			op_read = lib[k].at;
			snprintf(op_name, sizeof op_name, "%.31s", lib[k].name);
		}
		free(lib[k].cover), free(lib[k].large), free(lib[k].grid), free(lib[k].lift), free(lib[k].page), free(lib[k].store);
	}
	return op_name[0];
}
/* a question opened now and answered */
static bool open_ask(const char *dir, const struct copy_ssd *s, unsigned ctl)
{
	static struct copy_quest q;
	copy_quest_turn(&q, NULL, NULL, s, ctl);
	copy_quest_turn(&q, dir, &op_read, s, ctl);
	copy_quest_turn(&q, dir, &op_read, s, ctl);
	return copy_quest_same(&q, dir, 0);
}
static void open_do(const char *top, const struct open_in *in, struct open_out *o)
{
	const char *const at = in->ssd ? "mnt/ext1" : "mnt/usb0";
	char dir[200], to[200], mp[200], p[200];
	g_fat = in->fat;
	if (!freopen("/dev/null", "w", stdout))         /* the library's log */
		return;
	o->mounts = ns_open();
	snprintf(to, sizeof to, "%s/%s/T", top, at);
	snprintf(p, sizeof p, "%s/%s", top, at);
	snprintf(mp, sizeof mp, "%s/mnt/ext1", top);
	snprintf(dir, sizeof dir, "%s%s", in->bad ? to : top, in->bad ? "" : "/user/app/PPSA10001");
	bool ok = !o->mounts || (sw_mount(top, NULL, "d0") && sw_mount(top, NULL, "d1"));
	put_title(top, o->mounts ? "d0/T" : "mnt/usb0/T", in->bad ? "{ broken" : PARAM("PPSA10001", "Paper Comet"));
	put_title(top, o->mounts ? "d1/T" : "mnt/ext1/T", in->bad ? "{}" : PARAM("PPSA10001", "Slow Tide"));
	ok = ok && (!o->mounts || sw_mount(top, "d0", at));
	put(top, "user/app", NULL);
	ok = ok && (in->bad || !symlink(to, dir)) && open_read(top, dir, in->bad) && op_read.mnt && !op_read.ino == in->fat;
	const struct copy_ssd s = { false, mp };
	snprintf(o->name[0], sizeof o->name[0], "%s", op_name);
	o->same = open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	put_title(top, "user/app/PPSA10002", PARAM("PPSA10002", "Night Ferry"));
	o->added = open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	if (!o->mounts) {               /* what was read is of another mount, then of another file system too */
		o->rw = true;
		op_read.mnt += 1000;
		o->back = in->ssd ? open_ask(dir, &s, in->ctl) : !open_ask(dir, &s, in->ctl) && place_moved(&op_read, dir, mp);
		op_read.fs ^= 1;
		o->other = !open_ask(dir, &s, in->ctl) && place_moved(&op_read, dir, mp);
		o->set = ok;
		return;
	}
	ok = ok && !mount(NULL, p, NULL, MS_REMOUNT | MS_BIND | MS_RDONLY, NULL);
	o->rw = open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	ok = ok && !mount(NULL, p, NULL, MS_REMOUNT | MS_BIND, NULL);
	o->rw = o->rw && open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	ok = ok && sw_change(top, at, "d0", 0);
	if (in->ssd) {
		o->back = open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	} else {
		o->back = !open_ask(dir, &s, in->ctl) && place_moved(&op_read, dir, mp);
		ok = ok && open_read(top, dir, in->bad);
		o->back = o->back && open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp);
	}
	const uint64_t ino = op_read.ino;
	ok = ok && sw_change(top, at, "d1", 1);
	o->other = !open_ask(dir, &s, in->ctl) && place_moved(&op_read, dir, mp);
	ok = ok && open_read(top, dir, in->bad) && op_read.ino == ino;
	snprintf(o->name[1], sizeof o->name[1], "%s", op_name);
	o->other = o->other && open_ask(dir, &s, in->ctl) && !place_moved(&op_read, dir, mp) && strcmp(o->name[0], o->name[1]);
	o->set = ok;
}
static bool open_judge(const struct open_in in, char *why, size_t n)
{
	struct open_out o = { .set = false };
	char top[] = "/tmp/copy_run_test.XXXXXX";
	int p[2];
	if (!mkdtemp(top) || pipe(p))
		return false;
	fflush(stdout);
	const pid_t pid = fork();
	if (!pid) {                     /* its mounts go with it */
		struct open_out r = { .set = false };
		open_do(top, &in, &r);
		_exit(write(p[1], &r, sizeof r) != sizeof r);
	}
	close(p[1]);
	if (pid < 0 || read(p[0], &o, sizeof o) != sizeof o)
		o.set = false;
	close(p[0]);
	if (pid > 0)
		waitpid(pid, NULL, 0);
	scrap(top);
	snprintf(why, n, "%s%s, set %d: same %d, a title added %d, rw and ro %d, back %d, other %d (\"%s\", \"%s\")",
	         o.mounts ? "real mounts" : "no mounts here, the places changed", in.fat ? ", FAT" : "", o.set, o.same, o.added, o.rw,
	         o.back, o.other, o.name[0], o.name[1]);
	return o.set && o.same && o.added && o.rw && o.back && o.other;
}
static bool open_both(struct open_in in, char *why, size_t n)
{
	char one[2][400];
	const bool a = open_judge(in, one[0], sizeof one[0]);
	in.fat = true;
	const bool b = open_judge(in, one[1], sizeof one[1]);
	snprintf(why, n, "%s; %s", one[0], one[1]);
	return a && b;
}
/* 58. a USB drive's title; 59. a damaged title there; 60. the internal SSD's. ctl: COPY_WCTL_QUEST_OPEN, the defect of
 * 2026-12-23: the folder there as the question opens is taken, whatever name is shown */
static bool c_open_usb(unsigned ctl, char *why, size_t n) { return open_both((struct open_in){ .ctl = ctl }, why, n); }
static bool c_open_bad(unsigned ctl, char *why, size_t n) { return open_both((struct open_in){ .bad = true, .ctl = ctl }, why, n); }
static bool c_open_ssd(unsigned ctl, char *why, size_t n) { return open_judge((struct open_in){ .ssd = true, .ctl = ctl }, why, n); }

/* 50. Play while a delete works on the SSD: a title there (by its link, or its own path) refused with why, one on the
 * console or a drive, or on a mount whose name only begins the same, not; nor any once it ended. ctl: COPY_WCTL_SSD_OPEN */
static bool c_ssd_play(unsigned ctl, char *why, size_t n)
{
	char top[] = "/tmp/copy_run_test.XXXXXX", mp[100], l[4][160], to[160], t[4][256], own[160];
	if (!mkdtemp(top))
		return false;
	put(top, "user/app", NULL);
	snprintf(mp, sizeof mp, "%s/mnt/ext1", top);
	snprintf(own, sizeof own, "%s/B", mp);
	static const char *const at[4] = { "mnt/ext1/homebrew/B", "mnt/usb0/B", "mnt/ext10/B", "data/homebrew/B" };
	bool ok = true;
	for (unsigned k = 0; k < 4; k++) {      /* the links' targets are not there: only their text is read */
		snprintf(l[k], sizeof l[k], "%s/user/app/PPSA1000%u", top, k);
		snprintf(to, sizeof to, "%s/%s", top, at[k]);
		ok &= !symlink(to, l[k]);
	}
	static struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	struct ssd_win w = { .on = true };
	const bool on = ssd_play_refused(&w, &r, false, mp, "Paper Comet", l[0], t[0], sizeof t[0], ctl),
	           path = ssd_play_refused(&w, &r, true, mp, "Paper Comet", own, t[1], sizeof t[1], ctl);
	unsigned lets = 0;
	for (unsigned k = 1; k < 4; k++)
		lets += !ssd_play_refused(&w, &r, false, mp, "Paper Comet", l[k], t[3], sizeof t[3], ctl);
	w.sweep = true;
	const bool sw = ssd_play_refused(&w, &r, false, mp, "-", l[0], t[2], sizeof t[2], ctl);
	r.at = COPY_ENDED;
	const bool over = ssd_play_refused(&w, &r, false, mp, "-", l[0], t[3], sizeof t[3], ctl);
	scrap(top);
	snprintf(why, n, "\"%s\"; \"%s\"; \"%s\"; %u of 3 others play; after its end refused %d", t[0], t[1], t[2], lets, over);
	return ok && on && path && sw && lets == 3 && !over &&
	       !strcmp(t[0], "Paper Comet is being deleted from the internal SSD: try again in a moment") &&
	       !strcmp(t[1], "Paper Comet is being deleted from the internal SSD: close the open title first") && !strcmp(t[2], COPY_SWEEP_TOAST);
}

/* 51. the log's lines on their own thread: three posted to a storage that takes 100 ms a line cost the menu's thread
 * nothing, are written in order, and the exit waits for them, or gives up in time. ctl: each waited for */
static bool c_log_post(unsigned ctl, char *why, size_t n)
{
	static struct copy_log l = COPY_LOG_INIT;
	char top[] = "/tmp/copy_run_test.XXXXXX", p[200], b[1000] = "";
	if (!mkdtemp(top))
		return false;
	l.slow_ms = 100;
	bool posted = true;
	const double t0 = now_ms();
	for (unsigned k = 0; k < 3; k++) {
		posted &= copy_log_post(&l, top, 1787000000, COPY_OP_DELETE, k == 0 ? "PPSA00001" : k == 1 ? "PPSA00002" : "PPSA00003", "end io 5", NULL);
		if (ctl)
			copy_log_flush(&l, 2000);
	}
	const double took = now_ms() - t0;
	const bool early = ctl ? false : copy_log_flush(&l, 20), all = copy_log_flush(&l, 3000);
	snprintf(p, sizeof p, "%s/%s", top, COPY_LOG_NAME);
	FILE *f = fopen(p, "r");
	if (f) {
		b[fread(b, 1, sizeof b - 1, f)] = 0;
		fclose(f);
	}
	const char *a1 = strstr(b, "PPSA00001"), *a2 = strstr(b, "PPSA00002"), *a3 = strstr(b, "PPSA00003");
	scrap(top);
	snprintf(why, n, "posted %d in %.1f ms; a 20 ms wait done %d, a longer one %d; in order %d", posted, took, early, all,
	         a1 && a1 < a2 && a2 < a3);
	return posted && took < 50 && !early && all && a1 && a2 && a3 && a1 < a2 && a2 < a3;
}

/* 64. */
static bool c_install(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256], a[512], line[512];
	unsigned evs = 0, ev = 0;
	bool toast = false;
	setenv("COPY_FAKE", "install", 1);
	setenv("COPY_FAKE_ARGS", args_path, 1);
	if (copy_start(&r, self, "/R", COPY_OP_INSTALL, "/R/mnt/usb0/a b.pkg", "usb1", 0, err, sizeof err)) {
		snprintf(why, n, "%s", err);
		return false;
	}
	r.wctl = ctl;
	for (const double t0 = now_ms(); !(ev & COPY_EV_END) && now_ms() - t0 < 3000; usleep(1000)) {
		evs |= ev = copy_poll(&r);
		toast |= copy_end_toast(&r, ev, "A title", "USB drive 2", "", line, sizeof line, 0);
	}
	read_args(a, sizeof a);
	snprintf(why, n, "\"%s\", to %s, blocks %llu, %llu unchecked, end %s, toast %d", a, r.target, r.blocks, r.unchecked, r.status, toast);
	const bool ok = !strcmp(a, "--root /R install /R/mnt/usb0/a b.pkg usb1") && !strcmp(r.target, "usb1") && (evs & COPY_EV_BLOCKS) &&
	                r.blocks == 12 && r.unchecked == 3 && r.total == 900 && !strcmp(r.status, "ok") && !toast && copy_end_plan_of(&r, false, 0).reload &&
	                copy_writes_drive(COPY_OP_INSTALL, "usb1", false) && !copy_writes_drive(COPY_OP_INSTALL, "console", true) &&
	                copy_start(&r, self, "/R", COPY_OP_INSTALL, "/x", NULL, 0, err, sizeof err);
	cleanup(&r);
	return ok;
}

/* 65. ctl: the option left out */
static bool c_to(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	static const char *const want[] = { "--root /R --to 7:0 install /R/a.pkg usb1", "--root /R --to 0:9 install /R/a.pkg usb1",
		                            "--root /R install /R/a.pkg usb1" };
	char err[256], a[512];
	bool ok = true;
	why[0] = 0;
	setenv("COPY_FAKE", "install", 1);
	setenv("COPY_FAKE_ARGS", args_path, 1);
	for (unsigned k = 0; k < 3 && ok; k++) {
		ok = !copy_start_to(&r, self, "/R", COPY_OP_INSTALL, "/R/a.pkg", "usb1", -1, 0, 0, k || ctl ? 0 : 7, k == 1 && !ctl ? 9 : 0, 0, err, sizeof err);
		for (const double t0 = now_ms(); ok && r.at == COPY_RUNNING && now_ms() - t0 < 3000; usleep(1000))
			copy_poll(&r);
		read_args(a, sizeof a);
		snprintf(why + strlen(why), n - strlen(why), "\"%s\" ", a);
		ok = ok && !strcmp(a, want[k]);
		cleanup(&r);
	}
	return ok;
}

/* 66. */
static bool c_cancel_at_once(unsigned ctl, char *why, size_t n)
{
	static struct copy_run r;
	char err[256];
	unsigned good = 0, lost = 0, deaf = 0;
	struct sigaction own = { .sa_handler = fake_on_term }, was;
	sigaction(SIGTERM, &own, &was);         /* as launcher.c's */
	setenv("COPY_FAKE", "slow", 1);         /* 400 ms, SIGTERM not taken: it dies of it */
	unsetenv("COPY_FAKE_ARGS");
	for (unsigned k = 0; k < 60; k++) {
		if (copy_start(&r, self, "/R", COPY_OP_COPY, "/x", "console", 0, err, sizeof err))
			break;
		r.wctl = ctl;
		copy_cancel(&r);
		while (r.at == COPY_RUNNING) {
			copy_poll(&r);
			usleep(200);
		}
		good += !strcmp(r.status, "cancelled");
		lost += !strcmp(r.status, "lost");
		deaf += !strcmp(r.status, "ok");
		cleanup(&r);
	}
	sigaction(SIGTERM, &was, NULL);
	snprintf(why, n, "of 60: cancelled %u, lost %u, the cancel never seen %u", good, lost, deaf);
	return good == 60;
}

/* 67. */
static bool c_placed(unsigned ctl, char *why, size_t n)
{
	static const struct { const char *state, *status, *detail, *why; enum copy_placed at; } t[] = {
		{ "closing", "ok", "9 1", "", COPY_PLACED_YES }, { "closing", "lost", "signal 9", "", COPY_PLACED_YES },
		{ "closing", "io", "0 usb-write end: exit 1", "usb-write: /mnt/usb1: the drive is gone (sdb1)", COPY_PLACED_YES },
		{ "swapping", "io", "0 usb-write end: exit 1", "usb-write: FAIL not read only", COPY_PLACED_YES },
		{ "swapping", "io", "0 usb-write end: exit 1", "usb-write: /mnt/usb1: the drive is gone (sdb1)", COPY_PLACED_MAYBE },
		{ "swapping", "lost", "signal 9", "", COPY_PLACED_MAYBE }, { "swapping", "io", "5 rename a to b", "", COPY_PLACED_NO },
		{ "syncing", "lost", "signal 9", "", COPY_PLACED_NO }, { "copying", "cancelled", "", "", COPY_PLACED_NO },
		{ "", "io", "0 usb-write 1 begin: exit 1", "usb-write: is marked dirty", COPY_PLACED_NO }, { "", "lost", "exit 127", "", COPY_PLACED_NO },
	};
	/* a package's file deleted: the same, and its folder's fsync; the library is not read again, and no toast */
	static const struct { const char *state, *status, *detail, *why; enum copy_placed at; } d[] = {
		{ "closing", "ok", "9 1", "", COPY_PLACED_YES }, { "closing", "lost", "signal 9", "", COPY_PLACED_YES },
		{ "closing", "io", "0 usb-write end: exit 1", "usb-write: FAIL not read only", COPY_PLACED_YES },
		{ "deleting", "lost", "signal 9", "", COPY_PLACED_MAYBE }, { "deleting", "io", "5 fsync the folder of a", "", COPY_PLACED_MAYBE },
		{ "deleting", "io", "5 remove a", "", COPY_PLACED_NO }, { "", "changed", "", "", COPY_PLACED_NO }, { "", "lost", "exit 127", "", COPY_PLACED_NO },
	};
	static struct copy_run r;
	bool ok = true;
	char toast[256];
	why[0] = 0;
	for (unsigned k = 0; k < sizeof d / sizeof d[0]; k++) {
		copy_init(&r);
		r.op = COPY_OP_DELETE_PACKAGE, r.wctl = ctl;
		snprintf(r.state, sizeof r.state, "%s", d[k].state), snprintf(r.status, sizeof r.status, "%s", d[k].status);
		snprintf(r.detail, sizeof r.detail, "%s", d[k].detail), snprintf(r.why, sizeof r.why, "%s", d[k].why);
		const enum copy_placed at = copy_placed_of(&r);
		const struct copy_end_plan p = copy_end_plan_of(&r, true, 0);
		if (at != d[k].at || p.reload || p.accept_empty || p.close_page || copy_end_toast(&r, COPY_EV_END, "A", "", "", toast, sizeof toast, 0))
			ok = false, snprintf(why + strlen(why), n - strlen(why), "a file: %s, \"%s %s\": %d, reload %d; ", d[k].state, d[k].status, d[k].detail, at, p.reload);
	}
	ok = ok && copy_writes_drive(COPY_OP_DELETE_PACKAGE, NULL, true) && !copy_writes_drive(COPY_OP_DELETE_PACKAGE, NULL, false);
	for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++) {
		copy_init(&r);
		r.op = COPY_OP_INSTALL;
		r.wctl = ctl;
		snprintf(r.state, sizeof r.state, "%s", t[k].state);
		snprintf(r.status, sizeof r.status, "%s", t[k].status);
		snprintf(r.detail, sizeof r.detail, "%s", t[k].detail);
		snprintf(r.why, sizeof r.why, "%s", t[k].why);
		const enum copy_placed at = copy_placed_of(&r);
		const bool reload = copy_end_plan_of(&r, false, 0).reload;
		r.op = COPY_OP_COPY;            /* a copy's plan is as it was */
		const struct copy_win w = copy_window_of(r.status, r.detail, r.why, 0);
		const bool as_was = copy_end_plan_of(&r, false, 0).reload == (!strcmp(r.status, "ok") || copy_win_done(&w));
		if (at != t[k].at || reload != (at != COPY_PLACED_NO) || !as_was)
			ok = false, snprintf(why + strlen(why), n - strlen(why), "%s, \"%s %s\": %d, reload %d; ", t[k].state, t[k].status, t[k].detail, at, reload);
	}
	return ok;
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "--root"))
		return fake(argc, argv);
	const ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
	if (sl <= 0)
		return 1;
	self[sl] = 0;
	signal(SIGPIPE, SIG_IGN);
	snprintf(args_path, sizeof args_path, "/tmp/copy_run_test.%d.args", (int)getpid());
	static const struct {
		const char *name;
		bool (*fn)(unsigned, char *, size_t);
		unsigned ctl;
		const char *ctl_name;
	} checks[] = {
		{ "1. ok: every line kind, the progress in order, end ok, reaped", c_ok, COPY_CTL_WHOLE_READS, "COPY_CTL_WHOLE_READS" },
		{ "1b. lines of other kinds ignored (a kind's word needs its space)", c_unknown, COPY_CTL_LOOSE_WORDS, "COPY_CTL_LOOSE_WORDS" },
		{ "2. an error end: its status and detail", c_error, COPY_CTL_END_NO_DETAIL, "COPY_CTL_END_NO_DETAIL" },
		{ "3. no end line: lost, exit 3", c_noend, COPY_CTL_NO_LOST, "COPY_CTL_NO_LOST" },
		{ "4. version 2: protocol, SIGTERM, nothing more taken", c_badver, COPY_CTL_ANY_VERSION, "COPY_CTL_ANY_VERSION" },
		{ "5. no header: protocol, no header", c_noheader, COPY_CTL_NO_HEADER_CHECK, "COPY_CTL_NO_HEADER_CHECK" },
		{ "6. a cancel mid-run: SIGTERM, end cancelled", c_cancel, COPY_CTL_NO_TERM, "COPY_CTL_NO_TERM" },
		{ "6b. a cancel after the end sends nothing", c_cancel_after, COPY_CTL_CANCEL_ANY, "COPY_CTL_CANCEL_ANY" },
		{ "7. an over-long line dropped whole", c_long, COPY_CTL_KEEP_LONG, "COPY_CTL_KEEP_LONG" },
		{ "7b. a last line with no newline taken", c_nonl, COPY_CTL_DROP_LAST, "COPY_CTL_DROP_LAST" },
		{ "8. no zombie after a run", c_zombie, COPY_CTL_NO_REAP, "COPY_CTL_NO_REAP" },
		{ "9. never blocking: a silent helper, every turn under 5 ms", c_nonblock, COPY_CTL_BLOCKING, "COPY_CTL_BLOCKING" },
		{ "10. a program that cannot run: refused, nothing started", c_cannot, COPY_CTL_NO_ACCESS_CHECK, "COPY_CTL_NO_ACCESS_CHECK" },
		{ "11. the --root is the library's root; the command lines", c_root, COPY_CTL_ROOT_FIXED, "COPY_CTL_ROOT_FIXED" },
		{ "12. refusals: no root", c_refusal, COPY_CTL_NO_ROOT_CHECK, "COPY_CTL_NO_ROOT_CHECK" },
		{ "12. refusals: a second start while one runs", c_refusal, COPY_CTL_NO_BUSY_CHECK, "COPY_CTL_NO_BUSY_CHECK" },
		{ "12. refusals: an answer while the start's sweep runs", c_refusal, COPY_CTL_NO_SWEEP_CHECK, "COPY_CTL_NO_SWEEP_CHECK" },
		{ "13. an end's plan", c_plan, COPY_CTL_RELOAD_ANY, "COPY_CTL_RELOAD_ANY" },
		{ "13b. an empty library kept or taken, by the plan", c_keep_old, COPY_CTL_EMPTY_NEVER, "COPY_CTL_EMPTY_NEVER" },
		{ "14. the child holds no fd >= 3 of the launcher's", c_fds, COPY_CTL_KEEP_FDS, "COPY_CTL_KEEP_FDS" },
		{ "14b. the child's signal mask is empty", c_mask, COPY_CTL_KEEP_MASK, "COPY_CTL_KEEP_MASK" },
		{ "15. the exit: SIGTERM first, the budget from it, SIGKILL, reaped", c_exit, COPY_CTL_BUDGET_LATE, "COPY_CTL_BUDGET_LATE" },
		{ "16. a 4000-byte source in the header", c_longsrc, COPY_CTL_SHORT_LINE, "COPY_CTL_SHORT_LINE" },
		{ "17. \"ariel-copy 2\" alone is version 2", c_shortv2, COPY_CTL_ANY_VERSION, "COPY_CTL_ANY_VERSION" },
		{ "18. a refused helper ignoring SIGTERM: SIGKILL, reaped", c_escalate, COPY_CTL_NO_ESCALATE, "COPY_CTL_NO_ESCALATE" },
		{ "19. the header's fields", c_header, COPY_CTL_LAX_HEADER, "COPY_CTL_LAX_HEADER" },
		{ "20. stdin and stdout closed: the pipe kept above fd 2", c_lowfds, COPY_CTL_LOW_FDS, "COPY_CTL_LOW_FDS" },
		{ "21. the end's toast, one line per status", c_toast_text, COPY_CTL_TOAST_SWAP, "COPY_CTL_TOAST_SWAP" },
		{ "21b. a failed delete's toast says it was a delete", c_toast_delete, COPY_CTL_TOAST_SWAP, "COPY_CTL_TOAST_SWAP" },
		{ "22. the end's toast once a run, on the end's turn", c_toast_once, COPY_CTL_TOAST_EVERY, "COPY_CTL_TOAST_EVERY" },
		{ "22. the end's toast never for the start's sweep", c_toast_once, COPY_CTL_TOAST_SWEEP, "COPY_CTL_TOAST_SWEEP" },
		{ "23. a refused answer's toast", c_refuse_toast, COPY_CTL_REFUSE_SILENT, "COPY_CTL_REFUSE_SILENT" },
		{ "24. the pause: stopped at a title's start, silent, resumed at its end", c_pause_real, COPY_PCTL_NEVER_STOP,
		  "COPY_PCTL_NEVER_STOP" },
		{ "24. the pause: stopped at a title's start, silent, resumed at its end", c_pause_real, COPY_PCTL_NEVER_CONT,
		  "COPY_PCTL_NEVER_CONT" },
		{ "25. each title event's decision (Home keeps it stopped)", c_pause_events, COPY_PCTL_HOME_RESUMES,
		  "COPY_PCTL_HOME_RESUMES" },
		{ "25. each title event's decision (every end resumes it)", c_pause_events, COPY_PCTL_NEVER_CONT,
		  "COPY_PCTL_NEVER_CONT" },
		{ "26. no signal to a helper not running or reaped", c_pause_reaped, COPY_PCTL_ANY_PID, "COPY_PCTL_ANY_PID" },
		{ "27. the exit with the helper stopped: it ends by itself in the budget", c_pause_exit, COPY_PCTL_CANCEL_NO_CONT,
		  "COPY_PCTL_CANCEL_NO_CONT" },
		{ "28. Play of a title being deleted refused, of the others not", c_play_refused, COPY_PCTL_PLAY_ANY,
		  "COPY_PCTL_PLAY_ANY" },
		{ "29. an answer waits for the report and starts after it", c_wait, COPY_WCTL_NO_WAIT, "COPY_WCTL_NO_WAIT" },
		{ "30. the title and the storage looked at again at the start", c_recheck, COPY_WCTL_NO_RECHECK, "COPY_WCTL_NO_RECHECK" },
		{ "30. the title and the storage looked at again at the start", c_recheck, COPY_WCTL_MOUNT_ONLY, "COPY_WCTL_MOUNT_ONLY" },
		{ "31. a refused drive's toast by its reason", c_begin, COPY_WCTL_ONE_REASON, "COPY_WCTL_ONE_REASON" },
		{ "31. a refused drive's toast by its reason", c_begin, COPY_WCTL_NO_RESTART, "COPY_WCTL_NO_RESTART" },
		{ "31. a refused drive's toast by its reason", c_begin, COPY_WCTL_NO_UNCLEAN, "COPY_WCTL_NO_UNCLEAN" },
		{ "32. the work done, the drive not closed", c_not_closed, COPY_WCTL_END_FAILED, "COPY_WCTL_END_FAILED" },
		{ "32. the work done, the drive not closed", c_not_closed, COPY_WCTL_NO_RESTART, "COPY_WCTL_NO_RESTART" },
		{ "33. the failed runs' log", c_log, COPY_WCTL_LOG_GROWS, "COPY_WCTL_LOG_GROWS" },
		{ "33. the failed runs' log", c_log, COPY_WCTL_LOG_ALL, "COPY_WCTL_LOG_ALL" },
		{ "34. the start's sweep never beside a report", c_sweep_due, COPY_WCTL_SWEEP_ANY, "COPY_WCTL_SWEEP_ANY" },
		{ "35. a busy refusal says what the other title does", c_refuse_op, 1, "every run called a copy" },
		{ "36. a delete's --with-nested is the count its question named", c_with, 1, "the option left out" },
		{ "37. the question's list: its folder's games, another question's never", c_nest, 1, "the list kept for another folder" },
		{ "38. the answer only on the folder the question was on", c_quest, COPY_WCTL_ANY_FOLDER, "COPY_WCTL_ANY_FOLDER" },
		{ "39. the damaged titles", c_damaged, DMG_CTL_ONE_MARK, "DMG_CTL_ONE_MARK" },
		{ "39. the damaged titles", c_damaged, DMG_CTL_WITH_LIBRARY, "DMG_CTL_WITH_LIBRARY" },
		{ "39. the damaged titles", c_damaged, DMG_CTL_HOLDS_ROOT, "DMG_CTL_HOLDS_ROOT" },
		{ "39. the damaged titles", c_damaged, DMG_CTL_NO_STOP, "DMG_CTL_NO_STOP" },
		{ "40. when they are looked for", c_due, DMG_CTL_ANY_TIME, "DMG_CTL_ANY_TIME" },
		{ "41. a size's walk stopped", c_walk_stop, 1, "the flag not looked at" },
		{ "42. the real ariel_copy: games added after the question refuse the delete", c_real, 1, "the new count passed unasked" },
		{ "43. held under an open title and at the launcher's stop", c_holds, COPY_WCTL_NO_TITLE, "COPY_WCTL_NO_TITLE" },
		{ "43. held under an open title and at the launcher's stop", c_holds, COPY_WCTL_NO_STOP, "COPY_WCTL_NO_STOP" },
		{ "44. an answer while another waits; no Cancel of a running delete", c_second_answer, COPY_WCTL_CANCEL_DELETE,
		  "COPY_WCTL_CANCEL_DELETE" },
		{ "45. the real ariel_copy: the id linked to another copy during the wait", c_other_copy,
		  COPY_WCTL_MOUNT_ONLY | COPY_WCTL_BY_LINK, "COPY_WCTL_MOUNT_ONLY | COPY_WCTL_BY_LINK" },
		{ "46. the real ariel_copy: the same after the last look", c_start_gap, COPY_WCTL_BY_LINK, "COPY_WCTL_BY_LINK" },
		{ "47. the real ariel_copy: another folder at the same path", c_same_path, COPY_WCTL_BY_LINK, "COPY_WCTL_BY_LINK" },
		{ "48. the internal SSD's readers gone before a delete there", c_ssd_clear, COPY_WCTL_SSD_READERS, "COPY_WCTL_SSD_READERS" },
		{ "49. a question while the internal SSD is busy", c_ssd_quest, 1, "listed at once" },
		{ "50. Play while the internal SSD is busy", c_ssd_play, COPY_WCTL_SSD_OPEN, "COPY_WCTL_SSD_OPEN" },
		{ "51. the log written off the menu's thread", c_log_post, 1, "each line waited for" },
		{ "52. a drive swapped, the question open before the SSD was busy (FAT)", c_swap_before_fat, COPY_WCTL_QUEST_RETAKE,
		  "COPY_WCTL_QUEST_RETAKE" },
		{ "53. a drive swapped, the question opened during it (FAT)", c_swap_in_fat, COPY_WCTL_QUEST_RETAKE,
		  "COPY_WCTL_QUEST_RETAKE" },
		{ "54. a drive swapped, the question open before (real inodes)", c_swap_before_ino, COPY_WCTL_QUEST_RETAKE,
		  "COPY_WCTL_QUEST_RETAKE" },
		{ "55. a drive swapped, the question opened during it (real inodes)", c_swap_in_ino, COPY_WCTL_QUEST_RETAKE,
		  "COPY_WCTL_QUEST_RETAKE" },
		{ "56. another disk in the internal SSD's place", c_swap_ssd, COPY_WCTL_ANY_SSD,
		  "COPY_WCTL_ANY_SSD" },
		{ "57. a USB title's question while the SSD is busy", c_swap_usb_busy, COPY_WCTL_QUEST_RETAKE,
		  "COPY_WCTL_QUEST_RETAKE" },
		{ "58. a drive changed before the question opens", c_open_usb, COPY_WCTL_QUEST_OPEN, "COPY_WCTL_QUEST_OPEN" },
		{ "59. the same, a damaged title", c_open_bad, COPY_WCTL_QUEST_OPEN, "COPY_WCTL_QUEST_OPEN" },
		{ "60. the internal SSD changed before the question opens", c_open_ssd, COPY_WCTL_QUEST_OPEN, "COPY_WCTL_QUEST_OPEN" },
		{ "60. the internal SSD changed before the question opens", c_open_ssd, COPY_WCTL_ANY_SSD, "COPY_WCTL_ANY_SSD" },
		{ "61. a delete's count of files", c_removed, COPY_WCTL_NO_REMOVED, "COPY_WCTL_NO_REMOVED" },
		{ "62. a delete's full bar held, and given up at once", c_hold, COPY_WCTL_NO_HOLD, "COPY_WCTL_NO_HOLD" },
		{ "62. a delete's full bar held, and given up at once", c_hold, COPY_WCTL_HOLD_ALL, "COPY_WCTL_HOLD_ALL" },
		{ "63. no Cancel once a title is being removed", c_removing, COPY_WCTL_MOVE_CANCEL, "COPY_WCTL_MOVE_CANCEL" },
		{ "64. an install", c_install, COPY_WCTL_NO_BLOCKS, "COPY_WCTL_NO_BLOCKS" },
		{ "64. an install", c_install, COPY_WCTL_INSTALL_TOAST, "COPY_WCTL_INSTALL_TOAST" },
		{ "65. an install told which drive", c_to, 1, "the option left out" },
		{ "66. a cancel right after the start", c_cancel_at_once, COPY_WCTL_TERM_LOST, "COPY_WCTL_TERM_LOST" },
		{ "67. an install in its place or not", c_placed, COPY_WCTL_PLACED_OK, "COPY_WCTL_PLACED_OK" },
	};
	const size_t nc = sizeof checks / sizeof checks[0];
	char why[2048], what[2600];
	unsigned judged = 0;
	for (size_t k = 0; k < nc; k++) {
		if (k && checks[k].fn == checks[k - 1].fn)
			continue;       /* the same check, its next control below */
		judged++;
		const bool ok = checks[k].fn(0, why, sizeof why);
		snprintf(what, sizeof what, "%s: %s", checks[k].name, why);
		expect(ok, what);
	}
	printf("== controls (each fed into its check, which must fail)\n");
	unsigned seen = 0;
	for (size_t k = 0; k < nc; k++) {
		const bool c = !checks[k].fn(checks[k].ctl, why, sizeof why);
		printf("        %s (%s): %s: %s\n", checks[k].ctl_name, checks[k].name, why, c ? "seen" : "NOT SEEN");
		seen += c;
	}
	unlink(args_path);
	expect(seen == nc, "every control seen");
	printf("copy_run_test: %u checks, %d failed, %u of %zu controls seen\n", judged, fails, seen, nc);
	return fails || seen != nc;
}
