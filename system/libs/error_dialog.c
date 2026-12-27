// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceErrorDialog: the system's error dialog over a title
 * (research/libSceErrorDialog-spec.md). The 5 functions titles A and F import: Initialize, Open,
 * UpdateStatus, Close, Terminate. The runtime side of the dialog page's kind 4
 * (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 2, 6A, 10A, approved 2026-11-25;
 * system/libs/dialog_page.h): Open writes the error code and the user, the launcher draws the
 * dialog with its one OK and writes the answer (Back answers OK, 10A), and the title's next call
 * reads it without waiting.
 *
 * Sources, evidence level 3 (read by the proposal's author, not copied; the proposal's "Facts",
 * libSceErrorDialog): AnyPS5 6c1efc7 and 5e58891 core/libs/prx/libSceErrorDialog/Export.cpp
 * (the same in both): :14-17 (the statuses), :20-24 (the errors), :26, :53-59 (the parameter: 16
 * bytes, size @0 must be 16, else the parameter error; errorCode @4, userId @8, 4 bytes not read),
 * :48-66 (Open from initialized or finished only), :81-87 (Close only while running); no result
 * call. include/ErrorDialogRequest.hpp:12-21: the words AnyPS5 shows are its own (none taken), one
 * OK, Back choosing it (:19).
 *
 * The status machine (Export.cpp:14-17): NONE 0 -Initialize-> INITIALIZED 1 -Open-> RUNNING 2 -> the
 * launcher's OK or Close -> FINISHED 3 -Open-> RUNNING ...; Terminate -> NONE.
 *
 * The errors of the state rules (as the review of 2026-11-29 read the source): Open answers
 * INVALID_STATE for any status but initialized or finished, NONE included (:50), then PARAM when the
 * parameter is NULL or its size is not 16 (:52-59); Close answers INVALID_STATE for any status but
 * running, NONE included (:83); Terminate answers NOT_INITIALIZED before Initialize (:91). The
 * launcher's refusal (end 3) or an answer the launcher should not write are named stops
 * (ariel_stop).
 *
 * ERROR_DIALOG_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..N each break
 * one rule, so system/test_error_dialog.c can show that it sees a broken library.
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"
#include "dialog_page.h"
#include "dialog_share.h"

#ifndef ERROR_DIALOG_MUTATION
#define ERROR_DIALOG_MUTATION 0
#endif
#define MUT(n) (ERROR_DIALOG_MUTATION == (n))

/* Export.cpp:14-17 */
#define ERRD_STATUS_NONE        0
#define ERRD_STATUS_INITIALIZED 1
#define ERRD_STATUS_RUNNING     2
#define ERRD_STATUS_FINISHED    3
/* Export.cpp:20-24 */
#define ERRD_ERROR_NOT_INITIALIZED     ((int)0x80ED0001u)
#define ERRD_ERROR_ALREADY_INITIALIZED ((int)0x80ED0002u)
#define ERRD_ERROR_PARAM               ((int)0x80ED0003u)
#define ERRD_ERROR_INVALID_STATE       ((int)0x80ED0005u)

/* the parameter (Export.cpp:26, :53-59) */
struct errd_param {
	int32_t size;                           /* must be 16 */
	int32_t error_code;
	int32_t user_id;
	uint8_t reserved[4];                    /* not read */
};
_Static_assert(sizeof(struct errd_param) == 16, "Export.cpp:26");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_status = ERRD_STATUS_NONE;
static uint32_t g_seq;
static struct ariel_dialog_page *g_page;

/* the launcher's answer of the running dialog, if written. g_lock held; fn names the caller. */
static void take_answer(const char *fn)
{
	char why[256];
	if (g_status != ERRD_STATUS_RUNNING || MUT(9))
		return;
	uint32_t end = 0, button = 0;
	if (!ariel_dialog_answered_button(g_page, g_seq, &end, &button))
		return;
	if (end == ARIEL_DLG_END_REFUSED && !MUT(10)) {
		snprintf(why, sizeof why, "%s: the launcher refused the error dialog; finishing\n", fn);
		printf("[error_dialog] %s", why);
	}
	if (end != ARIEL_DLG_END_REFUSED && (end != ARIEL_DLG_END_OK || button != 1) && !MUT(13)) {
		snprintf(why, sizeof why, "%s: the launcher answered end %u button %u; finishing\n", fn, (unsigned)end,
			 (unsigned)button);
		printf("[error_dialog] %s", why);
	}
	g_status = ERRD_STATUS_FINISHED;
}

/* int sceErrorDialogInitialize(void): a second one ALREADY_INITIALIZED; else INITIALIZED, 0 */
int sceErrorDialogInitialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	if (g_status != ERRD_STATUS_NONE && !MUT(1))
		ret = ERRD_ERROR_ALREADY_INITIALIZED;
	else
		g_status = ERRD_STATUS_INITIALIZED;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceErrorDialogOpen(const SceErrorDialogParam *param) (:48-66): a status other than
 * initialized or finished (NONE included) INVALID_STATE (:50); a NULL param or a size not 16 PARAM
 * (:52-59); else the code and the user to the launcher, RUNNING, 0. */
int sceErrorDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	pthread_mutex_lock(&g_lock);
	if (MUT(19))
		take_answer("sceErrorDialogOpen");     /* 19: Open and Close poll the launcher first */
	const struct errd_param *p = param;
	int ret = 0;
	if (MUT(12) && g_status == ERRD_STATUS_NONE)
		ret = ERRD_ERROR_NOT_INITIALIZED;       /* 12: NOT_INITIALIZED before Initialize */
	else if (g_status == ERRD_STATUS_RUNNING && !MUT(5))
		ret = ERRD_ERROR_INVALID_STATE;
	else if (g_status == ERRD_STATUS_NONE && !MUT(15))
		ret = ERRD_ERROR_INVALID_STATE;
	else if (MUT(6) && g_status == ERRD_STATUS_FINISHED)
		ret = ERRD_ERROR_INVALID_STATE;
	else if (!p)
		ret = MUT(16) ? 0 : ERRD_ERROR_PARAM;
	if (ret || !p) {
		pthread_mutex_unlock(&g_lock);
		return ret;
	}
	if (p->size != (int32_t)sizeof *p && !MUT(2)) {
		pthread_mutex_unlock(&g_lock);
		return ERRD_ERROR_PARAM;
	}
	struct ariel_dialog_page *page = ariel_dialog_page_shared(NULL);
	if (!page) {
		const char *why = NULL;
		ariel_dialog_page_shared(&why);
		if (MUT(14)) {
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		char w[256];
		snprintf(w, sizeof w, "sceErrorDialogOpen: no launcher draws the error dialog (%s); returning ok\n", why);
		printf("[error_dialog] %s", w);
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	g_page = page;
	g_seq = ariel_dialog_page_take_msg(page, "sceErrorDialogOpen", ARIEL_DLG_KIND_ERROR, MUT(4) ? 0 : p->user_id,
					   0, 0, MUT(3) ? 0u : (uint32_t)p->error_code, NULL, 0);
	g_status = ERRD_STATUS_RUNNING;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceErrorDialogUpdateStatus(void): the status (:14-17), the launcher's answer taken first (:70;
 * Open and Close read the stored status as it is, :48-50, :81-83) */
int sceErrorDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceErrorDialogUpdateStatus");
	const int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

/* int sceErrorDialogClose(void) (:81-87): any status but running, NONE included, INVALID_STATE (:83);
 * else the launcher told (abort_seq), FINISHED, 0 */
int sceErrorDialogClose(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	if (MUT(19))
		take_answer("sceErrorDialogClose");
	int ret = 0;
	if (MUT(17) && g_status == ERRD_STATUS_NONE)
		ret = ERRD_ERROR_NOT_INITIALIZED;       /* 17: NOT_INITIALIZED before Initialize */
	else if (g_status != ERRD_STATUS_RUNNING)
		ret = MUT(7) ? 0 : ERRD_ERROR_INVALID_STATE;
	else {
		if (!MUT(8))
			ariel_dialog_abort(g_page, g_seq);
		g_status = ERRD_STATUS_FINISHED;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceErrorDialogTerminate(void): before Initialize NOT_INITIALIZED (:91); else a dialog the
 * library holds as running closed with no answer (abort_seq; an answer not polled is dropped), NONE,
 * 0 */
int sceErrorDialogTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	if (g_status == ERRD_STATUS_NONE)
		ret = MUT(18) ? 0 : ERRD_ERROR_NOT_INITIALIZED;
	else {
		if (g_status == ERRD_STATUS_RUNNING && !MUT(11))
			ariel_dialog_abort(g_page, g_seq);
		g_status = ERRD_STATUS_NONE;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}
