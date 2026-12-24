/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the dialog page: how a title's system dialog (first a libSceImeDialog text
 * field) reaches the launcher, which draws it (sdk/PROPOSAL-ime-dialog-channel.md, 1A, 2A, 3A,
 * "Concretely"). Header-only, both sides' helpers here, as the status page (frame_ring.h).
 *
 * One block in a memfd the launcher makes and passes in ARIEL_DIALOG_FD, as it passes ARIEL_PERF_FD
 * (frame_ring.h) and ARIEL_END_FD (ariel/title_end.h). The launcher writes the header (size, then
 * magic) before it starts the title, so the runtime that finds no magic knows no launcher draws its
 * dialogs. Each word has one writer: magic, size, the answer (ans_seq, end, ans_len, ans) and the
 * live block (edit_*), ans_button and ans_dir the launcher's; the request (req_seq, kind, max,
 * enter, text_len, text, kinds 3 and 4's user, mode, button_type, code, msg_len, msg, kind 5's
 * save_count, save_names and sys_type .. focus_name, and kind 3 type 9's btn_label), abort_seq, the set block (set_*) and the bar block (bar_*) the runtime's.
 * Neither side waits for the other: the runtime raises req_seq and reads ans_seq when the title
 * asks for its status, the launcher looks every 10 ms (title_loop, as for Home).
 *
 * The size: the proposal said "one 8 KiB block"; the two texts alone take 8 KiB (2 x 2048 UTF-16
 * units), so the page is sizeof(struct ariel_dialog_page), 8236 bytes with kind 1's fields alone
 * (16460 with kind 2's blocks, 26776 with kinds 3 to 5's, 27032 with type 9's labels, 27096 with
 * kind 5's fields of amendments 4 and 5, below), and
 * `size` must equal it.
 *
 * req_seq is a sequence count (Ariel's rule, refining the proposal's "raised by one, written
 * last", after Linux's seqcount, include/linux/seqlock.h: odd while the writer is inside, a write
 * barrier after the first increment and before the second, the reader retrying when the count
 * moved): odd while the runtime writes a request, even again once it is whole, raised by 2 per
 * request (the first request is 2; 0 is skipped when the count wraps, so 0 always means "never
 * asked"). The reason: a title may abort a dialog and ask for the next one at once, and the launcher
 * may be copying the previous request at that moment; the count tells it the copy is torn. The
 * launcher copies the fields, fences, reads req_seq again and drops the copy when it moved.
 *
 * abort_seq = a request's seq once the title aborted or ended it (sceImeDialogAbort / Term): the
 * launcher closes that keyboard with no answer, or never opens it. ans_seq = a request's seq once
 * its answer (end, ans_len, ans) is whole, written last (release); the runtime reads it (acquire)
 * and only then the answer. The launcher answers only its current request, so the runtime reads
 * the answer of the request it made last; reading an older one while a newer is answered is the
 * library's to avoid.
 *
 * Kind 2, the IME panel (libSceIme, the proposal's Amendment 1, 5A, approved 2026-11-24): the same
 * request and answer, and two blocks appended after the answer. The live block (edit_seq, edit_req,
 * edit_len, edit_caret, edit) is the launcher's: its field's whole text and caret, rewritten after
 * every edit while the keyboard of request edit_req is up. The set block (set_seq, set_req, set_len,
 * set_caret, set) is the runtime's: the text and caret the title set (sceImeSetText /
 * sceImeSetCaret) or the library committed, for the launcher to put in its field. Both counts are
 * seqcounts as req_seq (odd while their writer is inside, +2 per write, 0 never written), and each
 * reader copies, fences, reads the count again and drops a torn copy (it looks again later; neither
 * side waits). The panel ends as a text field does: Done is ans_seq with end OK (ans the final text),
 * Close end CANCELED, sceImeClose abort_seq.
 *
 * The size with kind 2's blocks: 8236 bytes for kind 1's fields, then 16 + 4096 + 16 + 4096 for the
 * two blocks: 16460.
 *
 * Kinds 3 and 4, the message dialog (libSceMsgDialog) and the error dialog (libSceErrorDialog)
 * (the proposal's Amendment 2, 6A, 8A, approved 2026-11-25): the same request, abort and answer
 * words, and three more parts after kind 2's blocks. The runtime's common request (user, mode,
 * button_type, code, msg_len, msg) is written inside req_seq's count with kind (max, enter and
 * text_len 0), by ariel_dialog_request_msg. The bar block (bar_seq, bar_req, bar_rate, bar_msg_len,
 * bar_msg) is the runtime's, a seqcount as set_seq: the whole state of a progress bar (the rate and
 * the message to show, the opening one included) rewritten after each SetValue / Inc / SetMsg; the
 * launcher shows the request's msg until it takes a whole block of that request. ans_button is the
 * launcher's, written with the answer before ans_seq. The message is UTF-8 bytes as the title gave
 * them (8A), at most 1024 (AnyPS5 6c1efc7 libSceMsgDialog/include/MsgDialogParam.hpp:29, level 3).
 * Mode and button_type are passed as the title gave them (MsgDialogParam.hpp:15-23); the launcher
 * refuses what it cannot show. A dialog the title closes (a progress bar, buttons of type None) has
 * no answer: the library's Close is abort_seq.
 *
 * The size with kinds 3 and 4: 16460, then 20 + 1024 (the common request), 16 + 1024 (the bar
 * block), 4 (ans_button): 18548.
 *
 * Kind 5, the save data dialog (libSceSaveDataDialog; the proposal's Amendment 2, 6A, 7A, approved
 * 2026-11-25): the same request, abort and answer words, the common request's user and mode (no msg:
 * msg_len 0, button_type and code 0), and the save block after ans_button, inside req_seq's count:
 * save_count and save_names, the title's items (AnyPS5 6c1efc7
 * libSceSaveDataDialog.native/SaveDataDialog.hpp:26-36, level 3: userId, dirNameNum and an array of
 * 32-byte names, the NUL inside), written by ariel_dialog_request_save_fields. At most
 * ARIEL_DIALOG_SAVES_MAX names (256, Ariel's own bound, no source gives a PS5's) are copied;
 * save_count is written as given, and a larger one is refused by the launcher, not cut. Mode 1 (the
 * list, AnyPS5's test core/libs/tests/GuestSaveDataDialog.cpp:109-122) is answered with end OK and
 * the chosen name in ans_dir (empty on an empty list) or end CANCELED (Back); ans_button is 1 on OK
 * (the only button value, SaveDataDialog.hpp:23-24), else 0; ans_dir is the launcher's, written with
 * the answer before ans_seq. Mode 5 (the progress bar, SaveDataDialog.hpp:21) has no answer: its rate
 * goes through the bar block (rate only, bar_msg_len 0: no SetMsg in this library, Export.cpp:119-138)
 * and the title closes it (abort_seq). A save's details (title, date) are not here: the launcher
 * reads them beside the save (7A, system/libs/savedata_param.h).
 *
 * The size with kind 5: 18548, then 4 + 256 x 32 (the save block), 32 (ans_dir): 26776.
 *
 * Kind 3, mode 1, button type 9: the title's own two button labels (sdk/PROPOSAL-ime-dialog-channel-
 * amendment3.md, 11A and 12A, approved 2026-11-30). No source names type 9 (AnyPS5 knows 0..4); the
 * titles A, E and F open their message dialogs with it and two labels of their own
 * (research/libSceMsgDialog-spec.md on title-e). btn_label is the runtime's, written inside
 * req_seq's count with the rest of the request by ariel_dialog_request_msg_labels: each label UTF-8,
 * at most ARIEL_DIALOG_LABEL_MAX - 1 bytes and a NUL (128, Ariel's own bound, no source); every other
 * request (ariel_dialog_request, _msg, _save) clears both. The launcher refuses (end 3) a type 9
 * whose label is empty or has no NUL in its 128 bytes; it answers ans_button 1 (the first label) or 2
 * (the second), Back the second (12A, Ariel's extension).
 *
 * The size with type 9's labels: 26776, then 2 x 128 (btn_label): 27032. No earlier offset moves.
 *
 * Kind 5's fields of amendments 4 and 5 (sdk/PROPOSAL-ime-dialog-channel-amendment4.md, 13A,
 * approved 2026-12-08; -amendment5.md, 19A to 25A, approved 2026-12-09): the runtime's, written
 * inside req_seq's count by ariel_dialog_request_save_fields, zeroed by every other request
 * (ariel_dialog_request, _msg, _msg_labels; ariel_dialog_request_save_fields with no fields writes
 * them 0, which the launcher refuses: disp_type 0). sys_type, disp_type, sys_value: mode 3's
 * sysMsgType, dispType and value as the title gave them (H: PSTools/ps4_unjail SaveDataDialog.h
 * 952fff7; S: shadPS4 8317cf4 savedatadialog_ui.h, facts only); its buttons go in the common button_type with the message
 * dialog's values (0 OK, 1 YES / NO: H's and S's button types are the same numbers). disp_type is
 * carried on modes 1 and 5 too (the list's heading, the bar's words). new_item: 1 when the title set
 * items' newItem (the "new saved data" row; its icon is not carried, 20A); focus_pos and focus_name:
 * the list's initial focus (0 the first row, 6 the row of that name, 21A); item_style: the rows'
 * lines (0..2, 22A). The launcher answers mode 3 with end OK and ans_button 1 (OK, YES) or 2 (NO),
 * ans_dir empty (13A, 14A); a list's new item row with end OK, ans_button 1, ans_dir empty (20A).
 *
 * The size with them: 27032, then 4 + 4 + 8 (amendment 4: sys_value 8-aligned at 27040), 4 + 4 + 4
 * + 32 (amendment 5): 27092, the struct 27096 (sys_value's alignment). No earlier offset moves.
 *
 * Kind 3, mode 3, a system message (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 6, approved
 * 2026-12-22): sys_type carries the title's system message type (ARIEL_MSG_SYS_*), written inside
 * req_seq's count by ariel_dialog_request_msg_system; the title gives no text and no buttons (msg_len
 * and button_type 0, kind 5's other fields 0). Every other kind 3 or 4 request leaves it 0. The
 * launcher shows type 6 with its own words and one OK (ans_button 1, Back too) and refuses any other
 * type. No field added: the page's size and offsets stay.
 *
 * Not here: libSceImeDialog's error codes and states (the library's, the title track's); the
 * drawing and the pad (the launcher's: shell/launcher/dialog_host.h, osk.h, osk_draw.h).
 */
#ifndef ARIEL_DIALOG_PAGE_H
#define ARIEL_DIALOG_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define ARIEL_DIALOG_FD_ENV "ARIEL_DIALOG_FD"
#define ARIEL_DIALOG_PAGE_MAGIC 0x31504441u     /* "ADP1" in memory (Ariel's own, as AFR1) */
#define ARIEL_DIALOG_TEXT_MAX 2048u             /* UTF-16 units of a text (the proposal's 1..2048, Ariel's own) */

/* kind: the request's dialog */
enum {
	ARIEL_DLG_KIND_TEXT = 1,                /* a text field (libSceImeDialog). Ariel's own value */
	ARIEL_DLG_KIND_PANEL = 2,               /* the IME panel (libSceIme): the request, then the live and
						 * set blocks while it is up. Ariel's own value */
	ARIEL_DLG_KIND_MESSAGE = 3,             /* a message dialog (libSceMsgDialog): the common request,
						 * the bar block in mode 2. Ariel's own value */
	ARIEL_DLG_KIND_ERROR = 4,               /* an error dialog (libSceErrorDialog): code and user in the
						 * common request. Ariel's own value */
	ARIEL_DLG_KIND_SAVE = 5,                /* a save data dialog (libSceSaveDataDialog): user and mode in
						 * the common request, the save block, the bar block in
						 * mode 5. Ariel's own value */
};

#define ARIEL_DIALOG_MSG_MAX 1024u              /* bytes of a message, UTF-8 (MsgDialogParam.hpp:29) */

/* mode and button_type of a message dialog, the title's values (AnyPS5 6c1efc7
 * libSceMsgDialog/include/MsgDialogParam.hpp:15-23, level 3) */
enum {
	ARIEL_MSG_MODE_USER = 1,                /* the title's message and buttons */
	ARIEL_MSG_MODE_PROGRESS = 2,            /* the title's message and a bar; no buttons */
	ARIEL_MSG_MODE_SYSTEM = 3,              /* a system message: sys_type says which; no text of the title's */
};
/* sys_type of a message dialog's mode 3, the title's value. The one the launcher shows (Amendment 6):
 * titles E and F pass 6; that it is the PSN communication restriction is inferred, no source read
 * prints the number (research/libSceMsgDialog-spec.md, "Mode 3"). */
enum {
	ARIEL_MSG_SYS_PSN_COMMUNICATION = 6,    /* one OK */
};
enum {
	ARIEL_MSG_BUTTONS_OK = 0,
	ARIEL_MSG_BUTTONS_YES_NO = 1,
	ARIEL_MSG_BUTTONS_NONE = 2,
	ARIEL_MSG_BUTTONS_OK_CANCEL = 3,
	ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO = 4,
	ARIEL_MSG_BUTTONS_LABELS = 9,           /* the titles' type 9: two labels of their own (btn_label).
						 * No source names it (amendment 3, level 1); Ariel's name */
};

#define ARIEL_DIALOG_LABEL_MAX 128u             /* bytes of a type 9 label, the NUL inside: Ariel's own bound
						 * (no source; amendment 3, 11A) */

/* mode of a save data dialog, the title's values (AnyPS5 6c1efc7
 * libSceSaveDataDialog.native/SaveDataDialog.hpp:21 names 5; 1 as the list from AnyPS5's test
 * core/libs/tests/GuestSaveDataDialog.cpp:109-122, level 3). No other mode is known (D4c). */
enum {
	ARIEL_SAVE_MODE_LIST = 1,               /* the saves to choose from */
	ARIEL_SAVE_MODE_SYSMSG = 3,             /* a system message (amendment 4, 13A: PSTools/ps4_unjail
						 * SaveDataDialog.h 952fff7 "H" and shadPS4 8317cf4 "S" agree) */
	ARIEL_SAVE_MODE_PROGRESS = 5,           /* a progress bar; no buttons, the title closes it */
};

/* sys_type: mode 3's sysMsgType, the title's values (H and S agree; amendment 4, Facts). The ones
 * the launcher shows: 1, 2, 4, 6, 7, 8 (amendment 4, 13A) and 3 (amendment 5, 25A). */
enum {
	ARIEL_SAVE_SYS_NODATA = 1,              /* one OK */
	ARIEL_SAVE_SYS_CONFIRM = 2,             /* YES / NO (S) */
	ARIEL_SAVE_SYS_OVERWRITE = 3,           /* YES / NO (S; amendment 5, 25A) */
	ARIEL_SAVE_SYS_NOSPACE = 4,             /* one OK; sys_value the blocks needed (S) */
	ARIEL_SAVE_SYS_FILE_CORRUPTED = 6,      /* one OK */
	ARIEL_SAVE_SYS_FINISHED = 7,            /* one OK */
	ARIEL_SAVE_SYS_NOSPACE_CONTINUABLE = 8, /* one OK; sys_value the blocks needed (S) */
};
/* disp_type: the title's dispType (H and S agree; H: 0 INVALID) */
enum {
	ARIEL_SAVE_DISP_SAVE = 1,
	ARIEL_SAVE_DISP_LOAD = 2,
	ARIEL_SAVE_DISP_DELETE = 3,
};
/* focus_pos: the list's initial focus, the two carried (amendment 5, 21A; H and S: LISTHEAD 0 ..
 * DATAOLDEST 5, DIRNAME 6, the others stopped by the library) */
enum {
	ARIEL_SAVE_FOCUS_LISTHEAD = 0,          /* the first row (the new item row when there is one) */
	ARIEL_SAVE_FOCUS_DIRNAME = 6,           /* the row named focus_name, else the first */
};
#define ARIEL_SAVE_ITEM_STYLE_MAX 2u            /* item_style 0..2 (H and S; amendment 5, 22A) */

#define ARIEL_DIALOG_SAVES_MAX 256u             /* names in a save request: Ariel's own bound (no source) */
#define ARIEL_DIALOG_SAVE_NAME 32u              /* bytes of a name, the NUL inside (SaveDataDialog.hpp:26-28) */

/* end: how the launcher ended a request. 2 (aborted) is the library's own state, never written
 * here: an aborted request has no answer. */
enum {
	ARIEL_DLG_END_OK = 0,                   /* Done: ans / ans_len the text as typed (empty too) */
	ARIEL_DLG_END_CANCELED = 1,             /* Close: ans_len 0 */
	ARIEL_DLG_END_REFUSED = 3,              /* the launcher cannot show this request (unknown kind,
						 * max out of 1..2048, text_len > max): Ariel's own value,
						 * so the library makes a named stop instead of waiting
						 * forever; ans_len 0 */
};

struct ariel_dialog_page {
	uint32_t magic;                         /* ARIEL_DIALOG_PAGE_MAGIC once the launcher set it up, else 0 */
	uint32_t size;                          /* sizeof(struct ariel_dialog_page): the layout it used */
	/* the runtime's */
	uint32_t req_seq;                       /* the request's count: odd while written, then even (+2 each) */
	uint32_t kind;                          /* ARIEL_DLG_KIND_* */
	uint32_t max;                           /* 1..2048 UTF-16 units, checked by the library */
	int32_t enter;                          /* the title's enter label value, passed as given */
	uint32_t text_len;                      /* units in text, as given */
	uint16_t text[ARIEL_DIALOG_TEXT_MAX];   /* the title's buffer, UTF-16, as given */
	uint32_t abort_seq;                     /* = a request's seq once the title aborted or ended it */
	/* the launcher's */
	uint32_t ans_seq;                       /* = a request's seq once its answer is whole, written last */
	uint32_t end;                           /* ARIEL_DLG_END_* */
	uint32_t ans_len;                       /* units in ans */
	uint16_t ans[ARIEL_DIALOG_TEXT_MAX];    /* the text as typed, UTF-16, on OK */
	/* kind 2 only. The launcher's live block: its field after each edit */
	uint32_t edit_seq;                      /* seqcount: odd while the launcher writes, +2 per edit */
	uint32_t edit_req;                      /* the req_seq of the panel it belongs to */
	uint32_t edit_len;                      /* units in edit */
	uint32_t edit_caret;                    /* the caret, 0..edit_len */
	uint16_t edit[ARIEL_DIALOG_TEXT_MAX];   /* the field's whole text, UTF-16 */
	/* the runtime's set block: the text and caret the title or the library set */
	uint32_t set_seq;                       /* seqcount: odd while the runtime writes, +2 per write */
	uint32_t set_req;                       /* the req_seq of the panel it belongs to */
	uint32_t set_len;                       /* units in set */
	uint32_t set_caret;                     /* the caret, 0..set_len */
	uint16_t set[ARIEL_DIALOG_TEXT_MAX];    /* the whole text, UTF-16 */
	/* kinds 3 and 4. The runtime's common request, inside req_seq's count */
	int32_t user;                           /* the title's user id, as given */
	uint32_t mode;                          /* kind 3: ARIEL_MSG_MODE_*, as given; kind 4: 0 */
	uint32_t button_type;                   /* kind 3, mode 1: ARIEL_MSG_BUTTONS_*, as given */
	uint32_t code;                          /* kind 4: the error code, as given */
	uint32_t msg_len;                       /* bytes in msg */
	uint8_t msg[ARIEL_DIALOG_MSG_MAX];      /* kind 3: the message, UTF-8, as given */
	/* the runtime's bar block: a progress bar's whole state */
	uint32_t bar_seq;                       /* seqcount: odd while the runtime writes, +2 per write */
	uint32_t bar_req;                       /* the req_seq of the dialog it belongs to */
	uint32_t bar_rate;                      /* 0..100 */
	uint32_t bar_msg_len;                   /* bytes in bar_msg */
	uint8_t bar_msg[ARIEL_DIALOG_MSG_MAX];  /* the message to show, UTF-8 */
	/* the launcher's, with the answer */
	uint32_t ans_button;                    /* kinds 3 and 4: the button chosen, its place + 1; kind 5: 1 on OK */
	/* kind 5. The runtime's save block, inside req_seq's count */
	uint32_t save_count;                    /* names in save_names, as given */
	char save_names[ARIEL_DIALOG_SAVES_MAX][ARIEL_DIALOG_SAVE_NAME]; /* the title's names, as given */
	/* the launcher's, with the answer */
	char ans_dir[ARIEL_DIALOG_SAVE_NAME];   /* kind 5, mode 1, OK: the chosen name (NUL-padded; empty: none) */
	/* kind 3, mode 1, type 9. The runtime's, inside req_seq's count; cleared by every other request */
	char btn_label[2][ARIEL_DIALOG_LABEL_MAX]; /* the title's two button labels, UTF-8, NUL-terminated */
	/* kind 5, modes 1, 3 and 5 (amendments 4 and 5). The runtime's, inside req_seq's count; written
	 * by ariel_dialog_request_save_fields, cleared by every other request (sys_type: kind 3's mode 3
	 * too, by ariel_dialog_request_msg_system, amendment 6) */
	uint32_t sys_type;                      /* kind 5 mode 3: ARIEL_SAVE_SYS_*, kind 3 mode 3:
						 * ARIEL_MSG_SYS_*, as given; else 0 */
	uint32_t disp_type;                     /* ARIEL_SAVE_DISP_*, as given (0: a request without it) */
	uint64_t sys_value;                     /* mode 3: the title's value, as given (carried, not drawn) */
	uint32_t new_item;                      /* 1: the title asked for the "new saved data" item, else 0 */
	uint32_t focus_pos;                     /* mode 1: ARIEL_SAVE_FOCUS_*, as given; else 0 */
	uint32_t item_style;                    /* 0..ARIEL_SAVE_ITEM_STYLE_MAX, as given */
	char focus_name[ARIEL_DIALOG_SAVE_NAME]; /* focus_pos 6: the name (NUL inside); else zero */
};
_Static_assert(sizeof(struct ariel_dialog_page) == 27096, "ariel_dialog_page");
_Static_assert(offsetof(struct ariel_dialog_page, sys_type) == 27032 &&
	       offsetof(struct ariel_dialog_page, disp_type) == 27036 &&
	       offsetof(struct ariel_dialog_page, sys_value) == 27040, "amendment 4's fields follow btn_label");
_Static_assert(offsetof(struct ariel_dialog_page, new_item) == 27048 &&
	       offsetof(struct ariel_dialog_page, focus_pos) == 27052 &&
	       offsetof(struct ariel_dialog_page, item_style) == 27056 &&
	       offsetof(struct ariel_dialog_page, focus_name) == 27060, "amendment 5's fields follow sys_value");
_Static_assert(offsetof(struct ariel_dialog_page, edit_seq) == 8236, "kind 2's blocks follow kind 1's fields");
_Static_assert(offsetof(struct ariel_dialog_page, user) == 16460, "kinds 3 and 4 follow kind 2's blocks");
_Static_assert(offsetof(struct ariel_dialog_page, save_count) == offsetof(struct ariel_dialog_page, ans_button) + 4,
	       "kind 5's block follows ans_button");
_Static_assert(offsetof(struct ariel_dialog_page, save_count) == 18548 &&
	       offsetof(struct ariel_dialog_page, ans_dir) == 26744, "kind 5's offsets");
_Static_assert(offsetof(struct ariel_dialog_page, btn_label) == 26776, "type 9's labels follow ans_dir");

/* A test's hook between the stores and loads it must watch (shell/dialog_test.c); nothing
 * otherwise. at: ARIEL_DIALOG_AT_*. */
enum {
	ARIEL_DIALOG_AT_REQ_READ = 1,           /* the launcher read a new req_seq, before its copy */
	ARIEL_DIALOG_AT_ANS_STORE = 2,          /* the launcher made one store of an answer */
	ARIEL_DIALOG_AT_REQ_ODD = 3,            /* the runtime made the count odd (after the fence) */
	ARIEL_DIALOG_AT_REQ_MID = 4,            /* the runtime wrote kind, max, enter, text_len, not the text
						 * (kinds 3, 4: kind, mode, button_type, code, msg_len, not msg;
						 * kind 5: kind, user, mode, button_type, save_count and
						 * sys_type .. focus_name, not the names;
						 * type 9: as kind 3, not msg nor the labels) */
	ARIEL_DIALOG_AT_BAR_MID = 5,            /* the runtime made bar_seq odd and wrote the rate, not the text */
};
#ifndef ARIEL_DIALOG_HOOK
#define ARIEL_DIALOG_HOOK(page, at) ((void)0)
#endif

/* The page in the shared memory behind fd (MAP_SHARED, read and write): a file of size 0 is sized
 * first; one shorter than the page is refused. NULL on failure. The launcher then calls
 * ariel_dialog_page_init; the runtime checks ariel_dialog_page_ready. (As ariel_frame_ring_map.) */
static inline struct ariel_dialog_page *ariel_dialog_page_map(int fd)
{
	struct stat st;
	if (fstat(fd, &st))
		return NULL;
	if (st.st_size == 0 && ftruncate(fd, (off_t)sizeof(struct ariel_dialog_page)))
		return NULL;
	if (st.st_size != 0 && (uint64_t)st.st_size < sizeof(struct ariel_dialog_page))
		return NULL;
	void *p = mmap(NULL, sizeof(struct ariel_dialog_page), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	return p == MAP_FAILED ? NULL : (struct ariel_dialog_page *)p;
}

/* the launcher's setup, once, on a fresh (zeroed) page before the title starts */
static inline void ariel_dialog_page_init(struct ariel_dialog_page *p)
{
	p->size = (uint32_t)sizeof *p;
	__atomic_store_n(&p->magic, ARIEL_DIALOG_PAGE_MAGIC, __ATOMIC_RELEASE);
}

static inline bool ariel_dialog_page_ready(const struct ariel_dialog_page *p)
{
	return p && __atomic_load_n(&p->magic, __ATOMIC_ACQUIRE) == ARIEL_DIALOG_PAGE_MAGIC &&
	       p->size == sizeof *p;
}

/* --- the runtime's side (one writer) --- */

/* A request: the count made odd, the fields, the count even again. text_len is written as given;
 * at most ARIEL_DIALOG_TEXT_MAX units are copied (a longer one is refused by the launcher, as
 * text_len > max). abort_seq is left as it is. Returns the request's seq (even, never 0). */
/* the request's count made odd; the even count it will end on (0 skipped) */
static inline uint32_t ariel_dialog_req_begin_(struct ariel_dialog_page *p)
{
	const uint32_t s = __atomic_load_n(&p->req_seq, __ATOMIC_RELAXED) & ~1u;
	uint32_t next = s + 2u;
	if (next == 0)
		next = 2u;
	__atomic_store_n(&p->req_seq, s + 1u, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);        /* the odd count before any field (seqlock.h smp_wmb) */
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_REQ_ODD);
	return next;
}

/* kind 5's fields (sys_type .. focus_name) zeroed: every request but a save data one's (a system
 * message then writes its sys_type) */
static inline void ariel_dialog_save_fields_clear_(struct ariel_dialog_page *p)
{
	memset(&p->sys_type, 0,
	       offsetof(struct ariel_dialog_page, focus_name) + ARIEL_DIALOG_SAVE_NAME -
		       offsetof(struct ariel_dialog_page, sys_type));
}

static inline uint32_t ariel_dialog_request(struct ariel_dialog_page *p, uint32_t kind, uint32_t max, int32_t enter,
					    const uint16_t *text, uint32_t len)
{
	const uint32_t next = ariel_dialog_req_begin_(p);
	p->kind = kind;
	p->max = max;
	p->enter = enter;
	p->text_len = len;
	memset(p->btn_label, 0, sizeof p->btn_label);   /* type 9's only */
	ariel_dialog_save_fields_clear_(p);             /* kind 5's only */
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_REQ_MID);
	const uint32_t n = len < ARIEL_DIALOG_TEXT_MAX ? len : ARIEL_DIALOG_TEXT_MAX;
	if (text && n)
		memcpy(p->text, text, n * sizeof *text);
	__atomic_store_n(&p->req_seq, next, __ATOMIC_RELEASE);
	return next;
}

/* A message or error request (kinds 3, 4): the count made odd, kind and the common request (max,
 * enter, text_len 0), type 9's labels and kind 5's fields cleared (sys_type then written: 0 but for a
 * system message), the count even again. msg_len is written as given; at most ARIEL_DIALOG_MSG_MAX
 * bytes are copied (a longer one is refused by the launcher). abort_seq is
 * left as it is. Returns the request's seq (even, never 0). */
static inline uint32_t ariel_dialog_request_msg_labels_(struct ariel_dialog_page *p, uint32_t kind, int32_t user,
							uint32_t mode, uint32_t button_type, uint32_t code,
							const uint8_t *msg, uint32_t len, const char *label0,
							const char *label1, uint32_t sys_type)
{
	const uint32_t next = ariel_dialog_req_begin_(p);
	p->kind = kind;
	p->max = 0;
	p->enter = 0;
	p->text_len = 0;
	p->user = user;
	p->mode = mode;
	p->button_type = button_type;
	p->code = code;
	p->msg_len = len;
	ariel_dialog_save_fields_clear_(p);             /* kind 5's */
	p->sys_type = sys_type;                         /* kind 3 mode 3's; 0 for the others */
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_REQ_MID);
	const uint32_t n = len < ARIEL_DIALOG_MSG_MAX ? len : ARIEL_DIALOG_MSG_MAX;
	if (msg && n)
		memcpy(p->msg, msg, n);
	const char *const labels[2] = { label0, label1 };
	for (unsigned i = 0; i < 2; i++) {
		memset(p->btn_label[i], 0, ARIEL_DIALOG_LABEL_MAX);
		for (uint32_t j = 0; labels[i] && j < ARIEL_DIALOG_LABEL_MAX - 1u && labels[i][j]; j++)
			p->btn_label[i][j] = labels[i][j];      /* at most 127 bytes, the NUL after them */
	}
	__atomic_store_n(&p->req_seq, next, __ATOMIC_RELEASE);
	return next;
}

static inline uint32_t ariel_dialog_request_msg(struct ariel_dialog_page *p, uint32_t kind, int32_t user,
						uint32_t mode, uint32_t button_type, uint32_t code,
						const uint8_t *msg, uint32_t len)
{
	return ariel_dialog_request_msg_labels_(p, kind, user, mode, button_type, code, msg, len, NULL, NULL, 0);
}

/* A message request with the title's own two button labels (kind 3, mode as given, normally 1, with
 * button_type ARIEL_MSG_BUTTONS_LABELS; amendment 3, 11A): as ariel_dialog_request_msg, and each
 * label (UTF-8, NUL-terminated; NULL: empty) copied inside the same count, at most
 * ARIEL_DIALOG_LABEL_MAX - 1 bytes and a NUL (a longer one is cut here; the library's own rule
 * decides first). The launcher refuses an empty label. Returns the request's seq (even, never 0). */
static inline uint32_t ariel_dialog_request_msg_labels(struct ariel_dialog_page *p, int32_t user, uint32_t mode,
						       uint32_t button_type, const uint8_t *msg, uint32_t len,
						       const char *label0, const char *label1)
{
	return ariel_dialog_request_msg_labels_(p, ARIEL_DLG_KIND_MESSAGE, user, mode, button_type, 0, msg, len,
						label0, label1, 0);
}

/* A system message request (kind 3, mode 3; amendment 6): sys_type the title's type, as given; no
 * message, button_type 0. The launcher refuses a type it does not show. Returns the request's seq
 * (even, never 0). */
static inline uint32_t ariel_dialog_request_msg_system(struct ariel_dialog_page *p, int32_t user, uint32_t sys_type)
{
	return ariel_dialog_request_msg_labels_(p, ARIEL_DLG_KIND_MESSAGE, user, ARIEL_MSG_MODE_SYSTEM,
						ARIEL_MSG_BUTTONS_OK, 0, NULL, 0, NULL, NULL, sys_type);
}

/* A save data request's fields beyond the names (amendments 4 and 5), the library's values as the
 * page carries them: button_type (mode 3: ARIEL_MSG_BUTTONS_OK, or _YES_NO for types 2 and 3; else
 * 0), sys_type and sys_value (mode 3; else 0), disp_type (modes 1, 3, 5), new_item (0 or 1),
 * focus_pos and focus_name (mode 1; focus_name NUL-padded, read up to its first NUL), item_style. */
struct ariel_dialog_save_fields {
	uint32_t button_type;
	uint32_t sys_type;
	uint32_t disp_type;
	uint64_t sys_value;
	uint32_t new_item;
	uint32_t focus_pos;
	uint32_t item_style;
	char focus_name[ARIEL_DIALOG_SAVE_NAME];
};

/* A save data request (kind 5): the count made odd, kind, user, mode, button_type and save_count
 * (the rest of the common request 0), kind 5's fields from f (NULL: all 0, a disp_type of 0 the launcher
 * refuses: the caller passes f), the names, the count even again. count is written as given; at most
 * ARIEL_DIALOG_SAVES_MAX names of ARIEL_DIALOG_SAVE_NAME bytes are copied (a larger count is refused
 * by the launcher). Mode 5's rate goes through ariel_dialog_bar_write (msg NULL, len 0). abort_seq is
 * left as it is. Returns the request's seq (even, never 0). */
static inline uint32_t ariel_dialog_request_save_fields(struct ariel_dialog_page *p, int32_t user, uint32_t mode,
							const char (*names)[ARIEL_DIALOG_SAVE_NAME], uint32_t count,
							const struct ariel_dialog_save_fields *f)
{
	const uint32_t next = ariel_dialog_req_begin_(p);
	p->kind = ARIEL_DLG_KIND_SAVE;
	p->max = 0;
	p->enter = 0;
	p->text_len = 0;
	p->user = user;
	p->mode = mode;
	p->button_type = f ? f->button_type : 0;
	p->code = 0;
	p->msg_len = 0;
	p->save_count = count;
	memset(p->btn_label, 0, sizeof p->btn_label);   /* type 9's only */
	ariel_dialog_save_fields_clear_(p);
	if (f) {
		p->sys_type = f->sys_type;
		p->disp_type = f->disp_type;
		p->sys_value = f->sys_value;
		p->new_item = f->new_item;
		p->focus_pos = f->focus_pos;
		p->item_style = f->item_style;
		memcpy(p->focus_name, f->focus_name, ARIEL_DIALOG_SAVE_NAME);
	}
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_REQ_MID);
	const uint32_t n = count < ARIEL_DIALOG_SAVES_MAX ? count : ARIEL_DIALOG_SAVES_MAX;
	if (names && n)
		memcpy(p->save_names, names, (size_t)n * ARIEL_DIALOG_SAVE_NAME);
	__atomic_store_n(&p->req_seq, next, __ATOMIC_RELEASE);
	return next;
}

/* A progress bar's whole state for the request req (the bar block): the rate (0..100, kept by the
 * library) and the message to show (at most ARIEL_DIALOG_MSG_MAX bytes), inside bar_seq's count. */
static inline void ariel_dialog_bar_write(struct ariel_dialog_page *p, uint32_t req, uint32_t rate,
					  const uint8_t *msg, uint32_t len)
{
	const uint32_t s = __atomic_load_n(&p->bar_seq, __ATOMIC_RELAXED) & ~1u;
	uint32_t next = s + 2u;
	if (next == 0)
		next = 2u;
	const uint32_t n = len < ARIEL_DIALOG_MSG_MAX ? len : ARIEL_DIALOG_MSG_MAX;
	__atomic_store_n(&p->bar_seq, s + 1u, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);        /* the odd count before any field (seqlock.h smp_wmb) */
	p->bar_req = req;
	p->bar_rate = rate;
	p->bar_msg_len = n;
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_BAR_MID);
	if (msg && n)
		memcpy(p->bar_msg, msg, n);
	__atomic_store_n(&p->bar_seq, next, __ATOMIC_RELEASE);
}

/* Whether the message or error request seq has its answer; if so *end and *button (the button
 * chosen, its place + 1). */
static inline bool ariel_dialog_answered_button(const struct ariel_dialog_page *p, uint32_t seq, uint32_t *end,
						uint32_t *button)
{
	if (__atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != seq)
		return false;
	if (end)
		*end = p->end;
	if (button)
		*button = p->ans_button;
	return true;
}

/* Whether the save data request seq has its answer; if so *end, *button (1 on OK) and the chosen
 * name into dir (room for ARIEL_DIALOG_SAVE_NAME bytes, NUL-terminated; NULL: not copied). */
static inline bool ariel_dialog_answered_save(const struct ariel_dialog_page *p, uint32_t seq, uint32_t *end,
					      uint32_t *button, char *dir)
{
	if (__atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != seq)
		return false;
	if (end)
		*end = p->end;
	if (button)
		*button = p->ans_button;
	if (dir) {
		memcpy(dir, p->ans_dir, ARIEL_DIALOG_SAVE_NAME);
		dir[ARIEL_DIALOG_SAVE_NAME - 1] = 0;
	}
	return true;
}

/* The title aborted or ended the request seq: the launcher closes it with no answer. */
static inline void ariel_dialog_abort(struct ariel_dialog_page *p, uint32_t seq)
{
	__atomic_store_n(&p->abort_seq, seq, __ATOMIC_RELEASE);
}

/* Whether the request seq has its answer; if so *end, and the text into out (room for
 * ARIEL_DIALOG_TEXT_MAX units; NULL: not copied) with its length in *len. */
static inline bool ariel_dialog_answered(const struct ariel_dialog_page *p, uint32_t seq, uint32_t *end,
					 uint16_t *out, uint32_t *len)
{
	if (__atomic_load_n(&p->ans_seq, __ATOMIC_ACQUIRE) != seq)
		return false;
	uint32_t n = p->ans_len < ARIEL_DIALOG_TEXT_MAX ? p->ans_len : ARIEL_DIALOG_TEXT_MAX;
	if (end)
		*end = p->end;
	if (out && n)
		memcpy(out, p->ans, n * sizeof *out);
	if (len)
		*len = n;
	return true;
}

/* --- the launcher's side --- */

/* The answer of the request seq: end, the text (at most ARIEL_DIALOG_TEXT_MAX units), then
 * ans_seq last (release), so the runtime never sees ans_seq before the text is whole. */
static inline void ariel_dialog_answer(struct ariel_dialog_page *p, uint32_t seq, uint32_t end,
				       const uint16_t *text, uint32_t len)
{
	const uint32_t n = len < ARIEL_DIALOG_TEXT_MAX ? len : ARIEL_DIALOG_TEXT_MAX;
	p->end = end;
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	p->ans_len = n;
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	if (text && n)
		memcpy(p->ans, text, n * sizeof *text);
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	__atomic_store_n(&p->ans_seq, seq, __ATOMIC_RELEASE);
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
}

/* The answer of a message or error request seq: end and the button (its place + 1; 0 with
 * ARIEL_DLG_END_REFUSED), no text, then ans_seq last (release). */
static inline void ariel_dialog_answer_button(struct ariel_dialog_page *p, uint32_t seq, uint32_t end,
					      uint32_t button)
{
	p->end = end;
	p->ans_len = 0;
	p->ans_button = button;
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	__atomic_store_n(&p->ans_seq, seq, __ATOMIC_RELEASE);
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
}

/* The answer of a save data request seq: end, ans_button (1 on ARIEL_DLG_END_OK, else 0), the
 * chosen name in ans_dir (at most ARIEL_DIALOG_SAVE_NAME - 1 bytes of dir, NUL-padded; NULL or 0:
 * empty), no text, then ans_seq last (release). */
static inline void ariel_dialog_answer_save(struct ariel_dialog_page *p, uint32_t seq, uint32_t end,
					    const char *dir, uint32_t len)
{
	const uint32_t n = len < ARIEL_DIALOG_SAVE_NAME - 1u ? len : ARIEL_DIALOG_SAVE_NAME - 1u;
	p->end = end;
	p->ans_len = 0;
	p->ans_button = end == ARIEL_DLG_END_OK ? 1u : 0u;
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	memset(p->ans_dir, 0, sizeof p->ans_dir);
	if (dir && n)
		memcpy(p->ans_dir, dir, n);
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
	__atomic_store_n(&p->ans_seq, seq, __ATOMIC_RELEASE);
	ARIEL_DIALOG_HOOK(p, ARIEL_DIALOG_AT_ANS_STORE);
}

/* The bar block, if whole (as ariel_dialog_block_read: false while odd or when it moved during the
 * copy): its count, request, rate and message (out: room for ARIEL_DIALOG_MSG_MAX bytes). */
static inline bool ariel_dialog_bar_read(const struct ariel_dialog_page *p, uint32_t *out_seq, uint32_t *req,
					 uint32_t *rate, uint8_t *out, uint32_t *len)
{
	const uint32_t s1 = __atomic_load_n(&p->bar_seq, __ATOMIC_ACQUIRE);
	if (s1 & 1u)
		return false;
	const uint32_t r = *(const volatile uint32_t *)&p->bar_req;
	const uint32_t v = *(const volatile uint32_t *)&p->bar_rate;
	uint32_t n = *(const volatile uint32_t *)&p->bar_msg_len;
	if (n > ARIEL_DIALOG_MSG_MAX)
		n = ARIEL_DIALOG_MSG_MAX;
	if (out && n)
		memcpy(out, p->bar_msg, n);
	__atomic_thread_fence(__ATOMIC_ACQUIRE);        /* the copy before the second look (seqlock.h smp_rmb) */
	if (__atomic_load_n(&p->bar_seq, __ATOMIC_RELAXED) != s1)
		return false;
	*out_seq = s1;
	*req = r;
	*rate = v;
	*len = n;
	return true;
}

/* --- kind 2's blocks: one writer each, the same seqcount as req_seq (the header comment) --- */

/* One write of a block: the count made odd, the fields, the count even again (+2, 0 skipped). At
 * most ARIEL_DIALOG_TEXT_MAX units. */
static inline void ariel_dialog_block_write(uint32_t *seq, uint32_t *req_f, uint32_t *len_f, uint32_t *caret_f,
					    uint16_t *dst, uint32_t req, const uint16_t *text, uint32_t len,
					    uint32_t caret)
{
	const uint32_t s = __atomic_load_n(seq, __ATOMIC_RELAXED) & ~1u;
	uint32_t next = s + 2u;
	if (next == 0)
		next = 2u;
	const uint32_t n = len < ARIEL_DIALOG_TEXT_MAX ? len : ARIEL_DIALOG_TEXT_MAX;
	__atomic_store_n(seq, s + 1u, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);        /* the odd count before any field (seqlock.h smp_wmb) */
	*req_f = req;
	*len_f = n;
	*caret_f = caret;
	if (text && n)
		memcpy(dst, text, n * sizeof *text);
	__atomic_store_n(seq, next, __ATOMIC_RELEASE);
}

/* One read of a block: false while the count is odd or when it moved during the copy (torn: what
 * was copied does not count); else true with its count, request, text (out: room for
 * ARIEL_DIALOG_TEXT_MAX units), length and caret. The reader keeps the count it last took and
 * looks again later; it never waits. */
static inline bool ariel_dialog_block_read(const uint32_t *seq, const uint32_t *req_f, const uint32_t *len_f,
					   const uint32_t *caret_f, const uint16_t *src, uint32_t *out_seq,
					   uint32_t *req, uint16_t *out, uint32_t *len, uint32_t *caret)
{
	const uint32_t s1 = __atomic_load_n(seq, __ATOMIC_ACQUIRE);
	if (s1 & 1u)
		return false;
	const uint32_t r = *(const volatile uint32_t *)req_f;
	uint32_t n = *(const volatile uint32_t *)len_f;
	const uint32_t c = *(const volatile uint32_t *)caret_f;
	if (n > ARIEL_DIALOG_TEXT_MAX)
		n = ARIEL_DIALOG_TEXT_MAX;
	if (out && n)
		memcpy(out, src, n * sizeof *out);
	__atomic_thread_fence(__ATOMIC_ACQUIRE);        /* the copy before the second look (seqlock.h smp_rmb) */
	if (__atomic_load_n(seq, __ATOMIC_RELAXED) != s1)
		return false;
	*out_seq = s1;
	*req = r;
	*len = n;
	*caret = c;
	return true;
}

/* the launcher: its field after an edit of the panel req (the live block) */
static inline void ariel_dialog_edit_write(struct ariel_dialog_page *p, uint32_t req, const uint16_t *text,
					   uint32_t len, uint32_t caret)
{
	ariel_dialog_block_write(&p->edit_seq, &p->edit_req, &p->edit_len, &p->edit_caret, p->edit, req, text, len,
				 caret);
}

/* the runtime: the live block, if whole (ariel_dialog_block_read) */
static inline bool ariel_dialog_edit_read(const struct ariel_dialog_page *p, uint32_t *seq, uint32_t *req,
					  uint16_t *out, uint32_t *len, uint32_t *caret)
{
	return ariel_dialog_block_read(&p->edit_seq, &p->edit_req, &p->edit_len, &p->edit_caret, p->edit, seq, req,
				       out, len, caret);
}

/* the runtime: the text and caret the title or the library set on the panel req (the set block) */
static inline void ariel_dialog_set_write(struct ariel_dialog_page *p, uint32_t req, const uint16_t *text,
					  uint32_t len, uint32_t caret)
{
	ariel_dialog_block_write(&p->set_seq, &p->set_req, &p->set_len, &p->set_caret, p->set, req, text, len, caret);
}

/* the launcher: the set block, if whole (ariel_dialog_block_read) */
static inline bool ariel_dialog_set_read(const struct ariel_dialog_page *p, uint32_t *seq, uint32_t *req,
					 uint16_t *out, uint32_t *len, uint32_t *caret)
{
	return ariel_dialog_block_read(&p->set_seq, &p->set_req, &p->set_len, &p->set_caret, p->set, seq, req, out,
				       len, caret);
}

#endif
