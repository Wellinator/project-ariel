/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the writer of test packages: the container and the outer image (test_pkg_image.c, test_pkg_files.c).
 *
 * A second reading of research/pkg-image-format.md, sections 4 to 9. A package is never whole anywhere: its metadata
 * blocks are in memory, its data blocks are made from their number, or taken from `content`, and encrypted when they
 * are read.
 */
#ifndef ARIEL_TEST_PKG_WRITER_H
#define ARIEL_TEST_PKG_WRITER_H

#include "libs/pkg_image.h"

#include <errno.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdlib.h>
#include <string.h>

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
	H_40A_SHORT, H_40A_GONE, H_FOLDER_LONG, H_CLAIM, H_SAME_BLOCK, H_OTHER_TWEAK, H_KEYS_SHORT, H_KEYS_GONE, H_KEYS_FLAG, H_KEYS_TWICE, H_KEYS_ID, H_NO_LAYOUT, H_NOISE,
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
	const uint8_t *content;      /* pfs_image.dat, ndata blocks; NULL: data() */
	const uint8_t *table_file;   /* PS5: naps_pkg_layout.dat, up to 12 blocks; NULL: 1120 zeros */
	uint32_t table_size;
	uint64_t unpacked;           /* what pfs_image.dat's inode says it unpacks to; 0: its size */
	/* made by build() */
	uint32_t n, sb, table, root, uroot, path, layout, layout_2, zero, ind, first, nmeta;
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
	if (w->content) {
		memcpy(b, w->content + (size_t)k * B, B);
		return;
	}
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
	const uint32_t nlay = w->table_file ? (w->table_size + B - 1) / B : 1;
	w->nmeta = 7 + in1 + (over > 0) + l2 + (nlay - 1);
	w->n = w->nmeta + w->ndata + w->extra;
	/* PS4: the superblock first, the data last. PS5: the data first, the superblock after it */
	w->first = w->ps5 ? 0 : w->nmeta;
	w->sb = w->ps5 ? w->ndata : 0;
	w->table = w->sb + 1, w->root = w->sb + 2, w->path = w->sb + 3, w->zero = w->sb + 4, w->uroot = w->sb + 5;
	w->layout = w->sb + 6, w->ind = w->sb + 7, w->layout_2 = w->sb + w->nmeta - (nlay - 1);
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
	if (w->unpacked)
		p64(f + 16, w->unpacked), p32(f + 4, 0x20011);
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
		at = row(u, at, 4, 2, x == H_NO_LAYOUT ? "other" : "naps_pkg_layout.dat");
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
	if (w->ps5) {
		uint8_t *const l = inode(w, 4, 0x8000 | 0555, w->table_file ? w->table_size : 1120, nlay);
		for (uint32_t k = 0; k < nlay; k++) {
			const uint32_t at = k ? w->layout_2 + k - 1 : w->layout, left = w->table_size - k * B;
			if (w->table_file)
				memcpy(w->clear[at], w->table_file + (size_t)k * B, left < B ? left : B);
			point(w, l + 0x64 + 36 * k, at);
		}
	}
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
#endif
