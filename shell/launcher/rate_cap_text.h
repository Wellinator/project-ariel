/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the frame-rate cap's words and its two stepping rules, for the rows that show it (THE
 * UI TRACK'S FILE, sdk/PROPOSAL-frame-rate-cap.md "Amendment 1"): the Home menu over a running title
 * (launcher/home_menu.h, home_menu_draw.h) and the title page's Options (launcher/home.h). The value is the stored
 * one of launcher/title_options.h: 0 off (the default), 1 a picture at most every 2nd vblank, 2 every 3rd.
 *
 * The labels (option 5A; the author, 2026-12-19): "Off", then "<R> fps" for the mode's refresh / 2 and / 3, R the
 * nearest whole number, a half rounded up (60 Hz: 30 and 20; 59.94 Hz: 29.97 and 19.98, so 30 and 20; 120 Hz: 60
 * and 40; 75 Hz: 37.5 and 25, so 38 and 25). A whole number because the PS5's own words for a rate are whole
 * ("60 fps"); the exact rate is the refresh / (v + 1), which the label only names. A refresh not known (0, or not a
 * number: an image dump with no display) gives 60 Hz's labels, the board's monitor's mode (DP-1, 2560x1080 @ 60 Hz,
 * docs/BOARD-FACTS/machine-and-clock.md); over a running title the launcher always knows its mode's (ds.refresh_hz).
 *
 * The rules (the HUD rows' of launcher/home_menu.h): rcap_step moves one value and stops at Off and at the last;
 * rcap_next is Cross's, the next value, the last wrapping to Off.
 */
#ifndef ARIEL_LAUNCHER_RATE_CAP_TEXT_H
#define ARIEL_LAUNCHER_RATE_CAP_TEXT_H

#include <stddef.h>
#include <stdio.h>

#define RCAP_N          3u      /* the values: 0 off, 1, 2 (launcher/title_options.h TOPTS_RATE_MAX + 1) */
#define RCAP_LABEL      "Frame rate cap"
#define RCAP_HZ_DEFAULT 60.0    /* the labels' refresh when the mode's is not known */
/* The Options menu's foot while the item is focused (the author's words, 2026-12-19; the Home menu shows none) */
#define RCAP_NOTE       "A cap can slow a title that counts frames instead of time, or lower its resolution."

/* The rate value v (1 or 2) names at a refresh of hz: hz / (v + 1) to the nearest whole number, a half up. */
static inline unsigned rcap_fps(unsigned v, double hz)
{
	const double r = (hz > 0.0 && hz < 1.0e4 ? hz : RCAP_HZ_DEFAULT) / (double)(v + 1u);
	return (unsigned)(r + 0.5);
}

/* The value's words: "Off", "30 fps", "20 fps" (a value outside 0..2 reads as Off, as the stored file reads it). */
static inline void rcap_text(unsigned v, double hz, char *out, size_t n)
{
	if (v == 0 || v >= RCAP_N)
		snprintf(out, n, "Off");
	else
		snprintf(out, n, "%u fps", rcap_fps(v, hz));
}

/* Left / Right: one value down or up, stopping at Off and at the last. */
static inline unsigned rcap_step(unsigned v, int d)
{
	v = v < RCAP_N ? v : 0u;
	return d < 0 ? (v ? v - 1u : 0u) : d > 0 ? (v + 1u < RCAP_N ? v + 1u : v) : v;
}

/* Cross / Confirm: the next value, the last wrapping to Off. */
static inline unsigned rcap_next(unsigned v)
{
	return v + 1u < RCAP_N ? v + 1u : 0u;
}

#endif
