/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the rules for a title's dialogs on the dialog page
 * (system/libs/dialog_page.h; sdk/PROPOSAL-ime-dialog-channel.md, 1A, 2A, 3A, "Concretely"). No
 * drawing, no device, no clock, no thread: the caller (title_loop, every 10 ms, as for Home) polls,
 * passes the keyboard's events back, and draws from the keyboard's state (osk.h, osk_draw.h).
 * shell/dialog_test plays the runtime against these rules on the CPU.
 *
 * The rules:
 *   poll      req_seq read (acquire). Odd (a request being written) or the one already seen:
 *             nothing new. A new even one: its fields copied (kind, max, enter, text_len, text; kind
 *             3's common request and type 9's labels; kind 5's names and fields),
 *             a fence, req_seq read again; when it moved the copy is dropped and taken at a later
 *             poll (seen unchanged) (dialog_page.h, "req_seq", after Linux's seqcount reader).
 *             A whole new request is then seen (and its fields kept in the host), and:
 *               aborted already (abort_seq == its seq): not opened;
 *               not drawable: answered ARIEL_DLG_END_REFUSED, not opened. That is a kind the caller
 *               does not show (dlg_host_init's `shows`; the launcher shows kinds 1 and 2 until it
 *               draws the message dialog), a kind 1 or 2 whose max is out of 1..ARIEL_DIALOG_TEXT_MAX
 *               or whose text_len > max, a kind 3 whose mode is not 1, 2 or 3, a kind 3 of mode 3 (a
 *               system message) whose sys_type is not 6 or whose button_type is not 0 (amendment
 *               6: only type 6 has words, launcher/msg_draw.h), a kind 3 of mode 1 whose
 *               button_type is above 4 and not 9, a
 *               type 9 whose label (btn_label) is empty or has no NUL in its ARIEL_DIALOG_LABEL_MAX
 *               bytes (amendment 3, 11A: the same rule as a save name), or a kind 3 or 4 whose
 *               msg_len > ARIEL_DIALOG_MSG_MAX (the proposal's Amendment 2, "Concretely");
 *               else opened: the keyboard with the title's text, the caret at its end, the title's
 *               max, no automatic capital (osk.h: "a title's field"). Kind 2 (the IME panel) opens
 *               the same keyboard (the proposal's Amendment 1, 5A): the session libSceIme opened
 *               holds the same text with the caret at its end (research/libSceIme-spec.md, "The IME
 *               panel", Open; system/libs/ime.c sceImeOpen), so nothing is written at open.
 *               kind 3 or 4 opened: the message (or the error code) and the buttons, below.
 *             In all of these a dialog still up is closed with no answer first: the title asked for
 *             another, so the old one is over (the proposal: "the launcher sees a new req_seq,
 *             opens the keyboard").
 *   abort     while a dialog is up, abort_seq == its seq closes the keyboard (osk_end) with no
 *             answer (the proposal: "a matching abort_seq closes the keyboard with no answer").
 *   end       the keyboard's Done answers ARIEL_DLG_END_OK with the text as typed (osk.h: empty
 *             too), then osk_end; its Close answers ARIEL_DLG_END_CANCELED with no text. The answer
 *             is whole before ans_seq (dialog_page.h, ariel_dialog_answer).
 *   title end the title's process gone: any dialog closed, no answer (no one to read it).
 *   kind 2's blocks, while a panel is up (dialog_page.h, "Kind 2"; Ariel's rules, the proposal's 5A):
 *   set       each poll the set block is read (ariel_dialog_set_read); a whole one whose count differs
 *             from the last taken is taken (a torn or odd one is looked at again next poll); one of
 *             another request (set_req != the panel's req_seq) is dropped; one of the panel is put
 *             in the field: line breaks dropped and the text cut to the request's max (osk_open's
 *             rules), the caret clamped to the length and moved out of a pair (osk.h,
 *             "characters"). The rest of the keyboard (focus, layer, Shift, a pending press) stays.
 *             A set written before the launcher took the request is applied when it opens.
 *   live      after the caller gave the turn's events (dlg_host_live), a field whose text or caret
 *             differs from what the live block last held is written whole (ariel_dialog_edit_write,
 *             edit_req = the panel's req_seq): typing, Delete, the cursor, and a set that changed the
 *             field (so the live block always holds the field: a live edit the runtime had not read
 *             yet when the title set its text is replaced, and the runtime finds the field equal to
 *             its session, research/libSceIme-spec.md "What one Update takes": no event). Several
 *             changes in one turn are one write (the runtime takes the last whole snapshot only).
 *   end       Done and Close answer a panel as a text field (ime.c poll_page: Done's ans is the
 *             final text, applied as a last snapshot; Close sends PressClose); an abort_seq closes
 *             it with no answer (sceImeClose).
 *
 *   kinds 3 and 4, the message and error dialogs (the proposal's Amendment 2):
 *   buttons   by button_type (AnyPS5 6c1efc7 libSceMsgDialog/include/MsgDialogRequest.hpp:16-35,
 *             level 3): OK 0 one (OK), Yes / No 1 two, None 2 none, OK / Cancel 3 two, Yes / No 4 two
 *             with the second focused; else the first focused. Type 9 (no source names it;
 *             sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A, 12A): two, the title's own labels
 *             (btn_label), the first focused. The error dialog: one OK
 *             (libSceErrorDialog/include/ErrorDialogRequest.hpp:12-21). A progress bar (mode 2): none.
 *             A system message (mode 3, type 6; amendment 6): one OK, Back answers it (10A).
 *   move      dlg_host_msg_act's PREV / NEXT move the focus, stopping at the first and the last
 *             (Ariel's, as the Settings rows).
 *   choose    CHOOSE answers ARIEL_DLG_END_OK with ans_button = the focused place + 1
 *             (MsgDialogRequest.hpp:42-44); BACK answers the type's cancel button: the second for
 *             types 1, 3, 4, OK itself for type 0 and the error dialog (MsgDialogRequest.hpp:17-35,
 *             libSceIme/src/ModalDialog.cpp:63-65; the proposal's 10A); the second for type 9 too
 *             (amendment 3, 12A: Ariel's extension, the nearest sourced rule); with no button, nothing.
 *             Both end the dialog. With no buttons (mode 2, type None) only the title ends it,
 *             through abort_seq: no answer.
 *   bar       while a progress bar (kind 3, mode 2) is up, each poll reads the bar block
 *             (ariel_dialog_bar_read), as the set block: a whole one whose count differs from the
 *             last taken is taken, one of another request dropped; its rate (above 100 drawn as 100,
 *             Ariel's: the library keeps it in range) and message replace what is shown. A block
 *             written before the launcher took the request is applied when it opens. Until one is
 *             taken the request's message is shown.
 *
 *   kind 5, the save data dialog (the proposal's Amendment 2, 6A, 7A; amendment 4, 13A to 17A;
 *   amendment 5, 19A to 25A; dialog_page.h, "Kind 5" and "Kind 5's fields"):
 *   refused   (answered ARIEL_DLG_END_REFUSED, ans_button 0, ans_dir empty, as above) a mode other than
 *             1 (the list), 3 (a system message) and 5 (the progress bar), a save_count above
 *             ARIEL_DIALOG_SAVES_MAX (256, Ariel's own bound: refused, not cut; the proposal), a name
 *             with no NUL inside its 32 bytes (Ariel's, no source: the source's names hold one,
 *             SaveDataDialog.hpp:26-28), new_item above 1, item_style above 2, a disp_type above 3;
 *             a disp_type of 0 (no dispType: H's INVALID; libSceSaveDataDialog always sends 1..3
 *             since its step of amendment 5, title F's 2026-12-09 commit, which ended Ariel's interim that took
 *             a 0 with every field 0 on modes 1 and 5);
 *             mode 1: new_item 1 with a disp_type other than 1 (S draws the row on SAVE only, 20A),
 *             a focus_pos other than 0 and 6 (21A), focus_pos 0 with a focus_name, focus_pos 6 with
 *             an empty focus_name or one with no NUL, a sys_type, sys_value or button_type set;
 *             mode 5: focus_pos or focus_name set, a sys_type, sys_value or button_type set; mode 3:
 *             a sys_type other than 1, 2, 3, 4, 6, 7, 8, a button_type other than 0 (OK) for 1, 4, 6,
 *             7, 8 and 1 (YES / NO) for 2 and 3 (S; 13A, 25A), focus_pos or focus_name set.
 *             A kind 5 the caller does not show is refused as any kind.
 *   rows      mode 1: the "new saved data" row first when new_item is 1 (20A, S), then the
 *             non-empty names in the order given whose parameters are whole (23A, S: the caller's test,
 *             dlg_host_save_has, launcher/save_list.h save_list_has; with none every name counts);
 *             an empty name is not a row (AnyPS5 Export.cpp:84 takes the first non-empty one). The
 *             focus on the first row; with focus_pos 6 on the row named focus_name, the first when
 *             none is (21A, S). No rows (an empty list): one OK row (Ariel's: DESIGN.md "Save data
 *             list", "No saves: one OK row").
 *   move      dlg_host_save_act's PREV / NEXT move the focus, stopping at the first and the last
 *             row (Ariel's, as the Settings rows).
 *   choose    CHOOSE answers ARIEL_DLG_END_OK with ans_dir = the focused name and ans_button 1 (the
 *             only result and button values, SaveDataDialog.hpp:23-24); on the new item row ans_dir
 *             empty (20A, S); BACK answers ARIEL_DLG_END_CANCELED, ans_dir empty (Ariel's; how it
 *             becomes the title's result is the library's), on the empty list too (a save list's Back
 *             is always a cancel: home.html mdBack, sdEnd). On the empty list's OK row CHOOSE answers
 *             OK with ans_dir empty and ans_button 1 (Ariel's, DESIGN.md). The answer (ans_dir
 *             included) is whole before ans_seq (ariel_dialog_answer_save). Both end the dialog.
 *   message   mode 3: no rows; one OK button (types 1, 4, 6, 7, 8) or YES and NO (2, 3), the first
 *             focused (no source gives the focus; the message dialog's type 1, 13A); PREV / NEXT move
 *             it, CHOOSE answers ARIEL_DLG_END_OK with ans_button the place + 1 (OK and YES 1, NO 2;
 *             14A) and ans_dir empty; BACK does nothing (15A, S). sys_value is carried, not used.
 *   shown     modes 3 and 5: the save shown (save_pv) is the first non-empty name whose record is
 *             whole (S's bar: the first existing save), else the new item when new_item is 1 and
 *             disp_type 1 (20A), else none.
 *   bar       mode 5: no rows, no buttons; the bar block taken as for kind 3 mode 2 (whole, its
 *             request's only, a rate above 100 drawn as 100), its message unused (no SetMsg in
 *             this library, Export.cpp:119-138); only abort_seq closes it (Export.cpp:95-102): no
 *             answer.

 * `up` is what the overlaid bit and the drawing follow; after any event other than DLG_EV_NONE the
 * caller reads it again. `enter` is kept for the drawing (the Done key's label, later).
 *
 * Controls of dialog_test only (h->ctl): DLG_CTL_NO_RECHECK (req_seq not read again after the copy),
 * DLG_CTL_ODD_OPENS (an odd req_seq taken as a request), DLG_CTL_ABORT_IGNORED (abort_seq not
 * checked while a dialog is up), DLG_CTL_ANSWER_FIRST (ans_seq written before the answer's text),
 * DLG_CTL_AUTO_CAP (the keyboard opened with the automatic capital, a name's rule); kind 2's:
 * DLG_CTL_PANEL_REFUSED (kind 2 refused as an unknown kind), DLG_CTL_NO_LIVE (no live block written),
 * DLG_CTL_LIVE_NO_REQ (edit_req written 0), DLG_CTL_TEXT_ONLY (a caret-only change not written),
 * DLG_CTL_SET_IGNORED (the set block never read), DLG_CTL_SET_ANY_REQ (set_req not matched),
 * DLG_CTL_SET_NO_CLAMP (the set taken as given: breaks kept, no cut, the caret not clamped nor
 * moved out of a pair), DLG_CTL_SET_AGAIN (a set taken again at each poll, its count not kept),
 * DLG_CTL_SET_RAW (the set block read without its count), DLG_CTL_SET_NOT_LIVE (a field the set
 * changed not written back to the live block), DLG_CTL_BLOCKS_ANY_KIND (a text field's keyboard
 * reading the set block and writing the live block as a panel's); kinds 3 and 4's:
 * DLG_CTL_SHOWS_ALL (`shows` ignored), DLG_CTL_MSG_ANY (a mode, button_type or msg_len out of range
 * opened), DLG_CTL_FOCUS_FIRST (type 4 opened on its first button), DLG_CTL_BACK_ALONE_NONE (Back
 * with one OK does nothing, D1's old rule), DLG_CTL_BUTTON_PLACE (ans_button the place, not + 1),
 * DLG_CTL_BAR_RAW (the bar block read without its count), DLG_CTL_BAR_ANY_REQ (bar_req not matched);
 * type 9's: DLG_CTL_LABEL_ANY (an empty label or one with no NUL accepted), DLG_CTL_LABEL_STALE (a
 * later request's labels not taken: the first ones kept), DLG_CTL_LABEL_NO_CANCEL (Back on type 9
 * does nothing, 12C);
 * kind 5's: DLG_CTL_SAVE_EMPTY_ROWS (empty names kept as rows), DLG_CTL_SAVE_CUT (more than 256 names
 * cut instead of refused), DLG_CTL_SAVE_NO_NUL (a name without NUL accepted), DLG_CTL_SAVE_DIR_LATE
 * (ans_dir written after ans_seq), DLG_CTL_SAVE_ANY_MODE (any mode opened, a mode other than 1, 3
 * and 5 too, kind 5's fields of amendments 4 and 5 not checked: its meaning before them);
 * amendments 4 and 5's, in h->ctl2 (dlg_host_init2): DLG_CTL2_SAVE_NO_FILTER (names with no record
 * kept as rows), DLG_CTL2_NEW_ROW_LAST (the new item row after the saves), DLG_CTL2_FOCUS_HEAD
 * (focus_pos 6 ignored), DLG_CTL2_SAVE_ANY_FIELDS (the fields' checks skipped), DLG_CTL2_SYS_ANY_TYPE
 * (any mode 3 type and button_type opened, one button when unknown), DLG_CTL2_SYS_BACK (Back on mode 3
 * answers the last button), DLG_CTL2_SYS_DIR_KEPT (mode 3's answer leaves ans_dir as it was),
 * DLG_CTL2_NEW_DIR (the new item row answers the next row's name), DLG_CTL2_FIELDS_STALE (a later
 * request's fields not taken: the first ones kept), DLG_CTL2_PV_ANY (modes 3 and 5 show the first
 * name with no record too); kind 3 mode 3's, in h->ctl2 too: DLG_CTL2_MSG_SYS_ANY (any sys_type
 * opened), DLG_CTL2_MSG_SYS_NO_OK (opened with no button).
 */
#ifndef ARIEL_LAUNCHER_DIALOG_HOST_H
#define ARIEL_LAUNCHER_DIALOG_HOST_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "../../system/libs/dialog_page.h"
#include "osk.h"

_Static_assert(ARIEL_DIALOG_TEXT_MAX == OSK_TEXT_MAX, "the page's texts and the keyboard's hold the same units");

enum dlg_event {
	DLG_EV_NONE,
	DLG_EV_OPENED,                          /* a request opened the keyboard (one up before it closed) */
	DLG_EV_CLOSED,                          /* the dialog up closed with no answer (aborted, or a
						 * request aborted already took its place) */
	DLG_EV_REFUSED,                         /* a request answered ARIEL_DLG_END_REFUSED (one up closed) */
};
enum { DLG_CTL_NO_RECHECK = 1u << 0, DLG_CTL_ODD_OPENS = 1u << 1, DLG_CTL_ABORT_IGNORED = 1u << 2,
       DLG_CTL_ANSWER_FIRST = 1u << 3, DLG_CTL_AUTO_CAP = 1u << 4, DLG_CTL_PANEL_REFUSED = 1u << 5,
       DLG_CTL_NO_LIVE = 1u << 6, DLG_CTL_LIVE_NO_REQ = 1u << 7, DLG_CTL_TEXT_ONLY = 1u << 8,
       DLG_CTL_SET_IGNORED = 1u << 9, DLG_CTL_SET_ANY_REQ = 1u << 10, DLG_CTL_SET_NO_CLAMP = 1u << 11,
       DLG_CTL_SET_RAW = 1u << 12, DLG_CTL_SET_NOT_LIVE = 1u << 13, DLG_CTL_SET_AGAIN = 1u << 14,
       DLG_CTL_BLOCKS_ANY_KIND = 1u << 15, DLG_CTL_SHOWS_ALL = 1u << 16, DLG_CTL_MSG_ANY = 1u << 17,
       DLG_CTL_FOCUS_FIRST = 1u << 18, DLG_CTL_BACK_ALONE_NONE = 1u << 19, DLG_CTL_BUTTON_PLACE = 1u << 20,
       DLG_CTL_BAR_RAW = 1u << 21, DLG_CTL_BAR_ANY_REQ = 1u << 22, DLG_CTL_SAVE_EMPTY_ROWS = 1u << 23,
       DLG_CTL_SAVE_CUT = 1u << 24, DLG_CTL_SAVE_NO_NUL = 1u << 25, DLG_CTL_SAVE_DIR_LATE = 1u << 26,
       DLG_CTL_SAVE_ANY_MODE = 1u << 27, DLG_CTL_LABEL_ANY = 1u << 28, DLG_CTL_LABEL_STALE = 1u << 29,
       DLG_CTL_LABEL_NO_CANCEL = 1u << 30 };
/* kind 5's controls of amendments 4 and 5, kind 3 mode 3's of amendment 6 (h->ctl2) */
enum { DLG_CTL2_SAVE_NO_FILTER = 1u << 0, DLG_CTL2_NEW_ROW_LAST = 1u << 1, DLG_CTL2_FOCUS_HEAD = 1u << 2,
       DLG_CTL2_SAVE_ANY_FIELDS = 1u << 3, DLG_CTL2_SYS_ANY_TYPE = 1u << 4, DLG_CTL2_SYS_BACK = 1u << 5,
       DLG_CTL2_SYS_DIR_KEPT = 1u << 6, DLG_CTL2_NEW_DIR = 1u << 7, DLG_CTL2_FIELDS_STALE = 1u << 8,
       DLG_CTL2_PV_ANY = 1u << 9, DLG_CTL2_MSG_SYS_ANY = 1u << 10, DLG_CTL2_MSG_SYS_NO_OK = 1u << 11 };

/* dlg_host_init's `shows`: the kinds the caller can show */
#define DLG_SHOWS(kind) ((kind) < 32u ? 1u << (kind) : 0u)  /* kind is read from the shared page */
#define DLG_SHOWS_KEYBOARD (DLG_SHOWS(ARIEL_DLG_KIND_TEXT) | DLG_SHOWS(ARIEL_DLG_KIND_PANEL))
#define DLG_SHOWS_ALL (DLG_SHOWS_KEYBOARD | DLG_SHOWS(ARIEL_DLG_KIND_MESSAGE) | DLG_SHOWS(ARIEL_DLG_KIND_ERROR))
/* kind 5: not in DLG_SHOWS_ALL (kinds 1 to 4) until the launcher draws it; dialog_test's */
#define DLG_SHOWS_SAVE DLG_SHOWS(ARIEL_DLG_KIND_SAVE)

/* kinds 3 and 4: the pad's actions on the buttons, kind 5's on the rows (the caller maps the pad) */
enum dlg_msg_act { DLG_MSG_PREV, DLG_MSG_NEXT, DLG_MSG_CHOOSE, DLG_MSG_BACK };

#define DLG_BUTTONS_MAX 2u

struct dlg_host {
	uint32_t seen;                          /* the last whole request taken (0: none) */
	uint32_t cur;                           /* the request up, while up */
	bool up;
	uint32_t kind, max, len;                /* the request's, as copied */
	int32_t enter;                          /* the title's enter label value, for the drawing */
	uint16_t text[ARIEL_DIALOG_TEXT_MAX];   /* the copy (at most ARIEL_DIALOG_TEXT_MAX units) */
	/* kind 2 */
	uint32_t set_seen;                      /* the set block's count last taken (0: none) */
	uint16_t set[ARIEL_DIALOG_TEXT_MAX];    /* its copy */
	unsigned live_len, live_caret;          /* the field as the live block holds it (or as opened) */
	uint16_t live[ARIEL_DIALOG_TEXT_MAX];
	/* kinds 3 and 4: the request's, as copied */
	int32_t user;
	uint32_t mode, button_type, code, msg_len;
	uint8_t msg[ARIEL_DIALOG_MSG_MAX];
	unsigned buttons;                       /* 0..DLG_BUTTONS_MAX */
	unsigned focus;                         /* the focused place, < buttons */
	int cancel;                             /* the place Back chooses, -1: none */
	char btn_label[2][ARIEL_DIALOG_LABEL_MAX + 1]; /* type 9: the title's labels, as copied (a NUL after them) */
	/* kind 3, mode 2: the bar as shown */
	uint32_t bar_seen;                      /* the bar block's count last taken (0: none) */
	bool bar_taken;                         /* a block of this request taken: show bar_msg */
	uint32_t bar_rate, bar_len;
	uint8_t bar_msg[ARIEL_DIALOG_MSG_MAX];
	/* kind 5: the request's names, as copied (at most ARIEL_DIALOG_SAVES_MAX), and the list */
	uint32_t save_count;
	char save_names[ARIEL_DIALOG_SAVES_MAX][ARIEL_DIALOG_SAVE_NAME];
	unsigned save_rows;                     /* mode 1: the non-empty names (0: the empty list's OK row) */
	uint16_t save_row[ARIEL_DIALOG_SAVES_MAX + 1]; /* each row's place in save_names (DLG_SAVE_ROW_NEW: the new item) */
	unsigned save_focus;                    /* the focused row, < save_rows (0 on the empty list) */
	/* kind 5's fields of amendments 4 and 5, as copied */
	uint32_t sys_type, disp_type, new_item, focus_pos, item_style;
	uint64_t sys_value;
	char focus_name[ARIEL_DIALOG_SAVE_NAME];
	bool save_new_row;                      /* mode 1: row 0 is the "new saved data" row (20A) */
	int save_pv;                            /* modes 3, 5: the save shown (its place in save_names), -1 none */
	bool save_pv_new;                       /* modes 3, 5: no save shown, the new item shown instead */
	/* the caller's: whether a name's save has its parameters whole (23A; launcher/save_list.h
	 * save_list_has, the save's sce_sys/param.txt); NULL: every non-empty name has (a caller that
	 * reads no files) */
	bool (*save_has)(void *ctx, int32_t user, const char *name, uint32_t len);
	void *save_ctx;
	unsigned shows;                         /* DLG_SHOWS(kind) bits */
	unsigned ctl;
	unsigned ctl2;                          /* DLG_CTL2_*: dialog_test's controls (h->ctl's bits are all taken) */
};

/* per title run, with a fresh page (seen 0: the page's req_seq starts at 0); shows: the kinds the
 * caller can show (DLG_SHOWS_*), the rest refused; ctl2: dialog_test's second set of controls */
static inline void dlg_host_init2(struct dlg_host *h, unsigned shows, unsigned ctl, unsigned ctl2)
{
	memset(h, 0, sizeof *h);
	h->shows = shows;
	h->ctl = ctl;
	h->ctl2 = ctl2;
	h->save_pv = -1;
}
static inline void dlg_host_init(struct dlg_host *h, unsigned shows, unsigned ctl)
{
	dlg_host_init2(h, shows, ctl, 0);
}
/* kind 5: the caller's test of a name's record (the rules, kind 5's "rows"), kept across requests */
static inline void dlg_host_save_has(struct dlg_host *h, bool (*has)(void *ctx, int32_t user, const char *name,
                                                                      uint32_t len), void *ctx)
{
	h->save_has = has;
	h->save_ctx = ctx;
}

static inline bool dlg_host_is_keyboard_(uint32_t kind)
{
	return kind == ARIEL_DLG_KIND_TEXT || kind == ARIEL_DLG_KIND_PANEL;
}

/* a keyboard (kind 1 or 2) is up: the caller draws osk and gives it the pad */
static inline bool dlg_host_keyboard(const struct dlg_host *h)
{
	return h->up && dlg_host_is_keyboard_(h->kind);
}

/* a message or error dialog (kind 3 or 4) is up */
static inline bool dlg_host_message(const struct dlg_host *h)
{
	return h->up && (h->kind == ARIEL_DLG_KIND_MESSAGE || h->kind == ARIEL_DLG_KIND_ERROR);
}

/* a save data dialog (kind 5) is up: mode 1 the list (save_rows, dlg_host_save_name, save_focus),
 * mode 5 the bar (bar_rate) */
static inline bool dlg_host_save(const struct dlg_host *h)
{
	return h->up && h->kind == ARIEL_DLG_KIND_SAVE;
}

/* kind 5, mode 1: the i-th row's name (not NUL-terminated past *len bytes); NULL past the last row
 * (on the empty list, the OK row has no name) */
static inline bool dlg_host_save_is_new(const struct dlg_host *h, unsigned i);
static inline const char *dlg_host_save_name(const struct dlg_host *h, unsigned i, uint32_t *len)
{
	if (i >= h->save_rows || dlg_host_save_is_new(h, i))
		return NULL;
	const char *name = h->save_names[h->save_row[i]];
	const void *nul = memchr(name, 0, ARIEL_DIALOG_SAVE_NAME);
	*len = nul ? (uint32_t)((const char *)nul - name) : ARIEL_DIALOG_SAVE_NAME;
	return name;
}

#define DLG_SAVE_ROW_NEW 0xFFFFu                /* save_row's mark of the "new saved data" row */
/* kind 5, mode 1: whether row i is the "new saved data" row (no name; 20A) */
static inline bool dlg_host_save_is_new(const struct dlg_host *h, unsigned i)
{
	return i < h->save_rows && h->save_row[i] == DLG_SAVE_ROW_NEW;
}
/* kind 5, modes 3 and 5: the save shown (its name, *len bytes), NULL when none (dlg_host_save_pv_new
 * then says whether the new item is shown instead) */
static inline const char *dlg_host_save_pv(const struct dlg_host *h, uint32_t *len)
{
	if (h->save_pv < 0 || h->save_pv >= (int)ARIEL_DIALOG_SAVES_MAX)
		return NULL;
	const char *name = h->save_names[h->save_pv];
	const void *nul = memchr(name, 0, ARIEL_DIALOG_SAVE_NAME);
	*len = nul ? (uint32_t)((const char *)nul - name) : ARIEL_DIALOG_SAVE_NAME;
	return name;
}

/* kind 3, type 9: the title's label of button i (UTF-8, NUL-terminated; "" for another type or i > 1) */
static inline const char *dlg_host_label(const struct dlg_host *h, unsigned i)
{
	if (i > 1 || h->kind != ARIEL_DLG_KIND_MESSAGE || h->button_type != ARIEL_MSG_BUTTONS_LABELS)
		return "";
	return h->btn_label[i];
}

/* the text a message dialog shows (the bar's latest once one is taken); UTF-8, *len bytes */
static inline const uint8_t *dlg_host_msg_text(const struct dlg_host *h, uint32_t *len)
{
	if (h->bar_taken) {
		*len = h->bar_len;
		return h->bar_msg;
	}
	*len = h->msg_len < ARIEL_DIALOG_MSG_MAX ? h->msg_len : ARIEL_DIALOG_MSG_MAX;
	return h->msg;
}

static inline void dlg_host_answer_(struct dlg_host *h, struct ariel_dialog_page *page, uint32_t seq,
				    uint32_t end, const uint16_t *text, uint32_t len)
{
	if (h->ctl & DLG_CTL_ANSWER_FIRST) {
		__atomic_store_n(&page->ans_seq, seq, __ATOMIC_RELEASE);
		ARIEL_DIALOG_HOOK(page, ARIEL_DIALOG_AT_ANS_STORE);
	}
	ariel_dialog_answer(page, seq, end, text, len);
}

/* the dialog up closed with no answer; whether one was up */
static inline bool dlg_host_drop_(struct dlg_host *h, struct osk *k)
{
	if (!h->up)
		return false;
	if (dlg_host_is_keyboard_(h->kind))
		osk_end(k);
	h->up = false;
	return true;
}

/* kinds 3 and 4: the buttons of the request in h (the rules, "buttons") */
static inline void dlg_host_buttons_(struct dlg_host *h)
{
	h->buttons = 0;
	h->focus = 0;
	h->cancel = -1;
	if (h->kind == ARIEL_DLG_KIND_ERROR) {
		h->buttons = 1;
		h->cancel = 0;
	} else if (h->mode == ARIEL_MSG_MODE_USER) {
		switch (h->button_type) {
		case ARIEL_MSG_BUTTONS_OK: h->buttons = 1; h->cancel = 0; break;
		case ARIEL_MSG_BUTTONS_YES_NO:
		case ARIEL_MSG_BUTTONS_OK_CANCEL: h->buttons = 2; h->cancel = 1; break;
		case ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO:
			h->buttons = 2;
			h->cancel = 1;
			h->focus = (h->ctl & DLG_CTL_FOCUS_FIRST) ? 0 : 1;
			break;
		case ARIEL_MSG_BUTTONS_LABELS:          /* amendment 3: the title's two labels; Back the second (12A) */
			h->buttons = 2;
			h->cancel = (h->ctl & DLG_CTL_LABEL_NO_CANCEL) ? -1 : 1;
			break;
		default: break;                 /* None: the title closes it */
		}
	} else if (h->mode == ARIEL_MSG_MODE_SYSTEM && !(h->ctl2 & DLG_CTL2_MSG_SYS_NO_OK)) {
		h->buttons = 1;                 /* amendment 6: one OK, Back answers it */
		h->cancel = 0;
	}
	if (h->buttons == 1 && (h->ctl & DLG_CTL_BACK_ALONE_NONE))
		h->cancel = -1;
}

/* kind 3 mode 2, kind 5 mode 5: the bar block, if whole, new and of the dialog up, shown (the rules,
 * "bar") */
static inline void dlg_host_take_bar_(struct dlg_host *h, const struct ariel_dialog_page *page)
{
	if (!h->up || !((h->kind == ARIEL_DLG_KIND_MESSAGE && h->mode == ARIEL_MSG_MODE_PROGRESS) ||
			(h->kind == ARIEL_DLG_KIND_SAVE && h->mode == ARIEL_SAVE_MODE_PROGRESS)))
		return;
	static uint8_t buf[ARIEL_DIALOG_MSG_MAX];
	uint32_t seq = 0, req = 0, rate = 0, n = 0;
	bool ok;
	if (h->ctl & DLG_CTL_BAR_RAW) {
		seq = page->bar_seq;
		req = page->bar_req;
		rate = page->bar_rate;
		n = page->bar_msg_len < ARIEL_DIALOG_MSG_MAX ? page->bar_msg_len : ARIEL_DIALOG_MSG_MAX;
		memcpy(buf, page->bar_msg, n);
		ok = true;
	} else {
		ok = ariel_dialog_bar_read(page, &seq, &req, &rate, buf, &n);
	}
	if (!ok || seq == h->bar_seen)
		return;
	h->bar_seen = seq;
	if (req != h->cur && !(h->ctl & DLG_CTL_BAR_ANY_REQ))
		return;
	h->bar_rate = rate > 100u ? 100u : rate;
	h->bar_len = n;
	memcpy(h->bar_msg, buf, n);
	h->bar_taken = true;
}

/* kinds 3 and 4: whether the request in h can be shown (the rules, "not drawable") */
static inline bool dlg_host_msg_ok_(const struct dlg_host *h)
{
	if (h->ctl & DLG_CTL_MSG_ANY)
		return true;
	if (h->msg_len > ARIEL_DIALOG_MSG_MAX)
		return false;
	if (h->kind == ARIEL_DLG_KIND_ERROR)
		return true;
	if (h->mode == ARIEL_MSG_MODE_PROGRESS)
		return true;
	if (h->mode == ARIEL_MSG_MODE_SYSTEM)           /* amendment 6: the one type with words */
		return (h->sys_type == ARIEL_MSG_SYS_PSN_COMMUNICATION || (h->ctl2 & DLG_CTL2_MSG_SYS_ANY)) &&
		       h->button_type == ARIEL_MSG_BUTTONS_OK;
	if (h->mode != ARIEL_MSG_MODE_USER)
		return false;
	if (h->button_type == ARIEL_MSG_BUTTONS_LABELS) {      /* amendment 3, 11A: both labels, each with its NUL */
		if (h->ctl & DLG_CTL_LABEL_ANY)
			return true;
		for (unsigned i = 0; i < 2; i++)
			if (!h->btn_label[i][0] || !memchr(h->btn_label[i], 0, ARIEL_DIALOG_LABEL_MAX))
				return false;
		return true;
	}
	return h->button_type <= ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO;
}

/* kind 5: whether focus_name is all zero (the field cleared) */
static inline bool dlg_host_focus_name_zero_(const struct dlg_host *h)
{
	for (unsigned i = 0; i < ARIEL_DIALOG_SAVE_NAME; i++)
		if (h->focus_name[i])
			return false;
	return true;
}
/* kind 5, mode 3: the buttons of a system message type (amendment 4, 13A; amendment 5, 25A): 1 (OK)
 * for 1, 4, 6, 7, 8; 2 (YES / NO) for 2 and 3; 0 for a type the launcher does not show */
static inline unsigned dlg_host_sys_buttons_(uint32_t sys_type)
{
	switch (sys_type) {
	case ARIEL_SAVE_SYS_NODATA:
	case ARIEL_SAVE_SYS_NOSPACE:
	case ARIEL_SAVE_SYS_FILE_CORRUPTED:
	case ARIEL_SAVE_SYS_FINISHED:
	case ARIEL_SAVE_SYS_NOSPACE_CONTINUABLE: return 1;
	case ARIEL_SAVE_SYS_CONFIRM:
	case ARIEL_SAVE_SYS_OVERWRITE: return 2;
	default: return 0;
	}
}
/* kind 5: whether amendments 4 and 5's fields of the request in h can be shown (the rules, kind 5's
 * "refused") */
static inline bool dlg_host_save_fields_ok_(const struct dlg_host *h)
{
	if ((h->ctl2 & DLG_CTL2_SAVE_ANY_FIELDS) || (h->ctl & DLG_CTL_SAVE_ANY_MODE))
		return true;    /* DLG_CTL_SAVE_ANY_MODE: any mode opened, its fields unchecked, as before them */
	if (h->new_item > 1 || h->item_style > ARIEL_SAVE_ITEM_STYLE_MAX)
		return false;
	if (h->disp_type == 0 || h->disp_type > ARIEL_SAVE_DISP_DELETE)
		return false;
	if (h->mode == ARIEL_SAVE_MODE_SYSMSG) {
		const unsigned b = dlg_host_sys_buttons_(h->sys_type);
		if (!(h->ctl2 & DLG_CTL2_SYS_ANY_TYPE) &&
		    (!b || h->button_type != (b == 2 ? (uint32_t)ARIEL_MSG_BUTTONS_YES_NO : (uint32_t)ARIEL_MSG_BUTTONS_OK)))
			return false;
		return h->focus_pos == ARIEL_SAVE_FOCUS_LISTHEAD && dlg_host_focus_name_zero_(h);
	}
	if (h->sys_type || h->sys_value || h->button_type)
		return false;
	if (h->mode == ARIEL_SAVE_MODE_PROGRESS)
		return h->focus_pos == ARIEL_SAVE_FOCUS_LISTHEAD && dlg_host_focus_name_zero_(h);
	/* mode 1 */
	if (h->new_item && h->disp_type != ARIEL_SAVE_DISP_SAVE)
		return false;
	if (h->focus_pos == ARIEL_SAVE_FOCUS_LISTHEAD)
		return dlg_host_focus_name_zero_(h);
	return h->focus_pos == ARIEL_SAVE_FOCUS_DIRNAME && h->focus_name[0] &&
	       memchr(h->focus_name, 0, ARIEL_DIALOG_SAVE_NAME);
}
/* kind 5: whether the request in h can be shown (the rules, kind 5's "refused") */
static inline bool dlg_host_save_ok_(const struct dlg_host *h)
{
	if (h->mode != ARIEL_SAVE_MODE_LIST && h->mode != ARIEL_SAVE_MODE_PROGRESS &&
	    h->mode != ARIEL_SAVE_MODE_SYSMSG && !(h->ctl & DLG_CTL_SAVE_ANY_MODE))
		return false;
	if (h->save_count > ARIEL_DIALOG_SAVES_MAX && !(h->ctl & DLG_CTL_SAVE_CUT))
		return false;
	const uint32_t n = h->save_count < ARIEL_DIALOG_SAVES_MAX ? h->save_count : ARIEL_DIALOG_SAVES_MAX;
	if (!(h->ctl & DLG_CTL_SAVE_NO_NUL))
		for (uint32_t i = 0; i < n; i++)
			if (!memchr(h->save_names[i], 0, ARIEL_DIALOG_SAVE_NAME))
				return false;
	return dlg_host_save_fields_ok_(h);
}
/* kind 5: whether name i of the request has a whole record (the caller's test; none: every one) */
static inline bool dlg_host_save_has_(const struct dlg_host *h, uint32_t i)
{
	if (!h->save_has || (h->ctl2 & DLG_CTL2_SAVE_NO_FILTER))
		return true;
	const char *name = h->save_names[i];
	const void *nul = memchr(name, 0, ARIEL_DIALOG_SAVE_NAME);
	return h->save_has(h->save_ctx, h->user, name,
	                   nul ? (uint32_t)((const char *)nul - name) : ARIEL_DIALOG_SAVE_NAME);
}
/* kind 5: the rows of the request in h (the rules, "rows"); modes 3 and 5 have none: the save shown
 * and mode 3's buttons */
static inline void dlg_host_save_rows_(struct dlg_host *h)
{
	h->buttons = 0;
	h->focus = 0;
	h->cancel = -1;
	h->save_rows = 0;
	h->save_focus = 0;
	h->save_new_row = false;
	h->save_pv = -1;
	h->save_pv_new = false;
	const uint32_t n = h->save_count < ARIEL_DIALOG_SAVES_MAX ? h->save_count : ARIEL_DIALOG_SAVES_MAX;
	const bool new_ok = h->new_item && h->disp_type == ARIEL_SAVE_DISP_SAVE;
	if (h->mode != ARIEL_SAVE_MODE_LIST) {
		for (uint32_t i = 0; i < n && h->save_pv < 0; i++)
			if (h->save_names[i][0] && ((h->ctl2 & DLG_CTL2_PV_ANY) || dlg_host_save_has_(h, i)))
				h->save_pv = (int)i;
		h->save_pv_new = h->save_pv < 0 && new_ok;
		if (h->mode == ARIEL_SAVE_MODE_SYSMSG)
			h->buttons = (h->ctl2 & DLG_CTL2_SYS_ANY_TYPE) && !dlg_host_sys_buttons_(h->sys_type)
			                     ? 1u : dlg_host_sys_buttons_(h->sys_type);
		return;
	}
	const bool last = (h->ctl2 & DLG_CTL2_NEW_ROW_LAST) != 0;
	if (new_ok && !last)
		h->save_row[h->save_rows++] = DLG_SAVE_ROW_NEW;
	for (uint32_t i = 0; i < n; i++)
		if ((h->save_names[i][0] && dlg_host_save_has_(h, i)) || (h->ctl & DLG_CTL_SAVE_EMPTY_ROWS))
			h->save_row[h->save_rows++] = (uint16_t)i;
	if (new_ok && last)
		h->save_row[h->save_rows++] = DLG_SAVE_ROW_NEW;
	h->save_new_row = new_ok;
	if (h->focus_pos == ARIEL_SAVE_FOCUS_DIRNAME && !(h->ctl2 & DLG_CTL2_FOCUS_HEAD))
		for (unsigned r = 0; r < h->save_rows; r++) {
			uint32_t len = 0;
			const char *name = dlg_host_save_name(h, r, &len);
			if (name && len == strnlen(h->focus_name, ARIEL_DIALOG_SAVE_NAME) && !memcmp(name, h->focus_name, len)) {
				h->save_focus = r;
				break;
			}
		}
}
static inline bool dlg_host_panel_(const struct dlg_host *h)
{
	return h->up && (h->kind == ARIEL_DLG_KIND_PANEL || (h->ctl & DLG_CTL_BLOCKS_ANY_KIND));
}

/* the field as the live block holds it */
static inline void dlg_host_keep_live_(struct dlg_host *h, const struct osk *k)
{
	memcpy(h->live, k->text, k->len * sizeof *k->text);
	h->live_len = k->len;
	h->live_caret = k->caret;
}

/* kind 2: the set block, if whole, new and of the panel up, put in the field (the rules, "set") */
static inline void dlg_host_take_set_(struct dlg_host *h, const struct ariel_dialog_page *page, struct osk *k)
{
	if (!dlg_host_panel_(h) || (h->ctl & DLG_CTL_SET_IGNORED))
		return;
	uint32_t seq = 0, req = 0, n = 0, caret = 0;
	bool ok;
	if (h->ctl & DLG_CTL_SET_RAW) {         /* the fields read with no count check */
		seq = page->set_seq;
		req = page->set_req;
		n = page->set_len < ARIEL_DIALOG_TEXT_MAX ? page->set_len : ARIEL_DIALOG_TEXT_MAX;
		caret = page->set_caret;
		memcpy(h->set, page->set, n * sizeof *h->set);
		ok = true;
	} else {
		ok = ariel_dialog_set_read(page, &seq, &req, h->set, &n, &caret);
	}
	if (!ok || (seq == h->set_seen && !(h->ctl & DLG_CTL_SET_AGAIN)))
		return;
	h->set_seen = seq;
	if (req != h->cur && !(h->ctl & DLG_CTL_SET_ANY_REQ))
		return;
	const bool clamp = !(h->ctl & DLG_CTL_SET_NO_CLAMP);
	const unsigned max = clamp ? k->max : OSK_TEXT_MAX;
	k->len = 0;
	for (unsigned i = 0; i < n && k->len < max; i++)    /* osk_open's rules: breaks dropped, the cut */
		if (!clamp || (h->set[i] != '\r' && h->set[i] != '\n'))
			k->text[k->len++] = h->set[i];
	k->caret = clamp && caret > k->len ? k->len : caret;
	if (clamp)
		osk_caret_out_of_pair(k);
	if (h->ctl & DLG_CTL_SET_NOT_LIVE)
		dlg_host_keep_live_(h, k);
}

/* Every 10 ms while a title runs (page NULL or not ready: nothing). */
static inline enum dlg_event dlg_host_poll(struct dlg_host *h, struct ariel_dialog_page *page, struct osk *k)
{
	if (!ariel_dialog_page_ready(page))
		return DLG_EV_NONE;
	const uint32_t s = __atomic_load_n(&page->req_seq, __ATOMIC_ACQUIRE);
	if (s != h->seen && (!(s & 1u) || (h->ctl & DLG_CTL_ODD_OPENS))) {
		ARIEL_DIALOG_HOOK(page, ARIEL_DIALOG_AT_REQ_READ);
		/* the copy, kept apart until it is known whole: the dialog up keeps its own fields */
		static uint16_t text[ARIEL_DIALOG_TEXT_MAX];
		static uint8_t msg[ARIEL_DIALOG_MSG_MAX];
		static char names[ARIEL_DIALOG_SAVES_MAX][ARIEL_DIALOG_SAVE_NAME];
		static char labels[2][ARIEL_DIALOG_LABEL_MAX];
		const uint32_t kind = page->kind, max = page->max, len = page->text_len;
		const int32_t enter = page->enter, user = page->user;
		const uint32_t mode = page->mode, button_type = page->button_type, code = page->code;
		const uint32_t msg_len = page->msg_len;
		const uint32_t sys_type = page->sys_type, disp_type = page->disp_type, new_item = page->new_item;
		const uint32_t focus_pos = page->focus_pos, item_style = page->item_style;
		const uint64_t sys_value = page->sys_value;
		char focus_name[ARIEL_DIALOG_SAVE_NAME];
		memcpy(focus_name, page->focus_name, sizeof focus_name);
		const uint32_t n = len < ARIEL_DIALOG_TEXT_MAX ? len : ARIEL_DIALOG_TEXT_MAX;
		const uint32_t mn = msg_len < ARIEL_DIALOG_MSG_MAX ? msg_len : ARIEL_DIALOG_MSG_MAX;
		memcpy(text, page->text, n * sizeof *text);
		memcpy(msg, page->msg, mn);
		const uint32_t save_count = kind == ARIEL_DLG_KIND_SAVE ? page->save_count : 0;
		const uint32_t sn = save_count < ARIEL_DIALOG_SAVES_MAX ? save_count : ARIEL_DIALOG_SAVES_MAX;
		memcpy(names, page->save_names, (size_t)sn * ARIEL_DIALOG_SAVE_NAME);
		memcpy(labels, page->btn_label, sizeof labels);
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if ((h->ctl & DLG_CTL_NO_RECHECK) || __atomic_load_n(&page->req_seq, __ATOMIC_RELAXED) == s) {
			h->seen = s;
			const bool was = dlg_host_drop_(h, k);  /* the title asked for another: the old one is over */
			h->kind = kind;
			h->max = max;
			h->enter = enter;
			h->len = len;
			memcpy(h->text, text, n * sizeof *text);
			h->user = user;
			h->mode = mode;
			h->button_type = button_type;
			h->code = code;
			h->msg_len = msg_len;
			memcpy(h->msg, msg, mn);
			h->save_count = save_count;
			memcpy(h->save_names, names, (size_t)sn * ARIEL_DIALOG_SAVE_NAME);
			if (!(h->ctl2 & DLG_CTL2_FIELDS_STALE) || !h->disp_type) {
				h->sys_type = sys_type;
				h->disp_type = disp_type;
				h->sys_value = sys_value;
				h->new_item = new_item;
				h->focus_pos = focus_pos;
				h->item_style = item_style;
				memcpy(h->focus_name, focus_name, sizeof focus_name);
			}
			if (!(h->ctl & DLG_CTL_LABEL_STALE) || !h->btn_label[0][0])
				for (unsigned i = 0; i < 2; i++) {
					memcpy(h->btn_label[i], labels[i], ARIEL_DIALOG_LABEL_MAX);
					h->btn_label[i][ARIEL_DIALOG_LABEL_MAX] = 0;    /* the copy's own end */
				}
			if (__atomic_load_n(&page->abort_seq, __ATOMIC_ACQUIRE) == s)
				return was ? DLG_EV_CLOSED : DLG_EV_NONE;
			const bool shown = (h->shows & DLG_SHOWS(kind)) || (h->ctl & DLG_CTL_SHOWS_ALL);
			bool ok;
			if (dlg_host_is_keyboard_(kind))
				ok = (kind == ARIEL_DLG_KIND_TEXT || !(h->ctl & DLG_CTL_PANEL_REFUSED)) && max >= 1 &&
				     max <= ARIEL_DIALOG_TEXT_MAX && len <= max;
			else if (kind == ARIEL_DLG_KIND_MESSAGE || kind == ARIEL_DLG_KIND_ERROR)
				ok = dlg_host_msg_ok_(h);
			else if (kind == ARIEL_DLG_KIND_SAVE)
				ok = dlg_host_save_ok_(h);
			else
				ok = false;
			if (!ok || !shown) {
				if (dlg_host_is_keyboard_(kind))
					dlg_host_answer_(h, page, s, ARIEL_DLG_END_REFUSED, NULL, 0);
				else if (kind == ARIEL_DLG_KIND_SAVE)
					ariel_dialog_answer_save(page, s, ARIEL_DLG_END_REFUSED, NULL, 0);
				else
					ariel_dialog_answer_button(page, s, ARIEL_DLG_END_REFUSED, 0);
				return DLG_EV_REFUSED;
			}
			h->cur = s;
			h->up = true;
			if (!dlg_host_is_keyboard_(kind)) {
				if (kind == ARIEL_DLG_KIND_SAVE)
					dlg_host_save_rows_(h);
				else
					dlg_host_buttons_(h);
				h->bar_taken = false;
				h->bar_rate = 0;
				dlg_host_take_bar_(h, page);    /* a bar the title moved before this poll */
				return DLG_EV_OPENED;
			}
			osk_open(k, h->text, h->len, h->len /* the caret at the end */, h->max,
			         (h->ctl & DLG_CTL_AUTO_CAP) != 0, 0);
			dlg_host_keep_live_(h, k);      /* the session's own text and caret: nothing written */
			dlg_host_take_set_(h, page, k); /* a set the title made before this poll */
			return DLG_EV_OPENED;
		}
		/* moved during the copy: dropped, taken whole at a later poll */
	}
	if (h->up && !(h->ctl & DLG_CTL_ABORT_IGNORED) &&
	    __atomic_load_n(&page->abort_seq, __ATOMIC_ACQUIRE) == h->cur) {
		dlg_host_drop_(h, k);
		return DLG_EV_CLOSED;
	}
	dlg_host_take_set_(h, page, k);
	dlg_host_take_bar_(h, page);
	return DLG_EV_NONE;
}

/* kind 2, after the turn's events (osk_act, dlg_host_end) and dlg_host_poll: the field written whole
 * to the live block when its text or caret differs from what the block last held (the rules,
 * "live"). Whether it was written (the caller draws the keyboard again). */
static inline bool dlg_host_live(struct dlg_host *h, struct ariel_dialog_page *page, const struct osk *k)
{
	if (!dlg_host_panel_(h) || (h->ctl & DLG_CTL_NO_LIVE))
		return false;
	const bool text = k->len != h->live_len || memcmp(k->text, h->live, k->len * sizeof *k->text);
	if (!text && (k->caret == h->live_caret || (h->ctl & DLG_CTL_TEXT_ONLY)))
		return false;
	ariel_dialog_edit_write(page, (h->ctl & DLG_CTL_LIVE_NO_REQ) ? 0 : h->cur, k->text, k->len, k->caret);
	dlg_host_keep_live_(h, k);
	return true;
}

/* The keyboard's event while a dialog is up (osk_act's): Done answers OK with the text as typed and
 * ends the keyboard, Close answers CANCELED. Whether the dialog ended. */
static inline bool dlg_host_end(struct dlg_host *h, struct ariel_dialog_page *page, struct osk *k, enum osk_event ev)
{
	if (!dlg_host_keyboard(h) || ev == OSK_EV_NONE)
		return false;
	if (ev == OSK_EV_DONE) {
		dlg_host_answer_(h, page, h->cur, ARIEL_DLG_END_OK, k->text, k->len);
		osk_end(k);
	} else {
		dlg_host_answer_(h, page, h->cur, ARIEL_DLG_END_CANCELED, NULL, 0);
	}
	h->up = false;
	return true;
}

/* Kinds 3 and 4: a pad action on the buttons (the rules, "move", "choose"). Whether the dialog
 * ended (answered). */
static inline bool dlg_host_msg_act(struct dlg_host *h, struct ariel_dialog_page *page, enum dlg_msg_act a)
{
	if (!dlg_host_message(h) || !h->buttons)
		return false;
	int place = -1;
	switch (a) {
	case DLG_MSG_PREV: if (h->focus > 0) h->focus--; return false;
	case DLG_MSG_NEXT: if (h->focus + 1 < h->buttons) h->focus++; return false;
	case DLG_MSG_CHOOSE: place = (int)h->focus; break;
	case DLG_MSG_BACK: place = h->cancel; break;
	}
	if (place < 0)
		return false;
	const uint32_t button = (uint32_t)place + ((h->ctl & DLG_CTL_BUTTON_PLACE) ? 0u : 1u);
	if (h->ctl & DLG_CTL_ANSWER_FIRST) {
		__atomic_store_n(&page->ans_seq, h->cur, __ATOMIC_RELEASE);
		ARIEL_DIALOG_HOOK(page, ARIEL_DIALOG_AT_ANS_STORE);
	}
	ariel_dialog_answer_button(page, h->cur, ARIEL_DLG_END_OK, button);
	h->up = false;
	return true;
}

/* Kind 5, mode 3: a pad action on the buttons (the rules, kind 5's "message"). Whether it ended. */
static inline bool dlg_host_sys_act_(struct dlg_host *h, struct ariel_dialog_page *page, enum dlg_msg_act a)
{
	uint32_t button = 0;
	switch (a) {
	case DLG_MSG_PREV: if (h->focus > 0) h->focus--; return false;
	case DLG_MSG_NEXT: if (h->focus + 1 < h->buttons) h->focus++; return false;
	case DLG_MSG_CHOOSE: button = h->focus + 1u; break;
	case DLG_MSG_BACK:
		if (!(h->ctl2 & DLG_CTL2_SYS_BACK))
			return false;   /* 15A: Back does nothing on these types */
		button = h->buttons;
		break;
	}
	if (!(h->ctl2 & DLG_CTL2_SYS_DIR_KEPT))
		memset(page->ans_dir, 0, sizeof page->ans_dir);     /* before ans_seq (its release) */
	ariel_dialog_answer_button(page, h->cur, ARIEL_DLG_END_OK, button);
	h->up = false;
	return true;
}
/* Kind 5: a pad action (the rules, kind 5's "move", "choose"): mode 1 on the rows, mode 3 on the
 * buttons. Whether the dialog ended (answered). Mode 5: nothing (the title closes it). */
static inline bool dlg_host_save_act(struct dlg_host *h, struct ariel_dialog_page *page, enum dlg_msg_act a)
{
	if (dlg_host_save(h) && h->mode == ARIEL_SAVE_MODE_SYSMSG)
		return dlg_host_sys_act_(h, page, a);
	if (!dlg_host_save(h) || h->mode != ARIEL_SAVE_MODE_LIST)
		return false;
	uint32_t end = ARIEL_DLG_END_OK, len = 0;
	const char *dir = NULL;
	switch (a) {
	case DLG_MSG_PREV: if (h->save_focus > 0) h->save_focus--; return false;
	case DLG_MSG_NEXT: if (h->save_focus + 1 < h->save_rows) h->save_focus++; return false;
	case DLG_MSG_CHOOSE:
		dir = dlg_host_save_name(h, h->save_focus, &len);
		if (!dir && (h->ctl2 & DLG_CTL2_NEW_DIR) && dlg_host_save_is_new(h, h->save_focus))
			dir = dlg_host_save_name(h, h->save_focus + 1u, &len);
		break;
	case DLG_MSG_BACK: end = ARIEL_DLG_END_CANCELED; break;
	}
	if (!dir)
		len = 0;
	if (h->ctl & DLG_CTL_SAVE_DIR_LATE) {   /* ans_seq before ans_dir */
		ariel_dialog_answer_button(page, h->cur, end, end == ARIEL_DLG_END_OK ? 1u : 0u);
		memset(page->ans_dir, 0, sizeof page->ans_dir);
		if (len)
			memcpy(page->ans_dir, dir, len < ARIEL_DIALOG_SAVE_NAME ? len : ARIEL_DIALOG_SAVE_NAME - 1u);
		ARIEL_DIALOG_HOOK(page, ARIEL_DIALOG_AT_ANS_STORE);
	} else {
		ariel_dialog_answer_save(page, h->cur, end, dir, len);
	}
	h->up = false;
	return true;
}

/* The title's process ended: any dialog closed, no answer. */
static inline void dlg_host_title_ended(struct dlg_host *h, struct osk *k)
{
	dlg_host_drop_(h, k);
}

#endif
