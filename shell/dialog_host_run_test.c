/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - ariel-dialog-host (shell/ariel_dialog_host.c) on the CPU: the host run with a fake
 * title, this program again behind `sh -c` (--child), which plays the runtime's side of the dialog
 * page with dialog_page.h's helpers (ariel_dialog_request_save_fields, _request_msg, _answered_save,
 * _answered_button), as the dialog libraries do. Each case checks the child's answer (its printed
 * line), the host's log line and the host's exit status.
 *
 * Cases:
 *  1. save data mode 3, sys_type 1 (one OK), the default: answered end 0, button 1, ans_dir empty;
 *     the log line "[dialog-host] savedata mode 3 sys_type 1: answered OK (button 1)"; exit 0.
 *  2. save data mode 3, sys_type 2 (YES / NO), --save-sys 2: button 2, "answered NO (button 2)".
 *  3. --save-sys none (the control of 1: a host that does not answer): the child's bound passes
 *     with no answer (its exit 5, passed on by the host) and the log says "not answered".
 *  4. a message dialog, type 4 (YES / NO, NO focused): the default is Cross on NO, button 2.
 *  5. the save list (mode 1) with two names: with no title folder both are rows and the default
 *     chooses the first; --save-list name=S1 chooses the second; with --title on a folder whose
 *     param.json gives the id and under $ARIEL_ROOT S1's sce_sys/param.txt whole and S0's without
 *     its mtime parameter (both by savedata_param.h sd_meta_format), S1 is the only row and the
 *     default chooses it (launcher/save_list.h save_list_has, the launcher's test).
 *  6. the child's exit status: sh -c 'exit 7' through the host is 7; a program that is not there,
 *     127.
 *  7. the page: the child sees ARIEL_DIALOG_FD naming a ready page through the host; the control,
 *     the same child run without the host (ARIEL_DIALOG_FD unset), sees no page (its exit 4).
 *  8. usage: no "--" or no program: exit 2.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../system/libs/dialog_page.h"
#include "../system/libs/savedata_param.h"

#define HOST "./ariel-dialog-host --delay-ms 20"
#define SELF "./dialog_host_run_test"
#define USER 0x10000000                 /* the id the runtime's first user has (libScePad-spec.md) */
#define CHILD_NO_PAGE 4
#define CHILD_NO_ANSWER 5

static int g_fail;

static void check(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		g_fail = 1;
}

/* ---------------------------------------------------------------- the fake title */

static struct ariel_dialog_page *child_page(void)
{
	const char *v = getenv(ARIEL_DIALOG_FD_ENV);
	if (!v || !*v)
		return NULL;
	struct ariel_dialog_page *p = ariel_dialog_page_map(atoi(v));
	return ariel_dialog_page_ready(p) ? p : NULL;
}

/* waits up to 2 s for the answer of seq */
static int child_wait_save(struct ariel_dialog_page *p, uint32_t seq)
{
	uint32_t end = 0, button = 0;
	char dir[ARIEL_DIALOG_SAVE_NAME];
	for (int i = 0; i < 200; i++) {
		if (ariel_dialog_answered_save(p, seq, &end, &button, dir)) {
			printf("[child] end=%u button=%u dir=\"%s\"\n", end, button, dir);
			return 0;
		}
		usleep(10000);
	}
	printf("[child] no answer\n");
	return CHILD_NO_ANSWER;
}

static int child(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	struct ariel_dialog_page *p = child_page();
	if (!p) {
		printf("[child] no page\n");
		return CHILD_NO_PAGE;
	}
	if (!strcmp(argv[0], "page")) {
		printf("[child] page ready\n");
		return 0;
	}
	if (!strcmp(argv[0], "save-sys") && argc == 3) {
		struct ariel_dialog_save_fields f = { 0 };
		f.sys_type = (uint32_t)atoi(argv[1]);
		f.button_type = (uint32_t)atoi(argv[2]);
		f.disp_type = ARIEL_SAVE_DISP_SAVE;
		return child_wait_save(p, ariel_dialog_request_save_fields(p, USER, ARIEL_SAVE_MODE_SYSMSG, NULL, 0, &f));
	}
	if (!strcmp(argv[0], "save-list")) {
		static const char names[2][ARIEL_DIALOG_SAVE_NAME] = { "S0", "S1" };
		struct ariel_dialog_save_fields f = { 0 };
		f.disp_type = ARIEL_SAVE_DISP_LOAD;
		return child_wait_save(p, ariel_dialog_request_save_fields(p, USER, ARIEL_SAVE_MODE_LIST, names, 2, &f));
	}
	if (!strcmp(argv[0], "msg") && argc == 2) {
		static const uint8_t m[] = "Continue?";
		const uint32_t seq = ariel_dialog_request_msg(p, ARIEL_DLG_KIND_MESSAGE, USER, ARIEL_MSG_MODE_USER,
		                                              (uint32_t)atoi(argv[1]), 0, m, sizeof m - 1);
		uint32_t end = 0, button = 0;
		for (int i = 0; i < 200; i++) {
			if (ariel_dialog_answered_button(p, seq, &end, &button)) {
				printf("[child] end=%u button=%u\n", end, button);
				return 0;
			}
			usleep(10000);
		}
		printf("[child] no answer\n");
		return CHILD_NO_ANSWER;
	}
	return 99;
}

/* ---------------------------------------------------------------- the test */

/* runs cmd with sh, its stdout and stderr into out; the exit status (-1: not exited) */
static int run(const char *cmd, char *out, size_t n)
{
	FILE *f = popen(cmd, "r");
	if (!f)
		return -1;
	size_t len = fread(out, 1, n - 1, f);
	out[len] = 0;
	const int st = pclose(f);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static bool has(const char *out, const char *line)
{
	return strstr(out, line) != NULL;
}

static int write_file(const char *path, const void *data, size_t n)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	const size_t w = fwrite(data, 1, n, f);
	return fclose(f) || w != n ? -1 : 0;
}

int main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "--child"))
		return child(argc - 2, argv + 2);
	unsetenv(ARIEL_DIALOG_FD_ENV);
	static char out[16384];
	int rc;

	printf("1. save data mode 3, sys_type 1, the default answer\n");
	rc = run(HOST " -- sh -c '" SELF " --child save-sys 1 0' 2>&1", out, sizeof out);
	check(rc == 0, "the host's exit is the child's, 0");
	check(has(out, "[child] end=0 button=1 dir=\"\"\n"), "the title got end OK, button 1, ans_dir empty");
	check(has(out, "[dialog-host] savedata mode 3 sys_type 1: answered OK (button 1)\n"), "the log line");

	printf("2. save data mode 3, sys_type 2, --save-sys 2\n");
	rc = run(HOST " --save-sys 2 -- sh -c '" SELF " --child save-sys 2 1' 2>&1", out, sizeof out);
	check(rc == 0 && has(out, "[child] end=0 button=2 dir=\"\"\n"), "the title got button 2 (NO)");
	check(has(out, "[dialog-host] savedata mode 3 sys_type 2: answered NO (button 2)\n"), "the log line");

	printf("3. control: --save-sys none\n");
	rc = run(HOST " --save-sys none -- sh -c '" SELF " --child save-sys 1 0' 2>&1", out, sizeof out);
	check(rc == CHILD_NO_ANSWER && has(out, "[child] no answer\n"), "no answer: the child's bound, exit 5 passed on");
	check(has(out, "[dialog-host] savedata mode 3 sys_type 1: not answered (--save-sys none): the title waits\n"),
	      "the log says not answered");
	check(!has(out, "answered OK"), "no answer logged");

	printf("4. a message dialog, type 4 (NO focused), the default\n");
	rc = run(HOST " -- sh -c '" SELF " --child msg 4' 2>&1", out, sizeof out);
	check(rc == 0 && has(out, "[child] end=0 button=2\n"), "Cross on the focused NO: button 2");
	check(has(out, "[dialog-host] message mode 1 type 4: answered OK (button 2, NO)\n"), "the log line");

	printf("5. the save list\n");
	rc = run(HOST " -- sh -c '" SELF " --child save-list' 2>&1", out, sizeof out);
	check(rc == 0 && has(out, "[child] end=0 button=1 dir=\"S0\"\n"), "no title folder: the first name");
	check(has(out, "[dialog-host] savedata mode 1 disp_type 2: answered OK (row 1 of 2: \"S0\")\n"), "the log line");
	rc = run(HOST " --save-list name=S1 -- sh -c '" SELF " --child save-list' 2>&1", out, sizeof out);
	check(rc == 0 && has(out, "[child] end=0 button=1 dir=\"S1\"\n"), "--save-list name=S1: the second");
	{
		char root[] = "/tmp/dialog_host_run_test.XXXXXX";
		if (!mkdtemp(root)) {
			check(false, "a temporary root");
		} else {
			char p[512], cmd[1024];
			snprintf(p, sizeof p, "mkdir -p %s/title/sce_sys %s/user/home/%08x/savedata_prospero/TEST00001/S0/sce_sys "
			         "%s/user/home/%08x/savedata_prospero/TEST00001/S1/sce_sys", root, root, (unsigned)USER, root,
			         (unsigned)USER);
			check(system(p) == 0, "the temporary folders");
			snprintf(p, sizeof p, "%s/title/sce_sys/param.json", root);
			static const char json[] = "{\"titleId\":\"TEST00001\"}\n";
			check(write_file(p, json, sizeof json - 1) == 0, "param.json");
			static struct sd_meta m = { .has_param = true };
			static char meta[SD_META_MAX];
			const size_t mn = sd_meta_format(meta, sizeof meta, &m);
			snprintf(p, sizeof p, "%s/user/home/%08x/savedata_prospero/TEST00001/S1/" SD_META_FILE, root,
			         (unsigned)USER);
			check(mn && write_file(p, meta, mn) == 0, "S1's metadata file");
			/* S0's: the same less its last line (mtime): a parameter missing, not a row */
			const char *last = mn > 1 ? memrchr(meta, '\n', mn - 1) : NULL;
			snprintf(p, sizeof p, "%s/user/home/%08x/savedata_prospero/TEST00001/S0/" SD_META_FILE, root,
			         (unsigned)USER);
			check(last && strncmp(last + 1, "mtime ", 6) == 0 &&
			      write_file(p, meta, (size_t)(last + 1 - meta)) == 0, "S0's metadata file, no mtime");
			snprintf(cmd, sizeof cmd, "ARIEL_ROOT=%s " HOST " --title %s/title -- sh -c '" SELF
			         " --child save-list' 2>&1", root, root);
			rc = run(cmd, out, sizeof out);
			check(rc == 0 && has(out, "[child] end=0 button=1 dir=\"S1\"\n"), "--title: S1 the only row, chosen");
			check(has(out, "answered OK (row 1 of 1: \"S1\")\n"), "the log line: one row");
			snprintf(cmd, sizeof cmd, "rm -rf %s", root);
			if (system(cmd))
				check(false, "the temporary root removed");
		}
	}

	printf("6. the child's exit status\n");
	rc = run(HOST " -- sh -c 'exit 7' 2>&1", out, sizeof out);
	check(rc == 7 && has(out, "[dialog-host] sh ended: exit 7\n"), "exit 7 passed on");
	rc = run(HOST " -- ./no-such-program 2>&1", out, sizeof out);
	check(rc == 127, "a program that is not there: 127");

	printf("7. the page\n");
	rc = run(HOST " -- sh -c '" SELF " --child page' 2>&1", out, sizeof out);
	check(rc == 0 && has(out, "[child] page ready\n"), "through the host: a ready page");
	rc = run("sh -c '" SELF " --child page' 2>&1", out, sizeof out);
	check(rc == CHILD_NO_PAGE && has(out, "[child] no page\n"), "control, without the host: no page");

	printf("8. usage\n");
	rc = run("./ariel-dialog-host sh -c true 2>/dev/null", out, sizeof out);
	check(rc == 2, "no --: exit 2");
	rc = run("./ariel-dialog-host -- 2>/dev/null", out, sizeof out);
	check(rc == 2, "no program: exit 2");
	rc = run("./ariel-dialog-host --save-sys 3 -- true 2>/dev/null", out, sizeof out);
	check(rc == 2, "--save-sys 3: exit 2");

	printf(g_fail ? "dialog_host_run_test: FAIL\n" : "dialog_host_run_test: all checks passed\n");
	return g_fail;
}
