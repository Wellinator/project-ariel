// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the NID of a symbol name: what a PS5 module's symbol table names a function by
 * (the "<NID>" of "<NID>#<library id>#<module id>", system/loader/module.h).
 *
 * NID = the first 8 bytes of SHA-1(name || 16-byte suffix), read as a little-endian 64-bit value v,
 * written as 11 characters of the alphabet A-Z a-z 0-9 + -: ten 6-bit groups from bit 63 down, then
 * the last 4 bits shifted left by 2 (AnyPS5 6c1efc7 core/libs/nid/src/NidCompute.cpp:8-51, level 3;
 * the same computation as tools/ps5scan/ps5scan.py nid(), which reproduces the names of
 * system/libs/nid_names.tsv). SHA-1 itself is FIPS 180-4, written here from the standard.
 * sceKernelDlsym (kernel_module.c) uses it: the title asks for a name, the tables hold NIDs.
 */
#include <stdint.h>
#include <string.h>

#include "process.h"

static const uint8_t NID_SUFFIX[16] = {
	0x51, 0x8D, 0x64, 0xA6, 0x35, 0xDE, 0xD8, 0xC1, 0xE6, 0xB0, 0x39, 0xB1, 0xC3, 0xE5, 0x52, 0x30
};
static const char NID_ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";

/* ----------------------------------- SHA-1 (FIPS 180-4) ----------------------------------- */

struct sha1 {
	uint32_t h[5];
	uint8_t block[64];
	uint64_t bytes;
	unsigned used;
};

static uint32_t rol(uint32_t x, unsigned n) { return x << n | x >> (32 - n); }

static void sha1_block(struct sha1 *s, const uint8_t *p)
{
	uint32_t w[80];
	for (int t = 0; t < 16; t++)
		w[t] = (uint32_t)p[4 * t] << 24 | (uint32_t)p[4 * t + 1] << 16 | (uint32_t)p[4 * t + 2] << 8 | p[4 * t + 3];
	for (int t = 16; t < 80; t++)
		w[t] = rol(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);
	uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
	for (int t = 0; t < 80; t++) {
		uint32_t f, k;
		if (t < 20) {
			f = (b & c) | (~b & d);
			k = 0x5A827999;
		} else if (t < 40) {
			f = b ^ c ^ d;
			k = 0x6ED9EBA1;
		} else if (t < 60) {
			f = (b & c) | (b & d) | (c & d);
			k = 0x8F1BBCDC;
		} else {
			f = b ^ c ^ d;
			k = 0xCA62C1D6;
		}
		uint32_t tmp = rol(a, 5) + f + e + k + w[t];
		e = d;
		d = c;
		c = rol(b, 30);
		b = a;
		a = tmp;
	}
	s->h[0] += a;
	s->h[1] += b;
	s->h[2] += c;
	s->h[3] += d;
	s->h[4] += e;
}

static void sha1_init(struct sha1 *s)
{
	static const uint32_t H0[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
	memcpy(s->h, H0, sizeof H0);
	s->bytes = 0;
	s->used = 0;
}

static void sha1_update(struct sha1 *s, const uint8_t *p, size_t n)
{
	s->bytes += n;
	while (n) {
		unsigned take = 64 - s->used;
		if (take > n)
			take = (unsigned)n;
		memcpy(s->block + s->used, p, take);
		s->used += take;
		p += take;
		n -= take;
		if (s->used == 64) {
			sha1_block(s, s->block);
			s->used = 0;
		}
	}
}

static void sha1_final(struct sha1 *s, uint8_t out[20])
{
	uint64_t bits = s->bytes * 8;
	uint8_t pad = 0x80, zero = 0, len[8];
	sha1_update(s, &pad, 1);
	while (s->used != 56)
		sha1_update(s, &zero, 1);
	for (int i = 0; i < 8; i++)
		len[i] = (uint8_t)(bits >> (56 - 8 * i));
	sha1_update(s, len, 8);
	for (int i = 0; i < 5; i++) {
		out[4 * i] = (uint8_t)(s->h[i] >> 24);
		out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
		out[4 * i + 2] = (uint8_t)(s->h[i] >> 8);
		out[4 * i + 3] = (uint8_t)s->h[i];
	}
}

/* ------------------------------------------ NID ------------------------------------------ */

void ariel_nid(const char *name, char out[ARIEL_NID_BYTES])
{
	struct sha1 s;
	uint8_t d[20];
	sha1_init(&s);
	sha1_update(&s, (const uint8_t *)name, strlen(name));
	sha1_update(&s, NID_SUFFIX, sizeof NID_SUFFIX);
	sha1_final(&s, d);
	uint64_t v = 0;
	for (int i = 7; i >= 0; i--)
		v = v << 8 | d[i];
	for (int k = 0; k < 10; k++)
		out[k] = NID_ALPHABET[(v >> (58 - 6 * k)) & 0x3F];
	out[10] = NID_ALPHABET[(v << 2) & 0x3F];
	out[11] = 0;
}
