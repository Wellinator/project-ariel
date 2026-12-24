// SPDX-License-Identifier: MIT
/*
 * Project Ariel - host test of os/init/wgp_boot.h, wgp-boot's logic: amdgpu loaded by the
 * bring-up with the user's WGP map from a file (sdk/PROPOSAL-cu-map-boot.md, amendment 1, "Checks
 * and board cases", CPU). CPU only, make check-wgp-boot. The decision itself (system/libs/wgp_var.h)
 * is test_wgp_var.c's; this test judges what wgp-boot does around it.
 *
 * Each case runs wgpb_boot() (or a gate) on its own temporary folder: the data folder, /run/ariel,
 * a fake /proc/cmdline, a fake /sys (DMI product_uuid, board_serial, eth0's address) and a fake
 * modprobe, a shell script that records its arguments, a copy of the map file as it is at the
 * moment modprobe runs (the order of the write and the load), and exits with a chosen status. The
 * device count is a callback with a chosen value; fsync and rename are callbacks that can fail.
 *
 * Cases: the file states (none, factory, pending untried and tried, validated raised and demoted,
 * one-shot, refused by the decoder); a failed fsync, a failed rename, an unequal read-back (each:
 * the fused map, no option, no temporary file left); the ESP switch; the command line's mask (the
 * last of two, the '-' spelling, an invalid one); no data partition; another board's id and no
 * board id; the ESP switch with a command-line mask (the empty option); a modprobe failure and a
 * count mismatch (not-applied); the gates (promote, clear-counter, end-oneshot) after applied and
 * not-applied boots; the board id's placeholders; the parser of the mask value; the test crash of
 * ARIEL/wgp-test-crash (point 8: after the tried mark of a pending and a one-shot map only, the map
 * file durable when it fires, no modprobe; the next boot rolls back with no second crash; none after
 * a counter write, a failed write or without the switch; a crash write that returns; the real write
 * path's "b" to the sysrq file). The crash is a callback that records the call and the map file.
 * Controls (WGPB_MUTATION): 1 modprobe before the needed write: "[bad] order"; 2 the file read when
 * the command line has a mask: "[bad] cmdline"; 3 a gate ignores not-applied: "[bad] gate"; 4 a
 * placeholder product_uuid taken as the board id: "[bad] boardid"; 5 the crash fired after any
 * needed write (a counter write, the next boot's drop): "[bad] crash"; 6 reject ignores the boot's
 * source (wgp_var.h's control 10): "[bad] reject"; 7 factory-record takes a non-fused source: "[bad]
 * factory"; 8 health-record writes "promoted" whatever the outcome: "[bad] outcome"; 9
 * set-pending reports a refusal as written: "[bad] refuse"; 10 set-pending reports a failed write
 * as a refusal: "[bad] writefail"; 11 cancel-pending does nothing: "[bad] cancel"; 12
 * restore-factory only cancels the pending map: "[bad] restore"; 13 status prints the map shown as
 * what runs now: "[bad] status"; 14 health-record ignores a failed WGP off the map (a judged one,
 * --judge-wgp): "[bad] place".
 * Point 9's cases (the check at the end of the bring-up): reject after a pending boot (done, the
 * next start validated), after validated, fallback-validated, cmdline and not-applied boots
 * (refused, the file unchanged); health-record promoted at 1000 / 2000 MHz (every tested WGP
 * passed, the others untested, the factory map kept), rejected with one WRONG and one LOW WGP named
 * (only those failed), rejected with a WGP off the map named LOW by --judge-wgp (only that WGP
 * failed, the map's WGPs passed), rejected with no WGP named (a hang: the whole map failed, a WGP outside it
 * keeps its result), rejected with no run (results unchanged), refused after a validated boot and
 * for an unreadable log; factory-record after fused and fallback-fused boots (a scattered map, the
 * second run unchanged, another board's record replaced), refused after validated, pending and
 * cmdline boots and for a cu_bitmap the rules refuse (a lone CU bit, a CU above WGP 4, an empty SA,
 * a count other than cu_active_number, 1 SE), and with no amdgpu device (nothing recorded).
 * Point 10's cases (the board batch's commands): set-pending on a validated boot (an untried
 * pending map, the validated map kept; status's fields: now from this boot's report, next, the
 * pending entry, the factory map, the health lines, the CU totals), refused for an empty SA and
 * after a not-applied boot (the file unchanged), masks that do not parse (2), a failed write (3);
 * cancel-pending; restore-factory (validated and pending cleared).
 * Exit 0 = no [bad] line.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../os/init/wgp_boot.h"

/* The case folders are short; messages may be cut. */
#pragma GCC diagnostic ignored "-Wformat-truncation"

static int g_bad;

static void bad(const char *tag, const char *fmt, ...)
{
	va_list ap;

	if (g_bad < 200) {
		printf("[bad] %s: ", tag);
		va_start(ap, fmt);
		vprintf(fmt, ap);
		va_end(ap);
		printf("\n");
	}
	g_bad++;
}

/* The device count (point 4) and the durable write's calls, per case. */
static unsigned g_cu;
static int g_cu_fail, g_cu_calls;
static int g_fail_fsync, g_fail_rename, g_corrupt;

static int fake_cu(const struct wgpb_cfg *c, unsigned *n)
{
	(void)c;
	g_cu_calls++;
	if (g_cu_fail)
		return -1;
	*n = g_cu;
	return 0;
}

static int fake_fsync(int fd)
{
	if (g_fail_fsync) {
		errno = EIO;
		return -1;
	}
	return fsync(fd);
}

static int fake_rename(const char *from, const char *to)
{
	if (g_fail_rename) {
		errno = EIO;
		return -1;
	}
	if (rename(from, to) != 0)
		return -1;
	if (g_corrupt) { /* the read-back sees other bytes */
		int fd = open(to, O_WRONLY);
		char x = 0x55;

		if (fd >= 0) {
			if (pwrite(fd, &x, 1, 12) != 1)
				bad("setup", "corrupt write");
			close(fd);
		}
	}
	return 0;
}

/* Point 8's crash: the calls, the map file at the call, and what the fake returns (0: crashed). */
static int g_crash_calls, g_crash_ret;
static wgpv_u8 g_crash_map[64];
static ssize_t g_crash_len;
static ssize_t map_now(wgpv_u8 *b);

static int fake_crash(const struct wgpb_cfg *c, char *why, size_t wn)
{
	(void)c;
	g_crash_calls++;
	g_crash_len = map_now(g_crash_map);
	snprintf(why, wn, "the test's crash returned %d", g_crash_ret);
	return g_crash_ret;
}

/* Point 9's device read: the layout and cu_bitmap per case; WGPB_NO_DEVICE for none. */
static struct wgpb_bitmap g_bm;
static int g_bm_ret, g_bm_calls;

static int fake_bitmap(const struct wgpb_cfg *c, struct wgpb_bitmap *b)
{
	(void)c;
	g_bm_calls++;
	if (g_bm_ret == 0)
		*b = g_bm;
	return g_bm_ret;
}

int wgpb_cu_bitmap_dev(const struct wgpb_cfg *c, struct wgpb_bitmap *b)
{
	(void)c;
	(void)b;
	bad("setup", "wgpb_cu_bitmap_dev called");
	return -1;
}

/* The real device read is never reached here (every case sets cu_count). */
int wgpb_cu_count_dev(const struct wgpb_cfg *c, unsigned *n)
{
	(void)c;
	(void)n;
	bad("setup", "wgpb_cu_count_dev called");
	return -1;
}

static char g_base[256];
static char T[512], D[600], R[600], S[600], CMD[600], MP[600];
static struct wgpb_cfg C;
static int g_case;

static void put(const char *path, const void *b, size_t n)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(b, 1, n, f) != n) {
		bad("setup", "write %s", path);
		if (f)
			fclose(f);
		return;
	}
	fclose(f);
}

static void puts_file(const char *path, const char *s)
{
	put(path, s, strlen(s));
}

static ssize_t get(const char *path, void *b, size_t n)
{
	return wgpb_read_file(path, b, n);
}

static int exists(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0;
}

static void pathf(char *out, size_t n, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(out, n, fmt, ap);
	va_end(ap);
}

static void mkdirs(const char *p)
{
	char b[700], *s;

	snprintf(b, sizeof b, "%s", p);
	for (s = b + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			mkdir(b, 0755);
			*s = '/';
		}
	mkdir(b, 0755);
}

/* A random UUID (not a firmware default). */
#define UUID_REAL "8f3c2a71-5b9e-4d06-a1c4-7e29d05b6f13"
#define UUID_AMI "03000200-0400-0500-0006-000700080009"
#define MAC "00:e0:4c:68:01:02"

/* A fresh folder for one case: real DMI values (product_uuid), no cmdline mask, modprobe exit 0. */
static void setup(const char *name)
{
	char p[700], script[2048];

	g_case++;
	pathf(T, sizeof T, "%s/%02d-%s", g_base, g_case, name);
	pathf(D, sizeof D, "%s/data", T);
	pathf(R, sizeof R, "%s/run", T);
	pathf(S, sizeof S, "%s/sys", T);
	pathf(CMD, sizeof CMD, "%s/cmdline", T);
	pathf(MP, sizeof MP, "%s/modprobe", T);
	mkdirs(D);
	mkdirs(R);
	pathf(p, sizeof p, "%s/class/dmi/id", S);
	mkdirs(p);
	pathf(p, sizeof p, "%s/class/net/eth0", S);
	mkdirs(p);
	pathf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	puts_file(p, UUID_REAL "\n");
	pathf(p, sizeof p, "%s/class/dmi/id/board_serial", S);
	puts_file(p, "Default string\n");
	pathf(p, sizeof p, "%s/class/net/eth0/address", S);
	puts_file(p, MAC "\n");
	puts_file(CMD, "console=ttyS0,115200 console=tty0 amdgpu.vm_unmap_explicit_sync=1\n");
	snprintf(script, sizeof script,
		 "#!/bin/sh\n"
		 "printf '%%s\\n' \"$*\" > '%s/mp.argv'\n"
		 "if [ -f '%s/wgp-map' ]; then cat '%s/wgp-map' > '%s/mp.map'; else : > '%s/mp.nomap'; fi\n"
		 "[ -e '%s/wgp-map.tmp' ] && : > '%s/mp.tmp-present'\n"
		 "exit $(cat '%s/mp.exit' 2>/dev/null || echo 0)\n",
		 T, D, D, T, T, D, T, T);
	puts_file(MP, script);
	chmod(MP, 0755);
	wgpb_cfg_default(&C);
	C.data_dir = D;
	C.run_dir = R;
	C.cmdline = CMD;
	C.sys = S;
	C.dev = T;
	C.modprobe = MP;
	C.cu_count = fake_cu;
	C.fsync_fn = fake_fsync;
	C.rename_fn = fake_rename;
	C.crash_fn = fake_crash;
	C.cu_bitmap = fake_bitmap;
	memset(&g_bm, 0, sizeof g_bm);
	g_bm_ret = WGPB_NO_DEVICE;
	g_bm_calls = 0;
	g_crash_calls = 0;
	g_crash_ret = 0;
	g_crash_len = -1;
	g_cu = 24;
	g_cu_fail = 0;
	g_cu_calls = 0;
	g_fail_fsync = g_fail_rename = g_corrupt = 0;
}

static wgpv_u32 id_of(const char *s)
{
	return wgpv_crc32((const wgpv_u8 *)s, (wgpv_u32)strlen(s));
}

static void set4(wgpv_u8 *m, unsigned a, unsigned b, unsigned c, unsigned d)
{
	m[0] = (wgpv_u8)a; m[1] = (wgpv_u8)b; m[2] = (wgpv_u8)c; m[3] = (wgpv_u8)d;
}

static void var_init(struct wgpv_var *v, wgpv_u32 id)
{
	memset(v, 0, sizeof *v);
	v->board_id = id;
}

static void put_var(const struct wgpv_var *v, wgpv_u8 *bytes)
{
	char p[700];

	wgpv_encode(v, bytes);
	pathf(p, sizeof p, "%s/wgp-map", D);
	put(p, bytes, WGPV_SIZE);
}

/* The map file now (n bytes in b); -1 absent. */
static ssize_t map_now(wgpv_u8 *b)
{
	char p[700];

	pathf(p, sizeof p, "%s/wgp-map", D);
	return get(p, b, 64);
}

static void line_of(const char *file, int idx, char *out, size_t n)
{
	char p[700], buf[2048], *s;
	ssize_t r;
	int i;

	out[0] = 0;
	pathf(p, sizeof p, "%s/%s", T, file);
	r = get(p, buf, sizeof buf - 1);
	if (r < 0)
		return;
	buf[r] = 0;
	s = buf;
	for (i = 0; i < idx && s; i++) {
		s = strchr(s, '\n');
		if (s)
			s++;
	}
	if (!s)
		return;
	s[strcspn(s, "\n")] = 0;
	snprintf(out, n, "%s", s);
}

static void argv_is(const char *tag, const char *want)
{
	char got[256];

	line_of("mp.argv", 0, got, sizeof got);
	if (strcmp(got, want))
		bad(tag, "case %s: modprobe '%s', want '%s'", T + strlen(g_base) + 1, got, want);
}

static void source_is(const char *tag, const char *want)
{
	char got[256];

	line_of("run/wgp-source", 0, got, sizeof got);
	if (strcmp(got, want))
		bad(tag, "case %s: wgp-source '%s', want '%s'", T + strlen(g_base) + 1, got, want);
}

/* The file after the boot equals want (32 bytes), and modprobe saw that same file (the write came
 * first); no temporary file at modprobe's time or after. */
static void written_before_modprobe(const char *tag, const wgpv_u8 *want)
{
	wgpv_u8 now[64], seen[64];
	char p[700];
	ssize_t n, s;

	n = map_now(now);
	pathf(p, sizeof p, "%s/mp.map", T);
	s = get(p, seen, sizeof seen);
	if (n != WGPV_SIZE || memcmp(now, want, WGPV_SIZE))
		bad("case", "case %s: the map file is not the decision's bytes", T + strlen(g_base) + 1);
	if (s != WGPV_SIZE || memcmp(seen, want, WGPV_SIZE))
		bad(tag, "case %s: modprobe ran before the map file held the decision's bytes",
		    T + strlen(g_base) + 1);
	pathf(p, sizeof p, "%s/mp.tmp-present", T);
	if (exists(p))
		bad(tag, "case %s: wgp-map.tmp present when modprobe ran", T + strlen(g_base) + 1);
	pathf(p, sizeof p, "%s/wgp-map.tmp", D);
	if (exists(p))
		bad("case", "case %s: wgp-map.tmp left", T + strlen(g_base) + 1);
}

static void unchanged(const char *tag, const wgpv_u8 *before)
{
	wgpv_u8 now[64];
	char p[700];

	if (map_now(now) != WGPV_SIZE || memcmp(now, before, WGPV_SIZE))
		bad(tag, "case %s: the map file changed", T + strlen(g_base) + 1);
	pathf(p, sizeof p, "%s/wgp-map.tmp", D);
	if (exists(p))
		bad(tag, "case %s: wgp-map.tmp left", T + strlen(g_base) + 1);
}

static int boot(int want_rc)
{
	struct wgpb_result r;
	char line[512], p[700];
	int rc = wgpb_boot(&C, &r);

	wgpb_summary(&r, line, sizeof line);
	printf("[case] %s: rc %d: %s\n", T + strlen(g_base) + 1, rc, line);
	if (rc == WGPB_CRASHED && (!strstr(line, "crashed before modprobe") || strstr(line, "modprobe amdgpu")))
		bad("crash", "case %s: the crashed boot's summary '%s'", T + strlen(g_base) + 1, line);
	if (rc != want_rc)
		bad(rc == WGPB_CRASHED || want_rc == WGPB_CRASHED ? "crash" : "case", "case %s: rc %d, want %d",
		    T + strlen(g_base) + 1, rc, want_rc);
	pathf(p, sizeof p, "%s/wgp-test-crash", R);
	if (g_crash_calls && !exists(p))
		bad("crash", "case %s: a crash without the switch", T + strlen(g_base) + 1);
	return rc;
}

static const wgpv_u8 M36[4] = { 0x1f, 0x0f, 0x1f, 0x0f };  /* 18 WGPs, 36 CUs */
static const wgpv_u8 MGAP[4] = { 0x17, 0x0f, 0x1d, 0x0f }; /* 16 WGPs, 32 CUs */
#define OPT36 "amdgpu ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f"
#define OPTGAP "amdgpu ariel_wgp_mask=0x17,0x0f,0x1d,0x0f"

/* ---- the file states ---- */

static void file_states(void)
{
	struct wgpv_var v, nv;
	wgpv_u8 b[32], want[32];
	wgpv_u32 id = id_of(UUID_REAL);

	setup("no-file");
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	if (g_cu_calls)
		bad("case", "no-file: the count read for a fused source");
	if (map_now(b) >= 0)
		bad("case", "no-file: a map file was made");

	setup("factory");
	var_init(&v, id);
	put_var(&v, b);
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	setup("pending-untried");
	var_init(&v, id);
	set4(v.validated, 0x17, 0x0f, 0x1d, 0x0f);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	argv_is("case", OPT36);
	source_is("case", "pending");
	nv = v;
	nv.pending_state = WGPV_TRIED;
	wgpv_encode(&nv, want);
	written_before_modprobe("order", want);

	setup("pending-tried");
	var_init(&v, id);
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_TRIED;
	put_var(&v, b);
	g_cu = 32;
	boot(0);
	argv_is("case", OPTGAP);
	source_is("case", "fallback-validated");
	nv = v;
	nv.pending_state = WGPV_NONE;
	memset(nv.pending, 0, 4);
	nv.counter = 1;
	wgpv_encode(&nv, want);
	written_before_modprobe("order", want);

	setup("validated-raise");
	var_init(&v, id);
	memcpy(v.validated, M36, 4);
	v.counter = 2;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	argv_is("case", OPT36);
	source_is("case", "validated");
	nv = v;
	nv.counter = 3;
	wgpv_encode(&nv, want);
	written_before_modprobe("order", want);

	setup("validated-demote");
	var_init(&v, id);
	memcpy(v.validated, M36, 4);
	v.counter = 3;
	put_var(&v, b);
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fallback-fused");
	nv = v;
	memset(nv.validated, 0, 4);
	nv.counter = 0;
	nv.flags = WGPV_FLAG_DEMOTED;
	wgpv_encode(&nv, want);
	written_before_modprobe("order", want);
	if (g_cu_calls)
		bad("case", "validated-demote: the count read for a fused source");

	setup("oneshot-untried");
	var_init(&v, id);
	memcpy(v.validated, MGAP, 4);
	memcpy(v.oneshot, M36, 4);
	v.oneshot_state = WGPV_UNTRIED;
	v.counter = 1;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	argv_is("case", OPT36);
	source_is("case", "oneshot");
	nv = v;
	nv.oneshot_state = WGPV_TRIED;
	wgpv_encode(&nv, want);
	written_before_modprobe("order", want);

	setup("refused-crc");
	var_init(&v, id);
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	b[30] ^= 0x01;
	{
		char p[700];

		pathf(p, sizeof p, "%s/wgp-map", D);
		put(p, b, 32);
	}
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	setup("short-file");
	{
		char p[700];

		pathf(p, sizeof p, "%s/wgp-map", D);
		put(p, "AWGP", 4);
	}
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
}

/* ---- the durable write's failures ---- */

static void write_failures(void)
{
	static const char *const names[] = { "fsync-fails", "rename-fails", "readback-unequal" };
	struct wgpv_var v;
	wgpv_u8 b[32];
	int i;

	for (i = 0; i < 3; i++) {
		char p[700];

		setup(names[i]);
		var_init(&v, id_of(UUID_REAL));
		memcpy(v.validated, MGAP, 4);
		memcpy(v.pending, M36, 4);
		v.pending_state = WGPV_UNTRIED;
		put_var(&v, b);
		g_fail_fsync = i == 0;
		g_fail_rename = i == 1;
		g_corrupt = i == 2;
		g_cu = 36;
		boot(0);
		argv_is("case", "amdgpu ariel_wgp_mask=");
		source_is("case", "fallback-fused");
		if (g_cu_calls)
			bad("case", "%s: the count read for a fused source", names[i]);
		pathf(p, sizeof p, "%s/wgp-map.tmp", D);
		if (exists(p))
			bad("case", "%s: wgp-map.tmp left", names[i]);
		if (i < 2)
			unchanged("case", b);
	}
}

/* ---- the switches: the ESP, the command line, no data, the board id ---- */

static void put_pending(wgpv_u8 *b, wgpv_u32 id)
{
	struct wgpv_var v;

	var_init(&v, id);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
}

static void switches(void)
{
	wgpv_u8 b[32];
	char p[700];

	setup("esp-switch");
	put_pending(b, id_of(UUID_REAL));
	pathf(p, sizeof p, "%s/wgp-fused", R);
	puts_file(p, "");
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	setup("cmdline-last-of-two");
	put_pending(b, id_of(UUID_REAL));
	puts_file(CMD, "console=ttyS0 amdgpu.ariel_wgp_mask=0x1f,0x1f,0x1f,0x1f quiet "
		       "amdgpu.ariel_wgp_mask=0x17,0x0f,0x1d,0x0f ttm.pages_limit=3670016\n");
	g_cu = 32;
	boot(0);
	argv_is("cmdline", "amdgpu");
	source_is("cmdline", "cmdline");
	unchanged("cmdline", b);
	if (g_cu_calls != 1)
		bad("cmdline", "cmdline: the count not checked");

	setup("cmdline-dash");
	put_pending(b, id_of(UUID_REAL));
	puts_file(CMD, "amdgpu.ariel-wgp-mask=\"1f,f,1f,f\"\n");
	g_cu = 36;
	boot(0);
	argv_is("cmdline", "amdgpu");
	source_is("cmdline", "cmdline");
	unchanged("cmdline", b);

	setup("cmdline-invalid");
	put_pending(b, id_of(UUID_REAL));
	puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x00,0x1f,0x1f\n");
	boot(0);
	argv_is("cmdline", "amdgpu ariel_wgp_mask=");
	source_is("cmdline", "fused");
	unchanged("cmdline", b);

	setup("cmdline-empty");
	put_pending(b, id_of(UUID_REAL));
	puts_file(CMD, "amdgpu.ariel_wgp_mask=\n");
	boot(0);
	argv_is("cmdline", "amdgpu ariel_wgp_mask=");
	source_is("cmdline", "fused");
	unchanged("cmdline", b);

	setup("esp-switch-and-cmdline");
	put_pending(b, id_of(UUID_REAL));
	puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f\n");
	pathf(p, sizeof p, "%s/wgp-fused", R);
	puts_file(p, "");
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	setup("no-data");
	C.no_data = 1;
	puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f\n");
	pathf(D, sizeof D, "%s/absent", T);
	C.data_dir = D;
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");

	setup("other-board");
	put_pending(b, id_of("another board's uuid"));
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	setup("no-board-id");
	put_pending(b, id_of(UUID_REAL));
	pathf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	puts_file(p, "FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF\n");
	pathf(p, sizeof p, "%s/class/net/eth0/address", S);
	unlink(p);
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);
}

/* ---- applied or not ---- */

/* ---- the test crash (point 8, board case V3b) ---- */

static void crash_switch(void)
{
	char p[700];

	pathf(p, sizeof p, "%s/wgp-test-crash", R);
	puts_file(p, "");
}

static void no_modprobe(const char *what)
{
	char p[700];

	pathf(p, sizeof p, "%s/mp.argv", T);
	if (exists(p))
		bad("crash", "%s: modprobe ran after the crash", what);
	pathf(p, sizeof p, "%s/run/wgp-source", T);
	if (exists(p))
		bad("crash", "%s: wgp-source written after the crash", what);
}

/* The first boot of an untried entry crashes once, with the tried mark already in the file; the
 * next boot (the same folder, the switch still set) rolls back with no second crash. */
static void crash_then_rollback(const char *name, int oneshot)
{
	struct wgpv_var v, nv;
	wgpv_u8 b[32], want[32];
	wgpv_u32 id = id_of(UUID_REAL);

	setup(name);
	var_init(&v, id);
	memcpy(v.validated, MGAP, 4);
	v.counter = 1;
	if (oneshot) {
		memcpy(v.oneshot, M36, 4);
		v.oneshot_state = WGPV_UNTRIED;
	} else {
		memcpy(v.pending, M36, 4);
		v.pending_state = WGPV_UNTRIED;
	}
	put_var(&v, b);
	crash_switch();
	g_cu = 36;
	boot(WGPB_CRASHED);
	nv = v;
	if (oneshot)
		nv.oneshot_state = WGPV_TRIED;
	else
		nv.pending_state = WGPV_TRIED;
	wgpv_encode(&nv, want);
	if (g_crash_calls != 1)
		bad("crash", "%s: %d crash calls, want 1", name, g_crash_calls);
	if (g_crash_len != WGPV_SIZE || memcmp(g_crash_map, want, WGPV_SIZE))
		bad("crash", "%s: the map file did not hold the tried mark when the crash fired", name);
	no_modprobe(name);

	/* the next boot: the tried entry dropped, the validated map counted, no crash */
	g_cu = 32;
	boot(0);
	if (g_crash_calls != 1)
		bad("crash", "%s: the next boot crashed again (%d calls): a loop", name, g_crash_calls);
	argv_is("crash", OPTGAP);
	source_is("crash", "fallback-validated");
	nv = v;
	if (oneshot) {
		nv.oneshot_state = WGPV_NONE;
		memset(nv.oneshot, 0, 4);
	} else {
		nv.pending_state = WGPV_NONE;
		memset(nv.pending, 0, 4);
	}
	nv.counter = 2;
	wgpv_encode(&nv, want);
	written_before_modprobe("crash", want);
}

static void crashes(void)
{
	struct wgpv_var v;
	wgpv_u8 b[32];
	char p[700], l[256];

	crash_then_rollback("crash-pending", 0);
	crash_then_rollback("crash-oneshot", 1);

	/* a validated boot's counter write: no crash (control 5 fires one) */
	setup("crash-counter-write");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	v.counter = 1;
	put_var(&v, b);
	crash_switch();
	g_cu = 36;
	boot(0);
	source_is("crash", "validated");
	if (g_crash_calls)
		bad("crash", "crash-counter-write: a crash after a counter write");

	/* the tried mark not written (fsync fails): the fused map, no crash */
	setup("crash-write-fails");
	put_pending(b, id_of(UUID_REAL));
	crash_switch();
	g_fail_fsync = 1;
	boot(0);
	source_is("crash", "fallback-fused");
	if (g_crash_calls)
		bad("crash", "crash-write-fails: a crash with no tried mark written");

	/* the switch off: the pending map boots as usual */
	setup("crash-no-switch");
	put_pending(b, id_of(UUID_REAL));
	g_cu = 36;
	boot(0);
	source_is("crash", "pending");
	if (g_crash_calls)
		bad("crash", "crash-no-switch: a crash without the switch");

	/* the crash's write returns (no reset): the boot goes on with the pending map, said in the reason */
	setup("crash-returns");
	put_pending(b, id_of(UUID_REAL));
	crash_switch();
	g_crash_ret = -1;
	g_cu = 36;
	boot(0);
	argv_is("crash", OPT36);
	source_is("crash", "pending");
	line_of("run/wgp-source", 6, l, sizeof l);
	if (g_crash_calls != 1 || !strstr(l, "ARIEL/wgp-test-crash: the test's crash returned -1"))
		bad("crash", "crash-returns: %d calls, '%s'", g_crash_calls, l);

	/* the real write path, on a plain file standing for /proc/sysrq-trigger: exactly "b" written,
	 * the write returned (a file does not reset), so the boot goes on and says so */
	setup("crash-sysrq-file");
	put_pending(b, id_of(UUID_REAL));
	crash_switch();
	pathf(p, sizeof p, "%s/sysrq-trigger", T);
	puts_file(p, "");
	C.sysrq = p;
	C.crash_fn = NULL;
	g_cu = 36;
	boot(0);
	source_is("crash", "pending");
	{
		char got[8];
		ssize_t n = get(p, got, sizeof got);

		if (n != 1 || got[0] != 'b')
			bad("crash", "crash-sysrq-file: the file holds %zd bytes, want \"b\"", n);
	}
	line_of("run/wgp-source", 6, l, sizeof l);
	if (!strstr(l, "returned 1 (no error): no reset"))
		bad("crash", "crash-sysrq-file: reason '%s'", l);
}

static void applied_or_not(void)
{
	wgpv_u8 b[32];
	char p[700], l[256];

	setup("modprobe-fails");
	put_pending(b, id_of(UUID_REAL));
	pathf(p, sizeof p, "%s/mp.exit", T);
	puts_file(p, "1\n");
	g_cu = 36;
	boot(1);
	source_is("case", "not-applied");
	line_of("run/wgp-source", 1, l, sizeof l);
	if (strcmp(l, "decided pending"))
		bad("case", "modprobe-fails: '%s'", l);
	if (g_cu_calls)
		bad("case", "modprobe-fails: the count read after a failed modprobe");

	setup("count-mismatch");
	put_pending(b, id_of(UUID_REAL));
	g_cu = 24; /* patch 0005 refused or rolled back the masks */
	boot(1);
	source_is("case", "not-applied");
	line_of("run/wgp-source", 4, l, sizeof l);
	if (strcmp(l, "cu 24 expected 36"))
		bad("case", "count-mismatch: '%s'", l);

	setup("no-render-node");
	put_pending(b, id_of(UUID_REAL));
	g_cu_fail = 1;
	boot(1);
	source_is("case", "not-applied");

	setup("fused-modprobe-fails");
	pathf(p, sizeof p, "%s/mp.exit", T);
	puts_file(p, "1\n");
	boot(1);
	source_is("case", "fused");
}

/* ---- the gates ---- */

static void gates(void)
{
	struct wgpv_var v, nv;
	wgpv_u8 b[32], want[32];
	char msg[256];
	int r;

	/* promote after an applied pending boot */
	setup("promote-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	v.flags = WGPV_FLAG_DEMOTED;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_PROMOTE, msg, sizeof msg);
	printf("[case] %s: gate %d: %s\n", T + strlen(g_base) + 1, r, msg);
	var_init(&nv, id_of(UUID_REAL));
	memcpy(nv.validated, M36, 4);
	wgpv_encode(&nv, want);
	if (r != 0)
		bad("case", "promote after pending refused: %s", msg);
	if (map_now(b) != 32 || memcmp(b, want, 32))
		bad("case", "promote: the file is not the promoted map");

	/* promote after the same boot not applied (the count did not match) */
	setup("promote-not-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	g_cu = 24;
	boot(1);
	map_now(b);
	r = wgpb_gate(&C, WGPB_PROMOTE, msg, sizeof msg);
	printf("[case] %s: gate %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 1)
		bad("gate", "promote after not-applied: %d (%s)", r, msg);
	unchanged("gate", b);

	/* clear-counter: after validated (done), after not-applied and after cmdline (refused) */
	setup("clear-validated");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_CLEAR_COUNTER, msg, sizeof msg);
	nv = v;
	nv.counter = 0;
	wgpv_encode(&nv, want);
	if (r != 0 || map_now(b) != 32 || memcmp(b, want, 32))
		bad("case", "clear-counter after validated: %d (%s)", r, msg);

	setup("clear-not-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	g_cu = 24;
	boot(1);
	map_now(b);
	r = wgpb_gate(&C, WGPB_CLEAR_COUNTER, msg, sizeof msg);
	if (r != 1)
		bad("gate", "clear-counter after not-applied: %d (%s)", r, msg);
	unchanged("gate", b);

	setup("clear-cmdline");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	v.counter = 2;
	put_var(&v, b);
	puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f\n");
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_CLEAR_COUNTER, msg, sizeof msg);
	if (r != 1)
		bad("case", "clear-counter after cmdline: %d (%s)", r, msg);
	unchanged("case", b);

	/* end-oneshot after an applied one-shot boot, and after not-applied */
	setup("end-oneshot");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.oneshot, M36, 4);
	v.oneshot_state = WGPV_UNTRIED;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_END_ONESHOT, msg, sizeof msg);
	var_init(&nv, id_of(UUID_REAL));
	memcpy(nv.validated, MGAP, 4);
	wgpv_encode(&nv, want);
	if (r != 0 || map_now(b) != 32 || memcmp(b, want, 32))
		bad("case", "end-oneshot after oneshot: %d (%s)", r, msg);

	setup("end-oneshot-not-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.oneshot, M36, 4);
	v.oneshot_state = WGPV_UNTRIED;
	put_var(&v, b);
	g_cu = 24;
	boot(1);
	map_now(b);
	r = wgpb_gate(&C, WGPB_END_ONESHOT, msg, sizeof msg);
	if (r != 1)
		bad("gate", "end-oneshot after not-applied: %d (%s)", r, msg);
	unchanged("gate", b);

	/* no wgp-source at all (wgp-boot never ran) */
	setup("gate-no-source");
	put_pending(b, id_of(UUID_REAL));
	r = wgpb_gate(&C, WGPB_PROMOTE, msg, sizeof msg);
	if (r != 1)
		bad("case", "promote with no wgp-source: %d (%s)", r, msg);
}

/* ---- the board id ---- */

static void board_ids(void)
{
	static const char *const ph[] = { "", "00000000-0000-0000-0000-000000000000",
		"FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF", "Default string", "To be filled by O.E.M.",
		"To Be Filled By O.E.M.", "Not Specified", "0", "00:00:00:00:00:00" };
	wgpv_u8 b[32];
	const char *from;
	wgpv_u32 id;
	char p[700];
	size_t i;

	for (i = 0; i < sizeof ph / sizeof ph[0]; i++)
		if (!wgpb_placeholder(ph[i]))
			bad(i == 1 ? "boardid" : "case", "'%s' not taken as a placeholder", ph[i]);
	if (wgpb_placeholder(UUID_REAL) || wgpb_placeholder("BC250-A1B2C3") || wgpb_placeholder(MAC))
		bad("case", "a real value taken as a placeholder");

	/* product_uuid real: its CRC */
	setup("id-uuid");
	if (!wgpb_board_id(&C, &id, &from) || id != id_of(UUID_REAL) || strcmp(from, "product_uuid"))
		bad("case", "id from a real product_uuid: 0x%08x %s", (unsigned)id, from);

	/* product_uuid all zero, board_serial real: the serial's CRC; the map file with that id is
	 * applied (control 4 takes the zero uuid and refuses it as another board's) */
	setup("id-serial");
	pathf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	puts_file(p, "00000000-0000-0000-0000-000000000000\n");
	pathf(p, sizeof p, "%s/class/dmi/id/board_serial", S);
	puts_file(p, "PB1234567890\n");
	if (!wgpb_board_id(&C, &id, &from) || id != id_of("PB1234567890") || strcmp(from, "board_serial"))
		bad("boardid", "id with a zero product_uuid: 0x%08x %s", (unsigned)id, from);
	put_pending(b, id_of("PB1234567890"));
	g_cu = 36;
	boot(0);
	source_is("boardid", "pending");

	/* the reported AMI default product_uuid is skipped: board_serial's CRC, and a map file with
	 * the default's id is not applied (another board's, the empty option) */
	setup("id-ami-default");
	pathf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	puts_file(p, UUID_AMI "\n");
	pathf(p, sizeof p, "%s/class/dmi/id/board_serial", S);
	puts_file(p, "PB1234567890\n");
	if (!wgpb_board_id(&C, &id, &from) || id != id_of("PB1234567890") || strcmp(from, "board_serial"))
		bad("case", "id with the AMI default product_uuid: 0x%08x %s", (unsigned)id, from);
	put_pending(b, id_of(UUID_AMI));
	boot(0);
	argv_is("case", "amdgpu ariel_wgp_mask=");
	source_is("case", "fused");
	unchanged("case", b);

	/* both DMI fields placeholders: eth0's address */
	setup("id-mac");
	pathf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	puts_file(p, "00000000-0000-0000-0000-000000000000\n");
	if (!wgpb_board_id(&C, &id, &from) || id != id_of(MAC) || strcmp(from, "eth0"))
		bad("boardid", "id from eth0: 0x%08x %s", (unsigned)id, from);
}

/* ---- the mask value's parser ---- */

static void parser(void)
{
	static const struct { const char *s; int ok; unsigned m0, m1, m2, m3; } t[] = {
		{ "0x17,0x0f,0x1d,0x0f", 1, 0x17, 0x0f, 0x1d, 0x0f },
		{ "17,f,1D,0F", 1, 0x17, 0x0f, 0x1d, 0x0f },
		{ "0X1f,0x1f,0x1f,0x1f", 1, 0x1f, 0x1f, 0x1f, 0x1f },
		{ "0x100,1,1,1", 1, 0xff, 1, 1, 1 },
		{ "", 0, 0, 0, 0, 0 },
		{ "1,2,3", 0, 0, 0, 0, 0 },
		{ "1,2,3,4,5", 0, 0, 0, 0, 0 },
		{ "1,,3,4", 0, 0, 0, 0, 0 },
		{ "0x1g,1,1,1", 0, 0, 0, 0, 0 },
		{ "0x,1,1,1", 0, 0, 0, 0, 0 },
		{ "0x000000001f,1,1,1", 0, 0, 0, 0, 0 }, /* 12 characters */
		{ "1,1,1,1,", 0, 0, 0, 0, 0 },
	};
	size_t i;

	for (i = 0; i < sizeof t / sizeof t[0]; i++) {
		wgpv_u8 m[4] = { 0, 0, 0, 0 };
		int ok = wgpb_parse_masks(t[i].s, m);

		if (ok != t[i].ok || (ok && (m[0] != t[i].m0 || m[1] != t[i].m1 || m[2] != t[i].m2 ||
					     m[3] != t[i].m3)))
			bad("case", "parse '%s': %d %02x,%02x,%02x,%02x", t[i].s, ok, m[0], m[1], m[2], m[3]);
	}
}

/* ---- point 9: reject, health-record, factory-record ---- */

static void reject_cases(void)
{
	struct wgpv_var v, nv;
	struct wgpv_decision d;
	wgpv_u8 b[32], want[32];
	static const wgpv_u8 fz[4] = { 0, 0, 0, 0 };
	char msg[256];
	int r;

	/* after a pending boot whose test failed: the tried entry dropped, validated and counter kept,
	 * and the next start runs the validated map as itself */
	setup("reject-pending");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	v.counter = 1;
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_REJECT, msg, sizeof msg);
	printf("[case] %s: gate %d: %s\n", T + strlen(g_base) + 1, r, msg);
	nv = v;
	wgpv_zero4(nv.pending);
	nv.pending_state = WGPV_NONE;
	wgpv_encode(&nv, want);
	if (r != 0 || map_now(b) != 32 || memcmp(b, want, 32))
		bad("case", "reject after a pending boot: %d (%s)", r, msg);
	wgpv_decide(WGPV_CMD_ABSENT, NULL, b, 32, fz, &d);
	if (d.source != WGPV_SRC_VALIDATED || memcmp(d.masks, MGAP, 4))
		bad("case", "the start after reject: %s", wgpv_source_name(d.source));

	/* refused after a validated boot */
	setup("reject-validated");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	g_cu = 36;
	boot(0);
	map_now(b);
	r = wgpb_gate(&C, WGPB_REJECT, msg, sizeof msg);
	if (r != 1)
		bad("reject", "reject after a validated boot: %d (%s)", r, msg);
	unchanged("reject", b);

	/* refused after a fallback-validated boot (the tried entry already dropped by the boot) */
	setup("reject-fallback");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_TRIED;
	put_var(&v, b);
	g_cu = 32;
	boot(0);
	source_is("case", "fallback-validated");
	map_now(b);
	r = wgpb_gate(&C, WGPB_REJECT, msg, sizeof msg);
	if (r != 1)
		bad("reject", "reject after a fallback-validated boot: %d (%s)", r, msg);
	unchanged("reject", b);

	/* refused after a cmdline boot with an untried pending map in the file: the map kept */
	setup("reject-cmdline");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f\n");
	g_cu = 36;
	boot(0);
	r = wgpb_gate(&C, WGPB_REJECT, msg, sizeof msg);
	if (r != 1)
		bad("reject", "reject after a cmdline boot: %d (%s)", r, msg);
	unchanged("reject", b);

	/* refused after a pending boot that was not applied */
	setup("reject-not-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, MGAP, 4);
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	g_cu = 24;
	boot(1);
	map_now(b);
	r = wgpb_gate(&C, WGPB_REJECT, msg, sizeof msg);
	if (r != 1)
		bad("gate", "reject after not-applied: %d (%s)", r, msg);
	unchanged("gate", b);
}

/* A health test log: "[wgp]" lines as wh_verdict prints them for the map m, the WGP (bad_sa,
 * bad_w) marked `bad` (NULL: none), and a verdict line. */
static void put_log(const char *name, const wgpv_u8 *m, int bad_sa, int bad_w, const char *badword,
		    char *path, size_t pn)
{
	char buf[8192];
	size_t o = 0;
	int sa, w;

	o += (size_t)snprintf(buf + o, sizeof buf - o, "[topo] judged\n");
	for (sa = 0; sa < 4; sa++)
		for (w = 0; w < 5; w++) {
			const char *st = "ok";

			if (!((m[sa] >> w) & 1))
				continue;
			if (badword && sa == bad_sa && w == bad_w)
				st = badword;
			o += (size_t)snprintf(buf + o, sizeof buf - o,
					      "[wgp] SE%d SA%d WGP%-2d (WGP_ID %2d) waves    5120  per repetition min    512, "
					      "SIMD0..3   128   128   128   128  wrong waves 0 words 0  %s\n",
					      sa / 2, sa % 2, w, w, st);
		}
	o += (size_t)snprintf(buf + o, sizeof buf - o, "[verdict] %s\n[end] exit code %d\n",
			      badword ? "FAIL" : "PASS", badword ? 6 : 0);
	pathf(path, pn, "%s/%s", T, name);
	put(path, buf, o);
}

/* This board's wgp-health now (WGPM_RD_OK and *h, or the reason). */
static enum wgpm_read health_now(struct wgpm_health_rec *h)
{
	struct wgpm_cfg mc;

	wgpb_map_cfg(&C, &mc);
	return wgpm_health_read(&mc, 1, id_of(UUID_REAL), h);
}

static void put_health(const struct wgpm_health_rec *h)
{
	struct wgpm_cfg mc;
	char why[200];

	wgpb_map_cfg(&C, &mc);
	if (wgpm_health_write(&mc, h, why, sizeof why) != 0)
		bad("setup", "health write: %s", why);
}

/* A pending boot of M36 (applied, 36 CUs), with an earlier health record: the factory map known
 * (24 CUs), SE1 SA1 WGP4 (off in M36) failed before. */
static void pending_boot_with_health(const char *name)
{
	struct wgpv_var v;
	struct wgpm_health_rec h;
	wgpv_u8 b[32];

	setup(name);
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.pending, M36, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	wgpm_health_empty(&h, id_of(UUID_REAL));
	set4(h.factory, 0x07, 0x07, 0x07, 0x07);
	h.factory_known = 1;
	h.result[3][4] = WGPM_FAILED;
	put_health(&h);
	g_cu = 36;
	boot(0);
	source_is("case", "pending");
}

static void health_cases(void)
{
	struct wgpm_health_rec h;
	struct wgpb_run runs[2];
	char l1[700], l2[700], msg[512];
	int r, sa, w;

	/* both runs passed: promoted, every tested WGP passed, the others as before */
	pending_boot_with_health("health-promoted");
	put_log("h1000.log", M36, 0, 0, NULL, l1, sizeof l1);
	put_log("h2000.log", M36, 0, 0, NULL, l2, sizeof l2);
	runs[0].mhz = 1000; runs[0].log = l1;
	runs[1].mhz = 2000; runs[1].log = l2;
	r = wgpb_health_record(&C, WGPM_OUT_PROMOTED, runs, 2, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK)
		bad("case", "health-record promoted: %d (%s)", r, msg);
	else {
		if (h.last_outcome != WGPM_OUT_PROMOTED)
			bad("outcome", "promoted recorded as %u", h.last_outcome);
		if (h.run_mhz[0] != 1000 || h.run_mhz[1] != 2000 || memcmp(h.run_masks, M36, 4) ||
		    !h.factory_known || h.factory[0] != 0x07)
			bad("case", "promoted: clocks %u/%u, masks or factory map wrong", h.run_mhz[0], h.run_mhz[1]);
		for (sa = 0; sa < 4; sa++)
			for (w = 0; w < 5; w++) {
				int want = ((M36[sa] >> w) & 1) ? WGPM_PASSED : (sa == 3 && w == 4) ? WGPM_FAILED :
					   WGPM_UNTESTED;

				if (h.result[sa][w] != want)
					bad("case", "promoted: SA%d WGP%d %u, want %d", sa, w, h.result[sa][w], want);
			}
	}

	/* the first run names SE1 SA0 WGP3 WRONG and SE0 SA1 WGP1 LOW (a second log): rejected,
	 * only those two failed */
	pending_boot_with_health("health-wrong");
	put_log("h1000.log", M36, 2, 3, "WRONG", l1, sizeof l1);
	put_log("h2000.log", M36, 1, 1, "LOW", l2, sizeof l2);
	runs[0].mhz = 1000; runs[0].log = l1;
	runs[1].mhz = 2000; runs[1].log = l2;
	r = wgpb_health_record(&C, WGPM_OUT_REJECTED, runs, 2, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK)
		bad("case", "health-record rejected: %d (%s)", r, msg);
	else {
		if (h.last_outcome != WGPM_OUT_REJECTED)
			bad("outcome", "rejected recorded as %u", h.last_outcome);
		for (sa = 0; sa < 4; sa++)
			for (w = 0; w < 5; w++) {
				int want = ((M36[sa] >> w) & 1) ?
					   (((sa == 2 && w == 3) || (sa == 1 && w == 1)) ? WGPM_FAILED : WGPM_PASSED) :
					   (sa == 3 && w == 4) ? WGPM_FAILED : WGPM_UNTESTED;

				if (h.result[sa][w] != want)
					bad("case", "rejected: SA%d WGP%d %u, want %d", sa, w, h.result[sa][w], want);
			}
	}

	/* the switch wgp-test-fail: the 1000 MHz run judged SE0 SA1 WGP4 (off in M36) with
	 * --judge-wgp and named it LOW (the board's line, WGP_ID 8 for position 3 alike); rejected
	 * with that run only: that WGP failed, the map's WGPs passed by their ok lines, not the whole
	 * map failed */
	pending_boot_with_health("health-judge-wgp");
	put_log("h1000.log", M36, 0, 0, NULL, l1, sizeof l1);
	{
		FILE *f = fopen(l1, "a");

		if (!f || fputs("[wgp] SE0 SA1 WGP4  (WGP_ID  9) waves       0  per repetition min      0, SIMD0..3 "
				"    0     0     0     0  wrong waves 0 words 0  LOW\n", f) < 0)
			bad("setup", "append %s", l1);
		if (f)
			fclose(f);
	}
	runs[0].mhz = 1000; runs[0].log = l1;
	r = wgpb_health_record(&C, WGPM_OUT_REJECTED, runs, 1, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK)
		bad("case", "health-record with a judged WGP off the map: %d (%s)", r, msg);
	else {
		if (strstr(msg, "the whole map"))
			bad("place", "judged WGP off the map: '%s'", msg);
		for (sa = 0; sa < 4; sa++)
			for (w = 0; w < 5; w++) {
				int want = ((M36[sa] >> w) & 1) ? WGPM_PASSED :
					   ((sa == 3 && w == 4) || (sa == 1 && w == 4)) ? WGPM_FAILED : WGPM_UNTESTED;

				if (h.result[sa][w] != want)
					bad("place", "judged WGP off the map: SA%d WGP%d %u, want %d", sa, w,
					    h.result[sa][w], want);
			}
	}

	/* a hang at 2000 MHz (the log has no [wgp] line): the whole map failed */
	pending_boot_with_health("health-hang");
	put_log("h1000.log", M36, 0, 0, NULL, l1, sizeof l1);
	pathf(l2, sizeof l2, "%s/h2000.log", T);
	puts_file(l2, "[cfg] ...\n[end] exit code 2\n");
	runs[0].mhz = 1000; runs[0].log = l1;
	runs[1].mhz = 2000; runs[1].log = l2;
	r = wgpb_health_record(&C, WGPM_OUT_REJECTED, runs, 2, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK)
		bad("case", "health-record after a hang: %d (%s)", r, msg);
	else {
		if (h.last_outcome != WGPM_OUT_REJECTED)
			bad("outcome", "a hang recorded as %u", h.last_outcome);
		for (sa = 0; sa < 4; sa++)
			for (w = 0; w < 5; w++) {
				int want = ((M36[sa] >> w) & 1) ? WGPM_FAILED :
					   (sa == 3 && w == 4) ? WGPM_FAILED : WGPM_UNTESTED;

				if (h.result[sa][w] != want)
					bad("case", "hang: SA%d WGP%d %u, want %d", sa, w, h.result[sa][w], want);
			}
	}

	/* no run (the test could not run): the outcome only */
	pending_boot_with_health("health-norun");
	r = wgpb_health_record(&C, WGPM_OUT_REJECTED, runs, 0, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK)
		bad("case", "health-record with no run: %d (%s)", r, msg);
	else {
		if (h.last_outcome != WGPM_OUT_REJECTED)
			bad("outcome", "no run: recorded as %u", h.last_outcome);
		if (h.run_mhz[0] || !wgpv_is_zero4(h.run_masks) || h.result[0][0] != WGPM_UNTESTED ||
		    h.result[3][4] != WGPM_FAILED || !h.factory_known)
			bad("case", "no run: the results changed");
	}

	/* an unreadable log: refused, the record as before */
	pending_boot_with_health("health-nolog");
	pathf(l1, sizeof l1, "%s/absent.log", T);
	runs[0].mhz = 1000; runs[0].log = l1;
	r = wgpb_health_record(&C, WGPM_OUT_REJECTED, runs, 1, msg, sizeof msg);
	if (r != 1 || health_now(&h) != WGPM_RD_OK || h.last_outcome != WGPM_OUT_NONE)
		bad("case", "health-record with an unreadable log: %d (%s)", r, msg);

	/* refused after a validated boot: no record written */
	{
		struct wgpv_var v;
		wgpv_u8 b[32];

		setup("health-validated");
		var_init(&v, id_of(UUID_REAL));
		memcpy(v.validated, M36, 4);
		put_var(&v, b);
		g_cu = 36;
		boot(0);
		put_log("h1000.log", M36, 0, 0, NULL, l1, sizeof l1);
		runs[0].mhz = 1000; runs[0].log = l1;
		r = wgpb_health_record(&C, WGPM_OUT_PROMOTED, runs, 1, msg, sizeof msg);
		if (r != 1 || health_now(&h) != WGPM_RD_ABSENT)
			bad("case", "health-record after a validated boot: %d (%s)", r, msg);
	}
}

static void bm_set(unsigned a, unsigned b, unsigned c, unsigned d, unsigned cu)
{
	memset(&g_bm, 0, sizeof g_bm);
	g_bm.nse = 2;
	g_bm.nsa = 2;
	g_bm.bitmap[0][0] = a;
	g_bm.bitmap[0][1] = b;
	g_bm.bitmap[1][0] = c;
	g_bm.bitmap[1][1] = d;
	g_bm.cu_active = cu;
	g_bm_ret = 0;
}

static void factory_cases(void)
{
	struct wgpm_health_rec h;
	struct wgpv_var v;
	wgpv_u8 b[32];
	char msg[256];
	int r;

	/* a fused boot (no map file): the device's map recorded; a second run unchanged */
	setup("factory-fused");
	boot(0);
	source_is("case", "fused");
	bm_set(0x3f, 0x3f, 0x3f, 0x3f, 24);
	r = wgpb_factory_record(&C, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK || !h.factory_known || h.factory[0] != 0x07 ||
	    h.factory[1] != 0x07 || h.factory[2] != 0x07 || h.factory[3] != 0x07)
		bad("case", "factory-record after a fused boot: %d (%s)", r, msg);
	r = wgpb_factory_record(&C, msg, sizeof msg);
	if (r != 0 || !strstr(msg, "unchanged"))
		bad("case", "factory-record again: %d (%s)", r, msg);

	/* a scattered harvest map (no WGP common to all four SAs), over another board's record */
	setup("factory-scattered");
	boot(0);
	wgpm_health_empty(&h, 0x12345678u);
	h.last_outcome = WGPM_OUT_REJECTED;
	put_health(&h);
	bm_set(0x0f3, 0x3cc, 0x3f, 0x33f, 26); /* WGPs 0,2,3 / 1,3,4 / 0,1,2 / 0,1,2,4 = 13 WGPs */
	r = wgpb_factory_record(&C, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK || h.factory[0] != 0x0d || h.factory[1] != 0x1a ||
	    h.factory[2] != 0x07 || h.factory[3] != 0x17 || h.last_outcome != WGPM_OUT_NONE)
		bad("case", "factory-record of a scattered map over another board's record: %d (%s)", r, msg);

	/* a fallback-fused boot (a validated map demoted at 3 unconfirmed boots): recorded */
	setup("factory-fallback-fused");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	v.counter = 3;
	put_var(&v, b);
	boot(0);
	source_is("case", "fallback-fused");
	bm_set(0x3f, 0x3f, 0x3f, 0x3f, 24);
	r = wgpb_factory_record(&C, msg, sizeof msg);
	if (r != 0 || health_now(&h) != WGPM_RD_OK || !h.factory_known)
		bad("case", "factory-record after a fallback-fused boot: %d (%s)", r, msg);

	/* refused after validated, pending and cmdline boots: the masks may be the patch's */
	{
		static const char *const names[] = { "factory-validated", "factory-pending", "factory-cmdline" };
		int k;

		for (k = 0; k < 3; k++) {
			setup(names[k]);
			var_init(&v, id_of(UUID_REAL));
			memcpy(v.validated, M36, 4);
			if (k == 1) {
				memcpy(v.pending, MGAP, 4);
				v.pending_state = WGPV_UNTRIED;
			}
			put_var(&v, b);
			if (k == 2)
				puts_file(CMD, "amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f\n");
			g_cu = k == 1 ? 32 : 36;
			boot(0);
			bm_set(0x3ff, 0xff, 0x3ff, 0xff, 36);
			r = wgpb_factory_record(&C, msg, sizeof msg);
			if (r != 1 || health_now(&h) != WGPM_RD_ABSENT)
				bad("factory", "factory-record after a %s boot: %d (%s)", names[k] + 8, r, msg);
		}
	}

	/* no amdgpu device (QEMU): nothing recorded, not an error */
	setup("factory-no-device");
	boot(0);
	g_bm_ret = WGPB_NO_DEVICE;
	r = wgpb_factory_record(&C, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != WGPB_NO_DEVICE || g_bm_calls != 1 || health_now(&h) != WGPM_RD_ABSENT)
		bad("case", "factory-record with no device: %d (%s)", r, msg);

	/* cu_bitmaps the rules refuse: nothing recorded */
	{
		static const struct { unsigned a, b, c, d, cu, nse; const char *what; } t[] = {
			{ 0x1f, 0x3f, 0x3f, 0x3f, 23, 2, "a lone CU bit" },
			{ 0xc3f, 0x3f, 0x3f, 0x3f, 26, 2, "a CU above WGP 4" },
			{ 0x0, 0x3f, 0x3f, 0x3f, 18, 2, "an empty SA" },
			{ 0x3f, 0x3f, 0x3f, 0x3f, 22, 2, "a count other than cu_active_number" },
			{ 0x3f, 0x3f, 0x3f, 0x3f, 24, 1, "1 SE" },
		};
		size_t i;

		for (i = 0; i < sizeof t / sizeof t[0]; i++) {
			setup("factory-refused");
			boot(0);
			bm_set(t[i].a, t[i].b, t[i].c, t[i].d, t[i].cu);
			g_bm.nse = t[i].nse;
			r = wgpb_factory_record(&C, msg, sizeof msg);
			if (r != 1 || health_now(&h) != WGPM_RD_ABSENT)
				bad("case", "factory-record with %s: %d (%s)", t[i].what, r, msg);
		}
	}
}

/* ---- point 10: the board batch's commands ---- */

/* This boot's report, written as wgp-boot would (first line, decided, masks). */
static void put_source(const char *first, const char *decided, const char *masks)
{
	char p[700], buf[256];

	snprintf(buf, sizeof buf, "%s\ndecided %s\nmasks %s\n", first, decided, masks);
	pathf(p, sizeof p, "%s/wgp-source", R);
	puts_file(p, buf);
}

/* The map file decoded now (1), or 0 (absent or refused). */
static int var_now(struct wgpv_var *v)
{
	wgpv_u8 b[64];
	ssize_t n = map_now(b);

	return n == WGPV_SIZE && wgpv_decode(b, WGPV_SIZE, v) == WGPV_OK;
}

/* wgpb_status's output in buf. */
static void status_of(char *buf, size_t n)
{
	char *mem = NULL;
	size_t len = 0;
	FILE *f = open_memstream(&mem, &len);

	buf[0] = 0;
	if (!f) {
		bad("setup", "open_memstream");
		return;
	}
	if (wgpb_status(&C, f) != 0)
		bad("status", "status: not 0");
	fclose(f);
	snprintf(buf, n, "%s", mem ? mem : "");
	free(mem);
}

/* out holds line as a whole line (at its start or after a newline). */
static void status_has(const char *tag, const char *out, const char *line)
{
	char want[256];
	const char *at = out;
	size_t n;

	snprintf(want, sizeof want, "%s\n", line);
	n = strlen(want);
	for (; *at; at = strchr(at, '\n') ? strchr(at, '\n') + 1 : at + strlen(at))
		if (!strncmp(at, want, n))
			return;
	bad(tag, "case %s: status has no line '%s'", T + strlen(g_base) + 1, line);
}

static void cli_cases(void)
{
	struct wgpv_var v, now;
	struct wgpm_health_rec h;
	wgpv_u8 b[32];
	char msg[512], st[4096];
	int r;

	/* set-pending on a validated boot of M36: an untried pending MGAP, the validated map kept;
	 * status: now M36 (this boot's report), next MGAP, the pending entry, the health record */
	setup("cli-set-pending");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	put_source("validated", "validated", "0x1f,0x0f,0x1f,0x0f");
	wgpm_health_empty(&h, id_of(UUID_REAL));
	set4(h.factory, 0x07, 0x07, 0x07, 0x07);
	h.factory_known = 1;
	h.result[3][4] = WGPM_FAILED;
	h.result[0][0] = WGPM_PASSED;
	put_health(&h);
	r = wgpb_set_pending(&C, "0x17,0x0f,0x1d,0x0f", msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || !var_now(&now) || now.pending_state != WGPV_UNTRIED || memcmp(now.pending, MGAP, 4) ||
	    memcmp(now.validated, M36, 4))
		bad("case", "set-pending: %d (%s), not an untried MGAP over the validated M36", r, msg);
	status_of(st, sizeof st);
	printf("[case] %s: status:\n%s", T + strlen(g_base) + 1, st);
	status_has("case", st, "source validated");
	status_has("case", st, "status pending validation");
	status_has("case", st, "map-file ok");
	status_has("status", st, "now 0x1f,0x0f,0x1f,0x0f");
	status_has("case", st, "next 0x17,0x0f,0x1d,0x0f (pending)");
	status_has("status", st, "next-differs yes");
	status_has("case", st, "pending 0x17,0x0f,0x1d,0x0f untried");
	status_has("case", st, "overridden no");
	status_has("case", st, "factory 0x07,0x07,0x07,0x07 known");
	status_has("case", st, "health SE0.SA0 passed untested untested untested untested");
	status_has("case", st, "health SE1.SA1 untested untested untested untested failed");
	status_has("case", st, "health-record ok outcome none runs 0/0");
	status_has("case", st, "cu se0 16 se1 16 total 32 imbalance no");

	/* refused: an empty SA (the file unchanged) */
	setup("cli-set-pending-empty-sa");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	put_source("validated", "validated", "0x1f,0x0f,0x1f,0x0f");
	r = wgpb_set_pending(&C, "0x1f,0x00,0x1f,0x0f", msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 1 || !strstr(msg, "empty-sa"))
		bad("refuse", "set-pending with an empty SA: %d (%s), want 1 and empty-sa", r, msg);
	unchanged("case", b);

	/* refused: a not-applied boot (the map's state is not known) */
	setup("cli-set-pending-not-applied");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	put_source("not-applied", "validated", "0x1f,0x0f,0x1f,0x0f");
	r = wgpb_set_pending(&C, "0x17,0x0f,0x1d,0x0f", msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 1 || !strstr(msg, "boot-not-applied"))
		bad("refuse", "set-pending after not-applied: %d (%s), want 1", r, msg);
	unchanged("case", b);
	status_of(st, sizeof st);
	status_has("case", st, "source not-applied (decided validated)");
	status_has("case", st, "status not applied");
	status_has("case", st, "now unknown");

	/* masks that do not parse: 2, nothing written */
	r = wgpb_set_pending(&C, "1f,0f,1f", msg, sizeof msg);
	if (r != 2)
		bad("case", "set-pending with three masks: %d (%s), want 2", r, msg);
	unchanged("case", b);

	/* the write fails: 3, the file as before */
	setup("cli-set-pending-write-fails");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	put_var(&v, b);
	put_source("validated", "validated", "0x1f,0x0f,0x1f,0x0f");
	g_fail_rename = 1;
	r = wgpb_set_pending(&C, "0x17,0x0f,0x1d,0x0f", msg, sizeof msg);
	g_fail_rename = 0;
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 3)
		bad("writefail", "set-pending with a failed write: %d (%s), want 3", r, msg);
	unchanged("case", b);

	/* cancel-pending: the pending entry dropped, the validated map kept */
	setup("cli-cancel");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	memcpy(v.pending, MGAP, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	put_source("validated", "validated", "0x1f,0x0f,0x1f,0x0f");
	r = wgpb_cancel_pending(&C, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || !var_now(&now) || now.pending_state != WGPV_NONE || memcmp(now.validated, M36, 4))
		bad("cancel", "cancel-pending: %d (%s), the pending entry kept or the validated map lost", r, msg);
	status_of(st, sizeof st);
	status_has("cancel", st, "pending none");
	status_has("case", st, "status validated");

	/* restore-factory: validated and pending cleared (the fused map next) */
	setup("cli-restore");
	var_init(&v, id_of(UUID_REAL));
	memcpy(v.validated, M36, 4);
	memcpy(v.pending, MGAP, 4);
	v.pending_state = WGPV_UNTRIED;
	put_var(&v, b);
	put_source("validated", "validated", "0x1f,0x0f,0x1f,0x0f");
	r = wgpb_restore_factory(&C, msg, sizeof msg);
	printf("[case] %s: %d: %s\n", T + strlen(g_base) + 1, r, msg);
	if (r != 0 || !var_now(&now) || now.pending_state != WGPV_NONE || !wgpv_is_zero4(now.validated))
		bad("restore", "restore-factory: %d (%s), the validated or the pending map kept", r, msg);
	status_of(st, sizeof st);
	status_has("restore", st, "status factory");
	status_has("case", st, "factory unknown");
	status_has("case", st, "cu unknown");
}

static void rm_tree(const char *p)
{
	char cmd[400];

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", p);
	if (system(cmd) != 0)
		printf("[wgp_boot] could not remove %s\n", p);
}

int main(void)
{
	snprintf(g_base, sizeof g_base, "/tmp/test_wgp_boot.XXXXXX");
	if (!mkdtemp(g_base)) {
		printf("[wgp_boot] FAIL: mkdtemp\n");
		return 1;
	}
	printf("[wgp_boot] mutation %d, folder %s\n", WGPB_MUTATION, g_base);
	parser();
	file_states();
	write_failures();
	switches();
	applied_or_not();
	gates();
	board_ids();
	crashes();
	reject_cases();
	health_cases();
	factory_cases();
	cli_cases();
	if (!g_bad || WGPB_MUTATION) /* a control's folder is not needed: it must fail */
		rm_tree(g_base);
	if (g_bad) {
		printf("[wgp_boot] FAIL: %d bad line(s)%s%s\n", g_bad, WGPB_MUTATION ? "" : ", cases kept in ",
		       WGPB_MUTATION ? "" : g_base);
		return 1;
	}
	printf("[wgp_boot] PASS: %d cases (file states, write failures, the ESP switch, the command "
	       "line, no data, board ids, not-applied, gates, the test crash, reject, health-record, "
	       "factory-record, the board batch's commands), the parser\n", g_case);
	return 0;
}
