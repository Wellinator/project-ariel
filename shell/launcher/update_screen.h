/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System > System Software: the system update's page, in the rows' place (DESIGN/screens.md
 * "Settings, System Software"; the author approved the screens on 2026-12-27). The words and the rules; the state is
 * launcher/update_run.h's (struct upd_run, read only here), the drawing launcher/update_draw.h's (included by home.h).
 * Checked by shell/update_screen_test.
 *
 * The page's first row is what can be done now (upp_rows), then "Check for Updates at Start" and the installed version;
 * once installed, Restart Now and Later alone. The panel says the state (upp_panel). "Install Update" asks first, in the
 * rows' place, "Not Now" focused; so does Try Again after an install that failed. Navigation only changes struct upp_ui (a copy of the state, home.h ui_neighbours, is
 * safe): what the update does is NAV_UPDATE with ui.act, done by the launcher.
 *
 * The first row changes under the focus when an operation ends, so a confirm meant for the old one ("Cancel") could start
 * the new one ("Restart Now"): for UPP_SETTLE_NS after such a change the launcher keeps ui.wait and the row does nothing.
 */
#ifndef ARIEL_LAUNCHER_UPDATE_SCREEN_H
#define ARIEL_LAUNCHER_UPDATE_SCREEN_H

#include "power.h"
#include "update_run.h"

#define UPP_SETTLE_NS   500000000ull    /* a choice: no source, no measurement */

#define UPP_LABEL       "System Software"
#define UPP_NOTE        "The console's version, and its updates."
#define UPP_AVAILABLE   "Update available"
#define UPP_READY       "Ready to install"
#define UPP_RESTART     "Restart to finish"
#define UPP_NOT_NOW     "Not Now"
#define UPP_INSTALL     "Install"
#define UPP_STILL       "The installation may still be going on. Do not turn the console off yet."
#define UPP_STILL_ELSE  "An installation may still be going on. Do not turn the console off yet."
#define UPP_PLAY        "The system is being updated. %.90s can start when it ends"

enum upp_act { UPP_NONE, UPP_CHECK, UPP_DOWNLOAD, UPP_CANCEL, UPP_ASK, UPP_START, UPP_RETRY, UPP_RESTART_NOW, UPP_LATER,
               UPP_SET, UPP_VERSION, UPP_DISMISS };
struct upp_ui {
	bool open, ask;                 /* the page; its install question */
	unsigned sel;                   /* the focused row (the question's: 0 Not Now, 1 Install) */
	bool wait;                      /* the first row just changed by itself: a confirm on it does nothing (the owner's) */
	enum upp_act act;               /* what NAV_UPDATE asks the owner for */
	enum upd_fail refused;          /* why the last act started nothing (upd_start); UPD_F_NONE: it did */
};

/* The tests' controls (shell/update_screen_test), 0 in the launcher: a code defect each */
enum {
	UPP_CTL_NO_ASK     = 1u << 0,   /* Install Update installs at once */
	UPP_CTL_ASK_ON_YES = 1u << 1,   /* the question opens with Install focused */
	UPP_CTL_CUT        = 1u << 2,   /* Cancel offered while the install writes */
	UPP_CTL_NO_WAIT    = 1u << 3,   /* the first row answers right after it changed */
	UPP_CTL_ALWAYS_TRY = 1u << 4,   /* Try Again after a failure that trying again does not change */
	UPP_CTL_KEEP_FAIL  = 1u << 5,   /* going back leaves the failure */
	UPP_CTL_OVER_TITLE = 1u << 6,   /* the install asked for with a title open */
	UPP_CTL_LOUD_AUTO  = 1u << 7,   /* the check at start shown as the user's */
	UPP_CTL_NO_BAR     = 1u << 8,   /* the panel without its bar */
	UPP_CTL_WIDE       = 1u << 10,  /* the panel's text wrapped 40 px wider than its column */
	UPP_CTL_RETRY_AT_ONCE = 1u << 11,       /* an install that failed tried again without the question */
	UPP_CTL_STILL      = 1u << 13,  /* an install whose program died said to go on after it ended */
	UPP_CTL_LISTED_ONLY = 1u << 12,         /* home.h ui_title_open: a title that left the library not seen as open */
	UPP_CTL_NO_QUESTION = 1u << 9,  /* Restart Now with a title open restarts without asking */
	UPP_CTL_POWER_FREE = 1u << 14,  /* home.h ui_power_rule: Restart and Power off while the drive is written */
	UPP_CTL_UNNAMED    = 1u << 15,  /* home.h ui_open_name: a title that left the library not named in Power's question */
};
static unsigned upp_ctl;

/* The state as the page shows it: the check at start is quiet until the user asks (upd_start then takes it over) */
static inline enum upd_at upp_at(const struct upd_run *r)
{
	return r->at == UPD_CHECKING && r->quiet && !(upp_ctl & UPP_CTL_LOUD_AUTO) ? UPD_IDLE : r->at;
}

/* The page's next step is an install: a file that is ready, or an install that failed and can be tried again. It asks first,
 * and does nothing with a title open */
static inline bool upp_installs(const struct upd_run *r)
{
	return r->at == UPD_DOWNLOADED || (upd_retry(r) == UPD_OP_INSTALL && !(upp_ctl & UPP_CTL_RETRY_AT_ONCE));
}

static inline void upp_mb(unsigned long long b, char *out, size_t n) { snprintf(out, n, "%.1f MB", (double)b / 1e6); }

/* The version alone: launcher/about.h's "<version> (<commit>)" without the commit ("" not known) */
static inline void upp_version(const char *v, char *out, size_t n)
{
	const char *e = v ? strstr(v, " (") : NULL;
	if (!v || !v[0])
		snprintf(out, n, "Not known");
	else
		snprintf(out, n, "ArielOS %.*s", e ? (int)(e - v) : 60, v);
}

/* off: the row says something and does nothing (dim) */
struct upp_row { char label[32], value[96]; enum upp_act act; bool off; };
#define UPP_ROWS 3
static inline void upp_row_set(struct upp_row *w, const char *label, const char *value, enum upp_act act, bool off)
{
	snprintf(w->label, sizeof w->label, "%s", label);
	snprintf(w->value, sizeof w->value, "%s", value);
	w->act = act;
	w->off = off;
}

/* The page's rows. on: the setting's value; version: this system's; can: the console can be restarted (power_guard) */
static inline unsigned upp_rows(const struct upd_run *r, unsigned on, const char *version, bool can, struct upp_row w[UPP_ROWS])
{
	char v[96] = "";
	const bool stopping = upd_going(r) && r->run.term;
	switch (upp_at(r)) {
	case UPD_CHECKING:
		upp_row_set(&w[0], "Cancel", stopping ? "Stopping..." : "Checking...", UPP_CANCEL, stopping);
		break;
	case UPD_AVAILABLE:
		if (r->bytes)
			upp_mb(r->bytes, v, sizeof v);
		upp_row_set(&w[0], "Download Update", v, UPP_DOWNLOAD, false);
		break;
	case UPD_DOWNLOADING:
		snprintf(v, sizeof v, "%u%%", upd_percent(r));
		upp_row_set(&w[0], "Cancel Download", stopping ? "Stopping..." : v, UPP_CANCEL, stopping);
		break;
	case UPD_DOWNLOADED:
		upp_row_set(&w[0], "Install Update", "", UPP_ASK, false);
		break;
	case UPD_INSTALLING:
		if (r->writing && !(upp_ctl & UPP_CTL_CUT))
			upp_row_set(&w[0], "Installing...", "", UPP_NONE, true);
		else
			upp_row_set(&w[0], "Cancel", stopping ? "Stopping..." : "Preparing...", UPP_CANCEL, stopping);
		break;
	case UPD_INSTALLED:
		upp_row_set(&w[0], "Restart Now", can ? "" : POWER_NOT_HERE, UPP_RESTART_NOW, !can);
		upp_row_set(&w[1], "Later", "", UPP_LATER, false);
		return 2;
	case UPD_FAILED:
		if (upd_retry(r) != UPD_OP_NONE || (upp_ctl & UPP_CTL_ALWAYS_TRY)) {
			upp_row_set(&w[0], "Try Again", "", upp_installs(r) ? UPP_ASK : UPP_RETRY, false);
			break;
		}
		/* fall through */
	default:
		upp_row_set(&w[0], "Check for Updates", "", UPP_CHECK, false);
	}
	uset_text(&upd_set_def, on, v, sizeof v);
	upp_row_set(&w[1], upd_set_def.label, v, UPP_SET, false);
	upp_version(version, v, sizeof v);
	upp_row_set(&w[2], "Installed version", v, UPP_VERSION, false);
	return 3;
}

/* What confirm does on row w (the hint and the rules): nothing on an off row, on the version, and on an install with a
 * title open (the panel says to close it) */
static inline bool upp_can(const struct upp_row *w, bool title_open)
{
	return !w->off && w->act != UPP_NONE && w->act != UPP_VERSION &&
	       !(w->act == UPP_ASK && title_open && !(upp_ctl & UPP_CTL_OVER_TITLE));
}

/* The value of System's row "System Software" ("": the version alone) */
static inline void upp_row_value(const struct upd_run *r, char *out, size_t n)
{
	out[0] = 0;
	switch (r ? r->at : UPD_IDLE) {
	case UPD_AVAILABLE:   snprintf(out, n, UPP_AVAILABLE); break;
	case UPD_DOWNLOADING: snprintf(out, n, "Downloading %u%%", upd_percent(r)); break;
	case UPD_DOWNLOADED:  snprintf(out, n, UPP_READY); break;
	case UPD_INSTALLING:  snprintf(out, n, "Installing..."); break;
	case UPD_INSTALLED:   snprintf(out, n, UPP_RESTART); break;
	default: break;
	}
}

/* The panel: the head, the bar (none, a share, or a segment that moves: no figure exists), the facts, the paragraphs */
#define UPP_BAR_NONE  -1
#define UPP_BAR_MOVES -2
#define UPP_PARAS     4
struct upp_panel {
	char head[96];
	int bar;                        /* UPP_BAR_*, or 0 to 100 */
	unsigned nfact, npar;
	char fact[2][2][64];
	struct { char text[320]; bool ink; } par[UPP_PARAS];
};
static inline void upp_par(struct upp_panel *p, bool ink, const char *text)
{
	if (p->npar < UPP_PARAS && text[0]) {
		snprintf(p->par[p->npar].text, sizeof p->par[0].text, "%s", text);
		p->par[p->npar++].ink = ink;
	}
}
static inline void upp_fact(struct upp_panel *p, const char *k, const char *v)
{
	snprintf(p->fact[p->nfact][0], sizeof p->fact[0][0], "%s", k);
	snprintf(p->fact[p->nfact++][1], sizeof p->fact[0][0], "%.63s", v);
}

/* System's row: the installed version, and the other one when there is one */
static inline void upp_row_panel(const struct upd_run *r, const char *version, struct upp_panel *p)
{
	char v[96];
	memset(p, 0, sizeof *p);
	p->bar = UPP_BAR_NONE;
	snprintf(p->head, sizeof p->head, UPP_LABEL);
	upp_par(p, false, UPP_NOTE);
	upp_version(version, v, sizeof v);
	upp_fact(p, "Installed", v);
	if (r->version[0] && (r->at == UPD_AVAILABLE || (r->at >= UPD_DOWNLOADING && r->at <= UPD_INSTALLED))) {
		snprintf(v, sizeof v, "ArielOS %s", r->version);
		upp_fact(p, r->at == UPD_INSTALLED ? "After restart" : "Available", v);
	}
}

static inline const char *upp_fail_head(const struct upd_run *r)
{
	if (r->fail == UPD_F_LOST_INSTALL)
		return "The result is not known";
	if (r->fail == UPD_F_MIN_VERSION || r->fail == UPD_F_DATA_VERSION)
		return "This update cannot be installed here";
	return r->fail_op == UPD_OP_CHECK ? "The check did not finish" : r->fail_op == UPD_OP_DOWNLOAD
	       ? "The download did not finish" : "The update was not installed";
}

/* The page's panel for its focused row (act) or its question */
static inline void upp_panel(const struct upd_run *r, const struct upp_ui *u, enum upp_act act, const char *version,
                             bool title_open, struct upp_panel *p)
{
	char name[48] = "the new version", a[32], b[32], line[320];
	const enum upd_at at = upp_at(r);
	/* update_run.h r->lost: ariel-update may still write, whatever was done since; gone once it ended */
	const bool still = r->lost || ((upp_ctl & UPP_CTL_STILL) && r->fail == UPD_F_LOST_INSTALL);
	memset(p, 0, sizeof *p);
	p->bar = UPP_BAR_NONE;
	if (r->version[0])
		snprintf(name, sizeof name, "ArielOS %s", r->version);
	if (u->ask) {
		snprintf(p->head, sizeof p->head, "Do not turn the console off");
		upp_par(p, false, "Turning it off during the installation can stop the update from being finished.");
		upp_par(p, false, "Games cannot be opened until it ends. Your games and saves are not changed.");
		return;
	}
	if (act == UPP_SET) {
		snprintf(p->head, sizeof p->head, "%s", upd_set_def.label);
		upp_par(p, false, "The console looks for a new version once each time it starts, and tells you when there is one.");
		upp_par(p, false, "Nothing is downloaded or installed by itself.");
		return;
	}
	if (act == UPP_VERSION) {
		snprintf(p->head, sizeof p->head, "Installed version");
		upp_par(p, false, "The system this console runs now.");
		return;
	}
	switch (at) {
	case UPD_IDLE:
		if (version && version[0])
			upp_version(version, p->head, sizeof p->head);
		else
			snprintf(p->head, sizeof p->head, "Updates");
		upp_par(p, false, "Select Check for Updates to look for a new version.");
		break;
	case UPD_CHECKING:
		snprintf(p->head, sizeof p->head, "Checking for updates");
		upp_par(p, false, "Asking the update server for the newest version.");
		break;
	case UPD_UP_TO_DATE:
		upp_version(version, a, sizeof a);
		snprintf(p->head, sizeof p->head, "Up to date");
		snprintf(line, sizeof line, "%s%sThere is no newer version.", version && version[0] ? a : "",
		         version && version[0] ? " is installed. " : "");
		upp_par(p, false, line);
		break;
	case UPD_AVAILABLE:
		snprintf(p->head, sizeof p->head, "%s is available", name);
		upp_par(p, false, "You can keep using the console while it downloads. Nothing is installed before you confirm.");
		break;
	case UPD_DOWNLOADING:
		snprintf(p->head, sizeof p->head, "Downloading %s", name);
		p->bar = (int)upd_percent(r);
		if (r->bytes) {
			upp_mb(r->done, a, sizeof a);
			a[strlen(a) - 3] = 0;           /* "13.8 of 30.1 MB" */
			upp_mb(r->bytes, b, sizeof b);
			snprintf(line, sizeof line, "%s of %s", a, b);
			upp_fact(p, "Downloaded", line);
		}
		upp_par(p, false, "You can leave this page. The download goes on.");
		break;
	case UPD_DOWNLOADED:
		snprintf(p->head, sizeof p->head, "%s is ready to install", name);
		if (title_open)                         /* first: what the user has to do */
			upp_par(p, true, upd_fail_text(r, UPD_F_TITLE_OPEN, line, sizeof line));
		else
			upp_par(p, false, "The download is complete and was checked.");
		upp_par(p, false, "It is kept until the console restarts or is turned off. After that, it must be downloaded again.");
		break;
	case UPD_INSTALLING:
		snprintf(p->head, sizeof p->head, "Installing %s", name);
		p->bar = UPP_BAR_MOVES;
		upp_par(p, true, "Do not turn the console off.");
		upp_par(p, false, "Games, Restart and Power off are not available until it ends.");
		break;
	case UPD_INSTALLED:
		snprintf(p->head, sizeof p->head, "%s is installed", name);
		upp_par(p, false, "It starts the next time the console restarts.");
		if (title_open)
			upp_par(p, true, "Restarting closes the open game.");
		upp_par(p, false, "If the new version does not start, the console goes back to this one by itself.");
		break;
	case UPD_FAILED:
		snprintf(p->head, sizeof p->head, "%s", upp_fail_head(r));
		upp_par(p, false, upd_fail_text(r, r->fail, line, sizeof line));
		if (still)
			upp_par(p, true, r->fail == UPD_F_LOST_INSTALL ? UPP_STILL : UPP_STILL_ELSE);
		if (r->detail[0]) {
			snprintf(line, sizeof line, "Details: %s", r->detail);
			upp_par(p, false, line);
		}
		break;
	}
	if (still && at != UPD_FAILED && at != UPD_INSTALLING)          /* the failure was closed, or a check was made */
		upp_par(p, true, UPP_STILL_ELSE);
	if (title_open && at == UPD_FAILED && upp_installs(r))
		upp_par(p, true, upd_fail_text(r, UPD_F_TITLE_OPEN, line, sizeof line));
	else if (u->refused != UPD_F_NONE && u->refused != UPD_F_TITLE_OPEN)
		upp_par(p, true, upd_fail_text(r, u->refused, line, sizeof line));
	if (upp_ctl & UPP_CTL_NO_BAR)
		p->bar = UPP_BAR_NONE;
}

static inline void upp_open(struct upp_ui *u)
{
	const bool wait = u->wait;
	memset(u, 0, sizeof *u);
	u->open = true;
	u->wait = wait;
}

/* The question stands only on what it asked about: the state moved on, or a title was opened: it closes */
static inline bool upp_ask_stands(const struct upd_run *r, bool title_open)
{
	return upp_installs(r) && (!title_open || (upp_ctl & UPP_CTL_OVER_TITLE));
}

/* One input on the open page. UPP_EV_ACT: u->act is asked of the owner; UPP_EV_RESTART: Restart Now (the caller has the
 * power question's rules) */
enum upp_ev { UPP_EV_NONE, UPP_EV_MOVED, UPP_EV_ACT, UPP_EV_RESTART };
static inline enum upp_ev upp_nav(struct upp_ui *u, const struct upd_run *r, bool title_open, bool can, int dx, int dy,
                                  bool back, bool ok)
{
	struct upp_row w[UPP_ROWS];
	if (u->ask && !upp_ask_stands(r, title_open)) {
		u->ask = false;
		u->sel = 0;
		return UPP_EV_MOVED;            /* this input was for the question */
	}
	const unsigned n = u->ask ? 2 : upp_rows(r, UPD_ON, "", can, w);
	if (u->sel >= n)
		u->sel = n - 1;
	if (back || (dx < 0 && !u->ask)) {
		if (u->ask) {
			u->ask = false;
			u->sel = 0;
			return UPP_EV_MOVED;
		}
		u->open = false;
		u->refused = UPD_F_NONE;
		if (r->at != UPD_FAILED || (upp_ctl & UPP_CTL_KEEP_FAIL))
			return UPP_EV_MOVED;
		u->act = UPP_DISMISS;
		return UPP_EV_ACT;
	}
	if (ok && u->ask) {
		const bool yes = u->sel == 1;
		u->ask = false;
		u->sel = 0;
		u->act = UPP_START;
		return yes ? UPP_EV_ACT : UPP_EV_MOVED;
	}
	if (ok) {
		const struct upp_row *f = &w[u->sel];
		if (!upp_can(f, title_open) || (!u->sel && u->wait && !(upp_ctl & UPP_CTL_NO_WAIT)))
			return UPP_EV_NONE;
		u->refused = UPD_F_NONE;
		if (f->act == UPP_LATER) {
			u->open = false;
			return UPP_EV_MOVED;
		}
		if (f->act == UPP_RESTART_NOW)
			return UPP_EV_RESTART;
		if (f->act == UPP_ASK && !(upp_ctl & UPP_CTL_NO_ASK)) {
			u->ask = true;
			u->sel = (upp_ctl & UPP_CTL_ASK_ON_YES) ? 1 : 0;
			return UPP_EV_MOVED;
		}
		u->act = f->act == UPP_ASK ? UPP_START : f->act;
		return UPP_EV_ACT;
	}
	const int to = (int)u->sel + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
	if (!dy || to < 0 || to >= (int)n)
		return UPP_EV_NONE;
	u->sel = (unsigned)to;
	return UPP_EV_MOVED;
}

#endif /* ARIEL_LAUNCHER_UPDATE_SCREEN_H */
