/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - A Settings row's value wider than its box, made readable by sliding it (DESIGN/screens.md
 * "Settings, System (About)"; the coordinator's design, 2026-12-19, for "Source code"'s full address; generic: any
 * row whose value does not fit). Pure: the offset from the time since the row took the focus. The launcher computes
 * it each frame (launcher.c slide_turn) into the state, which changes only while the value moves, so a still value
 * asks no new frame; home.h set_row_at draws the value from its box's left less the offset, kept to its box and faded
 * where text is hidden (ui.h ui_hclip). Checked by shell/about_test.
 *
 * The motion, ping-pong: at 0 for SLIDE_HOLD_START_MS; left at SLIDE_SPEED px/s (eased in and out over SLIDE_EASE_MS:
 * the speed rises and falls linearly, a trapezoid; a slide too short for both ramps is a triangle) until the value's
 * end meets the box's right edge; there for SLIDE_HOLD_END_MS; back at the same speed; then again from the start's
 * hold. The speed is in design px (1920 x 1080), scaled to the screen with everything else. Reduced motion: no slide.
 */
#ifndef ARIEL_LAUNCHER_SLIDE_H
#define ARIEL_LAUNCHER_SLIDE_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#define SLIDE_HOLD_START_MS     1000
#define SLIDE_HOLD_END_MS       1500
#define SLIDE_SPEED             60      /* design px / s */
#define SLIDE_EASE_MS           200
#define SLIDE_FADE              32      /* design px: the fade over the hidden side's last columns */

/* The tests' control (shell/about_test), 0 in the launcher */
enum {
	SLIDE_CTL_OVERSHOOT    = 1u << 0,       /* the slide goes 24 px past the value's end */
	SLIDE_CTL_BOX_ON_LABEL = 1u << 1,       /* the value's box starts at the label (home.h set_row_at) */
	SLIDE_CTL_ELLIPSIS     = 1u << 2,       /* the old cut: the value ends in "..." (home.h set_row_at) */
};
static unsigned slide_ctl;

/* One move's length in ms and its position at t ms (0 .. span px), at v px / ms eased over SLIDE_EASE_MS. */
static inline double slide_move_ms(double span, double v)
{
	const double ta = SLIDE_EASE_MS, a = v / ta;
	if (span >= v * ta)
		return span / v + ta;
	return 2.0 * sqrt(span / a);            /* a triangle: the peak speed below v */
}
static inline double slide_move_at(double t, double span, double v)
{
	const double a = v / SLIDE_EASE_MS, d = slide_move_ms(span, v);
	t = t < 0 ? 0 : t > d ? d : t;
	const double ta = SLIDE_EASE_MS < d / 2 ? SLIDE_EASE_MS : d / 2, vp = a * ta;
	if (t < ta)
		return 0.5 * a * t * t;
	if (t > d - ta)
		return span - 0.5 * a * (d - t) * (d - t);
	return 0.5 * a * ta * ta + vp * (t - ta);
}

/* The offset (screen px, 0 .. span) t_ns after the row took the focus, for a value span px wider than its box on a
 * screen h lines tall. */
static inline int slide_offset(uint64_t t_ns, int span, unsigned h, bool reduced)
{
	if (reduced || span <= 0)
		return 0;
	const double v = (double)SLIDE_SPEED * (double)h / 1080.0 / 1000.0;     /* px / ms */
	const double d = slide_move_ms(span, v);
	const double period = SLIDE_HOLD_START_MS + d + SLIDE_HOLD_END_MS + d;
	double t = fmod((double)t_ns / 1e6, period), p;
	const double over = (slide_ctl & SLIDE_CTL_OVERSHOOT) ? 24.0 : 0.0;
	if (t < SLIDE_HOLD_START_MS)
		p = 0;
	else if ((t -= SLIDE_HOLD_START_MS) < d)
		p = slide_move_at(t, span + over, v * (span + over) / span);
	else if ((t -= d) < SLIDE_HOLD_END_MS)
		p = span + over;
	else
		p = span + over - slide_move_at(t - SLIDE_HOLD_END_MS, span + over, v * (span + over) / span);
	return (int)lround(p);
}

#endif /* ARIEL_LAUNCHER_SLIDE_H */
