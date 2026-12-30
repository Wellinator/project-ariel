/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the notification list behind the bell (sdk/PROPOSAL-notifications.md 6A, step 5; the author,
 * 2026-12-23: "a bell notification button next to the power button, with a counter, that expands the notifications
 * when pressed"): launcher/notif_list.h (the rules), launcher/notify.h (Do Not Disturb, open, delete, Delete All),
 * launcher/notif_panel.h (the counter and the panel's layout), the bar's bell and its panel on the launcher's screens
 * (launcher/home.h ui_nav, launcher/notif_list_draw.h: GPU quads), the Home menu's bell over a title
 * (launcher/home_menu.h, home_menu_draw.h: the CPU drawing), CPU only, run from the repository root (the font).
 *
 *   ./shell/notif_list_test [--png DIR]      (make -C shell check)
 *
 * One check per rule, each with its control (a code defect fed into it, which must fail):
 *   1. Do Not Disturb (the bell's panel: ui_nav on its first item): on, the pop-up up now ends unseen and a post is
 *      kept, unseen, and pops up never, over a title too; off, none pops up later and the next post pops up; a restart
 *      (a new store) starts with it off. Control NOTIF_CTL_DND_BLIND (Do Not Disturb ignored)
 *   2. the newest first: three posts listed C, B, A; an update in place moves its entry to the top. Control
 *      NL_CTL_OLDEST_FIRST
 *   3. the focus follows its notification: on B, a new post on top and an update moving A up keep it on B. Control
 *      NL_CTL_FOCUS_BY_INDEX
 *   4. Square deletes the focused one only (the Home menu's bell: Up, Cross, then Square): on C of D, C, B, A, C goes,
 *      the others stay, the focus on B. Control NL_CTL_SQUARE_OFF_BY_ONE
 *   5. a deleted notification popped up now ends at once, the queue's next one pops up at the next turn. Control
 *      NOTIF_CTL_DELETE_UP
 *   6. Options, then Delete All Notifications, asks first (the bell's panel, nl_keys): Keep (focused) deletes nothing;
 *      Delete All deletes every one, the pop-up ended, Do Not Disturb kept, the focus on it. Control NL_CTL_ASK_SKIPPED
 *   7. opening marks it seen, focusing does not (the Home menu's bell): opened (NL_OPEN) and seen; back returns to the
 *      list on it. Control NL_CTL_OPEN_NO_SEEN
 *   8. the unseen are marked in both drawings: the CPU panel's dot on the unseen item and none on the seen one; the
 *      GPU panel's PS_DOT quad at the unseen item and none at the seen one. Control NL_CTL_NO_MARK
 *   9. the banner's Home cue opens it: over a title hm_home_notif opens the menu on the bell's panel with it opened and
 *      seen; on the launcher's screens ui_open_notif opens the bell's panel with it opened and seen. Control
 *      NL_CTL_CUE_MENU (the cue opens nothing)
 *  10. the counter counts the unseen and hides at 0: three unseen, "3" in ink at the bell's top right in both drawings;
 *      all seen, no counter there in either. Control NLP_CTL_BADGE_ZERO (a "0" counter at 0)
 *  11. the counter's cap: 9 reads "9", 10 and 12 read "9+", its right edge the bell's in both drawings. Control
 *      NLP_CTL_NO_CAP (the number past 9)
 *  12. the bell opens the panel: on the launcher's bar right from the last tab focuses the bell (not the power button),
 *      right again the power button, left the bell; Select opens the panel (Do Not Disturb focused) and the GPU scene
 *      draws its glass under the bell (the opening's moving quads too, at half its time); over a title Up from Resume
 *      focuses the bell, Cross opens its panel, drawn there. Control NL_CTL_NO_BELL (the bell never focused)
 *  13. back closes the panel and gives the focus back to the bell: on the bar from an opened notification (back to
 *      the list, back again: closed, the bell focused and drawn in the focus colour); over a title Circle on the list
 *      returns to the menu on the bell. Control NL_CTL_LEAVE_LOST (the focus left off the bell)
 *  14. the removed entries are gone: Settings' nine committed categories (no "Notification list"), the Home menu's
 *      seven committed rows (no "Notifications" row) with a store too, Down from Resume reaching Close title as without
 *      one. Control old-entries (the test puts the removed category back into a copy of Settings)
 *  15. the counter clears the bell's icon (the author, 2026-12-23: the counter over the bell "doesn't fit"): for "3"
 *      and "9+" its box and the icon's 24 px box do not meet, and with the bell focused (the icon in the ground's
 *      colour on mint) no ink pixel falls in the icon's box while the counter's box holds ink, in both drawings.
 *      Control NLP_CTL_ON_ICON (the counter's top 6 px above the bell's, as before)
 *  16. the keys once, in the hint row (the author, 2026-12-23: "duplicated hints"): a focused notification's foot names
 *      no key the hint row shows (Delete, Back, Open there) and keeps "Options: Delete All Notifications." (no prompt
 *      for Options); an opened one has no foot (Delete, Back in the hint row). Control NLP_CTL_FOOT_KEYS (the old foot)
 *  17. the type's name once: a system post (its line the type's name) opened shows no type under the line, the
 *      message in its place; focused, its foot does not open with the type's name its row shows; a title's post keeps
 *      its type under its name and in the foot. Control NL_CTL_SOURCE_REPEAT
 *  18. a drive's packages in the list: the row's text begins with what was found, its type's name at the right, and the
 *      opened one has the whole of both. Control NL_CTL_LEAD_BLIND (the finding at the row's right, cut)
 * --png DIR: see previews() (each written file's path printed).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include "launcher/home.h"
#include "launcher/home_menu_draw.h"

#define WMAX 2560
#define HMAX 1200          /* the previews' 1920 x 1200 (the grid fitted, layout.h ui_grid_h) */
static unsigned H = 1080;
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */
#define NT 1
#define SEC 1000000000ull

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
	void *p = malloc(n > 0 ? (size_t)n + 1 : 1);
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
static struct ui_quad q[5][16384];
static uint32_t *px;
static unsigned W = 1920;
static const struct ui_theme *TH = &ui_themes[UI_AURORA];
static struct sys_facts F;
static struct settings S;
static struct notif_store st;
static uint64_t now;

/* ---- the store ---- */
static void fresh_store(unsigned ctl)
{
	notif_init(&st, NOTIF_DISPLAY_MS);
	st.ctl = ctl;
	now = 10 * SEC;
}
static uint32_t post(unsigned type, uint32_t key, const char *source, const char *text)
{
	now += SEC / 10;
	return notif_post(&st, type, NOTIF_RESULT, key, source, source && source[0] ? "" : notif_type_name(type), text, now);
}
/* the store's turns for ms (the pop-ups' ends, the next ones) */
static void run_ms(unsigned ms)
{
	for (unsigned k = 0; k < ms; k += 10) {
		now += 10000000ull;
		notif_turn(&st, now);
	}
}
/* n notifications kept, none popped up, none seen */
static void unseen_store(unsigned n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	for (unsigned i = 0; i < n; i++)
		post(NOTIF_T_STORAGE, 0, NULL, "A notification");
	notif_dnd(&st, false);
}

/* ---- the launcher's screens ---- */
static struct layers fresh_layers(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}
/* Home shown, the focus on its row, the launcher's store (so the bar has its bell) */
static struct state home_state(unsigned ctl)
{
	memset(&F, 0, sizeof F);
	settings_build(&F, &S);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_HOME, .zone = ZONE_CONTENT, .pad = true, .set = &S,
	                   .move_e = 1.0f, .pwr_can = true, .nstore = &st };
	s.nl.ctl = ctl;
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}
/* the bell's panel open (Select on the bell), Do Not Disturb focused */
static struct state list_state(unsigned ctl)
{
	struct state s = home_state(ctl);
	s.zone = ZONE_BAR;
	s.bell_on = true;
	(void)ui_nav(&s, NT, 0, 0, 0, false, true);
	return s;
}
static enum ui_nav_res navx(struct state *s, int dx, int dy, bool back, bool ok, unsigned keys)
{
	s->nl_keys = keys;
	const enum ui_nav_res r = ui_nav(s, NT, dx, dy, 0, back, ok);
	s->nl_keys = 0;
	unsigned nb[BACK_SLOTS_MAX];
	(void)ui_neighbours(s, NT, nb, BACK_SLOTS_MAX);
	return r;
}
static enum ui_nav_res nav(struct state *s, int dy, bool back, bool ok, unsigned keys)
{
	return navx(s, 0, dy, back, ok, keys);
}
static void render(const struct state *s, struct layers *L)
{
	*L = fresh_layers();
	struct ui_list top = { q[4], 0, 16384, false, 0, 0 };
	scene_boot(L, &top, &font, &geom, W, H, t, NT, s, TH);
	const uint32_t clear = 0xFF000000u | TH->ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (L->under.overflow || L->img.overflow || L->over.overflow || top.overflow ||
	    ui_reference_any(&L->under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}
/* the atlas shape k drawn at (x, y) */
static bool has_shape(const struct ui_list *l, unsigned k, int x, int y)
{
	unsigned tx, ty;
	lib_ps_xy(&geom, &tx, &ty);
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].x == x && l->q[i].y == y && l->q[i].u == tx + ps_x(k, H) && l->q[i].v == ty + ps_y(k, H))
			return true;
	return false;
}
static int grid_left(void) { return grid_ox(W, H); }

/* ---- the Home menu over a title ---- */
static struct home_menu menu_with_store(unsigned ctl)
{
	struct home_menu m;
	hm_init(&m, "Sample", 0);
	m.nstore = &st;
	m.nl_name = nld_title_name;
	m.nl_titles = t;
	m.nl_nt = NT;
	m.nl.ctl = ctl;
	return m;
}
static enum hm_event mpress(struct home_menu *m, uint32_t b)
{
	now += SEC / 20;
	const enum hm_event e = hm_buttons(m, b, now);
	hm_buttons(m, 0, now + 1);
	return e;
}
/* the menu opened, the bell focused (Up from Resume), its panel opened (Cross) */
static void menu_to_panel(struct home_menu *m)
{
	hm_home(m, false, now);
	mpress(m, ARIEL_PAD_BUTTON_UP);
	mpress(m, ARIEL_PAD_BUTTON_CROSS);
}
static uint32_t *layer;
static void draw_menu(const struct home_menu *m)
{
	memset(layer, 0, (size_t)W * H * 4u);
	struct canvas c = { .px8 = layer, .pitch8 = W, .w = W, .h = H, .font = &font };
	cv_text_reset(&c);
	home_menu_draw(&c, m, TH, now);
}
static bool near_rgb(uint32_t p, uint32_t rgb, int tol)
{
	for (int sh = 0; sh <= 16; sh += 8) {
		const int a = (int)(p >> sh & 0xff), b = (int)(rgb >> sh & 0xff);
		if (abs(a - b) > tol)
			return false;
	}
	return true;
}
/* the counter's left-middle pixel (inside its pill, left of its digits), screen px */
static void badge_probe(unsigned unseen, int *x, int *y, int *bx, int *bw)
{
	nlp_badge(&font, unseen, H, bx, bw);
	*x = grid_left() + *bx + 3;
	*y = (int)((long)(UI_STATUS_Y - UI_BADGE_DY) * H / 1080) + (int)((long)UI_BADGE_H * H / 1080) / 2;
}

/* ---- the checks ---- */

/* 1. Do Not Disturb */
static bool check1(unsigned ctl, char *why, size_t n)
{
	fresh_store(ctl);
	const uint32_t a = post(NOTIF_T_STORAGE, 0, NULL, "3 titles on ARIEL-GAMES");
	const bool up0 = notif_busy(&st) && st.cur == a;
	struct state s = list_state(0);
	const enum ui_nav_res r = nav(&s, 0, false, true, 0);      /* confirm on Do Not Disturb */
	const bool on = st.dnd, ended = !notif_busy(&st) && !notif_find(&st, a)->seen;
	const uint32_t b = post(NOTIF_T_COPIES, 0, NULL, "Title A copied to the USB drive");
	const bool kept = notif_count(&st) == 2 && !notif_find(&st, b)->seen && !notif_busy(&st);
	notif_quiet(&st, nset_title_quiet((const unsigned[NSET_N]){ 0 }, true));   /* over a title, every type Always */
	const uint32_t c = post(NOTIF_T_TITLE, 0, "PPSA01234", "Trophy unlocked");
	const bool title_kept = notif_count(&st) == 3 && !notif_busy(&st) && !notif_find(&st, c)->seen;
	notif_quiet(&st, 0);
	nav(&s, 0, false, true, 0);                                 /* off */
	run_ms(100);
	const bool off_none = !st.dnd && !notif_busy(&st);
	const uint32_t d = post(NOTIF_T_REPORTS, 0, NULL, "Report saved");
	const bool next_pops = st.cur == d;
	struct notif_store again;
	notif_init(&again, NOTIF_DISPLAY_MS);                       /* a restart: a new store */
	const bool restart_off = !again.dnd;
	snprintf(why, n, "up %d, the panel open %d, nav %d on %d ended unseen %d, kept unseen %d, over a title %d, off none "
	         "%d, next pops %d, restart off %d", up0, s.nlp, r, on, ended, kept, title_kept, off_none, next_pops,
	         restart_off);
	return up0 && s.nlp && r == NAV_NOTIF_LIST && on && ended && kept && title_kept && off_none && next_pops &&
	       restart_off;
}

/* 2. the newest first */
static bool check2(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	post(NOTIF_T_STORAGE, 7, NULL, "A");
	post(NOTIF_T_COPIES, 0, NULL, "B");
	post(NOTIF_T_REPORTS, 0, NULL, "C");
	struct nl_ui u = { .ctl = ctl };
	struct nl_view v;
	nl_view(&v, &st, &u, NULL, NULL, 0);
	const bool cba = v.nrows == 3 && !strcmp(v.row[0].text, "C") && !strcmp(v.row[1].text, "B") &&
	                 !strcmp(v.row[2].text, "A");
	post(NOTIF_T_STORAGE, 7, NULL, "A again");                  /* its key: updated in place */
	nl_view(&v, &st, &u, NULL, NULL, 0);
	const bool moved = v.nrows == 3 && !strcmp(v.row[0].text, "A again") && !strcmp(v.row[1].text, "C");
	snprintf(why, n, "C B A %d (\"%s\" \"%s\" \"%s\"), the update on top %d", cba, v.nrows > 0 ? v.row[0].text : "",
	         v.nrows > 1 ? v.row[1].text : "", v.nrows > 2 ? v.row[2].text : "", moved);
	return cba && moved;
}

/* 3. the focus follows its notification */
static bool check3(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	post(NOTIF_T_STORAGE, 7, NULL, "A");
	const uint32_t b = post(NOTIF_T_COPIES, 0, NULL, "B");
	post(NOTIF_T_REPORTS, 0, NULL, "C");
	struct nl_ui u = { .ctl = ctl };
	nl_nav(&u, &st, NL_KEY_DOWN);
	nl_nav(&u, &st, NL_KEY_DOWN);                               /* DND, C, B */
	const bool on_b = u.sel_id == b && u.sel == 2;
	post(NOTIF_T_SETTINGS, 0, NULL, "D");                       /* a new one on top */
	nl_sync(&u, &st);
	const bool kept1 = u.sel_id == b && u.sel == 3;
	post(NOTIF_T_STORAGE, 7, NULL, "A again");                  /* A moves to the top */
	nl_sync(&u, &st);
	const bool kept2 = u.sel_id == b && u.sel == 4;
	snprintf(why, n, "on B %d, after a new post %d (row %u), after A's update %d (row %u)", on_b, kept1, u.sel, kept2,
	         u.sel);
	return on_b && kept1 && kept2;
}

/* 4. Square deletes the focused one only, through the Home menu's bell */
static bool check4(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	const uint32_t a = post(NOTIF_T_STORAGE, 0, NULL, "A"), b = post(NOTIF_T_COPIES, 0, NULL, "B"),
	               c = post(NOTIF_T_REPORTS, 0, NULL, "C"), d = post(NOTIF_T_SETTINGS, 0, NULL, "D");
	struct home_menu m = menu_with_store(ctl);
	menu_to_panel(&m);
	const bool panel = m.view == HM_LIST && m.bell;
	mpress(&m, ARIEL_PAD_BUTTON_DOWN);
	mpress(&m, ARIEL_PAD_BUTTON_DOWN);                          /* DND, D, C */
	const bool on_c = m.nl.sel_id == c;
	const enum hm_event e = mpress(&m, ARIEL_PAD_BUTTON_SQUARE);
	const bool gone = !notif_find(&st, c) && notif_find(&st, a) && notif_find(&st, b) && notif_find(&st, d) &&
	                  notif_count(&st) == 3;
	const bool next = m.nl.sel_id == b && m.nl.sel == 2 && m.view == HM_LIST && m.nlv.n == 3;
	snprintf(why, n, "the bell's panel %d, on C %d, HM_EV_NOTIF %d, only C gone %d, the focus on B %d", panel, on_c,
	         e == HM_EV_NOTIF, gone, next);
	return panel && on_c && e == HM_EV_NOTIF && gone && next;
}

/* 5. a deleted pop-up ends at once */
static bool check5(unsigned ctl, char *why, size_t n)
{
	fresh_store(ctl);
	const uint32_t a = post(NOTIF_T_STORAGE, 0, NULL, "A"), b = post(NOTIF_T_COPIES, 0, NULL, "B");
	const bool up = st.cur == a && st.qn == 1;
	struct nl_ui u = { 0 };
	nl_nav(&u, &st, NL_KEY_DOWN);
	nl_nav(&u, &st, NL_KEY_DOWN);                               /* DND, B, A */
	const bool on_a = u.sel_id == a;
	nl_nav(&u, &st, NL_KEY_SQUARE);
	const bool ended = !st.cur && !notif_shown(&st);
	notif_turn(&st, now + 1);
	const bool next = st.cur == b && notif_shown(&st) && !strcmp(notif_shown(&st), "B");
	snprintf(why, n, "A up, B waiting %d, on A %d, ended %d, B next %d", up, on_a, ended, next);
	return up && on_a && ended && next;
}

/* 6. Options, then Delete All Notifications, asks first */
static bool check6(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	post(NOTIF_T_STORAGE, 0, NULL, "A");
	post(NOTIF_T_COPIES, 0, NULL, "B");
	post(NOTIF_T_REPORTS, 0, NULL, "C");
	notif_dnd(&st, true);
	struct state s = list_state(ctl);
	nav(&s, 1, false, false, 0);                                /* on C */
	const enum ui_nav_res r1 = nav(&s, 0, false, false, NL_KEY_OPTIONS);
	const bool menu = s.nl.at == NL_MENU;
	nav(&s, 0, false, true, 0);                                 /* Delete All Notifications */
	const bool asks = s.nl.at == NL_ASK && s.nl.asel == 0 && notif_count(&st) == 3;
	nav(&s, 0, false, true, 0);                                 /* Keep */
	const bool kept = s.nl.at == NL_LIST && notif_count(&st) == 3;
	nav(&s, 0, false, false, NL_KEY_OPTIONS);
	nav(&s, 0, false, true, 0);
	nav(&s, 1, false, false, 0);                                /* Delete All */
	const enum ui_nav_res r2 = nav(&s, 0, false, true, 0);
	const bool all = notif_count(&st) == 0 && !notif_busy(&st) && st.dnd && s.nl.sel == 0 && s.nl.at == NL_LIST && s.nlp;
	snprintf(why, n, "Options %d the menu %d, it asks (Keep focused) %d, Keep deletes none %d, Delete All %d: every one "
	         "gone, Do Not Disturb kept, its item focused, the panel still open %d", r1, menu, asks, kept, r2, all);
	return r1 == NAV_MOVED && menu && asks && kept && r2 == NAV_NOTIF_LIST && all;
}

/* 7. opening marks it seen, focusing does not */
static bool check7(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	post(NOTIF_T_STORAGE, 0, NULL, "A");
	const uint32_t b = post(NOTIF_T_COPIES, 0, NULL, "B");
	struct home_menu m = menu_with_store(ctl);
	menu_to_panel(&m);
	mpress(&m, ARIEL_PAD_BUTTON_DOWN);                          /* on B */
	const bool focused_unseen = m.nl.sel_id == b && !notif_find(&st, b)->seen;
	const enum hm_event e = mpress(&m, ARIEL_PAD_BUTTON_CROSS);
	const bool open = m.nl.at == NL_OPEN && m.nl.open_id == b && notif_find(&st, b)->seen && m.nlv.has_cur &&
	                  m.nlv.cur.id == b;
	mpress(&m, ARIEL_PAD_BUTTON_CIRCLE);
	const bool back = m.view == HM_LIST && m.nl.at == NL_LIST && m.nl.sel_id == b;
	snprintf(why, n, "focused, still unseen %d; Cross %d: opened and seen %d; back on it %d", focused_unseen, e, open,
	         back);
	return focused_unseen && e == HM_EV_NOTIF && open && back;
}

/* 8. the unseen marked, in both drawings */
static bool check8(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	notif_dnd(&st, true);
	const uint32_t a = post(NOTIF_T_STORAGE, 0, NULL, "Seen one");
	post(NOTIF_T_COPIES, 0, NULL, "Unseen one");
	notif_open(&st, a);                                         /* items: DND, Unseen one, Seen one */
	W = 1920;
	struct nl_view v;
	struct nl_ui u = { .ctl = ctl };
	nl_view(&v, &st, &u, nld_title_name, t, NT);
	static struct nlp_lay l;
	nlp_layout(&font, &v, H, &l);
	/* the CPU drawing (the Home menu's panel) */
	struct home_menu m = menu_with_store(ctl);
	menu_to_panel(&m);
	draw_menu(&m);
	const int dx = l.it_x + UI_PMENU_IT_PAD_X + NLP_DOT_D / 2, fx = l.it_x + UI_PMENU_IT_PAD_X + NLP_DOT_D + 4;
	const int y0 = l.it_y[1] + l.it_h / 2, y1 = l.it_y[2] + l.it_h / 2;
	const uint32_t d0 = layer[(size_t)y0 * W + dx], f0 = layer[(size_t)y0 * W + fx];
	const uint32_t d1 = layer[(size_t)y1 * W + dx], f1 = layer[(size_t)y1 * W + fx];
	const bool cpu = m.view == HM_LIST && l.nit >= 3 && d0 != f0 && d1 == f1;
	/* the GPU scene (the bar's panel) */
	struct state s = list_state(ctl);
	struct layers L;
	render(&s, &L);
	const int gx = grid_left() + l.it_x + UI_PMENU_IT_PAD_X;
	const bool g0 = has_shape(&L.img, PS_DOT, gx, l.it_y[1] + (l.it_h - PS_DOT_D) / 2);
	const bool g1 = has_shape(&L.img, PS_DOT, gx, l.it_y[2] + (l.it_h - PS_DOT_D) / 2);
	snprintf(why, n, "the CPU dot: unseen %08x / beside %08x, seen %08x / %08x (%d); the GPU dot: unseen %d, seen %d",
	         d0, f0, d1, f1, cpu, g0, g1);
	return cpu && g0 && !g1;
}

/* 9. the banner's Home cue opens it */
static bool check9(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	post(NOTIF_T_STORAGE, 0, NULL, "A");
	const uint32_t b = post(NOTIF_T_TITLE, 0, "PPSA01234", "Trophy unlocked");
	run_ms(NOTIF_DISPLAY_MS + 20);                              /* A ends, seen; B up */
	const bool up = st.cur == b && !notif_find(&st, b)->seen;
	struct home_menu m = menu_with_store(ctl);
	const enum hm_event e = hm_home_notif(&m, st.cur, now);
	const bool over = e == HM_EV_OPEN && m.view == HM_LIST && m.bell && m.nl.at == NL_OPEN && m.nl.open_id == b &&
	                  notif_find(&st, b)->seen && m.nlv.has_cur && !strcmp(m.nlv.cur.line, "Sample");
	fresh_store(0);
	const uint32_t c = post(NOTIF_T_COPIES, 0, NULL, "Copied");
	struct state s = home_state(ctl);
	s.sec = SEC_SETTINGS;
	const bool opened = ui_open_notif(&s, c);
	const bool screens = opened && s.sec == SEC_SETTINGS && s.nlp && s.bell_on && s.zone == ZONE_BAR &&
	                     s.nl.at == NL_OPEN && s.nl.open_id == c && notif_find(&st, c)->seen;
	snprintf(why, n, "B up unseen %d; over a title: %d, the bell's panel on B opened, seen, named by its title %d; on "
	         "the launcher's screens: the bell's panel on it, opened, seen, the section kept %d", up, e, over, screens);
	return up && over && screens;
}

/* 10. the counter counts the unseen, hidden at 0 */
static bool check10(unsigned ctl, char *why, size_t n)
{
	nlp_ctl = ctl;
	W = 1920;
	struct layers L;
	int x, y, bx, bw;
	unseen_store(3);
	char t3[16];
	nlp_badge_text(notif_unseen(&st), t3, sizeof t3);
	struct state s = home_state(0);
	render(&s, &L);
	badge_probe(3, &x, &y, &bx, &bw);
	const uint32_t g3 = px[(size_t)y * W + (size_t)x];
	struct home_menu m = menu_with_store(0);
	hm_home(&m, false, now);
	draw_menu(&m);
	const uint32_t c3 = layer[(size_t)y * W + (size_t)x];
	const bool three = !strcmp(t3, "3") && bw > 0 && near_rgb(g3, TH->ink.rgb, 24) && near_rgb(c3, TH->ink.rgb, 24) &&
	                   m.nlv.unseen == 3;
	/* every one seen: none */
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		if (st.e[i].id)
			notif_open(&st, st.e[i].id);
	char t0[16];
	nlp_badge_text(notif_unseen(&st), t0, sizeof t0);
	s = home_state(0);
	render(&s, &L);
	const uint32_t g0 = px[(size_t)y * W + (size_t)x];
	m = menu_with_store(0);
	hm_home(&m, false, now);
	draw_menu(&m);
	const uint32_t c0 = layer[(size_t)y * W + (size_t)x];
	int bx0, bw0;
	nlp_badge(&font, 0, H, &bx0, &bw0);
	const bool none = !t0[0] && !bw0 && !near_rgb(g0, TH->ink.rgb, 24) && !near_rgb(c0, TH->ink.rgb, 24);
	nlp_ctl = 0;
	snprintf(why, n, "3 unseen: \"%s\", the GPU's %06x, the CPU's %06x (ink at the counter: %d); all seen: \"%s\" w %d, "
	         "%06x / %06x (none: %d)", t3, g3 & 0xffffff, c3 & 0xffffff, three, t0, bw0, g0 & 0xffffff, c0 & 0xffffff,
	         none);
	return three && none;
}

/* 11. the counter's cap */
static bool check11(unsigned ctl, char *why, size_t n)
{
	nlp_ctl = ctl;
	char a[16], b[16], c[16];
	nlp_badge_text(9, a, sizeof a);
	nlp_badge_text(10, b, sizeof b);
	nlp_badge_text(12, c, sizeof c);
	const bool texts = !strcmp(a, "9") && !strcmp(b, "9+") && !strcmp(c, "9+");
	unseen_store(12);
	W = 1920;
	struct layers L;
	struct state s = home_state(0);
	render(&s, &L);
	int x, y, bx, bw;
	badge_probe(12, &x, &y, &bx, &bw);
	const int right = (int)((long)(UI_BELL_X + UI_PWR_D) * H / 1080);
	const bool edge = bw > 0 && bx + bw == right && near_rgb(px[(size_t)y * W + (size_t)x], TH->ink.rgb, 24);
	struct home_menu m = menu_with_store(0);
	hm_home(&m, false, now);
	draw_menu(&m);
	const bool cpu = near_rgb(layer[(size_t)y * W + (size_t)x], TH->ink.rgb, 24) && m.nlv.unseen == 12;
	nlp_ctl = 0;
	snprintf(why, n, "9 \"%s\", 10 \"%s\", 12 \"%s\" (%d); 12 drawn %d px wide, its right edge %d (the bell's %d) %d, "
	         "over a title %d", a, b, c, texts, bw, bx + bw, right, edge, cpu);
	return texts && edge && cpu;
}

/* 12. the bell opens the panel */
static bool check12(unsigned ctl, char *why, size_t n)
{
	unseen_store(3);
	W = 1920;
	struct state s = home_state(ctl);
	s.sec = SEC_SETTINGS;
	s.zone = ZONE_BAR;              /* the Settings tab focused, its section current */
	navx(&s, 1, 0, false, false, 0);
	const bool bell = s.bell_on && !s.pwr_on;
	navx(&s, 1, 0, false, false, 0);
	const bool pwr = s.pwr_on && !s.bell_on;
	navx(&s, -1, 0, false, false, 0);
	const bool back_bell = s.bell_on && !s.pwr_on;
	const enum ui_nav_res r = nav(&s, 0, false, true, 0);
	const bool open = r == NAV_MOVED && s.nlp && s.nl.at == NL_LIST && s.nl.sel == 0 && s.zone == ZONE_BAR;
	struct layers L;
	render(&s, &L);
	struct nl_view v;
	nl_view(&v, &st, &s.nl, nld_title_name, t, NT);
	static struct nlp_lay l;
	nlp_layout(&font, &v, H, &l);
	const bool drawn = s.nlp && has_shape(&L.img, PS_MENU, grid_left() + l.x, l.y);
	/* the opening at half its time: the panel's quads moving, the reference drawn */
	struct state sm = s;
	sm.nlp_in = true;
	sm.nlp_e = 0.5f;
	render(&sm, &L);
	unsigned moving = 0;
	for (unsigned i = 0; i < L.img.n; i++)
		moving += L.img.q[i].mv && L.img.q[i].mc;
	const bool motion = s.nlp && moving > 0 && L.img.e == 0.5f;
	/* over a title */
	struct home_menu m = menu_with_store(ctl);
	hm_home(&m, false, now);
	mpress(&m, ARIEL_PAD_BUTTON_UP);
	const bool mbell = m.bell && m.view == HM_MENU;
	mpress(&m, ARIEL_PAD_BUTTON_CROSS);
	const bool mopen = m.view == HM_LIST && m.nl.at == NL_LIST;
	draw_menu(&m);
	const uint32_t in = layer[(size_t)130 * W + 1100], out = layer[(size_t)130 * W + 1000];
	const bool mdrawn = mopen && in != out;
	snprintf(why, n, "right from Settings: the bell %d, right: power %d, left: the bell %d; Select: the panel %d, drawn "
	         "%d, its opening moving (%u quads) %d; over a title: Up the bell %d, Cross its panel %d, drawn %d", bell,
	         pwr, back_bell, open, drawn, moving, motion, mbell, mopen, mdrawn);
	return bell && pwr && back_bell && open && drawn && motion && mbell && mopen && mdrawn;
}

/* 13. back closes the panel, the focus on the bell */
static bool check13(unsigned ctl, char *why, size_t n)
{
	unseen_store(2);
	W = 1920;
	struct state s = home_state(ctl);
	s.zone = ZONE_BAR;
	s.bell_on = true;
	nav(&s, 0, false, true, 0);                                 /* the panel */
	nav(&s, 1, false, false, 0);
	nav(&s, 0, false, true, 0);                                 /* a notification opened */
	const bool opened = s.nlp && s.nl.at == NL_OPEN;
	nav(&s, 0, true, false, 0);                                 /* back: the list */
	const bool list = s.nlp && s.nl.at == NL_LIST;
	const enum ui_nav_res r = nav(&s, 0, true, false, 0);       /* back: closed */
	const bool closed = r == NAV_MOVED && !s.nlp && s.bell_on && s.zone == ZONE_BAR && !s.pwr_on;
	struct layers L;
	render(&s, &L);
	const int bxp = grid_left() + UI_BELL_X + 4, byp = UI_STATUS_Y + UI_PWR_D / 2;
	const bool focus_fill = near_rgb(px[(size_t)byp * W + (size_t)bxp], TH->focus.rgb, 24);
	struct home_menu m = menu_with_store(ctl);
	menu_to_panel(&m);
	const enum hm_event e = mpress(&m, ARIEL_PAD_BUTTON_CIRCLE);
	const bool mback = e == HM_EV_FOCUS && m.view == HM_MENU && m.bell;
	snprintf(why, n, "opened %d, back the list %d, back closed with the bell focused %d (drawn in the focus colour %d); "
	         "over a title Circle: the menu on the bell %d", opened, list, closed, focus_fill, mback);
	return opened && list && closed && focus_fill && mback;
}

/* 14. the removed entries are gone */
static bool check14(unsigned ctl, char *why, size_t n)
{
	memset(&F, 0, sizeof F);
	static struct settings S2;
	settings_build(&F, &S2);
	if (ctl)                        /* the control: the removed category put back */
		S2.cat[S2.ncat++].name = "Notification list";
	bool cat = S2.ncat == 10 && SET_CATS == 10;
	for (unsigned c = 0; c < S2.ncat; c++)
		cat &= strcmp(S2.cat[c].name, "Notification list") != 0;
	bool rows = HM_ROWS == 8 && HM_ROW_CLOSE == 7;
	for (unsigned r = 0; r < HM_ROWS; r++)
		rows &= strcmp(hmd_row_names[r], "Notifications") != 0;
	fresh_store(0);
	struct home_menu with = menu_with_store(0), without;
	hm_init(&without, "Sample", 0);
	unsigned dw = 0, dn = 0;
	hm_home(&with, false, now);
	hm_home(&without, false, now);
	while (with.focus != HM_ROW_CLOSE && dw < 20 && mpress(&with, ARIEL_PAD_BUTTON_DOWN) == HM_EV_FOCUS)
		dw++;
	while (without.focus != HM_ROW_CLOSE && dn < 20 && mpress(&without, ARIEL_PAD_BUTTON_DOWN) == HM_EV_FOCUS)
		dn++;
	const bool downs = dw == dn && with.focus == HM_ROW_CLOSE && !with.bell;
	snprintf(why, n, "%u categories, none \"Notification list\" %d; %u rows, none \"Notifications\" %d; Down to Close "
	         "title %u presses with the store, %u without %d", S2.ncat, cat, (unsigned)HM_ROWS, rows, dw, dn, downs);
	return cat && rows && downs;
}

/* 15. the counter clears the bell's icon */
/* The panel's layout for the store's newest notification (id), focused in the list or opened; ctl the view's */
static void panel_of(uint32_t id, bool opened, unsigned ctl, struct nl_view *v, struct nlp_lay *l)
{
	struct nl_ui u = { .at = opened ? NL_OPEN : NL_LIST, .sel = 1, .sel_id = id, .open_id = opened ? id : 0, .ctl = ctl };
	nl_view(v, &st, &u, nld_title_name, t, NT);
	nlp_layout(&font, v, H, l);
}
static void foot_join(const struct nlp_lay *l, char *out, size_t n)
{
	out[0] = 0;
	for (unsigned k = 0; k < l->nfoot; k++)
		snprintf(out + strlen(out), n - strlen(out), "%s%s", k ? " " : "", l->foot[k]);
}

/* 16. the keys once, in the hint row (the author, 2026-12-23: "duplicated hints"): on a focused notification the
 * panel's foot names no key the hint row shows (no "Select opens", "Square deletes", "Back returns") and keeps the one
 * it has no prompt for ("Options: Delete All Notifications."), while the hint row offers Delete, Back and Open; an
 * opened one has no foot, the hint row Delete and Back. The panel's layout is both drawings' (notif_panel.h). Control
 * NLP_CTL_FOOT_KEYS (the foot repeats the keys, as before) */
static bool check16(unsigned ctl, char *why, size_t n)
{
	nlp_ctl = ctl;
	fresh_store(0);
	post(NOTIF_T_STORAGE, 0, NULL, "3 titles on USB drive 1");
	const uint32_t b = post(NOTIF_T_COPIES, 0, NULL, "Astro Bot copied to console storage");
	static struct nl_view v;
	static struct nlp_lay l;
	char foot[700];
	panel_of(b, false, 0, &v, &l);
	foot_join(&l, foot, sizeof foot);
	struct hint hs[3];
	const unsigned nh = nld_hints(&v, hs);
	const bool hints = nh == 3 && hs[0].act == PROMPT_DEL && hs[1].act == PROMPT_BACK && !strcmp(hs[2].verb, "Open");
	const bool keys = strstr(foot, "Select opens") || strstr(foot, "Square deletes") || strstr(foot, "Back returns");
	const bool opts = strstr(foot, NLP_FOOT_KEYS) != NULL;
	panel_of(b, true, 0, &v, &l);
	const unsigned ofoot = l.nfoot;
	const unsigned onh = nld_hints(&v, hs);
	const bool ohints = onh == 2 && hs[0].act == PROMPT_DEL && hs[1].act == PROMPT_BACK;
	nlp_ctl = 0;
	snprintf(why, n, "the list's foot \"%s\": a key the hint row shows %d, Options kept %d, the hint row Delete Back Open "
	         "%d; opened: %u foot lines, the hint row Delete Back %d", foot, keys, opts, hints, ofoot, ohints);
	return !keys && opts && hints && !ofoot && ohints;
}

/* 17. the type's name once (the banner's rule, notif_draw.h nb_repeats_type): a system post (its line the type's name)
 * opened shows the line and no type under it, the message right under the line (facts' place), and focused in the
 * list its foot does not open with the type's name its row already shows at the right; a title's post keeps its type
 * under its name and in the foot. Control NL_CTL_SOURCE_REPEAT (the line never marked as the type's name) */
static bool check17(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	const uint32_t a = post(NOTIF_T_STORAGE, 0, NULL, "3 titles on USB drive 1");
	static struct nl_view v;
	static struct nlp_lay l;
	char foot[700];
	panel_of(a, true, ctl, &v, &l);
	const bool sys_open = l.open && !strcmp(l.head, "Storage") && !l.facts[0] && l.msg_y == l.facts_y + UI_PMENU_IT_PAD_Y;
	char head[200], facts[200];
	snprintf(head, sizeof head, "%s", l.head);
	snprintf(facts, sizeof facts, "%s", l.facts);
	panel_of(a, false, ctl, &v, &l);
	foot_join(&l, foot, sizeof foot);
	const bool sys_row = !strcmp(l.it[1].src, "Storage");
	const bool sys_foot = strncmp(foot, "Storage", 7) != 0;
	const uint32_t b = post(NOTIF_T_TITLE, 0, "PPSA01234", "Trophy unlocked");
	panel_of(b, true, ctl, &v, &l);
	const bool ttl_open = !strcmp(l.head, "Sample") && !strcmp(l.facts, "Title");
	panel_of(b, false, ctl, &v, &l);
	char tfoot[700];
	foot_join(&l, tfoot, sizeof tfoot);
	const bool ttl_foot = !strncmp(tfoot, "Title \xc2\xb7 ", 8);
	snprintf(why, n, "a system post opened: \"%s\" over \"%s\" (%d); its row's source \"Storage\" %d, its foot \"%s\" (%d); "
	         "a title's opened \"Sample\" over \"Title\" %d, its foot \"%s\" (%d)", head, facts, sys_open, sys_row, foot,
	         sys_foot, ttl_open, tfoot, ttl_foot);
	return sys_open && sys_row && sys_foot && ttl_open && ttl_foot;
}

static bool check18(unsigned ctl, char *why, size_t n)
{
	fresh_store(0);
	const uint32_t a = notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 0, NULL, "11 packages on USB drive 1", PKS_PATH, now);
	notif_mark(&st, a, NOTIF_M_LEAD);
	static struct nl_view v;
	static struct nlp_lay l;
	panel_of(a, false, ctl, &v, &l);
	const bool row = !strncmp(l.it[1].text, "11 packages on USB drive", 24) && !strcmp(l.it[1].src, "Storage");
	const bool all = !strcmp(v.row[0].text, "11 packages on USB drive 1: " PKS_PATH);
	snprintf(why, n, "the row \"%s\" beside \"%s\", whole \"%s\"", l.it[1].text, l.it[1].src, v.row[0].text);
	return row && all;
}

static bool check15(unsigned ctl, char *why, size_t n)
{
	nlp_ctl = ctl;
	W = 1920;
	const int ix = UI_BELL_X + (UI_PWR_D - UI_PWR_ICON) / 2, iy = UI_STATUS_Y + (UI_PWR_D - UI_PWR_ICON) / 2;
	const unsigned counts[2] = { 3, 12 };
	bool ok = true;
	int o = 0;
	for (unsigned k = 0; k < 2; k++) {
		unseen_store(counts[k]);
		int bx, bw, by, bh;
		nlp_badge(&font, counts[k], H, &bx, &bw);
		nlp_badge_rows(H, &by, &bh);
		const bool apart = bw > 0 && (bx + bw <= ix || bx >= ix + UI_PWR_ICON || by + bh <= iy || by >= iy + UI_PWR_ICON);
		/* the GPU's bar, the bell focused; the CPU's menu, the bell focused (Up from Resume) */
		struct state s = home_state(0);
		s.zone = ZONE_BAR;
		s.bell_on = true;
		struct layers L;
		render(&s, &L);
		struct home_menu m = menu_with_store(0);
		hm_home(&m, false, now);
		mpress(&m, ARIEL_PAD_BUTTON_UP);
		draw_menu(&m);
		unsigned gin = 0, cin = 0, gbox = 0, cbox = 0;
		for (int y = iy; y < iy + UI_PWR_ICON; y++)
			for (int x = ix; x < ix + UI_PWR_ICON; x++) {
				gin += near_rgb(px[(size_t)y * W + (size_t)(grid_left() + x)], TH->ink.rgb, 24);
				cin += near_rgb(layer[(size_t)y * W + (size_t)(grid_left() + x)], TH->ink.rgb, 24);
			}
		for (int y = by; y < by + bh; y++)
			for (int x = bx; x < bx + bw; x++) {
				gbox += near_rgb(px[(size_t)y * W + (size_t)(grid_left() + x)], TH->ink.rgb, 24);
				cbox += near_rgb(layer[(size_t)y * W + (size_t)(grid_left() + x)], TH->ink.rgb, 24);
			}
		const bool drawn = m.bell && gbox > 0 && cbox > 0 && !gin && !cin;
		o += snprintf(why + o, n - (size_t)o, "%s%u: box %d..%d x %d..%d, the icon's %d..%d x %d..%d (apart %d); ink in "
		              "the icon's box GPU %u CPU %u, in the counter's GPU %u CPU %u (%d)", k ? "; " : "", counts[k], bx,
		              bx + bw, by, by + bh, ix, ix + UI_PWR_ICON, iy, iy + UI_PWR_ICON, apart, gin, cin, gbox, cbox, drawn);
		if (o < 0 || (size_t)o >= n)
			o = (int)n - 1;
		ok = ok && apart && drawn;
	}
	nlp_ctl = 0;
	return ok;
}

/* ---- the previews ---- */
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
/* The screen's pixel (px) at (x, y), or the menu's layer over a stand-in title picture (a dusk gradient), RGB */
static uint32_t shot_px(unsigned x, unsigned y, bool over_title)
{
	uint32_t p = px[(size_t)y * W + x];
	if (over_title) {
		const double u = (double)y / H, v = (double)x / W;
		const double bg[3] = { 40 + 150 * u + 30 * v, 60 + 70 * u, 110 - 40 * u + 40 * v };
		const uint32_t l = layer[(size_t)y * W + x];
		const double a = (l >> 24) / 255.0;
		uint8_t o[3];
		for (int c = 0; c < 3; c++) {
			const double ch = (double)(l >> (16 - 8 * c) & 0xff) + bg[c] * (1 - a);
			o[c] = (uint8_t)lround(ch < 0 ? 0 : ch > 255 ? 255 : ch);
		}
		p = (uint32_t)o[0] << 16 | (uint32_t)o[1] << 8 | o[2];
	}
	return p;
}
/* The pixels x0 .. x0 + cw - 1, y0 .. y0 + ch - 1, each one z x z (nearest), to DIR/NAME.png */
static void png_crop(const char *dir, const char *name, bool over_title, unsigned x0, unsigned y0, unsigned cw,
                     unsigned ch, unsigned z)
{
	const unsigned ow = cw * z, oh = ch * z;
	uint8_t *raw = malloc((size_t)oh * (ow * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < oh; y++) {
		uint8_t *r = raw + (size_t)y * (ow * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < ow; x++) {
			const uint32_t p = shot_px(x0 + x / z, y0 + y / z, over_title);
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
		put_be32(ihdr, ow);
		put_be32(ihdr + 4, oh);
		ihdr[8] = 8;
		ihdr[9] = 2;
		png_chunk(f, "IHDR", ihdr, 13);
		uLongf zn = compressBound((uLong)oh * (ow * 3 + 1));
		uint8_t *zb = malloc(zn);
		compress2(zb, &zn, raw, (uLong)oh * (ow * 3 + 1), 6);
		png_chunk(f, "IDAT", zb, (uint32_t)zn);
		png_chunk(f, "IEND", NULL, 0);
		free(zb);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}
/* the whole screen */
static void png(const char *dir, const char *name, bool over_title)
{
	png_crop(dir, name, over_title, 0, 0, W, H, 1);
}
/* The screen and NAME-zoom: the bell's corner (the status pill's end, the bell, the power button, the counter's
 * room above them) three times over, for the author's look at the counter's detail */
static void png_bell(const char *dir, const char *name, bool over_title)
{
	png(dir, name, over_title);
	char zn[256];
	snprintf(zn, sizeof zn, "%s-zoom", name);
	png_crop(dir, zn, over_title, (unsigned)(grid_left() + UI_BELL_X - 56), UI_STATUS_Y - 36, 180, 96, 3);
}
/* a store of six notifications, the newest three unseen (the others opened) */
static void sample_store(void)
{
	fresh_store(0);
	notif_dnd(&st, true);           /* nothing pops up over the previews */
	const uint32_t k[3] = {
		post(NOTIF_T_STORAGE, 0, NULL, "3 titles on ARIEL-GAMES"),
		post(NOTIF_T_REPORTS, 0, NULL, "The report was saved to USB drive 1"),
		post(NOTIF_T_SETTINGS, 0, NULL, "The HUD opacity was not saved"),
	};
	for (unsigned i = 0; i < 3; i++)
		notif_open(&st, k[i]);
	post(NOTIF_T_COPIES, 0, NULL, "Sample was copied to console storage");
	post(NOTIF_T_TITLE, 0, "PPSA01234", "Trophy unlocked: First Steps");
	post(NOTIF_T_STORAGE, 0, NULL, "Couldn't read USB drive 2: the file system is not supported");
	notif_dnd(&st, false);
}
static void shot(const char *dir, const char *name, const struct state *s)
{
	struct layers L;
	render(s, &L);
	if (strncmp(name, "bell-", 5))
		png(dir, name, false);
	else
		png_bell(dir, name, false);
}
static void previews(const char *dir)
{
	printf("== the previews\n");
	W = 1920;
	sample_store();
	struct state s = home_state(0);
	shot(dir, "bell-badge-1920", &s);                       /* Home, the bell's counter 3 */
	s.zone = ZONE_BAR;
	s.bell_on = true;
	shot(dir, "bell-focused-1920", &s);                     /* the bell focused */
	for (unsigned i = 0; i < NOTIF_MAX; i++)
		if (st.e[i].id)
			notif_open(&st, st.e[i].id);
	s = home_state(0);
	shot(dir, "bell-no-badge-1920", &s);                    /* every one seen: no counter */
	unseen_store(12);
	s = home_state(0);
	shot(dir, "bell-badge-9plus-1920", &s);                 /* twelve unseen: the counter's cap, "9+" */
	for (unsigned k = 0; k < 2; k++) {
		W = k ? 2560 : 1920;
		sample_store();
		s = list_state(0);
		nav(&s, 1, false, false, 0);
		nav(&s, 1, false, false, 0);                    /* the second notification focused */
		shot(dir, k ? "panel-2560" : "panel-1920", &s);
	}
	W = 1920;
	fresh_store(0);
	s = list_state(0);
	shot(dir, "panel-empty-1920", &s);
	sample_store();
	s = list_state(0);
	nav(&s, 1, false, false, 0);
	nav(&s, 0, false, false, NL_KEY_OPTIONS);
	shot(dir, "panel-options-1920", &s);
	nav(&s, 0, false, true, 0);
	shot(dir, "panel-delete-all-1920", &s);
	sample_store();
	s = list_state(0);
	nav(&s, 1, false, false, 0);
	nav(&s, 0, false, true, 0);
	shot(dir, "panel-opened-1920", &s);
	sample_store();
	s = list_state(0);
	nav(&s, 0, false, true, 0);                             /* Do Not Disturb on, focused */
	shot(dir, "panel-dnd-1920", &s);
	/* the Home menu over a stand-in title */
	sample_store();
	struct home_menu m = menu_with_store(0);
	hm_home(&m, false, now);
	draw_menu(&m);
	png_bell(dir, "over-title-menu-1920", true);
	mpress(&m, ARIEL_PAD_BUTTON_UP);
	draw_menu(&m);
	png_bell(dir, "over-title-bell-1920", true);
	mpress(&m, ARIEL_PAD_BUTTON_CROSS);
	mpress(&m, ARIEL_PAD_BUTTON_DOWN);
	mpress(&m, ARIEL_PAD_BUTTON_DOWN);
	draw_menu(&m);
	png(dir, "over-title-panel-1920", true);
	/* the grid fitted to a 16:10 screen (layout.h ui_grid_h: 1080 lines centred, 60-line bands), 16:9 and 21:9 beside
	 * it: the bell's panel, and the banner over Home (its pop-up laid out as launcher.c does, nb_layout_system) */
	static const unsigned fw[3][2] = { { 1920, 1200 }, { 1920, 1080 }, { 2560, 1080 } };
	for (unsigned k = 0; k < 3; k++) {
		W = fw[k][0];
		H = fw[k][1];
		char name[64];
		sample_store();
		s = list_state(0);
		nav(&s, 1, false, false, 0);
		nav(&s, 1, false, false, 0);
		snprintf(name, sizeof name, "fit-panel-%ux%u", W, H);
		shot(dir, name, &s);
		sample_store();
		post(NOTIF_T_COPIES, 0, NULL, "Sample was copied to console storage");
		static struct nb_box b;
		s = home_state(0);
		if (nb_layout_system(&font, W, H, &st, t, NT, &b)) {
			s.nb = &b;
			s.nb_a = 2048u;
			s.nb_cue = true;
		} else
			expect(false, "the preview's banner: none up");
		snprintf(name, sizeof name, "fit-banner-%ux%u", W, H);
		shot(dir, name, &s);
	}
	W = 1920;
	H = 1080;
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
	px = malloc((size_t)WMAX * HMAX * 4);
	layer = malloc((size_t)WMAX * HMAX * 4);
	if (!px || !layer)
		return 1;
	geom = lib_geom_for(H);
	static struct lib_title lt[NT];
	for (unsigned k = 0; k < NT; k++) {
		const unsigned side[LIB_NCARDS] = { geom.small, geom.large, geom.grid, geom.lift, geom.page, geom.store };
		uint8_t **dst[LIB_NCARDS] = { &lt[k].cover, &lt[k].large, &lt[k].grid, &lt[k].lift, &lt[k].page, &lt[k].store };
		for (unsigned c = 0; c < LIB_NCARDS; c++) {
			*dst[c] = malloc((size_t)side[c] * side[c] * 4);
			if (!*dst[c])
				return 1;
			memset(*dst[c], 128, (size_t)side[c] * side[c] * 4);
		}
		lib_cover_finish(&lt[k], &geom);
	}
	if (lib_atlas_build(&atlas, &geom, lt, NT))
		return 1;
	img = (struct ui_image){ atlas.rgba, atlas.w, atlas.h };
	snprintf(t[0].name, sizeof t[0].name, "Sample");
	snprintf(t[0].id, sizeof t[0].id, "PPSA01234");
	t[0].game = true;
	t[0].tile = -1;

	typedef bool (*check_fn)(unsigned, char *, size_t);
	static const struct { check_fn fn; const char *label; unsigned ctl; const char *ctl_name; } checks[] = {
		{ check1, "1. Do Not Disturb", NOTIF_CTL_DND_BLIND, "dnd-blind (Do Not Disturb ignored)" },
		{ check2, "2. the newest first", NL_CTL_OLDEST_FIRST, "oldest-first" },
		{ check3, "3. the focus follows its notification", NL_CTL_FOCUS_BY_INDEX, "focus-by-index" },
		{ check4, "4. Square deletes the focused one only", NL_CTL_SQUARE_OFF_BY_ONE,
		  "square-off-by-one (the one under the focus)" },
		{ check5, "5. a deleted pop-up ends at once", NOTIF_CTL_DELETE_UP, "delete-up (the pop-up left up)" },
		{ check6, "6. Delete All asks first", NL_CTL_ASK_SKIPPED, "ask-skipped (deleted with no question)" },
		{ check7, "7. opening marks it seen", NL_CTL_OPEN_NO_SEEN, "open-no-seen" },
		{ check8, "8. the unseen marked in both drawings", NL_CTL_NO_MARK, "no-mark" },
		{ check9, "9. the banner's Home cue opens it", NL_CTL_CUE_MENU, "cue-menu (the cue opens nothing)" },
		{ check10, "10. the counter counts the unseen, none at 0", NLP_CTL_BADGE_ZERO, "badge-zero (a \"0\" counter)" },
		{ check11, "11. the counter's cap", NLP_CTL_NO_CAP, "no-cap (the number past 9)" },
		{ check12, "12. the bell opens the panel", NL_CTL_NO_BELL, "no-bell (the bell never focused)" },
		{ check13, "13. back gives the focus back to the bell", NL_CTL_LEAVE_LOST, "leave-lost (the focus off the bell)" },
		{ check14, "14. the removed entries are gone", 1u, "old-entries (the Settings category put back)" },
		{ check15, "15. the counter clears the bell's icon", NLP_CTL_ON_ICON, "on-icon (the counter 6 px above the bell)" },
		{ check16, "16. the keys once, in the hint row", NLP_CTL_FOOT_KEYS, "foot-keys (the foot repeats the keys)" },
		{ check17, "17. the type's name once", NL_CTL_SOURCE_REPEAT,
		  "source-repeat (the line never marked as the type's name)" },
		{ check18, "18. a drive's packages in the list", NL_CTL_LEAD_BLIND, "lead-blind (what was found at the row's right)" },
	};
	const unsigned nc = sizeof checks / sizeof checks[0];
	char what[1200], why[1000];
	printf("== the notification list behind the bell (sdk/PROPOSAL-notifications.md 6A, step 5)\n");
	for (unsigned i = 0; i < nc; i++) {
		const bool ok = checks[i].fn(0, why, sizeof why);
		snprintf(what, sizeof what, "%s: %s", checks[i].label, why);
		expect(ok, what);
	}
	printf("== controls (each fed into its check, which must fail)\n");
	for (unsigned i = 0; i < nc; i++) {
		const bool pass = checks[i].fn(checks[i].ctl, why, sizeof why);
		printf("        control %s: %s (%s)\n", checks[i].ctl_name, pass ? "NOT SEEN" : "seen", why);
		snprintf(what, sizeof what, "control seen: %u, %s", i + 1, checks[i].ctl_name);
		expect(!pass, what);
	}
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		mkdir(argv[2], 0755);
		previews(argv[2]);
	}
	printf("notif_list_test: %u checks, %u controls, %d failed\n", nc, nc, fails);
	return fails ? 1 : 0;
}
