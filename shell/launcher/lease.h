/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: what a title's lease holds (sdk/PROPOSAL-home-menu-over-title.md,
 * point 1 A, step 2). The launcher's file has DRM_CLIENT_CAP_UNIVERSAL_PLANES and ATOMIC, so the
 * kernel adds no plane to a lease by itself and refuses a lease that names none (linux
 * drivers/gpu/drm/drm_lease.c validate_lease() and fill_object_idr(): the CRTC's primary and cursor
 * planes are added only for a lessor without universal planes; ATOMIC sets universal_planes too,
 * drm_ioctl.c DRM_CLIENT_CAP_ATOMIC). The lease names the CRTC, the connector, the CRTC's primary
 * plane and its cursor plane, the objects the lease held before the cap; the overlay plane is left
 * out and stays the launcher's (a lessee sees and controls only what it leases).
 *
 * Which planes are "the CRTC's": the uAPI has no crtc->primary / crtc->cursor, a plane's
 * possible_crtcs stands for them. amdgpu_dm.c initialize_plane() gives the primary plane of CRTC i
 * the mask 1 << i alone and the overlay 0xff; the cursor is made with 0 (amdgpu_dm_crtc.c
 * amdgpu_dm_crtc_init()) and drm_crtc.c __drm_crtc_init_with_planes() sets it to the CRTC's mask;
 * drm_mode_config.c drm_mode_config_validate() warns unless a CRTC's primary and cursor include the
 * CRTC. The rule: of each type (PRIMARY, CURSOR), the one plane whose possible_crtcs is exactly the
 * CRTC's bit; with none such, the one plane of that type that includes the bit; two or more:
 * refused, no guess. A missing cursor is allowed (crtc->cursor may be NULL), a missing primary is not.
 * Master read 2026-11-17.
 *
 *   lease_pick()         the lease's objects from the planes' (id, possible_crtcs, type); pure, run
 *                        on the CPU by shell/lease_test with the kernel's rules as a model
 *   lease_caps()         the two client caps on the launcher's file
 *   lease_read_planes()  the device's planes and the CRTC's index (libdrm; after lease_caps())
 */
#ifndef ARIEL_LAUNCHER_LEASE_H
#define ARIEL_LAUNCHER_LEASE_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#define LEASE_MAX_PLANES 64
#define LEASE_MAX_OBJS   4

struct lease_plane { uint32_t id, possible_crtcs; uint64_t type; };

/* the one plane of `type` that is the CRTC's (the rule above); 0 when there is none, *many set
 * when there are two or more */
static inline uint32_t lease_plane_of(const struct lease_plane *pl, unsigned n, uint32_t bit, uint64_t type, bool *many)
{
	uint32_t exact = 0, any = 0;
	unsigned nexact = 0, nany = 0;
	for (unsigned i = 0; i < n; i++) {
		if (pl[i].type != type || !(pl[i].possible_crtcs & bit))
			continue;
		nany++;
		any = pl[i].id;
		if (pl[i].possible_crtcs == bit) {
			nexact++;
			exact = pl[i].id;
		}
	}
	*many = nexact > 1 || (nexact == 0 && nany > 1);
	return *many ? 0 : nexact ? exact : any;
}

/* out: the CRTC, the connector, its primary plane, its cursor plane when it has one. The count
 * (3 or 4), or -1 with the reason in why. */
static inline int lease_pick(uint32_t crtc_id, unsigned crtc_index, uint32_t conn_id, const struct lease_plane *pl,
                             unsigned n, uint32_t out[LEASE_MAX_OBJS], char *why, size_t wn)
{
	if (crtc_index >= 32) {
		snprintf(why, wn, "CRTC %u has no index below 32", crtc_id);
		return -1;
	}
	const uint32_t bit = 1u << crtc_index;
	bool many_p, many_c;
	const uint32_t primary = lease_plane_of(pl, n, bit, DRM_PLANE_TYPE_PRIMARY, &many_p);
	const uint32_t cursor = lease_plane_of(pl, n, bit, DRM_PLANE_TYPE_CURSOR, &many_c);
	if (!primary || many_c) {
		snprintf(why, wn, "CRTC %u (index %u): %s", crtc_id, crtc_index,
		         many_p ? "two or more primary planes could be its own" :
		         !primary ? "no primary plane" : "two or more cursor planes could be its own");
		return -1;
	}
	int k = 0;
	out[k++] = crtc_id;
	out[k++] = conn_id;
	out[k++] = primary;
	if (cursor)
		out[k++] = cursor;
	return k;
}

/* DRM_CLIENT_CAP_UNIVERSAL_PLANES and ATOMIC on the launcher's file: 0, or -errno */
static inline int lease_caps(int fd)
{
	if (drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1))
		return -errno;
	return 0;
}

/* The device's planes (at most max) and *crtc_index of crtc_id. The count, or -1. */
static inline int lease_read_planes(int fd, uint32_t crtc_id, unsigned *crtc_index, struct lease_plane *pl, unsigned max)
{
	*crtc_index = ~0u;
	drmModeRes *res = drmModeGetResources(fd);
	for (int i = 0; res && i < res->count_crtcs; i++)
		if (res->crtcs[i] == crtc_id)
			*crtc_index = (unsigned)i;
	drmModeFreeResources(res);
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	if (!pr || *crtc_index == ~0u) {
		drmModeFreePlaneResources(pr);
		return -1;
	}
	unsigned n = 0;
	int rc = 0;
	for (uint32_t i = 0; i < pr->count_planes && !rc; i++) {
		drmModePlane *p = drmModeGetPlane(fd, pr->planes[i]);
		drmModeObjectProperties *props = p ? drmModeObjectGetProperties(fd, p->plane_id, DRM_MODE_OBJECT_PLANE) : NULL;
		bool typed = false;
		for (uint32_t j = 0; props && j < props->count_props && !typed; j++) {
			drmModePropertyRes *q = drmModeGetProperty(fd, props->props[j]);
			if (q && !strcmp(q->name, "type") && n < max) {
				pl[n++] = (struct lease_plane){ p->plane_id, p->possible_crtcs, props->prop_values[j] };
				typed = true;
			}
			drmModeFreeProperty(q);
		}
		if (!typed)                     /* no plane, no "type", or more planes than max */
			rc = -1;
		drmModeFreeObjectProperties(props);
		drmModeFreePlane(p);
	}
	drmModeFreePlaneResources(pr);
	return rc ? -1 : (int)n;
}

#endif
