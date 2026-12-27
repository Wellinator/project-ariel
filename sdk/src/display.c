// SPDX-License-Identifier: MIT
/* Project Ariel SDK - display. See ariel/display.h for the model and the sources. */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <linux/netlink.h>
#include <xf86drm.h>
#include <drm_fourcc.h>

#include "ariel/display.h"

#define ALIGN_UP(x, a) (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

int ariel_display_open(struct ariel_display *ds, struct ariel_device *d)
{
	memset(ds, 0, sizeof *ds);
	ds->dev = d;
	ds->shown = ds->queued = -1;
	ds->hotplug_fd = -1;

	uint64_t cap = 0;
	ds->monotonic = !drmGetCap(d->fd, DRM_CAP_TIMESTAMP_MONOTONIC, &cap) && cap;

	drmModeRes *res = drmModeGetResources(d->fd);
	if (!res) {
		fprintf(stderr, "[error] drmModeGetResources: %s (render node? use the card node)\n",
			strerror(errno));
		return -1;
	}
	int ret = -1;
	for (int i = 0; i < res->count_connectors && ret; i++) {
		drmModeConnector *c = drmModeGetConnector(d->fd, res->connectors[i]);
		if (!c)
			continue;
		if (c->connection != DRM_MODE_CONNECTED || !c->count_modes) {
			drmModeFreeConnector(c);
			continue;
		}
		int mi = 0;
		for (int m = 0; m < c->count_modes; m++)
			if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { mi = m; break; }
		uint32_t crtc = 0;
		if (c->encoder_id) {
			drmModeEncoder *e = drmModeGetEncoder(d->fd, c->encoder_id);
			if (e) { crtc = e->crtc_id; drmModeFreeEncoder(e); }
		}
		for (int j = 0; j < c->count_encoders && !crtc; j++) {
			drmModeEncoder *e = drmModeGetEncoder(d->fd, c->encoders[j]);
			if (!e)
				continue;
			for (int x = 0; x < res->count_crtcs; x++)
				if (e->possible_crtcs & (1u << x)) { crtc = res->crtcs[x]; break; }
			drmModeFreeEncoder(e);
		}
		if (crtc) {
			ds->conn_id = c->connector_id;
			ds->crtc_id = crtc;
			ds->mode = c->modes[mi];
			ret = 0;
		}
		drmModeFreeConnector(c);
	}
	drmModeFreeResources(res);
	if (ret) {
		fprintf(stderr, "[error] no connected connector with an available CRTC\n");
		return -1;
	}
	ds->width = ds->mode.hdisplay;
	ds->height = ds->mode.vdisplay;
	/* Exact refresh = pixel clock / (htotal * vtotal); mode.clock is in kHz
	 * (linux drivers/gpu/drm/drm_modes.c, drm_mode_vrefresh()). */
	if (ds->mode.htotal && ds->mode.vtotal)
		ds->refresh_hz = ds->mode.clock * 1000.0 / ((double)ds->mode.htotal * ds->mode.vtotal);
	printf("[kms] connector=%u crtc=%u mode=%s %ux%u@%u (exact %.3f Hz, frame %.3f ms) "
	       "timestamps=%s\n", ds->conn_id, ds->crtc_id, ds->mode.name, ds->width, ds->height,
	       ds->mode.vrefresh, ds->refresh_hz, ds->refresh_hz ? 1000.0 / ds->refresh_hz : 0.0,
	       ds->monotonic ? "CLOCK_MONOTONIC" : "CLOCK_REALTIME(!)");
	return 0;
}

/* ---- the placed display (sdk/PROPOSAL-display-plane.md) ---- */

/* the id of the object's property `name`, 0 if it has none */
static uint32_t prop_id(int fd, uint32_t obj, uint32_t type, const char *name)
{
	drmModeObjectProperties *props = drmModeObjectGetProperties(fd, obj, type);
	uint32_t id = 0;
	for (uint32_t i = 0; props && i < props->count_props && !id; i++) {
		drmModePropertyRes *p = drmModeGetProperty(fd, props->props[i]);
		if (p && !strcmp(p->name, name))
			id = p->prop_id;
		drmModeFreeProperty(p);
	}
	drmModeFreeObjectProperties(props);
	return id;
}

/* the first plane of `type` (DRM_PLANE_TYPE_*) that can show on CRTC `crtc_id`, 0 if none
 * (needs DRM_CLIENT_CAP_UNIVERSAL_PLANES) */
static uint32_t find_plane(int fd, uint32_t crtc_id, uint64_t type)
{
	unsigned ci = ~0u;
	drmModeRes *res = drmModeGetResources(fd);
	for (int i = 0; res && i < res->count_crtcs; i++)
		if (res->crtcs[i] == crtc_id)
			ci = (unsigned)i;
	drmModeFreeResources(res);
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	uint32_t plane = 0;
	for (uint32_t i = 0; pr && ci < 32 && i < pr->count_planes && !plane; i++) {
		drmModePlane *pl = drmModeGetPlane(fd, pr->planes[i]);
		if (pl && (pl->possible_crtcs & (1u << ci))) {
			drmModeObjectProperties *props = drmModeObjectGetProperties(fd, pl->plane_id, DRM_MODE_OBJECT_PLANE);
			for (uint32_t j = 0; props && j < props->count_props; j++) {
				drmModePropertyRes *q = drmModeGetProperty(fd, props->props[j]);
				if (q && !strcmp(q->name, "type") && props->prop_values[j] == type)
					plane = pl->plane_id;
				drmModeFreeProperty(q);
			}
			drmModeFreeObjectProperties(props);
		}
		drmModeFreePlane(pl);
	}
	drmModeFreePlaneResources(pr);
	return plane;
}

/* the largest fit of w x h in mw x mh with the aspect kept, centered (whole pixels) */
static void place_fit(unsigned w, unsigned h, unsigned mw, unsigned mh, struct ariel_place *p)
{
	uint64_t fw = (uint64_t)w * mh / h, fh = mh;
	if (fw > mw) {
		fw = mw;
		fh = (uint64_t)h * mw / w;
	}
	p->w = (uint32_t)fw;
	p->h = (uint32_t)fh;
	p->x = (int32_t)((mw - fw) / 2u);
	p->y = (int32_t)((mh - fh) / 2u);
}

/* Explicit fencing for the title's commits (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A).
 * The title's display buffers are VM_ALWAYS_VALID BOs: they share the VM root's reservation object
 * (amdgpu_gem.c amdgpu_gem_create_ioctl(): resv = vm->root.bo->tbo.base.resv), and every CS adds its
 * gang leader's fence to every locked object as DMA_RESV_USAGE_WRITE (amdgpu_cs.c amdgpu_cs_submit():
 * "The gang leader as remembered as writer"), so every job of the title is a writer of every display
 * buffer. With no IN_FENCE_FD on the plane, drm_gem_plane_helper_prepare_fb()
 * (drm_gem_atomic_helper.c, called by amdgpu_dm_plane_helper_prepare_fb()) takes all of them at
 * ioctl time (usage = fence ? DMA_RESV_USAGE_KERNEL : DMA_RESV_USAGE_WRITE), and commit_tail waits
 * for them with no timeout (drm_atomic_helper.c drm_atomic_helper_wait_for_fences(), from
 * commit_tail()): a title job gated on this flip would hold the flip forever. With a fence set via
 * IN_FENCE_FD only the KERNEL fences (moves, clears) are added to it; the helper's comment: "This
 * way explicit fencing can be used to overrule implicit fencing". A signalled fence is the right
 * one: Ariel commits a title's buffer only after the title's flip cut was reached on the GPU (the
 * flip worker's turn), so the work before the flip is done and the title's later jobs are no
 * reason to wait (the PS5's order: a flip waits only for its vblank).
 * One fd serves every commit: the IN_FENCE_FD property takes its own reference per commit
 * (drm_atomic_uapi.c drm_atomic_plane_set_property(): state->fence = sync_file_get_fence(val);
 * sync_file.c sync_file_get_fence() takes a reference to the sync_file's fence and drops the
 * file's), a new plane state starts without one (drm_atomic_state_helper.c
 * __drm_atomic_helper_plane_duplicate_state(): state->fence = NULL) and puts it when destroyed.
 * The fence comes from a syncobj made signalled (DRM_SYNCOBJ_CREATE_SIGNALED, libdrm drm.h)
 * exported as a sync_file (drmSyncobjExportSyncFile(), libdrm xf86drm.h). Linux v6.18. */
static void place_fence(int fd, struct ariel_place *n)
{
	const char *why = NULL;
	n->fence_syncobj = 0;
	n->fence_fd = -1;
	n->in_fence_fd = prop_id(fd, n->plane_id, DRM_MODE_OBJECT_PLANE, "IN_FENCE_FD");
	if (!n->in_fence_fd) {
		why = "the plane has no IN_FENCE_FD property";
	} else if (drmSyncobjCreate(fd, DRM_SYNCOBJ_CREATE_SIGNALED, &n->fence_syncobj) || !n->fence_syncobj) {
		why = "drmSyncobjCreate (signalled) refused";
		n->fence_syncobj = 0;
	} else if (drmSyncobjExportSyncFile(fd, n->fence_syncobj, &n->fence_fd) || n->fence_fd < 0) {
		why = "drmSyncobjExportSyncFile refused";
		drmSyncobjDestroy(fd, n->fence_syncobj);
		n->fence_syncobj = 0;
		n->fence_fd = -1;
	}
	if (why) {
		n->in_fence_fd = 0;
		printf("[kms] placed: %s; the commits go without IN_FENCE_FD (implicit fences: the title's later "
		       "GPU work can hold a commit)\n", why);
	}
}

static void place_fence_free(int fd, struct ariel_place *p)
{
	if (!p->fence_syncobj)
		return;
	if (p->fence_fd >= 0)
		close(p->fence_fd);
	drmSyncobjDestroy(fd, p->fence_syncobj);
	p->fence_syncobj = 0;
	p->fence_fd = -1;
	p->in_fence_fd = 0;
}

int ariel_display_place(struct ariel_display *ds, unsigned w, unsigned h)
{
	int fd = ds->dev->fd;
	struct ariel_place *p = &ds->place;
	if (!w || !h || ds->nfb || ds->shown >= 0) {
		fprintf(stderr, "[error] display place: a size of 0, or called after the buffers or the modeset\n");
		return -1;
	}
	if (drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1) || drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1)) {
		fprintf(stderr, "[error] display place: DRM_CLIENT_CAP_ATOMIC refused: %s\n", strerror(errno));
		return -1;
	}
	uint32_t plane = find_plane(fd, ds->crtc_id, DRM_PLANE_TYPE_PRIMARY);
	if (!plane) {
		fprintf(stderr, "[error] display place: no primary plane for CRTC %u\n", ds->crtc_id);
		return -1;
	}
	struct ariel_place n = { .on = true, .plane_id = plane };
	const uint32_t PL = DRM_MODE_OBJECT_PLANE;
	n.fb_id = prop_id(fd, plane, PL, "FB_ID");
	n.crtc_id = prop_id(fd, plane, PL, "CRTC_ID");
	n.src_x = prop_id(fd, plane, PL, "SRC_X");
	n.src_y = prop_id(fd, plane, PL, "SRC_Y");
	n.src_w = prop_id(fd, plane, PL, "SRC_W");
	n.src_h = prop_id(fd, plane, PL, "SRC_H");
	n.crtc_x = prop_id(fd, plane, PL, "CRTC_X");
	n.crtc_y = prop_id(fd, plane, PL, "CRTC_Y");
	n.crtc_w = prop_id(fd, plane, PL, "CRTC_W");
	n.crtc_h = prop_id(fd, plane, PL, "CRTC_H");
	n.mode_id = prop_id(fd, ds->crtc_id, DRM_MODE_OBJECT_CRTC, "MODE_ID");
	n.active = prop_id(fd, ds->crtc_id, DRM_MODE_OBJECT_CRTC, "ACTIVE");
	n.conn_crtc_id = prop_id(fd, ds->conn_id, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID");
	if (!n.fb_id || !n.crtc_id || !n.src_x || !n.src_y || !n.src_w || !n.src_h || !n.crtc_x || !n.crtc_y ||
	    !n.crtc_w || !n.crtc_h || !n.mode_id || !n.active || !n.conn_crtc_id) {
		fprintf(stderr, "[error] display place: a plane, CRTC or connector property is missing\n");
		return -1;
	}
	if (drmModeCreatePropertyBlob(fd, &ds->mode, sizeof ds->mode, &n.mode_blob)) {
		fprintf(stderr, "[error] display place: the mode blob: %s\n", strerror(errno));
		return -1;
	}
	place_fit(w, h, ds->mode.hdisplay, ds->mode.vdisplay, &n);
	place_fence_free(fd, p);        /* a second place before the buffers: the first one's fence */
	place_fence(fd, &n);
	*p = n;
	ds->width = w;
	ds->height = h;
	printf("[kms] placed: %ux%u buffers on plane %u at (%d, %d) %ux%u in the mode %ux%u (atomic)\n", w, h, plane,
	       p->x, p->y, p->w, p->h, ds->mode.hdisplay, ds->mode.vdisplay);
	return 0;
}

/* the overlay plane's state in a commit, when the overlay is made (sdk/PROPOSAL-overlay-plane.md):
 * the front buffer at (x, y), 1:1, or the plane off (FB_ID 0 and CRTC_ID 0 together, [U-MODE]) */
static void overlay_props(const struct ariel_display *ds, drmModeAtomicReq *req)
{
	const struct ariel_overlay *o = &ds->overlay;
	if (!o->on)
		return;
	uint32_t pl = o->plane_id;
	if (!o->visible) {
		drmModeAtomicAddProperty(req, pl, o->fb_id, 0);
		drmModeAtomicAddProperty(req, pl, o->crtc_id, 0);
		return;
	}
	drmModeAtomicAddProperty(req, pl, o->fb_id, o->buf[o->front].fb_id);
	drmModeAtomicAddProperty(req, pl, o->crtc_id, ds->crtc_id);
	drmModeAtomicAddProperty(req, pl, o->src_x, 0);
	drmModeAtomicAddProperty(req, pl, o->src_y, 0);
	drmModeAtomicAddProperty(req, pl, o->src_w, (uint64_t)o->w << 16);
	drmModeAtomicAddProperty(req, pl, o->src_h, (uint64_t)o->h << 16);
	drmModeAtomicAddProperty(req, pl, o->crtc_x, (uint64_t)(int64_t)o->x);
	drmModeAtomicAddProperty(req, pl, o->crtc_y, (uint64_t)(int64_t)o->y);
	drmModeAtomicAddProperty(req, pl, o->crtc_w, o->w);
	drmModeAtomicAddProperty(req, pl, o->crtc_h, o->h);
}

/* one atomic commit showing `buffer` placed; with the modeset, the connector, mode and ACTIVE too */
static int place_commit(struct ariel_display *ds, unsigned buffer, uint32_t flags, void *user)
{
	const struct ariel_place *p = &ds->place;
	drmModeAtomicReq *req = drmModeAtomicAlloc();
	if (!req)
		return -ENOMEM;
	uint32_t pl = p->plane_id;
	drmModeAtomicAddProperty(req, pl, p->fb_id, ds->fb[buffer].fb_id);
	drmModeAtomicAddProperty(req, pl, p->crtc_id, ds->crtc_id);
	drmModeAtomicAddProperty(req, pl, p->src_x, 0);
	drmModeAtomicAddProperty(req, pl, p->src_y, 0);
	drmModeAtomicAddProperty(req, pl, p->src_w, (uint64_t)ds->width << 16);
	drmModeAtomicAddProperty(req, pl, p->src_h, (uint64_t)ds->height << 16);
	drmModeAtomicAddProperty(req, pl, p->crtc_x, (uint64_t)(int64_t)p->x);
	drmModeAtomicAddProperty(req, pl, p->crtc_y, (uint64_t)(int64_t)p->y);
	drmModeAtomicAddProperty(req, pl, p->crtc_w, p->w);
	drmModeAtomicAddProperty(req, pl, p->crtc_h, p->h);
	/* the signalled fence on every commit of a title's buffer: explicit fencing overrules the
	 * title's implicit WRITE fences, the kernel's own (moves, clears) still hold it (place_fence()) */
	if (p->in_fence_fd)
		drmModeAtomicAddProperty(req, pl, p->in_fence_fd, (uint64_t)(int64_t)p->fence_fd);
	if (flags & DRM_MODE_ATOMIC_ALLOW_MODESET) {
		drmModeAtomicAddProperty(req, ds->conn_id, p->conn_crtc_id, ds->crtc_id);
		drmModeAtomicAddProperty(req, ds->crtc_id, p->mode_id, p->mode_blob);
		drmModeAtomicAddProperty(req, ds->crtc_id, p->active, 1);
	}
	overlay_props(ds, req);
	int r = drmModeAtomicCommit(ds->dev->fd, req, flags, user);
	int e = errno;
	drmModeAtomicFree(req);
	errno = e;
	return r;
}

static int own_bo_create(struct ariel_device *d, uint64_t size, struct ariel_scanout *s)
{
	/* VRAM + CPU_ACCESS_REQUIRED as in Phase 0 (the CPU spot-checks the contents).
	 * Not VM_ALWAYS_VALID: these BOs go in a BO list, the usual scanout path. */
	struct amdgpu_bo_alloc_request req = {
		.alloc_size = size,
		.phys_alignment = 4096,
		.preferred_heap = AMDGPU_GEM_DOMAIN_VRAM,
		.flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED,
	};
	int r = amdgpu_bo_alloc(d->dev, &req, &s->bo);
	if (r)
		return r;
	r = amdgpu_va_range_alloc(d->dev, amdgpu_gpu_va_range_general, size, ARIEL_SCANOUT_HEAP_ALIGN,
				  0, &s->mem.va, &s->va_handle, 0);
	if (r)
		goto err_bo;
	r = amdgpu_bo_va_op(s->bo, 0, size, s->mem.va, 0, AMDGPU_VA_OP_MAP);
	if (r)
		goto err_va;
	r = amdgpu_bo_cpu_map(s->bo, &s->mem.cpu);
	if (r)
		goto err_map;
	s->own_bo = true;
	s->mem.size = size;
	s->mem.offset = 0;
	return 0;
err_map:
	amdgpu_bo_va_op(s->bo, 0, size, s->mem.va, 0, AMDGPU_VA_OP_UNMAP);
err_va:
	amdgpu_va_range_free(s->va_handle);
err_bo:
	amdgpu_bo_free(s->bo);
	s->bo = NULL;
	return r;
}

static void own_bo_destroy(struct ariel_scanout *s)
{
	if (!s->own_bo || !s->bo)
		return;
	amdgpu_bo_cpu_unmap(s->bo);
	amdgpu_bo_va_op(s->bo, 0, s->mem.size, s->mem.va, 0, AMDGPU_VA_OP_UNMAP);
	amdgpu_va_range_free(s->va_handle);
	amdgpu_bo_free(s->bo);
	s->bo = NULL;
}

int ariel_display_buffers(struct ariel_display *ds, unsigned n, struct ariel_heap *heap)
{
	if (n < 2 || n > ARIEL_DISPLAY_MAX_FB) {
		fprintf(stderr, "[error] display: 2..%d buffers\n", ARIEL_DISPLAY_MAX_FB);
		return -1;
	}
	if (heap && heap->kind != ARIEL_HEAP_VRAM) {
		fprintf(stderr, "[error] display: scanout heap must be VRAM\n");
		return -1;
	}
	uint32_t pitch = (uint32_t)ALIGN_UP((uint64_t)ds->width * 4, ARIEL_SCANOUT_PITCH_ALIGN);
	uint64_t size = ALIGN_UP((uint64_t)pitch * ds->height, 4096);

	for (unsigned i = 0; i < n; i++) {
		struct ariel_scanout *s = &ds->fb[i];
		memset(s, 0, sizeof *s);
		s->pitch = pitch;
		if (heap) {
			if (!ariel_heap_alloc(heap, size, ARIEL_SCANOUT_HEAP_ALIGN, &s->mem)) {
				fprintf(stderr, "[error] display: heap '%s' too small for %u x %" PRIu64 " bytes\n",
					heap->name, n, size);
				return -1;
			}
			s->bo = heap->bo;
		} else {
			int r = own_bo_create(ds->dev, size, s);
			if (r) {
				fprintf(stderr, "[error] display: scanout BO %u: %d\n", i, r);
				return -1;
			}
		}
		ds->nfb = i + 1;

		uint32_t gem = 0;
		int r = amdgpu_bo_export(s->bo, amdgpu_bo_handle_type_kms, &gem);
		if (r) {
			fprintf(stderr, "[error] amdgpu_bo_export(kms): %d\n", r);
			return -1;
		}
		/* offsets[0] = position inside the BO; must be a multiple of 256 [K-DISP],
		 * added to the BO address for scanout [K-DMPL]. */
		uint32_t handles[4] = { gem }, pitches[4] = { pitch };
		uint32_t offsets[4] = { (uint32_t)s->mem.offset };
		uint64_t mods[4] = { DRM_FORMAT_MOD_LINEAR };
		if (s->mem.offset > UINT32_MAX) {
			fprintf(stderr, "[error] display: buffer offset beyond 4 GiB in the heap\n");
			return -1;
		}
		r = drmModeAddFB2WithModifiers(ds->dev->fd, ds->width, ds->height, DRM_FORMAT_XRGB8888,
					       handles, pitches, offsets, mods, &s->fb_id,
					       DRM_MODE_FB_MODIFIERS);
		if (r) {
			fprintf(stderr, "[error] drmModeAddFB2 (buffer %u, offset %" PRIu64 "): %s\n",
				i, s->mem.offset, strerror(errno));
			return -1;
		}
		printf("[kms] buffer %u: fb=%u %s offset=%" PRIu64 " VA=0x%" PRIx64 " pitch=%u size=%" PRIu64 "\n",
		       i, s->fb_id, heap ? "heap" : "own-bo", s->mem.offset, s->mem.va, pitch, size);
	}
	return 0;
}

int ariel_display_bo_list(struct ariel_display *ds, amdgpu_bo_handle *extra, unsigned nextra,
			  amdgpu_bo_list_handle *out)
{
	amdgpu_bo_handle bos[ARIEL_DISPLAY_MAX_FB + 8];
	unsigned n = 0;
	for (unsigned i = 0; i < ds->nfb; i++) {
		bool dup = false;
		for (unsigned j = 0; j < n; j++)
			dup |= bos[j] == ds->fb[i].bo;
		if (!dup)
			bos[n++] = ds->fb[i].bo;
	}
	if (nextra > 8)
		return -1;
	for (unsigned i = 0; i < nextra; i++)
		bos[n++] = extra[i];
	int r = amdgpu_bo_list_create(ds->dev->dev, n, bos, NULL, out);
	if (r)
		fprintf(stderr, "[error] amdgpu_bo_list_create: %d\n", r);
	return r;
}

int ariel_display_modeset(struct ariel_display *ds, unsigned buffer)
{
	if (buffer >= ds->nfb)
		return -1;
	if (!ds->saved)
		ds->saved = drmModeGetCrtc(ds->dev->fd, ds->crtc_id);
	if (ds->place.on ? place_commit(ds, buffer, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL)
			 : drmModeSetCrtc(ds->dev->fd, ds->crtc_id, ds->fb[buffer].fb_id, 0, 0, &ds->conn_id, 1, &ds->mode)) {
		int e = errno;
		fprintf(stderr, "[error] %s: %s\n", ds->place.on ? "the atomic modeset" : "drmModeSetCrtc", strerror(e));
		if (e == EACCES || e == EPERM)
			fprintf(stderr, "        another process is DRM master. Stop the graphical session: "
					"sudo systemctl isolate multi-user.target\n");
		errno = e;              /* the kernel's, as ariel_display_flip() leaves it */
		return -1;
	}
	ds->shown = (int)buffer;
	printf("[kms] modeset OK: buffer %u (fb %u) on crtc %u\n", buffer, ds->fb[buffer].fb_id, ds->crtc_id);
	return 0;
}

static void flip_handler(int fd, unsigned sequence, unsigned tv_sec, unsigned tv_usec,
			 unsigned crtc_id, void *data)
{
	(void)fd;
	(void)crtc_id;
	struct ariel_display *ds = data;
	if (ds->queued < 0) {
		fprintf(stderr, "[warn] flip event with no flip queued (seq %u)\n", sequence);
		return;
	}
	struct ariel_flip_event ev = {
		.buffer = (unsigned)ds->queued,
		.user = ds->queued_user,
		.sequence = sequence,
		.vblank_ns = (uint64_t)tv_sec * 1000000000ull + (uint64_t)tv_usec * 1000ull,
		.received_ns = ariel_now_ns(),
	};
	ds->shown = ds->queued;      /* the old front buffer is free from now on */
	ds->queued = -1;
	ds->flips_completed++;
	if (ds->on_flip)
		ds->on_flip(ds->on_flip_arg, &ev);
}

int ariel_display_dispatch(struct ariel_display *ds, int timeout_ms)
{
	struct pollfd p = { .fd = ds->dev->fd, .events = POLLIN };
	int r;
	do {
		r = poll(&p, 1, timeout_ms);
	} while (r < 0 && errno == EINTR);
	if (r < 0) {
		fprintf(stderr, "[error] poll(drm fd): %s\n", strerror(errno));
		return -1;
	}
	if (r == 0)
		return 1;
	/* drmHandleEvent reads into a stack buffer: no allocation [L-DRM]. */
	drmEventContext ev = {
		.version = 3,              /* page_flip_handler2 needs >= 3 [L-DRM] */
		.page_flip_handler2 = flip_handler,
	};
	if (drmHandleEvent(ds->dev->fd, &ev)) {
		fprintf(stderr, "[error] drmHandleEvent failed\n");
		return -1;
	}
	return 0;
}

/* Handles events until no flip is pending. */
static int wait_queued(struct ariel_display *ds, int timeout_ms)
{
	uint64_t t0 = ariel_now_ns();
	while (ds->queued >= 0) {
		int left = timeout_ms - (int)((ariel_now_ns() - t0) / 1000000);
		if (left <= 0) {
			fprintf(stderr, "[ERROR] flip to buffer %d not completed after %d ms\n",
				ds->queued, timeout_ms);
			return -1;
		}
		if (ariel_display_dispatch(ds, left) < 0)
			return -1;
	}
	return 0;
}

int ariel_display_acquire(struct ariel_display *ds, int timeout_ms)
{
	for (;;) {
		for (unsigned i = 0; i < ds->nfb; i++)
			if ((int)i != ds->shown && (int)i != ds->queued)
				return (int)i;
		/* every buffer is on screen or queued (double buffering with a flip pending) */
		if (ds->queued < 0)
			return -1;
		if (wait_queued(ds, timeout_ms))
			return -1;
	}
}

int ariel_display_flip(struct ariel_display *ds, unsigned buffer, uint64_t user, int timeout_ms)
{
	if (buffer >= ds->nfb || (int)buffer == ds->shown || (int)buffer == ds->queued)
		return -1;
	/* timeout_ms bounds the whole call: the wait for the previous flip and the EBUSY retries
	 * (sdk/PROPOSAL-display-flip-bound.md A). */
	uint64_t t0 = ariel_now_ns();
	/* One pending flip per CRTC; the ioctl returns EBUSY otherwise [U-MODE]. */
	if (wait_queued(ds, timeout_ms))
		return -1;
	/* The first commit on a placed display (nothing shown yet, or the system's return reset
	 * `shown`) is a flip like the others (sdk/PROPOSAL-display-hotplug.md, amendment 1, M-A): the
	 * mode stays the system's, the commit changes only the plane (its framebuffer, size and
	 * position), NONBLOCK | PAGE_FLIP_EVENT, its event taken by ariel_display_dispatch(). A CRTC
	 * needs a modeset only when its mode, active state or connectors change
	 * (drm_atomic_helper_check_modeset() sets mode_changed only on a mode or enable change,
	 * include/drm/drm_atomic.h drm_atomic_crtc_needs_modeset()); drm_atomic_check_only() refuses a
	 * commit that needs one without DRM_MODE_ATOMIC_ALLOW_MODESET with -EINVAL. On that EINVAL the
	 * same commit is sent once with ALLOW_MODESET (place_commit() then adds the connector's
	 * CRTC_ID, MODE_ID and ACTIVE), still nonblocking. The CRTC to restore at close is read before
	 * that first commit, as ariel_display_modeset() does. The unplaced path is unchanged. */
	const bool first = ds->place.on && ds->shown < 0;
	uint32_t modeset = 0;
	uint64_t c0 = 0, c1 = 0;
	if (first && !ds->saved)
		ds->saved = drmModeGetCrtc(ds->dev->fd, ds->crtc_id);
	unsigned ebusy = 0;
	for (;;) {
		c0 = ariel_now_ns();
		if (ds->place.on ?!place_commit(ds, buffer, DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT | modeset,
						 ds)
				 : !drmModePageFlip(ds->dev->fd, ds->crtc_id, ds->fb[buffer].fb_id, DRM_MODE_PAGE_FLIP_EVENT,
						    ds)) {
			c1 = ariel_now_ns();
			break;
		}
		if (first && !modeset && errno == EINVAL) {
			printf("[kms] the first commit: the plane-only commit refused with EINVAL (a modeset needed, or "
			       "another property of the commit); the same commit sent once with ALLOW_MODESET\n");
			modeset = DRM_MODE_ATOMIC_ALLOW_MODESET;
			continue;
		}
		if (errno != EBUSY) {
			int e = errno;
			fprintf(stderr, "[error] %s: %s\n", ds->place.on ? "the atomic flip" : "drmModePageFlip",
				strerror(e));
			if (first && (e == EACCES || e == EPERM))      /* as ariel_display_modeset() says */
				fprintf(stderr, "        another process is DRM master. Stop the graphical session: "
						"sudo systemctl isolate multi-user.target\n");
			errno = e;
			return -1;
		}
		/* The CRTC's, a connector's or the plane's previous commit has not reached flip_done
		 * (linux drm_atomic_helper.c stall_checks(), drm_atomic_helper_setup_commit()), or the
		 * legacy ioctl's primary plane has no framebuffer (drm_plane.c drm_mode_page_flip_ioctl(),
		 * "presumably due to a hotplug event"; waiting does not clear that one). Never measured on
		 * the board. Wait one event or a slice, within the call's deadline; past it -EBUSY, which
		 * the system's flip worker takes as the screen away. The 17 ms slice (one 60 Hz frame) is
		 * Ariel's own number. flip_ebusy is the display's lifetime statistic. */
		ds->flip_ebusy++;
		ebusy++;
		int left = timeout_ms - (int)((ariel_now_ns() - t0) / 1000000);
		if (left <= 0) {
			fprintf(stderr, "[error] the flip to buffer %u: EBUSY for %d ms (%u tries)\n", buffer,
				timeout_ms - left, ebusy);
			return -EBUSY;
		}
		if (ariel_display_dispatch(ds, left < 17 ? left : 17) < 0)
			return -1;
	}
	ds->queued = (int)buffer;
	ds->queued_user = user;
	ds->flips_requested++;
	if (first)      /* the accepted commit's own ioctl time, once per first commit */
		printf("[kms] the first commit: buffer %u %s in %.1f ms\n", buffer,
		       modeset ? "with ALLOW_MODESET (fallback)" : "plane-only (no modeset)", (double)(c1 - c0) / 1e6);
	return 0;
}

/* ---- the system's overlay plane (sdk/PROPOSAL-overlay-plane.md) ----
 * amdgpu's DM exposes one DRM_PLANE_TYPE_OVERLAY plane on DCN, above the primaries, ARGB8888 among
 * its formats (linux amdgpu_dm.c:2386-2450, amdgpu_dm_plane.c:70-72); the board lists one
 * (docs/BOARD-FACTS/scanout-formats.md, "Scanout formats"). Its buffers are linear, pitch 256-byte aligned
 * [K-DISP], own VRAM BOs with a CPU mapping. */
int ariel_display_overlay(struct ariel_display *ds, unsigned w, unsigned h)
{
	int fd = ds->dev->fd;
	struct ariel_overlay *o = &ds->overlay;
	if (!ds->place.on || o->on || !w || !h) {
		fprintf(stderr, "[error] display overlay: not a placed display, made twice, or a size of 0\n");
		return -1;
	}
	uint32_t plane = find_plane(fd, ds->crtc_id, DRM_PLANE_TYPE_OVERLAY);
	if (!plane) {
		fprintf(stderr, "[error] display overlay: no overlay plane for CRTC %u\n", ds->crtc_id);
		return -1;
	}
	struct ariel_overlay n = { .plane_id = plane, .w = w, .h = h };
	const uint32_t PL = DRM_MODE_OBJECT_PLANE;
	n.fb_id = prop_id(fd, plane, PL, "FB_ID");
	n.crtc_id = prop_id(fd, plane, PL, "CRTC_ID");
	n.src_x = prop_id(fd, plane, PL, "SRC_X");
	n.src_y = prop_id(fd, plane, PL, "SRC_Y");
	n.src_w = prop_id(fd, plane, PL, "SRC_W");
	n.src_h = prop_id(fd, plane, PL, "SRC_H");
	n.crtc_x = prop_id(fd, plane, PL, "CRTC_X");
	n.crtc_y = prop_id(fd, plane, PL, "CRTC_Y");
	n.crtc_w = prop_id(fd, plane, PL, "CRTC_W");
	n.crtc_h = prop_id(fd, plane, PL, "CRTC_H");
	if (!n.fb_id || !n.crtc_id || !n.src_x || !n.src_y || !n.src_w || !n.src_h || !n.crtc_x || !n.crtc_y ||
	    !n.crtc_w || !n.crtc_h) {
		fprintf(stderr, "[error] display overlay: a property of plane %u is missing\n", plane);
		return -1;
	}
	uint32_t pitch = (uint32_t)ALIGN_UP((uint64_t)w * 4, ARIEL_SCANOUT_PITCH_ALIGN);
	uint64_t size = ALIGN_UP((uint64_t)pitch * h, 4096);
	for (int i = 0; i < 2; i++) {
		struct ariel_scanout *s = &n.buf[i];
		uint32_t gem = 0;
		int r = own_bo_create(ds->dev, size, s);
		if (!r)
			r = amdgpu_bo_export(s->bo, amdgpu_bo_handle_type_kms, &gem);
		uint32_t handles[4] = { gem }, pitches[4] = { pitch }, offsets[4] = { 0 };
		uint64_t mods[4] = { DRM_FORMAT_MOD_LINEAR };
		if (!r)
			r = drmModeAddFB2WithModifiers(fd, w, h, DRM_FORMAT_ARGB8888, handles, pitches, offsets, mods,
						       &s->fb_id, DRM_MODE_FB_MODIFIERS) ? -errno : 0;
		if (r) {
			fprintf(stderr, "[error] display overlay: buffer %d (BO or ARGB8888 framebuffer): %d\n", i, r);
			for (int j = 0; j <= i; j++) {
				if (n.buf[j].fb_id)
					drmModeRmFB(fd, n.buf[j].fb_id);
				own_bo_destroy(&n.buf[j]);
			}
			return -1;
		}
		s->pitch = pitch;
		memset(s->mem.cpu, 0, size);    /* premultiplied ARGB 0: transparent */
	}
	n.on = true;
	*o = n;
	printf("[kms] overlay: plane %u, two %ux%u ARGB8888 buffers (fb %u, %u, pitch %u)\n", plane, w, h,
	       o->buf[0].fb_id, o->buf[1].fb_id, pitch);
	return 0;
}

uint32_t *ariel_display_overlay_back(struct ariel_display *ds, unsigned *pitch_px)
{
	struct ariel_overlay *o = &ds->overlay;
	if (!o->on)
		return NULL;
	const struct ariel_scanout *s = &o->buf[1 - o->front];
	if (pitch_px)
		*pitch_px = s->pitch / 4u;
	o->back_drawn = true;
	return (uint32_t *)s->mem.cpu;
}

uint32_t *ariel_display_overlay_front(struct ariel_display *ds, unsigned *pitch_px)
{
	struct ariel_overlay *o = &ds->overlay;
	if (!o->on)
		return NULL;
	const struct ariel_scanout *s = &o->buf[o->front];
	if (pitch_px)
		*pitch_px = s->pitch / 4u;
	return (uint32_t *)s->mem.cpu;
}

void ariel_display_overlay_show(struct ariel_display *ds, bool on, int x, int y)
{
	struct ariel_overlay *o = &ds->overlay;
	if (!o->on)
		return;
	if (on && o->back_drawn) {
		o->front = 1 - o->front;
		o->back_drawn = false;
	}
	o->visible = on;
	o->x = x;
	o->y = y;
}

int ariel_display_overlay_commit(struct ariel_display *ds, int timeout_ms)
{
	if (!ds->overlay.on || ds->shown < 0)
		return -1;
	if (wait_queued(ds, timeout_ms))
		return -1;
	drmModeAtomicReq *req = drmModeAtomicAlloc();
	if (!req)
		return -ENOMEM;
	overlay_props(ds, req);
	int r = drmModeAtomicCommit(ds->dev->fd, req, 0, NULL);
	int e = errno;
	drmModeAtomicFree(req);
	if (r) {
		fprintf(stderr, "[error] the overlay commit: %s\n", strerror(e));
		return -e;
	}
	return 0;
}

/* ---- the display going away and back (sdk/PROPOSAL-display-hotplug.md A) ---- */

int ariel_display_connected(struct ariel_display *ds)
{
	drmModeConnector *c = drmModeGetConnectorCurrent(ds->dev->fd, ds->conn_id);   /* no probe [K-PROBE] */
	if (!c)
		return -1;
	int on = c->connection == DRM_MODE_CONNECTED && c->count_modes > 0;
	drmModeFreeConnector(c);
	return on;
}

int ariel_display_hotplug_fd(struct ariel_display *ds)
{
	if (ds->hotplug_fd >= 0)
		return ds->hotplug_fd;
	/* the card's node name as a uevent's DEVNAME gives it: /dev/dri/card0 -> dri/card0 [K-HPD] */
	char *node = drmGetDeviceNameFromFd2(ds->dev->fd);
	const char *dri = node ? strstr(node, "dri/") : NULL;
	if (!dri || strlen(dri) >= sizeof ds->hotplug_dev) {
		free(node);
		return -1;
	}
	snprintf(ds->hotplug_dev, sizeof ds->hotplug_dev, "%s", dri);
	free(node);
	int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
	if (fd < 0)
		return -1;
	struct sockaddr_nl a = { .nl_family = AF_NETLINK, .nl_groups = 1 };     /* the kernel's group [K-UEV] */
	if (bind(fd, (struct sockaddr *)&a, sizeof a)) {
		close(fd);
		return -1;
	}
	ds->hotplug_fd = fd;
	return fd;
}

/* one uevent: "ACTION@DEVPATH\0KEY=VALUE\0..." [K-UEV]; 1 if HOTPLUG=1 of device `dev` */
int ariel_display_uevent_hotplug(const char *msg, size_t len, const char *dev)
{
	bool hotplug = false, ours = false;
	for (size_t i = 0; i < len;) {
		const char *s = msg + i;
		size_t n = strnlen(s, len - i);
		if (n == 9 && !memcmp(s, "HOTPLUG=1", 9))
			hotplug = true;
		else if (n > 8 && !memcmp(s, "DEVNAME=", 8) && n - 8 == strlen(dev) && !memcmp(s + 8, dev, n - 8))
			ours = true;
		i += n + 1;
	}
	return hotplug && ours;
}

int ariel_display_hotplug_read(struct ariel_display *ds)
{
	if (ds->hotplug_fd < 0)
		return -1;
	char buf[4096];
	int got = 0;
	for (;;) {
		ssize_t n = recv(ds->hotplug_fd, buf, sizeof buf, MSG_DONTWAIT);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == ENOBUFS) {
			/* an overrun: uevents were dropped, ours among them perhaps; 1, so the caller
			 * reads the connector rather than miss its change, and the read goes on [K-UEV] */
			got = 1;
			continue;
		}
		if (n <= 0)
			break;          /* EAGAIN: drained */
		got |= ariel_display_uevent_hotplug(buf, (size_t)n, ds->hotplug_dev);
	}
	return got;
}

bool ariel_display_check_scanout(struct ariel_display *ds, const char *when)
{
	drmModeCrtc *c = drmModeGetCrtc(ds->dev->fd, ds->crtc_id);
	if (!c) {
		fprintf(stderr, "[warn] scanout check (%s): drmModeGetCrtc: %s\n", when, strerror(errno));
		return false;
	}
	int idx = -1;
	for (unsigned i = 0; i < ds->nfb; i++)
		if (ds->fb[i].fb_id == c->buffer_id)
			idx = (int)i;
	bool ok = idx >= 0 && c->mode_valid;
	if (ok)
		printf("[kms] scanout check (%s): crtc %u shows fb %u (our buffer %d)\n",
		       when, ds->crtc_id, c->buffer_id, idx);
	else
		fprintf(stderr, "[ERROR] scanout check (%s): crtc %u shows fb %u, not one of ours "
				"(mode_valid=%d): another client took over the display\n",
			when, ds->crtc_id, c->buffer_id, c->mode_valid);
	drmModeFreeCrtc(c);
	return ok;
}

void ariel_display_close(struct ariel_display *ds)
{
	if (!ds->dev)
		return;
	if (ds->queued >= 0)
		wait_queued(ds, 200);
	/* the overlay off first: the legacy restore below sets the primary plane only */
	if (ds->overlay.on) {
		if (ds->overlay.visible && ds->shown >= 0) {
			ds->overlay.visible = false;
			ariel_display_overlay_commit(ds, 200);
		}
		for (int i = 0; i < 2; i++) {
			if (ds->overlay.buf[i].fb_id)
				drmModeRmFB(ds->dev->fd, ds->overlay.buf[i].fb_id);
			own_bo_destroy(&ds->overlay.buf[i]);
		}
	}
	if (ds->saved) {
		if (ds->saved->mode_valid)
			drmModeSetCrtc(ds->dev->fd, ds->saved->crtc_id, ds->saved->buffer_id,
				       ds->saved->x, ds->saved->y, &ds->conn_id, 1, &ds->saved->mode);
		drmModeFreeCrtc(ds->saved);
		ds->saved = NULL;
	}
	/* the legacy restore above puts the primary plane back over the whole CRTC
	 * (drm_atomic_helper_set_config); the mode blob is ours to destroy */
	if (ds->place.mode_blob)
		drmModeDestroyPropertyBlob(ds->dev->fd, ds->place.mode_blob);
	place_fence_free(ds->dev->fd, &ds->place);      /* the explicit fence's fd and syncobj */
	for (unsigned i = 0; i < ds->nfb; i++) {
		if (ds->fb[i].fb_id)
			drmModeRmFB(ds->dev->fd, ds->fb[i].fb_id);
		own_bo_destroy(&ds->fb[i]);
	}
	if (ds->hotplug_fd >= 0)
		close(ds->hotplug_fd);
	memset(ds, 0, sizeof *ds);
	ds->hotplug_fd = -1;
}
