/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's library (sdk/PROPOSAL-game-library.md, decisions 1A, 3A, 4A):
 * the titles of a folder and the RGBA image atlas of their covers. Header-only: used by the
 * launcher, shell/ui_cpu_test and shell/ui_test.
 *
 *   lib_scan()        every sub-folder of DIR holding eboot.bin and sce_sys/param.json is a
 *                     title: its name from param.json (launcher/param.h; the folder's name when
 *                     it has none), its cover from sce_sys/icon0.png (launcher/png.h), sorted by
 *                     name. A title installed whole has app.pkg or app.exfat in the place of
 *                     eboot.bin (launcher/title_exe.h). A folder that fails is printed and skipped; a cover that fails leaves
 *                     the title with the empty card.
 *   lib_atlas_build() the image atlas, one linear RGBA8 image (rows packed; the GPU copy is
 *                     written at the SDK's pitch). Its first row, three tiles lib_geom.tile px
 *                     square: tile 0 the focus ring, tile 1 the empty card's shape (both drawn
 *                     in nine parts at any size: their corners from here, the straight parts
 *                     solid; launcher/home.h), tile 2 the wordmark (launcher/brand.h) with the
 *                     pad's prompt below it (launcher/prompt.h, lib_prompt_xy) and the top bar's
 *                     pill ends below that (launcher/pill.h, lib_pill_xy), the title page's shapes
 *                     below them (launcher/page_shapes.h, lib_ps_xy); right of the three tiles
 *                     the boot's lockup, composed (launcher/boot.h, lib_boot_xy), and right of it
 *                     the copy's pills (launcher/copy_shapes.h, lib_cs_xy), and right of them the
 *                     status pill's USB sign (launcher/usb_sign.h, lib_usb_xy), and right of it the
 *                     system's icon set (launcher/icons.h, lib_icon_xy), and right of it the
 *                     notification banner's shadow (launcher/shadow.h, lib_sh_xy), and right of it the Package
 *                     Installer's shapes and pictures (launcher/pkg_shapes.h, lib_pkg_xy). Below the first row,
 *                     one slot a title (LIB_SLOT_COLS a row, lib_card_xy): its five square cards
 *                     in a row, one pixel apart: the Home's small and large (focused) cards, the
 *                     Library's grid cover and its lifted (focused) cover, the title page's icon
 *                     (enum lib_card).
 *
 * The shapes, from DESIGN.md at the 1080-line grid (scaled by the screen's height): the Home's
 * cards square, 256 and, focused, 384 (title-card, title-card-focused), with the card radius 20;
 * the Library's covers square, 268 (library-cover) and, focused, 279 (the prototype's lift,
 * scale(1.04): 278.72, to the nearest pixel);
 * the focus ring 4 px wide outside a 6 px gap, its outer radius 28 (DESIGN.md "Focus": "a 4 px
 * mint ring outside a 6 px gap at 28 px radius"). A card's art is the title's icon0.png (square,
 * 512 x 512 in every title seen) scaled to the card, never cut, as the PS5's Home shows it
 * (observed by the author, docs/PS5-ALIGNMENT.md); a picture that is not square is fitted as
 * CSS's `object-fit: cover` (png_cover, centred), the prototype's rule.
 * Coverage of a rounded rectangle per pixel: 4 x 4 samples at the sub-pixel centres, counted in
 * eighths of a pixel (integers, so the CPU copy is exact and the same on every run); the ring
 * is inside the outer shape and outside the inner one. A cover's alpha is multiplied by its
 * coverage (k of 16, rounded); the ring and the card are white with alpha = coverage, coloured
 * by the quad.
 */
#ifndef ARIEL_LAUNCHER_LIBRARY_H
#define ARIEL_LAUNCHER_LIBRARY_H

#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "boot.h"
#include "brand.h"
#include "copy_shapes.h"
#include "icons.h"
#include "shadow.h"
#include "page_shapes.h"
#include "pkg_shapes.h"
#include "pill.h"
#include "prompt.h"
#include "param.h"
#include "place.h"
#include "title_exe.h"
#include "usb_sign.h"
#include "../../system/libs/title_id_rule.h"     /* ARIEL_TITLE_ID_MAX: the runtime's titleId buffer */
#include "png.h"

#define LIB_MAX_TITLES  32
#define LIB_ATLAS_COLS  3u              /* the first row: the ring, the card, the wordmark's column */
#define LIB_SLOT_COLS   3u              /* the titles' slots a row */
#define LIB_TILE_WORDMARK 2u
#define LIB_TILE_COVER  3u
#define LIB_ICON_MAX    (32u << 20)     /* bytes: an icon0.png larger than this is not read */

struct lib_geom {
	unsigned cover, radius;         /* the ring's and the empty card's square tiles: their card's side; the radius */
	unsigned small, large;          /* the Home's square cards: a side, the others' and the focused one's */
	unsigned grid, lift;            /* the Library's square covers: a side, the others' and the focused (lifted) one's */
	unsigned page;                  /* the title page's icon, beside the name in the logo box (step (e1)) */
	unsigned store;                 /* Settings > Storage's cover of a title (home.html .stcov: 192 x 192) */
	unsigned gap, ring_w, ring_r;   /* the ring: gap to the cover, width, outer radius */
	unsigned tile;                  /* cover + 2 * (gap + ring_w): the ring's tile, every tile's side */
	unsigned lines;                 /* the screen's height h: the wordmark's scale (launcher/brand.h) */
};

/* The geometry for a screen h lines tall (DESIGN.md's values at 1080). */
static inline struct lib_geom lib_geom_for(unsigned h)
{
	struct lib_geom g;
	g.cover = 384 * h / 1080;
	g.small = 256 * h / 1080;
	g.large = 384 * h / 1080;
	g.grid = 268 * h / 1080;
	g.lift = (g.grid * 104 + 50) / 100;     /* .lc.focus: scale(1.04), to the nearest pixel (279 at 1080) */
	g.page = 200 * h / 1080;                /* .tp-logo: height 200px, the icon as tall as the logo box */
	g.store = 192 * h / 1080;               /* .stcov: 192 x 192, the card radius */
	g.radius = 20 * h / 1080;
	g.gap = 6 * h / 1080;
	g.ring_w = 4 * h / 1080 ? 4 * h / 1080 : 1;
	g.ring_r = 28 * h / 1080;
	g.tile = g.cover + 2 * (g.gap + g.ring_w);
	g.lines = h;
	return g;
}

struct lib_title {
	char name[PARAM_STR];
	char folder[96];                /* the sub-folder's name */
	char dir[512];                  /* the full path, the title's command argument */
	char id[ARIEL_TITLE_ID_MAX], version[32];       /* param.json's titleId (cut to 63 bytes, the runtime's g_title_id) and contentVersion ("": none) */
	struct copy_place at;           /* where dir led as the name was read (place.h); mnt 0: it changed meanwhile */
	unsigned kept;                  /* 1 + its index in the library before: not read again, its storage does not answer */
	bool ps4;                       /* it cannot run yet: a PS4 package (title_exe.h title_is_ps4), for the page to say */
	bool has_cover;
	char note[128];                 /* why there is no cover (for the log) */
	uint8_t *cover;                 /* small^2 x 4, corners cut; freed by lib_atlas_build */
	uint8_t *large;                 /* large^2 x 4, corners cut; freed by lib_atlas_build */
	uint8_t *grid, *lift;           /* grid^2 and lift^2 x 4, corners cut (NULL: not made); freed by lib_atlas_build */
	uint8_t *page;                  /* page^2 x 4, corners cut (NULL: not made); freed by lib_atlas_build */
	uint8_t *store;                 /* store^2 x 4, corners cut (NULL: not made); freed by lib_atlas_build */
};

struct lib_atlas {
	uint8_t *rgba;                  /* w * h * 4, rows packed */
	unsigned w, h, tiles;
};

static inline void lib_tile_xy(const struct lib_geom *g, unsigned tile, unsigned *x, unsigned *y)
{
	*x = tile % LIB_ATLAS_COLS * g->tile;
	*y = tile / LIB_ATLAS_COLS * g->tile;
}

/* A title's four cards, in their slot's order (the values 0 and 1 are the Home's false / true "large"). */
enum lib_card { LIB_CARD_SMALL, LIB_CARD_LARGE, LIB_CARD_GRID, LIB_CARD_LIFT, LIB_CARD_PAGE, LIB_CARD_STORE,
	        LIB_NCARDS };
static inline unsigned lib_card_side(const struct lib_geom *g, unsigned kind)
{
	const unsigned s[LIB_NCARDS] = { g->small, g->large, g->grid, g->lift, g->page, g->store };
	return s[kind < LIB_NCARDS ? kind : 0];
}

/* A title's slot k (tile LIB_TILE_COVER + k): the corner of its card of that kind (enum lib_card). */
static inline unsigned lib_slot_w(const struct lib_geom *g)
{
	return g->small + 1 + g->large + 1 + g->grid + 1 + g->lift + 1 + g->page + 1 + g->store + 1;
}
static inline void lib_card_xy(const struct lib_geom *g, unsigned k, unsigned kind, unsigned *x, unsigned *y)
{
	unsigned off = 0;
	for (unsigned i = 0; i < kind && i < LIB_NCARDS; i++)
		off += lib_card_side(g, i) + 1;
	*x = k % LIB_SLOT_COLS * lib_slot_w(g) + off;
	*y = g->tile + k / LIB_SLOT_COLS * (g->large + 1);
}

/* Slot k of an atlas (a title kept as it was read before) from slot j of the one before, of the same size. */
static inline void lib_slot_copy(struct lib_atlas *a, unsigned k, const struct lib_atlas *b, unsigned j,
                                 const struct lib_geom *g)
{
	unsigned x, y, ox, oy;
	lib_card_xy(g, k, 0, &x, &y);
	lib_card_xy(g, j, 0, &ox, &oy);
	for (unsigned r = 0; r <= g->large && y + r < a->h && oy + r < b->h; r++)
		memcpy(a->rgba + ((size_t)(y + r) * a->w + x) * 4, b->rgba + ((size_t)(oy + r) * b->w + ox) * 4,
		       (size_t)lib_slot_w(g) * 4);
}

/* A title's greyed Storage card (Settings > Storage, the Delete question with Delete focused; DESIGN.md "Storage": "the
 * cover greys with Delete focused, as a deleted user's avatar"; home.html .uav.gone: filter grayscale(1)
 * brightness(.45)): the Storage card's size, under that card in its slot (2 x store + 1 <= large + 1 at every height:
 * floor(384h / 1080) >= 2 floor(192h / 1080), so the atlas does not grow). Baked by lib_atlas_build_min from the
 * Storage card (lib_gone_px). */
static inline void lib_gone_xy(const struct lib_geom *g, unsigned k, unsigned *x, unsigned *y)
{
	lib_card_xy(g, k, LIB_CARD_STORE, x, y);
	*y += g->store + 1;
}

/* One pixel of the greyed card from the Storage card's (straight alpha, sRGB values as stored): the Filter Effects
 * spec's grayscale(1) matrix row (0.2126, 0.7152, 0.0722) for every channel, then brightness(.45), each to the nearest
 * value; alpha kept (both are colour matrices: alpha untouched, so straight and premultiplied alpha give the same). The
 * space Chromium applies the shorthand in (sRGB values, not linear) is assumed, not measured. */
static inline void lib_gone_px(const uint8_t *in, uint8_t *out)
{
	const double l = 0.2126 * in[0] + 0.7152 * in[1] + 0.0722 * in[2];
	const double v = l * 0.45;
	const uint8_t c = (uint8_t)(v > 255.0 ? 255 : (unsigned)(v + 0.5));
	out[0] = out[1] = out[2] = c;
	out[3] = in[3];
}

/* The boot's lockup (launcher/boot.h), composed and opaque: right of the first row's tiles, at its top. */
static inline void lib_boot_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	*x = LIB_ATLAS_COLS * g->tile;
	*y = 0;
}

/* The prompt's first region in the atlas: tile 2, one row below the wordmark's dot. */
static inline void lib_prompt_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_tile_xy(g, LIB_TILE_WORDMARK, x, y);
	*y += 2 * (brand_h(g->lines) + 1);
}

/* The top bar's pill ends (launcher/pill.h): tile 2, one row below the prompt; the end of a kind and side at
 * pill_end_x() from it. */
static inline void lib_pill_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_prompt_xy(g, x, y);
	*y += prompt_px(g->lines) + 1;
}

/* The title page's shapes (launcher/page_shapes.h): tile 2, one row below the pill ends; shape k at ps_x() from it. */
static inline void lib_ps_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_pill_xy(g, x, y);
	*y += pill_row_h(g->lines) + 1;
}

/* The copy's pills (launcher/copy_shapes.h: Home's chip, the toast): a row of their own right of the boot's lockup,
 * one pixel apart from it, at the atlas's top (tile 2 below the pills is full); shape k at cs_x() from it. */
static inline void lib_cs_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	*x = LIB_ATLAS_COLS * g->tile + boot_box_for(g->lines).w + 1;
	*y = 0;
}

/* The status pill's USB sign (launcher/usb_sign.h: its icon and its dot): a row of their own right of the copy's
 * pills, one pixel apart, at the atlas's top; shape k at usb_x() from it. */
static inline void lib_usb_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_cs_xy(g, x, y);
	*x += cs_row_w(g->lines) + 1;
}

/* The system's icon set (launcher/icons.h): a row of their own right of the USB sign, one pixel apart, at the atlas's
 * top; icon k at icon_x() from it. */
static inline void lib_icon_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_usb_xy(g, x, y);
	*x += usb_row_w(g->lines) + 1;
}

/* The notification banner's shadow (launcher/shadow.h: one region 2 k + 1 px square): a row of its own right of the
 * icon set, one pixel apart, at the atlas's top. */
static inline void lib_sh_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_icon_xy(g, x, y);
	*x += icon_row_w(g->lines) + 1;
}

/* The Package Installer's shapes and its packages' pictures (launcher/pkg_shapes.h): right of the shadow, one pixel apart; region k at
 * pkx_xy() from it. */
static inline void lib_pkg_xy(const struct lib_geom *g, unsigned *x, unsigned *y)
{
	lib_sh_xy(g, x, y);
	*x += nb_sh_side(g->lines) + 1;
}

/* Inside a w x h rounded rectangle of radius r at (px8, py8), in eighths of a pixel from its corner. */
static inline bool lib_inside8(long px8, long py8, long w, long h, long r)
{
	const long W = 8 * w, H = 8 * h, R = 8 * r;
	if (px8 < 0 || py8 < 0 || px8 >= W || py8 >= H)
		return false;
	const long dx = px8 < R ? R - px8 : px8 > W - R ? px8 - (W - R) : 0;
	const long dy = py8 < R ? R - py8 : py8 > H - R ? py8 - (H - R) : 0;
	return dx * dx + dy * dy <= R * R;
}

/* Coverage 0..16 of pixel (x, y) by the w x h rounded rectangle at (ox, oy). */
static inline unsigned lib_cover16(long x, long y, long ox, long oy, long w, long h, long r)
{
	unsigned k = 0;
	for (unsigned j = 0; j < 4; j++)
		for (unsigned i = 0; i < 4; i++)
			k += lib_inside8(8 * (x - ox) + 2 * i + 1, 8 * (y - oy) + 2 * j + 1, w, h, r);
	return k;
}

static inline uint8_t lib_scale16(unsigned v, unsigned k)
{
	return (uint8_t)((v * k + 8) / 16);
}

/* A regular file only, and never waited for: a title's folder may hold a pipe or a device under any name. Looked at
 * before it is opened (a device's open may do something by itself) and again once open. */
static inline void *lib_read(const char *path, size_t max, size_t *len)
{
	struct stat st;
	const int fd = stat(path, &st) || !S_ISREG(st.st_mode) ? -1 : open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	FILE *f = fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) ? NULL : fdopen(fd, "rb");
	if (!f) {
		if (fd >= 0)
			close(fd);
		return NULL;
	}
	void *p = NULL;
	if (fseek(f, 0, SEEK_END) == 0) {
		const long n = ftell(f);
		if (n > 0 && (size_t)n <= max && fseek(f, 0, SEEK_SET) == 0 && (p = malloc((size_t)n + 1))) {
			if (fread(p, 1, (size_t)n, f) != (size_t)n) {
				free(p);
				p = NULL;
			} else {
				((char *)p)[n] = 0;
				*len = (size_t)n;
			}
		}
	}
	fclose(f);
	return p;
}

/* A w x h card's corners cut into its alpha. */
static inline void lib_cut(uint8_t *p, unsigned w, unsigned h, unsigned r)
{
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			uint8_t *q = p + ((size_t)y * w + x) * 4;
			q[3] = lib_scale16(q[3], lib_cover16(x, y, 0, 0, w, h, r));
		}
}

/* t->cover and t->large (malloc'd, their sizes in g) get the card's corners cut into their alpha. */
static inline void lib_cover_finish(struct lib_title *t, const struct lib_geom *g)
{
	lib_cut(t->cover, g->small, g->small, g->radius);
	lib_cut(t->large, g->large, g->large, g->radius);
	if (t->grid)
		lib_cut(t->grid, g->grid, g->grid, g->radius);
	if (t->lift)
		lib_cut(t->lift, g->lift, g->lift, g->radius);
	if (t->page)
		lib_cut(t->page, g->page, g->page, g->radius);
	if (t->store)
		lib_cut(t->store, g->store, g->store, g->radius);
	t->has_cover = true;
}

/* The cards of one title: icon0.png decoded, scaled to each card (object-fit: cover: a square picture is only
 * scaled), corners cut. */
static inline void lib_load_cover(struct lib_title *t, const struct lib_geom *g)
{
	char path[640], err[160] = "";
	snprintf(path, sizeof path, "%s/sce_sys/icon0.png", t->dir);
	size_t len = 0;
	void *buf = lib_read(path, LIB_ICON_MAX, &len);
	if (!buf) {
		snprintf(t->note, sizeof t->note, "no readable sce_sys/icon0.png");
		return;
	}
	struct png_image im;
	const int r = png_decode(buf, len, &im, err, sizeof err);
	free(buf);
	if (r) {
		snprintf(t->note, sizeof t->note, "icon0.png: %s", err);
		return;
	}
	t->cover = malloc((size_t)g->small * g->small * 4);
	t->large = malloc((size_t)g->large * g->large * 4);
	t->grid = malloc((size_t)g->grid * g->grid * 4);
	t->lift = malloc((size_t)g->lift * g->lift * 4);
	t->page = malloc((size_t)g->page * g->page * 4);
	t->store = malloc((size_t)g->store * g->store * 4);
	if (!t->cover || !t->large || !t->grid || !t->lift || !t->page || !t->store) {
		png_free(&im);
		free(t->cover);
		free(t->large);
		free(t->grid);
		free(t->lift);
		free(t->page);
		free(t->store);
		t->cover = t->large = t->grid = t->lift = t->page = t->store = NULL;
		snprintf(t->note, sizeof t->note, "out of memory");
		return;
	}
	png_cover(im.rgba, im.w, im.h, t->cover, g->small, g->small, 50, 50);
	png_cover(im.rgba, im.w, im.h, t->large, g->large, g->large, 50, 50);
	png_cover(im.rgba, im.w, im.h, t->grid, g->grid, g->grid, 50, 50);
	png_cover(im.rgba, im.w, im.h, t->lift, g->lift, g->lift, 50, 50);
	png_cover(im.rgba, im.w, im.h, t->page, g->page, g->page, 50, 50);
	png_cover(im.rgba, im.w, im.h, t->store, g->store, g->store, 50, 50);
	snprintf(t->note, sizeof t->note, "icon0.png %ux%u colour type %u -> %u, %u, %u, %u, %u and %u px", im.w, im.h,
	         im.color_type, g->small, g->large, g->grid, g->lift, g->page, g->store);
	png_free(&im);
	lib_cover_finish(t, g);
}

static inline int lib_cmp(const void *a, const void *b)
{
	const struct lib_title *x = a, *y = b;
	const int c = strcasecmp(x->name, y->name);
	return c ? c : strcmp(x->folder, y->folder);
}

static inline bool lib_is_file(const char *path)
{
	struct stat st;
	return slow_at(path) && !stat(path, &st) && S_ISREG(st.st_mode);
}
/* 1: a file; 0: not there; -1: its storage failed or does not answer (slow_at.h), so nothing is known. */
static inline int lib_file_at(const char *path)
{
	errno = 0;
	return lib_is_file(path) ? 1 : slow_failed(errno) ? -1 : 0;
}

static inline void lib_cover_free(struct lib_title *t)
{
	free(t->cover), free(t->large), free(t->grid), free(t->lift), free(t->page), free(t->store);
	t->cover = t->large = t->grid = t->lift = t->page = t->store = NULL;
	t->has_cover = false;
}

/* Fills t[0..max-1]; returns the count (0 when the folder is missing or empty), -1 on no folder. old: the titles read
 * before (NULL: none): one whose storage does not answer now is listed as it was, its `kept` 1 + its index there (its
 * place, its name; the cover is the caller's). A title never read is not listed until its storage answers. */
static inline int lib_scan_keep(const char *dir, const struct lib_geom *g, struct lib_title *t, unsigned max,
                                const struct lib_title *old, unsigned nold)
{
	DIR *d = opendir(dir);
	if (!d) {
		printf("[library] %s: cannot open the folder\n", dir);
		return -1;
	}
	unsigned n = 0;
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.')
			continue;
		char path[640], base[512];
		if (strlen(e->d_name) >= sizeof(t[0].folder) || (size_t)snprintf(base, sizeof base, "%s/%s", dir, e->d_name) >= sizeof base)
			continue;
		snprintf(path, sizeof path, "%s/%s", base, title_exe_name(base));
		const int eboot = lib_file_at(path);
		snprintf(path, sizeof path, "%s/sce_sys/param.json", base);
		const int json = eboot > 0 ? lib_file_at(path) : eboot;
		unsigned was = 0;
		while (was < nold && strcmp(old[was].folder, e->d_name))
			was++;
		if (json < 0) {
			slow_off();
			if (was < nold && n < max) {
				t[n] = old[was];
				t[n++].kept = was + 1;
			}
			continue;
		}
		if (!eboot || !json) {
			printf("[library] %s: skipped (%s)\n", e->d_name, eboot ? "no sce_sys/param.json" : "no eboot.bin");
			continue;
		}
		if (n == max) {
			printf("[library] %s: skipped (more than %u titles)\n", e->d_name, max);
			continue;
		}
		struct lib_title *x = &t[n];
		memset(x, 0, sizeof(*x));
		memcpy(x->folder, e->d_name, strlen(e->d_name) + 1);
		snprintf(x->dir, sizeof x->dir, "%s", base);
		x->ps4 = title_is_ps4(base);
		copy_place_of(base, &x->at);    /* before the name and after it: the name is that folder's */
		size_t len = 0;
		errno = 0;
		char *js = lib_read(path, 1u << 20, &len), err[200] = "";
		if (!js && slow_failed(errno) && was < nold) {  /* there, but its drive fails: as it was read before */
			slow_off();
			*x = old[was];
			x->kept = was + 1;
			n++;
			continue;
		}
		struct param_info pi;
		const char *name = NULL;
		if (!js)
			snprintf(err, sizeof err, "unreadable");
		else if (!param_parse(js, len, &pi, err, sizeof err)) {
			name = param_name(&pi);
			snprintf(x->id, sizeof x->id, "%.*s", (int)sizeof x->id - 1, pi.title_id);
			snprintf(x->version, sizeof x->version, "%.31s", pi.version);
		}
		free(js);
		snprintf(x->name, sizeof x->name, "%s", name ? name : x->folder);
		lib_load_cover(x, g);
		struct copy_place now;
		errno = 0;
		copy_place_of(base, &now);
		if (!now.mnt && slow_failed(errno)) {   /* it stopped answering in between: nothing of this read is used */
			slow_off();
			lib_cover_free(x);
			if (was < nold) {
				*x = old[was];
				x->kept = was + 1;
				n++;
			}
			continue;
		}
		if (!copy_place_same(&x->at, &now)) {
			printf("[library] %s: its folder changed while it was read\n", x->folder);
			x->at.mnt = 0;
		}
		if (name)
			printf("[library] %s: \"%s\"; %s\n", x->folder, x->name, x->note);
		else
			printf("[library] %s: the folder's name (param.json: %s); %s\n", x->folder,
			       err[0] ? err : "no title name", x->note);
		n++;
		slow_off();
	}
	closedir(d);
	qsort(t, n, sizeof(*t), lib_cmp);
	return (int)n;
}
static inline int lib_scan(const char *dir, const struct lib_geom *g, struct lib_title *t, unsigned max)
{
	return lib_scan_keep(dir, g, t, max, NULL, 0);
}

/* A cheap signature of what lib_scan would list (no cover decoded): per sub-folder its name, whether
 * it qualifies, and the times of its param.json and icon0.png (followed links included), summed so
 * the order of readdir does not matter. The launcher reads the library again when it changes. Each sub-folder's part is
 * kept in now: one whose storage does not answer has the part it had in old (else its name's), so silence is no change. */
#define LIB_SIGS 64
struct lib_sigs { unsigned n; struct { uint64_t name, h; } e[LIB_SIGS]; };
static inline uint64_t lib_signature_keep(const char *dir, const struct lib_sigs *old, struct lib_sigs *now)
{
	now->n = 0;
	DIR *d = opendir(dir);
	if (!d)
		return 0;
	uint64_t sum = 0;
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.')
			continue;
		uint64_t h = 1469598103934665603ull;
		for (const char *c = e->d_name; *c; c++)
			h = (h ^ (uint8_t)*c) * 1099511628211ull;
		const uint64_t name = h;
		bool known = true;
		char p[PATH_MAX + 64];
		struct stat st;
		snprintf(p, sizeof p, "%.3800s/%s", dir, e->d_name);
		const char *const files[] = { title_exe_name(p), "sce_sys/param.json", "sce_sys/icon0.png" };
		for (unsigned k = 0; k < 3 && known; k++) {
			snprintf(p, sizeof p, "%.3800s/%s/%s", dir, e->d_name, files[k]);
			errno = 0;
			const bool there = slow_at(p) && !stat(p, &st) && S_ISREG(st.st_mode);
			known = there || !slow_failed(errno);
			h = (h ^ (there ? (uint64_t)st.st_mtime * 1000003u + (uint64_t)st.st_size : 0x9e37u + k)) * 1099511628211ull;
		}
		slow_off();
		if (!known) {
			h = name;
			for (unsigned k = 0; old && k < old->n; k++)
				if (old->e[k].name == name)
					h = old->e[k].h;
		}
		if (now->n < LIB_SIGS) {
			now->e[now->n].name = name;
			now->e[now->n++].h = h;
		}
		sum += h;
	}
	closedir(d);
	return sum ? sum : 1;
}
static inline uint64_t lib_signature(const char *dir)
{
	struct lib_sigs now;
	return lib_signature_keep(dir, NULL, &now);
}

/* The atlas for n titles (their covers moved in and freed), with room for at least min_tiles tiles
 * (the launcher's texture is made once at its largest, so a library read again fits in it).
 * 0, or -1 when out of memory. */
static inline int lib_atlas_build_min(struct lib_atlas *a, const struct lib_geom *g, struct lib_title *t, unsigned n,
                                      unsigned min_tiles)
{
	a->tiles = LIB_TILE_COVER + n;
	if (a->tiles < min_tiles)
		a->tiles = min_tiles;
	const unsigned slots = a->tiles - LIB_TILE_COVER;
	const unsigned sw = (slots < LIB_SLOT_COLS ? slots : LIB_SLOT_COLS) * lib_slot_w(g);
	const struct boot_box bb = boot_box_for(g->lines);
	/* the first row, the lockup right of it, the copy's pills right of that, the USB sign right of them, the icons
	 * right of it. The tile is checked against cs_row_h, which reads the toast's shape (copy_shapes.h CS_TOAST_L,
	 * unused since the 2026-12-22 commit, kept in the atlas): removing the toast's shapes must change this check too. */
	const unsigned row_w = LIB_ATLAS_COLS * g->tile + bb.w + 1 + cs_row_w(g->lines) + 1 + usb_row_w(g->lines) + 1 +
	                       icon_row_w(g->lines) + 1 + nb_sh_side(g->lines) + 1 + pkx_w(g->lines);
	if (bb.h > g->tile || cs_row_h(g->lines) > g->tile || usb_row_h(g->lines) > g->tile ||
	    icon_row_h(g->lines) > g->tile || nb_sh_side(g->lines) > g->tile || pkx_h(g->lines) > g->tile)
		return -1;
	a->w = row_w > sw ? row_w : sw;
	a->h = g->tile + (slots + LIB_SLOT_COLS - 1) / LIB_SLOT_COLS * (g->large + 1);
	a->rgba = calloc((size_t)a->w * a->h, 4);
	if (!a->rgba)
		return -1;
	unsigned tx, ty;
	/* the boot's lockup, composed in the launcher's theme (Aurora) */
	lib_boot_xy(g, &tx, &ty);
	if (boot_bake(a->rgba, a->w, tx, ty, g->lines, &ui_themes[UI_AURORA])) {
		free(a->rgba);
		a->rgba = NULL;
		return -1;
	}
	/* tile 0: the ring, inside the outer shape and outside the inner one */
	lib_tile_xy(g, 0, &tx, &ty);
	const unsigned inner = g->tile - 2 * g->ring_w, ir = g->ring_r > g->ring_w ? g->ring_r - g->ring_w : 0;
	for (unsigned y = 0; y < g->tile; y++)
		for (unsigned x = 0; x < g->tile; x++) {
			unsigned k = 0;
			for (unsigned j = 0; j < 4; j++)
				for (unsigned i = 0; i < 4; i++) {
					const long px8 = 8 * (long)x + 2 * i + 1, py8 = 8 * (long)y + 2 * j + 1;
					k += lib_inside8(px8, py8, g->tile, g->tile, g->ring_r) &&
					     !lib_inside8(px8 - 8 * (long)g->ring_w, py8 - 8 * (long)g->ring_w, inner, inner, ir);
				}
			uint8_t *p = a->rgba + ((size_t)(ty + y) * a->w + tx + x) * 4;
			p[0] = p[1] = p[2] = 255;
			p[3] = lib_scale16(255, k);
		}
	/* tile 1: the empty card's shape */
	lib_tile_xy(g, 1, &tx, &ty);
	for (unsigned y = 0; y < g->cover; y++)
		for (unsigned x = 0; x < g->cover; x++) {
			uint8_t *p = a->rgba + ((size_t)(ty + y) * a->w + tx + x) * 4;
			p[0] = p[1] = p[2] = 255;
			p[3] = lib_scale16(255, lib_cover16(x, y, 0, 0, g->cover, g->cover, g->radius));
		}
	/* tile 2: the wordmark, its strokes and its dot (launcher/brand.h) */
	lib_tile_xy(g, LIB_TILE_WORDMARK, &tx, &ty);
	if (brand_bake(a->rgba, a->w, tx, ty, g->lines, BRAND_STROKE / 2)) {
		free(a->rgba);
		a->rgba = NULL;
		return -1;
	}
	/* below it: the pad's prompt, its circle's two layers and the four shapes in a row (launcher/prompt.h) */
	lib_prompt_xy(g, &tx, &ty);
	prompt_bake(a->rgba, a->w, tx, ty, g->lines);
	/* below it: the pill ends, two a kind in a row (launcher/pill.h) */
	lib_pill_xy(g, &tx, &ty);
	pill_bake(a->rgba, a->w, tx, ty, g->lines);
	/* below them: the title page's shapes (launcher/page_shapes.h) */
	lib_ps_xy(g, &tx, &ty);
	ps_bake(a->rgba, a->w, tx, ty, g->lines);
	/* right of the lockup: the copy's pills (launcher/copy_shapes.h) */
	lib_cs_xy(g, &tx, &ty);
	cs_bake(a->rgba, a->w, tx, ty, g->lines);
	/* right of them: the USB sign (launcher/usb_sign.h) */
	lib_usb_xy(g, &tx, &ty);
	usb_bake(a->rgba, a->w, tx, ty, g->lines);
	/* right of it: the icon set (launcher/icons.h) */
	lib_icon_xy(g, &tx, &ty);
	icon_bake(a->rgba, a->w, tx, ty, g->lines);
	/* right of it: the banner's shadow (launcher/shadow.h), white at the profile's alpha, the quad's colour black */
	{
		const struct nb_sh sh = nb_sh_for(g->lines);
		uint8_t *q = malloc((size_t)(sh.k + 1) * (size_t)(sh.k + 1));
		if (!q || nb_sh_quad(&sh, q)) {
			free(q);
			free(a->rgba);
			a->rgba = NULL;
			return -1;
		}
		lib_sh_xy(g, &tx, &ty);
		for (int j = 0; j <= 2 * sh.k; j++)
			for (int i = 0; i <= 2 * sh.k; i++) {
				uint8_t *p = a->rgba + ((size_t)(ty + (unsigned)j) * a->w + tx + (unsigned)i) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = nb_sh_texel(q, sh.k, i, j);
			}
		free(q);
	}
	/* right of it: the Package Installer's shapes, its pictures' cells left empty (launcher/pkg_shapes.h) */
	lib_pkg_xy(g, &tx, &ty);
	pkx_bake(a->rgba, a->w, tx, ty, g->lines);
	for (unsigned k = 0; k < n; k++) {
		if (!t[k].has_cover)
			continue;
		const uint8_t *const src[LIB_NCARDS] = { t[k].cover, t[k].large, t[k].grid, t[k].lift, t[k].page,
		                                         t[k].store };
		for (unsigned kind = 0; kind < LIB_NCARDS; kind++) {
			const unsigned side = lib_card_side(g, kind);
			if (!src[kind])
				continue;
			lib_card_xy(g, k, kind, &tx, &ty);
			for (unsigned y = 0; y < side; y++)
				memcpy(a->rgba + ((size_t)(ty + y) * a->w + tx) * 4, src[kind] + (size_t)y * side * 4,
				       (size_t)side * 4);
		}
		if (t[k].store) {       /* the Storage card greyed, under it (lib_gone_xy) */
			lib_gone_xy(g, k, &tx, &ty);
			for (unsigned y = 0; y < g->store; y++)
				for (unsigned x = 0; x < g->store; x++)
					lib_gone_px(t[k].store + ((size_t)y * g->store + x) * 4,
					            a->rgba + ((size_t)(ty + y) * a->w + tx + x) * 4);
		}
		free(t[k].cover);
		free(t[k].large);
		free(t[k].grid);
		free(t[k].lift);
		free(t[k].page);
		free(t[k].store);
		t[k].cover = t[k].large = t[k].grid = t[k].lift = t[k].page = t[k].store = NULL;
	}
	return 0;
}

static inline int lib_atlas_build(struct lib_atlas *a, const struct lib_geom *g, struct lib_title *t, unsigned n)
{
	return lib_atlas_build_min(a, g, t, n, 0);
}

#endif /* ARIEL_LAUNCHER_LIBRARY_H */
