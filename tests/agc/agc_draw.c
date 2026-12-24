// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Part II, step B: a PS5 title's own vertex and pixel shaders drawing through the SDK.
 *
 *   agc_draw --vs V.hdr V.code --ps P.hdr P.code --template-vs T.asb --template-ps T.asb
 *            [--size WxH] [--image FILE.rgba] [--control no-draw|scale2] [--kms SECONDS]
 *            [--prim sdk|title|title-ge|title-stages]
 *
 * V / P are a title's AGC shader headers and programs (tools/ps5scan/ps5scan.py shaders --extract,
 * under private/; nothing of a title is in this program). The pair this was written for is a
 * title's blit: an NGG vertex shader that places a full-screen strip from the vertex id alone
 * (no inputs, no user data), and a pixel shader that reads its position (SPI_PS_INPUT_ENA
 * POS_X/Y_FLOAT), computes uv = pos * scale + bias from 8 constants (a V# in s[12:15],
 * s_buffer_load_dwordx8: scale in dwords 0-1, bias in 4-5), samples a 2D texture (T# s[0:7],
 * S# s[8:11]) and exports 32-bit RGBA to MRT0. The user SGPR layout is checked against the header
 * (16 user SGPRs) but read from the code, as the workload offsets of agc_cs are.
 *
 * The SDK objects (struct ariel_vs / ariel_ps, draw.h) are first loaded from SDK blobs (the
 * templates: for the device-dependent registers the AGC header does not carry, RSRC3_GS, RSRC4_GS,
 * GE_PC_ALLOC, which the loader fills from the running device); then the title's code replaces theirs and every register the header carries is
 * written as the header holds it: VS RSRC1/2_GS, SPI_VS_OUT_CONFIG, SPI_SHADER_POS_FORMAT,
 * SPI_SHADER_IDX_FORMAT, PA_CL_VS_OUT_CNTL, VGT_GS_ONCHIP_CNTL, GE_MAX_OUTPUT_PER_SUBGROUP,
 * GE_NGG_SUBGRP_CNTL, VGT_GS_INSTANCE_CNT; PS RSRC1/2_PS, SPI_PS_INPUT_ENA / ADDR, SPI_PS_IN_CONTROL,
 * SPI_BARYC_CNTL, SPI_SHADER_Z / COL_FORMAT, CB_SHADER_MASK, DB_SHADER_CONTROL, PA_SC_SHADER_CONTROL
 * (names: Mesa src/amd/registers/gfx10.json). The header's specials (GE_CNTL, VGT_SHADER_STAGES_EN)
 * are compared with the SDK's primitive state and printed; by default (--prim sdk) the SDK's are used
 * (the title's VGT_SHADER_STAGES_EN lacks ES_EN and MAX_PRIMGRP_IN_WAVE). --prim title writes both
 * of the title's values instead, title-ge only its GE_CNTL, title-stages only its
 * VGT_SHADER_STAGES_EN: AnyPS5 6c1efc7 core/libs/prx/libSceAgc/Shader/src/PrimState.cpp
 * (sceAgcCreatePrimState, level 3) copies both from the header's specials unchanged into the
 * register lists the title writes, so the PS5's command stream is expected to carry them as they are.
 * The primitive type is a triangle strip of 4 vertices (VGT_DI_PRIM_TYPE DI_PT_TRISTRIP 6,
 * gfx10.json): the vertex shader's corners for ids 0..3 are (-1,-1) (1,-1) (-1,1) (1,1).
 *
 * Expected: target W x H R8G8B8A8 linear, texture (W/2) x (H/2) RGBA8 linear (a hash pattern),
 * nearest, clamp; scale (1/W, 1/H), bias 0: pixel (x, y) samples texel ((x+0.5)/2, (y+0.5)/2) =
 * texel (x/2, y/2), 1/4 or 3/4 into it; RGBA8 -> float -> 32-bit export -> UNORM8 gives the byte
 * back, so every pixel equals its texel bit for bit. Controls: no-draw (the clear stays), scale2
 * (scale (2/W, 2/H): the shader's constants are read, the image is not the expected one).
 *
 * --image FILE.rgba: the texture is a raw RGBA8 image of the target's size (pixel = texel, the same
 * exactness argument). --kms S (the author's window: the graphical session stopped): the targets
 * are the display's two scanout buffers (XRGB8888 = B8G8R8A8: the expected pixel is the texel with
 * R and B swapped); frame 0 judged in every pixel, shown by a modeset, then for S seconds the blit
 * into the buffer off screen, a 64-pixel spot check, a flip on vblank; the last frame judged in
 * every pixel. --control no-draw with --kms: every frame must be seen wrong.
 *
 * Exit: 0 ok, 1 setup / header refused, 2 fence timeout, 3 pixels wrong (or a control not seen),
 * 4 scanout check failed, 9 a flip event never arrived.
 */
#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/compute.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/draw.h"
#include "ariel/gfx.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "../graphics/texel.h"

#define TIMEOUT_NS      3000000000ull
#define FLIP_TIMEOUT_MS 1000
#define NBUF            2u
#define CLEAR           0x11223344u
#define AGC_MAGIC       0x34333231u
#define AGC_VERSION     0x18u
/* byte addresses (Mesa gfx10.json) */
#define SPI_SHADER_PGM_RSRC1_PS 0xB028u
#define SPI_SHADER_PGM_RSRC2_PS 0xB02Cu
#define SPI_SHADER_USER_DATA_PS_0 0xB030u
#define SPI_SHADER_PGM_RSRC1_GS 0xB228u
#define SPI_SHADER_PGM_RSRC2_GS 0xB22Cu
#define SPI_VS_OUT_CONFIG       0x286C4u
#define SPI_PS_INPUT_ENA        0x286CCu
#define SPI_PS_INPUT_ADDR       0x286D0u
#define SPI_PS_IN_CONTROL       0x286D8u
#define SPI_BARYC_CNTL          0x286E0u
#define SPI_SHADER_IDX_FORMAT   0x28708u
#define SPI_SHADER_POS_FORMAT   0x2870Cu
#define SPI_SHADER_Z_FORMAT     0x28710u
#define SPI_SHADER_COL_FORMAT   0x28714u
#define GE_MAX_OUTPUT_PER_SUBGROUP 0x287FCu
#define DB_SHADER_CONTROL       0x2880Cu
#define PA_CL_VS_OUT_CNTL       0x2881Cu
#define CB_SHADER_MASK          0x2823Cu
#define VGT_GS_ONCHIP_CNTL      0x28A44u
#define GE_NGG_SUBGRP_CNTL      0x28B4Cu
#define VGT_GS_INSTANCE_CNT     0x28B90u
#define PA_SC_SHADER_CONTROL    0x28C40u
#define DI_PT_TRISTRIP          6u

struct reg { uint32_t addr, value; };
struct agc {
	uint8_t type;
	unsigned n;
	struct reg r[64];
	uint32_t ge_cntl, stages_en;
	bool has_ge_cntl, has_stages;
};

static void *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "[error] %s: %s\n", path, strerror(errno));
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(sz > 0 ? (size_t)sz : 1);
	if (!p || fread(p, 1, (size_t)sz, f) != (size_t)sz) {
		fclose(f);
		free(p);
		return NULL;
	}
	fclose(f);
	*n = (size_t)sz;
	return p;
}

static uint32_t rd32(const uint8_t *b, size_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint64_t rd64(const uint8_t *b, size_t o) { uint64_t v; memcpy(&v, b + o, 8); return v; }

/* struct Shader (AnyPS5 SceShaders.hpp; offsets relative to the field: tools/ps5scan/ps5scan.py) */
static int parse(const uint8_t *h, size_t n, struct agc *a)
{
	memset(a, 0, sizeof *a);
	if (n < 0x60 || rd32(h, 0) != AGC_MAGIC || rd32(h, 4) != AGC_VERSION || rd32(h, 0x40) != n)
		return -1;
	a->type = h[0x5a];
	const unsigned ncx = h[0x5b], nsh = h[0x5c];
	const size_t cx = 0x18 + rd64(h, 0x18), sh = 0x20 + rd64(h, 0x20), sp = 0x28 + rd64(h, 0x28);
	if ((ncx && cx + 8u * ncx > n) || (nsh && sh + 8u * nsh > n) || ncx + nsh > 64)
		return -1;
	for (unsigned k = 0; k < nsh; k++)
		a->r[a->n++] = (struct reg){ 0xB000u + 4 * rd32(h, sh + 8 * k), rd32(h, sh + 8 * k + 4) };
	for (unsigned k = 0; k < ncx; k++)
		a->r[a->n++] = (struct reg){ 0x28000u + 4 * rd32(h, cx + 8 * k), rd32(h, cx + 8 * k + 4) };
	/* specials: ge_cntl {offset, value}, vgt_shader_stages_en {offset, value} (uconfig / context dwords) */
	if (sp + 16 <= n && rd32(h, 0x58) & 0xFFFF) {
		a->ge_cntl = rd32(h, sp + 4), a->has_ge_cntl = rd32(h, sp) != 0;
		a->stages_en = rd32(h, sp + 12), a->has_stages = rd32(h, sp + 8) != 0;
	}
	return 0;
}

static bool get(const struct agc *a, uint32_t addr, uint32_t *v)
{
	for (unsigned k = 0; k < a->n; k++)
		if (a->r[k].addr == addr) {
			*v = a->r[k].value;
			return true;
		}
	return false;
}

static int need(const struct agc *a, uint32_t addr, uint32_t *v, const char *name)
{
	if (get(a, addr, v))
		return 0;
	fprintf(stderr, "[error] the header does not set %s\n", name);
	return -1;
}

/* the title's code at a 256-byte aligned address, followed by the prefetch padding (compute.h) */
static bool place_code(struct ariel_heap *heap, const uint8_t *code, size_t n, uint64_t *va)
{
	struct ariel_alloc a;
	if (!ariel_heap_alloc(heap, n + ARIEL_CS_PREFETCH_PAD, 256, &a))
		return false;
	memcpy(a.cpu, code, n);
	uint32_t *pad = (uint32_t *)((uint8_t *)a.cpu + n);
	for (unsigned i = 0; i < ARIEL_CS_PREFETCH_PAD / 4; i++)
		pad[i] = ARIEL_S_CODE_END;
	*va = a.va;
	return true;
}

/* the pattern (texel.h) */
static uint32_t texel(uint32_t u, uint32_t v)
{
	return texel_pattern(u, v, 0);
}

static size_t read_blob(const char *path, uint32_t *buf, size_t cap)
{
	size_t n = 0;
	void *p = slurp(path, &n);
	if (!p || n > cap) {
		free(p);
		return 0;
	}
	memcpy(buf, p, n);
	free(p);
	return n;
}

struct blit {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_prim_state pst;
	uint32_t user[16];
};

/* one frame: clear, the title's blit into rt (unless no_draw), fence. 0 ok, 1 setup, 2 hang */
static int render(struct ariel_ring *ring, const struct blit *b, const struct ariel_color_target *rt, uint64_t va,
		  unsigned w, unsigned h, bool no_draw)
{
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	bool ok = ariel_cmd_fill(&fr.cb, va, rt->size_bytes, CLEAR, true);
	ok &= ariel_cmd_gfx_default_state(&fr.cb, &b->g);
	ok &= ariel_cmd_set_color_target(&fr.cb, 0, rt);
	ok &= ariel_cmd_set_vs(&fr.cb, &b->vs);
	ok &= ariel_cmd_set_prim_state(&fr.cb, &b->pst);
	ok &= ariel_cmd_set_ps(&fr.cb, &b->ps);
	ok &= ariel_cmd_set_sh_regs(&fr.cb, SPI_SHADER_USER_DATA_PS_0, b->user, 16);
	ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
	if (!no_draw)
		ok &= ariel_cmd_draw_auto(&fr.cb, 4);
	if (!ok) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] the frame's fence did not signal (GPU hang?)\n");
		return 2;
	}
	return 0;
}

/* the expected pixel: texel (x * tw / w, y * th / h) for a target 1x or 2x the texture (both exact:
 * see the header), in the target's byte order (bgra: B8G8R8A8, the scanout's XRGB8888) */
static const uint32_t *g_tex;
static unsigned g_tw, g_div;
static bool g_bgra;
static uint32_t want_px(unsigned x, unsigned y)
{
	uint32_t t = g_tex ? g_tex[(uint64_t)(y / g_div) * g_tw + x / g_div] : texel(x / g_div, y / g_div);
	return g_bgra ? (t & 0xFF00FF00u) | (t >> 16 & 0xFFu) | (t & 0xFFu) << 16 : t;
}

/* every pixel of an image against want_px(); prints the first wrong ones and, if any, a map */
static uint64_t judge(const uint32_t *img, unsigned w, unsigned h, unsigned rdw, bool quiet, uint64_t *cleared)
{
	uint64_t wrong = 0;
	unsigned shown = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
	char map[18][65];
	memset(map, '.', sizeof map);
	*cleared = 0;
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			const uint32_t got = img[(uint64_t)y * rdw + x], want = want_px(x, y);
			*cleared += got == CLEAR;
			if (got == want)
				continue;
			wrong++;
			x0 = x < x0 ? x : x0, y0 = y < y0 ? y : y0, x1 = x > x1 ? x : x1, y1 = y > y1 ? y : y1;
			map[y * 18 / h][x * 64 / w] = '#';
			if (!quiet && shown++ < 8)
				printf("[px] (%u, %u) 0x%08x, expected 0x%08x\n", x, y, got, want);
		}
	if (wrong && !quiet) {
		printf("[map] wrong pixels in x %u..%u, y %u..%u ('#': a cell with one)\n", x0, x1, y0, y1);
		for (unsigned r = 0; r < 18; r++) {
			map[r][64] = 0;
			printf("[map] %s\n", map[r]);
		}
	}
	return wrong;
}

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

int main(int argc, char **argv)
{
	const char *vsh = NULL, *vsc = NULL, *psh = NULL, *psc = NULL, *tvs = NULL, *tps = NULL, *ctl = "", *image = NULL;
	const char *prim = "sdk";
	unsigned w = 640, h = 360;
	double kms = 0;
	static const struct option opts[] = {
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' },
		{ "template-vs", required_argument, 0, 'V' }, { "template-ps", required_argument, 0, 'P' },
		{ "size", required_argument, 0, 's' }, { "control", required_argument, 0, 'c' },
		{ "kms", required_argument, 0, 'k' }, { "image", required_argument, 0, 'i' },
		{ "prim", required_argument, 0, 'm' }, { 0, 0, 0, 0 } };
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 'v': vsh = optarg; vsc = optind < argc ? argv[optind++] : NULL; break;
		case 'p': psh = optarg; psc = optind < argc ? argv[optind++] : NULL; break;
		case 'V': tvs = optarg; break;
		case 'P': tps = optarg; break;
		case 's': if (sscanf(optarg, "%ux%u", &w, &h) != 2) return 1; break;
		case 'c': ctl = optarg; break;
		case 'k': kms = atof(optarg); break;
		case 'i': image = optarg; break;
		case 'm': prim = optarg; break;
		default: return 1;
		}
	}
	const bool no_draw = !strcmp(ctl, "no-draw"), scale2 = !strcmp(ctl, "scale2");
	const bool title_ge = !strcmp(prim, "title") || !strcmp(prim, "title-ge");
	const bool title_st = !strcmp(prim, "title") || !strcmp(prim, "title-stages");
	if (!vsh || !vsc || !psh || !psc || !tvs || !tps || w < 4 || h < 4 || w % 2 || h % 2 || w > 4096 || h > 4096 ||
	    (*ctl && !no_draw && !scale2) || (strcmp(prim, "sdk") && !title_ge && !title_st) || kms < 0 || kms > 600 || (kms && scale2)) {
		fprintf(stderr, "usage: %s --vs V.hdr V.code --ps P.hdr P.code --template-vs T.asb --template-ps T.asb\n"
			"  [--size WxH (even)] [--image FILE.rgba (raw RGBA8, the target's size)] [--control no-draw|scale2]\n"
			"  [--kms SECONDS (into the scanout buffers, flipped; the screen's size)]\n"
			"  [--prim sdk|title|title-ge|title-stages (whose GE_CNTL / VGT_SHADER_STAGES_EN)]\n", argv[0]);
		return 1;
	}
	size_t n[4];
	uint8_t *vh = slurp(vsh, &n[0]), *vc = slurp(vsc, &n[1]), *ph = slurp(psh, &n[2]), *pc = slurp(psc, &n[3]);
	struct agc av, ap;
	if (!vh || !vc || !ph || !pc || n[1] % 4 || n[3] % 4 || parse(vh, n[0], &av) || parse(ph, n[2], &ap)) {
		fprintf(stderr, "[error] AGC headers refused\n");
		return 1;
	}
	if (av.type != 2 || ap.type != 1) {
		fprintf(stderr, "[error] expected a type 2 (NGG vertex) header and a type 1 (pixel) header; got %u and %u\n",
			av.type, ap.type);
		return 1;
	}
	uint32_t ps_rsrc2;
	if (need(&ap, SPI_SHADER_PGM_RSRC2_PS, &ps_rsrc2, "SPI_SHADER_PGM_RSRC2_PS") || ((ps_rsrc2 >> 1) & 0x1F) != 16) {
		fprintf(stderr, "[error] the blit needs 16 user SGPRs in the pixel shader (T#, S#, constants V#)\n");
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	amdgpu_bo_list_handle list = NULL;
	static struct blit bl;
	static struct ariel_color_target rt[NBUF];
	uint32_t *img = NULL;
	char err[256] = "";
	/* --kms: the primary node and the display (the runner stops the graphical session) */
	if (ariel_device_open(&d, NULL, !kms))
		return 1;
	ariel_device_print(&d);
	if (kms) {
		if (ariel_display_open(&ds, &d))
			goto out;
		w = ds.width, h = ds.height;
	}
	if (ariel_gfx_device_init(&bl.g, &d))
		goto out;
	size_t img_bytes = 0;
	uint32_t *pix = image ? slurp(image, &img_bytes) : NULL;
	if (image && (!pix || img_bytes != (size_t)w * h * 4)) {
		fprintf(stderr, "[error] --image must be %ux%u RGBA8 (%zu bytes); got %zu bytes\n", w, h, (size_t)w * h * 4,
			img_bytes);
		goto out;
	}
	const unsigned tw = image ? w : w / 2, th = image ? h : h / 2;
	g_tex = pix, g_tw = tw, g_div = image ? 1 : 2, g_bgra = kms;
	struct ariel_image_desc tex_d;
	struct ariel_image_info ii = { .va = 1u << 16, .width = tw, .height = th, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ii, err, sizeof err)) {
		fprintf(stderr, "[error] texture: %s\n", err);
		goto out;
	}
	const uint64_t rt_bytes = (uint64_t)w * h * 4 + (1 << 20);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, rt_bytes + tex_d.size_bytes + (8 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, rt_bytes + (2 << 20), true))
		goto out;

	/* the SDK objects from the templates, then the title's code and registers */
	static uint32_t blob[2][4096];
	size_t bsz[2] = { read_blob(tvs, blob[0], sizeof blob[0]), read_blob(tps, blob[1], sizeof blob[1]) };
	struct ariel_vs *vs = &bl.vs;
	struct ariel_ps *ps = &bl.ps;
	if (!bsz[0] || !bsz[1] || ariel_vs_load_blob(vs, &d, &vram, blob[0], bsz[0], err, sizeof err) ||
	    ariel_ps_load_blob(ps, &d, &vram, blob[1], bsz[1], err, sizeof err) || vs->hw_stage != ARIEL_VS_HW_NGG) {
		fprintf(stderr, "[error] templates: %s (the VS template must be an NGG blob)\n", err);
		goto out;
	}
	if (!place_code(&vram, vc, n[1], &vs->va) || !place_code(&vram, pc, n[3], &ps->va))
		goto out;
	vs->code_bytes = (uint32_t)n[1];
	ps->code_bytes = (uint32_t)n[3];
	struct { uint32_t addr; uint32_t *dst; const char *name; } vmap[] = {
		{ SPI_SHADER_PGM_RSRC1_GS, &vs->rsrc1, "SPI_SHADER_PGM_RSRC1_GS" },
		{ SPI_SHADER_PGM_RSRC2_GS, &vs->rsrc2, "SPI_SHADER_PGM_RSRC2_GS" },
		{ SPI_VS_OUT_CONFIG, &vs->spi_vs_out_config, "SPI_VS_OUT_CONFIG" },
		{ SPI_SHADER_POS_FORMAT, &vs->spi_shader_pos_format, "SPI_SHADER_POS_FORMAT" },
		{ PA_CL_VS_OUT_CNTL, &vs->pa_cl_vs_out_cntl, "PA_CL_VS_OUT_CNTL" },
		{ SPI_SHADER_IDX_FORMAT, &vs->ngg[ARIEL_NGG_SPI_SHADER_IDX_FORMAT], "SPI_SHADER_IDX_FORMAT" },
		{ VGT_GS_ONCHIP_CNTL, &vs->ngg[ARIEL_NGG_VGT_GS_ONCHIP_CNTL], "VGT_GS_ONCHIP_CNTL" },
		{ GE_MAX_OUTPUT_PER_SUBGROUP, &vs->ngg[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP], "GE_MAX_OUTPUT_PER_SUBGROUP" },
		{ GE_NGG_SUBGRP_CNTL, &vs->ngg[ARIEL_NGG_GE_NGG_SUBGRP_CNTL], "GE_NGG_SUBGRP_CNTL" },
		{ VGT_GS_INSTANCE_CNT, &vs->ngg[ARIEL_NGG_VGT_GS_INSTANCE_CNT], "VGT_GS_INSTANCE_CNT" },
	};
	for (unsigned k = 0; k < sizeof vmap / sizeof vmap[0]; k++) {
		uint32_t v, old = *vmap[k].dst;
		if (need(&av, vmap[k].addr, &v, vmap[k].name))
			goto out;
		*vmap[k].dst = v;
		printf("[vs] %-27s the title's %08x (the SDK template's %08x)\n", vmap[k].name, v, old);
	}
	vs->param_mask = 0;
	vs->user_sgprs = 0;
	struct { uint32_t addr; uint32_t *dst; const char *name; } pmap[] = {
		{ SPI_SHADER_PGM_RSRC1_PS, &ps->rsrc1, "SPI_SHADER_PGM_RSRC1_PS" },
		{ SPI_SHADER_PGM_RSRC2_PS, &ps->rsrc2, "SPI_SHADER_PGM_RSRC2_PS" },
		{ SPI_PS_INPUT_ENA, &ps->spi_ps_input_ena, "SPI_PS_INPUT_ENA" },
		{ SPI_PS_INPUT_ADDR, &ps->spi_ps_input_addr, "SPI_PS_INPUT_ADDR" },
		{ SPI_PS_IN_CONTROL, &ps->spi_ps_in_control, "SPI_PS_IN_CONTROL" },
		{ SPI_BARYC_CNTL, &ps->spi_baryc_cntl, "SPI_BARYC_CNTL" },
		{ SPI_SHADER_Z_FORMAT, &ps->spi_shader_z_format, "SPI_SHADER_Z_FORMAT" },
		{ SPI_SHADER_COL_FORMAT, &ps->spi_shader_col_format, "SPI_SHADER_COL_FORMAT" },
		{ CB_SHADER_MASK, &ps->cb_shader_mask, "CB_SHADER_MASK" },
		{ DB_SHADER_CONTROL, &ps->db_shader_control, "DB_SHADER_CONTROL" },
		{ PA_SC_SHADER_CONTROL, &ps->pa_sc_shader_control, "PA_SC_SHADER_CONTROL" },
	};
	for (unsigned k = 0; k < sizeof pmap / sizeof pmap[0]; k++) {
		uint32_t v, old = *pmap[k].dst;
		if (need(&ap, pmap[k].addr, &v, pmap[k].name))
			goto out;
		*pmap[k].dst = v;
		printf("[ps] %-27s the title's %08x (the SDK template's %08x)\n", pmap[k].name, v, old);
	}
	ps->input_mask = ps->flat_mask = 0;
	ps->user_sgprs = 16;
	if (!ariel_prim_state_init(&bl.pst, vs, ARIEL_PRIM_TRILIST))
		goto out;
	bl.pst.vgt_primitive_type = DI_PT_TRISTRIP;
	if ((title_ge && !av.has_ge_cntl) || (title_st && !av.has_stages)) {
		fprintf(stderr, "[error] --prim %s: the header carries no such special\n", prim);
		goto out;
	}
	printf("[prim] GE_CNTL the SDK's %08x, the title's %08x%s (%s used); VGT_SHADER_STAGES_EN the SDK's %08x, the "
	       "title's %08x (%s used); VGT_PRIMITIVE_TYPE TRISTRIP, 4 vertices\n", bl.pst.ge_cntl, av.ge_cntl,
	       av.has_ge_cntl && av.ge_cntl == bl.pst.ge_cntl ? " (equal)" : "", title_ge ? "the title's" : "the SDK's",
	       bl.pst.vgt_shader_stages_en, av.stages_en, title_st ? "the title's" : "the SDK's");
	if (title_ge)
		bl.pst.ge_cntl = av.ge_cntl;
	if (title_st)
		bl.pst.vgt_shader_stages_en = av.stages_en;

	/* the targets: one offscreen R8G8B8A8, or the scanout buffers (XRGB8888 = B8G8R8A8) */
	struct ariel_alloc target = { 0 }, copy, tex, cst;
	unsigned nrt = 1;
	uint64_t rt_va[NBUF];
	if (kms) {
		if (ariel_display_buffers(&ds, NBUF, NULL) || ariel_display_bo_list(&ds, NULL, 0, &list))
			goto out;
		nrt = NBUF;
		for (unsigned b = 0; b < NBUF; b++)
			rt_va[b] = ds.fb[b].mem.va;
	} else {
		if (!ariel_heap_alloc(&vram, rt_bytes, 1 << 16, &target))
			goto out;
		rt_va[0] = target.va;
	}
	for (unsigned b = 0; b < nrt; b++) {
		struct ariel_color_target_desc rd = { .va = rt_va[b], .width = w, .height = h,
						      .format = kms ? ARIEL_COLOR_B8G8R8A8_UNORM : ARIEL_COLOR_R8G8B8A8_UNORM };
		if (ariel_color_target_init(&rt[b], &rd, err, sizeof err) || (kms && (rt[b].pitch_bytes != ds.fb[b].pitch ||
		    rt[b].size_bytes > ds.fb[b].mem.size))) {
			fprintf(stderr, "[error] color target %u: %s\n", b, err);
			goto out;
		}
	}
	if (!ariel_heap_alloc(&readback, rt[0].size_bytes, 1 << 16, &copy) ||
	    !ariel_heap_alloc(&vram, tex_d.size_bytes, 1 << 16, &tex) || !ariel_heap_alloc(&upload, 256, 256, &cst))
		goto out;
	ii.va = tex.va;
	if (ariel_desc_image(&tex_d, &ii, err, sizeof err))
		goto out;
	volatile uint32_t *tp = tex.cpu;
	const uint32_t row = tex_d.pitch_bytes / 4;
	for (uint32_t v = 0; v < th; v++)
		for (uint32_t u = 0; u < row; u++)
			tp[(uint64_t)v * row + u] = u >= tw ? 0 : pix ? pix[(uint64_t)v * tw + u] : texel(u, v);
	float *c = cst.cpu;
	memset(c, 0, 256);
	c[0] = (scale2 ? 2.0f : 1.0f) / (float)w;
	c[1] = (scale2 ? 2.0f : 1.0f) / (float)h;
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE, .min_lod = 0.0f, .max_lod = 0.0f };
	struct ariel_buffer_desc cb_d;
	if (ariel_desc_sampler(&smp, &si, err, sizeof err) || ariel_desc_buffer(&cb_d, cst.va, 32))
		goto out;
	memcpy(bl.user, tex_d.dw, 32);
	memcpy(bl.user + 8, smp.dw, 16);
	memcpy(bl.user + 12, cb_d.dw, 16);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, list))
		goto out;
	img = malloc(rt[0].size_bytes);
	if (!img)
		goto out;
	printf("[cfg] %ux%u %s; texture %ux%u RGBA8 linear (%s), nearest; constants scale (%g, %g) bias 0%s\n", w, h,
	       kms ? "scanout buffers XRGB8888 = B8G8R8A8" : "R8G8B8A8 linear, offscreen", tw, th,
	       image ? image : "a hash pattern", c[0], c[1], *ctl ? "  CONTROL" : "");
	const unsigned rdw = rt[0].pitch_bytes / 4;
	const uint64_t total = (uint64_t)w * h;
	uint64_t cleared = 0;

	/* frame 0: drawn, then read back in a frame of its own (the draw frame's fence orders the copy:
	 * a CP DMA in the same IB would not wait for the draw), every pixel judged */
	int r = render(&ring, &bl, &rt[0], rt_va[0], w, h, no_draw);
	if (r) {
		rc = r;
		goto out;
	}
	struct ariel_frame fr;
	if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	if (!ariel_cmd_copy(&fr.cb, copy.va, rt_va[0], rt[0].size_bytes, true) || ariel_ring_submit(&ring, &fr))
		goto out;
	if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	memcpy(img, copy.cpu, rt[0].size_bytes);
	uint64_t wrong = judge(img, w, h, rdw, *ctl != 0, &cleared);
	if (*ctl) {
		const bool seen = no_draw ? cleared == total : wrong > total / 2;
		printf("[control] %s: %" PRIu64 " of %" PRIu64 " pixels differ from the texture (%" PRIu64 " still the clear)%s\n",
		       ctl, wrong, total, cleared, seen ? ": the check sees it" : ": WARNING, the check missed it");
		rc = seen ? 0 : 3;
		if (!kms || !seen)
			goto out;
	} else {
		printf("%s frame 0: %" PRIu64 " of %" PRIu64 " pixels wrong (%" PRIu64 " still the clear)\n",
		       wrong ? "[ERROR]" : "[ok]", wrong, total, cleared);
		if (wrong) {
			rc = 3;
			goto out;
		}
		if (!kms) {
			printf("[ok] the title's blit (its NGG vertex shader and its pixel shader) drew %ux%u pixels, every one "
			       "equal to its texel bit for bit\n", w, h);
			rc = 0;
			goto out;
		}
	}

	/* --kms: frame 0 on screen, then the blit into the buffer off screen every frame, flipped on vblank */
	if (ariel_display_modeset(&ds, 0) || !ariel_display_check_scanout(&ds, "after modeset")) {
		rc = 4;
		goto out;
	}
	fflush(stdout);
	unsigned frames = 1, bad_frames = 0, last_b = 0;
	const uint64_t t0 = ariel_now_ns(), t_end = t0 + (uint64_t)(kms * 1e9), flips0 = ds.flips_completed;
	while (!g_stop && ariel_now_ns() < t_end) {
		int b = ariel_display_acquire(&ds, FLIP_TIMEOUT_MS);
		if (b < 0) {
			rc = 9;
			goto out;
		}
		r = render(&ring, &bl, &rt[b], rt_va[b], w, h, no_draw);
		if (r) {
			rc = r;
			goto out;
		}
		/* a spot check before the flip: 64 pixels on a diagonal, read from the scanout buffer */
		const uint32_t *sp = ds.fb[b].mem.cpu;
		unsigned sbad = 0;
		for (unsigned k = 0; k < 64; k++) {
			const unsigned x = (k * 997u + frames) % w, y = (k * 571u + 3 * frames) % h;
			sbad += sp[(uint64_t)y * rdw + x] != want_px(x, y);
		}
		bad_frames += sbad != 0;
		if (ariel_display_flip(&ds, (unsigned)b, frames, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
		last_b = (unsigned)b;
		frames++;
	}
	while (ds.queued >= 0)
		if (ariel_display_dispatch(&ds, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
	const double wall = (ariel_now_ns() - t0) / 1e9;
	const bool scan_ok = ariel_display_check_scanout(&ds, "end");
	memcpy(img, ds.fb[last_b].mem.cpu, rt[0].size_bytes);
	uint64_t wrong_last = judge(img, w, h, rdw, no_draw, &cleared);
	printf("[flip] %u frames drawn, %" PRIu64 " flips in %.2f s (%.1f per second; the mode %.1f); spot check wrong on %u "
	       "of %u frames; the last frame (buffer %u, on screen now): %" PRIu64 " of %" PRIu64 " pixels wrong\n", frames,
	       ds.flips_completed - flips0, wall, wall > 0 ? (ds.flips_completed - flips0) / wall : 0.0, ds.refresh_hz,
	       bad_frames, frames - 1, last_b, wrong_last, total);
	if (no_draw) {
		const bool seen = bad_frames == frames - 1 && cleared == total;
		printf("%s control (no draw): seen on %u of %u frames and in the last frame: %s\n", seen ? "[ok]" : "[ERROR]",
		       bad_frames, frames - 1, seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (wrong_last || bad_frames) {
		rc = 3;
	} else {
		printf("[ok] the title's blit was on screen: frame 0 and the last frame right in every pixel, the spot check "
		       "right on all %u frames before their flip\n", frames - 1);
		rc = scan_ok ? 0 : 4;
	}
out:
	if (ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	return rc;
}
