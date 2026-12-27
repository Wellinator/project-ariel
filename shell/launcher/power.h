/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Restart and Power off from the launcher (shell/README.md, "Power: restart and power off";
 * DESIGN.md, "Power"). Header-only: used by launcher/home.h (the button, the menu), launcher.c (the action) and
 * shell/power_test.
 *
 * Three parts, none of which draws:
 *
 *   the rules   the menu under the bar's power button: closed; the menu (Restart, Power off; Restart focused);
 *               the question of one of them, the safe answer focused, so a blind second press never acts; sent
 *               (the signal went: nothing answers any more, the system is stopping). power_nav() takes one input
 *               and says what happened; POWER_EV_ACT is the launcher's cue to call power_do().
 *   the guard   power_guard(): is PID 1 ArielOS's own init? Only then may it be signalled. Two facts, both needed:
 *               the image's version file exists (/etc/arielos-version, os/br2-external/board/arielos/
 *               rootfs-overlay, read by os/init/init.c) and /proc/1/exe names /init (the image's PID 1 is the C
 *               program at /init, sdk/PROPOSAL-boot-to-launcher.md 1A; proc(5): /proc/pid/exe is a symbolic link
 *               to the executed command's path). On any other system (Bazzite: PID 1 is systemd, where SIGTERM
 *               means re-execute and the signals' meanings are not ours) nothing is ever sent. A link that cannot
 *               be read (not root) refuses too: closed by default.
 *   the action  power_do(): the contract of ArielOS's PID 1 (sdk/PROPOSAL-boot-to-launcher.md point 5,
 *               os/init/init.c header item 5 and its loop: SIGTERM is the reboot, SIGUSR2 the power off; PID 1
 *               stops the launcher first, which ends its title, then unmounts). It checks the guard itself at
 *               the moment of sending: no caller's remembered answer is trusted.
 *
 * Not known on the board yet (no board run in this step): that /proc/1/exe reads exactly "/init" on the running
 * image. The launcher logs what it read at start ("[power] ..."), so the first boot of an image with this shows
 * it; if it reads otherwise the rows stay off and nothing is sent.
 */
#ifndef ARIEL_LAUNCHER_POWER_H
#define ARIEL_LAUNCHER_POWER_H

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

enum power_at { POWER_CLOSED, POWER_MENU, POWER_ASK, POWER_SENT };
enum power_act { POWER_RESTART, POWER_OFF, POWER_NACTS };
enum power_ev { POWER_EV_NONE, POWER_EV_MOVED, POWER_EV_ACT };

/* at: where the menu is; sel: the menu's focused item (an enum power_act), or the question's focused row (0 the
 * safe answer, 1 the action); act: the action asked about, and the one sent. */
struct power {
	enum power_at at;
	unsigned sel;
	unsigned act;
};

/* The words (DESIGN.md "Power"). */
static const char *const power_label[POWER_NACTS] = { "Restart", "Power off" };
static const char *const power_sent[POWER_NACTS] = { "Restarting...", "Turning off..." };
#define POWER_ASK_ROWS      2
#define POWER_SAFE          "Cancel"                /* the safe answer, nothing open */
#define POWER_SAFE_OPEN     "Keep the title"        /* with a title open behind Home (U7d's words) */
#define POWER_HELD          "Installing an update"  /* the same while the system is installed (update_run.h upd_holds) */
#define POWER_UNNAMED       "the open game"         /* an open title that left the library: its name is not at hand */
#define POWER_NOT_HERE      "Not on this system"    /* an item's value when PID 1 is not ArielOS's init */
/* what Restart cannot promise: the image writes no EFI variable, so the firmware's own boot order picks the system
 * that starts (on the author's board the NVMe's Bazzite comes before the pendrive, os/README/boot-system.md "Updating the
 * system") */
#define POWER_RESTART_NOTE  "The firmware decides which system starts next."

/* The question of action a; open: the name of the title open behind Home (NULL or "": none), which the shutdown
 * closes first. */
static inline void power_question(unsigned a, const char *open, char *out, size_t n)
{
	const bool t = open && open[0];
	if (a == POWER_RESTART && t)
		snprintf(out, n, "Close %s and restart? %s", open, POWER_RESTART_NOTE);
	else if (a == POWER_RESTART)
		snprintf(out, n, "Restart the console? %s", POWER_RESTART_NOTE);
	else if (t)
		snprintf(out, n, "Close %s and turn the console off?", open);
	else
		snprintf(out, n, "Turn the console off?");
}

/* shell/power_test's controls: each breaks one rule, and the test must see it. 0: none. */
enum power_ctl {
	POWER_CTL_NONE,
	POWER_CTL_NO_ASK,       /* ok on the menu acts at once */
	POWER_CTL_ASK_ON_ACT,   /* the question opens with the action focused */
	POWER_CTL_OFF_RUNS,     /* the menu asks though the system cannot be signalled */
	POWER_CTL_NO_GUARD,     /* power_do() signals PID 1 whatever it is */
	POWER_CTL_SWAPPED,      /* the two signals exchanged */
};
static int power_ctl;

/* Select on the bar's power button: the menu, Restart focused. */
static inline void power_open(struct power *p)
{
	p->at = POWER_MENU;
	p->sel = POWER_RESTART;
	p->act = POWER_RESTART;
}

/* One input on the menu: up / down (dy), back or ok, one at a time in that order. can: the system can be signalled
 * (power_guard); when it cannot, the items are off: nothing moves and nothing asks, back closes. Returns
 * POWER_EV_MOVED when the state changed, POWER_EV_ACT when the question's action row was chosen: p->act is the action
 * and the menu is at POWER_SENT, where no input answers. */
static inline enum power_ev power_nav(struct power *p, bool can, int dy, bool back, bool ok)
{
	if (power_ctl == POWER_CTL_OFF_RUNS)
		can = true;
	switch (p->at) {
	case POWER_MENU:
		if (back) {
			p->at = POWER_CLOSED;
			return POWER_EV_MOVED;
		}
		if (!can)
			return POWER_EV_NONE;
		if (ok) {
			p->act = p->sel < POWER_NACTS ? p->sel : POWER_RESTART;
			if (power_ctl == POWER_CTL_NO_ASK) {
				p->at = POWER_SENT;
				return POWER_EV_ACT;
			}
			p->at = POWER_ASK;
			p->sel = power_ctl == POWER_CTL_ASK_ON_ACT ? 1 : 0;
			return POWER_EV_MOVED;
		}
		if (dy) {
			const unsigned n = dy < 0 ? (p->sel ? p->sel - 1 : 0) : (p->sel + 1 < POWER_NACTS ? p->sel + 1 : p->sel);
			if (n == p->sel)
				return POWER_EV_NONE;
			p->sel = n;
			return POWER_EV_MOVED;
		}
		return POWER_EV_NONE;
	case POWER_ASK:
		if (back) {                     /* back to the menu, on the item asked about */
			p->at = POWER_MENU;
			p->sel = p->act;
			return POWER_EV_MOVED;
		}
		if (ok) {
			if (p->sel != 1 || !can) {      /* the safe answer: the menu closes, nothing sent */
				p->at = POWER_CLOSED;
				return POWER_EV_MOVED;
			}
			p->at = POWER_SENT;
			return POWER_EV_ACT;
		}
		if (dy) {
			const unsigned n = dy < 0 ? 0 : 1;
			if (n == p->sel)
				return POWER_EV_NONE;
			p->sel = n;
			return POWER_EV_MOVED;
		}
		return POWER_EV_NONE;
	default:
		return POWER_EV_NONE;
	}
}

/* ---- the guard and the action ---- */

#define POWER_VERSION_PATH  "/etc/arielos-version"
#define POWER_INIT_LINK     "/proc/1/exe"
#define POWER_INIT_EXE      "/init"

/* The system as power_do() sees it: the two paths of the guard and the call that signals (kill(2)); the launcher
 * passes power_sys_real, the test its own files and a recorder. */
struct power_sys {
	const char *version;            /* the image's version file */
	const char *init_link;          /* the link to PID 1's executable */
	int (*kill)(pid_t, int);
};
static const struct power_sys power_sys_real = { POWER_VERSION_PATH, POWER_INIT_LINK, kill };

/* Is PID 1 ArielOS's init? why (may be NULL): one line saying what was read, for the log. */
static inline bool power_guard(const struct power_sys *s, char *why, size_t n)
{
	char exe[128];
	if (access(s->version, F_OK)) {
		if (why)
			snprintf(why, n, "no %s: not an ArielOS image", s->version);
		return false;
	}
	const ssize_t len = readlink(s->init_link, exe, sizeof exe - 1);
	if (len <= 0) {
		if (why)
			snprintf(why, n, "%s cannot be read (not root?)", s->init_link);
		return false;
	}
	exe[len] = 0;
	const bool ok = !strcmp(exe, POWER_INIT_EXE);
	if (why)
		snprintf(why, n, "%s is there and %s -> %s%s", s->version, s->init_link, exe,
		         ok ? "" : ", not " POWER_INIT_EXE);
	return ok;
}

#define POWER_DO_HELD (-3)      /* the launcher's own answer in power_do's place: an update is written (update_run.h upd_holds) */

/* Sends action a to PID 1: SIGTERM restarts, SIGUSR2 powers off. Returns 0 sent, -1 refused by the guard (nothing
 * sent), -2 the signal failed (errno says why). */
static inline int power_do(const struct power_sys *s, unsigned a)
{
	if (a >= POWER_NACTS)
		return -1;
	if (!power_guard(s, NULL, 0) && power_ctl != POWER_CTL_NO_GUARD)
		return -1;
	const bool off = (a == POWER_OFF) != (power_ctl == POWER_CTL_SWAPPED);
	return s->kill(1, off ? SIGUSR2 : SIGTERM) ? -2 : 0;
}

#endif /* ARIEL_LAUNCHER_POWER_H */
