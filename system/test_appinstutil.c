// SPDX-License-Identifier: MIT
/*
 * Project Ariel - test of libSceAppInstUtil (libs/app_inst_util.c, sdk/PROPOSAL-homebrew-install.md
 * option 3A). A temporary root holds data/homebrew/<id>/ (an app a store installed), the
 * registration user/app/<id> -> it (what the launcher makes, option 2A) and a dump folder
 * user/app/<id2>/.
 *
 *   AppUnInstall of a registration removes the link only (the app's folder and its bytes stay:
 *   the store removes them itself) and answers 0; the same after the store removed the folder
 *   (the link left dangling, title H's order: files first, then the call).
 *   The run stops (exit 7, the stub of ariel_stop) for: no Initialize, a malformed id, an id with
 *   no registration, a dump folder (never removed), a link that points outside <root>/data.
 * Controls (each run in a child, the plants named by CONTROL):
 *   remove-folder   an AppUnInstall that also removes the app's folder must fail "folder kept"
 *   unknown-zero    one that answers 0 for an unknown id must fail "unknown id stops"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s\n", why); fflush(stdout); _exit(7); }

static char g_root[256];
int ariel_root_path(char *out, size_t n, const char *console)
{
	if (!console || console[0] != '/')
		return -1;
	return (size_t)snprintf(out, n, "%s%s", g_root, console) >= n ? -1 : 0;
}

int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppUnInstall(const char *title_id);

static int g_checks, g_bad;
static const char *g_control = "";

static void expect(const char *what, int ok)
{
	g_checks++;
	if (!ok) {
		printf("[bad] %s\n", what);
		g_bad++;
	}
}

/* the call under test, with the planted defects of the controls */
static int uninstall(const char *id)
{
	char p[512];
	if (!strcmp(g_control, "unknown-zero")) {
		snprintf(p, sizeof p, "%s/user/app/%s", g_root, id);
		struct stat st;
		if (lstat(p, &st))
			return 0;
	}
	int r = sceAppInstUtilAppUnInstall(id);
	if (!strcmp(g_control, "remove-folder")) {
		snprintf(p, sizeof p, "rm -rf '%s/data/homebrew/%s'", g_root, id);
		if (system(p)) {}
	}
	return r;
}

/* exit status of fn(arg) run in a child: 7 when it stopped */
static int child(int (*fn)(const char *), const char *arg, int init)
{
	fflush(stdout);
	pid_t pid = fork();
	if (!pid) {
		if (init)
			sceAppInstUtilInitialize();
		fn(arg);
		_exit(0);
	}
	int status = 0;
	waitpid(pid, &status, 0);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static int run(void)
{
	char p[1536], q[512];
	struct stat st;
	snprintf(g_root, sizeof g_root, "/tmp/ariel-appinst-XXXXXX");
	if (!mkdtemp(g_root))
		return 2;
	snprintf(p, sizeof p, "mkdir -p '%s/data/homebrew/TEST00001/sce_sys' '%s/data/homebrew/TEST00003' "
	         "'%s/user/app/DUMP00002' '%s/other/TEST00004'", g_root, g_root, g_root, g_root);
	if (system(p))
		return 2;
	snprintf(p, sizeof p, "%s/data/homebrew/TEST00001/eboot.bin", g_root);
	put(p, "eboot");
	snprintf(p, sizeof p, "%s/data/homebrew/TEST00001", g_root);
	snprintf(q, sizeof q, "%s/user/app/TEST00001", g_root);
	expect("setup: link 1", !symlink(p, q));
	snprintf(p, sizeof p, "%s/data/homebrew/TEST00003", g_root);
	snprintf(q, sizeof q, "%s/user/app/TEST00003", g_root);
	expect("setup: link 3", !symlink(p, q));
	snprintf(p, sizeof p, "%s/other/TEST00004", g_root);
	snprintf(q, sizeof q, "%s/user/app/TEST00004", g_root);
	expect("setup: link 4", !symlink(p, q));

	/* stops (each in a child: the stub exits 7) */
	expect("no Initialize stops", child(uninstall, "TEST00001", 0) == 7);
	expect("a malformed id stops", child(uninstall, "test00001", 1) == 7);
	expect("a too long id stops", child(uninstall, "TEST000010", 1) == 7);
	expect("unknown id stops", child(uninstall, "TEST00009", 1) == 7);
	expect("a dump folder stops", child(uninstall, "DUMP00002", 1) == 7);
	snprintf(p, sizeof p, "%s/user/app/DUMP00002", g_root);
	expect("the dump folder kept", !stat(p, &st) && S_ISDIR(st.st_mode));
	expect("a link outside /data stops", child(uninstall, "TEST00004", 1) == 7);
	snprintf(p, sizeof p, "%s/user/app/TEST00004", g_root);
	expect("the link outside /data kept", !lstat(p, &st));
	expect("no stop so far removed registration 1", (snprintf(p, sizeof p, "%s/user/app/TEST00001", g_root), !lstat(p, &st)));

	/* a registration: the link goes, the app's folder stays */
	sceAppInstUtilInitialize();
	expect("Initialize again answers 0", sceAppInstUtilInitialize() == 0);
	expect("uninstall of a registration answers 0", uninstall("TEST00001") == 0);
	snprintf(p, sizeof p, "%s/user/app/TEST00001", g_root);
	expect("the registration removed", lstat(p, &st) != 0);
	snprintf(p, sizeof p, "%s/data/homebrew/TEST00001/eboot.bin", g_root);
	FILE *f = fopen(p, "r");
	char buf[16] = "";
	if (f) {
		if (!fgets(buf, sizeof buf, f)) buf[0] = 0;
		fclose(f);
	}
	expect("folder kept: the app's bytes unchanged", !strcmp(buf, "eboot"));
	expect("a second uninstall of it stops", child(uninstall, "TEST00001", 1) == 7);

	/* the store's order: its files removed first, the link dangling, then the call */
	snprintf(p, sizeof p, "rm -rf '%s/data/homebrew/TEST00003'", g_root);
	if (system(p)) {}
	expect("uninstall after the files went answers 0", uninstall("TEST00003") == 0);
	snprintf(p, sizeof p, "%s/user/app/TEST00003", g_root);
	expect("the dangling registration removed", lstat(p, &st) != 0);

	snprintf(p, sizeof p, "rm -rf '%s'", g_root);
	if (system(p)) {}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc > 1) {
		g_control = argv[1];
		run();
		return g_bad ? 0 : 1;   /* a control passes when the checks see the plant */
	}
	run();
	printf("[appinst] %d checks, %d bad\n", g_checks, g_bad);
	if (g_bad)
		return 1;
	static const char *controls[] = { "remove-folder", "unknown-zero" };
	int seen = 0;
	for (unsigned i = 0; i < 2; i++) {
		char cmd[256];
		snprintf(cmd, sizeof cmd, "%s %s > /dev/null", argv[0], controls[i]);
		int ok = system(cmd) == 0;
		printf("[appinst] control %s: %s\n", controls[i], ok ? "seen" : "NOT seen");
		seen += ok;
	}
	return seen == 2 ? 0 : 1;
}
