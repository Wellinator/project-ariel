/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-launcher.md step 1 (CPU, no device): the launcher's 2D layer
 * (launcher/ui.h) against values worked out by hand from the glyph table.
 *
 * Checks: the versioned table parses and matches the linear atlas rebuilt by make (CRC); it holds
 * DESIGN.md's four styles in order, and the 600 weight is the heavier one (the Title's "o" covers
 * more of its box than the Body's, the same 32 px in 400); UTF-8
 * to Latin-1 ("Ação", a character beyond U+00FF becomes '?'); the layout of "Ação" glyph by glyph
 * (x = pen + xoff, y = baseline + yoff, the pen moved by each advance, the atlas rectangle);
 * the text width; the vertices of one glyph and one solid rectangle (clip space, uv, the white
 * texel's center); the reference on a small image by hand (an opaque white rectangle, a
 * half-transparent one, one glyph's texels).
 * Controls (each must make a check fail): a glyph moved by one pixel in the table, a quad
 * taken from the wrong glyph, the Title style declared 400 (the styles check must refuse it).
 * Images (sdk/PROPOSAL-game-library.md): the shapes of launcher/library.h at 1080 lines (the ring
 * and the card at points worked out by hand), one image quad through the reference by hand.
 * Exit 0 = all right and every control seen; 3 otherwise; 1 setup.
 */
#include <stdio.h>
#include <stdlib.h>
#include "launcher/library.h"
#include "launcher/ui.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc((size_t)n);
	if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) {
		fclose(f);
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

/* "Ação" at pen (100, 200), size 0, checked against the table by hand: returns the failures. */
static int layout_ok(const struct ui_font *f, const struct ui_quad *q, unsigned n)
{
	static const uint32_t cps[4] = { 0x41, 0xe7, 0xe3, 0x6f };
	int bad = 0, pen = 100;
	unsigned k = 0;
	for (unsigned i = 0; i < 4; i++) {
		const struct afn_glyph *g = NULL;
		for (unsigned j = 0; j < f->size[0]->nglyphs; j++)
			if (f->glyph[0][j].cp == cps[i])
				g = &f->glyph[0][j];
		if (!g)
			return 99;
		if (g->w && g->h) {
			if (k >= n)
				return 98;
			const struct ui_quad *p = &q[k++];
			bad += p->x != pen + g->xoff || p->y != 200 + g->yoff || p->w != g->w || p->h != g->h ||
			       p->u != g->x || p->v != g->y || p->solid;
		}
		pen += g->advance;
	}
	return bad + (k != n);
}

int main(void)
{
	size_t afn_len, raw_len;
	uint8_t *afn = read_all("shell/font/ui.afn", &afn_len), *raw = read_all("shell/font/ui.r8", &raw_len);
	if (!afn || !raw) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 missing (run make in shell)\n");
		return 1;
	}
	struct ui_font f;
	char err[128];
	CHECK(!ui_font_parse(&f, afn, afn_len, err, sizeof err), "the table: %s", err);
	if (fails)
		return 3;
	f.atlas = raw;
	CHECK(raw_len == (size_t)f.h->atlas_w * f.h->atlas_h && crc32_buf(raw, raw_len) == f.h->atlas_crc32,
	      "the rebuilt linear atlas is not the one the table describes");
	CHECK(!ui_font_styles_ok(&f, err, sizeof err), "the styles: %s", err);
	if (fails)
		return 3;
	{       /* the weights: the summed coverage of "o" at 32 px, 600 against 400 */
		uint64_t ink[2] = { 0, 0 };
		const unsigned st[2] = { UI_TITLE, UI_BODY };
		for (unsigned k = 0; k < 2; k++) {
			const struct afn_glyph *g = ui_glyph(&f, st[k], 'o');
			for (unsigned y = 0; g && y < g->h; y++)
				for (unsigned x = 0; x < g->w; x++)
					ink[k] += raw[(size_t)(g->y + y) * f.h->atlas_w + g->x + x];
		}
		CHECK(ink[0] > ink[1] + ink[1] / 10, "the 600 \"o\" (%llu) is not heavier than the 400 one (%llu)",
		      (unsigned long long)ink[0], (unsigned long long)ink[1]);
		printf("weights: \"o\" at 32 px, coverage 600 %llu, 400 %llu (%.2fx)\n", (unsigned long long)ink[0],
		       (unsigned long long)ink[1], ink[1] ? (double)ink[0] / (double)ink[1] : 0.0);
	}

	/* UTF-8 */
	const char *s = "A\xc3\xa7\xc3\xa3o\xe2\x82\xac";        /* "Ação€" */
	uint32_t got[5];
	for (unsigned i = 0; i < 5; i++)
		got[i] = ui_utf8_next(&s);
	CHECK(got[0] == 0x41 && got[1] == 0xe7 && got[2] == 0xe3 && got[3] == 0x6f && got[4] == '?' && !*s,
	      "UTF-8: %x %x %x %x %x", got[0], got[1], got[2], got[3], got[4]);

	/* layout */
	static struct ui_quad qs[64];
	struct ui_list l = { qs, 0, 64, false, 0, 0 };
	const float white[4] = { 1, 1, 1, 1 };
	const int end = ui_text(&l, &f, 0, 100, 200, "Ação", white);
	CHECK(layout_ok(&f, l.q, l.n) == 0, "the layout of \"Ação\" differs from the table by hand");
	const int adv = ui_glyph(&f, 0, 'A')->advance + ui_glyph(&f, 0, 0xe7)->advance + ui_glyph(&f, 0, 0xe3)->advance +
	                ui_glyph(&f, 0, 'o')->advance;
	CHECK(end == 100 + adv && ui_text_width(&f, 0, "Ação") == adv, "pen / width");
	CHECK(ui_glyph(&f, 1, 0xff) && !ui_glyph(&f, 1, 0x100) && !ui_glyph(&f, 0, 0x7f), "glyph ranges");

	/* vertices: the first glyph quad and one solid rectangle, on a 2560x1080 target */
	struct ui_vtx v[12];
	struct ui_list one = { qs, 1, 64, false, 0, 0 };
	ui_vertices(&one, &f, 2560, 1080, v, 0, 0);
	const struct ui_quad *a = &qs[0];
	CHECK(v[0].x == 2.0f * a->x / 2560 - 1 && v[0].y == 2.0f * a->y / 1080 - 1 &&
	      v[5].x == 2.0f * (a->x + a->w) / 2560 - 1 && v[5].y == 2.0f * (a->y + a->h) / 1080 - 1, "glyph clip space");
	CHECK(v[0].u == (float)a->u / f.h->atlas_w && v[5].v == (float)(a->v + a->h) / f.h->atlas_h, "glyph uv");
	struct ui_quad rq[1];
	struct ui_list r1 = { rq, 0, 1, false, 0, 0 };
	ui_rect(&r1, &f, 10, 20, 30, 40, white);
	ui_vertices(&r1, &f, 2560, 1080, v, 0, 0);
	const float cu = (f.h->white_x + f.h->white_w / 2u + 0.5f) / f.h->atlas_w;
	bool same = true;
	for (unsigned i = 0; i < 6; i++)
		same &= v[i].u == cu;
	CHECK(same && raw[(size_t)rq[0].v * f.h->atlas_w + rq[0].u] == 255, "a solid quad samples the white texel");

	/* the reference by hand on 8x4: background 0xFF112030 (R 17, G 32, B 48; R chosen so that no
	 * result sits on a rounding tie) */
	uint32_t img[32];
	for (unsigned i = 0; i < 32; i++)
		img[i] = 0xFF112030u;
	struct ui_quad hq[2];
	struct ui_list hl = { hq, 0, 2, false, 0, 0 };
	const float half[4] = { 1.0f, 0.5f, 0.0f, 0.5f };
	ui_rect(&hl, &f, 0, 0, 2, 2, white);
	ui_rect(&hl, &f, 4, 0, 2, 2, half);
	/* straight alpha: CB_BLEND0_CONTROL with color SRC_ALPHA (4) ADD (0) ONE_MINUS_SRC_ALPHA (5),
	 * alpha ONE (1) ADD ONE_MINUS_SRC_ALPHA (5), separate (bit 29), enable (bit 30): the word
	 * tests/graphics' font atlas test used, 0x65010504 */
	const uint32_t cbw = 0x65010504u;
	CHECK(!ui_reference(&hl, &f, cbw, img, 8, 4, 8, NULL), "reference");
	/* white over it, alpha 1: (255, 255, 255, 255). Half (x 255): R = 0.5*255 + 0.5*17 = 136,
	 * G = 0.5*0.5*255 + 0.5*32 = 79.75 -> 80, B = 0 + 0.5*48 = 24, A = 0.5*255 + 0.5*255 = 255 */
	CHECK(img[0] == 0xFFFFFFFFu && img[9] == 0xFFFFFFFFu, "opaque white: 0x%08x", img[0]);
	CHECK(img[4] == 0xFF885018u && img[13] == 0xFF885018u, "half transparent: 0x%08x (expected 0xff885018)", img[4]);
	CHECK(img[2] == 0xFF112030u && img[16] == 0xFF112030u, "outside the quads untouched");

	/* ---- images (sdk/PROPOSAL-game-library.md): the shapes, one image quad by hand ---- */
	const struct lib_geom gm = lib_geom_for(1080);
	CHECK(gm.cover == 384 && gm.radius == 20 && gm.gap == 6 && gm.ring_w == 4 && gm.ring_r == 28 && gm.tile == 404,
	      "the geometry at 1080 lines (DESIGN.md)");
	struct lib_atlas at;
	/* the first row: three tiles, the boot's lockup right of them (launcher/boot.h, 552 px at 1080 lines) and the
	 * copy's pills one pixel right of it (launcher/copy_shapes.h: 20 + 20 + 29 x 4 and a pixel after each, 162 px), the
	 * status pill's USB sign one pixel right of them (launcher/usb_sign.h: 24 + 8 and a pixel after each, 34 px), the
	 * icon set one pixel right of it (launcher/icons.h: 11 icons of 24 and a pixel after each, 275 px), the banner's
	 * shadow one pixel right of it (launcher/shadow.h: 2 k + 1 = 297 px, k = 2 e, e 74 at 1080 lines), the Package
	 * Installer's shapes and pictures one pixel right of it (launcher/pkg_shapes.h: nine squares of 72 and a pixel between, 656 px) */
	CHECK(!lib_atlas_build(&at, &gm, NULL, 0) &&
	              at.w == 3 * 404 + boot_box_for(1080).w + 1 + 162 + 1 + 34 + 1 + 275 + 1 + 297 + 1 + 656 && pkx_w(1080) == 656 &&
	              cs_row_w(1080) == 162 && usb_row_w(1080) == 34 && icon_row_w(1080) == 275 && nb_sh_side(1080) == 297 &&
	              at.h == 404 &&
	              at.tiles == 3,
	      "an atlas of no cover");
#define AT(x, y) (at.rgba[((size_t)(y) * at.w + (x)) * 4 + 3])
	/* the ring (tile 0): its top edge's middle is inside for 4 px then the hole; a corner pixel is outside the
	 * 28 px radius; the centre is the hole */
	CHECK(AT(202, 0) == 255 && AT(202, 3) == 255 && AT(202, 4) == 0 && AT(0, 0) == 0 && AT(202, 202) == 0,
	      "the ring: %u %u %u %u %u", AT(202, 0), AT(202, 3), AT(202, 4), AT(0, 0), AT(202, 202));
	/* the card (tile 1 at x 404): the corner outside the 20 px radius, the edge's middle and the centre inside;
	 * at (4, 4) every sample is beyond the arc (from its centre (20, 20): 15.1 to 15.9 px a side, x sqrt 2 > 21);
	 * at (5, 5) one sample of 16, (5.875, 5.875), is inside (14.125 x sqrt 2 = 19.98): alpha (255 + 8) / 16 = 16 */
	CHECK(AT(404, 0) == 0 && AT(404 + 192, 0) == 255 && AT(404, 192) == 255 && AT(404 + 192, 192) == 255 &&
	      AT(404 + 4, 4) == 0 && AT(404 + 5, 5) == 16 && AT(404 + 6, 6) == 255, "the card's corner: %u %u %u", AT(404, 0),
	      AT(404 + 5, 5), AT(404 + 6, 6));
	/* the wordmark (tile 2 at x 808; launcher/brand.h; 1 px per unit, unit (u, v) at pixel (u + 2, v + 2)):
	 * pixel (28, 30) holds the a's stem (x 26) within 0.875 of every sample: 255; pixel (30, 30) is 2.125 to
	 * 2.875 from the stem and from the bowl (centre (14, 28), radius 12), three sample columns of four within
	 * 2.75: (255 x 12 + 8) / 16 = 191; the dot's region starts 47 rows down (46 + 1): its centre (64, 5) is in
	 * pixel (66, 7), all inside the 4.25 radius; pixel (71, 7) is beyond it */
	CHECK(AT(808 + 28, 30) == 255 && AT(808 + 30, 30) == 191 && AT(808 + 66, 47 + 7) == 255 && AT(808 + 71, 47 + 7) == 0 &&
	      AT(808 + 66, 7) == 0, "the wordmark: %u %u %u %u %u", AT(808 + 28, 30), AT(808 + 30, 30), AT(808 + 66, 47 + 7),
	      AT(808 + 71, 47 + 7), AT(808 + 66, 7));
	/* the pad's prompt (launcher/prompt.h), 94 rows down (2 x (46 + 1)), layer L at x 808 + 49 L, 1 px per unit:
	 * the disc's corner pixel is outside r 24 (0), its centre inside (255); the border's pixel (0, 24) has
	 * every sample 23.125 to 23.875 from (24, 24), inside the 23..24 ring (255), its centre pixel (0) */
	CHECK(AT(808, 94) == 0 && AT(808 + 24, 94 + 24) == 255 && AT(808 + 49, 94 + 24) == 255 &&
	      AT(808 + 49 + 24, 94 + 24) == 0,
	      "the prompt: %u %u %u %u", AT(808, 94), AT(808 + 24, 94 + 24), AT(808 + 49, 94 + 24), AT(808 + 49 + 24, 94 + 24));
#undef AT
	free(at.rgba);
	{
		/* a 2x1 image, white colour, over (17, 32, 48): texel 0 (255, 0, 128, 255) -> R 255, G 0,
		 * B: 128/255 = 0.501961 in FP32, FP16 rounded toward zero (step 2^-12) 2056/4096 = 0.501953,
		 * x 255 = 127.998 -> 128; texel 1 (255, 255, 255, 0): alpha 0, the background stays */
		const uint8_t tex[8] = { 255, 0, 128, 255, 255, 255, 255, 0 };
		const struct ui_image im = { tex, 2, 1 };
		struct ui_quad iq[1];
		struct ui_list il = { iq, 0, 1, false, 0, 0 };
		ui_image_quad(&il, 1, 0, 2, 1, 0, 0, white);
		uint32_t px[4] = { 0xFF112030u, 0xFF112030u, 0xFF112030u, 0xFF112030u };
		CHECK(!ui_reference_img(&il, &im, cbw, px, 4, 1, 4, NULL, NULL), "image reference");
		CHECK(px[0] == 0xFF112030u && px[1] == 0xFFFF0080u && px[2] == 0xFF112030u && px[3] == 0xFF112030u,
		      "image quad by hand: %08x %08x %08x", px[0], px[1], px[2]);
		struct ui_vtx iv[6];
		ui_vertices_tex(&il, 2, 1, 4, 1, iv, 0, 0);
		CHECK(iv[0].u == 0.0f && iv[5].u == 1.0f && iv[0].x == -0.5f && iv[5].x == 0.5f, "image quad vertices");
	}

	/* ---- controls ---- */
	int seen = 0;
	/* a glyph moved by one pixel in the table: the layout check must fail */
	struct afn_glyph *ga = (struct afn_glyph *)ui_glyph(&f, 0, 0xe7);
	struct ui_list l2 = { qs, 0, 64, false, 0, 0 };
	ui_text(&l2, &f, 0, 100, 200, "Ação", white);   /* laid out from the right table */
	ga->x += 1;                                         /* checked against the moved one */
	seen += layout_ok(&f, l2.q, l2.n) != 0;
	ga->x -= 1;
	printf("control glyph-moved   %s\n", seen == 1 ? "seen" : "NOT SEEN");
	/* a quad from the wrong glyph: "Bção" checked as "Ação" */
	struct ui_list l3 = { qs, 0, 64, false, 0, 0 };
	ui_text(&l3, &f, 0, 100, 200, "Bção", white);
	const int s2 = layout_ok(&f, l3.q, l3.n) != 0;
	seen += s2;
	printf("control wrong-glyph   %s\n", s2 ? "seen" : "NOT SEEN");

	/* a style in the wrong weight (Title as 400): the styles check must refuse the table */
	struct afn_size *sz1 = (struct afn_size *)f.size[UI_TITLE];
	sz1->weight = 400;
	const int s3 = ui_font_styles_ok(&f, err, sizeof err) != 0;
	sz1->weight = 600;
	seen += s3;
	printf("control wrong-weight  %s\n", s3 ? "seen" : "NOT SEEN");

	printf("ui_cpu_test: %d check failures, %d/3 controls seen\n", fails, seen);
	return fails == 0 && seen == 3 ? 0 : 3;
}
