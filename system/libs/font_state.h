// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont's objects behind the title's handles, shared by font_open.c, which
 * makes them, font_metrics.c, which measures with them, and font_draw.c. FreeType's headers are needed here.
 */
#ifndef ARIEL_FONT_STATE_H
#define ARIEL_FONT_STATE_H
#include <ft2build.h>
#include FT_FREETYPE_H
#include <pthread.h>

#include "font.h"

#define FONT_MAGIC              0x544e4641u     /* "AFNT" */

/* a file's face, shared by every set of the library that uses it: title I opens one set twice, and a
 * CJK face costs its mspace about 1 MB. No size is ever set on it: metrics are scaled from font units */
struct font_face {
	struct font_file at;
	unsigned users;                 /* 0: free */
	FT_Face ft;
};

struct font_scale { float w, h; };      /* pixels of one em across and up; w is 0: not set */

/* the block both the measure and the drawing fill; title I leaves 0x20 bytes for it */
struct font_glyph_metrics {
	float width, height;    /* the outline's box */
	float left;             /* from the pen to the box's left edge, to the right */
	float top;              /* from the baseline up to the box's top edge */
	float advance;
};

/* a font set, a font of the title's, or an instance of either */
struct font {
	uint32_t magic;
	uint32_t id;                    /* the set's, 0 for a font of the title's */
	struct font_library *library;
	struct font *parent;            /* an instance's font; NULL for a font */
	unsigned instances;             /* open instances of this font */
	struct font_renderer *renderer; /* NULL: not bound */
	struct font_scale scale;        /* sceFontSetScalePixel's */
	struct font_scale render;       /* sceFontSetupRenderScalePixel's, for the renderer bound now */
	uint32_t scripts;               /* a set's */
	struct font_face *face[FONT_SET_FILES];
	FT_Face external;
};

#define FONT_GLYPH_MAGIC        0x4c474641u     /* "AFGL" */

/* sceFontGenerateCharGlyph's object: all that drawing it takes, so it does not need the font any more */
struct font_glyph {
	const struct font_memory *memory;
	uint32_t magic;
	uint32_t upem;
	struct font_scale scale;
	FT_Outline outline;             /* in the font's units; its arrays follow in the same block */
};

/* everything behind the handles is read and written under it, the shared faces' glyph slots included */
extern pthread_mutex_t ariel_font_lock;

struct font *ariel_font_of(const char *fn, void *handle);
void ariel_font_ft_check(const char *fn, const char *what, FT_Error e);
/* zeroed memory of the title's; none left stops */
void *ariel_font_take(const char *fn, const struct font_memory *m, uint32_t size);

/* font_metrics.c. `measure`: the character at the scale it is drawn at, its outline left in the face's glyph slot in
 * the font's units; NULL and `out` as it was when the font does not hold it. Under ariel_font_lock, which the caller
 * keeps until it has read the slot. */
struct font *ariel_font_bound(const char *fn, void *handle);
FT_Face ariel_font_measure(const char *fn, struct font *f, uint32_t code, struct font_scale *scale, struct font_glyph_metrics *out);
#endif
