// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 1: graphics shader blob checks (.asb v3 / v5 / v6), CPU only.
 *
 *   gfx_blob_test tri_vs_legacy.asb tri_fs.asb cube_vs_legacy.asb compute.asb \
 *                 tri_vs.asb cube_vs.asb cube_vs_radv.asb cube_vs_ps5v.asb
 *
 * Sections 1 to 5 are about the legacy vertex shaders (NAME_legacy.asb, the Phase 3 bring-up path)
 * and the PS; section 6 about the NGG ones (.asb v6, sdk/PROPOSAL-ngg.md).
 *
 * 1. Both blobs parse as what they are: the VS and PS of the triangle, with RSRC1/2 equal to
 *    values computed here by hand from Mesa gfx10.json (not by the loader's own function):
 *      VS  RSRC1 = VGPRS (8 - 1) / 4 = 1 | FLOAT_MODE 0xc0 << 12 | DX10_CLAMP (21)
 *                  | MEM_ORDERED (27, VS position) | VGPR_COMP_CNT 0          = 0x082c0001
 *          RSRC2 = USER_SGPR 7 << 1 (the base vertex + 6 push dwords)         = 0x0000000e
 *    Since Phase 3 step 5 the triangle's VS reads gl_VertexIndex through the base vertex SGPR
 *    (VERTEX_OFFSET in s0), so it is a v5 blob without attributes.
 *      PS  RSRC1 = VGPRS (4 - 1) / 4 = 0 | 0xc0 << 12 | DX10_CLAMP | MEM_ORDERED (25, PS) = 0x022c0000
 *          RSRC2 = USER_SGPR 4 << 1                                            = 0x00000008
 *    and the stage words (VS: 1 position, 0 params; PS: SPI_PS_INPUT_ENA = ADDR = 0x80
 *    LINE_STIPPLE_TEX, COL_FORMAT 0x4 FP16_ABGR on MRT0).
 * 2. Targeted corruptions, header re-sealed so they reach the deeper checks: each must be
 *    refused, for the right reason.
 * 3. Every single-bit flip of the code and of the header is refused.
 * 4. The cube's VS (v5, Phase 3 step 5): its vertex layout read back exactly (binding 0 stride 20,
 *    location 0 GFX10_FORMAT_32_32_32_FLOAT (74) at 0, location 1 32_32_FLOAT (64) at 12), its user
 *    table (VB_TABLE32 s0 at argument 0, VERTEX_OFFSET s1, TABLE32 s2 at 8), and corruptions of the
 *    vertex section, each refused for its reason.
 * 5. A compute blob (v2) still parses as compute: v3 did not break v1/v2.
 * 6. The NGG vertex shaders: tri_vs.asb (v6) read back with RSRC1_GS / RSRC2_GS and its ten NGG
 *    registers computed by hand; corruptions of the NGG section, each refused for its reason; other
 *    consistent subgroup sizes accepted; every single-bit flip refused; the cube in the default, in
 *    RADV's configuration and with the PS5's other values.
 *
 * Exit codes: 0 ok, 1 setup (file), 3 a check failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "ariel/shader.h"

#define MAX_BLOB  (16u << 10)

static uint32_t g_orig[MAX_BLOB / 4], g_work[MAX_BLOB / 4];
static size_t g_size;
static unsigned g_fail;

static void check(bool ok, const char *what)
{
	printf(ok ? "[ok]   %s\n" : "[FAIL] %s\n", what);
	g_fail += !ok;
}

static void checkf(bool ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void checkf(bool ok, const char *fmt, ...)
{
	char what[640];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(what, sizeof what, fmt, ap);
	va_end(ap);
	check(ok, what);
}

static size_t load(const char *path, uint32_t *buf)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 0;
	}
	size_t n = fread(buf, 1, MAX_BLOB, f);
	fclose(f);
	return n;
}

static struct ariel_asb_header_v3 *work(void)
{
	memcpy(g_work, g_orig, g_size);
	return (struct ariel_asb_header_v3 *)g_work;
}

/* The header CRC is the last dword of the header, whatever its version (v3 240, v5 512 bytes). */
static const void *reseal(void *w)
{
	uint32_t hb = ((struct ariel_asb_header_v3 *)w)->header_bytes;
	uint32_t crc = ariel_crc32(w, hb - 4);
	memcpy((uint8_t *)w + hb - 4, &crc, 4);
	return w;
}

static void expect_reject(const char *what, const void *blob, const char *reason)
{
	struct ariel_shader_blob b;
	char err[256] = "";
	if (!ariel_shader_blob_parse(blob, g_size, &b, err, sizeof err)) {
		printf("[FAIL] %-34s accepted (must be refused)\n", what);
		g_fail++;
	} else if (!strstr(err, reason)) {
		printf("[FAIL] %-34s refused for the wrong reason: %s\n", what, err);
		g_fail++;
	} else {
		printf("[ok]   %-34s refused: %s\n", what, err);
	}
}

static void bit_flips(void)
{
	struct ariel_shader_blob b;
	const struct ariel_asb_header_v3 *h = (const void *)g_orig;
	unsigned bits = h->code_bytes * 8, acc = 0;
	for (unsigned i = 0; i < bits; i++) {
		struct ariel_asb_header_v3 *w = work();
		((uint8_t *)w)[h->code_offset + i / 8] ^= (uint8_t)(1u << (i % 8));
		acc += !ariel_shader_blob_parse(w, g_size, &b, NULL, 0);
	}
	char what[96];
	snprintf(what, sizeof what, "all %u single-bit code flips refused (%u accepted)", bits, acc);
	check(!acc, what);
	bits = h->header_bytes * 8, acc = 0;
	for (unsigned i = 0; i < bits; i++) {
		struct ariel_asb_header_v3 *w = work();
		((uint8_t *)w)[i / 8] ^= (uint8_t)(1u << (i % 8));
		acc += !ariel_shader_blob_parse(w, g_size, &b, NULL, 0);
	}
	snprintf(what, sizeof what, "all %u single-bit header flips refused (%u accepted)", bits, acc);
	check(!acc, what);
}

static void test_vs(const char *path)
{
	printf("--- VS %s\n", path);
	g_size = load(path, g_orig);
	struct ariel_shader_blob b;
	char err[256] = "";
	bool ok = g_size && !ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err);
	check(ok, ok ? "parses" : err);
	if (!ok)
		return;
	const struct ariel_gfx_shader_desc *d = &b.gfx;
	check(b.version == 5 && d->stage == ARIEL_GFX_STAGE_VS && d->hw_stage == ARIEL_VS_HW_LEGACY &&
	      !strcmp(b.name, "tri_vs_legacy"), "v5, stage VS, hardware stage legacy, name tri_vs_legacy");
	check(b.hdr->rsrc1 == 0x082c0001u && b.hdr->rsrc2 == 0x0000000eu,
	      "RSRC1/2 = 0x082c0001 / 0x0000000e (computed by hand from gfx10.json)");
	check(d->vgprs == 8 && d->user_sgprs == 7 && d->abi.num_user == 7 && d->abi.arg_bytes == 24 &&
	      d->abi.user[0].kind == ARIEL_CS_USER_VERTEX_OFFSET && d->abi.user[0].sgpr == 0 && !d->abi.user[0].arg_offset &&
	      d->abi.user[1].kind == ARIEL_CS_USER_U32 && d->abi.user[1].sgpr == 1 && !d->abi.user[1].arg_offset,
	      "8 VGPRs, 7 user SGPRs: s0 VERTEX_OFFSET, s1..s6 u32 from a 24-byte argument block");
	check(!d->vi.num_attribs && !d->vi.num_bindings && !d->vi.address32_hi && !d->abi.vb_address32_hi,
	      "no vertex attributes, no vertex buffer table");
	check(d->vgpr_comp_cnt == 0 && d->pos_exports == 1 && d->param_exports == 0,
	      "VGPR_COMP_CNT 0, 1 position export, 0 parameter exports");

	struct ariel_asb_header_v3 *w;
	w = work(); w->stage_regs[0] = 4;              expect_reject("VGPR_COMP_CNT 4", reseal(w), "VGPR_COMP_CNT 4");
	w = work(); w->stage_regs[1] = 0;              expect_reject("no position export", reseal(w), "position exports");
	w = work(); w->stage_regs[1] = 2;              expect_reject("two position exports", reseal(w), "position exports");
	/* Phase 3 step 4a: word 3 = the parameter location mask; its popcount must be the count */
	w = work(); w->stage_regs[2] = 1;              expect_reject("one parameter export, no location", reseal(w), "param_exports is 1");
	w = work(); w->stage_regs[3] = 1;              expect_reject("a location, no parameter export", reseal(w), "param_exports is 0");
	w = work(); w->stage_regs[2] = 33; w->stage_regs[3] = ~0u;
	                                               expect_reject("33 parameter exports", reseal(w), "at most 32");
	w = work(); w->stage_regs[4] = 1;              expect_reject("stage word 4 set", reseal(w), "stage word 4");
	{       /* two parameters at locations 0 and 5: a valid VS with varyings */
		struct ariel_shader_blob b2;
		w = work(); w->stage_regs[2] = 2; w->stage_regs[3] = 0x21;
		bool acc = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(acc && b2.gfx.param_exports == 2 && b2.gfx.param_mask == 0x21,
		      "2 parameter exports at locations 0 and 5: accepted, mask kept");
	}
	w = work(); w->stage = ARIEL_ASB_STAGE_PS;     expect_reject("VS relabelled as PS", reseal(w), "vertex shaders only");
	w = work(); w->stage = ARIEL_ASB_STAGE_COMPUTE; expect_reject("VS relabelled as compute", reseal(w), "vertex shaders only");
	w = work(); w->stage = 4;                      expect_reject("stage 4 (GS)", reseal(w), "stage 4");
	w = work(); w->block[0] = 64;                  expect_reject("workgroup size in a VS", reseal(w), "compute fields");
	w = work(); w->lds_bytes = 512;                expect_reject("LDS in a VS", reseal(w), "compute fields");
	w = work(); w->flags = ARIEL_ASB_FLAG_WAVE32;  expect_reject("wave32", reseal(w), "wave32");
	w = work(); w->rsrc1 += 1;                     expect_reject("RSRC1.VGPRS + 1", reseal(w), "RSRC mismatch");
	w = work(); w->vgprs = 12;                     expect_reject("VGPR count changed", reseal(w), "RSRC mismatch");
	w = work(); w->rsrc1 |= 1u << 29;              expect_reject("WGP_MODE (no such VS field)", reseal(w), "outside the resource fields");
	w = work(); w->rsrc1 = (w->rsrc1 & ~VS_RSRC1_MEM_ORDERED) | (1u << 30);
	                                               expect_reject("MEM_ORDERED at the compute bit", reseal(w), "outside the resource fields");
	{       /* an allowed mode bit toggled: a different, still valid blob (as for compute) */
		struct ariel_shader_blob b2;
		w = work(); w->rsrc1 ^= VS_RSRC1_MEM_ORDERED;
		bool acc = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(acc && !(b2.gfx.mode & VS_RSRC1_MEM_ORDERED), "MEM_ORDERED cleared (allowed mode bit): accepted");
	}
	w = work(); w->rsrc2 += 2;                     expect_reject("RSRC2.USER_SGPR + 1", reseal(w), "RSRC mismatch");
	/* s[1:2] as one KERNARG_PTR entry, the other entries unchanged: a valid table shape
	 * (ariel_cs_abi_check passes), so only the graphics kind rule can refuse it */
	w = work(); w->user[1] = (struct ariel_asb_user){ ARIEL_CS_USER_KERNARG_PTR, 1, 0 };
	memmove(&w->user[2], &w->user[3], 4 * sizeof w->user[0]);
	memset(&w->user[6], 0, sizeof w->user[0]); w->num_user = 6;
	                                               expect_reject("kernarg entry in a VS", reseal(w), "kind 2");
	/* Phase 3 step 5: the base vertex entry and the v5 rules */
	w = work(); w->user[0] = (struct ariel_asb_user){ ARIEL_CS_USER_U32, 0, 0 };
	                                               expect_reject("v5 without a VERTEX_OFFSET", reseal(w), "v5 blob without");
	w = work(); w->user[1] = (struct ariel_asb_user){ ARIEL_CS_USER_VERTEX_OFFSET, 1, 0 };
	                                               expect_reject("two VERTEX_OFFSET entries", reseal(w), "more than one");
	w = work(); w->user[0] = (struct ariel_asb_user){ ARIEL_CS_USER_VERTEX_OFFSET, 0, 4 };
	                                               expect_reject("VERTEX_OFFSET with an argument", reseal(w), "kind that takes none");
	w = work(); w->user[0] = (struct ariel_asb_user){ ARIEL_CS_USER_VB_TABLE32, 0, 0 };
	                                               expect_reject("VB_TABLE32 without a layout", reseal(w), "no vertex table address32_hi");
	w = work(); w->version = ARIEL_ASB_VERSION_4;  expect_reject("v5 header labelled v4", reseal(w), "header_bytes");
	w = work(); w->num_user = 0; memset(w->user, 0, sizeof w->user);
	                                               expect_reject("user SGPRs without a table", reseal(w), "no user-SGPR table");
	w = work(); w->stage_regs[0] = 3; w->rsrc1 |= VS_RSRC1_VGPR_COMP_CNT(3); w->vgprs = 3;
	w->rsrc1 &= ~RSRC1_VGPRS(0x3F);                expect_reject("VGPR_COMP_CNT 3 with 3 VGPRs", reseal(w), "input VGPRs");
	/* the NGG entry and the NGG mode bit belong to a v6 blob */
	w = work(); w->user[6] = (struct ariel_asb_user){ ARIEL_CS_USER_NGG_LDS_LAYOUT, 6, 0 };
	                                               expect_reject("NGG_LDS_LAYOUT in a legacy VS", reseal(w), "kind 8");
	w = work(); w->version = ARIEL_ASB_VERSION_6;  expect_reject("v5 header labelled v6", reseal(w), "header_bytes");
	bit_flips();
}

/* The cube's VS: a v5 blob with attributes (Phase 3 step 5). */
static void test_cube(const char *path)
{
	printf("--- VS %s (v5, vertex input)\n", path);
	g_size = load(path, g_orig);
	struct ariel_shader_blob b;
	char err[256] = "";
	bool ok = g_size && !ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err);
	check(ok, ok ? "parses" : err);
	if (!ok)
		return;
	const struct ariel_gfx_shader_desc *d = &b.gfx;
	const struct ariel_vertex_layout *l = &d->vi;
	check(b.version == 5 && b.hdr->header_bytes == 512 && b.hdr->code_offset == 512 && !strcmp(b.name, "cube_vs_legacy"),
	      "v5, 512-byte header, code at 512, name cube_vs_legacy");
	/* the attribute dwords by hand: binding | format << 5 | offset << 14 | location << 27 */
	check(l->address32_hi == 0xffff8000u && l->num_bindings == 1 && l->num_attribs == 2 && l->stride[0] == 20 &&
	      l->attrib[0] == (0u | 74u << 5 | 0u << 14 | 0u << 27) && l->attrib[1] == (0u | 64u << 5 | 12u << 14 | 1u << 27),
	      "layout: binding 0 stride 20; location 0 = 0x940, location 1 = 0x08030800 (32_32_32 / 32_32 FLOAT at 0 / 12)");
	const struct ariel_cs_user *u = d->abi.user;
	check(d->user_sgprs == 3 && d->abi.num_user == 3 && d->abi.arg_bytes == 16 && d->abi.arg_align == 8 &&
	      u[0].kind == ARIEL_CS_USER_VB_TABLE32 && u[0].sgpr == 0 && u[0].arg_offset == 0 &&
	      u[1].kind == ARIEL_CS_USER_VERTEX_OFFSET && u[1].sgpr == 1 &&
	      u[2].kind == ARIEL_CS_USER_TABLE32 && u[2].sgpr == 2 && u[2].arg_offset == 8 &&
	      d->abi.vb_address32_hi == 0xffff8000u && d->abi.res.num == 1 && d->abi.res.b[0].binding == 2,
	      "user table: s0 VB_TABLE32 @0, s1 VERTEX_OFFSET, s2 TABLE32 @8 (UBO binding 2); 16-byte block");
	check(ariel_vertex_format_bytes(74) == 12 && ariel_vertex_format_bytes(64) == 8 && ariel_vertex_format_bytes(22) == 4 &&
	      ariel_vertex_format_bytes(77) == 16 && !ariel_vertex_format_bytes(65) && !ariel_vertex_format_bytes(71),
	      "format sizes: 74 -> 12, 64 -> 8, 22 -> 4, 77 -> 16; 65 and 71 (not 32-bit-channel formats) -> 0");

	struct ariel_asb_header_v5 *w;
	struct ariel_shader_blob b2;
#define W() (w = (struct ariel_asb_header_v5 *)(void *)work())
	W(); w->stride[0] = 16;                        expect_reject("stride 16 < uv end 20", reseal(w), "inside the 16-byte stride");
	W(); w->stride[0] = 22;                        expect_reject("stride 22", reseal(w), "a multiple of 4");
	W(); w->stride[0] = 2052;                      expect_reject("stride 2052", reseal(w), "at most 2048");
	W(); w->attrib[1] = ARIEL_VS_ATTRIB(0, 64, 14, 1); expect_reject("uv at offset 14", reseal(w), "offset 14");
	W(); w->attrib[1] = ARIEL_VS_ATTRIB(0, 65, 12, 1); expect_reject("format 65 (32_32 not a pair here)", reseal(w), "GFX10 format 65");
	W(); w->attrib[1] = ARIEL_VS_ATTRIB(0, 64, 12, 0); expect_reject("location 0 twice", reseal(w), "unique and ascending");
	W(); w->attrib[1] = ARIEL_VS_ATTRIB(1, 64, 12, 1); expect_reject("binding 1 of 1", reseal(w), "binding 1 of 1");
	W(); w->attrib[1] |= ARIEL_VS_ATTRIB_INSTANCE;  expect_reject("bit 26 (per instance) without a start instance", reseal(w), "without a START_INSTANCE entry");
	W(); w->num_bindings = 2; w->stride[1] = 8;     expect_reject("binding 1 without an attribute", reseal(w), "has no attribute");
	W(); w->num_attribs = 1;                       expect_reject("an attribute entry left after the count", reseal(w), "unused vertex attribute");
	W(); w->vi_address32_hi = 0;                   expect_reject("no vertex address32_hi", reseal(w), "without bindings or address32_hi");
	{       /* another window: a valid blob, refused by the device check (the board's is 0xffff8000) */
		struct ariel_device dev;
		memset(&dev, 0, sizeof dev);
		dev.address32_hi = 0xffff8000u;
		char e2[256] = "";
		W(); w->vi_address32_hi = 0xffff0000u;
		bool parsed = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		bool refused = parsed && ariel_blob_check_device(&b2, &dev, e2, sizeof e2) && strstr(e2, "vertex buffer table");
		check(refused, refused ? "vertex address32_hi 0xffff0000: parses, refused by the device check (0xffff8000)"
				       : "vertex address32_hi 0xffff0000 not refused by the device check");
		bool same = !ariel_blob_check_device(&b, &dev, NULL, 0);
		check(same, "the original passes the device check");
	}
	W(); w->reserved3 = 1;                         expect_reject("v4 CRC position not 0", reseal(w), "reserved words");
	W(); w->reserved5[2] = 1;                      expect_reject("reserved vertex word", reseal(w), "reserved words");
	W(); w->num_attribs = 0; w->attrib[0] = w->attrib[1] = 0;
	                                               expect_reject("attributes removed, VB_TABLE32 kept", reseal(w), "bindings or address32_hi without");
	W(); w->user[1].kind = ARIEL_CS_USER_U32;      expect_reject("attributes without VERTEX_OFFSET", reseal(w), "without a VERTEX_OFFSET");
	W(); w->user[0].arg_offset = 4;                expect_reject("vertex table address not 8-aligned", reseal(w), "not 8-aligned");
	{       /* stride 24 (the code does not depend on it): a different, still valid blob */
		W(); w->stride[0] = 24;
		bool acc = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(acc && b2.gfx.vi.stride[0] == 24, "stride 24: accepted, stride kept");
	}
#undef W
	bit_flips();
}


/* A vertex shader on the NGG path: a v6 blob (sdk/PROPOSAL-ngg.md). 'tri' = tri_vs.asb, the default
 * configuration (64 vertices / primitives per subgroup, CU mode: the PS5's). Values by hand from
 * Mesa gfx10.json:
 *   RSRC1_GS = VGPRS (12 - 1) / 4 = 2 | FLOAT_MODE 0xc0 << 12 | DX10_CLAMP (21) | MEM_ORDERED (25,
 *              the GS position) | GS_VGPR_COMP_CNT 0 << 29; no WGP_MODE (27): CU mode  = 0x022c0002
 *   RSRC2_GS = USER_SGPR 8 << 1 (base vertex, 6 push dwords, ngg_lds_layout) | ES_VGPR_COMP_CNT 0
 *              << 16; LDS_SIZE 0                                                         = 0x00000010
 *   VGT_SHADER_STAGES_EN = ES_EN 2 << 3 | PRIMGEN_EN (13) | MAX_PRIMGRP_IN_WAVE 2 << 15 |
 *              PRIMGEN_PASSTHRU_EN (25)                                                  = 0x02012010
 *   VGT_GS_ONCHIP_CNTL = 64 | 64 << 11 | 64 << 22 = 0x10020040; GE_MAX_OUTPUT_PER_SUBGROUP 64
 *   GE_CNTL = PRIM_GRP_SIZE 64 | VERT_GRP_SIZE (64 - 5) << 9                              = 0x00007640
 *   GE_PC_ALLOC, RSRC4_GS = 0, 0: the device's registers, filled by the loader (ariel_vs_init();
 *              the JSON keeps RADV's 0x1ff / 0x0018ffff; sdk/PROPOSAL-ngg-late-alloc.md 2A) */
static void test_ngg(const char *tri, const char *cube, const char *cube_radv, const char *cube_ps5v)
{
	printf("--- VS %s (v6, the NGG path)\n", tri);
	g_size = load(tri, g_orig);
	struct ariel_shader_blob b, b2;
	char err[256] = "";
	bool ok = g_size && !ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err);
	check(ok, ok ? "parses" : err);
	if (!ok)
		return;
	const struct ariel_gfx_shader_desc *d = &b.gfx;
	const struct ariel_cs_user *u = d->abi.user;
	check(b.version == 6 && b.hdr->header_bytes == 576 && b.hdr->code_offset == 768 && !strcmp(b.name, "tri_vs") &&
	      d->stage == ARIEL_GFX_STAGE_VS && d->hw_stage == ARIEL_VS_HW_NGG,
	      "v6, 576-byte header, code at 768, stage VS, hardware stage NGG, name tri_vs");
	check(b.hdr->rsrc1 == 0x022c0002u && b.hdr->rsrc2 == 0x00000010u,
	      "RSRC1_GS / RSRC2_GS = 0x022c0002 / 0x00000010 (computed by hand from gfx10.json; CU mode)");
	check(d->vgprs == 12 && d->user_sgprs == 8 && d->abi.num_user == 8 && d->abi.arg_bytes == 24 &&
	      u[0].kind == ARIEL_CS_USER_VERTEX_OFFSET && u[0].sgpr == 0 && u[1].kind == ARIEL_CS_USER_U32 &&
	      u[6].kind == ARIEL_CS_USER_U32 && u[6].arg_offset == 20 && u[7].kind == ARIEL_CS_USER_NGG_LDS_LAYOUT &&
	      u[7].sgpr == 7 && !u[7].arg_offset && d->vgpr_comp_cnt == 0 && d->es_vgpr_comp_cnt == 0,
	      "12 VGPRs, 8 user SGPRs from s8: VERTEX_OFFSET, 6 u32 from a 24-byte block, NGG_LDS_LAYOUT last; "
	      "GS / ES VGPR_COMP_CNT 0 / 0");
	const uint32_t *r = d->ngg;
	checkf(r[ARIEL_NGG_VGT_SHADER_STAGES_EN] == 0x02012010u && r[ARIEL_NGG_GE_CNTL] == 0x00007640u &&
	      r[ARIEL_NGG_VGT_GS_ONCHIP_CNTL] == 0x10020040u && r[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP] == 0x40u &&
	      r[ARIEL_NGG_GE_NGG_SUBGRP_CNTL] == 1u && r[ARIEL_NGG_VGT_GS_INSTANCE_CNT] == 4u &&
	      r[ARIEL_NGG_SPI_SHADER_IDX_FORMAT] == 1u && r[ARIEL_NGG_VGT_PRIMITIVEID_EN] == 0u &&
	      r[ARIEL_NGG_GE_PC_ALLOC] == 0u && r[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS] == 0u,
	      "NGG registers: STAGES_EN 0x%08x, GE_CNTL 0x%08x, ONCHIP 0x%08x, MAX_OUTPUT 0x%x, SUBGRP %u, INSTANCE_CNT %u, "
	      "IDX_FORMAT %u, PRIMITIVEID_EN %u, GE_PC_ALLOC 0x%x, RSRC4_GS 0x%08x (by hand: 0x02012010, 0x00007640, "
	      "0x10020040, 0x40, 1, 4, 1, 0, 0, 0)", r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9]);

	struct ariel_asb_header_v6 *w;
#define W() (w = (struct ariel_asb_header_v6 *)(void *)work())
#define N(i) w->ngg[ARIEL_NGG_##i]
	W(); w->hw_stage = ARIEL_VS_HW_LEGACY;         expect_reject("hardware stage 0 in a v6 blob", reseal(w), "hardware stage 0");
	W(); w->hw_stage = 2;                          expect_reject("hardware stage 2", reseal(w), "hardware stage 2");
	W(); w->user_sgpr_base = 0;                    expect_reject("user SGPR base 0", reseal(w), "user SGPR base 0");
	W(); w->reserved6 = 1;                         expect_reject("v5 CRC position not 0", reseal(w), "reserved words of the NGG section");
	W(); w->reserved7 = 1;                         expect_reject("reserved NGG word", reseal(w), "reserved words of the NGG section");
	W(); w->reserved8 = 1;                         expect_reject("reserved word after the registers", reseal(w), "reserved words of the NGG section");
	W(); N(VGT_SHADER_STAGES_EN) &= ~(1u << 25);   expect_reject("PRIMGEN_PASSTHRU_EN cleared", reseal(w), "VGT_SHADER_STAGES_EN");
	W(); N(VGT_SHADER_STAGES_EN) |= 1u << 22;      expect_reject("GS_W32_EN (wave32)", reseal(w), "VGT_SHADER_STAGES_EN");
	W(); N(VGT_SHADER_STAGES_EN) |= 1u << 5;       expect_reject("GS_EN (a geometry shader)", reseal(w), "VGT_SHADER_STAGES_EN");
	W(); N(VGT_GS_ONCHIP_CNTL) = 25u | 25u << 11 | 25u << 22;
	                                               expect_reject("25 vertices per subgroup", reseal(w), "VGT_GS_ONCHIP_CNTL");
	W(); N(VGT_GS_ONCHIP_CNTL) = 257u | 257u << 11 | 257u << 22;
	                                               expect_reject("257 vertices per subgroup", reseal(w), "VGT_GS_ONCHIP_CNTL");
	W(); N(VGT_GS_ONCHIP_CNTL) = 64u | 65u << 11 | 65u << 22;
	                                               expect_reject("more primitives than vertices", reseal(w), "VGT_GS_ONCHIP_CNTL");
	W(); N(VGT_GS_ONCHIP_CNTL) = 64u | 21u << 11 | 21u << 22;
	                                               expect_reject("64 vertices for 21 primitives", reseal(w), "VGT_GS_ONCHIP_CNTL");
	W(); N(VGT_GS_ONCHIP_CNTL) = 64u | 64u << 11 | 128u << 22;
	                                               expect_reject("two GS instances' primitives", reseal(w), "VGT_GS_ONCHIP_CNTL");
	W(); N(GE_MAX_OUTPUT_PER_SUBGROUP) = 128;      expect_reject("128 output vertices for 64", reseal(w), "GE_MAX_OUTPUT_PER_SUBGROUP");
	W(); N(GE_NGG_SUBGRP_CNTL) = 2;                expect_reject("PRIM_AMP_FACTOR 2", reseal(w), "GE_NGG_SUBGRP_CNTL");
	W(); N(VGT_GS_INSTANCE_CNT) |= 1;              expect_reject("GS instancing enabled", reseal(w), "VGT_GS_INSTANCE_CNT");
	W(); N(VGT_GS_INSTANCE_CNT) |= 1u << 31;       expect_reject("EN_MAX_VERT_OUT_PER_GS_INSTANCE", reseal(w), "VGT_GS_INSTANCE_CNT");
	W(); N(SPI_SHADER_IDX_FORMAT) = 2;             expect_reject("IDX0 2COMP", reseal(w), "SPI_SHADER_IDX_FORMAT");
	W(); N(VGT_PRIMITIVEID_EN) = 1;                expect_reject("primitive id enabled", reseal(w), "VGT_PRIMITIVEID_EN");
	W(); N(GE_CNTL) = 64u | 64u << 9;              expect_reject("VERT_GRP_SIZE 64 (the GFX10 workaround dropped)", reseal(w), "GE_CNTL");
	W(); N(GE_CNTL) = 128u | 59u << 9;             expect_reject("PRIM_GRP_SIZE 128 for 64 primitives", reseal(w), "GE_CNTL");
	W(); N(GE_CNTL) |= 1u << 18;                   expect_reject("BREAK_WAVE_AT_EOI", reseal(w), "GE_CNTL");
	W(); N(GE_PC_ALLOC) = 0x1ffu;                  expect_reject("GE_PC_ALLOC 0x1ff (a device value in the blob)", reseal(w), "must be 0");
	W(); N(SPI_SHADER_PGM_RSRC4_GS) = 0x0018ffffu; expect_reject("RSRC4_GS 0x0018ffff (a device value in the blob)", reseal(w), "must be 0");
	W(); N(SPI_SHADER_PGM_RSRC4_GS) = 0xffffu;     expect_reject("RSRC4_GS CU_EN only", reseal(w), "must be 0");
	W(); w->es_vgpr_comp_cnt = 4;                  expect_reject("ES_VGPR_COMP_CNT 4", reseal(w), "ES_VGPR_COMP_CNT 4");
	W(); w->es_vgpr_comp_cnt = 1;                  expect_reject("ES_VGPR_COMP_CNT 1, RSRC2 unchanged", reseal(w), "RSRC mismatch");
	W(); w->stage_regs[0] = 1;                     expect_reject("GS_VGPR_COMP_CNT 1, RSRC1 unchanged", reseal(w), "RSRC mismatch");
	W(); w->rsrc2 |= 1u << 19;                     expect_reject("LDS_SIZE 1 (no LDS in a passthrough VS)", reseal(w), "RSRC mismatch");
	W(); w->rsrc2 |= 1u << 18;                     expect_reject("OC_LDS_EN", reseal(w), "RSRC mismatch");
	W(); w->rsrc1 |= 1u << 24;                     expect_reject("CU_GROUP_ENABLE", reseal(w), "outside the resource fields");
	W(); w->rsrc1 |= VS_RSRC1_FWD_PROGRESS;        expect_reject("bit 28 (the legacy VS's FWD_PROGRESS: no field here)", reseal(w), "outside the resource fields");
	W(); w->user[7].kind = ARIEL_CS_USER_U32;      expect_reject("no NGG_LDS_LAYOUT entry", reseal(w), "exactly one NGG_LDS_LAYOUT");
	W(); w->user[6].kind = ARIEL_CS_USER_NGG_LDS_LAYOUT; w->user[6].arg_offset = 0;
	                                               expect_reject("two NGG_LDS_LAYOUT entries", reseal(w), "more than one");
	W(); w->user[7].arg_offset = 4;                expect_reject("NGG_LDS_LAYOUT with an argument", reseal(w), "kind that takes none");
	W(); w->version = ARIEL_ASB_VERSION_5;         expect_reject("v6 header labelled v5", reseal(w), "header_bytes");
	W(); w->stage = ARIEL_ASB_STAGE_PS;            expect_reject("NGG VS relabelled as PS", reseal(w), "vertex shaders only");
	W(); w->vgprs = 5; w->rsrc1 = (w->rsrc1 & ~RSRC1_VGPRS(0x3F)) | RSRC1_VGPRS(1);
	                                               expect_reject("5 VGPRs (VertexID is v5)", reseal(w), "VertexID in v5");
	{       /* the mode bit is the compiler's: either value is a valid blob (shader.h, WGP_MODE) */
		W(); w->rsrc1 |= GS_RSRC1_WGP_MODE;
		bool acc = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(acc && (b2.gfx.mode & GS_RSRC1_WGP_MODE), "WGP_MODE set (an allowed NGG mode bit): accepted, kept");
	}
	{       /* other consistent subgroup sizes are valid blobs: a converted title brings its own */
		W(); N(VGT_GS_ONCHIP_CNTL) = 128u | 128u << 11 | 128u << 22; N(GE_MAX_OUTPUT_PER_SUBGROUP) = 128;
		N(GE_CNTL) = 128u | 123u << 9;
		bool a128 = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		W(); N(VGT_GS_ONCHIP_CNTL) = 256u | 256u << 11 | 256u << 22; N(GE_MAX_OUTPUT_PER_SUBGROUP) = 256;
		N(GE_CNTL) = 256u | 256u << 9;
		bool a256 = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		W(); N(VGT_GS_ONCHIP_CNTL) = 26u | 26u << 11 | 26u << 22; N(GE_MAX_OUTPUT_PER_SUBGROUP) = 26;
		N(GE_CNTL) = 26u | 21u << 9;
		bool a26 = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(a128 && a256 && a26, "subgroups of 128 (RADV's), 256 (VERT_GRP_SIZE 256: no workaround) and 26 (the "
		      "GFX10 minimum) with consistent GE_CNTL / GE_MAX_OUTPUT: accepted");
	}
#undef N
#undef W
	bit_flips();

	/* the cube in three forms: the default, RADV's configuration, the PS5's other values */
	printf("--- VS %s, %s, %s (v6 variants)\n", cube, cube_radv, cube_ps5v);
	struct ariel_shader_blob c[3];
	static uint32_t blob[3][MAX_BLOB / 4];
	const char *path[3] = { cube, cube_radv, cube_ps5v };
	bool all = true;
	for (unsigned k = 0; k < 3 && all; k++) {
		size_t n = load(path[k], blob[k]);
		all = n && !ariel_shader_blob_parse(blob[k], n, &c[k], err, sizeof err);
	}
	check(all, all ? "the three cube blobs parse" : err);
	if (!all)
		return;
	checkf(c[0].version == 6 && c[0].gfx.vi.num_attribs == 2 && c[0].gfx.abi.num_user == 4 &&
	      c[0].gfx.abi.user[0].kind == ARIEL_CS_USER_VB_TABLE32 && c[0].gfx.abi.user[3].kind == ARIEL_CS_USER_NGG_LDS_LAYOUT &&
	      c[0].hdr->rsrc1 == 0x022c0002u && c[0].hdr->rsrc2 == 0x8u,
	      "cube_vs: v6 with the v5 vertex layout; s8 VB_TABLE32, s9 VERTEX_OFFSET, s10 TABLE32, s11 NGG_LDS_LAYOUT; "
	      "RSRC1_GS / RSRC2_GS 0x%08x / 0x%x", c[0].hdr->rsrc1, c[0].hdr->rsrc2);
	/* RADV's configuration: its own RSRC1_GS / RSRC2_GS and registers (radv_ref/ngg_cube_nonggc_ibs.txt) */
	checkf(c[1].hdr->rsrc1 == 0x0a2c0002u && c[1].hdr->rsrc2 == 0x8u && c[1].gfx.ngg[ARIEL_NGG_GE_CNTL] == 0x0000f680u &&
	      c[1].gfx.ngg[ARIEL_NGG_VGT_GS_ONCHIP_CNTL] == 0x20040080u && c[1].gfx.ngg[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP] == 0x80u &&
	      c[1].hdr->code_bytes == c[0].hdr->code_bytes && c[1].hdr->code_crc32 == c[0].hdr->code_crc32,
	      "cube_vs_radv: RSRC1_GS 0x%08x (RADV 0x0a2c0002: WGP mode), GE_CNTL 0x%08x, ONCHIP 0x%08x, MAX_OUTPUT 0x%x "
	      "(RADV 0x0000f680, 0x20040080, 0x80); the same code bytes as the default", c[1].hdr->rsrc1,
	      c[1].gfx.ngg[ARIEL_NGG_GE_CNTL], c[1].gfx.ngg[ARIEL_NGG_VGT_GS_ONCHIP_CNTL],
	      c[1].gfx.ngg[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP]);
	/* the PS5's other values (level 3): GS / ES VGPR_COMP_CNT 3 / 3, VGT_GS_INSTANCE_CNT 0 */
	checkf(c[2].gfx.vgpr_comp_cnt == 3 && c[2].gfx.es_vgpr_comp_cnt == 3 && c[2].hdr->rsrc1 == 0x622c0002u &&
	      c[2].hdr->rsrc2 == 0x00030008u && c[2].gfx.ngg[ARIEL_NGG_VGT_GS_INSTANCE_CNT] == 0 &&
	      c[2].hdr->code_crc32 == c[0].hdr->code_crc32,
	      "cube_vs_ps5v: GS / ES VGPR_COMP_CNT 3 / 3 (RSRC1_GS 0x%08x, RSRC2_GS 0x%08x), VGT_GS_INSTANCE_CNT %u; the "
	      "same code bytes as the default: accepted", c[2].hdr->rsrc1, c[2].hdr->rsrc2,
	      c[2].gfx.ngg[ARIEL_NGG_VGT_GS_INSTANCE_CNT]);
}

static void test_ps(const char *path)
{
	printf("--- PS %s\n", path);
	g_size = load(path, g_orig);
	struct ariel_shader_blob b;
	char err[256] = "";
	bool ok = g_size && !ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err);
	check(ok, ok ? "parses" : err);
	if (!ok)
		return;
	const struct ariel_gfx_shader_desc *d = &b.gfx;
	check(b.version == 3 && d->stage == ARIEL_GFX_STAGE_PS && !strcmp(b.name, "tri_fs"), "v3, stage PS, name tri_fs");
	check(b.hdr->rsrc1 == 0x022c0000u && b.hdr->rsrc2 == 0x00000008u,
	      "RSRC1/2 = 0x022c0000 / 0x00000008 (computed by hand from gfx10.json)");
	check(d->vgprs == 4 && d->user_sgprs == 4 && d->abi.arg_bytes == 16, "4 VGPRs, 4 user SGPRs, 16-byte block");
	check(d->spi_ps_input_ena == 0x80 && d->spi_ps_input_addr == 0x80 && d->col_format == 0x4 &&
	      !d->num_interp && !d->z_format, "SPI_PS_INPUT_ENA = ADDR = 0x80, COL_FORMAT 0x4, no interpolants, no Z");
	/* all 16 bits: 2+2+2+3 (PERSP) + 2+2+2 (LINEAR) + 9 x 1 = 24 */
	check(ariel_ps_input_vgprs(0x80) == 1 && ariel_ps_input_vgprs(0x0F) == 9 && ariel_ps_input_vgprs(0xFFFF) == 24,
	      "input VGPR count: 0x80 -> 1, PERSP_* (0xF) -> 9, all -> 24 (ac_get_fs_input_vgpr_cnt)");

	struct ariel_asb_header_v3 *w;
	w = work(); w->stage_regs[0] = w->stage_regs[1] = 0; expect_reject("no PS input enabled", reseal(w), "enables no");
	w = work(); w->stage_regs[0] = w->stage_regs[1] = 1u << 8; expect_reject("only POS_X_FLOAT", reseal(w), "enables no");
	w = work(); w->stage_regs[1] = 0x82;           expect_reject("ADDR != ENA", reseal(w), "ADDR");
	w = work(); w->stage_regs[0] = w->stage_regs[1] = 0x8F; expect_reject("10 input VGPRs in 4", reseal(w), "input VGPRs");
	w = work(); w->stage_regs[0] = w->stage_regs[1] = 0x10000; expect_reject("ENA bit 16", reseal(w), "bits above 15");
	w = work(); w->stage_regs[2] = 0;              expect_reject("COL_FORMAT 0", reseal(w), "exports no color");
	w = work(); w->stage_regs[2] = 0xA;            expect_reject("COL_FORMAT 10 (not a format)", reseal(w), "format 10");
	/* Phase 3 step 4a: word 5 = input location mask (popcount = NUM_INTERP), word 6 = flat mask */
	w = work(); w->stage_regs[3] = 1;              expect_reject("one interpolant, no location", reseal(w), "NUM_INTERP is 1");
	w = work(); w->stage_regs[3] = 1; w->stage_regs[5] = 1; w->stage_regs[6] = 2;
	                                               expect_reject("flat location not read", reseal(w), "flat_mask");
	w = work(); w->stage_regs[3] = 1; w->stage_regs[5] = 1;
	                                               expect_reject("smooth input with LINE_STIPPLE_TEX", reseal(w), "smooth inputs need 0x2");
	w = work(); w->stage_regs[0] = w->stage_regs[1] = 0x2; w->stage_regs[3] = 1; w->stage_regs[5] = 1;
	w->stage_regs[6] = 1;                          expect_reject("flat-only input with PERSP_CENTER", reseal(w), "no smooth inputs need 0x80");
	w = work(); w->stage_regs[7] = 1;              expect_reject("stage word 7 set", reseal(w), "stage word 7");
	{       /* one flat input at location 3: valid, LINE_STIPPLE_TEX kept */
		struct ariel_shader_blob b2;
		w = work(); w->stage_regs[3] = 1; w->stage_regs[5] = 8; w->stage_regs[6] = 8;
		bool acc = !ariel_shader_blob_parse(reseal(w), g_size, &b2, NULL, 0);
		check(acc && b2.gfx.num_interp == 1 && b2.gfx.input_mask == 8 && b2.gfx.flat_mask == 8,
		      "1 flat input at location 3 (LINE_STIPPLE_TEX): accepted, masks kept");
	}
	w = work(); w->stage_regs[4] = 1;              expect_reject("Z export", reseal(w), "Z_FORMAT");
	w = work(); w->stage_regs[5] = 7;              expect_reject("3 input locations, NUM_INTERP 0", reseal(w), "NUM_INTERP is 0");
	w = work(); w->stage = ARIEL_ASB_STAGE_VS;     expect_reject("PS relabelled as VS", reseal(w), "VGPR_COMP_CNT 128");
	w = work(); w->rsrc1 ^= PS_RSRC1_MEM_ORDERED | VS_RSRC1_MEM_ORDERED;
	                                               expect_reject("MEM_ORDERED at the VS bit", reseal(w), "outside the resource fields");
	w = work(); w->rsrc1 |= VS_RSRC1_VGPR_COMP_CNT(1);
	                                               expect_reject("VGPR_COMP_CNT in a PS", reseal(w), "outside the resource fields");
	w = work(); w->tidig_comp_cnt = 1;             expect_reject("TIDIG in a PS", reseal(w), "compute fields");
	w = work(); w->version = ARIEL_ASB_VERSION_2;  expect_reject("v3 header labelled v2", reseal(w), "header_bytes");
	bit_flips();
}

int main(int argc, char **argv)
{
	if (argc != 5 && argc != 9) {
		printf("usage: %s tri_vs_legacy.asb tri_fs.asb cube_vs_legacy.asb compute.asb "
		       "[tri_vs.asb cube_vs.asb cube_vs_radv.asb cube_vs_ps5v.asb]\n", argv[0]);
		return 1;
	}
	check(ariel_crc32("123456789", 9) == 0xCBF43926u, "crc32 known answer 0xcbf43926");
	test_vs(argv[1]);
	test_ps(argv[2]);
	test_cube(argv[3]);
	if (argc == 9)
		test_ngg(argv[5], argv[6], argv[7], argv[8]);
	{
		printf("--- compute %s (v1/v2 still accepted)\n", argv[4]);
		g_size = load(argv[4], g_orig);
		struct ariel_shader_blob b;
		char err[256] = "";
		bool ok = g_size && !ariel_shader_blob_parse(g_orig, g_size, &b, err, sizeof err);
		check(ok && b.version <= 2 && b.hdr->stage == ARIEL_ASB_STAGE_COMPUTE && b.desc.code,
		      ok ? "compute blob parses as compute" : err);
	}
	printf(g_fail ? "[ERROR] %u check(s) failed\n" : "[ok] all graphics blob checks passed\n", g_fail);
	printf("[end] exit code %d\n", g_fail ? 3 : 0);
	return g_fail ? 3 : 0;
}
