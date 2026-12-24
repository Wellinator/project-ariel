// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 2, steps 2 and 4: shader blob parser checks (CPU only, no GPU).
 *
 *   blob_test tests/compute/fill.asb                  hand-written fill (v1 or v2 blob)
 *   blob_test --compiled tests/compute/fill_cl.asb    LLVM fill (v2, kernarg ABI)
 *   blob_test --compiled --cu tests/compute/fill_cl_cu.asb   same, WGP_MODE cleared
 *   blob_test --any X.asb                      any version / stage (v3 graphics, v4 resource
 *                                              tables): parse, TABLE32 window, all bit flips
 *
 * 1. CRC-32 known-answer test ("123456789" -> 0xCBF43926, the IEEE check value).
 * 2. The blob parses and describes what it should: for the hand-written blob,
 *    exactly the step 1 shader (code bytes of fill_bin.h, counts, RSRC1/2/3, and
 *    for v2 the user SGPRs built from the argument block = step 1's raw dwords);
 *    for the LLVM blob, the code object's kernel descriptor values and the HSA
 *    user-SGPR layout (s[0:3] zero, s[4:5] kernarg address).
 * 3. Targeted corruptions, each of which must be refused with the right reason
 *    (v2: user table, RSRC bits outside the resource fields / mode list).
 * 4. Exhaustive: every single-bit flip of the code and of the header must be
 *    refused (CRC-32 catches all single-bit errors).
 *
 * Exit codes: 0 ok, 1 setup (file), 3 a check failed.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/shader.h"
#include "fill_bin.h"

#define MAX_BLOB  (64u << 10)

/* What the LLVM fill must look like (tests/compute/README.md, step 3 probe). */
#define LLVM_RSRC1      0xe0af0000u     /* VGPRS 0, FLOAT_MODE 0xF0, DX10_CLAMP, IEEE, WGP, MEM_ORDERED, FWD */
#define LLVM_RSRC2      0x0000008cu     /* USER_SGPR 6, TGID_X_EN */

static uint32_t g_orig[MAX_BLOB / 4], g_work[MAX_BLOB / 4];
static size_t g_size, g_hbytes;
static unsigned g_fail;

static struct ariel_asb_header *work_hdr(void)
{
	memcpy(g_work, g_orig, g_size);
	return (struct ariel_asb_header *)g_work;
}

static struct ariel_asb_header_v2 *v2(struct ariel_asb_header *w)
{
	return (struct ariel_asb_header_v2 *)w;
}

static char *name_of(struct ariel_asb_header *w)
{
	return w->version == ARIEL_ASB_VERSION_2 ? v2(w)->name : w->name;
}

/* Recomputes the header CRC after a deliberate edit, so the edit reaches the
 * deeper checks (as a buggy packer would produce it) instead of the header CRC. */
static struct ariel_asb_header *reseal(struct ariel_asb_header *w)
{
	uint32_t crc = ariel_crc32(w, g_hbytes - 4);
	memcpy((uint8_t *)w + g_hbytes - 4, &crc, 4);
	return w;
}

static void check(bool ok, const char *what)
{
	printf(ok ? "[ok]   %s\n" : "[FAIL] %s\n", what);
	g_fail += !ok;
}

static void expect_reject(const char *what, size_t size, const void *blob, const char *reason)
{
	struct ariel_shader_blob b;
	char err[256] = "";
	int r = ariel_shader_blob_parse(blob, size, &b, err, sizeof err);
	if (r == 0) {
		printf("[FAIL] %-30s accepted (must be refused)\n", what);
		g_fail++;
	} else if (!strstr(err, reason)) {
		printf("[FAIL] %-30s refused for the wrong reason: %s\n", what, err);
		g_fail++;
	} else {
		printf("[ok]   %-30s refused: %s\n", what, err);
	}
}

static void expect_accept(const char *what, size_t size, const void *blob)
{
	struct ariel_shader_blob b;
	char err[256] = "";
	if (ariel_shader_blob_parse(blob, size, &b, err, sizeof err)) {
		printf("[FAIL] %-30s refused (must be accepted): %s\n", what, err);
		g_fail++;
	} else {
		printf("[ok]   %-30s accepted (rsrc1 0x%08x)\n", what, b.hdr->rsrc1);
	}
}

static void print_table(const struct ariel_cs_abi *abi)
{
	static const char *kn[] = { "none", "psb", "kernarg", "u32", "addr64" };
	printf("[blob] user-SGPR table:");
	for (unsigned i = 0; i < abi->num_user; i++) {
		const struct ariel_cs_user *u = &abi->user[i];
		printf(" s%u=%s", u->sgpr, u->kind < 5 ? kn[u->kind] : "?");
		if (u->kind == ARIEL_CS_USER_U32 || u->kind == ARIEL_CS_USER_ADDR64)
			printf("@%u", u->arg_offset);
	}
	printf("  args %u B (align %u)\n", abi->arg_bytes, abi->arg_align);
}

/* The test's argument block, the same for every fill: { u64 dst; u32 value; } */
struct fill_args {
	uint64_t dst;
	uint32_t value;
} __attribute__((packed));
_Static_assert(sizeof(struct fill_args) == 12, "fill argument block");

int main(int argc, char **argv)
{
	bool compiled = false, cu = false, generic = false, any = false;
	static const struct option lo[] = {
		{ "compiled", no_argument, 0, 'c' },
		{ "generic", no_argument, 0, 'G' },
		{ "cu", no_argument, 0, 'u' },
		{ "any", no_argument, 0, 'A' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		if (c == 'c')
			compiled = true;
		else if (c == 'u')
			cu = true;
		else if (c == 'G')
			generic = true;
		else if (c == 'A')
			any = true;
		else
			return 1;
	}
	if (optind != argc - 1 || (cu && !compiled) || (generic && compiled) || (any && (generic || compiled))) {
		printf("usage: %s [--compiled [--cu] | --generic] blob.asb\n", argv[0]);
		return 1;
	}
	const char *path = argv[optind];
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 1;
	}
	g_size = fread(g_orig, 1, sizeof g_orig, f);
	fclose(f);
	printf("[blob] %s: %zu bytes\n", path, g_size);

	/* 1. CRC known answer */
	check(ariel_crc32("123456789", 9) == 0xCBF43926u, "crc32 known answer 0xcbf43926");

	/* 2. the real blob */
	struct ariel_shader_blob b;
	char err[256] = "";
	if (ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err)) {
		printf("[FAIL] %s refused: %s\n", path, err);
		return 3;
	}
	const struct ariel_asb_header *h = b.hdr;
	g_hbytes = h->header_bytes;
	bool is_v2 = b.version == ARIEL_ASB_VERSION_2;
	printf("[blob] v%u name=%s target=gfx%u%u%x wave%u code=%u B crc=0x%08x vgprs=%u sgprs=%u user_sgprs=%u "
	       "tgid=0x%x block=%ux%ux%u rsrc1=0x%08x rsrc2=0x%08x rsrc3=0x%08x\n",
	       b.version, b.name, h->gfx_major, h->gfx_minor, h->gfx_stepping, b.desc.wave32 ? 32 : 64,
	       h->code_bytes, h->code_crc32, h->vgprs, h->sgprs, h->user_sgprs, h->tgid_mask, h->block[0],
	       h->block[1], h->block[2], h->rsrc1, h->rsrc2, h->rsrc3);
	if (is_v2)
		print_table(&b.desc.abi);

	if (any) {
		/* any version and stage (v3 graphics, v4 resource tables from ariel-shaderc): the blob
		 * parses (done above), every single-bit flip of header and code is refused, and with a
		 * resource table the TABLE32 SGPR takes an address in the 32-bit window and refuses one
		 * outside it */
		const struct ariel_cs_abi *abi = h->stage == ARIEL_ASB_STAGE_COMPUTE ? &b.desc.abi : &b.gfx.abi;
		printf("[blob] any: v%u stage %u, %u user-table entries, %u resource bindings (table %u B)\n", b.version,
		       h->stage, abi->num_user, abi->res.num, abi->res.table_bytes);
		if (abi->res.num) {
			static uint8_t a[ARIEL_CS_MAX_ARG_BYTES];
			uint32_t u[ARIEL_CS_MAX_USER_SGPRS];
			uint64_t in = ((uint64_t)abi->res.address32_hi << 32) | 0x1000u, out = 0x0000000100001000ull;
			unsigned off = 0;
			for (unsigned i = 0; i < abi->num_user; i++)
				if (abi->user[i].kind == ARIEL_CS_USER_TABLE32)
					off = abi->user[i].arg_offset;
			memcpy(a + off, &in, 8);
			bool good = ariel_cs_abi_user(abi, a, abi->arg_bytes, 0, u) > 0 && u[0] == 0x1000u;
			memcpy(a + off, &out, 8);
			bool bad = ariel_cs_abi_user(abi, a, abi->arg_bytes, 0, u) < 0;
			check(good && bad, "TABLE32: an address in the window -> its low half in s0; one outside refused");
		}
		unsigned accepted = 0, n = 0;
		for (size_t bit = 0; bit < (g_hbytes + h->code_bytes) * 8; bit++) {
			size_t byte = bit / 8 < g_hbytes ? bit / 8 : h->code_offset + (bit / 8 - g_hbytes);
			memcpy(g_work, g_orig, g_size);
			((uint8_t *)g_work)[byte] ^= (uint8_t)(1u << (bit % 8));
			struct ariel_shader_blob t;
			accepted += !ariel_shader_blob_parse(g_work, g_size, &t, NULL, 0);
			n++;
		}
		char msg[128];
		snprintf(msg, sizeof msg, "all %u single-bit flips of header and code refused (%u accepted)", n, accepted);
		check(!accepted, msg);
		printf(g_fail ? "[ERROR] %u check(s) failed\n" : "[ok] all checks passed\n", g_fail);
		return g_fail ? 3 : 0;
	}

	struct fill_args args = { .dst = 0x0000123456789ac0ull, .value = 0x5EED1234u };
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	/* Which table corruptions apply: SGPR arguments (u32/addr64 entries) or the HSA kernarg layout. */
	const struct ariel_cs_abi *ab = &b.desc.abi;
	bool hsa_table = ab->num_user == 2 && ab->user[0].kind == ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER &&
			 ab->user[1].kind == ARIEL_CS_USER_KERNARG_PTR;
	if (generic) {
		/* any other v2 blob (hwid, shaderc output, the Phase 4 ALU kernels): structure and
		 * corruption checks only */
		check(is_v2 && ab->num_user >= 2 &&
		      (hsa_table || ((ab->user[0].kind == ARIEL_CS_USER_ADDR64 || ab->user[0].kind == ARIEL_CS_USER_U32) &&
				     ab->user[1].kind == ARIEL_CS_USER_U32)),
		      "generic: v2 blob, table starts with addr64|u32 + u32, or is psb + kernarg "
		      "(the corruptions below rely on it)");
	} else if (!compiled) {
		/* the step 1 description (tests/compute/compute_test.c), written out by hand */
		struct ariel_cs_desc ref = {
			.code = fill_code, .code_bytes = sizeof fill_code, .vgprs = 3, .user_sgprs = 3,
			.tgid_x = true, .tidig_comp_cnt = 0, .block = { 64, 1, 1 }, .wave32 = false,
		};
		uint32_t rr[3];
		ariel_cs_rsrc(&ref, rr);
		bool same = b.desc.code_bytes == ref.code_bytes &&
			    !memcmp(b.desc.code, ref.code, ref.code_bytes) &&
			    b.desc.vgprs == ref.vgprs && b.desc.user_sgprs == ref.user_sgprs &&
			    b.desc.tgid_x == ref.tgid_x && !b.desc.tgid_y && !b.desc.tgid_z &&
			    b.desc.tidig_comp_cnt == ref.tidig_comp_cnt && b.desc.wave32 == ref.wave32 &&
			    !memcmp(b.desc.block, ref.block, sizeof ref.block) &&
			    h->rsrc1 == rr[0] && h->rsrc2 == rr[1] && h->rsrc3 == rr[2];
		printf(same ? "[ok]   blob == the step 1 shader (code, counts, RSRC 0x%08x/0x%08x/0x%08x)\n"
			    : "[FAIL] blob differs from the step 1 shader (RSRC 0x%08x/0x%08x/0x%08x)\n",
		       rr[0], rr[1], rr[2]);
		g_fail += !same;
		if (is_v2) {
			/* the table must reproduce step 1's raw user dwords from the argument block */
			int n = ariel_cs_abi_user(&b.desc.abi, &args, sizeof args, 0, user);
			uint32_t want[3] = { (uint32_t)args.dst, (uint32_t)(args.dst >> 32), args.value };
			check(n == 3 && !memcmp(user, want, sizeof want),
			      "table: s0..s2 = { dst lo, dst hi, value } (the step 1 raw user dwords)");
		}
	} else {
		bool ok = is_v2 && !b.desc.wave32 && h->user_sgprs == 6 && h->tgid_mask == ARIEL_ASB_TGID_X &&
			  h->tidig_comp_cnt == 0 && h->block[0] == 64 && h->block[1] == 1 && h->block[2] == 1 &&
			  h->vgprs == 3 && h->rsrc1 == (cu ? LLVM_RSRC1 & ~RSRC1_WGP_MODE : LLVM_RSRC1) &&
			  h->rsrc2 == LLVM_RSRC2 && h->rsrc3 == 0 && b.desc.abi.arg_bytes == sizeof args &&
			  b.desc.abi.num_user == 2 &&
			  b.desc.abi.user[0].kind == ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER && b.desc.abi.user[0].sgpr == 0 &&
			  b.desc.abi.user[1].kind == ARIEL_CS_USER_KERNARG_PTR && b.desc.abi.user[1].sgpr == 4;
		check(ok, cu ? "LLVM fill, CU mode: kernel descriptor values with WGP_MODE cleared, HSA table"
			     : "LLVM fill: kernel descriptor values (rsrc1 0xe0af0000, rsrc2 0x8c), HSA table");
		uint64_t kva = 0x00000000deadbe00ull;
		int n = ariel_cs_abi_user(&b.desc.abi, &args, sizeof args, kva, user);
		uint32_t want[6] = { 0, 0, 0, 0, (uint32_t)kva, (uint32_t)(kva >> 32) };
		check(n == 6 && !memcmp(user, want, sizeof want),
		      "table: s[0:3] = 0 (no scratch), s[4:5] = kernarg address");
		check(ariel_cs_abi_user(&b.desc.abi, &args, sizeof args - 4, kva, user) < 0,
		      "argument block of the wrong size refused");
		/* the code must start where the kernel starts: s_clause 0x1 (bfa10001, fill_cl.lst) */
		check(b.desc.code[0] == 0xbfa10001u, "code starts with the kernel entry (s_clause 0x1)");
	}

	/* 3. targeted corruptions (both versions) */
	struct ariel_asb_header *w;
	expect_reject("truncated header", 100, g_orig, "too small");
	w = work_hdr(); w->magic ^= 1;                        expect_reject("bad magic", g_size, w, "bad magic");
	w = work_hdr(); w->version = 3;                       expect_reject("future version", g_size, w, "version");
	w = work_hdr(); w->header_bytes += 4;                 expect_reject("header size", g_size, w, "header_bytes");
	w = work_hdr(); w->block[1] = 3;                      expect_reject("block_y flipped (no reseal)", g_size, w, "header CRC");
	/* resealed: what a packer bug would produce, caught by the deeper checks */
	w = work_hdr(); w->stage = 2;                         expect_reject("non-compute stage", g_size, reseal(w), "stage");
	w = work_hdr(); w->flags = 2;                         expect_reject("unknown flag", g_size, reseal(w), "flags");
	w = work_hdr(); w->code_offset = 128;                 expect_reject("unaligned code offset", g_size, reseal(w), "code_offset");
	w = work_hdr(); w->code_bytes += 4;                   expect_reject("code past the end", g_size, reseal(w), "past the end");
	w = work_hdr(); ((uint8_t *)w)[w->code_offset + 5] ^= 0x10;
	                                                      expect_reject("code byte flipped", g_size, w, "code CRC");
	w = work_hdr(); w->rsrc1 ^= 1;                        expect_reject("RSRC1.VGPRS tampered", g_size, reseal(w), "RSRC mismatch");
	w = work_hdr(); w->vgprs += 8;   /* +2 granules */    expect_reject("VGPRs changed, RSRC not", g_size, reseal(w), "RSRC mismatch");
	w = work_hdr(); w->rsrc2 ^= RSRC2_TGID_Y_EN;          expect_reject("RSRC2.TGID_Y_EN set", g_size, reseal(w), "RSRC mismatch");
	/* LDS: v1 refuses any; v2 requires RSRC2.LDS_SIZE to encode the byte count (512-byte granules) */
	w = work_hdr(); w->lds_bytes += ARIEL_CS_LDS_GRANULE; expect_reject("LDS +1 granule, RSRC not", g_size, reseal(w),
								      is_v2 ? "RSRC mismatch" : "v1 blob");
	if (is_v2) {
		w = work_hdr(); w->lds_bytes = ARIEL_CS_MAX_LDS_BYTES + ARIEL_CS_LDS_GRANULE;
		w->rsrc2 = (w->rsrc2 & ~RSRC2_LDS_SIZE(0x1FF)) | RSRC2_LDS_SIZE(w->lds_bytes / ARIEL_CS_LDS_GRANULE);
		                                              expect_reject("LDS over 64 KiB (RSRC agrees)", g_size, reseal(w), "per workgroup");
		/* the encoding rounds up: one byte more inside the same granule is a different but
		 * valid blob (same allocation); one byte past it is not */
		unsigned gr = ARIEL_CS_LDS_GRANULE;
		w = work_hdr();
		if (w->lds_bytes % gr) {
			w->lds_bytes = (w->lds_bytes + gr - 1) / gr * gr;
			expect_accept("LDS rounded up to its granule", g_size, reseal(w));
			w = work_hdr(); w->lds_bytes = (w->lds_bytes + gr - 1) / gr * gr + 1;
			expect_reject("LDS 1 byte past its granule", g_size, reseal(w), "RSRC mismatch");
		} else if (w->lds_bytes) {
			w->lds_bytes += 1;
			expect_reject("LDS 1 byte past its granule", g_size, reseal(w), "RSRC mismatch");
		}
	}
	w = work_hdr(); w->block[0] = 2048;                   expect_reject("workgroup too large", g_size, reseal(w), "threads allowed");
	w = work_hdr(); memset(name_of(w), 'A', 28);          expect_reject("name not terminated", g_size, reseal(w), "NUL");
	expect_reject("unaligned blob pointer", g_size - 1, (const uint8_t *)g_orig + 1, "aligned");
	if (!is_v2) {
		w = work_hdr(); w->user_sgprs = 2;            expect_reject("user SGPRs changed", g_size, reseal(w), "RSRC mismatch");
		w = work_hdr(); w->rsrc1 |= RSRC1_IEEE_MODE;  expect_reject("v1: mode bit not the default", g_size, reseal(w), "RSRC mismatch");
	} else {
		/* the RSRC rule of v2: resource fields from the counts, mode bits only from the list */
		static const struct { uint32_t bit; const char *what; } bad1[] = {
			{ 1u << 6,  "RSRC1.SGPRS (unused on GFX10)" },
			{ 1u << 10, "RSRC1.PRIORITY" },
			{ 1u << 20, "RSRC1.PRIV" },
			{ 1u << 22, "RSRC1.DEBUG_MODE" },
			{ 1u << 24, "RSRC1.BULKY" },
			{ 1u << 25, "RSRC1.CDBG_USER" },
			{ 1u << 26, "RSRC1.FP16_OVFL" },
			{ 1u << 27, "RSRC1 reserved bit 27" },
			{ 1u << 28, "RSRC1 reserved bit 28" },
		};
		for (unsigned i = 0; i < sizeof bad1 / sizeof bad1[0]; i++) {
			w = work_hdr(); w->rsrc1 ^= bad1[i].bit;
			/* SGPRS is a resource field (computed as 0): a mismatch, not an unknown bit */
			expect_reject(bad1[i].what, g_size, reseal(w), i == 0 ? "RSRC mismatch" : "outside the resource");
		}
		static const struct { uint32_t bit; const char *what; } bad2[] = {
			{ RSRC2_SCRATCH_EN,  "RSRC2.SCRATCH_EN" },
			{ 1u << 6,           "RSRC2.TRAP_PRESENT" },
			{ 1u << 10,          "RSRC2.TG_SIZE_EN" },
			{ 1u << 13,          "RSRC2.EXCP_EN_MSB" },
			{ RSRC2_LDS_SIZE(1), "RSRC2.LDS_SIZE" },
			{ 1u << 24,          "RSRC2.EXCP_EN" },
			{ 1u << 31,          "RSRC2 bit 31" },
		};
		for (unsigned i = 0; i < sizeof bad2 / sizeof bad2[0]; i++) {
			w = work_hdr(); w->rsrc2 ^= bad2[i].bit;
			expect_reject(bad2[i].what, g_size, reseal(w), "RSRC mismatch");
		}
		w = work_hdr(); w->rsrc3 = 1;                 expect_reject("RSRC3.SHARED_VGPR_CNT", g_size, reseal(w), "RSRC mismatch");
		/* allowed mode bits: toggling one gives a different, still valid blob. The parser
		 * cannot tell which WGP_MODE the code was compiled for, so it must accept both; the
		 * rule (only the compiler sets it, WGP -> CU only via asb_pack --cu-mode) lives in
		 * the writer (shader.h, tools/asb_pack.py). */
		w = work_hdr(); w->rsrc1 ^= RSRC1_WGP_MODE;   expect_accept("WGP_MODE toggled (allowed)", g_size, reseal(w));
		w = work_hdr(); w->rsrc1 ^= RSRC1_IEEE_MODE;  expect_accept("IEEE_MODE toggled (allowed)", g_size, reseal(w));
		w = work_hdr(); w->rsrc1 ^= RSRC1_FLOAT_MODE(0x0F);
		                                              expect_accept("FLOAT_MODE changed (allowed)", g_size, reseal(w));
		/* the user-SGPR table */
		struct ariel_asb_header_v2 *x;
		w = work_hdr(); w->user_sgprs++; w->rsrc2 += 2;
		                                              expect_reject("user SGPRs > table", g_size, reseal(w), "covers");
		w = work_hdr(); x = v2(w); x->user[0].kind = 10;       /* 9 = START_INSTANCE since instancing */
		                                              expect_reject("unknown user kind", g_size, reseal(w), "unknown kind");
		w = work_hdr(); x = v2(w); x->user[1].sgpr++; expect_reject("gap in the table", g_size, reseal(w), "gap");
		/* With a full table (16 entries) there is no unused entry: user[num_user] would be
		 * past the array (the name field). */
		if (v2((struct ariel_asb_header *)g_orig)->num_user < ARIEL_ASB_MAX_USER) {
			w = work_hdr(); x = v2(w); x->user[x->num_user].kind = ARIEL_CS_USER_U32;
			                                      expect_reject("unused entry not zero", g_size, reseal(w), "unused user entry");
		} else {
			printf("[n/a]  %-30s the table is full (%u entries)\n", "unused entry not zero", ARIEL_ASB_MAX_USER);
		}
		w = work_hdr(); x = v2(w); x->num_user = 0;   expect_reject("empty table", g_size, reseal(w), "entries");
		w = work_hdr(); x = v2(w); x->num_user = 17;  expect_reject("table too long", g_size, reseal(w), "entries");
		w = work_hdr(); x = v2(w); x->reserved = 1;   expect_reject("reserved word set", g_size, reseal(w), "reserved");
		w = work_hdr(); x = v2(w); x->arg_bytes = 6;  expect_reject("argument block size", g_size, reseal(w), "argument block");
		w = work_hdr(); x = v2(w); x->arg_align = 12; expect_reject("argument alignment", g_size, reseal(w), "alignment");
		if (!hsa_table) {
			w = work_hdr(); x = v2(w); x->user[1].arg_offset = (uint16_t)x->arg_bytes;
			                                      expect_reject("argument past the block", g_size, reseal(w), "outside");
			w = work_hdr(); x = v2(w); x->user[0].arg_offset = 2;
			                                      expect_reject("unaligned argument", g_size, reseal(w), "not 4-aligned");
		} else {
			w = work_hdr(); x = v2(w); x->user[1].kind = ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER;
			                                      expect_reject("two private segment buffers", g_size, reseal(w), "more than one");
			w = work_hdr(); x = v2(w); x->user[1].arg_offset = 4;
			                                      expect_reject("arg_offset on kernarg entry", g_size, reseal(w), "takes none");
			w = work_hdr(); x = v2(w); x->arg_bytes = 0;
			                                      expect_reject("kernarg, empty block", g_size, reseal(w), "empty");
		}
	}

	/* 4a. every single-bit flip of the code is refused */
	unsigned code_bits = h->code_bytes * 8, code_accepted = 0;
	for (unsigned bit = 0; bit < code_bits; bit++) {
		w = work_hdr();
		((uint8_t *)w)[w->code_offset + bit / 8] ^= (uint8_t)(1u << (bit % 8));
		if (!ariel_shader_blob_parse(w, g_size, &b, NULL, 0))
			code_accepted++;
	}
	if (code_accepted) {
		printf("[FAIL] %u of %u single-bit code flips accepted\n", code_accepted, code_bits);
		g_fail++;
	} else {
		printf("[ok]   all %u single-bit code flips refused (CRC)\n", code_bits);
	}

	/* 4b. every single-bit flip of the header is refused (header CRC, or a check before it) */
	unsigned hdr_bits = (unsigned)g_hbytes * 8, hdr_accepted = 0, first_acc = 0;
	for (unsigned bit = 0; bit < hdr_bits; bit++) {
		w = work_hdr();
		((uint8_t *)w)[bit / 8] ^= (uint8_t)(1u << (bit % 8));
		if (!ariel_shader_blob_parse(w, g_size, &b, NULL, 0) && !hdr_accepted++)
			first_acc = bit;
	}
	if (hdr_accepted) {
		printf("[FAIL] %u of %u single-bit header flips accepted (first: bit %u)\n",
		       hdr_accepted, hdr_bits, first_acc);
		g_fail++;
	} else {
		printf("[ok]   all %u single-bit header flips refused\n", hdr_bits);
	}

	printf(g_fail ? "[ERROR] %u check(s) failed\n" : "[ok] all blob checks passed\n", g_fail);
	printf("[end] exit code %d\n", g_fail ? 3 : 0);
	return g_fail ? 3 : 0;
}
