// SPDX-License-Identifier: MIT
/* Project Ariel SDK - device. See ariel/device.h. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>

#include "ariel/device.h"
#include "ariel/pm4.h"

uint64_t ariel_now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static bool is_amdgpu(int fd)
{
	drmVersionPtr v = drmGetVersion(fd);
	bool ok = v && v->name && strcmp(v->name, "amdgpu") == 0;
	if (v)
		drmFreeVersion(v);
	return ok;
}

int ariel_display_fd_from_env(void)
{
	const char *s = getenv(ARIEL_DISPLAY_FD_ENV);
	if (!s)
		return -2;
	if (!*s || strlen(s) > 9)
		return -1;
	int fd = 0;
	for (const char *p = s; *p; p++) {
		if (*p < '0' || *p > '9')
			return -1;
		fd = fd * 10 + (*p - '0');
	}
	if (fd < 3 || fcntl(fd, F_GETFD) < 0)
		return -1;
	return fd;
}

static int open_node(const char *forced, bool render, char *out, size_t outsz)
{
	if (!forced && !render) {               /* the system's display (PROPOSAL-title-launch 2A) */
		const int fd = ariel_display_fd_from_env();
		if (fd == -1) {
			fprintf(stderr, "[error] %s=\"%s\" is not an open fd (the launcher's lease)\n",
				ARIEL_DISPLAY_FD_ENV, getenv(ARIEL_DISPLAY_FD_ENV));
			return -1;
		}
		if (fd >= 0) {
			unsetenv(ARIEL_DISPLAY_FD_ENV);
			fcntl(fd, F_SETFD, FD_CLOEXEC);
			if (!is_amdgpu(fd)) {
				fprintf(stderr, "[error] %s=%d is not an amdgpu device\n", ARIEL_DISPLAY_FD_ENV, fd);
				close(fd);
				return -1;
			}
			snprintf(out, outsz, "fd %d from %s (the launcher's lease)", fd, ARIEL_DISPLAY_FD_ENV);
			return fd;
		}
	}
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
	fprintf(stderr, "[error] no amdgpu node found in /dev/dri (%s)\n", render ? "renderD*" : "card*");
	return -1;
}

int ariel_device_open(struct ariel_device *d, const char *forced, bool render)
{
	memset(d, 0, sizeof *d);
	d->fd = open_node(forced, render, d->node, sizeof d->node);
	if (d->fd < 0)
		return -1;

	uint32_t major, minor;
	int r = amdgpu_device_initialize(d->fd, &major, &minor, &d->dev);
	if (r) {
		fprintf(stderr, "[error] amdgpu_device_initialize: %d\n", r);
		goto fail;
	}
	r = amdgpu_query_info(d->dev, AMDGPU_INFO_DEV_INFO, sizeof d->info, &d->info);
	if (r) {
		fprintf(stderr, "[error] AMDGPU_INFO_DEV_INFO: %d\n", r);
		goto fail;
	}
	r = amdgpu_query_hw_ip_info(d->dev, AMDGPU_HW_IP_GFX, 0, &d->gfx_ip);
	if (r || !d->gfx_ip.available_rings) {
		fprintf(stderr, "[error] GFX ring unavailable (r=%d rings=0x%x)\n", r,
			d->gfx_ip.available_rings);
		goto fail;
	}
	d->ib_pad_dw = PM4_GFX_IB_PAD_DW;
	if (d->gfx_ip.ib_size_alignment / 4 > d->ib_pad_dw)
		d->ib_pad_dw = d->gfx_ip.ib_size_alignment / 4;
	/* [L-SW] the high 32 bits of the 32-bit VA window (resource tables, desc.h) */
	r = amdgpu_query_sw_info(d->dev, amdgpu_sw_info_address32_hi, &d->address32_hi);
	if (r) {
		fprintf(stderr, "[error] amdgpu_query_sw_info(address32_hi): %d\n", r);
		goto fail;
	}
	r = amdgpu_cs_ctx_create(d->dev, &d->ctx);
	if (r) {
		fprintf(stderr, "[error] amdgpu_cs_ctx_create: %d\n", r);
		goto fail;
	}
	return 0;
fail:
	ariel_device_close(d);
	return -1;
}

void ariel_device_close(struct ariel_device *d)
{
	if (d->ctx)
		amdgpu_cs_ctx_free(d->ctx);
	if (d->dev)
		amdgpu_device_deinitialize(d->dev);
	if (d->fd > 0)
		close(d->fd);
	memset(d, 0, sizeof *d);
}

void ariel_device_print(const struct ariel_device *d)
{
	const char *name = amdgpu_get_marketing_name(d->dev);
	printf("[dev] %s\n", d->node);
	printf("[gpu] name: %s\n", name ? name : "(not in the libdrm name table)");
	printf("[gpu] device_id=0x%04x family=%u%s active_CUs=%u SEs=%u SH/SE=%u\n",
	       d->info.device_id, d->info.family,
	       d->info.family == AMDGPU_FAMILY_NV ? " (NV/GFX10)" : " (WARNING: expected NV)",
	       d->info.cu_active_number, d->info.num_shader_engines,
	       d->info.num_shader_arrays_per_engine);
	printf("[gfx] ip v%u.%u ib_pad=%u dw\n", d->gfx_ip.hw_ip_version_major,
	       d->gfx_ip.hw_ip_version_minor, d->ib_pad_dw);
	printf("[vm] address32_hi=0x%08x (32-bit VA window for resource tables)\n", d->address32_hi);
	struct drm_amdgpu_memory_info mi;
	memset(&mi, 0, sizeof mi);
	if (!amdgpu_query_info(d->dev, AMDGPU_INFO_MEMORY, sizeof mi, &mi))
		printf("[mem] vram usable=%" PRIu64 " MiB (cpu_visible %" PRIu64 " MiB)  gtt usable=%" PRIu64 " MiB\n",
		       (uint64_t)mi.vram.usable_heap_size >> 20,
		       (uint64_t)mi.cpu_accessible_vram.usable_heap_size >> 20,
		       (uint64_t)mi.gtt.usable_heap_size >> 20);
}

int ariel_submit_gfx(struct ariel_device *d, uint64_t ib_va, unsigned ib_dw,
		     amdgpu_bo_list_handle list, uint64_t *seq)
{
	struct amdgpu_cs_ib_info ib = { .ib_mc_address = ib_va, .size = ib_dw };
	struct amdgpu_cs_request req = {
		.ip_type = AMDGPU_HW_IP_GFX,
		.ring = 0,
		.resources = list,          /* NULL is allowed: libdrm amdgpu_cs.c */
		.number_of_ibs = 1,
		.ibs = &ib,
	};
	int r = amdgpu_cs_submit(d->ctx, 0, &req, 1);
	if (r) {
		fprintf(stderr, "[error] amdgpu_cs_submit: %d (%s)\n", r, strerror(-r));
		if (r == -ECANCELED)
			fprintf(stderr, "        context lost: a GPU reset happened earlier. Check dmesg.\n");
		return r;
	}
	*seq = req.seq_no;
	return 0;
}

int ariel_wait_gfx(struct ariel_device *d, uint64_t seq, uint64_t timeout_ns)
{
	struct amdgpu_cs_fence f = {
		.context = d->ctx, .ip_type = AMDGPU_HW_IP_GFX, .ip_instance = 0,
		.ring = 0, .fence = seq,
	};
	uint32_t expired = 0;
	int r = amdgpu_cs_query_fence_status(&f, timeout_ns, 0, &expired);
	if (r)
		return r;
	return expired ? 0 : 1;
}
