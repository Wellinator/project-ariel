// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceIme's panel (libs/ime.c) against research/libSceIme-spec.md.
 * The test plays the launcher on the dialog page (libs/dialog_page.h, kind 2: its launcher helpers
 * ariel_dialog_page_map, ariel_dialog_page_init, ariel_dialog_edit_write, ariel_dialog_set_read,
 * ariel_dialog_answer, on a second mapping of the same memfd) and the title (a handler and text
 * filters, called back by sceImeUpdate). The expected answers are the facts of
 * research/clean-room/misc-ime.md (the clean-room specification of 2026-12-21, which cites their
 * sources); the page's rules (the request, the live and set blocks, the stops) are
 * Ariel's (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 1, 5A). The named stops run in forked
 * children whose exit code is the stand-in ariel_stop's 7. Run by `make -C system check`, also
 * against ime.c built with IME_MUTATION 1..19, each of which must fail here (a deadlocked mutant is
 * ended by an alarm that reports it). Exit 0 = every expectation held.
 */
#define _GNU_SOURCE
#include <signal.h>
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
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

void ariel_ime_dialog_page_setup(void);
int sceImeDialogInit(const void *param, const void *extended);
int sceImeOpen(const void *param, const void *extended);
int sceImeClose(void);
int sceImeGetPanelSize(const void *param, uint32_t *width, uint32_t *height);
void sceImeParamInit(void *param);
int sceImeSetCaret(const void *caret);
int sceImeSetText(const uint16_t *text, uint32_t length);
int sceImeSetTextGeometry(uint32_t mode, const void *geometry);
int sceImeUpdate(void *handler);

/* research/clean-room/misc-ime.md */
#define BUSY            ((int)0x80bc0001u)
#define NOT_OPENED      ((int)0x80bc0002u)
#define INVALID_TEXT    ((int)0x80bc0006u)
#define BAD_USER        ((int)0x80bc0010u)
#define BAD_TYPE        ((int)0x80bc0011u)
#define BAD_ENTER       ((int)0x80bc0013u)
#define BAD_METHOD      ((int)0x80bc0014u)
#define BAD_OPTION      ((int)0x80bc0015u)
#define BAD_MAX         ((int)0x80bc0016u)
#define BAD_BUFFER      ((int)0x80bc0017u)
#define BAD_POSX        ((int)0x80bc0018u)
#define BAD_POSY        ((int)0x80bc0019u)
#define BAD_HALIGN      ((int)0x80bc001au)
#define BAD_VALIGN      ((int)0x80bc001bu)
#define BAD_EXTENDED    ((int)0x80bc001cu)
#define BAD_WORK        ((int)0x80bc0020u)
#define BAD_HANDLER     ((int)0x80bc0022u)
#define BAD_PARAM       ((int)0x80bc0030u)
#define BAD_ADDRESS     ((int)0x80bc0031u)
#define BAD_RESERVED    ((int)0x80bc0032u)
#define EV_OPEN 0
#define EV_TEXT 1
#define EV_CARET 2
#define EV_CLOSE 4
#define EV_ENTER 5

/* SceTypes.hpp:1270-1372 */
struct edit_text {
	uint16_t *str;
	uint32_t caret_index, area_num;
	struct { uint32_t mode, index; int32_t length; } area[4];
};
struct event {
	uint32_t id;
	union {
		struct { float x, y; uint32_t w, h; } rect;
		struct edit_text text;
		uint32_t caret_move;
		uint64_t reserved[8];
	} p;
};
typedef int32_t (*filter_fn)(uint16_t *, uint32_t *, const uint16_t *, uint32_t);
typedef void (*handler_fn)(void *, const struct event *);
struct param {
	int32_t user_id;
	uint32_t type;
	uint64_t supported_languages;
	uint32_t enter_label, input_method;
	filter_fn filter;
	uint32_t option, max_text_length;
	uint16_t *input_text_buffer;
	float posx, posy;
	uint32_t horizontal_alignment, vertical_alignment;
	void *work, *arg;
	handler_fn handler;
	int8_t reserved[8];
};
struct extended {
	uint32_t option;
	uint8_t colors[9][4];
	uint32_t priority;
	const char *dict;
	void *ext_filter;
	uint32_t disable_device, ext_keyboard_mode;
	int8_t reserved[60];
};
struct caret { float x, y; uint32_t height, index; };
_Static_assert(sizeof(struct param) == 96, "96");
_Static_assert(offsetof(struct event, p) == 8, "8");
_Static_assert(offsetof(struct extended, reserved) == 72, "72");

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}
static void on_alarm(int sig)
{
	(void)sig;
	/* a new line first: the stdout buffer may end mid-line, and the Makefile counts lines starting [bad] */
	static const char m[] = "\n[bad] timeout: the library deadlocked (a callback made with its lock held?)\n";
	if (write(1, m, sizeof m - 1) < 0) {
	}
	_exit(1);
}

static uint32_t u16(uint16_t *b, const char *s)
{
	uint32_t i = 0;
	for (; s[i]; i++)
		b[i] = (uint8_t)s[i];
	b[i] = 0;
	return i;
}
static int u16is(const uint16_t *b, const char *s)
{
	size_t i = 0;
	for (; s[i]; i++)
		if (b[i] != (uint8_t)s[i])
			return 0;
	return b[i] == 0;
}
static int u16eq(const uint16_t *b, uint32_t n, const char *s)
{
	if (strlen(s) != n)
		return 0;
	for (uint32_t i = 0; i < n; i++)
		if (b[i] != (uint8_t)s[i])
			return 0;
	return 1;
}

/* the title's handler: every event recorded, the text it points at copied, and a call back into
 * the library (it takes the library's lock: a library calling with its lock held deadlocks) */
#define MAXEV 64
static struct { struct event ev; void *arg; char text[64]; int reenter; } g_ev[MAXEV];
static int g_nev;
static void handler(void *arg, const struct event *e)
{
	if (g_nev == MAXEV)
		return;
	g_ev[g_nev].ev = *e;
	g_ev[g_nev].arg = arg;
	g_ev[g_nev].text[0] = 0;
	if (e->id == EV_TEXT || e->id == EV_ENTER || e->id == EV_CLOSE) {
		int i = 0;
		for (; i < 63 && e->p.text.str && e->p.text.str[i]; i++)
			g_ev[g_nev].text[i] = (char)e->p.text.str[i];
		g_ev[g_nev].text[i] = 0;
	}
	struct { float x, y; uint32_t w, h; } geo = { 0, 0, 10, 10 };
	g_ev[g_nev].reenter = sceImeSetTextGeometry(1, &geo);
	g_nev++;
}
static void other_handler(void *arg, const struct event *e) { (void)arg; (void)e; g_nev += 100; }

/* the launcher's side */
static struct ariel_dialog_page *g_l;
static int make_page(void)
{
	int fd = memfd_create("ariel-ime-panel-test", 0);
	if (fd < 0)
		return -1;
	g_l = ariel_dialog_page_map(fd);
	if (!g_l)
		return -1;
	ariel_dialog_page_init(g_l);
	char v[16];
	snprintf(v, sizeof v, "%d", fd);
	setenv(ARIEL_DIALOG_FD_ENV, v, 1);
	ariel_ime_dialog_page_setup();
	return fd;
}
static void edit(uint32_t req, const char *s, uint32_t caret)
{
	uint16_t t[64];
	uint32_t n = u16(t, s);
	ariel_dialog_edit_write(g_l, req, t, n, caret);
}
static void answer(uint32_t req, uint32_t end, const char *s)
{
	uint16_t t[64];
	uint32_t n = u16(t, s);
	ariel_dialog_answer(g_l, req, end, t, n);
}
/* the set block as the launcher reads it: its text, caret and count */
static int set_is(const char *what, uint32_t req, const char *s, uint32_t caret)
{
	uint16_t t[ARIEL_DIALOG_TEXT_MAX];
	uint32_t seq = 0, r = 0, n = 0, c = 0;
	char w[160];
	snprintf(w, sizeof w, "%s: the set block whole", what);
	expect(w, ariel_dialog_set_read(g_l, &seq, &r, t, &n, &c), 1);
	snprintf(w, sizeof w, "%s: set_req", what);
	expect(w, r, req);
	snprintf(w, sizeof w, "%s: set text", what);
	expect(w, u16eq(t, n, s), 1);
	snprintf(w, sizeof w, "%s: set_caret", what);
	expect(w, c, caret);
	return (int)seq;
}
static uint32_t set_seq(void) { return __atomic_load_n(&g_l->set_seq, __ATOMIC_ACQUIRE); }

static int update(void)
{
	g_nev = 0;
	int r = sceImeUpdate((void *)handler);
	expect("Update answers 0", r, 0);
	return g_nev;
}
static void expect_text(const char *what, int i, uint32_t id, uint32_t index, int32_t length, uint32_t caret,
			const char *text, void *work)
{
	char w[160];
	snprintf(w, sizeof w, "%s: event id", what);
	expect(w, g_ev[i].ev.id, id);
	snprintf(w, sizeof w, "%s: index", what);
	expect(w, g_ev[i].ev.p.text.area[0].index, index);
	snprintf(w, sizeof w, "%s: length", what);
	expect(w, g_ev[i].ev.p.text.area[0].length, length);
	snprintf(w, sizeof w, "%s: area mode Edit, one area", what);
	expect(w, g_ev[i].ev.p.text.area[0].mode * 16 + g_ev[i].ev.p.text.area_num, 0x11);
	snprintf(w, sizeof w, "%s: caret_index", what);
	expect(w, g_ev[i].ev.p.text.caret_index, caret);
	snprintf(w, sizeof w, "%s: str is work", what);
	expect(w, g_ev[i].ev.p.text.str == work, 1);
	snprintf(w, sizeof w, "%s: the text", what);
	expect(w, strcmp(g_ev[i].text, text) == 0, 1);
	snprintf(w, sizeof w, "%s: the handler could call back into the library", what);
	expect(w, g_ev[i].reenter, 0);
}

static uint16_t g_buf[16], g_work[16];
static void good(struct param *p)
{
	memset(p, 0, sizeof *p);
	u16(g_buf, "Hi");
	memset(g_work, 0xaa, sizeof g_work);
	p->type = 0;
	p->enter_label = 2;
	p->max_text_length = 8;
	p->input_text_buffer = g_buf;
	p->posx = 10;
	p->posy = 20;
	p->work = g_work;
	p->arg = (void *)0x1234;
	p->handler = handler;
}

/* filters: upper case; refuse (writing a decoy output); call back SetCaret meanwhile */
static int32_t f_upper(uint16_t *out, uint32_t *len, const uint16_t *src, uint32_t n)
{
	if (src[n] != 0)
		return 1;               /* the source text NUL-terminated */
	for (uint32_t i = 0; i < n; i++)
		out[i] = src[i] >= 'a' && src[i] <= 'z' ? (uint16_t)(src[i] - 32) : src[i];
	*len = n;
	return 0;
}
static int32_t f_refuse(uint16_t *out, uint32_t *len, const uint16_t *src, uint32_t n)
{
	(void)src;
	(void)n;
	out[0] = 'X';
	out[1] = 'X';
	*len = 2;
	return 1;
}
static int32_t f_setcaret(uint16_t *out, uint32_t *len, const uint16_t *src, uint32_t n)
{
	struct caret c = { 0, 0, 0, 0 };
	sceImeSetCaret(&c);
	memcpy(out, src, n * sizeof *src);
	*len = n;
	return 0;
}

/* the title sets the caret where it already is: the edit is dropped all the same */
static int32_t f_samecaret(uint16_t *out, uint32_t *len, const uint16_t *src, uint32_t n)
{
	struct caret c = { 0, 0, 0, 2 };
	sceImeSetCaret(&c);
	memcpy(out, src, n * sizeof *src);
	*len = n;
	return 0;
}

/* children that must stop the run (ariel_stop, exit 7) */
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
static void stop_no_page(void)
{
	struct param p;
	unsetenv(ARIEL_DIALOG_FD_ENV);
	ariel_ime_dialog_page_setup();
	good(&p);
	if (sceImeOpen(NULL, NULL) != BAD_ADDRESS)          /* the parameter errors first */
		_exit(3);
	sceImeOpen(&p, NULL);
}
static void open_answered(uint32_t end)
{
	struct param p;
	make_page();
	good(&p);
	if (sceImeOpen(&p, NULL) != 0)
		_exit(3);
	answer(__atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE), end, "");
	sceImeUpdate((void *)handler);
}
static void stop_refused(void) { open_answered(ARIEL_DLG_END_REFUSED); }
static void stop_unknown_end(void) { open_answered(9); }
static void stop_dialog_then_panel(void)
{
	struct param p;
	make_page();
	good(&p);
	if (sceImeDialogInit(&p, NULL) != 0)                /* the dialog's param: the same 96 bytes */
		_exit(3);
	sceImeOpen(&p, NULL);
}
static void stop_panel_then_dialog(void)
{
	struct param p;
	make_page();
	good(&p);
	if (sceImeOpen(&p, NULL) != 0)
		_exit(3);
	sceImeDialogInit(&p, NULL);
}
/* the multiline option: the launcher's keyboard has no multiline mode (D5b), a named stop after
 * the open checks (an invalid text still answers first) */
static void stop_multiline(void)
{
	static const uint16_t lone[] = { 'a', 0xdc00, 0 };
	struct param p;
	make_page();
	good(&p);
	p.option = 1;
	p.input_text_buffer = (uint16_t *)lone;
	if (sceImeOpen(&p, NULL) != INVALID_TEXT)           /* the errors first */
		_exit(3);
	good(&p);
	p.option = 1;
	sceImeOpen(&p, NULL);
}

/* ---- both sides joined: the launcher's own rules (shell/launcher/dialog_host.h, osk.h) and a title
 * that handles the panel as title E does (its handler read offline, research/libSceIme-spec.md,
 * "The first UpdateText"): the first UpdateText after Open is only answered with SetCaret(the title's
 * own caret), its text not taken; a later one gives the title its text and caret; UpdateCaret moves the
 * title's caret by one; both are answered with SetCaret(the title's caret). ---- */
static struct dlg_host g_host;
static struct osk g_osk;
static struct {
	int first;                      /* set by Open, cleared by the first UpdateText */
	uint32_t len, caret;
	uint16_t text[16];
	int race;                       /* the launcher types once more before the title's next SetCaret */
} g_t;

/* one of the launcher's 10 ms turns: poll, the pad's action (-1: none), the live block */
static void turn(int act)
{
	dlg_host_poll(&g_host, g_l, &g_osk);
	if (act >= 0)
		osk_act(&g_osk, (enum osk_act)act, 0);
	dlg_host_live(&g_host, g_l, &g_osk);
}
static void title_handler(void *arg, const struct event *e)
{
	struct caret c = { 0, 0, 10, 0 };
	(void)arg;
	if (e->id == EV_OPEN) {
		g_t.first = 1;
		return;
	}
	if (e->id == EV_TEXT && g_t.first) {
		g_t.first = 0;
	} else if (e->id == EV_TEXT) {
		g_t.len = 0;
		for (; e->p.text.str[g_t.len] && g_t.len < 15; g_t.len++)
			g_t.text[g_t.len] = e->p.text.str[g_t.len];
		g_t.caret = e->p.text.caret_index;
		if (g_t.race) {
			g_t.race = 0;
			turn(OSK_TYPE_PRESS);
		}
	} else if (e->id == EV_CARET) {
		if (e->p.caret_move == 1)
			g_t.caret -= g_t.caret > 0;
		else
			g_t.caret += g_t.caret < g_t.len;
	} else {
		return;
	}
	c.index = g_t.caret;
	sceImeSetCaret(&c);
}
static void title_frame(void) { sceImeUpdate((void *)title_handler); }
static void title_open(struct param *p, const char *s)
{
	good(p);
	g_t.len = g_t.caret = u16(g_t.text, s);
	u16(g_buf, s);
	p->handler = title_handler;
	expect("joined: Open", sceImeOpen(p, NULL), 0);
	turn(-1);
	title_frame();
	turn(-1);
}
static void joined_is(const char *what, const char *s, uint32_t caret)
{
	char w[160];
	snprintf(w, sizeof w, "joined: %s: the keyboard's text", what);
	expect(w, u16eq(g_osk.text, g_osk.len, s), 1);
	snprintf(w, sizeof w, "joined: %s: the keyboard's cursor", what);
	expect(w, g_osk.caret, caret);
	snprintf(w, sizeof w, "joined: %s: the title's text", what);
	expect(w, u16eq(g_t.text, g_t.len, s), 1);
	snprintf(w, sizeof w, "joined: %s: the title's caret", what);
	expect(w, g_t.caret, caret);
}
static void test_joined(void)
{
	struct param p;
	dlg_host_init(&g_host, DLG_SHOWS_KEYBOARD, 0);
	/* an empty field, a letter, the title's frame, another letter (the focus starts on q; w at its right) */
	title_open(&p, "");
	turn(OSK_TYPE_PRESS);
	title_frame();
	turn(OSK_RIGHT);
	joined_is("the first letter", "q", 1);
	turn(OSK_TYPE_PRESS);
	title_frame();
	turn(-1);
	joined_is("the second letter", "qw", 2);
	/* the cursor moved by the player */
	turn(OSK_CURSOR_LEFT);
	title_frame();
	turn(OSK_TYPE_PRESS);
	title_frame();
	turn(-1);
	joined_is("a letter after the cursor moved left", "qww", 2);
	sceImeClose();
	turn(-1);
	/* a field with text */
	title_open(&p, "Hi");
	turn(OSK_TYPE_PRESS);
	title_frame();
	turn(-1);
	joined_is("a letter after given text", "Hiq", 3);
	/* a letter typed while the title handles the one before it */
	g_t.race = 1;
	turn(OSK_TYPE_PRESS);
	title_frame();
	turn(-1);
	title_frame();
	turn(-1);
	joined_is("a letter typed during the title's handler", "Hiqqq", 5);
	sceImeClose();
	turn(-1);
}

int main(void)
{
	struct param p;
	struct extended x;
	uint32_t w = 0, h = 0;

	signal(SIGALRM, on_alarm);
	alarm(10);
	if (make_page() < 0) {
		printf("[bad] the test's page cannot be made\n");
		return 1;
	}
	/* kind 2's blocks at their place (the page grew after them with kinds 3 and 4, 2026-11-25) */
	expect("the page with kind 2's blocks (dialog_page.h)", offsetof(struct ariel_dialog_page, edit_seq), 8236);
	expect("kind 2's set block ends where kinds 3 and 4 begin",
	       offsetof(struct ariel_dialog_page, set) + sizeof(((struct ariel_dialog_page *)0)->set) ==
	               offsetof(struct ariel_dialog_page, user), 1);

	/* sceImeParamInit */
	memset(&p, 0xcc, sizeof p);
	sceImeParamInit(&p);
	expect("ParamInit: user_id -1", p.user_id, -1);
	int zero = 1;
	for (size_t i = 4; i < sizeof p; i++)
		if (((uint8_t *)&p)[i])
			zero = 0;
	expect("ParamInit: the other 92 bytes zeroed", zero, 1);
	sceImeParamInit(NULL);

	/* sceImeGetPanelSize */
	good(&p);
	expect("GetPanelSize(NULL param)", sceImeGetPanelSize(NULL, &w, &h), BAD_ADDRESS);
	expect("GetPanelSize(NULL width)", sceImeGetPanelSize(&p, NULL, &h), BAD_ADDRESS);
	expect("GetPanelSize(NULL height)", sceImeGetPanelSize(&p, &w, NULL), BAD_ADDRESS);
	p.type = 5;
	expect("GetPanelSize type 5", sceImeGetPanelSize(&p, &w, &h), BAD_TYPE);
	p.type = 0;
	p.option = 0x400;
	expect("GetPanelSize option 0x400 (outside 0x7bff)", sceImeGetPanelSize(&p, &w, &h), BAD_OPTION);
	p.option = 0;
	expect("GetPanelSize", sceImeGetPanelSize(&p, &w, &h), 0);
	expect("... 793 wide", w, 793);
	expect("... 408 high", h, 408);
	p.type = 4;
	sceImeGetPanelSize(&p, &w, &h);
	expect("... number type 370 x 402", w * 1000 + h, 370402);
	p.type = 1;
	p.option = 0x4000;
	sceImeGetPanelSize(&p, &w, &h);
	expect("... over 2K doubled", w * 10000 + h, 15860816);

	/* nothing open */
	expect("Close, nothing open", sceImeClose(), NOT_OPENED);
	expect("Update(NULL), nothing open (measured)", sceImeUpdate(NULL), NOT_OPENED);
	expect("Update, nothing open", sceImeUpdate((void *)handler), NOT_OPENED);
	expect("SetText, nothing open", sceImeSetText(g_buf, 2), NOT_OPENED);
	struct caret c0 = { 0, 0, 0, 0 };
	expect("SetCaret, nothing open", sceImeSetCaret(&c0), NOT_OPENED);
	expect("SetTextGeometry, nothing open", sceImeSetTextGeometry(1, &c0), NOT_OPENED);

	/* sceImeOpen's errors in the order of research/clean-room/misc-ime.md: every field bad, then
	 * each fixed in turn shows the next error */
	static const uint16_t lone[] = { 'a', 0xdc00, 0 }, brk[] = { 'a', '\n', 'b', 0 };
	uint8_t odd_work[40] __attribute__((aligned(4)));
	expect("Open(NULL)", sceImeOpen(NULL, NULL), BAD_ADDRESS);
	memset(&p, 0, sizeof p);
	memset(&x, 0, sizeof x);
	p.user_id = -1;
	p.type = 5;
	p.enter_label = 4;
	p.input_method = 1;
	p.option = 0x8000;
	p.max_text_length = 0;
	p.posx = -1;
	p.posy = 1080;
	p.horizontal_alignment = 3;
	p.vertical_alignment = 3;
	x.priority = 4;
	x.reserved[59] = 1;
	p.reserved[7] = 1;
	expect("Open: user -1 first", sceImeOpen(&p, &x), BAD_USER);
	p.user_id = 0x1001;
	expect("Open: type 5", sceImeOpen(&p, &x), BAD_TYPE);
	p.type = 4;
	expect("Open: enter label 4", sceImeOpen(&p, &x), BAD_ENTER);
	p.enter_label = 3;
	expect("Open: input method 1", sceImeOpen(&p, &x), BAD_METHOD);
	p.input_method = 0;
	expect("Open: option 0x8000", sceImeOpen(&p, &x), BAD_OPTION);
	p.option = 0;
	expect("Open: max 0", sceImeOpen(&p, &x), BAD_MAX);
	p.max_text_length = 2049;
	expect("Open: max 2049", sceImeOpen(&p, &x), BAD_MAX);
	p.max_text_length = 8;
	expect("Open: no buffer", sceImeOpen(&p, &x), BAD_BUFFER);
	p.input_text_buffer = (uint16_t *)lone;
	expect("Open: posx -1", sceImeOpen(&p, &x), BAD_POSX);
	p.posx = 1920;
	expect("Open: posx 1920", sceImeOpen(&p, &x), BAD_POSX);
	p.posx = 1919;
	expect("Open: posy 1080", sceImeOpen(&p, &x), BAD_POSY);
	p.posy = 0;
	expect("Open: halign 3", sceImeOpen(&p, &x), BAD_HALIGN);
	p.horizontal_alignment = 2;
	expect("Open: valign 3", sceImeOpen(&p, &x), BAD_VALIGN);
	p.vertical_alignment = 2;
	expect("Open: extended priority 4", sceImeOpen(&p, &x), BAD_EXTENDED);
	x.priority = 3;
	expect("Open: extended reserved", sceImeOpen(&p, &x), BAD_EXTENDED);
	x.reserved[59] = 0;
	expect("Open: no work", sceImeOpen(&p, &x), BAD_WORK);
	p.work = odd_work + 2;
	expect("Open: work not 4-aligned", sceImeOpen(&p, &x), BAD_WORK);
	p.work = odd_work;
	expect("Open: no handler", sceImeOpen(&p, &x), BAD_HANDLER);
	p.handler = handler;
	expect("Open: reserved", sceImeOpen(&p, &x), BAD_RESERVED);
	p.reserved[7] = 0;
	expect("Open: a lone low surrogate", sceImeOpen(&p, &x), INVALID_TEXT);
	p.input_text_buffer = (uint16_t *)brk;
	expect("Open: a line break without the multiline option", sceImeOpen(&p, &x), INVALID_TEXT);
	p.option = 0x4000;
	p.posx = 3839;
	p.posy = 2159;
	expect("... the over-2K bounds, the break still refused", sceImeOpen(&p, &x), INVALID_TEXT);
	expect("... no request on the page", g_l->req_seq, 0);

	/* a valid Open */
	good(&p);
	expect("Open", sceImeOpen(&p, NULL), 0);
	uint32_t req = __atomic_load_n(&g_l->req_seq, __ATOMIC_ACQUIRE);
	expect("... request 2", req, 2);
	expect("... kind 2 (panel)", g_l->kind, ARIEL_DLG_KIND_PANEL);
	expect("... max", g_l->max, 8);
	expect("... enter label as given", g_l->enter, 2);
	expect("... the text", u16eq(g_l->text, g_l->text_len, "Hi"), 1);
	expect("... inputTextBuffer synced", u16is(g_buf, "Hi"), 1);
	expect("... work holds the text (SyncBuffers)", u16is(g_work, "Hi"), 1);
	expect("Open again", sceImeOpen(&p, NULL), BUSY);
	expect("Update(NULL), a panel open", sceImeUpdate(NULL), BAD_HANDLER);
	g_nev = 0;
	expect("Update(another handler)", sceImeUpdate((void *)other_handler), 0);
	expect("... nothing delivered to it", g_nev, 0);
	expect("Update: two events", update(), 2);
	expect("... Open", g_ev[0].ev.id, EV_OPEN);
	expect("... Open's arg", (long long)(uintptr_t)g_ev[0].arg, 0x1234);
	expect("... rect x, y", (long long)(g_ev[0].ev.p.rect.x * 1000 + g_ev[0].ev.p.rect.y), 10020);
	expect("... rect 793 x 408", g_ev[0].ev.p.rect.w * 1000 + g_ev[0].ev.p.rect.h, 793408);
	expect_text("the first UpdateText, nothing typed", 1, EV_TEXT, 2, 0, 2, "Hi", g_work);
	expect("Update again: none", update(), 0);

	/* live edits (ComputeEditDelta, :175-186; QueueText, :149-158; SyncBuffers, :140-147) */
	edit(req, "Hxi", 2);
	expect("an insertion: one event", update(), 1);
	expect_text("insertion", 0, EV_TEXT, 1, 1, 2, "Hxi", g_work);
	expect("... inputTextBuffer", u16is(g_buf, "Hxi"), 1);
	expect("... work", u16is(g_work, "Hxi"), 1);
	expect("the same live block again: none", update(), 0);
	edit(req, "Hi", 1);
	expect("a deletion: one event", update(), 1);
	expect_text("deletion", 0, EV_TEXT, 1, -1, 1, "Hi", g_work);
	edit(req, "Ho", 2);
	expect("a replacement: one event", update(), 1);
	expect_text("replacement", 0, EV_TEXT, 1, 0, 2, "Ho", g_work);
	edit(req + 2, "stale", 5);
	expect("a live block of another request: none", update(), 0);
	expect("... the text kept", u16is(g_buf, "Ho"), 1);
	const uint32_t s0 = set_seq();

	/* caret moves: one UpdateCaret per unit (QueueCaretSteps, :161-168; directions :71-72) */
	edit(req, "Ho", 0);
	expect("caret 2 -> 0: two events", update(), 2);
	expect("... UpdateCaret left", g_ev[0].ev.id * 10 + g_ev[0].ev.p.caret_move, 21);
	expect("... UpdateCaret left again", g_ev[1].ev.id * 10 + g_ev[1].ev.p.caret_move, 21);
	edit(req, "Ho", 1);
	expect("caret 0 -> 1: one event", update(), 1);
	expect("... UpdateCaret right", g_ev[0].ev.id * 10 + g_ev[0].ev.p.caret_move, 22);
	expect("... no set block written for the launcher's own state", set_seq(), s0);

	/* a torn live copy: skipped while the count is odd, taken once it is even (Ariel's rule) */
	uint32_t es = __atomic_load_n(&g_l->edit_seq, __ATOMIC_RELAXED);
	__atomic_store_n(&g_l->edit_seq, es + 1, __ATOMIC_RELEASE);
	g_l->edit_req = req;
	g_l->edit_len = 3;
	g_l->edit_caret = 3;
	u16(g_l->edit, "Zap");
	expect("a live block being written: none", update(), 0);
	expect("... the text kept", u16is(g_buf, "Ho"), 1);
	__atomic_store_n(&g_l->edit_seq, es + 2, __ATOMIC_RELEASE);
	expect("... once whole: one event", update(), 1);
	expect_text("the whole block", 0, EV_TEXT, 0, 1, 3, "Zap", g_work);

	/* line breaks dropped without the multiline option (research/clean-room/misc-ime.md) */
	edit(req, "Za\np", 4);
	expect("a line break only: no event", update(), 0);
	expect("... the text kept", u16is(g_buf, "Zap"), 1);
	set_is("the dropped break", req, "Zap", 3);

	/* the cut at max without splitting a surrogate pair */
	edit(req, "abcdefghij", 10);
	expect("10 units, max 8: one event", update(), 1);
	expect_text("cut", 0, EV_TEXT, 0, 5, 8, "abcdefgh", g_work);
	set_is("the cut", req, "abcdefgh", 8);
	uint16_t sp[9];
	u16(sp, "abcdefg");
	sp[7] = 0xd83d;
	sp[8] = 0xde00;
	ariel_dialog_edit_write(g_l, req, sp, 9, 9);
	expect("a pair across max: one event", update(), 1);
	expect_text("pair cut", 0, EV_TEXT, 7, -1, 7, "abcdefg", g_work);

	/* sceImeSetText: no event, the set block */
	uint16_t t[32];
	expect("SetText(NULL)", sceImeSetText(NULL, 4), BAD_ADDRESS);
	expect("SetText, a lone low surrogate", sceImeSetText(lone, 2), INVALID_TEXT);
	expect("SetText, a line break", sceImeSetText(brk, 3), INVALID_TEXT);
	u16(t, "xyzw");
	expect("SetText, length 2", sceImeSetText(t, 2), 0);
	expect("... the buffers", u16is(g_buf, "xy") && u16is(g_work, "xy"), 1);
	set_is("SetText", req, "xy", 2);
	u16(t, "abcdefghijk");
	expect("SetText, length 100: cut at max", sceImeSetText(t, 100), 0);
	set_is("SetText cut at max", req, "abcdefgh", 2);
	expect("... no event", update(), 0);
	u16(t, "new");
	expect("SetText, shorter", sceImeSetText(t, 3), 0);

	/* sceImeSetCaret */
	struct caret c = { 0, 0, 0, 9 };
	expect("SetCaret(NULL)", sceImeSetCaret(NULL), BAD_ADDRESS);
	c.index = 4;
	expect("SetCaret past the text", sceImeSetCaret(&c), BAD_PARAM);
	c.index = 1;
	expect("SetCaret 1", sceImeSetCaret(&c), 0);
	set_is("SetCaret", req, "new", 1);
	expect("... no event", update(), 0);
	const uint32_t s1 = set_seq();
	expect("SetCaret where it is", sceImeSetCaret(&c), 0);
	expect("SetText, the text it has", sceImeSetText(t, 3), 0);
	expect("... no set block: nothing changed", set_seq(), s1);
	expect("SetTextGeometry(NULL)", sceImeSetTextGeometry(1, NULL), BAD_ADDRESS);
	expect("SetTextGeometry", sceImeSetTextGeometry(1, &c), 0);

	/* Done: the final text, then PressEnter; the panel stays open */
	answer(req, ARIEL_DLG_END_OK, "done!");
	expect("Done: two events", update(), 2);
	expect_text("Done's text", 0, EV_TEXT, 0, 2, 1, "done!", g_work);
	expect_text("PressEnter", 1, EV_ENTER, 1, 0, 1, "done!", g_work);
	expect("... the buffer", u16is(g_buf, "done!"), 1);
	expect("Update after Done: none", update(), 0);
	expect("Close", sceImeClose(), 0);
	expect("... an ended panel's Close writes no abort_seq", g_l->abort_seq, 0);
	expect("Update after Close (nothing open)", sceImeUpdate((void *)handler), NOT_OPENED);
	expect("Close again", sceImeClose(), NOT_OPENED);

	/* Close: PressClose, the buffer kept */
	good(&p);
	p.option = 0x4000;
	p.posx = 2000;
	expect("Open, over 2K", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	expect("... request 4", req, 4);
	expect("... Open and the first UpdateText", update(), 2);
	expect("... rect 1586 x 816", g_ev[0].ev.p.rect.w * 10000 + g_ev[0].ev.p.rect.h, 15860816);
	expect("... a live block of the last panel: none", update(), 0);
	answer(req, ARIEL_DLG_END_CANCELED, "");
	expect("Close: one event", update(), 1);
	expect_text("PressClose", 0, EV_CLOSE, 2, 0, 2, "Hi", g_work);
	expect("... the buffer kept", u16is(g_buf, "Hi"), 1);
	expect("Close", sceImeClose(), 0);

	/* sceImeClose while up: abort_seq */
	good(&p);
	expect("Open", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	expect("Close while up", sceImeClose(), 0);
	expect("... abort_seq", g_l->abort_seq, req);

	/* the filter (RunTextFilter, CommitFilteredEdit: :196-219; the note, "Functional") */
	good(&p);
	p.filter = f_upper;
	expect("Open, a filter", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	update();
	edit(req, "Hiab", 4);
	expect("an accepted filter: one event", update(), 1);
	expect_text("filtered", 0, EV_TEXT, 1, 2, 4, "HIAB", g_work);
	set_is("the filtered text to the launcher", req, "HIAB", 4);
	edit(req, "HIAB", 4);
	expect("the launcher's field equal again: none", update(), 0);
	edit(req, "HIABb", 5);
	edit(req, "HIAB", 4);
	expect("an edit undone before Update: none", update(), 0);
	sceImeClose();
	good(&p);
	p.filter = f_refuse;
	expect("Open, a refusing filter", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	update();
	edit(req, "Hiq", 3);
	expect("a refused filter keeps the edit: one event", update(), 1);
	expect_text("unfiltered", 0, EV_TEXT, 2, 1, 3, "Hiq", g_work);
	sceImeClose();
	good(&p);
	p.filter = f_setcaret;
	expect("Open, a filter that sets the caret", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	update();
	edit(req, "Hiz", 3);
	expect("SetCaret during the filter: the edit dropped, no event", update(), 0);
	expect("... the text kept", u16is(g_buf, "Hi"), 1);
	set_is("... the title's caret to the launcher", req, "Hi", 0);
	sceImeClose();
	good(&p);
	p.filter = f_samecaret;
	expect("Open, a filter that sets the caret it had", sceImeOpen(&p, NULL), 0);
	req = g_l->req_seq;
	update();
	edit(req, "Hiz", 3);
	expect("the same SetCaret during the filter: the edit dropped, no event", update(), 0);
	set_is("... the launcher's field put back", req, "Hi", 2);
	sceImeClose();

	test_joined();

	/* the named stops */
	expect_stop("no page: Open stops", stop_no_page);
	expect_stop("end 3, refused: Update stops", stop_refused);
	expect_stop("an unknown end: Update stops", stop_unknown_end);
	expect_stop("a text field up, then a panel: Open stops", stop_dialog_then_panel);
	expect_stop("a panel up, then a text field: DialogInit stops", stop_panel_then_dialog);
	expect_stop("the multiline option: Open stops (no multiline keyboard, D5b)", stop_multiline);

	printf("[ime_panel] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
