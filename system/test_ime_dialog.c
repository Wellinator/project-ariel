// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/ime_dialog.c against research/libSceImeDialog-spec.md.
 * The test plays the launcher on the dialog page (libs/dialog_page.h, its launcher helpers
 * ariel_dialog_page_map, ariel_dialog_page_init, ariel_dialog_answer, on a second mapping of the
 * same memfd), reads each request as the launcher would and answers it. The expected answers and
 * their sources are research/clean-room/lot6-tests.md, section 4 (rules I1 to I16), beside the page's
 * own rules (sdk/PROPOSAL-ime-dialog-channel.md): the request fields the launcher sees, abort_seq, the
 * order of an answer and a later call. The named stops (decisions a and b: no page, a refused request)
 * are each seen in a forked child whose exit code is the stand-in ariel_stop's 7. Run by `make -C
 * system check`, also against ime_dialog.c built with IME_DIALOG_MUTATION 1..17, each of which must
 * fail the check of the rule it breaks: 1 the text not written, 2 a cancel writes the buffer, 3 max
 * 2049 accepted, 4 finished without an answer, 5 Abort and 6 Term do not tell the launcher, 7 the
 * enter label not passed, 8 no page and 9 a refused request do not stop, 10 GetResult with no dialog
 * NOT_OPENED, 11 no NUL, 12 the initial text not cut at its NUL, 13 the buffer checked before the
 * max, 14 the reserved bytes left as they were, 15 only GetStatus takes the answer, 16 any answer
 * taken whatever its seq, 17 Init accepted over a finished dialog. Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "dialog_page.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

void ariel_ime_dialog_page_setup(void);
int sceImeDialogInit(const void *param, const void *extended);
int sceImeDialogGetStatus(void);
int sceImeDialogGetResult(void *result);
int sceImeDialogAbort(void);
int sceImeDialogTerm(void);
int sceImeDialogGetPanelSizeExtended(const void *param, const void *extended, uint32_t *width, uint32_t *height);

/* states, end states and codes: research/clean-room/lot6-tests.md, section 4 */
#define NONE 0
#define RUNNING 1
#define FINISHED 2
#define END_OK 0
#define END_CANCELED 1
#define END_ABORTED 2
#define BUSY            ((int)0x80bc0001u)
#define NOT_OPENED      ((int)0x80bc0002u)
#define NOT_IN_USE      ((int)0x80bc0107u)
#define BAD_MAX         ((int)0x80bc0016u)
#define BAD_BUFFER      ((int)0x80bc0017u)
#define INVALID_ADDRESS ((int)0x80bc0031u)

/* the layouts as libs/ime_dialog.c asserts them */
struct param {
	int32_t user_id;
	uint32_t type;
	uint64_t supported_languages;
	uint32_t enter_label;
	uint32_t input_method;
	void *filter;
	uint32_t option;
	uint32_t max_text_length;
	uint16_t *input_text_buffer;
	float posx, posy;
	uint32_t horizontal_alignment, vertical_alignment;
	void *work, *arg, *handler;
	int8_t reserved[8];
};
struct result {
	uint32_t endstatus;
	uint8_t reserved[12];
};
_Static_assert(sizeof(struct param) == 96, "96");
_Static_assert(sizeof(struct result) == 16, "16");

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* a UTF-16 string from ASCII, NUL-terminated, the rest of n units 0xaaaa */
static void u16set(uint16_t *b, size_t n, const char *s)
{
	for (size_t i = 0; i < n; i++)
		b[i] = 0xaaaa;
	size_t i = 0;
	for (; s[i]; i++)
		b[i] = (uint8_t)s[i];
	b[i] = 0;
}
static int u16is(const uint16_t *b, const char *s)
{
	size_t i = 0;
	for (; s[i]; i++)
		if (b[i] != (uint8_t)s[i])
			return 0;
	return b[i] == 0;
}

/* the launcher's side: a fresh page with its header, passed in ARIEL_DIALOG_FD, the runtime set up */
static struct ariel_dialog_page *g_l;           /* the launcher's own mapping */
static int make_page(int with_header)
{
	int fd = memfd_create("ariel-dialog-test", 0);
	if (fd < 0)
		return -1;
	g_l = ariel_dialog_page_map(fd);
	if (!g_l)
		return -1;
	if (with_header)
		ariel_dialog_page_init(g_l);
	char v[16];
	snprintf(v, sizeof v, "%d", fd);
	setenv(ARIEL_DIALOG_FD_ENV, v, 1);
	ariel_ime_dialog_page_setup();
	return fd;
}

/* the launcher reads the request: req_seq even, the one wanted, and the fields */
static void see_request(const char *what, uint32_t seq, uint32_t max, int32_t enter, const char *text)
{
	char w[160];
	uint32_t s = __atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE);
	snprintf(w, sizeof w, "%s: req_seq", what);
	expect(w, s, seq);
	snprintf(w, sizeof w, "%s: kind", what);
	expect(w, g_l->kind, ARIEL_DLG_KIND_TEXT);
	snprintf(w, sizeof w, "%s: max", what);
	expect(w, g_l->max, max);
	snprintf(w, sizeof w, "%s: enter", what);
	expect(w, g_l->enter, enter);
	snprintf(w, sizeof w, "%s: text_len", what);
	expect(w, g_l->text_len, (long long)strlen(text));
	int same = 1;
	for (size_t i = 0; text[i]; i++)
		if (g_l->text[i] != (uint8_t)text[i])
			same = 0;
	snprintf(w, sizeof w, "%s: text", what);
	expect(w, same, 1);
}

static void answer(uint32_t seq, uint32_t end, const char *text)
{
	uint16_t t[64];
	size_t n = strlen(text);
	for (size_t i = 0; i < n; i++)
		t[i] = (uint8_t)text[i];
	ariel_dialog_answer(g_l, seq, end, t, (uint32_t)n);
}

/* ---- the rules I1 to I16 of research/clean-room/lot6-tests.md, section 4. A message starts with the
 * rule it checks: `check` finds the rule each IME_DIALOG_MUTATION breaks by it ---- */

/* a text by its units: the helpers above take ASCII only */
struct text { const uint16_t *u; uint32_t n; };
#define TEXT(literal) ((struct text){ literal, sizeof(literal) / sizeof(uint16_t) - 1 })

/* a title's text field: the buffer, longer than any max used here, and a copy of what it held */
#define ROOM 48
#define OLD 0x5bd1                              /* in the buffer where no text was put */
struct field {
	struct param p;
	uint16_t buf[ROOM], was[ROOM];
};

static uint32_t req_now(void) { return __atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE); }
static uint32_t abort_now(void) { return __atomic_load_n(&g_l->abort_seq, __ATOMIC_ACQUIRE); }

/* the field ready to open: `initial` and a NUL, then OLD */
static void set_field(struct field *f, uint32_t max, uint32_t enter, struct text initial)
{
	memset(f, 0, sizeof *f);
	for (int i = 0; i < ROOM; i++)
		f->buf[i] = OLD;
	memcpy(f->buf, initial.u, initial.n * sizeof *initial.u);
	f->buf[initial.n] = 0;
	memcpy(f->was, f->buf, sizeof f->was);
	f->p.user_id = 0x10000000;
	f->p.enter_label = enter;
	f->p.max_text_length = max;
	f->p.input_text_buffer = f->buf;
}

/* opens it and checks that one request reached the page; the request's seq */
static uint32_t open_field(struct field *f, const void *extended)
{
	uint32_t before = req_now();
	expect("I5: Init opens the dialog", sceImeDialogInit(&f->p, extended), 0);
	expect("I5: one request", req_now(), before + 2);
	return req_now();
}
static void open_plain(struct field *f)
{
	set_field(f, 20, 0, TEXT(u"Harbour"));
	open_field(f, NULL);
}

static void reply(uint32_t seq, uint32_t end, struct text typed)
{
	ariel_dialog_answer(g_l, seq, end, typed.u, typed.n);
}

/* every unit of the buffer: `typed` and its NUL over what was there, or (typed.u NULL) as it was */
static int buffer_holds(const struct field *f, struct text typed)
{
	uint16_t want[ROOM];
	memcpy(want, f->was, sizeof want);
	if (typed.u) {
		memcpy(want, typed.u, typed.n * sizeof *typed.u);
		want[typed.n] = 0;
	}
	return !memcmp(want, f->buf, sizeof want);
}
static const struct text KEPT = { NULL, 0 };

/* GetResult over a filled record: 0, the end state, and the 12 reserved bytes zeroed */
static void result_is(const char *rule, uint32_t end)
{
	static const uint8_t zero[12];
	struct result r;
	char what[128];
	memset(&r, 0xc3, sizeof r);
	snprintf(what, sizeof what, "%s: GetResult", rule);
	expect(what, sceImeDialogGetResult(&r), 0);
	snprintf(what, sizeof what, "%s: the end state", rule);
	expect(what, r.endstatus, end);
	snprintf(what, sizeof what, "%s: the reserved bytes are 0", rule);
	expect(what, memcmp(r.reserved, zero, sizeof zero) == 0, 1);
}

/* I4: a refused Init answers its code, opens nothing and asks the launcher for nothing */
static void refused_inits(void)
{
	struct field f;
	set_field(&f, 20, 0, TEXT(u"refused"));
	static const struct { const char *what; uint32_t max; int buffer, want; } row[] = {
		{ "I4: max 0", 0, 1, BAD_MAX },
		{ "I4: max 2049, the first above the limit", 2049, 1, BAD_MAX },
		{ "I4: max 0xffffffff", UINT32_MAX, 1, BAD_MAX },
		{ "I4: a null buffer", 20, 0, BAD_BUFFER },
		{ "I4: a null buffer at the longest max", 2048, 0, BAD_BUFFER },
		{ "I4: max 0 and a null buffer: the max first", 0, 0, BAD_MAX },
		{ "I4: max 2049 and a null buffer: the max first", 2049, 0, BAD_MAX },
	};
	uint32_t seq = req_now();
	expect("I4: a null parameter", sceImeDialogInit(NULL, NULL), INVALID_ADDRESS);
	for (unsigned k = 0; k < sizeof row / sizeof *row; k++) {
		f.p.max_text_length = row[k].max;
		f.p.input_text_buffer = row[k].buffer ? f.buf : NULL;
		expect(row[k].what, sceImeDialogInit(&f.p, NULL), row[k].want);
		expect("I4: no dialog opened", sceImeDialogGetStatus(), NONE);
	}
	expect("I4: no request reached the page", req_now(), seq);
	expect("I4: the buffer untouched", buffer_holds(&f, KEPT), 1);
}

/* I5: what the request carries, by units. Each case is closed again */
static void requests(const void *extended)
{
	/* a unit above 0xff (U+3042, U+0416) and a surrogate pair (U+1F6F0) */
	static const struct { const char *what; struct text initial; uint32_t max, enter, want; } row[] = {
		{ "I5: a text shorter than max", TEXT(u"\u3042b\U0001F6F0\u0416"), 11, 3, 5 },
		{ "I5: a text exactly max long", TEXT(u"\u0416quay9"), 6, 1, 6 },
		{ "I5: a text longer than max, cut there", TEXT(u"pilot\u3042boats"), 7, 0, 7 },
		{ "I5: an empty text", TEXT(u""), 4, 2, 0 },
		{ "I5: units after the NUL are not sent", TEXT(u"dock\0\u0416rest"), 16, 0x80000001u, 4 },
	};
	struct field f;
	for (unsigned k = 0; k < sizeof row / sizeof *row; k++) {
		set_field(&f, row[k].max, row[k].enter, row[k].initial);
		open_field(&f, extended);
		expect("I5: a text field", g_l->kind, ARIEL_DLG_KIND_TEXT);
		expect("I5: max", g_l->max, row[k].max);
		expect("I5: the enter label", (uint32_t)g_l->enter, row[k].enter);
		expect(row[k].what, g_l->text_len, row[k].want);
		expect("I5: the units", memcmp(g_l->text, row[k].initial.u, row[k].want * 2) == 0, 1);
		expect("I5: running", sceImeDialogGetStatus(), RUNNING);
		expect("I5: the title's buffer is only read", buffer_holds(&f, KEPT), 1);
		sceImeDialogTerm();
	}
	/* the same through the ASCII helpers */
	uint16_t plain[24];
	u16set(plain, 24, "north");
	f.p.max_text_length = 12;
	f.p.enter_label = 2;
	f.p.input_text_buffer = plain;
	uint32_t next = req_now() + 2;
	expect("I5: Init, an ASCII text", sceImeDialogInit(&f.p, extended), 0);
	see_request("I5: an ASCII text", next, 12, 2, "north");
	answer(next, ARIEL_DLG_END_OK, "nor'west");
	expect("I8: an ASCII answer", sceImeDialogGetStatus() == FINISHED && u16is(plain, "nor'west"), 1);
	expect("I11: close it", sceImeDialogTerm(), 0);
}

/* I7: nothing answered, nothing waited for. 400 polls in under a second: a call that waited even one
 * 10 ms look of the launcher's would take four */
static void unanswered(void)
{
	struct field f;
	struct timespec t0, t1;
	int running = 0;
	open_plain(&f);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int k = 0; k < 400; k++)
		running += sceImeDialogGetStatus() == RUNNING;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	expect("I7: unanswered, every poll says RUNNING", running, 400);
	expect("I7: and none waits", (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 < 1000, 1);
	expect("I7: the buffer untouched", buffer_holds(&f, KEPT), 1);
	expect("I7: close it", sceImeDialogTerm(), 0);
	expect("I12: Term tells the launcher to close the keyboard", abort_now(), req_now());
}

/* I8, I10, I13: the launcher's answers */
static void answers(void)
{
	static const struct { const char *rule; struct text typed; } ok[] = {
		{ "I8: a shorter text", TEXT(u"\u0416x") },             /* over "Harbour": a missing NUL shows */
		{ "I8: a longer text", TEXT(u"\U0001F6F0 \u3042nchor bay") },
		{ "I8: a text exactly max long", TEXT(u"twenty units to fill") },
		{ "I10: an empty text", TEXT(u"") },                    /* rank 6: one emulator's */
	};
	struct field f;
	char what[96];
	for (unsigned k = 0; k < sizeof ok / sizeof *ok; k++) {
		open_plain(&f);
		reply(req_now(), ARIEL_DLG_END_OK, ok[k].typed);
		snprintf(what, sizeof what, "%s: FINISHED", ok[k].rule);
		expect(what, sceImeDialogGetStatus(), FINISHED);
		snprintf(what, sizeof what, "%s: the text, its NUL, nothing after", ok[k].rule);
		expect(what, buffer_holds(&f, ok[k].typed), 1);
		result_is(ok[k].rule, END_OK);
		result_is(ok[k].rule, END_OK);          /* the result stays until Term */
		expect("I11: Term closes it", sceImeDialogTerm(), 0);
	}
	open_plain(&f);
	reply(req_now(), ARIEL_DLG_END_CANCELED, TEXT(u""));
	expect("I13: cancelled: FINISHED", sceImeDialogGetStatus(), FINISHED);
	expect("I13: cancelled: the buffer kept", buffer_holds(&f, KEPT), 1);
	result_is("I13: cancelled", END_CANCELED);
	expect("I13: close it", sceImeDialogTerm(), 0);
}

/* every call in every state (I1 to I3, I6, I7, I11, I12, I14): its answer, the state it leaves, whether
 * it tells the launcher to close the keyboard. The four answers marked Q1 are rank 6 and contradicted:
 * one emulator's, where another answers otherwise and nothing is measured (section 12, Q1) */
enum { IDLE, OPEN, DONE_OK, DONE_CANCELED, DONE_ABORTED, STATES };
enum { INIT, STATUS, RESULT, RESULT_NULL, ABORT, TERM, CALLS };
static void grid(void)
{
	static const char *const state_name[STATES] = { "no dialog", "running", "answered OK", "cancelled", "aborted" };
	static const char *const call_name[CALLS] = { "Init", "GetStatus", "GetResult", "GetResult null", "Abort", "Term" };
	struct cell { const char *rule; int want, after, tells; };
	static const struct cell idle[CALLS] = {
		[STATUS] = { "I1", NONE, NONE, 0 },
		[RESULT] = { "I2", NOT_IN_USE, NONE, 0 },
		[RESULT_NULL] = { "I3", NOT_OPENED, NONE, 0 },
		[ABORT] = { "I2", NOT_IN_USE, NONE, 0 },
		[TERM] = { "I2", NOT_IN_USE, NONE, 0 },
	};
	static const struct cell running[CALLS] = {
		[INIT] = { "I6", BUSY, RUNNING, 0 },
		[STATUS] = { "I7", RUNNING, RUNNING, 0 },
		[RESULT] = { "I7", NOT_OPENED, RUNNING, 0 },            /* Q1 */
		[RESULT_NULL] = { "I7", NOT_OPENED, RUNNING, 0 },
		[ABORT] = { "I14", 0, FINISHED, 1 },
		[TERM] = { "I12", 0, NONE, 1 },                         /* Q1 */
	};
	static const struct cell done[CALLS] = {
		[INIT] = { "I6", BUSY, FINISHED, 0 },
		[STATUS] = { "I8", FINISHED, FINISHED, 0 },
		[RESULT] = { "I8", 0, FINISHED, 0 },
		[RESULT_NULL] = { "I3", NOT_OPENED, FINISHED, 0 },      /* Q1 */
		[ABORT] = { "I11", NOT_OPENED, FINISHED, 0 },           /* Q1 */
		[TERM] = { "I11", 0, NONE, 0 },
	};
	for (int s = 0; s < STATES; s++)
		for (int c = 0; c < CALLS; c++) {
			const struct cell *w = s == IDLE ? &idle[c] : s == OPEN ? &running[c] : &done[c];
			if (!w->rule)
				continue;               /* Init with no dialog: requests() */
			struct field f, second;
			struct result r;
			char what[128];
			memset(&r, 0xc3, sizeof r);
			if (s != IDLE)
				open_plain(&f);
			if (s == DONE_OK)
				reply(req_now(), ARIEL_DLG_END_OK, TEXT(u"grid"));
			if (s == DONE_CANCELED)
				reply(req_now(), ARIEL_DLG_END_CANCELED, TEXT(u""));
			if (s == DONE_ABORTED)
				sceImeDialogAbort();
			sceImeDialogGetStatus();        /* the answer, if any, is taken before the call */
			set_field(&second, 9, 1, TEXT(u"second"));
			uint32_t seq = req_now(), told = abort_now();
			int got = c == INIT ? sceImeDialogInit(&second.p, NULL)
				: c == STATUS ? sceImeDialogGetStatus()
				: c == RESULT ? sceImeDialogGetResult(&r)
				: c == RESULT_NULL ? sceImeDialogGetResult(NULL)
				: c == ABORT ? sceImeDialogAbort() : sceImeDialogTerm();
			snprintf(what, sizeof what, "%s: %s, %s", w->rule, state_name[s], call_name[c]);
			expect(what, got, w->want);
			snprintf(what, sizeof what, "%s: %s, %s: the state after", w->rule, state_name[s], call_name[c]);
			expect(what, sceImeDialogGetStatus(), w->after);
			snprintf(what, sizeof what, "%s: %s, %s: abort_seq", w->rule, state_name[s], call_name[c]);
			expect(what, abort_now(), w->tells ? seq : told);
			snprintf(what, sizeof what, "%s: %s, %s: no new request", w->rule, state_name[s], call_name[c]);
			expect(what, req_now(), seq);
			if (c == RESULT && w->want) {
				struct result was;
				memset(&was, 0xc3, sizeof was);
				snprintf(what, sizeof what, "%s: %s, GetResult: nothing written", w->rule, state_name[s]);
				expect(what, memcmp(&r, &was, sizeof r) == 0, 1);
			}
			if (w->after != NONE)
				sceImeDialogTerm();
		}

	/* what follows a call that changed the state */
	struct field f;
	struct result r;
	open_plain(&f);
	expect("I14: Abort", sceImeDialogAbort(), 0);
	result_is("I14: aborted", END_ABORTED);
	expect("I14: the buffer kept", buffer_holds(&f, KEPT), 1);
	expect("I14: a second Abort", sceImeDialogAbort(), NOT_OPENED);
	expect("I11: Term", sceImeDialogTerm(), 0);
	expect("I11: a second Term", sceImeDialogTerm(), NOT_IN_USE);
	open_plain(&f);
	expect("I12: Term while running", sceImeDialogTerm(), 0);
	expect("I12: then GetResult", sceImeDialogGetResult(&r), NOT_IN_USE);
	expect("I12: the buffer kept", buffer_holds(&f, KEPT), 1);
}

/* I9: the answer is on the page, and the title's next call takes it, whichever of the four it is */
static void next_call_takes(void)
{
	static const char *const name[4] = { "GetStatus", "GetResult", "Abort", "Term" };
	const struct text typed = TEXT(u"\u3042ft");
	for (int c = 0; c < 4; c++) {
		struct field f;
		struct result r;
		char what[96];
		open_plain(&f);
		uint32_t told = abort_now();
		reply(req_now(), ARIEL_DLG_END_OK, typed);
		expect("I9: answered, the buffer waits for the next call", buffer_holds(&f, KEPT), 1);
		int got = c == 0 ? sceImeDialogGetStatus() : c == 1 ? sceImeDialogGetResult(&r)
			: c == 2 ? sceImeDialogAbort() : sceImeDialogTerm();
		snprintf(what, sizeof what, "I9: %s takes the answer", name[c]);
		expect(what, got, c == 0 ? FINISHED : c == 2 ? NOT_OPENED : 0);
		snprintf(what, sizeof what, "I9: %s: the text is in the buffer", name[c]);
		expect(what, buffer_holds(&f, typed), 1);
		snprintf(what, sizeof what, "I9: %s: abort_seq not raised", name[c]);
		expect(what, abort_now(), told);
		if (c == 3) {
			expect("I9: Term: no dialog", sceImeDialogGetStatus(), NONE);
			continue;
		}
		result_is("I9: taken", END_OK);
		sceImeDialogTerm();
	}
}

/* I15, I16: answers that are not the open dialog's */
static void stray_answers(void)
{
	struct field f, g;
	open_plain(&f);
	uint32_t older = req_now();
	sceImeDialogTerm();
	open_plain(&g);
	reply(older, ARIEL_DLG_END_OK, TEXT(u"for the first"));
	expect("I16: an older request's answer: still RUNNING", sceImeDialogGetStatus(), RUNNING);
	expect("I16: and its text goes nowhere", buffer_holds(&f, KEPT) && buffer_holds(&g, KEPT), 1);
	reply(req_now(), ARIEL_DLG_END_OK, TEXT(u"mine"));
	expect("I16: its own answer finishes it", sceImeDialogGetStatus() == FINISHED && buffer_holds(&g, TEXT(u"mine")), 1);
	sceImeDialogTerm();

	open_plain(&f);
	expect("I15: Abort", sceImeDialogAbort(), 0);
	expect("I14: Abort tells the launcher to close the keyboard", abort_now(), req_now());
	reply(req_now(), ARIEL_DLG_END_OK, TEXT(u"too late"));
	expect("I15: the late answer changes no state", sceImeDialogGetStatus(), FINISHED);
	result_is("I15: still aborted", END_ABORTED);
	expect("I15: the late answer is not in the buffer", buffer_holds(&f, KEPT), 1);
	sceImeDialogTerm();
}

/* a child that must stop the run (ariel_stop, exit 7) */
static void expect_stop(const char *what, void (*body)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		body();
		printf("[child] %s: returned with no stop\n", what);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	expect(what, WIFEXITED(st) ? WEXITSTATUS(st) : -1, 7);
}

/* a valid field of at most 6 units for the children that must stop */
static struct param g_cp;
static void child_param(void)
{
	static uint16_t text[16];
	u16set(text, 16, "stop");
	g_cp = (struct param){ .user_id = 0x10000000, .max_text_length = 6, .input_text_buffer = text };
}
/* decision a: no page. The parameter errors still answer first (they come before the dialog opens) */
static void no_page_body(void)
{
	child_param();
	if (sceImeDialogInit(NULL, NULL) != INVALID_ADDRESS)
		_exit(3);
	sceImeDialogInit(&g_cp, NULL);
}
static void stop_unset(void) { unsetenv(ARIEL_DIALOG_FD_ENV); ariel_ime_dialog_page_setup(); no_page_body(); }
static void stop_not_number(void) { setenv(ARIEL_DIALOG_FD_ENV, "abc", 1); ariel_ime_dialog_page_setup(); no_page_body(); }
static void stop_not_open(void) { setenv(ARIEL_DIALOG_FD_ENV, "4000", 1); ariel_ime_dialog_page_setup(); no_page_body(); }
static void stop_no_magic(void) { make_page(0); no_page_body(); }
/* decision b and the launcher's broken answers: GetStatus after the answer */
static void answered_body(uint32_t end, const char *text)
{
	make_page(1);
	child_param();
	if (sceImeDialogInit(&g_cp, NULL) != 0)
		_exit(3);
	answer(__atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE), end, text);
	sceImeDialogGetStatus();
}
static void stop_refused(void) { answered_body(ARIEL_DLG_END_REFUSED, ""); }
static void stop_unknown_end(void) { answered_body(5, ""); }
static void stop_too_long(void) { answered_body(ARIEL_DLG_END_OK, "7 units"); }

int main(void)
{
	/* for the kept checks: a parameter that lacks only its max and its buffer, an extended one unread */
	struct param pa = { .user_id = 0x10000000 };
	static uint64_t ext[32];

	/* the page: ARIEL_DIALOG_FD read once and unset (the title never sees it) */
	if (make_page(1) < 0) {
		printf("[bad] the test's page cannot be made\n");
		return 1;
	}
	expect("ARIEL_DIALOG_FD unset after the setup", getenv(ARIEL_DIALOG_FD_ENV) == NULL, 1);

	expect("I1: at the start, no dialog", sceImeDialogGetStatus(), NONE);
	/* these two first: a library that keeps an ended dialog from the launcher is stopped by the page's own
	 * guard (one dialog at a time) at the next Init, so their checks must come before many dialogs */
	unanswered();
	stray_answers();
	refused_inits();
	requests(ext);
	answers();
	grid();
	next_call_takes();
	/* a page the launcher made anew: its counts start again */
	expect("fixture: a second page", make_page(1) >= 0, 1);
	expect("fixture: no request on it", req_now(), 0);
	answers();

	/* the longest field: 2048 is accepted (rule I4) */
	static uint16_t big[2049];
	for (int i = 0; i < 2048; i++)
		big[i] = 'a' + i % 26;
	big[2048] = 0;
	pa.max_text_length = 2048;
	pa.input_text_buffer = big;
	expect("Init, max 2048", sceImeDialogInit(&pa, NULL), 0);
	expect("... text_len 2048", g_l->text_len, 2048);
	expect("... the last unit", g_l->text[2047], 'a' + 2047 % 26);
	expect("Term", sceImeDialogTerm(), 0);

	/* GetPanelSizeExtended: the panel's size is one emulator's assumption, unmeasured */
	uint32_t w = 0, h = 0;
	expect("GetPanelSizeExtended", sceImeDialogGetPanelSizeExtended(NULL, NULL, &w, &h), 0);
	expect("... width", w, 1920);
	expect("... height", h, 1080);
	expect("GetPanelSizeExtended, null outputs", sceImeDialogGetPanelSizeExtended(&pa, ext, NULL, NULL), 0);

	/* the named stops (decisions a and b) */
	expect_stop("no ARIEL_DIALOG_FD: Init stops", stop_unset);
	expect_stop("ARIEL_DIALOG_FD not a number: Init stops", stop_not_number);
	expect_stop("ARIEL_DIALOG_FD not open: Init stops", stop_not_open);
	expect_stop("a page with no magic: Init stops", stop_no_magic);
	expect_stop("end 3, refused: GetStatus stops", stop_refused);
	expect_stop("an unknown end: GetStatus stops", stop_unknown_end);
	expect_stop("an answer longer than max: GetStatus stops", stop_too_long);

	printf("[ime_dialog] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
