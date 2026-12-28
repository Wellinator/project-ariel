/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - made-up patches of any number, in the form a title's option file gives them (launcher/patches.h struct
 * patch_src): for shell/patches_test (its previews too) and the launcher's image dumps (--dump-patches). Never a
 * running launcher's rows.
 *
 * psm_make(s, n): 1 row, the form of the first real file (three named choices); n >= 2, rows over as many categories
 * as they fill at 12 each, among them a range, a name of 63 bytes, a note of 1023, 32 choices, one of each state.
 */
#ifndef ARIEL_LAUNCHER_PATCHES_SAMPLE_H
#define ARIEL_LAUNCHER_PATCHES_SAMPLE_H

#include "patches.h"

struct psm_row { char id[16], name[64], cat[64]; bool range, picture, live, unsaved; unsigned n, def, v; int run; enum patch_why why; bool lng; };
struct psm { struct psm_row *r; unsigned n, gen; bool open, no_save, no_mem; char about[1024]; };

static const char *const psm_cats[] = { "Speed", "Shadows", "Lighting", "Effects", "Camera", "Textures", "Picture", "Interface" };
static const char *const psm_words[] = { "Render resolution", "Render scale", "Shadow quality", "Draw distance", "Crowd density",
	"Particle count", "Reflections", "Motion blur", "Film grain", "Texture filter", "Volumetric fog", "Field of view" };
#define PSM_LONG "Distance at which the shadows of small plants and rocks are cut"      /* 63 bytes */

static unsigned psm_count(void *c, const char *id) { (void)id; return ((struct psm *)c)->n; }
static unsigned psm_gen(void *c) { return ((struct psm *)c)->gen; }
static bool psm_row(void *c, const char *id, unsigned i, struct patch_row *o)
{
	const struct psm *s = c;
	(void)id;
	if (i >= s->n)
		return false;
	const struct psm_row *r = &s->r[i];
	*o = (struct patch_row){ .id = r->id, .name = r->name, .cat = r->cat, .picture = r->picture, .range = r->range, .n = r->n, .def = r->def,
	                         .v = r->v, .run = s->open ? r->run : -1, .live = r->live, .why = r->why, .unsaved = r->unsaved,
	                         .about = r->lng ? s->about : "Draws the scene in fewer pixels. The picture is less sharp and the "
	                                  "GPU has less work." };
	return true;
}
static void psm_value(void *c, const char *id, unsigned i, unsigned k, char *out, size_t n)
{
	static const char *const res[] = { "Original", "1440p", "1080p" }, *const lvl[] = { "Low", "Medium", "High" };
	const struct psm_row *r = &((struct psm *)c)->r[i];
	(void)id;
	if (r->range)
		snprintf(out, n, "%u", 50 + 5 * k);
	else if (r->n == 3)
		snprintf(out, n, "%s", (i ? lvl : res)[k < 3 ? k : 2]);
	else if (r->n == 2)
		snprintf(out, n, "%s", k ? "On" : "Off");
	else
		snprintf(out, n, "Level %u", k + 1);
}
static int psm_step(void *c, const char *id, unsigned i, int dir, bool wrap, char *note, size_t n)
{
	struct psm *s = c;
	struct psm_row *r = &s->r[i];
	(void)id;
	if (s->no_mem) {
		snprintf(note, n, "no memory");
		return -1;
	}
	if (dir < 0)
		r->v = r->v ? r->v - 1 : wrap ? r->n - 1 : 0;
	else
		r->v = r->v + 1 < r->n ? r->v + 1 : wrap ? 0 : r->v;
	r->why = PATCH_APPLIED;
	s->gen++;
	if (r->live)
		r->run = (int)r->v;
	r->unsaved = s->no_save;
	return 0;
}

static inline struct patch_src psm_src(struct psm *s)
{
	return (struct patch_src){ s, psm_count, psm_gen, psm_row, psm_value, psm_step };
}

/* open: the title runs, some values changed since its start. */
static inline bool psm_make(struct psm *s, unsigned n, bool open)
{
	memset(s, 0, sizeof *s);
	s->r = calloc(n ? n : 1, sizeof *s->r);
	if (!s->r)
		return false;
	s->n = n;
	s->open = open;
	static const char say[] = "Sets how far from the camera small things still cast a shadow. Near the camera nothing changes. "
		"Far away the ground looks flatter and the GPU has less to draw, most of all in open areas with grass. ";
	for (size_t k = 0; k < sizeof s->about - 1; k++)
		s->about[k] = say[k % (sizeof say - 1)];
	s->about[sizeof s->about - 2] = '.';
	for (unsigned i = 0; i < n; i++) {
		struct psm_row *r = &s->r[i];
		const unsigned c = i / 12, w = i % 12;
		if (c < sizeof psm_cats / sizeof psm_cats[0])
			snprintf(r->cat, sizeof r->cat, "%s", psm_cats[c]);
		else
			snprintf(r->cat, sizeof r->cat, "Category %u", c + 1);
		snprintf(r->id, sizeof r->id, "p%u", i);
		snprintf(r->name, sizeof r->name, "%s", psm_words[w]);
		r->n = w % 3 == 1 ? 11 : w % 3 == 2 ? 2 : 3;
		r->range = r->n == 11;
		r->def = r->range ? 10 : 0;
		if (i == 2) {
			snprintf(r->name, sizeof r->name, "%s", PSM_LONG);
			r->lng = true;
			r->n = 32;
		}
		r->live = i == 5;
		r->v = i == 0 && open ? 2 : i % 7 == 3 ? 1 : r->def;
		r->run = i == 0 ? (int)r->def : (int)r->v;
		r->why = i == 3 ? PATCH_WHY_FILES : i == 10 ? PATCH_NOT_KNOWN : PATCH_APPLIED;
		if (i == 3)
			r->run = (int)r->def;
		r->unsaved = i == 4;
	}
	return true;
}

#endif
