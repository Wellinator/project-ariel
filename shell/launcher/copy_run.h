/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's side of ariel_copy (sdk/PROPOSAL-title-copy.md 2A; DESIGN.md "Storage"): the helper
 * started, its lines read, its end taken, and the launcher's decisions around a run. shell/ariel_copy.c's header
 * comment is the contract (the line protocol, version 1); this header follows it and nothing else. Header-only, CPU
 * only: used by the launcher (launcher.c, launcher/home.h) and shell/copy_run_test (against a fake helper that prints
 * a scripted run).
 *
 *   copy_start   fork + exec of "<prog> --root <root> [--with-nested <N>] [--at <mount>:<inode>] <op> [<title folder>
 *                [<target>]]" (the options: a delete whose question named games inside, copy_start_with; the very
 *                folder the question was on, copy_start_at): its stdin /dev/null, its
 *                stdout a pipe whose read end is ours, non-blocking (the write end stays blocking: a launcher busy
 *                elsewhere, a title on the screen, holds the helper at its next line, it loses none), its stderr the
 *                launcher's (the helpers' reasons in the launcher's log), every other fd closed, the signal mask and
 *                SIGTERM / SIGINT / SIGHUP / SIGPIPE's dispositions back to the defaults (a launcher thread's mask
 *                is inherited through exec, and SIGTERM is the cancel). The pipe's two ends are kept above fd 2 (a
 *                launcher started with stdin or stdout closed would otherwise get them there, and the child's dup2
 *                onto 1 of an fd already 1 keeps its close-on-exec: the helper would start with no stdout)
 *                An install ("install <package file> <target>", the Package Installer's: launcher/pkg_queue.h, which
 *                also tells its end) goes the same way, with "--to <mount>:<file system>", the very drive it was asked
 *                for (copy_start_to), and the deletion of a package's file ("delete-package <file>", its as well) with "--is", the very
 *                file (copy_start_is). Every signal is blocked from before the fork until the child has the defaults
 *                back: a cancel sent at once would else run the launcher's own handler in the child, and be lost
 *   copy_poll    one turn of the menu loop: what the pipe holds now (at most COPY_READS reads, never a wait),
 *                cut into lines (a partial line kept for the next read; a line longer than the buffer dropped
 *                whole), each line taken; then waitpid(WNOHANG). Returns the events of the turn (COPY_EV_*)
 *   copy_cancel  SIGTERM (then SIGCONT, so a helper stopped by SIGSTOP sees it): the helper removes its staging
 *                folder and ends "end cancelled". One that dies of it before it can take it (it had begun nothing) is
 *                "cancelled" too
 *   copy_pause   the pause while a title plays (sdk/PROPOSAL-title-copy.md 3A; DESIGN.md "Storage"): SIGSTOP when a
 *                title starts, SIGCONT when it ends, as copy_pause_plan decides (below)
 *
 * The lines (ariel_copy.c's header): "ariel-copy <version> <op> <titleId|-> <source|->" first, then "total <bytes>
 * <files>", "state <word>", "progress <done> <total> <file>", "removed <gone> <files>" (a delete's files), "blocks <n> <unchecked>" (a package's), "swept <path>", "why <text>" (the drive's helper refused:
 * its own words, usb-write's stderr line; the run's first one is kept), of a "nested" run "root <path>", "nested
 * <titleId|-> <path>" and, for the game just listed, "name <text>" (copy_nest_line; launcher/copy_nested.h runs it) and "end <status> [detail]" last;
 * fields one space apart. A line of another kind is ignored (a later version may add kinds; a kind's word must be
 * followed by its space: "totally" is not "total"). A first line that is not "ariel-copy <N> ..." ends the run with
 * the launcher's own status "protocol" (detail "no header"; "version <N>" for another version, whatever follows;
 * "a bad header" for version 1 with no op or id, an op over 15 bytes or an id over 63): the helper is sent SIGTERM
 * (it speaks another protocol: nothing it says is read), then SIGKILL if it is still there COPY_REFUSE_KILL_MS later,
 * and reaped. A helper that exits with no end line ends with the launcher's own status "lost" (detail "exit <code>"
 * or "signal <n>"). The run is over (COPY_ENDED, COPY_EV_END) once the helper is reaped and its pipe read to its
 * end: no zombie is left.
 *
 * The launcher's decisions around a run, here so the test reaches them (each one what launcher.c calls):
 *   copy_root_of        the --root: the default library's root
 *   copy_refusal        why an answer starts nothing (no storage named, no root, the start's sweep, a run going);
 *                       copy_refusal_of its code, copy_refusal_toast the toast it shows
 *   copy_end_toast      the end's toast: once, on the end's turn, never for the sweep (copy_toast_text its line)
 *   copy_end_plan_of    what an end does: the library read again (an empty one accepted), the page, the question
 *   copy_lib_keep_old   library_adopt's rule for an empty read: kept old unless the end's plan accepts it
 *   copy_shutdown_begin / copy_shutdown_finish   the launcher's exit: SIGTERM first (before the open title is
 *                       closed), then waited for until a deadline COPY_EXIT_BUDGET_MS after that SIGTERM on the
 *                       monotonic clock, then SIGKILL; reaped, or after COPY_KILL_WAIT_MS left to PID 1 as an orphan
 *   copy_pause_plan     the pause (3A): at each of the launcher's title events (a title about to be spawned, its spawn
 *                       failed, its end by any path, Home with the title kept open, a run started) stop, resume or
 *                       nothing; copy_pause applies it (never a signal to a helper reaped or not running)
 *
 * The test's controls (ctl, 0 in the launcher), each a defect copy_run_test feeds into the check it belongs to:
 * COPY_CTL_WHOLE_READS (a read's tail taken as a whole line), NO_REAP (never waitpid), BLOCKING (the read end left
 * blocking), NO_TERM (the cancel sends nothing), ANY_VERSION (the version not checked), NO_LOST (an exit with no end
 * line given no status), ROOT_FIXED (--root "/" whatever the root), KEEP_FDS (the child keeps the launcher's fds),
 * KEEP_MASK (the child keeps the launcher's signal mask), NO_ROOT_CHECK / NO_BUSY_CHECK / NO_SWEEP_CHECK
 * (copy_refusal without that rule), RELOAD_ANY (every end reads the library again), SHORT_LINE (lines held to 2048
 * bytes), END_NO_DETAIL (an end line's detail dropped), NO_HEADER_CHECK (a first line of another kind ignored, not
 * refused), KEEP_LONG (an over-long line cut and taken, not dropped), DROP_LAST (a last line with no newline dropped),
 * NO_ACCESS_CHECK (a program that cannot run started anyway), CANCEL_ANY (a cancel after the end claims to be sent),
 * LOOSE_WORDS (a kind's word matched without its space), NO_ESCALATE (a refused helper never SIGKILLed),
 * LAX_HEADER (the header's fields split by sscanf widths, "ariel-copy1" taken), LOW_FDS (the pipe's ends left at or
 * under fd 2), EMPTY_NEVER (an empty library never accepted), BUDGET_LATE (the exit's budget counted from its wait,
 * not from the SIGTERM), TOAST_SWAP (no-space given exists' toast, a failed delete a copy's), TOAST_EVERY (the end's toast on every turn after
 * the end), TOAST_SWEEP (the sweep given a toast), REFUSE_SILENT (a refused answer shows no toast). The pause's controls
 * are a word of their own (copy_run.pctl, the plan's and launcher/home.h copy_view_pause's argument; 0 in the launcher):
 * COPY_PCTL_NEVER_STOP, NEVER_CONT, ANY_PID, CANCEL_NO_CONT, HOME_RESUMES, VIEW_RUNNING (below). So are those of the
 * drive's write window (copy_run.wctl, COPY_WCTL_*, below; launcher/copy_wait.h takes them too).
 */
#ifndef ARIEL_LAUNCHER_COPY_RUN_H
#define ARIEL_LAUNCHER_COPY_RUN_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "nest_view.h"

/* pipe2(2): Linux's, declared by glibc only under _GNU_SOURCE; the launcher's headers are included by files without it */
int pipe2(int pipefd[2], int flags);

#define COPY_PROTO      1       /* ariel_copy.c: "the protocol, version 1" */
#define COPY_READS      16      /* a poll's reads at most (16 x the buffer: a turn never drains a flood for long) */
#define COPY_PATH       4096    /* a path ariel_copy prints: its realpath(3), PATH_MAX at most (ariel_copy.c P) */
#define COPY_LINE       (COPY_PATH + 256)       /* a line's bytes at most: a path and the line's fixed fields */
#define COPY_OP_MAX     15      /* the header's op (copy_op_word), bytes at most */
#define COPY_ID_MAX     63      /* the header's titleId, bytes at most (ariel_copy.c: char id[64]) */
#define COPY_REFUSE_KILL_MS 2000        /* a helper refused for its protocol: SIGTERM, then SIGKILL this much later */
/* The launcher's exit. ArielOS's PID 1 gives the launcher STOP_MS = 5000 ms from its SIGTERM before it SIGKILLs the
 * launcher's whole process group, the helper included (os/init/init.c:74; the helper is not put in a session of its
 * own). At the exit the launcher sends the helper SIGTERM first, then closes an open title (title.h: SIGTERM, SIGKILL
 * 2.0 s later, so up to ~2 s, launcher.c title_close_open), then waits for the helper until COPY_EXIT_BUDGET_MS after
 * its SIGTERM, then SIGKILL, and the reap waited for at most COPY_KILL_WAIT_MS more (a helper stuck in an
 * uninterruptible flush dies on its pending SIGKILL when the flush returns, and PID 1 reaps the orphan): the copy's part of the exit ends at most 3.0 s after the
 * helper's SIGTERM, which the launcher sends at the first place it sees the stop (launcher.c copy_stop_begin), so
 * about 2 s stay for the rest of the teardown. The error report's helper (launcher/report_run.h) is sent its SIGTERM
 * at the same place and the launcher waits for both together (report_run.h helpers_shutdown_finish: one deadline, one
 * SIGKILL window), so the 3.0 s hold with both running. That order lives in main()'s control flow: no CPU test
 * reaches it (copy_run_test 15 checks the begin / finish pair with a stand-in for the title's close; report_run_test
 * 11b the shared window, with two helpers left unreaped). */
#define COPY_STOP_MS        5000        /* os/init/init.c:74 STOP_MS */
#define COPY_EXIT_BUDGET_MS (COPY_STOP_MS / 2)
#define COPY_KILL_WAIT_MS   500         /* after the budget's SIGKILL, the reap waited for at most this: 3.0 s in all */

enum {
	COPY_CTL_WHOLE_READS = 1u << 0, COPY_CTL_NO_REAP = 1u << 1, COPY_CTL_BLOCKING = 1u << 2, COPY_CTL_NO_TERM = 1u << 3,
	COPY_CTL_ANY_VERSION = 1u << 4, COPY_CTL_NO_LOST = 1u << 5, COPY_CTL_ROOT_FIXED = 1u << 6, COPY_CTL_KEEP_FDS = 1u << 7,
	COPY_CTL_KEEP_MASK = 1u << 8, COPY_CTL_NO_ROOT_CHECK = 1u << 9, COPY_CTL_NO_BUSY_CHECK = 1u << 10,
	COPY_CTL_RELOAD_ANY = 1u << 11, COPY_CTL_SHORT_LINE = 1u << 12, COPY_CTL_END_NO_DETAIL = 1u << 13,
	COPY_CTL_NO_HEADER_CHECK = 1u << 14, COPY_CTL_KEEP_LONG = 1u << 15, COPY_CTL_DROP_LAST = 1u << 16,
	COPY_CTL_NO_ACCESS_CHECK = 1u << 17, COPY_CTL_CANCEL_ANY = 1u << 18, COPY_CTL_LOOSE_WORDS = 1u << 19,
	COPY_CTL_NO_ESCALATE = 1u << 20, COPY_CTL_LAX_HEADER = 1u << 21, COPY_CTL_LOW_FDS = 1u << 22,
	COPY_CTL_EMPTY_NEVER = 1u << 23, COPY_CTL_BUDGET_LATE = 1u << 24, COPY_CTL_NO_SWEEP_CHECK = 1u << 25,
	COPY_CTL_SWAP_OPS = 1u << 26,   /* launcher/home.h copy_op_of: copy and move swapped */
	COPY_CTL_TOAST_SWAP = 1u << 27, /* copy_toast_text: no-space given exists' line, a failed delete a copy's */
	COPY_CTL_TOAST_EVERY = 1u << 28,        /* copy_end_toast: a toast on every turn after the end, not on the end's */
	COPY_CTL_TOAST_SWEEP = 1u << 29,        /* copy_end_toast: the start's sweep given a toast too */
	COPY_CTL_REFUSE_SILENT = 1u << 30,      /* copy_refusal_toast: a refused answer shows nothing (the log line only) */
};

/* copy_shutdown_finish and report_run.h helpers_shutdown_finish: no SIGKILL at the budget's end (the helper left as one
 * stuck in an uninterruptible flush would be); report_run_test's control only (bit 31: past the enum's int range) */
#define COPY_CTL_NO_KILL (1u << 31)

/* The write window's controls (copy_run.wctl, and the functions of launcher/copy_wait.h), 0 in the launcher */
enum {
	COPY_WCTL_NO_WAIT = 1u << 0,            /* copy_wait_turn: started while the report still goes */
	COPY_WCTL_NO_RECHECK = 1u << 1,         /* copy_wait_check: the title and the storage not looked at again */
	COPY_WCTL_ONE_REASON = 1u << 2,         /* copy_window_of: every refused begin read as "could not be opened" */
	COPY_WCTL_END_FAILED = 1u << 3,         /* copy_window_of: a drive not closed read as a failed run */
	COPY_WCTL_LOG_GROWS = 1u << 4,          /* copy_log_add: no bound */
	COPY_WCTL_LOG_ALL = 1u << 5,            /* copy_log_wanted: every run logged */
	COPY_WCTL_SWEEP_ANY = 1u << 6,          /* copy_sweep_due: the sweep started beside a report */
	COPY_WCTL_VIEW_RUNNING = 1u << 7,       /* launcher/home.h copy_view_wait: a waiting run drawn as running */
	COPY_WCTL_ANY_FOLDER = 1u << 8,         /* launcher/copy_nested.h copy_quest_is: the folder not looked at again */
	COPY_WCTL_MOUNT_ONLY = 1u << 9,         /* copy_wait_check: the folder's mount alone compared, not which folder */
	COPY_WCTL_BY_LINK = 1u << 10,           /* copy_ask_start: ariel_copy given the library's link, not the folder */
	COPY_WCTL_NO_TITLE = 1u << 11,          /* copy_wait_turn: started under an open title */
	COPY_WCTL_NO_STOP = 1u << 12,           /* copy_wait_turn: started though the launcher is told to stop */
	COPY_WCTL_SSD_READERS = 1u << 13,       /* launcher/ssd_guard.h: the question's list left reading the SSD */
	COPY_WCTL_SSD_OPEN = 1u << 14,          /* launcher/ssd_guard.h ssd_busy: never */
	COPY_WCTL_NO_RESTART = 1u << 15,        /* copy_window_of: the SSD's blocked helper told as a drive's */
	COPY_WCTL_CANCEL_DELETE = 1u << 16,     /* copy_user_cancel: a delete that runs cancelled too */
	COPY_WCTL_QUEST_RETAKE = 1u << 17,      /* launcher/copy_nested.h: any folder's new mount taken after the SSD was busy */
	COPY_WCTL_ANY_SSD = 1u << 18,           /* launcher/copy_nested.h copy_quest_retake: another disk as the SSD taken */
	COPY_WCTL_QUEST_OPEN = 1u << 19,        /* launcher/copy_nested.h: the folder there as the question opens, not the library's */
	COPY_WCTL_NO_REMOVED = 1u << 20,        /* copy_line: a delete's count ignored, as before it was a line */
	COPY_WCTL_NO_HOLD = 1u << 21,           /* copy_hold_start: a delete's end shown at once */
	COPY_WCTL_HOLD_ALL = 1u << 22,          /* copy_hold_over: the hold ends by its time only, whatever the user does */
	COPY_WCTL_MOVE_CANCEL = 1u << 23,       /* copy_removing: a move never, so its delete part can be "cancelled" */
	COPY_WCTL_NO_UNCLEAN = 1u << 24,        /* copy_window_of: the SSD's log to replay read as "could not be opened" */
	COPY_WCTL_NO_BLOCKS = 1u << 25,         /* copy_line: a package's blocks ignored, as before they were a line */
	COPY_WCTL_INSTALL_TOAST = 1u << 26,     /* copy_end_toast: an install's end told here too, in a copy's words */
	COPY_WCTL_TERM_LOST = 1u << 27,         /* copy_poll: a helper that a cancel ended before it began is "lost" */
	COPY_WCTL_PLACED_OK = 1u << 28,         /* copy_placed_of: an install is in its place only with an end that says so */
};

enum copy_op { COPY_OP_COPY, COPY_OP_MOVE, COPY_OP_DELETE, COPY_OP_SWEEP, COPY_OP_NESTED, COPY_OP_INSTALL, COPY_OP_DELETE_PACKAGE, COPY_NOPS };
static const char *const copy_op_word[COPY_NOPS] = { "copy", "move", "delete", "sweep", "nested", "install", "delete-package" };
/* the op is given a storage to write */
static inline bool copy_op_to(enum copy_op op) { return op == COPY_OP_COPY || op == COPY_OP_MOVE || op == COPY_OP_INSTALL; }
enum copy_at { COPY_IDLE, COPY_RUNNING, COPY_ENDED };
enum {
	COPY_EV_HEAD = 1u << 0,         /* the first line */
	COPY_EV_TOTAL = 1u << 1,
	COPY_EV_STATE = 1u << 2,        /* a state line with another word */
	COPY_EV_PROGRESS = 1u << 3,
	COPY_EV_SWEPT = 1u << 4,
	COPY_EV_END = 1u << 5,          /* the run is over: reaped, the pipe read out (status set) */
	COPY_EV_REMOVED = 1u << 6,
	COPY_EV_BLOCKS = 1u << 7,
};

struct copy_run {
	enum copy_at at;
	pid_t pid;
	int fd;                         /* the pipe's read end (-1: closed) */
	enum copy_op op;
	char target[8];                 /* "console", "usb<N>", "ext1" ("": delete, sweep) */
	/* what the helper said */
	int version;                    /* the first line's version (0: not read yet; -1: no header) */
	char id[COPY_ID_MAX + 1];       /* its titleId ("": "-") */
	char source[COPY_PATH];         /* its resolved source ("": "-") */
	char state[16];                 /* the latest state word ("": none yet) */
	unsigned long long total, files, done;
	bool counted;                   /* a "total" line was read */
	bool removing;                  /* a "removed" line was read: gone of gone_of files, never fewer than before */
	unsigned long long gone, gone_of;
	unsigned long long blocks, unchecked;   /* an install's "blocks" line: the package's, and those with no digest to check */
	char file[1024];                /* the file being written ("-" at the last progress line) */
	unsigned swept;                 /* swept lines */
	bool end_line;                  /* an end line was read (or the protocol refused: nothing more is read) */
	bool refused;                   /* the protocol refused: SIGTERM sent at refuse_ns, SIGKILL COPY_REFUSE_KILL_MS later */
	uint64_t refuse_ns;
	char why[240];                  /* the drive's helper's words when it refused ("": it did not) */
	char status[32], detail[COPY_LINE];     /* the end's ("ok", "no-space", ..., or the launcher's "protocol", "lost") */
	/* the child */
	bool term, killed;              /* SIGTERM sent; SIGKILL sent */
	bool stopped;                   /* SIGSTOP sent and no SIGCONT since: paused while a title plays (copy_pause) */
	bool eof, reaped;
	int wstatus;
	/* a partial line */
	char buf[COPY_LINE];
	size_t n;
	bool skip;                      /* the line under way outgrew buf: dropped up to its newline */
	unsigned ctl;                   /* COPY_CTL_* (0) */
	unsigned pctl;                  /* COPY_PCTL_* (0): the pause's controls, set by the test after copy_start */
	unsigned wctl;                  /* COPY_WCTL_* (0): the write window's, the same */
	struct nest_view *nest;         /* a "nested" run's lines go here (NULL: ignored) */
};

static inline uint64_t copy_now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static inline void copy_init(struct copy_run *r)
{
	memset(r, 0, sizeof *r);
	r->fd = -1;
	r->pid = -1;
}

/* The end's status set once: the first wins (an end line, or the launcher's own). */
static inline void copy_set_end(struct copy_run *r, const char *status, const char *detail)
{
	if (r->end_line)
		return;
	r->end_line = true;
	snprintf(r->status, sizeof r->status, "%s", status);
	snprintf(r->detail, sizeof r->detail, "%s", detail ? detail : "");
}

/* The protocol refused: nothing more is taken; the helper told to stop (copy_poll). */
static inline unsigned copy_refuse(struct copy_run *r, const char *detail)
{
	copy_set_end(r, "protocol", detail);
	r->refused = true;
	return COPY_EV_HEAD;
}

/* One field of the header from *p: up to the next space or the end, at most max bytes (else false), *p past it and
 * its one space. */
static inline bool copy_field(const char **p, char *out, size_t max)
{
	const char *s = *p, *e = strchr(s, ' ');
	const size_t n = e ? (size_t)(e - s) : strlen(s);
	if (!n || n > max)
		return false;
	memcpy(out, s, n);
	out[n] = 0;
	*p = e ? e + 1 : s + n;
	return true;
}

/* The first line: "ariel-copy <version> <op> <id> <source>". */
static inline unsigned copy_header(struct copy_run *r, const char *l)
{
	char op[COPY_OP_MAX + 1] = "", id[COPY_ID_MAX + 1] = "";
	if (r->ctl & COPY_CTL_LAX_HEADER) {     /* the control: sscanf's widths split long fields, no space required */
		int v = 0, at = 0;
		if (sscanf(l, "ariel-copy%d %15s %63s %n", &v, op, id, &at) < 3 || v <= 0) {
			r->version = -1;
			return copy_refuse(r, "no header");
		}
		r->version = v;
		if (v != COPY_PROTO)
			return copy_refuse(r, "version");
		snprintf(r->id, sizeof r->id, "%s", strcmp(id, "-") ? id : "");
		snprintf(r->source, sizeof r->source, "%s", at && strcmp(l + at, "-") ? l + at : "");
		return COPY_EV_HEAD;
	}
	if (strncmp(l, "ariel-copy ", 11)) {
		if (r->ctl & COPY_CTL_NO_HEADER_CHECK)
			return 0;       /* the control: taken as a line of another kind */
		r->version = -1;
		return copy_refuse(r, "no header");
	}
	const char *p = l + 11;
	char *e;
	const long v = strtol(p, &e, 10);
	if (e == p || v <= 0 || v > 1000000 || (*e && *e != ' ')) {
		r->version = -1;
		return copy_refuse(r, "no header");
	}
	r->version = (int)v;
	if (v != COPY_PROTO && !(r->ctl & COPY_CTL_ANY_VERSION)) {
		char d[32];             /* another version, whatever its other fields */
		snprintf(d, sizeof d, "version %ld", v);
		return copy_refuse(r, d);
	}
	p = *e ? e + 1 : e;
	if (!copy_field(&p, op, COPY_OP_MAX) || !copy_field(&p, id, COPY_ID_MAX))
		return copy_refuse(r, "a bad header");  /* version 1 always names the op and the id */
	snprintf(r->id, sizeof r->id, "%s", strcmp(id, "-") ? id : "");
	snprintf(r->source, sizeof r->source, "%s", strcmp(p, "-") ? p : "");
	return COPY_EV_HEAD;
}

/* A kind's word at the line's start, with its space (the control LOOSE_WORDS: without it). */
static inline bool copy_kind(const struct copy_run *r, const char *l, const char *word)
{
	const size_t n = strlen(word);
	return !strncmp(l, word, n) && ((r->ctl & COPY_CTL_LOOSE_WORDS) || l[n] == ' ');
}

/* A "nested" run's "root <path>", "nested <titleId|-> <path>" and "name <text>": the first NEST_NAMES games named, by
 * their folder's name, or by their own when its line follows (ariel_copy reads it: no file is read on this thread). */
static inline bool copy_nest_line(struct copy_run *r, const char *l)
{
	if (r->op != COPY_OP_NESTED || !r->nest)
		return false;
	if (copy_kind(r, l, "root")) {
		r->nest->root = true;
		return true;
	}
	if (copy_kind(r, l, "name")) {
		if (r->nest->named && l[4] && l[5])
			snprintf(r->nest->name[r->nest->nname - 1], sizeof r->nest->name[0], "%s", l + 5);
		r->nest->named = false;
		return true;
	}
	const char *p = copy_kind(r, l, "nested") ? strchr(l + 7, ' ') : NULL;
	if (!p)
		return false;
	p++;
	r->nest->named = r->nest->nname < NEST_NAMES;
	if (r->nest->named) {
		const char *b = strrchr(p, '/');
		snprintf(r->nest->name[r->nest->nname++], sizeof r->nest->name[0], "%.127s", b && b[1] ? b + 1 : p);
	}
	return true;
}

/* One whole line (no newline). Returns its event (0: ignored). */
static inline unsigned copy_line(struct copy_run *r, const char *l)
{
	if (r->end_line)                /* after the end (or a refused protocol) nothing is taken */
		return 0;
	if (!r->version)
		return copy_header(r, l);
	unsigned long long a, b;
	int at = 0;
	const char *w;
	if (copy_nest_line(r, l))
		return 0;
	if (copy_kind(r, l, "total") && sscanf(l + 6, "%llu %llu", &a, &b) == 2) {
		r->total = a;
		r->files = b;
		r->counted = true;
		return COPY_EV_TOTAL;
	}
	if (copy_kind(r, l, "state") && l[5] && l[6]) {
		w = l + 6;
		if (!strcmp(r->state, w))
			return 0;
		snprintf(r->state, sizeof r->state, "%s", w);
		return COPY_EV_STATE;
	}
	if (copy_kind(r, l, "progress") && sscanf(l + 9, "%llu %llu %n", &a, &b, &at) == 2) {
		r->done = a;
		r->total = b;
		snprintf(r->file, sizeof r->file, "%s", at ? l + 9 + at : "");
		return COPY_EV_PROGRESS;
	}
	if (copy_kind(r, l, "removed") && sscanf(l + 8, "%llu %llu", &a, &b) == 2 && !(r->wctl & COPY_WCTL_NO_REMOVED)) {
		a = a < b ? a : b;
		r->gone = r->removing && a < r->gone ? r->gone : a;
		r->gone_of = b;
		r->removing = true;
		return COPY_EV_REMOVED;
	}
	if (copy_kind(r, l, "blocks") && sscanf(l + 7, "%llu %llu", &a, &b) == 2 && !(r->wctl & COPY_WCTL_NO_BLOCKS)) {
		r->blocks = a;
		r->unchecked = b;
		return COPY_EV_BLOCKS;
	}
	if (copy_kind(r, l, "swept")) {
		r->swept++;
		return COPY_EV_SWEPT;
	}
	if (copy_kind(r, l, "why") && l[3] && l[4]) {
		if (!r->why[0])
			snprintf(r->why, sizeof r->why, "%s", l + 4);
		return 0;
	}
	if (copy_kind(r, l, "end") && l[3] && l[4] && l[4] != ' ') {
		char st[32] = "";
		at = 0;
		sscanf(l + 4, "%31s %n", st, &at);
		copy_set_end(r, st, at && !(r->ctl & COPY_CTL_END_NO_DETAIL) ? l + 4 + at : "");
		return 0;               /* COPY_EV_END comes with the reaping */
	}
	return 0;                       /* another kind: ignored */
}

/* Bytes read from the pipe: cut into lines, each taken. The events, or-ed. */
static inline unsigned copy_feed(struct copy_run *r, const char *p, size_t len)
{
	unsigned ev = 0;
	const size_t cap = (r->ctl & COPY_CTL_SHORT_LINE) ? 2048 : sizeof r->buf;
	for (size_t i = 0; i < len; i++) {
		const char c = p[i];
		if (c == '\n') {
			if (!r->skip) {
				r->buf[r->n] = 0;
				ev |= copy_line(r, r->buf);
			}
			r->n = 0;
			r->skip = false;
		} else if (!r->skip) {
			if (r->n + 1 >= cap) {
				if (r->ctl & COPY_CTL_KEEP_LONG) {      /* the control: the long line cut and taken */
					r->buf[r->n] = 0;
					ev |= copy_line(r, r->buf);
				}
				r->skip = true;         /* too long for any line of the protocol: dropped whole */
				r->n = 0;
			} else
				r->buf[r->n++] = c;
		}
	}
	return ev;
}

/* An fd moved above 2 (close-on-exec), the old one closed. -1 on failure. */
static inline int copy_fd_high(int fd)
{
	if (fd > 2)
		return fd;
	const int h = fcntl(fd, F_DUPFD_CLOEXEC, 3);
	close(fd);
	return h;
}

/* Starts "<prog> --root <root> [--with-nested <with>] [--at <mnt>:<ino>] [--to <to_mnt>:<to_fs>] [--is <is>] <op>
 * [folder [target]]" (folder NULL for sweep, target NULL for delete, delete-package, nested and sweep; with < 0, mnt 0, to_mnt and to_fs 0,
 * is NULL: no option). 0, or -1 with why in err (nothing started). */
static inline int copy_start_is(struct copy_run *r, const char *prog, const char *root, enum copy_op op, const char *folder,
                                const char *target, long with, uint64_t mnt, uint64_t ino, uint64_t to_mnt, uint64_t to_fs,
                                const char *is, unsigned ctl, char *err, size_t errn)
{
	copy_init(r);
	r->ctl = ctl;
	if (op >= COPY_NOPS || (op != COPY_OP_SWEEP && !folder) || (copy_op_to(op) && !target)) {
		snprintf(err, errn, "bad arguments");
		return -1;
	}
	if (!(ctl & COPY_CTL_NO_ACCESS_CHECK) && access(prog, X_OK)) {
		snprintf(err, errn, "%s: %s", prog, strerror(errno));
		return -1;
	}
	int p[2];
	if (pipe2(p, O_CLOEXEC)) {
		snprintf(err, errn, "pipe: %s", strerror(errno));
		return -1;
	}
	if (!(ctl & COPY_CTL_LOW_FDS)) {
		p[0] = copy_fd_high(p[0]);
		p[1] = copy_fd_high(p[1]);
	}
	if (p[0] < 0 || p[1] < 0 ||
	    (!(ctl & COPY_CTL_BLOCKING) && fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK))) {
		snprintf(err, errn, "pipe: %s", strerror(errno));
		if (p[0] >= 0)
			close(p[0]);
		if (p[1] >= 0)
			close(p[1]);
		return -1;
	}
	const char *argv[16];
	char nw[24], at[48], to[48];
	unsigned a = 0;
	argv[a++] = prog;
	argv[a++] = "--root";
	argv[a++] = root && root[0] && !(ctl & COPY_CTL_ROOT_FIXED) ? root : "/";
	if (with >= 0) {
		snprintf(nw, sizeof nw, "%ld", with);
		argv[a++] = "--with-nested";
		argv[a++] = nw;
	}
	if (mnt) {
		snprintf(at, sizeof at, "%llu:%llu", (unsigned long long)mnt, (unsigned long long)ino);
		argv[a++] = "--at";
		argv[a++] = at;
	}
	if (to_mnt || to_fs) {
		snprintf(to, sizeof to, "%llu:%llu", (unsigned long long)to_mnt, (unsigned long long)to_fs);
		argv[a++] = "--to";
		argv[a++] = to;
	}
	if (is) {
		argv[a++] = "--is";
		argv[a++] = is;
	}
	argv[a++] = copy_op_word[op];
	if (op != COPY_OP_SWEEP)
		argv[a++] = folder;
	if (copy_op_to(op))
		argv[a++] = target;
	argv[a] = NULL;
	sigset_t all, was;
	sigfillset(&all);
	sigprocmask(SIG_SETMASK, &all, &was);
	const pid_t pid = fork();
	if (pid)
		sigprocmask(SIG_SETMASK, &was, NULL);
	if (pid < 0) {
		snprintf(err, errn, "fork: %s", strerror(errno));
		close(p[0]);
		close(p[1]);
		return -1;
	}
	if (!pid) {                     /* the child: async-signal-safe calls only (the launcher has threads) */
		static const int sigs[] = { SIGTERM, SIGINT, SIGHUP, SIGPIPE };
		for (unsigned k = 0; k < sizeof sigs / sizeof sigs[0]; k++)
			signal(sigs[k], SIG_DFL);
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, ctl & COPY_CTL_KEEP_MASK ? &was : &none, NULL);
		const int dn = open("/dev/null", O_RDONLY);
		if (dn < 0 || dup2(dn, 0) < 0 || dup2(p[1], 1) < 0)
			_exit(127);
		if (!(ctl & COPY_CTL_KEEP_FDS)) {
#ifdef SYS_close_range
			if (syscall(SYS_close_range, 3u, ~0u, 0u))
#endif
				for (int fd = 3; fd < 4096; fd++)
					close(fd);
		} else if (dn > 2)
			close(dn);       /* the control: only its own /dev/null closed */
		execv(prog, (char *const *)argv);
		_exit(127);
	}
	close(p[1]);
	r->at = COPY_RUNNING;
	r->pid = pid;
	r->fd = p[0];
	r->op = op;
	snprintf(r->target, sizeof r->target, "%s", copy_op_to(op) ? target : "");
	return 0;
}
static inline int copy_start_to(struct copy_run *r, const char *prog, const char *root, enum copy_op op, const char *folder,
                                const char *target, long with, uint64_t mnt, uint64_t ino, uint64_t to_mnt, uint64_t to_fs,
                                unsigned ctl, char *err, size_t errn)
{
	return copy_start_is(r, prog, root, op, folder, target, with, mnt, ino, to_mnt, to_fs, NULL, ctl, err, errn);
}
static inline int copy_start_at(struct copy_run *r, const char *prog, const char *root, enum copy_op op, const char *folder,
                                const char *target, long with, uint64_t mnt, uint64_t ino, unsigned ctl, char *err, size_t errn)
{
	return copy_start_to(r, prog, root, op, folder, target, with, mnt, ino, 0, 0, ctl, err, errn);
}
static inline int copy_start_with(struct copy_run *r, const char *prog, const char *root, enum copy_op op,
                                  const char *folder, const char *target, long with, unsigned ctl, char *err, size_t errn)
{
	return copy_start_at(r, prog, root, op, folder, target, with, 0, 0, ctl, err, errn);
}
static inline int copy_start(struct copy_run *r, const char *prog, const char *root, enum copy_op op,
                             const char *folder, const char *target, unsigned ctl, char *err, size_t errn)
{
	return copy_start_with(r, prog, root, op, folder, target, -1, ctl, err, errn);
}

/* The pause's controls (copy_run.pctl; the plan's and copy_view_pause's argument), 0 in the launcher. */
enum {
	COPY_PCTL_NEVER_STOP = 1u << 0,         /* copy_pause_plan: a title's start never stops the helper */
	COPY_PCTL_NEVER_CONT = 1u << 1,         /* copy_pause_plan: a title's end never resumes it */
	COPY_PCTL_ANY_PID = 1u << 2,            /* copy_pause_plan: a helper reaped or not running signalled too */
	COPY_PCTL_CANCEL_NO_CONT = 1u << 3,     /* copy_cancel: SIGTERM with no SIGCONT (a stopped helper never sees it) */
	COPY_PCTL_HOME_RESUMES = 1u << 4,       /* copy_pause_plan: Home with the title kept open resumes the helper */
	COPY_PCTL_VIEW_RUNNING = 1u << 5,       /* launcher/home.h copy_view_pause: a paused run drawn as running */
	COPY_PCTL_PLAY_ANY = 1u << 6,           /* copy_play_refused: Play never refused */
};

/* SIGTERM to the helper (once), then SIGCONT (a helper stopped by the pause runs to see it: ariel_copy's handler takes
 * SIGTERM only when it runs, and its cleanup, the staging folder removed, needs it to run). 0, or -1 (not running). */
static inline int copy_cancel(struct copy_run *r)
{
	if (r->at != COPY_RUNNING || r->reaped || r->pid <= 0)
		return (r->ctl & COPY_CTL_CANCEL_ANY) ? 0 : -1;
	if (!r->term) {
		r->term = true;
		if (r->ctl & COPY_CTL_NO_TERM)
			return 0;
		kill(r->pid, SIGTERM);
		if (!(r->pctl & COPY_PCTL_CANCEL_NO_CONT)) {
			kill(r->pid, SIGCONT);
			r->stopped = false;
		}
	}
	return 0;
}

/* The run removes a title now: a delete, or a move whose copy stands and whose source goes (its folder is set aside
 * right after "state deleting"). Such a run cannot be cancelled, and its title cannot be played. */
static inline bool copy_removing(const struct copy_run *r)
{
	return r->at == COPY_RUNNING &&
	       (r->op == COPY_OP_DELETE || (r->op == COPY_OP_MOVE && !(r->wctl & COPY_WCTL_MOVE_CANCEL) &&
	                                    (!strcmp(r->state, "deleting") || !strcmp(r->state, "closing"))));
}

/* The user's Cancel: a copy or a move that runs. Never a delete, nor a move's delete part (ariel_copy takes no signal there): it can be given up only at its question or while it
 * waits (docs/DECISIONS.md, 2026-12-23), so a Cancel pressed as a waiting one starts is dropped. 0: sent. */
static inline int copy_user_cancel(struct copy_run *r, unsigned wctl)
{
	return copy_removing(r) && !(wctl & COPY_WCTL_CANCEL_DELETE) ? -1 : copy_cancel(r);
}

/* What the pipe holds now, at most max reads (never a wait). */
static inline unsigned copy_read(struct copy_run *r, unsigned max)
{
	unsigned ev = 0;
	char b[4096];
	for (unsigned k = 0; r->fd >= 0 && !r->eof && k < max; k++) {
		const ssize_t got = read(r->fd, b, sizeof b);
		if (got > 0) {
			ev |= copy_feed(r, b, (size_t)got);
			if ((r->ctl & COPY_CTL_WHOLE_READS) && r->n)
				ev |= copy_feed(r, "\n", 1);    /* the control: a read's tail taken as a whole line */
		} else if (got == 0)
			r->eof = true;
		else if (errno != EINTR)
			break;          /* EAGAIN: nothing more now */
	}
	return ev;
}

/* One turn: the lines, then the child's end. The events. */
static inline unsigned copy_poll(struct copy_run *r)
{
	if (r->at != COPY_RUNNING)
		return 0;
	unsigned ev = copy_read(r, COPY_READS);
	if (r->refused && !r->reaped) {         /* another protocol: told to stop, killed if it does not */
		if (!r->term) {
			r->refuse_ns = copy_now_ns();
			copy_cancel(r);
		} else if (!r->killed && !(r->ctl & COPY_CTL_NO_ESCALATE) &&
		           copy_now_ns() - r->refuse_ns >= (uint64_t)COPY_REFUSE_KILL_MS * 1000000ull) {
			r->killed = true;
			kill(r->pid, SIGKILL);
		}
	}
	if (!r->reaped && !(r->ctl & COPY_CTL_NO_REAP)) {
		int ws = 0;
		const pid_t w = waitpid(r->pid, &ws, WNOHANG);
		if (w == r->pid || (w < 0 && errno == ECHILD)) {
			r->reaped = true;
			r->wstatus = w == r->pid ? ws : 0;
			r->stopped = false;     /* gone: nothing to resume */
		}
	}
	if (r->reaped && !r->eof)
		ev |= copy_read(r, 1024);       /* the child is gone: what it wrote last (a grandchild holding the pipe
		                                 * open is not waited for) */
	if (!r->reaped)
		return ev;
	if (r->fd >= 0)
		close(r->fd);
	r->fd = -1;
	if (r->n && !r->skip && !(r->ctl & COPY_CTL_DROP_LAST)) {      /* a last line with no newline */
		r->buf[r->n] = 0;
		ev |= copy_line(r, r->buf);
		r->n = 0;
	}
	/* ariel_copy takes SIGTERM before it touches anything: one that died of ours had not come to that */
	if (!r->end_line && r->term && !r->version && WIFSIGNALED(r->wstatus) && WTERMSIG(r->wstatus) == SIGTERM &&
	    !(r->wctl & COPY_WCTL_TERM_LOST))
		copy_set_end(r, "cancelled", "");
	if (!r->end_line && !(r->ctl & COPY_CTL_NO_LOST)) {
		char d[32];
		if (WIFSIGNALED(r->wstatus))
			snprintf(d, sizeof d, "signal %d", WTERMSIG(r->wstatus));
		else
			snprintf(d, sizeof d, "exit %d", WIFEXITED(r->wstatus) ? WEXITSTATUS(r->wstatus) : -1);
		copy_set_end(r, "lost", d);
	}
	r->at = COPY_ENDED;
	return ev | COPY_EV_END;
}

/* ---- The launcher's decisions around a run (launcher.c copy_begin, copy_turn, library_adopt and its exit) ---- */

/* The --root of every run: the default library's root (rule_root: the runtime's rule, system/libs/root_rule.h, the
 * same the library's <root>/user/app comes from) without a trailing '/', "/" kept; "" without the default library
 * (by_default false: a --games or --no-games library has no console storage, no run). */
static inline void copy_root_of(const char *rule_root, bool by_default, char *out, size_t n)
{
	if (!by_default || !rule_root || !rule_root[0]) {
		snprintf(out, n, "%s", "");
		return;
	}
	size_t l = strlen(rule_root);
	while (l > 1 && rule_root[l - 1] == '/')
		l--;
	snprintf(out, n, "%.*s", (int)l, rule_root);
}

/* Why an answer starts nothing (COPY_REFUSE_NONE: start it): no storage named by the answer, no console storage (root
 * ""), the start's sweep of an interrupted run's leftovers still going, another run going (one at a time: ariel_copy's
 * lock), another answer still waiting for the error report, or (PAUSED) for the open title to close (launcher/copy_wait.h;
 * launcher.c copy_begin finds them).
 * copy_refusal gives the log's words, copy_refusal_toast the screen's. */
enum copy_refuse { COPY_REFUSE_NONE, COPY_REFUSE_TARGET, COPY_REFUSE_ROOT, COPY_REFUSE_SWEEP, COPY_REFUSE_BUSY,
	           COPY_REFUSE_WAITING, COPY_REFUSE_PAUSED };
static inline enum copy_refuse copy_refusal_of(const struct copy_run *cur, const char *root, bool target_ok, unsigned ctl)
{
	if (!target_ok)
		return COPY_REFUSE_TARGET;
	if ((!root || !root[0]) && !(ctl & COPY_CTL_NO_ROOT_CHECK))
		return COPY_REFUSE_ROOT;
	if (cur && cur->at == COPY_RUNNING && cur->op == COPY_OP_SWEEP && !(ctl & COPY_CTL_NO_SWEEP_CHECK))
		return COPY_REFUSE_SWEEP;
	if (cur && cur->at == COPY_RUNNING && cur->op != COPY_OP_SWEEP && !(ctl & COPY_CTL_NO_BUSY_CHECK))
		return COPY_REFUSE_BUSY;
	return COPY_REFUSE_NONE;
}
static inline const char *copy_refusal_word(enum copy_refuse r)
{
	static const char *const why[] = {
		NULL,
		"the answer names no storage",
		"the library is not the console's storage (--games or --no-games)",
		"the leftovers of an interrupted copy are being removed (the start's sweep)",
		"a copy is running (one at a time)",
		"another one waits for the error report (one at a time)",
		"another one waits for the open title to close (one at a time)",
	};
	return why[r];
}
static inline const char *copy_refusal(const struct copy_run *cur, const char *root, bool target_ok, unsigned ctl)
{
	return copy_refusal_word(copy_refusal_of(cur, root, target_ok, ctl));
}

#define COPY_SWEEP_TOAST "An interrupted copy is being cleared: try again in a moment"
/* The toast a refused answer shows (launcher.c copy_begin; DESIGN.md "Storage" names none: these lines are the UI
 * track's, 2026-12-01, in the toast's grammar, short and plain), its log line printed as before. busy_name: the title
 * worked on, busy_op what is done with it (a busy refusal says both, as Options' "<title> is copying"). false: no toast
 * (COPY_REFUSE_NONE). */
static inline bool copy_refusal_toast(enum copy_refuse why, const char *busy_name, enum copy_op busy_op, char *out, size_t n,
                                      unsigned ctl)
{
	out[0] = 0;
	if (why == COPY_REFUSE_NONE || (ctl & COPY_CTL_REFUSE_SILENT))
		return false;
	if (why == COPY_REFUSE_TARGET)
		snprintf(out, n, "That storage is not there any more");
	else if (why == COPY_REFUSE_ROOT)
		snprintf(out, n, "This library has no console storage to copy to");
	else if (why == COPY_REFUSE_SWEEP)
		snprintf(out, n, COPY_SWEEP_TOAST);
	else if (why == COPY_REFUSE_WAITING)
		snprintf(out, n, "%.120s is waiting for the report: one at a time", busy_name && busy_name[0] ? busy_name : "A title");
	else if (why == COPY_REFUSE_PAUSED)
		snprintf(out, n, "%.100s waits for the open title to close: one at a time", busy_name && busy_name[0] ? busy_name : "A title");
	else
		snprintf(out, n, busy_op == COPY_OP_DELETE || busy_op == COPY_OP_DELETE_PACKAGE ? "%.120s is being deleted: one at a time"
		                 : busy_op == COPY_OP_INSTALL ? "%.120s is installing: one at a time"
		                 : busy_op == COPY_OP_MOVE ? "%.120s is moving: one at a time" : "%.120s is copying: one copy at a time",
		         busy_name && busy_name[0] ? busy_name : "A title");
	return true;
}

/* What stops a delete or a move before anything is touched, for "<title> was not deleted: <reason>" (or "moved"); NULL:
 * another end. "nested": games inside that were not counted (a delete's question names them, so for a delete they
 * changed since: copy_toast_text; a move has no such question); "scan-root": the folder is one titles are registered
 * from, so all it holds would go;
 * "outside holds": another title of the library, or such a folder, is inside; "outside system": the console's own;
 * "changed": another folder is where the question's was. */
static inline const char *copy_held_why(const char *status, const char *detail)
{
	if (!strcmp(status, "changed"))
		return "it was removed or changed";
	if (!strcmp(status, "nested"))
		return "its folder holds games that are not in the library";
	if (!strcmp(status, "scan-root"))
		return "its folder is also a folder for games";
	if (strcmp(status, "outside") || !detail)
		return NULL;
	return !strncmp(detail, "holds ", 6) ? "its folder holds another game or a folder for games"
	       : !strncmp(detail, "system ", 7) ? "its folder is one the console keeps" : NULL;
}

/* The statuses a delete ends with before anything goes, and why; storage: the storage's name comes before it. */
struct copy_whole { const char *status, *why; bool storage; };
static inline const struct copy_whole *copy_whole_why(const char *status)
{
	static const struct copy_whole whole[] = {
		{ "outside", "its folder is outside the game folders", false },
		{ "not-a-title", "its folder is missing or not a title", false },
		{ "busy", "another task is still running", false },
		{ "unsupported", "another drive is mounted inside it", false },
		{ "cancelled", "cancelled", false },
		{ "read-only", " is read-only", true },
		{ "source-gone", " stopped answering", true },
	};
	for (size_t k = 0; k < sizeof whole / sizeof whole[0]; k++)
		if (!strcmp(status, whole[k].status))
			return &whole[k];
	return NULL;
}

/* A delete's end that is not ok (copy_toast_text): never a copy's words. "<title> was not deleted: <reason>" only for
 * the statuses ariel_copy ends with before "state deleting", the title whole. An io error, a lost helper and a refused
 * protocol may come after part of the title is gone, so they claim neither: "Deleting <title> did not finish: <reason>"
 * (any status not known here too). The refusals of copy_held_why have their line before this. A delete's
 * "unsupported" is a mount point only: links and special files go with the title. from: the storage the title is on. */
static inline void copy_delete_fail_text(const char *status, const char *detail, const char *title, const char *from,
                                         char *out, size_t n)
{
	const struct copy_whole *w = copy_whole_why(status);
	if (w) {
		snprintf(out, n, "%.120s was not deleted: %s%s", title, w->storage ? from : "", w->why);
		return;
	}
	if (!strcmp(status, "io")) {
		const char *d = detail ? detail : "";
		const size_t k = strcspn(d, " ");
		snprintf(out, n, "Deleting %.120s did not finish: a read or write error (io %.*s)", title, (int)(k < 12 ? k : 12),
		         k ? d : "?");
	} else
		snprintf(out, n, "Deleting %.120s did not finish: %.31s", title,
		         !strcmp(status, "lost") ? "its helper stopped" : !strcmp(status, "protocol") ? "its helper was not understood"
		         : status[0] ? status : "unknown");
}

/* A copy's or a move's end the prototype has no line for, in words. "<title> was not moved: <reason>" for the statuses
 * that leave no copy behind; "outside" (an app under /data, as /data/homebrew's: ariel_copy.c) names the folder. A lost
 * helper or a refused protocol may come later, so they do not say that nothing happened: "Moving <title> did not finish:
 * <reason>"; a status not known here is given in brackets. "read-only" is the target's: a move's source on NTFS ends so
 * after its copy too, but the launcher offers Move from console storage only. Short on purpose: the banner has two lines
 * of 456 px (notif_draw.h), about 50 characters with the title. */
static inline void copy_move_fail_text(enum copy_op op, const char *status, const char *title, const char *to,
                                       char *out, size_t n)
{
	static const struct { const char *status, *why; bool to; } whole[] = {
		{ "not-a-title", "no title in its folder", false },
		{ "busy", "another task is running", false },
		{ "usage", "an internal error", false },
		{ "same-storage", "it is already there", false },
		{ "unsupported", "unsupported files inside", false },
		{ "read-only", " is read-only", true },
	};
	const bool move = op == COPY_OP_MOVE;
	if (!strcmp(status, "outside")) {
		snprintf(out, n, "%.120s cannot be %s from its folder", title, move ? "moved" : "copied");
		return;
	}
	for (size_t k = 0; k < sizeof whole / sizeof whole[0]; k++)
		if (!strcmp(status, whole[k].status)) {
			snprintf(out, n, "%.120s was not %s: %s%s", title, move ? "moved" : "copied", whole[k].to ? to : "", whole[k].why);
			return;
		}
	if (!strcmp(status, "lost") || !strcmp(status, "protocol"))
		snprintf(out, n, "%s %.120s did not finish: %s", move ? "Moving" : "Copying", title,
		         status[0] == 'l' ? "its helper stopped" : "its helper was not understood");
	else
		snprintf(out, n, "%s %.120s did not finish: an error (%.31s)", move ? "Moving" : "Copying", title,
		         status[0] ? status : "unknown");
}

/* The end's toast (DESIGN.md "Storage", "The end"; home.html CEND, titleDelete): one line per ariel_copy status. op
 * the run's; title its name; to the storage written ("console storage", "USB drive 1": launcher/home.h
 * copy_target_name), from the storage the title was on (a delete's, a copy in's drive). The drive a source-gone names
 * is the USB side: a move's target, a copy's source (home.html CEND["source-gone"]). io's errno is its detail's first
 * word ("io 5 write a.bin"). A delete's ok: "<title> deleted from <storage>" (home.html titleDelete); its other ends:
 * copy_delete_fail_text. What stops a delete or a move alike: copy_held_why. Any other status of a copy or a move
 * (usage, busy, not-a-title, outside, same-storage, read-only, unsupported, and the launcher's own protocol and lost):
 * copy_move_fail_text. */
static inline void copy_toast_text(enum copy_op op, const char *status, const char *detail, const char *title,
                                   const char *to, const char *from, char *out, size_t n, unsigned ctl)
{
	const char *drive = op == COPY_OP_MOVE ? to : from;
	if ((ctl & COPY_CTL_TOAST_SWAP) && !strcmp(status, "no-space"))
		status = "exists";      /* the control: one status given another's line */
	const char *held = op == COPY_OP_DELETE && !strcmp(status, "nested") ? "the games in its folder changed"
	                   : op == COPY_OP_DELETE || op == COPY_OP_MOVE || !strcmp(status, "changed") ? copy_held_why(status, detail)
	                                                                                              : NULL;
	if (held && !(ctl & COPY_CTL_TOAST_SWAP)) {
		snprintf(out, n, "%.120s was not %s: %s", title, op == COPY_OP_MOVE ? "moved" : op == COPY_OP_COPY ? "copied" : "deleted", held);
		return;
	}
	if (op == COPY_OP_DELETE && strcmp(status, "ok") && !(ctl & COPY_CTL_TOAST_SWAP)) {
		copy_delete_fail_text(status, detail, title, from, out, n);
		return;
	}
	if (!strcmp(status, "ok"))
		snprintf(out, n, op == COPY_OP_MOVE ? "%.120s moved to %s" : op == COPY_OP_DELETE ? "%.120s deleted from %s"
		                                                                               : "%.120s copied to %s",
		         title, op == COPY_OP_DELETE ? from : to);
	else if (!strcmp(status, "no-space")) {
		/* "<needed> <free> console": it is console storage that is full, whatever the target */
		const char *d = detail ? strrchr(detail, ' ') : NULL;
		snprintf(out, n, "Not enough space on %s: nothing was copied", d && !strcmp(d, " console") ? "console storage" : to);
	} else if (!strcmp(status, "source-gone"))
		snprintf(out, n, "%s was removed: the copy stopped", drive);
	else if (!strcmp(status, "too-large-for-fat32"))
		snprintf(out, n, "%s is FAT32: a file is over 4 GB", to);
	else if (!strcmp(status, "exists"))
		snprintf(out, n, "%.120s is already on %s", title, to);
	else if (!strcmp(status, "cancelled"))
		snprintf(out, n, "Copy cancelled: nothing was kept");
	else if (!strcmp(status, "io")) {
		const char *d = detail ? detail : "";
		const size_t k = strcspn(d, " ");
		snprintf(out, n, "The copy stopped: a read or write error (io %.*s)", (int)(k < 12 ? k : 12), k ? d : "?");
	} else
		copy_move_fail_text(op, status, title, to, out, n);
}

/* ---- The drive's write window (os/.../usr/lib/arielos/usb-write: one writer for the whole board) ---- */

/* Whether a run opens it: a copy or an install to a drive, a move (one of its ends is a drive), a delete (a title's, a package's file's) on a USB drive, the start's
 * sweep (it may). A copy to console storage and a delete there or on the internal SSD (its own helper, ext1-write) do
 * not, and go beside an error report's save. */
static inline bool copy_writes_drive(enum copy_op op, const char *target, bool title_on_drive)
{
	return op == COPY_OP_SWEEP || op == COPY_OP_MOVE || ((op == COPY_OP_DELETE || op == COPY_OP_DELETE_PACKAGE) && title_on_drive) ||
	       ((op == COPY_OP_COPY || op == COPY_OP_INSTALL) && target && !strncmp(target, "usb", 3));
}

/* What a run's end says of the window: ariel_copy's "io 0 usb-write <N> begin: exit <k>" and "io 0 usb-write end: exit
 * <k>[ (the source kept)]" (ext1-write the same), the kind from the helper's own words ("why"). A refused begin comes
 * before anything of the title is removed. A refused end comes after the work, all of it synced: OPEN, the drive stays
 * read-write; MARKED, it is read only but still marked, or its boot sector did not answer; GONE, it was pulled first,
 * so the work is not known to be whole. kept: a move stopped there, the copy made and the source not touched.
 * RESTART: the internal SSD, whose end failed after the work: ext1-write refuses every later begin until a reboot
 * (its BLOCKED file); LOCKED: such a refused begin, nothing removed. UNCLEAN: the internal SSD's file system has a log
 * to replay, since its other system (Bazzite) was not shut down cleanly: ext1-write refuses, nothing removed, until that
 * system was started once and shut down. */
enum copy_win_at { COPY_WIN_NONE, COPY_WIN_BUSY, COPY_WIN_DAMAGED, COPY_WIN_REFUSED, COPY_WIN_OPEN, COPY_WIN_MARKED,
	           COPY_WIN_GONE, COPY_WIN_RESTART, COPY_WIN_LOCKED, COPY_WIN_UNCLEAN };
struct copy_win { enum copy_win_at at; bool kept, ext1; };
static inline struct copy_win copy_window_of(const char *status, const char *detail, const char *why, unsigned wctl)
{
	struct copy_win w = { COPY_WIN_NONE, false, false };
	if (strcmp(status, "io") || !detail)
		return w;
	w.ext1 = !strncmp(detail, "0 ext1-write ", 13);
	if (!w.ext1 && strncmp(detail, "0 usb-write ", 12))
		return w;
	if (!why)
		why = "";
	if (strstr(detail, "begin: exit ")) {
		w.at = (wctl & COPY_WCTL_ONE_REASON) ? COPY_WIN_REFUSED
		       : w.ext1 && strstr(why, "an earlier end failed") && !(wctl & COPY_WCTL_NO_RESTART) ? COPY_WIN_LOCKED
		       : w.ext1 && strstr(why, "has a log to replay") && !(wctl & COPY_WCTL_NO_UNCLEAN) ? COPY_WIN_UNCLEAN
		       : strstr(why, "a copy is already open") || strstr(why, "a copy is being opened") ? COPY_WIN_BUSY
		       : strstr(why, "is marked dirty") ? COPY_WIN_DAMAGED : COPY_WIN_REFUSED;
	} else if (strstr(detail, "end: exit ") && !(wctl & COPY_WCTL_END_FAILED)) {
		w.kept = strstr(detail, "(the source kept)") != NULL;
		w.at = w.ext1 && !(wctl & COPY_WCTL_NO_RESTART) ? COPY_WIN_RESTART
		       : strstr(why, "the drive is gone") ? COPY_WIN_GONE
		       : strstr(why, "dirty mark is still set") || strstr(why, "boot sector could not be read") ? COPY_WIN_MARKED
		                                                                                                  : COPY_WIN_OPEN;
	}
	return w;
}
/* The run's work was done, whatever its drive's close said: the library changed as after an ok. */
static inline bool copy_win_done(const struct copy_win *w)
{
	return (w->at == COPY_WIN_OPEN || w->at == COPY_WIN_MARKED || w->at == COPY_WIN_RESTART) && !w->kept;
}
/* Whether an install's title is in its place, whatever its end was. ariel_copy says "state swapping" before the rename and
 * "state closing" once that is done and on the disk, so: YES with an ok, after "closing", or with a window's end that
 * copy_win_done takes. MAYBE when it was cut between the two (killed, or its drive pulled): the title may be there. NO before
 * "swapping", and when ariel_copy itself says that the rename failed.
 * A package's file deleted, the same way: YES, it is gone; "deleting" for "swapping"; and MAYBE too when it is gone and its folder's
 * fsync failed, "io <errno> fsync ...": a power loss may bring it back. */
enum copy_placed { COPY_PLACED_NO, COPY_PLACED_MAYBE, COPY_PLACED_YES };
static inline enum copy_placed copy_placed_of(const struct copy_run *r)
{
	const struct copy_win w = copy_window_of(r->status, r->detail, r->why, r->wctl);
	if (!strcmp(r->status, "ok") || copy_win_done(&w))
		return COPY_PLACED_YES;
	if (r->wctl & COPY_WCTL_PLACED_OK)
		return COPY_PLACED_NO;
	if (!strcmp(r->state, "closing"))
		return COPY_PLACED_YES;
	const bool file = r->op == COPY_OP_DELETE_PACKAGE;
	const char *const what = strchr(r->detail, ' ');
	const bool cut = !strcmp(r->status, "lost") || w.at == COPY_WIN_GONE ||
	                 (file && !strcmp(r->status, "io") && what && !strncmp(what, " fsync ", 7));
	return !strcmp(r->state, file ? "deleting" : "swapping") && cut ? COPY_PLACED_MAYBE : COPY_PLACED_NO;
}
/* The toast of such an end (to, from: copy_toast_text's). An open drive goes read only at the next begin (a dead owner's
 * window is closed first) or when the console is turned off (os/init/init.c unmounts every drive), which is what the
 * line asks for. false: the end is not the window's. */
static const char *const copy_done_word[COPY_NOPS] = { "copied", "moved", "deleted", "swept", "listed", "installed", "deleted" };
static inline bool copy_window_text(enum copy_op op, const struct copy_win *w, const char *title, const char *to,
                                    const char *from, char *out, size_t n)
{
	const char *drive = w->ext1 ? "the internal SSD" : op == COPY_OP_COPY || op == COPY_OP_INSTALL || (op == COPY_OP_MOVE && w->kept) ? to : from;
	char did[96];
	if (w->kept)
		snprintf(did, sizeof did, "%.60s was copied, not moved", title);
	else
		snprintf(did, sizeof did, "%.60s was %s", title, copy_done_word[op]);
	switch (w->at) {
	case COPY_WIN_BUSY:
	case COPY_WIN_DAMAGED:
	case COPY_WIN_REFUSED:
		snprintf(out, n, "%.90s was not %s: %s", title, copy_done_word[op],
		         w->at == COPY_WIN_BUSY ? "another write is in progress, try again in a moment"
		         : w->at == COPY_WIN_DAMAGED ? "the drive is marked damaged, check it on a PC"
		                                     : "the drive could not be opened for writing");
		return true;
	case COPY_WIN_OPEN:
		snprintf(out, n, "%s, but %.20s is still open: turn the console off before removing it", did, drive);
		return true;
	case COPY_WIN_LOCKED:
		snprintf(out, n, "%.90s was not %s: the internal SSD is locked, restart the console", title, copy_done_word[op]);
		return true;
	case COPY_WIN_UNCLEAN:          /* no "was": with it a title of 14 characters does not fit the banner's two lines */
		snprintf(out, n, "%.90s not %s: start Bazzite and shut it down", title, copy_done_word[op]);
		return true;
	case COPY_WIN_RESTART:
		snprintf(out, n, "%s, but the internal SSD is locked: restart the console", did);
		return true;
	case COPY_WIN_MARKED:
		snprintf(out, n, "%s, but %.20s needs a check on a PC", did, drive);
		return true;
	case COPY_WIN_GONE:
		snprintf(out, n, "%s %.90s did not finish: %s was removed", op == COPY_OP_DELETE ? "Deleting" : op == COPY_OP_MOVE
		         ? "Moving" : "Copying", title, drive);
		return true;
	default:
		return false;
	}
}

/* Whether this turn shows the end's toast, and its line (copy_window_text, else copy_toast_text): only on the turn whose events hold the end
 * (COPY_EV_END: once a run), never for the start's sweep (it is the system's, not the user's) nor an install or a package's file deleted (launcher/pkg_queue.h
 * gives its end, in the package's own reasons). launcher.c copy_turn calls
 * it every turn with that turn's events (0 once the run is over). */
static inline bool copy_end_toast(const struct copy_run *r, unsigned ev, const char *title, const char *to, const char *from,
                                  char *out, size_t n, unsigned ctl)
{
	out[0] = 0;
	const bool end = (ctl & COPY_CTL_TOAST_EVERY) ? r->at == COPY_ENDED : (ev & COPY_EV_END) != 0;
	if (!end || (r->op == COPY_OP_SWEEP && !(ctl & COPY_CTL_TOAST_SWEEP)) ||
	    ((r->op == COPY_OP_INSTALL || r->op == COPY_OP_DELETE_PACKAGE) && !(r->wctl & COPY_WCTL_INSTALL_TOAST)))
		return false;
	const struct copy_win w = copy_window_of(r->status, r->detail, r->why, r->wctl);
	if (!copy_window_text(r->op, &w, title, to, from, out, n))
		copy_toast_text(r->op, r->status, r->detail, title, to, from, out, n, ctl);
	return true;
}

/* What an ended run does: an ok end of a copy, a move or a delete (or its work done and its drive not closed) reads the library again (now, whether the homebrew
 * roots are followed or not, --auto too) and accepts it empty (the last title deleted or moved away); a delete's ok
 * closes the page of the title deleted (page_on_it); any other end, and the start's sweep, only leave the progress
 * (the library as it was). The cancel question closes on every end. An install reads it again when its title is, or may be,
 * in its place. A package's file deleted is no title: it stays. */
struct copy_end_plan { bool reload, accept_empty, close_page, close_question; };
static inline struct copy_end_plan copy_end_plan_of(const struct copy_run *r, bool page_on_it, unsigned ctl)
{
	const struct copy_win w = copy_window_of(r->status, r->detail, r->why, r->wctl);
	const bool ok = ((!strcmp(r->status, "ok") || copy_win_done(&w)) && r->op != COPY_OP_SWEEP &&
	                 r->op != COPY_OP_DELETE_PACKAGE) ||
	                (ctl & COPY_CTL_RELOAD_ANY);
	const bool placed = r->op == COPY_OP_INSTALL && copy_placed_of(r) != COPY_PLACED_NO;
	struct copy_end_plan p = { ok || placed, ok, ok && r->op == COPY_OP_DELETE && page_on_it, true };
	return p;
}

/* A delete that ended ok on the page that shows it: its full bar stands COPY_HOLD_MS before the end's message, the page
 * closed and the library read, so that a delete of a few milliseconds is seen. 1 s: the time to read two short lines (the
 * title's name is over them); the message that follows stays 4 s. The hold gives way at once to anything the user
 * does (a press, the page left, another answer) and to the launcher's stop: it delays nothing that was asked for. */
#define COPY_HOLD_MS 1000
struct copy_hold { bool on, over; uint64_t t0; };       /* over: the user did something */
static inline bool copy_hold_start(struct copy_hold *h, const struct copy_run *r, bool page_on_it, uint64_t now, unsigned wctl)
{
	h->on = r->op == COPY_OP_DELETE && !strcmp(r->status, "ok") && page_on_it && !(wctl & COPY_WCTL_NO_HOLD);
	h->over = false;
	h->t0 = now;
	return h->on;
}
static inline bool copy_hold_over(const struct copy_hold *h, bool page_on_it, bool stop, uint64_t now, unsigned wctl)
{
	return now - h->t0 >= (uint64_t)COPY_HOLD_MS * 1000000ull || ((h->over || stop || !page_on_it) && !(wctl & COPY_WCTL_HOLD_ALL));
}

/* A delete refused for what its folder holds now: its question is asked again, on a new list (launcher/home.h set_reask). */
static inline bool copy_end_reask(const struct copy_run *r)
{
	return r->op == COPY_OP_DELETE && (!strcmp(r->status, "nested") || !strcmp(r->status, "scan-root"));
}

/* library_adopt's rule for what it read: an empty library (no title at all) keeps the old one (a drive pulled for a
 * moment must not empty the screen) unless the copy's end plan accepts it (accept_empty). true: keep the old. */
static inline bool copy_lib_keep_old(int n_titles, bool accept_empty, unsigned ctl)
{
	return n_titles <= 0 && (!accept_empty || (ctl & COPY_CTL_EMPTY_NEVER));
}

/* The launcher's exit, in two parts around the open title's close: begin sends SIGTERM and gives the deadline
 * (now + budget_ms, the monotonic clock; 0: nothing running); finish reads the helper's lines until it ends or the
 * deadline passes, then SIGKILL; reaped either way. 0: nothing ran; 1: it ended by itself; 2: killed and reaped;
 * 3: killed, not reaped within COPY_KILL_WAIT_MS (it dies on its pending SIGKILL; PID 1 reaps the orphan). */
static inline uint64_t copy_shutdown_begin(struct copy_run *r, unsigned budget_ms)
{
	if (r->at != COPY_RUNNING)
		return 0;
	copy_cancel(r);
	return copy_now_ns() + (uint64_t)budget_ms * 1000000ull;
}
static inline int copy_shutdown_finish(struct copy_run *r, uint64_t deadline, unsigned budget_ms)
{
	if (r->at != COPY_RUNNING)
		return r->at == COPY_ENDED && deadline ? 1 : 0;
	if (r->ctl & COPY_CTL_BUDGET_LATE)      /* the control: the budget counted from here, not from the SIGTERM */
		deadline = copy_now_ns() + (uint64_t)budget_ms * 1000000ull;
	for (;;) {
		if (copy_poll(r) & COPY_EV_END)
			return 1;
		if (copy_now_ns() >= deadline)
			break;
		usleep(5000);
	}
	if (!r->reaped && r->pid > 0) {
		r->killed = !(r->ctl & COPY_CTL_NO_KILL);
		if (r->killed)
			kill(r->pid, SIGKILL);
		/* a helper in an uninterruptible fsync / syncfs (ariel_copy.c's flush on a slow drive) takes SIGKILL only
		 * when the flush returns: waited for at most COPY_KILL_WAIT_MS, then left: it dies on its pending SIGKILL and PID 1 reaps the orphan */
		const uint64_t kill_end = copy_now_ns() + (uint64_t)COPY_KILL_WAIT_MS * 1000000ull;
		for (;;) {
			int ws = 0;
			const pid_t w = waitpid(r->pid, &ws, WNOHANG);
			if (w == r->pid || (w < 0 && errno == ECHILD)) {
				r->reaped = true;
				r->wstatus = w == r->pid ? ws : 0;
				r->stopped = false;
				break;
			}
			if (copy_now_ns() >= kill_end)
				return 3;
			usleep(5000);
		}
	}
	const unsigned saved = r->ctl;
	r->ctl &= ~(unsigned)COPY_CTL_NO_REAP;
	copy_poll(r);                   /* the pipe read out, the end set ("lost", signal 9) */
	r->ctl = saved;
	return 2;
}
static inline int copy_shutdown(struct copy_run *r, unsigned budget_ms)
{
	const uint64_t d = copy_shutdown_begin(r, budget_ms);
	return d ? copy_shutdown_finish(r, d, budget_ms) : 0;
}

/* ---- The pause while a title plays (sdk/PROPOSAL-title-copy.md 3A; DESIGN.md "Storage", Progress: "Paused while
 * playing", Home's chip "Paused"; ariel_copy.c's header: "SIGSTOP and SIGCONT pause and resume it") ----
 * The disk is the title's while it runs: the helper is stopped before the title's process exists (launcher.c
 * title_start, just before title_spawn: after every check that can fail with no child, so those failures leave no stop
 * behind, and before the title's first read of its folder) and resumed when the title ends, whatever the path (it
 * exits, Close title, another title chosen on Home, the launcher stopping: all end in launcher.c title_finish), or when
 * its spawn failed. A title kept open behind Home still runs (its process, its memory, its reads when it is brought
 * back): the helper stays stopped until that title is closed (home.html: st.open, the open title, pauses the copy, on
 * Home too). A run started while a title is open (an answer given on Home with a title kept open) is stopped at once.
 * The start's sweep is a run like the others: stopped too (it removes folders: the disk's work). A helper told to end
 * (a cancel, a refused protocol, the launcher's exit: term) is never stopped and a stopped one is resumed by
 * copy_cancel itself: it runs to its end (its staging folder removed), so a cancel is never left waiting for a title.
 * While stopped the helper writes nothing: copy_poll reads nothing and waitpid(WNOHANG) reports nothing (no WUNTRACED);
 * nothing in the launcher takes the silence for a hang (there is no timeout on the helper's lines), and the lines it
 * writes after SIGCONT are read as before. A SIGSTOP lands when the helper's current system call returns (a write of a
 * chunk, a fsync or syncfs in progress): that one call ends beside the title's start; nothing new begins. */
enum copy_pause_ev {
	COPY_PEV_SPAWN,                 /* a title is about to be spawned (launcher.c title_start, before title_spawn) */
	COPY_PEV_SPAWN_FAILED,          /* that spawn failed: no title runs */
	COPY_PEV_END,                   /* the title ended, by any path (launcher.c title_finish) */
	COPY_PEV_HOME,                  /* Home with the title kept open behind it (launcher.c title_run_open's 2) */
	COPY_PEV_RUN_START,             /* a run started (an answer, the start's sweep); title_open: a title is open now */
	COPY_PEV_N
};
enum copy_pause_do { COPY_PAUSE_NONE, COPY_PAUSE_STOP, COPY_PAUSE_CONT };
static const char *const copy_pause_word[] = { "nothing", "SIGSTOP", "SIGCONT" };

/* What the helper gets at event ev: SIGSTOP when a title runs (or is about to) and the helper runs; SIGCONT when no title
 * runs and the helper is stopped; nothing otherwise, and nothing ever to a helper not running or already reaped (its
 * pid may be another process's by then). title_open is read for COPY_PEV_RUN_START only. pctl: COPY_PCTL_* (0). */
static inline enum copy_pause_do copy_pause_plan(const struct copy_run *r, enum copy_pause_ev ev, bool title_open,
                                                 unsigned pctl)
{
	const bool live = r->at == COPY_RUNNING && !r->reaped && r->pid > 0;
	if (!live && !(pctl & COPY_PCTL_ANY_PID))
		return COPY_PAUSE_NONE;
	bool open;
	if (ev == COPY_PEV_SPAWN)
		open = true;
	else if (ev == COPY_PEV_SPAWN_FAILED || ev == COPY_PEV_END)
		open = false;
	else if (ev == COPY_PEV_HOME)
		open = !(pctl & COPY_PCTL_HOME_RESUMES);        /* 3A: the title kept open still runs */
	else
		open = title_open;
	const bool want = open && !r->term;     /* a helper told to end runs to its end */
	if (want && !r->stopped)
		return (pctl & COPY_PCTL_NEVER_STOP) ? COPY_PAUSE_NONE : COPY_PAUSE_STOP;
	if (!want && r->stopped)
		return (pctl & COPY_PCTL_NEVER_CONT) ? COPY_PAUSE_NONE : COPY_PAUSE_CONT;
	return COPY_PAUSE_NONE;
}

/* The plan applied (r->pctl its controls): the signal sent and stopped kept with it. Returns what was sent. */
static inline enum copy_pause_do copy_pause(struct copy_run *r, enum copy_pause_ev ev, bool title_open)
{
	const enum copy_pause_do d = copy_pause_plan(r, ev, title_open, r->pctl);
	if (d == COPY_PAUSE_NONE || r->pid <= 0)
		return COPY_PAUSE_NONE;
	if (kill(r->pid, d == COPY_PAUSE_STOP ? SIGSTOP : SIGCONT))
		return COPY_PAUSE_NONE;
	r->stopped = d == COPY_PAUSE_STOP;
	return d;
}

/* Play of a title whose folder is going (the author, 2026-12-01): while the run is a delete of that title, or a move of
 * it that has reached its "state deleting" (copy_removing; ariel_copy.c delete_title: the folder renamed to ".copy-<token>.del" first,
 * so the folder the library points to is gone), Play starts nothing and shows "<title> is being deleted" (the toast).
 * A copy, and a move before "deleting", leave the source untouched (and stopped while the title plays): it plays.
 * run_dir is the folder the run works on (launcher.c g_copy_dir), title_dir the one Play would start. true: refused,
 * the toast's line in out. pctl: COPY_PCTL_PLAY_ANY (the test's control: never refused), 0 in the launcher. */
static inline bool copy_play_refused(const struct copy_run *r, const char *run_dir, const char *title_dir, const char *title,
                                     char *out, size_t n, unsigned pctl)
{
	out[0] = 0;
	if ((pctl & COPY_PCTL_PLAY_ANY) || r->at != COPY_RUNNING || !run_dir || !title_dir || strcmp(run_dir, title_dir))
		return false;
	if (!copy_removing(r))
		return false;
	snprintf(out, n, "%.120s is being deleted", title && title[0] ? title : "This title");
	return true;
}

/* The run as the screen says it: paused while a title plays. */
static inline bool copy_paused(const struct copy_run *r)
{
	return r->at == COPY_RUNNING && r->stopped;
}

#endif /* ARIEL_LAUNCHER_COPY_RUN_H */
