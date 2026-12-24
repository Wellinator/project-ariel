// SPDX-License-Identifier: MIT
/*
 * Project Ariel - CPU check of the texture pattern (texel.h) over the largest texture the three GPU
 * tests use, 4096 x 4096: what makes a wrong address, pitch, channel order or stale frame visible
 * (research/clean-room/lot5.md section 8). Run by `make -C tests/graphics check`.
 *
 * "Differ in most bytes": at least 3 of the 4. Two unrelated values fail that when 2 or more bytes
 * agree by chance: C(4,2) / 256^2 = 92 pairs in a million. The tolerance is twice that, 184 in a
 * million; over the 4 million pairs or more of each row, chance spreads by 5 at most (one sigma).
 *
 * Control: the packed coordinates themselves, one to one too but a plain ramp, must fail the rows on
 * neighbours and on the bytes. Exit 0 = the pattern passed and the control failed.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texel.h"

enum { SIDE = 4096, FAR_PER_MILLION = 184 };
typedef uint32_t pattern(uint32_t u, uint32_t v, uint32_t k);

static uint32_t ramp(uint32_t u, uint32_t v, uint32_t k) { return (u | v << 16) + k; }

static bool alike(uint32_t a, uint32_t b)         /* 2 or more equal bytes */
{
	unsigned same = 0;
	for (unsigned s = 0; s < 32; s += 8)
		same += ((a ^ b) >> s & 0xFF) == 0;
	return same >= 2;
}

/* the other texel a fault would show in the place of (u, v); false: the same one, or outside */
enum { RIGHT, BELOW, EXCHANGED, HALVED, DOUBLED, BYTES_256, ROWS_256, NEXT_K, OTHER_K, RELATIONS };
static const char *const k_name[RELATIONS] = { "the next column", "the next row", "u and v exchanged",
	"both halved", "both doubled", "64 texels (256 bytes) on", "256 rows on", "the next k", "k + 37" };
static bool relate(int how, uint32_t *u, uint32_t *v, uint32_t *k)
{
	const uint32_t u0 = *u, v0 = *v;
	switch (how) {
	case RIGHT: *u += 1; break;
	case BELOW: *v += 1; break;
	case EXCHANGED: *u = v0, *v = u0; break;
	case HALVED: *u /= 2, *v /= 2; break;
	case DOUBLED: *u *= 2, *v *= 2; break;
	case BYTES_256: *u += 64; break;
	case ROWS_256: *v += 256; break;
	case NEXT_K: *k += 1; return true;
	default: *k += 37; return true;
	}
	return (*u != u0 || *v != v0) && *u < SIDE && *v < SIDE;
}

/* the number of properties that do not hold */
static unsigned judge(const char *name, pattern *f)
{
	unsigned fail = 0;
	uint8_t *seen = malloc(1u << 29);             /* a bit for each 32-bit value */
	if (!seen) {
		perror("malloc");
		exit(1);
	}
	for (uint32_t k = 0; k < 4; k++) {
		static const uint32_t mark[] = { 0x11223344u, 0x6A6A6A6Au, 0xDEADBEEFu, 0u };
		uint64_t repeats = 0, marks = 0;
		memset(seen, 0, 1u << 29);
		for (uint32_t v = 0; v < SIDE; v++)
			for (uint32_t u = 0; u < SIDE; u++) {
				const uint32_t t = f(u, v, k), c = ~t;
				repeats += seen[t >> 3] >> (t & 7) & 1;
				seen[t >> 3] |= (uint8_t)(1u << (t & 7));
				marks += t == (0x3C5A0000u ^ (k * 0x9E37u));    /* tex_test.c's clear colour */
				for (unsigned m = 0; m < 4; m++)
					marks += (t == mark[m]) + (c == mark[m]);
			}
		/* each of the 9 comparisons can meet one texel at most when the map is one to one */
		const bool ok = !repeats && marks <= 9 && f(0, 0, k) != 0 && f(0, 0, k) != ~0u;
		printf("[%s] k %u: %llu repeats, %llu marker values, (0, 0) = 0x%08x: %s\n", name, k,
		       (unsigned long long)repeats, (unsigned long long)marks, f(0, 0, k), ok ? "ok" : "no");
		fail += !ok;
	}
	free(seen);

	for (int how = 0; how < RELATIONS; how++) {
		uint64_t pairs = 0, bad = 0;
		for (uint32_t v0 = 0; v0 < SIDE; v0++)
			for (uint32_t u0 = 0; u0 < SIDE; u0++) {
				uint32_t u = u0, v = v0, k = 3;
				if (!relate(how, &u, &v, &k))
					continue;
				pairs++;
				bad += alike(f(u0, v0, 3), f(u, v, k));
			}
		const double ppm = 1e6 * (double)bad / (double)pairs;
		printf("[%s] %s: %llu pairs, %.1f in a million alike: %s\n", name, k_name[how], (unsigned long long)pairs,
		       ppm, ppm <= FAR_PER_MILLION ? "ok" : "no");
		fail += ppm > FAR_PER_MILLION;
	}

	/* every byte takes its 256 values along one row and along one column */
	for (int column = 0; column < 2; column++) {
		bool val[4][256] = { { false } };
		unsigned missing = 0;
		for (uint32_t i = 0; i < SIDE; i++) {
			const uint32_t t = column ? f(77, i, 0) : f(i, 77, 0);
			for (unsigned b = 0; b < 4; b++)
				val[b][t >> 8 * b & 0xFF] = true;
		}
		for (unsigned b = 0; b < 4; b++)
			for (unsigned x = 0; x < 256; x++)
				missing += !val[b][x];
		printf("[%s] bytes along a %s: %u of 1024 values missing: %s\n", name, column ? "column" : "row", missing,
		       missing ? "no" : "ok");
		fail += missing != 0;
	}
	return fail;
}

int main(void)
{
	const unsigned bad = judge("texel", texel_pattern), seen = judge("control: ramp", ramp);
	printf("[texel] %u properties failed; the control failed %u (must not be 0)\n", bad, seen);
	return bad || !seen ? 1 : 0;
}
