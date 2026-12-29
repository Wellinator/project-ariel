// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libSceFont's step 2 (libs/font_open.c, font_set.c, font_files.c)
 * with the real FreeType and font files, against research/libSceFont-spec.md. It plays title I's
 * opens: the start-up, the set of its first text, the five of its in-game text, an instance bound to a
 * renderer, and the closes in its order; then title G's (one renderer for several fonts). The mspace is
 * 8 MiB of accounted blocks with guard bytes. ARIEL_FONTS names the font files' folder.
 * Run by `make -C system check`; built again with FONT_OPEN_MUTATION 1 to 6 as its controls.
 */
#include <ft2build.h>
#include FT_FREETYPE_H
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "libs/font.h"
#include "libs/font_files.h"
#include "libs/process.h"

int sceFontMemoryInit(void *, void *, uint32_t, const struct font_interface *, void *, void *, void *);
const void *sceFontSelectLibraryFt(int), *sceFontSelectRendererFt(int);
int sceFontCreateLibraryWithEdition(void *, const void *, uint64_t, void **), sceFontCreateRendererWithEdition(void *, const void *, uint64_t, void **);
int sceFontSupportSystemFonts(void *), sceFontSupportExternalFonts(void *, uint32_t, uint32_t), sceFontAttachDeviceCacheBuffer(void *, void *, uint32_t);
int sceFontOpenFontSet(void *, uint32_t, uint32_t, const void *, void **), sceFontOpenFontMemory(void *, const void *, uint32_t, const uint32_t *, void **);
int sceFontOpenFontInstance(void *, const void *, void **), sceFontCloseFont(void *);
int sceFontBindRenderer(void *, void *), sceFontUnbindRenderer(void *), sceFontDestroyRenderer(void **);

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
static const char *g_want_stop; /* what the stop must say, or NULL */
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

/* the title's mspace: 8 MiB in all, each block with its size and guard bytes around it */
#define MSPACE 0x800000u
struct head { size_t size; uint8_t guard[56]; };
static size_t g_used, g_peak, g_room = MSPACE;
static int g_blocks, g_broken, g_mspace, g_wrong;
static int g_takes, g_fail;     /* the allocations so far, and the one that fails (0: none) */
static void *ms_allocate(void *m, uint32_t size)
{
	g_wrong += m != &g_mspace;
	if (++g_takes == g_fail || g_used + size + 2 * sizeof(struct head) > g_room)
		return NULL;
	struct head *h = malloc(size + 2 * sizeof *h);
	h->size = size;
	memset(h->guard, 0xa5, sizeof h->guard);
	memset(h + 1, 0xcd, size);
	memset((uint8_t *)(h + 1) + size, 0xa5, sizeof *h);
	g_used += size + 2 * sizeof *h;
	g_peak = g_used > g_peak ? g_used : g_peak;
	g_blocks++;
	return h + 1;
}
static void ms_free(void *m, void *p)
{
	g_wrong += m != &g_mspace;
	if (!p)
		return;
	struct head *h = (struct head *)p - 1;
	for (size_t i = 0; i < sizeof h->guard; i++)
		g_broken += h->guard[i] != 0xa5;
	for (size_t i = 0; i < sizeof *h; i++)
		g_broken += ((uint8_t *)p)[h->size + i] != 0xa5;
	g_used -= h->size + 2 * sizeof *h;
	g_blocks--;
	free(h);
}
static void *ms_reallocate(void *m, void *p, uint32_t size)
{
	void *q = ms_allocate(m, size);
	if (q && p) {
		size_t had = ((struct head *)p - 1)->size;
		memcpy(q, p, had < size ? had : size);
		ms_free(m, p);
	}
	return q;
}
static void *ms_allocate_zeroed(void *m, uint32_t n, uint32_t size)
{
	void *p = ms_allocate(m, n * size);
	return p ? memset(p, 0, n * size) : NULL;
}
static const struct font_interface g_table = { ms_allocate, ms_free, ms_reallocate, ms_allocate_zeroed };

#define EDITION 0x0700100000000000ull
static uint8_t g_desc[0x40];
static void *g_lib;
static void *library(uint32_t externals)
{
	void *lib = NULL;
	sceFontCreateLibraryWithEdition(g_desc, sceFontSelectLibraryFt(0), EDITION, &lib);
	sceFontSupportSystemFonts(lib);
	sceFontSupportExternalFonts(lib, externals, 0x52);
	return lib;
}
static void *renderer(void)
{
	void *r = NULL;
	expect("CreateRendererWithEdition", sceFontCreateRendererWithEdition(g_desc, sceFontSelectRendererFt(0), EDITION, &r), 0);
	return r;
}
static void *open_set(uint32_t id)
{
	void *f = NULL;
	expect("OpenFontSet", sceFontOpenFontSet(g_lib, id, 2, NULL, &f), 0);
	return f;
}
static unsigned glyph(void *f, uint32_t code, const char **family)
{
	FT_Face face = NULL;
	unsigned g = ariel_font_glyph("test", f, code, &face);
	*family = g ? face->family_name : "";
	return g;
}

/* one case in a child: 7 a stop that says `want`, 8 another stop, 0 no stop, -1 a crash or 10 s gone */
static int in_child(void (*fn)(int), int arg, const char *want)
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

/* sets title I opens (its data file can name more), then the other weights, Vietnamese and Thai: a character of each script inside and outside, by the script's own example */
static const struct { uint32_t code; const char *name; } k_chars[] = {
	{ 0x5f, "the low line" }, { 0x3a9, "the Greek letter omega" }, { 0x416, "the Cyrillic letter zhe" },
	{ 0x1ea5, "the Vietnamese letter a with circumflex and acute" }, { 0x627, "the Arabic letter alef" },
	{ 0x0e01, "the Thai letter ko kai" }, { 0x3042, "the Hiragana letter a" }, { 0xd55c, "the Hangul syllable han" },
	{ 0x76f4, "the ideograph 76f4" }, { 0x3105, "the Bopomofo letter b" }, { 0x2460, "the circled digit one" },
	{ 0xfffd, "the replacement character" }, { 0x5d0, "the Hebrew letter alef" },
};
#define NCHARS (sizeof k_chars / sizeof k_chars[0])
static const struct { uint32_t id; const char *holds, *cjk, *style; } k_sets[] = {
	/*               _  O  Zh vi ar th hi ha 76 bo 1  fffd heb */
	{ 0x180700c4, "111" "0" "1" "0" "0" "0" "0" "0" "0" "1" "0", "", "Regular" },
	{ 0x18082444, "111" "0" "0" "0" "1" "1" "1" "0" "1" "1" "0", "Noto Sans CJK JP", "Regular" },
	{ 0x180cac44, "111" "0" "0" "0" "1" "1" "1" "1" "1" "1" "0", "Noto Sans CJK SC", "Regular" },
	{ 0x18070044, "111" "0" "0" "0" "0" "0" "0" "0" "0" "1" "0", "", "Regular" },
	{ 0x180804c7, "111" "0" "1" "0" "1" "0" "1" "0" "1" "1" "0", "Noto Sans CJK JP", "Bold" },
	{ 0x1a0835d7, "111" "1" "1" "1" "1" "1" "1" "0" "1" "1" "0", "Noto Sans CJK JP", "Bold" },      /* JG2 */
	{ 0x180700c3, "111" "0" "1" "0" "0" "0" "0" "0" "0" "1" "0", "", "Light" },
	{ 0x180700c5, "111" "0" "1" "0" "0" "0" "0" "0" "0" "1" "0", "", "Medium" },
	{ 0x180700c7, "111" "0" "1" "0" "0" "0" "0" "0" "0" "1" "0", "", "Bold" },
	{ 0x18070054, "111" "1" "0" "0" "0" "0" "0" "0" "0" "1" "0", "", "Regular" },
	{ 0x18071053, "111" "1" "0" "1" "0" "0" "0" "0" "0" "1" "0", "", "Light" },
	{ 0x18071054, "111" "1" "0" "1" "0" "0" "0" "0" "0" "1" "0", "", "Regular" },
	{ 0x18071055, "111" "1" "0" "1" "0" "0" "0" "0" "0" "1" "0", "", "Medium" },
	{ 0x18071057, "111" "1" "0" "1" "0" "0" "0" "0" "0" "1" "0", "", "Bold" },
	{ 0x1a070547, "111" "0" "0" "0" "1" "0" "1" "0" "1" "1" "0", "Noto Sans CJK JP", "Bold" },
	{ 0x1a0835d3, "111" "1" "1" "1" "1" "1" "1" "0" "1" "1" "0", "Noto Sans CJK JP", "Light" },     /* JG2 */
	{ 0x180cb0d4, "111" "1" "1" "1" "0" "1" "1" "1" "1" "1" "0", "Noto Sans CJK SC", "Regular" },
};
#define NTITLE 6        /* title I's: the first text's, the in-game ones, a JG2 one */
#define NSETS (sizeof k_sets / sizeof k_sets[0])

static void judge_set(int i, void *f)
{
	for (unsigned c = 0; c < NCHARS; c++) {
		uint32_t code = k_chars[c].code;
		FT_Face face = NULL;
		char what[160];
		unsigned g = ariel_font_glyph("test", f, code, &face);
		snprintf(what, sizeof what, "set %#x holds %s", k_sets[i].id, k_chars[c].name);
		expect(what, !!g, k_sets[i].holds[c] == '1');
		if (g && code == 0x76f4) {
			snprintf(what, sizeof what, "set %#x takes its ideographs from %s", k_sets[i].id, k_sets[i].cjk);
			expect(what, strcmp(face->family_name, k_sets[i].cjk), 0);
		}
		if (g && (code == 0x5f || code == 0x627 || code == 0xe01 || code == 0x76f4)) {  /* one of each file */
			snprintf(what, sizeof what, "set %#x, the weight of %s", k_sets[i].id, k_chars[c].name);
			expect(what, strcmp(face->style_name, k_sets[i].style), 0);
		}
	}
}

static const struct { uint32_t id; const char *say; } k_no_set[] = {
	{ 0x18170044, "italic" }, { 0x18370044, "typewriter" }, { 0x180834d3, "weight no name has" }, { 0x180cb0d3, "weight no name has" },
	{ 0x1a070544, "unknown set" }, { 0x1a070447, "unknown set" }, { 0x1a0c8147, "unknown set" }, { 0x18070547, "unknown set" }, { 0x1a170547, "italic" }, { 0x18080443, "weight no name has" }, { 0x18078047, "weight no name has" },
	{ 0x18070046, "unknown weight" }, { 0x18071044, "unknown set" }, { 0x180900c4, "unknown set" }, { 0x18070004, "unknown set" }, { 0, "unknown set" },
};
#define NNO (sizeof k_no_set / sizeof k_no_set[0])

static uint8_t *g_ttf;          /* a font of the title's: Noto Sans Thai, small */
static size_t g_ttf_size;
static const uint32_t k_detail[8] = { 0xfd2, 0, 0, 0xffffffffu, 0, 0, 0, 0 };
static const struct { const char *name, *say; } k_stops[] = {
	{ "mode 3 stops", "a mode other than 2" }, { "an open detail for a set stops", "or an open detail" },
	{ "a set with no place stops", "no place for the font" }, { "a set without SupportSystemFonts stops", "without sceFontSupportSystemFonts" },
	{ "a font without SupportExternalFonts stops", "without sceFontSupportExternalFonts" }, { "a font with no data stops", "no font data" },
	{ "another open detail stops", "an open detail other than" }, { "an instance's second argument stops", "a second argument" },
	{ "an instance of an instance stops", "an instance of an instance" }, { "closing a set with an instance stops", "instances still open" },
	{ "closing a bound instance stops", "still bound to a renderer" }, { "closing what is not a font stops", "not an open font" },
	{ "destroying a bound renderer stops", "still bound to a font" }, { "binding twice stops", "already bound" },
	{ "unbinding twice stops", "a font not bound" }, { "SelectRendererFt(1) stops", "not 0" },
	{ "a renderer of another edition stops", "an edition other than" }, { "a renderer with the library's selector stops", "a selector not from" },
	{ "destroying no renderer stops", "not a renderer" }, { "binding to what is no renderer stops", "not a renderer" },
};
static void stop_case(int i)
{
	void *f = NULL, *n = NULL, *r = NULL, *bare = NULL;
	static uint32_t other[8] = { 0xfd2, 0, 1, 0xffffffffu, 0, 0, 0, 0 };
	if (i >= 7 && i < 15) {
		f = open_set(0x18070044);
		sceFontOpenFontInstance(f, NULL, &n);
		r = renderer();
		sceFontBindRenderer(n, r);
	}
	if (i == 3 || i == 4)
		sceFontCreateLibraryWithEdition(g_desc, sceFontSelectLibraryFt(0), EDITION, &bare);
	switch (i) {
	case 0: sceFontOpenFontSet(g_lib, 0x18070044, 3, NULL, &f); break;
	case 1: sceFontOpenFontSet(g_lib, 0x18070044, 2, k_detail, &f); break;
	case 2: sceFontOpenFontSet(g_lib, 0x18070044, 2, NULL, NULL); break;
	case 3: sceFontOpenFontSet(bare, 0x18070044, 2, NULL, &f); break;
	case 4: sceFontOpenFontMemory(bare, g_ttf, (uint32_t)g_ttf_size, k_detail, &f); break;
	case 5: sceFontOpenFontMemory(g_lib, g_ttf, 0, k_detail, &f); break;
	case 6: sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, other, &f); break;
	case 7: sceFontOpenFontInstance(f, k_detail, &r); break;
	case 8: sceFontOpenFontInstance(n, NULL, &r); break;
	case 9: sceFontCloseFont(f); break;
	case 10: sceFontCloseFont(n); break;
	case 11: sceFontCloseFont(r); break;
	case 12: sceFontDestroyRenderer(&r); break;
	case 13: sceFontBindRenderer(n, r); break;
	case 14: sceFontUnbindRenderer(n); sceFontUnbindRenderer(n); break;
	case 15: sceFontSelectRendererFt(1); break;
	case 16: sceFontCreateRendererWithEdition(g_desc, sceFontSelectRendererFt(0), EDITION + 1, &r); break;
	case 17: sceFontCreateRendererWithEdition(g_desc, sceFontSelectLibraryFt(0), EDITION, &r); break;
	case 18: sceFontDestroyRenderer(&r); break;
	case 19: f = open_set(0x18070044); sceFontBindRenderer(f, f); break;
	}
}
#define NSTOPS (sizeof k_stops / sizeof k_stops[0])
static void no_set(int i) { open_set(k_no_set[i].id); }
/* the 32 JG2 names, light and bold: no other id of that family opens */
static void jg2_ids(void)
{
	static const uint32_t k_low[] = { 0x547, 0x5c7, 0x2547, 0x25c7, 0x557, 0x1557, 0x3557, 0x35d7 };
	unsigned names = 0, others = 0;
	for (uint32_t id = 0x1a000000; id < 0x1b000000; id++) {
		struct font_set set;
		int named = 0;
		if (ariel_font_set(id, &set))
			continue;
		for (unsigned i = 0; i < 8; i++)
			named |= (id | 4) == (0x1a070000 | k_low[i]) || (id | 4) == (0x1a080000 | k_low[i]);
		names += named != 0;
		others += !named;
	}
	expect("the JG2 sets with a name", names, 32);
	expect("JG2 ids no name has", others, 0);
}
/* what the log says of the JG2 design: once for each of its sets, nothing of a standard one */
static void jg2_said(int unused)
{
	static char text[1 << 16];
	FILE *t = tmpfile();
	(void)unused;
	fflush(stdout);
	dup2(fileno(t), 1);
	open_set(0x18080447);
	open_set(0x1a0835d7);
	open_set(0x1a0835d7);
	open_set(0x1a070547);
	fflush(stdout);
	size_t n = pread(fileno(t), text, sizeof text - 1, 0) > 0 ? strlen(text) : 0;
	int said = 0;
	for (const char *p = text; n && (p = strstr(p, "is a JG2 set")); p++)
		said++;
	_exit(said == 2 && strstr(text, "set 0x1a0835d7 is a JG2 set") && strstr(text, "set 0x1a070547 is a JG2 set") ? 0 : 9);
}
/* title I's start-up: every set its settings file names, kept open, then the in-game ones; the files unread by this process */
static double ms_now(void);
static void start_up(int unused)
{
	static const uint32_t k_named[] = { 0x1a0835d3, 0x1a0835d7, 0x180cb0d4, 0x180700c3, 0x180700c4, 0x180700c5, 0x180700c7 };
	(void)unused;
	int bad = g_bad;
	double t = ms_now();
	for (unsigned i = 0; i < 7; i++)
		open_set(k_named[i]);
	double cold = ms_now() - t;
	size_t used = g_used;
	for (unsigned i = 0; i < NTITLE; i++)
		open_set(k_sets[i].id);
	printf("[font] the settings file's seven sets: %.1f ms the first time, %zu bytes of the mspace; %zu with the in-game ones, %zu at the most\n", cold, used, g_used, g_peak);
	if (g_bad != bad)
		_exit(9);
}
static void open_regular(int arg) { (void)arg; open_set(0x18070044); }
/* the engine made by a set, so that the first font of the title's can be measured too: 1 when its close leaks */
static void first_external(int unused)
{
	void *f = NULL;
	(void)unused;
	sceFontCloseFont(open_set(0x18070044));
	size_t used = g_used;
	int blocks = g_blocks;
	sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, k_detail, &f);
	sceFontCloseFont(f);
	_exit(g_used != used || g_blocks != blocks);
}
static void open_many(int n)
{
	for (void *f; n-- > 0;)
		sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, k_detail, &f);
}
/* the start-up and one open of each kind with allocation n failing: a stop, 9 when it was swallowed,
 * 0 when there are fewer than n */
static void allocation_fails(int n)
{
	void *f = NULL, *i = NULL;
	g_takes = 0;
	g_fail = n;
	g_lib = library(16);
	for (int k = 0; k < NTITLE; k++)
		open_set(k_sets[k].id);
	sceFontOpenFontInstance(open_set(0x18071054), NULL, &i);
	sceFontBindRenderer(i, renderer());
	sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, k_detail, &f);
	_exit(g_takes < n ? 0 : 9);
}

static uint8_t *load(const char *dir, const char *name, size_t *size)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) {
		printf("[bad] %s is not there (make -C system fonts)\n", path);
		exit(1);
	}
	fseek(f, 0, SEEK_END);
	*size = (size_t)ftell(f);
	rewind(f);
	uint8_t *p = malloc(*size);
	if (fread(p, 1, *size, f) != *size)
		exit(1);
	fclose(f);
	return p;
}

/* A font of the title's, damaged (seed 0: whole): the data ends where a page that cannot be read
 * starts. It opens or stops by name; every glyph FreeType finds is loaded and drawn, as step 4 will. */
static const uint8_t *g_src;
static size_t g_src_size;
static uint32_t g_seed;
static uint32_t rnd(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; return g_seed ^= g_seed << 5; }
static void damaged(int seed)
{
	g_seed = 0x9e3779b9u * (uint32_t)(seed + 1);
	size_t size = seed % 4 == 1 ? 1 + rnd() % g_src_size : g_src_size;
	size_t room = (size + 4095) & ~(size_t)4095;
	uint8_t *p = mmap(NULL, room + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	mprotect(p + room, 4096, PROT_NONE);
	uint8_t *d = memcpy(p + room - size, g_src, size);
	if (seed) {             /* a few bytes in the first 1 KiB (the tables' list), and many anywhere */
		for (unsigned n = rnd() % 4; n--;)
			d[rnd() % (size < 1024 ? size : 1024)] = (uint8_t)rnd();
		for (unsigned n = rnd() % 200; n--;)
			d[rnd() % size] = (uint8_t)rnd();
	}
	void *f = NULL;
	sceFontOpenFontMemory(g_lib, d, (uint32_t)size, k_detail, &f);
	FT_Face face = NULL;
	unsigned drawn = 0;
	for (uint32_t c = 0x20; c < 0x3100; c++) {
		unsigned g = ariel_font_glyph("test", f, c, &face);
		if (g && !FT_Set_Pixel_Sizes(face, 0, 32) && !FT_Load_Glyph(face, g, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP))
			drawn += !FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL);
	}
	sceFontCloseFont(f);
	if (!seed && drawn < 50)
		_exit(9);
}

/* the folder with a copy of the files whose one named file is changed (how: 1 a byte, 2 cut, 0 absent) */
static void damaged_system_file(int how)
{
	char dir[] = "/tmp/ariel-fontsXXXXXX", path[600];
	size_t size;
	uint8_t *p = load(getenv("ARIEL_FONTS"), "NotoSans-Regular.ttf", &size);
	if (!mkdtemp(dir))
		_exit(9);
	p[size / 2] ^= 1;
	snprintf(path, sizeof path, "%s/NotoSans-Regular.ttf", dir);
	if (how) {
		FILE *f = fopen(path, "wb");
		if (!f || fwrite(p, 1, how == 1 ? size : size - 1, f) != (how == 1 ? size : size - 1) || fclose(f))
			_exit(9);
	}
	setenv("ARIEL_FONTS", dir, 1);
	pid_t child = fork();           /* so that the copy is removed after the stop */
	if (!child) {
		open_regular(0);
		_exit(0);
	}
	int st;
	waitpid(child, &st, 0);
	unlink(path);
	rmdir(dir);
	_exit(WIFEXITED(st) ? WEXITSTATUS(st) : 9);
}

/* boot-fonts at work (usr/lib/arielos/boot-fonts): its lock held for 300 ms, then a CJK file put where it goes when the
 * boot partition cannot take it. The font asked for meanwhile is waited for and opened. how 0: nobody works and no file */
static void boot_fonts_at_work(int how)
{
	const char *ttc = FONT_RUN_DIR "/fonts/NotoSansCJK-Regular-b76b0433.ttc";
	char from[600], why[1024] = "";
	snprintf(from, sizeof from, "%s/NotoSansCJK-Regular.ttc", getenv("ARIEL_FONTS"));
	unsetenv("ARIEL_FONTS");
	mkdir(FONT_RUN_DIR, 0755);
	mkdir(FONT_RUN_DIR "/fonts", 0755);
	unlink(ttc);
	const int lock = open(FONT_RUN_DIR "/fonts.lock", O_RDWR | O_CREAT, 0644);
	if (lock < 0 || (how && flock(lock, LOCK_EX)))
		_exit(9);
	pid_t child = how ? fork() : -1;
	if (!child) {
		usleep(300000);
		_exit(link(from, ttc) != 0);    /* its end lets the lock go */
	}
	close(lock);
	size_t size;
	const bool got = ariel_font_file(ariel_font_file_of(FONT_FILE_CJK, 1, 0).file, &size, why, sizeof why) != NULL;
	unlink(ttc);
	int st = 0;
	if (how && (waitpid(child, &st, 0) != child || st))
		_exit(9);
	unlink(ttc);
	_exit(how ? !got : got || !strstr(why, "NotoSansCJK-Regular-b76b0433.ttc on the boot partition"));
}

static double ms_now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

int main(void)
{
	const char *dir = getenv("ARIEL_FONTS");
	if (!dir) {
		printf("[bad] ARIEL_FONTS does not name the font files' folder\n");
		return 1;
	}
	g_ttf = load(dir, "NotoSansThai-Regular.ttf", &g_ttf_size);

	sceFontMemoryInit(g_desc, NULL, MSPACE, &g_table, &g_mspace, NULL, NULL);
	g_lib = library(16);
	sceFontAttachDeviceCacheBuffer(g_lib, NULL, 0x100000);

	/* a missing or damaged file, before this process maps any: named */
	expect("a missing system font stops, naming it", in_child(damaged_system_file, 0, "NotoSans-Regular.ttf cannot be opened"), 7);
	expect("a system font with one byte changed stops, naming it", in_child(damaged_system_file, 1, "NotoSans-Regular.ttf is damaged"), 7);
	expect("a system font cut short stops, naming it", in_child(damaged_system_file, 2, "NotoSans-Regular.ttf is damaged"), 7);

	expect("a CJK font that is nowhere stops, naming the boot partition", in_child(boot_fonts_at_work, 0, NULL), 0);
	expect("a CJK font asked for while the system writes its fonts is waited for", in_child(boot_fonts_at_work, 1, NULL), 0);

	expect("the settings file's seven sets and the in-game ones fit the mspace", in_child(start_up, 0, NULL), 0);
	jg2_ids();
	expect("the log names each JG2 set once", in_child(jg2_said, 0, NULL), 0);
	expect("the first font of the title's gives everything back", in_child(first_external, 0, NULL), 0);
	/* the engine is made at the first open and stays with the library: a font of the title's makes it,
	 * so that every byte the sets take can be asked back */
	void *x = NULL, *y = NULL;
	expect("OpenFontMemory, the first open", sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, k_detail, &x), 0);
	expect("CloseFont, the title's font", sceFontCloseFont(x), 0);
	size_t empty = g_used;
	int blocks = g_blocks;

	/* title I: the first text (0x187b0e0, 0x187b620), then the in-game sets, the Japanese one twice */
	void *f[NTITLE], *twice;
	double t = ms_now();
	f[0] = open_set(k_sets[0].id);
	void *r = renderer(), *n = NULL;
	expect("OpenFontInstance", sceFontOpenFontInstance(f[0], NULL, &n), 0);
	expect("BindRenderer", sceFontBindRenderer(n, r), 0);
	const char *a, *b;
	expect("an instance holds its set's characters", glyph(n, 'A', &a) && glyph(n, 'A', &a) == glyph(f[0], 'A', &b) && a == b, 1);
	expect("and no others", glyph(n, 0x3042, &a), 0);
	size_t first = g_used;
	f[1] = open_set(k_sets[1].id);
	size_t before = g_used;
	printf("[font] a CJK face: %zu bytes of the mspace\n", before - first);
	twice = open_set(k_sets[1].id);
	expect("the same set again costs one small block", g_used - before < 512, 1);
	for (unsigned i = 2; i < NTITLE; i++)
		f[i] = open_set(k_sets[i].id);
	printf("[font] title I's seven opens: %.1f ms, %zu bytes of its mspace (8 MiB), %zu at the most\n", ms_now() - t, g_used, g_peak);
	for (unsigned i = 0; i < NTITLE; i++)
		judge_set((int)i, f[i]);

	/* 0x187b5a0: unbind, close the instance, destroy the renderer; then the sets */
	expect("UnbindRenderer", sceFontUnbindRenderer(n), 0);
	expect("CloseFont, the instance", sceFontCloseFont(n), 0);
	void *was = r;
	expect("DestroyRenderer", sceFontDestroyRenderer(&r), 0);
	expect("DestroyRenderer does not write the place", r == was, 1);
	expect("CloseFont, a set opened twice", sceFontCloseFont(twice), 0);
	expect("the other one still works", glyph(f[1], 0x76f4, &a) != 0, 1);
	for (unsigned i = 0; i < NTITLE; i++)
		expect("CloseFont", sceFontCloseFont(f[i]), 0);
	g_room = 4 * MSPACE;            /* the title's own opens fitted; a leak from here on is its check's to see, not a stop for no memory */
	for (unsigned i = NTITLE; i < NSETS; i++) {
		void *s = open_set(k_sets[i].id);
		judge_set((int)i, s);
		expect("CloseFont", sceFontCloseFont(s), 0);
	}
	expect("the closed sets are freed, their faces too", g_used == empty && g_blocks == blocks, 1);
	empty = g_used;
	blocks = g_blocks;

	/* a font of the title's: title I's detail and title G's none; one renderer for several fonts (title G) */
	expect("OpenFontMemory", sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, k_detail, &x), 0);
	expect("OpenFontMemory with no detail", sceFontOpenFontMemory(g_lib, g_ttf, (uint32_t)g_ttf_size, NULL, &y), 0);
	expect("the title's font holds what its file does", glyph(x, 0x0e01, &a) && glyph(x, 'A', &a) == 0, 1);
	r = renderer();
	expect("one renderer, the first font", sceFontBindRenderer(x, r), 0);
	expect("one renderer, the second font", sceFontBindRenderer(y, r), 0);
	sceFontUnbindRenderer(x);
	sceFontCloseFont(x);
	sceFontUnbindRenderer(y);
	sceFontCloseFont(y);
	expect("then the renderer goes", sceFontDestroyRenderer(&r), 0);
	expect("everything closed is freed", g_used == empty && g_blocks == blocks, 1);

	for (unsigned i = 0; i < NNO; i++) {
		char what[80];
		snprintf(what, sizeof what, "set %#x stops: %s", k_no_set[i].id, k_no_set[i].say);
		expect(what, in_child(no_set, (int)i, k_no_set[i].say), 7);
	}
	for (unsigned i = 0; i < NSTOPS; i++)
		expect(k_stops[i].name, in_child(stop_case, (int)i, k_stops[i].say), 7);
	int nth = 1, swallowed = 0;     /* the files are checked and mapped by now, so each round is short */
	for (int s; nth < 5000 && (s = in_child(allocation_fails, nth, "no memory left")) != 0; nth++)
		if (s != 7) {
			printf("[font] allocation %d fails: %d\n", nth, s);
			swallowed++;
		}
	printf("[font] each of %d allocations failed in turn: %d without the stop\n", nth - 1, swallowed);
	expect("every failed allocation stops by name", nth > 100 && nth < 5000 && !swallowed, 1);
	expect("16 external fonts open", in_child(open_many, 16, NULL), 0);
	expect("a 17th external font stops", in_child(open_many, 17, "more fonts open"), 7);

	/* damaged fonts of the title's: opened or stopped by name, never a crash */
	static const char *const k_damage[] = { "NotoSansThai-Regular.ttf", "NotoSans-Regular.ttf", "NotoSansCJK-Regular.ttc" };
	static const int k_rounds[] = { 200, 200, 40 };
	for (int k = 0; k < 3; k++) {
		int opened = 0, stopped = 0, other = 0;
		g_src = load(dir, k_damage[k], &g_src_size);
		expect("a whole font at the end of its memory opens", in_child(damaged, 0, NULL), 0);
		for (int i = 1; i <= k_rounds[k]; i++) {
			int s = in_child(damaged, i, NULL);
			opened += s == 0;
			stopped += s == 7;
			other += s != 0 && s != 7;
		}
		printf("[font] %s damaged %d times: %d open, %d stop by name, %d other\n", k_damage[k], k_rounds[k], opened, stopped, other);
		expect("a damaged font crashes nothing", other, 0);
		free((void *)(uintptr_t)g_src);
	}
	expect("guard bytes broken", g_broken, 0);
	expect("every call passed the title's mspace", g_wrong, 0);
	printf("[font] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
