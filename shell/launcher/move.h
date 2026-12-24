/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the eased move's timing (DESIGN.md "Focus": the ring slides between targets with
 * the move, 260 ms ease-out; the prototype's tokens, shell/design/home.html :root): --move 260ms
 * and --ease cubic-bezier(.2, .8, .2, 1), the curve of CSS Easing Level 1 ("cubic Bezier easing
 * functions": P0 (0, 0), P1, P2, P3 (1, 1); the output is y at the t where x = the input
 * progress). The CPU gives the state and the time: this factor, once a frame; where each corner
 * is at that factor is the GPU's (shell/ui_move.vert, launcher/ui.h ui_move_snap).
 * Header-only: the launcher and ui_layout_test.
 */
#ifndef ARIEL_LAUNCHER_MOVE_H
#define ARIEL_LAUNCHER_MOVE_H

#define MOVE_MS 260.0                   /* home.html --move */
#define MOVE_X1 0.2                     /* home.html --ease: cubic-bezier(.2, .8, .2, 1) */
#define MOVE_Y1 0.8
#define MOVE_X2 0.2
#define MOVE_Y2 1.0

static inline double move_bez(double p1, double p2, double t)
{
	const double u = 1.0 - t;
	return 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t;
}

/* The eased value at progress p in [0, 1]: x(t) = p solved by bisection (x is increasing, x1 and x2 in [0, 1]) to
 * 2^-40, then y(t). Clamped outside [0, 1]. */
static inline double move_ease(double p)
{
	if (p <= 0.0)
		return 0.0;
	if (p >= 1.0)
		return 1.0;
	double lo = 0.0, hi = 1.0;
	for (unsigned i = 0; i < 40; i++) {
		const double mid = 0.5 * (lo + hi);
		if (move_bez(MOVE_X1, MOVE_X2, mid) < p)
			lo = mid;
		else
			hi = mid;
	}
	return move_bez(MOVE_Y1, MOVE_Y2, 0.5 * (lo + hi));
}

/* The factor ms milliseconds into a move (1: at rest, from MOVE_MS on), as the GPU takes it. */
static inline float move_factor(double ms)
{
	return (float)move_ease(ms / MOVE_MS);
}

/* The change of screens (home.html .view: transition opacity 220ms var(--ease); .view.off: opacity 0, visibility
 * hidden, the visibility not transitioned): the view shown fades in from 0 over VIEW_MS on the same curve, the one
 * left is hidden at once (measure/view-1920.txt). Its opacity ms milliseconds in (1 from VIEW_MS on), as the GPU
 * takes it (shell/ui_move.vert: the alpha of the view's quads times it). */
#define VIEW_MS 220.0                   /* home.html .view */

static inline float view_factor(double ms)
{
	return (float)move_ease(ms / VIEW_MS);
}

/* The title page's opening (home.html #v-title .rise: transition transform 360ms var(--ease) 100ms; #v-title.off .rise:
 * translateY(16px)): the logo, the facts and the action row come up RISE_PX design pixels to their place over RISE_MS
 * after RISE_DELAY_MS, on the same curve, while the page fades in as a view (view_factor; measure/page-1920.txt). The
 * factor ms milliseconds after the page opened (0 until the delay ends, 1 from RISE_DELAY_MS + RISE_MS on), as the GPU
 * takes it (shell/ui_move.vert's e: each risen quad from RISE_PX lower to its place). */
#define RISE_MS       360.0             /* home.html #v-title .rise */
#define RISE_DELAY_MS 100.0
#define RISE_PX       16                /* home.html #v-title.off .rise */

static inline float rise_factor(double ms)
{
	return (float)move_ease((ms - RISE_DELAY_MS) / RISE_MS);
}

#endif /* ARIEL_LAUNCHER_MOVE_H */
