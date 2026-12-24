// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the texture pattern of tex_test.c, desc_read_test.c and ../agc/agc_draw.c: an RGBA8
 * texel (R in the low byte) made from its coordinates and an iteration number.
 *
 * A Feistel network (the textbook construction: two halves, each in turn XORed with a function of the
 * other) over the pair (v, u) of 16-bit coordinates. Every round undoes itself, so for one k the map
 * is one to one: two texels of a texture up to 65536 x 65536 never have the same value, and a given
 * value (a clear colour, the padding, 0) is at most one texel of it. k enters every round.
 *
 * The round function and its constants are Ariel's: odd multipliers with no pattern in their bits, and
 * the middle 16 bits of a square, which depend on every bit of the half. They come from no published
 * hash. What they must give (neighbours, exchanged, scaled and shifted coordinates and another k all
 * differing in most bytes) is measured by texel_check.c, `make -C tests/graphics check`.
 */
#ifndef ARIEL_TESTS_TEXEL_H
#define ARIEL_TESTS_TEXEL_H

#include <stdint.h>

static inline uint32_t texel_pattern(uint32_t u, uint32_t v, uint32_t k)
{
	static const uint32_t mul[6] = { 0x2C9A7u, 0x35D13u, 0x1E6B5u, 0x3A74Du, 0x27C1Fu, 0x31E8Bu };
	uint32_t a = u & 0xFFFFu, b = v & 0xFFFFu;
	for (unsigned r = 0; r < 6; r++) {
		uint32_t x = (b + 1u) * mul[r] + (k + r) * 0x6D2B79u + 0x4F1Bu;
		x ^= x >> 15;
		const uint32_t next = a ^ (uint32_t)(((uint64_t)x * x >> 24) & 0xFFFFu);
		a = b;
		b = next;
	}
	return a | b << 16;
}

#endif
