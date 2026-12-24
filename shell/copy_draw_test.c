/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title page while ariel_copy works on its title (launcher/home.h page_copy_draw, nav; DESIGN.md
 * "Storage", Progress (the title page); home.html pageStore), CPU only, run from the repository root (the font).
 *
 *   ./shell/copy_draw_test [--png DIR]      (make -C shell check)
 *
 * The scene at 1920 x 1080 (launcher/home.h scene(), its quads drawn by launcher/ui.h's reference as the launcher's
 * --dump does) on a library of two games: Astro Bot on USB drive 1 (70.3 GB), Sample on console storage. Checks:
 *   1. the copy in at 33 % (23.3 of 70.3 GB): the state line "Copying to console storage" (Title, x 124, its line at
 *      548), the rate "33%" right-aligned at x 808 (Body, centred in the 40 px row at 596), the amount "23.3 of 70.3
 *      GB" (Label, x 124, its line at 644), the row "Cancel copy" (Body, x 124, row at 702), the hint's verb "Cancel
 *      copy"; no Play, no facts line
 *   2. the bar, pixels on its middle row: inside the fill the 100 % drawing's pixel, past it the 0 % drawing's, the
 *      edge at the fill's x (track x 124..688, the fill floor(564 x 23.3 / 70.3) = 186 px), the two differing (the fill
 *      is seen); left of the track and between the track and the rate the pixels of a page with no bar (a delete's)
 *   3. the move out: "Moving to USB drive 1" and "23.3 of 70.3 GB · USB drive 1: do not remove it"
 *   4. the cancel question: "Cancel copying Astro Bot?", its rows "Keep copying" (focused) and "Cancel copy" at
 *      the question's places (pask_layout), the progress gone
 *  5a. Cancel asks first: ok on the progress asks (Keep copying focused), ok there keeps copying, only the
 *      question's second row gives NAV_COPY_CANCEL; left, right and up do nothing; back closes the page
 *  5b. the answers' targets: Move's first drive answers NAV_COPY (MOVE, row 1) naming "usb0"; Copy "console";
 *      Delete none (""); Keep none
 *  5c. another title's Options while one copies: Move and Delete off, "Astro Bot is copying"
 *  5d. an answer's operation (home.h copy_op_of, launcher.c copy_begin): Copy copies, Move moves, Delete deletes
 *   6. copy_view_make: a delete before its count ("Deleting from console storage", the bar with no rate, "Counting the
 *      files"); no total known: no amount
 *   7. the library left empty by a copy (launcher.c library_adopt accepts it then): nothing plays, no page opens
 *      on Home's and the Library's tabs and content, the scene draws
 *   8. the page while a title plays (the copy paused, 3A; home.h copy_view_pause; DESIGN.md "Storage" Progress;
 *      home.html pageStore's tps-h with st.open): the state line "Paused while playing" at the line's pen, no
 *      "Copying to console storage", the rate, the amount and Cancel copy where they were; a paused delete's line
 *      "Paused while playing", its chip "Paused"
 *  10. a delete's page from ariel_copy's lines (home.h copy_view_removal, copy_view_done), and a move's delete part:
 *      counting, preparing, 312 of 721 files at 43 %, all gone but not ended ("Finishing", no rate), ended (100 %);
 *      no Cancel row nor hint, ok does nothing; the fill in the bar's place
 *  11. the bar with no rate: the segment (the focus colour) where launch_seg puts it and the track beside it, moved 200 ms
 *      later; it stands while the storage does not answer or a title plays
 *  12. a storage that does not answer: a delete, a move and a copy say "USB drive 1 is not answering", then "The delete
 *      (move, copy) ends when it answers or is removed.", the fill and the rate as they were
 * Controls, each fed into its check's own predicate and seen failing it: the 33 % drawing made with the fill full
 * (2); the page with no copy (1); a move drawn as a copy (3); Cancel copy focused when the question opens (4); ok on
 * the progress cancelling at once (5a); the drive's Storage id taken for its slot, "usb1" (5b); Options with no copy
 * running (5c); copy and move swapped (5d, COPY_CTL_SWAP_OPS); a delete with its line alone, as it was (6, 10); 100 % at the
 * last file (10); the segment drawn still, and moving while nothing answers (11); a silent delete's old amount (12); a navigation that enters and
 * plays an empty section (7); a paused run drawn as running (8, COPY_PCTL_VIEW_RUNNING).
 * --png DIR: previews (page at 0 %, 33 % copy in, 33 % move out, the cancel question, 33 % paused while playing; a
 * delete's: counting, 40 %, finishing, finished, its drive not answering).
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

#define W 1920
#define H 1080
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */

static int fails;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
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
static struct sys_facts NF;
static struct ui_quad q[4][16384];

static struct layers fresh(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}

/* The scene of s into px (opaque, the launcher's ground under it) and its layers into *L. */
static void render(const struct state *s, uint32_t *px, struct layers *L)
{
	*L = fresh();
	scene(L, &font, &geom, W, H, t, 2, s, &ui_themes[UI_AURORA]);
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (L->under.overflow || L->img.overflow || L->over.overflow ||
	    ui_reference_any(&L->under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->over, &font, NULL, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* s's quads at (x, base) in style, in order (shell/ui_layout_test.c has_text). */
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s)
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
		if (k == want.n)
			return true;
	}
	return false;
}

/* How many times s is drawn in style anywhere (its quads in order, the same offsets). */
static unsigned count_text(const struct ui_list *l, unsigned style, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	unsigned n = 0;
	for (unsigned i = 0; want.n && i + want.n <= l->n; i++) {
		const int dx = l->q[i].x - w[0].x, dy = l->q[i].y - w[0].y;
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x + dx && l->q[i + k].y == w[k].y + dy && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		n += k == want.n;
	}
	return n;
}

static struct state page_state(const struct copy_view *v)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .page_f = 1,
	                   .page_o = 1, .pad = true, .set = &NS, .move_e = 1.0f, .copy = v };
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
static void preview(const char *dir, const char *name, const uint32_t *px)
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
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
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

#define GB 1000000000ull
#define SIZE0 70300000000ull    /* Astro Bot: 70.3 GB */
#define DONE33 23300000000ull   /* 33 % (23.3 / 70.3 = 33.1 %) */

/* The bar's middle row: the fill and the track as 2 says. */
static bool bar_ok(const uint32_t *p33, const uint32_t *p0, const uint32_t *p100, const uint32_t *pnone, const struct pcopy_lay *l,
                   char *why, size_t n)
{
	const int y = l->bar_top + PS_FBAR_D / 2;
	const uint32_t *r33 = p33 + (size_t)y * W, *r0 = p0 + (size_t)y * W, *r100 = p100 + (size_t)y * W, *rn = pnone + (size_t)y * W;
	for (int x = l->track_x0 + 4; x < l->fill_x1; x++)
		if (r33[x] != r100[x]) {
			snprintf(why, n, "x %d inside the fill is not the fill's pixel", x);
			return false;
		}
	for (int x = l->fill_x1; x < l->track_x1 - 4; x++)
		if (r33[x] != r0[x]) {
			snprintf(why, n, "x %d past the fill (%d) is not the track's pixel", x, l->fill_x1);
			return false;
		}
	if (r0[l->fill_x1 + 10] == r100[l->fill_x1 + 10]) {
		snprintf(why, n, "the fill and the track draw the same pixel");
		return false;
	}
	for (int x = l->track_x0 - 20; x < l->track_x0; x++)
		if (r33[x] != rn[x]) {
			snprintf(why, n, "x %d left of the track is drawn", x);
			return false;
		}
	for (int x = l->track_x1; x < l->track_x1 + PCOPY_PL_GAP; x++)
		if (r33[x] != rn[x]) {
			snprintf(why, n, "x %d right of the track is drawn", x);
			return false;
		}
	snprintf(why, n, "fill x %d..%d, track to %d", l->track_x0, l->fill_x1, l->track_x1);
	return true;
}

/* 1: the progress's texts at their pens (the line, the rate, the amount, the row), "Cancel copy" twice (the row and
 * the hint), no Play and no facts line; the layout at the rules' values. */
static bool check1(const struct layers *L, const struct pcopy_lay *l, char *why, size_t n)
{
	const int x = PASK_X + PASK_PAD_X;
	const int pct_base = ui_baseline(&font, UI_BODY, ui_centre_top(UI_BODY, l->pl_top, PCOPY_PL_H));
	const struct page_pos pp = page_pos(&font, false, true);
	const bool head = has_text(&L->over, UI_TITLE, x, ui_baseline(&font, UI_TITLE, PASK_Y), "Copying to console storage"),
	           pct = has_text(&L->over, UI_BODY, l->pct_right - ui_text_width(&font, UI_BODY, "33%"), pct_base, "33%"),
	           amount = has_text(&L->over, UI_LABEL, x, ui_baseline(&font, UI_LABEL, l->sub_top), "23.3 of 70.3 GB"),
	           row = has_text(&L->over, UI_BODY, x, ui_baseline(&font, UI_BODY, l->row_y + SET_ROW_PAD_Y), "Cancel copy");
	const unsigned cancels = count_text(&L->over, UI_LABEL, "Cancel copy") + count_text(&L->over, UI_BODY, "Cancel copy");
	const bool play = has_text(&L->over, UI_TITLE, pp.play_text_x, pp.play_base, PAGE_PLAY),
	           facts = count_text(&L->over, UI_LABEL, t[0].facts) != 0;
	snprintf(why, n, "line %d, rate %d, amount %d, row %d, \"Cancel copy\" %u times, Play %d, facts %d (rows at %d, %d, %d)",
	         head, pct, amount, row, cancels, play, facts, l->pl_top, l->sub_top, l->row_y);
	return head && pct && amount && row && cancels >= 2 && !play && !facts && l->pl_top == 596 && l->sub_top == 644 &&
	       l->row_y == 702 && l->track_x0 == 124 && l->pct_right == 808;
}

/* 5a: on the progress, ok asks (Keep copying focused) and ok there keeps copying; only the question's second row gives
 * NAV_COPY_CANCEL; left, right and up do nothing; back closes the page. nav: ui_nav, or the control's defect. */
typedef enum ui_nav_res (*nav_fn)(struct state *, unsigned, int, int, int, bool, bool);
static enum ui_nav_res nav_cancels_at_once(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	if (ok && page_copying(s) && s->pask == SET_ACT_NONE)
		return NAV_COPY_CANCEL;         /* the defect: Cancel copy with no question */
	return ui_nav(s, nt, dx, dy, sh, back, ok);
}
static bool cancel_asks_first(nav_fn nav, const struct copy_view *v, char *why, size_t n)
{
	struct state s = page_state(v);
	int nb = 0, step = 0, first = 0;
#define STEP(c) do { step++; if (!(c)) { nb++; if (!first) first = step; } } while (0)
	STEP(nav(&s, 2, 1, 0, 0, false, false) == NAV_NONE);
	STEP(nav(&s, 2, 0, -1, 0, false, false) == NAV_NONE);
	STEP(nav(&s, 2, 0, 0, 0, false, true) == NAV_MOVED && s.pask == SET_ACT_CANCEL && s.pasel == 0);
	STEP(nav(&s, 2, 0, 0, 0, false, true) == NAV_MOVED && s.pask == SET_ACT_NONE && s.page);
	STEP(nav(&s, 2, 0, 0, 0, false, true) == NAV_MOVED && s.pask == SET_ACT_CANCEL);
	STEP(nav(&s, 2, 0, 1, 0, false, false) == NAV_MOVED && s.pasel == 1);
	STEP(nav(&s, 2, 0, 0, 0, false, true) == NAV_COPY_CANCEL && s.pask == SET_ACT_NONE);
	STEP(nav(&s, 2, 0, 0, 0, true, false) == NAV_MOVED && !s.page);
#undef STEP
	snprintf(why, n, "%d of %d steps wrong (the first: %d)", nb, step, first);
	return !nb;
}

/* 5b: the answers' targets: Options > Move's first drive answers NAV_COPY (MOVE, row 1) naming "usb0" (USB drive 1,
 * slot 0); Copy's answer "console"; Delete's none (""); Keep (row 0) none. fn: set_ask_target, or the control's. */
typedef bool (*target_fn)(const struct settings *, enum set_act, unsigned, char *, size_t);
static bool target_slot_off(const struct settings *s, enum set_act k, unsigned row, char *out, size_t n)
{
	const bool r = set_ask_target(s, k, row, out, n);
	if (r && !strncmp(out, "usb", 3))
		snprintf(out, n, "usb%u", s->store_id[row]);    /* the defect: Storage's id taken for the slot */
	return r;
}
static bool targets_ok(target_fn fn, const struct settings *fs, char *why, size_t n)
{
	struct state s = page_state(NULL);
	s.set = fs;
	s.lsel = 1;
	s.pact = PACT_OPT;
	int nb = 0;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || !s.pmenu || s.pmsel != 0;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || s.pask != SET_ACT_MOVE;
	nb += ui_nav(&s, 2, 0, 1, 0, false, false) != NAV_MOVED || s.pasel != 1;
	nb += ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_COPY || s.copy_act != SET_ACT_MOVE || s.copy_row != 1;
	char mv[16] = "", cp[16] = "", dl[16] = "x", kp[16] = "";
	const bool m = fn(fs, (enum set_act)s.copy_act, s.copy_row, mv, sizeof mv), c = fn(fs, SET_ACT_COPY, 1, cp, sizeof cp),
	           d = fn(fs, SET_ACT_DELETE, 1, dl, sizeof dl), k = fn(fs, SET_ACT_MOVE, 0, kp, sizeof kp);
	snprintf(why, n, "nav %d steps wrong; Move's row 1 \"%s\", Copy \"%s\", Delete \"%s\" (%d), Keep %d", nb, mv, cp, dl, d, k);
	return !nb && m && !strcmp(mv, "usb0") && c && !strcmp(cp, "console") && d && !dl[0] && !k;
}

/* 5c: Options of another title while Astro Bot copies: Move and Delete off, "Astro Bot is copying". */
static bool busy_ok(const struct settings *st, char *why, size_t n)
{
	struct set_opt o[SET_OPTS];
	memset(o, 0, sizeof o);
	const unsigned no = set_opts(st, 1, o);
	snprintf(why, n, "%u actions, Move off %d \"%s\", Delete off %d \"%s\"", no, o[0].off, o[0].value, no > 1 && o[1].off,
	         no > 1 ? o[1].value : "");
	return no == 2 && o[0].off && o[1].off && !strcmp(o[0].value, "Astro Bot is copying") &&
	       !strcmp(o[1].value, "Astro Bot is copying");
}

/* 7: the library left empty by a copy's ok end (the last title deleted or moved away; launcher.c library_adopt with
 * the empty read accepted, the focus on the bar): ok, Cross, on Home's and the Library's tabs and content plays nothing
 * and opens no page, and the scene draws with no title. nt: 0, or the control's. */
static enum ui_nav_res nav_no_guard(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	if (ok && !s->page && s->sec == SEC_HOME && s->zone == ZONE_CONTENT)
		return NAV_PLAY;        /* the defect: Home's ok plays with no title to play (nav_has ignored) */
	if (s->zone == ZONE_BAR && !dy && !dx && ok) {
		s->zone = ZONE_CONTENT; /* the defect: the bar's ok enters an empty section */
		return NAV_MOVED;
	}
	return ui_nav(s, nt, dx, dy, sh, back, ok);
}
static bool empty_ok(nav_fn nav, char *why, size_t n)
{
	const unsigned nt = 0;
	int plays = 0, pages = 0;
	for (unsigned sec = SEC_HOME; sec <= SEC_LIBRARY; sec++)
		for (unsigned z = 0; z < 2; z++) {
			struct state s = page_state(NULL);
			s.page = false;
			s.sec = (enum ui_sec)sec;
			s.zone = z ? ZONE_BAR : ZONE_CONTENT;
			for (unsigned k = 0; k < 3; k++) {
				const enum ui_nav_res r = nav(&s, nt, 0, k == 1 ? 1 : 0, 0, false, k != 1);
				plays += r == NAV_PLAY;
				pages += s.page;
			}
		}
	struct state s = page_state(NULL);
	s.page = false;
	s.zone = ZONE_BAR;
	struct layers L = fresh();
	scene(&L, &font, &geom, W, H, nt ? t : NULL, nt, &s, &ui_themes[UI_AURORA]);
	const bool drawn = !L.under.overflow && !L.img.overflow && !L.over.overflow && L.over.n > 0;
	snprintf(why, n, "%d plays, %d pages opened, the scene drawn %d", plays, pages, drawn);
	return !plays && !pages && drawn;
}

/* 3: the move out: "Moving to USB drive 1" and the amount with the drive's line */
static bool check3(const struct layers *L, const struct pcopy_lay *l, char *why, size_t n)
{
	const int x = PASK_X + PASK_PAD_X;
	const bool h = has_text(&L->over, UI_TITLE, x, ui_baseline(&font, UI_TITLE, PASK_Y), "Moving to USB drive 1"),
	           a = has_text(&L->over, UI_LABEL, x, ui_baseline(&font, UI_LABEL, l->sub_top),
	                        "23.3 of 70.3 GB" SET_SEP "USB drive 1: do not remove it");
	snprintf(why, n, "the line %d, the amount with the drive's line %d", h, a);
	return h && a;
}

/* 4: the cancel question: "Cancel copying Astro Bot?", its rows "Keep copying" and "Cancel copy" at the question's
 * places, Keep copying focused (the ring's top-left corner 10 px outside its row, none at the other), no progress */
static bool check4(const struct layers *L, char *why, size_t n)
{
	static struct set_ask a;
	static struct pask_lay pl;
	const bool made = set_ask_make(&NS, 0, SET_ACT_CANCEL, &a);
	pask_layout(&font, &a, H, &pl);
	const struct set_pos sp = set_pos();
	const int x = PASK_X + PASK_PAD_X, y1 = pl.row_y + sp.row_h + PASK_GAP;
	const int o = SET_RING_OFF + PS_SROW_RING_W;
	bool ring0 = false, ring1 = false;
	for (unsigned k = 0; k < L->img.n; k++) {
		ring0 |= L->img.q[k].x == PASK_X - o && L->img.q[k].y == pl.row_y - o;
		ring1 |= L->img.q[k].x == PASK_X - o && L->img.q[k].y == y1 - o;
	}
	const bool q = has_text(&L->over, UI_TITLE, x, ui_baseline(&font, UI_TITLE, PASK_Y), "Cancel copying Astro Bot?"),
	           r0 = has_text(&L->over, UI_BODY, x, ui_baseline(&font, UI_BODY, pl.row_y + SET_ROW_PAD_Y), "Keep copying"),
	           r1 = has_text(&L->over, UI_BODY, x, ui_baseline(&font, UI_BODY, y1 + SET_ROW_PAD_Y), "Cancel copy"),
	           gone = !count_text(&L->over, UI_TITLE, "Copying to console storage") && !count_text(&L->over, UI_BODY, "33%");
	snprintf(why, n, "\"%s\": the question %d, rows %d %d, the ring at Keep copying %d, at Cancel copy %d, the progress "
	         "gone %d", a.q, q, r0, r1, ring0, ring1, gone);
	return made && a.n == 2 && q && r0 && r1 && ring0 && !ring1 && gone;
}

/* 6: copy_view_make: a delete before its count: its line, the bar with no rate; no total known, no amount;
 * 0 % and 100 % and their amounts. make: copy_view_make, or the control's. */
typedef void (*make_fn)(struct copy_view *, int, const char *, const char *, const char *, unsigned long long,
                        unsigned long long, unsigned long long);
static void make_delete_line(struct copy_view *v, int title, const char *op, const char *target, const char *from,
                            unsigned long long done, unsigned long long total, unsigned long long hint)
{
	copy_view_make(v, title, op, target, from, done, total, hint);
	if (!strcmp(op, "delete"))
		v->bar = false;         /* the defect: a delete's line alone, as before 2026-12-23 */
}
static bool check6(make_fn make, char *why, size_t n)
{
	struct copy_view d, u, z, f;
	make(&d, 0, "delete", "", "console storage", 0, 0, 0);
	make(&u, 0, "copy", "console", "x", 0, 0, 0);
	make(&z, 0, "copy", "console", "x", 0, SIZE0, 0);
	make(&f, 0, "copy", "console", "x", SIZE0, SIZE0, 0);
	snprintf(why, n, "delete \"%s\" bar %d; no total: \"%s\" %s; 0: \"%s\" %s; full: %s", d.head, d.bar, u.amount, u.pct, z.amount,
	         z.pct, f.pct);
	return !strcmp(d.head, "Deleting from console storage") && d.bar && d.sweep && d.no_cancel && !d.pct[0] &&
	       !strcmp(d.amount, "Counting the files") && u.bar && !u.sweep && !u.no_cancel && !u.amount[0] && !strcmp(u.pct, "0%") &&
	       !strcmp(z.amount, "0 of 70.3 GB") && !strcmp(z.pct, "0%") && !strcmp(f.pct, "100%");
}

/* 5d: an answer's operation (launcher.c copy_begin, home.h copy_op_of): Copy copies, Move moves, Delete deletes */
static bool ops_ok(unsigned ctl, char *why, size_t n)
{
	const enum copy_op c = copy_op_of(SET_ACT_COPY, ctl), m = copy_op_of(SET_ACT_MOVE, ctl), d = copy_op_of(SET_ACT_DELETE, ctl);
	snprintf(why, n, "Copy %s, Move %s, Delete %s", copy_op_word[c], copy_op_word[m], copy_op_word[d]);
	return c == COPY_OP_COPY && m == COPY_OP_MOVE && d == COPY_OP_DELETE;
}

/* 8: the page of a copy paused while a title plays: its state line says so, the rest stands. ctl: copy_view_pause's
 * (COPY_PCTL_VIEW_RUNNING the control: the paused run drawn as running). */
static bool check8(unsigned ctl, uint32_t *px, char *why, size_t n)
{
	struct copy_view v, d;
	copy_view_make(&v, 0, "copy", "console", "USB drive 1", DONE33, SIZE0, 0);
	copy_view_pause(&v, true, ctl);
	copy_view_make(&d, 0, "delete", "", "console storage", 0, 0, 0);
	copy_view_pause(&d, true, ctl);
	struct layers L;
	const int x = PASK_X + PASK_PAD_X, head_base = ui_baseline(&font, UI_TITLE, PASK_Y);
	struct state s = page_state(&d);
	render(&s, px, &L);
	const bool dhead = has_text(&L.over, UI_TITLE, x, head_base, "Paused while playing");
	s = page_state(&v);
	render(&s, px, &L);             /* px left holding the copy's page (the preview) */
	struct pcopy_lay l;
	pcopy_layout(&font, &v, &l);
	const int pct_base = ui_baseline(&font, UI_BODY, ui_centre_top(UI_BODY, l.pl_top, PCOPY_PL_H));
	const bool head = has_text(&L.over, UI_TITLE, x, head_base, "Paused while playing"),
	           pct = has_text(&L.over, UI_BODY, l.pct_right - ui_text_width(&font, UI_BODY, "33%"), pct_base, "33%"),
	           amount = has_text(&L.over, UI_LABEL, x, ui_baseline(&font, UI_LABEL, l.sub_top), "23.3 of 70.3 GB"),
	           row = has_text(&L.over, UI_BODY, x, ui_baseline(&font, UI_BODY, l.row_y + SET_ROW_PAD_Y), "Cancel copy");
	const unsigned running = count_text(&L.over, UI_TITLE, "Copying to console storage");
	snprintf(why, n, "the line %d (\"%s\"), \"Copying to console storage\" %u times, rate %d, amount %d, row %d; the chip "
	         "\"%s\"; a delete's line %d (\"%s\"), its bar %d, its chip \"%s\"", head, v.head, running, pct, amount, row, v.chip,
	         dhead, d.head, d.bar, d.chip);
	return head && !running && pct && amount && row && !strcmp(v.chip, "Paused") && dhead && d.still && !strcmp(d.chip, "Paused");
}

/* 9: the page of an answer that waits for the error report: a copy as the paused one (its line "Waiting for the
 * report", the bar at 0 %, Cancel copy), a delete its line and, right under it, Cancel delete; ok cancels at once, no
 * question; Storage's list says "Waiting" / "Waiting for the report." for both. A delete that runs still has no row and
 * ok does nothing. ctl: copy_view_wait's (COPY_WCTL_VIEW_RUNNING the control: the waiting run drawn as running). */
static bool check9(unsigned ctl, uint32_t *px, char *why, size_t n)
{
	struct copy_view v, d, run_d;
	copy_view_make(&v, 0, "copy", "console", "USB drive 1", 0, 0, SIZE0);
	copy_view_wait(&v, ctl);
	copy_view_make(&run_d, 0, "delete", "", "USB drive 1", 0, 0, SIZE0);
	d = run_d;
	copy_view_wait(&d, ctl);
	struct layers L;
	struct pcopy_lay l;
	const int x = PASK_X + PASK_PAD_X, head_base = ui_baseline(&font, UI_TITLE, PASK_Y);
	struct state s = page_state(&v);
	render(&s, px, &L);
	pcopy_layout(&font, &v, &l);
	const bool head = has_text(&L.over, UI_TITLE, x, head_base, "Waiting for the report"),
	           row = has_text(&L.over, UI_BODY, x, ui_baseline(&font, UI_BODY, l.row_y + SET_ROW_PAD_Y), "Cancel copy"),
	           ok = ui_nav(&s, 2, 0, 0, 0, false, true) == NAV_COPY_CANCEL && s.pask == SET_ACT_NONE && s.page;
	s = page_state(&run_d);
	render(&s, px, &L);
	const unsigned none = count_text(&L.over, UI_BODY, "Cancel delete") + count_text(&L.over, UI_BODY, "Cancel copy");
	const bool still = ui_nav(&s, 2, 0, 0, 0, false, true) == NAV_NONE;
	s = page_state(&d);
	render(&s, px, &L);             /* px left holding the delete's page (the preview) */
	const bool dhead = has_text(&L.over, UI_TITLE, x, head_base, "Waiting for the report"),
	           drow = has_text(&L.over, UI_BODY, x, ui_baseline(&font, UI_BODY, l.pl_top + PASK_SUB_PAD_B + SET_ROW_PAD_Y), "Cancel delete"),
	           dok = ui_nav(&s, 2, 0, 0, 0, false, true) == NAV_COPY_CANCEL && s.page;
	char val[2][24], note[2][96];
	copy_list_text(&v, val[0], sizeof val[0], note[0], sizeof note[0]);
	copy_list_text(&d, val[1], sizeof val[1], note[1], sizeof note[1]);
	bool list = true;
	for (unsigned k = 0; k < 2; k++)
		list &= !strcmp(val[k], "Waiting") && !strcmp(note[k], "Waiting for the report.");
	snprintf(why, n, "a copy: line %d, row %d, ok cancels %d, %s; a delete: line %d, row %d, ok cancels %d; the list %d (\"%s\" "
	         "\"%s\"); a running delete's rows %u, ok nothing %d", head, row, ok, v.pct, dhead, drow, dok, list, val[1], note[1],
	         none, still);
	return head && row && ok && !strcmp(v.pct, "0%") && dhead && drow && dok && list && !none && still;
}

/* A run as ariel_copy's lines leave it (launcher/copy_run.h copy_line): state "", gone < 0: no "removed" line */
static struct copy_run run_of(enum copy_op op, bool counted, const char *state, long gone, unsigned long long of)
{
	static struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.op = op;
	r.counted = counted;
	snprintf(r.state, sizeof r.state, "%s", state);
	r.removing = gone >= 0;
	r.gone = gone >= 0 ? (unsigned long long)gone : 0;
	r.gone_of = of;
	return r;
}
static struct copy_view del_view(const struct copy_run *r)
{
	struct copy_view v;
	const bool move = r->op == COPY_OP_MOVE;
	copy_view_make(&v, 0, copy_op_word[r->op], move ? "usb0" : "", move ? "console storage" : "USB drive 1", SIZE0, SIZE0, 0);
	copy_view_removal(&v, r, move ? "console storage" : "USB drive 1");
	return v;
}

/* 10. defect: 0; 1, the old page (its line alone); 2, 100 % once the last file is gone */
static bool check10(unsigned defect, uint32_t *px, char *why, size_t n)
{
	static const struct { enum copy_op op; bool counted; const char *state; long gone; unsigned long long of;
	                      const char *head, *pct, *amount, *chip; } c[] = {
		{ COPY_OP_DELETE, false, "", -1, 0, "Deleting from USB drive 1", "", "Counting the files", "Deleting" },
		{ COPY_OP_DELETE, true, "", -1, 0, "Deleting from USB drive 1", "", "Preparing", "Deleting" },
		{ COPY_OP_DELETE, true, "deleting", 0, 721, "Deleting from USB drive 1", "0%", "0 of 721 files", "Deleting 0%" },
		{ COPY_OP_DELETE, true, "deleting", 312, 721, "Deleting from USB drive 1", "43%", "312 of 721 files", "Deleting 43%" },
		{ COPY_OP_DELETE, true, "deleting", 0, 1, "Deleting from USB drive 1", "0%", "0 of 1 file", "Deleting 0%" },
		{ COPY_OP_DELETE, true, "deleting", 721, 721, "Deleting from USB drive 1", "", "Finishing", "Deleting" },
		{ COPY_OP_DELETE, true, "closing", 721, 721, "Deleting from USB drive 1", "", "Finishing", "Deleting" },
		{ COPY_OP_DELETE, true, "deleting", 0, 0, "Deleting from USB drive 1", "", "Finishing", "Deleting" },
		{ COPY_OP_MOVE, true, "deleting", 312, 721, "Moving to USB drive 1", "43%", "Deleting from console storage: 312 of 721 files", "Moving" },
		{ COPY_OP_MOVE, true, "closing", 721, 721, "Moving to USB drive 1", "", "Finishing", "Moving" },
		{ COPY_OP_COPY, false, "", 0, 0, "Deleted from USB drive 1", "100%", "721 of 721 files", "Deleted" },   /* the end */
	};
	const unsigned nc = sizeof c / sizeof c[0];
	unsigned good = 0;
	why[0] = 0;
	for (unsigned k = 0; k < nc; k++) {
		const struct copy_run r = run_of(c[k].op, c[k].counted, c[k].state, c[k].gone, c[k].of);
		struct copy_view v;
		if (k + 1 == nc)
			copy_view_done(&v, 0, "USB drive 1", 721);
		else
			v = del_view(&r);
		if (defect == 1)
			v.bar = false;
		if (defect == 2 && c[k].gone > 0 && (unsigned long long)c[k].gone == c[k].of) {
			v.sweep = false;
			snprintf(v.pct, sizeof v.pct, "100%%");
		}
		struct state s = page_state(&v);
		struct layers L;
		struct pcopy_lay l;
		s.copy_ms = 700;
		render(&s, px, &L);
		pcopy_layout(&font, &v, &l);
		const int x = PASK_X + PASK_PAD_X, pb = ui_baseline(&font, UI_BODY, ui_centre_top(UI_BODY, l.pl_top, PCOPY_PL_H));
		const unsigned rows = count_text(&L.over, UI_BODY, "Cancel copy") + count_text(&L.over, UI_BODY, "Cancel delete") +
		                      count_text(&L.over, UI_LABEL, "Cancel copy") + count_text(&L.over, UI_LABEL, "Cancel delete");
		const bool head = has_text(&L.over, UI_TITLE, x, ui_baseline(&font, UI_TITLE, PASK_Y), c[k].head),
		           pct = c[k].pct[0] ? has_text(&L.over, UI_BODY, l.pct_right - ui_text_width(&font, UI_BODY, c[k].pct), pb, c[k].pct)
		                             : !v.pct[0] && !count_text(&L.over, UI_BODY, "100%"),
		           amount = has_text(&L.over, UI_LABEL, x, ui_baseline(&font, UI_LABEL, l.sub_top), c[k].amount),
		           chip = !strcmp(v.chip, c[k].chip), ok = ui_nav(&s, 2, 0, 0, 0, false, true) == NAV_NONE,
		           bar = !v.sweep ? v.total && l.fill_x1 - l.track_x0 == (int)(564ull * v.done / v.total) : !v.total;
		const bool all = head && pct && amount && chip && ok && bar && !rows && v.no_cancel;
		if (!all && !why[0])
			snprintf(why, n, "case %u: head %d, rate %d, amount %d (\"%s\"), chip %d (\"%s\"), ok nothing %d, bar %d, Cancel %u", k,
			         head, pct, amount, v.amount, chip, v.chip, ok, bar, rows);
		good += all;
	}
	if (good == nc)
		snprintf(why, n, "%u views, their words, rate, fill and no Cancel", nc);
	return good == nc;
}

/* 11. defect: 0; 1, the segment drawn at one time; 2, its time runs whatever the view says */
static bool check11(unsigned defect, uint32_t *px, char *why, size_t n)
{
	const struct copy_run r = run_of(COPY_OP_DELETE, false, "", -1, 0);
	struct copy_view v = del_view(&r);
	struct layers L;
	struct pcopy_lay l;
	pcopy_layout(&font, &v, &l);
	const int y = l.bar_top + PS_FBAR_D / 2, w = l.track_x1 - l.track_x0;
	const uint32_t mint = 0xFF000000u | ui_themes[UI_AURORA].focus.rgb;
	unsigned at[2] = { 0, 0 }, wrong = 0;
	for (unsigned k = 0; k < 2; k++) {
		int a, b;
		struct state s = page_state(&v);
		s.copy_ms = defect == 1 ? 700 : 700 + 200 * k;
		render(&s, px, &L);
		copy_sweep_seg(w, 700 + 200 * k, &a, &b);
		for (int x = 4; x < w - 4; x++)         /* the pill's round ends apart */
			wrong += (px[(size_t)y * W + (size_t)(l.track_x0 + x)] == mint) != (x >= a && x < b);
		at[k] = (unsigned)a;
	}
	/* the time: runs, stands while silent, then paused, runs again from there, and starts over with a rate */
	struct copy_sweep c = { 0 };
	const uint64_t ms = 1000000ull;
	struct copy_view q = v, p = v, f = v;
	copy_view_silent(&q, "USB drive 1");
	copy_view_pause(&p, true, 0);
	f.sweep = false;
	if (defect == 2)
		q.silent = p.still = false;
	copy_sweep_ms(&c, NULL, 1000 * ms);
	const unsigned t0 = copy_sweep_ms(&c, &v, 1300 * ms), t1 = copy_sweep_ms(&c, &q, 9000 * ms), t2 = copy_sweep_ms(&c, &p, 9500 * ms),
	               t3 = copy_sweep_ms(&c, &v, 9600 * ms), t4 = copy_sweep_ms(&c, &f, 9700 * ms);
	snprintf(why, n, "the segment at %u then %u px of %d, %u pixels wrong; its time %u, silent %u, paused %u, on %u, with a rate %u", at[0],
	         at[1], w, wrong, t0, t1, t2, t3, t4);
	return !wrong && at[0] != at[1] && t0 == 300 && t1 == 300 && t2 == 300 && t3 == 400 && !t4;
}

/* 12. old: the amount kept as it was */
static bool check12(bool old, uint32_t *px, char *why, size_t n)
{
	static const char *const word[] = { "The delete ends when it answers or is removed.", "The move ends when it answers or is removed.",
		                            "The copy ends when it answers or is removed." };
	unsigned good = 0;
	for (unsigned k = 0; k < 3; k++) {
		const struct copy_run r = run_of(COPY_OP_DELETE, true, "deleting", 312, 721);
		struct copy_view v;
		if (!k)
			v = del_view(&r);
		else
			copy_view_make(&v, 0, k == 1 ? "move" : "copy", k == 1 ? "usb0" : "console", "USB drive 1", DONE33, SIZE0, 0);
		const struct copy_view was = v;
		copy_view_silent(&v, "USB drive 1");
		if (old)
			memcpy(v.amount, was.amount, sizeof v.amount);
		struct state s = page_state(&v);
		struct layers L;
		struct pcopy_lay l, lw;
		render(&s, px, &L);
		pcopy_layout(&font, &v, &l);
		pcopy_layout(&font, &was, &lw);
		char val[24], note[96], want[128];
		copy_list_text(&v, val, sizeof val, note, sizeof note);
		snprintf(want, sizeof want, "USB drive 1 is not answering. %s", word[k]);
		good += has_text(&L.over, UI_TITLE, PASK_X + PASK_PAD_X, ui_baseline(&font, UI_TITLE, PASK_Y), "USB drive 1 is not answering") &&
		        has_text(&L.over, UI_LABEL, PASK_X + PASK_PAD_X, ui_baseline(&font, UI_LABEL, l.sub_top), word[k]) &&
		        l.fill_x1 == lw.fill_x1 && !strcmp(v.pct, was.pct) && !strcmp(note, want) &&
		        count_text(&L.over, UI_BODY, "Cancel copy") == (k ? 1u : 0u);
	}
	snprintf(why, n, "%u of 3 (a delete, a move, a copy): the two lines, the fill and the rate kept, the list's note", good);
	return good == 3;
}

int main(int argc, char **argv)
{
	size_t al = 0, rl = 0;
	char err[256];
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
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
	t[0].size = SIZE0;
	t[1].size = 48600000000ull;
	memset(&NF, 0, sizeof NF);
	NF.disk_free = 303 * GB;
	NF.disk_total = 1000 * GB;
	NF.ndrives = 1;
	NF.drive[0].slot = 0;
	snprintf(NF.drive[0].fs, sizeof NF.drive[0].fs, "exfat");
	NF.drive[0].free = 400 * GB;
	NF.drive[0].total = 1000 * GB;
	NF.ngames = 2;
	for (unsigned i = 0; i < 2; i++) {
		snprintf(NF.game[i].name, sizeof NF.game[i].name, "%s", names[i]);
		NF.game[i].state = SET_SIZE_DONE;
		NF.game[i].size = NF.game[i].largest = t[i].size;
		NF.game[i].slot = -1;
		NF.game[i].title = (int)i;
		NF.game[i].store = i == 0 ? 1 : 0;
	}
	NF.copy_on = true;
	NF.copy_title = 0;
	snprintf(NF.copy_name, sizeof NF.copy_name, "%s", names[0]);
	settings_build(&NF, &NS);

	uint32_t *p0 = malloc((size_t)W * H * 4), *p33 = malloc((size_t)W * H * 4), *p100 = malloc((size_t)W * H * 4),
	         *pn = malloc((size_t)W * H * 4), *pm = malloc((size_t)W * H * 4), *pc = malloc((size_t)W * H * 4),
	         *pctl = malloc((size_t)W * H * 4);
	if (!p0 || !p33 || !p100 || !pn || !pm || !pc || !pctl)
		return 1;
	struct copy_view v0, v33, v100, vdel, vmove;
	copy_view_make(&v0, 0, "copy", "console", "USB drive 1", 0, SIZE0, 0);
	copy_view_make(&v33, 0, "copy", "console", "USB drive 1", DONE33, SIZE0, 0);
	copy_view_make(&v100, 0, "copy", "console", "USB drive 1", SIZE0, SIZE0, 0);
	copy_view_make(&vdel, 0, "delete", "", "console storage", 0, 0, 0);
	vdel.bar = false;               /* a page with no bar nor row, for 2 */
	copy_view_make(&vmove, 0, "move", "usb0", "console storage", DONE33, SIZE0, 0);
	struct layers L;
	struct state s;
	char what[512], why[256];
	struct pcopy_lay l;
	pcopy_layout(&font, &v33, &l);

	/* 1 */
	s = page_state(&v33);
	render(&s, p33, &L);
	{
		const bool ok = check1(&L, &l, why, sizeof why);
		snprintf(what, sizeof what, "1. the progress at 33 %%: %s", why);
		expect(ok && v33.title == 0 && !strcmp(v33.pct, "33%"), what);
	}

	/* 2 */
	s = page_state(&v0);
	render(&s, p0, &L);
	s = page_state(&v100);
	render(&s, p100, &L);
	s = page_state(&vdel);
	render(&s, pn, &L);
	const bool b2 = bar_ok(p33, p0, p100, pn, &l, why, sizeof why);
	snprintf(what, sizeof what, "2. the bar's pixels: %s (fill %d px of %d)", why, l.fill_x1 - l.track_x0, l.track_x1 - l.track_x0);
	expect(b2 && l.track_x1 == 688 && l.fill_x1 - l.track_x0 == 186, what);

	/* 3 */
	s = page_state(&vmove);
	render(&s, pm, &L);
	{
		const bool ok = check3(&L, &l, why, sizeof why);
		snprintf(what, sizeof what, "3. the move out: %s", why);
		expect(ok, what);
	}

	/* 4 */
	s = page_state(&v33);
	s.pask = SET_ACT_CANCEL;
	render(&s, pc, &L);
	{
		const bool ok = check4(&L, why, sizeof why);
		snprintf(what, sizeof what, "4. the cancel question: %s", why);
		expect(ok, what);
	}

	/* 5a: Cancel asks first */
	{
		const bool ok = cancel_asks_first(ui_nav, &v33, why, sizeof why);
		snprintf(what, sizeof what, "5a. Cancel asks first: %s", why);
		expect(ok, what);
	}
	/* 5b: the answers' targets */
	static struct settings FS;
	NF.copy_on = false;
	settings_build(&NF, &FS);
	NF.copy_on = true;
	{
		const bool ok = targets_ok(set_ask_target, &FS, why, sizeof why);
		snprintf(what, sizeof what, "5b. the answers' targets: %s", why);
		expect(ok, what);
	}
	/* 5c: another title's actions off while one copies */
	{
		const bool ok = busy_ok(&NS, why, sizeof why);
		snprintf(what, sizeof what, "5c. another title's actions while Astro Bot copies: %s", why);
		expect(ok, what);
	}

	/* 5d: the answer's operation */
	{
		const bool ok = ops_ok(0, why, sizeof why);
		snprintf(what, sizeof what, "5d. the answers' operations: %s", why);
		expect(ok, what);
	}

	/* 6 */
	{
		const bool ok = check6(copy_view_make, why, sizeof why);
		snprintf(what, sizeof what, "6. copy_view_make: %s", why);
		expect(ok, what);
	}

	/* 7 */
	{
		const bool ok = empty_ok(ui_nav, why, sizeof why);
		snprintf(what, sizeof what, "7. an empty library after a copy: %s", why);
		expect(ok, what);
	}

	/* 8 */
	{
		const bool ok = check8(0, pctl, why, sizeof why);
		snprintf(what, sizeof what, "8. the page while a title plays: %s", why);
		expect(ok, what);
	}

	/* 9 */
	{
		const bool ok = check9(0, pctl, why, sizeof why);
		snprintf(what, sizeof what, "9. the page of an answer waiting for the report: %s", why);
		expect(ok, what);
		if (argc == 3 && !strcmp(argv[1], "--png"))
			preview(argv[2], "page-delete-waiting", pctl);
	}

	/* 10 to 12 */
	{
		const bool ok = check10(0, pctl, why, sizeof why);
		snprintf(what, sizeof what, "10. a delete's page, start to end: %s", why);
		expect(ok, what);
	}
	{
		const bool ok = check11(0, pctl, why, sizeof why);
		snprintf(what, sizeof what, "11. the bar with no rate: %s", why);
		expect(ok, what);
	}
	{
		const bool ok = check12(false, pctl, why, sizeof why);
		snprintf(what, sizeof what, "12. a storage that does not answer: %s", why);
		expect(ok, what);
	}

	printf("== controls (each fed into its check, which must fail)\n");
	for (unsigned k = 0; k < 5; k++) {
		static const char *const name[] = { "delete-line (10 with the line alone, as it was)", "last-file-100 (10 with 100 % before the end)",
			                            "segment-still (11 with one time drawn)", "segment-runs (11 with its time never held)",
			                            "silent-amount (12 with the amount kept)" };
		const bool seen = !(k < 2 ? check10(k + 1, pctl, why, sizeof why) : k < 4 ? check11(k - 1, pctl, why, sizeof why)
		                          : check12(true, pctl, why, sizeof why));
		printf("        control %s: %s (%s)\n", name[k], seen ? "seen" : "NOT SEEN", why);
		expect(seen, name[k]);
	}
	{
		const bool seen = !check9(COPY_WCTL_VIEW_RUNNING, pctl, why, sizeof why);
		printf("        control view-running (9 with the waiting run drawn as running): %s (%s)\n", seen ? "seen" : "NOT SEEN",
		       why);
		expect(seen, "control: 9's check sees a waiting run drawn as running");
	}
	{
		const bool seen = !empty_ok(nav_no_guard, why, sizeof why);
		printf("        control no-guard (7 with the navigation entering and playing an empty section): %s (%s)\n",
		       seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 7's check sees an empty library that plays");
	}
	{
		struct copy_view bad;
		copy_view_make(&bad, 0, "copy", "usb0", "console storage", DONE33, SIZE0, 0);   /* the move drawn as a copy */
		s = page_state(&bad);
		render(&s, pctl, &L);
		const bool seen = !check3(&L, &l, why, sizeof why);
		printf("        control move-as-copy (3): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 3's check sees a move drawn as a copy");
	}
	{
		s = page_state(&v33);
		s.pask = SET_ACT_CANCEL;
		s.pasel = 1;                    /* the defect: Cancel copy focused when the question opens */
		render(&s, pctl, &L);
		const bool seen = !check4(&L, why, sizeof why);
		printf("        control cancel-focused (4): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 4's check sees Cancel copy focused");
	}
	{
		const bool seen = !ops_ok(COPY_CTL_SWAP_OPS, why, sizeof why);
		printf("        control swap-ops (5d, COPY_CTL_SWAP_OPS): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 5d's check sees copy and move swapped");
	}
	{
		const bool seen = !check6(make_delete_line, why, sizeof why);
		printf("        control delete-line (6): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 6's check sees a delete with no bar");
	}
	{
		struct copy_view full = v33;
		full.done = full.total;         /* the fill drawn full, the rate still 33 % */
		s = page_state(&full);
		render(&s, pctl, &L);
		const bool seen = !bar_ok(pctl, p0, p100, pn, &l, why, sizeof why);
		printf("        control fill-full: %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: the bar's check sees a fill drawn full");
	}
	{
		s = page_state(NULL);           /* the defect: the page drawn as if nothing copied */
		render(&s, pctl, &L);
		const bool seen = !check1(&L, &l, why, sizeof why);
		printf("        control no-copy (1's check on the page with no copy): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 1's check sees the page with no copy");
	}
	{
		const bool seen = !cancel_asks_first(nav_cancels_at_once, &v33, why, sizeof why);
		printf("        control cancel-at-once (5a with ok on the progress cancelling): %s (%s)\n", seen ? "seen" : "NOT SEEN",
		       why);
		expect(seen, "control: 5a's check sees a cancel that does not ask");
	}
	{
		const bool seen = !targets_ok(target_slot_off, &FS, why, sizeof why);
		printf("        control slot-off (5b with the drive's slot + 1): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 5b's check sees a wrong drive named");
	}
	{
		const bool seen = !busy_ok(&FS, why, sizeof why);
		printf("        control no-copy (5c on Options with no copy running): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 5c's check sees Options with no copy");
	}
	{
		const bool seen = !check8(COPY_PCTL_VIEW_RUNNING, pctl, why, sizeof why);
		printf("        control view-running (8, COPY_PCTL_VIEW_RUNNING): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control: 8's check sees a paused run drawn as running");
	}

	if (argc == 3 && !strcmp(argv[1], "--png")) {
		printf("== the previews\n");
		preview(argv[2], "page-copy-0", p0);
		preview(argv[2], "page-copy-33", p33);
		preview(argv[2], "page-move-33", pm);
		preview(argv[2], "page-cancel", pc);
		static const char *const name[] = { "page-delete-counting", "page-delete-40", "page-delete-finishing", "page-delete-finished",
			                            "page-delete-silent", "page-move-delete-40" };
		for (unsigned k = 0; k < 6; k++) {
			const struct copy_run r = run_of(k == 5 ? COPY_OP_MOVE : COPY_OP_DELETE, k > 0, k == 0 ? "" : k == 2 ? "closing" : "deleting",
			                                 k == 0 ? -1 : k == 2 ? 721 : 290, k ? 721 : 0);
			struct copy_view v = del_view(&r);
			struct layers L;
			if (k == 3)
				copy_view_done(&v, 0, "USB drive 1", 721);
			if (k == 4)
				copy_view_silent(&v, "USB drive 1");
			struct state s = page_state(&v);
			s.copy_ms = k == 2 ? 900 : 600;
			render(&s, pctl, &L);
			preview(argv[2], name[k], pctl);
		}
		check8(0, pctl, why, sizeof why);       /* its pixels: the copy's page paused while a title plays */
		preview(argv[2], "page-paused-33", pctl);
	}
	printf("copy_draw_test: %d failed\n", fails);
	return fails != 0;
}
