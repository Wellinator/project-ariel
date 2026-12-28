// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont, step 2: opening fonts, and the renderers (sdk/PROPOSAL-font.md,
 * research/libSceFont-spec.md). The engine is FreeType (fonts.mk), the system's fonts are Noto
 * (font_files.h), and font_set.c says which characters a set holds.
 *
 * Source: the call sites of titles I and G (rank 2). No source gives these calls an error code, so whatever
 * they do not show stops by name.
 *
 * Everything made here, FreeType's memory included, comes from the title's memory interface and is found
 * from the library object: nothing global points into the title's mspace, which it destroys
 * without a word (font.c). The title guards its opens with a lock of its own but not its closes
 * (0x187ac27, 0x187b5c0), so there is one here.
 */
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "font_state.h"
#include "process.h"

#define FONT_SET_MODE           2u              /* title I's: 0x187b123 (title G passes 3) */
#define FONT_MEMORY_DETAIL      0xfd2u          /* title I's: 0x187b24f */
#define FONT_RENDERER_MAGIC     0x52464641u     /* "AFFR" */

#define FONT_FACES 18                   /* 12 of one face, and two of each CJK file: every one there is */

struct font_engine {
	struct FT_MemoryRec_ memory;    /* over the title's interface */
	const struct font_memory *title;
	const char *fn;                 /* the call FreeType works for, for the stop when there is no memory */
	FT_Library ft;
	unsigned external_open;
	struct font_face face[FONT_FACES];
};

struct font_renderer {
	uint32_t magic;
	const struct font_memory *memory;
	unsigned bound;                 /* fonts bound to it: title G binds one renderer to all of its fonts */
};

/* what sceFontSelectRendererFt hands out: its address names the FreeType renderer */
static const char g_renderer_ft[] = "FreeType renderer";
pthread_mutex_t ariel_font_lock = PTHREAD_MUTEX_INITIALIZER;

void *ariel_font_take(const char *fn, const struct font_memory *m, uint32_t size)
{
	void *p = m->interface->allocate(m->mspace, size);
	if (!p)
		ariel_font_stop(fn, "the title's interface has no memory left");
	return memset(p, 0, size);
}

/* FreeType's memory. No memory left stops here, as in ariel_font_take(): FreeType hides some failures (a face opens
 * without its character map), and the set would then lack characters with nothing said. */
static void *ft_got(const struct font_engine *e, void *p, long size)
{
	char why[112];
	if (p)
		return p;
	snprintf(why, sizeof why, "the title's interface has no memory left for FreeType (%ld bytes)", size);
	ariel_font_stop(e->fn, why);
}
static void *ft_alloc(FT_Memory m, long size)
{
	const struct font_engine *e = m->user;
	return ft_got(e, size > 0 && size <= UINT32_MAX ? e->title->interface->allocate(e->title->mspace, (uint32_t)size) : NULL, size);
}
static void ft_free(FT_Memory m, void *p)
{
	const struct font_engine *e = m->user;
	e->title->interface->free(e->title->mspace, p);
}
static void *ft_realloc(FT_Memory m, long had, long size, void *p)
{
	const struct font_engine *e = m->user;
	(void)had;
	return ft_got(e, size > 0 && size <= UINT32_MAX ? e->title->interface->reallocate(e->title->mspace, p, (uint32_t)size) : NULL, size);
}

void ariel_font_ft_check(const char *fn, const char *what, FT_Error e)
{
	char why[160];
	if (!e)
		return;
	snprintf(why, sizeof why, "%s (FreeType's error %#x)", what, (unsigned)e);
	ariel_font_stop(fn, why);
}

static struct font_engine *engine(const char *fn, struct font_library *lib)
{
	struct font_engine *e = lib->engine;
	if (e) {
		e->fn = fn;
		return e;
	}
	if (!lib->memory->interface->reallocate)
		ariel_font_stop(fn, "a memory interface with no reallocate");
	e = ariel_font_take(fn, lib->memory, sizeof *e);
	e->title = lib->memory;
	e->fn = fn;
	e->memory = (struct FT_MemoryRec_){ .user = e, .alloc = ft_alloc, .free = ft_free, .realloc = ft_realloc };
	ariel_font_ft_check(fn, "FreeType does not start", FT_New_Library(&e->memory, &e->ft));
	FT_Add_Default_Modules(e->ft);
	return lib->engine = e;
}

struct font *ariel_font_of(const char *fn, void *handle)
{
	struct font *f = handle;
	if (!f || f->magic != FONT_MAGIC)
		ariel_font_stop(fn, "not an open font");
	return f;
}

static struct font_face *face_open(const char *fn, struct font_engine *e, struct font_file at)
{
	struct font_face *room = NULL;
	for (int i = 0; i < FONT_FACES; i++) {
		struct font_face *f = &e->face[i];
		if (f->users && f->at.file == at.file && f->at.face == at.face) {
			f->users++;
			return f;
		}
		if (!f->users && !room)
			room = f;
	}
	char why[1024];
	size_t size;
	const uint8_t *data = ariel_font_file(at.file, &size, why, sizeof why - 64);
	if (!data) {            /* the set does not open: Ariel's own files, not a question of the console's */
		char stop[1200];
		snprintf(stop, sizeof stop, "%s: %s\n", fn, why);
		ariel_stop(stop);
	}
	ariel_font_ft_check(fn, "a system font file does not open", FT_New_Memory_Face(e->ft, data, (FT_Long)size, at.face, &room->ft));
	room->at = at;
	room->users = 1;
	return room;
}

/* once for each id; under the lock */
static void say_jg2(uint32_t id)
{
	static uint32_t said[32];       /* the names have 32 JG2 sets */
	unsigned i = 0;
	while (i < 32 && said[i] && said[i] != id)
		i++;
	if (i == 32 || said[i])
		return;
	said[i] = id;
	printf("[font] set %#x is a JG2 set: no source says how that design differs from the standard one; opened with Noto Sans CJK, like every Japanese set\n", id);
}

int sceFontOpenFontSet(void *handle, uint32_t id, uint32_t mode, const void *detail, void **out)
{
	static const char fn[] = "sceFontOpenFontSet";
	static const uint32_t needs[FONT_SET_FILES] = {
		[FONT_FILE_LATIN] = FONT_LATIN, [FONT_FILE_ARABIC] = FONT_ARABIC, [FONT_FILE_THAI] = FONT_THAI, [FONT_FILE_CJK] = FONT_HAN,
	};
	ARIEL_CALL("%p, %#x, %u, %p, %p", handle, id, mode, detail, (void *)out);
	struct font_library *lib = ariel_font_library(fn, handle);
	if (!lib->system_fonts)
		ariel_font_stop(fn, "a library without sceFontSupportSystemFonts");
	if (mode != FONT_SET_MODE || detail)
		ariel_font_stop(fn, "a mode other than 2, or an open detail");
	if (!out)
		ariel_font_stop(fn, "no place for the font");
	struct font_set set;
	const char *no = ariel_font_set(id, &set);
	if (no) {
		char why[128];
		snprintf(why, sizeof why, "set %#x, %s", id, no);
		ariel_font_stop(fn, why);
	}
	pthread_mutex_lock(&ariel_font_lock);
	struct font_engine *e = engine(fn, lib);
	struct font *f = ariel_font_take(fn, lib->memory, sizeof *f);
	*f = (struct font){ .magic = FONT_MAGIC, .id = id, .library = lib, .scripts = set.scripts };
	for (int k = 0; k < FONT_SET_FILES; k++)
		if (set.scripts & needs[k])
			f->face[k] = face_open(fn, e, ariel_font_file_of(k, set.weight, set.chinese));
	if (set.jg2)
		say_jg2(id);
	pthread_mutex_unlock(&ariel_font_lock);
	*out = f;
	return 0;
}

/* A font of the title's own, read where it is until the font is closed: title I frees its buffer
 * right after sceFontCloseFont (0x187ac27, 0x187ac4f). FreeType is given its size and reads
 * nothing past it. */
int sceFontOpenFontMemory(void *handle, const void *data, uint32_t size, const uint32_t *detail, void **out)
{
	static const char fn[] = "sceFontOpenFontMemory";
	ARIEL_CALL("%p, %p, %#x, %p, %p", handle, data, size, (const void *)detail, (void *)out);
	struct font_library *lib = ariel_font_library(fn, handle);
	if (!lib->external_max)
		ariel_font_stop(fn, "a library without sceFontSupportExternalFonts");
	if (!data || !size)
		ariel_font_stop(fn, "no font data");
	/* title I's: 0xfd2, 0, a number that is 0 at its one call, -1, 0, 0, 0, 0; title G passes none */
	static const uint32_t known[8] = { FONT_MEMORY_DETAIL, 0, 0, 0xffffffffu, 0, 0, 0, 0 };
	if (detail && memcmp(detail, known, sizeof known))
		ariel_font_stop(fn, "an open detail other than title I's");
	if (!out)
		ariel_font_stop(fn, "no place for the font");
	pthread_mutex_lock(&ariel_font_lock);
	struct font_engine *e = engine(fn, lib);
	if (e->external_open >= lib->external_max && FONT_OPEN_MUTATION != 3)
		ariel_font_stop(fn, "more fonts open than sceFontSupportExternalFonts asked for");
	struct font *f = ariel_font_take(fn, lib->memory, sizeof *f);
	*f = (struct font){ .magic = FONT_MAGIC, .library = lib };
	ariel_font_ft_check(fn, "the title's font data does not open", FT_New_Memory_Face(e->ft, data, (FT_Long)size, 0, &f->external));
	e->external_open++;
	pthread_mutex_unlock(&ariel_font_lock);
	*out = f;
	return 0;
}

/* an instance has its own size and effects (step 3) over the font's faces */
int sceFontOpenFontInstance(void *handle, const void *setup, void **out)
{
	static const char fn[] = "sceFontOpenFontInstance";
	ARIEL_CALL("%p, %p, %p", handle, setup, (void *)out);
	struct font *font = ariel_font_of(fn, handle);
	if (setup)
		ariel_font_stop(fn, "a second argument that is not 0");
	if (font->parent)
		ariel_font_stop(fn, "an instance of an instance");
	if (!out)
		ariel_font_stop(fn, "no place for the instance");
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_take(fn, font->library->memory, sizeof *f);
	*f = (struct font){ .magic = FONT_MAGIC, .id = font->id, .library = font->library, .parent = font };
	font->instances++;
	pthread_mutex_unlock(&ariel_font_lock);
	*out = f;
	return 0;
}

/* fonts and instances: the title closes both with it, an instance after unbinding it */
int sceFontCloseFont(void *handle)
{
	static const char fn[] = "sceFontCloseFont";
	ARIEL_CALL("%p", handle);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_of(fn, handle);
	if (f->renderer)
		ariel_font_stop(fn, "a font still bound to a renderer");
	if (f->instances)
		ariel_font_stop(fn, "a font with instances still open");
	if (f->parent)
		f->parent->instances--;
	for (int k = 0; k < FONT_SET_FILES; k++)
		if (f->face[k] && !--f->face[k]->users && FONT_OPEN_MUTATION != 4)
			FT_Done_Face(f->face[k]->ft);
	if (f->external) {
		FT_Done_Face(f->external);
		f->library->engine->external_open--;
	}
	const struct font_memory *m = f->library->memory;
	f->magic = 0;
	m->interface->free(m->mspace, f);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

const void *sceFontSelectRendererFt(int32_t option)
{
	ARIEL_CALL("%d", option);
	if (option)
		ariel_font_stop("sceFontSelectRendererFt", "an argument that is not 0");
	return g_renderer_ft;
}

static struct font_renderer *renderer_of(const char *fn, void *handle)
{
	struct font_renderer *r = handle;
	if (!r || r->magic != FONT_RENDERER_MAGIC)
		ariel_font_stop(fn, "not a renderer");
	return r;
}

/* the object the title binds; drawing (font_draw.c) keeps no state in it */
int sceFontCreateRendererWithEdition(const struct font_memory *memory, const void *selector, uint64_t edition, void **out)
{
	static const char fn[] = "sceFontCreateRendererWithEdition";
	ARIEL_CALL("%p, %p, %#llx, %p", (const void *)memory, selector, (unsigned long long)edition, (void *)out);
	if (!memory || !memory->interface)
		ariel_font_stop(fn, "a descriptor sceFontMemoryInit did not fill");
	if (selector != g_renderer_ft)
		ariel_font_stop(fn, "a selector not from sceFontSelectRendererFt");
	if (edition != FONT_EDITION)
		ariel_font_stop(fn, "an edition other than 0x0700100000000000");
	if (!out)
		ariel_font_stop(fn, "no place for the renderer");
	struct font_renderer *r = ariel_font_take(fn, memory, sizeof *r);
	*r = (struct font_renderer){ .magic = FONT_RENDERER_MAGIC, .memory = memory };
	*out = r;
	return 0;
}

/* takes the place of the renderer, not the renderer (0x187b5d3); the title clears it itself (0x187b5db) */
int sceFontDestroyRenderer(void **place)
{
	static const char fn[] = "sceFontDestroyRenderer";
	ARIEL_CALL("%p", (void *)place);
	pthread_mutex_lock(&ariel_font_lock);
	struct font_renderer *r = renderer_of(fn, place ? *place : NULL);
	if (r->bound)
		ariel_font_stop(fn, "a renderer still bound to a font");
	r->magic = 0;
	r->memory->interface->free(r->memory->mspace, r);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontBindRenderer(void *handle, void *renderer)
{
	static const char fn[] = "sceFontBindRenderer";
	ARIEL_CALL("%p, %p", handle, renderer);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_of(fn, handle);
	struct font_renderer *r = renderer_of(fn, renderer);
	if (f->renderer)
		ariel_font_stop(fn, "a font already bound");
	f->renderer = r;
	r->bound++;
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontUnbindRenderer(void *handle)
{
	static const char fn[] = "sceFontUnbindRenderer";
	ARIEL_CALL("%p", handle);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_of(fn, handle);
	if (!f->renderer)
		ariel_font_stop(fn, "a font not bound");
	f->renderer->bound--;
	f->renderer = NULL;
	f->render = (struct font_scale){ 0 };
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

unsigned ariel_font_glyph(const char *fn, void *handle, uint32_t code, struct FT_FaceRec_ **face)
{
	struct font *f = ariel_font_of(fn, handle);
	engine(fn, f->library);         /* what the caller loads next may allocate: a stop there names it */
	if (f->parent)
		f = f->parent;
	if (f->external) {
		*face = f->external;
		return FT_Get_Char_Index(f->external, code);
	}
	int k = ariel_font_set_file(f->scripts, code);
	if (k < 0)
		return 0;
	*face = f->face[k]->ft;
	unsigned g = FT_Get_Char_Index(*face, code);
	/* the symbols of the Asian standards (arrows, circled numbers, squares) that Noto Sans lacks */
	if (!g && k == FONT_FILE_LATIN && f->scripts & FONT_SYMBOLS && code >= 0xa0 && code < 0x2c00) {
		*face = f->face[FONT_FILE_CJK]->ft;
		g = FT_Get_Char_Index(*face, code);
	}
	return g;
}
