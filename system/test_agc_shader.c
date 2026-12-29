// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/agc_shader.c against research/libSceAgc-spec.md
 * ("sceAgcCreateShader"): a header laid out as the references describe it, with its pointers
 * stored relative to their own address, is turned into the shader object. Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 * The interpolant mapping, sceAgcLinkShaders and the fusion pair are checked against
 * research/clean-room/av-agc.md, the primitive state, the payload and the oversubscription against
 * research/clean-room/agc-shader-facts.md; their controls are agc_shader.c built with
 * AGC_SHADER_MUTATION 1..33 (test_agc_shader_r<n>), each with the check it must fail named in
 * check-agc-shader.
 */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

/* set by a case whose stop must come before anything is written: true when nothing was */
static int (*g_untouched)(void);

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(g_untouched && !g_untouched() ? 8 : 7);
}

int sceAgcCreateShader(void **dst, void *header, const volatile void *code);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

/* the header blob, offsets written out here from the references' layout (not from agc_shader.c) */
enum { H_USER = 0x08, H_CODE = 0x10, H_CX = 0x18, H_SH = 0x20, H_SPEC = 0x28, H_IN = 0x30, H_OUT = 0x38,
       H_SIZE = 0x44, H_TYPE = 0x5a, H_NCX = 0x5b, H_NSH = 0x5c };
enum { B_USER = 0x100, B_DIRECT = 0x180, B_SHARP0 = 0x190, B_SHARP3 = 0x1a0, B_SH = 0x200, B_CX = 0x280,
       B_SPEC = 0x2c0, B_IN = 0x300, B_OUT = 0x340 };

static uint8_t g_blob[0x400] __attribute__((aligned(256)));
static uint8_t g_code[0x300] __attribute__((aligned(256)));

static void put64(size_t at, uint64_t v) { memcpy(g_blob + at, &v, 8); }
static uint64_t get64(size_t at) { uint64_t v; memcpy(&v, g_blob + at, 8); return v; }
static void put32(size_t at, uint32_t v) { memcpy(g_blob + at, &v, 4); }
static uint32_t get32(size_t at) { uint32_t v; memcpy(&v, g_blob + at, 4); return v; }
static void rel(size_t field, size_t target) { put64(field, (uint64_t)(target - field)); }

/* a pixel shader header: SH registers {0x8 PGM_LO_PS, 0x9 PGM_HI_PS (upper bits 0xab00), 0xa}, */
static void build(uint8_t type, uint32_t lo_off)
{
	memset(g_blob, 0, sizeof g_blob);
	put32(0x00, 0x34333231u);
	put32(0x04, 0x18u);
	rel(H_USER, B_USER);
	rel(H_CX, B_CX);
	rel(H_SH, B_SH);
	rel(H_SPEC, B_SPEC);
	rel(H_IN, B_IN);
	rel(H_OUT, B_OUT);
	put32(H_SIZE, 0x200);
	g_blob[H_TYPE] = type;
	g_blob[H_NCX] = 1;
	g_blob[H_NSH] = 3;
	rel(B_USER + 0x00, B_DIRECT);           /* user_data->direct_resource_offset */
	rel(B_USER + 0x08, B_SHARP0);           /* sharp_resource_offset[0] */
	rel(B_USER + 0x20, B_SHARP3);           /* sharp_resource_offset[3]; [1] and [2] stay null */
	put32(B_SH + 0, lo_off);
	put32(B_SH + 4, 0);
	put32(B_SH + 8, lo_off + 1);
	put32(B_SH + 12, 0xab00u);
	put32(B_SH + 16, 0x00a);
	put32(B_SH + 20, 0x1234);
}

/* the fields after creation; flip = one expected address off by 8 (the control) */
static int check_relocated(int flip)
{
	uintptr_t b = (uintptr_t)g_blob;
	struct { size_t field; size_t target; } want[] = {
		{ H_USER, B_USER }, { H_CX, B_CX }, { H_SH, B_SH }, { H_SPEC, B_SPEC }, { H_IN, B_IN }, { H_OUT, B_OUT },
		{ B_USER + 0x00, B_DIRECT }, { B_USER + 0x08, B_SHARP0 }, { B_USER + 0x20, B_SHARP3 },
	};
	int miss = 0;
	for (unsigned i = 0; i < sizeof want / sizeof want[0]; i++) {
		uint64_t w = b + want[i].target + (flip && i == 4 ? 8 : 0);
		if (get64(want[i].field) != w) {
			if (!flip)
				printf("[bad] field +%#zx: %#llx, want %#llx\n", want[i].field,
				       (unsigned long long)get64(want[i].field), (unsigned long long)w);
			miss++;
		}
	}
	if (get64(B_USER + 0x10) != 0 || get64(B_USER + 0x18) != 0) {
		printf("[bad] a null sharp pointer was moved\n");
		miss++;
	}
	return miss;
}

static int stops(uint8_t type, uint32_t lo_off, int tweak)
{
	build(type, lo_off);
	const void *code = g_code;
	if (tweak == 1)
		put32(0x00, 0x34333232u);                 /* magic */
	if (tweak == 2)
		code = g_code + 4;                        /* misaligned code */
	if (tweak == 3)
		put32(B_SH + 4, 0x10);                    /* a program address already in the header */
	if (tweak == 4)
		put32(B_SH + 8, 0x77);                    /* the high half is not next */
	if (tweak == 5)
		put32(H_SIZE, 6);                         /* not whole dwords */
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		void *s = NULL;
		sceAgcCreateShader(&s, g_blob, code);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int sceAgcCreatePrimState(void *cx, void *uc, const void *hs, const void *gs, uint32_t prim_type);
int sceAgcLinkShaders(void *context, void *primitive, const void *reserved, const void *vertex, const void *pixel,
		      uint32_t primitiveType);

static int prim_stops(const void *hs, const void *gs)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t r[10];
		sceAgcCreatePrimState(r, r + 4, hs, gs, 4);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * The output primitive of each primitive type (agc-shader-facts.md section 2): names mesa gfx10.json
 * VGT_DI_PRIM_TYPE, outputs linux navi10_enum.h: 0 points, 1 lines, 2 triangles, 3 rectangles.
 */
#define TYPE_STOPS 99
static const uint8_t g_type_output[] = {
	2,                      /* 0 none: the register's default */
	0, 1, 1, 2, 2, 2,       /* 1 points; 2, 3 line list, strip; 4-6 triangle list, fan, strip */
	3,                      /* 7 the 2D rectangle */
	TYPE_STOPS,             /* 8 unused */
	2,                      /* 9 patch, no hull shader: the register's default */
	1, 1, 2, 2,             /* 10-13 the adjacency forms of 2, 3, 4 and 6 */
	TYPE_STOPS, TYPE_STOPS, /* 14, 15 unused */
	2,                      /* 16 triangles with W flags */
	2,                      /* 17 rectangle list without PRIMGEN_EN (these stages); with it: rect_list_tests() */
	1,                      /* 18 line loop */
	2, 2, 2,                /* 19-21 quad list, quad strip, polygon: filled */
	TYPE_STOPS, TYPE_STOPS, /* 22, 23: no such type */
};
#define N_TYPES (sizeof g_type_output)

int sceAgcUpdatePrimState(void *cx, void *uc, uint32_t prim_type);

/* one type through create (gs: a geometry shader without GS_EN) or, with no gs, through update */
static void type_test(const void *gs, uint32_t type)
{
	const char *call = gs ? "create" : "update";
	char what[96];
	uint32_t r[10] = { 0x2d5, 0x0c0, 0x29b, 0x100, 0, 0, 0, 0, 0x242, 0 };
	if (g_type_output[type] != TYPE_STOPS) {
		gs ? sceAgcCreatePrimState(r, r + 4, NULL, gs, type) : sceAgcUpdatePrimState(r, r + 4, type);
		snprintf(what, sizeof what, "%s: primitive type %u: the output", call, type);
		expect(what, r[3], (gs ? 0u : 0x100u) | g_type_output[type]);
		snprintf(what, sizeof what, "%s: primitive type %u: uc[2]", call, type);
		expect(what, r[9], type);
		return;
	}
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		gs ? sceAgcCreatePrimState(r, r + 4, NULL, gs, type) : sceAgcUpdatePrimState(r, r + 4, type);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	snprintf(what, sizeof what, "%s: primitive type %u stops", call, type);
	expect(what, WIFEXITED(st) ? WEXITSTATUS(st) : -1, 7);
}

/*
 * The rectangle list with PRIMGEN_EN (NGG): output 3 (mesa radv_pipeline_graphics.h:216-217, gfx10.json
 * VGT_GS_OUTPRIM_TYPE). The registers are title I's own rectangle shader's (eboot.bin+0x26ce140): stages
 * PRIMGEN_EN and PRIMGEN_PASSTHRU_EN, its GS output pair 0 (not used without GS_EN), GE_CNTL 0x7640 with
 * ES_VERTS_PER_SUBGRP 59, so VERT_GRP_SIZE 59 becomes 54 (54 << 9 | 0x40 = 0x6c40).
 */
static void rect_list_tests(void)
{
	static uint8_t g[0x60] __attribute__((aligned(8)));
	static uint32_t sp[12] = { 0x25b, 0x7640, 0x2d5, 0x02002000, 0, 0, 0x40000000, 0, 0x29b, 0, 0x262, 0 };
	static uint32_t cxr[2] = { 0x291, 0x1002003b };
	const void *ps = sp, *pc = cxr;
	memcpy(g + 0x18, &pc, 8);
	memcpy(g + 0x28, &ps, 8);
	g[0x5a] = 2, g[0x5b] = 1;
	uint32_t r[10];
	memset(r, 0xee, sizeof r);
	expect("rect list: result", sceAgcCreatePrimState(r, r + 4, NULL, g, 17), 0);
	expect("rect list: create with PRIMGEN_EN: the output is rectangles", r[2] == 0x29b ? r[3] : ~0u, 3);
	expect("rect list: the stages and GE_USER_VGPR_EN as the header has them", r[0] == 0x2d5 && r[1] == 0x02002000u &&
	       r[6] == 0x262 && r[7] == 0, 1);
	expect("rect list: GE_CNTL by the GFX10 rule", r[4] == 0x25b ? r[5] : ~0u, 0x6c40);
	expect("rect list: VGT_PRIMITIVE_TYPE 17", r[8] == 0x242 ? r[9] : ~0u, 17);
	sceAgcCreatePrimState(r, r + 4, NULL, g, 4);
	expect("rect list: a triangle list with the same shader: triangles", r[3], 2);
	sceAgcUpdatePrimState(r, r + 4, 17);
	expect("rect list: update with PRIMGEN_EN: the output is rectangles", r[3], 3);
}

/*
 * sceAgcCreatePrimState with a hull shader (agc-shader-facts.md F6, F7). `gs` is the geometry shader
 * main() created (its specials at B_SPEC: GE_CNTL 0x111, its GS output pair 0x29b = 3, GE_USER_VGPR_EN
 * 5); the hull shader is a header written here with an absolute specials pointer, as after creation
 * (0x28 specials, 0x5a type 3), its GS output pair 0x29b = 1 and GE_USER_VGPR_EN 0x262 = 9. primType 9
 * (a patch list) would give 2 by type, so the three sources of cx[1] are told apart by value.
 */
static void hull_prim_tests(const void *gs)
{
	static uint8_t hs[0x60] __attribute__((aligned(8)));
	static uint32_t hsp[12];
	const void *spec = hsp;
	memset(hs, 0, sizeof hs);
	memcpy(hs + 0x28, &spec, 8);
	hs[0x5a] = 3;
	hsp[0] = 0x25b, hsp[1] = 0x777;         /* the hull's GE_CNTL: not used */
	hsp[2] = 0x2d5;                         /* its stages: set per case */
	hsp[8] = 0x29b, hsp[9] = 1;
	hsp[10] = 0x262, hsp[11] = 9;
	const uint32_t gs_stages = get32(B_SPEC + 0x0c);

	/* stages: bit 5 GS_EN, bit 2 HS_EN, bits 0-1 LS_EN, bits 3-4 ES_EN (gfx10.json). want: cx[1] */
	static const struct { const char *what; uint32_t gs, hs, want; } k[] = {
		{ "no GS_EN anywhere: the hull's pair", 0x10, 0x05, 1 },
		{ "the geometry shader's own GS_EN: its pair", 0x30, 0x05, 3 },
		{ "GS_EN in both: the geometry shader's pair", 0x30, 0x25, 3 },
	};
	uint32_t r[10];
	for (unsigned i = 0; i < 3; i++) {
		char what[128];
		put32(B_SPEC + 0x0c, k[i].gs);
		hsp[3] = k[i].hs;
		memset(r, 0xee, sizeof r);
		snprintf(what, sizeof what, "hull, %s: result", k[i].what);
		expect(what, sceAgcCreatePrimState(r, r + 4, hs, gs, 9), 0);
		snprintf(what, sizeof what, "hull, %s: cx[0] = the stages OR-ed", k[i].what);
		expect(what, r[0] == 0x2d5 && r[1] == (k[i].gs | k[i].hs), 1);
		snprintf(what, sizeof what, "hull, %s: cx[1]", k[i].what);
		expect(what, r[2] == 0x29b ? r[3] : ~0u, k[i].want);
		snprintf(what, sizeof what, "hull, %s: uc[0] the geometry shader's GE_CNTL", k[i].what);
		expect(what, r[4] == 0x25b && r[5] == 0x111, 1);
		snprintf(what, sizeof what, "hull, %s: uc[1] the hull's GE_USER_VGPR_EN", k[i].what);
		expect(what, r[6] == 0x262 && r[7] == 9, 1);
		snprintf(what, sizeof what, "hull, %s: uc[2] = VGT_PRIMITIVE_TYPE 9", k[i].what);
		expect(what, r[8] == 0x242 && r[9] == 9, 1);
	}
	put32(B_SPEC + 0x0c, 0x10);
	hsp[3] = 0x25;
	expect("hull: GS_EN only in the hull's stages stops", prim_stops(hs, gs), 7);

	/* only one array */
	put32(B_SPEC + 0x0c, 0x10);
	hsp[3] = 0x05;
	memset(r, 0xee, sizeof r);
	sceAgcCreatePrimState(r, NULL, hs, gs, 9);
	expect("hull, cx only: the two pairs, nothing after", r[1] == 0x15 && r[3] == 1 && r[4] == 0xeeeeeeeeu, 1);
	memset(r, 0xee, sizeof r);
	sceAgcCreatePrimState(NULL, r + 4, hs, gs, 9);
	expect("hull, uc only: the three pairs, nothing before", r[3] == 0xeeeeeeeeu && r[5] == 0x111 && r[7] == 9 && r[9] == 9, 1);

	/* one specials block for both shaders, then a hull shader with its own: stages without GS_EN, so
	 * cx[1] is the hull's pair and not the type's (2 for primType 4, 3 for 17) */
	{
		static uint8_t v[0x60] __attribute__((aligned(8))), h[0x60] __attribute__((aligned(8)));
		static uint32_t vs[12], hs2[12];
		const void *p = vs;
		memset(v, 0, sizeof v);
		memset(h, 0, sizeof h);
		memcpy(v + 0x28, &p, 8);
		memcpy(h + 0x28, &p, 8);
		v[0x5a] = 2, h[0x5a] = 3;
		vs[0] = 0x25b, vs[1] = 0x2a5, vs[2] = 0x2d5, vs[3] = 1u << 13;          /* PRIMGEN_EN */
		vs[8] = 0x29b, vs[9] = 1, vs[10] = 0x262, vs[11] = 3;
		memset(r, 0xee, sizeof r);
		expect("hull, one block for both: result", sceAgcCreatePrimState(r, r + 4, h, v, 4), 0);
		expect("hull, one block for both: the five pairs", r[0] == 0x2d5 && r[1] == 1u << 13 && r[2] == 0x29b &&
		       r[3] == 1 && r[5] == 0x2a5 && r[7] == 3 && r[8] == 0x242 && r[9] == 4, 1);
		memcpy(hs2, vs, sizeof vs);
		hs2[3] = 1u << 2 | 1u << 21;                                            /* HS_EN, HS_W32_EN */
		hs2[9] = 0, hs2[11] = 6;
		p = hs2;
		memcpy(h + 0x28, &p, 8);
		sceAgcCreatePrimState(r, r + 4, h, v, 17);
		expect("hull, its own block: the stages OR-ed, its two pairs, primType 17", r[1] == 0x00202004u && r[3] == 0 &&
		       r[5] == 0x2a5 && r[7] == 6 && r[9] == 17, 1);

		/* the stops; control: the same call with the specials passes (above) */
		memset(h + 0x28, 0, 8);
		expect("a hull shader without specials stops", prim_stops(h, gs), 7);
		expect("a hull shader with no geometry shader stops", prim_stops(hs, NULL), 7);
		expect("control: the hull shader with its specials and a geometry shader does not stop", prim_stops(hs, gs), 0);
	}
	put32(B_SPEC + 0x0c, gs_stages);
}

/*
 * The GFX10 VERT_GRP_SIZE rule in sceAgcCreatePrimState (sdk/PROPOSAL-ge-cntl-vert-grp.md, 1A;
 * Mesa 26.2.4 radeonsi gfx/si_state_shaders.cpp:1300-1316). Headers written out here as after
 * creation (0x18 context registers, 0x28 specials, 0x5a type, 0x5b context register count). The
 * geometry shader's context registers: GE_NGG_SUBGRP_CNTL (0x2d3) first, then VGT_GS_ONCHIP_CNTL
 * (0x291); its GE_CNTL pair 0x25b. Fields (gfx10.json): GE_CNTL VERT_GRP_SIZE bits 9-17,
 * VGT_GS_ONCHIP_CNTL ES_VERTS_PER_SUBGRP bits 0-10. Title F's values: GE_CNTL 0x8040 (VERT_GRP_SIZE
 * 64), ONCHIP 0x10020040 (ES 64): 59 wanted, 0x7640. The control: test_agc_shader_m35
 * (AGC_VERT_GRP_MUTATION 1, the value left) fails the "vert grp: title F" checks.
 */
unsigned ariel_agc_vert_grp_rewrites(void);

static void vert_grp_tests(void)
{
	static uint8_t g[0x60] __attribute__((aligned(8))), h[0x60] __attribute__((aligned(8)));
	static uint32_t sp[12], hsp[12], cxr[4];
	const void *ps = sp, *pc = cxr, *ph = hsp;
	memset(g, 0, sizeof g);
	memset(h, 0, sizeof h);
	memcpy(g + 0x18, &pc, 8);
	memcpy(g + 0x28, &ps, 8);
	g[0x5a] = 2, g[0x5b] = 2;
	memcpy(h + 0x28, &ph, 8);
	h[0x5a] = 3;
	cxr[0] = 0x2d3, cxr[1] = 0x100;
	cxr[2] = 0x291;
	sp[0] = 0x25b, sp[2] = 0x2d5, sp[3] = 1u << 13;        /* stages: PRIMGEN_EN, no HS_EN */
	sp[8] = 0x29b, sp[9] = 2, sp[10] = 0x262, sp[11] = 0;
	memcpy(hsp, sp, sizeof sp);
	hsp[3] = 1u << 2;                                       /* the hull's stages: HS_EN */

	/* ge: the specials' GE_CNTL; onchip: the context register; hull: with the hull shader; hs_en:
	 * HS_EN in the geometry shader's own stages; want: uc[0]'s value */
	static const struct { const char *what; uint32_t ge, onchip; int hull, hs_en; uint32_t want; } k[] = {
		{ "title F: 0x8040 with ES 64 -> 0x7640", 0x8040, 0x10020040, 0, 0, 0x7640 },
		{ "title F: the other GE_CNTL bits kept (BREAK_WAVE_AT_EOI, PACKET_TO_ONE_PA)", 0xc8040, 0x10020040, 0, 0, 0xc7640 },
		{ "ES 6, the lowest rewritten: VERT_GRP_SIZE 1", 0x8040, 0x10020006, 0, 0, 0x0240 },
		{ "with a hull shader: unchanged", 0x8040, 0x10020040, 1, 0, 0x8040 },
		{ "HS_EN in the geometry shader's stages: unchanged", 0x8040, 0x10020040, 0, 1, 0x8040 },
		{ "ES 256: unchanged", 0x8040, 0x10020100, 0, 0, 0x8040 },
		{ "ES 5: unchanged", 0x8040, 0x10020005, 0, 0, 0x8040 },
		{ "VERT_GRP_SIZE already ES - 5: unchanged", 0x7640, 0x10020040, 0, 0, 0x7640 },
		{ "VERT_GRP_SIZE below ES - 5: unchanged", 0x6040, 0x10020040, 0, 0, 0x6040 },
	};
	uint32_t r[10];
	for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
		char what[160];
		sp[1] = k[i].ge, cxr[3] = k[i].onchip, sp[3] = (1u << 13) | (k[i].hs_en ? 1u << 2 : 0u);
		unsigned before = ariel_agc_vert_grp_rewrites();
		memset(r, 0xee, sizeof r);
		snprintf(what, sizeof what, "vert grp: %s: result", k[i].what);
		expect(what, sceAgcCreatePrimState(r, r + 4, k[i].hull ? h : NULL, g, 4), 0);
		snprintf(what, sizeof what, "vert grp: %s: uc[0]", k[i].what);
		expect(what, r[4] == 0x25b ? r[5] : ~0u, k[i].want);
		snprintf(what, sizeof what, "vert grp: %s: counted as a rewrite", k[i].what);
		expect(what, ariel_agc_vert_grp_rewrites() - before, k[i].want != k[i].ge);
	}
	/* title F's call again: the same (old, new) pair, logged once (check-agc-shader counts the line) */
	sp[1] = 0x8040, cxr[3] = 0x10020040, sp[3] = 1u << 13;
	sceAgcCreatePrimState(NULL, r + 4, NULL, g, 4);
	expect("vert grp: title F: a second call, the same value", r[5], 0x7640);
	/* sceAgcLinkShaders goes through sceAgcCreatePrimState: the same rule */
	{
		uint32_t lcx[2 * 34], luc[2 * 3];
		expect("vert grp: title F through sceAgcLinkShaders: result", sceAgcLinkShaders(lcx, luc, NULL, g, NULL, 4), 0);
		expect("vert grp: title F through sceAgcLinkShaders: primitive[0]", luc[0] == 0x25b ? luc[1] : ~0u, 0x7640);
	}
	/* no VGT_GS_ONCHIP_CNTL among the context registers: left (and logged once) */
	g[0x5b] = 1;
	sceAgcCreatePrimState(NULL, r + 4, NULL, g, 4);
	expect("vert grp: no VGT_GS_ONCHIP_CNTL: unchanged", r[5], 0x8040);
	g[0x5b] = 2;
	/* the specials' first pair not at GE_CNTL's offset: copied as it is */
	sp[0] = 0x25c;
	sceAgcCreatePrimState(NULL, r + 4, NULL, g, 4);
	expect("vert grp: a first pair not at GE_CNTL's offset: unchanged", r[4] == 0x25c && r[5] == 0x8040, 1);
	sp[0] = 0x25b;
}

/*
 * Interpolant mapping. The shader headers are written out here (0x30 input table, 0x38 output
 * table, 0x50 u32 input count, 0x56 u16 output count) with absolute pointers, as after creation.
 * A semantic word: 0-7 semantic, 8-12 slot, 20-21 f16 halves, 22 flat, 24 custom, 28-29 default,
 * 30-31 the high default.
 */
int sceAgcCreateInterpolantMapping_10000(void *regs, const void *gs, const void *ps);

static uint8_t g_gs[0x60], g_ps[0x60];
#define sem(id, slot, extra) ((uint32_t)(id) | (uint32_t)(slot) << 8 | (uint32_t)(extra))

static void shaders(const uint32_t *in, uint32_t n_in, const uint32_t *out, uint16_t n_out)
{
	memset(g_gs, 0, sizeof g_gs);
	memset(g_ps, 0, sizeof g_ps);
	uint64_t pi = (uintptr_t)in, po = (uintptr_t)out;
	memcpy(g_ps + 0x30, &pi, 8);
	memcpy(g_ps + 0x50, &n_in, 4);
	memcpy(g_gs + 0x38, &po, 8);
	memcpy(g_gs + 0x56, &n_out, 2);
}

/* the mapping's values against want[n] and the identity tail; returns the mismatches */
static int interp_check(const char *what, const uint32_t *want, uint32_t n, int quiet)
{
	uint32_t r[64];
	memset(r, 0xcc, sizeof r);
	int miss = 0;
	if (sceAgcCreateInterpolantMapping_10000(r, g_gs, g_ps) != 0)
		miss++;
	for (uint32_t i = 0; i < 32; i++) {
		uint32_t w = i < n ? want[i] : i;
		if (r[2 * i] != 0x191u + i || r[2 * i + 1] != w) {
			if (!quiet)
				printf("[bad] %s: entry %u = {%#x, %#x}, want {%#x, %#x}\n", what, i, r[2 * i], r[2 * i + 1],
				       0x191u + i, w);
			miss++;
		}
	}
	return miss;
}

static int interp_stops(const void *regs, const void *gs, const void *ps)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcCreateInterpolantMapping_10000((void *)regs, gs, ps);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* every kind of input: high half only, low half only, both halves, 32 bits; produced in full, in part or
 * not at all; flat, custom, defaults that differ between the halves */
#define F_LO     (1u << 20)
#define F_HI     (2u << 20)
#define F_FLAT   (1u << 22)
#define F_CUSTOM (1u << 24)
#define DEF(lo, hi) ((uint32_t)(lo) << 28 | (uint32_t)(hi) << 30)
#define N_OWN 10
static const char *const g_own_what[N_OWN] = {
	"the high half alone, both produced, flat", "the high half alone, only the low produced",
	"the low half alone, both produced", "both halves, only the high produced",
	"both halves produced, custom: flat too", "32 bits, flat", "32 bits, custom: the default and the slot",
	"32 bits, unmatched: no flat", "the low half alone, unmatched", "32 bits, the first of two outputs",
};
static const uint32_t g_own_in[N_OWN] = {
	sem(0x21, 3, F_HI | F_FLAT | DEF(1, 2)), sem(0x80, 1, F_HI | DEF(0, 3)), sem(0x21, 30, F_LO | DEF(1, 0)),
	sem(0xfe, 9, F_LO | F_HI | DEF(0, 1)), sem(0x05, 0, F_LO | F_HI | F_CUSTOM), sem(0x33, 2, F_FLAT | DEF(3, 0)),
	sem(0x40, 7, F_CUSTOM), sem(0x77, 12, F_FLAT | DEF(1, 0)), sem(0x78, 0, F_LO | F_FLAT | DEF(0, 2)), sem(0x00, 5, 0),
};
static const uint32_t g_own_out[8] = {
	sem(0x33, 17, 0), sem(0x00, 8, 0), sem(0xfe, 19, F_HI), sem(0x21, 11, F_LO | F_HI), sem(0x40, 4, 0),
	sem(0x00, 9, 0), sem(0x80, 6, F_LO), sem(0x05, 30, F_LO | F_HI),
};
static const uint32_t g_own_10000[N_OWN] = {
	/* ATTR1 | FP16 | high default 2 at 21-22 and 8-9 | FLAT | slot 11 */
	0x0248060bu,
	/* ATTR1 | FP16 | high default 3 twice | OFFSET bit 5 (its half is not produced) | slot 6 */
	0x02680326u,
	/* ATTR0 0x01000000 | FP16 0x80000 | USE_DEFAULT_ATTR1 0x100000 (the input has no high half) |
	 * low default 1 at 8-9 0x100 | slot 11 */
	0x0118010bu,
	/* both ATTR 0x03000000 | FP16 0x80000 | high default 1 at 21-22 0x200000 | low default 0 |
	 * OFFSET bit 5 0x20 (the low half is not produced) | slot 19 */
	0x03280033u,
	/* both ATTR | FP16 | FLAT | slot 30 */
	0x0308041eu,
	/* default 3 | FLAT | slot 17 */
	0x00000711u,
	/* OFFSET bit 5 | FLAT | slot 4 */
	0x00000424u,
	/* default 1 | OFFSET bit 5 */
	0x00000120u,
	/* ATTR0 0x01000000 | FP16 0x80000 | USE_DEFAULT_ATTR1 0x100000 | high default 2 at 21-22 0x400000 |
	 * low default 0 | OFFSET bit 5 0x20 */
	0x01580020u,
	/* slot 8 */
	0x00000008u,
};
/* the older form: a high-only input is judged by its low half, which it never has (OFFSET bit 5), as
 * any other, and takes the low default */
static const uint32_t g_own_0100[N_OWN] = {
	0x0248052bu, 0x02780026u, 0x0118010bu, 0x03280033u, 0x0308041eu, 0x00000711u, 0x00000424u, 0x00000120u,
	0x01580020u, 0x00000008u,
};

static void interp_tests(void)
{
	/* this test's own inputs, the words worked out by hand from av-agc/shader-functions.md 3.3 and
	 * agc-shader-facts.md F18 (gfx10.json SPI_PS_INPUT_CNTL_0); the outputs come in another order and the inputs' slot bits are noise */
	shaders(g_own_in, N_OWN, g_own_out, 8);
	for (unsigned i = 0; i < N_OWN; i++) {
		uint32_t m[64];
		char what[128];
		sceAgcCreateInterpolantMapping_10000(m, g_gs, g_ps);
		snprintf(what, sizeof what, "interpolant, _10000: %s", g_own_what[i]);
		expect(what, m[2 * i + 1], g_own_10000[i]);
	}
	expect("interpolant, _10000: the ten entries and the identity after them", interp_check("own", g_own_10000, N_OWN, 0), 0);

	/* a low half alone, low default 0, high default 1, not produced: ATTR0 0x01000000 | FP16 0x80000 |
	 * USE_DEFAULT_ATTR1 0x100000 | DEFAULT_VAL_ATTR1 1 0x200000 | OFFSET bit 5 0x20; DEFAULT_VAL 0 */
	static const uint32_t in3[] = { sem(6, 0, F_LO | DEF(0, 1)) };
	static const uint32_t want3[] = { 0x01380020u };
	shaders(in3, 1, g_own_out, 8);
	expect("the low half's DEFAULT_VAL is the low default", interp_check("split default", want3, 1, 0), 0);

	/* no inputs, no pixel shader: the identity, every offset SPI_PS_INPUT_CNTL_0 (context 0x191) + n */
	shaders(NULL, 0, NULL, 0);
	expect("a pixel shader without inputs: the identity", interp_check("no inputs", NULL, 0, 0), 0);
	uint32_t r[64];
	memset(r, 0xcc, sizeof r);
	expect("no pixel shader: result", sceAgcCreateInterpolantMapping_10000(r, NULL, NULL), 0);
	expect("no pixel shader: the identity", r[0] == 0x191u && r[1] == 0 && r[62] == 0x1b0u && r[63] == 31, 1);

	/* the stops */
	shaders(g_own_in, 4, g_own_out, 8);
	expect("no register array stops", interp_stops(NULL, g_gs, g_ps), 7);
	expect("inputs without a producing shader stop", interp_stops(r, NULL, g_ps), 7);
	shaders(g_own_in, 33, g_own_out, 8);
	expect("33 inputs stop", interp_stops(r, g_gs, g_ps), 7);
	shaders(NULL, 1, g_own_out, 8);
	expect("an input count without a table stops", interp_stops(r, g_gs, g_ps), 7);
	shaders(g_own_in, 1, g_own_out, 8);
	expect("control: an input count with its table does not stop", interp_stops(r, g_gs, g_ps), 0);
	shaders(g_own_in, 4, NULL, 3);
	expect("an output count without a table stops", interp_stops(r, g_gs, g_ps), 7);
	shaders(NULL, 0, NULL, 3);
	expect("an output count without a table stops with no inputs too", interp_stops(r, g_gs, g_ps), 7);
	shaders(NULL, 0, g_own_out, 8);
	expect("control: no inputs and a table of outputs do not stop", interp_stops(r, g_gs, g_ps), 0);

	/* control: one expected value changed must give exactly one mismatch */
	uint32_t ctl[N_OWN];
	memcpy(ctl, g_own_10000, sizeof ctl);
	ctl[3] ^= 0x400u;
	shaders(g_own_in, N_OWN, g_own_out, 8);
	expect("control: a changed expected interpolant value is seen (1 mismatch)", interp_check("control", ctl, N_OWN, 1), 1);
}


/* sceAgcCreateInterpolantMapping_0100 (av-agc/shader-functions.md 3.3): a high-half-only f16 input with low default
 * 1 and high default 2, produced by a shader with the high half only, in slot 7: ATTR1_VALID 0x02000000,
 * FP16_INTERP_MODE 0x80000, OFFSET bit 5 (the low half is not produced), DEFAULT_VAL 1 (the low
 * default) << 8, DEFAULT_VAL_ATTR1 2 << 21, the slot 7: 0x02480127. The _10000 form takes the
 * high-half case and the high default: 0x02480207 (the control). */
int sceAgcCreateInterpolantMapping_0100(void *regs, const void *gs, const void *ps);

static void interp_0100_tests(void)
{
	static const uint32_t in[] = { sem(3, 0, 2u << 20 | 1u << 28 | 2u << 30) };
	static const uint32_t out[] = { sem(3, 7, 2u << 20) };
	uint32_t r[64];
	shaders(in, 1, out, 1);
	memset(r, 0xcc, sizeof r);
	expect("_0100: answers 0", sceAgcCreateInterpolantMapping_0100(r, g_gs, g_ps), 0);
	expect("_0100: entry 0 offset", r[0], 0x191);
	expect("_0100: a high-only f16 input in the low-half form, the low default", r[1], 0x02480127u);
	expect("_0100: the identity tail", r[2] == 0x192u && r[3] == 1u && r[62] == 0x191u + 31u && r[63] == 31u, 1);
	sceAgcCreateInterpolantMapping_10000(r, g_gs, g_ps);
	expect("_0100 control: the _10000 form gives the high-half value", r[1], 0x02480207u);

	shaders(g_own_in, N_OWN, g_own_out, 8);
	expect("interpolant, _0100: answers 0", sceAgcCreateInterpolantMapping_0100(r, g_gs, g_ps), 0);
	for (unsigned i = 0; i < N_OWN; i++) {
		char what[128];
		snprintf(what, sizeof what, "interpolant, _0100: %s", g_own_what[i]);
		expect(what, r[2 * i] == 0x191u + i ? r[2 * i + 1] : ~0u, g_own_0100[i]);
	}
	expect("interpolant, _0100: no pixel shader, the identity", sceAgcCreateInterpolantMapping_0100(r, g_gs, NULL) == 0 &&
	       r[0] == 0x191u && r[1] == 0 && r[63] == 31, 1);
}
/*
 * Lot 12d-1 (research/libSceAgc-spec/lots-12c-12d.md): UpdatePrimState, GetGsPrimPayload, GetGsOversubscription,
 * Set/GetShaderInstrumentation, UpdateInterpolantMapping_10000. A shader header written out here:
 * 0x18 cx_registers, 0x28 specials (0x08 the stages pair), 0x5b u8 num_cx_registers.
 */
int sceAgcGetGsPrimPayload(uint32_t *payload, const void *gs);
int sceAgcGetGsOversubscription(void *regs, const void *gs, uint32_t budget, float factor);
int sceAgcSetShaderInstrumentation(uint32_t flags);
uint32_t sceAgcGetShaderInstrumentation(void);
int sceAgcUpdateInterpolantMapping_10000(void *regs, const void *gs, const void *ps);
void ariel_agc_oversub_values(uint32_t onchip, uint32_t ngg, uint32_t vs_out, uint32_t pa_out, uint32_t max_out,
			      uint32_t stages, uint32_t budget, float factor, uint32_t out[2]);

static uint8_t g_os[0x60];
static uint32_t g_os_cx[10], g_os_spec[12];

static void os_shader(const uint32_t *cx_pairs, uint8_t n, uint32_t stages)
{
	memset(g_os, 0, sizeof g_os);
	memset(g_os_spec, 0, sizeof g_os_spec);
	if (cx_pairs)
		memcpy(g_os_cx, cx_pairs, 8u * n);
	g_os_spec[2] = 0x2d5;
	g_os_spec[3] = stages;
	uint64_t pc = cx_pairs ? (uintptr_t)g_os_cx : 0, ps = (uintptr_t)g_os_spec;
	memcpy(g_os + 0x18, &pc, 8);
	memcpy(g_os + 0x28, &ps, 8);
	g_os[0x5b] = n;
	g_os[0x5a] = 2;
}

/* stop cases in a child: 1 payload, 2 oversubscription, 3 update interpolants */
static int d1_stops(int which, void *a, const void *b, uint32_t budget, float factor)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (which == 1)
			sceAgcGetGsPrimPayload(a, b);
		else if (which == 2)
			sceAgcGetGsOversubscription(a, b, budget, factor);
		else
			sceAgcUpdateInterpolantMapping_10000(a, g_gs, b);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * GE_PC_ALLOC and SPI_SHADER_PGM_RSRC4_GS worked out by hand from agc-shader-facts.md section 3 (fields:
 * gfx10.json). V = max_out / 32 and P = prims * amp / 32, both rounded up; W = the larger, halved for
 * wave64, at least 1. SPI_VS_OUT_CONFIG 3 << 2 is VS_EXPORT_COUNT (bits 1-5) 6: 7 parameters, 8 in
 * pairs. Vertices that fit, each / V * W, integer division first ("plain / stretched"):
 *   cache 2048 / 8 = 256 and 4096 / 8 = 512; exports 128 * 4 = 512 and 382 * 4 = 1528 (one position).
 * base = the smaller plain; top = the smallest of both stretched, budget / 32 (wave64: / 64) and 1024;
 * target = base + factor * (top - base). Below the plain exports: lines = (target - plain cache) * 1024
 * / (stretched - plain cache), GE_PC_ALLOC = 1 | (lines - 1) << 1, LATE_ALLOC_GS 127. Else GE_PC_ALLOC
 * 0x7ff and LATE_ALLOC_GS = (target - plain exports) * 127 / (stretched - plain exports).
 */
static const struct ov {
	const char *what;
	uint32_t prims, amp, vs_out, pa_out, max_out, w32, budget;
	float factor;
	uint32_t pc, rsrc4;
} g_ov[] = {
	/* V 3, P 4, W 4: cache 85 * 4 = 340 / 170 * 4 = 680, exports 170 * 4 = 680 / 509 * 4 = 2036; base 340,
	 * top 20480 / 32 = 640, target 640: 300 * 1024 / 340 = 903, 902 << 1 | 1 = 0x70d */
	{ "wave32, the primitives are the larger", 64, 2, 3u << 2, 0, 96, 1, 20480, 1.0f, 0x70du, 0x7f0000u },
	/* V 4, P 1, W 4: cache 256 / 512, exports 512 / 1528; base 256, top 12288 / 32 = 384, target 384:
	 * 128 * 1024 / 256 = 512, 511 << 1 | 1 = 0x3ff */
	{ "wave32, the vertices are the larger", 32, 1, 3u << 2, 0, 128, 1, 12288, 1.0f, 0x3ffu, 0x7f0000u },
	/* V 3, P 2, W 3 / 2 = 1: cache 85 / 170, exports 170 / 509; base 85, top 8192 / 64 = 128, target 128:
	 * 43 * 1024 / 85 = 518, 517 << 1 | 1 = 0x40b */
	{ "wave64, 3 halved to 1", 64, 1, 3u << 2, 0, 96, 0, 8192, 1.0f, 0x40bu, 0x7f0000u },
	/* V 6, P 8, W 8 / 2 = 4: cache 42 * 4 = 168 / 85 * 4 = 340, exports 85 * 4 = 340 / 254 * 4 = 1016; base
	 * 168, top 16384 / 64 = 256, target 256: 88 * 1024 / 172 = 523, 522 << 1 | 1 = 0x415 */
	{ "wave64, 8 halved to 4", 64, 4, 3u << 2, 0, 192, 0, 16384, 1.0f, 0x415u, 0x7f0000u },
	/* V 1, P 1, W 1 / 2 = 0, at least 1: cache 256 / 512, exports 512 / 1528; base 256, top 24576 / 64 =
	 * 384, target 384: as the second row, 0x3ff */
	{ "wave64, 1 halved to 0, still one wave", 20, 1, 3u << 2, 0, 32, 0, 24576, 1.0f, 0x3ffu, 0x7f0000u },
	/* NO_PC_EXPORT (bit 7), 4 position exports; V 4, P 16, W 16: cache 2048 / 4 * 16 = 8192 both, exports
	 * 128 / 4 * 4 / 4 * 16 = 512 / 382 / 4 * 4 = 380, / 4 * 16 = 1520; base 512, top 1024, target 512 +
	 * 256 = 768: 256 * 127 / 1008 = 32 = 0x20 */
	{ "wave32, the late-allocation branch", 32, 16, 0x80u, 7u << 21, 128, 1, 1u << 20, 0.5f, 0x7ffu, 0x200000u },
	/* V 3, P 4, W 4 / 2 = 2: cache 170 / 340; base 170, top 10240 / 64 = 160, below it: target 170 */
	{ "wave64, the budget below the base", 64, 2, 3u << 2, 0, 96, 0, 10240, 1.0f, 0, 0 },
	/* the first row, target = base = 340 */
	{ "factor 0", 64, 2, 3u << 2, 0, 96, 1, 20480, 0.0f, 0, 0 },
};
#define N_OV (sizeof g_ov / sizeof g_ov[0])

static void ov_regs(const struct ov *v)
{
	const uint32_t cx[10] = { 0x291, v->prims << 11, 0x2d3, v->amp, 0x1b1, v->vs_out, 0x207, v->pa_out, 0x1ff, v->max_out };
	os_shader(cx, 5, v->w32 ? 1u << 22 : 0u);
}

static void lot12d1_tests(void)
{
	/* UpdatePrimState: cx[0] the stages, cx[1] VGT_GS_OUT_PRIM_TYPE, uc[2] VGT_PRIMITIVE_TYPE. The types
	 * are bits 0-5 of both (gfx10.json): 0x13f - 0x3f + 2 = 0x102, 0xffff - 0x3f + 4 = 0xffc4 */
	uint32_t cx[4] = { 0x2d5, 0x0c0, 0x29b, 0x13f }, uc[6] = { 0, 0, 0, 0, 0x242, 0xffff };
	expect("update prim state: answers 0", sceAgcUpdatePrimState(cx, uc, 4), 0);
	expect("update prim state: the whole 6-bit field of cx[1], the rest kept", cx[3], 0x102);
	expect("update prim state: the whole 6-bit field of uc[2], the rest kept", uc[5], 0xffc4);
	for (uint32_t type = 0; type < N_TYPES; type++)
		type_test(NULL, type);
	cx[1] = 0x0e0;                                                       /* GS_EN */
	cx[3] = 0x103;
	sceAgcUpdatePrimState(cx, NULL, 1);
	expect("update prim state: GS_EN leaves cx[1]", cx[3], 0x103);
	cx[1] = 0x0c4;                                                       /* HS_EN */
	sceAgcUpdatePrimState(cx, NULL, 1);
	expect("update prim state: HS_EN leaves cx[1]", cx[3], 0x103);
	sceAgcUpdatePrimState(cx, uc, 17);
	expect("update prim state: with HS_EN a rectangle list only changes uc[2]", cx[3] == 0x103 && uc[5] == 0xffd1, 1);
	expect("update prim state: no arrays, 0", sceAgcUpdatePrimState(NULL, NULL, 4), 0);

	/* GetGsPrimPayload: SPI_SHADER_IDX_FORMAT (0x1c2) bits 0-3; the last write of a repeated register */
	static const struct { const char *what; uint32_t pairs[6]; uint8_t n; uint32_t want; } pay[] = {
		{ "0x12: bits 0-3 are 2, two 32-bit components", { 0x100, 0xffffffffu, 0x1c2, 0x12 }, 2, 8 },
		{ "0x21: bits 0-3 are 1", { 0x100, 0xffffffffu, 0x1c2, 0x21 }, 2, 0 },
		{ "a repeated register, the last write is 2", { 0x1c2, 0x01, 0x100, 0, 0x1c2, 0x02 }, 3, 8 },
		{ "a repeated register, the last write is 1", { 0x1c2, 0x02, 0x100, 0, 0x1c2, 0x01 }, 3, 0 },
		{ "a pair beyond the count is not the shader's", { 0x100, 0, 0x1c2, 0x02 }, 1, 0 },
	};
	uint32_t payload;
	for (unsigned i = 0; i < sizeof pay / sizeof pay[0]; i++) {
		char what[96];
		os_shader(pay[i].pairs, 3, 0);
		g_os[0x5b] = pay[i].n;
		payload = 0xffffffffu;
		snprintf(what, sizeof what, "gs prim payload: %s", pay[i].what);
		expect(what, sceAgcGetGsPrimPayload(&payload, g_os) == 0 ? payload : ~0u, pay[i].want);
	}
	expect("gs prim payload: no payload stops", d1_stops(1, NULL, g_os, 0, 0), 7);
	expect("gs prim payload: no shader stops", d1_stops(1, &payload, NULL, 0, 0), 7);
	os_shader(NULL, 2, 0);
	expect("gs prim payload: a count without a table stops", d1_stops(1, &payload, g_os, 0, 0), 7);

	/* GetGsOversubscription */
	uint32_t r[4];
	memset(r, 0xee, sizeof r);
	expect("oversubscription: budget 0, no shader -> 0 0", sceAgcGetGsOversubscription(r, NULL, 0, 0.5f) == 0 &&
	       r[0] == 0x260 && r[1] == 0 && r[2] == 0x81 && r[3] == 0, 1);
	sceAgcGetGsOversubscription(r, NULL, 0xffffffffu, 0.5f);
	expect("oversubscription: budget ~0 -> 0x7ff 0x7f0000", r[1] == 0x7ff && r[3] == 0x7f0000, 1);
	int octl = 0;
	for (unsigned i = 0; i < N_OV; i++) {
		const struct ov *v = &g_ov[i];
		uint32_t o[2] = { 0xeeeeeeeeu, 0xeeeeeeeeu };
		char what[128];
		ov_regs(v);
		memset(r, 0xee, sizeof r);
		snprintf(what, sizeof what, "oversubscription, %s: result and offsets", v->what);
		expect(what, sceAgcGetGsOversubscription(r, g_os, v->budget, v->factor) == 0 && r[0] == 0x260 && r[2] == 0x81, 1);
		snprintf(what, sizeof what, "oversubscription, %s: GE_PC_ALLOC", v->what);
		expect(what, r[1], v->pc);
		snprintf(what, sizeof what, "oversubscription, %s: LATE_ALLOC_GS", v->what);
		expect(what, r[3], v->rsrc4);
		ariel_agc_oversub_values(v->prims << 11, v->amp, v->vs_out, v->pa_out, v->max_out, v->w32 ? 1u << 22 : 0u,
					 v->budget, v->factor, o);
		snprintf(what, sizeof what, "oversubscription, %s: the value function gives the import's", v->what);
		expect(what, o[0] == r[1] && o[1] == r[3], 1);
		octl += r[1] != (v->pc ^ (i == 2 ? 2u : 0u));
	}
	expect("control: a changed expected value is seen (1 mismatch)", octl, 1);
	ov_regs(&g_ov[0]);
	expect("oversubscription: no array stops", d1_stops(2, NULL, g_os, 1u << 20, 0.5f), 7);
	expect("oversubscription: no shader with a budget stops", d1_stops(2, r, NULL, 1u << 20, 0.5f), 7);
	expect("oversubscription: a factor -1 stops", d1_stops(2, r, g_os, 1u << 20, -1.0f), 7);
	expect("oversubscription: a factor 4.0 stops", d1_stops(2, r, g_os, 1u << 20, 4.0f), 7);
	expect("oversubscription: a NaN factor stops", d1_stops(2, r, g_os, 1u << 20, __builtin_nanf("")), 7);
	expect("control: factor 2.0 does not stop", d1_stops(2, r, g_os, 1u << 20, 2.0f), 0);
	g_os[0x5b] = 4;
	expect("oversubscription: a missing register stops", d1_stops(2, r, g_os, 1u << 20, 0.5f), 7);
	ov_regs(&g_ov[0]);
	g_os_cx[9] = 0;
	expect("oversubscription: GE_MAX_OUTPUT_PER_SUBGROUP 0 stops", d1_stops(2, r, g_os, 1u << 20, 0.5f), 7);

	/* Set / GetShaderInstrumentation: kept verbatim */
	sceAgcSetShaderInstrumentation(0x80000005u);
	expect("instrumentation: the value handed back", sceAgcGetShaderInstrumentation(), 0x80000005u);
	sceAgcSetShaderInstrumentation(0);
	expect("instrumentation: cleared", sceAgcGetShaderInstrumentation(), 0);

	/* UpdateInterpolantMapping_10000: the ten inputs of interp_tests, no tail */
	uint32_t m[64];
	memset(m, 0xcc, sizeof m);
	shaders(g_own_in, N_OWN, g_own_out, 8);
	expect("update interpolants: answers 0", sceAgcUpdateInterpolantMapping_10000(m, g_gs, g_ps), 0);
	int um = 0;
	for (uint32_t i = 0; i < N_OWN; i++)
		um += m[2 * i] != 0x191u + i || m[2 * i + 1] != g_own_10000[i];
	expect("update interpolants: the ten values of the create form", um, 0);
	expect("update interpolants: no tail (entry 10 untouched)", m[2 * N_OWN] == 0xccccccccu && m[63] == 0xccccccccu, 1);
	sceAgcCreateInterpolantMapping_10000(m, g_gs, g_ps);
	expect("control: the create form writes entry 10", m[2 * N_OWN] == 0x191u + N_OWN && m[2 * N_OWN + 1] == N_OWN, 1);
	memset(m, 0xcc, sizeof m);
	shaders(NULL, 0, NULL, 0);
	sceAgcUpdateInterpolantMapping_10000(m, NULL, g_ps);
	expect("update interpolants: no inputs writes nothing", m[0], 0xccccccccu);
	expect("update interpolants: no pixel shader stops", d1_stops(3, m, NULL, 0, 0), 7);
}

/*
 * Lot 12d-2 (research/libSceAgc-spec/lots-12c-12d.md): FuseShaderHalves_0200, GetFusedShaderSize_0080. Headers
 * in their created form (absolute pointers), offsets written out here: 0x08 user_data, 0x10 code,
 * 0x20 sh_registers, 0x28 specials (0x0c the stages value), 0x30 input_semantics, 0x50
 * num_input_semantics, 0x54 u16 scratch, 0x5a type, 0x5c num_sh_registers. The expected registers
 * are worked out by hand from av-agc/shader-functions.md 3.5 (gfx10.json fields), not from agc_shader.c.
 */
int sceAgcFuseShaderHalves_0200(void *result, const void *front, const void *back, void *room);
int sceAgcFuseShaderHalves(void *result, const void *front, const void *back, void *room);
int sceAgcGetFusedShaderSize_0080(void *dst, const void *front, const void *back);

static uint8_t g_fh[0x60], g_bh[0x60], g_res[0x60];
static uint32_t g_fsh[16], g_bsh[32], g_room[32], g_fspec[12], g_bspec[12];
static uint8_t g_fcode[0x100] __attribute__((aligned(256))), g_bcode[0x100] __attribute__((aligned(256)));
static uint32_t g_fin[4], g_bin[4], g_bud[12];

static void hput64(uint8_t *h, size_t at, uint64_t v) { memcpy(h + at, &v, 8); }
static uint64_t hget64(const uint8_t *h, size_t at) { uint64_t v; memcpy(&v, h + at, 8); return v; }

static void half(uint8_t *h, uint8_t type, uint32_t *sh, const uint32_t *pairs, uint8_t n, uint32_t *spec,
		 uint32_t stages, void *code, uint32_t *in, uint32_t nin, uint16_t scratch, void *ud)
{
	memset(h, 0, 0x60);
	memset(spec, 0, 48);
	memcpy(sh, pairs, 8u * n);
	spec[2] = 0x2d5;
	spec[3] = stages;
	hput64(h, 0x08, (uintptr_t)ud);
	hput64(h, 0x10, (uintptr_t)code);
	hput64(h, 0x20, (uintptr_t)sh);
	hput64(h, 0x28, (uintptr_t)spec);
	hput64(h, 0x30, (uintptr_t)in);
	memcpy(h + 0x50, &nin, 4);
	memcpy(h + 0x54, &scratch, 2);
	h[0x5a] = type;
	h[0x5c] = n;
}

/* geometry halves: front {RSRC1_GS, RSRC2_GS}; back {LO_GS, HI_GS, RSRC1_GS, RSRC2_GS, LO_ES, HI_ES,
 * CHKSUM_GS}. front: VGPRS 5, GS_VGPR_COMP_CNT 1, FLOAT_MODE 0xc0; USER_SGPR 8, ES_VGPR_COMP_CNT 3,
 * OC_LDS_EN. back: VGPRS 2, DX10_CLAMP, GS_VGPR_COMP_CNT 2, FP16_OVFL; SCRATCH_EN, USER_SGPR 4,
 * ES_VGPR_COMP_CNT 1, LDS_SIZE 5, SHARED_VGPR_CNT 10. */
static const uint32_t g_gs_front[] = { 0x08a, 0x200c0005u, 0x08b, 0x00070010u };
static const uint32_t g_gs_back[] = { 0x088, 0x12345678u, 0x089, 0xab00u, 0x08a, 0xc0200002u, 0x08b, 0xa0290009u,
				      0x0c8, 0, 0x0c9, 0xcd00u, 0x080, 0x55u };
/* hull halves: front {CHKSUM_HS x2, RSRC1_HS, RSRC2_HS}; back {CHKSUM_HS, RSRC1_HS, CHKSUM_HS, RSRC2_HS,
 * LO_LS, HI_LS, LO_HS}. front: VGPRS 3, LS_VGPR_COMP_CNT 3; USER_SGPR 31, OC_LDS_EN (bit 7, not
 * taken), USER_SGPR_MSB. back: VGPRS 7, LS_VGPR_COMP_CNT 1, FP16_OVFL; USER_SGPR 2, LDS_SIZE 3,
 * SHARED_VGPR_CNT 6. */
static const uint32_t g_hs_front[] = { 0x100, 0x11u, 0x100, 0x22u, 0x10a, 0x30000003u, 0x10b, 0x080000beu };
static const uint32_t g_hs_back[] = { 0x100, 0x33u, 0x10a, 0x50000007u, 0x100, 0x44u, 0x10b, 0x600c0004u,
				      0x148, 0, 0x149, 0xef00u, 0x108, 0x9abcdef0u };

/* a second geometry pair, each half larger where the first pair had it smaller. front: VGPRS 4,
 * FLOAT_MODE 0xf0 (the back's stays); USER_SGPR 2, USER_SGPR_MSB, EXCP_EN 1, SHARED_VGPR_CNT 7. back:
 * VGPRS 9, GS_VGPR_COMP_CNT 1, DX10_CLAMP; USER_SGPR 9, ES_VGPR_COMP_CNT 2, OC_LDS_EN, LDS_SIZE 3,
 * SHARED_VGPR_CNT 3. */
static const uint32_t g_gs_front2[] = { 0x08b, 0x78000084u, 0x08a, 0x000f0004u };
static const uint32_t g_gs_back2[] = { 0x0c8, 0, 0x0c9, 0, 0x08a, 0x20200009u, 0x08b, 0x301e0012u };

static void gs_halves(uint32_t fstages, uint32_t bstages)
{
	half(g_fh, 4, g_fsh, g_gs_front, 2, g_fspec, fstages, g_fcode, g_fin, 3, 4, NULL);
	half(g_bh, 6, g_bsh, g_gs_back, 7, g_bspec, bstages, g_bcode, g_bin, 1, 9, g_bud);
}

static void hs_halves(uint32_t fstages, uint32_t bstages)
{
	half(g_fh, 5, g_fsh, g_hs_front, 4, g_fspec, fstages, g_fcode, g_fin, 2, 0, NULL);
	half(g_bh, 7, g_bsh, g_hs_back, 7, g_bspec, bstages, g_bcode, g_bin, 1, 0, g_bud);
}

static int regs_differ(const uint32_t *got, const uint32_t *want, unsigned pairs)
{
	int d = 0;
	for (unsigned i = 0; i < 2 * pairs; i++)
		d += got[i] != want[i];
	return d;
}

/* stop cases in a child: 1 fuse into g_res with room, 2 fuse with no room, 3 fuse with no result,
 * 4 size with no destination; the form before _0200: 6 fuse with room, 7 with no room, 8 with no result */
static int d2_stops(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint64_t sa[2];
		if (which == 1)
			sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room);
		else if (which == 2)
			sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, NULL);
		else if (which == 3)
			sceAgcFuseShaderHalves_0200(NULL, g_fh, g_bh, g_room);
		else if (which == 6)
			sceAgcFuseShaderHalves(g_res, g_fh, g_bh, g_room);
		else if (which == 7)
			sceAgcFuseShaderHalves(g_res, g_fh, g_bh, NULL);
		else if (which == 8)
			sceAgcFuseShaderHalves(NULL, g_fh, g_bh, g_room);
		else
			sceAgcGetFusedShaderSize_0080(which == 4 ? NULL : sa, g_fh, g_bh);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int fusion_untouched(void)
{
	for (unsigned i = 0; i < sizeof g_res; i++)
		if (g_res[i] != 0xee)
			return 0;
	for (unsigned i = 0; i < sizeof g_room / sizeof g_room[0]; i++)
		if (g_room[i] != 0xeeeeeeeeu)
			return 0;
	return 1;
}

/* SCRATCH_EN (RSRC2 bit 0) of the halves at dword 1 of the pair fpair / bpair of g_fsh / g_bsh, and the
 * header's scratch sizes: the stop for a front half that alone has the bit, its controls, the larger size */
static void scratch_tests(const char *stage, void (*halves)(uint32_t, uint32_t), unsigned fpair, unsigned bpair)
{
	char what[160];
	for (unsigned en = 0; en < 4; en++) {
		const uint32_t f = en & 1u, b = en >> 1;
		halves(0, 0);
		g_fsh[2 * fpair + 1] = (g_fsh[2 * fpair + 1] & ~1u) | f;
		g_bsh[2 * bpair + 1] = (g_bsh[2 * bpair + 1] & ~1u) | b;
		memset(g_res, 0xee, sizeof g_res);
		memset(g_room, 0xee, sizeof g_room);
		g_untouched = fusion_untouched;
		snprintf(what, sizeof what, f && !b ? "fuse %s: a front half alone with SCRATCH_EN stops, nothing written" :
			 "control: fuse %s, SCRATCH_EN front %u, back %u does not stop", stage, f, b);
		expect(what, d2_stops(1), f && !b ? 7 : 0);
		g_untouched = NULL;
		if (f && !b)
			continue;
		sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room);
		snprintf(what, sizeof what, "fuse %s, SCRATCH_EN front %u, back %u: the back half's", stage, f, b);
		expect(what, g_room[2 * bpair + 1] & 1u, b);
	}
	for (unsigned i = 0; i < 2; i++) {
		halves(0, 0);
		const uint16_t fs = i ? 5 : 12, bs = i ? 12 : 5;
		memcpy(g_fh + 0x54, &fs, 2);
		memcpy(g_bh + 0x54, &bs, 2);
		sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room);
		snprintf(what, sizeof what, "fuse %s: scratch %u and %u, the larger", stage, fs, bs);
		expect(what, g_res[0x54], 12);
	}
}

/* sceAgcFuseShaderHalves (title I; fusion-and-pixel-pipe-stat.md): the merge of _0200, whose words
 * lot12d2_tests works out by hand; the result's user_data the front half's */
static void fuse_first_form_tests(void)
{
	static uint32_t front_ud[12];
	static void (*const k_halves[2])(uint32_t, uint32_t) = { gs_halves, hs_halves };
	static const char *const k_name[2] = { "geometry", "hull" };
	static const uint8_t k_back[2] = { 6, 7 };
	uint8_t want[0x60];
	uint32_t want_room[32];
	char what[160];

	for (unsigned k = 0; k < 2; k++) {
		const uint32_t w32 = k ? 1u << 21 : 1u << 22;
		k_halves[k](0, 0);
		hput64(g_fh, 0x08, (uintptr_t)front_ud);
		memset(g_res, 0xee, sizeof g_res);
		memset(g_room, 0xee, sizeof g_room);
		sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room);
		memcpy(want, g_res, sizeof want);
		memcpy(want_room, g_room, sizeof want_room);
		memset(g_res, 0xee, sizeof g_res);
		memset(g_room, 0xee, sizeof g_room);
		snprintf(what, sizeof what, "first form, %s: answers 0", k_name[k]);
		expect(what, sceAgcFuseShaderHalves(g_res, g_fh, g_bh, g_room), 0);
		snprintf(what, sizeof what, "first form, %s: the registers of _0200", k_name[k]);
		expect(what, memcmp(g_room, want_room, sizeof g_room), 0);
		snprintf(what, sizeof what, "first form, %s: user data the front half's", k_name[k]);
		expect(what, hget64(g_res, 0x08), (long long)(uintptr_t)front_ud);
		snprintf(what, sizeof what, "first form control, %s: the header is not _0200's as it is", k_name[k]);
		expect(what, memcmp(g_res, want, sizeof want) != 0, 1);
		hput64(g_res, 0x08, 0);         /* what title I does after the call */
		snprintf(what, sizeof what, "first form, %s: the user data cleared, the header of _0200", k_name[k]);
		expect(what, memcmp(g_res, want, sizeof want), 0);

		/* the refusal title I compares with; nothing written */
		memset(g_res, 0xee, sizeof g_res);
		memset(g_room, 0xee, sizeof g_room);
		k_halves[k](w32, 0);
		snprintf(what, sizeof what, "first form, %s: wave sizes differ -> 0x8a6c0008, nothing written", k_name[k]);
		expect(what, sceAgcFuseShaderHalves(g_res, g_fh, g_bh, g_room) == (int)0x8a6c0008u && fusion_untouched(), 1);
		k_halves[k](w32, w32);
		snprintf(what, sizeof what, "first form control, %s: one wave size answers 0", k_name[k]);
		expect(what, sceAgcFuseShaderHalves(g_res, g_fh, g_bh, g_room), 0);
		k_halves[k](0, 0);
		g_bh[0x5a] = k_back[!k];
		snprintf(what, sizeof what, "first form, %s: the other stage's back half -> 0x8a6c0008", k_name[k]);
		expect(what, sceAgcFuseShaderHalves(g_res, g_fh, g_bh, g_room), (int)0x8a6c0008u);
	}
	gs_halves(0, 0);
	expect("first form control: a whole pair does not stop", d2_stops(6), 0);
	expect("first form: geometry halves with no room stop", d2_stops(7), 7);
	expect("first form: no result stops", d2_stops(8), 7);
}

static void lot12d2_tests(void)
{
	uint64_t fva = (uintptr_t)g_fcode;
	uint32_t flo = (uint32_t)(fva >> 8), fhi = (uint32_t)(fva >> 40 & 0xff);

	/* geometry */
	gs_halves(0, 0);
	memset(g_res, 0xee, sizeof g_res);
	memset(g_room, 0xee, sizeof g_room);
	expect("fuse geometry: answers 0", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	expect("fuse geometry: type 2", g_res[0x5a], 2);
	expect("fuse geometry: the registers are in the room", hget64(g_res, 0x20), (long long)(uintptr_t)g_room);
	expect("fuse geometry: the back half's count", g_res[0x5c], 7);
	/* RSRC1_GS: the back's with VGPRS 5 (the front's, larger) and GS_VGPR_COMP_CNT 2 (its own, larger).
	 * RSRC2_GS: SHARED_VGPR_CNT 10 (its own, larger), LDS_SIZE 5 and SCRATCH_EN its own, OC_LDS_EN and
	 * USER_SGPR 8 the front's, ES_VGPR_COMP_CNT 3 (the front's, larger) */
	const uint32_t gwant[] = { 0x088, 0x12345678u, 0x089, 0xab00u, 0x08a, 0xc0200005u, 0x08b, 0xa02f0011u,
				   0x0c8, flo, 0x0c9, 0xcd00u | fhi, 0x080, 0x55u };
	expect("fuse geometry: VGPRS and the GS component count, the larger", g_room[5], gwant[5]);
	expect("fuse geometry: RSRC2_GS", g_room[7], gwant[7]);
	expect("fuse geometry: PGM_LO_ES and MEM_BASE are the front half's code", g_room[9] == flo && g_room[11] == (0xcd00u | fhi), 1);
	expect("fuse geometry: the merged registers (RSRC1, RSRC2, LO/HI_ES; LO_GS, CHKSUM kept)", regs_differ(g_room, gwant, 7), 0);
	uint32_t gctl[14];
	memcpy(gctl, gwant, sizeof gctl);
	gctl[7] ^= 1u << 18;
	expect("control: a changed expected OC_LDS_EN is seen (1 mismatch)", regs_differ(g_room, gctl, 7), 1);
	expect("fuse geometry: the back half's own registers untouched", regs_differ(g_bsh, g_gs_back, 7), 0);
	expect("fuse geometry: code is the front half's", hget64(g_res, 0x10), (long long)(uintptr_t)g_fcode);
	expect("fuse geometry: input semantics the front half's",
	       hget64(g_res, 0x30) == (uintptr_t)g_fin && g_res[0x50] == 3, 1);
	expect("fuse geometry: the larger scratch", g_res[0x54], 9);
	expect("fuse geometry: user data null", hget64(g_res, 0x08), 0);
	expect("fuse geometry: specials the back half's", hget64(g_res, 0x28), (long long)(uintptr_t)g_bspec);

	/* the second pair: VGPRS 9 and the component counts the back's; USER_SGPR 2 and its MSB the front's
	 * though smaller, OC_LDS_EN clear as in the front half, SHARED_VGPR_CNT 7 the front's, larger */
	half(g_fh, 4, g_fsh, g_gs_front2, 2, g_fspec, 0, g_fcode, g_fin, 3, 12, NULL);
	half(g_bh, 6, g_bsh, g_gs_back2, 4, g_bspec, 0, g_bcode, g_bin, 1, 9, g_bud);
	g_bh[0x5d] = 0x11, g_bh[0x5e] = 0x22, g_bh[0x5f] = 0x33;
	memset(g_room, 0xee, sizeof g_room);
	expect("fuse geometry 2: answers 0", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	expect("fuse geometry 2: RSRC1_GS", g_room[5], 0x20200009u);
	expect("fuse geometry 2: LDS_SIZE and the ES component count the back half's", g_room[7] & 0x07fb0000u, 0x001a0000u);
	expect("fuse geometry 2: OC_LDS_EN the front half's", g_room[7] >> 18 & 1u, 0);
	expect("fuse geometry 2: USER_SGPR and its MSB the front half's", g_room[7] & 0x0800003eu, 0x08000004u);
	expect("fuse geometry 2: EXCP_EN the back half's", g_room[7] >> 7 & 0x1ffu, 0);
	expect("fuse geometry 2: SHARED_VGPR_CNT the larger", g_room[7] >> 28, 7);
	expect("fuse geometry 2: PGM_LO/HI_ES", g_room[1] == flo && g_room[3] == fhi, 1);
	expect("fuse geometry 2: the larger scratch, the front half's", g_res[0x54], 12);
	expect("fuse geometry 2: no pair written past the back half's four", g_room[8], 0xeeeeeeeeu);
	expect("fuse geometry 2: the header's last three bytes kept", g_res[0x5d] == 0x11 && g_res[0x5e] == 0x22 &&
	       g_res[0x5f] == 0x33, 1);
	/* the result over the back half's own header */
	expect("fuse geometry 2: into the back half's header", sceAgcFuseShaderHalves_0200((void *)g_bh, g_fh, g_bh, g_room), 0);
	expect("fuse geometry 2: that header is the result", !memcmp(g_bh, g_res, 0x60), 1);

	/* hull */
	hs_halves(1u << 21, 1u << 21);
	memset(g_res, 0xee, sizeof g_res);
	memset(g_room, 0xee, sizeof g_room);
	expect("fuse hull: answers 0 (both wave32)", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	expect("fuse hull: type 3", g_res[0x5a], 3);
	/* RSRC1_HS: VGPRS 7 and FP16_OVFL its own, LS_VGPR_COMP_CNT 3 the front's. RSRC2_HS: USER_SGPR 31 and
	 * the MSB the front's, LDS_SIZE 3 and SHARED_VGPR_CNT 6 its own, OC_LDS_EN (bit 7) its own, clear.
	 * Both SPI_SHADER_PGM_CHKSUM_HS entries its own. */
	const uint32_t hwant[] = { 0x100, 0x33u, 0x10a, 0x70000007u, 0x100, 0x44u, 0x10b, 0x680c003eu,
				   0x148, flo, 0x149, 0xef00u | fhi, 0x108, 0x9abcdef0u };
	expect("fuse hull: RSRC1_HS", g_room[3], hwant[3]);
	expect("fuse hull: RSRC2_HS", g_room[7], hwant[7]);
	expect("fuse hull: the merged registers (RSRC1, RSRC2, LO/HI_LS; the checksums and LO_HS kept)",
	       regs_differ(g_room, hwant, 7), 0);
	uint32_t hctl[14];
	memcpy(hctl, hwant, sizeof hctl);
	hctl[7] |= 0x80u;
	expect("control: the front half's OC_LDS_EN taken would be seen (1 mismatch)", regs_differ(g_room, hctl, 7), 1);
	expect("fuse hull: code is the back half's", hget64(g_res, 0x10), (long long)(uintptr_t)g_bcode);
	expect("fuse hull: user data cleared", hget64(g_res, 0x08), 0);
	expect("fuse hull: input semantics the back half's", hget64(g_res, 0x30) == (uintptr_t)g_bin && g_res[0x50] == 1, 1);
	/* USER_SGPR 1 in the front half, 2 in the back: the front's though smaller, the rest as it was */
	hs_halves(0, 0);
	g_fsh[7] = 0x08000082u;
	expect("fuse hull, the front's USER_SGPR smaller: answers 0", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	expect("fuse hull, the front's USER_SGPR smaller: RSRC2_HS", g_room[7], 0x680c0002u);
	hs_halves(0, 0);
	hput64(g_bh, 0x20, 0);
	expect("fuse hull: a back half without registers stops", d2_stops(1), 7);
	hs_halves(0, 0);
	expect("fuse hull: no room -> answers 0", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, NULL), 0);
	expect("fuse hull: no room -> the back half's own registers merged in place",
	       hget64(g_res, 0x20) == (uintptr_t)g_bsh && regs_differ(g_bsh, hwant, 7) == 0, 1);

	/* refusals and stops; a refusal writes nothing */
	memset(g_res, 0xee, sizeof g_res);
	memset(g_room, 0xee, sizeof g_room);
	gs_halves(1u << 22, 0);
	expect("fuse geometry: wave sizes differ -> 0x8a6c0008", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), (int)0x8a6c0008u);
	gs_halves(0, 1u << 22);
	expect("fuse geometry: wave sizes differ the other way -> 0x8a6c0008", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room),
	       (int)0x8a6c0008u);
	expect("fuse geometry: a refusal comes before the stop for no room", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, NULL),
	       (int)0x8a6c0008u);
	expect("fuse geometry: the refusals wrote nothing", g_res[0] == 0xee && g_res[0x5a] == 0xee && g_room[0] == 0xeeeeeeeeu &&
	       regs_differ(g_bsh, g_gs_back, 7) == 0, 1);
	gs_halves(1u << 21, 0);
	expect("control: HS_W32_EN differing on geometry halves is not checked", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	hs_halves(1u << 22, 0);
	expect("control: GS_W32_EN differing on hull halves is not checked", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), 0);
	hs_halves(1u << 21, 0);
	expect("fuse hull: wave sizes differ -> 0x8a6c0008", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), (int)0x8a6c0008u);
	gs_halves(0, 0);
	g_bh[0x5a] = 7;
	hput64(g_fh, 0x28, 0);
	expect("fuse: types 4 and 7 without specials -> 0x8a6c0008, no stop", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room),
	       (int)0x8a6c0008u);
	expect("fuse: types 4 and 7 -> 0x8a6c0008", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), (int)0x8a6c0008u);
	uint64_t sa[2] = { 0xeeee, 0xeeee };
	expect("fused size: types 4 and 7 -> 0x8a6c0008", sceAgcGetFusedShaderSize_0080(sa, g_fh, g_bh), (int)0x8a6c0008u);
	expect("fused size: a refusal writes nothing", sa[0] == 0xeeee && sa[1] == 0xeeee, 1);
	g_bh[0x5a] = 6;
	g_fh[0x5a] = 2;
	expect("fuse: a whole stage (2) as the front -> 0x8a6c0008", sceAgcFuseShaderHalves_0200(g_res, g_fh, g_bh, g_room), (int)0x8a6c0008u);
	expect("fused size: a whole stage (2) as the front -> 0x8a6c0008", sceAgcGetFusedShaderSize_0080(sa, g_fh, g_bh), (int)0x8a6c0008u);
	gs_halves(0, 0);
	expect("fused size: geometry -> 7 registers * 8 bytes, align 4",
	       sceAgcGetFusedShaderSize_0080(sa, g_fh, g_bh) == 0 && sa[0] == 56 && sa[1] == 4, 1);
	hs_halves(0, 0);
	expect("fused size: hull -> 56, align 4", sceAgcGetFusedShaderSize_0080(sa, g_fh, g_bh) == 0 && sa[0] == 56 && sa[1] == 4, 1);
	expect("fused size: no destination stops", d2_stops(4), 7);
	expect("control: fused size with a destination does not stop", d2_stops(5), 0);
	expect("fuse: no result stops", d2_stops(3), 7);
	gs_halves(0, 0);
	expect("fuse geometry: no room stops", d2_stops(2), 7);
	expect("control: the same halves with room do not stop", d2_stops(1), 0);
	hput64(g_fh, 0x28, 0);
	expect("fuse: a half without specials stops", d2_stops(1), 7);
	gs_halves(0, 0);
	g_fh[0x5c] = 1;                       /* the front half without RSRC2_GS */
	expect("fuse geometry: a front half without RSRC2_GS stops", d2_stops(1), 7);
	gs_halves(0, 0);
	g_bh[0x5c] = 5;                       /* the back half without HI_ES */
	expect("fuse geometry: a back half without HI_ES stops", d2_stops(1), 7);
	hs_halves(0, 0);
	g_bsh[4] = 0x10c;                     /* no second CHKSUM_HS: nothing reads the checksums */
	expect("fuse hull: a back half with one CHKSUM_HS does not stop", d2_stops(1), 0);
	g_bsh[2] = 0x10c;                     /* RSRC1_HS becomes another register */
	expect("fuse hull: a back half without RSRC1_HS stops", d2_stops(1), 7);
	scratch_tests("geometry", gs_halves, 1, 3);
	scratch_tests("hull", hs_halves, 3, 3);
}

/* 8. ariel-run --dump-shaders: types 2-7 written before relocation, deduped by header address */
static uint8_t g_dh[4][0x400] __attribute__((aligned(256)));
static uint8_t g_dcode[0x200] __attribute__((aligned(256)));

static long file_size(const char *dir, const char *name, uint8_t *buf, size_t cap)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f)
		return -1;
	long n = (long)fread(buf, 1, cap, f);
	fclose(f);
	return n;
}

static unsigned count_files(const char *dir)
{
	unsigned n = 0;
	DIR *d = opendir(dir);
	for (struct dirent *e; d && (e = readdir(d));)
		n += e->d_name[0] != '.';
	if (d)
		closedir(d);
	return n;
}

/* the build() header with header_size 0x400, copied into g_dh[i]; raw keeps the bytes as passed */
static void dump_header(unsigned i, uint8_t type, uint32_t lo, uint8_t *raw)
{
	build(type, lo);
	put32(0x40, sizeof g_blob);               /* header_size */
	memcpy(g_dh[i], g_blob, sizeof g_blob);
	memcpy(raw, g_blob, sizeof g_blob);
}

static void dump_tests(void)
{
	char dir[] = "/tmp/test_agc_shader_dump.XXXXXX";
	if (!mkdtemp(dir)) {
		expect("dump: a temporary folder", 0, 1);
		return;
	}
	for (unsigned i = 0; i < sizeof g_dcode; i++)
		g_dcode[i] = (uint8_t)(i * 7 + 1);
	static uint8_t raw3[0x400], raw2[0x400], raw1[0x400], buf[0x1000];
	void *s = NULL;

	/* off: a hull shader creates nothing */
	g_ariel.dump_shaders = NULL;
	dump_header(3, 3, 0x148, raw1);
	expect("dump off: create", sceAgcCreateShader(&s, g_dh[3], g_dcode), 0);
	expect("dump off: nothing written", count_files(dir), 0);

	g_ariel.dump_shaders = dir;
	dump_header(0, 3, 0x148, raw3);
	expect("dump: type 3 create", sceAgcCreateShader(&s, g_dh[0], g_dcode), 0);
	dump_header(1, 2, 0x0c8, raw2);
	expect("dump: type 2 create", sceAgcCreateShader(&s, g_dh[1], g_dcode), 0);
	dump_header(2, 1, 0x008, raw1);
	expect("dump: type 1 create", sceAgcCreateShader(&s, g_dh[2], g_dcode), 0);
	dump_header(0, 3, 0x148, raw3);           /* the same header address again, as passed */
	expect("dump: type 3 created again", sceAgcCreateShader(&s, g_dh[0], g_dcode), 0);

	expect("dump: six files (two shaders; no type 1, no second type 3)", count_files(dir), 6);
	long n = file_size(dir, "shader-0-t3.hdr", buf, sizeof buf);
	expect("dump: t3 .hdr is the header as passed", n == 0x400 && !memcmp(buf, raw3, 0x400), 1);
	n = file_size(dir, "shader-1-t2.hdr", buf, sizeof buf);
	expect("dump: t2 .hdr is the header as passed", n == 0x400 && !memcmp(buf, raw2, 0x400), 1);
	n = file_size(dir, "shader-0-t3.code", buf, sizeof buf);
	expect("dump: t3 .code is the code", n == (long)sizeof g_dcode && !memcmp(buf, g_dcode, sizeof g_dcode), 1);
	n = file_size(dir, "shader-1-t2.code", buf, sizeof buf);
	expect("dump: t2 .code is the code", n == (long)sizeof g_dcode && !memcmp(buf, g_dcode, sizeof g_dcode), 1);
	expect("dump: no type 1 file", file_size(dir, "shader-2-t1.hdr", buf, sizeof buf), -1);
	expect("dump: no second dump of the same header", file_size(dir, "shader-2-t3.hdr", buf, sizeof buf), -1);
	uint64_t base = (uintptr_t)g_dcode;
	char want[96];
	n = file_size(dir, "shader-0-t3.txt", buf, sizeof buf - 1);
	buf[n < 0 ? 0 : n] = 0;
	snprintf(want, sizeof want, "\nsh 0x148=%#x\nsh 0x149=%#x\n", (uint32_t)(base >> 8),
		 0xab00u | (uint32_t)(base >> 40 & 0xff));
	expect("dump: t3 .txt has PGM_LO/HI_LS with the code's address", strstr((char *)buf, want) != NULL, 1);
	snprintf(want, sizeof want, "header %p\n", (void *)g_dh[0]);
	expect("dump: t3 .txt starts with the header's address", !strncmp((char *)buf, want, strlen(want)), 1);
	n = file_size(dir, "shader-1-t2.txt", buf, sizeof buf - 1);
	buf[n < 0 ? 0 : n] = 0;
	snprintf(want, sizeof want, "\nsh 0xc8=%#x\n", (uint32_t)(base >> 8));
	expect("dump: t2 .txt has PGM_LO_ES with the code's address", strstr((char *)buf, want) != NULL, 1);

	g_ariel.dump_shaders = NULL;
	static const char *const names[] = { "shader-0-t3.hdr", "shader-0-t3.code", "shader-0-t3.txt",
					     "shader-1-t2.hdr", "shader-1-t2.code", "shader-1-t2.txt" };
	for (unsigned i = 0; i < 6; i++) {
		char path[512];
		snprintf(path, sizeof path, "%s/%s", dir, names[i]);
		unlink(path);
	}
	rmdir(dir);
}

/* sceAgcLinkShaders with a pixel shader: the mapping is the _0100 form's, and each refusal */
static void link_tests(void)
{
	static uint32_t sp[12];
	const void *ps = sp;
	uint32_t cx[2 * 34], uc[2 * 3];
	sp[0] = 0x25b, sp[1] = 0x222, sp[2] = 0x2d5, sp[8] = 0x29b, sp[9] = 1, sp[10] = 0x262, sp[11] = 4;
	shaders(g_own_in, N_OWN, g_own_out, 8);
	memcpy(g_gs + 0x28, &ps, 8);
	g_gs[0x5a] = 2, g_ps[0x5a] = 1;
	expect("link, a pixel shader: answers 0", sceAgcLinkShaders(cx, uc, NULL, g_gs, g_ps, 2), 0);
	expect("link, a pixel shader: the prim state's pairs", cx[0] == 0x2d5 && cx[2] == 0x29b && cx[3] == 1 && uc[1] == 0x222 &&
	       uc[3] == 4 && uc[5] == 2, 1);
	int miss = 0;
	for (uint32_t i = 0; i < 32; i++)
		miss += cx[4 + 2 * i] != 0x191u + i || cx[5 + 2 * i] != (i < N_OWN ? g_own_0100[i] : i);
	expect("link, a pixel shader: context[2-33] the _0100 mapping", miss, 0);

	/* each refusal: one thing changed in the call that linked */
	static const char *const what[] = {
		"no primitive array", "no vertex shader", "vertex outputs without a table", "33 pixel inputs",
		"pixel inputs without a table", "a compute shader as the pixel shader",
	};
	for (unsigned k = 0; k < 6; k++) {
		char line[96];
		const uint64_t zero = 0;
		const uint32_t n33 = 33;
		shaders(g_own_in, N_OWN, g_own_out, 8);
		memcpy(g_gs + 0x28, &ps, 8);
		g_gs[0x5a] = 2, g_ps[0x5a] = k == 5 ? 0 : 1;
		if (k == 2)
			memcpy(g_gs + 0x38, &zero, 8);
		if (k == 3)
			memcpy(g_ps + 0x50, &n33, 4);
		if (k == 4)
			memcpy(g_ps + 0x30, &zero, 8);
		memset(cx, 0xee, sizeof cx);
		memset(uc, 0xee, sizeof uc);
		snprintf(line, sizeof line, "link: %s refused, nothing written", what[k]);
		int answer = sceAgcLinkShaders(cx, k == 0 ? NULL : uc, NULL, k == 1 ? NULL : g_gs, g_ps, 2);
		expect(line, answer == (int)0x8a6c0005u && cx[0] == 0xeeeeeeeeu && cx[67] == 0xeeeeeeeeu && uc[0] == 0xeeeeeeeeu, 1);
	}
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	/* 1. a pixel shader: relocation, code, program registers, the object handed back */
	build(1, 0x008);
	void *s = NULL;
	expect("pixel shader: result", sceAgcCreateShader(&s, g_blob, g_code), 0);
	expect("the object is the header itself", s == (void *)g_blob, 1);
	expect("pointers relocated in place", check_relocated(0), 0);
	expect("code bound", (long long)get64(H_CODE), (long long)(uintptr_t)g_code);
	uint64_t base = (uintptr_t)g_code;
	expect("PGM_LO_PS = code >> 8", get32(B_SH + 4), (uint32_t)(base >> 8));
	expect("PGM_HI_PS MEM_BASE = code >> 40, upper bits kept", get32(B_SH + 12), 0xab00u | (uint32_t)(base >> 40 & 0xff));
	expect("the next register untouched", get32(B_SH + 20), 0x1234);
	expect("the register offsets untouched", get32(B_SH + 0) == 0x008 && get32(B_SH + 8) == 0x009, 1);

	/* 2. the other types with a program register, and one without */
	static const struct { uint8_t type; uint32_t lo; } t[] = { { 0, 0x20c }, { 2, 0x0c8 }, { 3, 0x148 }, { 6, 0x088 }, { 7, 0x108 } };
	for (unsigned i = 0; i < 5; i++) {
		build(t[i].type, t[i].lo);
		char what[48];
		snprintf(what, sizeof what, "type %u: PGM_LO %#x patched", t[i].type, t[i].lo);
		expect(what, sceAgcCreateShader(&s, g_blob, g_code) == 0 && get32(B_SH + 4) == (uint32_t)(base >> 8), 1);
	}
	build(4, 0x0c8);
	expect("type 4 (no program register): result", sceAgcCreateShader(&s, g_blob, g_code), 0);
	expect("type 4: registers untouched", get32(B_SH + 4), 0);
	expect("type 4: still relocated", check_relocated(0), 0);
	for (uint8_t none = 5; none <= 8; none += 3) {
		char what[64];
		build(none, 0x148);
		snprintf(what, sizeof what, "type %u: no program register written", none);
		expect(what, sceAgcCreateShader(&s, g_blob, g_code) == 0 && get32(B_SH + 4) == 0 && get32(B_SH + 12) == 0xab00u, 1);
	}

	/* 3. the stops */
	expect("a wrong magic stops", stops(1, 0x008, 1), 7);
	expect("misaligned code stops", stops(1, 0x008, 2), 7);
	expect("a program address already in the header stops", stops(1, 0x008, 3), 7);
	expect("PGM_HI not next to PGM_LO stops", stops(1, 0x008, 4), 7);
	expect("a code size not in whole dwords stops", stops(1, 0x008, 5), 7);
	expect("type 9 (not seen) stops", stops(9, 0x088, 0), 7);
	expect("a back half (type 6) with only PGM_LO_ES stops", stops(6, 0x0c8, 0), 7);
	expect("a pixel shader without PGM_LO_PS stops", stops(1, 0x0c8, 0), 7);

	/* 4. sceAgcCreatePrimState from the geometry shader's specials (offsets written out here:
	 * 0x00 GE_CNTL, 0x08 VGT_SHADER_STAGES_EN, 0x20 VGT_GS_OUT_PRIM_TYPE, 0x28 GE_USER_VGPR_EN) */
	build(2, 0x0c8);
	put32(B_SPEC + 0x00, 0x25b); put32(B_SPEC + 0x04, 0x111);
	put32(B_SPEC + 0x08, 0x2d5); put32(B_SPEC + 0x0c, 0x0c0);         /* no GS_EN */
	put32(B_SPEC + 0x20, 0x29b); put32(B_SPEC + 0x24, 0x003);
	put32(B_SPEC + 0x28, 0x262); put32(B_SPEC + 0x2c, 0x005);
	void *gs = NULL;
	sceAgcCreateShader(&gs, g_blob, g_code);
	uint32_t r[10];
	memset(r, 0xee, sizeof r);
	expect("prim state: result", sceAgcCreatePrimState(r, r + 4, NULL, gs, 4), 0);
	expect("cx[0] = the stages pair", r[0] == 0x2d5 && r[1] == 0x0c0, 1);
	expect("cx[1] without GS_EN: VGT_GS_OUT_PRIM_TYPE = triangles for a triangle list", r[2] == 0x29b && r[3] == 2, 1);
	expect("uc[0] = GE_CNTL", r[4] == 0x25b && r[5] == 0x111, 1);
	expect("uc[1] = GE_USER_VGPR_EN", r[6] == 0x262 && r[7] == 0x005, 1);
	expect("uc[2] = VGT_PRIMITIVE_TYPE", r[8] == 0x242 && r[9] == 4, 1);
	for (uint32_t type = 0; type < N_TYPES; type++)
		type_test(gs, type);
	put32(B_SPEC + 0x0c, 0x0e0);                                        /* GS_EN */
	sceAgcCreatePrimState(r, NULL, NULL, gs, 4);
	expect("cx[1] with GS_EN: the shader's own pair", r[2] == 0x29b && r[3] == 3, 1);
	expect("neither array: success", sceAgcCreatePrimState(NULL, NULL, NULL, NULL, 4), 0);
	expect("no geometry shader stops", prim_stops(NULL, NULL), 7);
	rect_list_tests();
	hull_prim_tests(gs);
	vert_grp_tests();

	/* 4b. sceAgcLinkShaders (title H; av-agc/shader-functions.md 3.4): context[0-1] the prim state's
	 * pairs, context[2-33] the 32 interpolant registers (no pixel shader: the identity, 0x191 + n =
	 * n), primitive[0-2] the uconfig pairs; refusals answer 0x8a6c0005 and write nothing */
	{
		uint32_t cx[2 * 34 + 2], uc[2 * 3 + 2];
		memset(cx, 0xee, sizeof cx);
		memset(uc, 0xee, sizeof uc);
		expect("link: answers 0", sceAgcLinkShaders(cx, uc, NULL, gs, NULL, 4), 0);
		expect("link: context[0-1] = the prim state's", cx[0] == 0x2d5 && cx[1] == 0x0e0 && cx[2] == 0x29b && cx[3] == 3, 1);
		int idn = 0;
		for (uint32_t i = 0; i < 32; i++)
			idn += cx[4 + 2 * i] != 0x191u + i || cx[5 + 2 * i] != i;
		expect("link: context[2-33] the identity mapping", idn, 0);
		expect("link: 34 pairs written, no more", cx[68] == 0xeeeeeeeeu && cx[69] == 0xeeeeeeeeu, 1);
		expect("link: primitive[0-2]", uc[0] == 0x25b && uc[1] == 0x111 && uc[2] == 0x262 && uc[3] == 0x005 &&
		       uc[4] == 0x242 && uc[5] == 4, 1);
		expect("link: 3 pairs written, no more", uc[6], 0xeeeeeeeeu);
		memset(cx, 0xee, sizeof cx);
		memset(uc, 0xee, sizeof uc);
		expect("link: a reserved pointer refused", sceAgcLinkShaders(cx, uc, cx, gs, NULL, 4), (int)0x8a6c0005u);
		expect("link: a GS as the pixel shader refused", sceAgcLinkShaders(cx, uc, NULL, gs, gs, 4), (int)0x8a6c0005u);
		memset(g_ps, 0, sizeof g_ps);                           /* type 0 (CS) */
		expect("link: a CS as the vertex shader refused", sceAgcLinkShaders(cx, uc, NULL, g_ps, NULL, 4),
		       (int)0x8a6c0005u);
		expect("link: no array", sceAgcLinkShaders(NULL, uc, NULL, gs, NULL, 4), (int)0x8a6c0005u);
		expect("link: the refusals wrote nothing (control of the writes above)",
		       cx[0] == 0xeeeeeeeeu && cx[3] == 0xeeeeeeeeu && uc[0] == 0xeeeeeeeeu, 1);
	}
	link_tests();

	/* 5. sceAgcCreateInterpolantMapping_10000 (research/libSceAgc-spec.md) */
	interp_tests();
	interp_0100_tests();

	/* 6. lot 12d-1 */
	lot12d1_tests();

	/* 7. lot 12d-2 */
	lot12d2_tests();
	fuse_first_form_tests();

	/* 8. ariel-run --dump-shaders */
	dump_tests();

	/* control: one expected relocated address changed must give exactly one mismatch */
	build(1, 0x008);
	sceAgcCreateShader(&s, g_blob, g_code);
	int ctl = check_relocated(1);
	g_checks++;
	if (ctl != 1) {
		printf("[bad] control: a changed expected address gave %d mismatches, want 1\n", ctl);
		g_bad++;
	} else {
		printf("[agc_shader] control: a changed expected address is seen (1 mismatch)\n");
	}

	printf("[agc_shader] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
