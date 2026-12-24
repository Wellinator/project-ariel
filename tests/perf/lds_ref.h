/* SPDX-License-Identifier: MIT */
/* Project Ariel - Phase 4: CPU reference for the LDS kernel (lds.comp, lds_cl.cl): integers
 * only, so the GPU result must be bit-identical. */
#ifndef ARIEL_LDS_REF_H
#define ARIEL_LDS_REF_H

#include <stdint.h>
#include <stdlib.h>

#define LDS_WG 256u

struct lds_args {
	uint64_t dst;
	uint32_t seed;
} __attribute__((packed));
_Static_assert(sizeof(struct lds_args) == 12, "lds argument block");

/* the mixer is lowbias32 of github.com/skeeto/hash-prospector (Unlicense) */
static inline uint32_t lds_hash(uint32_t x)
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
	return x;
}

/* Results of one workgroup (256 values) for an array of 'words' (power of two, >= 256). */
static inline void lds_ref_group(uint32_t wg, uint32_t words, uint32_t seed, uint32_t out[LDS_WG])
{
	uint32_t *s = malloc(words * sizeof *s);
	uint32_t acc[LDS_WG], total = 0;
	for (uint32_t i = 0; i < words; i++)
		s[i] = lds_hash(wg * words + i + seed);
	for (uint32_t l = 0; l < LDS_WG; l++) {
		acc[l] = 0;
		for (uint32_t i = l; i < words; i += LDS_WG)
			acc[l] = acc[l] * 31u + s[(i + 64u) & (words - 1)];
		total += acc[l];        /* the tree reduction sums mod 2^32: order does not matter */
	}
	for (uint32_t l = 0; l < LDS_WG; l++)
		out[l] = acc[l] ^ total;
	free(s);
}

#endif
