// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceMsgDialog (the `.native` module the titles import): the system's message
 * dialog over a title (research/libSceMsgDialog-spec.md). The 10 functions titles A, C, D, E and F
 * import: Initialize, Open, UpdateStatus, GetStatus, GetResult, Close, Terminate,
 * ProgressBarSetValue, ProgressBarInc, ProgressBarSetMsg. The runtime side of the dialog page's
 * kind 3 (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 2, 6A, 8A, 10A, approved 2026-11-25;
 * system/libs/dialog_page.h): Open writes the request, the launcher draws the message and its
 * buttons and writes the answer, and every later call of the title reads that answer without
 * waiting for it (as ime_dialog.c).
 *
 * Sources, evidence level 3 (read by the proposal's author, not copied; the proposal's "Facts",
 * libSceMsgDialog): AnyPS5 6c1efc7 core/libs/prx/libSceMsgDialog/include/MsgDialogParam.hpp:15-23
 * (modes, button types), :28-29, :55-71 (the parameter: mode @0x38, userMsgParam @0x40, in it
 * buttonType @0 and the UTF-8 message @8, at most 1024 bytes cut at its NUL);
 * MsgDialogRequest.hpp:16-35, :42-44 (a button's id is its place + 1, the cancel button);
 * core/libs/SceTypes.hpp:1400-1405 (the result); libSceMsgDialog/Export.cpp:18-21 (the statuses);
 * libSceMsgDialog.native/Export.cpp:15-21 (the errors), :53-63 (GetResult), :65-69 (a second
 * Initialize), :71-84 (Open: Initialize first, a dialog still up closed, the button id reset to 1),
 * :97-113 (the progress bar calls: a running dialog only); 5e58891
 * libSceCommonDialog/CommonDialog.hpp:256-257 (result OK 0). Where the `.native` and the other
 * module differ, `.native` is followed (the proposal: it is the one the titles import).
 *
 * The status machine (Export.cpp:18-21): NONE 0 -Initialize-> INITIALIZED 1 -Open-> RUNNING 2 ->
 * the launcher's answer or Close -> FINISHED 3 -Open-> RUNNING ...; Terminate -> NONE from any
 * state but NONE (a running dialog closed with no answer, abort_seq).
 *
 * The answer reaches the library on the title's next call into it (each call first takes any answer
 * of the request it made: take_answer), so no call waits. The launcher answers end OK with
 * ans_button (the place + 1 of the button chosen, Back choosing the type's cancel button, OK itself
 * for type 0, 10A); GetResult then gives result 0 (OK) and that button id (.native :53-63). A dialog
 * the title closed keeps the id Open set, 1 (.native :80; level 3, not measured on a PS5).
 *
 * Every value no source gives is a named stop (ariel_stop), never a made-up answer: no page, a
 * request the launcher refused (end 3), an end or a button the launcher should not write, a mode 3
 * type other than 6 or a non-zero byte in the 32 after it, a mode outside 1..3, a NULL
 * sub-parameter or message (the parameter error's code is in dispute: 0x80B80001 or 0x80B8000A, the
 * proposal's "Facts"), a parameter size other than 0x88, a pointer of another mode set, a button type above 4 other than 9, labels with a type of 0..4, a type 9
 * whose labels pointer or a label is NULL or whose 32 bytes after the two labels are not 0, a bar
 * type other than 0, a progress bar call on a dialog of mode 1 or 3, a target other than 0, a rate above
 * 100. The list: the spec, "The named stops".
 *
 * Button type 9, the title's own two labels (sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A
 * and 12A, approved 2026-11-30): no source names the type; its layout was read at titles A's, E's
 * and F's Open call sites (research/libSceMsgDialog-spec.md, "Type 9"). The labels go to the page
 * (btn_label), each cut to at most 127 bytes at a UTF-8 character boundary (Ariel's rule, no source:
 * the spec); the launcher answers ans_button 1 (the first label, @0) or 2 (the second, @8; Back too,
 * 12A), which GetResult gives as the button id, as for the other two-button types.
 *
 * Mode 3, a system message (the proposal's Amendment 6, approved 2026-12-22): the block @0x50 is 0x24
 * bytes, an int32 type and 32 reserved (read at titles A's, E's and F's call sites; mast1c0re
 * 14a9276 system-message.hpp, MIT, gives the PS4's block the same shape). Type 6 only: titles E and F
 * pass it, very likely the PSN communication restriction (inferred: the spec, "Mode 3"). The type goes
 * to the page; the launcher shows Ariel's own words and one OK, and the answer is taken as mode 1's
 * type 0: result 0, button id 1, mode 0 in the record. Not measured on a PS5 for this mode.
 *
 * Before Initialize (.native, as the review of 2026-11-29 read it): Open (:73), GetResult (:55,
 * before its NULL check) and Terminate (:87) answer NOT_INITIALIZED; Close (:45-46) and the three
 * bar calls (:97-113) answer NOT_RUNNING, their one check being "not running"; the status calls
 * answer the status, NONE 0.
 *
 * Guest pointers, Ariel's convention (ime_dialog.c): an unmapped pointer is not detected and the
 * title faults; a NULL one answers as the source answers, or stops.
 *
 * MSG_DIALOG_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..N each break
 * one rule, so system/test_msg_dialog.c can show that it sees a broken library.
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"
#include "dialog_page.h"
#include "dialog_share.h"

#ifndef MSG_DIALOG_MUTATION
#define MSG_DIALOG_MUTATION 0
#endif
#define MUT(n) (MSG_DIALOG_MUTATION == (n))

/* libSceMsgDialog/Export.cpp:18-21 */
#define MSGD_STATUS_NONE        0
#define MSGD_STATUS_INITIALIZED 1
#define MSGD_STATUS_RUNNING     2
#define MSGD_STATUS_FINISHED    3
/* 6c1efc7 libSceMsgDialog.native/Export.cpp:15-21 */
#define MSGD_ERROR_NOT_INITIALIZED     ((int)0x80B80003u)
#define MSGD_ERROR_ALREADY_INITIALIZED ((int)0x80B80004u)
#define MSGD_ERROR_NOT_FINISHED        ((int)0x80B80005u)
#define MSGD_ERROR_NOT_RUNNING         ((int)0x80B8000Bu)
#define MSGD_ERROR_ARG_NULL            ((int)0x80B8000Du)
/* 5e58891 libSceCommonDialog/CommonDialog.hpp:256 */
#define MSGD_RESULT_OK 0
/* the progress bar's highest rate (the non-.native module refuses more, Export.cpp:118-137; Inc
 * stops there, DESIGN.md, Ariel's) */
#define MSGD_BAR_RATE_MAX 100u

/* the parameter. The proposal's facts (MsgDialogParam.hpp:28, :55-71): mode @0x38, userMsgParam
 * @0x40, in it buttonType @0 and the message @8. The rest read at titles A's, D's, E's and F's Open
 * call sites (research/libSceMsgDialog-spec.md, "How the titles call it"; read directly, the meaning
 * of each word inferred): 0x88 bytes, the common dialog base's size 0x30 @0 and a magic @0x2c (not
 * checked: no source says what the console answers to a wrong one), the parameter's size 0x88 @0x30,
 * the progress bar parameter @0x48, the system message parameter @0x50, the user id @0x58; only the
 * pointer of the mode is set. */
#define MSGD_PARAM_SIZE      0x88u
#define MSGD_PARAM_SIZE_AT   0x30u              /* uint64, 0x88 */
#define MSGD_PARAM_MODE      0x38u              /* int32 */
#define MSGD_PARAM_USER_MSG  0x40u              /* const struct msgd_user_msg * (mode 1) */
#define MSGD_PARAM_PROG_BAR  0x48u              /* const struct msgd_bar_param * (mode 2) */
#define MSGD_PARAM_SYS_MSG   0x50u              /* const struct msgd_sys_param * (mode 3) */
#define MSGD_PARAM_USER_ID   0x58u              /* int32 */
/* what userMsgParam @0x10 points to with button type 9, read at titles A's, E's and F's Open call
 * sites (research/libSceMsgDialog-spec.md, "Type 9"; no source names it): 0x30 bytes the titles
 * zero, then the first label's pointer @0 and the second's @8, each a NUL-terminated string (UTF-8
 * inferred); the 32 bytes @0x10 are never written but zero (their meaning in no source: a stop) */
struct msgd_labels {
	const char *label[2];
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct msgd_labels) == 0x30, "the titles zero 0x30 bytes");
struct msgd_user_msg {                          /* MsgDialogParam.hpp:64-66; 0x30 bytes at the titles */
	int32_t button_type;
	int32_t pad_;
	const char *msg;                        /* UTF-8, at most 1024 bytes, cut at its NUL */
	const struct msgd_labels *buttons;      /* @0x10, set by titles A, E and F with their button type 9 only */
};
_Static_assert(offsetof(struct msgd_user_msg, msg) == 8, "the message @8");
_Static_assert(offsetof(struct msgd_user_msg, buttons) == 0x10, "the labels @0x10");
struct msgd_bar_param {                         /* 0x50 bytes at titles A and F, only these two written */
	int32_t bar_type;                       /* 0 at both titles; any other value a stop */
	int32_t pad_;
	const char *msg;                        /* the opening text, UTF-8 as the dialog's message */
};
_Static_assert(offsetof(struct msgd_bar_param, msg) == 8, "the bar's message @8");
struct msgd_sys_param {                         /* the header, "Mode 3" */
	int32_t type;                           /* ARIEL_MSG_SYS_*; any other value a stop */
	uint8_t reserved[32];                   /* the meaning in no source: non-zero a stop */
};
_Static_assert(sizeof(struct msgd_sys_param) == 0x24, "the titles' block is 0x24 bytes");

/* the result (SceTypes.hpp:1400-1405) */
struct msgd_result {
	int32_t mode;
	int32_t result;
	int32_t button_id;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct msgd_result) == 44, "4 + 4 + 4 + 32");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_status = MSGD_STATUS_NONE;
static int32_t g_mode;                          /* the running or finished dialog's mode */
static uint32_t g_buttons;                      /* its buttons (1 or 2; 0: none) */
static int32_t g_button_id;                     /* the id GetResult gives (Open sets 1, .native :80) */
static uint32_t g_seq;                          /* its request on the page */
static struct ariel_dialog_page *g_page;        /* the page its request is on */
/* the progress bar's whole state (mode 2), rewritten to the bar block after every change */
static uint32_t g_bar_rate;
static uint32_t g_bar_len;
static uint8_t g_bar_msg[ARIEL_DIALOG_MSG_MAX];


/* a value or an order no source gives an answer for: a named stop. Called with g_lock held. */
static void no_source(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s: accepted permissively\n", fn, what);
	printf("[msg_dialog] %s", why);
}

/* the buttons a type has (MsgDialogRequest.hpp:16-35): OK 1, Yes / No 2, None 0, OK / Cancel 2,
 * Yes / No (No focused) 2 */
static uint32_t buttons_of(int32_t type)
{
	switch (type) {
	case ARIEL_MSG_BUTTONS_OK: return 1;
	case ARIEL_MSG_BUTTONS_YES_NO:
	case ARIEL_MSG_BUTTONS_OK_CANCEL:
	case ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO: return 2;
	case ARIEL_MSG_BUTTONS_LABELS: return MUT(49) ? 1 : 2;  /* amendment 3: the title's two labels */
	default: return 0;
	}
}

/* Takes the answer of the running request, if the launcher wrote it. Called with g_lock held; fn
 * names the caller in a stop. */
static void take_answer(const char *fn)
{
	char why[256];
	if (g_status != MSGD_STATUS_RUNNING || MUT(7))
		return;
	uint32_t end = 0, button = 0;
	if (!ariel_dialog_answered_button(g_page, g_seq, &end, &button))
		return;
	switch (end) {
	case ARIEL_DLG_END_OK:
		/* one of the dialog's buttons (dialog_host.h "choose": the place + 1); a dialog with no
		 * buttons (mode 2, type None) is never answered, only closed */
		if ((button < 1 || button > g_buttons) && !MUT(25)) {
			snprintf(why, sizeof why, "%s: the launcher answered button %u (dialog has %u); using 1\n", fn,
				 (unsigned)button, (unsigned)g_buttons);
			printf("[msg_dialog] %s", why);
			button = 1;
		}
		g_button_id = MUT(8) ? 1 : (int32_t)button;
		break;
	case ARIEL_DLG_END_REFUSED:
		if (MUT(10)) {
			g_button_id = 1;
			break;
		}
		snprintf(why, sizeof why, "%s: the launcher refused the message dialog (mode %d); finishing as OK\n",
			 fn, (int)g_mode);
		printf("[msg_dialog] %s", why);
		g_button_id = 1;
		break;
	case ARIEL_DLG_END_CANCELED:
		if (MUT(24)) {
			g_button_id = 1;
			break;
		}
		/* the launcher's Back on a message answers the cancel button with end OK (10A); a
		 * CANCELED end has no mapping in the source (.native's GetResult knows result 0 only) */
		snprintf(why, sizeof why, "%s: the launcher answered end 1 (canceled); finishing\n", fn);
		printf("[msg_dialog] %s", why);
		g_button_id = 1;
		break;
	default:
		if (MUT(46)) {
			g_button_id = 1;
			break;
		}
		snprintf(why, sizeof why, "%s: the launcher answered an unknown end (%u); finishing\n", fn,
			 (unsigned)end);
		printf("[msg_dialog] %s", why);
		g_button_id = 1;
		break;
	}
	g_status = MSGD_STATUS_FINISHED;
}

/* the bar block: the progress bar's whole state (dialog_page.h, "Kinds 3 and 4"). g_lock held. */
static void bar_publish(void)
{
	ariel_dialog_bar_write(g_page, MUT(29) ? 0 : g_seq, g_bar_rate, g_bar_msg, g_bar_len);
}

/* the length of a title's UTF-8 text: up to its NUL, at most 1024 bytes (MsgDialogParam.hpp:29, :71) */
static uint32_t msg_len_of(const char *s)
{
	if (MUT(4))
		return ARIEL_DIALOG_MSG_MAX;
	return (uint32_t)strnlen(s, ARIEL_DIALOG_MSG_MAX);
}

/* a type 9 label as it goes to the page: up to its NUL, cut to at most ARIEL_DIALOG_LABEL_MAX - 1
 * bytes at a UTF-8 character boundary (a cut never splits a character: the continuation bytes
 * 10xxxxxx of the character the cut would split are dropped with it). Ariel's rule: no source gives a
 * label's maximum or what a PS5 does with a longer one (the spec, "Type 9"). */
static void label_copy(char *dst, const char *src)
{
	size_t n = strnlen(src, ARIEL_DIALOG_LABEL_MAX);
	if (n > ARIEL_DIALOG_LABEL_MAX - 1u) {
		n = ARIEL_DIALOG_LABEL_MAX - 1u;
		while (n && ((unsigned char)src[n] & 0xc0u) == 0x80u && !MUT(48))
			n--;
	}
	memcpy(dst, src, n);
	dst[n] = 0;
}

/* int sceMsgDialogInitialize(void) (.native :65-69): a second one ALREADY_INITIALIZED; else
 * INITIALIZED, 0 */
int sceMsgDialogInitialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	if (g_status != MSGD_STATUS_NONE && !MUT(1))
		ret = MSGD_ERROR_ALREADY_INITIALIZED;
	else
		g_status = MSGD_STATUS_INITIALIZED;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* a pointer field of the parameter */
static const void *param_ptr(const unsigned char *p, uint32_t at)
{
	const void *v;
	memcpy(&v, p + at, sizeof v);
	return v;
}

/* int sceMsgDialogOpen(const SceMsgDialogParam *param) (.native :71-84): before Initialize
 * NOT_INITIALIZED; a NULL param ARG_NULL; else a dialog still up is closed (no busy error) and the
 * new one shown: RUNNING, the button id 1, 0. Mode 1: the type and message (MsgDialogParam.hpp:55-71);
 * mode 2: the bar's opening text (the progress bar parameter, read at titles A's and F's call sites);
 * mode 1 type 9: the two labels too (the header); mode 3: the system message type, 6 only; the user
 * id @0x58 to the page. Another type of mode 3 or a non-zero byte after it, any other mode, a size
 * other than 0x88, a pointer of another mode set, a button type above 4 other than 9,
 * labels with a type of 0..4, a type 9 field no source explains, a bar type other than 0, a NULL
 * sub-parameter, message or label: named stops (the header). */
int sceMsgDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	pthread_mutex_lock(&g_lock);
	const unsigned char *p = param;
	if (g_status == MSGD_STATUS_NONE && !MUT(2)) {
		pthread_mutex_unlock(&g_lock);
		return MSGD_ERROR_NOT_INITIALIZED;
	}
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		return MUT(3) ? 0 : MSGD_ERROR_ARG_NULL;
	}
	if (MUT(27) && g_status == MSGD_STATUS_RUNNING) {
		pthread_mutex_unlock(&g_lock);
		return (int)0x80B80007u;        /* the non-.native module's busy */
	}
	char what[200];
	uint64_t size;
	memcpy(&size, p + MSGD_PARAM_SIZE_AT, sizeof size);
	if (size != MSGD_PARAM_SIZE && !MUT(36)) {
		snprintf(what, sizeof what, "a parameter size of %#llx (@0x30; every title read passes 0x88): no "
			 "source gives the fields of another size", (unsigned long long)size);
		no_source("sceMsgDialogOpen", what);
	}
	int32_t mode, user;
	memcpy(&mode, p + MSGD_PARAM_MODE, sizeof mode);
	memcpy(&user, p + MSGD_PARAM_USER_ID, sizeof user);
	if (mode != ARIEL_MSG_MODE_USER && mode != ARIEL_MSG_MODE_PROGRESS && mode != ARIEL_MSG_MODE_SYSTEM && !MUT(37)) {
		/* AnyPS5 reads such a mode as 1 (MsgDialogParam.hpp:58), its own fallback: the console's
		 * parameter error is the one in dispute */
		snprintf(what, sizeof what, "mode %d is outside 1..3 (the parameter error's code is in dispute: "
			 "0x80B80001 or 0x80B8000A)", (int)mode);
		no_source("sceMsgDialogOpen", what);
	}
	/* the pointers of the other modes: never set at the titles read, their meaning in no source */
	static const struct { uint32_t at; int32_t mode; const char *name; } subs[] = {
		{ MSGD_PARAM_USER_MSG, ARIEL_MSG_MODE_USER, "userMsgParam (@0x40)" },
		{ MSGD_PARAM_PROG_BAR, ARIEL_MSG_MODE_PROGRESS, "the progress bar parameter (@0x48)" },
		{ MSGD_PARAM_SYS_MSG, ARIEL_MSG_MODE_SYSTEM, "the system message parameter (@0x50)" },
	};
	for (unsigned i = 0; i < sizeof subs / sizeof subs[0]; i++)
		if (subs[i].mode != mode && param_ptr(p, subs[i].at) && !MUT(32)) {
			snprintf(what, sizeof what, "mode %d with %s set as well", (int)mode, subs[i].name);
			no_source("sceMsgDialogOpen", what);
		}
	int32_t type = 0, sys_type = 0;
	const char *msg = NULL;
	static char labels[2][ARIEL_DIALOG_LABEL_MAX];  /* type 9's, cut (label_copy); under g_lock */
	int with_labels = 0;
	if (mode == ARIEL_MSG_MODE_USER) {
		const struct msgd_user_msg *u = param_ptr(p, MSGD_PARAM_USER_MSG);
		if (!u) {
			no_source("sceMsgDialogOpen", "mode 1 with a NULL userMsgParam (@0x40)");
			pthread_mutex_unlock(&g_lock);
			return -1;
		}
		type = u->button_type;
		if (type == ARIEL_MSG_BUTTONS_LABELS) {
			/* the title's own two labels (amendment 3; the layout read at titles A's, E's and F's
			 * call sites, struct msgd_labels) */
			const struct msgd_labels *b = u->buttons;
			if (!b) {
				no_source("sceMsgDialogOpen", "button type 9 with a NULL labels pointer (userMsgParam @0x10)");
				pthread_mutex_unlock(&g_lock);
				return -1;
			}
			if (!b->label[0] || !b->label[1]) {
				no_source("sceMsgDialogOpen", "button type 9 with a NULL label (the labels @0 or @8)");
				pthread_mutex_unlock(&g_lock);
				return -1;
			}
			for (unsigned i = 0; i < sizeof b->reserved; i++)
				if (b->reserved[i] && !MUT(50))
					no_source("sceMsgDialogOpen", "button type 9 with a non-zero byte in the labels' "
						  "@0x10..0x2f (every title read zeroes them; their meaning is in no source)");
			const int sw = MUT(47);         /* 47: the labels swapped */
			label_copy(labels[0], b->label[sw]);
			label_copy(labels[1], b->label[!sw]);
			with_labels = !MUT(51);         /* 51: the labels not written to the page */
		} else if ((type < ARIEL_MSG_BUTTONS_OK || type > ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO) && !MUT(33)) {
			snprintf(what, sizeof what, "button type %d (only 0..4 are in a source, and 9, the titles' own "
				 "labels)", (int)type);
			no_source("sceMsgDialogOpen", what);
		} else if (u->buttons && !MUT(38))
			no_source("sceMsgDialogOpen", "button labels (userMsgParam @0x10) with a button type of 0..4");
		msg = u->msg;
		if (!msg)
			no_source("sceMsgDialogOpen", "mode 1 with a NULL message (userMsgParam @8)");
	} else if (mode == ARIEL_MSG_MODE_PROGRESS) {
		const struct msgd_bar_param *b = param_ptr(p, MSGD_PARAM_PROG_BAR);
		if (!b) {
			no_source("sceMsgDialogOpen", "mode 2 with a NULL progress bar parameter (@0x48)");
			pthread_mutex_unlock(&g_lock);
			return -1;
		}
		if (b->bar_type != 0 && !MUT(30)) {
			snprintf(what, sizeof what, "progress bar type %d (titles A and F pass 0; no source gives "
				 "another)", (int)b->bar_type);
			no_source("sceMsgDialogOpen", what);
		}
		msg = b->msg;
		if (!msg)
			no_source("sceMsgDialogOpen", "mode 2 with a NULL message (the progress bar parameter @8)");
	} else if (mode == ARIEL_MSG_MODE_SYSTEM) {
		const struct msgd_sys_param *s = param_ptr(p, MSGD_PARAM_SYS_MSG);
		if (!s) {
			no_source("sceMsgDialogOpen", "mode 3 with a NULL system message parameter (@0x50)");
			pthread_mutex_unlock(&g_lock);
			return -1;
		}
		sys_type = s->type;
		if (sys_type != ARIEL_MSG_SYS_PSN_COMMUNICATION && !MUT(21)) {
			snprintf(what, sizeof what, "mode 3 (a system message) of type %d: only type 6 is shown, the "
				 "others' words are in no source read (D3b)", (int)sys_type);
			no_source("sceMsgDialogOpen", what);
		}
		for (unsigned i = 0; i < sizeof s->reserved; i++)
			if (s->reserved[i] && !MUT(53))
				no_source("sceMsgDialogOpen", "mode 3 with a non-zero byte in the system message "
					  "parameter's @4..0x23 (their meaning is in no source)");
	}
	struct ariel_dialog_page *page = ariel_dialog_page_shared(NULL);
	if (!page) {
		const char *why = NULL;
		ariel_dialog_page_shared(&why);
		if (MUT(26)) {
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		char w[256];
		snprintf(w, sizeof w, "sceMsgDialogOpen: no launcher draws the message dialog (%s); returning ok\n", why);
		printf("[msg_dialog] %s", w);
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	const uint32_t len = msg ? msg_len_of(msg) : 0;
	/* a dialog still up is closed first (.native :71-84): its request aborted, so the page takes
	 * the new one (the launcher closes the old one, dialog_host.h "poll") */
	if (g_status == MSGD_STATUS_RUNNING && !MUT(6))
		ariel_dialog_abort(g_page, g_seq);
	g_page = page;
	g_mode = mode;
	g_buttons = mode == ARIEL_MSG_MODE_USER ? buttons_of(type) :
		    mode == ARIEL_MSG_MODE_SYSTEM && !MUT(54) ? 1 : 0;      /* a system message: one OK */
	if (!MUT(22))
		g_button_id = 1;
	/* the bar starts empty with the opening text (the launcher shows the request's message until a
	 * bar block comes, dialog_page.h) */
	g_bar_rate = 0;
	g_bar_len = mode == ARIEL_MSG_MODE_PROGRESS && !MUT(34) ? len : 0;
	if (g_bar_len)
		memcpy(g_bar_msg, msg, g_bar_len);
	if (mode == ARIEL_MSG_MODE_SYSTEM)
		g_seq = ariel_dialog_page_take_msg_system(page, "sceMsgDialogOpen", user,
							  MUT(52) ? 0u : (uint32_t)sys_type);
	else if (with_labels)
		g_seq = ariel_dialog_page_take_msg_labels(page, "sceMsgDialogOpen", MUT(35) ? 0 : user, (uint32_t)mode,
							  MUT(5) ? 0u : (uint32_t)type, (const uint8_t *)msg, len,
							  labels[0], labels[1]);
	else
		g_seq = ariel_dialog_page_take_msg(page, "sceMsgDialogOpen", ARIEL_DLG_KIND_MESSAGE, MUT(35) ? 0 : user,
						   (uint32_t)mode, MUT(5) ? 0u : (uint32_t)type, 0, (const uint8_t *)msg, len);
	g_status = MSGD_STATUS_RUNNING;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceMsgDialogUpdateStatus(void), int sceMsgDialogGetStatus(void): the status (Export.cpp:18-21),
 * the launcher's answer taken first, never waiting */
int sceMsgDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceMsgDialogUpdateStatus");
	const int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

int sceMsgDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceMsgDialogGetStatus");
	const int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

/* int sceMsgDialogGetResult(SceMsgDialogResult *result) (.native :53-63; 5e58891 Result.cpp:11-13
 * the same): before Initialize NOT_INITIALIZED (:55), then a NULL result ARG_NULL (:56), then not
 * FINISHED NOT_FINISHED (:57); else a
 * zeroed record with only result 0 and the button id filled, all 44 bytes copied out: mode 0 and the
 * 32 reserved bytes 0 (:58-61), 0. */
int sceMsgDialogGetResult(void *result)
{
	ARIEL_CALL("%p", result);
	pthread_mutex_lock(&g_lock);
	take_answer("sceMsgDialogGetResult");
	int ret = 0;
	if (MUT(44) && !result)
		ret = MSGD_ERROR_ARG_NULL;              /* 44: NULL checked before the status */
	else if (g_status == MSGD_STATUS_NONE && !MUT(41))
		ret = MSGD_ERROR_NOT_INITIALIZED;
	else if (!result)
		ret = MUT(12) ? 0 : MSGD_ERROR_ARG_NULL;
	else if (g_status != MSGD_STATUS_FINISHED && !MUT(11))
		ret = MSGD_ERROR_NOT_FINISHED;
	else {
		struct msgd_result r;
		memset(&r, 0, sizeof r);
		if (MUT(23))
			r.mode = g_mode;                /* 23: the mode written */
		r.result = MUT(9) && g_button_id == 2 ? 1 : MSGD_RESULT_OK;     /* 9: the cancel button as "canceled" */
		r.button_id = g_button_id;
		memcpy(result, &r, MUT(43) ? 12 : sizeof r);    /* 43: the reserved bytes left as they were */
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceMsgDialogClose(void): RUNNING: the launcher told (abort_seq), FINISHED, the button id kept,
 * 0; any other status, NONE included: NOT_RUNNING (.native :45-46) */
int sceMsgDialogClose(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceMsgDialogClose");
	int ret = 0;
	if (MUT(31) && g_status == MSGD_STATUS_NONE)
		ret = MSGD_ERROR_NOT_INITIALIZED;       /* 31: NOT_INITIALIZED before Initialize */
	else if (g_status != MSGD_STATUS_RUNNING)
		ret = MUT(14) ? 0 : MSGD_ERROR_NOT_RUNNING;
	else {
		if (!MUT(13))
			ariel_dialog_abort(g_page, g_seq);
		g_status = MSGD_STATUS_FINISHED;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceMsgDialogTerminate(void): a running dialog closed with no answer (abort_seq), NONE, 0;
 * before Initialize NOT_INITIALIZED (.native :87) */
int sceMsgDialogTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceMsgDialogTerminate");
	if (g_status == MSGD_STATUS_NONE) {
		pthread_mutex_unlock(&g_lock);
		return MUT(40) ? 0 : MSGD_ERROR_NOT_INITIALIZED;
	}
	if (g_status == MSGD_STATUS_RUNNING && !MUT(15))
		ariel_dialog_abort(g_page, g_seq);
	g_status = MSGD_STATUS_NONE;
	g_mode = 0;
	g_buttons = 0;
	g_button_id = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the checks every progress bar call shares (.native :97-113: a running dialog, else NOT_RUNNING,
 * NONE included; the rest a stop, the header); whether the call goes on (else *ret is its answer). g_lock held. */
static int bar_call_ok(const char *fn, int32_t target, int *ret)
{
	take_answer(fn);
	*ret = 0;
	if (MUT(42) && g_status == MSGD_STATUS_NONE) {
		*ret = MSGD_ERROR_NOT_INITIALIZED;      /* 42: NOT_INITIALIZED before Initialize */
		return 0;
	}
	if (g_status != MSGD_STATUS_RUNNING) {
		*ret = MUT(20) ? 0 : MSGD_ERROR_NOT_RUNNING;
		return 0;
	}
	if (g_mode != ARIEL_MSG_MODE_PROGRESS && !MUT(39))
		no_source(fn, "on a dialog that is not a progress bar (mode 1 or 3): .native stores nothing, the other "
			  "module refuses; what a PS5 does is not known");
	if (target != 0 && !MUT(19)) {
		char what[96];
		snprintf(what, sizeof what, "target %d (only 0, the one bar, is known)", (int)target);
		no_source(fn, what);
	}
	return 1;
}

/* int sceMsgDialogProgressBarSetValue(int32_t target, uint32_t rate): the rate (0..100) set, the bar
 * block rewritten, 0 */
int sceMsgDialogProgressBarSetValue(int32_t target, uint32_t rate)
{
	ARIEL_CALL("%d, %u", (int)target, (unsigned)rate);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (bar_call_ok("sceMsgDialogProgressBarSetValue", target, &ret)) {
		if (rate > MSGD_BAR_RATE_MAX && !MUT(18)) {
			char what[96];
			snprintf(what, sizeof what, "rate %u above 100 (the parameter error's code is in dispute)",
				 (unsigned)rate);
			no_source("sceMsgDialogProgressBarSetValue", what);
		}
		g_bar_rate = rate;
		bar_publish();
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceMsgDialogProgressBarInc(int32_t target, uint32_t delta): the rate raised by delta, stopping
 * at 100 (Ariel's, DESIGN.md), the whole value written to the bar block, 0 */
int sceMsgDialogProgressBarInc(int32_t target, uint32_t delta)
{
	ARIEL_CALL("%d, %u", (int)target, (unsigned)delta);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (bar_call_ok("sceMsgDialogProgressBarInc", target, &ret)) {
		uint32_t v = g_bar_rate + delta;
		if ((v < g_bar_rate && !MUT(45)) || (v > MSGD_BAR_RATE_MAX && !MUT(16)))
			v = MSGD_BAR_RATE_MAX;
		g_bar_rate = v;
		if (MUT(17))
			ariel_dialog_bar_write(g_page, g_seq, delta, g_bar_msg, g_bar_len);
		else
			bar_publish();
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceMsgDialogProgressBarSetMsg(int32_t target, const char *msg): the bar's message (UTF-8, cut
 * at its NUL, at most 1024 bytes, as the dialog's message) set, the rate kept, 0; a NULL message a
 * stop */
int sceMsgDialogProgressBarSetMsg(int32_t target, const char *msg)
{
	ARIEL_CALL("%d, %p", (int)target, (const void *)msg);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (bar_call_ok("sceMsgDialogProgressBarSetMsg", target, &ret)) {
		if (!msg)
			no_source("sceMsgDialogProgressBarSetMsg", "a NULL message");
		g_bar_len = msg_len_of(msg);
		memcpy(g_bar_msg, msg, g_bar_len);
		if (MUT(28))
			g_bar_rate = 0;
		bar_publish();
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}
