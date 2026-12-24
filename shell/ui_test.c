/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-launcher.md step 2 (the board, offscreen, no screen, no sudo): the
 * launcher's quads and text drawn by the GPU into a B8G8R8A8 target (the scanout's format) and
 * judged in every pixel against the CPU reference (launcher/ui.h).
 *
 *   ui_test [--size WxH] [--iters N] [--control blend-off|uv-off|wrong-table|img-as-atlas|img-uv-off]
 *           [--boot K] [--ref-only]
 *
 * The scene: an opaque and a translucent rectangle, text in DESIGN.md's four styles (Headline
 * 48/600, Title 32/600, Body 32/400, Label 28/400), Portuguese accents, text over the translucent
 * rectangle, translucent text, the whole Latin-1 range in Body and in Label. The background
 * alternates between two opaque colors per iteration.
 * Then the images (sdk/PROPOSAL-game-library.md, step 2), a second and a third draw: the image
 * atlas of launcher/library.h with two synthetic covers (gradients, so neighbouring texels
 * differ; their corners cut), the focus ring, the empty card's shape; drawn by ui_img_fs as the
 * launcher draws them: a cover opaque, the ring around it in the focus colour, a cover at half
 * alpha over the translucent rectangle, a cover cut by the target's right edge, the empty card in
 * a colour, and text over a cover. The model: launcher/ui.h ui_reference_img() (colour times the
 * texel in FP32, FP16 rounded toward zero, the same blend).
 *
 * Tolerance (the font atlas test's, tests/graphics/README/blend-mips.md "Step 4, test 3"): 0 on a byte the model
 * gives exactly (255 x result an integer, and no rounded destination under it), 1 on a rounded
 * one. The model: launcher/ui.h (FP32 coverage times the quad's alpha, then FP16 rounded toward
 * zero; blend_ref.h).
 *
 * Controls (exit 0 when the checks see the planted defect: some pixel beyond the tolerance):
 *   blend-off    no blend control bound: the source overwrites
 *   uv-off       every glyph's atlas coordinates one texel to the right
 *   wrong-table  the GPU's glyphs laid out from the next style's table (Headline from Title's,
 *                Title from Body's: the same size in the other weight, ..., Label from Headline's)
 *   img-as-atlas the image quads drawn by the font atlas's PS (ui_fs) instead of ui_img_fs
 *   img-uv-off   every image quad's texel coordinates one texel to the right
 * --boot K: the boot's layer (launcher/boot_scene.h boot_scene: the lockup composed in the image atlas and the four
 * deep rectangles around it sampling its corner texel) over the images at alpha K / 2048, in the image draw, as the
 * launcher places it (its grid centred on a wider target); the text of the third draw stays over it.
 * --ref-only: no device; the reference's statistics (--dump FILE.ppm: the reference image).
 *
 * Files (relative to the repository root, the runner's working directory): shell/aco/ui_vs.bin
 * and .json packed by make into shell/ui_vs.asb / ui_fs.asb, shell/font/ui.atx and ui.afn,
 * shell/font/ui.r8 (the linear atlas rebuilt by make with tools/fontc; its CRC must be the
 * table's).
 *
 * Exit: 0 ok; 1 setup; 2 fence timeout (GPU hang); 3 pixels wrong or a control not seen; 5 guard
 * changed.
 */
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher/boot_scene.h"
#include "launcher/library.h"
#include "launcher/ui_gpu.h"

#define GUARD_BYTES (64u << 10)
#define TIMEOUT_NS  3000000000ull
#define SLOT_BYTES  (1u << 20)
#define MAX_QUADS   4096

enum control { CTL_NONE, CTL_BLEND_OFF, CTL_UV_OFF, CTL_WRONG_TABLE, CTL_IMG_AS_ATLAS, CTL_IMG_UV_OFF };

static const uint32_t k_bg[2] = { 0xFF203040u, 0xFF5A4A30u };   /* B8G8R8A8 as a dword: A R G B */

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "[error] cannot open %s\n", path);
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = n > 0 ? malloc((size_t)n) : NULL;
	if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) {
		fprintf(stderr, "[error] cannot read %s\n", path);
		fclose(f);
		free(p);
		return NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return p;
}

static uint32_t crc32_buf(const uint8_t *p, size_t n)
{
	uint32_t c = 0xffffffffu;
	for (size_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++)
			c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
	}
	return ~c;
}

/* The scene, scaled to the target from its 2560x1080 layout. st[k]: the table used for style k
 * (another one under the wrong-table control). */
static void scene(struct ui_list *l, const struct ui_font *f, unsigned w, unsigned h, const unsigned st[UI_NSTYLES])
{
	const float opaque[4] = { 0.25f, 0.5f, 0.75f, 1.0f }, half[4] = { 1.0f, 0.5f, 0.0f, 0.5f };
	const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f }, pale[4] = { 0.75f, 0.875f, 1.0f, 1.0f };
	const float faint[4] = { 1.0f, 1.0f, 0.5f, 0.75f };
	const int sx = (int)w, sy = (int)h;
#define X(v) ((int)((v) * sx / 2560))
#define Y(v) ((int)((v) * sy / 1080))
	ui_rect(l, f, X(100), Y(80), X(900), Y(200), opaque);
	ui_rect(l, f, X(500), Y(180), X(1400), Y(260), half);
	ui_text(l, f, st[UI_HEADLINE], X(140), Y(200), "Accents ç ã Í: ÇÃÕ ñ É ü", white);
	ui_text(l, f, st[UI_TITLE], X(560), Y(330), "Over the translucent rectangle (â ú)", white);
	ui_text(l, f, st[UI_BODY], X(100), Y(440),
	        " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~", pale);
	ui_text(l, f, st[UI_LABEL], X(100), Y(520),
	        " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~", pale);
	ui_text(l, f, st[UI_HEADLINE], X(100), Y(640), "Translucent 75% (ú) — end", faint);
	ui_text(l, f, st[UI_TITLE], X(1300), Y(640), "Title 600 and Body 400 (í)", pale);
	ui_text(l, f, st[UI_BODY], X(1300), Y(700), "Title 600 and Body 400 (í)", pale);
	ui_text(l, f, st[UI_BODY], X(100), Y(780),
	        "¡¢£¤¥¦§¨©ª«¬®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞß", pale);
	ui_text(l, f, st[UI_BODY], X(100), Y(840),
	        "àáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿ", pale);
	ui_text(l, f, st[UI_LABEL], X(100), Y(900),
	        "¡¢£¤¥¦§¨©ª«¬®¯°±²³´µ¶·¸¹º»¼½¾¿ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞß", pale);
	ui_text(l, f, st[UI_LABEL], X(100), Y(960),
	        "àáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿ", pale);
	ui_rect(l, f, X(2200), Y(900), X(200), Y(100), half);
#undef X
#undef Y
}

/* The image layer (draw 1) and the text over it (draw 2), from the 2560x1080 layout. */
static void scene_img(struct ui_list *li, struct ui_list *lt, const struct ui_font *f, const struct lib_geom *g,
                      unsigned w, unsigned h)
{
	const float white[4] = { 1, 1, 1, 1 }, halfa[4] = { 1, 1, 1, 0.5f };
	const float focus[4] = { 0.369140625f, 0.8818359375f, 0.787109375f, 1 }, card[4] = { 0.05859375f, 0.140625f, 0.1875f, 1 };
	const int sx = (int)w, sy = (int)h, pad = (int)(g->gap + g->ring_w);
#define X(v) ((int)((v) * sx / 2560))
#define Y(v) ((int)((v) * sy / 1080))
	unsigned tx, ty;
	const int cw = (int)g->small;
	lib_card_xy(g, 0, false, &tx, &ty);
	ui_image_quad(li, X(1180), Y(560), cw, cw, tx, ty, white);
	lib_tile_xy(g, 0, &tx, &ty);
	ui_image_quad(li, X(1180) - pad, Y(560) - pad, (int)g->tile, (int)g->tile, tx, ty, focus);
	lib_card_xy(g, 1, true, &tx, &ty);
	ui_image_quad(li, X(1500), Y(150), (int)g->large, (int)g->large, tx, ty, halfa);
	lib_card_xy(g, 1, false, &tx, &ty);
	ui_image_quad(li, (int)w - cw / 2, Y(600), cw, cw, tx, ty, white);
	lib_tile_xy(g, 1, &tx, &ty);
	ui_image_quad(li, X(1640), Y(600), (int)g->cover, (int)g->cover, tx, ty, card);
	/* the wordmark (launcher/brand.h): its strokes and its dot at one position, as the Home draws them */
	lib_tile_xy(g, LIB_TILE_WORDMARK, &tx, &ty);
	const int bw = (int)brand_w(h), bh = (int)brand_h(h);
	ui_image_quad(li, X(1180), Y(150), bw, bh, tx, ty, white);
	ui_image_quad(li, X(1180), Y(150), bw, bh, tx, ty + (unsigned)bh + 1, focus);
	/* the pad's prompt (launcher/prompt.h): its two layers and the cross at one position, in
	 * Aurora's colours (glass-strong, line; DESIGN.md) and white, over the empty card's colour */
	{
		/* 0xRRGGBB and alpha in hundredths, each to the nearest k / 2048 as launcher/home.h's ui_tok_rgba() */
		static const uint32_t tok[PROMPT_NLAYERS][2] = {
			{ 0x0A2430, 74 }, { 0xA0FFEB, 12 },
		};
		float pc[PROMPT_NLAYERS][4];
		for (unsigned l = 0; l < PROMPT_NLAYERS; l++) {
			for (unsigned c = 0; c < 3; c++)
				pc[l][c] = (float)(((tok[l][0] >> (16 - 8 * c) & 0xff) * 2048u + 127u) / 255u) / 2048.0f;
			pc[l][3] = (float)((tok[l][1] * 2048u + 50u) / 100u) / 2048.0f;
		}
		const int pp = (int)prompt_px(h);
		lib_prompt_xy(g, &tx, &ty);
		for (unsigned l = 0; l < PROMPT_NLAYERS; l++)
			ui_image_quad(li, X(1680), Y(640), pp, pp, tx + l * (unsigned)(pp + 1), ty, pc[l]);
		ui_image_quad(li, X(1680), Y(640), pp, pp, tx + (PROMPT_NLAYERS + PROMPT_CROSS) * (unsigned)(pp + 1), ty, white);
		/* the top bar's pill ends (launcher/pill.h): each kind's left and right end side by side, in the glass's
		 * colour (Aurora's, the prompt's disc token at 50: DESIGN.md glass), over the background */
		float glass[4] = { pc[PROMPT_DISC][0], pc[PROMPT_DISC][1], pc[PROMPT_DISC][2], (float)((50u * 2048u + 50u) / 100u) / 2048.0f };
		unsigned px0, py0;
		lib_pill_xy(g, &px0, &py0);
		int x = X(1180) + (int)brand_w(h) + 24;
		for (unsigned k = 0; k < PILL_NKINDS; k++)
			for (unsigned sd = 0; sd < 2; sd++) {
				ui_image_quad(li, x, Y(150), (int)pill_cap_px(k, h), (int)pill_h_px(k, h), px0 + pill_end_x(k, sd, h), py0,
				              glass);
				x += (int)pill_cap_px(k, h);
			}
	}
	ui_text(lt, f, UI_BODY, X(1200), Y(560) + (int)g->small - 24, "Sobre a capa", white);
	ui_text(lt, f, UI_TITLE, X(1664), Y(600) + (int)g->cover - 32, "Cart\xc3\xa3o vazio", white);
#undef X
#undef Y
}

/* Two synthetic titles, each a small and a large card: gradients in every channel, the second also translucent in a
 * band. */
static void synth_covers(struct lib_title *t, const struct lib_geom *g)
{
	for (unsigned k = 0; k < 2; k++) {
		memset(&t[k], 0, sizeof(t[k]));
		for (unsigned large = 0; large < 2; large++) {
			const unsigned cw = large ? g->large : g->small, chh = cw;
			uint8_t *c = malloc((size_t)cw * chh * 4);
			for (unsigned y = 0; y < chh; y++)
				for (unsigned x = 0; x < cw; x++) {
					uint8_t *p = c + ((size_t)y * cw + x) * 4;
					p[0] = (uint8_t)(x * 2 + k * 40);
					p[1] = (uint8_t)(y * 3 + 7);
					p[2] = (uint8_t)((x ^ y) + k * 90);
					p[3] = k && y > chh / 3 && y < chh / 2 ? (uint8_t)(x & 0xff) : 255;
				}
			*(large ? &t[k].large : &t[k].cover) = c;
		}
		lib_cover_finish(&t[k], g);
	}
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2;
	enum control ctl = CTL_NONE;
	bool refonly = false;
	unsigned boot_k = 0;
	const char *dump = NULL;
	const char *vs_path = "shell/ui_vs.asb", *ps_path = "shell/ui_fs.asb", *ips_path = "shell/ui_img_fs.asb";
	const char *atx_path = "shell/font/ui.atx", *afn_path = "shell/font/ui.afn", *raw_path = "shell/font/ui.r8";
	static const struct option opts[] = {
		{ "size", required_argument, 0, 's' }, { "iters", required_argument, 0, 'i' },
		{ "control", required_argument, 0, 'c' }, { "ref-only", no_argument, 0, 'r' },
		{ "dump", required_argument, 0, 'd' }, { "boot", required_argument, 0, 'b' }, { 0, 0, 0, 0 } };
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 's': if (sscanf(optarg, "%ux%u", &w, &h) != 2 || w < 64 || h < 64 || w > 4096 || h > 4096) return 1; break;
		case 'i': iters = (unsigned)atoi(optarg); break;
		case 'c':
			ctl = !strcmp(optarg, "blend-off") ? CTL_BLEND_OFF : !strcmp(optarg, "uv-off") ? CTL_UV_OFF :
			      !strcmp(optarg, "wrong-table") ? CTL_WRONG_TABLE : !strcmp(optarg, "img-as-atlas") ? CTL_IMG_AS_ATLAS :
			      !strcmp(optarg, "img-uv-off") ? CTL_IMG_UV_OFF : (enum control)-1;
			if ((int)ctl < 0) {
				fprintf(stderr, "[error] --control blend-off|uv-off|wrong-table|img-as-atlas|img-uv-off\n");
				return 1;
			}
			break;
		case 'r': refonly = true; break;
		case 'd': dump = optarg; break;
		case 'b': if (sscanf(optarg, "%u", &boot_k) != 1 || !boot_k || boot_k > 2048) return 1; break;
		default:
			fprintf(stderr, "usage: ui_test [--size WxH] [--iters N] [--control C] [--ref-only]\n");
			return 1;
		}
	}
	if (!iters || iters > 16)
		return 1;

	/* ---- the font: table, linear atlas for the reference ---- */
	size_t afn_len, raw_len;
	void *afn = read_all(afn_path, &afn_len), *raw = read_all(raw_path, &raw_len);
	if (!afn || !raw)
		return 1;
	struct ui_font font;
	char err[256] = "";
	if (ui_font_parse(&font, afn, afn_len, err, sizeof err)) {
		fprintf(stderr, "[error] %s: %s\n", afn_path, err);
		return 1;
	}
	if (raw_len != (size_t)font.h->atlas_w * font.h->atlas_h || crc32_buf(raw, raw_len) != font.h->atlas_crc32) {
		fprintf(stderr, "[error] %s is not the atlas %s describes (size or CRC)\n", raw_path, afn_path);
		return 1;
	}
	font.atlas = raw;
	if (ui_font_styles_ok(&font, err, sizeof err)) {
		fprintf(stderr, "[error] %s: %s\n", afn_path, err);
		return 1;
	}

	/* ---- the quads: the reference's, and the GPU's (the controls change only the GPU's) ---- */
	static struct ui_quad qa[MAX_QUADS], qg[MAX_QUADS];
	struct ui_list lref = { qa, 0, MAX_QUADS, false, 0, 0 }, lgpu = { qg, 0, MAX_QUADS, false, 0, 0 };
	const unsigned normal[UI_NSTYLES] = { UI_HEADLINE, UI_TITLE, UI_BODY, UI_LABEL };
	const unsigned next[UI_NSTYLES] = { UI_TITLE, UI_BODY, UI_LABEL, UI_HEADLINE };
	scene(&lref, &font, w, h, normal);
	scene(&lgpu, &font, w, h, ctl == CTL_WRONG_TABLE ? next : normal);
	if (lref.overflow || lgpu.overflow) {
		fprintf(stderr, "[error] more than %u quads\n", MAX_QUADS);
		return 1;
	}
	static struct ui_vtx vtx[MAX_QUADS * 6];
	const unsigned nv = ui_vertices(&lgpu, &font, w, h, vtx, ctl == CTL_UV_OFF ? 1 : 0, 0);
	/* the images: the atlas of two synthetic covers, the image list and the text over it */
	const struct lib_geom geom = lib_geom_for(h);
	struct lib_title syn[2];
	synth_covers(syn, &geom);
	struct lib_atlas atlas;
	if (lib_atlas_build(&atlas, &geom, syn, 2))
		return 1;
	const struct ui_image uimg = { atlas.rgba, atlas.w, atlas.h };
	static struct ui_quad qi[64], qt[256];
	struct ui_list limg = { qi, 0, 64, false, 0, 0 }, ltop = { qt, 0, 256, false, 0, 0 };
	scene_img(&limg, &ltop, &font, &geom, w, h);
	if (boot_k) {           /* the boot's layer, as the launcher's grid_ox places it */
		const int gw = (int)((long)1920 * (long)h / 1080);
		boot_scene(&limg, &geom, w, h, (int)w > gw ? ((int)w - gw) / 2 : 0, boot_k);
		printf("[cfg] the boot's layer at %u / 2048 over the images (%u quads)\n", boot_k, 5u);
	}
	static struct ui_vtx vimg[64 * 6], vtop[256 * 6];
	const unsigned nvi = ctl == CTL_IMG_AS_ATLAS ? ui_vertices(&limg, &font, w, h, vimg, 0, 0)
	                   : ui_vertices_tex(&limg, atlas.w, atlas.h, w, h, vimg, ctl == CTL_IMG_UV_OFF ? 1 : 0, 0);
	const unsigned nvt = ui_vertices(&ltop, &font, w, h, vtop, ctl == CTL_UV_OFF ? 1 : 0, 0);
	printf("[cfg] %ux%u B8G8R8A8; atlas %ux%u (crc %08x), %u styles (%u/%u, %u/%u, %u/%u, %u/%u); %u quads, "
	       "%u vertices; %u iteration(s)%s\n", w, h, font.h->atlas_w, font.h->atlas_h, font.h->atlas_crc32,
	       font.nsizes, font.size[0]->px, font.size[0]->weight, font.size[1]->px, font.size[1]->weight,
	       font.size[2]->px, font.size[2]->weight, font.size[3]->px, font.size[3]->weight, lref.n, nv, iters,
	       ctl == CTL_BLEND_OFF ? "  CONTROL: blend off" : ctl == CTL_UV_OFF ? "  CONTROL: glyph uv + 1 texel" :
	       ctl == CTL_WRONG_TABLE ? "  CONTROL: the next style's glyph table" :
	       ctl == CTL_IMG_AS_ATLAS ? "  CONTROL: the images by the font atlas's PS" :
	       ctl == CTL_IMG_UV_OFF ? "  CONTROL: image uv + 1 texel" : "");
	printf("[cfg] images: atlas %ux%u (%u tiles of %u px, covers %u px), %u image quads, %u text quads over them\n",
	       atlas.w, atlas.h, atlas.tiles, geom.tile, geom.cover, limg.n, ltop.n);

	/* The blend word the model uses: the straight alpha of ui_gpu_init(), recomputed here
	 * without a device (the SDK's blend object needs none). */
	struct ariel_blend_control bc;
	ariel_blend_control_init(&bc);
	ariel_blend_control_set_color(&bc, ARIEL_BLEND_SRC_ALPHA, ARIEL_BLEND_FUNC_ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
	ariel_blend_control_set_alpha(&bc, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
	ariel_blend_control_set_separate_alpha(&bc, true);
	ariel_blend_control_set_enable(&bc, true);
	const uint32_t cbw = bc.cb_blend_control;

	uint32_t *ref = malloc((size_t)w * h * 4);
	bool *exact = malloc((size_t)w * h), *tie = malloc((size_t)w * h);
	if (!ref || !exact || !tie)
		return 1;
	if (refonly) {
		for (unsigned k = 0; k < 2; k++) {
			for (size_t i = 0; i < (size_t)w * h; i++)
				ref[i] = k_bg[k];
			memset(exact, 1, (size_t)w * h);
			if (ui_reference(&lref, &font, cbw, ref, w, h, w, exact) ||
			    ui_reference_img(&limg, &uimg, cbw, ref, w, h, w, exact, NULL) ||
			    ui_reference(&ltop, &font, cbw, ref, w, h, w, exact)) {
				fprintf(stderr, "[error] the model lacks blend word 0x%08x\n", cbw);
				return 1;
			}
			uint64_t changed = 0, inexact = 0;
			for (size_t i = 0; i < (size_t)w * h; i++) {
				changed += ref[i] != k_bg[k];
				inexact += !exact[i];
			}
			printf("[ref] background %u: %" PRIu64 " px differ from the background, %" PRIu64 " judged with "
			       "tolerance 1, the rest exact; CB_BLEND0_CONTROL 0x%08x\n", k, changed, inexact, cbw);
			if (dump && k == 0) {           /* the reference as a binary PPM, to look at */
				FILE *f = fopen(dump, "wb");
				if (!f)
					return 1;
				fprintf(f, "P6\n%u %u\n255\n", w, h);
				for (size_t i = 0; i < (size_t)w * h; i++) {
					const uint8_t rgb[3] = { (uint8_t)(ref[i] >> 16), (uint8_t)(ref[i] >> 8), (uint8_t)ref[i] };
					fwrite(rgb, 1, 3, f);
				}
				fclose(f);
			}
		}
		return 0;
	}

	/* ---- the device ---- */
	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	void *vs_blob = NULL, *ps_blob = NULL, *ips_blob = NULL, *atx = NULL;
	size_t vs_len, ps_len, ips_len, atx_len;
	if (!(vs_blob = read_all(vs_path, &vs_len)) || !(ps_blob = read_all(ps_path, &ps_len)) ||
	    !(ips_blob = read_all(ips_path, &ips_len)) || !(atx = read_all(atx_path, &atx_len)))
		return 1;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	struct ariel_color_target rt;
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
	                                      .format = ARIEL_COLOR_B8G8R8A8_UNORM };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	const uint64_t region = GUARD_BYTES + rt.size_bytes + GUARD_BYTES;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (16u << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 * SLOT_BYTES + (1u << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 1u << 20, true))
		goto out;
	struct ui_gpu u;
	if (ui_gpu_init(&u, &d, &vram, &tables, 1, vs_blob, vs_len, ps_blob, ps_len, atx, atx_len, err, sizeof err) ||
	    ui_gpu_init_img(&u, &d, &vram, &tables, ips_blob, ips_len, atlas.rgba, atlas.w, atlas.h, err, sizeof err)) {
		fprintf(stderr, "[error] ui: %s\n", err);
		goto out;
	}
	struct ariel_alloc area;
	if (!ariel_heap_alloc(&vram, region, 1 << 16, &area))
		goto out;
	rd.va = area.va + GUARD_BYTES;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	if (!img)
		goto out;
	printf("[cfg] atlas %s: SW_MODE %u, %" PRIu64 " bytes at 0x%" PRIx64 "; target at 0x%" PRIx64 " (pitch %u B); "
	       "CB_BLEND0_CONTROL 0x%08x\n", atx_path, u.ii.sw_mode, u.ii.size_bytes, u.ii.va, rd.va, rt.pitch_bytes, cbw);

	unsigned bad_iters = 0, guard_iters = 0, seen_iters = 0;
	const unsigned row_dw = rt.pitch_bytes / 4;
	for (unsigned k = 0; k < iters; k++) {
		const uint32_t bg = k_bg[k & 1];
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, bg, true);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ui_gpu_record_draw(&u, &fr, 0, vtx, nv, w, h, ctl != CTL_BLEND_OFF, UI_SRC_FONT);
		ok &= ui_gpu_record_draw(&u, &fr, 1, vimg, nvi, w, h, ctl != CTL_BLEND_OFF,
		                          ctl != CTL_IMG_AS_ATLAS ? UI_SRC_ATLAS : UI_SRC_FONT);
		ok &= ui_gpu_record_draw(&u, &fr, 2, vtop, nvt, w, h, ctl != CTL_BLEND_OFF, UI_SRC_FONT);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		const unsigned ib_dw = fr.cb.cdw;
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: the frame fence did not signal (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}
		memcpy(img, area.cpu, region);

		for (size_t i = 0; i < (size_t)w * h; i++)
			ref[i] = bg;
		memset(exact, 1, (size_t)w * h);
		memset(tie, 0, (size_t)w * h);
		if (ui_reference_ties(&lref, &font, cbw, ref, w, h, w, exact, tie) ||
		    ui_reference_img(&limg, &uimg, cbw, ref, w, h, w, exact, tie) ||
		    ui_reference_ties(&ltop, &font, cbw, ref, w, h, w, exact, tie)) {
			fprintf(stderr, "[error] the model lacks blend word 0x%08x\n", cbw);
			goto out;
		}
		uint64_t judged = 0, wrong = 0, inexact = 0, off1 = 0, changed = 0;
		/* the pixels off by 1, split by whether the model's result sat on a rounding tie; per
		 * channel (B G R A), how often got - expected is -1 / +1 */
		uint64_t ties = 0, off1_tie = 0, off1_other = 0, dir[4][2] = { { 0 } };
		unsigned shown = 0, maxd = 0, shown_tie = 0;
		const uint32_t *ci = img + GUARD_BYTES / 4;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const uint32_t got = ci[(size_t)y * row_dw + x], want = ref[(size_t)y * w + x];
				const bool ex = exact[(size_t)y * w + x], ti = tie[(size_t)y * w + x];
				judged++;
				inexact += !ex;
				changed += want != bg;
				ties += ti;
				unsigned d = 0;
				for (unsigned c = 0; c < 4; c++) {
					const int dc = (int)(got >> (8 * c) & 0xff) - (int)(want >> (8 * c) & 0xff);
					const unsigned a = (unsigned)(dc < 0 ? -dc : dc);
					if (a > d)
						d = a;
					if (dc == -1 || dc == 1)
						dir[c][dc > 0]++;
				}
				if (d > maxd)
					maxd = d;
				off1 += d == 1;
				if (d == 1) {
					ti ? off1_tie++ : off1_other++;
					if (ti && shown_tie++ < 2 && ctl == CTL_NONE)
						printf("[tie] (%u, %u): got 0x%08x, the model (half rounded up) 0x%08x\n", x, y, got, want);
				}
				if (d > (ex ? 0u : 1u)) {
					wrong++;
					if (shown++ < 8 && ctl == CTL_NONE)
						printf("[px]  (%u, %u)%s: 0x%08x, expected 0x%08x\n", x, y, ex ? "" : " (rounded)", got, want);
				}
			}
		uint64_t g1 = 0, g2 = 0;
		for (uint64_t i = 0; i < GUARD_BYTES / 4; i++) {
			g1 += img[i] != bg;
			g2 += img[(GUARD_BYTES + rt.size_bytes) / 4 + i] != bg;
		}
		printf("[ui] iteration %u (background %08x): IB %u dwords; %" PRIu64 " px judged, %" PRIu64 " drawn on, %" PRIu64
		       " with tolerance 1; %" PRIu64 " beyond the tolerance, %" PRIu64 " off by 1, largest difference %u; guards %"
		       PRIu64 " + %" PRIu64 " changed\n", k, bg, ib_dw, judged, changed, inexact, wrong, off1, maxd, g1, g2);
		printf("[ui] iteration %u: %" PRIu64 " px on a rounding tie in the model; off by 1: %" PRIu64 " of them on a "
		       "tie, %" PRIu64 " not; got - expected = -1 / +1 per channel: B %" PRIu64 "/%" PRIu64 " G %" PRIu64 "/%"
		       PRIu64 " R %" PRIu64 "/%" PRIu64 " A %" PRIu64 "/%" PRIu64 "\n", k, ties, off1_tie, off1_other,
		       dir[0][0], dir[0][1], dir[1][0], dir[1][1], dir[2][0], dir[2][1], dir[3][0], dir[3][1]);
		bad_iters += wrong != 0;
		guard_iters += g1 || g2;
		seen_iters += wrong != 0;
	}
	if (ctl != CTL_NONE) {
		const bool seen = seen_iters == iters && !guard_iters;
		printf("%s control: the checks saw the planted defect in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       seen_iters, iters);
		rc = seen ? 0 : 3;
	} else {
		if (!bad_iters && !guard_iters)
			printf("[ok] the launcher's quads, images and text as the model in all %u iterations: every pixel within "
			       "the tolerance (0 where exact), guards intact\n", iters);
		rc = guard_iters ? 5 : bad_iters ? 3 : 0;
	}
out:
	free(img);
	free(atlas.rgba);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
