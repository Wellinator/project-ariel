// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: ariel_cmd_write_timestamp() against RADV's vkCmdWriteTimestamp2
 * (sdk/PROPOSAL-telemetry.md, step 1). CPU only, no GPU.
 *
 *   ts_ib_test radv_ref/ts_main.hex
 *
 * The reference is RADV's main IB for a triangle with vkCmdWriteTimestamp2 at TOP_OF_PIPE and
 * BOTTOM_OF_PIPE (tools/radv_draw_ref `make timestamp`, gfx1013 drm-shim). The test walks its
 * type-3 packets and takes the one COPY_DATA whose source is the GPU counter (SRC_SEL 9) and the
 * one RELEASE_MEM whose event is BOTTOM_OF_PIPE_TS with DATA_SEL 3 (exactly one of each, or it
 * fails), reads their destination addresses, records the SDK's call with those addresses and
 * compares every dword.
 *
 * Controls (each must be seen as a difference, or the test fails):
 *   - ariel_cmd_timestamp(), the older frame-fence form, against RADV's bottom packet;
 *   - the SDK's bottom packet with the event changed to CACHE_FLUSH_AND_INV_TS;
 *   - the SDK's top packet without COUNT_SEL (a 32-bit copy).
 * Also: a misaligned address and an overflow are refused; ariel_ticks_to_ns() against values by
 * hand, including one where ticks * 1e6 would overflow 64 bits.
 *
 * Exit codes: 0 all checks pass, 1 a check failed, 2 the reference cannot be read or walked.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"

static int fails;

#define CHECK(cond, ...)                                                        \
	do {                                                                    \
		if (cond)                                                       \
			printf("ok    " __VA_ARGS__);                           \
		else {                                                          \
			printf("FAIL  " __VA_ARGS__);                           \
			fails++;                                                \
		}                                                               \
		printf("\n");                                                   \
	} while (0)

static unsigned load_hex(const char *path, uint32_t *dw, unsigned max)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return 0;
	unsigned n = 0, v;
	while (n < max && fscanf(f, "%x", &v) == 1)
		dw[n++] = v;
	fclose(f);
	return n;
}

/* Number of differing dwords; prints each one when 'show'. */
static int diff(const char *what, const uint32_t *a, const uint32_t *b, unsigned n, int show)
{
	int d = 0;
	for (unsigned i = 0; i < n; i++)
		if (a[i] != b[i]) {
			d++;
			if (show)
				printf("      %s dword %u: sdk %08x radv %08x\n", what, i, a[i], b[i]);
		}
	return d;
}

static uint32_t cbmem[64];

static void cb_init(struct ariel_cmdbuf *cb, unsigned dw)
{
	struct ariel_alloc a = { .cpu = cbmem, .va = 0x100000, .size = dw * 4 };
	memset(cbmem, 0, sizeof cbmem);
	ariel_cmd_begin(cb, &a);
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s radv_ref/ts_main.hex\n", argv[0]);
		return 2;
	}
	static uint32_t ib[8192];
	unsigned n = load_hex(argv[1], ib, 8192);
	if (!n) {
		fprintf(stderr, "[error] cannot read %s\n", argv[1]);
		return 2;
	}
	/* walk the type-3 packets; find the two timestamp packets */
	const uint32_t *top = NULL, *bot = NULL;
	int ntop = 0, nbot = 0;
	unsigned i = 0;
	while (i < n) {
		uint32_t h = ib[i];
		if (h >> 30 != 3) {
			fprintf(stderr, "[error] dword %u: %08x is not a type-3 header\n", i, h);
			return 2;
		}
		unsigned op = (h >> 8) & 0xFF, len = ((h >> 16) & 0x3FFF) + 2;
		if (i + len > n) {
			fprintf(stderr, "[error] packet at %u runs past the IB\n", i);
			return 2;
		}
		if (op == PM4_OP_COPY_DATA && len == 6 && (ib[i + 1] & 0xF) == COPY_DATA_SRC_TIMESTAMP)
			top = &ib[i], ntop++;
		if (op == PM4_OP_RELEASE_MEM && len == 8 && (ib[i + 1] & 0x3F) == ARIEL_EVENT_BOTTOM_OF_PIPE_TS &&
		    ib[i + 2] >> 29 == RELEASE_MEM_DATA_GPU_CLOCK)
			bot = &ib[i], nbot++;
		i += len;
	}
	printf("[ref] %s: %u dwords; COPY_DATA from the GPU counter x%d, RELEASE_MEM BOTTOM_OF_PIPE_TS "
	       "timestamp x%d\n", argv[1], n, ntop, nbot);
	if (ntop != 1 || nbot != 1) {
		fprintf(stderr, "[error] expected exactly one of each timestamp packet\n");
		return 2;
	}
	uint64_t va_top = top[4] | (uint64_t)top[5] << 32;
	uint64_t va_bot = bot[3] | (uint64_t)bot[4] << 32;
	printf("[ref] top -> 0x%016llx, bottom -> 0x%016llx\n", (unsigned long long)va_top,
	       (unsigned long long)va_bot);

	struct ariel_cmdbuf cb;
	uint32_t sdk_top[6], sdk_bot[8];

	cb_init(&cb, 64);
	CHECK(ariel_cmd_write_timestamp(&cb, va_top, ARIEL_TS_TOP_OF_PIPE) && cb.cdw == 6,
	      "top of pipe: 6 dwords recorded");
	memcpy(sdk_top, cbmem, sizeof sdk_top);
	CHECK(diff("top", sdk_top, top, 6, 1) == 0, "top of pipe: the 6 dwords = RADV's COPY_DATA");

	cb_init(&cb, 64);
	CHECK(ariel_cmd_write_timestamp(&cb, va_bot, ARIEL_TS_BOTTOM_OF_PIPE) && cb.cdw == 8,
	      "bottom of pipe: 8 dwords recorded");
	memcpy(sdk_bot, cbmem, sizeof sdk_bot);
	CHECK(diff("bottom", sdk_bot, bot, 8, 1) == 0, "bottom of pipe: the 8 dwords = RADV's RELEASE_MEM");

	/* controls */
	cb_init(&cb, 64);
	ariel_cmd_timestamp(&cb, va_bot);
	int d = diff("ctl-fence", cbmem, bot, 8, 1);
	CHECK(d > 0, "control: the older ariel_cmd_timestamp() form differs from RADV's (%d dwords)", d);
	uint32_t m[8];
	memcpy(m, sdk_bot, sizeof m);
	m[1] = (m[1] & ~0x3Fu) | ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS;
	d = diff("ctl-event", m, bot, 8, 1);
	CHECK(d == 1, "control: the event changed to CACHE_FLUSH_AND_INV_TS is seen (%d dword)", d);
	memcpy(m, sdk_top, sizeof sdk_top);
	m[1] &= ~COPY_DATA_COUNT_SEL;
	d = diff("ctl-count", m, top, 6, 1);
	CHECK(d == 1, "control: COPY_DATA without COUNT_SEL is seen (%d dword)", d);

	/* refusals */
	cb_init(&cb, 64);
	CHECK(!ariel_cmd_write_timestamp(&cb, va_bot + 4, ARIEL_TS_BOTTOM_OF_PIPE) && cb.cdw == 0,
	      "a 4-byte aligned address is refused, nothing recorded");
	cb_init(&cb, 7);
	CHECK(!ariel_cmd_write_timestamp(&cb, va_bot, ARIEL_TS_BOTTOM_OF_PIPE) && cb.overflow,
	      "bottom of pipe into 7 free dwords: overflow");
	cb_init(&cb, 5);
	CHECK(!ariel_cmd_write_timestamp(&cb, va_top, ARIEL_TS_TOP_OF_PIPE) && cb.overflow,
	      "top of pipe into 5 free dwords: overflow");

	/* ticks to ns, by hand. 100000 kHz = 100 MHz: 1 tick = 10 ns. */
	CHECK(ariel_ticks_to_ns(100, 100000) == 1000, "100 ticks at 100 MHz = 1000 ns");
	CHECK(ariel_ticks_to_ns(1, 100000) == 10, "1 tick at 100 MHz = 10 ns");
	CHECK(ariel_ticks_to_ns(3, 27000) == 111, "3 ticks at 27 MHz = 111 ns (111.1, truncated)");
	CHECK(ariel_ticks_to_ns(12345, 0) == 0, "frequency unknown: 0");
	/* 2^44 ticks at 100 MHz: ticks * 1e6 = 1.76e19 > 2^64; the exact answer is 2^44 * 10 ns */
	uint64_t t = 1ull << 44;
	CHECK(ariel_ticks_to_ns(t, 100000) == t * 10, "2^44 ticks at 100 MHz = %llu ns (no overflow)",
	      (unsigned long long)(t * 10));

	printf("[end] %d failure(s), exit code %d\n", fails, fails ? 1 : 0);
	return fails ? 1 : 0;
}
