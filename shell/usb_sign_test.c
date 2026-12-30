/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the status pill's USB sign and its result toasts (launcher/usb_sign.h; launcher/home.h bar_draw;
 * DESIGN/components.md "Navigation"), CPU only, run from the repository root (the font).
 *
 *   ./shell/usb_sign_test [--png DIR]      (make -C shell check)
 *
 * Fed by the stand-in state (launcher/usb_state_standin.h), the shape the main track's header will have. The
 * expected places are worked out here from the rules (the power button 48 px at the right margin, 8 px to the pill,
 * the pill's 24 px padding, the icon 24, a 4 px gap, the dot 8, 12 px to the clock), not taken from the drawing's own
 * layout functions. Every check is a predicate; each control feeds its defect into that same predicate, which must fail.
 *   1. the shapes (the icon 24 x 24, the dot 8 x 8): 4 x 4 against 16 x 16 samples within 32 + 8 + 1 of 255
 *      (ui_layout_test's tolerance for the page's shapes), points by hand (control: baked one unit lower and right)
 *   2. the icon shows exactly while some slot is SEEN, MOUNTING or SCANNING: every phase alone in every slot, mixed
 *      slots, the turn's flag, and the drawing (the icon's quad in the image list with the sign up, none without)
 *      (control: USB_CTL_DONE_READS, the icon kept on DONE)
 *   3. the toast's line: "3 titles on USB drive 1", "1 title on USB drive 1", "No titles on USB drive 1", "Couldn't
 *      read USB drive 1: unsupported format", "Couldn't read USB drive 1" (no reason); nothing for a drive still read
 *      (control: USB_CTL_PLURAL, "1 titles")
 *   4. results during a title: held, the latest per drive replacing an older one, posted once on return, the oldest
 *      drive first, the next only when the toast is gone; never twice (controls: USB_CTL_SHOW_TWICE, shown twice;
 *      USB_CTL_DROP_IN_TITLE, lost)
 *   5. the sign's place at 1920 x 1080 and 2560 x 1080: the icon's and the dot's quads at the rules' places, inside
 *      the pill, clear of the clock's glyphs, of the power button and of the tabs' pill (control: USB_CTL_OVER_CLOCK,
 *      the clock left where it was without the sign)
 *   6. the dot's pulse: 2048 at the sign's start, USB_DOT_LO half a pulse later, 2048 a pulse later; steady 2048 with
 *      reduced motion; the dot's middle pixel differs between its brightest and its dimmest drawing (control: the
 *      pulse asked of reduced motion)
 *   7. a result already there at the launcher's first turn (USB drive 8 done, USB drive 2 failed) posts nothing, on
 *      that turn or later; a later change of the same drive posts once (control: USB_CTL_START_RESULT, the start's
 *      results posted)
 *   8. a drive read with its packages still being counted waits for the count; one post per mount; a failure, a drive that left
 *      and the other drives do not wait (controls: USB_CTL_NO_WAIT; USB_CTL_KNOWN_POSTS, a count known anew told again)
 *   9. the wait is at most USB_PACKS_NS of the system screens' turns, then the titles alone (control: USB_CTL_WAIT_EVER)
 * --png DIR: previews at both widths (home-usb-bright-<w>, home-usb-dim-<w>; the results as the notification banner,
 * launcher/notif_draw.h: banner-3-titles-<w>, banner-1-title-<w>, banner-failed-<w>).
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

#include "launcher/home.h"

#define H 1080
#define WMAX 2560
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */

static int fails, seen, controls;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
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
	void *p = malloc(n > 0 ? (size_t)n : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (len)
		*len = (size_t)n;
	return p;
}

static struct ui_font font;
static struct lib_geom geom;
static struct ui_image img;
static struct title t[2];
static struct settings NS;
#define NQ 16384

struct scr { struct layers L; struct ui_list top; struct ui_quad *q; unsigned w; };

/* The screen of s on a w x H screen: its lists (scene_boot, as the launcher builds them). */
static void build(const struct state *s, unsigned w, struct scr *o)
{
	if (!o->q && !(o->q = calloc(5 * NQ, sizeof *o->q))) {
		expect(false, "memory");
		exit(1);
	}
	struct ui_quad *q = o->q;
	o->L = (struct layers){ { q, 0, NQ, false, 0, 0 }, { q + NQ, 0, NQ, false, 0, 0 }, { q + 2 * NQ, 0, NQ, false, 0, 0 },
	                        { q + 3 * NQ, 0, NQ, false, 0, 0 } };
	o->top = (struct ui_list){ q + 4 * NQ, 0, NQ, false, 0, 0 };
	o->w = w;
	scene_boot(&o->L, &o->top, &font, &geom, w, H, t, 2, s, &ui_themes[UI_AURORA]);
}
/* Its pixels (opaque, the launcher's ground under it; no backdrop in these states). */
static void raster(const struct scr *o, uint32_t *px)
{
	const unsigned W = o->w;
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (o->L.under.overflow || o->L.img.overflow || o->L.over.overflow || o->top.overflow ||
	    ui_reference_any(&o->L.under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* s's quads at (x, base) in style, in order (shell/ui_layout_test.c has_text); *box their union when found. */
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s, int box[4])
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n) {
			if (box) {
				box[0] = box[1] = 1 << 30;
				box[2] = box[3] = -(1 << 30);
				for (unsigned j = 0; j < want.n; j++) {
					box[0] = w[j].x < box[0] ? w[j].x : box[0];
					box[1] = w[j].y < box[1] ? w[j].y : box[1];
					box[2] = w[j].x + w[j].w > box[2] ? w[j].x + w[j].w : box[2];
					box[3] = w[j].y + w[j].h > box[3] ? w[j].y + w[j].h : box[3];
				}
			}
			return true;
		}
	}
	return false;
}
/* The quads of l at the atlas texel (u, v), their count; *box the last one's (x0, y0, x1, y1). */
static unsigned quads_uv(const struct ui_list *l, unsigned u, unsigned v, int box[4])
{
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].u == u && l->q[i].v == v) {
			n++;
			if (box) {
				box[0] = l->q[i].x;
				box[1] = l->q[i].y;
				box[2] = l->q[i].x + l->q[i].w;
				box[3] = l->q[i].y + l->q[i].h;
			}
		}
	return n;
}
static bool apart(const int a[4], const int b[4])
{
	return a[2] <= b[0] || b[2] <= a[0] || a[3] <= b[1] || b[3] <= a[1];
}
static bool within(const int in[4], const int out[4])
{
	return in[0] >= out[0] && in[1] >= out[1] && in[2] <= out[2] && in[3] <= out[3];
}

static struct state base_state(bool usb, unsigned a)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &NS, .move_e = 1.0f, .usb_on = usb, .usb_a = a };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}

/* ---- PNG previews ---- */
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
static void preview(const char *dir, const char *name, unsigned W, const uint32_t *px)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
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
	char path[512];
	snprintf(path, sizeof path, "%s/%s-%u.png", dir, name, W);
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
		compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
		png_chunk(f, "IDAT", z, (uint32_t)zn);
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}

/* 1: the shapes baked (4 x 4, moved by shift units) against 16 x 16 at their place; points by hand. */
static bool shapes_ok(double shift, char *why, size_t n)
{
	const unsigned rw = usb_row_w(H), rh = usb_row_h(H);
	const size_t sz = (size_t)rw * rh * 4;
	uint8_t *mine = calloc(sz, 1), *fine = calloc(sz, 1);
	if (!mine || !fine)
		return false;
	usb_bake_n(mine, rw, 0, 0, H, shift, 4);
	usb_bake_n(fine, rw, 0, 0, H, 0, 16);
	const int TOL = 32 + 8 + 1;
#define UA(im, k, x, y) ((int)(im)[((size_t)(y) * rw + usb_x(k, H) + (x)) * 4 + 3])
	int worst = 0, out = 0;
	for (unsigned k = 0; k < USB_NKINDS; k++) {
		int mx = 0;
		for (unsigned y = 0; y < usb_px(k, H); y++)
			for (unsigned x = 0; x < usb_px(k, H); x++) {
				const int d = abs(UA(mine, k, x, y) - UA(fine, k, x, y));
				mx = d > mx ? d : mx;
			}
		worst = mx > worst ? mx : worst;
		out += mx > TOL;
	}
	/* by hand: the connector's top stroke (y 2..4) at its middle, inside it (the hole) at (9, 7) under a contact,
	 * a contact at (10, 5); the body's left stroke (x 5..7) at its middle row, the body's inside empty
	 * at its centre; the corner (0, 0) empty; the dot full at its centre, empty at its corner */
	const bool hand = UA(mine, USB_K_ICON, 12, 2) == 255 && UA(mine, USB_K_ICON, 9, 7) == 0 &&
	                  UA(mine, USB_K_ICON, 10, 5) == 255 && UA(mine, USB_K_ICON, 5, 15) == 255 &&
	                  UA(mine, USB_K_ICON, 12, 15) == 0 && UA(mine, USB_K_ICON, 0, 0) == 0 &&
	                  UA(mine, USB_K_DOT, 3, 3) == 255 && UA(mine, USB_K_DOT, 0, 0) == 0 &&
	                  usb_px(USB_K_ICON, H) == 24 && usb_px(USB_K_DOT, H) == 8;
#undef UA
	free(mine);
	free(fine);
	snprintf(why, n, "largest %d/255 (tolerance %d), %d of %d shapes out, points by hand %d", worst, TOL, out,
	         USB_NKINDS, hand);
	return !out && hand;
}

/* 2: the icon exactly while some slot is being read. */
static bool shows_ok(const struct scr *on, const struct scr *off, char *why, size_t n)
{
	static const enum usb_phase ph[] = { USB_PHASE_NONE, USB_PHASE_SEEN, USB_PHASE_MOUNTING, USB_PHASE_SCANNING,
	                                     USB_PHASE_DONE, USB_PHASE_FAILED };
	unsigned wrong = 0, turns = 0;
	for (unsigned slot = 0; slot < USB_SLOTS; slot++)
		for (unsigned k = 0; k < 6; k++) {
			struct usb_state s;
			memset(&s, 0, sizeof s);
			s.drive[slot].phase = ph[k];
			const bool want = ph[k] == USB_PHASE_SEEN || ph[k] == USB_PHASE_MOUNTING || ph[k] == USB_PHASE_SCANNING;
			wrong += usb_any_reading(&s) != want;
			struct usb_sign u;
			memset(&u, 0, sizeof u);
			char line[USB_TOAST_MAX];
			usb_sign_turn(&u, &s, false, false, 1000, line, sizeof line);
			turns += u.on != want;
		}
	/* mixed: one drive done, another scanning (on); one done, one failed (off) */
	struct usb_state m;
	memset(&m, 0, sizeof m);
	m.drive[0].phase = USB_PHASE_DONE;
	m.drive[5].phase = USB_PHASE_SCANNING;
	wrong += !usb_any_reading(&m);
	m.drive[5].phase = USB_PHASE_FAILED;
	wrong += usb_any_reading(&m);
	unsigned ux, uy;
	lib_usb_xy(&geom, &ux, &uy);
	const unsigned icon_on = quads_uv(&on->L.img, ux + usb_x(USB_K_ICON, H), uy, NULL),
	               icon_off = quads_uv(&off->L.img, ux + usb_x(USB_K_ICON, H), uy, NULL);
	snprintf(why, n, "%u wrong of %u phases (and mixed), the turn's flag wrong %u, icon quads with the sign %u, "
	         "without %u", wrong, USB_SLOTS * 6, turns, icon_on, icon_off);
	return !wrong && !turns && icon_on == 1 && icon_off == 0;
}

/* 3: the toasts' lines. */
static bool texts_ok(char *why, size_t n)
{
	static const struct { enum usb_phase p; unsigned titles; const char *reason, *want; } c[] = {
		{ USB_PHASE_DONE, 3, "", "3 titles on USB drive 1" },
		{ USB_PHASE_DONE, 1, "", "1 title on USB drive 1" },
		{ USB_PHASE_DONE, 0, "", "No titles on USB drive 1" },
		{ USB_PHASE_FAILED, 0, "unsupported format", "Couldn't read USB drive 1: unsupported format" },
		{ USB_PHASE_FAILED, 0, "", "Couldn't read USB drive 1" },
	};
	unsigned bad = 0;
	char first_bad[USB_TOAST_MAX] = "";
	for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
		struct usb_drive d = { .phase = c[i].p, .titles = c[i].titles };
		snprintf(d.name, sizeof d.name, "USB drive 1");
		snprintf(d.reason, sizeof d.reason, "%s", c[i].reason);
		char out[USB_TOAST_MAX] = "";
		if (!usb_toast_text(&d, out, sizeof out) || strcmp(out, c[i].want)) {
			if (!bad++)
				snprintf(first_bad, sizeof first_bad, "%s", out);
		}
	}
	struct usb_drive r = { .phase = USB_PHASE_SCANNING };
	char out[USB_TOAST_MAX];
	const bool none = !usb_toast_text(&r, out, sizeof out);
	snprintf(why, n, "%u of 5 lines wrong%s%s%s, none for a drive read %d", bad, bad ? " (first: \"" : "", first_bad,
	         bad ? "\")" : "", none);
	return !bad && none;
}

/* 4: results during a title held and posted once on return. */
static bool held_ok(char *why, size_t n)
{
	struct usb_sign u;
	memset(&u, 0, sizeof u);
	struct usb_state s;
	memset(&s, 0, sizeof s);
	char line[USB_TOAST_MAX], got[8][USB_TOAST_MAX];
	unsigned posts = 0, in_title = 0;
	uint64_t now = 1000000000ull;
#define TURN(title, up)                                                                         \
	do {                                                                                    \
		if (usb_sign_turn(&u, &s, (title), (up), now, line, sizeof line)) {            \
			if (title)                                                              \
				in_title++;                                                     \
			if (posts < 8)                                                          \
				snprintf(got[posts], sizeof got[posts], "%s", line);            \
			posts++;                                                                \
		}                                                                               \
		now += 16000000ull;                                                             \
	} while (0)
	/* a title in front: drive 0 read, then 3 titles; read again, then it fails (the latest replaces the older);
	 * drive 2 read later, 1 title */
	s.drive[0] = (struct usb_drive){ USB_PHASE_SCANNING, "USB drive 1", 0, "", 10 };
	TURN(true, false);
	s.drive[0] = (struct usb_drive){ USB_PHASE_DONE, "USB drive 1", 3, "", 20 };
	TURN(true, false);
	TURN(true, false);
	s.drive[0] = (struct usb_drive){ USB_PHASE_MOUNTING, "USB drive 1", 0, "", 30 };
	TURN(true, false);
	s.drive[0] = (struct usb_drive){ USB_PHASE_FAILED, "USB drive 1", 0, "unsupported format", 40 };
	TURN(true, false);
	s.drive[2] = (struct usb_drive){ USB_PHASE_DONE, "USB drive 3", 1, "", 50 };
	TURN(true, false);
	const unsigned during = posts;
	/* back on the system screens: the first result posted, the second waits for the toast, then posted */
	TURN(false, false);
	const unsigned after_first = posts;
	TURN(false, true);
	TURN(false, true);
	const unsigned while_up = posts;
	TURN(false, false);
	for (unsigned i = 0; i < 20; i++)
		TURN(false, false);
	/* the same state again on later turns: no new post; a new reading of drive 0 posts again */
	const unsigned settled = posts;
	s.drive[0] = (struct usb_drive){ USB_PHASE_DONE, "USB drive 1", 0, "", 60 };
	TURN(false, false);
	TURN(false, false);
#undef TURN
	const bool ok = during == 0 && after_first == 1 && while_up == 1 && settled == 2 && posts == 3 && !in_title &&
	                !strcmp(got[0], "Couldn't read USB drive 1: unsupported format") &&
	                !strcmp(got[1], "1 title on USB drive 3") && !strcmp(got[2], "No titles on USB drive 1");
	snprintf(why, n, "posts under the title %u, at the return %u, while the toast is up %u, settled %u, in all %u: "
	         "\"%s\", \"%s\", \"%s\"", during, after_first, while_up, settled, posts, posts > 0 ? got[0] : "",
	         posts > 1 ? got[1] : "", posts > 2 ? got[2] : "");
	return ok;
}

/* 7: the results there at the first turn: no toast; a later one: one. */
static bool start_ok(char *why, size_t n)
{
	struct usb_sign u;
	memset(&u, 0, sizeof u);
	struct usb_state s;
	memset(&s, 0, sizeof s);
	s.drive[7] = (struct usb_drive){ USB_PHASE_DONE, "USB drive 8", 4, "", 10 };
	s.drive[1] = (struct usb_drive){ USB_PHASE_FAILED, "USB drive 2", 0, "unsupported format", 11 };
	char line[USB_TOAST_MAX], last[USB_TOAST_MAX] = "";
	unsigned at_start = 0, later = 0;
	uint64_t now = 1000000000ull;
	for (unsigned i = 0; i < 10; i++, now += 16000000ull)
		at_start += usb_sign_turn(&u, &s, false, false, now, line, sizeof line);
	s.drive[7] = (struct usb_drive){ USB_PHASE_DONE, "USB drive 8", 5, "", 20 };
	for (unsigned i = 0; i < 10; i++, now += 16000000ull)
		if (usb_sign_turn(&u, &s, false, false, now, line, sizeof line)) {
			later++;
			snprintf(last, sizeof last, "%s", line);
		}
	snprintf(why, n, "posts for the start's results %u, for a later change %u (\"%s\")", at_start, later, last);
	return !at_start && later == 1 && !strcmp(last, "5 titles on USB drive 8");
}

/* 5: the sign's place at width W, from the rules. */
static bool place_ok(const struct scr *o, char *why, size_t n)
{
	const int ox = ((int)o->w - 1920) / 2;
	const int pwr_x = 1920 - 96 - 48, pill_x1 = pwr_x - 8;
	const int tw = ui_text_width(&font, UI_LABEL, "21:40");
	const int pill_x0 = pill_x1 - (24 + 24 + 4 + 8 + 12 + tw + 24);
	const int icon_x = pill_x0 + 24, dot_x = icon_x + 24 + 4, clock_x = dot_x + 8 + 12;
	const int base = ui_baseline(&font, UI_LABEL, 50 + 6);
	unsigned ux, uy;
	lib_usb_xy(&geom, &ux, &uy);
	int ib[4] = { 0 }, db[4] = { 0 }, cb[4] = { 0 };
	const unsigned ni = quads_uv(&o->L.img, ux + usb_x(USB_K_ICON, H), uy, ib),
	               nd = quads_uv(&o->L.img, ux + usb_x(USB_K_DOT, H), uy, db);
	const bool at = ni == 1 && nd == 1 && ib[0] == ox + icon_x && ib[1] == 62 && ib[2] - ib[0] == 24 &&
	                ib[3] - ib[1] == 24 && db[0] == ox + dot_x && db[1] == 70 && db[2] - db[0] == 8 && db[3] - db[1] == 8;
	/* the clock's glyphs as drawn (wherever they are in the bar's band) */
	bool clock = false;
	for (int x = ox + pill_x0; x < ox + pill_x1 && !clock; x++)
		clock = has_text(&o->L.over, UI_LABEL, x, base, "21:40", cb);
	const bool clock_at = clock && has_text(&o->L.over, UI_LABEL, ox + clock_x, base, "21:40", NULL);
	const int pill[4] = { ox + pill_x0, 50, ox + pill_x1, 98 }, pwr[4] = { ox + pwr_x, 50, ox + pwr_x + 48, 98 };
	const struct bar_pos bp = bar_pos(&font, "21:40");
	const int tabs[4] = { ox + UI_BAR_X, UI_BAR_Y, ox + UI_BAR_X + bp.bar_w, UI_BAR_Y + 64 };
	const bool clear = clock && apart(ib, cb) && apart(db, cb) && apart(ib, pwr) && apart(db, pwr) &&
	                   apart(pill, pwr) && apart(pill, tabs) && within(ib, pill) && within(db, pill) && within(cb, pill);
	snprintf(why, n, "%u x %u: icon at (%d, %d) %dx%d, dot at (%d, %d) %dx%d, want (%d, 62) and (%d, 70); the clock at "
	         "x %d..%d (want from %d) %d; the pill %d..%d, the power button %d..%d, the tabs end %d; clear %d",
	         o->w, H, ib[0], ib[1], ib[2] - ib[0], ib[3] - ib[1], db[0], db[1], db[2] - db[0], db[3] - db[1],
	         ox + icon_x, ox + dot_x, cb[0], cb[2], ox + clock_x, clock_at, pill[0], pill[2], pwr[0], pwr[2], tabs[2],
	         clear);
	return at && clock_at && clear;
}

/* 6: the pulse. reduced: what the drawing is asked (the control asks the pulse of reduced motion). */
static bool pulse_ok(bool reduced_for_pulse, const uint32_t *bright, const uint32_t *dim, unsigned W, char *why, size_t n)
{
	const uint64_t t0 = 5000000000ull, ms = 1000000ull;
	const unsigned a0 = usb_dot_a(t0, t0, reduced_for_pulse), a1 = usb_dot_a(t0 + 700 * ms, t0, reduced_for_pulse),
	               a2 = usb_dot_a(t0 + 1400 * ms, t0, reduced_for_pulse),
	               a3 = usb_dot_a(t0 + 350 * ms, t0, reduced_for_pulse);
	const unsigned r1 = usb_dot_a(t0 + 700 * ms, t0, true), r3 = usb_dot_a(t0 + 350 * ms, t0, true);
	const int ox = ((int)W - 1920) / 2, tw = ui_text_width(&font, UI_LABEL, "21:40");
	const int dot_x = 1920 - 96 - 48 - 8 - (24 + 24 + 4 + 8 + 12 + tw + 24) + 24 + 28;
	const size_t mid = (size_t)(70 + 4) * W + (size_t)(ox + dot_x + 4);
	const bool px = bright[mid] != dim[mid];
	/* a3: a quarter pulse, halfway: (2048 + 614) / 2 = 1331 */
	snprintf(why, n, "k/2048 at 0, 350, 700, 1400 ms: %u, %u, %u, %u (want 2048, 1331, %d, 2048); reduced %u, %u; the "
	         "dot's middle 0x%08x bright, 0x%08x dim", a0, a3, a1, a2, USB_DOT_LO, r1, r3, bright[mid], dim[mid]);
	return a0 == 2048 && a1 == USB_DOT_LO && a2 == 2048 && a3 == 1331 && r1 == 2048 && r3 == 2048 && px;
}

/* The pop-up of text (type, the system's) as the launcher lays it out (a post to a launcher/notify.h store,
 * nb_layout_system), at rest, into s; NULL: none. */
static void banner_of(struct state *s, unsigned w, unsigned type, const char *text)
{
	static struct notif_store st;
	static struct nb_box b;
	notif_init(&st, NOTIF_DISPLAY_MS);
	if (text)
		notif_post(&st, type, NOTIF_RESULT, 0, NULL, notif_type_name(type), text, 5000000000ull);
	s->nb = text && nb_layout_system(&font, w, H, &st, NULL, 0, &b) ? &b : NULL;
	s->nb_gen++;
	s->nb_a = s->nb ? 2048u : 0;
	s->nb_dx = 0;
}

/* 8, 9: with the Package Installer, its counts given as launcher.c usb_turn gives them. A turn: 16 ms. */
struct pw { struct usb_sign u; struct usb_state s; struct usb_packs p; uint64_t now; unsigned posts; int slot[8]; unsigned titles[8]; double at[8]; };
static void pw_turns(struct pw *w, unsigned n, bool title)
{
	char line[USB_TOAST_MAX];
	for (unsigned i = 0; i < n; i++, w->now += 16000000ull) {
		int slot;
		unsigned titles;
		if (usb_sign_turn_packs(&w->u, &w->s, &w->p, title, false, w->now, &slot, &titles, line, sizeof line) && w->posts < 8) {
			w->slot[w->posts] = slot;
			w->titles[w->posts] = titles;
			w->at[w->posts++] = (double)w->now / 1e9;
		}
	}
}
static struct usb_drive pw_drive(unsigned k, enum usb_phase p, unsigned titles, uint64_t at)
{
	struct usb_drive d = { .phase = p, .titles = titles, .change_ns = at };
	snprintf(d.name, sizeof d.name, "USB drive %u", k + 1);
	return d;
}
static bool packs_ok(char *why, size_t n)
{
	static struct pw w;
	memset(&w, 0, sizeof w);
	w.now = 1000000000ull;
	pw_turns(&w, 2, false);
	w.s.drive[0] = pw_drive(0, USB_PHASE_DONE, 3, 100);       /* its packages not counted yet: it waits */
	pw_turns(&w, 60, false);
	const unsigned early = w.posts;
	w.s.drive[2] = pw_drive(2, USB_PHASE_FAILED, 0, 200);     /* a failure behind it does not */
	pw_turns(&w, 2, false);
	const bool failed = w.posts == early + 1 && w.slot[early] == -1;
	w.p.s[0].known = true;
	w.p.s[0].n = 11;
	pw_turns(&w, 60, false);
	const bool both = w.posts == early + 2 && w.slot[early + 1] == 0 && w.titles[early + 1] == 3;
	/* a title: every count known anew, which is no new drive */
	w.p.s[0].known = false;
	pw_turns(&w, 30, true);
	pw_turns(&w, 30, false);
	w.p.s[0].known = true;
	pw_turns(&w, 60, false);
	const unsigned after = w.posts;
	w.p.s[0].known = false;                                   /* taken out, and in again: another arrival, one more */
	w.s.drive[0] = pw_drive(0, USB_PHASE_NONE, 0, 300);
	pw_turns(&w, 2, false);
	w.s.drive[0] = pw_drive(0, USB_PHASE_DONE, 3, 400);
	pw_turns(&w, 2, false);
	w.p.s[0].known = true;
	pw_turns(&w, 60, false);
	snprintf(why, n, "posts before the count %u, the failure at once %d, then one with its 3 titles %d; after a title's end %u in all, plugged in again %u", early, failed, both,
	         after, w.posts);
	return !early && failed && both && after == 2 && w.posts == 3;
}
static bool bound_ok(char *why, size_t n)
{
	static struct pw w;
	memset(&w, 0, sizeof w);
	w.now = 1000000000ull;
	pw_turns(&w, 2, false);
	const double t0 = (double)w.now / 1e9;
	w.s.drive[4] = pw_drive(4, USB_PHASE_DONE, 0, 100);       /* never counted */
	pw_turns(&w, 100, false);
	w.now += 3600ull * 1000000000ull;                         /* an hour under a title: no wait of the screens' */
	pw_turns(&w, 2, false);
	const unsigned early = w.posts;
	pw_turns(&w, 300, false);
	const double waited = w.posts ? w.at[0] - t0 - 3600 : -1;
	w.p.s[4].known = true;                                    /* counted at last: nothing more is said of this mount */
	w.p.s[4].n = 5;
	pw_turns(&w, 60, false);
	snprintf(why, n, "posts before the bound %u, then one after %.2f s of the screens' turns, %u in all", early, waited, w.posts);
	return !early && w.posts == 1 && waited > 4.7 && waited < 5.1;
}

int main(int argc, char **argv)
{
	size_t al = 0, rl = 0;
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	char err[256];
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	geom = lib_geom_for(H);
	struct lib_atlas at;
	if (lib_atlas_build(&at, &geom, NULL, 0))
		return 1;
	img = (struct ui_image){ at.rgba, at.w, at.h };
	memset(t, 0, sizeof t);
	static const char *const names[2] = { "Astro Bot", "Sample" };
	for (unsigned i = 0; i < 2; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", names[i]);
		snprintf(t[i].dir, sizeof t[i].dir, "/user/app/PPSA0000%u", i + 1);
		snprintf(t[i].facts, sizeof t[i].facts, "PPSA0000%u   \xc2\xb7   Ready", i + 1);
		t[i].game = true;
		t[i].tile = -1;
		t[i].size_state = SIZE_DONE;
	}
	struct sys_facts NF;
	memset(&NF, 0, sizeof NF);
	settings_build(&NF, &NS);

	uint32_t *pa = malloc((size_t)WMAX * H * 4), *pb = malloc((size_t)WMAX * H * 4);
	static struct scr A, B;
	if (!pa || !pb)
		return 1;
	struct state s;
	char what[700], why[600];
	static const unsigned widths[2] = { 1920, 2560 };

	/* 1 */
	{
		const bool ok = shapes_ok(0, why, sizeof why);
		snprintf(what, sizeof what, "1. the shapes: %s", why);
		expect(ok, what);
		control(!shapes_ok(1, why, sizeof why), "shapes-moved (1 baked one unit lower and right)", why);
	}
	/* 2 */
	{
		s = base_state(true, 2048);
		build(&s, 1920, &A);
		s = base_state(false, 0);
		build(&s, 1920, &B);
		const bool ok = shows_ok(&A, &B, why, sizeof why);
		snprintf(what, sizeof what, "2. the icon while a drive is read: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_DONE_READS;
		control(!shows_ok(&A, &B, why, sizeof why), "done-reads (2 with DONE counted as read, USB_CTL_DONE_READS)", why);
		usb_sign_ctl = 0;
	}
	/* 3 */
	{
		const bool ok = texts_ok(why, sizeof why);
		snprintf(what, sizeof what, "3. the toasts' lines: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_PLURAL;
		control(!texts_ok(why, sizeof why), "plural (3 with the plural for any count, USB_CTL_PLURAL)", why);
		usb_sign_ctl = 0;
	}
	/* 4 */
	{
		const bool ok = held_ok(why, sizeof why);
		snprintf(what, sizeof what, "4. results during a title: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_SHOW_TWICE;
		control(!held_ok(why, sizeof why), "show-twice (4 with a result kept after its post, USB_CTL_SHOW_TWICE)", why);
		usb_sign_ctl = USB_CTL_DROP_IN_TITLE;
		control(!held_ok(why, sizeof why), "drop-in-title (4 with a result under a title lost, USB_CTL_DROP_IN_TITLE)",
		        why);
		usb_sign_ctl = 0;
	}
	/* 5 */
	for (unsigned k = 0; k < 2; k++) {
		s = base_state(true, 2048);
		build(&s, widths[k], &A);
		const bool ok = place_ok(&A, why, sizeof why);
		snprintf(what, sizeof what, "5. the sign's place: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_OVER_CLOCK;
		build(&s, widths[k], &B);
		control(!place_ok(&B, why, sizeof why), "over-clock (5 with the clock not moved for the sign, USB_CTL_OVER_CLOCK)",
		        why);
		usb_sign_ctl = 0;
	}
	/* 6 */
	{
		s = base_state(true, 2048);
		build(&s, 1920, &A);
		raster(&A, pa);
		s = base_state(true, USB_DOT_LO);
		build(&s, 1920, &B);
		raster(&B, pb);
		const bool ok = pulse_ok(false, pa, pb, 1920, why, sizeof why);
		snprintf(what, sizeof what, "6. the dot's pulse: %s", why);
		expect(ok, what);
		control(!pulse_ok(true, pa, pb, 1920, why, sizeof why), "pulse-reduced (6 asking the pulse of reduced motion)",
		        why);
	}

	/* 7 */
	{
		const bool ok = start_ok(why, sizeof why);
		snprintf(what, sizeof what, "7. results there at the start: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_START_RESULT;
		control(!start_ok(why, sizeof why), "start-result (7 with the start's results posted, USB_CTL_START_RESULT)",
		        why);
		usb_sign_ctl = 0;
	}

	/* 8 */
	{
		const bool ok = packs_ok(why, sizeof why);
		snprintf(what, sizeof what, "8. one pop-up a drive, its packages counted: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_NO_WAIT;
		control(!packs_ok(why, sizeof why), "no-wait (8 with the result posted before the count, USB_CTL_NO_WAIT)", why);
		usb_sign_ctl = USB_CTL_KNOWN_POSTS;
		control(!packs_ok(why, sizeof why), "known-posts (8 with a count known anew taken for a drive, USB_CTL_KNOWN_POSTS)", why);
		usb_sign_ctl = 0;
	}
	/* 9 */
	{
		const bool ok = bound_ok(why, sizeof why);
		snprintf(what, sizeof what, "9. a count that never comes: %s", why);
		expect(ok, what);
		usb_sign_ctl = USB_CTL_WAIT_EVER;
		control(!bound_ok(why, sizeof why), "wait-ever (9 with no bound, USB_CTL_WAIT_EVER)", why);
		usb_sign_ctl = 0;
	}

	expect(seen == controls, "every control seen");
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		printf("== the previews\n");
		static const struct { const char *name; enum usb_phase p; unsigned titles; const char *reason; } ts[] = {
			{ "banner-3-titles", USB_PHASE_DONE, 3, "" },
			{ "banner-1-title", USB_PHASE_DONE, 1, "" },
			{ "banner-failed", USB_PHASE_FAILED, 0, "unsupported format" },
		};
		for (unsigned k = 0; k < 2; k++) {
			const unsigned W = widths[k];
			s = base_state(true, 2048);
			build(&s, W, &A);
			raster(&A, pa);
			preview(argv[2], "home-usb-bright", W, pa);
			s = base_state(true, USB_DOT_LO);
			build(&s, W, &A);
			raster(&A, pa);
			preview(argv[2], "home-usb-dim", W, pa);
			for (unsigned i = 0; i < 3; i++) {
				struct usb_drive d = { .phase = ts[i].p, .titles = ts[i].titles };
				snprintf(d.name, sizeof d.name, "USB drive 1");
				snprintf(d.reason, sizeof d.reason, "%s", ts[i].reason);
				char line[USB_TOAST_MAX];
				usb_toast_text(&d, line, sizeof line);
				s = base_state(false, 0);
				banner_of(&s, W, NOTIF_T_STORAGE, line);
				build(&s, W, &A);
				raster(&A, pa);
				preview(argv[2], ts[i].name, W, pa);
			}
		}
	}
	printf("usb_sign_test: 11 checks, %d failed, %d of %d controls seen\n", fails, seen, controls);
	return fails != 0;
}
