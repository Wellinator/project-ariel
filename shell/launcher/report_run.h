/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's side of ariel_report (sdk/PROPOSAL-error-reports.md, options 1A, 6A and 7; step 4b):
 * "Save report" on the title-end notice. shell/ariel_report.c's header comment is the contract (its command line, its
 * exit codes, its one stdout line "saved <out> <bytes>", its stderr lines "ariel_report: <why>"); this header follows
 * it and nothing else. Header-only, CPU only: used by the launcher (launcher.c, launcher/home.h) and
 * shell/report_run_test (against a fake helper that prints a scripted end).
 *
 * Modelled on launcher/copy_run.h (its fd and signal care is reused: copy_fd_high, the exit's budget):
 *   report_target_of   where the zip goes (option 6A): the system disk's ARIEL-GAMES when it is mounted, else the
 *                      first USB drive mounted exFAT or FAT, else none (the notice says "Plug in a USB drive")
 *   report_argv_of     ariel_report's command line for that target and the run's facts
 *   report_start       fork + exec, its stdin /dev/null, its stdout AND stderr one pipe whose read end is ours,
 *                      non-blocking (ariel_report's reason is its stderr line; the launcher prints every line as
 *                      "[report] <line>" into its own log), every other fd closed, the signal mask and SIGTERM /
 *                      SIGINT / SIGHUP / SIGPIPE back to the defaults (copy_start's rules)
 *   report_poll        one turn: what the pipe holds now (never a wait), its lines handed out, then waitpid(WNOHANG);
 *                      at the end (reaped, the pipe read out) the result: SAVED (exit 0 and a "saved" line) or FAILED
 *                      with a short reason (report_reason_of)
 *   report_cancel      SIGTERM to the helper's pid only (never its group: the launcher's own group holds the launcher);
 *                      ariel_report takes it at its next cancel point inside its write window and closes the window
 *   report_watch       the time limit (report_poll calls it): a run still going REPORT_TIMEOUT_MS after its start
 *                      is sent SIGTERM (ariel_report closes its window at its next cancel point), then SIGKILL
 *                      REPORT_TIMEOUT_KILL_MS later; its end is FAILED, "timed out after 60 s"
 *   report_shutdown_begin / _finish   the launcher's exit, as copy_run.h's: SIGTERM, waited for until
 *                      COPY_EXIT_BUDGET_MS after it (alongside the copy's: both are sent at the same place), SIGKILL
 *   helpers_shutdown_finish   the copy's and the report's exit waited for together against one deadline and one
 *                      SIGKILL window, so the launcher's whole exit for both stays within copy_run.h's 3.0 s
 *
 * Where the zip goes (6A; how the image mounts drives: os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/
 * usb-mount): every drive is mounted read only at /mnt/usb0..7, exFAT, then FAT (vfat), then NTFS (ntfs3) (usb-mount
 * :86-96); the system disk's ARIEL-GAMES partition always at /mnt/usb7 and no other partition of the system disk ever
 * (usb-mount:54-75); the system disk's name ("sda") in /run/ariel/system-disk (bringup:269). So /mnt/usb7 is
 * ARIEL-GAMES when its source is a partition of that disk ("/dev/sda3"). usb-write writes only exFAT and FAT
 * (usb-write:132-135) and reads /proc/mounts' last entry of a mount point (usb-write:73): the same here. A target is
 * "--usb <N> --out-dir <root>/mnt/usb<N>/ARIEL-REPORTS": ariel_report opens and closes the drive's write window
 * itself and refuses a folder not under <root>/mnt/usb<N>. The root is the runtime's (the launcher's g_save_root,
 * system/libs/root_rule.h; "/" on the image): every path here is read under it, as ariel_report reads its own.
 *
 * The run's facts the notice lacks (struct report_src, taken by launcher.c title_start): the title id (its
 * param.json's titleId, struct title id; "" for a titles.conf line: ariel_report names the file "unknown-title"), its
 * folder (--title-dir, for param.json), where it ran from (report_ran_from_of), the length of
 * <root>/run/ariel/launcher.log just before it started (report_log_offset_of; ariel_report handles the rotation to
 * .1), and its pid (the stop dump's folder, system/libs/agc_dump.c:1356-1358).
 *
 * The test's controls (ctl, 0 in the launcher), each a defect shell/report_run_test feeds into the check it belongs to:
 * REPORT_CTL_ANY_USB7 (/mnt/usb7 taken as ARIEL-GAMES whatever its source), ANY_FS (an NTFS drive taken as a target),
 * FIRST_ENTRY (a mount point's first /proc/mounts entry read, not its last), NO_USB (no --usb: the window never
 * opened), NO_STDERR (stderr not in the pipe: the reason lost), OK_EXIT_ONLY (exit 0 counted as saved with no "saved"
 * line), REASON_FIRST (the first stderr line taken as the reason, not usb-write's), KILL_GROUP (the cancel sent to
 * the pid's group), RESAVE (Save after Saved starts a new run), BUSY_START (Save while saving starts another),
 * STALE_GEN (a run's state shown on a newer notice), NO_REAP (never waitpid), RAN_RAW (where the title ran from
 * given as its resolved folder, never the place), NO_KILL (the exit's budget ends with no SIGKILL: the helper is left
 * as one stuck in an uninterruptible flush would be), NO_TIMEOUT (report_watch never acts), SERIAL_EXIT
 * (helpers_shutdown_finish waits for the two helpers one after the other, each with its own SIGKILL window), OVER_COPY
 * (Save starts beside a run of ariel_copy that writes a drive).
 */
#ifndef ARIEL_LAUNCHER_REPORT_RUN_H
#define ARIEL_LAUNCHER_REPORT_RUN_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "copy_run.h"           /* copy_fd_high, copy_now_ns, COPY_EXIT_BUDGET_MS, COPY_KILL_WAIT_MS, pipe2 */

/* The notice's words for the third row and its status line (sdk/PROPOSAL-error-reports.md option 7; the final look
 * is the UI track's, DESIGN.md "Why a title ended"; these are neutral stand-ins in the notice's grammar). */
#define NOTE_SAVE       "Save report"
#define NOTE_SAVING     "Saving the report"
#define NOTE_SAVED      "Saved to "                     /* + "ARIEL-GAMES\ARIEL-REPORTS\<file>" (6A) */
#define NOTE_SAVED_USB  "Saved to USB drive "           /* + "<N + 1>: ARIEL-REPORTS\<file>" (home.h copy_target_name) */
#define NOTE_SAVE_FAIL  "Report not saved: "            /* + the reason */
#define NOTE_NO_DRIVE   "Plug in a USB drive to save the report"        /* the proposal's 6A words */
#define REPORT_GAMES    "ARIEL-GAMES"                   /* the system disk's games partition's label */
#define REPORT_DIR      "ARIEL-REPORTS"                 /* the folder (6A) */
#define REPORT_DRIVES   8                               /* /mnt/usb0..7 (usb-mount:78) */
#define REPORT_OUT      4096                            /* the helper's lines kept for the end (its last ones) */
#define REPORT_REASON   120                             /* a reason's bytes on the screen at most */
#define REPORT_LOG      "/run/ariel/launcher.log"       /* ariel_report's default --log, under the root */
#define NOTE_SAVE_BUSY  "A report is still being saved"  /* Save on a notice while an older notice's save goes */
#define NOTE_COPY_BUSY  "A drive is being written: save the report when that ends"  /* ariel_copy writes a drive now */
/* The time limit of a save (report_watch). What ariel_report can legitimately do (shell/ariel_report.c's caps): read
 * at most about 55 MiB (run.log a window of 2 x RUN_CAP 8 MiB, init.log and kernel.log 2 x LOG_CAP 1 MiB each,
 * system.txt's five parts 2 x 256 KiB each, the stop dump up to 2 x STOP_CAP 16 MiB before its redacted cut), redact
 * it with plain scanners, deflate at most about 27 MiB (8 + 1 + 1 + 1.25 + 16) with zlib level 6 (shell/zipw.h:192),
 * write that to a USB drive, fsync, rename, and run usb-write's begin (a 4 KiB direct read, a remount) and end (sync,
 * a remount). Budgeted, not measured on the board: zlib level 6 at no less than 10 MB/s on one BC-250 core (5.5 s),
 * the scanners at the same (5.5 s), the write at no less than 2 MB/s, a slow stick (14 s), begin and end 5 s each:
 * about 35 s. The limit is that with a margin, 60 s; a run past it is taken as hung. After its SIGTERM, ariel_report
 * removes its tmp and runs usb-write end (a sync of what it wrote: at most the 27 MiB at 2 MB/s, 14 s), so SIGKILL
 * waits REPORT_TIMEOUT_KILL_MS, 20 s, for that (a SIGKILLed writer's window is taken over by the next begin, usb-write's
 * dead owner rule). */
#define REPORT_TIMEOUT_MS       60000
#define REPORT_TIMEOUT_KILL_MS  20000

enum {
	REPORT_CTL_ANY_USB7 = 1u << 0, REPORT_CTL_ANY_FS = 1u << 1, REPORT_CTL_FIRST_ENTRY = 1u << 2,
	REPORT_CTL_NO_USB = 1u << 3, REPORT_CTL_NO_STDERR = 1u << 4, REPORT_CTL_OK_EXIT_ONLY = 1u << 5,
	REPORT_CTL_REASON_FIRST = 1u << 6, REPORT_CTL_KILL_GROUP = 1u << 7, REPORT_CTL_RESAVE = 1u << 8,
	REPORT_CTL_BUSY_START = 1u << 9, REPORT_CTL_STALE_GEN = 1u << 10, REPORT_CTL_NO_REAP = 1u << 11,
	REPORT_CTL_RAN_RAW = 1u << 12, REPORT_CTL_NO_KILL = 1u << 13, REPORT_CTL_NO_TIMEOUT = 1u << 14,
	REPORT_CTL_SERIAL_EXIT = 1u << 15, REPORT_CTL_OVER_COPY = 1u << 16,
};

/* IDLE: nothing chosen for this notice; RUNNING: the helper saving ("Saving"); SAVED, FAILED: its end; NO_DRIVE: Save
 * chosen with no drive to write (nothing started); COPY_BUSY: Save chosen while ariel_copy writes a drive (nothing
 * started: usb-write has one writer for the whole board and would refuse it; idle again when that run ends). */
enum report_at { REPORT_IDLE, REPORT_RUNNING, REPORT_SAVED, REPORT_FAILED, REPORT_NO_DRIVE, REPORT_COPY_BUSY };
static const char *const report_at_word[] = { "idle", "saving", "saved", "failed", "no drive", "a drive is being written" };

/* The run's facts (launcher.c title_start), copied to the notice when it is shown. */
struct report_src {
	char id[64];                    /* ARIEL_TITLE_ID_MAX (system/libs/title_id_rule.h); "": a titles.conf line */
	char dir[512];                  /* the title's folder (struct title dir; "": a titles.conf line) */
	char ran_from[PATH_MAX];        /* report_ran_from_of */
	unsigned long long log_off;     /* report_log_offset_of at its start */
	int pid;                        /* the title's process (0: none) */
};

struct report_target {
	int drive;                      /* N of /mnt/usb<N>; -1: none */
	bool games;                     /* the system disk's ARIEL-GAMES */
	char dir[PATH_MAX];             /* <root>/mnt/usb<N>/ARIEL-REPORTS */
};

struct report_run {
	enum report_at at;
	unsigned gen;                   /* the notice this run belongs to (launcher.c g_note_gen) */
	struct report_target tgt;
	pid_t pid;
	int fd;                         /* the pipe's read end (-1: closed) */
	bool term, killed, eof, reaped;
	int wstatus;
	char line[1024]; size_t ln; bool skip;  /* the line under way (a longer one dropped whole) */
	char out[REPORT_OUT]; size_t on;        /* the whole lines seen, the last REPORT_OUT bytes */
	char file[256];                 /* SAVED: the zip's name (the "saved" line's path, its last part) */
	char path[PATH_MAX];            /* SAVED: its path */
	char reason[REPORT_REASON + 1]; /* FAILED: why */
	uint64_t t0_ns, term_ns;        /* its start; its SIGTERM (CLOCK_MONOTONIC, copy_now_ns) */
	unsigned timeout_ms, timeout_kill_ms;   /* report_watch's limits (REPORT_TIMEOUT_MS, REPORT_TIMEOUT_KILL_MS) */
	bool timed_out;                 /* report_watch sent its SIGTERM */
	unsigned busy_gen;              /* a newer notice whose Save found this run going (its status NOTE_SAVE_BUSY) */
	unsigned ctl;
};

static inline void report_init(struct report_run *r)
{
	memset(r, 0, sizeof *r);
	r->fd = -1;
	r->pid = -1;
	r->tgt.drive = -1;
}

/* "<root><path>" with root "" or "/" giving path itself. */
static inline void report_under(const char *root, const char *path, char *out, size_t n)
{
	const bool bare = !root || !root[0] || !strcmp(root, "/");
	if ((size_t)snprintf(out, n, "%s%s", bare ? "" : root, path) >= n)
		out[0] = 0;              /* too long: no path, so nothing is read or written by a cut one */
}

/* /mnt/usb<N> of a /proc/mounts mount point: N, or -1. */
static inline int report_usb_of(const char *mp)
{
	return !strncmp(mp, "/mnt/usb", 8) && mp[8] >= '0' && mp[8] <= '7' && !mp[9] ? mp[8] - '0' : -1;
}

/* Whether src ("/dev/sda3") is a partition of disk ("sda"): "/dev/<disk>" then a partition's number (sdXN; a disk
 * named with a digit last takes "p<N>", the kernel's rule for such names). */
static inline bool report_part_of(const char *src, const char *disk)
{
	const size_t dl = strlen(disk);
	if (!dl || strncmp(src, "/dev/", 5) || strncmp(src + 5, disk, dl))
		return false;
	const char *p = src + 5 + dl;
	if (*p == 'p' && disk[dl - 1] >= '0' && disk[dl - 1] <= '9')
		p++;
	if (*p < '0' || *p > '9')
		return false;
	while (*p >= '0' && *p <= '9')
		p++;
	return !*p;
}

/* Where the zip goes (6A), from <root>/proc/mounts and <root>/run/ariel/system-disk: drive -1 when none. */
static inline void report_target_of(const char *root, struct report_target *t, unsigned ctl)
{
	memset(t, 0, sizeof *t);
	t->drive = -1;
	char p[PATH_MAX], disk[64] = "";
	report_under(root, "/run/ariel/system-disk", p, sizeof p);
	FILE *f = fopen(p, "re");
	if (f) {
		if (!fgets(disk, sizeof disk, f))
			disk[0] = 0;
		fclose(f);
		disk[strcspn(disk, " \t\r\n")] = 0;
	}
	char src[REPORT_DRIVES][256], type[REPORT_DRIVES][32];
	bool seen[REPORT_DRIVES] = { false };
	report_under(root, "/proc/mounts", p, sizeof p);
	f = fopen(p, "re");
	if (f) {
		char l[1024];
		while (fgets(l, sizeof l, f)) {
			char s[256], m[256], ty[32];
			if (sscanf(l, "%255s %255s %31s", s, m, ty) != 3)
				continue;
			const int n = report_usb_of(m);
			if (n < 0 || (seen[n] && (ctl & REPORT_CTL_FIRST_ENTRY)))
				continue;
			seen[n] = true;         /* the last entry of a point wins (usb-write:73: tail -1) */
			snprintf(src[n], sizeof src[n], "%s", s);
			snprintf(type[n], sizeof type[n], "%s", ty);
		}
		fclose(f);
	}
	int pick = -1;
	bool games = false;
	for (int n = 0; n < REPORT_DRIVES; n++) {
		const bool fs = seen[n] && (!strcmp(type[n], "exfat") || !strcmp(type[n], "vfat") ||
		                            ((ctl & REPORT_CTL_ANY_FS) && type[n][0]));
		if (!fs)
			continue;
		const bool g = n == 7 && ((ctl & REPORT_CTL_ANY_USB7) || report_part_of(src[n], disk));
		if (g) {                /* ARIEL-GAMES first, whatever the other drives */
			pick = n;
			games = true;
			break;
		}
		if (pick < 0)
			pick = n;
	}
	if (pick < 0)
		return;
	t->drive = pick;
	t->games = games;
	char mp[48];
	snprintf(mp, sizeof mp, "/mnt/usb%d/" REPORT_DIR, pick);
	report_under(root, mp, t->dir, sizeof t->dir);
}

/* Where the title ran from, as report.txt says it (the proposal's point 3: /user/app, /mnt/ext1, /mnt/usbN): real is
 * the title folder resolved (realpath: a registered title's <root>/user/app/<titleId> is a link to its drive,
 * launcher/register.h); the root's prefix taken off. Another place (a --games folder): the resolved folder itself.
 * "" for a titles.conf line (no folder). */
static inline void report_ran_from_of(const char *root, const char *real, char *out, size_t n, unsigned ctl)
{
	out[0] = 0;
	if (!real || !real[0])
		return;
	if (ctl & REPORT_CTL_RAN_RAW) {         /* the control: the folder, never the place */
		snprintf(out, n, "%s", real);
		return;
	}
	const bool bare = !root || !root[0] || !strcmp(root, "/");
	const size_t rl = bare ? 0 : strlen(root);
	const char *p = real;
	if (rl && !strncmp(real, root, rl) && (real[rl] == '/' || !real[rl]))
		p = real + rl;
	if (!strncmp(p, "/mnt/usb", 8) && p[8] >= '0' && p[8] <= '7' && (p[9] == '/' || !p[9]))
		snprintf(out, n, "%.9s", p);
	else if (!strncmp(p, "/mnt/ext1", 9) && (p[9] == '/' || !p[9]))
		snprintf(out, n, "/mnt/ext1");
	else if (!strncmp(p, "/user/app", 9) && (p[9] == '/' || !p[9]))
		snprintf(out, n, "/user/app");
	else
		snprintf(out, n, "%s", real);
}

/* The launcher log's length now (ariel_report --log-offset): 0 when it is not there (a launcher not under ariel-logd). */
static inline unsigned long long report_log_offset_of(const char *root)
{
	char p[PATH_MAX];
	report_under(root, REPORT_LOG, p, sizeof p);
	struct stat st;
	return stat(p, &st) ? 0 : (unsigned long long)st.st_size;
}

/* ariel_report's command line into argv (at most REPORT_ARGS - 1 words and the NULL), its numbers in nums. The
 * notice's code, summary, subject and detail as shown (struct home_notice). Returns the words. */
#define REPORT_ARGS 32
struct report_nums { char usb[4], off[24], pid[16]; };
static inline unsigned report_argv_of(const char *prog, const char *root, const struct report_target *t,
                                      const char *code, const char *summary, const char *subject, const char *detail,
                                      const struct report_src *s, struct report_nums *nums, const char **argv,
                                      unsigned ctl)
{
	unsigned a = 0;
	argv[a++] = prog;
	argv[a++] = "--root";
	argv[a++] = root && root[0] ? root : "/";
	argv[a++] = "--out-dir";
	argv[a++] = t->dir;
	argv[a++] = "--code";
	argv[a++] = code;
	argv[a++] = "--title-id";
	argv[a++] = s->id;              /* "" kept: ariel_report names it "unknown-title", report.txt says it */
	argv[a++] = "--summary";
	argv[a++] = summary;
	argv[a++] = "--subject";
	argv[a++] = subject;
	argv[a++] = "--detail";
	argv[a++] = detail;
	if (s->dir[0]) {
		argv[a++] = "--title-dir";
		argv[a++] = s->dir;
	}
	if (s->ran_from[0]) {
		argv[a++] = "--ran-from";
		argv[a++] = s->ran_from;
	}
	snprintf(nums->off, sizeof nums->off, "%llu", s->log_off);
	argv[a++] = "--log-offset";
	argv[a++] = nums->off;
	if (s->pid > 0) {
		snprintf(nums->pid, sizeof nums->pid, "%d", s->pid);
		argv[a++] = "--pid";
		argv[a++] = nums->pid;
	}
	if (!(ctl & REPORT_CTL_NO_USB)) {
		snprintf(nums->usb, sizeof nums->usb, "%d", t->drive);
		argv[a++] = "--usb";
		argv[a++] = nums->usb;
	}
	argv[a] = NULL;
	return a;
}

/* What Save does now (launcher.c report_save): start a run, or why not. gen is the notice's. report_press_beside adds
 * the other helper: copy_writes, a run of ariel_copy that writes a drive goes (copy_run.h copy_writes_drive; the
 * start's sweep too). */
enum report_press { REPORT_PRESS_START, REPORT_PRESS_BUSY, REPORT_PRESS_DONE, REPORT_PRESS_COPY };
static inline enum report_press report_press_of(const struct report_run *r, unsigned gen, unsigned ctl)
{
	if (r->at == REPORT_RUNNING && !(ctl & REPORT_CTL_BUSY_START))
		return REPORT_PRESS_BUSY;       /* one at a time: a Save while saving does nothing */
	/* Save after Saved (this notice's) does nothing: the report of this end is on the drive already, and a second
	 * press would only fill the 20 kept with copies; after a failure or no drive it tries again (a drive plugged) */
	if (r->at == REPORT_SAVED && r->gen == gen && !(ctl & REPORT_CTL_RESAVE))
		return REPORT_PRESS_DONE;
	return REPORT_PRESS_START;
}
static inline enum report_press report_press_beside(const struct report_run *r, unsigned gen, bool copy_writes, unsigned ctl)
{
	const enum report_press p = report_press_of(r, gen, ctl);
	return p == REPORT_PRESS_START && copy_writes && !(ctl & REPORT_CTL_OVER_COPY) ? REPORT_PRESS_COPY : p;
}

/* Starts argv (argv[0] the program). 0, or -1 with why in err (nothing started). */
static inline int report_start(struct report_run *r, const char *const *argv, unsigned gen, unsigned ctl, char *err,
                               size_t errn)
{
	const struct report_target t = r->tgt;
	report_init(r);
	r->tgt = t;
	r->gen = gen;
	r->ctl = ctl;
	if (access(argv[0], X_OK)) {
		snprintf(err, errn, "%s: %s", argv[0], strerror(errno));
		return -1;
	}
	int p[2];
	if (pipe2(p, O_CLOEXEC)) {
		snprintf(err, errn, "pipe: %s", strerror(errno));
		return -1;
	}
	p[0] = copy_fd_high(p[0]);
	p[1] = copy_fd_high(p[1]);
	if (p[0] < 0 || p[1] < 0 || fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK)) {
		snprintf(err, errn, "pipe: %s", strerror(errno));
		if (p[0] >= 0)
			close(p[0]);
		if (p[1] >= 0)
			close(p[1]);
		return -1;
	}
	const pid_t pid = fork();
	if (pid < 0) {
		snprintf(err, errn, "fork: %s", strerror(errno));
		close(p[0]);
		close(p[1]);
		return -1;
	}
	if (!pid) {                     /* the child: async-signal-safe calls only (the launcher has threads) */
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		static const int sigs[] = { SIGTERM, SIGINT, SIGHUP, SIGPIPE };
		for (unsigned k = 0; k < sizeof sigs / sizeof sigs[0]; k++)
			signal(sigs[k], SIG_DFL);
		const int dn = open("/dev/null", O_RDONLY);
		if (dn < 0 || dup2(dn, 0) < 0 || dup2(p[1], 1) < 0 || (!(ctl & REPORT_CTL_NO_STDERR) && dup2(p[1], 2) < 0))
			_exit(127);
#ifdef SYS_close_range
		if (syscall(SYS_close_range, 3u, ~0u, 0u))
#endif
			for (int fd = 3; fd < 4096; fd++)
				close(fd);
		execv(argv[0], (char *const *)argv);
		_exit(127);
	}
	close(p[1]);
	r->at = REPORT_RUNNING;
	r->pid = pid;
	r->fd = p[0];
	r->t0_ns = copy_now_ns();
	r->timeout_ms = REPORT_TIMEOUT_MS;
	r->timeout_kill_ms = REPORT_TIMEOUT_KILL_MS;
	return 0;
}

/* A whole line: kept in out (the last REPORT_OUT bytes of lines), handed to the caller's log through cb. */
typedef void (*report_line_cb)(const char *line, void *arg);
static inline void report_take(struct report_run *r, const char *l, report_line_cb cb, void *arg)
{
	const size_t n = strlen(l) + 1;
	if (n < sizeof r->out) {
		if (r->on + n >= sizeof r->out) {       /* the oldest lines dropped */
			const size_t drop = r->on + n - (sizeof r->out - 1);
			memmove(r->out, r->out + drop, r->on - drop);
			r->on -= drop;
		}
		memcpy(r->out + r->on, l, n - 1);
		r->on += n - 1;
		r->out[r->on++] = '\n';
		r->out[r->on] = 0;
	}
	if (cb)
		cb(l, arg);
}

static inline void report_feed(struct report_run *r, const char *p, size_t len, report_line_cb cb, void *arg)
{
	for (size_t i = 0; i < len; i++) {
		if (p[i] == '\n') {
			if (!r->skip) {
				r->line[r->ln] = 0;
				report_take(r, r->line, cb, arg);
			}
			r->ln = 0;
			r->skip = false;
		} else if (!r->skip) {
			if (r->ln + 1 >= sizeof r->line) {
				r->skip = true;
				r->ln = 0;
			} else
				r->line[r->ln++] = p[i];
		}
	}
}

/* The last line of out starting with pre (its rest in o): true when found. */
static inline bool report_last_with(const char *out, const char *pre, char *o, size_t n, bool first)
{
	bool hit = false;
	const size_t pl = strlen(pre);
	for (const char *l = out; *l; ) {
		const char *e = strchr(l, '\n');
		const size_t k = e ? (size_t)(e - l) : strlen(l);
		if (k >= pl && !strncmp(l, pre, pl)) {
			snprintf(o, n, "%.*s", (int)(k - pl), l + pl);
			hit = true;
			if (first)
				return true;
		}
		l += k + (e ? 1 : 0);
	}
	return hit;
}

/* The end's result from what the helper said and its wait status (ariel_report.c's header): exit 0 with
 * "saved <out> <bytes>" is SAVED (the file is the path's last part); anything else FAILED, its reason usb-write's own
 * line when there is one ("usb-write: ...", the drive's refusal: dirty, another copy open, read-write failed),
 * else ariel_report's last "ariel_report: ..." line, else "exit <k>" / "signal <n>". Cut to REPORT_REASON bytes. */
static inline void report_result_of(struct report_run *r)
{
	char v[PATH_MAX + 64];
	const bool ok = WIFEXITED(r->wstatus) && WEXITSTATUS(r->wstatus) == 0;
	if (ok && report_last_with(r->out, "saved ", v, sizeof v, false)) {
		char *sp = strrchr(v, ' ');     /* "<out> <bytes>": the path may hold spaces, the bytes never */
		if (sp)
			*sp = 0;
		if ((size_t)snprintf(r->path, sizeof r->path, "%s", v) >= sizeof r->path)
			r->path[sizeof r->path - 1] = 0;
		const char *b = strrchr(r->path, '/');
		if ((size_t)snprintf(r->file, sizeof r->file, "%s", b ? b + 1 : r->path) >= sizeof r->file)
			r->file[sizeof r->file - 1] = 0;
		r->at = REPORT_SAVED;
		return;
	}
	if (ok && (r->ctl & REPORT_CTL_OK_EXIT_ONLY)) {
		r->at = REPORT_SAVED;   /* the control: an exit 0 taken as a save, no file named */
		return;
	}
	r->at = REPORT_FAILED;
	const bool first = (r->ctl & REPORT_CTL_REASON_FIRST) != 0;
	if (first ? !report_last_with(r->out, "ariel_report: ", v, sizeof v, true) &&
	            !report_last_with(r->out, "usb-write: ", v, sizeof v, true)
	          : !report_last_with(r->out, "usb-write: ", v, sizeof v, false) &&
	            !report_last_with(r->out, "ariel_report: ", v, sizeof v, false)) {
		if (WIFSIGNALED(r->wstatus))
			snprintf(v, sizeof v, "signal %d", WTERMSIG(r->wstatus));
		else
			snprintf(v, sizeof v, "exit %d", WIFEXITED(r->wstatus) ? WEXITSTATUS(r->wstatus) : -1);
	}
	const char *s = !strncmp(v, "FAIL ", 5) ? v + 5 : v;   /* usb-write's loud lines */
	if (r->timed_out)               /* the limit's SIGTERM: said as such, whatever the helper said to it */
		snprintf(r->reason, sizeof r->reason, "timed out after %u s", (r->timeout_ms + 999) / 1000);
	else
		snprintf(r->reason, sizeof r->reason, "%.*s", REPORT_REASON, s);
}

/* The cancel's signal (report_cancel, report_watch): to the pid only (the control: its group). */
static inline void report_term(struct report_run *r)
{
	r->term = true;
	r->term_ns = copy_now_ns();
	kill((r->ctl & REPORT_CTL_KILL_GROUP) ? -r->pid : r->pid, SIGTERM);
}

/* The time limit, at each poll: SIGTERM timeout_ms after the start (unless already sent), SIGKILL timeout_kill_ms
 * after a SIGTERM the limit sent. */
static inline void report_watch(struct report_run *r, uint64_t now)
{
	if (r->at != REPORT_RUNNING || r->reaped || r->pid <= 0 || (r->ctl & REPORT_CTL_NO_TIMEOUT))
		return;
	if (!r->term && now - r->t0_ns >= (uint64_t)r->timeout_ms * 1000000ull) {
		r->timed_out = true;
		report_term(r);
	} else if (r->timed_out && !r->killed && now - r->term_ns >= (uint64_t)r->timeout_kill_ms * 1000000ull) {
		r->killed = true;
		kill(r->pid, SIGKILL);
	}
}

/* One turn: the lines (each to cb), then the child's end. true on the turn the run ended (reaped, read out). */
static inline bool report_poll(struct report_run *r, report_line_cb cb, void *arg)
{
	if (r->at != REPORT_RUNNING)
		return false;
	report_watch(r, copy_now_ns());
	char b[4096];
	for (unsigned k = 0; r->fd >= 0 && !r->eof && k < COPY_READS; k++) {
		const ssize_t got = read(r->fd, b, sizeof b);
		if (got > 0)
			report_feed(r, b, (size_t)got, cb, arg);
		else if (got == 0)
			r->eof = true;
		else if (errno != EINTR)
			break;
	}
	if (!r->reaped && !(r->ctl & REPORT_CTL_NO_REAP)) {
		int ws = 0;
		const pid_t w = waitpid(r->pid, &ws, WNOHANG);
		if (w == r->pid || (w < 0 && errno == ECHILD)) {
			r->reaped = true;
			r->wstatus = w == r->pid ? ws : 0;
		}
	}
	if (!r->reaped)
		return false;
	for (unsigned k = 0; r->fd >= 0 && !r->eof && k < 64; k++) {   /* what it wrote last */
		const ssize_t got = read(r->fd, b, sizeof b);
		if (got > 0)
			report_feed(r, b, (size_t)got, cb, arg);
		else if (got == 0 || errno != EINTR)
			break;
	}
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
	if (r->ln && !r->skip) {        /* a last line with no newline */
		r->line[r->ln] = 0;
		report_take(r, r->line, cb, arg);
		r->ln = 0;
	}
	report_result_of(r);
	return true;
}

/* SIGTERM to the helper's pid (once). 0, or -1 (not running). */
static inline int report_cancel(struct report_run *r)
{
	if (r->at != REPORT_RUNNING || r->reaped || r->pid <= 0)
		return -1;
	if (!r->term)
		report_term(r);
	return 0;
}

/* The launcher's exit (copy_run.h's pair): begin sends SIGTERM and gives the deadline (0: nothing running); finish
 * polls until the end or the deadline, then SIGKILL, the reap waited for at most COPY_KILL_WAIT_MS. 0: nothing ran;
 * 1: it ended by itself; 2: killed and reaped; 3: killed, not reaped (PID 1 reaps the orphan). */
static inline uint64_t report_shutdown_begin(struct report_run *r, unsigned budget_ms)
{
	if (r->at != REPORT_RUNNING)
		return 0;
	report_cancel(r);
	return copy_now_ns() + (uint64_t)budget_ms * 1000000ull;
}
static inline int report_shutdown_finish(struct report_run *r, uint64_t deadline, report_line_cb cb, void *arg)
{
	if (r->at != REPORT_RUNNING)
		return deadline ? 1 : 0;
	for (;;) {
		if (report_poll(r, cb, arg))
			return 1;
		if (copy_now_ns() >= deadline)
			break;
		usleep(5000);
	}
	if (!r->reaped && r->pid > 0) {
		r->killed = !(r->ctl & REPORT_CTL_NO_KILL);
		if (r->killed)
			kill(r->pid, SIGKILL);
		const uint64_t kill_end = copy_now_ns() + (uint64_t)COPY_KILL_WAIT_MS * 1000000ull;
		for (;;) {
			int ws = 0;
			const pid_t w = waitpid(r->pid, &ws, WNOHANG);
			if (w == r->pid || (w < 0 && errno == ECHILD)) {
				r->reaped = true;
				r->wstatus = w == r->pid ? ws : 0;
				break;
			}
			if (copy_now_ns() >= kill_end)
				return 3;
			usleep(5000);
		}
	}
	const unsigned saved = r->ctl;
	r->ctl &= ~(unsigned)REPORT_CTL_NO_REAP;
	report_poll(r, cb, arg);
	r->ctl = saved;
	return 2;
}

/* The launcher's exit for both helpers (copy_run.h's ariel_copy and this one), both sent SIGTERM at the same place
 * (launcher.c copy_stop_begin): polled together until both ended or the later deadline passed, then each one still
 * there SIGKILLed at once, and the reaps waited for in one window of COPY_KILL_WAIT_MS: the whole exit ends at most
 * COPY_EXIT_BUDGET_MS + COPY_KILL_WAIT_MS (3.0 s) after the SIGTERMs, as copy_run.h counts it, however many helpers
 * run. cd, rd: the deadlines copy_shutdown_begin and report_shutdown_begin gave (0: that one was not running). *ck,
 * *rk: copy_shutdown_finish's codes (0 none, 1 ended by itself, 2 killed and reaped, 3 killed, not reaped). The
 * report's ctl REPORT_CTL_SERIAL_EXIT (the control) waits for them one after the other instead. */
static inline void helpers_shutdown_finish(struct copy_run *c, uint64_t cd, struct report_run *r, uint64_t rd,
                                           unsigned budget_ms, report_line_cb cb, void *arg, int *ck, int *rk)
{
	if (r->ctl & REPORT_CTL_SERIAL_EXIT) {
		*ck = copy_shutdown_finish(c, cd, budget_ms);
		*rk = report_shutdown_finish(r, rd, cb, arg);
		return;
	}
	bool cl = cd && c->at == COPY_RUNNING, rl = rd && r->at == REPORT_RUNNING;
	*ck = cd && !cl && c->at == COPY_ENDED ? 1 : 0;
	*rk = rd && !rl ? 1 : 0;
	const uint64_t dl = cd > rd ? cd : rd;
	for (;;) {
		if (cl && (copy_poll(c) & COPY_EV_END)) {
			cl = false;
			*ck = 1;
		}
		if (rl && report_poll(r, cb, arg)) {
			rl = false;
			*rk = 1;
		}
		if ((!cl && !rl) || copy_now_ns() >= dl)
			break;
		usleep(5000);
	}
	if (!cl && !rl)
		return;
	if (cl && !c->reaped && c->pid > 0) {
		c->killed = !(c->ctl & COPY_CTL_NO_KILL);
		if (c->killed)
			kill(c->pid, SIGKILL);
	}
	if (rl && !r->reaped && r->pid > 0) {
		r->killed = !(r->ctl & REPORT_CTL_NO_KILL);
		if (r->killed)
			kill(r->pid, SIGKILL);
	}
	const uint64_t kill_end = copy_now_ns() + (uint64_t)COPY_KILL_WAIT_MS * 1000000ull;
	for (;;) {
		if (cl && !c->reaped) {
			int ws = 0;
			const pid_t w = waitpid(c->pid, &ws, WNOHANG);
			if (w == c->pid || (w < 0 && errno == ECHILD)) {
				c->reaped = true;
				c->wstatus = w == c->pid ? ws : 0;
				c->stopped = false;
			}
		}
		if (rl && !r->reaped) {
			int ws = 0;
			const pid_t w = waitpid(r->pid, &ws, WNOHANG);
			if (w == r->pid || (w < 0 && errno == ECHILD)) {
				r->reaped = true;
				r->wstatus = w == r->pid ? ws : 0;
			}
		}
		if ((!cl || c->reaped) && (!rl || r->reaped))
			break;
		if (copy_now_ns() >= kill_end)
			break;
		usleep(5000);
	}
	if (cl) {
		if (c->reaped) {
			const unsigned saved = c->ctl;
			c->ctl &= ~(unsigned)COPY_CTL_NO_REAP;
			copy_poll(c);           /* the pipe read out, the end set ("lost", signal 9) */
			c->ctl = saved;
		}
		*ck = c->reaped ? 2 : 3;
	}
	if (rl) {
		if (r->reaped) {
			const unsigned saved = r->ctl;
			r->ctl &= ~(unsigned)REPORT_CTL_NO_REAP;
			report_poll(r, cb, arg);
			r->ctl = saved;
		}
		*rk = r->reaped ? 2 : 3;
	}
}

/* The notice's status line for the notice gen (false: none, the run is another notice's or idle). Also the toast's
 * line when a save ends after its notice was closed. A newer notice whose Save found an older notice's save going
 * (busy_gen) says NOTE_SAVE_BUSY until that save ends. */
static inline bool report_status_text(const struct report_run *r, unsigned gen, char *out, size_t n, unsigned ctl)
{
	out[0] = 0;
	if (r->at == REPORT_RUNNING && r->gen != gen && r->busy_gen == gen && !(ctl & REPORT_CTL_STALE_GEN)) {
		snprintf(out, n, NOTE_SAVE_BUSY);       /* this notice's Save waits for an older notice's save */
		return true;
	}
	if (r->at == REPORT_IDLE || (r->gen != gen && !(ctl & REPORT_CTL_STALE_GEN)))
		return false;
	if (r->at == REPORT_RUNNING)
		snprintf(out, n, NOTE_SAVING);
	else if (r->at == REPORT_NO_DRIVE)
		snprintf(out, n, NOTE_NO_DRIVE);
	else if (r->at == REPORT_COPY_BUSY)
		snprintf(out, n, NOTE_COPY_BUSY);
	else if (r->at == REPORT_FAILED)
		snprintf(out, n, NOTE_SAVE_FAIL "%s", r->reason[0] ? r->reason : "unknown");
	else if (r->tgt.games)
		snprintf(out, n, NOTE_SAVED REPORT_GAMES "\\" REPORT_DIR "\\%.200s", r->file);
	else
		snprintf(out, n, NOTE_SAVED_USB "%d: " REPORT_DIR "\\%.200s", r->tgt.drive + 1, r->file);
	return true;
}

#endif /* ARIEL_LAUNCHER_REPORT_RUN_H */
