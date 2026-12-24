// SPDX-License-Identifier: MIT
/*
 * Project Ariel - .asb v4 (resource tables) and the table API, CPU only.
 *
 *   res_blob_test res_ps.asb res_cs.asb
 *
 * The two blobs are format fixtures (the .json files of tests/graphics/res packed by tools/asb_pack.py): a PS and a
 * compute shader whose metadata declares a resource table. Their code is tri_fs / fill_aco and
 * does NOT read the table: they are never run on the GPU, they only exercise the format.
 *
 * Checks:
 *   - both parse; the layout, the TABLE32 entry and address32_hi arrive in abi.res;
 *   - ariel_blob_check_device(): accepted for a device with the same address32_hi, refused for
 *     another one;
 *   - ariel_cs_abi_user(): a table address in the window gives its low 32 bits in the TABLE32
 *     SGPR; an address outside the window (other high bits) is refused;
 *   - ariel_table_put_*(): each descriptor lands at its binding's offset (an image's FMASK half
 *     zeroed); wrong kind, unknown binding and element out of range are refused;
 *   - targeted corruptions of the v4 header (CRC recomputed so the semantic check is reached),
 *     each refused for its own reason; every single-bit flip of the header refused.
 *
 * Exit codes: 0 ok, 1 setup (files), 3 a check failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/desc.h"
#include "ariel/shader.h"

static unsigned g_fail;

static void check(bool ok, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf(ok ? "[ok]   " : "[FAIL] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	g_fail += !ok;
}

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 0;
	}
	size_t n = fread(buf, 1, max, f);
	fclose(f);
	return n;
}

static void fix_crc(uint32_t *blob)
{
	struct ariel_asb_header_v4 *h = (struct ariel_asb_header_v4 *)blob;
	h->header_crc32 = ariel_crc32(h, sizeof *h - 4);
}

/* One corruption: apply, recompute the CRC, parse; the error must contain 'want'. */
static void corrupt(const uint32_t *orig, size_t size, const char *what, void (*fn)(struct ariel_asb_header_v4 *),
		    const char *want)
{
	static uint32_t b[8192];
	memcpy(b, orig, size);
	fn((struct ariel_asb_header_v4 *)b);
	fix_crc(b);
	struct ariel_shader_blob sb;
	char err[256] = "";
	int e = ariel_shader_blob_parse(b, size, &sb, err, sizeof err);
	check(e && strstr(err, want), "%-34s refused: %s", what, e ? err : "ACCEPTED");
}

static void c_num0(struct ariel_asb_header_v4 *h) { h->num_res = 0; }
static void c_kind(struct ariel_asb_header_v4 *h) { h->res[0].kind = 9; }
static void c_align(struct ariel_asb_header_v4 *h) { h->res[0].offset = 16; }      /* image at 16 */
static void c_overlap(struct ariel_asb_header_v4 *h) { h->res[2].offset = 80; }    /* sampler into buffers */
static void c_outside(struct ariel_asb_header_v4 *h) { h->res[2].offset = 128; }   /* sampler past 128 */
static void c_dup(struct ariel_asb_header_v4 *h) { h->res[2].binding = 0; }
static void c_unused(struct ariel_asb_header_v4 *h) { h->res[5].offset = 16; }
static void c_reserved(struct ariel_asb_header_v4 *h) { h->reserved2 = 1; }
static void c_hi0(struct ariel_asb_header_v4 *h) { h->address32_hi = 0; }
static void c_table_size(struct ariel_asb_header_v4 *h) { h->table_bytes = 120; }
static void c_count0(struct ariel_asb_header_v4 *h) { h->res[1].count = 0; }
static void c_no_t32(struct ariel_asb_header_v4 *h) { h->user[0].kind = ARIEL_CS_USER_U32; }
static void c_t32_misaligned(struct ariel_asb_header_v4 *h) { h->user[0].arg_offset = 4; }
static void c_stage(struct ariel_asb_header_v4 *h) { h->stage = 7; }
static void c_cs_stage_word(struct ariel_asb_header_v4 *h) { h->stage_regs[0] = 1; }

int main(int argc, char **argv)
{
	if (argc != 3) {
		printf("usage: %s res_ps.asb res_cs.asb\n", argv[0]);
		return 1;
	}
	static uint32_t ps_blob[8192], cs_blob[8192];
	size_t ps_size = read_file(argv[1], ps_blob, sizeof ps_blob);
	size_t cs_size = read_file(argv[2], cs_blob, sizeof cs_blob);
	if (!ps_size || !cs_size)
		return 1;

	/* ---- parse ---- */
	struct ariel_shader_blob ps, cs;
	char err[256] = "";
	int e1 = ariel_shader_blob_parse(ps_blob, ps_size, &ps, err, sizeof err);
	check(!e1 && ps.version == 4 && ps.gfx.stage == ARIEL_GFX_STAGE_PS, "PS v4 parses%s%s", e1 ? ": " : "",
	      e1 ? err : "");
	int e2 = ariel_shader_blob_parse(cs_blob, cs_size, &cs, err, sizeof err);
	check(!e2 && cs.version == 4 && cs.hdr->stage == ARIEL_ASB_STAGE_COMPUTE, "compute v4 parses%s%s",
	      e2 ? ": " : "", e2 ? err : "");
	if (e1 || e2)
		return 3;
	const struct ariel_resources *r = &ps.gfx.abi.res;
	check(r->num == 3 && r->table_bytes == 128 && r->address32_hi == 0xffff8000u && r->b[0].binding == 1 &&
	      r->b[0].kind == ARIEL_RES_IMAGE && r->b[1].kind == ARIEL_RES_BUFFER && r->b[1].count == 2 &&
	      r->b[1].offset == 64 && r->b[2].kind == ARIEL_RES_SAMPLER && r->b[2].offset == 96,
	      "PS layout: 3 bindings (image b1 @0, buffer b0 [2] @64, sampler b2 @96), 128 B, address32_hi 0x%08x",
	      r->address32_hi);
	check(ps.gfx.abi.user[0].kind == ARIEL_CS_USER_TABLE32 && ps.gfx.user_sgprs == 5 &&
	      cs.desc.abi.user[0].kind == ARIEL_CS_USER_TABLE32 && cs.desc.abi.res.num == 2,
	      "TABLE32 is s0 in both; PS has 5 user SGPRs; compute layout has 2 bindings");
	check(((const struct ariel_asb_header *)ps_blob)->code_offset == ARIEL_ASB_V4_CODE_OFFSET,
	      "code starts at %u (the v4 header is %zu bytes)", ARIEL_ASB_V4_CODE_OFFSET,
	      sizeof(struct ariel_asb_header_v4));

	/* ---- device check ---- */
	struct ariel_device dev;
	memset(&dev, 0, sizeof dev);
	dev.address32_hi = 0xffff8000u;
	bool d_ok = !ariel_blob_check_device(&ps, &dev, NULL, 0) && !ariel_blob_check_device(&cs, &dev, NULL, 0);
	dev.address32_hi = 0xffff7000u;
	int d_bad = ariel_blob_check_device(&ps, &dev, err, sizeof err);
	check(d_ok && d_bad, "device check: same address32_hi accepted, another refused (%s)", err);

	/* ---- TABLE32 through the argument block ---- */
	struct { uint64_t table; uint32_t c[4]; } args = { 0xffff8000001234c0ull, { 1, 2, 3, 4 } };
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	int n = ariel_cs_abi_user(&ps.gfx.abi, &args, sizeof args, 0, user);
	check(n == 5 && user[0] == 0x001234c0u && user[1] == 1 && user[4] == 4,
	      "argument block -> s0 = 0x%08x (table low 32 bits), s1..s4 = the u32 arguments", user[0]);
	args.table = 0x00000001001234c0ull;
	check(ariel_cs_abi_user(&ps.gfx.abi, &args, sizeof args, 0, user) < 0,
	      "a table address outside the 32-bit window (0x%016llx) is refused", (unsigned long long)args.table);

	/* ---- table writes ---- */
	uint8_t table[128];
	memset(table, 0xEE, sizeof table);
	struct ariel_buffer_desc bd;
	struct ariel_image_desc id;
	struct ariel_sampler_desc sd;
	struct ariel_image_info ii = { .va = 0x100000000ull, .width = 16, .height = 16, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	struct ariel_sampler_info si = { 0 };
	ariel_desc_buffer(&bd, 0x200000000ull, 64);
	ariel_desc_image(&id, &ii, NULL, 0);
	ariel_desc_sampler(&sd, &si, NULL, 0);
	bool w_ok = !ariel_table_put_image(table, r, 1, 0, &id) && !ariel_table_put_buffer(table, r, 0, 1, &bd) &&
		    !ariel_table_put_sampler(table, r, 2, 0, &sd);
	static const uint8_t zero[32];
	bool placed = !memcmp(table, id.dw, 32) && !memcmp(table + 32, zero, 32) && !memcmp(table + 80, bd.dw, 16) &&
		      !memcmp(table + 96, sd.dw, 16) && table[64] == 0xEE && table[112] == 0xEE;
	check(w_ok && placed, "table writes: image @0 (+32 zero FMASK bytes), buffer element 1 @80, sampler @96; "
	      "untouched bytes kept");
	bool refused = ariel_table_put_buffer(table, r, 1, 0, &bd) && ariel_table_put_sampler(table, r, 7, 0, &sd) &&
		       ariel_table_put_buffer(table, r, 0, 2, &bd) && ariel_table_put_image(NULL, r, 1, 0, &id);
	check(refused, "table writes refused: buffer into an image binding, unknown binding 7, element 2 of 2, "
	      "NULL table");

	/* ---- corruptions ---- */
	printf("---- v4 header corruptions (CRC recomputed) ----\n");
	corrupt(ps_blob, ps_size, "no bindings", c_num0, "1..16");
	corrupt(ps_blob, ps_size, "unknown kind", c_kind, "unknown kind");
	corrupt(ps_blob, ps_size, "image at a 16-byte offset", c_align, "not 32-byte aligned");
	corrupt(ps_blob, ps_size, "sampler inside the buffers", c_overlap, "overlap");
	corrupt(ps_blob, ps_size, "sampler past the table", c_outside, "outside the 128-byte table");
	corrupt(ps_blob, ps_size, "binding listed twice", c_dup, "listed twice");
	corrupt(ps_blob, ps_size, "unused binding entry not zero", c_unused, "unused binding entry");
	corrupt(ps_blob, ps_size, "reserved resource word", c_reserved, "reserved resource word");
	corrupt(ps_blob, ps_size, "address32_hi 0", c_hi0, "without address32_hi");
	corrupt(ps_blob, ps_size, "table size not a multiple of 16", c_table_size, "multiple of 16");
	corrupt(ps_blob, ps_size, "count 0", c_count0, "count 0");
	corrupt(ps_blob, ps_size, "TABLE32 turned into u32", c_no_t32, "no TABLE32 entry");
	corrupt(ps_blob, ps_size, "table address not 8-aligned", c_t32_misaligned, "not 8-aligned");
	corrupt(ps_blob, ps_size, "unknown stage", c_stage, "in a v4 blob");
	corrupt(cs_blob, cs_size, "compute with a stage word", c_cs_stage_word, "must be 0 for compute");

	/* every single-bit flip of the header (CRC not fixed) */
	static uint32_t b[8192];
	unsigned flips = 0, accepted = 0;
	for (unsigned bit = 0; bit < sizeof(struct ariel_asb_header_v4) * 8; bit++) {
		memcpy(b, ps_blob, ps_size);
		((uint8_t *)b)[bit / 8] ^= (uint8_t)(1u << (bit % 8));
		struct ariel_shader_blob sb;
		accepted += !ariel_shader_blob_parse(b, ps_size, &sb, NULL, 0);
		flips++;
	}
	check(!accepted, "all %u single-bit header flips refused (%u accepted)", flips, accepted);

	printf(g_fail ? "[FAIL] %u check(s) failed\n" : "[ok] all checks passed\n", g_fail);
	return g_fail ? 3 : 0;
}
