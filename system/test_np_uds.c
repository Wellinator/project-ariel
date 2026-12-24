// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_uds.c (libSceNpUniversalDataSystem) against
 * research/clean-room/np.md 3.2 (the post, the size estimate and the text, rewritten clean-room
 * 2026-12-21) and the kept event model. EventToString's text is RFC 8259 JSON (U2), EventEstimateSize
 * the MessagePack size (U1). Run by `make -C system check`, which also runs it against the
 * NP_UDS_MUTATION builds (libs/np_uds.c, its header) and requires each to fail. Exit 0 = every
 * expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "np_trophy2.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

typedef void obj;
typedef void arr;
typedef void evt;
int sceNpUniversalDataSystemInitialize(const uint64_t *param);
int sceNpUniversalDataSystemGetMemoryStat(uint64_t *stat);
int sceNpUniversalDataSystemCreateContext(int *context, int user_id, uint32_t service_label, uint64_t options);
int sceNpUniversalDataSystemDestroyContext(int context);
int sceNpUniversalDataSystemCreateHandle(int *handle);
int sceNpUniversalDataSystemCreateEvent(const char *name, const obj *prop, evt **event, obj **prop_ptr);
int sceNpUniversalDataSystemDestroyEvent(evt *e);
int sceNpUniversalDataSystemPostEvent(int context, int handle, const evt *e, uint64_t options);
int sceNpUniversalDataSystemEventEstimateSize(const evt *e, uint64_t *size);
int sceNpUniversalDataSystemEventToString(const evt *e, char *buf, uint64_t size, uint64_t *length);
int sceNpUniversalDataSystemCreateEventPropertyObject(obj **out);
int sceNpUniversalDataSystemDestroyEventPropertyObject(obj *o);
int sceNpUniversalDataSystemEventPropertyObjectSetInt32(obj *o, const char *key, int32_t v);
int sceNpUniversalDataSystemEventPropertyObjectSetUInt64(obj *o, const char *key, uint64_t v);
int sceNpUniversalDataSystemEventPropertyObjectSetFloat32(obj *o, const char *key, float v);
int sceNpUniversalDataSystemEventPropertyObjectSetBool(obj *o, const char *key, _Bool v);
int sceNpUniversalDataSystemEventPropertyObjectSetString(obj *o, const char *key, const char *v);
int sceNpUniversalDataSystemEventPropertyObjectSetBinary(obj *o, const char *key, const void *v, uint64_t n);
int sceNpUniversalDataSystemEventPropertyObjectSetObject(obj *o, const char *key, const obj *v, obj **stored);
int sceNpUniversalDataSystemEventPropertyObjectSetArray(obj *o, const char *key, const arr *v, arr **stored);
int sceNpUniversalDataSystemCreateEventPropertyArray(arr **out);
int sceNpUniversalDataSystemDestroyEventPropertyArray(arr *a);
int sceNpUniversalDataSystemEventPropertyArraySetInt32(arr *a, int32_t v);
int sceNpUniversalDataSystemEventPropertyArraySetString(arr *a, const char *v);

/* libSceNpTrophy2 (np_trophy2.c), replaced: what reached its store and its statistics rules */
static int g_unlocks, g_unlock_user, g_unlock_label, g_unlock_id;
void ariel_trophy2_post_unlock(int32_t user, uint32_t label, int32_t trophy_id)
{
	g_unlocks++;
	g_unlock_user = user;
	g_unlock_label = (int)label;
	g_unlock_id = trophy_id;
}
static int g_events, g_event_user, g_event_label;
static char g_event_name[32], g_event_props[512];   /* "path kind value|str|text;" per property */
void ariel_trophy2_post_event(int32_t user, uint32_t label, const char *name, const struct trophy2_property *p,
			      unsigned n)
{
	g_events++;
	g_event_user = user;
	g_event_label = (int)label;
	snprintf(g_event_name, sizeof g_event_name, "%s", name);
	size_t at = 0;
	g_event_props[0] = 0;
	for (unsigned i = 0; i < n && at < sizeof g_event_props; i++) {
		int l = p[i].kind == TROPHY2_PROP_UNSIGNED ? snprintf(g_event_props + at, sizeof g_event_props - at,
								     "%s U %llu|%s;", p[i].path, (unsigned long long)p[i].value, p[i].text) :
			p[i].kind == TROPHY2_PROP_STRING ? snprintf(g_event_props + at, sizeof g_event_props - at,
								    "%s S %s|%s;", p[i].path, p[i].str, p[i].text) :
			snprintf(g_event_props + at, sizeof g_event_props - at, "%s O|%s;", p[i].path, p[i].text);
		at += (size_t)l;
	}
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}
static void expect_str(const char *what, const char *got, const char *want)
{
	g_checks++;
	if (strcmp(got, want)) {
		printf("[bad] %s:\n--- got\n%s\n--- want\n%s\n", what, got, want);
		g_bad++;
	}
}

int sceNpUniversalDataSystemEventPropertyObjectSetInt64(obj *o, const char *key, int64_t v);
int sceNpUniversalDataSystemEventPropertyObjectSetUInt32(obj *o, const char *key, uint32_t v);
int sceNpUniversalDataSystemEventPropertyObjectSetFloat64(obj *o, const char *key, double v);

/* the exit status of a PostEvent in a child: 7 when it stops the run */
static int post_status(int context, const evt *e)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0)
		_exit(sceNpUniversalDataSystemPostEvent(context, 1, e, 0) == 0 ? 0 : 1);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* how many of 'posts' events a run logs in full, all posted by a child whose output is read here */
static int events_logged(int posts)
{
	int out[2], lines = 0;
	fflush(stdout);
	if (pipe(out))
		return -1;
	pid_t pid = fork();
	if (pid == 0) {
		dup2(out[1], STDOUT_FILENO);
		close(out[0]);
		close(out[1]);
		int c = 0;
		evt *e = NULL;
		sceNpUniversalDataSystemCreateContext(&c, 0x1001, 0, 0);
		sceNpUniversalDataSystemCreateEvent("tick", NULL, &e, NULL);
		for (int i = 0; i < posts; i++)
			sceNpUniversalDataSystemPostEvent(c, 1, e, 0);
		fflush(stdout);
		_exit(0);
	}
	close(out[1]);
	FILE *f = fdopen(out[0], "r");
	char line[512];
	while (fgets(line, sizeof line, f))
		lines += strstr(line, "{\"eventName\":\"tick\"") != NULL;
	fclose(f);
	waitpid(pid, NULL, 0);
	return lines;
}

/* an event's estimated size; the event destroyed */
static long long size_of(evt *e)
{
	uint64_t size = 0;
	sceNpUniversalDataSystemEventEstimateSize(e, &size);
	sceNpUniversalDataSystemDestroyEvent(e);
	return (long long)size;
}

/* a new event of this name whose properties are filled through *props */
static evt *event_new(const char *name, obj **props)
{
	evt *e = NULL;
	sceNpUniversalDataSystemCreateEvent(name, NULL, &e, props);
	return e;
}

/* the text's escapes and real numbers (U2), and the MessagePack headers at each size boundary (U1) */
static void text_and_size_edges(void)
{
	obj *p = NULL;
	evt *e = event_new("q\"\\", &p);
	sceNpUniversalDataSystemEventPropertyObjectSetString(p, "s", "a\"b\\c\n\x01\t\x7f\xc3\xa9");
	sceNpUniversalDataSystemEventPropertyObjectSetFloat64(p, "d", 0.1);
	sceNpUniversalDataSystemEventPropertyObjectSetFloat32(p, "f", 0.1f);
	sceNpUniversalDataSystemEventPropertyObjectSetFloat32(p, "big", 1e20f);
	sceNpUniversalDataSystemEventPropertyObjectSetFloat64(p, "nan", __builtin_nan(""));
	sceNpUniversalDataSystemEventPropertyObjectSetFloat64(p, "inf", __builtin_inf());
	sceNpUniversalDataSystemEventPropertyObjectSetFloat32(p, "-inf", -__builtin_inff());
	sceNpUniversalDataSystemEventPropertyObjectSetInt64(p, "i", -5);
	sceNpUniversalDataSystemEventPropertyObjectSetUInt32(p, "u", 4294967295u);
	sceNpUniversalDataSystemEventPropertyObjectSetBool(p, "no", 0);
	char text[512];
	uint64_t len = 0;
	sceNpUniversalDataSystemEventToString(e, text, sizeof text, &len);
	expect_str("text: escapes, shortest reals, NaN and the infinities as strings", text,
		   "{\"eventName\":\"q\\\"\\\\\",\"properties\":{\"s\":\"a\\\"b\\\\c\\n\\u0001\\t\x7f\xc3\xa9\","
		   "\"d\":0.1,\"f\":0.1,\"big\":1e+20,\"nan\":\"NaN\",\"inf\":\"Infinity\",\"-inf\":\"-Infinity\","
		   "\"i\":-5,\"u\":4294967295,\"no\":false}}");
	sceNpUniversalDataSystemDestroyEvent(e);

	/* the bare event: fixmap 2 (1) + "eventName" (10) + the name + "properties" (11) + its map */
	char name[40];
	memset(name, 'a', sizeof name);
	name[31] = 0;
	expect("size: a 31-byte name is a fixstr", size_of(event_new(name, NULL)), 1 + 10 + (1 + 31) + 11 + 1);
	name[31] = 'a';
	name[32] = 0;
	expect("size: a 32-byte name is a str8", size_of(event_new(name, NULL)), 1 + 10 + (2 + 32) + 11 + 1);
	for (int keys = 15; keys <= 16; keys++) {
		e = event_new("m", &p);
		for (int k = 0; k < keys; k++) {
			char key[8];
			snprintf(key, sizeof key, "k%02d", k);
			sceNpUniversalDataSystemEventPropertyObjectSetBool(p, key, 1);
		}
		expect(keys == 15 ? "size: 15 members, a fixmap" : "size: 16 members, a map16", size_of(e),
		       1 + 10 + 2 + 11 + (keys == 15 ? 1 : 3) + keys * (4 + 1));
	}
	static char bytes[300];
	memset(bytes, 'x', sizeof bytes);
	for (int n = 255; n <= 256; n++) {
		e = event_new("m", &p);
		sceNpUniversalDataSystemEventPropertyObjectSetBinary(p, "b", bytes, (uint64_t)n);
		expect(n == 255 ? "size: 255 bytes, a bin8" : "size: 256 bytes, a bin16", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + (n == 255 ? 2 : 3) + n);
		e = event_new("m", &p);
		bytes[n] = 0;
		sceNpUniversalDataSystemEventPropertyObjectSetString(p, "s", bytes);
		bytes[n] = 'x';
		expect(n == 255 ? "size: a 255-byte string, a str8" : "size: a 256-byte string, a str16", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + (n == 255 ? 2 : 3) + n);
	}
	for (int n = 15; n <= 16; n++) {
		arr *a = NULL;
		sceNpUniversalDataSystemCreateEventPropertyArray(&a);
		for (int i = 0; i < n; i++)
			sceNpUniversalDataSystemEventPropertyArraySetInt32(a, i);
		e = event_new("m", &p);
		sceNpUniversalDataSystemEventPropertyObjectSetArray(p, "l", a, NULL);
		sceNpUniversalDataSystemDestroyEventPropertyArray(a);
		expect(n == 15 ? "size: 15 elements, a fixarray" : "size: 16 elements, an array16", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + (n == 15 ? 1 : 3) + n * 5);
	}
	/* the 16-bit headers' last length and the 32-bit ones' first */
	static char text64k[65537];
	for (int n = 65535; n <= 65536; n++) {
		int header = n == 65535 ? 3 : 5;
		memset(text64k, 'x', (size_t)n);
		text64k[n] = 0;
		e = event_new("m", &p);
		sceNpUniversalDataSystemEventPropertyObjectSetString(p, "s", text64k);
		expect(n == 65535 ? "size: a 65535-byte string, a str16" : "size: a 65536-byte string, a str32", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + header + n);
		e = event_new("m", &p);
		sceNpUniversalDataSystemEventPropertyObjectSetBinary(p, "b", text64k, (uint64_t)n);
		expect(n == 65535 ? "size: 65535 bytes, a bin16" : "size: 65536 bytes, a bin32", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + header + n);
		arr *a = NULL;
		e = event_new("m", &p);
		sceNpUniversalDataSystemEventPropertyObjectSetArray(p, "l", NULL, &a);
		for (int i = 0; i < n; i++)
			sceNpUniversalDataSystemEventPropertyArraySetInt32(a, i);
		expect(n == 65535 ? "size: 65535 elements, an array16" : "size: 65536 elements, an array32", size_of(e),
		       1 + 10 + 2 + 11 + 1 + 2 + header + n * 5);
	}
	e = event_new("m", &p);
	sceNpUniversalDataSystemEventPropertyObjectSetInt64(p, "i", 1);
	sceNpUniversalDataSystemEventPropertyObjectSetFloat64(p, "d", 1);
	sceNpUniversalDataSystemEventPropertyObjectSetUInt32(p, "u", 1);
	expect("size: Int64 and Float64 as 64-bit, UInt32 as 32-bit", size_of(e), 1 + 10 + 2 + 11 + 1 + 3 * 2 + 9 + 9 + 5);
}

int main(void)
{
	expect("the log shows 64 of 64 posted events", events_logged(64), 64);
	expect("... and the first 64 of 70", events_logged(70), 64);
	uint64_t ip[2] = { 16, 0x20000 }, stat[3] = { 9, 9, 9 };
	expect("Initialize", sceNpUniversalDataSystemInitialize(ip), 0);
	expect("GetMemoryStat", sceNpUniversalDataSystemGetMemoryStat(stat), 0);
	expect("... pool", stat[0], 0x20000);
	expect("... in use", stat[2], 0);
	int ctx = 0, ctx2 = 0, handle = 0;
	expect("CreateContext", sceNpUniversalDataSystemCreateContext(&ctx, 0x1001, 0, 0), 0);
	sceNpUniversalDataSystemCreateContext(&ctx2, 0x1001, 0, 0);
	expect("contexts from 1", ctx * 10 + ctx2, 12);
	expect("CreateHandle", sceNpUniversalDataSystemCreateHandle(&handle), 0);
	expect("... handle 1", handle, 1);

	obj *o = NULL, *child = NULL;
	arr *a = NULL, *stored = NULL;
	expect("CreateEventPropertyObject null", sceNpUniversalDataSystemCreateEventPropertyObject(NULL), (int)0x80553102);
	expect("CreateEventPropertyObject", sceNpUniversalDataSystemCreateEventPropertyObject(&o), 0);
	expect("SetInt32 null object", sceNpUniversalDataSystemEventPropertyObjectSetInt32(NULL, "k", 1), (int)0x80553119);
	expect("SetInt32 empty key", sceNpUniversalDataSystemEventPropertyObjectSetInt32(o, "", 1), (int)0x80553114);
	expect("SetString null value", sceNpUniversalDataSystemEventPropertyObjectSetString(o, "s", NULL), (int)0x80553115);
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(o, "level", 3);
	sceNpUniversalDataSystemEventPropertyObjectSetString(o, "mode", "story");
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(o, "level", 4);   /* replaced in place */
	sceNpUniversalDataSystemEventPropertyObjectSetBool(o, "ok", 1);
	sceNpUniversalDataSystemEventPropertyObjectSetFloat32(o, "t", 1.5f);
	sceNpUniversalDataSystemEventPropertyObjectSetUInt64(o, "big", 18446744073709551615ull);
	sceNpUniversalDataSystemEventPropertyObjectSetBinary(o, "bin", "\x01\xab", 2);
	sceNpUniversalDataSystemCreateEventPropertyArray(&a);
	expect("ArraySetInt32 null", sceNpUniversalDataSystemEventPropertyArraySetInt32(NULL, 1), (int)0x8055311A);
	sceNpUniversalDataSystemEventPropertyArraySetInt32(a, 7);
	sceNpUniversalDataSystemEventPropertyArraySetString(a, "x");
	sceNpUniversalDataSystemEventPropertyObjectSetArray(o, "list", a, &stored);
	sceNpUniversalDataSystemEventPropertyArraySetInt32(a, 99);   /* after the copy: not in the event */
	sceNpUniversalDataSystemEventPropertyObjectSetObject(o, "sub", NULL, &child);
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(child, "n", -1);   /* through the stored copy */

	evt *e = NULL;
	obj *props = NULL;
	expect("CreateEvent empty name", sceNpUniversalDataSystemCreateEvent("", o, &e, NULL), (int)0x8055310D);
	expect("CreateEvent null out", sceNpUniversalDataSystemCreateEvent("n", o, NULL, NULL), (int)0x80553102);
	expect("CreateEvent", sceNpUniversalDataSystemCreateEvent("activityStart", o, &e, &props), 0);
	sceNpUniversalDataSystemDestroyEventPropertyObject(o);   /* the event holds its own copy */
	sceNpUniversalDataSystemDestroyEventPropertyArray(a);
	sceNpUniversalDataSystemEventPropertyObjectSetString(props, "activityId", "act1");   /* through propPtr */

	/* the text (research/clean-room/np.md 7, U2): RFC 8259 JSON on one line, keys in insertion order */
	const char *want =
		"{\"eventName\":\"activityStart\",\"properties\":{\"level\":4,\"mode\":\"story\",\"ok\":true,"
		"\"t\":1.5,\"big\":18446744073709551615,\"bin\":\"01ab\",\"list\":[7,\"x\"],\"sub\":{\"n\":-1},"
		"\"activityId\":\"act1\"}}";
	char text[1024];
	uint64_t len = 0;
	expect("ToString null event", sceNpUniversalDataSystemEventToString(NULL, text, sizeof(text), &len), (int)0x80553116);
	expect("ToString null buffer and length", sceNpUniversalDataSystemEventToString(e, NULL, 0, NULL), (int)0x80553102);
	expect("ToString length only", sceNpUniversalDataSystemEventToString(e, NULL, 99, &len), 0);
	expect("... length", len, strlen(want));
	expect("ToString", sceNpUniversalDataSystemEventToString(e, text, sizeof(text), &len), 0);
	expect_str("... text (JSON, U2)", text, want);
	char small[8];
	memset(small, 'z', sizeof small);
	len = 0;
	sceNpUniversalDataSystemEventToString(e, small, sizeof(small), &len);
	expect_str("ToString cut to size - 1 bytes and a NUL", small, "{\"event");
	expect("... the whole length still reported", len, strlen(want));
	memset(small, 'z', sizeof small);
	len = 0;
	expect("ToString size 1", sceNpUniversalDataSystemEventToString(e, small, 1, &len), 0);
	expect("... only the NUL", small[0] == 0 && small[1] == 'z', 1);
	expect("... the whole length", len, strlen(want));
	memset(small, 'z', sizeof small);
	expect("ToString size 0, no length", sceNpUniversalDataSystemEventToString(e, small, 0, NULL), 0);
	expect("... nothing written", small[0], 'z');

	/* MessagePack (U1), counted by hand from msgpack.org's formats: fixmap 2 (1) + "eventName"
	 * fixstr (1+9) + "activityStart" (1+13) + "properties" (1+10) + fixmap 9 (1) + level (1+5) int32
	 * (1+4), mode (1+4) "story" (1+5), ok (1+2) bool (1), t (1+1) float32 (1+4), big (1+3) uint64
	 * (1+8), bin (1+3) bin8 (2+2), list (1+4) fixarray (1) + int32 (5) + "x" (2), sub (1+3) fixmap
	 * (1) + "n" (2) + int32 (5), activityId (1+10) "act1" (1+4) */
	uint64_t size = 0;
	expect("EstimateSize null event", sceNpUniversalDataSystemEventEstimateSize(NULL, &size), (int)0x80553116);
	expect("EstimateSize null size", sceNpUniversalDataSystemEventEstimateSize(e, NULL), (int)0x80553102);
	expect("EstimateSize", sceNpUniversalDataSystemEventEstimateSize(e, &size), 0);
	long long hand = 1 + 10 + 14 + 11 + 1 + (6 + 5) + (5 + 6) + (3 + 1) + (2 + 5) + (4 + 9) + (4 + 4) +
			 (5 + 1 + 5 + 2) + (4 + 1 + 2 + 5) + (11 + 5);
	expect("... size", (long long)size, hand);
	text_and_size_edges();

	expect("PostEvent", sceNpUniversalDataSystemPostEvent(ctx, handle, e, 0), 0);
	/* research/clean-room/np.md 3.3, "An event's properties as paths": an object's keys joined with '.', an array a value
	 * of its own, integers of 0 or more unsigned, a negative one or a real not */
	expect("... reaches the statistics rules once", g_events, 1);
	expect("... with the context's user and label", g_event_user == 0x1001 && g_event_label == 0, 1);
	expect_str("... by its name", g_event_name, "activityStart");
	expect_str("... its properties flattened", g_event_props,
		   "level U 4|4;mode S story|\"story\";ok O|true;t O|1.5;"
		   "big U 18446744073709551615|18446744073709551615;bin O|\"01ab\";list O|[7,\"x\"];"
		   "sub.n O|-1;activityId S act1|\"act1\";");
	expect("... an event to a context not created does not", sceNpUniversalDataSystemPostEvent(999, handle, e, 0) == 0 &&
	       g_events == 1, 1);
	evt *t = NULL;
	obj *tp = NULL;
	sceNpUniversalDataSystemCreateEvent("_UnlockTrophy", NULL, &t, &tp);
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(tp, "_trophy_id", 5);
	expect("PostEvent trophy", sceNpUniversalDataSystemPostEvent(ctx, handle, t, 0), 0);
	expect("... reaches the trophy store", g_unlocks, 1);
	expect("... with the context's user", g_unlock_user, 0x1001);
	expect("... its service label", g_unlock_label, 0);
	expect("... and the trophy id", g_unlock_id, 5);
	/* research/clean-room/np.md 3.2, PostEvent: ignored, nothing reaches the store */
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(tp, "_trophy_id", -1);
	expect("PostEvent trophy -1", sceNpUniversalDataSystemPostEvent(ctx, handle, t, 0), 0);
	sceNpUniversalDataSystemEventPropertyObjectSetUInt64(tp, "_trophy_id", 6);
	expect("PostEvent trophy id not an int32", sceNpUniversalDataSystemPostEvent(ctx, handle, t, 0), 0);
	evt *t2 = NULL;
	sceNpUniversalDataSystemCreateEvent("_UnlockTrophy", NULL, &t2, NULL);
	expect("PostEvent trophy without an id", sceNpUniversalDataSystemPostEvent(ctx, handle, t2, 0), 0);
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(tp, "_trophy_id", 7);
	expect("PostEvent trophy, a context not created", sceNpUniversalDataSystemPostEvent(999, handle, t, 0), 0);
	expect("... none of the four reaches the store", g_unlocks, 1);
	expect("... nor the statistics rules (np.md 3.2: an _UnlockTrophy only unlocks)", g_events, 1);
	int ctx3 = 0;
	sceNpUniversalDataSystemCreateContext(&ctx3, 0x1002, 3, 0);
	expect("PostEvent trophy, a second owner", sceNpUniversalDataSystemPostEvent(ctx3, handle, t, 0), 0);
	expect("... reaches the store", g_unlocks, 2);
	expect("... with its own user", g_unlock_user, 0x1002);
	expect("... and label", g_unlock_label, 3);
	expect("DestroyContext", sceNpUniversalDataSystemDestroyContext(ctx3), 0);
	expect("PostEvent trophy, a destroyed context", sceNpUniversalDataSystemPostEvent(ctx3, handle, t, 0), 0);
	expect("... does not reach the store", g_unlocks, 2);
	expect("DestroyEvent trophy without an id", sceNpUniversalDataSystemDestroyEvent(t2), 0);
	expect("DestroyEvent", sceNpUniversalDataSystemDestroyEvent(e), 0);
	expect("DestroyEvent trophy", sceNpUniversalDataSystemDestroyEvent(t), 0);
	expect("PostEvent of a null event stops", post_status(ctx, NULL), 7);
	evt *live = NULL;
	sceNpUniversalDataSystemCreateEvent("live", NULL, &live, NULL);
	expect("control: PostEvent of a live event in a child does not stop", post_status(ctx, live), 0);
	uint32_t fake[16] = { 0 };
	expect("PostEvent of something CreateEvent did not return stops", post_status(ctx, fake), 7);
	sceNpUniversalDataSystemDestroyEvent(live);

	/* control: the text check must see a value set on the source after the copy */
	obj *c = NULL;
	evt *ce = NULL;
	sceNpUniversalDataSystemCreateEventPropertyObject(&c);
	sceNpUniversalDataSystemCreateEvent("c", c, &ce, NULL);
	sceNpUniversalDataSystemEventPropertyObjectSetInt32(c, "late", 1);
	sceNpUniversalDataSystemEventToString(ce, text, sizeof(text), &len);
	g_checks++;
	if (strstr(text, "late")) {
		printf("[bad] control: the event shares its source object\n");
		g_bad++;
	} else {
		printf("[uds] control (must fail): a key set on the source after CreateEvent is not in the event: seen\n");
	}
	printf("[uds] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
