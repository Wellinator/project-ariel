// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the launcher's WGP map library (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built",
 * points 1-3; research/bc250-cu-count-control.md, "The model" point 2 and "The contract for the
 * UI track"). Header only; the UI track's drawing reads it, this track owns the rules. Host test:
 * system/test_wgp_map.c (make -C system check-wgp-map).
 *
 * What it does:
 *  - reads system_data/priv/arielos/wgp-map (wgp_var.h's 32-byte record), wgp-health (below) and
 *    /run/ariel/wgp-source (wgp-boot's report) into one state for the UI (wgpm_load);
 *  - holds the rules on the map (wgpm_toggle, wgpm_needs_confirm, wgpm_check_map, wgpm_can_apply);
 *  - makes the user's actions: apply (wgpv_op_set_pending), restore factory
 *    (wgpv_op_restore_factory), cancel the pending map (wgpv_op_cancel_pending). Every write goes
 *    through wgp_file.h's wgpf_write_durable, the same code wgp-boot writes with (one writer).
 *
 * The health record wgp-health, layout v1: 52 bytes, little-endian, encoded and decoded byte by
 * byte (as wgp_var.h's record), written by the bring-up's check at the end of a boot (point 4 of
 * "Step 3 as built", not this file's) and read here:
 *    0 u32 magic 0x48475741 (the bytes "AWGH")   4 u16 version 1        6 u16 size 52
 *    8 u32 board_id (wgp_file.h's wgpf_board_id: the same id as wgp-map's)
 *   12 u8 factory[4]      the fused masks (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1, bit w = WGP w), read
 *                         from AMDGPU_INFO cu_bitmap on a boot whose source is fused (point 3);
 *                         each 0x01..0x1f, with no common-WGP rule (a harvest map may be scattered)
 *   16 u8 factory_known   0: not yet read (factory[] all zero), 1: known (factory[] a valid set)
 *   17 u8 last_outcome    of the last pending map: 0 none, 1 promoted, 2 rejected
 *   18 u16 run_mhz[2]     the clocks of the last health run, MHz (0 0: no run yet)
 *   22 u8 run_masks[4]    the masks of the last health run (all zero: no run yet, else a valid set)
 *   26 u8 result[20]      each WGP's last result, index sa * 5 + w: 0 untested, 1 passed, 2 failed
 *   46 u8 reserved[2]     written 0, not judged
 *   48 u32 CRC-32 (wgp_var.h's wgpv_crc32) of bytes 0..47
 * A missing, refused or other board's record (or no board id) reads as empty: every WGP untested,
 * the factory map unknown, no run, outcome none.
 *
 * The map's status (wgpm_status_of, first match):
 *  1. not-applied: this boot's wgp-source says the masks did not take (the user's map is not what
 *     runs; restore factory is the way out);
 *  2. factory: no map file, a file refused by the decoder, another board's file, or no board id;
 *  3. pending validation: a pending entry is set (applies at the next start, then checked);
 *  4. restored after a failure: this boot's source is fallback-validated or fallback-fused, or the
 *     record's demotion flag is set, or the last pending map was rejected (wgp-health);
 *  5. validated: a non-zero validated map; else factory (validated all zero = the fused map).
 *
 * The map shown: the pending map when one is set, else the validated map; a validated map of all
 * zero is the factory map, shown when wgp-health knows it. Until the bring-up has recorded the
 * factory map (a board's first fused boot) it is unknown: shown_known and totals_known are 0, every
 * cell reads off and the totals read 0. The UI must read shown_known / totals_known and show the
 * map and the totals as unknown then, never as 0 CUs. CU totals: 2 CUs per WGP (K
 * gfx_v10_0.c:10104-10120, the research file), per SE (SE0 = SA 0 + 1, SE1 = SA 2 + 3) and in all;
 * the imbalance warning when the two SEs' totals differ (a warning, not a block: research, "Rules
 * on the map").
 *
 * Now and next: the map file says what the NEXT start applies; what runs NOW is this boot's
 * (wgp-source's "masks" line). After apply, cancel or restore factory the two differ until the
 * next start (next_differs): e.g. restore factory on a validated boot shows now = the old map,
 * next = the factory map; cancelling a tried pending map on a pending boot shows now = the pending
 * map, next = the validated map. next is wgp_var.h's own wgpv_decide() on the file. A boot that
 * did not use the file (the command line's mask, or the ESP switch ARIEL/wgp-fused) sets
 * overridden: apply stays allowed and writes the file, which takes effect once the override is
 * gone. A pending map on a not-applied boot: status not-applied, pending and pending_masks set.
 *
 * One writer at a time: wgp-boot writes the map file in the bring-up (the boot decision and the
 * gates promote / clear-counter at its end), and the bring-up ends before PID 1 starts the
 * launcher, so this library never writes while wgp-boot does (step 3b keeps that order). No lock.
 *
 * Decisions of this file (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", [D] of the track):
 *  - a toggle that would leave an SA with no WGP is refused; a toggle that leaves the four masks
 *    with no WGP in common is allowed while editing (the map passes through such states), and apply
 *    refuses it (wgpv_masks_valid, patch 0005's rules);
 *  - apply needs a boot whose wgp-source names a source (not not-applied, not absent): with masks
 *    that did not take, or no report at all, the state of the map is not known, so nothing new is
 *    tried; restore factory and cancel are never gated (both go toward the fused map);
 *  - apply of the map the board already runs as validated (the validated masks, or the factory
 *    masks when validated is zero and they are known) cancels the pending entry instead, and is
 *    not held to the validity check (a scattered factory map is a valid thing to go back to);
 *  - a missing, refused or other board's map file is replaced by wgpv_op_init's record for this
 *    board on apply and restore factory (restore with no file writes nothing: no file = fused);
 *  - restore factory also clears a "rejected" outcome in wgp-health (the user chose the factory
 *    map, so the status no longer says restored); a boot whose source is a fallback still shows
 *    restored until the next start.
 *
 * Controls (WGPM_MUTATION, make check-wgp-map), each must make the test fail: 1 a toggle may empty
 * an SA ("[bad] toggle"); 2 apply skips the validity check ("[bad] apply"); 3 the health decoder
 * skips the CRC ("[bad] crc"); 4 restore factory leaves the pending entry (wgp_var.h's control 9,
 * "[bad] restore"); 5 the load shows the validated map while one is pending ("[bad] shown"); 6 a
 * failed WGP switched on needs no confirmation ("[bad] confirm"); 7 apply ignores a not-applied boot
 * ("[bad] gate"); 8 another board's health record is taken ("[bad] board"); 9 the status ignores a
 * restore after a failure ("[bad] status"); 10 apply of the validated map sets it pending instead
 * of cancelling ("[bad] cancel"); 11 the factory map held to the common-WGP rule ("[bad] factory");
 * 12 what runs now taken from the file, not from this boot's report ("[bad] now").
 */
#ifndef ARIEL_WGP_MAP_H
#define ARIEL_WGP_MAP_H

#ifndef WGPM_MUTATION
#define WGPM_MUTATION 0
#endif
#if WGPM_MUTATION == 4 && !defined(WGPV_MUTATION)
#define WGPV_MUTATION 9 /* control 4: wgp_var.h's restore leaves the pending entry */
#endif

#include "wgp_var.h"
#include "wgp_file.h"

/* Messages (why) are cut to their buffers on purpose. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"

/* The words to show (research/bc250-cu-count-control.md, "The contract for the UI track"). */
#define WGPM_TEXT_PAIRS "A WGP is two compute units; the hardware switches them in pairs."
#define WGPM_TEXT_POWER \
	"More compute units draw more power and heat; under the same power budget the clock may run lower."
#define WGPM_TEXT_CHECKED "A changed map is checked at the next start."

#define WGPM_WGPS 5 /* WGPs per SA, patch 0005's ARIEL_WGP_MASK_MAX = 0x1f */
#define WGPM_CU_PER_WGP 2u

/* ---- the health record ---- */

#define WGPM_H_MAGIC 0x48475741u /* "AWGH" */
#define WGPM_H_VERSION 1u
#define WGPM_H_SIZE 52u
#define WGPM_H_CRC_OFF 48u

enum wgpm_health { WGPM_UNTESTED = 0, WGPM_PASSED = 1, WGPM_FAILED = 2 };
enum wgpm_outcome { WGPM_OUT_NONE = 0, WGPM_OUT_PROMOTED = 1, WGPM_OUT_REJECTED = 2 };

struct wgpm_health_rec {
	wgpv_u32 board_id;
	wgpv_u8 factory[WGPV_NUM_SA];
	wgpv_u8 factory_known;
	wgpv_u8 last_outcome;               /* enum wgpm_outcome */
	wgpv_u16 run_mhz[2];
	wgpv_u8 run_masks[WGPV_NUM_SA];
	wgpv_u8 result[WGPV_NUM_SA][WGPM_WGPS]; /* enum wgpm_health */
};

/* The empty record for a board: every WGP untested, the factory map unknown, no run. */
static inline void wgpm_health_empty(struct wgpm_health_rec *h, wgpv_u32 board_id)
{
	memset(h, 0, sizeof *h);
	h->board_id = board_id;
}

static inline void wgpm_health_encode(const struct wgpm_health_rec *h, wgpv_u8 *out)
{
	int i, w;

	memset(out, 0, WGPM_H_SIZE);
	wgpv_put32(out + 0, WGPM_H_MAGIC);
	wgpv_put16(out + 4, (wgpv_u16)WGPM_H_VERSION);
	wgpv_put16(out + 6, (wgpv_u16)WGPM_H_SIZE);
	wgpv_put32(out + 8, h->board_id);
	for (i = 0; i < WGPV_NUM_SA; i++) {
		out[12 + i] = h->factory[i];
		out[22 + i] = h->run_masks[i];
		for (w = 0; w < WGPM_WGPS; w++)
			out[26 + i * WGPM_WGPS + w] = h->result[i][w];
	}
	out[16] = h->factory_known;
	out[17] = h->last_outcome;
	wgpv_put16(out + 18, h->run_mhz[0]);
	wgpv_put16(out + 20, h->run_mhz[1]);
	wgpv_put32(out + WGPM_H_CRC_OFF, wgpv_crc32(out, WGPM_H_CRC_OFF));
}

/* Decodes a health record. Refuses (and leaves *h undefined): a length other than 52, a wrong
 * magic, version, size or CRC (wgpv_err's names), a field out of range (WGPV_E_STATE: known > 1,
 * outcome > 2, a result > 2, a known factory map with a mask outside 0x01..0x1f, a non-zero run map
 * that is not a valid set, an unknown factory map that is not zero). A fused harvest map may have no
 * WGP common to all four SAs (the community's survey finds scattered maps), so the factory map is
 * not held to wgpv_masks_valid's AND; a run map is one the boot applied, so it is. The board id is
 * the caller's to judge (wgpm_health_read). */
static inline enum wgpv_err wgpm_health_decode(const wgpv_u8 *buf, wgpv_u32 len,
					       struct wgpm_health_rec *h)
{
	int i, w;

	if (len != WGPM_H_SIZE)
		return WGPV_E_LEN;
	if (wgpv_get32(buf + 0) != WGPM_H_MAGIC)
		return WGPV_E_MAGIC;
	if (wgpv_get16(buf + 4) != WGPM_H_VERSION)
		return WGPV_E_VERSION;
	if (wgpv_get16(buf + 6) != WGPM_H_SIZE)
		return WGPV_E_SIZE;
#if WGPM_MUTATION != 3 /* control 3: the CRC not checked */
	if (wgpv_get32(buf + WGPM_H_CRC_OFF) != wgpv_crc32(buf, WGPM_H_CRC_OFF))
		return WGPV_E_CRC;
#endif
	h->board_id = wgpv_get32(buf + 8);
	for (i = 0; i < WGPV_NUM_SA; i++) {
		h->factory[i] = buf[12 + i];
		h->run_masks[i] = buf[22 + i];
		for (w = 0; w < WGPM_WGPS; w++) {
			h->result[i][w] = buf[26 + i * WGPM_WGPS + w];
			if (h->result[i][w] > WGPM_FAILED)
				return WGPV_E_STATE;
		}
	}
	h->factory_known = buf[16];
	h->last_outcome = buf[17];
	h->run_mhz[0] = wgpv_get16(buf + 18);
	h->run_mhz[1] = wgpv_get16(buf + 20);
	if (h->factory_known > 1 || h->last_outcome > WGPM_OUT_REJECTED)
		return WGPV_E_STATE;
#if WGPM_MUTATION == 11 /* control 11: the factory map held to the AND rule */
	if (h->factory_known ? !wgpv_masks_valid(h->factory) : !wgpv_is_zero4(h->factory))
		return WGPV_E_STATE;
#else
	for (i = 0; i < WGPV_NUM_SA; i++)
		if (h->factory_known ? (!h->factory[i] || h->factory[i] > WGPV_MASK_MAX) : h->factory[i])
			return WGPV_E_STATE;
#endif
	if (!wgpv_is_zero4(h->run_masks) && !wgpv_masks_valid(h->run_masks))
		return WGPV_E_STATE;
	return WGPV_OK;
}

/* ---- paths and reading ---- */

struct wgpm_cfg {
	const char *data_dir; /* /system_data/priv/arielos: wgp-map, wgp-health */
	const char *run_dir;  /* /run/ariel: wgp-source */
	const char *sys;      /* /sys: the board id */
	struct wgpf_io io;    /* the durable write's fsync / rename (NULL: the real ones) */
};

static inline void wgpm_cfg_default(struct wgpm_cfg *c)
{
	memset(c, 0, sizeof *c);
	c->data_dir = "/system_data/priv/arielos";
	c->run_dir = "/run/ariel";
	c->sys = "/sys";
}

/* How a file read. */
enum wgpm_read { WGPM_RD_OK = 0, WGPM_RD_ABSENT, WGPM_RD_REFUSED, WGPM_RD_OTHER_BOARD, WGPM_RD_NO_BOARD };

static inline const char *wgpm_read_name(enum wgpm_read r)
{
	switch (r) {
	case WGPM_RD_OK: return "ok";
	case WGPM_RD_ABSENT: return "absent";
	case WGPM_RD_REFUSED: return "refused";
	case WGPM_RD_OTHER_BOARD: return "other-board";
	case WGPM_RD_NO_BOARD: return "no-board-id";
	default: return "unknown";
	}
}

/* wgp-health for this board (board_ok 0: no id). Anything but OK leaves the empty record. */
static inline enum wgpm_read wgpm_health_read(const struct wgpm_cfg *c, int board_ok,
					      wgpv_u32 board_id, struct wgpm_health_rec *h)
{
	wgpv_u8 buf[WGPM_H_SIZE * 2];
	char path[PATH_MAX];
	ssize_t n;

	wgpm_health_empty(h, board_id);
	if (!board_ok)
		return WGPM_RD_NO_BOARD;
	wgpf_path(path, sizeof path, c->data_dir, WGPF_HEALTH_NAME);
	n = wgpf_read_file(path, buf, sizeof buf);
	if (n < 0 && errno == ENOENT)
		return WGPM_RD_ABSENT;
	if (n <= 0 || wgpm_health_decode(buf, (wgpv_u32)n, h) != WGPV_OK) {
		wgpm_health_empty(h, board_id);
		return WGPM_RD_REFUSED;
	}
#if WGPM_MUTATION != 8 /* control 8: another board's record taken */
	if (h->board_id != board_id) {
		wgpm_health_empty(h, board_id);
		return WGPM_RD_OTHER_BOARD;
	}
#endif
	return WGPM_RD_OK;
}

/* wgp-health written durably (wgpf_write_durable). 0 ok; -1 failed (why). */
static inline int wgpm_health_write(const struct wgpm_cfg *c, const struct wgpm_health_rec *h,
				    char *why, size_t wn)
{
	wgpv_u8 b[WGPM_H_SIZE];

	wgpm_health_encode(h, b);
	return wgpf_write_durable(c->data_dir, WGPF_HEALTH_NAME, b, WGPM_H_SIZE, &c->io, why, wn);
}

/* This boot's report, /run/ariel/wgp-source (os/init/wgp_boot.h, "/run/ariel/wgp-source"). */
enum wgpm_boot {
	WGPM_BOOT_UNKNOWN = 0, /* no file, or a first word that names no source */
	WGPM_BOOT_NOT_APPLIED, /* the masks did not take (source: the "decided" line's, if any) */
	WGPM_BOOT_APPLIED      /* the first line names the source */
};

/* The "masks" line of wgp-source: 1 and the four masks, 2 for "fused", 0 absent or unreadable. */
static inline int wgpm_source_masks(const char *text, wgpv_u8 *m)
{
	const char *ml = strstr(text, "\nmasks ");
	unsigned a, b, c, d;

	if (!ml)
		return 0;
	ml += 7;
	if (!strncmp(ml, "fused", 5))
		return 2;
	if (sscanf(ml, "0x%x,0x%x,0x%x,0x%x", &a, &b, &c, &d) != 4 || (a | b | c | d) > 0xff)
		return 0;
	m[0] = (wgpv_u8)a; m[1] = (wgpv_u8)b; m[2] = (wgpv_u8)c; m[3] = (wgpv_u8)d;
	return 1;
}

/* This boot's report: the boot kind and source; masks_kind / masks from its "masks" line (as
 * wgpm_source_masks; either may be NULL). */
static inline enum wgpm_boot wgpm_read_source(const struct wgpm_cfg *c, enum wgpv_source *src,
					      int *masks_kind, wgpv_u8 *masks)
{
	char path[PATH_MAX], buf[1024], *line, *dl;
	enum wgpm_boot b = WGPM_BOOT_UNKNOWN;
	wgpv_u8 tm[WGPV_NUM_SA];
	ssize_t n;
	int i, mk;

	*src = WGPV_SRC_FUSED;
	if (masks_kind)
		*masks_kind = 0;
	wgpf_path(path, sizeof path, c->run_dir, WGPF_SOURCE_NAME);
	n = wgpf_read_file(path, buf, sizeof buf - 1);
	if (n <= 0)
		return WGPM_BOOT_UNKNOWN;
	buf[n] = 0;
	mk = wgpm_source_masks(buf, tm);
	if (masks_kind)
		*masks_kind = mk;
	if (masks && mk == 1)
		wgpv_copy4(masks, tm);
	line = buf;
	dl = strstr(buf, "\ndecided ");
	buf[strcspn(buf, "\n")] = 0;
	if (!strcmp(line, "not-applied")) {
		b = WGPM_BOOT_NOT_APPLIED;
		if (!dl)
			return b;
		line = dl + 9;
		line[strcspn(line, "\n")] = 0;
	}
	for (i = 0; i < WGPV_SRC_COUNT; i++)
		if (!strcmp(line, wgpv_source_name((enum wgpv_source)i))) {
			*src = (enum wgpv_source)i;
			return b == WGPM_BOOT_NOT_APPLIED ? b : WGPM_BOOT_APPLIED;
		}
	return b;
}

/* ---- the state for the UI ---- */

enum wgpm_status {
	WGPM_ST_FACTORY = 0,
	WGPM_ST_VALIDATED,
	WGPM_ST_PENDING,     /* pending validation: applies at the next start, then checked */
	WGPM_ST_RESTORED,    /* restored after a failure */
	WGPM_ST_NOT_APPLIED  /* this boot's masks did not take */
};

static inline const char *wgpm_status_name(enum wgpm_status s)
{
	switch (s) {
	case WGPM_ST_FACTORY: return "factory";
	case WGPM_ST_VALIDATED: return "validated";
	case WGPM_ST_PENDING: return "pending validation";
	case WGPM_ST_RESTORED: return "restored after a failure";
	case WGPM_ST_NOT_APPLIED: return "not applied";
	default: return "unknown";
	}
}

static inline const char *wgpm_health_name(enum wgpm_health h)
{
	switch (h) {
	case WGPM_UNTESTED: return "untested";
	case WGPM_PASSED: return "passed";
	case WGPM_FAILED: return "failed";
	default: return "unknown";
	}
}

struct wgpm_cell {
	wgpv_u8 on;      /* on in the map shown */
	wgpv_u8 factory; /* on in the factory map (0 when the factory map is unknown) */
	wgpv_u8 health;  /* enum wgpm_health */
};

struct wgpm_state {
	struct wgpm_cell wgp[WGPV_NUM_SA][WGPM_WGPS];
	wgpv_u8 shown[WGPV_NUM_SA]; /* the map shown (the starting point of an edit) */
	int shown_known;            /* 0: validated is the fused map and the factory map is unknown */
	wgpv_u8 validated_map[WGPV_NUM_SA]; /* the file's validated map as masks (factory when zero) */
	int validated_known;
	int pending;                /* a pending entry is set (also on a not-applied boot) */
	wgpv_u8 pending_masks[WGPV_NUM_SA];
	/* What runs now and what the next start applies (they differ after apply, cancel or restore
	 * until the next start). now: this boot's masks from wgp-source's "masks" line ("fused" = the
	 * factory map); unknown (now_known 0) on a not-applied boot, without wgp-source, or for a fused
	 * boot while the factory map is unknown. next: wgpv_decide() on the map file as the next start
	 * will run it (no file / another board's = the factory map; a tried pending map is dropped). */
	wgpv_u8 now[WGPV_NUM_SA];
	int now_known;
	wgpv_u8 next[WGPV_NUM_SA];
	int next_known;
	enum wgpv_source next_source;
	int next_differs;           /* what runs now is not what the next start applies */
	/* The map file is not what this boot used: the command line's amdgpu.ariel_wgp_mask (source
	 * cmdline) or the ESP switch ARIEL/wgp-fused (/run/ariel/wgp-fused). Apply still writes the
	 * file; it takes effect when the override is gone. */
	int overridden;
	wgpv_u8 factory[WGPV_NUM_SA];
	int factory_known;
	enum wgpm_status status;
	unsigned cu_se[2], cu_total; /* of the map shown; valid only when totals_known */
	int totals_known;           /* = shown_known: 0 means the totals are not known, not 0 CUs */
	int imbalance;              /* the SEs' totals differ: a warning, not a block (totals_known) */
	enum wgpm_boot boot;
	enum wgpv_source boot_source; /* APPLIED: the source; NOT_APPLIED: the decided source */
	int board_ok;
	wgpv_u32 board_id;
	const char *board_from;
	enum wgpm_read map_read;
	struct wgpv_var var;        /* valid when map_read is WGPM_RD_OK */
	wgpv_u8 map_bytes[WGPV_SIZE];
	enum wgpm_read health_read;
	struct wgpm_health_rec health;
};

/* The status (the header's list). */
static inline enum wgpm_status wgpm_status_of(const struct wgpm_state *s)
{
	if (s->boot == WGPM_BOOT_NOT_APPLIED)
		return WGPM_ST_NOT_APPLIED;
	if (s->map_read != WGPM_RD_OK)
		return WGPM_ST_FACTORY;
	if (s->var.pending_state != WGPV_NONE)
		return WGPM_ST_PENDING;
#if WGPM_MUTATION != 9 /* control 9: a restore after a failure not shown */
	if ((s->boot == WGPM_BOOT_APPLIED && (s->boot_source == WGPV_SRC_FALLBACK_VALIDATED ||
					      s->boot_source == WGPV_SRC_FALLBACK_FUSED)) ||
	    (s->var.flags & WGPV_FLAG_DEMOTED) || s->health.last_outcome == WGPM_OUT_REJECTED)
		return WGPM_ST_RESTORED;
#endif
	return wgpv_is_zero4(s->var.validated) ? WGPM_ST_FACTORY : WGPM_ST_VALIDATED;
}

static inline int wgpm_bit(const wgpv_u8 *m, int sa, int w)
{
	return (m[sa] >> w) & 1;
}

/* Reads the three files into *s (never fails: what cannot be read is shown as the factory map). */
static inline void wgpm_load(const struct wgpm_cfg *c, struct wgpm_state *s)
{
	wgpv_u8 buf[WGPV_SIZE * 2];
	char path[PATH_MAX];
	ssize_t n;
	int sa, w;

	struct wgpv_decision dec;
	static const wgpv_u8 zero4[WGPV_NUM_SA] = { 0, 0, 0, 0 };
	int mk;

	memset(s, 0, sizeof *s);
	s->boot = wgpm_read_source(c, &s->boot_source, &mk, s->now);
	s->board_ok = wgpf_board_id(c->sys, &s->board_id, &s->board_from);

	wgpf_path(path, sizeof path, c->data_dir, WGPF_MAP_NAME);
	n = wgpf_read_file(path, buf, sizeof buf);
	if (n < 0 && errno == ENOENT)
		s->map_read = WGPM_RD_ABSENT;
	else if (n <= 0 || wgpv_decode(buf, (wgpv_u32)n, &s->var) != WGPV_OK)
		s->map_read = WGPM_RD_REFUSED;
	else if (!s->board_ok)
		s->map_read = WGPM_RD_NO_BOARD;
	else if (s->var.board_id != s->board_id)
		s->map_read = WGPM_RD_OTHER_BOARD;
	else {
		s->map_read = WGPM_RD_OK;
		memcpy(s->map_bytes, buf, WGPV_SIZE);
	}
	if (s->map_read != WGPM_RD_OK)
		memset(&s->var, 0, sizeof s->var); /* what the boot runs: the fused map */

	s->health_read = wgpm_health_read(c, s->board_ok, s->board_id, &s->health);
	s->factory_known = s->health.factory_known;
	wgpv_copy4(s->factory, s->health.factory);

	if (!wgpv_is_zero4(s->var.validated)) {
		wgpv_copy4(s->validated_map, s->var.validated);
		s->validated_known = 1;
	} else if (s->factory_known) {
		wgpv_copy4(s->validated_map, s->factory);
		s->validated_known = 1;
	}
	s->pending = s->var.pending_state != WGPV_NONE;
	if (s->pending)
		wgpv_copy4(s->pending_masks, s->var.pending);

	/* Now: this boot's masks (the report's), not the file's. */
#if WGPM_MUTATION == 12 /* control 12: what runs now taken from the file */
	(void)mk;
	if (s->validated_known) {
		wgpv_copy4(s->now, s->validated_map);
		s->now_known = 1;
	}
#else
	if (s->boot == WGPM_BOOT_APPLIED) {
		if (mk == 1)
			s->now_known = 1;
		else if (mk == 2 && s->factory_known) {
			wgpv_copy4(s->now, s->factory);
			s->now_known = 1;
		}
	}
	if (!s->now_known)
		wgpv_zero4(s->now);
#endif
	/* Next: the file as the next start decides it (wgp_var.h's own decision). */
	if (s->map_read == WGPM_RD_OK)
		wgpv_decide(WGPV_CMD_ABSENT, NULL, s->map_bytes, WGPV_SIZE, zero4, &dec);
	else
		wgpv_decide(WGPV_CMD_ABSENT, NULL, NULL, 0, zero4, &dec);
	s->next_source = dec.source;
	if (wgpv_source_writes_masks(dec.source)) {
		wgpv_copy4(s->next, dec.masks);
		s->next_known = 1;
	} else if (s->factory_known) {
		wgpv_copy4(s->next, s->factory);
		s->next_known = 1;
	}
	s->next_differs = s->now_known != s->next_known ||
			  (s->now_known && memcmp(s->now, s->next, WGPV_NUM_SA) != 0);
	{
		char fl[PATH_MAX];
		struct stat st;

		wgpf_path(fl, sizeof fl, c->run_dir, "wgp-fused");
		s->overridden = (s->boot == WGPM_BOOT_APPLIED && s->boot_source == WGPV_SRC_CMDLINE) ||
				stat(fl, &st) == 0;
	}
#if WGPM_MUTATION == 5 /* control 5: the validated map shown while one is pending */
	if (0) {
#else
	if (s->pending) {
#endif
		wgpv_copy4(s->shown, s->var.pending);
		s->shown_known = 1;
	} else if (s->validated_known) {
		wgpv_copy4(s->shown, s->validated_map);
		s->shown_known = 1;
	}

	for (sa = 0; sa < WGPV_NUM_SA; sa++)
		for (w = 0; w < WGPM_WGPS; w++) {
			struct wgpm_cell *e = &s->wgp[sa][w];

			e->on = (wgpv_u8)(s->shown_known && wgpm_bit(s->shown, sa, w));
			e->factory = (wgpv_u8)(s->factory_known && wgpm_bit(s->factory, sa, w));
			e->health = s->health.result[sa][w];
			if (e->on)
				s->cu_se[sa / 2] += WGPM_CU_PER_WGP;
		}
	s->cu_total = s->cu_se[0] + s->cu_se[1];
	s->totals_known = s->shown_known;
	s->imbalance = s->totals_known && s->cu_se[0] != s->cu_se[1];
	s->status = wgpm_status_of(s);
}

/* ---- the rules ---- */

enum wgpm_err {
	WGPM_OK = 0,
	WGPM_E_ARG,       /* an SA or WGP index out of range */
	WGPM_E_EMPTY_SA,  /* the map would leave an SA with no WGP (patch 0005 refuses it, untested) */
	WGPM_E_INVALID,   /* not a set patch 0005 accepts (a mask above 0x1f, no WGP in common) */
	WGPM_E_BOOT,      /* this boot's map did not take (not-applied) or no wgp-source: apply refused */
	WGPM_E_NO_BOARD,  /* no board id: a map file cannot be made for this board */
	WGPM_E_REFUSED,   /* wgp_var.h's op refused (a one-shot count is set) */
	WGPM_E_WRITE,     /* the map file's durable write failed (the file is as before) */
	WGPM_E_HEALTH_WRITE /* restore factory: the map was written, wgp-health's outcome was not */
};

static inline const char *wgpm_err_name(enum wgpm_err e)
{
	switch (e) {
	case WGPM_OK: return "ok";
	case WGPM_E_ARG: return "argument";
	case WGPM_E_EMPTY_SA: return "empty-sa";
	case WGPM_E_INVALID: return "invalid-map";
	case WGPM_E_BOOT: return "boot-not-applied";
	case WGPM_E_NO_BOARD: return "no-board-id";
	case WGPM_E_REFUSED: return "refused";
	case WGPM_E_WRITE: return "write-failed";
	case WGPM_E_HEALTH_WRITE: return "health-write-failed";
	default: return "unknown";
	}
}

/* A map the user may apply: every SA with a WGP (WGPM_E_EMPTY_SA), and a set patch 0005 accepts
 * (wgpv_masks_valid; WGPM_E_INVALID). */
static inline enum wgpm_err wgpm_check_map(const wgpv_u8 *m)
{
	int i;

	for (i = 0; i < WGPV_NUM_SA; i++)
		if (!m[i])
			return WGPM_E_EMPTY_SA;
	return wgpv_masks_valid(m) ? WGPM_OK : WGPM_E_INVALID;
}

/* One WGP switched in an edited map: out = in with bit w of SA sa flipped; refused (out untouched)
 * when it would leave the SA with no WGP. */
static inline enum wgpm_err wgpm_toggle(const wgpv_u8 *in, int sa, int w, wgpv_u8 *out)
{
	wgpv_u8 m[WGPV_NUM_SA];

	if (sa < 0 || sa >= WGPV_NUM_SA || w < 0 || w >= WGPM_WGPS)
		return WGPM_E_ARG;
	wgpv_copy4(m, in);
	m[sa] = (wgpv_u8)(m[sa] ^ (1u << w));
#if WGPM_MUTATION != 1 /* control 1: an SA may be emptied */
	if (!(m[sa] & WGPV_MASK_MAX))
		return WGPM_E_EMPTY_SA;
#endif
	wgpv_copy4(out, m);
	return WGPM_OK;
}

/* Whether switching WGP (sa, w) of an edited map needs the user's confirmation: it is off in the
 * edit and its last health result is failed (research, "Rules on the map"). */
static inline int wgpm_needs_confirm(const struct wgpm_state *s, const wgpv_u8 *edit, int sa, int w)
{
	if (sa < 0 || sa >= WGPV_NUM_SA || w < 0 || w >= WGPM_WGPS)
		return 0;
#if WGPM_MUTATION == 6 /* control 6: never asked */
	(void)s;
	(void)edit;
	return 0;
#else
	return !wgpm_bit(edit, sa, w) && s->health.result[sa][w] == WGPM_FAILED;
#endif
}

/* Whether apply may run on this state with these masks (the same checks wgpm_apply makes). */
static inline enum wgpm_err wgpm_can_apply(const struct wgpm_state *s, const wgpv_u8 *m)
{
	enum wgpm_err e = WGPM_OK;

#if WGPM_MUTATION != 2 /* control 2: the map not checked */
	/* The validated map itself (a scattered factory map included) is a cancel, not a new map. */
	if (!(s->validated_known && !memcmp(m, s->validated_map, WGPV_NUM_SA))) {
		e = wgpm_check_map(m);
		if (e != WGPM_OK)
			return e;
	}
#else
	(void)m;
#endif
#if WGPM_MUTATION != 7 /* control 7: a not-applied boot ignored */
	if (s->boot != WGPM_BOOT_APPLIED)
		return WGPM_E_BOOT;
#endif
	if (!s->board_ok)
		return WGPM_E_NO_BOARD;
	return e;
}

/* ---- the actions ---- */

/* The record the actions start from: the file's when it is this board's, else a new one. */
static inline void wgpm_base(const struct wgpm_state *s, struct wgpv_var *v)
{
	wgpv_u8 b[WGPV_SIZE];

	if (s->map_read == WGPM_RD_OK) {
		*v = s->var;
		return;
	}
	wgpv_op_init(s->board_id, b);
	wgpv_decode(b, WGPV_SIZE, v);
}

/* out written as the map file when it differs from what was read (always when the file was not
 * this board's valid record). */
static inline enum wgpm_err wgpm_store(const struct wgpm_cfg *c, const struct wgpm_state *s,
				       const wgpv_u8 *out, char *why, size_t wn)
{
	if (s->map_read == WGPM_RD_OK && !memcmp(out, s->map_bytes, WGPV_SIZE)) {
		snprintf(why, wn, "unchanged, nothing written");
		return WGPM_OK;
	}
	if (wgpf_write_durable(c->data_dir, WGPF_MAP_NAME, out, WGPV_SIZE, &c->io, why, wn) != 0)
		return WGPM_E_WRITE;
	snprintf(why, wn, "written");
	return WGPM_OK;
}

/*
 * Apply (the contract's "apply, which marks the map pending and says it takes effect at the next
 * start"): the masks set as the pending map (wgpv_op_set_pending) and written durably. Refused:
 * wgpm_can_apply's reasons, a one-shot count set (WGPM_E_REFUSED). Masks equal to the map the board
 * runs as validated cancel the pending entry instead (nothing to check). why: what happened.
 */
static inline enum wgpm_err wgpm_apply(const struct wgpm_cfg *c, const wgpv_u8 *m, char *why, size_t wn)
{
	struct wgpm_state s;
	struct wgpv_var v;
	wgpv_u8 out[WGPV_SIZE];
	enum wgpm_err e;

	wgpm_load(c, &s);
	e = wgpm_can_apply(&s, m);
	if (e != WGPM_OK) {
		snprintf(why, wn, "apply refused: %s", wgpm_err_name(e));
		return e;
	}
	wgpm_base(&s, &v);
#if WGPM_MUTATION != 10 /* control 10: the validated map set pending, not a cancel */
	if (s.validated_known && !memcmp(m, s.validated_map, WGPV_NUM_SA)) {
		if (s.map_read != WGPM_RD_OK) {
			snprintf(why, wn, "the map the board runs already, nothing pending");
			return WGPM_OK;
		}
		wgpv_op_cancel_pending(&v, out);
		return wgpm_store(c, &s, out, why, wn);
	}
#endif
	if (wgpv_op_set_pending(&v, m, out) != WGPV_OK) {
		snprintf(why, wn, "apply refused: a one-shot count is set");
		return WGPM_E_REFUSED;
	}
	return wgpm_store(c, &s, out, why, wn);
}

/* Cancel the pending map (tried or not). No file of this board: nothing to cancel, WGPM_OK. */
static inline enum wgpm_err wgpm_cancel_pending(const struct wgpm_cfg *c, char *why, size_t wn)
{
	struct wgpm_state s;
	wgpv_u8 out[WGPV_SIZE];

	wgpm_load(c, &s);
	if (s.map_read != WGPM_RD_OK) {
		snprintf(why, wn, "no map file of this board: nothing pending");
		return WGPM_OK;
	}
	wgpv_op_cancel_pending(&s.var, out);
	return wgpm_store(c, &s, out, why, wn);
}

/*
 * Restore factory: wgpv_op_restore_factory (validated = the fused map, pending, one-shot, counter
 * and flags cleared), written durably; no file at all: nothing written (no file = fused). Then a
 * "rejected" outcome in this board's wgp-health is cleared (WGPM_E_HEALTH_WRITE when that write
 * fails; the map is restored either way). Not gated by the boot's source.
 */
static inline enum wgpm_err wgpm_restore_factory(const struct wgpm_cfg *c, char *why, size_t wn)
{
	struct wgpm_state s;
	struct wgpv_var v;
	wgpv_u8 out[WGPV_SIZE];
	enum wgpm_err e = WGPM_OK;

	wgpm_load(c, &s);
	if (s.map_read != WGPM_RD_ABSENT) {
		if (!s.board_ok) {
			snprintf(why, wn, "restore refused: no board id");
			return WGPM_E_NO_BOARD;
		}
		wgpm_base(&s, &v);
		wgpv_op_restore_factory(&v, out);
		e = wgpm_store(c, &s, out, why, wn);
		if (e != WGPM_OK)
			return e;
	} else {
		snprintf(why, wn, "no map file: the factory map already");
	}
	if (s.health_read == WGPM_RD_OK && s.health.last_outcome == WGPM_OUT_REJECTED) {
		struct wgpm_health_rec h = s.health;
		char hw[200];

		h.last_outcome = WGPM_OUT_NONE;
		if (wgpm_health_write(c, &h, hw, sizeof hw) != 0) {
			snprintf(why, wn, "map restored; wgp-health not written: %s", hw);
			return WGPM_E_HEALTH_WRITE;
		}
	}
	return WGPM_OK;
}

#pragma GCC diagnostic pop

#endif /* ARIEL_WGP_MAP_H */
