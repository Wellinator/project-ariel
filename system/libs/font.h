// SPDX-License-Identifier: MIT
/*
 * Project Ariel - what libSceFont's parts share (research/libSceFont-spec.md): font.c the start-up,
 * font_open.c the fonts and renderers, font_set.c which characters a set holds, font_files.c the
 * font files, font_metrics.c the sizes and measures, font_draw.c the drawing, font_state.h the objects these share. The title only sees
 * the memory descriptor's fields and the interface; everything else is Ariel's.
 */
#ifndef ARIEL_FONT_H
#define ARIEL_FONT_H
#include <stddef.h>
#include <stdint.h>

#ifndef FONT_MUTATION
#define FONT_MUTATION 0         /* test_font's controls: 1 a field moved by 8; 2 malloc in place of the title's; 3 a write at +0x30 */
#endif

#ifndef FONT_OPEN_MUTATION
#define FONT_OPEN_MUTATION 0    /* test_font_open's: 1 the Arabic flag ignored; 2 a file's hash not judged; 3 the count of external fonts not kept; 4 a system face kept after its last set closes; 5 a JG2 set in the regular weight; 6 the system's writing of the CJK files not waited for */
#endif

#ifndef FONT_METRICS_MUTATION
#define FONT_METRICS_MUTATION 0 /* test_font_metrics': 1 points at 96 an inch for pixels; 2 the top bearing's sign; 3 ascent and
				 * descent exchanged; 4 width and height exchanged; 5 the font's scale in place of the
				 * drawing's; 6 the lock given back before the glyph is read */
#endif

#ifndef FONT_DRAW_MUTATION
#define FONT_DRAW_MUTATION 0    /* test_font_draw's: 1 one pixel lower; 2 one pixel past the right edge; 3 w and h exchanged; 4 coverage
				 * written, not added; 5 the lock given back before the outline is drawn; 6 the pen's fraction dropped */
#endif

#define FONT_EDITION            0x0700100000000000ull   /* titles I and G, library and renderer alike */

/* the title's memory interface (title I's table, 0x26581d0; title G's the same four, then two zero
 * words): the mspace first, 32-bit sizes */
struct font_interface {
	void *(*allocate)(void *mspace, uint32_t size);
	void (*free)(void *mspace, void *p);
	void *(*reallocate)(void *mspace, void *p, uint32_t size);
	void *(*allocate_zeroed)(void *mspace, uint32_t count, uint32_t size);
};

/* The memory descriptor, 0x40 bytes of the title's. Title I reads `mspace` and `interface` in it
 * (0x187db09-0x187db26); the places of the other three are Ariel's choice, the console's not known. */
struct font_memory {
	void *region;
	uint32_t region_size;
	void *mspace;
#if FONT_MUTATION == 1
	void *destroy;
	const struct font_interface *interface;
#else
	const struct font_interface *interface;
	void *destroy;          /* for sceFontMemoryTerm, which title I does not import */
#endif
};
#if FONT_MUTATION != 1
_Static_assert(offsetof(struct font_memory, mspace) == 0x10 && offsetof(struct font_memory, interface) == 0x18,
	       "the two fields title I reads");
#endif
_Static_assert(sizeof(struct font_memory) <= 0x28, "+0x28 to +0x40 is not Ariel's to write");

/* "The font does not hold the character": the one error code with a source. Title G compares the answer of
 * sceFontGetCharGlyphMetrics with it (0x2293e0, 0x229803, 0x22abac) and leaves the character out. That
 * sceFontGetRenderCharGlyphMetrics gives the same one is an inference; title I takes any answer but 0 alike. */
#define FONT_ERROR_NO_CHARACTER ((int)0x80460042u)

/* The library, opaque to the title. sceFontOpenFontSet needs `system_fonts`, sceFontOpenFontMemory
 * the two `external` words, and both allocate through `memory`. */
#define FONT_LIBRARY_MAGIC 0x424c4641u  /* "AFLB": a handle that is not a library stops by name */
struct font_engine;
struct font_library {
	uint32_t magic;
	uint32_t system_fonts;                  /* 1 after sceFontSupportSystemFonts */
	uint32_t external_max, external_formats;        /* 0 before sceFontSupportExternalFonts */
	uint32_t device_cache_size;             /* 0 before sceFontAttachDeviceCacheBuffer */
	const struct font_memory *memory;
	struct font_engine *engine;             /* FreeType's state, made at the first open (font_open.c) */
};
void ariel_font_stop(const char *fn, const char *what) __attribute__((noreturn));
struct font_library *ariel_font_library(const char *fn, void *handle);

/* font_set.c: a set's id. The scripts are Ariel's bits, not the id's. */
enum { FONT_LATIN = 1, FONT_VIETNAMESE = 2, FONT_ARABIC = 4, FONT_THAI = 8, FONT_KANA = 0x10, FONT_HANGUL = 0x20,
       FONT_HAN = 0x40, FONT_BOPOMOFO = 0x80, FONT_SYMBOLS = 0x100 };
enum { FONT_FILE_LATIN, FONT_FILE_ARABIC, FONT_FILE_THAI, FONT_FILE_CJK, FONT_SET_FILES };
struct font_set {
	uint32_t scripts;
	int weight;             /* 0 light, 1 regular, 2 medium, 3 bold */
	int chinese;            /* ideographs in their simplified Chinese form, not the Japanese */
	int jg2;                /* the JG2 design was asked for: said in the log (font_open.c) */
};
const char *ariel_font_set(uint32_t id, struct font_set *set);  /* NULL, or why it does not open */
int ariel_font_set_file(uint32_t scripts, uint32_t code);       /* FONT_FILE_*, or -1: not in the set */

/* font_files.c: a file mapped read only, its SHA-256 checked the first time; NULL with `why` naming the file */
struct font_file { int file, face; };   /* a number in font_files.h's order, and the face in it */
struct font_file ariel_font_file_of(int kind, int weight, int chinese);
const uint8_t *ariel_font_file(int file, size_t *size, char *why, size_t why_size);
int ariel_font_files_check(void);        /* every file opened and checked, a line for each: how many failed (ariel-run --check-fonts) */

/* font_open.c, for the metrics and the drawing (steps 3 and 4): the glyph of a character and the
 * FreeType face it is in, or 0 when the font does not hold it. It takes no lock: sets and instances share
 * the face, its size and its glyph slot, so a caller must hold ariel_font_lock (font_state.h) from
 * before this call until it has read what it needs from the face (the spec, "Threads") */
struct FT_FaceRec_;
unsigned ariel_font_glyph(const char *fn, void *font, uint32_t code, struct FT_FaceRec_ **face);
#endif
