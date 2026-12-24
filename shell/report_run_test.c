/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - launcher/report_run.h, the launcher's side of ariel_report (sdk/PROPOSAL-error-reports.md step 4b),
 * against a fake helper and the real program (CPU only).
 *
 *   ./report_run_test [ariel_report]        (make -C shell check; the program defaults to ./ariel_report)
 *
 * The fake is this program itself: started as "<self> --root R --out-dir D ..." (report_argv_of's command line) with
 * REPORT_FAKE set, it acts the end that names and writes its arguments to REPORT_FAKE_ARGS when set. Every check is a
 * predicate of a control word (launcher/report_run.h REPORT_CTL_*): run with 0 it is the check; run with its control's
 * word the defect is fed into the same predicate, which must fail. The checks (and their controls):
 *   1. the target (6A) from a fake <root>/proc/mounts and <root>/run/ariel/system-disk: ARIEL-GAMES at /mnt/usb7 (a
 *      partition of the system disk) first, over a drive at /mnt/usb0; a /mnt/usb7 of another disk is a plain drive
 *      (ANY_USB7)
 *  1b. only exFAT and FAT are targets: an NTFS drive at /mnt/usb1 passed over for a FAT one at /mnt/usb2; NTFS alone
 *      or /mnt/ext1 alone is no drive (ANY_FS)
 *  1c. a mount point's last /proc/mounts entry is its own (usb-write:73): /mnt/usb3 NTFS, then exFAT over it (FIRST_ENTRY)
 *  1d. report_part_of: sda3 of sda, nvme0n1p3 of nvme0n1; not sda itself, sdab1, sda3x (no control: a table of cases,
 *      its defects are 1's)
 *   2. the command line: every option for the target and the run's facts, --usb <N> last (NO_USB)
 *   3. where the title ran from: /user/app, /mnt/usbN, /mnt/ext1 under the root, else the folder; the log's length
 *      (RAN_RAW)
 *   4. a save: exit 0 and "saved <out> <bytes>": SAVED, the file, the status lines for ARIEL-GAMES and a USB drive;
 *      the fake got exactly the command line (OK_EXIT_ONLY on an exit 0 with no line: taken as saved)
 *   5. a refusal: usb-write's own line is the reason ("usb-write: ... dirty ..."), not ariel_report's "begin: exit 1";
 *      the status "Report not saved: <reason>" (REASON_FIRST; NO_STDERR: the reason lost, two controls of one check)
 *   6. a usage error (exit 2): ariel_report's line is the reason; a signal with no line: "signal 9" (no control: 5's)
 *   7. Save's decisions: idle starts; saving does nothing (BUSY_START); this notice's Saved does nothing (RESAVE); an
 *      older notice's Saved, a failure, no drive each start again
 *  7b. Save while ariel_copy writes a drive (a move, a copy or a delete on a drive, the start's sweep) starts nothing and
 *      says why; a copy to console storage or a delete there does not stop it; saving and Saved keep 7's (OVER_COPY)
 *   8. the status line belongs to its notice: none for a newer notice, the "no drive" words; a newer notice whose
 *      Save found an older save going says "A report is still being saved" (STALE_GEN)
 *   9. the cancel: SIGTERM to the helper's pid only: the fake (a group leader with a child of its own) ends
 *      "cancelled", its child still alive (KILL_GROUP)
 *  10. no zombie: the run ends, its pid reaped (NO_REAP)
 *  11. the launcher's exit: an answering helper ends by itself (1), a stubborn one is SIGKILLed at the budget and
 *      reaped (2) (NO_KILL)
 *  11b. both helpers at the exit (helpers_shutdown_finish): a copy and a report helper both left unreaped after the
 *      budget (COPY_CTL_NO_KILL, REPORT_CTL_NO_KILL: as helpers stuck in a flush) are given up on within one SIGKILL
 *      window, the budget + COPY_KILL_WAIT_MS + 250 ms at most, codes 3 and 3 (SERIAL_EXIT: two windows)
 *  13. the time limit (report_watch, its limits cut to 200 ms here): a helper that answers SIGTERM and one that
 *      ignores it (then SIGKILLed) both end FAILED "timed out after 1 s" within 2 s (NO_TIMEOUT)
 *  12. the real ariel_report (--usb-write none, a fake root): SAVED, the zip there under <root>/mnt/usb7/ARIEL-REPORTS,
 *      its name AR-201_<id>_<stamp>.zip (NO_USB: the folder never made, a failure)
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "launcher/report_run.h"

/* ---- the fake helper ---- */

static volatile sig_atomic_t fake_term;
static void fake_on_term(int s) { fake_term = s; }

static int fake(int argc, char **argv)
{
	const char *sc = getenv("REPORT_FAKE"), *ap = getenv("REPORT_FAKE_ARGS");
	if (ap) {
		FILE *f = fopen(ap, "w");
		if (f) {
			for (int i = 1; i < argc; i++)
				fprintf(f, "%s\x1f", argv[i]);
			fclose(f);
		}
	}
	const char *dir = "";
	for (int i = 1; i + 1 < argc; i++)
		if (!strcmp(argv[i], "--out-dir"))
			dir = argv[i + 1];
	if (!strcmp(sc, "ok")) {
		printf("saved %s/AR-201_PPSA01234_20261219-101112.zip 4321\n", dir);
		return 0;
	}
	if (!strcmp(sc, "noline"))
		return 0;
	if (!strcmp(sc, "dirty")) {
		fprintf(stderr, "usb-write: /mnt/usb0 (sdb1) is marked dirty: check the drive on a PC first\n");
		fprintf(stderr, "ariel_report: usb-write 0 begin: exit 1\n");
		return 1;
	}
	if (!strcmp(sc, "usage")) {
		fprintf(stderr, "ariel_report: --code: AR-NNN\nusage: ariel_report [--root R] ...\n");
		return 2;
	}
	if (!strcmp(sc, "kill9")) {
		raise(SIGKILL);
		return 0;
	}
	if (!strcmp(sc, "slow") || !strcmp(sc, "stubborn")) {
		/* a group of its own with a child in it: the cancel must reach the fake, not its group */
		setpgid(0, 0);
		struct sigaction sa = { .sa_handler = !strcmp(sc, "slow") ? fake_on_term : SIG_IGN };
		sigaction(SIGTERM, &sa, NULL);  /* before the child's pid is written: the test cancels once it sees it */
		const pid_t c = fork();
		if (!c) {
			signal(SIGTERM, SIG_DFL);
			for (;;)
				pause();
		}
		const char *cp = getenv("REPORT_FAKE_CHILD");
		if (cp) {
			FILE *f = fopen(cp, "w");
			if (f) {
				fprintf(f, "%d\n", (int)c);
				fclose(f);
			}
		}
		for (int k = 0; k < 1000 && !fake_term; k++)
			usleep(10000);
		if (fake_term) {
			fprintf(stderr, "ariel_report: cancelled (signal %d): nothing saved\n", (int)fake_term);
			return 1;
		}
		return 3;
	}
	return 9;
}

/* ---- the checks ---- */

static int fails;
static char self[4096], real_prog[4096], tmpd[] = "/tmp/report_run_test.XXXXXX";

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void put(const char *root, const char *rel, const char *text)
{
	char p[PATH_MAX], d[PATH_MAX];
	snprintf(p, sizeof p, "%s%s", root, rel);
	snprintf(d, sizeof d, "%s", p);
	for (char *s = d + strlen(root) + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(d, 0755);
		*s = '/';
	}
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

/* A fresh root under tmpd named n, its mounts and its system disk. */
static const char *root_of(const char *n, const char *mounts, const char *disk)
{
	static char r[PATH_MAX];
	snprintf(r, sizeof r, "%s/%s", tmpd, n);
	mkdir(r, 0755);
	put(r, "/proc/mounts", mounts);
	if (disk)
		put(r, "/run/ariel/system-disk", disk);
	return r;
}

#define M_GAMES "/dev/sda3 /mnt/usb7 exfat ro,nosuid,nodev,iocharset=utf8 0 0\n"
#define M_USB0  "/dev/sdb1 /mnt/usb0 vfat ro,nosuid,nodev,utf8 0 0\n"

static bool c_games(unsigned ctl, char *why, size_t n)
{
	struct report_target t;
	const char *r = root_of("games", "proc /proc proc rw 0 0\n" M_USB0 M_GAMES, "sda\n");
	report_target_of(r, &t, ctl);
	char want[PATH_MAX];
	snprintf(want, sizeof want, "%s/mnt/usb7/ARIEL-REPORTS", r);
	const bool a = t.drive == 7 && t.games && !strcmp(t.dir, want);
	const char *r2 = root_of("other7", M_USB0 "/dev/sdc1 /mnt/usb7 exfat ro 0 0\n", "sda\n");
	struct report_target u;
	report_target_of(r2, &u, ctl);
	const bool b = u.drive == 0 && !u.games;
	snprintf(why, n, "ARIEL-GAMES: drive %d games %d (%s); another disk's usb7 with usb0: drive %d games %d", t.drive,
	         t.games, t.dir, u.drive, u.games);
	return a && b;
}

static bool c_fs(unsigned ctl, char *why, size_t n)
{
	struct report_target t, u, v;
	report_target_of(root_of("fs", "/dev/sdb1 /mnt/usb1 ntfs3 ro 0 0\n/dev/sdc1 /mnt/usb2 vfat ro 0 0\n", NULL), &t, ctl);
	report_target_of(root_of("ntfs", "/dev/sdb1 /mnt/usb1 ntfs3 ro 0 0\n", "sda\n"), &u, ctl);
	report_target_of(root_of("ext1", "/dev/nvme0n1p1 /mnt/ext1 exfat ro 0 0\n/dev/sdb1 /mnt/usb10 vfat ro 0 0\n", "sda\n"),
	                 &v, ctl);
	snprintf(why, n, "ntfs+vfat: drive %d; ntfs alone: %d; ext1 and usb10: %d", t.drive, u.drive, v.drive);
	return t.drive == 2 && u.drive == -1 && v.drive == -1;
}

static bool c_last(unsigned ctl, char *why, size_t n)
{
	struct report_target t;
	report_target_of(root_of("last", "/dev/sdb1 /mnt/usb3 ntfs3 ro 0 0\n/dev/sdb1 /mnt/usb3 exfat ro 0 0\n", "sda\n"), &t,
	                 ctl);
	snprintf(why, n, "usb3 ntfs3 then exfat: drive %d", t.drive);
	return t.drive == 3;
}

static bool c_part(char *why, size_t n)
{
	const bool ok = report_part_of("/dev/sda3", "sda") && report_part_of("/dev/nvme0n1p3", "nvme0n1") &&
	                report_part_of("/dev/sda12", "sda") && !report_part_of("/dev/sda", "sda") &&
	                !report_part_of("/dev/sdab1", "sda") && !report_part_of("/dev/sda3x", "sda") &&
	                !report_part_of("/dev/sda3", "") && !report_part_of("sda3", "sda");
	snprintf(why, n, "the partition table of cases");
	return ok;
}

static void args_join(const char *const *argv, char *out, size_t n)
{
	out[0] = 0;
	for (unsigned i = 0; argv[i]; i++)
		snprintf(out + strlen(out), n - strlen(out), "%s\x1f", argv[i]);
}

static const struct report_src g_src = { "PPSA01234", "/R/user/app/PPSA01234", "/mnt/usb0", 5678, 4242 };

static bool c_argv(unsigned ctl, char *why, size_t n)
{
	struct report_target t = { 7, true, "/R/mnt/usb7/ARIEL-REPORTS" };
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	report_argv_of("/usr/bin/ariel_report", "/R", &t, "AR-201", "A missing import", "libSceNet sceNetSocket",
	               "[trap] x", &g_src, &nums, argv, ctl);
	char got[2048];
	args_join(argv, got, sizeof got);
	const char *want = "/usr/bin/ariel_report\x1f--root\x1f/R\x1f--out-dir\x1f/R/mnt/usb7/ARIEL-REPORTS\x1f--code\x1f"
	                   "AR-201\x1f--title-id\x1fPPSA01234\x1f--summary\x1f" "A missing import\x1f--subject\x1f"
	                   "libSceNet sceNetSocket\x1f--detail\x1f[trap] x\x1f--title-dir\x1f/R/user/app/PPSA01234\x1f"
	                   "--ran-from\x1f/mnt/usb0\x1f--log-offset\x1f" "5678\x1f--pid\x1f" "4242\x1f--usb\x1f" "7\x1f";
	/* a titles.conf line: no folder, no place, no pid; the id "" kept (ariel_report's "unknown-title") */
	struct report_src s0 = { "", "", "", 0, 0 };
	const char *argv0[REPORT_ARGS];
	report_argv_of("/p", "", &t, "AR-304", "", "", "", &s0, &nums, argv0, ctl);
	char got0[1024];
	args_join(argv0, got0, sizeof got0);
	const char *want0 = "/p\x1f--root\x1f/\x1f--out-dir\x1f/R/mnt/usb7/ARIEL-REPORTS\x1f--code\x1f" "AR-304\x1f"
	                    "--title-id\x1f\x1f--summary\x1f\x1f--subject\x1f\x1f--detail\x1f\x1f--log-offset\x1f" "0\x1f"
	                    "--usb\x1f" "7\x1f";
	snprintf(why, n, "the command line %s", strcmp(got, want) ? "differs" : strcmp(got0, want0) ? "(no facts) differs" : "");
	return !strcmp(got, want) && !strcmp(got0, want0);
}

static bool c_ran(unsigned ctl, char *why, size_t n)
{
	static const char *const cases[][3] = {
		{ "/R", "/R/user/app/PPSA01234", "/user/app" },
		{ "/R", "/R/mnt/usb2/games/PPSA01234", "/mnt/usb2" },
		{ "", "/mnt/usb7/PPSA01234", "/mnt/usb7" },
		{ "/", "/mnt/ext1/homebrew/X", "/mnt/ext1" },
		{ "", "/mnt/usb2x/X", "/mnt/usb2x/X" },
		{ "/R", "/home/u/games/X", "/home/u/games/X" },
		{ "/R", "/Rx/user/app/X", "/Rx/user/app/X" },
	};
	bool ok = true;
	for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		char out[PATH_MAX];
		report_ran_from_of(cases[i][0], cases[i][1], out, sizeof out, ctl);
		if (strcmp(out, cases[i][2])) {
			snprintf(why, n, "%s under %s: \"%s\", not \"%s\"", cases[i][1], cases[i][0], out, cases[i][2]);
			ok = false;
		}
	}
	const char *r = root_of("log", "", NULL);
	put(r, REPORT_LOG, "0123456789");
	const unsigned long long off = report_log_offset_of(r), none = report_log_offset_of("/nonexistent-root");
	if (off != 10 || none != 0) {
		snprintf(why, n, "the log's length %llu (10), a missing log %llu (0)", off, none);
		ok = false;
	}
	if (ok)
		snprintf(why, n, "seven places, the log's length");
	return ok;
}

/* A run of the fake to its end (2 s at most): true when it ended. */
static char args_path[PATH_MAX], child_path[PATH_MAX];
static bool run_fake(struct report_run *r, const char *sc, const struct report_target *t, unsigned gen, unsigned ctl,
                     bool cancel)
{
	setenv("REPORT_FAKE", sc, 1);
	setenv("REPORT_FAKE_ARGS", args_path, 1);
	setenv("REPORT_FAKE_CHILD", child_path, 1);
	unlink(args_path);
	unlink(child_path);
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	report_argv_of(self, "/R", t, "AR-201", "A missing import", "libSceNet sceNetSocket", "[trap] x", &g_src, &nums,
	               argv, ctl);
	char err[256];
	report_init(r);
	r->tgt = *t;
	if (report_start(r, argv, gen, ctl, err, sizeof err)) {
		printf("        report_start: %s\n", err);
		return false;
	}
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	bool sent = false;
	for (;;) {
		if (report_poll(r, NULL, NULL))
			return true;
		if (cancel && !sent && !access(child_path, F_OK)) {
			usleep(20000);          /* the fake's handler in place */
			report_cancel(r);
			sent = true;
		}
		struct timespec t1;
		clock_gettime(CLOCK_MONOTONIC, &t1);
		if ((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 > 2000)
			return false;
		usleep(2000);
	}
}

static void cleanup(struct report_run *r)
{
	if (r->pid > 0 && !r->reaped) {
		kill(r->pid, SIGKILL);
		waitpid(r->pid, NULL, 0);
		r->reaped = true;
	}
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
}

static const struct report_target T_GAMES = { 7, true, "/R/mnt/usb7/ARIEL-REPORTS" };
static const struct report_target T_USB0 = { 0, false, "/R/mnt/usb0/ARIEL-REPORTS" };

static bool c_saved(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	bool ok = run_fake(&r, "ok", &T_GAMES, 3, ctl, false);
	char st[400] = "", st2[400] = "", got[2048] = "", want[2048];
	ok = ok && r.at == REPORT_SAVED && !strcmp(r.file, "AR-201_PPSA01234_20261219-101112.zip") &&
	     !strcmp(r.path, "/R/mnt/usb7/ARIEL-REPORTS/AR-201_PPSA01234_20261219-101112.zip");
	report_status_text(&r, 3, st, sizeof st, ctl);
	ok = ok && !strcmp(st, "Saved to ARIEL-GAMES\\ARIEL-REPORTS\\AR-201_PPSA01234_20261219-101112.zip");
	r.tgt = T_USB0;
	report_status_text(&r, 3, st2, sizeof st2, ctl);
	ok = ok && !strcmp(st2, "Saved to USB drive 1: ARIEL-REPORTS\\AR-201_PPSA01234_20261219-101112.zip");
	FILE *f = fopen(args_path, "r");
	if (f) {
		got[fread(got, 1, sizeof got - 1, f)] = 0;
		fclose(f);
	}
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	report_argv_of(self, "/R", &T_GAMES, "AR-201", "A missing import", "libSceNet sceNetSocket", "[trap] x", &g_src,
	               &nums, argv, ctl);
	args_join(argv + 1, want, sizeof want);
	ok = ok && !strcmp(got, want);
	cleanup(&r);
	/* an exit 0 with no line is no save */
	struct report_run q;
	const bool e = run_fake(&q, "noline", &T_GAMES, 3, ctl, false);
	ok = ok && e && q.at == REPORT_FAILED && !strcmp(q.reason, "exit 0");
	snprintf(why, n, "saved %s \"%s\" | \"%s\" | the fake's args %s | no line: %s \"%s\"", report_at_word[r.at], st, st2,
	         strcmp(got, want) ? "differ" : "equal", report_at_word[q.at], q.reason);
	cleanup(&q);
	return ok;
}

static bool c_refused(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	const bool e = run_fake(&r, "dirty", &T_USB0, 1, ctl, false);
	char st[400];
	report_status_text(&r, 1, st, sizeof st, ctl);
	const char *want = "/mnt/usb0 (sdb1) is marked dirty: check the drive on a PC first";
	snprintf(why, n, "%s, reason \"%s\", status \"%s\"", report_at_word[r.at], r.reason, st);
	cleanup(&r);
	return e && r.at == REPORT_FAILED && !strcmp(r.reason, want) && !strncmp(st, NOTE_SAVE_FAIL, strlen(NOTE_SAVE_FAIL)) &&
	       !strcmp(st + strlen(NOTE_SAVE_FAIL), want);
}

static bool c_usage(char *why, size_t n)
{
	struct report_run r, k;
	const bool e = run_fake(&r, "usage", &T_USB0, 1, 0, false), f = run_fake(&k, "kill9", &T_USB0, 1, 0, false);
	snprintf(why, n, "usage: \"%s\"; killed: \"%s\"", r.reason, k.reason);
	cleanup(&r);
	cleanup(&k);
	return e && f && r.at == REPORT_FAILED && !strcmp(r.reason, "--code: AR-NNN") && k.at == REPORT_FAILED &&
	       !strcmp(k.reason, "signal 9");
}

static bool c_press(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	report_init(&r);
	const bool idle = report_press_of(&r, 1, ctl) == REPORT_PRESS_START;
	r.at = REPORT_RUNNING;
	r.gen = 1;
	const bool busy = report_press_of(&r, 1, ctl) == REPORT_PRESS_BUSY && report_press_of(&r, 2, ctl) == REPORT_PRESS_BUSY;
	r.at = REPORT_SAVED;
	const bool done = report_press_of(&r, 1, ctl) == REPORT_PRESS_DONE;
	const bool older = report_press_of(&r, 2, ctl) == REPORT_PRESS_START;
	r.at = REPORT_FAILED;
	const bool again = report_press_of(&r, 1, ctl) == REPORT_PRESS_START;
	r.at = REPORT_NO_DRIVE;
	const bool plug = report_press_of(&r, 1, ctl) == REPORT_PRESS_START;
	snprintf(why, n, "idle %d busy %d done %d older %d failed %d no-drive %d", idle, busy, done, older, again, plug);
	return idle && busy && done && older && again && plug;
}

static bool c_beside(unsigned ctl, char *why, size_t n)
{
	static const struct { enum copy_op op; const char *target; bool on_drive, writes; } t[] = {
		{ COPY_OP_COPY, "console", true, false }, { COPY_OP_COPY, "usb0", false, true }, { COPY_OP_MOVE, "usb0", false, true },
		{ COPY_OP_MOVE, "console", true, true }, { COPY_OP_DELETE, "", true, true }, { COPY_OP_DELETE, "", false, false },
		{ COPY_OP_SWEEP, "", false, true },
	};
	struct report_run r;
	unsigned bad = 0;
	for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++) {
		report_init(&r);
		const bool w = copy_writes_drive(t[k].op, t[k].target, t[k].on_drive);
		bad += w != t[k].writes || report_press_beside(&r, 1, w, ctl) != (w ? REPORT_PRESS_COPY : REPORT_PRESS_START);
	}
	char line[200];
	r.at = REPORT_COPY_BUSY;
	r.gen = 1;
	const bool said = report_status_text(&r, 1, line, sizeof line, 0) && !strcmp(line, NOTE_COPY_BUSY),
	           again = report_press_beside(&r, 1, false, ctl) == REPORT_PRESS_START;
	r.at = REPORT_RUNNING;
	const bool busy = report_press_beside(&r, 1, true, ctl) == REPORT_PRESS_BUSY;
	r.at = REPORT_SAVED;
	const bool done = report_press_beside(&r, 1, true, ctl) == REPORT_PRESS_DONE;
	snprintf(why, n, "%u runs wrong; \"%s\"; Save after it %d; saving %d, saved %d", bad, line, again, busy, done);
	return !bad && said && again && busy && done;
}

static bool c_gen(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	report_init(&r);
	char a[400], b[400], c[400];
	const bool idle = !report_status_text(&r, 0, a, sizeof a, ctl);
	r.at = REPORT_NO_DRIVE;
	r.gen = 4;
	const bool mine = report_status_text(&r, 4, b, sizeof b, ctl) && !strcmp(b, NOTE_NO_DRIVE);
	const bool newer = !report_status_text(&r, 5, c, sizeof c, ctl);
	r.at = REPORT_RUNNING;
	const bool saving = report_status_text(&r, 4, a, sizeof a, ctl) && !strcmp(a, NOTE_SAVING);
	char d[400] = "", e[400] = "";
	r.busy_gen = 5;
	const bool busy = report_status_text(&r, 5, d, sizeof d, ctl) && !strcmp(d, NOTE_SAVE_BUSY);
	const bool other = !report_status_text(&r, 6, e, sizeof e, ctl);
	snprintf(why, n, "idle none %d, its own \"%s\", a newer notice none %d (\"%s\"), saving \"%s\", the busy notice "
	         "\"%s\", another none %d", idle, b, newer, c, a, d, other);
	return idle && mine && newer && saving && busy && other;
}

static char proc_state(pid_t pid)
{
	char p[64], b[512];
	snprintf(p, sizeof p, "/proc/%d/stat", (int)pid);
	FILE *f = fopen(p, "r");
	if (!f)
		return 0;
	const size_t k = fread(b, 1, sizeof b - 1, f);
	fclose(f);
	b[k] = 0;
	const char *e = strrchr(b, ')');
	return e && e[1] == ' ' ? e[2] : 0;
}

static pid_t read_child(void)
{
	int c = 0;
	FILE *f = fopen(child_path, "r");
	if (f) {
		if (fscanf(f, "%d", &c) != 1)
			c = 0;
		fclose(f);
	}
	return c;
}

static bool c_cancel(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	const bool e = run_fake(&r, "slow", &T_USB0, 1, ctl, true);
	const pid_t c = read_child();
	usleep(50000);
	const char cs = c > 0 ? proc_state(c) : 0;
	const bool alive = c > 0 && cs && cs != 'Z' && cs != 'X';
	snprintf(why, n, "%s, reason \"%s\", the fake's child %d state %c", report_at_word[r.at], r.reason, (int)c, cs ? cs : '-');
	if (c > 0)
		kill(c, SIGKILL);
	cleanup(&r);
	return e && r.at == REPORT_FAILED && !strcmp(r.reason, "cancelled (signal 15): nothing saved") && alive;
}

static bool c_reap(unsigned ctl, char *why, size_t n)
{
	struct report_run r;
	const bool e = run_fake(&r, "ok", &T_USB0, 1, ctl, false);
	errno = 0;
	const bool gone = r.pid > 0 && waitpid(r.pid, NULL, WNOHANG) < 0 && errno == ECHILD;
	snprintf(why, n, "ended %d, the pid %s", e, gone ? "reaped" : "not reaped");
	cleanup(&r);
	return e && gone;
}

static bool c_exit(unsigned ctl, char *why, size_t n)
{
	struct report_run r, s;
	char err[256];
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	report_argv_of(self, "/R", &T_USB0, "AR-201", "", "", "", &g_src, &nums, argv, 0);
	setenv("REPORT_FAKE_CHILD", child_path, 1);
	unsetenv("REPORT_FAKE_ARGS");
	/* an answering helper */
	setenv("REPORT_FAKE", "slow", 1);
	unlink(child_path);
	report_init(&r);
	report_start(&r, argv, 1, ctl, err, sizeof err);
	for (int k = 0; k < 200 && access(child_path, F_OK); k++)
		usleep(5000);
	usleep(20000);
	const pid_t c1 = read_child();
	const uint64_t d1 = report_shutdown_begin(&r, 300);
	const int k1 = report_shutdown_finish(&r, d1, NULL, NULL);
	/* a stubborn one */
	setenv("REPORT_FAKE", "stubborn", 1);
	unlink(child_path);
	report_init(&s);
	report_start(&s, argv, 1, ctl, err, sizeof err);
	for (int k = 0; k < 200 && access(child_path, F_OK); k++)
		usleep(5000);
	usleep(20000);
	const pid_t c2 = read_child();
	const uint64_t d2 = report_shutdown_begin(&s, 300);
	const int k2 = report_shutdown_finish(&s, d2, NULL, NULL);
	snprintf(why, n, "answering: %d (%s \"%s\"); stubborn: %d, reaped %d", k1, report_at_word[r.at], r.reason, k2, s.reaped);
	const bool ok = k1 == 1 && r.at == REPORT_FAILED && k2 == 2 && s.reaped;
	cleanup(&r);
	cleanup(&s);
	if (c1 > 0)
		kill(c1, SIGKILL);
	if (c2 > 0)
		kill(c2, SIGKILL);
	return ok;
}

static uint64_t ms_now(void)
{
	return copy_now_ns() / 1000000ull;
}

/* Starts the fake as scenario sc (its child's pid read back), report or copy. */
static pid_t start_fake_report(struct report_run *r, const char *sc, unsigned ctl)
{
	const char *argv[REPORT_ARGS];
	struct report_nums nums;
	char err[256];
	report_argv_of(self, "/R", &T_USB0, "AR-201", "", "", "", &g_src, &nums, argv, 0);
	setenv("REPORT_FAKE", sc, 1);
	setenv("REPORT_FAKE_CHILD", child_path, 1);
	unsetenv("REPORT_FAKE_ARGS");
	unlink(child_path);
	report_init(r);
	if (report_start(r, argv, 1, ctl, err, sizeof err))
		return 0;
	for (int k = 0; k < 400 && access(child_path, F_OK); k++)
		usleep(5000);
	usleep(20000);
	return read_child();
}

static bool c_both(unsigned ctl, char *why, size_t n)
{
	struct copy_run c;
	struct report_run r;
	char err[256];
	setenv("REPORT_FAKE", "stubborn", 1);
	setenv("REPORT_FAKE_CHILD", child_path, 1);
	unsetenv("REPORT_FAKE_ARGS");
	unlink(child_path);
	const bool cs = !copy_start(&c, self, "/R", COPY_OP_SWEEP, NULL, NULL, COPY_CTL_NO_KILL, err, sizeof err);
	for (int k = 0; k < 400 && access(child_path, F_OK); k++)
		usleep(5000);
	usleep(20000);
	const pid_t c1 = read_child();
	const pid_t c2 = start_fake_report(&r, "stubborn", REPORT_CTL_NO_KILL | ctl);
	const unsigned budget = 300;
	const uint64_t t0 = ms_now();
	const uint64_t cd = copy_shutdown_begin(&c, budget), rd = report_shutdown_begin(&r, budget);
	int ck = -1, rk = -1;
	helpers_shutdown_finish(&c, cd, &r, rd, budget, NULL, NULL, &ck, &rk);
	const uint64_t took = ms_now() - t0, limit = budget + COPY_KILL_WAIT_MS + 250;
	snprintf(why, n, "both given up on after %llu ms (at most %llu), codes %d and %d", (unsigned long long)took,
	         (unsigned long long)limit, ck, rk);
	if (cs && c.pid > 0 && !c.reaped) {
		kill(c.pid, SIGKILL);
		waitpid(c.pid, NULL, 0);
	}
	if (c.fd >= 0)
		close(c.fd);
	cleanup(&r);
	if (c1 > 0)
		kill(c1, SIGKILL);
	if (c2 > 0)
		kill(c2, SIGKILL);
	return cs && c2 > 0 && took <= limit && ck == 3 && rk == 3;
}

static bool c_timeout(unsigned ctl, char *why, size_t n)
{
	bool ok = true;
	char w[2][200];
	static const char *const sc[2] = { "slow", "stubborn" };
	for (unsigned i = 0; i < 2; i++) {
		struct report_run r;
		const pid_t ch = start_fake_report(&r, sc[i], ctl);
		r.timeout_ms = 200;
		r.timeout_kill_ms = 200;
		const uint64_t t0 = ms_now();
		bool ended = false;
		while (!ended && ms_now() - t0 < 2000) {
			ended = report_poll(&r, NULL, NULL);
			usleep(2000);
		}
		snprintf(w[i], sizeof w[i], "%s: %s \"%s\" after %llu ms", sc[i], ended ? report_at_word[r.at] : "still going",
		         r.reason, (unsigned long long)(ms_now() - t0));
		ok = ok && ended && r.at == REPORT_FAILED && !strcmp(r.reason, "timed out after 1 s");
		cleanup(&r);
		if (ch > 0)
			kill(ch, SIGKILL);
	}
	snprintf(why, n, "%s; %s", w[0], w[1]);
	return ok;
}

/* The real program: a root with /mnt/usb7 (ARIEL-GAMES), --usb-write none (no window: the host's), the zip made. */
static bool c_real(unsigned ctl, char *why, size_t n)
{
	char r[PATH_MAX];
	snprintf(r, sizeof r, "%s/real%u", tmpd, ctl);
	mkdir(r, 0755);
	put(r, "/proc/mounts", M_GAMES);
	put(r, "/run/ariel/system-disk", "sda\n");
	put(r, "/run/ariel/launcher.log", "[title] a line before the run\n[ariel] image abc, ariel-run def\n");
	char m[PATH_MAX];
	snprintf(m, sizeof m, "%s/mnt", r);
	mkdir(m, 0755);
	snprintf(m, sizeof m, "%s/mnt/usb7", r);
	mkdir(m, 0755);
	struct report_target t;
	report_target_of(r, &t, 0);
	struct report_src s = { "PPSA01234", "", "/mnt/usb7", 30, 0 };
	const char *argv[REPORT_ARGS + 2];
	struct report_nums nums;
	unsigned a = report_argv_of(real_prog, r, &t, "AR-201", "A missing import", "libSceNet sceNetSocket", "[trap] x", &s,
	                            &nums, argv, ctl);
	argv[a++] = "--usb-write";
	argv[a++] = "none";
	argv[a] = NULL;
	char err[256];
	struct report_run q;
	report_init(&q);
	q.tgt = t;
	if (report_start(&q, argv, 1, 0, err, sizeof err)) {
		snprintf(why, n, "not started: %s", err);
		return false;
	}
	bool ended = false;
	for (int k = 0; k < 1000 && !(ended = report_poll(&q, NULL, NULL)); k++)
		usleep(10000);
	struct stat st;
	const bool there = q.at == REPORT_SAVED && !stat(q.path, &st) && st.st_size > 0;
	const bool name = !strncmp(q.file, "AR-201_PPSA01234_", 17) && strlen(q.file) == 17 + 15 + 4 &&
	                  !strcmp(q.file + strlen(q.file) - 4, ".zip");
	char dir[PATH_MAX];
	snprintf(dir, sizeof dir, "%s/ARIEL-REPORTS/", m);
	const bool where = !strncmp(q.path, dir, strlen(dir));
	snprintf(why, n, "%s, %s \"%s\"", report_at_word[q.at], q.at == REPORT_SAVED ? q.path : "reason", q.reason);
	cleanup(&q);
	return ended && there && name && where;
}

struct check { const char *name; bool (*fn)(unsigned, char *, size_t); unsigned ctl[2]; };

int main(int argc, char **argv)
{
	if (getenv("REPORT_FAKE") && argc > 1 && !strcmp(argv[1], "--root"))
		return fake(argc, argv);
	const ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
	self[l > 0 ? l : 0] = 0;
	if (!realpath(argc > 1 ? argv[1] : "./ariel_report", real_prog)) {
		fprintf(stderr, "report_run_test: %s: not found (make ariel_report first)\n", argc > 1 ? argv[1] : "./ariel_report");
		return 1;
	}
	if (!mkdtemp(tmpd)) {
		perror("mkdtemp");
		return 1;
	}
	snprintf(args_path, sizeof args_path, "%s/args", tmpd);
	snprintf(child_path, sizeof child_path, "%s/child", tmpd);
	static const struct check checks[] = {
		{ "1 the target: ARIEL-GAMES first, another disk's usb7 a plain drive", c_games, { REPORT_CTL_ANY_USB7 } },
		{ "1b only exFAT and FAT; no drive", c_fs, { REPORT_CTL_ANY_FS } },
		{ "1c a mount point's last entry", c_last, { REPORT_CTL_FIRST_ENTRY } },
		{ "2 the command line", c_argv, { REPORT_CTL_NO_USB } },
		{ "3 where the title ran from; the log's length", c_ran, { REPORT_CTL_RAN_RAW } },
		{ "4 a save: SAVED, the file, the status lines, the fake's args; exit 0 with no line", c_saved,
		  { REPORT_CTL_OK_EXIT_ONLY } },
		{ "5 a refusal: usb-write's reason", c_refused, { REPORT_CTL_REASON_FIRST, REPORT_CTL_NO_STDERR } },
		{ "7 Save's decisions", c_press, { REPORT_CTL_BUSY_START, REPORT_CTL_RESAVE } },
		{ "7b Save beside a run of ariel_copy", c_beside, { REPORT_CTL_OVER_COPY } },
		{ "8 the status line belongs to its notice", c_gen, { REPORT_CTL_STALE_GEN } },
		{ "9 the cancel: SIGTERM to the pid only", c_cancel, { REPORT_CTL_KILL_GROUP } },
		{ "10 no zombie", c_reap, { REPORT_CTL_NO_REAP } },
		{ "11 the launcher's exit: ended by itself, SIGKILL at the budget", c_exit, { REPORT_CTL_NO_KILL } },
		{ "11b both helpers at the exit: one SIGKILL window", c_both, { REPORT_CTL_SERIAL_EXIT } },
		{ "12 the real ariel_report saves to <root>/mnt/usb7/ARIEL-REPORTS", c_real, { REPORT_CTL_NO_USB } },
		{ "13 the time limit: SIGTERM, then SIGKILL, failed \"timed out\"", c_timeout, { REPORT_CTL_NO_TIMEOUT } },
	};
	unsigned seen = 0, ncontrols = 0;
	char why[1024];
	for (unsigned i = 0; i < sizeof checks / sizeof checks[0]; i++) {
		const bool ok = checks[i].fn(0, why, sizeof why);
		char line[1400];
		snprintf(line, sizeof line, "%s: %s", checks[i].name, why);
		expect(ok, line);
		for (unsigned k = 0; k < 2 && checks[i].ctl[k]; k++) {
			ncontrols++;
			const bool bad = !checks[i].fn(checks[i].ctl[k], why, sizeof why);
			printf("%s control 0x%x of %s: %s\n", bad ? "[ok]    seen" : "[FAIL]  NOT SEEN", checks[i].ctl[k], checks[i].name,
			       why);
			seen += bad;
			fails += !bad;
		}
	}
	expect(c_part(why, sizeof why), "1d report_part_of: the partitions of a disk");
	expect(c_usage(why, sizeof why), "6 a usage error's line; a signal with no line");
	printf("report_run_test: %d failures, %u/%u controls seen\n", fails, seen, ncontrols);
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmpd);
	if (system(cmd))
		fprintf(stderr, "report_run_test: %s not removed\n", tmpd);
	return fails ? 1 : 0;
}
