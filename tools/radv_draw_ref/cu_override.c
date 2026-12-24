// SPDX-License-Identifier: MIT
/* Project Ariel - a CU map for the drm-shim's gfx1013 device, for RADV references at another CU
 * count (sdk/PROPOSAL-ngg-late-alloc.md, check 5).
 *
 * The drm-shim's device table is compiled into Mesa (docker/mesa/add_gfx1013.py adds the board's
 * 24-CU entry), and its AMDGPU_INFO_DEV_INFO answer is that entry copied whole
 * (src/amd/drm-shim/amdgpu_noop_drm_shim.c amdgpu_info_dev_info()). Rather than a second entry and an
 * image rebuild, this library goes in LD_PRELOAD before the drm-shim, lets the shim answer, and
 * replaces three fields of a DEV_INFO answer:
 *   cu_bitmap[se][sa]   from ARIEL_CU_BITMAP="b00,b01,b10,b11" (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1,
 *                       CU bits; the kernel's layout for <= 4 SEs, which Mesa reads,
 *                       common/ac_gpu_info.c:1222-1245, and from which it counts num_cu)
 *   cu_active_number    the bitmap's popcount (the kernel's cu_info->number, the sum of the same
 *                       per-SA bits: gfx_v10_0_get_cu_info())
 *   cu_ao_mask          the kernel's packing, ao_bitmap << (se * 16 + sa * 8) (gfx_v10_0.c:10168;
 *                       research/bc250-cu-count/facts.md section 2); Mesa does not read it
 * Every other field stays the board's. Without ARIEL_CU_BITMAP nothing is changed. The values the
 * board reported at 36 CUs (v4 map 0x1f,0x0f,0x1f,0x0f): active_cu_number 36, research/bc250-cu-count/board-results.md.
 *
 *   LD_PRELOAD="./cu_override.so $ARIEL_DRM_SHIM" ARIEL_CU_BITMAP=0x3ff,0xff,0x3ff,0xff ...
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <xf86drm.h>
#include <amdgpu_drm.h>

static int parse(uint32_t m[4])
{
	const char *s = getenv("ARIEL_CU_BITMAP");
	if (!s)
		return 0;
	char *e;
	for (unsigned i = 0; i < 4; i++) {
		m[i] = (uint32_t)strtoul(s, &e, 0);
		if (e == s || (i < 3 && *e != ',') || (i == 3 && *e)) {
			fprintf(stderr, "cu_override: ARIEL_CU_BITMAP \"%s\": four comma-separated masks\n",
				getenv("ARIEL_CU_BITMAP"));
			abort();
		}
		s = e + 1;
	}
	return 1;
}

int ioctl(int fd, unsigned long request, ...)
{
	static int (*next)(int, unsigned long, ...);
	va_list ap;
	va_start(ap, request);
	void *arg = va_arg(ap, void *);
	va_end(ap);
	if (!next)
		next = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
	int r = next(fd, request, arg);
	uint32_t m[4];
	if (r || request != DRM_IOCTL_AMDGPU_INFO || !arg || !parse(m))
		return r;
	struct drm_amdgpu_info *q = arg;
	if (q->query != AMDGPU_INFO_DEV_INFO || q->return_size < sizeof(struct drm_amdgpu_info_device))
		return r;
	struct drm_amdgpu_info_device *d = (void *)(uintptr_t)q->return_pointer;
	unsigned n = 0;
	uint32_t ao = 0;
	memset(d->cu_bitmap, 0, sizeof d->cu_bitmap);
	for (unsigned i = 0; i < 4; i++) {
		unsigned se = i / 2, sa = i % 2;
		d->cu_bitmap[se][sa] = m[i];
		n += (unsigned)__builtin_popcount(m[i]);
		ao |= m[i] << (se * 16 + sa * 8);
	}
	d->cu_active_number = n;
	d->cu_ao_mask = ao;
	return r;
}
