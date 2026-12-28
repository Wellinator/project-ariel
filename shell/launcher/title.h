/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title as a child process (sdk/PROPOSAL-title-launch.md,
 * points 3 and 4). The process side only, no DRM, so shell/title_test runs it on the CPU with
 * stand-in children and a scripted clock.
 *
 *   title_split()  the titles.conf command split on spaces, in place (no shell: the launcher
 *                  runs as root); title_argv() the same into a table made for it, with room for
 *                  the words the launcher adds. The words have no limit but the system's: execve
 *                  takes a quarter of the stack's limit in all (2 MiB with the usual 8 MiB) and
 *                  128 KiB in one word (execve(2)); past it the child ends with 127
 *   title_spawn()  fork + execv in its own process group; the display fd (the lease) is passed
 *                  inherited, its number in ARIEL_DISPLAY_FD (sdk/include/ariel/device.h); the
 *                  frame records' shared block (perf_fd) the same way, in ARIEL_PERF_FD
 *                  (system/libs/frame_ring.h), the dialog page (dialog_fd) in ARIEL_DIALOG_FD and
 *                  the file for what became of the title's Patches (option_fd) in ARIEL_OPTION_FD
 *   title_poll()   one step at time 'now' with Home held or not: reaps the child (waitpid,
 *                  non-blocking), sends SIGKILL kill_ns after SIGTERM if it is still alive, and
 *                  reads Home:
 *                    menu mode (r->menu, sdk/PROPOSAL-home-menu-over-title.md 2A): Home is
 *                    reported, never acted on. A press shorter than hold_ns is reported at its
 *                    release (TITLE_EV_HOME_PRESS: the release is what tells a press from a
 *                    hold, the PS5's two meanings of the button); held hold_ns it is reported
 *                    once at that moment (TITLE_EV_HOME_HOLD) and its release is silent. The
 *                    launcher hands both to the Home menu (launcher/home_menu.h)
 *                    legacy mode (menu false): Home held hold_ns closes the title as
 *                    title_close() does. The launcher's mode when the Home menu cannot be
 *                    drawn (no overlay plane, the probes), and title_test's control for the
 *                    menu mode
 *   title_close()  the user closes the title (the Home menu's Close title): on_end() first (the
 *                  launcher revokes the lease, the screen is the system's at once), then SIGTERM
 *                  to the group (ariel-run opens its gates first: loader/trap.c), then title_poll
 *                  sends SIGKILL kill_ns later
 *   title_end_of() why the title ended (sdk/PROPOSAL-title-end-notice.md): the end record the
 *                  child wrote to ARIEL_END_FD (ariel/title_end.h), else a code from the status
 *                  (AR-303 a signal, AR-304 a nonzero exit); 0 for a normal end or Home
 *
 * Point 4's 1.0 s and 2.0 s are choices, not measurements. In legacy mode a short Home does
 * nothing: the hold restarts at every press.
 */
#ifndef ARIEL_LAUNCHER_TITLE_H
#define ARIEL_LAUNCHER_TITLE_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string.h>

#include "ariel/device.h"       /* ARIEL_DISPLAY_FD_ENV */
#include "ariel/title_end.h"    /* ARIEL_END_FD_ENV, the codes and the record */

#define TITLE_HOME_HOLD_NS  1000000000ull
#define TITLE_KILL_AFTER_NS 2000000000ull
#define TITLE_PERF_FD_ENV   "ARIEL_PERF_FD"   /* = ARIEL_PERF_FD_ENV (system/libs/frame_ring.h) */
#define TITLE_DIALOG_FD_ENV "ARIEL_DIALOG_FD" /* = ARIEL_DIALOG_FD_ENV (system/libs/dialog_page.h) */
#define TITLE_OPTION_FD_ENV "ARIEL_OPTION_FD" /* = ARIEL_OPTION_FD_ENV (system/loader/option_file.h) */

enum title_state { TITLE_IDLE, TITLE_RUNNING, TITLE_ENDING, TITLE_DONE };
enum title_event { TITLE_EV_NONE, TITLE_EV_ENDING, TITLE_EV_KILLED, TITLE_EV_DONE,
                   TITLE_EV_HOME_PRESS, TITLE_EV_HOME_HOLD };   /* the last two: menu mode only */

struct title_run {
	pid_t pid;
	enum title_state state;
	bool menu;                      /* Home reported to the Home menu (2A); false: legacy hold-to-close */
	bool home_was, home_held;       /* Home down at the last poll; this press already reported as held */
	uint64_t home_since, term_ns;
	bool by_home, killed;           /* by_home: the user closed it (Home held, or Close title) */
	int status;                     /* waitpid's, valid in TITLE_DONE */
	void (*on_end)(void *arg);      /* before SIGTERM: the launcher revokes the lease */
	void *on_end_arg;
	void (*on_reaped)(void *arg);   /* after the reap (TITLE_DONE): the launcher puts the GPU clock back
	                                   (system/libs/gpu_clock.h, sdk/PROPOSAL-manual-gpu-clock.md 2A) */
	void *on_reaped_arg;
	uint64_t hold_ns, kill_ns;      /* TITLE_HOME_HOLD_NS, TITLE_KILL_AFTER_NS (tests change them) */
	bool ctl_no_kill, ctl_no_reap;  /* controls of title_test only */
	bool ctl_no_reaped;             /* control of title_test only: on_reaped not called */
	int end_fd;                     /* the end record's pipe, read end (-1: none) */
	int perf_fd;                    /* the frame records' memfd the child inherits (-1: none, the
	                                   variable unset in the child) */
	int dialog_fd;                  /* the dialog page's memfd the child inherits (-1: none, the
	                                   variable unset in the child) */
	int option_fd;                  /* the memfd for what became of its Patches (launcher/title_tune_look.h)
	                                   the child inherits (-1: none, the variable unset in the child) */
	char end_rec[ARIEL_END_RECORD_MAX + 1];  /* what the child wrote there, read at TITLE_DONE */
};

/* Splits in place on spaces. Returns argc, or -1 when empty or longer than max - 1 words. */
static inline int title_split(char *cmd, char **argv, int max)
{
	int n = 0;
	for (char *p = cmd; *p;) {
		while (*p == ' ')
			*p++ = 0;
		if (!*p)
			break;
		if (n >= max - 1)
			return -1;
		argv[n++] = p;
		while (*p && *p != ' ')
			p++;
	}
	argv[n] = NULL;
	return n ? n : -1;
}

/* The command's words in a table (the caller's to free) with room for extra more and the NULL.
 * NULL: an empty command, or out of memory. */
static inline char **title_argv(char *cmd, size_t extra, int *argc)
{
	const size_t max = strlen(cmd) / 2 + 2;         /* a word and its space, the last word, the NULL */
	char **argv = malloc((max + extra) * sizeof *argv);
	if (argv && (*argc = title_split(cmd, argv, (int)max)) < 0) {
		free(argv);
		argv = NULL;
	}
	return argv;
}

static inline void title_init(struct title_run *r)
{
	*r = (struct title_run){ .pid = -1, .state = TITLE_IDLE, .hold_ns = TITLE_HOME_HOLD_NS,
	                         .kill_ns = TITLE_KILL_AFTER_NS, .end_fd = -1,
	                         .perf_fd = -1, .dialog_fd = -1, .option_fd = -1 };
}

/* fork + execv. display_fd >= 0: inherited by the child (close-on-exec cleared there) and named
 * in ARIEL_DISPLAY_FD. The end record's pipe: its write end inherited the same way and named in
 * ARIEL_END_FD, its read end kept (non-blocking). r->perf_fd >= 0: inherited the same way and named
 * in ARIEL_PERF_FD (the "ARIEL_PERF_FD" of system/libs/frame_ring.h); else that variable unset.
 * r->dialog_fd the same way in ARIEL_DIALOG_FD (system/libs/dialog_page.h), r->option_fd in
 * ARIEL_OPTION_FD (system/loader/option_file.h). 0, or -1 if fork failed (an exec failure is
 * the child's exit 127). */
static inline int title_spawn(struct title_run *r, char *const argv[], int display_fd)
{
	int ep[2] = { -1, -1 };
	r->end_rec[0] = 0;
	if (pipe2(ep, O_CLOEXEC | O_NONBLOCK))  /* no record channel: the launcher still runs the title */
		ep[0] = ep[1] = -1;
	fflush(stdout);
	fflush(stderr);
	const pid_t pid = fork();
	if (pid < 0) {
		fprintf(stderr, "[error] fork: %d\n", errno);
		if (ep[0] >= 0) {
			close(ep[0]);
			close(ep[1]);
		}
		return -1;
	}
	if (!pid) {
		setpgid(0, 0);
		if (display_fd >= 0) {
			char v[16];
			snprintf(v, sizeof v, "%d", display_fd);
			if (fcntl(display_fd, F_SETFD, 0) || setenv(ARIEL_DISPLAY_FD_ENV, v, 1))
				_exit(126);
		} else {
			unsetenv(ARIEL_DISPLAY_FD_ENV);
		}
		if (ep[1] >= 0) {               /* blocking for the child: one short write */
			char v[16];
			snprintf(v, sizeof v, "%d", ep[1]);
			if (fcntl(ep[1], F_SETFD, 0) || fcntl(ep[1], F_SETFL, 0) || setenv(ARIEL_END_FD_ENV, v, 1))
				_exit(126);
		} else {
			unsetenv(ARIEL_END_FD_ENV);
		}
		if (r->perf_fd >= 0) {
			char v[16];
			snprintf(v, sizeof v, "%d", r->perf_fd);
			if (fcntl(r->perf_fd, F_SETFD, 0) || setenv(TITLE_PERF_FD_ENV, v, 1))
				_exit(126);
		} else {
			unsetenv(TITLE_PERF_FD_ENV);
		}
		if (r->dialog_fd >= 0) {
			char v[16];
			snprintf(v, sizeof v, "%d", r->dialog_fd);
			if (fcntl(r->dialog_fd, F_SETFD, 0) || setenv(TITLE_DIALOG_FD_ENV, v, 1))
				_exit(126);
		} else {
			unsetenv(TITLE_DIALOG_FD_ENV);
		}
		if (r->option_fd >= 0) {
			char v[16];
			snprintf(v, sizeof v, "%d", r->option_fd);
			if (fcntl(r->option_fd, F_SETFD, 0) || setenv(TITLE_OPTION_FD_ENV, v, 1))
				_exit(126);
		} else {
			unsetenv(TITLE_OPTION_FD_ENV);
		}
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		execv(argv[0], argv);
		fprintf(stderr, "[error] execv(%s): %d\n", argv[0], errno);
		_exit(127);
	}
	setpgid(pid, pid);              /* both sides, so the group exists before any signal */
	if (ep[1] >= 0)
		close(ep[1]);           /* the child's copy is the only writer */
	r->end_fd = ep[0];
	r->pid = pid;
	r->state = TITLE_RUNNING;
	r->home_was = r->home_held = r->by_home = r->killed = false;
	return 0;
}

/* The user closes a running title. TITLE_EV_ENDING, or TITLE_EV_NONE when it is not running. */
static inline enum title_event title_close(struct title_run *r, uint64_t now)
{
	if (r->state != TITLE_RUNNING)
		return TITLE_EV_NONE;
	if (r->on_end)
		r->on_end(r->on_end_arg);
	kill(-r->pid, SIGTERM);
	r->term_ns = now;
	r->by_home = true;
	r->state = TITLE_ENDING;
	return TITLE_EV_ENDING;
}

static inline enum title_event title_poll(struct title_run *r, uint64_t now, bool home)
{
	if (r->state != TITLE_RUNNING && r->state != TITLE_ENDING)
		return TITLE_EV_NONE;
	if (!r->ctl_no_reap) {
		int st;
		const pid_t w = waitpid(r->pid, &st, WNOHANG);
		if (w == r->pid) {
			r->status = st;
			r->state = TITLE_DONE;
			if (r->end_fd >= 0) {   /* the child is gone: what it wrote is in the pipe */
				size_t len = 0;
				ssize_t k;
				while (len < ARIEL_END_RECORD_MAX &&
				       (k = read(r->end_fd, r->end_rec + len, ARIEL_END_RECORD_MAX - len)) > 0)
					len += (size_t)k;
				r->end_rec[len] = 0;
				close(r->end_fd);
				r->end_fd = -1;
			}
			if (r->on_reaped && !r->ctl_no_reaped)
				r->on_reaped(r->on_reaped_arg);
			return TITLE_EV_DONE;
		}
	}
	if (r->state == TITLE_RUNNING) {
		if (!home) {
			const bool press = r->menu && r->home_was && !r->home_held;
			r->home_was = r->home_held = false;
			return press ? TITLE_EV_HOME_PRESS : TITLE_EV_NONE;
		}
		if (!r->home_was) {
			r->home_was = true;
			r->home_held = false;
			r->home_since = now;
		}
		if (now - r->home_since < r->hold_ns || r->home_held)
			return TITLE_EV_NONE;
		if (r->menu) {
			r->home_held = true;
			return TITLE_EV_HOME_HOLD;
		}
		return title_close(r, now);
	}
	if (!r->killed && !r->ctl_no_kill && now - r->term_ns >= r->kill_ns) {
		kill(-r->pid, SIGKILL);
		r->killed = true;
		return TITLE_EV_KILLED;
	}
	return TITLE_EV_NONE;
}

/* "exit N" or "signal N", from a TITLE_DONE status. */
static inline const char *title_result(const struct title_run *r, char *buf, size_t n)
{
	if (WIFEXITED(r->status))
		snprintf(buf, n, "exit %d", WEXITSTATUS(r->status));
	else if (WIFSIGNALED(r->status))
		snprintf(buf, n, "signal %d", WTERMSIG(r->status));
	else
		snprintf(buf, n, "status 0x%x", r->status);
	return buf;
}

/* Why a TITLE_DONE title ended, into e: its end record when it wrote one, else AR-303 for a
 * signal and AR-304 for a nonzero exit, with the status as the subject. Home held wins over
 * everything (the user closed it: no notice, as the PS5). Returns e->code, 0 for a normal end. */
static inline unsigned title_end_of(const struct title_run *r, struct ariel_end *e)
{
	memset(e, 0, sizeof *e);
	if (r->by_home)
		return 0;
	if (r->end_rec[0] && !ariel_end_parse(r->end_rec, e))
		return e->code;
	memset(e, 0, sizeof *e);
	char res[32];
	title_result(r, res, sizeof res);
	if (WIFSIGNALED(r->status))
		e->code = ARIEL_END_SIGNAL;
	else if (!WIFEXITED(r->status) || WEXITSTATUS(r->status))
		e->code = ARIEL_END_EXIT_STATUS;
	if (e->code) {
		snprintf(e->subject, sizeof e->subject, "%s", res);
		snprintf(e->detail, sizeof e->detail, "the title ended with %s and wrote no end record", res);
	}
	return e->code;
}

#endif /* ARIEL_LAUNCHER_TITLE_H */
