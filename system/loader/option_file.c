// SPDX-License-Identifier: MIT
/* Project Ariel - the option file of one title: its reader and its writes (option_file.h). */
#include "option_file.h"

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* tools/title_options_test.py's controls, each breaking one rule: 1 an unknown key taken; 2 a value cut to
 * its type; 3 two writes of an option on one byte taken; 4 the same for two options; 5 "was" not
 * followed; 6 the hash not judged; 7 big-endian values; 8 an address outside the module taken; 9 live
 * in code taken; 10 another format taken; 11 a live address not aligned taken; 12 a product rounded
 * down; 13 an id used twice taken; 14 closed bytes written; 15 a product rounded to 0 taken; 16 each write
 * of the chosen options, and each set of modules, judged against each (right, but too slow); 17 the end of a
 * "game" range left out; 18 its start; 19 "game" ignored; 20 "game" compared as text; 21 only an entry's first
 * set of modules looked at. 22, seen by the tests of the function's two users and not by that one: contentVersion cut at
 * a NUL (title_options_param) */
#ifndef TITLE_OPTIONS_MUTATION
#define TITLE_OPTIONS_MUTATION 0
#endif
#define BROKEN(n) (TITLE_OPTIONS_MUTATION == (n))

static const char *const k_name[OPTF_CODES] = {
	[OPTF_OK] = "ok",
	[OPTF_MEMORY] = "memory",
	[OPTF_SIZE] = "size",
	[OPTF_ASCII] = "ascii",
	[OPTF_JSON] = "json",
	[OPTF_DUPLICATE_KEY] = "duplicate-key",
	[OPTF_FORMAT_OTHER] = "format",
	[OPTF_WRONG_TYPE] = "wrong-type",
	[OPTF_UNKNOWN_KEY] = "unknown-key",
	[OPTF_MISSING_KEY] = "missing-key",
	[OPTF_TEXT] = "text",
	[OPTF_COUNT] = "count",
	[OPTF_REVISION] = "revision",
	[OPTF_TITLE] = "title",
	[OPTF_MODULE_PATH] = "module-path",
	[OPTF_HASH] = "hash",
	[OPTF_VERSION_DUPLICATE] = "version-duplicate",
	[OPTF_ID] = "id",
	[OPTF_DUPLICATE_ID] = "duplicate-id",
	[OPTF_KIND] = "kind",
	[OPTF_APPLIES] = "applies",
	[OPTF_CHOICES_OR_RANGE] = "choices-or-range",
	[OPTF_RANGE] = "range",
	[OPTF_DEFAULT] = "default",
	[OPTF_WRITE_FORM] = "write-form",
	[OPTF_MODULE_UNKNOWN] = "module-unknown",
	[OPTF_AT] = "at",
	[OPTF_BYTES] = "bytes",
	[OPTF_AS] = "as",
	[OPTF_VALUE_FORM] = "value-form",
	[OPTF_PRODUCT] = "product",
	[OPTF_VALUE_MISSING] = "value-missing",
	[OPTF_VALUE_FIT] = "value-fit",
	[OPTF_OVERLAP] = "overlap",
	[OPTF_LIVE_SIZE] = "live-size",
	[OPTF_LIVE_ALIGN] = "live-align",
	[OPTF_GAME] = "game",
	[OPTF_GAME_RANGE] = "game-range",
	[OPTF_GAME_OVERLAP] = "game-overlap",
	[OPTF_GAME_OUTSIDE] = "game-outside",
	[OPTF_LATE_MODULE] = "late-module",
	[OPTF_RELOCATION] = "relocation",
	[OPTF_LOADER_TABLE] = "loader-table",
	[OPTF_OUTSIDE_MODULE] = "outside-module",
	[OPTF_LIVE_SEGMENT] = "live-segment",
	[OPTF_OPTIONS_OVERLAP] = "options-overlap",
	[OPTF_PICK] = "pick",
	[OPTF_GAME_VERSION] = "game-version",
	[OPTF_NO_OPTION] = "no-option",
	[OPTF_IS_DEFAULT] = "is-default",
	[OPTF_TWICE] = "twice",
	[OPTF_LIVE_LATER] = "live-later",
	[OPTF_NOT_TESTED] = "not-tested",
	[OPTF_NO_FILE] = "no-file",
	[OPTF_FILE_READ] = "file-read",
	[OPTF_TITLE_ID] = "title-id",
	[OPTF_TOO_LATE] = "too-late",
};

const char *title_options_error_name(enum optf_code c)
{
	return (unsigned)c < OPTF_CODES ? k_name[c] : "?";
}

struct reader {
	struct optf_file *f;
	const struct jr_doc *d;
	struct optf_error *e;
	unsigned version, option;       /* being read, from 1; 0 none */
	const char *common[OPTF_MAX_MODULES];   /* the modules every set of the version names */
	unsigned ncommon;
};

__attribute__((format(printf, 3, 4)))
static int fail(struct reader *p, enum optf_code c, const char *fmt, ...)
{
	char at[48] = "", why[192];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	if (p->option)
		snprintf(at, sizeof at, "version %u, option %u: ", p->version, p->option);
	else if (p->version)
		snprintf(at, sizeof at, "version %u: ", p->version);
	p->e->code = c;
	snprintf(p->e->where, sizeof p->e->where, "%s%s", at, why);
	return -1;
}

/* ---- pieces of the tree ---- */

#define T(t) (1u << (t))

struct key {
	const char *name;
	unsigned types;         /* T() of each type taken */
	bool need;
	unsigned max;           /* a string's bytes; 0: OPTF_MAX_TEXT */
};

static const char *key_of(const struct jr_doc *d, uint32_t m) { return d->arena + d->node[m].key; }

static int check_text(struct reader *p, const char *what, uint32_t n, unsigned max)
{
	const char *s = jr_text(p->d, n);
	uint32_t len = p->d->node[n].len;
	if (!len || len > max)
		return fail(p, OPTF_TEXT, "\"%s\" has %u bytes (1 to %u)", what, len, max);
	for (uint32_t i = 0; i < len; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return fail(p, OPTF_TEXT, "\"%s\" has a control character", what);
	return 0;
}

/* an object with these keys and no other: out[i] is k[i]'s member, 0 when it is not there */
static int shape(struct reader *p, uint32_t object, const char *what, const struct key *k, unsigned n, uint32_t *out)
{
	const struct jr_doc *d = p->d;
	if (d->node[object].type != JR_OBJECT)
		return fail(p, OPTF_WRONG_TYPE, "%s is not an object", what);
	memset(out, 0, n * sizeof *out);
	for (uint32_t m = d->node[object].first; m; m = d->node[m].next) {
		unsigned i = 0;
		while (i < n && (strlen(k[i].name) != d->node[m].key_len || memcmp(k[i].name, key_of(d, m), d->node[m].key_len)))
			i++;
		if (i == n) {
			if (BROKEN(1))
				continue;
			return fail(p, OPTF_UNKNOWN_KEY, "\"%.60s\" in %s", key_of(d, m), what);
		}
		if (!(k[i].types & T(d->node[m].type)))
			return fail(p, OPTF_WRONG_TYPE, "\"%s\" in %s", k[i].name, what);
		if (d->node[m].type == JR_STRING && check_text(p, k[i].name, m, k[i].max ? k[i].max : OPTF_MAX_TEXT))
			return -1;
		out[i] = m;
	}
	for (unsigned i = 0; i < n; i++)
		if (k[i].need && !out[i])
			return fail(p, OPTF_MISSING_KEY, "\"%s\" in %s", k[i].name, what);
	return 0;
}

/* the members of an array or object, lo to hi of them (hi 0: no limit), and zeroed room for each */
static void *list(struct reader *p, uint32_t n, const char *what, unsigned lo, unsigned hi, size_t each, unsigned *count)
{
	size_t c = 0;
	for (uint32_t m = p->d->node[n].first; m; m = p->d->node[m].next)
		c++;
	if (c < lo || (hi && c > hi)) {
		if (hi)
			fail(p, OPTF_COUNT, "%zu %s (%u to %u)", c, what, lo, hi);
		else
			fail(p, OPTF_COUNT, "%zu %s (at least %u)", c, what, lo);
		return NULL;
	}
	void *r = calloc(c ? c : 1, each);
	if (!r)
		fail(p, OPTF_MEMORY, "%s", what);
	else
		*count = (unsigned)c;
	return r;
}

/* decimal digits only, lo to hi */
static bool whole(const struct jr_doc *d, uint32_t n, uint64_t lo, uint64_t hi, uint32_t *v)
{
	uint64_t x;
	if (d->node[n].type != JR_NUMBER || jr_unsigned(d, n, &x) || x < lo || x > hi)
		return false;
	*v = (uint32_t)x;
	return true;
}

static bool id_ok(const char *s, uint32_t len)
{
	if (!len || len > OPTF_MAX_ID)
		return false;
	for (uint32_t i = 0; i < len; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-'))
			return false;
	return true;
}

static int read_id(struct reader *p, uint32_t n, const char **out)
{
	if (p->d->node[n].type != JR_STRING)
		return fail(p, OPTF_WRONG_TYPE, "an id is not text");
	*out = jr_text(p->d, n);
	return id_ok(*out, p->d->node[n].len) ? 0 : fail(p, OPTF_ID, "\"%.60s\"", *out);
}

static int read_was(struct reader *p, uint32_t n, const char **was, unsigned *nwas)
{
	const uint32_t first = n ? p->d->node[n].first : 0;
	unsigned count = 0;
	for (uint32_t m = first; m; m = p->d->node[m].next)
		count++;
	if (count > OPTF_MAX_WAS)
		return fail(p, OPTF_COUNT, "%u old ids (0 to %u)", count, OPTF_MAX_WAS);
	for (uint32_t m = first; m; m = p->d->node[m].next)
		if (read_id(p, m, &was[(*nwas)++]))
			return -1;
	return 0;
}

static bool in_was(const char *id, const char *const *was, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		if (!strcmp(id, was[i]))
			return true;
	return false;
}

static int by_id(const void *a, const void *b)
{
	return strcmp(((const struct optf_id *)a)->id, ((const struct optf_id *)b)->id);
}

/* one item's id and old ids after the n of t; the new number */
static unsigned put_ids(struct optf_id *t, unsigned n, unsigned of, const char *id, const char *const *was, unsigned nwas)
{
	t[n++] = (struct optf_id){ id, of };
	for (unsigned i = 0; i < nwas; i++)
		t[n++] = (struct optf_id){ was[i], of };
	return n;
}

/* sorts them; none may be there twice */
static int sort_ids(struct reader *p, struct optf_id *t, unsigned n, const char *what)
{
	qsort(t, n, sizeof *t, by_id);
	for (unsigned i = 1; i < n && !BROKEN(13); i++)
		if (!strcmp(t[i].id, t[i - 1].id))
			return fail(p, OPTF_DUPLICATE_ID, "the %s \"%s\"", what, t[i].id);
	return 0;
}

/* a path inside the title: no root, no empty, "." or ".." part */
static bool path_ok(const char *s, uint32_t len)
{
	if (!len || len > OPTF_MAX_PATH || strlen(s) != len)
		return false;
	for (const char *q = s;;) {
		size_t part = strcspn(q, "/");
		if (!part || (part == 1 && q[0] == '.') || (part == 2 && q[0] == '.' && q[1] == '.'))
			return false;
		for (size_t i = 0; i < part; i++)
			if (!((q[i] >= 'a' && q[i] <= 'z') || (q[i] >= 'A' && q[i] <= 'Z') || (q[i] >= '0' && q[i] <= '9') ||
			      q[i] == '.' || q[i] == '_' || q[i] == '-'))
				return false;
		if (!q[part])
			return true;
		q += part + 1;
	}
}

static int hex(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* ---- the versions of the title ("game") ---- */

/* one version at s, to[0] == from; with x also "1.2.x" and "1.x"; the text after it, or NULL */
static const char *game_number(const char *s, bool x, uint32_t *from, uint32_t *to)
{
	static const uint32_t unit[3] = { 1000000, 1000, 1 };
	*from = 0;
	for (unsigned i = 0; i < 3; i++) {
		if (x && i && *s == 'x') {
			*to = *from + unit[i - 1] - 1;
			return s + 1;
		}
		uint32_t v = 0;
		unsigned digits = 0;
		for (; digits < (i ? 3 : 2) && *s >= '0' && *s <= '9'; s++, digits++)
			v = v * 10 + (uint32_t)(*s - '0');
		if (!digits)
			return NULL;
		*from += v * unit[i];
		if (*s != '.' || i == 2)
			break;
		s++;
	}
	*to = *from;
	return s;
}

static int by_game(const void *a, const void *b)
{
	const struct optf_game *x = a, *y = b;
	return (x->from > y->from) - (x->from < y->from);
}

/* the last item that starts at v or before, or NULL */
static const struct optf_game *game_at(const struct optf_game *g, unsigned n, uint32_t v)
{
	unsigned lo = 0, hi = n;
	while (lo < hi) {
		const unsigned mid = lo + (hi - lo) / 2;
		if (g[mid].from <= v)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo ? &g[lo - 1] : NULL;
}

/* a "game" list, sorted, items that touch joined; in: the entry's, which must hold an option's (nin 0: none) */
static int read_game(struct reader *p, uint32_t n, const struct optf_game *in, unsigned nin, struct optf_game **out,
		     unsigned *nout)
{
	const struct jr_doc *d = p->d;
	if (!n)
		return 0;
	struct optf_game *g = *out = list(p, n, "items in \"game\"", 1, 0, sizeof *g, nout);
	if (!g)
		return -1;
	unsigned i = 0, k = 0;
	for (uint32_t m = d->node[n].first; m; m = d->node[m].next, i++) {
		if (d->node[m].type != JR_STRING)
			return fail(p, OPTF_WRONG_TYPE, "an item of \"game\" is not text");
		const char *t = jr_text(d, m), *s = game_number(t, true, &g[i].from, &g[i].to);
		const bool range = s && g[i].to == g[i].from && !strncmp(s, " - ", 3);
		if (range)
			s = game_number(s + 3, false, &g[i].to, &g[i].to);
		if (!s || s != t + d->node[m].len)
			return fail(p, OPTF_GAME, "\"%.60s\": not \"1.12\", \"1.13 - 2.0\" or \"1.2.x\"", t);
		if (range && g[i].to <= g[i].from)
			return fail(p, OPTF_GAME_RANGE, "\"%.60s\" does not go up", t);
		const struct optf_game *e = nin ? game_at(in, nin, g[i].from) : NULL;
		if (nin && (!e || g[i].to > e->to))
			return fail(p, OPTF_GAME_OUTSIDE, "\"%.60s\" is not inside the version's own \"game\"", t);
	}
	qsort(g, *nout, sizeof *g, by_game);
	for (i = 1; i < *nout; i++)
		if (g[i].from <= g[i - 1].to)
			return fail(p, OPTF_GAME_OVERLAP, "%u.%u.%u is in two items", g[i].from / 1000000, g[i].from / 1000 % 1000,
				    g[i].from % 1000);
	for (i = 1; i < *nout; i++)
		if (g[i].from == g[k].to + 1)
			g[k].to = g[i].to;
		else
			g[++k] = g[i];
	*nout = k + 1;
	return 0;
}

/* control 20: a version as the text of its numbers */
static int text_order(uint32_t a, uint32_t b)
{
	char s[2][24];
	snprintf(s[0], sizeof s[0], "%u.%u.%u", a / 1000000, a / 1000 % 1000, a % 1000);
	snprintf(s[1], sizeof s[1], "%u.%u.%u", b / 1000000, b / 1000 % 1000, b % 1000);
	return strcmp(s[0], s[1]);
}

static bool in_game(const struct optf_game *g, unsigned n, uint32_t v)
{
	if (!n || BROKEN(19))
		return true;
	for (unsigned i = 0; i < n && BROKEN(20); i++)
		if (text_order(g[i].from, v) <= 0 && text_order(v, g[i].to) <= 0)
			return true;
	const struct optf_game *e = BROKEN(20) ? NULL : game_at(g, n, v);
	if (!e || (e->from != e->to && ((BROKEN(17) && v == e->to) || (BROKEN(18) && v == e->from))))
		return false;
	return v <= e->to;
}

/* ---- values ---- */

static void put(uint8_t *out, uint32_t v, unsigned len)
{
	for (unsigned i = 0; i < len; i++)
		out[BROKEN(7) ? len - 1 - i : i] = (uint8_t)(v >> (8 * i));
}

static bool put_whole(uint64_t v, enum optf_as as, uint8_t *out, unsigned len)
{
	if (v > (as == OPTF_U8 ? UINT8_MAX : as == OPTF_U16 ? UINT16_MAX : UINT32_MAX) && !BROKEN(2))
		return false;
	put(out, (uint32_t)v, len);
	return true;
}

static bool put_float(double d, uint8_t *out)
{
	float f = (float)d;
	uint32_t bits;
	if (!isfinite(f))
		return false;
	memcpy(&bits, &f, 4);
	put(out, bits, 4);
	return true;
}

/* a "set" number in its type: false when it does not fit */
static bool put_number(const char *s, enum optf_as as, uint8_t *out, unsigned len)
{
	if (as == OPTF_F32) {
		char *end;
		double d = strtod(s, &end);
		/* a value too small for the type would be written as 0 */
		if (*end || ((float)d == 0 && strcspn(s, "123456789") < strcspn(s, "eE")))
			return false;
		return put_float(d, out);
	}
	uint64_t v = 0;
	for (; *s; s++) {
		if (*s < '0' || *s > '9' || v > UINT32_MAX)
			return false;
		v = v * 10 + (uint64_t)(*s - '0');
	}
	return put_whole(v, as, out, len);
}

/* the product of a range: every operand is at most 32 bits and v at most OPTF_MAX_RANGE, so nothing here
 * passes 64 bits */
static bool put_product(const struct optf_write *w, uint32_t v, uint8_t *out)
{
	const uint64_t num = (uint64_t)w->of * v, den = w->percent ? 100 : 1, m = w->multiple ? w->multiple : 1;
	if (w->as == OPTF_F32 && !w->multiple)
		return put_float((double)num / (double)den, out);
	const uint64_t r = (BROKEN(12) ? num / (den * m) : (2 * num + den * m) / (2 * den * m)) * m;
	if (num && !r && !BROKEN(15))
		return false;
	return w->as == OPTF_F32 ? put_float((double)r, out) : put_whole(r, w->as, out, w->len);
}

/* one write's bytes for a pick that is not the default */
static bool write_bytes(const struct optf_option *o, const struct optf_write *w, uint32_t pick, uint8_t *out)
{
	if (w->as == OPTF_FIXED)
		return memcpy(out, w->bytes, w->len), true;
	if (o->range)
		return put_product(w, pick, out);
	const struct optf_choice *c = &o->choice[pick];
	for (unsigned i = 0; i < c->nvalues; i++)
		if (!strcmp(c->value[i].name, w->value))
			return put_number(c->value[i].number, w->as, out, w->len);
	return false;
}

static bool same(const char *a, const char *b) { return a == b || !strcmp(a, b); }

/* one write of one option, to be sorted by its place */
struct span {
	const char *module;
	uint64_t at, end;
	unsigned of, write;     /* the option, the write in it */
};

static int by_span(const void *a, const void *b)
{
	const struct span *x = a, *y = b;
	if (!same(x->module, y->module))
		return strcmp(x->module, y->module);
	return (x->at > y->at) - (x->at < y->at);
}

/* the option's writes; the place after them */
static struct span *put_spans(struct span *s, const struct optf_option *o, unsigned of)
{
	for (unsigned i = 0; i < o->nwrites; i++)
		*s++ = (struct span){ o->write[i].module, o->write[i].at, o->write[i].at + o->write[i].len, of, i };
	return s;
}

/* ---- the file ---- */

static int read_choice(struct reader *p, uint32_t n, struct optf_choice *c)
{
	const struct jr_doc *d = p->d;
	static const struct key k[] = {
		{ "id", T(JR_STRING), true, 0 }, { "name", T(JR_STRING), true, OPTF_MAX_NAME },
		{ "set", T(JR_NULL) | T(JR_OBJECT), true, 0 }, { "was", T(JR_ARRAY), false, 0 },
		{ "notes", T(JR_STRING), false, 0 } };
	uint32_t m[5];
	if (shape(p, n, "a choice", k, 5, m) || read_id(p, m[0], &c->id) || read_was(p, m[3], c->was, &c->nwas))
		return -1;
	c->name = jr_text(d, m[1]);
	c->writes = d->node[m[2]].type == JR_OBJECT;
	if (!c->writes)
		return 0;
	if (!(c->value = list(p, m[2], "values in a set", 0, OPTF_MAX_VALUES, sizeof *c->value, &c->nvalues)))
		return -1;
	struct optf_value *v = c->value;
	for (uint32_t s = d->node[m[2]].first; s; s = d->node[s].next, v++) {
		if (!id_ok(key_of(d, s), d->node[s].key_len))
			return fail(p, OPTF_ID, "the value \"%.60s\"", key_of(d, s));
		if (d->node[s].type != JR_NUMBER)
			return fail(p, OPTF_WRONG_TYPE, "the value \"%s\" is not a number", key_of(d, s));
		v->name = key_of(d, s);
		v->number = jr_text(d, s);
	}
	return 0;
}

static int read_write(struct reader *p, uint32_t n, const struct optf_option *o, struct optf_write *w)
{
	const struct jr_doc *d = p->d;
	static const struct key k[] = {
		{ "module", T(JR_STRING), true, 0 }, { "at", T(JR_STRING), true, 0 }, { "bytes", T(JR_STRING), false, 0 },
		{ "value", T(JR_STRING) | T(JR_OBJECT), false, 0 }, { "as", T(JR_STRING), false, 0 },
		{ "notes", T(JR_STRING), false, 0 } };
	uint32_t m[6];
	if (shape(p, n, "a write", k, 6, m))
		return -1;
	if (!m[2] == !m[3] || !m[3] != !m[4])
		return fail(p, OPTF_WRITE_FORM, "a write has \"bytes\", or \"value\" and \"as\"");
	w->module = jr_text(d, m[0]);
	unsigned i = 0;
	while (i < p->ncommon && strcmp(p->common[i], w->module))
		i++;
	if (i == p->ncommon)
		return fail(p, OPTF_MODULE_UNKNOWN, "\"%.60s\" is not a module of the version, in each of its sets", w->module);

	const char *s = jr_text(d, m[1]);
	const uint32_t len = d->node[m[1]].len;
	bool ok = len >= 3 && len <= 18 && s[0] == '0' && s[1] == 'x';
	for (uint32_t j = 2; ok && j < len; j++) {
		ok = hex(s[j]) >= 0;
		w->at = w->at << 4 | (uint64_t)hex(s[j]);
	}
	if (!ok || w->at > UINT64_MAX - OPTF_MAX_BYTES)
		return fail(p, OPTF_AT, "\"%.60s\"", s);

	if (m[2]) {
		s = jr_text(d, m[2]);
		const uint32_t digits = d->node[m[2]].len;
		ok = !(digits & 1) && digits / 2 <= OPTF_MAX_BYTES;
		for (uint32_t j = 0; ok && j < digits; j += 2) {
			ok = hex(s[j]) >= 0 && hex(s[j + 1]) >= 0;
			w->bytes[j / 2] = ok ? (uint8_t)(hex(s[j]) << 4 | hex(s[j + 1])) : 0;
		}
		if (!ok)
			return fail(p, OPTF_BYTES, "at 0x%llx: not 1 to %u bytes in hexadecimal", (unsigned long long)w->at, OPTF_MAX_BYTES);
		w->len = digits / 2;
	} else {
		static const struct { const char *name; enum optf_as as; unsigned len; } types[] = {
			{ "u8", OPTF_U8, 1 }, { "u16", OPTF_U16, 2 }, { "u32", OPTF_U32, 4 }, { "f32", OPTF_F32, 4 } };
		s = jr_text(d, m[4]);
		for (unsigned j = 0; j < 4; j++)
			if (!strcmp(s, types[j].name))
				w->as = types[j].as, w->len = types[j].len;
		if (!w->len)
			return fail(p, OPTF_AS, "\"%.60s\"", s);
		if ((d->node[m[3]].type == JR_OBJECT) != o->range)
			return fail(p, OPTF_VALUE_FORM, o->range ? "a range's value is a product" : "a choice's value is a name");
		if (!o->range) {
			w->value = jr_text(d, m[3]);
		} else {
			static const struct key pk[] = {
				{ "of", T(JR_NUMBER), true, 0 }, { "percent", T(JR_TRUE) | T(JR_FALSE), false, 0 },
				{ "multiple", T(JR_NUMBER), false, 0 } };
			uint32_t q[3];
			if (shape(p, m[3], "a product", pk, 3, q))
				return -1;
			if (!whole(d, q[0], 1, UINT32_MAX, &w->of) || (q[2] && !whole(d, q[2], 1, UINT32_MAX, &w->multiple)))
				return fail(p, OPTF_PRODUCT, "\"of\" and \"multiple\" are whole numbers from 1 to 2^32 - 1");
			w->percent = jr_true(d, q[1]);
		}
	}
	if (o->live && w->len != 1 && w->len != 2 && w->len != 4)
		return fail(p, OPTF_LIVE_SIZE, "a live write of %u bytes at 0x%llx", w->len, (unsigned long long)w->at);
	if (o->live && w->at % w->len && !BROKEN(11))
		return fail(p, OPTF_LIVE_ALIGN, "a live write of %u bytes at 0x%llx", w->len, (unsigned long long)w->at);
	return 0;
}

static int read_range(struct reader *p, uint32_t n, uint32_t def, struct optf_option *o)
{
	static const struct key k[] = {
		{ "min", T(JR_NUMBER), true, 0 }, { "max", T(JR_NUMBER), true, 0 }, { "step", T(JR_NUMBER), true, 0 } };
	uint32_t m[3];
	if (shape(p, n, "a range", k, 3, m))
		return -1;
	o->range = true;
	if (!whole(p->d, m[0], 0, OPTF_MAX_RANGE, &o->min) || !whole(p->d, m[1], 0, OPTF_MAX_RANGE, &o->max) ||
	    !whole(p->d, m[2], 1, OPTF_MAX_RANGE, &o->step) || o->min >= o->max || (o->max - o->min) % o->step ||
	    (o->max - o->min) / o->step >= OPTF_MAX_STEPS)
		return fail(p, OPTF_RANGE, "whole numbers up to %u, min below max, a whole number of steps, %u values at most",
			    OPTF_MAX_RANGE, OPTF_MAX_STEPS);
	if (!whole(p->d, def, o->min, o->max, &o->def) || (o->def - o->min) % o->step)
		return fail(p, OPTF_DEFAULT, "the default is not a value of the range");
	return 0;
}

static int read_choices(struct reader *p, uint32_t n, uint32_t def, struct optf_option *o)
{
	const struct jr_doc *d = p->d;
	if (!(o->choice = list(p, n, "choices", 2, OPTF_MAX_CHOICES, sizeof *o->choice, &o->nchoices)))
		return -1;
	unsigned i = 0;
	for (uint32_t c = d->node[n].first; c; c = d->node[c].next, i++) {
		if (read_choice(p, c, &o->choice[i]))
			return -1;
	}
	struct optf_id ids[OPTF_MAX_CHOICES * (1 + OPTF_MAX_WAS)];
	unsigned nids = 0;
	for (i = 0; i < o->nchoices; i++)
		nids = put_ids(ids, nids, i, o->choice[i].id, o->choice[i].was, o->choice[i].nwas);
	if (sort_ids(p, ids, nids, "choice"))
		return -1;
	for (i = 0; i < o->nchoices; i++)
		if (d->node[def].type == JR_STRING && !strcmp(jr_text(d, def), o->choice[i].id))
			break;
	if (i == o->nchoices || o->choice[i].writes)
		return fail(p, OPTF_DEFAULT, "the default is not a choice with \"set\": null");
	o->def = i;
	return 0;
}

/* every value of every pick fits its type */
static int check_values(struct reader *p, const struct optf_option *o)
{
	uint8_t b[OPTF_MAX_BYTES];
	const uint32_t lo = o->range ? o->min : 0, hi = o->range ? o->max : o->nchoices - 1, step = o->range ? o->step : 1;
	for (uint32_t pick = lo; pick <= hi; pick += step) {
		const struct optf_choice *c = o->range ? NULL : &o->choice[pick];
		if (pick == o->def || (c && !c->writes))
			continue;
		for (unsigned i = 0; i < o->nwrites; i++) {
			const struct optf_write *w = &o->write[i];
			unsigned j = 0;
			while (c && w->value && j < c->nvalues && strcmp(c->value[j].name, w->value))
				j++;
			if (c && w->value && j == c->nvalues)
				return fail(p, OPTF_VALUE_MISSING, "the choice \"%s\" sets no \"%.60s\"", c->id, w->value);
			if (!write_bytes(o, w, pick, b))
				return fail(p, OPTF_VALUE_FIT, "write %u, pick %u", i + 1, pick);
		}
	}
	return 0;
}

/* sorted by address, two writes that meet have two neighbours that meet */
static int check_overlap(struct reader *p, const struct optf_option *o)
{
	struct span *s = malloc(o->nwrites * sizeof *s);
	int r = 0;
	if (!s)
		return fail(p, OPTF_MEMORY, "writes");
	put_spans(s, o, 0);
	qsort(s, o->nwrites, sizeof *s, by_span);
	for (unsigned i = 1; !r && !BROKEN(3) && i < o->nwrites; i++)
		if (same(s[i].module, s[i - 1].module) && s[i].at < s[i - 1].end)
			r = fail(p, OPTF_OVERLAP, "writes %u and %u", s[i - 1].write + 1, s[i].write + 1);
	free(s);
	return r;
}

static int read_option(struct reader *p, uint32_t n, const struct optf_version *v, struct optf_option *o)
{
	const struct jr_doc *d = p->d;
	static const struct key k[] = {
		{ "id", T(JR_STRING), true, 0 }, { "name", T(JR_STRING), true, OPTF_MAX_NAME },
		{ "about", T(JR_STRING), true, 0 }, { "kind", T(JR_STRING), true, 0 }, { "applies", T(JR_STRING), true, 0 },
		{ "default", T(JR_STRING) | T(JR_NUMBER), true, 0 }, { "writes", T(JR_ARRAY), true, 0 },
		{ "choices", T(JR_ARRAY), false, 0 }, { "range", T(JR_OBJECT), false, 0 },
		{ "tested", T(JR_OBJECT), false, 0 }, { "was", T(JR_ARRAY), false, 0 }, { "notes", T(JR_STRING), false, 0 },
		{ "category", T(JR_STRING), false, OPTF_MAX_NAME }, { "game", T(JR_ARRAY), false, 0 } };
	uint32_t m[14];
	if (shape(p, n, "an option", k, 14, m) || read_id(p, m[0], &o->id) || read_was(p, m[10], o->was, &o->nwas))
		return -1;
	o->name = jr_text(d, m[1]);
	o->about = jr_text(d, m[2]);
	o->category = m[12] ? jr_text(d, m[12]) : NULL;
	if (read_game(p, m[13], v->game, v->ngame, &o->game, &o->ngame))
		return -1;
	o->picture = !strcmp(jr_text(d, m[3]), "picture");
	if (!o->picture && strcmp(jr_text(d, m[3]), "speed"))
		return fail(p, OPTF_KIND, "\"%.60s\"", jr_text(d, m[3]));
	o->live = !strcmp(jr_text(d, m[4]), "live");
	if (!o->live && strcmp(jr_text(d, m[4]), "start"))
		return fail(p, OPTF_APPLIES, "\"%.60s\"", jr_text(d, m[4]));
	if (m[9]) {
		static const struct key tk[] = { { "date", T(JR_STRING), true, 0 }, { "ariel", T(JR_STRING), true, 0 } };
		uint32_t t[2];
		if (shape(p, m[9], "\"tested\"", tk, 2, t))
			return -1;
		o->tested_date = jr_text(d, t[0]);
		o->tested_ariel = jr_text(d, t[1]);
	}
	if (!m[7] == !m[8])
		return fail(p, OPTF_CHOICES_OR_RANGE, "an option has \"choices\" or \"range\"");
	if (m[8] ? read_range(p, m[8], m[5], o) : read_choices(p, m[7], m[5], o))
		return -1;
	if (!(o->write = list(p, m[6], "writes", 1, 0, sizeof *o->write, &o->nwrites)))
		return -1;
	unsigned i = 0;
	for (uint32_t w = d->node[m[6]].first; w; w = d->node[w].next, i++) {
		if (read_write(p, w, o, &o->write[i]))
			return -1;
	}
	return check_overlap(p, o) ? -1 : check_values(p, o);
}

static int read_set(struct reader *p, uint32_t n, struct optf_set *t)
{
	const struct jr_doc *d = p->d;
	if (d->node[n].type != JR_OBJECT)
		return fail(p, OPTF_WRONG_TYPE, "a set of modules is not an object");
	if (!(t->module = list(p, n, "modules", 1, OPTF_MAX_MODULES, sizeof *t->module, &t->nmodules)))
		return -1;
	struct optf_module *o = t->module;
	for (uint32_t s = d->node[n].first; s; s = d->node[s].next, o++) {
		if (!path_ok(key_of(d, s), d->node[s].key_len))
			return fail(p, OPTF_MODULE_PATH, "\"%.60s\"", key_of(d, s));
		if (d->node[s].type != JR_STRING)
			return fail(p, OPTF_WRONG_TYPE, "the hash of %s is not text", key_of(d, s));
		o->name = key_of(d, s);
		o->sha256 = jr_text(d, s);
		if (d->node[s].len != 64 || strspn(o->sha256, "0123456789abcdef") != 64)
			return fail(p, OPTF_HASH, "%s: not 64 lower-case hexadecimal digits", o->name);
	}
	title_options_sort(t->module, t->nmodules);
	return 0;
}

/* "modules": one set, or a list of them; p->common gets the names every set has */
static int read_sets(struct reader *p, uint32_t n, struct optf_version *v)
{
	const struct jr_doc *d = p->d;
	const bool one = d->node[n].type == JR_OBJECT;
	if (one)
		v->set = calloc(v->nsets = 1, sizeof *v->set);
	else
		v->set = list(p, n, "sets of modules", 1, 0, sizeof *v->set, &v->nsets);
	if (!v->set)
		return one ? fail(p, OPTF_MEMORY, "modules") : -1;
	unsigned i = 0;
	for (uint32_t s = one ? n : d->node[n].first; s; s = one ? 0 : d->node[s].next)
		if (read_set(p, s, &v->set[i++]))
			return -1;
	p->ncommon = 0;
	for (unsigned j = 0; j < v->set[0].nmodules; j++) {
		const char *name = v->set[0].module[j].name;
		for (i = 1; i < v->nsets && title_options_module(v->set[i].module, v->set[i].nmodules, name);)
			i++;
		if (i >= v->nsets)
			p->common[p->ncommon++] = name;
	}
	return 0;
}

static int read_version(struct reader *p, uint32_t n, struct optf_version *v)
{
	const struct jr_doc *d = p->d;
	static const struct key k[] = {
		{ "modules", T(JR_OBJECT) | T(JR_ARRAY), true, 0 }, { "options", T(JR_ARRAY), true, 0 },
		{ "notes", T(JR_STRING), false, 0 }, { "game", T(JR_ARRAY), false, 0 } };
	uint32_t m[4];
	if (shape(p, n, "a version", k, 4, m) || read_sets(p, m[0], v) || read_game(p, m[3], NULL, 0, &v->game, &v->ngame))
		return -1;
	if (!(v->option = list(p, m[1], "options", 1, 0, sizeof *v->option, &v->noptions)))
		return -1;
	unsigned i = 0;
	for (uint32_t s = d->node[m[1]].first; s; s = d->node[s].next, i++) {
		p->option = i + 1;
		if (read_option(p, s, v, &v->option[i]))
			return -1;
	}
	p->option = 0;
	size_t n_ids = 0;
	for (i = 0; i < v->noptions; i++)
		n_ids += 1 + v->option[i].nwas;
	if (!(v->id = malloc(n_ids * sizeof *v->id)))
		return fail(p, OPTF_MEMORY, "ids");
	for (i = 0; i < v->noptions; i++)
		v->nids = put_ids(v->id, v->nids, i, v->option[i].id, v->option[i].was, v->option[i].nwas);
	return sort_ids(p, v->id, v->nids, "option");
}

struct owner {
	const struct optf_set *set;
	unsigned version;
};

/* by the sets' names */
static int by_names(const struct optf_set *a, const struct optf_set *b)
{
	int c = (a->nmodules > b->nmodules) - (a->nmodules < b->nmodules);
	for (unsigned i = 0; !c && i < a->nmodules; i++)
		c = strcmp(a->module[i].name, b->module[i].name);
	return c;
}

static int by_set(const void *a, const void *b)
{
	const struct owner *x = a, *y = b;
	int c = by_names(x->set, y->set);
	for (unsigned i = 0; !c && i < x->set->nmodules; i++)
		c = strcmp(x->set->module[i].sha256, y->set->module[i].sha256);
	return c ? c : (x->version > y->version) - (x->version < y->version);
}

/* one set of either of two lists of names: its hashes of the names both have */
struct shared {
	const char *sha256[OPTF_MAX_MODULES];   /* NULL after the last */
	unsigned list, version;
};

static int by_shared(const void *a, const void *b)
{
	const struct shared *x = a, *y = b;
	int c = 0;
	for (unsigned i = 0; !c && i < OPTF_MAX_MODULES && x->sha256[i]; i++)
		c = strcmp(x->sha256[i], y->sha256[i]);
	return c ? c : (x->list > y->list) - (x->list < y->list);
}

static int both_match(struct reader *p, unsigned a, unsigned b)
{
	p->version = (a > b ? a : b) + 1;
	return fail(p, OPTF_VERSION_DUPLICATE, "the same modules could match version %u%s", (a < b ? a : b) + 1,
		    a == b ? " twice" : " too");
}

/* No two sets for the same modules: two can match together unless a module both name has two hashes. The sets are
 * sorted whole, so those that name the same modules are judged as neighbours; two different lists of names are
 * judged by sorting their sets by the names both have. So the time follows the sets, times the number of different
 * lists: few in a real file, but it is quadratic when every set names other modules. */
static int check_versions(struct reader *p)
{
	const struct optf_file *f = p->f;
	size_t n = 0, k = 0, lists = 0;
	int r = 0;
	for (unsigned i = 0; i < f->nversions; i++)
		n += f->version[i].nsets;
	struct owner *o = malloc(n * sizeof *o);
	size_t *start = malloc((n + 1) * sizeof *start);
	struct shared *t = malloc(n * sizeof *t);
	if (!o || !start || !t) {
		r = fail(p, OPTF_MEMORY, "versions");
		goto end;
	}
	for (unsigned i = 0; i < f->nversions; i++)
		for (unsigned j = 0; j < f->version[i].nsets; j++)
			o[k++] = (struct owner){ &f->version[i].set[j], i };
	qsort(o, n, sizeof *o, by_set);
	for (size_t i = 0; !r && i < n; i++) {
		const bool other = !i || by_names(o[i].set, o[i - 1].set);
		if (other || BROKEN(16))
			start[lists++] = i;
		const struct owner before = { i ? o[i - 1].set : NULL, o[i].version };
		if (!other && !by_set(&o[i], &before))
			r = both_match(p, o[i - 1].version, o[i].version);
	}
	start[lists] = n;
	for (size_t a = 0; !r && a < lists; a++)
		for (size_t b = a + 1; !r && b < lists; b++) {
			const size_t side[2] = { a, b };
			k = 0;
			for (unsigned s = 0; s < 2; s++) {
				const struct optf_set *other = o[start[side[!s]]].set;
				for (size_t i = start[side[s]]; i < start[side[s] + 1]; i++, k++) {
					unsigned c = 0;
					t[k] = (struct shared){ .list = s, .version = o[i].version };
					for (unsigned j = 0; j < o[i].set->nmodules; j++)
						if (title_options_module(other->module, other->nmodules, o[i].set->module[j].name))
							t[k].sha256[c++] = o[i].set->module[j].sha256;
				}
			}
			qsort(t, k, sizeof *t, by_shared);
			for (size_t i = 1; !r && i < k; i++) {
				struct shared x = t[i];
				x.list = t[i - 1].list;
				if (t[i].list != t[i - 1].list && !by_shared(&x, &t[i - 1]))
					r = both_match(p, t[i - 1].version, t[i].version);
			}
		}
end:
	free(o);
	free(start);
	free(t);
	return r;
}

struct text {
	const char *s;
	uint32_t len;
};

static int by_bytes(const void *a, const void *b)
{
	const struct text *x = a, *y = b;
	return x->len != y->len ? (x->len > y->len) - (x->len < y->len) : memcmp(x->s, y->s, x->len);
}

/* no object names a member twice: the tree would hide the second one */
static int check_keys(struct reader *p)
{
	const struct jr_doc *d = p->d;
	struct text *t = NULL;
	size_t room = 0;
	int r = 0;
	for (uint32_t o = 1; !r && o <= d->count; o++) {
		size_t n = 0;
		for (uint32_t m = d->node[o].type == JR_OBJECT ? d->node[o].first : 0; m; m = d->node[m].next) {
			if (n == room) {
				room = room ? 2 * room : 64;
				struct text *more = realloc(t, room * sizeof *t);
				if (!more) {
					free(t);
					return fail(p, OPTF_MEMORY, "keys");
				}
				t = more;
			}
			t[n++] = (struct text){ key_of(d, m), d->node[m].key_len };
		}
		if (n > 1)
			qsort(t, n, sizeof *t, by_bytes);
		for (size_t i = 1; !r && i < n; i++)
			if (!by_bytes(&t[i], &t[i - 1]))
				r = fail(p, OPTF_DUPLICATE_KEY, "\"%.60s\"", t[i].s);
	}
	free(t);
	return r;
}

bool title_options_id_ok(const char *s)
{
	for (unsigned i = 0; i < 9; i++)
		if (i < 4 ? s[i] < 'A' || s[i] > 'Z' : s[i] < '0' || s[i] > '9')
			return false;
	return !s[9];
}

static int read_file(struct reader *p, const char *title)
{
	const struct jr_doc *d = p->d;
	static const struct key k[] = {
		{ "format", T(JR_NUMBER), true, 0 }, { "revision", T(JR_NUMBER), true, 0 }, { "title", T(JR_STRING), true, 0 },
		{ "versions", T(JR_ARRAY), true, 0 }, { "notes", T(JR_STRING), false, 0 } };
	uint32_t m[5], format = 0;
	if (check_keys(p))
		return -1;
	/* the format first: another one may have other keys */
	const uint32_t f = jr_get_type(d, 1, "format", JR_NUMBER);
	if (f && !whole(d, f, OPTF_FORMAT, OPTF_FORMAT, &format) && !BROKEN(10))
		return fail(p, OPTF_FORMAT_OTHER, "format %.20s, this Ariel reads %u", jr_text(d, f), OPTF_FORMAT);
	if (shape(p, 1, "the file", k, 5, m))
		return -1;
	if (!whole(d, m[1], 1, UINT32_MAX, &p->f->revision))
		return fail(p, OPTF_REVISION, "%.20s is not a whole number from 1", jr_text(d, m[1]));
	p->f->title = jr_text(d, m[2]);
	if (!title_options_id_ok(p->f->title) || (title && strcmp(title, p->f->title)))
		return fail(p, OPTF_TITLE, "\"%.60s\"%s%.20s", p->f->title, title ? ", wanted " : " is not a title id", title ? title : "");
	struct optf_version *v = p->f->version =
		list(p, m[3], "versions", 1, 0, sizeof *v, &p->f->nversions);
	if (!v)
		return -1;
	unsigned i = 0;
	for (uint32_t n = d->node[m[3]].first; n; n = d->node[n].next, i++) {
		p->version = i + 1;
		if (read_version(p, n, &v[i]))
			return -1;
	}
	p->version = 0;
	return check_versions(p);
}

int title_options_parse(struct optf_file *f, const char *text, size_t n, const char *title, struct optf_error *e)
{
	struct reader p = { .f = f, .d = &f->doc, .e = e };
	char why[128];
	memset(f, 0, sizeof *f);
	memset(e, 0, sizeof *e);
	if (!n || n > OPTF_MAX_FILE)
		return fail(&p, OPTF_SIZE, "%zu bytes (1 to %u)", n, OPTF_MAX_FILE);
	for (size_t i = 0; i < n; i++)
		if ((unsigned char)text[i] >= 0x80)
			return fail(&p, OPTF_ASCII, "byte %zu is not ASCII", i);
	if (jr_parse(&f->doc, text, n, why, sizeof why))
		return fail(&p, OPTF_JSON, "%s", why);
	if (read_file(&p, title)) {
		title_options_free(f);
		return -1;
	}
	return 0;
}

void title_options_free(struct optf_file *f)
{
	for (unsigned i = 0; f->version && i < f->nversions; i++) {
		struct optf_version *v = &f->version[i];
		for (unsigned j = 0; v->option && j < v->noptions; j++) {
			for (unsigned k = 0; v->option[j].choice && k < v->option[j].nchoices; k++)
				free(v->option[j].choice[k].value);
			free(v->option[j].choice);
			free(v->option[j].write);
			free(v->option[j].game);
		}
		free(v->option);
		for (unsigned j = 0; v->set && j < v->nsets; j++)
			free(v->set[j].module);
		free(v->set);
		free(v->game);
		free(v->id);
	}
	free(f->version);
	jr_free(&f->doc);
	memset(f, 0, sizeof *f);
}

/* ---- the user's choice ---- */

static int by_name(const void *a, const void *b)
{
	return strcmp(((const struct optf_module *)a)->name, ((const struct optf_module *)b)->name);
}

void title_options_sort(struct optf_module *have, unsigned n)
{
	if (n)
		qsort(have, n, sizeof *have, by_name);
}

const struct optf_module *title_options_module(const struct optf_module *have, unsigned n, const char *name)
{
	const struct optf_module key = { name, NULL };
	return n ? bsearch(&key, have, n, sizeof *have, by_name) : NULL;
}

const struct optf_version *title_options_version(const struct optf_file *f, const struct optf_module *have, unsigned n)
{
	for (unsigned i = 0; i < f->nversions; i++) {
		const struct optf_version *v = &f->version[i];
		for (unsigned k = 0; k < (BROKEN(21) ? 1 : v->nsets); k++) {
			const struct optf_set *t = &v->set[k];
			unsigned found = 0;
			for (unsigned j = 0; j < t->nmodules; j++) {
				const struct optf_module *m = title_options_module(have, n, t->module[j].name);
				found += m && (!strcmp(t->module[j].sha256, m->sha256) || BROKEN(6));
			}
			if (found == t->nmodules)
				return v;
		}
	}
	return NULL;
}

uint32_t title_options_game(const char *s)
{
	uint32_t from, to;
	if (!s || strlen(s) != 10 || s[2] != '.' || s[6] != '.')
		return OPTF_NO_GAME;
	const char *end = game_number(s, false, &from, &to);
	return end == s + 10 ? from : OPTF_NO_GAME;
}

uint32_t title_options_param(const char *text, size_t n, char *says, size_t saysz)
{
	uint32_t game = OPTF_NO_GAME;
	char why[128];
	struct jr_doc d;
	if (jr_parse(&d, text, n, why, sizeof why)) {
		snprintf(says, saysz, "param.json cannot be read as JSON: %s", why);
		return game;
	}
	const uint32_t m = jr_get_type(&d, 1, "contentVersion", JR_STRING);
	if (!m) {
		snprintf(says, saysz, "the title gives no version");
	} else if (strlen(jr_text(&d, m)) != d.node[m].len && !BROKEN(22)) {
		snprintf(says, saysz, "the title's contentVersion has a NUL character");
	} else {
		game = title_options_game(jr_text(&d, m));
		snprintf(says, saysz, game == OPTF_NO_GAME ? "the title's \"%.20s\" is not NN.NNN.NNN" : "the title is %.20s",
			 jr_text(&d, m));
	}
	jr_free(&d);
	return game;
}

bool title_options_for(const struct optf_version *v, const struct optf_option *o, uint32_t game)
{
	return in_game(v->game, v->ngame, game) && (!o || in_game(o->game, o->ngame, game));
}

const struct optf_option *title_options_option(const struct optf_version *v, const char *id)
{
	const struct optf_id key = { id, 0 }, *t = bsearch(&key, v->id, v->nids, sizeof key, by_id);
	const struct optf_option *o = t ? &v->option[t->of] : NULL;
	return o && BROKEN(5) && strcmp(o->id, id) ? NULL : o;
}

int title_options_pick(const struct optf_option *o, const char *stored, uint32_t *pick)
{
	*pick = o->def;
	for (unsigned i = 0; !o->range && i < o->nchoices; i++) {
		const struct optf_choice *c = &o->choice[i];
		if (!strcmp(c->id, stored) || (in_was(stored, c->was, c->nwas) && !BROKEN(5)))
			return *pick = i, 0;
	}
	if (!o->range || !stored[0] || strlen(stored) > 6 || (stored[0] == '0' && stored[1]))
		return -1;
	uint32_t v = 0;
	for (const char *s = stored; *s; s++) {
		if (*s < '0' || *s > '9')
			return -1;
		v = v * 10 + (uint32_t)(*s - '0');
	}
	if (v < o->min || v > o->max || (v - o->min) % o->step)
		return -1;
	*pick = v;
	return 0;
}

static bool writes_at(const struct optf_active *a)
{
	return a->refused.code == OPTF_OK && a->pick != a->option->def && (a->option->range || a->option->choice[a->pick].writes);
}

static void leave_out(struct optf_active *a, enum optf_code c, const char *why, const struct optf_write *w)
{
	a->refused.code = c;
	snprintf(a->refused.where, sizeof a->refused.where, "option %s: %s 0x%llx, %u bytes: %s", a->option->id, w->module,
		 (unsigned long long)w->at, w->len, why);
}

/* The ranges by kind, for "how far do the ranges that start before here reach": a write meets one of a kind when
 * the ones that start before its end reach past its start, and is inside one when the ones that start at or
 * before its start reach its end. Kinds: a closed range's code, and the three of a segment. */
enum { SEGMENT, WRITABLE, CODE };       /* below every closed code */

struct reach {
	const char *module;
	unsigned kind;
	uint64_t at, end;       /* once sorted: the furthest end of this kind so far */
};

static int by_reach(const void *a, const void *b)
{
	const struct reach *x = a, *y = b;
	if (!same(x->module, y->module))
		return strcmp(x->module, y->module);
	if (x->kind != y->kind)
		return x->kind > y->kind ? 1 : -1;
	return (x->at > y->at) - (x->at < y->at);
}

static struct reach *sort_ranges(const struct optf_range *r, unsigned nr, size_t *n)
{
	struct reach *t = malloc((3 * (size_t)nr + 1) * sizeof *t);
	*n = 0;
	for (unsigned i = 0; t && i < nr; i++) {
		struct reach e = { r[i].module, r[i].closed, r[i].at, r[i].size > UINT64_MAX - r[i].at ? UINT64_MAX : r[i].at + r[i].size };
		if (!r[i].closed && r[i].write)
			e.kind = WRITABLE, t[(*n)++] = e;
		if (!r[i].closed && r[i].exec)
			e.kind = CODE, t[(*n)++] = e;
		if (!r[i].closed)
			e.kind = SEGMENT;
		t[(*n)++] = e;
	}
	if (t && *n)
		qsort(t, *n, sizeof *t, by_reach);
	for (size_t i = 1; t && i < *n; i++)
		if (t[i].kind == t[i - 1].kind && same(t[i].module, t[i - 1].module) && t[i].end < t[i - 1].end)
			t[i].end = t[i - 1].end;
	return t;
}

/* the furthest end of the module's ranges of this kind that start before "before"; 0 for none */
static uint64_t reach(const struct reach *t, size_t n, const char *module, unsigned kind, uint64_t before)
{
	const struct reach key = { module, kind, before, 0 };
	size_t lo = 0, hi = n;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		if (by_reach(&t[mid], &key) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo && t[lo - 1].kind == kind && same(t[lo - 1].module, module) ? t[lo - 1].end : 0;
}

static void check_active(struct optf_active *a, const struct reach *t, size_t n)
{
	const struct optf_option *o = a->option;
	memset(&a->refused, 0, sizeof a->refused);
	if (o->range ? a->pick < o->min || a->pick > o->max || (a->pick - o->min) % o->step : a->pick >= o->nchoices) {
		a->refused.code = OPTF_PICK;
		snprintf(a->refused.where, sizeof a->refused.where, "option %s: no pick %u", o->id, a->pick);
		return;
	}
	for (unsigned i = 0; writes_at(a) && i < o->nwrites; i++) {
		const struct optf_write *w = &o->write[i];
		const uint64_t end = w->at + w->len;
		enum optf_code closed = OPTF_LATE_MODULE;
		while (closed <= OPTF_LOADER_TABLE && reach(t, n, w->module, closed, end) <= w->at)
			closed++;
		if (closed <= OPTF_LOADER_TABLE && !BROKEN(14))
			leave_out(a, closed, closed == OPTF_RELOCATION ? "the loader relocates these bytes" :
				  closed == OPTF_LATE_MODULE ? "the title loads this module after its start" :
				  "the loader reads these bytes", w);
		else if (reach(t, n, w->module, SEGMENT, w->at + 1) < end && !BROKEN(8))
			leave_out(a, OPTF_OUTSIDE_MODULE, "not inside one segment's file bytes", w);
		else if (o->live && !BROKEN(9) &&
			 (reach(t, n, w->module, CODE, end) > w->at || reach(t, n, w->module, WRITABLE, w->at + 1) < end))
			leave_out(a, OPTF_LIVE_SEGMENT, "live needs a writable segment without code", w);
	}
}

struct clash {
	unsigned write, with;   /* the option's first write that another option also makes, and that option */
};

static void clash_at(struct clash *c, const struct span *s, unsigned with)
{
	if (s->write < c[s->of].write)
		c[s->of] = (struct clash){ s->write, with };
}

/* Every option with a write that meets one of another: s sorted. Of the writes before one, only the furthest end
 * of another option counts; of those after it, only the nearest of another option. */
static void find_clashes(struct clash *c, const struct span *s, size_t n)
{
	struct { uint64_t end; unsigned of; } a = { 0, 0 }, b = { 0, 0 };       /* the furthest, and of another option than a's */
	for (size_t i = 0; i < n && BROKEN(16); i++)
		for (size_t j = 0; j < n; j++)
			if (s[i].of != s[j].of && same(s[i].module, s[j].module) && s[i].at < s[j].end && s[j].at < s[i].end)
				clash_at(c, &s[i], s[j].of);
	if (BROKEN(4) || BROKEN(16))
		return;
	for (size_t i = 0; i < n; i++) {
		if (i && !same(s[i].module, s[i - 1].module))
			a.end = b.end = 0;
		if ((a.of == s[i].of ? b.end : a.end) > s[i].at)
			clash_at(c, &s[i], a.of == s[i].of ? b.of : a.of);
		if (a.end && a.of != s[i].of && s[i].end > a.end)
			b = a, a.end = 0;
		if (!a.end || a.of == s[i].of) {
			a.end = s[i].end > a.end ? s[i].end : a.end;
			a.of = s[i].of;
		} else if (s[i].end > b.end) {
			b.end = s[i].end;
			b.of = s[i].of;
		}
	}
	for (size_t i = n, next = n; i-- > 0;) {
		if (i + 1 < n && s[i + 1].of != s[i].of)
			next = i + 1;
		if (next < n && same(s[next].module, s[i].module) && s[next].at < s[i].end)
			clash_at(c, &s[i], s[next].of);
	}
}

int title_options_writes(struct optf_active *a, unsigned n, const struct optf_range *r, unsigned nr,
			 struct optf_patch **out)
{
	size_t nt, total = 0;
	*out = NULL;
	struct reach *t = sort_ranges(r, nr, &nt);
	if (!t)
		return -1;
	for (unsigned i = 0; i < n; i++) {
		check_active(&a[i], t, nt);
		total += writes_at(&a[i]) ? a[i].option->nwrites : 0;
	}
	free(t);
	/* every pair is judged before one is left out, so the order of the options does not matter */
	struct clash *c = malloc((n + 1) * sizeof *c);
	struct span *s = malloc((total + 1) * sizeof *s), *last = s;
	if (!c || !s) {
		free(c);
		free(s);
		return -1;
	}
	for (unsigned i = 0; i < n; i++) {
		c[i] = (struct clash){ UINT_MAX, 0 };
		if (writes_at(&a[i]))
			last = put_spans(last, a[i].option, i);
	}
	if (total)
		qsort(s, total, sizeof *s, by_span);
	find_clashes(c, s, total);
	free(s);
	for (unsigned i = 0; i < n; i++) {
		char why[80];
		if (c[i].write == UINT_MAX)
			continue;
		total -= a[i].option->nwrites;
		snprintf(why, sizeof why, "the option %s writes there too", a[c[i].with].option->id);
		leave_out(&a[i], OPTF_OPTIONS_OVERLAP, why, &a[i].option->write[c[i].write]);
	}
	free(c);
	if (!total)
		return 0;
	struct optf_patch *q = *out = calloc(total, sizeof *q);
	if (!q)
		return -1;
	for (unsigned i = 0; i < n; i++)
		for (unsigned k = 0; writes_at(&a[i]) && k < a[i].option->nwrites; k++, q++) {
			const struct optf_write *w = &a[i].option->write[k];
			q->module = w->module;
			q->at = w->at;
			q->len = w->len;
			q->active = i;
			write_bytes(a[i].option, w, a[i].pick, q->bytes);       /* checked for every pick when the file was read */
		}
	return (int)total;
}

/* ---- what became of the options asked for ---- */

static size_t answer_id(const char *s, const char *end)
{
	const char *a = s;
	while (s < end && ((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-'))
		s++;
	return s - a <= (int)OPTF_MAX_ID ? (size_t)(s - a) : 0;
}

char *title_options_answer_text(const struct optf_answer *a, unsigned n, unsigned *lines, size_t *len)
{
	const size_t room = ((size_t)n + 2) * OPTF_ANSWER_LINE;
	char *t = malloc(room);
	*lines = 0;
	*len = 0;
	for (unsigned i = 0; t && i < n; i++) {
		const size_t k = strlen(a[i].id);
		if (!k || answer_id(a[i].id, a[i].id + k) != k)
			continue;
		*len += (size_t)snprintf(t + *len, room - *len, "%s %u\n", a[i].id, (unsigned)a[i].code);
		++*lines;
	}
	if (t)
		*len += (size_t)snprintf(t + *len, room - *len, "# %u %u\n", *lines, (unsigned)OPTF_CODES);
	return t;
}

bool title_options_answer_read(const char *text, size_t len, struct optf_answer *a, unsigned n)
{
	const char *s = text, *const end = text + len;
	char last[OPTF_ANSWER_LINE];
	for (unsigned i = 0; i < n; i++) {
		const size_t k = answer_id(s, end);
		unsigned code = 0, digits = 0;
		if (!k || s + k == end || s[k] != ' ')
			return false;
		memcpy(a[i].id, s, k);
		a[i].id[k] = 0;
		for (s += k + 1; s < end && *s >= '0' && *s <= '9' && digits < 4; s++, digits++)
			code = code * 10 + (unsigned)(*s - '0');
		if (!digits || (digits > 1 && s[-(int)digits] == '0') || s == end || *s++ != '\n' || code >= OPTF_CODES)
			return false;
		a[i].code = (enum optf_code)code;
	}
	const int k = snprintf(last, sizeof last, "# %u %u\n", n, (unsigned)OPTF_CODES);
	return end - s == k && !memcmp(s, last, (size_t)k);
}
