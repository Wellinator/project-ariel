// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of title I's rows of libs/json2.c against
 * research/clean-room/json2-title-i.md. Run by `make -C system check`; built again with
 * JSON2_MUTATION 1..7 as its controls, each of which must fail the checks of its own row.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

struct value { struct value *parent; void *aux; uint64_t payload; uint32_t reserved; int32_t type; };
struct string { void *text; };
typedef const struct value *(*null_fn)(int, const struct value *, void *);

void _ZN3sce4Json11InitializerC1Ev(uint8_t *self);
int _ZN3sce4Json11Initializer9terminateEv(uint8_t *self);
int _ZN3sce4Json11Initializer10initializeEPKNS0_13InitParameterE(uint8_t *self, const void *p);
int _ZN3sce4Json11Initializer27setGlobalNullAccessCallBackEPFRKNS0_5ValueENS0_9ValueTypeEPS3_PvES7_(uint8_t *self, null_fn f, void *c);
int _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(struct value *self, null_fn f, void *c);
int _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(struct value *out, const char *text, uint64_t size);
int _ZN3sce4Json5Value9serializeERNS0_6StringE(struct value *self, struct string *out);
void _ZN3sce4Json5ValueC1Ev(struct value *self);
void _ZN3sce4Json5ValueC1ERKS1_(struct value *self, const struct value *other);
void _ZN3sce4Json5ValueD1Ev(struct value *self);
void _ZN3sce4Json5Value3setEb(struct value *self, bool b);
void _ZN3sce4Json5Value3setEl(struct value *self, int64_t i);
void _ZN3sce4Json5Value3setEm(struct value *self, uint64_t u);
void _ZN3sce4Json5Value3setEd(struct value *self, double x);
void _ZN3sce4Json5Value3setERKNS0_6StringE(struct value *self, const struct string *s);
struct value *_ZN3sce4Json5Value10referValueERKNS0_6StringE(struct value *self, const struct string *key);
const struct value *_ZNK3sce4Json5ValueixEPKc(const struct value *self, const char *key);
int _ZNK3sce4Json5Value7getTypeEv(const struct value *self);
const bool *_ZNK3sce4Json5Value10getBooleanEv(const struct value *self);
const int64_t *_ZNK3sce4Json5Value10getIntegerEv(const struct value *self);
const uint64_t *_ZNK3sce4Json5Value11getUIntegerEv(const struct value *self);
const double *_ZNK3sce4Json5Value7getRealEv(const struct value *self);
const struct string *_ZNK3sce4Json5Value9getStringEv(const struct value *self);
const void *_ZNK3sce4Json5Value8getArrayEv(const struct value *self);
uint64_t _ZNK3sce4Json5Array4sizeEv(const void *self);
void _ZN3sce4Json5ValueC1EPKc(struct value *self, const char *text);
void _ZN3sce4Json5ValueC1ENS0_9ValueTypeE(struct value *self, int type);
void *_ZN3sce4Json5Value10referArrayEv(struct value *self);
void _ZN3sce4Json5Array9push_backERKNS0_5ValueE(void *self, const struct value *v);
void _ZNK3sce4Json5Value8toStringERNS0_6StringE(const struct value *self, struct string *out);
struct iterator { void *at; };
struct iterator *_ZNK3sce4Json5Array5beginEv(struct iterator *result, const void *self);
struct iterator *_ZNK3sce4Json5Array3endEv(struct iterator *result, const void *self);
void _ZN3sce4Json5Array8iteratorD1Ev(struct iterator *self);
struct iterator *_ZN3sce4Json5Array8iteratorppEv(struct iterator *self);
struct value *_ZNK3sce4Json5Array8iteratordeEv(const struct iterator *self);
bool _ZNK3sce4Json5Array8iteratorneERKS2_(const struct iterator *self, const struct iterator *other);
uint64_t _ZNK3sce4Json6String6lengthEv(const struct string *self);
const struct value *_ZNK3sce4Json5ValueixEm(const struct value *self, uint64_t index);
void _ZN3sce4Json6StringC1Ev(struct string *self);
void _ZN3sce4Json6StringC1EPKc(struct string *self, const char *text);
void _ZN3sce4Json6StringD1Ev(struct string *self);
const char *_ZNK3sce4Json6String5c_strEv(const struct string *self);

#define INITIALIZE   _ZN3sce4Json11Initializer10initializeEPKNS0_13InitParameterE
#define SET_GLOBAL   _ZN3sce4Json11Initializer27setGlobalNullAccessCallBackEPFRKNS0_5ValueENS0_9ValueTypeEPS3_PvES7_
#define SET_OWN      _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_
#define TERMINATE    _ZN3sce4Json11Initializer9terminateEv
#define TO_STRING    _ZNK3sce4Json5Value8toStringERNS0_6StringE
#define C_STR        _ZNK3sce4Json6String5c_strEv
#define A_BEGIN      _ZNK3sce4Json5Array5beginEv
#define A_END        _ZNK3sce4Json5Array3endEv
#define IT_NEXT      _ZN3sce4Json5Array8iteratorppEv
#define IT_AT        _ZNK3sce4Json5Array8iteratordeEv
#define IT_NE        _ZNK3sce4Json5Array8iteratorneERKS2_
#define IT_DROP      _ZN3sce4Json5Array8iteratorD1Ev
#define NOT_INIT     (int)0x80848110
#define ALREADY_INIT (int)0x80848111
#define INVALID      (int)0x80848120

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the title's allocator: vtable slots 2 allocate, 3 free, 4 notifyError (json2.md 2.1) */
static int g_live;
static void *t_allocate(void *self, uint64_t size, void *user) { (void)self; (void)user; g_live++; return memset(malloc(size), 0xcd, size); }
static void t_free(void *self, void *m, void *user) { (void)self; (void)user; g_live--; free(m); }
static void t_notify(void *self, int error, uint64_t size, void *user) { (void)self; (void)error; (void)size; (void)user; }
static void t_dtor(void *self) { (void)self; }
static void *const t_vtable[] = { (void *)t_dtor, (void *)t_dtor, (void *)t_allocate, (void *)t_free, (void *)t_notify };
static struct { void *const *vtable; } g_alloc = { t_vtable };

/* the title's callback: reads the parent's type with no null check, then answers the Value it keeps
 * for the asked type (boolean, integer, unsigned, real, string), a null one for the others */
struct defaults { struct value v[6]; };
static int g_calls, g_asked, g_parent_type;
static const struct value *t_null_access(int asked, const struct value *parent, void *ctx)
{
	g_calls++;
	g_asked = asked;
	g_parent_type = _ZNK3sce4Json5Value7getTypeEv(parent);
	const struct defaults *d = ctx;
	return &d->v[asked >= 1 && asked <= 5 ? asked - 1 : 5];
}
static struct value g_own;
static const struct value *t_own(int asked, const struct value *parent, void *ctx)
{
	(void)asked; (void)parent; (void)ctx;
	return &g_own;
}

static const char *str(const struct value *v) { return _ZNK3sce4Json6String5c_strEv(_ZNK3sce4Json5Value9getStringEv(v)); }
static int parse(struct value *v, const char *t) { return _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(v, t, strlen(t)); }

static struct value g_doc;
static int stops(const char *key)       /* 7 when reading that member as a string stops the run */
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		(void)str(key ? _ZNK3sce4Json5ValueixEPKc(&g_doc, key) : &g_doc);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int exit_of(pid_t p)
{
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* toString (json2-title-i.md 5), as the title calls it: a new String, toString, c_str, strlen */
static void test_to_string(void)
{
	struct value v, back;
	struct string s;
	/* every byte the serialiser would quote or escape, UTF-8, and a slash */
	static const char raw[] = "data/a \"q\" \\ \n\t\x01\x7f \xc3\xa9";
	_ZN3sce4Json5ValueC1EPKc(&v, raw);
	_ZN3sce4Json6StringC1Ev(&s);
	TO_STRING(&v, &s);
	expect("toString: a string's characters, no quotes, no escapes", strcmp(C_STR(&s), raw), 0);
	expect("toString: the length", (long long)_ZNK3sce4Json6String6lengthEv(&s), (long long)strlen(raw));
	expect("toString: the value unchanged", v.type == 5 && strcmp(str(&v), raw) == 0, 1);
	expect("toString: a copy, not the value's own storage", C_STR(&s) != str(&v), 1);
	TO_STRING(&v, &s);
	expect("toString: sets the String, does not append", strcmp(C_STR(&s), raw), 0);
	TO_STRING(&v, (struct string *)(uintptr_t)v.payload);
	expect("toString: into the value's own String", strcmp(str(&v), raw), 0);
	_ZN3sce4Json5ValueD1Ev(&v);
	expect("toString: the text outlives the value", strcmp(C_STR(&s), raw), 0);

	_ZN3sce4Json5ValueC1EPKc(&v, "");
	TO_STRING(&v, &s);
	expect("toString: an empty string over a longer one", C_STR(&s)[0] == 0 && _ZNK3sce4Json6String6lengthEv(&s) == 0, 1);
	_ZN3sce4Json5ValueD1Ev(&v);

	/* the title's own round trip (0x171e8a0, 0x171ed20): JSON text kept in a string Value, given by
	 * toString and parsed again */
	_ZN3sce4Json5ValueC1EPKc(&v, "{\"level\":\"one\",\"loadFromStart\":true}");
	TO_STRING(&v, &s);
	_ZN3sce4Json5ValueC1Ev(&back);
	expect("toString: JSON text in a string parses back", parse(&back, C_STR(&s)) == 0 && back.type == 7 &&
	       strcmp(str(_ZNK3sce4Json5ValueixEPKc(&back, "level")), "one") == 0, 1);
	_ZN3sce4Json5ValueD1Ev(&back);
	_ZN3sce4Json5ValueD1Ev(&v);

	/* an escaped string from a document: the decoded characters */
	_ZN3sce4Json5ValueC1Ev(&v);
	expect("parse", parse(&v, "\"a\\/b\\u00e9\""), 0);
	TO_STRING(&v, &s);
	expect("toString: a parsed string is decoded", strcmp(C_STR(&s), "a/b\xc3\xa9"), 0);
	_ZN3sce4Json5ValueD1Ev(&v);

	/* the other types stop by name */
	for (int type = 0; type <= 7; type++) {
		if (type == 5)
			continue;
		char what[64];
		snprintf(what, sizeof what, "toString: type %d stops, no source", type);
		fflush(stdout);
		pid_t p = fork();
		if (p == 0) {
			_ZN3sce4Json5ValueC1ENS0_9ValueTypeE(&v, type);
			TO_STRING(&v, &s);
			_exit(0);
		}
		expect(what, exit_of(p), 7);
	}
	_ZN3sce4Json6StringD1Ev(&s);
}

/* elements seen by the title's loop (0x1897082..0x1897242); their integers as decimal digits */
static long long walk(const void *array, const struct value *holder)
{
	struct iterator it, end;
	long long seen = 0;
	expect("Array::iterator: begin and end answer the hidden pointer", A_BEGIN(&it, array) == &it && A_END(&end, array) == &end, 1);
	for (int n = 0; IT_NE(&it, &end) && n < 20; n++) {
		struct value *v = IT_AT(&it);
		if (v->parent != holder)
			return -1;
		seen = seen * 10 + *_ZNK3sce4Json5Value10getIntegerEv(v);
		if (IT_NEXT(&it) != &it)
			return -2;
	}
	IT_DROP(&end);
	IT_DROP(&it);
	return seen;
}

static void test_array_iterator(void)
{
	struct value v, copy, nine;
	_ZN3sce4Json5ValueC1Ev(&v);
	expect("parse", parse(&v, "[1,2,3]"), 0);
	void *a = _ZN3sce4Json5Value10referArrayEv(&v);
	expect("Array::iterator: a parsed array in order", walk(a, &v), 123);
	struct { struct iterator it; uint64_t guard; } sized = { { NULL }, 0x5a5a5a5a5a5a5a5a };
	A_BEGIN(&sized.it, a);
	expect("Array::iterator: 8 bytes written", (long long)sized.guard, 0x5a5a5a5a5a5a5a5a);
	expect("Array::iterator: gives the element itself", IT_AT(&sized.it) == _ZNK3sce4Json5ValueixEm(&v, 0), 1);

	/* ten more: the table grows twice under a live iterator */
	_ZN3sce4Json5ValueC1Ev(&nine);
	_ZN3sce4Json5Value3setEl(&nine, 9);
	for (int i = 0; i < 10; i++)
		_ZN3sce4Json5Array9push_backERKNS0_5ValueE(a, &nine);
	IT_NEXT(&sized.it);
	expect("Array::iterator: valid across push_back", sized.it.at && IT_AT(&sized.it) == _ZNK3sce4Json5ValueixEm(&v, 1), 1);
	IT_DROP(&sized.it);
	expect("Array::iterator: with the appended elements", walk(a, &v), 1239999999999);
	_ZN3sce4Json5ValueC1ERKS1_(&copy, &v);
	expect("Array::iterator: a copied array", walk(_ZN3sce4Json5Value10referArrayEv(&copy), &copy), 1239999999999);
	_ZN3sce4Json5ValueD1Ev(&copy);
	_ZN3sce4Json5ValueD1Ev(&nine);

	struct iterator it, end;
	_ZN3sce4Json5Value3setEd(&v, 0.0);
	const void *none = _ZNK3sce4Json5Value8getArrayEv(&v);    /* what the title gets for a value that is no array */
	A_BEGIN(&it, none);
	A_END(&end, none);
	expect("Array::iterator: an empty array, begin equals end", IT_NE(&it, &end), 0);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		(void)IT_AT(&end);
		_exit(0);
	}
	expect("Array::iterator: the end has no element, stops", exit_of(p), 7);
	_ZN3sce4Json5ValueD1Ev(&v);
}

int main(void)
{
	/* initialize(const InitParameter *): the title's three fields; what follows them on its stack
	 * (the canary) must not be read as InitParameter2's format */
	struct { void *allocator, *user; uint64_t size, canary; } param = { &g_alloc, NULL, 0x1400, 0xfeedfacecafef00d };
	uint8_t init[8], other[8];
	_ZN3sce4Json11InitializerC1Ev(init);
	_ZN3sce4Json11InitializerC1Ev(other);
	struct defaults d;
	expect("global callback: before initialize", SET_GLOBAL(init, t_null_access, &d), NOT_INIT);
	expect("initialize(InitParameter): null", INITIALIZE(init, NULL), INVALID);
	param.allocator = NULL;
	expect("initialize(InitParameter): no allocator", INITIALIZE(init, &param), INVALID);
	param.allocator = &g_alloc;
	int rc = INITIALIZE(init, &param);
	expect("initialize(InitParameter): the 0x18-byte block", rc, 0);
	if (rc) {
		printf("[json2-title-i] %d checks, %d bad (stopped: not initialised)\n", g_checks, g_bad);
		return 1;
	}
	expect("initialize(InitParameter): again", INITIALIZE(init, &param), ALREADY_INIT);

	/* set(double), in the title's own sequence for its default Values */
	struct string empty;
	for (int i = 0; i < 6; i++)
		_ZN3sce4Json5ValueC1Ev(&d.v[i]);
	_ZN3sce4Json5Value3setEb(&d.v[0], false);
	_ZN3sce4Json5Value3setEl(&d.v[1], -1);
	_ZN3sce4Json5Value3setEm(&d.v[2], UINT64_MAX);
	_ZN3sce4Json5Value3setEd(&d.v[3], 0.0);
	_ZN3sce4Json6StringC1EPKc(&empty, "");
	_ZN3sce4Json5Value3setERKNS0_6StringE(&d.v[4], &empty);
	_ZN3sce4Json6StringD1Ev(&empty);
	expect("set(double): 0.0 is a real", d.v[3].type == 4 && d.v[3].payload == 0, 1);
	struct value v;
	_ZN3sce4Json5ValueC1Ev(&v);
	int before = g_live;
	expect("parse", parse(&v, "[1,\"two\"]"), 0);
	_ZN3sce4Json5Value3setEd(&v, 1.5);
	expect("set(double): over an array, 1.5 and the array's blocks back",
	       v.type == 4 && *_ZNK3sce4Json5Value7getRealEv(&v) == 1.5 && g_live == before, 1);
	_ZN3sce4Json5Value3setEd(&v, (double)INFINITY);
	expect("set(double): infinity kept under the default format", v.type == 4 && isinf(*_ZNK3sce4Json5Value7getRealEv(&v)), 1);

	/* the global null-access callback */
	_ZN3sce4Json5ValueC1Ev(&g_doc);
	expect("parse", parse(&g_doc, "{\"n\":null,\"s\":\"text\",\"o\":{\"m\":null}}"), 0);
	const struct value *n = _ZNK3sce4Json5ValueixEPKc(&g_doc, "n");
	expect("no callback: a null member reads as the shared default", *_ZNK3sce4Json5Value10getIntegerEv(n), 0);
	expect("global callback: another Initializer", SET_GLOBAL(other, t_null_access, &d), NOT_INIT);
	expect("global callback: set", SET_GLOBAL(init, t_null_access, &d), 0);
	expect("global callback: an integer from the title's Value", *_ZNK3sce4Json5Value10getIntegerEv(n), -1);
	expect("global callback: one call, type 2, the parent an object", g_calls == 1 && g_asked == 2 && g_parent_type == 7, 1);
	expect("global callback: an unsigned", (long long)*_ZNK3sce4Json5Value11getUIntegerEv(n), -1);
	expect("global callback: the string is the title's own", _ZNK3sce4Json5Value9getStringEv(n) == (const void *)(uintptr_t)d.v[4].payload, 1);
	expect("global callback: an array, answered with a null Value: the empty default",
	       _ZNK3sce4Json5Array4sizeEv(_ZNK3sce4Json5Value8getArrayEv(n)), 0);
	expect("global callback: asked type 6", g_asked, 6);
	int calls = g_calls;
	expect("global callback: not for a member of another type", strcmp(str(_ZNK3sce4Json5ValueixEPKc(&g_doc, "s")), "text") == 0 &&
	       *_ZNK3sce4Json5Value10getBooleanEv(_ZNK3sce4Json5ValueixEPKc(&g_doc, "s")) == false && g_calls == calls, 1);
	expect("global callback: a missing key stops, its parent has no source", stops("missing"), 7);

	/* a callback of the root's own comes first */
	uint8_t procparam[0x40] = { 0 };
	*(uint32_t *)(void *)(procparam + 0x10) = 0x06000000;
	g_ariel.procparam = (void *)procparam;
	_ZN3sce4Json5ValueC1Ev(&g_own);
	_ZN3sce4Json5Value3setEl(&g_own, 77);
	calls = g_calls;
	expect("own callback: set", SET_OWN(&g_doc, t_own, NULL), 0);
	expect("own callback: before the global one", *_ZNK3sce4Json5Value10getIntegerEv(n) == 77 && g_calls == calls, 1);
	expect("own callback: removed", SET_OWN(&g_doc, NULL, NULL), 0);

	/* Value(const Value &) of a member: a root of its own, a deep copy */
	struct value copy;
	_ZN3sce4Json5ValueC1ERKS1_(&copy, _ZNK3sce4Json5ValueixEPKc(&g_doc, "o"));
	expect("Value(const Value &): no parent, no handlers", !copy.parent && !copy.aux, 1);
	expect("Value(const Value &): a deep copy, its members' parent the copy", copy.type == 7 &&
	       copy.payload != _ZNK3sce4Json5ValueixEPKc(&g_doc, "o")->payload &&
	       _ZNK3sce4Json5ValueixEPKc(&copy, "m")->parent == &copy, 1);
	_ZN3sce4Json5ValueD1Ev(&copy);

	/* referValue(const String &) */
	struct string key, missing;
	_ZN3sce4Json6StringC1EPKc(&key, "s");
	_ZN3sce4Json6StringC1EPKc(&missing, "missing");
	expect("referValue(key): the member itself", _ZN3sce4Json5Value10referValueERKNS0_6StringE(&g_doc, &key) ==
	       _ZNK3sce4Json5ValueixEPKc(&g_doc, "s"), 1);
	expect("referValue(key): a missing key is a null pointer",
	       (uintptr_t)_ZN3sce4Json5Value10referValueERKNS0_6StringE(&g_doc, &missing), 0);
	expect("referValue(key): not an object, a null pointer",
	       (uintptr_t)_ZN3sce4Json5Value10referValueERKNS0_6StringE(&v, &key), 0);
	_ZN3sce4Json6StringD1Ev(&key);
	_ZN3sce4Json6StringD1Ev(&missing);

	test_to_string();
	test_array_iterator();

	_ZN3sce4Json5ValueD1Ev(&g_doc);
	_ZN3sce4Json5ValueD1Ev(&v);
	_ZN3sce4Json5ValueD1Ev(&g_own);
	for (int i = 0; i < 6; i++)
		_ZN3sce4Json5ValueD1Ev(&d.v[i]);
	expect("terminate", TERMINATE(init), 0);
	expect("every block back", g_live, 0);

	/* terminate forgets the callback */
	expect("initialize after terminate", INITIALIZE(init, &param), 0);
	_ZN3sce4Json5ValueC1Ev(&g_doc);
	calls = g_calls;
	expect("terminate forgot the callback", str(&g_doc)[0] == 0 && g_calls == calls, 1);
	TERMINATE(init);
	printf("[json2-title-i] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
