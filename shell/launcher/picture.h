/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's picture and the screen's mode (sdk/PROPOSAL-display-plane.md, "The launcher's own
 * picture"). The system keeps the connector's own mode; the launcher draws a picture whose design grid is 1080 lines
 * (layout.h ui_grid_h) at the mode's aspect, and the primary plane scales it to the mode (ariel_display_place). No
 * drawing here.
 *
 *   picture_for      the picture's size for a mode:
 *                      a mode whose grid is already 1080 lines (2560x1080, 1920x1200): the mode's own size, 1:1;
 *                      16:9 and wider: 1080 lines, the width at the mode's aspect (3840x2160, 2560x1440 and 1280x720:
 *                      1920x1080; 3440x1440: 2580x1080);
 *                      narrower: 1920 across, the height at the mode's aspect (2560x1600: 1920x1200).
 *                    The computed side is even, rounded down, so on a mode of an odd aspect the placed picture can leave
 *                    a few black pixels at an edge (1366x768: one column); it is never larger than the mode.
 *   picture_modeset  the first modeset; when the display refuses the scaled picture, the same picture unscaled in
 *                    the middle of the mode where it fits. Where it does not: LAUNCHER_SCREEN_UNUSABLE only when the
 *                    display says that the scaling was the cause (picture_check), else a failure; each said in the log.
 *   picture_box      a box of the picture where the plane shows it on the CRTC (the overlay's coordinates).
 *
 * What the plane takes, linux v6.18.62, drivers/gpu/drm/amd/display (the board's DCN 2.0.1):
 *   - 16x up, 4x down for ARGB8888 / XRGB8888 (dc/resource/dcn201/dcn201_resource.c plane_cap: max_upscale_factor 16000,
 *     max_downscale_factor 250; read in amdgpu_dm/amdgpu_dm_plane.c amdgpu_dm_plane_get_min_max_dc_plane_scaling);
 *     past them -ERANGE (drm_atomic_helper.c drm_atomic_helper_check_plane_state) or -EINVAL
 *     (amdgpu_dm_plane_fill_dc_scaling_info);
 *   - at least 24 x 12 px on the CRTC (amdgpu_dm_plane_helper_check_state, dc/dc.h MIN_VIEWPORT_SIZE 12);
 *   - a source at most 3840 px wide when it is scaled down across (dcn201_resource.c debug_defaults_drv
 *     max_downscale_src_width, dc/dpp/dcn201/dcn201_dpp.c dpp201_get_optimal_number_of_taps): PICTURE_MAX_W.
 * The pitch is the SDK's (256-byte aligned, sdk/src/display.c), whatever the width.
 */
#ifndef ARIEL_LAUNCHER_PICTURE_H
#define ARIEL_LAUNCHER_PICTURE_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <xf86drm.h>
#include <xf86drmMode.h>

#include <ariel/display.h>

#include "layout.h"
#include "../../system/libs/launcher_start.h"

#define PICTURE_MAX_W 3840u     /* above */
#define PICTURE_MAX_H 3412u     /* a 9:16 portrait at 1920 across; the backdrop's texture (backdrop.h back_tex_h, 4 h and
                                 * its margins) stays under the 16384 lines of a GFX10 image */
#define PICTURE_1TO1_W 8192u    /* a 1080-line mode drawn at its own size: --size's bound */

static inline void picture_for(unsigned mw, unsigned mh, unsigned *w, unsigned *h)
{
	*w = UI_GRID_W;
	*h = UI_GRID_H;
	if (!mw || !mh)
		return;
	if (ui_grid_h(mw, mh) == UI_GRID_H && mw <= PICTURE_1TO1_W && mh <= PICTURE_MAX_H) {
		*w = mw;
		*h = mh;
	} else if ((uint64_t)mw * UI_GRID_H >= (uint64_t)mh * UI_GRID_W) {
		const uint64_t v = ((uint64_t)mw * UI_GRID_H / mh) & ~(uint64_t)1;
		*w = v > PICTURE_MAX_W ? PICTURE_MAX_W : (unsigned)v;
	} else {
		const uint64_t v = ((uint64_t)mh * UI_GRID_W / mw) & ~(uint64_t)1;
		*h = v > PICTURE_MAX_H ? PICTURE_MAX_H : (unsigned)v;
	}
}

/* whether the plane scales the picture (else every pixel of it is one of the screen's) */
static inline bool picture_scaled(const struct ariel_display *ds)
{
	return ds->place.w != ds->width || ds->place.h != ds->height;
}

/* The box (x, y) w x h of the picture on the CRTC, its edges to the nearest pixel. */
static inline void picture_box(const struct ariel_display *ds, int *x, int *y, int *w, int *h)
{
	const struct ariel_place *p = &ds->place;
	const int64_t pw = ds->width, ph = ds->height;
	const int x0 = (int)(((int64_t)*x * p->w + pw / 2) / pw), x1 = (int)(((int64_t)(*x + *w) * p->w + pw / 2) / pw);
	const int y0 = (int)(((int64_t)*y * p->h + ph / 2) / ph), y1 = (int)(((int64_t)(*y + *h) * p->h + ph / 2) / ph);
	*x = p->x + x0;
	*y = p->y + y0;
	*w = x1 - x0;
	*h = y1 - y0;
}

/* The first modeset (sdk/src/display.c place_commit) asked without being done (DRM_MODE_ATOMIC_TEST_ONLY: linux
 * drivers/gpu/drm/drm_atomic_uapi.c drm_mode_atomic_ioctl calls drm_atomic_check_only and stops): scaled, the picture
 * where ds->place puts it; else the part of it that the mode holds, one pixel to one. The rest is the same, so the two
 * answers differ by the scaling alone. True: the display would take it. */
static inline bool picture_check(const struct ariel_display *ds, bool scaled)
{
	const struct ariel_place *p = &ds->place;
	const struct ariel_overlay *o = &ds->overlay;
	const uint32_t mw = ds->mode.hdisplay, mh = ds->mode.vdisplay;
	const uint32_t w = scaled || ds->width < mw ? ds->width : mw, h = scaled || ds->height < mh ? ds->height : mh;
	drmModeAtomicReq *q = drmModeAtomicAlloc();
	if (!q)
		return false;
	drmModeAtomicAddProperty(q, p->plane_id, p->fb_id, ds->fb[0].fb_id);
	drmModeAtomicAddProperty(q, p->plane_id, p->crtc_id, ds->crtc_id);
	drmModeAtomicAddProperty(q, p->plane_id, p->src_x, 0);
	drmModeAtomicAddProperty(q, p->plane_id, p->src_y, 0);
	drmModeAtomicAddProperty(q, p->plane_id, p->src_w, (uint64_t)w << 16);
	drmModeAtomicAddProperty(q, p->plane_id, p->src_h, (uint64_t)h << 16);
	drmModeAtomicAddProperty(q, p->plane_id, p->crtc_x, scaled ? (uint64_t)(int64_t)p->x : (mw - w) / 2u);
	drmModeAtomicAddProperty(q, p->plane_id, p->crtc_y, scaled ? (uint64_t)(int64_t)p->y : (mh - h) / 2u);
	drmModeAtomicAddProperty(q, p->plane_id, p->crtc_w, scaled ? p->w : w);
	drmModeAtomicAddProperty(q, p->plane_id, p->crtc_h, scaled ? p->h : h);
	if (p->in_fence_fd)
		drmModeAtomicAddProperty(q, p->plane_id, p->in_fence_fd, (uint64_t)(int64_t)p->fence_fd);
	drmModeAtomicAddProperty(q, ds->conn_id, p->conn_crtc_id, ds->crtc_id);
	drmModeAtomicAddProperty(q, ds->crtc_id, p->mode_id, p->mode_blob);
	drmModeAtomicAddProperty(q, ds->crtc_id, p->active, 1);
	if (o->on) {                            /* not shown before the first frame */
		drmModeAtomicAddProperty(q, o->plane_id, o->fb_id, 0);
		drmModeAtomicAddProperty(q, o->plane_id, o->crtc_id, 0);
	}
	const int r = drmModeAtomicCommit(ds->dev->fd, q, DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_ALLOW_MODESET, NULL);
	drmModeAtomicFree(q);
	return !r;
}

/* The launcher's first modeset, buffer 0. 0, 1 (a failure of the system) or LAUNCHER_SCREEN_UNUSABLE. The place chosen
 * here stays for every later commit (sdk/src/display.c place_commit writes ds->place each time). */
static inline int picture_modeset(struct ariel_display *ds)
{
	const unsigned mw = ds->mode.hdisplay, mh = ds->mode.vdisplay;
	if (!ariel_display_modeset(ds, 0))
		return 0;
	const int e = errno;
	/* what a check of the plane, or of the whole state, answers; any other error is not about the scaling */
	if (!picture_scaled(ds) || (e != EINVAL && e != ERANGE && e != ENOSPC))
		return 1;
	if (ds->width > mw || ds->height > mh) {
		/* A system that refuses every modeset, or fails after the check (no memory for the picture), is a broken one: to
		 * call that the screen's fault would keep it on trial for ever. */
		if (picture_check(ds, true) || !picture_check(ds, false)) {
			fprintf(stderr, "[error] the display refused the %ux%u picture in the mode %ux%u (%s), and not for its "
			        "scaling: a failure of the system\n", ds->width, ds->height, mw, mh, strerror(e));
			return 1;
		}
		fprintf(stderr, "[error] the display refused the %ux%u picture scaled to %ux%u (%s), and it does not fit the "
		        "mode %ux%u unscaled: a screen the launcher cannot use\n", ds->width, ds->height, ds->place.w, ds->place.h,
		        strerror(e), mw, mh);
		return LAUNCHER_SCREEN_UNUSABLE;
	}
	fprintf(stderr, "[warn] the display refused the %ux%u picture scaled to %ux%u (%s): shown unscaled in the middle of "
	        "the mode %ux%u, black around it\n", ds->width, ds->height, ds->place.w, ds->place.h, strerror(e), mw, mh);
	ds->place.w = ds->width;
	ds->place.h = ds->height;
	ds->place.x = (int32_t)((mw - ds->width) / 2u);
	ds->place.y = (int32_t)((mh - ds->height) / 2u);
	return ariel_display_modeset(ds, 0) ? 1 : 0;
}

#endif
