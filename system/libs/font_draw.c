// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont, step 4: glyphs drawn into the title's memory (sdk/PROPOSAL-font.md,
 * research/libSceFont-spec.md "Step 4").
 *
 * Source: the call sites of titles I and G (rank 2). A surface is the title's own buffer of coverage, one byte a
 * pixel; the title clears it, and Ariel only adds to it. FreeType's smooth rasteriser draws the unhinted outline
 * straight into it, at the drawing's scale and at the pen's fraction of a pixel.
 */
#include <math.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "font_state.h"
#include FT_OUTLINE_H
#include "process.h"

/* the title's object, 0x80 bytes. Title G reads the first two fields (0x229496), title I the first, `w` and `h`
 * (0x187ab43, 0x187a803, 0x187a863); `pixel` is the argument between them and the only room left for it. The
 * scissor's place is Ariel's choice: no title reads it. */
struct font_surface {
	uint8_t *buffer;
	uint32_t stride;                /* bytes from one row to the next */
	uint32_t pixel;                 /* bytes in a pixel */
	uint32_t w, h;
	uint32_t x0, y0, x1, y1;        /* the scissor: the whole surface until sceFontRenderSurfaceSetScissor (title G's) */
};
_Static_assert(offsetof(struct font_surface, stride) == 0x8 && offsetof(struct font_surface, w) == 0x10 &&
	       offsetof(struct font_surface, h) == 0x14 && sizeof(struct font_surface) == 0x28, "the fields the titles read");

/* Ariel's bounds on one glyph's work. A box of FreeType's own greatest side (its spans count pixels in 16 bits)... */
#define GLYPH_BOX_MAX 32767
/* ...and an outline whose points are at most this many pixels apart in all, which is one of a real font at about 20,000
 * pixels an em: the rasteriser visits every pixel a line crosses, again for each band it splits the glyph into */
#define GLYPH_PATH_MAX (1 << 20)

static void check_surface(const char *fn, const struct font_surface *s)
{
	char why[96];
	if (!s)
		ariel_font_stop(fn, "no surface");
	if (!s->buffer)
		ariel_font_stop(fn, "a surface with no buffer");
	if (s->pixel != 1) {
		snprintf(why, sizeof why, "a pixel of %u bytes, whose format is not known", s->pixel);
		ariel_font_stop(fn, why);
	}
	if (s->stride < s->w) {
		snprintf(why, sizeof why, "a stride of %u bytes for a width of %u", s->stride, s->w);
		ariel_font_stop(fn, why);
	}
	if ((uint64_t)s->stride * s->h > UINTPTR_MAX - (uintptr_t)s->buffer)
		ariel_font_stop(fn, "a surface past the end of memory");
}

/* nothing past the scissor is written, and the buffer is not touched: both titles clear it themselves */
int sceFontRenderSurfaceInit(struct font_surface *s, void *buffer, uint32_t stride, uint32_t pixel, uint32_t w, uint32_t h)
{
	static const char fn[] = "sceFontRenderSurfaceInit";
	ARIEL_CALL_HOT("%p, %p, %u, %u, %u, %u", (void *)s, buffer, stride, pixel, w, h);
	if (!s)
		ariel_font_stop(fn, "no surface");
	*s = (struct font_surface){ .buffer = buffer, .stride = stride, .pixel = pixel, .w = w, .h = h, .x1 = w, .y1 = h };
	check_surface(fn, s);
	return 0;
}

/* where the rasteriser's box lies on the surface: its rows go up from `bottom` */
struct target { const struct font_surface *s; int64_t left, bottom; };

/* Coverage is added, up to 255: glyphs of one text meet inside a pixel (the pen moves by fractions), and the parts
 * of a pixel that two of them cover are apart, so their sum is what is covered. */
static void add_spans(int y, int count, const FT_Span *spans, void *user)
{
	const struct target *t = user;
	uint8_t *row = t->s->buffer + (uint64_t)(t->bottom - 1 - y) * t->s->stride;
	for (int i = 0; i < count; i++) {
		uint8_t *p = row + (t->left + spans[i].x);
		for (unsigned n = 0; n < spans[i].len; n++) {
			unsigned v = p[n] + spans[i].coverage;
			p[n] = FONT_DRAW_MUTATION == 4 ? spans[i].coverage : v > 255 ? 255 : (uint8_t)v;
		}
	}
}

/* The glyph loaded in the face, its origin at (x, y) of the surface, y down. Its box is worked out in floating point,
 * then its points become 1/64 pixel from the box's corner, so neither a far pen nor a large scale overflows. */
static void draw(const char *fn, FT_Face ft, struct font_scale scale, const struct font_surface *s, double x, double y)
{
	FT_Outline *o = &ft->glyph->outline;
	FT_BBox b;
	char why[96];
	if (!o->n_points)
		return;                 /* a space */
	if (FONT_DRAW_MUTATION == 1)
		y += 1;
	if (FONT_DRAW_MUTATION == 3)
		scale = (struct font_scale){ scale.h, scale.w };
	if (FONT_DRAW_MUTATION == 6)
		x = floor(x);
	double kx = (double)scale.w / ft->units_per_EM, ky = (double)scale.h / ft->units_per_EM;
	FT_Outline_Get_CBox(o, &b);
	double left = floor(x + (double)b.xMin * kx), right = ceil(x + (double)b.xMax * kx);
	double top = floor(y - (double)b.yMax * ky), bottom = ceil(y - (double)b.yMin * ky);
	double x0 = fmax(left, s->x0), x1 = fmin(right, fmin(s->x1, s->w) + (FONT_DRAW_MUTATION == 2));
	double y0 = fmax(top, s->y0), y1 = fmin(bottom, fmin(s->y1, s->h));
	if (x0 >= x1 || y0 >= y1)
		return;
	if (right - left > GLYPH_BOX_MAX || bottom - top > GLYPH_BOX_MAX) {
		snprintf(why, sizeof why, "a glyph of %.0f x %.0f pixels, more than Ariel draws", right - left, bottom - top);
		ariel_font_stop(fn, why);
	}
	int64_t path = 0;
	for (int i = 0; i < o->n_points; i++) {
		FT_Vector *p = &o->points[i];
		p->x = lround((x + (double)p->x * kx - left) * 64);
		p->y = lround((bottom - y + (double)p->y * ky) * 64);
		if (i)
			path += labs(p->x - p[-1].x) + labs(p->y - p[-1].y);
	}
	if (path / 64 > GLYPH_PATH_MAX) {
		snprintf(why, sizeof why, "an outline of %lld pixels, more than Ariel draws", (long long)(path / 64));
		ariel_font_stop(fn, why);
	}
	struct target t = { s, (int64_t)left, (int64_t)bottom };
	FT_Raster_Params r = {
		.flags = FT_RASTER_FLAG_AA | FT_RASTER_FLAG_DIRECT | FT_RASTER_FLAG_CLIP, .gray_spans = add_spans, .user = &t,
		.clip_box = { (FT_Pos)(x0 - left), (FT_Pos)(bottom - y1), (FT_Pos)(x1 - left), (FT_Pos)(bottom - y0) },
	};
	ariel_font_ft_check(fn, "a glyph that does not draw", FT_Outline_Render(ft->glyph->library, o, &r));
}

/* The baseline at y, the pen at x (title I adds the layout's baseline, 0x1877ed6; title G draws at -left, top). The
 * metrics are sceFontGetRenderCharGlyphMetrics' own, and title I moves its pen by their advance. */
int sceFontRenderCharGlyphImageHorizontal(void *handle, uint32_t code, const struct font_surface *s,
					  struct font_glyph_metrics *metrics, void *result, float x, float y)
{
	static const char fn[] = "sceFontRenderCharGlyphImageHorizontal";
	static int said;
	ARIEL_CALL_HOT("%p, %#x, %p, %p, %p, %g, %g", handle, code, (const void *)s, (void *)metrics, result, (double)x, (double)y);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_bound(fn, handle);
	check_surface(fn, s);
	if (!metrics || !result)
		ariel_font_stop(fn, "no place for the metrics or the result");
	if (!isfinite(x) || !isfinite(y))
		ariel_font_stop(fn, "a position that is not a number");
	if (!said++)
		printf("[font] the drawing's result block is left as it was: its fields' meaning is not known\n");
	struct font_scale scale;
	FT_Face ft = ariel_font_measure(fn, f, code, &scale, metrics);
	if (ft) {
		if (FONT_DRAW_MUTATION == 5) {
			pthread_mutex_unlock(&ariel_font_lock);
			sched_yield();
			pthread_mutex_lock(&ariel_font_lock);
		}
		draw(fn, ft, scale, s, x, y);   /* the face's one slot: the lock is held until its pixels are drawn */
	}
	pthread_mutex_unlock(&ariel_font_lock);
	return ft ? 0 : FONT_ERROR_NO_CHARACTER;        /* title I then draws '_' */
}

/* title I's parameter, 0x20 bytes (0x1877e40): 0xfd3, then the bytes at +6 and +7 set; nothing says what they ask */
static const uint8_t k_generate[0x20] = { 0xd3, 0x0f, [6] = 1, [7] = 1 };

/* Title I looks at neither answer nor object: it goes on to the two calls below. A character the font does not hold leaves NULL
 * in the place, which they accept. */
int sceFontGenerateCharGlyph(void *handle, uint32_t code, const void *param, struct font_glyph **out)
{
	static const char fn[] = "sceFontGenerateCharGlyph";
	ARIEL_CALL_HOT("%p, %#x, %p, %p", handle, code, param, (void *)out);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_bound(fn, handle);
	if (!param || memcmp(param, k_generate, sizeof k_generate))
		ariel_font_stop(fn, "a parameter other than title I's");
	if (!out)
		ariel_font_stop(fn, "no place for the glyph");
	struct font_glyph_metrics m;
	struct font_scale scale;
	struct font_glyph *g = NULL;
	FT_Face ft = ariel_font_measure(fn, f, code, &scale, &m);
	if (ft) {
		const FT_Outline *o = &ft->glyph->outline;
		size_t points = o->n_points * sizeof *o->points, contours = o->n_contours * sizeof *o->contours;
		g = ariel_font_take(fn, f->library->memory, (uint32_t)(sizeof *g + points + contours + o->n_points));
		*g = (struct font_glyph){ .memory = f->library->memory, .magic = FONT_GLYPH_MAGIC, .upem = ft->units_per_EM, .scale = scale, .outline = *o };
		g->outline.points = (FT_Vector *)(g + 1);
		g->outline.contours = (void *)((uint8_t *)(g + 1) + points);
		g->outline.tags = (void *)((uint8_t *)(g + 1) + points + contours);
		if (o->n_points) {
			memcpy(g->outline.points, o->points, points);
			memcpy(g->outline.contours, o->contours, contours);
			memcpy(g->outline.tags, o->tags, o->n_points);
		}
	}
	pthread_mutex_unlock(&ariel_font_lock);
	*out = g;
	return g ? 0 : FONT_ERROR_NO_CHARACTER;
}

static struct font_glyph *glyph_of(const char *fn, void *handle)
{
	struct font_glyph *g = handle;
	if (g->magic != FONT_GLYPH_MAGIC)
		ariel_font_stop(fn, "not a glyph");
	return g;
}

/* what attribute 0x11 is has no source, and nothing Ariel supplies reads a glyph object: said once, nothing changed */
int sceFontGlyphDefineAttribute(void *glyph, uint32_t attribute, uint32_t value)
{
	static const char fn[] = "sceFontGlyphDefineAttribute";
	static int said;
	ARIEL_CALL_HOT("%p, %#x, %#x", glyph, attribute, value);
	pthread_mutex_lock(&ariel_font_lock);
	if (glyph)
		glyph_of(fn, glyph);
	if (attribute != 0x11 || value) {
		char why[96];
		snprintf(why, sizeof why, "attribute %#x with the value %#x, whose meaning is not known", attribute, value);
		ariel_font_stop(fn, why);
	}
	if (!said++)
		printf("[font] a glyph's attribute 0x11 set to 0: accepted with nothing changed, its meaning is not known\n");
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

/* title I passes 0 and the glyph's place (0x1877f4b), which is left as it was, as sceFontDestroyRenderer's is */
int sceFontDeleteGlyph(const void *memory, void **place)
{
	static const char fn[] = "sceFontDeleteGlyph";
	ARIEL_CALL_HOT("%p, %p", memory, (void *)place);
	if (memory)
		ariel_font_stop(fn, "a first argument that is not 0");
	if (!place)
		ariel_font_stop(fn, "no place of a glyph");
	pthread_mutex_lock(&ariel_font_lock);
	if (*place) {
		struct font_glyph *g = glyph_of(fn, *place);
		const struct font_memory *m = g->memory;
		g->magic = 0;
		m->interface->free(m->mspace, g);
	}
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}
