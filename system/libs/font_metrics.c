// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFont, step 3: a font's size and its measures (sdk/PROPOSAL-font.md,
 * research/libSceFont-spec.md "Step 3").
 *
 * Source: how titles I and G use the answers (rank 2). Every field written here is one title I does
 * arithmetic on; the rest of its blocks is left as it was.
 *
 * The measures are worked out from the font's own units in floating point: FreeType's scaled ones would be
 * rounded to 1/64 pixel, which the title did not ask for. Nothing is hinted.
 */
#include <math.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>

#include "font_state.h"
#include "process.h"

/* the fields title I reads, in 0x10 bytes of room */
struct font_layout {
	float baseline;         /* from the line's top down to the baseline */
	float line;             /* the height of a line */
};

/* a font of the title's may be damaged, or hold bitmaps alone */
static FT_Face with_outlines(const char *fn, FT_Face ft)
{
	if (!FT_IS_SCALABLE(ft) || !ft->units_per_EM)
		ariel_font_stop(fn, "a font with no outlines");
	return ft;
}

static float scaled(FT_Pos units, float pixels, FT_Face ft)
{
	double px = (double)units * pixels / ft->units_per_EM;
	return (float)(FONT_METRICS_MUTATION == 1 ? px * 96 / 72 : px);
}

static void set_scale(const char *fn, struct font_scale *s, float w, float h)
{
	if (!(isfinite(w) && isfinite(h) && w > 0 && h > 0)) {
		char why[96];
		snprintf(why, sizeof why, "a scale of %g x %g pixels", (double)w, (double)h);
		ariel_font_stop(fn, why);
	}
	*s = (struct font_scale){ w, h };
}

/* Only the values that change nothing, which are title I's own defaults (0x182be4d, 0x182be58) and its
 * first text's: no source gives the unit of any other. */
static void neutral_slant(const char *fn, float slant)
{
	if (slant != 0) {
		char why[96];
		snprintf(why, sizeof why, "a slant of %g, whose unit is not known", (double)slant);
		ariel_font_stop(fn, why);
	}
}
static void neutral_weight(const char *fn, float x, float y, uint32_t mode)
{
	if (x != 1 || y != 1 || mode) {
		char why[96];
		snprintf(why, sizeof why, "a weight of %g x %g, mode %u, whose unit is not known", (double)x, (double)y, mode);
		ariel_font_stop(fn, why);
	}
}

/* a font whose drawing is being set up: title I has always bound its renderer before (0x187b6b9) */
struct font *ariel_font_bound(const char *fn, void *handle)
{
	struct font *f = ariel_font_of(fn, handle);
	if (!f->renderer)
		ariel_font_stop(fn, "a font with no renderer bound");
	return f;
}

int sceFontSetScalePixel(void *handle, float w, float h)
{
	static const char fn[] = "sceFontSetScalePixel";
	ARIEL_CALL_HOT("%p, %g, %g", handle, (double)w, (double)h);
	pthread_mutex_lock(&ariel_font_lock);
	set_scale(fn, &ariel_font_of(fn, handle)->scale, w, h);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontSetupRenderScalePixel(void *handle, float w, float h)
{
	static const char fn[] = "sceFontSetupRenderScalePixel";
	ARIEL_CALL_HOT("%p, %g, %g", handle, (double)w, (double)h);
	pthread_mutex_lock(&ariel_font_lock);
	set_scale(fn, &ariel_font_bound(fn, handle)->render, w, h);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontSetEffectSlant(void *handle, float slant)
{
	static const char fn[] = "sceFontSetEffectSlant";
	ARIEL_CALL_HOT("%p, %g", handle, (double)slant);
	pthread_mutex_lock(&ariel_font_lock);
	ariel_font_of(fn, handle);
	neutral_slant(fn, slant);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontSetupRenderEffectSlant(void *handle, float slant)
{
	static const char fn[] = "sceFontSetupRenderEffectSlant";
	ARIEL_CALL_HOT("%p, %g", handle, (double)slant);
	pthread_mutex_lock(&ariel_font_lock);
	ariel_font_bound(fn, handle);
	neutral_slant(fn, slant);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontSetEffectWeight(void *handle, float x, float y, uint32_t mode)
{
	static const char fn[] = "sceFontSetEffectWeight";
	ARIEL_CALL_HOT("%p, %g, %g, %u", handle, (double)x, (double)y, mode);
	pthread_mutex_lock(&ariel_font_lock);
	ariel_font_of(fn, handle);
	neutral_weight(fn, x, y, mode);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

int sceFontSetupRenderEffectWeight(void *handle, float x, float y, uint32_t mode)
{
	static const char fn[] = "sceFontSetupRenderEffectWeight";
	ARIEL_CALL_HOT("%p, %g, %g, %u", handle, (double)x, (double)y, mode);
	pthread_mutex_lock(&ariel_font_lock);
	ariel_font_bound(fn, handle);
	neutral_weight(fn, x, y, mode);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

/* The one file that gives a set its baseline and line height, whatever characters follow: the design the set's
 * name leads with, Noto Sans for the European ones (0x1807), Noto Sans CJK for the Japanese and Chinese. */
static FT_Face layout_face(const struct font *f)
{
	if (f->parent)
		f = f->parent;
	return f->external ? f->external : f->face[(f->id >> 16 & 0xff) == 7 ? FONT_FILE_LATIN : FONT_FILE_CJK]->ft;
}

/* at the font's scale, not the drawing's: title I asks before it sets the drawing up (0x187b959, 0x187b97f) */
int sceFontGetHorizontalLayout(void *handle, struct font_layout *out)
{
	static const char fn[] = "sceFontGetHorizontalLayout";
	ARIEL_CALL_HOT("%p, %p", handle, (void *)out);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_of(fn, handle);
	if (!out)
		ariel_font_stop(fn, "no place for the layout");
	if (!f->scale.w)
		ariel_font_stop(fn, "a font with no scale set");
	FT_Face ft = with_outlines(fn, layout_face(f));
	out->baseline = scaled(FONT_METRICS_MUTATION == 3 ? -ft->descender : ft->ascender, f->scale.h, ft);
	out->line = scaled(ft->height, f->scale.h, ft);
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

/* Title I asserts on an answer that is not 0 and copies two floats out (0x187b788); no reader of the copies was
 * found. Nothing says what they mean, so they are not written, and the log says so. */
int sceFontGetVerticalLayout(void *handle, void *out)
{
	static const char fn[] = "sceFontGetVerticalLayout";
	static int said;
	ARIEL_CALL_HOT("%p, %p", handle, out);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_of(fn, handle);
	if (!out)
		ariel_font_stop(fn, "no place for the layout");
	if (!f->scale.w)
		ariel_font_stop(fn, "a font with no scale set");
	if (!said++)
		printf("[font] the vertical layout asked for: answered 0 with nothing written, its fields' meaning is not known\n");
	pthread_mutex_unlock(&ariel_font_lock);
	return 0;
}

/* The glyph as the renderer will draw it: at the scale set up for the drawing, or the font's when none is (title G
 * sets no other, and places what it draws by the font's metrics). */
FT_Face ariel_font_measure(const char *fn, struct font *f, uint32_t code, struct font_scale *scale, struct font_glyph_metrics *out)
{
	struct font_scale s = f->render.w && FONT_METRICS_MUTATION != 5 ? f->render : f->scale;
	if (!s.w)
		ariel_font_stop(fn, "a font with no scale set");
	FT_Face ft;
	unsigned glyph = ariel_font_glyph(fn, f, code, &ft);
	if (!glyph)
		return NULL;
	ariel_font_ft_check(fn, "a glyph that does not load", FT_Load_Glyph(with_outlines(fn, ft), glyph, FT_LOAD_NO_SCALE));
	const FT_Glyph_Metrics *m = &ft->glyph->metrics;
	if (FONT_METRICS_MUTATION == 6) {
		pthread_mutex_unlock(&ariel_font_lock);
		sched_yield();
		pthread_mutex_lock(&ariel_font_lock);
	}
	out->width = scaled(FONT_METRICS_MUTATION == 4 ? m->height : m->width, s.w, ft);
	out->height = scaled(FONT_METRICS_MUTATION == 4 ? m->width : m->height, s.h, ft);
	out->left = scaled(m->horiBearingX, s.w, ft);
	out->top = scaled(FONT_METRICS_MUTATION == 2 ? -m->horiBearingY : m->horiBearingY, s.h, ft);
	out->advance = scaled(m->horiAdvance, s.w, ft);
	*scale = s;
	return ft;
}

int sceFontGetRenderCharGlyphMetrics(void *handle, uint32_t code, struct font_glyph_metrics *out)
{
	static const char fn[] = "sceFontGetRenderCharGlyphMetrics";
	ARIEL_CALL_HOT("%p, %#x, %p", handle, code, (void *)out);
	pthread_mutex_lock(&ariel_font_lock);
	struct font *f = ariel_font_bound(fn, handle);
	if (!out)
		ariel_font_stop(fn, "no place for the metrics");
	struct font_scale scale;
	FT_Face ft = ariel_font_measure(fn, f, code, &scale, out);
	pthread_mutex_unlock(&ariel_font_lock);
	return ft ? 0 : FONT_ERROR_NO_CHARACTER;        /* the block as it was: title I asks again for '_' */
}
