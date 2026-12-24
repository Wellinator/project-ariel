// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 0: the console "hello world" on the BC-250.
 *
 * What it does:
 *   1. opens the GPU (libdrm_amdgpu) and the display (KMS) on the same /dev/dri/cardN node;
 *   2. allocates a linear XRGB8888 framebuffer in VRAM and performs the modeset;
 *   3. fills it RED from the CPU ("before" marker);
 *   4. hand-builds a PM4 IB with DMA_DATA packets that fill the framebuffer
 *      with GREEN (or --color), submits it on the GFX ring and waits for the fence;
 *   5. verifies the contents with a CPU readback and keeps the image on screen.
 *
 * Diagnosis by on-screen color:
 *   black  -> KMS problem (modeset/framebuffer)
 *   red    -> modeset worked, but the GPU write did not reach the screen
 *   green  -> full path working
 *
 * Modes:
 *   --no-kms    GPU only (render node, no DRM master; works with the graphical session running)
 *   --cpu-only  KMS only (no GPU submission)
 *
 * API sources: libdrm amdgpu/amdgpu.h, include/uapi/drm/amdgpu_drm.h,
 * xf86drmMode.h. PM4 value sources: see pm4.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <amdgpu.h>
#include <amdgpu_drm.h>

#include "pm4.h"

#define ALIGN_UP(x, a)      (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))
#define COLOR_CPU_MARKER    0x00FF0000u     /* XRGB8888: red   */
#define COLOR_GPU_DEFAULT   0x0000FF00u     /* XRGB8888: green */
/* 1 MiB per packet: well below the BYTE_COUNT[25:0] field from nvd.h and also
 * below the older 21-bit field. Deliberately conservative, because the real
 * width on gfx1013 is unconfirmed. Costs ~8 packets at 1080p. */
#define FILL_CHUNK_BYTES    (1u << 20)
#define FENCE_TIMEOUT_NS    2000000000ull   /* 2 s; the kernel lockup_timeout is longer */
#define IB_BO_SIZE          4096u
/* Linear on DCN: pitch must be a multiple of 256 bytes. Source: amdgpu_display.c,
 * amdgpu_display_verify_sizes(): block_width = 256 / cpp for MOD_LINEAR. */
#define SCANOUT_PITCH_ALIGN 256u

/* ------------------------------------------------------------------------ */

struct opts {
	bool no_kms;
	bool cpu_only;
	bool dump_ib;
	int seconds;
	int red_seconds;
	uint32_t gpu_color;
	const char *device;
	unsigned width, height;     /* --no-kms only */
};

struct gpu_buf {
	amdgpu_bo_handle bo;
	amdgpu_va_handle va_handle;
	uint64_t va;
	uint64_t size;
	void *cpu;
};

struct kms {
	uint32_t conn_id;
	uint32_t crtc_id;
	uint32_t fb_id;
	drmModeModeInfo mode;
	drmModeCrtc *saved;
};

static volatile sig_atomic_t g_stop;

static void on_signal(int sig) { (void)sig; g_stop = 1; }

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void sleep_interruptible(int seconds)
{
	for (int i = 0; i < seconds * 10 && !g_stop; i++) {
		struct timespec ts = { 0, 100 * 1000 * 1000 };
		nanosleep(&ts, NULL);
	}
}

/* ------------------------------------------------------------------------ */
/* Device                                                                    */

static bool is_amdgpu(int fd)
{
	drmVersionPtr v = drmGetVersion(fd);
	bool ok = v && v->name && strcmp(v->name, "amdgpu") == 0;
	if (v)
		drmFreeVersion(v);
	return ok;
}

static int open_device(const char *forced, bool render, char *out, size_t outsz)
{
	if (forced) {
		int fd = open(forced, O_RDWR | O_CLOEXEC);
		if (fd < 0) {
			fprintf(stderr, "[error] open(%s): %s\n", forced, strerror(errno));
			return -1;
		}
		if (!is_amdgpu(fd)) {
			fprintf(stderr, "[error] %s is not amdgpu\n", forced);
			close(fd);
			return -1;
		}
		snprintf(out, outsz, "%s", forced);
		return fd;
	}
	for (int i = 0; i < 16; i++) {
		char p[64];
		if (render)
			snprintf(p, sizeof p, "/dev/dri/renderD%d", 128 + i);
		else
			snprintf(p, sizeof p, "/dev/dri/card%d", i);
		int fd = open(p, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (is_amdgpu(fd)) {
			snprintf(out, outsz, "%s", p);
			return fd;
		}
		close(fd);
	}
	fprintf(stderr, "[error] no amdgpu node found in /dev/dri (%s)\n",
		render ? "renderD*" : "card*");
	return -1;
}

static void print_gpu_info(amdgpu_device_handle dev)
{
	struct drm_amdgpu_info_device di;
	memset(&di, 0, sizeof di);
	const char *name = amdgpu_get_marketing_name(dev);
	printf("[gpu] name: %s\n", name ? name : "(not in the libdrm name table)");

	int r = amdgpu_query_info(dev, AMDGPU_INFO_DEV_INFO, sizeof di, &di);
	if (r) {
		fprintf(stderr, "[warn] AMDGPU_INFO_DEV_INFO failed: %d\n", r);
		return;
	}
	printf("[gpu] device_id=0x%04x family=%u%s external_rev=0x%x chip_rev=0x%x\n",
	       di.device_id, di.family,
	       di.family == AMDGPU_FAMILY_NV ? " (NV/GFX10)" : " (WARNING: expected NV)",
	       di.external_rev, di.chip_rev);
	printf("[gpu] active_CUs=%u  SEs=%u  SH/SE=%u  wave=%u  sclk_max=%" PRIu64 " MHz\n",
	       di.cu_active_number, di.num_shader_engines,
	       di.num_shader_arrays_per_engine, di.wave_front_size,
	       (uint64_t)di.max_engine_clock / 1000); /* kHz -> MHz */
	unsigned nse = di.num_shader_engines < 4 ? di.num_shader_engines : 4;
	unsigned nsh = di.num_shader_arrays_per_engine < 4 ? di.num_shader_arrays_per_engine : 4;
	for (unsigned se = 0; se < nse; se++)
		for (unsigned sh = 0; sh < nsh; sh++)
			printf("[gpu] cu_bitmap[%u][%u] = 0x%08x (raw, as reported by the kernel)\n",
			       se, sh, di.cu_bitmap[se][sh]);
	printf("[gpu] VA: 0x%" PRIx64 " .. 0x%" PRIx64 "\n",
	       (uint64_t)di.virtual_address_offset, (uint64_t)di.virtual_address_max);
}

static void print_sensors(amdgpu_device_handle dev, const char *tag)
{
	uint32_t sclk = 0, temp = 0;
	int r1 = amdgpu_query_sensor_info(dev, AMDGPU_INFO_SENSOR_GFX_SCLK, sizeof sclk, &sclk);
	int r2 = amdgpu_query_sensor_info(dev, AMDGPU_INFO_SENSOR_GPU_TEMP, sizeof temp, &temp);
	printf("[tele:%s] sclk=", tag);
	if (r1) printf("n/a(%d)", r1); else printf("%u MHz", sclk);
	printf("  temp=");
	if (r2) printf("n/a(%d)", r2); else printf("%.1f C", temp / 1000.0); /* millidegrees */
	printf("\n");
}

/* ------------------------------------------------------------------------ */
/* Memory: BO + fixed VA + CPU mapping                                       */

static int buf_create(amdgpu_device_handle dev, uint64_t size, uint32_t heap,
		      uint64_t flags, struct gpu_buf *b)
{
	memset(b, 0, sizeof *b);
	struct amdgpu_bo_alloc_request req = {
		.alloc_size = size,
		.phys_alignment = 4096,
		.preferred_heap = heap,
		.flags = flags,
	};
	int r = amdgpu_bo_alloc(dev, &req, &b->bo);
	if (r)
		return r;
	r = amdgpu_va_range_alloc(dev, amdgpu_gpu_va_range_general, size, 4096, 0,
				  &b->va, &b->va_handle, 0);
	if (r)
		goto err_bo;
	/* amdgpu_bo_va_op ignores 'flags' and maps R|W|X (libdrm amdgpu_bo.c). */
	r = amdgpu_bo_va_op(b->bo, 0, size, b->va, 0, AMDGPU_VA_OP_MAP);
	if (r)
		goto err_va;
	r = amdgpu_bo_cpu_map(b->bo, &b->cpu);
	if (r)
		goto err_map;
	b->size = size;
	return 0;

err_map:
	amdgpu_bo_va_op(b->bo, 0, size, b->va, 0, AMDGPU_VA_OP_UNMAP);
err_va:
	amdgpu_va_range_free(b->va_handle);
err_bo:
	amdgpu_bo_free(b->bo);
	memset(b, 0, sizeof *b);
	return r;
}

static void buf_destroy(struct gpu_buf *b)
{
	if (!b->bo)
		return;
	if (b->cpu)
		amdgpu_bo_cpu_unmap(b->bo);
	amdgpu_bo_va_op(b->bo, 0, b->size, b->va, 0, AMDGPU_VA_OP_UNMAP);
	amdgpu_va_range_free(b->va_handle);
	amdgpu_bo_free(b->bo);
	memset(b, 0, sizeof *b);
}

/* Heap sizes as the kernel reports them (struct drm_amdgpu_memory_info,
 * AMDGPU_INFO_MEMORY in include/uapi/drm/amdgpu_drm.h). */
static void print_memory_info(amdgpu_device_handle dev)
{
	struct drm_amdgpu_memory_info mi;
	memset(&mi, 0, sizeof mi);
	if (!amdgpu_query_info(dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi))
		printf("[mem] vram total=%" PRIu64 " MiB usable=%" PRIu64 " MiB  cpu_visible total=%"
		       PRIu64 " MiB usable=%" PRIu64 " MiB  gtt total=%" PRIu64 " MiB\n",
		       (uint64_t)mi.vram.total_heap_size >> 20, (uint64_t)mi.vram.usable_heap_size >> 20,
		       (uint64_t)mi.cpu_accessible_vram.total_heap_size >> 20,
		       (uint64_t)mi.cpu_accessible_vram.usable_heap_size >> 20,
		       (uint64_t)mi.gtt.total_heap_size >> 20);
}

static void cpu_fill(struct gpu_buf *b, uint32_t color)
{
	volatile uint32_t *p = b->cpu;
	for (uint64_t i = 0; i < b->size / 4; i++)
		p[i] = color;
}

/* Returns the number of dwords that differ from 'expect'. */
static uint64_t cpu_verify(const struct gpu_buf *b, uint32_t expect,
			   uint64_t *first_bad, uint32_t *first_val)
{
	const volatile uint32_t *p = b->cpu;
	uint64_t bad = 0;
	for (uint64_t i = 0; i < b->size / 4; i++) {
		uint32_t v = p[i];
		if (v != expect) {
			if (!bad) {
				*first_bad = i;
				*first_val = v;
			}
			bad++;
		}
	}
	return bad;
}

/* ------------------------------------------------------------------------ */
/* PM4                                                                       */

static unsigned ib_pad(uint32_t *ib, unsigned n, unsigned pad_dw)
{
	unsigned rem = n % pad_dw;
	if (!rem)
		return n;
	unsigned fill = pad_dw - rem;
	if (fill == 1) {
		ib[n++] = PM4_NOP_PAD;
	} else {
		/* NOP with a (fill-1)-dword body -> COUNT = fill-2 ([M-CS]) */
		ib[n++] = PM4_PKT3(PM4_OP_NOP, fill - 2);
		for (unsigned i = 0; i < fill - 1; i++)
			ib[n++] = 0;
	}
	return n;
}

/* Builds the IB: N x DMA_DATA(src=immediate DATA, dst=VA via L2), CP_SYNC on the last one. */
static int build_fill_ib(uint32_t *ib, unsigned max_dw, unsigned pad_dw,
			 uint64_t dst_va, uint64_t bytes, uint32_t value)
{
	unsigned n = 0;
	if (bytes % 4)
		return -1;
	while (bytes) {
		uint32_t chunk = bytes > FILL_CHUNK_BYTES ? FILL_CHUNK_BYTES : (uint32_t)bytes;
		bool last = (bytes == chunk);
		if (n + 1 + DMA_DATA_BODY_DW + pad_dw > max_dw)
			return -1;
		ib[n++] = PM4_PKT3(PM4_OP_DMA_DATA, DMA_DATA_BODY_DW - 1);
		ib[n++] = DMA_DATA_ENGINE(DMA_DATA_ENGINE_ME) |
			  DMA_DATA_DST_SEL(DMA_DATA_DST_ADDR_L2) |
			  DMA_DATA_SRC_SEL(DMA_DATA_SRC_DATA) |
			  (last ? DMA_DATA_CP_SYNC : 0);
		ib[n++] = value;                         /* DATA */
		ib[n++] = 0;                             /* SRC_ADDR_HI (ignored with DATA) */
		ib[n++] = (uint32_t)dst_va;              /* DST_ADDR_LO */
		ib[n++] = (uint32_t)(dst_va >> 32);      /* DST_ADDR_HI */
		ib[n++] = chunk & DMA_DATA_BYTE_COUNT_MASK; /* COMMAND=0 | BYTE_COUNT */
		dst_va += chunk;
		bytes -= chunk;
	}
	return (int)ib_pad(ib, n, pad_dw);
}

/* ------------------------------------------------------------------------ */
/* KMS                                                                       */

static int kms_pick(int fd, struct kms *k)
{
	drmModeRes *res = drmModeGetResources(fd);
	if (!res) {
		fprintf(stderr, "[error] drmModeGetResources: %s (node has no KMS?)\n", strerror(errno));
		return -1;
	}
	int ret = -1;
	for (int i = 0; i < res->count_connectors && ret; i++) {
		drmModeConnector *c = drmModeGetConnector(fd, res->connectors[i]);
		if (!c)
			continue;
		if (c->connection != DRM_MODE_CONNECTED || c->count_modes == 0) {
			drmModeFreeConnector(c);
			continue;
		}
		int mi = 0;
		for (int m = 0; m < c->count_modes; m++)
			if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { mi = m; break; }

		uint32_t crtc = 0;
		if (c->encoder_id) {
			drmModeEncoder *e = drmModeGetEncoder(fd, c->encoder_id);
			if (e) { crtc = e->crtc_id; drmModeFreeEncoder(e); }
		}
		for (int j = 0; j < c->count_encoders && !crtc; j++) {
			drmModeEncoder *e = drmModeGetEncoder(fd, c->encoders[j]);
			if (!e)
				continue;
			for (int x = 0; x < res->count_crtcs; x++)
				if (e->possible_crtcs & (1u << x)) { crtc = res->crtcs[x]; break; }
			drmModeFreeEncoder(e);
		}
		if (crtc) {
			k->conn_id = c->connector_id;
			k->crtc_id = crtc;
			k->mode = c->modes[mi];
			printf("[kms] connector id=%u type=%u  crtc=%u  mode=%s %ux%u@%u\n",
			       k->conn_id, c->connector_type, crtc, k->mode.name,
			       k->mode.hdisplay, k->mode.vdisplay, k->mode.vrefresh);
			ret = 0;
		}
		drmModeFreeConnector(c);
	}
	drmModeFreeResources(res);
	if (ret)
		fprintf(stderr, "[error] no connected connector with an available CRTC\n");
	return ret;
}

static int kms_show(int fd, struct kms *k, amdgpu_bo_handle bo, uint32_t pitch)
{
	uint32_t gem = 0;
	int r = amdgpu_bo_export(bo, amdgpu_bo_handle_type_kms, &gem);
	if (r) {
		fprintf(stderr, "[error] amdgpu_bo_export(kms): %d\n", r);
		return -1;
	}
	uint32_t handles[4] = { gem }, pitches[4] = { pitch }, offsets[4] = { 0 };
	uint64_t mods[4] = { DRM_FORMAT_MOD_LINEAR };
	unsigned w = k->mode.hdisplay, h = k->mode.vdisplay;

	r = drmModeAddFB2WithModifiers(fd, w, h, DRM_FORMAT_XRGB8888, handles, pitches,
				       offsets, mods, &k->fb_id, DRM_MODE_FB_MODIFIERS);
	if (r) {
		fprintf(stderr, "[warn] AddFB2 with MOD_LINEAR failed (%s); retrying without a modifier\n",
			strerror(errno));
		r = drmModeAddFB2(fd, w, h, DRM_FORMAT_XRGB8888, handles, pitches, offsets,
				  &k->fb_id, 0);
	}
	if (r) {
		fprintf(stderr, "[error] drmModeAddFB2: %s\n", strerror(errno));
		return -1;
	}
	k->saved = drmModeGetCrtc(fd, k->crtc_id);
	r = drmModeSetCrtc(fd, k->crtc_id, k->fb_id, 0, 0, &k->conn_id, 1, &k->mode);
	if (r) {
		int e = errno;
		fprintf(stderr, "[error] drmModeSetCrtc: %s\n", strerror(e));
		if (e == EACCES || e == EPERM)
			fprintf(stderr, "        another process is DRM master (gamescope/kwin?). "
					"Stop the graphical session: sudo systemctl isolate multi-user.target\n");
		return -1;
	}
	printf("[kms] modeset OK (fb=%u, pitch=%u)\n", k->fb_id, pitch);
	return 0;
}

/* Objective display check, independent of anyone watching the monitor:
 * ask KMS which framebuffer the CRTC is scanning out right now. */
static bool kms_verify_scanout(int fd, const struct kms *k, const char *when)
{
	drmModeCrtc *c = drmModeGetCrtc(fd, k->crtc_id);
	if (!c) {
		fprintf(stderr, "[warn] scanout check (%s): drmModeGetCrtc failed: %s\n",
			when, strerror(errno));
		return false;
	}
	bool ok = c->buffer_id == k->fb_id && c->mode_valid;
	if (ok)
		printf("[kms] scanout check (%s): crtc %u shows fb %u (ours) %ux%u\n",
		       when, k->crtc_id, c->buffer_id, c->mode.hdisplay, c->mode.vdisplay);
	else
		fprintf(stderr, "[ERROR] scanout check (%s): crtc %u shows fb %u, expected %u "
				"(mode_valid=%d): another client took over the display\n",
			when, k->crtc_id, c->buffer_id, k->fb_id, c->mode_valid);
	drmModeFreeCrtc(c);
	return ok;
}

static void kms_restore(int fd, struct kms *k)
{
	if (k->saved) {
		if (k->saved->mode_valid)
			drmModeSetCrtc(fd, k->saved->crtc_id, k->saved->buffer_id,
				       k->saved->x, k->saved->y, &k->conn_id, 1, &k->saved->mode);
		drmModeFreeCrtc(k->saved);
		k->saved = NULL;
	}
	if (k->fb_id) {
		drmModeRmFB(fd, k->fb_id);
		k->fb_id = 0;
	}
}

/* ------------------------------------------------------------------------ */

static void usage(const char *argv0)
{
	printf("usage: %s [options]\n"
	       "  --no-kms          GPU only (render node), no display. Works with the graphical session running.\n"
	       "  --cpu-only        KMS only, no GPU submission.\n"
	       "  --seconds N       how long the final image stays on screen (default 5)\n"
	       "  --red-seconds N   how long the CPU red marker stays before the GPU fill (default 2)\n"
	       "  --color 0xRRGGBB  color the GPU writes (default 0x00FF00)\n"
	       "  --device PATH     force the node (/dev/dri/cardN or renderDN)\n"
	       "  --size WxH        buffer size with --no-kms (default 1920x1080)\n"
	       "  --dump-ib         print the IB in hex\n", argv0);
}

static int parse_opts(int argc, char **argv, struct opts *o)
{
	static const struct option lo[] = {
		{ "no-kms", no_argument, 0, 'n' },
		{ "cpu-only", no_argument, 0, 'c' },
		{ "seconds", required_argument, 0, 's' },
		{ "red-seconds", required_argument, 0, 'r' },
		{ "color", required_argument, 0, 'k' },
		{ "device", required_argument, 0, 'd' },
		{ "size", required_argument, 0, 'z' },
		{ "dump-ib", no_argument, 0, 'i' },
		{ "help", no_argument, 0, 'h' },
		{ 0, 0, 0, 0 },
	};
	*o = (struct opts){ .seconds = 5, .red_seconds = 2, .gpu_color = COLOR_GPU_DEFAULT,
			    .width = 1920, .height = 1080 };
	int ch;
	while ((ch = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (ch) {
		case 'n': o->no_kms = true; break;
		case 'c': o->cpu_only = true; break;
		case 's': o->seconds = atoi(optarg); break;
		case 'r': o->red_seconds = atoi(optarg); break;
		case 'k': o->gpu_color = (uint32_t)strtoul(optarg, NULL, 0) & 0x00FFFFFFu; break;
		case 'd': o->device = optarg; break;
		case 'z':
			if (sscanf(optarg, "%ux%u", &o->width, &o->height) != 2) return -1;
			break;
		case 'i': o->dump_ib = true; break;
		default: return -1;
		}
	}
	if (o->no_kms && o->cpu_only) {
		fprintf(stderr, "[error] --no-kms and --cpu-only together test nothing\n");
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct opts o;
	if (parse_opts(argc, argv, &o)) {
		usage(argv[0]);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	char node[64];
	amdgpu_device_handle dev = NULL;
	amdgpu_context_handle ctx = NULL;
	amdgpu_bo_list_handle list = NULL;
	struct gpu_buf fb = { 0 }, ib = { 0 };
	struct kms k = { 0 };
	bool kms_active = false;

	int fd = open_device(o.device, o.no_kms, node, sizeof node);
	if (fd < 0)
		return 1;
	printf("[dev] %s\n", node);

	uint32_t drm_major, drm_minor;
	int r = amdgpu_device_initialize(fd, &drm_major, &drm_minor, &dev);
	if (r) {
		fprintf(stderr, "[error] amdgpu_device_initialize: %d\n", r);
		goto out;
	}
	printf("[dev] amdgpu DRM %u.%u\n", drm_major, drm_minor);
	print_gpu_info(dev);
	print_sensors(dev, "start");

	struct drm_amdgpu_info_hw_ip gfx_ip;
	memset(&gfx_ip, 0, sizeof gfx_ip);
	r = amdgpu_query_hw_ip_info(dev, AMDGPU_HW_IP_GFX, 0, &gfx_ip);
	if (r || !gfx_ip.available_rings) {
		fprintf(stderr, "[error] GFX ring unavailable (r=%d rings=0x%x)\n", r,
			gfx_ip.available_rings);
		goto out;
	}
	unsigned pad_dw = PM4_GFX_IB_PAD_DW;
	if (gfx_ip.ib_size_alignment / 4 > pad_dw)
		pad_dw = gfx_ip.ib_size_alignment / 4;
	printf("[gfx] ip v%u.%u rings=0x%x ib_start_align=%u ib_size_align=%u -> pad=%u dw\n",
	       gfx_ip.hw_ip_version_major, gfx_ip.hw_ip_version_minor, gfx_ip.available_rings,
	       gfx_ip.ib_start_alignment, gfx_ip.ib_size_alignment, pad_dw);

	/* --- framebuffer size --- */
	unsigned w = o.width, h = o.height;
	if (!o.no_kms) {
		if (kms_pick(fd, &k))
			goto out;
		w = k.mode.hdisplay;
		h = k.mode.vdisplay;
	}
	uint32_t pitch = (uint32_t)ALIGN_UP((uint64_t)w * 4, SCANOUT_PITCH_ALIGN);
	uint64_t fb_size = ALIGN_UP((uint64_t)pitch * h, 4096);

	/* --- framebuffer in VRAM ---
	 * On the BC-250, "VRAM" is the part of the unified GDDR6 reserved for the GPU
	 * (measured on the board: 6 GiB, all of it CPU-visible).
	 * CPU_ACCESS_REQUIRED: for the CPU verification readback.
	 * No VRAM_CONTIGUOUS: userspace may not set it. It is missing from
	 * AMDGPU_GEM_CREATE_SETTABLE_MASK (drivers/gpu/drm/amd/amdgpu/amdgpu_gem.h),
	 * and amdgpu_gem_create_ioctl() returns -EINVAL for it (confirmed on the
	 * board: -22). The kernel handles contiguity itself when it pins the BO
	 * for scanout. */
	print_memory_info(dev);
	r = buf_create(dev, fb_size, AMDGPU_GEM_DOMAIN_VRAM,
		       AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED, &fb);
	if (r) {
		fprintf(stderr, "[error] framebuffer allocation: %d\n", r);
		goto out;
	}
	printf("[mem] fb %ux%u pitch=%u size=%" PRIu64 " VA=0x%" PRIx64 "\n",
	       w, h, pitch, fb_size, fb.va);

	cpu_fill(&fb, COLOR_CPU_MARKER);

	if (!o.no_kms) {
		if (kms_show(fd, &k, fb.bo, pitch))
			goto out;
		kms_active = true;
		bool shown = kms_verify_scanout(fd, &k, "after modeset");
		printf("[kms] screen should be RED now (filled by the CPU) for %d s\n",
		       o.cpu_only ? o.seconds : o.red_seconds);
		fflush(stdout);
		sleep_interruptible(o.cpu_only ? o.seconds : o.red_seconds);
		if (o.cpu_only || g_stop) {
			shown = kms_verify_scanout(fd, &k, "end of hold") && shown;
			rc = shown ? 0 : 4;
			goto out;
		}
	}

	/* --- IB in GTT (system memory visible to the GPU) --- */
	r = buf_create(dev, IB_BO_SIZE, AMDGPU_GEM_DOMAIN_GTT, 0, &ib);
	if (r) {
		fprintf(stderr, "[error] IB allocation: %d\n", r);
		goto out;
	}
	int ndw = build_fill_ib(ib.cpu, IB_BO_SIZE / 4, pad_dw, fb.va, fb.size, o.gpu_color);
	if (ndw < 0) {
		fprintf(stderr, "[error] IB does not fit in %u bytes\n", IB_BO_SIZE);
		goto out;
	}
	printf("[pm4] IB: %d dwords (%" PRIu64 " DMA_DATA packets of up to %u bytes) VA=0x%" PRIx64 "\n",
	       ndw, (fb.size + FILL_CHUNK_BYTES - 1) / FILL_CHUNK_BYTES, FILL_CHUNK_BYTES, ib.va);
	if (o.dump_ib) {
		const uint32_t *d = ib.cpu;
		for (int i = 0; i < ndw; i++)
			printf("%s%08x%s", i % 8 ? " " : "  ", d[i], i % 8 == 7 ? "\n" : "");
		if (ndw % 8)
			printf("\n");
	}

	/* --- submission --- */
	r = amdgpu_cs_ctx_create(dev, &ctx);
	if (r) {
		fprintf(stderr, "[error] amdgpu_cs_ctx_create: %d\n", r);
		goto out;
	}
	amdgpu_bo_handle bos[2] = { fb.bo, ib.bo };
	r = amdgpu_bo_list_create(dev, 2, bos, NULL, &list);
	if (r) {
		fprintf(stderr, "[error] amdgpu_bo_list_create: %d\n", r);
		goto out;
	}
	struct amdgpu_cs_ib_info ibi = { .ib_mc_address = ib.va, .size = (uint32_t)ndw };
	struct amdgpu_cs_request req = {
		.ip_type = AMDGPU_HW_IP_GFX,
		.ring = 0,
		.resources = list,
		.number_of_ibs = 1,
		.ibs = &ibi,
	};

	double t0 = now_ms();
	r = amdgpu_cs_submit(ctx, 0, &req, 1);
	double t1 = now_ms();
	if (r) {
		fprintf(stderr, "[error] amdgpu_cs_submit: %d (%s)\n", r, strerror(-r));
		if (r == -ECANCELED)
			fprintf(stderr, "        context lost: a GPU reset happened earlier. Check dmesg.\n");
		goto out;
	}

	struct amdgpu_cs_fence f = {
		.context = ctx, .ip_type = AMDGPU_HW_IP_GFX, .ip_instance = 0,
		.ring = 0, .fence = req.seq_no,
	};
	uint32_t expired = 0;
	r = amdgpu_cs_query_fence_status(&f, FENCE_TIMEOUT_NS, 0, &expired);
	double t2 = now_ms();
	if (r || !expired) {
		fprintf(stderr, "[ERROR] fence did not signal within %.0f ms (r=%d). Likely GPU hang.\n"
				"        Run: sudo dmesg | tail -50   (look for 'ring gfx timeout' / 'page fault')\n",
			FENCE_TIMEOUT_NS / 1e6, r);
		rc = 2;
		goto out;
	}
	printf("[time] submit (ioctl) = %.3f ms   submit->fence = %.3f ms   seq=%" PRIu64 "\n",
	       t1 - t0, t2 - t0, req.seq_no);
	printf("[time] (CPU wall-clock time; includes the kernel scheduler. "
	       "GPU timestamps arrive in Phase 4.)\n");
	print_sensors(dev, "post-submit");

	/* --- CPU verification --- */
	uint64_t first_bad = 0;
	uint32_t first_val = 0;
	double t3 = now_ms();
	uint64_t bad = cpu_verify(&fb, o.gpu_color, &first_bad, &first_val);
	double t4 = now_ms();
	if (bad) {
		fprintf(stderr, "[ERROR] readback: %" PRIu64 " of %" PRIu64 " dwords wrong; "
				"first at byte 0x%" PRIx64 " = 0x%08x (expected 0x%08x)\n",
			bad, fb.size / 4, first_bad * 4, first_val, o.gpu_color);
		fprintf(stderr, "        byte 0x%" PRIx64 " is in DMA_DATA packet #%" PRIu64 "\n",
			first_bad * 4, first_bad * 4 / FILL_CHUNK_BYTES);
		rc = 3;
	} else {
		printf("[ok] readback: %" PRIu64 " dwords = 0x%08x (read took %.1f ms)\n",
		       fb.size / 4, o.gpu_color, t4 - t3);
		rc = 0;
	}

	if (!o.no_kms) {
		printf("[kms] screen should be GREEN (or the requested color) for %d s. "
		       "If it stays RED with readback OK: cache/scanout coherency problem.\n",
		       o.seconds);
		fflush(stdout);
		sleep_interruptible(o.seconds);
		if (!kms_verify_scanout(fd, &k, "end of hold") && rc == 0)
			rc = 4;
	}

out:
	if (kms_active || k.fb_id)
		kms_restore(fd, &k);
	if (list)
		amdgpu_bo_list_destroy(list);
	if (ctx)
		amdgpu_cs_ctx_free(ctx);
	buf_destroy(&ib);
	buf_destroy(&fb);
	if (dev)
		amdgpu_device_deinitialize(dev);
	close(fd);
	printf("[end] exit code %d\n", rc);
	return rc;
}
