/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - one Kraken block of a PS5 package, unpacked.
 *
 * Format: research/kraken-spec.md, written for this decoder by somebody else (research/clean-room/README.md); the
 * sizes and kinds come from the block table, research/pkg-image-format.md section 8.7. Stored blocks, blocks of
 * zeros and shuffled blocks are told apart there, before this is called.
 *
 * The input is not trusted: every bound of the specification's section 8 is checked, nothing is written outside
 * [out, out + unpacked) or read outside [packed, packed + size). A half with matches is written only after all of its
 * commands were checked; after a refusal the output holds nothing to use. The format has no checksum: a damaged
 * block may still unpack, to wrong bytes of the right size, so
 * the outer image's digests come first (pkg_image.h).
 *
 * Threads: no state but the caller's scratch; one scratch per thread, reused from block to block, never cleared.
 */
#ifndef ARIEL_KRAKEN_H
#define ARIEL_KRAKEN_H

#include <stddef.h>
#include <stdint.h>

#define KRAKEN_BLOCK 0x40000u
#define KRAKEN_HALF  0x20000u

/* Every refusal: name, code for a report, text. */
#define KRAKEN_REASONS(X) \
	X(OK, "ok", "unpacked") \
	X(SIZES, "kraken-sizes", "the block's sizes are not those of a packed block, or the output is too small") \
	X(SPLIT, "kraken-split", "the first half's packed size does not fit in the block") \
	X(KIND, "kraken-kind", "a half's kind has no known meaning") \
	X(SMALL, "kraken-small", "a first half with matches and fewer than 8 bytes") \
	X(PLAIN_SIZE, "kraken-plain-size", "a half without matches is not exactly its one array") \
	X(RAW_CUT, "kraken-raw-cut", "the input ends inside the 8 raw bytes") \
	X(EXCESS_CUT, "kraken-excess-cut", "the input ends inside the excess header") \
	X(EXCESS_FORM, "kraken-excess-form", "bit 6 of the excess header is set") \
	X(EXCESS_SIZE, "kraken-excess-size", "the long lengths are larger than what is left of the half") \
	X(ARRAY_CUT, "kraken-array-cut", "the input ends inside an array's header") \
	X(ARRAY_FORM, "kraken-array-form", "an array's header has sizes that cannot be") \
	X(ARRAY_PLACE, "kraken-array-place", "an array's content passes the end of its half") \
	X(ARRAY_LIMIT, "kraken-array-limit", "an array is larger than its half can use") \
	X(ARRAY_TYPE, "kraken-array-type", "an array type that does not exist") \
	X(ARRAY_TANS, "kraken-array-tans", "array type 1 (tANS) is not supported") \
	X(ARRAY_RLE, "kraken-array-rle", "array type 3 (run lengths) is not supported") \
	X(ARRAY_MULTI, "kraken-array-multi", "array type 5 (several arrays) is not supported") \
	X(CODE_CUT, "kraken-code-cut", "an array ends inside its code lengths") \
	X(CODE_FORM, "kraken-code-form", "code lengths of a form that does not exist") \
	X(CODE_COUNT, "kraken-code-count", "a number of codes that its form does not allow") \
	X(CODE_WIDTH, "kraken-code-width", "the width of the code lengths is over 4") \
	X(CODE_LENGTH, "kraken-code-length", "a code length is not 1 to 11") \
	X(CODE_TWICE, "kraken-code-twice", "a symbol has two codes") \
	X(CODE_RANGE, "kraken-code-range", "the codes' symbols pass 255") \
	X(CODE_SUM, "kraken-code-sum", "the code lengths do not fill the code space exactly") \
	X(GROUP_SPLIT, "kraken-group-split", "the two groups of streams do not fit in their array") \
	X(GROUP_CUT, "kraken-group-cut", "the first stream does not fit in its group") \
	X(GROUP_USE, "kraken-group-use", "a group's streams do not end where its bytes end") \
	X(OFFSET_COUNT, "kraken-offset-count", "the commands do not ask for as many offsets as there are") \
	X(OFFSET_LOW, "kraken-offset-low", "not one low part for each scaled offset") \
	X(OFFSET_CODE, "kraken-offset-code", "an offset code that no block can use") \
	X(OFFSET_USE, "kraken-offset-use", "the offset bits do not end where their bytes end") \
	X(LENGTH_COUNT, "kraken-length-count", "the commands do not ask for as many lengths as there are") \
	X(LONG_COUNT, "kraken-long-count", "the number of long lengths is not that of the codes") \
	X(LONG_SIZE, "kraken-long-size", "a long length is larger than a block") \
	X(LONG_USE, "kraken-long-use", "the long lengths do not end where their bytes end") \
	X(DISTANCE, "kraken-distance", "a match starts before the block, or at its own first byte") \
	X(LITERALS, "kraken-literals", "the commands ask for more literals than there are") \
	X(OVER, "kraken-over", "the half gives more than its size") \
	X(UNDER, "kraken-under", "the half gives less than its size")

enum kraken_why {
#define KRAKEN_NAME(name, code, text) KRAKEN_##name,
	KRAKEN_REASONS(KRAKEN_NAME)
#undef KRAKEN_NAME
	KRAKEN_WHYS
};
const char *kraken_why_code(enum kraken_why w);
const char *kraken_why_text(enum kraken_why w);

struct kraken_block {
	const uint8_t *packed;
	size_t size;             /* packed bytes: more than 0, fewer than `unpacked` */
	uint32_t unpacked;       /* 1 to KRAKEN_BLOCK */
	uint32_t first;          /* packed size of the first half; not looked at when there is only one */
	uint8_t kind[2];         /* 3 bits each; the second not looked at when there is only one half */
};

/* Working memory of one decode, about 1.3 MiB: allocate it once per thread, not on a stack. */
struct kraken_scratch {
	uint64_t step[KRAKEN_HALF / 2];              /* the commands of a half, resolved: kraken.c, plan() */
	uint32_t distance[KRAKEN_HALF / 2 + 1];      /* one more: read and not used */
	uint32_t length[KRAKEN_HALF / 4 + 2];        /* two more: the same */
	uint16_t code[2048];
	uint8_t literals[KRAKEN_HALF + 32];          /* 32: a wide copy may read past the last one */
	uint8_t commands[KRAKEN_HALF];
	uint8_t offsets[KRAKEN_HALF / 2], lows[KRAKEN_HALF / 2];
	uint8_t lengths[KRAKEN_HALF / 4];
};

/* Unpacks a block into out[0 .. unpacked), room bytes long and apart from the input. After a refusal the output
 * holds nothing of use. */
enum kraken_why kraken_unpack(struct kraken_scratch *s, const struct kraken_block *b, uint8_t *out, size_t room);

#ifdef KRAKEN_CONTROLS
/* The test's switches, never in a program of the image: one rule of the format broken or one check left out. */
enum {
	KRAKEN_C_SWAP_BC = 1, KRAKEN_C_RAW = 2, KRAKEN_C_RAW_TAIL = 4, KRAKEN_C_OFFSET_BACK = 8, KRAKEN_C_LONG_BACK = 0x10,
	KRAKEN_C_LENGTH_2 = 0x20, KRAKEN_C_MATCH_FIRST = 0x40, KRAKEN_C_NO_FRONT = 0x80, KRAKEN_C_KEEP = 0x100,
	KRAKEN_C_NEW_OFFSET = 0x200, KRAKEN_C_RAW8_TWICE = 0x400, KRAKEN_C_RUNS_33 = 0x800, KRAKEN_C_NEWER_34 = 0x1000,
	KRAKEN_C_BY_VALUE = 0x2000, KRAKEN_C_NO_DISTANCE = 0x4000, KRAKEN_C_NO_USE = 0x8000, KRAKEN_C_NO_SUM = 0x10000
};
extern unsigned kraken_controls;
/* The code lengths alone: n symbols in the order they were sent, and the bits read. */
enum kraken_why kraken_test_lengths(const uint8_t *p, size_t size, unsigned *n, uint8_t sym[256], uint8_t len[256], size_t *bits);
#endif
#endif
