// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSaveDataDialog (the `.native` module the titles import): the system's save
 * data dialog over a title (research/libSceSaveDataDialog-spec.md). The 9 functions: the seven
 * titles D and E import between them (Initialize, Open, UpdateStatus, GetStatus, GetResult, Close,
 * Terminate) and the two progress bar calls of mode 5 (ProgressBarSetValue, ProgressBarInc; imported
 * by titles A and C, SetValue alone by title F; a mode 5 dialog needs them to move). The runtime
 * side of the dialog page's kind 5 (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 2, 6A, 7A,
 * approved 2026-11-25; system/libs/dialog_page.h): Open writes the user, the mode, the title's save
 * names and the fields of amendments 4 and 5 (below), the launcher draws the list (reading each
 * save's metadata itself through savedata_param.h, 7A), the message or the bar, and writes the answer; every later call of the title reads that answer without waiting for it (as msg_dialog.c).
 *
 * Sources, evidence level 3 (read by the proposal's author, not copied; the proposal's "Facts",
 * libSceSaveDataDialog): AnyPS5 6c1efc7 core/libs/prx/libSceSaveDataDialog.native/SaveDataDialog.hpp
 * :7-14 (the errors), :21 (mode 5, the progress bar), :23-24 (result OK 0, button OK 1), :26-28 (a
 * name: 32 bytes, the NUL inside), :30-36 (the items: userId, titleId, dirName, dirNameNum), :38-54
 * (the parameter: the common base's 48 bytes, size, mode, dispType, then the pointers animParam,
 * items, userMsgParam, sysMsgParam, errorCodeParam, progBarParam, userData, optionParam, wizardParam;
 * 152 bytes), :56-65 (the result: mode, result, buttonId, a dirName buffer the title gives, param,
 * userData); Export.cpp:69-93 (Open), :95-102 (mode 5 runs until the title's Close), :119-138 (SetValue
 * and Inc: target 0, a rate up to 100, only while running); core/libs/tests/GuestSaveDataDialog.cpp
 * :109-122 (mode 1, the list). 5e58891 libSceCommonDialog/CommonDialog.hpp:256-257 (result OK 0, user
 * canceled 1). The statuses (none 0, initialized 1, running 2, finished 3) are the common dialog's,
 * as libSceMsgDialog/Export.cpp:18-21 and libSceErrorDialog/Export.cpp:14-17 name them (the
 * proposal relays none for this library; title D waits for 3, the spec).
 *
 * The layout was checked at titles D's and E's own Open, GetResult and Close call sites (the spec,
 * "How the titles call it"): the parameter's size 0x98 @0x30, the mode @0x34, dispType @0x38, the
 * items @0x48, sysMsgParam @0x58, the 0x98 bytes zeroed first; the items block 0x60 bytes, userId @0.
 *
 * Mode 3, the system message (sdk/PROPOSAL-ime-dialog-channel-amendment4.md, 13A, 14A, 15A, 16A,
 * 17A, approved 2026-12-08; research/libSceSaveDataDialog-spec/mode3-facts.md): sysMsgParam -> 0x30
 * bytes, sysMsgType i32 @0, value u64 @8, 32 reserved bytes (PSTools/ps4_unjail SaveDataDialog.h
 * 952fff7 "H", names and values only; shadPS4 8317cf4 savedatadialog_ui.{h,cpp} "S", GPL-2.0, facts
 * restated, rank 6; titles D, E, F write @0 and @8 only). Types 1 NODATA, 2 CONFIRM, 3 OVERWRITE
 * (amendment 5, 25A), 4 NOSPACE, 6 FILE_CORRUPTED, 7 FINISHED, 8 NOSPACE_CONTINUABLE (the ones titles
 * D, E, F ask) go to the page as kind 5 mode 3 with sys_type, disp_type, sys_value and button_type
 * (0 OK; 1 YES/NO for types 2 and 3, S); the answer: OK or YES result 0 buttonId 1, NO result 0
 * buttonId 2 (14A, S's recent-SDK reading, rank 6 alone); Back does nothing on these types (15A, S),
 * so a cancel is a broken launcher.
 *
 * Modes 1 and 5 as the titles build them (sdk/PROPOSAL-ime-dialog-channel-amendment5.md, 19A to 25A,
 * approved 2026-12-09; research/libSceSaveDataDialog-spec/modes15-facts.md, title F's list and bar,
 * rank 2; H and S for the layouts): dispType 1..3 on every mode, carried as disp_type; animParam all
 * zero and optionParam (back, @4 zero) on every mode, back 1 (DISABLE) on a list a stop; items'
 * titleId the running title's, itemStyle 0..2 carried; newItem (0x38 bytes: title NULL, iconBuf and
 * iconSize both set or both not, 32 reserved bytes zero) carried as new_item, on a list only with
 * dispType 1 (20A; the icon is not carried); focusPos 0, or 6 on a list with focusPosDirName a save's
 * name (21A); progBarParam on mode 5 only (barType 0, msg NULL, sysMsgType 1 PROGRESS, the rest zero;
 * nothing carried: the words follow disp_type); a bar's dirNameNum with a NULL dirName is no names
 * (S). The page carries every field through ariel_dialog_request_save_fields (dialog_page.h, the UI
 * track's). GetResult on a list fills param from the chosen save's metadata (24A); the new item row
 * answers an empty dirName and leaves param as the title gave it (20A, S).
 *
 * The status machine: NONE 0 -Initialize-> INITIALIZED 1 -Open-> RUNNING 2 -> the launcher's answer
 * (modes 1, 3) or Close -> FINISHED 3 -Open-> RUNNING ...; Terminate -> NONE from any state but NONE (a
 * running dialog closed with no answer, abort_seq).
 *
 * Mode 1 (the list): the launcher answers end OK with ans_button 1 and the chosen name in ans_dir
 * (empty on an empty list and on the new item row), or end CANCELED (Back). GetResult gives result 0
 * (OK), buttonId 1 and the name into the title's dirName buffer, the chosen save's parameters (its
 * sce_sys/param.txt, savedata_param.h) into its param buffer (24A; nothing written with no name); after a Back result 1 (user canceled,
 * CommonDialog.hpp:257) and buttonId 0 (Ariel's: the page's ans_button, no source gives a button id
 * for a cancel), the buffer zeroed, param left as given. A name the launcher answers is checked with
 * libSceSaveData's name rule before any file is read (a broken launcher otherwise). Mode 5 (the
 * bar): no answer; the library keeps the rate (SetValue sets it, Inc adds and stops at 100, Ariel's as
 * DESIGN.md) and writes the whole value to the bar block; only the title's Close or Terminate ends it.
 *
 * No page (no launcher, a headless run): Open stops on every mode (17A), as before amendment 4.
 *
 * Every value no source gives is a named stop (ariel_stop), never a made-up answer (the list: the
 * spec, "The named stops").
 *
 * Guest pointers, Ariel's convention (ime_dialog.c): an unmapped pointer is not detected and the
 * title faults; a NULL one answers as the source answers, or stops.
 *
 * SAVEDATA_DIALOG_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..N each
 * break one rule, so system/test_savedata_dialog.c can show that it sees a broken library.
 */
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "process.h"
#include "dialog_page.h"
#include "dialog_share.h"
#include "savedata_param.h"

#ifndef SAVEDATA_DIALOG_MUTATION
#define SAVEDATA_DIALOG_MUTATION 0
#endif
#define MUT(n) (SAVEDATA_DIALOG_MUTATION == (n))

/* the common dialog's statuses (libSceMsgDialog/Export.cpp:18-21, libSceErrorDialog/Export.cpp:14-17) */
#define SDD_STATUS_NONE        0
#define SDD_STATUS_INITIALIZED 1
#define SDD_STATUS_RUNNING     2
#define SDD_STATUS_FINISHED    3
/* SaveDataDialog.hpp:7-14 (param 0x80B80001 and invalid state 0x80B80006 are never answered: the
 * first is in dispute, the proposal's "Facts"; no source read says when the second applies) */
#define SDD_ERROR_NOT_INITIALIZED     ((int)0x80B80003u)
#define SDD_ERROR_ALREADY_INITIALIZED ((int)0x80B80004u)
#define SDD_ERROR_NOT_FINISHED        ((int)0x80B80005u)
#define SDD_ERROR_NOT_RUNNING         ((int)0x80B8000Bu)
#define SDD_ERROR_ARG_NULL            ((int)0x80B8000Du)
/* SaveDataDialog.hpp:23-24; 5e58891 CommonDialog.hpp:256-257 */
#define SDD_RESULT_OK       0
#define SDD_RESULT_CANCELED 1
#define SDD_BUTTON_OK       1
/* the bar's highest rate (Export.cpp:119-138) */
#define SDD_BAR_RATE_MAX 100u

/* the parameter (SaveDataDialog.hpp:38-54, offsets for x64; size, mode, dispType, items and
 * sysMsgParam seen at titles D's and E's call sites, the rest inferred from the order): 0x98 bytes */
#define SDD_PARAM_SIZE      0x98u
#define SDD_PARAM_SIZE_AT   0x30u               /* int32, 0x98 */
#define SDD_PARAM_MODE      0x34u               /* int32 */
#define SDD_PARAM_DISP_TYPE 0x38u               /* int32, 1..3, the page's disp_type */
#define SDD_PARAM_ANIM      0x40u               /* the pointers (H's and S's order) */
#define SDD_PARAM_ITEMS     0x48u
#define SDD_PARAM_USER_MSG  0x50u
#define SDD_PARAM_SYS_MSG   0x58u
#define SDD_PARAM_ERROR     0x60u
#define SDD_PARAM_PROG_BAR  0x68u
#define SDD_PARAM_USER_DATA 0x70u
#define SDD_PARAM_OPTION    0x78u
#define SDD_PARAM_WIZARD    0x80u
#define SDD_PARAM_TAIL      0x88u               /* 16 bytes no field explains (both titles zero them) */

/* sysMsgParam: 0x30 bytes, the type i32 @0, the value u64 @8, 32 reserved @0x10 (H, S; T-D, T-E,
 * T-F allocate 0x30 and write @0 and @8 only) */
#define SDD_SYS_SIZE     0x30u
#define SDD_SYS_TYPE     0x00u
#define SDD_SYS_VALUE    0x08u
#define SDD_SYS_RESERVED 0x10u
/* animParam: 0x28 bytes, userOK u32 @0 and userCancel u32 @4 (DialogAnimation ON 0, OFF 1), 32
 * reserved bytes @8 (S savedatadialog_ui.h:35-38, 109-113, facts only; the name also H); T-D, T-F
 * zero the whole block */
#define SDD_ANIM_SIZE    0x28u
/* optionParam: 0x24 bytes (T-F), back u32 @0 ENABLE 0 / DISABLE 1 (H, S), @4.. reserved in H and S */
#define SDD_OPTION_SIZE  0x24u
#define SDD_OPTION_BACK_DISABLE 1u
/* progBarParam (mode 5): 0x30 bytes, barType u32 @0 (PERCENTAGE 0, the only value), msg ptr @8,
 * sysMsgType @0x10 (INVALID 0, PROGRESS 1, RESTORE 2), 28 reserved bytes @0x14 (H and S; T-F zeroes
 * it, then barType 0, msg NULL, sysMsgType 1) */
#define SDD_BAR_SIZE      0x30u
#define SDD_BAR_MSG       0x08u
#define SDD_BAR_SYS_TYPE  0x10u
#define SDD_BAR_RESERVED  0x14u
#define SDD_BAR_PROGRESS  1
/* newItem: 0x38 bytes, title ptr @0, iconBuf ptr @8, iconSize size_t @0x10, 32 reserved @0x18 (H and
 * S; T-F zeroes it, then iconBuf and iconSize when its icon file opens, title NULL) */
#define SDD_NEW_SIZE      0x38u
#define SDD_NEW_ICON      0x08u
#define SDD_NEW_ICON_SIZE 0x10u
#define SDD_NEW_RESERVED  0x18u
/* dispType SAVE 1, LOAD 2, DELETE 3 (H, S; H: INVALID 0) */
#define SDD_DISP_MIN 1
#define SDD_DISP_MAX 3
/* a title id's bytes as libSceSaveData compares them (research/clean-room/savedata.md section 2) */
#define SDD_TITLE_ID_LEN 10
/* button id NO (H, S) */
#define SDD_BUTTON_NO 2
/* 14A: the result of a press on a system message, S's recent-SDK reading (rank 6 alone, an open
 * question until title E arbitrates or a PS5 is measured): OK and YES result 0 buttonId 1, NO
 * result 0 buttonId 2. The one constant; SAVEDATA_DIALOG_MUTATION 62 is S's old-SDK reading. */
#define SDD_SYS_MSG_RESULT SDD_RESULT_OK

/* the items (H's and S's order; titles D and E zero 0x60 bytes and set userId, title F the fields
 * below, modes15-facts.md section 2) */
struct sdd_items {
	int32_t user_id;
	int32_t pad0_;
	const void *title_id;                   /* NULL or the running title's (16A, 19A) */
	const char (*dir_name)[ARIEL_DIALOG_SAVE_NAME];
	uint32_t dir_name_num;
	uint32_t pad1_;                         /* @0x1c, zero */
	const unsigned char *new_item;          /* @0x20, the newItem block or NULL (20A) */
	int32_t focus_pos;                      /* @0x28, LISTHEAD 0 .. DIRNAME 6 (21A: 0 and 6) */
	uint32_t pad2_;                         /* @0x2c, zero */
	const char *focus_name;                 /* @0x30, focusPosDirName: focusPos 6's name, else NULL */
	int32_t item_style;                     /* @0x38, 0..2 (22A) */
	uint8_t reserved[0x60 - 0x3c];          /* zero */
};
_Static_assert(offsetof(struct sdd_items, dir_name) == 0x10 && offsetof(struct sdd_items, dir_name_num) == 0x18 &&
	       offsetof(struct sdd_items, new_item) == 0x20 && offsetof(struct sdd_items, focus_pos) == 0x28 &&
	       offsetof(struct sdd_items, focus_name) == 0x30 && offsetof(struct sdd_items, item_style) == 0x38 &&
	       sizeof(struct sdd_items) == 0x60, "the items");

/* the result (SaveDataDialog.hpp:56-65, offsets for x64; result @4 read by title E, which zeroes
 * 0x48 bytes) */
struct sdd_result {
	int32_t mode;
	int32_t result;
	int32_t button_id;
	int32_t pad_;
	char (*dir_name)[ARIEL_DIALOG_SAVE_NAME];       /* the title's buffer, or NULL */
	void *param;                                    /* the chosen save's details, or NULL */
	void *user_data;
};
_Static_assert(offsetof(struct sdd_result, result) == 4 && offsetof(struct sdd_result, dir_name) == 0x10 &&
	       offsetof(struct sdd_result, user_data) == 0x20, "the result");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_status = SDD_STATUS_NONE;
static int32_t g_mode;                          /* the running or finished dialog's mode */
static int g_answered;                          /* finished by the launcher's answer (not by Close) */
static int32_t g_result, g_button_id;           /* that answer, as GetResult gives it */
static char g_dir[ARIEL_DIALOG_SAVE_NAME];      /* the chosen name (zeroed: none) */
static void *g_user_data;                       /* Open's userData, given back in the result */
static uint32_t g_seq;                          /* its request on the page */
static struct ariel_dialog_page *g_page;        /* the page its request is on */
static uint32_t g_bar_rate;                     /* mode 5: the bar's rate, rewritten after each change */
static uint32_t g_buttons;                      /* the request's button_type (mode 3: OK or YES/NO) */
static uint32_t g_sys_type;                     /* mode 3: the request's sys_type */
static int32_t g_user;                          /* the items' user (its saves' folder) */
static char g_first[ARIEL_DIALOG_SAVE_NAME];    /* the first item's name (zeroed: none) */

/* a value or an order no source gives an answer for: a named stop. Called with g_lock held. */
static void no_source(const char *fn, const char *what)
{
	char why[512];
	snprintf(why, sizeof why, "%s: %s: no source gives the answer\n", fn, what);
	ariel_stop(why);
}

/* a save's folder name: libSceSaveData's rule (savedata_param.h sd_name_ok,
 * research/clean-room/savedata.md section 2): a NUL within its 32 bytes, not empty, ".", "..", nor
 * holding '/', '\' or ':'. */
static int save_name_ok(const char *n)
{
	const char *end = memchr(n, 0, ARIEL_DIALOG_SAVE_NAME);
	return end && sd_name_ok(n, (size_t)(end - n));
}

/* Takes the answer of the running request, if the launcher wrote it. Called with g_lock held; fn
 * names the caller in a stop. */
static void take_answer(const char *fn)
{
	char why[256];
	if (g_status != SDD_STATUS_RUNNING || MUT(1))
		return;
	uint32_t end = 0, button = 0;
	char dir[ARIEL_DIALOG_SAVE_NAME];
	if (!ariel_dialog_answered_save(g_page, g_seq, &end, &button, dir))
		return;
	if (end == ARIEL_DLG_END_REFUSED && !MUT(2)) {
		snprintf(why, sizeof why, "%s: the launcher cannot show this save data dialog (end 3, refused; mode %d): "
			 "no PS5 status says so\n", fn, (int)g_mode);
		ariel_stop(why);
	}
	if (g_mode == ARIEL_SAVE_MODE_PROGRESS && !MUT(3)) {
		/* the bar is never answered, only closed (Export.cpp:95-102) */
		snprintf(why, sizeof why, "%s: the launcher answered a mode %d save data dialog (end %u): a broken "
			 "launcher\n", fn, (int)g_mode, (unsigned)end);
		ariel_stop(why);
	}
	const int sys = g_mode == ARIEL_SAVE_MODE_SYSMSG;
	if (sys && end == ARIEL_DLG_END_OK) {
		/* OK on 1, 4, 6, 7, 8; YES (1) or NO (2) on 2 and 3 (S); any other button: a broken launcher */
		const int two = g_buttons == ARIEL_MSG_BUTTONS_YES_NO;
		if (button != SDD_BUTTON_OK && !(two && button == SDD_BUTTON_NO) && !MUT(64)) {
			snprintf(why, sizeof why, "%s: the launcher answered button %u to system message type %u (%s): a "
				 "broken launcher\n", fn, (unsigned)button, (unsigned)g_sys_type,
				 two ? "YES 1 or NO 2 only" : "OK 1 only");
			ariel_stop(why);
		}
		/* 14A: OK and YES result 0 buttonId 1, NO result 0 buttonId 2 */
		g_result = SDD_SYS_MSG_RESULT;
		g_button_id = MUT(63) ? SDD_BUTTON_OK : (int32_t)button;
		if (MUT(62) && (!two || button == SDD_BUTTON_NO)) {
			g_result = SDD_RESULT_CANCELED;         /* S's old-SDK reading (14B) */
			g_button_id = 0;
		}
		/* GetResult's dirName: the first item's name when the message carries one, else zeroed (16A;
		 * S fills it from the first item) */
		memcpy(g_dir, g_first, sizeof g_dir);
		if (MUT(66))
			memset(g_dir, 0, sizeof g_dir);
		g_answered = 1;
		g_status = SDD_STATUS_FINISHED;
		return;
	}
	if (sys && end == ARIEL_DLG_END_CANCELED && !MUT(65)) {
		/* 15A: Back does nothing on these types (S takes it only where a Cancel is shown) */
		snprintf(why, sizeof why, "%s: the launcher answered a cancel to system message type %u (Back does "
			 "nothing on it, amendment 4 15A): a broken launcher\n", fn, (unsigned)g_sys_type);
		ariel_stop(why);
	}
	switch (end) {
	case ARIEL_DLG_END_OK:
		if (button != SDD_BUTTON_OK && !MUT(4)) {
			snprintf(why, sizeof why, "%s: the launcher answered button %u with OK (only 1 is known): a broken "
				 "launcher\n", fn, (unsigned)button);
			ariel_stop(why);
		}
		/* the chosen save's name: GetResult reads its metadata (24A), so libSceSaveData's rule holds; an
		 * empty one is the new item row or the empty list (20A) */
		if (dir[0] && !save_name_ok(dir) && !MUT(97)) {
			snprintf(why, sizeof why, "%s: the launcher answered \"%.31s\", not a save's name: a broken "
				 "launcher\n", fn, dir);
			ariel_stop(why);
		}
		g_result = SDD_RESULT_OK;
		g_button_id = MUT(5) ? 0 : SDD_BUTTON_OK;
		memcpy(g_dir, dir, sizeof g_dir);
		if (MUT(6))
			memset(g_dir, 0, sizeof g_dir);
		if (MUT(94) && !dir[0])
			memcpy(g_dir, g_first, sizeof g_dir);   /* the new item answered as the first name */
		break;
	case ARIEL_DLG_END_CANCELED:
		if (button != 0 && !MUT(7)) {
			snprintf(why, sizeof why, "%s: the launcher answered button %u with a cancel: a broken launcher\n",
				 fn, (unsigned)button);
			ariel_stop(why);
		}
		g_result = MUT(8) ? SDD_RESULT_OK : SDD_RESULT_CANCELED;
		g_button_id = 0;
		memset(g_dir, 0, sizeof g_dir);
		if (MUT(9))
			memcpy(g_dir, dir[0] ? dir : "x", 2);
		break;
	default:
		if (MUT(10))
			break;
		snprintf(why, sizeof why, "%s: the launcher answered an end Ariel does not know (%u)\n", fn,
			 (unsigned)end);
		ariel_stop(why);
		break;
	}
	g_answered = 1;
	g_status = SDD_STATUS_FINISHED;
}

/* the bar block: the bar's whole state (dialog_page.h, kind 5's mode 5; no message, the library has
 * no SetMsg). g_lock held. */
static void bar_publish(void)
{
	ariel_dialog_bar_write(g_page, MUT(11) ? 0 : g_seq, g_bar_rate, NULL, 0);
}

/* int sceSaveDataDialogInitialize(void): a second one ALREADY_INITIALIZED; else INITIALIZED, 0 */
int sceSaveDataDialogInitialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int ret = 0;
	if (g_status != SDD_STATUS_NONE && !MUT(12))
		ret = SDD_ERROR_ALREADY_INITIALIZED;
	else
		g_status = SDD_STATUS_INITIALIZED;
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

/* a block of a sub-parameter: every byte of [from, to) zero, else the named stop (what names the
 * block; mut the rule's mutant). g_lock held. */
static void zero_or_stop(const unsigned char *b, uint32_t from, uint32_t to, const char *what, const char *why,
			 int mut)
{
	char w[240];
	for (uint32_t i = from; i < to; i++)
		if (b[i] && !mut) {
			snprintf(w, sizeof w, "a non-zero byte in %s @%#x (%s)", what, (unsigned)i, why);
			no_source("sceSaveDataDialogOpen", w);
		}
}

/* int sceSaveDataDialogOpen(const SceSaveDataDialogParam *param): before Initialize NOT_INITIALIZED;
 * a NULL param ARG_NULL; then the named stops (the header, the spec); else mode 1, 3 or 5 to the page
 * (kind 5: the items' user and names, and the fields of amendments 4 and 5 through
 * ariel_dialog_request_save_fields), RUNNING, 0. A dialog still running: a stop (no source read says
 * whether the console closes it or refuses). */
int sceSaveDataDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	pthread_mutex_lock(&g_lock);
	const unsigned char *p = param;
	if (g_status == SDD_STATUS_NONE && !MUT(13)) {
		pthread_mutex_unlock(&g_lock);
		return SDD_ERROR_NOT_INITIALIZED;
	}
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		return MUT(14) ? 0 : SDD_ERROR_ARG_NULL;
	}
	char what[240];
	if (g_status == SDD_STATUS_RUNNING && !MUT(15))
		no_source("sceSaveDataDialogOpen", "a second Open while a save data dialog runs");
	int32_t size, mode, disp;
	memcpy(&size, p + SDD_PARAM_SIZE_AT, sizeof size);
	memcpy(&mode, p + SDD_PARAM_MODE, sizeof mode);
	memcpy(&disp, p + SDD_PARAM_DISP_TYPE, sizeof disp);
	if ((uint32_t)size != SDD_PARAM_SIZE && !MUT(16)) {
		snprintf(what, sizeof what, "a parameter size of %#x (@0x30; titles D and E pass 0x98): no source gives "
			 "the fields of another size", (unsigned)size);
		no_source("sceSaveDataDialogOpen", what);
	}
	if (mode == ARIEL_SAVE_MODE_SYSMSG && MUT(17))
		no_source("sceSaveDataDialogOpen", "mode 3 (a system message), stopped as before amendment 4");
	if (mode != ARIEL_SAVE_MODE_LIST && mode != ARIEL_SAVE_MODE_SYSMSG && mode != ARIEL_SAVE_MODE_PROGRESS &&
	    !MUT(18)) {
		snprintf(what, sizeof what, "mode %d (%sonly 1, the list, 3, the system message, and 5, the progress "
			 "bar, are in a source)", (int)mode, mode == 4 ? "an error code dialog, errorCodeParam @0x60, "
			 "inferred from one more title's call site; " : "");
		no_source("sceSaveDataDialogOpen", what);
	}
	const int sys = mode == ARIEL_SAVE_MODE_SYSMSG, list = mode == ARIEL_SAVE_MODE_LIST;
	const int bar = mode == ARIEL_SAVE_MODE_PROGRESS;
	/* dispType SAVE 1, LOAD 2, DELETE 3 on every mode (16A on mode 3, 19A on modes 1 and 5) */
	if ((disp < SDD_DISP_MIN || disp > SDD_DISP_MAX) && !(sys ? MUT(49) : MUT(19))) {
		if (sys)
			snprintf(what, sizeof what, "dispType %d on a system message (@0x38; SAVE 1, LOAD 2, DELETE 3 are "
				 "named; 0 is INVALID in one header, above 3 named by none)", (int)disp);
		else
			snprintf(what, sizeof what, "dispType %d on mode %d (@0x38; SAVE 1, LOAD 2, DELETE 3 are named; 0 "
				 "is INVALID in one header, above 3 named by none)", (int)disp, (int)mode);
		no_source("sceSaveDataDialogOpen", what);
	}
	/* the sub-parameters: animParam and optionParam on every mode, sysMsgParam on mode 3, progBarParam
	 * on mode 5 (16A, 19A); userMsgParam, errorCodeParam, wizardParam on none (no title read sets
	 * them on these modes) */
	static const struct { uint32_t at; const char *name; int modes; } subs[] = {
		{ SDD_PARAM_ANIM, "animParam (@0x40)", 1 << 1 | 1 << 3 | 1 << 5 },
		{ SDD_PARAM_USER_MSG, "userMsgParam (@0x50)", 0 },
		{ SDD_PARAM_SYS_MSG, "sysMsgParam (@0x58)", 1 << 3 },
		{ SDD_PARAM_ERROR, "errorCodeParam (@0x60)", 0 },
		{ SDD_PARAM_PROG_BAR, "progBarParam (@0x68)", 1 << 5 },
		{ SDD_PARAM_OPTION, "optionParam (@0x78)", 1 << 1 | 1 << 3 | 1 << 5 },
		{ SDD_PARAM_WIZARD, "wizardParam (@0x80)", 0 },
	};
	for (unsigned i = 0; i < sizeof subs / sizeof subs[0]; i++) {
		const int every = subs[i].modes == (1 << 1 | 1 << 3 | 1 << 5);
		const int ok = mode >= 0 && mode < 31 && (subs[i].modes >> mode & 1) && !(MUT(72) && !sys && every);
		if (param_ptr(p, subs[i].at) && !ok && !MUT(20)) {
			snprintf(what, sizeof what, "mode %d with %s set", (int)mode, subs[i].name);
			no_source("sceSaveDataDialogOpen", what);
		}
	}
	for (uint32_t i = SDD_PARAM_TAIL; i < SDD_PARAM_SIZE; i++)
		if (p[i] && !MUT(21))
			no_source("sceSaveDataDialogOpen", "a non-zero byte in the parameter's @0x88..0x97 (no field of the "
				  "source explains them; titles D and E zero them)");
	/* animParam: all zero accepted, no effect (userOK and userCancel ON 0, S; the drawing and its
	 * animation are the launcher's); a non-zero byte: an animation turned OFF or a reserved byte */
	const unsigned char *anim = param_ptr(p, SDD_PARAM_ANIM);
	if (anim)
		zero_or_stop(anim, 0, SDD_ANIM_SIZE, "animParam's", "an animation turned OFF or a reserved byte: no title "
			     "read sets one; titles D and F zero its 0x28 bytes", MUT(51));
	/* optionParam: back 0 accepted; 1 (DISABLE) on a list a stop (S hides Back, no title read asks
	 * it), no effect on a bar or a message (15A, 19A); @4 and the rest: stops */
	const unsigned char *opt = param_ptr(p, SDD_PARAM_OPTION);
	if (opt) {
		uint32_t back, at4;
		memcpy(&back, opt, sizeof back);
		memcpy(&at4, opt + 4, sizeof at4);
		if (back > SDD_OPTION_BACK_DISABLE && !MUT(54)) {
			snprintf(what, sizeof what, "optionParam's back %u (@0; ENABLE 0 and DISABLE 1 are named)",
				 (unsigned)back);
			no_source("sceSaveDataDialogOpen", what);
		}
		if (list && back == SDD_OPTION_BACK_DISABLE && !MUT(74))
			no_source("sceSaveDataDialogOpen", "optionParam's back 1 (DISABLE) on a list (one emulator hides Back; "
				  "no title read asks it, title F's list passes 0)");
		if (at4 && !MUT(52)) {
			snprintf(what, sizeof what, "optionParam's @4 = %u (reserved in both headers; title F sets 1 "
				 "under a condition of its own, its meaning unknown)", (unsigned)at4);
			no_source("sceSaveDataDialogOpen", what);
		}
		zero_or_stop(opt, 8, SDD_OPTION_SIZE, "optionParam's", "reserved in both headers", MUT(53));
	}
	struct ariel_dialog_save_fields f;
	memset(&f, 0, sizeof f);
	if (sys) {
		const unsigned char *sm = param_ptr(p, SDD_PARAM_SYS_MSG);
		if (!sm)
			no_source("sceSaveDataDialogOpen", "a system message with a NULL sysMsgParam (@0x58): no type");
		int32_t type;
		uint64_t value;
		memcpy(&type, sm + SDD_SYS_TYPE, sizeof type);
		memcpy(&value, sm + SDD_SYS_VALUE, sizeof value);
		zero_or_stop(sm, SDD_SYS_RESERVED, SDD_SYS_SIZE, "sysMsgParam's reserved", "@0x10..0x2f reserved in both "
			     "headers; titles D, E, F write @0 and @8 only", MUT(50));
		/* the types titles D, E, F ask; the other named ones and the unnamed ones: stops */
		static const char *const named[] = { [3] = "OVERWRITE", [5] = "PROGRESS", [10] = "CORRUPTED_AND_DELETED",
						     [11] = "CORRUPTED_AND_CREATED", [13] = "CORRUPTED_AND_RESTORE",
						     [14] = "TOTAL_SIZE_EXCEEDED" };
		const int asked = type == 1 || type == 2 || (type == 3 && !MUT(75)) || type == 4 || type == 6 ||
				  type == 7 || type == 8;
		const char *name = type >= 0 && type < (int32_t)(sizeof named / sizeof named[0]) ? named[type] : NULL;
		if (!asked && name && !MUT(47)) {
			snprintf(what, sizeof what, "system message type %d (%s): no title read asks it; its buttons only "
				 "in one emulator", (int)type, name);
			no_source("sceSaveDataDialogOpen", what);
		}
		if (!asked && !name && !MUT(48)) {
			snprintf(what, sizeof what, "system message type %d: named by no source%s", (int)type,
				 type == 0 ? " (INVALID in one header)" : "");
			no_source("sceSaveDataDialogOpen", what);
		}
		f.sys_type = MUT(58) ? 0 : (uint32_t)type;
		f.sys_value = MUT(60) ? (uint32_t)value : value;
		/* YES / NO on CONFIRM and OVERWRITE (S), one OK on the others */
		const int yes_no = (type == 2 && !MUT(61)) || (type == 3 && !MUT(76));
		f.button_type = yes_no ? ARIEL_MSG_BUTTONS_YES_NO : ARIEL_MSG_BUTTONS_OK;
	}
	/* progBarParam (mode 5, 19A): barType 0, msg NULL, sysMsgType 1 (PROGRESS), the rest zero; nothing
	 * carried (the bar's words follow disp_type); NULL as before amendment 5 */
	const unsigned char *pb = bar ? param_ptr(p, SDD_PARAM_PROG_BAR) : NULL;
	if (pb) {
		uint32_t bar_type;
		int32_t bar_sys;
		memcpy(&bar_type, pb, sizeof bar_type);
		memcpy(&bar_sys, pb + SDD_BAR_SYS_TYPE, sizeof bar_sys);
		if (bar_type && !MUT(89)) {
			snprintf(what, sizeof what, "progBarParam's barType %u (@0; PERCENTAGE 0 is the only one named)",
				 (unsigned)bar_type);
			no_source("sceSaveDataDialogOpen", what);
		}
		zero_or_stop(pb, 4, SDD_BAR_MSG, "progBarParam's", "padding; title F zeroes the block", MUT(92));
		if (param_ptr(pb, SDD_BAR_MSG) && !MUT(90))
			no_source("sceSaveDataDialogOpen", "progBarParam's msg set (@8: the title's own words on the bar; no "
				  "title read sets them)");
		if (bar_sys != SDD_BAR_PROGRESS && !MUT(91)) {
			snprintf(what, sizeof what, "progBarParam's sysMsgType %d (@0x10; PROGRESS 1 is the one a title "
				 "read asks; INVALID 0, RESTORE 2)", (int)bar_sys);
			no_source("sceSaveDataDialogOpen", what);
		}
		zero_or_stop(pb, SDD_BAR_SYS_TYPE + 4, SDD_BAR_SIZE, "progBarParam's", "reserved in both headers", MUT(92));
	}
	const struct sdd_items *it = param_ptr(p, SDD_PARAM_ITEMS);
	if (!it)
		no_source("sceSaveDataDialogOpen", "a NULL items pointer (@0x48)");
	if (it->title_id) {
		/* the running title's own id accepted (its own saves), compared as libSceSaveData does */
		const char *id = ariel_title_id();
		if ((!id || strncmp(it->title_id, id, SDD_TITLE_ID_LEN)) && !(sys ? MUT(55) : MUT(22))) {
			snprintf(what, sizeof what, "the items' titleId \"%.10s\" is not this title's (%s): another title's "
				 "saves are not implemented", (const char *)it->title_id, id ? id : "no title id");
			no_source("sceSaveDataDialogOpen", what);
		}
	}
	const int mut_items = sys ? MUT(57) : MUT(23);
	zero_or_stop((const unsigned char *)it, 0x1c, 0x20, "the items'", "padding: zero at titles D, E, F", mut_items);
	zero_or_stop((const unsigned char *)it, 0x2c, 0x30, "the items'", "padding: zero at titles D, E, F", mut_items);
	zero_or_stop((const unsigned char *)it, 0x3c, 0x60, "the items'", "reserved: zero at titles D, E, F", mut_items);
	/* itemStyle 0..2 (H, S), carried (22A: the list's rows; no effect on a bar or a message) */
	if ((uint32_t)it->item_style > ARIEL_SAVE_ITEM_STYLE_MAX && !MUT(56)) {
		snprintf(what, sizeof what, "the items' itemStyle %d (@0x38; 0..2 are named)", (int)it->item_style);
		no_source("sceSaveDataDialogOpen", what);
	}
	f.item_style = MUT(88) ? 0 : (uint32_t)it->item_style;
	/* newItem (20A, 25A): the "new saved data" row; on a list only with dispType 1 (S draws it on SAVE
	 * only), on a bar or a message with any dispType; its icon not carried */
	if (it->new_item) {
		const unsigned char *ni = it->new_item;
		if (sys && MUT(99))
			no_source("sceSaveDataDialogOpen", "a non-zero byte in the items' @0x20, stopped as before amendment 5");
		if (list && disp != ARIEL_SAVE_DISP_SAVE && !MUT(79)) {
			snprintf(what, sizeof what, "the items' newItem on a list of dispType %d (the new saved data row is "
				 "a save's: dispType 1; one emulator draws it on SAVE only)", (int)disp);
			no_source("sceSaveDataDialogOpen", what);
		}
		if (param_ptr(ni, 0) && !MUT(78))
			no_source("sceSaveDataDialogOpen", "newItem's title set (@0: the row's own words; no title read sets "
				  "them, title F passes NULL)");
		const void *icon = param_ptr(ni, SDD_NEW_ICON);
		uint64_t icon_size;
		memcpy(&icon_size, ni + SDD_NEW_ICON_SIZE, sizeof icon_size);
		if (!icon != !icon_size && !MUT(80)) {
			snprintf(what, sizeof what, "newItem's iconBuf %s with iconSize %llu (both set or both not, as "
				 "title F passes them)", icon ? "set" : "NULL", (unsigned long long)icon_size);
			no_source("sceSaveDataDialogOpen", what);
		}
		zero_or_stop(ni, SDD_NEW_RESERVED, SDD_NEW_SIZE, "newItem's", "reserved in both headers", MUT(81));
		f.new_item = MUT(77) ? 0 : 1;
	}
	/* focusPos (21A): 0 LISTHEAD, or 6 DIRNAME on a list with focusPosDirName a save's name; the
	 * others asked by no title read; on a bar or a message 0 only */
	if (it->focus_pos == ARIEL_SAVE_FOCUS_DIRNAME && list) {
		if (!it->focus_name && !MUT(85))
			no_source("sceSaveDataDialogOpen", "focusPos 6 (DIRNAME) with a NULL focusPosDirName (@0x30)");
		if (it->focus_name && !save_name_ok(it->focus_name) && !MUT(86)) {
			snprintf(what, sizeof what, "focusPosDirName \"%.31s\" is not a save's name (libSceSaveData's rule, "
				 "savedata_param.h sd_name_ok: a NUL within 32 bytes, not empty, \".\" or \"..\", no '/', '\\' "
				 "or ':')", it->focus_name);
			no_source("sceSaveDataDialogOpen", what);
		}
		f.focus_pos = MUT(82) ? 0 : ARIEL_SAVE_FOCUS_DIRNAME;
		if (it->focus_name && !MUT(83))
			memcpy(f.focus_name, it->focus_name, strnlen(it->focus_name, ARIEL_DIALOG_SAVE_NAME - 1));
	} else if (it->focus_pos != ARIEL_SAVE_FOCUS_LISTHEAD) {
		if (list && !MUT(84)) {
			snprintf(what, sizeof what, "focusPos %d on a list (@0x28; LISTHEAD 0 and DIRNAME 6 are carried, the "
				 "others asked by no title read)", (int)it->focus_pos);
			no_source("sceSaveDataDialogOpen", what);
		}
		if (!list && !MUT(87)) {
			snprintf(what, sizeof what, "focusPos %d on mode %d (@0x28; a list's initial focus: 0 only here)",
				 (int)it->focus_pos, (int)mode);
			no_source("sceSaveDataDialogOpen", what);
		}
	} else if (it->focus_name && !MUT(100)) {
		no_source("sceSaveDataDialogOpen", "focusPosDirName set (@0x30) with focusPos 0 (LISTHEAD): no title read "
			  "sets it");
	}
	/* dirNameNum with a NULL dirName: a bar's is no names (S; title F's bar for a save not yet
	 * written); a list's or a message's a stop */
	uint32_t count = it->dir_name_num;
	if (count && !it->dir_name) {
		if (!bar)
			no_source("sceSaveDataDialogOpen", "the items' dirNameNum set with a NULL dirName");
		count = MUT(93) ? it->dir_name_num : 0;
	}
	/* mode 3: each name the title gives is a save's folder name (GetResult reads the first one's
	 * metadata, the launcher may read them too), so libSceSaveData's rule holds for each */
	const uint32_t nn = count < ARIEL_DIALOG_SAVES_MAX ? count : ARIEL_DIALOG_SAVES_MAX;
	for (uint32_t i = 0; sys && i < nn; i++)
		if (!save_name_ok(it->dir_name[i]) && !MUT(73)) {
			snprintf(what, sizeof what, "the items' dirName[%u] \"%.31s\" is not a save's name (libSceSaveData's "
				 "rule, savedata_param.h sd_name_ok: a NUL within 32 bytes, not empty, \".\" or \"..\", no '/', "
				 "'\\' or ':')", (unsigned)i, it->dir_name[i]);
			no_source("sceSaveDataDialogOpen", what);
		}
	f.disp_type = (sys ? MUT(59) : MUT(98)) ? 0 : (uint32_t)disp;
	struct ariel_dialog_page *page = ariel_dialog_page_shared(NULL);
	if (!page) {
		const char *why = NULL;
		ariel_dialog_page_shared(&why);
		if (MUT(24)) {
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		char w[256];
		snprintf(w, sizeof w, "sceSaveDataDialogOpen: no launcher draws the save data dialog (%s)\n", why);
		ariel_stop(w);
	}
	g_page = page;
	g_mode = mode;
	g_answered = 0;
	g_result = SDD_RESULT_OK;
	g_button_id = 0;
	memset(g_dir, 0, sizeof g_dir);
	g_user_data = MUT(25) ? NULL : (void *)param_ptr(p, SDD_PARAM_USER_DATA);
	g_bar_rate = 0;
	g_buttons = f.button_type;
	g_sys_type = f.sys_type;
	g_user = it->user_id;
	/* the first item's name: mode 3's GetResult dirName and param (16A); NUL-padded */
	memset(g_first, 0, sizeof g_first);
	if (nn && it->dir_name && it->dir_name[0][0])
		memcpy(g_first, it->dir_name[0], strnlen(it->dir_name[0], ARIEL_DIALOG_SAVE_NAME - 1));
	/* the names as the title gave them, its count as given (the launcher refuses more than 256), and
	 * the fields of amendments 4 and 5 */
	g_seq = ariel_dialog_page_take_save(page, "sceSaveDataDialogOpen", MUT(26) ? 0 : it->user_id,
					    MUT(27) ? (uint32_t)ARIEL_SAVE_MODE_LIST : (uint32_t)mode,
					    count ? it->dir_name : NULL, MUT(28) && count ? count - 1u : count, &f);
	g_status = SDD_STATUS_RUNNING;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* int sceSaveDataDialogUpdateStatus(void), int sceSaveDataDialogGetStatus(void): the status, the
 * launcher's answer taken first, never waiting */
int sceSaveDataDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceSaveDataDialogUpdateStatus");
	const int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

int sceSaveDataDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceSaveDataDialogGetStatus");
	const int s = g_status;
	pthread_mutex_unlock(&g_lock);
	return s;
}

/* GetResult's param: the named save's parameters, read through savedata_param.h from the save's
 * metadata file as libSceSaveData keeps it (<root>/user/home/<user %08x>/savedata_prospero/<title
 * id>/<name>/sce_sys/param.txt, sdk/PROPOSAL-storage-layout.md 4A; research/clean-room/savedata.md
 * item F): mode 3's first item (16A), a list's chosen save (24A). name passed libSceSaveData's rule
 * (Open for mode 3, take_answer for a list), so the path stays in the title's folder. No metadata, or
 * parameters not whole (a save the title never gave any, a file that is not Ariel's format): a stop
 * (no source says what the console gives; on a list only a broken launcher shows a save without
 * whole parameters, 23A). g_lock held. */
static void param_read(const char *name, void *out)
{
	char console[256], path[4300], what[200];
	const char *id = ariel_title_id();
	if (!id)
		no_source("sceSaveDataDialogGetResult", "the param of a named save with no title id (no saves)");
	snprintf(console, sizeof console, "/user/home/%08x/savedata_prospero/%s/%s", (unsigned)g_user, id, name);
	struct sd_meta m;
	const int rd = ariel_root_path(path, sizeof path, console) ? -1 : sd_meta_read(path, &m);
	if (rd == -1) {
		if (MUT(70) || (MUT(96) && g_mode == ARIEL_SAVE_MODE_LIST))
			return;
		if (g_mode == ARIEL_SAVE_MODE_LIST)
			snprintf(what, sizeof what, "the param of the save \"%s\" chosen on the list, which has no metadata "
				 "(the launcher shows no such row: a broken launcher)", name);
		else
			snprintf(what, sizeof what, "the param of the save \"%s\" the message names, which has no metadata",
				 name);
		no_source("sceSaveDataDialogGetResult", what);
	}
	if ((rd || !m.has_param) && !MUT(71)) {
		snprintf(what, sizeof what, "the save \"%s\"'s metadata %s", name,
			 rd ? "is not Ariel's format (sce_sys/param.txt)" : "holds no whole parameters");
		no_source("sceSaveDataDialogGetResult", what);
	}
	memcpy(out, &m.p, sizeof m.p);
}

/* int sceSaveDataDialogGetResult(SceSaveDataDialogResult *result): before Initialize NOT_INITIALIZED,
 * a NULL result ARG_NULL, not FINISHED NOT_FINISHED; else mode, result, buttonId, the chosen name
 * into the title's dirName buffer (when given) and Open's userData, 0; the param buffer (when given)
 * filled from the named save's metadata: mode 3's first item (16A), a list's chosen save (24A); with no
 * name (a message naming none, the new item row, Back, the empty list) left as the title gave it. A
 * dialog the title closed: a stop (the header). */
int sceSaveDataDialogGetResult(void *result)
{
	ARIEL_CALL("%p", result);
	pthread_mutex_lock(&g_lock);
	take_answer("sceSaveDataDialogGetResult");
	int ret = 0;
	if (g_status == SDD_STATUS_NONE && !MUT(29))
		ret = SDD_ERROR_NOT_INITIALIZED;
	else if (!result)
		ret = MUT(30) ? 0 : SDD_ERROR_ARG_NULL;
	else if (g_status != SDD_STATUS_FINISHED && !MUT(31))
		ret = SDD_ERROR_NOT_FINISHED;
	else {
		struct sdd_result *r = result;
		if (!g_answered && !MUT(32))
			no_source("sceSaveDataDialogGetResult", "the result of a save data dialog the title closed (the "
				  "source's values are OK 0 and button 1 only; what a PS5 reports here is not known)");
		const int sys = g_mode == ARIEL_SAVE_MODE_SYSMSG;
		if (r->param && sys) {
			/* 16A: the named save's parameters read whole; no name: left as the title gave it */
			if (g_first[0] && !MUT(68))
				param_read(g_first, r->param);
			else if (!g_first[0] && MUT(69))
				memset(r->param, 0, sizeof(struct sd_param));
		}
		if (r->param && !sys) {
			/* 24A: the chosen save's parameters read whole; the new item, Back, the empty list: left
			 * as the title gave it (S) */
			if (g_dir[0] && !MUT(33))
				param_read(g_dir, r->param);
			else if (!g_dir[0] && MUT(95))
				memset(r->param, 0, sizeof(struct sd_param));
		}
		r->mode = MUT(34) ? 0 : g_mode;
		r->result = g_result;
		r->button_id = g_button_id;
		if (r->dir_name && !MUT(35) && !(MUT(67) && sys && !g_dir[0]))
			memcpy(*r->dir_name, g_dir, sizeof g_dir);
		r->user_data = g_user_data;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceSaveDataDialogClose(const SceSaveDataDialogCloseParam *param): RUNNING: the launcher told
 * (abort_seq), FINISHED, 0; any other status NOT_RUNNING. The parameter is not read (no source gives
 * its layout; title E passes 0x24 zeroed bytes); NULL is a stop. */
int sceSaveDataDialogClose(const void *param)
{
	ARIEL_CALL("%p", param);
	pthread_mutex_lock(&g_lock);
	take_answer("sceSaveDataDialogClose");
	int ret = 0;
	if (g_status != SDD_STATUS_RUNNING)
		ret = MUT(36) ? 0 : SDD_ERROR_NOT_RUNNING;
	else {
		if (!param && !MUT(37))
			no_source("sceSaveDataDialogClose", "a NULL close parameter (title E passes one)");
		if (!MUT(38))
			ariel_dialog_abort(g_page, g_seq);
		g_status = SDD_STATUS_FINISHED;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceSaveDataDialogTerminate(void): a running dialog closed with no answer (abort_seq), NONE, 0;
 * before Initialize NOT_INITIALIZED */
int sceSaveDataDialogTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	take_answer("sceSaveDataDialogTerminate");
	if (g_status == SDD_STATUS_NONE) {
		pthread_mutex_unlock(&g_lock);
		return MUT(39) ? 0 : SDD_ERROR_NOT_INITIALIZED;
	}
	if (g_status == SDD_STATUS_RUNNING && !MUT(40))
		ariel_dialog_abort(g_page, g_seq);
	g_status = SDD_STATUS_NONE;
	g_mode = 0;
	g_answered = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the checks both bar calls share (Export.cpp:119-138: only while running, else NOT_RUNNING; target
 * 0, a value up to 100, its refusal's code in dispute: a stop); whether the call goes on (else *ret
 * is its answer). g_lock held. */
static int bar_call_ok(const char *fn, int32_t target, uint32_t value, int *ret)
{
	take_answer(fn);
	*ret = 0;
	if (g_status != SDD_STATUS_RUNNING) {
		*ret = MUT(41) ? 0 : SDD_ERROR_NOT_RUNNING;
		return 0;
	}
	char what[128];
	if (g_mode != ARIEL_SAVE_MODE_PROGRESS && !MUT(42))
		no_source(fn, "on a save data dialog that is not a progress bar (mode 1)");
	if (target != 0 && !MUT(43)) {
		snprintf(what, sizeof what, "target %d (only 0, the one bar, is in the source)", (int)target);
		no_source(fn, what);
	}
	if (value > SDD_BAR_RATE_MAX && !MUT(44)) {
		snprintf(what, sizeof what, "a value of %u above 100 (the source refuses it; the parameter error's "
			 "code is in dispute: 0x80B80001 or 0x80B8000A)", (unsigned)value);
		no_source(fn, what);
	}
	return 1;
}

/* int sceSaveDataDialogProgressBarSetValue(int32_t target, uint32_t rate): the rate (0..100) set, the
 * bar block rewritten, 0 */
int sceSaveDataDialogProgressBarSetValue(int32_t target, uint32_t rate)
{
	ARIEL_CALL("%d, %u", (int)target, (unsigned)rate);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (bar_call_ok("sceSaveDataDialogProgressBarSetValue", target, rate, &ret)) {
		g_bar_rate = rate;
		bar_publish();
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* int sceSaveDataDialogProgressBarInc(int32_t target, uint32_t delta): the rate raised by delta
 * (0..100), stopping at 100 (Ariel's, DESIGN.md), the whole value written to the bar block, 0 */
int sceSaveDataDialogProgressBarInc(int32_t target, uint32_t delta)
{
	ARIEL_CALL("%d, %u", (int)target, (unsigned)delta);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (bar_call_ok("sceSaveDataDialogProgressBarInc", target, delta, &ret)) {
		uint32_t v = g_bar_rate + delta;
		if (v > SDD_BAR_RATE_MAX && !MUT(45))
			v = SDD_BAR_RATE_MAX;
		g_bar_rate = v;
		if (MUT(46))
			ariel_dialog_bar_write(g_page, g_seq, delta, NULL, 0);
		else
			bar_publish();
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}
