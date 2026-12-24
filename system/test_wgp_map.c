// SPDX-License-Identifier: MIT
/*
 * Project Ariel - host test of libs/wgp_map.h, the launcher's WGP map library
 * (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", points 1-3). CPU only, make check-wgp-map.
 *
 * Each case runs on its own temporary folder: the data folder (wgp-map, wgp-health), /run/ariel
 * (wgp-source, written here in wgp-boot's format) and a fake /sys (DMI product_uuid). fsync is a
 * callback that can fail at a chosen call; rename one that can fail.
 *
 * Cases:
 *  1. the health record: wgpm_health_encode against bytes laid out here from the header's table;
 *     a round trip; every length but 52; a wrong magic, version, size; the CRC field changed and
 *     every single-bit flip; fields out of range (re-CRC'd); a durable write and read; another
 *     board's record, no board id, an absent and a refused file (each: the empty record);
 *  2. the load: no files; the factory map known; a validated map (the SE imbalance); a pending map
 *     (shown, not the validated); restored after a failure (the demotion flag, a rejected
 *     outcome, a fallback-validated and a fallback-fused boot); not-applied (the decided source);
 *     another board's map file; a refused map file; per-WGP health and factory;
 *  3. the rules: wgpm_toggle over every WGP of a map with a single-WGP SA; wgpm_check_map;
 *     wgpm_needs_confirm;
 *  4. the actions: apply on a board with no file (the file made for this board, the next boot's
 *     decision is pending), apply refused for an empty SA, a set with no common WGP, a not-applied
 *     boot, no wgp-source, no board id, a one-shot count; apply of the validated map and of the
 *     factory map (pending cancelled); apply over another board's file; cancel; restore factory
 *     (everything cleared, a rejected outcome cleared, nothing written without a file); a failed
 *     fsync and a failed rename (the file as before, no temporary file); a failed health write.
 * Controls (WGPM_MUTATION): 1 "[bad] toggle"; 2 "[bad] apply"; 3 "[bad] crc"; 4 "[bad] restore";
 * 5 "[bad] shown"; 6 "[bad] confirm"; 7 "[bad] gate"; 8 "[bad] board"; 9 "[bad] status";
 * 10 "[bad] cancel"; 11 "[bad] factory"; 12 "[bad] now" (wgp_map.h's list).
 * Review of step 3a: a scattered factory map; now and next after restore / cancel; a pending map
 * on a not-applied boot; the command line's and the ESP switch's override; unknown totals.
 * Exit 0 = no [bad] line.
 */
#include "libs/wgp_map.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/stat.h>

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

static int g_fsync_calls, g_fail_fsync_at, g_fail_rename;

static int fake_fsync(int fd)
{
	g_fsync_calls++;
	if (g_fail_fsync_at && g_fsync_calls == g_fail_fsync_at) {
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
	return rename(from, to);
}

#define UUID_REAL "8f3c2a71-5b9e-4d06-a1c4-7e29d05b6f13"
#define UUID_OTHER "1d2e3f40-5b9e-4d06-a1c4-7e29d05b6f99"

static char g_base[256];
static char T[512], D[600], R[600], S[600];
static struct wgpm_cfg C;
static int g_case;
static wgpv_u32 g_id;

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

static void file_in(char *out, size_t n, const char *dir, const char *name)
{
	snprintf(out, n, "%s/%s", dir, name);
}

static wgpv_u32 id_of(const char *s)
{
	return wgpv_crc32((const wgpv_u8 *)s, (wgpv_u32)strlen(s));
}

static void set_uuid(const char *uuid)
{
	char p[700];

	snprintf(p, sizeof p, "%s/class/dmi/id/product_uuid", S);
	put(p, uuid, strlen(uuid));
}

/* A fresh folder: this board's product_uuid, no board_serial, no eth0; no map, health or source. */
static void setup(const char *name)
{
	char p[700];

	g_case++;
	snprintf(T, sizeof T, "%s/%02d-%s", g_base, g_case, name);
	snprintf(D, sizeof D, "%s/data", T);
	snprintf(R, sizeof R, "%s/run", T);
	snprintf(S, sizeof S, "%s/sys", T);
	mkdirs(D);
	mkdirs(R);
	snprintf(p, sizeof p, "%s/class/dmi/id", S);
	mkdirs(p);
	set_uuid(UUID_REAL "\n");
	g_id = id_of(UUID_REAL);
	wgpm_cfg_default(&C);
	C.data_dir = D;
	C.run_dir = R;
	C.sys = S;
	C.io.fsync_fn = fake_fsync;
	C.io.rename_fn = fake_rename;
	g_fsync_calls = g_fail_fsync_at = g_fail_rename = 0;
}

static void set4(wgpv_u8 *m, unsigned a, unsigned b, unsigned c, unsigned d)
{
	m[0] = (wgpv_u8)a; m[1] = (wgpv_u8)b; m[2] = (wgpv_u8)c; m[3] = (wgpv_u8)d;
}

static int eq4(const wgpv_u8 *a, const wgpv_u8 *b)
{
	return !memcmp(a, b, 4);
}

static void var_init(struct wgpv_var *v, wgpv_u32 id)
{
	memset(v, 0, sizeof *v);
	v->board_id = id;
}

static void put_map(const struct wgpv_var *v)
{
	wgpv_u8 b[WGPV_SIZE];
	char p[700];

	wgpv_encode(v, b);
	file_in(p, sizeof p, D, "wgp-map");
	put(p, b, WGPV_SIZE);
}

/* The map file now (n bytes in b); -1 absent. */
static ssize_t map_now(wgpv_u8 *b)
{
	char p[700];

	file_in(p, sizeof p, D, "wgp-map");
	return wgpf_read_file(p, b, 64);
}

static int map_var(struct wgpv_var *v)
{
	wgpv_u8 b[64];
	ssize_t n = map_now(b);

	return n > 0 && wgpv_decode(b, (wgpv_u32)n, v) == WGPV_OK;
}

static void put_health(const struct wgpm_health_rec *h)
{
	wgpv_u8 b[WGPM_H_SIZE];
	char p[700];

	wgpm_health_encode(h, b);
	file_in(p, sizeof p, D, "wgp-health");
	put(p, b, WGPM_H_SIZE);
}

static void put_source(const char *text)
{
	char p[700];

	file_in(p, sizeof p, R, "wgp-source");
	put(p, text, strlen(text));
}

static void health_factory(struct wgpm_health_rec *h, unsigned m)
{
	wgpm_health_empty(h, g_id);
	set4(h->factory, m, m, m, m);
	h->factory_known = 1;
}

static int tmp_left(void)
{
	char p[700];
	struct stat st;

	file_in(p, sizeof p, D, "wgp-map.tmp");
	if (stat(p, &st) == 0)
		return 1;
	file_in(p, sizeof p, D, "wgp-health.tmp");
	return stat(p, &st) == 0;
}

#define SRC(word) word "\ndecided " word "\nmasks fused\nmodprobe amdgpu exit 0\nboard 0x0 product_uuid\nreason test\n"
#define SRCM(word, m) word "\ndecided " word "\nmasks " m "\nmodprobe amdgpu exit 0\nboard 0x0 product_uuid\nreason test\n"

/* ---- 1. the health record ---- */

static void check_health_record(void)
{
	struct wgpm_health_rec h, d;
	wgpv_u8 b[WGPM_H_SIZE], ref[WGPM_H_SIZE], big[WGPM_H_SIZE + 8];
	unsigned i;
	int sa, w;

	wgpm_health_empty(&h, 0xA1B2C3D4u);
	set4(h.factory, 0x07, 0x07, 0x07, 0x07);
	h.factory_known = 1;
	h.last_outcome = WGPM_OUT_REJECTED;
	h.run_mhz[0] = 1000;
	h.run_mhz[1] = 2000;
	set4(h.run_masks, 0x1f, 0x0f, 0x1f, 0x17);
	h.result[0][0] = WGPM_PASSED;
	h.result[2][3] = WGPM_FAILED;
	h.result[3][4] = WGPM_PASSED;
	wgpm_health_encode(&h, b);

	/* The layout table, byte by byte. */
	memset(ref, 0, sizeof ref);
	ref[0] = 'A'; ref[1] = 'W'; ref[2] = 'G'; ref[3] = 'H';
	ref[4] = 1; ref[6] = 52;
	ref[8] = 0xD4; ref[9] = 0xC3; ref[10] = 0xB2; ref[11] = 0xA1;
	ref[12] = ref[13] = ref[14] = ref[15] = 0x07;
	ref[16] = 1; ref[17] = 2;
	ref[18] = 1000 & 0xff; ref[19] = 1000 >> 8; ref[20] = 2000 & 0xff; ref[21] = 2000 >> 8;
	ref[22] = 0x1f; ref[23] = 0x0f; ref[24] = 0x1f; ref[25] = 0x17;
	ref[26 + 0] = 1; ref[26 + 2 * 5 + 3] = 2; ref[26 + 3 * 5 + 4] = 1;
	wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
	if (memcmp(b, ref, sizeof ref))
		bad("layout", "wgpm_health_encode differs from the header's table");
	if (wgpm_health_decode(b, WGPM_H_SIZE, &d) != WGPV_OK || memcmp(&d, &h, sizeof d))
		bad("layout", "round trip");

	for (i = 0; i <= WGPM_H_SIZE + 8; i++) {
		memset(big, 0, sizeof big);
		memcpy(big, b, i < WGPM_H_SIZE ? i : WGPM_H_SIZE);
		if (i != WGPM_H_SIZE && wgpm_health_decode(big, i, &d) != WGPV_E_LEN)
			bad("layout", "length %u accepted", i);
	}
	{
		static const unsigned off[] = { 0, 4, 6 };
		static const enum wgpv_err want[] = { WGPV_E_MAGIC, WGPV_E_VERSION, WGPV_E_SIZE };

		for (i = 0; i < 3; i++) {
			memcpy(ref, b, WGPM_H_SIZE);
			ref[off[i]] ^= 0x01;
			wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
			if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) != want[i])
				bad("layout", "field at %u changed not refused as %s", off[i], wgpv_err_name(want[i]));
		}
	}
	memcpy(ref, b, WGPM_H_SIZE);
	ref[48] ^= 0x80;
	if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) == WGPV_OK)
		bad("crc", "the CRC field changed, accepted");
	for (i = 0; i < WGPM_H_SIZE * 8; i++) {
		enum wgpv_err e;

		memcpy(ref, b, WGPM_H_SIZE);
		ref[i / 8] ^= (wgpv_u8)(1u << (i % 8));
		e = wgpm_health_decode(ref, WGPM_H_SIZE, &d);
		if (e == WGPV_OK)
			bad("crc", "bit %u flipped, accepted", i);
	}
	/* Fields out of range, re-CRC'd so the field itself is judged. */
	{
		static const unsigned off[] = { 16, 17, 26, 45, 12, 22 };
		static const wgpv_u8 val[] = { 2, 3, 3, 9, 0x00, 0x20 };

		for (i = 0; i < 6; i++) {
			memcpy(ref, b, WGPM_H_SIZE);
			ref[off[i]] = val[i];
			wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
			if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) != WGPV_E_STATE)
				bad("layout", "byte %u = 0x%02x accepted", off[i], val[i]);
		}
		/* An unknown factory map must be zero. */
		memcpy(ref, b, WGPM_H_SIZE);
		ref[16] = 0;
		wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
		if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) != WGPV_E_STATE)
			bad("layout", "an unknown factory map with masks accepted");
		ref[12] = ref[13] = ref[14] = ref[15] = 0;
		wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
		if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) != WGPV_OK)
			bad("layout", "an unknown factory map of zero refused");
		/* No run yet: all zero masks accepted. */
		ref[22] = ref[23] = ref[24] = ref[25] = 0;
		wgpv_put32(ref + 48, wgpv_crc32(ref, 48));
		if (wgpm_health_decode(ref, WGPM_H_SIZE, &d) != WGPV_OK)
			bad("layout", "no run (zero masks) refused");
	}

	/* The durable write and the read, per board. */
	setup("health-io");
	h.board_id = g_id;
	{
		char why[200];

		if (wgpm_health_write(&C, &h, why, sizeof why) != 0)
			bad("layout", "health write: %s", why);
	}
	if (wgpm_health_read(&C, 1, g_id, &d) != WGPM_RD_OK || memcmp(&d, &h, sizeof d))
		bad("layout", "health read after write");
	if (tmp_left())
		bad("layout", "a temporary file left after the health write");
	if (wgpm_health_read(&C, 1, g_id ^ 1u, &d) != WGPM_RD_OTHER_BOARD)
		bad("board", "another board's health record read as this board's");
	for (sa = 0; sa < 4; sa++)
		for (w = 0; w < 5; w++)
			if (d.result[sa][w] != WGPM_UNTESTED)
				bad("board", "another board's record: WGP %d.%d not untested", sa, w);
	if (d.factory_known || d.last_outcome || d.board_id != (g_id ^ 1u))
		bad("board", "another board's record: not the empty record");
	if (wgpm_health_read(&C, 0, 0, &d) != WGPM_RD_NO_BOARD || d.factory_known)
		bad("layout", "no board id: not the empty record");
	{
		char p[700];

		file_in(p, sizeof p, D, "wgp-health");
		memcpy(ref, b, WGPM_H_SIZE);
		wgpv_put32(ref + 8, g_id);
		ref[48] ^= 1; /* the CRC wrong */
		put(p, ref, WGPM_H_SIZE);
		if (wgpm_health_read(&C, 1, g_id, &d) != WGPM_RD_REFUSED || d.factory_known ||
		    d.result[2][3] != WGPM_UNTESTED)
			bad("crc", "a health file with a bad CRC read");
		unlink(p);
		if (wgpm_health_read(&C, 1, g_id, &d) != WGPM_RD_ABSENT || d.factory_known)
			bad("layout", "an absent health file: not the empty record");
	}
}

/* ---- 2. the load ---- */

static void want_status(const char *tag, const struct wgpm_state *s, enum wgpm_status st)
{
	if (s->status != st)
		bad(tag, "case %s: status '%s', want '%s'", T + strlen(g_base) + 1,
		    wgpm_status_name(s->status), wgpm_status_name(st));
}

static void check_load(void)
{
	struct wgpm_state s;
	struct wgpm_health_rec h;
	struct wgpv_var v;
	wgpv_u8 m[4];
	int sa, w;

	setup("load-none");
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_FACTORY);
	if (s.map_read != WGPM_RD_ABSENT || s.shown_known || s.cu_total || s.boot != WGPM_BOOT_UNKNOWN ||
	    s.factory_known || !s.board_ok || s.board_id != g_id || s.totals_known || s.imbalance ||
	    s.now_known || s.next_known || s.next_differs)
		bad("load", "no files: map %s, shown %d, cu %u, boot %d", wgpm_read_name(s.map_read),
		    s.shown_known, s.cu_total, s.boot);

	setup("load-factory");
	health_factory(&h, 0x07);
	h.result[1][2] = WGPM_PASSED;
	h.result[2][3] = WGPM_FAILED;
	put_health(&h);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_FACTORY);
	set4(m, 7, 7, 7, 7);
	if (!s.shown_known || !eq4(s.shown, m) || s.cu_total != 24 || s.cu_se[0] != 12 ||
	    s.cu_se[1] != 12 || s.imbalance || !s.totals_known || s.boot != WGPM_BOOT_APPLIED ||
	    !s.now_known || !eq4(s.now, m) || !s.next_known || !eq4(s.next, m) || s.next_differs ||
	    s.overridden ||
	    s.boot_source != WGPV_SRC_FUSED)
		bad("load", "factory known: shown %d, cu %u (%u/%u), imbalance %d", s.shown_known, s.cu_total,
		    s.cu_se[0], s.cu_se[1], s.imbalance);
	for (sa = 0; sa < 4; sa++)
		for (w = 0; w < 5; w++) {
			int f = w < 3;
			int hl = (sa == 1 && w == 2) ? WGPM_PASSED : (sa == 2 && w == 3) ? WGPM_FAILED : WGPM_UNTESTED;

			if (s.wgp[sa][w].on != f || s.wgp[sa][w].factory != f || s.wgp[sa][w].health != hl)
				bad("load", "factory known: WGP %d.%d on %d factory %d health %d", sa, w,
				    s.wgp[sa][w].on, s.wgp[sa][w].factory, s.wgp[sa][w].health);
		}

	setup("load-validated");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x07);
	put_map(&v);
	put_source(SRC("validated"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_VALIDATED);
	if (!eq4(s.shown, v.validated) || s.cu_se[0] != 16 || s.cu_se[1] != 14 || s.cu_total != 30 ||
	    !s.imbalance || s.wgp[0][3].on != 1 || s.wgp[3][3].on != 0 || s.wgp[0][3].factory != 0)
		bad("load", "validated: cu %u/%u, imbalance %d", s.cu_se[0], s.cu_se[1], s.imbalance);

	setup("load-pending");
	var_init(&v, g_id);
	set4(v.validated, 0x07, 0x07, 0x07, 0x07);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	put_source(SRC("validated"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_PENDING);
	if (!s.pending || !eq4(s.shown, v.pending) || s.cu_total != 40 || !s.wgp[3][4].on)
		bad("shown", "pending: the map shown is not the pending one (cu %u)", s.cu_total);
	if (!s.validated_known || !eq4(s.validated_map, v.validated))
		bad("load", "pending: the validated map is not the file's");

	/* Restored after a failure: the demotion flag. */
	setup("load-demoted");
	var_init(&v, g_id);
	v.flags = WGPV_FLAG_DEMOTED;
	put_map(&v);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("status", &s, WGPM_ST_RESTORED);
	/* A rejected outcome (the validated map runs again). */
	setup("load-rejected");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	health_factory(&h, 0x07);
	h.last_outcome = WGPM_OUT_REJECTED;
	h.result[0][4] = WGPM_FAILED;
	put_health(&h);
	put_source(SRC("validated"));
	wgpm_load(&C, &s);
	want_status("status", &s, WGPM_ST_RESTORED);
	if (!eq4(s.shown, v.validated) || s.wgp[0][4].health != WGPM_FAILED)
		bad("load", "rejected: shown or health wrong");
	/* The fallback sources. */
	setup("load-fallback-validated");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	v.counter = 1;
	put_map(&v);
	put_source(SRC("fallback-validated"));
	wgpm_load(&C, &s);
	want_status("status", &s, WGPM_ST_RESTORED);
	setup("load-fallback-fused");
	var_init(&v, g_id);
	put_map(&v);
	put_source(SRC("fallback-fused"));
	wgpm_load(&C, &s);
	want_status("status", &s, WGPM_ST_RESTORED);
	/* A promoted outcome is validated. */
	setup("load-promoted");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	health_factory(&h, 0x07);
	h.last_outcome = WGPM_OUT_PROMOTED;
	put_health(&h);
	put_source(SRC("validated"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_VALIDATED);

	/* Not applied: the decided source kept. */
	setup("load-not-applied");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	put_source("not-applied\ndecided validated\nmasks 0x0f,0x0f,0x0f,0x0f\nmodprobe amdgpu exit 0\n"
		   "cu 24 expected 32\nboard 0x0 product_uuid\nreason map file\n");
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_NOT_APPLIED);
	if (s.boot != WGPM_BOOT_NOT_APPLIED || s.boot_source != WGPV_SRC_VALIDATED)
		bad("load", "not-applied: boot %d, decided %s", s.boot, wgpv_source_name(s.boot_source));
	/* An unknown first word. */
	put_source("garbage\n");
	wgpm_load(&C, &s);
	if (s.boot != WGPM_BOOT_UNKNOWN)
		bad("load", "an unknown wgp-source word read as a boot");

	/* Another board's map file, a refused one, no board id. */
	setup("load-other-board");
	var_init(&v, g_id ^ 0x5u);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_FACTORY);
	if (s.map_read != WGPM_RD_OTHER_BOARD || s.pending || s.shown_known)
		bad("load", "another board's file: %s, pending %d", wgpm_read_name(s.map_read), s.pending);
	setup("load-refused");
	{
		wgpv_u8 b[WGPV_SIZE];
		char p[700];

		var_init(&v, g_id);
		set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
		wgpv_encode(&v, b);
		b[29] ^= 1;
		file_in(p, sizeof p, D, "wgp-map");
		put(p, b, WGPV_SIZE);
	}
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_FACTORY);
	if (s.map_read != WGPM_RD_REFUSED)
		bad("load", "a bad CRC map file: %s", wgpm_read_name(s.map_read));
	setup("load-no-board");
	set_uuid("00000000-0000-0000-0000-000000000000\n");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_FACTORY);
	if (s.board_ok || s.map_read != WGPM_RD_NO_BOARD)
		bad("load", "no board id: board %d, %s", s.board_ok, wgpm_read_name(s.map_read));
}

/* ---- the review of step 3a ---- */

static void want_err(const char *tag, enum wgpm_err got, enum wgpm_err want, const char *what,
		     const char *why);

static void check_review(void)
{
	struct wgpm_health_rec h, d;
	struct wgpm_state s;
	struct wgpv_var v, dv;
	wgpv_u8 m[4], b[WGPM_H_SIZE], o[4];
	char why[300];

	/* 1. A scattered factory map (no WGP common to the four SAs) is a real harvest map. */
	setup("factory-scattered");
	health_factory(&h, 0x03);
	set4(h.factory, 0x03, 0x1c, 0x03, 0x1c);
	wgpm_health_encode(&h, b);
	if (wgpm_health_decode(b, WGPM_H_SIZE, &d) != WGPV_OK)
		bad("factory", "a scattered factory map 0x03,0x1c,0x03,0x1c refused");
	put_health(&h);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	if (!s.factory_known || !eq4(s.shown, h.factory) || s.cu_total != 20 || !s.now_known ||
	    !eq4(s.now, h.factory))
		bad("factory", "a scattered factory map not shown (known %d, cu %u)", s.factory_known, s.cu_total);
	/* Going back to it is a cancel, not refused as invalid. */
	var_init(&v, g_id);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	want_err("factory", wgpm_apply(&C, h.factory, why, sizeof why), WGPM_OK,
		 "apply of a scattered factory map", why);
	if (!map_var(&dv) || dv.pending_state != WGPV_NONE)
		bad("factory", "apply of the scattered factory map: the pending map not cancelled");
	/* Still refused: a factory mask of 0 or above 0x1f. */
	h.factory[1] = 0;
	wgpm_health_encode(&h, b);
	if (wgpm_health_decode(b, WGPM_H_SIZE, &d) != WGPV_E_STATE)
		bad("layout", "a factory mask of 0 accepted");
	h.factory[1] = 0x3c;
	wgpm_health_encode(&h, b);
	if (wgpm_health_decode(b, WGPM_H_SIZE, &d) != WGPV_E_STATE)
		bad("layout", "a factory mask of 0x3c accepted");

	/* 2. Now and next: a steady validated boot, then restore factory. */
	setup("now-next-restore");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	health_factory(&h, 0x07);
	put_health(&h);
	put_source(SRCM("validated", "0x0f,0x0f,0x0f,0x0f"));
	wgpm_load(&C, &s);
	if (!s.now_known || !eq4(s.now, v.validated) || !s.next_known || !eq4(s.next, v.validated) ||
	    s.next_differs || s.next_source != WGPV_SRC_VALIDATED)
		bad("now", "a steady validated boot: now %d next %d differs %d", s.now_known, s.next_known,
		    s.next_differs);
	want_err("restore", wgpm_restore_factory(&C, why, sizeof why), WGPM_OK, "restore", why);
	wgpm_load(&C, &s);
	set4(m, 0x07, 0x07, 0x07, 0x07);
	if (!s.now_known || !eq4(s.now, v.validated))
		bad("now", "after restore on a validated boot: now is not the old map");
	if (!s.next_known || !eq4(s.next, m) || s.next_source != WGPV_SRC_FUSED || !s.next_differs)
		bad("now", "after restore on a validated boot: next %d (%s), differs %d", s.next_known,
		    wgpv_source_name(s.next_source), s.next_differs);

	/* Cancel a tried pending map on a pending boot: now the pending map, next the validated. */
	setup("now-next-cancel");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_TRIED;
	put_map(&v);
	put_source(SRCM("pending", "0x1f,0x1f,0x1f,0x1f"));
	wgpm_load(&C, &s);
	if (s.next_source != WGPV_SRC_FALLBACK_VALIDATED || !eq4(s.next, v.validated) || !s.next_differs)
		bad("now", "a tried pending map: next %s, not the validated map", wgpv_source_name(s.next_source));
	want_err("apply", wgpm_cancel_pending(&C, why, sizeof why), WGPM_OK, "cancel", why);
	wgpm_load(&C, &s);
	if (!s.now_known || !eq4(s.now, v.pending))
		bad("now", "after cancel on a pending boot: now is not the pending map");
	if (!eq4(s.next, v.validated) || s.next_source != WGPV_SRC_VALIDATED || !s.next_differs)
		bad("now", "after cancel on a pending boot: next %s, differs %d", wgpv_source_name(s.next_source),
		    s.next_differs);
	/* Apply on a validated boot: next the pending map. */
	set4(m, 0x1f, 0x0f, 0x1f, 0x0f);
	put_source(SRCM("validated", "0x0f,0x0f,0x0f,0x0f"));
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_OK, "apply", why);
	wgpm_load(&C, &s);
	if (!eq4(s.next, m) || s.next_source != WGPV_SRC_PENDING || !eq4(s.now, v.validated) || !s.next_differs)
		bad("now", "after apply: next %s", wgpv_source_name(s.next_source));

	/* 3. A pending map on a not-applied boot. */
	setup("pending-not-applied");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	put_source("not-applied\ndecided validated\nmasks 0x0f,0x0f,0x0f,0x0f\ncu 24 expected 32\n");
	wgpm_load(&C, &s);
	want_status("load", &s, WGPM_ST_NOT_APPLIED);
	if (!s.pending || !eq4(s.pending_masks, v.pending) || s.now_known || !eq4(s.next, v.pending))
		bad("load", "a pending map on a not-applied boot: pending %d, now %d", s.pending, s.now_known);

	/* 4. Overrides: the command line's mask and the ESP switch. */
	setup("override-cmdline");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	put_source(SRCM("cmdline", "0x1f,0x1f,0x1f,0x1f"));
	wgpm_load(&C, &s);
	set4(m, 0x1f, 0x1f, 0x1f, 0x1f);
	if (!s.overridden || !eq4(s.now, m) || !eq4(s.next, v.validated) || !s.next_differs)
		bad("load", "a cmdline boot: overridden %d", s.overridden);
	set4(o, 0x1f, 0x0f, 0x1f, 0x0f);
	want_err("apply", wgpm_apply(&C, o, why, sizeof why), WGPM_OK, "apply on a cmdline boot", why);
	setup("override-esp");
	put_map(&v);
	health_factory(&h, 0x07);
	put_health(&h);
	put_source(SRC("fused"));
	{
		char p[700];

		file_in(p, sizeof p, R, "wgp-fused");
		put(p, "", 0);
	}
	wgpm_load(&C, &s);
	if (!s.overridden || !s.next_differs)
		bad("load", "an ESP wgp-fused boot: overridden %d, differs %d", s.overridden, s.next_differs);
	setup("override-none");
	put_map(&v);
	put_source(SRCM("validated", "0x0f,0x0f,0x0f,0x0f"));
	wgpm_load(&C, &s);
	if (s.overridden)
		bad("load", "a validated boot read as overridden");

	/* 5. Unknown factory map: the totals not known (not 0 CUs), no imbalance claimed. */
	setup("totals-unknown");
	var_init(&v, g_id);
	put_map(&v);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	if (s.totals_known || s.shown_known || s.imbalance || s.now_known || s.next_known)
		bad("load", "factory unknown: totals_known %d shown %d now %d", s.totals_known, s.shown_known,
		    s.now_known);
}

/* ---- 3. the rules ---- */

static void check_rules(void)
{
	struct wgpm_state s;
	wgpv_u8 m[4], o[4], keep[4];
	int sa, w;

	set4(m, 0x01, 0x07, 0x1f, 0x11);
	for (sa = 0; sa < 4; sa++)
		for (w = 0; w < 5; w++) {
			enum wgpm_err e;
			wgpv_u8 after = (wgpv_u8)(m[sa] ^ (1u << w));

			set4(o, 0xee, 0xee, 0xee, 0xee);
			memcpy(keep, o, 4);
			e = wgpm_toggle(m, sa, w, o);
			if (!after) {
				if (e != WGPM_E_EMPTY_SA || !eq4(o, keep))
					bad("toggle", "WGP %d.%d emptied its SA: %s", sa, w, wgpm_err_name(e));
			} else if (e != WGPM_OK || o[sa] != after) {
				bad("toggle", "WGP %d.%d: %s", sa, w, wgpm_err_name(e));
			} else {
				int i;

				for (i = 0; i < 4; i++)
					if (i != sa && o[i] != m[i])
						bad("toggle", "WGP %d.%d changed SA %d", sa, w, i);
			}
		}
	if (wgpm_toggle(m, 4, 0, o) != WGPM_E_ARG || wgpm_toggle(m, 0, 5, o) != WGPM_E_ARG ||
	    wgpm_toggle(m, -1, 0, o) != WGPM_E_ARG)
		bad("toggle", "an index out of range accepted");

	set4(m, 0x1f, 0x00, 0x1f, 0x1f);
	if (wgpm_check_map(m) != WGPM_E_EMPTY_SA)
		bad("apply", "check_map: an empty SA not refused as empty-sa");
	set4(m, 0x01, 0x02, 0x01, 0x01);
	if (wgpm_check_map(m) != WGPM_E_INVALID)
		bad("apply", "check_map: no WGP in common not refused");
	set4(m, 0x20, 0x01, 0x01, 0x01);
	if (wgpm_check_map(m) != WGPM_E_INVALID)
		bad("apply", "check_map: a mask above 0x1f not refused");
	set4(m, 0x17, 0x0f, 0x1d, 0x0f);
	if (wgpm_check_map(m) != WGPM_OK)
		bad("apply", "check_map: patch 0005's example refused");

	memset(&s, 0, sizeof s);
	s.health.result[2][3] = WGPM_FAILED;
	s.health.result[1][1] = WGPM_PASSED;
	set4(m, 0x07, 0x07, 0x07, 0x07);
	if (!wgpm_needs_confirm(&s, m, 2, 3))
		bad("confirm", "switching on a failed WGP needs no confirmation");
	set4(m, 0x07, 0x07, 0x0f, 0x07);
	if (wgpm_needs_confirm(&s, m, 2, 3))
		bad("rules", "switching off a failed WGP asks for confirmation");
	set4(m, 0x07, 0x05, 0x07, 0x07);
	if (wgpm_needs_confirm(&s, m, 1, 1) || wgpm_needs_confirm(&s, m, 0, 4))
		bad("rules", "a passed or untested WGP asks for confirmation");
}

/* ---- 4. the actions ---- */

static void want_err(const char *tag, enum wgpm_err got, enum wgpm_err want, const char *what,
		     const char *why)
{
	if (got != want)
		bad(tag, "case %s: %s returned %s, want %s (%s)", T + strlen(g_base) + 1, what,
		    wgpm_err_name(got), wgpm_err_name(want), why);
}

static void check_actions(void)
{
	struct wgpm_health_rec h;
	struct wgpm_state s;
	struct wgpv_var v, d;
	wgpv_u8 m[4], before[64], now[64];
	ssize_t nb, nn;
	char why[300];
	enum wgpm_err e;

	/* Apply on a board with no file: the file made for this board, pending untried. */
	setup("apply-new");
	put_source(SRC("fused"));
	set4(m, 0x1f, 0x1f, 0x1f, 0x1f);
	e = wgpm_apply(&C, m, why, sizeof why);
	want_err("apply", e, WGPM_OK, "apply", why);
	if (!map_var(&d) || d.board_id != g_id || d.pending_state != WGPV_UNTRIED || !eq4(d.pending, m) ||
	    !wgpv_is_zero4(d.validated))
		bad("apply", "apply on a new board: the file is not this board's pending map");
	else {
		static const wgpv_u8 fz[4] = { 0, 0, 0, 0 };
		struct wgpv_decision dec;
		wgpv_u8 b[64];
		ssize_t n = map_now(b);

		wgpv_decide(WGPV_CMD_ABSENT, NULL, b, (wgpv_u32)n, fz, &dec);
		if (dec.source != WGPV_SRC_PENDING || !eq4(dec.masks, m))
			bad("apply", "the next boot after apply: %s", wgpv_source_name(dec.source));
	}
	wgpm_load(&C, &s);
	want_status("apply", &s, WGPM_ST_PENDING);
	if (tmp_left())
		bad("apply", "a temporary file left");

	/* Refusals: the file unchanged. */
	setup("apply-refused");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	put_source(SRC("validated"));
	nb = map_now(before);
	set4(m, 0x1f, 0x00, 0x1f, 0x1f);
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_E_EMPTY_SA, "apply of an empty SA", why);
	set4(m, 0x01, 0x02, 0x01, 0x01);
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_E_INVALID, "apply with no common WGP", why);
	nn = map_now(now);
	if (nn != nb || memcmp(now, before, (size_t)nb))
		bad("apply", "a refused apply changed the file");
	set4(m, 0x1f, 0x1f, 0x1f, 0x1f);
	put_source("not-applied\ndecided validated\nmasks 0x0f,0x0f,0x0f,0x0f\n");
	want_err("gate", wgpm_apply(&C, m, why, sizeof why), WGPM_E_BOOT, "apply after a not-applied boot", why);
	{
		char p[700];

		file_in(p, sizeof p, R, "wgp-source");
		unlink(p);
	}
	want_err("gate", wgpm_apply(&C, m, why, sizeof why), WGPM_E_BOOT, "apply with no wgp-source", why);
	nn = map_now(now);
	if (nn != nb || memcmp(now, before, (size_t)nb))
		bad("gate", "a refused apply changed the file");
	put_source(SRC("validated"));
	set_uuid("Default string\n");
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_E_NO_BOARD, "apply with no board id", why);
	set_uuid(UUID_REAL "\n");
	/* A one-shot count set (version 2's entry): wgp_var.h refuses. */
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.oneshot, 0x1f, 0x1f, 0x1f, 0x1f);
	v.oneshot_state = WGPV_UNTRIED;
	put_map(&v);
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_E_REFUSED, "apply with a one-shot set", why);

	/* Apply of the validated map cancels the pending entry. */
	setup("apply-validated");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	v.counter = 1;
	put_map(&v);
	put_source(SRC("validated"));
	set4(m, 0x0f, 0x0f, 0x0f, 0x0f);
	want_err("cancel", wgpm_apply(&C, m, why, sizeof why), WGPM_OK, "apply of the validated map", why);
	if (!map_var(&d) || d.pending_state != WGPV_NONE || !wgpv_is_zero4(d.pending) ||
	    !eq4(d.validated, m) || d.counter != 1)
		bad("cancel", "apply of the validated map: pending state %d", d.pending_state);
	/* ... and of the factory map when validated is zero (the fused map). */
	setup("apply-factory");
	var_init(&v, g_id);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	health_factory(&h, 0x07);
	put_health(&h);
	put_source(SRC("fused"));
	set4(m, 0x07, 0x07, 0x07, 0x07);
	want_err("cancel", wgpm_apply(&C, m, why, sizeof why), WGPM_OK, "apply of the factory map", why);
	if (!map_var(&d) || d.pending_state != WGPV_NONE || !wgpv_is_zero4(d.validated))
		bad("cancel", "apply of the factory map with validated zero: pending state %d", d.pending_state);
	/* No file and the factory map: nothing written. */
	setup("apply-factory-nofile");
	health_factory(&h, 0x07);
	put_health(&h);
	put_source(SRC("fused"));
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_OK, "apply of the factory map, no file", why);
	if (map_now(now) >= 0)
		bad("cancel", "apply of the factory map with no file wrote one");

	/* Apply over another board's file: a new record for this board. */
	setup("apply-other-board");
	var_init(&v, g_id ^ 7u);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	v.counter = 2;
	put_map(&v);
	put_source(SRC("fused"));
	set4(m, 0x1f, 0x1f, 0x1f, 0x1f);
	want_err("apply", wgpm_apply(&C, m, why, sizeof why), WGPM_OK, "apply over another board's file", why);
	if (!map_var(&d) || d.board_id != g_id || !wgpv_is_zero4(d.validated) || d.counter ||
	    d.pending_state != WGPV_UNTRIED)
		bad("apply", "apply over another board's file: not a new record for this board");

	/* Cancel. */
	setup("cancel");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	put_map(&v);
	put_source(SRC("validated"));
	want_err("apply", wgpm_cancel_pending(&C, why, sizeof why), WGPM_OK, "cancel", why);
	if (!map_var(&d) || d.pending_state || !eq4(d.validated, v.validated))
		bad("apply", "cancel: the pending entry still set");
	wgpm_load(&C, &s);
	want_status("apply", &s, WGPM_ST_VALIDATED);
	setup("cancel-nofile");
	want_err("apply", wgpm_cancel_pending(&C, why, sizeof why), WGPM_OK, "cancel with no file", why);
	if (map_now(now) >= 0)
		bad("apply", "cancel with no file wrote one");

	/* Restore factory: everything cleared, after a not-applied boot too; a rejected outcome
	 * cleared. */
	setup("restore");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	set4(v.pending, 0x1f, 0x1f, 0x1f, 0x1f);
	v.pending_state = WGPV_UNTRIED;
	v.counter = 2;
	v.flags = WGPV_FLAG_DEMOTED;
	put_map(&v);
	health_factory(&h, 0x07);
	h.last_outcome = WGPM_OUT_REJECTED;
	h.result[0][3] = WGPM_FAILED;
	put_health(&h);
	put_source("not-applied\ndecided validated\n");
	want_err("restore", wgpm_restore_factory(&C, why, sizeof why), WGPM_OK, "restore factory", why);
	if (!map_var(&d) || d.board_id != g_id || !wgpv_is_zero4(d.validated) || d.pending_state ||
	    !wgpv_is_zero4(d.pending) || d.counter || d.flags)
		bad("restore", "restore factory: validated %d, pending %d, counter %d, flags %d",
		    !wgpv_is_zero4(d.validated), d.pending_state, d.counter, d.flags);
	put_source(SRC("fused"));
	wgpm_load(&C, &s);
	want_status("restore", &s, WGPM_ST_FACTORY);
	if (s.health.last_outcome != WGPM_OUT_NONE || s.health.result[0][3] != WGPM_FAILED ||
	    !s.factory_known)
		bad("restore", "restore factory: the health record's outcome not cleared or its results lost");
	setup("restore-nofile");
	want_err("restore", wgpm_restore_factory(&C, why, sizeof why), WGPM_OK, "restore with no file", why);
	if (map_now(now) >= 0)
		bad("restore", "restore with no file wrote one");

	/* A failed write: the file as before, no temporary file. */
	{
		static const int fail_at[] = { 1, 2, 0 };
		int i;

		for (i = 0; i < 3; i++) {
			setup(i == 0 ? "write-fsync-file" : i == 1 ? "write-fsync-dir" : "write-rename");
			var_init(&v, g_id);
			set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
			put_map(&v);
			put_source(SRC("validated"));
			nb = map_now(before);
			g_fail_fsync_at = fail_at[i];
			g_fail_rename = i == 2;
			set4(m, 0x1f, 0x1f, 0x1f, 0x1f);
			want_err("write", wgpm_apply(&C, m, why, sizeof why), WGPM_E_WRITE, "apply, write failing", why);
			nn = map_now(now);
			/* A failed directory fsync comes after the rename: the new bytes may be there
			 * (as wgp-boot's write; the caller is told it failed). Otherwise unchanged. */
			if (i != 1 && (nn != nb || memcmp(now, before, (size_t)nb)))
				bad("write", "case %s: a failed write changed the file", T + strlen(g_base) + 1);
			if (tmp_left())
				bad("write", "case %s: a temporary file left", T + strlen(g_base) + 1);
		}
	}
	/* The map restored, the health write failing (its file fsync is the third call). */
	setup("restore-health-fail");
	var_init(&v, g_id);
	set4(v.validated, 0x0f, 0x0f, 0x0f, 0x0f);
	put_map(&v);
	health_factory(&h, 0x07);
	h.last_outcome = WGPM_OUT_REJECTED;
	put_health(&h);
	put_source(SRC("validated"));
	g_fail_fsync_at = 3;
	want_err("write", wgpm_restore_factory(&C, why, sizeof why), WGPM_E_HEALTH_WRITE,
		 "restore with the health write failing", why);
	if (!map_var(&d) || !wgpv_is_zero4(d.validated))
		bad("write", "restore with the health write failing: the map not restored");
	if (tmp_left())
		bad("write", "restore with the health write failing: a temporary file left");
}

int main(void)
{
	const char *tmp = getenv("TMPDIR");

	printf("[wgp_map] mutation %d\n", WGPM_MUTATION);
	snprintf(g_base, sizeof g_base, "%s/wgp_map_XXXXXX", tmp && *tmp ? tmp : "/tmp");
	if (!mkdtemp(g_base)) {
		printf("[bad] setup: mkdtemp %s\n", g_base);
		return 1;
	}
	check_health_record();
	check_load();
	check_rules();
	check_actions();
	check_review();
	{
		char cmd[400];

		snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_base);
		if (system(cmd) != 0)
			printf("[wgp_map] note: %s not removed\n", g_base);
	}
	if (g_bad) {
		printf("[wgp_map] FAIL: %d bad line(s)\n", g_bad);
		return 1;
	}
	printf("[wgp_map] PASS: health record (layout, every length, every bit flip, ranges, board), "
	       "load states, rules, actions, failed writes\n");
	return 0;
}
