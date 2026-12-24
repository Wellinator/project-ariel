/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - display: KMS scanout buffers and vblank-synchronized flips.
 *
 * The console model (PS5 VideoOut): the game registers a small, fixed set of
 * display buffers once at startup, renders into one that is not on screen, and
 * asks for a flip at the next vertical blank. The system reports back when each
 * flip actually happened. Nothing is allocated per frame.
 *
 * Here:
 *   ariel_display_open()      - picks a connected connector, a CRTC and its preferred mode
 *                               on the device's primary node (needs DRM master).
 *   ariel_display_buffers()   - creates N (2..4) linear XRGB8888 scanout buffers and their
 *                               KMS framebuffers, once. Either one BO each (default) or
 *                               sub-allocations of an existing VRAM heap (see below).
 *   ariel_display_bo_list()   - a persistent BO list with the scanout BOs, for the ring.
 *   ariel_display_place()     - optional, before the buffers: smaller buffers placed on the
 *                               primary plane in the connector's own mode (atomic; below).
 *   ariel_display_overlay()   - optional, placed displays: the system's overlay plane above the
 *                               title's, two small ARGB8888 buffers drawn on the CPU (below).
 *   ariel_display_modeset()   - shows a buffer with drmModeSetCrtc (first frame only).
 *   ariel_display_acquire()   - returns a buffer that is neither on screen nor queued,
 *                               handling flip events until one is free.
 *   ariel_display_flip()      - queues a flip at the next vblank (DRM_MODE_PAGE_FLIP_EVENT,
 *                               never ASYNC, so no tearing). Legacy KMS allows one pending
 *                               flip per CRTC, so it first waits for the previous one.
 *
 * The caller must make sure the GPU has finished writing a buffer before
 * flipping to it (explicit sync: wait for the frame's user fence, see
 * ariel_ring_wait_frame()). The kernel would also wait for implicit fences
 * ("once any pending rendering targeting the specified fb has completed",
 * drm_mode.h, struct drm_mode_crtc_page_flip). An always-valid BO shares the VM
 * root's reservation, which every CS of the process fences as a writer, so the
 * implicit wait would take the title's later work too: a placed display's commits
 * set the plane's IN_FENCE_FD to a signalled fence, which overrules the implicit
 * fences (sdk/PROPOSAL-display-hotplug.md amendment 2; display.c place_fence()).
 *
 * Sources (checked 2026-11-04):
 *   [U-MODE]  libdrm include/drm/drm_mode.h: DRM_MODE_PAGE_FLIP_EVENT/ASYNC, EBUSY when a
 *             flip is already pending; DRM_MODE_ATOMIC_NONBLOCK / ALLOW_MODESET; the standard
 *             plane properties FB_ID, CRTC_ID, SRC_X/Y/W/H (16.16), CRTC_X/Y/W/H, the CRTC's
 *             MODE_ID and ACTIVE, the connector's CRTC_ID (linux drm_atomic_uapi.c)
 *   [K-VIEW]  linux drivers/gpu/drm/drm_crtc.c drm_crtc_check_viewport(): legacy SETCRTC needs
 *             a framebuffer at least the mode's size, so a smaller buffer needs the atomic path
 *   [K-PLCK]  linux amdgpu_dm/amdgpu_dm_plane.c amdgpu_dm_plane_helper_check_state(): planes may
 *             be positioned (can_position true) and scaled within the DC plane caps
 *   [U-DRM]   libdrm include/drm/drm.h: struct drm_event_vblank, DRM_CAP_TIMESTAMP_MONOTONIC
 *   [L-DRM]   libdrm xf86drm.h: drmEventContext, page_flip_handler2 (xf86drmMode.c drmHandleEvent
 *             calls it from version 3; version 4 adds sequence_handler)
 *   [K-DISP]  linux drivers/gpu/drm/amd/amdgpu/amdgpu_display.c: amdgpu_display_verify_plane()
 *             (linear: pitch and offsets multiples of 256 bytes, offset + size <= BO size)
 *   [K-DMPL]  linux drivers/gpu/drm/amd/display/amdgpu_dm/amdgpu_dm_plane.c:
 *             scanout address = afb->address + fb->offsets[0]; prepare_fb sets
 *             VRAM_CONTIGUOUS on the BO and pins the whole BO; no VM_ALWAYS_VALID check
 *   [K-PROBE] linux drm_connector.c drm_mode_getconnector(): the probe (fill_modes) runs only
 *             when count_modes is 0 in the request; libdrm xf86drmMode.c
 *             drmModeGetConnectorCurrent() passes one stub mode, so the kernel answers with its
 *             cached status and modes
 *   [K-UEV]   linux lib/kobject_uevent.c: a kernel uevent on NETLINK_KOBJECT_UEVENT group 1 is
 *             "ACTION@DEVPATH\0KEY=VALUE\0..."; man 7 netlink (no root needed to listen;
 *             ENOBUFS: the receive buffer overflowed, messages were lost)
 *   [K-HPD]   linux drm_sysfs.c drm_sysfs_hotplug_event() / drm_sysfs_connector_hotplug_event():
 *             HOTPLUG=1 (and CONNECTOR=<id>) on the primary minor's device; drivers/base/core.c
 *             dev_uevent() adds DEVNAME (the node under /dev, "dri/card0")
 *
 * Heap-backed buffers (experimental): with 'heap' given, the framebuffers are
 * offsets into that heap's single BO, so an always-valid heap needs no BO list at
 * all. [K-DMPL] has no rule against it, but it pins (and may move to contiguous
 * VRAM) the whole heap BO, so use a dedicated small scanout heap. Unconfirmed on
 * gfx1013: test kms-heap in tests/plans/core-kms.tests.
 */
#ifndef ARIEL_DISPLAY_H
#define ARIEL_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xf86drmMode.h>
#include "ariel/device.h"
#include "ariel/heap.h"

#define ARIEL_DISPLAY_MAX_FB        4
/* Linear scanout on DCN: pitch and plane offset multiples of 256 bytes [K-DISP].
 * Buffers inside a heap are placed on 64 KiB boundaries (more than required). */
#define ARIEL_SCANOUT_PITCH_ALIGN   256u
#define ARIEL_SCANOUT_HEAP_ALIGN    (64u << 10)

struct ariel_scanout {
	uint32_t fb_id;
	amdgpu_bo_handle bo;            /* the BO KMS scans out (own BO, or the heap's) */
	amdgpu_va_handle va_handle;     /* own BO only */
	bool own_bo;
	struct ariel_alloc mem;         /* GPU VA + CPU pointer of byte 0 of this buffer */
	uint32_t pitch;
};

/* One completed flip, as reported by the kernel's flip event [U-DRM]. */
struct ariel_flip_event {
	unsigned buffer;                /* index of the buffer now on screen */
	uint64_t user;                  /* value given to ariel_display_flip() */
	uint32_t sequence;              /* CRTC vblank counter at the flip */
	uint64_t vblank_ns;             /* vblank timestamp (CLOCK_MONOTONIC) */
	uint64_t received_ns;           /* when the CPU handled the event */
};

typedef void (*ariel_flip_cb)(void *arg, const struct ariel_flip_event *ev);

/* A placed display (ariel_display_place(), sdk/PROPOSAL-display-plane.md): the mode stays the
 * connector's, the buffers are smaller, and the primary plane shows them at (x, y) w x h on the
 * CRTC through atomic commits. x, y, w, h may be changed before a modeset or a flip (the board's
 * control moves the picture by one pixel); every commit writes them. */
struct ariel_place {
	bool on;
	uint32_t plane_id, mode_blob;
	/* property ids [U-MODE]: the plane's, the CRTC's, the connector's */
	uint32_t fb_id, crtc_id, src_x, src_y, src_w, src_h, crtc_x, crtc_y, crtc_w, crtc_h;
	uint32_t mode_id, active, conn_crtc_id;
	int32_t x, y;
	uint32_t w, h;
	/* internal state, not for titles (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A): the
	 * plane's IN_FENCE_FD property id (0: the commits go without it), a signalled syncobj made at
	 * ariel_display_place() and its sync_file fd, set on every commit (both valid while
	 * fence_syncobj is not 0; closed by ariel_display_close()) */
	uint32_t in_fence_fd, fence_syncobj;
	int fence_fd;
};

/* The system's overlay plane (ariel_display_overlay(), sdk/PROPOSAL-overlay-plane.md): two small
 * linear ARGB8888 buffers (premultiplied alpha, the plane's default blend) of the system's own,
 * drawn on the CPU, shown above the title's plane at (x, y). A change rides on the next commit
 * (modeset or flip), or on ariel_display_overlay_commit() when no flip comes. */
struct ariel_overlay {
	bool on;                        /* made: the plane, its properties, its buffers */
	bool visible;                   /* the next commit shows buf[front] at (x, y); else the plane off */
	uint32_t plane_id;
	uint32_t fb_id, crtc_id, src_x, src_y, src_w, src_h, crtc_x, crtc_y, crtc_w, crtc_h;
	unsigned w, h;
	int32_t x, y;
	int front;                      /* the buffer the commits show; the other one is drawn into */
	bool back_drawn;                /* ariel_display_overlay_back() since the last show */
	struct ariel_scanout buf[2];
};

struct ariel_display {
	struct ariel_device *dev;
	uint32_t conn_id, crtc_id;
	drmModeModeInfo mode;
	drmModeCrtc *saved;             /* CRTC state before we took over */
	unsigned width, height;
	double refresh_hz;              /* exact, from the mode timings */
	bool monotonic;                 /* DRM_CAP_TIMESTAMP_MONOTONIC */

	unsigned nfb;
	struct ariel_scanout fb[ARIEL_DISPLAY_MAX_FB];
	int shown;                      /* buffer on screen, -1 before the modeset */
	int queued;                     /* buffer with a flip pending, -1 if none */
	uint64_t queued_user;

	ariel_flip_cb on_flip;
	void *on_flip_arg;

	/* statistics */
	uint64_t flips_requested, flips_completed, flip_ebusy;

	struct ariel_place place;       /* off unless ariel_display_place() */
	struct ariel_overlay overlay;   /* off unless ariel_display_overlay() */

	/* the display going away and back (sdk/PROPOSAL-display-hotplug.md A) */
	int hotplug_fd;                 /* the uevent socket, -1 until ariel_display_hotplug_fd() */
	char hotplug_dev[32];           /* this card's DEVNAME in a uevent ("dri/card0") */
};

int  ariel_display_open(struct ariel_display *ds, struct ariel_device *d);
/* After open, before the framebuffers: keeps the connector's mode and makes the buffers w x h,
 * shown on the primary plane centered with their aspect kept (the largest whole fit, never above
 * the mode). Modeset and flips then go through atomic commits (DRM_CLIENT_CAP_ATOMIC; the flip
 * with NONBLOCK and PAGE_FLIP_EVENT, the same event and callback). The first ariel_display_flip()
 * (shown < 0) needs no ariel_display_modeset(): it changes only the plane, and on EINVAL is sent
 * once with ALLOW_MODESET (sdk/PROPOSAL-display-hotplug.md amendment 1). 0, or -1 (no atomic support,
 * no primary plane for the CRTC, a property missing, w or h 0). */
int  ariel_display_place(struct ariel_display *ds, unsigned w, unsigned h);
/* 'heap' NULL: one VRAM BO per buffer. Otherwise: sub-allocations of 'heap' (VRAM kind). */
int  ariel_display_buffers(struct ariel_display *ds, unsigned n, struct ariel_heap *heap);
/* Creates a BO list with the scanout BOs plus 'extra' (may be NULL/0). Create once. */
int  ariel_display_bo_list(struct ariel_display *ds, amdgpu_bo_handle *extra, unsigned nextra,
			   amdgpu_bo_list_handle *out);
int  ariel_display_modeset(struct ariel_display *ds, unsigned buffer);
/* Waits up to timeout_ms for flip events and handles them. 0 = handled at least
 * one event (or none pending), 1 = timeout, <0 = error. */
int  ariel_display_dispatch(struct ariel_display *ds, int timeout_ms);
/* Returns a free buffer index (>= 0), or <0 on error/timeout. */
int  ariel_display_acquire(struct ariel_display *ds, int timeout_ms);
/* Queues a vblank-synchronized flip to 'buffer'. timeout_ms bounds the whole call: the wait for
 * the previous flip's event and the retries while the kernel answers EBUSY
 * (sdk/PROPOSAL-display-flip-bound.md). 0 on success, -EBUSY when the kernel still refused at the
 * deadline, -1 on other errors. */
int  ariel_display_flip(struct ariel_display *ds, unsigned buffer, uint64_t user, int timeout_ms);
/* The system's overlay plane, placed displays only (sdk/PROPOSAL-overlay-plane.md). After
 * ariel_display_place(): the CRTC's overlay plane and two w x h ARGB8888 buffers, cleared to
 * transparent, the plane off. 0, or -1 (not placed, no overlay plane for the CRTC, a property
 * missing, a buffer refused). */
int  ariel_display_overlay(struct ariel_display *ds, unsigned w, unsigned h);
/* The buffer the commits do not show, to draw into (premultiplied ARGB8888, *pitch_px pixels
 * per row). Draw only while no commit is pending (after the flip event). */
uint32_t *ariel_display_overlay_back(struct ariel_display *ds, unsigned *pitch_px);
/* The buffer the commits show (sdk/PROPOSAL-home-menu-over-title.md, step 3's answer C): drawn
 * into while the plane is on, a change reaches the screen with no commit, as the display reads
 * each row every refresh. A row written while it is being scanned out can show half old, half new
 * for that one refresh. For a drawing that must cost a title's flips nothing (the launcher's HUD
 * and menu over a leased title). NULL when the overlay is not made. */
uint32_t *ariel_display_overlay_front(struct ariel_display *ds, unsigned *pitch_px);
/* The next commit shows the buffer just drawn at (x, y) (on), or turns the plane off. */
void ariel_display_overlay_show(struct ariel_display *ds, bool on, int x, int y);
/* An overlay-only commit when no flip comes: waits for a pending flip, then commits and returns
 * when the change is on the screen (a blocking commit, no event). 0 or <0. */
int  ariel_display_overlay_commit(struct ariel_display *ds, int timeout_ms);
/* The display going away and back (sdk/PROPOSAL-display-hotplug.md A). The system decides what a
 * title sees; these only report.
 * ariel_display_connected(): 1 when the display's connector reads connected with at least one mode
 * (drmModeGetConnectorCurrent(), no forced probe [K-PROBE]), 0 if not, -1 on error.
 * ariel_display_hotplug_fd(): a nonblocking NETLINK_KOBJECT_UEVENT socket on the kernel's group 1
 * [K-UEV], made once; the fd, or -1.
 * ariel_display_hotplug_read(): drains the socket; 1 when a HOTPLUG=1 uevent of this card (its
 * DEVNAME the primary node's, [K-HPD]) came since the last read, or an overrun lost uevents
 * (ENOBUFS [K-UEV]: the caller then reads the connector), 0 if none, -1 with no socket. */
int  ariel_display_connected(struct ariel_display *ds);
int  ariel_display_hotplug_fd(struct ariel_display *ds);
int  ariel_display_hotplug_read(struct ariel_display *ds);
/* One uevent of `len` bytes: 1 if it is HOTPLUG=1 with DEVNAME `dev` (the read's parser, for tests). */
int  ariel_display_uevent_hotplug(const char *msg, size_t len, const char *dev);
/* Objective check: is the CRTC scanning out one of our framebuffers right now? */
bool ariel_display_check_scanout(struct ariel_display *ds, const char *when);
/* Restores the previous CRTC state, removes the framebuffers, frees own BOs. */
void ariel_display_close(struct ariel_display *ds);

#endif /* ARIEL_DISPLAY_H */
