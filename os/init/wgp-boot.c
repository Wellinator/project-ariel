// SPDX-License-Identifier: MIT
/*
 * ArielOS - wgp-boot: amdgpu loaded with the user's WGP map, and the map's gates
 * (sdk/PROPOSAL-cu-map-boot.md, amendment 1, approved 2026-12-14). The logic is os/init/wgp_boot.h
 * (shared with its host test, system/test_wgp_boot.c); the decision is system/libs/wgp_var.h's.
 * Built by the package ariel-init, installed as /usr/lib/arielos/wgp-boot.
 *
 *   wgp-boot boot [--no-data]   the bring-up's step, right after the data step: decides, writes
 *                               the map file when the decision needs it, runs `modprobe amdgpu
 *                               [ariel_wgp_mask=...]`, checks the CU count, writes
 *                               /run/ariel/wgp-source. Prints one line (the marker's detail).
 *                               Exit 0 loaded (applied, or a fused source); 1 modprobe failed or
 *                               not-applied; 2 usage. With /run/ariel/wgp-test-crash (the ESP's
 *                               ARIEL/wgp-test-crash, board case V3b) the board resets through
 *                               sysrq b right after a tried mark is durable (wgp_boot.h point 8).
 *   wgp-boot promote | clear-counter | end-oneshot
 *                               the gates on the map file after this boot (refused on
 *                               not-applied and by wgp_var.h's rules). Exit 0 done or unchanged;
 *                               1 refused; 3 the write failed. A promote's health test is the
 *                               caller's (step 3 of the proposal).
 *   wgp-boot reject             the gate after a pending boot whose health test failed: the tried
 *                               entry dropped (wgp_var.h's wgpv_op_reject); exit codes as promote.
 *   wgp-boot health-record promoted|rejected|none [MHZ:LOG [MHZ:LOG]]
 *                               the pending boot's health runs into wgp-health (wgp_boot.h point
 *                               9): each run's clock and the test's output file, whose per-WGP
 *                               lines give the results. Exit 0 written; 1 refused; 2 usage; 3 the
 *                               write failed.
 *   wgp-boot factory-record     after a fused boot, the device's cu_bitmap recorded as the factory
 *                               map in wgp-health. Exit 0 written, unchanged, or no amdgpu device
 *                               (nothing recorded, said in the line); 1 refused; 3 the device
 *                               query or the write failed.
 *   wgp-boot board-id           this board's id (0x%08x) and its field; exit 1 when none.
 *   wgp-boot status             the map's state as the launcher reads it (wgp_map.h's wgpm_load):
 *                               one "key value" line per field (source, status, board, map-file,
 *                               now, next, next-differs, pending, overridden, factory, four health
 *                               lines, health-record, cu; wgp_boot.h's wgpb_status). Exit 0.
 *   wgp-boot set-pending m0,m1,m2,m3
 *                               the launcher's apply (wgpm_apply, which runs wgpm_can_apply): the
 *                               masks set as an untried pending map, tried at the next start.
 *                               Exit 0 written or unchanged; 1 refused (the reason in the line);
 *                               2 usage or masks that do not parse; 3 the write failed.
 *   wgp-boot cancel-pending     the pending map dropped (wgpm_cancel_pending). Exit 0; 3 the write
 *                               failed.
 *   wgp-boot restore-factory    the factory map restored (wgpm_restore_factory). Exit 0; 1 refused
 *                               (no board id); 3 a write failed.
 * The rules and writes of the last four are wgp_map.h's (the launcher's own); they are for a board
 * batch from a shell (S11), one writer at a time with the launcher.
 * Every command but status prints one line (the bring-up's marker detail).
 */
#include "wgp_boot.h"

#include <drm/amdgpu_drm.h>

/* AMDGPU_INFO_DEV_INFO on the first render node whose driver is amdgpu (never the primary node,
 * never DRM master). 0 read; WGPB_NO_DEVICE no such node; -1 the open or the query failed. */
static int wgpb_dev_info(const struct wgpb_cfg *c, struct drm_amdgpu_info_device *dev)
{
	int i;

	for (i = 128; i < 192; i++) {
		char link[PATH_MAX], target[PATH_MAX], node[PATH_MAX];
		struct drm_amdgpu_info q;
		const char *base;
		ssize_t len;
		int fd, r;

		snprintf(link, sizeof link, "%s/class/drm/renderD%d/device/driver", c->sys, i);
		len = readlink(link, target, sizeof target - 1);
		if (len <= 0)
			continue;
		target[len] = 0;
		base = strrchr(target, '/');
		base = base ? base + 1 : target;
		if (strcmp(base, "amdgpu"))
			continue;
		snprintf(node, sizeof node, "%s/dri/renderD%d", c->dev, i);
		fd = open(node, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			return -1;
		memset(dev, 0, sizeof *dev);
		memset(&q, 0, sizeof q);
		q.return_pointer = (__u64)(unsigned long)dev;
		q.return_size = sizeof *dev;
		q.query = AMDGPU_INFO_DEV_INFO;
		r = ioctl(fd, DRM_IOCTL_AMDGPU_INFO, &q);
		close(fd);
		return r != 0 ? -1 : 0;
	}
	return WGPB_NO_DEVICE;
}

int wgpb_cu_count_dev(const struct wgpb_cfg *c, unsigned *n)
{
	struct drm_amdgpu_info_device dev;

	if (wgpb_dev_info(c, &dev) != 0)
		return -1;
	*n = dev.cu_active_number;
	return 0;
}

/* cu_bitmap is [SE][SA] (struct drm_amdgpu_info_device, "cu_bitmap[4][4]"; the SDK's
 * tests/compute/hwid_analyze.h reads it the same way). */
int wgpb_cu_bitmap_dev(const struct wgpb_cfg *c, struct wgpb_bitmap *b)
{
	struct drm_amdgpu_info_device dev;
	int r = wgpb_dev_info(c, &dev), se, sa;

	if (r != 0)
		return r;
	b->nse = dev.num_shader_engines;
	b->nsa = dev.num_shader_arrays_per_engine;
	b->cu_active = dev.cu_active_number;
	for (se = 0; se < 4; se++)
		for (sa = 0; sa < 4; sa++)
			b->bitmap[se][sa] = dev.cu_bitmap[se][sa];
	return 0;
}

int main(int argc, char **argv)
{
	struct wgpb_cfg c;
	char msg[512];

	wgpb_cfg_default(&c);
	if (argc >= 2 && !strcmp(argv[1], "boot")) {
		struct wgpb_result r;
		int rc;

		if (argc == 3 && !strcmp(argv[2], "--no-data"))
			c.no_data = 1;
		else if (argc != 2)
			goto usage;
		rc = wgpb_boot(&c, &r);
		wgpb_summary(&r, msg, sizeof msg);
		printf("%s\n", msg);
		return rc;
	}
	if (argc == 2 && !strcmp(argv[1], "board-id")) {
		const char *from;
		wgpv_u32 id;

		if (!wgpb_board_id(&c, &id, &from)) {
			printf("none\n");
			return 1;
		}
		printf("0x%08x %s\n", (unsigned)id, from);
		return 0;
	}
	if (argc >= 3 && !strcmp(argv[1], "health-record")) {
		struct wgpb_run runs[WGPB_MAX_RUNS];
		enum wgpm_outcome o;
		int i, n = argc - 3, r;

		if (!strcmp(argv[2], "promoted"))
			o = WGPM_OUT_PROMOTED;
		else if (!strcmp(argv[2], "rejected"))
			o = WGPM_OUT_REJECTED;
		else if (!strcmp(argv[2], "none"))
			o = WGPM_OUT_NONE;
		else
			goto usage;
		if (n > WGPB_MAX_RUNS)
			goto usage;
		for (i = 0; i < n; i++) {
			char *e;
			unsigned long mhz = strtoul(argv[3 + i], &e, 10);

			if (e == argv[3 + i] || *e != ':' || !e[1] || mhz == 0 || mhz > 65535)
				goto usage;
			runs[i].mhz = (unsigned)mhz;
			runs[i].log = e + 1;
		}
		r = wgpb_health_record(&c, o, runs, n, msg, sizeof msg);
		printf("%s\n", msg);
		return r == 0 ? 0 : r == 1 ? 1 : 3;
	}
	if (argc == 2 && !strcmp(argv[1], "status"))
		return wgpb_status(&c, stdout);
	if (argc == 3 && !strcmp(argv[1], "set-pending")) {
		int r = wgpb_set_pending(&c, argv[2], msg, sizeof msg);

		printf("%s\n", msg);
		return r;
	}
	if (argc == 2 && !strcmp(argv[1], "cancel-pending")) {
		int r = wgpb_cancel_pending(&c, msg, sizeof msg);

		printf("%s\n", msg);
		return r;
	}
	if (argc == 2 && !strcmp(argv[1], "restore-factory")) {
		int r = wgpb_restore_factory(&c, msg, sizeof msg);

		printf("%s\n", msg);
		return r;
	}
	if (argc == 2 && !strcmp(argv[1], "factory-record")) {
		int r = wgpb_factory_record(&c, msg, sizeof msg);

		printf("%s\n", msg);
		return (r == 0 || r == WGPB_NO_DEVICE) ? 0 : r == 1 ? 1 : 3;
	}
	if (argc == 2) {
		enum wgpb_gate g;
		int r;

		if (!strcmp(argv[1], "promote"))
			g = WGPB_PROMOTE;
		else if (!strcmp(argv[1], "clear-counter"))
			g = WGPB_CLEAR_COUNTER;
		else if (!strcmp(argv[1], "end-oneshot"))
			g = WGPB_END_ONESHOT;
		else if (!strcmp(argv[1], "reject"))
			g = WGPB_REJECT;
		else
			goto usage;
		r = wgpb_gate(&c, g, msg, sizeof msg);
		printf("%s\n", msg);
		return r == 0 ? 0 : r == 1 ? 1 : 3;
	}
usage:
	fprintf(stderr, "usage: wgp-boot boot [--no-data] | promote | clear-counter | end-oneshot | reject | "
			"health-record promoted|rejected|none [MHZ:LOG [MHZ:LOG]] | factory-record | board-id | "
			"status | set-pending m0,m1,m2,m3 | cancel-pending | restore-factory\n");
	return 2;
}
