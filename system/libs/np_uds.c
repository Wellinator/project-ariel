// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpUniversalDataSystem (UDS), offline (the author, 2026-11-07): a title
 * builds events (a name and a tree of typed properties) and posts them; on a console they go to
 * PSN and drive the trophy statistics, which are local and work offline. Ariel sends nothing: a
 * posted event goes to libSceNpTrophy2 (np_trophy2.h) for the context's owner, an _UnlockTrophy as
 * a direct unlock, any other as input to the title's statistics rules. Specification of the post,
 * the size estimate and the text: research/clean-room/np.md (3.2, rewritten clean-room
 * 2026-12-21). Ranks as in docs/PS5-ALIGNMENT.md: the error codes and the answers' order are one
 * emulator's (rank 6); the text EventToString writes is Ariel's own, RFC 8259 JSON on one line
 * (np.md 7, U2: the console's form is not known); EventEstimateSize answers the event's size
 * encoded in MessagePack under the public msgpack.org specification (U1, Ariel's choice). A case
 * whose console answer is not known stops the run, named.
 *
 * NP_UDS_MUTATION (0 in every real build) breaks one rule for the test's library controls
 * (system/Makefile builds 1..5): 1 every posted event is logged in full, without a bound; 2 an
 * object's keys are left out of the size; 3 a map or array of 16 members is sized with a one-byte
 * header; 4 a negative _trophy_id is posted as an unlock; 5 a
 * length of 65535 is sized with a 32-bit header.
 */
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "np_trophy2.h"
#include "process.h"

#ifndef NP_UDS_MUTATION
#define NP_UDS_MUTATION 0
#endif

/* src/NpUniversalDataSystem.hpp (signed decimals there) */
#define UDS_ERROR_INVALID_ARGUMENT   ((int)0x80553102)
#define UDS_ERROR_INVALID_EVENT_NAME ((int)0x8055310D)
#define UDS_ERROR_INVALID_KEY        ((int)0x80553114)
#define UDS_ERROR_NULL_VALUE         ((int)0x80553115)
#define UDS_ERROR_NULL_EVENT         ((int)0x80553116)
#define UDS_ERROR_NULL_OBJECT        ((int)0x80553119)
#define UDS_ERROR_NULL_ARRAY         ((int)0x8055311A)

enum { V_I32, V_U32, V_I64, V_U64, V_F32, V_F64, V_BOOL, V_STR, V_BIN, V_OBJ, V_ARR };

struct uds_object;
struct uds_array;
struct uds_value {
	int type;
	union {
		int64_t i;
		uint64_t u;
		float f;
		double d;
		struct { char *p; size_t n; } bytes;   /* string (nul-terminated) or binary */
		struct uds_object *obj;
		struct uds_array *arr;
	};
};
#define UDS_MAGIC_OBJECT 0x4f534455u   /* "UDSO" */
#define UDS_MAGIC_ARRAY  0x41534455u
#define UDS_MAGIC_EVENT  0x45534455u
struct uds_object { uint32_t magic; int top; size_t n, cap; struct { char *key; struct uds_value v; } *p; };
struct uds_array { uint32_t magic; int top; size_t n, cap; struct uds_value *v; };
struct uds_event { uint32_t magic; char *name; struct uds_object props; };

/* ---- the model ---- */

static void *uds_alloc(size_t n)
{
	void *m = calloc(1, n ? n : 1);
	if (!m)
		ariel_stop("libSceNpUniversalDataSystem: out of host memory\n");
	return m;
}

static char *uds_strdup(const char *s, size_t n)
{
	char *m = uds_alloc(n + 1);
	memcpy(m, s, n);
	return m;
}

static void value_free(struct uds_value *v);

static void object_clear(struct uds_object *o)
{
	for (size_t i = 0; i < o->n; i++) {
		free(o->p[i].key);
		value_free(&o->p[i].v);
	}
	free(o->p);
	o->p = NULL;
	o->n = o->cap = 0;
}

static void array_clear(struct uds_array *a)
{
	for (size_t i = 0; i < a->n; i++)
		value_free(&a->v[i]);
	free(a->v);
	a->v = NULL;
	a->n = a->cap = 0;
}

static void value_free(struct uds_value *v)
{
	if (v->type == V_STR || v->type == V_BIN) {
		free(v->bytes.p);
	} else if (v->type == V_OBJ) {
		object_clear(v->obj);
		v->obj->magic = 0;
		free(v->obj);
	} else if (v->type == V_ARR) {
		array_clear(v->arr);
		v->arr->magic = 0;
		free(v->arr);
	}
	v->type = V_I32;
	v->i = 0;
}

static struct uds_object *object_new(void)
{
	struct uds_object *o = uds_alloc(sizeof(*o));
	o->magic = UDS_MAGIC_OBJECT;
	return o;
}

static struct uds_array *array_new(void)
{
	struct uds_array *a = uds_alloc(sizeof(*a));
	a->magic = UDS_MAGIC_ARRAY;
	return a;
}

static void object_copy(struct uds_object *dst, const struct uds_object *src);
static void array_copy(struct uds_array *dst, const struct uds_array *src);

static struct uds_value value_clone(const struct uds_value *v)
{
	struct uds_value c = *v;
	if (v->type == V_STR || v->type == V_BIN) {
		c.bytes.p = uds_strdup(v->bytes.p, v->bytes.n);
	} else if (v->type == V_OBJ) {
		c.obj = object_new();
		object_copy(c.obj, v->obj);
	} else if (v->type == V_ARR) {
		c.arr = array_new();
		array_copy(c.arr, v->arr);
	}
	return c;
}

/* Set(key, value): replace in place, or append (UdsEvent.cpp, Set); takes ownership of v */
static struct uds_value *object_set(struct uds_object *o, const char *key, struct uds_value v)
{
	for (size_t i = 0; i < o->n; i++) {
		if (!strcmp(o->p[i].key, key)) {
			value_free(&o->p[i].v);
			o->p[i].v = v;
			return &o->p[i].v;
		}
	}
	if (o->n == o->cap) {
		o->cap = o->cap ? o->cap * 2 : 8;
		o->p = realloc(o->p, o->cap * sizeof(*o->p));
		if (!o->p)
			ariel_stop("libSceNpUniversalDataSystem: out of host memory\n");
	}
	o->p[o->n].key = uds_strdup(key, strlen(key));
	o->p[o->n].v = v;
	return &o->p[o->n++].v;
}

static struct uds_value *array_add(struct uds_array *a, struct uds_value v)
{
	if (a->n == a->cap) {
		a->cap = a->cap ? a->cap * 2 : 8;
		a->v = realloc(a->v, a->cap * sizeof(*a->v));
		if (!a->v)
			ariel_stop("libSceNpUniversalDataSystem: out of host memory\n");
	}
	a->v[a->n] = v;
	return &a->v[a->n++];
}

static void object_copy(struct uds_object *dst, const struct uds_object *src)
{
	for (size_t i = 0; i < src->n; i++)
		object_set(dst, src->p[i].key, value_clone(&src->p[i].v));
}

static void array_copy(struct uds_array *dst, const struct uds_array *src)
{
	for (size_t i = 0; i < src->n; i++)
		array_add(dst, value_clone(&src->v[i]));
}

static const struct uds_value *object_find(const struct uds_object *o, const char *key)
{
	for (size_t i = 0; i < o->n; i++)
		if (!strcmp(o->p[i].key, key))
			return &o->p[i].v;
	return NULL;
}

/* ---- an event as text (research/clean-room/np.md 7, U2: RFC 8259 JSON on one line) ---- */

/* a growing text, always NUL-terminated */
struct uds_text { char *p; size_t n, cap; };

static void text_put(struct uds_text *t, const char *s, size_t n)
{
	if (t->n + n + 1 > t->cap) {
		size_t cap = t->cap ? t->cap : 256;
		while (t->n + n + 1 > cap)
			cap *= 2;
		char *grown = realloc(t->p, cap);
		if (!grown)
			ariel_stop("libSceNpUniversalDataSystem: out of host memory\n");
		t->p = grown;
		t->cap = cap;
	}
	memcpy(t->p + t->n, s, n);
	t->n += n;
	t->p[t->n] = 0;
}

static void text_str(struct uds_text *t, const char *s) { text_put(t, s, strlen(s)); }

static void text_fmt(struct uds_text *t, const char *fmt, ...)
{
	char buf[64];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	text_put(t, buf, n < 0 ? 0 : (size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1);
}

/* a JSON string: '"' and '\' escaped, control characters as \b \f \n \r \t or \u00XX, every other
 * byte as it is (RFC 8259 section 7) */
static void text_json_string(struct uds_text *t, const char *s, size_t n)
{
	text_put(t, "\"", 1);
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)s[i];
		const char *esc = c == '"' ? "\\\"" : c == '\\' ? "\\\\" : c == '\b' ? "\\b" : c == '\f' ? "\\f" :
				  c == '\n' ? "\\n" : c == '\r' ? "\\r" : c == '\t' ? "\\t" : NULL;
		if (esc)
			text_str(t, esc);
		else if (c < 0x20)
			text_fmt(t, "\\u%04x", c);
		else
			text_put(t, (const char *)&c, 1);
	}
	text_put(t, "\"", 1);
}

/* a real in the shortest decimal form that reads back as the same value; NaN and the infinities as
 * strings (JSON has no number for them) */
static void text_real(struct uds_text *t, double v, int is_float)
{
	if (isnan(v)) {
		text_str(t, "\"NaN\"");
		return;
	}
	if (isinf(v)) {
		text_str(t, v > 0 ? "\"Infinity\"" : "\"-Infinity\"");
		return;
	}
	char buf[40];
	for (int digits = 1; digits <= 17; digits++) {
		snprintf(buf, sizeof buf, "%.*g", digits, v);
		if (is_float ? strtof(buf, NULL) == (float)v : strtod(buf, NULL) == v)
			break;
	}
	text_str(t, buf);
}

static void text_object(struct uds_text *t, const struct uds_object *o);

static void text_value(struct uds_text *t, const struct uds_value *v)
{
	switch (v->type) {
	case V_I32:
	case V_I64:
		text_fmt(t, "%lld", (long long)v->i);
		break;
	case V_U32:
	case V_U64:
		text_fmt(t, "%llu", (unsigned long long)v->u);
		break;
	case V_F32:
		text_real(t, v->f, 1);
		break;
	case V_F64:
		text_real(t, v->d, 0);
		break;
	case V_BOOL:
		text_str(t, v->u ? "true" : "false");
		break;
	case V_STR:
		text_json_string(t, v->bytes.p, v->bytes.n);
		break;
	case V_BIN:
		text_put(t, "\"", 1);
		for (size_t i = 0; i < v->bytes.n; i++)
			text_fmt(t, "%02x", (unsigned char)v->bytes.p[i]);
		text_put(t, "\"", 1);
		break;
	case V_OBJ:
		text_object(t, v->obj);
		break;
	case V_ARR:
		text_put(t, "[", 1);
		for (size_t i = 0; i < v->arr->n; i++) {
			if (i)
				text_put(t, ",", 1);
			text_value(t, &v->arr->v[i]);
		}
		text_put(t, "]", 1);
		break;
	}
}

static void text_object(struct uds_text *t, const struct uds_object *o)
{
	text_put(t, "{", 1);
	for (size_t i = 0; i < o->n; i++) {
		if (i)
			text_put(t, ",", 1);
		text_json_string(t, o->p[i].key, strlen(o->p[i].key));
		text_put(t, ":", 1);
		text_value(t, &o->p[i].v);
	}
	text_put(t, "}", 1);
}

/* {"eventName":"<name>","properties":{...}}; the caller frees t->p */
static void text_event(struct uds_text *t, const struct uds_event *e)
{
	text_str(t, "{\"eventName\":");
	text_json_string(t, e->name, strlen(e->name));
	text_str(t, ",\"properties\":");
	text_object(t, &e->props);
	text_put(t, "}", 1);
}

/* ---- an event's size (research/clean-room/np.md 7, U1): its bytes encoded in MessagePack
 * (msgpack.org specification), a map {eventName, properties}, each header in its smallest form;
 * the 32-bit kinds as 32-bit values, the 64-bit kinds as 64-bit ones ---- */

/* a header that carries a length or a count n: one byte while n is under the family's 'inline_end'
 * (0: no such form), else a format byte and n in 8 bits (strings and binaries only), 16 or 32 */
static uint64_t length_header_bytes(uint64_t n, uint64_t inline_end, int has_8bit)
{
	if (n < inline_end)
		return 1;
	if (has_8bit && n <= UINT8_MAX)
		return 2;
	return n <= UINT16_MAX - (NP_UDS_MUTATION == 5) ? 3 : 5;
}

#define MEMBERS_INLINE_END (NP_UDS_MUTATION == 3 ? 17 : 16)

static uint64_t text_bytes(uint64_t n) { return length_header_bytes(n, 32, 1) + n; }

/* the bytes MessagePack takes for a value and of everything inside it */
static uint64_t value_bytes(const struct uds_value *v)
{
	/* the kinds of one size: a format byte and the value, a boolean the format byte alone */
	static const uint8_t scalar[] = {
		[V_I32] = 5, [V_U32] = 5, [V_F32] = 5, [V_I64] = 9, [V_U64] = 9, [V_F64] = 9, [V_BOOL] = 1,
	};
	uint64_t bytes;
	switch (v->type) {
	case V_STR:
		return text_bytes(v->bytes.n);
	case V_BIN:
		return length_header_bytes(v->bytes.n, 0, 1) + v->bytes.n;
	case V_OBJ:
		bytes = length_header_bytes(v->obj->n, MEMBERS_INLINE_END, 0);
		for (size_t i = 0; i < v->obj->n; i++)
			bytes += (NP_UDS_MUTATION == 2 ? 0 : text_bytes(strlen(v->obj->p[i].key))) +
				 value_bytes(&v->obj->p[i].v);
		return bytes;
	case V_ARR:
		bytes = length_header_bytes(v->arr->n, MEMBERS_INLINE_END, 0);
		for (size_t i = 0; i < v->arr->n; i++)
			bytes += value_bytes(&v->arr->v[i]);
		return bytes;
	default:
		return scalar[v->type];
	}
}

/* the whole event: a map of two, each entry a name and a value */
static uint64_t event_bytes(const struct uds_event *e)
{
	const struct uds_value props = { .type = V_OBJ, .obj = (struct uds_object *)&e->props };
	return length_header_bytes(2, MEMBERS_INLINE_END, 0) + text_bytes(strlen("eventName")) +
	       text_bytes(strlen(e->name)) + text_bytes(strlen("properties")) + value_bytes(&props);
}

/* ---- an event's properties as paths, for libSceNpTrophy2 (np_trophy2.h; np.md 3.3) ---- */

struct uds_props { struct trophy2_property *p; unsigned n, cap; };

static void props_add(struct uds_props *ps, const char *path, const struct uds_value *v)
{
	if (ps->n == ps->cap) {
		unsigned cap = ps->cap ? ps->cap * 2 : 16;
		struct trophy2_property *grown = realloc(ps->p, cap * sizeof *grown);
		if (!grown)
			ariel_stop("libSceNpUniversalDataSystem: out of host memory\n");
		ps->p = grown;
		ps->cap = cap;
	}
	struct trophy2_property *p = &ps->p[ps->n++];
	struct uds_text text = { 0 };
	text_value(&text, v);
	*p = (struct trophy2_property){ .path = uds_strdup(path, strlen(path)), .kind = TROPHY2_PROP_OTHER,
					.text = text.p };
	if ((v->type == V_I32 || v->type == V_I64) && v->i >= 0) {
		p->kind = TROPHY2_PROP_UNSIGNED;
		p->value = (uint64_t)v->i;
	} else if (v->type == V_U32 || v->type == V_U64) {
		p->kind = TROPHY2_PROP_UNSIGNED;
		p->value = v->u;
	} else if (v->type == V_STR) {
		p->kind = TROPHY2_PROP_STRING;
		p->str = v->bytes.p;
	}
}

/* key k is "k", key j of an object at k is "k.j", and so on down; an array is one value */
static void props_collect(struct uds_props *ps, const struct uds_object *o, const char *prefix)
{
	for (size_t i = 0; i < o->n; i++) {
		size_t l = strlen(prefix) + strlen(o->p[i].key) + 2;
		char *path = uds_alloc(l);
		snprintf(path, l, "%s%s%s", prefix, prefix[0] ? "." : "", o->p[i].key);
		if (o->p[i].v.type == V_OBJ)
			props_collect(ps, o->p[i].v.obj, path);
		else
			props_add(ps, path, &o->p[i].v);
		free(path);
	}
}

static void props_free(struct uds_props *ps)
{
	for (unsigned i = 0; i < ps->n; i++) {
		free((char *)ps->p[i].path);
		free((char *)ps->p[i].text);
	}
	free(ps->p);
}

/* ---- the library ---- */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;   /* contexts */
static int g_next_context = 1;                                /* NP_UNIVERSAL_DATA_SYSTEM_CONTEXT_DEFAULT */
#define UDS_MAX_CONTEXTS 16     /* live contexts: Ariel's limit (AnyPS5 keeps a map, unbounded) */
static struct { int id; int32_t user_id; uint32_t service_label; } g_ctx[UDS_MAX_CONTEXTS];
static uint64_t g_pool_size;

/* int sceNpUniversalDataSystemInitialize(const InitParam *): {size 16, pool size} (SceTypes.hpp) */
int sceNpUniversalDataSystemInitialize(const uint64_t *param)
{
	ARIEL_CALL("%p (size %#lx, pool %#lx)", (const void *)param, param ? (unsigned long)param[0] : 0ul,
		   param ? (unsigned long)param[1] : 0ul);
	if (!param || param[0] != 16)
		ariel_stop("sceNpUniversalDataSystemInitialize: a null parameter or a size other than 16 (AnyPS5 throws: the console's answer is not known)\n");
	g_pool_size = param[1];
	return 0;
}

int sceNpUniversalDataSystemTerminate(void)
{
	ARIEL_CALL("");
	return 0;
}

/* the memory statistics: the pool size given at Initialize, nothing in use (Ariel's events live
 * in host memory, not in the pool) */
int sceNpUniversalDataSystemGetMemoryStat(uint64_t *stat)
{
	ARIEL_CALL("%p", (void *)stat);
	if (!stat)
		ariel_stop("sceNpUniversalDataSystemGetMemoryStat: a null output (AnyPS5 throws: the console's answer is not known)\n");
	stat[0] = g_pool_size;
	stat[1] = stat[2] = 0;
	return 0;
}

int sceNpUniversalDataSystemCreateContext(int *context, int user_id, uint32_t service_label, uint64_t options)
{
	ARIEL_CALL("%p, %d, %u, %#lx", (void *)context, user_id, service_label, (unsigned long)options);
	if (!context)
		ariel_stop("sceNpUniversalDataSystemCreateContext: a null output (AnyPS5 throws: the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	int slot = -1;
	for (int i = 0; i < UDS_MAX_CONTEXTS && slot < 0; i++)
		if (!g_ctx[i].id)
			slot = i;
	if (slot < 0)
		ariel_stop("sceNpUniversalDataSystemCreateContext: more than 16 live contexts in Ariel\n");
	*context = g_ctx[slot].id = g_next_context++;
	g_ctx[slot].user_id = user_id;
	g_ctx[slot].service_label = service_label;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the context's owner forgotten (AnyPS5 Context.cpp); its later events are ignored */
int sceNpUniversalDataSystemDestroyContext(int context)
{
	ARIEL_CALL("%d", context);
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < UDS_MAX_CONTEXTS; i++)
		if (g_ctx[i].id && g_ctx[i].id == context)
			g_ctx[i].id = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* 0 with the context's owner, -1 for a context not created or destroyed */
static int context_owner(int context, int32_t *user, uint32_t *label)
{
	int r = -1;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < UDS_MAX_CONTEXTS; i++)
		if (g_ctx[i].id && g_ctx[i].id == context) {
			*user = g_ctx[i].user_id;
			*label = g_ctx[i].service_label;
			r = 0;
		}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceNpUniversalDataSystemRegisterContext(int context, int handle, uint64_t options)
{
	ARIEL_CALL("%d, %d, %#lx", context, handle, (unsigned long)options);
	return 0;
}

/* a handle carries no state: always 1 (NP_UNIVERSAL_DATA_SYSTEM_HANDLE_DEFAULT) */
int sceNpUniversalDataSystemCreateHandle(int *handle)
{
	ARIEL_CALL("%p", (void *)handle);
	if (!handle)
		ariel_stop("sceNpUniversalDataSystemCreateHandle: a null output (AnyPS5 throws: the console's answer is not known)\n");
	*handle = 1;
	return 0;
}

int sceNpUniversalDataSystemDestroyHandle(int handle)
{
	ARIEL_CALL("%d", handle);
	return 0;
}

/* the handle carries no state: aborting it answers 0 (AnyPS5 libSceNpUniversalDataSystem/src/Handle.cpp:23-25) */
int sceNpUniversalDataSystemAbortHandle(int handle)
{
	ARIEL_CALL("%d", handle);
	return 0;
}

/* events */

int sceNpUniversalDataSystemCreateEvent(const char *name, const struct uds_object *prop, struct uds_event **event,
					struct uds_object **prop_ptr)
{
	ARIEL_CALL_HOT("\"%s\", %p, %p, %p", name ? name : "(null)", (const void *)prop, (void *)event, (void *)prop_ptr);
	if (!name || !name[0])
		return UDS_ERROR_INVALID_EVENT_NAME;
	if (!event)
		return UDS_ERROR_INVALID_ARGUMENT;
	struct uds_event *e = uds_alloc(sizeof(*e));
	e->magic = UDS_MAGIC_EVENT;
	e->name = uds_strdup(name, strlen(name));
	e->props.magic = UDS_MAGIC_OBJECT;
	if (prop)
		object_copy(&e->props, prop);
	*event = e;
	if (prop_ptr)
		*prop_ptr = &e->props;
	return 0;
}

int sceNpUniversalDataSystemDestroyEvent(struct uds_event *e)
{
	ARIEL_CALL_HOT("%p", (void *)e);
	if (!e || e->magic != UDS_MAGIC_EVENT)
		return 0;   /* AnyPS5 ignores what it did not create */
	object_clear(&e->props);
	e->props.magic = e->magic = 0;
	free(e->name);
	free(e);
	return 0;
}

/* an event CreateEvent returned and DestroyEvent has not freed (the magic DestroyEvent clears) */
static void event_check(const struct uds_event *e, const char *fn)
{
	if (!e || e->magic != UDS_MAGIC_EVENT) {
		char why[160];
		snprintf(why, sizeof why, "%s: %s event (no source gives the console's answer)\n", fn,
			 e ? "not a live" : "a null");
		ariel_stop(why);
	}
}

#define UDS_EVENTS_LOGGED 64    /* posted events shown in full (Ariel's choice: titles post thousands) */
static unsigned g_events_logged;

/* an _UnlockTrophy: its top-level _trophy_id, an Int32 of 0 or more, unlocks that trophy */
static void post_unlock(const struct uds_event *e, int live, int32_t user, uint32_t label, int context)
{
	const struct uds_value *id = object_find(&e->props, "_trophy_id");
	const char *why = !live ? "the context was never created or was destroyed" :
			  !id ? "no _trophy_id" :
			  id->type != V_I32 ? "a _trophy_id that is not an Int32" :
			  id->i < 0 && NP_UDS_MUTATION != 4 ? "a negative _trophy_id" : NULL;
	if (why) {
		printf("[uds] _UnlockTrophy on context %d ignored: %s\n", context, why);
		return;
	}
	ariel_trophy2_post_unlock(user, label, (int32_t)id->i);
}

/* int sceNpUniversalDataSystemPostEvent(int context, int handle, const SceNpUniversalDataSystemEvent
 * *event, uint64_t options): 0 for any live event; nothing is sent (offline), the event goes to
 * libSceNpTrophy2 for the context's owner. The handle and the options are not read. */
int sceNpUniversalDataSystemPostEvent(int context, int handle, const struct uds_event *e, uint64_t options)
{
	ARIEL_CALL_HOT("%d, %d, %p, %#lx", context, handle, (const void *)e, (unsigned long)options);
	event_check(e, "sceNpUniversalDataSystemPostEvent");
	int32_t user = 0;
	uint32_t label = 0;
	int live = context_owner(context, &user, &label) == 0;
	if (!strcmp(e->name, "_UnlockTrophy")) {
		post_unlock(e, live, user, label, context);
		return 0;
	}
	if (__atomic_fetch_add(&g_events_logged, 1, __ATOMIC_RELAXED) < UDS_EVENTS_LOGGED || NP_UDS_MUTATION == 1) {
		struct uds_text t = { 0 };
		text_event(&t, e);
		printf("[uds] event on context %d: %s\n", context, t.p);
		free(t.p);
	}
	if (!live)
		return 0;
	struct uds_props ps = { 0 };
	props_collect(&ps, &e->props, "");
	ariel_trophy2_post_event(user, label, e->name, ps.p, ps.n);
	props_free(&ps);
	return 0;
}

/* int sceNpUniversalDataSystemEventEstimateSize(const SceNpUniversalDataSystemEvent *, size_t *):
 * a null event NULL_EVENT, then a null size INVALID_ARGUMENT (rank 6); the value: U1 */
int sceNpUniversalDataSystemEventEstimateSize(const struct uds_event *e, uint64_t *size)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)e, (void *)size);
	if (!e)
		return UDS_ERROR_NULL_EVENT;
	if (!size)
		return UDS_ERROR_INVALID_ARGUMENT;
	*size = event_bytes(e);
	return 0;
}

/* int sceNpUniversalDataSystemEventToString(const SceNpUniversalDataSystemEvent *, char *buf,
 * size_t size, size_t *length): a null event NULL_EVENT, then no buffer and no length
 * INVALID_ARGUMENT (rank 6). buf: at most size - 1 bytes of the text and a NUL (nothing for size
 * 0); length: the whole text's length without the NUL. The text: U2. */
int sceNpUniversalDataSystemEventToString(const struct uds_event *e, char *buf, uint64_t size, uint64_t *length)
{
	ARIEL_CALL("%p, %p, %#lx, %p", (const void *)e, (void *)buf, (unsigned long)size, (void *)length);
	if (!e)
		return UDS_ERROR_NULL_EVENT;
	if (!buf && !length)
		return UDS_ERROR_INVALID_ARGUMENT;
	struct uds_text t = { 0 };
	text_event(&t, e);
	if (buf && size) {
		size_t n = t.n < size - 1 ? t.n : (size_t)(size - 1);
		memcpy(buf, t.p, n);
		buf[n] = 0;
	}
	if (length)
		*length = t.n;
	free(t.p);
	return 0;
}

/* property objects */

int sceNpUniversalDataSystemCreateEventPropertyObject(struct uds_object **out)
{
	ARIEL_CALL_HOT("%p", (void *)out);
	if (!out)
		return UDS_ERROR_INVALID_ARGUMENT;
	*out = object_new();
	(*out)->top = 1;
	return 0;
}

/* only an object the title created is freed; a stored copy belongs to its parent (AnyPS5's
 * registry ignores it) */
int sceNpUniversalDataSystemDestroyEventPropertyObject(struct uds_object *o)
{
	ARIEL_CALL_HOT("%p", (void *)o);
	if (o && o->magic == UDS_MAGIC_OBJECT && o->top) {
		object_clear(o);
		o->magic = 0;
		free(o);
	}
	return 0;
}

static int obj_check(const struct uds_object *o, const char *key)
{
	if (!o)
		return UDS_ERROR_NULL_OBJECT;
	if (!key || !key[0])
		return UDS_ERROR_INVALID_KEY;
	return 0;
}

#define UDS_OBJ_SCALAR(suffix, ctype, vtype, field, fmt)                                                  \
	int sceNpUniversalDataSystemEventPropertyObjectSet##suffix(struct uds_object *o, const char *key, \
								    ctype value)                          \
	{                                                                                                 \
		ARIEL_CALL_HOT("%p, \"%s\", " fmt, (void *)o, key ? key : "(null)", value);              \
		int r = obj_check(o, key);                                                                \
		if (r)                                                                                    \
			return r;                                                                         \
		struct uds_value v = { .type = vtype };                                                   \
		v.field = value;                                                                          \
		object_set(o, key, v);                                                                    \
		return 0;                                                                                 \
	}
UDS_OBJ_SCALAR(Int32, int32_t, V_I32, i, "%d")
UDS_OBJ_SCALAR(UInt32, uint32_t, V_U32, u, "%u")
UDS_OBJ_SCALAR(Int64, int64_t, V_I64, i, "%ld")
UDS_OBJ_SCALAR(UInt64, uint64_t, V_U64, u, "%lu")
UDS_OBJ_SCALAR(Float32, float, V_F32, f, "%g")
UDS_OBJ_SCALAR(Float64, double, V_F64, d, "%g")

int sceNpUniversalDataSystemEventPropertyObjectSetBool(struct uds_object *o, const char *key, _Bool value)
{
	ARIEL_CALL_HOT("%p, \"%s\", %d", (void *)o, key ? key : "(null)", value);
	int r = obj_check(o, key);
	if (r)
		return r;
	object_set(o, key, (struct uds_value){ .type = V_BOOL, .u = value ? 1 : 0 });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyObjectSetString(struct uds_object *o, const char *key, const char *value)
{
	ARIEL_CALL_HOT("%p, \"%s\", \"%s\"", (void *)o, key ? key : "(null)", value ? value : "(null)");
	int r = obj_check(o, key);
	if (r)
		return r;
	if (!value)
		return UDS_ERROR_NULL_VALUE;
	size_t n = strlen(value);
	object_set(o, key, (struct uds_value){ .type = V_STR, .bytes = { uds_strdup(value, n), n } });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyObjectSetBinary(struct uds_object *o, const char *key, const void *value,
							  uint64_t n)
{
	ARIEL_CALL_HOT("%p, \"%s\", %p, %#lx", (void *)o, key ? key : "(null)", value, (unsigned long)n);
	int r = obj_check(o, key);
	if (r)
		return r;
	if (!value)
		return UDS_ERROR_NULL_VALUE;
	object_set(o, key, (struct uds_value){ .type = V_BIN, .bytes = { uds_strdup(value, n), n } });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyObjectSetObject(struct uds_object *o, const char *key,
							  const struct uds_object *value, struct uds_object **stored)
{
	ARIEL_CALL_HOT("%p, \"%s\", %p, %p", (void *)o, key ? key : "(null)", (const void *)value, (void *)stored);
	int r = obj_check(o, key);
	if (r)
		return r;
	struct uds_value v = { .type = V_OBJ, .obj = object_new() };
	if (value)
		object_copy(v.obj, value);
	if (stored)
		*stored = v.obj;
	object_set(o, key, v);
	return 0;
}

int sceNpUniversalDataSystemEventPropertyObjectSetArray(struct uds_object *o, const char *key,
							 const struct uds_array *value, struct uds_array **stored)
{
	ARIEL_CALL_HOT("%p, \"%s\", %p, %p", (void *)o, key ? key : "(null)", (const void *)value, (void *)stored);
	int r = obj_check(o, key);
	if (r)
		return r;
	struct uds_value v = { .type = V_ARR, .arr = array_new() };
	if (value)
		array_copy(v.arr, value);
	if (stored)
		*stored = v.arr;
	object_set(o, key, v);
	return 0;
}

/* property arrays */

int sceNpUniversalDataSystemCreateEventPropertyArray(struct uds_array **out)
{
	ARIEL_CALL_HOT("%p", (void *)out);
	if (!out)
		return UDS_ERROR_INVALID_ARGUMENT;
	*out = array_new();
	(*out)->top = 1;
	return 0;
}

int sceNpUniversalDataSystemDestroyEventPropertyArray(struct uds_array *a)
{
	ARIEL_CALL_HOT("%p", (void *)a);
	if (a && a->magic == UDS_MAGIC_ARRAY && a->top) {
		array_clear(a);
		a->magic = 0;
		free(a);
	}
	return 0;
}

#define UDS_ARR_SCALAR(suffix, ctype, vtype, field, fmt)                                                     \
	int sceNpUniversalDataSystemEventPropertyArraySet##suffix(struct uds_array *a, ctype value)         \
	{                                                                                                    \
		ARIEL_CALL_HOT("%p, " fmt, (void *)a, value);                                               \
		if (!a)                                                                                      \
			return UDS_ERROR_NULL_ARRAY;                                                         \
		struct uds_value v = { .type = vtype };                                                      \
		v.field = value;                                                                             \
		array_add(a, v);                                                                             \
		return 0;                                                                                    \
	}
UDS_ARR_SCALAR(Int32, int32_t, V_I32, i, "%d")
UDS_ARR_SCALAR(UInt32, uint32_t, V_U32, u, "%u")
UDS_ARR_SCALAR(Int64, int64_t, V_I64, i, "%ld")
UDS_ARR_SCALAR(UInt64, uint64_t, V_U64, u, "%lu")
UDS_ARR_SCALAR(Float32, float, V_F32, f, "%g")
UDS_ARR_SCALAR(Float64, double, V_F64, d, "%g")

int sceNpUniversalDataSystemEventPropertyArraySetBool(struct uds_array *a, _Bool value)
{
	ARIEL_CALL_HOT("%p, %d", (void *)a, value);
	if (!a)
		return UDS_ERROR_NULL_ARRAY;
	array_add(a, (struct uds_value){ .type = V_BOOL, .u = value ? 1 : 0 });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyArraySetString(struct uds_array *a, const char *value)
{
	ARIEL_CALL_HOT("%p, \"%s\"", (void *)a, value ? value : "(null)");
	if (!a)
		return UDS_ERROR_NULL_ARRAY;
	if (!value)
		return UDS_ERROR_NULL_VALUE;
	size_t n = strlen(value);
	array_add(a, (struct uds_value){ .type = V_STR, .bytes = { uds_strdup(value, n), n } });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyArraySetBinary(struct uds_array *a, const void *value, uint64_t n)
{
	ARIEL_CALL_HOT("%p, %p, %#lx", (void *)a, value, (unsigned long)n);
	if (!a)
		return UDS_ERROR_NULL_ARRAY;
	if (!value)
		return UDS_ERROR_NULL_VALUE;
	array_add(a, (struct uds_value){ .type = V_BIN, .bytes = { uds_strdup(value, n), n } });
	return 0;
}

int sceNpUniversalDataSystemEventPropertyArraySetObject(struct uds_array *a, const struct uds_object *value,
							 struct uds_object **stored)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)a, (const void *)value, (void *)stored);
	if (!a)
		return UDS_ERROR_NULL_ARRAY;
	struct uds_value v = { .type = V_OBJ, .obj = object_new() };
	if (value)
		object_copy(v.obj, value);
	if (stored)
		*stored = v.obj;
	array_add(a, v);
	return 0;
}

int sceNpUniversalDataSystemEventPropertyArraySetArray(struct uds_array *a, const struct uds_array *value,
							struct uds_array **stored)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)a, (const void *)value, (void *)stored);
	if (!a)
		return UDS_ERROR_NULL_ARRAY;
	struct uds_value v = { .type = V_ARR, .arr = array_new() };
	if (value)
		array_copy(v.arr, value);
	if (stored)
		*stored = v.arr;
	array_add(a, v);
	return 0;
}
