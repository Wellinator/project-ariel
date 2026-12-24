/* SPDX-License-Identifier: MIT */
/*
 * fontc: the launcher's glyph atlas, offline (sdk/PROPOSAL-launcher.md, point 3).
 *
 *   fontc --style PX:WEIGHT:FILE.ttf:SHA256 [--style ...] (1 to 12) --width 1024 \
 *         --out-raw atlas.r8 --out-afn atlas.afn
 *   fontc --check atlas.r8 atlas.afn
 *
 * Rasterizes U+0020..U+007E and U+00A0..U+00FF for each style (an em size in one font file) with
 * stb_truetype (v1.26, tools/fontc/README.md) into one 8-bit coverage atlas, and writes the glyph
 * table (shell/launcher/afn.h, version 2). WEIGHT must be the file's own OS/2 usWeightClass
 * (OpenType specification, "OS/2 - OS/2 and Windows Metrics Table", offset 4): a style cannot
 * claim a weight its file does not have. stb_truetype draws a variable font's default instance
 * only, so each weight is its own static file. The atlas is linear, row-major, width x height bytes; tools/texc turns
 * it into the hardware's layout. Packing is deterministic: a block of 255 first (for solid
 * rectangles), then each size's glyphs in code point order on shelves, one empty pixel around
 * every bitmap. Every metric is rounded to whole pixels.
 *
 * --check: every glyph of both ranges present per style, two styles never the same size and
 * weight, inside the atlas, no two bitmaps
 * overlapping, the white block all 255, the atlas CRC equal to the table's.
 */
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../shell/launcher/afn.h"

#define MAX_SIZES  12        /* UI_MAX_SIZES: the HUD's table has 11 (shell/launcher/hud_draw.h HUD_NTABLE) */
#define MAX_GLYPHS 256
#define WHITE      4u        /* the white block's side */
#define GAP        1u        /* empty pixels around each bitmap */

static const struct { uint32_t lo, hi; } ranges[] = { { 0x20, 0x7e }, { 0xa0, 0xff } };

static void die(const char *msg, ...) __attribute__((noreturn, format(printf, 1, 2)));
static void die(const char *msg, ...)
{
	va_list ap;
	va_start(ap, msg);
	fprintf(stderr, "fontc: ");
	vfprintf(stderr, msg, ap);
	fprintf(stderr, "\n");
	va_end(ap);
	exit(2);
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

static uint8_t *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		die("cannot open %s", path);
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *buf = malloc((size_t)n);
	if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n)
		die("cannot read %s", path);
	fclose(f);
	*len = (size_t)n;
	return buf;
}

static unsigned glyph_count(void)
{
	unsigned n = 0;
	for (unsigned r = 0; r < sizeof(ranges) / sizeof(ranges[0]); r++)
		n += ranges[r].hi - ranges[r].lo + 1;
	return n;
}

/* ---- --check ---- */

static int check(const char *raw_path, const char *afn_path)
{
	size_t raw_len, afn_len;
	uint8_t *raw = read_file(raw_path, &raw_len);
	uint8_t *afn = read_file(afn_path, &afn_len);
	const struct afn_header *h = (const struct afn_header *)afn;
	int bad = 0;

	if (afn_len < sizeof(*h) || memcmp(h->magic, AFN_MAGIC, 4) || h->version != AFN_VERSION)
		die("%s: not an AFN%u table", afn_path, AFN_VERSION);
	if ((size_t)h->atlas_w * h->atlas_h != raw_len)
		die("atlas %ux%u but %zu bytes", h->atlas_w, h->atlas_h, raw_len);
	if (crc32_buf(raw, raw_len) != h->atlas_crc32) {
		printf("FAIL: atlas CRC %08x, table says %08x\n", crc32_buf(raw, raw_len), h->atlas_crc32);
		bad++;
	}
	for (unsigned y = 0; y < h->white_h; y++)
		for (unsigned x = 0; x < h->white_w; x++)
			if (raw[(h->white_y + y) * h->atlas_w + h->white_x + x] != 255) {
				printf("FAIL: white block texel (%u,%u) is %u\n", x, y,
				       raw[(h->white_y + y) * h->atlas_w + h->white_x + x]);
				bad++;
			}

	/* Every rectangle, for the overlap check: the white block, then the glyphs. */
	struct rect { unsigned x, y, w, h; } *rects = calloc(1 + MAX_SIZES * MAX_GLYPHS, sizeof(*rects));
	unsigned nr = 0;
	rects[nr++] = (struct rect){ h->white_x, h->white_y, h->white_w, h->white_h };

	if (!h->nsizes || h->nsizes > MAX_SIZES)
		die("%u styles (1..%u)", h->nsizes, MAX_SIZES);
	uint32_t px_of[MAX_SIZES], weight_of[MAX_SIZES];
	size_t off = sizeof(*h);
	for (uint32_t s = 0; s < h->nsizes; s++) {
		if (off + sizeof(struct afn_size) > afn_len)
			die("table truncated");
		const struct afn_size *sz = (const struct afn_size *)(afn + off);
		off += sizeof(*sz);
		const struct afn_glyph *g = (const struct afn_glyph *)(afn + off);
		off += (size_t)sz->nglyphs * sizeof(*g);
		if (off > afn_len)
			die("table truncated");
		if (sz->nglyphs != glyph_count()) {
			printf("FAIL: size %u has %u glyphs, expected %u\n", sz->px, sz->nglyphs, glyph_count());
			bad++;
		}
		if (sz->weight < 100 || sz->weight > 900) {
			printf("FAIL: style %u weight %u (100..900)\n", s, sz->weight);
			bad++;
		}
		for (uint32_t t = 0; t < s; t++)
			if (px_of[t] == sz->px && weight_of[t] == sz->weight) {
				printf("FAIL: styles %u and %u are both %u px / %u\n", t, s, sz->px, sz->weight);
				bad++;
			}
		px_of[s] = sz->px;
		weight_of[s] = sz->weight;
		unsigned i = 0;
		for (unsigned r = 0; r < sizeof(ranges) / sizeof(ranges[0]); r++)
			for (uint32_t cp = ranges[r].lo; cp <= ranges[r].hi && i < sz->nglyphs; cp++, i++) {
				if (g[i].cp != cp) {
					printf("FAIL: size %u glyph %u is U+%04X, expected U+%04X\n", sz->px, i, g[i].cp, cp);
					bad++;
				}
				if (g[i].x + g[i].w > h->atlas_w || g[i].y + g[i].h > h->atlas_h) {
					printf("FAIL: size %u U+%04X outside the atlas\n", sz->px, g[i].cp);
					bad++;
				}
				if (g[i].w && g[i].h)
					rects[nr++] = (struct rect){ g[i].x, g[i].y, g[i].w, g[i].h };
				if (cp > 0x20 && cp != 0xa0 && cp != 0xad && (!g[i].w || !g[i].h)) {
					printf("FAIL: size %u U+%04X has no bitmap\n", sz->px, cp);
					bad++;
				}
			}
	}
	if (off != afn_len) {
		printf("FAIL: %zu bytes after the last glyph\n", afn_len - off);
		bad++;
	}
	for (unsigned a = 0; a < nr; a++)
		for (unsigned b = a + 1; b < nr; b++)
			if (rects[a].x < rects[b].x + rects[b].w && rects[b].x < rects[a].x + rects[a].w &&
			    rects[a].y < rects[b].y + rects[b].h && rects[b].y < rects[a].y + rects[a].h) {
				printf("FAIL: rectangles %u and %u overlap\n", a, b);
				bad++;
			}
	printf("fontc --check: %ux%u, %u styles, %u rectangles, %d failures\n", h->atlas_w, h->atlas_h,
	       h->nsizes, nr, bad);
	return bad ? 3 : 0;
}

/* ---- generation ---- */

struct gen_glyph {
	uint32_t cp;
	int glyph;
	int x0, y0, x1, y1;   /* bitmap box from stb, relative to the pen on the baseline */
	int advance;
	unsigned ax, ay;      /* place in the atlas */
};

static int parse_hex(const char *s, uint8_t out[32])
{
	if (strlen(s) != 64)
		return -1;
	for (int i = 0; i < 32; i++) {
		unsigned v;
		if (sscanf(s + 2 * i, "%2x", &v) != 1)
			return -1;
		out[i] = (uint8_t)v;
	}
	return 0;
}

/* The file's OS/2 usWeightClass (big-endian uint16 at offset 4 of the OS/2 table), or 0. */
static unsigned os2_weight(const stbtt_fontinfo *font)
{
	const stbtt_uint32 os2 = stbtt__find_table(font->data, (stbtt_uint32)font->fontstart, "OS/2");
	return os2 ? ttUSHORT(font->data + os2 + 4) : 0;
}

struct style {
	unsigned px, weight;
	const char *path;
	uint8_t sha[32];
	uint8_t *data;
	stbtt_fontinfo font;
	float scale;
};

int main(int argc, char **argv)
{
	const char *raw_out = NULL, *afn_out = NULL;
	unsigned width = 1024, nst = 0;
	static struct style st[MAX_SIZES];
	static char argcopy[MAX_SIZES][1024];

	if (argc == 4 && !strcmp(argv[1], "--check"))
		return check(argv[2], argv[3]);
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		if (i + 1 >= argc)
			die("missing value after %s", a);
		const char *v = argv[++i];
		if (!strcmp(a, "--style")) {
			if (nst == MAX_SIZES)
				die("more than %u styles", MAX_SIZES);
			/* PX:WEIGHT:PATH:SHA256; the path may hold ':', the hash follows the last one */
			snprintf(argcopy[nst], sizeof argcopy[nst], "%s", v);
			char *c = argcopy[nst], *e1 = strchr(c, ':'), *e2 = e1 ? strchr(e1 + 1, ':') : NULL;
			char *e3 = strrchr(c, ':');
			if (!e1 || !e2 || e3 == e2 || parse_hex(e3 + 1, st[nst].sha))
				die("--style %s: PX:WEIGHT:FILE:SHA256 (64 hex digits)", v);
			*e1 = *e2 = *e3 = 0;
			st[nst].px = (unsigned)strtoul(c, NULL, 10);
			st[nst].weight = (unsigned)strtoul(e1 + 1, NULL, 10);
			st[nst].path = e2 + 1;
			if (st[nst].px < 8 || st[nst].px > 128)
				die("--style %s: size %u px (8..128)", v, st[nst].px);
			nst++;
		}
		else if (!strcmp(a, "--width")) width = (unsigned)atoi(v);
		else if (!strcmp(a, "--out-raw")) raw_out = v;
		else if (!strcmp(a, "--out-afn")) afn_out = v;
		else die("unknown option %s", a);
	}
	if (!nst || !raw_out || !afn_out)
		die("usage: fontc --style PX:WEIGHT:FILE:SHA256 [--style ...] [--width 1024] --out-raw R --out-afn A");

	struct afn_header hdr;
	memset(&hdr, 0, sizeof(hdr));
	memcpy(hdr.magic, AFN_MAGIC, 4);
	hdr.version = AFN_VERSION;
	hdr.nsizes = nst;

	for (unsigned s = 0; s < nst; s++) {
		size_t len;
		st[s].data = read_file(st[s].path, &len);
		if (!stbtt_InitFont(&st[s].font, st[s].data, stbtt_GetFontOffsetForIndex(st[s].data, 0)))
			die("%s: stbtt_InitFont failed", st[s].path);
		const unsigned w = os2_weight(&st[s].font);
		if (w != st[s].weight)
			die("%s: OS/2 usWeightClass is %u, the style says %u", st[s].path, w, st[s].weight);
		for (unsigned t = 0; t < s; t++)
			if (st[t].px == st[s].px && st[t].weight == st[s].weight)
				die("styles %u and %u are both %u px / %u", t, s, st[s].px, st[s].weight);
		st[s].scale = stbtt_ScaleForMappingEmToPixels(&st[s].font, (float)st[s].px);
	}

	/* Measure and place. */
	static struct gen_glyph gg[MAX_SIZES][MAX_GLYPHS];
	unsigned ng = glyph_count();
	unsigned cx = GAP + WHITE + GAP, cy = GAP, row_h = WHITE;
	hdr.white_x = GAP; hdr.white_y = GAP; hdr.white_w = WHITE; hdr.white_h = WHITE;
	for (unsigned s = 0; s < nst; s++) {
		const stbtt_fontinfo *font = &st[s].font;
		const float scale = st[s].scale;
		unsigned i = 0;
		for (unsigned r = 0; r < sizeof(ranges) / sizeof(ranges[0]); r++)
			for (uint32_t cp = ranges[r].lo; cp <= ranges[r].hi; cp++, i++) {
				struct gen_glyph *g = &gg[s][i];
				g->cp = cp;
				g->glyph = stbtt_FindGlyphIndex(font, (int)cp);
				if (!g->glyph)
					die("U+%04X is not in %s", cp, st[s].path);
				int adv, lsb;
				stbtt_GetGlyphHMetrics(font, g->glyph, &adv, &lsb);
				g->advance = (int)lroundf(adv * scale);
				stbtt_GetGlyphBitmapBox(font, g->glyph, scale, scale, &g->x0, &g->y0, &g->x1, &g->y1);
				unsigned w = (unsigned)(g->x1 - g->x0), h = (unsigned)(g->y1 - g->y0);
				if (!w || !h)
					continue;
				if (cx + w + GAP > width) {        /* next shelf */
					cx = GAP;
					cy += row_h + GAP;
					row_h = 0;
				}
				g->ax = cx;
				g->ay = cy;
				cx += w + GAP;
				if (h > row_h)
					row_h = h;
			}
	}
	unsigned height = (cy + row_h + GAP + 7u) & ~7u;
	hdr.atlas_w = width;
	hdr.atlas_h = height;

	/* Render. */
	uint8_t *atlas = calloc((size_t)width * height, 1);
	for (unsigned y = 0; y < WHITE; y++)
		memset(atlas + (size_t)(GAP + y) * width + GAP, 255, WHITE);
	for (unsigned s = 0; s < nst; s++)
		for (unsigned i = 0; i < ng; i++) {
			struct gen_glyph *g = &gg[s][i];
			int w = g->x1 - g->x0, h = g->y1 - g->y0;
			if (w && h)
				stbtt_MakeGlyphBitmap(&st[s].font, atlas + (size_t)g->ay * width + g->ax, w, h, (int)width,
				                      st[s].scale, st[s].scale, g->glyph);
		}
	hdr.atlas_crc32 = crc32_buf(atlas, (size_t)width * height);

	/* Write. */
	FILE *f = fopen(raw_out, "wb");
	if (!f || fwrite(atlas, 1, (size_t)width * height, f) != (size_t)width * height || fclose(f))
		die("cannot write %s", raw_out);
	f = fopen(afn_out, "wb");
	if (!f)
		die("cannot write %s", afn_out);
	fwrite(&hdr, sizeof(hdr), 1, f);
	for (unsigned s = 0; s < nst; s++) {
		int asc, desc, gap;
		stbtt_GetFontVMetrics(&st[s].font, &asc, &desc, &gap);
		struct afn_size sz = {
			.px = st[s].px, .weight = st[s].weight, .ascent = (int32_t)lroundf(asc * st[s].scale),
			.descent = (int32_t)lroundf(desc * st[s].scale), .line_gap = (int32_t)lroundf(gap * st[s].scale),
			.nglyphs = ng,
		};
		memcpy(sz.font_sha256, st[s].sha, 32);
		fwrite(&sz, sizeof(sz), 1, f);
		for (unsigned i = 0; i < ng; i++) {
			const struct gen_glyph *g = &gg[s][i];
			int w = g->x1 - g->x0, h = g->y1 - g->y0;
			struct afn_glyph out = {
				.cp = g->cp, .x = (uint16_t)(w && h ? g->ax : 0), .y = (uint16_t)(w && h ? g->ay : 0),
				.w = (uint16_t)(w && h ? w : 0), .h = (uint16_t)(w && h ? h : 0),
				.xoff = (int16_t)g->x0, .yoff = (int16_t)g->y0, .advance = (int16_t)g->advance,
			};
			fwrite(&out, sizeof(out), 1, f);
		}
	}
	if (fclose(f))
		die("cannot write %s", afn_out);
	printf("fontc: %ux%u atlas, %u styles x %u glyphs, crc %08x\n", width, height, nst, ng, hdr.atlas_crc32);
	for (unsigned s = 0; s < nst; s++)
		printf("fontc: style %u: %u px, weight %u, %s\n", s, st[s].px, st[s].weight, st[s].path);
	return 0;
}
