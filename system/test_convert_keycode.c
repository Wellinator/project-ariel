// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceConvertKeycode (libs/convert_keycode.c; research/clean-room/final-sweep.md 3.1
 * and its "Decided" note, research/clean-room/lot4.md 4). A keyboard type is a number here.
 *
 * GetVirtualKeycode: the check order, Ariel's SDK field choice, the answer of all 256 key codes on type 4
 * (k_vk below, written out from Chromium's files and not read from the library's table), the named stop
 * of a key code with no row and of every other type, availability. Its control runs the same checks on
 * five defective stand-ins (the US table for every type; no availability rule; a key code with no row
 * answered 255; a key outside the US 104 stopped although the table has it; type 37 with type 38's SDK
 * limits), each of which must show faults. The Y/Z swap of types 2, 3 and 12 cannot be observed while
 * those types stop.
 *
 * GetCharacter: the check order, letters / digits / punctuation with Shift and Caps Lock, the keypad with
 * and without Num Lock, Num Lock and the modifiers 0 on every type, past the table 0, the answer of all
 * 256 key codes with no lock and no modifier (k_ch below), the IME-mode bit ignored (title F's call, key
 * codes 0-0x8f), the AltGr stop, every other type's stop, availability. GetImeKeyboardType: a null
 * output, Ariel's user answered type 4, any other user a named stop. Their control: eight defective
 * GetCharacter stand-ins (Caps Lock on every key; the keypad ignoring Num Lock; a key outside the 104
 * answered from the table; a control-code key answered 0; 0x65 taken as outside the 104; 0x32 taken as
 * inside; AltGr ignored; type 37 as above) and one GetImeKeyboardType stand-in (every user answered 4).
 *
 * Every call runs in a child process: a stop ends the child, not the test, and the parent reads the
 * answer, the written value and any stop line from a pipe.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "convert_keycode_base.h"     /* the outside_answered stand-in */

struct ariel_process g_ariel;
uint64_t ariel_process_start_us(void) { return 0; }
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why)
{
	printf("[stop] %s\n", why);
	fflush(stdout);
	_exit(7);
}
static const char *g_title_id;
const char *ariel_title_id(void) { return g_title_id; }

int sceConvertKeycodeGetVirtualKeycode(uint16_t keycode, uint32_t type, uint16_t *vk);
int sceConvertKeycodeGetCharacter(uint16_t keycode, uint32_t state, uint32_t type, uint16_t *character);
int sceConvertKeycodeGetImeKeyboardType(int32_t user, uint32_t *type);

#define E_ADDR ((int)0x80BC0031u)
#define E_TYPE ((int)0x80BC001Du)
#define UNTOUCHED 0x1234

typedef int (*vk_fn)(uint16_t, uint32_t, uint16_t *);

/* the process parameters' two SDK fields (+0x10 PS4, +0x14 PS5) and the title id */
static uint8_t g_pp[0x40];
static void title(const char *id, uint32_t ps4_sdk, uint32_t ps5_sdk)
{
	g_title_id = id;
	memcpy(g_pp + 0x10, &ps4_sdk, 4);
	memcpy(g_pp + 0x14, &ps5_sdk, 4);
	g_ariel.procparam = g_pp;
}
/* title E's own fields */
static void title_e(void) { title("PPSA00000", 0x11090001u, 0x08000041u); }

struct answer {
	int stopped;            /* the child stopped the run (exit 7) */
	int ret;
	unsigned out;           /* the output word after the call */
	int null_out;           /* the call was given a null output */
	char stop[200];         /* the stop line, when stopped */
};

/* runs body(ctx) in a child: it prints "R <ret> <out>"; a stop ends the child with exit 7 */
static struct answer child(void (*body)(void *), void *ctx, int null_out)
{
	struct answer a = { 0 };
	int p[2];
	if (pipe(p))
		abort();
	fflush(stdout);
	pid_t c = fork();
	if (c == 0) {
		close(p[0]);
		dup2(p[1], 1);
		body(ctx);
		fflush(stdout);
		_exit(0);
	}
	close(p[1]);
	char buf[4096];
	size_t n = 0;
	ssize_t k;
	while (n < sizeof buf - 1 && (k = read(p[0], buf + n, sizeof buf - 1 - n)) > 0)
		n += (size_t)k;
	buf[n] = 0;
	close(p[0]);
	int st = 0;
	waitpid(c, &st, 0);
	a.null_out = null_out;
	a.stopped = WIFEXITED(st) && WEXITSTATUS(st) == 7;
	const char *s = strstr(buf, "[stop] ");
	if (s) {
		size_t m = strcspn(s, "\n");
		snprintf(a.stop, sizeof a.stop, "%.*s", (int)m, s);
	}
	const char *r = strstr(buf, "\nR ");
	r = r ? r + 1 : (strncmp(buf, "R ", 2) == 0 ? buf : NULL);
	if (r)
		sscanf(r, "R %d %u", &a.ret, &a.out);
	else
		a.ret = 0x7fffffff;
	return a;
}

struct vk_ctx { vk_fn fn; uint16_t key; uint32_t type; int null_out; };
static void vk_body(void *p)
{
	struct vk_ctx *c = p;
	uint16_t out = UNTOUCHED;
	int r = c->fn(c->key, c->type, c->null_out ? NULL : &out);
	printf("R %d %u\n", r, out);
}

static struct answer call(vk_fn fn, uint16_t key, uint32_t type, int null_out)
{
	struct vk_ctx c = { fn, key, type, null_out };
	return child(vk_body, &c, null_out);
}

static int g_checks, g_bad, g_quiet;
static int g_faults;
static void fault(const char *what, uint16_t key, uint32_t type, const char *got)
{
	g_faults++;
	if (!g_quiet)
		printf("[bad] %s (key %#x, type %u): %s\n", what, key, type, got);
}

/* an answer of 0 with this value written */
static void want_vk(vk_fn fn, const char *what, uint16_t key, uint32_t type, unsigned vk)
{
	struct answer a = call(fn, key, type, 0);
	char got[600];
	g_checks++;
	if (a.stopped || a.ret != 0 || a.out != vk) {
		snprintf(got, sizeof got, "stopped %d, ret %#x, out %u, want 0 and %u %s", a.stopped,
			 (unsigned)a.ret, a.out, vk, a.stop);
		fault(what, key, type, got);
	}
}

/* an error, nothing written */
static void want_err(vk_fn fn, const char *what, uint16_t key, uint32_t type, int err, int null_out)
{
	struct answer a = call(fn, key, type, null_out);
	char got[600];
	g_checks++;
	if (a.stopped || a.ret != err || (!null_out && a.out != UNTOUCHED)) {
		snprintf(got, sizeof got, "stopped %d, ret %#x, out %#x, want %#x and nothing written %s",
			 a.stopped, (unsigned)a.ret, a.out, (unsigned)err, a.stop);
		fault(what, key, type, got);
	}
}

/* a named stop, the whole line compared */
static void want_stop_line(vk_fn fn, const char *what, uint16_t key, uint32_t type, const char *want)
{
	struct answer a = call(fn, key, type, 0);
	char got[600];
	g_checks++;
	if (!a.stopped || strcmp(a.stop, want) != 0) {
		snprintf(got, sizeof got, "stopped %d (\"%s\"), ret %#x, out %u; want \"%s\"", a.stopped,
			 a.stop, (unsigned)a.ret, a.out, want);
		fault(what, key, type, got);
	}
}

/* the named stop of a type with no source for its layout */
static void want_stop(vk_fn fn, const char *what, uint16_t key, uint32_t type)
{
	char want[200];
	snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetVirtualKeycode: keyboard type %u: no source for "
		 "its layout yet", type);
	want_stop_line(fn, what, key, type, want);
}

/* the 256 answers of type 4: Windows virtual keys by USB usage, taken by a script from Chromium's
 * dom_us_layout_data.h and keyboard_codes_posix.h (commit dd0eee7), not from the library's header.
 * NOVK: Chromium has no row, a named stop. */
#define NOVK 0xffff
static const uint16_t k_vk[256] = {
	/* 00 */ NOVK, NOVK, NOVK, NOVK, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c,
	/* 10 */ 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x31, 0x32,
	/* 20 */ 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x30, 0x0d, 0x1b, 0x08, 0x09, 0x20, 0xbd, 0xbb, 0xdb,
	/* 30 */ 0xdd, 0xdc, NOVK, 0xba, 0xde, 0xc0, 0xbc, 0xbe, 0xbf, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75,
	/* 40 */ 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x2c, 0x91, 0x13, 0x2d, 0x24, 0x21, 0x2e, 0x23, 0x22, 0x27,
	/* 50 */ 0x25, 0x28, 0x26, 0x90, 0x6f, 0x6a, 0x6d, 0x6b, 0x0d, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67,
	/* 60 */ 0x68, 0x69, 0x60, 0x6e, 0xe2, 0x5d, NOVK, NOVK, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83,
	/* 70 */ 0x84, 0x85, 0x86, 0x87, 0x2b, 0x2f, NOVK, 0x29, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, 0xad,
	/* 80 */ 0xaf, 0xae, NOVK, NOVK, NOVK, 0xbc, NOVK, 0xe2, 0x15, 0xdc, 0x1c, 0x1d, NOVK, NOVK, NOVK, NOVK,
	/* 90 */ 0x15, 0x19, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, 0x03, NOVK, NOVK, NOVK, NOVK,
	/* a0 */ NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK,
	/* b0 */ NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, 0x08, NOVK, NOVK, NOVK, NOVK,
	/* c0 */ NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK,
	/* d0 */ NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, 0x0c, 0x0c, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK,
	/* e0 */ 0xa2, 0xa0, 0xa4, 0x5b, 0xa3, 0xa1, 0xa5, 0x5c, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK,
	/* f0 */ NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK, NOVK,
};

static int vk_faults(vk_fn fn)
{
	g_faults = 0;
	title_e();

	/* the checks, in order: a null output first, then the type's range, nothing written */
	want_err(fn, "null output", 0x04, 4, E_ADDR, 1);
	want_err(fn, "null output before the type", 0x04, 0, E_ADDR, 1);
	want_err(fn, "null output, type 40", 0x04, 40, E_ADDR, 1);
	want_err(fn, "type 0", 0x04, 0, E_TYPE, 0);
	want_err(fn, "type 40", 0x04, 40, E_TYPE, 0);
	want_err(fn, "type 0xffffffff", 0x04, 0xffffffffu, E_TYPE, 0);

	/* type 4, the one table: every letter and digit by rule, then every key code from the list
	 * (Windows virtual-key values, learn.microsoft.com "Virtual-Key Codes") */
	for (unsigned k = 0x04; k <= 0x1d; k++)
		want_vk(fn, "US letter", (uint16_t)k, 4, 'A' + (k - 0x04));
	for (unsigned k = 0x1e; k <= 0x26; k++)
		want_vk(fn, "US digit", (uint16_t)k, 4, '1' + (k - 0x1e));
	/* the whole table, and past it */
	for (unsigned k = 0; k < 256; k++) {
		if (k_vk[k] != NOVK) {
			want_vk(fn, "US", (uint16_t)k, 4, k_vk[k]);
			continue;
		}
		char want[200];
		snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetVirtualKeycode: key code 0x%02x has no "
			 "virtual key in the US table: no source for its value", k);
		want_stop_line(fn, "no row", (uint16_t)k, 4, want);
	}
	want_vk(fn, "past the table", 0x100, 4, 255);
	want_vk(fn, "past the table", 0xffff, 4, 255);

	/* every other type stops by number; past the table it answers 255 with no stop */
	for (uint32_t t = 1; t <= 39; t++)
		if (t != 4) {
			want_stop(fn, "type with no source", 0x04, t);
			want_vk(fn, "type with no source, past the table", 0x100, t, 255);
		}
	want_stop(fn, "type 2, the Y key", 0x1c, 2);

	/* the Y/Z swap's layouts (2, 3, 12) all stop, at any SDK; US is never swapped */
	title("PPSA00000", 0xffffffffu, 0x03ffffffu);
	want_vk(fn, "US, old PS5 SDK: not swapped", 0x1c, 4, 'Y');
	want_vk(fn, "US, old PS5 SDK: not swapped", 0x1d, 4, 'Z');
	want_stop(fn, "type 2, old SDK: still stops", 0x1c, 2);
	want_stop(fn, "type 3, old SDK: still stops", 0x1c, 3);
	want_stop(fn, "type 12, old SDK: still stops", 0x1c, 12);

	/* availability (lot4.md 4), a PS5 title; an available type with no source stops */
	title("PPSA00000", 0, 0x05ffffffu);
	want_stop(fn, "PS5: type 31 available", 0x04, 31);
	want_stop(fn, "PS5 SDK below 0x06000000: type 37 available", 0x04, 37);
	want_err(fn, "PS5 SDK below 0x06000000: type 38 refused", 0x04, 38, E_TYPE, 0);
	want_err(fn, "PS5 SDK below 0x06000000: type 39 refused", 0x04, 39, E_TYPE, 0);
	want_err(fn, "refused before the table's end", 0x100, 38, E_TYPE, 0);
	title("PPSA00000", 0, 0x06000000u);
	want_stop(fn, "PS5 SDK 0x06000000: type 38 available", 0x04, 38);
	title("PPSA00000", 0, 0x07ffffffu);
	want_err(fn, "PS5 SDK below 0x08000000: type 39 refused", 0x04, 39, E_TYPE, 0);
	title("PPSA00000", 0, 0x08000000u);
	want_stop(fn, "PS5 SDK 0x08000000: type 39 available", 0x04, 39);
	/* a PS4 title */
	title("CUSA12345", 0x04ffffffu, 0xffffffffu);
	want_err(fn, "PS4 SDK below 0x05000000: type 31 refused", 0x04, 31, E_TYPE, 0);
	want_err(fn, "PS4 SDK below 0x05000000: type 37 refused", 0x04, 37, E_TYPE, 0);
	want_stop(fn, "PS4 SDK below 0x05000000: type 30 available", 0x04, 30);
	want_vk(fn, "PS4 SDK below 0x05000000: US", 0x04, 4, 'A');
	title("CUSA12345", 0x05000000u, 0);
	want_stop(fn, "PS4 SDK 0x05000000: type 31 available", 0x04, 31);
	want_stop(fn, "PS4 SDK 0x05000000: type 37 available", 0x04, 37);
	want_err(fn, "PS4 SDK 0x05000000: type 38 refused", 0x04, 38, E_TYPE, 0);
	title("CUSA12345", 0x0fffffffu, 0xffffffffu);
	want_err(fn, "PS4 SDK below 0x10000000: type 38 refused", 0x04, 38, E_TYPE, 0);
	title("CUSA12345", 0x10000000u, 0);
	want_stop(fn, "PS4 SDK 0x10000000: type 38 available", 0x04, 38);
	title("CUSA12345", 0xffffffffu, 0xffffffffu);
	want_err(fn, "PS4 title: type 39 always refused", 0x04, 39, E_TYPE, 0);
	/* Ariel's field choice: +0x14 for a PS5 title, +0x10 for a PS4 title */
	title("PPSA00000", 0x11090001u, 0x05000000u);
	want_err(fn, "PS5 title reads +0x14, not +0x10", 0x04, 38, E_TYPE, 0);
	title("CUSA12345", 0x04000000u, 0x11090001u);
	want_err(fn, "PS4 title reads +0x10, not +0x14", 0x04, 31, E_TYPE, 0);
	/* "CUSA" exactly, at the start */
	title("cusa12345", 0x04000000u, 0x08000041u);
	want_stop(fn, "lower-case cusa is a PS5 title", 0x04, 31);
	/* no process parameters: SDK 0 */
	g_ariel.procparam = NULL;
	g_title_id = NULL;
	want_err(fn, "no process parameters: type 38 refused", 0x04, 38, E_TYPE, 0);
	want_vk(fn, "no process parameters: US", 0x1c, 4, 'Y');

	title_e();
	return g_faults;
}

/* defective stand-ins */
/* every type answered from the US table (no stop for a type with no source) */
static int base_for_every_layout(uint16_t key, uint32_t type, uint16_t *vk)
{
	return sceConvertKeycodeGetVirtualKeycode(key, type == 0 || type > 39 ? type : 4, vk);
}
/* no availability rule: the call made as for a PS5 title with the newest SDK, so no type is
 * refused */
static int no_availability(uint16_t key, uint32_t type, uint16_t *vk)
{
	title("PPSA00000", 0xffffffffu, 0xffffffffu);
	return sceConvertKeycodeGetVirtualKeycode(key, type, vk);
}
/* a key code with no row answered 255 instead of a stop */
static int no_row_255(uint16_t key, uint32_t type, uint16_t *vk)
{
	if (vk && type == 4 && key < 256 && k_vk[key] == NOVK) {
		*vk = 255;
		return 0;
	}
	return sceConvertKeycodeGetVirtualKeycode(key, type, vk);
}
/* a key outside the US 104 stopped although the table has it (GetCharacter's rule, applied here) */
static int row_outside_104_stops(uint16_t key, uint32_t type, uint16_t *vk)
{
	if (vk && type == 4 && (key == 0x64 || (key > 0x65 && key < 0xe0)))
		ariel_stop("a key outside the 104");
	return sceConvertKeycodeGetVirtualKeycode(key, type, vk);
}
/* type 37 available only when type 38 is, the edge of two rows of the library's table moved by one. A
 * key code past the table asks about nothing but the availability. */
static int type_38_refused(void)
{
	uint16_t unused;
	return sceConvertKeycodeGetVirtualKeycode(0x100, 38, &unused) != 0;
}
static int type_37_as_38(uint16_t key, uint32_t type, uint16_t *vk)
{
	if (vk && type == 37 && type_38_refused())
		return E_TYPE;
	return sceConvertKeycodeGetVirtualKeycode(key, type, vk);
}

/* ---- sceConvertKeycodeGetCharacter ---- */
typedef int (*ch_fn)(uint16_t, uint32_t, uint32_t, uint16_t *);

#define SHIFT 0x200u            /* left Shift (modifier bit 1 << 8) */
#define RSHIFT 0x2000u          /* right Shift (modifier bit 5 << 8) */
#define ALTGR 0x4000u           /* right Alt (modifier bit 6 << 8) */
#define NUM 0x10000u            /* Num Lock LED (bit 0 << 16) */
#define CAPS 0x20000u           /* Caps Lock LED (bit 1 << 16) */
#define IME 0x4000000u          /* IME mode; title F's constant state */
#define ALT_MODE 0x10000000u    /* alternate mode */

struct ch_ctx { ch_fn fn; uint16_t key; uint32_t state, type; int null_out; };
static void ch_body(void *p)
{
	struct ch_ctx *c = p;
	uint16_t out = UNTOUCHED;
	int r = c->fn(c->key, c->state, c->type, c->null_out ? NULL : &out);
	printf("R %d %u\n", r, out);
}
static struct answer ch_call(ch_fn fn, uint16_t key, uint32_t state, uint32_t type, int null_out)
{
	struct ch_ctx c = { fn, key, state, type, null_out };
	return child(ch_body, &c, null_out);
}

static void ch_want(ch_fn fn, const char *what, uint16_t key, uint32_t state, uint32_t type, unsigned ch)
{
	struct answer a = ch_call(fn, key, state, type, 0);
	char got[600];
	g_checks++;
	if (a.stopped || a.ret != 0 || a.out != ch) {
		snprintf(got, sizeof got, "state %#x: stopped %d, ret %#x, out %#x, want 0 and %#x %s", state,
			 a.stopped, (unsigned)a.ret, a.out, ch, a.stop);
		fault(what, key, type, got);
	}
}
static void ch_err(ch_fn fn, const char *what, uint16_t key, uint32_t state, uint32_t type, int err,
		   int null_out)
{
	struct answer a = ch_call(fn, key, state, type, null_out);
	char got[600];
	g_checks++;
	if (a.stopped || a.ret != err || (!null_out && a.out != UNTOUCHED)) {
		snprintf(got, sizeof got, "state %#x: stopped %d, ret %#x, out %#x, want %#x and nothing written %s",
			 state, a.stopped, (unsigned)a.ret, a.out, (unsigned)err, a.stop);
		fault(what, key, type, got);
	}
}
static void ch_stop_line(ch_fn fn, const char *what, uint16_t key, uint32_t state, uint32_t type,
			 const char *want)
{
	struct answer a = ch_call(fn, key, state, type, 0);
	char got[600];
	g_checks++;
	if (!a.stopped || strcmp(a.stop, want) != 0) {
		snprintf(got, sizeof got, "state %#x: stopped %d (\"%s\"), ret %#x, out %#x; want \"%s\"", state,
			 a.stopped, a.stop, (unsigned)a.ret, a.out, want);
		fault(what, key, type, got);
	}
}
static void ch_stop_layout(ch_fn fn, const char *what, uint16_t key, uint32_t type)
{
	char want[200];
	snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetCharacter: keyboard type %u: no source for its "
		 "layout yet", type);
	ch_stop_line(fn, what, key, 0, type, want);
}
static void ch_stop_altgr(ch_fn fn, uint16_t key, uint32_t state)
{
	char want[200];
	snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetCharacter: keyboard type 4, AltGr (state %#x): no "
		 "source for the layout's AltGr layer yet", state);
	ch_stop_line(fn, "AltGr", key, state, 4, want);
}
static void ch_stop_key(ch_fn fn, uint16_t key, uint32_t state, const char *missing)
{
	char want[200];
	snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetCharacter: key code 0x%02x %s", key, missing);
	ch_stop_line(fn, "key code with no answer", key, state, 4, want);
}

/* the 256 answers of type 4 with no lock and no modifier, written by hand from the US keycaps and the
 * HID page's key names. OUT: not on the US 104-key keyboard, a named stop; CTL: a control code, a named
 * stop; 0: no character (the keypad's digits with Num Lock off among them). */
#define OUT 0xfffe
#define CTL 0xfffd
static const uint16_t k_ch[256] = {
	/* 00 */ OUT, OUT, OUT, OUT, 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l',
	/* 10 */ 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '1', '2',
	/* 20 */ '3', '4', '5', '6', '7', '8', '9', '0', CTL, CTL, CTL, CTL, ' ', '-', '=', '[',
	/* 30 */ ']', '\\', OUT, ';', '\'', '`', ',', '.', '/', 0, 0, 0, 0, 0, 0, 0,
	/* 40 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, CTL, 0, 0, 0,
	/* 50 */ 0, 0, 0, 0, '/', '*', '-', '+', CTL, 0, 0, 0, 0, 0, 0, 0,
	/* 60 */ 0, 0, 0, 0, OUT, 0, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* 70 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* 80 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* 90 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* a0 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* b0 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* c0 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* d0 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* e0 */ 0, 0, 0, 0, 0, 0, 0, 0, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
	/* f0 */ OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT, OUT,
};

static int ch_faults(ch_fn fn)
{
	g_faults = 0;
	title_e();

	/* the checks, in order: a null output, the type's range, availability; nothing written */
	ch_err(fn, "null output", 0x04, 0, 4, E_ADDR, 1);
	ch_err(fn, "null output before the type", 0x04, 0, 0, E_ADDR, 1);
	ch_err(fn, "null output, a modifier key", 0xe0, 0, 4, E_ADDR, 1);
	ch_err(fn, "null output, past the table", 0x100, 0, 4, E_ADDR, 1);
	ch_err(fn, "type 0", 0x04, 0, 0, E_TYPE, 0);
	ch_err(fn, "type 40", 0x04, 0, 40, E_TYPE, 0);
	ch_err(fn, "type 0xffffffff", 0x04, 0, 0xffffffffu, E_TYPE, 0);
	ch_err(fn, "type 0 before the Num Lock rule", 0x53, 0, 0, E_TYPE, 0);
	ch_err(fn, "type 40 before the table's end", 0x100, 0, 40, E_TYPE, 0);

	/* letters: shift (either), caps lock, both */
	for (unsigned k = 0x04; k <= 0x1d; k++) {
		unsigned lo = 'a' + (k - 0x04), up = 'A' + (k - 0x04);
		ch_want(fn, "letter", (uint16_t)k, 0, 4, lo);
		ch_want(fn, "letter, Shift", (uint16_t)k, SHIFT, 4, up);
		ch_want(fn, "letter, right Shift", (uint16_t)k, RSHIFT, 4, up);
		ch_want(fn, "letter, Caps Lock", (uint16_t)k, CAPS, 4, up);
		ch_want(fn, "letter, Caps Lock and Shift", (uint16_t)k, CAPS | SHIFT, 4, lo);
	}
	/* digits: caps lock changes nothing */
	static const char shifted_digits[] = "!@#$%^&*()";
	for (unsigned k = 0x1e; k <= 0x27; k++) {
		unsigned d = k == 0x27 ? '0' : '1' + (k - 0x1e), sh = (unsigned char)shifted_digits[k - 0x1e];
		ch_want(fn, "digit", (uint16_t)k, 0, 4, d);
		ch_want(fn, "digit, Shift", (uint16_t)k, SHIFT, 4, sh);
		ch_want(fn, "digit, Caps Lock", (uint16_t)k, CAPS, 4, d);
		ch_want(fn, "digit, Caps Lock and Shift", (uint16_t)k, CAPS | SHIFT, 4, sh);
	}
	/* punctuation (the US layout's keycaps): caps lock changes nothing */
	static const struct { uint16_t key; char lo, up; } punct[] = {
		{ 0x2c, ' ', ' ' }, { 0x2d, '-', '_' }, { 0x2e, '=', '+' }, { 0x2f, '[', '{' },
		{ 0x30, ']', '}' }, { 0x31, '\\', '|' }, { 0x33, ';', ':' }, { 0x34, '\'', '"' },
		{ 0x35, '`', '~' }, { 0x36, ',', '<' }, { 0x37, '.', '>' }, { 0x38, '/', '?' },
	};
	for (unsigned i = 0; i < sizeof punct / sizeof punct[0]; i++) {
		ch_want(fn, "punctuation", punct[i].key, 0, 4, (unsigned char)punct[i].lo);
		ch_want(fn, "punctuation, Shift", punct[i].key, SHIFT, 4, (unsigned char)punct[i].up);
		ch_want(fn, "punctuation, Caps Lock", punct[i].key, CAPS, 4, (unsigned char)punct[i].lo);
		ch_want(fn, "punctuation, Caps Lock and Shift", punct[i].key, CAPS | SHIFT, 4,
			(unsigned char)punct[i].up);
	}
	/* keypad operators: the same in every state */
	static const struct { uint16_t key; char c; } kp_ops[] = {
		{ 0x54, '/' }, { 0x55, '*' }, { 0x56, '-' }, { 0x57, '+' },
	};
	for (unsigned i = 0; i < sizeof kp_ops / sizeof kp_ops[0]; i++) {
		ch_want(fn, "keypad operator", kp_ops[i].key, 0, 4, (unsigned char)kp_ops[i].c);
		ch_want(fn, "keypad operator, Shift", kp_ops[i].key, SHIFT, 4, (unsigned char)kp_ops[i].c);
		ch_want(fn, "keypad operator, Num Lock", kp_ops[i].key, NUM, 4, (unsigned char)kp_ops[i].c);
	}
	/* keypad 1-9, 0, decimal: a character only with Num Lock, shift or not */
	for (unsigned k = 0x59; k <= 0x63; k++) {
		unsigned c = k <= 0x61 ? '1' + (k - 0x59) : k == 0x62 ? '0' : '.';
		ch_want(fn, "keypad, Num Lock off", (uint16_t)k, 0, 4, 0);
		ch_want(fn, "keypad, Num Lock off, Shift", (uint16_t)k, SHIFT, 4, 0);
		ch_want(fn, "keypad, Num Lock off, Caps Lock", (uint16_t)k, CAPS, 4, 0);
		ch_want(fn, "keypad, Num Lock", (uint16_t)k, NUM, 4, c);
		ch_want(fn, "keypad, Num Lock and Shift", (uint16_t)k, NUM | SHIFT, 4, c);
		ch_want(fn, "keypad, Num Lock and Caps Lock", (uint16_t)k, NUM | CAPS, 4, c);
	}
	/* keys with no character */
	static const uint16_t none[] = { 0x39, 0x3a, 0x45, 0x46, 0x48, 0x4a, 0x4f, 0x52, 0x65 };
	for (unsigned i = 0; i < sizeof none / sizeof none[0]; i++) {
		ch_want(fn, "no character", none[i], 0, 4, 0);
		ch_want(fn, "no character, Shift", none[i], SHIFT, 4, 0);
	}
	/* Num Lock (0x53) and the modifiers (0xe0-0xe7): 0 on every type and state, before any stop;
	 * past the table: 0 on every type */
	for (uint32_t t = 1; t <= 39; t++) {
		ch_want(fn, "Num Lock key", 0x53, NUM, t, 0);
		ch_want(fn, "past the table", 0x100, 0, t, 0);
	}
	for (unsigned k = 0xe0; k <= 0xe7; k++) {
		ch_want(fn, "modifier", (uint16_t)k, 0, 4, 0);
		ch_want(fn, "modifier, AltGr", (uint16_t)k, ALTGR, 4, 0);
		ch_want(fn, "modifier, type 2", (uint16_t)k, 0, 2, 0);
	}
	ch_want(fn, "Num Lock key, AltGr", 0x53, ALTGR | NUM, 4, 0);
	ch_want(fn, "past the table, AltGr", 0xffff, ALTGR, 4, 0);
	ch_want(fn, "past the table, type 9", 0xffff, SHIFT, 9, 0);

	/* the IME-mode and alternate bits change nothing on type 4; title F's call: every key code
	 * 0-0x8f with state IME answers as with state 0 (or stops the same way) */
	ch_want(fn, "IME mode", 0x04, IME, 4, 'a');
	ch_want(fn, "IME mode, Shift", 0x04, IME | SHIFT, 4, 'A');
	ch_want(fn, "alternate mode", 0x1e, ALT_MODE, 4, '1');
	ch_want(fn, "IME and alternate mode, Caps Lock", 0x05, IME | ALT_MODE | CAPS, 4, 'B');
	for (unsigned k = 0; k <= 0x8f; k++) {
		struct answer a0 = ch_call(fn, (uint16_t)k, 0, 4, 0), a1 = ch_call(fn, (uint16_t)k, IME, 4, 0);
		char got[600];
		g_checks++;
		if (a0.stopped != a1.stopped || a0.ret != a1.ret || a0.out != a1.out ||
		    strcmp(a0.stop, a1.stop) != 0) {
			snprintf(got, sizeof got, "state 0: %d %#x %#x \"%s\"; state IME: %d %#x %#x \"%s\"",
				 a0.stopped, (unsigned)a0.ret, a0.out, a0.stop, a1.stopped, (unsigned)a1.ret,
				 a1.out, a1.stop);
			fault("IME mode answers as state 0", (uint16_t)k, 4, got);
		}
	}

	/* AltGr: the layer has no source, whatever the key */
	ch_stop_altgr(fn, 0x04, ALTGR);
	ch_stop_altgr(fn, 0x22, ALTGR | SHIFT);
	ch_stop_altgr(fn, 0x59, ALTGR | NUM);
	ch_stop_altgr(fn, 0x28, ALTGR);
	ch_stop_altgr(fn, 0x64, ALTGR);
	/* every key code, from the list; the stops in two states */
	for (unsigned k = 0; k < 256; k++) {
		if (k_ch[k] != OUT && k_ch[k] != CTL) {
			ch_want(fn, "every key code", (uint16_t)k, 0, 4, k_ch[k]);
			continue;
		}
		const char *missing = k_ch[k] == OUT ? "is not on the US 104-key keyboard: no source for its value"
						     : "types a control code: no source for what the console returns";
		ch_stop_key(fn, (uint16_t)k, 0, missing);
		ch_stop_key(fn, (uint16_t)k, IME | SHIFT, missing);
	}
	/* every other type stops by number */
	for (uint32_t t = 1; t <= 39; t++)
		if (t != 4)
			ch_stop_layout(fn, "type with no source", 0x04, t);

	/* availability (lot4.md 4), the same rule as GetVirtualKeycode */
	title("PPSA00000", 0, 0x05ffffffu);
	ch_err(fn, "PS5 SDK below 0x06000000: type 38 refused", 0x04, 0, 38, E_TYPE, 0);
	ch_stop_layout(fn, "PS5 SDK below 0x06000000: type 37 available", 0x04, 37);
	ch_err(fn, "refused before the Num Lock rule", 0x53, 0, 38, E_TYPE, 0);
	ch_err(fn, "refused before the table's end", 0x100, 0, 39, E_TYPE, 0);
	title("PPSA00000", 0, 0x06000000u);
	ch_stop_layout(fn, "PS5 SDK 0x06000000: type 38 available", 0x04, 38);
	title("PPSA00000", 0, 0x07ffffffu);
	ch_err(fn, "PS5 SDK below 0x08000000: type 39 refused", 0x04, 0, 39, E_TYPE, 0);
	title("CUSA12345", 0x04ffffffu, 0xffffffffu);
	ch_err(fn, "PS4 SDK below 0x05000000: type 31 refused", 0x04, 0, 31, E_TYPE, 0);
	ch_err(fn, "PS4 SDK below 0x05000000: type 37 refused", 0x04, 0, 37, E_TYPE, 0);
	ch_stop_layout(fn, "PS4 SDK below 0x05000000: type 30 available", 0x04, 30);
	ch_want(fn, "PS4 SDK below 0x05000000: US", 0x04, SHIFT, 4, 'A');
	title("CUSA12345", 0x05000000u, 0);
	ch_stop_layout(fn, "PS4 SDK 0x05000000: type 37 available", 0x04, 37);
	title("CUSA12345", 0xffffffffu, 0xffffffffu);
	ch_err(fn, "PS4 title: type 39 always refused", 0x04, 0, 39, E_TYPE, 0);
	g_ariel.procparam = NULL;
	g_title_id = NULL;
	ch_err(fn, "no process parameters: type 38 refused", 0x04, 0, 38, E_TYPE, 0);
	ch_want(fn, "no process parameters: US", 0x1c, 0, 4, 'y');

	title_e();
	return g_faults;
}

/* ---- sceConvertKeycodeGetImeKeyboardType ---- */
typedef int (*ime_fn)(int32_t, uint32_t *);
struct ime_ctx { ime_fn fn; int32_t user; int null_out; };
static void ime_body(void *p)
{
	struct ime_ctx *c = p;
	uint32_t out = UNTOUCHED;
	int r = c->fn(c->user, c->null_out ? NULL : &out);
	printf("R %d %u\n", r, out);
}
/* stop: a named stop expected; else the answer err and, when 0, the type written */
static void ime_check(ime_fn fn, const char *what, int32_t user, int null_out, int err, unsigned type,
		      int stop)
{
	struct ime_ctx c = { fn, user, null_out };
	struct answer a = child(ime_body, &c, null_out);
	char got[600], want[200];
	g_checks++;
	snprintf(want, sizeof want, "[stop] sceConvertKeycodeGetImeKeyboardType: user %#x is not Ariel's "
		 "user: the error code has no source", (unsigned)user);
	int ok = stop ? a.stopped && strcmp(a.stop, want) == 0
		      : !a.stopped && a.ret == err && a.out == (err ? UNTOUCHED : type);
	if (!ok) {
		snprintf(got, sizeof got, "stopped %d (\"%s\"), ret %#x, out %u", a.stopped, a.stop,
			 (unsigned)a.ret, a.out);
		fault(what, 0, (uint32_t)user, got);
	}
}
static int ime_faults(ime_fn fn)
{
	g_faults = 0;
	title_e();
	ime_check(fn, "null output", ARIEL_INITIAL_USER, 1, E_ADDR, 0, 0);
	ime_check(fn, "null output before the user", 5, 1, E_ADDR, 0, 0);
	ime_check(fn, "Ariel's user: type 4", ARIEL_INITIAL_USER, 0, 0, 4, 0);
	/* the type does not depend on the title's SDK */
	title("PPSA00000", 0, 0);
	ime_check(fn, "Ariel's user, PS5 SDK 0", ARIEL_INITIAL_USER, 0, 0, 4, 0);
	title("CUSA12345", 0, 0);
	ime_check(fn, "Ariel's user, PS4 title", ARIEL_INITIAL_USER, 0, 0, 4, 0);
	title_e();
	static const int32_t others[] = { 0, 1, -1, ARIEL_INITIAL_USER + 1, 0xff };
	for (unsigned i = 0; i < sizeof others / sizeof others[0]; i++)
		ime_check(fn, "another user stops", others[i], 0, 0, 0, 1);
	return g_faults;
}

/* GetCharacter's defective stand-ins */
/* caps lock takes the other column for every key, not only letters */
static int caps_every_key(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	if ((state & CAPS) && !(key >= 0x59 && key <= 0x63)) {
		int shifted = (state & (SHIFT | RSHIFT)) != 0;
		state = (state & ~(CAPS | SHIFT | RSHIFT)) | (shifted ? 0 : SHIFT);
	}
	return sceConvertKeycodeGetCharacter(key, state, type, ch);
}
/* the keypad digits answered with Num Lock off */
static int keypad_ignores_num_lock(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	if (key >= 0x59 && key <= 0x63)
		state |= NUM;
	return sceConvertKeycodeGetCharacter(key, state, type, ch);
}
/* a key outside the 104 answered from the table */
static int outside_answered(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	if (ch && type == 4 && key < 256 && k_ch[key] == OUT && !(state & ALTGR)) {
		*ch = ck_chars[key][(state & (SHIFT | RSHIFT)) != 0];
		return 0;
	}
	return sceConvertKeycodeGetCharacter(key, state, type, ch);
}
/* a control-code key answered 0 */
static int control_code_0(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	if (ch && type == 4 && key < 256 && k_ch[key] == CTL && !(state & ALTGR)) {
		*ch = 0;
		return 0;
	}
	return sceConvertKeycodeGetCharacter(key, state, type, ch);
}
/* 0x65 (Application) taken as outside the 104: it answers as 0x66 does */
static int application_outside(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	return sceConvertKeycodeGetCharacter(key == 0x65 ? 0x66 : key, state, type, ch);
}
/* 0x32 (Non-US #) taken as inside: answered as a key of the 104 with no character is */
static int non_us_inside(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	return sceConvertKeycodeGetCharacter(key == 0x32 ? 0x39 : key, state, type, ch);
}
/* AltGr ignored: the base layer answered */
static int altgr_ignored(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	return sceConvertKeycodeGetCharacter(key, state & ~ALTGR, type, ch);
}
/* type 37 available only when type 38 is, as above */
static int ch_type_37_as_38(uint16_t key, uint32_t state, uint32_t type, uint16_t *ch)
{
	if (ch && type == 37 && type_38_refused())
		return E_TYPE;
	return sceConvertKeycodeGetCharacter(key, state, type, ch);
}
/* GetImeKeyboardType's: every user answered as Ariel's (4) */
static int every_user_4(int32_t user, uint32_t *type)
{
	(void)user;
	return sceConvertKeycodeGetImeKeyboardType(ARIEL_INITIAL_USER, type);
}

int main(void)
{
	int f = vk_faults(sceConvertKeycodeGetVirtualKeycode);
	int checks = g_checks;
	printf("[convert_keycode] GetVirtualKeycode: %d checks, %d bad\n", checks, f);
	int fc = ch_faults(sceConvertKeycodeGetCharacter);
	printf("[convert_keycode] GetCharacter: %d checks, %d bad\n", g_checks - checks, fc);
	checks = g_checks;
	int fi = ime_faults(sceConvertKeycodeGetImeKeyboardType);
	printf("[convert_keycode] GetImeKeyboardType: %d checks, %d bad\n", g_checks - checks, fi);
	checks = g_checks;
	g_bad = f + fc + fi;
	/* control: the same checks on defective implementations must see them */
	g_quiet = 1;
	int f1 = vk_faults(base_for_every_layout), f2 = vk_faults(no_availability);
	int f3 = vk_faults(no_row_255), f4 = vk_faults(type_37_as_38), f5 = vk_faults(row_outside_104_stops);
	int c1 = ch_faults(caps_every_key), c2 = ch_faults(keypad_ignores_num_lock);
	int c3 = ch_faults(outside_answered), c4 = ch_faults(altgr_ignored);
	int c5 = ch_faults(ch_type_37_as_38), c6 = ch_faults(control_code_0);
	int c7 = ch_faults(application_outside), c8 = ch_faults(non_us_inside);
	int i1 = ime_faults(every_user_4);
	int control_ok = f1 && f2 && f3 && f4 && f5 && c1 && c2 && c3 && c4 && c5 && c6 && c7 && c8 && i1;
	printf("[convert_keycode] control (must fail): GetVirtualKeycode: the US table for every type %d, no "
	       "availability %d, no row answered 255 %d, type 37 as 38 %d, a row outside the 104 stopped %d; "
	       "GetCharacter: caps lock on every key %d, keypad ignores Num Lock %d, outside the 104 answered %d, "
	       "AltGr ignored %d, type 37 as 38 %d, a control code answered 0 %d, 0x65 outside %d, 0x32 inside %d; "
	       "GetImeKeyboardType: every user answered 4 %d fault(s): %s\n", f1, f2, f3, f4, f5, c1, c2, c3, c4,
	       c5, c6, c7, c8, i1, control_ok ? "seen" : "NOT SEEN");
	printf("[convert_keycode] %d checks, %d bad; control %s\n", checks, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
