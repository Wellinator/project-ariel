/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track: the parts S4's clksw_test.c and S6's programs share
 * (research/bc250-power-telemetry-reading.md section 9). Moved out of tests/perf/clksw_test.c
 * with every function body unchanged; only "static" became "static inline" (a header: no unused-
 * function warning in a program that uses a part of it).
 *
 *   tsc()            the GPU's TSC: AMDGPU_INFO_TIMESTAMP (0x05, include/uapi/drm/amdgpu_drm.h)
 *                    through libdrm amdgpu_query_info(); the kernel (amdgpu_kms.c
 *                    amdgpu_info_ioctl) returns amdgpu_gfx_get_gpu_clock_counter(), on GC 10.1.3
 *                    SMUIO GOLDEN_TSC_COUNT_UPPER/LOWER_Cyan_Skillfish, "100MHz" by gfx_v10_0.c's
 *                    comment (TSC_TICKS_PER_MS).
 *   od_write()       one write to pp_od_clk_voltage on a fresh fd (O_WRONLY, no O_TRUNC, no
 *                    O_APPEND: sysfs stores ignore the offset);
 *   od_write_pair()  "vc 0 <MHZ> 1000\n", the clock refused outside MHZ_MIN..MHZ_MAX, the voltage
 *                    always VOLT_MV (gpu-clock-set, os/br2-external/board/arielos/rootfs-overlay/
 *                    usr/lib/arielos/gpu-clock-set; the kernel's side: v6.18 cyan_skillfish_ppt.c
 *                    cyan_skillfish_od_edit_dpm_table);
 *   od_read_vddc()   OD_VDDC read back ("OD_VDDC:" then "0: <mV>mV",
 *                    cyan_skillfish_print_clk_levels);
 *   sleep_ms(), parse_mhz() (a plain decimal integer in 1000-2000), parse_u32(), u64_at().
 *
 * Not here: struct ctx and bracket() (S4's epoch bracket). bracket() dispatches clksw.s with its
 * struct sw_args and checks the record with check_wave() and the sampler's SW_* constants, so it
 * lives with the sampler's interface in clksw_sampler.h (S6 part 6, shared with smuclk_test.c).
 */
#ifndef ARIEL_PERF_CLKSW_COMMON_H
#define ARIEL_PERF_CLKSW_COMMON_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/device.h"

#define TSC_TICKS_PER_MS 100000ull      /* 100 MHz: gfx_v10_0.c, GOLDEN_TSC "100MHz" */
#define VOLT_MV         1000u           /* the board's own voltage, the only one allowed */
#define MHZ_MIN         1000u
#define MHZ_MAX         2000u

static inline uint64_t u64_at(const uint32_t *r, unsigned i)
{
	return (uint64_t)r[i] | (uint64_t)r[i + 1] << 32;
}

/* A clock: a plain decimal integer (digits only) in 1000-2000. */
static inline bool parse_mhz(const char *s, unsigned *out)
{
	unsigned v = 0, n = 0;
	for (; s[n]; n++) {
		if (s[n] < '0' || s[n] > '9' || n >= 4)
			return false;
		v = v * 10 + (unsigned)(s[n] - '0');
	}
	if (!n || v < MHZ_MIN || v > MHZ_MAX)
		return false;
	*out = v;
	return true;
}

static inline bool parse_u32(const char *s, uint32_t *out)
{
	uint64_t v = 0;
	unsigned n = 0;
	for (; s[n]; n++) {
		if (s[n] < '0' || s[n] > '9' || n >= 10)
			return false;
		v = v * 10 + (uint64_t)(s[n] - '0');
	}
	if (!n || v > 0xFFFFFFFFull)
		return false;
	*out = (uint32_t)v;
	return true;
}

static inline int tsc(struct ariel_device *d, uint64_t *t)
{
	int r = amdgpu_query_info(d->dev, AMDGPU_INFO_TIMESTAMP, sizeof *t, t);
	if (r)
		fprintf(stderr, "[error] AMDGPU_INFO_TIMESTAMP failed (%d)\n", r);
	return r;
}

/* One write to pp_od_clk_voltage, on a fresh fd. 0 ok, -1 failed (reported). */
static inline int od_write(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "[error] open %s: %s; nothing else written\n", path, strerror(errno));
		return -1;
	}
	size_t n = strlen(s);
	ssize_t w = write(fd, s, n);
	int e = errno;
	close(fd);
	if (w != (ssize_t)n) {
		fprintf(stderr, "[error] write '%.*s' to %s failed (%s); nothing else written\n", (int)n - 1, s, path,
			w < 0 ? strerror(e) : "short write");
		return -1;
	}
	printf("[write] '%.*s' ok\n", (int)n - 1, s);
	return 0;
}

static inline int od_write_pair(const char *path, unsigned mhz)
{
	char s[32];
	if (mhz < MHZ_MIN || mhz > MHZ_MAX)   /* checked at parse time already: never another value */
		return -1;
	snprintf(s, sizeof s, "vc 0 %u %u\n", mhz, VOLT_MV);
	return od_write(path, s);
}

/* OD_VDDC read back: the line after "OD_VDDC:", "0: <mV>mV". 0 ok, -1 failed (reported). */
static inline int od_read_vddc(const char *path, uint32_t *mv)
{
	char buf[4096];
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n = fd < 0 ? -1 : read(fd, buf, sizeof buf - 1);
	if (fd >= 0)
		close(fd);
	if (n <= 0) {
		fprintf(stderr, "[error] read back %s failed\n", path);
		return -1;
	}
	buf[n] = 0;
	const char *p = strstr(buf, "OD_VDDC:\n");
	unsigned v;
	if (!p || sscanf(p + 9, "0: %umV", &v) != 1 || !v) {
		fprintf(stderr, "[error] no OD_VDDC in %s\n", path);
		return -1;
	}
	*mv = v;
	return 0;
}

static inline void sleep_ms(unsigned ms)
{
	struct timespec t = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L };
	while (nanosleep(&t, &t) && errno == EINTR)
		;
}

#endif
