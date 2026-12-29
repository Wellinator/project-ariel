/* SPDX-License-Identifier: MIT */
/* Project Ariel - the files in a package's container (pkg_entries.h). pkg_open has checked the header and that every row
 * lies inside the container; each place is checked again here against the file, so this stands alone. */
#include "pkg_entries.h"

#include <openssl/evp.h>
#include <stdlib.h>
#include <string.h>

#define ID_DIGESTS 0x1u
#define ID_NAMES   0x200u
#define PIECE      0x10000u

static uint32_t be32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return __builtin_bswap32(v); }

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

/* a path inside sce_sys: no part empty, "." or "..", no byte a terminal could act on */
static bool valid(const char *name, size_t len)
{
	for (size_t from = 0, i = 0; i <= len; i++) {
		if (i < len && name[i] != '/') {
			if ((uint8_t)name[i] < 0x20 || name[i] == 0x7F || name[i] == '\\')
				return false;
			continue;
		}
		const size_t part = i - from;
		if (!part || (name[from] == '.' && (part == 1 || (part == 2 && name[from + 1] == '.'))))
			return false;
		from = i + 1;
	}
	return true;
}

static bool matches(const struct pkg_image *im, const struct pkg_entry *t, const uint8_t want[32], uint8_t *b, struct pkg_err *e)
{
	EVP_MD_CTX *const cx = EVP_MD_CTX_new();
	uint8_t d[32];
	bool ok = cx && EVP_DigestInit_ex(cx, im->ps5 ? EVP_sha3_256() : EVP_sha256(), NULL) == 1;
	no(e, PKG_CRYPTO, 0);
	for (uint32_t at = 0; ok && at < t->size; at += PIECE) {
		const uint32_t part = t->size - at < PIECE ? t->size - at : PIECE;
		ok = get(&im->src, t->at + at, b, part, e) && EVP_DigestUpdate(cx, b, part) == 1;
	}
	ok = ok && EVP_DigestFinal_ex(cx, d, NULL) == 1;
	EVP_MD_CTX_free(cx);
	return ok && (!memcmp(d, want, 32) || no(e, PKG_CONTAINER, 0));
}

bool pkg_entries_read(const struct pkg_image *im, struct pkg_entry *list, uint32_t *n, struct pkg_err *e)
{
	uint8_t h[0x20], *rows = NULL, *digests = NULL, *b = malloc(PIECE);
	char *names = NULL;
	uint64_t base = 0, all = 0;
	uint32_t names_size = 0;
	bool ok = false;
	*n = 0;
	if (im->ps5) {
		if (!get(&im->src, 0x58, &base, 8, e))
			goto out;
	}
	if (!get(&im->src, base, h, sizeof h, e))
		goto out;
	const uint32_t count = be32(h + 0x10);
	if (count > PKG_ENTRIES_ROWS) {
		no(e, PKG_CONTAINER, 0x10);
		goto out;
	}
	if (!b || !(rows = malloc(count * 32u + 1))) {
		no(e, PKG_MEMORY, 0);
		goto out;
	}
	if (!get(&im->src, base + be32(h + 0x18), rows, count * 32u, e))
		goto out;
	for (uint32_t i = 0; i < count; i++) {
		const uint8_t *const r = rows + 32 * i;
		const uint32_t id = be32(r), size = be32(r + 0x14);
		if (id != ID_DIGESTS && id != ID_NAMES)
			continue;
		uint8_t *const p = malloc(size <= PKG_ENTRIES_ROWS * 256 ? size + 1 : 1);
		if ((id == ID_DIGESTS ? size != count * 32u || digests : size > PKG_ENTRIES_ROWS * 256 || names) || be32(r + 8) >> 31) {
			free(p);
			no(e, PKG_CONTAINER, id);
			goto out;
		}
		if (id == ID_DIGESTS)
			digests = p;
		else
			names = (char *)p, names_size = size;
		if (!p) {
			no(e, PKG_MEMORY, 0);
			goto out;
		}
		if (!get(&im->src, base + be32(r + 0x10), p, size, e))
			goto out;
		p[size] = 0;
	}
	for (uint32_t i = 0; i < count && *n < PKG_ENTRIES_MAX; i++) {
		const uint8_t *const r = rows + 32 * i;
		const uint32_t id = be32(r), name = be32(r + 4);
		const char *s = names && name && name < names_size ? names + name : "";
		if (!*s && !names)
			s = id == 0x2000 ? "param.json" : id == 0x1200 ? "icon0.png" : "";
		const size_t len = strlen(s);
		if (be32(r + 8) >> 31 || !len || len > PKG_NAME_MAX || !valid(s, len))
			continue;
		struct pkg_entry *const t = &list[*n];
		*t = (struct pkg_entry){ .at = base + be32(r + 0x10), .size = be32(r + 0x14) };
		memcpy(t->name, s, len + 1);
		if (t->size > PKG_ENTRY_LARGEST || (all += t->size) > PKG_ENTRIES_BYTES) {
			no(e, PKG_CONTAINER, id);
			goto out;
		}
		if (t->at > im->src.size || t->size > im->src.size - t->at) {
			no(e, PKG_CUT, t->at);
			goto out;
		}
		if (digests && !matches(im, t, digests + 32 * i, b, e)) {
			if (e->why == PKG_CONTAINER)
				e->at = id;
			goto out;
		}
		++*n;
	}
	no(e, PKG_OK, 0);
	ok = true;
out:
	free(rows), free(digests), free(names), free(b);
	return ok;
}
