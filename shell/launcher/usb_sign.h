/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's "USB drive being read" sign and its result toasts (DESIGN/components.md
 * "Navigation", the status pill; the author's design, 2026-12-19). Header-only: used by launcher/library.h (the
 * atlas), launcher/home.h (the bar), launcher.c (the turn) and shell/usb_sign_test.
 *
 * Fed by the drives' reading state (launcher/usb_state.h, main's, since 2026-12-19; the stand-in before it):
 *
 *   the sign   while any drive is being read (SEEN, MOUNTING or SCANNING), a 24 px USB icon in ink inside the status
 *              pill, left of the clock, and an 8 px dot right of it that pulses: its opacity from 100 % down to
 *              USB_DOT_LO / 2048 (30 %) and back on a raised cosine, once every USB_PULSE_MS (1400 ms, the launch
 *              screen's sweep), brightest when the sign appears. With reduced motion the dot is steady at 100 %. The
 *              dot is the focus token (mint; ink where a theme has none): DESIGN.md's One Mint Rule lets "a small mint
 *              dot" mark a thing that is on, and the launch screen's loading bar already shows activity in mint. The
 *              icon leaves when no drive is being read.
 *   the toast  when a drive's reading ends (DONE or FAILED, a new change), the launcher's pop-up (launcher/notify.h, the banner)
 *              says the result: "<N> titles on <drive>", "1 title on <drive>", "No titles on <drive>", or
 *              "Couldn't read <drive>: <reason>" ("Couldn't read <drive>" with no reason). One result is held per
 *              drive, the latest replacing an older one not yet shown; while a title runs nothing is shown and the
 *              results wait; on the system screens each one is posted once, the oldest first, when no other toast
 *              is up. A result already there at the launcher's first turn (a drive read before it started, the
 *              system disk's ARIEL-GAMES on every boot) posts nothing: only a drive that ends while the launcher runs.
 *
 *   packages   with the Package Installer (usb_sign_turn_packs, its drives' counts): a drive's result waits until its packages
 *              are counted, so that one pop-up says both, or for USB_PACKS_NS of the system screens' own turns; then its
 *              titles are said alone, and the packages of that mount in no pop-up. A count known anew (after a title
 *              every one is) is no result: only a drive that ends posts. A failed drive, or one gone meanwhile, does not
 *              wait, nor does another drive's result behind one that waits.
 *
 * Drawn as the launcher's other bar items are: two image quads from the atlas (the icon and the dot, baked here on the
 * CPU once per atlas, white with alpha = coverage, 4 x 4 samples a pixel as launcher/page_shapes.h), coloured by the
 * quad; the GPU draws them with the rest of the bar (shell/ui_img.frag). The dot's pulse is its quad's alpha, worked
 * out from the frame's time once a frame (usb_dot_a), as the launch fade and the row's move are (launcher.c): no CPU
 * drawing, no redraw loop of its own.
 *
 * The icon (24 x 24, viewBox 0 0 24 24, stroke-width 2, fill none; drawn for Ariel, no file copied): a USB stick, its
 * connector the rectangle (8, 3)-(16, 9) with two 1.5 px square contacts at (10, 5) and (12.5, 5), its body the
 * rounded rectangle (6, 9)-(18, 21), radius 2.5. The dot: a disc of diameter 8.
 *
 * Controls (shell/usb_sign_test), usb_sign_ctl: USB_CTL_DONE_READS (DONE counted as being read: the icon stays),
 * USB_CTL_PLURAL (the plural for any count: "1 titles"), USB_CTL_SHOW_TWICE (a result kept after it is posted),
 * USB_CTL_DROP_IN_TITLE (a result that ends during a title dropped), USB_CTL_OVER_CLOCK (the clock not moved right of
 * the sign), USB_CTL_START_RESULT (a result already there at the first turn posted), USB_CTL_NO_WAIT (a result posted
 * before its packages are counted), USB_CTL_WAIT_EVER (waited for with no bound), USB_CTL_KNOWN_POSTS (a count known anew
 * taken for a drive that ended).
 */
#ifndef ARIEL_LAUNCHER_USB_SIGN_H
#define ARIEL_LAUNCHER_USB_SIGN_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "page_shapes.h"
#include "ui.h"
#include "usb_state.h"          /* main's state (sdk/PROPOSAL-usb-state.md); usb_state_standin.h no longer included */

#define USB_ICON_PX     24      /* the power button's icon's size (page_shapes.h PS_POWER_PX) */
#define USB_DOT_D       8
#define USB_DOT_GAP     4       /* the icon to the dot */
#define USB_SIGN_W      (USB_ICON_PX + USB_DOT_GAP + USB_DOT_D)
#define USB_SIGN_GAP    12      /* the dot to the clock */
#define USB_PULSE_MS    1400    /* one pulse: the launch screen's sweep (launch.h LAUNCH_SWEEP_MS) */
#define USB_DOT_LO      614     /* the dimmest, k / 2048: 30 % */
#define USB_TOAST_MAX   200     /* home.h TOAST_MAX */
#define USB_PACKS_NS    5000000000ull   /* a result's longest wait for its packages' count (Ariel's: a folder's names are read in well under it) */
#define USB_PACKS_STEP  100000000ull    /* a turn's most in that wait: a title in between is no wait */

enum { USB_CTL_DONE_READS = 1u << 0, USB_CTL_PLURAL = 1u << 1, USB_CTL_SHOW_TWICE = 1u << 2,
       USB_CTL_DROP_IN_TITLE = 1u << 3, USB_CTL_OVER_CLOCK = 1u << 4, USB_CTL_START_RESULT = 1u << 5,
       USB_CTL_NO_WAIT = 1u << 6, USB_CTL_WAIT_EVER = 1u << 7, USB_CTL_KNOWN_POSTS = 1u << 8 };
static unsigned usb_sign_ctl;

/* ---- the shapes (the atlas) ---- */

enum usb_kind { USB_K_ICON, USB_K_DOT, USB_NKINDS };

static inline unsigned usb_d(unsigned k) { return k == USB_K_ICON ? USB_ICON_PX : USB_DOT_D; }
static inline unsigned usb_px(unsigned k, unsigned h) { return (unsigned)ceil(usb_d(k) * h / 1080.0); }
static inline unsigned usb_x(unsigned k, unsigned h)
{
	unsigned x = 0;
	for (unsigned i = 0; i < k; i++)
		x += usb_px(i, h) + 1;
	return x;
}
static inline unsigned usb_row_w(unsigned h) { return usb_x(USB_NKINDS, h); }
static inline unsigned usb_row_h(unsigned h) { return usb_px(USB_K_ICON, h); }

/* The signed distance from (x, y) to the rounded rectangle centred (cx, cy), half sizes (hx, hy), radius r. */
static inline double usb_box_d(double x, double y, double cx, double cy, double hx, double hy, double r)
{
	const double qx = fabs(x - cx) - hx + r, qy = fabs(y - cy) - hy + r;
	const double ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
	return sqrt(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

/* Is (x, y), in design units from the shape's top-left corner, inside shape k? */
static inline int usb_inside(unsigned k, double x, double y)
{
	if (k == USB_K_DOT)
		return ps_in_disc(USB_DOT_D, x, y);
	const double u = x * PS_VIEW / USB_ICON_PX, v = y * PS_VIEW / USB_ICON_PX;
	return fabs(usb_box_d(u, v, 12, 6, 4, 3, 0)) <= PS_INFO_HW ||          /* the connector */
	       fabs(usb_box_d(u, v, 12, 15, 6, 6, 2.5)) <= PS_INFO_HW ||       /* the body */
	       (v >= 5 && v <= 6.5 && ((u >= 10 && u <= 11.5) || (u >= 12.5 && u <= 14)));      /* the contacts */
}

/* Bakes the row for a screen h lines tall into rgba (pitch in px) at (x0, y0), n x n samples a pixel; shift: units
 * added to every shape's position (0 for the design; a test's control passes another). */
static inline void usb_bake_n(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h, double shift,
                              unsigned n)
{
	const double s = h / 1080.0;
	const unsigned nn = n * n;
	for (unsigned k = 0; k < USB_NKINDS; k++) {
		const unsigned c = usb_px(k, h), ex = x0 + usb_x(k, h);
		for (unsigned y = 0; y < c; y++)
			for (unsigned x = 0; x < c; x++) {
				unsigned m = 0;
				for (unsigned j = 0; j < n; j++)
					for (unsigned i = 0; i < n; i++)
						m += (unsigned)usb_inside(k, (x + (2 * i + 1) / (2.0 * n)) / s - shift,
						                          (y + (2 * j + 1) / (2.0 * n)) / s - shift);
				uint8_t *p = rgba + ((size_t)(y0 + y) * pitch + ex + x) * 4;
				p[0] = p[1] = p[2] = 255;
				p[3] = (uint8_t)((255 * m + nn / 2) / nn);
			}
	}
}
static inline void usb_bake(uint8_t *rgba, unsigned pitch, unsigned x0, unsigned y0, unsigned h)
{
	usb_bake_n(rgba, pitch, x0, y0, h, 0, 4);
}

/* ---- the state's reading ---- */

/* A drive being read: seen, mounting or scanning. */
static inline bool usb_reading(enum usb_phase p)
{
	return p == USB_PHASE_SEEN || p == USB_PHASE_MOUNTING || p == USB_PHASE_SCANNING ||
	       ((usb_sign_ctl & USB_CTL_DONE_READS) && p == USB_PHASE_DONE);
}
static inline bool usb_any_reading(const struct usb_state *s)
{
	for (unsigned i = 0; i < USB_SLOTS; i++)
		if (usb_reading(s->drive[i].phase))
			return true;
	return false;
}

/* The result's line for a drive that ended (DONE or FAILED); false for any other phase. */
static inline bool usb_toast_text(const struct usb_drive *d, char *out, size_t n)
{
	char name[USB_NAME_MAX];
	snprintf(name, sizeof name, "%.*s", USB_NAME_MAX - 1, d->name);
	if (d->phase == USB_PHASE_DONE) {
		if (!d->titles && !(usb_sign_ctl & USB_CTL_PLURAL))
			snprintf(out, n, "No titles on %s", name);
		else if (d->titles == 1 && !(usb_sign_ctl & USB_CTL_PLURAL))
			snprintf(out, n, "1 title on %s", name);
		else
			snprintf(out, n, "%u titles on %s", d->titles, name);
		return true;
	}
	if (d->phase == USB_PHASE_FAILED) {
		char why[USB_REASON_MAX];
		snprintf(why, sizeof why, "%.*s", USB_REASON_MAX - 1, d->reason);
		if (why[0])
			snprintf(out, n, "Couldn't read %s: %s", name, why);
		else
			snprintf(out, n, "Couldn't read %s", name);
		return true;
	}
	return false;
}

/* What the launcher keeps between turns: the phase and change time last looked at a slot, a result held a slot (its
 * line and its change time), and whether the sign is up and since when. Zero is the start: nothing seen. */
struct usb_sign {
	enum usb_phase seen[USB_SLOTS];
	uint64_t seen_ns[USB_SLOTS];
	bool held[USB_SLOTS];
	char text[USB_SLOTS][USB_TOAST_MAX];
	uint64_t held_ns[USB_SLOTS];
	bool plain[USB_SLOTS];          /* the result held is a failure: no packages to wait for */
	unsigned titles[USB_SLOTS];     /* its titles, with DONE */
	uint64_t waited[USB_SLOTS], turn_ns;    /* its wait for the packages' count; the last turn's time */
	bool counted[USB_SLOTS];        /* USB_CTL_KNOWN_POSTS alone */
	bool started;                   /* the first turn done (its results were there before the launcher: no toast) */
	bool on;                        /* the sign is up (some drive being read) */
	uint64_t on_ns;                 /* since then: the pulse's start */
};

/* The packages on each drive as the installer counted them (launcher/pkg_list.h pkg_count, by slot). known: for the mount there now */
struct usb_packs {
	struct { bool known, more; unsigned n; } s[USB_SLOTS];
};

/* One turn at now (ns): s the drives' state, title_on a title in front (nothing shown, results held), toast_up a toast
 * up now (the next result waits for it), p the packages (NULL: no installer, nothing waited for). Returns true with *out
 * the line to post (toast_post) when a result is due, *slot its drive (-1: it failed) and *titles its titles. */
static inline bool usb_sign_turn_packs(struct usb_sign *u, const struct usb_state *s, const struct usb_packs *p, bool title_on,
                                       bool toast_up, uint64_t now, int *slot, unsigned *titles, char *out, size_t n)
{
	const uint64_t step = u->turn_ns && now > u->turn_ns ? now - u->turn_ns : 0;
	u->turn_ns = now;
	for (unsigned i = 0; i < USB_SLOTS; i++) {
		const struct usb_drive *d = &s->drive[i];
		const bool ended = d->phase == USB_PHASE_DONE || d->phase == USB_PHASE_FAILED;
		if (ended && (u->started || (usb_sign_ctl & USB_CTL_START_RESULT)) &&
		    (d->phase != u->seen[i] || d->change_ns != u->seen_ns[i]) &&
		    !(title_on && (usb_sign_ctl & USB_CTL_DROP_IN_TITLE))) {
			usb_toast_text(d, u->text[i], sizeof u->text[i]);     /* the latest replaces one not yet shown */
			u->held[i] = true;
			u->held_ns[i] = d->change_ns;
			u->plain[i] = d->phase == USB_PHASE_FAILED;
			u->titles[i] = d->titles;
			u->waited[i] = 0;
		}
		if (p && usb_sign_ctl & USB_CTL_KNOWN_POSTS) {
			if (p->s[i].known && !u->counted[i] && d->phase == USB_PHASE_DONE)
				u->held[i] = true, u->plain[i] = false, u->titles[i] = d->titles;
			u->counted[i] = p->s[i].known;
		}
		u->seen[i] = d->phase;
		u->seen_ns[i] = d->change_ns;
	}
	u->started = true;
	const bool on = usb_any_reading(s);
	if (on && !u->on)
		u->on_ns = now;
	u->on = on;
	if (title_on)
		return false;
	int k = -1;
	for (unsigned i = 0; i < USB_SLOTS; i++) {
		if (!u->held[i])
			continue;
		if (p && !u->plain[i] && s->drive[i].phase == USB_PHASE_DONE && !p->s[i].known && !(usb_sign_ctl & USB_CTL_NO_WAIT)) {
			u->waited[i] += step < USB_PACKS_STEP ? step : USB_PACKS_STEP;
			if (u->waited[i] < USB_PACKS_NS || usb_sign_ctl & USB_CTL_WAIT_EVER)
				continue;
		}
		if (k < 0 || u->held_ns[i] < u->held_ns[k])
			k = (int)i;
	}
	if (toast_up || k < 0)
		return false;
	*slot = u->plain[k] ? -1 : k;
	*titles = u->titles[k];
	snprintf(out, n, "%s", u->text[k]);
	if (!(usb_sign_ctl & USB_CTL_SHOW_TWICE))
		u->held[k] = false;
	return true;
}
static inline bool usb_sign_turn(struct usb_sign *u, const struct usb_state *s, bool title_on, bool toast_up,
                                 uint64_t now, char *out, size_t n)
{
	int slot;
	unsigned titles;
	return usb_sign_turn_packs(u, s, NULL, title_on, toast_up, now, &slot, &titles, out, n);
}

/* The dot's opacity, k / 2048, at now for a sign up since t0: a raised cosine from 2048 at t0 down to USB_DOT_LO
 * half a pulse later and back; reduced motion: 2048, steady. */
static inline unsigned usb_dot_a(uint64_t now, uint64_t t0, bool reduced)
{
	if (reduced)
		return 2048u;
	const double ph = (double)((now - t0) / 1000000ull % USB_PULSE_MS) / USB_PULSE_MS;
	const double c = 0.5 + 0.5 * cos(2.0 * M_PI * ph);
	return (unsigned)lround(USB_DOT_LO + (2048.0 - USB_DOT_LO) * c);
}

/* ---- the place in the pill and the drawing ---- */

/* The sign's boxes in the design grid, its left at x (the pill's content start), the pill at y (UI_STATUS_Y), the
 * pill d tall (pill.h PILL_STATUS's 48): both centred on the pill's middle. */
struct usb_place { int icon_x, icon_y, dot_x, dot_y; };
static inline struct usb_place usb_place(int x, int y, int d)
{
	const struct usb_place p = { x, y + (d - USB_ICON_PX) / 2, x + USB_ICON_PX + USB_DOT_GAP, y + (d - USB_DOT_D) / 2 };
	return p;
}

/* The sign at p (design px) on a screen h lines tall, ox the grid's left: the icon in icon, the dot in dot with its
 * alpha times dot_a / 2048, two quads into img from the atlas's row at (tx, ty) (library.h lib_usb_xy). */
static inline void usb_sign_draw(struct ui_list *img, int ox, unsigned h, const struct usb_place *p, unsigned tx,
                                 unsigned ty, const float icon[4], const float dot[4], unsigned dot_a)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int ic = (int)usb_px(USB_K_ICON, h), dc = (int)usb_px(USB_K_DOT, h);
	ui_image_quad(img, ox + S(p->icon_x), S(p->icon_y), ic, ic, tx + usb_x(USB_K_ICON, h), ty, icon);
	const float c[4] = { dot[0], dot[1], dot[2], dot[3] * (float)dot_a / 2048.0f };
	ui_image_quad(img, ox + S(p->dot_x), S(p->dot_y), dc, dc, tx + usb_x(USB_K_DOT, h), ty, c);
#undef S
}

#endif /* ARIEL_LAUNCHER_USB_SIGN_H */
