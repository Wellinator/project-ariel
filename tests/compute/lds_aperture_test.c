// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the flat apertures for LDS and private memory (title F, 2026-12-23).
 *
 * Question: where are the LDS (shared) and private (scratch) apertures for flat addressing on this
 * board, and does a flat store whose address high dword is 0x80000000 reach LDS? Title F's
 * ray-tracing shader pushes its traversal stack with flat_store_dword to a hard-coded address with
 * high dword 0x80000000 (0x70000000 for the overflow into private memory) and pops it with
 * ds_read_b32. If the apertures this kernel programs differ, the pushes miss LDS.
 *
 * What the kernel programs (linux master, fetched 2026-12-23, read only): gmc_v10_0.c
 * gmc_v10_0_early_init() shared_aperture_start = 0x2000000000000000, private_aperture_start =
 * 0x1000000000000000, each 4 GiB; gfx_v10_0.c gfx_v10_0_constants_init() writes SH_MEM_BASES
 * PRIVATE_BASE / SHARED_BASE = those >> 48 for every graphics VMID but 0. Measured here, not
 * assumed: the shader reads them back with the src_shared_base / src_private_base operands.
 *
 * The fix (sdk/PROPOSAL-ps5-apertures.md, option A, approved 2026-12-23): kernel patch 0007,
 * amdgpu.ariel_ps5_apertures=1, puts the starts at the PS5's 0x8000000000000000 (shared) and
 * 0x7000000000000000 (private), 4 GiB each. Measured on 2026-12-23 under Linux's apertures
 * (20261223-213915-compute-ldsaperture): case c never finished, the ring reset and then the full
 * GPU reset followed, and the board went offline. So case c runs only once the apertures read are
 * the PS5's.
 *
 * One dispatch of lds_aperture.s (one wave64, 1 KiB of LDS) per case; see the .s for the layout.
 *   (a) every case: the 64-bit apertures and limits. Judged after the first case (b-control, which
 *     is safe under any apertures: its address is the base it reads): both starts must be the
 *     PS5's and each limit start + 0xffffffff. Otherwise exit 3 with the values read, and neither
 *     b-mutant nor c runs (c would hang the wave).
 *   b-control: flat store at {src_shared_base's high dword, lane*4}; LDS dwords 0..63 must read
 *     back 0xB0000000 | lane and every other LDS dword the sentinel. Proves flat reaches LDS.
 *   b-mutant: the same store with the high and low dword of a mapped global buffer: LDS must keep
 *     its sentinel everywhere and the buffer must hold the pattern (the check sees a missed LDS).
 *   c, the proof: b-control, then a flat store at {0x80000000, 256 + lane*4} of 0xC0000000 | lane
 *     (the high dword built as the title builds it, a bit reverse of 1). It must land in LDS
 *     dwords 64..127, 64 of 64, b's pattern intact in 0..63 and the sentinel everywhere else.
 *   c-control: the same dispatch with c's store sent to the mapped global buffer instead (mode bit 2,
 *     {its high dword, its low dword + lane*4}); c's own judgement (64 of 64 C-patterns at LDS
 *     dwords 64..127) must report not-landed while the buffer holds the 64 C-patterns (the check
 *     sees a c that missed LDS). Runs only after (a) read the PS5's starts, never with an option.
 * Options (one at most):
 *   --expect-linux  the expectation mutant: (a) is judged against Linux's starts (0x2000... /
 *     0x1000...). On an image with the fix it must exit 3. Case c never runs in this mode.
 *   --old-base      the measurement of 2026-12-23: case c runs whatever the apertures are. Under
 *     Linux's it HANGS the GPU (the board went offline): never in a plan, only by hand.
 * (d), a flat store into the private aperture at 0x70000000..., is not run: the SDK dispatches with
 * SCRATCH_EN 0 and COMPUTE_TMPRING_SIZE 0 (compute.h), so no scratch backs that aperture; it needs
 * raw PM4 with scratch set up (the proposal's check 3), a follow-up.
 * Sources: RSRC2.LDS_SIZE in 512-byte granules (compute.h [M-LDS]); operands in lds_aperture.s.
 *
 * Exit: 0 the apertures are the PS5's, every control passed and c landed in LDS; with
 * --expect-linux, 0 when (a) read Linux's starts (b-control and b-mutant passed, c not run); with
 * --old-base, 0 when every case ran and the answer is printed. 1 setup or usage; 2 fence timeout;
 * 3 the apertures read are not the expected ones (c not run); 4 a control failed or c did not land.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

#include "lds_aperture_bin.h"

#define TIMEOUT_NS      3000000000ull
#define LDS_BYTES       1024u
#define LDS_DW          (LDS_BYTES / 4)
#define OUT_DW          (64u + LDS_DW)
#define MARK            0x6A6A6A6Au
#define SENTINEL        0x5E5E5E5Eu
#define PAT_B           0xB0000000u
#define PAT_C           0xC0000000u
/* The PS5's aperture starts (title F's shader: 0x80000000 / 0x70000000 high dwords; patch 0007)
 * and Linux's (gmc_v10_0_early_init()); each aperture is 4 GiB, limit = start + 0xffffffff. */
#define PS5_SHARED      0x8000000000000000ull
#define PS5_PRIVATE     0x7000000000000000ull
#define LINUX_SHARED    0x2000000000000000ull
#define LINUX_PRIVATE   0x1000000000000000ull
#define APERTURE_LIMIT  0xffffffffull

enum { MODE_C = 1, MODE_MUTANT = 2, MODE_C_CTRL = 4 };

struct kase {
	const char *name;
	uint32_t mode;
};

static void print_apertures(const volatile uint32_t *o)
{
	printf("[aperture] src_shared_base   = 0x%08x%08x (s_mov_b32: 0x%08x)\n", o[1], o[0], o[8]);
	printf("[aperture] src_private_base  = 0x%08x%08x (s_mov_b32: 0x%08x)\n", o[3], o[2], o[9]);
	printf("[aperture] src_shared_limit  = 0x%08x%08x\n", o[5], o[4]);
	printf("[aperture] src_private_limit = 0x%08x%08x\n", o[7], o[6]);
}

/* LDS dump: how many dwords hold each kind of value; *b_ok: dwords 0..63 = PAT_B | lane. */
static void scan(const volatile uint32_t *lds, unsigned *n_b, unsigned *n_c, unsigned *n_sent, unsigned *n_other,
		 bool *b_ok, int *c_first)
{
	*n_b = *n_c = *n_sent = *n_other = 0;
	*b_ok = true;
	*c_first = -1;
	for (unsigned i = 0; i < LDS_DW; i++) {
		uint32_t v = lds[i];
		if (i < 64 && v != (PAT_B | i))
			*b_ok = false;
		if ((v & 0xFFFFFFC0u) == PAT_B)
			(*n_b)++;
		else if ((v & 0xFFFFFFC0u) == PAT_C) {
			(*n_c)++;
			if (*c_first < 0)
				*c_first = (int)i;
		} else if (v == SENTINEL)
			(*n_sent)++;
		else
			(*n_other)++;
	}
}

/* c's own judgement: 64 of 64 C-patterns at LDS dwords 64..127 (LDS byte 256 + lane*4), b intact
 * in 0..63, the sentinel everywhere else. */
static bool c_landed(const volatile uint32_t *lds)
{
	unsigned nb, nc, ns, no;
	bool b_ok, c_ok = true;
	int cf;
	scan(lds, &nb, &nc, &ns, &no, &b_ok, &cf);
	for (unsigned i = 0; i < 64; i++)
		c_ok = c_ok && lds[64 + i] == (PAT_C | i);
	return c_ok && b_ok && nb == 64 && nc == 64 && ns == LDS_DW - 128 && no == 0;
}

static uint64_t dw64(const volatile uint32_t *o, unsigned lo)
{
	return (uint64_t)o[lo + 1] << 32 | o[lo];
}

/* (a): both starts as expected and each limit start + 4 GiB - 1. */
static bool apertures_are(const volatile uint32_t *o, uint64_t shared, uint64_t priv)
{
	return dw64(o, 0) == shared && dw64(o, 2) == priv && dw64(o, 4) == shared + APERTURE_LIMIT &&
	       dw64(o, 6) == priv + APERTURE_LIMIT;
}

int main(int argc, char **argv)
{
	bool expect_linux = false, old_base = false;
	if (argc == 2 && !strcmp(argv[1], "--expect-linux"))
		expect_linux = true;
	else if (argc == 2 && !strcmp(argv[1], "--old-base"))
		old_base = true;
	else if (argc != 1) {
		fprintf(stderr, "usage: %s [--expect-linux | --old-base]\n", argv[0]);
		return 1;
	}
	const uint64_t want_shared = expect_linux ? LINUX_SHARED : PS5_SHARED;
	const uint64_t want_private = expect_linux ? LINUX_PRIVATE : PS5_PRIVATE;
	printf("[mode] %s\n", old_base ? "--old-base: case c runs whatever the apertures are (hangs under Linux's)"
			       : expect_linux ? "--expect-linux: the expectation mutant, (a) judged against Linux's starts, c not run"
					      : "the fix: (a) judged against the PS5's starts, c only if they match");
	static const struct kase cases[] = {
		{ "b-control", 0 }, { "b-mutant", MODE_MUTANT }, { "c", MODE_C }, { "c-control", MODE_C | MODE_C_CTRL },
	};
	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	struct ariel_cs cs;
	struct ariel_cs_desc desc = {
		.code = lds_aperture_code, .code_bytes = sizeof lds_aperture_code, .vgprs = 13, .user_sgprs = 5,
		.tidig_comp_cnt = 0, .block = { 64, 1, 1 }, .lds_bytes = LDS_BYTES, .wave32 = false,
	};
	if (ariel_cs_load(&cs, &d, &vram, &desc))
		goto out;
	printf("[shader] RSRC1 0x%08x RSRC2 0x%08x (LDS_SIZE %u granules of 512 bytes)\n", cs.rsrc1, cs.rsrc2,
	       (cs.rsrc2 >> 15) & 0x1FF);
	struct ariel_alloc dst, mut;
	if (!ariel_heap_alloc(&readback, OUT_DW * 4, 256, &dst) || !ariel_heap_alloc(&readback, 256, 256, &mut))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	int bad = 0;
	bool c_ran = false;
	unsigned c_nc = 0;
	int c_first = -1;
	/* c-control only on the fix's path: with --old-base the apertures may be Linux's */
	const unsigned n_cases = expect_linux ? 2 : old_base ? 3 : sizeof cases / sizeof cases[0];
	for (unsigned k = 0; k < n_cases; k++) {
		const struct kase *c = &cases[k];
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		ariel_cmd_fill(&fr.cb, dst.va, OUT_DW * 4, MARK, true);
		ariel_cmd_fill(&fr.cb, mut.va, 256, MARK, true);
		uint32_t user[5] = { (uint32_t)dst.va, (uint32_t)(dst.va >> 32), c->mode,
				     (uint32_t)(mut.va >> 32), (uint32_t)mut.va };
		if (!ariel_cmd_dispatch(&fr.cb, &cs, user, 1, 1, 1) || !ariel_cmd_cs_partial_flush(&fr.cb))
			goto out;
		printf("[run] %s: mode %u\n", c->name, c->mode);
		fflush(stdout);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			printf("[ERROR] %s: the fence did not signal\n", c->name);
			rc = 2;
			goto out;
		}
		const volatile uint32_t *o = dst.cpu, *lds = o + 64, *m = mut.cpu;
		if (k == 0)
			print_apertures(o);
		unsigned nb, nc, ns, no;
		bool b_ok;
		int cf;
		scan(lds, &nb, &nc, &ns, &no, &b_ok, &cf);
		unsigned mut_hits = 0, mut_c = 0;
		for (unsigned i = 0; i < 64; i++) {
			mut_hits += m[i] == (PAT_B | i);
			mut_c += m[i] == (PAT_C | i);
		}
		printf("[%s] (b) address hi 0x%08x lo base 0x%08x; LDS: %u B-pattern, %u C-pattern, %u sentinel, %u other "
		       "dwords; LDS[0]=0x%08x LDS[63]=0x%08x LDS[64]=0x%08x LDS[127]=0x%08x; global buffer: %u of 64 B-pattern\n",
		       c->name, o[10], o[11], nb, nc, ns, no, lds[0], lds[63], lds[64], lds[127], mut_hits);
		if (o[0] == MARK && o[1] == MARK) {
			printf("[ERROR] %s: the shader wrote nothing\n", c->name);
			bad++;
		}
		switch (k) {
		case 0:         /* b-control: the pattern in LDS dwords 0..63, the rest sentinel */
			if (!(b_ok && nb == 64 && ns == LDS_DW - 64 && mut_hits == 0)) {
				printf("[ERROR] b-control: the flat store at the shared base did not read back through ds_read_b32\n");
				bad++;
			} else
				printf("[ok] b-control: flat store at {hi 0x%08x, lane*4} reads back through ds_read_b32\n", o[10]);
			break;
		case 1:         /* b-mutant: LDS untouched, the global buffer has the pattern */
			if (!(ns == LDS_DW && mut_hits == 64)) {
				printf("[ERROR] b-mutant: the check did not see a store that missed LDS\n");
				bad++;
			} else
				printf("[ok] b-mutant: with the global buffer's high dword the check sees LDS untouched\n");
			break;
		case 2:         /* c: judged here on the fix's path, reported after the loop with --old-base */
			if (!b_ok) {
				printf("[ERROR] c: its own (b) store did not read back\n");
				bad++;
			}
			c_ran = true, c_nc = nc, c_first = cf;
			if (nc) {
				printf("[c] C-pattern dwords:");
				for (unsigned i = 0; i < LDS_DW; i++)
					if ((lds[i] & 0xFFFFFFC0u) == PAT_C)
						printf(" LDS[%u]=0x%08x", i, lds[i]);
				printf("\n");
			}
			if (!old_base && !c_landed(lds)) {
				printf("[ERROR] c: the store at {0x80000000, 256 + lane*4} did not land as expected: %u B-pattern, %u "
				       "C-pattern (first at dword %d), %u sentinel, %u other dwords\n", nb, nc, cf, ns, no);
				bad++;
			}
			break;
		default:        /* c-control: c's store to the global buffer; c's judgement must say not-landed */
			if (!(!c_landed(lds) && b_ok && nc == 0 && mut_c == 64)) {
				printf("[ERROR] c-control: c's judgement did not see a c store that missed LDS (judged %s, %u "
				       "C-pattern in LDS, %u of 64 in the global buffer)\n", c_landed(lds) ? "landed" : "not landed",
				       nc, mut_c);
				bad++;
			} else
				printf("[ok] c-control: with c's store sent to the global buffer (64 of 64 there) c's judgement "
				       "reports not-landed\n");
			break;
		}
		if (bad) {
			rc = 4;
			goto out;
		}
		/* (a), judged once b-control has passed: before any case that needs the PS5's apertures */
		if (k == 0) {
			if (apertures_are(o, want_shared, want_private))
				printf("[ok] (a) the apertures are %s: shared 0x%016" PRIx64 ", private 0x%016" PRIx64
				       ", 4 GiB each\n", expect_linux ? "Linux's" : "the PS5's", want_shared, want_private);
			else if (!old_base) {
				printf("[ERROR] (a) the apertures are not %s (shared 0x%016" PRIx64 ", private 0x%016" PRIx64
				       ", 4 GiB each)%s; case c NOT run (it would hang the wave)\n",
				       expect_linux ? "Linux's" : "the PS5's", want_shared, want_private,
				       expect_linux ? "" : ": the kernel lacks patch 0007 or runs with amdgpu.ariel_ps5_apertures=0");
				rc = 3;
				goto out;
			} else
				printf("[warn] (a) read shared 0x%016" PRIx64 ", private 0x%016" PRIx64 " (limits 0x%016" PRIx64
				       ", 0x%016" PRIx64 "), expected the PS5's shared 0x%016" PRIx64 ", private 0x%016" PRIx64
				       ", 4 GiB each; --old-base runs case c anyway\n", dw64(o, 0), dw64(o, 2), dw64(o, 4),
				       dw64(o, 6), want_shared, want_private);
		}
	}
	const volatile uint32_t *o = dst.cpu;
	if (c_ran && !old_base) {
		/* c landed (judged in the loop) and c-control passed */
		printf("[answer] a flat store with high dword 0x80000000 REACHES LDS (lo 256 + lane*4 -> LDS byte "
		       "256 + lane*4, 64 of 64): the PS5's shared aperture works here\n");
		rc = 0;
		goto out;
	}
	if (c_ran) {
		if (c_nc == 64 && c_first == 64)
			printf("[answer] a flat store with high dword 0x80000000 REACHES LDS (lo 256 + lane*4 -> LDS byte 256 + lane*4); "
			       "shared aperture high dword here 0x%08x\n", o[1]);
		else if (c_nc)
			printf("[answer] a flat store with high dword 0x80000000 reached LDS partly or elsewhere: %u dwords from LDS "
			       "dword %d (see [c]); shared aperture high dword 0x%08x\n", c_nc, c_first, o[1]);
		else
			printf("[answer] a flat store with high dword 0x80000000 does NOT reach LDS: the shared aperture's high dword "
			       "here is 0x%08x, private 0x%08x (check dmesg for a VM fault at 0x80000000xxxxxxxx)\n", o[1], o[3]);
	}
	rc = 0;
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	return rc;
}
