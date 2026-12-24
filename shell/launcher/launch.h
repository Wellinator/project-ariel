/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the launch screen's loading bar, what both its drawers share (DESIGN.md "Launch
 * screen"; the loading step): the track's size (launcher/home.h launch_scene draws it on the primary plane, under
 * the title's lease) and the moving segment's sweep (launcher/hud_live.h draws it on the overlay until the title's
 * first picture). Header-only, no other launcher header: hud_test includes it through hud_live.h.
 */
#ifndef ARIEL_LAUNCHER_LAUNCH_H
#define ARIEL_LAUNCHER_LAUNCH_H

#include <stdint.h>

#define LAUNCH_BAR_W     600            /* the page's logo box's width (home.h PAGE_LOGO_W) */
#define LAUNCH_BAR_H     4
#define LAUNCH_SEG_W     150            /* a quarter of the track */
#define LAUNCH_SWEEP_MS  1400           /* the segment from out of the track's left to out of its right */
#define LAUNCH_FADE_MS   200            /* the section to the launch screen, before the title starts */

/* The segment's span in the track at ms after its start: [x0, x1) px from the track's left, clipped (empty: x0 >=
 * x1). A linear sweep from fully left of the track to fully right of it, then again. */
static inline void launch_seg(unsigned track_w, unsigned seg_w, uint64_t ms, int *x0, int *x1)
{
	const uint64_t p = ms % LAUNCH_SWEEP_MS;
	const int left = (int)((long long)p * (long long)(track_w + seg_w) / LAUNCH_SWEEP_MS) - (int)seg_w;
	*x0 = left < 0 ? 0 : left;
	*x1 = left + (int)seg_w > (int)track_w ? (int)track_w : left + (int)seg_w;
}

#endif /* ARIEL_LAUNCHER_LAUNCH_H */
