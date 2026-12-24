// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/system_gesture.c against
 * research/libSceSystemGesture-spec.md. Run by `make -C system check`. Exit 0 = every
 * expectation held and the controls failed as they must.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libs/pad_ps5.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

struct tpd { int32_t pad_handle, report_number; const struct ps5_pad_data *pad_data; uint8_t reserved[8]; };

int sceSystemGestureInitializePrimitiveTouchRecognizer(const void *param);
int sceSystemGestureFinalizePrimitiveTouchRecognizer(void);
int sceSystemGestureOpen(int32_t input_type, const void *param);
int sceSystemGestureClose(int32_t handle);
int sceSystemGestureCreateTouchRecognizer(int32_t handle, void *rec, int32_t type, const void *rect, const void *param);
int sceSystemGestureUpdatePrimitiveTouchRecognizer(int32_t handle, const struct tpd *input);
int sceSystemGestureGetPrimitiveTouchEvents(int32_t handle, void *buf, uint32_t capacity, uint32_t *count);
int sceSystemGestureUpdateTouchRecognizer(int32_t handle, void *rec);
int sceSystemGestureGetTouchEvents(int32_t handle, const void *rec, void *buf, uint32_t capacity, uint32_t *count);

#define E_ARG   ((int)0x80890001u)
#define E_INIT  ((int)0x80890003u)
#define E_HAND  ((int)0x80890006u)
#define E_FULL  ((int)0x8089000Au)
#define REC     2888

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static uint8_t g_rec[8][REC + 16];      /* 16 guard bytes past each recognizer */
static struct ps5_pad_data g_pad;

static int open_one(void)
{
	sceSystemGestureInitializePrimitiveTouchRecognizer(NULL);
	return sceSystemGestureOpen(0, NULL);
}

/* the stops, each in a child */
static void init_param(void) { int x = 0; sceSystemGestureInitializePrimitiveTouchRecognizer(&x); }
static int g_type;
static void create_type(void) { int h = open_one(); sceSystemGestureCreateTouchRecognizer(h, g_rec[0], g_type, NULL, NULL); }
static int g_report;
static void touch(void)
{
	int h = open_one();
	struct ps5_pad_data pd = g_pad;
	pd.touch_num = 1;
	struct tpd in = { 0, g_report, &pd, {0} };
	if (sceSystemGestureUpdatePrimitiveTouchRecognizer(h, &in))
		_exit(13);
}
static int g_which;
static void touch_events_null(void)
{
	int h = open_one();
	uint8_t buf[168];
	uint32_t n = 0;
	sceSystemGestureCreateTouchRecognizer(h, g_rec[0], 1, NULL, NULL);
	sceSystemGestureGetTouchEvents(h, g_which == 0 ? NULL : g_rec[0], g_which == 1 ? NULL : buf,
				       g_which == 2 ? 0 : 1, &n);
}
static void title_tick(void);
static int g_h;

int main(void)
{
	static const int types[8] = { 1, 1, 1, 2, 4, 8, 0x10, 0x20 };
	uint8_t pbuf[4 * 80], tbuf[16 * 168];
	uint32_t n;
	struct tpd in = { 0, 1, &g_pad, {0} };

	/* before Initialize: every call but Initialize and Finalize */
	expect("Finalize before Initialize", sceSystemGestureFinalizePrimitiveTouchRecognizer(), 0);
	expect("Open before Initialize", sceSystemGestureOpen(0, NULL), E_INIT);
	expect("Close before Initialize", sceSystemGestureClose(1), E_INIT);
	expect("Create before Initialize", sceSystemGestureCreateTouchRecognizer(1, g_rec[0], 1, NULL, NULL), E_INIT);
	expect("UpdatePrimitive before Initialize (null input)", sceSystemGestureUpdatePrimitiveTouchRecognizer(1, NULL), E_INIT);
	n = 77;
	expect("GetPrimitiveTouchEvents before Initialize", sceSystemGestureGetPrimitiveTouchEvents(1, pbuf, 4, &n), E_INIT);
	expect("  count untouched", n, 77);
	expect("UpdateTouchRecognizer before Initialize", sceSystemGestureUpdateTouchRecognizer(1, g_rec[0]), E_INIT);
	n = 77;
	expect("GetTouchEvents before Initialize", sceSystemGestureGetTouchEvents(1, g_rec[0], tbuf, 16, &n), E_INIT);
	expect("  count untouched", n, 77);

	/* title F's sequence (eboot static read): Initialize(NULL), Open(0, NULL), 8 recognizers */
	expect("Initialize(NULL)", sceSystemGestureInitializePrimitiveTouchRecognizer(NULL), 0);
	expect("Initialize again", sceSystemGestureInitializePrimitiveTouchRecognizer(NULL), 0);
	g_h = sceSystemGestureOpen(0, NULL);
	expect("Open(0, NULL) positive", g_h > 0, 1);
	memset(g_rec, 0xcd, sizeof g_rec);
	uint8_t param2[64], param3[64];
	memset(param2, 0xee, sizeof param2);
	memset(param3, 0xee, sizeof param3);
	param2[0] = 2;
	param3[0] = 3;
	for (int k = 0; k < 8; k++) {
		const void *param = k == 1 ? param2 : k == 2 ? param3 : NULL;
		expect("Create title F's recognizer", sceSystemGestureCreateTouchRecognizer(g_h, g_rec[k], types[k], NULL, param), 0);
		int guard = 1, cleared = 1;
		for (int i = 0; i < 16; i++)
			guard &= g_rec[k][REC + i] == 0xcd;
		for (int i = 12; i < REC; i++)
			cleared &= g_rec[k][i] == 0;
		expect("  the 2888 bytes only", guard, 1);
		expect("  past Ariel's 12-byte state, cleared", cleared, 1);
	}
	float rect[6] = { 0, 0, 1920, 1080, 0, 0 };
	expect("Create with a rectangle", sceSystemGestureCreateTouchRecognizer(g_h, g_rec[0], 1, rect, NULL), 0);

	title_tick();

	/* Open: arguments and the 8 slots */
	expect("Open input type 1", sceSystemGestureOpen(1, NULL), E_ARG);
	expect("Open input type -1", sceSystemGestureOpen(-1, NULL), E_ARG);
	int x = 0;
	expect("Open with a parameter", sceSystemGestureOpen(0, &x), E_ARG);
	int hs[8], distinct = 1;
	hs[0] = g_h;
	for (int i = 1; i < 8; i++) {
		hs[i] = sceSystemGestureOpen(0, NULL);
		expect("Open up to 8", hs[i] > 0, 1);
		for (int j = 0; j < i; j++)
			distinct &= hs[i] != hs[j];
	}
	expect("8 distinct handles", distinct, 1);
	expect("a 9th Open", sceSystemGestureOpen(0, NULL), E_FULL);
	expect("Close the 8th", sceSystemGestureClose(hs[7]), 0);
	expect("Close it again", sceSystemGestureClose(hs[7]), E_HAND);
	hs[7] = sceSystemGestureOpen(0, NULL);
	expect("a slot freed is taken again", hs[7] > 0, 1);
	for (int i = 1; i < 8; i++)
		expect("Close the others", sceSystemGestureClose(hs[i]), 0);
	expect("Close 0", sceSystemGestureClose(0), E_HAND);
	expect("Close -1", sceSystemGestureClose(-1), E_HAND);
	expect("Close 9", sceSystemGestureClose(9), E_HAND);
	{
		int old = sceSystemGestureOpen(0, NULL);
		expect("a reused slot: open", old > 0, 1);
		expect("  close", sceSystemGestureClose(old), 0);
		int again = sceSystemGestureOpen(0, NULL);
		expect("  opened again: positive, not the closed handle", again > 0 && again != old, 1);
		expect("  the old handle refused", sceSystemGestureClose(old), E_HAND);
		expect("  the new one closes", sceSystemGestureClose(again), 0);
	}
	expect("Close a closed handle", sceSystemGestureClose(hs[1]), E_HAND);

	/* Create */
	expect("Create, bad handle", sceSystemGestureCreateTouchRecognizer(hs[1], g_rec[0], 1, NULL, NULL), E_HAND);
	expect("Create, null recognizer", sceSystemGestureCreateTouchRecognizer(g_h, NULL, 1, NULL, NULL), E_ARG);
	expect("Create, bad handle before null recognizer", sceSystemGestureCreateTouchRecognizer(hs[1], NULL, 1, NULL, NULL), E_HAND);

	/* UpdatePrimitive: the input before the handle, the report number 0..1 */
	expect("UpdatePrimitive, null input", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, NULL), E_ARG);
	expect("UpdatePrimitive, null input before bad handle", sceSystemGestureUpdatePrimitiveTouchRecognizer(hs[1], NULL), E_ARG);
	struct tpd nopad = { 0, 1, NULL, {0} };
	expect("UpdatePrimitive, null pad data", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &nopad), E_ARG);
	expect("UpdatePrimitive, null pad data before bad handle", sceSystemGestureUpdatePrimitiveTouchRecognizer(hs[1], &nopad), E_ARG);
	expect("UpdatePrimitive, bad handle", sceSystemGestureUpdatePrimitiveTouchRecognizer(hs[1], &in), E_HAND);
	struct tpd r2 = { 0, 2, &g_pad, {0} }, rm = { 0, -1, &g_pad, {0} }, r0 = { 0, 0, &g_pad, {0} };
	expect("UpdatePrimitive, 2 reports", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &r2), E_ARG);
	expect("UpdatePrimitive, -1 reports", sceSystemGestureUpdatePrimitiveTouchRecognizer(hs[1] , &rm), E_HAND);
	expect("UpdatePrimitive, -1 reports (open handle)", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &rm), E_ARG);
	expect("UpdatePrimitive, 0 reports", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &r0), 0);
	struct tpd other = { 5, 1, &g_pad, {0} };
	expect("UpdatePrimitive, any pad handle", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &other), 0);

	/* GetPrimitiveTouchEvents: the arguments before the handle */
	n = 77;
	expect("GetPrimitive, null buffer", sceSystemGestureGetPrimitiveTouchEvents(g_h, NULL, 4, &n), E_ARG);
	expect("GetPrimitive, capacity 0", sceSystemGestureGetPrimitiveTouchEvents(g_h, pbuf, 0, &n), E_ARG);
	expect("GetPrimitive, null count", sceSystemGestureGetPrimitiveTouchEvents(g_h, pbuf, 4, NULL), E_ARG);
	expect("GetPrimitive, null buffer before bad handle", sceSystemGestureGetPrimitiveTouchEvents(hs[1], NULL, 4, &n), E_ARG);
	expect("GetPrimitive, capacity 0 before bad handle", sceSystemGestureGetPrimitiveTouchEvents(hs[1], pbuf, 0, &n), E_ARG);
	expect("GetPrimitive, null count before bad handle", sceSystemGestureGetPrimitiveTouchEvents(hs[1], pbuf, 4, NULL), E_ARG);
	expect("GetPrimitive, bad handle", sceSystemGestureGetPrimitiveTouchEvents(hs[1], pbuf, 4, &n), E_HAND);
	expect("  count untouched", n, 77);

	/* UpdateTouchRecognizer, GetTouchEvents */
	expect("UpdateTouch, bad handle", sceSystemGestureUpdateTouchRecognizer(hs[1], g_rec[0]), E_HAND);
	expect("UpdateTouch, null recognizer", sceSystemGestureUpdateTouchRecognizer(g_h, NULL), E_ARG);
	expect("UpdateTouch, bad handle before null recognizer", sceSystemGestureUpdateTouchRecognizer(hs[1], NULL), E_HAND);
	n = 77;
	expect("GetTouchEvents, bad handle", sceSystemGestureGetTouchEvents(hs[1], g_rec[0], tbuf, 16, &n), E_HAND);
	expect("  count untouched", n, 77);
	expect("GetTouchEvents, null count", sceSystemGestureGetTouchEvents(g_h, g_rec[0], tbuf, 16, NULL), E_ARG);
	expect("GetTouchEvents, bad handle before null count", sceSystemGestureGetTouchEvents(hs[1], g_rec[0], tbuf, 16, NULL), E_HAND);

	/* Finalize keeps handles open; calls after it are refused, the handle works again after
	 * Initialize */
	expect("Finalize", sceSystemGestureFinalizePrimitiveTouchRecognizer(), 0);
	expect("Open after Finalize", sceSystemGestureOpen(0, NULL), E_INIT);
	expect("Close after Finalize", sceSystemGestureClose(g_h), E_INIT);
	expect("UpdatePrimitive after Finalize", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &in), E_INIT);
	expect("Initialize again", sceSystemGestureInitializePrimitiveTouchRecognizer(NULL), 0);
	title_tick();
	expect("Close title F's handle", sceSystemGestureClose(g_h), 0);
	expect("Finalize at the end", sceSystemGestureFinalizePrimitiveTouchRecognizer(), 0);

	/* the stops */
	expect("Initialize with a parameter stops", in_child(init_param), 7);
	static const int bad_types[] = { 0, 3, 0x40, -1, 0x30 };
	for (unsigned i = 0; i < sizeof bad_types / sizeof *bad_types; i++) {
		g_type = bad_types[i];
		expect("Create, a type not title F's, stops", in_child(create_type), 7);
	}
	g_type = 0x20;
	expect("Create, type 0x20 taken", in_child(create_type), 0);
	for (g_which = 0; g_which < 3; g_which++)
		expect("GetTouchEvents, no recognizer / buffer / capacity, stops", in_child(touch_events_null), 7);

	/* control: one touch, title F's report count 1, stops; the same touch in report 0 is not read */
	g_report = 1;
	int control = in_child(touch);
	expect("control: a touch reported stops", control, 7);
	g_report = 0;
	expect("a touch in report 0 is not read", in_child(touch), 0);

	printf("test_system_gesture: %d checks, %d bad (control: a touch reported exits %d)\n", g_checks, g_bad, control);
	return g_bad ? 1 : 0;
}

/* one tick of title F's update: count preset to 0, buffers not written with no touch */
static void title_tick(void)
{
	static const int order[8] = { 2, 1, 0, 3, 4, 5, 6, 7 };
	uint8_t pbuf[4 * 80], tbuf[16 * 168], ref[16 * 168];
	memset(&g_pad, 0, sizeof g_pad);
	g_pad.connected = 1;
	struct tpd in = { 1, 1, &g_pad, {0} };
	memset(in.reserved, 0xa5, sizeof in.reserved);  /* the title leaves them uninitialised */
	expect("tick: UpdatePrimitive, no touch", sceSystemGestureUpdatePrimitiveTouchRecognizer(g_h, &in), 0);
	uint32_t n = 0;
	memset(pbuf, 0x5a, sizeof pbuf);
	memset(ref, 0x5a, sizeof ref);
	expect("tick: GetPrimitiveTouchEvents", sceSystemGestureGetPrimitiveTouchEvents(g_h, pbuf, 4, &n), 0);
	expect("  no event", n, 0);
	expect("  buffer not written", memcmp(pbuf, ref, sizeof pbuf), 0);
	for (int i = 0; i < 8; i++) {
		int k = order[i];
		expect("tick: UpdateTouchRecognizer", sceSystemGestureUpdateTouchRecognizer(g_h, g_rec[k]), 0);
		n = 9;
		memset(tbuf, 0x5a, sizeof tbuf);
		expect("tick: GetTouchEvents", sceSystemGestureGetTouchEvents(g_h, g_rec[k], tbuf, 16, &n), 0);
		expect("  no event", n, 0);
		expect("  buffer not written", memcmp(tbuf, ref, sizeof tbuf), 0);
	}
}
