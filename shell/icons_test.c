/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the system's icon set (launcher/icons.h, DESIGN/icons.md), CPU only, run from the repository root
 * (the font for the gallery's names, shell/design/icons.html).
 *
 *   ./shell/icons_test [--png DIR]      (make -C shell check)
 *
 * Every check is a predicate; each control feeds its defect into that same predicate, which must fail.
 *   1. each icon non-empty in its 24 x 24 box: baked at 24 px (4 x 4 samples a pixel, as the atlas), at least
 *      IC_MIN_PX pixels of alpha 128 or more (a 2-unit stroke 12 units long, the shortest line of the set, covers 24
 *      px); nothing outside the box: no sample inside the icon on a 16-a-unit grid over a 4-unit band around it; and
 *      the clear band kept (DESIGN/icons.md: the drawing inside 1.5 .. 22.5 units): no sample inside the icon on the
 *      same grid inside the box with u or v under IC_CLEAR (1.5) or over 24 - IC_CLEAR (controls: ICON_CTL_EMPTY, the
 *      bell draws nothing; ICON_CTL_SHIFT, every icon 3 units right and down; ICON_CTL_NUDGE, every icon 1 unit right
 *      and down, still inside its box but into the clear band)
 *   2. every pair distinct: at 24 px, at least IC_DIFF_MIN pixels whose alphas differ by 128 or more (a 2-unit stroke
 *      4 units long: the least two icons of the set may differ by and still be told apart at 24 px, Ariel's bound)
 *      (control: ICON_CTL_SAME, the trophy drawn as the download)
 *   3. the stroke weight within the set's rule: each icon's declared width (icons.h icon_stroke) is 2 or 2.5, and the
 *      width measured on its strokes is within IC_TOL of it. Measured on a 16-sample-a-unit grid: the exact Euclidean
 *      distance from each inside sample to the nearest outside one, its ridge (samples no lower than their 8
 *      neighbours), the median of the ridge's distances, times 2, over 16. The tolerance's derivation: the inside
 *      edge is off by up to half a sample (1/32 unit) on each side, and the distance is taken to the outside sample's
 *      centre, half a sample past the edge, so a stroke of width w measures between w - 1/16 and w + 2/16; joins and
 *      arcs move the median by less than a sample; IC_TOL = 0.25 unit (4 samples) is twice that sum. The filled star
 *      has no stroke inside its fill: not measured (its edge is the outline star's, measured) (control:
 *      ICON_CTL_HEAVY, the gear's stroke 3 units)
 *   4. the gallery lists the set: shell/design/icons.html's tables have an entry ["<name>", '<paths>' ...] for every
 *      icon of icons.h (control: a name the set does not have, "no-such-icon", looked for the same way)
 * --png DIR: icons-gallery.png (1920 x 1080: every icon, the set's and the ones drawn elsewhere, at 48 and 24 px on
 * the system's ground in ink, its name under it in tide-dim) and icon-<name>.png (one per icon of the set, 96 px on
 * the ground, 160 x 160).
 *
 * The closing line counts the checks as run (every expect, "every control seen" included) and the controls.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "launcher/icons.h"
#include "launcher/home.h"

#define IC_MIN_PX       24
#define IC_DIFF_MIN     8
#define IC_TOL          0.25
#define IC_SPU          16      /* samples a unit for 1 and 3 */
#define IC_BAND         4       /* units around the box for 1 */
#define IC_CLEAR        1.5     /* the clear band inside the box for 1, units (DESIGN/icons.md) */
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */

static int fails, seen, controls, checks;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	checks++;
	fails += !ok;
}
static void control(bool failed, const char *name, const char *why)
{
	printf("        control %s: %s (%s)\n", name, failed ? "seen" : "NOT SEEN", why);
	controls++;
	seen += failed;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n + 1 : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (p)
		((char *)p)[n > 0 ? n : 0] = 0;
	if (len)
		*len = (size_t)n;
	return p;
}

/* icon k at 24 px, alpha only */
static void alpha24(unsigned k, uint8_t *a)
{
	static uint8_t rgba[24 * 24 * 4];
	icon_bake_one(rgba, 24, 0, 0, k, 24, 4, 0);
	for (unsigned i = 0; i < 24 * 24; i++)
		a[i] = rgba[i * 4 + 3];
}

/* 1 */
static bool box_ok(char *why, size_t n)
{
	unsigned empty = 0, spill = 0, banded = 0, fewest = ~0u;
	char first[160] = "";
	for (unsigned k = 0; k < ICON_NKINDS; k++) {
		uint8_t a[24 * 24];
		alpha24(k, a);
		unsigned on = 0;
		for (unsigned i = 0; i < 24 * 24; i++)
			on += a[i] >= 128;
		fewest = on < fewest ? on : fewest;
		if (on < IC_MIN_PX && !empty++ && !first[0])
			snprintf(first, sizeof first, "; %s: %u pixels", icon_names[k], on);
		unsigned out = 0, band = 0;
		const int lo = -IC_BAND * IC_SPU, hi = (24 + IC_BAND) * IC_SPU;
		for (int y = lo; y < hi; y++)
			for (int x = lo; x < hi; x++) {
				const double u = (x + 0.5) / IC_SPU, v = (y + 0.5) / IC_SPU;
				if (x >= 0 && x < 24 * IC_SPU && y >= 0 && y < 24 * IC_SPU) {
					if (u < IC_CLEAR || v < IC_CLEAR || u > 24 - IC_CLEAR || v > 24 - IC_CLEAR)
						band += icon_inside(k, u, v);
					continue;
				}
				out += icon_inside(k, u, v);
			}
		if (out && !spill++ && !first[0])
			snprintf(first, sizeof first, "; %s: %u samples outside its box", icon_names[k], out);
		if (band && !banded++ && !first[0])
			snprintf(first, sizeof first, "; %s: %u samples in the %.1f-unit clear band", icon_names[k], band, IC_CLEAR);
	}
	snprintf(why, n, "%u icons: fewest %u pixels at 24 px (at least %d), %u short, %u past their box, %u into the "
	         "%.1f-unit clear band%s", ICON_NKINDS, fewest, IC_MIN_PX, empty, spill, banded, IC_CLEAR, first);
	return !empty && !spill && !banded;
}

/* 2 */
static bool distinct_ok(char *why, size_t n)
{
	static uint8_t a[ICON_NKINDS][24 * 24];
	for (unsigned k = 0; k < ICON_NKINDS; k++)
		alpha24(k, a[k]);
	unsigned least = ~0u, same = 0, li = 0, lj = 0;
	for (unsigned i = 0; i < ICON_NKINDS; i++)
		for (unsigned j = i + 1; j < ICON_NKINDS; j++) {
			unsigned d = 0;
			for (unsigned p = 0; p < 24 * 24; p++)
				d += abs((int)a[i][p] - (int)a[j][p]) >= 128;
			if (d < least) {
				least = d;
				li = i;
				lj = j;
			}
			same += d < IC_DIFF_MIN;
		}
	snprintf(why, n, "%u pairs: the closest %s and %s, %u pixels apart (at least %d); %u pairs under", ICON_NKINDS *
	         (ICON_NKINDS - 1) / 2, icon_names[li], icon_names[lj], least, IC_DIFF_MIN, same);
	return !same;
}

/* 3: the exact squared Euclidean distance transform (Felzenszwalb and Huttenlocher's lower envelope), one line */
static void edt_1d(const double *f, double *d, unsigned n, int *v, double *z)
{
	int k = 0;
	v[0] = 0;
	z[0] = -1e30;
	z[1] = 1e30;
	for (int q = 1; q < (int)n; q++) {
		double s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (2.0 * q - 2.0 * v[k]);
		while (s <= z[k]) {
			k--;
			s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (2.0 * q - 2.0 * v[k]);
		}
		k++;
		v[k] = q;
		z[k] = s;
		z[k + 1] = 1e30;
	}
	k = 0;
	for (int q = 0; q < (int)n; q++) {
		while (z[k + 1] < q)
			k++;
		d[q] = (double)(q - v[k]) * (q - v[k]) + f[v[k]];
	}
}

#define EN ((24 + 2) * IC_SPU)  /* the grid: the box and one unit a side */
static int cmp_d(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;
	return x < y ? -1 : x > y;
}
static double stroke_of(unsigned k)
{
	static double g[EN * EN], t[EN * EN], f[EN], d[EN], z[EN + 1], ridge[EN * EN];
	static int v[EN];
	for (int y = 0; y < EN; y++)
		for (int x = 0; x < EN; x++)
			g[y * EN + x] = icon_inside(k, (x + 0.5) / IC_SPU - 1, (y + 0.5) / IC_SPU - 1) ? 1e12 : 0;
	for (int x = 0; x < EN; x++) {
		for (int y = 0; y < EN; y++)
			f[y] = g[y * EN + x];
		edt_1d(f, d, EN, v, z);
		for (int y = 0; y < EN; y++)
			t[y * EN + x] = d[y];
	}
	for (int y = 0; y < EN; y++) {
		edt_1d(t + y * EN, d, EN, v, z);
		memcpy(t + y * EN, d, sizeof d);
	}
	unsigned nr = 0;
	for (int y = 1; y < EN - 1; y++)
		for (int x = 1; x < EN - 1; x++) {
			const double c = t[y * EN + x];
			if (c <= 0)
				continue;
			bool top = true;
			for (int j = -1; j <= 1 && top; j++)
				for (int i = -1; i <= 1; i++)
					if (t[(y + j) * EN + x + i] > c) {
						top = false;
						break;
					}
			if (top)
				ridge[nr++] = sqrt(c);
		}
	if (!nr)
		return 0;
	qsort(ridge, nr, sizeof ridge[0], cmp_d);
	return 2.0 * ridge[nr / 2] / IC_SPU;
}
static bool stroke_ok(char *why, size_t n)
{
	unsigned bad = 0;
	size_t at = 0;
	why[0] = 0;
	for (unsigned k = 0; k < ICON_NKINDS; k++) {
		if (icon_is_filled(k))
			continue;
		const double w = stroke_of(k), want = icon_stroke[k];
		const bool rule = want == 2.0 || want == 2.5;
		const bool ok = rule && fabs(w - want) <= IC_TOL;
		bad += !ok;
		if (at < n)
			at += (size_t)snprintf(why + at, n - at, "%s%s %.3f (%.1f)%s", at ? ", " : "", icon_names[k], w, want,
			                       ok ? "" : " BAD");
	}
	if (at < n)
		snprintf(why + at, n - at, "; tolerance %.2f, %u outside", IC_TOL, bad);
	return !bad;
}

/* 4 */
static const char *html;
static bool gallery_ok(const char *extra, char *why, size_t n)
{
	unsigned missing = 0;
	char first[96] = "";
	for (unsigned k = 0; k <= ICON_NKINDS; k++) {
		const char *name = k < ICON_NKINDS ? icon_names[k] : extra;
		if (!name)
			continue;
		char key[96];
		snprintf(key, sizeof key, "[\"%s\", '<", name);
		if (!html || !strstr(html, key)) {
			if (!missing++)
				snprintf(first, sizeof first, "; first missing: %s", name);
		}
	}
	snprintf(why, n, "shell/design/icons.html %s, %u names missing%s", html ? "read" : "NOT READ", missing, first);
	return html && !missing;
}

/* ---- the gallery ---- */

/* An entry: the set's icon k, or a shape drawn elsewhere (page_shapes.h kind, the USB icon, a keyboard icon). */
enum { G_SET, G_PS, G_USB, G_KEY };
struct gent { unsigned src, k; const char *name; };
static const struct gent gallery[] = {
	{ G_SET, ICON_DOWNLOAD, NULL }, { G_SET, ICON_GEAR, NULL }, { G_SET, ICON_TROPHY, NULL },
	{ G_SET, ICON_DOCUMENT, NULL }, { G_SET, ICON_BELL, NULL }, { G_SET, ICON_STAR, NULL },
	{ G_SET, ICON_STAR_FILLED, NULL }, { G_SET, ICON_WARNING, NULL }, { G_SET, ICON_CHECK, NULL },
	{ G_SET, ICON_HOME, NULL }, { G_SET, ICON_CHEVRON_DOWN, NULL },
	{ G_PS, PS_POWER, "power" }, { G_PS, PS_TRI, "play" }, { G_PS, PS_DOTS, "options" }, { G_PS, PS_INFO, "info" },
	{ G_PS, PS_CHEVRON, "chevron-left (crumb)" }, { G_PS, PS_CHEV_L, "chevron-left" },
	{ G_PS, PS_CHEV_R, "chevron-right" }, { G_USB, 0, "usb" },
	{ G_KEY, 0, "key-delete" }, { G_KEY, 1, "key-shift" }, { G_KEY, 2, "key-space" },
};
#define NG (sizeof gallery / sizeof gallery[0])

/* home.html KICON (osk_draw.h oskd_*): viewBox 0 0 36 36, stroke 3, round caps and joins */
static int key_inside(unsigned k, double u, double v)
{
	static const double del[5][2] = { { 12, 8 }, { 30, 8 }, { 30, 28 }, { 12, 28 }, { 4, 18 } };
	static const double shift[7][2] = { { 18, 5 }, { 5, 19 }, { 12, 19 }, { 12, 30 }, { 24, 30 }, { 24, 19 }, { 31, 19 } };
	static const double space[4][2] = { { 5, 15 }, { 5, 23 }, { 31, 23 }, { 31, 15 } };
	double d;
	if (k == 0)
		d = fmin(icon_poly(u, v, del, 5, 1, NULL),
		         fmin(icon_seg(u, v, 17, 14, 25, 22), icon_seg(u, v, 25, 14, 17, 22)));
	else if (k == 1)
		d = icon_poly(u, v, shift, 7, 1, NULL);
	else
		d = icon_poly(u, v, space, 4, 0, NULL);
	return d <= 1.5;
}

/* (fx, fy) in 0..1 of the entry's box */
static int gent_inside(const struct gent *e, double fx, double fy)
{
	switch (e->src) {
	case G_SET: return icon_inside(e->k, fx * ICON_VIEW, fy * ICON_VIEW);
	case G_PS: return ps_inside(e->k, ps_d(e->k), fx * ps_d(e->k), fy * ps_d(e->k));
	case G_USB: return usb_inside(USB_K_ICON, fx * USB_ICON_PX, fy * USB_ICON_PX);
	default: return key_inside(e->k, fx * 36, fy * 36);
	}
}
static const char *gent_name(const struct gent *e) { return e->src == G_SET ? icon_names[e->k] : e->name; }

/* the gallery's atlas: each entry at 24, 48 and 96 px in a row of its own */
#define GA_W (24 + 1 + 48 + 1 + 96)
static uint8_t gatlas[GA_W * 96 * NG * 4];
static void gbake(void)
{
	static const unsigned sz[3] = { 24, 48, 96 }, ox[3] = { 0, 25, 74 };
	for (unsigned e = 0; e < NG; e++)
		for (unsigned s = 0; s < 3; s++) {
			const unsigned px = sz[s];
			for (unsigned y = 0; y < px; y++)
				for (unsigned x = 0; x < px; x++) {
					unsigned c = 0;
					for (unsigned j = 0; j < 4; j++)
						for (unsigned i = 0; i < 4; i++)
							c += (unsigned)gent_inside(&gallery[e], (x + (2 * i + 1) / 8.0) / px,
							                           (y + (2 * j + 1) / 8.0) / px);
					uint8_t *p = gatlas + ((size_t)(e * 96 + y) * GA_W + ox[s] + x) * 4;
					p[0] = p[1] = p[2] = 255;
					p[3] = (uint8_t)((255 * c + 8) / 16);
				}
		}
}

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}
static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	put_be32(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n)
		fwrite(d, 1, n, f);
	uLong crc = crc32(crc32(0L, Z_NULL, 0), (const Bytef *)type, 4);
	if (n)
		crc = crc32(crc, d, n);
	put_be32(h, (uint32_t)crc);
	fwrite(h, 1, 4, f);
}
static void png_write(const char *path, unsigned W, unsigned H, const uint32_t *px)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const uint32_t p = px[(size_t)y * W + x];
			r[1 + x * 3] = (uint8_t)(p >> 16);
			r[2 + x * 3] = (uint8_t)(p >> 8);
			r[3 + x * 3] = (uint8_t)p;
		}
	}
	FILE *f = fopen(path, "wb");
	if (f) {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		fwrite(sig, 1, 8, f);
		uint8_t ihdr[13] = { 0 };
		put_be32(ihdr, W);
		put_be32(ihdr + 4, H);
		ihdr[8] = 8;
		ihdr[9] = 2;
		png_chunk(f, "IHDR", ihdr, 13);
		uLongf zn = compressBound((uLong)H * (W * 3 + 1));
		uint8_t *z = malloc(zn);
		if (z) {
			compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
			png_chunk(f, "IDAT", z, (uint32_t)zn);
		}
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}

#define NQ 4096
static struct ui_quad qf[NQ], qi[NQ];

static bool draw(const struct ui_font *f, const struct ui_list *lf, const struct ui_list *li, unsigned W, unsigned H,
                 uint32_t *px)
{
	const struct ui_image im = { gatlas, GA_W, 96 * NG };
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	return !lf->overflow && !li->overflow && !ui_reference_any(li, NULL, &im, CB, px, W, H, W, NULL, NULL) &&
	       !ui_reference_any(lf, f, NULL, CB, px, W, H, W, NULL, NULL);
}

static void pngs(const char *dir, const struct ui_font *f)
{
	gbake();
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	float ink[4], dim[4];
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	const unsigned W = 1920, H = 1080;
	uint32_t *px = malloc((size_t)W * H * 4);
	if (!px)
		return;
	struct ui_list lf = { qf, 0, NQ, false, 0, 0 }, li = { qi, 0, NQ, false, 0, 0 };
	ui_text(&lf, f, UI_TITLE, 96, 96 + 32, "Ariel's system icons", ink);
	ui_text(&lf, f, UI_LABEL, 96, 96 + 80, "The set (launcher/icons.h)", dim);
	ui_text(&lf, f, UI_LABEL, 96, 616, "Drawn elsewhere (page_shapes.h, usb_sign.h, "
	        "osk_draw.h: kept as they are)", dim);
	/* the set in two rows of 6 and 5, the others in two rows: cells 280 x 220 from (96, 216) and (96, 656) */
	for (unsigned e = 0; e < NG; e++) {
		const bool set = gallery[e].src == G_SET;
		const unsigned i = set ? e : e - ICON_NKINDS, col = i % 6, row = i / 6;
		const int x = 96 + (int)col * 280, y = (set ? 216 : 656) + (int)row * 220;
		ui_image_quad(&li, x, y, 48, 48, 25, e * 96, ink);
		ui_image_quad(&li, x + 48 + 32, y + 12, 24, 24, 0, e * 96, ink);
		ui_text(&lf, f, UI_LABEL, x, y + 48 + 48, gent_name(&gallery[e]), dim);
	}
	char path[512];
	snprintf(path, sizeof path, "%s/icons-gallery.png", dir);
	if (draw(f, &lf, &li, W, H, px))
		png_write(path, W, H, px);
	else
		expect(false, "the gallery's drawing");
	for (unsigned k = 0; k < ICON_NKINDS; k++) {
		struct ui_list l0 = { qf, 0, NQ, false, 0, 0 }, l1 = { qi, 0, NQ, false, 0, 0 };
		ui_image_quad(&l1, 32, 32, 96, 96, 74, k * 96, ink);
		snprintf(path, sizeof path, "%s/icon-%s.png", dir, icon_names[k]);
		if (draw(f, &l0, &l1, 160, 160, px))
			png_write(path, 160, 160, px);
		else
			expect(false, "an icon's drawing");
	}
	free(px);
}

int main(int argc, char **argv)
{
	char what[1400], why[1200];
	html = read_all("shell/design/icons.html", NULL);

	bool ok = box_ok(why, sizeof why);
	snprintf(what, sizeof what, "1. each icon non-empty in its 24 x 24 box: %s", why);
	expect(ok, what);
	icon_ctl = ICON_CTL_EMPTY;
	control(!box_ok(why, sizeof why), "empty (1 with the bell drawing nothing)", why);
	icon_ctl = ICON_CTL_SHIFT;
	control(!box_ok(why, sizeof why), "shift (1 with every icon 3 units right and down)", why);
	icon_ctl = ICON_CTL_NUDGE;
	control(!box_ok(why, sizeof why), "nudge (1 with every icon 1 unit right and down, into the clear band)", why);
	icon_ctl = 0;

	ok = distinct_ok(why, sizeof why);
	snprintf(what, sizeof what, "2. every pair distinct at 24 px: %s", why);
	expect(ok, what);
	icon_ctl = ICON_CTL_SAME;
	control(!distinct_ok(why, sizeof why), "same (2 with the trophy drawn as the download)", why);
	icon_ctl = 0;

	ok = stroke_ok(why, sizeof why);
	snprintf(what, sizeof what, "3. the stroke weight within the set's rule (2 or 2.5 units): %s", why);
	expect(ok, what);
	icon_ctl = ICON_CTL_HEAVY;
	control(!stroke_ok(why, sizeof why), "heavy (3 with the gear's stroke 3 units)", why);
	icon_ctl = 0;

	ok = gallery_ok(NULL, why, sizeof why);
	snprintf(what, sizeof what, "4. the gallery lists every icon of the set: %s", why);
	expect(ok, what);
	control(!gallery_ok("no-such-icon", why, sizeof why), "no-such-icon (4 looking for a name the set lacks)", why);
	expect(seen == controls, "every control seen");

	if (argc == 3 && !strcmp(argv[1], "--png")) {
		size_t al = 0, rl = 0;
		void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
		static struct ui_font font;
		char err[256];
		if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
			fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
			return 1;
		}
		font.atlas = raw;
		printf("== the previews\n");
		pngs(argv[2], &font);
	}
	printf("icons_test: %d checks, %d failed, %d of %d controls seen\n", checks, fails, seen, controls);
	return fails != 0;
}
