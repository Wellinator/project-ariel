// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/error_dialog.c against research/libSceErrorDialog-spec.md.
 * The test plays the launcher on the dialog page (libs/dialog_page.h on a second mapping of the same
 * memfd, the launcher's rules shell/launcher/dialog_host.h with every kind shown): each request the
 * library writes is taken by those rules and answered by the pad's OK or Back (10A: Back answers the
 * one OK). Checked: titles A's and F's sequence (Initialize, Open, UpdateStatus until finished,
 * Close, Terminate), every state rule and error code of the source (AnyPS5 libSceErrorDialog
 * Export.cpp:14-24, :48-66, :81-87, as the proposal records them), the request's fields (kind 4,
 * code, user), abort_seq on Close and Terminate, and the named stops (no page, the
 * launcher's refusal, an answer the launcher should not write), each in a forked child that must stop
 * at the call under test. Every case runs in its own child (a fresh library); the counts are shared.
 * Run by `make -C system check`, also against error_dialog.c built with ERROR_DIALOG_MUTATION 1..14,
 * each of which must fail here. Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "dialog_page.h"
#include "../shell/launcher/dialog_host.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

struct counts { int checks, bad; };
static struct counts *g_n;                      /* shared by every child */
static volatile int g_armed;                    /* the child reached the call under test */
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(g_armed ? 7 : 8);
}

void ariel_ime_dialog_page_setup(void);
int sceErrorDialogInitialize(void);
int sceErrorDialogOpen(const void *param);
int sceErrorDialogUpdateStatus(void);
int sceErrorDialogClose(void);
int sceErrorDialogTerminate(void);

/* Export.cpp:14-24 */
#define NONE 0
#define INITIALIZED 1
#define RUNNING 2
#define FINISHED 3
#define NOT_INITIALIZED     ((int)0x80ED0001u)
#define ALREADY_INITIALIZED ((int)0x80ED0002u)
#define PARAM               ((int)0x80ED0003u)
#define INVALID_STATE       ((int)0x80ED0005u)

struct param { int32_t size, error_code, user_id; uint8_t reserved[4]; };
_Static_assert(sizeof(struct param) == 16, "16");

static void expect(const char *what, long long got, long long want)
{
	__atomic_add_fetch(&g_n->checks, 1, __ATOMIC_RELAXED);
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		fflush(stdout);
		__atomic_add_fetch(&g_n->bad, 1, __ATOMIC_RELAXED);
	}
}

/* the launcher: a fresh page with its header (or none), passed in ARIEL_DIALOG_FD */
static struct ariel_dialog_page *g_l;
static struct dlg_host g_h;
static struct osk g_k;
static void make_page(int with_header)
{
	int fd = memfd_create("ariel-error-dialog-test", 0);
	g_l = fd < 0 ? NULL : ariel_dialog_page_map(fd);
	if (!g_l) {
		printf("[bad] no page\n");
		_exit(9);
	}
	if (with_header)
		ariel_dialog_page_init(g_l);
	char v[16];
	snprintf(v, sizeof v, "%d", fd);
	setenv(ARIEL_DIALOG_FD_ENV, v, 1);
	ariel_ime_dialog_page_setup();
	dlg_host_init(&g_h, DLG_SHOWS_ALL, 0);
}

static struct param prm(int32_t code, int32_t user)
{
	struct param p = { 16, code, user, { 0xa5, 0xa5, 0xa5, 0xa5 } };
	return p;
}
static int open_code(int32_t code, int32_t user)
{
	struct param p = prm(code, user);
	return sceErrorDialogOpen(&p);
}

/* every case in its own child; a stop: 7 once armed (wanted only by stop cases), 8 before */
static void run_case(const char *what, void (*body)(void), int want_stop)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_armed = 0;
		make_page(1);
		body();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	char w[160];
	snprintf(w, sizeof w, "%s: %s", what, want_stop ? "stops at the call under test" : "runs with no stop");
	expect(w, WIFEXITED(st) ? WEXITSTATUS(st) : -1, want_stop ? 7 : 0);
}
#define ARM() (g_armed = 1)

/* --------------------------------------- the cases --------------------------------------- */

/* titles A and F: Initialize, Open, UpdateStatus while the dialog is up, the player's OK, Terminate */
static void c_sequence(void)
{
	expect("UpdateStatus before Initialize", sceErrorDialogUpdateStatus(), NONE);
	expect("Initialize", sceErrorDialogInitialize(), 0);
	expect("UpdateStatus initialized", sceErrorDialogUpdateStatus(), INITIALIZED);
	expect("Open", open_code((int32_t)0x80020003u, 0x1234), 0);
	expect("UpdateStatus running", sceErrorDialogUpdateStatus(), RUNNING);
	/* the launcher sees kind 4 with the code and the user */
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("kind", g_h.kind, ARIEL_DLG_KIND_ERROR);
	expect("code", g_h.code, 0x80020003u);
	expect("user", g_h.user, 0x1234);
	expect("mode", g_h.mode, 0);
	expect("msg_len", g_h.msg_len, 0);
	expect("one OK", g_h.buttons, 1);
	expect("still running before the answer", sceErrorDialogUpdateStatus(), RUNNING);
	expect("the player's OK ends it", dlg_host_msg_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	expect("UpdateStatus finished", sceErrorDialogUpdateStatus(), FINISHED);
	expect("Close when finished", sceErrorDialogClose(), INVALID_STATE);
	/* again, from finished; Back answers the one OK (10A) */
	expect("Open from finished", open_code(0x11, 0x5678), 0);
	expect("the launcher opens the second", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("second code", g_h.code, 0x11);
	expect("second user", g_h.user, 0x5678);
	expect("Back answers OK", dlg_host_msg_act(&g_h, g_l, DLG_MSG_BACK), 1);
	expect("finished after Back", sceErrorDialogUpdateStatus(), FINISHED);
	expect("Terminate", sceErrorDialogTerminate(), 0);
	expect("UpdateStatus after Terminate", sceErrorDialogUpdateStatus(), NONE);
	expect("Initialize again", sceErrorDialogInitialize(), 0);
}

/* the title closes it (title F's Close): abort_seq, the launcher closes with no answer */
static void c_close(void)
{
	sceErrorDialogInitialize();
	expect("Close when initialized", sceErrorDialogClose(), INVALID_STATE);
	open_code(1, 1);
	dlg_host_poll(&g_h, g_l, &g_k);
	const uint32_t seq = g_h.cur;
	expect("Close while running", sceErrorDialogClose(), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished after Close", sceErrorDialogUpdateStatus(), FINISHED);
	expect("Close twice", sceErrorDialogClose(), INVALID_STATE);
	expect("Open after Close", open_code(2, 1), 0);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	const uint32_t seq2 = g_h.cur;
	expect("Terminate while running", sceErrorDialogTerminate(), 0);
	expect("Terminate aborts", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq2);
}

/* the launcher answered, the title has not polled: Open and Close read the stored status (RUNNING),
 * only UpdateStatus takes the answer (Export.cpp :48-50, :81-83 vs :70) */
static void c_unpolled(void)
{
	sceErrorDialogInitialize();
	open_code(1, 1);
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("answered by the launcher", dlg_host_msg_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	expect("Open before the poll: still running", open_code(2, 1), INVALID_STATE);
	expect("Close before the poll: still running", sceErrorDialogClose(), 0);
	expect("finished after Close", sceErrorDialogUpdateStatus(), FINISHED);
}

static void c_errors(void)
{
	expect("Open before Initialize: INVALID_STATE (:50)", open_code(1, 1), INVALID_STATE);
	expect("Open NULL before Initialize: the state first", sceErrorDialogOpen(NULL), INVALID_STATE);
	expect("Close before Initialize: INVALID_STATE (:83)", sceErrorDialogClose(), INVALID_STATE);
	expect("Terminate before Initialize", sceErrorDialogTerminate(), NOT_INITIALIZED);
	expect("no request before Initialize", g_l->req_seq, 0);
	expect("Initialize", sceErrorDialogInitialize(), 0);
	expect("Initialize twice", sceErrorDialogInitialize(), ALREADY_INITIALIZED);
	struct param p = prm(1, 1);
	p.size = 12;
	expect("Open NULL: PARAM (:52)", sceErrorDialogOpen(NULL), PARAM);
	expect("Open, size 12", sceErrorDialogOpen(&p), PARAM);
	p.size = 24;
	expect("Open, size 24", sceErrorDialogOpen(&p), PARAM);
	expect("no request on a parameter error", g_l->req_seq, 0);
	expect("still initialized", sceErrorDialogUpdateStatus(), INITIALIZED);
	expect("Open", open_code(1, 1), 0);
	expect("Open while running", open_code(2, 1), INVALID_STATE);
	expect("Open NULL while running: the state first", sceErrorDialogOpen(NULL), INVALID_STATE);
	expect("one request", g_l->req_seq, 2);
	expect("the first code kept", g_l->code, 1);
	expect("Terminate", sceErrorDialogTerminate(), 0);
	expect("Terminate twice", sceErrorDialogTerminate(), NOT_INITIALIZED);
}

/* the named stops */
static void s_no_page(void)
{
	make_page(0);
	sceErrorDialogInitialize();
	ARM();
	open_code(1, 1);
}
static void s_refused(void)
{
	sceErrorDialogInitialize();
	dlg_host_init(&g_h, DLG_SHOWS_KEYBOARD, 0);     /* a launcher whose rules show only the keyboards */
	open_code(1, 1);
	expect("the launcher refuses", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM();
	sceErrorDialogUpdateStatus();
}
static void s_bad_button(void)
{
	sceErrorDialogInitialize();
	open_code(1, 1);
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_OK, 2);
	ARM();
	sceErrorDialogUpdateStatus();
}
static void s_canceled(void)
{
	sceErrorDialogInitialize();
	open_code(1, 1);
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_CANCELED, 1);
	ARM();
	sceErrorDialogUpdateStatus();
}
/* another library's request still on the page (a message dialog running) */
static void s_page_busy(void)
{
	sceErrorDialogInitialize();
	ariel_dialog_request_msg(g_l, ARIEL_DLG_KIND_MESSAGE, 0, 1, 0, 0, (const uint8_t *)"x", 1);
	ARM();
	open_code(1, 1);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_n = mmap(NULL, sizeof *g_n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_n == MAP_FAILED)
		return 9;
	run_case("titles A and F's sequence", c_sequence, 0);
	run_case("Close and Terminate", c_close, 0);
	run_case("the error codes", c_errors, 0);
	run_case("answered, not yet polled", c_unpolled, 0);
	run_case("no page", s_no_page, 1);
	run_case("refused, at UpdateStatus", s_refused, 1);
	run_case("a button the dialog has not", s_bad_button, 1);
	run_case("end canceled", s_canceled, 1);
	run_case("the page carries another request", s_page_busy, 1);
	printf("[error_dialog] %d checks, %d bad\n", g_n->checks, g_n->bad);
	return g_n->bad ? 1 : 0;
}
