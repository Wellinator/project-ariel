// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/system_service.c against research/libSceSystemService-spec.md:
 * the answers, the measured parameters, the refusals that write nothing. Run by `make -C system check`.
 * Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "frame_ring.h"
#include "process.h"

struct ariel_process g_ariel;

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

void ariel_status(const char *msg) { printf("%s", msg); fflush(stdout); }

int sceSystemServiceGetHdrToneMapLuminance(float *l);
int sceSystemServiceGetStatus(void *s);
int sceSystemServiceReceiveEvent(void *ev);
int sceSystemServiceGetDisplaySafeAreaInfo(void *i);
int sceSystemServiceParamGetInt(int id, int32_t *v);
int sceSystemServiceParamGetString(int id, char *buf, size_t n);
int sceSystemServiceGetNoticeScreenSkipFlag(bool *v);
void sceSystemServiceInitializePlayerDialogParam(void *p);
int sceSystemServiceLaunchPlayerDialog(const void *p);
int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char *path, const char *const *argv);

#define E_PARAM    ((int)0x80a10003u)
#define E_NO_EVENT ((int)0x80a10004u)

static int g_bad, g_checks;

/* fix A (research/teardown-freeze.md): the stop's settle, trap.c's, reached by the library through a
 * weak reference; a stand-in that counts its calls in memory shared with the forked children */
static volatile unsigned *g_settled;
void ariel_stop_settle(void)
{
	if (g_settled)
		(*g_settled)++;
}

/* an atexit handler that must not run: a LoadExec that went through exit() ends with 9 */
static void handler_ran(void) { _exit(9); }

/* the exit status of a child that registers the handler, then calls LoadExec(path, argv), or
 * exit(0) when path is null (the second control); 0x80 | the result if LoadExec returned */
static int child_status(const char *path, const char *const *argv)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		atexit(handler_ran);
		if (!path)
			exit(0);
		int rc = sceSystemServiceLoadExec(path, argv);
		_exit(0x80 | (rc & 0x7f));
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	float l[4] = { -1, -1, -1, -1 };
	expect("tone map", sceSystemServiceGetHdrToneMapLuminance(l), 0);
	expect("SDR: full frame 100, peak 100, min 0", l[0] == 100.0f && l[1] == 100.0f && l[2] == 0.0f, 1);
	expect("12 bytes only", l[3] == -1.0f, 1);
	expect("tone map null", sceSystemServiceGetHdrToneMapLuminance(NULL), E_PARAM);

	uint8_t st[140];
	memset(st, 0xcc, sizeof st);
	expect("status", sceSystemServiceGetStatus(st), 0);
	int nz = 0;
	for (int i = 0; i < 136; i++)
		nz += st[i] != 0;
	expect("status all zero (136 bytes)", nz, 0);
	expect("status: nothing past 136", st[136], 0xcc);
	/* M2: the system's menu over the title (the launcher's status page, frame_ring.h):
	 * is_system_ui_overlaid (byte 4, after the int32 event_num: AnyPS5 SceTypes.hpp:2186-2192) is 1,
	 * the rest stays 0; control: the flag cleared gives the all-zero status again */
	static struct ariel_frame_ring page;
	g_ariel.system_page = &page;
	ariel_system_set(&page, ARIEL_SYS_UI_OVERLAID);
	memset(st, 0xcc, sizeof st);
	expect("overlaid status", sceSystemServiceGetStatus(st), 0);
	nz = 0;
	for (int i = 0; i < 136; i++)
		nz += i != 4 && st[i] != 0;
	expect("overlaid: is_system_ui_overlaid 1", st[4], 1);
	expect("overlaid: everything else 0", nz, 0);
	ariel_system_set(&page, 0);
	expect("control: the menu gone", sceSystemServiceGetStatus(st), 0);
	expect("control: is_system_ui_overlaid 0 again", st[4], 0);
	g_ariel.system_page = NULL;
	expect("receive event: none", sceSystemServiceReceiveEvent(st), E_NO_EVENT);
	expect("receive event null", sceSystemServiceReceiveEvent(NULL), E_PARAM);

	float sa[33];
	expect("safe area", sceSystemServiceGetDisplaySafeAreaInfo(sa), 0);
	expect("safe area ratio 1", sa[0] == 1.0f, 1);

	int32_t v = 0x5a5a;
	expect("language", sceSystemServiceParamGetInt(1, &v), 0);
	expect("English (US) 1", v, 1);
	expect("400 = language", sceSystemServiceParamGetInt(400, &v) == 0 && v == 1, 1);
	expect("date format MDY 2", sceSystemServiceParamGetInt(2, &v) == 0 && v == 2, 1);
	expect("time format 12h 0", sceSystemServiceParamGetInt(3, &v) == 0 && v == 0, 1);
	expect("time zone answers", sceSystemServiceParamGetInt(4, &v), 0);
	expect("summertime 0 or 1", sceSystemServiceParamGetInt(5, &v) == 0 && (v == 0 || v == 1), 1);
	expect("measured 104", sceSystemServiceParamGetInt(104, &v) == 0 && v == 0x20202, 1);
	expect("measured 210", sceSystemServiceParamGetInt(210, &v) == 0 && v == 71, 1);
	/* every measured id and value, and the ids just outside the three ranges
	 * (research/clean-room/misc.md 3.8) */
	{
		static const struct { int id; int32_t v; } m[] = {
			{ 100, 0 }, { 101, 1 }, { 102, 2 }, { 103, 100 }, { 105, 0 }, { 107, 100 }, { 109, 100 },
			{ 110, 0x20202 }, { 111, 0 }, { 200, 0 }, { 209, 1 }, { 213, 0 }, { 300, 0 },
		};
		int ok = 1;
		for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) {
			v = 0x5a5a;
			ok &= sceSystemServiceParamGetInt(m[i].id, &v) == 0 && v == m[i].v;
		}
		expect("measured ids 100..111, 200..213, 300: their values", ok, 1);
		static const int outside[] = { 99, 112, 199, 214, 299, 301 };
		ok = 1;
		for (size_t i = 0; i < sizeof outside / sizeof outside[0]; i++) {
			v = 0x5a5a;
			ok &= sceSystemServiceParamGetInt(outside[i], &v) == E_PARAM && v == 0x5a5a;
		}
		expect("ids beside the ranges: PARAMETER, nothing written", ok, 1);
	}
	v = 0x5a5a;
	expect("7 (parental level): PARAMETER", sceSystemServiceParamGetInt(7, &v), E_PARAM);
	expect("1000 (enter button): PARAMETER", sceSystemServiceParamGetInt(1000, &v), E_PARAM);
	expect("refused: value untouched", v, 0x5a5a);
	expect("null value", sceSystemServiceParamGetInt(1, NULL), E_PARAM);

	char name[80];
	expect("system name", sceSystemServiceParamGetString(6, name, sizeof name), 0);
	expect("\"Ariel\"", strcmp(name, "Ariel"), 0);
	expect("short buffer", sceSystemServiceParamGetString(6, name, 64), E_PARAM);
	expect("other string id", sceSystemServiceParamGetString(1, name, sizeof name), E_PARAM);

	bool f = true;
	expect("notice skip flag", sceSystemServiceGetNoticeScreenSkipFlag(&f) == 0 && !f, 1);
	uint8_t pd[64];
	memset(pd, 0xcc, sizeof pd);
	sceSystemServiceInitializePlayerDialogParam(pd);
	uint64_t size;
	int32_t user;
	memcpy(&size, pd, 8), memcpy(&user, pd + 12, 4);
	expect("player dialog size 64, user -1", size == 64 && user == -1 && pd[8] == 0 && pd[63] == 0, 1);
	expect("launch player dialog null", sceSystemServiceLaunchPlayerDialog(NULL), E_PARAM);
	expect("hide splash", sceSystemServiceHideSplashScreen(), 0);

	expect("LoadExec null path", sceSystemServiceLoadExec(NULL, NULL), E_PARAM);
	expect("LoadExec empty path", sceSystemServiceLoadExec("", NULL), E_PARAM);
	g_settled = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_settled == MAP_FAILED)
		g_settled = NULL;
	expect("the settle count's shared page", g_settled != NULL, 1);
	if (g_settled)
		*g_settled = 0;
	expect("LoadExec \"exit\": ends with 0, no atexit handler", child_status("exit", NULL), 0);
	expect("LoadExec \"exit\": settles the GPU queues once (fix A)", g_settled ? (long long)*g_settled : -1, 1);
	if (g_settled)
		*g_settled = 0;
	expect("control: LoadExec of another executable stops, settles nothing here",
	       child_status("/app0/other.elf", NULL), 7);
	expect("control: ... nothing settled by the library", g_settled ? (long long)*g_settled : -1, 0);
	const char *const args[] = { "--mode=a", NULL };
	expect("LoadExec another executable: the run stops (7)",
	       child_status("/app0/other.bin", args), 7);
	expect("LoadExec another, no list: stops", child_status("/app0/eboot.bin", NULL), 7);

	/* control: the refused parameter expected to answer must be seen as wrong */
	int before = g_bad;
	printf("[system] control (must fail):\n");
	expect("control: parameter 7 answers", sceSystemServiceParamGetInt(7, &v), 0);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[system] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	/* control 2: the child check sees an exit that runs the atexit handler */
	expect("control 2: exit(0) runs the handler (9)", child_status(NULL, NULL), 9);
	printf("[system] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
