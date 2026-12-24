// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/msg_dialog.c against research/libSceMsgDialog-spec.md.
 * The test plays the launcher on the dialog page (libs/dialog_page.h on a second mapping of the same
 * memfd, the launcher's rules shell/launcher/dialog_host.h with every kind shown): each request the
 * library writes is taken by those rules and answered by the pad's actions (move, choose, Back), or
 * written raw where the case needs an answer the rules never write. Checked: the titles' sequences
 * (the spec, "How the titles call it"), every state rule and error code of the `.native` source
 * (the proposal's Amendment 2 "Facts": AnyPS5 6c1efc7 libSceMsgDialog.native/Export.cpp:15-21,
 * :53-84, :97-113), the request's fields (kind 3, mode, type, the message cut at its NUL), the
 * button ids and Back per type (10A), the result, Close and Terminate through abort_seq, the bar
 * block (SetValue, Inc adding and stopping at 100 with the whole value written, SetMsg), the
 * launcher's refusal and every named stop, each in a forked child that must stop at the call under
 * test (armed). Every case runs in its own child (a fresh library); the counts are shared. Run by
 * `make -C system check`, also against msg_dialog.c built with MSG_DIALOG_MUTATION 1..N, each of
 * which must fail here. Exit 0 = every expectation held.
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
int sceMsgDialogInitialize(void);
int sceMsgDialogOpen(const void *param);
int sceMsgDialogUpdateStatus(void);
int sceMsgDialogGetStatus(void);
int sceMsgDialogGetResult(void *result);
int sceMsgDialogClose(void);
int sceMsgDialogTerminate(void);
int sceMsgDialogProgressBarSetValue(int32_t target, uint32_t rate);
int sceMsgDialogProgressBarInc(int32_t target, uint32_t delta);
int sceMsgDialogProgressBarSetMsg(int32_t target, const char *msg);

/* libSceMsgDialog/Export.cpp:18-21; .native Export.cpp:15-21 */
#define NONE 0
#define INITIALIZED 1
#define RUNNING 2
#define FINISHED 3
#define NOT_INITIALIZED     ((int)0x80B80003u)
#define ALREADY_INITIALIZED ((int)0x80B80004u)
#define NOT_FINISHED        ((int)0x80B80005u)
#define NOT_RUNNING         ((int)0x80B8000Bu)
#define ARG_NULL            ((int)0x80B8000Du)

/* MsgDialogParam.hpp:55-71: mode @0x38, userMsgParam @0x40 (buttonType @0, message @8); titles A's
 * and F's Open call sites (the spec): 0x88 bytes, base size 0x30 @0, size 0x88 @0x30, the progress
 * bar parameter @0x48 (bar type @0, message @8), the system message parameter @0x50, user id @0x58 */
struct user_msg { int32_t button_type; int32_t pad; const char *msg; const void *buttons; uint8_t rest[0x18]; };
struct bar_param { int32_t bar_type; int32_t pad; const char *msg; uint8_t rest[0x40]; };
_Static_assert(sizeof(struct user_msg) == 0x30 && sizeof(struct bar_param) == 0x50, "the titles' sizes");
/* button type 9's labels, as titles A, E and F build them at their Open call sites (the spec, "Type
 * 9"): 0x30 bytes zeroed, the first label's pointer @0, the second's @8 */
struct labels { const char *l[2]; uint8_t reserved[32]; };
_Static_assert(sizeof(struct labels) == 0x30, "the titles zero 0x30 bytes");
/* mode 3's block @0x50, as titles A, E and F build it: 0x24 bytes, the type @0, the rest 0 */
struct sys_param { int32_t type; uint8_t reserved[32]; };
_Static_assert(sizeof(struct sys_param) == 0x24, "the titles' size");
struct result { int32_t mode, result, button_id; uint8_t reserved[32]; };
_Static_assert(sizeof(struct result) == 44, "SceTypes.hpp:1400-1405");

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
	int fd = memfd_create("ariel-msg-dialog-test", 0);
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

/* a dialog's parameter as titles A and F build it (the test's own buffers, the rest 0) */
static uint8_t g_param[0x88];
static struct user_msg g_um;
static struct bar_param g_bp;
static struct sys_param g_sp;
static char g_text[2048];
static void set_ptr(uint32_t at, const void *v) { memcpy(g_param + at, &v, sizeof v); }
static void base_param(int32_t mode, int32_t user)
{
	memset(g_param, 0, sizeof g_param);
	const uint64_t base = 0x30, size = 0x88;
	memcpy(g_param, &base, 8);
	memcpy(g_param + 0x30, &size, 8);
	memcpy(g_param + 0x38, &mode, 4);
	memcpy(g_param + 0x58, &user, 4);
}
static const void *user_param(int32_t type, const char *msg)
{
	base_param(1, 0);
	set_ptr(0x40, &g_um);
	memset(&g_um, 0, sizeof g_um);
	g_um.button_type = type;
	memset(g_text, 'z', sizeof g_text);
	if (msg) {
		memcpy(g_text, msg, strlen(msg) + 1);
		g_um.msg = g_text;
	} else
		g_um.msg = NULL;
	return g_param;
}
static int open_user(int32_t type, const char *msg) { return sceMsgDialogOpen(user_param(type, msg)); }
static const void *bar_param(const char *msg, int32_t user)
{
	base_param(2, user);
	set_ptr(0x48, &g_bp);
	memset(&g_bp, 0, sizeof g_bp);
	if (msg) {
		snprintf(g_text, sizeof g_text, "%s", msg);
		g_bp.msg = g_text;
	}
	return g_param;
}
static int open_bar(const char *msg, int32_t user) { return sceMsgDialogOpen(bar_param(msg, user)); }
static const void *sys_param(int32_t type, int32_t user)
{
	base_param(3, user);
	set_ptr(0x50, &g_sp);
	memset(&g_sp, 0, sizeof g_sp);
	g_sp.type = type;
	return g_param;
}
/* a parameter of a mode no source gives, no sub-parameter set (so only the mode is wrong) */
static const void *mode_param(int32_t mode)
{
	base_param(mode, 0);
	return g_param;
}

static struct result get_result(int *ret)
{
	struct result r;
	memset(&r, 0xcd, sizeof r);
	*ret = sceMsgDialogGetResult(&r);
	return r;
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

/* one mode 1 dialog of type `type`, the launcher's actions `acts` (NULL-terminated by -1), then the
 * result: whether it finished with result 0 and `id` */
static void one_dialog(const char *what, int32_t type, const int *acts, int32_t id)
{
	char w[200];
	snprintf(w, sizeof w, "%s: Open", what);
	expect(w, open_user(type, "Save?"), 0);
	snprintf(w, sizeof w, "%s: opened", what);
	expect(w, dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	int ended = 0;
	for (const int *a = acts; *a >= 0; a++)
		ended = dlg_host_msg_act(&g_h, g_l, (enum dlg_msg_act)*a);
	snprintf(w, sizeof w, "%s: the launcher ended it", what);
	expect(w, ended, 1);
	snprintf(w, sizeof w, "%s: finished", what);
	expect(w, sceMsgDialogUpdateStatus(), FINISHED);
	int ret;
	struct result r = get_result(&ret);
	snprintf(w, sizeof w, "%s: GetResult", what);
	expect(w, ret, 0);
	snprintf(w, sizeof w, "%s: mode written 0 (the zeroed record, .native :58-61)", what);
	expect(w, r.mode, 0);
	snprintf(w, sizeof w, "%s: result", what);
	expect(w, r.result, 0);
	snprintf(w, sizeof w, "%s: button id", what);
	expect(w, r.button_id, id);
	snprintf(w, sizeof w, "%s: the 32 reserved bytes written 0", what);
	int nz = 0;
	for (unsigned i = 0; i < sizeof r.reserved; i++)
		nz += r.reserved[i] != 0;
	expect(w, nz, 0);
}

/* --------------------------------------- the cases --------------------------------------- */

/* the status machine and the request */
static void c_sequence(void)
{
	expect("UpdateStatus before Initialize", sceMsgDialogUpdateStatus(), NONE);
	expect("GetStatus before Initialize", sceMsgDialogGetStatus(), NONE);
	expect("Initialize", sceMsgDialogInitialize(), 0);
	expect("UpdateStatus initialized", sceMsgDialogUpdateStatus(), INITIALIZED);
	expect("Open", open_user(ARIEL_MSG_BUTTONS_YES_NO, "Overwrite the save?"), 0);
	expect("UpdateStatus running", sceMsgDialogUpdateStatus(), RUNNING);
	expect("GetStatus running", sceMsgDialogGetStatus(), RUNNING);
	int ret;
	get_result(&ret);
	expect("GetResult while running", ret, NOT_FINISHED);
	/* the launcher's view */
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("kind", g_h.kind, ARIEL_DLG_KIND_MESSAGE);
	expect("mode", g_h.mode, 1);
	expect("button_type", g_h.button_type, ARIEL_MSG_BUTTONS_YES_NO);
	expect("msg_len: up to the NUL", g_h.msg_len, strlen("Overwrite the save?"));
	expect("msg", memcmp(g_h.msg, "Overwrite the save?", g_h.msg_len), 0);
	expect("two buttons", g_h.buttons, 2);
	expect("still running before the answer", sceMsgDialogGetStatus(), RUNNING);
	dlg_host_msg_act(&g_h, g_l, DLG_MSG_NEXT);
	expect("the player chose No", dlg_host_msg_act(&g_h, g_l, DLG_MSG_CHOOSE), 1);
	expect("GetStatus finished", sceMsgDialogGetStatus(), FINISHED);
	struct result r = get_result(&ret);
	expect("GetResult", ret, 0);
	expect("result OK", r.result, 0);
	expect("No is button 2", r.button_id, 2);
	expect("mode written 0", r.mode, 0);
	expect("Close when finished", sceMsgDialogClose(), NOT_RUNNING);
	expect("Terminate", sceMsgDialogTerminate(), 0);
	expect("UpdateStatus after Terminate", sceMsgDialogUpdateStatus(), NONE);
	expect("Initialize again", sceMsgDialogInitialize(), 0);
}

/* the buttons by type and Back (MsgDialogRequest.hpp:16-44; 10A) */
static void c_buttons(void)
{
	sceMsgDialogInitialize();
	const int ok[] = { DLG_MSG_CHOOSE, -1 }, back[] = { DLG_MSG_BACK, -1 };
	const int second[] = { DLG_MSG_NEXT, DLG_MSG_CHOOSE, -1 }, first[] = { DLG_MSG_PREV, DLG_MSG_CHOOSE, -1 };
	one_dialog("OK, chosen", ARIEL_MSG_BUTTONS_OK, ok, 1);
	one_dialog("OK, Back answers OK (10A)", ARIEL_MSG_BUTTONS_OK, back, 1);
	one_dialog("Yes / No, Yes", ARIEL_MSG_BUTTONS_YES_NO, ok, 1);
	one_dialog("Yes / No, No", ARIEL_MSG_BUTTONS_YES_NO, second, 2);
	one_dialog("Yes / No, Back is No", ARIEL_MSG_BUTTONS_YES_NO, back, 2);
	one_dialog("OK / Cancel, OK", ARIEL_MSG_BUTTONS_OK_CANCEL, ok, 1);
	one_dialog("OK / Cancel, Cancel", ARIEL_MSG_BUTTONS_OK_CANCEL, second, 2);
	one_dialog("OK / Cancel, Back is Cancel", ARIEL_MSG_BUTTONS_OK_CANCEL, back, 2);
	one_dialog("Yes / No focus No, chosen at once", ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, ok, 2);
	one_dialog("Yes / No focus No, Yes", ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, first, 1);
	one_dialog("Yes / No focus No, Back is No", ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, back, 2);
}

/* None (type 2): only the title closes it; Close: abort_seq, finished, the button id Open set (1) */
static void c_close(void)
{
	sceMsgDialogInitialize();
	expect("Close when initialized", sceMsgDialogClose(), NOT_RUNNING);
	/* a dialog answered 2, so a later Close-ended one shows Open's reset */
	const int no[] = { DLG_MSG_NEXT, DLG_MSG_CHOOSE, -1 };
	one_dialog("Yes / No, No", ARIEL_MSG_BUTTONS_YES_NO, no, 2);
	expect("Open None", open_user(ARIEL_MSG_BUTTONS_NONE, "Please wait"), 0);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("no buttons", g_h.buttons, 0);
	expect("Back does nothing", dlg_host_msg_act(&g_h, g_l, DLG_MSG_BACK), 0);
	const uint32_t seq = g_h.cur;
	expect("running", sceMsgDialogUpdateStatus(), RUNNING);
	expect("Close", sceMsgDialogClose(), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished", sceMsgDialogUpdateStatus(), FINISHED);
	int ret;
	struct result r = get_result(&ret);
	expect("GetResult after Close", ret, 0);
	expect("result after Close", r.result, 0);
	expect("button id after Close: Open's 1", r.button_id, 1);
	expect("Close twice", sceMsgDialogClose(), NOT_RUNNING);
	/* Terminate while running closes it */
	open_user(ARIEL_MSG_BUTTONS_OK, "x");
	dlg_host_poll(&g_h, g_l, &g_k);
	const uint32_t seq2 = g_h.cur;
	expect("Terminate while running", sceMsgDialogTerminate(), 0);
	expect("Terminate aborts", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq2);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
}

/* a second Open while one is up (.native :71-84): the old one closed, the new one shown, no busy */
static void c_reopen(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_OK, "first");
	dlg_host_poll(&g_h, g_l, &g_k);
	const uint32_t first = g_h.cur;
	expect("a second Open while running", open_user(ARIEL_MSG_BUTTONS_OK_CANCEL, "second"), 0);
	expect("the first aborted", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), first);
	expect("the launcher shows the second", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("its type", g_h.button_type, ARIEL_MSG_BUTTONS_OK_CANCEL);
	expect("its message", g_h.msg_len == 6 && !memcmp(g_h.msg, "second", 6), 1);
	expect("an answer of the first is not taken", sceMsgDialogUpdateStatus(), RUNNING);
	dlg_host_msg_act(&g_h, g_l, DLG_MSG_NEXT);
	dlg_host_msg_act(&g_h, g_l, DLG_MSG_CHOOSE);
	int ret;
	struct result r = get_result(&ret);
	expect("the second's answer", r.button_id, 2);
	expect("Open from finished", open_user(ARIEL_MSG_BUTTONS_OK, "third"), 0);
	expect("running again", sceMsgDialogUpdateStatus(), RUNNING);
	get_result(&ret);
	expect("GetResult on the new one", ret, NOT_FINISHED);
}

/* the message: cut at its NUL, at most 1024 bytes (MsgDialogParam.hpp:29, :71); UTF-8 as given (8A) */
static void c_message(void)
{
	sceMsgDialogInitialize();
	user_param(0, "x");
	memset(g_text, 'a', sizeof g_text);     /* no NUL in the first 2048 bytes */
	sceMsgDialogOpen(g_param);
	expect("no NUL: 1024 bytes", g_l->msg_len, 1024);
	expect("the bytes", g_l->msg[0] == 'a' && g_l->msg[1023] == 'a', 1);
	open_user(0, "caf\xc3\xa9");
	expect("UTF-8 as given: length", g_l->msg_len, 5);
	expect("UTF-8 as given: bytes", memcmp(g_l->msg, "caf\xc3\xa9", 5), 0);
	open_user(0, "");
	expect("an empty message", g_l->msg_len, 0);
}

/* mode 3, type 6 (amendment 6), as title E asks it: Initialize, UpdateStatus, Open, polled until the
 * player answers, GetResult, Terminate; twice (OK, then Back), as it asks again at each visit to the
 * tab; then an ordinary message, which must not carry the type */
static void c_system(void)
{
	for (int i = 0; i < 2; i++) {
		expect("mode 3: Initialize", sceMsgDialogInitialize(), 0);
		expect("mode 3: initialized", sceMsgDialogUpdateStatus(), INITIALIZED);
		expect("mode 3: Open", sceMsgDialogOpen(sys_param(6, 0x10000000)), 0);
		expect("mode 3: running", sceMsgDialogUpdateStatus(), RUNNING);
		expect("mode 3: the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
		expect("mode 3: kind 3", g_h.kind, ARIEL_DLG_KIND_MESSAGE);
		expect("mode 3: the mode", g_h.mode, 3);
		expect("mode 3: the type", g_h.sys_type, 6);
		expect("mode 3: the user id @0x58", g_h.user, 0x10000000);
		expect("mode 3: button_type 0, no message", g_h.button_type == 0 && g_h.msg_len == 0, 1);
		expect("mode 3: one button, focused", g_h.buttons == 1 && g_h.focus == 0, 1);
		dlg_host_poll(&g_h, g_l, &g_k);
		expect("mode 3: running until the player answers", sceMsgDialogUpdateStatus(), RUNNING);
		int ret;
		get_result(&ret);
		expect("mode 3: GetResult while up", ret, NOT_FINISHED);
		expect("mode 3: OK, then Back, ends it", dlg_host_msg_act(&g_h, g_l, i ? DLG_MSG_BACK : DLG_MSG_CHOOSE), 1);
		expect("mode 3: finished", sceMsgDialogUpdateStatus(), FINISHED);
		struct result r = get_result(&ret);
		expect("mode 3: GetResult", ret, 0);
		expect("mode 3: result 0", r.result, 0);
		expect("mode 3: button id 1", r.button_id, 1);
		expect("mode 3: mode written 0", r.mode, 0);
		expect("mode 3: Terminate", sceMsgDialogTerminate(), 0);
		expect("mode 3: none", sceMsgDialogUpdateStatus(), NONE);
	}
	sceMsgDialogInitialize();
	sceMsgDialogOpen(sys_param(6, 0x10000000));
	expect("a message after mode 3: Open", open_user(ARIEL_MSG_BUTTONS_OK, "x"), 0);
	expect("a message after mode 3: no system type on the page", g_l->sys_type, 0);
	expect("a message after mode 3: shown", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("a message after mode 3: mode 1, no type", g_h.mode == 1 && g_h.sys_type == 0, 1);
}

static void c_errors(void)
{
	expect("Open before Initialize", open_user(0, "x"), NOT_INITIALIZED);
	expect("no request", g_l->req_seq, 0);
	int ret;
	get_result(&ret);
	expect("GetResult before Initialize", ret, NOT_INITIALIZED);
	expect("GetResult NULL before Initialize: the status first", sceMsgDialogGetResult(NULL), NOT_INITIALIZED);
	expect("Close before Initialize", sceMsgDialogClose(), NOT_RUNNING);
	expect("Terminate before Initialize", sceMsgDialogTerminate(), NOT_INITIALIZED);
	expect("SetValue before Initialize", sceMsgDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("Inc before Initialize", sceMsgDialogProgressBarInc(0, 1), NOT_RUNNING);
	expect("SetMsg before Initialize", sceMsgDialogProgressBarSetMsg(0, "x"), NOT_RUNNING);
	expect("Initialize", sceMsgDialogInitialize(), 0);
	expect("Initialize twice", sceMsgDialogInitialize(), ALREADY_INITIALIZED);
	expect("Open NULL", sceMsgDialogOpen(NULL), ARG_NULL);
	expect("no request on NULL", g_l->req_seq, 0);
	get_result(&ret);
	expect("GetResult initialized", ret, NOT_FINISHED);
	expect("SetValue initialized", sceMsgDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("Inc initialized", sceMsgDialogProgressBarInc(0, 1), NOT_RUNNING);
	expect("SetMsg initialized", sceMsgDialogProgressBarSetMsg(0, "x"), NOT_RUNNING);
	const int ok[] = { DLG_MSG_CHOOSE, -1 };
	one_dialog("finished", 0, ok, 1);
	expect("GetResult NULL when finished", sceMsgDialogGetResult(NULL), ARG_NULL);
	expect("SetValue finished", sceMsgDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	expect("still finished", sceMsgDialogGetStatus(), FINISHED);
	open_user(0, "y");
	expect("GetResult NULL while running: NULL first", sceMsgDialogGetResult(NULL), ARG_NULL);
	expect("still running", sceMsgDialogGetStatus(), RUNNING);
}

/* the named stops */
static void s_no_page(void) { make_page(0); sceMsgDialogInitialize(); ARM(); open_user(0, "x"); }
/* mode 3: the types title E's code also holds (0, 4), a NULL block, a byte set after the type */
static void s_sys_type0(void) { sceMsgDialogInitialize(); sys_param(0, -1); ARM(); sceMsgDialogOpen(g_param); }
static void s_sys_type4(void) { sceMsgDialogInitialize(); sys_param(4, 1); ARM(); sceMsgDialogOpen(g_param); }
static void s_sys_null(void) { sceMsgDialogInitialize(); sys_param(6, 1); set_ptr(0x50, NULL); ARM(); sceMsgDialogOpen(g_param); }
/* one byte at a time, so a check that reads only some of the 32 is seen */
static unsigned g_sys_byte;
static void s_sys_reserved(void)
{
	sceMsgDialogInitialize();
	sys_param(6, 1);
	g_sp.reserved[g_sys_byte] = 1;
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_mode0(void) { sceMsgDialogInitialize(); ARM(); sceMsgDialogOpen(mode_param(0)); }
static void s_mode4(void) { sceMsgDialogInitialize(); ARM(); sceMsgDialogOpen(mode_param(4)); }
static void s_null_user(void)
{
	sceMsgDialogInitialize();
	user_param(0, "x");
	memset(g_param + 0x40, 0, 8);
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_null_msg(void) { sceMsgDialogInitialize(); ARM(); open_user(0, NULL); }
static void s_refused(void)
{
	sceMsgDialogInitialize();
	dlg_host_init(&g_h, DLG_SHOWS_KEYBOARD, 0);     /* a launcher whose rules show only the keyboards */
	open_user(0, "x");
	expect("the launcher refuses", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_refused_mode2(void)
{
	sceMsgDialogInitialize();
	dlg_host_init(&g_h, DLG_SHOWS_KEYBOARD, 0);
	open_bar("x", 0);
	expect("the launcher refuses the bar", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM();
	sceMsgDialogProgressBarSetValue(0, 1);
}
static void s_type5(void) { sceMsgDialogInitialize(); ARM(); open_user(5, "x"); }
/* type 9: a dialog with the title's two labels (amendment 3, 11A, 12A), as E builds it */
static struct labels g_lb;
static char g_lab[2][512];
static const void *labels_param(const char *msg, const char *l0, const char *l1)
{
	user_param(ARIEL_MSG_BUTTONS_LABELS, msg);
	memset(&g_lb, 0, sizeof g_lb);
	memset(g_lab, 'q', sizeof g_lab);       /* bytes after each NUL that must not reach the page */
	const char *const in[2] = { l0, l1 };
	for (int i = 0; i < 2; i++)
		if (in[i]) {
			memcpy(g_lab[i], in[i], strlen(in[i]) + 1);
			g_lb.l[i] = g_lab[i];
		}
	g_um.buttons = &g_lb;
	return g_param;
}
/* one type 9 dialog with labels l0 and l1: the request the launcher sees, the answer of `acts`, the
 * button id GetResult gives */
static void one_labels(const char *what, const char *l0, const char *l1, const int *acts, int32_t id)
{
	char w[200];
	snprintf(w, sizeof w, "%s: Open", what);
	expect(w, sceMsgDialogOpen(labels_param("Quit to the title screen?", l0, l1)), 0);
	snprintf(w, sizeof w, "%s: opened", what);
	expect(w, dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	snprintf(w, sizeof w, "%s: kind 3", what);
	expect(w, g_h.kind, ARIEL_DLG_KIND_MESSAGE);
	snprintf(w, sizeof w, "%s: mode 1", what);
	expect(w, g_h.mode, 1);
	snprintf(w, sizeof w, "%s: type 9", what);
	expect(w, g_h.button_type, ARIEL_MSG_BUTTONS_LABELS);
	snprintf(w, sizeof w, "%s: the message", what);
	expect(w, g_h.msg_len == 25 && !memcmp(g_h.msg, "Quit to the title screen?", 25), 1);
	snprintf(w, sizeof w, "%s: the first label (@0) on the page", what);
	expect(w, strcmp(g_l->btn_label[0], l0), 0);
	snprintf(w, sizeof w, "%s: the second label (@8) on the page", what);
	expect(w, strcmp(g_l->btn_label[1], l1), 0);
	snprintf(w, sizeof w, "%s: the launcher's first label", what);
	expect(w, strcmp(dlg_host_label(&g_h, 0), l0), 0);
	snprintf(w, sizeof w, "%s: two buttons", what);
	expect(w, g_h.buttons, 2);
	int ended = 0;
	for (const int *a = acts; *a >= 0; a++)
		ended = dlg_host_msg_act(&g_h, g_l, (enum dlg_msg_act)*a);
	snprintf(w, sizeof w, "%s: the launcher ended it", what);
	expect(w, ended, 1);
	snprintf(w, sizeof w, "%s: finished", what);
	expect(w, sceMsgDialogUpdateStatus(), FINISHED);
	int ret;
	struct result r = get_result(&ret);
	snprintf(w, sizeof w, "%s: GetResult", what);
	expect(w, ret, 0);
	snprintf(w, sizeof w, "%s: result 0", what);
	expect(w, r.result, 0);
	snprintf(w, sizeof w, "%s: button id", what);
	expect(w, r.button_id, id);
}
static void c_type9(void)
{
	sceMsgDialogInitialize();
	const int ok[] = { DLG_MSG_CHOOSE, -1 }, back[] = { DLG_MSG_BACK, -1 };
	const int second[] = { DLG_MSG_NEXT, DLG_MSG_CHOOSE, -1 };
	one_labels("type 9, the first label", "Retry", "Quit", ok, 1);
	one_labels("type 9, the second label", "Retry", "Quit", second, 2);
	one_labels("type 9, Back is the second (12A)", "Retry", "Quit", back, 2);
	one_labels("type 9, UTF-8 labels as given", "Reintentar", "Sair do jogo \xc3\xa9", second, 2);
	/* a later request of another type clears the labels on the page (dialog_page.h) */
	expect("type 3 after type 9", open_user(ARIEL_MSG_BUTTONS_OK_CANCEL, "x"), 0);
	expect("its labels cleared", !g_l->btn_label[0][0] && !g_l->btn_label[1][0], 1);
	expect("type 3 shown", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
}
/* a label of more than 127 bytes: cut to 127 at most, never inside a UTF-8 character (Ariel's rule,
 * the spec "Type 9"); 127 bytes kept whole */
static void c_type9_long(void)
{
	char l0[300], l1[300], want0[128], want1[128];
	memset(l0, 'a', 126);
	memcpy(l0 + 126, "\xc3\xa9", 2);            /* bytes 126, 127: a character the cut at 127 would split */
	memset(l0 + 128, 'b', 100);
	l0[228] = 0;
	memset(want0, 'a', 126);
	want0[126] = 0;
	memset(l1, 'c', 127);                   /* exactly 127: kept whole */
	l1[127] = 0;
	memcpy(want1, l1, 128);
	sceMsgDialogInitialize();
	expect("long labels: Open", sceMsgDialogOpen(labels_param("x", l0, l1)), 0);
	expect("a long label cut before the split character", strcmp(g_l->btn_label[0], want0), 0);
	expect("a 127-byte label whole", strcmp(g_l->btn_label[1], want1), 0);
	expect("the launcher shows them", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	memset(l1, 'd', 299);
	l1[299] = 0;
	sceMsgDialogClose();
	expect("an ASCII label of 299 bytes: Open", sceMsgDialogOpen(labels_param("x", "ok", l1)), 0);
	expect("cut to 127", strlen(g_l->btn_label[1]), 127);
}
static void s_type9_null_labels(void)
{
	sceMsgDialogInitialize();
	labels_param("x", "A", "B");
	g_um.buttons = NULL;
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_type9_null_label(void) { sceMsgDialogInitialize(); labels_param("x", "A", NULL); ARM(); sceMsgDialogOpen(g_param); }
static void s_type9_reserved(void)
{
	sceMsgDialogInitialize();
	labels_param("x", "A", "B");
	g_lb.reserved[31] = 1;
	ARM();
	sceMsgDialogOpen(g_param);
}
/* an empty label: the library passes it, the launcher refuses it (11A), the next call stops (end 3) */
static void s_type9_empty(void)
{
	sceMsgDialogInitialize();
	expect("an empty label: Open", sceMsgDialogOpen(labels_param("x", "", "B")), 0);
	expect("the launcher refuses an empty label", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_REFUSED);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_type10(void)
{
	sceMsgDialogInitialize();
	labels_param("x", "A", "B");
	g_um.button_type = 10;
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_labels(void)
{
	static const char *labels[2] = { "A", "B" };
	sceMsgDialogInitialize();
	user_param(1, "x");
	g_um.buttons = labels;
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_size_60(void)
{
	sceMsgDialogInitialize();
	user_param(0, "x");
	const uint64_t size = 0x60;
	memcpy(g_param + 0x30, &size, 8);
	ARM();
	sceMsgDialogOpen(g_param);
}
static void s_mode1_bar_set(void) { sceMsgDialogInitialize(); user_param(0, "x"); set_ptr(0x48, &g_bp); ARM(); sceMsgDialogOpen(g_param); }
static void s_mode1_sys_set(void) { sceMsgDialogInitialize(); user_param(0, "x"); set_ptr(0x50, &g_bp); ARM(); sceMsgDialogOpen(g_param); }
static void s_mode2_user_set(void) { sceMsgDialogInitialize(); bar_param("x", 0); set_ptr(0x40, &g_um); ARM(); sceMsgDialogOpen(g_param); }
static void s_bar_null(void) { sceMsgDialogInitialize(); bar_param("x", 0); set_ptr(0x48, NULL); ARM(); sceMsgDialogOpen(g_param); }
static void s_bar_msg_null(void) { sceMsgDialogInitialize(); ARM(); open_bar(NULL, 0); }
static void s_bar_type1(void) { sceMsgDialogInitialize(); bar_param("x", 0); g_bp.bar_type = 1; ARM(); sceMsgDialogOpen(g_param); }
static void s_rate_101(void) { sceMsgDialogInitialize(); open_bar("x", 0); ARM(); sceMsgDialogProgressBarSetValue(0, 101); }
static void s_set_target1(void) { sceMsgDialogInitialize(); open_bar("x", 0); ARM(); sceMsgDialogProgressBarSetValue(1, 10); }
static void s_inc_target1(void) { sceMsgDialogInitialize(); open_bar("x", 0); ARM(); sceMsgDialogProgressBarInc(1, 10); }
static void s_msg_target1(void) { sceMsgDialogInitialize(); open_bar("x", 0); ARM(); sceMsgDialogProgressBarSetMsg(1, "y"); }
static void s_setmsg_null(void) { sceMsgDialogInitialize(); open_bar("x", 0); ARM(); sceMsgDialogProgressBarSetMsg(0, NULL); }
static void s_refused_result(void)
{
	sceMsgDialogInitialize();
	dlg_host_init(&g_h, DLG_SHOWS_KEYBOARD, 0);
	open_user(0, "x");
	dlg_host_poll(&g_h, g_l, &g_k);
	struct result r;
	ARM();
	sceMsgDialogGetResult(&r);
}
static void s_canceled(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_YES_NO, "x");
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_CANCELED, 2);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_end_unknown(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_OK, "x");
	ariel_dialog_answer_button(g_l, g_l->req_seq, 7, 1);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_button_3(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_YES_NO, "x");
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_OK, 3);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_button_2_of_ok(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_OK, "x");
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_OK, 2);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_answer_none(void)
{
	sceMsgDialogInitialize();
	open_user(ARIEL_MSG_BUTTONS_NONE, "x");
	ariel_dialog_answer_button(g_l, g_l->req_seq, ARIEL_DLG_END_OK, 1);
	ARM();
	sceMsgDialogUpdateStatus();
}
static void s_bar_mode1(void) { sceMsgDialogInitialize(); open_user(0, "x"); ARM(); sceMsgDialogProgressBarSetValue(0, 10); }
static void s_inc_mode1(void) { sceMsgDialogInitialize(); open_user(0, "x"); ARM(); sceMsgDialogProgressBarInc(0, 10); }
static void s_msg_mode1(void) { sceMsgDialogInitialize(); open_user(0, "x"); ARM(); sceMsgDialogProgressBarSetMsg(0, "y"); }
static void s_page_busy(void)
{
	sceMsgDialogInitialize();
	ariel_dialog_request(g_l, ARIEL_DLG_KIND_TEXT, 10, 0, NULL, 0);     /* an IME dialog's request up */
	ARM();
	open_user(0, "x");
}

/* the bar block as the launcher reads it: whole, of the request up */
static void see_bar(const char *what, uint32_t rate, const char *msg)
{
	char w[200];
	uint32_t seq = 0, req = 0, v = 0, n = 0;
	static uint8_t buf[ARIEL_DIALOG_MSG_MAX];
	snprintf(w, sizeof w, "%s: the bar block whole", what);
	expect(w, ariel_dialog_bar_read(g_l, &seq, &req, &v, buf, &n), 1);
	snprintf(w, sizeof w, "%s: bar_req is the dialog's request", what);
	expect(w, req, __atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE));
	snprintf(w, sizeof w, "%s: rate", what);
	expect(w, v, rate);
	snprintf(w, sizeof w, "%s: message", what);
	expect(w, n == strlen(msg) && !memcmp(buf, msg, n), 1);
}

/* a progress bar (mode 2): the opening text, SetValue, Inc (adds, stops at 100, the whole value
 * written), SetMsg (the rate kept), the launcher's view, Close */
static void c_bar(void)
{
	sceMsgDialogInitialize();
	expect("Open a bar", open_bar("Installing", 0x10001), 0);
	expect("running", sceMsgDialogUpdateStatus(), RUNNING);
	expect("the launcher opens it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_OPENED);
	expect("kind", g_h.kind, ARIEL_DLG_KIND_MESSAGE);
	expect("mode 2", g_h.mode, 2);
	expect("the user id @0x58", g_h.user, 0x10001);
	expect("the opening text", g_h.msg_len == 10 && !memcmp(g_h.msg, "Installing", 10), 1);
	expect("no buttons", g_h.buttons, 0);
	expect("Back does nothing", dlg_host_msg_act(&g_h, g_l, DLG_MSG_BACK), 0);
	expect("no bar block before a bar call", g_l->bar_seq, 0);
	expect("SetValue 10", sceMsgDialogProgressBarSetValue(0, 10), 0);
	see_bar("SetValue 10", 10, "Installing");
	dlg_host_poll(&g_h, g_l, &g_k);
	expect("the launcher shows rate 10", g_h.bar_rate, 10);
	expect("Inc 5", sceMsgDialogProgressBarInc(0, 5), 0);
	see_bar("Inc 5", 15, "Installing");
	expect("Inc 90", sceMsgDialogProgressBarInc(0, 90), 0);
	see_bar("Inc 90 stops at 100", 100, "Installing");
	expect("SetMsg", sceMsgDialogProgressBarSetMsg(0, "Copying"), 0);
	see_bar("SetMsg keeps the rate", 100, "Copying");
	dlg_host_poll(&g_h, g_l, &g_k);
	uint32_t n = 0;
	const uint8_t *t = dlg_host_msg_text(&g_h, &n);
	expect("the launcher shows the new text", n == 7 && !memcmp(t, "Copying", 7), 1);
	expect("SetValue 0", sceMsgDialogProgressBarSetValue(0, 0), 0);
	see_bar("SetValue 0", 0, "Copying");
	expect("SetValue 100", sceMsgDialogProgressBarSetValue(0, 100), 0);
	see_bar("SetValue 100", 100, "Copying");
	sceMsgDialogProgressBarSetValue(0, 40);
	expect("Inc by the largest delta", sceMsgDialogProgressBarInc(0, 0xffffffffu), 0);
	see_bar("Inc wraps to 100, not past", 100, "Copying");
	const uint32_t seq = g_h.cur;
	expect("still running", sceMsgDialogGetStatus(), RUNNING);
	expect("Close", sceMsgDialogClose(), 0);
	expect("abort_seq", __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE), seq);
	expect("the launcher closes it", dlg_host_poll(&g_h, g_l, &g_k), DLG_EV_CLOSED);
	expect("finished", sceMsgDialogUpdateStatus(), FINISHED);
	int ret;
	struct result r = get_result(&ret);
	expect("GetResult", ret, 0);
	expect("mode written 0", r.mode, 0);
	expect("result 0", r.result, 0);
	expect("button id 1", r.button_id, 1);
	expect("SetValue after Close", sceMsgDialogProgressBarSetValue(0, 1), NOT_RUNNING);
	/* a new bar starts at 0 with its own text */
	open_bar("Second", 0);
	sceMsgDialogProgressBarInc(0, 1);
	see_bar("a new bar starts at 0", 1, "Second");
}

/* title F's install machine: Open mode 2, UpdateStatus before each bar call, SetValue from its
 * table, Inc by 1, Close, UpdateStatus until finished, Terminate (the spec) */
static void c_title_f_bar(void)
{
	expect("Initialize", sceMsgDialogInitialize(), 0);
	expect("Open", open_bar("Installing", 1), 0);
	static const uint32_t steps[] = { 10, 21, 30, 31, 40, 41, 50, 81, 90, 91, 100 };
	uint32_t want = 0;
	for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) {
		sceMsgDialogUpdateStatus();
		expect("SetValue", sceMsgDialogProgressBarSetValue(0, steps[i]), 0);
		want = steps[i];
		if (want < 100) {
			sceMsgDialogUpdateStatus();
			expect("Inc 1", sceMsgDialogProgressBarInc(0, 1), 0);
			want++;
		}
	}
	see_bar("title F's last value", want, "Installing");
	expect("Close", sceMsgDialogClose(), 0);
	expect("finished", sceMsgDialogUpdateStatus(), FINISHED);
	expect("Terminate", sceMsgDialogTerminate(), 0);
	expect("done", sceMsgDialogUpdateStatus(), NONE);
}

static void run_bar_cases(void)
{
	run_case("a progress bar", c_bar, 0);
	run_case("title F's install bar", c_title_f_bar, 0);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_n = mmap(NULL, sizeof *g_n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_n == MAP_FAILED)
		return 9;
	run_case("the status machine and the request", c_sequence, 0);
	run_case("the buttons and Back", c_buttons, 0);
	run_case("None, Close and Terminate", c_close, 0);
	run_case("a second Open", c_reopen, 0);
	run_case("the message", c_message, 0);
	run_case("type 9, the title's two labels", c_type9, 0);
	run_case("type 9, long labels", c_type9_long, 0);
	run_case("mode 3 type 6, a system message", c_system, 0);
	run_case("the error codes", c_errors, 0);
	run_bar_cases();
	run_case("no page", s_no_page, 1);
	run_case("mode 3 type 0", s_sys_type0, 1);
	run_case("mode 3 type 4", s_sys_type4, 1);
	run_case("mode 3 with a NULL block", s_sys_null, 1);
	static const unsigned sys_bytes[] = { 0, 15, 31 };      /* the block's @4, @0x13, @0x23 */
	for (unsigned i = 0; i < sizeof sys_bytes / sizeof *sys_bytes; i++) {
		char w[80];
		g_sys_byte = sys_bytes[i];
		snprintf(w, sizeof w, "mode 3 with a non-zero byte after the type, @0x%x", 4 + g_sys_byte);
		run_case(w, s_sys_reserved, 1);
	}
	run_case("mode 0", s_mode0, 1);
	run_case("mode 4", s_mode4, 1);
	run_case("a NULL userMsgParam", s_null_user, 1);
	run_case("a NULL message", s_null_msg, 1);
	run_case("refused (kind 3 not drawn), at UpdateStatus", s_refused, 1);
	run_case("refused (mode 2 not drawn), at SetValue", s_refused_mode2, 1);
	run_case("button type 5", s_type5, 1);
	run_case("type 9 with a NULL labels pointer", s_type9_null_labels, 1);
	run_case("type 9 with a NULL label", s_type9_null_label, 1);
	run_case("type 9 with a non-zero byte after the labels", s_type9_reserved, 1);
	run_case("type 9 with an empty label, at UpdateStatus", s_type9_empty, 1);
	run_case("button type 10 with labels", s_type10, 1);
	run_case("labels with type 1", s_labels, 1);
	run_case("a parameter size of 0x60", s_size_60, 1);
	run_case("mode 1 with the bar parameter set", s_mode1_bar_set, 1);
	run_case("mode 1 with the system message parameter set", s_mode1_sys_set, 1);
	run_case("mode 2 with userMsgParam set", s_mode2_user_set, 1);
	run_case("mode 2 with a NULL bar parameter", s_bar_null, 1);
	run_case("mode 2 with a NULL message", s_bar_msg_null, 1);
	run_case("bar type 1", s_bar_type1, 1);
	run_case("SetValue 101", s_rate_101, 1);
	run_case("SetValue target 1", s_set_target1, 1);
	run_case("Inc target 1", s_inc_target1, 1);
	run_case("SetMsg target 1", s_msg_target1, 1);
	run_case("SetMsg NULL", s_setmsg_null, 1);
	run_case("refused, at GetResult", s_refused_result, 1);
	run_case("end canceled", s_canceled, 1);
	run_case("an end Ariel does not know", s_end_unknown, 1);
	run_case("button 3 of two", s_button_3, 1);
	run_case("button 2 of one", s_button_2_of_ok, 1);
	run_case("an answer to a dialog with no buttons", s_answer_none, 1);
	run_case("SetValue on mode 1", s_bar_mode1, 1);
	run_case("Inc on mode 1", s_inc_mode1, 1);
	run_case("SetMsg on mode 1", s_msg_mode1, 1);
	run_case("the page carries another request", s_page_busy, 1);
	printf("[msg_dialog] %d checks, %d bad\n", g_n->checks, g_n->bad);
	return g_n->bad ? 1 : 0;
}
