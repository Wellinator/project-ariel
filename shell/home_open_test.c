/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Home with a title kept open behind it, the launcher's side of each frame on the
 * CPU (launcher/home_open.h; sdk/PROPOSAL-home-with-title-open.md 3A, step 2b).
 *
 * 1. Home's button: an edge per press; after a hold went to Home (ho_home_arm) the button still
 *    held on arrival is no press, its release and a new press are.
 * 2. One session on Home, frame by frame, with the menu's rules (launcher/home_menu.h) set over
 *    Home: Home opens the menu and the pad is held (busy) while it is up, the frame that closes it
 *    included, and released after; Circle dismisses; Resume answers HO_RESUME; Options on another
 *    tile or on the bar asks nothing; Options on the open title asks, Keep playing dismisses;
 *    Options, Down, Cross answers HO_CLOSE; with a closing title Options asks nothing and Cross on
 *    it waits; several states in one frame are each seen (a press and its release inside one
 *    frame still counts); the notice holds the pad (nothing happens); a scripted press is a press.
 * 3. The mark for the UI track's drawing: none, open and resumable, revoked, closing.
 * 4. Over the title (on_home false) the step does nothing (the title's loop has its own rules).
 * 5. The banner's Home cue over Home (notifications step 5): Home with the banner drawn (in.notif) opens the menu on
 *    the bell's panel with that notification opened and seen, as over the title; with no banner, the menu on Resume.
 * 6. The cue only where Home opens it (ho_cue, the review of the 2026-12-23 commit): drawn with the banner up, then Home opens
 *    it; none while a title launches, while the notice is up (Home does nothing then) or with no banner.
 *
 * Controls, each must be seen failing its check: HO_CTL_NO_ARM (the hold opens the menu on
 * arrival), HO_CTL_OPT_ANY (Options asks on another tile), HO_CTL_NOT_BUSY (the navigation
 * moves under the menu), HO_CTL_NO_WAIT (Cross on a closing title resumes it), HO_CTL_NO_CUE (Home on the
 * banner opens the menu on Resume, as before the fix), HO_CTL_CUE_ALWAYS (the cue drawn whenever the banner is
 * up: during a launch and over the notice too).
 *
 * Exit: 0 every check and control as expected, 1 otherwise.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "launcher/home_open.h"

#define MS 1000000ull

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void control(bool check, const char *what)
{
	printf("%s control: %s\n", !check ? "[ok]   " : "[FAIL] ", what);
	fails += check;
}

/* One frame with these pad states (and the other inputs as given). */
static struct ho_out frame(struct home_menu *m, const struct ho_title *t, struct ho_in in, const uint32_t *st, int n,
                           uint64_t *now)
{
	in.states = st;
	in.n = n;
	return ho_step(m, t, &in, *now += 16 * MS);
}

/* A press of b over two frames (down, then up); the first frame's answer. */
static struct ho_out press(struct home_menu *m, const struct ho_title *t, struct ho_in in, uint32_t b, uint64_t *now)
{
	const uint32_t down = b, up = 0;
	const struct ho_out o = frame(m, t, in, &down, 1, now);
	struct ho_in quiet = { .ctl = in.ctl };
	frame(m, t, quiet, &up, 1, now);
	return o;
}

/* 1. the hold that went to Home is no press there */
static bool arm_holds(unsigned ctl)
{
	uint32_t prev = 0;
	bool ok = ho_home_edge(&prev, ARIEL_PAD_SYSTEM_HOME);                /* the hold begins (over the title) */
	prev = 0;                                                       /* nav saw nothing while the title ran */
	ho_home_arm(&prev, ctl);                                        /* arrived on Home */
	ok &= !ho_home_edge(&prev, ARIEL_PAD_SYSTEM_HOME);                   /* still held: no press */
	ok &= !ho_home_edge(&prev, 0);                                  /* released */
	ok &= ho_home_edge(&prev, ARIEL_PAD_SYSTEM_HOME);                    /* a new press */
	ok &= !ho_home_edge(&prev, ARIEL_PAD_SYSTEM_HOME);                   /* held: one edge only */
	return ok;
}

static void home_on_home(struct home_menu *m, uint64_t now)
{
	hm_init(m, "Title A", 2);
	hm_where_set(m, HM_OVER_HOME, now);
}

/* Options on another tile asks nothing */
static bool options_only_on_open(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 1000 * MS;
	home_on_home(&m, t);
	const struct ho_title ti = { true, true, true, true, 0 };
	const struct ho_out o = press(&m, &ti, (struct ho_in){ .options = true, .focus_on_open = false, .ctl = ctl },
	                              ARIEL_PAD_BUTTON_OPTIONS, &t);
	return o.ev == HM_EV_NONE && !o.busy && m.view == HM_CLOSED;
}

/* the menu up holds the pad: a Down moves the menu, the launcher waits */
static bool menu_holds_pad(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 1000 * MS;
	home_on_home(&m, t);
	const struct ho_title ti = { true, true, true, true, 0 };
	const uint32_t none = 0;
	bool ok = frame(&m, &ti, (struct ho_in){ .home = true, .ctl = ctl }, &none, 1, &t).busy;
	const struct ho_out d = press(&m, &ti, (struct ho_in){ .ctl = ctl }, ARIEL_PAD_BUTTON_DOWN, &t);
	ok &= d.ev == HM_EV_FOCUS && d.busy && m.focus == HM_ROW_CLOSE;
	const struct ho_out c = press(&m, &ti, (struct ho_in){ .ctl = ctl }, ARIEL_PAD_BUTTON_CIRCLE, &t);
	ok &= c.ev == HM_EV_DISMISS && c.busy;          /* the closing frame too: its Circle is not Home's Back */
	ok &= !frame(&m, &ti, (struct ho_in){ .ctl = ctl }, &none, 1, &t).busy;
	return ok;
}

/* 5. Home on the banner over Home: the bell's panel, that notification opened (and seen) */
static bool cue_opens(unsigned ctl)
{
	static struct notif_store s;
	struct home_menu m;
	uint64_t t = 1000 * MS;
	notif_init(&s, NOTIF_DISPLAY_MS);
	home_on_home(&m, t);
	m.nstore = &s;
	const uint32_t id = notif_post(&s, NOTIF_T_SYSTEM, NOTIF_RESULT, 0, NULL, "System", "A notification", t);
	const struct ho_title ti = { true, true, true, true, 0 };
	const struct ho_out o = frame(&m, &ti, (struct ho_in){ .home = true, .notif = id, .ctl = ctl }, NULL, 0, &t);
	return id && o.ev == HM_EV_OPEN && o.cue && o.busy && o.act == HO_NONE && m.view == HM_LIST && m.bell &&
	       m.nl.at == NL_OPEN && m.nl.open_id == id && !notif_unseen(&s);
}

/* with no banner drawn, Home is the menu on Resume as ever */
static bool no_cue_menu(void)
{
	static struct notif_store s;
	struct home_menu m;
	uint64_t t = 1000 * MS;
	notif_init(&s, NOTIF_DISPLAY_MS);
	home_on_home(&m, t);
	m.nstore = &s;
	notif_post(&s, NOTIF_T_SYSTEM, NOTIF_RESULT, 0, NULL, "System", "A notification", t);
	const struct ho_title ti = { true, true, true, true, 0 };
	const struct ho_out o = frame(&m, &ti, (struct ho_in){ .home = true }, NULL, 0, &t);
	return o.ev == HM_EV_OPEN && !o.cue && m.view == HM_MENU && !m.bell && m.focus == HM_ROW_RESUME &&
	       notif_unseen(&s) == 1;
}

/* 6. the cue only where Home opens it: up and free, Home opens it; launching, the notice, no banner: no cue */
static bool cue_where_home_opens(unsigned ctl)
{
	static struct notif_store s;
	struct home_menu m;
	uint64_t t = 1000 * MS;
	notif_init(&s, NOTIF_DISPLAY_MS);
	home_on_home(&m, t);
	m.nstore = &s;
	const uint32_t id = notif_post(&s, NOTIF_T_SYSTEM, NOTIF_RESULT, 0, NULL, "System", "A notification", t);
	const struct ho_title ti = { true, true, true, true, 0 };
	bool ok = id && ho_cue(true, id, false, false, ctl) == id;
	ok &= !ho_cue(true, id, false, true, ctl);              /* a title launching: Home does nothing */
	ok &= !ho_cue(false, id, false, false, ctl);            /* no banner drawn */
	const uint32_t over_note = ho_cue(true, id, true, false, ctl);
	const struct ho_out o = frame(&m, &ti, (struct ho_in){ .home = true, .note = true, .notif = over_note, .ctl = ctl },
	                              NULL, 0, &t);
	ok &= o.ev == HM_EV_NONE && !o.cue && m.view == HM_CLOSED;   /* the notice holds the pad: Home opens nothing */
	ok &= !over_note;                                       /* so no cue over it */
	const struct ho_out h = frame(&m, &ti, (struct ho_in){ .home = true, .notif = ho_cue(true, id, false, false, ctl),
	                              .ctl = ctl }, NULL, 0, &t);
	return ok && h.cue && m.nl.open_id == id;               /* drawn: Home opens it */
}

/* Cross on the closing open title waits */
static bool closing_waits(unsigned ctl)
{
	const struct ho_title closing = { true, true, false, false, 3 };
	return ho_play_waits(&closing, 3, ctl) && !ho_play_waits(&closing, 1, ctl);
}

static void session(void)
{
	struct home_menu m;
	uint64_t t = 1000 * MS;
	home_on_home(&m, t);
	const struct ho_title ti = { true, true, true, true, 0 };
	struct ho_out o;
	printf("== one session on Home with the title open (launcher/home_open.h)\n");

	o = frame(&m, &ti, (struct ho_in){ .home = true }, NULL, 0, &t);
	expect(o.ev == HM_EV_OPEN && o.busy && o.act == HO_NONE && m.view == HM_MENU, "Home pressed: the menu over Home, "
	       "the pad held");
	o = press(&m, &ti, (struct ho_in){ 0 }, ARIEL_PAD_BUTTON_CIRCLE, &t);
	expect(o.ev == HM_EV_DISMISS && o.act == HO_NONE && m.view == HM_CLOSED, "Circle: dismissed, Home stays");
	expect(menu_holds_pad(0), "while up the pad is the menu's (Down moves its focus), the closing frame included; "
	       "released after");

	frame(&m, &ti, (struct ho_in){ .home = true }, NULL, 0, &t);
	o = press(&m, &ti, (struct ho_in){ 0 }, ARIEL_PAD_BUTTON_CROSS, &t);
	expect(o.ev == HM_EV_RESUME && o.act == HO_RESUME, "Cross on Resume: HO_RESUME (the screen given back)");

	home_on_home(&m, t);
	expect(options_only_on_open(0), "Options with the focus on another tile (or the bar): nothing");
	o = press(&m, &ti, (struct ho_in){ .options = true, .focus_on_open = true }, ARIEL_PAD_BUTTON_OPTIONS, &t);
	expect(o.ev == HM_EV_ASK && o.busy && m.view == HM_ASK && m.direct && m.answer == HM_ANS_KEEP,
	       "Options on the open title: the question, Keep playing focused, the pad held");
	o = press(&m, &ti, (struct ho_in){ 0 }, ARIEL_PAD_BUTTON_CROSS, &t);
	expect(o.ev == HM_EV_DISMISS && o.act == HO_NONE, "Keep playing: dismissed, the title kept open");

	press(&m, &ti, (struct ho_in){ .options = true, .focus_on_open = true }, ARIEL_PAD_BUTTON_OPTIONS, &t);
	press(&m, &ti, (struct ho_in){ 0 }, ARIEL_PAD_BUTTON_DOWN, &t);
	o = press(&m, &ti, (struct ho_in){ 0 }, ARIEL_PAD_BUTTON_CROSS, &t);
	expect(o.ev == HM_EV_CLOSE_TITLE && o.act == HO_CLOSE && m.view == HM_CLOSED,
	       "Options, Down, Cross: HO_CLOSE (the launcher closes it, Home stays)");

	const struct ho_title closing = { true, true, false, false, 0 };
	o = press(&m, &closing, (struct ho_in){ .options = true, .focus_on_open = true }, ARIEL_PAD_BUTTON_OPTIONS, &t);
	expect(o.ev == HM_EV_NONE && !o.busy, "a closing title: Options asks nothing");
	expect(closing_waits(0), "a closing title: Cross on it waits for its end (on another tile: no wait)");

	{       /* a press and its release inside one frame: both states seen */
		home_on_home(&m, t);
		frame(&m, &ti, (struct ho_in){ .home = true }, NULL, 0, &t);
		const uint32_t two[] = { ARIEL_PAD_BUTTON_LEFT, 0, ARIEL_PAD_BUTTON_DOWN, 0 };
		frame(&m, &ti, (struct ho_in){ 0 }, two, 4, &t);
		expect(m.rail && m.group == HM_GROUP_HUD, "two presses inside one frame: each counted (Resume -> the rail "
		       "-> HUD)");
	}
	{       /* the notice holds the pad */
		home_on_home(&m, t);
		o = frame(&m, &ti, (struct ho_in){ .home = true, .note = true }, NULL, 0, &t);
		expect(o.ev == HM_EV_NONE && !o.busy && m.view == HM_CLOSED, "the launcher's notice up: Home does nothing here");
	}
	{       /* a scripted press (--auto-home-open) */
		frame(&m, &ti, (struct ho_in){ .home = true }, NULL, 0, &t);
		o = frame(&m, &ti, (struct ho_in){ .script = ARIEL_PAD_BUTTON_CIRCLE }, NULL, 0, &t);
		expect(o.ev == HM_EV_DISMISS && m.view == HM_CLOSED, "a scripted Circle: dismissed");
	}
	{       /* over the title: nothing (title_loop's rules) */
		const struct ho_title on_title = { true, false, true, true, 0 };
		struct home_menu mt;
		hm_init(&mt, "Title A", 2);
		o = frame(&mt, &on_title, (struct ho_in){ .home = true }, NULL, 0, &t);
		expect(o.ev == HM_EV_NONE && !o.busy && mt.view == HM_CLOSED, "the title on the screen: the step does nothing");
	}

	printf("== the open title's mark (struct state open, open_resumable)\n");
	int open;
	bool res;
	const struct ho_title none = { 0 }, revoked = { true, true, false, true, 2 }, live = { true, true, true, true, 2 };
	ho_mark(&none, &open, &res);
	bool ok = open == -1 && !res;
	ho_mark(&live, &open, &res);
	ok &= open == 2 && res;
	ho_mark(&revoked, &open, &res);
	ok &= open == 2 && !res;
	ho_mark(&closing, &open, &res);
	ok &= open == 0 && !res;
	expect(ok, "none -1; open and resumable; revoked: open, not resumable; closing: open, not resumable");
}

int main(void)
{
	printf("== Home's button\n");
	expect(arm_holds(0), "the hold still held on arrival is no press; released and pressed again: one press");
	session();
	printf("== the banner's Home cue over Home (notifications step 5)\n");
	expect(cue_opens(0), "Home with the banner drawn: the menu on the bell's panel, that notification opened and seen");
	expect(no_cue_menu(), "Home with no banner: the menu on Resume, the notification still unseen");
	expect(cue_where_home_opens(0), "the cue only where Home opens it: none while launching, over the notice or "
	       "with no banner; drawn, Home opens it");

	printf("== controls (each check must fail)\n");
	control(arm_holds(HO_CTL_NO_ARM), "the hold counted as a press on arrival (HO_CTL_NO_ARM) is seen");
	control(options_only_on_open(HO_CTL_OPT_ANY), "Options asking on another tile (HO_CTL_OPT_ANY) is seen");
	control(menu_holds_pad(HO_CTL_NOT_BUSY), "the navigation moving under the menu (HO_CTL_NOT_BUSY) is seen");
	control(closing_waits(HO_CTL_NO_WAIT), "Cross on a closing title resuming it (HO_CTL_NO_WAIT) is seen");
	control(cue_opens(HO_CTL_NO_CUE), "Home on the banner opening the menu on Resume (HO_CTL_NO_CUE) is seen");
	control(cue_where_home_opens(HO_CTL_CUE_ALWAYS), "the cue drawn where Home opens nothing (HO_CTL_CUE_ALWAYS) is seen");

	printf("%s\n", fails ? "home_open_test: FAIL" : "home_open_test: PASS");
	return fails ? 1 : 0;
}
