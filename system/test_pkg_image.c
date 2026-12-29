/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the outer image of a community package (libs/pkg_image.h), on packages this test builds.
 *
 * The writer below is a second reading of research/pkg-image-format.md (sections 4 to 9): it makes PS4 and PS5
 * packages, encrypted and in clear, their digests included. A package is never whole anywhere: its metadata blocks
 * are in memory, its data blocks are made from their number and encrypted when they are read, so a file that needs
 * double indirect blocks costs no disk. Writer and reader share the document, so this test cannot see a mistake of
 * the document itself; two public packages were opened by hand for that (tools/pkg/README.md).
 *
 * 1. good:    every kind opens, lists, reads (whole, any range) and verifies; the double indirect case too.
 * 2. control: each row of the document's "Controls" table (section 9) fails, with its own reason.
 * 3. hostile: damaged packages whose digests are right, so that only the check under test can refuse them; each is
 *             the package that opens in 1, with one thing changed.
 * 4. noise:   seeded random damage (a crash or a sanitizer report is the failure).
 * 5. program: ./pkg_outer on files, its exit codes and its silence about names.
 *
 *   test_pkg_image [--write DIR]     --write: only write the program's sample files into DIR
 */
#define _GNU_SOURCE
#include "libs/pkg_image.h"

#include <errno.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define B PKG_BLOCK
#define PB 1820u                     /* pointers in an indirect block */
#define ZEROS "00000000000000000000000000000000"
#define OTHER "Ariel-test-passcode-0123456789AB"
#define ID "XX0000-ARIEL0001_00-SECRETCONTENTID0"

static int fails, checks;
#define expect(group, ok, ...) do { checks++; if (!(ok)) { fails++; printf("[bad] %s: ", group); printf(__VA_ARGS__); puts(""); } } while (0)

/* ---- the writer ---- */

enum kind { ENCRYPTED, MARKER, CLEAR };      /* CLEAR: the mode without bit 4 */
enum hurt {   /* what is changed before the digests above it are made */
	H_NONE, H_INODE_PAST, H_ROOT_COUNT, H_ROW_PAST, H_ROW_SIZE, H_ROW_LEN, H_ROW_TYPE, H_ROW_TAIL, H_NAME_SLASH,
	H_NAME_NUL, H_NAME_DOTS, H_NAME_EMPTY, H_NAME_LONG, H_TWICE, H_LOOP, H_KIND, H_MODE, H_BLOCK_PAST, H_BLOCK_SUPER,
	H_IND_PAST, H_L2_PAST, H_SIZE_MAX, H_SIZE_OVER, H_BLOCKS_MAX, H_DEEP, H_RUN, H_NO_DATA, H_COUNT_0,
	H_COUNT_MAX, H_TABLE_PAST, H_TABLE_2, H_SUPER_ROOT, H_BLOCK_SIZE, H_MODE_64, H_VERSION, H_PFS_MAGIC, H_ENTRY_40A,
	H_40A_SHORT, H_40A_GONE, H_FOLDER_LONG, H_CLAIM, H_SAME_BLOCK, H_OTHER_TWEAK, H_KEYS_SHORT, H_KEYS_GONE, H_KEYS_FLAG, H_KEYS_TWICE, H_KEYS_ID, H_NOISE,
	H_OK_FULL, H_OK_FULL8, H_OK_TWO      /* unusual and right: these must open */
};
struct w {
	bool ps5, new_crypt;
	enum kind kind;
	enum hurt hurt;
	const char *pass;
	uint32_t ndata, tail;        /* pfs_image.dat: its blocks, the bytes used of the last */
	uint32_t extra;              /* PS4: blocks after the data, in the counts only, never read */
	unsigned seed;
	/* made by build() */
	uint32_t n, sb, table, root, uroot, path, layout, zero, ind, first, nmeta;
	uint8_t **clear;             /* [n]: a metadata block, NULL for a data block */
	uint8_t sign[32], data_key[16], tweak_key[16];
	uint8_t *head, *post;        /* the file before and after the image */
	uint64_t base, size;
	/* reading */
	uint64_t flip[4];            /* file offsets whose byte is changed; 0 is none */
	uint8_t flip_with[4];
	uint64_t high, reads;        /* the highest offset asked for, the number of reads */
	int fail_at;                 /* the read that fails with EIO */
	uint32_t cached;
	uint8_t cache[B];
};

static void p16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }
static void p32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void p64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static void b32(uint8_t *p, uint32_t v) { p32(p, __builtin_bswap32(v)); }
static void b64(uint8_t *p, uint64_t v) { p64(p, __builtin_bswap64(v)); }

static void H(const struct w *w, const void *p, size_t n, uint8_t *o) { EVP_Digest(p, n, o, NULL, w->ps5 ? EVP_sha3_256() : EVP_sha256(), NULL); }
static void M(const uint8_t *k, const void *p, size_t n, uint8_t *o) { HMAC(EVP_sha256(), k, 32, p, n, o, NULL); }
static void digest(const struct w *w, const void *p, size_t n, uint8_t *o) { w->ps5 ? H(w, p, n, o) : M(w->sign, p, n, o); }

/* the data block k of pfs_image.dat lies at a place that falls as k rises: a reader that assumes a run fails */
static uint32_t data_at(const struct w *w, uint32_t k) { return w->first + w->ndata - 1 - k; }
static void data(const struct w *w, uint32_t k, uint8_t *b)
{
	uint64_t x = 0x9E3779B97F4A7C15ull * (k + 1);
	for (uint32_t i = 0; i < B; i += 8) {
		x ^= x << 13, x ^= x >> 7, x ^= x << 17;
		p64(b + i, x);
	}
}
static void clear_block(const struct w *w, uint32_t n, uint8_t *b)
{
	if (w->clear[n])
		memcpy(b, w->clear[n], B);
	else
		data(w, w->first + w->ndata - 1 - n, b);
}
static void stored_block(const struct w *w, uint32_t n, uint8_t *b)
{
	clear_block(w, n, b);
	if (w->kind != ENCRYPTED || n == w->sb || (n == w->zero && !w->ps5))
		return;
	uint8_t key[32];
	memcpy(key, w->data_key, 16);
	memcpy(key + 16, w->tweak_key, 16);
	EVP_CIPHER_CTX *cx = EVP_CIPHER_CTX_new();
	const uint32_t unit = w->ps5 ? B : 4096;
	for (uint32_t at = 0; at < B; at += unit) {
		uint8_t iv[16] = { 0 };
		int g;
		p64(iv, w->ps5 ? n | (w->clear[n] ? 0x800000000000ull : 0) : (uint64_t)n * 16 + at / unit);
		EVP_EncryptInit_ex(cx, EVP_aes_128_xts(), NULL, key, iv);
		EVP_EncryptUpdate(cx, b + at, &g, b + at, (int)unit);
	}
	EVP_CIPHER_CTX_free(cx);
}

static int w_read(void *ctx, uint64_t at, void *buf, size_t n)
{
	struct w *w = ctx;
	uint8_t *o = buf;
	const uint64_t end = w->base + (uint64_t)w->n * B;
	w->reads++;
	if (at + n > w->high)
		w->high = at + n;
	if (w->fail_at && (uint64_t)w->fail_at == w->reads)
		return EIO;
	if (at > w->size || n > w->size - at) {
		expect("hostile", false, "a read past the end of the file");
		return EIO;
	}
	for (size_t i = 0; i < n;) {
		const uint64_t p = at + i;
		size_t part = n - i;
		if (p < w->base) {
			if (part > w->base - p) part = w->base - p;
			memcpy(o + i, w->head + p, part);
		} else if (p < end) {
			const uint32_t k = (uint32_t)((p - w->base) / B), in = (uint32_t)((p - w->base) % B);
			if (part > B - in) part = B - in;
			if (w->cached != k)
				stored_block(w, k, w->cache), w->cached = k;
			memcpy(o + i, w->cache + in, part);
		} else {
			memcpy(o + i, w->post + (p - end), part);
		}
		i += part;
	}
	for (int f = 0; f < 4; f++)
		if (w->flip[f] && w->flip[f] >= at && w->flip[f] - at < n)
			o[w->flip[f] - at] ^= w->flip_with[f];
	return 0;
}

static uint32_t row(uint8_t *b, uint32_t at, uint32_t inode, uint32_t type, const char *name)
{
	const uint32_t len = (uint32_t)strlen(name), size = (len + 17 + 7) / 8 * 8;
	p32(b + at, inode), p32(b + at + 4, type), p32(b + at + 8, len), p32(b + at + 12, size);
	memcpy(b + at + 16, name, len);
	return at + size;
}
/* rows of 24 to 272 bytes from at to exactly `to` */
static uint32_t fill(uint8_t *b, uint32_t at, uint32_t to)
{
	while (at < to) {
		char name[256];
		const uint32_t left = to - at, take = left > 272 + 23 ? 272 : left > 272 ? left - 24 : left;
		memset(name, 'a', sizeof name), name[take - 17] = 0;
		at = row(b, at, 0, 4, name);
	}
	return at;
}
static void point(const struct w *w, uint8_t *p, uint32_t n)
{
	uint8_t b[B];
	clear_block(w, n, b);
	digest(w, b, B, p);
	p32(p + 32, n);
}
static uint8_t *inode(struct w *w, int i, uint16_t mode, uint64_t size, uint32_t blocks)
{
	uint8_t *o = w->clear[w->table] + i * 0x2C8;
	p16(o, mode), p16(o + 2, 1), p32(o + 4, 0x20010);
	p64(o + 8, size), p64(o + 16, size), p32(o + 0x60, blocks);
	return o;
}
static void noise(struct w *w, uint8_t *b, uint32_t n)
{
	for (int i = 0; i < 3; i++)
		b[rand_r(&w->seed) % n] = (uint8_t)(rand_r(&w->seed) % 3 ? rand_r(&w->seed) : 0xFF);
}

static void entries(struct w *w)
{
	/* the container: the header, the table at 0x2000, entry 0x10 at 0x2100, 0x40A at 0x2A00 */
	const uint32_t size40a = w->hurt == H_40A_SHORT ? 32 * (w->n - 1) : 32 * w->n;
	const uint64_t body_end = w->ps5 ? 0x2A00 + 32ull * w->n : 0x3000;
	uint8_t *const h = w->ps5 ? w->post : w->head, pad[48] = ID, *const t = h + 0x2000, *const k = h + 0x2100;
	uint32_t count = w->ps5 ? 3 : 2;
	memcpy(h, "\x7f" "CNT", 4);
	b32(h + 4, w->ps5 ? 0x20001 : 1);
	b32(h + 0x18, 0x2000), b64(h + 0x20, 0x2000), b64(h + 0x28, body_end - 0x2000);
	memcpy(h + 0x40, ID, 36);
	b64(h + 0x408, w->new_crypt ? 0xA0000000000003CCull : 0x80000000000003CCull);
	b64(h + 0x410, w->base), b64(h + 0x418, (uint64_t)w->n * B), b64(h + 0x430, w->size);
	b32(t, w->hurt == H_KEYS_GONE ? 0x11 : 0x10), b32(t + 8, w->hurt == H_KEYS_FLAG ? 1u << 31 : 0), b32(t + 16, 0x2100), b32(t + 20, w->hurt == H_KEYS_SHORT ? 0xFF : 0x800);
	b32(t + 32, w->hurt == H_KEYS_TWICE ? 0x10 : 0x1000), b32(t + 48, 0x2100), b32(t + 52, 0x800);
	b32(t + 64, w->hurt == H_40A_GONE ? 0x40B : 0x40A), b32(t + 80, 0x2A00), b32(t + 84, size40a);
	b32(h + 0x10, count), h[0x17] = (uint8_t)count;
	/* the keys */
	uint8_t m[96], K[32], ek[32], seed[16], s1[20] = { 1 }, k12[32];
	for (uint32_t i = 0; i < 7; i++) {
		uint8_t n[4];
		b32(n, i);
		H(w, n, 4, m), H(w, pad, 48, m + 32), memcpy(m + 64, w->pass, 32);
		H(w, m, 96, K);
		H(w, K, 32, k + 0x20 + 32 * i);
		for (int j = 0; j < 32; j++)
			k[0x20 + 32 * i + j] ^= K[j];
		if (i == 1)
			memcpy(ek, K, 32);
	}
	H(w, pad, 48, k);
	k[0] ^= w->hurt == H_KEYS_ID;
	for (int i = 0; i < 16; i++)
		seed[i] = (uint8_t)(i * 7 + 1);
	if (w->kind == MARKER)
		memcpy(seed, "PPRPLAIN-NOAUTH!", 16);
	memcpy(w->clear[w->sb] + 0x370, seed, 16);
	if (w->ps5 || w->new_crypt)
		M(ek, seed, 16, ek);
	memcpy(s1 + 4, seed, 16);
	M(ek, s1, 20, k12);
	s1[0] = 2;
	M(ek, s1, 20, w->sign);
	memcpy(w->tweak_key, k12, 16), memcpy(w->data_key, k12 + 16, 16);
}

static void icv(struct w *w)
{
	uint8_t *s = w->clear[w->sb];
	memset(s + 0x380, 0, 32);
	digest(w, s, 0x5A0, s + 0x380);
}
static void digests_40a(struct w *w)      /* PS5: every clear block's SHA3-256, its bytes reversed */
{
	for (uint32_t n = 0; w->ps5 && n < w->n; n++) {
		uint8_t b[B], d[32];
		clear_block(w, n, b);
		H(w, b, B, d);
		for (int i = 0; i < 32; i++)
			w->post[0x2A00 + 32 * n + i] = d[31 - i];
	}
}

static void build(struct w *w)
{
	const uint32_t in1 = w->ndata > 12, over = w->ndata > 12 + PB ? w->ndata - 12 - PB : 0, l2 = (over + PB - 1) / PB;
	const enum hurt x = w->hurt;
	if (!w->pass)
		w->pass = ZEROS;
	if (!w->tail)
		w->tail = 1234;
	w->nmeta = 7 + in1 + (over > 0) + l2;
	w->n = w->nmeta + w->ndata + w->extra;
	/* PS4: the superblock first, the data last. PS5: the data first, the superblock after it */
	w->first = w->ps5 ? 0 : w->nmeta;
	w->sb = w->ps5 ? w->ndata : 0;
	w->table = w->sb + 1, w->root = w->sb + 2, w->path = w->sb + 3, w->zero = w->sb + 4, w->uroot = w->sb + 5;
	w->layout = w->sb + 6, w->ind = w->sb + 7;
	w->clear = calloc(w->n, sizeof *w->clear);
	for (uint32_t i = 0; i < w->nmeta; i++)
		w->clear[w->sb + i] = calloc(1, B);
	w->base = B;
	w->head = calloc(1, B);
	const uint64_t post = w->ps5 ? 0x2A00 + 32ull * w->n + 0x1000 : 0;
	w->post = calloc(1, post + 1);
	w->size = w->base + (uint64_t)w->n * B + post;
	w->cached = UINT32_MAX;
	entries(w);

	/* pfs_image.dat's pointers, from the data up */
	const uint32_t ni = w->ps5 ? 5 : 4;
	uint8_t *const f = inode(w, 3, 0x8000 | 0555, (uint64_t)(w->ndata - 1) * B + w->tail, w->ndata), *const i0 = w->clear[w->table];
	for (uint32_t k = 0; k < w->ndata; k++) {
		uint8_t *p;
		if (k < 12)
			p = f + 0x64 + 36 * k;
		else if (k < 12 + PB)
			p = w->clear[w->ind] + 36 * (k - 12);
		else
			p = w->clear[w->ind + 2 + (k - 12 - PB) / PB] + 36 * ((k - 12 - PB) % PB);
		point(w, p, data_at(w, k));
	}
	if (x == H_IND_PAST)
		p32(w->clear[w->ind] + 32, w->n);
	if (x == H_L2_PAST)
		p32(w->clear[w->ind + 2] + 36 * 5 + 32, 0xFFFFFFF0);
	if (in1)
		point(w, f + 0x214, w->ind);
	for (uint32_t i = 0; i < l2; i++)
		point(w, w->clear[w->ind + 1] + 36 * i, w->ind + 2 + i);
	if (l2)
		point(w, f + 0x214 + 36, w->ind + 1);

	/* the folders */
	uint8_t *const r = w->clear[w->root], *const u = w->clear[w->uroot];
	const uint32_t second = w->ps5 ? w->zero : w->layout;       /* a block nothing else uses */
	uint32_t at = row(r, 0, 0, 4, ".");
	at = row(r, at, 0, 5, "..");
	at = row(r, at, 1, 2, w->ps5 ? "inode_flat_path_table" : "flat_path_table");
	row(r, at, 2, 3, x == H_NO_DATA ? "other" : "uroot");
	at = row(u, 0, 2, 4, ".");
	at = row(u, at, 0, 5, "..");
	at = row(u, at, 3, 2, "pfs_image.dat");
	if (w->ps5)
		at = row(u, at, 4, 2, "naps_pkg_layout.dat");
	const uint32_t img = 48;      /* the row of pfs_image.dat: after two rows of 24 */
	switch (x) {
	case H_INODE_PAST: p32(u + img, ni); break;
	case H_ROW_PAST:   /* a row that says 72 bytes where 64 are left */
		at = fill(u, at, B - 64);
		p32(u + at + 4, 4), p32(u + at + 8, 48), p32(u + at + 12, 72);
		break;
	case H_OK_FULL: fill(u, at, B); break;
	case H_OK_FULL8: fill(u, at, B - 8); break;
	case H_ROW_SIZE: p32(u + img + 12, 40); break;
	case H_ROW_LEN: p32(u + img + 8, 0xFFFFFFF0), p32(u + img + 12, 8); break;      /* + 17 wraps to 1: a row of 8 */
	case H_ROW_TYPE: p32(u + img + 4, 6); break;
	case H_ROW_TAIL: fill(u, at, B - 8), u[B - 1] = 1; break;
	case H_NAME_SLASH: u[img + 16 + 3] = '/'; break;
	case H_NAME_NUL: u[img + 16 + 3] = 0; break;
	case H_NAME_DOTS: row(u, img, 3, 2, ".."); break;
	case H_NAME_EMPTY: row(u, img, 3, 2, ""); break;
	case H_NAME_LONG: p32(u + img + 8, 256), p32(u + img + 12, 280), memset(u + img + 16, 'n', 256); break;
	case H_TWICE: row(u, at, 3, 2, "again"); break;
	case H_LOOP: row(u, at, 0, 3, "up"); break;
	case H_KIND: p32(u + img + 4, 3); break;
	case H_OK_TWO:    /* pfs_image.dat's row in the folder's second block; the first ends at a row of size 0 */
		memcpy(w->clear[second], u + img, at - img), memset(u + img, 0, at - img);
		break;
	case H_NOISE: noise(w, w->seed & 1 ? u : r, 160); break;
	default: break;
	}

	/* the inodes */
	point(w, inode(w, 0, 0x4000 | 0555, B, 1) + 0x64, w->root);
	point(w, inode(w, 1, 0x8000 | 0555, 8, 1) + 0x64, w->path);
	point(w, inode(w, 2, 0x4000 | 0555, B, 1) + 0x64, w->uroot);
	if (w->ps5)
		point(w, inode(w, 4, 0x8000 | 0555, 1120, 1) + 0x64, w->layout);
	switch (x) {
	case H_OK_TWO: point(w, inode(w, 2, 0x4000 | 0555, 2 * B, 2) + 0x64 + 36, second); break;
	case H_FOLDER_LONG: p32(i0 + 2 * 0x2C8 + 0x60, 17); break;
	case H_CLAIM: p32(i0 + 0x2C8 + 0x60, w->n - 5); break;
	case H_SAME_BLOCK: p32(f + 0x64 + 36 + 32, data_at(w, 0)); break;      /* block 0 again, with block 1's digest */
	case H_OTHER_TWEAK: memcpy(i0 + 0x2C8 + 0x64, f + 0x64, 36); break;    /* the path table names a block of the data */
	case H_DEEP: p32(f + 0x60, 12 + PB + PB * PB + 1); break;
	case H_MODE: p16(i0 + 2 * 0x2C8, 0xA000); break;
	case H_BLOCK_PAST: p32(i0 + 2 * 0x2C8 + 0x64 + 32, w->n); break;
	case H_BLOCK_SUPER: p32(i0 + 2 * 0x2C8 + 0x64 + 32, w->sb); break;
	case H_SIZE_MAX: p64(f + 8, UINT64_MAX); break;
	case H_SIZE_OVER: p64(f + 8, (uint64_t)w->ndata * B + 1); break;
	case H_BLOCKS_MAX: p32(f + 0x60, UINT32_MAX); break;
	case H_RUN: p32(f + 0x64 + 36 + 32, UINT32_MAX); break;
	case H_NOISE: noise(w, i0, ni * 0x2C8); break;
	default: break;
	}

	/* the superblock */
	uint8_t *const s = w->clear[w->sb];
	p64(s, x == H_VERSION ? 3 : w->ps5 ? 2 : 1), p64(s + 8, x == H_PFS_MAGIC ? 1 : 0x01332A0B);
	p16(s + 0x1C, (w->kind == CLEAR ? 9 : 0xD) | (x == H_MODE_64 ? 2 : 0)), p32(s + 0x20, x == H_BLOCK_SIZE ? 0x8000 : B);
	p64(s + 0x30, x == H_COUNT_0 ? 0 : x == H_COUNT_MAX ? UINT64_MAX : x == H_ROOT_COUNT ? 93 : ni);
	p64(s + 0x38, w->n), p64(s + 0x40, x == H_TABLE_2 ? 2 : 1), p64(s + 0x48, x == H_SUPER_ROOT);
	digest(w, i0, B, s + 0xB8);
	p64(s + 0xD8, x == H_TABLE_PAST ? 0x100000000ull + w->table : w->table);
	icv(w);

	if (w->ps5) {
		memcpy(w->head, "\x7f" "FIH", 4);
		p64(w->head + 0x10, B), p64(w->head + 0x18, (uint64_t)w->n * B), p64(w->head + 0x20, B + (uint64_t)w->sb * B);
		p64(w->head + 0x58, B + (uint64_t)w->n * B);
		digests_40a(w);
		if (x == H_ENTRY_40A)
			w->post[0x2A00 + 32 * w->root + 9] ^= 1;
	}
}
static void unbuild(struct w *w)
{
	for (uint32_t i = 0; i < w->nmeta; i++)
		free(w->clear[w->sb + i]);
	free(w->clear), free(w->head), free(w->post);
}

/* ---- the checks ---- */

static const char *label(const struct w *w)
{
	static char t[96];
	snprintf(t, sizeof t, "%s %s%s, %u data blocks", w->ps5 ? "PS5" : "PS4", w->kind == ENCRYPTED ? "encrypted" : w->kind == MARKER ? "marker" : "clear",
		 w->new_crypt ? " new crypt" : "", w->ndata);
	return t;
}
static struct pkg_image *open_w(struct w *w, const char *pass, struct pkg_err *e)
{
	const struct pkg_src s = { w_read, w, w->size };
	w->high = w->reads = 0;
	return pkg_open(&s, pass, e);
}
/* the open must end with this reason */
static void refuses(const char *group, struct w *w, const char *pass, enum pkg_why want, const char *what)
{
	struct pkg_err e;
	struct pkg_image *im = open_w(w, pass, &e);
	expect(group, !im && e.why == want, "%s, %s: %s, not %s", label(w), what, im ? "opened" : pkg_why_code(e.why), pkg_why_code(want));
	pkg_close(im);
}
static bool same(const struct w *w, uint64_t off, const uint8_t *b, size_t n)
{
	static uint8_t d[B];
	static uint32_t have = UINT32_MAX;       /* data() depends on k alone */
	for (size_t i = 0; i < n;) {
		const uint32_t k = (uint32_t)((off + i) / B), in = (uint32_t)((off + i) % B);
		const size_t part = n - i < B - in ? n - i : B - in;
		if (have != k)
			data(w, k, d), have = k;
		if (memcmp(b + i, d + in, part))
			return false;
		i += part;
	}
	return true;
}

static void good(struct w *w)
{
	struct pkg_err e;
	build(w);
	struct pkg_image *im = open_w(w, w->pass, &e);
	expect("good", im, "%s does not open: %s at %llu", label(w), pkg_why_code(e.why), (unsigned long long)e.at);
	if (!im)
		return;
	expect("good", im->ps5 == w->ps5 && im->encrypted == (w->kind == ENCRYPTED) && im->nblocks == w->n && im->nent == (w->ps5 ? 5 : 4), "%s: its header or its count of names", label(w));
	const struct pkg_ent *const t = &im->ent[im->data];
	const uint64_t size = (uint64_t)(w->ndata - 1) * B + w->tail;
	expect("good", !strcmp(t->name, "pfs_image.dat") && t->size == size && t->inode == 3 && !strcmp(im->ent[t->parent].name, "uroot"), "%s: the row of pfs_image.dat", label(w));

	struct pkg_reader *rd = pkg_reader_new(im);
	static uint8_t b[3 * B + 100];
	uint64_t off = 0;
	int64_t got;
	bool ok = true;
	while ((got = pkg_read(rd, im->data, off, b, 2 * B + 77, &e)) > 0) {
		ok &= same(w, off, b, (size_t)got);
		off += (uint64_t)got;
	}
	expect("good", ok && !got && off == size, "%s: read whole, %llu bytes of %llu, equal %d", label(w), (unsigned long long)off, (unsigned long long)size, ok);
	/* ranges: around each change of pointer level, then any */
	const uint32_t edge[] = { 0, 12, 12 + PB, 12 + 2 * PB, w->ndata - 1 };
	unsigned seed = 7;
	ok = true;
	for (int i = 0; i < 60; i++) {
		const size_t n = (size_t)rand_r(&seed) % sizeof b;
		off = i < 5 ? (uint64_t)edge[i] * B - (edge[i] > 0) * 5 : (((uint64_t)rand_r(&seed) << 16) ^ (uint64_t)rand_r(&seed)) % (size + B);
		const uint64_t want = off >= size ? 0 : size - off < n ? size - off : n;
		got = pkg_read(rd, im->data, off, b, n, &e);
		ok &= got == (int64_t)want && same(w, off, b, (size_t)want);
	}
	expect("good", ok, "%s: ranges", label(w));
	expect("good", !pkg_read(rd, im->data, UINT64_MAX, b, sizeof b, &e) && pkg_read(rd, 0, 0, b, 1, &e) < 0 && pkg_read(rd, im->nent, 0, b, 1, &e) < 0,
	       "%s: an offset past the end gives 0 bytes, a folder and a number past the list an error", label(w));
	uint32_t n;
	const bool v = pkg_verify(im, &n, &e);
	/* PS4: all but the superblock (its own check), the zero block and the block this writer keeps for the PS5's layout file */
	expect("good", v && n == (w->ps5 ? w->n : w->n - 3), "%s: verify: %s, %u of %u", label(w), pkg_why_code(e.why), n, w->n);
	pkg_reader_free(rd);
	pkg_close(im);
}

/* one byte flipped in data block k: that block fails, its neighbours read, verify finds it */
static void flipped_block(struct w *w, uint32_t k)
{
	struct pkg_err e;
	uint8_t b[16];
	uint32_t n;
	w->flip[0] = w->base + (uint64_t)data_at(w, k) * B + 40000, w->flip_with[0] = 0x10;
	struct pkg_image *im = open_w(w, w->pass, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("control", rd, "%s: opens with block %u damaged", label(w), k);
	if (rd) {
		const int64_t r = pkg_read(rd, im->data, (uint64_t)k * B, b, 16, &e);
		expect("control", r == -1 && e.why == PKG_BLOCK_DIGEST && e.at == data_at(w, k), "%s: a byte of block %u: %s at %llu", label(w), k, pkg_why_code(e.why), (unsigned long long)e.at);
		for (uint32_t j = k ? k - 1 : 1; j <= k + 1 && j < w->ndata; j += 2)
			expect("control", pkg_read(rd, im->data, (uint64_t)j * B, b, 16, &e) == 16 && same(w, (uint64_t)j * B, b, 16), "%s: block %u beside the damaged one", label(w), j);
		expect("control", !pkg_verify(im, &n, &e) && e.why == PKG_BLOCK_DIGEST && e.at == data_at(w, k), "%s: verify finds block %u", label(w), k);
	}
	pkg_reader_free(rd);
	pkg_close(im);
	w->flip[0] = 0;
}

static void controls(void)
{
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w w = { .ps5 = ps5, .ndata = 14 };
		char one[] = ZEROS;
		one[31] = '1';
		build(&w);
		refuses("control", &w, one, PKG_PASSCODE, "one passcode character");
		refuses("control", &w, "0000", PKG_PASS_FORM, "a short passcode");
		refuses("control", &w, ZEROS "0", PKG_PASS_FORM, "a long passcode");
		pkg_controls = PKG_C_NO_CHECK1;       /* forced past it: on PS4 the sign key is wrong too, so check 2 sees it first */
		refuses("control", &w, one, ps5 ? PKG_TABLE_DIGEST : PKG_ICV, "one passcode character, check 1 off");
		pkg_controls = PKG_C_NO_CHECK1 | PKG_C_NO_CHECK2;
		refuses("control", &w, one, PKG_TABLE_DIGEST, "one passcode character, checks 1 and 2 off");
		pkg_controls = PKG_C_SWAP_KEYS;
		refuses("control", &w, NULL, PKG_TABLE_DIGEST, "tweak and data keys swapped");
		if (ps5) {
			pkg_controls = PKG_C_NO_BIT47;
			refuses("control", &w, NULL, PKG_TABLE_DIGEST, "bit 47 left out");
		} else {
			pkg_controls = PKG_C_NEW_CRYPT;
			refuses("control", &w, NULL, PKG_ICV, "new crypt with its bit clear");
			pkg_controls = PKG_C_NEW_CRYPT | PKG_C_NO_CHECK2;
			refuses("control", &w, NULL, PKG_TABLE_DIGEST, "new crypt with its bit clear, check 2 off");
		}
		pkg_controls = 0;
		flipped_block(&w, 3);
		flipped_block(&w, 13);
		w.flip[0] = w.base + (uint64_t)w.ind * B + 3, w.flip_with[0] = 1;
		struct pkg_err e;
		uint8_t b[8];
		struct pkg_image *im = open_w(&w, NULL, &e);
		struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
		expect("control", rd && pkg_read(rd, im->data, 11 * B, b, 8, &e) == 8 && pkg_read(rd, im->data, 12 * B, b, 8, &e) < 0 && e.at == w.ind && e.why == PKG_BLOCK_DIGEST,
		       "%s: a byte of the indirect block", label(&w));
		pkg_reader_free(rd), pkg_close(im);
		/* checks 4 and 5 apart: with 4 off a PS5 block still fails, at 5 */
		if (ps5) {
			pkg_controls = PKG_C_NO_CHECK4;
			w.flip[0] = w.base + (uint64_t)w.root * B + 9;
			refuses("control", &w, NULL, PKG_IMAGE_DIGEST, "a byte of a folder, check 4 off");
			pkg_controls = 0;
			w.flip[0] = w.base + (uint64_t)w.zero * B + 9;     /* no inode uses it: only the full check sees it */
			im = open_w(&w, NULL, &e);
			uint32_t n;
			expect("control", im && !pkg_verify(im, &n, &e) && e.why == PKG_IMAGE_DIGEST && e.at == w.zero, "PS5: a byte of a block no inode uses");
			pkg_close(im);
			w.flip[0] = w.base + (uint64_t)w.sb * B + 0x5A0;   /* after what the ICV covers */
			refuses("control", &w, NULL, PKG_IMAGE_DIGEST, "a byte of the superblock's block after the superblock");
		}
		w.flip[0] = w.base + (uint64_t)w.table * B + 77;
		refuses("control", &w, NULL, PKG_TABLE_DIGEST, "a byte of the inode table");
		w.flip[0] = w.base + (uint64_t)w.sb * B + 0x5F;
		refuses("control", &w, NULL, PKG_ICV, "a byte of the superblock");
		w.flip[0] = 5, w.flip_with[0] = 0x80;
		if (ps5) {
			refuses("control", &w, NULL, PKG_STORE, "the store mark");
			/* no key can have been computed: nothing after the first block was read, the content id included */
			expect("control", w.reads == 1 && w.high <= 0x60, "the store mark: %llu reads up to %#llx", (unsigned long long)w.reads, (unsigned long long)w.high);
			w.flip_with[0] = 1;
			refuses("control", &w, NULL, PKG_FIRST_BYTE, "byte 5 with another value");
			w.flip[0] = 1, w.flip_with[0] = 'F' ^ 'L';
			refuses("control", &w, NULL, PKG_DELTA, "the magic of an update of changed blocks");
			w.flip[1] = 5, w.flip_with[1] = 0x80;
			refuses("control", &w, NULL, PKG_STORE, "the same with the store mark");
		}
		unbuild(&w);
	}
	/* a clear PS5 image, one character of its marker changed; then with the digests that cover it made again */
	struct w w = { .ps5 = true, .kind = MARKER, .ndata = 3 };
	build(&w);
	w.flip[0] = w.base + (uint64_t)w.sb * B + 0x374, w.flip_with[0] = 1;
	refuses("control", &w, NULL, PKG_ICV, "one character of the marker");
	w.flip[0] = 0;
	w.clear[w.sb][0x374] ^= 1;
	icv(&w);
	digests_40a(&w);
	w.cached = UINT32_MAX;
	refuses("control", &w, NULL, PKG_TABLE_DIGEST, "one character of the marker, digests made again");
	unbuild(&w);
}

static void hostile(void)
{
	static const struct { enum hurt h; enum pkg_why want; const char *what; int only; } t[] = {   /* only: 1 PS4, 2 PS5 */
		{ H_INODE_PAST, PKG_INODE_NUMBER, "a row's inode is the count", 0 },
		{ H_ROOT_COUNT, PKG_INODE_NUMBER, "more inodes than a block holds", 0 },
		{ H_COUNT_0, PKG_INODE_NUMBER, "no inodes", 0 },
		{ H_COUNT_MAX, PKG_INODE_NUMBER, "2^64 - 1 inodes", 0 },
		{ H_ROW_PAST, PKG_ROW, "a row past the block's end", 0 },
		{ H_ROW_SIZE, PKG_ROW, "a row size that is not its name's", 0 },
		{ H_ROW_LEN, PKG_ROW, "a name length that wraps the row size", 0 },
		{ H_ROW_TYPE, PKG_ROW, "a row type 6", 0 },
		{ H_ROW_TAIL, PKG_ROW, "bytes after the last row that fits", 0 },
		{ H_NAME_SLASH, PKG_ROW_NAME, "a name with /", 0 },
		{ H_NAME_NUL, PKG_ROW_NAME, "a name with a zero byte", 0 },
		{ H_NAME_DOTS, PKG_ROW_NAME, "a file named ..", 0 },
		{ H_NAME_EMPTY, PKG_ROW_NAME, "an empty name", 0 },
		{ H_NAME_LONG, PKG_ROW_NAME, "a name of 256 bytes", 0 },
		{ H_TWICE, PKG_TWICE, "a file named twice", 0 },
		{ H_LOOP, PKG_TWICE, "a folder met twice", 0 },
		{ H_KIND, PKG_INODE_MODE, "a file's inode in a folder's row", 0 },
		{ H_MODE, PKG_INODE_MODE, "an inode that is neither", 0 },
		{ H_BLOCK_PAST, PKG_BLOCK_NUMBER, "a block number past the image", 0 },
		{ H_BLOCK_SUPER, PKG_BLOCK_NUMBER, "the superblock as a folder's block", 0 },
		{ H_SIZE_MAX, PKG_INODE_SIZE_BAD, "a size of 2^64 - 1", 0 },
		{ H_SIZE_OVER, PKG_INODE_SIZE_BAD, "a size one byte over its blocks", 0 },
		{ H_BLOCKS_MAX, PKG_INODE_SIZE_BAD, "2^32 - 1 blocks", 0 },
		{ H_RUN, PKG_NO_DIGEST, "a run of blocks in a signed image", 0 },
		{ H_NO_DATA, PKG_NO_DATA, "no uroot", 0 },
		{ H_TABLE_PAST, PKG_BLOCK_NUMBER, "the inode table's block over 32 bits", 0 },
		{ H_TABLE_2, PKG_FORM, "an inode table of two blocks", 0 },
		{ H_SUPER_ROOT, PKG_FORM, "a super root that is not inode 0", 0 },
		{ H_BLOCK_SIZE, PKG_FORM, "blocks of 32 KiB", 0 },
		{ H_MODE_64, PKG_FORM, "64-bit inodes", 0 },
		{ H_VERSION, PKG_VERSION, "image version 3", 0 },
		{ H_PFS_MAGIC, PKG_NO_SUPER, "no superblock magic", 0 },
		{ H_CLAIM, PKG_INODE_SIZE_BAD, "inodes that claim more blocks than the image has", 0 },
		{ H_KEYS_SHORT, PKG_ENTRY_KEYS, "entry 0x10 too short for its digests", 0 },
		{ H_KEYS_GONE, PKG_ENTRY_KEYS, "no entry 0x10", 0 },
		{ H_KEYS_FLAG, PKG_ENTRY_KEYS, "entry 0x10 marked encrypted", 0 },
		{ H_KEYS_TWICE, PKG_ENTRY_KEYS, "entry 0x10 twice", 0 },
		{ H_KEYS_ID, PKG_ENTRY_KEYS, "entry 0x10 of another content id", 0 },
		{ H_ENTRY_40A, PKG_IMAGE_DIGEST, "one digest of entry 0x40A", 2 },
		{ H_40A_SHORT, PKG_ENTRY_DIGESTS, "entry 0x40A one digest short", 2 },
		{ H_40A_GONE, PKG_ENTRY_DIGESTS, "no entry 0x40A", 2 },
	};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++)
		for (int ps5 = 0; ps5 < 2; ps5++) {
			struct w w = { .ps5 = ps5, .ndata = 14, .hurt = t[i].h };
			if (t[i].only && t[i].only != ps5 + 1)
				continue;
			build(&w);
			refuses("hostile", &w, NULL, t[i].want, t[i].what);
			unbuild(&w);
		}
	static const enum hurt fine[] = { H_OK_FULL, H_OK_FULL8, H_OK_TWO };
	for (int i = 0; i < 6; i++) {
		struct w w = { .ps5 = i & 1, .ndata = 14, .hurt = fine[i / 2] };
		struct pkg_err e;
		build(&w);
		struct pkg_image *im = open_w(&w, NULL, &e);
		expect("hostile", im, "%s, an unusual folder %d: %s", label(&w), i / 2, pkg_why_code(e.why));
		pkg_close(im), unbuild(&w);
	}
	struct w deep = { .ndata = 14, .hurt = H_DEEP, .extra = PB * PB + 2 * PB };
	build(&deep);
	refuses("hostile", &deep, NULL, PKG_DEEP, "more blocks than double indirect reaches");
	unbuild(&deep);
	struct w folder = { .ndata = 14, .hurt = H_FOLDER_LONG, .extra = 40 };     /* so that the claim alone would pass */
	build(&folder);
	refuses("hostile", &folder, NULL, PKG_INODE_SIZE_BAD, "a folder of 17 blocks");
	unbuild(&folder);
	/* the block just read, asked for again with another digest, or as a block of the other kind (PS5: another tweak) */
	for (int i = 0; i < 3; i++) {
		struct w v = { .ps5 = i > 0, .ndata = 14, .hurt = i < 2 ? H_SAME_BLOCK : H_OTHER_TWEAK };
		struct pkg_err x;
		uint8_t c[8];
		build(&v);
		struct pkg_image *vi = open_w(&v, NULL, &x);
		struct pkg_reader *vr = vi ? pkg_reader_new(vi) : NULL;
		expect("hostile", vr && pkg_read(vr, vi->data, 0, c, 8, &x) == 8 && pkg_read(vr, i < 2 ? vi->data : 1, i < 2 ? B : 0, c, 8, &x) < 0 &&
		       x.why == PKG_BLOCK_DIGEST, "%s: the cached block given %s", label(&v), i < 2 ? "for another digest" : "for another tweak");
		pkg_reader_free(vr), pkg_close(vi), unbuild(&v);
	}
	/* a pointer inside an indirect block: seen when it is read */
	struct w w = { .ndata = 14, .hurt = H_IND_PAST };
	struct pkg_err e;
	uint8_t b[8];
	build(&w);
	struct pkg_image *im = open_w(&w, NULL, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("hostile", rd && pkg_read(rd, im->data, 12 * B, b, 8, &e) < 0 && e.why == PKG_BLOCK_NUMBER && e.at == w.n, "an indirect block's pointer past the image");
	pkg_reader_free(rd), pkg_close(im), unbuild(&w);
	/* the source: a cut file, a read that fails at each point */
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w v = { .ps5 = ps5, .ndata = 2 };
		build(&v);
		const uint64_t whole = v.size;
		v.size = whole - 1;
		refuses("hostile", &v, NULL, PKG_CUT, "the last byte missing");
		v.size = 0x5F;
		refuses("hostile", &v, NULL, PKG_MAGIC, "95 bytes");
		v.size = whole;
		im = open_w(&v, NULL, &e);
		const int reads = (int)v.reads;
		expect("hostile", im, "%s: opens before its reads fail", label(&v));
		pkg_close(im);
		for (v.fail_at = 1; v.fail_at <= reads; v.fail_at++)
			refuses("hostile", &v, NULL, PKG_IO, "a read that fails");
		v.fail_at = 0;
		/* the container's own numbers, big-endian: sums that would wrap */
		uint8_t *const h = ps5 ? v.post : v.head;
		static const struct { uint32_t at; int bytes; uint64_t v; enum pkg_why want; const char *what; } c[] = {
			{ 0x18, 4, 0xFFFFFFFF, PKG_CONTAINER, "the entry table at 2^32 - 1" },
			{ 0x18, 4, 0, PKG_CONTAINER, "the entry table before the entries' area" },
			{ 0x10, 4, 0xFFFFFFFF, PKG_CONTAINER, "2^32 - 1 entries" },
			{ 0x20, 8, UINT64_MAX, PKG_CUT, "the entries' area at 2^64 - 1" },
			{ 0x28, 8, UINT64_MAX - 0x1FFF, PKG_CUT, "an entries' area that wraps to 0" },
			{ 0x2014, 4, 0xFFFFFFFF, PKG_CONTAINER, "an entry of 2^32 - 1 bytes" },
			{ 0x410, 8, UINT64_MAX - 0xFFFF, PKG_CUT, "the image at 2^64 - 65536" },
			{ 0x418, 8, UINT64_MAX - 0xFFFF, PKG_CUT, "an image size that wraps" },
			{ 0x430, 8, UINT64_MAX, PKG_CUT, "a package size of 2^64 - 1" },
			{ 0x04, 4, 7, PKG_TYPE, "container type 7" },
		};
		for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
			uint8_t keep[8];
			memcpy(keep, h + c[i].at, 8);
			c[i].bytes == 4 ? b32(h + c[i].at, (uint32_t)c[i].v) : b64(h + c[i].at, c[i].v);
			refuses("hostile", &v, NULL, c[i].want, c[i].what);
			memcpy(h + c[i].at, keep, 8);
		}
		if (ps5) {
			static const struct { uint32_t at; uint64_t v; enum pkg_why want; const char *what; } f[] = {
				{ 0x20, 0, PKG_PLACE, "the superblock before the image" },
				{ 0x20, UINT64_MAX - 0xFFFF, PKG_PLACE, "the superblock at 2^64 - 65536" },
				{ 0x20, B + 1, PKG_PLACE, "the superblock between blocks" },
				{ 0x58, UINT64_MAX - 0xFFF, PKG_CUT, "the container at 2^64 - 4096" },
				{ 0x18, B, PKG_PLACE, "another image size in the first block" },
			};
			for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
				uint8_t keep[8];
				memcpy(keep, v.head + f[i].at, 8);
				p64(v.head + f[i].at, f[i].v);
				refuses("hostile", &v, NULL, f[i].want, f[i].what);
				memcpy(v.head + f[i].at, keep, 8);
			}
		} else {
			b32(v.head + 4, 0x20001);
			refuses("hostile", &v, NULL, PKG_ALONE, "a PS5 container alone");
		}
		unbuild(&v);
	}
}

static void noisy(void)
{
	unsigned seed = 20261229;
	int opened = 0, refused = 0;
	for (int i = 0; i < 600; i++) {
		struct w w = { .ps5 = i & 1, .ndata = 1, .seed = seed + (unsigned)i / 2, .hurt = i % 3 ? H_NOISE : H_NONE };
		struct pkg_err e;
		uint32_t n;
		uint8_t b[32];
		build(&w);
		if (w.hurt == H_NONE)      /* the headers instead: nothing covers them */
			for (int f = 0; f < 3; f++) {
				static const uint32_t span[] = { 0x60, 0x440, 0x60 };
				w.flip[f] = 1 + (unsigned)rand_r(&seed) % (span[f] - 1) + (f == 2 ? 0x2000 : 0) + (f && w.ps5 ? w.base + (uint64_t)w.n * B : 0);
				w.flip_with[f] = (uint8_t)rand_r(&seed);
			}
		struct pkg_image *im = open_w(&w, NULL, &e);
		im ? opened++ : refused++;
		if (im) {
			struct pkg_reader *rd = pkg_reader_new(im);
			for (uint32_t k = 0; k < im->nent; k++)
				(void)pkg_read(rd, k, im->ent[k].size / 2, b, sizeof b, &e);
			(void)pkg_verify(im, &n, &e);
			pkg_reader_free(rd);
		}
		pkg_close(im);
		unbuild(&w);
	}
	expect("noise", opened > 20 && refused > 20, "%d opened, %d refused: the noise reaches one side only", opened, refused);
	printf("[pkg_image] noise: %d opened, %d refused\n", opened, refused);
}

static void save(struct w *w, const char *dir, const char *name)
{
	char p[512];
	static uint8_t b[B];
	snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = fopen(p, "wb");
	for (uint64_t at = 0; f && at < w->size;) {
		const size_t n = w->size - at < B ? (size_t)(w->size - at) : B;
		w_read(w, at, b, n);
		fwrite(b, 1, n, f);
		at += n;
	}
	if (!f || fclose(f))
		expect("program", false, "writing %s", name);
}
static void samples(const char *dir)
{
	struct w a = { .ndata = 3 }, b = { .ps5 = true, .ndata = 3, .pass = OTHER }, c = { .ps5 = true, .kind = MARKER, .ndata = 3 };
	build(&a), build(&b), build(&c);
	save(&a, dir, "ps4.pkg"), save(&b, dir, "ps5.pkg"), save(&c, dir, "clear.pkg");
	c.flip[0] = 5, c.flip_with[0] = 0x80;
	save(&c, dir, "store.pkg");
	c.flip[0] = c.base + (uint64_t)data_at(&c, 1) * B + 1;
	save(&c, dir, "bad-block.pkg");
	unbuild(&a), unbuild(&b), unbuild(&c);
}
static void run(const char *dir, const char *args, int want, const char *text)
{
	char cmd[1024], out[4096];
	snprintf(cmd, sizeof cmd, "cd %s && \"$OLDPWD\"/pkg_outer %s 2>&1", dir, args);
	FILE *f = popen(cmd, "r");
	out[f ? fread(out, 1, sizeof out - 1, f) : 0] = 0;
	const int s = f ? pclose(f) : -1;
	expect("program", WIFEXITED(s) && WEXITSTATUS(s) == want && strstr(out, text), "pkg_outer %s: status %#x, wanted %d and \"%s\":\n%s", args, s, want, text, out);
	expect("program", !strstr(out, "SECRET") && !strstr(out, ".pkg"), "pkg_outer %s names the content id or the file", args);
}
static void program(void)
{
	char dir[] = "/tmp/test-pkg-image-XXXXXX", cmd[128];
	if (!mkdtemp(dir)) {
		expect("program", false, "no folder under /tmp");
		return;
	}
	samples(dir);
	run(dir, "ps4.pkg --verify", 0, "verdict opened");
	run(dir, "ps4.pkg", 0, "pfs_image.dat");
	run(dir, "ps5.pkg", 1, "verdict encrypted-image: passcode");
	run(dir, "ps5.pkg --passcode " OTHER, 0, "naps_pkg_layout.dat");
	run(dir, "clear.pkg --verify", 0, "10 of 10 blocks checked");
	run(dir, "store.pkg", 1, "verdict encrypted-store: store");
	run(dir, "bad-block.pkg", 0, "verdict opened");
	run(dir, "bad-block.pkg --verify", 1, "verdict damaged: block-digest");
	run(dir, "none", 2, "No such file");
	run(dir, "", 2, "usage:");
	snprintf(cmd, sizeof cmd, "rm -r %s", dir);
	expect("program", !system(cmd), "removing the folder");
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--write")) {
		samples(argv[2]);
		return fails != 0;
	}
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w t[] = {
			{ .ndata = 1 }, { .ndata = 12, .tail = B }, { .ndata = 13 }, { .ndata = 40, .pass = OTHER },
			{ .ndata = 14, .kind = CLEAR }, { .ndata = 14, .kind = ps5 ? MARKER : ENCRYPTED, .new_crypt = !ps5 },
			/* 229 MiB: over 114 the double indirect block, and two pages of it */
			{ .ndata = 12 + 2 * PB + 3 },
		};
		for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
			t[i].ps5 = ps5;
			good(&t[i]);
			if (t[i].ndata > 12 + 2 * PB)
				flipped_block(&t[i], 12 + 2 * PB + 1);
			unbuild(&t[i]);
		}
	}
	struct w w = { .ndata = 12 + PB + 9, .hurt = H_L2_PAST };       /* a pointer of the second level */
	struct pkg_err e;
	uint8_t b[8];
	build(&w);
	struct pkg_image *im = open_w(&w, NULL, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("hostile", rd && pkg_read(rd, im->data, (12ull + PB + 4) * B, b, 8, &e) == 8 && pkg_read(rd, im->data, (12ull + PB + 5) * B, b, 8, &e) < 0 && e.why == PKG_BLOCK_NUMBER,
	       "a double indirect pointer past the image");
	pkg_reader_free(rd), pkg_close(im), unbuild(&w);
	controls();
	hostile();
	noisy();
	program();
	printf("[pkg_image] %d checks, %d bad\n", checks, fails);
	return fails != 0;
}
