/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - device: open the GPU, query it, submit IBs, wait.
 *
 * API sources: libdrm amdgpu/amdgpu.h, include/uapi/drm/amdgpu_drm.h.
 *   [L-SW]  libdrm 2.4.124 amdgpu/amdgpu_device.c amdgpu_query_sw_info(address32_hi);
 *           amdgpu/amdgpu_vamgr.c amdgpu_va_range_alloc2(): AMDGPU_VA_RANGE_HIGH |
 *           AMDGPU_VA_RANGE_32_BIT picks vamgr_high_32 (RADV's flags for descriptor memory,
 *           mesa radv_amdgpu_bo.c)
 */
#ifndef ARIEL_DEVICE_H
#define ARIEL_DEVICE_H

#include <stdbool.h>
#include <stdint.h>
#include <amdgpu.h>
#include <amdgpu_drm.h>

struct ariel_device {
	int fd;
	char node[64];
	amdgpu_device_handle dev;
	amdgpu_context_handle ctx;
	struct drm_amdgpu_info_device info;
	struct drm_amdgpu_info_hw_ip gfx_ip;
	unsigned ib_pad_dw;     /* GFX IB size padding, in dwords */
	/* High 32 bits of every VA in the 32-bit window (ariel_heap_create_va32()): shaders build a
	 * resource table's 64-bit address from one 32-bit user SGPR and this constant. libdrm
	 * amdgpu_device.c amdgpu_query_sw_info(): the high 32-bit range's when it exists [L-SW]. */
	uint32_t address32_hi;
};

/* Opens the first amdgpu node (render node if 'render', else primary/card
 * node for KMS), or 'forced' if given. Creates one GPU context. 0 on success.
 *
 * The display the system gives a title (sdk/PROPOSAL-title-launch.md, 2A): when
 * ARIEL_DISPLAY_FD is set, ariel_device_open(d, NULL, false) takes that inherited fd (a DRM
 * lease from the launcher, which holds the master) instead of scanning /dev/dri. It marks the
 * fd close-on-exec and unsets the variable, so the title's own children do not inherit it. An
 * invalid value fails; it never falls back to /dev/dri. Unset, the device is opened as before
 * (a title run by hand). */
#define ARIEL_DISPLAY_FD_ENV "ARIEL_DISPLAY_FD"
int  ariel_device_open(struct ariel_device *d, const char *forced, bool render);
/* The variable, parsed: -2 unset, -1 invalid (not a plain decimal >= 3, or not an open fd),
 * else the fd. Public for tests. */
int  ariel_display_fd_from_env(void);
void ariel_device_close(struct ariel_device *d);
/* Prints [dev]/[gpu]/[gfx]/[mem] lines (the test bench extracts them). */
void ariel_device_print(const struct ariel_device *d);

/* Submits one IB on GFX ring 0. 'list' may be NULL when every BO the IB
 * touches was created VM_ALWAYS_VALID (see heap.h). Returns 0 and the fence
 * sequence number in *seq. */
int  ariel_submit_gfx(struct ariel_device *d, uint64_t ib_va, unsigned ib_dw,
		      amdgpu_bo_list_handle list, uint64_t *seq);
/* Waits for a GFX fence. Returns 0 if it signaled, 1 on timeout, <0 on error. */
int  ariel_wait_gfx(struct ariel_device *d, uint64_t seq, uint64_t timeout_ns);

/* Monotonic clock helpers. */
uint64_t ariel_now_ns(void);

/* GPU counter ticks (ariel_cmd_write_timestamp(), cmdbuf.h) to nanoseconds. The counter runs at
 * info.gpu_counter_freq kHz (libdrm amdgpu_query_info(AMDGPU_INFO_DEV_INFO); mesa ac_gpu_info.c
 * takes it as clock_crystal_freq). Split into whole milliseconds and the rest so ticks * 1e6
 * cannot overflow (at 100 MHz it would after about two days). 0 when the frequency is unknown. */
static inline uint64_t ariel_ticks_to_ns(uint64_t ticks, uint32_t khz)
{
	if (!khz)
		return 0;
	return ticks / khz * 1000000ull + ticks % khz * 1000000ull / khz;
}
static inline uint64_t ariel_gpu_ticks_to_ns(const struct ariel_device *d, uint64_t ticks)
{
	return ariel_ticks_to_ns(ticks, d->info.gpu_counter_freq);
}

#endif /* ARIEL_DEVICE_H */
