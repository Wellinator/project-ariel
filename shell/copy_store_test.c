/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Storage's titles and their Delete (launcher/home.h nav_settings, settings_scene,
 * copy_list_dir, copy_list_text; launcher/settings.h set_list_can, set_list_value, set_del_panel; launcher/library.h
 * lib_gone_xy; DESIGN.md "Storage", A storage's titles; home.html slPreview, layoutSet with set.sl, setConfirm), CPU
 * only, run from the repository root (the font).
 *
 *   ./shell/copy_store_test [--png DIR]      (make -C shell check)
 *
 * The scene at 1920 x 1080 (launcher/home.h scene(), drawn by launcher/ui.h's reference as the launcher's --dump does)
 * on a library of five games, each with a cover: Astro Bot on console storage (70.3 GB) and another Astro Bot on USB
 * drive 1 (exFAT, 70.3 GB: the same name on the other storage), Sample on console storage (48.6 GB), Ratchet on USB
 * drive 1 (33.0 GB), Gran Turismo on USB drive 2 (NTFS, 20.0 GB). Checks:
 *   1. the list while Ratchet copies in at 33 % (USB drive 1's titles, Ratchet focused): its row's value "Copying 33%"
 *      at the value's pen, the others' sizes, no "33 GB" for it; the panel's note "Copying to console storage: 33%.";
 *      no ok hint (a title copying has no action); with Astro Bot focused, the hint "Delete"
 *   2. the Delete question (console storage's titles, Sample focused, ok): "Delete Sample?" at the question's pen
 *      (Title), the rows Keep (focused: the ground's ink) and Delete at their places (Body), no title row left, the
 *      panel "Keep" / "Back to Console storage, nothing deleted.", no facts, the hint's verb "Keep"; down: "Delete" focused,
 *      the panel "Delete Sample" / "48.6 GB freed on console storage. Its saves stay; this cannot be undone.", the hint
 *      "Delete"
 *   3. the greyed cover: Delete focused, the panel's 192 px cover samples the title's greyed card (lib_gone_xy), and
 *      every texel of that card is lib_gone_px of the Storage card's (grayscale(1) brightness(.45)); the card fits
 *      under the Storage card in its slot at 720, 1080, 1440 and 2160 lines; a pixel inside the drawn cover is the
 *      greyed texel (within 1 of 255)
 *   4. the folder a Delete passes: from USB drive 1's list, Astro Bot, ok, down, ok: NAV_COPY from the list, the
 *      title and storage asked about, and copy_list_dir gives that title's own folder (the drive's), not the console's
 *      Astro Bot; from console storage's list the console's; a storage that no longer holds the title: none
 *   5. the navigation: ok on the NTFS title (5a), on the title copying (5b) and in an empty list (5c) asks nothing; (5d) back and Keep
 *      close the question (the list stays, nothing answered); left and the shoulders do nothing in it
 *   6. Play of the title being deleted from Settings (copy_run.h copy_play_refused with the folder copy_list_dir gave):
 *      the drive's Astro Bot refused ("Astro Bot is being deleted"), the console's Astro Bot plays
 *   7. copy_list_text: a copy at 33 % "Copying 33%" / "Copying to console storage: 33%.", a move "Moving 33%" /
 *      "Moving to USB drive 1: 33%.", paused "Paused" / "Paused while playing.", a delete "Deleting" / "Deleting from
 *      console storage.", a paused delete "Paused" / "Paused while playing."
 *   8. a drive pulled while the question is open (the review of 2026-12-01): Alpha asked about on console storage,
 *      the settings rebuilt in place without the drive (Alpha's old index now Charlie's): the question still names
 *      Alpha (re-found by set_del_sync), "Delete Charlie?" never drawn, its answer deletes Alpha's folder; the list
 *      emptied under it: the question closes
 *   9. leaving Settings (Home shown with the question open, set_del_sync): the question is closed when Settings comes back
 *  10. a library read under the Storage model (the second review): the model from the old library (X, A, B), the
 *      library now (A, B); "Delete A?" deletes nothing but A's folder, before and after the model is rebuilt
 * Controls, each a code defect fed into its check's own predicate and seen failing it: SET_CTL_SIZE_VALUE (1: the run's
 * value never drawn); a navigation opening the question on Delete (2); SET_CTL_NO_GONE (3: the Storage card drawn);
 * COPY_LCTL_BY_NAME (4 and 6: the folder found by the title's name); a navigation asking on any title (5a, 5b, 5c,
 * each); a navigation where back leaves the question open (5d); COPY_LCTL_FROM_SLGAME | COPY_LCTL_NO_SYNC (8: named by
 * the list's focus index, nothing re-found) and COPY_LCTL_NO_SYNC alone (8: the emptied list); COPY_LCTL_NO_SYNC (9);
 * COPY_PCTL_VIEW_RUNNING (7); COPY_LCTL_NO_IDENTITY (10: the library index trusted).
 * 11 to 21, Delete on every storage (2026-12-23): each check says itself above its function, its control beside it in main.
 * 24 checks, 25 controls.
 * --png DIR: previews (the list with the panel, the list with "Copying 33%", the question with Keep focused, the
 * question with Delete focused and the greyed cover); then those of 11 to 21 at 1920 and 2560 x 1080 (delete_previews).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#define _GNU_SOURCE
#include <ftw.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "launcher/home.h"
#include "launcher/copy_wait.h"
#include "launcher/copy_nested.h"

static unsigned W = 1920;       /* 2560 for the wide previews */
#define H 1080
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */
#define NT 5
#define GB 1000000000ull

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
static struct lib_atlas atlas;
static struct ui_image img;
static struct title t[NT];
static struct settings NS, CS;  /* no run; Ratchet copying in at 33 % */
static struct sys_facts NF;
static struct ui_quad q[4][16384];
static uint32_t *px;

static struct layers fresh(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}

static void render(const struct state *s, struct layers *L)
{
	*L = fresh();
	scene(L, &font, &geom, W, H, t, NT, s, &ui_themes[UI_AURORA]);
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (L->under.overflow || L->img.overflow || L->over.overflow ||
	    ui_reference_any(&L->under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->over, &font, NULL, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* s's quads at (x, base) in style, in order; col: their colour too (NULL: any) */
static bool has_text_c(const struct ui_list *l, unsigned style, int x, int base, const char *s, const float *col)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v &&
		       (!col || (l->q[i + k].rgba[0] == col[0] && l->q[i + k].rgba[1] == col[1] && l->q[i + k].rgba[2] == col[2])))
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s)
{
	return has_text_c(l, style, x, base, s, NULL);
}

/* How many times s is drawn in style anywhere. */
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

/* The settings state: Storage's row r's titles open, the game g focused (an index in set->game). */
static struct state store_state(const struct settings *st, unsigned r, int g)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true,
	                   .set = st, .move_e = 1.0f, .scat = st->store_cat, .srows = true,
	                   .srow = r, .slist = true, .slgame = g };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}

/* the game index of library title ti */
static int game_of(const struct settings *st, int ti)
{
	for (unsigned i = 0; i < st->ngames; i++)
		if (st->game[i].title == ti)
			return (int)i;
	return -1;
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
static void preview(const char *dir, const char *name)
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

/* the value's pen of a Settings row at design y (set_row_at: right-aligned at the padding, no chevron) */
static int value_x(const char *v)
{
	return SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X - ui_text_width(&font, UI_BODY, v);
}
static int row_base(int y)
{
	return ui_baseline(&font, UI_BODY, y + SET_ROW_PAD_Y);
}

/* every line of a note as the panel wraps it (notice_wrap at the preview's text width) drawn in Label */
static bool note_drawn(const struct layers *L, const char *note)
{
	char lines[SET_NOTE_LINES][200];
	const unsigned k = notice_wrap(&font, UI_LABEL, note, set_pos().note_w, lines, SET_NOTE_LINES);
	for (unsigned i = 0; i < k; i++)
		if (!count_text(&L->over, UI_LABEL, lines[i]))
			return false;
	return k > 0;
}

/* The question's folder listed: `found` games in it, named as given (nm: nname of them), root: a folder of games. */
static void listed(struct settings *s, const char *dir, unsigned found, const char *const *nm, unsigned nname, bool root)
{
	memset(&s->nest, 0, sizeof s->nest);
	s->nest.at = NEST_READY;
	snprintf(s->nest.dir, sizeof s->nest.dir, "%s", dir);
	s->nest.found = found;
	s->nest.root = root;
	for (unsigned k = 0; k < nname && k < NEST_NAMES; k++)
		snprintf(s->nest.name[s->nest.nname++], sizeof s->nest.name[0], "%s", nm[k]);
}

/* 1. the list while Ratchet copies (st: the settings drawn) */
static bool check1(const struct settings *st, char *why, size_t n)
{
	struct layers L;
	const int rg = game_of(st, 3);
	struct state s = store_state(st, 1, rg);
	render(&s, &L);
	const unsigned pos = set_list_pos(st, 1, rg);
	const int y = set_list_row_y(pos, set_list_scroll(pos));
	if (!has_text(&L.over, UI_BODY, value_x("Copying 33%"), row_base(y), "Copying 33%")) {
		snprintf(why, n, "no \"Copying 33%%\" as Ratchet's value (row %u at %d)", pos, y);
		return false;
	}
	if (count_text(&L.over, UI_BODY, "33 GB")) {
		snprintf(why, n, "Ratchet's size drawn as its value");
		return false;
	}
	const unsigned ap = set_list_pos(st, 1, game_of(st, 1));
	if (!has_text(&L.over, UI_BODY, value_x("70.3 GB"), row_base(set_list_row_y(ap, 0)), "70.3 GB")) {
		snprintf(why, n, "Astro Bot's size not at its value's pen");
		return false;
	}
	if (!note_drawn(&L, "Copying to console storage: 33%.")) {
		snprintf(why, n, "no panel note \"Copying to console storage: 33%%.\"");
		return false;
	}
	if (count_text(&L.over, UI_LABEL, "Delete")) {
		snprintf(why, n, "an ok hint on the title copying");
		return false;
	}
	s.slgame = game_of(st, 1);
	render(&s, &L);
	if (count_text(&L.over, UI_LABEL, "Delete") != 1) {
		snprintf(why, n, "no hint \"Delete\" on Astro Bot");
		return false;
	}
	snprintf(why, n, "\"Copying 33%%\" at row %u's value, the note, no hint on it; \"Delete\" on Astro Bot", pos);
	return true;
}

/* 2. the question (nav: ui_nav, or the control's) */
typedef enum ui_nav_res (*nav_fn)(struct state *, unsigned, int, int, int, bool, bool);
static enum ui_nav_res nav_opens_delete(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	const bool was = s->sdel_on;
	const enum ui_nav_res r = ui_nav(s, nt, dx, dy, sh, back, ok);
	if (!was && s->sdel_on)
		s->sdel_sel = 1;        /* the defect: the question opens with Delete focused */
	return r;
}
static bool check2(nav_fn nav, char *why, size_t n)
{
	struct layers L;
	const int sg = game_of(&NS, 2);
	struct state s = store_state(&NS, 0, sg);
	listed(&NS, t[2].dir, 0, NULL, 0, false);
	if (nav(&s, NT, 0, 0, 0, false, true) != NAV_MOVED || !s.sdel_on) {
		snprintf(why, n, "ok on Sample asked nothing");
		return false;
	}
	render(&s, &L);
	float ground[4], ink[4];
	ui_tok_rgba(ui_themes[UI_AURORA].ground, ground);
	ui_tok_rgba(ui_themes[UI_AURORA].ink, ink);
	static struct set_del_lay dl;
	set_del_layout(&font, &NS, 0, &NS.game[sg], 0, H, &dl);
	const int lx = SET_ROWS_X + SET_ROW_PAD_X;
	if (dl.nq != 1 || !has_text(&L.over, UI_TITLE, lx, ui_baseline(&font, UI_TITLE, dl.q_top), "Delete Sample?")) {
		snprintf(why, n, "no \"Delete Sample?\" at the question's pen");
		return false;
	}
	if (!has_text_c(&L.over, UI_BODY, lx, row_base(dl.row_y[0]), "Keep", ground) ||
	    !has_text_c(&L.over, UI_BODY, lx, row_base(dl.row_y[1]), "Delete", ink)) {
		snprintf(why, n, "Keep not focused (rows at %d and %d)", dl.row_y[0], dl.row_y[1]);
		return false;
	}
	if (count_text(&L.over, UI_BODY, "Astro Bot") || count_text(&L.over, UI_BODY, "48.6 GB")) {
		snprintf(why, n, "the titles' rows drawn under the question");
		return false;
	}
	if (!count_text(&L.over, UI_TITLE, "Keep") || !note_drawn(&L, "Back to Console storage, nothing deleted.") ||
	    count_text(&L.over, UI_LABEL, "Size") || count_text(&L.over, UI_LABEL, "Keep") != 1) {
		snprintf(why, n, "the panel or the hint with Keep focused: head %u, note %u, Size %u, hint %u",
		         count_text(&L.over, UI_TITLE, "Keep"), note_drawn(&L, "Back to Console storage, nothing deleted."),
		         count_text(&L.over, UI_LABEL, "Size"), count_text(&L.over, UI_LABEL, "Keep"));
		return false;
	}
	if (nav(&s, NT, 0, 1, 0, false, false) != NAV_MOVED || s.sdel_sel != 1) {
		snprintf(why, n, "down did not focus Delete");
		return false;
	}
	render(&s, &L);
	if (!has_text_c(&L.over, UI_BODY, lx, row_base(dl.row_y[1]), "Delete", ground) ||
	    !count_text(&L.over, UI_TITLE, "Delete Sample") || count_text(&L.over, UI_LABEL, "Delete") != 1 ||
	    !note_drawn(&L, "48.6 GB freed on console storage. Its saves stay; this cannot be undone.")) {
		snprintf(why, n, "the panel or the hint with Delete focused");
		return false;
	}
	snprintf(why, n, "the question at %d, Keep at %d focused, Delete at %d; both panels", dl.q_top, dl.row_y[0], dl.row_y[1]);
	return true;
}

/* 3. the greyed cover in the drawn state s (Delete focused in the launcher) */
static bool check3(struct state s, char *why, size_t n)
{
	struct layers L;
	render(&s, &L);
	const int ti = s.set->game[s.slgame].title, slot = s.set->game[s.slgame].slot;
	unsigned gx, gy, sx, sy;
	lib_gone_xy(&geom, (unsigned)slot, &gx, &gy);
	lib_card_xy(&geom, (unsigned)slot, LIB_CARD_STORE, &sx, &sy);
	const struct ui_quad *cq = NULL;
	for (unsigned i = 0; i < L.img.n; i++)
		if (L.img.q[i].w == (int)geom.store && L.img.q[i].h == (int)geom.store)
			cq = &L.img.q[i];
	if (!cq || cq->u != gx || cq->v != gy) {
		snprintf(why, n, "title %d's cover samples (%u, %u), its greyed card is at (%u, %u)", ti, cq ? cq->u : 0, cq ? cq->v : 0,
		         gx, gy);
		return false;
	}
	for (unsigned y = 0; y < geom.store; y++)
		for (unsigned x = 0; x < geom.store; x++) {
			uint8_t want[4];
			lib_gone_px(atlas.rgba + ((size_t)(sy + y) * atlas.w + sx + x) * 4, want);
			if (memcmp(want, atlas.rgba + ((size_t)(gy + y) * atlas.w + gx + x) * 4, 4)) {
				snprintf(why, n, "the greyed card's texel (%u, %u) is not the Storage card's greyed", x, y);
				return false;
			}
		}
	const uint8_t *tx = atlas.rgba + ((size_t)(gy + 96) * atlas.w + gx + 96) * 4;
	const uint32_t p = px[(size_t)(cq->y + 96) * W + (unsigned)cq->x + 96];
	for (unsigned c = 0; c < 3; c++)
		if (abs((int)(p >> (16 - 8 * c) & 0xff) - (int)tx[c]) > 1) {
			snprintf(why, n, "the cover's middle pixel %06x is not the greyed texel %02x", p & 0xffffff, tx[0]);
			return false;
		}
	static const unsigned lines[4] = { 720, 1080, 1440, 2160 };
	for (unsigned k = 0; k < 4; k++) {
		const struct lib_geom g = lib_geom_for(lines[k]);
		if (2 * g.store + 1 > g.large + 1) {
			snprintf(why, n, "at %u lines the greyed card does not fit under the Storage card", lines[k]);
			return false;
		}
	}
	snprintf(why, n, "the cover samples the greyed card at (%u, %u), its %u x %u texels the Storage card's greyed, the "
	         "middle pixel %06x", gx, gy, geom.store, geom.store, p & 0xffffff);
	return true;
}

/* 4. the folder a Delete passes (ctl: copy_list_dir's control) */
static bool check4(unsigned ctl, char *why, size_t n)
{
	/* USB drive 1's Astro Bot (title 1) */
	struct state s = store_state(&NS, 1, game_of(&NS, 1));
	listed(&NS, t[1].dir, 0, NULL, 0, false);
	const enum ui_nav_res r1 = ui_nav(&s, NT, 0, 0, 0, false, true);
	ui_nav(&s, NT, 0, 1, 0, false, false);
	const enum ui_nav_res r2 = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r1 != NAV_MOVED || r2 != NAV_COPY || !s.copy_list || s.copy_act != SET_ACT_DELETE || s.copy_title != 1 ||
	    s.copy_store != 1 || s.sdel_on || !s.slist) {
		snprintf(why, n, "the answer: %d %d, list %d, act %u, title %d, storage %u", r1, r2, s.copy_list, s.copy_act,
		         s.copy_title, s.copy_store);
		return false;
	}
	char target[16] = "x";
	if (!set_ask_target(&NS, (enum set_act)s.copy_act, s.copy_row, target, sizeof target) || target[0]) {
		snprintf(why, n, "the answer names a target \"%s\"", target);
		return false;
	}
	const char *d1 = copy_list_dir(&NS, s.copy_title, s.copy_store, s.copy_dir, t, NT, ctl);
	if (!d1 || strcmp(d1, t[1].dir)) {
		snprintf(why, n, "USB drive 1's Astro Bot passes %s, its folder is %s", d1 ? d1 : "(none)", t[1].dir);
		return false;
	}
	s = store_state(&NS, 0, game_of(&NS, 0));
	listed(&NS, t[0].dir, 0, NULL, 0, false);
	ui_nav(&s, NT, 0, 0, 0, false, true);
	ui_nav(&s, NT, 0, 1, 0, false, false);
	if (ui_nav(&s, NT, 0, 0, 0, false, true) != NAV_COPY || s.copy_title != 0 || s.copy_store != 0) {
		snprintf(why, n, "console storage's Astro Bot: no answer");
		return false;
	}
	const char *d0 = copy_list_dir(&NS, s.copy_title, s.copy_store, s.copy_dir, t, NT, ctl);
	if (!d0 || strcmp(d0, t[0].dir)) {
		snprintf(why, n, "console storage's Astro Bot passes %s", d0 ? d0 : "(none)");
		return false;
	}
	if (copy_list_dir(&NS, 1, 0, t[1].dir, t, NT, ctl) || copy_list_dir(&NS, 1, 2, t[1].dir, t, NT, ctl)) {
		snprintf(why, n, "a folder for a storage that does not hold the title");
		return false;
	}
	snprintf(why, n, "USB drive 1: %s; console storage: %s; another storage: none", d1, d0);
	return true;
}

/* 5. the navigation (nav: ui_nav, or the control's); part: 0 the NTFS title, 1 the title copying, 2 an empty list
 * (ok asks nothing on each), 3 the question's own keys */
static enum ui_nav_res nav_asks_any(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	if (ok && s->slist && !s->sdel_on) {    /* the defect: asks whatever the title, or with none */
		s->sdel_on = true;
		s->sdel_sel = 0;
		s->sdel_title = s->slgame >= 0 ? s->set->game[s->slgame].title : -1;
		return NAV_MOVED;
	}
	return ui_nav(s, nt, dx, dy, sh, back, ok);
}
static enum ui_nav_res nav_back_keeps(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	if (back && s->sdel_on)
		return NAV_NONE;        /* the defect: back leaves the question open */
	return ui_nav(s, nt, dx, dy, sh, back, ok);
}
static bool check5(nav_fn nav, unsigned part, char *why, size_t n)
{
	struct state s;
	if (part == 0) {
		s = store_state(&NS, 2, game_of(&NS, 4));
		const bool ok = nav(&s, NT, 0, 0, 0, false, true) == NAV_NONE && !s.sdel_on;
		snprintf(why, n, ok ? "ok on the NTFS title asks nothing" : "ok on the NTFS title asked");
		return ok;
	}
	if (part == 1) {
		s = store_state(&CS, 1, game_of(&CS, 3));
		const bool ok = nav(&s, NT, 0, 0, 0, false, true) == NAV_NONE && !s.sdel_on;
		snprintf(why, n, ok ? "ok on the title copying asks nothing" : "ok on the title copying asked");
		return ok;
	}
	if (part == 2) {
		static struct settings ES;
		static struct sys_facts ef;
		ef = NF;
		ef.ngames = 0;
		settings_build(&ef, &ES);
		s = store_state(&ES, 0, -1);
		const bool ok = nav(&s, NT, 0, 0, 0, false, true) == NAV_NONE && !s.sdel_on;
		snprintf(why, n, ok ? "ok in an empty list asks nothing" : "ok in an empty list asked");
		return ok;
	}
	/* back closes; Keep closes; left and the shoulders do nothing */
	listed(&NS, t[2].dir, 0, NULL, 0, false);
	s = store_state(&NS, 0, game_of(&NS, 2));
	nav(&s, NT, 0, 0, 0, false, true);
	if (nav(&s, NT, -1, 0, 0, false, false) != NAV_NONE || nav(&s, NT, 0, 0, 1, false, false) != NAV_NONE ||
	    !s.sdel_on || s.sec != SEC_SETTINGS) {
		snprintf(why, n, "left or a shoulder moved the question");
		return false;
	}
	if (nav(&s, NT, 0, 0, 0, true, false) != NAV_MOVED || s.sdel_on || !s.slist || s.slgame != game_of(&NS, 2)) {
		snprintf(why, n, "back did not close the question to the list");
		return false;
	}
	nav(&s, NT, 0, 0, 0, false, true);
	nav(&s, NT, 0, 1, 0, false, false);
	nav(&s, NT, 0, -1, 0, false, false);
	if (nav(&s, NT, 0, 0, 0, false, true) != NAV_MOVED || s.sdel_on || !s.slist) {
		snprintf(why, n, "Keep answered or did not close");
		return false;
	}
	snprintf(why, n, "back and Keep close to the list; left and shoulders held");
	return true;
}

/* 8. a drive pulled while the question is open (the review of 2026-12-01): the library D on USB drive 1, Alpha and
 * Charlie on console storage; console storage's list, Alpha focused, ok; the settings rebuilt in place without the
 * drive (the games' indices move: Alpha's old index is Charlie's). The question either closes or still names Alpha
 * (its drawing), and its answer never deletes a title other than the one named. Then the list emptied (Alpha and
 * Charlie gone): the question closes. ctl: COPY_LCTL_FROM_SLGAME (the title named by the list's focus index) and
 * COPY_LCTL_NO_SYNC (nothing re-found or closed), 0 in the launcher */
static bool check8(unsigned ctl, char *why, size_t n)
{
	static struct title t3[3];
	static const char *const nm[3] = { "D", "Alpha", "Charlie" };
	memset(t3, 0, sizeof t3);
	static struct sys_facts f;
	f = NF;
	f.ngames = 0;
	memset(f.tsum, 0, sizeof f.tsum);
	f.ndrives = 1;
	for (unsigned i = 0; i < 3; i++) {
		snprintf(t3[i].name, sizeof t3[i].name, "%s", nm[i]);
		snprintf(t3[i].dir, sizeof t3[i].dir, "/user/app/%c", nm[i][0]);
		t3[i].game = true;
		struct set_game *gm = &f.game[f.ngames++];
		snprintf(gm->name, sizeof gm->name, "%s", nm[i]);
		snprintf(gm->dir, sizeof gm->dir, "%s", t3[i].dir);
		gm->store = i == 0 ? 1 : 0;
		gm->slot = (int)i;
		gm->state = SET_SIZE_DONE;
		gm->size = gm->largest = (unsigned long long)(60 - 10 * i) * GB;
		gm->title = (int)i;
	}
	static struct settings SX, SB, SE;
	settings_build(&f, &SX);
	struct state s = store_state(&SX, 0, game_of(&SX, 1));
	if (ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_MOVED || !s.sdel_on || s.sdel_title != 1) {
		snprintf(why, n, "ok on Alpha asked nothing");
		return false;
	}
	/* the drive pulled: D gone, the settings rebuilt in the same place (launcher.c g_set) */
	static struct sys_facts fb;
	fb = f;
	fb.ndrives = 0;
	memmove(&fb.game[0], &fb.game[1], 2 * sizeof fb.game[0]);
	fb.ngames = 2;
	settings_build(&fb, &SB);
	SX = SB;
	if (s.slgame >= 0 && SX.game[s.slgame].title == 1) {
		snprintf(why, n, "the rebuild did not move Alpha's index (the scenario is void)");
		return false;
	}
	set_del_sync(&s, ctl & COPY_LCTL_NO_SYNC);
	if (s.sdel_on) {
		const int gi = set_del_index(&SX, &s, ctl & COPY_LCTL_FROM_SLGAME);
		const char *named = gi >= 0 ? SX.game[gi].name : "(none)";
		struct layers L;
		render(&s, &L);
		if (gi < 0 || SX.game[gi].title != 1 || count_text(&L.over, UI_TITLE, "Delete Charlie?") ||
		    !count_text(&L.over, UI_TITLE, "Delete Alpha?")) {
			snprintf(why, n, "the question still open names %s (drawn: Alpha %u, Charlie %u)", named,
			         count_text(&L.over, UI_TITLE, "Delete Alpha?"), count_text(&L.over, UI_TITLE, "Delete Charlie?"));
			return false;
		}
		listed(&SX, t3[1].dir, 0, NULL, 0, false);
		ui_nav(&s, 3, 0, 1, 0, false, false);
		if (ui_nav(&s, 3, 0, 0, 0, false, true) != NAV_COPY) {
			snprintf(why, n, "Delete not answered (the scenario is void)");
			return false;
		} else {
			const char *d = copy_list_dir(&SX, s.copy_title, s.copy_store, s.copy_dir, t3, 3, 0);
			if (s.copy_title != SX.game[gi].title || !d || strcmp(d, t3[SX.game[gi].title].dir)) {
				snprintf(why, n, "the question names %s, the answer deletes %s", named, d ? d : "(none)");
				return false;
			}
		}
	}
	/* the list emptied while the question is open */
	SX = SB;
	s = store_state(&SX, 0, game_of(&SX, 1));
	ui_nav(&s, 3, 0, 0, 0, false, true);
	static struct sys_facts fe;
	fe = fb;
	fe.ngames = 0;
	settings_build(&fe, &SE);
	SX = SE;
	set_del_sync(&s, ctl & COPY_LCTL_NO_SYNC);
	if (s.sdel_on) {
		snprintf(why, n, "the question stays open over an empty list");
		return false;
	}
	snprintf(why, n, "after the drive pulled the question names Alpha and deletes /user/app/A; an emptied list closes it");
	return true;
}

/* 10. a library read again under the Storage model (the second review of 2026-12-01): the model built from the old
 * library (X, A, B: library indices 0, 1, 2), the library now (A, B: 0, 1). The question opened on A (its old index 1,
 * which is B's now): it names A, and its answer deletes A's folder or nothing (copy_list_dir refuses an index whose
 * folder is not the one asked about); then the model rebuilt from the new library: the question re-found on A's new
 * index (or closed), never "Delete B?", and its answer deletes /user/app/A. ctl: COPY_LCTL_NO_IDENTITY (the control:
 * the library index trusted, the folder not compared), 0 in the launcher */
static bool check10(unsigned ctl, char *why, size_t n)
{
	static struct title tn[2];
	static const char *const old[3] = { "X", "A", "B" };
	memset(tn, 0, sizeof tn);
	for (unsigned i = 0; i < 2; i++) {
		snprintf(tn[i].name, sizeof tn[i].name, "%s", old[i + 1]);
		snprintf(tn[i].dir, sizeof tn[i].dir, "/user/app/%s", old[i + 1]);
		tn[i].game = true;
	}
	static struct sys_facts fo, fn;
	fo = NF;
	fo.ngames = 0;
	memset(fo.tsum, 0, sizeof fo.tsum);
	for (unsigned i = 0; i < 3; i++) {
		struct set_game *gm = &fo.game[fo.ngames++];
		snprintf(gm->name, sizeof gm->name, "%s", old[i]);
		snprintf(gm->dir, sizeof gm->dir, "/user/app/%s", old[i]);
		gm->store = 0;
		gm->slot = -1;
		gm->state = SET_SIZE_DONE;
		gm->size = gm->largest = (unsigned long long)(30 - 10 * i) * GB;
		gm->title = (int)i;
	}
	fn = fo;
	memmove(&fn.game[0], &fn.game[1], 2 * sizeof fn.game[0]);
	fn.ngames = 2;
	fn.game[0].title = 0;
	fn.game[1].title = 1;
	static struct settings SX, SN;
	settings_build(&fo, &SX);       /* the old library's model, still up after the read */
	settings_build(&fn, &SN);
	struct state s = store_state(&SX, 0, game_of(&SX, 1));
	if (ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_MOVED || !s.sdel_on) {
		snprintf(why, n, "ok on A asked nothing");
		return false;
	}
	struct layers L;
	render(&s, &L);
	if (!count_text(&L.over, UI_TITLE, "Delete A?") || count_text(&L.over, UI_TITLE, "Delete B?")) {
		snprintf(why, n, "the question does not name A");
		return false;
	}
	struct state a = s;             /* answered at once, on the old model with the new library */
	listed(&SX, "/user/app/A", 0, NULL, 0, false);
	ui_nav(&a, 2, 0, 1, 0, false, false);
	if (ui_nav(&a, 2, 0, 0, 0, false, true) != NAV_COPY) {
		snprintf(why, n, "Delete not answered (the scenario is void)");
		return false;
	} else {
		const char *d = copy_list_dir(&SX, a.copy_title, a.copy_store, a.copy_dir, tn, 2, ctl);
		if (d && strcmp(d, "/user/app/A")) {
			snprintf(why, n, "\"Delete A?\" deletes %s (the old model, the new library)", d);
			return false;
		}
	}
	SX = SN;                        /* the model rebuilt on the new library (launcher.c after library_adopt) */
	set_del_sync(&s, ctl & COPY_LCTL_NO_IDENTITY);
	if (s.sdel_on) {
		const int gi = set_del_index(&SX, &s, ctl & COPY_LCTL_NO_IDENTITY);
		render(&s, &L);
		if (gi < 0 || strcmp(SX.game[gi].name, "A") || count_text(&L.over, UI_TITLE, "Delete B?")) {
			snprintf(why, n, "after the rebuild the question names %s", gi >= 0 ? SX.game[gi].name : "(none)");
			return false;
		}
		listed(&SX, "/user/app/A", 0, NULL, 0, false);
		ui_nav(&s, 2, 0, 1, 0, false, false);
		if (ui_nav(&s, 2, 0, 0, 0, false, true) != NAV_COPY) {
			snprintf(why, n, "after the rebuild Delete not answered (the scenario is void)");
			return false;
		} else {
			const char *d = copy_list_dir(&SX, s.copy_title, s.copy_store, s.copy_dir, tn, 2, ctl);
			if (!d || strcmp(d, "/user/app/A")) {
				snprintf(why, n, "after the rebuild \"Delete A?\" deletes %s", d ? d : "nothing");
				return false;
			}
		}
	}
	snprintf(why, n, "\"Delete A?\" on the old model deletes nothing; after the rebuild it is re-found and deletes /user/app/A");
	return true;
}

/* 9. leaving Settings closes the question (home.html clears set.sl; launcher.c calls set_del_sync after every
 * rebuild of the settings): Home shown with the question open, then Settings again: no question (ctl:
 * COPY_LCTL_NO_SYNC, the control) */
static bool check9(unsigned ctl, char *why, size_t n)
{
	struct state s = store_state(&NS, 0, game_of(&NS, 2));
	ui_nav(&s, NT, 0, 0, 0, false, true);
	if (!s.sdel_on) {
		snprintf(why, n, "ok asked nothing");
		return false;
	}
	s.sec = SEC_HOME;               /* the screen changed under the question (Home, a title starting) */
	set_del_sync(&s, ctl);
	s.sec = SEC_SETTINGS;
	if (s.sdel_on) {
		snprintf(why, n, "the question still open when Settings comes back");
		return false;
	}
	snprintf(why, n, "closed when Settings was left");
	return true;
}

/* 6. Play refused for the title deleted from Settings (ctl: copy_list_dir's) */
static bool check6(unsigned ctl, char *why, size_t n)
{
	struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.op = COPY_OP_DELETE;
	r.pid = 1;
	const char *run_dir = copy_list_dir(&NS, 1, 1, t[1].dir, t, NT, ctl);     /* USB drive 1's Astro Bot */
	char line[200];
	const bool drive = copy_play_refused(&r, run_dir, t[1].dir, t[1].name, line, sizeof line, 0);
	if (!drive || strcmp(line, "Astro Bot is being deleted")) {
		snprintf(why, n, "Play of the drive's Astro Bot not refused (\"%s\")", line);
		return false;
	}
	if (copy_play_refused(&r, run_dir, t[0].dir, t[0].name, line, sizeof line, 0)) {
		snprintf(why, n, "Play of the console's Astro Bot refused");
		return false;
	}
	snprintf(why, n, "the drive's refused (\"Astro Bot is being deleted\"), the console's plays");
	return true;
}

/* 7. copy_list_text (pctl: copy_view_pause's) */
static bool check7(unsigned pctl, char *why, size_t n)
{
	struct copy_view v;
	char val[24], note[96];
	struct { const char *op, *target, *from; bool paused; const char *val, *note; } c[] = {
		{ "copy", "console", "USB drive 1", false, "Copying 33%", "Copying to console storage: 33%." },
		{ "move", "usb0", "console storage", false, "Moving 33%", "Moving to USB drive 1: 33%." },
		{ "copy", "console", "USB drive 1", true, "Paused", "Paused while playing." },
		{ "delete", "", "console storage", false, "Deleting", "Deleting from console storage." },
		{ "delete", "", "console storage", true, "Paused", "Paused while playing." },
	};
	for (unsigned k = 0; k < sizeof c / sizeof c[0]; k++) {
		copy_view_make(&v, 3, c[k].op, c[k].target, c[k].from, 330 * GB / 100, 10 * GB, 0);
		copy_view_pause(&v, c[k].paused, pctl);
		copy_list_text(&v, val, sizeof val, note, sizeof note);
		if (strcmp(val, c[k].val) || strcmp(note, c[k].note)) {
			snprintf(why, n, "%s%s: \"%s\" / \"%s\", want \"%s\" / \"%s\"", c[k].op, c[k].paused ? " paused" : "", val, note,
			         c[k].val, c[k].note);
			return false;
		}
	}
	/* a delete's files: the rate as a copy's; none while it finishes */
	static struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.op = COPY_OP_DELETE;
	r.removing = true;
	r.gone_of = 721;
	for (unsigned k = 0; k < 2; k++) {
		r.gone = k ? 721 : 312;
		copy_view_make(&v, 3, "delete", "", "USB drive 1", 0, 0, 0);
		copy_view_removal(&v, &r, "USB drive 1");
		copy_list_text(&v, val, sizeof val, note, sizeof note);
		if (strcmp(val, k ? "Deleting" : "Deleting 43%") ||
		    strcmp(note, k ? "Deleting from USB drive 1." : "Deleting from USB drive 1: 43%.")) {
			snprintf(why, n, "a delete's files, %llu of 721: \"%s\" / \"%s\"", r.gone, val, note);
			return false;
		}
	}
	copy_view_make(&v, 3, "delete", "", "console storage", 0, 0, 0);
	copy_view_held(&v, 0);          /* one that waits for the open title: a paused run's words, and a cancel */
	copy_list_text(&v, val, sizeof val, note, sizeof note);
	snprintf(why, n, "copy, move, paused, delete, paused delete, held under a title: \"%s\" / \"%s\", waiting %d", val, note, v.waiting);
	return v.waiting && !strcmp(val, "Paused") && !strcmp(note, "Paused while playing.");
}

/* ---- Delete on every storage (2026-12-23) ---- */

/* The title page of library title ti, as copy_draw_test's page_state */
static struct state page_of(const struct settings *st, unsigned ti)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .page_f = 1,
	                   .page_o = 1, .pad = true, .set = st, .move_e = 1.0f, .lsel = ti };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}
/* NF with the internal SSD, Sample (title 2) on it, both USB drives as they are: rows console, SSD, USB drive 1, 2 */
static struct sys_facts XF;
static struct settings XS;
static void ssd_facts(void)
{
	XF = NF;
	XF.ssd = true;
	XF.ssd_at = (struct set_drive){ .free = 212 * GB, .total = 512 * GB };
	snprintf(XF.ssd_at.fs, sizeof XF.ssd_at.fs, "btrfs");
	XF.game[2].store = SET_SSD;
	XF.tsum[SET_SSD] = (struct set_tsum){ .n = 1, .bytes = XF.game[2].size };
	XF.tsum[0].n--;
	XF.tsum[0].bytes -= XF.game[2].size;
	settings_build(&XF, &XS);
}
/* A damaged title added to facts f */
static void add_bad(struct sys_facts *f, unsigned store, const char *dir, const char *bad)
{
	struct set_game *gm = &f->game[f->ngames++];
	memset(gm, 0, sizeof *gm);
	snprintf(gm->name, sizeof gm->name, "%.127s", strrchr(dir, '/') + 1);
	snprintf(gm->dir, sizeof gm->dir, "%s", dir);
	snprintf(gm->bad, sizeof gm->bad, "%s", bad);
	gm->store = store;
	gm->slot = gm->title = -1;
	gm->state = SET_SIZE_DONE;
	gm->size = gm->largest = 12 * GB;
}

/* 11. Options' storage actions by storage: the console Move + Delete, USB drive 1 and the SSD Copy + Delete, NTFS Copy
 * and Delete off, "Read only" */
static bool check11(unsigned sctl, char *why, size_t n)
{
	static const struct { int title; enum set_act k; bool del_off; } c[] = {
		{ 0, SET_ACT_MOVE, false }, { 1, SET_ACT_COPY, false }, { 2, SET_ACT_COPY, false }, { 4, SET_ACT_COPY, true },
	};
	static struct settings s;
	s = XS;
	s.ctl = sctl;
	for (unsigned i = 0; i < 4; i++) {
		struct set_opt o[SET_OPTS];
		const unsigned no = set_opts(&s, c[i].title, o);
		snprintf(why, n, "title %d: %u actions, \"%s\"%s, \"%s\"%s \"%s\"", c[i].title, no, o[0].label, o[0].off ? " off" : "",
		         o[1].label, o[1].off ? " off" : "", o[1].value);
		if (no != 2 || o[0].k != c[i].k || o[0].off || o[1].k != SET_ACT_DELETE || o[1].off != c[i].del_off ||
		    strcmp(o[1].value, c[i].del_off ? "Read only" : ""))
			return false;
	}
	snprintf(why, n, "Delete on the console, USB drive 1 and the SSD; off on NTFS, \"Read only\"");
	return true;
}

/* 12. another title worked on: the off rows say what is done with it (on NTFS Delete stays "Read only") */
static bool check12(unsigned sctl, char *why, size_t n)
{
	static struct sys_facts f;
	static struct settings s;
	static const char *const want[SET_NBUSY] = { "Astro Bot is copying", "Astro Bot is moving", "Astro Bot is being deleted",
	                                             "Astro Bot is waiting" };
	f = XF;
	f.copy_on = true;
	f.copy_title = 0;
	snprintf(f.copy_name, sizeof f.copy_name, "Astro Bot");
	for (unsigned b = 0; b < SET_NBUSY; b++) {
		f.copy_busy = (enum set_busy)b;
		settings_build(&f, &s);
		s.ctl = sctl;
		struct set_opt o[SET_OPTS], r[SET_OPTS];
		set_opts(&s, 2, o);
		set_opts(&s, 4, r);
		snprintf(why, n, "%u: \"%s\", \"%s\"; on NTFS \"%s\"", b, o[0].value, o[1].value, r[1].value);
		if (!o[0].off || !o[1].off || strcmp(o[0].value, want[b]) || strcmp(o[1].value, want[b]) || strcmp(r[1].value, "Read only"))
			return false;
	}
	return true;
}

/* 13. Move with the SSD's row above the drives': its question lists the drives alone, and its first answer goes to usb0 */
static bool check13(unsigned sctl, char *why, size_t n)
{
	static struct settings s;
	static struct set_ask a;
	s = XS;
	s.ctl = sctl;
	char tg[16] = "", keep[16] = "";
	set_ask_make(&s, 0, SET_ACT_MOVE, &a);
	const bool t1 = set_ask_target(&s, SET_ACT_MOVE, 1, tg, sizeof tg), t0 = set_ask_target(&s, SET_ACT_MOVE, 0, keep, sizeof keep);
	snprintf(why, n, "%u rows, the first \"%s\", its target \"%s\"", a.n, a.n > 1 ? a.row[1].label : "", tg);
	return a.n == 3 && strstr(a.row[1].label, "USB drive 1") && strstr(a.row[2].label, "USB drive 2") && a.row[2].off && t1 &&
	       !strcmp(tg, "usb0") && !t0;
}

/* 14. Storage's rows with the SSD: their order, names, ids, values and lists; and when it is mounted (its /proc/mounts
 * line, no other). parse: set_ssd_parse, or the control's (any line that holds the path) */
typedef bool (*ssd_fn)(const char *, char *, size_t);
static bool ssd_any(const char *text, char *fs, size_t n)
{
	snprintf(fs, n, "btrfs");
	return strstr(text, SET_SSD_MP) != NULL;
}
static bool check14(ssd_fn parse, char *why, size_t n)
{
	const struct set_cat *c = &XS.cat[XS.store_cat];
	static const struct { const char *name; unsigned id; } w[4] = { { "Console storage", 0 }, { "Internal SSD", SET_SSD },
	                                                                { "USB drive 1", 1 }, { "USB drive 2", 2 } };
	for (unsigned r = 0; r < 4; r++)
		if (c->n != 4 || strncmp(c->row[r].label, w[r].name, strlen(w[r].name)) || XS.store_id[r] != w[r].id) {
			snprintf(why, n, "row %u of %u: \"%s\", storage %u", r, c->n, c->row[r].label, XS.store_id[r]);
			return false;
		}
	if (strcmp(c->row[1].value, "212 GB free") || XS.nord[1] != 1 || XS.game[XS.ord[1][0]].title != 2 || XS.store_ro[1]) {
		snprintf(why, n, "the SSD's row: \"%s\", %u titles", c->row[1].value, XS.nord[1]);
		return false;
	}
	char fs[8];
	const bool on = parse("/dev/a / ext4 rw 0 0\n/dev/nvme0n1p3 /mnt/ext1 btrfs ro 0 0\n", fs, sizeof fs) && !strcmp(fs, "btrfs"),
	           other = parse("/dev/nvme0n1p3 /mnt/ext10 btrfs ro 0 0\n/dev/b /run/mnt/ext1 btrfs ro 0 0\n", fs, sizeof fs),
	           none = parse("", fs, sizeof fs);
	static struct sys_facts f;
	static struct settings s;
	f = XF;
	f.ssd = false;
	settings_build(&f, &s);
	snprintf(why, n, "console, Internal SSD (\"%s\"), USB drives 1 and 2; mounted %d, other mounts %d, none %d; away: %u rows",
	         c->row[1].value, on, other, none, s.cat[s.store_cat].n);
	return on && !other && !none && s.cat[s.store_cat].n == 3 && s.store_id[1] == 1;
}

/* 15. Delete waits for the list of its own folder, in both questions: off ("Checking") with none, with one going, with
 * another folder's; "Waiting" and why while the internal SSD is busy; "Not available" and why for a folder ariel_copy refuses; on once listed */
static bool check15(unsigned sctl, char *why, size_t n)
{
	static struct settings s;
	static struct set_ask a;
	static struct set_del_lay dl;
	const struct set_game *gm = &XS.game[game_of(&XS, 1)];
	for (unsigned k = 0; k < 6; k++) {
		s = XS;
		s.ctl = sctl;
		listed(&s, k == 2 ? t[0].dir : t[1].dir, 0, NULL, 0, false);
		s.nest.at = k == 0 ? NEST_NONE : k == 1 ? NEST_READING : k == 3 ? NEST_FAILED : k == 5 ? NEST_WAITS : NEST_READY;
		snprintf(s.nest.why, sizeof s.nest.why, "%s", k == 3 ? "its folder is one the console keeps" : "");
		const bool on = k == 4;
		const char *val = on ? "" : k == 3 ? "Not available" : k == 5 ? "Waiting" : "Checking";
		set_ask_make(&s, 1, SET_ACT_DELETE, &a);
		set_del_layout(&font, &s, 2, gm, 0, H, &dl);
		struct state p = page_of(&s, 1), l = store_state(&s, 2, game_of(&s, 1));
		p.pact = PACT_OPT;
		p.pask = SET_ACT_DELETE;
		ui_nav(&p, NT, 0, 1, 0, false, false);
		ui_nav(&l, NT, 0, 0, 0, false, true);
		ui_nav(&l, NT, 0, 1, 0, false, false);
		snprintf(why, n, "case %u: Options' row off %d \"%s\", reached %u; Storage's off %d \"%s\", reached %u", k, a.row[1].off,
		         a.row[1].value, p.pasel, dl.off, dl.value, l.sdel_sel);
		if (a.row[1].off == on || strcmp(a.row[1].value, val) || p.pasel != on || dl.off == on || strcmp(dl.value, val) ||
		    !l.sdel_on || l.sdel_sel != on)
			return false;
		if (k == 3 && (!strstr(a.sub, "It cannot be deleted: its folder is one the console keeps.") ||
		               !strstr(dl.note, "It cannot be deleted: its folder is one the console keeps."))) {
			snprintf(why, n, "a refused folder's words: \"%s\" / \"%s\"", a.sub, dl.note);
			return false;
		}
		if (k == 5 && (strcmp(a.sub, "Its folder is read when the internal SSD is free.") || !strstr(dl.note, a.sub))) {
			snprintf(why, n, "the words while the SSD is busy: \"%s\" / \"%s\"", a.sub, dl.note);
			return false;
		}
	}
	snprintf(why, n, "off with no list, one going, another folder's or a refused one; on once listed");
	return true;
}

/* 16. what else goes, in both questions' lines (joined again): nothing, two games, many ("and N more", the counts
 * adding up, whole), a folder of games. ctl: NEST_CTL_ALL_NAMES */
static const char *const nest_names[NEST_NAMES] = {
	"Glass Orchard", "The Lantern Keeper's Long Winter", "Copper Valley", "Night Ferry", "Under the Salt Hills", "Small Engines",
	"A Map of Quiet Places", "Harbour Lights: Complete Edition", "Tin Rocket", "The Ninth Bell", "Paper Comet", "Slow Tide",
	"Marble Road", "Fieldwork", "Northern Line", "The Clockmaker's Daughter", "Wild Barley", "Low Orbit", "Red Kite",
	"Stone and Feather", "Echo Station", "Little Rivers", "The Long Way Down", "Ash Garden",
};
static void joined(char (*l)[200], unsigned nl, char *out, size_t n)
{
	out[0] = 0;
	for (unsigned k = 0; k < nl; k++)
		snprintf(out + strlen(out), n - strlen(out), "%s%s", k ? " " : "", l[k]);
}
static bool more_ok(const char *text, unsigned found)
{
	unsigned named = 0, more = 0;
	const char *m = strstr(text, " more. Everything in it is deleted.");
	for (unsigned k = 0; k < NEST_NAMES; k++) {
		char w[140];
		snprintf(w, sizeof w, "%s%s", k ? ", " : "holds: ", nest_names[k]);
		named += strstr(text, w) != NULL;
	}
	while (m && m > text && m[-1] != ' ')
		m--;
	return m && sscanf(m, "%u", &more) == 1 && named && named + more == found;
}
static bool check16(unsigned ctl, char *why, size_t n)
{
	static struct settings s;
	static struct set_ask a;
	static struct pask_lay pl;
	static struct set_del_lay dl;
	static char pg[2][2000];
	char ln[SET_NOTE_LINES][200];
	bool ok = true;
	nest_ctl = ctl;
	why[0] = 0;
	for (unsigned k = 0; k < 4 && ok; k++) {
		s = XS;
		listed(&s, t[1].dir, k == 1 ? 2 : k == 2 ? 40 : 0, nest_names, k == 1 ? 2 : k == 2 ? NEST_NAMES : 0, k == 3);
		set_ask_make(&s, 1, SET_ACT_DELETE, &a);
		pask_layout(&font, &a, H, &pl);
		joined(pl.sl, pl.ns, pg[0], sizeof pg[0]);
		set_del_layout(&font, &s, 2, &s.game[game_of(&s, 1)], 1, H, &dl);
		joined(ln, notice_wrap(&font, UI_LABEL, dl.note, set_pos().note_w, ln, SET_NOTE_LINES), pg[1], sizeof pg[1]);
		for (unsigned q = 0; q < 2 && ok; q++) {
			const char *x = pg[q];
			static const char two[] = "This folder also holds: Glass Orchard, The Lantern Keeper's Long Winter. Everything in it is deleted.",
			                  all[] = "The whole games folder goes. Everything in it is deleted.";
			const char *tail = k == 1 ? two : k == 3 ? all : "cannot be undone.";
			const size_t lt = strlen(tail), lx = strlen(x);
			ok = strstr(x, "Its saves stay; this cannot be undone.") &&
			     (k == 2 ? more_ok(x, 40) : lx >= lt && !strcmp(x + lx - lt, tail));
			if (!ok || k == 2)
				snprintf(why + strlen(why), n - strlen(why), "%s \"%.150s%s\"; ", q ? "Storage" : "Options",
				         lx > 150 ? x + lx - 150 : x, pl.ns > PASK_LINES ? " (too long)" : "");
		}
	}
	nest_ctl = 0;
	return ok;
}

/* 17. the storages change under the focus: USB drive 1's list stays on it when the SSD comes above it, and closes when
 * the drive goes; Move's focused drive (usb1) stays when usb0 goes, and falls back to Keep when it goes itself */
static bool check17(unsigned ctl, char *why, size_t n)
{
	static struct sys_facts f;
	static struct settings s;
	settings_build(&NF, &s);
	struct state l = store_state(&s, 1, game_of(&s, 3));
	settings_build(&XF, &s);
	set_store_follow(&l, 1, ctl);
	const unsigned r1 = l.srow;
	const bool open = l.slist && s.store_id[r1] == 1;
	f = XF;
	f.drive[0] = f.drive[1];
	f.ndrives = 1;
	settings_build(&f, &s);
	set_store_follow(&l, 1, ctl);
	const bool shut = !l.slist && !l.srow;
	f = XF;
	snprintf(f.drive[1].fs, sizeof f.drive[1].fs, "exfat");
	settings_build(&f, &s);
	struct state p = page_of(&s, 0);
	p.pact = PACT_OPT;
	p.pask = SET_ACT_MOVE;
	ui_nav(&p, NT, 0, 1, 0, false, false);
	ui_nav(&p, NT, 0, 1, 0, false, false);
	const unsigned was = p.pasel;
	f.drive[0] = f.drive[1];
	f.ndrives = 1;
	settings_build(&f, &s);
	set_ask_follow(&p, ctl);
	char tg[16] = "";
	set_ask_target(&s, SET_ACT_MOVE, p.pasel, tg, sizeof tg);
	f.ndrives = 0;
	settings_build(&f, &s);
	set_ask_follow(&p, ctl);
	snprintf(why, n, "USB drive 1's list at row %u, open %d; the drive gone: closed %d; Move's row %u answers \"%s\" with usb0 gone, "
	         "row %u with both", r1, open, shut, was, tg, p.pasel);
	return r1 == 2 && open && shut && was == 2 && !strcmp(tg, "usb1") && !p.pasel;
}

/* 18. damaged titles in a list: after the games, by name, why as the value, the note, no share in the titles' count, no
 * page action; Delete asks and answers with their own folder; on NTFS it asks nothing and says so; the one worked on is
 * known by its folder. bad: as they are, or the control's (the mark lost) */
static bool check18(bool mark, char *why, size_t n)
{
	static struct sys_facts f;
	static struct settings s;
	f = XF;
	add_bad(&f, 1, "/mnt/usb0/homebrew/Broken Lantern", mark ? "No eboot.bin" : "");
	add_bad(&f, 1, "/mnt/usb0/homebrew/Amber", mark ? "Damaged param.json" : "");
	add_bad(&f, 2, "/mnt/usb1/Old Copy", mark ? "No param.json" : "");
	settings_build(&f, &s);
	char o[200] = "";
	for (unsigned k = 0; k < s.nord[2]; k++)
		snprintf(o + strlen(o), sizeof o - strlen(o), "%s=%s; ", s.game[s.ord[2][k]].name, set_list_value(&s, s.ord[2][k]));
	snprintf(why, n, "%s", o);
	if (strcmp(o, "Astro Bot=70.3 GB; Ratchet=33 GB; Amber=Damaged param.json; Broken Lantern=No eboot.bin; "))
		return false;
	const int amber = s.ord[2][2];
	unsigned row;
	struct layers L;
	struct state l = store_state(&s, 2, amber);
	render(&l, &L);
	snprintf(why, n, "the panel or the hint on Amber, or a library title -1");
	if (!note_drawn(&L, "Damaged param.json: it cannot be played, so it is not in the Library.") ||
	    count_text(&L.over, UI_LABEL, "Delete") != 1 || count_text(&L.over, UI_LABEL, "Stored on") != 1 || set_game_of(&s, -1, &row) ||
	    memcmp(&s.store[2], &XS.store[2], sizeof s.store[2]))
		return false;
	listed(&s, "/mnt/usb0/homebrew/Amber", 0, NULL, 0, false);
	ui_nav(&l, NT, 0, 0, 0, false, true);
	render(&l, &L);
	const bool asked = count_text(&L.over, UI_TITLE, "Delete Amber?") == 1;
	ui_nav(&l, NT, 0, 1, 0, false, false);
	const enum ui_nav_res r = ui_nav(&l, NT, 0, 0, 0, false, true);
	struct copy_answer a;
	const bool got = copy_answer_of(&s, &l, t, NT, &a);
	snprintf(why, n, "Amber: asked %d, answered %d, %s \"%s\"", asked, r == NAV_COPY, got ? a.dir : "none", a.from);
	if (!asked || r != NAV_COPY || !got || a.op != COPY_OP_DELETE || strcmp(a.dir, "/mnt/usb0/homebrew/Amber") || a.title != -1 ||
	    a.store != 1 || strcmp(a.from, "USB drive 1") || copy_list_dir(&s, -1, 1, "/mnt/usb0/homebrew/Else", t, NT, 0) ||
	    copy_list_dir(&s, -1, 2, "/mnt/usb0/homebrew/Amber", t, NT, 0))
		return false;
	int old = -1;
	for (unsigned k = 0; k < s.ngames; k++)
		old = !strcmp(s.game[k].name, "Old Copy") ? (int)k : old;
	l = store_state(&s, 3, old);
	render(&l, &L);
	const bool ro = ui_nav(&l, NT, 0, 0, 0, false, true) == NAV_NONE && !l.sdel_on &&
	                note_drawn(&L, "No param.json: it cannot be played, so it is not in the Library. NTFS is never written, so it cannot "
	                               "be deleted here.");
	s.copy_on = true;
	s.copy_title = -1;
	snprintf(s.copy_dir, sizeof s.copy_dir, "/mnt/usb0/homebrew/Amber");
	const bool busy = set_game_busy(&s, &s.game[amber]) && !set_game_busy(&s, &s.game[old]) && !set_game_busy(&s, &s.game[0]);
	snprintf(why, n, "%s Amber deletes its own folder; on NTFS none %d; the one worked on alone %d", o, ro, busy);
	return ro && busy;
}

/* 19. the question asked again after a refusal: on the title's page, or on its row of Storage's list, Keep focused; not
 * on another title's, nor over an open menu */
typedef bool (*reask_fn)(struct state *, const char *, const struct title *, int);
static bool reask_anywhere(struct state *s, const char *dir, const struct title *tt, int nt)
{
	(void)dir;
	(void)tt;
	(void)nt;
	s->pask = SET_ACT_DELETE;       /* the defect: whatever the screen shows */
	return true;
}
static bool check19(reask_fn fn, char *why, size_t n)
{
	struct state p = page_of(&XS, 1), o = page_of(&XS, 2), m = page_of(&XS, 1), l = store_state(&XS, 2, game_of(&XS, 1)),
	             e = store_state(&XS, 2, game_of(&XS, 3));
	m.pmenu = true;
	const bool a = fn(&p, t[1].dir, t, NT) && p.pask == SET_ACT_DELETE && !p.pasel, b = fn(&o, t[1].dir, t, NT),
	           c = fn(&m, t[1].dir, t, NT), d = fn(&l, t[1].dir, t, NT) && l.sdel_on && !l.sdel_sel && !strcmp(l.sdel_dir, t[1].dir),
	           f = fn(&e, t[1].dir, t, NT);
	snprintf(why, n, "its page %d, another's %d, under a menu %d, its row %d, another row %d", a, b, c, d, f);
	return a && !b && !c && d && !f;
}

/* 20. an answered Delete starts ariel_copy on exactly that title's folder: from Options on the console, USB drive 1 and
 * the SSD, from Storage's lists on the three and for a damaged title, each pressed through ui_nav and started as
 * launcher.c copy_begin does (copy_answer_of, copy_quest_same, nest_ready, copy_ask_start) on a recorder: this program,
 * run as ariel_copy, writes its command line down: the folder the link leads to, with its --at. Then, the question open on USB drive 1's title and answered after: the
 * drive left; another drive in its slot (the title's link to another folder); the drive now USB drive 2 in the model:
 * nothing starts. wctl: COPY_WCTL_ANY_FOLDER */
static char self[4096], rec[64];
static struct title T[NT];
static bool begin_delete(struct settings *s, struct state *st, const struct copy_quest *q, unsigned wctl, char *line, size_t n)
{
	static struct copy_run r;
	struct copy_answer a;
	char err[256];
	line[0] = 0;
	unlink(rec);
	if (!copy_answer_of(s, st, T, NT, &a) || !copy_quest_same(q, a.dir, wctl) || !nest_ready(&s->nest, a.dir))
		return false;
	static struct copy_ask k;
	k = (struct copy_ask){ .on = true, .op = a.op, .with = nest_with(&s->nest), .at = q->at };
	snprintf(k.dir, sizeof k.dir, "%s", a.dir);
	snprintf(k.target, sizeof k.target, "%s", a.target);
	if (copy_ask_start(&r, self, "/R", &k, 0, err, sizeof err))
		return false;
	for (unsigned i = 0; i < 5000 && !(copy_poll(&r) & COPY_EV_END); i++)
		usleep(1000);
	FILE *f = fopen(rec, "r");
	if (f) {
		if (!fgets(line, (int)n, f))
			line[0] = 0;
		fclose(f);
	}
	return true;
}
/* The question on game g (dir its folder) opened and answered Delete. page: from Options, else Storage's list. mid: run
 * between the two (NULL: nothing). */
static bool press_delete(struct settings *s, int g, bool page, void (*mid)(struct settings *), unsigned wctl, char *line, size_t n)
{
	const struct set_game gm = s->game[g];
	unsigned row = 0;
	while (s->store_id[row] != gm.store)
		row++;
	struct state st = page ? page_of(s, (unsigned)gm.title) : store_state(s, row, g);
	bool ok = true, del = false;
	if (page) {
		st.pact = PACT_OPT;
		ok &= ui_nav(&st, NT, 0, 0, 0, false, true) == NAV_MOVED && st.pmenu;
		ok &= ui_nav(&st, NT, 0, 1, 0, false, false) == NAV_MOVED;
	}
	ok &= ui_nav(&st, NT, 0, 0, 0, false, true) == NAV_MOVED;
	const char *dir = set_quest_dir(&st, T, NT, &del);
	ok &= dir && del && !strcmp(dir, gm.dir);
	static struct copy_quest q;
	static struct copy_place read;          /* as the library read it */
	copy_place_of(gm.dir, &read);
	copy_quest_open(&q, gm.dir, &read);
	listed(s, gm.dir, 2, nest_names, 2, false);
	ok &= ui_nav(&st, NT, 0, 1, 0, false, false) == NAV_MOVED;
	if (mid)
		mid(s);
	ok &= ui_nav(&st, NT, 0, 0, 0, false, true) == NAV_COPY;
	return ok && begin_delete(s, &st, &q, wctl, line, n);
}
static char top[64];
static struct sys_facts RF;
static void mk(const char *rel)
{
	char p[300];
	snprintf(p, sizeof p, "%s/%s", top, rel);
	for (char *s = p + strlen(top) + 1; (s = strchr(s, '/')); *s++ = '/') {
		*s = 0;
		mkdir(p, 0755);
	}
	mkdir(p, 0755);
}
static void lead(const char *to)
{
	char l[200], d[200];
	snprintf(l, sizeof l, "%s/user/app/PPSA01002", top);
	snprintf(d, sizeof d, "%s/%s", top, to);
	unlink(l);
	if (to[0] && symlink(d, l))
		perror(l);
}
static void mid_left(struct settings *s) { (void)s; lead(""); }
static void mid_other(struct settings *s) { (void)s; lead("mnt/usb1/Other"); }
static void mid_slot(struct settings *s)
{
	static struct sys_facts f;
	const struct nest_view v = s->nest;
	f = RF;
	f.drive[0].slot = 3;
	for (unsigned k = 0; k < f.ngames; k++)
		f.game[k].store = f.game[k].store == 1 ? 4 : f.game[k].store;
	settings_build(&f, s);
	s->nest = v;
}
static int rm_one(const char *p, const struct stat *st, int flag, struct FTW *w)
{
	(void)st;
	(void)flag;
	(void)w;
	return remove(p);
}
/* 21. an answer that waits is cancelled from Storage's list: ok on the title, a library's or a damaged one, is
 * NAV_COPY_CANCEL with no question, and the hint is its page's row ("Cancel delete", "Cancel copy"); not on another title,
 * and not once it runs. sctl: SET_CTL_NO_CANCEL */
static bool check21(unsigned sctl, char *why, size_t n)
{
	static struct sys_facts f;
	static struct settings s;
	struct layers L;
	struct copy_view v;
	unsigned good = 0;
	why[0] = 0;
	for (unsigned k = 0; k < 4; k++) {      /* the library's title; the damaged one; a move; the damaged one, running */
		f = XF;
		add_bad(&f, 1, "/mnt/usb0/homebrew/Amber", "No eboot.bin");
		copy_view_make(&v, k == 1 || k == 3 ? -1 : 1, k == 2 ? "copy" : "delete", k == 2 ? "console" : "", "USB drive 1", 0, 0, 0);
		if (k != 3)
			copy_view_wait(&v, 0);
		f.copy_on = true;
		f.copy_title = v.title;
		f.copy_busy = k == 3 ? SET_BUSY_DELETE : SET_BUSY_WAIT;
		snprintf(f.copy_dir, sizeof f.copy_dir, "%s", v.title < 0 ? "/mnt/usb0/homebrew/Amber" : t[1].dir);
		copy_list_text(&v, f.copy_value, sizeof f.copy_value, f.copy_note, sizeof f.copy_note);
		settings_build(&f, &s);
		s.ctl = sctl;
		int amber = -1;
		for (unsigned i = 0; i < s.ngames; i++)
			amber = !strcmp(s.game[i].name, "Amber") ? (int)i : amber;
		struct state l = store_state(&s, 2, v.title < 0 ? amber : game_of(&s, 1)), o = store_state(&s, 2, game_of(&s, 3));
		l.copy = o.copy = &v;
		render(&l, &L);
		const unsigned hint = count_text(&L.over, UI_LABEL, k == 2 ? "Cancel copy" : "Cancel delete");
		const enum ui_nav_res r = ui_nav(&l, NT, 0, 0, 0, false, true);
		render(&o, &L);
		const bool other = count_text(&L.over, UI_LABEL, "Cancel delete") + count_text(&L.over, UI_LABEL, "Cancel copy") == 0 &&
		                   ui_nav(&o, NT, 0, 0, 0, false, true) == NAV_MOVED && o.sdel_on;
		good += other && (k == 3 ? !hint && r == NAV_NONE : hint == 1 && r == NAV_COPY_CANCEL) && l.slist && !l.sdel_on;
		snprintf(why + strlen(why), n - strlen(why), "case %u: hint %u, ok %d, another title asks %d; ", k, hint, (int)r, other);
	}
	return good == 4;
}
static bool check20(unsigned wctl, char *why, size_t n)
{
	snprintf(top, sizeof top, "/tmp/copy_store_test.XXXXXX");
	if (!mkdtemp(top))
		return false;
	mk("user/app/PPSA01001");
	mk("mnt/usb0/homebrew/A");
	mk("mnt/usb1/Other");
	mk("mnt/usb0/homebrew/Amber");
	mk("mnt/ext1/Sample");
	lead("mnt/usb0/homebrew/A");
	char p[200], d[200], line[5000], want[5000];
	snprintf(p, sizeof p, "%s/user/app/PPSA02000", top);
	snprintf(d, sizeof d, "%s/mnt/ext1/Sample", top);
	bool ok = !symlink(d, p);
	memcpy(T, t, sizeof T);
	RF = XF;
	for (unsigned i = 0; i < NT; i++) {
		snprintf(T[i].dir, sizeof T[i].dir, "%s%s", top, t[i].dir);
		snprintf(RF.game[i].dir, sizeof RF.game[i].dir, "%s", T[i].dir);
	}
	snprintf(d, sizeof d, "%s/mnt/usb0/homebrew/Amber", top);
	add_bad(&RF, 1, d, "No eboot.bin");
	static struct settings s;
	unsigned good = 0;
	why[0] = 0;
	static const struct { int g; bool page; } c[] = { { 0, true }, { 1, true }, { 2, true }, { 0, false }, { 1, false }, { 2, false },
	                                                  { NT, false } };
	for (unsigned k = 0; k < 7; k++) {
		settings_build(&RF, &s);
		static struct copy_place at;
		copy_place_of(RF.game[c[k].g].dir, &at);
		snprintf(want, sizeof want, "--root /R --with-nested 2 --at %llu:%llu delete %s", (unsigned long long)at.mnt,
		         (unsigned long long)at.ino, at.real);
		const bool r = press_delete(&s, c[k].g, c[k].page, NULL, wctl, line, sizeof line);
		good += r && !strcmp(line, want);
		if ((!r || strcmp(line, want)) && !why[0])
			snprintf(why, n, "case %u: started %d \"%s\", wanted \"%s\"; ", k, r, line, want);
	}
	/* the drive changed between the question and the answer: from Options and from the list */
	unsigned none = 0;
	static void (*const mid[3])(struct settings *) = { mid_left, mid_other, mid_slot };
	for (unsigned k = 0; k < 5; k++) {      /* (the slot's change alone is the list's: Options asks about the title) */
		lead("mnt/usb0/homebrew/A");
		settings_build(&RF, &s);
		const bool r = press_delete(&s, 1, k < 2, mid[k < 2 ? k : k - 2], wctl, line, sizeof line);
		none += !r;
		if (r)
			snprintf(why + strlen(why), n - strlen(why), "the drive changed (%u): \"%.120s\"; ", k, line);
	}
	nftw(top, rm_one, 16, FTW_DEPTH | FTW_PHYS);
	unlink(rec);
	snprintf(why + strlen(why), n - strlen(why), "%u of 7 started on their own folder; %u of 5 refused after the drive changed", good,
	         none);
	return ok && good == 7 && none == 5;
}

/* ---- the previews of 2026-12-23: made-up titles, each cover the test's gradient ---- */
static void delete_previews(const char *dir)
{
	static const char *const nm[NT] = { "Harbour Lights", "Paper Comet", "Slow Tide", "Copper Valley", "Night Ferry" };
	static struct sys_facts f;
	static struct settings s, c;
	struct layers L;
	struct state st;
	char name[80];
	f = XF;
	for (unsigned i = 0; i < NT; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", nm[i]);
		snprintf(f.game[i].name, sizeof f.game[i].name, "%s", nm[i]);
		snprintf(t[i].facts, sizeof t[i].facts, "PPSA0%u000   \xc2\xb7   Ready", i + 1);
	}
	add_bad(&f, 1, "/mnt/usb0/homebrew/Glass Orchard", "No eboot.bin");
	add_bad(&f, 1, "/mnt/usb0/homebrew/PPSA07777-app", "Damaged param.json");
	settings_build(&f, &s);
	static const unsigned width[2] = { 1920, 2560 };
	for (unsigned w = 0; w < 2; w++) {
		W = width[w];
#define SHOT(id) do { render(&st, &L); snprintf(name, sizeof name, "%s-%ux%u", id, W, H); preview(dir, name); } while (0)
		static const struct { const char *id; unsigned ti; } menu[3] = { { "1-options-usb", 1 }, { "2-options-ssd", 2 },
		                                                                 { "3-options-ntfs", 4 } };
		for (unsigned k = 0; k < 3; k++) {
			st = page_of(&s, menu[k].ti);
			st.pact = PACT_OPT;
			st.pmenu = true;
			SHOT(menu[k].id);
		}
		st = store_state(&s, 1, -1);
		st.slist = false;
		SHOT("4-storage-ssd-row");
		st = store_state(&s, 1, game_of(&s, 2));
		SHOT("5-ssd-titles");
		st = store_state(&s, 2, (int)s.ord[2][s.nord[2] - 1]);
		SHOT("6-list-damaged");
		static const struct { const char *id; unsigned found, named; bool root; } q[4] = {
			{ "plain", 0, 0, false }, { "two-games", 2, 2, false }, { "many-games", 31, NEST_NAMES, false }, { "games-folder", 3, 3, true },
		};
		for (unsigned k = 0; k < 4; k++) {
			c = s;
			listed(&c, t[1].dir, q[k].found, nest_names, q[k].named, q[k].root);
			st = page_of(&c, 1);
			st.pact = PACT_OPT;
			st.pask = SET_ACT_DELETE;
			char id[60];
			snprintf(id, sizeof id, "7-question-page-%s", q[k].id);
			SHOT(id);
			st = store_state(&c, 2, game_of(&c, 1));
			set_del_open(&st, st.slgame);
			st.sdel_sel = 1;
			snprintf(id, sizeof id, "8-question-storage-%s", q[k].id);
			SHOT(id);
		}
		c = s;
		c.nest.at = NEST_READING;
		snprintf(c.nest.dir, sizeof c.nest.dir, "%s", t[1].dir);
		st = page_of(&c, 1);
		st.pact = PACT_OPT;
		st.pask = SET_ACT_DELETE;
		SHOT("9-question-page-checking");
		/* a delete waiting for the error report: its page, its row, and another title's Options */
		static struct sys_facts wf;
		struct copy_view v;
		copy_view_make(&v, 1, "delete", "", "USB drive 1", 0, 0, 0);
		copy_view_wait(&v, 0);
		wf = f;
		wf.copy_on = true;
		wf.copy_title = 1;
		wf.copy_busy = SET_BUSY_WAIT;
		snprintf(wf.copy_name, sizeof wf.copy_name, "%s", nm[1]);
		copy_list_text(&v, wf.copy_value, sizeof wf.copy_value, wf.copy_note, sizeof wf.copy_note);
		settings_build(&wf, &c);
		st = page_of(&c, 1);
		st.copy = &v;
		SHOT("10-waiting-page");
		st = store_state(&c, 2, game_of(&c, 1));
		st.copy = &v;
		SHOT("11-waiting-storage");
		st = page_of(&c, 2);
		st.pact = PACT_OPT;
		st.pmenu = true;
		SHOT("12-waiting-other-options");
		/* a damaged title that waits, in its storage's list; a delete held by the open title */
		copy_view_make(&v, -1, "delete", "", "USB drive 1", 0, 0, 0);
		copy_view_wait(&v, 0);
		wf.copy_title = -1;
		snprintf(wf.copy_dir, sizeof wf.copy_dir, "/mnt/usb0/homebrew/Glass Orchard");
		snprintf(wf.copy_name, sizeof wf.copy_name, "Glass Orchard");
		settings_build(&wf, &c);
		int bad = 0;
		for (unsigned i = 0; i < c.ngames; i++)
			bad = !strcmp(c.game[i].name, "Glass Orchard") ? (int)i : bad;
		st = store_state(&c, 2, bad);
		st.copy = &v;
		SHOT("13-waiting-damaged");
		copy_view_make(&v, 1, "delete", "", "USB drive 1", 0, 0, 0);
		copy_view_held(&v, 0);
		c = s;
		st = page_of(&c, 1);
		st.copy = &v;
		SHOT("14-held-by-open-title");
		/* the question while the internal SSD is busy: a title's page, a storage's list */
		c.nest.at = NEST_WAITS;
		snprintf(c.nest.dir, sizeof c.nest.dir, "%s", t[2].dir);
		st = page_of(&c, 2);
		st.pact = PACT_OPT;
		st.pask = SET_ACT_DELETE;
		SHOT("15-question-page-ssd-busy");
		st = store_state(&c, 1, game_of(&c, 2));
		set_del_open(&st, st.slgame);
		SHOT("16-question-storage-ssd-busy");
#undef SHOT
	}
	W = 1920;
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "--root")) {           /* ariel_copy's place in 20: the command line written down */
		FILE *f = fopen(getenv("COPY_STORE_REC"), "w");
		for (int i = 1; f && i < argc; i++)
			fprintf(f, "%s%s", i > 1 ? " " : "", argv[i]);
		if (f)
			fclose(f);
		printf("ariel-copy 1 delete - -\nend ok 0 0\n");
		return 0;
	}
	const ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1);
	if (sl <= 0)
		return 1;
	self[sl] = 0;
	snprintf(rec, sizeof rec, "/tmp/copy_store_test.%d.rec", (int)getpid());
	setenv("COPY_STORE_REC", rec, 1);
	size_t al = 0, rl = 0;
	char err[256];
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	px = malloc((size_t)2560 * H * 4);
	if (!px)
		return 1;
	geom = lib_geom_for(H);
	/* five titles' cards: each a gradient of its own colour (the greyed card then differs from it everywhere) */
	static struct lib_title lt[NT];
	static const uint8_t base[NT][3] = { { 200, 60, 40 }, { 40, 120, 220 }, { 60, 200, 90 }, { 230, 180, 40 }, { 150, 70, 200 } };
	for (unsigned k = 0; k < NT; k++) {
		const unsigned side[LIB_NCARDS] = { geom.small, geom.large, geom.grid, geom.lift, geom.page, geom.store };
		uint8_t **dst[LIB_NCARDS] = { &lt[k].cover, &lt[k].large, &lt[k].grid, &lt[k].lift, &lt[k].page, &lt[k].store };
		for (unsigned c = 0; c < LIB_NCARDS; c++) {
			*dst[c] = malloc((size_t)side[c] * side[c] * 4);
			if (!*dst[c])
				return 1;
			for (unsigned y = 0; y < side[c]; y++)
				for (unsigned x = 0; x < side[c]; x++) {
					uint8_t *p = *dst[c] + ((size_t)y * side[c] + x) * 4;
					p[0] = (uint8_t)(base[k][0] * (side[c] + x) / (2 * side[c]));
					p[1] = (uint8_t)(base[k][1] * (side[c] + y) / (2 * side[c]));
					p[2] = base[k][2];
					p[3] = 255;
				}
		}
		lib_cover_finish(&lt[k], &geom);
	}
	if (lib_atlas_build(&atlas, &geom, lt, NT))
		return 1;
	img = (struct ui_image){ atlas.rgba, atlas.w, atlas.h };

	/* the library: console Astro Bot, drive 1 Astro Bot, console Sample, drive 1 Ratchet, drive 2 (NTFS) Gran Turismo */
	static const char *const names[NT] = { "Astro Bot", "Astro Bot", "Sample", "Ratchet", "Gran Turismo" };
	static const char *const dirs[NT] = { "/user/app/PPSA01001", "/user/app/PPSA01002", "/user/app/PPSA02000",
	                                      "/user/app/PPSA03000", "/user/app/PPSA04000" };
	static const unsigned store[NT] = { 0, 1, 0, 1, 2 };
	static const unsigned long long size[NT] = { 70300000000ull, 70300000000ull, 48600000000ull, 33000000000ull,
	                                             20000000000ull };
	memset(t, 0, sizeof t);
	memset(&NF, 0, sizeof NF);
	NF.disk_free = 303 * GB;
	NF.disk_total = 1000 * GB;
	snprintf(NF.disk_fs, sizeof NF.disk_fs, "ext4");
	NF.ndrives = 2;
	NF.drive[0] = (struct set_drive){ .slot = 0, .free = 400 * GB, .total = 1000 * GB };
	snprintf(NF.drive[0].fs, sizeof NF.drive[0].fs, "exfat");
	NF.drive[1] = (struct set_drive){ .slot = 1, .free = 100 * GB, .total = 500 * GB };
	snprintf(NF.drive[1].fs, sizeof NF.drive[1].fs, "ntfs3");
	for (unsigned i = 0; i < NT; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", names[i]);
		snprintf(t[i].dir, sizeof t[i].dir, "%s", dirs[i]);
		t[i].game = true;
		t[i].tile = (int)(LIB_TILE_COVER + i);
		t[i].size_state = SIZE_DONE;
		t[i].size = t[i].largest = size[i];
		struct set_game *gm = &NF.game[NF.ngames++];
		snprintf(gm->name, sizeof gm->name, "%s", names[i]);
		snprintf(gm->dir, sizeof gm->dir, "%s", dirs[i]);
		gm->store = store[i];
		gm->slot = (int)i;
		gm->state = SET_SIZE_DONE;
		gm->size = gm->largest = size[i];
		gm->title = (int)i;
		NF.tsum[store[i]].n++;
		NF.tsum[store[i]].bytes += size[i];
	}
	settings_build(&NF, &NS);
	/* Ratchet copying in at 33 % (as launcher.c copy_turn fills the facts) */
	static struct sys_facts cf;
	cf = NF;
	struct copy_view cv;
	copy_view_make(&cv, 3, "copy", "console", "USB drive 1", 11 * GB, 33 * GB, 0);
	cf.copy_on = true;
	cf.copy_title = 3;
	snprintf(cf.copy_name, sizeof cf.copy_name, "Ratchet");
	copy_list_text(&cv, cf.copy_value, sizeof cf.copy_value, cf.copy_note, sizeof cf.copy_note);
	settings_build(&cf, &CS);

	ssd_facts();

	char what[2400], why[2000];
	bool ok;
	static struct settings CSV, NSG;      /* the controls' code defects: SET_CTL_SIZE_VALUE, SET_CTL_NO_GONE */
	CSV = CS;
	CSV.ctl = SET_CTL_SIZE_VALUE;
	NSG = NS;
	NSG.ctl = SET_CTL_NO_GONE;
	ok = check1(&CS, why, sizeof why);
	snprintf(what, sizeof what, "1. the list while Ratchet copies: %s", why);
	expect(ok, what);
	ok = check2(ui_nav, why, sizeof why);
	snprintf(what, sizeof what, "2. the Delete question: %s", why);
	expect(ok, what);
	struct state sq = store_state(&NS, 0, game_of(&NS, 2));
	sq.sdel_on = true;
	sq.sdel_sel = 1;
	sq.sdel_title = 2;
	snprintf(sq.sdel_dir, sizeof sq.sdel_dir, "%s", t[2].dir);    /* its identity, as ok sets it */
	ok = check3(sq, why, sizeof why);
	snprintf(what, sizeof what, "3. the greyed cover: %s", why);
	expect(ok, what);
	ok = check4(0, why, sizeof why);
	snprintf(what, sizeof what, "4. the folder a Delete passes: %s", why);
	expect(ok, what);
	for (unsigned k = 0; k < 4; k++) {
		ok = check5(ui_nav, k, why, sizeof why);
		snprintf(what, sizeof what, "5%c. the navigation: %s", 'a' + k, why);
		expect(ok, what);
	}
	ok = check6(0, why, sizeof why);
	snprintf(what, sizeof what, "6. Play of the title deleted from Settings: %s", why);
	expect(ok, what);
	ok = check7(0, why, sizeof why);
	snprintf(what, sizeof what, "7. copy_list_text: %s", why);
	expect(ok, what);
	ok = check8(0, why, sizeof why);
	snprintf(what, sizeof what, "8. a drive pulled under the question: %s", why);
	expect(ok, what);
	ok = check9(0, why, sizeof why);
	snprintf(what, sizeof what, "9. leaving Settings: %s", why);
	expect(ok, what);
	ok = check10(0, why, sizeof why);
	snprintf(what, sizeof what, "10. a library read under the Storage model: %s", why);
	expect(ok, what);

#define SAY(text, call) do { ok = call; snprintf(what, sizeof what, text ": %s", why); expect(ok, what); } while (0)
	SAY("11. Options by storage", check11(0, why, sizeof why));
	SAY("12. another title worked on", check12(0, why, sizeof why));
	SAY("13. Move beside the SSD", check13(0, why, sizeof why));
	SAY("14. Storage's row of the SSD", check14(set_ssd_parse, why, sizeof why));
	SAY("15. Delete waits for its folder's list", check15(0, why, sizeof why));
	SAY("16. what else goes", check16(0, why, sizeof why));
	SAY("17. the storages change under the focus", check17(0, why, sizeof why));
	SAY("18. damaged titles", check18(true, why, sizeof why));
	SAY("19. the question asked again", check19(set_reask, why, sizeof why));
	SAY("20. the folder ariel_copy is started on", check20(0, why, sizeof why));
	SAY("21. a waiting answer cancelled in Storage's list", check21(0, why, sizeof why));
	printf("== controls (each fed into its check, which must fail)\n");
#define CTL(text, call) do { const bool sn = !(call); printf("        control " text ": %s (%s)\n", sn ? "seen" : "NOT SEEN", why); \
	expect(sn, "control seen: " text); } while (0)
	CTL("ntfs-on (11, SET_CTL_NTFS_ON)", check11(SET_CTL_NTFS_ON, why, sizeof why));
	CTL("busy-copy (12, SET_CTL_BUSY_COPY: every run named a copy)", check12(SET_CTL_BUSY_COPY, why, sizeof why));
	CTL("row-is-store (13, SET_CTL_ROW_IS_STORE)", check13(SET_CTL_ROW_IS_STORE, why, sizeof why));
	CTL("ssd-any (14, any mount whose path holds the SSD's)", check14(ssd_any, why, sizeof why));
	CTL("nest-any (15, SET_CTL_NEST_ANY: Delete on at once)", check15(SET_CTL_NEST_ANY, why, sizeof why));
	CTL("all-names (16, NEST_CTL_ALL_NAMES: cut by the lines)", check16(NEST_CTL_ALL_NAMES, why, sizeof why));
	CTL("no-follow (17, COPY_LCTL_NO_FOLLOW)", check17(COPY_LCTL_NO_FOLLOW, why, sizeof why));
	CTL("no-mark (18, a damaged title listed as a game)", check18(false, why, sizeof why));
	CTL("reask-anywhere (19)", check19(reask_anywhere, why, sizeof why));
	CTL("any-folder (20, COPY_WCTL_ANY_FOLDER)", check20(COPY_WCTL_ANY_FOLDER, why, sizeof why));
	CTL("no-cancel (21, SET_CTL_NO_CANCEL)", check21(SET_CTL_NO_CANCEL, why, sizeof why));
	struct { const char *name; bool seen; } ctl[13];
	ctl[0].name = "size-value (1, SET_CTL_SIZE_VALUE: the run's value never drawn)";
	ctl[0].seen = !check1(&CSV, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[0].name, ctl[0].seen ? "seen" : "NOT SEEN", why);
	ctl[1].name = "delete-focused (2 with a navigation opening the question on Delete)";
	ctl[1].seen = !check2(nav_opens_delete, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[1].name, ctl[1].seen ? "seen" : "NOT SEEN", why);
	struct state sk = sq;
	sk.set = &NSG;                  /* the defect: the scene draws the Storage card, never the greyed one */
	ctl[2].name = "no-gone (3, SET_CTL_NO_GONE)";
	ctl[2].seen = !check3(sk, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[2].name, ctl[2].seen ? "seen" : "NOT SEEN", why);
	ctl[3].name = "by-name (4, COPY_LCTL_BY_NAME)";
	ctl[3].seen = !check4(COPY_LCTL_BY_NAME, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[3].name, ctl[3].seen ? "seen" : "NOT SEEN", why);
	ctl[4].name = "asks-any (5a NTFS, with a navigation that asks on any title)";
	ctl[4].seen = !check5(nav_asks_any, 0, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[4].name, ctl[4].seen ? "seen" : "NOT SEEN", why);
	ctl[6].name = "asks-any (5b the title copying)";
	ctl[6].seen = !check5(nav_asks_any, 1, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[6].name, ctl[6].seen ? "seen" : "NOT SEEN", why);
	ctl[7].name = "asks-any (5c an empty list)";
	ctl[7].seen = !check5(nav_asks_any, 2, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[7].name, ctl[7].seen ? "seen" : "NOT SEEN", why);
	ctl[8].name = "back-keeps (5d with back leaving the question open)";
	ctl[8].seen = !check5(nav_back_keeps, 3, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[8].name, ctl[8].seen ? "seen" : "NOT SEEN", why);
	ctl[9].name = "from-slgame (8, COPY_LCTL_FROM_SLGAME | COPY_LCTL_NO_SYNC: named by the focus index, nothing re-found)";
	ctl[9].seen = !check8(COPY_LCTL_FROM_SLGAME | COPY_LCTL_NO_SYNC, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[9].name, ctl[9].seen ? "seen" : "NOT SEEN", why);
	ctl[10].name = "no-sync (8, COPY_LCTL_NO_SYNC alone)";
	ctl[10].seen = !check8(COPY_LCTL_NO_SYNC, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[10].name, ctl[10].seen ? "seen" : "NOT SEEN", why);
	ctl[11].name = "no-sync (9, COPY_LCTL_NO_SYNC)";
	ctl[11].seen = !check9(COPY_LCTL_NO_SYNC, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[11].name, ctl[11].seen ? "seen" : "NOT SEEN", why);
	ctl[5].name = "by-name (6, COPY_LCTL_BY_NAME)";
	ctl[5].seen = !check6(COPY_LCTL_BY_NAME, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[5].name, ctl[5].seen ? "seen" : "NOT SEEN", why);
	ctl[12].name = "no-identity (10, COPY_LCTL_NO_IDENTITY: the library index trusted)";
	ctl[12].seen = !check10(COPY_LCTL_NO_IDENTITY, why, sizeof why);
	printf("        control %s: %s (%s)\n", ctl[12].name, ctl[12].seen ? "seen" : "NOT SEEN", why);
	for (unsigned k = 0; k < 13; k++) {
		snprintf(what, sizeof what, "control seen: %s", ctl[k].name);
		expect(ctl[k].seen, what);
	}
	{
		const bool seen = !check7(COPY_PCTL_VIEW_RUNNING, why, sizeof why);
		printf("        control view-running (7, COPY_PCTL_VIEW_RUNNING): %s (%s)\n", seen ? "seen" : "NOT SEEN", why);
		expect(seen, "control seen: view-running (7)");
	}

	if (argc == 3 && !strcmp(argv[1], "--png")) {
		printf("== the previews\n");
		struct layers L;
		struct state s = store_state(&NS, 0, game_of(&NS, 2));
		render(&s, &L);
		preview(argv[2], "store-list");
		s = store_state(&CS, 1, game_of(&CS, 3));
		render(&s, &L);
		preview(argv[2], "store-list-copying-33");
		{       /* the first storage does not answer (docs/slow-drives.md): the state settings.h gives, set by hand */
			struct settings silent = NS;
			struct set_row *row = &silent.cat[silent.store_cat].row[0];
			silent.store_silent[0] = true;
			snprintf(row->value, sizeof row->value, "%s", SET_SILENT);
			snprintf(row->note, sizeof row->note, "%s", SET_SILENT_NOTE);
			s = store_state(&silent, 0, game_of(&silent, 2));
			render(&s, &L);
			preview(argv[2], "store-list-silent");
			s.slist = false;
			render(&s, &L);
			preview(argv[2], "store-row-silent");
		}
		s = sq;
		s.sdel_sel = 0;
		render(&s, &L);
		preview(argv[2], "store-delete-keep");
		render(&sq, &L);
		preview(argv[2], "store-delete-delete");
		delete_previews(argv[2]);
	}
	printf("copy_store_test: %d failed\n", fails);
	return fails != 0;
}
