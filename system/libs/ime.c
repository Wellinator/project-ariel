// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceIme: the IME keyboard (title A) and the on-screen IME panel (title E),
 * written from research/clean-room/misc-ime.md (facts, ranks and sources there).
 *
 * The keyboard: Ariel has no keyboard device. A keyboard opens per user, reports no device and
 * never delivers an event.
 *
 * The panel: one at a time. The launcher draws it through the dialog page (dialog_page.h, kind 2;
 * sdk/PROPOSAL-ime-dialog-channel.md, Amendment 1, 5A). Open puts the request on the page; each
 * sceImeUpdate given the panel's own handler looks once at the launcher's live block (its field's
 * whole text and caret after an edit) and at its answer, turns what changed into the title's
 * events, and delivers the queued events to the handler. Text and caret the title sets, or the
 * library commits differently from what the launcher sent, go back in the set block.
 *
 * Open queues two events: OPEN, then one UPDATE_TEXT that reports the text as it is. A title may use
 * that first UPDATE_TEXT only to place the caret and not take its text (title E,
 * research/libSceIme-spec.md, "The first UpdateText"): without it the player's first letter is lost to
 * the title and the caret goes back to where it was before the letter.
 *
 * Locking: one mutex for the whole library. It is never held while a title's function runs (the
 * filter, the handler), so either may call back into any sceIme* function. A callback may close the
 * panel or open another: each panel carries a generation number, and work that released the lock
 * checks it again before it goes on. No call waits for the launcher.
 *
 * IME_MUTATION (compile time, default 0; make check builds 1..19, each must fail test_ime_panel):
 *   1 the work alignment check skipped           9 no page answers 0 instead of stopping
 *   2 the panel size ignores USE_OVER_2K         10 the request written over another unanswered one
 *   3 UPDATE_TEXT's index always 0               11 events delivered to any handler
 *   4 the live block read with no seqcount check 12 a caret move of n units sends one event
 *   5 a filter's output taken whatever it said   13 line breaks kept without the multiline option
 *   6 the set block never written                14 the handler called with the lock held
 *   7 Done sends PRESS_CLOSE                     15 work not written
 *   8 Close writes no abort                      16 the multiline stop skipped
 *   17 no first UPDATE_TEXT after OPEN           19 an edit the title's setting dropped is not
 *   18 a set that changes nothing written           taken back from the launcher's field
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dialog_share.h"
#include "process.h"

#ifndef IME_MUTATION
#define IME_MUTATION 0
#endif

/* error codes (rank 5) */
#define IME_ERROR_BUSY                          ((int)0x80BC0001u)
#define IME_ERROR_NOT_OPENED                    ((int)0x80BC0002u)
#define IME_ERROR_CONNECTION_FAILED             ((int)0x80BC0004u)
#define IME_ERROR_INVALID_TEXT                  ((int)0x80BC0006u)
#define IME_ERROR_INVALID_USER_ID               ((int)0x80BC0010u)
#define IME_ERROR_INVALID_TYPE                  ((int)0x80BC0011u)
#define IME_ERROR_INVALID_ENTER_LABEL           ((int)0x80BC0013u)
#define IME_ERROR_INVALID_INPUT_METHOD          ((int)0x80BC0014u)
#define IME_ERROR_INVALID_OPTION                ((int)0x80BC0015u)
#define IME_ERROR_INVALID_MAX_TEXT_LENGTH       ((int)0x80BC0016u)
#define IME_ERROR_INVALID_INPUT_TEXT_BUFFER     ((int)0x80BC0017u)
#define IME_ERROR_INVALID_POSX                  ((int)0x80BC0018u)
#define IME_ERROR_INVALID_POSY                  ((int)0x80BC0019u)
#define IME_ERROR_INVALID_HORIZONTAL_ALIGNMENT  ((int)0x80BC001Au)
#define IME_ERROR_INVALID_VERTICAL_ALIGNMENT    ((int)0x80BC001Bu)
#define IME_ERROR_INVALID_EXTENDED              ((int)0x80BC001Cu)
#define IME_ERROR_INVALID_WORK                  ((int)0x80BC0020u)
#define IME_ERROR_INVALID_HANDLER               ((int)0x80BC0022u)
#define IME_ERROR_NO_RESOURCE_ID                ((int)0x80BC0023u)
#define IME_ERROR_INVALID_PARAM                 ((int)0x80BC0030u)
#define IME_ERROR_INVALID_ADDRESS               ((int)0x80BC0031u)
#define IME_ERROR_INVALID_RESERVED              ((int)0x80BC0032u)

/* constants (rank 5) */
#define IME_TYPE_NUMBER         4u
#define IME_TYPE_MAX            4u
#define IME_ENTER_LABEL_MAX     3u
#define IME_ALIGNMENT_MAX       2u
#define IME_PRIORITY_MAX        3u
#define IME_OPTION_VALID        0x7BFFu
#define IME_OPTION_MULTILINE    0x1u
#define IME_OPTION_USE_OVER_2K  0x4000u
#define IME_TEXT_MAX            2048u

#define IME_EVENT_OPEN          0u
#define IME_EVENT_UPDATE_TEXT   1u
#define IME_EVENT_UPDATE_CARET  2u
#define IME_EVENT_PRESS_CLOSE   4u
#define IME_EVENT_PRESS_ENTER   5u
#define IME_CARET_LEFT          1u
#define IME_CARET_RIGHT         2u
#define IME_TEXT_AREA_EDIT      1u

/* Ariel's own bounds */
#define IME_KEYBOARDS           8
/* the event queue: one snapshot's caret move of any length, and room for the other events */
#define IME_QUEUE               (IME_TEXT_MAX + 64)
/* the [ime] lines of a run: SetText and SetCaret of an open panel */
#define IME_SETS_LOGGED         48

typedef int32_t (*ime_filter_fn)(uint16_t *out, uint32_t *out_len, const uint16_t *src, uint32_t src_len);

struct ime_event;
typedef void (*ime_handler_fn)(void *arg, const struct ime_event *event);

struct ime_param {
	int32_t user_id;
	uint32_t type;
	uint64_t supported_languages;
	uint32_t enter_label;
	uint32_t input_method;
	ime_filter_fn filter;
	uint32_t option;
	uint32_t max_text_length;
	uint16_t *input_text_buffer;
	float posx, posy;
	uint32_t horizontal_alignment;
	uint32_t vertical_alignment;
	void *work;
	void *arg;
	ime_handler_fn handler;
	uint8_t reserved[8];
};
_Static_assert(sizeof(struct ime_param) == 96, "SceImeParam");
_Static_assert(offsetof(struct ime_param, input_text_buffer) == 40, "input_text_buffer");
_Static_assert(offsetof(struct ime_param, handler) == 80, "handler");

struct ime_param_extended {
	uint32_t option;
	uint32_t color[9];
	uint32_t priority;
	const char *additional_dictionary_path;
	void *ext_keyboard_filter;
	uint32_t disable_device;
	uint32_t ext_keyboard_mode;
	uint8_t reserved[60];
};
_Static_assert(offsetof(struct ime_param_extended, priority) == 40, "priority");
_Static_assert(offsetof(struct ime_param_extended, reserved) == 72, "extended reserved");

struct ime_edit_text {
	uint16_t *str;
	uint32_t caret_index;
	uint32_t area_num;
	struct { uint32_t mode; uint32_t index; int32_t length; } text_area[4];
};
_Static_assert(sizeof(struct ime_edit_text) == 64, "SceImeEditText");

struct ime_event {
	uint32_t id;
	union {
		struct { float x, y; uint32_t width, height; } rect;
		uint32_t caret_move;
		struct ime_edit_text text;
		uint8_t raw[64];
	} param;
};
_Static_assert(offsetof(struct ime_event, param) == 8, "the event's payload at 8");

struct ime_caret {
	float x, y;
	uint32_t height;
	uint32_t index;
};
_Static_assert(sizeof(struct ime_caret) == 16, "SceImeCaret");

/* ---- the library's state, under g_mx ---- */

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;

static int32_t g_kb_user[IME_KEYBOARDS];
static bool g_kb_used[IME_KEYBOARDS];

struct ime_panel {
	bool open;
	bool ended;                     /* an Update took this panel's answer */
	uint32_t generation;            /* new for every Open and Close */
	uint32_t revision;              /* raised by every successful SetText / SetCaret */
	struct ime_param param;         /* the title's parameter as it was at Open */
	struct ariel_dialog_page *page;
	uint32_t req;                   /* this panel's request on the page */
	uint32_t edit_taken;            /* the live block count taken last */
	uint16_t text[IME_TEXT_MAX + 1];
	uint32_t len, caret;
	/* the event queue, a ring */
	struct ime_event queue[IME_QUEUE];
	uint32_t q_head, q_count;
};
static struct ime_panel g_panel;
static uint32_t g_generation;
static uint32_t g_sets_logged;

/* ---- UTF-16 ---- */

static bool high_surrogate(uint16_t u) { return u >= 0xD800 && u <= 0xDBFF; }
static bool low_surrogate(uint16_t u) { return u >= 0xDC00 && u <= 0xDFFF; }
static bool line_break(uint16_t u) { return u == 0x0A || u == 0x0D; }

/* every surrogate paired; no line break unless multiline */
static bool text_valid(const uint16_t *t, uint32_t n, bool multiline)
{
	for (uint32_t i = 0; i < n; i++) {
		uint16_t u = t[i];
		if (!multiline && line_break(u))
			return false;
		if (low_surrogate(u))
			return false;           /* a low one not consumed as the second of a pair */
		if (high_surrogate(u)) {
			if (i + 1 >= n || !low_surrogate(t[i + 1]))
				return false;
			i++;
		}
	}
	return true;
}

/* the units before the first 0, at most n */
static uint32_t text_length(const uint16_t *t, uint32_t n)
{
	uint32_t i = 0;
	while (i < n && t[i])
		i++;
	return i;
}

static bool texts_equal(const uint16_t *a, uint32_t an, const uint16_t *b, uint32_t bn)
{
	return an == bn && (an == 0 || !memcmp(a, b, an * sizeof *a));
}

/* the panel's caret rule: past the end clamped; between the two units of a pair moved past it */
static uint32_t caret_normalize(const uint16_t *t, uint32_t n, uint32_t caret)
{
	if (caret > n)
		return n;
	if (caret > 0 && caret < n && high_surrogate(t[caret - 1]) && low_surrogate(t[caret]))
		return caret + 1;
	return caret;
}

/* ---- the panel's helpers, under g_mx ---- */

static bool option_multiline(const struct ime_param *p)
{
	return (p->option & IME_OPTION_MULTILINE) != 0;
}

static void panel_size(uint32_t type, uint32_t option, uint32_t *w, uint32_t *h)
{
	*w = type == IME_TYPE_NUMBER ? 370 : 793;
	*h = type == IME_TYPE_NUMBER ? 402 : 408;
#if IME_MUTATION != 2
	if (option & IME_OPTION_USE_OVER_2K) {
		*w *= 2;
		*h *= 2;
	}
#endif
}

/* the panel's text and a 0 into the title's buffer and into work */
static void buffers_write(const struct ime_panel *pn)
{
	size_t bytes = pn->len * sizeof pn->text[0];
	memcpy(pn->param.input_text_buffer, pn->text, bytes);
	pn->param.input_text_buffer[pn->len] = 0;
#if IME_MUTATION != 15
	uint16_t *work = pn->param.work;
	memcpy(work, pn->text, bytes);
	work[pn->len] = 0;
#endif
}

/* the set block, while the launcher has not ended the panel */
static void set_block_write(const struct ime_panel *pn)
{
#if IME_MUTATION != 6
	if (!pn->ended)
		ariel_dialog_set_write(pn->page, pn->req, pn->text, pn->len, pn->caret);
#endif
}

/* one [ime] line for a SetText or SetCaret of an open panel, before it is applied: numbers only, never
 * the text. under g_mx */
static void set_log(const struct ime_panel *pn, const char *what, uint32_t given)
{
	if (g_sets_logged >= IME_SETS_LOGGED)
		return;
	g_sets_logged++;
	printf("[ime] %s %u; the panel had length %u, caret %u%s\n", what, (unsigned)given, (unsigned)pn->len,
	       (unsigned)pn->caret, g_sets_logged == IME_SETS_LOGGED ? " (the last of these lines)" : "");
}

static void queue_push(struct ime_panel *pn, const struct ime_event *e)
{
	if (pn->q_count == IME_QUEUE)
		ariel_stop("sceImeUpdate: the panel's event queue is full (the title does not take its events)\n");
	pn->queue[(pn->q_head + pn->q_count) % IME_QUEUE] = *e;
	pn->q_count++;
}

static void queue_text_event(struct ime_panel *pn, uint32_t id, uint32_t index, int32_t length)
{
	struct ime_event e;
	memset(&e, 0, sizeof e);
	e.id = id;
	e.param.text.str = pn->param.work;
	e.param.text.caret_index = pn->caret;
	e.param.text.area_num = 1;
	e.param.text.text_area[0].mode = IME_TEXT_AREA_EDIT;
	e.param.text.text_area[0].index = index;
	e.param.text.text_area[0].length = length;
	queue_push(pn, &e);
}

static void queue_caret_moves(struct ime_panel *pn, uint32_t from, uint32_t to)
{
	if (from == to)
		return;
	struct ime_event e;
	memset(&e, 0, sizeof e);
	e.id = IME_EVENT_UPDATE_CARET;
	e.param.caret_move = to < from ? IME_CARET_LEFT : IME_CARET_RIGHT;
	uint32_t steps = to < from ? from - to : to - from;
#if IME_MUTATION == 12
	steps = 1;
#endif
	while (steps--)
		queue_push(pn, &e);
}

/* the panel this generation still open (after the lock was released) */
static bool panel_same(uint32_t generation)
{
	return g_panel.open && g_panel.generation == generation;
}

/* A snapshot of the launcher's field (misc-ime.md section 5, rules 1 to 7). Called with g_mx held;
 * the title's filter runs with it released. raw / raw_len / raw_caret: the launcher's own values,
 * before any rule. Rule 7 is skipped once the panel ended (the answer's text comes after the end).
 * Buffers on the stack: another thread may run an Update while the filter runs. */
static void snapshot_apply(const uint16_t *raw, uint32_t raw_len, uint32_t raw_caret)
{
	struct ime_panel *pn = &g_panel;
	const uint32_t max = pn->param.max_text_length;
	uint16_t t[IME_TEXT_MAX + 1];
	uint32_t n = 0;

	/* 1: line breaks dropped without the multiline option */
	for (uint32_t i = 0; i < raw_len; i++) {
#if IME_MUTATION != 13
		if (!option_multiline(&pn->param) && line_break(raw[i]))
			continue;
#endif
		if (n < IME_TEXT_MAX)
			t[n++] = raw[i];
	}
	/* 2: cut at the maximum, no pair split */
	if (n > max) {
		n = max;
		if (n > 0 && high_surrogate(t[n - 1]))
			n--;
	}
	/* 3: the launcher's caret clamped */
	uint32_t caret = raw_caret < n ? raw_caret : n;

	if (texts_equal(t, n, pn->text, pn->len)) {
		/* 4: a caret move */
		uint32_t to = caret_normalize(pn->text, pn->len, caret);
		queue_caret_moves(pn, pn->caret, to);
		pn->caret = to;
	} else {
		/* 5: the title's filter, with the lock released */
		ime_filter_fn filter = pn->param.filter;
		if (filter) {
			const uint32_t generation = pn->generation, revision = pn->revision;
			/* the title's two buffers, each room for the maximum and a 0 */
			uint16_t *src = calloc(2 * (size_t)(IME_TEXT_MAX + 1), sizeof *src);
			if (!src)
				ariel_stop("sceImeUpdate: no memory for the text filter's buffers\n");
			uint16_t *out = src + IME_TEXT_MAX + 1;
			memcpy(src, t, n * sizeof *t);
			uint32_t out_len = max;
			pthread_mutex_unlock(&g_mx);
			int32_t verdict = filter(out, &out_len, src, n);
			pthread_mutex_lock(&g_mx);
			if (!panel_same(generation) || pn->revision != revision) {
				free(src);
				/* closed, reopened or set by the title meanwhile: dropped. Set: the
				 * launcher's field still holds the edit, also when the title set what
				 * the panel already had (no set block then) */
#if IME_MUTATION != 19
				if (panel_same(generation))
					set_block_write(pn);
#endif
				return;
			}
#if IME_MUTATION == 5
			bool take = out_len <= max;
#else
			bool take = verdict == 0 && out_len <= max &&
				    text_valid(out, out_len, option_multiline(&pn->param));
#endif
			(void)verdict;
			if (take) {
				memcpy(t, out, out_len * sizeof *out);
				n = out_len;
			}
			free(src);
		}
		/* 6: the new text and the launcher's caret */
		if (caret > n)
			caret = n;
		if (!texts_equal(t, n, pn->text, pn->len)) {
			uint32_t common = 0;
			while (common < n && common < pn->len && t[common] == pn->text[common])
				common++;
			int32_t delta = (int32_t)n - (int32_t)pn->len;
			memcpy(pn->text, t, n * sizeof *t);
			pn->len = n;
			pn->caret = caret_normalize(pn->text, pn->len, caret);
			buffers_write(pn);
#if IME_MUTATION == 3
			common = 0;
#endif
			queue_text_event(pn, IME_EVENT_UPDATE_TEXT, common, delta);
		} else {
			pn->caret = caret_normalize(pn->text, pn->len, caret);
		}
	}
	/* 7: the launcher's field follows the panel when they differ (never after the end) */
	if (!pn->ended && (!texts_equal(pn->text, pn->len, raw, raw_len) || pn->caret != raw_caret))
		set_block_write(pn);
}

/* the live block, once: a whole new block of this panel is a snapshot */
static void live_block_take(void)
{
	struct ime_panel *pn = &g_panel;
	uint16_t buf[IME_TEXT_MAX];
	uint32_t seq = 0, req = 0, len = 0, caret = 0;
#if IME_MUTATION == 4
	const struct ariel_dialog_page *pg = pn->page;
	seq = __atomic_load_n(&pg->edit_seq, __ATOMIC_ACQUIRE);
	req = pg->edit_req;
	len = pg->edit_len < IME_TEXT_MAX ? pg->edit_len : IME_TEXT_MAX;
	caret = pg->edit_caret;
	memcpy(buf, pg->edit, len * sizeof *buf);
	if (!seq)
		return;
#else
	if (!ariel_dialog_edit_read(pn->page, &seq, &req, buf, &len, &caret))
		return;                 /* being written or torn: a later Update looks again */
#endif
	if (!seq || seq == pn->edit_taken)
		return;
	pn->edit_taken = seq;
	if (req != pn->req)
		return;                 /* another request's block */
	snapshot_apply(buf, len, caret);
}

/* the launcher's answer, if it came */
static void answer_take(void)
{
	struct ime_panel *pn = &g_panel;
	uint16_t buf[IME_TEXT_MAX];
	uint32_t end = 0, len = 0;
	if (!ariel_dialog_answered(pn->page, pn->req, &end, buf, &len))
		return;
	const uint32_t generation = pn->generation;
	pn->ended = true;
	switch (end) {
	case ARIEL_DLG_END_OK:
		snapshot_apply(buf, len, pn->caret);
		if (panel_same(generation))
#if IME_MUTATION == 7
			queue_text_event(pn, IME_EVENT_PRESS_CLOSE, pn->caret, 0);
#else
			queue_text_event(pn, IME_EVENT_PRESS_ENTER, pn->caret, 0);
#endif
		break;
	case ARIEL_DLG_END_CANCELED:
		queue_text_event(pn, IME_EVENT_PRESS_CLOSE, pn->caret, 0);
		break;
	case ARIEL_DLG_END_REFUSED:
		ariel_stop("sceImeUpdate: the launcher cannot show the IME panel (it refused the request)\n");
		break;
	default: {
		char msg[120];
		snprintf(msg, sizeof msg, "sceImeUpdate: the launcher ended the IME panel with an unknown end %u\n",
			 (unsigned)end);
		ariel_stop(msg);
	}
	}
}

/* ---- the panel's functions ---- */

void sceImeParamInit(void *param)
{
	ARIEL_CALL("%p", param);
	if (!param)
		return;
	memset(param, 0, sizeof(struct ime_param));
	((struct ime_param *)param)->user_id = -1;
}

int sceImeGetPanelSize(const void *param, uint32_t *width, uint32_t *height)
{
	ARIEL_CALL("%p, %p, %p", param, (void *)width, (void *)height);
	const struct ime_param *p = param;
	if (!p || !width || !height)
		return IME_ERROR_INVALID_ADDRESS;
	if (p->type > IME_TYPE_MAX)
		return IME_ERROR_INVALID_TYPE;
	if (p->option & ~IME_OPTION_VALID)
		return IME_ERROR_INVALID_OPTION;
	panel_size(p->type, p->option, width, height);
	return 0;
}

/* Open's argument rules 1..16 in order (misc-ime.md section 4); 0 when every one passed */
static int open_check(const struct ime_param *p, const struct ime_param_extended *x)
{
	if (!p)
		return IME_ERROR_INVALID_ADDRESS;
	if (p->user_id == -1)
		return IME_ERROR_INVALID_USER_ID;
	if (p->type > IME_TYPE_MAX)
		return IME_ERROR_INVALID_TYPE;
	if (p->enter_label > IME_ENTER_LABEL_MAX)
		return IME_ERROR_INVALID_ENTER_LABEL;
	if (p->input_method != 0)
		return IME_ERROR_INVALID_INPUT_METHOD;
	if (p->option & ~IME_OPTION_VALID)
		return IME_ERROR_INVALID_OPTION;
	if (p->max_text_length == 0 || p->max_text_length > IME_TEXT_MAX)
		return IME_ERROR_INVALID_MAX_TEXT_LENGTH;
	if (!p->input_text_buffer)
		return IME_ERROR_INVALID_INPUT_TEXT_BUFFER;
	const bool over_2k = (p->option & IME_OPTION_USE_OVER_2K) != 0;
	const float wide = over_2k ? 3840.0f : 1920.0f, high = over_2k ? 2160.0f : 1080.0f;
	if (!(p->posx >= 0.0f && p->posx < wide))       /* a NaN fails too */
		return IME_ERROR_INVALID_POSX;
	if (!(p->posy >= 0.0f && p->posy < high))
		return IME_ERROR_INVALID_POSY;
	if (p->horizontal_alignment > IME_ALIGNMENT_MAX)
		return IME_ERROR_INVALID_HORIZONTAL_ALIGNMENT;
	if (p->vertical_alignment > IME_ALIGNMENT_MAX)
		return IME_ERROR_INVALID_VERTICAL_ALIGNMENT;
	if (x) {
		if (x->priority > IME_PRIORITY_MAX)
			return IME_ERROR_INVALID_EXTENDED;
		for (size_t i = 0; i < sizeof x->reserved; i++)
			if (x->reserved[i])
				return IME_ERROR_INVALID_EXTENDED;
	}
#if IME_MUTATION == 1
	if (!p->work)
#else
	if (!p->work || ((uintptr_t)p->work & 3u))
#endif
		return IME_ERROR_INVALID_WORK;
	if (!p->handler)
		return IME_ERROR_INVALID_HANDLER;
	for (size_t i = 0; i < sizeof p->reserved; i++)
		if (p->reserved[i])
			return IME_ERROR_INVALID_RESERVED;
	uint32_t n = text_length(p->input_text_buffer, p->max_text_length);
	if (!text_valid(p->input_text_buffer, n, option_multiline(p)))
		return IME_ERROR_INVALID_TEXT;
	return 0;
}

int sceImeOpen(const void *param, const void *extended)
{
	ARIEL_CALL("%p, %p", param, extended);
	const struct ime_param *p = param;
	pthread_mutex_lock(&g_mx);
	if (g_panel.open) {
		pthread_mutex_unlock(&g_mx);
		return IME_ERROR_BUSY;
	}
	int r = open_check(p, extended);
	if (r) {
		pthread_mutex_unlock(&g_mx);
		return r;
	}
#if IME_MUTATION != 16
	if (option_multiline(p)) {
		pthread_mutex_unlock(&g_mx);
		ariel_stop("sceImeOpen: the multiline option (the launcher's keyboard has no multiline mode, "
			   "TODO D5b)\n");
		return IME_ERROR_INVALID_OPTION;        /* not reached */
	}
#endif
	const char *why = NULL;
	struct ariel_dialog_page *page = ariel_dialog_page_shared(&why);
	if (!page) {
		pthread_mutex_unlock(&g_mx);
#if IME_MUTATION == 9
		return 0;
#else
		char msg[256];
		snprintf(msg, sizeof msg, "sceImeOpen: no dialog page, so no launcher can draw the panel (%s)\n",
			 why ? why : "no reason given");
		ariel_stop(msg);
		return IME_ERROR_BUSY;                  /* not reached */
#endif
	}

	struct ime_panel *pn = &g_panel;
	memcpy(&pn->param, p, sizeof pn->param);
	pn->len = text_length(p->input_text_buffer, p->max_text_length);
	memcpy(pn->text, p->input_text_buffer, pn->len * sizeof pn->text[0]);
	pn->caret = pn->len;
	pn->q_head = pn->q_count = 0;
	pn->ended = false;
	pn->revision = 0;
	pn->edit_taken = 0;
	pn->page = page;
	pn->generation = ++g_generation;
	buffers_write(pn);

	struct ime_event e;
	memset(&e, 0, sizeof e);
	e.id = IME_EVENT_OPEN;
	e.param.rect.x = p->posx;
	e.param.rect.y = p->posy;
	panel_size(p->type, p->option, &e.param.rect.width, &e.param.rect.height);
	queue_push(pn, &e);
#if IME_MUTATION != 17
	queue_text_event(pn, IME_EVENT_UPDATE_TEXT, pn->caret, 0);
#endif

#if IME_MUTATION == 10
	pn->req = ariel_dialog_request(page, ARIEL_DLG_KIND_PANEL, p->max_text_length, (int32_t)p->enter_label,
				       pn->text, pn->len);
#else
	pn->req = ariel_dialog_page_take(page, "sceImeOpen", ARIEL_DLG_KIND_PANEL, p->max_text_length,
					 (int32_t)p->enter_label, pn->text, pn->len);
#endif
	pn->open = true;
	pthread_mutex_unlock(&g_mx);
	return 0;
}

int sceImeClose(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	struct ime_panel *pn = &g_panel;
	if (!pn->open) {
		pthread_mutex_unlock(&g_mx);
		return IME_ERROR_NOT_OPENED;
	}
#if IME_MUTATION != 8
	if (!pn->ended)
		ariel_dialog_abort(pn->page, pn->req);
#endif
	pn->open = false;
	pn->q_count = 0;
	pn->generation = ++g_generation;
	pthread_mutex_unlock(&g_mx);
	return 0;
}

int sceImeSetText(const uint16_t *text, uint32_t length)
{
	ARIEL_CALL("%p, %u", (const void *)text, length);
	pthread_mutex_lock(&g_mx);
	struct ime_panel *pn = &g_panel;
	int r = 0;
	if (!pn->open) {
		r = IME_ERROR_NOT_OPENED;
	} else if (!text) {
		r = IME_ERROR_INVALID_ADDRESS;
	} else {
		uint32_t limit = length < pn->param.max_text_length ? length : pn->param.max_text_length;
		uint32_t n = text_length(text, limit);
		set_log(pn, "SetText: length", n);
		if (!text_valid(text, n, option_multiline(&pn->param))) {
			r = IME_ERROR_INVALID_TEXT;
		} else {
			/* a set that changes nothing is not sent: it would put this text over a
			 * letter the launcher took meanwhile */
#if IME_MUTATION == 18
			const bool changed = true;
#else
			const bool changed = !texts_equal(text, n, pn->text, pn->len);
#endif
			memmove(pn->text, text, n * sizeof *text);
			pn->len = n;
			pn->caret = caret_normalize(pn->text, pn->len, pn->caret);
			pn->revision++;
			buffers_write(pn);
			if (changed)
				set_block_write(pn);
		}
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceImeSetCaret(const void *caret)
{
	ARIEL_CALL("%p", caret);
	const struct ime_caret *c = caret;
	pthread_mutex_lock(&g_mx);
	struct ime_panel *pn = &g_panel;
	int r = 0;
	if (pn->open && c)
		set_log(pn, "SetCaret: index", c->index);
	if (!pn->open)
		r = IME_ERROR_NOT_OPENED;
	else if (!c)
		r = IME_ERROR_INVALID_ADDRESS;
	else if (c->index > pn->len)
		r = IME_ERROR_INVALID_PARAM;
	else {
		const uint32_t to = caret_normalize(pn->text, pn->len, c->index);
#if IME_MUTATION == 18
		const bool changed = true;
#else
		const bool changed = to != pn->caret;   /* as SetText's */
#endif
		pn->caret = to;
		pn->revision++;
		if (changed)
			set_block_write(pn);
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* the geometry is not carried: the launcher places its own keyboard */
int sceImeSetTextGeometry(uint32_t mode, const void *geometry)
{
	ARIEL_CALL("%u, %p", mode, geometry);
	pthread_mutex_lock(&g_mx);
	int r = !g_panel.open ? IME_ERROR_NOT_OPENED : !geometry ? IME_ERROR_INVALID_ADDRESS : 0;
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* ---- the keyboard ---- */

/* the entry of user's open keyboard, or -1; under g_mx */
static int keyboard_of(int32_t user)
{
	for (int i = 0; i < IME_KEYBOARDS; i++)
		if (g_kb_used[i] && g_kb_user[i] == user)
			return i;
	return -1;
}

static bool any_keyboard(void)
{
	for (int i = 0; i < IME_KEYBOARDS; i++)
		if (g_kb_used[i])
			return true;
	return false;
}

int sceImeKeyboardOpen(int32_t user, const void *param)
{
	ARIEL_CALL("%#x, %p", (unsigned)user, param);
	if (!param)
		return IME_ERROR_INVALID_ADDRESS;
	if (user == -1)
		return IME_ERROR_INVALID_USER_ID;
	pthread_mutex_lock(&g_mx);
	int r = 0;
	if (keyboard_of(user) >= 0) {
		r = IME_ERROR_BUSY;
	} else {
		int i = 0;
		while (i < IME_KEYBOARDS && g_kb_used[i])
			i++;
		if (i == IME_KEYBOARDS) {
			pthread_mutex_unlock(&g_mx);
			ariel_stop("sceImeKeyboardOpen: a ninth user's keyboard (Ariel keeps up to 8 open)\n");
			return IME_ERROR_BUSY;          /* not reached */
		}
		g_kb_used[i] = true;
		g_kb_user[i] = user;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceImeKeyboardClose(int32_t user)
{
	ARIEL_CALL("%#x", (unsigned)user);
	pthread_mutex_lock(&g_mx);
	int i = keyboard_of(user);
	if (i >= 0)
		g_kb_used[i] = false;
	pthread_mutex_unlock(&g_mx);
	return i >= 0 ? 0 : IME_ERROR_NOT_OPENED;
}

/* no device: the user id and five zero resource ids, CONNECTION_FAILED */
int sceImeKeyboardGetResourceId(int32_t user, uint32_t *ids)
{
	ARIEL_CALL_HOT("%#x, %p", (unsigned)user, (void *)ids);
	pthread_mutex_lock(&g_mx);
	bool open = keyboard_of(user) >= 0;
	pthread_mutex_unlock(&g_mx);
	if (!open)
		return IME_ERROR_NOT_OPENED;
	if (!ids)
		return IME_ERROR_INVALID_ADDRESS;
	ids[0] = (uint32_t)user;
	for (int i = 1; i < 6; i++)
		ids[i] = 0;
	return IME_ERROR_CONNECTION_FAILED;
}

int sceImeKeyboardGetInfo(uint32_t resource, void *info)
{
	ARIEL_CALL_HOT("%u, %p", resource, info);
	if (!info)
		return IME_ERROR_INVALID_ADDRESS;
	pthread_mutex_lock(&g_mx);
	bool any = any_keyboard();
	pthread_mutex_unlock(&g_mx);
	return any ? IME_ERROR_NO_RESOURCE_ID : IME_ERROR_NOT_OPENED;
}

/* ---- Update, both ---- */

int sceImeUpdate(void *handler)
{
	ARIEL_CALL_HOT("%p", handler);
	pthread_mutex_lock(&g_mx);
	struct ime_panel *pn = &g_panel;
	if (!pn->open && !any_keyboard()) {
		pthread_mutex_unlock(&g_mx);
		return IME_ERROR_NOT_OPENED;
	}
	if (!handler) {
		pthread_mutex_unlock(&g_mx);
		return IME_ERROR_INVALID_HANDLER;
	}
#if IME_MUTATION == 11
	if (!pn->open) {
#else
	if (!pn->open || (void *)pn->param.handler != handler) {
#endif
		pthread_mutex_unlock(&g_mx);
		return 0;
	}
	const uint32_t generation = pn->generation;
	if (!pn->ended) {
		live_block_take();
		if (panel_same(generation) && !pn->ended)
			answer_take();
	}
	ime_handler_fn call = (ime_handler_fn)handler;
	while (panel_same(generation) && pn->q_count) {
		struct ime_event e = pn->queue[pn->q_head];
		pn->q_head = (pn->q_head + 1) % IME_QUEUE;
		pn->q_count--;
		void *arg = pn->param.arg;
#if IME_MUTATION == 14
		call(arg, &e);
#else
		pthread_mutex_unlock(&g_mx);
		call(arg, &e);
		pthread_mutex_lock(&g_mx);
#endif
	}
	pthread_mutex_unlock(&g_mx);
	return 0;
}
