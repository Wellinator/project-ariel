// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Part III step 6: what the board's display engine scans out, before a PS5
 * title's own display buffers (1920x1080, tiled, DCC; research/libSceVideoOut-spec.md,
 * sceVideoOutRegisterBuffers2) are turned into KMS framebuffers (sdk/PROPOSAL-agc-runtime.md 4A).
 *
 *   scanout --formats [--format FOURCC] [--control unknown-format]
 *   scanout --kms SECONDS --linear LINEAR.atx --tiled TILED.atx [--dry]
 *   scanout --place SECONDS --linear LINEAR.atx
 *   scanout --overlay SECONDS --linear LINEAR.atx
 *
 * --formats (no screen, no master: plane properties are readable by any client): every plane of
 * card1 (DRM_CLIENT_CAP_UNIVERSAL_PLANES), its type and CRTCs, and the format modifiers of its
 * IN_FORMATS blob for one format (default XR24, the SDK's scanout format), each AMD modifier
 * decoded by the drm_fourcc.h fields (AMD_FMT_MOD_GET: TILE_VERSION, TILE, DCC, DCC_RETILE,
 * DCC_PIPE_ALIGN, DCC_INDEPENDENT_64B / 128B, DCC_MAX_COMPRESSED_BLOCK, DCC_CONSTANT_ENCODE,
 * PIPE_XOR_BITS, BANK_XOR_BITS, PACKERS, RB, PIPE). The kernel builds the list
 * (amdgpu_dm_plane.c, get_plane_modifiers); this prints what it built on this board.
 * --control unknown-format asks for a FourCC no plane lists ("ZZZZ"): zero modifiers must come
 * back, which shows the lookup filters by format.
 *
 * --kms (the screen and sudo: the author's window): one picture, the same pixels twice, laid out
 * offline by tools/texc (Mesa's addrlib): LINEAR.atx in the linear layout (sw 0, its pitch) and
 * TILED.atx in SW_64KB_R_X (sw 27, what title A renders its display buffers in: CB_COLOR0_ATTRIB3
 * COLOR_SW_MODE 27, 20261108-104231-system), both B8G8R8A8 at the mode's size. Three framebuffers
 * on the CRTC in turn, SECONDS each:
 *   1. the linear bytes as DRM_FORMAT_MOD_LINEAR (the SDK's path, Part II);
 *   2. the tiled bytes with the plane's own 64K_R_X modifier (from IN_FORMATS: TILE_VERSION
 *      GFX10, TILE 27, no DCC; not written down here);
 *   3. the control: the tiled bytes as LINEAR (a scrambled picture).
 * The verdict is the CRTC's CRC (amdgpu DM, debugfs dri/<minor>/crtc-<index>/crc, source
 * "auto": the CRC of the pixels the display pipe sends out): 2 must equal 1, 3 must differ.
 * Before each CRC the CRTC is checked to show that framebuffer. --dry: the three framebuffers are
 * made and the run ends there, no modeset (still root: the card node refuses amdgpu's ioctls to a
 * client that is neither master nor authenticated, ACCEL_WORKING -13, 20261108-105756-part2).
 *
 * --place (the screen and sudo; sdk/PROPOSAL-display-plane.md A): the connector's own mode kept
 * and a smaller buffer on the primary plane (ariel_display_place(), atomic). LINEAR.atx at the
 * mode's size (2560x1080 here) gives both pictures:
 *   1. the reference: the picture's middle 1920 columns at their place, the rest black, as a
 *      full-mode framebuffer (legacy modeset, the SDK's old path);
 *   2. those 1920 columns as a 1920x1080 buffer placed at x 320 (atomic modeset);
 *   3. the same pixels in a second buffer after an atomic flip (its event awaited);
 *   4. the control: placed at x 321.
 * 2 and 3 must equal 1 (the black columns are the CRTC's own background), 4 must differ.
 *
 * --overlay (the screen and sudo; sdk/PROPOSAL-overlay-plane.md A): 1 to 3 as --place, then the
 * system's overlay plane (ariel_display_overlay(), 192x48 ARGB8888) at (24, 24) in the left black
 * column:
 *   4. the overlay on, fully transparent, on a flip: must equal 1 (the plane composes over the
 *      CRTC, it does not replace what is under it);
 *   5. the frame-rate counter "60 fps" (system/libs/fps_overlay.c) on a flip: must differ from 1
 *      (the control: the CRC sees the plane);
 *   6. "61 fps" by an overlay-only commit (no flip): must differ from 1 and from 5.
 *
 * Exit: 0 ok (for the control: the empty answer seen; with --kms: 2 = 1 and 3 != 1), 1 setup error
 * (device, display, no plane, no IN_FORMATS, no 64K_R_X modifier, the .atx files, a framebuffer
 * refused), 3 the control got modifiers / the tiled CRC differs from the linear one, 4 the CRTC
 * did not show our framebuffer, 5 the control's CRC equals the linear one (the check is blind),
 * 6 no CRC (debugfs not readable). With --place: 3 a placed CRC differs from the reference, 5 the
 * control's equals it. With --overlay: 3 the placed or the transparent overlay's CRC differs from
 * the reference, or the overlay-only commit changed nothing; 5 the counter's equals the reference.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <amdgpu.h>
#include <amdgpu_drm.h>

#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/texture.h"
#include "fps_overlay.h"

static const char *plane_type(int fd, uint32_t plane, drmModePropertyBlobRes **formats)
{
	static const char *names[] = { "overlay", "primary", "cursor" };
	const char *type = "?";
	drmModeObjectProperties *props = drmModeObjectGetProperties(fd, plane, DRM_MODE_OBJECT_PLANE);
	*formats = NULL;
	if (!props)
		return type;
	for (uint32_t i = 0; i < props->count_props; i++) {
		drmModePropertyRes *p = drmModeGetProperty(fd, props->props[i]);
		if (!p)
			continue;
		if (!strcmp(p->name, "type") && props->prop_values[i] < 3)
			type = names[props->prop_values[i]];
		else if (!strcmp(p->name, "IN_FORMATS"))
			*formats = drmModeGetPropertyBlob(fd, (uint32_t)props->prop_values[i]);
		drmModeFreeProperty(p);
	}
	drmModeFreeObjectProperties(props);
	return type;
}

static void print_modifier(uint64_t m)
{
	if (m == DRM_FORMAT_MOD_LINEAR) {
		printf("  %#018" PRIx64 " LINEAR\n", m);
		return;
	}
	if (!IS_AMD_FMT_MOD(m)) {
		printf("  %#018" PRIx64 " (not an AMD modifier)\n", m);
		return;
	}
	printf("  %#018" PRIx64 " TILE_VERSION %" PRIu64 " TILE %" PRIu64 " DCC %" PRIu64 " RETILE %" PRIu64
	       " PIPE_ALIGN %" PRIu64 " IND64B %" PRIu64 " IND128B %" PRIu64 " MAX_COMP %" PRIu64
	       " CONST_ENC %" PRIu64 " PIPE_XOR %" PRIu64 " BANK_XOR %" PRIu64 " PACKERS %" PRIu64
	       " RB %" PRIu64 " PIPE %" PRIu64 "\n", m,
	       AMD_FMT_MOD_GET(TILE_VERSION, m), AMD_FMT_MOD_GET(TILE, m), AMD_FMT_MOD_GET(DCC, m),
	       AMD_FMT_MOD_GET(DCC_RETILE, m), AMD_FMT_MOD_GET(DCC_PIPE_ALIGN, m),
	       AMD_FMT_MOD_GET(DCC_INDEPENDENT_64B, m), AMD_FMT_MOD_GET(DCC_INDEPENDENT_128B, m),
	       AMD_FMT_MOD_GET(DCC_MAX_COMPRESSED_BLOCK, m), AMD_FMT_MOD_GET(DCC_CONSTANT_ENCODE, m),
	       AMD_FMT_MOD_GET(PIPE_XOR_BITS, m), AMD_FMT_MOD_GET(BANK_XOR_BITS, m),
	       AMD_FMT_MOD_GET(PACKERS, m), AMD_FMT_MOD_GET(RB, m), AMD_FMT_MOD_GET(PIPE, m));
}

static int formats(const char *fourcc, int control)
{
	if (strlen(fourcc) != 4) {
		fprintf(stderr, "[error] --format takes four characters (a DRM FourCC, e.g. XR24)\n");
		return 1;
	}
	uint32_t want = fourcc_code(fourcc[0], fourcc[1], fourcc[2], fourcc[3]);
	int fd = open("/dev/dri/card1", O_RDWR | O_CLOEXEC);
	if (fd < 0 || drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1)) {
		perror("[error] /dev/dri/card1");
		return 1;
	}
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	if (!pr || !pr->count_planes) {
		fprintf(stderr, "[error] no planes on card1\n");
		return 1;
	}
	unsigned with_blob = 0, listed = 0;
	for (uint32_t i = 0; i < pr->count_planes; i++) {
		drmModePlane *pl = drmModeGetPlane(fd, pr->planes[i]);
		drmModePropertyBlobRes *blob;
		const char *type = plane_type(fd, pr->planes[i], &blob);
		printf("[plane] %u: %s, possible CRTCs %#x, %u format(s)\n", pr->planes[i], type,
		       pl ? pl->possible_crtcs : 0, pl ? pl->count_formats : 0);
		if (blob) {
			with_blob++;
			drmModeFormatModifierIterator it = { 0 };
			unsigned n = 0;
			while (drmModeFormatModifierBlobIterNext(blob, &it))
				if (it.fmt == want) {
					print_modifier(it.mod);
					n++;
				}
			printf("[plane] %u: %u modifier(s) for %s\n", pr->planes[i], n, fourcc);
			listed += n;
			drmModeFreePropertyBlob(blob);
		}
		drmModeFreePlane(pl);
	}
	drmModeFreePlaneResources(pr);
	close(fd);
	if (!with_blob) {
		fprintf(stderr, "[error] no plane has IN_FORMATS (the driver does not take modifiers)\n");
		return 1;
	}
	if (control) {
		printf("[control] %s: %u modifier(s) listed: %s\n", fourcc, listed,
		       listed ? "the lookup does NOT filter by format" : "none, as expected (the lookup filters)");
		return listed ? 3 : 0;
	}
	printf("[result] %u modifier(s) for %s over %u plane(s) with IN_FORMATS\n", listed, fourcc, with_blob);
	return 0;
}

/* ------------------------------------------------------------------ --kms */

/* the primary plane of CRTC index `ci`: its XR24 modifier with TILE_VERSION GFX10, TILE 64K_R_X and
 * no DCC (0 if it lists none) */
static uint64_t r_x_modifier(int fd, unsigned ci)
{
	uint64_t found = 0;
	drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	for (uint32_t i = 0; pr && i < pr->count_planes && !found; i++) {
		drmModePlane *pl = drmModeGetPlane(fd, pr->planes[i]);
		drmModePropertyBlobRes *blob;
		const char *type = plane_type(fd, pr->planes[i], &blob);
		if (pl && blob && !strcmp(type, "primary") && (pl->possible_crtcs & (1u << ci))) {
			drmModeFormatModifierIterator it = { 0 };
			while (drmModeFormatModifierBlobIterNext(blob, &it))
				if (it.fmt == DRM_FORMAT_XRGB8888 && IS_AMD_FMT_MOD(it.mod) &&
				    AMD_FMT_MOD_GET(TILE_VERSION, it.mod) == AMD_FMT_MOD_TILE_VER_GFX10 &&
				    AMD_FMT_MOD_GET(TILE, it.mod) == AMD_FMT_MOD_TILE_GFX9_64K_R_X &&
				    !AMD_FMT_MOD_GET(DCC, it.mod)) {
					found = it.mod;
					printf("[kms] plane %u (primary of CRTC index %u): the 64K_R_X modifier is\n",
					       pr->planes[i], ci);
					print_modifier(found);
					break;
				}
		}
		if (blob)
			drmModeFreePropertyBlob(blob);
		drmModeFreePlane(pl);
	}
	drmModeFreePlaneResources(pr);
	return found;
}

struct picture {
	const char *path;
	void *blob;
	const struct ariel_atx_header *h;
	const void *data;
	struct ariel_image_info ii;
};

static int load_atx(struct picture *p, unsigned w, unsigned h, unsigned sw)
{
	FILE *f = fopen(p->path, "rb");
	struct stat st;
	if (!f || fstat(fileno(f), &st)) {
		fprintf(stderr, "[error] %s: %s\n", p->path, strerror(errno));
		return 1;
	}
	p->blob = malloc((size_t)st.st_size);
	if (!p->blob || fread(p->blob, 1, (size_t)st.st_size, f) != (size_t)st.st_size) {
		fprintf(stderr, "[error] %s: short read\n", p->path);
		return 1;
	}
	fclose(f);
	char err[256];
	if (ariel_texture_blob_parse(p->blob, (size_t)st.st_size, &p->ii, &p->data, err, sizeof err)) {
		fprintf(stderr, "[error] %s: %s\n", p->path, err);
		return 1;
	}
	p->h = p->blob;
	if (p->ii.width != w || p->ii.height != h || p->ii.sw_mode != sw || p->ii.format != ARIEL_TEX_B8G8R8A8_UNORM ||
	    p->h->levels != 1) {
		fprintf(stderr, "[error] %s: %ux%u sw %u format %u levels %u; wanted %ux%u sw %u B8G8R8A8, one level\n",
			p->path, p->ii.width, p->ii.height, p->ii.sw_mode, p->ii.format, p->h->levels, w, h, sw);
		return 1;
	}
	printf("[kms] %s: %ux%u sw %u, %" PRIu64 " bytes, pitch %u, data CRC-32 %08x\n", p->path, w, h, sw,
	       (uint64_t)p->h->size_bytes, p->h->level[0].pitch_bytes, p->h->data_crc32);
	return 0;
}

/* a VRAM BO holding the picture's bytes, as a framebuffer with the modifier and pitch */
static int make_fb(struct ariel_display *ds, const struct picture *p, uint64_t mod, uint32_t pitch,
		   amdgpu_bo_handle *bo, uint32_t *fb)
{
	uint64_t size = (p->h->size_bytes + 0xffffu) & ~0xffffull;
	struct amdgpu_bo_alloc_request req = {
		.alloc_size = size, .phys_alignment = 65536, .preferred_heap = AMDGPU_GEM_DOMAIN_VRAM,
		.flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED };
	void *cpu;
	uint32_t gem;
	if (amdgpu_bo_alloc(ds->dev->dev, &req, bo) || amdgpu_bo_cpu_map(*bo, &cpu)) {
		fprintf(stderr, "[error] a VRAM BO of %" PRIu64 " bytes\n", size);
		return 1;
	}
	memset(cpu, 0, size);
	memcpy(cpu, p->data, p->h->size_bytes);
	amdgpu_bo_cpu_unmap(*bo);
	if (amdgpu_bo_export(*bo, amdgpu_bo_handle_type_kms, &gem)) {
		fprintf(stderr, "[error] amdgpu_bo_export(kms)\n");
		return 1;
	}
	uint32_t handles[4] = { gem }, pitches[4] = { pitch }, offsets[4] = { 0 };
	uint64_t mods[4] = { mod };
	if (drmModeAddFB2WithModifiers(ds->dev->fd, ds->width, ds->height, DRM_FORMAT_XRGB8888, handles, pitches,
				       offsets, mods, fb, DRM_MODE_FB_MODIFIERS)) {
		fprintf(stderr, "[error] drmModeAddFB2WithModifiers (%s, modifier %#" PRIx64 ", pitch %u): %s\n",
			p->path, mod, pitch, strerror(errno));
		return 1;
	}
	printf("[kms] fb %u: %s, modifier %#" PRIx64 ", pitch %u\n", *fb, p->path, mod, pitch);
	return 0;
}

/* the CRTC's CRC (debugfs; source "auto"), read with read(2): up to four entries, the last one
 * kept (the picture has been on screen for SECONDS before, so every entry is of it; through stdio
 * only one entry came per open, 20261108-105812-part2-kms); -1 when not readable */
static int64_t crtc_crc(unsigned minor, unsigned ci)
{
	char path[128], line[128];
	snprintf(path, sizeof path, "/sys/kernel/debug/dri/%u/crtc-%u/crc/control", minor, ci);
	FILE *c = fopen(path, "w");
	if (!c || fputs("auto", c) < 0 || fclose(c)) {
		fprintf(stderr, "[warn] %s: %s\n", path, strerror(errno));
		return -1;
	}
	snprintf(path, sizeof path, "/sys/kernel/debug/dri/%u/crtc-%u/crc/data", minor, ci);
	int d = open(path, O_RDONLY | O_CLOEXEC);
	if (d < 0) {
		fprintf(stderr, "[warn] %s: %s\n", path, strerror(errno));
		return -1;
	}
	int64_t crc = -1;
	for (unsigned n = 0; n < 4; n++) {
		ssize_t r = read(d, line, sizeof line - 1);
		if (r <= 0)
			break;
		line[r] = 0;
		unsigned frame, a, b, cc;
		if (sscanf(line, "%x %x %x %x", &frame, &a, &b, &cc) != 4)
			continue;
		printf("[crc]   frame %#x: %08x %08x %08x\n", frame, a, b, cc);
		crc = (int64_t)((uint64_t)a << 32 ^ (uint64_t)b << 16 ^ cc);
	}
	close(d);
	return crc;
}

static int show(struct ariel_display *ds, unsigned i, const char *what, unsigned seconds, unsigned minor,
		unsigned ci, int64_t *crc)
{
	if (ariel_display_modeset(ds, i))
		return 1;
	printf("[kms] showing %s for %u s\n", what, seconds);
	fflush(stdout);
	sleep(seconds);
	if (!ariel_display_check_scanout(ds, what))
		return 4;
	*crc = crtc_crc(minor, ci);
	printf("[crc] %s: %s%#" PRIx64 "\n", what, *crc < 0 ? "none " : "", *crc < 0 ? 0 : (uint64_t)*crc);
	return 0;
}

static int kms(unsigned seconds, const char *linear_path, const char *tiled_path, int dry)
{
	struct ariel_device d;
	struct ariel_display ds;
	memset(&ds, 0, sizeof ds);
	if (ariel_device_open(&d, NULL, false))
		return 1;
	if (ariel_display_open(&ds, &d)) {
		ariel_device_close(&d);
		return 1;
	}
	int ret = 1;
	struct picture lin = { .path = linear_path }, til = { .path = tiled_path };
	amdgpu_bo_handle bo[3] = { 0 };
	unsigned ci = 0, minor = 0;
	struct stat st;
	if (!fstat(d.fd, &st))
		minor = minor(st.st_rdev);
	drmModeRes *res = drmModeGetResources(d.fd);
	for (int i = 0; res && i < res->count_crtcs; i++)
		if (res->crtcs[i] == ds.crtc_id)
			ci = (unsigned)i;
	drmModeFreeResources(res);
	printf("[kms] CRTC %u is index %u; debugfs dri/%u\n", ds.crtc_id, ci, minor);
	uint64_t rx = r_x_modifier(d.fd, ci);
	if (!rx) {
		fprintf(stderr, "[error] the primary plane lists no 64K_R_X modifier without DCC for XR24\n");
		goto out;
	}
	if (load_atx(&lin, ds.width, ds.height, 0) || load_atx(&til, ds.width, ds.height, 27))
		goto out;
	/* the tiled surface's pitch in a framebuffer: its width in bytes (the block width divides it:
	 * 2560 / 128; amdgpu_display.c checks the size from the modifier's block) */
	uint32_t tiled_pitch = ds.width * 4u;
	if (make_fb(&ds, &lin, DRM_FORMAT_MOD_LINEAR, lin.h->level[0].pitch_bytes, &bo[0], &ds.fb[0].fb_id) ||
	    make_fb(&ds, &til, rx, tiled_pitch, &bo[1], &ds.fb[1].fb_id) ||
	    make_fb(&ds, &til, DRM_FORMAT_MOD_LINEAR, tiled_pitch, &bo[2], &ds.fb[2].fb_id))
		goto out;
	ds.nfb = 3;
	if (dry) {
		printf("[result] --dry: the three framebuffers were taken (64K_R_X modifier %#" PRIx64 "); no modeset\n",
		       rx);
		ret = 0;
		goto out;
	}
	int64_t c_lin, c_til, c_ctl;
	if ((ret = show(&ds, 0, "1 linear", seconds, minor, ci, &c_lin)) ||
	    (ret = show(&ds, 1, "2 tiled 64K_R_X", seconds, minor, ci, &c_til)) ||
	    (ret = show(&ds, 2, "3 control: the tiled bytes as linear", seconds, minor, ci, &c_ctl)))
		goto out;
	if (c_lin < 0 || c_til < 0 || c_ctl < 0) {
		printf("[result] no CRC: the verdict is only the visual answer\n");
		ret = 6;
	} else if (c_til != c_lin) {
		printf("[result] the tiled CRC differs from the linear one: the display reads 64K_R_X otherwise\n");
		ret = 3;
	} else if (c_ctl == c_lin) {
		printf("[result] the control's CRC equals the linear one: the CRC does not see the layout\n");
		ret = 5;
	} else {
		printf("[result] the tiled framebuffer scans out the same pixels as the linear one (CRC %#" PRIx64
		       "); the control differs (%#" PRIx64 ")\n", (uint64_t)c_lin, (uint64_t)c_ctl);
		ret = 0;
	}
out:
	ariel_display_close(&ds);       /* restores the CRTC, removes the framebuffers */
	for (int i = 0; i < 3; i++)
		if (bo[i])
			amdgpu_bo_free(bo[i]);
	free(lin.blob);
	free(til.blob);
	ariel_device_close(&d);
	return ret;
}

/* ------------------------------------------------------------------ --place */

/* a linear VRAM framebuffer of w x h (pitch w * 4) from `rows` (pitch src_pitch, starting at column
 * x0), the columns outside [keep0, keep1) of the result black */
static int fb_rows(struct ariel_display *ds, const uint8_t *rows, uint32_t src_pitch, unsigned x0, unsigned w,
		   unsigned h, unsigned keep0, unsigned keep1, amdgpu_bo_handle *bo, uint32_t *fb)
{
	uint32_t pitch = w * 4u;
	uint64_t size = ((uint64_t)pitch * h + 0xffffu) & ~0xffffull;
	struct amdgpu_bo_alloc_request req = {
		.alloc_size = size, .phys_alignment = 65536, .preferred_heap = AMDGPU_GEM_DOMAIN_VRAM,
		.flags = AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED };
	void *cpu;
	uint32_t gem;
	if (amdgpu_bo_alloc(ds->dev->dev, &req, bo) || amdgpu_bo_cpu_map(*bo, &cpu)) {
		fprintf(stderr, "[error] a VRAM BO of %" PRIu64 " bytes\n", size);
		return 1;
	}
	memset(cpu, 0, size);
	for (unsigned y = 0; y < h; y++)
		memcpy((uint8_t *)cpu + (size_t)y * pitch + keep0 * 4u, rows + (size_t)y * src_pitch + (x0 + keep0) * 4u,
		       (keep1 - keep0) * 4u);
	amdgpu_bo_cpu_unmap(*bo);
	if (amdgpu_bo_export(*bo, amdgpu_bo_handle_type_kms, &gem)) {
		fprintf(stderr, "[error] amdgpu_bo_export(kms)\n");
		return 1;
	}
	uint32_t handles[4] = { gem }, pitches[4] = { pitch }, offsets[4] = { 0 };
	uint64_t mods[4] = { DRM_FORMAT_MOD_LINEAR };
	if (drmModeAddFB2WithModifiers(ds->dev->fd, w, h, DRM_FORMAT_XRGB8888, handles, pitches, offsets, mods, fb,
				       DRM_MODE_FB_MODIFIERS)) {
		fprintf(stderr, "[error] drmModeAddFB2WithModifiers (%ux%u linear): %s\n", w, h, strerror(errno));
		return 1;
	}
	printf("[kms] fb %u: %ux%u linear, columns %u..%u of the picture from column %u, the rest black\n", *fb, w, h,
	       x0 + keep0, x0 + keep1 - 1, x0);
	return 0;
}

/* after a flip: its event, then SECONDS on the screen, the scanout check and the CRC */
static int settle(struct ariel_display *ds, const char *what, unsigned seconds, unsigned minor, unsigned ci,
		  int64_t *crc)
{
	for (int t = 0; ds->queued >= 0 && t < 20; t++)
		if (ariel_display_dispatch(ds, 100) < 0)
			return 1;
	if (ds->queued >= 0) {
		fprintf(stderr, "[error] %s: no flip event in 2 s\n", what);
		return 1;
	}
	printf("[kms] showing %s for %u s\n", what, seconds);
	fflush(stdout);
	sleep(seconds);
	if (!ariel_display_check_scanout(ds, what))
		return 4;
	*crc = crtc_crc(minor, ci);
	printf("[crc] %s: %s%#" PRIx64 "\n", what, *crc < 0 ? "none " : "", *crc < 0 ? 0 : (uint64_t)*crc);
	return 0;
}

/* --overlay, after the placed steps 1-3 (buffer 1 on the screen) */
static int overlay_steps(struct ariel_display *ds, unsigned seconds, unsigned minor, unsigned ci, int64_t c_ref,
			 int64_t c_a, int64_t c_b)
{
	enum { OX = 24, OY = 24 };
	int64_t c_clear, c_60, c_61;
	unsigned pitch;
	int ret;
	if (ariel_display_overlay(ds, ARIEL_FPS_W, ARIEL_FPS_H))
		return 1;
	/* 4. transparent (the buffers are made clear) */
	ariel_display_overlay_back(ds, &pitch);
	ariel_display_overlay_show(ds, true, OX, OY);
	if (ariel_display_flip(ds, 0, 0, 1000))
		return 1;
	if ((ret = settle(ds, "4 overlay: on, fully transparent, on a flip", seconds, minor, ci, &c_clear)))
		return ret;
	/* 5. the counter on a flip */
	ariel_fps_draw(ariel_display_overlay_back(ds, &pitch), pitch, ARIEL_FPS_W, ARIEL_FPS_H, 60);
	ariel_display_overlay_show(ds, true, OX, OY);
	if (ariel_display_flip(ds, 1, 0, 1000))
		return 1;
	if ((ret = settle(ds, "5 overlay: the counter \"60 fps\" on a flip", seconds, minor, ci, &c_60)))
		return ret;
	/* 6. the counter changed by an overlay-only commit */
	ariel_fps_draw(ariel_display_overlay_back(ds, &pitch), pitch, ARIEL_FPS_W, ARIEL_FPS_H, 61);
	ariel_display_overlay_show(ds, true, OX, OY);
	if (ariel_display_overlay_commit(ds, 1000))
		return 1;
	if ((ret = settle(ds, "6 overlay: \"61 fps\" by an overlay-only commit", seconds, minor, ci, &c_61)))
		return ret;
	if (c_ref < 0 || c_a < 0 || c_b < 0 || c_clear < 0 || c_60 < 0 || c_61 < 0) {
		printf("[result] no CRC: the verdict is only the visual answer\n");
		return 6;
	}
	if (c_a != c_ref || c_b != c_ref || c_clear != c_ref) {
		printf("[result] a CRC differs from the reference (modeset %s, flip %s, transparent overlay %s)\n",
		       c_a == c_ref ? "equal" : "differs", c_b == c_ref ? "equal" : "differs",
		       c_clear == c_ref ? "equal" : "differs");
		return 3;
	}
	if (c_60 == c_ref) {
		printf("[result] the counter's CRC equals the reference: the CRC does not see the overlay plane\n");
		return 5;
	}
	if (c_61 == c_60 || c_61 == c_ref) {
		printf("[result] the overlay-only commit did not change the screen (%#" PRIx64 ")\n", (uint64_t)c_61);
		return 3;
	}
	printf("[result] the overlay plane composes: transparent = the reference (%#" PRIx64 "); the counter on a flip "
	       "%#" PRIx64 " and by an overlay-only commit %#" PRIx64 ", both seen\n", (uint64_t)c_ref, (uint64_t)c_60,
	       (uint64_t)c_61);
	return 0;
}

static int place(unsigned seconds, const char *linear_path, bool overlay)
{
	enum { BW = 1920, BH = 1080 };
	struct ariel_device d;
	struct ariel_display ds;
	memset(&ds, 0, sizeof ds);
	if (ariel_device_open(&d, NULL, false))
		return 1;
	if (ariel_display_open(&ds, &d)) {
		ariel_device_close(&d);
		return 1;
	}
	int ret = 1;
	struct picture lin = { .path = linear_path };
	amdgpu_bo_handle bo[3] = { 0 };
	uint32_t ref_fb = 0;
	unsigned ci = 0, minor = 0, mw = ds.width, mh = ds.height;
	struct stat st;
	if (!fstat(d.fd, &st))
		minor = minor(st.st_rdev);
	drmModeRes *res = drmModeGetResources(d.fd);
	for (int i = 0; res && i < res->count_crtcs; i++)
		if (res->crtcs[i] == ds.crtc_id)
			ci = (unsigned)i;
	drmModeFreeResources(res);
	if (load_atx(&lin, mw, mh, 0))
		goto out;
	if (mh != BH || mw < BW) {
		fprintf(stderr, "[error] the mode is %ux%u; this test wants a 1080-line mode at least 1920 wide\n", mw, mh);
		goto out;
	}
	const uint8_t *rows = lin.data;
	uint32_t src_pitch = lin.h->level[0].pitch_bytes;
	unsigned x0 = (mw - BW) / 2u;
	/* 1. the reference: the picture at the mode's size, black outside [x0, x0 + 1920), legacy */
	if (fb_rows(&ds, rows, src_pitch, 0, mw, mh, x0, x0 + BW, &bo[0], &ref_fb))
		goto out;
	ds.fb[0].fb_id = ref_fb;
	ds.nfb = 1;
	int64_t c_ref, c_a, c_b, c_ctl;
	if ((ret = show(&ds, 0, "1 reference: the picture's middle 1920 columns, legacy, full mode", seconds, minor, ci,
			&c_ref)))
		goto out;
	/* the placed display: the same CRTC and mode, kept; the 1920x1080 crop on the primary plane */
	ariel_display_close(&ds);       /* restores the CRTC, removes the reference */
	ref_fb = 0;
	memset(&ds, 0, sizeof ds);
	ret = 1;
	if (ariel_display_open(&ds, &d) || ariel_display_place(&ds, BW, BH))
		goto out;
	if (ds.place.x != (int32_t)x0 || ds.place.y || ds.place.w != BW || ds.place.h != BH) {
		fprintf(stderr, "[error] placed at (%d, %d) %ux%u, not (%u, 0) 1920x1080\n", ds.place.x, ds.place.y,
			ds.place.w, ds.place.h, x0);
		goto out;
	}
	if (fb_rows(&ds, rows, src_pitch, x0, BW, BH, 0, BW, &bo[1], &ds.fb[0].fb_id) ||
	    fb_rows(&ds, rows, src_pitch, x0, BW, BH, 0, BW, &bo[2], &ds.fb[1].fb_id))
		goto out;
	ds.nfb = 2;
	/* 2. the atomic modeset of buffer 0; 3. an atomic flip to buffer 1 (the same pixels) */
	if ((ret = show(&ds, 0, "2 placed: the 1920x1080 crop at x 320, atomic modeset", seconds, minor, ci, &c_a)))
		goto out;
	if (ariel_display_flip(&ds, 1, 0, 1000)) {
		ret = 1;
		goto out;
	}
	if ((ret = settle(&ds, "3 placed: the same after an atomic flip", seconds, minor, ci, &c_b)))
		goto out;
	if (overlay) {
		ret = overlay_steps(&ds, seconds, minor, ci, c_ref, c_a, c_b);
		goto out;
	}
	/* 4. the control: one pixel to the right */
	ds.place.x++;
	if (ariel_display_flip(&ds, 0, 0, 1000)) {
		ret = 1;
		goto out;
	}
	if ((ret = settle(&ds, "4 control: placed one pixel to the right", seconds, minor, ci, &c_ctl)))
		goto out;
	if (c_ref < 0 || c_a < 0 || c_b < 0 || c_ctl < 0) {
		printf("[result] no CRC: the verdict is only the visual answer\n");
		ret = 6;
	} else if (c_a != c_ref || c_b != c_ref) {
		printf("[result] the placed picture's CRC differs from the reference (modeset %s, flip %s)\n",
		       c_a == c_ref ? "equal" : "differs", c_b == c_ref ? "equal" : "differs");
		ret = 3;
	} else if (c_ctl == c_ref) {
		printf("[result] the control's CRC equals the reference: the CRC does not see the position\n");
		ret = 5;
	} else {
		printf("[result] the placed 1920x1080 buffer scans out the same pixels as the reference (CRC %#" PRIx64
		       "), after the modeset and after a flip; the control differs (%#" PRIx64 ")\n", (uint64_t)c_ref,
		       (uint64_t)c_ctl);
		ret = 0;
	}
out:
	if (ref_fb)
		ds.fb[0].fb_id = ref_fb;
	ariel_display_close(&ds);
	for (int i = 0; i < 3; i++)
		if (bo[i])
			amdgpu_bo_free(bo[i]);
	free(lin.blob);
	ariel_device_close(&d);
	return ret;
}

int main(int argc, char **argv)
{
	const char *fourcc = "XR24", *ctl = "", *linear = NULL, *tiled = NULL;
	int do_formats = 0, dry = 0;
	unsigned seconds = 0, place_s = 0, overlay_s = 0;
	static const struct option opts[] = {
		{ "formats", no_argument, 0, 'f' }, { "format", required_argument, 0, 'F' },
		{ "control", required_argument, 0, 'c' }, { "kms", required_argument, 0, 'k' },
		{ "linear", required_argument, 0, 'l' }, { "tiled", required_argument, 0, 't' }, { "dry", no_argument, 0, 'd' },
		{ "place", required_argument, 0, 'p' }, { "overlay", required_argument, 0, 'o' }, { 0, 0, 0, 0 } };
	for (int c; (c = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (c) {
		case 'f': do_formats = 1; break;
		case 'F': fourcc = optarg; break;
		case 'c': ctl = optarg; break;
		case 'k': seconds = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'l': linear = optarg; break;
		case 't': tiled = optarg; break;
		case 'd': dry = 1; break;
		case 'p': place_s = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': overlay_s = (unsigned)strtoul(optarg, NULL, 0); break;
		default: return 1;
		}
	}
	int control = !strcmp(ctl, "unknown-format");
	if ((place_s || overlay_s) && !(place_s && overlay_s) && linear && !tiled && !seconds && !do_formats && !dry &&
	    optind == argc && !*ctl)
		return place(place_s ? place_s : overlay_s, linear, overlay_s != 0);
	if (seconds && !do_formats && linear && tiled && optind == argc && !*ctl)
		return kms(seconds, linear, tiled, dry);
	if (!do_formats || seconds || linear || tiled || dry || optind != argc || (*ctl && !control)) {
		fprintf(stderr, "usage: %s --formats [--format FOURCC] [--control unknown-format]\n"
			"       %s --kms SECONDS --linear LINEAR.atx --tiled TILED.atx [--dry]\n"
			"       %s --place SECONDS --linear LINEAR.atx\n"
			"       %s --overlay SECONDS --linear LINEAR.atx\n", argv[0], argv[0], argv[0], argv[0]);
		return 1;
	}
	return formats(control ? "ZZZZ" : fourcc, control);
}
