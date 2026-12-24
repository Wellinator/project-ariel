// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a small JSON reader for the system's own use (json_read.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_read.h"

/* The parser calls itself once per level, so a limit protects the stack. 32 is Ariel's own: the trophy
 * files it reads nest a few levels. */
#define JR_MAX_DEPTH  32
#define JR_STR_(x) #x
#define JR_STR(x)  JR_STR_(x)

struct jr_parser {
	struct jr_doc *d;
	const char *t;
	size_t n, at;
	char *err;
	size_t errsz;
	int failed;
};

static int fail(struct jr_parser *p, const char *why)
{
	if (!p->failed)
		snprintf(p->err, p->errsz, "%s at byte %zu", why, p->at);
	p->failed = 1;
	return -1;
}

static void space(struct jr_parser *p)
{
	while (p->at < p->n && (p->t[p->at] == ' ' || p->t[p->at] == '\t' || p->t[p->at] == '\n' || p->t[p->at] == '\r'))
		p->at++;
}

static uint32_t new_node(struct jr_parser *p, uint8_t type)
{
	struct jr_doc *d = p->d;
	/* no limit on the values: each takes at least a byte of text, so the text bounds them. The indices
	 * are 32-bit, and the table doubles. */
	if (d->count + 1 >= d->cap) {
		if (d->cap > UINT32_MAX / 2)
			return fail(p, "more values than a 32-bit index counts"), 0;
		uint32_t cap = d->cap ? d->cap * 2 : 256;
		struct jr_node *nn = realloc(d->node, (size_t)cap * sizeof *nn);
		if (!nn)
			return fail(p, "out of memory"), 0;
		d->node = nn;
		d->cap = cap;
	}
	uint32_t i = ++d->count;
	memset(&d->node[i], 0, sizeof d->node[i]);
	d->node[i].type = type;
	return i;
}

static int arena_put(struct jr_parser *p, const char *bytes, size_t len)
{
	struct jr_doc *d = p->d;
	if (d->used + len + 1 > d->size) {
		size_t size = d->size ? d->size : 4096;
		while (d->used + len + 1 > size)
			size *= 2;
		char *na = realloc(d->arena, size);
		if (!na)
			return fail(p, "out of memory");
		d->arena = na;
		d->size = size;
	}
	memcpy(d->arena + d->used, bytes, len);
	d->used += len;
	return 0;
}

static int hex4(struct jr_parser *p, uint32_t *v)
{
	if (p->at + 4 > p->n)
		return fail(p, "a short \\u escape");
	*v = 0;
	for (int i = 0; i < 4; i++) {
		char c = p->t[p->at++];
		*v <<= 4;
		if (c >= '0' && c <= '9')
			*v |= (uint32_t)(c - '0');
		else if (c >= 'a' && c <= 'f')
			*v |= (uint32_t)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			*v |= (uint32_t)(c - 'A' + 10);
		else
			return fail(p, "a \\u escape that is not hexadecimal");
	}
	return 0;
}

static int put_utf8(struct jr_parser *p, uint32_t c)
{
	char b[4];
	size_t n;
	if (c < 0x80) {
		b[0] = (char)c, n = 1;
	} else if (c < 0x800) {
		b[0] = (char)(0xC0 | c >> 6), b[1] = (char)(0x80 | (c & 0x3F)), n = 2;
	} else if (c < 0x10000) {
		b[0] = (char)(0xE0 | c >> 12), b[1] = (char)(0x80 | ((c >> 6) & 0x3F)), b[2] = (char)(0x80 | (c & 0x3F)), n = 3;
	} else {
		b[0] = (char)(0xF0 | c >> 18), b[1] = (char)(0x80 | ((c >> 12) & 0x3F));
		b[2] = (char)(0x80 | ((c >> 6) & 0x3F)), b[3] = (char)(0x80 | (c & 0x3F)), n = 4;
	}
	return arena_put(p, b, n);
}

/* a string at p->at (the opening quote), decoded into the arena: its offset and length */
static int string(struct jr_parser *p, uint32_t *off, uint32_t *len)
{
	p->at++;
	size_t start = p->d->used;
	for (;;) {
		if (p->at >= p->n)
			return fail(p, "an unterminated string");
		unsigned char c = (unsigned char)p->t[p->at];
		if (c == '"') {
			p->at++;
			break;
		}
		if (c < 0x20)
			return fail(p, "a control character in a string");
		if (c != '\\') {
			size_t s = p->at;
			while (p->at < p->n && p->t[p->at] != '"' && p->t[p->at] != '\\' && (unsigned char)p->t[p->at] >= 0x20)
				p->at++;
			if (arena_put(p, p->t + s, p->at - s))
				return -1;
			continue;
		}
		if (++p->at >= p->n)
			return fail(p, "an unterminated escape");
		char e = p->t[p->at++];
		const char *simple = strchr("\"\\/bfnrt", e);
		if (simple && e) {
			static const char out[] = "\"\\/\b\f\n\r\t";
			if (arena_put(p, &out[simple - "\"\\/bfnrt"], 1))
				return -1;
			continue;
		}
		if (e != 'u')
			return fail(p, "an unknown escape");
		uint32_t u;
		if (hex4(p, &u))
			return -1;
		if (u >= 0xD800 && u < 0xDC00) {
			uint32_t lo;
			if (p->at + 2 > p->n || p->t[p->at] != '\\' || p->t[p->at + 1] != 'u')
				return fail(p, "a high surrogate alone");
			p->at += 2;
			if (hex4(p, &lo))
				return -1;
			if (lo < 0xDC00 || lo >= 0xE000)
				return fail(p, "a high surrogate without its low half");
			u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
		} else if (u >= 0xDC00 && u < 0xE000) {
			return fail(p, "a low surrogate alone");
		}
		if (put_utf8(p, u))
			return -1;
	}
	if (arena_put(p, "", 1))
		return -1;
	*off = (uint32_t)start;
	*len = (uint32_t)(p->d->used - start - 1);
	return 0;
}

static uint32_t value(struct jr_parser *p, int depth);

static uint32_t container(struct jr_parser *p, int depth, int object)
{
	uint32_t self = new_node(p, object ? JR_OBJECT : JR_ARRAY);
	if (!self)
		return 0;
	p->at++;
	space(p);
	char close = object ? '}' : ']';
	if (p->at < p->n && p->t[p->at] == close) {
		p->at++;
		return self;
	}
	uint32_t last = 0;
	for (;;) {
		uint32_t key = 0, key_len = 0;
		if (object) {
			space(p);
			if (p->at >= p->n || p->t[p->at] != '"')
				return fail(p, "an object member without a name"), 0;
			if (string(p, &key, &key_len))
				return 0;
			space(p);
			if (p->at >= p->n || p->t[p->at] != ':')
				return fail(p, "a member name without ':'"), 0;
			p->at++;
		}
		uint32_t v = value(p, depth + 1);
		if (!v)
			return 0;
		p->d->node[v].key = key;
		p->d->node[v].key_len = key_len;
		if (last)
			p->d->node[last].next = v;
		else
			p->d->node[self].first = v;
		last = v;
		space(p);
		if (p->at < p->n && p->t[p->at] == ',') {
			p->at++;
			continue;
		}
		if (p->at < p->n && p->t[p->at] == close) {
			p->at++;
			return self;
		}
		return fail(p, object ? "an object without ',' or '}'" : "an array without ',' or ']'"), 0;
	}
}

static uint32_t value(struct jr_parser *p, int depth)
{
	if (depth >= JR_MAX_DEPTH)
		return fail(p, "values nested deeper than " JR_STR(JR_MAX_DEPTH) " levels"), 0;
	space(p);
	if (p->at >= p->n)
		return fail(p, "a value missing"), 0;
	char c = p->t[p->at];
	if (c == '{' || c == '[')
		return container(p, depth, c == '{');
	if (c == '"') {
		uint32_t n = new_node(p, JR_STRING);
		if (!n || string(p, &p->d->node[n].str, &p->d->node[n].len))
			return 0;
		return n;
	}
	static const struct { const char *word; uint8_t type; } words[] = {
		{ "true", JR_TRUE }, { "false", JR_FALSE }, { "null", JR_NULL } };
	for (unsigned i = 0; i < 3; i++) {
		size_t l = strlen(words[i].word);
		if (p->n - p->at >= l && !memcmp(p->t + p->at, words[i].word, l)) {
			p->at += l;
			return new_node(p, words[i].type);
		}
	}
	/* a number: -? (0 | [1-9][0-9]*) (. [0-9]+)? ([eE] [+-]? [0-9]+)?, kept as its text */
	size_t s = p->at;
	if (p->at < p->n && p->t[p->at] == '-')
		p->at++;
	size_t digits = p->at;
	while (p->at < p->n && p->t[p->at] >= '0' && p->t[p->at] <= '9')
		p->at++;
	if (p->at == digits || (p->t[digits] == '0' && p->at - digits > 1))
		return p->at = s, fail(p, "not a value"), 0;
	if (p->at < p->n && p->t[p->at] == '.') {
		size_t f = ++p->at;
		while (p->at < p->n && p->t[p->at] >= '0' && p->t[p->at] <= '9')
			p->at++;
		if (p->at == f)
			return fail(p, "a fraction without digits"), 0;
	}
	if (p->at < p->n && (p->t[p->at] == 'e' || p->t[p->at] == 'E')) {
		p->at++;
		if (p->at < p->n && (p->t[p->at] == '+' || p->t[p->at] == '-'))
			p->at++;
		size_t x = p->at;
		while (p->at < p->n && p->t[p->at] >= '0' && p->t[p->at] <= '9')
			p->at++;
		if (p->at == x)
			return fail(p, "an exponent without digits"), 0;
	}
	uint32_t n = new_node(p, JR_NUMBER);
	if (!n)
		return 0;
	p->d->node[n].str = (uint32_t)p->d->used;
	p->d->node[n].len = (uint32_t)(p->at - s);
	if (arena_put(p, p->t + s, p->at - s) || arena_put(p, "", 1))
		return 0;
	return n;
}

int jr_parse(struct jr_doc *d, const char *text, size_t n, char *err, size_t errsz)
{
	memset(d, 0, sizeof *d);
	struct jr_parser p = { d, text, n, 0, err, errsz, 0 };
	if (n >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3))
		p.at = 3;
	uint32_t root = value(&p, 0);
	if (root) {
		space(&p);
		if (p.at != n)
			fail(&p, "text after the document");
	}
	if (p.failed || root != 1) {
		if (!p.failed)
			fail(&p, "no document");
		jr_free(d);
		return -1;
	}
	return 0;
}

void jr_free(struct jr_doc *d)
{
	free(d->node);
	free(d->arena);
	memset(d, 0, sizeof *d);
}

uint32_t jr_get(const struct jr_doc *d, uint32_t object, const char *name)
{
	if (!object || d->node[object].type != JR_OBJECT)
		return 0;
	size_t l = strlen(name);
	for (uint32_t m = d->node[object].first; m; m = d->node[m].next)
		if (d->node[m].key_len == l && !memcmp(d->arena + d->node[m].key, name, l))
			return m;
	return 0;
}

uint32_t jr_get_type(const struct jr_doc *d, uint32_t object, const char *name, enum jr_type type)
{
	uint32_t m = jr_get(d, object, name);
	return m && d->node[m].type == type ? m : 0;
}

int jr_unsigned(const struct jr_doc *d, uint32_t n, uint64_t *v)
{
	if (!n || (d->node[n].type != JR_NUMBER && d->node[n].type != JR_STRING))
		return -1;
	const char *s = jr_text(d, n);
	uint32_t len = d->node[n].len;
	if (!len)
		return -1;
	uint64_t x = 0;
	for (uint32_t i = 0; i < len; i++) {
		if (s[i] < '0' || s[i] > '9')
			return -1;
		uint64_t digit = (uint64_t)(s[i] - '0');
		if (x > (UINT64_MAX - digit) / 10)
			return -1;
		x = x * 10 + digit;
	}
	*v = x;
	return 0;
}
