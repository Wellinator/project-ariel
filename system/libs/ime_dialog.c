// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceImeDialog: the system's text field over a title (research/libSceImeDialog-spec.md).
 * The 6 functions titles E, D and F import: Init, GetStatus, GetResult, Abort, Term,
 * GetPanelSizeExtended. The runtime side of the dialog page (sdk/PROPOSAL-ime-dialog-channel.md,
 * 1A, 2A, 3A, approved; system/libs/dialog_page.h): Init checks the parameters and writes a request
 * to the page, the launcher draws the keyboard and writes the answer, and every later call of the
 * title reads that answer without waiting for it.
 *
 * Sources, evidence level 3 (read, not copied): AnyPS5 5e58891
 * core/libs/prx/libSceImeDialog/Export.cpp:18-32 (states, end states, errors), :235-241 (Abort),
 * :255-265 (GetPanelSize, GetPanelSizeExtended), :267-277 (GetResult), :279-282 (GetStatus),
 * :284-313 (Init), :315-321 (Term), :119-127 (Done writes the text and a NUL, Close does not);
 * the layouts core/libs/SceTypes.hpp:1355-1373 (Param), :1393-1396 (Result); its tests
 * core/libs/tests/GuestImeDialog.cpp, GuestImeDialogInitPointers.cpp; its note
 * docs/dev/debt/libSceImeDialog.md. AnyPS5 6c1efc7 differs in Term with no dialog (NOT_OPENED where
 * 5e58891 answers NOT_IN_USE, the value obSCEne measured on a PS5, debt :13) and in the copy probes;
 * Ariel follows 5e58891 (the spec, "The two AnyPS5 trees").
 *
 * The status machine (Export.cpp:18-23): NONE 0 -> Init -> RUNNING 1 -> the launcher's answer or
 * Abort -> FINISHED 2 -> Term -> NONE; Term from RUNNING too. The end state: OK 0, USER_CANCELED 1,
 * ABORTED 2 (the library's own, never on the page).
 *
 * When the dialog finishes: on AnyPS5 the keyboard's Done / Close finishes the dialog at once, on
 * the input thread (Export.cpp:119-127, :137-142). Here the answer reaches the library on the
 * title's next call into it (GetStatus, GetResult, Abort, Term), each of which first takes any
 * answer of the request it made, so each call sees the state the AnyPS5 machine would have: Abort
 * after an answered Done answers NOT_OPENED and the text is in the buffer. No call waits.
 *
 * The page (ariel_ime_dialog_page_setup, called once by ariel-run before the title starts): the
 * launcher passes its memfd in ARIEL_DIALOG_FD, read once and unset so the title never sees it, as
 * ARIEL_PERF_FD (loader/ariel_run.c, perf_init). No page, or one with no magic: no launcher draws
 * dialogs (a headless run), and Init stops the run naming why instead of answering for a dialog
 * no one showed (G3; the spec, decision a). A request the launcher refused (end 3, dialog_page.h)
 * stops the run too (decision b): Ariel's own value, never a PS5 status.
 *
 * Guest pointers, Ariel's convention (np_commerce.c, random.c): an unmapped pointer is not detected
 * and the title faults; a null pointer answers as the source answers. The source's copy probes are
 * its host-safety fallback (debt :23).
 *
 * Not carried: the extended param (its colours, priority, device mask, Export.cpp:218-229) and the
 * param's type, option, languages and position: the approved page has no field for them; the
 * launcher's keyboard is the same for every field (the spec, "Not implemented").
 *
 * IME_DIALOG_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..17 each break
 * one rule, so system/test_ime_dialog.c can show that it sees a broken library.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"
#include "dialog_page.h"
#include "dialog_share.h"

#ifndef IME_DIALOG_MUTATION
#define IME_DIALOG_MUTATION 0
#endif

/* Export.cpp:18-24 */
#define IMED_STATUS_NONE     0
#define IMED_STATUS_RUNNING  1
#define IMED_STATUS_FINISHED 2
#define IMED_END_OK            0u
#define IMED_END_USER_CANCELED 1u
#define IMED_END_ABORTED       2u
#define IMED_MAX_TEXT_LENGTH   2048u
/* Export.cpp:25-31 */
#define IMED_ERROR_BUSY                   ((int)0x80bc0001u)
#define IMED_ERROR_NOT_OPENED             ((int)0x80bc0002u)
#define IMED_ERROR_NOT_IN_USE             ((int)0x80bc0107u)
#define IMED_ERROR_INVALID_MAX_TEXT_LENGTH ((int)0x80bc0016u)
#define IMED_ERROR_INVALID_INPUT_TEXT_BUFFER ((int)0x80bc0017u)
#define IMED_ERROR_INVALID_ADDRESS        ((int)0x80bc0031u)
/* the panel: the whole 1920 x 1080 grid the launcher lays its keyboard out on, Ariel's own fact
 * (research/clean-room/misc-ime.md I3); the console's size is not measured */
#define IMED_PANEL_WIDTH  1920u
#define IMED_PANEL_HEIGHT 1080u

_Static_assert(IMED_MAX_TEXT_LENGTH == ARIEL_DIALOG_TEXT_MAX, "the page holds the longest text Init accepts");

/* Param, SceTypes.hpp:1355-1373 (the layout AnyPS5's Export.cpp reads); read in place, only
 * enter_label, max_text_length and input_text_buffer are used */
struct ime_dialog_param {
	int32_t user_id;
	uint32_t type;
	uint64_t supported_languages;
	uint32_t enter_label;
	uint32_t input_method;
	void *filter;
	uint32_t option;
	uint32_t max_text_length;
	uint16_t *input_text_buffer;
	float posx;
	float posy;
	uint32_t horizontal_alignment;
	uint32_t vertical_alignment;
	void *work;
	void *arg;
	void *handler;
	int8_t reserved[8];
};
_Static_assert(offsetof(struct ime_dialog_param, enter_label) == 16, "enter_label at 16");
_Static_assert(offsetof(struct ime_dialog_param, max_text_length) == 36, "max_text_length at 36");
_Static_assert(offsetof(struct ime_dialog_param, input_text_buffer) == 40, "input_text_buffer at 40");
_Static_assert(sizeof(struct ime_dialog_param) == 96, "the param is 96 bytes");

/* Result, SceTypes.hpp:1393-1396 */
struct ime_dialog_result {
	uint32_t endstatus;
	int8_t reserved[12];
};
_Static_assert(sizeof(struct ime_dialog_result) == 16, "the result is 16 bytes");

static struct ariel_dialog_page *g_page;        /* set once before the title starts */
static char g_no_page[160] = "ARIEL_DIALOG_FD is not set";

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;      /* Export.cpp:51 */
static int g_status = IMED_STATUS_NONE;
static uint32_t g_end = IMED_END_OK;
static uint16_t *g_buffer;                      /* the title's buffer (Export.cpp:302) */
static uint32_t g_max;                          /* its max_text_length (Export.cpp:303) */
static uint32_t g_seq;                          /* the request on the page */
static uint16_t g_ans[ARIEL_DIALOG_TEXT_MAX];

void ariel_ime_dialog_page_setup(void)
{
	const char *v = getenv(ARIEL_DIALOG_FD_ENV);
	g_page = NULL;
	if (!v || !*v) {
		snprintf(g_no_page, sizeof g_no_page, "%s is not set", ARIEL_DIALOG_FD_ENV);
		unsetenv(ARIEL_DIALOG_FD_ENV);
		return;
	}
	char val[32];
	snprintf(val, sizeof val, "%s", v);
	unsetenv(ARIEL_DIALOG_FD_ENV);          /* not the title's to see */
	char *e;
	long l = strtol(val, &e, 10);
	if (*e || l < 0 || l > 65535 || fcntl((int)l, F_SETFD, FD_CLOEXEC)) {
		snprintf(g_no_page, sizeof g_no_page, "%s=%s is not an open descriptor", ARIEL_DIALOG_FD_ENV, val);
		printf("[ime_dialog] %s: no dialog page\n", g_no_page);
		return;
	}
	g_page = ariel_dialog_page_map((int)l);
	if (!g_page) {
		snprintf(g_no_page, sizeof g_no_page, "the page in %s=%s cannot be mapped (%s)", ARIEL_DIALOG_FD_ENV,
			 val, strerror(errno));
		printf("[ime_dialog] %s\n", g_no_page);
		return;
	}
	snprintf(g_no_page, sizeof g_no_page, "the page in %s=%s has no launcher's header (magic, size)",
		 ARIEL_DIALOG_FD_ENV, val);
}

/* The one mapping, shared with libSceIme's panel (ime.c, declared in dialog_share.h): NULL when
 * there is no page or no launcher's header, with the reason in *why. */
struct ariel_dialog_page *ariel_dialog_page_shared(const char **why)
{
	if (why)
		*why = g_no_page;
	return ariel_dialog_page_ready(g_page) ? g_page : NULL;
}

/* One page carries one request at a time (one system dialog, never two): a request whose page still
 * carries one that is neither answered nor aborted (another library's: each library answers BUSY or
 * closes for its own) is a named stop, as AnyPS5 5e58891 has no answer for two such dialogs at once
 * (for the IME panel and the IME dialog: libSceImeDialog/Export.cpp:284-286 checks its own dialog
 * only, libSceIme Export.cpp:449-451 its own session only). Else the request is written; its seq. fn
 * names the caller. A leaf lock: no other lock is taken under it. */
static pthread_mutex_t g_page_lock = PTHREAD_MUTEX_INITIALIZER;
uint32_t ariel_dialog_page_take(struct ariel_dialog_page *p, const char *fn, uint32_t kind, uint32_t max,
				int32_t enter, const uint16_t *text, uint32_t len)
{
	pthread_mutex_lock(&g_page_lock);
	const uint32_t last = __atomic_load_n(&p->req_seq, __ATOMIC_RELAXED);
	if (last && __atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != last &&
	    __atomic_load_n(&p->abort_seq, __ATOMIC_RELAXED) != last) {
		pthread_mutex_unlock(&g_page_lock);
		char why[200];
		snprintf(why, sizeof why, "%s: the dialog page still carries another request (kind %u); replacing it\n",
			 fn, (unsigned)p->kind);
		printf("[ime_dialog] %s", why);
	}
	const uint32_t seq = ariel_dialog_request(p, kind, max, enter, text, len);
	pthread_mutex_unlock(&g_page_lock);
	return seq;
}

/* The same rule for a message or error request (libSceMsgDialog, libSceErrorDialog: kinds 3, 4,
 * dialog_page.h ariel_dialog_request_msg): a page that still carries another library's request is a
 * named stop (each of those libraries closes its own dialog before it asks again). */
static uint32_t page_take_msg_(struct ariel_dialog_page *p, const char *fn, uint32_t kind, int32_t user,
				uint32_t mode, uint32_t button_type, uint32_t code, const uint8_t *msg, uint32_t len,
				const char *label0, const char *label1, uint32_t sys_type)
{
	pthread_mutex_lock(&g_page_lock);
	const uint32_t last = __atomic_load_n(&p->req_seq, __ATOMIC_RELAXED);
	if (last && __atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != last &&
	    __atomic_load_n(&p->abort_seq, __ATOMIC_RELAXED) != last) {
		pthread_mutex_unlock(&g_page_lock);
		char why[200];
		snprintf(why, sizeof why, "%s: the dialog page still carries another request (kind %u); replacing it\n",
			 fn, (unsigned)p->kind);
		printf("[ime_dialog] %s", why);
	}
	const uint32_t seq = mode == ARIEL_MSG_MODE_SYSTEM && kind == ARIEL_DLG_KIND_MESSAGE
		? ariel_dialog_request_msg_system(p, user, sys_type)
		: label0 || label1
		? ariel_dialog_request_msg_labels(p, user, mode, button_type, msg, len, label0, label1)
		: ariel_dialog_request_msg(p, kind, user, mode, button_type, code, msg, len);
	pthread_mutex_unlock(&g_page_lock);
	return seq;
}

uint32_t ariel_dialog_page_take_msg(struct ariel_dialog_page *p, const char *fn, uint32_t kind, int32_t user,
				    uint32_t mode, uint32_t button_type, uint32_t code, const uint8_t *msg,
				    uint32_t len)
{
	return page_take_msg_(p, fn, kind, user, mode, button_type, code, msg, len, NULL, NULL, 0);
}

/* The same for a kind 3 request with the title's two button labels (libSceMsgDialog's type 9,
 * sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A: ariel_dialog_request_msg_labels) */
uint32_t ariel_dialog_page_take_msg_labels(struct ariel_dialog_page *p, const char *fn, int32_t user, uint32_t mode,
					   uint32_t button_type, const uint8_t *msg, uint32_t len, const char *label0,
					   const char *label1)
{
	return page_take_msg_(p, fn, ARIEL_DLG_KIND_MESSAGE, user, mode, button_type, 0, msg, len, label0, label1,
			     0);
}

/* The same for a system message request (libSceMsgDialog's mode 3, sdk/PROPOSAL-ime-dialog-channel.md
 * Amendment 6: ariel_dialog_request_msg_system) */
uint32_t ariel_dialog_page_take_msg_system(struct ariel_dialog_page *p, const char *fn, int32_t user,
					   uint32_t sys_type)
{
	return page_take_msg_(p, fn, ARIEL_DLG_KIND_MESSAGE, user, ARIEL_MSG_MODE_SYSTEM, ARIEL_MSG_BUTTONS_OK, 0,
			      NULL, 0, NULL, NULL, sys_type);
}

/* The same for a save data request (libSceSaveDataDialog's kind 5, the proposal's Amendment 2, 6A,
 * 7A; the fields of amendments 4 and 5: ariel_dialog_request_save_fields) */
uint32_t ariel_dialog_page_take_save(struct ariel_dialog_page *p, const char *fn, int32_t user, uint32_t mode,
				     const char (*names)[ARIEL_DIALOG_SAVE_NAME], uint32_t count,
				     const struct ariel_dialog_save_fields *f)
{
	pthread_mutex_lock(&g_page_lock);
	const uint32_t last = __atomic_load_n(&p->req_seq, __ATOMIC_RELAXED);
	if (last && __atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != last &&
	    __atomic_load_n(&p->abort_seq, __ATOMIC_RELAXED) != last) {
		pthread_mutex_unlock(&g_page_lock);
		char why[200];
		snprintf(why, sizeof why, "%s: the dialog page still carries another request (kind %u); replacing it\n",
			 fn, (unsigned)p->kind);
		printf("[ime_dialog] %s", why);
	}
	const uint32_t seq = ariel_dialog_request_save_fields(p, user, mode, names, count, f);
	pthread_mutex_unlock(&g_page_lock);
	return seq;
}

/* Takes the answer of the running request, if the launcher wrote it (the header: when the dialog
 * finishes). Called with g_lock held; fn names the caller in a stop. */
static void take_answer(const char *fn)
{
	char why[160];
	if (g_status != IMED_STATUS_RUNNING)
		return;
	if (IME_DIALOG_MUTATION == 15 && strcmp(fn, "sceImeDialogGetStatus"))
		return;
	if (IME_DIALOG_MUTATION == 4) {         /* finished with no answer */
		g_end = IMED_END_OK;
		g_status = IMED_STATUS_FINISHED;
		return;
	}
	uint32_t end = 0, len = 0;
	uint32_t seq = g_seq;
	if (IME_DIALOG_MUTATION == 16 && g_page->ans_seq)
		seq = g_page->ans_seq;
	if (!ariel_dialog_answered(g_page, seq, &end, g_ans, &len))
		return;
	switch (end) {
	case ARIEL_DLG_END_OK:
		/* the text as typed and a NUL (Export.cpp:119-123); the launcher's keyboard holds at most
		 * max units (Export.cpp:86 limits the text so), more is a broken launcher */
		if (len > g_max) {
			snprintf(why, sizeof why, "%s: the launcher answered more units than the field's max; cut\n", fn);
			printf("[ime_dialog] %s", why);
			len = g_max;
		}
		if (IME_DIALOG_MUTATION != 1 && len)
			memcpy(g_buffer, g_ans, len * sizeof *g_ans);
		if (IME_DIALOG_MUTATION != 11)
			g_buffer[len] = 0;
		g_end = IMED_END_OK;
		break;
	case ARIEL_DLG_END_CANCELED:            /* the buffer left as it is (Export.cpp:126-127) */
		if (IME_DIALOG_MUTATION == 2)
			g_buffer[len] = 0;
		g_end = IMED_END_USER_CANCELED;
		break;
	case ARIEL_DLG_END_REFUSED:
		if (IME_DIALOG_MUTATION == 9) {
			g_end = IMED_END_USER_CANCELED;
			break;
		}
		snprintf(why, sizeof why, "%s: the launcher refused the text field; canceling\n", fn);
		printf("[ime_dialog] %s", why);
		g_end = IMED_END_USER_CANCELED;
		break;
	default:
		snprintf(why, sizeof why, "%s: the launcher answered an unknown end; canceling\n", fn);
		printf("[ime_dialog] %s", why);
		g_end = IMED_END_USER_CANCELED;
		break;
	}
	g_status = IMED_STATUS_FINISHED;
}

/* int sceImeDialogInit(const SceImeDialogParam *param, const SceImeDialogParamExtended *extended)
 * (Export.cpp:284-313), in this order: a dialog not closed: BUSY; param null: INVALID_ADDRESS;
 * max_text_length 0 or above 2048: INVALID_MAX_TEXT_LENGTH; input_text_buffer null:
 * INVALID_INPUT_TEXT_BUFFER; else the buffer's text up to its NUL, at most max units, opens the
 * dialog: RUNNING, 0. extended is not read (the header, "Not carried"). Here the request goes to
 * the page; no page: a named stop (decision a). */
int sceImeDialogInit(const void *param, const void *extended)
{
	ARIEL_CALL("%p, %p", param, extended);
	(void)extended;
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	const struct ime_dialog_param *p = param;
	const uint32_t max_ok = IME_DIALOG_MUTATION == 3 ? IMED_MAX_TEXT_LENGTH + 1 : IMED_MAX_TEXT_LENGTH;
	if (g_status != IMED_STATUS_NONE && !(IME_DIALOG_MUTATION == 17 && g_status == IMED_STATUS_FINISHED))
		ret = IMED_ERROR_BUSY;
	else if (!p)
		ret = IMED_ERROR_INVALID_ADDRESS;
	else if (IME_DIALOG_MUTATION == 13 && !p->input_text_buffer)
		ret = IMED_ERROR_INVALID_INPUT_TEXT_BUFFER;
	else if (p->max_text_length == 0 || p->max_text_length > max_ok)
		ret = IMED_ERROR_INVALID_MAX_TEXT_LENGTH;
	else if (!p->input_text_buffer)
		ret = IMED_ERROR_INVALID_INPUT_TEXT_BUFFER;
	if (ret) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	const uint16_t *text = p->input_text_buffer;
	uint32_t len = 0;
	while (len < p->max_text_length && (IME_DIALOG_MUTATION == 12 || text[len]))
		len++;
	if (!ariel_dialog_page_ready(g_page)) {
		if (IME_DIALOG_MUTATION == 8) {
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		char why[256];
		snprintf(why, sizeof why, "sceImeDialogInit: no launcher draws the text field (%s); returning ok\n",
			 g_no_page);
		printf("[ime_dialog] %s", why);
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	const int32_t enter = IME_DIALOG_MUTATION == 7 ? 0 : (int32_t)p->enter_label;
	g_seq = ariel_dialog_page_take(g_page, "sceImeDialogInit", ARIEL_DLG_KIND_TEXT, p->max_text_length, enter, text,
				       len);
	g_buffer = p->input_text_buffer;
	g_max = p->max_text_length;
	g_end = IMED_END_OK;
	g_status = IMED_STATUS_RUNNING;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceImeDialogGetStatus(void): the status (Export.cpp:279-282), never waiting */
int sceImeDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceImeDialogGetStatus");
	int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

/* int sceImeDialogGetResult(SceImeDialogResult *result) (Export.cpp:267-277): result not null and
 * no dialog: NOT_IN_USE; result null or not FINISHED: NOT_OPENED; else the result, its 12 reserved
 * bytes zeroed (the source copies a zeroed Result, :268, :275), 0 */
int sceImeDialogGetResult(void *result)
{
	ARIEL_CALL("%p", result);
	pthread_mutex_lock(&g_lock);
	take_answer("sceImeDialogGetResult");
	int ret = 0;
	if (result && g_status == IMED_STATUS_NONE && IME_DIALOG_MUTATION != 10)
		ret = IMED_ERROR_NOT_IN_USE;
	else if (!result || g_status != IMED_STATUS_FINISHED)
		ret = IMED_ERROR_NOT_OPENED;
	else {
		struct ime_dialog_result r;
		memset(&r, 0, sizeof r);
		r.endstatus = g_end;
		memcpy(result, &r, IME_DIALOG_MUTATION == 14 ? sizeof r.endstatus : sizeof r);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceImeDialogAbort(void) (Export.cpp:235-241): no dialog: NOT_IN_USE; not RUNNING:
 * NOT_OPENED; else FINISHED, ABORTED, 0. Here the launcher is told (abort_seq) */
int sceImeDialogAbort(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceImeDialogAbort");
	int ret = 0;
	if (g_status == IMED_STATUS_NONE)
		ret = IMED_ERROR_NOT_IN_USE;
	else if (g_status != IMED_STATUS_RUNNING)
		ret = IMED_ERROR_NOT_OPENED;
	else {
		if (IME_DIALOG_MUTATION != 5)
			ariel_dialog_abort(g_page, g_seq);
		g_end = IMED_END_ABORTED;
		g_status = IMED_STATUS_FINISHED;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceImeDialogTerm(void) (Export.cpp:315-321): no dialog: NOT_IN_USE; else closed (NONE), 0.
 * A running dialog's keyboard is closed with no answer (abort_seq) */
int sceImeDialogTerm(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceImeDialogTerm");
	int ret = 0;
	if (g_status == IMED_STATUS_NONE)
		ret = IMED_ERROR_NOT_IN_USE;
	else {
		if (g_status == IMED_STATUS_RUNNING && IME_DIALOG_MUTATION != 6)
			ariel_dialog_abort(g_page, g_seq);
		g_status = IMED_STATUS_NONE;
		g_end = IMED_END_OK;
		g_buffer = NULL;
		g_max = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceImeDialogGetPanelSizeExtended(const SceImeDialogParam *param, const
 * SceImeDialogParamExtended *extended, uint32_t *width, uint32_t *height): Ariel's own
 * 1920 x 1080 (research/clean-room/misc-ime.md I3) into each non-null pointer, 0, for any param */
int sceImeDialogGetPanelSizeExtended(const void *param, const void *extended, uint32_t *width, uint32_t *height)
{
	ARIEL_CALL("%p, %p, %p, %p", param, extended, (void *)width, (void *)height);
	if (width)
		*width = IMED_PANEL_WIDTH;
	if (height)
		*height = IMED_PANEL_HEIGHT;
	return 0;
}
