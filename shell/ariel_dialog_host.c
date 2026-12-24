/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - ariel-dialog-host: a development aid, not a console behaviour. It gives a title
 * run with no launcher (an agent's headless run on the board) the dialog page the launcher gives
 * every title (system/libs/dialog_page.h; sdk/PROPOSAL-ime-dialog-channel.md), and answers the
 * title's dialogs on it by the launcher's own rules (shell/launcher/dialog_host.h), as a player
 * would press them. Without it such a run has no page, and a dialog's Open stops there
 * (sdk/PROPOSAL-ime-dialog-channel-amendment4.md, 17A: unchanged; this program only plays the
 * launcher's part, "a run with the launcher but no monitor has the page and gets its answer as
 * with one").
 *
 *   ariel-dialog-host [options] -- PROGRAM [ARGS...]
 *
 * The page: a fresh memfd ("ariel-dialog", close-on-exec), mapped and set up before the child
 * starts (ariel_dialog_page_map, ariel_dialog_page_init), inherited by the child and named in
 * ARIEL_DIALOG_FD, as launcher.c dialog_begin and launcher/title.h title_spawn do. The child runs
 * in the host's own process group (unlike the launcher's titles), so a runner's timeout or a
 * terminal's Ctrl+C reaches both; SIGTERM and SIGHUP sent to the host are passed to the child.
 *
 * A thread polls the page every 10 ms (the launcher's title_loop rate) with dlg_host_poll, the
 * kinds the launcher shows (DLG_SHOWS_ALL | DLG_SHOWS_SAVE): what the launcher refuses is refused
 * the same way. A dialog opened is answered after --delay-ms (default 200 ms, Ariel's: a press
 * comes after the dialog is up) through dialog_host.h's own actions, the ones the launcher's pad
 * maps (msg_pad.h, osk_pad.h): PREV / NEXT move the focus, CHOOSE is Cross, BACK is Circle. The
 * default is the launcher's answer to one press of Cross on the dialog as it opened:
 *   --msg choose|back|none|N         kinds 3 and 4 (message, error): Cross on the focused button
 *                                    (N: the N-th button, 1-based, chosen)
 *   --save-list choose|back|none|name=NAME   kind 5 mode 1 (the list): Cross on the focused row
 *   --save-sys choose|none|N         kind 5 mode 3 (system message): Cross on the first button
 *                                    (OK, or YES; N: the N-th, 2 is NO); Circle does nothing (15A)
 *   --text done|cancel|none          kinds 1 and 2 (the keyboard): none, since Cross on the
 *                                    keyboard types a key; done: Done with the title's own text,
 *                                    cancel: Close
 *   --title DIR                      the title's folder, for the saves the list shows (each one's sce_sys/param.txt)
 *                                    (launcher/save_list.h save_list_has, the title id by the
 *                                    runtime's rule); default: the command's last argument when
 *                                    it is a folder with sce_sys/param.json or param.sfo; none:
 *                                    every non-empty name is a row (dialog_host.h with no test)
 *   --delay-ms MS                    0..60000
 * A dialog with no button (kind 3 mode 2, type None; kind 5 mode 5) is closed by the title only.
 * An answer of "none", or one that names no button or row of the dialog, is not given: the title
 * waits, as with an idle player. Each event is one stdout line:
 *   [dialog-host] <dialog> <mode/type>: answered <what>
 *   [dialog-host] <dialog> <mode/type>: not answered (<why>): the title waits
 *   [dialog-host] <dialog> <mode/type>: refused (end 3), as the launcher
 *   [dialog-host] <dialog> <mode/type>: closed by the title, no answer
 * It draws nothing and opens no device. Exit: the child's exit status (128 + the signal when a
 * signal ended it; 127 when the program could not be run), 2 for a usage error, 1 when the page
 * could not be made or the child not started.
 *
 * Test: shell/dialog_host_run_test.c (make -C shell check).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "launcher/dialog_host.h"
#include "launcher/osk.h"
#include "launcher/save_list.h"
#include "../system/libs/dialog_page.h"
#include "../system/libs/root_rule.h"
#include "../system/libs/title_id_rule.h"

#define HOST "[dialog-host]"

enum ans_how { ANS_CHOOSE, ANS_BACK, ANS_NONE, ANS_PLACE, ANS_NAME, ANS_DONE, ANS_CANCEL };

struct ans {
	enum ans_how how;
	unsigned place;                         /* ANS_PLACE: 1-based */
	char name[ARIEL_DIALOG_SAVE_NAME];      /* ANS_NAME */
};

static struct {
	struct ans msg, save_list, save_sys, text;
	unsigned delay_ms;
	char root[PATH_MAX];
	char title_id[ARIEL_TITLE_ID_MAX];      /* "" : no record test */
} g_cfg;

static struct ariel_dialog_page *g_page;
static volatile int g_stop;
static volatile pid_t g_child = -1;

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* "choose", "back", "none", a place 1..2, "name=NAME", "done", "cancel" (allowed: the option's) */
static int parse_ans(const char *opt, const char *v, const char *allowed, struct ans *a)
{
	memset(a, 0, sizeof *a);
	char *end;
	if (!strcmp(v, "choose") && strstr(allowed, "choose"))
		a->how = ANS_CHOOSE;
	else if (!strcmp(v, "back") && strstr(allowed, "back"))
		a->how = ANS_BACK;
	else if (!strcmp(v, "none"))
		a->how = ANS_NONE;
	else if (!strcmp(v, "done") && strstr(allowed, "done"))
		a->how = ANS_DONE;
	else if (!strcmp(v, "cancel") && strstr(allowed, "cancel"))
		a->how = ANS_CANCEL;
	else if (!strncmp(v, "name=", 5) && strstr(allowed, "name") && v[5] && strlen(v + 5) < ARIEL_DIALOG_SAVE_NAME) {
		a->how = ANS_NAME;
		snprintf(a->name, sizeof a->name, "%s", v + 5);
	} else if (strstr(allowed, "N") && (a->place = (unsigned)strtoul(v, &end, 10)) >= 1 &&
	           a->place <= DLG_BUTTONS_MAX && !*end) {
		a->how = ANS_PLACE;
	} else {
		fprintf(stderr, "%s %s %s: not one of %s\n", HOST, opt, v, allowed);
		return -1;
	}
	return 0;
}

static void usage(void)
{
	fprintf(stderr,
	        "usage: ariel-dialog-host [--msg choose|back|none|N] [--save-list choose|back|none|name=NAME]\n"
	        "                         [--save-sys choose|none|N] [--text done|cancel|none] [--title DIR]\n"
	        "                         [--delay-ms MS] -- PROGRAM [ARGS...]\n");
}

/* the dialog as one log word group: "<dialog> <mode/type>" */
static void describe(const struct dlg_host *h, char *out, size_t n)
{
	switch (h->kind) {
	case ARIEL_DLG_KIND_TEXT: snprintf(out, n, "text field max %u", h->max); break;
	case ARIEL_DLG_KIND_PANEL: snprintf(out, n, "IME panel max %u", h->max); break;
	case ARIEL_DLG_KIND_MESSAGE: snprintf(out, n, "message mode %u type %u", h->mode, h->button_type); break;
	case ARIEL_DLG_KIND_ERROR: snprintf(out, n, "error code 0x%08x", h->code); break;
	case ARIEL_DLG_KIND_SAVE:
		if (h->mode == ARIEL_SAVE_MODE_SYSMSG)
			snprintf(out, n, "savedata mode 3 sys_type %u", h->sys_type);
		else
			snprintf(out, n, "savedata mode %u disp_type %u", h->mode, h->disp_type);
		break;
	default: snprintf(out, n, "kind %u", h->kind); break;
	}
}

/* the label of button place p (0-based) of the dialog up, as the launcher's drawing names it */
static const char *button_word(const struct dlg_host *h, unsigned p)
{
	if (h->kind == ARIEL_DLG_KIND_SAVE)
		return h->buttons == 2 ? (p ? "NO" : "YES") : "OK";
	if (h->kind == ARIEL_DLG_KIND_ERROR)
		return "OK";
	switch (h->button_type) {
	case ARIEL_MSG_BUTTONS_YES_NO:
	case ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO: return p ? "NO" : "YES";
	case ARIEL_MSG_BUTTONS_OK_CANCEL: return p ? "CANCEL" : "OK";
	case ARIEL_MSG_BUTTONS_LABELS: return dlg_host_label(h, p);
	default: return "OK";
	}
}

/* moves the focus of the buttons (rows when rows) to place p with PREV / NEXT, as presses would */
static void focus_step(struct dlg_host *h, enum dlg_msg_act a)
{
	if (h->kind == ARIEL_DLG_KIND_SAVE)
		dlg_host_save_act(h, g_page, a);
	else
		dlg_host_msg_act(h, g_page, a);
}
static void focus_to(struct dlg_host *h, unsigned p, bool rows)
{
	const unsigned count = rows ? h->save_rows : h->buttons;
	for (unsigned i = 0; i < count; i++)
		focus_step(h, DLG_MSG_PREV);
	for (unsigned i = 0; i < p; i++)
		focus_step(h, DLG_MSG_NEXT);
}

/* The answer to the dialog up (h->up), by the configured action. Logs one line. */
static void answer(struct dlg_host *h, struct osk *k)
{
	char d[96];
	describe(h, d, sizeof d);
	const char *why = NULL;
	if (dlg_host_keyboard(h)) {
		const struct ans *a = &g_cfg.text;
		if (a->how == ANS_DONE) {
			const unsigned len = k->len;
			dlg_host_end(h, g_page, k, OSK_EV_DONE);
			printf("%s %s: answered OK (Done, the title's text, %u units)\n", HOST, d, len);
			return;
		}
		if (a->how == ANS_CANCEL) {
			dlg_host_end(h, g_page, k, OSK_EV_CLOSED);
			printf("%s %s: answered CANCELED (Close)\n", HOST, d);
			return;
		}
		why = "--text none: Cross on the keyboard types a key, it does not answer";
	} else if (dlg_host_message(h)) {
		const struct ans *a = &g_cfg.msg;
		if (!h->buttons)
			why = "no button: the title closes it";
		else if (a->how == ANS_NONE)
			why = "--msg none";
		else if (a->how == ANS_PLACE && a->place > h->buttons)
			why = "--msg names no button of this dialog";
		else if (a->how == ANS_BACK && h->cancel < 0)
			why = "Back does nothing on this dialog";
		else {
			if (a->how == ANS_PLACE)
				focus_to(h, a->place - 1u, false);
			const unsigned place = a->how == ANS_BACK ? (unsigned)h->cancel : h->focus;
			const char *word = button_word(h, place);
			dlg_host_msg_act(h, g_page, a->how == ANS_BACK ? DLG_MSG_BACK : DLG_MSG_CHOOSE);
			printf("%s %s: answered OK (button %u, %s%s)\n", HOST, d, place + 1u, word,
			       a->how == ANS_BACK ? ", by Back" : "");
			return;
		}
	} else if (dlg_host_save(h) && h->mode == ARIEL_SAVE_MODE_SYSMSG) {
		const struct ans *a = &g_cfg.save_sys;
		if (a->how == ANS_NONE)
			why = "--save-sys none";
		else if (a->how == ANS_PLACE && a->place > h->buttons)
			why = "--save-sys names no button of this dialog";
		else {
			if (a->how == ANS_PLACE)
				focus_to(h, a->place - 1u, false);
			const unsigned place = h->focus;
			const char *word = button_word(h, place);
			dlg_host_save_act(h, g_page, DLG_MSG_CHOOSE);
			printf("%s %s: answered %s (button %u)\n", HOST, d, word, place + 1u);
			return;
		}
	} else if (dlg_host_save(h) && h->mode == ARIEL_SAVE_MODE_LIST) {
		const struct ans *a = &g_cfg.save_list;
		unsigned row = h->save_focus;
		bool found = a->how != ANS_NAME;
		if (a->how == ANS_NAME)
			for (unsigned r = 0; r < h->save_rows && !found; r++) {
				uint32_t len = 0;
				const char *nm = dlg_host_save_name(h, r, &len);
				if (nm && len == strlen(a->name) && !memcmp(nm, a->name, len)) {
					row = r;
					found = true;
				}
			}
		if (a->how == ANS_NONE)
			why = "--save-list none";
		else if (!found)
			why = "--save-list names no row of this list";
		else {
			if (a->how == ANS_NAME)
				focus_to(h, row, true);
			uint32_t len = 0;
			const char *nm = dlg_host_save_name(h, h->save_focus, &len);
			const bool is_new = dlg_host_save_is_new(h, h->save_focus);
			const unsigned rows = h->save_rows;
			if (a->how == ANS_BACK) {
				dlg_host_save_act(h, g_page, DLG_MSG_BACK);
				printf("%s %s: answered CANCELED (Back, %u rows)\n", HOST, d, rows);
			} else {
				char shown[ARIEL_DIALOG_SAVE_NAME + 1] = "";
				if (nm)
					snprintf(shown, sizeof shown, "%.*s", (int)len, nm);
				dlg_host_save_act(h, g_page, DLG_MSG_CHOOSE);
				printf("%s %s: answered OK (row %u of %u: %s%s%s)\n", HOST, d, h->save_focus + 1u, rows,
				       is_new ? "the new saved data row" : nm ? "\"" : "the empty list's OK row",
				       is_new || !nm ? "" : shown, is_new || !nm ? "" : "\"");
			}
			return;
		}
	} else if (dlg_host_save(h)) {
		why = "no button: the title closes it";
	} else {
		why = "a dialog this host does not answer";
	}
	printf("%s %s: not answered (%s): the title waits\n", HOST, d, why);
}

static bool save_has(void *ctx, int32_t user, const char *name, uint32_t len)
{
	(void)ctx;
	return save_list_has(g_cfg.root, user, g_cfg.title_id, name, len);
}

/* The page served every 10 ms until the child is gone (the launcher's title_loop, without the pad). */
static void *serve(void *arg)
{
	(void)arg;
	static struct dlg_host h;
	static struct osk k;
	dlg_host_init(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);   /* the launcher's kinds (launcher.c dialog_begin) */
	if (g_cfg.title_id[0])
		dlg_host_save_has(&h, save_has, NULL);
	bool pending = false;
	uint64_t opened = 0;
	char d[96];
	while (!g_stop) {
		const enum dlg_event ev = dlg_host_poll(&h, g_page, &k);
		if (ev == DLG_EV_OPENED) {
			pending = true;
			opened = now_ms();
		} else if (ev == DLG_EV_REFUSED) {
			pending = false;
			describe(&h, d, sizeof d);
			printf("%s %s: refused (end 3), as the launcher\n", HOST, d);
		} else if (ev == DLG_EV_CLOSED) {
			pending = false;
			describe(&h, d, sizeof d);
			printf("%s %s: closed by the title, no answer\n", HOST, d);
		}
		if (pending && h.up && now_ms() - opened >= g_cfg.delay_ms) {
			pending = false;
			answer(&h, &k);
		}
		dlg_host_live(&h, g_page, &k);  /* kind 2: the field as it is (nothing typed: no write) */
		usleep(10000);
	}
	if (h.up) {
		describe(&h, d, sizeof d);
		printf("%s %s: closed with the title, no answer\n", HOST, d);
	}
	dlg_host_title_ended(&h, &k);
	return NULL;
}

static void pass_on(int sig)
{
	if (g_child > 0)
		kill(g_child, sig);
}

/* --title's default: the command's last argument when it is a title's folder */
static void title_from(const char *dir)
{
	if (!dir)
		return;
	char tid[ARIEL_TITLE_ID_MAX];
	struct stat st;
	if (stat(dir, &st) || !S_ISDIR(st.st_mode) || ariel_title_id_dir(dir, tid))
		return;
	snprintf(g_cfg.title_id, sizeof g_cfg.title_id, "%s", tid);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_cfg.msg.how = g_cfg.save_list.how = g_cfg.save_sys.how = ANS_CHOOSE;
	g_cfg.text.how = ANS_NONE;
	g_cfg.delay_ms = 200;
	const char *title = NULL;
	int i = 1;
	for (; i < argc && strcmp(argv[i], "--"); i++) {
		const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		int bad = 0;
		if (!v)
			bad = 1;
		else if (!strcmp(o, "--msg"))
			bad = parse_ans(o, v, "choose back none N", &g_cfg.msg);
		else if (!strcmp(o, "--save-list"))
			bad = parse_ans(o, v, "choose back none name=NAME", &g_cfg.save_list);
		else if (!strcmp(o, "--save-sys"))
			bad = parse_ans(o, v, "choose none N", &g_cfg.save_sys);
		else if (!strcmp(o, "--text"))
			bad = parse_ans(o, v, "done cancel none", &g_cfg.text);
		else if (!strcmp(o, "--title"))
			title = v;
		else if (!strcmp(o, "--delay-ms")) {
			char *end;
			const unsigned long ms = strtoul(v, &end, 10);
			bad = *end || !*v || ms > 60000;
			g_cfg.delay_ms = (unsigned)ms;
		} else
			bad = 1;
		if (bad) {
			usage();
			return 2;
		}
		i++;
	}
	if (i + 1 >= argc) {
		usage();
		return 2;
	}
	char **cmd = argv + i + 1;
	const int ncmd = argc - i - 1;

	/* the saves' root by the runtime's rule, from the same environment (launcher.c main) */
	{
		uid_t su;
		gid_t sg;
		ariel_root_rule(getenv("ARIEL_ROOT"), getenv("HOME"), getenv("SUDO_UID"), getenv("SUDO_GID"), geteuid(),
		                g_cfg.root, sizeof g_cfg.root, &su, &sg);
		size_t rl = strlen(g_cfg.root);
		while (rl && g_cfg.root[rl - 1] == '/')
			g_cfg.root[--rl] = 0;
	}
	if (title) {
		title_from(title);
		if (!g_cfg.title_id[0]) {
			fprintf(stderr, "%s --title %s: no title's folder (no sce_sys/param.json or param.sfo)\n", HOST, title);
			return 2;
		}
	} else {
		title_from(cmd[ncmd - 1]);
	}

	/* the page, as launcher.c dialog_begin */
	const int fd = memfd_create("ariel-dialog", MFD_CLOEXEC);
	g_page = fd < 0 ? NULL : ariel_dialog_page_map(fd);
	if (!g_page) {
		fprintf(stderr, "%s the dialog page: %s\n", HOST, strerror(errno));
		return 1;
	}
	ariel_dialog_page_init(g_page);
	if (g_cfg.title_id[0])
		printf("%s page ready; the list's records: title id %s under %s\n", HOST, g_cfg.title_id,
		       g_cfg.root[0] ? g_cfg.root : "/");
	else
		printf("%s page ready; no title folder: every non-empty save name is a row\n", HOST);

	struct sigaction sa = { 0 };
	sa.sa_handler = pass_on;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	signal(SIGINT, SIG_IGN);        /* a terminal's Ctrl+C reaches the child too (one process group) */

	fflush(stdout);
	fflush(stderr);
	const pid_t pid = fork();
	if (pid < 0) {
		fprintf(stderr, "%s fork: %s\n", HOST, strerror(errno));
		return 1;
	}
	if (!pid) {
		/* the fd inherited and named, as launcher/title.h title_spawn */
		char v[16];
		snprintf(v, sizeof v, "%d", fd);
		if (fcntl(fd, F_SETFD, 0) || setenv(ARIEL_DIALOG_FD_ENV, v, 1))
			_exit(126);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		execvp(cmd[0], cmd);
		fprintf(stderr, "%s execvp(%s): %s\n", HOST, cmd[0], strerror(errno));
		_exit(127);
	}
	g_child = pid;
	pthread_t th;
	if (pthread_create(&th, NULL, serve, NULL)) {
		fprintf(stderr, "%s the page's thread could not start: the child runs with an unserved page\n", HOST);
		g_stop = 1;
	}
	int st = 0;
	pid_t w;
	while ((w = waitpid(pid, &st, 0)) < 0 && errno == EINTR)
		;
	if (!g_stop) {
		g_stop = 1;
		pthread_join(th, NULL);
	}
	munmap(g_page, sizeof *g_page);
	close(fd);
	const int code = w != pid ? 1 : WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : 1;
	printf("%s %s ended: exit %d\n", HOST, cmd[0], code);
	return code;
}
