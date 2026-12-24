/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's name from its sce_sys/param.json (sdk/PROPOSAL-game-library.md,
 * decision 2A). Header-only: used by the launcher (launcher/library.h) and shell/param_test.
 *
 * The whole document is checked against the JSON grammar (RFC 8259: objects, arrays, strings
 * with every escape, numbers, true / false / null, at most 64 levels deep, nothing after the
 * value but white space); only these strings are kept:
 *   titleId                                  the title's id (the log, the Information sheet)
 *   contentVersion                           the title's version (the Information sheet)
 *   contentId                                the content id (shell/ariel_report.c's report.txt; a
 *                                            key of the titles' param.json, sdk/PROPOSAL-game-library.md)
 *   localizedParameters.defaultLanguage      e.g. "en-US"
 *   localizedParameters.<language>.titleName one per language, up to PARAM_MAX_LANGS
 * The name chosen: the default language's, else en-US's, else none (the caller uses the folder's
 * name). Strings come out as UTF-8 (\uXXXX escapes and surrogate pairs encoded); the launcher's
 * atlas is Latin-1, so a letter beyond U+00FF draws as '?' there.
 */
#ifndef ARIEL_LAUNCHER_PARAM_H
#define ARIEL_LAUNCHER_PARAM_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PARAM_MAX_LANGS 32
#define PARAM_STR       128
#define PARAM_MAX_DEPTH 64

struct param_info {
	char title_id[PARAM_STR];
	char version[PARAM_STR];
	char content_id[PARAM_STR];
	char default_lang[PARAM_STR];
	unsigned nlangs;
	char lang[PARAM_MAX_LANGS][16];
	char name[PARAM_MAX_LANGS][PARAM_STR];
};

struct param_ctx {
	const char *p, *end, *base;
	struct param_info *out;
	char *err;
	size_t errsz;
	const char *path[3];            /* the keys of the enclosing objects, up to depth 3 */
	char keybuf[3][PARAM_STR];
};

static inline int param_fail(struct param_ctx *c, const char *fmt, ...)
{
	char m[160];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(m, sizeof m, fmt, ap);
	va_end(ap);
	snprintf(c->err, c->errsz, "%s at byte %td", m, c->p - c->base);
	return -1;
}

static inline void param_ws(struct param_ctx *c)
{
	while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r'))
		c->p++;
}

static inline int param_hex4(struct param_ctx *c, unsigned *v)
{
	*v = 0;
	for (int i = 0; i < 4; i++) {
		if (c->p >= c->end)
			return -1;
		const char h = *c->p++;
		*v = *v << 4 | (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10
		                         : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 99);
		if (*v & ~0xffffu || (h < '0' || (h > '9' && h < 'A') || (h > 'F' && h < 'a') || h > 'f'))
			return -1;
	}
	return 0;
}

/* A string at c->p (the opening quote); its UTF-8 into out (cut at outsz - 1, always ended). */
static inline int param_string(struct param_ctx *c, char *out, size_t outsz)
{
	size_t n = 0;
#define PUT(b) do { if (out && n + 1 < outsz) out[n++] = (char)(b); } while (0)
	if (c->p >= c->end || *c->p != '"')
		return param_fail(c, "a string expected");
	c->p++;
	for (;;) {
		if (c->p >= c->end)
			return param_fail(c, "unterminated string");
		const unsigned char ch = (unsigned char)*c->p++;
		if (ch == '"')
			break;
		if (ch < 0x20)
			return param_fail(c, "control character 0x%02x in a string", ch);
		if (ch != '\\') {
			PUT(ch);
			continue;
		}
		if (c->p >= c->end)
			return param_fail(c, "unterminated escape");
		const char e = *c->p++;
		unsigned cp;
		switch (e) {
		case '"': PUT('"'); continue;
		case '\\': PUT('\\'); continue;
		case '/': PUT('/'); continue;
		case 'b': PUT('\b'); continue;
		case 'f': PUT('\f'); continue;
		case 'n': PUT('\n'); continue;
		case 'r': PUT('\r'); continue;
		case 't': PUT('\t'); continue;
		case 'u':
			if (param_hex4(c, &cp))
				return param_fail(c, "bad \\u escape");
			if (cp >= 0xd800 && cp < 0xdc00) {     /* a high surrogate: its low half must follow */
				unsigned lo;
				if (c->end - c->p < 6 || c->p[0] != '\\' || c->p[1] != 'u')
					return param_fail(c, "a lone high surrogate");
				c->p += 2;
				if (param_hex4(c, &lo) || lo < 0xdc00 || lo > 0xdfff)
					return param_fail(c, "a high surrogate without its low half");
				cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
			} else if (cp >= 0xdc00 && cp < 0xe000) {
				return param_fail(c, "a lone low surrogate");
			}
			if (cp < 0x80) {
				PUT(cp);
			} else if (cp < 0x800) {
				PUT(0xc0 | cp >> 6); PUT(0x80 | (cp & 0x3f));
			} else if (cp < 0x10000) {
				PUT(0xe0 | cp >> 12); PUT(0x80 | (cp >> 6 & 0x3f)); PUT(0x80 | (cp & 0x3f));
			} else {
				PUT(0xf0 | cp >> 18); PUT(0x80 | (cp >> 12 & 0x3f)); PUT(0x80 | (cp >> 6 & 0x3f));
				PUT(0x80 | (cp & 0x3f));
			}
			continue;
		default:
			return param_fail(c, "bad escape \\%c", e);
		}
	}
#undef PUT
	if (out)
		out[n] = 0;
	return 0;
}

static inline int param_number(struct param_ctx *c)
{
	const char *s = c->p;
	if (c->p < c->end && *c->p == '-')
		c->p++;
	if (c->p < c->end && *c->p == '0')
		c->p++;
	else if (c->p < c->end && *c->p >= '1' && *c->p <= '9')
		while (c->p < c->end && *c->p >= '0' && *c->p <= '9')
			c->p++;
	else
		return param_fail(c, "bad number");
	if (c->p < c->end && *c->p == '.') {
		c->p++;
		if (c->p >= c->end || *c->p < '0' || *c->p > '9')
			return param_fail(c, "bad fraction");
		while (c->p < c->end && *c->p >= '0' && *c->p <= '9')
			c->p++;
	}
	if (c->p < c->end && (*c->p == 'e' || *c->p == 'E')) {
		c->p++;
		if (c->p < c->end && (*c->p == '+' || *c->p == '-'))
			c->p++;
		if (c->p >= c->end || *c->p < '0' || *c->p > '9')
			return param_fail(c, "bad exponent");
		while (c->p < c->end && *c->p >= '0' && *c->p <= '9')
			c->p++;
	}
	return c->p > s ? 0 : -1;
}

/* A string value at depth with the enclosing keys path[0..depth-1]: kept if it is one we want. */
static inline void param_keep(struct param_ctx *c, unsigned depth, const char *v)
{
	struct param_info *o = c->out;
	if (depth == 1 && !strcmp(c->path[0], "titleId"))
		snprintf(o->title_id, sizeof o->title_id, "%s", v);
	else if (depth == 1 && !strcmp(c->path[0], "contentVersion"))
		snprintf(o->version, sizeof o->version, "%s", v);
	else if (depth == 1 && !strcmp(c->path[0], "contentId"))
		snprintf(o->content_id, sizeof o->content_id, "%s", v);
	else if (depth == 2 && !strcmp(c->path[0], "localizedParameters") && !strcmp(c->path[1], "defaultLanguage"))
		snprintf(o->default_lang, sizeof o->default_lang, "%s", v);
	else if (depth == 3 && !strcmp(c->path[0], "localizedParameters") && !strcmp(c->path[2], "titleName") &&
	         o->nlangs < PARAM_MAX_LANGS) {
		snprintf(o->lang[o->nlangs], sizeof o->lang[0], "%s", c->path[1]);
		snprintf(o->name[o->nlangs], sizeof o->name[0], "%s", v);
		o->nlangs++;
	}
}

/* depth: the number of object keys above this value (arrays reset it: nothing wanted is in one). */
static inline int param_value(struct param_ctx *c, unsigned depth, unsigned nest, bool in_array)
{
	if (nest > PARAM_MAX_DEPTH)
		return param_fail(c, "nested deeper than %u", PARAM_MAX_DEPTH);
	param_ws(c);
	if (c->p >= c->end)
		return param_fail(c, "a value expected");
	const char ch = *c->p;
	if (ch == '{' || ch == '[') {
		const bool obj = ch == '{';
		c->p++;
		param_ws(c);
		if (c->p < c->end && *c->p == (obj ? '}' : ']')) {
			c->p++;
			return 0;
		}
		for (;;) {
			unsigned d = in_array || !obj ? 0 : depth;
			if (obj) {
				param_ws(c);
				char key[PARAM_STR];
				if (param_string(c, key, sizeof key))
					return -1;
				if (!in_array && depth < 3) {
					snprintf(c->keybuf[depth], sizeof c->keybuf[0], "%s", key);
					c->path[depth] = c->keybuf[depth];
					d = depth + 1;
				} else {
					d = 99;         /* deeper than anything kept */
				}
				param_ws(c);
				if (c->p >= c->end || *c->p != ':')
					return param_fail(c, "':' expected");
				c->p++;
			}
			if (param_value(c, d, nest + 1, in_array || !obj))
				return -1;
			param_ws(c);
			if (c->p < c->end && *c->p == ',') {
				c->p++;
				continue;
			}
			if (c->p < c->end && *c->p == (obj ? '}' : ']')) {
				c->p++;
				return 0;
			}
			return param_fail(c, "',' or '%c' expected", obj ? '}' : ']');
		}
	}
	if (ch == '"') {
		char v[PARAM_STR];
		if (param_string(c, v, sizeof v))
			return -1;
		if (!in_array && depth >= 1 && depth <= 3)
			param_keep(c, depth, v);
		return 0;
	}
	if (ch == '-' || (ch >= '0' && ch <= '9'))
		return param_number(c);
	static const char *const lit[3] = { "true", "false", "null" };
	for (unsigned i = 0; i < 3; i++) {
		const size_t n = strlen(lit[i]);
		if ((size_t)(c->end - c->p) >= n && !memcmp(c->p, lit[i], n)) {
			c->p += n;
			return 0;
		}
	}
	return param_fail(c, "unexpected '%c'", ch);
}

/* 0, or -1 with a reason in err. A UTF-8 byte order mark at the start is skipped. */
static inline int param_parse(const char *json, size_t len, struct param_info *out, char *err, size_t errsz)
{
	memset(out, 0, sizeof(*out));
	struct param_ctx c = { .p = json, .end = json + len, .base = json, .out = out, .err = err, .errsz = errsz };
	if (len >= 3 && !memcmp(json, "\xef\xbb\xbf", 3))
		c.p += 3;
	const char *start = c.p;
	param_ws(&c);
	if (c.p >= c.end || *c.p != '{') {
		snprintf(err, errsz, "not a JSON object");
		return -1;
	}
	if (param_value(&c, 0, 0, false))
		return -1;
	param_ws(&c);
	if (c.p != c.end) {
		snprintf(err, errsz, "bytes after the object at byte %td", c.p - start);
		return -1;
	}
	return 0;
}

/* The name to show: the default language's, else en-US's; NULL when neither has one. */
static inline const char *param_name(const struct param_info *pi)
{
	for (unsigned pass = 0; pass < 2; pass++) {
		const char *want = pass ? "en-US" : pi->default_lang;
		for (unsigned i = 0; i < pi->nlangs; i++)
			if (want[0] && !strcmp(pi->lang[i], want) && pi->name[i][0])
				return pi->name[i];
	}
	return NULL;
}

#endif /* ARIEL_LAUNCHER_PARAM_H */
