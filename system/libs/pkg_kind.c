/* SPDX-License-Identifier: MIT */
/* Project Ariel - a package's kind (pkg_kind.h). pkg_open has checked the header, and that each row lies in the container. */
#include "pkg_kind.h"

#include <stdlib.h>
#include <string.h>

#define ID_PARAM_SFO 0x1000u
#define PATCH_FLAGS  0x40100000u        /* container + 0x78: first patch, subsequent patch */

static uint32_t le32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint32_t be32(const uint8_t *p) { return __builtin_bswap32(le32(p)); }
static uint16_t le16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static bool no(struct pkg_err *e, enum pkg_why why, uint64_t at)
{
	*e = (struct pkg_err){ .why = why, .at = at };
	return false;
}
static bool get(const struct pkg_src *s, uint64_t at, void *buf, size_t n, struct pkg_err *e)
{
	if (at > s->size || n > s->size - at)
		return no(e, PKG_CUT, at);
	const int r = s->read(s->ctx, at, buf, n);
	if (!r)
		return true;
	no(e, PKG_IO, at);
	e->sys = r;
	return false;
}

const char *pkg_kind_name(enum pkg_kind k)
{
	return k == PKG_KIND_BASE ? "base" : k == PKG_KIND_UPDATE ? "update" : k == PKG_KIND_ADDON ? "add-on" : "unknown";
}

struct sfo { const uint8_t *b; uint32_t n; };

/* the rows' own bounds, all of them, before a value is used */
static bool sfo_valid(const struct sfo *s)
{
	if (s->n < 20 || memcmp(s->b, "\0PSF", 4))
		return false;
	const uint64_t keys = le32(s->b + 8), values = le32(s->b + 12), count = le32(s->b + 16);
	if (20 + 16 * count > s->n)
		return false;
	for (uint64_t i = 0; i < count; i++) {
		const uint8_t *const r = s->b + 20 + 16 * i;
		const uint64_t key = keys + le16(r), value = values + le32(r + 12), used = le32(r + 4);
		if (key >= s->n || !memchr(s->b + key, 0, s->n - key) || value + used > s->n || (le16(r + 2) == 0x0404 && used != 4))
			return false;
	}
	return true;
}
/* a text's bytes, its zeros at the end left out; NULL: no such text */
static const char *sfo_text(const struct sfo *s, const char *name, uint32_t *n)
{
	for (uint32_t i = 0; i < le32(s->b + 16); i++) {
		const uint8_t *const r = s->b + 20 + 16 * i;
		if (strcmp((const char *)s->b + le32(s->b + 8) + le16(r), name) || le16(r + 2) == 0x0404)
			continue;
		const char *const t = (const char *)s->b + le32(s->b + 12) + le32(r + 12);
		for (*n = le32(r + 4); *n && !t[*n - 1]; --*n)
			;
		return t;
	}
	return NULL;
}
static bool sfo_is(const struct sfo *s, const char *name, const char *want)
{
	uint32_t n;
	const char *const t = sfo_text(s, name, &n);
	return t && n == strlen(want) && !memcmp(t, want, n);
}

static char *put(char *to, const char *text)
{
	const size_t n = strlen(text);
	memcpy(to, text, n + 1);
	return to + n;
}
/* the text as a JSON string's inside: at most 512 bytes of it, 6 for each at most */
static char *put_text(char *to, const struct sfo *s, const char *name)
{
	static const char hex[] = "0123456789abcdef";
	uint32_t n = 0;
	const char *const t = sfo_text(s, name, &n);
	for (n = n > 512 ? 512 : n; n == 512 && ((uint8_t)t[n - 1] & 0xC0) == 0x80; n--)      /* no character cut in its middle */
		;
	if (n && (uint8_t)t[n - 1] >= 0xC0)
		n--;
	for (uint32_t i = 0; i < n; i++) {
		const uint8_t c = (uint8_t)t[i];
		if (c < 0x20 || c == '"' || c == '\\')
			to = put(to, "\\u00"), *to++ = hex[c >> 4], *to++ = hex[c & 15];
		else
			*to++ = (char)c;
	}
	*to = 0;
	return to;
}
static char *json_of(const struct sfo *s)
{
	uint32_t n;
	char *const b = malloc(3 * 512 * 6 + 256), *p = b;
	if (!b)
		return NULL;
	p = put_text(put(p, "{\"titleId\":\""), s, "TITLE_ID");
	p = put_text(put(p, "\",\"contentVersion\":\""), s, sfo_text(s, "APP_VER", &n) && n ? "APP_VER" : "VERSION");
	p = put_text(put(p, "\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\""), s, "TITLE");
	put(p, "\"}}}\n");
	return b;
}

static bool kind_ps4(const struct pkg_image *im, enum pkg_kind *k, char **json, struct pkg_err *e)
{
	uint8_t h[0x20], r[32];
	if (!get(&im->src, 0, h, sizeof h, e))
		return false;
	if (be32(h + 0x10) > 0xFFFF)            /* pkg_open lets no more pass: the count's second copy is 16 bits */
		return no(e, PKG_CONTAINER, 0x10);
	for (uint32_t i = 0; i < be32(h + 0x10); i++) {
		if (!get(&im->src, be32(h + 0x18) + (uint64_t)i * 32, r, sizeof r, e))
			return false;
		if (be32(r) != ID_PARAM_SFO)
			continue;
		const uint32_t size = be32(r + 0x14);
		if (be32(r + 8) >> 31 || size > PKG_PARAM_MAX)
			break;
		uint8_t *const b = malloc(size + 1);
		const struct sfo s = { b, size };
		bool ok = b ? get(&im->src, be32(r + 0x10), b, size, e) : no(e, PKG_MEMORY, 0);
		if (ok && !sfo_valid(&s))
			ok = no(e, PKG_CONTAINER, ID_PARAM_SFO);
		if (ok) {
			*k = sfo_is(&s, "CATEGORY", "gd") ? PKG_KIND_BASE : sfo_is(&s, "CATEGORY", "gp") ? PKG_KIND_UPDATE :
			     sfo_is(&s, "CATEGORY", "ac") ? PKG_KIND_ADDON : PKG_KIND_UNKNOWN;
			if (json && !(*json = json_of(&s)))
				ok = no(e, PKG_MEMORY, 0);
		}
		free(b);
		return ok;
	}
	return no(e, PKG_CONTAINER, ID_PARAM_SFO);
}

bool pkg_kind_read(const struct pkg_image *im, enum pkg_kind *k, char **json, struct pkg_err *e)
{
	uint8_t h[8];
	uint64_t at;
	no(e, PKG_OK, 0);
	*k = PKG_KIND_UNKNOWN;
	if (json)
		*json = NULL;
	if (!im->ps5)
		return kind_ps4(im, k, json, e);
	if (!get(&im->src, 0x58, &at, 8, e))
		return false;
	if (at > im->src.size || !get(&im->src, at + 0x74, h, 8, e))
		return at > im->src.size ? no(e, PKG_CUT, at) : false;
	const uint32_t type = be32(h);
	*k = type == 0x20 ? be32(h + 4) & PATCH_FLAGS ? PKG_KIND_UPDATE : PKG_KIND_BASE : type == 0x21 || type == 0x22 ? PKG_KIND_ADDON : PKG_KIND_UNKNOWN;
	return true;
}
