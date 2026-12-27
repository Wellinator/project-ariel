// SPDX-License-Identifier: MIT
/*
 * ArielOS - a graphics card made up for a test: a library preloaded (LD_PRELOAD) into the image's own
 * launcher where there is no GPU, in QEMU (os/image/update-screen-test.sh). Never in the image: built by
 * the test, sent into the guest's RAM.
 *
 * The launcher needs an amdgpu node to start (shell/launcher/launcher.c, ariel_device_open; sdk/src/device.c
 * open_node: "no amdgpu node found in /dev/dri"), and QEMU has none. This file stands in for the two libraries
 * between it and the kernel, libdrm and libdrm_amdgpu: every function of theirs that the launcher imports is
 * here, so none of its calls reaches a device. The launcher's program is the image's, unchanged.
 *
 * What it plays:
 *   the node      a timerfd given in ARIEL_DISPLAY_FD (sdk/include/ariel/device.h: the display fd that the SDK
 *                 takes in place of /dev/dri), whose driver is called "amdgpu"
 *   memory        each buffer is ordinary memory; its GPU address is one that nothing else has
 *   a submission  no command is run, but the fences are written: each RELEASE_MEM packet's value at its address
 *                 (layout: sdk/src/cmdbuf.c ariel_cmd_release_mem). NOTHING IS DRAWN: the buffers stay black, and
 *                 the launcher's own check of each frame says so in its log ("first wrong sample")
 *   the screen    one connected monitor of 1920x1080 at 60 Hz, a primary and an overlay plane, atomic commits;
 *                 a flip ends at the next 1/60 s, its event comes through the fd; a second one before that is EBUSY
 * What is not there answers with an error, and is said once on stderr ("made-up-card: ...").
 *
 * The values are the board's where the repository records them (24 CUs = 2 SE x 2 SA x 6, GFX IP 10:
 * docs/BOARD-FACTS/machine-and-clock.md; the addresses' form: sdk/include/ariel/heap.h); ids, sizes of memory
 * and the monitor are made up, and prove nothing about the board.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include <amdgpu.h>
#include <amdgpu_drm.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/pm4.h"

#define FRAME_NS 16666667ull
enum { CONN = 11, ENC, CRTC, PRIMARY, OVERLAY, BLOB, PROP0 = 100 };

static int card = -1;

/* Before the launcher's main. LD_PRELOAD goes: the programs that it starts run as they are. */
__attribute__((constructor)) static void begin(void)
{
	char n[16];
	unsetenv("LD_PRELOAD");
	card = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
	snprintf(n, sizeof n, "%d", card);
	setenv(ARIEL_DISPLAY_FD_ENV, n, 1);
	fprintf(stderr, "made-up-card: a test's card, nothing is drawn (fd %d)\n", card);
}

static int absent(const char *what)
{
	fprintf(stderr, "made-up-card: %s is not played\n", what);
	return -EOPNOTSUPP;
}

static void *get(size_t n)
{
	void *p = calloc(1, n);
	if (!p)
		abort();
	return p;
}

static uint64_t now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* ---- memory ---- */

struct amdgpu_bo { uint8_t *cpu; uint64_t size; uint32_t kms; };
#define MAPS 256
static struct map { uint64_t va, size; uint8_t *cpu; } maps[MAPS];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

int amdgpu_bo_alloc(amdgpu_device_handle dev, struct amdgpu_bo_alloc_request *q, amdgpu_bo_handle *out)
{
	static uint32_t kms;
	(void)dev;
	struct amdgpu_bo *b = get(sizeof *b);
	b->size = (q->alloc_size + 4095) & ~4095ull;
	b->cpu = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (b->cpu == MAP_FAILED) {
		free(b);
		return -ENOMEM;
	}
	b->kms = __atomic_add_fetch(&kms, 1, __ATOMIC_RELAXED);
	*out = b;
	return 0;
}
int amdgpu_bo_free(amdgpu_bo_handle b)
{
	munmap(b->cpu, b->size);
	free(b);
	return 0;
}
int amdgpu_bo_cpu_map(amdgpu_bo_handle b, void **cpu) { *cpu = b->cpu; return 0; }
int amdgpu_bo_cpu_unmap(amdgpu_bo_handle b) { (void)b; return 0; }
int amdgpu_bo_export(amdgpu_bo_handle b, enum amdgpu_bo_handle_type type, uint32_t *out)
{
	if (type != amdgpu_bo_handle_type_kms)
		return absent("amdgpu_bo_export but for KMS");
	*out = b->kms;
	return 0;
}
int amdgpu_bo_list_create(amdgpu_device_handle dev, uint32_t n, amdgpu_bo_handle *bos, uint8_t *prio, amdgpu_bo_list_handle *out)
{
	(void)dev, (void)n, (void)bos, (void)prio;
	*out = get(1);
	return 0;
}
int amdgpu_bo_list_destroy(amdgpu_bo_list_handle l) { free(l); return 0; }

int amdgpu_va_range_alloc(amdgpu_device_handle dev, enum amdgpu_gpu_va_range type, uint64_t size, uint64_t align,
                          uint64_t required, uint64_t *va, amdgpu_va_handle *out, uint64_t flags)
{
	static uint64_t next[2] = { 0x100000000ull, 0xffff800000000000ull };    /* heap.h: low, and the 32-bit window */
	(void)dev, (void)type;
	if (required)
		return absent("a GPU address asked for by its value");
	uint64_t *const n = &next[(flags & AMDGPU_VA_RANGE_32_BIT) != 0];
	pthread_mutex_lock(&mu);
	align = align > 4096 ? align : 4096;
	*va = (*n + align - 1) & ~(align - 1);
	*n = *va + size;
	pthread_mutex_unlock(&mu);
	*out = get(1);
	return 0;
}
int amdgpu_va_range_free(amdgpu_va_handle h) { free(h); return 0; }

int amdgpu_bo_va_op(amdgpu_bo_handle b, uint64_t offset, uint64_t size, uint64_t va, uint64_t flags, uint32_t op)
{
	int r = -ENOSPC;
	(void)flags;
	pthread_mutex_lock(&mu);
	for (unsigned i = 0; i < MAPS && r; i++) {
		if (op == AMDGPU_VA_OP_MAP && !maps[i].size) {
			maps[i] = (struct map){ va, size, b->cpu + offset };
			r = 0;
		} else if (op == AMDGPU_VA_OP_UNMAP && maps[i].size && maps[i].va == va) {
			maps[i].size = 0;
			r = 0;
		}
	}
	pthread_mutex_unlock(&mu);
	return r;
}

/* the memory at a GPU address, NULL when n bytes there are not all one buffer's */
static uint8_t *at(uint64_t va, uint64_t n)
{
	uint8_t *p = NULL;
	pthread_mutex_lock(&mu);
	for (unsigned i = 0; i < MAPS && !p; i++)
		if (maps[i].size >= n && va >= maps[i].va && va - maps[i].va <= maps[i].size - n)
			p = maps[i].cpu + (va - maps[i].va);
	pthread_mutex_unlock(&mu);
	return p;
}

/* ---- the GPU ---- */

int amdgpu_device_initialize(int fd, uint32_t *major, uint32_t *minor, amdgpu_device_handle *out)
{
	if (fd != card)
		return -ENODEV;
	*major = 3;
	*minor = 0;
	*out = get(1);
	return 0;
}
int amdgpu_device_deinitialize(amdgpu_device_handle d) { free(d); return 0; }
const char *amdgpu_get_marketing_name(amdgpu_device_handle d) { (void)d; return "Made-up card (test)"; }
int amdgpu_cs_ctx_create(amdgpu_device_handle d, amdgpu_context_handle *out) { (void)d; *out = get(1); return 0; }
int amdgpu_cs_ctx_free(amdgpu_context_handle c) { free(c); return 0; }

int amdgpu_query_info(amdgpu_device_handle d, unsigned id, unsigned size, void *value)
{
	(void)d;
	memset(value, 0, size);
	if (id == AMDGPU_INFO_DEV_INFO) {
		struct drm_amdgpu_info_device i = { .family = AMDGPU_FAMILY_NV, .num_shader_engines = 2,
		                                    .num_shader_arrays_per_engine = 2, .cu_active_number = 24, .num_rb_pipes = 8,
		                                    .gpu_counter_freq = 100000 };
		for (unsigned k = 0; k < 4; k++)
			i.cu_bitmap[k / 2][k % 2] = 0x3f;
		memcpy(value, &i, size < sizeof i ? size : sizeof i);
		return 0;
	}
	if (id == AMDGPU_INFO_MEMORY) {
		struct drm_amdgpu_memory_info m = { 0 };
		m.vram.total_heap_size = m.vram.usable_heap_size = 1ull << 30;
		m.cpu_accessible_vram = m.gtt = m.vram;
		memcpy(value, &m, size < sizeof m ? size : sizeof m);
		return 0;
	}
	return absent("an AMDGPU_INFO query");
}
int amdgpu_query_hw_ip_info(amdgpu_device_handle d, unsigned type, unsigned instance, struct drm_amdgpu_info_hw_ip *out)
{
	(void)d, (void)instance;
	memset(out, 0, sizeof *out);
	if (type != AMDGPU_HW_IP_GFX)
		return 0;
	out->hw_ip_version_major = 10;
	out->ib_start_alignment = out->ib_size_alignment = 32;
	out->available_rings = 1;
	return 0;
}
int amdgpu_query_sw_info(amdgpu_device_handle d, enum amdgpu_sw_info info, void *value)
{
	(void)d;
	if (info != amdgpu_sw_info_address32_hi)
		return absent("an amdgpu_query_sw_info query");
	*(uint32_t *)value = 0xffff8000u;
	return 0;
}

/* One command buffer: walked packet by packet for its fences. A dword that is no packet is a broken buffer. */
static int run_ib(uint64_t va, uint32_t dw)
{
	const uint32_t *ib = (const uint32_t *)at(va, 4ull * dw);
	if (!ib)
		return -EINVAL;
	for (uint32_t i = 0; i < dw;) {
		const uint32_t h = ib[i], body = ((h >> 16) & 0x3fffu) + 1;
		if (h == PM4_NOP_PAD) {
			i++;
			continue;
		}
		if (h >> 30 != 3 || body >= dw - i)
			return -EINVAL;
		if (((h >> 8) & 0xffu) == PM4_OP_RELEASE_MEM) {
			const uint32_t *const p = ib + i;
			const unsigned sel = p[2] >> 29, n = sel == 1 ? 4 : 8;  /* DATA_SEL: 1 32 bits, 2 64 bits, 3 the clock */
			const uint64_t to = p[3] | (uint64_t)p[4] << 32;
			const uint64_t v = sel == 3 ? now() / 10 : p[5] | (uint64_t)p[6] << 32;
			uint8_t *const m = at(to, n);
			if (sel && !m)
				return -EFAULT;
			if (sel)
				memcpy(m, &v, n);
		}
		i += 1 + body;
	}
	return 0;
}

int amdgpu_cs_submit(amdgpu_context_handle c, uint64_t flags, struct amdgpu_cs_request *q, uint32_t n)
{
	static uint64_t seq;
	(void)c, (void)flags;
	for (uint32_t i = 0; i < n; i++) {
		for (uint32_t k = 0; k < q[i].number_of_ibs; k++) {
			const int r = run_ib(q[i].ibs[k].ib_mc_address, q[i].ibs[k].size);
			if (r) {
				fprintf(stderr, "made-up-card: a command buffer refused: %s\n", strerror(-r));
				return r;
			}
		}
		q[i].seq_no = __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED);
	}
	return 0;
}
int amdgpu_cs_query_fence_status(struct amdgpu_cs_fence *f, uint64_t timeout, uint64_t flags, uint32_t *expired)
{
	(void)f, (void)timeout, (void)flags;
	*expired = 1;
	return 0;
}

/* ---- the screen ---- */

static const drmModeModeInfo mode = { .clock = 148500, .hdisplay = 1920, .hsync_start = 2008, .hsync_end = 2052, .htotal = 2200,
                                      .vdisplay = 1080, .vsync_start = 1084, .vsync_end = 1089, .vtotal = 1125, .vrefresh = 60,
                                      .type = DRM_MODE_TYPE_PREFERRED | DRM_MODE_TYPE_DRIVER, .name = "1920x1080" };
static const char *const prop_name[] = { "type", "FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y",
                                         "CRTC_W", "CRTC_H", "MODE_ID", "ACTIVE" };
enum { P_TYPE, P_FB, P_CRTC, P_CRTC_H = 10, P_MODE, P_ACTIVE, P_N };
static uint32_t shown;          /* the primary plane's framebuffer, 0 before the modeset */
static bool active, flipping;
static void *flip_user;
static unsigned vblanks;

drmVersionPtr drmGetVersion(int fd)
{
	if (fd != card)
		return NULL;
	drmVersionPtr v = get(sizeof *v);
	v->name = strdup("amdgpu");
	return v;
}
void drmFreeVersion(drmVersionPtr v)
{
	if (v)
		free(v->name);
	free(v);
}
char *drmGetDeviceNameFromFd2(int fd) { (void)fd; return NULL; }
int drmGetCap(int fd, uint64_t cap, uint64_t *value)
{
	(void)fd;
	*value = cap == DRM_CAP_TIMESTAMP_MONOTONIC;
	return *value ? 0 : -EINVAL;
}
int drmSetClientCap(int fd, uint64_t cap, uint64_t value) { (void)fd, (void)cap, (void)value; return 0; }

/* each answer is one block of memory, its arrays behind it: one free() each */
#define FREE(name, type) void name(type p) { free(p); }
FREE(drmModeFreeResources, drmModeResPtr)
FREE(drmModeFreeConnector, drmModeConnectorPtr)
FREE(drmModeFreeEncoder, drmModeEncoderPtr)
FREE(drmModeFreeCrtc, drmModeCrtcPtr)
FREE(drmModeFreePlane, drmModePlanePtr)
FREE(drmModeFreePlaneResources, drmModePlaneResPtr)
FREE(drmModeFreeProperty, drmModePropertyPtr)
FREE(drmModeFreeObjectProperties, drmModeObjectPropertiesPtr)

drmModeResPtr drmModeGetResources(int fd)
{
	(void)fd;
	struct { drmModeRes r; uint32_t id[3]; } *a = get(sizeof *a);
	a->id[0] = CRTC;
	a->id[1] = CONN;
	a->id[2] = ENC;
	a->r.count_crtcs = a->r.count_connectors = a->r.count_encoders = 1;
	a->r.crtcs = &a->id[0];
	a->r.connectors = &a->id[1];
	a->r.encoders = &a->id[2];
	a->r.max_width = a->r.max_height = 16384;
	return &a->r;
}
drmModeConnectorPtr drmModeGetConnector(int fd, uint32_t id)
{
	(void)fd;
	if (id != CONN)
		return NULL;
	struct { drmModeConnector c; drmModeModeInfo m; uint32_t enc; } *a = get(sizeof *a);
	a->m = mode;
	a->enc = ENC;
	a->c.connector_id = CONN;
	a->c.encoder_id = ENC;
	a->c.connector_type = DRM_MODE_CONNECTOR_DisplayPort;
	a->c.connector_type_id = 1;
	a->c.connection = DRM_MODE_CONNECTED;
	a->c.count_modes = a->c.count_encoders = 1;
	a->c.modes = &a->m;
	a->c.encoders = &a->enc;
	return &a->c;
}
drmModeConnectorPtr drmModeGetConnectorCurrent(int fd, uint32_t id) { return drmModeGetConnector(fd, id); }
const char *drmModeGetConnectorTypeName(uint32_t type) { return type == DRM_MODE_CONNECTOR_DisplayPort ? "DP" : NULL; }
drmModeEncoderPtr drmModeGetEncoder(int fd, uint32_t id)
{
	(void)fd;
	if (id != ENC)
		return NULL;
	drmModeEncoderPtr e = get(sizeof *e);
	e->encoder_id = ENC;
	e->crtc_id = CRTC;
	e->possible_crtcs = 1;
	return e;
}
drmModeCrtcPtr drmModeGetCrtc(int fd, uint32_t id)
{
	(void)fd;
	if (id != CRTC)
		return NULL;
	drmModeCrtcPtr c = get(sizeof *c);
	c->crtc_id = CRTC;
	c->buffer_id = shown;
	c->mode_valid = active;
	c->mode = mode;
	c->width = mode.hdisplay;
	c->height = mode.vdisplay;
	return c;
}
drmModePlaneResPtr drmModeGetPlaneResources(int fd)
{
	(void)fd;
	struct { drmModePlaneRes r; uint32_t id[2]; } *a = get(sizeof *a);
	a->id[0] = PRIMARY;
	a->id[1] = OVERLAY;
	a->r.count_planes = 2;
	a->r.planes = a->id;
	return &a->r;
}
drmModePlanePtr drmModeGetPlane(int fd, uint32_t id)
{
	(void)fd;
	if (id != PRIMARY && id != OVERLAY)
		return NULL;
	drmModePlanePtr p = get(sizeof *p);
	p->plane_id = id;
	p->possible_crtcs = 1;
	return p;
}

/* object `id` has property p */
static bool has(uint32_t id, unsigned p)
{
	return id == PRIMARY || id == OVERLAY ? p <= P_CRTC_H : id == CRTC ? p == P_MODE || p == P_ACTIVE : id == CONN && p == P_CRTC;
}
drmModeObjectPropertiesPtr drmModeObjectGetProperties(int fd, uint32_t id, uint32_t type)
{
	(void)fd, (void)type;
	struct { drmModeObjectProperties o; uint32_t id[P_N]; uint64_t v[P_N]; } *a = get(sizeof *a);
	a->o.props = a->id;
	a->o.prop_values = a->v;
	for (unsigned p = 0; p < P_N; p++)
		if (has(id, p)) {
			a->v[a->o.count_props] = p != P_TYPE ? 0 : id == PRIMARY ? DRM_PLANE_TYPE_PRIMARY : DRM_PLANE_TYPE_OVERLAY;
			a->id[a->o.count_props++] = PROP0 + p;
		}
	return &a->o;
}
drmModePropertyPtr drmModeGetProperty(int fd, uint32_t id)
{
	(void)fd;
	if (id < PROP0 || id >= PROP0 + P_N)
		return NULL;
	drmModePropertyPtr p = get(sizeof *p);
	p->prop_id = id;
	snprintf(p->name, sizeof p->name, "%s", prop_name[id - PROP0]);
	return p;
}
int drmModeCreatePropertyBlob(int fd, const void *data, size_t n, uint32_t *id) { (void)fd, (void)data, (void)n; *id = BLOB; return 0; }
int drmModeDestroyPropertyBlob(int fd, uint32_t id) { (void)fd, (void)id; return 0; }

#define FBS 32
static uint32_t fbs[FBS], fb_last;
static bool fb_there(uint64_t id)
{
	for (unsigned i = 0; i < FBS; i++)
		if (id && fbs[i] == id)
			return true;
	return false;
}
int drmModeAddFB2WithModifiers(int fd, uint32_t w, uint32_t h, uint32_t format, const uint32_t handles[4], const uint32_t pitches[4],
                               const uint32_t offsets[4], const uint64_t mods[4], uint32_t *id, uint32_t flags)
{
	(void)fd, (void)w, (void)h, (void)format, (void)handles, (void)pitches, (void)offsets, (void)mods, (void)flags;
	for (unsigned i = 0; i < FBS; i++)
		if (!fbs[i]) {
			*id = fbs[i] = 1000 + ++fb_last;
			return 0;
		}
	errno = ENOSPC;
	return -ENOSPC;
}
int drmModeRmFB(int fd, uint32_t id)
{
	(void)fd;
	for (unsigned i = 0; i < FBS; i++)
		if (fbs[i] == id)
			fbs[i] = 0;
	return 0;
}

struct _drmModeAtomicReq { unsigned n; bool full; struct { uint32_t obj, prop; uint64_t v; } p[64]; };
drmModeAtomicReqPtr drmModeAtomicAlloc(void) { return get(sizeof(struct _drmModeAtomicReq)); }
void drmModeAtomicFree(drmModeAtomicReqPtr q) { free(q); }
int drmModeAtomicAddProperty(drmModeAtomicReqPtr q, uint32_t obj, uint32_t prop, uint64_t v)
{
	if (q->n == 64) {
		q->full = true;
		return -ENOMEM;
	}
	q->p[q->n].obj = obj;
	q->p[q->n].prop = prop;
	q->p[q->n].v = v;
	return (int)++q->n;
}
int drmModeAtomicCommit(int fd, drmModeAtomicReqPtr q, uint32_t flags, void *user)
{
	uint32_t fb = shown;
	bool on = active, bad = fd != card || q->full;
	for (unsigned i = 0; i < q->n; i++) {
		const unsigned p = q->p[i].prop - PROP0;
		if (p >= P_N || !has(q->p[i].obj, p) || (p == P_FB && q->p[i].v && !fb_there(q->p[i].v)))
			bad = true;
		else if (p == P_FB && q->p[i].obj == PRIMARY)
			fb = (uint32_t)q->p[i].v;
		else if (p == P_ACTIVE)
			on = q->p[i].v != 0;
	}
	if (on != active && !(flags & DRM_MODE_ATOMIC_ALLOW_MODESET))
		bad = true;
	if (bad || flipping) {
		errno = bad ? EINVAL : EBUSY;
		return -errno;
	}
	if (flags & DRM_MODE_ATOMIC_TEST_ONLY)
		return 0;
	shown = fb;
	active = on;
	if (flags & DRM_MODE_PAGE_FLIP_EVENT) {
		const uint64_t t = (now() / FRAME_NS + 1) * FRAME_NS;
		const struct itimerspec s = { .it_value = { (time_t)(t / 1000000000ull), (long)(t % 1000000000ull) } };
		flipping = true;
		flip_user = user;
		timerfd_settime(card, TFD_TIMER_ABSTIME, &s, NULL);
	}
	return 0;
}
int drmHandleEvent(int fd, drmEventContextPtr ev)
{
	uint64_t n;
	if (fd != card || read(fd, &n, sizeof n) != sizeof n || !flipping)
		return 0;
	const uint64_t t = now();
	flipping = false;
	ev->page_flip_handler2(fd, ++vblanks, (unsigned)(t / 1000000000ull), (unsigned)(t % 1000000000ull / 1000), CRTC, flip_user);
	return 0;
}

/* A title's screen, and the paths that a placed display does not take */
int drmModeCreateLease(int fd, const uint32_t *objects, int n, int flags, uint32_t *lessee)
{
	(void)fd, (void)objects, (void)n, (void)flags, (void)lessee;
	return absent("a lease (a title's screen)");
}
int drmModeRevokeLease(int fd, uint32_t lessee) { (void)fd, (void)lessee; return absent("a lease (a title's screen)"); }
int drmModePageFlip(int fd, uint32_t crtc, uint32_t fb, uint32_t flags, void *user)
{
	(void)fd, (void)crtc, (void)fb, (void)flags, (void)user;
	return absent("drmModePageFlip");
}
int drmModeSetCrtc(int fd, uint32_t crtc, uint32_t fb, uint32_t x, uint32_t y, uint32_t *conn, int n, drmModeModeInfoPtr m)
{
	(void)fd, (void)crtc, (void)fb, (void)x, (void)y, (void)conn, (void)n, (void)m;
	return absent("drmModeSetCrtc");
}
int drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle) { (void)fd, (void)flags, (void)handle; return absent("drmSyncobjCreate"); }
int drmSyncobjDestroy(int fd, uint32_t handle) { (void)fd, (void)handle; return 0; }
int drmSyncobjExportSyncFile(int fd, uint32_t handle, int *out) { (void)fd, (void)handle, (void)out; return absent("drmSyncobjExportSyncFile"); }
