// SPDX-License-Identifier: MIT
/*
 * ArielOS - wgp-boot's logic: amdgpu loaded with the user's WGP map (sdk/PROPOSAL-cu-map-boot.md,
 * amendment 1, approved 2026-12-14: 1C, the map in a file on the data partition, amdgpu a module
 * loaded by the bring-up). One header for the program (os/init/wgp-boot.c, a thin main) and its
 * host test (system/test_wgp_boot.c, make -C system check-wgp-boot), so they cannot drift apart.
 * Every path, the modprobe command and the device count are in struct wgpb_cfg, so the test runs
 * it on a temporary folder with a fake modprobe and a fake count.
 *
 * The decision itself is system/libs/wgp_var.h's (wgpv_decide, wgpv_op_*), unchanged: this file
 * only finds its inputs, writes its result and loads the driver. The amendment's "The form":
 *  1. The ESP switch ARIEL/wgp-fused (the bring-up's ESP step leaves /run/ariel/wgp-fused) or no
 *     data partition (the bring-up passes --no-data): source fused, the file not read,
 *     `modprobe amdgpu ariel_wgp_mask=`. The empty option comes after any amdgpu.ariel_wgp_mask
 *     busybox's modprobe takes from /proc/cmdline (modutils/modprobe.c:372-396, 470-472,
 *     FEATURE_CMDLINE_MODULE_OPTIONS=y), parse_args keeps the last value, and patch 0005 v4 takes
 *     an empty value as the fused map with no register write.
 *  2. Else the last amdgpu.ariel_wgp_mask=... on /proc/cmdline (parse_args keeps the last one;
 *     kernel/params.c parameqn takes '-' and '_' as equal): source cmdline (fused when patch 0005
 *     would refuse the value), the file not read, no option added (busybox passes the value);
 *     a value patch 0005 would refuse is reported fused and gets the empty option (point 3's rule).
 *  3. Else the file wgp-map (32 bytes, wgp_var.h's layout) in the data folder. A file that decodes
 *     but whose board id is not this board's (or no board id found): source fused, the file not
 *     written, `ariel_wgp_mask=` (point 6). Else wgpv_decide(); a needed write (tried mark, drop,
 *     counter, demotion) done durably (point 2: temporary file, write, fsync checked, rename,
 *     directory fsync, read-back; any failure unlinks the temporary file; system/libs/wgp_file.h's
 *     wgpf_write_durable, the launcher's map library writes through the same code) BEFORE modprobe; a
 *     failed write = the decision's fallback (the fused map, 2A). Then `modprobe amdgpu
 *     ariel_wgp_mask=m0,m1,m2,m3` for a source that writes masks. Every fused source (any branch)
 *     gets the empty `ariel_wgp_mask=` (the review of 2026-12-14; the amendment's "no option for
 *     a fused source" is narrowed to this: the empty value wins over a command-line one).
 *  4. Applied or not: for a source that writes masks (wgpv_source_writes_masks), modprobe's exit
 *     code and cu_active_number from AMDGPU_INFO_DEV_INFO on amdgpu's render node (never the
 *     primary node, never DRM master) against 2 x the popcount of the masks (a WGP is 2 CUs, patch
 *     0005's description). A mismatch, a failed modprobe or no amdgpu render node = `not-applied`.
 *     A fused source is not checked (no gate acts on it). amdgpu's probe is synchronous (its PCI
 *     driver sets no probe_type: drivers/base/dd.c:949-965, PROBE_DEFAULT_STRATEGY), so the device
 *     is probed when modprobe returns.
 *  5. The result in /run/ariel/wgp-source (below). The gates promote, clear-counter and
 *     end-oneshot read its first line and refuse `not-applied`; wgp_var.h's ops add the source and
 *     entry state rules.
 *  6. The board id: the CRC-32 (wgpv_crc32) of DMI product_uuid, else of board_serial, skipping a
 *     placeholder, else of eth0's MAC address (/sys/class/net/eth0/address); wgp_file.h's
 *     wgpf_board_id, shared with the launcher.
 *  7. amdgpu is never unloaded (nothing here runs rmmod).
 *  8. The board case V3b's simulated crash (the author, 2026-12-14, in place of a cut at the plug):
 *     with the ESP switch ARIEL/wgp-test-crash (the bring-up's ESP step leaves
 *     /run/ariel/wgp-test-crash), and only right after the durable write (point 2: fsync, rename,
 *     the folder's fsync, the read-back all passed) of a decision whose source is pending or
 *     oneshot (wgp_var.h gives those only when it marks an untried entry tried), "b" is written to
 *     /proc/sysrq-trigger before modprobe: drivers/tty/sysrq.c:1206-1228 write_sysrq_trigger ->
 *     __handle_sysrq(c, false) (no sysrq_enabled mask check: sysrq.c:583-608) ->
 *     sysrq_handle_reboot (sysrq.c:163-168) -> emergency_restart(): no sync, no unmount, no
 *     device shutdown (CONFIG_MAGIC_SYSRQ=y in the image's .config). It cannot loop: the next boot
 *     reads the tried mark, wgp_var.h drops the entry (fallback-validated or fallback-fused), no
 *     tried mark is written, so no second crash. The write is cfg->crash_fn (the test records it);
 *     a write that returns (no reboot) is noted in the reason and the boot goes on.
 *
 *  9. The check at the end of the bring-up (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", point
 *     4; the bring-up's step 3d runs the health test and calls these):
 *     - the gate reject (wgp_var.h's wgpv_op_reject): a pending boot's tried entry dropped after
 *       its health test failed, the next start the validated map's (refused after any other
 *       source, as promote);
 *     - health-record (wgpb_health_record): wgp-health (system/libs/wgp_map.h's record, read and
 *       written through wgpm_health_read / wgpm_health_write, so through wgp_file.h's durable
 *       write) gets the run: the masks this pending boot applied (wgp-source's "masks" line), the
 *       clocks, the outcome (promoted / rejected / none) and each tested WGP's result. The results
 *       come from the test's own per-WGP lines (tests/compute/wgp_health_analyze.h, wh_verdict:
 *       "[wgp] SE<se> SA<sa> WGP<w> ... ok | WRONG | LOW | WRONG LOW", w the cu_bitmap position
 *       = the mask's bit, research/bc250-cu-count-control.md): a WGP named WRONG or LOW in a run
 *       failed; one with an "ok" line in every run passed. A rejected run that names no WGP (a
 *       hang, a timeout, a wave outside the bitmap, a corrupted guard, wrong headers: the test
 *       cannot place the fault) marks every WGP of the tested map failed, since the fault is the
 *       map's and no WGP can be cleared. WGPs outside the map keep their last result, except one
 *       a run judged and named WRONG or LOW (wgp_health_test --judge-wgp, the bring-up's switch
 *       ARIEL/wgp-test-fail): that WGP failed, and it counts as named. With no run
 *       given (the test could not run), only the outcome is written. Refused after a source other
 *       than pending (the run is the pending map's);
 *     - factory-record (wgpb_factory_record): after a boot whose source is fused or
 *       fallback-fused (amdgpu loaded with the empty ariel_wgp_mask=, so patch 0005 v4 wrote no
 *       register: the hardware's own map), the masks read from AMDGPU_INFO_DEV_INFO's cu_bitmap
 *       (per SE and SA, a WGP w active when CU bits 2w and 2w+1 are both set: GFX10 harvests
 *       whole WGPs, tests/compute/hwid_analyze.h hwid_wgp_active; research/bc250-cu-count/facts.md
 *       line 95) recorded as the factory map. Refused (nothing written) for a layout other than 2
 *       SE x 2 SA, a CU bit above WGP 4, a lone CU bit, an empty SA or a count other than
 *       cu_active_number. No amdgpu device (QEMU): nothing recorded, not an error.
 * 10. The board batch's commands (S11, set and inspect the map from a shell, no launcher needed):
 *     status (wgpb_status: wgp_map.h's wgpm_load printed one field per line), set-pending
 *     (wgpb_set_pending: wgpm_apply, the launcher's "apply"), cancel-pending (wgpm_cancel_pending)
 *     and restore-factory (wgpm_restore_factory). The rules and the writes are wgp_map.h's, so
 *     they are the launcher's exactly; this file only parses the masks and maps the result to an
 *     exit code. One writer at a time (wgp_map.h): run them while the launcher is not applying a
 *     map of its own.
 *
 * /run/ariel/wgp-source, one "key value" per line, the first line the word the gates read:
 *    <source name, wgp_var.h's wgpv_source_name, or not-applied>
 *    decided <source name>
 *    masks <m0,m1,m2,m3 as 0x%02x, or fused>
 *    modprobe <its arguments after "modprobe"> exit <status>
 *    cu <cu_active_number or none> expected <2 x popcount>     (checked sources only)
 *    board <id as 0x%08x or none> <where it came from>
 *    reason <text>
 *
 * Controls (WGPB_MUTATION, make check-wgp-boot), each must make the test fail: 1 modprobe runs
 * before the needed write ("[bad] order"); 2 the file is read when the command line has a mask
 * ("[bad] cmdline"); 3 a gate takes the decided source and ignores not-applied ("[bad] gate"); 4 a
 * placeholder board id (an all-zero product_uuid) is taken as the board's ("[bad] boardid"); 5 the
 * test crash fires after any needed write, not only a tried mark ("[bad] crash"); 6 reject ignores
 * the boot's source (wgp_var.h's control 10, "[bad] reject"); 7 factory-record takes any source,
 * not only a fused one ("[bad] factory"); 8 health-record writes "promoted" whatever the outcome
 * ("[bad] outcome"); 9 set-pending reports a refusal as written ("[bad] refuse"); 10 set-pending
 * reports a failed write as a refusal ("[bad] writefail"); 11 cancel-pending does nothing ("[bad]
 * cancel"); 12 restore-factory only cancels the pending map ("[bad] restore"); 13 status prints the
 * map shown as what runs now ("[bad] status"); 14 health-record ignores a failed WGP off in the map
 * (the whole map marked failed instead, "[bad] place").
 */
#ifndef ARIEL_WGP_BOOT_H
#define ARIEL_WGP_BOOT_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef WGPB_MUTATION
#define WGPB_MUTATION 0
#endif
#if WGPB_MUTATION == 4
#define WGPF_MUTATION_PLACEHOLDER 1 /* control 4, in the shared header */
#endif
#if WGPB_MUTATION == 6
#define WGPV_MUTATION 10 /* control 6: wgp_var.h's reject ignores the source */
#endif
#include "wgp_var.h"
#include "wgp_file.h" /* the durable write, the board id, the file names: shared with wgp_map.h */
#include "wgp_map.h"  /* the health record wgp-health (point 9) */

/* Messages (the marker's detail, a reason, a refusal) are cut to their buffers on purpose; every
 * path is a fixed folder plus a short name, far below PATH_MAX. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"

#define WGPB_MAP_NAME WGPF_MAP_NAME
#define WGPB_SOURCE_NAME WGPF_SOURCE_NAME
#define WGPB_FUSED_FLAG "wgp-fused"
#define WGPB_CRASH_FLAG "wgp-test-crash"
#define WGPB_CRASHED 4 /* wgpb_boot's return after a test crash that returned 0 (the host test only) */
#define WGPB_PARAM "ariel_wgp_mask"

/* What factory-record reads from AMDGPU_INFO_DEV_INFO (include/uapi/drm/amdgpu_drm.h, struct
 * drm_amdgpu_info_device: num_shader_engines, num_shader_arrays_per_engine, cu_active_number,
 * cu_bitmap[4][4] indexed [SE][SA]). */
struct wgpb_bitmap {
	unsigned nse, nsa, cu_active;
	wgpv_u32 bitmap[4][4];
};
#define WGPB_NO_DEVICE 2

struct wgpb_cfg {
	const char *data_dir; /* the map's folder: /system_data/priv/arielos */
	const char *run_dir;  /* /run/ariel: wgp-fused (in), wgp-source (out) */
	const char *cmdline;  /* /proc/cmdline */
	const char *sys;      /* /sys */
	const char *dev;      /* /dev */
	const char *modprobe; /* /sbin/modprobe (busybox) */
	const char *sysrq;    /* /proc/sysrq-trigger: point 8's write */
	int no_data;          /* the data step failed (--no-data) */
	/* cu_active_number of amdgpu's device; 0 ok. NULL: the render node's (wgpb_cu_count_dev). */
	int (*cu_count)(const struct wgpb_cfg *c, unsigned *n);
	/* The durable write's calls, replaced by the test to make them fail. NULL: fsync, rename. */
	int (*fsync_fn)(int fd);
	int (*rename_fn)(const char *from, const char *to);
	/* Point 8's crash, replaced by the test to record it. NULL: wgpb_sysrq_crash. 0: the crash
	 * happened (only a fake returns it: the real one never returns then); -1: it did not. */
	int (*crash_fn)(const struct wgpb_cfg *c, char *why, size_t wn);
	/* Point 9's factory map: the device's layout and cu_bitmap. 0 read; WGPB_NO_DEVICE no amdgpu
	 * render node; -1 the query failed. NULL: wgpb_cu_bitmap_dev (wgp-boot.c). */
	int (*cu_bitmap)(const struct wgpb_cfg *c, struct wgpb_bitmap *b);
};

static inline void wgpb_cfg_default(struct wgpb_cfg *c)
{
	memset(c, 0, sizeof *c);
	c->data_dir = "/system_data/priv/arielos";
	c->run_dir = "/run/ariel";
	c->cmdline = "/proc/cmdline";
	c->sys = "/sys";
	c->dev = "/dev";
	c->modprobe = "/sbin/modprobe";
	c->sysrq = "/proc/sysrq-trigger";
}

static inline void wgpb_path(char *out, size_t n, const char *dir, const char *name)
{
	wgpf_path(out, n, dir, name);
}

/* Reads at most n bytes of a file; returns the count, or -1 (errno kept). */
static inline ssize_t wgpb_read_file(const char *path, void *buf, size_t n)
{
	return wgpf_read_file(path, buf, n);
}

/* ---- the command line ---- */

/* Patch 0005 v4's parser restated: four comma-separated tokens, each 1-11 characters, hex with an
 * optional 0x (kstrtou32 base 16). A token above 0xff is kept as 0xff (refused as above 0x1f by
 * wgpv_masks_valid, as the patch refuses it). Returns 1 when four tokens parse. */
static inline int wgpb_parse_masks(const char *v, wgpv_u8 *m)
{
	const char *e = NULL;
	int n = 0;

	while (n < WGPV_NUM_SA) {
		const char *t = v;
		unsigned long x = 0;
		size_t len, i = 0;

		e = strchr(v, ',');
		len = e ? (size_t)(e - v) : strlen(v);
		if (len == 0 || len > 11)
			return 0;
		if (len > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
			i = 2;
		for (; i < len; i++) {
			int d = t[i];

			if (!isxdigit(d))
				return 0;
			x = x * 16 + (unsigned long)(isdigit(d) ? d - '0' : (tolower(d) - 'a' + 10));
			if (x > 0xffffffffUL)
				return 0;
		}
		m[n++] = (wgpv_u8)(x > 0xff ? 0xff : x);
		if (!e)
			break;
		v = e + 1;
	}
	return n == WGPV_NUM_SA && !e; /* a fifth token (or a trailing comma) refused */
}

/* Whether a token is amdgpu.ariel_wgp_mask=... ('-' and '_' equal in the name, kernel/params.c
 * parameqn); *val points after '='. */
static inline int wgpb_is_param(const char *tok, size_t len, const char **val)
{
	static const char want[] = "amdgpu." WGPB_PARAM "=";
	size_t i, n = sizeof want - 1;

	if (len < n)
		return 0;
	for (i = 0; i < n; i++) {
		char a = tok[i] == '-' ? '_' : tok[i], b = want[i];

		if (a != b)
			return 0;
	}
	*val = tok + n;
	return 1;
}

/*
 * The last amdgpu.ariel_wgp_mask on the command line: returns WGPV_CMD_ABSENT, or WGPV_CMD_MASKS
 * with *raw the value as written (an empty or unparseable value leaves masks invalid, so
 * wgpv_decide reports fused, as patch 0005 refuses it). Tokens split on blanks, a double-quoted
 * part kept whole (busybox's strsep_quotes, the kernel's next_arg), quotes dropped from the value.
 */
static inline enum wgpv_cmdline wgpb_cmdline(const char *path, wgpv_u8 *masks, char *raw, size_t rn)
{
	char buf[4096], val[256];
	ssize_t r = wgpb_read_file(path, buf, sizeof buf - 1);
	enum wgpv_cmdline kind = WGPV_CMD_ABSENT;
	char *p;

	wgpv_zero4(masks);
	if (raw && rn)
		raw[0] = 0;
	if (r <= 0)
		return kind;
	buf[r] = 0;
	p = buf;
	while (*p) {
		char *s;
		int q = 0;
		const char *v;
		size_t len, i, o = 0;

		while (*p && isspace((unsigned char)*p))
			p++;
		if (!*p)
			break;
		s = p;
		while (*p && (q || !isspace((unsigned char)*p))) {
			if (*p == '"')
				q = !q;
			p++;
		}
		len = (size_t)(p - s);
		if (!wgpb_is_param(s, len, &v))
			continue;
		for (i = (size_t)(v - s); i < len && o < sizeof val - 1; i++)
			if (s[i] != '"')
				val[o++] = s[i];
		val[o] = 0;
		kind = WGPV_CMD_MASKS;
		if (!wgpb_parse_masks(val, masks)) {
			masks[0] = masks[1] = masks[2] = masks[3] = 0; /* refused as invalid */
		}
		if (raw && rn)
			snprintf(raw, rn, "%s", val);
	}
	return kind;
}

/* ---- the board id (point 6: system/libs/wgp_file.h, shared with the launcher) ---- */

static inline int wgpb_placeholder(const char *s)
{
	return wgpf_placeholder(s);
}

/* The board id (point 6). Returns 1 and the id, with *from the field's name; 0: none found. */
static inline int wgpb_board_id(const struct wgpb_cfg *c, wgpv_u32 *id, const char **from)
{
	return wgpf_board_id(c->sys, id, from);
}

/* ---- the durable write (point 2: system/libs/wgp_file.h, the one writer of the map) ---- */

/* The 32 bytes to data_dir/wgp-map through wgpf_write_durable (temporary file, fsync checked,
 * rename, folder fsync, read-back; any failure unlinks the temporary file). 0 ok; -1 failed. */
static inline int wgpb_write_map(const struct wgpb_cfg *c, const wgpv_u8 *bytes, char *why, size_t wn)
{
	struct wgpf_io io = { c->fsync_fn, c->rename_fn };

	return wgpf_write_durable(c->data_dir, WGPB_MAP_NAME, bytes, WGPV_SIZE, &io, why, wn);
}

/* ---- the test crash (point 8) ---- */

/* "b" to sysrq-trigger: the board resets inside the write (emergency_restart). Returns only when it
 * did not: -1 and why. */
static inline int wgpb_sysrq_crash(const struct wgpb_cfg *c, char *why, size_t wn)
{
	int fd = open(c->sysrq, O_WRONLY | O_CLOEXEC);
	ssize_t w;

	if (fd < 0) {
		snprintf(why, wn, "open %s: %s", c->sysrq, strerror(errno));
		return -1;
	}
	/* No sync() first: the case stands for a power loss, so only what point 2's fsync made
	 * durable may survive it. */
	w = write(fd, "b", 1);
	snprintf(why, wn, "write b to %s returned %zd (%s): no reset", c->sysrq, w,
		 w < 0 ? strerror(errno) : "no error");
	close(fd);
	return -1;
}

/* ---- the device ---- */

/* cu_active_number from AMDGPU_INFO_DEV_INFO on the first render node whose driver is amdgpu
 * (include/uapi/drm/amdgpu_drm.h: DRM_IOCTL_AMDGPU_INFO, struct drm_amdgpu_info_device). The
 * ioctl lives in wgp-boot.c (the uapi header there); declared here for the default. */
int wgpb_cu_count_dev(const struct wgpb_cfg *c, unsigned *n);
/* The same render node's layout and cu_bitmap (point 9); WGPB_NO_DEVICE when there is none. */
int wgpb_cu_bitmap_dev(const struct wgpb_cfg *c, struct wgpb_bitmap *b);

static inline int wgpb_popcount4(const wgpv_u8 *m)
{
	int i, b, n = 0;

	for (i = 0; i < WGPV_NUM_SA; i++)
		for (b = 0; b < 8; b++)
			n += (m[i] >> b) & 1;
	return n;
}

/* Runs `modprobe amdgpu [opt]`; returns its exit status (127 when it cannot run, 128+n on a
 * signal). */
static inline int wgpb_modprobe(const struct wgpb_cfg *c, const char *opt)
{
	pid_t pid;
	int st;

	fflush(NULL);
	pid = fork();
	if (pid < 0)
		return 127;
	if (pid == 0) {
		char *argv[4];
		int fd = open("/dev/null", O_RDONLY);

		if (fd >= 0) {
			dup2(fd, 0);
			close(fd);
		}
		argv[0] = (char *)"modprobe";
		argv[1] = (char *)"amdgpu";
		argv[2] = (char *)opt;
		argv[3] = NULL;
		execv(c->modprobe, argv);
		_exit(127);
	}
	while (waitpid(pid, &st, 0) < 0)
		if (errno != EINTR)
			return 127;
	if (WIFEXITED(st))
		return WEXITSTATUS(st);
	return 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
}

static inline void wgpb_masks_str(const wgpv_u8 *m, char *out, size_t n)
{
	snprintf(out, n, "0x%02x,0x%02x,0x%02x,0x%02x", m[0], m[1], m[2], m[3]);
}

/* ---- the boot ---- */

struct wgpb_result {
	enum wgpv_source decided;
	int applied;            /* 0: not-applied (a checked source only) */
	int checked;            /* the count was compared */
	int modprobe_status;
	wgpv_u8 masks[WGPV_NUM_SA];
	char opt[64];           /* modprobe's option, "" for none */
	unsigned cu, expected;
	int cu_ok;              /* the count was read */
	wgpv_u32 board_id;
	int board_ok;
	const char *board_from;
	char reason[256];
	int crash;              /* point 8's crash was due (a real one never returns) */
	int crashed;            /* ... and its call returned 0 (a test's fake): nothing after it ran */
};

static inline int wgpb_write_source(const struct wgpb_cfg *c, const struct wgpb_result *r)
{
	char path[PATH_MAX], tmp[PATH_MAX + 8], m[32];
	FILE *f;
	int ok;

	wgpb_path(path, sizeof path, c->run_dir, WGPB_SOURCE_NAME);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	f = fopen(tmp, "w");
	if (!f)
		return -1;
	if (wgpv_source_writes_masks(r->decided))
		wgpb_masks_str(r->masks, m, sizeof m);
	else
		snprintf(m, sizeof m, "fused");
	fprintf(f, "%s\n", r->applied ? wgpv_source_name(r->decided) : "not-applied");
	fprintf(f, "decided %s\n", wgpv_source_name(r->decided));
	fprintf(f, "masks %s\n", m);
	fprintf(f, "modprobe amdgpu%s%s exit %d\n", r->opt[0] ? " " : "", r->opt, r->modprobe_status);
	if (r->checked) {
		if (r->cu_ok)
			fprintf(f, "cu %u expected %u\n", r->cu, r->expected);
		else
			fprintf(f, "cu none expected %u\n", r->expected);
	}
	if (r->board_ok)
		fprintf(f, "board 0x%08x %s\n", (unsigned)r->board_id, r->board_from);
	else
		fprintf(f, "board none %s\n", r->board_from ? r->board_from : "not read");
	fprintf(f, "reason %s\n", r->reason);
	ok = fflush(f) == 0;
	ok = (fclose(f) == 0) && ok;
	if (!ok || rename(tmp, path) != 0) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

static inline int wgpb_exists(const char *dir, const char *name)
{
	char path[PATH_MAX];
	struct stat st;

	wgpb_path(path, sizeof path, dir, name);
	return stat(path, &st) == 0;
}

/* Whether point 8's crash is due after a successful write: the switch set and the write was a tried
 * mark (the source pending or oneshot: wgp_var.h decides those only when it marks an untried entry
 * tried; a drop, a counter or a demotion give the other sources). */
static inline int wgpb_crash_due(const struct wgpb_cfg *c, enum wgpv_source decided)
{
	if (!wgpb_exists(c->run_dir, WGPB_CRASH_FLAG))
		return 0;
#if WGPB_MUTATION == 5 /* control 5: any needed write fires it */
	(void)decided;
	return 1;
#else
	return decided == WGPV_SRC_PENDING || decided == WGPV_SRC_ONESHOT;
#endif
}

/*
 * The bring-up's step: decides, writes, loads amdgpu, checks, records. Returns 0 (loaded, and
 * applied or a fused source), 1 (modprobe failed or not-applied); *r and /run/ariel/wgp-source
 * hold the outcome either way. Point 8's crash never returns on the board; a test's crash_fn that
 * returns 0 makes it return WGPB_CRASHED at once (no modprobe, no wgp-source), as the board would
 * have left it.
 */
static inline int wgpb_boot(const struct wgpb_cfg *c, struct wgpb_result *r)
{
	static const wgpv_u8 fused[WGPV_NUM_SA] = { 0, 0, 0, 0 };
	wgpv_u8 cmd[WGPV_NUM_SA], file[WGPV_SIZE * 2];
	struct wgpv_decision d;
	enum wgpv_cmdline kind;
	char raw[256], path[PATH_MAX], why[200];
	int write_needed = 0, write_done = 0;

	memset(r, 0, sizeof *r);
	r->applied = 1;
	r->board_from = "not read";
	kind = wgpb_cmdline(c->cmdline, cmd, raw, sizeof raw);
#if WGPB_MUTATION == 2 /* control 2: the command line's mask ignored, the file read */
	kind = WGPV_CMD_ABSENT;
#endif

	if (c->no_data || wgpb_exists(c->run_dir, WGPB_FUSED_FLAG)) {
		r->decided = WGPV_SRC_FUSED;
		snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=");
		snprintf(r->reason, sizeof r->reason, "%s",
			 c->no_data ? "no data partition: the fused map (a command-line mask overridden)" :
				      "ARIEL/wgp-fused on the ESP: the fused map (a command-line mask overridden)");
	} else if (kind == WGPV_CMD_MASKS) {
		wgpv_decide(kind, cmd, NULL, 0, fused, &d);
		r->decided = d.source;
		wgpv_copy4(r->masks, d.masks);
		snprintf(r->reason, sizeof r->reason, "amdgpu.%s=%s on the command line%s", WGPB_PARAM, raw,
			 d.source == WGPV_SRC_CMDLINE ? "" : " (refused by patch 0005's rules: fused)");
	} else {
		struct wgpv_var v;
		ssize_t len;

		wgpb_path(path, sizeof path, c->data_dir, WGPB_MAP_NAME);
		len = wgpb_read_file(path, file, sizeof file);
		if (len < 0 && errno == ENOENT)
			len = 0;
		else if (len < 0)
			len = 1; /* unreadable: refused by the decoder's length check */
		r->board_ok = wgpb_board_id(c, &r->board_id, &r->board_from);
		if (len > 0 && wgpv_decode(file, (wgpv_u32)len, &v) == WGPV_OK &&
		    (!r->board_ok || v.board_id != r->board_id)) {
			r->decided = WGPV_SRC_FUSED;
			snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=");
			if (r->board_ok)
				snprintf(r->reason, sizeof r->reason,
					 "the map file is board 0x%08x's, this board is 0x%08x: not applied, factory map",
					 (unsigned)v.board_id, (unsigned)r->board_id);
			else
				snprintf(r->reason, sizeof r->reason,
					 "no board id (DMI and eth0 placeholders or absent): the map file not applied");
		} else {
			wgpv_decide(WGPV_CMD_ABSENT, NULL, file, (wgpv_u32)len, fused, &d);
			r->decided = d.source;
			wgpv_copy4(r->masks, d.masks);
			if (len == 0)
				snprintf(r->reason, sizeof r->reason, "no map file: the fused map");
			else if (wgpv_decode(file, (wgpv_u32)len, &v) != WGPV_OK)
				snprintf(r->reason, sizeof r->reason, "map file refused (%s): the fused map",
					 wgpv_err_name(wgpv_decode(file, (wgpv_u32)len, &v)));
			else
				snprintf(r->reason, sizeof r->reason, "map file");
			write_needed = d.need_write;
#if WGPB_MUTATION == 1 /* control 1: modprobe before the needed write */
			if (write_needed) {
				if (wgpv_source_writes_masks(r->decided))
					snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=0x%02x,0x%02x,0x%02x,0x%02x",
						 r->masks[0], r->masks[1], r->masks[2], r->masks[3]);
				else
					snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=");
				r->modprobe_status = wgpb_modprobe(c, r->opt);
				write_done = 1;
			}
#endif
			if (write_needed && wgpb_write_map(c, d.var, why, sizeof why) != 0) {
				r->decided = d.fallback_source;
				wgpv_copy4(r->masks, d.fallback_masks);
				snprintf(r->reason, sizeof r->reason, "map file, its write failed (%s): %s", why,
					 wgpv_source_name(r->decided));
			} else if (write_needed && wgpb_crash_due(c, r->decided)) {
				r->crash = 1;
				if ((c->crash_fn ? c->crash_fn(c, why, sizeof why) : wgpb_sysrq_crash(c, why, sizeof why)) == 0) {
					r->crashed = 1;
					return WGPB_CRASHED;
				}
				snprintf(r->reason, sizeof r->reason, "map file; ARIEL/wgp-test-crash: %s", why);
			}
		}
		if (wgpv_source_writes_masks(r->decided))
			snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=0x%02x,0x%02x,0x%02x,0x%02x",
				 r->masks[0], r->masks[1], r->masks[2], r->masks[3]);
	}
	/* Every fused source loads with the empty option (reviewed 2026-12-14): it comes after any
	 * amdgpu.ariel_wgp_mask busybox takes from the command line, parse_args keeps the last value,
	 * and patch 0005 v4 takes empty as the fused map with no write, so no command-line value (a
	 * quoted or odd spelling this parser missed included) can reach the registers. */
	if (!wgpv_source_writes_masks(r->decided)) {
		wgpv_zero4(r->masks);
		snprintf(r->opt, sizeof r->opt, WGPB_PARAM "=");
	}

	if (!write_done)
		r->modprobe_status = wgpb_modprobe(c, r->opt[0] ? r->opt : NULL);

	/* Applied or not (point 4): a source that writes masks only. The command line's masks are
	 * checked as well: its source writes them. */
	if (wgpv_source_writes_masks(r->decided)) {
		r->checked = 1;
		r->expected = 2u * (unsigned)wgpb_popcount4(r->masks);
		if (r->modprobe_status == 0)
			r->cu_ok = (c->cu_count ? c->cu_count(c, &r->cu) : wgpb_cu_count_dev(c, &r->cu)) == 0;
		if (r->modprobe_status != 0 || !r->cu_ok || r->cu != r->expected)
			r->applied = 0;
	}
	if (wgpb_write_source(c, r) != 0)
		fprintf(stderr, "wgp-boot: %s/%s not written: %s\n", c->run_dir, WGPB_SOURCE_NAME,
			strerror(errno));
	return (r->modprobe_status == 0 && r->applied) ? 0 : 1;
}

/* The marker's detail, one line. */
static inline void wgpb_summary(const struct wgpb_result *r, char *out, size_t n)
{
	char m[32], cu[64] = "";

	if (wgpv_source_writes_masks(r->decided))
		wgpb_masks_str(r->masks, m, sizeof m);
	else
		snprintf(m, sizeof m, "fused");
	if (r->crashed) {
		snprintf(out, n, "%s %s, crashed before modprobe (ARIEL/wgp-test-crash, after the tried mark); %s",
			 wgpv_source_name(r->decided), m, r->reason);
		return;
	}
	if (r->checked) {
		if (r->cu_ok)
			snprintf(cu, sizeof cu, ", %u CUs (expected %u)", r->cu, r->expected);
		else
			snprintf(cu, sizeof cu, ", no CU count (expected %u)", r->expected);
	}
	snprintf(out, n, "%s%s %s, modprobe amdgpu%s%s exit %d%s; %s",
		 r->applied ? "" : "not-applied: ", wgpv_source_name(r->decided), m,
		 r->opt[0] ? " " : "", r->opt, r->modprobe_status, cu, r->reason);
}

/* ---- the gates (user space's operations at `ready`, step 3 calls them) ---- */

enum wgpb_gate { WGPB_PROMOTE, WGPB_CLEAR_COUNTER, WGPB_END_ONESHOT, WGPB_REJECT };

/* The boot's source from wgp-source: its first line (WGPB_MUTATION 3: the decided line). Returns
 * 0 and *s; -1 for not-applied, an unknown word or no file. */
static inline int wgpb_read_source(const struct wgpb_cfg *c, enum wgpv_source *s, char *word, size_t wn)
{
	char path[PATH_MAX], buf[1024];
	ssize_t n;
	char *line;
	int i;

	wgpb_path(path, sizeof path, c->run_dir, WGPB_SOURCE_NAME);
	n = wgpb_read_file(path, buf, sizeof buf - 1);
	if (n <= 0) {
		snprintf(word, wn, "no %s", WGPB_SOURCE_NAME);
		return -1;
	}
	buf[n] = 0;
	line = buf;
#if WGPB_MUTATION == 3 /* control 3: the decided source, not-applied ignored */
	{
		char *dl = strstr(buf, "\ndecided ");

		if (dl)
			line = dl + 9;
	}
#endif
	line[strcspn(line, "\n")] = 0;
	snprintf(word, wn, "%s", line);
	for (i = 0; i < WGPV_SRC_COUNT; i++)
		if (!strcmp(line, wgpv_source_name((enum wgpv_source)i))) {
			*s = (enum wgpv_source)i;
			return 0;
		}
	return -1;
}

/*
 * One gate on the map file: refused (1) when the boot's source is not-applied or unknown, the file
 * is absent, refused by the decoder or another board's, or wgp_var.h's op refuses (its source and
 * state rules); else the op's bytes written durably when they differ (0), -1 on a failed write.
 * The health test a promote or a reject follows is the caller's (the bring-up's step 3d).
 */
static inline int wgpb_gate(const struct wgpb_cfg *c, enum wgpb_gate g, char *msg, size_t mn)
{
	static const char *const names[] = { "promote", "clear-counter", "end-oneshot", "reject" };
	wgpv_u8 file[WGPV_SIZE * 2], out[WGPV_SIZE];
	char path[PATH_MAX], word[128], why[200];
	enum wgpv_source s;
	struct wgpv_var v;
	enum wgpv_err e;
	const char *from;
	wgpv_u32 id;
	ssize_t len;

	if (wgpb_read_source(c, &s, word, sizeof word) != 0) {
		snprintf(msg, mn, "%s refused: this boot's source is '%s'", names[g], word);
		return 1;
	}
	wgpb_path(path, sizeof path, c->data_dir, WGPB_MAP_NAME);
	len = wgpb_read_file(path, file, sizeof file);
	if (len <= 0 || (e = wgpv_decode(file, (wgpv_u32)len, &v)) != WGPV_OK) {
		snprintf(msg, mn, "%s refused: no valid map file (%s)", names[g],
			 len <= 0 ? "absent" : wgpv_err_name(e));
		return 1;
	}
	if (!wgpb_board_id(c, &id, &from) || id != v.board_id) {
		snprintf(msg, mn, "%s refused: the map file is not this board's", names[g]);
		return 1;
	}
	switch (g) {
	case WGPB_PROMOTE: e = wgpv_op_promote(&v, s, out); break;
	case WGPB_CLEAR_COUNTER: e = wgpv_op_clear_counter(&v, s, out); break;
	case WGPB_REJECT: e = wgpv_op_reject(&v, s, out); break;
	default: e = wgpv_op_end_oneshot(&v, s, out); break;
	}
	if (e != WGPV_OK) {
		snprintf(msg, mn, "%s refused after a %s boot (wgp_var.h's rule)", names[g],
			 wgpv_source_name(s));
		return 1;
	}
	if (!memcmp(out, file, WGPV_SIZE)) {
		snprintf(msg, mn, "%s: unchanged, nothing written", names[g]);
		return 0;
	}
	if (wgpb_write_map(c, out, why, sizeof why) != 0) {
		snprintf(msg, mn, "%s: write failed (%s)", names[g], why);
		return -1;
	}
	snprintf(msg, mn, "%s: written after a %s boot", names[g], wgpv_source_name(s));
	return 0;
}

/* ---- point 9: the health record ---- */

/* wgp_map.h's paths and durable-write calls from wgp-boot's. */
static inline void wgpb_map_cfg(const struct wgpb_cfg *c, struct wgpm_cfg *m)
{
	wgpm_cfg_default(m);
	m->data_dir = c->data_dir;
	m->run_dir = c->run_dir;
	m->sys = c->sys;
	m->io.fsync_fn = c->fsync_fn;
	m->io.rename_fn = c->rename_fn;
}

/* One health run: its clock and the test's output (a file). */
struct wgpb_run {
	unsigned mhz;
	const char *log;
};
#define WGPB_MAX_RUNS 2
#define WGPB_LOG_MAX (256u * 1024u) /* the test prints 20 [wgp] lines and a few dozen others */

/* A run's per-WGP lines: seen[sa][w] = an "ok" line, failed[sa][w] = WRONG or LOW (sa = se * 2 +
 * the SA, the record's order). Returns the [wgp] lines read, -1 when the file cannot be read. */
static inline int wgpb_parse_run(const char *log, wgpv_u8 seen[WGPV_NUM_SA][WGPM_WGPS],
				 wgpv_u8 failed[WGPV_NUM_SA][WGPM_WGPS])
{
	static char buf[WGPB_LOG_MAX + 1];
	ssize_t n = wgpf_read_file(log, buf, WGPB_LOG_MAX);
	char *line, *next;
	int lines = 0;

	if (n < 0)
		return -1;
	buf[n] = 0;
	for (line = buf; line && *line; line = next) {
		unsigned se, sa, w;
		size_t len;
		char *end;

		next = strchr(line, '\n');
		if (next)
			*next++ = 0;
		if (strncmp(line, "[wgp] ", 6) || sscanf(line + 6, "SE%u SA%u WGP%u", &se, &sa, &w) != 3)
			continue;
		if (se > 1 || sa > 1 || w >= WGPM_WGPS)
			continue; /* not a WGP of this board's 2 SE x 2 SA x 5 */
		lines++;
		len = strlen(line);
		while (len && (line[len - 1] == '\r' || line[len - 1] == ' '))
			line[--len] = 0;
		end = line + len;
		if ((len >= 3 && !strcmp(end - 3, " ok")))
			seen[se * 2 + sa][w] = 1;
		else if ((len >= 6 && !strcmp(end - 6, " WRONG")) || (len >= 4 && !strcmp(end - 4, " LOW")))
			failed[se * 2 + sa][w] = 1;
	}
	return lines;
}

static inline const char *wgpb_outcome_name(enum wgpm_outcome o)
{
	return o == WGPM_OUT_PROMOTED ? "promoted" : o == WGPM_OUT_REJECTED ? "rejected" : "none";
}

/*
 * health-record (point 9): this pending boot's health runs into wgp-health. Returns 0 written, 1
 * refused (the boot's source is not pending, no masks in wgp-source, no board id, a run's log
 * unreadable, too many runs), -1 the write failed. msg: what happened.
 */
static inline int wgpb_health_record(const struct wgpb_cfg *c, enum wgpm_outcome out,
				     const struct wgpb_run *runs, int nruns, char *msg, size_t mn)
{
	wgpv_u8 masks[WGPV_NUM_SA], seen[WGPB_MAX_RUNS][WGPV_NUM_SA][WGPM_WGPS],
		failed[WGPV_NUM_SA][WGPM_WGPS];
	struct wgpm_health_rec h;
	struct wgpm_cfg mc;
	enum wgpv_source s;
	char word[128], why[200], names[160] = "";
	const char *from;
	wgpv_u32 id;
	int i, sa, w, mk, named = 0, nfailed = 0, npassed = 0;

	if (nruns < 0 || nruns > WGPB_MAX_RUNS) {
		snprintf(msg, mn, "health-record refused: %d runs (0..%d)", nruns, WGPB_MAX_RUNS);
		return 1;
	}
	if (wgpb_read_source(c, &s, word, sizeof word) != 0 || s != WGPV_SRC_PENDING) {
		snprintf(msg, mn, "health-record refused: this boot's source is '%s', not pending", word);
		return 1;
	}
	wgpb_map_cfg(c, &mc);
	if (wgpm_read_source(&mc, &s, &mk, masks) != WGPM_BOOT_APPLIED || mk != 1 ||
	    !wgpv_masks_valid(masks)) {
		snprintf(msg, mn, "health-record refused: no valid masks line in %s", WGPB_SOURCE_NAME);
		return 1;
	}
	if (!wgpf_board_id(c->sys, &id, &from)) {
		snprintf(msg, mn, "health-record refused: no board id");
		return 1;
	}
	memset(seen, 0, sizeof seen);
	memset(failed, 0, sizeof failed);
	for (i = 0; i < nruns; i++)
		if (wgpb_parse_run(runs[i].log, seen[i], failed) < 0) {
			snprintf(msg, mn, "health-record refused: %s: %s", runs[i].log, strerror(errno));
			return 1;
		}
	for (sa = 0; sa < WGPV_NUM_SA; sa++)
		for (w = 0; w < WGPM_WGPS; w++)
#if WGPB_MUTATION == 14 /* control 14: a failed WGP off in the map neither named nor recorded */
			named += failed[sa][w] && wgpm_bit(masks, sa, w);
#else
			named += failed[sa][w];
#endif

	wgpm_health_read(&mc, 1, id, &h); /* absent, refused or another board's: the empty record */
	if (nruns > 0) {
		for (sa = 0; sa < WGPV_NUM_SA; sa++)
			for (w = 0; w < WGPM_WGPS; w++) {
				int all = 1;

				if (!wgpm_bit(masks, sa, w)) {
#if WGPB_MUTATION != 14
					/* off in the map: its last result stays, unless a run judged it and it
					 * failed (wgp_health_test --judge-wgp, the switch wgp-test-fail) */
					if (failed[sa][w]) {
						char t[24];

						h.result[sa][w] = WGPM_FAILED;
						nfailed++;
						snprintf(t, sizeof t, " SE%d.SA%d.WGP%d", sa / 2, sa % 2, w);
						if (strlen(names) + strlen(t) < sizeof names)
							strcat(names, t);
					}
#endif
					continue;
				}
				for (i = 0; i < nruns; i++)
					all = all && seen[i][sa][w];
				if (failed[sa][w] || (out == WGPM_OUT_REJECTED && !named))
					h.result[sa][w] = WGPM_FAILED;
				else if (all)
					h.result[sa][w] = WGPM_PASSED;
				else if (out == WGPM_OUT_REJECTED)
					h.result[sa][w] = WGPM_FAILED; /* no line in a run that failed */
				if (h.result[sa][w] == WGPM_FAILED) {
					char t[24];

					nfailed++;
					snprintf(t, sizeof t, " SE%d.SA%d.WGP%d", sa / 2, sa % 2, w);
					if (strlen(names) + strlen(t) < sizeof names)
						strcat(names, t);
				} else if (h.result[sa][w] == WGPM_PASSED)
					npassed++;
			}
		wgpv_copy4(h.run_masks, masks);
		h.run_mhz[0] = (wgpv_u16)runs[0].mhz;
		h.run_mhz[1] = (wgpv_u16)(nruns > 1 ? runs[1].mhz : 0);
	}
#if WGPB_MUTATION == 8 /* control 8: "promoted" whatever the outcome */
	h.last_outcome = WGPM_OUT_PROMOTED;
#else
	h.last_outcome = (wgpv_u8)out;
#endif
	h.board_id = id;
	if (wgpm_health_write(&mc, &h, why, sizeof why) != 0) {
		snprintf(msg, mn, "health-record: write failed (%s)", why);
		return -1;
	}
	if (!nruns)
		snprintf(msg, mn, "health-record: %s, no run (results unchanged)", wgpb_outcome_name(out));
	else
		snprintf(msg, mn, "health-record: %s, masks 0x%02x,0x%02x,0x%02x,0x%02x at %u%s%.0u MHz: %d "
			 "passed, %d failed%s%s%s", wgpb_outcome_name(out), masks[0], masks[1], masks[2],
			 masks[3], runs[0].mhz, nruns > 1 ? "/" : "", nruns > 1 ? runs[1].mhz : 0, npassed,
			 nfailed, nfailed ? ":" : "", names,
			 out == WGPM_OUT_REJECTED && !named ? " (no WGP named by the test: the whole map)" : "");
	return 0;
}

/* cu_bitmap as the record's four masks (point 9's rules). 0 ok; -1 refused (why). */
static inline int wgpb_bitmap_masks(const struct wgpb_bitmap *b, wgpv_u8 *m, char *why, size_t wn)
{
	unsigned se, sa, w, n = 0;

	if (b->nse != 2 || b->nsa != 2) {
		snprintf(why, wn, "%u SE x %u SA, not 2 x 2", b->nse, b->nsa);
		return -1;
	}
	for (se = 0; se < 2; se++)
		for (sa = 0; sa < 2; sa++) {
			wgpv_u32 x = b->bitmap[se][sa];
			wgpv_u8 v = 0;

			if (x >> (2 * WGPM_WGPS)) {
				snprintf(why, wn, "SE%u SA%u cu_bitmap 0x%08x: a CU above WGP %d", se, sa,
					 (unsigned)x, WGPM_WGPS - 1);
				return -1;
			}
			for (w = 0; w < WGPM_WGPS; w++) {
				unsigned pair = (x >> (2 * w)) & 3u;

				if (pair == 3u)
					v = (wgpv_u8)(v | (1u << w));
				else if (pair) {
					snprintf(why, wn, "SE%u SA%u cu_bitmap 0x%08x: one CU of WGP %u", se,
						 sa, (unsigned)x, w);
					return -1;
				}
			}
			if (!v) {
				snprintf(why, wn, "SE%u SA%u: no WGP", se, sa);
				return -1;
			}
			m[se * 2 + sa] = v;
		}
	n = 2u * (unsigned)wgpb_popcount4(m);
	if (n != b->cu_active) {
		snprintf(why, wn, "cu_bitmap holds %u CUs, cu_active_number %u", n, b->cu_active);
		return -1;
	}
	return 0;
}

/*
 * factory-record (point 9): after a fused or fallback-fused boot, the device's map recorded as the
 * factory map in wgp-health. Returns 0 written or unchanged, WGPB_NO_DEVICE no amdgpu device
 * (nothing recorded), 1 refused (the source, no board id, a cu_bitmap the rules refuse), -1 the
 * device query or the write failed. msg: what happened.
 */
static inline int wgpb_factory_record(const struct wgpb_cfg *c, char *msg, size_t mn)
{
	struct wgpb_bitmap b;
	struct wgpm_health_rec h;
	struct wgpm_cfg mc;
	enum wgpv_source s;
	wgpv_u8 m[WGPV_NUM_SA];
	char word[128], why[200];
	const char *from;
	wgpv_u32 id;
	int r;

	if (wgpb_read_source(c, &s, word, sizeof word) != 0) {
		snprintf(msg, mn, "factory-record refused: this boot's source is '%s'", word);
		return 1;
	}
#if WGPB_MUTATION != 7 /* control 7: any source taken */
	if (s != WGPV_SRC_FUSED && s != WGPV_SRC_FALLBACK_FUSED) {
		snprintf(msg, mn, "factory-record refused: this boot's source is %s, not fused (the masks "
			 "may be the patch's, not the hardware's)", wgpv_source_name(s));
		return 1;
	}
#endif
	memset(&b, 0, sizeof b);
	r = c->cu_bitmap ? c->cu_bitmap(c, &b) : wgpb_cu_bitmap_dev(c, &b);
	if (r == WGPB_NO_DEVICE) {
		snprintf(msg, mn, "factory-record: no amdgpu device, nothing recorded");
		return WGPB_NO_DEVICE;
	}
	if (r != 0) {
		snprintf(msg, mn, "factory-record: AMDGPU_INFO_DEV_INFO failed, nothing recorded");
		return -1;
	}
	if (wgpb_bitmap_masks(&b, m, why, sizeof why) != 0) {
		snprintf(msg, mn, "factory-record refused: %s", why);
		return 1;
	}
	if (!wgpf_board_id(c->sys, &id, &from)) {
		snprintf(msg, mn, "factory-record refused: no board id");
		return 1;
	}
	wgpb_map_cfg(c, &mc);
	wgpm_health_read(&mc, 1, id, &h);
	if (h.factory_known && !memcmp(h.factory, m, WGPV_NUM_SA)) {
		snprintf(msg, mn, "factory-record: 0x%02x,0x%02x,0x%02x,0x%02x (%u CUs) unchanged", m[0], m[1],
			 m[2], m[3], b.cu_active);
		return 0;
	}
	wgpv_copy4(h.factory, m);
	h.factory_known = 1;
	h.board_id = id;
	if (wgpm_health_write(&mc, &h, why, sizeof why) != 0) {
		snprintf(msg, mn, "factory-record: write failed (%s)", why);
		return -1;
	}
	snprintf(msg, mn, "factory-record: 0x%02x,0x%02x,0x%02x,0x%02x (%u CUs) after a %s boot", m[0], m[1],
		 m[2], m[3], b.cu_active, wgpv_source_name(s));
	return 0;
}

/* ---- point 10: the board batch's commands (thin over system/libs/wgp_map.h) ---- */

/*
 * status: wgp_map.h's wgpm_load, one "key value" line per field a tester reads (below). Returns 0.
 *    source <this boot's source> | not-applied (decided <source>) | none (no wgp-source)
 *    status <wgpm_status_name>
 *    board <id 0x%08x> <where> | none        map-file <wgpm_read_name>
 *    now <m0,m1,m2,m3> | unknown             next <masks> | unknown (<next source>)
 *    next-differs yes | no
 *    pending <masks> untried | tried | none   overridden yes | no
 *    factory <masks> known | unknown
 *    health SE<se>.SA<sa> <5 x wgpm_health_name, WGP 0..4>   (four lines)
 *    health-record <wgpm_read_name> outcome <none|promoted|rejected> runs <mhz>/<mhz>
 *    cu se0 <n> se1 <n> total <n> imbalance yes | no | unknown   (of the map shown)
 */
static inline int wgpb_status(const struct wgpb_cfg *c, FILE *f)
{
	static const char *const pst[] = { "none", "untried", "tried" };
	struct wgpm_state s;
	struct wgpm_cfg mc;
	char m[40];
	int sa, w;

	wgpb_map_cfg(c, &mc);
	wgpm_load(&mc, &s);
	if (s.boot == WGPM_BOOT_APPLIED)
		fprintf(f, "source %s\n", wgpv_source_name(s.boot_source));
	else if (s.boot == WGPM_BOOT_NOT_APPLIED)
		fprintf(f, "source not-applied (decided %s)\n", wgpv_source_name(s.boot_source));
	else
		fprintf(f, "source none (no %s)\n", WGPB_SOURCE_NAME);
	fprintf(f, "status %s\n", wgpm_status_name(s.status));
	if (s.board_ok)
		fprintf(f, "board 0x%08x %s\n", (unsigned)s.board_id, s.board_from);
	else
		fprintf(f, "board none\n");
	fprintf(f, "map-file %s\n", wgpm_read_name(s.map_read));
#if WGPB_MUTATION == 13 /* control 13: the map shown printed as what runs now */
	wgpb_masks_str(s.shown, m, sizeof m);
	fprintf(f, "now %s\n", s.shown_known ? m : "unknown");
#else
	wgpb_masks_str(s.now, m, sizeof m);
	fprintf(f, "now %s\n", s.now_known ? m : "unknown");
#endif
	wgpb_masks_str(s.next, m, sizeof m);
	fprintf(f, "next %s (%s)\n", s.next_known ? m : "unknown", wgpv_source_name(s.next_source));
	fprintf(f, "next-differs %s\n", s.next_differs ? "yes" : "no");
	wgpb_masks_str(s.pending_masks, m, sizeof m);
	if (s.pending)
		fprintf(f, "pending %s %s\n", m, pst[s.var.pending_state <= WGPV_TRIED ? s.var.pending_state : 0]);
	else
		fprintf(f, "pending none\n");
	fprintf(f, "overridden %s\n", s.overridden ? "yes" : "no");
	wgpb_masks_str(s.factory, m, sizeof m);
	if (s.factory_known)
		fprintf(f, "factory %s known\n", m);
	else
		fprintf(f, "factory unknown\n");
	for (sa = 0; sa < WGPV_NUM_SA; sa++) {
		fprintf(f, "health SE%d.SA%d", sa / 2, sa % 2);
		for (w = 0; w < WGPM_WGPS; w++)
			fprintf(f, " %s", wgpm_health_name((enum wgpm_health)s.wgp[sa][w].health));
		fprintf(f, "\n");
	}
	fprintf(f, "health-record %s outcome %s runs %u/%u\n", wgpm_read_name(s.health_read),
		wgpb_outcome_name((enum wgpm_outcome)s.health.last_outcome), s.health.run_mhz[0],
		s.health.run_mhz[1]);
	if (s.totals_known)
		fprintf(f, "cu se0 %u se1 %u total %u imbalance %s\n", s.cu_se[0], s.cu_se[1], s.cu_total,
			s.imbalance ? "yes" : "no");
	else
		fprintf(f, "cu unknown\n");
	return 0;
}

/* wgp_map.h's result as wgp-boot's exit: 0 done; 3 a write failed (the map's, or restore's
 * wgp-health); 1 any other refusal. */
static inline int wgpb_map_exit(enum wgpm_err e)
{
	if (e == WGPM_OK)
		return 0;
	return (e == WGPM_E_WRITE || e == WGPM_E_HEALTH_WRITE) ? 3 : 1;
}

/*
 * set-pending m0,m1,m2,m3: wgp_map.h's wgpm_apply (it checks wgpm_can_apply first: an empty SA, a
 * set patch 0005 refuses, a not-applied boot or no wgp-source, no board id; masks equal to the
 * validated map cancel the pending entry instead), the launcher's "apply". Returns the exit: 0
 * written or unchanged; 1 refused (the reason in msg); 2 masks that do not parse; 3 the write
 * failed. msg ends with the pending entry as the file now holds it.
 */
static inline int wgpb_set_pending(const struct wgpb_cfg *c, const char *arg, char *msg, size_t mn)
{
	struct wgpm_state s;
	struct wgpm_cfg mc;
	wgpv_u8 m[WGPV_NUM_SA];
	enum wgpm_err e;
	char why[200], p[40];
	int rc;

	if (!wgpb_parse_masks(arg, m)) {
		snprintf(msg, mn, "set-pending: '%s' is not m0,m1,m2,m3 (hex)", arg);
		return 2;
	}
	wgpb_map_cfg(c, &mc);
	e = wgpm_apply(&mc, m, why, sizeof why);
	rc = wgpb_map_exit(e);
#if WGPB_MUTATION == 9 /* control 9: a refusal reported as written */
	if (rc == 1)
		rc = 0;
#elif WGPB_MUTATION == 10 /* control 10: a failed write reported as a refusal */
	if (rc == 3)
		rc = 1;
#endif
	wgpm_load(&mc, &s);
	wgpb_masks_str(s.pending_masks, p, sizeof p);
	snprintf(msg, mn, "set-pending 0x%02x,0x%02x,0x%02x,0x%02x: %s; pending %s%s", m[0], m[1], m[2], m[3],
		 why, s.pending ? p : "none", !s.pending ? "" : s.var.pending_state == WGPV_TRIED ? " tried" :
		 " untried");
	return rc;
}

/* cancel-pending: wgp_map.h's wgpm_cancel_pending. Exit 0 done or nothing pending; 3 the write
 * failed. */
static inline int wgpb_cancel_pending(const struct wgpb_cfg *c, char *msg, size_t mn)
{
	struct wgpm_cfg mc;
	char why[200];

	wgpb_map_cfg(c, &mc);
#if WGPB_MUTATION == 11 /* control 11: cancel-pending does nothing */
	snprintf(why, sizeof why, "skipped");
	snprintf(msg, mn, "cancel-pending: %s", why);
	return 0;
#else
	{
		int rc = wgpb_map_exit(wgpm_cancel_pending(&mc, why, sizeof why));

		snprintf(msg, mn, "cancel-pending: %s", why);
		return rc;
	}
#endif
}

/* restore-factory: wgp_map.h's wgpm_restore_factory (never gated by the boot's source). Exit 0
 * done; 1 refused (no board id); 3 the map's or wgp-health's write failed. */
static inline int wgpb_restore_factory(const struct wgpb_cfg *c, char *msg, size_t mn)
{
	struct wgpm_cfg mc;
	char why[200];
	int rc;

	wgpb_map_cfg(c, &mc);
#if WGPB_MUTATION == 12 /* control 12: restore-factory only cancels the pending map */
	rc = wgpb_map_exit(wgpm_cancel_pending(&mc, why, sizeof why));
#else
	rc = wgpb_map_exit(wgpm_restore_factory(&mc, why, sizeof why));
#endif
	snprintf(msg, mn, "restore-factory: %s", why);
	return rc;
}

#pragma GCC diagnostic pop

#endif /* ARIEL_WGP_BOOT_H */
