// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceFont's step 4 (libs/font_draw.c) with the real FreeType and font files,
 * against research/libSceFont-spec.md. Drawn glyphs are compared with stb_truetype's rasteriser: a TrueType outline
 * read by stb_truetype itself, a CFF one by test_font_tables.h, none by FreeType. Then the edges and the scissor with
 * guard bytes, glyphs that meet, the glyph object, threads, each allocation failing in turn, damaged fonts, the stops
 * and the cost. ARIEL_FONTS names the files' folder. Run by `make -C system check`; built again with
 * FONT_DRAW_MUTATION 1 to 6 as its controls. `test_font_draw picture <file.pgm>` draws one line as title I does.
 */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../tools/fontc/stb_truetype.h"
#include "test_font_tables.h"
#pragma GCC diagnostic pop

#include "libs/font_state.h"
#include FT_OUTLINE_H
#include "libs/process.h"

/* the title's object: 0x80 bytes, the first 0x28 written */
struct surface { uint8_t *buffer; uint32_t stride, pixel, w, h, x0, y0, x1, y1; uint8_t rest[0x58]; };
int sceFontMemoryInit(void *, void *, uint32_t, const struct font_interface *, void *, void *, void *);
const void *sceFontSelectLibraryFt(int), *sceFontSelectRendererFt(int);
int sceFontCreateLibraryWithEdition(void *, const void *, uint64_t, void **), sceFontCreateRendererWithEdition(void *, const void *, uint64_t, void **);
int sceFontSupportSystemFonts(void *), sceFontSupportExternalFonts(void *, uint32_t, uint32_t);
int sceFontOpenFontSet(void *, uint32_t, uint32_t, const void *, void **), sceFontOpenFontMemory(void *, const void *, uint32_t, const uint32_t *, void **);
int sceFontOpenFontInstance(void *, const void *, void **), sceFontCloseFont(void *);
int sceFontBindRenderer(void *, void *), sceFontUnbindRenderer(void *);
int sceFontSetScalePixel(void *, float, float), sceFontSetupRenderScalePixel(void *, float, float);
int sceFontGetHorizontalLayout(void *, float *), sceFontGetRenderCharGlyphMetrics(void *, uint32_t, float *);
int sceFontRenderSurfaceInit(struct surface *, void *, uint32_t, uint32_t, uint32_t, uint32_t);
int sceFontRenderCharGlyphImageHorizontal(void *, uint32_t, struct surface *, float *, void *, float, float);
int sceFontGenerateCharGlyph(void *, uint32_t, const void *, void **), sceFontGlyphDefineAttribute(void *, uint32_t, uint32_t);
int sceFontDeleteGlyph(void *, void **);

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
static const char *g_want_stop;
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(!g_want_stop || strstr(why, g_want_stop) ? 7 : 8);
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static _Atomic int g_live, g_taken;
static int g_fail_at = -1, g_keep;
static int fails(void) { int n = g_taken++; return g_fail_at >= 0 && n >= g_fail_at; }
static void *ms_allocate(void *m, uint32_t size) { (void)m; if (fails()) return NULL; g_live++; return malloc(size); }
static void ms_free(void *m, void *p) { (void)m; g_live -= p != NULL; if (!g_keep) free(p); }
static void *ms_reallocate(void *m, void *p, uint32_t size) { (void)m; if (fails()) return NULL; g_live += !p; return realloc(p, size); }
static void *ms_allocate_zeroed(void *m, uint32_t n, uint32_t size) { (void)m; if (fails()) return NULL; g_live++; return calloc(n, size); }
static const struct font_interface g_table = { ms_allocate, ms_free, ms_reallocate, ms_allocate_zeroed };

#define EDITION 0x0700100000000000ull
static uint8_t g_desc[0x40];
static void *g_lib, *g_renderer;
static const uint8_t k_param[0x20] = { 0xd3, 0x0f, 0, 0, 0, 0, 1, 1 };

static void *open_bound(uint32_t id)
{
	void *f = NULL, *n = NULL;
	expect("OpenFontSet", sceFontOpenFontSet(g_lib, id, 2, NULL, &f), 0);
	expect("OpenFontInstance", sceFontOpenFontInstance(f, NULL, &n), 0);
	expect("BindRenderer", sceFontBindRenderer(n, g_renderer), 0);
	return n;
}
static void scale_both(void *n, float w, float h)
{
	expect("SetScalePixel", sceFontSetScalePixel(n, w, h) | sceFontSetupRenderScalePixel(n, w, h), 0);
}

/* A cleared surface in the middle of guard bytes: rows above and below, and the rest of each row */
#define GUARD 0xa5
enum { PAD = 13, ROWS = 8 };
static struct surface surface(uint32_t w, uint32_t h)
{
	struct surface s;
	uint32_t stride = w + PAD;
	uint8_t *p = malloc((size_t)stride * (h + 2 * ROWS));
	memset(p, GUARD, (size_t)stride * (h + 2 * ROWS));
	memset(&s, GUARD, sizeof s);
	sceFontRenderSurfaceInit(&s, p + (size_t)stride * ROWS, stride, 1, w, h);
	for (uint32_t y = 0; y < h; y++)
		memset(s.buffer + (size_t)y * stride, 0, w);
	return s;
}
static void surface_clear(struct surface *s) { for (uint32_t y = 0; y < s->h; y++) memset(s->buffer + (size_t)y * s->stride, 0, s->w); }
static long guards_broken(const struct surface *s)
{
	long bad = 0;
	const uint8_t *p = s->buffer - (size_t)s->stride * ROWS;
	for (size_t i = 0; i < (size_t)s->stride * (s->h + 2 * ROWS); i++) {
		size_t row = i / s->stride, x = i % s->stride;
		bad += (row < ROWS || row >= ROWS + s->h || x >= s->w) && p[i] != GUARD;
	}
	for (size_t i = 0; i < sizeof s->rest; i++)
		bad += s->rest[i] != GUARD;
	return bad;
}
static long g_broken;            /* guard bytes, over every surface drawn on */
static void surface_free(struct surface *s) { free(s->buffer - (size_t)s->stride * ROWS); }
static uint8_t at(const struct surface *s, int x, int y)
{
	return x < 0 || y < 0 || x >= (int)s->w || y >= (int)s->h ? 0 : s->buffer[(size_t)y * s->stride + (size_t)x];
}

/* ---- against stb_truetype's rasteriser ---- */
enum { TRUETYPE, CFF, KINDS };
enum { SQUARE, APART, FRACTION, CASES };
static const char *const k_judged[KINDS][CASES] = {
	{ "TrueType: the coverage against the outline", "TrueType, w apart from h: the coverage against the outline", "TrueType, at a fraction of a pixel: the coverage against the outline" },
	{ "CFF: the coverage against the outline", "CFF, w apart from h: the coverage against the outline", "CFF, at a fraction of a pixel: the coverage against the outline" },
};
static struct { long glyphs, pixels, wrong, over8, sum, outside, straight; int worst, worst_straight; uint32_t code; } g_judged[KINDS][CASES];

/* The tolerance of a pixel, in 1/255 (derived in the spec). An edge moved by d in x and in y changes the pixel it crosses by at
 * most 2d of its area. Points rounded to 1/64 pixel: d = 1/128. FreeType draws a curve as lines, a conic's within 1/16 pixel
 * in each axis, a cubic's within 1/8. One curved edge in a pixel, or two straight ones; 2 for both sides' rounding to a byte. */
enum { STRAIGHT = 2 * 4 + 2, CONIC = 4 + 32 + 2, CUBIC = 4 + 64 + 2 };

static struct tables g_file[FONT_SET_FILES];
static stbtt_fontinfo g_stb[FONT_SET_FILES];
static struct font_set g_set;
static void files_of(uint32_t id)
{
	char why[256];
	size_t size;
	ariel_font_set(id, &g_set);
	for (int k = 0; k < FONT_SET_FILES; k++) {
		if (k == FONT_FILE_CJK && !(g_set.scripts & FONT_HAN))
			continue;
		struct font_file f = ariel_font_file_of(k, g_set.weight, g_set.chinese);
		const uint8_t *data = ariel_font_file(f.file, &size, why, sizeof why);
		g_file[k] = tables(data, (unsigned)f.face);
		if (g_file[k].glyf)
			stbtt_InitFont(&g_stb[k], data, 0);
	}
}
/* the file of a character and its glyph, 0 when the set does not hold it: as test_font_metrics.c */
static unsigned glyph_of(uint32_t c, int *file)
{
	int k = ariel_font_set_file(g_set.scripts, c);
	unsigned g = k < 0 ? 0 : table_glyph(&g_file[k], c);
	if (!g && k == FONT_FILE_LATIN && g_set.scripts & FONT_SYMBOLS && c >= 0xa0 && c < 0x2c00)
		g = table_glyph(&g_file[k = FONT_FILE_CJK], c);
	*file = k;
	return g;
}
static int outline_of(int k, unsigned g, stbtt_vertex **v)
{
	if (g_file[k].glyf)
		return stbtt_GetGlyphShape(&g_stb[k], (int)g, v);
	static struct step path[1 << 16];
	struct walk w = { .path = path };
	int n = 0;
	glyph_walk(&g_file[k], g, &w);
	*v = calloc((size_t)w.steps + 1, sizeof **v);
	for (int i = 0; i < w.steps; i++, n++) {
		const struct step *p = &path[i];
		stbtt_vertex *o = &(*v)[n];
		o->type = p->is == 'm' ? STBTT_vmove : p->is == 'c' ? STBTT_vcubic : STBTT_vline;
		if (p->is == 'c') {
			o->cx = (short)p[0].x, o->cy = (short)p[0].y, o->cx1 = (short)p[1].x, o->cy1 = (short)p[1].y;
			i += 2;
		}
		o->x = (short)path[i].x;
		o->y = (short)path[i].y;
	}
	return n;
}

static void judge(void *n, uint32_t c, int kase, float w, float h, float x, float y)
{
	enum { SIDE = 192 };
	static struct surface s;
	static uint8_t want[SIDE * SIDE];
	int k;
	unsigned g = glyph_of(c, &k);
	if (!g)
		return;
	if (!s.buffer)
		s = surface(SIDE, SIDE);
	surface_clear(&s);
	float m[8], before[8];
	uint8_t result[0x40], same[0x40];
	memset(result, GUARD, sizeof result);
	memset(same, GUARD, sizeof same);
	memset(m, GUARD, sizeof m);
	memset(before, GUARD, sizeof before);
	sceFontGetRenderCharGlyphMetrics(n, c, before);
	if (sceFontRenderCharGlyphImageHorizontal(n, c, &s, m, result, x, y) || memcmp(m, before, sizeof m) || memcmp(result, same, sizeof same))
		expect("the drawing answers 0, with the metrics' own block and nothing in the result", 1, 0);
	stbtt_vertex *v = NULL;
	int count = outline_of(k, g, &v);
	stbtt__bitmap b = { SIDE, SIDE, SIDE, want };
	memset(want, 0, sizeof want);
	stbtt_Rasterize(&b, 0.01f, v, count, w / (float)g_file[k].upem, h / (float)g_file[k].upem, x, y, 0, 0, 1, NULL);
	int tolerance = STRAIGHT;
	for (int i = 0; i < count; i++)
		if (v[i].type == STBTT_vcurve || v[i].type == STBTT_vcubic)
			tolerance = v[i].type == STBTT_vcurve ? CONIC : CUBIC;
	free(v);
	__typeof__(&g_judged[0][0]) j = &g_judged[g_file[k].glyf ? TRUETYPE : CFF][kase];
	j->glyphs++;
	j->straight += tolerance == STRAIGHT;
	long wrong = 0;
	/* the metrics' box, where step 3 says the glyph is, to 1/64 pixel */
	double left = floor((double)(x + m[2]) - 1 / 64.), right = ceil((double)(x + m[2] + m[0]) + 1 / 64.);
	double top = floor((double)(y - m[3]) - 1 / 64.), bottom = ceil((double)(y - m[3] + m[1]) + 1 / 64.);
	static const uint8_t none[SIDE];
	for (int row = 0; row < SIDE; row++) {
		const uint8_t *got = s.buffer + (size_t)row * s.stride, *stb = want + row * SIDE;
		if (!memcmp(got, none, SIDE) && !memcmp(stb, none, SIDE))
			continue;
		for (int i = 0; i < SIDE; i++) {
			int d = abs(got[i] - stb[i]);
			if (!got[i] && !stb[i])
				continue;
			j->pixels++;
			j->sum += d;
			j->over8 += d > 8;
			wrong += d > tolerance;
			if (tolerance == STRAIGHT && d > j->worst_straight)
				j->worst_straight = d;
			if (d > j->worst) {
				j->worst = d;
				j->code = c;
			}
			j->outside += kase == SQUARE && got[i] && (i < left || i >= right || row < top || row >= bottom);
		}
	}
	j->wrong += wrong != 0;
	g_broken += guards_broken(&s);
}
static void against_stb(void)
{
	static const uint32_t k_ids[] = { 0x180700c4, 0x18071054, 0x18082444, 0x180cac44, 0x180804c7, 0x1a0835d7, 0x1a0835d3 };
	for (unsigned i = 0; i < sizeof k_ids / sizeof k_ids[0]; i++) {
		void *n = open_bound(k_ids[i]);
		files_of(k_ids[i]);
		for (int k = 0; k < 4; k++) {
			static const struct { float w, h, x, y; int kase; } t[] = {
				{ 64, 64, 60, 110, SQUARE }, { 16, 16, 60, 110, SQUARE }, { 23.7f, 41.3f, 60, 110, APART }, { 30, 30, 60.3f, 110.7f, FRACTION },
			};
			scale_both(n, t[k].w, t[k].h);
			for (uint32_t c = 0x21; c < 0x30000; c += c >= 0x3100 ? 97 : k || i > 1 ? 3 : 1)
				judge(n, c, t[k].kase, t[k].w, t[k].h, t[k].x, t[k].y);
		}
		sceFontUnbindRenderer(n);
		sceFontCloseFont(n);
	}
	long outside = 0;
	for (int k = 0; k < KINDS; k++)
		for (int c = 0; c < CASES; c++) {
			__typeof__(&g_judged[0][0]) j = &g_judged[k][c];
			expect(k_judged[k][c], j->wrong, 0);
			outside += j->outside;
			printf("[font] %s: %ld glyphs, %ld pixels, mean difference %.2f of 255, %ld pixels over 8, worst %d (U+%04X, at most %d); worst of %ld straight glyphs %d (at most %d)\n",
			       k_judged[k][c], j->glyphs, j->pixels, (double)j->sum / (double)j->pixels, j->over8, j->worst, j->code, k == CFF ? CUBIC : CONIC, j->straight, j->worst_straight, STRAIGHT);
		}
	expect("the coverage against the metrics' box", outside, 0);
}

/* ---- the edges ---- */
static void edges(void)
{
	enum { W = 60, H = 50, M = 200 };
	void *n = open_bound(0x18082444);
	struct surface whole = surface(3 * M, 3 * M), s = surface(W, H);
	float m[8];
	uint8_t r[0x40];
	long broken = 0, differs = 0, drawn = 0, cut = 0;
	static const uint32_t k_codes[] = { 'Q', 0x9b31, '_' };
	scale_both(n, 90, 90);
	for (unsigned k = 0; k < 3; k++) {
		surface_clear(&whole);
		sceFontRenderCharGlyphImageHorizontal(n, k_codes[k], &whole, m, r, M + 0.25f, M + 0.5f);
		for (int y = -20; y <= 160; y += 9)
			for (int x = -110; x <= 80; x += 7)
				for (int scissor = 0; scissor < 3; scissor++) {         /* none, inside, wider than the surface */
					static const uint32_t k_scissor[][4] = { { 0, 0, W, H }, { 11, 9, 37, 31 }, { 0, 0, W + PAD - 1, H + ROWS - 1 } };
					surface_clear(&s);
					s.x0 = k_scissor[scissor][0];
					s.y0 = k_scissor[scissor][1];
					s.x1 = k_scissor[scissor][2];
					s.y1 = k_scissor[scissor][3];
					sceFontRenderCharGlyphImageHorizontal(n, k_codes[k], &s, m, r, (float)x + 0.25f, (float)y + 0.5f);
					broken += guards_broken(&s);
					for (int i = 0; i < W * H; i++) {
						int px = i % W, py = i / W, got = at(&s, px, py);
						if (px < (int)s.x0 || px >= (int)s.x1 || py < (int)s.y0 || py >= (int)s.y1) {
							broken += got != 0;
							continue;
						}
						int want = at(&whole, px - x + M, py - y + M);
						differs += got != want;
						drawn += got != 0;
						cut += got && (px == (int)s.x0 || py == (int)s.y0 || px == (int)s.x1 - 1 || py == (int)s.y1 - 1);
					}
				}
	}
	g_broken += broken;
	expect("a glyph cut by an edge is the whole one's part", differs, 0);
	expect("the edges were met", drawn > 100000 && cut > 5000, 1);
	/* far away, and larger than Ariel draws but out of sight: nothing, and no stop */
	s.x0 = s.y0 = 0;
	s.x1 = W;
	s.y1 = H;
	surface_clear(&s);
	static const float k_far[][2] = { { 1e30f, 20 }, { -1e30f, 20 }, { 20, 3.4e38f }, { 20, -3.4e38f }, { 4e9f, 4e9f }, { W, 20 } };
	int e = 0;
	for (unsigned i = 0; i < 6; i++)
		e |= sceFontRenderCharGlyphImageHorizontal(n, 'Q', &s, m, r, k_far[i][0], k_far[i][1]);
	sceFontSetupRenderScalePixel(n, 1e6f, 1e6f);
	e |= sceFontRenderCharGlyphImageHorizontal(n, 'Q', &s, m, r, 100, 20);
	sceFontSetupRenderScalePixel(n, 3e38f, 3e38f);
	e |= sceFontRenderCharGlyphImageHorizontal(n, 'Q', &s, m, r, 100, 20);
	sceFontSetupRenderScalePixel(n, 1e-30f, 1e-30f);
	e |= sceFontRenderCharGlyphImageHorizontal(n, 'Q', &s, m, r, 20, 20);
	for (int i = 0; i < W * H; i++)
		e |= at(&s, i % W, i / W) > 1;
	expect("a glyph out of sight, or of no size, draws nothing", e, 0);
	g_broken += guards_broken(&s);
	printf("[font] edges: %ld pixels drawn, %ld of them on an edge\n", drawn, cut);
	surface_free(&whole);
	surface_free(&s);
}

/* H's left edge at 31.75 / 64 of a pixel, its top at 32.25 / 64 from the row's top: both round to the middle. A point cut
 * down to 1/64 in place of rounded is 4 of 255 away, less than the comparison with stb_truetype can judge */
static void rounding(void)
{
	void *n = open_bound(0x180700c4);
	struct surface s = surface(100, 90);
	float m[8];
	uint8_t r[0x40];
	scale_both(n, 64, 64);
	sceFontGetRenderCharGlyphMetrics(n, 'H', m);
	sceFontRenderCharGlyphImageHorizontal(n, 'H', &s, m, r, 10 + 31.75f / 64 - m[2], 20 + 32.25f / 64 + m[3]);
	int left = at(&s, 10, 30), top = at(&s, 13, 20);
	printf("[font] an edge in the middle of a pixel: %d across, %d down, of 255\n", left, top);
	expect("an edge at a fraction of a pixel: the coverage against its place rounded to 1/64", abs(left - 128) > 1 || abs(top - 128) > 1, 0);
	surface_free(&s);
}

/* ---- glyphs that meet, and what a missing character leaves ---- */
static void meeting(void)
{
	void *n = open_bound(0x180700c4);
	struct surface a = surface(100, 90), b = surface(100, 90), both = surface(100, 90);
	float m[8];
	uint8_t r[0x40];
	long shared = 0, wrong = 0;
	scale_both(n, 64, 64);
	sceFontRenderCharGlyphImageHorizontal(n, 'H', &a, m, r, 10, 70);
	sceFontRenderCharGlyphImageHorizontal(n, 'H', &both, m, r, 10, 70);
	float x = 10 + m[2] + m[0] - m[2];      /* the next stem starts where this one ends, inside a pixel */
	sceFontRenderCharGlyphImageHorizontal(n, 'I', &b, m, r, x, 70);
	sceFontRenderCharGlyphImageHorizontal(n, 'I', &both, m, r, x, 70);
	for (int i = 0; i < 100 * 90; i++) {
		int p = at(&a, i % 100, i / 100), q = at(&b, i % 100, i / 100), sum = p + q > 255 ? 255 : p + q;
		shared += p && q;
		wrong += at(&both, i % 100, i / 100) != sum;
	}
	expect("two glyphs in one pixel add up", wrong || shared < 40, 0);

	surface_clear(&a);
	memset(m, GUARD, sizeof m);
	int e = sceFontRenderCharGlyphImageHorizontal(n, 0x4e00, &a, m, r, 10, 70);
	long touched = guards_broken(&a);
	for (int i = 0; i < 100 * 90; i++)
		touched += at(&a, i % 100, i / 100);
	for (unsigned i = 0; i < sizeof m; i++)
		touched += ((uint8_t *)m)[i] != GUARD;
	expect("a character outside the set: 0x80460042", e, (int)0x80460042);
	expect("a character outside the set leaves surface and metrics", touched, 0);
	expect("a space draws nothing and answers 0", sceFontRenderCharGlyphImageHorizontal(n, ' ', &a, m, r, 10, 70) || m[4] <= 0, 0);
	surface_free(&a);
	surface_free(&b);
	surface_free(&both);
}

/* ---- the glyph object ---- */
static void glyph_object(void)
{
	void *f = NULL, *g = NULL, *none = (void *)(uintptr_t)1;
	files_of(0x18082444);
	expect("OpenFontSet", sceFontOpenFontSet(g_lib, 0x18082444, 2, NULL, &f), 0);
	sceFontBindRenderer(f, g_renderer);
	scale_both(f, 64, 64);
	static const uint32_t k_codes[] = { 'g', 0x9b31, ' ' };
	long wrong = 0;
	for (unsigned i = 0; i < 3; i++) {
		int k, live = g_live;
		struct box want = glyph_box(&g_file[FONT_FILE_LATIN], 0);
		unsigned index = glyph_of(k_codes[i], &k);
		want = glyph_box(&g_file[k], index);
		sceFontGenerateCharGlyph(f, k_codes[i], k_param, &g);
		const struct font_glyph *o = g;
		FT_BBox b;
		FT_Outline_Get_CBox(&o->outline, &b);
		wrong += b.xMin != want.x0 || b.yMin != want.y0 || b.xMax != want.x1 || b.yMax != want.y1 || o->upem != g_file[k].upem || o->scale.w != 64;
		wrong += FT_Outline_Check((FT_Outline *)&o->outline) != 0;    /* its contours: rising, the last one ending at the last point */
		wrong += sceFontGlyphDefineAttribute(g, 0x11, 0) != 0 || g_live <= live;
		void *was = g;
		wrong += sceFontDeleteGlyph(NULL, &g) != 0 || g != was || g_live >= live + 1 + (i == 1 ? 8 : 0);
	}
	expect("the glyph object holds the character's outline", wrong, 0);
	expect("a character outside the set: no glyph", sceFontGenerateCharGlyph(f, 0x627, k_param, &none), (int)0x80460042);
	expect("its place is cleared, and the two calls after take it", none || sceFontGlyphDefineAttribute(none, 0x11, 0) || sceFontDeleteGlyph(NULL, &none), 0);
	sceFontGenerateCharGlyph(f, 'g', k_param, &g);
	sceFontUnbindRenderer(f);
	sceFontCloseFont(f);
	int live = g_live;
	expect("a glyph outlives its font", sceFontGlyphDefineAttribute(g, 0x11, 0) || sceFontDeleteGlyph(NULL, &g), 0);
	expect("a deleted glyph gives its one block back", live - g_live, 1);
}

/* ---- threads: own fonts over shared faces and own surfaces, while a set opens and closes ---- */
enum { THREADS = 8, LETTERS = 24, ROUNDS = 40, TW = 90, TH = 90 };
static struct worker { void *font; float w, h; uint8_t alone[LETTERS][TW * TH]; long wrong; } *g_worker;
static uint32_t letter(int i) { return i < 8 ? 'A' + (uint32_t)i : i < 16 ? 0x3041 + (uint32_t)i : 0x9b20 + (uint32_t)i; }
static void draw_letter(struct worker *w, struct surface *s, int i)
{
	float m[8];
	uint8_t r[0x40];
	sceFontRenderCharGlyphImageHorizontal(w->font, letter(i), s, m, r, 10.25f, 70.5f);
}
static void *work(void *p)
{
	struct worker *w = p;
	struct surface s = surface(TW, TH);
	for (int r = 0; r < ROUNDS; r++)
		for (int i = 0; i < LETTERS; i++) {
			surface_clear(&s);
			draw_letter(w, &s, i);
			for (int y = 0; y < TH; y++)
				w->wrong += memcmp(s.buffer + (size_t)y * s.stride, w->alone[i] + y * TW, TW) != 0;
			void *g = NULL;
			sceFontGenerateCharGlyph(w->font, letter(i), k_param, &g);
			sceFontDeleteGlyph(NULL, &g);
		}
	w->wrong += guards_broken(&s);
	surface_free(&s);
	return NULL;
}
static void *open_and_close(void *p)
{
	for (int r = 0; r < ROUNDS; r++) {
		void *f = NULL;
		sceFontOpenFontSet(g_lib, 0x18082444, 2, NULL, &f);
		sceFontCloseFont(f);
	}
	return p;
}
static void threads(int unused)
{
	pthread_t t[THREADS + 1];
	long wrong = 0;
	g_bad = 0;
	g_worker = calloc(THREADS, sizeof *g_worker);
	struct surface s = surface(TW, TH);
	for (int k = 0; k < THREADS; k++) {
		struct worker *w = &g_worker[k];
		w->font = open_bound(k & 1 ? 0x18082444 : 0x18080444);
		sceFontSetupRenderScalePixel(w->font, 16 + 7.3f * (float)k, 16 + 5 * (float)k);
		for (int i = 0; i < LETTERS; i++) {
			surface_clear(&s);
			draw_letter(w, &s, i);
			for (int y = 0; y < TH; y++)
				memcpy(w->alone[i] + y * TW, s.buffer + (size_t)y * s.stride, TW);
		}
	}
	for (int k = 0; k <= THREADS; k++)
		pthread_create(&t[k], NULL, k < THREADS ? work : open_and_close, &g_worker[k % THREADS]);
	for (int k = 0; k <= THREADS; k++)
		pthread_join(t[k], NULL);
	for (int k = 0; k < THREADS; k++)
		wrong += g_worker[k].wrong;
	printf("[font] %d threads, %d glyphs, %ld rows wrong\n", THREADS, THREADS * ROUNDS * LETTERS, wrong);
	if (wrong || g_bad) {
		fflush(stdout);
		_exit(1);
	}
}

/* Two threads add faint lines to the same pixels of one surface: none may be lost. The second font is one of the title's
 * over the same file, so the two share no face and only the surface is common */
static struct { struct surface s; void *font[2]; pthread_barrier_t start; int draws; } g_one;
static void *add_lines(void *font)
{
	float m[8];
	uint8_t r[0x40];
	for (int round = 0; round < 400; round++) {
		pthread_barrier_wait(&g_one.start);
		for (int i = 0; i < g_one.draws; i++)
			sceFontRenderCharGlyphImageHorizontal(font, '_', &g_one.s, m, r, 5, 20.5f);
		pthread_barrier_wait(&g_one.start);
	}
	return NULL;
}
static void one_surface(int unused)
{
	enum { W = 600, H = 40 };
	static uint8_t once[W * H];
	char why[256];
	size_t size;
	float m[8];
	uint8_t r[0x40];
	pthread_t t[2];
	long wrong = 0;
	int most = 0;
	g_bad = unused;
	const uint8_t *file = ariel_font_file(ariel_font_file_of(FONT_FILE_LATIN, 1, 0).file, &size, why, sizeof why);
	g_one.font[0] = open_bound(0x180700c4);
	expect("OpenFontMemory", sceFontOpenFontMemory(g_lib, file, (uint32_t)size, NULL, &g_one.font[1]), 0);
	expect("BindRenderer", sceFontBindRenderer(g_one.font[1], g_renderer), 0);
	g_one.s = surface(W, H);
	for (int k = 0; k < 2; k++) {
		scale_both(g_one.font[k], 1000, 0.3f);
		surface_clear(&g_one.s);
		sceFontRenderCharGlyphImageHorizontal(g_one.font[k], '_', &g_one.s, m, r, 5, 20.5f);
		for (int i = 0; i < W * H; i++) {
			wrong += k && once[i] != at(&g_one.s, i % W, i / W);
			once[i] = at(&g_one.s, i % W, i / W);
			most = once[i] > most ? once[i] : most;
		}
	}
	g_one.draws = most ? 255 / most / 2 : 0;
	wrong += g_one.draws < 2;
	pthread_barrier_init(&g_one.start, NULL, 3);
	for (int k = 0; k < 2; k++)
		pthread_create(&t[k], NULL, add_lines, g_one.font[k]);
	for (int round = 0; round < 400; round++) {
		surface_clear(&g_one.s);
		pthread_barrier_wait(&g_one.start);
		pthread_barrier_wait(&g_one.start);
		for (int i = 0; i < W * H; i++)
			wrong += at(&g_one.s, i % W, i / W) != once[i] * g_one.draws * 2;
	}
	for (int k = 0; k < 2; k++)
		pthread_join(t[k], NULL);
	wrong += guards_broken(&g_one.s);
	printf("[font] two threads on one surface: 400 rounds of 2 x %d lines of %d of 255, %ld pixels wrong\n", g_one.draws, most, wrong);
	fflush(stdout);
	_exit(wrong || g_bad);
}

/* ---- in a child: stops, allocations, damaged fonts ---- */
static int in_child(void (*fn)(int), int arg, const char *want)         /* 7: a stop that says `want` */
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct rlimit none = { 0, 0 };
		setrlimit(RLIMIT_CORE, &none);
		alarm(60);
		g_want_stop = want;
		fn(arg);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
/* title I's calls for one large character, on faces that have loaded no glyph; from allocation `i` on there is no memory */
static void *g_fresh;
static void starved(int i)
{
	struct surface s = surface(300, 300);
	float m[8];
	uint8_t r[0x40];
	void *g = NULL;
	g_taken = 0;
	g_fail_at = i;
	sceFontGenerateCharGlyph(g_fresh, 0x9b31, k_param, &g);
	sceFontGlyphDefineAttribute(g, 0x11, 0);
	sceFontRenderCharGlyphImageHorizontal(g_fresh, 0x9b31, &s, m, r, 10, 250);
	sceFontDeleteGlyph(NULL, &g);
	if (g_taken < 3)
		_exit(9);
}

static uint8_t *g_src;
static size_t g_src_size;
static uint32_t g_seed;
static uint32_t rnd(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; return g_seed ^= g_seed << 5; }
static void damaged(int seed)           /* bytes of the whole file changed, 0 to 60 of them: a few reach glyphs */
{
	struct surface s = surface(80, 80);
	float m[8];
	uint8_t r[0x40], *d = malloc(g_src_size);
	void *f = NULL;
	memcpy(d, g_src, g_src_size);
	g_seed = 0x9e3779b9u * (uint32_t)(seed + 1);
	for (unsigned n = seed ? 1 + rnd() % 60 : 0; n--;)
		d[1024 + rnd() % (g_src_size - 1024)] = (uint8_t)rnd();
	sceFontOpenFontMemory(g_lib, d, (uint32_t)g_src_size, NULL, &f);
	sceFontBindRenderer(f, g_renderer);
	scale_both(f, 48, 48);
	for (uint32_t c = 0x20; c < 0x3100; c++)
		sceFontRenderCharGlyphImageHorizontal(f, c, &s, m, r, 10.5f, 60);
	if (guards_broken(&s))
		_exit(9);
}

/* A font of the title's whose letter is one zigzag of 40 points, each 16000 units across and up from the last (upem 1000) */
enum { ZIGZAG = 40 };
static uint32_t g_zigzag;        /* its character */
static void *zigzag(void)
{
	size_t size;
	char why[256];
	const uint8_t *file = ariel_font_file(ariel_font_file_of(FONT_FILE_THAI, 1, 0).file, &size, why, sizeof why);
	uint8_t *d = malloc(size);
	void *f = NULL;
	memcpy(d, file, size);
	struct tables t = tables(d, 0);
	unsigned g = 0;                 /* the first letter with room for it */
	uint32_t from = 0, to = 0;
	uint32_t code = 0xe01;
	for (; code < 0xe2f; code++) {
		g = table_glyph(&t, code);
		from = t.long_loca ? u32(t.loca + 4 * g) : 2 * u16(t.loca + 2 * g);
		to = t.long_loca ? u32(t.loca + 4 * g + 4) : 2 * u16(t.loca + 2 * g + 2);
		if (to - from >= 16 + 4 * ZIGZAG)
			break;
	}
	uint8_t *p = d + (t.glyf - d) + from;
	memset(p, 0, to - from);
	p[1] = 1;                       /* one contour, its box (0, 0) to (16000, 16000) */
	p[6] = p[8] = 0x3e, p[7] = p[9] = 0x80;
	p[11] = ZIGZAG - 1;             /* its last point; no instructions */
	p[14] = 0x09;                   /* on the curve, both deltas of 16 bits, and again for */
	p[15] = ZIGZAG - 1;             /* so many points */
	for (int i = 1; i < ZIGZAG; i++) {
		int v = i & 1 ? 16000 : -16000;
		p[16 + 2 * i] = p[16 + 2 * ZIGZAG + 2 * i] = (uint8_t)(v >> 8);
		p[17 + 2 * i] = p[17 + 2 * ZIGZAG + 2 * i] = (uint8_t)v;
	}
	expect("the font with a zigzag opens", sceFontOpenFontMemory(g_lib, d, (uint32_t)size, NULL, &f), 0);
	sceFontBindRenderer(f, g_renderer);
	g_zigzag = code;
	return f;
}

static const struct { const char *name, *say; } k_stops[] = {
	{ "a surface with no object stops", "RenderSurfaceInit: no surface" }, { "a surface with no buffer stops", "no buffer" },
	{ "a pixel of 4 bytes stops", "a pixel of 4 bytes" }, { "a stride under the width stops", "a stride of 7 bytes for a width of 8" },
	{ "a surface past the end of memory stops", "past the end of memory" }, { "drawing on nothing stops", "Horizontal: no surface" },
	{ "a surface never set up stops", "Horizontal: a surface with no buffer" }, { "a position that is not a number stops", "a position that is not" },
	{ "an infinite position stops", "a position that is not" }, { "drawing with no place for the metrics stops", "no place for the metrics" },
	{ "drawing with no place for the result stops", "no place for the metrics or the result" }, { "drawing with no renderer stops", "no renderer bound" },
	{ "drawing before a scale stops", "no scale set" }, { "drawing what is not a font stops", "not an open font" },
	{ "a glyph parameter other than title I's stops", "a parameter other" }, { "no glyph parameter stops", "a parameter other" },
	{ "a glyph with no place stops", "no place for the glyph" }, { "another attribute stops, with its value", "attribute 0x12 with the value 0" },
	{ "another value of the attribute stops", "attribute 0x11 with the value 0x3" }, { "an attribute of what is not a glyph stops", "not a glyph" },
	{ "deleting a glyph twice stops", "DeleteGlyph: not a glyph" }, { "deleting what is not a glyph stops", "DeleteGlyph: not a glyph" },
	{ "deleting with a first argument stops", "a first argument" }, { "deleting no place stops", "no place of a glyph" },
	{ "a glyph in sight and larger than Ariel draws stops", "more than Ariel draws" }, { "an outline too long to draw stops", "an outline of" },
};
#define NSTOPS (sizeof k_stops / sizeof k_stops[0])
static void stop_case(int i)
{
	float m[8];
	uint8_t r[0x40], other[0x20];
	void *g = NULL;
	struct surface s = surface(80, 80), blank = { 0 };
	if (i == 11 || i == 12) {
		void *f = NULL;
		sceFontOpenFontSet(g_lib, 0x18070044, 2, NULL, &f);
		if (i == 12)
			sceFontBindRenderer(f, g_renderer);
		sceFontRenderCharGlyphImageHorizontal(f, 'A', &s, m, r, 10, 60);
		return;
	}
	void *n = g_fresh;
	memcpy(other, k_param, sizeof other);
	other[0x1f] = 1;
	if (i >= 18)
		sceFontGenerateCharGlyph(n, 'A', k_param, &g);
	g_keep = 1;             /* a freed block stays readable: the twice deleted glyph */
	switch (i) {
	case 0: sceFontRenderSurfaceInit(NULL, r, 8, 1, 8, 8); break;
	case 1: sceFontRenderSurfaceInit(&blank, NULL, 8, 1, 8, 8); break;
	case 2: sceFontRenderSurfaceInit(&blank, r, 32, 4, 8, 8); break;
	case 3: sceFontRenderSurfaceInit(&blank, r, 7, 1, 8, 8); break;
	case 4: sceFontRenderSurfaceInit(&blank, (void *)(UINTPTR_MAX - 0xffff), 0xffffffffu, 1, 8, 0xffffffffu); break;
	case 5: sceFontRenderCharGlyphImageHorizontal(n, 'A', NULL, m, r, 10, 60); break;
	case 6: sceFontRenderCharGlyphImageHorizontal(n, 'A', &blank, m, r, 10, 60); break;
	case 7: sceFontRenderCharGlyphImageHorizontal(n, 'A', &s, m, r, nanf(""), 60); break;
	case 8: sceFontRenderCharGlyphImageHorizontal(n, 'A', &s, m, r, 10, INFINITY); break;
	case 9: sceFontRenderCharGlyphImageHorizontal(n, 'A', &s, NULL, r, 10, 60); break;
	case 10: sceFontRenderCharGlyphImageHorizontal(n, 'A', &s, m, NULL, 10, 60); break;
	case 13: sceFontRenderCharGlyphImageHorizontal(g_renderer, 'A', &s, m, r, 10, 60); break;
	case 14: sceFontGenerateCharGlyph(n, 'A', other, &g); break;
	case 15: sceFontGenerateCharGlyph(n, 'A', NULL, &g); break;
	case 16: sceFontGenerateCharGlyph(n, 'A', k_param, NULL); break;
	case 17: sceFontGlyphDefineAttribute(NULL, 0x12, 0); break;
	case 18: sceFontGlyphDefineAttribute(g, 0x11, 3); break;
	case 19: sceFontGlyphDefineAttribute(n, 0x11, 0); break;
	case 20: sceFontDeleteGlyph(NULL, &g); sceFontDeleteGlyph(NULL, &g); break;
	case 21: sceFontDeleteGlyph(NULL, &n); break;
	case 22: sceFontDeleteGlyph(g_desc, &g); break;
	case 23: sceFontDeleteGlyph(NULL, NULL); break;
	case 24: sceFontSetupRenderScalePixel(n, 1e6f, 1e6f); sceFontRenderCharGlyphImageHorizontal(n, 'A', &s, m, r, -1e5f, 60); break;
	case 25: n = zigzag(); scale_both(n, 2000, 2000); sceFontRenderCharGlyphImageHorizontal(n, g_zigzag, &s, m, r, -1e4f, 60); break;
	}
}

static double us_now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}
static void cost(void *n)
{
	static const struct { const char *what; uint32_t first; int count; } k[] = { { "Latin", 'A', 26 }, { "ideograph", 0x4e00, 200 } };
	struct surface s = surface(200, 200);
	float m[8];
	uint8_t r[0x40];
	for (int i = 0; i < 2; i++)
		for (float size = 16; size <= 128; size *= 2) {
			scale_both(n, size, size);
			double best[2] = { 1e9, 1e9 };
			for (int pass = 0; pass < 5; pass++) {
				double t = us_now();
				for (int c = 0; c < k[i].count; c++)
					sceFontRenderCharGlyphImageHorizontal(n, k[i].first + (uint32_t)c, &s, m, r, 20.3f, 150);
				best[0] = fmin(best[0], (us_now() - t) / k[i].count);
				t = us_now();
				for (int c = 0; c < k[i].count; c++) {
					void *g = NULL;
					sceFontGenerateCharGlyph(n, k[i].first + (uint32_t)c, k_param, &g);
					sceFontGlyphDefineAttribute(g, 0x11, 0);
					sceFontDeleteGlyph(NULL, &g);
				}
				best[1] = fmin(best[1], (us_now() - t) / k[i].count);
			}
			printf("[font] cost of one %s glyph at %.0f pixels: %.1f us drawn, %.1f us for its object\n", k[i].what, (double)size, best[0], best[1]);
		}
	surface_free(&s);
	/* the most work a call may do, on a surface of 3840 x 2160 */
	struct surface big = surface(3840, 2160);
	sceFontSetupRenderScalePixel(n, 2100, 2100);
	double t = us_now();
	sceFontRenderCharGlyphImageHorizontal(n, 0x9f98, &big, m, r, 100, 1900);
	t = us_now() - t;
	sceFontSetupRenderScalePixel(n, 16000, 16000);
	double u = us_now();
	sceFontRenderCharGlyphImageHorizontal(n, 0x9f98, &big, m, r, -6000, 7000);
	u = us_now() - u;
	/* 1,048,000 of the 1,048,576 pixels of outline allowed */
	void *z = zigzag();
	scale_both(z, 1048e3f / (ZIGZAG - 1) / 32, 1048e3f / (ZIGZAG - 1) / 32);
	double v = us_now();
	sceFontRenderCharGlyphImageHorizontal(z, g_zigzag, &big, m, r, -9000, 9000);
	v = us_now() - v;
	long drawn = 0;
	for (uint32_t y = 0; y < big.h; y++)
		drawn += at(&big, (int)big.w / 2, (int)y) != 0;
	expect("the longest outline allowed is drawn", drawn > 0, 1);
	printf("[font] cost of the densest ideograph on 3840 x 2160: %.1f ms at 2100 pixels, %.1f ms at 16000; of the longest outline allowed: %.1f ms\n",
	       t / 1e3, u / 1e3, v / 1e3);
	g_broken += guards_broken(&big);
	surface_free(&big);
}

/* One line as title I draws its first text (0x182acf0): the surface as wide as the last pen + left + width + 1, moved right by a
 * negative first left, as high as the baseline and the lowest glyph; cleared, then each glyph at the pen and the baseline */
static int picture(const char *path)
{
	static const char text[] = "Ariel draws text: Quartz glyphs, 0123456789";
	void *n = open_bound(0x180700c4), *g = NULL;
	float l[4], m[8], pen = 0, low = 0, width = 0, start = 0;
	uint8_t r[0x40];
	scale_both(n, 64, 64);
	sceFontGetHorizontalLayout(n, l);
	for (const char *c = text; *c; c++) {
		sceFontGetRenderCharGlyphMetrics(n, (uint8_t)*c, m);
		if (c == text && m[2] < 0)
			pen = start = -m[2];
		width = pen + m[2] + m[0] + 1;
		low = fmaxf(low, m[1] - m[3]);
		pen += m[4];
	}
	uint32_t w = (uint32_t)ceilf(width), h = (uint32_t)ceilf(l[0] + low);
	struct surface s;
	uint8_t *p = calloc(w, h);
	sceFontRenderSurfaceInit(&s, p, w, 1, w, h);
	pen = start;
	for (const char *c = text; *c; c++) {
		sceFontGenerateCharGlyph(n, (uint8_t)*c, k_param, &g);
		sceFontGlyphDefineAttribute(g, 0x11, 0);
		sceFontRenderCharGlyphImageHorizontal(n, (uint8_t)*c, &s, m, r, pen, l[0]);
		sceFontDeleteGlyph(NULL, &g);
		pen += m[4];
	}
	FILE *f = fopen(path, "wb");
	if (!f)
		return 1;
	fprintf(f, "P5\n%u %u\n255\n", w, h);
	fwrite(p, w, h, f);
	free(p);
	printf("[font] %s: %u x %u, one byte of coverage a pixel\n", path, w, h);
	return fclose(f) != 0;
}

int main(int argc, char **argv)
{
	if (!getenv("ARIEL_FONTS")) {
		printf("[bad] ARIEL_FONTS does not name the font files' folder\n");
		return 1;
	}
	sceFontMemoryInit(g_desc, NULL, 0, &g_table, NULL, NULL, NULL);
	sceFontCreateLibraryWithEdition(g_desc, sceFontSelectLibraryFt(0), EDITION, &g_lib);
	sceFontSupportSystemFonts(g_lib);
	sceFontSupportExternalFonts(g_lib, 16, 0x52);
	sceFontCreateRendererWithEdition(g_desc, sceFontSelectRendererFt(0), EDITION, &g_renderer);
	if (argc == 3 && !strcmp(argv[1], "picture"))
		return picture(argv[2]);

	/* the surface's fields, title I's call (0x187a6e0) */
	uint8_t pixels[96 * 40];
	struct surface s;
	memset(&s, GUARD, sizeof s);
	memset(pixels, GUARD, sizeof pixels);
	expect("RenderSurfaceInit", sceFontRenderSurfaceInit(&s, pixels, 96, 1, 90, 40), 0);
	expect("the surface's buffer at +0 and stride at +8", s.buffer == pixels && s.stride == 96, 1);
	expect("the surface's width at +0x10 and height at +0x14", s.w == 90 && s.h == 40, 1);
	long touched = 0;
	for (unsigned i = 0; i < sizeof s.rest; i++)
		touched += s.rest[i] != GUARD;
	for (unsigned i = 0; i < sizeof pixels; i++)
		touched += pixels[i] != GUARD;
	expect("the surface from +0x28 on and its pixels are untouched", touched, 0);

	/* first, on faces that have loaded no glyph */
	g_fresh = open_bound(0x18082444);
	scale_both(g_fresh, 200, 200);
	int failed = 0, end;
	while ((end = in_child(starved, failed, "the title's interface has no memory left")) == 7)
		failed++;
	expect("each allocation failing in turn stops by name", end, 0);
	printf("[font] %d allocations for a large character's object and drawing, each failed in turn\n", failed);

	against_stb();
	edges();
	rounding();
	meeting();
	glyph_object();
	expect("threads draw what each drew alone", in_child(threads, 0, NULL), 0);
	expect("two threads on one surface, w apart from h: two glyphs in one pixel add up", in_child(one_surface, 0, NULL), 0);
	for (unsigned i = 0; i < NSTOPS; i++)
		expect(k_stops[i].name, in_child(stop_case, (int)i, k_stops[i].say), 7);

	char why[256];
	int opened = 0, stopped = 0, other = 0;
	g_src = (uint8_t *)(uintptr_t)ariel_font_file(ariel_font_file_of(FONT_FILE_THAI, 1, 0).file, &g_src_size, why, sizeof why);
	for (int i = 0; i <= 200; i++) {
		int e = in_child(damaged, i, NULL);
		opened += e == 0;
		stopped += e == 7;
		g_broken += e == 9;
		other += e != 0 && e != 7 && e != 9;
	}
	printf("[font] a font damaged 200 times and drawn: %d to the end, %d to a stop by name, %d other\n", opened, stopped, other);
	expect("a damaged font crashes nothing", other, 0);
	scale_both(g_fresh, 64, 64);
	cost(g_fresh);
	expect("no byte outside the surface, its scissor and its object's fields", g_broken, 0);
	printf("[font] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
