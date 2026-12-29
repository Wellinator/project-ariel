// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceJson2 (sce::Json), the C++ JSON library PS5 titles and system modules link
 * (title A's PSN.prx and libSceNpCppWebApi.prx, title C's eboot, title F's and title I's eboots).
 *
 * Title I's rows: research/clean-room/json2-title-i.md. The rest is
 * written from research/clean-room/json2.md (the behaviour a title sees, with sources and ranks),
 * RFC 8259 (the JSON grammar), the Itanium C++ ABI (mangled names, `this` first, a class result
 * through a hidden pointer, `bool` in one byte) and ISO C (printf "%.17g", strcmp order). Section
 * numbers below ("spec 5.2") are that file's.
 *
 * Design (Ariel's own; the spec leaves storage to the implementer, spec 2.2):
 * - A Value is the 32-byte object the title holds (spec 2.1). A string, array or object Value points
 *   at an 8-byte handle of its own, and the handle at the library's storage.
 * - Text: a 24-byte header {bytes, length} and, when not empty, a block of length + 1 bytes.
 * - Arrays: a table of pointers to separately allocated elements (the Value and a link to the next
 *   one), so an element never moves while others are appended. An iterator is an element pointer,
 *   NULL past the end, and stays valid while others are appended.
 * - Objects: one allocated member per key, holding the title-visible Pair (key String, 8 reserved
 *   bytes, Value at +0x10) and a link to the next member in key order; a table of the members
 *   sorted by key (strcmp) answers lookups by binary search and indexes in O(1). An iterator is a
 *   member pointer and stays valid while other members are inserted.
 * - Each collection's storage remembers the Value holding it (NULL for an Array or Object the
 *   title built itself): new entries take it as their parent (spec 2.3).
 * - Copies are made into a temporary first and then adopted, so a source living inside the
 *   destination's own tree is copied as it was (spec 4.3, 4.5).
 * - Every byte after `initialize` comes from the title's MemAllocator (spec 2.2); the shared
 *   defaults of spec 2.4 are static and own no storage, so nothing can free them.
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

/* ValueType (spec 2) */
enum { JT_NULL, JT_BOOLEAN, JT_INTEGER, JT_UINTEGER, JT_REAL, JT_STRING, JT_ARRAY, JT_OBJECT, JT_LAST = JT_OBJECT };

/* error codes (spec 2) */
#define JSON_ERR_PARSE        ((int)0x80848101u)
#define JSON_ERR_NOMEM        ((int)0x80848102u)
#define JSON_ERR_HAS_PARENT   ((int)0x80848104u)
#define JSON_ERR_NOT_INIT     ((int)0x80848110u)
#define JSON_ERR_ALREADY_INIT ((int)0x80848111u)
#define JSON_ERR_SPECIAL      ((int)0x80848114u)
#define JSON_ERR_NO_KEY       ((int)0x80848115u)
#define JSON_ERR_PAST_END     ((int)0x80848116u)
#define JSON_ERR_NOT_OBJECT   ((int)0x80848117u)
#define JSON_ERR_NOT_LIST     ((int)0x80848118u)
#define JSON_ERR_INVALID      ((int)0x80848120u)

#ifndef JSON2_MUTATION
#define JSON2_MUTATION 0        /* 1..7: one of title I's rows broken, for test_json2_title_i's controls */
#endif

#define JSON_MAX_DEPTH 512      /* spec 8 and 9 D3 (rank 6) */

/* ---- the objects the title sees (spec 2.1) ---- */
struct jaux;
typedef struct jvalue {
	struct jvalue *parent;
	struct jaux *aux;
	uint64_t payload;       /* bool in byte 0, int64, uint64, double bits, or a handle pointer */
	uint32_t reserved;
	int32_t type;
} jvalue;
_Static_assert(sizeof(jvalue) == 32, "Value is 32 bytes (spec 2.1)");
_Static_assert(offsetof(jvalue, type) == 28, "Value type at +28 (spec 2.1)");

struct jtext {                  /* a String's 24-byte header (spec 4.2) */
	char *bytes;            /* NULL while empty */
	uint32_t length;
	uint32_t unused;
	uint64_t spare;
};
_Static_assert(sizeof(struct jtext) == 24, "text header is 24 bytes (spec 4.2)");
struct jstring { struct jtext *text; };

struct jarray_store {
	jvalue **slot;
	uint64_t count, cap;
	jvalue *holder;
};
struct jarray { struct jarray_store *store; };
struct jelement {               /* what every slot points at: the Value first */
	jvalue value;
	struct jelement *next;
};
struct jarray_iterator { struct jelement *at; };
_Static_assert(sizeof(struct jarray_iterator) == 8, "Array::iterator is 8 bytes (json2-title-i.md 6)");

struct jmember {
	struct jstring key;     /* the Pair: key +0, reserved +8, value +0x10 (spec 2.1) */
	uint64_t reserved;
	jvalue value;
	struct jmember *next;   /* the next member in key order */
};
_Static_assert(offsetof(struct jmember, value) == 0x10, "Pair value at +0x10 (spec 2.1)");
struct jobject_store {
	struct jmember **sorted;
	uint64_t count, cap;
	struct jmember *first;
	jvalue *holder;
};
struct jobject { struct jobject_store *store; };
struct jiterator { struct jmember *at; };

struct jhandler { void *fn, *ctx; };    /* 16 bytes (spec 5.1) */
struct jaux {                           /* 72 bytes at Value+8 (spec 5.1) */
	void *null_fn, *null_ctx;
	jvalue *fallback;
	struct jhandler *mismatch, *special, *element;
	uint64_t zero[3];
};
_Static_assert(sizeof(struct jaux) == 72, "auxiliary record is 72 bytes (spec 5.1)");

typedef const jvalue *(*null_access_fn)(int asked, jvalue *parent, void *ctx);
typedef const jvalue *(*mismatch_fn)(int asked, jvalue *value, jvalue *parent, void *ctx);
typedef jvalue *(*special_fn)(jvalue *result, int function, double x, jvalue *parent, void *ctx, bool *error);
typedef void (*element_fn)(int error, const struct jstring *key, const uint64_t *index, const jvalue *parent,
			   const jvalue *value, void *ctx);

struct init_param {             /* InitParameter2, 0x28 bytes (spec 2.1) */
	void *allocator;
	void *user;
	uint64_t file_buffer_size;
	int32_t float_format;
	uint8_t reserved[0x0c];
};
_Static_assert(sizeof(struct init_param) == 0x28, "InitParameter2 is 0x28 bytes (spec 2.1)");

struct init_param_v1 {          /* InitParameter, 0x18 bytes: no special-float format (json2-title-i.md 2) */
	void *allocator;
	void *user;
	uint64_t file_buffer_size;
};
_Static_assert(sizeof(struct init_param_v1) == 0x18, "InitParameter is 0x18 bytes (json2-title-i.md 2)");

/* ---- stops ---- */
__attribute__((noreturn, format(printf, 1, 2))) static void json_stop(const char *fmt, ...)
{
	char why[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	ariel_stop(why);
	abort();
}

/* ---- the library-wide state (spec 3) ---- */
struct lib_state {
	int on;
	void *allocator;        /* the title's MemAllocator */
	void *user;
	uint64_t file_buffer_size;
	int32_t float_format;
	void *context;          /* the 24-byte block taken at initialize */
	void *null_fn, *null_ctx;       /* the global null-access callback (json2-title-i.md 3) */
};
static pthread_mutex_t g_init_lock = PTHREAD_MUTEX_INITIALIZER;   /* initialize / terminate, one at a time */
static pthread_mutex_t g_state_lock = PTHREAD_MUTEX_INITIALIZER;  /* every read and change of g_lib */
static struct lib_state g_lib = { .float_format = 2 };

static struct lib_state lib_now(void)
{
	pthread_mutex_lock(&g_state_lock);
	struct lib_state s = g_lib;
	pthread_mutex_unlock(&g_state_lock);
	return s;
}

/* the title's allocator through its vtable: slot 2 allocate, 3 free, 4 notifyError (spec 2.1) */
typedef void *(*alloc_slot)(void *self, size_t size, void *user);
typedef void (*free_slot)(void *self, void *memory, void *user);
typedef void (*notify_slot)(void *self, int error, size_t size, void *user);
static void *const *vtable_of(void *allocator) { return *(void *const **)allocator; }

/* a block from the title; a failure is notified once (spec 2.2); nothing while not initialised */
static void *mem_get(size_t size)
{
	struct lib_state s = lib_now();
	if (!s.on)
		return NULL;
	void *p = ((alloc_slot)vtable_of(s.allocator)[2])(s.allocator, size, s.user);
	if (!p)
		((notify_slot)vtable_of(s.allocator)[4])(s.allocator, JSON_ERR_NOMEM, size, s.user);
	return p;
}

static void mem_put(void *p)
{
	if (!p)
		return;
	struct lib_state s = lib_now();
	if (!s.on)
		return;
	((free_slot)vtable_of(s.allocator)[3])(s.allocator, p, s.user);
}

/* ---- the shared defaults (spec 2.4): static, no storage of their own ---- */
static const bool k_false;
static const int64_t k_zero_int;
static const uint64_t k_zero_uint;
static const double k_zero_real;
static struct jstring g_empty_string;
static struct jarray g_empty_array;
static struct jobject g_empty_object;
static jvalue g_null;           /* the shared null Value; the library never changes it */

/* ---- handler calls (spec 5.2): one at a time; none from inside one ---- */
static pthread_mutex_t g_handler_lock = PTHREAD_MUTEX_INITIALIZER;
static uintptr_t g_handler_thread;      /* the thread inside a handler, 0 when none */

static bool handler_enter(void)
{
	uintptr_t self = (uintptr_t)pthread_self();
	if (__atomic_load_n(&g_handler_thread, __ATOMIC_ACQUIRE) == self)
		return false;   /* a library call made by the handler itself: as if none were set */
	pthread_mutex_lock(&g_handler_lock);
	__atomic_store_n(&g_handler_thread, self, __ATOMIC_RELEASE);
	return true;
}

static void handler_leave(void)
{
	__atomic_store_n(&g_handler_thread, 0, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&g_handler_lock);
}

static jvalue *root_of(const jvalue *v)
{
	while (v->parent)
		v = v->parent;
	return (jvalue *)v;
}

static void *handle_of(const jvalue *v) { return (void *)(uintptr_t)v->payload; }
static struct jtext *text_of(const jvalue *v) { return ((struct jstring *)handle_of(v))->text; }
static struct jarray_store *array_of(const jvalue *v) { return ((struct jarray *)handle_of(v))->store; }
static struct jobject_store *object_of(const jvalue *v) { return ((struct jobject *)handle_of(v))->store; }

/* ---- text ---- */
static const char *text_cstr(const struct jtext *t) { return t && t->bytes ? t->bytes : ""; }

static struct jtext *text_new(const char *p, size_t n)
{
	if (n >= UINT32_MAX)
		return NULL;
	struct jtext *t = mem_get(sizeof *t);
	if (!t)
		return NULL;
	memset(t, 0, sizeof *t);
	if (n) {
		t->bytes = mem_get(n + 1);
		if (!t->bytes) {
			mem_put(t);
			return NULL;
		}
		memcpy(t->bytes, p, n);
		t->bytes[n] = 0;
		t->length = (uint32_t)n;
	}
	return t;
}

static void text_free(struct jtext *t)
{
	if (!t)
		return;
	mem_put(t->bytes);
	mem_put(t);
}

/* t's characters become head (its own, kept) + p[0..n); one exact block; p may lie inside t */
static int text_splice(struct jtext *t, size_t keep, const char *p, size_t n)
{
	size_t total = keep + n;
	if (total >= UINT32_MAX)
		return -1;
	char *bytes = NULL;
	if (total) {
		bytes = mem_get(total + 1);
		if (!bytes)
			return -1;
		if (keep)
			memcpy(bytes, t->bytes, keep);
		if (n)
			memcpy(bytes + keep, p, n);
		bytes[total] = 0;
	}
	mem_put(t->bytes);
	t->bytes = bytes;
	t->length = (uint32_t)total;
	return 0;
}
static int text_append(struct jtext *t, const char *p, size_t n) { return n ? text_splice(t, t->length, p, n) : 0; }
static int text_assign(struct jtext *t, const char *p, size_t n) { return text_splice(t, 0, p, n); }

/* ---- collections ---- */
static struct jarray_store *array_store_new(jvalue *holder)
{
	struct jarray_store *s = mem_get(sizeof *s);
	if (s) {
		memset(s, 0, sizeof *s);
		s->holder = holder;
	}
	return s;
}

static struct jobject_store *object_store_new(jvalue *holder)
{
	struct jobject_store *s = mem_get(sizeof *s);
	if (s) {
		memset(s, 0, sizeof *s);
		s->holder = holder;
	}
	return s;
}

/* a pointer table with room for one more entry */
static int table_room(void ***table, uint64_t count, uint64_t *cap)
{
	if (count < *cap)
		return 0;
	uint64_t want = *cap ? *cap * 2 : 8;
	void **grown = mem_get(want * sizeof *grown);
	if (!grown)
		return -1;
	if (count)
		memcpy(grown, *table, count * sizeof *grown);
	mem_put(*table);
	*table = grown;
	*cap = want;
	return 0;
}

static void release_payload(jvalue *v);
static void release_aux(jvalue *v);

static void element_free(jvalue *e)
{
	release_payload(e);
	release_aux(e);
	mem_put(e);
}

static void array_store_empty(struct jarray_store *s)
{
	for (uint64_t i = 0; i < s->count; i++)
		element_free(s->slot[i]);
	s->count = 0;
}

static void array_store_free(struct jarray_store *s)
{
	if (!s)
		return;
	array_store_empty(s);
	mem_put(s->slot);
	mem_put(s);
}

/* a new null element, not yet in a table */
static jvalue *element_new(jvalue *parent)
{
	struct jelement *e = mem_get(sizeof *e);
	if (!e)
		return NULL;
	memset(e, 0, sizeof *e);
	e->value.parent = parent;
	return &e->value;
}

static int array_store_append(struct jarray_store *s, jvalue *e)
{
	if (table_room((void ***)&s->slot, s->count, &s->cap))
		return -1;
	if (s->count)
		((struct jelement *)s->slot[s->count - 1])->next = (struct jelement *)e;
	s->slot[s->count++] = e;
	return 0;
}

static void member_free(struct jmember *m)
{
	text_free(m->key.text);
	release_payload(&m->value);
	release_aux(&m->value);
	mem_put(m);
}

static void object_store_empty(struct jobject_store *s)
{
	struct jmember *m = s->first;
	while (m) {
		struct jmember *next = m->next;
		member_free(m);
		m = next;
	}
	s->first = NULL;
	s->count = 0;
}

static void object_store_free(struct jobject_store *s)
{
	if (!s)
		return;
	object_store_empty(s);
	mem_put(s->sorted);
	mem_put(s);
}

static const char *member_key(const struct jmember *m) { return text_cstr(m->key.text); }

/* the member with that key, or NULL and *pos the place it would take (keys in strcmp order, spec 4.3) */
static struct jmember *object_store_find(const struct jobject_store *s, const char *key, uint64_t *pos)
{
	uint64_t lo = 0, hi = s->count;
	while (lo < hi) {
		uint64_t mid = lo + (hi - lo) / 2;
		int c = strcmp(key, member_key(s->sorted[mid]));
		if (c == 0) {
			if (pos)
				*pos = mid;
			return s->sorted[mid];
		}
		if (c < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	if (pos)
		*pos = lo;
	return NULL;
}

static struct jmember *member_new(const char *key, size_t n, jvalue *parent)
{
	struct jmember *m = mem_get(sizeof *m);
	if (!m)
		return NULL;
	memset(m, 0, sizeof *m);
	m->key.text = text_new(key, n);
	if (!m->key.text) {
		mem_put(m);
		return NULL;
	}
	m->value.parent = parent;
	return m;
}

/* a new null member at pos of the key order */
static struct jmember *object_store_insert(struct jobject_store *s, uint64_t pos, const char *key)
{
	if (table_room((void ***)&s->sorted, s->count, &s->cap))
		return NULL;
	struct jmember *m = member_new(key, strlen(key), s->holder);
	if (!m)
		return NULL;
	if (pos == 0) {
		m->next = s->first;
		s->first = m;
	} else {
		m->next = s->sorted[pos - 1]->next;
		s->sorted[pos - 1]->next = m;
	}
	memmove(s->sorted + pos + 1, s->sorted + pos, (s->count - pos) * sizeof *s->sorted);
	s->sorted[pos] = m;
	s->count++;
	return m;
}

static struct jmember *object_store_get(struct jobject_store *s, const char *key)
{
	uint64_t pos;
	struct jmember *m = object_store_find(s, key, &pos);
	return m ? m : object_store_insert(s, pos, key);
}

/* ---- Value payloads ---- */
static bool is_collection(int type) { return type == JT_ARRAY || type == JT_OBJECT; }
static bool has_handle(int type) { return type == JT_STRING || is_collection(type); }

/* the entries of v's collection take v as their parent and holder */
static void set_holder(jvalue *v)
{
	if (v->type == JT_ARRAY) {
		struct jarray_store *s = array_of(v);
		s->holder = v;
		for (uint64_t i = 0; i < s->count; i++)
			s->slot[i]->parent = v;
	} else if (v->type == JT_OBJECT) {
		struct jobject_store *s = object_of(v);
		s->holder = v;
		for (struct jmember *m = s->first; m; m = m->next)
			m->value.parent = v;
	}
}

static void release_payload(jvalue *v)
{
	switch (v->type) {
	case JT_STRING:
		text_free(text_of(v));
		mem_put(handle_of(v));
		break;
	case JT_ARRAY:
		array_store_free(array_of(v));
		mem_put(handle_of(v));
		break;
	case JT_OBJECT:
		object_store_free(object_of(v));
		mem_put(handle_of(v));
		break;
	}
	v->type = JT_NULL;
	v->payload = 0;
}

/* the handler records, then the fallback and its payload, then the record (spec 4.5 ~Value) */
static void release_aux(jvalue *v)
{
	struct jaux *a = v->aux;
	if (!a)
		return;
	mem_put(a->mismatch);
	mem_put(a->special);
	mem_put(a->element);
	if (a->fallback) {
		release_payload(a->fallback);
		mem_put(a->fallback);
	}
	mem_put(a);
	v->aux = NULL;
}

/* v (holding no payload) given an 8-byte handle aimed at storage */
static int put_handle(jvalue *v, int type, void *storage)
{
	void **h = mem_get(sizeof *h);
	if (!h)
		return -1;
	*h = storage;
	v->type = type;
	v->payload = (uintptr_t)h;
	return 0;
}

static int make_string(jvalue *v, const char *p, size_t n)
{
	struct jtext *t = text_new(p, n);
	if (!t)
		return -1;
	if (put_handle(v, JT_STRING, t)) {
		text_free(t);
		return -1;
	}
	return 0;
}

/* v (holding no payload) an empty value of that type */
static int make_empty(jvalue *v, int type)
{
	v->payload = 0;
	v->type = type;
	if (type == JT_STRING) {
		v->type = JT_NULL;
		return make_string(v, NULL, 0);
	}
	if (type == JT_ARRAY) {
		v->type = JT_NULL;
		struct jarray_store *s = array_store_new(v);
		if (!s || put_handle(v, JT_ARRAY, s)) {
			array_store_free(s);
			return -1;
		}
	} else if (type == JT_OBJECT) {
		v->type = JT_NULL;
		struct jobject_store *s = object_store_new(v);
		if (!s || put_handle(v, JT_OBJECT, s)) {
			object_store_free(s);
			return -1;
		}
	}
	return 0;
}

static int value_copy(jvalue *dst, const jvalue *src);

static struct jarray_store *array_store_copy(const struct jarray_store *src, jvalue *holder)
{
	struct jarray_store *s = array_store_new(holder);
	if (!s)
		return NULL;
	for (uint64_t i = 0; i < src->count; i++) {
		jvalue *e = element_new(holder);
		if (!e)
			goto fail;
		if (value_copy(e, src->slot[i]) || array_store_append(s, e)) {
			element_free(e);
			goto fail;
		}
	}
	return s;
fail:
	array_store_free(s);
	return NULL;
}

static struct jobject_store *object_store_copy(const struct jobject_store *src, jvalue *holder)
{
	struct jobject_store *s = object_store_new(holder);
	if (!s)
		return NULL;
	struct jmember *tail = NULL;
	for (const struct jmember *from = src->first; from; from = from->next) {
		if (table_room((void ***)&s->sorted, s->count, &s->cap))
			goto fail;
		const char *key = member_key(from);
		struct jmember *m = member_new(key, strlen(key), holder);
		if (!m)
			goto fail;
		if (value_copy(&m->value, &from->value)) {
			member_free(m);
			goto fail;
		}
		if (tail)
			tail->next = m;
		else
			s->first = m;
		tail = m;
		s->sorted[s->count++] = m;
	}
	return s;
fail:
	object_store_free(s);
	return NULL;
}

/* dst (holding no payload) a deep copy of src's type and payload; its entries' parent dst; reals
 * as they are (fix_reals applies spec 5.4 / 6 once the copy is in place) */
static int value_copy(jvalue *dst, const jvalue *src)
{
	switch (src->type) {
	case JT_STRING: {
		const struct jtext *t = text_of(src);
		return make_string(dst, t->bytes, t->length);
	}
	case JT_ARRAY: {
		struct jarray_store *s = array_store_copy(array_of(src), dst);
		if (!s || put_handle(dst, JT_ARRAY, s)) {
			array_store_free(s);
			return -1;
		}
		return 0;
	}
	case JT_OBJECT: {
		struct jobject_store *s = object_store_copy(object_of(src), dst);
		if (!s || put_handle(dst, JT_OBJECT, s)) {
			object_store_free(s);
			return -1;
		}
		return 0;
	}
	default:
		dst->type = src->type;
		dst->payload = src->payload;
		return 0;
	}
}

/* dst takes tmp's payload: the same handle type keeps dst's handle (spec 4.5 set), the storage
 * swapped in; dst's old payload goes with tmp */
static void adopt(jvalue *dst, jvalue *tmp)
{
	if (dst->type == tmp->type && has_handle(dst->type)) {
		void **dh = handle_of(dst), **th = handle_of(tmp);
		void *old = *dh;
		*dh = *th;
		*th = old;
		release_payload(tmp);
	} else {
		release_payload(dst);
		dst->type = tmp->type;
		dst->payload = tmp->payload;
		tmp->type = JT_NULL;
		tmp->payload = 0;
	}
	set_holder(dst);
}

static void release_value(jvalue *v)
{
	release_payload(v);
	release_aux(v);
}

/* ---- reals (spec 5.4, 6) ---- */
static double real_of(const jvalue *v)
{
	double x;
	memcpy(&x, &v->payload, sizeof x);
	return x;
}

static void put_real_bits(jvalue *v, double x)
{
	v->type = JT_REAL;
	memcpy(&v->payload, &x, sizeof x);
}

static bool real_is_finite(double x) { return __builtin_isfinite(x); }

static const char *special_token(double x) { return __builtin_isnan(x) ? "nan" : x < 0 ? "-inf" : "inf"; }

/* v (holding no payload) takes the real x: a non-finite one while initialised goes to the root's
 * special-float handler (function 1), else by the format (spec 5.4, 6) */
static void store_real(jvalue *v, double x, bool may_call)
{
	struct lib_state s = lib_now();
	if (real_is_finite(x) || !s.on) {
		put_real_bits(v, x);
		return;
	}
	struct jaux *a = root_of(v)->aux;
	struct jhandler *h = a ? a->special : NULL;
	if (may_call && h && h->fn && handler_enter()) {
		jvalue answer;
		memset(&answer, 0, sizeof answer);
		((special_fn)h->fn)(&answer, 1, x, v->parent, h->ctx, NULL);
		handler_leave();
		jvalue tmp;
		memset(&tmp, 0, sizeof tmp);
		if (!value_copy(&tmp, &answer)) {
			adopt(v, &tmp);
			if (v->type == JT_REAL && !real_is_finite(real_of(v))) {
				double y = real_of(v);
				v->type = JT_NULL;
				v->payload = 0;
				store_real(v, y, false);
			}
		}
		release_value(&answer);
		return;
	}
	switch (s.float_format) {
	case 0:
		if (make_string(v, special_token(x), strlen(special_token(x))))
			v->type = JT_NULL;
		break;
	case 1:
		v->type = JT_NULL;
		v->payload = 0;
		break;
	default:
		put_real_bits(v, x);
		break;
	}
}

/* a copy just put in place: its non-finite reals by the rules above (spec 9 D4) */
static void fix_reals(jvalue *v)
{
	if (v->type == JT_REAL && !real_is_finite(real_of(v))) {
		double x = real_of(v);
		v->type = JT_NULL;
		v->payload = 0;
		store_real(v, x, true);
	} else if (v->type == JT_ARRAY) {
		struct jarray_store *s = array_of(v);
		for (uint64_t i = 0; i < s->count; i++)
			fix_reals(s->slot[i]);
	} else if (v->type == JT_OBJECT) {
		for (struct jmember *m = object_of(v)->first; m; m = m->next)
			fix_reals(&m->value);
	}
}

/* dst becomes a copy of src (snapshot first: src may live inside dst) */
static void assign_value(jvalue *dst, const jvalue *src)
{
	jvalue tmp;
	memset(&tmp, 0, sizeof tmp);
	if (value_copy(&tmp, src))
		return;
	adopt(dst, &tmp);
	fix_reals(dst);
}

/* ---- handlers for the getters (spec 5.2) ---- */
static const jvalue *call_null_access(const jvalue *v, int asked, bool *called)
{
	*called = false;
	struct lib_state s = lib_now();
	struct jaux *a = root_of(v)->aux;
	/* the root's own callback, else the global one (json2-title-i.md 3) */
	bool global = !a || !a->null_fn;
	void *fn = global ? s.null_fn : a->null_fn, *ctx = global ? s.null_ctx : a->null_ctx;
	if (JSON2_MUTATION == 1 && global)
		fn = NULL;
	if (!fn || !s.on || !handler_enter())
		return NULL;
	if (global && !v->parent)
		json_stop("libSceJson2: the global null-access callback for a null Value with no parent (asked type %d): "
			  "no source for the parent the console passes (research/clean-room/json2-title-i.md)\n", asked);
	*called = true;
	const jvalue *r = ((null_access_fn)fn)(asked, v->parent, ctx);
	handler_leave();
	return r;
}

static const jvalue *call_mismatch(const jvalue *v, int asked, bool *called)
{
	*called = false;
	struct jaux *a = root_of(v)->aux;
	struct jhandler *h = a ? a->mismatch : NULL;
	if (!h || !h->fn || !lib_now().on || !handler_enter())
		return NULL;
	*called = true;
	const jvalue *r = ((mismatch_fn)h->fn)(asked, (jvalue *)v, v->parent, h->ctx);
	handler_leave();
	return r;
}

static bool type_fits(const jvalue *v, int asked)
{
	if (v->type == asked)
		return true;
	return (asked == JT_INTEGER || asked == JT_UINTEGER) && (v->type == JT_INTEGER || v->type == JT_UINTEGER);
}

static const void *answer_of(const jvalue *v)
{
	return has_handle(v->type) ? handle_of(v) : (const void *)&v->payload;
}

static const void *typed_get(const jvalue *v, int asked, const void *fallback)
{
	if (type_fits(v, asked))
		return answer_of(v);
	bool called = false;
	const jvalue *r = NULL;
	if (v->type == JT_NULL)
		r = call_null_access(v, asked, &called);
	if (v->type != JT_NULL || !called)
		r = call_mismatch(v, asked, &called);
	if (r && type_fits(r, asked))
		return answer_of(r);
	return fallback;
}

/* ---- failed lookups (spec 5.3) ---- */
static const jvalue *lookup_failed(const jvalue *v, int error, const struct jstring *key, const uint64_t *index)
{
	bool on = lib_now().on;
	struct jaux *a = root_of(v)->aux;
	const jvalue *answer;
	if (a && a->fallback)
		answer = a->fallback;
	else if (key && !on)
		answer = NULL;
	else
		answer = &g_null;
	struct jhandler *h = a ? a->element : NULL;
	if (on && h && h->fn && v != a->fallback && v != &g_null && handler_enter()) {
		((element_fn)h->fn)(error, key, index, v->parent, v, h->ctx);
		handler_leave();
	}
	return answer;
}

static const jvalue *find_key(const jvalue *v, const struct jstring *key)
{
	if (!key->text)
		return &g_null;
	if (v->type != JT_OBJECT)
		return lookup_failed(v, JSON_ERR_NOT_OBJECT, key, NULL);
	struct jmember *m = object_store_find(object_of(v), text_cstr(key->text), NULL);
	return m ? &m->value : lookup_failed(v, JSON_ERR_NO_KEY, key, NULL);
}

static jvalue *entry_at(const jvalue *v, uint64_t index)
{
	if (v->type == JT_ARRAY) {
		struct jarray_store *s = array_of(v);
		return index < s->count ? s->slot[index] : NULL;
	}
	if (v->type == JT_OBJECT) {
		struct jobject_store *s = object_of(v);
		return index < s->count ? &s->sorted[index]->value : NULL;
	}
	return NULL;
}

static const jvalue *find_index(const jvalue *v, uint64_t index)
{
	jvalue *e = entry_at(v, index);
	if (e)
		return e;
	return lookup_failed(v, is_collection(v->type) ? JSON_ERR_PAST_END : JSON_ERR_NOT_LIST, NULL, &index);
}

/* =================== Initializer, InitParameter2, MemAllocator (spec 4.1) =================== */

void _ZN3sce4Json11InitializerC1Ev(uint8_t *self)
{
	ARIEL_CALL("%p", (void *)self);
	self[0] = 0;
}

/* both forms of initialize; a null parameter block comes as a null allocator */
static int lib_initialize(uint8_t *self, void *allocator, void *user, uint64_t file_buffer_size, int32_t float_format)
{
	pthread_mutex_lock(&g_init_lock);
	int rc = 0;
	if (lib_now().on || self[0])
		rc = JSON_ERR_ALREADY_INIT;
	else if (!allocator || (uint32_t)float_format > 2)
		rc = JSON_ERR_INVALID;
	if (rc) {
		pthread_mutex_unlock(&g_init_lock);
		printf("[json2] initialize: %#x\n", (unsigned)rc);
		return rc;
	}
	/* the first call to the title's allocator; its failure is not notified (spec 2.2) */
	uint64_t *context = ((alloc_slot)vtable_of(allocator)[2])(allocator, 24, user);
	if (!context) {
		pthread_mutex_unlock(&g_init_lock);
		printf("[json2] initialize: the 24-byte context could not be allocated\n");
		return JSON_ERR_NOMEM;
	}
	context[0] = (uintptr_t)allocator;
	context[1] = (uintptr_t)user;
	context[2] = file_buffer_size;
	pthread_mutex_lock(&g_state_lock);
	g_lib.allocator = allocator;
	g_lib.user = user;
	g_lib.file_buffer_size = file_buffer_size;
	g_lib.float_format = float_format;
	g_lib.context = context;
	g_lib.on = 1;
	pthread_mutex_unlock(&g_state_lock);
	self[0] = 1;
	pthread_mutex_unlock(&g_init_lock);
	return 0;
}

int _ZN3sce4Json11Initializer10initializeEPKNS0_14InitParameter2E(uint8_t *self, const struct init_param *p)
{
	ARIEL_CALL("%p, %p", (void *)self, (const void *)p);
	if (!p || lib_now().on || self[0])      /* already initialised: answered without reading p */
		return lib_initialize(self, NULL, NULL, 0, 2);
	return lib_initialize(self, p->allocator, p->user, p->file_buffer_size, p->float_format);
}

/* the older block ends at 0x18: the format is the library's default, never read past the block */
int _ZN3sce4Json11Initializer10initializeEPKNS0_13InitParameterE(uint8_t *self, const struct init_param_v1 *p)
{
	ARIEL_CALL("%p, %p", (void *)self, (const void *)p);
	if (!p || lib_now().on || self[0])      /* already initialised: answered without reading p */
		return lib_initialize(self, NULL, NULL, 0, 2);
	int32_t format = JSON2_MUTATION == 2 ? ((const struct init_param *)(const void *)p)->float_format : 2;
	return lib_initialize(self, p->allocator, p->user, p->file_buffer_size, format);
}

/* Initializer::setGlobalNullAccessCallBack (json2-title-i.md 3); terminate forgets the callback */
int _ZN3sce4Json11Initializer27setGlobalNullAccessCallBackEPFRKNS0_5ValueENS0_9ValueTypeEPS3_PvES7_(uint8_t *self, void *fn, void *ctx)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, fn, ctx);
	pthread_mutex_lock(&g_state_lock);
	int rc = g_lib.on && self[0] ? 0 : JSON_ERR_NOT_INIT;
	if (!rc) {
		g_lib.null_fn = fn;
		g_lib.null_ctx = ctx;
	}
	pthread_mutex_unlock(&g_state_lock);
	return rc;
}

static int lib_terminate(uint8_t *self)
{
	pthread_mutex_lock(&g_init_lock);
	struct lib_state s = lib_now();
	if (!s.on || !self[0]) {
		pthread_mutex_unlock(&g_init_lock);
		return JSON_ERR_NOT_INIT;
	}
	((free_slot)vtable_of(s.allocator)[3])(s.allocator, s.context, s.user);
	pthread_mutex_lock(&g_state_lock);
	memset(&g_lib, 0, sizeof g_lib);
	g_lib.float_format = 2;
	pthread_mutex_unlock(&g_state_lock);
	self[0] = 0;
	pthread_mutex_unlock(&g_init_lock);
	return 0;
}

int _ZN3sce4Json11Initializer9terminateEv(uint8_t *self)
{
	ARIEL_CALL("%p", (void *)self);
	return lib_terminate(self);
}

void _ZN3sce4Json11InitializerD1Ev(uint8_t *self)
{
	ARIEL_CALL("%p", (void *)self);
	(void)lib_terminate(self);
}

void _ZN3sce4Json14InitParameter2C1Ev(struct init_param *self)
{
	ARIEL_CALL("%p", (void *)self);
	memset(self, 0, sizeof *self);
	self->float_format = 2;
}

void _ZN3sce4Json14InitParameter212setAllocatorEPNS0_12MemAllocatorEPv(struct init_param *self, void *allocator, void *user)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, allocator, user);
	self->allocator = allocator;
	self->user = user;
}

void _ZN3sce4Json14InitParameter217setFileBufferSizeEm(struct init_param *self, uint64_t size)
{
	ARIEL_CALL("%p, %#llx", (void *)self, (unsigned long long)size);
	self->file_buffer_size = size;
}

void _ZN3sce4Json14InitParameter225setSpecialFloatFormatTypeENS0_22SpecialFloatFormatTypeE(struct init_param *self, int32_t type)
{
	ARIEL_CALL("%p, %d", (void *)self, type);
	self->float_format = type;
}

/* the abstract class's table: any slot reached before the title's own constructor stops the run */
static void pure_virtual_slot(void)
{
	json_stop("libSceJson2: pure virtual call through sce::Json::MemAllocator's own vtable\n");
}
static void (*const k_abstract_allocator[6])(void) = {
	pure_virtual_slot, pure_virtual_slot, pure_virtual_slot, pure_virtual_slot, pure_virtual_slot, pure_virtual_slot,
};

void _ZN3sce4Json12MemAllocatorC2Ev(void *self)
{
	ARIEL_CALL("%p", self);
	*(const void **)self = (const void *)k_abstract_allocator;
}

void _ZN3sce4Json12MemAllocatorD2Ev(void *self)
{
	ARIEL_CALL("%p", self);
}

/* =================== String (spec 4.2) =================== */

void _ZN3sce4Json6StringC1Ev(struct jstring *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	self->text = text_new(NULL, 0);
}

void _ZN3sce4Json6StringC1EPKc(struct jstring *self, const char *s)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)s);
	if (!s)
		s = "";
	self->text = text_new(s, strlen(s));
}

void _ZN3sce4Json6StringC1ERKS1_(struct jstring *self, const struct jstring *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	/* a source with no storage: the copy has none either (spec 9 D5) */
	self->text = other->text ? text_new(other->text->bytes, other->text->length) : NULL;
}

void _ZN3sce4Json6StringD1Ev(struct jstring *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	text_free(self->text);
	self->text = NULL;
}

const char *_ZNK3sce4Json6String5c_strEv(const struct jstring *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return text_cstr(self->text);
}

uint64_t _ZNK3sce4Json6String6lengthEv(const struct jstring *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return self->text ? self->text->length : 0;
}

struct jstring *_ZN3sce4Json6StringaSERKS1_(struct jstring *self, const struct jstring *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	if (!other->text || other->text == self->text)
		return self;
	if (!self->text) {
		self->text = text_new(other->text->bytes, other->text->length);
		return self;
	}
	(void)text_assign(self->text, other->text->bytes, other->text->length);
	return self;
}

bool _ZNK3sce4Json6StringeqEPKc(const struct jstring *self, const char *s)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (const void *)s);
	return s && strcmp(text_cstr(self->text), s) == 0;
}

/* =================== Object and its iterator (spec 4.3) =================== */

void _ZN3sce4Json6ObjectC1Ev(struct jobject *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	self->store = object_store_new(NULL);
}

void _ZN3sce4Json6ObjectC1ERKS1_(struct jobject *self, const struct jobject *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	self->store = other->store ? object_store_copy(other->store, NULL) : NULL;
	if (self->store)
		for (struct jmember *m = self->store->first; m; m = m->next)
			fix_reals(&m->value);
}

void _ZN3sce4Json6ObjectD1Ev(struct jobject *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	object_store_free(self->store);
	self->store = NULL;
}

void _ZN3sce4Json6Object5clearEv(struct jobject *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self->store)
		object_store_empty(self->store);
}

struct jobject *_ZN3sce4Json6ObjectaSERKS1_(struct jobject *self, const struct jobject *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	if (self == other || !other->store || self->store == other->store)
		return self;
	jvalue *holder = self->store ? self->store->holder : NULL;
	struct jobject_store *copy = object_store_copy(other->store, holder);   /* before the old goes */
	if (!copy)
		return self;
	struct jobject_store *old = self->store;
	self->store = copy;
	object_store_free(old);
	for (struct jmember *m = copy->first; m; m = m->next)
		fix_reals(&m->value);
	return self;
}

jvalue *_ZN3sce4Json6ObjectixERKNS0_6StringE(struct jobject *self, const struct jstring *key)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)key);
	if (!self->store || !key->text)
		return &g_null;
	struct jmember *m = object_store_get(self->store, text_cstr(key->text));
	return m ? &m->value : &g_null;
}

uint64_t _ZNK3sce4Json6Object4sizeEv(const struct jobject *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return self->store ? self->store->count : 0;
}

struct jiterator *_ZNK3sce4Json6Object5beginEv(struct jiterator *result, const struct jobject *self)
{
	ARIEL_CALL_HOT("%p, %p", (void *)result, (const void *)self);
	result->at = self->store ? self->store->first : NULL;
	return result;
}

struct jiterator *_ZNK3sce4Json6Object3endEv(struct jiterator *result, const struct jobject *self)
{
	ARIEL_CALL_HOT("%p, %p", (void *)result, (const void *)self);
	result->at = NULL;
	return result;
}

void _ZN3sce4Json6Object8iteratorD1Ev(struct jiterator *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
}

struct jiterator *_ZN3sce4Json6Object8iteratorppEv(struct jiterator *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self->at)
		self->at = self->at->next;
	return self;
}

struct jmember *_ZNK3sce4Json6Object8iteratordeEv(const struct jiterator *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	if (!self->at)
		json_stop("libSceJson2: Object::iterator::operator* on an iterator with no member\n");
	return self->at;
}

bool _ZNK3sce4Json6Object8iteratorneERKS2_(const struct jiterator *self, const struct jiterator *other)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (const void *)other);
	return self->at != other->at;
}

/* =================== Array (spec 4.4) =================== */

void _ZN3sce4Json5ArrayC1Ev(struct jarray *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	self->store = array_store_new(NULL);
}

void _ZN3sce4Json5ArrayD1Ev(struct jarray *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	array_store_free(self->store);
	self->store = NULL;
}

void _ZN3sce4Json5Array9push_backERKNS0_5ValueE(struct jarray *self, const jvalue *v)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)v);
	struct jarray_store *s = self->store;
	if (!s)
		return;         /* spec 9 D6 */
	jvalue tmp;
	memset(&tmp, 0, sizeof tmp);
	if (value_copy(&tmp, v))
		return;
	jvalue *e = element_new(s->holder);
	if (!e) {
		release_payload(&tmp);
		return;
	}
	e->type = tmp.type;
	e->payload = tmp.payload;
	set_holder(e);
	if (array_store_append(s, e)) {
		element_free(e);
		return;
	}
	fix_reals(e);
}

uint64_t _ZNK3sce4Json5Array4sizeEv(const struct jarray *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return self->store ? self->store->count : 0;
}

const jvalue *_ZNK3sce4Json5Array4backEv(const struct jarray *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	if (!self->store)
		return &g_null;
	if (!self->store->count)
		json_stop("libSceJson2: Array::back on an empty array\n");
	return self->store->slot[self->store->count - 1];
}

/* Array::iterator (json2-title-i.md 6) */
struct jarray_iterator *_ZNK3sce4Json5Array5beginEv(struct jarray_iterator *result, const struct jarray *self)
{
	ARIEL_CALL_HOT("%p, %p", (void *)result, (const void *)self);
	const struct jarray_store *s = self->store;
	result->at = s && s->count ? (struct jelement *)s->slot[0] : NULL;
	return result;
}

struct jarray_iterator *_ZNK3sce4Json5Array3endEv(struct jarray_iterator *result, const struct jarray *self)
{
	ARIEL_CALL_HOT("%p, %p", (void *)result, (const void *)self);
	result->at = NULL;
	return result;
}

void _ZN3sce4Json5Array8iteratorD1Ev(struct jarray_iterator *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
}

struct jarray_iterator *_ZN3sce4Json5Array8iteratorppEv(struct jarray_iterator *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self->at)
		self->at = JSON2_MUTATION == 7 ? NULL : self->at->next;
	return self;
}

jvalue *_ZNK3sce4Json5Array8iteratordeEv(const struct jarray_iterator *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	if (!self->at)
		json_stop("libSceJson2: Array::iterator::operator* on an iterator with no element\n");
	return &self->at->value;
}

bool _ZNK3sce4Json5Array8iteratorneERKS2_(const struct jarray_iterator *self, const struct jarray_iterator *other)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (const void *)other);
	return self->at != other->at;
}

/* =================== Value: construction, assignment, type (spec 4.5) =================== */

static void value_zero(jvalue *v) { memset(v, 0, sizeof *v); }

static void check_type(const char *what, int type)
{
	if ((uint32_t)type > JT_LAST)
		json_stop("libSceJson2: %s with the type %d (above 7)\n", what, type);
}

void _ZN3sce4Json5ValueC1Ev(jvalue *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	value_zero(self);
}

void _ZN3sce4Json5ValueC1ERKS1_(jvalue *self, const jvalue *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	value_zero(self);
	if (JSON2_MUTATION == 4)
		self->parent = other->parent;
	if (!value_copy(self, other))
		fix_reals(self);
}

void _ZN3sce4Json5ValueC1Eb(jvalue *self, bool b)
{
	ARIEL_CALL_HOT("%p, %d", (void *)self, b);
	value_zero(self);
	self->type = JT_BOOLEAN;
	self->payload = b ? 1 : 0;
}

void _ZN3sce4Json5ValueC1El(jvalue *self, int64_t i)
{
	ARIEL_CALL_HOT("%p, %lld", (void *)self, (long long)i);
	value_zero(self);
	self->type = JT_INTEGER;
	self->payload = (uint64_t)i;
}

void _ZN3sce4Json5ValueC1Em(jvalue *self, uint64_t u)
{
	ARIEL_CALL_HOT("%p, %llu", (void *)self, (unsigned long long)u);
	value_zero(self);
	self->type = JT_UINTEGER;
	self->payload = u;
}

void _ZN3sce4Json5ValueC1Ed(jvalue *self, double x)
{
	ARIEL_CALL_HOT("%p, %g", (void *)self, x);
	value_zero(self);
	store_real(self, x, true);
}

void _ZN3sce4Json5ValueC1EPKc(jvalue *self, const char *s)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)s);
	value_zero(self);
	if (!s)
		s = "";
	(void)make_string(self, s, strlen(s));
}

void _ZN3sce4Json5ValueC1ERKNS0_6StringE(jvalue *self, const struct jstring *s)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)s);
	value_zero(self);
	if (s->text)
		(void)make_string(self, s->text->bytes, s->text->length);
}

void _ZN3sce4Json5ValueC1ERKNS0_5ArrayE(jvalue *self, const struct jarray *a)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)a);
	value_zero(self);
	if (!a->store)
		return;
	struct jarray_store *s = array_store_copy(a->store, self);
	if (!s || put_handle(self, JT_ARRAY, s)) {
		array_store_free(s);
		return;
	}
	fix_reals(self);
}

void _ZN3sce4Json5ValueC1ERKNS0_6ObjectE(jvalue *self, const struct jobject *o)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)o);
	value_zero(self);
	if (!o->store)
		return;
	struct jobject_store *s = object_store_copy(o->store, self);
	if (!s || put_handle(self, JT_OBJECT, s)) {
		object_store_free(s);
		return;
	}
	fix_reals(self);
}

void _ZN3sce4Json5ValueC1ENS0_9ValueTypeE(jvalue *self, int type)
{
	ARIEL_CALL_HOT("%p, %d", (void *)self, type);
	check_type("Value(ValueType)", type);
	value_zero(self);
	if (make_empty(self, type))
		value_zero(self);
}

void _ZN3sce4Json5ValueD1Ev(jvalue *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self == &g_null)
		return;
	release_value(self);
}

jvalue *_ZN3sce4Json5ValueaSERKS1_(jvalue *self, const jvalue *other)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)other);
	if (self != other && self != &g_null)
		assign_value(self, other);
	return self;
}

void _ZN3sce4Json5Value3setENS0_9ValueTypeE(jvalue *self, int type)
{
	ARIEL_CALL_HOT("%p, %d", (void *)self, type);
	check_type("Value::set(ValueType)", type);
	if (self == &g_null || self->type == type)
		return;
	release_payload(self);
	if (make_empty(self, type)) {
		self->type = JT_NULL;
		self->payload = 0;
	}
}

static void set_scalar(jvalue *v, int type, uint64_t bits)
{
	if (v == &g_null)
		return;
	release_payload(v);
	v->type = type;
	v->payload = bits;
}

void _ZN3sce4Json5Value3setEb(jvalue *self, bool b)
{
	ARIEL_CALL_HOT("%p, %d", (void *)self, b);
	set_scalar(self, JT_BOOLEAN, b ? 1 : 0);
}

void _ZN3sce4Json5Value3setEl(jvalue *self, int64_t i)
{
	ARIEL_CALL_HOT("%p, %lld", (void *)self, (long long)i);
	set_scalar(self, JT_INTEGER, (uint64_t)i);
}

void _ZN3sce4Json5Value3setEm(jvalue *self, uint64_t u)
{
	ARIEL_CALL_HOT("%p, %llu", (void *)self, (unsigned long long)u);
	set_scalar(self, JT_UINTEGER, u);
}

void _ZN3sce4Json5Value3setEd(jvalue *self, double x)
{
	ARIEL_CALL_HOT("%p, %g", (void *)self, x);
	if (self == &g_null)
		return;
	release_payload(self);
	if (JSON2_MUTATION == 3) {
		self->type = JT_INTEGER;
		self->payload = (uint64_t)(int64_t)x;
		return;
	}
	store_real(self, x, true);
}

void _ZN3sce4Json5Value3setERKNS0_6StringE(jvalue *self, const struct jstring *s)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)s);
	if (self == &g_null || !s->text)
		return;
	if (self->type == JT_STRING) {
		/* the existing 24-byte header kept, the characters copied into it (spec 4.5, rank 4);
		 * text_assign reads the source before releasing the old block */
		(void)text_assign(text_of(self), s->text->bytes, s->text->length);
		return;
	}
	jvalue tmp;     /* another type: a snapshot first, the source may live inside this tree */
	value_zero(&tmp);
	if (make_string(&tmp, s->text->bytes, s->text->length))
		return;
	adopt(self, &tmp);
}

void _ZN3sce4Json5Value3setERKNS0_5ArrayE(jvalue *self, const struct jarray *a)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)a);
	if (self == &g_null || !a->store)
		return;
	jvalue tmp;
	value_zero(&tmp);
	struct jarray_store *s = array_store_copy(a->store, &tmp);
	if (!s || put_handle(&tmp, JT_ARRAY, s)) {
		array_store_free(s);
		return;
	}
	adopt(self, &tmp);
	fix_reals(self);
}

void _ZN3sce4Json5Value3setERKNS0_6ObjectE(jvalue *self, const struct jobject *o)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)o);
	if (self == &g_null || !o->store)
		return;
	jvalue tmp;
	value_zero(&tmp);
	struct jobject_store *s = object_store_copy(o->store, &tmp);
	if (!s || put_handle(&tmp, JT_OBJECT, s)) {
		object_store_free(s);
		return;
	}
	adopt(self, &tmp);
	fix_reals(self);
}

int _ZNK3sce4Json5Value7getTypeEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return self->type;
}

uint64_t _ZNK3sce4Json5Value5countEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	if (self->type == JT_ARRAY)
		return array_of(self)->count;
	if (self->type == JT_OBJECT)
		return object_of(self)->count;
	return 0;
}

struct jarray *_ZN3sce4Json5Value10referArrayEv(jvalue *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self == &g_null)
		return &g_empty_array;
	if (self->type == JT_NULL && make_empty(self, JT_ARRAY)) {
		self->type = JT_NULL;   /* allocation failed: still null, the empty default answers */
		self->payload = 0;
		return &g_empty_array;
	}
	if (self->type != JT_ARRAY)
		json_stop("libSceJson2: Value::referArray on a Value of type %d\n", self->type);
	return handle_of(self);
}

struct jobject *_ZN3sce4Json5Value11referObjectEv(jvalue *self)
{
	ARIEL_CALL_HOT("%p", (void *)self);
	if (self == &g_null)
		return &g_empty_object;
	if (self->type == JT_NULL && make_empty(self, JT_OBJECT)) {
		self->type = JT_NULL;
		self->payload = 0;
		return &g_empty_object;
	}
	if (self->type != JT_OBJECT)
		json_stop("libSceJson2: Value::referObject on a Value of type %d\n", self->type);
	return handle_of(self);
}

jvalue *_ZN3sce4Json5Value10referValueEm(jvalue *self, uint64_t index)
{
	ARIEL_CALL_HOT("%p, %llu", (void *)self, (unsigned long long)index);
	return entry_at(self, index);
}

/* the member with that key, else null, as the index form (json2-title-i.md 4) */
jvalue *_ZN3sce4Json5Value10referValueERKNS0_6StringE(jvalue *self, const struct jstring *key)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (const void *)key);
	struct jmember *m = self->type == JT_OBJECT && key->text ?
		object_store_find(object_of(self), text_cstr(key->text), NULL) : NULL;
	return m ? &m->value : JSON2_MUTATION == 5 ? &g_null : NULL;
}

/* =================== Value: reading (spec 4.6) =================== */

const bool *_ZNK3sce4Json5Value10getBooleanEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_BOOLEAN, &k_false);
}

const int64_t *_ZNK3sce4Json5Value10getIntegerEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_INTEGER, &k_zero_int);
}

const uint64_t *_ZNK3sce4Json5Value11getUIntegerEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_UINTEGER, &k_zero_uint);
}

const double *_ZNK3sce4Json5Value7getRealEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_REAL, &k_zero_real);
}

const struct jstring *_ZNK3sce4Json5Value9getStringEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_STRING, &g_empty_string);
}

const struct jarray *_ZNK3sce4Json5Value8getArrayEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_ARRAY, &g_empty_array);
}

const struct jobject *_ZNK3sce4Json5Value9getObjectEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	return typed_get(self, JT_OBJECT, &g_empty_object);
}

bool _ZNK3sce4Json5ValuecvbEv(const jvalue *self)
{
	ARIEL_CALL_HOT("%p", (const void *)self);
	if (self->type == JT_BOOLEAN)
		return (uint8_t)self->payload != 0;
	bool called;
	const jvalue *r = call_mismatch(self, JT_BOOLEAN, &called);
	if (called)
		return r && r->type == JT_BOOLEAN && (uint8_t)r->payload != 0;
	switch (self->type) {
	case JT_NULL:
		return false;
	case JT_INTEGER:
	case JT_UINTEGER:
		return self->payload != 0;
	case JT_REAL:
		return real_of(self) != 0.0;
	case JT_STRING:
		return text_of(self)->length != 0;
	case JT_ARRAY:
	case JT_OBJECT:
		return true;
	default:
		json_stop("libSceJson2: Value::operator bool on a Value of type %d\n", self->type);
	}
}

const jvalue *_ZNK3sce4Json5ValueixEPKc(const jvalue *self, const char *key)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (const void *)key);
	if (!key)
		key = "";
	/* the key as a String the handler can read, built without allocating (spec 9 D2) */
	struct jtext t = { .bytes = (char *)key, .length = (uint32_t)strlen(key) };
	struct jstring s = { &t };
	return find_key(self, &s);
}

const jvalue *_ZNK3sce4Json5Value8getValueERKNS0_6StringE(const jvalue *self, const struct jstring *key)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (const void *)key);
	if (!key)
		json_stop("libSceJson2: Value::getValue with a null String reference\n");
	return find_key(self, key);
}

const jvalue *_ZNK3sce4Json5ValueixEm(const jvalue *self, uint64_t index)
{
	ARIEL_CALL_HOT("%p, %llu", (const void *)self, (unsigned long long)index);
	return find_index(self, index);
}

const jvalue *_ZNK3sce4Json5Value8getValueEm(const jvalue *self, uint64_t index)
{
	ARIEL_CALL_HOT("%p, %llu", (const void *)self, (unsigned long long)index);
	return find_index(self, index);
}

/* =================== handler setters (spec 2.5, 5.1) =================== */

enum { SLOT_NULL_ACCESS, SLOT_MISMATCH, SLOT_SPECIAL, SLOT_ELEMENT };

/* the handler model from compiled SDK 6.00, or the window 0x05508700..0x0550ffff (spec 9 D1) */
static void check_sdk_model(const char *setter)
{
	if (!g_ariel.procparam)
		json_stop("libSceJson2: %s: no PT_SCE_PROCPARAM, the compiled SDK version is unknown\n", setter);
	uint32_t sdk;
	memcpy(&sdk, (const uint8_t *)g_ariel.procparam + 0x10, sizeof sdk);
	if (sdk >= 0x06000000u || (sdk >= 0x05508700u && sdk <= 0x0550ffffu))
		return;
	json_stop("libSceJson2: %s: compiled SDK %#010x uses the module's pre-6.00 handler model, "
		  "which Ariel does not implement\n", setter, sdk);
}

static int set_handler(jvalue *v, int slot, void *fn, void *ctx, const char *setter)
{
	/* the shared null (reachable through Object::operator[] with no storage or no memory) never
	 * takes handlers: it is the library's, not the title's (Ariel's choice, invalid argument) */
	if (v == &g_null)
		return JSON_ERR_INVALID;
	if (v->parent)
		return JSON_ERR_HAS_PARENT;
	check_sdk_model(setter);
	if (!lib_now().on)
		return JSON_ERR_NOT_INIT;
	if (!v->aux) {
		struct jaux *a = mem_get(sizeof *a);
		if (!a)
			return JSON_ERR_NOMEM;
		memset(a, 0, sizeof *a);
		v->aux = a;
		jvalue *f = mem_get(sizeof *f);
		if (!f)
			return JSON_ERR_NOMEM;   /* the record stays, without a fallback */
		value_zero(f);
		f->parent = v;
		a->fallback = f;
	}
	struct jaux *a = v->aux;
	if (slot == SLOT_NULL_ACCESS) {
		a->null_fn = fn;
		a->null_ctx = ctx;
		return 0;
	}
	struct jhandler **rec = slot == SLOT_MISMATCH ? &a->mismatch : slot == SLOT_SPECIAL ? &a->special : &a->element;
	if (!*rec) {
		*rec = mem_get(sizeof **rec);
		if (!*rec)
			return JSON_ERR_NOMEM;
	}
	(*rec)->fn = fn;
	(*rec)->ctx = ctx;
	return 0;
}

int _ZN3sce4Json5Value21setNullAccessCallBackEPFRKS1_NS0_9ValueTypeEPS2_PvES6_(jvalue *self, void *fn, void *ctx)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, fn, ctx);
	return set_handler(self, SLOT_NULL_ACCESS, fn, ctx, "Value::setNullAccessCallBack");
}

int _ZN3sce4Json5Value22setTypeMismatchHandlerEPFRKS1_NS0_9ValueTypeEPS2_S5_PvES6_(jvalue *self, void *fn, void *ctx)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, fn, ctx);
	return set_handler(self, SLOT_MISMATCH, fn, ctx, "Value::setTypeMismatchHandler");
}

int _ZN3sce4Json5Value22setSpecialFloatHandlerEPFKS1_NS0_12FunctionTypeEdPS2_PvPbES5_(jvalue *self, void *fn, void *ctx)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, fn, ctx);
	return set_handler(self, SLOT_SPECIAL, fn, ctx, "Value::setSpecialFloatHandler");
}

int _ZN3sce4Json5Value30setElementAccessFailureHandlerEPFviPKNS0_6StringEPKmPKS1_S8_PvES9_(jvalue *self, void *fn, void *ctx)
{
	ARIEL_CALL("%p, %p, %p", (void *)self, fn, ctx);
	return set_handler(self, SLOT_ELEMENT, fn, ctx, "Value::setElementAccessFailureHandler");
}

/* =================== serialisation (spec 7) =================== */

struct outbuf { char *bytes; size_t used, cap; bool nomem; };

static void out_put(struct outbuf *b, const char *p, size_t n)
{
	if (b->nomem || !n)
		return;
	if (b->used + n > b->cap) {
		size_t want = b->cap ? b->cap * 2 : 256;
		while (want < b->used + n)
			want *= 2;
		char *grown = mem_get(want);
		if (!grown) {
			b->nomem = true;
			return;
		}
		if (b->used)
			memcpy(grown, b->bytes, b->used);
		mem_put(b->bytes);
		b->bytes = grown;
		b->cap = want;
	}
	memcpy(b->bytes + b->used, p, n);
	b->used += n;
}
static void out_str(struct outbuf *b, const char *s) { out_put(b, s, strlen(s)); }

static void out_quoted(struct outbuf *b, const char *p, size_t n)
{
	static const char hex[] = "0123456789abcdef";
	out_put(b, "\"", 1);
	size_t run = 0;         /* bytes copied as they are, put in one go */
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)p[i];
		char esc[7];
		size_t len = 2;
		esc[0] = '\\';
		switch (c) {
		case '"': esc[1] = '"'; break;
		case '\\': esc[1] = '\\'; break;
		case '/': esc[1] = '/'; break;
		case 0x08: esc[1] = 'b'; break;
		case 0x0c: esc[1] = 'f'; break;
		case 0x0a: esc[1] = 'n'; break;
		case 0x0d: esc[1] = 'r'; break;
		case 0x09: esc[1] = 't'; break;
		default:
			if (c >= 0x20 && c != 0x7f) {
				run++;
				continue;
			}
			memcpy(esc + 1, "u00", 3);
			esc[4] = hex[c >> 4];
			esc[5] = hex[c & 15];
			len = 6;
			break;
		}
		out_put(b, p + i - run, run);
		run = 0;
		out_put(b, esc, len);
	}
	out_put(b, p + n - run, run);
	out_put(b, "\"", 1);
}

static int serialize_value(struct outbuf *b, const jvalue *v, bool may_call)
{
	char num[40];
	switch (v->type) {
	case JT_NULL:
		out_str(b, "null");
		return 0;
	case JT_BOOLEAN:
		out_str(b, (uint8_t)v->payload ? "true" : "false");
		return 0;
	case JT_INTEGER:
		snprintf(num, sizeof num, "%lld", (long long)(int64_t)v->payload);
		out_str(b, num);
		return 0;
	case JT_UINTEGER:
		snprintf(num, sizeof num, "%llu", (unsigned long long)v->payload);
		out_str(b, num);
		return 0;
	case JT_REAL: {
		double x = real_of(v);
		if (real_is_finite(x)) {
			snprintf(num, sizeof num, "%.17g", x);
			out_str(b, num);
			return 0;
		}
		struct jaux *a = root_of(v)->aux;
		struct jhandler *h = a ? a->special : NULL;
		if (may_call && h && h->fn && handler_enter()) {
			jvalue answer;
			bool error = false;
			memset(&answer, 0, sizeof answer);
			((special_fn)h->fn)(&answer, 0, x, v->parent, h->ctx, &error);
			handler_leave();
			int rc = error ? JSON_ERR_SPECIAL : serialize_value(b, &answer, false);
			release_value(&answer);
			return rc;
		}
		out_str(b, special_token(x));
		return 0;
	}
	case JT_STRING: {
		const struct jtext *t = text_of(v);
		out_quoted(b, text_cstr(t), t->length);
		return 0;
	}
	case JT_ARRAY: {
		const struct jarray_store *s = array_of(v);
		out_put(b, "[", 1);
		for (uint64_t i = 0; i < s->count; i++) {
			if (i)
				out_put(b, ",", 1);
			int rc = serialize_value(b, s->slot[i], may_call);
			if (rc)
				return rc;
		}
		out_put(b, "]", 1);
		return 0;
	}
	case JT_OBJECT: {
		out_put(b, "{", 1);
		for (const struct jmember *m = object_of(v)->first; m; m = m->next) {
			if (m != object_of(v)->first)
				out_put(b, ",", 1);
			const char *key = member_key(m);
			out_quoted(b, key, strlen(key));
			out_put(b, ":", 1);
			int rc = serialize_value(b, &m->value, may_call);
			if (rc)
				return rc;
		}
		out_put(b, "}", 1);
		return 0;
	}
	}
	return 0;
}

int _ZN3sce4Json5Value9serializeERNS0_6StringE(jvalue *self, struct jstring *out)
{
	ARIEL_CALL_HOT("%p, %p", (void *)self, (void *)out);
	if (!lib_now().on)
		return JSON_ERR_NOT_INIT;
	struct outbuf b = { 0 };
	int rc = serialize_value(&b, self, true);
	if (!b.nomem) {
		/* the text so far stays even after a special-float error (spec 5.4) */
		if (!out->text)
			out->text = text_new(NULL, 0);
		if (!out->text || text_append(out->text, b.bytes, b.used))
			b.nomem = true;
	}
	mem_put(b.bytes);
	return b.nomem ? JSON_ERR_NOMEM : rc;
}

/* void: sets out to the value's text (json2-title-i.md 5). A string Value gives its characters, not
 * quoted and not escaped. No source says what the other types give, so they stop the run. */
void _ZNK3sce4Json5Value8toStringERNS0_6StringE(const jvalue *self, struct jstring *out)
{
	static const char *const names[] = { "null", "boolean", "integer", "unsigned integer", "real", "string",
					     "array", "object" };
	ARIEL_CALL_HOT("%p, %p", (const void *)self, (void *)out);
	if (self->type != JT_STRING)
		json_stop("libSceJson2: Value::toString on a Value of type %d (%s, payload %#llx): no source for its text "
			  "(research/clean-room/json2-title-i.md 5)\n", self->type,
			  (uint32_t)self->type <= JT_LAST ? names[self->type] : "unknown", (unsigned long long)self->payload);
	const struct jtext *t = text_of(self);
	if (JSON2_MUTATION == 6) {
		(void)_ZN3sce4Json5Value9serializeERNS0_6StringE((jvalue *)self, out);
		return;
	}
	if (!out->text)
		out->text = text_new(t->bytes, t->length);
	else if (out->text != t)
		(void)text_assign(out->text, t->bytes, t->length);
}

/* =================== parsing (spec 8) =================== */

struct reader {
	const unsigned char *at, *end;
	int depth;
	bool nomem;
};

static void skip_space(struct reader *r)
{
	while (r->at < r->end && (*r->at == ' ' || *r->at == '\t' || *r->at == '\n' || *r->at == '\r'))
		r->at++;
}

static bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }

static bool starts_value(const struct reader *r)
{
	if (r->at >= r->end)
		return false;
	unsigned char c = *r->at;
	return c == '{' || c == '[' || c == '"' || c == 't' || c == 'f' || c == 'n' || c == '-' || is_digit(c);
}

static int hex4(struct reader *r)
{
	if (r->end - r->at < 4)
		return -1;
	int v = 0;
	for (int i = 0; i < 4; i++) {
		unsigned char c = r->at[i];
		int d = is_digit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
		if (d < 0)
			return -1;
		v = v * 16 + d;
	}
	r->at += 4;
	return v;
}

static void put_utf8(struct outbuf *b, uint32_t cp)
{
	char u[4];
	size_t n;
	if (cp < 0x80) {
		u[0] = (char)cp;
		n = 1;
	} else if (cp < 0x800) {
		u[0] = (char)(0xc0 | cp >> 6);
		u[1] = (char)(0x80 | (cp & 0x3f));
		n = 2;
	} else if (cp < 0x10000) {
		u[0] = (char)(0xe0 | cp >> 12);
		u[1] = (char)(0x80 | (cp >> 6 & 0x3f));
		u[2] = (char)(0x80 | (cp & 0x3f));
		n = 3;
	} else {
		u[0] = (char)(0xf0 | cp >> 18);
		u[1] = (char)(0x80 | (cp >> 12 & 0x3f));
		u[2] = (char)(0x80 | (cp >> 6 & 0x3f));
		u[3] = (char)(0x80 | (cp & 0x3f));
		n = 4;
	}
	out_put(b, u, n);
}

/* the string at r (its opening quote) decoded into b; false when it is malformed (b then holds
 * what was decoded before the fault) */
static bool read_string(struct reader *r, struct outbuf *b)
{
	r->at++;
	while (r->at < r->end) {
		unsigned char c = *r->at++;
		if (c == '"')
			return !b->nomem;
		if (c < 0x20)
			return false;
		if (c != '\\') {
			out_put(b, (const char *)&c, 1);
			continue;
		}
		if (r->at >= r->end)
			return false;
		char e = (char)*r->at++;
		switch (e) {
		case '"': case '\\': case '/': out_put(b, &e, 1); break;
		case 'b': out_put(b, "\b", 1); break;
		case 'f': out_put(b, "\f", 1); break;
		case 'n': out_put(b, "\n", 1); break;
		case 'r': out_put(b, "\r", 1); break;
		case 't': out_put(b, "\t", 1); break;
		case 'u': {
			int hi = hex4(r);
			if (hi < 0 || (hi >= 0xdc00 && hi <= 0xdfff))
				return false;   /* a lone low surrogate */
			uint32_t cp = (uint32_t)hi;
			if (hi >= 0xd800 && hi <= 0xdbff) {
				if (r->end - r->at < 2 || r->at[0] != '\\' || r->at[1] != 'u')
					return false;
				r->at += 2;
				int lo = hex4(r);
				if (lo < 0xdc00 || lo > 0xdfff)
					return false;
				cp = 0x10000 + (((uint32_t)hi - 0xd800) << 10) + ((uint32_t)lo - 0xdc00);
			}
			if (cp)         /* a decoded U+0000 is dropped (spec 8) */
				put_utf8(b, cp);
			break;
		}
		default:
			return false;
		}
		if (b->nomem)
			return false;
	}
	return false;
}

/* the firmware's decimal conversion (spec 8): every step rounded on its own, no fused multiply-add */
__attribute__((optimize("fp-contract=off")))
static double decimal_value(const unsigned char *whole, size_t n_whole, const unsigned char *frac, size_t n_frac,
			    bool exp_negative, uint32_t exp_count, bool negative)
{
	double v = 0.0;
	for (size_t i = 0; i < n_whole; i++) {
		double tenfold = v * 10.0;
		v = tenfold + (double)(whole[i] - '0');
	}
	double scale = 1.0;
	for (size_t i = 0; i < n_frac; i++) {
		scale = scale * 10.0;
		double part = (double)(frac[i] - '0') / scale;
		v = v + part;
	}
	for (uint32_t k = 0; k < exp_count && v != 0.0 && real_is_finite(v); k++)
		v = exp_negative ? v / 10.0 : v * 10.0;
	return negative ? -v : v;
}

static bool read_number(struct reader *r, jvalue *t)
{
	bool negative = false;
	if (*r->at == '-') {
		negative = true;
		r->at++;
	}
	const unsigned char *whole = r->at;
	while (r->at < r->end && is_digit(*r->at))
		r->at++;
	size_t n_whole = (size_t)(r->at - whole);
	if (!n_whole)
		return false;
	const unsigned char *frac = NULL;
	size_t n_frac = 0;
	bool has_exp = false, exp_negative = false;
	uint32_t exp_count = 0;         /* counted in 32 bits (spec 9 D3) */
	if (r->at < r->end && *r->at == '.') {
		frac = ++r->at;
		while (r->at < r->end && is_digit(*r->at))
			r->at++;
		n_frac = (size_t)(r->at - frac);
		if (!n_frac)
			return false;
	}
	if (r->at < r->end && (*r->at == 'e' || *r->at == 'E')) {
		has_exp = true;
		r->at++;
		if (r->at < r->end && (*r->at == '+' || *r->at == '-'))
			exp_negative = *r->at++ == '-';
		const unsigned char *digits = r->at;
		while (r->at < r->end && is_digit(*r->at))
			exp_count = exp_count * 10u + (uint32_t)(*r->at++ - '0');
		if (r->at == digits)
			return false;
	}
	if (!frac && !has_exp) {
		uint64_t mag = 0;
		bool fits = true;
		for (size_t i = 0; i < n_whole && fits; i++) {
			uint64_t d = (uint64_t)(whole[i] - '0');
			if (mag > (UINT64_MAX - d) / 10)
				fits = false;
			else
				mag = mag * 10 + d;
		}
		if (fits && !negative) {
			set_scalar(t, JT_UINTEGER, mag);
			return true;
		}
		if (fits && mag <= (uint64_t)INT64_MAX + 1) {
			set_scalar(t, JT_INTEGER, (uint64_t)0 - mag);   /* two's complement: INT64_MIN included */
			return true;
		}
	}
	double x = decimal_value(whole, n_whole, frac, n_frac, exp_negative, exp_count, negative);
	release_payload(t);
	store_real(t, x, true);
	return true;
}

static bool read_literal(struct reader *r, jvalue *t, const char *word, int type, uint64_t bits)
{
	size_t n = strlen(word);
	if ((size_t)(r->end - r->at) < n || memcmp(r->at, word, n))
		return false;   /* incomplete or wrong: the value stays as it was */
	r->at += n;
	set_scalar(t, type, bits);
	return true;
}

static bool read_value(struct reader *r, jvalue *t);

/* the text decoded so far goes into t: appended to a string, else t becomes a string (spec 8, 9 D7) */
static void put_text(struct reader *r, jvalue *t, const struct outbuf *b)
{
	if (b->nomem) {
		r->nomem = true;
		return;
	}
	if (t->type == JT_STRING) {
		if (text_append(text_of(t), b->bytes, b->used))
			r->nomem = true;
		return;
	}
	jvalue tmp;
	value_zero(&tmp);
	if (make_string(&tmp, b->bytes, b->used)) {
		r->nomem = true;
		return;
	}
	adopt(t, &tmp);
}

static bool read_string_value(struct reader *r, jvalue *t)
{
	struct outbuf b = { 0 };
	bool ok = read_string(r, &b);
	put_text(r, t, &b);
	mem_put(b.bytes);
	return ok && !r->nomem;
}

/* t becomes a collection of that type unless it already is one (its entries kept, spec 8) */
static bool open_collection(struct reader *r, jvalue *t, int type)
{
	if (++r->depth > JSON_MAX_DEPTH)
		return false;
	r->at++;
	if (t->type == type)
		return true;
	release_payload(t);
	if (make_empty(t, type)) {
		t->type = JT_NULL;
		t->payload = 0;
		r->nomem = true;
		return false;
	}
	return true;
}

static bool read_array(struct reader *r, jvalue *t)
{
	if (!open_collection(r, t, JT_ARRAY))
		return false;
	skip_space(r);
	if (r->at < r->end && *r->at == ']') {
		r->at++;
		r->depth--;
		return true;
	}
	for (;;) {
		skip_space(r);
		if (!starts_value(r))
			return false;
		jvalue *e = element_new(t);
		if (!e) {
			r->nomem = true;
			return false;
		}
		if (array_store_append(array_of(t), e)) {
			mem_put(e);
			r->nomem = true;
			return false;
		}
		if (!read_value(r, e))
			return false;
		skip_space(r);
		if (r->at >= r->end)
			return false;
		if (*r->at == ',') {
			r->at++;
			continue;
		}
		if (*r->at != ']')
			return false;
		r->at++;
		r->depth--;
		return true;
	}
}

static bool read_object(struct reader *r, jvalue *t)
{
	if (!open_collection(r, t, JT_OBJECT))
		return false;
	skip_space(r);
	if (r->at < r->end && *r->at == '}') {
		r->at++;
		r->depth--;
		return true;
	}
	for (;;) {
		skip_space(r);
		if (r->at >= r->end || *r->at != '"')
			return false;
		struct outbuf key = { 0 };
		bool ok = read_string(r, &key);
		out_put(&key, "", 1);   /* NUL-terminated for the key order */
		if (key.nomem)
			r->nomem = true;
		if (ok && !key.nomem) {
			skip_space(r);
			ok = r->at < r->end && *r->at == ':';
		}
		struct jmember *m = NULL;
		if (ok) {
			r->at++;
			m = object_store_get(object_of(t), key.bytes);
			if (!m)
				r->nomem = true;
		}
		mem_put(key.bytes);
		if (!m)
			return false;
		skip_space(r);
		if (!read_value(r, &m->value))
			return false;
		skip_space(r);
		if (r->at >= r->end)
			return false;
		if (*r->at == ',') {
			r->at++;
			continue;
		}
		if (*r->at != '}')
			return false;
		r->at++;
		r->depth--;
		return true;
	}
}

static bool read_value(struct reader *r, jvalue *t)
{
	skip_space(r);
	if (r->at >= r->end)
		return false;
	switch (*r->at) {
	case '{': return read_object(r, t);
	case '[': return read_array(r, t);
	case '"': return read_string_value(r, t);
	case 't': return read_literal(r, t, "true", JT_BOOLEAN, 1);
	case 'f': return read_literal(r, t, "false", JT_BOOLEAN, 0);
	case 'n': return read_literal(r, t, "null", JT_NULL, 0);
	default:
		if (*r->at == '-' || is_digit(*r->at))
			return read_number(r, t);
		return false;
	}
}

int _ZN3sce4Json6Parser5parseERNS0_5ValueEPKcm(jvalue *out, const char *text, uint64_t size)
{
	ARIEL_CALL_HOT("%p, %p, %llu", (void *)out, (const void *)text, (unsigned long long)size);
	if (!size)
		return JSON_ERR_PARSE;
	if (!text)
		json_stop("libSceJson2: Parser::parse with a null text of %llu bytes\n", (unsigned long long)size);
	jvalue scratch;
	jvalue *t = out;
	if (out == &g_null) {   /* the shared null never changes: parse into a throwaway */
		value_zero(&scratch);
		t = &scratch;
	}
	struct reader r = { (const unsigned char *)text, (const unsigned char *)text + size, 0, false };
	bool ok = read_value(&r, t);
	if (t == &scratch)
		release_value(&scratch);
	if (r.nomem)            /* out of memory wins over a parse error (spec 8) */
		return JSON_ERR_NOMEM;
	return ok ? 0 : JSON_ERR_PARSE;
}
