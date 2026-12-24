/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the dialog page and the launcher's rules for it on the CPU
 * (system/libs/dialog_page.h, launcher/dialog_host.h; sdk/PROPOSAL-ime-dialog-channel.md, step 1).
 *
 * The test plays both sides in one thread, deterministically: the runtime with dialog_page.h's
 * runtime helpers (ariel_dialog_request / _abort / _answered) on one mapping of a memfd, the
 * launcher with dialog_host.h and osk.h on a second mapping of the same memfd (two views of one
 * page, as the two processes have). Where the order of the two sides' stores matters (a request
 * written while the launcher copies it, an answer read while the launcher writes it) the test
 * steps in through ARIEL_DIALOG_HOOK, which dialog_page.h and dialog_host.h call at those points.
 *
 * Cases:
 *  1. map: a size-0 memfd sized to the page, a shorter one refused; ready only after init.
 *  2. open: a request with a UTF-16 text holding 0x4E2D opens the keyboard with that text, its max,
 *     the caret at the end, enter kept; seen again, nothing new.
 *  3. done: typing (Space, a letter) then Done: answered OK with the text as typed, the keyboard
 *     ended; nothing answered before Done.
 *  4. close: Close answers CANCELED, no text.
 *  5. abort up: an abort while the dialog is up closes it with no answer.
 *  6. abort first: a request aborted before the launcher's first poll never opens.
 *  7. replace: a second request while one is up takes its place (the first never answered); an
 *     abort of the first afterwards changes nothing; Done answers the second.
 *  8. torn: inside ariel_dialog_request, after kind / max / enter / text_len and before the text
 *     (the hook AT_REQ_MID), req_seq is odd and a launcher's poll opens nothing; once the helper
 *     returned, a poll opens the whole text.
 *  9. moved: a whole new request (ariel_dialog_request) written between the launcher's read of
 *     req_seq and its copy (the hook AT_REQ_READ, an order two processes may take): the copy
 *     dropped, nothing opened; the next poll opens the new request whole.
 * 10. refused: kind 9 (unknown), max 0, max 2049, text_len > max: each answered REFUSED, nothing
 *     opened; one up before it is closed with no answer.
 * 11. title ended: the dialog up closed, no answer.
 * 12. the answer whole (throughout): after every store of an answer (the hook AT_ANS_STORE) the
 *     runtime's ariel_dialog_answered either says "not yet" or returns the final end and text.
 * 13. small first: a request with an empty text opens the keyboard without the automatic capital
 *     (osk.h, "a title's field starts small"): q typed is 'q'.
 * 14. the IME panel (kind 2; the test plays libSceIme's side with ariel_dialog_set_write and
 *     ariel_dialog_edit_read, as system/libs/ime.c does): it opens the keyboard with its text, max,
 *     enter and the caret at the end, writing nothing; a typed letter and a caret move each appear
 *     whole in the live block with edit_req = the panel's req_seq, an unchanged field not again; a
 *     set is put in the field and written back, taken once; a set's line break dropped, its text
 *     cut to max, its caret clamped to the length and moved out of a pair; a set of an older
 *     request ignored; a set being written (odd count, half its text: the runtime stopped inside
 *     ariel_dialog_set_write) not taken, then taken whole at the next poll; Done answers OK with the
 *     field's text; a set made before the launcher's first poll applied at open; Close answers
 *     CANCELED; abort_seq closes with no answer; a text field reads no set block and writes no live
 *     block.
 * 15. the message dialog (kind 3, mode 1; the test plays libSceMsgDialog's side with
 *     ariel_dialog_request_msg and ariel_dialog_answered_button): its UTF-8 bytes kept as given (an
 *     e-acute's two bytes), no keyboard; OK alone: one button, Choose answers 1, Back answers 1 too
 *     (10A); Yes / No: Prev at the first stays, Next then Choose answers 2; OK / Cancel: Back answers
 *     2; Yes / No focusing No: the focus on 2 at open, Choose answers 2; None: no button, Choose and
 *     Back answer nothing, abort_seq closes it with no answer; mode 3 with no type, button type 5 and msg_len 1025
 *     each refused (ans_button 0); a request being written (odd count, the message not yet copied)
 *     opens nothing, then opens whole; the keyboard's Done does nothing over a message.
 * 16. the progress bar (kind 3, mode 2): a bar block written before the first poll applied at open;
 *     a new block's rate and message shown; one of another request ignored; one being written (odd
 *     count, its rate written, its message not: the hook AT_BAR_MID) not taken, then taken whole;
 *     a rate of 150 shown as 100; no button; abort_seq closes it with no answer.
 * 17. the error dialog (kind 4): code and user kept, one OK; Back answers 1.
 * 18. shows: a host made with DLG_SHOWS_KEYBOARD refuses kinds 3 and 4 and still opens a text
 *     field; one made with DLG_SHOWS_ALL (the launcher until it draws kind 5) refuses a save data
 *     dialog.
 * 19. the save data dialog (kind 5; the test plays libSceSaveDataDialog's side with
 *     ariel_dialog_request_save_fields, disp_type 2, and ariel_dialog_answered_save): mode 1 opens a list, no keyboard,
 *     its user kept; the rows are the non-empty names in the order given, the focus on the first;
 *     Prev at the first and Next at the last stay; Choose answers OK, ans_dir the focused name,
 *     ans_button 1; Back answers CANCELED, ans_dir empty; a list of empty names only and an empty
 *     list have no rows (the OK row): Next stays, Choose answers OK with ans_dir empty and
 *     ans_button 1, Back answers CANCELED (a save list's Back is always a cancel); 256
 *     names open (the bound), 257 are refused, as a name with no NUL in its 32 bytes and modes 0 and
 *     2 (ans_button 0, ans_dir empty); a request being written (odd count, the names not yet
 *     copied) opens nothing, then opens whole; abort_seq closes a list with no answer; mode 5 opens
 *     a bar with no rows: a rate written before the first poll applied, a new rate shown, another
 *     request's ignored, 150 shown as 100, Choose and Back answer nothing, abort_seq closes it with
 *     no answer; after every store of an answer the runtime sees nothing or the whole answer, ans_dir
 *     included.
 * 20. the message dialog's type 9 (kind 3, mode 1; sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A,
 *     12A; the test plays the library's side with ariel_dialog_request_msg_labels): the helper writes
 *     both labels on the page; it opens with two buttons, the first focused, the host holding the
 *     title's labels (UTF-8 bytes as given: an e-acute); Back answers 2, Choose on the first 1, on
 *     the second 2; a later type 9 shows its own labels; a type 9 being written opens nothing, then
 *     opens whole; a type 3, a text and a save request each clear the labels on the page, and a type
 *     3 after a type 9 has none in the host; an empty first or second label and a label with no NUL
 *     in its 128 bytes refused; types 5 to 8 and 10 refused with labels too.
 * 21. kind 5's fields of amendments 4 and 5 (the test plays the library with
 *     ariel_dialog_request_save_fields; the caller's record test says a name starting "NO" has none):
 *     the helper writes them on the page; title F's save list (dispType 1, newItem, itemStyle 1,
 *     names "NOSAVE_X", "SAVE0001", "", "SAVE0002") opens with the new item row first and only the
 *     names with a record, the focus on the new item, which answers OK, 1, ans_dir empty; a load list
 *     (no new item row) with focus_pos 6 focuses the named row and answers its name; focus_pos 6
 *     naming no row focuses the first; each refusal of the rules (32: dispType 0 with a field, 4, the
 *     new item on load / delete or 2, focus_pos 1, 5, 6 with no name or no NUL, 0 with a name,
 *     itemStyle 3, a list or bar with a sys_type / button_type / sys_value / focus, mode 3 with
 *     dispType 0 or 4, types 0, 5, 9, 10, 14, the wrong buttons for a type); a bar shows the new
 *     item for a save not yet written, the first name with a record otherwise, no new item on a load
 *     bar; mode 3 types 1, 4, 6, 7, 8 open with one OK (sys_value kept), Back and Next do nothing, OK
 *     answers 1 with ans_dir cleared (it held a stale name); types 2 and 3 open with YES and NO, YES
 *     focused, the first save with a record shown, Back does nothing, NO answers 2, YES 1; F's NODATA
 *     with no name shows no save; abort_seq closes a message; a text, a message, a type 9 and a save
 *     request with no fields each clear the fields on the page, the last one refused (disp_type 0:
 *     no interim since libSceSaveDataDialog's step of amendment 5).
 * 22. a system message (kind 3, mode 3; amendment 6; the test plays the library's side with
 *     ariel_dialog_request_msg_system): type 6 opens with one OK, focused, stays up until it is
 *     chosen and answers 1; a second one opens, Back answers 1; types 1, 4, 5 and 7 refused, and type
 *     6 with a button_type of 1; an ordinary message and a save list after a type 6 find no type on
 *     the page and open.
 *
 * Controls, each must make the run fail: DLG_CTL_NO_RECHECK (case 9), DLG_CTL_ODD_OPENS (case 8),
 * DLG_CTL_ABORT_IGNORED (cases 5, 14), DLG_CTL_ANSWER_FIRST (case 12), DLG_CTL_AUTO_CAP (case 13),
 * and case 14's: DLG_CTL_PANEL_REFUSED, _NO_LIVE, _LIVE_NO_REQ, _TEXT_ONLY, _SET_IGNORED,
 * _SET_ANY_REQ, _SET_NO_CLAMP, _SET_RAW, _SET_NOT_LIVE, _SET_AGAIN, _BLOCKS_ANY_KIND, all h->ctl;
 * cases 15 to 18's: DLG_CTL_SHOWS_ALL (18), _MSG_ANY (15), _FOCUS_FIRST (15), _BACK_ALONE_NONE (15,
 * 17), _BUTTON_PLACE (15), _BAR_RAW (16), _BAR_ANY_REQ (16); case 19's: DLG_CTL_SAVE_EMPTY_ROWS,
 * _SAVE_CUT, _SAVE_NO_NUL, _SAVE_DIR_LATE, _SAVE_ANY_MODE; case 20's: DLG_CTL_LABEL_ANY, _LABEL_STALE,
 * _LABEL_NO_CANCEL, and the test's own TEST_LABELS_KEPT (type 9's labels left on the page after a
 * type 3 request, as if ariel_dialog_request_msg had not cleared them);
 * case 21's (h->ctl2, dlg_host_init2): DLG_CTL2_SAVE_NO_FILTER, _NEW_ROW_LAST, _FOCUS_HEAD,
 * _SAVE_ANY_FIELDS, _SYS_ANY_TYPE, _SYS_BACK, _SYS_DIR_KEPT, _NEW_DIR, _FIELDS_STALE, _PV_ANY, and the
 * test's own TEST_SAVE_FIELDS_KEPT (kind 5's fields written back on the page after a clearing request);
 * case 22's: DLG_CTL2_MSG_SYS_ANY, _MSG_SYS_NO_OK, and the test's own TEST_SYS_TYPE_KEPT (type 6 written
 * back on the page after the next request, as if the helpers had not cleared it);
 * and the test's own TEST_NO_ODD (case 8: at AT_REQ_ODD the hook puts req_seq back to the previous
 * even count, as if ariel_dialog_request had no odd store).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

struct ariel_dialog_page;
static void test_hook(struct ariel_dialog_page *p, int at);
#define ARIEL_DIALOG_HOOK(page, at) test_hook((page), (at))

#include "launcher/dialog_host.h"

static bool verbose;
static int checks, failed, answer_seen;
static const char *first_fail;
static uint64_t t;

static struct ariel_dialog_page *R;     /* the runtime's view */
static struct ariel_dialog_page *L;     /* the launcher's view */
static struct dlg_host h;
static struct osk k;

/* case 12: the answer the launcher is writing (watch_seq 0: none) */
static uint32_t watch_seq, watch_end, watch_len;
static uint16_t watch_text[ARIEL_DIALOG_TEXT_MAX];
/* case 9: a request to write when the launcher has read req_seq */
static const uint16_t *moved_text;
static uint32_t moved_len;
/* cases 15-17: the button answer the launcher is writing (watch_bseq 0: none) */
static uint32_t watch_bseq, watch_bend, watch_button;
/* case 19: the save answer the launcher is writing (watch_sseq 0: none) */
static uint32_t watch_sseq, watch_send, watch_sbutton;
static char watch_sdir[ARIEL_DIALOG_SAVE_NAME];
/* case 16: a poll from inside ariel_dialog_bar_write */
static bool bar_mid_poll, bar_mid_seen;
/* case 8: a poll from inside ariel_dialog_request; the test's control */
static bool mid_poll, mid_seen;
#define TEST_NO_ODD (1u << 31)              /* the test's own control, not dialog_host.h's */
static unsigned test_ctl;
/* case 20: the test's own control (TEST_LABELS_KEPT, in test_ctl2, every h->ctl bit being taken): a
 * type 3 request after a type 9 one finds the old labels on the page, as if ariel_dialog_request_msg
 * had not cleared them (written back before the launcher's poll) */
#define TEST_LABELS_KEPT (1u << 0)
/* case 21: the test's own control (TEST_SAVE_FIELDS_KEPT, in test_ctl2): a message request after a
 * kind 5 request with amendments 4 and 5's fields finds those fields still on the page, as if
 * ariel_dialog_request_msg had not cleared them (written back after the helper) */
#define TEST_SAVE_FIELDS_KEPT (1u << 1)
/* case 22: the test's own control (TEST_SYS_TYPE_KEPT, in test_ctl2): a request after a system message
 * finds its type still on the page */
#define TEST_SYS_TYPE_KEPT (1u << 2)
static unsigned test_ctl2;
/* case 21: dialog_host.h's second set of controls (DLG_CTL2_*), given to dlg_host_init2 */
static unsigned host_ctl2;

static void check(bool ok, const char *what)
{
	checks++;
	if (!ok) {
		failed++;
		if (!first_fail)
			first_fail = what;
		if (verbose)
			printf("FAIL %s\n", what);
	}
}

static enum dlg_event host_poll(void);

static void test_hook(struct ariel_dialog_page *p, int at)
{
	if (at == ARIEL_DIALOG_AT_REQ_READ && moved_text) {
		const uint16_t *text = moved_text;
		moved_text = NULL;
		ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 64, 0, text, moved_len);
	}
	if (at == ARIEL_DIALOG_AT_REQ_ODD && mid_poll && (test_ctl & TEST_NO_ODD))
		__atomic_store_n(&R->req_seq, __atomic_load_n(&R->req_seq, __ATOMIC_RELAXED) - 1u, __ATOMIC_RELAXED);
	if (at == ARIEL_DIALOG_AT_REQ_MID && mid_poll) {
		mid_poll = false;
		mid_seen = true;
		check(__atomic_load_n(&R->req_seq, __ATOMIC_ACQUIRE) & 1u, "8: req_seq odd while the helper writes");
		check(host_poll() == DLG_EV_NONE && !h.up && !k.on, "8: a poll during the helper's write opens nothing");
	}
	if (at == ARIEL_DIALOG_AT_BAR_MID && bar_mid_poll) {
		bar_mid_poll = false;
		bar_mid_seen = true;
		const uint32_t rate = h.bar_rate;
		host_poll();
		check(h.bar_rate == rate, "16: a bar block being written not taken");
	}
	if (at == ARIEL_DIALOG_AT_ANS_STORE && watch_sseq) {
		uint32_t end = 99, button = 99;
		char dir[ARIEL_DIALOG_SAVE_NAME];
		if (ariel_dialog_answered_save(R, watch_sseq, &end, &button, dir)) {
			answer_seen++;
			check(end == watch_send && button == watch_sbutton && !strcmp(dir, watch_sdir),
			      "19: ans_seq seen only with the whole answer, ans_dir included");
		}
	}
	if (at == ARIEL_DIALOG_AT_ANS_STORE && watch_bseq) {
		uint32_t end = 99, button = 99;
		if (ariel_dialog_answered_button(R, watch_bseq, &end, &button)) {
			answer_seen++;
			check(end == watch_bend && button == watch_button, "15: ans_seq seen only with the whole answer");
		}
	}
	if (at == ARIEL_DIALOG_AT_ANS_STORE && watch_seq) {
		uint32_t end = 99, len = 99;
		static uint16_t got[ARIEL_DIALOG_TEXT_MAX];
		if (ariel_dialog_answered(R, watch_seq, &end, got, &len)) {
			answer_seen++;
			check(end == watch_end && len == watch_len && !memcmp(got, watch_text, len * sizeof *got),
			      "12: ans_seq seen only with the whole answer");
		}
	}
	(void)p;
}

static void expect_answer(uint32_t seq, uint32_t end, const uint16_t *text, uint32_t len)
{
	watch_seq = seq;
	watch_end = end;
	watch_len = len;
	if (len)
		memcpy(watch_text, text, len * sizeof *text);
}

static enum dlg_event host_poll(void) { return dlg_host_poll(&h, L, &k); }
static void expect_button(uint32_t seq, uint32_t end, uint32_t button)
{
	watch_seq = 0;
	watch_sseq = 0;
	watch_bseq = seq;
	watch_bend = end;
	watch_button = button;
}
static bool button_is(uint32_t seq, uint32_t end, uint32_t button)
{
	uint32_t e = 99, b = 99;
	return ariel_dialog_answered_button(R, seq, &e, &b) && e == end && b == button;
}
static uint32_t msg_req(uint32_t mode, uint32_t type, const char *m)
{
	return ariel_dialog_request_msg(R, ARIEL_DLG_KIND_MESSAGE, 0x10000001, mode, type, 0, (const uint8_t *)m,
					(uint32_t)strlen(m));
}
static void expect_save(uint32_t seq, uint32_t end, uint32_t button, const char *dir)
{
	watch_seq = 0;
	watch_bseq = 0;
	watch_sseq = seq;
	watch_send = end;
	watch_sbutton = button;
	snprintf(watch_sdir, sizeof watch_sdir, "%s", dir);
}
static bool save_is(uint32_t seq, uint32_t end, uint32_t button, const char *dir)
{
	uint32_t e = 99, b = 99;
	char d[ARIEL_DIALOG_SAVE_NAME];
	return ariel_dialog_answered_save(R, seq, &e, &b, d) && e == end && b == button && !strcmp(d, dir);
}
static bool row_is(unsigned i, const char *name)
{
	uint32_t n = 0;
	const char *got = dlg_host_save_name(&h, i, &n);
	return got && n == strlen(name) && !memcmp(got, name, n);
}
static uint32_t save_req(uint32_t mode, const char (*names)[ARIEL_DIALOG_SAVE_NAME], uint32_t count)
{
	struct ariel_dialog_save_fields f;
	memset(&f, 0, sizeof f);
	f.disp_type = ARIEL_SAVE_DISP_LOAD;     /* cases 19 and 20: a load list or bar, no new item */
	return ariel_dialog_request_save_fields(R, 0x10000003, mode, names, count, &f);
}
/* case 21: a kind 5 request with amendments 4 and 5's fields (user 0x10000003) */
static uint32_t fsave(uint32_t mode, const char (*names)[ARIEL_DIALOG_SAVE_NAME], uint32_t count, uint32_t button_type,
		      uint32_t sys_type, uint32_t disp, uint64_t value, uint32_t new_item, uint32_t focus_pos,
		      uint32_t style, const char *focus_name)
{
	struct ariel_dialog_save_fields f;
	memset(&f, 0, sizeof f);
	f.button_type = button_type;
	f.sys_type = sys_type;
	f.disp_type = disp;
	f.sys_value = value;
	f.new_item = new_item;
	f.focus_pos = focus_pos;
	f.item_style = style;
	if (focus_name)
		memcpy(f.focus_name, focus_name, strnlen(focus_name, ARIEL_DIALOG_SAVE_NAME));
	return ariel_dialog_request_save_fields(R, 0x10000003, mode, names, count, &f);
}
/* case 21: the caller's test of a save's record: a name starting "NO" has none (23A) */
static int has_calls;
static bool test_has(void *ctx, int32_t user, const char *name, uint32_t len)
{
	has_calls++;
	return ctx == (void *)&h && user == 0x10000003 && !(len >= 2 && name[0] == 'N' && name[1] == 'O');
}
/* case 21: whether kind 5's fields on the page are all zero */
static bool page_fields_zero(void)
{
	const unsigned char *b = (const unsigned char *)&R->sys_type;
	for (size_t i = 0; i < offsetof(struct ariel_dialog_page, focus_name) + ARIEL_DIALOG_SAVE_NAME -
				    offsetof(struct ariel_dialog_page, sys_type); i++)
		if (b[i])
			return false;
	return true;
}

/* case 20: a type 9 request (mode 1) with the title's labels */
static uint32_t lab_req(const char *m, const char *l0, const char *l1)
{
	return ariel_dialog_request_msg_labels(R, 0x10000001, ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_LABELS,
					       (const uint8_t *)m, (uint32_t)strlen(m), l0, l1);
}
/* case 20: the label the drawing takes for button i (msg_draw.h msgd_label's rule, without the font) */
static const char *msg_label_of(unsigned i)
{
	if (h.kind == ARIEL_DLG_KIND_MESSAGE && h.mode == ARIEL_MSG_MODE_SYSTEM)
		return "OK";
	if (h.button_type == ARIEL_MSG_BUTTONS_LABELS)
		return dlg_host_label(&h, i);
	if (h.button_type == ARIEL_MSG_BUTTONS_OK_CANCEL)
		return i ? "Cancel" : "OK";
	return "";
}
static bool shows_text(const char *m)
{
	uint32_t n = 0;
	const uint8_t *got = dlg_host_msg_text(&h, &n);
	return n == strlen(m) && !memcmp(got, m, n);
}
static enum osk_event act(enum osk_act a) { t += 50; return osk_act(&k, a, t); }
static void tap(void) { act(OSK_TYPE_PRESS); t += 100; osk_act(&k, OSK_TYPE_RELEASE, t); }
static bool answered(uint32_t seq, uint32_t *end, uint16_t *out, uint32_t *len)
{
	return ariel_dialog_answered(R, seq, end, out, len);
}
static bool same(const uint16_t *a, unsigned na, const uint16_t *b, unsigned nb)
{
	return na == nb && !memcmp(a, b, na * sizeof *a);
}
/* the live block as the runtime reads it (ariel_dialog_edit_read): whole, of req, the text and caret */
static bool live_is(uint32_t req, const uint16_t *text, unsigned n, unsigned caret)
{
	static uint16_t got[ARIEL_DIALOG_TEXT_MAX];
	uint32_t seq = 0, r = 0, len = 0, c = 0;
	return ariel_dialog_edit_read(R, &seq, &r, got, &len, &c) && r == req && same(got, len, text, n) && c == caret;
}

static bool run(unsigned ctl, bool loud)
{
	verbose = loud;
	checks = failed = answer_seen = 0;
	first_fail = NULL;
	watch_seq = 0;
	watch_bseq = 0;
	watch_sseq = 0;
	bar_mid_poll = bar_mid_seen = false;
	moved_text = NULL;
	mid_poll = mid_seen = false;
	test_ctl = ctl & TEST_NO_ODD;
	ctl &= ~(unsigned)TEST_NO_ODD;
	t = 1000;
	memset(&k, 0, sizeof k);

	/* 1. map */
	const int fd = memfd_create("ariel-dialog-test", MFD_CLOEXEC);
	if (fd < 0) {
		perror("memfd_create");
		check(false, "1: memfd");
		return false;
	}
	L = ariel_dialog_page_map(fd);
	R = ariel_dialog_page_map(fd);
	check(L && R && L != R, "1: the memfd mapped twice");
	if (!L || !R)
		return false;
	check(lseek(fd, 0, SEEK_END) == (off_t)sizeof *L, "1: a size-0 memfd sized to the page");
	const int short_fd = memfd_create("ariel-dialog-short", MFD_CLOEXEC);
	check(short_fd >= 0 && !ftruncate(short_fd, 4096) && !ariel_dialog_page_map(short_fd),
	      "1: a memfd shorter than the page refused");
	if (short_fd >= 0)
		close(short_fd);
	check(!ariel_dialog_page_ready(R), "1: not ready before init");
	ariel_dialog_page_init(L);
	check(ariel_dialog_page_ready(R) && R->size == sizeof *R, "1: ready after init, size = sizeof");

	dlg_host_init(&h, DLG_SHOWS_ALL, ctl);
	check(host_poll() == DLG_EV_NONE && !h.up && !k.on, "1: no request, nothing");

	/* 2. open */
	static const uint16_t t1[] = { 'a', 'b', 0x4E2D, 'c' };
	uint32_t s1 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 16, 3, t1, 4);
	check(s1 == 2, "2: the first request is 2");
	check(host_poll() == DLG_EV_OPENED && h.up && h.cur == s1 && k.on, "2: a request opens the keyboard");
	check(same(k.text, k.len, t1, 4) && k.max == 16 && k.caret == 4 && h.enter == 3,
	      "2: the title's text (0x4E2D kept), max, the caret at the end, enter");
	check(host_poll() == DLG_EV_NONE && h.up, "2: seen again, nothing new");

	/* 3. done */
	uint32_t end = 99, len = 99;
	uint16_t out[ARIEL_DIALOG_TEXT_MAX];
	act(OSK_SPACE);
	tap();                                  /* q, the focus at open */
	check(!answered(s1, &end, out, &len), "3: nothing answered before Done");
	check(host_poll() == DLG_EV_NONE, "3: polls while typing, nothing");
	static const uint16_t t1d[] = { 'a', 'b', 0x4E2D, 'c', ' ', 'q' };
	check(same(k.text, k.len, t1d, 6), "3: typed at the caret");
	expect_answer(s1, ARIEL_DLG_END_OK, t1d, 6);
	const enum osk_event e = act(OSK_DONE);
	check(e == OSK_EV_DONE && dlg_host_end(&h, L, &k, e), "3: Done ends the dialog");
	check(!h.up && !k.on, "3: the keyboard ended");
	check(answered(s1, &end, out, &len) && end == ARIEL_DLG_END_OK && same(out, len, t1d, 6),
	      "3: answered OK with the text as typed");
	check(host_poll() == DLG_EV_NONE && !h.up, "3: no reopening after the answer");

	/* 4. close */
	static const uint16_t t2[] = { 'x', 'y', 'z' };
	uint32_t s2 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(s2 == 4 && host_poll() == DLG_EV_OPENED && same(k.text, k.len, t2, 3), "4: opens");
	expect_answer(s2, ARIEL_DLG_END_CANCELED, NULL, 0);
	const enum osk_event e2 = act(OSK_CLOSE);
	check(e2 == OSK_EV_CLOSED && dlg_host_end(&h, L, &k, e2) && !h.up && !k.on, "4: Close ends it");
	check(answered(s2, &end, out, &len) && end == ARIEL_DLG_END_CANCELED && len == 0, "4: answered CANCELED, no text");

	/* 5. abort while up */
	uint32_t s3 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(host_poll() == DLG_EV_OPENED, "5: opens");
	ariel_dialog_abort(R, s3);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !k.on, "5: an abort while up closes the keyboard");
	check(!answered(s3, NULL, NULL, NULL), "5: no answer to an aborted request");
	check(host_poll() == DLG_EV_NONE && !h.up, "5: nothing after");

	/* 6. aborted before the first poll */
	uint32_t s4 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	ariel_dialog_abort(R, s4);
	check(host_poll() == DLG_EV_NONE && !h.up && !k.on && h.seen == s4, "6: an aborted request never opens");
	check(host_poll() == DLG_EV_NONE && !answered(s4, NULL, NULL, NULL), "6: nor later, no answer");

	/* 7. replace */
	static const uint16_t t3[] = { 'o', 'l', 'd' };
	static const uint16_t t4[] = { 'n', 'e', 'w', 0x4E2D };
	uint32_t s5 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t3, 3);
	check(host_poll() == DLG_EV_OPENED && h.cur == s5, "7: the first opens");
	act(OSK_SPACE);
	uint32_t s6 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 12, 1, t4, 4);
	check(host_poll() == DLG_EV_OPENED && h.up && h.cur == s6 && k.on, "7: a second request takes its place");
	check(same(k.text, k.len, t4, 4) && k.max == 12 && k.caret == 4 && h.enter == 1, "7: with its own text and max");
	check(!answered(s5, NULL, NULL, NULL), "7: the first never answered");
	ariel_dialog_abort(R, s5);
	check(host_poll() == DLG_EV_NONE && h.up && k.on, "7: an abort of the first changes nothing");
	expect_answer(s6, ARIEL_DLG_END_OK, t4, 4);
	const enum osk_event e3 = act(OSK_DONE);
	check(dlg_host_end(&h, L, &k, e3) && answered(s6, &end, out, &len) && end == ARIEL_DLG_END_OK &&
	      same(out, len, t4, 4), "7: Done answers the second");

	/* 8. torn: a poll from inside the helper */
	static const uint16_t t5[] = { 'w', 'h', 'o', 'l', 'e', 0x4E2D, '!', '?' };
	mid_poll = true;
	uint32_t s7 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 32, 0, t5, 8);
	check(mid_seen, "8: the poll inside the helper ran");
	check(host_poll() == DLG_EV_OPENED && h.cur == s7 && same(k.text, k.len, t5, 8) && k.max == 32,
	      "8: once whole it opens with the whole text");
	expect_answer(s7, ARIEL_DLG_END_CANCELED, NULL, 0);
	dlg_host_end(&h, L, &k, act(OSK_CLOSE));

	/* 9. moved during the copy */
	static const uint16_t t6[] = { 'f', 'i', 'r', 's', 't', '-', '-', '-' };
	static const uint16_t t7[] = { 's', 'e', 'c', 'o', 'n', 'd', 0x4E2D, '.' };
	uint32_t s8a = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 64, 0, t6, 8);
	moved_text = t7;
	moved_len = 8;
	check(host_poll() == DLG_EV_NONE && !h.up && !k.on, "9: a request moved during the copy dropped, nothing opened");
	const uint32_t s8 = __atomic_load_n(&R->req_seq, __ATOMIC_ACQUIRE);
	check(s8 == s8a + 2u && host_poll() == DLG_EV_OPENED && h.cur == s8 && same(k.text, k.len, t7, 8),
	      "9: the next poll opens the new one whole");
	expect_answer(s8, ARIEL_DLG_END_CANCELED, NULL, 0);
	dlg_host_end(&h, L, &k, act(OSK_CLOSE));

	/* 10. refused */
	static const struct { uint32_t kind, max, len; const char *what; } bad[] = {
		{ 9, 8, 3, "10: an unknown kind refused" },
		{ ARIEL_DLG_KIND_TEXT, 0, 0, "10: max 0 refused" },
		{ ARIEL_DLG_KIND_TEXT, 2049, 3, "10: max 2049 refused" },
		{ ARIEL_DLG_KIND_TEXT, 4, 5, "10: text_len > max refused" },
	};
	static const uint16_t t8[] = { '1', '2', '3', '4', '5' };
	for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		uint32_t s = ariel_dialog_request(R, bad[i].kind, bad[i].max, 0, t8, bad[i].len);
		expect_answer(s, ARIEL_DLG_END_REFUSED, NULL, 0);
		check(host_poll() == DLG_EV_REFUSED && !h.up && !k.on && answered(s, &end, out, &len) &&
		      end == ARIEL_DLG_END_REFUSED && len == 0, bad[i].what);
	}
	uint32_t s9 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(host_poll() == DLG_EV_OPENED, "10: a good one opens");
	uint32_t s10 = ariel_dialog_request(R, 7, 8, 0, t2, 3);
	expect_answer(s10, ARIEL_DLG_END_REFUSED, NULL, 0);
	check(host_poll() == DLG_EV_REFUSED && !h.up && !k.on, "10: a refused request closes the one up");
	check(!answered(s9, NULL, NULL, NULL) && answered(s10, &end, NULL, &len) && end == ARIEL_DLG_END_REFUSED,
	      "10: the one up not answered, the refused one is");

	/* 11. title ended */
	uint32_t s11 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(host_poll() == DLG_EV_OPENED, "11: opens");
	dlg_host_title_ended(&h, &k);
	check(!h.up && !k.on && !answered(s11, NULL, NULL, NULL), "11: the title ended closes it, no answer");

	/* 13. small first */
	uint32_t s12 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, NULL, 0);
	check(host_poll() == DLG_EV_OPENED && h.cur == s12 && k.len == 0 && !k.auto_capital,
	      "13: an empty field opens without the automatic capital");
	tap();                                  /* q, the focus at open */
	static const uint16_t tq[] = { 'q' };
	check(same(k.text, k.len, tq, 1), "13: q typed at the empty start is small");
	expect_answer(s12, ARIEL_DLG_END_CANCELED, NULL, 0);
	dlg_host_end(&h, L, &k, act(OSK_CLOSE));

	/* 14. the IME panel (kind 2) */
	static const uint16_t p1[] = { 'h', 'i' };
	const uint32_t es0 = R->edit_seq;
	const uint32_t q1 = ariel_dialog_request(R, ARIEL_DLG_KIND_PANEL, 8, 2, p1, 2);
	check(host_poll() == DLG_EV_OPENED && h.up && h.cur == q1 && h.kind == ARIEL_DLG_KIND_PANEL && k.on &&
	      same(k.text, k.len, p1, 2) && k.max == 8 && k.caret == 2 && h.enter == 2 && !k.auto_capital,
	      "14: a panel opens the keyboard: its text, max, enter, the caret at the end");
	check(!dlg_host_live(&h, L, &k) && R->edit_seq == es0, "14: nothing written to the live block at open");
	tap();                                  /* q, the focus at open */
	static const uint16_t p1q[] = { 'h', 'i', 'q' };
	check(dlg_host_live(&h, L, &k) && live_is(q1, p1q, 3, 3) && R->edit_seq == es0 + 2u,
	      "14: a typed edit in the live block, whole, edit_req the panel's");
	check(!dlg_host_live(&h, L, &k) && R->edit_seq == es0 + 2u, "14: an unchanged field not written again");
	act(OSK_CURSOR_LEFT);
	check(dlg_host_live(&h, L, &k) && live_is(q1, p1q, 3, 2), "14: a caret move in the live block");
	static const uint16_t hello[] = { 'H', 'e', 'l', 'l', 'o' };
	ariel_dialog_set_write(R, q1, hello, 5, 1);
	check(host_poll() == DLG_EV_NONE && h.up && same(k.text, k.len, hello, 5) && k.caret == 1,
	      "14: the title's set put in the field");
	check(dlg_host_live(&h, L, &k) && live_is(q1, hello, 5, 1), "14: the field the set changed written back");
	act(OSK_CURSOR_RIGHT);
	check(host_poll() == DLG_EV_NONE && k.caret == 2 && dlg_host_live(&h, L, &k) && live_is(q1, hello, 5, 2),
	      "14: a set taken once (the caret moved after it stays)");
	static const uint16_t longt[] = { 'a', '\n', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k' };
	static const uint16_t longc[] = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h' };
	ariel_dialog_set_write(R, q1, longt, 12, 50);
	check(host_poll() == DLG_EV_NONE && same(k.text, k.len, longc, 8) && k.caret == 8,
	      "14: a set's break dropped, cut to max 8, its caret clamped to the length");
	static const uint16_t pair[] = { 'a', 0xD83D, 0xDE00, 'b' };
	ariel_dialog_set_write(R, q1, pair, 4, 2);
	check(host_poll() == DLG_EV_NONE && same(k.text, k.len, pair, 4) && k.caret == 3,
	      "14: a set's caret inside a pair moved after it");
	check(dlg_host_live(&h, L, &k) && live_is(q1, pair, 4, 3), "14: written back, the caret out of the pair");
	static const uint16_t oldt[] = { 'o', 'l', 'd' };
	const uint32_t es1 = R->edit_seq;
	ariel_dialog_set_write(R, q1 - 2u, oldt, 3, 0);
	check(host_poll() == DLG_EV_NONE && same(k.text, k.len, pair, 4) && k.caret == 3 && !dlg_host_live(&h, L, &k) &&
	      R->edit_seq == es1, "14: a set of an older request ignored");
	/* a set being written: the runtime stopped after its odd count and half the text */
	static const uint16_t torn[] = { 't', 'o', 'r', 'n' };
	const uint32_t ss = __atomic_load_n(&R->set_seq, __ATOMIC_RELAXED);
	__atomic_store_n(&R->set_seq, ss + 1u, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
	R->set_req = q1;
	R->set_len = 4;
	R->set_caret = 4;
	memcpy(R->set, torn, 2 * sizeof *torn);
	check(host_poll() == DLG_EV_NONE && same(k.text, k.len, pair, 4) && k.caret == 3 && !dlg_host_live(&h, L, &k),
	      "14: a set being written (odd count) not taken");
	memcpy(R->set, torn, sizeof torn);
	__atomic_store_n(&R->set_seq, ss + 2u, __ATOMIC_RELEASE);
	check(host_poll() == DLG_EV_NONE && same(k.text, k.len, torn, 4) && k.caret == 4 && dlg_host_live(&h, L, &k) &&
	      live_is(q1, torn, 4, 4), "14: once whole, taken at the next poll");
	expect_answer(q1, ARIEL_DLG_END_OK, torn, 4);
	const enum osk_event pe = act(OSK_DONE);
	check(dlg_host_end(&h, L, &k, pe) && !h.up && !k.on && answered(q1, &end, out, &len) && end == ARIEL_DLG_END_OK &&
	      same(out, len, torn, 4) && !dlg_host_live(&h, L, &k), "14: Done answers OK with the field's text");
	/* a set made before the launcher's first poll; Close */
	static const uint16_t early[] = { 'e', 'a', 'r', 'l', 'y' };
	const uint32_t q2 = ariel_dialog_request(R, ARIEL_DLG_KIND_PANEL, 16, 0, p1, 2);
	ariel_dialog_set_write(R, q2, early, 5, 0);
	check(host_poll() == DLG_EV_OPENED && h.cur == q2 && same(k.text, k.len, early, 5) && k.caret == 0,
	      "14: a set made before the panel was taken applied at open");
	expect_answer(q2, ARIEL_DLG_END_CANCELED, NULL, 0);
	const enum osk_event pc = act(OSK_CLOSE);
	check(dlg_host_end(&h, L, &k, pc) && !h.up && answered(q2, &end, out, &len) && end == ARIEL_DLG_END_CANCELED &&
	      len == 0, "14: Close answers CANCELED, no text");
	/* sceImeClose: abort_seq */
	const uint32_t q3 = ariel_dialog_request(R, ARIEL_DLG_KIND_PANEL, 16, 0, p1, 2);
	check(host_poll() == DLG_EV_OPENED && h.cur == q3, "14: a third panel opens");
	ariel_dialog_abort(R, q3);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !k.on && !answered(q3, NULL, NULL, NULL),
	      "14: abort_seq closes the panel, no answer");
	/* a text field: no block read or written */
	const uint32_t s13 = ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	ariel_dialog_set_write(R, s13, early, 5, 0);
	const uint32_t es2 = R->edit_seq;
	check(host_poll() == DLG_EV_OPENED && same(k.text, k.len, t2, 3), "14: a text field ignores the set block");
	act(OSK_SPACE);
	check(!dlg_host_live(&h, L, &k) && R->edit_seq == es2, "14: a text field writes no live block");
	expect_answer(s13, ARIEL_DLG_END_CANCELED, NULL, 0);
	dlg_host_end(&h, L, &k, act(OSK_CLOSE));

	/* 15. the message dialog */
	static const char e_acute[] = "Saved \xc3\xa9.";
	uint32_t m1 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, e_acute);
	check(host_poll() == DLG_EV_OPENED && dlg_host_message(&h) && !dlg_host_keyboard(&h) && !k.on && h.cur == m1,
	      "15: a message opens, no keyboard");
	check(shows_text(e_acute) && h.user == 0x10000001, "15: the message's UTF-8 bytes kept as given");
	check(h.buttons == 1 && h.focus == 0, "15: OK alone: one button, focused");
	check(!dlg_host_end(&h, L, &k, OSK_EV_DONE) && h.up && !button_is(m1, ARIEL_DLG_END_OK, 1),
	      "15: the keyboard's Done does nothing over a message");
	expect_button(m1, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && !h.up && button_is(m1, ARIEL_DLG_END_OK, 1),
	      "15: OK chosen answers button 1");
	uint32_t m2 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, "Back?");
	host_poll();
	expect_button(m2, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_BACK) && !h.up && button_is(m2, ARIEL_DLG_END_OK, 1),
	      "15: Back with OK alone answers OK (10A)");
	uint32_t m3 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_YES_NO, "Yes or no?");
	host_poll();
	check(h.buttons == 2 && h.focus == 0, "15: Yes / No: two buttons, the first focused");
	dlg_host_msg_act(&h, L, DLG_MSG_PREV);
	check(h.focus == 0 && h.up, "15: Prev at the first stays");
	dlg_host_msg_act(&h, L, DLG_MSG_NEXT);
	dlg_host_msg_act(&h, L, DLG_MSG_NEXT);
	check(h.focus == 1 && h.up, "15: Next stops at the last");
	expect_button(m3, ARIEL_DLG_END_OK, 2);
	check(dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && button_is(m3, ARIEL_DLG_END_OK, 2), "15: No chosen answers 2");
	uint32_t m4 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK_CANCEL, "Go on?");
	host_poll();
	expect_button(m4, ARIEL_DLG_END_OK, 2);
	check(h.focus == 0 && dlg_host_msg_act(&h, L, DLG_MSG_BACK) && button_is(m4, ARIEL_DLG_END_OK, 2),
	      "15: OK / Cancel: Back answers Cancel, 2");
	uint32_t m5 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, "Delete?");
	host_poll();
	check(h.buttons == 2 && h.focus == 1, "15: Yes / No focusing No: the second focused at open");
	expect_button(m5, ARIEL_DLG_END_OK, 2);
	check(dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && button_is(m5, ARIEL_DLG_END_OK, 2),
	      "15: No (focused) chosen answers 2");
	uint32_t m6 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_NONE, "Wait.");
	watch_bseq = 0;
	check(host_poll() == DLG_EV_OPENED && h.buttons == 0, "15: None: opened with no button");
	check(!dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && !dlg_host_msg_act(&h, L, DLG_MSG_BACK) && h.up &&
	      !ariel_dialog_answered_button(R, m6, NULL, NULL), "15: None: Choose and Back answer nothing");
	ariel_dialog_abort(R, m6);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !ariel_dialog_answered_button(R, m6, NULL, NULL),
	      "15: None: abort_seq closes it, no answer");
	static const struct { uint32_t mode, type, len; const char *what; } mbad[] = {
		{ ARIEL_MSG_MODE_SYSTEM, 0, 3, "15: mode 3 with no type refused" },
		{ ARIEL_MSG_MODE_USER, 5, 3, "15: button type 5 refused" },
		{ ARIEL_MSG_MODE_USER, 0, ARIEL_DIALOG_MSG_MAX + 1, "15: msg_len 1025 refused" },
	};
	static uint8_t big[ARIEL_DIALOG_MSG_MAX + 1];
	memset(big, 'a', sizeof big);
	for (size_t i = 0; i < sizeof mbad / sizeof mbad[0]; i++) {
		uint32_t q = ariel_dialog_request_msg(R, ARIEL_DLG_KIND_MESSAGE, 1, mbad[i].mode, mbad[i].type, 0, big,
						      mbad[i].len);
		expect_button(q, ARIEL_DLG_END_REFUSED, 0);
		check(host_poll() == DLG_EV_REFUSED && !h.up && button_is(q, ARIEL_DLG_END_REFUSED, 0), mbad[i].what);
	}
	watch_bseq = 0;
	mid_poll = true;
	mid_seen = false;
	uint32_t m7 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, "Whole.");
	check(mid_seen && host_poll() == DLG_EV_OPENED && h.cur == m7 && shows_text("Whole."),
	      "15: a message being written opens nothing, then opens whole");
	expect_button(m7, ARIEL_DLG_END_OK, 1);
	dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE);

	/* 16. the progress bar */
	watch_bseq = 0;
	uint32_t b1 = msg_req(ARIEL_MSG_MODE_PROGRESS, 0, "Copying");
	ariel_dialog_bar_write(R, b1, 10, (const uint8_t *)"Copying", 7);
	check(host_poll() == DLG_EV_OPENED && h.buttons == 0 && h.bar_taken && h.bar_rate == 10 &&
	      shows_text("Copying"), "16: a bar written before the first poll applied at open");
	ariel_dialog_bar_write(R, b1, 50, (const uint8_t *)"Half", 4);
	check(host_poll() == DLG_EV_NONE && h.bar_rate == 50 && shows_text("Half"), "16: a new rate and message shown");
	ariel_dialog_bar_write(R, b1 - 2u, 90, (const uint8_t *)"Old", 3);
	check(host_poll() == DLG_EV_NONE && h.bar_rate == 50 && shows_text("Half"), "16: a bar of another request ignored");
	bar_mid_poll = true;
	ariel_dialog_bar_write(R, b1, 70, (const uint8_t *)"Seventy", 7);
	check(bar_mid_seen && host_poll() == DLG_EV_NONE && h.bar_rate == 70 && shows_text("Seventy"),
	      "16: the bar taken whole after its write");
	ariel_dialog_bar_write(R, b1, 150, (const uint8_t *)"Over", 4);
	host_poll();
	check(h.bar_rate == 100, "16: a rate of 150 shown as 100");
	check(!dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && !dlg_host_msg_act(&h, L, DLG_MSG_BACK) && h.up,
	      "16: no button");
	ariel_dialog_abort(R, b1);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !ariel_dialog_answered_button(R, b1, NULL, NULL),
	      "16: abort_seq closes the bar, no answer");

	/* 17. the error dialog */
	uint32_t e1 = ariel_dialog_request_msg(R, ARIEL_DLG_KIND_ERROR, 0x10000002, 0, 0, 0x80ED0003u, NULL, 0);
	check(host_poll() == DLG_EV_OPENED && dlg_host_message(&h) && h.code == 0x80ED0003u && h.user == 0x10000002 &&
	      h.buttons == 1, "17: the error dialog: its code and user, one OK");
	expect_button(e1, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_BACK) && button_is(e1, ARIEL_DLG_END_OK, 1), "17: Back answers OK, 1");

	/* 20. type 9, the title's own labels (amendment 3, 11A, 12A) */
	static const char retry[] = "R\xc3\xa9" "essayer", quit[] = "Quit to title";
	uint32_t l1 = lab_req("Lost connection.", retry, quit);
	check(R->btn_label[0][sizeof retry - 1] == 0 && !strcmp(R->btn_label[0], retry) && !strcmp(R->btn_label[1], quit),
	      "20: the helper writes both labels on the page, NUL-terminated");
	check(host_poll() == DLG_EV_OPENED && dlg_host_message(&h) && h.cur == l1 && shows_text("Lost connection."),
	      "20: type 9 with two labels opens");
	check(h.buttons == 2 && h.focus == 0 && h.cancel == 1, "20: two buttons, the first focused, Back the second");
	check(!strcmp(dlg_host_label(&h, 0), retry) && !strcmp(dlg_host_label(&h, 1), quit) && !*dlg_host_label(&h, 2),
	      "20: the host shows the title's labels, UTF-8 bytes as given");
	expect_button(l1, ARIEL_DLG_END_OK, 2);
	check(dlg_host_msg_act(&h, L, DLG_MSG_BACK) && !h.up && button_is(l1, ARIEL_DLG_END_OK, 2),
	      "20: Back answers the second button, 2 (12A)");
	uint32_t l2 = lab_req("Again?", retry, quit);
	host_poll();
	expect_button(l2, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && button_is(l2, ARIEL_DLG_END_OK, 1), "20: Choose on the first answers 1");
	uint32_t l3 = lab_req("And again?", "Yes, retry", "No, stop");
	host_poll();
	check(!strcmp(dlg_host_label(&h, 0), "Yes, retry") && !strcmp(dlg_host_label(&h, 1), "No, stop"),
	      "20: a later type 9 shows its own labels, not the earlier ones");
	dlg_host_msg_act(&h, L, DLG_MSG_NEXT);
	expect_button(l3, ARIEL_DLG_END_OK, 2);
	check(h.focus == 1 && dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && button_is(l3, ARIEL_DLG_END_OK, 2),
	      "20: Choose on the second answers 2");
	watch_bseq = 0;
	mid_poll = true;
	mid_seen = false;
	uint32_t l4 = lab_req("Whole.", "First", "Second");
	check(mid_seen && host_poll() == DLG_EV_OPENED && h.cur == l4 && !strcmp(dlg_host_label(&h, 1), "Second"),
	      "20: a type 9 being written opens nothing, then opens whole");
	uint32_t l5 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK_CANCEL, "Plain.");
	if (test_ctl2 & TEST_LABELS_KEPT) {     /* the control: l4's labels left on the page */
		strcpy(R->btn_label[0], "First");
		strcpy(R->btn_label[1], "Second");
	}
	check(!R->btn_label[0][0] && !R->btn_label[1][0], "20: a type 3 request clears the labels on the page");
	check(host_poll() == DLG_EV_OPENED && h.cur == l5 && !h.btn_label[0][0] && !h.btn_label[1][0] &&
	      !strcmp(msg_label_of(0), "OK") && !strcmp(msg_label_of(1), "Cancel"),
	      "20: a type 3 after a type 9 has no labels (cleared)");
	expect_button(l5, ARIEL_DLG_END_OK, 2);
	dlg_host_msg_act(&h, L, DLG_MSG_BACK);
	lab_req("Kept?", "One", "Two");
	host_poll();
	expect_button(0, 0, 0);
	watch_bseq = 0;
	ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(!R->btn_label[0][0] && !R->btn_label[1][0], "20: a text request clears the labels on the page");
	host_poll();
	dlg_host_title_ended(&h, &k);
	lab_req("Kept?", "One", "Two");
	save_req(ARIEL_SAVE_MODE_PROGRESS, NULL, 0);
	check(!R->btn_label[0][0] && !R->btn_label[1][0], "20: a save request clears the labels on the page");
	static const struct { const char *l0, *l1; bool nul; const char *what; } lbad[] = {
		{ "", "Quit", true, "20: an empty first label refused" },
		{ "Retry", NULL, true, "20: an empty second label refused" },
		{ "Retry", "Quit", false, "20: a label with no NUL in its 128 bytes refused" },
	};
	for (size_t i = 0; i < sizeof lbad / sizeof lbad[0]; i++) {
		uint32_t q = lab_req("Bad.", lbad[i].l0, lbad[i].l1);
		if (!lbad[i].nul)
			memset(R->btn_label[1], 'x', ARIEL_DIALOG_LABEL_MAX);  /* before the launcher's poll */
		expect_button(q, ARIEL_DLG_END_REFUSED, 0);
		check(host_poll() == DLG_EV_REFUSED && !h.up && button_is(q, ARIEL_DLG_END_REFUSED, 0), lbad[i].what);
	}
	static const struct { uint32_t type; const char *what; } others[] = {
		{ 5, "20: button type 5 with labels refused" }, { 6, "20: button type 6 with labels refused" },
		{ 7, "20: button type 7 with labels refused" }, { 8, "20: button type 8 with labels refused" },
		{ 10, "20: button type 10 with labels refused" },
	};
	for (size_t i = 0; i < sizeof others / sizeof others[0]; i++) {
		uint32_t q = ariel_dialog_request_msg_labels(R, 1, ARIEL_MSG_MODE_USER, others[i].type, (const uint8_t *)"x",
							     1, "Retry", "Quit");
		expect_button(q, ARIEL_DLG_END_REFUSED, 0);
		check(host_poll() == DLG_EV_REFUSED && !h.up && button_is(q, ARIEL_DLG_END_REFUSED, 0), others[i].what);
	}

	/* 18. shows */
	watch_bseq = 0;
	dlg_host_init(&h, DLG_SHOWS_KEYBOARD, ctl);
	uint32_t n1 = msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, "Not yet.");
	check(host_poll() == DLG_EV_REFUSED && !h.up && button_is(n1, ARIEL_DLG_END_REFUSED, 0),
	      "18: a keyboard-only host refuses a message");
	uint32_t n2 = ariel_dialog_request_msg(R, ARIEL_DLG_KIND_ERROR, 1, 0, 0, 1, NULL, 0);
	check(host_poll() == DLG_EV_REFUSED && button_is(n2, ARIEL_DLG_END_REFUSED, 0),
	      "18: a keyboard-only host refuses an error dialog");
	ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, t2, 3);
	check(host_poll() == DLG_EV_OPENED && dlg_host_keyboard(&h) && k.on, "18: it still opens a text field");
	dlg_host_title_ended(&h, &k);
	static const char sv[4][ARIEL_DIALOG_SAVE_NAME] = { "SAVE0001", "", "SAVE0003", "SAVE0004" };
	dlg_host_init(&h, DLG_SHOWS_ALL, ctl);
	const uint32_t n3 = save_req(ARIEL_SAVE_MODE_LIST, sv, 4);
	expect_save(n3, ARIEL_DLG_END_REFUSED, 0, "");
	check(host_poll() == DLG_EV_REFUSED && !h.up && save_is(n3, ARIEL_DLG_END_REFUSED, 0, ""),
	      "18: DLG_SHOWS_ALL (kinds 1 to 4) refuses a save data dialog");

	/* 19. the save data dialog */
	dlg_host_init(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, ctl);
	const uint32_t v1 = save_req(ARIEL_SAVE_MODE_LIST, sv, 4);
	check(host_poll() == DLG_EV_OPENED && dlg_host_save(&h) && !dlg_host_message(&h) && !dlg_host_keyboard(&h) &&
	      !k.on && h.cur == v1 && h.user == 0x10000003 && h.mode == ARIEL_SAVE_MODE_LIST,
	      "19: a save list opens, no keyboard, its user and mode kept");
	uint32_t rn = 0;
	check(h.save_rows == 3 && row_is(0, "SAVE0001") && row_is(1, "SAVE0003") && row_is(2, "SAVE0004") &&
	      !dlg_host_save_name(&h, 3, &rn), "19: the rows are the non-empty names in the order given");
	check(h.save_focus == 0, "19: the focus on the first row");
	check(!dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && h.up, "19: the message buttons' action does nothing on a list");
	check(!dlg_host_save_act(&h, L, DLG_MSG_PREV) && h.save_focus == 0 && h.up, "19: Prev at the first stays");
	for (int i = 0; i < 4; i++)
		dlg_host_save_act(&h, L, DLG_MSG_NEXT);
	check(h.save_focus == 2 && h.up, "19: Next stops at the last");
	dlg_host_save_act(&h, L, DLG_MSG_PREV);
	expect_save(v1, ARIEL_DLG_END_OK, 1, "SAVE0003");
	check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && !h.up && save_is(v1, ARIEL_DLG_END_OK, 1, "SAVE0003"),
	      "19: Choose answers OK, ans_dir the focused name, ans_button 1");
	const uint32_t v2 = save_req(ARIEL_SAVE_MODE_LIST, sv, 4);
	check(host_poll() == DLG_EV_OPENED && h.cur == v2, "19: a second list opens");
	expect_save(v2, ARIEL_DLG_END_CANCELED, 0, "");
	check(dlg_host_save_act(&h, L, DLG_MSG_BACK) && !h.up && save_is(v2, ARIEL_DLG_END_CANCELED, 0, ""),
	      "19: Back answers CANCELED, ans_dir empty");
	static const char se[2][ARIEL_DIALOG_SAVE_NAME] = { "", "" };
	const uint32_t v3 = save_req(ARIEL_SAVE_MODE_LIST, se, 2);
	check(host_poll() == DLG_EV_OPENED && dlg_host_save(&h) && h.save_rows == 0 && !dlg_host_save_name(&h, 0, &rn),
	      "19: empty names only: no rows (the OK row)");
	dlg_host_save_act(&h, L, DLG_MSG_NEXT);
	check(h.save_focus == 0 && h.up, "19: Next on the OK row stays");
	expect_save(v3, ARIEL_DLG_END_OK, 1, "");
	check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && !h.up && save_is(v3, ARIEL_DLG_END_OK, 1, ""),
	      "19: the OK row chosen answers OK, ans_dir empty");
	const uint32_t v4 = save_req(ARIEL_SAVE_MODE_LIST, NULL, 0);
	check(host_poll() == DLG_EV_OPENED && h.save_rows == 0, "19: an empty list opens with the OK row");
	expect_save(v4, ARIEL_DLG_END_CANCELED, 0, "");
	check(dlg_host_save_act(&h, L, DLG_MSG_BACK) && !h.up && save_is(v4, ARIEL_DLG_END_CANCELED, 0, ""),
	      "19: Back on the empty list answers CANCELED, ans_dir empty");
	static char many[ARIEL_DIALOG_SAVES_MAX + 1][ARIEL_DIALOG_SAVE_NAME];
	for (unsigned i = 0; i < ARIEL_DIALOG_SAVES_MAX + 1; i++)
		snprintf(many[i], sizeof many[i], "S%03u", i);
	const char (*cmany)[ARIEL_DIALOG_SAVE_NAME] = (const char (*)[ARIEL_DIALOG_SAVE_NAME])many;
	const uint32_t v5 = save_req(ARIEL_SAVE_MODE_LIST, cmany, ARIEL_DIALOG_SAVES_MAX);
	check(host_poll() == DLG_EV_OPENED && h.cur == v5 && h.save_rows == ARIEL_DIALOG_SAVES_MAX && row_is(255, "S255"),
	      "19: 256 names (the bound) open, the last one a row");
	static char nonul[2][ARIEL_DIALOG_SAVE_NAME];
	memcpy(nonul[0], "SAVE0001", 9);
	memset(nonul[1], 'x', sizeof nonul[1]);
	static const struct { uint32_t mode, count; int names; const char *what; } sbad[] = {
		{ ARIEL_SAVE_MODE_LIST, ARIEL_DIALOG_SAVES_MAX + 1, 0, "19: 257 names refused, not cut" },
		{ ARIEL_SAVE_MODE_LIST, 2, 1, "19: a name with no NUL in its 32 bytes refused" },
		{ 2, 1, 0, "19: mode 2 refused" },
		{ 0, 1, 0, "19: mode 0 refused" },
	};
	for (size_t i = 0; i < sizeof sbad / sizeof sbad[0]; i++) {
		const uint32_t q = save_req(sbad[i].mode,
					    sbad[i].names ? (const char (*)[ARIEL_DIALOG_SAVE_NAME])nonul : cmany,
					    sbad[i].count);
		expect_save(q, ARIEL_DLG_END_REFUSED, 0, "");
		check(host_poll() == DLG_EV_REFUSED && !h.up && save_is(q, ARIEL_DLG_END_REFUSED, 0, ""), sbad[i].what);
	}
	watch_sseq = 0;
	mid_poll = true;
	mid_seen = false;
	const uint32_t v6 = save_req(ARIEL_SAVE_MODE_LIST, sv, 4);
	check(mid_seen && host_poll() == DLG_EV_OPENED && h.cur == v6 && h.save_rows == 3 && row_is(2, "SAVE0004"),
	      "19: a list being written opens nothing, then opens whole");
	ariel_dialog_abort(R, v6);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !ariel_dialog_answered_save(R, v6, NULL, NULL, NULL),
	      "19: abort_seq closes a list, no answer");
	const uint32_t v7 = save_req(ARIEL_SAVE_MODE_PROGRESS, sv, 1);
	ariel_dialog_bar_write(R, v7, 20, NULL, 0);
	check(host_poll() == DLG_EV_OPENED && dlg_host_save(&h) && h.save_rows == 0 && h.bar_taken && h.bar_rate == 20,
	      "19: mode 5 opens a bar, a rate written before the first poll applied");
	ariel_dialog_bar_write(R, v7, 60, NULL, 0);
	check(host_poll() == DLG_EV_NONE && h.bar_rate == 60, "19: mode 5: a new rate shown");
	ariel_dialog_bar_write(R, v7 - 2u, 90, NULL, 0);
	check(host_poll() == DLG_EV_NONE && h.bar_rate == 60, "19: mode 5: a rate of another request ignored");
	ariel_dialog_bar_write(R, v7, 150, NULL, 0);
	check(host_poll() == DLG_EV_NONE && h.bar_rate == 100, "19: mode 5: a rate of 150 shown as 100");
	check(!dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && !dlg_host_save_act(&h, L, DLG_MSG_BACK) && h.up &&
	      !ariel_dialog_answered_save(R, v7, NULL, NULL, NULL), "19: mode 5: Choose and Back answer nothing");
	ariel_dialog_abort(R, v7);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !ariel_dialog_answered_save(R, v7, NULL, NULL, NULL),
	      "19: mode 5: abort_seq closes it, no answer");

	/* 21. kind 5, amendments 4 and 5 */
	watch_seq = watch_bseq = watch_sseq = 0;
	dlg_host_init2(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, ctl, host_ctl2);
	dlg_host_save_has(&h, test_has, &h);
	static const char fl[4][ARIEL_DIALOG_SAVE_NAME] = { "NOSAVE_X", "SAVE0001", "", "SAVE0002" };
	const uint32_t f1 = fsave(ARIEL_SAVE_MODE_LIST, fl, 4, 0, 0, ARIEL_SAVE_DISP_SAVE, 0, 1, 0, 1, NULL);
	check(R->disp_type == 1 && R->new_item == 1 && R->item_style == 1 && R->focus_pos == 0 && R->sys_type == 0 &&
	      R->button_type == 0 && R->save_count == 4, "21: the helper writes kind 5's fields on the page");
	has_calls = 0;
	check(host_poll() == DLG_EV_OPENED && dlg_host_save(&h) && h.cur == f1 && h.disp_type == 1 && h.new_item == 1 &&
	      h.item_style == 1 && h.focus_pos == 0, "21: F's save list opens, its fields kept");
	uint32_t fn = 0;
	check(h.save_rows == 3 && dlg_host_save_is_new(&h, 0) && !dlg_host_save_name(&h, 0, &fn) && row_is(1, "SAVE0001") &&
	      row_is(2, "SAVE0002") && h.save_new_row && has_calls > 0,
	      "21: the new item row first, then only the names with a record (NOSAVE_X and the empty name not rows)");
	check(h.save_focus == 0, "21: focus_pos 0: the focus on the first row, the new item");
	expect_save(f1, ARIEL_DLG_END_OK, 1, "");
	check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && !h.up && save_is(f1, ARIEL_DLG_END_OK, 1, ""),
	      "21: the new item chosen answers OK, ans_button 1, ans_dir empty");
	watch_sseq = 0;
	const uint32_t f2 = fsave(ARIEL_SAVE_MODE_LIST, fl, 4, 0, 0, ARIEL_SAVE_DISP_LOAD, 0, 0, 6, 1, "SAVE0002");
	check(host_poll() == DLG_EV_OPENED && h.cur == f2 && h.disp_type == 2 && h.save_rows == 2 && !h.save_new_row &&
	      row_is(0, "SAVE0001") && row_is(1, "SAVE0002"), "21: a load list: no new item row, a later request's fields taken");
	check(h.save_focus == 1, "21: focus_pos 6: the focus on the row named focus_name");
	expect_save(f2, ARIEL_DLG_END_OK, 1, "SAVE0002");
	check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && save_is(f2, ARIEL_DLG_END_OK, 1, "SAVE0002"),
	      "21: Choose on it answers its name");
	watch_sseq = 0;
	const uint32_t f3 = fsave(ARIEL_SAVE_MODE_LIST, fl, 4, 0, 0, ARIEL_SAVE_DISP_DELETE, 0, 0, 6, 2, "NOSAVE_X");
	check(host_poll() == DLG_EV_OPENED && h.cur == f3 && h.save_focus == 0 && h.item_style == 2,
	      "21: focus_pos 6 naming no row: the focus on the first row");
	dlg_host_save_act(&h, L, DLG_MSG_BACK);
	/* the refusals of modes 1 and 5 */
	static char nonul1[ARIEL_DIALOG_SAVE_NAME + 1];
	memset(nonul1, 'x', ARIEL_DIALOG_SAVE_NAME);
	static const struct { uint32_t mode, bt, sys, disp; uint64_t value; uint32_t ni, fp, st; int name; const char *what; } fbad[] = {
		{ 1, 0, 0, 0, 0, 0, 0, 0, 0, "21: disp_type 0 refused (no interim since libSceSaveDataDialog's step)" },
		{ 5, 0, 0, 0, 0, 0, 0, 0, 0, "21: mode 5: disp_type 0 refused" },
		{ 1, 0, 0, 0, 0, 1, 0, 0, 0, "21: disp_type 0 with new_item refused" },
		{ 1, 0, 0, 4, 0, 0, 0, 0, 0, "21: disp_type 4 refused" },
		{ 5, 0, 0, 4, 0, 0, 0, 0, 0, "21: mode 5: disp_type 4 refused" },
		{ 1, 0, 0, 2, 0, 1, 0, 0, 0, "21: new_item on a load list refused" },
		{ 1, 0, 0, 3, 0, 1, 0, 0, 0, "21: new_item on a delete list refused" },
		{ 1, 0, 0, 1, 0, 2, 0, 0, 0, "21: new_item 2 refused" },
		{ 1, 0, 0, 1, 0, 0, 1, 0, 0, "21: focus_pos 1 refused" },
		{ 1, 0, 0, 1, 0, 0, 5, 0, 0, "21: focus_pos 5 refused" },
		{ 1, 0, 0, 1, 0, 0, 6, 0, 0, "21: focus_pos 6 with no name refused" },
		{ 1, 0, 0, 1, 0, 0, 6, 0, 2, "21: focus_pos 6 with a name with no NUL refused" },
		{ 1, 0, 0, 1, 0, 0, 0, 0, 1, "21: focus_pos 0 with a name refused" },
		{ 1, 0, 0, 1, 0, 0, 0, 3, 0, "21: item_style 3 refused" },
		{ 1, 0, 2, 1, 0, 0, 0, 0, 0, "21: a list with a sys_type refused" },
		{ 1, 1, 0, 1, 0, 0, 0, 0, 0, "21: a list with a button_type refused" },
		{ 1, 0, 0, 1, 7, 0, 0, 0, 0, "21: a list with a sys_value refused" },
		{ 5, 0, 0, 1, 0, 0, 6, 0, 1, "21: mode 5 with a focus refused" },
		{ 5, 0, 1, 1, 0, 0, 0, 0, 0, "21: mode 5 with a sys_type refused" },
		{ 5, 0, 0, 1, 0, 0, 0, 3, 0, "21: mode 5: item_style 3 refused" },
		{ 3, 0, 1, 0, 0, 0, 0, 0, 0, "21: mode 3 with disp_type 0 refused" },
		{ 3, 0, 1, 4, 0, 0, 0, 0, 0, "21: mode 3 with disp_type 4 refused" },
		{ 3, 0, 0, 1, 0, 0, 0, 0, 0, "21: mode 3 type 0 refused" },
		{ 3, 0, 5, 1, 0, 0, 0, 0, 0, "21: mode 3 type 5 refused" },
		{ 3, 0, 9, 1, 0, 0, 0, 0, 0, "21: mode 3 type 9 refused" },
		{ 3, 0, 10, 1, 0, 0, 0, 0, 0, "21: mode 3 type 10 refused" },
		{ 3, 0, 14, 1, 0, 0, 0, 0, 0, "21: mode 3 type 14 refused" },
		{ 3, 1, 1, 1, 0, 0, 0, 0, 0, "21: mode 3 type 1 with YES / NO refused" },
		{ 3, 0, 2, 1, 0, 0, 0, 0, 0, "21: mode 3 type 2 with OK refused" },
		{ 3, 0, 3, 1, 0, 0, 0, 0, 0, "21: mode 3 type 3 with OK refused" },
		{ 3, 3, 2, 1, 0, 0, 0, 0, 0, "21: mode 3 type 2 with OK / Cancel refused" },
		{ 3, 0, 1, 1, 0, 0, 6, 0, 1, "21: mode 3 with a focus refused" },
		{ 3, 0, 1, 1, 0, 0, 0, 3, 0, "21: mode 3: item_style 3 refused" },
		{ 3, 0, 1, 1, 0, 2, 0, 0, 0, "21: mode 3: new_item 2 refused" },
	};
	for (size_t i = 0; i < sizeof fbad / sizeof fbad[0]; i++) {
		const uint32_t q = fsave(fbad[i].mode, fl, 4, fbad[i].bt, fbad[i].sys, fbad[i].disp, fbad[i].value, fbad[i].ni,
					 fbad[i].fp, fbad[i].st, fbad[i].name == 1 ? "SAVE0001" : NULL);
		if (fbad[i].name == 2)
			memset(R->focus_name, 'x', ARIEL_DIALOG_SAVE_NAME);     /* no NUL (the helper keeps one) */
		check(host_poll() == DLG_EV_REFUSED && !h.up && save_is(q, ARIEL_DLG_END_REFUSED, 0, ""), fbad[i].what);
	}
	/* mode 5: the save shown */
	const uint32_t f4 = fsave(ARIEL_SAVE_MODE_PROGRESS, NULL, 0, 0, 0, ARIEL_SAVE_DISP_SAVE, 0, 1, 0, 1, NULL);
	uint32_t pl = 0;
	check(host_poll() == DLG_EV_OPENED && h.cur == f4 && !dlg_host_save_pv(&h, &pl) && h.save_pv_new &&
	      h.disp_type == 1, "21: F's bar of a save not yet written: no save, the new item shown");
	const uint32_t f5 = fsave(ARIEL_SAVE_MODE_PROGRESS, fl, 4, 0, 0, ARIEL_SAVE_DISP_SAVE, 0, 1, 0, 1, NULL);
	const char *pv = NULL;
	check(host_poll() == DLG_EV_OPENED && h.cur == f5 && (pv = dlg_host_save_pv(&h, &pl)) && pl == 8 &&
	      !memcmp(pv, "SAVE0001", 8) && !h.save_pv_new, "21: a bar shows the first name with a record (not NOSAVE_X)");
	const uint32_t f6 = fsave(ARIEL_SAVE_MODE_PROGRESS, NULL, 0, 0, 0, ARIEL_SAVE_DISP_LOAD, 0, 1, 0, 1, NULL);
	check(host_poll() == DLG_EV_OPENED && h.cur == f6 && !dlg_host_save_pv(&h, &pl) && !h.save_pv_new,
	      "21: a load bar with new_item: accepted, the new item not shown (S: SAVE only)");
	check(!dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && h.up, "21: mode 5: no answer");
	ariel_dialog_abort(R, f6);
	host_poll();
	/* mode 3: one OK */
	static const uint32_t one_ok[] = { 1, 4, 6, 7, 8 };
	for (size_t i = 0; i < sizeof one_ok / sizeof one_ok[0]; i++) {
		memcpy(L->ans_dir, "STALE", 6);                         /* a list's earlier answer */
		const uint32_t q = fsave(ARIEL_SAVE_MODE_SYSMSG, fl, 4, ARIEL_MSG_BUTTONS_OK, one_ok[i], 2, 1234, 1, 0, 1,
					 NULL);
		static const char *const w1[] = { "21: mode 3 type 1 opens with one OK, sys_value kept, no rows",
						  "21: mode 3 type 4 opens with one OK, sys_value kept, no rows",
						  "21: mode 3 type 6 opens with one OK, sys_value kept, no rows",
						  "21: mode 3 type 7 opens with one OK, sys_value kept, no rows",
						  "21: mode 3 type 8 opens with one OK, sys_value kept, no rows" };
		const char *w = w1[i];
		check(host_poll() == DLG_EV_OPENED && h.cur == q && h.mode == 3 && h.sys_type == one_ok[i] &&
		      h.sys_value == 1234 && h.buttons == 1 && h.focus == 0 && h.save_rows == 0, w);
		check(!dlg_host_save_act(&h, L, DLG_MSG_BACK) && h.up && !ariel_dialog_answered_save(R, q, NULL, NULL, NULL),
		      "21: mode 3: Back does nothing (15A)");
		check(!dlg_host_save_act(&h, L, DLG_MSG_NEXT) && h.focus == 0, "21: mode 3: Next on one OK stays");
		expect_save(q, ARIEL_DLG_END_OK, 1, "");
		check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && !h.up && save_is(q, ARIEL_DLG_END_OK, 1, ""),
		      "21: mode 3: OK answers OK, ans_button 1, ans_dir empty");
		watch_sseq = 0;
	}
	/* mode 3: YES / NO */
	static const uint32_t yes_no[] = { 2, 3 };
	for (size_t i = 0; i < 2; i++) {
		memcpy(L->ans_dir, "STALE", 6);
		const uint32_t q = fsave(ARIEL_SAVE_MODE_SYSMSG, fl, 4, ARIEL_MSG_BUTTONS_YES_NO, yes_no[i], 1, 0, 0, 0, 1,
					 NULL);
		check(host_poll() == DLG_EV_OPENED && h.cur == q && h.buttons == 2 && h.focus == 0,
		      "21: mode 3 types 2 and 3 open with YES and NO, YES focused");
		const char *pvn = dlg_host_save_pv(&h, &pl);
		check(pvn && pl == 8 && !memcmp(pvn, "SAVE0001", 8), "21: mode 3 shows the first name with a record");
		check(!dlg_host_save_act(&h, L, DLG_MSG_BACK) && h.up, "21: mode 3 YES / NO: Back does nothing (15A)");
		dlg_host_save_act(&h, L, DLG_MSG_NEXT);
		dlg_host_save_act(&h, L, DLG_MSG_NEXT);
		check(h.focus == 1 && h.up, "21: mode 3: Next moves to NO and stops there");
		expect_save(q, ARIEL_DLG_END_OK, 2, "");
		check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && save_is(q, ARIEL_DLG_END_OK, 2, ""),
		      "21: mode 3: NO answers OK, ans_button 2 (14A)");
		watch_sseq = 0;
		const uint32_t y = fsave(ARIEL_SAVE_MODE_SYSMSG, fl, 4, ARIEL_MSG_BUTTONS_YES_NO, yes_no[i], 1, 0, 0, 0, 1,
					 NULL);
		host_poll();
		dlg_host_save_act(&h, L, DLG_MSG_NEXT);
		dlg_host_save_act(&h, L, DLG_MSG_PREV);
		check(dlg_host_save_act(&h, L, DLG_MSG_CHOOSE) && save_is(y, ARIEL_DLG_END_OK, 1, ""),
		      "21: mode 3: YES answers OK, ans_button 1 (14A)");
	}
	const uint32_t f7 = fsave(ARIEL_SAVE_MODE_SYSMSG, NULL, 0, ARIEL_MSG_BUTTONS_OK, 1, 2, 0, 0, 0, 1, NULL);
	check(host_poll() == DLG_EV_OPENED && h.cur == f7 && !dlg_host_save_pv(&h, &pl) && !h.save_pv_new,
	      "21: F's NODATA (no name, no new item): no save shown");
	ariel_dialog_abort(R, f7);
	check(host_poll() == DLG_EV_CLOSED && !h.up && !ariel_dialog_answered_save(R, f7, NULL, NULL, NULL),
	      "21: abort_seq closes a mode 3 message, no answer");
	/* the other requests clear kind 5's fields on the page */
	static const char *const clearers[] = { "21: a text request clears kind 5's fields on the page",
						"21: a message request clears kind 5's fields on the page",
						"21: a type 9 request clears kind 5's fields on the page",
						"21: a save request with no fields (f NULL) clears kind 5's fields on the page" };
	for (unsigned i = 0; i < 4; i++) {
		fsave(ARIEL_SAVE_MODE_LIST, fl, 4, 0, 0, ARIEL_SAVE_DISP_LOAD, 9, 1, 6, 2, "SAVE0002");
		struct ariel_dialog_page keep;
		memcpy(&keep, R, sizeof keep);
		static const uint16_t tx[1] = { 'a' };
		if (i == 0)
			ariel_dialog_request(R, ARIEL_DLG_KIND_TEXT, 8, 0, tx, 1);
		else if (i == 1)
			msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, "m");
		else if (i == 2)
			lab_req("m", "A", "B");
		else
			ariel_dialog_request_save_fields(R, 0x10000003, ARIEL_SAVE_MODE_LIST, fl, 4, NULL);
		if (test_ctl2 & TEST_SAVE_FIELDS_KEPT)
			memcpy(&R->sys_type, &keep.sys_type,
			       offsetof(struct ariel_dialog_page, focus_name) + ARIEL_DIALOG_SAVE_NAME -
				       offsetof(struct ariel_dialog_page, sys_type));
		check(page_fields_zero(), clearers[i]);
		const enum dlg_event ev = host_poll();
		if (i == 3)
			check(ev == DLG_EV_REFUSED && !h.up && save_is(R->req_seq, ARIEL_DLG_END_REFUSED, 0, ""),
			      "21: that request (disp_type 0) refused: no interim since libSceSaveDataDialog's step");
	}

	/* 22. a system message (amendment 6) */
	watch_sseq = 0;
	watch_bseq = 0;
	dlg_host_init2(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, ctl, host_ctl2);
	const uint32_t y1 = ariel_dialog_request_msg_system(R, 0x10000001, 6);
	check(host_poll() == DLG_EV_OPENED && dlg_host_message(&h) && !k.on && h.cur == y1 && h.mode == 3 &&
	      h.sys_type == 6 && h.user == 0x10000001 && h.msg_len == 0, "22: type 6 opens, its type and user kept");
	check(h.buttons == 1 && h.focus == 0 && h.cancel == 0 && !strcmp(msg_label_of(0), "OK"),
	      "22: one OK, focused, Back's too");
	check(host_poll() == DLG_EV_NONE && h.up && !ariel_dialog_answered_button(R, y1, NULL, NULL),
	      "22: up, with no answer, until OK");
	expect_button(y1, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_CHOOSE) && !h.up && button_is(y1, ARIEL_DLG_END_OK, 1), "22: OK answers 1");
	const uint32_t y2 = ariel_dialog_request_msg_system(R, 0x10000001, 6);
	check(host_poll() == DLG_EV_OPENED && h.cur == y2, "22: a second one opens");
	expect_button(y2, ARIEL_DLG_END_OK, 1);
	check(dlg_host_msg_act(&h, L, DLG_MSG_BACK) && !h.up && button_is(y2, ARIEL_DLG_END_OK, 1), "22: Back answers OK, 1");
	static const struct { uint32_t sys, buttons; const char *what; } ybad[] = {
		{ 1, 0, "22: type 1 refused" }, { 4, 0, "22: type 4 refused" }, { 5, 0, "22: type 5 refused" },
		{ 7, 0, "22: type 7 refused" }, { 6, 1, "22: type 6 with a button_type refused" },
	};
	for (size_t i = 0; i < sizeof ybad / sizeof ybad[0]; i++) {
		const uint32_t q = ariel_dialog_request_msg_system(R, 1, ybad[i].sys);
		R->button_type = ybad[i].buttons;       /* before the launcher's poll */
		expect_button(q, ARIEL_DLG_END_REFUSED, 0);
		check(host_poll() == DLG_EV_REFUSED && !h.up && button_is(q, ARIEL_DLG_END_REFUSED, 0), ybad[i].what);
	}
	watch_bseq = 0;
	for (unsigned i = 0; i < 2; i++) {      /* a message, then a save list, each after a type 6 */
		ariel_dialog_request_msg_system(R, 1, 6);
		host_poll();
		const uint32_t q = i ? save_req(ARIEL_SAVE_MODE_LIST, sv, 4)
				     : msg_req(ARIEL_MSG_MODE_USER, ARIEL_MSG_BUTTONS_OK, "Plain.");
		if (test_ctl2 & TEST_SYS_TYPE_KEPT)
			R->sys_type = 6;
		check(R->sys_type == 0 && host_poll() == DLG_EV_OPENED && h.cur == q && h.sys_type == 0,
		      i ? "22: a save list after a type 6 has no type and opens"
			: "22: a message after a type 6 has no type and opens");
	}
	dlg_host_title_ended(&h, &k);

	/* 12. */
	check(answer_seen >= 8, "12: the runtime saw the answers through the hook");

	munmap(L, sizeof *L);
	munmap(R, sizeof *R);
	close(fd);
	return failed == 0;
}

int main(void)
{
	static const struct { unsigned ctl; const char *name; } controls[] = {
		{ DLG_CTL_NO_RECHECK, "req_seq not read again after the copy" },
		{ DLG_CTL_ODD_OPENS, "an odd req_seq taken as a request" },
		{ DLG_CTL_ABORT_IGNORED, "abort_seq not checked while up" },
		{ DLG_CTL_ANSWER_FIRST, "ans_seq written before the answer's text" },
		{ DLG_CTL_AUTO_CAP, "a title's field opened with the automatic capital" },
		{ DLG_CTL_PANEL_REFUSED, "kind 2 refused as an unknown kind" },
		{ DLG_CTL_NO_LIVE, "no live block written" },
		{ DLG_CTL_LIVE_NO_REQ, "edit_req written 0" },
		{ DLG_CTL_TEXT_ONLY, "a caret-only change not written" },
		{ DLG_CTL_SET_IGNORED, "the set block never read" },
		{ DLG_CTL_SET_ANY_REQ, "set_req not matched" },
		{ DLG_CTL_SET_NO_CLAMP, "a set taken as given (no cut, no clamp, the pair split)" },
		{ DLG_CTL_SET_RAW, "the set block read without its count" },
		{ DLG_CTL_SET_NOT_LIVE, "a field the set changed not written back" },
		{ DLG_CTL_SET_AGAIN, "a set taken again at each poll" },
		{ DLG_CTL_BLOCKS_ANY_KIND, "a text field using the panel's blocks" },
		{ DLG_CTL_SHOWS_ALL, "shows ignored" },
		{ DLG_CTL_MSG_ANY, "a message out of range opened" },
		{ DLG_CTL_FOCUS_FIRST, "Yes / No focusing No opened on Yes" },
		{ DLG_CTL_BACK_ALONE_NONE, "Back with OK alone does nothing" },
		{ DLG_CTL_BUTTON_PLACE, "ans_button the place, not + 1" },
		{ DLG_CTL_BAR_RAW, "the bar block read without its count" },
		{ DLG_CTL_BAR_ANY_REQ, "bar_req not matched" },
		{ DLG_CTL_SAVE_EMPTY_ROWS, "empty save names kept as rows" },
		{ DLG_CTL_SAVE_CUT, "more than 256 names cut instead of refused" },
		{ DLG_CTL_SAVE_NO_NUL, "a save name without NUL accepted" },
		{ DLG_CTL_SAVE_DIR_LATE, "ans_dir written after ans_seq" },
		{ DLG_CTL_SAVE_ANY_MODE, "a save mode other than 1 and 5 opened" },
		{ DLG_CTL_LABEL_ANY, "a type 9 label empty or without NUL accepted" },
		{ DLG_CTL_LABEL_STALE, "a later request's labels not taken" },
		{ DLG_CTL_LABEL_NO_CANCEL, "Back on type 9 does nothing" },
		{ TEST_NO_ODD, "ariel_dialog_request without its odd count" },
	};
	static const struct { unsigned ctl2; const char *name; } controls2[] = {
		{ DLG_CTL2_SAVE_NO_FILTER, "names with no record kept as rows" },
		{ DLG_CTL2_NEW_ROW_LAST, "the new item row after the saves" },
		{ DLG_CTL2_FOCUS_HEAD, "focus_pos 6 ignored" },
		{ DLG_CTL2_SAVE_ANY_FIELDS, "kind 5's fields not checked" },
		{ DLG_CTL2_SYS_ANY_TYPE, "any mode 3 type and button_type opened" },
		{ DLG_CTL2_SYS_BACK, "Back on mode 3 answers" },
		{ DLG_CTL2_SYS_DIR_KEPT, "mode 3's answer leaves ans_dir" },
		{ DLG_CTL2_NEW_DIR, "the new item row answers a name" },
		{ DLG_CTL2_FIELDS_STALE, "a later request's fields not taken" },
		{ DLG_CTL2_PV_ANY, "modes 3 and 5 show a name with no record" },
		{ DLG_CTL2_MSG_SYS_ANY, "a system message of any type opened" },
		{ DLG_CTL2_MSG_SYS_NO_OK, "a system message opened with no button" },
	};
	int bad = 0;
	const bool ok = run(0, true);
	printf("dialog_test: page %zu bytes, %d checks, %d failed\n", sizeof(struct ariel_dialog_page), checks, failed);
	bad += !ok;
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
		const bool seen = !run(controls[i].ctl, false);
		printf("control (%s): %s%s%s\n", controls[i].name, seen ? "seen, first at \"" : "NOT SEEN",
		       seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	test_ctl2 = TEST_LABELS_KEPT;
	{
		const bool seen = !run(0, false);
		printf("control (%s): %s%s%s\n", "a type 3 request leaves type 9's labels on the page",
		       seen ? "seen, first at \"" : "NOT SEEN", seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	test_ctl2 = TEST_SAVE_FIELDS_KEPT;
	{
		const bool seen = !run(0, false);
		printf("control (%s): %s%s%s\n", "a message request leaves kind 5's fields on the page",
		       seen ? "seen, first at \"" : "NOT SEEN", seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	test_ctl2 = TEST_SYS_TYPE_KEPT;
	{
		const bool seen = !run(0, false);
		printf("control (%s): %s%s%s\n", "a request after a system message finds its type on the page",
		       seen ? "seen, first at \"" : "NOT SEEN", seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	test_ctl2 = 0;
	for (size_t i = 0; i < sizeof controls2 / sizeof controls2[0]; i++) {
		host_ctl2 = controls2[i].ctl2;
		const bool seen = !run(0, false);
		printf("control (%s): %s%s%s\n", controls2[i].name, seen ? "seen, first at \"" : "NOT SEEN",
		       seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	host_ctl2 = 0;
	printf("%s\n", bad ? "dialog_test: FAIL" : "dialog_test: all pass, every control seen");
	return bad ? 1 : 0;
}
