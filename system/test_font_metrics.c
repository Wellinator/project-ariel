// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceFont's step 3 (libs/font_metrics.c) with the real FreeType and font
 * files, against research/libSceFont-spec.md. Every character of six sets is measured at five sizes and compared
 * with the font files' own tables, read by test_font_tables.h without FreeType; then the two scales, a character
 * outside the set, what must not be written, threads over shared faces, the stops and the cost. ARIEL_FONTS names
 * the files' folder. Run by `make -C system check`; built again with FONT_METRICS_MUTATION 1 to 6 as its controls.
 */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "libs/font.h"
#include "libs/process.h"
#include "test_font_tables.h"

int sceFontMemoryInit(void *, void *, uint32_t, const struct font_interface *, void *, void *, void *);
const void *sceFontSelectLibraryFt(int), *sceFontSelectRendererFt(int);
int sceFontCreateLibraryWithEdition(void *, const void *, uint64_t, void **), sceFontCreateRendererWithEdition(void *, const void *, uint64_t, void **);
int sceFontSupportSystemFonts(void *), sceFontSupportExternalFonts(void *, uint32_t, uint32_t);
int sceFontOpenFontSet(void *, uint32_t, uint32_t, const void *, void **), sceFontOpenFontMemory(void *, const void *, uint32_t, const uint32_t *, void **);
int sceFontOpenFontInstance(void *, const void *, void **), sceFontCloseFont(void *);
int sceFontBindRenderer(void *, void *), sceFontUnbindRenderer(void *);
int sceFontSetScalePixel(void *, float, float), sceFontSetEffectSlant(void *, float), sceFontSetEffectWeight(void *, float, float, uint32_t);
int sceFontSetupRenderScalePixel(void *, float, float), sceFontSetupRenderEffectSlant(void *, float);
int sceFontSetupRenderEffectWeight(void *, float, float, uint32_t);
int sceFontGetHorizontalLayout(void *, float *), sceFontGetVerticalLayout(void *, float *), sceFontGetRenderCharGlyphMetrics(void *, uint32_t, float *);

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

/* one check per field over every value compared: the first difference is shown */
enum { WIDTH, HEIGHT, LEFT, TOP, ADVANCE, BASELINE, LINE, FIELDS };
static const char *const k_field[FIELDS] = {
	"the glyph's width, in pixels", "the glyph's height, in pixels", "the left bearing, in pixels", "the top bearing, in pixels",
	"the advance, in pixels", "the baseline, in pixels", "the line's height, in pixels",
};
static struct { long n, wrong; uint32_t code; float got, want; } g_field[FIELDS];
static void field(int k, uint32_t code, float got, int units, float px, unsigned upem)
{
	float want = (float)((double)units * px / upem);
	g_field[k].n++;
	if (fabsf(got - want) <= fabsf(want) * 0x1p-23f)        /* one step of a float */
		return;
	if (!g_field[k].wrong++) {
		g_field[k].code = code;
		g_field[k].got = got;
		g_field[k].want = want;
	}
}

static _Atomic int g_allocations;
static int g_no_memory;
static void *ms_allocate(void *m, uint32_t size) { (void)m; g_allocations++; return g_no_memory ? NULL : malloc(size); }
static void ms_free(void *m, void *p) { (void)m; free(p); }
static void *ms_reallocate(void *m, void *p, uint32_t size) { (void)m; g_allocations++; return g_no_memory ? NULL : realloc(p, size); }
static void *ms_allocate_zeroed(void *m, uint32_t n, uint32_t size) { (void)m; g_allocations++; return g_no_memory ? NULL : calloc(n, size); }
static const struct font_interface g_table = { ms_allocate, ms_free, ms_reallocate, ms_allocate_zeroed };

#define EDITION 0x0700100000000000ull
static uint8_t g_desc[0x40];
static void *g_lib, *g_renderer;

static void *open_bound(uint32_t id)
{
	void *f = NULL, *n = NULL;
	expect("OpenFontSet", sceFontOpenFontSet(g_lib, id, 2, NULL, &f), 0);
	expect("OpenFontInstance", sceFontOpenFontInstance(f, NULL, &n), 0);
	expect("BindRenderer", sceFontBindRenderer(n, g_renderer), 0);
	return n;
}
static void scale_both(void *n, float w, float h)       /* title I's order, 0x187b8d0 */
{
	int e = sceFontSetScalePixel(n, w, h) | sceFontSetEffectSlant(n, 0) | sceFontSetEffectWeight(n, 1, 1, 0);
	e |= sceFontSetupRenderScalePixel(n, w, h) | sceFontSetupRenderEffectSlant(n, 0) | sceFontSetupRenderEffectWeight(n, 1, 1, 0);
	expect("title I's calls for a size", e, 0);
}

/* seven of title I's sets, a Thai one and a European JG2 one; `lead`: the file whose hhea gives the layout */
static const struct { uint32_t id; int lead; const char *name; } k_sets[] = {
	{ 0x180700c4, FONT_FILE_LATIN, "European, Arabic" }, { 0x18082444, FONT_FILE_CJK, "Japanese, Hangul" },
	{ 0x180cac44, FONT_FILE_CJK, "simplified Chinese" }, { 0x18070044, FONT_FILE_LATIN, "European" },
	{ 0x180804c7, FONT_FILE_CJK, "Japanese, Arabic, bold" }, { 0x18071054, FONT_FILE_LATIN, "European, Vietnamese, Thai" },
	{ 0x1a0835d7, FONT_FILE_CJK, "JG2, Asian, bold" }, { 0x1a0835d3, FONT_FILE_CJK, "JG2, Asian, light" },
	{ 0x1a070547, FONT_FILE_LATIN, "JG2, European, Japanese, bold" },
};
#define NSETS (sizeof k_sets / sizeof k_sets[0])
static const struct { float w, h; } k_sizes[] = { { 64, 64 }, { 16, 16 }, { 23.7f, 23.7f }, { 40.5f, 64 }, { 700, 700 } };

static void judge_set(int i)
{
	struct font_set set;
	struct tables t[FONT_SET_FILES];
	char why[256];
	size_t size;
	void *n = open_bound(k_sets[i].id);
	ariel_font_set(k_sets[i].id, &set);
	for (int k = 0; k < FONT_SET_FILES; k++) {
		struct font_file at = ariel_font_file_of(k, set.weight, set.chinese);
		if (at.file >= 0 && (k != FONT_FILE_CJK || set.scripts & FONT_HAN))
			t[k] = tables(ariel_font_file(at.file, &size, why, sizeof why), (unsigned)at.face);
	}
	long held = 0, above = 0, above_letters = 0, missing = 0;
	for (unsigned z = 0; z < sizeof k_sizes / sizeof k_sizes[0]; z++) {
		float w = k_sizes[z].w, h = k_sizes[z].h, l[4] = { -1, -1, -1, -1 };
		const struct tables *lead = &t[k_sets[i].lead];
		scale_both(n, w, h);
		expect("GetHorizontalLayout", sceFontGetHorizontalLayout(n, l), 0);
		field(BASELINE, 0, l[0], lead->ascent, h, lead->upem);
		field(LINE, 0, l[1], lead->ascent - lead->descent + lead->gap, h, lead->upem);
		if (l[2] != -1 || l[3] != -1)
			expect("the layout from +8 is untouched", 1, 0);
		for (uint32_t c = 0x20; c < 0x30000; c += z ? 7 : 1) {          /* every one at the first size */
			int k = ariel_font_set_file(set.scripts, c);
			unsigned g = k < 0 ? 0 : table_glyph(&t[k], c);
			if (!g && k == FONT_FILE_LATIN && set.scripts & FONT_SYMBOLS && c >= 0xa0 && c < 0x2c00)
				g = table_glyph(&t[k = FONT_FILE_CJK], c);
			float m[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
			int e = sceFontGetRenderCharGlyphMetrics(n, c, m);
			if (e != (g ? 0 : (int)0x80460042) || m[5] != -1 || m[6] != -1 || m[7] != -1 || (!g && m[0] != -1)) {
				missing++;
				continue;
			}
			if (!g)
				continue;
			struct box b = glyph_box(&t[k], g);
			field(WIDTH, c, m[0], b.x1 - b.x0, w, t[k].upem);
			field(HEIGHT, c, m[1], b.y1 - b.y0, h, t[k].upem);
			field(LEFT, c, m[2], table_left(&t[k], g, &b), w, t[k].upem);
			field(TOP, c, m[3], b.y1, h, t[k].upem);
			field(ADVANCE, c, m[4], table_advance(&t[k], g), w, t[k].upem);
			held += !z;
			above += !z && (double)b.y1 / t[k].upem > (double)lead->ascent / lead->upem;
			above_letters += !z && c < 0xfb50 && (double)b.y1 / t[k].upem > (double)lead->ascent / lead->upem;
		}
	}
	expect("held or 0x80460042, and nothing else written", missing, 0);
	printf("[font] set %#x (%s): %ld characters; %ld reach above the baseline's offset, %ld of them below U+FB50\n",
	       k_sets[i].id, k_sets[i].name, held, above, above_letters);
	sceFontUnbindRenderer(n);
	sceFontCloseFont(n);
}

static int in_child(void (*fn)(int), int arg, const char *want)         /* 7: a stop that says `want` */
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct rlimit none = { 0, 0 };
		setrlimit(RLIMIT_CORE, &none);
		alarm(10);
		g_want_stop = want;
		fn(arg);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static const struct { const char *name, *say; } k_stops[] = {
	{ "a scale of 0 stops", "a scale of 0 x 16" }, { "a scale that is not a number stops", "a scale of nan" },
	{ "an infinite scale stops", "a scale of 16 x inf" }, { "a negative drawing scale stops", "a scale of -1 x 16" },
	{ "a slant stops, with its value", "a slant of 0.25" }, { "a drawing slant stops", "a slant of 0.25" },
	{ "a weight stops, with its value", "a weight of 1.1 x 1.1, mode 0" }, { "a drawing weight stops", "a weight of 1.1 x 1.1, mode 0" },
	{ "another weight mode stops", "a weight of 1 x 1, mode 1" }, { "a layout before a scale stops", "no scale set" },
	{ "a vertical layout before a scale stops", "no scale set" }, { "metrics before a scale stop", "no scale set" },
	{ "a drawing scale with no renderer stops", "no renderer bound" }, { "metrics with no renderer stop", "no renderer bound" },
	{ "a layout with no place stops", "no place for the layout" }, { "metrics with no place stop", "no place for the metrics" },
	{ "scaling what is not a font stops", "not an open font" },
#define NO_MEMORY 17                    /* run first, on faces that have loaded no glyph */
	{ "no memory for a glyph stops, naming the call", "sceFontGetRenderCharGlyphMetrics: the title's interface has no memory left for FreeType" },
};
static void stop_case(int i)
{
	float m[8];
	void *n = open_bound(0x18070044);
	if (i == 12 || i == 13)
		sceFontUnbindRenderer(n);
	if (i >= 13)
		sceFontSetScalePixel(n, 16, 16);
	switch (i) {
	case 0: sceFontSetScalePixel(n, 0, 16); break;
	case 1: sceFontSetScalePixel(n, fabsf(nanf("")), 16); break;
	case 2: sceFontSetScalePixel(n, 16, INFINITY); break;
	case 3: sceFontSetupRenderScalePixel(n, -1, 16); break;
	case 4: sceFontSetEffectSlant(n, 0.25f); break;
	case 5: sceFontSetupRenderEffectSlant(n, 0.25f); break;
	case 6: sceFontSetEffectWeight(n, 1.1f, 1.1f, 0); break;
	case 7: sceFontSetupRenderEffectWeight(n, 1.1f, 1.1f, 0); break;
	case 8: sceFontSetEffectWeight(n, 1, 1, 1); break;
	case 9: sceFontGetHorizontalLayout(n, m); break;
	case 10: sceFontGetVerticalLayout(n, m); break;
	case 11: case 13: sceFontGetRenderCharGlyphMetrics(n, 'A', m); break;
	case 12: sceFontSetupRenderScalePixel(n, 16, 16); break;
	case 14: sceFontGetHorizontalLayout(n, NULL); break;
	case 15: sceFontGetRenderCharGlyphMetrics(n, 'A', NULL); break;
	case 16: sceFontSetScalePixel(g_renderer, 16, 16); break;
	case NO_MEMORY:
		g_no_memory = 1;
		sceFontGetRenderCharGlyphMetrics(n, 'A', m);
		break;
	}
}

static double us_now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}
static void cost(void *n, const char *what, uint32_t first, int count)
{
	float m[8];
	double t[3];
	int before = 0;
	for (int pass = 0; pass < 2; pass++) {
		t[pass] = us_now();
		before = g_allocations;
		for (int i = 0; i < count; i++)
			sceFontGetRenderCharGlyphMetrics(n, first + (uint32_t)i, m);
		t[pass] = (us_now() - t[pass]) / count;
	}
	printf("[font] cost of a character's metrics, %d of %s: %.2f us the first time, %.2f us again (%d blocks taken in the second pass)\n",
	       count, what, t[0], t[1], g_allocations - before);
}

/* Threads as title I may have them: each with its instance and size, two instances to a set, over sets that share their
 * faces, while one more opens and closes such a set. Each must get what it got alone. */
enum { THREADS = 8, LETTERS = 60, ROUNDS = 400 };
static struct worker { void *font; float w, h, layout[2], alone[LETTERS][5]; long wrong; } g_worker[THREADS];
static uint32_t letter(int i) { return i < 20 ? 'A' + (uint32_t)i : i < 40 ? 0x3041 + (uint32_t)i : 0x4e00 + (uint32_t)i; }
static void *work(void *p)
{
	struct worker *w = p;
	for (int r = 0; r < ROUNDS; r++) {
		float m[8], l[4];
		sceFontSetScalePixel(w->font, w->w, w->h);
		sceFontSetupRenderScalePixel(w->font, w->w, w->h);
		sceFontGetHorizontalLayout(w->font, l);
		w->wrong += memcmp(l, w->layout, sizeof w->layout) != 0;
		for (int i = 0; i < LETTERS; i++)
			w->wrong += sceFontGetRenderCharGlyphMetrics(w->font, letter(i), m) != 0 || memcmp(m, w->alone[i], sizeof w->alone[i]);
	}
	return NULL;
}
static void *open_and_close(void *p)
{
	for (int r = 0; r < ROUNDS; r++) {
		void *f = NULL, *n = NULL;
		sceFontOpenFontSet(g_lib, 0x18082444, 2, NULL, &f);
		sceFontOpenFontInstance(f, NULL, &n);
		sceFontCloseFont(n);
		sceFontCloseFont(f);
	}
	return p;
}
static void threads(void)
{
	pthread_t t[THREADS + 1];
	long wrong = 0;
	void *set = NULL;
	for (int k = 0; k < THREADS; k++) {
		struct worker *w = &g_worker[k];
		if (!(k & 1))                   /* with and without Hangul: the same two files */
			expect("OpenFontSet", sceFontOpenFontSet(g_lib, k & 2 ? 0x18082444 : 0x18080444, 2, NULL, &set), 0);
		expect("OpenFontInstance, two of one set", sceFontOpenFontInstance(set, NULL, &w->font), 0);
		expect("BindRenderer", sceFontBindRenderer(w->font, g_renderer), 0);
		w->w = 16 + 7.3f * (float)k;
		w->h = 16 + 5 * (float)k;
		sceFontSetScalePixel(w->font, w->w, w->h);
	}
	/* in turn, after every size is set: one kept in the face, or in the set two instances share, would show here */
	for (int i = 0; i < LETTERS; i++)
		for (int k = 0; k < THREADS; k++) {
			struct worker *w = &g_worker[k];
			float m[8], l[4];
			sceFontGetHorizontalLayout(w->font, l);
			memcpy(w->layout, l, sizeof w->layout);
			sceFontGetRenderCharGlyphMetrics(w->font, letter(i), m);
			memcpy(w->alone[i], m, sizeof w->alone[i]);
			wrong += fabsf(m[4] / w->w - g_worker[0].alone[i][4] / g_worker[0].w) > 1e-6f;
			wrong += fabsf(l[0] / w->h - g_worker[0].layout[0] / g_worker[0].h) > 1e-6f;
		}
	expect("each instance keeps its own size over a shared set and face", wrong, 0);
	wrong = 0;
	for (int k = 0; k <= THREADS; k++)
		pthread_create(&t[k], NULL, k < THREADS ? work : open_and_close, &g_worker[k % THREADS]);
	for (int k = 0; k <= THREADS; k++)
		pthread_join(t[k], NULL);
	for (int k = 0; k < THREADS; k++)
		wrong += g_worker[k].wrong;
	expect("threads over a shared face get what each got alone", wrong != 0, 0);
	printf("[font] %d threads, %d answers, %ld wrong\n", THREADS, THREADS * ROUNDS * (LETTERS + 1), wrong);
}

int main(void)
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

	expect(k_stops[NO_MEMORY].name, in_child(stop_case, NO_MEMORY, k_stops[NO_MEMORY].say), 7);

	/* the cost first, on faces nothing has touched */
	void *n = open_bound(0x18082444);
	scale_both(n, 64, 64);
	cost(n, "Latin", 0x21, 94);
	cost(n, "the kana", 0x3041, 86);
	cost(n, "the ideographs", 0x4e00, 1000);

	for (unsigned i = 0; i < NSETS; i++)
		judge_set((int)i);

	/* a font of the title's: its own file's layout */
	float l[4];
	size_t size;
	char why[256];
	const uint8_t *file = ariel_font_file(ariel_font_file_of(FONT_FILE_THAI, 1, 0).file, &size, why, sizeof why);
	struct tables t = tables(file, 0);
	void *own = NULL;
	expect("OpenFontMemory", sceFontOpenFontMemory(g_lib, file, (uint32_t)size, NULL, &own), 0);
	sceFontSetScalePixel(own, 100, 100);
	sceFontGetHorizontalLayout(own, l);
	field(BASELINE, 0, l[0], t.ascent, 100, t.upem);
	field(LINE, 0, l[1], t.ascent - t.descent + t.gap, 100, t.upem);
	for (int k = 0; k < FIELDS; k++) {
		expect(k_field[k], g_field[k].wrong, 0);
		if (g_field[k].wrong)
			printf("      first at U+%04X: %.6g, the file says %.6g\n", g_field[k].code, (double)g_field[k].got, (double)g_field[k].want);
	}
	printf("[font] %ld glyphs and %ld layouts compared with the files' tables\n", g_field[WIDTH].n, g_field[BASELINE].n);

	/* the font's scale and the drawing's: A is 639 units wide in advance (hmtx, read above for every glyph) */
	float a[8], b[8], v[4] = { -1, -1, -1, -1 };
	void *x = open_bound(0x18070044);
	sceFontSetScalePixel(x, 100, 100);
	sceFontGetRenderCharGlyphMetrics(x, 'A', a);
	sceFontGetHorizontalLayout(x, l);
	sceFontSetupRenderScalePixel(x, 50, 50);
	sceFontGetRenderCharGlyphMetrics(x, 'A', b);
	expect("the drawing's scale is the metrics', once set up", fabsf(b[4] * 2 - a[4]) < 1e-4f && b[4] > 0, 1);
	sceFontGetHorizontalLayout(x, b);
	expect("the layout keeps the font's scale", b[0] == l[0] && b[1] == l[1], 1);
	sceFontUnbindRenderer(x);
	sceFontBindRenderer(x, g_renderer);
	sceFontGetRenderCharGlyphMetrics(x, 'A', b);
	expect("a new binding starts from the font's scale", b[4] == a[4], 1);
	expect("GetVerticalLayout", sceFontGetVerticalLayout(x, v), 0);
	expect("the vertical layout is not written", v[0] == -1 && v[1] == -1 && v[2] == -1 && v[3] == -1, 1);

	threads();

	for (unsigned i = 0; i < NO_MEMORY; i++)
		expect(k_stops[i].name, in_child(stop_case, (int)i, k_stops[i].say), 7);
	printf("[font] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
